// wazecard.h — reads Waze's turn card from a picture of the main CarPlay screen: the turn's direction and the distance.
//
// Waze sends the car no route guidance (it never opts in to CarPlay's navigation metadata: route state 0 all along), but
// it draws its next turn in a black card at the top left of the CarPlay screen: an arrow, the distance ("50 m") to its right, the
// street under them, a thin grey line and "and then" with the turn after it. This reads the first row of that card: no street, no
// second turn. wazeread.h takes the pictures (libcppip.so, CPM_WAZE) and hands the result to librghook-chs.so, which draws it as it
// draws Apple Maps' guidance (polygons: also on clusters that show no pictures, as the BMW 6WA).
//
// Freestanding (the head unit's libc): no floating point, no division by a variable (udiv), static buffers only.
//
// How:
//   * the card: the widest run of black (every channel <= 12) in the left half of the top 60 %, at least a quarter of the width;
//     its rows down to the grey line (or the end of the black);
//   * the first row of white (every channel > 128) in the card, bounded by empty rows: the arrow is its first column group (the
//     ink between empty columns), the distance the rest;
//   * a roundabout: the way driven is white, the rest of the ring dark grey (58, 63, 66), so the ring closes only with the grey
//     (every channel > 45). Exit angle = from the hole's centre to the arrow's tip, to 45 degrees, as type 6. The way in is a white
//     stub under the ring; Waze's U-turn has none (its head comes down beside the ring);
//   * another arrow: its largest 8-connected piece. A hole or a shape it cannot read: no result. The two ends of
//     its longest path; the head is the end with more ink near it. Direction in = from the tail's first tenth to the path's 15-30 %,
//     out = from 55-70 % to the last 15 %; the angle between them gives straight, slight, turn, sharp or U-turn, left or right;
//   * the distance: the biggest gap splits the number from the unit. Each digit is matched against wazeglyphs.h's templates (cells,
//     height and top against the first digit's, width), the unit word as a whole. "1,2 km" and "1.2 km" both read 1.2.
// Tested on the computer (tests/test_wazecard.py) on drawn cards and, where present locally, on frames from one car (right, 50 m) and
// Waze 5.30's own cards from Apple's CarPlay Simulator (2026-12-22, day, right-hand traffic): right, left, and a roundabout's right,
// straight, left and U-turn exits. Slight and sharp arrows, a plain U-turn and night colours are drawn by the test only.
#pragma once
#include "wazeglyphs.h"

