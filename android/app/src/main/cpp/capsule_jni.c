/* Capsule for Android: the JNI side of app.capsule.android.Native - lr_bridge.h as the Kotlin app calls it. A core is
 * one LRCore (a pointer passed as a long). Threading as lr_bridge.h says: everything on the emulation thread but
 * audioRead (the audio thread) and setKeys / setPointer (any thread).
 * Licensed under the GNU GPL v3 (see LICENSE). */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

#include "lr_bridge.h"

#define FN(name) Java_app_capsule_android_Native_##name
#define CORE(h) ((LRCore*)(intptr_t)(h))

static const char* chars(JNIEnv* env, jstring s) { return s ? (*env)->GetStringUTFChars(env, s, NULL) : NULL; }
static void release(JNIEnv* env, jstring s, const char* c) {
	if (s && c)
		(*env)->ReleaseStringUTFChars(env, s, c);
}

JNIEXPORT jlong JNICALL FN(create)(JNIEnv* env, jclass cls, jstring core, jstring rom, jstring save, jstring data,
                                   jstring panel) {
	(void)cls;
	const char *c = chars(env, core), *r = chars(env, rom), *s = chars(env, save), *d = chars(env, data),
	           *p = chars(env, panel);
	LRCore* made = lr_create(c, r, s, d, p ? p : "auto");
	release(env, core, c);
	release(env, rom, r);
	release(env, save, s);
	release(env, data, d);
	release(env, panel, p);
	return (jlong)(intptr_t)made;
}

JNIEXPORT jstring JNICALL FN(lastError)(JNIEnv* env, jclass cls) {
	(void)cls;
	return (*env)->NewStringUTF(env, lr_last_error());
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	lr_destroy(CORE(h));
}

JNIEXPORT void JNICALL FN(setPanel)(JNIEnv* env, jclass cls, jlong h, jstring panel) {
	(void)cls;
	const char* p = chars(env, panel);
	if (p)
		lr_set_panel(CORE(h), p);
	release(env, panel, p);
}

JNIEXPORT void JNICALL FN(setLanguage)(JNIEnv* env, jclass cls, jlong h, jstring code) {
	(void)cls;
	const char* c = chars(env, code);
	if (c)
		lr_set_language(CORE(h), c);
	release(env, code, c);
}

JNIEXPORT void JNICALL FN(runFrame)(JNIEnv* env, jclass cls, jlong h, jboolean discardAudio) {
	(void)env, (void)cls;
	lr_run_frame(CORE(h), discardAudio);
}

JNIEXPORT void JNICALL FN(runFrameHidden)(JNIEnv* env, jclass cls, jlong h, jboolean discardAudio, jboolean hideVideo) {
	(void)env, (void)cls;
	lr_run_frame_hidden(CORE(h), discardAudio, hideVideo);
}

JNIEXPORT void JNICALL FN(setKeys)(JNIEnv* env, jclass cls, jlong h, jint keys) {
	(void)env, (void)cls;
	lr_set_keys(CORE(h), (uint32_t)keys);
}

JNIEXPORT void JNICALL FN(setSingleScreen)(JNIEnv* env, jclass cls, jlong h, jboolean one) {
	(void)env, (void)cls;
	lr_set_single_screen(h ? CORE(h) : NULL, one);
}

JNIEXPORT void JNICALL FN(setAnalog)(JNIEnv* env, jclass cls, jlong h, jint stick, jint x, jint y) {
	(void)env, (void)cls;
	lr_set_analog(CORE(h), stick, x, y);
}

JNIEXPORT void JNICALL FN(setPointer)(JNIEnv* env, jclass cls, jlong h, jboolean down, jint x, jint y) {
	(void)env, (void)cls;
	lr_set_pointer(CORE(h), down, x, y);
}

JNIEXPORT jint JNICALL FN(videoWidth)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return (jint)lr_video_width(CORE(h));
}

JNIEXPORT jint JNICALL FN(videoHeight)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return (jint)lr_video_height(CORE(h));
}

/* The last frame into [out] as Android's ARGB_8888 ints (the bridge's bytes are R, G, B, unused). Returns the pixel
 * count written (0: none yet, or [out] too small). */
