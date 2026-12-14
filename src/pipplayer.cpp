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
#ifdef CPPIP_CHS
#include "clusterhud.h"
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
void chsIdle() {
  if (!g_chs)
    return;
  chsSummary();
  struct chs_event ev;
  int r;
  while ((r = chs_poll(g_chs, &ev)) == 1) {
    if (ev.display != g_chsDisplay && ev.type != CHS_EV_REFUSED)
      continue;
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
  if (!g_chsClaimed) {
    g_chsExt = x < 0 || y < 0;
    int r = chs_claim(g_chs, g_chsDisplay, CHS_AREA_MAP, CHS_KIND_BITMAP, g_chsExt ? CHS_CLAIM_EXTENDED : 0);
    chsLog("hud video: claim of the HUD map area: ", r, g_chsExt ? " (extended)" : "");
    if (r && r != CHS_E_PENDING)
      return -1;
    g_chsClaimed = true;
  }
  // The area's size: a picture larger than its box is fitted inside it, whole (aspect kept, width a multiple of 4; never cropped).
  // Only once the service knows the unit's family (below): until then the box is asked again every second and neither fitted to nor
  // saved, so map_area (the size the iPhone is asked for from the next start) is the unit's own. Asked again after
  // CHS_EV_CAPS_CHANGED / RESTARTED (chsIdle).
  if (!g_chsProbed && g_api.now_us() >= g_chsProbeNext) {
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
      }
      chsLog("hud video: the map area of the family above, width ", (int)bw, "");
      chsLog("  height ", (int)bh, "");
      unsigned fw = g_chsAskW, fh = g_chsAskH;  // back to the asked box when it fits now
      if (bw && bh && g_chsDisplay == CHS_DISPLAY_CLUSTER) {
        // The cluster (2.0.0-beta.10): the picture always has the box's shape; one of another aspect (the iPhone told another size
        // at this start: Connectivity reads alt_screen once) is cropped in its middle (g_hud.cover), never fitted whole into a
        // smaller picture (up to beta.9 the MINI digital's 800 x 480 became a 240 x 144 one). The MINI digital's box (356 x 144)
        // is 112 rows high with "Map size" Normal (cpm.cpp mapBox: above the mileage row), whole with Full HUD (cluster_map_full).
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
      } else if (bw && bh && (g_chsAskW > bw || g_chsAskH > bh)) {
        fw = bw, fh = pip::hvDiv(g_chsAskH * bw, g_chsAskW);  // fit by width, else by height
        if (fh > bh)
          fh = bh, fw = pip::hvDiv(g_chsAskW * bh, g_chsAskH);
        chsLog("hud video: the map area is smaller than the picture, fitted whole to width ", (int)(fw & ~3u), "");
        chsLog("  height ", (int)fh, "");
      }
      if ((fw & ~3u) != w || fh != h) {
        g_chsFitW = fw & ~3u, g_chsFitH = fh;
        return 0;
      }
    } else if (pr >= 0 && bi.supported && g_chsGuessLogged++ < 3) {
      chsLog("hud video: the cluster's family not known yet (source ", fam, "): the map area asked again in 1 s");
    }
  }
  struct chs_bitmap b;
  memset(&b, 0, sizeof b);
  b.x = (short)x, b.y = (short)y, b.w = (unsigned short)w, b.h = (unsigned short)h;
  b.format = CHS_PIX_ARGB8888;  // BGRA bytes = little-endian 0xAARRGGBB words
  b.flags = g_chsExt ? CHS_BMP_EXTENDED : 0;
  b.pixels = bgra;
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
#ifdef CPPIP_CHS
  // Tester options > Size probe / Sample video (cptest.h): CPM_TEST=size|video, started by the menu plugin
  if (const char *t = getenv("CPM_TEST")) {
    pip::g_log = logLine;
    memset(&g_api, 0, sizeof g_api);
    if (!g_api.load())
      _exit(0);
    pip::HvConfig hc;
    hc.defaults();
    char s[64];
    switchText("hud_video", s, sizeof s);
    hc.parse(s);
    if (cpt::runUntil() > (unsigned)(g_api.now_us() >> 20)) {
      logLine("test: another size probe or sample video is still running");
      _exit(0);
    }
    cpt::runWrite((unsigned)(g_api.now_us() >> 20) + (t[0] == 's' ? 43u : 24u));  // size: 13 steps of 2 s and the set-up; video 15 s
    cpt::Test<pip::UnitApi> tt;
    tt.api = &g_api;
    if (tt.open(hc.display == 1 ? CHS_DISPLAY_CLUSTER : CHS_DISPLAY_HUD)) {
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
    hc.hw = switchOn("hud_video_hw");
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
    logLine(hc.hw ? "hud video: hud_video_hw on: the hardware decoder (a second renderer context), OpenH264 if it fails"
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
          if (!g_hud.shrink(g_chsFitW, g_chsFitH, g_hud.cover))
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
