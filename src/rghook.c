/* rghook.c: CarPlay route guidance for the NBT Evo's iAP2 stack (QNX mm-ipod, "Media 1.0.70", 2017), which predates it.
   LD_PRELOAD into mm-ipod. Only read()/write() on the iAP2 transport descriptor are touched (found by its first iAP2 bytes,
   or $RGHOOK_DEV). The driver itself is not changed:

   outgoing  IdentificationInformation (0x1D01): adds 0x5200/0x5203 to MessagesSentByAccessory, 0x5201/0x5202/0x5204 to
             MessagesReceivedFromDevice and a RouteGuidanceDisplayComponent (param 30), then fixes lengths and checksums.
   inject    StartRouteGuidanceUpdates (0x5200) once IdentificationAccepted (0x1D02) arrives. The packet takes the next link
             sequence number; every later packet of the driver is renumbered (+delta) and every acknowledgement number the phone
             sends back is shifted (-delta), so both ends see a gap-free link.
   incoming  packets are buffered and handed to the driver whole (fields can be rewritten safely). RouteGuidanceUpdate (0x5201),
             RouteGuidanceManeuverUpdate (0x5202) and LaneGuidanceInformation (0x5204) are decoded: the current state goes to
             $RGHOOK_PPS (default /var/iap/pps/routeguidance, RG_PPS below; PPS-style "key::value" lines), every
             message to $RGHOOK_LOG.

   kombi     librghook-kombi.so only (built with RGHOOK_KOMBI, installed as librghook.so on cars with an Ethernet KOMBI: G-series,
             J29): the same guidance also goes to the KOMBI's route-guidance service, from a worker thread (rgkombi.cpp, kombi.h);
             rg_view_get() below hands it the state under st_lock. The plain librghook.so (MOST cars) has no network code.
   chs       librghook-chs.so only (built with RGHOOK_CHS, EXPERIMENTAL): the guidance goes to the clusterhud service as semantic
             content (rgchs.c, with the clusterhud client library compiled in), which draws it on every display the car has;
             this build draws nothing itself. The routeguidance file is written as in every build.

   Parameter layout: same as the community implementation for VW/Audi MIB2 (github.com/WaylandAce/mib2q-carplay-rgi, rgd_tlv.h). */
#include "rgview.h"
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef unsigned long size_t;
typedef int s32;
typedef short s16;
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
extern int snprintf(char *, unsigned long, const char *, ...);
extern char *getenv(const char *);
extern void *memcpy(void *, const void *, unsigned long);
extern void *memset(void *, int, unsigned long);
extern void *memmove(void *, const void *, unsigned long);
extern int strcmp(const char *, const char *);
extern unsigned long strlen(const char *);
extern int sched_yield(void);
extern int getpid(void);
extern int symlink(const char *, const char *);
/* Freestanding QNX build; host harnesses use their libc's thread-local errno accessor. */
#if defined(__APPLE__)
extern int *__error(void);
#define RG_ERRNO (*__error())
#elif defined(__linux__)
extern int *__errno_location(void);
#define RG_ERRNO (*__errno_location())
#else
extern int *__get_errno_ptr(void);
#define RG_ERRNO (*__get_errno_ptr())
#endif
static void *libc(const char *n) {
  return dlsym(dlopen("libc.so.3", 2), n);
}
static long (*r_read)(int, void *, size_t);
static long (*r_write)(int, const void *, size_t);
static int (*r_open)(const char *, int, ...);
static int (*r_close)(int);
static int (*r_unlink)(const char *);
static int (*r_rename)(const char *, const char *);

#define RG_COMP_ID 0x0F0E /* identifier of our RouteGuidanceDisplayComponent (unique among the head unit's components) */
/* Complete snapshots stay in RAM; only their owning session alias is atomically renamed on disk (QNX RAM rename is EXDEV). */
#define RG_PPS "/var/iap/pps/routeguidance"
#define SYN        0x80
#define ACK        0x40
static int transport_fd = -1, logfd = -2, ctl_sess = -1, inited, injected;
static u32 delta, last_out_seq, last_in_seq;
static volatile int lock_word;
/* Sleeps instead of spinning: mm-ipod's threads have different fixed priorities, and a higher one looping on sched_yield() never let
   the holder (the reader thread, writing StartRouteGuidanceUpdates under the lock) run again: mm-ipod at 100% CPU, link stalled. */
extern int usleep(unsigned);
static void lock(void) {
  while (__atomic_exchange_n(&lock_word, 1, __ATOMIC_ACQUIRE))
    usleep(1000);
}
static void unlock(void) {
  __atomic_store_n(&lock_word, 0, __ATOMIC_RELEASE);
}
/* the decoded state (st) between the reader thread (on_rg) and the KOMBI worker (rg_view_get) */
static volatile int st_word;
static void st_lock(void) {
  while (__atomic_exchange_n(&st_word, 1, __ATOMIC_ACQUIRE))
    usleep(1000);
}
static void st_unlock(void) {
  __atomic_store_n(&st_word, 0, __ATOMIC_RELEASE);
}
/* write() on the other fds goes to the next one in the chain, not straight to libc: librghook.so comes FIRST in LD_PRELOAD (the
   CarPlayMenu plugin's script, src/cpm.cpp), and a library preloaded after it may need to see those writes. QNX libc has no useful
   RTLD_NEXT: the next one is looked up in the LD_PRELOAD libraries after this one (dlsym on each one's handle). */
long write(int, const void *, size_t);
static void *next_sym(const char *n, void *self) {
  const char *e = getenv("LD_PRELOAD");
  char path[256];
  int seen = 0;
  while (e && *e) {
    unsigned k = 0;
    while (e[k] && e[k] != ':' && k + 1 < sizeof path) {
      path[k] = e[k];
      k++;
    }
    path[k] = 0;
    e += k;
    if (*e == ':')
      e++;
    if (!k)
      continue;
    if (!seen) {
      unsigned m = 0;
      while (path[m])
        m++;
      if (m >= 12 && !strcmp(path + m - 12, "librghook.so"))
        seen = 1;
      continue;
    }
    void *h = dlopen(path, 2);
    void *f = h ? dlsym(h, n) : 0;
    if (f && f != self)
      return f;
  }
  return libc(n);
}
/* ---- "Restart CarPlay" asked from the menu (1.4.4) -----------------------------------------------------------------------------------
   The menu plugin runs in HmiMain3D, which may not be allowed to signal mm-ipod (EPERM: in the car the button restarted nothing, and
   1.4.1's reboot from the HMI did nothing either). This library is inside mm-ipod (with "CarPlay directions in HUD"), and a process
   may always signal itself. So the plugin also writes RG_RESTART_REQ, "CPR1 <ms>" (CLOCK_MONOTONIC, the same clock in every process),
   and a thread here, started with the iAP2 link, looks at it every 300 ms: a request made after this mm-ipod started and less than
   10 s old ends it (SIGTERM, SIGKILL 2 s later if it is still there), and Connectivity starts the next session. Everything is looked up
   in libc at run time (nothing new is linked); without it (the computer's tests) there is no thread. */
#define RG_RESTART_REQ "/dev/shmem/carplaymenu-cprestart"
struct rg_ts {
  long sec, nsec;
};
static int (*r_clock)(int, struct rg_ts *);
static u32 rg_start_ms;
static u32 rg_now_ms(void) {
  struct rg_ts t = { 0, 0 };
  if (!r_clock || r_clock(2 /* CLOCK_MONOTONIC */, &t) != 0)
    return 0;
  return (u32)(t.sec * 1000 + t.nsec / 1000000);
}
/* 1 = the request text c asks this mm-ipod (started at start, now = now) to end */
int rg_restart_due(const char *c, u32 start, u32 now) {
  if (!c || c[0] != 'C' || c[1] != 'P' || c[2] != 'R' || c[3] != '1' || c[4] != ' ')
    return 0;
  u32 ms = 0, nd = 0;
  for (const char *q = c + 5; *q >= '0' && *q <= '9' && nd < 10; q++, nd++)
    ms = ms * 10 + (u32)(*q - '0');
  return nd && (int)(ms - start) > 0 && (int)(now - ms) >= 0 && (int)(now - ms) < 10000;
}
static void log_text(const char *s);
int rg_file_read(const char *path, char *buf, unsigned cap);
int rg_lower_priority(int max);
static void pos_watch(u32 now);
/* ---- the link's state for the drop recorder (1.5.4, src/droplog.h in the HMI) --------------------------------------------------------
   Why a CarPlay session ended is not visible in rghook.log: mm-ipod is gone by then. So the iAP2 link is counted here as it passes and
   the counts are written every 300 ms to RG_LINK (RAM, one fixed record in place, one write()); the HMI's recorder reads what
   the last one said once this mm-ipod has ended. Counting is a few additions in read() / write(), the file is restart_watch's work; only
   a new read / write error writes it at once, since the end may follow within the second. Packets seen again (a sequence number not
   beyond the highest one) were sent again by their sender: the other side's acknowledgement did not come. */
#define RG_LINK "/dev/shmem/carplaymenu-link"
#define RG_LINK_SIZE 256
static struct {
  volatile u32 last_in, last_out; /* rg_now_ms of the last bytes */
  volatile u32 wait;              /* since when a packet of the car has had no answer (an idle link is not a dead one); 0 = none waits */
  volatile u32 in, out;           /* packets with a payload, the ones seen again included */
  volatile u32 again_in, again_out, eak_in, eak_out, rst_in, rst_out;
  volatile u32 err_rd, err_wr, empty; /* the last errno of a failed read / write (not EAGAIN, EINTR); reads that gave 0 bytes */
  volatile u32 offers;                /* 1 = the car offered its position: the session over Wi-Fi, not the Bluetooth one before it */
  u32 max_in, max_out, have_in, have_out;
} lk;
static int *(*r_errno)(void);
static u32 rg_pid, lk_quiet;
static volatile u32 st_rs; /* the route state the iPhone sent last */
/* one packet header; out = from the car */
static void link_packet(const u8 *pk, u32 ln, int out) {
  u8 c = pk[4];
  u32 *max = out ? &lk.max_out : &lk.max_in, *have = out ? &lk.have_out : &lk.have_in;
  if (c & 0x20)
    (*(out ? &lk.eak_out : &lk.eak_in))++;
  if (c & 0x10)
    (*(out ? &lk.rst_out : &lk.rst_in))++;
  if (c & 0x80) { /* SYN: the numbering starts here */
    *max = pk[5];
    *have = 1;
    return;
  }
  if (ln <= 9)
    return;
  (*(out ? &lk.out : &lk.in))++;
  if (out && !lk.wait)
    lk.wait = rg_now_ms();
  u32 d = (pk[5] - *max) & 0xff;
  if (*have && (!d || d >= 128))
    (*(out ? &lk.again_out : &lk.again_in))++;
  else {
    *max = pk[5];
    *have = 1;
  }
}
/* the record: "LNK1" and the numbers droplog.h Link reads in this order; NULs to its end */
int link_text(char *b, u32 now) {
  memset(b, 0, RG_LINK_SIZE);
  return snprintf(b, RG_LINK_SIZE, "LNK1 %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n", rg_pid, rg_start_ms, now, lk.last_in,
                  lk.last_out, lk.wait, lk.in, lk.out, lk.again_in, lk.again_out, lk.eak_in, lk.eak_out, lk.rst_in, lk.rst_out, lk.err_rd, lk.err_wr,
                  lk.empty, lk.offers, st_rs);
}
static void link_write(void) {
  char b[RG_LINK_SIZE];
  if (!rg_pid)
    return;
  link_text(b, rg_now_ms());
  int fd = r_open(RG_LINK, 0x101 /* O_WRONLY | O_CREAT */, 0666);
  if (fd < 0)
    return;
  r_write(fd, b, sizeof b);
  r_close(fd);
}
/* what a read() / write() on the transport gave; the caller's errno stays as it was */
static void link_io(long r, int out) {
  if (r > 0) {
    *(out ? &lk.last_out : &lk.last_in) = rg_now_ms();
    if (!out)
      lk.wait = 0; /* every packet is acknowledged, so any bytes are an answer */
    return;
  }
  if (!r) {
    if (!out)
      lk.empty++;
    return;
  }
  int *e = r_errno ? r_errno() : 0, was = e ? *e : 0;
  volatile u32 *last = out ? &lk.err_wr : &lk.err_rd;
  if (!e || was == 11 /* EAGAIN */ || was == 4 /* EINTR */ || *last == (u32)was)
    return;
  *last = (u32)was;
  link_write();
  *e = was;
}
/* every 300 ms (the recorder reads once a second: slower would show as seconds without packets): the record, and a line when the
   iPhone has not answered for 10 s although the car sent something */
