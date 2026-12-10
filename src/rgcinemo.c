/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* rgcinemo.c - librghook-cinemo.so: an LD_PRELOAD into Entry Evo's CARPLAY (Cinemo NME SDK, 002_079) that turns on the iPhone's
   iAP2 route guidance and draws it in the HUD through clusterhud, with the NBT Evo decoder and pictures (rgentry.c -> rghook.c,
   rgchs.c). Written from our own disassembly of 3bb8 002_079_004 (docs/ENTRYEVO.md, "Cinemo"); tried in emulation without a phone only.

   Cinemo implements route guidance completely, CARPLAY never asks for it. So:
   1. CinemoCreateIAP is interposed: after the real one, the new ICinemoIAP's primary vtable is copied and its slot +0x14 (Open)
      replaced in the copy (the SDK's own vtable is read-only and shared).
   2. Our Open adds to the identification pool (CinemoIAPConfig +0x04) the RouteGuidanceDisplayComponent (IAP_RGD_COMPONENT_NAME
      and the five IAP_RGD_MAX_* at index 1: Cinemo looks from index 1 on, an entry at 0 makes identification fail) and the
      messages 0x5200 / 0x5203 (SEND_MSGS) and 0x5201 / 0x5202 (RECV_MSGS), which Cinemo does not add itself; and sets the route
      guidance listener (config +0x34, NULL in CARPLAY: Cinemo drops the updates without one).
   3. The real Open returns once the iPhone accepted the identification; a thread then calls StartRouteGuidanceUpdates({1, &id})
      (vtable +0x10c, 13 = not open yet: retried for 10 s).
   4. Cinemo's two callbacks (RouteGuidanceUpdate, RouteGuidanceManeuverUpdate) get its decoded structs; they are written back as
      the iAP2 messages they came from (0x5201 / 0x5202) and handed to rghook.c's decoder (rge_message), so everything after it is
      the NBT Evo path. This Cinemo keeps no lane guidance and no exit info (parameters it ignores): arrows, distances, roads only.

   Switches: RGHOOK_LOG (log file, default /tmp/rghook.log here), RGHOOK_CINEMO_OFF=1 (pass everything through untouched),
   RGCINEMO_SELFTEST=1 (outside CARPLAY: dlopen the SDK, run steps 1-2 on a real ICinemoIAP and a real metapool, read the items
   back, then feed a short route through the callbacks; for the emulated unit, where no iPhone can connect). */
#define RGE_CINEMO
#include "rgentry.c"

extern int pthread_create(int *, const void *, void *(*)(void *), void *);
extern void *malloc(unsigned long);
extern int memcmp(const void *, const void *, unsigned long);
static void selftest_link(void);

typedef int CinemoError;
#define OPT(T, n) \
  struct {        \
    u8 valid;     \
    T value;      \
  } n
typedef unsigned long long u64;
struct CinemoRGUpdate { /* CinemoIAPRouteGuidanceUpdate, 0x78 bytes (libNmeVfs 0x13edb8, libNmeBaseClasses Update::store) */
  u32 componentIdCount;
  u16 *componentIds;
  OPT(u8, routeGuidanceState);
  OPT(u8, maneuverState);
  OPT(const char *, currentRoadName);
  OPT(const char *, destinationName);
  OPT(u64, eta);
  OPT(u64, timeRemaining);
  OPT(u32, distanceRemaining);
  OPT(const char *, distRemStr);
  OPT(u8, distRemUnits);
  OPT(u32, distNextMan);
  OPT(const char *, distNextManStr);
  OPT(u8, distNextManUnits);
  u32 maneuverCurrentListCount;
  u16 *maneuverCurrentList;
  OPT(u16, maneuverCount);
  OPT(u8, visibleInApp);
};
struct CinemoRGManeuver { /* CinemoIAPRouteGuidanceManeuverUpdate, 0x44 bytes (libNmeVfs 0x13f818) */
  u32 componentIdCount;
  u16 *componentIds;
  u16 index;
  OPT(const char *, description);
  OPT(u8, type);
  OPT(const char *, afterRoadName);
  OPT(u32, distBetween);
  OPT(const char *, distBetweenStr);
  OPT(u8, distBetweenUnits);
  OPT(u8, drivingSide);
  OPT(u8, junctionType);
  u32 junctionAngleCount;
  s16 *junctionAngles;
  OPT(s16, exitAngle);
};
_Static_assert(sizeof(struct CinemoRGUpdate) == 0x78, "Update size");
_Static_assert(sizeof(struct CinemoRGManeuver) == 0x44, "ManeuverUpdate size");
_Static_assert(__builtin_offsetof(struct CinemoRGUpdate, eta) == 0x20, "eta");
_Static_assert(__builtin_offsetof(struct CinemoRGUpdate, maneuverCurrentListCount) == 0x68, "list");
_Static_assert(__builtin_offsetof(struct CinemoRGUpdate, visibleInApp) == 0x74, "visible");
_Static_assert(__builtin_offsetof(struct CinemoRGManeuver, junctionAngleCount) == 0x38, "angles");
_Static_assert(__builtin_offsetof(struct CinemoRGManeuver, exitAngle) == 0x40, "exit");

struct CinemoIAPConfig { /* 0x38 bytes: options, identification pool, the listeners; +0x34 route guidance */
  const char *topts;
  void *identify;
  void *other[11];
  void *nrg;
};
_Static_assert(__builtin_offsetof(struct CinemoIAPConfig, nrg) == 0x34, "nrg");

/* ---- the iAP2 messages, written back from Cinemo's structs ---------------------------------------------------------------- */
static u8 enc_buf[4096];
static u32 enc_n;
static void enc_begin(u32 mid) {
  enc_buf[0] = 0x40;
  enc_buf[1] = 0x40;
  wbe16(enc_buf + 4, mid);
  enc_n = 6;
}
static void enc_param(u32 id, const void *d, u32 n) {
  if (enc_n + 4 + n > sizeof enc_buf)
    return;
  wbe16(enc_buf + enc_n, n + 4);
  wbe16(enc_buf + enc_n + 2, id);
  memcpy(enc_buf + enc_n + 4, d, n);
  enc_n += 4 + n;
}
static void enc_u8(u32 id, u32 v) {
  u8 b = (u8)v;
  enc_param(id, &b, 1);
}
static void enc_u16(u32 id, u32 v) {
  u8 b[2] = { (u8)(v >> 8), (u8)v };
  enc_param(id, b, 2);
}
static void enc_u32(u32 id, u32 v) {
  u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };
  enc_param(id, b, 4);
}
static void enc_u64(u32 id, u64 v) {
  u8 b[8];
  for (int i = 0; i < 8; i++)
    b[i] = (u8)(v >> (56 - 8 * i));
  enc_param(id, b, 8);
}
static void enc_str(u32 id, const char *s) {
  enc_param(id, s ? s : "", (s ? strlen(s) : 0) + 1);
}
static void enc_end(void) {
  wbe16(enc_buf + 2, enc_n);
  rge_message(enc_buf, enc_n);
}
static volatile int enc_word; /* Cinemo may call from more than one thread */
static void enc_lock(void) {
  while (__atomic_exchange_n(&enc_word, 1, __ATOMIC_ACQUIRE))
    usleep(1000);
}
static void enc_unlock(void) {
  __atomic_store_n(&enc_word, 0, __ATOMIC_RELEASE);
}
static u32 n_upd, n_man;

