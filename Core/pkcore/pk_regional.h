/* Regional forms (Alola, Galar, Hisui, Paldea): creatures that came after the DS games and that ROM hacks add as forms of
 * an older species - an hg-engine HeartGold (Origin), a CFRU FireRed (Unbound). A hack numbers its forms its own way
 * (Origin's Slowbro: form 1 is the Galarian one, form 2 the Mega), so a form is told by its National number and its two
 * types, read from the hack's own data: no two regional forms of one species share their types.
 *
 * Header only, shared by pkcore (the bank), the DS engine and the GBA engine. Types are in the 18-type order without the
 * DS games' "???": 0 Normal, 1 Fighting, 2 Flying, 3 Poison, 4 Ground, 5 Rock, 6 Bug, 7 Ghost, 8 Steel, 9 Fire,
 * 10 Water, 11 Grass, 12 Electric, 13 Psychic, 14 Ice, 15 Dragon, 16 Dark, 17 Fairy (pk_regional_type_*). */
#ifndef PK_REGIONAL_H
#define PK_REGIONAL_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { PK_REGION_NONE = 0, PK_REGION_ALOLA, PK_REGION_GALAR, PK_REGION_HISUI, PK_REGION_PALDEA };
enum { PKT_NOR, PKT_COM, PKT_VOL, PKT_POI, PKT_SOL, PKT_ROC, PKT_INS, PKT_SPE, PKT_ACI, PKT_FEU, PKT_EAU, PKT_PLA, PKT_ELE,
       PKT_PSY, PKT_GLA, PKT_DRA, PKT_TEN, PKT_FEE };

typedef struct {
	uint16_t national;
	uint8_t region, type1, type2; /* one type: type2 == type1 */
	const char *variantFr, *variantEn;
	uint8_t form; /* its form number in the official games (Scarlet / Violet, Sword / Shield...) */ /* a second form of the same region (Paldean Tauros' breeds, Galarian Zen Mode) */
} PKRegionalForm;