static void link_watch(u32 now) {
  char b[112];
  link_write();
  u32 in = lk.last_in, since = lk.wait;
  int quiet = in && since && (int)(now - since) >= 10000;
  if (quiet && !lk_quiet) {
    snprintf(b, sizeof b, "link: t=%u s, nothing from the iPhone for %u s\n", (now - rg_start_ms) / 1000, (now - in) / 1000);
    log_text(b);
  } else if (!quiet && lk_quiet) {
    snprintf(b, sizeof b, "link: t=%u s, the iPhone answers again\n", (now - rg_start_ms) / 1000);
    log_text(b);
  }
  lk_quiet = (u32)quiet;
}
static void *restart_watch(void *a) {
  (void)a;
  rg_lower_priority(10);
  int (*k)(int, int) = (int (*)(int, int))libc("kill");
  int (*gp)(void) = (int (*)(void))libc("getpid");
  int (*sl)(unsigned) = (int (*)(unsigned))libc("usleep");
  if (!k || !gp || !sl)
    return 0;
  rg_pid = (u32)gp();
  for (;;) {
    link_watch(rg_now_ms());
    sl(300000);
    pos_watch(rg_now_ms());
    char b[48];
    if (rg_file_read(RG_RESTART_REQ, b, sizeof b) > 0 && rg_restart_due(b, rg_start_ms, rg_now_ms())) {
      char m[96];
      snprintf(m, sizeof m, "restart: asked by the menu (Restart CarPlay): mm-ipod pid %d ends (SIGTERM)\n", gp());
      log_text(m);
      k(gp(), 15);
      sl(2000000);
      log_text("restart: still running 2 s after SIGTERM: SIGKILL\n");
      k(gp(), 9);
    }
  }
  return 0;
}
static void restart_watch_once(void) {
  static volatile int done;
  if (__atomic_exchange_n(&done, 1, __ATOMIC_ACQ_REL))
    return;
  int (*pc)(int *, const void *, void *(*)(void *), void *) = (int (*)(int *, const void *, void *(*)(void *), void *))libc(
      "pthread_create");
  int t;
  if (!pc || !r_clock || pc(&t, 0, restart_watch, 0) != 0)
    log_text("restart: no watcher thread: Restart CarPlay works only where the HMI may signal mm-ipod, a silent position feed is not restarted\n");
}

static void rg_clear(void);
static void init(void) {
  if (inited)
    return;
  inited = 1;
  r_read = libc("read");
  r_write = next_sym("write", (void *)write);
  r_open = libc("open");
  r_close = libc("close");
  r_unlink = libc("unlink");
  r_rename = libc("rename");
  r_clock = (int (*)(int, struct rg_ts *))libc("clock_gettime");
  r_errno = (int *(*)(void))libc("__get_errno_ptr");
  rg_start_ms = rg_now_ms();
  rg_clear();
}
static volatile int log_opening;
static void log_text(const char *s) {
  if (logfd == -2) { /* opened (and truncated) once: the KOMBI / MOST worker may log first, with the route guidance thread */
    while (__atomic_exchange_n(&log_opening, 1, __ATOMIC_ACQUIRE))
      usleep(1000);
    if (logfd == -2) {
      const char *p = getenv("RGHOOK_LOG");
      logfd = r_open(p ? p : "/var/iap/rghook.log", 0x301, 0644);
    }
    __atomic_store_n(&log_opening, 0, __ATOMIC_RELEASE);
  }
  if (logfd >= 0)
    r_write(logfd, s, strlen(s));
}
/* A switch file in the plugin's settings folder ($RGHOOK_CFG in tests; /var may not be linked yet when mm-ipod starts): 1 = present. */
static int cfg_switch(const char *name) {
  init();
  const char *cfg = getenv("RGHOOK_CFG");
  for (int i = 0; i < 3; i++) {
    const char *d = i == 0 ? cfg : i == 1 ? "/var/opt/hmi/data/rw/carplaymenu" : "/fs/sda1/opt/hmi/data/ID5/carplaymenu";
    if (!d || !*d)
      continue;
    char p[192];
    snprintf(p, sizeof p, "%s/%s", d, name);
    int fd = r_open(p, 0);
    if (fd >= 0) {
      r_close(fd);
      return 1;
    }
  }
  return 0;
}
/* A switch file's first word (printable, no spaces) into out (cap bytes); 1 if there was one. Same folders as cfg_switch. */
static int cfg_word(const char *name, char *out, u32 cap) {
  init();
  const char *cfg = getenv("RGHOOK_CFG");
  for (int i = 0; i < 3; i++) {
    const char *d = i == 0 ? cfg : i == 1 ? "/var/opt/hmi/data/rw/carplaymenu" : "/fs/sda1/opt/hmi/data/ID5/carplaymenu";
    if (!d || !*d)
      continue;
    char p[192], b[96];
    snprintf(p, sizeof p, "%s/%s", d, name);
    int fd = r_open(p, 0);
    if (fd < 0)
      continue;
    long n = r_read(fd, b, sizeof b - 1);
    r_close(fd);
    long a = 0, e;
    while (a < n && (b[a] == ' ' || b[a] == '\t' || b[a] == '\r' || b[a] == '\n'))
      a++;
    for (e = a; e < n && b[e] > ' ' && b[e] < 127 && e - a < (long)cap - 1;)
      e++;
    memcpy(out, b + a, (unsigned long)(e > a ? e - a : 0));
    out[e > a ? e - a : 0] = 0;
    return e > a;
  }
  return 0;
}
/* Switch debug_log (or usb_log, the menu's "Save logs to USB"): the per-message lines (every route guidance message,
   the lanes, the control message ids) only with it. Read once. */
int rg_switch(const char *name) {
  return cfg_switch(name);
}
/* "Save logs to USB" in mm-ipod (rgusb.cpp, linked into every build); this stand-in for builds without it (the computer's tests) */
__attribute__((weak)) void rgu_start(void) {
}
int rg_debug_log(void) {
  static volatile int on = -1;
  if (on < 0)
    on = cfg_switch("debug_log") || cfg_switch("usb_log");
  return on;
}
/* Test switch keep_start_marker: the start marker (type 11) stays shown even when the iPhone already lists the first turn after it
   (cur_view). Read once. */
static int keep_start_marker(void) {
  static volatile int on = -1;
  if (on < 0)
    on = cfg_switch("keep_start_marker");
  return on;
}
static u8 checksum(const u8 *b, u32 n) {
  u32 s = 0;
  while (n--)
    s += *b++;
  return (u8)(0x100 - (s & 0xff));
}
static u16 be16(const u8 *p) {
  return (u16)(p[0] << 8 | p[1]);
}
static void wbe16(u8 *p, u32 v) {
  p[0] = (u8)(v >> 8);
  p[1] = (u8)v;
}

/* ---------------- identification patch ---------------- */
static u32 tlv(u8 *o, u32 id, const void *d, u32 n) {
  wbe16(o, 4 + n);
  wbe16(o + 2, id);
  if (n)
    memcpy(o + 4, d, n);
  return 4 + n;
}
static u32 tlv16(u8 *o, u32 id, u32 v) {
  u8 b[2];
  wbe16(b, v);
  return tlv(o, id, b, 2);
}
static u32 rg_component(u8 *o) {
  u8 in[256];
  u32 k = 0;
  static const char nm[] = "Head-Up Display";
  k += tlv16(in + k, 0, RG_COMP_ID);
  k += tlv(in + k, 1, nm, sizeof nm); /* identifier, name (UTF-8, NUL-terminated) */
  k += tlv16(in + k, 2, 0x100);
  k += tlv16(in + k, 3, 0x100);
  k += tlv16(in + k, 4, 0x100);
  k += tlv16(in + k, 5, 0x100); /* max road/destination/after-road/description lengths */
  k += tlv16(in + k, 6, 6);     /* max guidance maneuver storage */
  k += tlv16(in + k, 7, 0x100);
  k += tlv16(in + k, 8, 6); /* lane guidance description length, storage */
  return tlv(o, 30, in, k);
}
/* CarPlay Ultra check (test switch cp_theme): a car maker's theme asset identifier, as LIVI sends it (iap2-csm identification.rs:
   ThemeAssetIdentifier, param 6 of WirelessCarPlayTransportComponent (24) and USBHostTransportComponent (16)). The switch may hold
   LIVI's "id:version:sdk" form; only the id goes here (version and SDK belong to CarPlayStartSession 0x4301, which this 2017 stack
   never sends: it starts wireless CarPlay with AccessoryWiFiConfigurationInformation). Read at each identification. */
static char ident_theme[64];
static char ident_ids[160]; /* the top-level parameter ids of the last identification, for the log */
static u32 ident_themed;    /* CarPlay transport groups that got the theme id (0: the identification has neither 24 nor 16) */
static u32 theme_group(const u8 *g, u32 ln, u8 *out) {
  u32 o = 4, j = 4;
  while (j + 4 <= ln) {
    u32 l2 = be16(g + j);
    if (l2 < 4 || j + l2 > ln)
      break;
    if (be16(g + j + 2) != 6) { /* an old theme id goes; ours is added at the end */
      memcpy(out + o, g + j, l2);
      o += l2;
    }
    j += l2;
  }
  o += tlv(out + o, 6, ident_theme, (u32)strlen(ident_theme) + 1); /* UTF-8, NUL-terminated like the names */
  wbe16(out, o);
  wbe16(out + 2, be16(g + 2));
  return o;
}
/* msg = control message (40 40 len id params); returns new length (written to out) */
static u32 patch_ident(const u8 *msg, u32 n, u8 *out) {
  u32 o = 6, i = 6, have = 0, k = 0;
  memcpy(out, msg, 6);
  ident_theme[0] = 0;
  if (cfg_word("cp_theme", ident_theme, sizeof ident_theme))
    for (u32 c = 0; ident_theme[c]; c++)
      if (ident_theme[c] == ':')
        ident_theme[c] = 0; /* "id:version:sdk": the id */
  ident_ids[0] = 0;
  ident_themed = 0;
  while (i + 4 <= n) {
    u32 ln = be16(msg + i), id = be16(msg + i + 2);
    if (ln < 4 || i + ln > n)
      break;
    if (k < sizeof ident_ids - 8)
      k += (u32)snprintf(ident_ids + k, sizeof ident_ids - k, " %u", id);
    if (id == 30)
      have = 1;
    if (ident_theme[0] && (id == 24 || id == 16)) {
      o += theme_group(msg + i, ln, out + o);
      ident_themed++;
      i += ln;
      continue;
    }
    if (id == 6 || id == 7) {
      static const u16 snd[] = { 0x5200, 0x5203 }, rcv[] = { 0x5201, 0x5202, 0x5204 };
      const u16 *a = id == 6 ? snd : rcv;
      u32 na = id == 6 ? 2 : 3;
      memcpy(out + o, msg + i, ln);
      u32 add = 0;
      for (u32 j = 0; j < na; j++) {
        u32 dup = 0;
        for (u32 q = 4; q + 1 < ln; q += 2)
          if (be16(msg + i + q) == a[j])
            dup = 1;
        if (!dup) {
          wbe16(out + o + ln + add, a[j]);
          add += 2;
        }
      }
      wbe16(out + o, ln + add);
      o += ln + add;
    } else {
      memcpy(out + o, msg + i, ln);
      o += ln;
    }
    i += ln;
  }
  if (!have)
    o += rg_component(out + o);
  wbe16(out + 2, o);
  return o;
}

/* ---------------- route guidance decode ---------------- */
/* iOS sends the maneuvers (0x5202) and the lane sets (0x5204) of the whole route, each index once (CarPlay keeps what it has sent
   and does not send it again: mib2q-carplay-rgi, rgd_tlv.h / rgd_hook.c), in increasing order and long before they are needed. They
   are kept by their index (1.3.1). Before, they went into index % 32 / % 8 slots: on a longer route a later index took the slot of
   the current one, so the arrow came from another maneuver, and a lane set that came again took its slot back from the later one:
   the lane row went on and off. A new index takes a free slot, else the one needed least (key_slot). */
#define RG_MANS     128
#define RG_LANESETS 48
struct rgs_man {
  u32 used, idx, type, dist, side, jtype, nang;
  s32 exit_angle;
  u32 angle_src; /* exit_angle: 0 the iPhone's (field 11), 1 the description's clock direction, 2 the exit number on the junction */
  s16 ang[8];
  char road[128], desc[128], exit[16];
};
struct rgs_lanes {
  u32 used, idx, n;
  struct {
    u32 pos, status, na;
    s32 hl;
    s16 ang[4];
  } l[8];
};
static struct {
  u32 route_state, maneuver_state, dist, dist_units, rem, rem_units, eta, cur_idx, has_cur, next_idx, has_next, after_idx, has_after;
  char road[128], dest[128], dist_s[32], rem_s[32], src[64];
  struct rgs_man man[RG_MANS];
  /* lane guidance: RouteGuidanceUpdate 16 LaneGuidanceIndex, 18 LaneGuidanceShowing; LaneGuidanceInformation (0x5204) sets, by index */
  u32 lane_idx, has_lane_idx, lane_show, has_lane_show;
  struct rgs_lanes lanes[RG_LANESETS];
} st;
static const struct rgs_man no_man; /* a maneuver not received (all zero) */
struct rgs_key {
  u32 used, idx;
};
#define KEY_AT(base, size, i) ((struct rgs_key *)((u8 *)(base) + (size) * (i)))
static int key_find(void *base, u32 n, u32 size, u32 idx) {
  for (u32 i = 0; i < n; i++)
    if (KEY_AT(base, size, i)->used && KEY_AT(base, size, i)->idx == idx)
      return (int)i;
  return -1;
}
/* The slot for index idx: its own, a free one, else one already passed (the lowest index below the current one: iOS counts on, and
   a new route sends its own again), else the farthest ahead if idx is nearer than it. -1 = not kept (idx is farther than all, or
   behind the current one). The current index and the one after it are never taken. */