static CinemoError rg_on_update(void *self, const struct CinemoRGUpdate *u) {
  (void)self;
  if (!u || rg_raw_seen) /* the link hook has the whole messages (lanes, exit info): Cinemo's copy is not needed */
    return 0;
  enc_lock();
  enc_begin(0x5201);
  for (u32 i = 0; i < u->componentIdCount && u->componentIds; i++)
    enc_u16(0, u->componentIds[i]);
  if (u->routeGuidanceState.valid)
    enc_u8(1, u->routeGuidanceState.value);
  if (u->maneuverState.valid)
    enc_u8(2, u->maneuverState.value);
  if (u->currentRoadName.valid)
    enc_str(3, u->currentRoadName.value);
  if (u->destinationName.valid)
    enc_str(4, u->destinationName.value);
  if (u->eta.valid)
    enc_u64(5, u->eta.value);
  if (u->timeRemaining.valid)
    enc_u64(6, u->timeRemaining.value);
  if (u->distanceRemaining.valid)
    enc_u32(7, u->distanceRemaining.value);
  if (u->distRemStr.valid)
    enc_str(8, u->distRemStr.value);
  if (u->distRemUnits.valid)
    enc_u8(9, u->distRemUnits.value);
  if (u->distNextMan.valid)
    enc_u32(10, u->distNextMan.value);
  if (u->distNextManStr.valid)
    enc_str(11, u->distNextManStr.value);
  if (u->distNextManUnits.valid)
    enc_u8(12, u->distNextManUnits.value);
  if (u->maneuverCurrentList && u->maneuverCurrentListCount) {
    u8 b[128];
    u32 n = 0;
    for (u32 i = 0; i < u->maneuverCurrentListCount && n + 2 <= sizeof b; i++) {
      b[n++] = (u8)(u->maneuverCurrentList[i] >> 8);
      b[n++] = (u8)u->maneuverCurrentList[i];
    }
    enc_param(13, b, n);
  }
  if (u->maneuverCount.valid)
    enc_u16(14, u->maneuverCount.value);
  if (u->visibleInApp.valid)
    enc_u8(15, u->visibleInApp.value);
  enc_end();
  n_upd++;
  enc_unlock();
  return 0;
}
static CinemoError rg_on_maneuver(void *self, const struct CinemoRGManeuver *m) {
  (void)self;
  if (!m || rg_raw_seen)
    return 0;
  enc_lock();
  enc_begin(0x5202);
  for (u32 i = 0; i < m->componentIdCount && m->componentIds; i++)
    enc_u16(0, m->componentIds[i]);
  enc_u16(1, m->index);
  if (m->description.valid)
    enc_str(2, m->description.value);
  if (m->type.valid)
    enc_u8(3, m->type.value);
  if (m->afterRoadName.valid)
    enc_str(4, m->afterRoadName.value);
  if (m->distBetween.valid)
    enc_u32(5, m->distBetween.value);
  if (m->distBetweenStr.valid)
    enc_str(6, m->distBetweenStr.value);
  if (m->distBetweenUnits.valid)
    enc_u8(7, m->distBetweenUnits.value);
  if (m->drivingSide.valid)
    enc_u8(8, m->drivingSide.value);
  if (m->junctionType.valid)
    enc_u8(9, m->junctionType.value);
  for (u32 i = 0; i < m->junctionAngleCount && m->junctionAngles; i++)
    enc_u16(10, (u16)m->junctionAngles[i]);
  if (m->exitAngle.valid)
    enc_u16(11, (u16)m->exitAngle.value);
  enc_end();
  n_man++;
  enc_unlock();
  return 0;
}
static void rg_nop(void *self) {
  (void)self;
}
static void *const rg_vtbl[4] = { (void *)rg_on_update, (void *)rg_on_maneuver, (void *)rg_nop, (void *)rg_nop };
static struct {
  void *const *vtbl;
} rg_listener = { rg_vtbl };