namespace wz {
typedef unsigned char u8;
typedef unsigned u32;

inline u32 udiv(u32 a, u32 b) {  // a / b by shift and subtract (no __aeabi_uidiv in the head unit's libc)
  if (!b)
    return 0;
  u32 q = 0, r = 0;
  for (int i = 31; i >= 0; i--) {
    r = (r << 1) | ((a >> i) & 1u);
    if (r >= b) {
      r -= b;
      q |= 1u << i;
    }
  }
  return q;
}
inline int iabs(int v) {
  return v < 0 ? -v : v;
}

enum Why {
  kOk,
  kNoCard,       // no black card
  kNoRow,        // a card without a first row of ink
  kNoArrow,      // no arrow piece, or too small
  kArrowHole,    // a ring whose exit is not read
  kArrowShape,   // a shape the rules below do not know
  kNoDistance,   // no digits, or one that matches nothing
  kNoUnit,       // a unit word that matches nothing
};
inline const char *whyText(int w) {
  static const char *const k[] = { "ok", "no card", "no ink row", "no arrow", "roundabout (ring)", "arrow not read", "no distance",
                                    "no unit" };
  return w >= 0 && w <= kNoUnit ? k[w] : "?";
}

struct Result {
  int why;
  int type, angle;  // iAP2 maneuver type (3 straight, 49 / 50 slight left / right, 1 / 2 left / right, 47 / 48 sharp, 4 U-turn, 6
                    // roundabout) and exit angle (positive = right)
  u32 dist_m;       // metres
  int units;        // iAP2 units of the text: 0 km, 1 mi, 2 m, 3 yd, 4 ft
  char dist_s[16];  // the text as read, "50 m"
  int cx0, cy0, cx1, cy1;  // the card (for the log)
  int ax0, ay0, ax1, ay1;  // the arrow
  int in_x, in_y, out_x, out_y;  // the two directions (for the log)
};

// ---- the picture: 32-bit pixels, B G R x (a BMP's order); stride in bytes --------------------------------------------------------
struct Pic {
  const u8 *px;
  int w, h, stride;
  // once the card is found: ink counts only between the first and last black pixel of its row (the map around the rounded corners
  // is not the card)
  const short *lb, *rb;
  int by0, by1;
  const u8 *at(int x, int y) const {
    return px + y * stride + x * 4;
  }
  bool black(int x, int y) const {
    const u8 *p = at(x, y);
    return p[0] <= 12 && p[1] <= 12 && p[2] <= 12;
  }
  bool over(int x, int y, int v) const {
    if (lb && (y < by0 || y > by1 || x <= lb[y - by0] || x >= rb[y - by0]))
      return false;
    const u8 *p = at(x, y);
    return p[0] > v && p[1] > v && p[2] > v;
  }
  bool white(int x, int y) const {
    return over(x, y, 128);
  }
};

const int kMaxW = 720, kMaxH = 300;  // the band read: the left half and the top 60 % of a 1440 x 540 screen at most
const int kMaxA = 200;               // the arrow's box
u8 g_mask[kMaxA * kMaxA];
unsigned short g_dist[kMaxA * kMaxA];
int g_queue[kMaxA * kMaxA];

// ---- the card ---------------------------------------------------------------------------------------------------------------------
// the longest black run in row y within [0, xmax): its start and length
inline int blackRun(const Pic &p, int y, int xmax, int *x0) {
  int best = 0, run = 0;
  for (int x = 0; x < xmax; x++) {
    if (p.black(x, y)) {
      if (++run > best) {
        best = run;
        *x0 = x - run + 1;
      }
    } else
      run = 0;
  }
  return best;
}
short g_lb[kMaxH * 2], g_rb[kMaxH * 2];
inline bool findCard(Pic &p, Result &r) {
  int xmax = p.w / 2 + p.w / 8, ymax = p.h * 3 / 5, minRun = p.w / 4;
  int top = -1, x0 = 0, len = 0, y = 0;
  for (; y < ymax; y++) {
    int s = 0, n = blackRun(p, y, xmax, &s);
    if (n >= minRun) {
      top = y;
      x0 = s;
      len = n;
      break;
    }
  }
  if (top < 0)
    return false;
  // the card's widest rows are below its rounded top: the widest run of the next rows that are a run of their own
  for (y = top; y < top + p.h / 16 && y < ymax; y++) {
    int s = 0, n = blackRun(p, y, xmax, &s);
    if (n > len) {
      len = n;
      x0 = s;
    }
  }
  // down to the grey line between the turn and "and then" (or the card's end): rows where less than half of the card is black.
  // Text breaks a row's run, so the share counts, not the run.
  int bottom = top;
  for (y = top; y < ymax; y++) {
    int k = 0;
    for (int x = x0; x < x0 + len; x++)
      k += p.black(x, y);
    if (k * 2 < len)
      break;
    bottom = y;
    int l = x0, rr = x0 + len - 1;
    while (l < rr && !p.black(l, y))
      l++;
    while (rr > l && !p.black(rr, y))
      rr--;
    g_lb[y - top] = (short)l;
    g_rb[y - top] = (short)rr;
  }
  p.lb = g_lb;
  p.rb = g_rb;
  p.by0 = top;
  p.by1 = bottom;
  r.cx0 = x0;
  r.cx1 = x0 + len - 1;
  r.cy0 = top;
  r.cy1 = bottom;
  return bottom - top >= p.h / 12;
}

// ---- column groups of the first ink row ------------------------------------------------------------------------------------------
struct Span {
  int a, b;
};
inline int columnGroups(const Pic &p, int x0, int x1, int y0, int y1, Span *out, int max) {
  int n = 0, start = -1;
  for (int x = x0; x <= x1 + 1; x++) {
    bool ink = false;
    if (x <= x1)
      for (int y = y0; y <= y1 && !ink; y++)
        ink = p.white(x, y);
    if (ink && start < 0)
      start = x;
    if (!ink && start >= 0) {
      if (n < max)
        out[n++] = { start, x - 1 };
      start = -1;
    }
  }
  return n;
}
inline bool rowHasInk(const Pic &p, int x0, int x1, int y) {
  for (int x = x0; x <= x1; x++)
    if (p.white(x, y))
      return true;
  return false;
}
// the ink box of columns [a, b] in rows [y0, y1]
inline void inkBox(const Pic &p, int a, int b, int y0, int y1, int *top, int *bot) {
  *top = y1;
  *bot = y0;
  for (int y = y0; y <= y1; y++)
    for (int x = a; x <= b; x++)
      if (p.white(x, y)) {
        if (y < *top)
          *top = y;
        if (y > *bot)
          *bot = y;
        break;
      }
}

// ---- the arrow -------------------------------------------------------------------------------------------------------------------
// BFS over g_mask (w x h, 8-connected) from start; g_dist = steps + 1 (0 = not reached). Returns the farthest index.
inline int bfs(int w, int h, int start, int *far) {
  for (int i = 0; i < w * h; i++)
    g_dist[i] = 0;
  int qh = 0, qt = 0, last = start;
  g_queue[qt++] = start;
  g_dist[start] = 1;
  while (qh < qt) {
    int i = g_queue[qh++];
    last = i;
    int y = (int)udiv((u32)i, (u32)w), x = i - y * w;
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++) {
        int nx = x + dx, ny = y + dy;
        if ((dx || dy) && nx >= 0 && ny >= 0 && nx < w && ny < h) {
          int j = ny * w + nx;
          if (g_mask[j] && !g_dist[j]) {
            g_dist[j] = (unsigned short)(g_dist[i] + 1);
            g_queue[qt++] = j;
          }
        }
      }
  }
  *far = g_dist[last];
  return qt;  // pixels reached
}
// the centre of the pixels whose path distance is in [lo, hi] (per mille of the longest), 16ths of a pixel; false if none
inline bool centroid(int w, int h, int D, int lo, int hi, int *cx, int *cy) {
  u32 sx = 0, sy = 0, n = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int d = g_dist[y * w + x];
      if (!d)
        continue;
      int pm = (int)udiv((u32)(d - 1) * 1000u, (u32)(D > 1 ? D - 1 : 1));
      if (pm >= lo && pm <= hi) {
        sx += (u32)x;
        sy += (u32)y;
        n++;
      }
    }
  if (!n)
    return false;
  *cx = (int)udiv(sx * 16u, n);
  *cy = (int)udiv(sy * 16u, n);
  return true;
}
// the pixels 8 % to 22 % of the way along the path from end e (a head's widest part, a tail's plain line)
inline int bandWidth(int w, int h, int e, int *D) {
  bfs(w, h, e, D);
  int n = 0;
  for (int i = 0; i < w * h; i++)
    if (g_dist[i]) {
      int pm = (int)udiv((u32)(g_dist[i] - 1) * 1000u, (u32)(*D > 1 ? *D - 1 : 1));
      n += pm >= 80 && pm <= 220;
    }
  return n;
}
// the angle class of out against in (screen coordinates, y down): 0 straight, 1 slight, 2 turn, 3 sharp, 4 U-turn; *right: to the right
inline int angleClass(int ix, int iy, int ox, int oy, bool *right) {
  int dot = ix * ox + iy * oy, cross = ix * oy - iy * ox;
  *right = cross > 0;
  int c = iabs(cross), d = iabs(dot);
  // tan 22.5 = 0.414, tan 67.5 = 2.414
  if (dot > 0 && c * 1000 <= d * 414)
    return 0;
  if (dot > 0 && c * 414 <= d * 1000)
    return 1;
  if (d * 1000 <= c * 414)
    return 2;
  if (dot < 0 && c * 1000 > d * 414)
    return 3;
  return 4;
}
// g_dist = 1 for the background of g_mask the outside reaches (4-connected, from the empty border)
inline void floodOutside(int w, int h) {
  int qh = 0, qt = 0;
  for (int i = 0; i < w * h; i++)
    g_dist[i] = 0;
  g_queue[qt++] = 0;
  g_dist[0] = 1;
  while (qh < qt) {
    int i = g_queue[qh++], y = (int)udiv((u32)i, (u32)w), x = i - y * w;
    const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    for (int k = 0; k < 4; k++) {
      int nx = x + dx[k], ny = y + dy[k];
      if (nx >= 0 && ny >= 0 && nx < w && ny < h && !g_mask[ny * w + nx] && !g_dist[ny * w + nx]) {
        g_dist[ny * w + nx] = 1;
        g_queue[qt++] = ny * w + nx;
      }
    }
  }
}
// The roundabout whose white part is the ink box [a, b] x [top, bot]: kOk (type 6 and the exit angle), kArrowHole (a ring, its exit not
// read) or kNoArrow (no ring: a turn). xmax: the distance's first column, not to be touched.
inline int readRing(const Pic &p, int a, int b, int top, int bot, int xmax, Result &r) {
  // the grey part can lie left, right and above of the white one
  int s = (b - a > bot - top ? b - a : bot - top) + 1;
  int x0 = a - s, y0 = top - s / 2, x1 = b + s / 2, y1 = bot + 2;
  if (x0 < 0)
    x0 = 0;
  if (y0 < p.by0)
    y0 = p.by0;
  if (x1 > xmax - 2)
    x1 = xmax - 2;
  if (y1 > p.by1)
    y1 = p.by1;
  int w = x1 - x0 + 3, h = y1 - y0 + 3;  // one empty pixel around it
  if (w > kMaxA || h > kMaxA || w < 8 || h < 8)
    return kNoArrow;
  int start = -1;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      int px = x0 + x - 1, py = y0 + y - 1;
      bool in = x > 0 && y > 0 && x < w - 1 && y < h - 1;
      g_mask[y * w + x] = in && p.over(px, py, 45);
      if (start < 0 && in && px >= a && px <= b && py >= top && p.white(px, py))
        start = y * w + x;
    }
  if (start < 0)
    return kNoArrow;
  int far;
  bfs(w, h, start, &far);  // the piece the white arrow is part of
  for (int i = 0; i < w * h; i++)
    g_mask[i] = g_dist[i] ? 1 : 0;
  floodOutside(w, h);
  u32 n = 0, sx = 0, sy = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (!g_mask[y * w + x] && !g_dist[y * w + x]) {
        n++;
        sx += (u32)x;
        sy += (u32)y;
      }
  if (n < 20)
    return kNoArrow;
  int cx = (int)udiv(sx * 4 + n / 2, n), cy = (int)udiv(sy * 4 + n / 2, n);  // the centre, quarter pixels
  int rr = (int)udiv(n * 16u * 113u, 355u);                                  // the hole's radius squared, quarter pixels
  // the stub of the way in: white straight under the ring; without it only the U-turn's shape is known
  int stub = 0, best = 0;
  for (int pass = 0; pass < 2; pass++) {
    int tx = 0, ty = 0, k = 0;
    for (int y = 1; y < h - 1; y++)
      for (int x = 1; x < w - 1; x++) {
        if (!g_mask[y * w + x] || !p.white(x0 + x - 1, y0 + y - 1))
          continue;
        int dx = x * 4 - cx, dy = y * 4 - cy, d2 = dx * dx + dy * dy;
        if (dy > 0 && dx * dx < rr) {  // under the ring's hole
          // 1.7 to 2.1 radii down: past the ring's own line, above the U-turn's head, which reaches under the hole
          stub += !pass && dx * dx * 16 < rr && d2 * 10 > rr * 29 && d2 * 10 < rr * 44;
          continue;
        }
        if (!pass) {
          if (d2 > best)
            best = d2;
        } else if (d2 * 100 >= best * 87) {  // the tip: the farthest pixels (within 7 % of the distance)
          tx += dx;
          ty += dy;
          k++;
        }
      }
    if (!pass)
      continue;
    if (!k || best < rr * 5)  // the head stands well outside the ring
      return kArrowHole;
    r.in_x = 0;
    r.in_y = -1;
    r.out_x = tx;
    r.out_y = ty;
    if (!stub) {
      if (ty <= 0)
        return kArrowHole;
      r.angle = -180;
    } else {
      bool right;
      int c = angleClass(0, -64, tx, ty, &right);
      if (c == 4)
        return kArrowHole;
      r.angle = c * (right ? 45 : -45);
    }
  }
  r.type = 6;
  return kOk;
}
inline int readArrow(const Pic &p, int a, int b, int y0, int y1, int xmax, Result &r) {
  int top, bot;
  inkBox(p, a, b, y0, y1, &top, &bot);
  int w = b - a + 3, h = bot - top + 3;  // one empty pixel around it
  if (bot < top || w > kMaxA || h > kMaxA || w < 6 || h < 6)
    return kNoArrow;
  r.ax0 = a;
  r.ax1 = b;
  r.ay0 = top;
  r.ay1 = bot;
  {
    int k = readRing(p, a, b, top, bot, xmax, r);
    if (k != kNoArrow)
      return k;
  }
  for (int i = 0; i < w * h; i++)
    g_mask[i] = 0;
  int start = -1, n = 0;
  for (int y = 1; y < h - 1; y++)
    for (int x = 1; x < w - 1; x++)
      if (p.white(a + x - 1, top + y - 1)) {
        g_mask[y * w + x] = 1;
        n++;
        if (start < 0)
          start = y * w + x;
      }
  if (n < 20)
    return kNoArrow;
  // the largest piece: keep what a BFS from each unvisited pixel reaches, the biggest one wins (pieces as 2, the rest cleared)
  {
    int best = 0, bestStart = start, far;
    static u8 seen[kMaxA * kMaxA];
    for (int i = 0; i < w * h; i++)
      seen[i] = 0;
    for (int i = 0; i < w * h; i++)
      if (g_mask[i] && !seen[i]) {
        int k = bfs(w, h, i, &far);
        for (int q = 0; q < k; q++)
          seen[g_queue[q]] = 1;
        if (k > best) {
          best = k;
          bestStart = i;
        }
      }
    bfs(w, h, bestStart, &far);
    for (int i = 0; i < w * h; i++)
      g_mask[i] = g_dist[i] ? 1 : 0;
    start = bestStart;
    n = best;
  }
  if (n < 20)
    return kNoArrow;
  // a hole: background the outside cannot reach
  {
    floodOutside(w, h);
    int holes = 0;
    for (int i = 0; i < w * h; i++)
      holes += !g_mask[i] && !g_dist[i];
    if (holes >= 4)
      return kArrowHole;
  }
  // the longest path's ends: farthest from any pixel, then farthest from that one
  int far, e1 = 0, e2 = 0;
  bfs(w, h, start, &far);
  for (int i = 0; i < w * h; i++)
    if (g_dist[i] == far) {
      e1 = i;
      break;
    }
  bfs(w, h, e1, &far);
  for (int i = 0; i < w * h; i++)
    if (g_dist[i] == far) {
      e2 = i;
      break;
    }
  // the head: the end whose cross-section is wider a little way in (a triangle against a line), counted along the path from each end
  int D, w2 = bandWidth(w, h, e2, &D), w1 = bandWidth(w, h, e1, &D);
  int tail = w1 <= w2 ? e1 : e2;
  bfs(w, h, tail, &D);
  if (D < 8)
    return kArrowShape;
  int t0x, t0y, t1x, t1y, h0x, h0y, h1x, h1y;
  if (!centroid(w, h, D, 0, 100, &t0x, &t0y) || !centroid(w, h, D, 150, 300, &t1x, &t1y) || !centroid(w, h, D, 550, 700, &h0x, &h0y) ||
      !centroid(w, h, D, 850, 1000, &h1x, &h1y))
    return kArrowShape;
  int ix = (t1x - t0x) >> 2, iy = (t1y - t0y) >> 2, ox = (h1x - h0x) >> 2, oy = (h1y - h0y) >> 2;  // quarter pixels
  r.in_x = ix;
  r.in_y = iy;
  r.out_x = ox;
  r.out_y = oy;
  // Waze's arrows start upward from the bottom: anything else is a shape these rules do not know
  if (iy >= 0 || iabs(ix) > iabs(iy) || (!ox && !oy))
    return kArrowShape;
  bool right;
  int c = angleClass(ix, iy, ox, oy, &right);
  if (c == 4)  // back the way it came: the side is where the head ends up against the tail
    right = h1x > t0x;
  static const int kTypeL[5] = { 3, 49, 1, 47, 4 }, kTypeR[5] = { 3, 50, 2, 48, 4 }, kAngle[5] = { 0, 45, 90, 135, 180 };
  r.type = right ? kTypeR[c] : kTypeL[c];
  r.angle = c == 0 ? 0 : right ? kAngle[c] : -kAngle[c];
  return kOk;
}

