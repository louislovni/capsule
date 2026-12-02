/* Generation 3 save files (Ruby/Sapphire/Emerald/FireRed/LeafGreen). GPL v3.
 *
 * Layout: two save slots of 14 sections, 0x1000 bytes each. Every section ends
 * with a footer: section id (0xFF4), checksum (0xFF6), signature (0xFF8) and
 * save counter (0xFFC). Sections 5..13 hold the PC storage, which is the only
 * part this code ever modifies.
 */
#include "pkcore.h"

#include <stdlib.h>
#include <string.h>

#define SECTION_SIZE 0x1000
#define SECTIONS_PER_SLOT 14
#define SLOT_SIZE (SECTION_SIZE * SECTIONS_PER_SLOT)
#define MIN_SAVE_SIZE (SLOT_SIZE * 2)
#define SIGNATURE 0x08012025u
#define CFRU_SIGNATURE 0x01121999u
#define FOOTER_ID 0xFF4
#define FOOTER_CHECKSUM 0xFF6
#define FOOTER_SIGNATURE 0xFF8
#define FOOTER_COUNTER 0xFFC

#define PC_FIRST_SECTION 5
#define PC_SECTION_COUNT 9
#define PC_CHUNK 3968
#define PC_LAST_CHUNK 2000
#define PC_SIZE (PC_CHUNK * 8 + PC_LAST_CHUNK) /* 33744 */
#define PC_MONS_OFFSET 4
#define PC_NAMES_OFFSET (PC_MONS_OFFSET + PK_BOX_COUNT * PK_BOX_SLOTS * PK_BOX_MON_SIZE)

/* CFRU's expanded PC (Unbound): the storage spans whole sections (0xFF0 bytes each, the last 0x450), its
 * creature are 58-byte records in the clear (Compressedcreature), 19 boxes in place (the other 6 are elsewhere, left
 * alone). The bank sees them as ordinary 80-byte structures, converted both ways. */
#define CFRU_CHUNK 0xFF0
#define CFRU_LAST_CHUNK 0x450
#define CFRU_RECORD 58
#define CFRU_BOXES 19
#define CFRU_NAMES_OFFSET 0x8344

struct PKSave {
	uint8_t* data;
	size_t size;
	int slot; /* active slot: 0 or 1 */
	int sectionIndex[SECTIONS_PER_SLOT]; /* section id -> physical index inside the slot */
	uint8_t pc[PC_SIZE];
	bool pcDirty;
	bool cfru;
	uint8_t movePP[1024]; /* CFRU: each move's base PP (from the ROM; pk_save_cfru_rom) */
	uint8_t shown[PK_BOX_MON_SIZE]; /* CFRU: the last record shown as an 80-byte structure */
};

static uint16_t rd16(const uint8_t* p) {
	return (uint16_t) (p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t* p) {
	return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24);
}

static void wr16(uint8_t* p, uint16_t v) {
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
}

static uint16_t section_checksum(const uint8_t* data, size_t size) {
	uint32_t sum = 0;
	for (size_t i = 0; i + 4 <= size; i += 4) {
		sum += rd32(data + i);
	}
	return (uint16_t) ((sum >> 16) + (sum & 0xFFFF));
}

static size_t pc_chunk_size_for(bool cfru, int pcIndex) {
	if (cfru)
		return pcIndex == PC_SECTION_COUNT - 1 ? CFRU_LAST_CHUNK : CFRU_CHUNK;
	return pcIndex == PC_SECTION_COUNT - 1 ? PC_LAST_CHUNK : PC_CHUNK;
}

