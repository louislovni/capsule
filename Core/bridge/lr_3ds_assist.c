/* lr_3ds_assist.h: the assistant's JSON for a Pokémon 3DS game (X / Y, Omega Ruby / Alpha Sapphire, then Sun / Moon as
 * far as their format is the same): the team as the game holds it in memory, else as it was last saved.
 *
 * The team: Gen 6's party records (260 bytes: the 232 of a stored monster, encrypted and shuffled, then its battle stats
 * encrypted too), six in a row. In memory they're found by their checksums (the FCRAM, a slice at each call, then the
 * place kept); in the save (Azahar's folder: data/00000001/main) they're at 0x14200 (X/Y, OR/AS). */
#include "lr_3ds_assist.h"
#include "lr_3ds_data.h"
#include "lr_3ds_screen.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PARTY_SIZE 0x104
#define STORED_SIZE 0xE8

static uint16_t u16(const uint8_t* p);

/* A record's base stats and types: its species', or its Alola form's (form 1 in Sun / Moon / Ultra) */
static int alola_of(const uint8_t* m) {
	if ((m[0x1D] >> 3) != 1) return -1;
	const uint16_t species = u16(m + 0x08);
	for (int i = 0; i < (int) (sizeof LR3DS_ALOLA / sizeof LR3DS_ALOLA[0]); i++)
		if (LR3DS_ALOLA[i].species == species) return i;
	return -1;
}
static int base_stat(const uint8_t* m, int i) {
	const uint16_t species = u16(m + 0x08);
	const int a = alola_of(m);
	if (a >= 0) return LR3DS_ALOLA[a].base[i];
	return species < LR3DS_SPECIES ? LR3DS_BASE[species][i] : 0;
}
static void types_of(const uint8_t* m, int* t1, int* t2) {
	const uint16_t species = u16(m + 0x08);
	const int a = alola_of(m);
	if (a >= 0) *t1 = LR3DS_ALOLA[a].types[0], *t2 = LR3DS_ALOLA[a].types[1];
	else if (species < LR3DS_SPECIES) *t1 = LR3DS_TYPES[species][0], *t2 = LR3DS_TYPES[species][1];
	else *t1 = *t2 = -1;
}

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
static int level_of(const uint8_t* m);
static void stats_of(const uint8_t* m, int level, int out[6]);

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
	/* Sun / Moon / Ultra keep the team's battle stats elsewhere (its records' last 28 bytes left at zero): worked out
	   from the record (its level from its EXP, its stats; its HP taken as full) */
	bool none = true;
	for (int i = STORED_SIZE; i < PARTY_SIZE; i++) none &= !in[i];
	if (none) {
		const uint16_t sp = u16(out + 0x08);
		if (!(sp >= 1 && sp < LR3DS_SPECIES && u32(out + 0x10) > 0)) return false;
		memset(out + STORED_SIZE, 0, PARTY_SIZE - STORED_SIZE);
		const int lv = level_of(out);
		int st[6];
		stats_of(out, lv, st);
		out[0xEC] = (uint8_t) lv;
		out[0xF0] = (uint8_t) st[0], out[0xF1] = (uint8_t) (st[0] >> 8);
		for (int i = 0; i < 6; i++) out[0xF2 + 2 * i] = (uint8_t) st[i], out[0xF3 + 2 * i] = (uint8_t) (st[i] >> 8);
		return true;
	}
	const uint16_t species = u16(out + 0x08);
	const uint8_t level = out[0xEC];
	const uint16_t hp = u16(out + 0xF0), maxHp = u16(out + 0xF2);
	if (!(species >= 1 && species <= 807 && level >= 1 && level <= 100 && maxHp > 0 && hp <= maxHp)) return false;
	/* the battle stats must be this monster's: its max HP from its base, IV, EV and level (a stored copy's
	   following bytes, taken for them, don't add up) */
	if (species < LR3DS_SPECIES) {
		const int iv = (int) (u32(out + 0x74) & 31), ev = out[0x1E];
		const int want = species == 292 ? 1 : (2 * base_stat(out, 0) + iv + ev / 4) * level / 100 + level + 10;
		if (maxHp != want) return false;
	}
	return true;
}

/* A stored record (232 bytes, no battle stats: a copy the game keeps, a battle's foe) into out, plain */
static bool decrypt_stored(const uint8_t* in, uint8_t* out) {
	const uint32_t ec = u32(in);
	if (!ec || u16(in + 4) != 0) return false;
	uint8_t tmp[STORED_SIZE];
	memcpy(tmp, in, STORED_SIZE);
	crypt(tmp, 8, STORED_SIZE, ec);
	const uint8_t* order = BLOCKS[(ec >> 13) & 31];
	memcpy(out, tmp, 8);
	for (int b = 0; b < 4; b++) memcpy(out + 8 + 56 * b, tmp + 8 + 56 * order[b], 56);
	if (!checksum_ok(out)) return false;
	const uint16_t species = u16(out + 0x08);
	return species >= 1 && species < LR3DS_SPECIES && u32(out + 0x10) > 0;
}

/* Gen 6 types' chart: each attacking type's effect on each defending one ('0', 'h' half, '1', '2' double) */
static const char* const CHART[18] = {"11111h10h111111111", "21hh12h021111h212h", "12111h21h112h11111", "111hhh1h0112111112",
                                      "110212h1221h211111", "1h21h121h211112111", "1hhh111hhh1212112h", "0111111211111211h1",
                                      "11111211hhh1h12112", "11111h212hh2112h11", "1111221112hh111h11", "11hh22h1hh2h111h11",
                                      "11210111112hh11h11", "12121111h1111h1101", "11212111hhh211h211", "11111111h111111210",
                                      "1h11111211111211hh", "121h1111hh11111221"};

