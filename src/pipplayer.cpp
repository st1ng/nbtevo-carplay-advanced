// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// libcppip.so — the G30 PiP player (pipplayer.h) as a process of its own, so that the decoder, Screen and the cluster sessions never
// run inside a factory process: the alt-screen probe in Connectivity starts it with spawnle (as librghook's watcher, without
// LD_PRELOAD for the rest)
//   CPM_PIP_PORT=<the probe's feed port> LD_PRELOAD=/fs/sda1/.../libcppip.so /bin/cat
// The constructor runs the player and exits; cat never runs. Off unless the switch file `pip` exists (the probe checks it before
// starting this). Two more switch files, both off by default because they change the car beyond what the plugin does otherwise
// (pip.h Config): `pip_address` (bind to 160.48.199.120, added on vlan73 with ifconfig for the session and deleted at its end) and
// `pip_controller` (our own Guidance controller instead of the factory instance 0xC8). Log: /dev/shmem/cppip.log. A G30 "IC High"
// with an NBT EVO only; nothing of this has run on our side in a car.
extern "C" {
char *getenv(const char *);
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
long lseek(int, long, int);
int rename(const char *, const char *);
int unlink(const char *);
void _exit(int);
}
#include "pipapi.h"
#include "pipplayer.h"
#include "hudvideo.h"
#include "wazeread.h"
#ifdef CPPIP_CHS
#include "clusterhud.h"
#include "pipfollow.h"
#endif