/* Checks one slot; fills index[] and the save counter. */
static bool read_slot(const uint8_t* data, int slot, int index[SECTIONS_PER_SLOT], uint32_t* counter) {
	bool seen[SECTIONS_PER_SLOT] = { false };
	const uint8_t* base = data + (size_t) slot * SLOT_SIZE;
	for (int i = 0; i < SECTIONS_PER_SLOT; ++i) {
		const uint8_t* section = base + (size_t) i * SECTION_SIZE;
		uint32_t sig = rd32(section + FOOTER_SIGNATURE);
		if (sig != SIGNATURE && sig != CFRU_SIGNATURE) { /* CFRU (Unbound) signs its sections its own way */
			return false;
		}
		uint16_t id = rd16(section + FOOTER_ID);
		if (id >= SECTIONS_PER_SLOT || seen[id]) {
			return false;
		}
		seen[id] = true;
		index[id] = i;
		if (id == 0) {
			*counter = rd32(section + FOOTER_COUNTER);
		}
	}
	return true;
}

static const uint8_t* section_ptr(const PKSave* save, int id) {
	return save->data + (size_t) save->slot * SLOT_SIZE + (size_t) save->sectionIndex[id] * SECTION_SIZE;
}

static PKSave* open_as(const uint8_t* data, size_t size, int* err, bool cfru);

PKSave* pk_save_open(const uint8_t* data, size_t size, int* err) {
	PKSave* save = open_as(data, size, err, false);
	if (!save && err && *err == PK_ERR_CHECKSUM) { /* not the vanilla PC: CFRU's (Unbound)? */
		int again = PK_OK;
		save = open_as(data, size, &again, true);
		if (save)
			*err = PK_OK;
	}
	return save;
}

static PKSave* open_as(const uint8_t* data, size_t size, int* err, bool cfru) {
	int dummy;
	if (!err) {
		err = &dummy;
	}
	*err = PK_OK;
	if (!data || size < MIN_SAVE_SIZE) {
		*err = PK_ERR_SIZE;
		return NULL;
	}

	int index[2][SECTIONS_PER_SLOT];
	uint32_t counter[2] = { 0, 0 };
	bool ok[2];
	ok[0] = read_slot(data, 0, index[0], &counter[0]);
	ok[1] = read_slot(data, 1, index[1], &counter[1]);
	if (!ok[0] && !ok[1]) {
		*err = PK_ERR_NO_SLOT;
		return NULL;
	}
	int slot;
	if (ok[0] && ok[1]) {
		slot = counter[1] > counter[0] ? 1 : 0;
	} else {
		slot = ok[0] ? 0 : 1;
	}

	PKSave* save = calloc(1, sizeof(*save));
	if (!save) {
		*err = PK_ERR_MEMORY;
		return NULL;
	}
	save->data = malloc(size);
	if (!save->data) {
		free(save);
		*err = PK_ERR_MEMORY;
		return NULL;
	}
	memcpy(save->data, data, size);
	save->size = size;
	save->slot = slot;
	memcpy(save->sectionIndex, index[slot], sizeof(save->sectionIndex));
	save->cfru = cfru;

	/* Rebuild the PC buffer and make sure the layout is the one we know:
	 * if the checksums do not match, we refuse to work on this file. */
	size_t offset = 0;
	for (int i = 0; i < PC_SECTION_COUNT; ++i) {
		const uint8_t* section = section_ptr(save, PC_FIRST_SECTION + i);
		size_t chunk = pc_chunk_size_for(cfru, i);
		if (section_checksum(section, chunk) != rd16(section + FOOTER_CHECKSUM)) {
			pk_save_free(save);
			*err = PK_ERR_CHECKSUM;
			return NULL;
		}
		memcpy(save->pc + offset, section, chunk);
		offset += chunk;
	}
	return save;
}

void pk_save_free(PKSave* save) {
	if (!save) {
		return;
	}
	free(save->data);
	free(save);
}

int pk_save_game(const PKSave* save) {
	if (!save) {
		return PK_GAME_UNKNOWN;
	}
	uint32_t code = rd32(section_ptr(save, 0) + 0xAC);
	if (code == 0) {
		return PK_GAME_RS;
	}
	if (code == 1) {
		return PK_GAME_FRLG;
	}
	return PK_GAME_EMERALD;
}

