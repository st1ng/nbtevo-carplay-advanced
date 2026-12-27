// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// usblog.h — "Save logs to USB" (menu action 154, switch file usb_log): the project's logs, copied to a USB stick.
//
// The idea and the place are NBT-AAD's "Save logs to USB" (its src/usb_log.hpp): iDrive mounts sticks as /mnt/umass<...>; the first
// writable one is taken, a stick plugged in later is found within a few seconds, a log that has grown too big becomes *.old.log.
// Different here: the logs come from three processes (the HMI, Connectivity, mm-ipod), and the last two must never wait for a stick.
// So nobody writes to the stick directly: the logs stay where they are, and one thread of the plugin, in the HMI, follows them and
// appends what is new to <stick>/carplay-advanced*.log every kPollMs. Nothing on the stick stays open between two rounds, so a stick
// can be pulled; what it missed is appended when it is back.
//   * a log that starts again (rghook.log with every CarPlay session) is seen by its size or by the last bytes copied (Follow::tail)
//     and copied from its start, after a "====" line;
//   * a stick without our file gets the whole log, from its start: plugged in after the problem is early enough (the RAM logs reach
//     back to the boot);
//   * only whole lines are copied.
// Two copiers, one at a time (1.5.4): the plugin's thread in the HMI, and (USBLOG_GUEST, src/rgusb.cpp) a thread in mm-ipod for
// installs where the menu plugin never runs (iDrive 6 not coded for apps: the turn-by-turn install, e.g. a G31 with an Ethernet KOMBI).
//   * the HMI's copier writes USBLOG_ALIVE ("USB1 <ms>", CLOCK_MONOTONIC) every round while it is on; mm-ipod's copies only while that
//     is older than kAliveMs, so with both installed the HMI's does it;
//   * where each log was copied up to lives in USBLOG_STATE (RAM, gone with a reboot, as the RAM logs are), read before and written
//     after every round by either: mm-ipod lives for one CarPlay session, and its next one, or the HMI's copier, goes on from there
//     instead of copying everything again. mm-ipod's copier runs only during a CarPlay session: what the logs get between two sessions
//     is copied at the start of the next one.
// Host tests (tests/test_usblog.py): USBLOG_HOST, with USBLOG_MNT and USBLOG_SRC naming folders there.
#pragma once
#include "cprestart.h"  // Dir, entryName, lastErrno (and on the host the system's headers)

#ifdef USBLOG_HOST
#include <pthread.h>
#else
typedef int pthread_t;
extern "C" {
long lseek(int, long, int);
int rename(const char *, const char *);
int unlink(const char *);
long write(int, const void *, unsigned long);
int pthread_create(int *, const void *, void *(*)(void *), void *);
}
#endif
#ifndef USBLOG_MNT
#define USBLOG_MNT "/mnt"
#endif
#ifndef USBLOG_SRC
#define USBLOG_SRC  // a test's folder before the three paths
#endif
#ifndef USBLOG_ALIVE
#define USBLOG_ALIVE USBLOG_SRC "/dev/shmem/carplaymenu-usblog"  // the HMI's copier is running: "USB1 <ms>"
#endif
#ifndef USBLOG_STATE
#define USBLOG_STATE USBLOG_SRC "/dev/shmem/carplaymenu-usblog.state"  // the stick and how far each log was copied
#endif
#ifndef USBLOG_TAG
#define USBLOG_TAG "CarPlayMenu: USB log: "
#endif
#ifndef USBLOG_MAX
#define USBLOG_MAX (16L * 1024 * 1024)  // bigger than this: renamed to *.old.log
#endif