// ---- the distance ----------------------------------------------------------------------------------------------------------------
// gw x gh cells of the box [x0, x1] x [y0, y1]: a cell is on when at least half of its pixels are ink
inline void sample(const Pic &p, int x0, int x1, int y0, int y1, int gw, int gh, u32 *bits) {
  int w = x1 - x0 + 1, h = y1 - y0 + 1;
  static unsigned short on[16 * 12], cnt[16 * 12];
  for (int i = 0; i < gw * gh; i++)
    on[i] = cnt[i] = 0;
  for (int y = 0; y < h; y++) {
    int cy = (int)udiv((u32)(y * gh), (u32)h);
    for (int x = 0; x < w; x++) {
      int cx = (int)udiv((u32)(x * gw), (u32)w), k = cy * gw + cx;
      cnt[k]++;
      on[k] += p.white(x0 + x, y0 + y);
    }
  }
  for (int i = 0; i < (gw * gh + 31) / 32; i++)
    bits[i] = 0;
  for (int i = 0; i < gw * gh; i++)
    if (cnt[i] && on[i] * 2 >= cnt[i])
      bits[i >> 5] |= 1u << (i & 31);
}
inline int popc(u32 v) {
  int n = 0;
  while (v) {
    v &= v - 1;
    n++;
  }
  return n;
}
// the character of a glyph box; ref = the first digit's top and height (0 height: this one is the first)
inline char readGlyph(const Pic &p, int x0, int x1, int y0, int y1, int refTop, int refH) {
  u32 bits[3];
  int w = x1 - x0 + 1, h = y1 - y0 + 1;
  // a small mark low in the line: the decimal point or comma (too few pixels for the cells to tell)
  if (refH && h * 2 <= refH && w * 3 <= refH && y0 >= refTop + refH / 2)
    return '.';
  sample(p, x0, x1, y0, y1, 8, 12, bits);
  int relH = refH ? (int)udiv((u32)h * 64u, (u32)refH) : 64, relTop = refH ? 64 + (int)udiv((u32)iabs(y0 - refTop) * 64u, (u32)refH) * (y0 < refTop ? -1 : 1) : 64;
  int aspect = (int)udiv((u32)w * 64u, (u32)h);
  int best = 1 << 30;
  char c = 0;
  for (u32 g = 0; g < sizeof kGlyphs / sizeof kGlyphs[0]; g++) {
    const Glyph &G = kGlyphs[g];
    int s = 0;
    for (int i = 0; i < 3; i++)
      s += popc(bits[i] ^ G.bits[i]) * 4;
    s += iabs(relH - G.rel_h) + iabs(relTop - G.rel_top) + iabs(aspect - G.aspect) / 2;
    if (s < best) {
      best = s;
      c = G.c;
    }
  }
  return best <= 160 ? c : 0;  // 40 cells of 96 wrong: nothing
}
// A decimal point under the digit's overhang ("7.2": no empty column between them) is a piece of its own, low and small. True: [x0, x1] x
// [*y0, *y1] is digit and point; *y0, *y1 become the digit's own rows and *x1d its last column.
inline bool pointUnderDigit(const Pic &p, int x0, int x1, int *y0, int *y1, int *x1d) {
  int w = x1 - x0 + 3, h = *y1 - *y0 + 3, big = 0, small = 0, pieces = 0, far;
  if (w > kMaxA || h > kMaxA)
    return false;
  int bx = 0, bt = 0, bb = 0, st = 0, sb = 0, sl = 0, sr = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      g_mask[y * w + x] = x > 0 && y > 0 && x < w - 1 && y < h - 1 && p.white(x0 + x - 1, *y0 + y - 1);
  for (int i = 0; i < w * h; i++) {
    if (!g_mask[i])
      continue;
    if (++pieces > 2)
      return false;
    int k = bfs(w, h, i, &far), l = w, rt = 0, t = h, b = 0;
    for (int q = 0; q < k; q++) {
      int y = (int)udiv((u32)g_queue[q], (u32)w), x = g_queue[q] - y * w;
      l = x < l ? x : l;
      rt = x > rt ? x : rt;
      t = y < t ? y : t;
      b = y > b ? y : b;
      g_mask[g_queue[q]] = 0;
    }
    if (k > big) {
      small = big, st = bt, sb = bb, sr = bx;
      big = k, bt = t, bb = b, bx = rt;
      if (small)
        sl = 0;
    } else
      small = k, st = t, sb = b, sr = rt, sl = l;
  }
  int H = bb - bt + 1;
  if (pieces != 2 || !small || st < bt + H / 2 || (sb - st + 1) * 2 > H || (sl && (sr - sl + 1) * 3 > H))
    return false;
  *y1 = *y0 + bb - 1;
  *y0 = *y0 + bt - 1;
  *x1d = x0 + bx - 1;
  return true;
}
inline int readUnit(const Pic &p, int x0, int x1, int y0, int y1) {
  u32 bits[4];
  sample(p, x0, x1, y0, y1, 16, 8, bits);
  int w = x1 - x0 + 1, h = y1 - y0 + 1, aspect = (int)udiv((u32)w * 64u, (u32)h);
  int best = 1 << 30, u = -1;
  for (u32 k = 0; k < sizeof kUnits / sizeof kUnits[0]; k++) {
    int s = iabs(aspect - kUnits[k].aspect) * 2;
    for (int i = 0; i < 4; i++)
      s += popc(bits[i] ^ kUnits[k].bits[i]) * 4;
    if (s < best) {
      best = s;
      u = (int)k;
    }
  }
  return best <= 200 ? u : -1;
}
inline int readDistance(const Pic &p, const Span *g, int n, int y0, int y1, Result &r) {
  if (n < 2)
    return kNoDistance;
  int split = 1, gap = -1;  // the biggest gap: number | unit
  for (int i = 1; i < n; i++)
    if (g[i].a - g[i - 1].b > gap) {
      gap = g[i].a - g[i - 1].b;
      split = i;
    }
  u32 whole = 0, tenths = 0, frac = 0;
  int dec = -1, k = 0, refTop = 0, refH = 0;
  for (int i = 0; i < split; i++) {
    int t, b;
    inkBox(p, g[i].a, g[i].b, y0, y1, &t, &b);
    if (b < t)
      return kNoDistance;
    int last = g[i].b;
    bool point = dec < 0 && pointUnderDigit(p, g[i].a, g[i].b, &t, &b, &last);
    char c = readGlyph(p, g[i].a, last, t, b, refTop, refH);
    if (!refH) {
      if (c < '0' || c > '9')
        return kNoDistance;
      refTop = t;
      refH = b - t + 1;
    }
    if (c >= '0' && c <= '9') {
      if (dec < 0)
        whole = whole * 10 + (u32)(c - '0');
      else {
        if (dec++ == 0)
          tenths = (u32)(c - '0');
        frac = frac * 10 + (u32)(c - '0');
      }
    } else if ((c == '.' || c == ',') && dec < 0)
      dec = 0;
    else
      return kNoDistance;
    if (k < 10)
      r.dist_s[k++] = c == ',' ? '.' : c;
    if (point) {
      dec = 0;
      if (k < 10)
        r.dist_s[k++] = '.';
    }
    if (whole > 99999)
      return kNoDistance;
  }
  if (dec >= 3) {  // "1,000 ft": three digits after the mark are thousands
    if (dec > 3)
      return kNoDistance;
    whole = whole * 1000 + frac;
    tenths = 0;
    int j = 0;
    for (int i = 0; i < k; i++)
      if (r.dist_s[i] != '.')
        r.dist_s[j++] = r.dist_s[i];
    k = j;
  }
  int t = y1, b = y0;
  for (int i = split; i < n; i++) {
    int tt, bb;
    inkBox(p, g[i].a, g[i].b, y0, y1, &tt, &bb);
    if (tt < t)
      t = tt;
    if (bb > b)
      b = bb;
  }
  int u = b >= t ? readUnit(p, g[split].a, g[n - 1].b, t, b) : -1;
  if (u < 0)
    return kNoUnit;
  r.units = kUnits[u].units;
  r.dist_s[k++] = ' ';
  for (const char *s = r.units == 2 ? "m" : r.units == 0 ? "km" : r.units == 1 ? "mi" : r.units == 3 ? "yd" : "ft"; *s && k < 15; s++)
    r.dist_s[k++] = *s;
  r.dist_s[k] = 0;
  u32 v10 = whole * 10 + tenths;  // tenths of the unit
  r.dist_m = r.units == 2 ? udiv(v10 + 5, 10)
             : r.units == 0 ? v10 * 100
             : r.units == 1 ? udiv(v10 * 1609 + 5, 10)
             : r.units == 3 ? udiv(v10 * 914 + 5000, 10000)
                            : udiv(v10 * 3048 + 50000, 100000);
  return kOk;
}