static int key_slot(void *base, u32 n, u32 size, u32 idx, int has_cur, u32 cur, int has_next, u32 next) {
  int f = key_find(base, n, size, idx), passed = -1, ahead = -1;
  if (f >= 0)
    return f;
  for (u32 i = 0; i < n; i++) {
    const struct rgs_key *k = KEY_AT(base, size, i);
    if (!k->used)
      return (int)i;
    if ((has_cur && k->idx == cur) || (has_next && k->idx == next))
      continue;
    if (has_cur && k->idx < cur) {
      if (passed < 0 || k->idx < KEY_AT(base, size, passed)->idx)
        passed = (int)i;
    } else if (ahead < 0 || k->idx > KEY_AT(base, size, ahead)->idx)
      ahead = (int)i;
  }
  if (passed >= 0)
    return passed;
  if (has_cur && idx < cur)
    return -1; /* behind the current one */
  return ahead >= 0 && idx < KEY_AT(base, size, ahead)->idx ? ahead : -1;
}
static const struct rgs_man *man_get(u32 idx) {
  int i = key_find(st.man, RG_MANS, sizeof st.man[0], idx);
  return i >= 0 ? &st.man[i] : &no_man;
}
static const struct rgs_lanes *lanes_get(u32 idx) {
  int i = key_find(st.lanes, RG_LANESETS, sizeof st.lanes[0], idx);
  return i >= 0 ? &st.lanes[i] : 0;
}
static void cpstr(char *d, u32 cap, const u8 *s, u32 n) {
  u32 k = 0;
  while (k < n && k + 1 < cap && s[k]) {
    d[k] = (char)s[k];
    k++;
  }
  d[k] = 0;
}
static u32 uint_be(const u8 *p, u32 n) {
  u32 v = 0;
  for (u32 i = 0; i < n && i < 4; i++)
    v = v << 8 | p[n > 4 ? n - 4 + i : i];
  return v;
} /* BE, low 32 bits */
/* To the nearest 10 and 50. Functions of their own, never inlined: "v < 100 ? ... / 10 * 10 : ... / 50 * 50" became one remainder by a
   variable with Apple clang 17 (__aeabi_uidivmod, not in the car's libc: mm-ipod would not load the library). */
static __attribute__((noinline)) u32 to10(u32 v) {
  return (v + 5) / 10 * 10;
}
static __attribute__((noinline)) u32 to50(u32 v) {
  return (v + 25) / 50 * 50;
}
/* The distance in the iPhone's units, from metres (for a maneuver the iPhone sent no distance text for yet; cur_view). Units: 0 km,
   1 mi, 2 m, 3 yd, 4 ft. Integer only (no soft-float in the car's libc): one decimal for km and mi. */
static void fmt_dist(char *o, u32 cap, u32 m, u32 units) {
  if (units == 1 || units == 3 || units == 4) {
    u32 ft = (m * 3281 + 500) / 1000, yd = (m * 1094 + 500) / 1000;
    if (units == 3 && yd < 500)
      snprintf(o, cap, "%u yd", yd < 100 ? to10(yd) : to50(yd));
    else if (units != 3 && ft < 1000)
      snprintf(o, cap, "%u ft", ft < 100 ? to10(ft) : to50(ft));
    else {
      u32 t = (m * 10 + 804) / 1609; /* tenths of a mile, rounded */
      snprintf(o, cap, "%u.%u mi", t / 10, t % 10);
    }
  } else if (m < 1000)
    snprintf(o, cap, "%u m", m < 100 ? to10(m) : to50(m));
  else {
    u32 t = (m + 50) / 100;
    snprintf(o, cap, "%u.%u km", t / 10, t % 10);
  }
}
/* The maneuver to show and its distance (issue #9, F25 X3: "the first direction after a reroute feels missed"). After a reroute the
   iPhone's current list (0x5201 field 13) is [0, 1]: the start marker (type 11, 0 m) and the first real turn; it moves on to [1, 2]
   only later, so the HUD showed the start marker, sometimes twice, instead of the turn. When the current maneuver is the start
   marker, the car is at it (30 m or less) and the iPhone already lists, and has sent, the next one, that one is shown: with its step
   length (0x5202 field 5, from the start marker to it) as the distance, in the iPhone's units, or with the iPhone's own distance when
   the step length is unknown. Test switch keep_start_marker: the start marker as before. Called under st_lock (or from on_rg). */
static u32 cur_view(u32 *dist, char *ds, u32 cap) {
  const struct rgs_man *C = man_get(st.cur_idx), *N = man_get(st.next_idx);
  *dist = st.dist;
  snprintf(ds, cap, "%s", st.dist_s);
  if (!st.has_next || st.next_idx == st.cur_idx || !C->used || C->type != 11 || st.dist > 30 || !N->used || N->type == 11 ||
      keep_start_marker())
    return st.cur_idx;
  u32 m = N->dist;
  if (m) {
    *dist = m;
    fmt_dist(ds, cap, m, st.dist_units);
  }
  static u32 logged = 0xffffffff;
  if (rg_debug_log() && logged != (st.cur_idx << 16 | st.next_idx)) {
    logged = st.cur_idx << 16 | st.next_idx;
    char b[120];
    snprintf(b, sizeof b, "RG start marker %u at %u m: showing maneuver %u (type %u, %u m)\n", st.cur_idx, st.dist, st.next_idx,
             N->type, *dist);
    log_text(b);
  }
  return st.next_idx;
}
/* Lanes kept with their maneuver (issue #44: Naver Map on a G30; Yandex Navigator reportedly the same). These apps send the
   lane row with the first update for a turn only, and the next ones (the distance, about once a second) take it away again:
   LaneGuidanceShowing 0, the lane set sent again without lanes, or a lane index with no set. The cluster and the HUD showed the
   row for a moment. The last row the iPhone showed now stays with the maneuver it was shown for (cur_view's) until
   - the iPhone shows a row again (that one replaces it),
   - the current maneuver changes,
   - the distance to the maneuver grows more than LANE_HOLD_UP metres over the lowest one since (passed, or turned away),
   - the route ends (No Route Set, Arrived).
   A row taken away farther than LANE_HOLD_FAR metres before its maneuver is not kept: Apple Maps can show the lanes of a junction
   on the way during a long maneuver and take them away after it. Test switch no_lane_hold (read once): the lanes only while the
   iPhone shows them, as before. lanes_track runs after every message, under st_lock; publish() and rg_view_get() read
   lanes_now(). */
#define LANE_HOLD_UP  50
#define LANE_HOLD_FAR 3000
static struct {
  u32 on;   /* a row is noted for maneuver man */
  u32 kept; /* the iPhone took it away: it is shown in its place */
  u32 man, idx, low;
  struct rgs_lanes set;
} hold;
static int no_lane_hold(void) {
  static volatile int on = -1;
  if (on < 0)
    on = cfg_switch("no_lane_hold");
  return on;
}
/* the row the iPhone shows now (not empty), or 0 */
static const struct rgs_lanes *lanes_live(void) {
  if (!st.has_lane_idx || (st.has_lane_show && !st.lane_show))
    return 0;
  const struct rgs_lanes *S = lanes_get(st.lane_idx);
  return S && S->n ? S : 0;
}
/* the row to show: the iPhone's, else the one kept for the current maneuver; *idx its lane index */
static const struct rgs_lanes *lanes_now(u32 *idx) {
  const struct rgs_lanes *S = lanes_live();
  *idx = st.lane_idx;
  if (!S && hold.on && hold.kept) {
    *idx = hold.idx;
    S = &hold.set;
  }
  return S;
}
static void lanes_track(void) {
  char b[200], ds[32];
  u32 dist = st.dist, cur = st.has_cur ? cur_view(&dist, ds, sizeof ds) : 0;
  const struct rgs_lanes *S = lanes_live();
  const char *end;
  if (no_lane_hold() || !st.has_cur || st.route_state == 0 || st.route_state == 2)
    end = "the route ended";
  else if (S) {
    hold.on = 1;
    hold.kept = 0;
    hold.man = cur;
    hold.idx = st.lane_idx;
    hold.low = dist;
    /* not "hold.set = *S": that copies through __aeabi_memcpy4, which the unit's libc lacks */
    memcpy(&hold.set, S, sizeof hold.set);
    return;
  } else if (!hold.on)
    return;
  else if (cur != hold.man)
    end = "the next maneuver";
  else if (dist > hold.low + LANE_HOLD_UP)
    end = "the distance grew";
  else if (!hold.kept && dist > LANE_HOLD_FAR)
    end = "taken away far before the maneuver";
  else {
    if (dist < hold.low)
      hold.low = dist;
    if (!hold.kept) {
      const struct rgs_lanes *G = lanes_get(st.lane_idx);
      const char *why = !st.has_lane_idx                    ? "no lane index"
                        : st.has_lane_show && !st.lane_show ? "LaneGuidanceShowing 0"
                        : G                                 ? "its lane set without lanes"
                                                            : "no lane set for its index";
      static int said; /* without debug_log: once a session */
      hold.kept = 1;
      if (rg_debug_log() || !said) {
        snprintf(b, sizeof b, "RG lanes %u kept for maneuver %u at %u m: the iPhone took them away (%s; %s)\n", hold.idx, cur, dist,
                 why, st.src[0] ? st.src : "source not named");
        log_text(b);
        said = 1;
      }
    }
    return;
  }
  if (hold.on && hold.kept && rg_debug_log()) {
    snprintf(b, sizeof b, "RG lanes %u of maneuver %u no longer kept: %s\n", hold.idx, hold.man, end);
    log_text(b);
  }
  hold.on = hold.kept = 0;
}
/* Each session owns a different target: a late watcher cannot erase a new route, and RAM never survives a reboot. */
static int route_file(char *out, unsigned cap) {
  const char *base = getenv("RGHOOK_PPS");
  int n = snprintf(out, cap, "%s.%d", base ? base : "/dev/shmem/carplaymenu-routeguidance", getpid());
  return n > 0 && (unsigned)n < cap;
}
static const char *publish_error;
static int publish_errno;
static void publish_fail(const char *op, const char *path, int error, long result, unsigned expected) {
  if (publish_error == op && publish_errno == error)
    return;
  publish_error = op;
  publish_errno = error;
  char b[420];
  snprintf(b, sizeof b, "RG publish %s failed: path=%s errno=%d result=%ld expected=%u\n", op, path, error, result, expected);
  log_text(b);
}
static int route_link(char *out, unsigned cap) {
  const char *p = getenv("RGHOOK_PPS");
  int n = snprintf(out, cap, "%s.carplaymenu.%d", p ? p : RG_PPS, getpid());
  return n > 0 && (unsigned)n < cap;
}
static int session_claimed;
static volatile int watch_state; /* 0 idle, 1 spawning, 2 ready */
static void publish(void) {
  const char *p = getenv("RGHOOK_PPS");
  if (!p)
    p = RG_PPS;
  static u32 sequence;
  static int reported;
  static char previous[176];
  char base[160], file[176], link[192], tmp[196], b[2048];
  if (!route_file(base, sizeof base) || !route_link(link, sizeof link)) {
    publish_fail("path", p, 0, -1, 0);
    return;
  }
  if (!session_claimed || __atomic_load_n(&watch_state, __ATOMIC_ACQUIRE) != 2)
    return;
  snprintf(file, sizeof file, "%s.%u", base, ++sequence);
  snprintf(tmp, sizeof tmp, "%s.tmp", link);
  u32 cur = st.cur_idx, dist = st.dist;
  char ds[32];
  if (st.has_cur)
    cur = cur_view(&dist, ds, sizeof ds);
  else
    snprintf(ds, sizeof ds, "%s", st.dist_s);
  int k =
      snprintf(b, sizeof b,
               "@routeguidance\nroute_state:n:%u\nmaneuver_state:n:%u\ndist_to_maneuver:n:%u\ndist_to_maneuver_units:n:%u\n"
               "dist_to_maneuver_string::%s\ndistance_remaining:n:%u\ndistance_remaining_string::%s\ncurrent_road::%s\ndestination:"
               ":%s\nsource::%s\n",
               st.route_state, st.maneuver_state, dist, st.dist_units, ds, st.rem, st.rem_s, st.road, st.dest, st.src);
  if (st.has_cur) {
    const struct rgs_man *M = man_get(cur);
    /* maneuver_step_length: the maneuver's step length (0x5202 field 5, metres), the HUD effects' range (hud.h) */
    k += snprintf(b + k, sizeof b - k,
                  "maneuver_index:n:%u\nmaneuver_type:n:%u\nmaneuver_exit_angle:n:%d\nmaneuver_driving_side:n:%u\nmaneuver_road::%"
                  "s\nmaneuver_description::%s\nmaneuver_step_length:n:%u\n",
                  cur, M->type, M->exit_angle, M->side, M->road, M->desc, M->dist);
    /* JunctionType (0 intersection, 1 roundabout) and the angles of the junction's roads, for the side roads on the HUD (hudshapes.h) */
    if (M->angle_src) /* not the iPhone's own: where it came from (for the logs; hud.h does not read it) */
      k += snprintf(b + k, sizeof b - k, "maneuver_exit_angle_from::%s\n", M->angle_src == 1 ? "description" : "exit_number");
    k += snprintf(b + k, sizeof b - k, "maneuver_junction_type:n:%u\nmaneuver_junction_angles::", M->jtype);
    for (u32 q = 0; q < M->nang && k < (int)sizeof b - 16; q++)
      k += snprintf(b + k, sizeof b - k, q ? ",%d" : "%d", (int)M->ang[q]);
    k += snprintf(b + k, sizeof b - k, "\n");
  }
  /* The lanes the iPhone shows now, left to right: "status/highlight/angle,angle;..." (status 0 not good, 1 good, 2 preferred;
     highlight 1000 = none; angles as the exit angle, 0 straight on, positive to the right). While it shows them, and after it took
     them away from the same maneuver (lanes_track; lanes_kept names the lane set shown then). */
  if (st.has_lane_idx) {
    k += snprintf(b + k, sizeof b - k, "lane_guidance_index:n:%u\nlane_guidance_showing:n:%u\n", st.lane_idx,
                  st.has_lane_show ? st.lane_show : 1);
    u32 lidx;
    const struct rgs_lanes *S = lanes_now(&lidx);
    if (S && S == &hold.set)
      k += snprintf(b + k, sizeof b - k, "lanes_kept:n:%u\n", lidx);
    if (S) {
      k += snprintf(b + k, sizeof b - k, "lanes::");
      for (u32 q = 0; q < S->n && k < (int)sizeof b - 48; q++) {
        const __typeof__(st.lanes[0].l[0]) *L = &S->l[q];
        k += snprintf(b + k, sizeof b - k, "%s%u/%d/", q ? ";" : "", L->status, (int)L->hl);
        for (u32 a = 0; a < L->na; a++)
          k += snprintf(b + k, sizeof b - k, a ? ",%d" : "%d", (int)L->ang[a]);
      }
      k += snprintf(b + k, sizeof b - k, "\n");
    }
  }
  if (k <= 0 || k >= (int)sizeof b) {
    publish_fail("format", file, 0, k, sizeof b - 1);
    return;
  }
  /* Preserve upstream's unchanged-route fast path: repeated iAP2 messages need no filesystem transaction. */
  static char last[sizeof b];
  static int last_k = -1;
  if (!publish_error && k == last_k) {
    int q = 0;
    while (q < k && last[q] == b[q])
      q++;
    if (q == k)
      return;
  }
  /* QNX /dev/shmem rename returns EXDEV. Commit a complete, unique RAM object through a disk symlink instead. */
  int fd = r_open(file, 0x301, 0644);
  if (fd < 0) {
    publish_fail("open", file, RG_ERRNO, fd, k);
    return;
  }
  long written = r_write(fd, b, (u32)k);
  int error = written < 0 ? RG_ERRNO : 0;
  int closed = r_close(fd), close_error = closed < 0 ? RG_ERRNO : 0;
  if (written != k || closed != 0) {
    publish_fail(written != k ? "write" : "close", file, written != k ? error : close_error, written != k ? written : closed,
                 written != k ? k : 0);
    r_unlink(file);
    return;
  }
  if (r_unlink(tmp) < 0 && RG_ERRNO != 2 /* ENOENT */) {
    publish_fail("unlink temporary link", tmp, RG_ERRNO, -1, 0);
    r_unlink(file);
    return;
  }
  if (symlink(file, tmp) != 0) {
    publish_fail("symlink session", tmp, RG_ERRNO, -1, 0);
    r_unlink(file);
    return;
  }
  if (r_rename(tmp, link) != 0) {
    publish_fail("rename session", link, RG_ERRNO, -1, 0);
    r_unlink(tmp);
    r_unlink(file);
    return;
  }
  memcpy(last, b, (u32)k);
  last_k = k;
  char old[176];
  snprintf(old, sizeof old, "%s", previous);
  snprintf(previous, sizeof previous, "%s", file);
  int cleanup_error = old[0] && r_unlink(old) < 0 ? RG_ERRNO : 0;
  if (cleanup_error && cleanup_error != 2) {
    publish_fail("unlink old snapshot", old, cleanup_error, -1, 0);
    return;
  }
  if (!reported || publish_error) {
    char msg[420];
    snprintf(msg, sizeof msg, "RG publish %s: session=%s snapshot=%s bytes=%d\n", publish_error ? "recovered" : "ready", link, file,
             k);
    log_text(msg);
    reported = 1;
  }
  publish_error = 0;
}
/* LaneGuidanceInformation (0x5204): 1 LaneGuidanceIndex, 2 LaneInformation (one per lane, repeated), 3 description. Inside a
   LaneInformation: 0 position (u16, a new lane), 1 status (u8), 2 angles (s16 each, the TLV repeated or a list), 3 highlight angle (s16,
   1000 = none). Layout: libesoiap2's parseLaneInformation, as read by the community MIB2 implementation (rgd_tlv.c). Kept sorted by
   position, at most 8 lanes and 4 angles each. */
