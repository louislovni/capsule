/* Tests of the DS (generations 4 and 5) structure and save code.
 *
 * Sample creature in tests/data come from PKHeX's test suite (GPL v3); they are
 * stored decrypted, so they are encrypted here the way the games store them.
 * Saves are synthetic: built with the layouts and checksums, then checked
 * against an independent reading of the bytes.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pkcore.h"

static int failures = 0;
#define CHECK(cond)                                                              \
	do {                                                                         \
		if (!(cond)) {                                                           \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
			++failures;                                                          \
		}                                                                        \
	} while (0)

static uint16_t rd16(const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) { return rd16(p) | ((uint32_t) rd16(p + 2) << 16); }
static void wr16(uint8_t* p, uint16_t v) {
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
}
static void wr32(uint8_t* p, uint32_t v) {
	wr16(p, (uint16_t) v);
	wr16(p + 2, (uint16_t) (v >> 16));
}

/* Independent CRC-16-CCITT (bitwise, polynomial 0x1021, initial 0xFFFF). */
static uint16_t crc_ref(const uint8_t* data, size_t size) {
	uint16_t crc = 0xFFFF;
	for (size_t i = 0; i < size; ++i) {
		crc ^= (uint16_t) (data[i] << 8);
		for (int b = 0; b < 8; ++b) crc = (uint16_t) ((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
	}
	return crc;
}

/* Block positions of PKHeX (PokeCrypto.BlockPosition): where block i is stored. */
static const uint8_t kPos[24][4] = {
	{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1},
	{1, 0, 2, 3}, {1, 0, 3, 2}, {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1},
	{1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2}, {2, 3, 0, 1}, {3, 2, 0, 1},
	{1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

/* Decrypted (PKHeX file) to stored form. */
static void pack(const uint8_t* plain, uint8_t* out) {
	unsigned sv = ((rd32(plain) >> 13) & 31) % 24;
	memcpy(out, plain, 8);
	for (int b = 0; b < 4; ++b) memcpy(out + 8 + 32 * kPos[sv][b], plain + 8 + 32 * b, 32);
	uint32_t seed = rd16(plain + 6);
	for (int i = 0; i < 64; ++i) {
		seed = seed * 0x41C64E6Du + 0x6073u;
		uint8_t* p = out + 8 + 2 * i;
		wr16(p, (uint16_t) (rd16(p) ^ (seed >> 16)));
	}
}

static bool load(const char* name, uint8_t* plain) {
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", TEST_DATA, name);
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	size_t n = fread(plain, 1, PK_NDS_MON_SIZE, f);
	fclose(f);
	return n == PK_NDS_MON_SIZE;
}

static void test_samples(uint8_t* mon4, uint8_t* mon5) {
	struct { const char* file; int gen; unsigned species; } samples[] = {
		{"egg236.pk4", 4, 236}, {"roserade407.pk4", 4, 407}, {"haxorus612.pk5", 5, 612}, {"cottonee546.pk5", 5, 546},
	};
	for (size_t i = 0; i < 4; ++i) {
		uint8_t plain[PK_NDS_MON_SIZE], stored[PK_NDS_MON_SIZE];
		CHECK(load(samples[i].file, plain));
		pack(plain, stored);
		PKNDSMon mon;
		CHECK(pk_nds_mon_decode(samples[i].gen, stored, sizeof(stored), &mon));
		CHECK(mon.species == samples[i].species);
		CHECK(!pk_nds_mon_is_empty(stored));
		printf("  %s: %s \"%s\" OT \"%s\" lv %u nature %u ability %s ball %s met %s egg=%d shiny=%d\n",
		       samples[i].file, pk_nds_species_name(mon.species), mon.nickname, mon.otName,
		       pk_nds_level(mon.species, mon.experience), mon.nature, pk_nds_ability_name(mon.ability),
		       pk_nds_ball_name(mon.ball) ? pk_nds_ball_name(mon.ball) : "?",
		       pk_nds_location_name(samples[i].gen, mon.metLocation) ? pk_nds_location_name(samples[i].gen, mon.metLocation) : "?",
		       mon.isEgg, mon.isShiny);
		if (i == 0) {
			CHECK(mon.isEgg);
			CHECK(strcmp(mon.nickname, "Oeuf") == 0 || strcmp(mon.nickname, "Œuf") == 0);
			memcpy(mon4, stored, PK_NDS_MON_SIZE);
		}
		if (i == 1) CHECK(strcmp(mon.nickname, "ROSERADE") == 0);
		if (i == 2) {
			CHECK(mon.isShiny);
			CHECK(strcmp(mon.nickname, "Haxorus") == 0);
			memcpy(mon5, stored, PK_NDS_MON_SIZE);
		}
		if (i == 3) CHECK(strchr(mon.otName, (char) 0xC3) != NULL); /* an accented letter, UTF-8 */
		/* A wrong generation is not a crash, and a damaged structure is refused. */
		stored[40] ^= 0x55;
		CHECK(!pk_nds_mon_decode(samples[i].gen, stored, sizeof(stored), &mon));
	}
	uint8_t empty[PK_NDS_MON_SIZE];
	pk_nds_empty_slot(empty);
	CHECK(pk_nds_mon_is_empty(empty));
	memset(empty, 0, sizeof(empty));
	CHECK(pk_nds_mon_is_empty(empty));
	/* Stats: a level 50 Garchomp (445) with perfect IVs and no EVs, neutral nature. */
	uint8_t ivs[6] = {31, 31, 31, 31, 31, 31}, evs[6] = {0};
	uint16_t stats[6];
	CHECK(pk_nds_calc_stats(445, ivs, evs, 50, 0, stats));
	CHECK(stats[0] == 183 && stats[1] == 150 && stats[3] == 122);
	CHECK(strcmp(pk_nds_species_name(445), "Carchacrok") == 0);
	CHECK(pk_nds_base[25].stats[2] == 30); /* Pikachu's generation 5 Defense */
	CHECK(pk_nds_base[183].type1 == 10 && pk_nds_base[183].type2 == 10); /* Marill: Water only before Fairy */
}

/* ---------- Synthetic saves ---------- */

typedef struct {
	int game;
	size_t gSize, sStart, sSize, footer, trainer, boxBase, boxStride;
	int boxes; /* 0: 18 */
} G4;

static const G4 kPt = {PK_NDS_PT, 0xCF2C, 0xCF2C, 0x121E4, 0x14, 0x68, 4, 0xFF0};
static const G4 kHGSS = {PK_NDS_HGSS, 0xF628, 0xF700, 0x12310, 0x10, 0x64, 0, 0x1000};
/* Origin HeartGold (hg-engine): its own block sizes, 24 boxes */
static const G4 kOrigin = {PK_NDS_HGSS, 0xF7CC, 0xF800, 0x18408, 0x10, 0x64, 0, 0x1000, 24};
/* hg-engine over the US HeartGold (Chaos Purple): Dex + 50 past ARCEUS's forms, 30 boxes */
static const G4 kChaos = {PK_NDS_HGSS, 0xFFA0, 0x10000, 0x1E4FC, 0x10, 0x64, 0, 0x1000, 30};

static void seal4(uint8_t* block, size_t size, size_t footer, uint32_t counter) {
	wr32(block + size - 0x14, counter);
	wr32(block + size - 0xC, (uint32_t) size);
	wr16(block + size - 2, crc_ref(block, size - footer));
}

static uint8_t* make_gen4(const G4* l, uint32_t newer) {
	uint8_t* sav = calloc(1, PK_NDS_SAVE_SIZE);
	for (int p = 0; p < 2; ++p) {
		uint8_t* part = sav + p * 0x40000;
		uint16_t name[] = {0x012B + 'L' - 'A', 0x0145 + 'u' - 'a', 0x0145 + 'c' - 'a', 0xFFFF}; /* "Luc" */
		for (int i = 0; i < 4; ++i) wr16(part + l->trainer + 2 * i, name[i]);
		wr16(part + l->trainer + 0x10, 12345);
		uint8_t* storage = part + l->sStart;
		for (int box = 0; box < (l->boxes ? l->boxes : 18); ++box)
			for (int slot = 0; slot < 30; ++slot)
				pk_nds_empty_slot(storage + l->boxBase + l->boxStride * box + PK_NDS_MON_SIZE * slot);
		uint32_t counter = (uint32_t) (p == (int) newer ? 10 : 9);
		seal4(part, l->gSize, l->footer, counter);
		seal4(storage, l->sSize, l->footer, counter);
	}
	return sav;
}

static bool storage_valid(const G4* l, const uint8_t* sav, int partition) {
	const uint8_t* s = sav + partition * 0x40000 + l->sStart;
	return crc_ref(s, l->sSize - l->footer) == rd16(s + l->sSize - 2);
}

static void test_gen4(const G4* l, const uint8_t* mon) {
	for (int newer = 0; newer < 2; ++newer) {
		uint8_t* sav = make_gen4(l, (uint32_t) newer);
		int err = -1;
		PKNDSSave* s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, &err);
		CHECK(s && err == PK_OK);
		if (!s) {
			free(sav);
			continue;
		}
		CHECK(pk_nds_save_game(s) == l->game && pk_nds_save_generation(s) == 4);
		char name[48];
		pk_nds_save_trainer_name(s, name, sizeof(name));
		CHECK(strcmp(name, "Luc") == 0);
		CHECK(pk_nds_save_trainer_id(s) == 12345);
		CHECK(pk_nds_box_count(s) == 18);
		int box = -1, slot = -1;
		CHECK(pk_nds_first_empty(s, &box, &slot) && box == 0 && slot == 0);
		CHECK(pk_nds_put_box_mon(s, 3, 7, mon) == PK_OK);
		CHECK(pk_nds_put_box_mon(s, 3, 7, mon) == PK_ERR_OCCUPIED);
		uint8_t out[PK_NDS_SAVE_SIZE];
		CHECK(pk_nds_save_write(s, out, sizeof(out)) == PK_NDS_SAVE_SIZE);
		pk_nds_save_free(s);

		/* The mon landed in the newest partition, whose checksum is right; the other is untouched. */
		CHECK(storage_valid(l, out, newer));
		CHECK(memcmp(out + (1 - newer) * 0x40000, sav + (1 - newer) * 0x40000, 0x40000) == 0);
		const uint8_t* at = out + newer * 0x40000 + l->sStart + l->boxBase + l->boxStride * 3 + PK_NDS_MON_SIZE * 7;
		CHECK(memcmp(at, mon, PK_NDS_MON_SIZE) == 0);
		if (l->game == PK_NDS_HGSS) CHECK(rd32(out + newer * 0x40000 + l->sStart + 0x12004) == 0x3FFFF);

		s = pk_nds_save_open(out, sizeof(out), &err);
		CHECK(s != NULL);
		if (s) {
			uint8_t raw[PK_NDS_MON_SIZE];
			CHECK(pk_nds_box_mon(s, 3, 7, raw) && memcmp(raw, mon, sizeof(raw)) == 0);
			CHECK(!pk_nds_box_mon(s, 3, 8, raw));
			CHECK(pk_nds_clear_box_mon(s, 3, 7) == PK_OK);
			CHECK(!pk_nds_box_mon(s, 3, 7, raw));
			CHECK(pk_nds_box_mon(s, 18, 0, raw) == false);
			CHECK(pk_nds_put_box_mon(s, 18, 0, mon) == PK_ERR_RANGE);
			pk_nds_save_free(s);
		}

		/* A damaged newest storage block: the older copy is used instead. */
		sav[newer * 0x40000 + l->sStart + 100] ^= 1;
		s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, &err);
		CHECK(s != NULL);
		if (s) {
			CHECK(pk_nds_put_box_mon(s, 0, 0, mon) == PK_OK);
			CHECK(pk_nds_save_write(s, out, sizeof(out)) == PK_NDS_SAVE_SIZE);
			CHECK(storage_valid(l, out, 1 - newer));
			pk_nds_save_free(s);
		}
		/* Both damaged: refused. */
		sav[(1 - newer) * 0x40000 + l->sStart + 100] ^= 1;
		s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, &err);
		CHECK(s == NULL && err == PK_ERR_CHECKSUM);
		free(sav);
	}
}

static uint8_t* make_gen5(int game, size_t mainSize, size_t infoLength) {
	uint8_t* sav = calloc(1, PK_NDS_SAVE_SIZE);
	size_t footer = mainSize - 0x100;
	const char* boxName = "Boîte";
	(void) boxName;
	uint16_t name[] = {'E', 0xE9, 'l', 'o', 0xFFFF}; /* "Éélo": UTF-16 */
	name[0] = 0xC9;
	for (int i = 0; i < 5; ++i) wr16(sav + 0x19400 + 4 + 2 * i, name[i]);
	wr16(sav + 0x19400 + 0x14, 54321);
	uint16_t box1[] = {'P', 'C', ' ', '1', 0xFFFF};
	for (int i = 0; i < 5; ++i) wr16(sav + 4 + 2 * i, box1[i]);
	sav[0] = 2; /* current box */
	sav[0x3DD] = 8; /* boxes unlocked */
	uint16_t crc = crc_ref(sav, 0x3E0);
	wr16(sav + 0x3E2, crc);
	wr16(sav + footer, crc);
	for (int box = 0; box < 24; ++box) {
		uint8_t* data = sav + 0x400 + 0x1000 * box;
		for (int slot = 0; slot < 30; ++slot) pk_nds_empty_slot(data + PK_NDS_MON_SIZE * slot);
		crc = crc_ref(data, 0xFF0);
		wr16(data + 0xFF2, crc);
		wr16(sav + footer + 2 + 2 * box, crc);
	}
	wr16(sav + footer + infoLength + 0xE, crc_ref(sav + footer, infoLength));
	(void) game;
	return sav;
}

static void test_gen5(int game, size_t mainSize, size_t infoLength, const uint8_t* mon5, const uint8_t* mon4) {
	uint8_t* sav = make_gen5(game, mainSize, infoLength);
	size_t footer = mainSize - 0x100;
	int err = -1;
	PKNDSSave* s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, &err);
	CHECK(s && err == PK_OK);
	if (!s) {
		free(sav);
		return;
	}
	CHECK(pk_nds_save_game(s) == game && pk_nds_save_generation(s) == 5);
	char name[48];
	pk_nds_save_trainer_name(s, name, sizeof(name));
	CHECK(strcmp(name, "\xC3\x89\xC3\xA9lo") == 0);
	CHECK(pk_nds_save_trainer_id(s) == 54321);
	CHECK(pk_nds_box_count(s) == 8);
	pk_nds_box_name(s, 0, name, sizeof(name));
	CHECK(strcmp(name, "PC 1") == 0);
	int box, slot;
	CHECK(pk_nds_first_empty(s, &box, &slot) && box == 2 && slot == 0);
	CHECK(pk_nds_put_box_mon(s, 8, 0, mon5) == PK_ERR_RANGE); /* locked box */
	CHECK(pk_nds_put_box_mon(s, 5, 29, mon5) == PK_OK);
	uint8_t out[PK_NDS_SAVE_SIZE];
	CHECK(pk_nds_save_write(s, out, sizeof(out)) == PK_NDS_SAVE_SIZE);
	pk_nds_save_free(s);

	const uint8_t* data = out + 0x400 + 0x1000 * 5;
	CHECK(memcmp(data + PK_NDS_MON_SIZE * 29, mon5, PK_NDS_MON_SIZE) == 0);
	CHECK(rd16(data + 0xFF2) == crc_ref(data, 0xFF0));
	CHECK(rd16(out + footer + 2 + 2 * 5) == crc_ref(data, 0xFF0));
	CHECK(rd16(out + footer + infoLength + 0xE) == crc_ref(out + footer, infoLength));
	/* Only box 5 and the checksum table changed. */
	size_t differing = 0;
	for (size_t i = 0; i < PK_NDS_SAVE_SIZE; ++i)
		if (out[i] != sav[i] && !(i >= 0x5400 && i < 0x6400) && !(i >= footer && i < footer + 0x100)) ++differing;
	CHECK(differing == 0);

	s = pk_nds_save_open(out, sizeof(out), &err);
	CHECK(s != NULL);
	if (s) {
		uint8_t raw[PK_NDS_MON_SIZE];
		CHECK(pk_nds_box_mon(s, 5, 29, raw) && memcmp(raw, mon5, sizeof(raw)) == 0);
		/* A generation 4 structure decodes in a generation 5 save (same format). */
		CHECK(pk_nds_put_box_mon(s, 0, 0, mon4) == PK_OK);
		pk_nds_save_free(s);
	}
	/* A damaged box block: refused. */
	out[0x400 + 10] ^= 1;
	s = pk_nds_save_open(out, sizeof(out), &err);
	CHECK(s == NULL && err == PK_ERR_CHECKSUM);
	/* Not a save at all. */
	memset(out, 0xFF, sizeof(out));
	s = pk_nds_save_open(out, sizeof(out), &err);
	CHECK(s == NULL && err == PK_ERR_NO_SLOT);
	s = pk_nds_save_open(out, 1000, &err);
	CHECK(s == NULL && err == PK_ERR_SIZE);
	free(sav);
}

