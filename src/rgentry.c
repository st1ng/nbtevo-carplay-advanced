/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* rgentry.c - librghook-entry.so: CarPlay's directions in the HUD of an Entry Evo / EntryNav2 head unit (Linux, EGLIBC 2.15, ARMv7
   hard-float), through the clusterhud service. Tried in emulation only (IDEmu's Entry Evo with HMIEmu's MINI 6WA), never on a car.

   The NBT Evo pieces are used unchanged: rghook.c decodes the iPhone's iAP2 route guidance (RouteGuidanceUpdate 0x5201,
   RouteGuidanceManeuverUpdate 0x5202, LaneGuidanceInformation 0x5204) into its state, and rgchs.c draws that state as 1.5.x drew it
   (hudshapes.h through rgchsdraw.cpp) and hands the drawing to clusterhud (RGHOOK_CHS). On Entry Evo there is no mm-ipod to hook:
   CarPlay is Cinemo's (CARPLAY.service). What is new here is only the source of the iAP2 messages:

   * RGHOOK_FEED=<ipv4>:<port> (default 10.0.2.2:5299, the host seen from a QEMU user network): a TCP link that carries bare iAP2
     control messages (`40 40 length u16 MessageID u16 parameters`), the same bytes an iPhone sends inside its iAP2 link packets. On
     connecting this side sends StartRouteGuidanceUpdates (0x5200, our component 0x0F0E, as rghook.c injects it on NBT Evo); the phone
     answers with its route. tools/entryevo_phone.py plays the iPhone (IDEmu's fakephone route). The link is retried every 2 s.
   * Later: the same messages from Cinemo's iAP2 stack inside CARPLAY (a preload that adds the route-guidance component and passes the
     0x52xx messages to rge_message()); not written yet (docs/ENTRYEVO.md).

   rghook.c is a QNX file: its libc names come from libc.so.3 by dlsym, its open() flags and clock number are QNX's. Here it is
   compiled into this file with read/write renamed (as tests/test_rgchs.py does on the computer), and the constructor sets its libc
   pointers to Linux wrappers before anything runs (inited = 1, so its own init() is skipped). No restart watcher (QNX only). */
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write

extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
extern int atoi(const char *);
extern int setenv(const char *, const char *, int);
extern int pthread_create(int *, const void *, void *(*)(void *), void *);
extern int socket(int, int, int);
extern int connect(int, const void *, unsigned);
extern int getpid(void);

static long (*l_read)(int, void *, size_t);
static long (*l_write)(int, const void *, size_t);
static int (*l_open)(const char *, int, ...);
static int (*l_clock)(int, struct rg_ts *);

/* QNX open flags (what rghook.c passes) to Linux's: O_WRONLY 1 both; O_CREAT 0x100 -> 0x40; O_TRUNC 0x200 both; O_APPEND 8 -> 0x400 */
static int rge_flags(int q) {
  int f = q & 3;
  if (q & 0x100)
    f |= 0x40;
  if (q & 0x200)
    f |= 0x200;
  if (q & 0x8)
    f |= 0x400;
  return f;
}
static int rge_open(const char *p, int q, ...) {
  return l_open(p, rge_flags(q), 0644);
}
/* CLOCK_MONOTONIC is 2 on QNX, 1 on Linux */
static int rge_clock(int id, struct rg_ts *t) {
  return l_clock(id == 2 ? 1 : id, t);
}

/* one whole iAP2 control message (40 40 len mid params): route guidance to the decoder, the rest logged */
void rge_message(const u8 *m, u32 n) {
  if (n < 6 || m[0] != 0x40 || m[1] != 0x40)
    return;
  u32 ml = be16(m + 2), mid = be16(m + 4);
  if (ml > n)
    ml = n;
  log_mid("in ", mid, ml);
  if (is_rg(mid))
    on_rg(mid, m + 6, ml - 6);
}

static u32 rge_send_start(int fd) {
  u8 m[32];
  u32 k = 6;
  k += tlv16(m + k, 0, RG_COMP_ID);
  k += tlv(m + k, 1, 0, 0);
  k += tlv(m + k, 2, 0, 0);
  k += tlv(m + k, 3, 0, 0);
  m[0] = 0x40;
  m[1] = 0x40;
  wbe16(m + 2, k);
  wbe16(m + 4, 0x5200);
  return l_write(fd, m, k) == (long)k;
}

