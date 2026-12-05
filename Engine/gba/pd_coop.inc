/* Co-op presence in the libretro core (Capsule's iPhone / PC builds; the app's is CoopPresence.kt): the two players see
 * each other's hero on the map. Included by pd_libretro.c (its `core`, `romData` and field state), mGBA only.
 *
 * The frontend owns the connection and calls, on the thread that runs the frames:
 *   retro_pd_coop_frame(now, out)      after each retro_run: 1 = `out` holds an update (PD_COOP_PRESENCE_SIZE bytes) to send
 *   retro_pd_coop_receive(msg, n, now) an update the partner sent
 *   retro_pd_coop_stop()               the link is gone: nothing drawn, nothing kept
 *   retro_pd_coop_available()          1 = the loaded game can (Emerald, FireRed / LeafGreen, any Western language, its
 *                                      heroes found)
 * A group of up to 4 players: the partners are slots 0..PD_COOP_SLOTS-1 (retro_pd_coop_receive_slot; plain receive is
 * slot 0), each drawn on the map. The joined battles and the trades go with one of them at a time, the focus
 * (retro_pd_coop_focus): the nearest one on this map, changed only while no battle or trade is under way; the frontend
 * carries the battle messages to and from that partner only.
 * Followers: every few seconds (and when it changes) one of the presence's sends is the player's follower instead (20
 * bytes too, version 2: u8 2, u8 0, u16 its key - national number, female << 12, shiny << 13 - 0 = none shown; an older
 * app drops it whole as an unknown version). A partner's is drawn trailing them, from this player's own FOLLOWER cart.
 * Looks (Unbound: its players choose their hair and skin, their sprite's palette): with the follower, the player's own
 * colours, in two halves (version 3: u8 3, u8 half 0 / 1, u8 its set's number, 16 bytes = 8 colours, 1 byte 0); a
 * partner's drawn in them once both halves of one set came.
 * `now` is the device's monotonic clock in ms (only differences count; 32 bits wrap).
 *
 * The wire format is the app's (companion/data/coop/Presence.kt's PresenceCodec, 20 bytes, little endian): u8 version 1,
 * u8 flags (bit 0 valid, bit 1 female), u8 map group, u8 map num, u16 fineX, u16 fineY, u8 facing (1 S / 2 N / 3 W / 4 E),
 * u8 mode (0 walk / 1 run / 2 Mach / 3 Acro / 4 surf), u8 step, u8 look id (0..8; this core sends 0 and draws the
 * partner's own Brendan / May whatever look they wear), u32 time ms, u32 reserved 0. Anything out of range is dropped
 * whole. The smoother is PresenceSmoother.kt's, line for line; the art PartnerArt.kt's plain hero (42 frames of 32x32
 * 4bpp: walking, running, Mach and Acro Bike 9 each, surfing 3, the surf blob 3, then the palette), found in this ROM by
 * its bytes (a probe, then the CRC: the same in every language). GPL-3.0, see ../NOTICE. */

#ifndef PD_ARMGBA

#ifndef RETRO_API
#define RETRO_API
#endif

#define PD_COOP_PRESENCE_SIZE 20
#define PD_COOP_SEND_MS 100u
#define PD_COOP_DELAY_MS 150
#define PD_COOP_STALE_MS 3000
#define PD_COOP_RING 64
#define PD_COOP_OFFSETS 64
#define PD_COOP_MAX_LERP 48
#define PD_COOP_MAX_FINE 32767
#define PD_COOP_MAX_LOOK 8
#define PD_COOP_SLOTS 3

struct coop_update {
  uint32_t t;
  bool valid, female;
  int group, num, fx, fy, facing, mode, step, look;
};

/* ---- the codec (PresenceCodec) ---- */

static bool coop_in_range(const struct coop_update *u) {
  return u->group >= 0 && u->group <= 255 && u->num >= 0 && u->num <= 255 && u->fx >= 0 && u->fx <= PD_COOP_MAX_FINE &&
         u->fy >= 0 && u->fy <= PD_COOP_MAX_FINE && u->facing >= 1 && u->facing <= 4 && u->mode >= 0 && u->mode <= 4 &&
         u->step >= 0 && u->step <= 255 && u->look >= 0 && u->look <= PD_COOP_MAX_LOOK;
}

static void coop_encode(const struct coop_update *u, uint8_t *b) {
  memset(b, 0, PD_COOP_PRESENCE_SIZE);
  b[0] = 1;
  b[1] = (uint8_t)((u->valid ? 1 : 0) | (u->female ? 2 : 0));
  b[2] = (uint8_t)u->group;
  b[3] = (uint8_t)u->num;
  b[4] = (uint8_t)u->fx;
  b[5] = (uint8_t)(u->fx >> 8);
  b[6] = (uint8_t)u->fy;
  b[7] = (uint8_t)(u->fy >> 8);
  b[8] = (uint8_t)u->facing;
  b[9] = (uint8_t)u->mode;
  b[10] = (uint8_t)u->step;
  b[11] = (uint8_t)u->look;
  b[12] = (uint8_t)u->t;
  b[13] = (uint8_t)(u->t >> 8);
  b[14] = (uint8_t)(u->t >> 16);
  b[15] = (uint8_t)(u->t >> 24);
}

static bool coop_decode(const uint8_t *b, size_t n, struct coop_update *u) {
  if (n != PD_COOP_PRESENCE_SIZE || b[0] != 1 || (b[1] & ~3u) || b[16] | b[17] | b[18] | b[19])
    return false;
  u->valid = b[1] & 1;
  u->female = (b[1] & 2) != 0;
  u->group = b[2];
  u->num = b[3];
  u->fx = b[4] | b[5] << 8;
  u->fy = b[6] | b[7] << 8;
  u->facing = b[8];
  u->mode = b[9];
  u->step = b[10];
  u->look = b[11];
  u->t = (uint32_t)b[12] | (uint32_t)b[13] << 8 | (uint32_t)b[14] << 16 | (uint32_t)b[15] << 24;
  return coop_in_range(u);
}

/* ---- the smoother (PresenceSmoother) ---- */

struct coop_entry {
  struct coop_update u;
  uint32_t arrived;
};

struct coop_sm {
  struct coop_entry buf[PD_COOP_RING];
  int n;
  int32_t offsets[PD_COOP_OFFSETS];
  int offCount, offNext;
  uint32_t lastT, lastNow;
  bool hasLastT;
};
static struct coop_sm sms[PD_COOP_SLOTS];

/* The partners' followers: each one's key (its last message), the frames built for it, and its trail (the tile the
 * partner stands on, and the one it came from: the follower walks into the tile the partner leaves). */
