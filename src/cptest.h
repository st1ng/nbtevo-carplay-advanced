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
#pragma once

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
  void idle() {
    struct chs_event ev;
    while (chs_poll(c, &ev) == 1)
      if (ev.type == CHS_EV_REFUSED && refused < 1000)
        chsLog("test: clusterhud refused, detail ", ev.detail, "");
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
    display = d;
    taken = busy = refused = 0;
    c = chs_open("carplay-test", CHS_ABI);
    if (!c) {
      logLine("test: chs_open failed");
      return false;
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
};

}  // namespace cpt