void pk_save_trainer_name(const PKSave* save, char* out, size_t outSize) {
	if (!save) {
		if (out && outSize) {
			out[0] = '\0';
		}
		return;
	}
	pk_text_decode(section_ptr(save, 0), 7, out, outSize);
}

void pk_save_trainer_raw(const PKSave* save, uint8_t name[8], bool* female) {
	const uint8_t* s = save ? section_ptr(save, 0) : NULL;
	if (!s) {
		memset(name, 0xFF, 8);
		*female = false;
		return;
	}
	memcpy(name, s, 8);
	*female = s[8] == 1;
}

uint32_t pk_save_trainer_id(const PKSave* save) {
	return save ? rd32(section_ptr(save, 0) + 0x0A) : 0;
}

uint32_t pk_save_play_time(const PKSave* save) {
	if (!save) {
		return 0;
	}
	const uint8_t* s = section_ptr(save, 0);
	return ((uint32_t) rd16(s + 0x0E) << 16) | s[0x10];
}

int pk_save_box_count(const PKSave* save) { return save && save->cfru ? CFRU_BOXES : PK_BOX_COUNT; }

bool pk_save_is_cfru(const PKSave* save) { return save && save->cfru; }

static bool slot_in(const PKSave* save, int box, int slot) {
	return box >= 0 && box < pk_save_box_count(save) && slot >= 0 && slot < PK_BOX_SLOTS;
}

static size_t mon_offset_in(const PKSave* save, int box, int slot) {
	size_t record = save->cfru ? CFRU_RECORD : PK_BOX_MON_SIZE;
	return PC_MONS_OFFSET + ((size_t) box * PK_BOX_SLOTS + (size_t) slot) * record;
}

static bool slot_empty(const PKSave* save, int box, int slot) {
	const uint8_t* at = save->pc + mon_offset_in(save, box, slot);
	return save->cfru ? rd16(at + 0x1C) == 0 : pk_mon_is_empty(at);
}

/* ---- CFRU's 58-byte records <-> 80-byte structures ---- */

static void wr32le(uint8_t* p, uint32_t v) {
	p[0] = (uint8_t) v, p[1] = (uint8_t) (v >> 8), p[2] = (uint8_t) (v >> 16), p[3] = (uint8_t) (v >> 24);
}

static const uint8_t kOrderSave[24][4] = {
	{ 0, 1, 2, 3 }, { 0, 1, 3, 2 }, { 0, 2, 1, 3 }, { 0, 3, 1, 2 }, { 0, 2, 3, 1 }, { 0, 3, 2, 1 },
	{ 1, 0, 2, 3 }, { 1, 0, 3, 2 }, { 2, 0, 1, 3 }, { 3, 0, 1, 2 }, { 2, 0, 3, 1 }, { 3, 0, 2, 1 },
	{ 1, 2, 0, 3 }, { 1, 3, 0, 2 }, { 2, 1, 0, 3 }, { 3, 1, 0, 2 }, { 2, 3, 0, 1 }, { 3, 2, 0, 1 },
	{ 1, 2, 3, 0 }, { 1, 3, 2, 0 }, { 2, 1, 3, 0 }, { 3, 1, 2, 0 }, { 2, 3, 1, 0 }, { 3, 2, 1, 0 },
};

/* Record -> structure: CFRU keeps no PP (the ROM's base PP with the bonuses), contest stats or ribbons; its ball is
 * its own byte (0 Master Ball...: the games' item number less one). */