/* ---- the identification pool ------------------------------------------------------------------------------------------------ */
#define RGD_ID 1
typedef CinemoError (*add_item_fn)(void *pool, const char *name, u32 type, u32 lang, u32 a, u32 b, const void *data, u32 size,
                                   u32 flags);
static const char *metaname(const char *n) {
  char sym[96];
  snprintf(sym, sizeof sym, "CINEMO_METANAME_IAP_%s", n);
  const char **p = (const char **)dlsym((void *)0, sym);
  return p ? *p : 0;
}
static void logf2(const char *f, const char *a, int b) {
  char t[200];
  snprintf(t, sizeof t, f, a, b);
  log_text(t);
}
static int add_rgd(void *pool) {
  add_item_fn add = (add_item_fn)(*(void ***)pool)[0x3c / 4];
  static const char *const maxes[5] = { "RGD_MAX_CURRENT_ROAD_NAME_LENGTH", "RGD_MAX_DESTINATION_NAME_LENGTH",
                                        "RGD_MAX_AFTER_MANEUVER_ROAD_NAME_LENGTH", "RGD_MAX_MANEUVER_DESCRIPTION_LENGTH",
                                        "RGD_MAX_GUIDANCE_MANEUVER_CAPACITY" };
  static const u32 maxv[5] = { 64, 64, 64, 128, 30 };
  static const char comp[] = "CarPlay Advanced HUD";
  const char *nm = metaname("RGD_COMPONENT_NAME"), *snd = metaname("SEND_MSGS"), *rcv = metaname("RECV_MSGS");
  int bad = 0;
  if (!nm || !snd || !rcv) {
    log_text("cinemo: metanames not found: route guidance left off\n");
    return -1;
  }
  int r = add(pool, nm, 1, 0, 0, RGD_ID, comp, sizeof comp - 1, 0);
  bad |= r;
  logf2("cinemo: add %s -> %d\n", "RGD_COMPONENT_NAME", r);
  for (int i = 0; i < 5; i++) {
    const char *n = metaname(maxes[i]);
    if (n) {
      r = add(pool, n, 2, 0, 0, RGD_ID, &maxv[i], 4, 0);
      if (r)
        logf2("cinemo: add %s -> %d\n", maxes[i], r);
    }
  }
  static const u32 sm[2] = { 0x5200, 0x5203 }, rm[3] = { 0x5201, 0x5202, 0x5204 };
  for (int i = 0; i < 2; i++) { /* index = the message id: never one CARPLAY uses (0, 1, 2 ...) */
    r = add(pool, snd, 2, 0, 0, sm[i], &sm[i], 4, 0);
    bad |= r;
  }
  for (int i = 0; i < 3; i++) { /* 0x5204 LaneGuidanceInformation: Cinemo has no handler (logged, ignored); the link hook reads it */
    r = add(pool, rcv, 2, 0, 0, rm[i], &rm[i], 4, 0);
    bad |= r;
  }
  logf2("cinemo: identification: %s (%d)\n", bad ? "some items refused" : "route guidance component 1 and 0x5200-0x5203 added", bad);
  return bad;
}

/* ---- the interposed CinemoCreateIAP and Open ---------------------------------------------------------------------------------- */
typedef CinemoError (*open_fn)(void *self, const void *url, u32 flags, struct CinemoIAPConfig *cfg, void *attrs);
typedef CinemoError (*start_fn)(void *self, u32 count, const u16 *ids); /* the {count, ids} struct by value: r1, r2 */
static open_fn real_open;
static start_fn real_start;
static void *start_iap;

