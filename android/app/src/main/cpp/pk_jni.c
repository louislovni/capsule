/* Capsule for Android: the JNI side of app.capsule.android.Pk - pkcore.h (the bank's save and creature helpers) as the
 * Kotlin app calls it. One save is one handle (a pointer passed as a long) over the three kinds pkcore reads: a GBA
 * save (generation 3), a Game Boy one (1 or 2) and a DS one (4 or 5); the calls are the same for the three, as the
 * iPhone app's PCStorage protocol (App/Bank/PCStorage.swift). A creature goes in and out as its raw bytes, the bank's:
 * 80 (GBA), PK_GB1_BLOB / PK_GB2_BLOB (Game Boy), 136 (DS).
 * Licensed under the GNU GPL v3 (see LICENSE). */
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pkcore.h"

#define FN(name) Java_app_capsule_android_Pk_##name

enum { KIND_GBA = 3, KIND_GB = 1, KIND_NDS = 4 };

typedef struct {
	int kind;
	PKSave* gba;
	PKGBSave* gb;
	PKNDSSave* nds;
} Save;

#define SAVE(h) ((Save*)(intptr_t)(h))

static int lastErr;

static jbyteArray bytes(JNIEnv* env, const uint8_t* data, size_t size) {
	jbyteArray out = (*env)->NewByteArray(env, (jsize)size);
	if (out)
		(*env)->SetByteArrayRegion(env, out, 0, (jsize)size, (const jbyte*)data);
	return out;
}

/* kind: 3 GBA, 1 Game Boy (either generation), 4 DS (either generation). 0 and lastError() when it can't be read. */
JNIEXPORT jlong JNICALL FN(open)(JNIEnv* env, jclass cls, jint kind, jbyteArray data) {
	(void)cls;
	jsize size = (*env)->GetArrayLength(env, data);
	jbyte* raw = (*env)->GetByteArrayElements(env, data, NULL);
	if (!raw)
		return 0;
	Save* s = calloc(1, sizeof *s);
	int err = PK_ERR_MEMORY;
	if (s) {
		s->kind = kind;
		if (kind == KIND_GBA)
			s->gba = pk_save_open((const uint8_t*)raw, (size_t)size, &err);
		else if (kind == KIND_GB)
			s->gb = pk_gb_save_open((const uint8_t*)raw, (size_t)size, &err);
		else
			s->nds = pk_nds_save_open((const uint8_t*)raw, (size_t)size, &err);
		if (!s->gba && !s->gb && !s->nds) {
			free(s);
			s = NULL;
		}
	}
	(*env)->ReleaseByteArrayElements(env, data, raw, JNI_ABORT);
	lastErr = s ? 0 : err;
	return (jlong)(intptr_t)s;
}

JNIEXPORT jint JNICALL FN(lastError)(JNIEnv* env, jclass cls) {
	(void)env, (void)cls;
	return lastErr;
}

JNIEXPORT void JNICALL FN(close)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (!s)
		return;
	if (s->gba)
		pk_save_free(s->gba);
	if (s->gb)
		pk_gb_save_free(s->gb);
	if (s->nds)
		pk_nds_save_free(s->nds);
	free(s);
}

/* 1..5 */
JNIEXPORT jint JNICALL FN(generation)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gba)
		return 3;
	if (s->gb)
		return pk_gb_save_generation(s->gb);
	return pk_nds_save_generation(s->nds);
}

/* The game: GBA PK_GAME_*, Game Boy PK_GB_*, DS PK_NDS_* (each in its own numbering). */
JNIEXPORT jint JNICALL FN(game)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gba)
		return pk_save_game(s->gba);
	if (s->gb)
		return pk_gb_save_game(s->gb);
	return pk_nds_save_game(s->nds);
}

JNIEXPORT jboolean JNICALL FN(hgEngine)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	return s->nds ? pk_nds_save_hg_engine(s->nds) : false;
}

JNIEXPORT jstring JNICALL FN(trainerName)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	Save* s = SAVE(h);
	char name[64] = {0};
	if (s->gba)
		pk_save_trainer_name(s->gba, name, sizeof name);
	else if (s->gb)
		pk_gb_save_trainer_name(s->gb, name, sizeof name);
	else
		pk_nds_save_trainer_name(s->nds, name, sizeof name);
	return (*env)->NewStringUTF(env, name);
}