static void cfru_expand(const PKSave* save, const uint8_t* r, uint8_t out[PK_BOX_MON_SIZE]) {
	memset(out, 0, PK_BOX_MON_SIZE);
	if (!rd16(r + 0x1C))
		return;
	memcpy(out, r, 0x1C); /* personality, OT id, nickname, language, flags, OT name, markings */
	out[19] |= 0x02; /* has a species */
	uint8_t data[48] = { 0 };
	uint32_t pid = rd32(r);
	const uint8_t* order = kOrderSave[pid % 24];
	uint8_t *growth = data + order[0] * 12, *attacks = data + order[1] * 12, *evs = data + order[2] * 12,
	        *misc = data + order[3] * 12;
	memcpy(growth, r + 0x1C, 8); /* species, item, experience */
	growth[8] = r[0x24]; /* PP bonuses */
	growth[9] = r[0x25]; /* friendship */
	uint64_t packed = 0;
	for (int i = 0; i < 5; i++)
		packed |= (uint64_t) r[0x27 + i] << (8 * i);
	for (int i = 0; i < 4; i++) {
		unsigned move = (unsigned) (packed >> (10 * i) & 0x3FF);
		wr16(attacks + 2 * i, (uint16_t) move);
		unsigned base = move ? save->movePP[move] : 0, up = r[0x24] >> (2 * i) & 3;
		attacks[8 + i] = (uint8_t) (base + base * up / 5);
	}
	memcpy(evs, r + 0x2C, 6);
	misc[0] = r[0x32]; /* Pokérus */
	misc[1] = r[0x33]; /* met location */
	uint16_t origins = rd16(r + 0x34) & ~(uint16_t) (0xF << 11);
	unsigned ball = r[0x26] < 12 ? r[0x26] + 1u : 4u; /* past Premier Ball: a Poké Ball for the other games */
	wr16(misc + 2, (uint16_t) (origins | ball << 11));
	memcpy(misc + 4, r + 0x36, 4); /* IVs, egg, ability */
	uint16_t sum = 0;
	for (int i = 0; i < 48; i += 2)
		sum = (uint16_t) (sum + rd16(data + i));
	wr16(out + 28, sum);
	uint32_t key = pid ^ rd32(r + 4);
	for (int i = 0; i < 48; i += 4)
		wr32le(out + 32 + i, rd32(data + i) ^ key);
}

/* Structure -> record; false when it doesn't fit (a move past 1023). */
static bool cfru_pack(const uint8_t raw[PK_BOX_MON_SIZE], uint8_t r[CFRU_RECORD]) {
	uint8_t data[48];
	uint32_t pid = rd32(raw), key = pid ^ rd32(raw + 4);
	for (int i = 0; i < 48; i += 4)
		wr32le(data + i, rd32(raw + 32 + i) ^ key);
	const uint8_t* order = kOrderSave[pid % 24];
	const uint8_t *growth = data + order[0] * 12, *attacks = data + order[1] * 12, *evs = data + order[2] * 12,
	              *misc = data + order[3] * 12;
	memset(r, 0, CFRU_RECORD);
	memcpy(r, raw, 0x1C);
	memcpy(r + 0x1C, growth, 8);
	r[0x24] = growth[8];
	r[0x25] = growth[9];
	uint16_t origins = rd16(misc + 2);
	unsigned ball = origins >> 11 & 0xF;
	r[0x26] = (uint8_t) (ball ? ball - 1 : 3);
	uint64_t packed = 0;
	for (int i = 0; i < 4; i++) {
		unsigned move = rd16(attacks + 2 * i);
		if (move > 0x3FF)
			return false;
		packed |= (uint64_t) move << (10 * i);
	}
	for (int i = 0; i < 5; i++)
		r[0x27 + i] = (uint8_t) (packed >> (8 * i));
	memcpy(r + 0x2C, evs, 6);
	r[0x32] = misc[0];
	r[0x33] = misc[1];
	wr16(r + 0x34, (uint16_t) (origins & ~(uint16_t) (0xF << 11)));
	memcpy(r + 0x36, misc + 4, 4);
	return true;
}

