/* PokeDaisy's co-op link for Capsule (coop_host.h). Licensed under the GNU GPL v3. */
#include "coop_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_crypto.h"
#include "coop_noise.h"
#include "pkcore.h"

#define MAX_CONNS 24
#define MAX_PAIRS 16
#define MAX_LAN 16
#define MAX_ALLOWED 16
#define DUPLICATE_WINDOW_MS 5000
#define PENDING_MS 60000
#define PENDING_FRAMES 8
#define PENDING_BYTES 2048
#define HELLO_TIMEOUT_MS 10000
#define CONFIRM_TIMEOUT_MS 60000
#define BACKOFF_START_MS 1000
#define BACKOFF_MAX_MS 30000

typedef struct {
	bool used, outgoing, tcpUp, registered, pending;
	int id;
	uint8_t expect[32];
	coop_channel ch;
	uint8_t* rx;
	size_t rxLen, rxCap;
	int pendingFrames;
	int64_t pendingSince;
} conn_t;

typedef struct {
	uint8_t peer[32];
	char userData[201];
	bool hasAddr;
	coop_address addr;
} lan_t;

typedef struct {
	coop_save_id own, partnerSave;
	uint8_t partner[32];
	bool female;
	char ticket[300];
	long long pairedAt;
} pair_t;

typedef struct {
	uint8_t peer[32];
	int state;
	bool live, helloOk;
	int64_t helloDeadline, retryAt, backoff;
} link_t;

struct coop_host {
	uint8_t secret[32], pub[32];
	coop_io io;
	char pairsPath[1024], appVersion[33];
	conn_t conns[MAX_CONNS];
	lan_t lan[MAX_LAN];
	int nlan;
	pair_t pairs[MAX_PAIRS];
	int npairs;
	coop_address addrs[4];
	int naddr;
	bool relay;
	// the game
	bool haveGame, female;
	uint8_t rom[20];
	coop_save_id save;
	// the policy
	uint8_t allowed[MAX_ALLOWED][32];
	int nallowed;
	bool pairingOpen;
	uint8_t accepted[MAX_ALLOWED][32];
	int naccepted;
	// pairing
	int step, fail;
	bool pairOpened, joining, iAccepted, theyAccepted, havePeer, haveTheirHello;
	uint8_t joinPeer[32];
	bool room, autoAccept; // a room: the invitation stays open (up to a full group) and its joiners need no question
	uint8_t peer[32];
	coop_hello theirHello;
	struct {
		bool used, pending;
		uint8_t peer[32];
		int64_t deadline;
	} candidates[4];
	int64_t confirmDeadline;
	// the link: one to each partner of the game's save (a group of up to 4 players), slot = its place here
	bool linkOn;
	link_t links[COOP_GROUP_MAX];
	int nlinks;
	int focus; // the link the joined battles and trades go with
};

/* ---- helpers ---- */

static bool key_eq(const uint8_t* a, const uint8_t* b) { return !memcmp(a, b, 32); }

static int key_cmp(const uint8_t* a, const uint8_t* b) { return memcmp(a, b, 32); }

static conn_t* conn_of(coop_host* h, int id) {
	for (int i = 0; i < MAX_CONNS; i++) {
		if (h->conns[i].used && h->conns[i].id == id) {
			return &h->conns[i];
		}
	}
	return NULL;
}

static conn_t* registered(coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < MAX_CONNS; i++) {
		conn_t* c = &h->conns[i];
		if (c->used && c->registered && !c->ch.done && key_eq(c->ch.remote, peer)) {
			return c;
		}
	}
	return NULL;
}

static bool in_list(uint8_t list[][32], int n, const uint8_t* k) {
	for (int i = 0; i < n; i++) {
		if (key_eq(list[i], k)) {
			return true;
		}
	}
	return false;
}

static void free_conn(coop_host* h, conn_t* c, bool closeSocket) {
	if (closeSocket && h->io.close) {
		h->io.close(h->io.ctx, c->id);
	}
	free(c->rx);
	memset(c, 0, sizeof *c);
}

/* A ticket (at most 4 + 205 characters, checked when it was decoded) into a pair's field. */
static void set_ticket(char dst[300], const char* src) {
	size_t n = strlen(src);
	if (n >= 300) {
		n = 0;
	}
	memcpy(dst, src, n);
	dst[n] = 0;
}

static void name_utf8(const uint8_t name[8], char* out, size_t size) { pk_text_decode(name, 7, out, size); }

/* ---- the pairs file ---- */

static void pairs_save(coop_host* h) {
	if (!h->pairsPath[0]) {
		return;
	}
	char tmp[1100];
	snprintf(tmp, sizeof tmp, "%s.tmp", h->pairsPath);
	FILE* f = fopen(tmp, "w");
	if (!f) {
		return;
	}
	for (int i = 0; i < h->npairs; i++) {
		pair_t* p = &h->pairs[i];
		char own[27], partner[65], pname[17];
		coop_save_key(&p->own, own);
		coop_peer_hex(p->partner, partner);
		for (int k = 0; k < 8; k++) {
			snprintf(pname + 2 * k, 3, "%02x", p->partnerSave.name[k]);
		}
		fprintf(f, "%s\t%s\t%u\t%u\t%s\t%d\t%s\t%lld\n", own, partner, p->partnerSave.trainerId, p->partnerSave.secretId,
		        pname, p->female ? 1 : 0, p->ticket[0] ? p->ticket : "-", p->pairedAt);
	}
	fclose(f);
	rename(tmp, h->pairsPath);
}

static bool parse_save_key(const char* key, coop_save_id* s) {
	unsigned tid, sid;
	if (strlen(key) != 25 || sscanf(key, "%4x%4x-", &tid, &sid) != 2) {
		return false;
	}
	s->trainerId = (uint16_t) tid;
	s->secretId = (uint16_t) sid;
	for (int i = 0; i < 8; i++) {
		unsigned v;
		if (sscanf(key + 9 + 2 * i, "%2x", &v) != 1) {
			return false;
		}
		s->name[i] = (uint8_t) v;
	}
	return true;
}

static void pairs_load(coop_host* h) {
	h->npairs = 0;
	FILE* f = h->pairsPath[0] ? fopen(h->pairsPath, "r") : NULL;
	if (!f) {
		return;
	}
	char line[1024];
	while (h->npairs < MAX_PAIRS && fgets(line, sizeof line, f)) {
		char own[64], partner[80], pname[40], ticket[400];
		unsigned tid, sid;
		int female;
		long long at;
		if (sscanf(line, "%63s\t%79s\t%u\t%u\t%39s\t%d\t%399s\t%lld", own, partner, &tid, &sid, pname, &female, ticket, &at) != 8) {
			continue;
		}
		pair_t p;
		memset(&p, 0, sizeof p);
		if (!parse_save_key(own, &p.own) || !coop_peer_parse(partner, p.partner) || strlen(pname) != 16) {
			continue;
		}
		p.partnerSave.trainerId = (uint16_t) tid;
		p.partnerSave.secretId = (uint16_t) sid;
		for (int i = 0; i < 8; i++) {
			unsigned v;
			sscanf(pname + 2 * i, "%2x", &v);
			p.partnerSave.name[i] = (uint8_t) v;
		}
		p.female = female == 1;
		if (strcmp(ticket, "-")) {
			set_ticket(p.ticket, ticket);
		}
		p.pairedAt = at;
		h->pairs[h->npairs++] = p;
	}
	fclose(f);
}

static int pair_for_save(const coop_host* h, const coop_save_id* s) {
	for (int i = 0; i < h->npairs; i++) {
		if (coop_save_equal(&h->pairs[i].own, s)) {
			return i;
		}
	}
	return -1;
}

/* ---- the transport ---- */