#define PD_COOP_FOLLOW_SEND_MS 3000u
#define PD_COOP_FOLLOW_STALE_MS 10000
static int coop_follower_key(void);
static bool coop_follower_frames(int key, uint8_t frames[3072], uint8_t pal[32]);
/* Looks (Unbound): the colours each partner sent (both halves of one set), and the art built with them. */
static struct coop_look {
  uint8_t pal[32], parts, seq;
  bool have;
  int builtFor; // the gender the art below was built for, -1 none
  uint8_t art[PK_PARTNER_ART_BYTES];
} looks[PD_COOP_SLOTS];
static bool coop_looks(void);

static struct coop_comp {
  int key, builtKey;
  uint32_t heard;
  bool built, have, fhave, tracking;
  int map, tx, ty, ftx, fty, facing;
} comps[PD_COOP_SLOTS];
static int coopFocus; // the partner the battles and trades go with

static inline int32_t coop_diff(uint32_t a, uint32_t b) { return (int32_t)(a - b); }

static void sm_reset1(struct coop_sm *s) {
  s->n = 0;
  s->offCount = s->offNext = 0;
  s->hasLastT = false;
}

static void sm_reset(void) {
  for (int i = 0; i < PD_COOP_SLOTS; i++)
    sm_reset1(&sms[i]);
}

static void sm_drop_front(struct coop_sm *s, int k) {
  if (k <= 0)
    return;
  memmove(s->buf, s->buf + k, sizeof(s->buf[0]) * (size_t)(s->n - k));
  s->n -= k;
}

#define sm (*s)
static void sm_push(struct coop_sm *s, const struct coop_update *u, uint32_t arrived) {
  // A sender silent past the stale time may come back on a restarted clock: start over rather than drop it forever.
  if (sm.n && coop_diff(arrived, sm.buf[sm.n - 1].arrived) > PD_COOP_STALE_MS)
    sm_reset1(s);
  sm.offsets[sm.offNext] = coop_diff(arrived, u->t);
  sm.offNext = (sm.offNext + 1) % PD_COOP_OFFSETS;
  if (sm.offCount < PD_COOP_OFFSETS)
    sm.offCount++;
  if (sm.n && coop_diff(u->t, sm.buf[sm.n - 1].u.t) <= 0)
    return; // late or a duplicate
  if (sm.n == PD_COOP_RING)
    sm_drop_front(s, 1);
  sm.buf[sm.n].u = *u;
  sm.buf[sm.n].arrived = arrived;
  sm.n++;
}

struct coop_place {
  int fx, fy, frame, hflip, blob, bob;
  bool female;
};

static int coop_dir(int facing) { return facing == 2 ? 1 : (facing == 3 || facing == 4) ? 2 : 0; }

static bool coop_snaps(const struct coop_update *a, const struct coop_update *b) {
  int dx = abs(b->fx - a->fx), dy = abs(b->fy - a->fy);
  return a->valid != b->valid || a->group != b->group || a->num != b->num || (dx > dy ? dx : dy) > PD_COOP_MAX_LERP;
}

static bool coop_first_half(int dx, int dy, int x, int y) {
  if (dx > 0)
    return x % 16 >= 1 && x % 16 <= 8;
  if (dx < 0)
    return x % 16 >= 8;
  if (dy > 0)
    return y % 16 >= 1 && y % 16 <= 8;
  if (dy < 0)
    return y % 16 >= 8;
  return false;
}

static bool sm_at(struct coop_sm *s, uint32_t now, int group, int num, struct coop_place *out) {
  if (!sm.n)
    return false;
  struct coop_entry *newest = &sm.buf[sm.n - 1];
  if (coop_diff(now, newest->arrived) > PD_COOP_STALE_MS)
    return false;
  int32_t minOff = sm.offsets[0];
  for (int i = 1; i < sm.offCount; i++)
    if (sm.offsets[i] < minOff)
      minOff = sm.offsets[i];
  uint32_t target = now - (uint32_t)minOff - PD_COOP_DELAY_MS, t = target;
  if (sm.hasLastT) {
    // Never backwards; behind the target it runs at 2x until it rejoins it; past the newest update it holds there.
    int32_t dt = coop_diff(now, sm.lastNow);
    if (dt < 0)
      dt = 0;
    int32_t ahead = coop_diff(target, sm.lastT);
    t = ahead > 0 ? sm.lastT + (uint32_t)(2 * dt < ahead ? 2 * dt : ahead) : sm.lastT;
  }
  if (coop_diff(t, newest->u.t) > 0)
    t = newest->u.t;
  sm.lastT = t;
  sm.lastNow = now;
  sm.hasLastT = true;

  int bi = -1;
  for (int i = 0; i < sm.n; i++)
    if (coop_diff(sm.buf[i].u.t, t) >= 0) {
      bi = i;
      break;
    }
  struct coop_update shown;
  int x, y, dx = 0, dy = 0;
  if (bi < 0) {
    shown = newest->u;
  } else if (bi == 0) {
    shown = sm.buf[0].u;
  } else {
    struct coop_update a = sm.buf[bi - 1].u, b = sm.buf[bi].u;
    if (coop_snaps(&a, &b)) {
      shown = coop_diff(b.t, t) == 0 ? b : a;
    } else {
      int64_t span = coop_diff(b.t, a.t), into = coop_diff(t, a.t);
      dx = b.fx - a.fx;
      dy = b.fy - a.fy;
      shown = b;
      shown.fx = a.fx + (int)(dx * into / span);
      shown.fy = a.fy + (int)(dy * into / span);
    }
  }
  x = shown.fx;
  y = shown.fy;
  // Nothing behind the segment being shown is needed again.
  sm_drop_front(s, bi < 0 ? sm.n - 1 : (bi - 1 > 0 ? bi - 1 : 0));
  if (!shown.valid || shown.group != group || shown.num != num)
    return false;
  bool stepping = coop_first_half(dx, dy, x, y);
  int d = coop_dir(shown.facing);
  out->fx = x;
  out->fy = y;
  if (shown.mode == 4)
    out->frame = 36 + d;
  else
    out->frame = stepping ? shown.mode * 9 + 3 + d * 2 + (shown.step & 1) : shown.mode * 9 + d;
  out->hflip = shown.facing == 4;
  out->blob = shown.mode == 4 ? 39 + d : -1;
  static const int bob[4] = {0, 1, 2, 1};
  out->bob = shown.mode == 4 ? bob[(now / 266u) % 4] : 0;
  out->female = shown.female;
  return true;
}

#undef sm