static const PKRegionalForm pk_regional_forms[] = {
	/* Alola */
	{19, PK_REGION_ALOLA, PKT_TEN, PKT_NOR, 0, 0, 1}, {20, PK_REGION_ALOLA, PKT_TEN, PKT_NOR, 0, 0, 1},
	{26, PK_REGION_ALOLA, PKT_ELE, PKT_PSY, 0, 0, 1}, {27, PK_REGION_ALOLA, PKT_GLA, PKT_ACI, 0, 0, 1},
	{28, PK_REGION_ALOLA, PKT_GLA, PKT_ACI, 0, 0, 1}, {37, PK_REGION_ALOLA, PKT_GLA, PKT_GLA, 0, 0, 1},
	{38, PK_REGION_ALOLA, PKT_GLA, PKT_FEE, 0, 0, 1}, {50, PK_REGION_ALOLA, PKT_SOL, PKT_ACI, 0, 0, 1},
	{51, PK_REGION_ALOLA, PKT_SOL, PKT_ACI, 0, 0, 1}, {52, PK_REGION_ALOLA, PKT_TEN, PKT_TEN, 0, 0, 1},
	{53, PK_REGION_ALOLA, PKT_TEN, PKT_TEN, 0, 0, 1}, {74, PK_REGION_ALOLA, PKT_ROC, PKT_ELE, 0, 0, 1},
	{75, PK_REGION_ALOLA, PKT_ROC, PKT_ELE, 0, 0, 1}, {76, PK_REGION_ALOLA, PKT_ROC, PKT_ELE, 0, 0, 1},
	{88, PK_REGION_ALOLA, PKT_POI, PKT_TEN, 0, 0, 1}, {89, PK_REGION_ALOLA, PKT_POI, PKT_TEN, 0, 0, 1},
	{103, PK_REGION_ALOLA, PKT_PLA, PKT_DRA, 0, 0, 1}, {105, PK_REGION_ALOLA, PKT_FEU, PKT_SPE, 0, 0, 1},
	/* Galar */
	{52, PK_REGION_GALAR, PKT_ACI, PKT_ACI, 0, 0, 2}, {77, PK_REGION_GALAR, PKT_PSY, PKT_PSY, 0, 0, 1},
	{78, PK_REGION_GALAR, PKT_PSY, PKT_FEE, 0, 0, 1}, {79, PK_REGION_GALAR, PKT_PSY, PKT_PSY, 0, 0, 1},
	{80, PK_REGION_GALAR, PKT_POI, PKT_PSY, 0, 0, 2}, {83, PK_REGION_GALAR, PKT_COM, PKT_COM, 0, 0, 1},
	{110, PK_REGION_GALAR, PKT_POI, PKT_FEE, 0, 0, 1}, {122, PK_REGION_GALAR, PKT_GLA, PKT_PSY, 0, 0, 1},
	{144, PK_REGION_GALAR, PKT_PSY, PKT_VOL, 0, 0, 1}, {145, PK_REGION_GALAR, PKT_COM, PKT_VOL, 0, 0, 1},
	{146, PK_REGION_GALAR, PKT_TEN, PKT_VOL, 0, 0, 1}, {199, PK_REGION_GALAR, PKT_POI, PKT_PSY, 0, 0, 1},
	{222, PK_REGION_GALAR, PKT_SPE, PKT_SPE, 0, 0, 1}, {263, PK_REGION_GALAR, PKT_TEN, PKT_NOR, 0, 0, 1},
	{264, PK_REGION_GALAR, PKT_TEN, PKT_NOR, 0, 0, 1}, {554, PK_REGION_GALAR, PKT_GLA, PKT_GLA, 0, 0, 1},
	{555, PK_REGION_GALAR, PKT_GLA, PKT_GLA, 0, 0, 2}, {555, PK_REGION_GALAR, PKT_GLA, PKT_FEU, "Mode Transe", "Zen Mode", 3},
	{562, PK_REGION_GALAR, PKT_SOL, PKT_SPE, 0, 0, 1}, {618, PK_REGION_GALAR, PKT_SOL, PKT_ACI, 0, 0, 1},
	/* Hisui */
	{58, PK_REGION_HISUI, PKT_FEU, PKT_ROC, 0, 0, 1}, {59, PK_REGION_HISUI, PKT_FEU, PKT_ROC, 0, 0, 1},
	{100, PK_REGION_HISUI, PKT_ELE, PKT_PLA, 0, 0, 1}, {101, PK_REGION_HISUI, PKT_ELE, PKT_PLA, 0, 0, 1},
	{157, PK_REGION_HISUI, PKT_FEU, PKT_SPE, 0, 0, 1}, {211, PK_REGION_HISUI, PKT_TEN, PKT_POI, 0, 0, 1},
	{215, PK_REGION_HISUI, PKT_COM, PKT_POI, 0, 0, 1}, {503, PK_REGION_HISUI, PKT_EAU, PKT_TEN, 0, 0, 1},
	{549, PK_REGION_HISUI, PKT_PLA, PKT_COM, 0, 0, 1}, {570, PK_REGION_HISUI, PKT_NOR, PKT_SPE, 0, 0, 1},
	{571, PK_REGION_HISUI, PKT_NOR, PKT_SPE, 0, 0, 1}, {628, PK_REGION_HISUI, PKT_PSY, PKT_VOL, 0, 0, 1},
	{705, PK_REGION_HISUI, PKT_ACI, PKT_DRA, 0, 0, 1}, {706, PK_REGION_HISUI, PKT_ACI, PKT_DRA, 0, 0, 1},
	{713, PK_REGION_HISUI, PKT_GLA, PKT_ROC, 0, 0, 1}, {724, PK_REGION_HISUI, PKT_PLA, PKT_COM, 0, 0, 1},
	/* Paldea */
	{128, PK_REGION_PALDEA, PKT_COM, PKT_COM, "Race Combative", "Combat Breed", 1},
	{128, PK_REGION_PALDEA, PKT_COM, PKT_FEU, "Race Flamboyante", "Blaze Breed", 2},
	{128, PK_REGION_PALDEA, PKT_COM, PKT_EAU, "Race Aquatique", "Aqua Breed", 3},
	{194, PK_REGION_PALDEA, PKT_POI, PKT_SOL, 0, 0, 1},
};