// ---- the whole card --------------------------------------------------------------------------------------------------------------
inline int read(Pic p, Result &r) {
  p.lb = p.rb = 0;
  for (u32 i = 0; i < sizeof r; i++)
    ((u8 *)&r)[i] = 0;
  r.why = kNoCard;
  if (p.w < 64 || p.h < 32 || p.w > kMaxW * 2 || p.h > kMaxH * 2)
    return r.why;
  if (!findCard(p, r))
    return r.why;
  int x0 = r.cx0 + 4, x1 = r.cx1 - 4, y = r.cy0 + 2;
  while (y <= r.cy1 && !rowHasInk(p, x0, x1, y))
    y++;
  int y0 = y;
  while (y <= r.cy1 && rowHasInk(p, x0, x1, y))
    y++;
  int y1 = y - 1;
  if (y0 > r.cy1 || y1 - y0 < 6)
    return r.why = kNoRow;
  Span g[24];
  int n = columnGroups(p, x0, x1, y0, y1, g, 24);
  if (n < 1)
    return r.why = kNoRow;
  r.why = readArrow(p, g[0].a, g[0].b, y0, y1, n > 1 ? g[1].a : x1, r);
  if (r.why != kOk)
    return r.why;
  r.why = readDistance(p, g + 1, n - 1, y0, y1, r);
  return r.why;
}
}  // namespace wz