/** Where partner [s] last said it stood (its newest update, not stale): false when not known. */
static bool sm_last(const struct coop_sm *s, uint32_t now, struct coop_update *u) {
  if (!s->n || coop_diff(now, s->buf[s->n - 1].arrived) > PD_COOP_STALE_MS || !s->buf[s->n - 1].u.valid)
    return false;
  *u = s->buf[s->n - 1].u;
  return true;
}

/* ---- the art (PartnerArt, the plain hero) ---- */

struct coop_blob {
  int size;
  uint32_t crc;
  int probeAt;
  uint8_t probe[16];
};

// Found in French Emerald (BPEF), the same bytes as English Emerald's (PlayerLookSigsGen's CRCs, CoopEmeraldGen's blob).
enum { CB_WALK, CB_RUN, CB_MACH, CB_ACRO, CB_SURF, CB_PAL, CB_COUNT };
static const struct coop_blob COOP_HERO[2][CB_COUNT] = {
    {
        {2304, 0x33EBBAD2u, 120, {0x9E, 0x99, 0x05, 0x00, 0xAA, 0xA9, 0x0F, 0x00, 0x00, 0xBF, 0x9B, 0xAE, 0x00, 0x5F, 0xAB, 0xEE}},
        {2304, 0x3A96F52Cu, 132, {0x00, 0xBF, 0x9A, 0xAA, 0x00, 0xBF, 0x9B, 0xAE, 0x40, 0x83, 0xAB, 0xEE, 0x40, 0x43, 0x11, 0x12}},
        {4608, 0x61D3FA2Cu, 288, {0x00, 0xBF, 0x9B, 0xAE, 0x40, 0x83, 0xAB, 0xEE, 0x40, 0x43, 0x11, 0x12, 0xF0, 0x34, 0x23, 0x28}},
        {13824, 0xD1A80D66u, 288, {0x00, 0xBF, 0x9B, 0xAE, 0x40, 0x83, 0xAB, 0xEE, 0x40, 0x43, 0x11, 0x12, 0xF0, 0x34, 0x23, 0x28}},
        {3072, 0xBCED7063u, 292, {0x00, 0xBF, 0x9B, 0xAA, 0x00, 0xBF, 0x9B, 0xAE, 0x40, 0xF3, 0xBB, 0xEE, 0x40, 0x43, 0x11, 0x12}},
        {32, 0x9975D62Au, 0, {0x0E, 0x53, 0x5F, 0x5B, 0x1F, 0x4B, 0x5B, 0x3A, 0x0F, 0x21, 0x27, 0x3D, 0xE5, 0x30, 0xA3, 0x28}},
    },
    {
        {2304, 0x6C9CB88Bu, 116, {0xAA, 0x85, 0x8B, 0x00, 0xE9, 0x9E, 0x08, 0x00, 0xEE, 0x89, 0xF4, 0x00, 0x00, 0x7F, 0x47, 0x48}},
        {2304, 0x39586DEFu, 124, {0xAA, 0x9E, 0x08, 0x00, 0x00, 0x4F, 0xA9, 0xAA, 0x00, 0x7F, 0x97, 0xEE, 0xF0, 0x27, 0x47, 0x48}},
        {4608, 0x9FEF69EDu, 284, {0x00, 0x00, 0x00, 0x00, 0xF0, 0x27, 0x47, 0x48, 0xF0, 0x74, 0x88, 0x72, 0x80, 0x84, 0x18, 0x41}},
        {13824, 0x6428FEA5u, 284, {0x00, 0x00, 0x00, 0x00, 0xF0, 0x27, 0x47, 0x48, 0xF0, 0x74, 0x88, 0x72, 0x80, 0x84, 0x18, 0x41}},
        {3072, 0x2010E029u, 288, {0x00, 0x4F, 0xA8, 0xAA, 0x00, 0x7F, 0xB7, 0xE9, 0xF0, 0x27, 0x47, 0x48, 0xF0, 0x74, 0x88, 0x72}},
        {32, 0x57800C55u, 0, {0x0E, 0x53, 0x7F, 0x67, 0x9B, 0x4A, 0x19, 0x3A, 0x6F, 0x29, 0x8C, 0x39, 0xE5, 0x20, 0xB4, 0x29}},
    },
};
static const struct coop_blob COOP_SURF_BLOB = {
    1536, 0xF2DF44CDu, 684, {0x00, 0x00, 0x00, 0xFF, 0x00, 0x60, 0x6F, 0x56, 0x60, 0xFF, 0x56, 0x55, 0xF6, 0x56, 0x55, 0x55}};