static int percent(char c) { return c == '0' ? 0 : c == 'h' ? 50 : c == '2' ? 200 : 100; }

/* The foe's types while the team is written (its moves' effect on it), -1: none */
static int foeT1 = -1, foeT2 = -1;

/* ---- where the team is ---- */

static long partyAt = -1;     /* its offset in the memory, once found */
static size_t scanAt;         /* where the search goes on */
static const uint8_t* scanBase;
static int fullPasses;        /* whole searches without the team */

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
	if (end >= size - PARTY_SIZE * 6) scanAt = 0, fullPasses++;
	else scanAt = end;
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

/* ---- a battle's foe ----
   No party record of it: copies of it as stored records, two or more, the game makes beside copies of the team's
   (a battle's own). Searched a slice at a call; at each pass's end, the foe for the next. */

#define CANDIDATES 64
static struct {
	uint32_t ec;
	size_t at;
	int copies;
	uint8_t record[STORED_SIZE];
} cand[CANDIDATES];
static int candCount;
static size_t teamCopies[CANDIDATES];
static int teamCopyCount;
static size_t foeScanAt;
static bool foeFound;
static uint8_t foe[STORED_SIZE];

/* When each record (by its encryption constant) was first seen: a battle's foe is the newest one (an older battle's
   copies stay in the memory a while) */
#define SEEN 256
static struct {
	uint32_t ec;
	int pass;
} seen[SEEN];
static int seenCount, passNo;
static int first_seen(uint32_t ec) {
	for (int i = 0; i < seenCount; i++)
		if (seen[i].ec == ec) return seen[i].pass;
	if (seenCount == SEEN) { /* (the oldest out) */
		memmove(seen, seen + 1, (SEEN - 1) * sizeof seen[0]);
		seenCount--;
	}
	seen[seenCount].ec = ec, seen[seenCount].pass = passNo;
	return seen[seenCount++].pass;
}

/* The team as it is now: each member's newest copy (the most EXP; the party records found first can be the save's
   own, Omega Ruby's / Ultra Sun's, updated at a save only), and those caught since, beside copies of it */
static uint8_t fresh[6][STORED_SIZE];
static bool freshHas[6];
static struct {
	uint32_t ec;
	int copies;
	uint8_t record[STORED_SIZE];
} added[6];
static int addedCount;
static uint8_t freshTeam[6][STORED_SIZE];
static int freshN = -1;
static uint32_t freshOf[6];
static int freshOfN;

static void foe_pass(const uint8_t* ram, size_t size, const uint32_t* teamEc, int teamN) {
	/* (32 MB a call: a pass in 4 s) */
	const size_t end = foeScanAt + (32u << 20) < size - STORED_SIZE ? foeScanAt + (32u << 20) : size - STORED_SIZE;
	uint8_t rec[STORED_SIZE];
	for (size_t at = foeScanAt; at < end; at += 4) {
		const uint8_t* p = ram + at;
		if (p[4] | p[5] || !(p[0] | p[1] | p[2] | p[3]) || !(p[6] | p[7])) continue;
		if (partyAt >= 0 && at >= (size_t) partyAt && at < (size_t) partyAt + 6 * PARTY_SIZE) continue;
		if (!decrypt_stored(p, rec)) continue;
		const uint32_t ec = u32(rec);
		bool mine = false;
		for (int i = 0; i < teamN; i++) mine |= teamEc[i] == ec;
		if (mine) {
			if (teamCopyCount < CANDIDATES) teamCopies[teamCopyCount++] = at;
			for (int i = 0; i < teamN; i++)
				if (teamEc[i] == ec && (!freshHas[i] || u32(rec + 0x10) >= u32(fresh[i] + 0x10)))
					memcpy(fresh[i], rec, STORED_SIZE), freshHas[i] = true;
			/* the next record beside it (the games' blocks of 0x1E4, the party's of 0x104): one of the team too? */
			static const size_t NEXT[2] = {0x1E4, PARTY_SIZE};
			for (int k = 0; k < 2; k++) {
				uint8_t nx[STORED_SIZE];
				if (at + NEXT[k] + STORED_SIZE > size || !decrypt_stored(ram + at + NEXT[k], nx)) continue;
				const uint32_t e2 = u32(nx);
				bool known = false;
				for (int i = 0; i < teamN; i++) known |= teamEc[i] == e2;
				if (known) continue;
				int j = 0;
				while (j < addedCount && added[j].ec != e2) j++;
				if (j == addedCount && addedCount < 6) added[addedCount].ec = e2, added[addedCount].copies = 0, addedCount++;
				if (j < addedCount) {
					added[j].copies++;
					if (u32(nx + 0x10) >= u32(added[j].record + 0x10)) memcpy(added[j].record, nx, STORED_SIZE);
				}
			}
			continue;
		}
		int i = 0;
		while (i < candCount && cand[i].ec != ec) i++;
		if (i == candCount && candCount < CANDIDATES) {
			cand[candCount].ec = ec;
			cand[candCount].at = at;
			cand[candCount].copies = 0;
			memcpy(cand[candCount].record, rec, STORED_SIZE);
			candCount++;
		}
		if (i < candCount) {
			cand[i].copies++;
			if (at > cand[i].at) cand[i].at = at; /* (the last copy seen: near the team's last ones) */
		}
	}
	if (end < size - STORED_SIZE) {
		foeScanAt = end;
		return;
	}
	/* the pass is over: the foe, copied twice or more within 16 KB of a copy of the team's, the newest (then the most
	   copied) */
	passNo++;
	int best = -1, bestSeen = 0;
	for (int i = 0; i < candCount; i++) {
		const int when = first_seen(cand[i].ec);
		if (cand[i].copies < 2) continue;
		bool near = false;
		for (int k = 0; k < teamCopyCount && !near; k++) {
			const size_t a = cand[i].at, b = teamCopies[k];
			near = (a > b ? a - b : b - a) < 0x4000;
		}
		if (!near) continue;
		bool ours = false; /* (one caught since, beside the team's copies: not a foe) */
		for (int j = 0; j < addedCount; j++) ours |= added[j].ec == cand[i].ec && added[j].copies >= 2;
		if (ours) continue;
		if (best < 0 || when > bestSeen || (when == bestSeen && cand[i].copies > cand[best].copies)) best = i, bestSeen = when;
	}
	/* the team as it is: the members' newest copies, those beside them twice or more (caught since) after */
	freshN = 0;
	for (int i = 0; i < teamN; i++)
		if (freshHas[i]) memcpy(freshTeam[freshN], fresh[i], STORED_SIZE), freshOf[freshN++] = teamEc[i];
	for (int j = 0; j < addedCount && freshN < 6; j++)
		if (added[j].copies >= 2 && (best < 0 || added[j].ec != cand[best].ec))
			memcpy(freshTeam[freshN], added[j].record, STORED_SIZE), freshOf[freshN++] = added[j].ec;
	freshOfN = freshN;
	memset(freshHas, 0, sizeof freshHas);
	addedCount = 0;
	foeFound = best >= 0;
	if (foeFound) memcpy(foe, cand[best].record, STORED_SIZE);
	candCount = 0;
	teamCopyCount = 0;
	foeScanAt = 0;
}

