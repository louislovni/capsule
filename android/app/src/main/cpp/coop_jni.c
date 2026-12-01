/* Capsule for Android: the JNI side of app.capsule.android.CoopNative - PokeDaisy's co-op link (Core/coop/coop_host.h,
 * the iPhone's and the PC's) and the game core's share of it (lr_coop_*). The host is called from one Kotlin thread
 * (CoopService's); what it asks of the app (write, close, dial, a presence or battle message) comes back as calls on the
 * CoopService object given to create, on that same thread.
 * Licensed under the GNU GPL v3 (see LICENSE). */
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_host.h"
#include "coop_wire.h"
#include "lr_bridge.h"

#define FN(name) Java_app_capsule_android_CoopNative_##name

typedef struct {
	coop_host* host;
	JavaVM* vm;
	jobject sink;
	jmethodID write, close, dial, presence, message;
} Host;

#define HOST(h) ((Host*)(intptr_t)(h))

static JNIEnv* envOf(Host* h) {
	JNIEnv* env = NULL;
	(*h->vm)->GetEnv(h->vm, (void**)&env, JNI_VERSION_1_6);
	return env;
}

static jbyteArray bytes(JNIEnv* env, const uint8_t* data, size_t n) {
	jbyteArray out = (*env)->NewByteArray(env, (jsize)n);
	if (out && n)
		(*env)->SetByteArrayRegion(env, out, 0, (jsize)n, (const jbyte*)data);
	return out;
}

static bool ioWrite(void* ctx, int conn, const uint8_t* data, size_t n) {
	Host* h = ctx;
	JNIEnv* env = envOf(h);
	if (!env)
		return false;
	jbyteArray a = bytes(env, data, n);
	jboolean ok = (*env)->CallBooleanMethod(env, h->sink, h->write, conn, a);
	(*env)->DeleteLocalRef(env, a);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		return false;
	}
	return ok;
}

static void ioClose(void* ctx, int conn) {
	Host* h = ctx;
	JNIEnv* env = envOf(h);
	if (!env)
		return;
	(*env)->CallVoidMethod(env, h->sink, h->close, conn);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionClear(env);
}

static int ioDial(void* ctx, const coop_address* address) {
	Host* h = ctx;
	JNIEnv* env = envOf(h);
	if (!env)
		return -1;
	jbyteArray a = bytes(env, address->addr, 16);
	jint id = (*env)->CallIntMethod(env, h->sink, h->dial, address->family, a, (jint)address->port);
	(*env)->DeleteLocalRef(env, a);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
		return -1;
	}
	return id;
}

static void ioPresence(void* ctx, int slot, const uint8_t* data, size_t n) {
	Host* h = ctx;
	JNIEnv* env = envOf(h);
	if (!env)
		return;
	jbyteArray a = bytes(env, data, n);
	(*env)->CallVoidMethod(env, h->sink, h->presence, (jint)slot, a);
	(*env)->DeleteLocalRef(env, a);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionClear(env);
}

static void ioMessage(void* ctx, int type, const uint8_t* data, size_t n) {
	Host* h = ctx;
	JNIEnv* env = envOf(h);
	if (!env)
		return;
	jbyteArray a = bytes(env, data, data ? n : 0);
	(*env)->CallVoidMethod(env, h->sink, h->message, type, a);
	(*env)->DeleteLocalRef(env, a);
	if ((*env)->ExceptionCheck(env))
		(*env)->ExceptionClear(env);
}

/* sink: an object with write(int, byte[]): boolean, close(int), dial(int family, byte[16], int port): int,
 * presence(int slot, byte[]), message(int, byte[]). */