static void *start_thread(void *a) {
  (void)a;
  static const u16 ids[1] = { RGD_ID };
  for (int i = 0; i < 20; i++) {
    int r = real_start(start_iap, 1, ids);
    logf2("cinemo: StartRouteGuidanceUpdates -> %s%d\n", "", r);
    if (r == 0)
      return 0;
    usleep(500000);
  }
  return 0;
}
static CinemoError my_open(void *self, const void *url, u32 flags, struct CinemoIAPConfig *cfg, void *attrs) {
  if (cfg && !getenv("RGHOOK_CINEMO_OFF")) {
    if (cfg->identify)
      add_rgd(cfg->identify);
    if (!cfg->nrg)
      cfg->nrg = &rg_listener;
  }
  CinemoError r = real_open(self, url, flags, cfg, attrs);
  logf2("cinemo: Open -> %s%d\n", "", r);
  if (r == 0 && cfg && cfg->nrg == &rg_listener && real_start) {
    start_iap = self;
    int t;
    pthread_create(&t, 0, start_thread, 0);
  }
  return r;
}
typedef CinemoError (*create_fn)(void **pp);
CinemoError CinemoCreateIAP(void **pp) {
  static create_fn real;
  if (!real)
    real = (create_fn)dlsym((void *)-1 /* RTLD_NEXT */, "CinemoCreateIAP");
  if (!real)
    return 12;
  CinemoError r = real(pp);
  if (r || !pp || !*pp || getenv("RGHOOK_CINEMO_OFF"))
    return r;
  void **vt = *(void ***)*pp; /* primary vtable: 69 slots (0x000..0x110), two header words before it */
  void **copy = (void **)malloc((2 + 69) * sizeof(void *));
  if (!copy)
    return r;
  memcpy(copy, vt - 2, (2 + 69) * sizeof(void *));
  if (!real_open)
    real_open = (open_fn)vt[0x14 / 4];
  if (!real_start)
    real_start = (start_fn)vt[0x10c / 4];
  copy[2 + 0x14 / 4] = (void *)my_open;
  *(void ***)*pp = copy + 2;
  log_text("cinemo: CinemoCreateIAP: Open hooked\n");
  return r;
}

/* ---- the iAP2 link itself: NmeTransport::Send / Recv (libNmeBaseClasses, reached from libNmeVfs through its PLT) ----------------
   Cinemo's iAP2 link layer (libNmeVfs) hands every link packet (ff 5a ...) whole to NmeTransport::Send and reads the byte stream with
   NmeTransport::Recv, the same on every transport (USB, Wi-Fi, Bluetooth over D-Bus). Both go through rghook.c's NBT Evo read/write
   logic on a pseudo descriptor: the IdentificationInformation gets the lane guidance fields of the route guidance component, Cinemo's
   StartRouteGuidanceUpdates the exit info request, and every incoming 0x5201 / 0x5202 / 0x5204 is decoded whole (lanes, exit info,
   which Cinemo drops). Nothing is injected and the packets keep their numbers (RGE_CINEMO in rghook.c). RGHOOK_CINEMO_LINK=0: off. */
#define RGC_PFD 0x7ffffff0
struct NmeArray {
  u8 *data;
  u32 count, cap, gran;
};
typedef int (*tsend_fn)(void *self, const u8 *buf, u32 len, u32 *sent);
typedef int (*trecv_fn)(void *self, struct NmeArray *a);
static tsend_fn real_tsend;
static trecv_fn real_trecv;
static void *link_obj; /* the transport whose first packet was an iAP2 one */
static void *send_self, *recv_self;
static struct NmeArray *recv_arr;
static int last_err;
static u32 last_cnt; /* bytes the last real Recv brought */
static int link_on(void) {
  const char *e = getenv("RGHOOK_CINEMO_LINK");
  return !(e && e[0] == '0') && !getenv("RGHOOK_CINEMO_OFF");
}
static long rgc_write(int fd, const void *b, size_t n) {
  if (fd != RGC_PFD)
    return l_write(fd, b, n);
  u32 sent = 0;
  int r = real_tsend(send_self, (const u8 *)b, (u32)n, &sent);
  last_err = r;
  return r ? -1 : (long)sent;
}
static long rgc_read(int fd, void *b, size_t n) {
  if (fd != RGC_PFD)
    return l_read(fd, b, n);
  struct NmeArray a = { (u8 *)b, (u32)n, (u32)n, recv_arr ? recv_arr->gran : 1 };
  int r = real_trecv(recv_self, &a);
  last_err = r;
  last_cnt = r ? 0 : a.count;
  if (r)
    return -1;
  if (a.data != (u8 *)b) /* the array was grown elsewhere: copy what came (not expected, the buffer is as large as asked) */
    memcpy(b, a.data, a.count < n ? a.count : n);
  return a.count < n ? (long)a.count : (long)n;
}
int _ZN12NmeTransport4SendEPKhjPj(void *self, const u8 *buf, u32 len, u32 *sent) {
  if (!real_tsend)
    real_tsend = (tsend_fn)dlsym((void *)-1, "_ZN12NmeTransport4SendEPKhjPj");
  if (!real_tsend)
    return 12;
  if (!inited || !link_on() || (link_obj && self != link_obj) || (!link_obj && !(len >= 2 && buf[0] == 0xff && (buf[1] == 0x5a || buf[1] == 0x55))))
    return real_tsend(self, buf, len, sent);
  if (!link_obj) {
    link_obj = self;
    transport_fd = RGC_PFD;
    r_write = rgc_write;
    r_read = rgc_read;
    log_text("cinemo: iAP2 link found on NmeTransport::Send: route guidance messages read and patched there\n");
  }
  send_self = self;
  long r = rg_write_hook(RGC_PFD, buf, len);
  if (r < 0)
    return last_err ? last_err : 40;
  if (sent)
    *sent = len; /* Cinemo checks *sent against what it handed over (a patched packet is longer) */
  return 0;
}
int _ZN12NmeTransport4RecvER8NmeArrayIhE(void *self, struct NmeArray *a) {
  if (!real_trecv)
    real_trecv = (trecv_fn)dlsym((void *)-1, "_ZN12NmeTransport4RecvER8NmeArrayIhE");
  if (!real_trecv)
    return 12;
  if (!link_obj || self != link_obj || !a || !a->data || !a->count)
    return real_trecv(self, a);
  recv_self = self;
  recv_arr = a;
  u32 cap = a->count;
  long r;
  int tries = 0;
  do /* all the bytes held back (the start of a packet that cannot be decided yet): read on, Cinemo must not see an empty success */
    r = rg_read_hook(RGC_PFD, a->data, cap);
  while (r == 0 && last_cnt && !last_err && ++tries < 64);
  if (r == 0 && !last_err) { /* the transport itself brought nothing: as it was */
    a->count = 0;
    return 0;
  }
  if (r <= 0) {
    a->count = 0;
    return last_err ? last_err : 39;
  }
  a->count = (u32)r;
  return 0;
}