/* A stored record's level from its experience, its stats from its base, IVs, EVs and nature */
static int level_of(const uint8_t* m) {
	const uint16_t species = u16(m + 0x08);
	const uint32_t exp = u32(m + 0x10);
	const int g = species < LR3DS_SPECIES ? LR3DS_GROWTH[species] : 0;
	if (g < 1 || g > 6) return 1;
	int level = 1;
	while (level < 100 && LR3DS_EXP[g][level + 1] <= exp) level++;
	return level;
}

static void stats_of(const uint8_t* m, int level, int out[6]) {
	const uint16_t species = u16(m + 0x08);
	const uint32_t iv = u32(m + 0x74);
	const int nature = m[0x1C] < 25 ? m[0x1C] : 0;
	for (int i = 0; i < 6; i++) {
		const int b = base_stat(m, i);
		const int core = (2 * b + (int) ((iv >> (5 * i)) & 31) + m[0x1E + i] / 4) * level / 100;
		if (i == 0) {
			out[0] = species == 292 ? 1 : core + level + 10;
			continue;
		}
		int v = core + 5;
		if (nature / 5 != nature % 5) {
			if (i == 1 + nature / 5) v = v * 110 / 100;
			if (i == 1 + nature % 5) v = v * 90 / 100;
		}
		out[i] = v;
	}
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

static void matchups(Buf* b, int t1, int t2) {
	static const char* const KEYS[3] = {"weak", "resist", "immune"};
	static const int ORDER[3][2] = {{400, 200}, {25, 50}, {0, 0}};
	for (int k = 0; k < 3; k++) {
		raw(b, ",\"");
		raw(b, KEYS[k]);
		raw(b, "\":[");
		int count = 0;
		for (int pass = 0; pass < 2; pass++) {
			if (pass == 1 && ORDER[k][1] == ORDER[k][0]) break;
			for (int atk = 0; atk < 18; atk++) {
				int x = percent(CHART[atk][t1]);
				if (t2 != t1) x = x * percent(CHART[atk][t2]) / 100;
				if (x != ORDER[k][pass]) continue;
				raw(b, count++ ? ",{\"type\":" : "{\"type\":");
				str(b, LR3DS_TYPE_FR[atk]);
				fmt(b, ",\"x\":%lld}", x);
			}
		}
		raw(b, "]");
	}
}

/* m: a party record, or a stored one (a foe: its level, stats and HP worked out; stored = true) */
static void mon_json_as(Buf* b, const uint8_t* m, bool stored) {
	const uint16_t species = u16(m + 0x08);
	int computed[6] = {0};
	const int level = stored ? level_of(m) : m[0xEC];
	if (stored) stats_of(m, level, computed);
	const bool egg = (u32(m + 0x74) >> 30) & 1;
	const char* name = species < LR3DS_SPECIES ? LR3DS_SPECIES_FR[species] : "";
	fmt(b, "{\"species\":%lld", species);
	fmt(b, ",\"national\":%lld,\"name\":", egg ? 0 : species);
	str(b, egg ? "" : name);
	char nick[64];
	nickname(m + 0x40, nick, sizeof nick);
	raw(b, ",\"nickname\":");
	str(b, egg || !strcmp(nick, name) ? "" : nick);
	fmt(b, ",\"level\":%lld", level);
	fmt(b, ",\"hp\":%lld", stored ? computed[0] : u16(m + 0xF0));
	fmt(b, ",\"maxHp\":%lld,\"status\":", stored ? computed[0] : u16(m + 0xF2));
	const uint32_t status = stored ? 0 : u32(m + 0xE8);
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
		fmt(b, ",\"pp\":%lld", m[0x62 + i]);
		if (move < LR3DS_MOVES && LR3DS_MOVE_INFO[move][1]) {
			const uint8_t* info = LR3DS_MOVE_INFO[move];
			/* (the PP Ups: a fifth more each) */
			fmt(b, ",\"maxPp\":%lld", info[1] * (5 + (m[0x66 + i] & 3)) / 5);
			raw(b, ",\"type\":");
			str(b, LR3DS_TYPE_FR[info[0]]);
			fmt(b, ",\"typeId\":%lld", info[0]);
			fmt(b, ",\"power\":%lld", info[2]);
			fmt(b, ",\"cat\":%lld", info[3]);
			if (foeT1 >= 0 && info[3] != 1) {
				int x = percent(CHART[info[0]][foeT1]);
				if (foeT2 != foeT1) x = x * percent(CHART[info[0]][foeT2]) / 100;
				fmt(b, ",\"x\":%lld", x);
			}
		}
		raw(b, "}");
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
		for (int i = 0; i < 6; i++) fmt(b, i ? ",%lld" : "%lld", stored ? computed[i] : u16(m + 0xF2 + 2 * i));
		raw(b, "]");
		const int nature = m[0x1C];
		if (nature < 25) {
			raw(b, ",\"nature\":");
			str(b, LR3DS_NATURE_FR[nature]);
			if (nature / 5 != nature % 5) fmt(b, ",\"natureUp\":%lld", 1 + nature / 5), fmt(b, ",\"natureDown\":%lld", 1 + nature % 5);
		}
		int t1, t2;
		types_of(m, &t1, &t2);
		if (t1 >= 0) {
			raw(b, ",\"types\":[");
			str(b, LR3DS_TYPE_FR[t1]);
			if (t2 != t1) raw(b, ","), str(b, LR3DS_TYPE_FR[t2]);
			raw(b, "]");
			matchups(b, t1, t2);
		}
	}
	raw(b, "}");
}

