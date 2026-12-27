// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// droplog.h — the drop recorder (1.5.4): why a CarPlay session ended. Part of "Save logs to USB" (switch usb_log), in the HMI.
//
// The wireless connection sometimes drops while driving (it did before any modification), and the logs could not say why: mm-ipod, which
// writes rghook.log, ends with the session, and BMW's own lines about Wi-Fi and Bluetooth are left out there (bmwlog.h). So one thread
// of the plugin, which outlives the sessions,
//   * reads once a second what librghook in the running mm-ipod counts on the iAP2 link (rghook.c RG_LINK: when the iPhone and the car
//     were last heard, packets, packets sent again, resets, errors) and keeps the last 60 s;
//   * follows the system log (`sloginfo -w`) and keeps its lines of the last minute that are about CarPlay, Wi-Fi or Bluetooth, masked;
//   * when that mm-ipod has ended, writes all of it to DROPLOG_OUT, goes on writing the system log's lines for another minute, and says
//     when the iPhone was connected again. usblog.h copies the file to the stick as carplay-advanced-drops.log.
// Switching the ignition off or walking away ends a session too: the recorder cannot tell that from a drop, the clock time and what
// follows do. A connection begins with a short session over Bluetooth that hands the iPhone the Wi-Fi's data (no position offered,
// G31 2026-12-18); its end is normal and only noted. Needs "CarPlay directions in HUD" (librghook in mm-ipod) and the menu plugin.
//
// What is kept of the system log (clean): an allow list (kTake). These lines may name the car's Wi-Fi, its password, the phone or
// addresses, so a line is cut after a word that announces such a thing (kCut) and at a hex dump, and addresses, long numbers, quoted
// text and letter-digit names are masked. A name in plain words that nothing announces can remain: the file is for the owner, like the
// other copies (street names).
//
// Nothing here waits for anything: the pipe is non-blocking, and the thread runs at priority 10 at most. Only while the switch is on.
// Host tests (tests/test_droplog.py): DROPLOG_HOST with CPR_HOST, DROPLOG_LINK, DROPLOG_OUT; tick() and slogLine() are called by hand.
#pragma once
#include "bmwlog.h"
#include "cprestart.h"  // nowMs, lastErrno, CPR_REQ
#include "usblog.h"     // pthread_create, O_* on the unit

#ifndef DROPLOG_LINK
#define DROPLOG_LINK "/dev/shmem/carplaymenu-link"  // rghook.c RG_LINK
#endif
#ifndef DROPLOG_OUT
#define DROPLOG_OUT "/dev/shmem/carplaymenu-drops.log"
#endif

