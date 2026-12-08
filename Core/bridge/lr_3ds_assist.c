/* lr_3ds_assist.h: the assistant's JSON for a Pokémon 3DS game (X / Y, Omega Ruby / Alpha Sapphire, then Sun / Moon as
 * far as their format is the same): the team as the game holds it in memory, else as it was last saved.
 *
 * The team: Gen 6's party records (260 bytes: the 232 of a stored monster, encrypted and shuffled, then its battle stats
 * encrypted too), six in a row. In memory they're found by their checksums (the FCRAM, a slice at each call, then the
 * place kept); in the save (Azahar's folder: data/00000001/main) they're at 0x14200 (X/Y, OR/AS). */
#include "lr_3ds_assist.h"
#include "lr_3ds_data.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PARTY_SIZE 0x104
#define STORED_SIZE 0xE8

static uint16_t u16(const uint8_t* p) { return (uint16_t) (p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

/* The blocks' order for each shuffle value (Gen 4 to 7; values 24-31 as 0-7) */
static const uint8_t BLOCKS[32][4] = {
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1}, {1, 0, 2, 3}, {1, 0, 3, 2},
    {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1}, {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2},
    {2, 3, 0, 1}, {3, 2, 0, 1}, {1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1}, {1, 0, 2, 3}, {1, 0, 3, 2},
};

static void crypt(uint8_t* p, int from, int to, uint32_t seed) {
	for (int i = from; i + 1 < to; i += 2) {
		seed = seed * 0x41C64E6Du + 0x6073u;
		p[i] ^= (uint8_t) (seed >> 16);
		p[i + 1] ^= (uint8_t) (seed >> 24);
	}
}

static bool checksum_ok(const uint8_t* p) {
	uint16_t sum = 0;
	for (int i = 8; i < STORED_SIZE; i += 2) sum = (uint16_t) (sum + u16(p + i));
	return sum == u16(p + 6);
}

/* A party record as it lies (encrypted) into out, plain; false when it isn't one (checksum, species, level) */
static bool decrypt_party(const uint8_t* in, uint8_t* out) {
	const uint32_t ec = u32(in);
	if (!ec || u16(in + 4) != 0) return false;
	uint8_t tmp[PARTY_SIZE];
	memcpy(tmp, in, PARTY_SIZE);
	crypt(tmp, 8, STORED_SIZE, ec);
	crypt(tmp, STORED_SIZE, PARTY_SIZE, ec);
	const uint8_t* order = BLOCKS[(ec >> 13) & 31];
	memcpy(out, tmp, PARTY_SIZE);
	for (int b = 0; b < 4; b++) memcpy(out + 8 + 56 * b, tmp + 8 + 56 * order[b], 56);
	if (!checksum_ok(out)) return false;
	const uint16_t species = u16(out + 0x08);
	const uint8_t level = out[0xEC];
	const uint16_t hp = u16(out + 0xF0), maxHp = u16(out + 0xF2);
	if (!(species >= 1 && species <= 807 && level >= 1 && level <= 100 && maxHp > 0 && hp <= maxHp)) return false;
	/* the battle stats must be this monster's: its max HP from its base, IV, EV and level (a stored copy's
	   following bytes, taken for them, don't add up) */
	if (species < LR3DS_SPECIES) {
		const int iv = (int) (u32(out + 0x74) & 31), ev = out[0x1E];
		const int want = species == 292 ? 1 : (2 * LR3DS_BASE[species][0] + iv + ev / 4) * level / 100 + level + 10;
		if (maxHp != want) return false;
	}
	return true;
}

/* ---- where the team is ---- */

static long partyAt = -1;     /* its offset in the memory, once found */
static size_t scanAt;         /* where the search goes on */
static const uint8_t* scanBase;

/* How many party records follow from p (up to 6), decrypted into out */
static int party_from(const uint8_t* p, size_t room, uint8_t out[6][PARTY_SIZE]) {
	int n = 0;
	while (n < 6 && (size_t) (n + 1) * PARTY_SIZE <= room && decrypt_party(p + n * PARTY_SIZE, out[n])) n++;
	return n;
}

static int team_in_memory(const uint8_t* ram, size_t size, uint8_t out[6][PARTY_SIZE]) {
	if (!ram || size < PARTY_SIZE * 6) return 0;
	if (scanBase != ram) scanBase = ram, partyAt = -1, scanAt = 0;
	if (partyAt >= 0) {
		const int n = party_from(ram + partyAt, size - (size_t) partyAt, out);
		if (n > 0) return n;
		partyAt = -1;
		scanAt = 0;
	}
	/* a slice at a time (the game runs on): 16 MB, each 4-byte place that could hold a record's start */
	const size_t end = scanAt + (16u << 20) < size - PARTY_SIZE * 6 ? scanAt + (16u << 20) : size - PARTY_SIZE * 6;
	uint8_t one[PARTY_SIZE];
	for (size_t at = scanAt; at < end; at += 4) {
		const uint8_t* p = ram + at;
		if (p[4] | p[5] || !(p[0] | p[1] | p[2] | p[3]) || !(p[6] | p[7])) continue;
		if (!decrypt_party(p, one)) continue;
		/* the team: the first of a run of records (the one before isn't one) */
		if (at >= PARTY_SIZE && decrypt_party(p - PARTY_SIZE, one)) continue;
		partyAt = (long) at;
		scanAt = 0;
		return party_from(p, size - at, out);
	}
	scanAt = end >= size - PARTY_SIZE * 6 ? 0 : end;
	return 0;
}

static int team_in_save(const char* userDir, uint64_t title, uint8_t out[6][PARTY_SIZE]) {
	char path[4096];
	snprintf(path, sizeof path,
	         "%s/sdmc/Nintendo 3DS/00000000000000000000000000000000/00000000000000000000000000000000/title/%08x/%08x/data/00000001/main",
	         userDir, (unsigned) (title >> 32), (unsigned) (title & 0xFFFFFFFFu));
	FILE* f = fopen(path, "rb");
	if (!f) return 0;
	uint8_t party[6 * PARTY_SIZE];
	int n = 0;
	if (fseek(f, 0x14200, SEEK_SET) == 0 && fread(party, 1, sizeof party, f) == sizeof party) n = party_from(party, sizeof party, out);
	fclose(f);
	return n;
}

/* ---- the JSON ---- */

typedef struct {
	char* p;
	int cap, len;
} Buf;

static void raw(Buf* b, const char* s) {
	const int n = (int) strlen(s);
	if (b->len + n < b->cap) memcpy(b->p + b->len, s, (size_t) n + 1);
	b->len += n;
}

static void fmt(Buf* b, const char* f, long long v) {
	char t[64];
	snprintf(t, sizeof t, f, v);
	raw(b, t);
}

static void str(Buf* b, const char* s) {
	raw(b, "\"");
	char t[8];
	for (; s && *s; s++) {
		const unsigned char c = (unsigned char) *s;
		if (c == '"' || c == '\\') t[0] = '\\', t[1] = (char) c, t[2] = 0;
		else if (c < 0x20) snprintf(t, sizeof t, "\\u%04x", c);
		else t[0] = (char) c, t[1] = 0;
		raw(b, t);
	}
	raw(b, "\"");
}

/* A nickname (UTF-16, up to 12) as UTF-8 */
static void nickname(const uint8_t* p, char* out, size_t cap) {
	size_t n = 0;
	for (int i = 0; i < 12; i++) {
		uint32_t c = u16(p + 2 * i);
		if (!c) break;
		if (c == 0xE08F) c = 0x2642; /* the games' ♂ */
		if (c == 0xE08E) c = 0x2640; /* ♀ */
		if (c < 0x80 && n + 1 < cap) out[n++] = (char) c;
		else if (c < 0x800 && n + 2 < cap) out[n++] = (char) (0xC0 | c >> 6), out[n++] = (char) (0x80 | (c & 63));
		else if (n + 3 < cap) out[n++] = (char) (0xE0 | c >> 12), out[n++] = (char) (0x80 | (c >> 6 & 63)), out[n++] = (char) (0x80 | (c & 63));
	}
	out[n] = 0;
}

static const char* item_name(uint16_t index) {
	for (size_t i = 0; i < sizeof LR3DS_ITEMS / sizeof LR3DS_ITEMS[0]; i++)
		if (LR3DS_ITEMS[i].index == index) return LR3DS_ITEMS[i].name;
	return NULL;
}

static void mon_json(Buf* b, const uint8_t* m) {
	const uint16_t species = u16(m + 0x08);
	const bool egg = (u32(m + 0x74) >> 30) & 1;
	const char* name = species < LR3DS_SPECIES ? LR3DS_SPECIES_FR[species] : "";
	fmt(b, "{\"species\":%lld", species);
	fmt(b, ",\"national\":%lld,\"name\":", egg ? 0 : species);
	str(b, egg ? "" : name);
	char nick[64];
	nickname(m + 0x40, nick, sizeof nick);
	raw(b, ",\"nickname\":");
	str(b, egg || !strcmp(nick, name) ? "" : nick);
	fmt(b, ",\"level\":%lld", m[0xEC]);
	fmt(b, ",\"hp\":%lld", u16(m + 0xF0));
	fmt(b, ",\"maxHp\":%lld,\"status\":", u16(m + 0xF2));
	const uint32_t status = u32(m + 0xE8);
	/* (the GBA / DS cores' labels) */
	str(b, (status & 7) ? "SLP" : (status & 0x20) ? "FRZ" : (status & 0x10) ? "BRN" : (status & 0x40) ? "PAR"
	       : (status & 0x80) ? "TOX" : (status & 0x08) ? "PSN" : "");
	const uint32_t pid = u32(m + 0x18);
	const unsigned shinyValue = (unsigned) (u16(m + 0x0C) ^ u16(m + 0x0E) ^ (pid >> 16) ^ (pid & 0xFFFF));
	raw(b, shinyValue < 16 ? ",\"shiny\":true" : ",\"shiny\":false");
	raw(b, egg ? ",\"egg\":true" : ",\"egg\":false");
	fmt(b, ",\"gender\":%lld", (m[0x1D] >> 1) & 3);
	const char* item = u16(m + 0x0A) ? item_name(u16(m + 0x0A)) : NULL;
	if (item) raw(b, ",\"item\":"), str(b, item);
	raw(b, ",\"moves\":[");
	int n = 0;
	for (int i = 0; i < 4; i++) {
		const uint16_t move = u16(m + 0x5A + 2 * i);
		if (!move) continue;
		raw(b, n++ ? ",{\"name\":" : "{\"name\":");
		str(b, move < LR3DS_MOVES ? LR3DS_MOVE_FR[move] : "?");
		fmt(b, ",\"pp\":%lld}", m[0x62 + i]);
	}
	raw(b, "]");
	if (!egg) {
		/* IVs, EVs and stats: HP, Atk, Def, Speed, Sp. Atk, Sp. Def (the records' own order) */
		const uint32_t iv = u32(m + 0x74);
		raw(b, ",\"ivs\":[");
		for (int i = 0; i < 6; i++) fmt(b, i ? ",%lld" : "%lld", (iv >> (5 * i)) & 31);
		raw(b, "],\"evs\":[");
		for (int i = 0; i < 6; i++) fmt(b, i ? ",%lld" : "%lld", m[0x1E + i]);
		raw(b, "],\"stats\":[");
		for (int i = 0; i < 6; i++) fmt(b, i ? ",%lld" : "%lld", u16(m + 0xF2 + 2 * i));
		raw(b, "]");
		const int nature = m[0x1C];
		if (nature < 25) {
			raw(b, ",\"nature\":");
			str(b, LR3DS_NATURE_FR[nature]);
			if (nature / 5 != nature % 5) fmt(b, ",\"natureUp\":%lld", 1 + nature / 5), fmt(b, ",\"natureDown\":%lld", 1 + nature % 5);
		}
		if (species < LR3DS_SPECIES) {
			const int t1 = LR3DS_TYPES[species][0], t2 = LR3DS_TYPES[species][1];
			raw(b, ",\"types\":[");
			str(b, LR3DS_TYPE_FR[t1]);
			if (t2 != t1) raw(b, ","), str(b, LR3DS_TYPE_FR[t2]);
			raw(b, "]");
		}
	}
	raw(b, "}");
}

static const char* game_name(uint64_t title) {
	switch ((uint32_t) title) {
	case 0x00055D00: return "Pokémon X";
	case 0x00055E00: return "Pokémon Y";
	case 0x0011C400: return "Pokémon Rubis Oméga";
	case 0x0011C500: return "Pokémon Saphir Alpha";
	case 0x00164800: return "Pokémon Soleil";
	case 0x00175E00: return "Pokémon Lune";
	case 0x001B5000: return "Pokémon Ultra-Soleil";
	case 0x001B5100: return "Pokémon Ultra-Lune";
	default: return "";
	}
}

int lr3ds_assist(const uint8_t* ram, size_t ramSize, const char* userDir, uint64_t title, char* out, int cap) {
	if (!out || cap < 64) return -1;
	static uint8_t team[6][PARTY_SIZE];
	int n = team_in_memory(ram, ramSize, team);
	if (n == 0 && userDir) n = team_in_save(userDir, title, team);
	if (n == 0) return -1;
	Buf b = {out, cap, 0};
	raw(&b, "{\"game\":");
	str(&b, game_name(title));
	raw(&b, ",\"place\":\"\",\"money\":-1,\"inBattle\":false,\"team\":[");
	for (int i = 0; i < n; i++) {
		if (i) raw(&b, ",");
		mon_json(&b, team[i]);
	}
	raw(&b, "],\"wild\":[],\"items\":[],\"itemsLeft\":0,\"missing\":0}");
	return b.len;
}