/* ---- self test (the emulated unit: no iPhone) --------------------------------------------------------------------------------- */
typedef CinemoError (*mp_create_fn)(void **pp);
typedef CinemoError (*mp_count_fn)(void *pool, const char *name, u32 type, u32 lang, u32 a, u32 b, u32 *n);
static void *selftest(void *a) {
  (void)a;
  char t[160];
  const char *mode = getenv("RGCINEMO_SELFTEST");
  if (mode && !strcmp(mode, "link")) {
    selftest_link();
    return 0;
  }
  void *sdk = dlopen("libNmeSDK.so", 2 | 0x100 /* RTLD_NOW | RTLD_GLOBAL */);
  snprintf(t, sizeof t, "selftest: libNmeSDK %s\n", sdk ? "loaded" : "NOT loaded");
  log_text(t);
  if (!sdk)
    return 0;
  create_fn mk = (create_fn)dlsym((void *)0, "CinemoCreateIAP"); /* ours: the preload comes first */
  mp_create_fn mkpool = (mp_create_fn)dlsym(sdk, "CinemoCreateMetapool");
  void *iap = 0, *pool = 0;
  int r1 = mk ? mk(&iap) : -1, r2 = mkpool ? mkpool(&pool) : -1;
  snprintf(t, sizeof t, "selftest: CinemoCreateIAP %d (%p, ours %d), CinemoCreateMetapool %d (%p)\n", r1, iap,
           iap && (*(void ***)iap)[0x14 / 4] == (void *)my_open, r2, pool);
  log_text(t);
  if (iap && pool) {
    struct CinemoIAPConfig cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.identify = pool;
    add_rgd(pool);
    cfg.nrg = &rg_listener;
    /* read back: ICinemoMetapool GetItemCount-like call (vtable +0x64, as Identify_RouteGuidance uses it) */
    mp_count_fn cnt = (mp_count_fn)(*(void ***)pool)[0x64 / 4];
    const char *nm = metaname("RGD_COMPONENT_NAME"), *snd = metaname("SEND_MSGS");
    u32 n1 = 0, n2 = 0;
    int c1 = cnt(pool, nm, 0, 0, (u32)-1, (u32)-1, &n1), c2 = cnt(pool, snd, 0, 0, (u32)-1, (u32)-1, &n2);
    snprintf(t, sizeof t, "selftest: pool holds RGD_COMPONENT_NAME x%u (%d), SEND_MSGS x%u (%d)\n", n1, c1, n2, c2);
    log_text(t);
    snprintf(t, sizeof t, "selftest: StartRouteGuidanceUpdates before Open -> %d (13 = not open, as expected)\n",
             real_start ? real_start(iap, 1, (const u16[]){ RGD_ID }) : -1);
    log_text(t);
  }
  /* the route, as Cinemo would hand it over: two maneuvers, then updates counting down */
  static u16 cid[1] = { RGD_ID };
  struct CinemoRGManeuver m;
  memset(&m, 0, sizeof m);
  m.componentIdCount = 1;
  m.componentIds = cid;
  m.index = 0;
  m.description.valid = 1, m.description.value = "Turn left onto Station Road";
  m.type.valid = 1, m.type.value = 1;
  m.afterRoadName.valid = 1, m.afterRoadName.value = "Station Road";
  m.distBetween.valid = 1, m.distBetween.value = 400;
  m.exitAngle.valid = 1, m.exitAngle.value = -90;
  rg_on_maneuver(0, &m);
  m.index = 1;
  m.description.value = "Arrive at destination";
  m.type.value = 12;
  m.afterRoadName.value = "";
  m.distBetween.value = 200;
  m.exitAngle.value = 0;
  rg_on_maneuver(0, &m);
  static u16 cur[2] = { 0, 1 };
  for (int d = 400; d >= 0; d -= 20) {
    struct CinemoRGUpdate u;
    char ds[16];
    memset(&u, 0, sizeof u);
    snprintf(ds, sizeof ds, "%d m", d);
    u.componentIdCount = 1;
    u.componentIds = cid;
    u.routeGuidanceState.valid = 1, u.routeGuidanceState.value = 1;
    u.maneuverState.valid = 1, u.maneuverState.value = d > 200 ? 0 : 2;
    u.currentRoadName.valid = 1, u.currentRoadName.value = "Cinemo Lane";
    u.destinationName.valid = 1, u.destinationName.value = "Selftest";
    u.distNextMan.valid = 1, u.distNextMan.value = (u32)d;
    u.distNextManStr.valid = 1, u.distNextManStr.value = ds;
    u.distNextManUnits.valid = 1, u.distNextManUnits.value = 2;
    u.maneuverCurrentListCount = 2;
    u.maneuverCurrentList = cur;
    u.maneuverCount.valid = 1, u.maneuverCount.value = 2;
    rg_on_update(0, &u);
    usleep(3000000);
  }
  snprintf(t, sizeof t, "selftest: done, %u updates and %u maneuvers through the callbacks\n", n_upd, n_man);
  log_text(t);
  return 0;
}
/* RGCINEMO_SELFTEST=link: the real NmeTransport::Send / Recv (libNmeBaseClasses) on a stand-in transport (ctli_context: +0x04 handle,
   +0x0c recv(h, buf, len), +0x10 send(h, buf, len)), through these hooks, as Cinemo's link layer would call them: a SYN, Cinemo's
   IdentificationInformation (route guidance component fields 0-6 only) and StartRouteGuidanceUpdates (component id only) go out
   and are checked; then a phone's IdentificationAccepted, a maneuver with exit info, its lanes and route updates come in. */