JNIEXPORT jlong JNICALL FN(create)(JNIEnv* env, jclass cls, jbyteArray secret, jstring pairsPath, jstring version, jobject sink) {
	(void)cls;
	if ((*env)->GetArrayLength(env, secret) != 32)
		return 0;
	Host* h = calloc(1, sizeof *h);
	if (!h)
		return 0;
	(*env)->GetJavaVM(env, &h->vm);
	h->sink = (*env)->NewGlobalRef(env, sink);
	jclass k = (*env)->GetObjectClass(env, sink);
	h->write = (*env)->GetMethodID(env, k, "ioWrite", "(I[B)Z");
	h->close = (*env)->GetMethodID(env, k, "ioClose", "(I)V");
	h->dial = (*env)->GetMethodID(env, k, "ioDial", "(I[BI)I");
	h->presence = (*env)->GetMethodID(env, k, "ioPresence", "(I[B)V");
	h->message = (*env)->GetMethodID(env, k, "ioMessage", "(I[B)V");
	if (!h->write || !h->close || !h->dial || !h->presence || !h->message) {
		(*env)->ExceptionClear(env);
		(*env)->DeleteGlobalRef(env, h->sink);
		free(h);
		return 0;
	}
	uint8_t key[32];
	(*env)->GetByteArrayRegion(env, secret, 0, 32, (jbyte*)key);
	const char* path = (*env)->GetStringUTFChars(env, pairsPath, NULL);
	const char* ver = (*env)->GetStringUTFChars(env, version, NULL);
	coop_io io = {h, ioWrite, ioClose, ioDial, NULL, ioMessage, ioPresence};
	h->host = coop_host_new(key, path, ver, io);
	(*env)->ReleaseStringUTFChars(env, pairsPath, path);
	(*env)->ReleaseStringUTFChars(env, version, ver);
	memset(key, 0, sizeof key);
	if (!h->host) {
		(*env)->DeleteGlobalRef(env, h->sink);
		free(h);
		return 0;
	}
	return (jlong)(intptr_t)h;
}

JNIEXPORT jstring JNICALL FN(peerHex)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[65] = {0};
	coop_host_peer_hex(HOST(h)->host, out);
	return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL FN(lanName)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[18] = {0};
	coop_host_lan_name(HOST(h)->host, out);
	return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL FN(lanUserData)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[256] = {0};
	coop_host_lan_user_data(HOST(h)->host, out, sizeof out);
	return (*env)->NewStringUTF(env, out);
}

/* IPv4 addresses (4 bytes each, concatenated) and the listener's port. */
JNIEXPORT void JNICALL FN(setAddresses)(JNIEnv* env, jclass cls, jlong h, jbyteArray v4, jint port) {
	(void)cls;
	coop_address list[4];
	memset(list, 0, sizeof list);
	int n = (*env)->GetArrayLength(env, v4) / 4;
	if (n > 4)
		n = 4;
	for (int i = 0; i < n; i++) {
		list[i].family = 4;
		(*env)->GetByteArrayRegion(env, v4, i * 4, 4, (jbyte*)list[i].addr);
		list[i].port = (uint16_t)port;
	}
	coop_host_set_addresses(HOST(h)->host, list, n);
}

JNIEXPORT jstring JNICALL FN(ticket)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[256] = {0};
	coop_host_ticket(HOST(h)->host, out, sizeof out);
	return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jboolean JNICALL FN(romAccepted)(JNIEnv* env, jclass cls, jbyteArray sha1) {
	(void)cls;
	if ((*env)->GetArrayLength(env, sha1) != 20)
		return false;
	uint8_t s[20];
	(*env)->GetByteArrayRegion(env, sha1, 0, 20, (jbyte*)s);
	return coop_rom_accepted(s);
}

JNIEXPORT jboolean JNICALL FN(setGame)(JNIEnv* env, jclass cls, jlong h, jbyteArray sha1, jbyteArray save) {
	(void)cls;
	if ((*env)->GetArrayLength(env, sha1) != 20)
		return false;
	uint8_t s[20];
	(*env)->GetByteArrayRegion(env, sha1, 0, 20, (jbyte*)s);
	jsize n = (*env)->GetArrayLength(env, save);
	jbyte* raw = (*env)->GetByteArrayElements(env, save, NULL);
	if (!raw)
		return false;
	bool ok = coop_host_set_game(HOST(h)->host, s, (const uint8_t*)raw, (size_t)n);
	(*env)->ReleaseByteArrayElements(env, save, raw, JNI_ABORT);
	return ok;
}

JNIEXPORT void JNICALL FN(accepted)(JNIEnv* env, jclass cls, jlong h, jint conn, jlong now) {
	(void)env, (void)cls;
	coop_host_accepted(HOST(h)->host, conn, now);
}

JNIEXPORT void JNICALL FN(dialed)(JNIEnv* env, jclass cls, jlong h, jint conn, jboolean ok, jlong now) {
	(void)env, (void)cls;
	coop_host_dialed(HOST(h)->host, conn, ok, now);
}

JNIEXPORT void JNICALL FN(data)(JNIEnv* env, jclass cls, jlong h, jint conn, jbyteArray data, jint n, jlong now) {
	(void)cls;
	jbyte* raw = (*env)->GetByteArrayElements(env, data, NULL);
	if (!raw)
		return;
	coop_host_data(HOST(h)->host, conn, (const uint8_t*)raw, (size_t)n, now);
	(*env)->ReleaseByteArrayElements(env, data, raw, JNI_ABORT);
}

