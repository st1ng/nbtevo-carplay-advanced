// wazeread.h — the Waze reader (Tester options > "Waze arrows (test)", switch file waze_arrows), in libcppip.so:
//   CPM_WAZE=1 LD_PRELOAD=/fs/sda1/.../libcppip.so /bin/cat        (started by the menu plugin, cpm.cpp wazeStart)
// A process of its own, priority 9, so nothing of it runs in a factory process. It reads the CarPlay picture the screen keeps for
// debugging (/dev/screen/<pid>/win-N/win-N-1.bmp, the window whose properties say SCREEN_USAGE_VIDEO; read only), only its top left part, finds Waze's turn card in it (wazecard.h) and writes one line
// to /dev/shmem/carplaymenu-waze:
//   CPW1 <seq> <type> <angle> <metres> <units> <text>        a turn ("CPW1 17 2 90 50 2 50 m")
//   CPW1 <seq> none                                          no card, or one it cannot read
// librghook-chs.so (rghook.c, rg_view_get) shows that line as the iPhone's guidance while the iPhone sends none of its own, and only
// while <seq> keeps changing. A changed turn is published after two equal reads; a card that cannot be read twice in a row is "none".
// It reads while CarPlay runs with the clusterhud client (/dev/shmem/carplaymenu-chs.active) and the iPhone guides no route itself
// (rghook.c keeps /dev/shmem/carplaymenu-waze.native while it does). One reader at a time (/dev/shmem/carplaymenu-waze.pid); it ends
// when the switch file goes. The time between pictures follows the time one takes to read: 8 times that, 1 s to 3 s; when five reads
// in a row take more than 1.5 s it gives up (the log says so). Log: /dev/shmem/carplaymenu-waze.log (started over at 128 KB).
// Not tried on a head unit: whether the debug picture is the newest one and how long a read takes there are open.
// CPW_ROOT (tests only) is put before every path.
#pragma once
#include "wazecard.h"
#if defined(__APPLE__) || defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#define WZR_HOST 1
#define WZR_TRUNC (O_WRONLY | O_CREAT | O_TRUNC)
#define WZR_APPEND (O_WRONLY | O_CREAT | O_APPEND)
#else
#define WZR_TRUNC 0x301  /* QNX O_WRONLY | O_CREAT | O_TRUNC */
#define WZR_APPEND 0x109 /* QNX O_WRONLY | O_CREAT | O_APPEND */
#endif

extern "C" {
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
long lseek(int, long, int);
int close(int);
int unlink(const char *);
char *getenv(const char *);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
int snprintf(char *, unsigned long, const char *, ...);
}

