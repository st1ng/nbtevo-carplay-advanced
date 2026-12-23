// cptest.h — Tester options > Size probe and Sample video through the clusterhud service (part of libcppip.so, pipplayer.cpp).
//
// Since 2.0.0-beta.7 CarPlay Advanced sends nothing to the cluster or HUD on MOST itself: every picture goes through clusterhud, the
// tester's too. Until beta.6 these two were drawn by the menu plugin's own MOST client (hud.h) on the junction view, and clusterhud,
// drawing the map or the arrow on the same slot, painted over them at once: the MINI digital tester barely saw them (2026-12-13).
//
// The menu plugin starts this as a process of its own, as the alt-screen probe starts the player:
//   CPM_TEST=size|video LD_PRELOAD=/fs/sda1/.../libcppip.so /bin/cat
// It opens a clusterhud session of its own (app id "carplay-test"), claims the map area of hud_video's display (the HUD, or the
// cluster with "Map in cluster"), raises itself above the user's order for 15 s (chs_urgent HIGH, the service's longest), and puts
// /dev/shmem/carplay-test.run in place while it runs: the CarPlay map player (sender 1) lets the area go while that file is there.
//   * Sample video: 15 s of a moving picture at the area's measured size (colour bars scrolling, a white square going round the
//     edge, the picture number 1-100), the next picture whenever the service has taken the last one. Pictures taken every 5 s and at
//     the end go to the log.
//   * Size probe: pictures that code ever bigger (2 kB to 63 kB of F54 C05 data: a checkerboard whose first pixels are one-pixel checks,
//     the target in KB written top left), each held 2 s. A line a step says whether the service took it or refused it, and which of
//     its limits refused it.
//   * Full HUD (CPM_TEST=full, no menu row: the installer app starts it over SSH and asks the user what the HUD shows): one still
//     picture of the HUD map area's extended box (Map settings > HUD mode > Full HUD; MINI F54 410 x 119 at x -158 around the nominal
//     248 x 116 at 0,0), always on the HUD. The nominal box's part: black, a white 3-pixel frame and a big "1"; the rest of the
//     extended box: yellow diagonal stripes on black and a big "2"; a white 2-pixel frame along the extended box's edges. Claimed with
//     CHS_CLAIM_EXTENDED, sent with CHS_BMP_EXTENDED at the extended box's origin, sent again every 2 s, held 20 s. Besides the log
//     it writes single lines to standard output (/bin/cat's, the SSH session's): see Test::full. Needs no CarPlay session:
//     chs_open starts the service when none runs, and the test waits up to 8 s for its measured boxes.
//   * Caps (CPM_TEST=caps, no menu row either): the cluster family on standard output, so that the installer app knows the car
//     without a CarPlay drive; draws nothing and claims nothing. See caps().
#pragma once
#include "pipfollow.h"