static void on_connected(coop_host* h, const uint8_t peer[32], bool pending, int64_t now);
static void on_frame(coop_host* h, const uint8_t peer[32], const uint8_t* b, size_t n, int64_t now);
static void on_disconnected(coop_host* h, const uint8_t peer[32], int code, int64_t now);
static void on_dial_failed(coop_host* h, const uint8_t peer[32], int code, int64_t now);

static int64_t sNow; // the time of the call being handled (the channel's callbacks have none)

static bool ch_pipe(void* ctx, coop_channel* ch, const uint8_t* b, size_t n) {
	coop_host* h = ctx;
	conn_t* c = (conn_t*) ((char*) ch - offsetof(conn_t, ch));
	if (!h->io.write || n > COOP_MAX_TCP_FRAME) {
		return false;
	}
	uint8_t* out = malloc(n + 4);
	if (!out) {
		return false;
	}
	out[0] = (uint8_t) (n >> 24);
	out[1] = (uint8_t) (n >> 16);
	out[2] = (uint8_t) (n >> 8);
	out[3] = (uint8_t) n;
	memcpy(out + 4, b, n);
	bool ok = h->io.write(h->io.ctx, c->id, out, n + 4);
	free(out);
	return ok;
}

static int ch_decide(void* ctx, coop_channel* ch, const uint8_t remote[32]) {
	coop_host* h = ctx;
	conn_t* c = (conn_t*) ((char*) ch - offsetof(conn_t, ch));
	if (in_list(h->allowed, h->nallowed, remote)) {
		return 0;
	}
	if (h->pairingOpen) {
		c->pending = true;
		return 0;
	}
	return COOP_NOT_ALLOWED;
}

static uint8_t initiator_key_buf[32];
static const uint8_t* initiator_key(coop_host* h, conn_t* c) {
	if (c->outgoing) {
		return h->pub;
	}
	memcpy(initiator_key_buf, c->ch.remote, 32);
	return initiator_key_buf;
}

static void ch_opened(void* ctx, coop_channel* ch, const uint8_t remote[32]) {
	coop_host* h = ctx;
	conn_t* c = (conn_t*) ((char*) ch - offsetof(conn_t, ch));
	conn_t* old = registered(h, remote);
	if (old && old != c) {
		bool keepOld;
		if (sNow - old->ch.openedAt < DUPLICATE_WINDOW_MS) {
			uint8_t oldKey[32], newKey[32];
			memcpy(oldKey, initiator_key(h, old), 32);
			memcpy(newKey, initiator_key(h, c), 32);
			keepOld = key_cmp(oldKey, newKey) <= 0;
		} else {
			keepOld = false;
		}
		conn_t* loser = keepOld ? c : old;
		coop_channel_close(&loser->ch, COOP_DUPLICATE);
		loser->registered = false;
		free_conn(h, loser, true);
		if (keepOld) {
			return;
		}
	}
	c->registered = true;
	if (in_list(h->accepted, h->naccepted, remote)) {
		c->pending = false;
	}
	if (c->pending) {
		c->pendingSince = sNow;
	}
	if (c->outgoing) {
		// The other attempts of this dial go.
		for (int i = 0; i < MAX_CONNS; i++) {
			conn_t* o = &h->conns[i];
			if (o->used && o != c && o->outgoing && !o->registered && key_eq(o->expect, remote)) {
				coop_channel_close(&o->ch, COOP_DUPLICATE);
				free_conn(h, o, true);
			}
		}
	}
	uint8_t peer[32];
	memcpy(peer, remote, 32);
	on_connected(h, peer, c->pending, sNow);
}

static void ch_frame(void* ctx, coop_channel* ch, const uint8_t* b, size_t n) {
	coop_host* h = ctx;
	conn_t* c = (conn_t*) ((char*) ch - offsetof(conn_t, ch));
	if (!c->registered) {
		return;
	}
	if (c->pending && (++c->pendingFrames > PENDING_FRAMES || n > PENDING_BYTES)) {
		uint8_t peer[32];
		memcpy(peer, ch->remote, 32);
		coop_channel_close(&c->ch, COOP_OVERFLOW);
		free_conn(h, c, true);
		on_disconnected(h, peer, COOP_OVERFLOW, sNow);
		return;
	}
	uint8_t peer[32];
	memcpy(peer, ch->remote, 32);
	on_frame(h, peer, b, n, sNow);
}

/* A dial to [peer] still under way (an attempt not connected yet). */
static bool dial_busy(coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < MAX_CONNS; i++) {
		conn_t* o = &h->conns[i];
		if (o->used && o->outgoing && !o->registered && !o->ch.done && key_eq(o->expect, peer)) {
			return true;
		}
	}
	return false;
}

/* The connection [c] ended (its channel closed or the socket went): reported once, freed. */
static void conn_ended(coop_host* h, conn_t* c, int code, bool closeSocket) {
	bool wasRegistered = c->registered, outgoing = c->outgoing;
	uint8_t peer[32];
	memcpy(peer, c->registered ? c->ch.remote : c->expect, 32);
	c->registered = false;
	free_conn(h, c, closeSocket);
	if (wasRegistered) {
		on_disconnected(h, peer, code, sNow);
	} else if (outgoing && !dial_busy(h, peer) && !registered(h, peer)) {
		on_dial_failed(h, peer, code, sNow);
	}
}

static void ch_closed(void* ctx, coop_channel* ch, int code, bool beforeOpen) {
	(void) beforeOpen;
	coop_host* h = ctx;
	conn_t* c = (conn_t*) ((char*) ch - offsetof(conn_t, ch));
	conn_ended(h, c, code, true);
}

static coop_channel_events channel_events(coop_host* h) {
	coop_channel_events ev = {h, ch_pipe, ch_decide, ch_opened, ch_frame, ch_closed};
	return ev;
}

static conn_t* new_conn(coop_host* h, int id) {
	for (int i = 0; i < MAX_CONNS; i++) {
		if (!h->conns[i].used) {
			memset(&h->conns[i], 0, sizeof h->conns[i]);
			h->conns[i].used = true;
			h->conns[i].id = id;
			return &h->conns[i];
		}
	}
	return NULL;
}

void coop_host_accepted(coop_host* h, int conn, int64_t now) {
	sNow = now;
	conn_t* c = new_conn(h, conn);
	if (!c) {
		if (h->io.close) h->io.close(h->io.ctx, conn);
		return;
	}
	c->tcpUp = true;
	uint8_t pro[64];
	size_t pl = coop_prologue(COOP_PATH_TCP, NULL, pro);
	coop_channel_init(&c->ch, false, h->secret, NULL, pro, pl, now, channel_events(h));
}

void coop_host_dialed(coop_host* h, int conn, bool ok, int64_t now) {
	sNow = now;
	conn_t* c = conn_of(h, conn);
	if (!c) {
		return;
	}
	if (!ok) {
		conn_ended(h, c, COOP_ERROR, false);
		return;
	}
	c->tcpUp = true;
	c->ch.startedAt = now;
	coop_channel_begin(&c->ch);
}

void coop_host_data(coop_host* h, int conn, const uint8_t* bytes, size_t n, int64_t now) {
	sNow = now;
	conn_t* c = conn_of(h, conn);
	if (!c || !n) {
		return;
	}
	if (c->rxLen + n > c->rxCap) {
		size_t cap = c->rxCap ? c->rxCap : 4096;
		while (cap < c->rxLen + n) cap *= 2;
		uint8_t* rx = realloc(c->rx, cap);
		if (!rx) {
			return;
		}
		c->rx = rx;
		c->rxCap = cap;
	}
	memcpy(c->rx + c->rxLen, bytes, n);
	c->rxLen += n;
	int id = c->id;
	while ((c = conn_of(h, id)) && c->rxLen >= 4) {
		size_t len = (size_t) c->rx[0] << 24 | (size_t) c->rx[1] << 16 | (size_t) c->rx[2] << 8 | c->rx[3];
		if (len > COOP_MAX_TCP_FRAME) {
			coop_channel_close(&c->ch, COOP_ERROR);
			conn_ended(h, c, COOP_ERROR, true);
			return;
		}
		if (c->rxLen < len + 4) {
			break;
		}
		uint8_t* msg = malloc(len ? len : 1);
		if (!msg) {
			return;
		}
		memcpy(msg, c->rx + 4, len);
		memmove(c->rx, c->rx + 4 + len, c->rxLen - 4 - len);
		c->rxLen -= 4 + len;
		coop_channel_receive(&c->ch, msg, len, now);
		free(msg);
	}
}