static uint32_t coop_crc32(const uint8_t *p, size_t n) {
  static uint32_t table[256];
  if (!table[1])
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
        c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
  uint32_t c = 0xFFFFFFFFu;
  while (n--)
    c = table[(c ^ *p++) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

/** Where [b] is in the ROM (its probe, then its CRC), or NULL. A plain search: memmem isn't in MinGW's C library. */
static const uint8_t *coop_find(const struct coop_blob *b) {
  if (!romData || romLen < 16)
    return NULL;
  const uint8_t *start = romData, *end = romData + romLen;
  for (const uint8_t *p = start; p + 16 <= end; p++) {
    p = memchr(p, b->probe[0], (size_t)(end - p - 15));
    if (!p)
      return NULL;
    if (memcmp(p, b->probe, 16))
      continue;
    const uint8_t *at = p - b->probeAt;
    if (at >= start && at + b->size <= end && coop_crc32(at, (size_t)b->size) == b->crc)
      return at;
  }
  return NULL;
}

/* FireRed / LeafGreen (any Western language, the same bytes): RED's and LEAF's sheets as pret/pokefirered has them - the
 * walking one (9 frames 16x32), the surfing-and-running one (surfing S / N / W, then the running nine), the bike (9 frames
 * 32x32) - their one palette (both heroes') and the surf blob (S, S, N, N, W, W). */
enum { CF_NORMAL, CF_SURF_RUN, CF_BIKE, CF_COUNT };
static const struct coop_blob COOP_FR_HERO[2][CF_COUNT] = {
    {
        {2304, 0x97E097A0u, 120, {0xBB, 0xBB, 0x08, 0x00, 0xBB, 0xBB, 0x8C, 0x00, 0x00, 0xCF, 0xBC, 0xBB, 0x00, 0xCF, 0xCC, 0x9C}},
        {3584, 0xF0F56B06u, 120, {0xBB, 0xBB, 0x08, 0x00, 0xBB, 0xBB, 0x8C, 0x00, 0x00, 0xCF, 0xBC, 0xBB, 0x00, 0xCF, 0xCC, 0x9C}},
        {4608, 0x6B1D97B2u, 284, {0x00, 0x00, 0x00, 0x00, 0x00, 0xCF, 0xCC, 0x9C, 0xF0, 0x81, 0xCA, 0xCA, 0xF0, 0xF3, 0x96, 0x99}},
    },
    {
        {2304, 0xB7EFD380u, 116, {0x99, 0xA9, 0x06, 0x00, 0x99, 0x99, 0x06, 0x00, 0x99, 0x99, 0x6A, 0x00, 0x60, 0xA9, 0x9A, 0xB9}},
        {3584, 0x56F35E89u, 116, {0x99, 0xA9, 0x06, 0x00, 0x99, 0x99, 0x06, 0x00, 0x99, 0x99, 0x6A, 0x00, 0x60, 0xA9, 0x9A, 0xB9}},
        {4608, 0xFD3EA998u, 280, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0xA9, 0xAC, 0xAC, 0xF0, 0xA6, 0xCA, 0xCC}},
    },
};
static const struct coop_blob COOP_FR_SURF_BLOB = {
    3072, 0xDDFE3A4Bu, 284, {0x00, 0x00, 0x00, 0xF9, 0x00, 0x00, 0xFF, 0x66, 0x00, 0x6F, 0x66, 0x77, 0xF0, 0x66, 0x76, 0x77}};
static const struct coop_blob COOP_FR_PAL = {
    32, 0x45DB95BEu, 0, {0xF0, 0x51, 0xF5, 0x21, 0x1F, 0x4B, 0x5B, 0x3A, 0x0F, 0x21, 0x08, 0x69, 0xE7, 0x3C, 0x8E, 0x62}};

/** FireRed / LeafGreen's game code (BPR? / BPG?, a Western language). */
static bool coop_kanto(void) {
  if (!romData || romLen < 0xB0)
    return false;
  const char *code = (const char *)romData + 0xAC;
  return (!memcmp(code, "BPR", 3) || !memcmp(code, "BPG", 3)) && code[3] && strchr("EFDIS", code[3]);
}

static uint8_t coopArt[2][PK_PARTNER_ART_BYTES];
static int coopArtState[2]; // 0 not tried, 1 built, -1 not in this ROM
static int coopShownArt[PD_COOP_SLOTS] = {-1, -1, -1}; // the gender whose art the native side holds, per partner

/** A 16x32 frame (2 x 4 tiles) centred in a 32x32 one (PlayerLook.widen). */
static void coop_widen(const uint8_t *f, uint8_t *out) {
  memset(out, 0, 512);
  for (int ty = 0; ty < 4; ty++)
    for (int tx = 0; tx < 2; tx++)
      memcpy(out + (ty * 4 + tx + 1) * 32, f + (ty * 2 + tx) * 32, 32);
}

/* PartnerArt's layout from FireRed's sheets: the bike in both bike places (FireRed has one), surfing widened. */
static bool coop_build_art_kanto(int female) {
  const uint8_t *part[CF_COUNT];
  for (int i = 0; i < CF_COUNT; i++)
    if (!(part[i] = coop_find(&COOP_FR_HERO[female][i])))
      return false;
  const uint8_t *blob = coop_find(&COOP_FR_SURF_BLOB), *pal = coop_find(&COOP_FR_PAL);
  if (!blob || !pal)
    return false;
  uint8_t *out = coopArt[female];
  int at = 0;
  for (int i = 0; i < 9; i++, at += 512)
    coop_widen(part[CF_NORMAL] + i * 256, out + at);
  for (int i = 0; i < 9; i++, at += 512)
    coop_widen(part[CF_SURF_RUN] + (3 + i) * 256, out + at);
  for (int s = 0; s < 2; s++)
    for (int i = 0; i < 9; i++, at += 512)
      memcpy(out + at, part[CF_BIKE] + i * 512, 512);
  for (int i = 0; i < 3; i++, at += 512)
    coop_widen(part[CF_SURF_RUN] + i * 256, out + at);
  for (int i = 0; i < 3; i++, at += 512)
    memcpy(out + at, blob + i * 2 * 512, 512);
  memcpy(out + at, pal, 32);
  coopArtState[female] = 1;
  return true;
}

/* Pokémon Unbound (v2.1.1.1, the French patch Capsule knows: its SHA-1 below, coop_wire.c's list): its own heroes, 32x32
 * frames, in FireRed's object event table (gObjectEventGraphicsInfoPointers, 0x0839FDB0): the walking sheet (the
 * walking nine, then the running nine) and the bike's (its first nine), the boy's entries 0 and 1, the girl's 7 and 8;
 * their palettes by tag (0x1100, 0x1110) in its own palette table (0x08EB9E9C, {data, tag}). No surf sheet of its own
 * found: surfing draws the standing frames, and no blob. */
static const char *COOP_UNBOUND_SHA1 = "b37ae6afc77fedb9a8df747f10e0f261ae9e0172";

static const uint8_t *coop_rom_at(uint32_t addr, uint32_t n) {
  if (addr < 0x08000000u || addr - 0x08000000u + n > romLen)
    return NULL;
  return romData + (addr - 0x08000000u);
}

static uint32_t coop_rom32(uint32_t addr) {
  const uint8_t *p = coop_rom_at(addr, 4);
  return p ? (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24) : 0;
}

/* Object event graphics [id]'s frame [i] (512 bytes: a 32x32 frame), or NULL. */
static const uint8_t *coop_unbound_frame(int id, int i) {
  uint32_t info = coop_rom32(0x0839FDB0u + (uint32_t)id * 4);
  const uint8_t *g = coop_rom_at(info, 0x24);
  if (!g || (g[6] | g[7] << 8) != 512 || (g[8] | g[9] << 8) != 32 || (g[10] | g[11] << 8) != 32)
    return NULL;
  uint32_t images = coop_rom32(info + 0x1C);
  const uint8_t *im = coop_rom_at(images + (uint32_t)i * 8, 8);
  if (!im || (im[4] | im[5] << 8) != 512)
    return NULL;
  return coop_rom_at(coop_rom32(images + (uint32_t)i * 8), 512);
}

static bool coop_build_art_unbound(int female) {
  const uint8_t *pal = NULL;
  uint16_t tag = female ? 0x1110 : 0x1100;
  for (int i = 0; i < 512 && !pal; i++) {
    const uint8_t *e = coop_rom_at(0x08EB9E9Cu + (uint32_t)i * 8, 8);
    if (!e || (e[4] | e[5] << 8) == 0xFFFF)
      break;
    if ((e[4] | e[5] << 8) == tag)
      pal = coop_rom_at(coop_rom32(0x08EB9E9Cu + (uint32_t)i * 8), 32);
  }
  if (!pal)
    return false;
  int walk = female ? 7 : 0, bike = female ? 8 : 1;
  uint8_t *out = coopArt[female];
  int at = 0;
  for (int i = 0; i < 18; i++, at += 512) { // walking nine, running nine
    const uint8_t *f = coop_unbound_frame(walk, i);
    if (!f)
      return false;
    memcpy(out + at, f, 512);
  }
  for (int s = 0; s < 2; s++) // the Mach and the Acro Bike: its one bike
    for (int i = 0; i < 9; i++, at += 512) {
      const uint8_t *f = coop_unbound_frame(bike, i);
      if (!f)
        return false;
      memcpy(out + at, f, 512);
    }
  for (int i = 0; i < 3; i++, at += 512) // surfing: standing south / north / west
    memcpy(out + at, coop_unbound_frame(walk, i), 512);
  memset(out + at, 0, 1536); // no blob
  at += 1536;
  memcpy(out + at, pal, 32);
  coopArtState[female] = 1;
  return true;
}

/* Looks are shared where the players choose them (Unbound). */
static bool coop_looks(void) { return !strcmp(game.sha1, COOP_UNBOUND_SHA1); }

static bool coop_build_art(int female) {
  if (coopArtState[female])
    return coopArtState[female] > 0;
  coopArtState[female] = -1;
  if (!strcmp(game.sha1, COOP_UNBOUND_SHA1))
    return coop_build_art_unbound(female);
  if (coop_kanto())
    return coop_build_art_kanto(female);
  const uint8_t *blob = coop_find(&COOP_SURF_BLOB);
  const uint8_t *part[CB_COUNT];
  for (int i = 0; i < CB_COUNT; i++)
    if (!(part[i] = coop_find(&COOP_HERO[female][i])))
      return false;
  if (!blob)
    return false;
  uint8_t *out = coopArt[female];
  int at = 0;
  // Walking and running: 16x32 frames, the first nine; the bikes: 32x32, the first nine; surfing: frames 0, 2, 4.
  for (int s = CB_WALK; s <= CB_RUN; s++)
    for (int i = 0; i < 9; i++, at += 512)
      coop_widen(part[s] + i * 256, out + at);
  for (int s = CB_MACH; s <= CB_ACRO; s++)
    for (int i = 0; i < 9; i++, at += 512)
      memcpy(out + at, part[s] + i * 512, 512);
  for (int i = 0; i < 6; i += 2, at += 512)
    memcpy(out + at, part[CB_SURF] + i * 512, 512);
  memcpy(out + at, blob, 1536);
  at += 1536;
  memcpy(out + at, part[CB_PAL], 32);
  coopArtState[female] = 1;
  return true;
}

/* ---- the presence ---- */

static struct {
  bool sentOnce, shown[PD_COOP_SLOTS], haveField;
  int sentFollow;
  uint32_t lastFollow;
  int lookHalf; // the next half of the colours to send (1 / 2), 0 none
  uint8_t lookPal[32], lookSeq;
  uint32_t lastLook;
  uint32_t lastSend;
  int sentGroup, sentNum;
  int32_t lastField[PK_PARTNER_SELF_N];
  /* the status icons (version 4): this player's last sent, each partner's (and when heard), where each was drawn */
  int sentStatus;
  uint32_t lastStatus, lastKeyAt;
  int status[PD_COOP_SLOTS];
  uint32_t statusHeard[PD_COOP_SLOTS];
  bool iconHave[PD_COOP_SLOTS];
  int iconDx[PD_COOP_SLOTS], iconDy[PD_COOP_SLOTS];
  /* this player on the last frame (the A menu's partner in front) */
  bool selfOk;
  int32_t self[PK_PARTNER_SELF_N];
} cp;

/* What a partner is doing, over their head (presence version 4: u8 4, u8 status, 18 bytes 0; an older app drops it). */
enum { PD_COOP_ST_NONE, PD_COOP_ST_JOIN, PD_COOP_ST_BATTLE, PD_COOP_ST_MENU, PD_COOP_ST_IDLE, PD_COOP_ST_TRADE, PD_COOP_ST_N };
#define PD_COOP_STATUS_SEND_MS 1000u
#define PD_COOP_STATUS_STALE_MS 5000
#define PD_COOP_IDLE_MS 30000u
static int cb_busy_status(void); /* pd_coop_battle.inc's: JOIN (a battle the partner may join) / TRADE / NONE */
static int coopAvailable = -1; // -1 not worked out for this game
static uint32_t coopNow;      // the frontend's clock at its last retro_pd_coop_frame (the presence's own time)

static void coop_game_changed(void) {
  coopAvailable = -1;
  coopArtState[0] = coopArtState[1] = 0;
  for (int i = 0; i < PD_COOP_SLOTS; i++)
    coopShownArt[i] = -1;
  sm_reset();
  memset(&cp, 0, sizeof cp);
  for (int i = 0; i < PD_COOP_SLOTS; i++)
    cp.shown[i] = true; // a previous game's partner may still be asked for: place none on the first frame
  coopFocus = 0;
  memset(comps, 0, sizeof comps);
  memset(looks, 0, sizeof looks);
  for (int i = 0; i < PD_COOP_SLOTS; i++)
    looks[i].builtFor = -1;
}

RETRO_API int retro_pd_coop_available(void) {
  if (coopAvailable < 0) {
    coopAvailable = 0;
    if (core && PD_BE_IS_GBA() && fieldKnown && romData && romLen >= 0xB0) {
      // Emerald in a Western language (BPEE / BPEF / BPED / BPEI / BPES): the same maps and the same RAM the field reads use.
      const char *code = (const char *)romData + 0xAC;
      bool emerald = !memcmp(code, "BPE", 3) && strchr("EFDIS", code[3]) && code[3];
      // Or FireRed / LeafGreen (seeing each other only: the joined battles and trades are Emerald's).
      coopAvailable = (emerald || coop_kanto()) && coop_build_art(0) && coop_build_art(1);
    }
  }
  return coopAvailable;
}

/** The player's gender: SaveBlock2's playerGender (gSaveBlock2Ptr, Emerald's 0x03005D90, + 8; FireRed's the snapshot's). */
static bool coop_female(void) {
  if (coop_kanto())
    return snap.valid && snap.gender == 1;
  uint32_t sb2 = 0;
  uint8_t g = 0;
  if (!pd_lr_read_memory(core, 0x03005D90u, &sb2, 4) || (sb2 >> 24) != 2)
    return false;
  return pd_lr_read_memory(core, sb2 + 8, &g, 1) && g == 1;
}

RETRO_API void retro_pd_coop_receive_slot(int slot, const uint8_t *msg, size_t n, uint32_t now) {
  struct coop_update u;
  if (slot < 0 || slot >= PD_COOP_SLOTS || !msg)
    return;
  if (n == PD_COOP_PRESENCE_SIZE && msg[0] == 3 && msg[1] <= 1) { // half of the partner's colours
    struct coop_look *l = &looks[slot];
    if (l->seq != msg[2])
      l->parts = 0, l->seq = msg[2];
    uint8_t pal[32];
    memcpy(pal, l->pal, 32);
    memcpy(pal + msg[1] * 16, msg + 3, 16);
    l->parts |= (uint8_t)(1 << msg[1]);
    if (memcmp(pal, l->pal, 32))
      l->builtFor = -1;
    memcpy(l->pal, pal, 32);
    if (l->parts == 3)
      l->have = true;
    return;
  }
  if (n == PD_COOP_PRESENCE_SIZE && msg[0] == 4) { // what the partner is doing
    if (msg[1] < PD_COOP_ST_N)
      cp.status[slot] = msg[1], cp.statusHeard[slot] = now;
    return;
  }
  if (n == PD_COOP_PRESENCE_SIZE && msg[0] == 2 && msg[1] == 0) { // the partner's follower
    comps[slot].key = (msg[2] | msg[3] << 8) & 0x3FFF;
    comps[slot].heard = now;
    return;
  }
  if (!coop_decode(msg, n, &u))
    return;
  sm_push(&sms[slot], &u, now);
}

RETRO_API void retro_pd_coop_receive(const uint8_t *msg, size_t n, uint32_t now) { retro_pd_coop_receive_slot(0, msg, n, now); }

RETRO_API int retro_pd_coop_focus(void) { return coopFocus; }

/* pd_coop_battle.inc's: whether a battle or a trade is under way (the focus stays), and the focus moving on. */
static bool cb_focus_locked(void);
static void cb_focus_changed(void);

/** The focus: the nearest partner on this map (2 tiles nearer than the current one to take its place), else the current
 * one while it is still heard, else the first one heard. Never while a battle or a trade is under way. */
static void coop_pick_focus(const int32_t *self, bool haveSelf) {
  if (cb_focus_locked())
    return;
  int best = -1, bestD = 1 << 30, curD = 1 << 30, firstHeard = -1;
  bool curHeard = false;
  for (int i = 0; i < PD_COOP_SLOTS; i++) {
    struct coop_update u;
    if (!sm_last(&sms[i], coopNow, &u))
      continue;
    if (firstHeard < 0)
      firstHeard = i;
    if (i == coopFocus)
      curHeard = true;
    if (!haveSelf || !self[PK_PARTNER_SELF_VALID] || u.group != self[PK_PARTNER_SELF_GROUP] || u.num != self[PK_PARTNER_SELF_NUM])
      continue;
    int d = abs(self[PK_PARTNER_SELF_FX] / 16 - u.fx / 16) + abs(self[PK_PARTNER_SELF_FY] / 16 - u.fy / 16);
    if (i == coopFocus)
      curD = d;
    if (d < bestD)
      bestD = d, best = i;
  }
  int want = coopFocus;
  if (best >= 0 && best != coopFocus && (curD == 1 << 30 || bestD + 2 <= curD))
    want = best;
  else if (best < 0 && !curHeard && firstHeard >= 0)
    want = firstHeard;
  if (want != coopFocus) {
    coopFocus = want;
    cb_focus_changed();
  }
}

RETRO_API void retro_pd_coop_stop(void) {
  sm_reset();
  if (core && PD_BE_IS_GBA()) {
    for (int i = 0; i < PD_COOP_SLOTS; i++) {
      pk_partner_place_n(core, i, 0, 0, 0, 0, 0, -1, 0);
      pk_partner_set_n(i, NULL);
      pk_partner_companion_place_n(i, 0, 0, 0, 0, 0);
      pk_partner_companion_set_n(i, NULL, NULL);
    }
    memset(comps, 0, sizeof comps);
  }
  for (int i = 0; i < PD_COOP_SLOTS; i++)
    coopShownArt[i] = -1;
  memset(&cp, 0, sizeof cp); // nothing placed now (cp.shown false)
}

/** Partner [i]'s follower this frame, from where the partner is shown ([p]): it walks into the tile the partner leaves. */
static void coop_place_follower(int i, const struct coop_place *p, int map, uint32_t now) {
  struct coop_comp *c = &comps[i];
  int key = coop_diff(now, c->heard) > PD_COOP_FOLLOW_STALE_MS ? 0 : c->key;
  if (key != c->builtKey || !c->built) {
    static uint8_t frames[3072], pal[32];
    c->have = key > 0 && coop_follower_frames(key, frames, pal);
    pk_partner_companion_set_n(i, c->have ? frames : NULL, c->have ? pal : NULL);
    c->builtKey = key;
    c->built = true;
  }
  int x = p->fx, y = p->fy;
  if (!c->tracking || c->map != map) { // a new map (a warp, a door): the follower comes back at the partner's first step
    c->tracking = true;
    c->map = map;
    c->tx = (x + 8) / 16, c->ty = (y + 8) / 16;
    c->fhave = false;
  }
  // The partner past a whole tile from the one it stood on: it stands on the next one (a step), or somewhere else (a jump).
  int dx = x - c->tx * 16, dy = y - c->ty * 16;
  if (abs(dx) >= 16 || abs(dy) >= 16) {
    int nx = c->tx + (dx >= 16 ? 1 : dx <= -16 ? -1 : 0), ny = c->ty + (dy >= 16 ? 1 : dy <= -16 ? -1 : 0);
    bool step = abs(dx) < 32 && abs(dy) < 32 && abs(nx - c->tx) + abs(ny - c->ty) == 1;
    if (step) {
      c->ftx = c->tx, c->fty = c->ty;
      c->fhave = true;
    } else {
      c->fhave = false;
      nx = (x + 8) / 16, ny = (y + 8) / 16;
    }
    c->tx = nx, c->ty = ny;
    dx = x - c->tx * 16, dy = y - c->ty * 16;
  }
  if (!c->have || !c->fhave || p->blob >= 0) {
    pk_partner_companion_place_n(i, 0, 0, 0, 0, 0);
    return;
  }
  int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy); // the partner's way into its next tile: the follower's into this one
  int mx = c->tx - c->ftx, my = c->ty - c->fty;
  int fx = c->ftx * 16 + mx * d, fy = c->fty * 16 + my * d;
  // FOLLOWER's frames: south, south step, north, north step, west, west step (east: west mirrored).
  int facing = my > 0 ? 0 : my < 0 ? 1 : mx < 0 ? 2 : 3;
  bool stepping = d >= 4 && d < 12;
  int frame = (facing == 0 ? 0 : facing == 1 ? 2 : 4) + (stepping ? 1 : 0);
  pk_partner_companion_place_n(i, 1, fx, fy, frame, facing == 3);
}