static void mon_json(Buf* b, const uint8_t* m) { mon_json_as(b, m, false); }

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

/* ---- the bag ----
   As the save lays it out (its 0x400 on): the items' pouch (400 entries), the key items' (96), the TMs' (106), the
   medicine's (64), the berries' (64); each entry an item's index and its count (u16 each), the used ones first. Found
   in the memory once (a slice at a call), checked again at each call. */

/* Each pouch's place and entries: items, key items, TMs, medicine, berries (X / Y; Omega Ruby / Alpha Sapphire's a
   little further: two more TMs) */
static const int BAG_XY[5][2] = {{0x000, 400}, {0x640, 96}, {0x7C0, 106}, {0x968, 64}, {0xA68, 64}};
static const int BAG_ORAS[5][2] = {{0x000, 400}, {0x640, 96}, {0x7C0, 108}, {0x970, 64}, {0xA70, 64}};
/* Sun / Moon / Ultra: items, key items, TMs, medicine, berries (then Z-Crystals...); each entry packed: the item's
   index (10 bits), its count (10), its place in the free space (10), new (1) */
static const int BAG_USUM[5][2] = {{0x000, 427}, {0x6AC, 197}, {0x9C4, 108}, {0xB74, 64}, {0xC74, 72}};
static const int BAG_SM[5][2] = {{0x000, 430}, {0x6B8, 184}, {0x998, 108}, {0xB48, 64}, {0xC48, 72}};
static const int (*bagPouch)[2] = BAG_XY;
static bool bagPacked; /* (Gen 7's entries) */
static unsigned ent_item(uint32_t e) { return bagPacked ? e & 0x3FF : e & 0xFFFF; }
static unsigned ent_count(uint32_t e) { return bagPacked ? (e >> 10) & 0x3FF : e >> 16; }
#define BAG_ITEMS bagPouch[0][0]
#define BAG_KEY bagPouch[1][0]
#define BAG_MED bagPouch[3][0]
#define BAG_END (bagPouch[4][0] + 4 * bagPouch[4][1])

static long bagAt = -1;
static size_t bagScan;
static const uint8_t* bagBase;

static bool entry_ok(uint32_t e) {
	const unsigned item = ent_item(e), count = ent_count(e);
	if (bagPacked && e && ((e >> 31) || ((e >> 20) & 0x3FF) > 430)) return false;
	/* (Sun / Moon / Ultra keep no count for a key item: 0) */
	return e == 0 || (item >= 1 && item <= (bagPacked ? 959u : 775u) && (count >= 1 || bagPacked) && count <= 999);
}

/* What each pouch holds (the Gen 6 games' indexes) */
static bool tm_item(unsigned i) { return (i >= 328 && i <= 427) || (i >= 618 && i <= 620) || (i >= 690 && i <= 694) || i == 737; }
static bool berry_item(unsigned i) { return (i >= 149 && i <= 212) || (i >= 686 && i <= 688); }
static bool med_item(unsigned i) {
	return (i >= 17 && i <= 134) || i == 504 || (i >= 565 && i <= 571) || i == 591 || i == 708 || i == 709 || i == 842;
}
static bool in_pouch(int pouch, uint32_t e) {
	const unsigned item = ent_item(e), count = ent_count(e);
	switch (pouch) {
	case 0: return !tm_item(item) && !berry_item(item);
	case 1: return count <= 1 && !tm_item(item) && !berry_item(item) && !med_item(item);
	case 2: return count <= 1 && tm_item(item);
	case 3: return med_item(item);
	default: return berry_item(item);
	}
}