void coop_host_gone(coop_host* h, int conn, int64_t now) {
	sNow = now;
	conn_t* c = conn_of(h, conn);
	if (!c) {
		return;
	}
	if (!c->ch.done) {
		c->ch.done = true;
	}
	conn_ended(h, c, COOP_ERROR, false);
}

static void set_policy(coop_host* h, const uint8_t (*allowed)[32], int n, bool pairingOpen) {
	h->nallowed = n > MAX_ALLOWED ? MAX_ALLOWED : n;
	for (int i = 0; i < h->nallowed; i++) {
		memcpy(h->allowed[i], allowed[i], 32);
	}
	h->pairingOpen = pairingOpen;
}

static void accept_peer(coop_host* h, const uint8_t peer[32]) {
	conn_t* c = registered(h, peer);
	if (c) {
		c->pending = false;
	}
	if (!in_list(h->accepted, h->naccepted, peer) && h->naccepted < MAX_ALLOWED) {
		memcpy(h->accepted[h->naccepted++], peer, 32);
	}
}

/* Ends the connection to [peer] with [code] (told to the peer), reporting nothing here. */
static void disconnect_peer(coop_host* h, const uint8_t peer[32], int code) {
	for (int i = 0; i < MAX_CONNS; i++) {
		conn_t* c = &h->conns[i];
		if (c->used && ((c->registered && key_eq(c->ch.remote, peer)) || (c->outgoing && !c->registered && key_eq(c->expect, peer)))) {
			coop_channel_close(&c->ch, code);
			free_conn(h, c, true);
		}
	}
}

static bool send_to(coop_host* h, const uint8_t peer[32], int type, const uint8_t* payload, size_t n) {
	conn_t* c = registered(h, peer);
	if (!c || c->pending) {
		return false;
	}
	uint8_t* frame = malloc(n + 2);
	if (!frame) {
		return false;
	}
	size_t len = coop_message_encode(type, payload, n, frame);
	bool ok = coop_channel_send(&c->ch, frame, len);
	free(frame);
	return ok;
}

static const lan_t* lan_of(const coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < h->nlan; i++) {
		if (key_eq(h->lan[i].peer, peer)) {
			return &h->lan[i];
		}
	}
	return NULL;
}

/* Dials [peer] at the ticket's addresses and its LAN one: false when there's nowhere to dial. */
static bool dial(coop_host* h, const uint8_t peer[32], const coop_ticket* t, int64_t now) {
	if (!h->io.dial || registered(h, peer)) {
		return registered(h, peer) != NULL;
	}
	coop_address list[6];
	int n = 0;
	const lan_t* l = lan_of(h, peer);
	if (l && l->hasAddr) {
		list[n++] = l->addr;
	}
	for (int i = 0; t && i < t->count && n < 5; i++) {
		list[n++] = t->addresses[i];
	}
	if (h->relay) { // and through the relay, at the peer's box
		memset(&list[n], 0, sizeof list[n]);
		list[n].family = COOP_FAMILY_RELAY;
		memcpy(list[n].addr, peer, 16);
		n++;
	}
	if (!n) {
		return false;
	}
	int started = 0;
	for (int i = 0; i < n; i++) {
		int id = h->io.dial(h->io.ctx, &list[i]);
		if (id < 0) {
			continue;
		}
		conn_t* c = new_conn(h, id);
		if (!c) {
			if (h->io.close) h->io.close(h->io.ctx, id);
			continue;
		}
		c->outgoing = true;
		memcpy(c->expect, peer, 32);
		uint8_t pro[64];
		size_t pl = coop_prologue(COOP_PATH_TCP, NULL, pro);
		coop_channel_init(&c->ch, true, h->secret, peer, pro, pl, now, channel_events(h));
		started++;
	}
	return started > 0;
}

/* ---- the HELLO ---- */

static bool own_hello(const coop_host* h, coop_hello* out) {
	if (!h->haveGame) {
		return false;
	}
	memset(out, 0, sizeof *out);
	out->protocol = COOP_PROTOCOL;
	snprintf(out->appVersion, sizeof out->appVersion, "%s", h->appVersion);
	memcpy(out->romSha1, h->rom, 20);
	out->save = h->save;
	out->female = h->female;
	coop_host_ticket(h, out->ticket, sizeof out->ticket);
	return true;
}

static void send_hello(coop_host* h, const uint8_t peer[32]) {
	coop_hello hello;
	if (!own_hello(h, &hello)) {
		return;
	}
	uint8_t buf[2200];
	size_t n = coop_hello_encode(&hello, buf);
	send_to(h, peer, COOP_MSG_HELLO, buf, n);
}

/* ---- pairing (CoopPairing) ---- */

static bool pairing_active(const coop_host* h) {
	return h->pairOpened && h->step != COOP_PAIR_PAIRED && h->step != COOP_PAIR_FAILED;
}

static void pair_fail(coop_host* h, int reason) {
	h->step = COOP_PAIR_FAILED;
	h->fail = reason;
}

static int fail_for(int code) {
	switch (code) {
	case COOP_TIMEOUT:
	case COOP_PENDING_EXPIRED:
		return COOP_FAIL_TIMEOUT;
	case COOP_DENIED:
		return COOP_FAIL_DENIED;
	case COOP_VERSION:
		return COOP_FAIL_VERSION;
	default:
		return COOP_FAIL_NETWORK;
	}
}

static int candidate_of(coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < 4; i++) {
		if (h->candidates[i].used && key_eq(h->candidates[i].peer, peer)) {
			return i;
		}
	}
	return -1;
}

static void drop_candidate(coop_host* h, int i) {
	disconnect_peer(h, h->candidates[i].peer, COOP_CLOSED);
	h->candidates[i].used = false;
}

static void pairing_reset(coop_host* h) {
	h->pairOpened = h->joining = h->iAccepted = h->theyAccepted = h->havePeer = h->haveTheirHello = false;
	memset(h->candidates, 0, sizeof h->candidates);
	h->step = COOP_PAIR_IDLE;
	h->fail = COOP_FAIL_NONE;
}

static void update_policy(coop_host* h);
static int pairs_of_save(const coop_host* h);
static pair_t* pair_with(coop_host* h, const uint8_t peer[32]);
static void link_add(coop_host* h, const uint8_t peer[32], int64_t now);
static void send_group_all(coop_host* h);

void coop_pair_open(coop_host* h, int64_t now) {
	(void) now;
	h->room = h->autoAccept = false;
	if (h->havePeer && h->step != COOP_PAIR_PAIRED) {
		disconnect_peer(h, h->peer, COOP_CLOSED);
	}
	pairing_reset(h);
	if (!h->haveGame) {
		pair_fail(h, COOP_FAIL_NO_GAME);
		return;
	}
	if (pairs_of_save(h) >= COOP_GROUP_MAX) {
		pair_fail(h, COOP_FAIL_SAVE_ALREADY_PAIRED); // the group is full (4 players)
		return;
	}
	h->pairOpened = true;
	h->step = COOP_PAIR_INVITING;
	update_policy(h);
}