/* Hours << 16 | minutes (GBA), else -1. */
JNIEXPORT jint JNICALL FN(playTime)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	return s->gba ? (jint)pk_save_play_time(s->gba) : -1;
}

JNIEXPORT jint JNICALL FN(boxCount)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gba)
		return (jint)pk_save_box_count(s->gba); /* 14, or 19 of CFRU's (Unbound) */
	if (s->gb)
		return (jint)pk_gb_box_count(s->gb);
	return (jint)pk_nds_box_count(s->nds);
}

/* The box the game has selected (Game Boy and DS), else -1. */
JNIEXPORT jint JNICALL FN(currentBox)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gb)
		return pk_gb_current_box(s->gb);
	if (s->nds)
		return pk_nds_current_box(s->nds);
	return -1;
}

JNIEXPORT jstring JNICALL FN(boxName)(JNIEnv* env, jclass cls, jlong h, jint box) {
	(void)cls;
	Save* s = SAVE(h);
	char name[64] = {0};
	if (s->gba)
		pk_save_box_name(s->gba, box, name, sizeof name);
	else if (s->gb)
		pk_gb_box_name(s->gb, box, name, sizeof name);
	else
		pk_nds_box_name(s->nds, box, name, sizeof name);
	return (*env)->NewStringUTF(env, name);
}

/* How many slots a box has to look at: a Game Boy box is a list (its count), the others a grid. */
JNIEXPORT jint JNICALL FN(boxSlots)(JNIEnv* env, jclass cls, jlong h, jint box) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gb)
		return (jint)pk_gb_box_size(s->gb, box);
	return PK_BOX_SLOTS;
}

/* A boxed creature's raw bytes, or null for an empty slot. */
JNIEXPORT jbyteArray JNICALL FN(boxMon)(JNIEnv* env, jclass cls, jlong h, jint box, jint slot) {
	(void)cls;
	Save* s = SAVE(h);
	if (s->gba) {
		const uint8_t* raw = pk_save_box_mon(s->gba, box, slot);
		if (!raw || pk_mon_is_empty(raw))
			return NULL;
		return bytes(env, raw, PK_BOX_MON_SIZE);
	}
	if (s->gb) {
		uint8_t blob[64];
		size_t n = pk_gb_blob_size(s->gb);
		if (n > sizeof blob || !pk_gb_box_mon(s->gb, box, slot, blob))
			return NULL;
		return bytes(env, blob, n);
	}
	uint8_t raw[PK_NDS_MON_SIZE];
	if (!pk_nds_box_mon(s->nds, box, slot, raw))
		return NULL;
	return bytes(env, raw, PK_NDS_MON_SIZE);
}

/* Into the first free slot (a Game Boy save: the first box with room). 0, else a PK_ERR_*. */
/* CFRU (Unbound): true, and its moves' PP read from the ROM at path. */
JNIEXPORT jboolean JNICALL FN(cfruRom)(JNIEnv* env, jclass cls, jlong h, jstring path) {
	(void)cls;
	Save* s = SAVE(h);
	if (!s->gba || !pk_save_is_cfru(s->gba))
		return JNI_FALSE;
	const char* p = (*env)->GetStringUTFChars(env, path, NULL);
	FILE* f = p ? fopen(p, "rb") : NULL;
	if (p)
		(*env)->ReleaseStringUTFChars(env, path, p);
	if (f) {
		fseek(f, 0, SEEK_END);
		long n = ftell(f);
		fseek(f, 0, SEEK_SET);
		uint8_t* rom = n > 0 ? malloc((size_t)n) : NULL;
		if (rom && fread(rom, 1, (size_t)n, f) == (size_t)n)
			pk_save_cfru_rom(s->gba, rom, (size_t)n);
		free(rom);
		fclose(f);
	}
	return JNI_TRUE;
}