static u8 st_out[8192], st_in[8192];
static u32 st_out_n, st_in_n, st_in_at;
static int st_send(void *h, const u8 *b, u32 n) {
  (void)h;
  if (st_out_n + n <= sizeof st_out) {
    memcpy(st_out + st_out_n, b, n);
    st_out_n += n;
  }
  return (int)n;
}
static int st_recv(void *h, u8 *b, u32 n) {
  (void)h;
  while (st_in_at >= st_in_n)
    usleep(100000);
  u32 k = st_in_n - st_in_at < n ? st_in_n - st_in_at : n;
  if (k > 7) /* in pieces, as a radio link delivers them */
    k = 7 + (st_in_at % 5);
  if (k > st_in_n - st_in_at)
    k = st_in_n - st_in_at;
  memcpy(b, st_in + st_in_at, k);
  st_in_at += k;
  return (int)k;
}
static u32 st_pkt(u8 *o, u32 ctl, u32 seq, u32 ack, u32 sess, const u8 *pay, u32 n) {
  o[0] = 0xff;
  o[1] = 0x5a;
  o[4] = (u8)ctl;
  o[5] = (u8)seq;
  o[6] = (u8)ack;
  o[7] = (u8)sess;
  if (n)
    memcpy(o + 9, pay, n);
  fix_packet(o, n ? 9 + n + 1 : 9);
  return n ? 9 + n + 1 : 9;
}
static u32 st_msg(u8 *o) { /* the control message built with enc_* (enc_buf) */
  wbe16(enc_buf + 2, enc_n);
  memcpy(o, enc_buf, enc_n);
  return enc_n;
}
static int find_param(const u8 *m, u32 n, u32 id, u32 *at, u32 *len) {
  for (u32 i = 6; i + 4 <= n;) {
    u32 l = be16(m + i);
    if (l < 4)
      break;
    if (be16(m + i + 2) == id) {
      *at = i;
      *len = l;
      return 1;
    }
    i += l;
  }
  return 0;
}
static void selftest_link(void) {
  char t[200];
  void *base = dlopen("libNmeBaseClasses.so", 2 | 0x100);
  tsend_fn snd = (tsend_fn)dlsym((void *)0, "_ZN12NmeTransport4SendEPKhjPj"); /* ours */
  trecv_fn rcv = (trecv_fn)dlsym((void *)0, "_ZN12NmeTransport4RecvER8NmeArrayIhE");
  snprintf(t, sizeof t, "link: libNmeBaseClasses %s, hooks %s\n", base ? "loaded" : "NOT loaded", snd && rcv ? "found" : "missing");
  log_text(t);
  if (!base || !snd || !rcv)
    return;
  static void *obj[64];
  obj[1] = obj;
  obj[3] = (void *)st_recv;
  obj[4] = (void *)st_send;
  u8 pk[1024], m[900];
  u32 n, sent = 0, seq = 0x10;
  static const u8 syn[13] = { 1, 4, 0x10, 0, 0x03, 0xe8, 0, 0x64, 3, 3, 1, 0, 1 }; /* link params, then session 1 = control */
  n = st_pkt(pk, 0x80, seq, 0, 0, syn, sizeof syn);
  int r = snd(obj, pk, n, &sent);
  snprintf(t, sizeof t, "link: SYN sent %d (%u of %u)\n", r, sent, n);
  log_text(t);
  /* Cinemo's IdentificationInformation: lists and the component as Identify_RouteGuidance writes it (fields 0-6) */
  enc_begin(0x1D01);
  enc_str(0, "Entry Evo");
  { u8 l6[4] = { 0x52, 0x00, 0x52, 0x03 }; enc_param(6, l6, 4); }
  { u8 l7[6] = { 0x52, 0x01, 0x52, 0x02, 0x52, 0x04 }; enc_param(7, l7, 6); }
  {
    u8 g[64];
    u32 k = 0;
    k += tlv16(g + k, 0, 1);
    k += tlv(g + k, 1, "CarPlay Advanced HUD", 21);
    for (u32 f = 2; f <= 6; f++)
      k += tlv16(g + k, f, f == 6 ? 30 : 64);
    enc_param(30, g, k);
  }
  u32 ml = st_msg(m);
  n = st_pkt(pk, 0x40, ++seq, 0, 1, m, ml);
  st_out_n = 0;
  r = snd(obj, pk, n, &sent);
  u32 at, ln, a7, l7;
  const u8 *om = st_out + 9;
  int ok = st_out_n > 15 && checksum(st_out, 8) == st_out[8] && checksum(om, st_out_n - 10) == st_out[st_out_n - 1] &&
           find_param(om, be16(om + 2), 30, &at, &ln);
  int lanes = ok && (find_param(om + at - 6 + 4, ln - 4 + 6, 7, &a7, &l7)); /* the group's own fields */
  snprintf(t, sizeof t, "link: IdentificationInformation %u -> %u bytes on the wire, checksums %s, component group %u bytes, lane fields %s (%d)\n",
           n, st_out_n, ok ? "ok" : "BAD", ok ? ln : 0, lanes ? "ADDED" : "missing", r);
  log_text(t);
  enc_begin(0x5200);
  enc_u16(0, 1);
  ml = st_msg(m);
  n = st_pkt(pk, 0x40, ++seq, 0, 1, m, ml);
  st_out_n = 0;
  r = snd(obj, pk, n, &sent);
  int ex = st_out_n > 15 && find_param(st_out + 9, be16(st_out + 11), 3, &at, &ln);
  snprintf(t, sizeof t, "link: StartRouteGuidanceUpdates %u -> %u bytes, SupportsExitInfo %s, checksum %s, sent %u (%d)\n", n, st_out_n,
           ex ? "ADDED" : "missing", checksum(st_out + 9, st_out_n - 10) == st_out[st_out_n - 1] ? "ok" : "BAD", sent, r);
  log_text(t);
  /* the phone */
  u32 in = 0, pseq = 0x40;
  enc_begin(0x1D02);
  ml = st_msg(m);
  in += st_pkt(st_in + in, 0x40, ++pseq, seq, 1, m, ml);
  enc_begin(0x5202);
  enc_u16(0, 1);
  enc_u16(1, 0);
  enc_str(2, "Take exit 23B onto Ring Road");
  enc_u8(3, 8); /* off ramp */
  enc_str(4, "Ring Road");
  enc_u32(5, 500);
  enc_str(6, "500 m");
  enc_u8(7, 2);
  enc_u8(8, 0);
  enc_u16(11, 45);
  enc_str(12, "23B"); /* ExitInfo */
  ml = st_msg(m);
  in += st_pkt(st_in + in, 0x40, ++pseq, seq, 1, m, ml);
  enc_begin(0x5204); /* lanes before maneuver 0: left straight, middle straight, right exit (preferred) */
  enc_u16(0, 1);
  enc_u16(1, 0);
  for (u32 q = 0; q < 3; q++) {
    u8 g[32];
    u32 k = 0;
    k += tlv16(g + k, 0, q);
    u8 stt = q == 2 ? 2 : 1;
    k += tlv(g + k, 1, &stt, 1);
    u8 ang[2] = { 0, (u8)(q == 2 ? 45 : 0) };
    k += tlv(g + k, 2, ang, 2);
    enc_param(2, g, k);
  }
  enc_str(3, "Lanes");
  ml = st_msg(m);
  in += st_pkt(st_in + in, 0x40, ++pseq, seq, 1, m, ml);
  u32 dist_at = in;
  (void)dist_at;
  for (int d = 500; d >= 300; d -= 100) {
    enc_begin(0x5201);
    enc_u16(0, 1);
    enc_u8(1, 1);
    enc_u8(2, 0);
    enc_str(3, "Link Street");
    enc_u32(10, (u32)d);
    char ds[16];
    snprintf(ds, sizeof ds, "%d m", d);
    enc_str(11, ds);
    enc_u8(12, 2);
    { u8 cl[2] = { 0, 0 }; enc_param(13, cl, 2); }
    enc_u16(14, 1);
    enc_u16(16, 0);
    enc_u8(18, 1);
    ml = st_msg(m);
    in += st_pkt(st_in + in, 0x40, ++pseq, seq, 1, m, ml);
  }
  st_in_n = in;
  /* Cinemo's receive thread: Recv into a 128-byte array (its default maximum packet), the bytes compared with what the phone sent */
  static u8 got[8192];
  u32 gn = 0;
  int calls = 0, bad = 0;
  while (gn < in && calls < 2000) {
    static u8 rb[128];
    struct NmeArray a = { rb, sizeof rb, sizeof rb, 1 };
    r = rcv(obj, &a);
    calls++;
    if (r) {
      bad = r;
      break;
    }
    memcpy(got + gn, rb, a.count);
    gn += a.count;
  }
  snprintf(t, sizeof t, "link: %u of %u bytes received in %d Recv calls (error %d), %s\n", gn, in, calls, bad,
           gn == in && !memcmp(got, st_in, in) ? "unchanged" : "CHANGED");
  log_text(t);
}
/* ---- safety on the head unit ------------------------------------------------------------------------------------------------
   Home: $RGCINEMO_HOME, default /opt/app/cisu/carplay-advanced (the persistent partition; carplay-advanced-entrynav2.sh puts it there).
   - <home>/disabled present: everything passes through untouched (RGHOOK_CINEMO_OFF), no change to the read-only system needed.
   - crash guard, inside CARPLAY only: <home>/state/guard holds "<pending> <strikes>". A start sets pending; 60 s later it is cleared
     with the strikes. A start that finds pending still set (the last CARPLAY did not live 60 s) counts a strike; at 3 the hooks stay
     off ("safe mode") until the file is removed (carplay-advanced-entrynav2.sh reset-guard, or a new install).
   - defaults for the Linux paths: log and routeguidance record in /dev/shm (RAM), the switches in <home>/cfg. */