namespace cpt {

const char *const kRun = "/dev/shmem/carplay-test.run";
const unsigned kMaxW = 800, kMaxH = 480;
unsigned char g_bgra[kMaxW * kMaxH * 4];
unsigned short g_px16[kMaxW * kMaxH];
unsigned char g_code[65536];
unsigned g_w = 356, g_h = 144;

// 3 x 5 digits, K, B and the decimal point (rows top to bottom, 3 bits each, high bit left), as hud.h's probe had them
const unsigned char kFont[13][5] = { { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 }, { 5, 5, 7, 1, 1 },
                                     { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 1, 1 }, { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 },
                                     { 5, 5, 6, 5, 5 }, { 6, 5, 6, 5, 6 }, { 0, 0, 0, 0, 2 } };

void put(unsigned x, unsigned y, unsigned argb) {  // BGRA bytes, opaque
  if (x >= g_w || y >= g_h)
    return;
  unsigned char *p = g_bgra + (y * g_w + x) * 4;
  p[0] = (unsigned char)argb, p[1] = (unsigned char)(argb >> 8), p[2] = (unsigned char)(argb >> 16), p[3] = 255;
}
// glyphs g[0..n) in white on a black box at x0, y0, cells of sc pixels
void label(const unsigned char *g, unsigned n, unsigned x0, unsigned y0, unsigned sc) {
  const unsigned bw = n * 4 * sc + sc, bh = 7 * sc;
  for (unsigned j = 0; j < bh; j++)
    for (unsigned i = 0; i < bw; i++)
      put(x0 + i, y0 + j, 0x000000);
  for (unsigned c = 0; c < n; c++)
    for (unsigned r = 0; r < 5; r++)
      for (unsigned b = 0; b < 3; b++)
        if (kFont[g[c]][r] >> (2 - b) & 1)
          for (unsigned j = 0; j < sc; j++)
            for (unsigned i = 0; i < sc; i++)
              put(x0 + sc + c * 4 * sc + b * sc + i, y0 + sc + r * sc + j, 0xFFFFFF);
}
unsigned digits(unsigned v, unsigned char *g) {  // v < 1000
  unsigned n = 0;
  if (v >= 100)
    g[n++] = (unsigned char)(v / 100);
  if (v >= 10)
    g[n++] = (unsigned char)(v / 10 % 10);
  g[n++] = (unsigned char)(v % 10);
  return n;
}

void videoPicture(unsigned f) {
  static const unsigned kBars[8] = { 0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x202020 };
  const unsigned sq = g_h / 4 > 8 ? g_h / 4 : 8, ew = g_w - sq, eh = g_h - sq, path = 2 * ew + 2 * eh;
  const unsigned p = (unsigned)(f * 6 - pip::hvDiv(f * 6, path) * path);
  unsigned qx, qy;  // the square runs round the edge
  if (p < ew)
    qx = p, qy = 0;
  else if (p < ew + eh)
    qx = ew, qy = p - ew;
  else if (p < 2 * ew + eh)
    qx = ew - (p - ew - eh), qy = eh;
  else
    qx = 0, qy = eh - (p - 2 * ew - eh);
  for (unsigned j = 0; j < g_h; j++)
    for (unsigned i = 0; i < g_w; i++)
      put(i, j, i - qx < sq && j - qy < sq ? 0xFFFFFF : kBars[pip::hvDiv(i + f * 4, 45) & 7]);
  unsigned char g[3];
  label(g, digits(f % 100 + 1, g), g_w / 8, g_h / 4, 4);
}

// the probe picture in ARGB1555 (g_px16, to count its coded size) and BGRA (g_bgra, what goes to the service)
void probePicture(unsigned fine, unsigned kb10) {
  for (unsigned j = 0; j < g_h; j++)
    for (unsigned i = 0; i < g_w; i++) {
      unsigned c = j * g_w + i < fine ? ((i + j) & 1 ? 0xFFFFFF : 0x0000FF) : ((i >> 7) + (j >> 7)) & 1 ? 0xFF0000 : 0x00FF00;
      put(i, j, c);
    }
  unsigned char g[8];
  unsigned n = 0, whole = kb10 / 10, tenth = kb10 % 10;
  n = digits(whole, g);
  if (tenth)
    g[n++] = 12, g[n++] = (unsigned char)tenth;
  g[n++] = 10, g[n++] = 11;
  label(g, n, 6, 6, 4);
  for (unsigned k = 0; k < g_w * g_h; k++) {
    const unsigned char *p = g_bgra + k * 4;
    g_px16[k] = (unsigned short)(0x8000 | (p[2] >> 3) << 10 | (p[1] >> 3) << 5 | p[0] >> 3);
  }
}

// Full HUD: a filled rectangle [x0, x1) x [y0, y1) and a frame of t pixels inside its edges (both clipped to the picture)
void fillRect(int x0, int y0, int x1, int y1, unsigned argb) {
  for (int j = y0 < 0 ? 0 : y0; j < y1 && j < (int)g_h; j++)
    for (int i = x0 < 0 ? 0 : x0; i < x1 && i < (int)g_w; i++)
      put((unsigned)i, (unsigned)j, argb);
}
void frameRect(int x0, int y0, int x1, int y1, int t, unsigned argb) {
  fillRect(x0, y0, x1, y0 + t, argb);
  fillRect(x0, y1 - t, x1, y1, argb);
  fillRect(x0, y0, x0 + t, y1, argb);
  fillRect(x1 - t, y0, x1, y1, argb);
}
// one digit as big as fits [x0, x1) x [y0, y1) with a margin of m, centred (label's black box: 5 x 7 cells)
void bigDigit(unsigned char d, int x0, int y0, int x1, int y1, int m) {
  const int w = x1 - x0 - 2 * m, h = y1 - y0 - 2 * m;
  if (w < 5 || h < 7)
    return;
  unsigned sc = (unsigned)w / 5, sh = (unsigned)h / 7;
  if (sh < sc)
    sc = sh;
  label(&d, 1, (unsigned)(x0 + (w - (int)(5 * sc)) / 2 + m), (unsigned)(y0 + (h - (int)(7 * sc)) / 2 + m), sc);
}
// The picture at g_w x g_h (the extended box); the nominal box at nx, ny (its origin less the extended one's), nw x nh
void fullPicture(int nx, int ny, int nw, int nh) {
  const int W = (int)g_w, H = (int)g_h;
  int x0 = nx < 0 ? 0 : nx > W ? W : nx, y0 = ny < 0 ? 0 : ny > H ? H : ny;
  int x1 = nx + nw < x0 ? x0 : nx + nw > W ? W : nx + nw, y1 = ny + nh < y0 ? y0 : ny + nh > H ? H : ny + nh;
  for (int j = 0; j < H; j++)
    for (int i = 0; i < W; i++) {
      const bool in = i >= x0 && i < x1 && j >= y0 && j < y1;
      put((unsigned)i, (unsigned)j, !in && ((unsigned)(i + j) >> 4 & 1) ? 0xFFFF00 : 0x000000);  // stripes 16 pixels wide
    }
  frameRect(0, 0, W, H, 2, 0xFFFFFF);
  // "2" in the largest part outside the nominal box: left, right, above or below it (all of it when the two do not overlap)
  int bx0 = 0, by0 = 0, bx1 = W, by1 = H;
  if (x1 > x0 && y1 > y0) {
    const int part[4][4] = { { 0, 0, x0, H }, { x1, 0, W, H }, { x0, 0, x1, y0 }, { x0, y1, x1, H } };
    int best = -1;
    for (int k = 0; k < 4; k++) {
      const int a = (part[k][2] - part[k][0]) * (part[k][3] - part[k][1]);
      if (a > best)
        best = a, bx0 = part[k][0], by0 = part[k][1], bx1 = part[k][2], by1 = part[k][3];
    }
    frameRect(x0, y0, x1, y1, 3, 0xFFFFFF);
    bigDigit(1, x0, y0, x1, y1, 6);
  }
  bigDigit(2, bx0, by0, bx1, by1, 4);
}

// A line of standard output (the SSH session of the installer app; fd 1 of /bin/cat): words and signed numbers, then a newline
struct Out {
  char b[160];
  unsigned k;
  Out() : k(0) {
  }
  Out &s(const char *t) {
    while (*t && k + 2 < sizeof b)
      b[k++] = *t++;
    return *this;
  }
  Out &i(int v) {
    char t[16];
    unsigned n = 0, u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    if (v < 0)
      s("-");
    do
      t[n++] = (char)('0' + u % 10), u /= 10;
    while (u && n < sizeof t);
    while (n && k + 2 < sizeof b)
      b[k++] = t[--n];
    return *this;
  }
  void say() {
    b[k] = 0;
    logLine(b);
    b[k++] = '\n';
    write(1, b, k);
  }
};

// The run file holds the time until which the test holds the area, in units of 2^20 us (about 1 s; now_us >> 20, so no 64-bit
// division): a test that died leaves a stale file, and the player and the next test go by the time in it, not by the file alone.
unsigned runUntil() {
  char b[24];
  int fd = open(kRun, 0);
  if (fd < 0)
    return 0;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  unsigned v = 0;
  for (long i = 0; i < n && b[i] >= '0' && b[i] <= '9'; i++)
    v = v * 10 + (unsigned)(b[i] - '0');
  return v;
}
void runWrite(unsigned until) {
  char b[24], t[24];
  unsigned k = 0, n = 0;
  do
    t[n++] = (char)('0' + until % 10), until /= 10;
  while (until && n < sizeof t);
  while (n)
    b[k++] = t[--n];
  int fd = open(kRun, 0x301 /* O_WRONLY | O_CREAT | O_TRUNC */, 0666);
  if (fd < 0)
    return;
  write(fd, b, k);
  close(fd);
}

template <class A> struct Test {
  A *api;
  chs_t *c;
  unsigned char display;
  unsigned taken, busy, refused;
  unsigned char claimRefused, bitmapRefused;  // the last CHS_EV_REFUSED detail (-CHS_E_*) of a claim / a picture, 0 none
  unsigned bitmapRefusals;
  void idle() {
    struct chs_event ev;
    while (chs_poll(c, &ev) == 1) {
      if (ev.type == CHS_EV_REFUSED && refused < 1000)
        chsLog("test: clusterhud refused, detail ", ev.detail, "");
      if (ev.type == CHS_EV_REFUSED && ev.app[0] == 'c' && ev.app[1] == 'l')
        claimRefused = ev.detail;
      if (ev.type == CHS_EV_REFUSED && ev.app[0] == 'b')
        bitmapRefused = ev.detail, bitmapRefusals++;
      if (ev.type == CHS_EV_OWNED)
        logLine("test: clusterhud: the area is ours");
      if (ev.type == CHS_EV_PREEMPTED)
        logLine("test: clusterhud: another app took the area");
      if (ev.type == CHS_EV_RESUMED)
        logLine("test: clusterhud: the area is ours again");
      if (ev.type == CHS_EV_FACTORY)
        chsLog("test: clusterhud: BMW's own output holds the display: ", ev.detail, " (1 begins, 0 ends)");
    }
  }
  // the picture until the service takes it (at most ms): 0 taken, else the last error
  int send(unsigned ms) {
    struct chs_bitmap b;
    memset(&b, 0, sizeof b);
    b.w = (unsigned short)g_w, b.h = (unsigned short)g_h, b.format = CHS_PIX_ARGB8888, b.pixels = g_bgra;
    unsigned long long until = api->now_us() + ms * 1000ull;
    int r;
    for (;;) {
      r = chs_bitmap(c, display, CHS_AREA_MAP, &b);
      idle();
      if (r == 0) {
        taken++;
        return 0;
      }
      if (r != CHS_E_BUSY && r != CHS_E_PENDING) {
        refused++;
        return r;
      }
      busy++;
      if (api->now_us() >= until)
        return r;
      api->sleep_ms(5);
    }
  }
  bool open(unsigned char d) {
    versionsLog("test: ");
    display = d;
    taken = busy = refused = 0;
    claimRefused = bitmapRefused = 0, bitmapRefusals = 0;
    c = chs_open("carplay-test", CHS_ABI);
    if (!c) {
      logLine("test: chs_open failed");
      return false;
    }
    // A G-series High cluster's picture-in-picture sink serves one display at a time (the HMI's cluster / HUD switch, the display
    // sink's selection): when the asked display has no map area available and the other one has a video sink that is, the test
    // runs on that one, so Sample video tests both by switching the car's setting between two runs. Up to 3 s for the service
    // to know (the sink's first event).
    for (int i = 0; i < 60; i++) {
      struct chs_caps caps;
      memset(&caps, 0, sizeof caps);
      idle();
      if (chs_caps(c, &caps) == CHS_OK && display < CHS_DISPLAYS) {
        const unsigned char to = pipf::target(caps, display);  // the same rule as the map player's (pipfollow.h)
        if (to != display) {
          chsLog("test: the video sink is on the other display: ", to == CHS_DISPLAY_CLUSTER ? 1 : 0, " (1 cluster, 0 HUD)");
          display = to;
          break;
        }
        if (caps.display[display].area[CHS_AREA_MAP].available)
          break;
      }
      api->sleep_ms(50);
    }
    int r = chs_claim(c, display, CHS_AREA_MAP, CHS_KIND_BITMAP, 0);
    chsLog("test: claim of the map area: ", r, display == CHS_DISPLAY_CLUSTER ? " (cluster)" : " (HUD)");
    if (r && r != CHS_E_PENDING)
      return false;
    // the area's measured size, up to 3 s; else the MINI digital's 356 x 144
    for (int i = 0; i < 60; i++) {
      struct chs_bitmap_info bi;
      memset(&bi, 0, sizeof bi);
      idle();
      if (chs_bitmap_probe(c, display, CHS_AREA_MAP, &bi) >= 0 && bi.supported && bi.nominal.w && bi.nominal.h) {
        g_w = bi.nominal.w > kMaxW ? kMaxW : bi.nominal.w & ~3u, g_h = bi.nominal.h > kMaxH ? kMaxH : bi.nominal.h;
        chsLog("test: map area width ", (int)g_w, "");
        chsLog("  height ", (int)g_h, bi.source == CHS_SRC_MEASURED ? " (measured)" : " (not measured: the profile's or a guess)");
        chsLog("  largest picture bytes ", (int)bi.max_picture_bytes, "");
        if (bi.source == CHS_SRC_MEASURED)
          break;
      }
      api->sleep_ms(50);
    }
    chsLog("test: above the user's order for 15 s: ", chs_urgent(c, display, CHS_AREA_MAP, CHS_URGENT_HIGH, 15000), "");
    return true;
  }
  void close() {
    struct chs_bitmap b;
    memset(&b, 0, sizeof b);
    chs_bitmap(c, display, CHS_AREA_MAP, &b);  // pixels 0: the picture removed
    chs_release(c, display, CHS_AREA_MAP);
    for (int i = 0; i < 5; i++) {
      idle();
      api->sleep_ms(20);
    }
    chs_close(c);
  }
  void video() {
    logLine("test: sample video: 15 s, the next picture whenever clusterhud has taken the last one");
    unsigned long long t0 = api->now_us(), last = t0;
    unsigned f = 0, takenLast = 0;
    while (api->now_us() - t0 < 15000000ull) {
      videoPicture(f);
      int r = send(1000);
      if (r == 0)
        f++;
      else if (r != CHS_E_BUSY && r != CHS_E_PENDING) {
        chsLog("test: sample video: refused, error ", r, "");
        api->sleep_ms(200);
      }
      unsigned long long now = api->now_us();
      if (now - last >= 5000000ull) {
        chsLog("test: sample video: pictures taken in the last 5 s: ", (int)(taken - takenLast), "");
        last = now, takenLast = taken;
      }
    }
    chsLog("test: sample video: done, pictures taken ", (int)taken, "");
    chsLog("  refused ", (int)refused, "");
  }
  void size() {
    static const unsigned short kKb10[] = { 20, 25, 30, 35, 40, 60, 80, 120, 160, 240, 320, 480, 630 };
    const unsigned steps = sizeof kKb10 / sizeof kKb10[0];
    logLine("test: size probe: pictures of 2 to 63 kB of C05 data, 2 s each, through clusterhud");
    for (unsigned s = 0; s < steps; s++) {
      unsigned want = kKb10[s] * 1024u / 10, lo = 0, hi = g_w * g_h, n = 0;
      while (lo < hi) {  // the fewest fine pixels that make the picture at least the target
        unsigned mid = (lo + hi) >> 1;
        probePicture(mid, kKb10[s]);
        n = c05::rle16(g_w, g_h, g_px16, g_code, sizeof g_code);
        if (n && n < want)
          lo = mid + 1;
        else
          hi = mid;
      }
      probePicture(lo, kKb10[s]);
      n = c05::rle16(g_w, g_h, g_px16, g_code, sizeof g_code);
      int r = send(2000);
      char m[48];
      pip::fmtU(m, "test: size probe step ", s + 1);
      chsLog(m, (int)n, r == 0 ? " bytes coded: taken" : " bytes coded: NOT taken, error below");
      if (r) {
        chsLog("  error ", r, "");
        struct chs_limit l;
        if (r == CHS_E_TOO_BIG && chs_last_limit(c, &l) == 0) {
          chsLog("  limit ", l.what, "");
          chsLog("  is ", l.limit, "");
          chsLog("  asked ", l.asked, "");
        }
      }
      unsigned long long until = api->now_us() + 2000000ull;
      while (api->now_us() < until) {
        idle();
        api->sleep_ms(50);
      }
    }
    logLine("test: size probe: done");
  }

  // Full HUD (CPM_TEST=full). Standard output, one line each, for the installer app:
  //   FULLHUD shown <ext w> <ext h> <ext x> <ext y> nominal <w> <h>   the picture went to the service (the boxes as it gives them)
  //   FULLHUD done taken <n> refused <n>                             at the end: pictures taken, refused (also later, by event)
  //   FULLHUD refused <error> [limit <what> <limit> asked <asked>]   the first picture refused (CHS_E_*, chs_last_limit)
  //   FULLHUD none <reason>                                          no session, no claim, or no extended box
  // chs_urgent HIGH lasts 15 s at most (the service's limit, then a cool-down): the last 5 s go by the user's order, which the
  // CarPlay map player leaves alone while the run file is there.
  void full() {
    const unsigned kHoldMs = 20000, kAgainMs = 2000;
    display = CHS_DISPLAY_HUD;
    taken = busy = refused = 0;
    claimRefused = bitmapRefused = 0, bitmapRefusals = 0;
    logLine("test: full HUD: one picture of the HUD's extended box, 20 s, through clusterhud");
    c = chs_open("carplay-test", CHS_ABI);  // starts the service if none answers (no CarPlay session needed)
    if (!c) {
      Out().s("FULLHUD none no clusterhud session (chs_open failed)").say();
      return;
    }
    // Up to 8 s from here for the service to come up (started just now when nothing runs) and to measure the HUD: first its answer
    // (the claim is then refused at once if it can never show), then a measured box, else the profile's.
    const unsigned long long setupEnd = api->now_us() + 8000000ull;
    int r = CHS_E_PENDING;
    while (api->now_us() < setupEnd) {
      struct chs_caps caps;
      memset(&caps, 0, sizeof caps);
      idle();
      r = chs_caps(c, &caps);
      const struct chs_area_caps &m = caps.display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP];
      if (r == CHS_OK && (m.available || !(m.installed & CHS_KIND_BITMAP)))  // can show now, or never (the claim says so at once)
        break;
      api->sleep_ms(50);
    }
    chsLog("test: full HUD: clusterhud's answer about the car: ", r, " (0 known, -1 none yet, -3 no service)");
    if (r != CHS_E_NOSVC)
      r = chs_claim(c, display, CHS_AREA_MAP, CHS_KIND_BITMAP, CHS_CLAIM_EXTENDED);
    chsLog("test: full HUD: claim of the HUD map area with the extended box: ", r, "");
    if (r == CHS_E_NOSVC) {
      Out().s("FULLHUD none no clusterhud service (").i(r).s(", not installed or could not start)").say();
      chs_close(c);
      return;
    }
    if (r && r != CHS_E_PENDING) {
      Out().s("FULLHUD none claim refused ").i(r).say();
      chs_close(c);
      return;
    }
    // the boxes: a measured answer preferred (the first is the profile's), until the 8 s are over (at least 1 s after the claim)
    struct chs_bitmap_info bi;
    memset(&bi, 0, sizeof bi);
    int got = CHS_E_PENDING;
    const unsigned long long probeEnd = api->now_us() + 1000000ull > setupEnd ? api->now_us() + 1000000ull : setupEnd;
    while (!claimRefused && api->now_us() < probeEnd) {
      struct chs_bitmap_info b;
      memset(&b, 0, sizeof b);
      idle();
      int q = chs_bitmap_probe(c, display, CHS_AREA_MAP, &b);
      if (q >= 0) {
        bi = b, got = CHS_OK;
        if (b.supported && b.source == CHS_SRC_MEASURED && b.extended.w && b.extended.h)
          break;
      } else if (q != CHS_E_PENDING && got != CHS_OK)
        got = q;
      api->sleep_ms(50);
    }
    idle();
    if (got == CHS_OK)
      logLine(bi.source == CHS_SRC_MEASURED ? "test: full HUD: the boxes used are measured (the HUD answered)"
                                            : "test: full HUD: the boxes used are the profile's (no measured answer within 8 s)");
    const struct chs_box &e = bi.extended, &n = bi.nominal;
    Out why;
    if (claimRefused)
      why.s("claim refused -").i(claimRefused);
    else if (got == CHS_E_NOSVC)
      why.s("no clusterhud service (").i(got).s(", chs_bitmap_probe)");
    else if (got != CHS_OK)
      why.s("no answer about the HUD's pictures (").i(got).s(")");
    else if (!bi.supported)
      why.s("the HUD map area takes no pictures");
    else if (!e.w || !e.h)
      why.s("the extended box is empty");
    else if (e.x == n.x && e.y == n.y && e.w == n.w && e.h == n.h)
      why.s("the extended box is the nominal box ").i(e.w).s(" x ").i(e.h);
    if (why.k) {
      why.b[why.k] = 0;
      Out m;
      m.s("test: full HUD: no extended box (").s(why.b).s(")");
      m.b[m.k] = 0;
      logLine(m.b);
      Out().s("FULLHUD none ").s(why.b).say();
      chs_release(c, display, CHS_AREA_MAP);
      for (int i = 0; i < 5; i++) {
        idle();
        api->sleep_ms(20);
      }
      chs_close(c);
      return;
    }
    g_w = e.w > kMaxW ? kMaxW : e.w & ~3u, g_h = e.h > kMaxH ? kMaxH : e.h;
    fullPicture(n.x - e.x, n.y - e.y, n.w, n.h);
    {
      Out m;
      m.s("test: full HUD: extended box ").i(e.w).s(" x ").i(e.h).s(" at ").i(e.x).s(", ").i(e.y).s(", nominal ").i(n.w).s(" x ");
      m.i(n.h).s(" at ").i(n.x).s(", ").i(n.y).s(bi.source == CHS_SRC_MEASURED ? " (measured)" : " (not measured)").s(", picture ");
      m.i((int)g_w).s(" x ").i((int)g_h).s(", covers areas ").i(bi.extended_covers);
      m.b[m.k] = 0;
      logLine(m.b);
    }
    for (unsigned k = 0; k < g_w * g_h; k++) {  // the F54's C05 size of it, for the log (the service codes it for its unit)
      const unsigned char *p = g_bgra + k * 4;
      g_px16[k] = (unsigned short)(0x8000 | (p[2] >> 3) << 10 | (p[1] >> 3) << 5 | p[0] >> 3);
    }
    chsLog("test: full HUD: F54 C05 bytes ", (int)c05::rle16(g_w, g_h, g_px16, g_code, sizeof g_code), "");
    chsLog("test: full HUD: above the user's order for 15 s: ", chs_urgent(c, display, CHS_AREA_MAP, CHS_URGENT_HIGH, 15000), "");
    struct chs_bitmap b;
    memset(&b, 0, sizeof b);
    b.x = e.x, b.y = e.y, b.w = (unsigned short)g_w, b.h = (unsigned short)g_h, b.format = CHS_PIX_ARGB8888;
    b.flags = CHS_BMP_EXTENDED, b.pixels = g_bgra;
    const unsigned long long t0 = api->now_us();
    unsigned long long next = t0;
    bool first = true;
    while (api->now_us() - t0 < kHoldMs * 1000ull) {
      if (api->now_us() >= next) {
        next += kAgainMs * 1000ull;
        unsigned long long until = api->now_us() + 1000000ull;
        for (;;) {  // until the service takes it, at most 1 s
          r = chs_bitmap(c, display, CHS_AREA_MAP, &b);
          idle();
          if (r != CHS_E_BUSY && r != CHS_E_PENDING)
            break;
          busy++;
          if (api->now_us() >= until)
            break;
          api->sleep_ms(5);
        }
        if (r == 0)
          taken++;
        else if (r != CHS_E_BUSY && r != CHS_E_PENDING)
          refused++;
        if (r)
          chsLog("test: full HUD: picture not taken, error ", r, "");
        if (first) {
          // a refusal by event (a covered area's owner ranks higher, the picture over the unit's limits) comes within moments
          for (int i = 0; i < 10 && r == 0 && !bitmapRefused; i++) {
            api->sleep_ms(50);
            idle();
          }
          if (r == 0 && bitmapRefused)
            r = -(int)bitmapRefused;
          if (r) {
            Out o;
            o.s("FULLHUD refused ").i(r);
            struct chs_limit l;
            memset(&l, 0, sizeof l);
            if (chs_last_limit(c, &l) == 0 && l.what)
              o.s(" limit ").i(l.what).s(" ").i(l.limit).s(" asked ").i(l.asked);
            o.say();
            close();
            return;
          }
          Out().s("FULLHUD shown ").i(e.w).s(" ").i(e.h).s(" ").i(e.x).s(" ").i(e.y).s(" nominal ").i(n.w).s(" ").i(n.h).say();
          first = false;
        }
      }
      idle();
      api->sleep_ms(50);
    }
    Out().s("FULLHUD done taken ").i((int)taken).s(" refused ").i((int)(refused + bitmapRefusals)).say();
    close();
  }
};