namespace usblog {

const unsigned kPollMs = 3000;
const unsigned kTail = 32;
const unsigned kAliveMs = 10000;  // the HMI's copier counts as running while its USBLOG_ALIVE is younger than this

struct Follow {
  const char *src, *name;  // the log, and its name on the stick without ".log"
  long off;                // copied up to here
  unsigned tailN;          // the last bytes copied: still in front of off, or the log has started again
  char tail[kTail];
};
// the plugin's own log first: it is always there, and opening its copy is the test for a writable stick
const int kFiles = 6;
Follow g_files[kFiles] = { { USBLOG_SRC "/dev/shmem/carplaymenu.log", "carplay-advanced", 0, 0, { 0 } },
                      { USBLOG_SRC "/dev/shmem/cppinch.log", "carplay-advanced-connectivity", 0, 0, { 0 } },
                      { USBLOG_SRC "/var/iap/rghook.log", "carplay-advanced-mm-ipod", 0, 0, { 0 } },
                           // why CarPlay sessions ended (droplog.h, the HMI's drop recorder)
                           { USBLOG_SRC "/dev/shmem/carplaymenu-drops.log", "carplay-advanced-drops", 0, 0, { 0 } },
                           // 2.0: the clusterhud service (its svc/log.c, 256 KB then started again) and the map player (libcppip.so)
                           { USBLOG_SRC "/dev/shmem/clusterhud.log", "carplay-advanced-clusterhud", 0, 0, { 0 } },
                           { USBLOG_SRC "/dev/shmem/cppip.log", "carplay-advanced-map", 0, 0, { 0 } } };
void (*g_log)(const char *) = 0;
volatile int g_on;
char g_stick[160];  // the stick in use, "" = none
bool g_noStickSaid, g_failSaid;

inline void say(const char *a, const char *b, int err) {
  if (!g_log)
    return;
  char m[240];
  if (err)
    snprintf(m, sizeof m, USBLOG_TAG "%s%s (errno %d)", a, b, err);
  else
    snprintf(m, sizeof m, USBLOG_TAG "%s%s", a, b);
  g_log(m);
}

// the copy on the stick, opened to append; made if it is not there (fresh). -1: the stick cannot be written
inline int openCopy(const char *stick, const char *name, bool *fresh) {
  char p[240], old[240];
  snprintf(p, sizeof p, "%s/%s.log", stick, name);
  *fresh = false;
  int fd = open(p, O_WRONLY | O_APPEND);
  if (fd >= 0 && lseek(fd, 0, 2) > USBLOG_MAX) {
    close(fd);
    snprintf(old, sizeof old, "%s/%s.old.log", stick, name);
    unlink(old);
    rename(p, old);
    return open(p, O_WRONLY | O_CREAT | O_APPEND, 0666);  // goes on where the old one ends
  }
  if (fd < 0) {
    fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0666);
    *fresh = fd >= 0;
  }
  return fd;
}

inline bool writeAll(int fd, const char *b, long n) {
  while (n > 0) {
    long w = write(fd, b, (unsigned long)n);
    if (w <= 0)
      return false;
    b += w;
    n -= w;
  }
  return true;
}

// is the log still the one copied up to f.off?
inline bool sameLog(const Follow &f, int in, long size) {
  if (size < f.off)
    return false;
  char b[kTail];
  if (lseek(in, f.off - (long)f.tailN, 0) < 0 || read(in, b, f.tailN) != (long)f.tailN)
    return false;
  for (unsigned i = 0; i < f.tailN; i++)
    if (b[i] != f.tail[i])
      return false;
  return true;
}

// what is new in one log, to the stick. false: the stick could not be written
inline bool copyNew(Follow &f, const char *stick) {
  static char buf[8192];  // the one thread only
  int in = open(f.src, 0);
  if (in < 0)
    return true;  // not written yet (no CarPlay session, no controller option on)
  bool fresh;
  int out = openCopy(stick, f.name, &fresh);
  if (out < 0) {
    close(in);
    return false;
  }
  bool ok = true;
  if (fresh || !sameLog(f, in, lseek(in, 0, 2)))
    f.off = 0, f.tailN = 0;
  for (;;) {
    if (lseek(in, f.off, 0) < 0)
      break;
    long n = read(in, buf, sizeof buf);
    if (n <= 0)
      break;
    long k = n;
    while (k > 0 && buf[k - 1] != '\n')
      k--;
    if (!k) {
      if (n < (long)sizeof buf)
        break;  // the line is still being written
      k = n;    // longer than the buffer: as it is
    }
    if (!f.off) {
      char h[200];
      int hn = snprintf(h, sizeof h, "==== %s, from its start ====\n", f.src);
      if (!writeAll(out, h, hn)) {
        ok = false;
        break;
      }
    }
    if (!writeAll(out, buf, k)) {
      ok = false;  // the stick is full or gone: from here again next time
      break;
    }
    f.off += k;
    f.tailN = k < (long)kTail ? (unsigned)k : kTail;
    memcpy(f.tail, buf + k - f.tailN, f.tailN);
  }
  close(in);
  if (close(out) != 0)
    ok = false;
  return ok;
}

// the first stick whose copy of the plugin's log can be opened, into g_stick. A stick gone or changed is logged once.
inline bool findStick() {
  char found[160];
  found[0] = 0;
  int err = 0;
  cpr::Dir *d = (cpr::Dir *)opendir(USBLOG_MNT);
  while (d && !found[0]) {
    void *e = readdir(d);
    if (!e)
      break;
    const char *n = cpr::entryName(e);
    if (n[0] != 'u' || n[1] != 'm' || n[2] != 'a' || n[3] != 's' || n[4] != 's')
      continue;
    char p[160], c[240];
    if (snprintf(p, sizeof p, "%s/%s", USBLOG_MNT, n) >= (int)sizeof p)
      continue;
    snprintf(c, sizeof c, "%s/%s.log", p, g_files[0].name);
    int fd = open(c, O_WRONLY | O_APPEND);
    if (fd < 0) {  // none yet: can one be made? (taken away again, so that copyNew sees a fresh stick)
      fd = open(c, O_WRONLY | O_CREAT | O_APPEND, 0666);
      if (fd < 0) {
        err = cpr::lastErrno();
        continue;
      }
      unlink(c);
    }
    close(fd);
    memcpy(found, p, sizeof found);
  }
  if (d)
    closedir(d);
  bool same = true;
  for (unsigned i = 0; i < sizeof found; i++) {
    if (found[i] != g_stick[i])
      same = false;
    if (!found[i] || !same)
      break;
  }
  if (!found[0]) {
    if (!g_noStickSaid)
      say(g_stick[0] ? "stick gone, waiting for one" : err ? "no stick that can be written" : "no stick found yet", "", err);
    g_noStickSaid = true;
    g_stick[0] = 0;
    return false;
  }
  if (!same) {
    memcpy(g_stick, found, sizeof found);
    say("saving the logs to ", g_stick, 0);
    g_failSaid = false;
  }
  g_noStickSaid = false;
  return true;
}