static void on_lanes(u32 idx, const u8 *p, u32 n) {
  u32 i = 0, cur = 0xffffffff;
  char b[200];
  int k, slot = key_slot(st.lanes, RG_LANESETS, sizeof st.lanes[0], idx, st.has_lane_idx, st.lane_idx, 0, 0);
  static struct rgs_lanes spare; /* one not kept: decoded for the log only */
  struct rgs_lanes *S = slot >= 0 ? &st.lanes[slot] : &spare;
  memset(S, 0, sizeof *S);
  S->used = slot >= 0;
  S->idx = idx;
  while (i + 4 <= n) {
    u32 ln = be16(p + i), id = be16(p + i + 2);
    if (ln < 4 || i + ln > n)
      break;
    if (id == 2) {
      const u8 *g = p + i + 4;
      u32 gn = ln - 4, j = 0;
      cur = 0xffffffff;
      while (j + 4 <= gn) {
        u32 sl = be16(g + j), sid = be16(g + j + 2);
        if (sl < 4 || j + sl > gn)
          break;
        const u8 *d = g + j + 4;
        u32 dn = sl - 4;
        if (sid == 0 || cur == 0xffffffff) {
          if (S->n >= 8)
            break;
          cur = S->n++;
          S->l[cur].hl = 1000;
          S->l[cur].pos = sid == 0 && dn ? uint_be(d, dn) : cur;
        }
        if (sid == 1 && dn)
          S->l[cur].status = d[0];
        else if (sid == 2)
          for (u32 q = 0; q + 2 <= dn && S->l[cur].na < 4; q += 2)
            S->l[cur].ang[S->l[cur].na++] = (s16)be16(d + q);
        else if (sid == 3 && dn >= 2)
          S->l[cur].hl = (s16)be16(d);
        j += sl;
      }
    }
    i += ln;
  }
  for (u32 a = 1; a < S->n; a++)
    for (u32 c = a; c && S->l[c - 1].pos > S->l[c].pos; c--) { /* left to right */
      __typeof__(st.lanes[0].l[0]) t = S->l[c];
      S->l[c] = S->l[c - 1];
      S->l[c - 1] = t;
    }
  k = snprintf(b, sizeof b, slot >= 0 ? "lanes %u:" : "lanes %u (not kept):", idx);
  for (u32 q = 0; q < S->n && k < 160; q++) {
    k += snprintf(b + k, sizeof b - k, " %u/%d/", S->l[q].status, (int)S->l[q].hl);
    for (u32 a = 0; a < S->l[q].na; a++)
      k += snprintf(b + k, sizeof b - k, a ? ",%d" : "%d", (int)S->l[q].ang[a]);
  }
  snprintf(b + k, sizeof b - k, "\n");
  if (rg_debug_log())
    log_text(b);
}
/* The exit number in a maneuver description ("Take exit 23B onto I-95": "23B"): the word "exit" followed by a token that starts
   with a digit. "" when there is none ("Take the exit", "exit onto"). */
static void exit_no(const char *d, char *o, u32 cap) {
  o[0] = 0;
  for (u32 i = 0; d[i]; i++) {
    if ((d[i] | 32) != 'e' || (d[i + 1] | 32) != 'x' || (d[i + 2] | 32) != 'i' || (d[i + 3] | 32) != 't')
      continue;
    if (i && (((d[i - 1] | 32) >= 'a' && (d[i - 1] | 32) <= 'z') || (d[i - 1] >= '0' && d[i - 1] <= '9')))
      continue;
    u32 j = i + 4;
    while (d[j] == ' ' || d[j] == '#')
      j++;
    if (d[j] < '0' || d[j] > '9')
      continue;
    u32 k = 0;
    while (((d[j] >= '0' && d[j] <= '9') || ((d[j] | 32) >= 'a' && (d[j] | 32) <= 'z')) && k + 1 < cap)
      o[k++] = d[j++];
    o[k] = 0;
    return;
  }
}
/* ExitInfo text -> the exit number only ("Exit 23B" -> "23B", "23B" -> "23B"); "" when it has no digit */
static void exit_from(char *o, u32 cap, const char *t) {
  exit_no(t, o, cap);
  if (o[0])
    return;
  while (*t == ' ' || *t == '#')
    t++;
  u32 k = 0;
  while (((*t >= '0' && *t <= '9') || ((*t | 32) >= 'a' && (*t | 32) <= 'z')) && k + 1 < cap)
    o[k++] = *t++;
  o[k] = 0;
  if (o[0] < '0' || o[0] > '9')
    o[0] = 0;
}
/* ---- an exit angle the iPhone did not send (1.4.4, ghackt issue #4, 2026-11-21: KakaoNavi on a 2211 F30, HUD-only 1.4.1) ----------------
   The roundabout picture turns by JunctionElementExitAngle (0x5202 field 11). An app that sends none (or 0) got a roundabout drawn
   straight through while the phone showed the 9 or 2 o'clock exit. Only then, and only for the pictures that are drawn by their angle
   (roundabouts: types 6, 7, 28..46 or junction type 1; and 0, 3, 5, drawn by the angle too), the angle is taken from:
     1  the description's clock direction, as Korean navigation apps write it ("9시 방향": 9 o'clock = -90, 2 = +60, 12 = 0) or
        "<n> o'clock"; for a non-roundabout type only with 방향 / 출구 ("direction" / "exit") after it;
     2  roundabout exit n (types 28..46) on the junction's roads (field 10): the n-th road met going round, anticlockwise in right-hand
        traffic (the highest angle first, the entry behind left out), clockwise in left-hand traffic.
   Else it stays 0, as before. */