namespace wzr {
typedef unsigned u32;
typedef unsigned char u8;

struct Sys {
  void *(*opendir)(const char *);
  void *(*readdir)(void *);
  int (*closedir)(void *);
  int (*clock_gettime)(int, void *);
  int (*usleep)(unsigned);
  int (*kill)(int, int);
  int (*getpid)(void);
  int (*getprio)(int);
  int (*setprio)(int, int);
} S;
inline bool load() {
  void *c = dlopen("libc.so.3", 2);
  if (!c)
    c = dlopen(0, 2);
  if (!c)
    return false;
  S.opendir = (void *(*)(const char *))dlsym(c, "opendir");
  S.readdir = (void *(*)(void *))dlsym(c, "readdir");
  S.closedir = (int (*)(void *))dlsym(c, "closedir");
  S.clock_gettime = (int (*)(int, void *))dlsym(c, "clock_gettime");
  S.usleep = (int (*)(unsigned))dlsym(c, "usleep");
  S.kill = (int (*)(int, int))dlsym(c, "kill");
  S.getpid = (int (*)(void))dlsym(c, "getpid");
  S.getprio = (int (*)(int))dlsym(c, "getprio");
  S.setprio = (int (*)(int, int))dlsym(c, "setprio");
  return S.opendir && S.readdir && S.closedir && S.clock_gettime && S.usleep && S.kill && S.getpid;
}
inline const char *entryName(void *e) {
#ifdef WZR_HOST
  return ((struct dirent *)e)->d_name;
#else
  return (const char *)e + 20;  // QNX's struct dirent: d_name at 20 (cprestart.h entryName)
#endif
}
inline u32 nowMs() {
  struct {
    long sec, nsec;
  } t = { 0, 0 };
  S.clock_gettime(
#ifdef __APPLE__
      6 /* CLOCK_MONOTONIC on macOS */,
#else
      2 /* CLOCK_MONOTONIC */,
#endif
      &t);
  return (u32)t.sec * 1000u + wz::udiv((u32)t.nsec, 1000000u);
}

inline void path(char *out, u32 cap, const char *p) {
  const char *r = getenv("CPW_ROOT");
  snprintf(out, cap, "%s%s", r ? r : "", p);
}
inline bool exists(const char *p) {
  char q[256];
  path(q, sizeof q, p);
  int fd = open(q, 0);
  if (fd < 0)
    return false;
  close(fd);
  return true;
}
inline bool enabled() {
  return exists("/var/opt/hmi/data/rw/carplaymenu/waze_arrows") || exists("/fs/sda1/opt/hmi/data/ID5/carplaymenu/waze_arrows");
}
const char *const kOut = "/dev/shmem/carplaymenu-waze", *const kLog = "/dev/shmem/carplaymenu-waze.log",
                  *const kPid = "/dev/shmem/carplaymenu-waze.pid", *const kNative = "/dev/shmem/carplaymenu-waze.native",
                  *const kChs = "/dev/shmem/carplaymenu-chs.active";
inline void putFile(const char *p, const char *text, bool append) {
  char q[256];
  path(q, sizeof q, p);
  int fd = open(q, append ? WZR_APPEND : WZR_TRUNC, 0666);
  if (fd < 0)
    return;
  u32 n = 0;
  while (text[n])
    n++;
  if (append && lseek(fd, 0, 2) > 128 * 1024) {
    close(fd);
    fd = open(q, WZR_TRUNC, 0666);
    if (fd < 0)
      return;
  }
  write(fd, text, n);
  close(fd);
}
inline void log(const char *s) {
  char b[300];
  snprintf(b, sizeof b, "%u %s\n", nowMs(), s);
  putFile(kLog, b, true);
}

// ---- the CarPlay window ----------------------------------------------------------------------------------------------------------
struct Win {
  char bmp[200];
  int vx, vy, vw, vh;
};
// "name = (x,y wxh)" or "name = wxh" in a property file's text: the numbers, in order
inline int nums(const char *t, const char *key, int *v, int max) {
  for (const char *p = t; *p; p++) {
    const char *k = key, *q = p;
    while (*k && *q == *k)
      k++, q++;
    if (*k)
      continue;
    int n = 0;
    while (*q && *q != '\n' && n < max) {
      if (*q >= '0' && *q <= '9') {
        int x = 0;
        while (*q >= '0' && *q <= '9')
          x = x * 10 + (*q++ - '0');
        v[n++] = x;
      } else
        q++;
    }
    return n;
  }
  return 0;
}
inline bool contains(const char *t, const char *w) {
  for (; *t; t++) {
    const char *a = t, *b = w;
    while (*b && *a == *b)
      a++, b++;
    if (!*b)
      return true;
  }
  return false;
}
inline bool findWindow(Win &out) {
  char root[256];
  path(root, sizeof root, "/dev/screen");
  void *d = S.opendir(root);
  if (!d)
    return false;
  bool found = false;
  for (void *e; !found && (e = S.readdir(d)) != 0;) {
    const char *pid = entryName(e);
    if (pid[0] < '0' || pid[0] > '9')
      continue;
    char pd[280];
    snprintf(pd, sizeof pd, "%s/%s", root, pid);
    void *d2 = S.opendir(pd);
    if (!d2)
      continue;
    for (void *e2; !found && (e2 = S.readdir(d2)) != 0;) {
      const char *wn = entryName(e2);
      if (wn[0] != 'w' || wn[1] != 'i' || wn[2] != 'n' || wn[3] != '-')
        continue;
      char pf[360];
      snprintf(pf, sizeof pf, "%s/%s/%s", pd, wn, wn);
      int fd = open(pf, 0);
      if (fd < 0)
        continue;
      static char t[8192];
      long n = read(fd, t, sizeof t - 1);
      close(fd);
      t[n > 0 ? n : 0] = 0;
      int v[4];
      if (!contains(t, "SCREEN_USAGE_VIDEO") || nums(t, "source viewport", v, 4) != 4 || v[2] < 320 || v[3] < 200)
        continue;
      out.vx = v[0];
      out.vy = v[1];
      out.vw = v[2];
      out.vh = v[3];
      snprintf(out.bmp, sizeof out.bmp, "%s/%s/%s-1.bmp", pd, wn, wn);
      found = true;
    }
    S.closedir(d2);
  }
  S.closedir(d);
  return found;
}

// ---- one picture: the top 60 % of the viewport, its left 5/8, as BGRx ----------------------------------------------------------
u8 g_px[900 * 4 * 330];
inline u32 le(const u8 *p, int n) {
  u32 v = 0;
  for (int i = n - 1; i >= 0; i--)
    v = v << 8 | p[i];
  return v;
}
// 0 = read; else why not
inline const char *grab(const Win &w, wz::Pic &pic) {
  int cols = w.vw / 2 + w.vw / 8, rows = w.vh * 3 / 5;
  if (cols > 900 || rows > 330)
    return "window larger than 1440 x 550";
  int fd = open(w.bmp, 0);
  if (fd < 0)
    return "no picture file";
  u8 h[54];
  if (read(fd, h, 54) != 54 || h[0] != 'B' || h[1] != 'M' || le(h + 28, 2) != 32) {
    close(fd);
    return "not a 32-bit BMP";
  }
  u32 off = le(h + 10, 4);
  int bw = (int)le(h + 18, 4), bh = (int)le(h + 22, 4);
  bool topDown = bh < 0;
  if (topDown)
    bh = -bh;
  if (w.vx + cols > bw || w.vy + rows > bh) {
    close(fd);
    return "viewport outside the picture";
  }
  for (int y = 0; y < rows; y++) {
    int src = topDown ? w.vy + y : bh - 1 - (w.vy + y);
    long at = (long)off + (long)src * bw * 4 + (long)w.vx * 4;
    if (lseek(fd, at, 0) != at || read(fd, g_px + y * cols * 4, (unsigned long)cols * 4) != cols * 4) {
      close(fd);
      return "short read";
    }
  }
  close(fd);
  pic.px = g_px;
  pic.w = w.vw;
  pic.h = w.vh;
  pic.stride = cols * 4;
  pic.lb = pic.rb = 0;
  return 0;
}

// a small picture of the arrow for the log (an arrow it could not read)
inline void logArrow(const wz::Pic &p, const wz::Result &r) {
  int w = r.ax1 - r.ax0 + 1, h = r.ay1 - r.ay0 + 1, step = 1;
  while (wz::udiv((u32)w, (u32)step) > 40 || wz::udiv((u32)h, (u32)step) > 30)
    step++;
  for (int y = r.ay0; y <= r.ay1; y += step) {
    char line[48];
    int k = 0;
    for (int x = r.ax0; x <= r.ax1 && k < 44; x += step) {
      const u8 *q = p.at(x, y);
      line[k++] = q[0] > 128 && q[1] > 128 && q[2] > 128 ? '#' : '.';
    }
    line[k] = 0;
    log(line);
  }
}

// ---- the loop --------------------------------------------------------------------------------------------------------------------
inline void run() {
  if (!load() || !enabled())
    return;
  {
    char b[32];
    char q[256];
    path(q, sizeof q, kPid);
    int fd = open(q, 0);
    if (fd >= 0) {
      long n = read(fd, b, sizeof b - 1);
      close(fd);
      b[n > 0 ? n : 0] = 0;
      int pid = 0;
      for (char *s = b; *s >= '0' && *s <= '9'; s++)
        pid = pid * 10 + (*s - '0');
      if (pid > 0 && pid != S.getpid() && S.kill(pid, 0) == 0)
        return;  // another reader runs
    }
    snprintf(b, sizeof b, "%d\n", S.getpid());
    putFile(kPid, b, false);
  }
  if (S.getprio && S.setprio && S.getprio(0) > 9)
    S.setprio(0, 9);
  log("waze: reader started");
  const char *once = getenv("CPW_ONCE");  // tests: this many pictures, no waiting
  int left = once ? once[0] - '0' : -1;
  Win win;
  bool haveWin = false;
  u32 seq = 0, lastFind = 0, slow = 0;
  int candType = -999, candAngle = 0, fails = 0, pubType = -999, pubAngle = 0, pubUnits = 2;
  u32 pubDist = 0;
  char pubText[16] = "";
  char said[96] = "";
  u32 artMs = 0;
  while (enabled() && left != 0) {
    u32 t0 = nowMs(), wait = 2000;
    if (!exists(kChs) || exists(kNative)) {  // no CarPlay session with the clusterhud client, or the iPhone guides itself
      haveWin = false;
    } else {
      if (!haveWin && (!lastFind || t0 - lastFind >= 5000 || once)) {
        lastFind = t0 ? t0 : 1;
        haveWin = findWindow(win);
        char b[260];
        snprintf(b, sizeof b, haveWin ? "waze: CarPlay picture %s, viewport %d,%d %dx%d" : "waze: no CarPlay video window yet", win.bmp,
                 win.vx, win.vy, win.vw, win.vh);
        log(b);
      }
      if (haveWin) {
        wz::Pic pic;
        const char *err = grab(win, pic);
        u32 ms = nowMs() - t0;
        char line[96];
        if (err) {
          haveWin = false;
          char b[96];
          snprintf(b, sizeof b, "waze: picture not read: %s", err);
          log(b);
          snprintf(line, sizeof line, "CPW1 %u none\n", ++seq);
        } else {
          wz::Result r;
          wz::read(pic, r);
          if (r.why == wz::kOk) {
            fails = 0;
            if (r.type == pubType && r.angle == pubAngle) {
            } else if (r.type == candType && r.angle == candAngle) {
              pubType = r.type;
              pubAngle = r.angle;
            } else {
              candType = r.type;
              candAngle = r.angle;
            }
          } else if (++fails >= 2)
            pubType = candType = -999;
          if (r.why == wz::kOk && r.type == pubType && r.angle == pubAngle) {  // the distance of the turn shown
            pubDist = r.dist_m;
            pubUnits = r.units;
            for (u32 i = 0; i < sizeof pubText; i++)
              pubText[i] = r.dist_s[i];
          }
          if (pubType != -999)  // one unreadable picture: the last distance stays
            snprintf(line, sizeof line, "CPW1 %u %d %d %u %d %s\n", ++seq, pubType, pubAngle, pubDist, pubUnits, pubText);
          else
            snprintf(line, sizeof line, "CPW1 %u none\n", ++seq);
          char b[96];
          snprintf(b, sizeof b, "waze: %s type %d angle %d %s", wz::whyText(r.why), r.type, r.angle, r.dist_s);
          bool same = true;
          for (u32 i = 0; i < sizeof b && (b[i] || said[i]); i++)
            if (b[i] != said[i]) {
              same = false;
              break;
            }
          if (!same) {  // the log: what it reads, when that changes
            char m[140];
            snprintf(m, sizeof m, "%s (%u ms)", b, ms);
            log(m);
            for (u32 i = 0; i < sizeof said; i++)
              said[i] = b[i];
            if ((r.why == wz::kArrowShape || r.why == wz::kArrowHole) && (!artMs || t0 - artMs > 30000)) {
              artMs = t0 ? t0 : 1;
              logArrow(pic, r);
            }
          }
        }
        putFile(kOut, line, false);
        slow = ms > 1500 ? slow + 1 : 0;
        if (slow >= 5) {
          log("waze: five pictures in a row took more than 1.5 s: stopped");
          break;
        }
        wait = ms * 8 < 1000 ? 1000 : ms * 8 > 3000 ? 3000 : ms * 8;
      }
    }
    if (left > 0)
      left--;
    else {
      u32 spent = nowMs() - t0;
      S.usleep((wait > spent ? wait - spent : 50) * 1000);
    }
  }
  char q[256];
  path(q, sizeof q, kOut);
  unlink(q);
  path(q, sizeof q, kPid);
  unlink(q);
  log("waze: reader ended");
}
}  // namespace wzr