/** The partner on the tile this player faces, both standing still on the same map: its slot, else -1 (the A menu). */
static int coop_partner_faced(void) {
  if (coopAvailable <= 0 || !cp.selfOk || !cp.self[PK_PARTNER_SELF_VALID])
    return -1;
  const int32_t *f = cp.self;
  if (f[PK_PARTNER_SELF_FX] % 16 || f[PK_PARTNER_SELF_FY] % 16)
    return -1;
  int tx = f[PK_PARTNER_SELF_FX] / 16, ty = f[PK_PARTNER_SELF_FY] / 16, d = f[PK_PARTNER_SELF_FACING];
  tx += d == 3 ? -1 : d == 4 ? 1 : 0;
  ty += d == 1 ? 1 : d == 2 ? -1 : 0;
  for (int i = 0; i < PD_COOP_SLOTS; i++) {
    struct coop_update u;
    if (!sm_last(&sms[i], coopNow, &u) || !u.valid || u.group != f[PK_PARTNER_SELF_GROUP] || u.num != f[PK_PARTNER_SELF_NUM])
      continue;
    if ((u.fx + 8) / 16 == tx && (u.fy + 8) / 16 == ty)
      return i;
  }
  return -1;
}

/** This player's status for the partners' icons: a battle they may join, a trade, a battle, a menu or text box, idle. */
static int coop_my_status(bool field, uint32_t now) {
  if (held || !cp.lastKeyAt)
    cp.lastKeyAt = now ? now : 1;
  int busy = cb_busy_status();
  if (busy)
    return busy;
  int scene = wideSupported ? pk_wide_scene() : PK_WIDE_SCENE_FIELD;
  if ((fieldFlags & PK_FIELD_BATTLE) || snap.inBattle || scene == PK_WIDE_SCENE_BATTLE_START)
    return PD_COOP_ST_BATTLE;
  if (quickOpen || scene == PK_WIDE_SCENE_MENU || scene == PK_WIDE_SCENE_TEXT || scene == PK_WIDE_SCENE_OVERLAY)
    return PD_COOP_ST_MENU;
  if (field && (uint32_t)(now - cp.lastKeyAt) >= PD_COOP_IDLE_MS)
    return PD_COOP_ST_IDLE;
  return PD_COOP_ST_NONE;
}