static int rb_type(u32 t) {
  return t == 6 || t == 7 || (t >= 28 && t <= 46);
}
static int u8at(const char *s, u32 i, u8 a, u8 b, u8 c) {
  return (u8)s[i] == a && (u8)s[i + 1] == b && (u8)s[i + 2] == c;
}
/* 1..12 just before position e (digits, one blank allowed), 0 = none */
static u32 clock_number(const char *s, u32 e) {
  if (e && s[e - 1] == ' ')
    e--;
  u32 v = 0, m = 1, nd = 0;
  while (e && nd < 2 && s[e - 1] >= '0' && s[e - 1] <= '9') {
    v += (u32)(s[e - 1] - '0') * m;
    m = m * 10;
    e--;
    nd++;
  }
  if (!nd || (e && s[e - 1] >= '0' && s[e - 1] <= '9'))
    return 0;
  return v >= 1 && v <= 12 ? v : 0;
}
static int clock_angle(const char *s, int roundabout, int *out) {
  u32 n = 0;
  while (s[n])
    n++;
  for (u32 i = 0; i + 3 <= n; i++) {
    u32 v = 0;
    if (u8at(s, i, 0xEC, 0x8B, 0x9C)) { /* 시 */
      u32 j = i + 3;
      if (j < n && s[j] == ' ')
        j++;
      int dir = j + 6 <= n && ((u8at(s, j, 0xEB, 0xB0, 0xA9) && u8at(s, j + 3, 0xED, 0x96, 0xA5)) || /* 방향 */
                               (u8at(s, j, 0xEC, 0xB6, 0x9C) && u8at(s, j + 3, 0xEA, 0xB5, 0xAC)));  /* 출구 */
      if (roundabout || dir)
        v = clock_number(s, i);
    } else if (i + 7 <= n && s[i] == 'o' && s[i + 1] == '\'' && s[i + 2] == 'c' && s[i + 3] == 'l' && s[i + 4] == 'o' &&
               s[i + 5] == 'c' && s[i + 6] == 'k')
      v = clock_number(s, i);
    else if (i + 9 <= n && s[i] == 'o' && u8at(s, i + 1, 0xE2, 0x80, 0x99) && s[i + 4] == 'c' && s[i + 5] == 'l' &&
             s[i + 6] == 'o' && s[i + 7] == 'c' && s[i + 8] == 'k') /* o’clock */
      v = clock_number(s, i);
    if (v) {
      int a = (int)v * 30;
      *out = a > 180 ? a - 360 : a == 360 ? 0 : a;
      return 1;
    }
  }
  return 0;
}
static int nth_exit(const struct rgs_man *M, u32 nth, int *out) {
  int r[8];
  u32 k = 0;
  for (u32 i = 0; i < M->nang && k < 8; i++)
    if (M->ang[i] > -160 && M->ang[i] < 160) /* not the entry, behind */
      r[k++] = M->ang[i];
  if (!nth || nth > k)
    return 0;
  for (u32 i = 1; i < k; i++) /* the order met going round: right first (anticlockwise), left first in left-hand traffic */
    for (u32 j = i; j > 0 && (M->side == 1 ? r[j] < r[j - 1] : r[j] > r[j - 1]); j--) {
      int t = r[j];
      r[j] = r[j - 1];
      r[j - 1] = t;
    }
  *out = r[nth - 1];
  return 1;
}
static void exit_fallback(struct rgs_man *M) {
  if (M->exit_angle)
    return;
  int rb = rb_type(M->type) || M->jtype == 1, a = 0;
  if (!rb && M->type != 0 && M->type != 3 && M->type != 5)
    return;
  if (clock_angle(M->desc, rb, &a)) {
    M->exit_angle = a;
    M->angle_src = 1;
  } else if (M->type >= 28 && M->type <= 46 && nth_exit(M, M->type - 27, &a)) {
    M->exit_angle = a;
    M->angle_src = 2;
  }
}

static void on_rg_locked(u32 mid, const u8 *p, u32 n);
static void kick(void) {
  if (!session_claimed || __atomic_load_n(&watch_state, __ATOMIC_ACQUIRE) != 2)
    return;
#ifdef RGHOOK_KOMBI
  rgk_kick();
#endif
#ifdef RGHOOK_MOST
  rgh_kick();
#endif
#ifdef RGHOOK_CHS
  rgc_kick();
#endif
}
static void on_rg(u32 mid, const u8 *p, u32 n) {
  if (session_claimed)
    rg_watch_once();
  st_lock();
  on_rg_locked(mid, p, n);
  st_unlock();
  kick();
}
/* The log line's length after one more snprintf into b[cap]: at most cap - 1. snprintf returns the length it wanted, not the one it
   wrote, so a long street name or maneuver description took k past the buffer, and the next snprintf(b + k, sizeof b - k, ...) wrote
   past its end on mm-ipod's stack (1.5.0; there since 1.0, on every maneuver with a long text, debug_log or not; the computer's
   link test hung on it). */
static int addk(int k, int r, int cap) {
  k += r < 0 ? 0 : r;
  return k >= cap ? cap - 1 : k;
}
static void on_rg_locked(u32 mid, const u8 *p, u32 n) {
  char b[600];
  int k = snprintf(b, sizeof b, "RG 0x%04X", mid);
  u32 idx = 0xffffffff;
  u32 i = 0;
  while (i + 4 <= n) {
    u32 ln = be16(p + i), id = be16(p + i + 2);
    if (ln < 4 || i + ln > n)
      break;
    const u8 *d = p + i + 4;
    u32 dn = ln - 4;
    int str = dn > 1 && d[dn - 1] == 0;
    for (u32 q = 0; str && q + 1 < dn; q++)
      if (d[q] < 0x20 && d[q] != '\n')
        str = 0;
    if (k < 520) {
      if (str)
        k = addk(k, snprintf(b + k, sizeof b - k, " %u=\"%s\"", id, (const char *)d), sizeof b);
      else {
        k = addk(k, snprintf(b + k, sizeof b - k, " %u=", id), sizeof b);
        for (u32 q = 0; q < dn && q < 12 && k < 560; q++)
          k = addk(k, snprintf(b + k, sizeof b - k, "%02x", d[q]), sizeof b);
      }
    }
    if (mid == 0x5201) {
      switch (id) {
        case 1:
          st_rs = st.route_state = uint_be(d, dn);
          break;
        case 2:
          st.maneuver_state = uint_be(d, dn);
          break;
        case 3:
          cpstr(st.road, sizeof st.road, d, dn);
          break;
        case 4:
          cpstr(st.dest, sizeof st.dest, d, dn);
          break;
        case 5:
          st.eta = uint_be(d, dn);
          break;
        case 7:
          st.rem = uint_be(d, dn);
          break;
        case 8:
          cpstr(st.rem_s, sizeof st.rem_s, d, dn);
          break;
        case 9:
          st.rem_units = uint_be(d, dn);
          break;
        case 10:
          st.dist = uint_be(d, dn);
          break;
        case 11:
          cpstr(st.dist_s, sizeof st.dist_s, d, dn);
          break;
        case 12:
          st.dist_units = uint_be(d, dn);
          break;
        case 13: /* ManeuverCurrentList: the maneuvers the iPhone shows now, u16 each; the first is the current one */
          if (dn >= 2) {
            st.cur_idx = be16(d);
            st.has_cur = 1;
            /* the one after it, mostly only near the turn; 0xffff = none (Google Maps, G31 log 2026-12-18) */
            st.has_next = dn >= 4 && be16(d + 2) != 0xffff;
            st.next_idx = st.has_next ? be16(d + 2) : 0;
            st.has_after = st.has_next && dn >= 6 && be16(d + 4) != 0xffff;
            st.after_idx = st.has_after ? be16(d + 4) : 0;
          }
          break;
        case 19:
          cpstr(st.src, sizeof st.src, d, dn);
          break;
        case 16:
          if (dn >= 1) {
            st.lane_idx = uint_be(d, dn);
            st.has_lane_idx = 1;
          }
          break;
        case 18:
          if (dn >= 1) {
            st.lane_show = uint_be(d, dn) != 0;
            st.has_lane_show = 1;
          }
          break;
      }
    }
    if (mid == 0x5202 || mid == 0x5204) {
      if (id == 1)
        idx = uint_be(d, dn);
    }
    i += ln;
  }
  if (mid == 0x5204 && idx != 0xffffffff)
    on_lanes(idx, p, n);
  if (mid == 0x5202 && idx != 0xffffffff) {
    int slot = key_slot(st.man, RG_MANS, sizeof st.man[0], idx, st.has_cur, st.cur_idx, st.has_next, st.next_idx);
    static struct rgs_man spare; /* one not kept */
    struct rgs_man *M = slot >= 0 ? &st.man[slot] : &spare;
    memset(M, 0, sizeof *M);
    M->used = slot >= 0;
    M->idx = idx;
    if (slot < 0 && rg_debug_log()) {
      char nb[64];
      snprintf(nb, sizeof nb, "RG maneuver %u not kept (store full)\n", idx);
      log_text(nb);
    }
    i = 0;
    while (i + 4 <= n) {
      u32 ln = be16(p + i), id = be16(p + i + 2);
      if (ln < 4 || i + ln > n)
        break;
      const u8 *d = p + i + 4;
      u32 dn = ln - 4;
      if (id == 2)
        cpstr(M->desc, sizeof M->desc, d, dn);
      else if (id == 3)
        M->type = uint_be(d, dn);
      else if (id == 4)
        cpstr(M->road, sizeof M->road, d, dn);
      else if (id == 5)
        M->dist = uint_be(d, dn);
      else if (id == 11)
        M->exit_angle = (s16)uint_be(d, dn);
      else if (id == 9)
        M->jtype = uint_be(d, dn);
      else if (id == 10)
        for (u32 q = 0; q + 2 <= dn && M->nang < 8; q += 2)
          M->ang[M->nang++] = (s16)be16(d + q); /* JunctionElementAngle, one per road */
      else if (id == 8)
        M->side = uint_be(d, dn); /* DrivingSide: 0 right-hand traffic, 1 left-hand */
      else if (id != 1 && id != 6 && id != 7 && dn >= 2 && dn <= 18 && M->exit[0] == 0) {
        /* any other text field with a digit in it is taken as the ExitInfo the iPhone sends when SupportsExitInfo was asked for
           ("23B", "Exit 23B"): printable, ends in NUL (binary and number fields do not) */
        u32 q = 0, dig = 0;
        while (q + 1 < dn && d[q] >= 0x20 && d[q] < 0x7f) {
          if (d[q] >= '0' && d[q] <= '9')
            dig = 1;
          q++;
        }
        if (q + 1 == dn && d[q] == 0 && dig)
          exit_from(M->exit, sizeof M->exit, (const char *)d);
      }
      i += ln;
    }
    exit_fallback(M);
    if (M->angle_src && k < 560)
      k = addk(k, snprintf(b + k, sizeof b - k, " (exit angle %d from the %s)", (int)M->exit_angle,
                           M->angle_src == 1 ? "description" : "exit number"), sizeof b);
  }
  snprintf(b + k, sizeof b - k, "\n");
  if (rg_debug_log())
    log_text(b);
  static u32 logged_state = 0xffffffff; /* without debug_log: only the route's state changes (started, ended) */
  if (mid == 0x5201 && st.route_state != logged_state) {
    logged_state = st.route_state;
    if (!rg_debug_log()) {
      snprintf(b, sizeof b, "RG route_state %u\n", st.route_state);
      log_text(b);
    }
  }
  lanes_track();
  publish();
}

/* ---------------- link layer ---------------- */
static void fix_packet(u8 *pk, u32 n) {
  wbe16(pk + 2, n);
  pk[8] = checksum(pk, 8);
  if (n > 9)
    pk[n - 1] = checksum(pk + 9, n - 10);
}
static void inject_start(void) {
  u8 m[64], pk[80];
  u32 k = 6;
  k += tlv16(m + k, 0, RG_COMP_ID);
  k += tlv(m + k, 1, 0, 0);
  k += tlv(m + k, 2, 0, 0);
  k += tlv(m + k, 3, 0, 0); /* component, request SourceName, SourceSupportsRouteGuidance, SupportsExitInfo */
  m[0] = 0x40;
  m[1] = 0x40;
  wbe16(m + 2, k);
  wbe16(m + 4, 0x5200);
  pk[0] = 0xff;
  pk[1] = 0x5a;
  pk[4] = ACK;
  pk[5] = (u8)(last_out_seq + 1);
  pk[6] = (u8)last_in_seq;
  pk[7] = (u8)ctl_sess;
  memcpy(pk + 9, m, k);
  fix_packet(pk, 9 + k + 1);
  r_write(transport_fd, pk, 9 + k + 1);
  last_out_seq = (last_out_seq + 1) & 0xff;
  delta = (delta + 1) & 0xff;
  injected = 1;
  char b[96];
  snprintf(b, sizeof b, "inject StartRouteGuidanceUpdates seq=%u (delta now %u)\n", last_out_seq, delta);
  log_text(b);
}

static void log_mid(const char *dir, u32 mid, u32 ml);
static void log_pos_offer(const u8 *msg, u32 n);
static const u8 *pos_par; /* the parameters of the message log_mid is called for (position messages only); 0 = not known */
static u32 pos_parn;
static int ident_ok, auth_ok; /* see packet_done */
static u8 out_buf[70000];
/* Packets the driver writes in pieces (1.3.1). Until then a packet whose header and rest came in different write() calls went out
   with the driver's own sequence number once StartRouteGuidanceUpdates had been injected: the phone took it for the previous packet
   again and dropped it, and the driver resent it the same way.
     out_left   the rest of a packet whose header an earlier write() carried (renumbered there): copied as it is
     out_hold   a header cut by the end of a write() (fewer than 9 bytes): kept and sent with the next one, which carries its rest */
