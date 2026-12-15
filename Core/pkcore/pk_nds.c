/* creature of the DS games (generations 4 and 5): the 136-byte structure and
 * the PC boxes of the save files.
 *
 * Layouts follow PKHeX (https://github.com/kwsch/PKHeX, GPL v3):
 *   generation 4: two 256 KB partitions, each with a "general" and a "storage"
 *   block; the newest of each (save counters in the footer) is the one in use.
 *   Every block ends with a CRC-16-CCITT of its content.
 *   generation 5: one main area of fixed blocks, each with its CRC stored after
 *   it and again in a table near the end, which has a CRC of its own.
 *
 * Licensed under the GNU GPL v3 (see LICENSE).
 */
#include <stdlib.h>
#include <string.h>

#include "pkcore.h"
#include "pk_regional.h"

/* The last species id of an hg-engine HeartGold hack (its personal records). */
#define HG_ENGINE_LAST_SPECIES 1534

#define PARTITION 0x40000

static uint16_t rd16(const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
static void wr16(uint8_t* p, uint16_t v) {
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
}
static void wr32(uint8_t* p, uint32_t v) {
	wr16(p, (uint16_t) v);
	wr16(p + 2, (uint16_t) (v >> 16));
}

static uint16_t crc16_ccitt(const uint8_t* data, size_t size) {
	uint8_t top = 0xFF, bot = 0xFF;
	for (size_t i = 0; i < size; ++i) {
		unsigned x = data[i] ^ top;
		x ^= x >> 4;
		top = (uint8_t) (bot ^ (x >> 3) ^ (x << 4));
		bot = (uint8_t) (x ^ (x << 5));
	}
	return (uint16_t) ((top << 8) | bot);
}

/* ---------- Text ---------- */

static size_t put_utf8(char* out, size_t outSize, size_t at, uint32_t cp) {
	char buf[4];
	size_t n;
	if (cp < 0x80) {
		buf[0] = (char) cp;
		n = 1;
	} else if (cp < 0x800) {
		buf[0] = (char) (0xC0 | (cp >> 6));
		buf[1] = (char) (0x80 | (cp & 0x3F));
		n = 2;
	} else {
		buf[0] = (char) (0xE0 | (cp >> 12));
		buf[1] = (char) (0x80 | ((cp >> 6) & 0x3F));
		buf[2] = (char) (0x80 | (cp & 0x3F));
		n = 3;
	}
	if (at + n >= outSize) return at;
	memcpy(out + at, buf, n);
	return at + n;
}

static void decode_text(int generation, const uint8_t* in, size_t chars, char* out, size_t outSize) {
	size_t at = 0;
	if (outSize == 0) return;
	for (size_t i = 0; i < chars; ++i) {
		uint16_t value = rd16(in + 2 * i);
		if (value == 0xFFFF || value == 0) break;
		uint32_t cp;
		if (generation == 4) {
			cp = value < pk_nds_charset_count ? pk_nds_charset[value] : 0;
			if (cp == 0) cp = '?';
		} else {
			cp = value;
			if (cp >= 0xD800 && cp < 0xE000) cp = '?';
		}
		if (cp == 0x246D) cp = 0x2642; /* the games' own male and female signs */
		if (cp == 0x246E) cp = 0x2640;
		if (cp == 0x3000) cp = ' ';
		at = put_utf8(out, outSize, at, cp);
	}
	out[at] = 0;
}

/* ---------- Structure ---------- */

static const char kOrders[24][5] = {
	"ABCD", "ABDC", "ACBD", "ACDB", "ADBC", "ADCB", "BACD", "BADC", "BCAD", "BCDA", "BDAC", "BDCA",
	"CABD", "CADB", "CBAD", "CBDA", "CDAB", "CDBA", "DABC", "DACB", "DBAC", "DBCA", "DCAB", "DCBA",
};

void pk_nds_crypt(uint8_t* raw) {
	uint32_t seed = rd16(raw + 6);
	for (int i = 0; i < 64; ++i) {
		seed = seed * 0x41C64E6Du + 0x6073u;
		uint8_t* p = raw + 8 + 2 * i;
		wr16(p, (uint16_t) (rd16(p) ^ (seed >> 16)));
	}
}

/* Decrypts and puts blocks in A, B, C, D order. */
static void unpack(const uint8_t* raw, uint8_t* out) {
	uint8_t tmp[PK_NDS_MON_SIZE];
	memcpy(tmp, raw, PK_NDS_MON_SIZE);
	pk_nds_crypt(tmp);
	unsigned order = ((rd32(tmp) & 0x3E000u) >> 13) % 24;
	memcpy(out, tmp, 8);
	for (int pos = 0; pos < 4; ++pos) {
		int block = kOrders[order][pos] - 'A';
		memcpy(out + 8 + 32 * block, tmp + 8 + 32 * pos, 32);
	}
}

static uint16_t data_checksum(const uint8_t* plain) {
	uint16_t sum = 0;
	for (int i = 8; i < PK_NDS_MON_SIZE; i += 2) sum = (uint16_t) (sum + rd16(plain + i));
	return sum;
}

bool pk_nds_mon_is_empty(const uint8_t* raw) {
	bool zero = true;
	for (int i = 0; i < PK_NDS_MON_SIZE && zero; ++i) zero = raw[i] == 0;
	if (zero) return true;
	uint8_t plain[PK_NDS_MON_SIZE];
	unpack(raw, plain);
	return rd16(plain + 0x08) == 0;
}

void pk_nds_empty_slot(uint8_t* raw) {
	memset(raw, 0, PK_NDS_MON_SIZE);
	pk_nds_crypt(raw);
}

static unsigned popcount32(uint32_t v) {
	unsigned n = 0;
	for (; v; v &= v - 1) ++n;
	return n;
}

bool pk_nds_mon_decode(int generation, const uint8_t* raw, size_t size, PKNDSMon* out) {
	memset(out, 0, sizeof(*out));
	if (!raw || size < PK_NDS_MON_SIZE || (generation != 4 && generation != 5)) return false;
	uint8_t u[PK_NDS_MON_SIZE];
	unpack(raw, u);
	out->generation = (uint8_t) generation;
	out->personality = rd32(u);
	out->storedSpecies = rd16(u + 0x08);
	if (out->storedSpecies == 0 || data_checksum(u) != rd16(u + 6)) return false;
	if (out->storedSpecies > (generation == 4 ? HG_ENGINE_LAST_SPECIES : 649)) return false;
	/* the bank's form (pk_nds_save_take): Dex numbers, regional forms by their official numbers */
	out->species = (uint16_t) (out->storedSpecies <= 1025 ? out->storedSpecies : 0);

	out->heldItem = rd16(u + 0x0A);
	out->tid = rd16(u + 0x0C);
	out->sid = rd16(u + 0x0E);
	out->experience = rd32(u + 0x10);
	out->friendship = u[0x14];
	out->ability = u[0x15];
	out->markings = u[0x16];
	out->language = u[0x17];
	memcpy(out->evs, u + 0x18, 6);
	memcpy(out->contest, u + 0x1E, 6);
	for (int i = 0; i < 4; ++i) {
		out->moves[i] = rd16(u + 0x28 + 2 * i);
		out->pp[i] = u[0x30 + i];
		out->ppUps[i] = u[0x34 + i];
	}
	uint32_t iv = rd32(u + 0x38);
	for (int i = 0; i < 6; ++i) out->ivs[i] = (uint8_t) ((iv >> (5 * i)) & 31);
	out->isEgg = (iv >> 30) & 1;
	out->isNicknamed = (iv >> 31) & 1;
	uint8_t flags = u[0x40];
	out->fatefulEncounter = flags & 1;
	out->gender = (flags & 4) ? 2 : (flags & 2) ? 1 : 0;
	out->form = flags >> 3;
	if (generation == 4) out->regional = (uint8_t) pk_regional_of_form(out->species, out->form);
	if (generation == 5) {
		out->nature = u[0x41] < 25 ? u[0x41] : (uint8_t) (out->personality % 25);
		out->hiddenAbility = u[0x42] & 1;
	} else {
		out->nature = (uint8_t) (out->personality % 25);
	}
	out->originGame = u[0x5F];
	out->eggYear = u[0x78];
	out->eggMonth = u[0x79];
	out->eggDay = u[0x7A];
	out->metYear = u[0x7B];
	out->metMonth = u[0x7C];
	out->metDay = u[0x7D];
	out->eggLocation = rd16(u + 0x7E);
	out->metLocation = rd16(u + 0x80);
	if (generation == 4) {
		/* Platinum and HeartGold/SoulSilver keep their newer locations apart. */
		if (rd16(u + 0x44)) out->eggLocation = rd16(u + 0x44);
		if (rd16(u + 0x46)) out->metLocation = rd16(u + 0x46);
	}
	out->pokerus = u[0x82];
	out->ball = u[0x83];
	if (generation == 4 && u[0x86] > out->ball) out->ball = u[0x86];
	out->metLevel = u[0x84] & 0x7F;
	out->otGender = u[0x84] >> 7;
	out->encounterType = u[0x85];
	out->ribbonCount = popcount32(rd32(u + 0x24)) + popcount32(rd32(u + 0x3C)) + popcount32(rd32(u + 0x60));

	unsigned pidx = (out->personality >> 16) ^ (out->personality & 0xFFFF);
	out->isShiny = (out->tid ^ out->sid ^ pidx) < 8;

	unsigned type = 0, power = 0;
	for (int i = 0; i < 6; ++i) {
		type |= (out->ivs[i] & 1u) << i;
		power |= ((out->ivs[i] >> 1) & 1u) << i;
	}
	out->hiddenPowerType = (uint8_t) (type * 15 / 63);
	out->hiddenPowerPower = (uint8_t) (power * 40 / 63 + 30);

	decode_text(generation, u + 0x48, 11, out->nickname, sizeof(out->nickname));
	decode_text(generation, u + 0x68, 8, out->otName, sizeof(out->otName));
	out->valid = true;
	return true;
}

/* ---------- Names and stats ---------- */

/* The species after the 3DS's 721 (Rowlet .. Pecharunt, 722 .. 1025): what ROM hacks of the DS games add (Origin
 * HeartGold), their French names. */
static const char* const NAMES_722[304] = {
	"Brindibou", "Efflèche", "Archéduc", "Flamiaou", "Matoufeu", "Félinferno", "Otaquin", "Otarlette", "Oratoria",
	"Picassaut", "Piclairon", "Bazoucan", "Manglouton", "Argouste", "Larvibule", "Chrysapile", "Lucanon", "Crabagarre",
	"Crabominable", "Plumeline", "Bombydou", "Rubombelle", "Rocabot", "Lougaroc", "Froussardine", "Vorastérie",
	"Prédastérie", "Tiboudet", "Bourrinos", "Araqua", "Tarenbulle", "Mimantis", "Floramantis", "Spododo", "Lampignon",
	"Tritox", "Malamandre", "Nounourson", "Chelours", "Croquine", "Candine", "Sucreine", "Guérilande", "Gouroutan",
	"Quartermac", "Sovkipou", "Sarmuraï", "Bacabouh", "Trépassable", "Concombaffe", "Type:0", "Silvallié", "Météno",
	"Dodoala", "Boumata", "Togedemaru", "Mimiqui", "Denticrisse", "Draïeul", "Sinistrail", "Bébécaille", "Écaïd",
	"Ékaïser", "Tokorico", "Tokopiyon", "Tokotoro", "Tokopisco", "Cosmog", "Cosmovum", "Solgaleo", "Lunala", "Zéroïd",
	"Mouscoto", "Cancrelove", "Câblifère", "Bamboiselle", "Katagami", "Engloutyran", "Necrozma", "Magearna",
	"Marshadow", "Vémini", "Mandrillon", "Ama-Ama", "Pierroteknik", "Zeraora", "Meltan", "Melmetal", "Ouistempo",
	"Badabouin", "Gorythmic", "Flambino", "Lapyro", "Pyrobut", "Larméléon", "Arrozard", "Lézargus", "Rongourmand",
	"Rongrigou", "Minisange", "Bleuseille", "Corvaillus", "Larvadar", "Coléodôme", "Astronelle", "Goupilou",
	"Roublenard", "Tournicoton", "Blancoton", "Moumouton", "Moumouflon", "Khélocrok", "Torgamord", "Voltoutou",
	"Fulgudog", "Charbi", "Wagomine", "Monthracite", "Verpom", "Pomdrapi", "Dratatin", "Dunaja", "Dunaconda",
	"Nigosier", "Embrochet", "Hastacuda", "Toxizap", "Salarsen", "Grillepattes", "Scolocendre", "Poulpaf", "Krakos",
	"Théffroi", "Polthégeist", "Bibichut", "Chapotus", "Sorcilence", "Grimalin", "Fourbelin", "Angoliath", "Ixon",
	"Berserkatt", "Corayôme", "Palarticho", "M. Glaquette", "Tutétékri", "Crèmy", "Charmilly", "Hexadron", "Wattapik",
	"Frissonille", "Beldeneige", "Dolman", "Bekaglaçon", "Wimessir", "Morpeko", "Charibari", "Pachyradjah", "Galvagon",
	"Galvagla", "Hydragon", "Hydragla", "Duralugon", "Fantyrm", "Dispareptil", "Lanssorien", "Zacian", "Zamazenta",
	"Éthernatos", "Wushours", "Shifours", "Zarude", "Regieleki", "Regidrago", "Blizzeval", "Spectreval", "Sylveroy",
	"Cerbyllin", "Hachécateur", "Ursaking", "Paragruel", "Farfurex", "Qwilpik", "Amovénus", "Poussacha", "Matourgeon",
	"Miascarade", "Chochodile", "Crocogril", "Flâmigator", "Coiffeton", "Canarbello", "Palmaval", "Gourmelet",
	"Fragroin", "Tissenboule", "Filentrappe", "Lilliterelle", "Gambex", "Pohm", "Pohmotte", "Pohmarmotte", "Compagnol",
	"Famignol", "Pâtachiot", "Briochien", "Olivini", "Olivado", "Arboliva", "Tapatoès", "Selutin", "Amassel",
	"Gigansel", "Charbambin", "Carmadura", "Malvalame", "Têtampoule", "Ampibidou", "Zapétrel", "Fulgulairo",
	"Grondogue", "Dogrino", "Gribouraigne", "Tag-Tag", "Virovent", "Virevorreur", "Terracool", "Terracruel", "Craparoi",
	"Pimito", "Scovilain", "Léboulérou", "Bérasca", "Flotillon", "Cléopsytra", "Forgerette", "Forgella", "Forgelina",
	"Taupikeau", "Triopikeau", "Lestombaile", "Dofin", "Superdofin", "Vrombi", "Vrombotor", "Motorizard", "Ferdeter",
	"Germéclat", "Floréclat", "Toutombe", "Tomberro", "Flamenroule", "Piétacé", "Balbalèze", "Délestin", "Oyacata",
	"Nigirigon", "Courrousinge", "Terraiste", "Farigiraf", "Deusolourdo", "Scalpereur", "Fort-Ivoire", "Hurle-Queue",
	"Fongus-Furie", "Flotte-Mèche", "Rampe-Ailes", "Pelage-Sablé", "Roue-de-Fer", "Hotte-de-Fer", "Paume-de-Fer",
	"Têtes-de-Fer", "Mite-de-Fer", "Épine-de-Fer", "Frigodo", "Cryodo", "Glaivodo", "Mordudor", "Gromago", "Chongjian",
	"Baojian", "Dinglu", "Yuyu", "Rugit-Lune", "Garde-de-Fer", "Koraidon", "Miraidon", "Serpente-Eau", "Vert-de-Fer",
	"Pomdramour", "Poltchageist", "Théffroyable", "Félicanis", "Fortusimia", "Favianos", "Ogerpon", "Pondralugon",
	"Pomdorochi", "Feu-Perçant", "Ire-Foudre", "Roc-de-Fer", "Chef-de-Fer", "Terapagos", "Pêchaminus"
};

const char* pk_nds_species_name(unsigned dex) {
	return dex < 650 ? pk_nds_species_names[dex] : dex < 722 ? pk_gen6_species_names[dex - 650] : dex <= 1025 ? NAMES_722[dex - 722] : NULL;
}
const char* pk_nds_move_name(unsigned move) { return move < 560 ? pk_nds_move_names[move] : NULL; }
const char* pk_nds_ability_name(unsigned ability) { return ability < 165 ? pk_nds_ability_names[ability] : NULL; }
const char* pk_nds_item_name(unsigned item) { return item < 639 ? pk_nds_item_names[item] : NULL; }

const char* pk_nds_type_name(unsigned type) { return type < 17 ? pk_nds_type_names[type] : type == 17 ? "Fée" : NULL; }

bool pk_nds_base_stats(unsigned dex, PKNDSBase* out) {
	if (dex == 0 || dex >= 722) return false;
	*out = dex < 650 ? pk_nds_base[dex] : pk_gen6_base[dex - 650];
	return true;
}

const char* pk_nds_ball_name(unsigned ball) {
	if (ball >= 1 && ball <= 16) return pk_nds_item_name(ball);
	if (ball >= 17 && ball <= 24) return pk_nds_item_name(492 + ball - 17);
	if (ball == 25) return pk_nds_item_name(576);
	return NULL;
}

uint8_t pk_nds_level(unsigned dex, uint32_t exp) {
	if (dex == 0 || dex >= 650) return 0;
	return pk_level_for_exp(pk_nds_base[dex].growthRate, exp);
}

bool pk_nds_calc_stats(unsigned dex, const uint8_t ivs[6], const uint8_t evs[6], unsigned level, unsigned nature,
                       uint16_t out[6]) {
	if (dex == 0 || dex >= 650 || level == 0) return false;
	PKBaseStats base;
	memset(&base, 0, sizeof(base));
	memcpy(base.baseStats, pk_nds_base[dex].stats, 6);
	pk_calc_stats(&base, ivs, evs, level, nature, 0, out);
	if (dex == 292) out[0] = 1; /* Shedinja */
	return true;
}

/* ---------- Save files ---------- */

struct PKNDSSave {
	uint8_t* data;
	size_t size;
	int game;
	int generation;
	/* Generation 4: the blocks in use (absolute offsets). */
	size_t general, generalSize, generalBase;
	size_t storage, storageSize, footerSize;
	size_t boxBase, boxStride, boxNames;
	size_t currentBoxOffset;
	/* Generation 5. */
	size_t mainSize, infoLength;
	unsigned boxCount;
	uint32_t dirtyBoxes;
	bool hgEngine;
	size_t dexAt; /* hg-engine: the dex in the general block (0: not known) */
	int dialect;  /* DIALECT_* */
};


/* How a save's game numbers its species: the retail games (to ARCEUS); hg-engine over the US HeartGold (Heartfelt Gold,
 * Chaos Purple: Dex numbers to ARCEUS, then its forms, then Dex + 50, pk_nds_national); Origin HeartGold (Dex numbers to
 * 1025, a form in the form bits, numbered its own way: ORIGIN_FORMS). */
enum { DIALECT_RETAIL = 0, DIALECT_HG_US, DIALECT_ORIGIN };

/* Origin HeartGold's regional forms: National number, the form bits' value, its two types (pk_regional.h's order), as its
 * ROM's form table and personal records have them. */
static const struct { uint16_t national; uint8_t form, type1, type2; } ORIGIN_FORMS[] = {
	{19, 1, 16, 0}, {20, 1, 16, 0}, {26, 1, 12, 13}, {27, 1, 14, 8}, {28, 1, 14, 8}, {37, 1, 14, 14}, {38, 1, 14, 17}, {50, 1, 4, 8}, {51, 1, 4, 8}, {52, 1, 16, 16}, {52, 2, 8, 8}, {53, 1, 16, 16}, {74, 1, 5, 12}, {75, 1, 5, 12}, {76, 1, 5, 12}, {77, 1, 13, 13}, {78, 1, 13, 17}, {79, 1, 13, 13}, {80, 1, 3, 13}, {83, 1, 1, 1}, {88, 1, 3, 16}, {89, 1, 3, 16}, {103, 1, 11, 15}, {105, 1, 9, 7}, {110, 1, 3, 17}, {122, 1, 14, 13}, {144, 1, 13, 2}, {145, 1, 1, 2}, {146, 1, 16, 2}, {199, 1, 3, 13}, {222, 1, 7, 7}, {263, 1, 16, 0}, {264, 1, 16, 0}, {554, 2, 14, 14}, {555, 2, 14, 14}, {555, 3, 14, 9}, {562, 1, 4, 7}, {618, 1, 4, 8}, {58, 1, 9, 5}, {59, 1, 9, 5}, {100, 1, 12, 11}, {101, 1, 12, 11}, {128, 1, 1, 1}, {128, 2, 1, 9}, {128, 3, 1, 10}, {157, 1, 9, 7}, {194, 1, 3, 4}, {211, 1, 16, 3}, {215, 1, 1, 3}, {503, 1, 10, 16}, {549, 1, 11, 1}, {570, 1, 0, 7}, {571, 1, 0, 7}, {628, 1, 13, 2}, {705, 1, 8, 15}, {706, 1, 8, 15}, {713, 1, 14, 5}, {724, 1, 11, 1}
};

static int origin_regional(unsigned national, unsigned form) {
	for (size_t i = 0; i < sizeof ORIGIN_FORMS / sizeof ORIGIN_FORMS[0]; i++)
		if (ORIGIN_FORMS[i].national == national && ORIGIN_FORMS[i].form == form)
			return pk_regional_find(national, ORIGIN_FORMS[i].type1, ORIGIN_FORMS[i].type2);
	return 0;
}

unsigned pk_nds_national(unsigned stored) {
	if (stored <= 493) return stored;
	if (stored >= 544 && stored <= 1075) return stored - 50;
	return 0;
}

bool pk_nds_save_hg_engine(const PKNDSSave* s) { return s && s->hgEngine; }

bool pk_nds_save_mon_decode(const PKNDSSave* s, const uint8_t* raw, size_t size, PKNDSMon* out) {
	uint8_t bank[PK_NDS_MON_SIZE];
	memset(out, 0, sizeof(*out));
	if (!s || size < PK_NDS_MON_SIZE) return false;
	if (pk_nds_save_take(s, raw, bank) == PK_OK) return pk_nds_mon_decode(s->generation, bank, sizeof bank, out);
	/* a hack's creature the bank can't keep (a Chaos Purple form): its game's id, no Dex number */
	if (!pk_nds_mon_decode(s->generation, raw, size, out)) return false;
	out->species = 0;
	out->regional = 0;
	return true;
}

void pk_regional_full_name(char* out, size_t cap, const char* base, int regional, bool french) {
	pk_regional_name(out, cap, base ? base : "", regional, french);
}

typedef struct {
	int game;
	size_t generalSize, storageStart, storageSize, footerSize, trainer;
	bool hgEngine;
	unsigned boxes;  /* the PC's boxes */
	size_t dex;      /* hg-engine: the dex's offset in the general block (0: not known) */
	int dialect;     /* how its species ids read (DIALECT_*) */
} Gen4Layout;

static const Gen4Layout kGen4[] = {
	{PK_NDS_DP, 0xC100, 0xC100, 0x121E0, 0x14, 0x64, false, 18, 0, DIALECT_RETAIL},
	{PK_NDS_PT, 0xCF2C, 0xCF2C, 0x121E4, 0x14, 0x68, false, 18, 0, DIALECT_RETAIL},
	{PK_NDS_HGSS, 0xF628, 0xF700, 0x12310, 0x10, 0x64, false, 18, 0, DIALECT_RETAIL},
	/* hg-engine over the US HeartGold (Chaos Purple): its bag grown, the general block to 0xFFA0; 30 boxes
	 * (0x1000 each), then the current box (0x1E000) and the 30 names (0x1E008); the dex at 0x14A8 (a bit per
	 * species id: caught +4, seen +0x400). Checked on a Chaos Purple save. */
	{PK_NDS_HGSS, 0xFFA0, 0x10000, 0x1E4FC, 0x10, 0x64, true, 30, 0x14A8, DIALECT_HG_US},
	/* hg-engine as Origin builds it: the general block to 0xF7CC, then 24 boxes (0x1000 each), the current box
	 * (0x18000) and the 24 names (0x18008), the storage block 0x18408 long from 0xF800. Its dex isn't read (its
	 * flags are laid out otherwise). Checked on an Origin save. */
	{PK_NDS_HGSS, 0xF7CC, 0xF800, 0x18408, 0x10, 0x64, true, 24, 0, DIALECT_ORIGIN},
};

enum { FIRST = 0, SECOND = 1, SAME = 2 };

static int compare_counters(uint32_t a, uint32_t b) {
	if (a == 0xFFFFFFFFu && b != 0xFFFFFFFEu) return SECOND;
	if (b == 0xFFFFFFFFu && a != 0xFFFFFFFEu) return FIRST;
	if (a > b) return FIRST;
	if (a < b) return SECOND;
	return SAME;
}

/* Which partition holds the newest copy of a block (PKHeX's rule). */
static int newest(const uint8_t* data, size_t begin, size_t length) {
	size_t a = begin + length - 0x14, b = a + PARTITION;
	int major = compare_counters(rd32(data + a), rd32(data + b));
	if (major != SAME) return major;
	return compare_counters(rd32(data + a + 4), rd32(data + b + 4)) == SECOND ? SECOND : FIRST;
}

static bool block_ok(const uint8_t* block, size_t size, size_t footer) {
	if (rd32(block + size - 0xC) != size) return false;
	return crc16_ccitt(block, size - footer) == rd16(block + size - 2);
}

/* Picks the copy in use, falling back to the other if its checksum is bad. */
static bool pick_block(const uint8_t* data, size_t begin, size_t length, size_t footer, size_t* where) {
	int first = newest(data, begin, length);
	size_t preferred = begin + (first == FIRST ? 0 : PARTITION);
	size_t other = begin + (first == FIRST ? PARTITION : 0);
	if (block_ok(data + preferred, length, footer)) {
		*where = preferred;
		return true;
	}
	if (block_ok(data + other, length, footer)) {
		*where = other;
		return true;
	}
	return false;
}

static bool open_gen4(PKNDSSave* s, int* err) {
	for (size_t i = 0; i < sizeof(kGen4) / sizeof(kGen4[0]); ++i) {
		const Gen4Layout* l = &kGen4[i];
		bool sized = false;
		for (size_t p = 0; p < 2 * PARTITION; p += PARTITION)
			if (rd32(s->data + p + l->generalSize - 0xC) == l->generalSize &&
			    rd32(s->data + p + l->storageStart + l->storageSize - 0xC) == l->storageSize)
				sized = true;
		if (!sized) continue;
		if (!pick_block(s->data, 0, l->generalSize, l->footerSize, &s->general) ||
		    !pick_block(s->data, l->storageStart, l->storageSize, l->footerSize, &s->storage)) {
			*err = PK_ERR_CHECKSUM;
			return false;
		}
		s->game = l->game;
		s->generation = 4;
		s->generalSize = l->generalSize;
		s->storageSize = l->storageSize;
		s->footerSize = l->footerSize;
		s->boxCount = l->boxes;
		s->dexAt = l->dex;
		s->dialect = l->dialect;
		s->hgEngine = l->hgEngine;
		if (l->game == PK_NDS_HGSS) {
			s->boxBase = 0;
			s->boxStride = 0x1000;
			s->boxNames = s->boxCount * 0x1000 + 8;
			s->currentBoxOffset = s->boxCount * 0x1000;
		} else {
			s->boxBase = 4;
			s->boxStride = 0xFF0;
			s->boxNames = 4 + 18 * 0xFF0;
			s->currentBoxOffset = 0;
		}
		s->generalBase = s->general;
		s->general += l->trainer; /* the trainer */
		return true;
	}
	return false;
}

static size_t gen5_footer(const PKNDSSave* s) { return s->mainSize - 0x100; }

static bool gen5_block_ok(const uint8_t* data, size_t offset, size_t length, size_t mirror) {
	uint16_t crc = crc16_ccitt(data + offset, length);
	return crc == rd16(data + offset + length + 2) && crc == rd16(data + mirror);
}

static bool open_gen5(PKNDSSave* s, int* err) {
	static const struct { int game; size_t mainSize, infoLength; } kinds[] = {
		{PK_NDS_BW, 0x24000, 0x8C},
		{PK_NDS_B2W2, 0x26000, 0x94},
	};
	for (size_t k = 0; k < 2; ++k) {
		size_t footer = kinds[k].mainSize - 0x100;
		const uint8_t* info = s->data + footer;
		if (crc16_ccitt(info, kinds[k].infoLength) != rd16(info + kinds[k].infoLength + 0xE)) continue;
		s->game = kinds[k].game;
		s->generation = 5;
		s->mainSize = kinds[k].mainSize;
		s->infoLength = kinds[k].infoLength;
		/* Box names and layout, then the 24 boxes. */
		if (!gen5_block_ok(s->data, 0, 0x3E0, footer)) {
			*err = PK_ERR_CHECKSUM;
			return false;
		}
		for (int box = 0; box < 24; ++box) {
			if (!gen5_block_ok(s->data, 0x400 + 0x1000 * (size_t) box, 0xFF0, footer + 2 + 2 * (size_t) box)) {
				*err = PK_ERR_CHECKSUM;
				return false;
			}
		}
		unsigned unlocked = s->data[0x3DD];
		s->boxCount = unlocked == 0 ? 8 : unlocked > 24 ? 24 : unlocked;
		s->boxBase = 0x400;
		s->boxStride = 0x1000;
		s->boxNames = 4;
		s->currentBoxOffset = 0;
		s->storage = 0;
		s->general = 0x19400 + 4;
		return true;
	}
	return false;
}

PKNDSSave* pk_nds_save_open(const uint8_t* data, size_t size, int* err) {
	int dummy;
	if (!err) err = &dummy;
	*err = PK_OK;
	if (!data || size < PK_NDS_SAVE_SIZE) {
		*err = PK_ERR_SIZE;
		return NULL;
	}
	PKNDSSave* s = calloc(1, sizeof(*s));
	if (!s || !(s->data = malloc(size))) {
		free(s);
		*err = PK_ERR_MEMORY;
		return NULL;
	}
	memcpy(s->data, data, size);
	s->size = size;
	if (open_gen4(s, err) || (*err == PK_OK && open_gen5(s, err))) return s;
	if (*err == PK_OK) *err = PK_ERR_NO_SLOT;
	pk_nds_save_free(s);
	return NULL;
}

void pk_nds_save_free(PKNDSSave* s) {
	if (!s) return;
	free(s->data);
	free(s);
}

int pk_nds_save_game(const PKNDSSave* s) { return s->game; }
int pk_nds_save_generation(const PKNDSSave* s) { return s->generation; }

void pk_nds_save_trainer_name(const PKNDSSave* s, char* out, size_t outSize) {
	decode_text(s->generation, s->data + s->general, 8, out, outSize);
}

uint16_t pk_nds_save_trainer_id(const PKNDSSave* s) { return rd16(s->data + s->general + 0x10); }

unsigned pk_nds_box_count(const PKNDSSave* s) { return s->boxCount; }

int pk_nds_current_box(const PKNDSSave* s) {
	int box = s->data[s->storage + s->currentBoxOffset];
	return box < (int) s->boxCount ? box : 0;
}

void pk_nds_box_name(const PKNDSSave* s, int box, char* out, size_t outSize) {
	if (outSize) out[0] = 0;
	if (box < 0 || box >= (int) s->boxCount) return;
	size_t stride = s->generation == 4 ? 40 : 0x28;
	size_t chars = s->generation == 4 ? 20 : 10;
	decode_text(s->generation, s->data + s->storage + s->boxNames + stride * (size_t) box, chars, out, outSize);
}

static uint8_t* slot_ptr(const PKNDSSave* s, int box, int slot) {
	if (box < 0 || box >= (int) s->boxCount || slot < 0 || slot >= 30) return NULL;
	return s->data + s->storage + s->boxBase + s->boxStride * (size_t) box + PK_NDS_MON_SIZE * (size_t) slot;
}

bool pk_nds_box_mon(const PKNDSSave* s, int box, int slot, uint8_t* raw) {
	const uint8_t* p = slot_ptr(s, box, slot);
	if (!p || pk_nds_mon_is_empty(p)) return false;
	memcpy(raw, p, PK_NDS_MON_SIZE);
	return true;
}

/* What the game can hold: a newer creature, move or item would break it. */
static bool fits_game(const PKNDSSave* s, const PKNDSMon* mon) {
	unsigned maxItem, maxMove, maxAbility;
	switch (s->game) {
	case PK_NDS_DP: maxItem = 464, maxMove = 467, maxAbility = 123; break;
	case PK_NDS_PT: maxItem = 467, maxMove = 467, maxAbility = 123; break;
	case PK_NDS_HGSS:
		if (s->hgEngine) maxItem = 1000, maxMove = 923, maxAbility = 255;
		else maxItem = 536, maxMove = 467, maxAbility = 123;
		break;
	case PK_NDS_BW: maxItem = 632, maxMove = 559, maxAbility = 164; break;
	default: maxItem = 638, maxMove = 559, maxAbility = 164; break;
	}
	/* A hack's creature past ARCEUS (or one of its forms) only into a game of the same engine. */
	if (s->generation == 4 && !s->hgEngine && mon->storedSpecies > 493) return false;
	/* Origin: Dex numbers to 1025 (its forms in the form bits) */
	if (s->dialect == DIALECT_ORIGIN && mon->storedSpecies > 1025) return false;
	if (mon->heldItem > maxItem || mon->ability > maxAbility) return false;
	for (int i = 0; i < 4; ++i)
		if (mon->moves[i] > maxMove) return false;
	return true;
}

int pk_nds_put_box_mon(PKNDSSave* s, int box, int slot, const uint8_t* raw) {
	uint8_t* p = slot_ptr(s, box, slot);
	if (!p) return PK_ERR_RANGE;
	PKNDSMon mon;
	if (!pk_nds_mon_decode(s->generation, raw, PK_NDS_MON_SIZE, &mon) || !fits_game(s, &mon)) return PK_ERR_INVALID_MON;
	if (!pk_nds_mon_is_empty(p)) return PK_ERR_OCCUPIED;
	memcpy(p, raw, PK_NDS_MON_SIZE);
	s->dirtyBoxes |= 1u << box;
	return PK_OK;
}

int pk_nds_clear_box_mon(PKNDSSave* s, int box, int slot) {
	uint8_t* p = slot_ptr(s, box, slot);
	if (!p) return PK_ERR_RANGE;
	pk_nds_empty_slot(p);
	s->dirtyBoxes |= 1u << box;
	return PK_OK;
}

bool pk_nds_first_empty(const PKNDSSave* s, int* box, int* slot) {
	int start = pk_nds_current_box(s);
	for (unsigned n = 0; n < s->boxCount; ++n) {
		int b = (int) ((start + n) % s->boxCount);
		for (int i = 0; i < 30; ++i) {
			if (pk_nds_mon_is_empty(slot_ptr(s, b, i))) {
				*box = b;
				*slot = i;
				return true;
			}
		}
	}
	return false;
}

size_t pk_nds_save_size(const PKNDSSave* s) { return s->size; }

size_t pk_nds_save_write(const PKNDSSave* s, uint8_t* out, size_t outSize) {
	if (outSize < s->size) return 0;
	memcpy(out, s->data, s->size);
	if (s->generation == 4) {
		uint8_t* block = out + s->storage;
		if (s->game == PK_NDS_HGSS && s->dirtyBoxes) {
			/* The game only re-saves boxes marked as changed: mark them all so
			 * its next save copies every box to the other partition. */
			wr32(block + s->currentBoxOffset + 4, (uint32_t) ((1ull << s->boxCount) - 1));
		}
		wr16(block + s->storageSize - 2, crc16_ccitt(block, s->storageSize - s->footerSize));
	} else {
		size_t footer = gen5_footer(s);
		for (int box = 0; box < 24; ++box) {
			if (!(s->dirtyBoxes & (1u << box))) continue;
			size_t offset = 0x400 + 0x1000 * (size_t) box;
			uint16_t crc = crc16_ccitt(out + offset, 0xFF0);
			wr16(out + offset + 0xFF2, crc);
			wr16(out + footer + 2 + 2 * (size_t) box, crc);
		}
		wr16(out + footer + s->infoLength + 0xE, crc16_ccitt(out + footer, s->infoLength));
	}
	return s->size;
}

/* ---------- Changes ---------- */

/* Shuffles plain A, B, C, D blocks back into the stored order and encrypts them. */
static void pack(const uint8_t* plain, uint8_t* raw) {
	unsigned order = ((rd32(plain) & 0x3E000u) >> 13) % 24;
	memcpy(raw, plain, 8);
	for (int pos = 0; pos < 4; ++pos) {
		int block = kOrders[order][pos] - 'A';
		memcpy(raw + 8 + 32 * pos, plain + 8 + 32 * block, 32);
	}
	pk_nds_crypt(raw);
}

static int utf8_next(const char** s) {
	const unsigned char* p = (const unsigned char*) *s;
	if (!*p) return -1;
	int cp, extra;
	if (p[0] < 0x80) { cp = p[0]; extra = 0; }
	else if ((p[0] & 0xE0) == 0xC0) { cp = p[0] & 0x1F; extra = 1; }
	else if ((p[0] & 0xF0) == 0xE0) { cp = p[0] & 0x0F; extra = 2; }
	else { cp = p[0] & 0x07; extra = 3; }
	++p;
	for (int i = 0; i < extra; ++i, ++p) {
		if ((*p & 0xC0) != 0x80) return -2;
		cp = (cp << 6) | (*p & 0x3F);
	}
	*s = (const char*) p;
	return cp;
}

static bool encode_text(int generation, const char* text, uint8_t* out, size_t chars) {
	uint16_t buf[11];
	size_t n = 0;
	const char* s = text;
	int cp;
	while ((cp = utf8_next(&s)) >= 0) {
		if (n + 1 >= chars) return false;
		uint16_t value = 0;
		if (generation == 4) {
			if (cp == 0x2642) cp = 0x246D; /* stored as the games' own signs, see decode_text */
			if (cp == 0x2640) cp = 0x246E;
			for (size_t i = 1; i < pk_nds_charset_count; ++i) {
				if (pk_nds_charset[i] == (uint32_t) cp) {
					value = (uint16_t) i;
					break;
				}
			}
			if (value == 0) return false;
		} else {
			if (cp > 0xFFFF) return false;
			value = (uint16_t) cp;
		}
		buf[n++] = value;
	}
	if (cp == -2 || n == 0) return false;
	for (size_t i = 0; i < chars; ++i) {
		wr16(out + 2 * i, i < n ? buf[i] : 0xFFFF);
	}
	return true;
}

bool pk_nds_set_species(int generation, uint8_t* raw, uint16_t species, uint16_t heldItem, int ability,
                        const char* nickname) {
	PKNDSMon mon;
	if (!raw || species == 0 || species > (generation == 4 ? 493 : 649) ||
	    !pk_nds_mon_decode(generation, raw, PK_NDS_MON_SIZE, &mon)) {
		return false;
	}
	uint8_t u[PK_NDS_MON_SIZE];
	unpack(raw, u);
	wr16(u + 0x08, species);
	wr16(u + 0x0A, heldItem);
	if (ability >= 0 && ability < 256) u[0x15] = (uint8_t) ability;
	if (nickname && !encode_text(generation, nickname, u + 0x48, 11)) return false;
	wr16(u + 6, data_checksum(u));
	pack(u, raw);
	return true;
}

/* ---------- Team and dex ---------- */

int pk_nds_party(const PKNDSSave* s, uint8_t* out) {
	if (!s || !out) return 0;
	size_t at, size;
	if (s->generation == 4) {
		at = s->generalBase + (s->game == PK_NDS_PT ? 0xA0 : 0x98);
		size = 236;
	} else {
		at = 0x18E00 + 8;
		size = 220;
	}
	if (at + 6 * size > s->size) return 0;
	unsigned count = s->data[at - 4];
	if (count > 6) return 0;
	int n = 0;
	for (unsigned i = 0; i < count; ++i) {
		const uint8_t* mon = s->data + at + i * size;
		PKNDSMon decoded;
		if (!pk_nds_mon_decode(s->generation, mon, PK_NDS_MON_SIZE, &decoded)) continue;
		memcpy(out + (size_t) n * PK_NDS_MON_SIZE, mon, PK_NDS_MON_SIZE);
		++n;
	}
	return n;
}

static void or_bits(uint8_t* out, const uint8_t* in, size_t bytes, size_t maxDex) {
	for (size_t i = 0; i < bytes && i * 8 < maxDex; ++i) out[i] |= in[i];
	size_t last = maxDex / 8;
	if (last < PK_DEX_FLAG_BYTES) out[last] &= (uint8_t) ((1u << (maxDex % 8)) - 1);
	for (size_t i = last + 1; i < PK_DEX_FLAG_BYTES; ++i) out[i] = 0;
}

bool pk_nds_dex(const PKNDSSave* s, uint8_t caught[PK_DEX_FLAG_BYTES], uint8_t seen[PK_DEX_FLAG_BYTES]) {
	if (!s) return false;
	memset(caught, 0, PK_DEX_FLAG_BYTES);
	memset(seen, 0, PK_DEX_FLAG_BYTES);
	if (s->generation == 4 && s->hgEngine) {
		/* A bit per species id, mapped to the National Dex numbers this table holds (to 649). */
		if (!s->dexAt) return false;
		size_t at = s->generalBase + s->dexAt;
		if (at + 0x400 + 0xC0 > s->size || rd32(s->data + at) != 0xBEEFCAFEu) return false;
		for (unsigned id = 1; id <= 0xC0 * 8; ++id) {
			unsigned dex = pk_nds_national(id);
			if (!dex || dex > 649) continue;
			unsigned bit = id - 1;
			if (s->data[at + 4 + bit / 8] >> (bit % 8) & 1) caught[(dex - 1) / 8] |= (uint8_t) (1u << ((dex - 1) % 8));
			if (s->data[at + 0x400 + bit / 8] >> (bit % 8) & 1) seen[(dex - 1) / 8] |= (uint8_t) (1u << ((dex - 1) % 8));
		}
	} else if (s->generation == 4) {
		size_t at = s->generalBase + (s->game == PK_NDS_PT ? 0x1328 : s->game == PK_NDS_HGSS ? 0x12B8 : 0x12DC);
		if (at + 0x84 > s->size || rd32(s->data + at) != 0xBEEFCAFEu) return false;
		or_bits(caught, s->data + at + 4, 0x40, 493);
		or_bits(seen, s->data + at + 0x44, 0x40, 493);
	} else {
		size_t at = s->game == PK_NDS_BW ? 0x21600 : 0x21400;
		if (at + 0x8 + 5 * 0x54 > s->size || rd32(s->data + at) != 0xBEEFCAFEu) return false;
		or_bits(caught, s->data + at + 8, 0x54, 649);
		for (int k = 0; k < 4; ++k) or_bits(seen, s->data + at + 0x5C + 0x54 * (size_t) k, 0x54, 649);
	}
	for (size_t i = 0; i < PK_DEX_FLAG_BYTES; ++i) seen[i] |= caught[i];
	return true;
}

/* ---------- The bank's form of a creature: every game's alike ---------- */

/* Origin HeartGold's items: its number -> the official one, where they differ (by their names in its ROM: Eviolite at
 * 110, Air Balloon at 252 and 576...). */
static const uint16_t ORIGIN_ITEMS[][2] = {
	{110, 538}, {111, 639}, {252, 541}, {324, 540}, {426, 737}, {439, 478}, {441, 123}, {448, 874}, {455, 651}, {486, 487}, {487, 486}, {536, 455}, {537, 618}, {538, 619}, {539, 620}, {540, 690}, {541, 691}, {542, 692}, {543, 693}, {544, 694}, {575, 545}, {576, 541}, {577, 580}, {578, 581}, {579, 544}, {580, 591}, {581, 546}, {582, 583}, {583, 547}, {584, 538}, {585, 539}, {586, 582}, {587, 537}, {588, 542}, {589, 543}, {590, 540}, {591, 134}, {592, 645}, {593, 640}, {594, 648}, {595, 708}, {596, 647}, {597, 650}, {598, 709}, {599, 649}, {600, 639}, {601, 646}, {602, 846}, {603, 852}, {604, 795}, {605, 796}, {606, 849}, {607, 880}, {608, 879}, {609, 853}, {610, 854}, {611, 855}, {612, 856}, {664, 686}, {665, 687}, {666, 688}, {667, 710}, {668, 711}, {669, 572}, {670, 573}, {675, 118}, {676, 119}, {677, 116}, {678, 117}, {679, 881}, {680, 884}, {681, 883}, {682, 882}, {683, 576}, {684, 851}, {685, 564}, {686, 553}, {687, 556}, {688, 554}, {689, 555}, {690, 559}, {691, 558}, {692, 560}, {693, 563}, {694, 548}, {695, 549}, {696, 551}, {697, 550}, {698, 557}, {699, 552}, {700, 561}, {701, 562}, {702, 715}, {703, 904}, {704, 905}, {705, 906}, {706, 907}, {707, 908}, {708, 909}, {709, 910}, {710, 911}, {711, 912}, {712, 913}, {713, 914}, {714, 915}, {715, 916}, {716, 917}, {717, 918}, {718, 919}, {719, 920}, {720, 644}, {723, 584}, {724, 585}, {725, 586}, {726, 587}, {727, 588}, {728, 589}, {729, 590}, {730, 565}, {731, 566}, {732, 567}, {733, 568}, {734, 569}, {735, 570}, {736, 571}, {738, 638}, {739, 765}, {742, 631}, {743, 632}, {747, 847}, {748, 857}, {749, 858}, {750, 616}, {751, 617}, {762, 696}, {763, 115}, {764, 877}, {765, 773}, {767, 903}, {768, 874}, {769, 113}
};
/* ... and those no official game has, or not told apart (Charizardite, its Gen 3 Mail, Gen 8 and 9 items): the bank
 * keeps them as 0x8000 + its number, for Origin only. */
static const uint16_t ORIGIN_OWN_ITEMS[] = {114, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 325, 427, 429, 438, 440, 451, 452, 473, 478, 479, 484, 504, 533, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 559, 560, 561, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 613, 614, 615, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 629, 630, 631, 632, 633, 634, 635, 636, 637, 638, 639, 640, 641, 642, 643, 644, 645, 646, 647, 648, 649, 650, 651, 652, 653, 654, 655, 656, 657, 658, 659, 660, 661, 662, 663, 671, 672, 673, 674, 721, 722, 737, 740, 741, 744, 745, 746, 752, 753, 754, 755, 756, 757, 758, 759, 760, 761, 766, 770, 771, 772, 773, 774, 775, 776, 777, 778, 779, 780, 781, 782, 783, 784, 785, 786, 787, 788, 789, 790};
#define ORIGIN_OWN 0x8000u
#define CHAOS_OWN 0x4000u

static bool origin_own_item(unsigned item) {
	for (size_t i = 0; i < sizeof ORIGIN_OWN_ITEMS / sizeof ORIGIN_OWN_ITEMS[0]; i++)
		if (ORIGIN_OWN_ITEMS[i] == item) return true;
	return false;
}

/* An item number of Origin's that isn't the official one's (moved, or its own). */
static bool origin_moved_item(unsigned item) {
	if (origin_own_item(item)) return true;
	for (size_t i = 0; i < sizeof ORIGIN_ITEMS / sizeof ORIGIN_ITEMS[0]; i++)
		if (ORIGIN_ITEMS[i][0] == item) return true;
	return false;
}

/* A held item into the bank's numbering: the official one, else 0x8000 / 0x4000 + the game's (Origin / Chaos Purple). */
static unsigned item_take(int dialect, unsigned item) {
	if (!item || dialect == DIALECT_RETAIL) return item;
	if (dialect == DIALECT_ORIGIN) {
		for (size_t i = 0; i < sizeof ORIGIN_ITEMS / sizeof ORIGIN_ITEMS[0]; i++)
			if (ORIGIN_ITEMS[i][0] == item) return ORIGIN_ITEMS[i][1];
		return origin_own_item(item) || item > 0x3FFF ? ORIGIN_OWN | item : item;
	}
	/* Chaos Purple / Heartfelt: their items aren't known here; the retail ones where hg-engine (Origin) didn't move
	 * them, the others theirs only */
	return item <= 536 && !origin_moved_item(item) ? item : CHAOS_OWN | item;
}

/* The bank's item into a game's numbering: 0 = nothing held, -1 = the game hasn't it. */
static long item_give(int dialect, int generation, unsigned game, unsigned item) {
	if (!item) return 0;
	if (dialect == DIALECT_ORIGIN) {
		if (item & ORIGIN_OWN) return item & ~ORIGIN_OWN;
		if (item & CHAOS_OWN) return -1;
		for (size_t i = 0; i < sizeof ORIGIN_ITEMS / sizeof ORIGIN_ITEMS[0]; i++)
			if (ORIGIN_ITEMS[i][1] == item) return ORIGIN_ITEMS[i][0];
		return item <= 790 && !origin_moved_item(item) ? (long) item : -1;
	}
	if (dialect == DIALECT_HG_US) {
		if (item & CHAOS_OWN) return item & ~CHAOS_OWN;
		return item <= 536 && !origin_moved_item(item) ? (long) item : -1;
	}
	if (item & (ORIGIN_OWN | CHAOS_OWN)) return -1;
	unsigned max = generation == 5 ? (game == PK_NDS_BW ? 632u : 638u) : game == PK_NDS_DP ? 464u : game == PK_NDS_PT ? 467u : 536u;
	return item <= max ? (long) item : -1;
}

/* Origin's form bits for a regional form (its own numbering), -1 none. */
static int origin_form_of(int regional) {
	if (regional < 1) return -1;
	const PKRegionalForm* f = &pk_regional_forms[regional - 1];
	for (size_t i = 0; i < sizeof ORIGIN_FORMS / sizeof ORIGIN_FORMS[0]; i++)
		if (ORIGIN_FORMS[i].national == f->national &&
		    pk_regional_find(f->national, ORIGIN_FORMS[i].type1, ORIGIN_FORMS[i].type2) == regional)
			return ORIGIN_FORMS[i].form;
	return -1;
}

/* [raw]'s species id, form bits (-1: kept) and held item (-1: kept) changed, its checksum made again: false when it
 * doesn't read. */
static bool rewrite(const uint8_t* raw, unsigned species, int form, long item, uint8_t* out) {
	uint8_t u[PK_NDS_MON_SIZE];
	unpack(raw, u);
	if (data_checksum(u) != rd16(u + 6)) return false;
	u[0x08] = (uint8_t) species;
	u[0x09] = (uint8_t) (species >> 8);
	if (item >= 0) {
		u[0x0A] = (uint8_t) item;
		u[0x0B] = (uint8_t) (item >> 8);
	}
	if (form >= 0) u[0x40] = (uint8_t) ((u[0x40] & 7) | (form & 31) << 3);
	const uint16_t sum = data_checksum(u);
	u[6] = (uint8_t) sum;
	u[7] = (uint8_t) (sum >> 8);
	pack(u, out);
	return true;
}

int pk_nds_save_take(const PKNDSSave* s, const uint8_t* raw, uint8_t* out) {
	PKNDSMon m;
	if (!s || !raw || !pk_nds_mon_decode(s->generation, raw, PK_NDS_MON_SIZE, &m)) return PK_ERR_INVALID_MON;
	if (s->generation != 4 || s->dialect == DIALECT_RETAIL) {
		memcpy(out, raw, PK_NDS_MON_SIZE);
		return PK_OK;
	}
	const unsigned stored = m.storedSpecies;
	const long item = (long) item_take(s->dialect, m.heldItem);
	unsigned national = stored;
	int form = -1;
	if (s->dialect == DIALECT_HG_US) {
		/* Dex numbers to ARCEUS, then its forms (not known here), then Dex + 50 */
		national = stored <= 493 ? stored : pk_nds_national(stored);
		if (!national) return PK_ERR_INVALID_MON;
	} else {
		/* Origin: Dex numbers; a regional form's bits its own way -> the official number; another form whose number
		 * is a regional one's officially (a Mega's, out of battle the species' own) -> the species' own form */
		if (stored > 1025) return PK_ERR_INVALID_MON;
		const int regional = origin_regional(stored, m.form);
		if (regional) form = pk_regional_form(regional);
		else if (m.form && pk_regional_of_form(stored, m.form)) form = 0;
	}
	if (national == stored && form < 0 && item == m.heldItem) {
		memcpy(out, raw, PK_NDS_MON_SIZE);
		return PK_OK;
	}
	return rewrite(raw, national, form, item, out) ? PK_OK : PK_ERR_INVALID_MON;
}

int pk_nds_save_give(const PKNDSSave* s, const uint8_t* bank, uint8_t* out) {
	PKNDSMon m;
	if (!s || !bank || !pk_nds_mon_decode(s->generation, bank, PK_NDS_MON_SIZE, &m) || !m.species)
		return PK_ERR_INVALID_MON;
	const long item = item_give(s->dialect, s->generation, (unsigned) s->game, m.heldItem);
	if (item < 0) return PK_ERR_ITEM;
	if (s->generation != 4) {
		memcpy(out, bank, PK_NDS_MON_SIZE);
		return PK_OK;
	}
	const unsigned national = m.species;
	unsigned stored = national;
	int form = -1;
	if (s->dialect == DIALECT_RETAIL || s->dialect == DIALECT_HG_US) {
		if (m.regional) return PK_ERR_INVALID_MON; /* no regional form in these (Chaos Purple's: not known here) */
		if (national <= 493) {
			/* a hack's other form (one of Origin's) where the retail games have none */
			static const uint16_t forms[] = {172, 201, 351, 386, 412, 413, 422, 423, 479, 487, 492, 493};
			bool hasForms = false;
			for (size_t i = 0; i < sizeof forms / sizeof forms[0]; i++) hasForms |= forms[i] == national;
			if (s->dialect == DIALECT_RETAIL && m.form && !hasForms) return PK_ERR_INVALID_MON;
		} else {
			if (s->dialect == DIALECT_RETAIL) return PK_ERR_INVALID_MON;
			stored = national + 50;
		}
	} else if (m.regional) {
		form = origin_form_of(m.regional);
		if (form < 0) return PK_ERR_INVALID_MON;
	} else if (m.form && origin_regional(national, m.form)) {
		form = 0; /* a form whose number is one of Origin's regional ones: the species' own form */
	}
	if (stored == m.storedSpecies && form < 0 && item == m.heldItem) {
		memcpy(out, bank, PK_NDS_MON_SIZE);
		return PK_OK;
	}
	return rewrite(bank, stored, form, item, out) ? PK_OK : PK_ERR_INVALID_MON;
}