static bool pair_dial(coop_host* h, const coop_ticket* t, int64_t now) {
	if (!h->pairOpened || !h->haveGame) {
		pair_fail(h, COOP_FAIL_NETWORK);
		return false;
	}
	if (key_eq(t->peer, h->pub)) {
		pair_fail(h, COOP_FAIL_BAD_INVITE);
		return false;
	}
	h->joining = true;
	memcpy(h->joinPeer, t->peer, 32);
	if (!dial(h, t->peer, t, now)) {
		pair_fail(h, COOP_FAIL_NETWORK);
		return false;
	}
	h->step = COOP_PAIR_CONNECTING;
	return true;
}

bool coop_pair_join_lan(coop_host* h, const char* keyHex, int64_t now) {
	coop_ticket t;
	memset(&t, 0, sizeof t);
	if (!coop_peer_parse(keyHex, t.peer)) {
		pair_fail(h, COOP_FAIL_BAD_INVITE);
		return false;
	}
	return pair_dial(h, &t, now);
}

bool coop_pair_join_ticket(coop_host* h, const char* text, int64_t now) {
	coop_ticket t;
	if (!coop_ticket_decode(text, &t)) {
		pair_fail(h, COOP_FAIL_BAD_INVITE);
		return false;
	}
	return pair_dial(h, &t, now);
}

static void pair_reopen(coop_host* h);

static void pair_finish(coop_host* h) {
	if (!h->haveTheirHello || !h->havePeer) {
		return;
	}
	pair_t* p = pair_with(h, h->peer);
	if (!p && (pairs_of_save(h) >= COOP_GROUP_MAX || h->npairs >= MAX_PAIRS)) {
		disconnect_peer(h, h->peer, COOP_CLOSED);
		pair_fail(h, COOP_FAIL_SAVE_ALREADY_PAIRED);
		return;
	}
	if (!p) p = &h->pairs[h->npairs++];
	memset(p, 0, sizeof *p);
	p->own = h->save;
	p->partnerSave = h->theirHello.save;
	memcpy(p->partner, h->peer, 32);
	p->female = h->theirHello.female;
	set_ticket(p->ticket, h->theirHello.ticket);
	p->pairedAt = (long long) sNow;
	pairs_save(h);
	accept_peer(h, h->peer);
	h->step = COOP_PAIR_PAIRED;
	update_policy(h);
	// Playing already (a group growing): the new partner's link starts on this connection, and the others hear of it.
	if (h->linkOn) {
		link_add(h, h->peer, sNow);
		send_group_all(h);
	}
	// A room stays open for the next player while the group has room.
	if (h->room) {
		if (pairs_of_save(h) < COOP_GROUP_MAX) {
			pair_reopen(h);
		} else {
			h->room = h->autoAccept = false;
		}
	}
}

/* The room's invitation again, the player just paired kept (its connection becomes its link's). */
static void pair_reopen(coop_host* h) {
	h->joining = h->iAccepted = h->theyAccepted = h->havePeer = h->haveTheirHello = false;
	memset(h->candidates, 0, sizeof h->candidates);
	h->fail = COOP_FAIL_NONE;
	h->step = COOP_PAIR_INVITING;
	update_policy(h);
}

void coop_room_open(coop_host* h, int64_t now) {
	coop_pair_open(h, now);
	if (h->step == COOP_PAIR_INVITING) {
		h->room = h->autoAccept = true;
	}
}

bool coop_room_is_open(const coop_host* h) { return h->room && h->pairOpened; }

void coop_pair_auto(coop_host* h, bool on) { h->autoAccept = on; }

void coop_pair_accept(coop_host* h, int64_t now) {
	sNow = now;
	if (h->step != COOP_PAIR_CONFIRM || !h->havePeer) {
		return;
	}
	h->iAccepted = true;
	send_to(h, h->peer, COOP_MSG_PAIR_ACCEPT, NULL, 0);
	h->step = COOP_PAIR_WAITING;
	if (h->theyAccepted) {
		pair_finish(h);
	}
}

void coop_pair_deny(coop_host* h, int64_t now) {
	sNow = now;
	if (!h->havePeer || (h->step != COOP_PAIR_CONFIRM && h->step != COOP_PAIR_WAITING)) {
		return;
	}
	send_to(h, h->peer, COOP_MSG_PAIR_DENY, NULL, 0);
	disconnect_peer(h, h->peer, COOP_DENIED);
	pair_fail(h, COOP_FAIL_DENIED);
}

void coop_pair_close(coop_host* h) {
	h->room = h->autoAccept = false;
	if (h->havePeer && h->step != COOP_PAIR_PAIRED) {
		disconnect_peer(h, h->peer, COOP_CLOSED);
	}
	for (int i = 0; i < 4; i++) {
		if (h->candidates[i].used) {
			drop_candidate(h, i);
		}
	}
	h->pairOpened = false;
	h->havePeer = false;
	if (h->step != COOP_PAIR_PAIRED && h->step != COOP_PAIR_FAILED) {
		h->step = COOP_PAIR_IDLE;
	}
	update_policy(h);
}

int coop_pair_step(const coop_host* h) { return h->step; }

void coop_pair_partner_key(const coop_host* h, char out[65]) {
	if (h->havePeer) coop_peer_hex(h->peer, out);
	else out[0] = 0;
}

bool coop_pairs_current_partner(const coop_host* h, char out[65]) {
	int p = h->haveGame ? pair_for_save(h, &h->save) : -1;
	if (p < 0) {
		out[0] = 0;
		return false;
	}
	coop_peer_hex(h->pairs[p].partner, out);
	return true;
}
int coop_pair_fail(const coop_host* h) { return h->fail; }

void coop_pair_partner(const coop_host* h, char* name, size_t nameSize, int* trainerId) {
	if (!h->haveTheirHello) {
		if (nameSize) name[0] = 0;
		*trainerId = 0;
		return;
	}
	name_utf8(h->theirHello.save.name, name, nameSize);
	*trainerId = h->theirHello.save.trainerId;
}

static bool lan_label(const lan_t* l, char* label, size_t size) {
	uint8_t name[8];
	int tid;
	if (!coop_lan_parse(l->userData, name, &tid)) {
		return false;
	}
	name_utf8(name, label, size);
	return true;
}

int coop_pair_nearby_count(const coop_host* h) {
	int n = 0;
	char label[64];
	for (int i = 0; i < h->nlan; i++) {
		if (lan_label(&h->lan[i], label, sizeof label)) n++;
	}
	return n;
}

void coop_pair_nearby(const coop_host* h, int index, char keyHex[65], char* label, size_t labelSize) {
	int n = 0;
	for (int i = 0; i < h->nlan; i++) {
		if (!lan_label(&h->lan[i], label, labelSize)) {
			continue;
		}
		if (n++ == index) {
			coop_peer_hex(h->lan[i].peer, keyHex);
			return;
		}
	}
	keyHex[0] = 0;
	if (labelSize) label[0] = 0;
}