void pk_save_cfru_rom(PKSave* save, const uint8_t* rom, size_t size) {
	if (!save || !save->cfru || !rom)
		return;
	/* The battle moves (12 bytes each, the PP at +4): Pound, Karate Chop's PP and Double Slap where they start. */
	static const uint8_t pound[4] = { 40, 0, 100, 35 }, slap[4] = { 15, 0, 85, 10 };
	for (size_t o = 0; o + 12 * 1024 <= size; o++) {
		if (memcmp(rom + o + 12 + 1, pound, 4) || rom[o + 24 + 4] != 25 || memcmp(rom + o + 36 + 1, slap, 4))
			continue;
		for (int m = 0; m < 1024; m++)
			save->movePP[m] = rom[o + 12 * (size_t) m + 4];
		return;
	}
}

const uint8_t* pk_save_box_mon(const PKSave* save, int box, int slot) {
	if (!save || !slot_in(save, box, slot)) {
		return NULL;
	}
	if (save->cfru) {
		PKSave* s = (PKSave*) save; /* the shown copy only */
		cfru_expand(save, save->pc + mon_offset_in(save, box, slot), s->shown);
		return s->shown;
	}
	return save->pc + mon_offset_in(save, box, slot);
}

void pk_save_box_name(const PKSave* save, int box, char* out, size_t outSize) {
	if (!save || box < 0 || box >= pk_save_box_count(save)) {
		if (out && outSize) {
			out[0] = '\0';
		}
		return;
	}
	size_t at = !save->cfru ? PC_NAMES_OFFSET + (size_t) box * 9
	            : box < PK_BOX_COUNT ? CFRU_NAMES_OFFSET + (size_t) box * 9
	                                 : CFRU_NAMES_OFFSET - (size_t) (box - PK_BOX_COUNT + 1) * 9;
	pk_text_decode(save->pc + at, 9, out, outSize);
}

int pk_save_put_box_mon(PKSave* save, int box, int slot, const uint8_t* raw80) {
	if (!save || !slot_in(save, box, slot)) {
		return PK_ERR_RANGE;
	}
	PKMon mon;
	if (!raw80 || !pk_mon_decode(raw80, PK_BOX_MON_SIZE, &mon)) {
		return PK_ERR_INVALID_MON;
	}
	if (!slot_empty(save, box, slot)) {
		return PK_ERR_OCCUPIED;
	}
	uint8_t* dest = save->pc + mon_offset_in(save, box, slot);
	if (save->cfru) {
		uint8_t r[CFRU_RECORD];
		if (!cfru_pack(raw80, r))
			return PK_ERR_INVALID_MON;
		memcpy(dest, r, CFRU_RECORD);
	} else {
		memcpy(dest, raw80, PK_BOX_MON_SIZE);
	}
	save->pcDirty = true;
	return PK_OK;
}

int pk_save_clear_box_mon(PKSave* save, int box, int slot) {
	if (!save || !slot_in(save, box, slot)) {
		return PK_ERR_RANGE;
	}
	memset(save->pc + mon_offset_in(save, box, slot), 0, save->cfru ? CFRU_RECORD : PK_BOX_MON_SIZE);
	save->pcDirty = true;
	return PK_OK;
}

bool pk_save_first_empty(const PKSave* save, int* box, int* slot) {
	if (!save) {
		return false;
	}
	for (int b = 0; b < pk_save_box_count(save); ++b) {
		for (int s = 0; s < PK_BOX_SLOTS; ++s) {
			if (slot_empty(save, b, s)) {
				if (box) {
					*box = b;
				}
				if (slot) {
					*slot = s;
				}
				return true;
			}
		}
	}
	return false;
}

size_t pk_save_size(const PKSave* save) {
	return save ? save->size : 0;
}