extern "C" {
__attribute__((visibility("hidden"))) void __aeabi_memcpy8(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memcpy4(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memcpy(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr8(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr4(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
}

namespace {
// /dev/shmem is RAM and the player logs every 50 pictures and every 30 s (~120 KB an hour, IDEmu soak 2026-12-11): past 256 KB the
// log starts over, as clusterhud's own log does
const long kLogMax = 256 * 1024;
void logLine(const char *s) {
  int fd = open("/dev/shmem/cppip.log", 0x109 /* O_WRONLY | O_CREAT | O_APPEND */, 0666);
  if (fd < 0)
    return;
  if (lseek(fd, 0, 2 /* SEEK_END */) > kLogMax) {
    close(fd);
    fd = open("/dev/shmem/cppip.log", 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, 0666);
    if (fd < 0)
      return;
    static const char kOver[] = "(cppip.log started over at 256 KB)\n";
    write(fd, kOver, sizeof kOver - 1);
  }
  unsigned long n = 0;
  while (s[n])
    n++;
  write(fd, s, n);
  write(fd, "\n", 1);
  close(fd);
}
bool switchOn(const char *name) {
  static const char *const kDirs[2] = { "/var/opt/hmi/data/rw/carplaymenu/", "/fs/sda1/opt/hmi/data/ID5/carplaymenu/" };
  for (int i = 0; i < 2; i++) {
    char p[128];
    unsigned k = 0;
    for (const char *s = kDirs[i]; *s && k + 1 < sizeof p; s++)
      p[k++] = *s;
    for (const char *s = name; *s && k + 1 < sizeof p; s++)
      p[k++] = *s;
    p[k] = 0;
    int fd = open(p, 0);
    if (fd >= 0) {
      close(fd);
      return true;
    }
  }
  return false;
}
// the switch file's text (first 63 bytes), "" if none
void switchText(const char *name, char *out, unsigned cap) {
  static const char *const kDirs[2] = { "/var/opt/hmi/data/rw/carplaymenu/", "/fs/sda1/opt/hmi/data/ID5/carplaymenu/" };
  out[0] = 0;
  for (int i = 0; i < 2; i++) {
    char p[128];
    unsigned k = 0;
    for (const char *s = kDirs[i]; *s && k + 1 < sizeof p; s++)
      p[k++] = *s;
    for (const char *s = name; *s && k + 1 < sizeof p; s++)
      p[k++] = *s;
    p[k] = 0;
    int fd = open(p, 0);
    if (fd < 0)
      continue;
    long n = read(fd, out, cap - 1);
    close(fd);
    out[n > 0 ? n : 0] = 0;
    return;
  }
}
// One line with what runs, at the start of the player and of a tester picture, so that a log sent in an issue says it (issue #89's
// logs did not): the release from the installer's record (carplaymenu/install_record, "version=..."; "not recorded" where an installer
// wrote none) and the clusterhud service shipped beside the plugin (Plugins/CarPlayMenu/clusterhud.version, build.sh).
void versionsLog(const char *pre) {
  char rec[256], ver[40], chs[24];
  switchText("install_record", rec, sizeof rec);
  ver[0] = 0;
  for (unsigned i = 0; rec[i]; i++) {
    if ((i == 0 || rec[i - 1] == '\n') && rec[i] == 'v' && rec[i + 1] == 'e' && rec[i + 2] == 'r' && rec[i + 3] == 's' &&
        rec[i + 4] == 'i' && rec[i + 5] == 'o' && rec[i + 6] == 'n' && rec[i + 7] == '=') {
      unsigned k = 0;
      for (const char *s = rec + i + 8; *s && *s != '\n' && *s != '\r' && k + 1 < sizeof ver; s++)
        ver[k++] = *s;
      ver[k] = 0;
      break;
    }
  }
  static const char *const kChs[2] = { "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/clusterhud.version",
                                       "/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu/clusterhud.version" };
  chs[0] = 0;
  for (int i = 0; i < 2 && !chs[0]; i++) {
    int fd = open(kChs[i], 0);
    if (fd < 0)
      continue;
    long n = read(fd, chs, sizeof chs - 1);
    close(fd);
    chs[n > 0 ? n : 0] = 0;
    for (unsigned j = 0; chs[j]; j++)
      if (chs[j] == '\n' || chs[j] == '\r')
        chs[j] = 0;
  }
  char m[160];
  unsigned k = 0;
  const char *parts[5] = { pre, "CarPlay Advanced ", ver[0] ? ver : "(not recorded)", ", clusterhud service ",
                           chs[0] ? chs : "(no clusterhud.version)" };
  for (int p = 0; p < 5; p++)
    for (const char *s = parts[p]; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
  m[k] = 0;
  logLine(m);
}
// the HUD video's side of the plugin's test channel (hud.h runCmds): the batch beside the command file, then renamed into place (the
// plugin never sees it half written); the plugin deletes the command file when it takes a batch and writes <file>.done after it
const char kHvCmd[] = "/dev/shmem/carplaymenu-hudcmd", kHvTmp[] = "/dev/shmem/carplaymenu-hudcmd.hv",
           kHvDone[] = "/dev/shmem/carplaymenu-hudcmd.done";
bool exists(const char *p) {
  int fd = open(p, 0);
  if (fd < 0)
    return false;
  close(fd);
  return true;
}
bool writeAll(const char *path, const char *text, unsigned n) {
  int fd = open(path, 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, 0666);
  if (fd < 0)
    return false;
  unsigned at = 0;
  while (at < n) {
    long w = write(fd, text + at, n - at);
    if (w <= 0)
      break;
    at += (unsigned)w;
  }
  close(fd);
  return at == n;
}
// rename() into place; /dev/shmem on the unit refuses it (car 2026-12-02: the .hv file stayed; the shell's mv copies): then straight
// into the command file, which the plugin takes only once its "#end" line is there (hud.h runCmds)
bool hvPut(const char *text, unsigned n) {
  static bool direct = false;
  if (!direct) {
    if (writeAll(kHvTmp, text, n) && rename(kHvTmp, kHvCmd) == 0)
      return true;
    unlink(kHvTmp);
    direct = true;
    logLine("hud video: rename in /dev/shmem refused: batches go straight into the command file");
  }
  return writeAll(kHvCmd, text, n);
}
// the keyframe request for the alt-screen probe (hudvideo.h HvIo.needKey); O_WRONLY | O_CREAT | O_TRUNC
void hvNeedKey() {
  int fd = open("/dev/shmem/cppip.needkey", 0x301, 0666);
  if (fd >= 0)
    close(fd);
}
void hvDump(const unsigned char *bgra, unsigned n) {
  writeAll("/dev/shmem/hudvideo.bgra", (const char *)bgra, n);
}
bool hvPending() {
  return exists(kHvCmd);
}
bool hvDone() {
  return exists(kHvDone);
}
void hvClearDone() {
  unlink(kHvDone);
}
pip::UnitApi g_api;
#ifdef CPPIP_CHS
// hud_video sender 1: the pictures go to the clusterhud service as chs_bitmap (app id "carplay-video", the HUD's map area; the
// extended box when x < 0). The client is compiled in from a clusterhud checkout (build.sh, CLUSTERHUD_SRC), as librghook-chs.so's.
chs_t *g_chs;
bool g_chsClaimed, g_chsExt;
unsigned char g_chsDisplay = CHS_DISPLAY_HUD;  // hud_video's 10th number: 1 = the cluster (G30 / Supra picture-in-picture)
unsigned g_chsRefusedLogged;
unsigned long long g_chsPoll;
// For a tester's log: every 30 s what became of the pictures (taken by the service, busy, refused) and their size
unsigned long g_chsTaken, g_chsBusy, g_chsBad, g_chsW, g_chsH;
unsigned long long g_chsSumNext;
// the map area's box when the pictures asked are larger (chs_bitmap_probe after the claim): the player shrinks to it
unsigned g_chsFitW, g_chsFitH;
// the cluster's map box as clusterhud reports it, kept on the disk (carplaymenu/map_area "w h"): the menu's "Map in cluster" asks the
// iPhone for this size from the next start on (cpm.cpp mapApply, applyAtStart), not the G30 picture-in-picture's 800 x 480
void mapAreaSave(unsigned w, unsigned h) {
  char b[24], n[12];
  unsigned k = 0;
  pip::fmtU(n, "", w);
  for (const char *s = n; *s; s++)
    b[k++] = *s;
  b[k++] = ' ';
  pip::fmtU(n, "", h);
  for (const char *s = n; *s; s++)
    b[k++] = *s;
  b[k++] = '\n';
  int fd = open("/var/opt/hmi/data/rw/carplaymenu/map_area", 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, 0666);
  if (fd < 0)
    return;
  write(fd, b, k);
  close(fd);
  logLine("hud video: the cluster's map box saved to map_area: \"Map in cluster\" uses it after the next restart");
}
// map_area already holds w x h (so it is written only when the cluster's box changed, not at every start)
bool mapAreaIs(unsigned w, unsigned h) {
  char b[32];
  int fd = open("/var/opt/hmi/data/rw/carplaymenu/map_area", 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  unsigned v[2] = { 0, 0 }, k = 0;
  for (long i = 0; i < n && k < 2; i++) {
    if (b[i] >= '0' && b[i] <= '9')
      v[k] = v[k] * 10 + (unsigned)(b[i] - '0');
    else if (i && b[i - 1] >= '0' && b[i - 1] <= '9')
      k++;
  }
  return v[0] == w && v[1] == h;
}
bool g_chsProbed, g_chsTest, g_chsHold;
unsigned long long g_chsTestNext, g_chsGuideNext;
unsigned long long g_chsProbeNext;
unsigned g_chsAskW, g_chsAskH, g_chsGuessLogged;  // the box hud_video asked for (the picture's size before any fit)
// "Full HUD" (an extended claim on the HUD): clusterhud's extended box, once the family is known. A picture is placed inside it (hud_video's
// x / y moved in as little as needed) and, until the menu has asked the iPhone for its shape, cropped in its middle to it (g_chsCover).
// On the 6WB it is the HUD picture cells' 250 x 116 at (-66,-27), 0x2C in its bottom right corner (clusterhud 0.5.16, issue #89): the
// F54's numbers (408 x 119 at x -158) put the map 92 columns left of that box and lost its right and bottom parts at 0x2C's edge.
int g_chsBoxX, g_chsBoxY;
unsigned g_chsBoxW, g_chsBoxH;
bool g_chsCover;
// Full HUD on the MINI F54 (family mini-f5x-hud, extended claim): a black box under the HUD's own speed digits, so they are not read
// against the map; "km/h" right of them stays over the map. In the HUD's coordinates: from the box's left edge to x -11, from y 65 to
// the box's bottom (seen in the car: -16 / 76 left the digits' edges over the map, -11 / 70 still too low). And a left margin: the
// map moved 20 px right in the picture (its right 20 columns dropped, the left 20 black), so the map and the turn card in its top left
// corner do not start at the HUD's left end (the owner, in the car 2026-12-21). HMIEmu's F54 HUD (units 010_002_000, the HUD content texture, x 0 = HUD x -158): the speed's digits are
// right-aligned and end at x -18 (two digits from x -68), "km/h" from x -9 to 28; digits rows 78..114 of 119. Switch hud_speed_box "<right x> <top y> [left margin]"
// moves them (margin 0..64, default 20), any other text in it turns both off. With "Round map corners" the map's two new outer corners (the left edge above the box,
// the bottom edge right of it) are rounded too.
bool g_chsF54;
// The G-series High clusters (g30-high, supra-mid: clusterhud's someip-pip back end) have one picture-in-picture video sink, and the car
// puts it on one display at a time: on the HUD while the HUD is on, on the cluster when it is switched off (the HMI's own setting). The
// map area is available only where the sink is. Up to beta.17 the player claimed the display hud_video named (the menu's HUD or
// cluster) and kept it: with the other one the map was shown nowhere, and turning the HUD off moved the sink and lost the map
// (issue #89, G32 log: "sink on cluster, 620x313" / "hud.map now nobody's", nothing claimed the cluster). Now, on such a car, the map
// goes where the sink is (chsFollow); the sink scales every picture to its own size with the aspect kept (pip_frame.c), so the size
// the iPhone was asked for still serves. hud_video's display stays the first choice while both are available.
bool g_chsPip;
// "Full HUD" was asked (hud_video's x below 0). A picture-in-picture sink has no box beyond its own (the service reports the extended box
// as the nominal one) and places nothing at an offset: the claim is plain, the picture at 0,0, and the sink's box goes to hud_area so
// that Full HUD asks the iPhone for the HUD sink's shape from the next start (up to beta.17 the MINI F54's 408 x 119 at x -158).
bool g_chsExtAsked;
unsigned long long g_chsFollowNext;
// the car (MINI F54): 5 px right of and 11 px above the HMIEmu-measured -16 / 76; the margin as the owner asked
const int kSpeedBoxRight = -11, kSpeedBoxTop = 65, kMapLeft = 20;
bool speedBox(int &right, int &top, int &left) {
  char t[64];
  switchText("hud_speed_box", t, sizeof t);
  right = kSpeedBoxRight, top = kSpeedBoxTop, left = kMapLeft;
  if (!t[0])
    return true;
  int v[3], n = 0;
  for (const char *q = t; *q && n < 3;) {
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')
      q++;
    if (!*q)
      break;
    bool neg = *q == '-';
    if (neg)
      q++;
    if (*q < '0' || *q > '9')
      return false;
    int x = 0;
    while (*q >= '0' && *q <= '9')
      x = x * 10 + (*q++ - '0');
    v[n++] = neg ? -x : x;
  }
  if (n < 2 || (n == 3 && (v[2] < 0 || v[2] > 64)))
    return false;
  right = v[0], top = v[1];
  if (n == 3)
    left = v[2];
  return true;
}
// the HUD's extended box kept on the disk (carplaymenu/hud_area "w h x y"): the menu's "Full HUD" asks the iPhone for it and draws it
// there from the next start on (cpm.cpp mapBox, mapAreaFollow), as map_area does for the cluster
void hudAreaKeep(unsigned w, unsigned h, int x, int y) {
  char b[64], n[16], old[64];
  unsigned k = 0;
  const long vals[4] = { (long)w, (long)h, (long)x, (long)y };
  for (int i = 0; i < 4; i++) {
    if (vals[i] < 0)
      b[k++] = '-';
    pip::fmtU(n, "", (unsigned long)(vals[i] < 0 ? -vals[i] : vals[i]));
    for (const char *s = n; *s; s++)
      b[k++] = *s;
    b[k++] = i < 3 ? ' ' : '\n';
  }
  b[k] = 0;
  const char *path = "/var/opt/hmi/data/rw/carplaymenu/hud_area";
  int fd = open(path, 0);
  if (fd >= 0) {
    long r = read(fd, old, sizeof old - 1);
    close(fd);
    bool same = r == (long)k;
    for (unsigned i = 0; same && i < k; i++)
      same = old[i] == b[i];
    if (same)
      return;
  }
  fd = open(path, 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, 0666);
  if (fd < 0)
    return;
  write(fd, b, k);
  close(fd);
  logLine("hud video: the HUD's whole box saved to hud_area: \"Full HUD\" uses it after the next restart");
}
void chsAppend(char *m, unsigned &k, unsigned cap, const char *s) {
  for (; *s && k + 1 < cap; s++)
    m[k++] = *s;
  m[k] = 0;
}
void chsSummary() {
  unsigned long long now = g_api.now_us();
  if (g_chsSumNext && now < g_chsSumNext)
    return;
  g_chsSumNext = now + 30000000ull;
  if (!g_chs)
    return;
  char m[200], t[32];
  unsigned k = 0;
  chsAppend(m, k, sizeof m,
            g_chsDisplay == CHS_DISPLAY_CLUSTER ? "hud video: 30 s, cluster map area: " : "hud video: 30 s, HUD map area: ");
  pip::fmtU(t, "pictures taken ", g_chsTaken);
  chsAppend(m, k, sizeof m, t);
  pip::fmtU(t, ", busy ", g_chsBusy);
  chsAppend(m, k, sizeof m, t);
  pip::fmtU(t, ", refused ", g_chsBad);
  chsAppend(m, k, sizeof m, t);
  pip::fmtU(t, ", last ", g_chsW);
  chsAppend(m, k, sizeof m, t);
  pip::fmtU(t, "x", g_chsH);
  chsAppend(m, k, sizeof m, t);
  chsAppend(m, k, sizeof m, g_chsClaimed ? ", claimed" : ", not claimed");
  // whether the service shows them: a claim is kept while the area is not available and its pictures are taken all the same (issue
  // #89: "pictures taken, claimed" while the cluster's area had no owner and nothing was shown)
  struct chs_caps caps;
  memset(&caps, 0, sizeof caps);
  if (g_chsClaimed && chs_caps(g_chs, &caps) == CHS_OK && g_chsDisplay < CHS_DISPLAYS) {
    const char *o = caps.display[g_chsDisplay].area[CHS_AREA_MAP].owner, *me = "carplay-video";
    unsigned i = 0;
    while (me[i] && o[i] == me[i])
      i++;
    if (!me[i] && !o[i])
      chsAppend(m, k, sizeof m, ", shown");
    else {
      chsAppend(m, k, sizeof m, ", NOT SHOWN: the area is ");
      chsAppend(m, k, sizeof m, o[0] ? o : "nobody's");
      chsAppend(m, k, sizeof m, caps.display[g_chsDisplay].area[CHS_AREA_MAP].available ? "" : " (not available)");
    }
  }
  logLine(m);
}
void chsLog(const char *pre, int code, const char *post) {
  char m[160], t[24];
  unsigned k = 0;
  for (const char *x = pre; *x && k + 1 < sizeof m; x++)
    m[k++] = *x;
  pip::fmtU(t, code < 0 ? "-" : "", (unsigned long)(code < 0 ? -code : code));
  for (const char *x = t; *x && k + 1 < sizeof m; x++)
    m[k++] = *x;
  for (const char *x = post; *x && k + 1 < sizeof m; x++)
    m[k++] = *x;
  m[k] = 0;
  logLine(m);
}
// A picture-in-picture cluster (above, g_chsPip): the map moved to the display the car's video sink is on, when it is not on the one
// claimed (pipfollow.h). Returns true when the display changed: the claim and the box are asked again.
bool chsFollow() {
  struct chs_caps caps;
  memset(&caps, 0, sizeof caps);
  if (chs_caps(g_chs, &caps) != CHS_OK || g_chsDisplay >= CHS_DISPLAYS)
    return false;
  if (!pipf::isPip(caps))
    return false;
  if (!g_chsPip) {
    g_chsPip = true;
    logLine("hud video: picture-in-picture cluster: the map goes to the display the car's video sink is on (the HUD while it is on, "
            "else the cluster)");
    if (g_chsClaimed && g_chsExt) {  // claimed for Full HUD before the service knew: claimed again plain, the box asked again
      chs_release(g_chs, g_chsDisplay, CHS_AREA_MAP);
      g_chsClaimed = false, g_chsExt = false, g_chsProbed = false, g_chsProbeNext = 0;
      g_chsBoxW = g_chsBoxH = 0, g_chsCover = false;
    }
  }
  const unsigned char other = pipf::target(caps, g_chsDisplay);
  if (other == g_chsDisplay)
    return false;
  if (g_chsClaimed) {
    struct chs_bitmap e;
    memset(&e, 0, sizeof e);
    chs_bitmap(g_chs, g_chsDisplay, CHS_AREA_MAP, &e);  // pixels 0: the picture removed
    chs_release(g_chs, g_chsDisplay, CHS_AREA_MAP);
    g_chsClaimed = false;
  }
  g_chsDisplay = other;
  g_chsProbed = false, g_chsProbeNext = 0, g_chsGuessLogged = 0;
  g_chsBoxW = g_chsBoxH = 0, g_chsCover = false;
  logLine(other == CHS_DISPLAY_CLUSTER ? "hud video: the car moved its video sink to the cluster (the HUD off): the map follows"
                                       : "hud video: the car moved its video sink to the HUD (the HUD on): the map follows");
  return true;
}
bool chsProbe(unsigned w, unsigned h);
void chsIdle() {
  if (!g_chs)
    return;
  chsSummary();
  struct chs_event ev;
  int r;
  bool caps = false;
  while ((r = chs_poll(g_chs, &ev)) == 1) {
    // CHS_EV_CAPS_CHANGED and RESTARTED concern the whole car and come with display 0 (the cluster): up to beta.17 the HUD's player
    // dropped them, so it never claimed again nor asked its box again after the service measured the unit
    if (ev.display != g_chsDisplay && ev.type != CHS_EV_REFUSED && ev.type != CHS_EV_CAPS_CHANGED && ev.type != CHS_EV_RESTARTED)
      continue;
    if (ev.type == CHS_EV_BITMAP_FREE)
      continue;  // the hand-over's own pace (hudvideo.h tries every turn): nothing to log
    if (ev.type == CHS_EV_CAPS_CHANGED || ev.type == CHS_EV_RESTARTED)
      caps = true;
    static const char *const T[] = { "none", "owned", "preempted", "resumed", "factory", "caps changed", "restarted", "refused" };
    char m[96];
    unsigned k = 0;
    for (const char *x = "hud video: clusterhud event "; *x; x++)
      m[k++] = *x;
    for (const char *x = ev.type < 8 ? T[ev.type] : "?"; *x && k + 1 < sizeof m; x++)
      m[k++] = *x;
    m[k] = 0;
    if (ev.type != CHS_EV_REFUSED || g_chsRefusedLogged < 20)  // BUSY refusals come for most pictures: the first 20 only
      logLine(m);
    // claim again: the service came back or measured the HUD (a claim refused while the family was still a guess is not kept in
    // the client's state, car 2026-12-09: the map area stayed without an owner), or the claim itself was refused
    if (ev.type == CHS_EV_RESTARTED || ev.type == CHS_EV_CAPS_CHANGED ||
        (ev.type == CHS_EV_REFUSED && ev.app[0] == 'c' && ev.app[1] == 'l'))
      g_chsClaimed = false;
    // the area's size asked again: the first answer may have come before the service measured the unit (2.0.0-beta.6, MINI digital:
    // a guessed box sometimes saved to map_area, the iPhone then asked for the wrong size and the picture cropped)
    if (ev.type == CHS_EV_RESTARTED || ev.type == CHS_EV_CAPS_CHANGED)
      g_chsProbed = false;
    if (ev.type == CHS_EV_REFUSED && g_chsRefusedLogged < 20) {
      g_chsRefusedLogged++;
      chsLog("  detail ", ev.detail, ev.app[0] == 'c' && ev.app[1] == 'l' ? " (claim)" : " (bitmap)");
    }
    if (ev.type == CHS_EV_REFUSED) {
      struct chs_limit l;
      if (chs_last_limit(g_chs, &l) == 0) {
        chsLog("hud video: clusterhud limit ", l.what, "");
        chsLog("  limit ", l.limit, "");
        chsLog("  asked ", l.asked, "");
      }
    }
  }
  // the sink followed at once after a change, else twice a second (a caps change may come before the sink's own event is in)
  unsigned long long now = g_api.now_us();
  if (caps || now >= g_chsFollowNext) {
    g_chsFollowNext = now + 500000ull;
    chsFollow();
  }
  // the box asked here too, not only when a picture comes: parked with a still map the iPhone sends a picture now and then, and the box
  // was never measured in such a session (issue #89: two pictures in 30 s, no "map area of the family" line, nothing fitted or saved)
  if (g_chsClaimed && !g_chsProbed && g_chsW && g_chsH && !g_chsFitW)
    chsProbe(g_chsW, g_chsH);
}
#include "cptest.h"
// librghook's guidance file: route_state 1, 5 or 6 = a route is being guided
bool chsGuiding() {
  char b[512];
  int fd = open("/dev/shmem/carplaymenu-routeguidance", 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  if (n <= 0)
    return false;
  b[n] = 0;
  static const char kKey[] = "route_state:n:";
  for (long i = 0; i + (long)sizeof kKey - 1 < n; i++) {
    long k = 0;
    while (kKey[k] && b[i + k] == kKey[k])
      k++;
    if (!kKey[k]) {
      char c = b[i + k];
      return c == '1' || c == '5' || c == '6';
    }
  }
  return false;
}
// The area's size, asked of the service (chs_bitmap_probe) from chsPicture with the picture of the moment and from chsIdle with the last
// one (w x h). true: another picture size is wanted (g_chsFitW / g_chsFitH, the player shrinks the next one). A picture larger than its
// box is fitted inside it, whole (aspect kept, width a multiple of 4; never cropped).
// Only once the service knows the unit's family (below): until then the box is asked again every second and neither fitted to nor
// saved, so map_area (the size the iPhone is asked for from the next start) is the unit's own. Asked again after
// CHS_EV_CAPS_CHANGED / RESTARTED (chsIdle).
bool chsProbe(unsigned w, unsigned h) {
  if (g_chsProbed || g_api.now_us() < g_chsProbeNext)
    return false;
  g_chsProbeNext = g_api.now_us() + 1000000ull;
  struct chs_bitmap_info bi;
  memset(&bi, 0, sizeof bi);
  int pr = chs_bitmap_probe(g_chs, g_chsDisplay, CHS_AREA_MAP, &bi);
  // the family known: found on the unit, kept from an earlier start or set by switch (display source not GUESSED). Before that
  // the service runs on its generic profile and the box is another family's. The box itself may stay the profile's: the MINI
  // digital cluster refuses ImageGetSize, so its 356 x 144 is never "measured", and is right.
  struct chs_caps caps;
  memset(&caps, 0, sizeof caps);
  unsigned char fam = chs_caps(g_chs, &caps) == CHS_OK && g_chsDisplay < CHS_DISPLAYS ? caps.display[g_chsDisplay].source : 0;
  bool known = bi.source == CHS_SRC_MEASURED || fam == CHS_SRC_MEASURED || fam == CHS_SRC_PROFILE;
  if (pr >= 0 && bi.supported && known) {
    g_chsProbed = true;
    unsigned bw = g_chsExt && bi.extended.w ? bi.extended.w : bi.nominal.w, bh = g_chsExt && bi.extended.h ? bi.extended.h : bi.nominal.h;
    {
      char m[64];
      unsigned k = 0;
      chsAppend(m, k, sizeof m, "hud video: cluster family ");
      chsAppend(m, k, sizeof m, caps.family[0] ? caps.family : "(not named)");
      logLine(m);
      const char *f54 = "mini-f5x-hud";
      unsigned i = 0;
      while (f54[i] && caps.family[i] == f54[i])
        i++;
      g_chsF54 = !f54[i] && !caps.family[i] && g_chsDisplay != CHS_DISPLAY_CLUSTER;
    }
    chsLog("hud video: the map area of the family above, width ", (int)bw, "");
    chsLog("  height ", (int)bh, "");
    unsigned fw = g_chsAskW, fh = g_chsAskH;  // back to the asked box when it fits now
    if (bw && bh && g_chsDisplay == CHS_DISPLAY_CLUSTER) {
      // The cluster (2.0.0-beta.10): the picture always has the box's shape; one of another aspect (the iPhone told another size
      // at this start: Connectivity reads alt_screen once) is cropped in its middle (g_hud.cover), never fitted whole into a
      // smaller picture (up to beta.9 the MINI digital's 800 x 480 became a 240 x 144 one). The MINI digital's box (356 x 144)
      // is 112 rows high with "HUD mode" Normal (cpm.cpp mapBox: above the mileage row), whole with Full HUD (cluster_map_full).
      if (!mapAreaIs(bw & ~3u, bh))
        mapAreaSave(bw & ~3u, bh);
      unsigned tw = bw & ~3u, th = bh;
      if (tw == 356 && th == 144 && !switchOn("cluster_map_full"))
        th = 112;
      fw = tw < g_chsAskW ? tw : g_chsAskW, fh = th < g_chsAskH ? th : g_chsAskH;
      if ((fw & ~3u) != w || fh != h) {
        chsLog("hud video: the cluster's map box, width ", (int)(fw & ~3u), "");
        chsLog("  height ", (int)fh, "");
      }
    } else if (bw && bh && g_chsExt && bi.extended.w && bi.extended.h) {
      // Full HUD: the whole box. A picture larger than it keeps the box's shape, cropped in its middle (the iPhone is asked for the
      // box itself from the next start: hud_area), never fitted whole into a strip of it
      g_chsBoxX = bi.extended.x, g_chsBoxY = bi.extended.y, g_chsBoxW = bw, g_chsBoxH = bh;
      hudAreaKeep(bw, bh, bi.extended.x, bi.extended.y);
      chsLog("hud video: the HUD's whole box from x ", bi.extended.x, "");
      chsLog("  y ", bi.extended.y, "");
      if (g_chsAskW > bw || g_chsAskH > bh) {
        fw = g_chsAskW < bw ? g_chsAskW : bw, fh = g_chsAskH < bh ? g_chsAskH : bh;
        g_chsCover = true;
        chsLog("hud video: the picture is larger than the HUD's whole box, its middle taken, width ", (int)(fw & ~3u), "");
        chsLog("  height ", (int)fh, "");
      }
    } else if (bw && bh && g_chsPip && g_chsExtAsked && g_chsDisplay == CHS_DISPLAY_HUD) {
      // Full HUD on a picture-in-picture HUD: the sink's own box is the whole box (the service reports no other). Kept as the HUD's
      // whole box at 0,0, so that Full HUD asks the iPhone for the sink's shape from the next start; this session's picture is
      // fitted whole into it (the next branch's rule)
      hudAreaKeep(bw & ~3u, bh, 0, 0);
      if (g_chsAskW > bw || g_chsAskH > bh) {
        fw = bw, fh = pip::hvDiv(g_chsAskH * bw, g_chsAskW);
        if (fh > bh)
          fh = bh, fw = pip::hvDiv(g_chsAskW * bh, g_chsAskH);
      }
    } else if (bw && bh && (g_chsAskW > bw || g_chsAskH > bh)) {
      fw = bw, fh = pip::hvDiv(g_chsAskH * bw, g_chsAskW);  // fit by width, else by height
      if (fh > bh)
        fh = bh, fw = pip::hvDiv(g_chsAskW * bh, g_chsAskH);
      chsLog("hud video: the map area is smaller than the picture, fitted whole to width ", (int)(fw & ~3u), "");
      chsLog("  height ", (int)fh, "");
    }
    if ((fw & ~3u) != w || fh != h) {
      g_chsFitW = fw & ~3u, g_chsFitH = fh;
      return true;
    }
  } else if (pr >= 0 && bi.supported && g_chsGuessLogged++ < 3) {
    chsLog("hud video: the cluster's family not known yet (source ", fam, "): the map area asked again in 1 s");
  }
  return false;
}
static unsigned char g_roundBuf[800 * 480 * 4];  // the rounded copy of a map picture (hud_map_round)
int chsPicture(const unsigned char *bgra, unsigned w, unsigned h, int x, int y) {
  if (!g_chs) {
    g_chs = chs_open("carplay-video", CHS_ABI);
    if (!g_chs) {
      logLine("hud video: chs_open failed");
      return -1;
    }
    logLine("hud video: clusterhud session opened (carplay-video)");
  }
  // Tester options > Size probe / Sample video (cptest.h, a process of its own) holds the area while its file is there: let it go
  if (g_api.now_us() >= g_chsTestNext) {
    g_chsTestNext = g_api.now_us() + 500000ull;
    bool was = g_chsTest;
    g_chsTest = cpt::runUntil() > (unsigned)(g_api.now_us() >> 20);
    if (g_chsTest != was)
      logLine(g_chsTest ? "hud video: a tester picture runs: the map area let go" : "hud video: the tester picture ended: the map again");
    if (g_chsTest && g_chsClaimed) {
      chs_release(g_chs, g_chsDisplay, CHS_AREA_MAP);
      g_chsClaimed = false;
    }
  }
  if (g_chsTest)
    return 0;
  // Map only while guiding (switch hud_video_guided, 2.0.0-beta.7): the area let go while the iPhone guides no route. The guidance is
  // librghook's file in mm-ipod (route_state of iAP2 RouteGuidanceUpdate: 1 route set, 5 rerouting, 6 proceed to route); apps that
  // send no route guidance (Waze may not) show no map with the switch on. Both read every second.
  if (g_api.now_us() >= g_chsGuideNext) {
    g_chsGuideNext = g_api.now_us() + 1000000ull;
    bool was = g_chsHold;
    g_chsHold = switchOn("hud_video_guided") && !chsGuiding();
    if (g_chsHold != was)
      logLine(g_chsHold ? "hud video: no route guidance: the map hidden (Map only while guiding)" : "hud video: route guidance: the map shown");
    if (g_chsHold && g_chsClaimed) {
      struct chs_bitmap e;
      memset(&e, 0, sizeof e);
      chs_bitmap(g_chs, g_chsDisplay, CHS_AREA_MAP, &e);  // pixels 0: the picture removed
      chs_release(g_chs, g_chsDisplay, CHS_AREA_MAP);
      g_chsClaimed = false;
    }
  }
  if (g_chsHold)
    return 0;
  g_chsExtAsked = x < 0 || y < 0;
  if (!g_chsClaimed) {
    // a picture-in-picture sink: no extended box, nothing placed at an offset (g_chsExtAsked above)
    g_chsExt = (x < 0 || y < 0) && !g_chsPip;
    int r = chs_claim(g_chs, g_chsDisplay, CHS_AREA_MAP, CHS_KIND_BITMAP, g_chsExt ? CHS_CLAIM_EXTENDED : 0);
    chsLog(g_chsDisplay == CHS_DISPLAY_CLUSTER ? "hud video: claim of the cluster map area: " : "hud video: claim of the HUD map area: ", r,
           g_chsExt ? " (extended)" : "");
    if (r && r != CHS_E_PENDING)
      return -1;
    g_chsClaimed = true;
  }
  if (chsProbe(w, h))
    return 0;
  if (g_chsPip)
    x = y = 0;
  if (g_chsExt && g_chsBoxW && g_chsBoxH) {  // inside the HUD's whole box, hud_video's place moved in as little as needed
    int x1 = g_chsBoxX + (int)g_chsBoxW - (int)w, y1 = g_chsBoxY + (int)g_chsBoxH - (int)h;
    if (x > x1)
      x = x1;
    if (x < g_chsBoxX)
      x = g_chsBoxX;
    if (y > y1)
      y = y1;
    if (y < g_chsBoxY)
      y = g_chsBoxY;
  }
  const unsigned char *pix = bgra;
  static unsigned roundN;
  static bool roundOn, boxOn;
  static int boxRight, boxTop, boxLeft;
  if ((roundN++ & 15) == 0) {
    roundOn = switchOn("hud_map_round");
    boxOn = speedBox(boxRight, boxTop, boxLeft);
  }
  // the speed box in the picture's columns / rows: [0, bx) x [by, h); none if it misses the picture or leaves no map above or right of it
  int bx = boxRight - x, by = boxTop - y;
  bool box = g_chsF54 && g_chsExt && boxOn && bx > 0 && bx < (int)w - 16 && by > 16 && by < (int)h;
  // the left margin (F54 Full HUD): the map drawn from column ml, columns [0, ml) black
  unsigned ml = g_chsF54 && g_chsExt && boxOn && boxLeft > 0 && (unsigned)boxLeft + 64 <= w ? (unsigned)boxLeft : 0;
  static bool boxLogged;
  if ((box || ml) && !boxLogged) {
    boxLogged = true;
    chsLog("hud video: Full HUD on the F54: black box under the speed digits, to HUD x ", boxRight, "");
    chsLog("  from HUD y ", boxTop, "");
    chsLog("  the map from picture column ", (int)ml, "");
  }
  if ((roundOn || box || ml) && w >= 16 && h >= 16 && w * h * 4 <= sizeof g_roundBuf) {
    // A copy: the decoder's picture is its reference for the next one, so it is never written to.
    if (!ml)
      memcpy(g_roundBuf, bgra, w * h * 4);
    else
      for (unsigned j = 0; j < h; j++) {  // each row moved ml columns right (its last ml dropped), the first ml opaque black
        unsigned char *q = g_roundBuf + j * w * 4;
        memcpy(q + ml * 4, bgra + j * w * 4, (w - ml) * 4);
        for (unsigned i = 0; i < ml; i++)
          q[i * 4] = q[i * 4 + 1] = q[i * 4 + 2] = 0, q[i * 4 + 3] = 0xff;
      }
    if (box)
      for (unsigned j = (unsigned)by; j < h; j++)
        for (unsigned i = 0; i < (unsigned)bx; i++) {
          unsigned char *q = g_roundBuf + (j * w + i) * 4;
          q[0] = q[1] = q[2] = 0, q[3] = 0xff;  // opaque black (a HUD shows black as no light)
        }
    if (roundOn) {
      // "Round map corners": the corners go transparent. Radius a fifth of the shorter side; pixel centres outside the circle.
      // The four corners of the map (its left ones at the margin's column ml) and, with the speed box, its two new outer ones: the
      // left edge's end above the box (rows by - r .. by) and the bottom edge's start right of it (columns bx .. bx + r), each only
      // if the map there is r long.
      unsigned r = (w < h ? w : h) / 5;
      unsigned cbx = (unsigned)bx > ml ? (unsigned)bx : ml;  // where the map's bottom edge starts
      bool cA = box && (unsigned)by >= 2 * r, cB = box && cbx + 2 * r <= w;
      for (unsigned j = 0; j < r; j++)
        for (unsigned i = 0; i < r; i++) {
          long dx = 2 * (long)(r - i) - 1, dy = 2 * (long)(r - j) - 1;
          if (dx * dx + dy * dy <= 4 * (long)r * (long)r)
            continue;
          memset(g_roundBuf + (j * w + ml + i) * 4, 0, 4);
          memset(g_roundBuf + (j * w + (w - 1 - i)) * 4, 0, 4);
          if (!box)
            memset(g_roundBuf + ((h - 1 - j) * w + ml + i) * 4, 0, 4);  // under the box: black already
          memset(g_roundBuf + ((h - 1 - j) * w + (w - 1 - i)) * 4, 0, 4);
          if (cA)
            memset(g_roundBuf + (((unsigned)by - 1 - j) * w + ml + i) * 4, 0, 4);
          if (cB)
            memset(g_roundBuf + ((h - 1 - j) * w + cbx + i) * 4, 0, 4);
        }
    }
    pix = g_roundBuf;
  }
  struct chs_bitmap b;
  memset(&b, 0, sizeof b);
  b.x = (short)x, b.y = (short)y, b.w = (unsigned short)w, b.h = (unsigned short)h;
  b.format = CHS_PIX_ARGB8888;  // BGRA bytes = little-endian 0xAARRGGBB words
  b.flags = g_chsExt ? CHS_BMP_EXTENDED : 0;
  b.pixels = pix;
  int r = chs_bitmap(g_chs, g_chsDisplay, CHS_AREA_MAP, &b);
  g_chsW = w;
  g_chsH = h;
  if (r == 0) {
    g_chsTaken++;
    return 1;
  }
  if (r == CHS_E_BUSY || r == CHS_E_PENDING) {
    g_chsBusy++;
    return 0;
  }
  g_chsBad++;
  chsLog("hud video: chs_bitmap: ", r, "");
  if (r == CHS_E_TOO_BIG) {
    struct chs_limit l;
    if (chs_last_limit(g_chs, &l) == 0) {
      chsLog("  limit ", l.what, "");
      chsLog("  is ", l.limit, "");
      chsLog("  asked ", l.asked, "");
    }
  }
  return r == CHS_E_NOSVC ? 0 : -1;
}
void chsEnd() {
  if (!g_chs)
    return;
  struct chs_bitmap b;
  memset(&b, 0, sizeof b);
  chs_bitmap(g_chs, g_chsDisplay, CHS_AREA_MAP, &b);  // pixels 0: the picture removed
  chs_release(g_chs, g_chsDisplay, CHS_AREA_MAP);
  for (int i = 0; i < 5; i++) {  // the datagrams out before the session ends
    chsIdle();
    g_api.sleep_ms(20);
  }
  chs_close(g_chs);
  g_chs = 0;
  logLine("hud video: clusterhud session closed");
}
#endif
pip::Player<pip::UnitApi> g_player;
pip::HudVideo<pip::UnitApi> g_hud;
}  // namespace

__attribute__((constructor)) void cpPip() {
  // Tester options > Waze arrows (test): the Waze reader (wazeread.h), started by the menu plugin; it ends when its switch goes
  if (getenv("CPM_WAZE")) {
    wzr::run();
    _exit(0);
  }
#ifdef CPPIP_CHS
  // Tester options > Size probe / Sample video (cptest.h): CPM_TEST=size|video, started by the menu plugin; CPM_TEST=full (the Full
  // HUD picture) and CPM_TEST=caps (the cluster family), started by the installer app over SSH, which reads the FULLHUD / CAPS line
  // on standard output
  if (const char *t = getenv("CPM_TEST")) {
    const bool full = t[0] == 'f', capsOnly = t[0] == 'c';
    pip::g_log = logLine;
    memset(&g_api, 0, sizeof g_api);
    if (!g_api.load()) {
      if (full)
        cpt::Out().s("FULLHUD none the system libraries were not found").say();
      if (capsOnly)
        cpt::Out().s("CAPS family=none source=none waited_ms=0").say();
      _exit(0);
    }
    if (capsOnly) {  // draws nothing, claims nothing: no run file, and it may run beside a test or a CarPlay session
      cpt::caps(&g_api);
      _exit(0);
    }
    pip::HvConfig hc;
    hc.defaults();
    char s[64];
    switchText("hud_video", s, sizeof s);
    hc.parse(s);
    if (cpt::runUntil() > (unsigned)(g_api.now_us() >> 20)) {
      logLine("test: another size probe, sample video or full HUD picture is still running");
      if (full)
        cpt::Out().s("FULLHUD none another test is running").say();
      _exit(0);
    }
    // size: 13 steps of 2 s and the set-up; video 15 s; full HUD 20 s and up to 9 s of set-up (the service may start first)
    cpt::runWrite((unsigned)(g_api.now_us() >> 20) + (t[0] == 's' ? 43u : full ? 32u : 24u));
    cpt::Test<pip::UnitApi> tt;
    tt.api = &g_api;
    if (full)
      tt.full();  // always the HUD, whatever hud_video's display
    else if (tt.open(hc.display == 1 ? CHS_DISPLAY_CLUSTER : CHS_DISPLAY_HUD)) {
      if (t[0] == 's')
        tt.size();
      else
        tt.video();
      tt.close();
    }
    unlink(cpt::kRun);
    _exit(0);
  }
#endif
  const char *port = getenv("CPM_PIP_PORT");
  if (!port)
    return;  // preloaded without the probe: nothing
  pip::g_log = logLine;
  {
    // spawnle from the stream-111 thread in mm-ipod: the player inherits that thread's priority (above the HMI's 10), and OpenH264
    // with the colour cut is CPU-bound. Down to 9 before any thread starts (QNX threads inherit it), so the decoder never starves
    // the HMI or the CarPlay stack while the main screen comes back (reason-248 drops: the stock main-screen SETUP waits 10 s).
    // Switch `pip_prio` keeps the inherited priority (A/B). getprio / setprio looked up at run time, as rghook's rg_lower_priority.
    void *lc = dlopen("libc.so.3", 2);
    int (*gp)(int) = lc ? (int (*)(int))dlsym(lc, "getprio") : 0;
    int (*sp)(int, int) = lc ? (int (*)(int, int))dlsym(lc, "setprio") : 0;
    int was = gp ? gp(0) : -1;
    char pm[64];
    if (switchOn("pip_prio") || !sp || was <= 9)
      pip::fmtU(pm, "player: priority kept at ", (unsigned long)(was < 0 ? 0 : was));
    else {
      sp(0, 9);
      pip::fmtU(pm, "player: priority 9, inherited ", (unsigned long)was);
    }
    logLine(pm);
  }
  unsigned p = 0;
  for (const char *s = port; *s >= '0' && *s <= '9'; s++)
    p = p * 10 + (unsigned)(*s - '0');
  if (switchOn("hud_video") && p && p <= 65535) {  // the F54 HUD video (hudvideo.h) instead of the G30 PiP
    memset(&g_api, 0, sizeof g_api);
    if (!g_api.load())
      _exit(0);
    pip::HvConfig hc;
    hc.defaults();
    char s[64];
    switchText("hud_video", s, sizeof s);
    hc.parse(s);
    {
      // The decoder: the unit's hardware (pipdecoder.h, NBT-AAD's hardware session, as Klepic95's G-series build runs it) by default
      // where the map goes to an Ethernet cluster's picture-in-picture (display 1, the installer's cluster choice kombi or both);
      // OpenH264 for the MOST clusters and HUDs, or with them too when `hud_video_hw` is on. Test switch `hud_video_sw`: OpenH264 on
      // the Ethernet cluster as well (A / B). A hardware path that fails closes and OpenH264 goes on, as before.
      char cl[16];
      switchText("cluster", cl, sizeof cl);
      bool eth = hc.display == 1 && ((cl[0] == 'k' && cl[1] == 'o') || (cl[0] == 'b' && cl[1] == 'o'));
      hc.hw = switchOn("hud_video_hw") || (eth && !switchOn("hud_video_sw"));
      if (eth)
        logLine(hc.hw ? "hud video: Ethernet cluster: the hardware decoder by default"
                      : "hud video: Ethernet cluster, hud_video_sw on: the software decoder");
    }
    if (switchOn("hud_video_black")) {  // "[max] [tol]", default 80 14: the dark grey ground to black (the HUD shows black as nothing)
      char b[32];
      switchText("hud_video_black", b, sizeof b);
      unsigned v[2] = { 80, 14 }, k = 0;
      for (const char *q = b; *q && k < 2;) {
        while (*q && (*q < '0' || *q > '9'))
          q++;
        if (!*q)
          break;
        unsigned a = 0;
        while (*q >= '0' && *q <= '9')
          a = a * 10 + (unsigned)(*q++ - '0');
        v[k++] = a > 255 ? 255 : a;
      }
      hc.blackMax = v[0], hc.blackTol = v[1];
      logLine("hud video: hud_video_black on: dark grey drawn black");
    }
    {  // "Guidance in HUD" / "in cluster" (hud_map_mode 2 / 3) and its "Guidance settings" (hud_guidance_mode): 1 Apple Maps mode, 2 Waze mode
      char m[8] = { 0 }, g[8] = { 0 };
      switchText("hud_map_mode", m, sizeof m);
      switchText("hud_guidance_mode", g, sizeof g);
      if ((m[0] == '2' || m[0] == '3') && g[0] == '1' && !hc.blackMax) {
        hc.blackMax = 80, hc.blackTol = 14;
        logLine("hud video: guidance, Apple Maps mode: the card's grey drawn transparent");
      } else if ((m[0] == '2' || m[0] == '3') && g[0] == '2') {
        hc.bar = true;
        logLine("hud video: guidance, Waze mode: only the top turn bar, the map under it cleared");
      }
    }
    hc.fps = switchOn("hud_video_fps");
    if (hc.fps)
      logLine("hud video: hud_video_fps: a picture number 1-100 in the top left corner");
    hc.eager = switchOn("hud_video_eager");
    if (hc.eager)
      logLine("hud video: hud_video_eager: the newest picture as soon as clusterhud is free (no 20 ms gate)");
    hc.bench = switchOn("hud_video_bench");
    if (hc.bench)
      logLine("hud video: hud_video_bench: the last picture again whenever clusterhud is free; pictures every 10 s in this log");
    logLine(hc.hw ? "hud video: the hardware decoder (a second renderer context), OpenH264 if it fails"
                  : "hud video: the software decoder (OpenH264)");
#ifdef CPPIP_CHS
    g_chsDisplay = hc.display == 1 ? CHS_DISPLAY_CLUSTER : CHS_DISPLAY_HUD;
    if (hc.sender != 1) {  // 2.0.0-beta.7: no MOST sender of this app's own; the old test channel (sender 0) is gone
      logLine("hud video: sender 0 in hud_video: clusterhud (sender 1) instead");
      hc.sender = 1;
    }
    g_chsAskW = hc.w, g_chsAskH = hc.h;
    pip::HvIo io = { hvPut, hvPending, hvDone, hvClearDone, hvDump, chsPicture, chsIdle, chsEnd, hvNeedKey };
#else
    pip::HvIo io = { hvPut, hvPending, hvDone, hvClearDone, hvDump, 0, 0, 0, hvNeedKey };
    if (hc.sender == 1)
      logLine("hud video: sender 1 (clusterhud) asked for, but this build has no clusterhud client: the test channel instead");
#endif
    versionsLog("hud video: ");
    char m[96];
    unsigned k = 0;
    const char *head = "hud video: started, picture ";
    for (const char *t = head; *t; t++)
      m[k++] = *t;
    char num[24];
    const unsigned long vals[3] = { hc.w, hc.h, hc.colours };
    const char *sep[3] = { "x", ", colours ", "" };
    for (int i = 0; i < 3; i++) {
      pip::fmtU(num, "", vals[i]);
      for (const char *t = num; *t && k + 1 < sizeof m; t++)
        m[k++] = *t;
      for (const char *t = sep[i]; *t && k + 1 < sizeof m; t++)
        m[k++] = *t;
    }
    m[k] = 0;
    logLine(m);
    bool ok = g_hud.init(&g_api, hc, io);
#ifdef CPPIP_CHS
    if (g_chsDisplay == CHS_DISPLAY_CLUSTER) {  // the cluster's box keeps its shape whatever size the iPhone sends (above)
      char mm[8] = { 0 };
      switchText("hud_map_mode", mm, sizeof mm);
      g_hud.cover = true;
      g_hud.coverTop = mm[0] == '3';  // Guidance in cluster: the turn card or bar is at the top
    }
#endif
    if (!ok || !g_hud.connectFeed((unsigned short)p))
      logLine("hud video: no feed from the probe");
    else
      while (g_hud.step()) {
#ifdef CPPIP_CHS
        if (g_chsFitW) {
          if (!g_hud.shrink(g_chsFitW, g_chsFitH, g_hud.cover || g_chsCover))
            logLine("hud video: could not shrink the picture to the map area");
          g_chsFitW = g_chsFitH = 0;
        }
#endif
      }
    g_hud.stop();
    _exit(0);
  }
  if (!switchOn("pip") || !p || p > 65535) {
    logLine("pip: switch pip off or no feed port: not started");
    _exit(0);
  }
  memset(&g_api, 0, sizeof g_api);
  if (!g_api.load())
    _exit(0);
  pip::Config c;
  c.g30();
  c.producerAddress = switchOn("pip_address");
  c.ownController = switchOn("pip_controller");
  logLine(c.producerAddress ? "pip: producer address 160.48.199.120 (pip_address on)"
                            : "pip: the unit's own address (pip_address off)");
  logLine(c.ownController ? "pip: own Guidance controller (pip_controller on)"
                          : "pip: the factory guidance instance 0xC8 (pip_controller off)");
  if (c.producerAddress) {
    // QNX ifconfig: an alias with a host mask (no new route); deleted at the end. Not tried in a car.
    int r = g_api.run("/sbin/ifconfig", "ifconfig", "vlan73", "160.48.199.120", "netmask", "255.255.255.255", "alias");
    logLine(r == 0 ? "pip: 160.48.199.120 added on vlan73" : "pip: ifconfig failed to add 160.48.199.120 on vlan73");
    if (r != 0)
      _exit(0);
  }
  if (!g_player.init(&g_api, c) || !g_player.connectFeed((unsigned short)p)) {
    logLine("pip: no feed from the probe");
  } else {
    logLine("pip: player started");
    while (g_player.step()) {
    }
  }
  g_player.stop();
  if (c.producerAddress) {
    int r = g_api.run("/sbin/ifconfig", "ifconfig", "vlan73", "160.48.199.120", "delete", (const char *)0, (const char *)0);
    logLine(r == 0 ? "pip: 160.48.199.120 removed from vlan73" : "pip: ifconfig failed to remove 160.48.199.120");
  }
  _exit(0);
}