/* A pouch: its entries good, the used ones first; how many used (-1: not a pouch) */
static int pouch_ok(int pouch, const uint8_t* p, int entries) {
	int used = 0;
	bool ended = false;
	for (int i = 0; i < entries; i++) {
		const uint32_t e = u32(p + 4 * i);
		if (!entry_ok(e) || (e && !in_pouch(pouch, e))) return -1;
		if (!e) ended = true;
		else if (ended) return -1;
		else used++;
	}
	return used;
}

static bool bag_ok(const uint8_t* p) {
	int used = 0, others = 0;
	for (int i = 0; i < 5; i++) {
		const int n = pouch_ok(i, p + bagPouch[i][0], bagPouch[i][1]);
		if (n < 0) return false;
		used += n;
		if (i) others += n;
	}
	/* (Gen 7's: a run of entries alone in the first pouch isn't a bag) */
	if (bagPacked && !others) return false;
	/* (a run of zeros isn't a bag) */
	return used >= 2;
}

static const uint8_t* bag_in_memory(const uint8_t* ram, size_t size) {
	if (!ram || size < (size_t) BAG_END) return NULL;
	if (bagBase != ram) bagBase = ram, bagAt = -1, bagScan = 0;
	if (bagAt >= 0 && bag_ok(ram + bagAt)) return ram + bagAt;
	bagAt = -1;
	const size_t last = size - BAG_END;
	const size_t end = bagScan + (16u << 20) < last ? bagScan + (16u << 20) : last;
	for (size_t at = bagScan; at < end; at += 4) {
		const uint8_t* p = ram + at;
		const uint32_t a = u32(p + BAG_ITEMS), k = u32(p + BAG_KEY), m = u32(p + BAG_MED);
		if (!(a | k | m) || !entry_ok(a) || !entry_ok(k) || !entry_ok(m)) continue;
		if (!bag_ok(p)) continue;
		bagAt = (long) at;
		bagScan = 0;
		return p;
	}
	bagScan = end >= last ? 0 : end;
	return NULL;
}

static int item_pocket(uint16_t index) {
	int lo = 0, hi = (int) (sizeof LR3DS_ITEM_POCKETS / sizeof LR3DS_ITEM_POCKETS[0]) - 1;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		if (LR3DS_ITEM_POCKETS[mid].index == index) return LR3DS_ITEM_POCKETS[mid].pocket;
		if (LR3DS_ITEM_POCKETS[mid].index < index) lo = mid + 1;
		else hi = mid - 1;
	}
	return 0;
}

/* The battle bag (its pockets as the game lists them: the items', the medicine's, the berries' entries in turn):
   "battleBag":[{"pocket":1-4,"index":its place in the pocket,"name","count"}] */
static void bag_json(Buf* b, const uint8_t* bag) {
	raw(b, ",\"battleBag\":[");
	if (!bag) {
		raw(b, "]");
		return;
	}
	const int FROM[3][2] = {{bagPouch[0][0], bagPouch[0][1]}, {bagPouch[3][0], bagPouch[3][1]}, {bagPouch[4][0], bagPouch[4][1]}};
	int count[5] = {0}, n = 0;
	for (int s = 0; s < 3; s++)
		for (int i = 0; i < FROM[s][1]; i++) {
			const uint32_t e = u32(bag + FROM[s][0] + 4 * i);
			if (!e) break;
			const int pocket = item_pocket((uint16_t) ent_item(e));
			if (!pocket) continue;
			const char* name = item_name((uint16_t) ent_item(e));
			raw(b, n++ ? ",{\"pocket\":" : "{\"pocket\":");
			fmt(b, "%lld", pocket);
			fmt(b, ",\"index\":%lld,\"name\":", count[pocket]++);
			str(b, name ? name : "?");
			fmt(b, ",\"count\":%lld}", ent_count(e));
		}
	raw(b, "]");
}