JNIEXPORT jint JNICALL FN(deposit)(JNIEnv* env, jclass cls, jlong h, jbyteArray data) {
	(void)cls;
	Save* s = SAVE(h);
	jsize size = (*env)->GetArrayLength(env, data);
	uint8_t raw[PK_NDS_MON_SIZE];
	if (size <= 0 || (size_t)size > sizeof raw)
		return PK_ERR_INVALID_MON;
	(*env)->GetByteArrayRegion(env, data, 0, size, (jbyte*)raw);
	int box = 0, slot = 0;
	if (s->gba) {
		if (size != PK_BOX_MON_SIZE)
			return PK_ERR_INVALID_MON;
		if (!pk_save_first_empty(s->gba, &box, &slot))
			return PK_ERR_OCCUPIED;
		return pk_save_put_box_mon(s->gba, box, slot, raw);
	}
	if (s->gb) {
		if (!pk_gb_first_free(s->gb, &box))
			return PK_ERR_OCCUPIED;
		return pk_gb_box_append(s->gb, box, raw, (size_t)size);
	}
	if (size != PK_NDS_MON_SIZE)
		return PK_ERR_INVALID_MON;
	if (!pk_nds_first_empty(s->nds, &box, &slot))
		return PK_ERR_OCCUPIED;
	/* the bank's form into this game's own (a ROM hack's ids and form numbers) */
	uint8_t local[PK_NDS_MON_SIZE];
	const int given = pk_nds_save_give(s->nds, raw, local);
	if (given != PK_OK)
		return given; /* PK_ERR_ITEM: it holds an item this game hasn't, and stays in the bank */
	return pk_nds_put_box_mon(s->nds, box, slot, local);
}

/* A DS creature of this save in the bank's form (pkcore's pk_nds_save_take: a ROM hack's ids and form numbers made the
 * official ones), or null when the bank can't tell it (a Chaos Purple form). */
JNIEXPORT jbyteArray JNICALL FN(take)(JNIEnv* env, jclass cls, jlong h, jbyteArray data) {
	(void)cls;
	Save* s = SAVE(h);
	jsize size = (*env)->GetArrayLength(env, data);
	uint8_t raw[PK_NDS_MON_SIZE], bank[PK_NDS_MON_SIZE];
	if (!s->nds || size != PK_NDS_MON_SIZE)
		return NULL;
	(*env)->GetByteArrayRegion(env, data, 0, size, (jbyte*)raw);
	if (pk_nds_save_take(s->nds, raw, bank) != PK_OK)
		return NULL;
	return bytes(env, bank, PK_NDS_MON_SIZE);
}

JNIEXPORT jint JNICALL FN(remove)(JNIEnv* env, jclass cls, jlong h, jint box, jint slot) {
	(void)env, (void)cls;
	Save* s = SAVE(h);
	if (s->gba)
		return pk_save_clear_box_mon(s->gba, box, slot);
	if (s->gb)
		return pk_gb_box_remove(s->gb, box, slot);
	return pk_nds_clear_box_mon(s->nds, box, slot);
}

/* The save as it now stands, or null. */
JNIEXPORT jbyteArray JNICALL FN(write)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	Save* s = SAVE(h);
	size_t size = s->gba ? pk_save_size(s->gba) : s->gb ? pk_gb_save_size(s->gb) : pk_nds_save_size(s->nds);
	if (!size)
		return NULL;
	uint8_t* out = malloc(size);
	if (!out)
		return NULL;
	size_t n = s->gba ? pk_save_write(s->gba, out, size)
	           : s->gb ? pk_gb_save_write(s->gb, out, size)
	                   : pk_nds_save_write(s->nds, out, size);
	jbyteArray result = n == size ? bytes(env, out, size) : NULL;
	free(out);
	return result;
}

/* The game's own dex: PK_DEX_FLAG_BYTES of caught bits then as many of seen (bit n: National n + 1), or null. */
JNIEXPORT jbyteArray JNICALL FN(dexFlags)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	Save* s = SAVE(h);
	uint8_t flags[2 * PK_DEX_FLAG_BYTES] = {0};
	bool ok = s->gba ? pk_save_dex(s->gba, flags, flags + PK_DEX_FLAG_BYTES)
	          : s->gb ? pk_gb_dex(s->gb, flags, flags + PK_DEX_FLAG_BYTES)
	                  : pk_nds_dex(s->nds, flags, flags + PK_DEX_FLAG_BYTES);
	return ok ? bytes(env, flags, sizeof flags) : NULL;
}