static void pairing_hello(coop_host* h, const uint8_t from[32], const uint8_t* payload, size_t n) {
	coop_hello hello;
	if (!coop_hello_decode(payload, n, &hello)) {
		return;
	}
	int ci = candidate_of(h, from);
	if (hello.protocol != COOP_PROTOCOL) {
		uint8_t code = COOP_VERSION;
		send_to(h, from, COOP_MSG_BYE, &code, 1);
		if (h->joining) {
			disconnect_peer(h, from, COOP_CLOSED);
			pair_fail(h, COOP_FAIL_VERSION);
		} else if (ci >= 0) {
			drop_candidate(h, ci);
		}
		return;
	}
	if (!coop_rom_accepted(hello.romSha1) || memcmp(hello.romSha1, h->rom, 20)) {
		if (h->joining) {
			disconnect_peer(h, from, COOP_CLOSED);
			pair_fail(h, COOP_FAIL_DIFFERENT_ROM);
		} else if (ci >= 0) {
			drop_candidate(h, ci);
		}
		return;
	}
	if (coop_save_equal(&hello.save, &h->save)) {
		if (h->joining) {
			disconnect_peer(h, from, COOP_CLOSED);
		} else {
			if (ci >= 0 && h->candidates[ci].pending) accept_peer(h, from);
			send_hello(h, from);
		}
		pair_fail(h, COOP_FAIL_SAME_SAVE);
		return;
	}
	h->theirHello = hello;
	h->haveTheirHello = true;
	memcpy(h->peer, from, 32);
	h->havePeer = true;
	bool pending = ci >= 0 && h->candidates[ci].pending;
	if (ci >= 0) h->candidates[ci].used = false;
	for (int i = 0; i < 4; i++) {
		if (h->candidates[i].used) drop_candidate(h, i);
	}
	h->confirmDeadline = sNow + CONFIRM_TIMEOUT_MS;
	if (pending) {
		accept_peer(h, from);
		send_hello(h, from);
	}
	h->step = COOP_PAIR_CONFIRM;
	// A room (or a room's code typed in): no question, the code was the invitation.
	if (h->autoAccept) {
		coop_pair_accept(h, sNow);
	}
}

static void pairing_connected(coop_host* h, const uint8_t peer[32], bool pending, int64_t now) {
	if (!h->joining && !pending && in_list(h->allowed, h->nallowed, peer)) {
		return; // a paired device reconnecting is no joiner
	}
	if (h->haveTheirHello && !key_eq(peer, h->peer)) {
		disconnect_peer(h, peer, COOP_CLOSED);
		return;
	}
	if (h->joining) {
		if (h->havePeer && !key_eq(h->peer, peer)) {
			disconnect_peer(h, peer, COOP_CLOSED);
			return;
		}
		memcpy(h->peer, peer, 32);
		h->havePeer = true;
	}
	if (!h->haveTheirHello) {
		int slot = candidate_of(h, peer);
		for (int i = 0; slot < 0 && i < 4; i++) {
			if (!h->candidates[i].used) slot = i;
		}
		if (slot < 0) {
			disconnect_peer(h, peer, COOP_CLOSED);
			return;
		}
		h->candidates[slot].used = true;
		h->candidates[slot].pending = pending;
		memcpy(h->candidates[slot].peer, peer, 32);
		h->candidates[slot].deadline = now + HELLO_TIMEOUT_MS;
	}
	if (!pending) {
		send_hello(h, peer);
	}
}

static void pairing_frame(coop_host* h, const uint8_t from[32], const uint8_t* b, size_t n) {
	const uint8_t* payload;
	size_t len;
	int type = coop_message_decode(b, n, &payload, &len);
	if (!type) {
		return;
	}
	if (type == COOP_MSG_HELLO) {
		if (!h->haveTheirHello && candidate_of(h, from) >= 0) {
			pairing_hello(h, from, payload, len);
		}
		return;
	}
	if (!h->haveTheirHello || !key_eq(from, h->peer)) {
		return;
	}
	if (type == COOP_MSG_PAIR_ACCEPT) {
		h->theyAccepted = true;
		if (h->iAccepted) pair_finish(h);
	} else if (type == COOP_MSG_PAIR_DENY) {
		disconnect_peer(h, from, COOP_CLOSED);
		pair_fail(h, COOP_FAIL_DENIED);
	}
}

static void pairing_tick(coop_host* h, int64_t now) {
	if (!pairing_active(h)) {
		return;
	}
	if (h->step == COOP_PAIR_CONFIRM || h->step == COOP_PAIR_WAITING) {
		if (now >= h->confirmDeadline) {
			if (h->havePeer) disconnect_peer(h, h->peer, COOP_TIMEOUT);
			pair_fail(h, COOP_FAIL_TIMEOUT);
		}
		return;
	}
	for (int i = 0; i < 4; i++) {
		if (!h->candidates[i].used || now < h->candidates[i].deadline) {
			continue;
		}
		if (h->joining) {
			if (h->havePeer) disconnect_peer(h, h->peer, COOP_TIMEOUT);
			pair_fail(h, COOP_FAIL_TIMEOUT);
			return;
		}
		drop_candidate(h, i);
	}
}

/* ---- the link (CoopLinkImpl), one to each partner of the game's save ---- */

static int64_t backoff_next(link_t* l) {
	int64_t b = l->backoff ? l->backoff : BACKOFF_START_MS;
	l->backoff = b * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : b * 2;
	uint32_t r;
	coop_random(&r, sizeof r);
	int64_t jitter = (int64_t) (r % 401) - 200; // +-20 %
	return b + b * jitter / 1000;
}

static int link_of(const coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < h->nlinks; i++) {
		if (key_eq(h->links[i].peer, peer)) {
			return i;
		}
	}
	return -1;
}

/* The pair of the game's save with [peer]. */
static pair_t* pair_with(coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < h->npairs; i++) {
		if (coop_save_equal(&h->pairs[i].own, &h->save) && key_eq(h->pairs[i].partner, peer)) {
			return &h->pairs[i];
		}
	}
	return NULL;
}

static int pairs_of_save(const coop_host* h) {
	int n = 0;
	for (int i = 0; h->haveGame && i < h->npairs; i++) {
		n += coop_save_equal(&h->pairs[i].own, &h->save);
	}
	return n;
}

/* Who may connect: the link's partners, and every pair's while pairing is open (a pair reconnecting is no joiner). */
static void update_policy(coop_host* h) {
	uint8_t list[MAX_ALLOWED][32];
	int n = 0;
	for (int i = 0; h->linkOn && i < h->nlinks && n < MAX_ALLOWED; i++) {
		memcpy(list[n++], h->links[i].peer, 32);
	}
	bool open = h->pairOpened && h->step != COOP_PAIR_PAIRED && h->step != COOP_PAIR_FAILED;
	for (int i = 0; open && i < h->npairs && n < MAX_ALLOWED; i++) {
		if (!in_list(list, n, h->pairs[i].partner)) {
			memcpy(list[n++], h->pairs[i].partner, 32);
		}
	}
	set_policy(h, (const uint8_t (*)[32]) list, n, open);
}

static void link_connected(coop_host* h, int li, int64_t now);

static void link_dial(coop_host* h, int li, int64_t now) {
	link_t* l = &h->links[li];
	if (dial_busy(h, l->peer) || registered(h, l->peer)) {
		return;
	}
	pair_t* p = pair_with(h, l->peer);
	coop_ticket t, *tp = NULL;
	if (p && p->ticket[0] && coop_ticket_decode(p->ticket, &t) && key_eq(t.peer, l->peer)) {
		tp = &t;
	}
	if (!dial(h, l->peer, tp, now)) {
		// Nowhere to dial yet (no address known): wait for the partner to dial in or to show up on the LAN.
		l->retryAt = now + backoff_next(l);
	}
}

/* A link to [peer] (a partner of the game's save) while the links run: started at once. */
static void link_add(coop_host* h, const uint8_t peer[32], int64_t now) {
	if (!h->linkOn || link_of(h, peer) >= 0 || h->nlinks >= COOP_GROUP_MAX) {
		return;
	}
	link_t* l = &h->links[h->nlinks++];
	memset(l, 0, sizeof *l);
	memcpy(l->peer, peer, 32);
	l->state = COOP_LINK_CONNECTING;
	update_policy(h);
	conn_t* c = registered(h, peer);
	if (c) {
		// Still connected from the pairing (or a game before): the HELLOs again on it.
		c->pending = false;
		link_connected(h, h->nlinks - 1, now);
	} else {
		link_dial(h, h->nlinks - 1, now);
	}
}