// ---- shared between the two copiers ----
struct Saved {  // USBLOG_STATE, as it is in memory (both copiers are built for the same target)
  char magic[4];
  char stick[160];
  struct {
    long off;
    unsigned tailN;
    char tail[kTail];
  } f[kFiles];
};
inline void loadState() {
  static Saved s;  // the one thread only
  int fd = open(USBLOG_STATE, 0);
  if (fd < 0)
    return;
  long n = read(fd, &s, sizeof s);
  close(fd);
  if (n != (long)sizeof s || s.magic[0] != 'U' || s.magic[1] != 'L' || s.magic[2] != 'S' || s.magic[3] != '2' ||
      s.stick[sizeof s.stick - 1])
    return;
  memcpy(g_stick, s.stick, sizeof g_stick);
  for (int i = 0; i < kFiles; i++) {
    g_files[i].off = s.f[i].off;
    g_files[i].tailN = s.f[i].tailN <= kTail ? s.f[i].tailN : 0;
    memcpy(g_files[i].tail, s.f[i].tail, kTail);
  }
}
inline void saveState() {
  static Saved s;
  s.magic[0] = 'U', s.magic[1] = 'L', s.magic[2] = 'S', s.magic[3] = '2';
  memcpy(s.stick, g_stick, sizeof s.stick);
  for (int i = 0; i < kFiles; i++) {
    s.f[i].off = g_files[i].off;
    s.f[i].tailN = g_files[i].tailN;
    memcpy(s.f[i].tail, g_files[i].tail, kTail);
  }
  int fd = open(USBLOG_STATE, O_WRONLY | O_CREAT, 0666);  // in place, one write, no O_TRUNC (QNX /dev/shmem: rghook.c RG_PPS)
  if (fd < 0)
    return;
  write(fd, &s, sizeof s);
  close(fd);
}
// the HMI's copier, every round while on: fixed width, written in place
inline void markAlive(unsigned now) {
  char b[24];
  int n = snprintf(b, sizeof b, "USB1 %010u\n", now);
  int fd = open(USBLOG_ALIVE, O_WRONLY | O_CREAT, 0666);
  if (fd < 0)
    return;
  write(fd, b, (unsigned long)n);
  close(fd);
}
// mm-ipod's copier: is the HMI's running?
inline bool hmiCopying(unsigned now) {
  char b[24];
  int fd = open(USBLOG_ALIVE, 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n < 6 || b[0] != 'U' || b[1] != 'S' || b[2] != 'B' || b[3] != '1' || b[4] != ' ')
    return false;
  unsigned ms = 0;
  for (long i = 5; i < n && b[i] >= '0' && b[i] <= '9'; i++)
    ms = ms * 10 + (unsigned)(b[i] - '0');
  return now - ms < kAliveMs;
}

// one round
inline void step() {
  loadState();
  bool had = g_stick[0] != 0;
  if (!findStick()) {
    if (had)
      saveState();  // the stick is gone: the next copier says so no more
    return;
  }
  bool ok = true;
  int err = 0;
  for (int i = 0; i < kFiles; i++)
    if (!copyNew(g_files[i], g_stick)) {
      err = cpr::lastErrno();
      ok = false;
    }
  if (!ok && !g_failSaid)
    say("writing failed (stick full or pulled?): ", g_stick, err);
  g_failSaid = !ok;
  saveState();
}

#ifndef USBLOG_GUEST
inline void *thread(void *) {
  bool was = false;
  for (;;) {
    bool on = g_on != 0;
    if (on)
      markAlive(cpr::nowMs());
    if (on || was)
      step();  // once more after "off": its own line is in the copy
    was = on;
    usleep(kPollMs * 1000);
  }
  return 0;
}

// from the menu and at start. The thread is made the first time it is on and then stays, idle while off.
inline void enable(bool on) {
  static bool started;
  if (on)
    g_noStickSaid = false;
  g_on = on;
  if (!on || started)
    return;
  pthread_t t;
  if (pthread_create(&t, 0, thread, 0) != 0) {
    say("thread failed: nothing is saved", "", 0);
    return;
  }
  pthread_detach(t);
  started = true;
}
#endif

}  // namespace usblog