/* The icons: a bubble (outline '#', fill '.') with a glyph ('X') in the status' colour; 13 x 12, its tail at the bottom. */
static const char *const COOP_BUBBLE[12] = {
    " ########### ", "#...........#", "#...........#", "#...........#", "#...........#", "#...........#",
    "#...........#", "#...........#", "#...........#", " ########### ", "     #..#    ", "      ##     "};
static const char *const COOP_GLYPH[PD_COOP_ST_N][7] = {
    {0},
    {"...X...", "..XXX..", "..XXX..", "...X...", "...X...", ".......", "...X..."},   /* JOIN: ! */
    {"X.....X", ".X...X.", "..X.X..", "...X...", "..X.X..", "XX...XX", "XX...XX"},   /* BATTLE: crossed swords */
    {".......", ".......", ".......", "X..X..X", ".......", ".......", "......."},   /* MENU: ... */
    {"....XXX", ".....X.", "....XXX", "XXXX...", "..X....", ".X.....", "XXXX..."},   /* IDLE: zZ */
    {"....X..", "XXXXXX.", "....X..", ".......", "..X....", ".XXXXXX", "..X...."},   /* TRADE: arrows */
};
static const uint32_t COOP_GLYPH_RGB[PD_COOP_ST_N] = {0, 0xFFFFFF, 0xD83020, 0x404850, 0x4060C8, 0x289850};