JNIEXPORT void JNICALL FN(gone)(JNIEnv* env, jclass cls, jlong h, jint conn, jlong now) {
	(void)env, (void)cls;
	coop_host_gone(HOST(h)->host, conn, now);
}

/* A device found on the Wi-Fi: its TXT k and u, and the app's handle for it (dialled back as family 0). */
JNIEXPORT void JNICALL FN(lanSeen)(JNIEnv* env, jclass cls, jlong h, jstring key, jstring user, jint handle) {
	(void)cls;
	coop_address a;
	memset(&a, 0, sizeof a);
	a.family = 0;
	a.addr[0] = (uint8_t)(handle & 0xFF);
	a.addr[1] = (uint8_t)((handle >> 8) & 0xFF);
	const char* k = (*env)->GetStringUTFChars(env, key, NULL);
	const char* u = (*env)->GetStringUTFChars(env, user, NULL);
	coop_host_lan_seen(HOST(h)->host, k, u, &a);
	(*env)->ReleaseStringUTFChars(env, key, k);
	(*env)->ReleaseStringUTFChars(env, user, u);
}

JNIEXPORT void JNICALL FN(lanLost)(JNIEnv* env, jclass cls, jlong h, jstring key) {
	(void)cls;
	const char* k = (*env)->GetStringUTFChars(env, key, NULL);
	coop_host_lan_lost(HOST(h)->host, k);
	(*env)->ReleaseStringUTFChars(env, key, k);
}

JNIEXPORT void JNICALL FN(tick)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_host_tick(HOST(h)->host, now);
}

JNIEXPORT void JNICALL FN(pairOpen)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_pair_open(HOST(h)->host, now);
}

JNIEXPORT jboolean JNICALL FN(pairJoinLan)(JNIEnv* env, jclass cls, jlong h, jstring key, jlong now) {
	(void)cls;
	const char* k = (*env)->GetStringUTFChars(env, key, NULL);
	bool ok = coop_pair_join_lan(HOST(h)->host, k, now);
	(*env)->ReleaseStringUTFChars(env, key, k);
	return ok;
}

JNIEXPORT jboolean JNICALL FN(pairJoinTicket)(JNIEnv* env, jclass cls, jlong h, jstring ticket, jlong now) {
	(void)cls;
	const char* t = (*env)->GetStringUTFChars(env, ticket, NULL);
	bool ok = coop_pair_join_ticket(HOST(h)->host, t, now);
	(*env)->ReleaseStringUTFChars(env, ticket, t);
	return ok;
}

JNIEXPORT void JNICALL FN(pairAccept)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_pair_accept(HOST(h)->host, now);
}

JNIEXPORT void JNICALL FN(pairDeny)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_pair_deny(HOST(h)->host, now);
}

JNIEXPORT jstring JNICALL FN(pairPartnerKey)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[65];
	coop_pair_partner_key(HOST(h)->host, out);
	return (*env)->NewStringUTF(env, out);
}

/* The current save's partner key, "" when it has none. */
JNIEXPORT jstring JNICALL FN(pairsCurrentPartner)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[65];
	coop_pairs_current_partner(HOST(h)->host, out);
	return (*env)->NewStringUTF(env, out);
}

JNIEXPORT void JNICALL FN(setRelay)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	coop_host_set_relay(HOST(h)->host, on);
}

/* A room (coop_room_open): open, and joining one with no question (coop_pair_auto). */
JNIEXPORT void JNICALL FN(roomOpen)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_room_open(HOST(h)->host, now);
}

JNIEXPORT jboolean JNICALL FN(roomIsOpen)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_room_is_open(HOST(h)->host);
}

JNIEXPORT void JNICALL FN(pairAuto)(JNIEnv* env, jclass cls, jlong h, jboolean on) {
	(void)env, (void)cls;
	coop_pair_auto(HOST(h)->host, on);
}

JNIEXPORT void JNICALL FN(pairClose)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	coop_pair_close(HOST(h)->host);
}

JNIEXPORT jint JNICALL FN(pairStep)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_pair_step(HOST(h)->host);
}

JNIEXPORT jint JNICALL FN(pairFail)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_pair_fail(HOST(h)->host);
}