// CPM_TEST=caps: which cluster family the car has, without a CarPlay session and without drawing. A session of its own
// ("carplay-probe", which claims nothing, so a running CarPlay session keeps its areas) makes the service start if none runs; up to
// 10 s until chs_caps names a family and every fitted display's figures are measured (the unit answered). Then one line on standard
// output, for the installer app, which reads the service's /dev/shmem/clusterhud-state right after:
//   CAPS family=<family, "none" if unknown> source=<measured|profile|none> waited_ms=<n>
// source: measured (every fitted display measured), profile (the family known from a profile or a guess only), none (no answer:
// no service, or none within 10 s).
template <class A>
void caps(A *api) {
  logLine("test: caps: which cluster family, through clusterhud (claims nothing)");
  chs_t *c = chs_open("carplay-probe", CHS_ABI);
  if (!c) {
    Out().s("CAPS family=none source=none waited_ms=0").say();
    return;
  }
  const unsigned long long t0 = api->now_us();
  struct chs_caps caps;
  memset(&caps, 0, sizeof caps);
  int r = CHS_E_PENDING;
  bool measured = false, known = false;
  while (api->now_us() - t0 < 10000000ull) {
    struct chs_event ev;
    while (chs_poll(c, &ev) == 1) {
    }
    struct chs_caps k;
    memset(&k, 0, sizeof k);
    int q = chs_caps(c, &k);
    if (q == CHS_OK) {
      caps = k, r = q;
      known = caps.family[0] != 0;
      unsigned fitted = 0, meas = 0;
      for (int d = 0; d < CHS_DISPLAYS; d++)
        if (caps.display[d].installed) {
          fitted++;
          if (caps.display[d].source == CHS_SRC_MEASURED)
            meas++;
        }
      measured = known && fitted && meas == fitted;
      if (measured)
        break;
    } else if (r != CHS_OK)
      r = q;
    api->sleep_ms(50);
  }
  const unsigned ms = (unsigned)(api->now_us() - t0) / 1000u;
  chsLog("test: caps: clusterhud's answer ", r, " (0 known, -1 none yet, -3 no service)");
  for (int d = 0; d < CHS_DISPLAYS && r == CHS_OK; d++) {
    Out m;
    m.s("test: caps: display ").i(d).s(d == CHS_DISPLAY_HUD ? " (HUD)" : " (cluster)").s(" fitted ").i(caps.display[d].installed);
    m.s(" source ").i(caps.display[d].source).s(" (1 measured, 2 profile, 3 guessed)");
    m.b[m.k] = 0;
    logLine(m.b);
  }
  char fam[sizeof caps.family + 1];
  unsigned n = 0;
  for (; n < sizeof caps.family && caps.family[n] && r == CHS_OK; n++)  // the service's name, only its plain characters
    fam[n] = caps.family[n] > ' ' && caps.family[n] < 127 ? caps.family[n] : '_';
  fam[n] = 0;
  Out()
      .s("CAPS family=")
      .s(known && r == CHS_OK ? fam : "none")
      .s(" source=")
      .s(measured ? "measured"
         : known  ? "profile"
                  : "none")
      .s(" waited_ms=")
      .i((int)ms)
      .say();
  chs_close(c);
}

}  // namespace cpt