/* The team: each member's bytes (GBA: the 100-byte party structure; Game Boy: a bank blob; DS: 136 stored bytes). */
JNIEXPORT jobjectArray JNICALL FN(party)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	Save* s = SAVE(h);
	static uint8_t buffer[6 * 236];
	int count;
	size_t each;
	if (s->gba) {
		count = pk_save_party(s->gba, buffer);
		each = PK_PARTY_MON_SIZE;
	} else if (s->gb) {
		count = pk_gb_party(s->gb, buffer);
		each = pk_gb_blob_size(s->gb);
	} else {
		count = pk_nds_party(s->nds, buffer);
		each = PK_NDS_MON_SIZE;
	}
	if (count < 0)
		count = 0;
	if (count > 6)
		count = 6;
	jclass arrayClass = (*env)->FindClass(env, "[B");
	jobjectArray out = (*env)->NewObjectArray(env, count, arrayClass, NULL);
	for (int i = 0; out && i < count; i++) {
		jbyteArray one = bytes(env, buffer + (size_t)i * each, each);
		(*env)->SetObjectArrayElement(env, out, i, one);
		(*env)->DeleteLocalRef(env, one);
	}
	return out;
}

/* ---- One creature, from its bytes */

/* A DS creature's fields for decode / decodeIn (its regional form last). */
static void nds_fields(const PKNDSMon* m, char* out, size_t cap) {
	snprintf(out, cap, "1\x1f%u\x1f%u\x1f%d\x1f%d\x1f%u\x1f%u,%u,%u,%u\x1f%u\x1f%u\x1f%s\x1f%s\x1f%u", m->storedSpecies,
	         m->species, m->isShiny, m->isEgg, m->species ? pk_nds_level(m->species, m->experience) : 0u, m->moves[0],
	         m->moves[1], m->moves[2], m->moves[3], m->heldItem, m->ability, m->nickname, m->otName, m->regional);
}

/* What the bank shows of a creature, as "valid|species|dex|shiny|egg|level|moves...|heldItem|ability|nickname|otName"
 * fields separated by 0x1F; empty when it can't be read. GBA: species is the game's index and dex 0 (the ROM knows
 * it, romNationalDex); Game Boy and DS: both the National number. */
JNIEXPORT jstring JNICALL FN(decode)(JNIEnv* env, jclass cls, jint generation, jbyteArray data) {
	(void)cls;
	jsize size = (*env)->GetArrayLength(env, data);
	uint8_t raw[PK_NDS_MON_SIZE];
	if (size <= 0 || (size_t)size > sizeof raw)
		return (*env)->NewStringUTF(env, "");
	(*env)->GetByteArrayRegion(env, data, 0, size, (jbyte*)raw);
	char out[512];
	out[0] = 0;
	if (generation == 3) {
		PKMon m;
		if (pk_mon_decode(raw, (size_t)size, &m) && m.valid)
			snprintf(out, sizeof out, "1\x1f%u\x1f%u\x1f%d\x1f%d\x1f%u\x1f%u,%u,%u,%u\x1f%u\x1f%u\x1f%s\x1f%s", m.species, 0u,
			         m.isShiny, m.isEgg, m.hasPartyData ? m.level : 0u, m.moves[0], m.moves[1], m.moves[2], m.moves[3],
			         m.heldItem, 0u, m.nickname, m.otName);
	} else if (generation == 1 || generation == 2) {
		PKGBMon m;
		if (pk_gb_blob_decode(generation, raw, (size_t)size, &m) && m.valid)
			snprintf(out, sizeof out, "1\x1f%u\x1f%u\x1f%d\x1f%d\x1f%u\x1f%u,%u,%u,%u\x1f%u\x1f%u\x1f%s\x1f%s", m.dex, m.dex,
			         m.isShiny, m.isEgg, m.level, m.moves[0], m.moves[1], m.moves[2], m.moves[3], m.heldItem, 0u,
			         m.nickname, m.otName);
	} else {
		PKNDSMon m;
		if (pk_nds_mon_decode(generation, raw, (size_t)size, &m) && m.valid)
			nds_fields(&m, out, sizeof out);
	}
	return (*env)->NewStringUTF(env, out);
}

/* The same as decode, for a DS creature of this save: as its game numbers them (a ROM hack's own ids), with a 12th field,
 * its regional form (pkcore's PKNDSMon.regional, 0 none). */