/* "name\x1ftrainerId" */
JNIEXPORT jstring JNICALL FN(pairPartner)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char name[64] = {0}, out[96];
	int tid = 0;
	coop_pair_partner(HOST(h)->host, name, sizeof name, &tid);
	snprintf(out, sizeof out, "%s\x1f%d", name, tid);
	return (*env)->NewStringUTF(env, out);
}

/* Each nearby device as "key\x1flabel", one per line. */
JNIEXPORT jstring JNICALL FN(pairNearby)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[2048];
	size_t used = 0;
	out[0] = 0;
	int n = coop_pair_nearby_count(HOST(h)->host);
	for (int i = 0; i < n; i++) {
		char key[65] = {0}, label[64] = {0};
		coop_pair_nearby(HOST(h)->host, i, key, label, sizeof label);
		int w = snprintf(out + used, sizeof out - used, "%s\x1f%s\n", key, label);
		if (w < 0 || (size_t)w >= sizeof out - used)
			break;
		used += (size_t)w;
	}
	return (*env)->NewStringUTF(env, out);
}

/* Each kept pair as "partner\x1f0|1 (the current game's)", one per line. */
JNIEXPORT jstring JNICALL FN(pairs)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char out[4096];
	size_t used = 0;
	out[0] = 0;
	int n = coop_pairs_count(HOST(h)->host);
	for (int i = 0; i < n; i++) {
		char name[64] = {0};
		bool current = false;
		coop_pairs_get(HOST(h)->host, i, name, sizeof name, &current);
		int w = snprintf(out + used, sizeof out - used, "%s\x1f%d\n", name, current ? 1 : 0);
		if (w < 0 || (size_t)w >= sizeof out - used)
			break;
		used += (size_t)w;
	}
	return (*env)->NewStringUTF(env, out);
}

JNIEXPORT void JNICALL FN(pairsRemove)(JNIEnv* env, jclass cls, jlong h, jint i) {
	(void)env, (void)cls;
	coop_pairs_remove(HOST(h)->host, i);
}

JNIEXPORT jboolean JNICALL FN(pairsHasCurrent)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_pairs_has_current(HOST(h)->host);
}

JNIEXPORT void JNICALL FN(linkStart)(JNIEnv* env, jclass cls, jlong h, jlong now) {
	(void)env, (void)cls;
	coop_link_start(HOST(h)->host, now);
}

JNIEXPORT void JNICALL FN(linkStop)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	coop_link_stop(HOST(h)->host);
}

JNIEXPORT jint JNICALL FN(linkState)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_link_state(HOST(h)->host);
}

/* A group: the partners linked to, how many are connected, the focus (the battles' and trades' partner). */
JNIEXPORT jint JNICALL FN(linkConnected)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	int n = 0;
	for (int i = 0; i < coop_link_count(HOST(h)->host); i++)
		n += coop_link_slot_state(HOST(h)->host, i) == COOP_LINK_CONNECTED;
	return n;
}

JNIEXPORT jboolean JNICALL FN(linkFocusConnected)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_link_slot_state(HOST(h)->host, coop_link_focus(HOST(h)->host)) == COOP_LINK_CONNECTED;
}

JNIEXPORT void JNICALL FN(linkSetFocus)(JNIEnv* env, jclass cls, jlong h, jint slot) {
	(void)env, (void)cls;
	coop_link_set_focus(HOST(h)->host, slot);
}

JNIEXPORT jint JNICALL FN(pairsCurrentCount)(JNIEnv* env, jclass cls, jlong h) {
	(void)env, (void)cls;
	return coop_pairs_current_count(HOST(h)->host);
}

JNIEXPORT jboolean JNICALL FN(pairsCurrentHas)(JNIEnv* env, jclass cls, jlong h, jstring key) {
	(void)cls;
	const char* k = (*env)->GetStringUTFChars(env, key, NULL);
	bool ok = k && coop_pairs_current_has(HOST(h)->host, k);
	if (k)
		(*env)->ReleaseStringUTFChars(env, key, k);
	return ok;
}

JNIEXPORT jstring JNICALL FN(linkPartner)(JNIEnv* env, jclass cls, jlong h) {
	(void)cls;
	char name[200] = {0};
	coop_link_partner(HOST(h)->host, name, sizeof name);
	return (*env)->NewStringUTF(env, name);
}

JNIEXPORT jboolean JNICALL FN(linkSendPresence)(JNIEnv* env, jclass cls, jlong h, jbyteArray data) {
	(void)cls;
	jsize n = (*env)->GetArrayLength(env, data);
	uint8_t buf[256];
	if (n > (jsize)sizeof buf)
		return false;
	(*env)->GetByteArrayRegion(env, data, 0, n, (jbyte*)buf);
	return coop_link_send_presence(HOST(h)->host, buf, (size_t)n);
}