JNIEXPORT jint JNICALL FN(copyVideo)(JNIEnv* env, jclass cls, jlong h, jintArray out) {
	(void)cls;
	const LRCore* core = CORE(h);
	const uint8_t* px = lr_video_buffer(core);
	unsigned w = lr_video_width(core), hgt = lr_video_height(core);
	jsize cap = (*env)->GetArrayLength(env, out);
	if (!px || !w || !hgt || (jsize)(w * hgt) > cap)
		return 0;
	jint* dst = (*env)->GetPrimitiveArrayCritical(env, out, NULL);
	if (!dst)
		return 0;
	size_t n = (size_t)w * hgt;
	for (size_t i = 0; i < n; i++) {
		const uint8_t* p = px + i * 4;
		dst[i] = (jint)(0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]);
	}
	(*env)->ReleasePrimitiveArrayCritical(env, out, dst, 0);
	return (jint)n;
}

JNIEXPORT jint JNICALL FN(audioRate)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return (jint)lr_audio_rate(CORE(h));
}

JNIEXPORT jdouble JNICALL FN(frameRate)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return lr_frame_rate(CORE(h));
}

/* Stereo frames into [out] (2 shorts each); returns the frames read. */
JNIEXPORT jint JNICALL FN(audioRead)(JNIEnv* env, jclass cls, jlong h, jshortArray out) {
	(void)cls;
	jsize cap = (*env)->GetArrayLength(env, out) / 2;
	jshort* dst = (*env)->GetPrimitiveArrayCritical(env, out, NULL);
	if (!dst)
		return 0;
	size_t n = lr_audio_read(CORE(h), (int16_t*)dst, (size_t)cap);
	(*env)->ReleasePrimitiveArrayCritical(env, out, dst, 0);
	return (jint)n;
}

JNIEXPORT jint JNICALL FN(audioQueued)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return (jint)lr_audio_queued(CORE(h));
}

JNIEXPORT jboolean JNICALL FN(flushSave)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return lr_flush_save(CORE(h));
}

JNIEXPORT jboolean JNICALL FN(saveState)(JNIEnv* env, jclass cls, jlong h, jstring path) {
	(void)cls;
	const char* p = chars(env, path);
	jboolean ok = p && lr_save_state(CORE(h), p);
	release(env, path, p);
	return ok;
}

JNIEXPORT jboolean JNICALL FN(loadState)(JNIEnv* env, jclass cls, jlong h, jstring path) {
	(void)cls;
	const char* p = chars(env, path);
	jboolean ok = p && lr_load_state(CORE(h), p);
	release(env, path, p);
	return ok;
}

JNIEXPORT jboolean JNICALL FN(ffSound)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	return lr_ff_sound(CORE(h), on);
}

JNIEXPORT void JNICALL FN(ffSprites)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	lr_ff_sprites(CORE(h), on);
}

JNIEXPORT void JNICALL FN(ffAudio)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	lr_ff_audio(CORE(h));
}

JNIEXPORT void JNICALL FN(reset)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	lr_reset(CORE(h));
}

/* The DS carts the cores read art from (a path, or null / empty for none). */
#define PATH_SETTER(name, call)                                                              \
	JNIEXPORT void JNICALL FN(name)(JNIEnv * env, jclass cls, jlong h, jstring path) {       \
		(void)cls;                                                                           \
		const char* p = chars(env, path);                                                    \
		call(CORE(h), p && *p ? p : NULL);                                                   \
		release(env, path, p);                                                               \
	}
PATH_SETTER(battleSprites, lr_battle_sprites)
PATH_SETTER(weatherCart, lr_weather_cart)
PATH_SETTER(follower, lr_follower)

JNIEXPORT void JNICALL FN(ambience)(JNIEnv* env, jclass cls, jlong h, jboolean dsWeather, jint seasons) {
	(void)env, (void)cls;
	lr_ambience(CORE(h), dsWeather, (int)seasons);
}

JNIEXPORT void JNICALL FN(dynamicWeather)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	lr_dynamic_weather(CORE(h), on);
}