/* Origin HeartGold: Dex numbers to 1025 (544 is Scolipede's line, not Chaos Purple's Victini), its regional forms by their
 * form bits, as its ROM numbers them (Slowbro's form 1 is the Galarian one). */
static void origin_mon(unsigned species, unsigned form, uint8_t* stored) {
	uint8_t plain[PK_NDS_MON_SIZE];
	CHECK(load("roserade407.pk4", plain));
	wr16(plain + 0x08, (uint16_t) species);
	plain[0x40] = (uint8_t) ((plain[0x40] & 7) | form << 3);
	uint16_t sum = 0;
	for (int i = 0x08; i < 0x88; i += 2) sum = (uint16_t) (sum + rd16(plain + i));
	wr16(plain + 6, sum);
	pack(plain, stored);
}

static void test_origin(void) {
	uint8_t* sav = make_gen4(&kOrigin, 0);
	int err = -1;
	PKNDSSave* s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, &err);
	CHECK(s && err == PK_OK && pk_nds_save_hg_engine(s) && pk_nds_box_count(s) == 24);
	if (!s) {
		free(sav);
		return;
	}
	struct { unsigned species, form, national; const char* name; } cases[] = {
		{544, 0, 544, "Scobolide"}, {494, 0, 494, "Victini"}, {19, 1, 19, "Rattata d'Alola"},
		{80, 1, 80, "Flagadoss de Galar"}, {80, 2, 80, "Flagadoss"}, {128, 3, 128, "Tauros de Paldea (Race Aquatique)"},
		{555, 3, 555, "Darumacho de Galar (Mode Transe)"}, {1025, 0, 1025, NULL},
	};
	for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
		uint8_t stored[PK_NDS_MON_SIZE], back[PK_NDS_MON_SIZE];
		origin_mon(cases[i].species, cases[i].form, stored);
		int box, slot;
		CHECK(pk_nds_first_empty(s, &box, &slot) && pk_nds_put_box_mon(s, box, slot, stored) == PK_OK);
		CHECK(pk_nds_box_mon(s, box, slot, back));
		PKNDSMon m;
		CHECK(pk_nds_save_mon_decode(s, back, sizeof back, &m) && m.species == cases[i].national);
		if (cases[i].name) {
			char name[96];
			pk_regional_full_name(name, sizeof name, pk_nds_species_name(m.species), m.regional, true);
			CHECK(strcmp(name, cases[i].name) == 0);
		}
	}
	/* past 1025: not Origin's */
	uint8_t stored[PK_NDS_MON_SIZE];
	origin_mon(1100, 0, stored);
	CHECK(pk_nds_put_box_mon(s, 23, 29, stored) == PK_ERR_INVALID_MON);
	/* English: before the name */
	char name[96];
	pk_regional_full_name(name, sizeof name, "Rattata", 1, false);
	CHECK(strcmp(name, "Alolan Rattata") == 0);
	pk_nds_save_free(s);
	free(sav);
}