int lr3ds_assist(const uint8_t* ram, size_t ramSize, const char* userDir, uint64_t title, char* out, int cap) {
	if (!out || cap < 64) return -1;
	static uint8_t team[6][PARTY_SIZE];
	int n = team_in_memory(ram, ramSize, team);
	if (n > 0) fullPasses = 0;
	const int passes = fullPasses;
	if (n == 0 && userDir) n = team_in_save(userDir, title, team);
	Buf b = {out, cap, 0};
	if (n == 0) {
		/* nothing yet: said where it stands (the assistant shows it) */
		char status[160];
		if (!ram || !ramSize) snprintf(status, sizeof status, "Mémoire du jeu inaccessible (cœur 3DS sans le correctif de Capsule)");
		else if (passes > 0) snprintf(status, sizeof status, "Équipe introuvable (mémoire de %u Mo fouillée %d fois) : sauvegarde dans le jeu", (unsigned) (ramSize >> 20), passes);
		else snprintf(status, sizeof status, "Recherche de l'équipe… %u %%", (unsigned) (scanAt * 100 / ramSize));
		raw(&b, "{\"game\":");
		str(&b, game_name(title));
		raw(&b, ",\"place\":");
		str(&b, status);
		raw(&b, ",\"money\":-1,\"team\":[],\"wild\":[]}");
		return b.len;
	}
	raw(&b, "{\"game\":");
	str(&b, game_name(title));
	/* the foe (from the memory only): searched on while the team is where it was found */
	uint32_t teamEc[6];
	for (int i = 0; i < n; i++) teamEc[i] = u32(team[i]);
	if (ram && partyAt >= 0) {
		/* (the members known: the fresh team's once there is one) */
		if (freshOfN > 0) {
			for (int i = 0; i < freshOfN; i++) teamEc[i] = freshOf[i];
			foe_pass(ram, ramSize, teamEc, freshOfN);
		} else foe_pass(ram, ramSize, teamEc, n);
	}
	/* the team as it is now (each member's newest copy; its battle stats the party record's when that's as new) */
	if (freshN > 0) {
		uint8_t now[6][PARTY_SIZE];
		for (int i = 0; i < freshN; i++) {
			int same = -1;
			for (int j = 0; j < n; j++)
				if (u32(team[j]) == u32(freshTeam[i]) && u32(team[j] + 0x10) == u32(freshTeam[i] + 0x10) && team[j][0xEC]) same = j;
			if (same >= 0) memcpy(now[i], team[same], PARTY_SIZE);
			else {
				memcpy(now[i], freshTeam[i], STORED_SIZE);
				memset(now[i] + STORED_SIZE, 0, PARTY_SIZE - STORED_SIZE);
				const int lv = level_of(now[i]);
				int st[6];
				stats_of(now[i], lv, st);
				now[i][0xEC] = (uint8_t) lv;
				now[i][0xF0] = (uint8_t) st[0], now[i][0xF1] = (uint8_t) (st[0] >> 8);
				for (int k = 0; k < 6; k++) now[i][0xF2 + 2 * k] = (uint8_t) st[k], now[i][0xF3 + 2 * k] = (uint8_t) (st[k] >> 8);
			}
		}
		memcpy(team, now, sizeof now);
		n = freshN;
	}
	/* in a battle: its foe found, the battle's menu seen on the bottom screen within 40 s (an older foe stays in the
	   memory after) */
	const bool fighting = ram && partyAt >= 0 && foeFound && lr3ds_screen.battleAgo < 40 * 60;
	raw(&b, ",\"place\":\"\",\"money\":-1");
	raw(&b, fighting ? ",\"inBattle\":true" : ",\"inBattle\":false");
	/* the bottom screen's menu (lr_3ds_screen.c): the apps' battle panel over the top one */
	fmt(&b, ",\"menu\":%lld", lr3ds_screen.menu);
	fmt(&b, ",\"oneScreen\":%lld", lr3ds_screen.single ? (lr3ds_screen.bottom ? 2 : 1) : 0);
	foeT1 = foeT2 = -1;
	if (fighting) {
		types_of(foe, &foeT1, &foeT2);
	}
	raw(&b, ",\"team\":[");
	for (int i = 0; i < n; i++) {
		if (i) raw(&b, ",");
		mon_json(&b, team[i]);
	}
	raw(&b, "]");
	if (fighting) {
		/* a wild one carries the player's IDs (a trainer's: the trainer's) */
		const bool wild = u16(foe + 0x0C) == u16(team[0] + 0x0C) && u16(foe + 0x0E) == u16(team[0] + 0x0E);
		raw(&b, wild ? ",\"wildBattle\":true,\"foe\":" : ",\"wildBattle\":false,\"foe\":");
		foeT1 = foeT2 = -1;
		mon_json_as(&b, foe, true);
	}
	/* (Omega Ruby / Alpha Sapphire's bag a little further on; Sun / Moon / Ultra's packed) */
	const uint32_t game = (uint32_t) title;
	const bool gen7 = game == 0x00164800 || game == 0x00175E00 || game == 0x001B5000 || game == 0x001B5100;
	const bool ultra = game == 0x001B5000 || game == 0x001B5100;
	const int(*layout)[2] = game == 0x0011C400 || game == 0x0011C500 ? BAG_ORAS : !gen7 ? BAG_XY : ultra ? BAG_USUM : BAG_SM;
	if (layout != bagPouch) bagPouch = layout, bagPacked = gen7, bagAt = -1, bagScan = 0;
	bag_json(&b, ram ? bag_in_memory(ram, ramSize) : NULL);
	raw(&b, ",\"wild\":[],\"items\":[],\"itemsLeft\":0,\"missing\":0}");
	return b.len;
}

/* Abilities' French names: Gen 3-5's (pkcore's pk_ndsdata_gen.c, copied: the bridge builds without pkcore on Windows),
   Gen 6 and 7's (165-233, Poképédia's list) */