static u32 out_left, out_hold_len;
static u8 out_hold[16], out_in[70000 + 16];
long write(int fd, const void *pv, size_t n) {
  init();
  const u8 *p = (const u8 *)pv;
  if (transport_fd < 0 && getenv("RGHOOK_DEV") == 0 && n >= 2 && p[0] == 0xff && (p[1] == 0x5a || p[1] == 0x55)) {
    transport_fd = fd;
    char b[64];
    snprintf(b, sizeof b, "transport fd %d\n", fd);
    log_text(b);
    restart_watch_once();
    rgu_start();
  }
  if (fd != transport_fd || n == 0)
    return r_write(fd, pv, n);
  if (n > sizeof out_buf - 2048) { /* not seen: as it is (after a header kept from the last write) */
    lock();
    if (out_hold_len)
      r_write(fd, out_hold, out_hold_len);
    out_left = out_hold_len = 0;
    unlock();
    return r_write(fd, pv, n);
  }
  lock();
  u32 left0 = out_left, hold0 = out_hold_len, m = (u32)n;
  u32 lk0[6] = { lk.out, lk.again_out, lk.eak_out, lk.rst_out, lk.max_out, lk.have_out };
  u8 hold_was[sizeof out_hold];
  memcpy(hold_was, out_hold, hold0);
  if (hold0) { /* the header kept from the last write() first */
    memcpy(out_in, out_hold, hold0);
    memcpy(out_in + hold0, p, n);
    p = out_in;
    m += hold0;
    out_hold_len = 0;
  }
  u32 i = 0, o = 0;
  if (out_left) {
    i = o = m < out_left ? m : out_left;
    memcpy(out_buf, p, i);
    out_left -= i;
  }
  while (i < m) {
    if (p[i] == 0xff && i + 9 > m && (i + 1 == m || p[i + 1] == 0x5a)) { /* a header cut by the end of this write */
      out_hold_len = m - i;
      memcpy(out_hold, p + i, out_hold_len);
      break;
    }
    if (i + 9 <= m && p[i] == 0xff && p[i + 1] == 0x5a && checksum(p + i, 8) == p[i + 8]) {
      u32 ln = be16(p + i + 2);
      if (ln < 9) {
        memcpy(out_buf + o, p + i, m - i);
        o += m - i;
        break;
      }
      if (i + ln > m) { /* continued in the next write(): the header is renumbered now, the rest goes as it is */
        u8 *pk = out_buf + o;
        memcpy(pk, p + i, m - i);
        if (pk[4] & SYN) {
          delta = 0;
          injected = 0;
          ident_ok = auth_ok = 0;
        } else {
          pk[5] = (u8)(pk[5] + delta);
          if (ln > 9)
            last_out_seq = pk[5];
          pk[8] = checksum(pk, 8);
        }
        link_packet(pk, ln, 1);
        if (ln > 9 + 6 && (int)pk[7] == ctl_sess && m - i >= 15 && pk[9] == 0x40 && pk[10] == 0x40 && be16(pk + 13) == 0x1D01)
          log_text("IdentificationInformation written in pieces: not patched (no route guidance this session)\n");
        if (ln > 9 + 6 && (int)pk[7] == ctl_sess && m - i >= 15 && pk[9] == 0x40 && pk[10] == 0x40 && be16(pk + 13) == 0xFFFB)
          log_mid("out", 0xFFFB, be16(pk + 11));
        out_left = ln - (m - i);
        o += m - i;
        break;
      }
      u8 *pk = out_buf + o;
      memcpy(pk, p + i, ln);
      u32 nl = ln;
      if (pk[4] & SYN) {
        delta = 0;
        injected = 0;
        ctl_sess = -1;
        ident_ok = auth_ok = 0;
        for (u32 q = 9 + 10; q + 3 <= ln - 1; q += 3)
          if (pk[q + 1] == 0 && ctl_sess < 0)
            ctl_sess = pk[q];
        char b[64];
        snprintf(b, sizeof b, "link SYN, control session %d\n", ctl_sess);
        log_text(b);
      } else {
        if (ln > 9 + 6 && (int)pk[7] == ctl_sess && pk[9] == 0x40 && pk[10] == 0x40 && be16(pk + 13) == 0x1D01) {
          static u8 mb[8192];
          u32 ml = be16(pk + 11);
          if (ml > ln - 10)
            ml = ln - 10;
          log_pos_offer(pk + 9, ml);
          u32 nm = patch_ident(pk + 9, ml, mb);
          memcpy(pk + 9, mb, nm);
          nl = 9 + nm + 1;
          char b[320], th[96];
          th[0] = 0; /* not = "": that zeroes all 96 bytes through __aeabi_memclr8, which the unit's libc lacks */
          if (ident_theme[0])
            snprintf(th, sizeof th, ", theme asset id %s in %u CarPlay transport(s)", ident_theme, ident_themed);
          snprintf(b, sizeof b, "IdentificationInformation patched %u -> %u bytes, params%s%s\n", ml, nm, ident_ids, th);
          log_text(b);
        }
        if (ln > 9 + 6 && (int)pk[7] == ctl_sess && pk[9] == 0x40 && pk[10] == 0x40) {
          u32 ml = be16(pk + 11);
          pos_par = pk + 15;
          pos_parn = ml > 6 && ml <= nl - 10 ? ml - 6 : 0;
          log_mid("out", be16(pk + 13), ml);
          pos_par = 0;
          pos_parn = 0;
        }
        pk[5] = (u8)(pk[5] + delta);
        if (nl > 9)
          last_out_seq = pk[5];
        fix_packet(pk, nl);
      }
      link_packet(pk, nl, 1);
      o += nl;
      i += ln;
    } else {
      out_buf[o++] = p[i++];
    }
  }
  if (!o) { /* all of it kept (a header's first bytes): it goes with the next write */
    unlock();
    return (long)n;
  }
  long r = r_write(fd, out_buf, o);
  link_io(r, 1);
  if (r <= 0) { /* nothing went out: the driver writes the same bytes again */
    out_left = left0;
    out_hold_len = hold0;
    lk.out = lk0[0], lk.again_out = lk0[1], lk.eak_out = lk0[2], lk.rst_out = lk0[3], lk.max_out = lk0[4], lk.have_out = lk0[5];
    memcpy(out_hold, hold_was, hold0);
  } else if ((u32)r < o) {
    /* A short write (the transport's buffer full, a non-blocking descriptor): the renumbered bytes are only here, so they are
       finished here (up to ~1 s); handing the count back would have the driver resend its own, unrenumbered bytes. Until 1.3.1 the
       rest was dropped and the phone got a cut packet. */
    u32 w = (u32)r;
    for (int tries = 0; w < o && tries < 500; tries++) {
      long k = r_write(fd, out_buf + w, o - w);
      if (k > 0)
        w += (u32)k;
      else
        usleep(2000);
    }
    if (w < o)
      log_text("write: transport stalled, part of a packet not sent\n");
  }
  unlock();
  return r <= 0 ? r : (long)n;
}

/* Incoming bytes go to the driver in the same read() (its BT transport waits for the device's "data available" notification:
   bytes kept here would only be delivered with the next packet). Packet headers are rewritten in place. Only the start of a packet
   that cannot be decided yet is held back (held_buf; the rest of that packet is on its way, so the descriptor becomes readable
   again): a header split across reads (2 or 9 bytes), a control packet's first 15 bytes (its message id), a route guidance packet
   until it is whole (replaced as a whole, unit_need). Held bytes always go out first: when they do not fit the driver's buffer with
   anything after them, read() completes them in held_buf (1.3.1; before, new bytes overtook them and the driver got the stream out
   of order). Payload bytes are copied aside (pkt_buf) to decode the control message once the packet is complete. */
static u8 held_buf[16384], stage_buf[16384], pkt_buf[70000], hdr[9];
static u32 held_len, pkt_left, pkt_buf_len, pkt_len;
static int pkt_ctl;
/* decided bytes that did not fit a driver buffer of fewer bytes than the substitute (16, or POS_MSG_MAX): the next read() returns them */
static u8 ready_buf[160];
static u32 ready_len;
/* The 2017 driver leaks the receive buffer of every message it does not know ("Invalid packet"): after ~20 route guidance
   messages it stops reading the link. Route guidance packets are therefore decoded here and handed to the driver as a minimal
   message it subscribed to and handles normally (default: an empty PowerUpdate 0xAE01; $RGHOOK_SUBST, hex, changes it).
   Same sequence number, so the driver acknowledges it and the link numbering is untouched. */
static u32 subst_id(void) {
  static u32 v;
  if (!v) {
    const char *s = getenv("RGHOOK_SUBST");
    v = 0xAE01;
    if (s) {
      u32 x = 0;
      for (; *s; s++) {
        int c = *s;
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0)
          break;
        x = x << 4 | (u32)d;
      }
      if (x)
        v = x;
    }
  }
  return v;
}
static int is_rg(u32 mid) {
  return mid == 0x5201 || mid == 0x5202 || mid == 0x5204;
}
static u32 nlogged; /* with debug_log, control message ids in both directions go to the log, the first 400 (debugging a phone) */
/* The car's position for the iPhone (iAP2 Location Information): StartLocationInformation 0xFFFA and StopLocationInformation 0xFFFC
   from the iPhone, LocationInformation 0xFFFB (NMEA sentences, about once a second) from the car. Always logged, whatever log_mid's
   limit. Never the position itself: only which kinds of data, the GPS fix quality (GGA field 6: 0 none, 1 GPS, 2 DGPS, 6 estimated,
   i.e. dead reckoning), the RMC status (A valid, V void) and the satellite count. Why (2026-12-18, a tunnel): the car's own map kept
   its position, the iPhone's did not; whether the car sends a dead-reckoned position, "no fix", or nothing there is what this shows.
   The kinds in the identification's LocationInformationComponent (22, sub-parameters 17..23: the G31 lists 17 18 20 and sends GGA RMC PASCD) and in StartLocationInformation
   (parameters 1..7) are named by the iAP2 numbering this file uses (RouteGuidanceDisplayComponent 30); the raw numbers are logged too. */
static const char *const kPosKind[7] = { "GGA", "RMC", "GSV", "PASCD", "PAGCD", "PAACD", "HDT" };
static u32 pos_sent, pos_lines, pos_last_ms;
/* what each kind of message held last: the car sends PASCD, GPRMC and GPGGA as messages of their own (G31, 2026-12-18), so one key
   for all of them changed every second and used up the 300 lines in the first 100 s of a drive */
static char pos_key[4][160];
/* Restart of a silent position feed (1.5.4). Seen in the G31 (2026-12-18): the car stops sending without the iPhone having said so
   (fffc), once for 27 minutes, and sends again at once, with a fix, when the iPhone stops it and asks anew. So the driver gets just
   that: the iPhone's own StopLocationInformation and then its own StartLocationInformation (the parameters it asked with), in place
   of the empty PowerUpdate that two route guidance packets are replaced with anyway: same sequence numbers, the link and the iPhone
   see nothing. It therefore needs route guidance messages to arrive: without a route a silence is only logged.
   pos_watch (the watcher thread, every 300 ms) decides, scan_in (the reader thread) does it.
   pos_todo: 0 nothing, 1 the stop is wanted, 2 the stop is handed over, the start has to follow. Switch no_pos_restart: only log. */