static unsigned stored_species(const uint8_t* raw) {
	PKNDSMon m;
	return pk_nds_mon_decode(4, raw, PK_NDS_MON_SIZE, &m) ? m.storedSpecies : 0;
}
static unsigned stored_form(const uint8_t* raw) {
	PKNDSMon m;
	return pk_nds_mon_decode(4, raw, PK_NDS_MON_SIZE, &m) ? m.form : 99;
}

/* The bank's form: one creature alike from every game, each game's own ids and form numbers both ways. */
static void test_bank_form(void) {
	uint8_t *so = make_gen4(&kOrigin, 0), *sc = make_gen4(&kChaos, 0), *sr = make_gen4(&kHGSS, 0);
	PKNDSSave *o = pk_nds_save_open(so, PK_NDS_SAVE_SIZE, NULL), *c = pk_nds_save_open(sc, PK_NDS_SAVE_SIZE, NULL),
	          *r = pk_nds_save_open(sr, PK_NDS_SAVE_SIZE, NULL);
	CHECK(o && c && r && pk_nds_save_hg_engine(c) && pk_nds_box_count(c) == 30);
	if (o && c && r) {
		uint8_t raw[PK_NDS_MON_SIZE], bank[PK_NDS_MON_SIZE], back[PK_NDS_MON_SIZE];
		PKNDSMon m;
		/* Origin's Galarian Slowbro (its form 1) -> the bank's (form 2, the official one) -> Origin's again */
		origin_mon(80, 1, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && stored_form(bank) == 2);
		CHECK(pk_nds_mon_decode(4, bank, sizeof bank, &m) && m.species == 80 && m.regional);
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && stored_form(back) == 1);
		CHECK(pk_nds_save_mon_decode(o, back, sizeof back, &m) && m.species == 80 && m.regional);
		/* ... not into a retail game, nor Chaos Purple (its forms aren't known here) */
		CHECK(pk_nds_save_give(r, bank, back) == PK_ERR_INVALID_MON);
		CHECK(pk_nds_save_give(c, bank, back) == PK_ERR_INVALID_MON);
		/* Origin's Mega Slowbro (its form 2, officially the Galarian one's): the species' own form in the bank */
		origin_mon(80, 2, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && stored_form(bank) == 0);
		CHECK(pk_nds_mon_decode(4, bank, sizeof bank, &m) && !m.regional);
		/* Chaos Purple's Scolipede line (594 = 544 + 50) -> the bank's 544 -> Origin's 544, Chaos's 594 */
		origin_mon(594, 0, raw);
		CHECK(pk_nds_save_take(c, raw, bank) == PK_OK && stored_species(bank) == 544);
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && stored_species(back) == 544);
		CHECK(pk_nds_save_give(c, bank, back) == PK_OK && stored_species(back) == 594);
		CHECK(pk_nds_save_give(r, bank, back) == PK_ERR_INVALID_MON);
		int box, slot;
		CHECK(pk_nds_first_empty(c, &box, &slot) && pk_nds_put_box_mon(c, box, slot, back) == PK_OK);
		CHECK(pk_nds_box_mon(c, box, slot, raw) && pk_nds_save_mon_decode(c, raw, sizeof raw, &m) && m.species == 544);
		/* a Chaos Purple form (494 .. 543): the bank can't tell it */
		origin_mon(500, 0, raw);
		CHECK(pk_nds_save_take(c, raw, bank) == PK_ERR_INVALID_MON);
		CHECK(pk_nds_save_mon_decode(c, raw, sizeof raw, &m) && m.species == 0);
		/* a retail creature: the same everywhere */
		origin_mon(407, 0, raw);
		CHECK(pk_nds_save_take(r, raw, bank) == PK_OK && !memcmp(bank, raw, sizeof raw));
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && !memcmp(back, raw, sizeof raw));
		CHECK(pk_nds_save_give(c, bank, back) == PK_OK && !memcmp(back, raw, sizeof raw));
		/* Origin's other forms of retail species: not into a retail game */
		origin_mon(25, 1, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && pk_nds_save_give(r, bank, back) == PK_ERR_INVALID_MON);
		origin_mon(201, 3, raw); /* an Unown letter: fine */
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && pk_nds_save_give(r, bank, back) == PK_OK);
	}
	pk_nds_save_free(o);
	pk_nds_save_free(c);
	pk_nds_save_free(r);
	free(so);
	free(sc);
	free(sr);
}