JNIEXPORT void JNICALL FN(nature)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	lr_nature(CORE(h), on);
}

/* DIFFICULTÉ: the trainers' teams stronger (lr_difficulty). */
JNIEXPORT void JNICALL FN(difficulty)(JNIEnv* env, jclass cls, jlong h, jint level) {
	(void)env, (void)cls;
	lr_difficulty(CORE(h), level);
}

/* Capsule's companion: the game's data as JSON (lr_assist), or null. Emulation thread. */
JNIEXPORT jstring JNICALL FN(assist)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	static char buffer[64 * 1024];
	int n = lr_assist(CORE(h), buffer, (int)sizeof buffer);
	if (n < 0 || n >= (int)sizeof buffer)
		return NULL;
	return (*env)->NewStringUTF(env, buffer);
}

/* The assistant's map, a place on it (lr_assist_zone): JSON, or null (nothing there). Emulation thread. */
JNIEXPORT jstring JNICALL FN(assistZone)(JNIEnv* env, jclass cls, jlong h, jint x, jint y) {
	(void)cls;
	static char buffer[64 * 1024];
	int n = lr_assist_zone(CORE(h), x, y, buffer, (int)sizeof buffer);
	if (n <= 0 || n >= (int)sizeof buffer)
		return NULL;
	return (*env)->NewStringUTF(env, buffer);
}

/* ÉVÉNEMENTS (lr_events): the game's old distribution events as JSON, or null; one given (lr_event_give's code).
 * Emulation thread. */
JNIEXPORT jstring JNICALL FN(events)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	static char buffer[8192];
	int n = lr_events(CORE(h), buffer, (int)sizeof buffer);
	if (n < 0 || n >= (int)sizeof buffer)
		return NULL;
	return (*env)->NewStringUTF(env, buffer);
}

JNIEXPORT jint JNICALL FN(eventGive)(JNIEnv* env, jclass cls, jlong h, jint id) {
	(void)env, (void)cls;
	return lr_event_give(CORE(h), id);
}

/* PokeDaisy's companion off (lr_companion_off). */
JNIEXPORT void JNICALL FN(companionOff)(JNIEnv* env, jclass cls, jlong h, jboolean off) {
	(void)env, (void)cls;
	lr_companion_off(CORE(h), off);
}

/* The core's HUD hidden (lr_hud_hidden): the app draws its own. */
JNIEXPORT void JNICALL FN(zoom)(JNIEnv* env, jclass cls, jlong h, jint step) {
	(void)env, (void)cls;
	lr_zoom(CORE(h), step);
}

JNIEXPORT void JNICALL FN(hudHidden)(JNIEnv* env, jclass cls, jlong h, jboolean hidden) {
	(void)env, (void)cls;
	lr_hud_hidden(CORE(h), hidden);
}

/* The app's HUD buttons (lr_action): 1 = the game's PC. Emulation thread. */
JNIEXPORT jint JNICALL FN(action)(JNIEnv* env, jclass cls, jlong h, jint action) {
	(void)env, (void)cls;
	return lr_action(CORE(h), action);
}

/* What the core asked the assistant to open: tab * 16 + slot, or -1. Emulation thread. */
JNIEXPORT jint JNICALL FN(assistRequest)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	int tab = 0, slot = 0;
	return lr_assist_request(CORE(h), &tab, &slot) ? tab * 16 + (slot & 15) : -1;
}

/* The assistant's map (lr_assist_map): [width, height, ARGB pixels...], or null. Emulation thread. */
JNIEXPORT jintArray JNICALL FN(assistMap)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	static uint32_t px[512 * 512];
	int w = 0, hh = 0;
	if (lr_assist_map(CORE(h), px, 512 * 512, &w, &hh) != 1 || w <= 0 || hh <= 0)
		return NULL;
	jintArray out = (*env)->NewIntArray(env, 2 + w * hh);
	if (!out)
		return NULL;
	jint size[2] = {w, hh};
	(*env)->SetIntArrayRegion(env, out, 0, 2, size);
	(*env)->SetIntArrayRegion(env, out, 2, w * hh, (const jint*)px);
	return out;
}