/* The regional form of No.[national] with these types: its index in pk_regional_forms + 1, 0 none (the regular one, a
 * Mega, or any other form). Types in either order; a single type as both. */
static inline int pk_regional_find(unsigned national, int type1, int type2) {
	if (type1 < 0) return 0;
	if (type2 < 0) type2 = type1;
	for (size_t i = 0; i < sizeof pk_regional_forms / sizeof pk_regional_forms[0]; i++) {
		const PKRegionalForm* f = &pk_regional_forms[i];
		if (f->national != national) continue;
		if ((f->type1 == type1 && f->type2 == type2) || (f->type1 == type2 && f->type2 == type1)) return (int) i + 1;
	}
	return 0;
}

/* A regional form's official form number (what the bank keeps, pk_nds_save_take). */
static inline int pk_regional_form(int regional) {
	if (regional < 1 || regional > (int) (sizeof pk_regional_forms / sizeof pk_regional_forms[0])) return 0;
	return pk_regional_forms[regional - 1].form;
}

/* The regional form No.[national]'s official form [form] is, 0 none. */
static inline int pk_regional_of_form(unsigned national, int form) {
	if (form < 1) return 0;
	for (size_t i = 0; i < sizeof pk_regional_forms / sizeof pk_regional_forms[0]; i++)
		if (pk_regional_forms[i].national == national && pk_regional_form((int) i + 1) == form) return (int) i + 1;
	return 0;
}

/* A DS game's type id in the order above: Fire is 10 there, "???" 9 (Fairy in a hack that puts it there). -1 = none. */
static inline int pk_regional_type_ds(int id, bool fairy9) {
	if (id >= 0 && id <= 8) return id;
	if (id == 9) return fairy9 ? PKT_FEE : -1;
	if (id >= 10 && id <= 17) return id - 1;
	return -1;
}

/* A type by its English name (what a GBA hack's tables call it), -1 unknown. */
static inline int pk_regional_type_named(const char* en) {
	static const char* const names[18] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
	                                      "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};
	if (!en) return -1;
	for (int i = 0; i < 18; i++) {
		const char *a = en, *b = names[i];
		while (*a && *b && (*a | 0x20) == (*b | 0x20)) a++, b++;
		if (!*a && !*b) return i;
	}
	return -1;
}

/* "Rattata d'Alola", "Tauros de Paldea (Race Aquatique)"; English: "Alolan Rattata", "Paldean Tauros (Aqua Breed)".
 * [regional] as pk_regional_find gives it (0: the name as it is). */
static inline void pk_regional_name(char* out, size_t cap, const char* base, int regional, bool french) {
	if (!cap) return;
	if (regional < 1 || regional > (int) (sizeof pk_regional_forms / sizeof pk_regional_forms[0])) {
		size_t n = strlen(base);
		if (n >= cap) n = cap - 1;
		memcpy(out, base, n);
		out[n] = 0;
		return;
	}
	static const char* const fr[] = {"", " d'Alola", " de Galar", " de Hisui", " de Paldea"};
	static const char* const en[] = {"", "Alolan ", "Galarian ", "Hisuian ", "Paldean "};
	const PKRegionalForm* f = &pk_regional_forms[regional - 1];
	const char* variant = french ? f->variantFr : f->variantEn;
	size_t at = 0;
	const char* parts[5] = {french ? base : en[f->region], french ? fr[f->region] : base, variant ? " (" : "",
	                        variant ? variant : "", variant ? ")" : ""};
	for (int p = 0; p < 5; p++)
		for (const char* c = parts[p]; *c && at + 1 < cap; c++) out[at++] = *c;
	out[at] = 0;
}

#endif