static void origin_mon_item(unsigned species, unsigned form, unsigned item, uint8_t* stored) {
	uint8_t plain[PK_NDS_MON_SIZE];
	CHECK(load("roserade407.pk4", plain));
	wr16(plain + 0x08, (uint16_t) species);
	wr16(plain + 0x0A, (uint16_t) item);
	plain[0x40] = (uint8_t) ((plain[0x40] & 7) | form << 3);
	uint16_t sum = 0;
	for (int i = 0x08; i < 0x88; i += 2) sum = (uint16_t) (sum + rd16(plain + i));
	wr16(plain + 6, sum);
	pack(plain, stored);
}
static unsigned held(const uint8_t* raw) {
	PKNDSMon m;
	return pk_nds_mon_decode(4, raw, PK_NDS_MON_SIZE, &m) ? m.heldItem : 0xFFFF;
}

/* Held items: each game's numbers, an item one game hasn't never dropped nor turned into another. */
static void test_bank_items(void) {
	uint8_t *so = make_gen4(&kOrigin, 0), *sc = make_gen4(&kChaos, 0), *sr = make_gen4(&kHGSS, 0);
	PKNDSSave *o = pk_nds_save_open(so, PK_NDS_SAVE_SIZE, NULL), *c = pk_nds_save_open(sc, PK_NDS_SAVE_SIZE, NULL),
	          *r = pk_nds_save_open(sr, PK_NDS_SAVE_SIZE, NULL);
	CHECK(o && c && r);
	if (o && c && r) {
		uint8_t raw[PK_NDS_MON_SIZE], bank[PK_NDS_MON_SIZE], back[PK_NDS_MON_SIZE];
		/* Origin's Charizardite (325, the Reaper Cloth's number in HeartGold): Origin's own in the bank, back to Origin,
		 * refused by HeartGold and Chaos Purple */
		origin_mon_item(6, 0, 325, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && held(bank) == (0x8000u | 325));
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && held(back) == 325 && !memcmp(back, raw, sizeof raw));
		CHECK(pk_nds_save_give(r, bank, back) == PK_ERR_ITEM);
		CHECK(pk_nds_save_give(c, bank, back) == PK_ERR_ITEM);
		/* Origin's Eviolite (110, the Oval Stone's number): the official 538; not in HeartGold (to 536) */
		origin_mon_item(25, 0, 110, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && held(bank) == 538);
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && held(back) == 110);
		CHECK(pk_nds_save_give(r, bank, back) == PK_ERR_ITEM);
		/* HeartGold's Oval Stone (110): the same in the bank, not Origin's Eviolite: Origin hasn't it */
		origin_mon_item(25, 0, 110, raw);
		CHECK(pk_nds_save_take(r, raw, bank) == PK_OK && held(bank) == 110);
		CHECK(pk_nds_save_give(o, bank, back) == PK_ERR_ITEM);
		/* a Leftovers (234): the same everywhere */
		origin_mon_item(25, 0, 234, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && !memcmp(bank, raw, sizeof raw));
		CHECK(pk_nds_save_give(r, bank, back) == PK_OK && held(back) == 234);
		CHECK(pk_nds_save_give(c, bank, back) == PK_OK && held(back) == 234);
		/* Origin's second Air Balloon (576) and first (252): both the official 541 */
		origin_mon_item(25, 0, 576, raw);
		CHECK(pk_nds_save_take(o, raw, bank) == PK_OK && held(bank) == 541);
		CHECK(pk_nds_save_give(o, bank, back) == PK_OK && (held(back) == 252 || held(back) == 576));
	}
	pk_nds_save_free(o);
	pk_nds_save_free(c);
	pk_nds_save_free(r);
	free(so);
	free(sc);
	free(sr);
}

int main(void) {
	uint8_t mon4[PK_NDS_MON_SIZE], mon5[PK_NDS_MON_SIZE];
	test_samples(mon4, mon5);
	test_gen4(&kPt, mon4);
	test_origin();
	test_bank_form();
	test_bank_items();
	test_gen4(&kHGSS, mon4);
	/* A generation 5 creature is refused by a generation 4 save. */
	uint8_t* sav = make_gen4(&kPt, 0);
	PKNDSSave* s = pk_nds_save_open(sav, PK_NDS_SAVE_SIZE, NULL);
	CHECK(s && pk_nds_put_box_mon(s, 0, 0, mon5) == PK_ERR_INVALID_MON);
	pk_nds_save_free(s);
	free(sav);
	test_gen5(PK_NDS_BW, 0x24000, 0x8C, mon5, mon4);
	test_gen5(PK_NDS_B2W2, 0x26000, 0x94, mon5, mon4);
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("pknds: all tests passed\n");
	return 0;
}