static void coop_icon_plot(int x, int y, uint32_t rgb) {
  if (x < 0 || y < 0 || x >= CW || y >= CH)
    return;
  if (direct565)
    out565[(size_t)y * CW + x] = to565(rgb);
  else
    cvs[(size_t)y * CW + x] = rgb;
}

/** Each partner's status over their head, on the field (the camera keeps this player in the canvas' middle). */
static void coop_draw_icons(void) {
  if (coopAvailable <= 0 || !cvs)
    return;
  const int scale = wideReady ? game_scale(wideW, wideH) : game_scale(gameW, gameH);
  if (scale <= 0)
    return;
  for (int i = 0; i < PD_COOP_SLOTS; i++) {
    int st = cp.status[i];
    if (!cp.shown[i] || !cp.iconHave[i] || st <= PD_COOP_ST_NONE || st >= PD_COOP_ST_N ||
        coop_diff(coopNow, cp.statusHeard[i]) > PD_COOP_STATUS_STALE_MS)
      continue;
    if (st == PD_COOP_ST_JOIN && (coopNow / 250u) % 4 == 3)
      continue; /* a battle to join blinks */
    int fx = CW / 2 + cp.iconDx[i] * scale, fy = CH / 2 + 6 * scale + cp.iconDy[i] * scale;
    int bob = st == PD_COOP_ST_IDLE ? (int)((coopNow / 400u) % 2) : 0;
    int x0 = fx - 6 * scale, y0 = fy - (20 + 12 + bob) * scale;
    uint32_t fill = st == PD_COOP_ST_JOIN ? 0xF08020 : 0xF8F8F8;
    for (int r = 0; r < 12; r++)
      for (int c = 0; c < 13; c++) {
        char ch = COOP_BUBBLE[r][c];
        uint32_t rgb;
        if (ch == '#')
          rgb = 0x283038;
        else if (ch == '.') {
          int gr = r - 1, gc = c - 3;
          bool g = gr >= 0 && gr < 7 && gc >= 0 && gc < 7 && COOP_GLYPH[st][gr][gc] == 'X';
          rgb = g ? COOP_GLYPH_RGB[st] : fill;
        } else
          continue;
        for (int dy = 0; dy < scale; dy++)
          for (int dx = 0; dx < scale; dx++)
            coop_icon_plot(x0 + c * scale + dx, y0 + r * scale + dy, rgb);
      }
  }
}