JNIEXPORT jstring JNICALL FN(decodeIn)(JNIEnv* env, jclass cls, jlong h, jbyteArray data) {
	(void)cls;
	Save* s = SAVE(h);
	jsize size = (*env)->GetArrayLength(env, data);
	uint8_t raw[PK_NDS_MON_SIZE];
	char out[512];
	out[0] = 0;
	PKNDSMon m;
	if (s->nds && size > 0 && (size_t)size <= sizeof raw) {
		(*env)->GetByteArrayRegion(env, data, 0, size, (jbyte*)raw);
		if (pk_nds_save_mon_decode(s->nds, raw, (size_t)size, &m) && m.valid)
			nds_fields(&m, out, sizeof out);
	}
	return (*env)->NewStringUTF(env, out);
}

/* Whether a Gen 3 item number is one of the official games' items (pkcore's pk_item_in_gen3_games). */
JNIEXPORT jboolean JNICALL FN(gen3Item)(JNIEnv* env, jclass cls, jint item) {
	(void)env, (void)cls;
	return item >= 0 && pk_item_in_gen3_games((unsigned)item) ? JNI_TRUE : JNI_FALSE;
}

/* "Rattata d'Alola": a species' name with its regional form (decodeIn's 12th field). */
JNIEXPORT jstring JNICALL FN(regionalName)(JNIEnv* env, jclass cls, jstring base, jint regional) {
	(void)cls;
	const char* b = (*env)->GetStringUTFChars(env, base, NULL);
	char out[160];
	pk_regional_full_name(out, sizeof out, b ? b : "", regional, true);
	if (b)
		(*env)->ReleaseStringUTFChars(env, base, b);
	return (*env)->NewStringUTF(env, out);
}

/* A species' name by National number: Game Boy (1..251) and DS (1..649) tables; empty when unknown. */
JNIEXPORT jstring JNICALL FN(speciesName)(JNIEnv* env, jclass cls, jint generation, jint dex) {
	(void)cls;
	const char* name = NULL;
	if (dex > 0)
		name = generation <= 2 && dex <= 251 ? pk_gb_species_name((unsigned)dex) : pk_nds_species_name((unsigned)dex);
	return (*env)->NewStringUTF(env, name ? name : "");
}

/* ---- A GBA ROM's tables (the names and numbers of its own species) */

typedef struct {
	uint8_t* data;
	size_t size;
	long names, dex, base;
} Rom;

JNIEXPORT jlong JNICALL FN(romOpen)(JNIEnv* env, jclass cls, jstring path) {
	(void)cls;
	const char* p = (*env)->GetStringUTFChars(env, path, NULL);
	FILE* f = p ? fopen(p, "rb") : NULL;
	if (p)
		(*env)->ReleaseStringUTFChars(env, path, p);
	if (!f)
		return 0;
	Rom* r = calloc(1, sizeof *r);
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (r && n > 0 && n <= 64 * 1024 * 1024 && (r->data = malloc((size_t)n)) && fread(r->data, 1, (size_t)n, f) == (size_t)n) {
		r->size = (size_t)n;
		r->names = pk_rom_find_species_names(r->data, r->size);
		r->dex = pk_rom_find_national_dex(r->data, r->size);
		r->base = pk_rom_find_base_stats(r->data, r->size);
	} else if (r) {
		free(r->data);
		free(r);
		r = NULL;
	}
	fclose(f);
	return (jlong)(intptr_t)r;
}

JNIEXPORT void JNICALL FN(romClose)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	Rom* r = (Rom*)(intptr_t)h;
	if (r) {
		free(r->data);
		free(r);
	}
}

JNIEXPORT jstring JNICALL FN(romSpeciesName)(JNIEnv* env, jclass cls, jlong h, jint species) {
	(void)cls;
	Rom* r = (Rom*)(intptr_t)h;
	char name[96] = {0};
	/* with its regional form when a hack's species is one ("Alolan Rattata" in Unbound) */
	if (r && r->names >= 0 && species > 0 && species <= 0xFFFF)
		pk_rom_species_label(r->data, r->size, r->names, r->base, r->dex, (uint16_t)species, name, sizeof name);
	return (*env)->NewStringUTF(env, name);
}

JNIEXPORT jint JNICALL FN(romNationalDex)(JNIEnv* env, jclass cls, jlong h, jint species) {
	(void)env, (void)cls;
	Rom* r = (Rom*)(intptr_t)h;
	if (!r || r->dex < 0 || species <= 0 || species > 0xFFFF)
		return 0;
	return (jint)pk_rom_national_dex(r->data, r->size, r->dex, (uint16_t)species);
}