void coop_link_start(coop_host* h, int64_t now) {
	sNow = now;
	coop_link_stop(h);
	if (!h->haveGame || pairs_of_save(h) == 0) {
		return;
	}
	h->linkOn = true;
	h->focus = 0;
	for (int i = 0; i < h->npairs; i++) {
		if (coop_save_equal(&h->pairs[i].own, &h->save)) {
			link_add(h, h->pairs[i].partner, now);
		}
	}
}

/* Ends link [li]'s connection (a BYE first when it was up). */
static void link_close(coop_host* h, int li) {
	link_t* l = &h->links[li];
	if (l->helloOk) {
		send_to(h, l->peer, COOP_MSG_BYE, NULL, 0);
	}
	disconnect_peer(h, l->peer, COOP_CLOSED);
}

void coop_link_stop(coop_host* h) {
	for (int i = 0; i < h->nlinks; i++) {
		link_close(h, i);
	}
	h->nlinks = 0;
	h->linkOn = false;
	h->focus = 0;
	update_policy(h);
}

int coop_link_state(const coop_host* h) {
	if (!h->linkOn || !h->nlinks) {
		return COOP_LINK_OFF;
	}
	bool connecting = false;
	for (int i = 0; i < h->nlinks; i++) {
		if (h->links[i].state == COOP_LINK_CONNECTED) return COOP_LINK_CONNECTED;
		connecting |= h->links[i].state == COOP_LINK_CONNECTING;
	}
	return connecting ? COOP_LINK_CONNECTING : COOP_LINK_DISCONNECTED;
}

int coop_link_count(const coop_host* h) { return h->linkOn ? h->nlinks : 0; }

int coop_link_slot_state(const coop_host* h, int slot) {
	return h->linkOn && slot >= 0 && slot < h->nlinks ? h->links[slot].state : COOP_LINK_OFF;
}

void coop_link_slot_name(const coop_host* h, int slot, char* name, size_t size) {
	const pair_t* p = NULL;
	if (h->linkOn && slot >= 0 && slot < h->nlinks) {
		p = pair_with((coop_host*) h, h->links[slot].peer);
	}
	if (!p) {
		if (size) name[0] = 0;
		return;
	}
	name_utf8(p->partnerSave.name, name, size);
}

void coop_link_partner(const coop_host* h, char* name, size_t size) {
	if (!size) return;
	name[0] = 0;
	for (int i = 0; h->linkOn && i < h->nlinks; i++) {
		char one[64];
		coop_link_slot_name(h, i, one, sizeof one);
		if (!one[0]) continue;
		size_t used = strlen(name);
		snprintf(name + used, size - used, "%s%s", used ? ", " : "", one);
	}
}

void coop_link_set_focus(coop_host* h, int slot) {
	if (slot >= 0 && slot < COOP_GROUP_MAX) h->focus = slot;
}

int coop_link_focus(const coop_host* h) { return h->focus; }

bool coop_link_send_presence(coop_host* h, const uint8_t* bytes, size_t n) {
	bool any = false;
	for (int i = 0; h->linkOn && i < h->nlinks; i++) {
		if (h->links[i].state == COOP_LINK_CONNECTED) {
			any |= send_to(h, h->links[i].peer, COOP_PRESENCE_TYPE, bytes, n);
		}
	}
	return any;
}

bool coop_link_send(coop_host* h, int type, const uint8_t* bytes, size_t n) {
	if (type < COOP_BATTLE_FIRST_TYPE || type > COOP_BATTLE_LAST_TYPE || !h->linkOn || h->focus >= h->nlinks) {
		return false;
	}
	link_t* l = &h->links[h->focus];
	if (!l->helloOk || l->state != COOP_LINK_CONNECTED) {
		return false;
	}
	return send_to(h, l->peer, type, bytes, n);
}

static void link_drop(coop_host* h, int li, int64_t now) {
	link_t* l = &h->links[li];
	l->live = l->helloOk = false;
	l->state = COOP_LINK_DISCONNECTED;
	l->retryAt = now + backoff_next(l);
}

static void link_connected(coop_host* h, int li, int64_t now) {
	link_t* l = &h->links[li];
	l->live = true;
	l->helloOk = false;
	l->helloDeadline = now + HELLO_TIMEOUT_MS;
	send_hello(h, l->peer);
}

/* This game's group as COOP_MSG_GROUP has it: the save's partners (not the one it goes to). */
static void send_group(coop_host* h, const uint8_t to[32]) {
	coop_member m[COOP_GROUP_MAX];
	int n = 0;
	for (int i = 0; i < h->npairs && n < COOP_GROUP_MAX; i++) {
		pair_t* p = &h->pairs[i];
		if (!coop_save_equal(&p->own, &h->save) || key_eq(p->partner, to)) continue;
		memset(&m[n], 0, sizeof m[n]);
		memcpy(m[n].peer, p->partner, 32);
		m[n].save = p->partnerSave;
		m[n].female = p->female;
		snprintf(m[n].ticket, sizeof m[n].ticket, "%s", p->ticket);
		n++;
	}
	uint8_t buf[COOP_GROUP_BYTES];
	size_t len = coop_group_encode(m, n, buf);
	send_to(h, to, COOP_MSG_GROUP, buf, len);
}

static void send_group_all(coop_host* h) {
	for (int i = 0; h->linkOn && i < h->nlinks; i++) {
		if (h->links[i].helloOk) send_group(h, h->links[i].peer);
	}
}

/* A partner's group: its other partners become this save's too (it vouches for them), up to COOP_GROUP_MAX. */
static void group_received(coop_host* h, const uint8_t* b, size_t n, int64_t now) {
	coop_member m[COOP_GROUP_MAX];
	int count;
	if (!coop_group_decode(b, n, m, &count)) {
		return;
	}
	bool added = false;
	for (int i = 0; i < count; i++) {
		if (key_eq(m[i].peer, h->pub) || coop_save_equal(&m[i].save, &h->save) || pair_with(h, m[i].peer) ||
		    pairs_of_save(h) >= COOP_GROUP_MAX || h->npairs >= MAX_PAIRS) {
			continue;
		}
		pair_t* p = &h->pairs[h->npairs++];
		memset(p, 0, sizeof *p);
		p->own = h->save;
		p->partnerSave = m[i].save;
		memcpy(p->partner, m[i].peer, 32);
		p->female = m[i].female;
		set_ticket(p->ticket, m[i].ticket);
		p->pairedAt = (long long) now;
		added = true;
		link_add(h, m[i].peer, now);
	}
	if (added) {
		pairs_save(h);
		send_group_all(h);
	}
}

/* Removes the game's save's pair with [peer] (it left the group). */
static void pair_drop_peer(coop_host* h, const uint8_t peer[32]) {
	for (int i = 0; i < h->npairs; i++) {
		if (coop_save_equal(&h->pairs[i].own, &h->save) && key_eq(h->pairs[i].partner, peer)) {
			memmove(&h->pairs[i], &h->pairs[i + 1], sizeof h->pairs[0] * (size_t) (h->npairs - i - 1));
			h->npairs--;
			pairs_save(h);
			return;
		}
	}
}

static void link_remove(coop_host* h, int li) {
	memmove(&h->links[li], &h->links[li + 1], sizeof h->links[0] * (size_t) (h->nlinks - li - 1));
	h->nlinks--;
	if (h->focus >= h->nlinks) h->focus = 0;
	update_policy(h);
}