static const char* const ABILITY_GEN35[165] = {
	"-", "Puanteur", "Crachin", "Turbo", "Armurbaston", "Fermeté", "Moiteur", "Échauffement",
	"Voile Sable", "Statik", "Absorbe-Volt", "Absorbe-Eau", "Benêt", "Ciel Gris", "Œil Composé", "Insomnia",
	"Homochromie", "Vaccin", "Torche", "Écran Poudre", "Tempo Perso", "Ventouse", "Intimidation", "Marque Ombre",
	"Peau Dure", "Garde Mystik", "Lévitation", "Pose Spore", "Synchro", "Corps Sain", "Médic Nature", "Paratonnerre",
	"Sérénité", "Glissade", "Chlorophylle", "Luminescence", "Calque", "Coloforce", "Point Poison", "Attention",
	"Armumagma", "Ignifu-Voile", "Magnépiège", "Anti-Bruit", "Cuvette", "Sable Volant", "Pression", "Isograisse",
	"Matinal", "Corps Ardent", "Fuite", "Regard Vif", "Hyper Cutter", "Ramassage", "Absentéisme", "Agitation",
	"Joli Sourire", "Plus", "Moins", "Météo", "Glu", "Mue", "Cran", "Écaille Spéciale",
	"Suintement", "Engrais", "Brasier", "Torrent", "Essaim", "Tête de Roc", "Sécheresse", "Piège Sable",
	"Esprit Vital", "Écran Fumée", "Force Pure", "Coque Armure", "Air Lock", "Pieds Confus", "Motorisé", "Rivalité",
	"Impassible", "Rideau Neige", "Gloutonnerie", "Colérique", "Délestage", "Ignifugé", "Simple", "Peau Sèche",
	"Télécharge", "Poing de Fer", "Soin Poison", "Adaptabilité", "Multi-Coups", "Hydratation", "Force Soleil", "Pied Véloce",
	"Normalise", "Sniper", "Garde Magik", "Annule Garde", "Frein", "Technicien", "Feuille Garde", "Maladresse",
	"Brise Moule", "Chanceux", "Boom Final", "Anticipation", "Prédiction", "Inconscient", "Lentiteintée", "Filtre",
	"Début Calme", "Querelleur", "Lavabo", "Corps Gel", "Solide Roc", "Alerte Neige", "Cherche Miel", "Fouille",
	"Téméraire", "Multi-Type", "Don Floral", "Mauvais Rêve", "Pickpocket", "Sans Limite", "Contestation", "Tension",
	"Acharné", "Défaitiste", "Corps Maudit", "Cœur Soin", "Garde-Ami", "Armurouillée", "Heavy Metal", "Light Metal",
	"Multiécaille", "Rage Poison", "Rage Brûlure", "Récolte", "Télépathe", "Lunatique", "Envelocape", "Toxitouche",
	"Régé-Force", "Cœur de Coq", "Baigne Sable", "Peau Miracle", "Analyste", "Illusion", "Imposteur", "Infiltration",
	"Momie", "Impudence", "Cœur Noble", "Phobique", "Miroir Magik", "Herbivore", "Farceur", "Force Sable",
	"Épine de Fer", "Mode Transe", "Victorieux", "Turbo Brasier", "Téra-Voltage",
};
static const char* const ABILITY_GEN67[69] = {"Aroma-Voile", "Flora-Voile", "Bajoues", "Protéen", "Toison Épaisse", "Magicien",
	"Pare-Balles", "Battant", "Prognathe", "Peau Gelée", "Gluco-Voile", "Déclic Tactique", "Ailes Bourrasque", "Méga Blaster",
	"Toison Herbue", "Symbiose", "Griffe Dure", "Peau Féérique", "Poisseux", "Peau Céleste", "Amour Filial", "Aura Ténébreuse",
	"Aura Féérique", "Aura Inversée", "Mer Primaire", "Terre Finale", "Souffle Delta", "Endurance", "Escampette",
	"Repli Tactique", "Sable Humide", "Cruauté", "Bouclier-Carcan", "Filature", "Aquabulle", "Expert Acier", "Folle Furie",
	"Chasse-Neige", "Longue Portée", "Hydrata-Son", "Prioguérison", "Peau Électrique", "Surf Caudal", "Banc", "Fantômasque",
	"Synergie", "Rassemblement", "Corrosion", "Hypersommeil", "Prestance Royale", "Expuls'Organes", "Danseuse", "Batterie",
	"Boule de Poils", "Corps Coloré", "Animacœur", "Mèche Rebelle", "Receveur", "Osmose", "Boost Chimère", "Système Alpha",
	"Créa-Élec", "Créa-Psy", "Créa-Brume", "Créa-Herbe", "Métallo-Garde", "Spectro-Bouclier", "Prisme-Armure", "Cérébro-Force"};

static const char* ability_name(int a) {
	if (a > 0 && a < 165) return ABILITY_GEN35[a];
	if (a >= 165 && a < 165 + 69) return ABILITY_GEN67[a - 165];
	return "";
}

int lr3ds_team(const uint8_t* ram, size_t ramSize, LR3DSTeamMon out[6]) {
	static uint8_t team[6][PARTY_SIZE];
	const int n = team_in_memory(ram, ramSize, team);
	for (int i = 0; i < n; i++) {
		const uint8_t* m = team[i];
		LR3DSTeamMon* o = &out[i];
		memset(o, 0, sizeof *o);
		o->species = u16(m + 0x08);
		o->ec = u32(m);
		o->level = m[0xEC], o->hp = u16(m + 0xF0), o->maxHp = u16(m + 0xF2);
		o->gender = (m[0x1D] >> 1) & 3;
		o->egg = (u32(m + 0x74) >> 30) & 1;
		const uint32_t pid = u32(m + 0x18);
		o->shiny = (u16(m + 0x0C) ^ u16(m + 0x0E) ^ (pid >> 16) ^ (pid & 0xFFFF)) < 16;
		nickname(m + 0x40, o->name, sizeof o->name);
		if (o->egg) snprintf(o->name, sizeof o->name, "Œuf");
		else if (!o->name[0] && o->species < LR3DS_SPECIES) snprintf(o->name, sizeof o->name, "%s", LR3DS_SPECIES_FR[o->species]);
		const char* item = u16(m + 0x0A) ? item_name(u16(m + 0x0A)) : NULL;
		if (item) snprintf(o->item, sizeof o->item, "%s", item);
		snprintf(o->ability, sizeof o->ability, "%s", ability_name(m[0x14]));
		for (int k = 0; k < 4; k++) {
			const int mv = u16(m + 0x5A + 2 * k);
			o->moves[k] = mv, o->moveType[k] = -1, o->moveName[k][0] = 0, o->pp[k] = m[0x62 + k], o->ppMax[k] = 0;
			if (mv > 0 && mv < LR3DS_MOVES) {
				snprintf(o->moveName[k], sizeof o->moveName[k], "%s", LR3DS_MOVE_FR[mv]);
				o->moveType[k] = LR3DS_MOVE_INFO[mv][0];
				o->ppMax[k] = LR3DS_MOVE_INFO[mv][1] * (5 + m[0x66 + k]) / 5;
			}
		}
		const uint32_t st = u32(m + 0xE8);
		snprintf(o->status, sizeof o->status, "%s", (st & 7) ? "SOM" : (st & 0x20) ? "GEL" : (st & 0x10) ? "BRU" : (st & 0x40) ? "PAR"
		                                          : (st & 0x80) ? "PSN" : (st & 0x08) ? "PSN" : "");
	}
	return n;
}