extern int setenv(const char *, const char *, int);
static char rgc_home[128];
static int rgc_read_file(const char *path, char *b, unsigned cap) {
  int fd = l_open(path, 0);
  if (fd < 0)
    return -1;
  long n = l_read(fd, b, cap - 1);
  r_close(fd);
  if (n < 0)
    return -1;
  b[n] = 0;
  return (int)n;
}
static void rgc_write_file(const char *path, const char *t) {
  int fd = l_open(path, 0x1 | 0x40 | 0x200, 0666); /* O_WRONLY | O_CREAT | O_TRUNC (Linux) */
  if (fd < 0)
    return;
  l_write(fd, t, strlen(t));
  r_close(fd);
}
static int rgc_in_carplay(void) {
  char b[32];
  if (rgc_read_file("/proc/self/comm", b, sizeof b) <= 0)
    return 0;
  return !strcmp(b, "CARPLAY\n") || !strcmp(b, "CARPLAY");
}
static void *rgc_guard_clear(void *a) {
  (void)a;
  usleep(60000000);
  char p[160];
  snprintf(p, sizeof p, "%s/state/guard", rgc_home);
  rgc_write_file(p, "0 0\n");
  log_text("guard: CARPLAY ran 60 s, strikes cleared\n");
  return 0;
}
static void rgc_safety(void) {
  const char *h = getenv("RGCINEMO_HOME");
  snprintf(rgc_home, sizeof rgc_home, "%s", h && *h ? h : "/opt/app/cisu/carplay-advanced");
  char p[160], v[64];
  if (!getenv("RGHOOK_LOG"))
    setenv("RGHOOK_LOG", "/dev/shm/carplay-advanced-rghook.log", 1);
  if (!getenv("RGHOOK_PPS"))
    setenv("RGHOOK_PPS", "/dev/shm/carplay-advanced-routeguidance", 1);
  snprintf(p, sizeof p, "%s/cfg", rgc_home);
  if (!getenv("RGHOOK_CFG"))
    setenv("RGHOOK_CFG", p, 1);
  snprintf(p, sizeof p, "%s/disabled", rgc_home);
  if (rgc_read_file(p, v, sizeof v) >= 0) {
    setenv("RGHOOK_CINEMO_OFF", "1", 1);
    log_text("switched off (disabled file): everything passes through\n");
    return;
  }
  if (!rgc_in_carplay())
    return;
  unsigned pending = 0, strikes = 0;
  snprintf(p, sizeof p, "%s/state/guard", rgc_home);
  if (rgc_read_file(p, v, sizeof v) > 0) {
    const char *q = v;
    while (*q >= '0' && *q <= '9')
      pending = pending * 10 + (unsigned)(*q++ - '0');
    while (*q == ' ')
      q++;
    while (*q >= '0' && *q <= '9')
      strikes = strikes * 10 + (unsigned)(*q++ - '0');
  }
  if (pending)
    strikes++;
  if (strikes >= 3) {
    setenv("RGHOOK_CINEMO_OFF", "1", 1);
    snprintf(v, sizeof v, "1 %u\n", strikes);
    rgc_write_file(p, v);
    log_text("guard: SAFE MODE, CARPLAY ended early 3 times in a row: everything passes through until state/guard is removed\n");
    return;
  }
  snprintf(v, sizeof v, "1 %u\n", strikes);
  rgc_write_file(p, v);
  int t;
  pthread_create(&t, 0, rgc_guard_clear, 0);
}

__attribute__((constructor)) static void rgc_init(void) {
  rge_init(); /* the libc pointers first (constructor order is not fixed) */
  if (!l_open)
    return;
  /* CARPLAY.service's environment also reaches its helper commands (ExecStartPost iptables ...): there the library stays silent
     (no log, which would cut CARPLAY's, no guard) */
  if (!getenv("RGCINEMO_SELFTEST") && !getenv("RGHOOK_FEED") && !rgc_in_carplay())
    return;
  rgc_safety();
  log_text("cinemo: librghook-cinemo loaded\n");
  if (getenv("RGCINEMO_SELFTEST")) {
    int t;
    pthread_create(&t, 0, selftest, 0);
  }
}