#define POS_MSG_MAX 144
static u8 pos_ask[POS_MSG_MAX - 16]; /* the parameters of the iPhone's last StartLocationInformation */
static u32 pos_ask_len, pos_ask_ms, pos_try_ms, pos_tries, pos_restarts, pos_quiet;
static volatile u32 pos_asked, pos_todo;
static u32 pos_silent_ms = 10000;
static void pos_watch(u32 now) {
  char b[128];
  if (!now || !pos_asked)
    return;
  u32 base = pos_last_ms ? pos_last_ms : pos_ask_ms;
  if ((int)(now - base) < (int)pos_silent_ms) {
    u32 one = 1;
    __atomic_compare_exchange_n(&pos_todo, &one, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); /* not begun: no longer needed */
    pos_quiet = pos_tries = 0;
    return;
  }
  if (!pos_quiet) {
    pos_quiet = 1;
    snprintf(b, sizeof b, "position: t=%u s, silent: the car has sent none for %u s, the iPhone did not stop it\n",
             (now - rg_start_ms) / 1000, (now - base) / 1000);
    log_text(b);
  }
  /* again after 30 s, then every 60 s of silence, at most 30 times a session */
  if (pos_todo || pos_ask_len > sizeof pos_ask || pos_restarts >= 30 ||
      (pos_tries && (int)(now - pos_try_ms) < (pos_tries == 1 ? 30000 : 60000)) || rg_switch("no_pos_restart"))
    return;
  __atomic_store_n(&pos_todo, 1, __ATOMIC_RELEASE);
}
/* the control message for the driver in place of a route guidance message, at o (room bytes there): its length, 0 = none due */
static u32 pos_message(u8 *o, u32 room) {
  u32 todo = __atomic_load_n(&pos_todo, __ATOMIC_ACQUIRE), n = todo == 2 ? pos_ask_len : 0;
  if (!todo || room < 6 + pos_ask_len) /* both must fit, so that a stop is not left without its start for long */
    return 0;
  if (todo == 1 && !__atomic_compare_exchange_n(&pos_todo, &todo, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    return 0;
  o[0] = o[1] = 0x40;
  wbe16(o + 2, 6 + n);
  wbe16(o + 4, todo == 2 ? 0xFFFA : 0xFFFC);
  memcpy(o + 6, pos_ask, n);
  if (todo == 2) {
    char b[112];
    pos_try_ms = rg_now_ms();
    pos_tries++;
    pos_restarts++;
    snprintf(b, sizeof b, "position: t=%u s, restart %u: stop and start handed to the car's CarPlay software\n",
             (pos_try_ms - rg_start_ms) / 1000, pos_restarts);
    log_text(b);
    __atomic_store_n(&pos_todo, 0, __ATOMIC_RELEASE);
  }
  return 6 + n;
}
static void pos_reset(void) {
  pos_sent = pos_lines = pos_last_ms = 0;
  for (int i = 0; i < 4; i++)
    pos_key[i][0] = 0;
}
/* the slot of a message whose first sentence is key's first word; a fifth kind shares the last one */
static u32 pos_slot(const char *key) {
  for (u32 i = 0; i < 4; i++) {
    u32 k = 0;
    while (key[k] && key[k] != ' ' && key[k] != ',' && key[k] == pos_key[i][k])
      k++;
    char a = key[k], b = pos_key[i][k];
    if (!pos_key[i][0] || ((!a || a == ' ' || a == ',') && (!b || b == ' ' || b == ',')))
      return i;
  }
  return 3;
}
static u32 pos_app(char *o, u32 k, u32 cap, const char *s) {
  while (*s && k + 1 < cap)
    o[k++] = *s++;
  o[k] = 0;
  return k;
}
/* the kinds of location data in a group of parameters p..n (first = the number of the first kind): " GGA RMC (1 2)" */
static void pos_kinds(const u8 *p, u32 n, u32 first, u32 skip_below, char *o, u32 cap) {
  char ids[96];
  u32 k = 0, j = 0;
  o[0] = ids[0] = 0;
  for (u32 i = 0; i + 4 <= n;) {
    u32 ln = be16(p + i), id = be16(p + i + 2);
    if (ln < 4 || i + ln > n)
      break;
    i += ln;
    if (id < skip_below)
      continue;
    char t[16];
    k = pos_app(o, k, cap, " ");
    if (id >= first && id < first + 7)
      k = pos_app(o, k, cap, kPosKind[id - first]);
    else {
      snprintf(t, sizeof t, "param%u", id);
      k = pos_app(o, k, cap, t);
    }
    snprintf(t, sizeof t, j ? " %u" : "%u", id);
    j = pos_app(ids, j, sizeof ids, t);
  }
  if (!k)
    pos_app(o, 0, cap, " nothing");
  else {
    k = pos_app(o, k, cap, " (");
    k = pos_app(o, k, cap, ids);
    pos_app(o, k, cap, ")");
  }
}
/* field f of the NMEA sentence at s (after its '$'; field 0 = its name), up to its '*' or the line's end */
static void nmea_field(const u8 *s, u32 n, u32 f, char *o, u32 cap) {
  u32 at = 0, j = 0;
  for (u32 i = 0; i < n && s[i] && s[i] != '*' && s[i] != '\r' && s[i] != '\n'; i++) {
    if (s[i] == ',') {
      if (at++ == f)
        break;
    } else if (at == f && j + 1 < cap)
      o[j++] = (char)s[i];
  }
  o[j] = 0;
}
static int nmea_name_ok(const char *t) {
  u32 n = 0;
  for (; t[n]; n++)
    if (!((t[n] >= 'A' && t[n] <= 'Z') || (t[n] >= '0' && t[n] <= '9')))
      return 0;
  return n >= 3 && n <= 6;
}
/* LocationInformation's sentences as "GPGGA fix 1, GPRMC A, PASCD" (key: what changes the line) and the satellite count */
static void pos_summary(const u8 *p, u32 n, char *key, u32 cap, char *sats, u32 scap) {
  u32 k = 0;
  char last[8] = "";
  key[0] = sats[0] = 0;
  for (u32 i = 0; i < n; i++) {
    if (p[i] != '$')
      continue;
    char t[8], v[8];
    nmea_field(p + i + 1, n - i - 1, 0, t, sizeof t);
    if (!nmea_name_ok(t) || !strcmp(t, last))
      continue;
    memcpy(last, t, sizeof last);
    k = pos_app(key, k, cap, k ? ", " : "");
    k = pos_app(key, k, cap, t);
    u32 tl = strlen(t);
    if (tl >= 3 && !strcmp(t + tl - 3, "GGA")) {
      nmea_field(p + i + 1, n - i - 1, 6, v, sizeof v);
      k = pos_app(key, k, cap, " fix ");
      k = pos_app(key, k, cap, v[0] ? v : "-");
      nmea_field(p + i + 1, n - i - 1, 7, sats, scap);
    } else if (tl >= 3 && !strcmp(t + tl - 3, "RMC")) {
      nmea_field(p + i + 1, n - i - 1, 2, v, sizeof v);
      k = pos_app(key, k, cap, " ");
      k = pos_app(key, k, cap, v[0] ? v : "-");
    }
  }
  if (!k)
    pos_app(key, 0, cap, "no NMEA sentence");
}
/* a pause of over 3 s, when the next message comes or when the iPhone stops it (2026-12-18: 27 minutes of nothing ended that way) */
static void pos_pause(u32 now) {
  char b[96];
  if (pos_last_ms && now - pos_last_ms > 3000) {
    snprintf(b, sizeof b, "position: t=%u s, none sent for %u s\n", (now - rg_start_ms) / 1000, (now - pos_last_ms) / 1000);
    log_text(b);
  }
}
/* one LocationInformation: a line when what its kind holds changes (at most 300 a session), after a pause of over 3 s, and with
   debug_log every 60th, then with what the other kinds held last */
static void log_pos_data(void) {
  char key[160], sats[8], b[256];
  u32 now = rg_now_ms(), t = (now - rg_start_ms) / 1000;
  pos_pause(now);
  pos_last_ms = now;
  if (!pos_par)
    return;
  pos_summary(pos_par, pos_parn, key, sizeof key, sats, sizeof sats);
  u32 slot = pos_slot(key), k = strlen(key);
  int changed = strcmp(key, pos_key[slot]) != 0, every = pos_sent % 60 == 0 && rg_debug_log();
  if (changed)
    memcpy(pos_key[slot], key, sizeof key);
  if ((changed && pos_lines < 300) || every) {
    if (changed)
      pos_lines++;
    for (u32 i = 0; every && i < 4; i++)
      if (i != slot && pos_key[i][0]) {
        k = pos_app(key, k, sizeof key, "; ");
        k = pos_app(key, k, sizeof key, pos_key[i]);
      }
    snprintf(b, sizeof b, "position: t=%u s, sends %s%s%s\n", t, key, sats[0] ? ", satellites " : "", sats);
    log_text(b);
  }
}
static void log_pos(u32 mid) {
  char b[256];
  if (mid == 0xFFFB) {
    pos_sent++;
    if (pos_sent == 1)
      log_text("position: the car sends its position (out fffb)\n");
    else if (pos_sent % 60 == 0 && rg_debug_log()) {
      snprintf(b, sizeof b, "position: sent %u times (out fffb)\n", pos_sent);
      log_text(b);
    }
    log_pos_data();
    return;
  }
  if (mid == 0xFFFA) {
    char kinds[160];
    pos_kinds(pos_par, pos_par ? pos_parn : 0, 1, 1, kinds, sizeof kinds);
    snprintf(b, sizeof b, "position: the iPhone asks for the car's position (in  fffa):%s\n", kinds);
    log_text(b);
  } else {
    pos_pause(rg_now_ms());
    snprintf(b, sizeof b, "position: the iPhone stops it (in  fffc), sent %u times\n", pos_sent);
    log_text(b);
  }
  pos_reset();
  pos_asked = pos_todo = 0; /* what the iPhone says itself replaces a restart under way */
  pos_quiet = pos_tries = 0;
  if (mid == 0xFFFA && pos_par) {
    pos_ask_len = pos_parn;
    if (pos_parn <= sizeof pos_ask)
      memcpy(pos_ask, pos_par, pos_parn);
    pos_ask_ms = rg_now_ms();
    pos_asked = 1;
  }
}
/* does the car offer its position: 0xFFFB among the messages it says it sends (IdentificationInformation, parameter 6)? And which
   kinds its LocationInformationComponent (parameter 22) lists. */
static void log_pos_offer(const u8 *msg, u32 n) {
  int offered = 0;
  char kinds[160] = " no location component (22)", b[256];
  for (u32 i = 6; i + 4 <= n;) {
    u32 ln = be16(msg + i), id = be16(msg + i + 2);
    if (ln < 4 || i + ln > n)
      break;
    if (id == 6)
      for (u32 q = 4; q + 1 < ln; q += 2)
        if (be16(msg + i + q) == 0xFFFB)
          offered = 1;
    if (id == 22)
      pos_kinds(msg + i + 4, ln - 4, 17, 2, kinds, sizeof kinds);
    i += ln;
  }
  pos_reset();
  lk.offers = (u32)offered;
  pos_asked = pos_todo = 0;
  snprintf(b, sizeof b, "position: the car %s its position to the iPhone:%s\n", offered ? "offers" : "does not offer", kinds);
  log_text(b);
}
static void log_mid(const char *dir, u32 mid, u32 ml) {
  if (mid >= 0xFFFA && mid <= 0xFFFC) {
    log_pos(mid);
    return;
  }
  if (nlogged >= 400 || !rg_debug_log())
    return;
  nlogged++;
  char b[48];
  snprintf(b, sizeof b, "%s %04x len %u\n", dir, mid, ml);
  log_text(b);
}
/* StartRouteGuidanceUpdates waits for both IdentificationAccepted (0x1D02) and AuthenticationSucceeded (0xAA05): a real iPhone (2026-11-11,
   MINI F54, wireless) identifies first and authenticates afterwards, and ignored the request sent between the two (no reply at all). */
static void packet_done(void) {
  int accepted = 0;
  if (pkt_ctl && pkt_buf_len >= 7 && pkt_buf[0] == 0x40 && pkt_buf[1] == 0x40) {
    u32 mid = be16(pkt_buf + 4), ml = be16(pkt_buf + 2);
    if (ml > pkt_buf_len - 1)
      ml = pkt_buf_len - 1;
    pos_par = pkt_buf + 6;
    pos_parn = ml > 6 ? ml - 6 : 0;
    log_mid("in ", mid, ml);
    pos_par = 0;
    pos_parn = 0;
    if (mid == 0x1D02) {
      ident_ok = 1;
      log_text("IdentificationAccepted\n");
    } else if (mid == 0xAA05) {
      auth_ok = 1;
      log_text("AuthenticationSucceeded\n");
    } else if (mid == 0xAA06)
      log_text("AuthenticationFailed\n");
    else if (mid == 0x1D03)
      log_text("IdentificationRejected\n");
    else if ((mid == 0x5201 || mid == 0x5202 || mid == 0x5204) && ml >= 6)
      on_rg(mid, pkt_buf + 6, ml - 6);
  }
  accepted = ident_ok && auth_ok;
  if (accepted && !injected) {
    lock();
    if (!out_left && !out_hold_len) /* not between the pieces of a driver packet: tried again with the next message */
      inject_start();
    unlock();
#ifdef RGHOOK_MOST
    /* The MOST client starts with the CarPlay session, not with the first route message: its loop also takes the HUD test channel
       (hud-probe, tools/hud_probe.sh) and "HUD debug log", which in a HUD-only install had no client while no route guided. */
    if (session_claimed && rg_watch_once())
      rgh_kick();
#endif
  }
}
/* How many bytes of the packet starting at p (p[0] == 0xff, n bytes there) scan_in needs before it can hand it on: 2 (is it ff 5a?),
   the 9-byte header, 15 for a control packet's message id, all of a route guidance packet (replaced as a whole); 0 = the n bytes
   decide it. A route guidance packet longer than held_buf cannot be held: it goes on as it is (scan_in). */
static u32 unit_need(const u8 *p, u32 n) {
  if (n < 2)
    return 2;
  if (p[1] != 0x5a)
    return 0;
  if (n < 9)
    return 9;
  u32 ln = be16(p + 2);
  if (checksum(p, 8) != p[8] || ln < 9 + 6 + 1 || (int)p[7] != ctl_sess || (p[4] & SYN))
    return 0;
  if (n < 15)
    return 15;
  if (p[9] != 0x40 || p[10] != 0x40 || !is_rg(be16(p + 13)))
    return 0;
  return n < ln ? ln : 0;
}
static u32 scan_in(u8 *b,
                   u32 n) { /* returns how many bytes to hand to the driver (the rest is an incomplete packet start kept in held_buf) */
  u32 i = 0;
  while (i < n) {
    if (pkt_left) {
      u32 m = n - i < pkt_left ? n - i : pkt_left;
      if (pkt_buf_len + m <= sizeof pkt_buf) {
        memcpy(pkt_buf + pkt_buf_len, b + i, m);
        pkt_buf_len += m;
      }
      pkt_left -= m;
      i += m;
      if (!pkt_left)
        packet_done();
      continue;
    }
    if (b[i] != 0xff) {
      i++;
      continue;
    }
    u32 need = unit_need(b + i, n - i);
    if (need && need <= sizeof held_buf) { /* the rest is on its way: keep this start until it can be decided */
      held_len = n - i;
      memcpy(held_buf, b + i, held_len);
      return i;
    }
    if (b[i + 1] != 0x5a || checksum(b + i, 8) != b[i + 8] || be16(b + i + 2) < 9) {
      i++;
      continue;
    }
    u8 *pk = b + i;
    u32 ln = be16(pk + 2);
    int ctl = (int)pk[7] == ctl_sess && !(pk[4] & SYN) && ln > 9;
    if (ctl && ln >= 9 + 6 + 1 && i + ln <= n && pk[9] == 0x40 && pk[10] == 0x40 && is_rg(be16(pk + 13))) {
      /* a whole route guidance packet (one longer than held_buf that arrived in pieces goes on as it is, below) */
      u32 mid = be16(pk + 13), ml = be16(pk + 11);
      if (ml > ln - 10)
        ml = ln - 10;
      if (ml >= 6)
        on_rg(mid, pk + 15, ml - 6);
      if (delta)
        pk[6] = (u8)(pk[6] - delta);
      last_in_seq = pk[5];
      link_packet(pk, ln, 0);
      u32 sl = pos_message(pk + 9, ln - 10); /* a silent position feed: stop / start it instead */
      if (!sl) {
        sl = 6;
        wbe16(pk + 9 + 2, 6);
        wbe16(pk + 9 + 4, subst_id());
      }
      sl += 10;
      fix_packet(pk, sl); /* -> 40 40 00 06 <subst>, 16-byte packet (or the position message) */
      memmove(pk + sl, pk + ln, n - (i + ln));
      n -= ln - sl;
      i += sl;
      continue;
    }
    link_packet(pk, ln, 0);
    if (!(pk[4] & SYN)) {
      if (delta) {
        pk[6] = (u8)(pk[6] - delta);
        pk[8] = checksum(pk, 8);
      } /* acknowledgement of our renumbered packets -> driver's numbering */
      if (ln > 9)
        last_in_seq = pk[5];
    }
    pkt_ctl = ctl;
    pkt_buf_len = 0;
    pkt_left = ln > 9 ? ln - 9 : 0;
    memcpy(hdr, pk, 9);
    i += 9;
  }
  return n;
}
/* Select the owner at initialization, before guidance can arrive in either overlapping session.
   close() is not hooked: mm-ipod calls it before libc can be looked up (it crashed). */
static void rg_clear(void) {
  const char *p = getenv("RGHOOK_PPS");
  session_claimed = 0;
  st_lock();
  memset(&st, 0, sizeof st);
  memset(&hold, 0, sizeof hold);
  st_unlock();
  p = p ? p : RG_PPS;
  char link[192], tmp[200];
  if (!route_link(link, sizeof link)) {
    publish_fail("claim path", p, 0, -1, 0);
    return;
  }
  snprintf(tmp, sizeof tmp, "%s.claim", link);
  if (r_unlink(link) < 0 && RG_ERRNO != 2 /* ENOENT */) {
    publish_fail("unlink session", link, RG_ERRNO, -1, 0);
    return;
  }
  if (r_unlink(tmp) < 0 && RG_ERRNO != 2 /* ENOENT */) {
    publish_fail("unlink claim", tmp, RG_ERRNO, -1, 0);
    return;
  }
  if (symlink(link, tmp) != 0) {
    publish_fail("symlink claim", tmp, RG_ERRNO, -1, 0);
    return;
  }
  if (r_rename(tmp, p) != 0) {
    publish_fail("rename claim", p, RG_ERRNO, -1, 0);
    r_unlink(tmp);
    return;
  }
  /* Never retry a failed claim on a later message: an older session could steal a newer owner's alias. */
  session_claimed = 1;
}

/* ---------------- for the KOMBI sender (rgview.h) ---------------- */
static void copy_z(char *d, u32 cap, const char *s) {
  u32 k = 0;
  while (s[k] && k + 1 < cap) {
    d[k] = s[k];
    k++;
  }
  d[k] = 0;
}
int rg_view_get(struct rg_view *v) {
  init();
  memset(v, 0, sizeof *v);
  st_lock();
  int have = st.has_cur;
  u32 rs = st.route_state;
  v->rs = rs;
  v->hold = rs == 3 || rs == 4;
  if (have) {
    u32 dist, cur = cur_view(&dist, v->dist_s, sizeof v->dist_s); /* the start marker skipped as in publish() */
    const struct rgs_man *M = man_get(cur);
    v->active = rs == 1 || rs == 5 || rs == 6;
    v->index = cur;
    v->known = M->used != 0;
    v->type = M->type;
    v->side = M->side;
    v->angle = M->exit_angle;
    if (M->exit[0])
      copy_z(v->exitno, sizeof v->exitno, M->exit);
    else
      exit_no(M->desc, v->exitno, sizeof v->exitno);
    v->roadfb = M->road[0] ? 0 : 1;
#ifdef RGHOOK_CHS
    v->jtype = M->jtype;
    v->nang = M->nang < 8 ? M->nang : 8;
    for (u32 q = 0; q < v->nang; q++)
      v->ang[q] = M->ang[q];
    v->step_m = M->dist;
    v->rem = st.rem;
    copy_z(v->curroad, sizeof v->curroad, st.road);
    copy_z(v->desc, sizeof v->desc, M->desc);
#endif
    v->dist = dist;
    v->units = st.dist_units;
    copy_z(v->road, sizeof v->road, M->road[0] ? M->road : st.road);
    /* the maneuver after it, as the iPhone lists it now (with the start marker skipped: the one after the next) */
    int skipped = cur != st.cur_idx;
    if (skipped ? st.has_after : st.has_next) {
      u32 ni = skipped ? st.after_idx : st.next_idx;
      const struct rgs_man *N = man_get(ni);
      if (N->used && N->type != 11 && ni != cur) {
        v->next_known = 1;
        v->next_type = N->type;
        v->next_side = N->side;
        v->next_angle = N->exit_angle;
        copy_z(v->next_road, sizeof v->next_road, N->road);
        if (N->dist)
          fmt_dist(v->next_dist_s, sizeof v->next_dist_s, N->dist, st.dist_units);
      }
    }
    if (st.has_lane_idx) { /* the lanes to show, as publish() writes them (the iPhone's, or kept for the maneuver: lanes_track) */
      u32 lidx;
      const struct rgs_lanes *S = lanes_now(&lidx);
      v->lane_index = lidx;
      if (S)
        for (u32 q = 0; q < S->n && q < 8; q++) {
          struct rg_lane *L = &v->lanes[v->nl++];
          L->status = S->l[q].status;
          L->hl = S->l[q].hl;
          L->na = S->l[q].na;
          for (u32 a = 0; a < L->na && a < 4; a++)
            L->ang[a] = S->l[q].ang[a];
        }
    }
  }
  st_unlock();
  return have;
}
unsigned rg_start(void) {
  return rg_start_ms;
}
unsigned rg_ms(void) {
  init();
  return rg_now_ms();
}
int rg_file_read(const char *path, char *buf, unsigned cap) {
  init();
  int fd = r_open(path, 0);
  if (fd < 0)
    return -1;
  long n = r_read(fd, buf, cap ? cap - 1 : 0);
  r_close(fd);
  if (n < 0)
    n = 0;
  if (cap)
    buf[n] = 0;
  return (int)n;
}
int rg_file_write(const char *path, const char *text) {
  init();
  int fd = r_open(path, 0x301, 0644);
  if (fd < 0)
    return -1;
  r_write(fd, text, strlen(text));
  r_close(fd);
  return 0;
}
void rg_file_unlink(const char *path) {
  init();
  r_unlink(path);
}
long rg_fd_read(int fd, void *buf, unsigned n) {
  init();
  return r_read(fd, buf, n);
}
/* The watcher (ksh, P_NOWAITO so it outlives mm-ipod; mm-ipod lives for one CarPlay session): polls our pid every 10 s, then has
   the route file removed; drawing variants also have libcpprobe.so clear their marked arrows. RGHOOK_NO_WATCH: none (tests). */
extern int spawnle(int, const char *, const char *, ...);
int rg_watch_once(void) {
  int expected = 0;
  if (!__atomic_compare_exchange_n(&watch_state, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    return expected == 2;
  if (getenv("RGHOOK_NO_WATCH")) {
    __atomic_store_n(&watch_state, 2, __ATOMIC_RELEASE);
    return 1;
  }
  char file[160], link[192], pid[16];
  if (!route_file(file, sizeof file) || !route_link(link, sizeof link)) {
    __atomic_store_n(&watch_state, 0, __ATOMIC_RELEASE);
    return 0;
  }
  snprintf(pid, sizeof pid, "%d", getpid());
  static const char sc[] =
      "while kill -0 \"$1\" 2>/dev/null; do sleep 10; done; rm -f \"$2\" \"$2\".* \"$3\" \"$3.tmp\""
#if defined(RGHOOK_KOMBI) || defined(RGHOOK_MOST)
      "; [ -f \"$4\" ] && CPM_CLEAR=\"$1\" CPM_KOMBI_MARKER=\"$5\" LD_PRELOAD=\"$4\" /bin/cat < /dev/null > /dev/null 2>&1"
#endif
      ;
  static const char lib[] = "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/libcpprobe.so";
  const char *mk = getenv("RGHOOK_MARKER");
  static char *const envp[] = { (char *)"PATH=/bin:/usr/bin:/proc/boot", 0 };
  char b[96];
  if (spawnle(3 /* P_NOWAITO */, "/bin/ksh", "ksh", "-c", sc, "rghook-watch", pid, file, link, lib,
              mk && *mk ? mk : RG_KOMBI_MARKER, (char *)0, envp) == -1) {
    __atomic_store_n(&watch_state, 0, __ATOMIC_RELEASE);
    log_text("watcher not started: route cleanup will retry on the next guidance message\n");
    return 0;
  }
  snprintf(b, sizeof b, "watcher started for pid %s (clears its route when mm-ipod ends)\n", pid);
  log_text(b);
  __atomic_store_n(&watch_state, 2, __ATOMIC_RELEASE);
  return 1;
}
/* The calling thread's priority down to at most max (QNX getprio / setprio of pid 0 = the calling thread, looked up at run time so
   nothing new is linked). Returns the priority it had, -1 = unknown (not QNX). */
int rg_lower_priority(int max) {
  void *h = dlopen("libc.so.3", 2);
  int (*gp)(int) = h ? (int (*)(int))dlsym(h, "getprio") : 0;
  int (*sp)(int, int) = h ? (int (*)(int, int))dlsym(h, "setprio") : 0;
  if (!gp || !sp)
    return -1;
  int p = gp(0);
  if (p > max)
    sp(0, max);
  return p;
}
void rg_log_line(const char *s) {
  char b[300];
  snprintf(b, sizeof b, "%s\n", s);
  log_text(b);
}
long read(int fd, void *buf, size_t n) {
  init();
  if (fd != transport_fd || transport_fd < 0 || n == 0)
    return r_read(fd, buf, n);
  u8 *b = (u8 *)buf;
  if (ready_len) { /* decided bytes a tiny buffer could not take: before anything else */
    u32 m = ready_len < n ? ready_len : (u32)n;
    memcpy(b, ready_buf, m);
    memmove(ready_buf, ready_buf + m, ready_len - m);
    ready_len -= m;
    return (long)m;
  }
  for (;;) {
    u32 h = held_len;
    if (h >= n) {
      /* The held packet start does not fit the driver's buffer with anything after it (its reads are smaller than a route
         guidance packet, as on a wireless link): it is completed in held_buf, reading only the bytes it lacks, so nothing after it
         is taken from the descriptor and it still goes first. Until 1.3.1 the new bytes went out ahead of it. */
      u32 need = unit_need(held_buf, h);
      if (need > h && need <= sizeof held_buf) { /* (a longer one goes on as it is: scan_in holds none) */
        long k = r_read(fd, held_buf + h, need - h);
        link_io(k, 0);
        if (k <= 0)
          return k; /* no new data (timeout/EAGAIN): the held bytes stay */
        held_len = h + (u32)k;
        continue;
      }
      memcpy(stage_buf, held_buf, h); /* decided: through scan_in from a copy (it may hold a new start in held_buf) */
      held_len = 0;
      u32 out = scan_in(stage_buf, h), m = out < n ? out : (u32)n;
      if (out - m > sizeof ready_buf) /* cannot happen: at most POS_MSG_MAX bytes come out of a unit read up to its need */
        out = m + (u32)sizeof ready_buf;
      memcpy(b, stage_buf, m);
      memcpy(ready_buf, stage_buf + m, out - m);
      ready_len = out - m;
      if (m)
        return (long)m;
      continue;
    }
    if (h) {
      memcpy(b, held_buf, h);
      held_len = 0;
    }
    long k = r_read(fd, b + h, n - h);
    link_io(k, 0);
    if (k <= 0) {
      held_len = h; /* still in held_buf */
      return k;
    } /* no new data (timeout/EAGAIN): say so, keep the held_buf bytes */
    u32 out = scan_in(b, h + (u32)k);
    if (out)
      return (long)out; /* nothing but a packet start so far: its rest is on the way, wait for it */
  }
}