int lr3ds_bag_pocket(const uint8_t* ram, size_t ramSize, uint32_t title, int pocket, LR3DSBagItem* out, int max) {
	const bool ultra = title == 0x1B5000 || title == 0x1B5100;
	const int(*layout)[2] = ultra ? BAG_USUM : BAG_SM;
	if (layout != bagPouch) bagPouch = layout, bagPacked = true, bagAt = -1, bagScan = 0;
	const uint8_t* bag = bag_in_memory(ram, ramSize);
	if (!bag) return -1;
	/* the screen's pockets as the save's pouches: medicine, items, TMs, berries, key items */
	static const int POUCH[5] = {3, 0, 2, 4, 1};
	int n = 0;
	if (pocket >= 0 && pocket < 5) {
		const int pouch = POUCH[pocket];
		for (int i = 0; i < bagPouch[pouch][1] && n < max; i++) {
			const uint32_t e = u32(bag + bagPouch[pouch][0] + 4 * i);
			if (!e) break;
			out[n].item = (int) ent_item(e), out[n].count = (int) ent_count(e);
			const char* nm = item_name((uint16_t) out[n].item);
			snprintf(out[n].name, sizeof out[n].name, "%s", nm ? nm : "?");
			n++;
		}
	} else if (pocket == 5) {
		/* the free space: what the player put there from every pouch, in its own order (each entry's place in it) */
		for (int place = 1; place <= 430 && n < max; place++)
			for (int pouch = 0; pouch < 5; pouch++)
				for (int i = 0; i < bagPouch[pouch][1]; i++) {
					const uint32_t e = u32(bag + bagPouch[pouch][0] + 4 * i);
					if (!e) break;
					if ((int) ((e >> 20) & 0x3FF) != place || n >= max) continue;
					out[n].item = (int) ent_item(e), out[n].count = (int) ent_count(e);
					const char* nm = item_name((uint16_t) out[n].item);
					snprintf(out[n].name, sizeof out[n].name, "%s", nm ? nm : "?");
					n++;
				}
	}
	return n;
}

/* Ultra Sun (Europe)'s Pokédex: while it's open, its five dexes' numbers by species (808 u16 each, 0 = not in it) at
   0xD42410 (found the same on every boot); the Pokédex in the save's copy (its 0x2F120F17 block): caught a bit per
   species at +0x88, seen in four 0x8C-byte sets (male, female and their shiny ones) from +0xF0 */
int lr3ds_dex(const uint8_t* ram, size_t ramSize, uint32_t title, int dex, LR3DSDexEntry* out, int max, int* seen, int* caught) {
	static const size_t TABLES = 0xD42410, ZUKAN = 0x3013D08;
	static const int COUNT[5] = {403, 150, 160, 160, 130};
	*seen = *caught = 0;
	if (title != 0x1B5000 || dex < 0 || dex > 4 || !ram || TABLES + 5 * 0x650 > ramSize || ZUKAN + 0x400 > ramSize) return 0;
	if (u32(ram + ZUKAN) != 0x2F120F17u) return 0;
	const uint8_t* t = ram + TABLES + (size_t) dex * 0x650;
	/* (Alola's: the three starters' places) */
	if (u16(ram + TABLES + 722 * 2) != 1 || u16(ram + TABLES + 725 * 2) != 4 || u16(ram + TABLES + 728 * 2) != 7) return 0;
	const int n = COUNT[dex] < max ? COUNT[dex] : max;
	for (int i = 0; i < n; i++) out[i].species = 0, out[i].state = 0;
	const uint8_t* z = ram + ZUKAN;
	for (int sp = 1; sp <= 807; sp++) {
		const int no = u16(t + sp * 2);
		if (no < 1 || no > n) continue;
		const int b = sp - 1;
		int st = (z[0x88 + b / 8] >> (b % 8)) & 1 ? 2 : 0;
		if (!st)
			for (int k = 0; k < 4; k++)
				if ((z[0xF0 + 0x8C * k + b / 8] >> (b % 8)) & 1) st = 1;
		out[no - 1].species = (uint16_t) sp, out[no - 1].state = (uint8_t) st;
		*seen += st >= 1, *caught += st == 2;
	}
	return n;
}

const char* lr3ds_species_name(int species) { return species > 0 && species < LR3DS_SPECIES ? LR3DS_SPECIES_FR[species] : ""; }