static void link_frame(coop_host* h, int li, const uint8_t* b, size_t n, int64_t now) {
	link_t* l = &h->links[li];
	pair_t* p = pair_with(h, l->peer);
	if (!p) {
		return;
	}
	const uint8_t* payload;
	size_t len;
	int type = coop_message_decode(b, n, &payload, &len);
	if (type == COOP_MSG_HELLO) {
		coop_hello hello;
		if (!coop_hello_decode(payload, len, &hello)) {
			return;
		}
		if (hello.protocol != COOP_PROTOCOL || !coop_rom_accepted(hello.romSha1) || memcmp(hello.romSha1, h->rom, 20) ||
		    !coop_save_equal(&hello.save, &p->partnerSave)) {
			disconnect_peer(h, l->peer, COOP_CLOSED);
			link_drop(h, li, now);
			return;
		}
		// The partner's first HELLO is answered with ours once more: it may have missed the one sent on connecting
		// (it arrives while that side is still finishing the pairing). Only the first: two answers never ping-pong.
		bool first = !l->helloOk;
		l->helloOk = true;
		l->state = COOP_LINK_CONNECTED;
		l->backoff = 0;
		if (first) {
			send_hello(h, l->peer);
			send_group(h, l->peer);
		}
		if (hello.ticket[0] && strcmp(hello.ticket, p->ticket)) {
			set_ticket(p->ticket, hello.ticket);
			pairs_save(h);
		}
	} else if (type == COOP_MSG_BYE) {
		disconnect_peer(h, l->peer, COOP_CLOSED);
		link_drop(h, li, now);
	} else if (type == COOP_MSG_GROUP && l->helloOk) {
		group_received(h, payload, len, now);
	} else if (type == COOP_MSG_LEAVE && l->helloOk) {
		uint8_t peer[32];
		memcpy(peer, l->peer, 32);
		disconnect_peer(h, peer, COOP_CLOSED);
		link_remove(h, li);
		pair_drop_peer(h, peer);
	} else if (type >= COOP_FIRST_APP_TYPE && l->helloOk) {
		if (type == COOP_PRESENCE_TYPE) {
			if (h->io.presence_from) {
				h->io.presence_from(h->io.ctx, li, payload, len);
			} else if (h->io.presence && li == 0) {
				h->io.presence(h->io.ctx, payload, len);
			}
		} else if (type >= COOP_BATTLE_FIRST_TYPE && type <= COOP_BATTLE_LAST_TYPE && h->io.message && li == h->focus) {
			h->io.message(h->io.ctx, type, payload, len);
		}
	}
}

static void link_tick(coop_host* h, int64_t now) {
	for (int i = 0; h->linkOn && i < h->nlinks; i++) {
		link_t* l = &h->links[i];
		if (l->live && !l->helloOk && now >= l->helloDeadline) {
			disconnect_peer(h, l->peer, COOP_TIMEOUT);
			link_drop(h, i, now);
			continue;
		}
		if (!l->live && !dial_busy(h, l->peer) && now >= l->retryAt) {
			l->state = l->state == COOP_LINK_CONNECTED ? COOP_LINK_DISCONNECTED : l->state;
			link_dial(h, i, now);
		}
	}
}

/* ---- dispatch: the pairing's peers to the pairing, the links' to their link ---- */

static bool pairing_peer(coop_host* h, const uint8_t peer[32]) {
	return pairing_active(h) && ((h->havePeer && key_eq(peer, h->peer)) || candidate_of(h, peer) >= 0);
}

static void on_connected(coop_host* h, const uint8_t peer[32], bool pending, int64_t now) {
	int li = h->linkOn ? link_of(h, peer) : -1;
	if (li >= 0 && !pending) {
		link_connected(h, li, now);
	} else if (pairing_active(h)) {
		pairing_connected(h, peer, pending, now);
	} else {
		disconnect_peer(h, peer, COOP_NOT_ALLOWED);
	}
}

static void on_frame(coop_host* h, const uint8_t peer[32], const uint8_t* b, size_t n, int64_t now) {
	if (pairing_peer(h, peer)) {
		pairing_frame(h, peer, b, n);
		return;
	}
	int li = h->linkOn ? link_of(h, peer) : -1;
	if (li >= 0) {
		link_frame(h, li, b, n, now);
	}
}

static void on_disconnected(coop_host* h, const uint8_t peer[32], int code, int64_t now) {
	if (code == COOP_DUPLICATE) {
		return;
	}
	if (pairing_active(h)) {
		int ci = candidate_of(h, peer);
		if (ci >= 0) h->candidates[ci].used = false;
		if (h->havePeer && key_eq(peer, h->peer) &&
		    (h->step == COOP_PAIR_CONFIRM || h->step == COOP_PAIR_WAITING || (h->joining && ci >= 0))) {
			pair_fail(h, fail_for(code));
		}
	}
	int li = h->linkOn ? link_of(h, peer) : -1;
	if (li >= 0) {
		link_drop(h, li, now);
	}
}

static void on_dial_failed(coop_host* h, const uint8_t peer[32], int code, int64_t now) {
	if (pairing_active(h) && h->joining && h->step == COOP_PAIR_CONNECTING && key_eq(peer, h->joinPeer)) {
		pair_fail(h, fail_for(code));
	}
	int li = h->linkOn ? link_of(h, peer) : -1;
	if (li >= 0 && !h->links[li].live) {
		link_drop(h, li, now);
	}
}

/* ---- the host ---- */

coop_host* coop_host_new(const uint8_t secret[32], const char* pairsPath, const char* appVersion, coop_io io) {
	coop_host* h = calloc(1, sizeof *h);
	if (!h) {
		return NULL;
	}
	memcpy(h->secret, secret, 32);
	coop_x25519_public(secret, h->pub);
	h->io = io;
	snprintf(h->pairsPath, sizeof h->pairsPath, "%s", pairsPath ? pairsPath : "");
	snprintf(h->appVersion, sizeof h->appVersion, "%s", appVersion && *appVersion ? appVersion : "capsule");
	pairs_load(h);
	return h;
}

void coop_host_free(coop_host* h) {
	if (!h) {
		return;
	}
	coop_link_stop(h);
	for (int i = 0; i < MAX_CONNS; i++) {
		if (h->conns[i].used) {
			coop_channel_close(&h->conns[i].ch, COOP_CLOSED);
			free_conn(h, &h->conns[i], true);
		}
	}
	coop_wipe(h->secret, 32);
	free(h);
}

void coop_host_peer_hex(const coop_host* h, char out[65]) { coop_peer_hex(h->pub, out); }

void coop_host_lan_name(const coop_host* h, char out[18]) {
	char hex[65];
	coop_peer_hex(h->pub, hex);
	snprintf(out, 18, "pdco-%.12s", hex);
}

void coop_host_lan_user_data(const coop_host* h, char* out, size_t size) {
	if (h->pairOpened && h->haveGame && h->step == COOP_PAIR_INVITING) {
		coop_lan_user_data(&h->save, out, size);
	} else if (size) {
		out[0] = 0;
	}
}

void coop_host_set_relay(coop_host* h, bool on) { h->relay = on; }

void coop_host_set_addresses(coop_host* h, const coop_address* a, int count) {
	h->naddr = count < 0 ? 0 : count > 4 ? 4 : count;
	memcpy(h->addrs, a, sizeof *a * (size_t) h->naddr);
}

void coop_host_ticket(const coop_host* h, char* out, size_t size) {
	coop_ticket t;
	memset(&t, 0, sizeof t);
	memcpy(t.peer, h->pub, 32);
	t.count = h->naddr;
	memcpy(t.addresses, h->addrs, sizeof h->addrs);
	coop_ticket_encode(&t, out, size);
}

bool coop_host_set_game_id(coop_host* h, const uint8_t romSha1[20], const coop_save_id* save, bool female) {
	h->haveGame = false;
	if (!coop_rom_accepted(romSha1) || save->name[0] == 0xFF || save->name[0] == 0) {
		return false;
	}
	memcpy(h->rom, romSha1, 20);
	h->save = *save;
	h->female = female;
	h->haveGame = true;
	return true;
}