size_t pk_save_write(const PKSave* save, uint8_t* out, size_t outSize) {
	if (!save || !out || outSize < save->size) {
		return 0;
	}
	memcpy(out, save->data, save->size);
	if (save->pcDirty) {
		size_t offset = 0;
		for (int i = 0; i < PC_SECTION_COUNT; ++i) {
			size_t physical = (size_t) save->slot * SLOT_SIZE +
			                  (size_t) save->sectionIndex[PC_FIRST_SECTION + i] * SECTION_SIZE;
			uint8_t* section = out + physical;
			size_t chunk = pc_chunk_size_for(save->cfru, i);
			memcpy(section, save->pc + offset, chunk);
			wr16(section + FOOTER_CHECKSUM, section_checksum(section, chunk));
			offset += chunk;
		}
	}
	return save->size;
}

/* ---------- Team and dex ---------- */

int pk_save_party(const PKSave* save, uint8_t* out) {
	if (!save || !out) return 0;
	/* CFRU (Unbound) is FireRed's, whatever its game code says */
	bool frlg = pk_save_game(save) == PK_GAME_FRLG || save->cfru;
	const uint8_t* block = section_ptr(save, 1);
	unsigned count = rd32(block + (frlg ? 0x34 : 0x234));
	if (count > 6) return 0;
	int n = 0;
	for (unsigned i = 0; i < count; ++i) {
		const uint8_t* mon = block + (frlg ? 0x38 : 0x238) + i * PK_PARTY_MON_SIZE;
		uint8_t sealed[PK_PARTY_MON_SIZE];
		if (save->cfru) { /* CFRU's party: in plain text, growth / attacks / EVs / misc in that order, no checksum */
			memcpy(sealed, mon, PK_PARTY_MON_SIZE);
			uint8_t data[48];
			uint32_t pid = rd32(mon);
			const uint8_t* order = kOrderSave[pid % 24];
			for (int k = 0; k < 4; k++)
				memcpy(data + order[k] * 12, mon + 32 + k * 12, 12);
			uint16_t sum = 0;
			for (int k = 0; k < 48; k += 2)
				sum = (uint16_t) (sum + rd16(data + k));
			wr16(sealed + 28, sum);
			uint32_t key = pid ^ rd32(mon + 4);
			for (int k = 0; k < 48; k += 4)
				wr32le(sealed + 32 + k, rd32(data + k) ^ key);
			mon = sealed;
		}
		PKMon decoded;
		if (!pk_mon_decode(mon, PK_PARTY_MON_SIZE, &decoded)) continue;
		memcpy(out + (size_t) n * PK_PARTY_MON_SIZE, mon, PK_PARTY_MON_SIZE);
		++n;
	}
	return n;
}

bool pk_save_dex(const PKSave* save, uint8_t caught[PK_DEX_FLAG_BYTES], uint8_t seen[PK_DEX_FLAG_BYTES]) {
	if (!save) return false;
	memset(caught, 0, PK_DEX_FLAG_BYTES);
	memset(seen, 0, PK_DEX_FLAG_BYTES);
	if (save->cfru) {
		/* CFRU (Unbound): its own flags by National number in SaveBlock1 (its first section): seen at 0x310, caught
		 * at 0x38D, 125 bytes each (gamedata unbound.toml's dexSeenOff / dexCaughtOff) */
		const uint8_t* sb1 = section_ptr(save, 1);
		int n = PK_DEX_FLAG_BYTES < 125 ? PK_DEX_FLAG_BYTES : 125;
		for (int i = 0; i < n; ++i) {
			caught[i] = sb1[0x38D + i];
			seen[i] = sb1[0x310 + i] | caught[i];
		}
		return true;
	}
	const uint8_t* block = section_ptr(save, 0);
	/* 386 species: 49 bytes, the last one with two bits used */
	for (int i = 0; i < 49; ++i) {
		caught[i] = block[0x28 + i];
		seen[i] = block[0x5C + i] | caught[i];
	}
	caught[48] &= 0x03;
	seen[48] &= 0x03;
	return true;
}