RETRO_API int retro_pd_coop_frame(uint32_t now, uint8_t *out) {
  if (!retro_pd_coop_available())
    return 0;
  coopNow = now;
  bool field = (fieldFlags & PK_FIELD_KNOWN) && !(fieldFlags & PK_FIELD_BATTLE) && !snap.inBattle &&
               (!wideSupported || pk_wide_scene() == PK_WIDE_SCENE_FIELD);
  int32_t self[PK_PARTNER_SELF_N];
  bool haveSelf = pk_partner_self(core, self) != 0;
  cp.selfOk = haveSelf && field;
  if (haveSelf)
    memcpy(cp.self, self, sizeof self);
  int group = haveSelf ? self[PK_PARTNER_SELF_GROUP] : -1, num = haveSelf ? self[PK_PARTNER_SELF_NUM] : -1;
  int sent = 0;
  if (out && (!cp.sentOnce || (uint32_t)(now - cp.lastSend) >= PD_COOP_SEND_MS || group != cp.sentGroup || num != cp.sentNum)) {
    cp.sentOnce = true;
    cp.lastSend = now;
    cp.sentGroup = group;
    cp.sentNum = num;
    // Looks: the colours' two halves, one per send, every few seconds (and when they change).
    if (coop_looks() && cp.lookHalf == 0 && (uint32_t)(now - cp.lastLook) >= PD_COOP_FOLLOW_SEND_MS) {
      uint8_t pal[32];
      if (pk_partner_self_palette(core, pal)) {
        if (memcmp(pal, cp.lookPal, 32))
          cp.lookSeq++;
        memcpy(cp.lookPal, pal, 32);
        cp.lookHalf = 1;
      }
      cp.lastLook = now;
    }
    if (cp.lookHalf) {
      memset(out, 0, PD_COOP_PRESENCE_SIZE);
      out[0] = 3, out[1] = (uint8_t)(cp.lookHalf - 1), out[2] = cp.lookSeq;
      memcpy(out + 3, cp.lookPal + (cp.lookHalf - 1) * 16, 16);
      cp.lookHalf = cp.lookHalf == 1 ? 2 : 0;
      cp.lastSend = now - PD_COOP_SEND_MS;
      sent = 1;
      goto placed;
    }
    int st = coop_my_status(field, now);
    if (st != cp.sentStatus || (uint32_t)(now - cp.lastStatus) >= PD_COOP_STATUS_SEND_MS) {
      cp.sentStatus = st;
      cp.lastStatus = now;
      memset(out, 0, PD_COOP_PRESENCE_SIZE);
      out[0] = 4, out[1] = (uint8_t)st;
      cp.lastSend = now - PD_COOP_SEND_MS;
      sent = 1;
      goto placed;
    }
    int fkey = coop_follower_key();
    if (fkey != cp.sentFollow || (uint32_t)(now - cp.lastFollow) >= PD_COOP_FOLLOW_SEND_MS) {
      cp.sentFollow = fkey;
      cp.lastFollow = now;
      memset(out, 0, PD_COOP_PRESENCE_SIZE);
      out[0] = 2;
      out[2] = (uint8_t)fkey;
      out[3] = (uint8_t)(fkey >> 8);
      cp.lastSend = now - PD_COOP_SEND_MS; // the presence goes on the next frame
      sent = 1;
      goto placed;
    }
    struct coop_update u = {.t = now, .female = coop_female(), .facing = 1};
    bool ok = haveSelf && self[PK_PARTNER_SELF_VALID] && self[PK_PARTNER_SELF_GROUP] >= 0 && self[PK_PARTNER_SELF_GROUP] <= 255 &&
              self[PK_PARTNER_SELF_NUM] >= 0 && self[PK_PARTNER_SELF_NUM] <= 255 && self[PK_PARTNER_SELF_FX] >= 0 &&
              self[PK_PARTNER_SELF_FX] <= PD_COOP_MAX_FINE && self[PK_PARTNER_SELF_FY] >= 0 && self[PK_PARTNER_SELF_FY] <= PD_COOP_MAX_FINE &&
              self[PK_PARTNER_SELF_FACING] >= 1 && self[PK_PARTNER_SELF_FACING] <= 4 && self[PK_PARTNER_SELF_MODE] >= 0 &&
              self[PK_PARTNER_SELF_MODE] <= 4;
    if (!ok) {
      cp.haveField = false;
    } else {
      // On the field it is remembered; in a battle or a menu the player stays at that last field place, walking.
      if (field) {
        memcpy(cp.lastField, self, sizeof self);
        cp.haveField = true;
      }
      const int32_t *f = field || !cp.haveField ? self : cp.lastField;
      u.valid = true;
      u.group = self[PK_PARTNER_SELF_GROUP];
      u.num = self[PK_PARTNER_SELF_NUM];
      u.fx = f[PK_PARTNER_SELF_FX];
      u.fy = f[PK_PARTNER_SELF_FY];
      u.facing = f[PK_PARTNER_SELF_FACING];
      u.mode = field ? f[PK_PARTNER_SELF_MODE] : 0;
      u.step = f[PK_PARTNER_SELF_STEP] & 0xFF;
    }
    coop_encode(&u, out);
    sent = 1;
  }
placed:
  for (int i = 0; i < PD_COOP_SLOTS; i++) {
    struct coop_place p;
    if (field && sm_at(&sms[i], now, group, num, &p)) {
      int g = p.female ? 1 : 0;
      struct coop_look *l = &looks[i];
      bool look = coop_looks() && l->have;
      if (look && l->builtFor != g) { // their colours over the hero's frames
        memcpy(l->art, coopArt[g], PK_PARTNER_ART_BYTES);
        memcpy(l->art + PK_PARTNER_ART_BYTES - 32, l->pal, 32);
        l->builtFor = g;
        coopShownArt[i] = -1;
      }
      int want = look ? 2 + g : g;
      if (coopShownArt[i] != want) {
        pk_partner_set_n(i, look ? l->art : coopArt[g]);
        coopShownArt[i] = want;
      }
      pk_partner_place_n(core, i, 1, p.fx, p.fy, p.frame, p.hflip, p.blob, p.bob);
      coop_place_follower(i, &p, group << 8 | num, now);
      cp.shown[i] = true;
      cp.iconHave[i] = haveSelf;
      cp.iconDx[i] = p.fx - self[PK_PARTNER_SELF_FX];
      cp.iconDy[i] = p.fy - self[PK_PARTNER_SELF_FY] + (p.blob >= 0 ? p.bob : 0);
    } else if (cp.shown[i]) {
      cp.iconHave[i] = false;
      pk_partner_place_n(core, i, 0, 0, 0, 0, 0, -1, 0);
      pk_partner_companion_place_n(i, 0, 0, 0, 0, 0);
      comps[i].fhave = comps[i].tracking = false;
      cp.shown[i] = false;
    }
  }
  coop_pick_focus(self, haveSelf);
  return sent;
}

#ifdef PD_COOP_TEST
RETRO_API int retro_pd_test_my_status(void) { return coop_my_status(true, coopNow); }
#endif

#endif