namespace droplog {

typedef unsigned u32;
const u32 kSecs = 60;  // how far back a report goes, and how long the system log is written after it
const u32 kLines = 300, kLineLen = 200;
const u32 kAfterMax = 400;          // system log lines written after one end
const u32 kMainMs = 60000;          // a session this long is the real one, position offered or not
const u32 kStaleMs = 8000;          // a record this old: that mm-ipod has ended or hangs
const u32 kSettleMs = 3000;         // sloginfo -w begins with what the log already holds
const long kOutMax = 1024L * 1024;  // the file is in RAM
void (*g_log)(const char *) = 0;
volatile int g_on;

// ---- output ----
inline void out(const char *s) {
#ifdef DROPLOG_HOST
  int fd = open(DROPLOG_OUT, O_WRONLY | O_CREAT | O_APPEND, 0666);
#else
  int fd = open(DROPLOG_OUT, 0x109 /* O_WRONLY | O_APPEND | O_CREAT (QNX) */, 0666);
#endif
  if (fd < 0)
    return;
  if (lseek(fd, 0, 2) < kOutMax) {
    char b[700];
    int n = snprintf(b, sizeof b, "%s\n", s);
    if (n >= (int)sizeof b) {
      n = sizeof b - 1;
      b[n - 1] = '\n';
    }
    usblog::writeAll(fd, b, n);
  }
  close(fd);
}
// the head unit's clock, "2026-12-18 17:50:12" (UTC, if the unit keeps it so), from seconds since 1970
inline void clockText(u32 sec, char *o, u32 cap) {
  u32 days = sec / 86400, s = sec % 86400, y = 1970, m = 0;
  static const unsigned char kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  for (;; y++) {
    u32 n = y % 4 ? 365 : 366;  // right until 2100
    if (days < n)
      break;
    days -= n;
  }
  for (;; m++) {
    u32 n = kDays[m] + (m == 1 && y % 4 == 0);
    if (days < n)
      break;
    days -= n;
  }
  snprintf(o, cap, "%u-%02u-%02u %02u:%02u:%02u", y, m + 1, days + 1, s / 3600, s / 60 % 60, s % 60);
}

// ---- the system log's lines ----
const char *const kTake[] = { "ipod",         "iap",  "carplay", "airplay", "wlan",     "wifi",      "wi-fi",     "uap",
                              "hostapd",      "wpa",  "80211",   "802.11",  "deauth",   "assoc",     "dhcp",      "mlan",
                              "sdio",         "blue", "hci",     "acl",     "l2cap",    "rfcomm",    "link loss", "linkloss",
                              "connectivity", "mdns", "bonjour", "rtsp",    "watchdog", "disconnect" };
// the line ends after the word with one of these
const char *const kCut[] = { "ssid",  "psk",    "pass",  "pwd",    "key",       "secret",     "token",    "credential", "cert",
                             "pin=",  "pin:",   "name",  "serial", "vin=",      "vin:",       "vin ",     "imei",       "imsi",
                             "iccid", "uuid",   "udid",  "number", "phonebook", "contact",    "caller",   "msisdn",     "sms",
                             "title", "artist", "album", "5702",   "5703",      "iphone von", "iphone de" };

inline bool starts(const char *s, const char *p) {
  for (; *p; s++, p++)
    if (bmwlog::low(*s) != *p)
      return false;
  return true;
}
// hex groups of two ("a4:83:..", "a4 83 ..", "0xa4, 0x83, .."): how long the run at s is, *n = its groups
inline u32 pairs(const char *s, u32 *n) {
  u32 i = 0, end = 0;
  for (*n = 0;;) {
    u32 b = i;
    if (s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X'))
      i += 2;
    if (!bmwlog::hex(s[i]) || !bmwlog::hex(s[i + 1]) || bmwlog::word(s[i + 2])) {
      i = b;
      break;
    }
    i += 2;
    end = i;
    ++*n;
    for (u32 k = 0; k < 2 && (s[i] == ':' || s[i] == '-' || s[i] == ' ' || s[i] == ','); k++)
      i++;
    if (i == end)
      break;
  }
  return end;
}
// the line as it is kept, with sloginfo's time; false = not one to keep
inline bool clean(const char *s, char *o, u32 cap) {
  bool take = false;
  for (u32 i = 0; i < sizeof kTake / sizeof *kTake && !take; i++)
    take = bmwlog::has(s, kTake[i]);
  if (!take)
    return false;
  u32 k = 0, i = 0, colons = 0;
  for (u32 q = 0; s[q] && q < 20; q++)  // "Dec 18 10:12:13" as it is
    if (s[q] == ':' && ++colons == 2 && bmwlog::digit(s[q + 1]) && bmwlog::digit(s[q + 2])) {
      for (; i < q + 3 && k + 1 < cap; i++)
        o[k++] = s[i];
      break;
    }
  u32 word = k;  // where the last word begins in o
  bool cut = false;
  const u32 room = cap - 12;
  while (s[i] && k < room && !cut) {
    for (u32 c = 0; c < sizeof kCut / sizeof *kCut && !cut; c++)
      if (starts(s + i, kCut[c])) {
        for (const char *p = kCut[c]; *p && k < room; p++)
          o[k++] = s[i++];
        cut = true;
      }
    if (cut)
      break;
    char c = s[i];
    bool wordStart = bmwlog::word(c) && (!i || !bmwlog::word(s[i - 1]));
    if (wordStart) {
      word = k;
      u32 n, len = pairs(s + i, &n);
      if (n >= 4) {
        o[k++] = '*';
        i += len;
        if (n > 8)
          cut = true;  // a dump: its text column follows
        continue;
      }
      // colon-hex (IPv6, a short address): three colons or "::"
      u32 e = i, cl = 0;
      bool dbl = false;
      for (; bmwlog::hex(s[e]) || s[e] == ':'; e++)
        if (s[e] == ':') {
          cl++;
          dbl = dbl || s[e + 1] == ':';
        }
      if ((cl >= 3 || dbl) && !bmwlog::word(s[e])) {
        o[k++] = '*';
        i = e;
        continue;
      }
      // a word, dots between digits included: long numbers, hex and letter-digit names ("BMW12345") out; 0x1234abcd stays
      u32 b = i, d = 0, l = 0;
      bool h = true, hasCut = false;
      while (bmwlog::word(s[i]) || (s[i] == '.' && bmwlog::digit(s[i + 1]) && i > b && bmwlog::digit(s[i - 1]))) {
        for (u32 q = 0; i > b && q < sizeof kCut / sizeof *kCut && !hasCut; q++)
          hasCut = starts(s + i, kCut[q]);
        if (hasCut)
          break;  // "mySsid": the loop above cuts there
        if (s[i] == '.')
          d += 8;
        else {
          h = bmwlog::hex(s[i]) && h;
          bmwlog::digit(s[i]) ? d++ : l++;
        }
        i++;
      }
      bool code = s[b] == '0' && (s[b + 1] == 'x' || s[b + 1] == 'X') && i - b <= 10;
      if (!code && (d >= 6 || (h && d && i - b >= 8) || (d >= 3 && l >= 2)))
        o[k++] = '*';
      else
        for (; b < i && k < room; b++)
          o[k++] = s[b];
      continue;
    }
    bool apo = c == '\'' || ((unsigned char)c == 0xE2 && (unsigned char)s[i + 1] == 0x80 && (unsigned char)s[i + 2] == 0x99);
    if (apo && i && bmwlog::word(s[i - 1])) {  // "Anna's iPhone": whose it is goes
      k = word;
      o[k++] = '*';
      i += c == '\'' ? 1 : 3;
    } else if (c == '"' || c == '\'') {
      o[k++] = '*';
      for (i++; s[i] && s[i] != c; i++)
        ;
      if (s[i])
        i++;
    } else {
      o[k++] = c >= ' ' && c < 127 ? c : ' ';
      i++;
    }
  }
  if (cut)
    for (const char *p = " [cut]"; *p; p++)
      o[k++] = *p;
  o[k] = 0;
  return k > 0;
}

struct Line {
  u32 t;
  char s[kLineLen];
};
Line g_line[kLines];
u32 g_lineN;  // lines ever; the next goes to g_line[g_lineAt]
u32 g_lineAt;
u32 g_afterMs, g_afterN;  // after an end: lines go straight to the file until g_afterMs + kSecs
bool g_after;

inline void slogLine(const char *s, u32 now) {
  char c[kLineLen];
  if (!clean(s, c, sizeof c))
    return;
  if (g_after) {
    if (g_afterN++ < kAfterMax)
      out(c);
    else if (g_afterN == kAfterMax + 1)
      out("(more system log lines left out)");
    return;
  }
  Line &l = g_line[g_lineAt];
  l.t = now;
  memcpy(l.s, c, sizeof c);
  g_lineAt = g_lineAt + 1 < kLines ? g_lineAt + 1 : 0;
  g_lineN++;
}

// ---- the link ----
struct Link {  // rghook.c link_text, in this order
  u32 pid, start, now, lastIn, lastOut, wait, in, out, againIn, againOut, eakIn, eakOut, rstIn, rstOut, errRd, errWr, empty, offers,
      rs;
};
inline bool parse(const char *b, Link &l) {
  if (b[0] != 'L' || b[1] != 'N' || b[2] != 'K' || b[3] != '1')
    return false;
  u32 *v = &l.pid;
  b += 4;
  for (u32 i = 0; i < sizeof l / sizeof(u32); i++) {
    if (*b++ != ' ' || !bmwlog::digit(*b))
      return false;
    for (v[i] = 0; bmwlog::digit(*b); b++)
      v[i] = v[i] * 10 + (u32)(*b - '0');
  }
  return *b == '\n' && l.pid > 1;
}
inline bool readLink(Link &l) {
  char b[257];
  int fd = open(DROPLOG_LINK, 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n <= 0)
    return false;
  b[n] = 0;
  return parse(b, l);
}
inline bool gone(int pid) {  // refused (EPERM) = there
  return kill(pid, 0) != 0 && cpr::lastErrno() == 3 /* ESRCH */;
}

struct Second {
  unsigned char in, out, again;
};
Link g_l;  // what the running session said last
bool g_active, g_wasMain;
u32 g_endedPid, g_endedNow;  // its record stays in the file after it
Second g_sec[kSecs];
u32 g_secAt, g_secN;
bool g_waiting;  // a real session ended: waiting for the next
u32 g_endMs;

inline bool isMain(const Link &l) {
  return l.offers || l.now - l.start >= kMainMs;
}
inline unsigned char small(u32 n) {
  return (unsigned char)(n > 99 ? 99 : n);
}
inline void row(const char *what, int which) {
  char b[300];
  int k = snprintf(b, sizeof b, "  %s", what);
  for (u32 i = 0; i < g_secN; i++) {
    u32 q = g_secAt + kSecs - g_secN + i;
    const Second &s = g_sec[q >= kSecs ? q - kSecs : q];
    k += snprintf(b + k, sizeof b - (u32)k, " %u", (u32)(which == 0 ? s.in : which == 1 ? s.out : s.again));
  }
  out(b);
}
inline bool menuAsked(u32 now) {  // "Restart CarPlay" in the last 15 s (cprestart.h: "CPR1 <ms>", or the HMI stopped it itself)
  if (cpr::g_busy)
    return true;
  char b[32];
  int fd = open(CPR_REQ, 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n < 6 || b[0] != 'C' || b[1] != 'P' || b[2] != 'R')
    return false;
  u32 ms = 0;
  for (long i = 5; i < n && bmwlog::digit(b[i]); i++)
    ms = ms * 10 + (u32)(b[i] - '0');
  return now - ms < 15000;
}
inline const char *reading(const Link &l, u32 now, u32 tickMs) {
  if (menuAsked(tickMs))
    return "asked for in the menu (Restart CarPlay)";
  if (l.rstIn)
    return "the iPhone reset the link: CarPlay ended on the iPhone's side";
  if (l.rstOut)
    return "the car reset the link: ended by the car's CarPlay software";
  if (l.lastIn && l.wait && now - l.wait >= 5000)
    return "the car went on sending, the iPhone no longer answered: the wireless link was lost, or CarPlay hung or ended on the "
           "iPhone";
  if (l.errRd || l.errWr)
    return "the transport gave an error (below) while the iPhone was still heard";
  return "nothing shows a lost link: ended on purpose (ignition, a choice in the car or on the iPhone) or by the car's software";
}
inline void ended(u32 tickMs, u32 wall) {
  // its record is written every 300 ms: one that stopped earlier says when the end was (a hung process, or one ended but still listed)
  const u32 now = tickMs - g_l.now > 2000 && (int)(tickMs - g_l.now) > 0 ? g_l.now : tickMs;
  wall -= (tickMs - now) / 1000;
  const Link l = g_l;
  char b[400], c[40];
  g_active = false;
  g_endedPid = l.pid;
  g_endedNow = l.now;
  u32 s = (now - l.start) / 1000;
  if (!isMain(l)) {
    snprintf(b, sizeof b, "-- Bluetooth set-up session ended after %u s (normal: CarPlay goes on over Wi-Fi), mm-ipod pid %u", s,
             l.pid);
    out(b);
    return;
  }
  clockText(wall, c, sizeof c);
  snprintf(b, sizeof b, "==== CarPlay session ended: head unit clock %s, after %u min %u s, mm-ipod pid %u ====", c, s / 60, s % 60,
           l.pid);
  out(b);
  snprintf(b, sizeof b, "looks like: %s", reading(l, now, tickMs));
  out(b);
  u32 in = now - l.lastIn, o = now - l.lastOut;
  snprintf(b, sizeof b, "last heard from the iPhone %u.%u s before the end, last sent by the car %u.%u s before (+- 1 s); %s",
           in / 1000, in % 1000 / 100, o / 1000, o % 1000 / 100,
           l.rs == 1 || l.rs == 5 || l.rs == 6 ? "a route was guiding" : "no route guiding");
  out(b);
  snprintf(
      b, sizeof b,
      "whole session: %u packets from the iPhone (%u sent again), %u from the car (%u sent again); gaps reported by the iPhone %u, "
      "by the car %u; resets by the iPhone %u, by the car %u; read error %u, write error %u (errno, 0 = none), empty reads %u",
      l.in, l.againIn, l.out, l.againOut, l.eakIn, l.eakOut, l.rstIn, l.rstOut, l.errRd, l.errWr, l.empty);
  out(b);
  snprintf(b, sizeof b, "the last %u s, packets a second, the end on the right:", g_secN);
  out(b);
  row("from the iPhone:", 0);
  row("from the car:   ", 1);
  row("sent again:     ", 2);
  u32 n = g_lineN < kLines ? g_lineN : kLines, w = 0;
  out("system log before the end (CarPlay, Wi-Fi, Bluetooth; private parts masked):");
  for (u32 i = 0; i < n; i++) {
    u32 q = g_lineAt + kLines - n + i;
    const Line &e = g_line[q >= kLines ? q - kLines : q];
    if (now - e.t <= kSecs * 1000) {
      out(e.s);
      w++;
    }
  }
  if (!w)
    out("(none)");
  out("system log after it:");
  g_lineN = g_lineAt = 0;
  g_after = true;
  g_afterMs = tickMs;
  g_afterN = 0;
  g_waiting = true;
  g_endMs = now;
  if (g_log) {
    snprintf(b, sizeof b, "CarPlayMenu: drop recorder: CarPlay session ended after %u min %u s: %s", s / 60, s % 60,
             reading(l, now, tickMs));
    g_log(b);
  }
}

// once a second
inline void tick(u32 now, u32 wall) {
  char b[200];
  Link l;
  bool have = readLink(l) && (l.pid != g_endedPid || l.now != g_endedNow);
  if (g_active && ((have && (l.pid != g_l.pid || l.start != g_l.start)) || gone((int)g_l.pid) ||
                   (have && l.now == g_l.now && now - l.now >= kStaleMs && (int)(now - l.now) > 0))) {
    if (have && l.pid == g_l.pid && l.start == g_l.start)
      g_l = l;  // its last record
    ended(now, wall);
    have = have && (l.pid != g_endedPid || l.now != g_endedNow);
  }
  if (have && !g_active && !gone((int)l.pid)) {
    g_active = true;
    g_endedPid = 0;
    g_wasMain = false;
    g_secAt = g_secN = 0;
    g_l = l;
    if (g_waiting) {
      snprintf(b, sizeof b, "-- the iPhone is connected again %u s after the end (mm-ipod pid %u)", (now - g_endMs) / 1000, l.pid);
      out(b);
    }
  } else if (have && g_active) {
    Second &s = g_sec[g_secAt];
    s.in = small(l.in - g_l.in);
    s.out = small(l.out - g_l.out);
    s.again = small(l.againIn - g_l.againIn + l.againOut - g_l.againOut);
    g_secAt = g_secAt + 1 < kSecs ? g_secAt + 1 : 0;
    if (g_secN < kSecs)
      g_secN++;
    g_l = l;
  }
  if (g_active && !g_wasMain && isMain(g_l)) {
    g_wasMain = true;
    if (g_waiting) {
      snprintf(b, sizeof b, "-- CarPlay is back %u s after the end", (now - g_endMs) / 1000);
      out(b);
    }
    g_waiting = false;
  }
  if (g_after && now - g_afterMs >= kSecs * 1000) {
    g_after = false;
    out(g_waiting ? "-- a minute after the end: CarPlay is not back yet" : "-- end of this report");
  }
}

#ifndef DROPLOG_HOST
struct Slog {  // `sloginfo -w` on a non-blocking pipe, as src/rgkombi.cpp does (its constants; it ran so in the G31)
  int fd, pid;
  u32 n, first, next;
  bool have;
  char buf[512];
};
Slog g_slog = { -1, -1, 0, 0, 0, false, { 0 } };
// not linked but looked up: a name the unit's libc lacked would keep the whole plugin from loading
int (*g_waitpid)(int, int *, int);
int (*g_spawn)(const char *, int, const int *, const void *, char *const *, char *const *);
int (*g_pipe)(int *);
int (*g_fcntl)(int, int, ...);

inline void slogStop() {
  if (g_slog.fd >= 0)
    close(g_slog.fd);
  g_slog.fd = -1;
  if (g_slog.pid > 1) {
    kill(g_slog.pid, 15);  // our own child
    if (g_waitpid)
      g_waitpid(g_slog.pid, 0, 0);
  }
  g_slog.pid = -1;
}
inline void slogStart(u32 now) {
  static bool said;
  int p[2];
  g_slog.next = now + 60000;
  if (!g_spawn || !g_pipe || !g_fcntl || g_pipe(p) != 0)
    return;
  g_fcntl(p[0], 4 /* F_SETFL */, g_fcntl(p[0], 3 /* F_GETFL */, 0) | 0x80 /* O_NONBLOCK */);
  g_fcntl(p[0], 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
  int map[3] = { -1, p[1], -1 };
  // struct inheritance, all zero: defaults. Words, not bytes: spawn() reads its first word, and a byte array may sit at an uneven
  // address, which is a bus error on the head unit (HMI crash dump 2026-12-21: SIGBUS at spawn+0x58, the array at ...58a; boot loop).
  alignas(8) static u32 inherit[128];
  static char a0[] = "sloginfo", a1[] = "-w";
  static char *const argv[] = { a0, a1, 0 };
  static char *const envp[] = { (char *)"PATH=/bin:/usr/bin:/proc/boot", 0 };
  static const char *const kPaths[] = { "/usr/bin/sloginfo", "/bin/sloginfo", "/proc/boot/sloginfo" };
  int pid = -1;
  for (u32 i = 0; i < 3 && pid == -1; i++)
    pid = g_spawn(kPaths[i], 3, map, inherit, argv, envp);
  close(p[1]);
  if (pid == -1) {
    close(p[0]);
    if (!said && g_log)
      g_log("CarPlayMenu: drop recorder: sloginfo not started: reports without the system log");
    said = true;
    return;
  }
  g_slog.fd = p[0];
  g_slog.pid = pid;
  g_slog.n = 0;
  g_slog.have = false;
}
inline void slogPoll(u32 now) {
  if (g_slog.fd < 0) {
    if ((int)(now - g_slog.next) < 0)
      return;
    slogStart(now);
    if (g_slog.fd < 0)
      return;
  }
  static char t[2048];
  for (int rounds = 0; rounds < 16; rounds++) {
    long r = read(g_slog.fd, t, sizeof t);
    if (!r) {  // it ended
      slogStop();
      g_slog.next = now + 10000;
      return;
    }
    if (r < 0)
      return;
    if (!g_slog.have) {
      g_slog.have = true;
      g_slog.first = now;
    }
    for (long i = 0; i < r; i++)
      if (t[i] == '\n') {
        g_slog.buf[g_slog.n] = 0;
        g_slog.n = 0;
        if (now - g_slog.first >= kSettleMs)
          slogLine(g_slog.buf, now);
      } else if (g_slog.n + 1 < sizeof g_slog.buf)
        g_slog.buf[g_slog.n++] = t[i];
  }
}
inline u32 wallSec() {
  hud_timespec t = { 0, 0 };
  clock_gettime(0 /* CLOCK_REALTIME */, &t);
  return (u32)t.sec;
}
inline void *thread(void *) {
  void *h = dlopen("libc.so.3", 2);
  int (*gp)(int) = h ? (int (*)(int))dlsym(h, "getprio") : 0;
  int (*sp)(int, int) = h ? (int (*)(int, int))dlsym(h, "setprio") : 0;
  g_waitpid = h ? (int (*)(int, int *, int))dlsym(h, "waitpid") : 0;
  g_spawn = h ? (int (*)(const char *, int, const int *, const void *, char *const *, char *const *))dlsym(h, "spawn") : 0;
  g_pipe = h ? (int (*)(int *))dlsym(h, "pipe") : 0;
  g_fcntl = h ? (int (*)(int, int, ...))dlsym(h, "fcntl") : 0;
  if (gp && sp && gp(0) > 10)
    sp(0, 10);
  bool was = false;
  for (u32 last = cpr::nowMs();;) {
    u32 now = cpr::nowMs();
    if (!g_on) {
      if (was) {
        slogStop();
        g_active = g_waiting = g_after = false;
        g_lineN = g_lineAt = 0;
        g_slog.next = now;
      }
      was = false;
      usleep(1000000);
      continue;
    }
    if (!was)
      g_slog.next = now;
    was = true;
    slogPoll(now);
    if (now - last >= 1000) {
      last = now;
      tick(now, wallSec());
    }
    usleep(200000);
  }
  return 0;
}
// with "Save logs to USB", from the menu and at start; the thread is made the first time and then stays, idle while off
inline void enable(bool on) {
  static bool started;
  g_on = on;
  if (!on || started)
    return;
  pthread_t t;
  if (pthread_create(&t, 0, thread, 0) != 0) {
    if (g_log)
      g_log("CarPlayMenu: drop recorder: thread failed");
    return;
  }
  pthread_detach(t);
  started = true;
}
#endif

}  // namespace droplog