/* the feed: TCP to RGHOOK_FEED, messages as they come (a message may arrive in pieces) */
static u8 rge_buf[70000];
static void *rge_feed(void *a) {
  (void)a;
  const char *e = getenv("RGHOOK_FEED");
  u32 ip[4] = { 10, 0, 2, 2 }, port = 5299;
  if (e && *e) {
    u32 q = 0, v = 0;
    for (const char *p = e;; p++) {
      if (*p >= '0' && *p <= '9')
        v = v * 10 + (u32)(*p - '0');
      else {
        if (q < 4)
          ip[q] = v;
        else
          port = v;
        q++;
        v = 0;
        if (!*p)
          break;
      }
    }
  }
  struct {
    u16 family, port;
    u8 addr[4], zero[8];
  } sa;
  memset(&sa, 0, sizeof sa);
  sa.family = 2; /* AF_INET */
  sa.port = (u16)((port >> 8 & 0xff) | (port & 0xff) << 8);
  for (u32 i = 0; i < 4; i++)
    sa.addr[i] = (u8)ip[i];
  char b[96];
  snprintf(b, sizeof b, "entry: feed %u.%u.%u.%u:%u, pid %d\n", ip[0], ip[1], ip[2], ip[3], port, getpid());
  log_text(b);
  for (;;) {
    int fd = socket(2, 1, 0);
    if (fd < 0 || connect(fd, &sa, sizeof sa) != 0) {
      if (fd >= 0)
        r_close(fd);
      usleep(2000000);
      continue;
    }
    log_text("entry: phone connected, StartRouteGuidanceUpdates sent\n");
    rge_send_start(fd);
    u32 have = 0;
    for (;;) {
      long r = l_read(fd, rge_buf + have, sizeof rge_buf - have);
      if (r <= 0)
        break;
      have += (u32)r;
      u32 i = 0;
      while (have - i >= 6) {
        if (rge_buf[i] != 0x40 || rge_buf[i + 1] != 0x40) { /* out of step: look for the next start */
          i++;
          continue;
        }
        u32 ml = be16(rge_buf + i + 2);
        if (ml < 6) {
          i++;
          continue;
        }
        if (have - i < ml)
          break;
        rge_message(rge_buf + i, ml);
        i += ml;
      }
      if (i) {
        memmove(rge_buf, rge_buf + i, have - i);
        have -= i;
      }
      if (have == sizeof rge_buf)
        have = 0;
    }
    r_close(fd);
    log_text("entry: phone gone\n");
    usleep(2000000);
  }
  return 0;
}

__attribute__((constructor)) static void rge_init(void) {
  if (inited)
    return;
#ifdef RGE_CINEMO
  /* Entry Evo: the Linux defaults for the log and the route record, FIRST of all. rgc_safety() sets them too, but it runs
     after this constructor (and only in CARPLAY), while rg_clear() below already needs RGHOOK_PPS: since release-2.0.0-beta
     rg_clear() CLAIMS the session (symlink + rename) and log_text() opens the log once - with the QNX defaults it tried
     /var/iap/... (ENOENT on this unit), the claim failed and the log stayed closed (bench, 2026-12-14). */
  if (!getenv("RGHOOK_LOG"))
    setenv("RGHOOK_LOG", "/dev/shm/carplay-advanced-rghook.log", 1);
  if (!getenv("RGHOOK_PPS"))
    setenv("RGHOOK_PPS", "/dev/shm/carplay-advanced-routeguidance", 1);
#endif
  void *c = dlopen("libc.so.6", 2);
  if (!c)
    return;
  l_read = (long (*)(int, void *, size_t))dlsym(c, "read");
  l_write = (long (*)(int, const void *, size_t))dlsym(c, "write");
  l_open = (int (*)(const char *, int, ...))dlsym(c, "open");
  l_clock = (int (*)(int, struct rg_ts *))dlsym(c, "clock_gettime");
  if (!l_clock) /* EGLIBC 2.15 keeps it in librt (libc has it from 2.17 on) */
    l_clock = (int (*)(int, struct rg_ts *))dlsym(dlopen("librt.so.1", 2), "clock_gettime");
  if (!l_read || !l_write || !l_open || !l_clock)
    return;
  r_read = l_read;
  r_write = l_write;
  r_open = rge_open;
  r_close = (int (*)(int))dlsym(c, "close");
  r_unlink = (int (*)(const char *))dlsym(c, "unlink");
  r_rename = (int (*)(const char *, const char *))dlsym(c, "rename"); /* rg_clear() renames the claim: NULL here was a SIGSEGV in the
                                                                         constructor on the unit (entrynav2 + release-2.0.0-beta) */
  r_clock = rge_clock;
  inited = 1; /* rghook.c's QNX init() is not run */
  rg_start_ms = rg_now_ms();
  /* Entry Evo: CARPLAY.service has PermissionsStartOnly=yes, so its ExecStartPre/Post commands (49 here, as root) inherit
     LD_PRELOAD and load this library too. rg_clear() CLAIMS the session file (symlink + rename). Done by root first, CARPLAY
     (user carplay) can neither replace it (EPERM on rename over a root file) nor write a log root created (bench 2026-12-14).
     Outside CARPLAY (and outside the selftest) the library therefore does nothing at all here. */
#ifdef RGE_CINEMO
  {
    /* is this process CARPLAY (or the selftest)? read /proc/self/comm with the pointers set above */
    static char comm[32];
    int n = -1, fd = l_open("/proc/self/comm", 0);
    if (fd >= 0) {
      n = (int)l_read(fd, comm, sizeof comm - 1);
      if (n >= 0)
        comm[n] = 0;
      r_close(fd);
    }
    int active = (n > 0 && (!strcmp(comm, "CARPLAY\n") || !strcmp(comm, "CARPLAY"))) || getenv("RGCINEMO_SELFTEST");
    if (!active)
      return;
  }
#endif
  rg_clear();
  if (getenv("RGHOOK_NO_FEED"))
    return;
#ifdef RGE_CINEMO
  if (!getenv("RGHOOK_FEED")) /* inside CARPLAY the messages come from Cinemo (rgcinemo.c); the TCP feed only when asked for */
    return;
#endif
  int t;
  pthread_create(&t, 0, rge_feed, 0);
}