/* A HeartGold / SoulSilver save (512 KB: two partitions, the general block's newer copy; hg-engine's and Origin's longer): the
 * trainer's name in the GBA's charset (what the pairing shows and tells saves apart by), the IDs and the gender. */
static uint8_t gen4_char(unsigned c) {
	if (c >= 0x121 && c <= 0x12A) return (uint8_t) (0xA1 + c - 0x121); /* 0-9 */
	if (c >= 0x12B && c <= 0x144) return (uint8_t) (0xBB + c - 0x12B); /* A-Z */
	if (c >= 0x145 && c <= 0x15E) return (uint8_t) (0xD5 + c - 0x145); /* a-z */
	if (c == 0x1DE) return 0x00;                                       /* space */
	return 0xAC;                                                       /* ? */
}

static bool gen4_trainer(const uint8_t* d, size_t len, uint8_t name[8], uint32_t* id, bool* female) {
	static const uint32_t SIZES[] = {0xF628, 0xFFA0, 0xF7CC}; /* HeartGold / SoulSilver, hg-engine, Origin HeartGold */
	const size_t part = 0x40000;
	if (len < 2 * part) return false;
	for (size_t i = 0; i < sizeof SIZES / sizeof SIZES[0]; i++) {
		uint32_t size = SIZES[i];
		size_t best = (size_t) -1;
		uint32_t bestCount = 0;
		for (size_t p = 0; p < 2 * part; p += part) {
			const uint8_t* f = d + p + size - 0x10;
			if ((uint32_t) (f[4] | f[5] << 8 | f[6] << 16 | (uint32_t) f[7] << 24) != size) continue;
			const uint8_t* c = f; /* the save counter (the footer: counter, size, magic, crc) */
			uint32_t count = (uint32_t) (c[0] | c[1] << 8 | c[2] << 16 | (uint32_t) c[3] << 24);
			if (count == 0xFFFFFFFFu) continue;
			if (best == (size_t) -1 || count > bestCount) best = p, bestCount = count;
		}
		if (best == (size_t) -1) continue;
		const uint8_t* t = d + best + 0x64;
		memset(name, 0xFF, 8);
		for (int k = 0; k < 7; k++) {
			unsigned c = (unsigned) (t[2 * k] | t[2 * k + 1] << 8);
			if (c == 0xFFFF) break;
			name[k] = gen4_char(c);
		}
		*id = (uint32_t) (t[0x10] | t[0x11] << 8 | t[0x12] << 16 | (uint32_t) t[0x13] << 24);
		*female = t[0x18] == 1;
		return name[0] != 0xFF;
	}
	return false;
}

bool coop_host_set_game(coop_host* h, const uint8_t romSha1[20], const uint8_t* save, size_t len) {
	h->haveGame = false;
	if (!coop_rom_accepted(romSha1) || !save) {
		return false;
	}
	int err = 0;
	uint8_t name[8];
	bool female;
	uint32_t id;
	PKSave* s = len == 0x80000 ? NULL : pk_save_open(save, len, &err);
	if (s) {
		pk_save_trainer_raw(s, name, &female);
		id = pk_save_trainer_id(s);
		pk_save_free(s);
	} else if (!gen4_trainer(save, len, name, &id, &female)) {
		return false;
	}
	if (name[0] == 0xFF || name[0] == 0) {
		return false;
	}
	memcpy(h->rom, romSha1, 20);
	memcpy(h->save.name, name, 8);
	h->save.trainerId = (uint16_t) (id & 0xFFFF);
	h->save.secretId = (uint16_t) (id >> 16);
	h->female = female;
	h->haveGame = true;
	return true;
}

void coop_host_lan_seen(coop_host* h, const char* keyHex, const char* userData, const coop_address* address) {
	uint8_t peer[32];
	if (!coop_peer_parse(keyHex, peer) || key_eq(peer, h->pub)) {
		return;
	}
	lan_t* l = NULL;
	for (int i = 0; i < h->nlan; i++) {
		if (key_eq(h->lan[i].peer, peer)) l = &h->lan[i];
	}
	if (!l) {
		if (h->nlan == MAX_LAN) return;
		l = &h->lan[h->nlan++];
		memset(l, 0, sizeof *l);
		memcpy(l->peer, peer, 32);
	}
	snprintf(l->userData, sizeof l->userData, "%s", userData ? userData : "");
	if (address) {
		l->addr = *address;
		l->hasAddr = true;
	}
	// A partner just showed up: dial now rather than at the next retry.
	int li = h->linkOn ? link_of(h, peer) : -1;
	if (li >= 0 && !h->links[li].live) {
		h->links[li].retryAt = 0;
	}
}

void coop_host_lan_lost(coop_host* h, const char* keyHex) {
	uint8_t peer[32];
	if (!coop_peer_parse(keyHex, peer)) {
		return;
	}
	for (int i = 0; i < h->nlan; i++) {
		if (key_eq(h->lan[i].peer, peer)) {
			h->lan[i] = h->lan[--h->nlan];
			return;
		}
	}
}

void coop_host_tick(coop_host* h, int64_t now) {
	sNow = now;
	for (int i = 0; i < MAX_CONNS; i++) {
		conn_t* c = &h->conns[i];
		if (!c->used) continue;
		if (c->registered && c->pending && now - c->pendingSince >= PENDING_MS) {
			uint8_t peer[32];
			memcpy(peer, c->ch.remote, 32);
			coop_channel_close(&c->ch, COOP_PENDING_EXPIRED);
			free_conn(h, c, true);
			on_disconnected(h, peer, COOP_PENDING_EXPIRED, now);
			continue;
		}
		if (c->tcpUp) {
			coop_channel_tick(&c->ch, now); // may free c through ch_closed
		} else if (c->outgoing && now - c->ch.startedAt >= 10000) {
			conn_ended(h, c, COOP_TIMEOUT, true); // a dial that never connected
		}
	}
	pairing_tick(h, now);
	link_tick(h, now);
}

/* ---- the pairs kept ---- */

int coop_pairs_count(const coop_host* h) { return h->npairs; }

void coop_pairs_get(const coop_host* h, int i, char* name, size_t size, bool* current) {
	if (i < 0 || i >= h->npairs) {
		if (size) name[0] = 0;
		*current = false;
		return;
	}
	name_utf8(h->pairs[i].partnerSave.name, name, size);
	*current = h->haveGame && coop_save_equal(&h->pairs[i].own, &h->save);
}

/* Leaving a group: every pair of that save goes (the group's other members would give a single one back), and the members
 * linked now are told (they drop this one). */
void coop_pairs_remove(coop_host* h, int i) {
	if (i < 0 || i >= h->npairs) {
		return;
	}
	coop_save_id own = h->pairs[i].own;
	if (h->haveGame && coop_save_equal(&own, &h->save) && h->linkOn) {
		for (int k = 0; k < h->nlinks; k++) {
			if (h->links[k].helloOk) send_to(h, h->links[k].peer, COOP_MSG_LEAVE, NULL, 0);
		}
		coop_link_stop(h);
	}
	for (int k = h->npairs - 1; k >= 0; k--) {
		if (coop_save_equal(&h->pairs[k].own, &own)) {
			memmove(&h->pairs[k], &h->pairs[k + 1], sizeof h->pairs[0] * (size_t) (h->npairs - k - 1));
			h->npairs--;
		}
	}
	pairs_save(h);
}

bool coop_pairs_has_current(const coop_host* h) { return h->haveGame && pair_for_save(h, &h->save) >= 0; }

int coop_pairs_current_count(const coop_host* h) { return pairs_of_save(h); }

bool coop_pairs_current_has(const coop_host* h, const char* keyHex) {
	uint8_t peer[32];
	return h->haveGame && coop_peer_parse(keyHex, peer) && pair_with((coop_host*) h, peer) != NULL;
}