JNIEXPORT jboolean JNICALL FN(linkSend)(JNIEnv* env, jclass cls, jlong h, jint type, jbyteArray data) {
	(void)cls;
	jsize n = (*env)->GetArrayLength(env, data);
	jbyte* raw = (*env)->GetByteArrayElements(env, data, NULL);
	if (!raw && n)
		return false;
	bool ok = coop_link_send(HOST(h)->host, type, (const uint8_t*)raw, (size_t)n);
	if (raw)
		(*env)->ReleaseByteArrayElements(env, data, raw, JNI_ABORT);
	return ok;
}

/* ---- The game core's side (an LRCore from Native.create) */

#define CORE(h) ((LRCore*)(intptr_t)(h))

JNIEXPORT jboolean JNICALL FN(coreAvailable)(JNIEnv* env, jclass cls, jlong core) {
	(void)env, (void)cls;
	return lr_coop_available(CORE(core));
}

/* After a frame: the player's presence update to send, or null. */
JNIEXPORT jbyteArray JNICALL FN(coreFrame)(JNIEnv* env, jclass cls, jlong core, jint now) {
	(void)cls;
	uint8_t out[LR_COOP_PRESENCE_SIZE];
	if (!lr_coop_frame(CORE(core), (uint32_t)now, out))
		return NULL;
	return bytes(env, out, sizeof out);
}

JNIEXPORT void JNICALL FN(coreReceive)(JNIEnv* env, jclass cls, jlong core, jbyteArray data, jint now) {
	(void)cls;
	jsize n = (*env)->GetArrayLength(env, data);
	uint8_t buf[256];
	if (n > (jsize)sizeof buf)
		return;
	(*env)->GetByteArrayRegion(env, data, 0, n, (jbyte*)buf);
	lr_coop_receive(CORE(core), buf, (size_t)n, (uint32_t)now);
}

JNIEXPORT void JNICALL FN(coreReceiveSlot)(JNIEnv* env, jclass cls, jlong core, jint slot, jbyteArray data, jint now) {
	(void)cls;
	jsize n = (*env)->GetArrayLength(env, data);
	uint8_t buf[256];
	if (n > (jsize)sizeof buf)
		return;
	(*env)->GetByteArrayRegion(env, data, 0, n, (jbyte*)buf);
	lr_coop_receive_slot(CORE(core), slot, buf, (size_t)n, (uint32_t)now);
}

JNIEXPORT jint JNICALL FN(coreFocus)(JNIEnv* env, jclass cls, jlong core) {
	(void)env, (void)cls;
	return lr_coop_focus(CORE(core));
}

JNIEXPORT void JNICALL FN(coreStop)(JNIEnv* env, jclass cls, jlong core) {
	(void)env, (void)cls;
	lr_coop_stop(CORE(core));
}

JNIEXPORT void JNICALL FN(coreBattleIn)(JNIEnv* env, jclass cls, jlong core, jint type, jbyteArray data) {
	(void)cls;
	jsize n = (*env)->GetArrayLength(env, data);
	jbyte* raw = (*env)->GetByteArrayElements(env, data, NULL);
	lr_coop_battle_in(CORE(core), type, (const uint8_t*)raw, (size_t)n);
	if (raw)
		(*env)->ReleaseByteArrayElements(env, data, raw, JNI_ABORT);
}

static uint8_t battleOut[LR_COOP_BATTLE_MAX + 4];

/* The game's next joined-battle message as type (4 bytes, little-endian) then its bytes, or null when none. */
JNIEXPORT jbyteArray JNICALL FN(coreBattleOut)(JNIEnv* env, jclass cls, jlong core) {
	(void)cls;
	int type = 0;
	int n = lr_coop_battle_out(CORE(core), &type, battleOut + 4, (int)sizeof battleOut - 4);
	if (n <= 0)
		return NULL;
	battleOut[0] = (uint8_t)type;
	battleOut[1] = (uint8_t)(type >> 8);
	battleOut[2] = (uint8_t)(type >> 16);
	battleOut[3] = (uint8_t)(type >> 24);
	return bytes(env, battleOut, (size_t)n + 4);
}

JNIEXPORT void JNICALL FN(coreBattleLink)(JNIEnv* env, jclass cls, jlong core, jboolean connected) {
	(void)env, (void)cls;
	lr_coop_battle_link(CORE(core), connected);
}
