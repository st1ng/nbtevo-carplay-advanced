// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// The F54 HUD video: CarPlay's cluster screen (stream 111) drawn on the MINI F54 HUD as C05 pictures, on the head unit only.
// Car-tested pieces (2026-12-02, MINI F54, HMI 1703): the iPhone renders the cluster map at the size the probe describes
// (alt_screen "248 116 2 1 2 16 1"); C05 on junction view 0x13 (frame 3) in the 16-bit coding of tools/hud_c05.py --f54 draws in
// the 250 x 116 box at x = 0 (full HUD: x = -158, about 410 x 119 visible); the cluster takes about one call per 100 ms (ack paced),
// a burst overloads it. On the unit (2026-12-02): the loop below drew the map at ~2 s a picture (8 colours, ~7 KB, 18 calls) from a
// hardware decode (pipdecoder.h, a second mm-renderer context), but that context made CarPlay drop (main stream 110 torn down,
// reason 248, then the session): the stream is now decoded in software (h264sw.h, OpenH264), nothing shared with CarPlay's video.
//
// The loop (one process: libcppip.so, started by the alt-screen probe when the switch file hud_video exists):
//   - the probe's access units -> the software decoder, every one (the next picture depends on them); each decoded picture is copied
//     and the copy replaces the one before;
//   - when the plugin has finished the last picture (it writes carplaymenu-hudcmd.done after every test channel batch), the newest
//     picture is reduced to N colours (median cut, no dithering), coded as C05 and handed to the plugin as ONE ack-paced #v2 batch
//     (written beside the command file and renamed into place); every picture decoded meanwhile is dropped;
//   - the first batch (and every 30th) also shows frame 3 and the junction view (hides frame 1, as hud_c05.py --visible); at the
//     end of the stream a last batch hides them and shows frame 1 again.
// Switch file hud_video: "[w] [h] [colours] [x] [y] [seg] [tx] [sender] [keep] [display] [handle] [terminal]" (handle and terminal:
// see hvBatch; "304 44 16 0 0 2002 1 0 0 0 0x18 0" = the 6WB cluster's top strip) (all optional; default 248 116 8 0 0 438 0 0; w a multiple of
// 4; x, y signed; seg: C05 picture bytes a call, 1..2002 (more than 438 needs the plugin's 2048-byte test channel calls); tx: the calls'
// DSI transmission type 0, 1 (one MOST High message a call: 2002 bytes = one block) or 4). sender 1: the picture goes to the clusterhud
// service instead (HvIo.picture: chs_bitmap of the w x h BGRA picture at x, y into the HUD's map area, the extended box when x < 0;
// the service reduces the colours, codes C05 and paces it; colours, seg and tx are then the service's, see its prefs most_tx).
// Log: /dev/shmem/cppip.log ("hud video: ...").
#pragma once
#include "pipdecoder.h"
#include "h264sw.h"
#include "c05code.h"

namespace pip {

enum {
  kHvMaxW = 800,  // the G30 / Supra cluster's picture-in-picture frame (hud_video's 10th number 1)
  kHvMaxH = 480,
  kHvMaxColours = 255,  // the box index is a byte (car 2026-12-09: 64 / 128 / 255 tried)
  kHvSeg = 438,         // C05 data bytes a call by default (the 448-byte calls of older test channels; 10 are the header)
  kHvSegMax = 2002,     // one MOST High block: 2012 bytes with the header (tx 1)
  kHvBatchMax = 64000,  // the plugin reads up to 65535 bytes of a batch
  kHvDataMax = kHvMaxW * kHvMaxH * 21 / 10 + 16
};

// a / b without the division helpers the unit's libc lacks (__aeabi_uidiv, __aeabi_uldivmod): shift and subtract
inline u32 hvDiv(u32 a, u32 b) {
  if (!b)
    return 0;
  u32 q = 0, r = 0;
  for (int i = 31; i >= 0; i--) {
    r = r << 1 | (a >> i & 1);
    if (r >= b) {
      r -= b;
      q |= 1u << i;
    }
  }
  return q;
}

// ---- N colours from BGRA (median cut on RGB555, count-weighted, no dithering) ----------------------------------------------
struct HvQuant {
  u32 hist[32768];
  u16 entries[32768];        // the distinct RGB555 colours present
  u8 lut[32768];             // colour -> box
  u16 pal16[kHvMaxColours];  // the boxes' colours, F54 16-bit (0x8000 | RGB555)
  u32 nEntries, nBoxes;
  u32 boxLo[kHvMaxColours], boxHi[kHvMaxColours], boxN[kHvMaxColours];  // boxN: pixels in the box, kept on each split

  static u32 comp(u16 c, u32 axis) {
    return axis == 0 ? (c >> 10) & 31 : axis == 1 ? (c >> 5) & 31 : c & 31;
  }
  u32 boxCount(u32 b) const {
    return boxN[b];
  }
  u32 countOf(u32 lo, u32 hi) const {
    u32 t = 0;
    for (u32 i = lo; i < hi; i++)
      t += hist[entries[i]];
    return t;
  }
  // split box b at the count-weighted median of its longest axis; false if it holds one colour
  bool split(u32 b) {
    u32 lo = boxLo[b], hi = boxHi[b];
    if (hi - lo < 2)
      return false;
    u32 mn[3] = { 31, 31, 31 }, mx[3] = { 0, 0, 0 };
    for (u32 i = lo; i < hi; i++)
      for (u32 a = 0; a < 3; a++) {
        u32 v = comp(entries[i], a);
        if (v < mn[a])
          mn[a] = v;
        if (v > mx[a])
          mx[a] = v;
      }
    u32 axis = 0;
    for (u32 a = 1; a < 3; a++)
      if (mx[a] - mn[a] > mx[axis] - mn[axis])
        axis = a;
    if (mx[axis] == mn[axis])
      return false;
    u32 h32[32] = { 0 }, total = 0;
    for (u32 i = lo; i < hi; i++) {
      h32[comp(entries[i], axis)] += hist[entries[i]];
      total += hist[entries[i]];
    }
    u32 cut = mn[axis], run = 0;  // values <= cut go left
    for (u32 v = mn[axis]; v < mx[axis]; v++) {
      run += h32[v];
      cut = v;
      if (run * 2 >= total)
        break;
    }
    u32 i = lo, j = hi;  // partition: [lo, i) <= cut, [i, hi) > cut
    while (i < j) {
      if (comp(entries[i], axis) <= cut)
        i++;
      else {
        u16 t = entries[i];
        entries[i] = entries[--j];
        entries[j] = t;
      }
    }
    if (i == lo || i == hi)
      return false;
    boxHi[b] = i;
    boxLo[nBoxes] = i;
    boxHi[nBoxes] = hi;
    boxN[b] = countOf(lo, i);
    boxN[nBoxes] = countOf(i, hi);
    nBoxes++;
    return true;
  }
  // BGRA w x h -> 16-bit F54 pixels (one per pixel) in N colours at most
  void run(const u8 *bgra, u32 w, u32 h, u32 colours, u16 *out) {
    if (colours < 2)
      colours = 2;
    if (colours > kHvMaxColours)
      colours = kHvMaxColours;
    memset(hist, 0, sizeof hist);
    for (u32 p = 0; p < w * h; p++) {
      const u8 *q = bgra + p * 4;
      hist[(u32)(q[2] >> 3) << 10 | (u32)(q[1] >> 3) << 5 | (q[0] >> 3)]++;
    }
    nEntries = 0;
    for (u32 c = 0; c < 32768; c++)
      if (hist[c])
        entries[nEntries++] = (u16)c;
    nBoxes = 1;
    boxLo[0] = 0;
    boxHi[0] = nEntries;
    boxN[0] = w * h;
    while (nBoxes < colours) {
      u32 best = kHvMaxColours, bestCount = 0;  // the box with the most pixels that can still be split
      bool any = false;
      for (u32 b = 0; b < nBoxes; b++) {
        u32 n = boxCount(b);
        if (boxHi[b] - boxLo[b] >= 2 && (!any || n > bestCount)) {
          best = b;
          bestCount = n;
          any = true;
        }
      }
      if (!any || !split(best)) {
        // the biggest one cannot be split (one value on every axis): try the others once
        bool did = false;
        for (u32 b = 0; b < nBoxes && !did; b++)
          if (b != best)
            did = split(b);
        if (!did)
          break;
      }
    }
    for (u32 b = 0; b < nBoxes; b++) {
      u32 s[3] = { 0, 0, 0 }, n = 0;  // at most 31 x 65536 a sum: 32 bits (no 64-bit division helper on the unit)
      for (u32 i = boxLo[b]; i < boxHi[b]; i++) {
        u16 c = entries[i];
        u32 k = hist[c];
        for (u32 a = 0; a < 3; a++)
          s[a] += comp(c, a) * k;
        n += k;
        lut[c] = (u8)b;
      }
      u32 r = hvDiv(s[0], n), g = hvDiv(s[1], n), bl = hvDiv(s[2], n);
      pal16[b] = (u16)(0x8000 | r << 10 | g << 5 | bl);
    }
    for (u32 p = 0; p < w * h; p++) {
      const u8 *q = bgra + p * 4;
      out[p] = pal16[lut[(u32)(q[2] >> 3) << 10 | (u32)(q[1] >> 3) << 5 | (q[0] >> 3)]];
    }
    keepN = nBoxes;
    keepColours = colours;
  }

  // The palette kept between pictures (hud_video's 9th number, keep %): each picture is first mapped to the last palette (nearest
  // colour); only when more than keep % of its pixels are farther than kHvFar from every kept colour is a new median cut made. Stops
  // the colours jumping from picture to picture (car, 2026-12-09). keep 0: a new cut every picture (as before). True = new palette.
  u32 keepN = 0, keepColours = 0, kept = 0, renewed = 0;
  static const u32 kHvFar = 27;  // squared distance in RGB555 steps: about 3 steps on each axis (24 of 255)
  bool runKeep(const u8 *bgra, u32 w, u32 h, u32 colours, u16 *out, u32 keepPct) {
    if (!keepPct || !keepN || colours != keepColours) {
      run(bgra, w, h, colours, out);
      renewed++;
      return true;
    }
    memset(hist, 0, sizeof hist);
    for (u32 p = 0; p < w * h; p++) {
      const u8 *q = bgra + p * 4;
      hist[(u32)(q[2] >> 3) << 10 | (u32)(q[1] >> 3) << 5 | (q[0] >> 3)]++;
    }
    u32 far = 0;
    for (u32 c = 0; c < 32768; c++) {
      if (!hist[c])
        continue;
      u32 best = 0, bestD = 0xFFFFFFFFu;
      for (u32 b = 0; b < keepN; b++) {
        int d0 = (int)comp((u16)c, 0) - (int)comp(pal16[b], 0), d1 = (int)comp((u16)c, 1) - (int)comp(pal16[b], 1),
            d2 = (int)comp((u16)c, 2) - (int)comp(pal16[b], 2);
        u32 d = (u32)(d0 * d0 + d1 * d1 + d2 * d2);
        if (d < bestD)
          bestD = d, best = b;
      }
      lut[c] = (u8)best;
      if (bestD > kHvFar)
        far += hist[c];
    }
    if (far * 100 > keepPct * w * h) {  // too many pixels far from the kept colours: a new palette
      u16 old[kHvMaxColours];
      u32 oldN = keepN;
      for (u32 b = 0; b < oldN; b++)
        old[b] = pal16[b];
      run(bgra, w, h, colours, out);
      // a new colour near an old one takes the old one's exact value (text stayed green or turned grey picture by picture, car
      // 2026-12-09): the colours of the pixels are swapped in out[] too
      for (u32 b = 0; b < nBoxes; b++) {
        u32 bestD = 0xFFFFFFFFu, best = 0;
        for (u32 o = 0; o < oldN; o++) {
          int d0 = (int)comp(pal16[b], 0) - (int)comp(old[o], 0), d1 = (int)comp(pal16[b], 1) - (int)comp(old[o], 1),
              d2 = (int)comp(pal16[b], 2) - (int)comp(old[o], 2);
          u32 d = (u32)(d0 * d0 + d1 * d1 + d2 * d2);
          if (d < bestD)
            bestD = d, best = o;
        }
        if (oldN && bestD <= 2 * kHvFar && pal16[b] != old[best]) {
          u16 from = pal16[b];
          pal16[b] = old[best];
          for (u32 p = 0; p < w * h; p++)
            if (out[p] == from)
              out[p] = old[best];
        }
      }
      renewed++;
      return true;
    }
    for (u32 p = 0; p < w * h; p++) {
      const u8 *q = bgra + p * 4;
      out[p] = pal16[lut[(u32)(q[2] >> 3) << 10 | (u32)(q[1] >> 3) << 5 | (q[0] >> 3)]];
    }
    kept++;
    return false;
  }
};

// 16-bit F54 pixels (0x8000 | RGB555) back into BGRA, alpha kept: for the clusterhud sender, whose own colour cut then finds exactly
// these colours (RGB555 -> 8 bits -> RGB555 is exact)
inline void hvToBgra(const u16 *px, u32 n, u8 *bgra) {
  for (u32 p = 0; p < n; p++, bgra += 4) {
    u32 r = (px[p] >> 10) & 31, g = (px[p] >> 5) & 31, b = px[p] & 31;
    bgra[0] = (u8)(b << 3 | b >> 2), bgra[1] = (u8)(g << 3 | g >> 2), bgra[2] = (u8)(r << 3 | r >> 2);
  }
}

// ---- the F54 C05 picture data (c05code.h, shared with the size probe) -------------------------------------------------------
inline u32 hvRle16(u32 w, u32 h, const u16 *px, u8 *out, u32 cap) {
  return c05::rle16(w, h, px, out, cap);  // kHvMaxW x kHvMaxH = c05::kMaxW x kMaxH
}

// ---- the test channel batch for one picture -----------------------------------------------------------------------------------
struct HvText {
  char *b;
  u32 n, cap;
  bool ok;
  void str(const char *s) {
    while (*s)
      ch(*s++);
  }
  void ch(char c) {
    if (n + 1 < cap)
      b[n++] = c;
    else
      ok = false;
  }
  void hex(const u8 *d, u32 k) {
    static const char kH[] = "0123456789abcdef";
    for (u32 i = 0; i < k; i++) {
      ch(kH[d[i] >> 4]);
      ch(kH[d[i] & 15]);
    }
  }
};
// "#v2", ack pacing, [terminal], clear the handle, the C05 calls, [show], "#end"; returns the length (0: does not fit).
// handle 0x13 (the default): the junction view, shown with frame 3 (hides frame 1). Any other handle (e.g. the 6WB cluster's
// Road_Icon_11 0x18 at the top of the cluster's navigation area, 305 x 44 there, terminal 0): only its own SetVisibility.
// term: -1 the plugin's terminal (hud_inst), 0 / 2 HUDTerminal 82/00 / 82/02 ("@0" / "@2").
inline u32 hvBatch(const u8 *data, u32 n, int x, int y, bool show, char *out, u32 cap, u32 seg = kHvSeg, u32 tx = 0,
                   u32 handle = 0x13, int term = -1) {
  if (!seg || seg > kHvSegMax)
    return 0;
  u32 segs = hvDiv(n + seg - 1, seg);
  if (!n || segs > 255)
    return 0;
  HvText t = { out, 0, cap, true };
  if (!handle || handle > 0xFF)
    return 0;
  u8 hb = (u8)handle;
  t.str("#v2\n#pace ack 300\n");
  if (term == 0)
    t.str("@0\n");
  else if (term == 2)
    t.str("@2\n");
  if (tx == 1)
    t.str("tx 1\n");
  else if (tx == 4)
    t.str("tx 4\n");
  t.str("220 00");
  t.hex(&hb, 1);
  t.ch('\n');
  for (u32 k = 0; k < segs; k++) {
    u32 at = k * seg, len = n - at < seg ? n - at : seg;
    u8 head[10] = { 0x00, hb, (u8)((u32)x >> 8), (u8)x, (u8)((u32)y >> 8), (u8)y, 0x83, (u8)(k + 1), (u8)segs, 0 };
    t.str("c05 ");
    t.hex(head, 10);
    t.hex(data + at, len);
    t.ch('\n');
  }
  if (show && hb == 0x13)
    t.str("204 000100\n204 001001\n204 001301\n20e 00140013\n");
  else if (show) {
    t.str("204 00");
    t.hex(&hb, 1);
    t.str("01\n");
  }
  t.str("#end\n");
  if (!t.ok)
    return 0;
  out[t.n] = 0;
  return t.n;
}
static const char kHvRestore[] = "#v2\n#pace ack 300\n204 001300\n204 001000\n204 000101\n#end\n";
// the end of the stream on another handle: its picture cleared (the cluster's own guidance uses the slot again)
inline u32 hvRestoreOther(u32 handle, int term, char *out, u32 cap) {
  HvText t = { out, 0, cap, true };
  u8 hb = (u8)handle;
  t.str("#v2\n#pace ack 300\n");
  if (term == 0)
    t.str("@0\n");
  else if (term == 2)
    t.str("@2\n");
  t.str("220 00");
  t.hex(&hb, 1);
  t.str("\n#end\n");
  if (!t.ok)
    return 0;
  out[t.n] = 0;
  return t.n;
}

// the file side, supplied by pipplayer.cpp (fakes in tests/test_hudvideo.py)
struct HvIo {
  bool (*put)(const char *text, u32 n);  // the batch beside the command file, then renamed into place
  bool (*pending)();                     // the command file still there (not taken yet)
  bool (*done)();                        // the plugin's done mark after its last batch
  void (*clearDone)();
  void (*dump)(const u8 *bgra, u32 n);  // optional: the picture read back (/dev/shmem/hudvideo.bgra), the 1st and every 100th
  // sender 1 (clusterhud): the BGRA picture to the service; 1 taken, 0 busy (the last one still going out: try a newer one later),
  // -1 refused (logged by the callee). idle: every turn (the session's heartbeat); end: release at the end. All three or none.
  int (*picture)(const u8 *bgra, u32 w, u32 h, int x, int y);
  void (*idle)();
  void (*end)();
  // optional: ask for a keyframe (/dev/shmem/cppip.needkey; the alt-screen probe's URL watch sends forceKeyFrame). After a damaged
  // picture OpenH264 gives nothing until the next keyframe, and the iPhone sends one only when asked (car, 2026-12-09: the HUD map
  // froze after five decode errors)
  void (*needKey)();
};

struct HvConfig {
  u32 w, h, colours, seg, tx, sender, keep, display;  // display: 0 the HUD, 1 the cluster (picture-in-picture, sender 1)
  u32 handle;      // the C05 handle (11th number; 0x18 = the 6WB cluster's top strip); default 0x13, the junction view
  int x, y, term;  // term: the HUDTerminal (12th number, 0 or 2); -1 the plugin's (hud_inst)
  u32 blackMax, blackTol;  // test switch hud_video_black "[max] [tol]": pixels no brighter than max and no more coloured than tol -> black
  bool bar;               // "Guidance settings > Waze mode": only the top turn bar is kept, the map under it is cleared
  bool fps;                // Tester options > FPS counter (hud_video_fps): a picture number 1-100 in the top left corner
  bool eager;              // Tester options > Picture when free (hud_video_eager): no 20 ms gate (50 ms until 2.0.0-beta.5: 20 pictures a second at most); the newest picture goes as soon as
                           // clusterhud has taken the last one (tried every loop turn, at most 20 ms; a busy picture is not converted again)
  bool bench;              // test switch hud_video_bench: send the last picture again whenever clusterhud is free (pictures a second)
  bool
      hw;  // the test switch hud_video_hw (not in hud_video's numbers): decode with the hardware (pipdecoder.h) instead of OpenH264
  void defaults() {
    w = 248, h = 116, colours = 8, x = 0, y = 0, seg = kHvSeg, tx = 0, sender = 0, keep = 0, display = 0, handle = 0x13, term = -1;
    hw = false;
    blackMax = blackTol = 0;
    bar = false;
    bench = false;
    eager = false;
    fps = false;
  }
  // "[w] [h] [colours] [x] [y] [seg] [tx] [sender] [keep %] [display] [handle] [terminal]" (numbers decimal or 0x..)
  void parse(const char *s) {
    long v[12];
    int k = 0;
    while (*s && k < 12) {
      while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')
        s++;
      if (!*s)
        break;
      bool neg = *s == '-';
      if (neg)
        s++;
      if (*s < '0' || *s > '9')
        break;
      long a = 0;
      if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        for (;; s++) {
          int d = *s >= '0' && *s <= '9'   ? *s - '0'
                  : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
                  : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10
                                           : -1;
          if (d < 0)
            break;
          a = a * 16 + d;
        }
      } else
        while (*s >= '0' && *s <= '9')
          a = a * 10 + (*s++ - '0');
      v[k++] = neg ? -a : a;
    }
    if (k >= 2 && v[0] >= 4 && v[0] <= kHvMaxW && v[0] % 4 == 0 && v[1] >= 1 && v[1] <= kHvMaxH)
      w = (u32)v[0], h = (u32)v[1];
    if (k >= 3 && (v[2] == 0 || (v[2] >= 2 && v[2] <= kHvMaxColours)))  // 0: no cut (sender 1; the test channel takes the most)
      colours = (u32)v[2];
    if (k >= 4 && v[3] >= -32768 && v[3] <= 32767)
      x = (int)v[3];
    if (k >= 5 && v[4] >= -32768 && v[4] <= 32767)
      y = (int)v[4];
    if (k >= 6 && v[5] >= 1 && v[5] <= kHvSegMax)
      seg = (u32)v[5];
    if (k >= 7 && (v[6] == 0 || v[6] == 1 || v[6] == 4))
      tx = (u32)v[6];
    if (k >= 8 && (v[7] == 0 || v[7] == 1))
      sender = (u32)v[7];
    if (k >= 9 && v[8] >= 0 && v[8] <= 100)
      keep = (u32)v[8];
    if (k >= 10 && (v[9] == 0 || v[9] == 1))
      display = (u32)v[9];
    if (k >= 11 && v[10] >= 1 && v[10] <= 0xFF)
      handle = (u32)v[10];
    if (k >= 12 && (v[11] == 0 || v[11] == 2))
      term = (int)v[11];
  }
};

template <class A>
struct HudVideo {
  A *api;
  HvIo io;
  HvConfig cfg;
  u32 cfgW0, cfgH0;  // the box hud_video asked for: shrink() fits inside it, and can go back up to it after a new measure
  void *sw;  // the software decoder (h264sw.h; OpenH264): no renderer context, nothing shared with CarPlay's own video
  // hud_video_hw (test switch): NBT-AAD's hardware path instead. A second context of the factory mm-renderer decodes (IVA-HD) into a
  // hidden window and Screen scales it into a cfg.w x cfg.h read-back on a thread of its own (pipdecoder.h Decoder in plain mode,
  // Capture). The software decoder was made because a CarPlay drop (reason 248, car 2026-12-02) came with this path; such drops came
  // again without it (2026-12-09), hence the switch for the A / B test (docs/NEXT_CAR_SESSION.md). Any failure of the hardware path
  // closes it and the software decoder goes on (from the next keyframe, which is asked for).
  Decoder<A> *dec;
  Capture<A> *cap;
  bool hwOn, hwOpen;
  u8 *yuv;  // the newest decoded picture, I420 without padding (yw x yh)
  u32 yw, yh, yuvCap;
  u16 xmap[kHvMaxW + 1], ymap[kHvMaxH + 1];  // the decoded picture's columns / rows that make up each of cfg.w x cfg.h (box edges)
  u32 mapW, mapH, errors;
  Sock feed;
  int feedFd;
  bool decOpen, busy, fresh, everShown, prepared;
  u32 drawn, dropped, taken;
  unsigned long long sentAt, startedAt, triedAt, lastPicAt = 0, keyAskedAt = 0;
  unsigned long long benchAt = 0;  // hud_video_bench: the start of the current 10 s
  u32 benchDrawn = 0;
  u32 keyAsks = 0;
  u32 refused;
  u8 *pic, *au, *data;
  u16 *px;
  char *batch;
  HvQuant *q;
  u32 auHave, auWant, lenHave;
  u8 lenBuf[4];

  // a smaller picture from now on (clusterhud's map area is smaller than asked: the MINI digital cluster's 356 x 144); the buffers
  // stay those of the first size. Not with the hardware decoder (its read-back size is fixed at its start).
  // cover: fill w x h from the middle of the decoded picture (its aspect differs: the MINI digital's 356 x 144 junction view from the
  // 800 x 480 asked for "Map in cluster"), the rest of the picture cut off, instead of a smaller picture with the box's aspect lost
  bool cover = false;
  bool coverTop = false;  // cover from the top rather than the middle (guidance: the turn bar or card sits at the top)
  bool shrink(u32 w, u32 h, bool coverIt = false) {
    if (hwOn || w < 4 || h < 1 || w > cfgW0 || h > cfgH0 || ((w & ~3u) == cfg.w && h == cfg.h && coverIt == cover))
      return false;
    cfg.w = w & ~3u, cfg.h = h;
    cover = coverIt;
    mapW = mapH = 0;  // the scaling maps again
    return true;
  }
  bool init(A *a, const HvConfig &c, const HvIo &f) {
    api = a;
    cfg = c;
    cfgW0 = c.w, cfgH0 = c.h;
    io = f;
    sw = 0;
    yuv = 0;
    dec = 0;
    cap = 0;
    hwOn = cfg.hw;
    hwOpen = false;
    yw = yh = yuvCap = mapW = mapH = errors = 0;
    feedFd = -1;
    decOpen = busy = fresh = everShown = prepared = false;
    drawn = dropped = taken = 0;
    sentAt = startedAt = triedAt = 0;
    refused = 0;
    if (cfg.sender == 1 && (!io.picture || !io.idle || !io.end))
      cfg.sender = 0;
    auHave = auWant = lenHave = 0;
    pic = (u8 *)a->malloc_(c.w * c.h * 4);
    au = (u8 *)a->malloc_(kMaxPayload);
    data = (u8 *)a->malloc_(kHvDataMax);
    px = (u16 *)a->malloc_(c.w * c.h * 2);
    batch = (char *)a->malloc_(kHvBatchMax + 1);
    q = (HvQuant *)a->malloc_(sizeof(HvQuant));
    if (hwOn) {
      dec = (Decoder<A> *)a->malloc_(sizeof(Decoder<A>));
      cap = (Capture<A> *)a->malloc_(sizeof(Capture<A>));
      if (!dec || !cap)
        return false;
      dec->init(a);
      memset(cap, 0, sizeof *cap);
    }
    return pic && au && data && px && batch && q;
  }
  bool connectFeed(u16 port) {
    if (!feed.load())
      return false;
    feedFd = feed.socket_(kAfInet, kSockStream, 0);
    if (feedFd < 0)
      return false;
    static const u8 kLoop[4] = { 127, 0, 0, 1 };
    Addr r;
    r.set(kLoop, port);
    if (feed.connect_(feedFd, &r, sizeof r) < 0)
      return false;
    Tv tv;
    tv.set(20);
    feed.setsockopt_(feedFd, kSolSocket, kSoRcvTimeo, &tv.t, sizeof tv.t);
    startedAt = api->now_us();
    lastPicAt = keyAskedAt = 0;
    keyAsks = 0;
    return true;
  }
  // as Player::readUnit: 1 a whole access unit, 0 not yet, -1 the feed ended
  int readUnit() {
    if (!auWant) {
      while (lenHave < 4) {
        long r = feed.recv_(feedFd, lenBuf + lenHave, 4 - lenHave, 0);
        if (r == 0)
          return -1;
        if (r < 0)
          return 0;
        lenHave += (u32)r;
      }
      u32 n = get32(lenBuf);
      lenHave = 0;
      if (!n || n > kMaxPayload)
        return -1;
      auWant = n;
      auHave = 0;
    }
    while (auHave < auWant) {
      long r = feed.recv_(feedFd, au + auHave, auWant - auHave, 0);
      if (r == 0)
        return -1;
      if (r < 0)
        return 0;
      auHave += (u32)r;
    }
    return 1;
  }
  void logNum(const char *pre, u32 a, const char *mid, u32 b, const char *post) {
    if (!g_log)
      return;
    char m[160], t[24];
    u32 k = 0;
    for (const char *s = pre; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
    fmtU(t, "", a);
    for (const char *s = t; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
    for (const char *s = mid; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
    fmtU(t, "", b);
    for (const char *s = t; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
    for (const char *s = post; *s && k + 1 < sizeof m; s++)
      m[k++] = *s;
    m[k] = 0;
    g_log(m);
  }
  // a decoded picture into yuv (the decoder reuses its buffers at the next access unit)
  bool keep(const H264Pic &p) {
    if (p.w < 2 || p.h < 2 || p.w > 4096 || p.h > 4096)
      return true;  // ignored
    u32 w = (u32)p.w & ~1u, h = (u32)p.h & ~1u, need = w * h * 3 / 2;
    if (need > yuvCap) {
      api->free_(yuv);
      yuv = (u8 *)api->malloc_(need);
      yuvCap = yuv ? need : 0;
      if (!yuv) {
        if (g_log)
          g_log("hud video: no memory for the decoded picture");
        return false;
      }
    }
    yw = w, yh = h;
    for (u32 y = 0; y < h; y++)
      memcpy(yuv + y * w, p.y + y * (u32)p.ys, w);
    u8 *u = yuv + w * h, *v = u + (w / 2) * (h / 2);
    for (u32 y = 0; y < h / 2; y++) {
      memcpy(u + y * (w / 2), p.u + y * (u32)p.uvs, w / 2);
      memcpy(v + y * (w / 2), p.v + y * (u32)p.uvs, w / 2);
    }
    return true;
  }
  // yuv -> pic (cfg.w x cfg.h BGRA); BT.601 full range (the iPhone's stream: yuvj420p, smpte170m), in 16.16 fixed point. Each pixel is
  // the mean of the box of decoded pixels it covers, so a bigger screen told to the iPhone (alt_screen's size a multiple of hud_video's,
  // the menu's "Map scale", "Map detail" up to 2.0.0-beta.19) comes out sharper instead of as a nearest-neighbour pick; a smaller one is enlarged (one source pixel).
  static void yuvRgb(int c, int d, int e, int &r, int &g, int &b) {
    r = c + ((91881 * e) >> 16), g = c - ((22554 * d + 46802 * e) >> 16), b = c + ((116130 * d) >> 16);
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
  }
  void toBgra() {
    if (hwOn)
      return;  // the hardware read-back is already cfg.w x cfg.h BGRA in pic
    if (mapW != yw || mapH != yh) {
      u32 sw = yw, sh = yh, ox = 0, oy = 0;  // the source window: all of it, or (cover) the middle part with the picture's aspect
      if (cover && yw * cfg.h > yh * cfg.w)
        sw = hvDiv(yh * cfg.w, cfg.h), ox = (yw - sw) >> 1;
      else if (cover && yw * cfg.h < yh * cfg.w)
        sh = hvDiv(yw * cfg.h, cfg.w), oy = coverTop ? 0 : (yh - sh) >> 1;
      for (u32 x = 0; x <= cfg.w; x++)
        xmap[x] = (u16)(ox + hvDiv(x * sw, cfg.w));
      for (u32 y = 0; y <= cfg.h; y++)
        ymap[y] = (u16)(oy + hvDiv(y * sh, cfg.h));
      mapW = yw, mapH = yh;
    }
    const u8 *Y = yuv, *U = yuv + yw * yh, *V = U + (yw / 2) * (yh / 2);
    for (u32 y = 0; y < cfg.h; y++) {
      u32 y0 = ymap[y] < yh ? ymap[y] : yh - 1, y1 = ymap[y + 1] < yh ? ymap[y + 1] : yh;
      if (y1 <= y0)
        y1 = y0 + 1;
      u8 *o = pic + y * cfg.w * 4;
      for (u32 x = 0; x < cfg.w; x++, o += 4) {
        u32 x0 = xmap[x] < yw ? xmap[x] : yw - 1, x1 = xmap[x + 1] < yw ? xmap[x + 1] : yw;
        if (x1 <= x0)
          x1 = x0 + 1;
        int r, g, b;
        if (x1 - x0 == 1 && y1 - y0 == 1) {
          yuvRgb(Y[y0 * yw + x0], U[(y0 / 2) * (yw / 2) + x0 / 2] - 128, V[(y0 / 2) * (yw / 2) + x0 / 2] - 128, r, g, b);
        } else {
          u32 sr = 0, sg = 0, sb = 0, n = 0;
          for (u32 sy = y0; sy < y1; sy++)
            for (u32 sx = x0; sx < x1; sx++, n++) {
              int pr, pg, pb;
              yuvRgb(Y[sy * yw + sx], U[(sy / 2) * (yw / 2) + sx / 2] - 128, V[(sy / 2) * (yw / 2) + sx / 2] - 128, pr, pg, pb);
              sr += (u32)pr, sg += (u32)pg, sb += (u32)pb;
            }
          r = (int)hvDiv(sr + n / 2, n), g = (int)hvDiv(sg + n / 2, n), b = (int)hvDiv(sb + n / 2, n);
        }
        o[0] = (u8)b;
        o[1] = (u8)g;
        o[2] = (u8)r;
        o[3] = 255;
      }
    }
  }
  // hud_video_black: the dark grey ground (Apple's cards, Waze's bars) to black, which the HUD does not light: smaller pictures
  void blackKey() {
    if (!cfg.blackMax)
      return;
    for (u32 i = 0, n = cfg.w * cfg.h; i < n; i++) {
      u8 *o = pic + i * 4;
      u8 hi = o[0] > o[1] ? (o[0] > o[2] ? o[0] : o[2]) : (o[1] > o[2] ? o[1] : o[2]);
      u8 lo = o[0] < o[1] ? (o[0] < o[2] ? o[0] : o[2]) : (o[1] < o[2] ? o[1] : o[2]);
      if (hi <= cfg.blackMax && (u32)(hi - lo) <= cfg.blackTol)
        o[0] = o[1] = o[2] = o[3] = 0;  // alpha 0: clusterhud codes it as a transparent pixel (top bit clear)
    }
  }
  // Waze mode: Waze's turn bar (maneuverLayout topAligned) is a full-width black box at the top. The rows of that box are kept (and
  // in each row only from its first to its last black pixel, so the rounded corners lose the map behind them); every other pixel goes
  // transparent. Waze shows the bar only near a turn: without one the whole picture is transparent (nothing lit in the HUD).
  static bool barBlack(const u8 *o) { return o[0] < 28 && o[1] < 28 && o[2] < 28; }
  u32 barRowBlack(u32 y) const {
    u32 n = 0;
    for (u32 x = 0; x < cfg.w; x++)
      n += barBlack(pic + (y * cfg.w + x) * 4);
    return n;
  }
  void barCrop() {
    if (!cfg.bar)
      return;
    u32 w = cfg.w, h = cfg.h, r0 = h, r1 = h;
    for (u32 y = 0; y < h / 4; y++)  // the bar starts near the top: a row at least 60 % black
      if (barRowBlack(y) * 5 >= w * 3) {
        r0 = y;
        break;
      }
    if (r0 < h) {
      r1 = r0;
      while (r1 < h * 3 / 5 && barRowBlack(r1) * 5 >= w * 2)  // its rows: at least 40 % black (white arrow and text in between)
        r1++;
      if ((r1 - r0) * 8 < h)  // shorter than an eighth of the picture: not the bar
        r0 = r1 = h;
    }
    for (u32 y = 0; y < h; y++) {
      u8 *row = pic + y * w * 4;
      u32 a = 0, b = 0;
      if (y >= r0 && y < r1) {
        while (a < w && !barBlack(row + a * 4))
          a++;
        b = w;
        while (b > a && !barBlack(row + (b - 1) * 4))
          b--;
      }
      for (u32 x = 0; x < w; x++)
        if (x < a || x >= b || barBlack(row + x * 4))  // outside the bar, and the bar's black itself (no light in the HUD anyway)
          row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = row[x * 4 + 3] = 0;
    }
  }
  void keys() {
    blackKey();
    barCrop();
    if (cfg.fps)
      stamp(drawn % 100 + 1);
  }
  // FPS counter: n (1-100) in white 3x5 digits at twice the size on an opaque black box, top left; the number goes up by one with
  // every picture the cluster takes, so a gap or a still number shows dropped or repeated pictures
  void stamp(u32 n) {
    static const unsigned short kDigit[10] = { 0x7b6f, 0x2c97, 0x73e7, 0x73cf, 0x5bc9, 0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf };
    char d[3];
    int k = 0;
    if (n >= 100)
      d[k++] = 1, d[k++] = 0, d[k++] = 0;
    else if (n >= 10)
      d[k++] = (char)(n / 10), d[k++] = (char)(n % 10);
    else
      d[k++] = (char)n;
    const int s = 2, bw = 2 + k * 4 * s, bh = 2 + 5 * s + 2;
    for (int y = 0; y < bh && y < (int)cfg.h; y++)
      for (int x = 0; x < bw && x < (int)cfg.w; x++) {
        int i = x - 2, j = y - 2, c = i / (4 * s), cx = (i % (4 * s)) / s, cy = j / s;
        bool on = i >= 0 && j >= 0 && c < k && cx < 3 && cy < 5 && (kDigit[(int)d[c]] >> (14 - (cy * 3 + cx)) & 1);
        unsigned char *p = pic + (y * cfg.w + x) * 4;
        p[0] = p[1] = p[2] = on ? 255 : 0;
        p[3] = 255;
      }
  }
  // the newest picture -> one batch; false if it could not be coded (too big even in fewer colours)
  bool send() {
    if (!yw || !yh)
      return false;
    toBgra();
    keys();
    if (io.dump && (drawn == 0 || (hwOn ? (drawn & 3u) == 0 : drawn % 100 == 0)))
      io.dump(pic, cfg.w * cfg.h * 4);
    u32 colours = cfg.colours ? cfg.colours : kHvMaxColours, n = 0, len = 0;
    bool show = !everShown || drawn % 30 == 29;
    for (;;) {
      q->runKeep(pic, cfg.w, cfg.h, colours, px, cfg.keep);
      n = hvRle16(cfg.w, cfg.h, px, data, kHvDataMax);
      len = n ? hvBatch(data, n, cfg.x, cfg.y, show, batch, kHvBatchMax, cfg.seg, cfg.tx, cfg.handle, cfg.term) : 0;
      if (len || colours <= 2)
        break;
      colours = colours > 4 ? colours - 2 : 2;  // too big for one batch: fewer colours
    }
    if (!len) {
      if (g_log)
        g_log("hud video: a picture too big for one batch even in 2 colours: dropped");
      return false;
    }
    if (!io.put(batch, len)) {
      if (g_log)
        g_log("hud video: the batch could not be written");
      return false;
    }
    everShown = everShown || show;
    busy = true;
    sentAt = api->now_us();
    if (drawn < 5 || drawn % 50 == 0)
      logNum("hud video: picture sent, ", n, " bytes coded, colours ", q->nBoxes, "");
    return true;
  }
  // the hardware path closed (a failure): the software decoder from the next keyframe
  void hwClose(const char *why) {
    if (g_log) {
      g_log(why);
      g_log("hud video: hardware decoder closed: the software decoder (OpenH264) goes on");
    }
    if (hwOpen) {
      cap->stop();
      dec->close();
    }
    hwOpen = hwOn = false;
    yw = yh = 0;  // pic holds a read-back, not a decoded picture: nothing to send until OpenH264 has one
    fresh = false;
    if (io.needKey) {
      io.needKey();
      keyAskedAt = api->now_us();
    }
  }
  // one access unit to the hardware decoder
  void hwFeed(u32 n) {
    if (!hwOpen) {
      dec->plainSize(cfg.w, cfg.h);
      if (!dec->open() || !cap->start(api, dec)) {
        hwClose("hud video: the hardware decoder could not be opened");
        return;
      }
      hwOpen = true;
      logNum("hud video: hardware decoder ready (second renderer context), read back at ", cfg.w, " x ", cfg.h, "");
    }
    if (dec->decode(au, n) < 0) {
      if (!dec->configured && !dec->failed) {  // no keyframe yet: wait for one
        unsigned long long t = api->now_us();
        if (io.needKey && t - keyAskedAt > 2000000ull) {
          keyAskedAt = t;
          io.needKey();
          if (keyAsks++ < 10 && g_log)
            g_log("hud video: keyframe asked (hardware decoder waiting for SPS / PPS / IDR)");
        }
        return;
      }
      hwClose("hud video: the hardware decoder refused an access unit");
    }
  }
  // the newest read-back: 1 a new picture in pic, 0 none
  int hwTake() {
    int k = cap->take(pic);
    if (k < 0) {
      hwClose("hud video: the hardware read-back failed");
      return 0;
    }
    if (k > 0) {
      for (u32 i = 3; i < cfg.w * cfg.h * 4; i += 4)
        pic[i] = 255;  // opaque, whatever alpha the read-back left
      yw = cfg.w, yh = cfg.h;
      lastPicAt = api->now_us();
    }
    return k;
  }
  // one turn; false = the session ends
  bool step() {
    int r = readUnit();
    if (r < 0)
      return false;
    u32 n = 0;
    if (r > 0) {
      n = auWant;
      auWant = 0;
      if (hwOn)
        hwFeed(n);  // may close the hardware path: then OpenH264 takes this unit
    }
    if (r > 0 && !hwOn) {
      if (!sw) {
        sw = h264swOpen();
        if (!sw) {
          if (g_log)
            g_log("hud video: the software decoder could not be made");
          return false;
        }
        decOpen = true;
        if (g_log)
          g_log("hud video: software decoder ready (OpenH264)");
        if (cfg.sender == 0)
          logNum("hud video: C05 handle ", cfg.handle, ", terminal ", cfg.term < 0 ? 99u : (u32)cfg.term,
                 " (99: the plugin's, hud_inst)");
      }
      H264Pic p;
      int k = h264swDecode(sw, au, n, &p);
      if (k < 0 && errors++ < 5 && g_log)
        g_log("hud video: a decode error (concealed)");
      unsigned long long t = api->now_us();
      if (k > 0)
        lastPicAt = t;
      else if (io.needKey && (k < 0 || (lastPicAt && t - lastPicAt > 2000000ull)) && t - keyAskedAt > 2000000ull) {
        keyAskedAt = t;
        io.needKey();
        if (keyAsks++ < 10 && g_log)
          g_log(k < 0 ? "hud video: keyframe asked (decode error)" : "hud video: keyframe asked (no picture for 2 s)");
      }
      if (k > 0 && !keep(p))
        return false;
      if (k <= 0)
        k = 0;
      r = k;
    }
    if (hwOn)
      r = hwOpen ? hwTake() : 0;
    if (r > 0) {
      if (fresh)
        dropped++;  // the one before was never drawn: the plugin is still busy
      fresh = true;
      prepared = false;  // a new picture: converted again before it goes
      if (!taken++)
        logNum("hud video: first picture decoded on the unit, ", yw, " x ", yh, "");
    }
    unsigned long long now = api->now_us();
    if (cfg.sender == 1) {  // clusterhud: the newest picture whenever the service has taken the last one
      io.idle();
      if (cfg.bench && drawn)
        fresh = true;  // hud_video_bench: the same picture again, to measure what the link takes
      if (cfg.bench && now - benchAt >= 10000000ull) {
        if (benchAt)
          logNum("hud video: bench: ", (u32)(drawn - benchDrawn), " pictures in 10 s", 0, "");
        benchAt = now, benchDrawn = drawn;
      }
      if (fresh && (cfg.eager || now - triedAt >= (cfg.bench ? 1000ull : 20000ull))) {
        triedAt = now;
        if (!cfg.eager || !prepared) {  // hud_video_eager: a picture the service was busy for is sent as already converted
          toBgra();
          keys();
          if (io.dump && (drawn == 0 || (hwOn ? (drawn & 3u) == 0 : drawn % 100 == 0)))
            io.dump(pic, cfg.w * cfg.h * 4);
          if (cfg.keep && cfg.colours) {  // the kept palette here; the service's own cut then keeps these colours
            q->runKeep(pic, cfg.w, cfg.h, cfg.colours, px, cfg.keep);
            hvToBgra(px, cfg.w * cfg.h, pic);
            keys();  // the palette's copy is opaque again
          }
          prepared = true;
        }
        int k = io.picture(pic, cfg.w, cfg.h, cfg.x, cfg.y);
        if (k > 0) {
          fresh = false;
          drawn++;
          if (drawn <= 5 || drawn % 50 == 0)
            logNum("hud video: picture ", drawn, " to clusterhud, ", (u32)(now - startedAt) / 1000u, " ms since the start");
          if (cfg.keep && drawn % 50 == 0)
            logNum("hud video: palette kept ", q->kept, " times, new ", q->renewed, "");
        } else if (k < 0) {
          fresh = false;
          if (refused++ < 3 && g_log)
            g_log("hud video: clusterhud refused the picture (its size or place: see the line before)");
        }
      }
      return true;
    }
    if (busy) {
      if (!io.pending() && io.done()) {
        io.clearDone();
        busy = false;
        drawn++;
        if (drawn <= 5 || drawn % 50 == 0)
          logNum("hud video: picture ", drawn, " drawn in ms ", (u32)(now - sentAt) / 1000u, "");
      } else if (now - sentAt > 30000000ull) {
        if (g_log)
          g_log(io.pending() ? "hud video: the plugin has not taken the batch in 30 s (CarPlay directions in HUD off?)"
                             : "hud video: no done mark 30 s after the batch was taken: going on");
        if (!io.pending())
          busy = false;
        sentAt = now;
      }
    }
    if (!busy && fresh) {
      fresh = false;
      io.clearDone();
      send();
    }
    return true;
  }
  void stop() {
    if (hwOpen) {
      cap->stop();
      dec->close();
    }
    hwOpen = false;
    api->free_(dec);
    api->free_(cap);
    dec = 0;
    cap = 0;
    if (sw)
      h264swClose(sw);
    sw = 0;
    api->free_(yuv);
    yuv = 0;
    if (feedFd >= 0)
      close(feedFd);
    feedFd = -1;
    if (cfg.sender == 1)
      io.end();
    else if (everShown) {  // frame 1 back (the guidance), once the plugin has drawn the last picture
      unsigned long long until = api->now_us() + 15000000ull;
      while ((io.pending() || (busy && !io.done())) && api->now_us() < until)
        api->sleep_ms(50);
      if (!io.pending()) {
        io.clearDone();
        if (cfg.handle == 0x13)
          io.put(kHvRestore, sizeof kHvRestore - 1);
        else {
          char r[96];
          u32 rn = hvRestoreOther(cfg.handle, cfg.term, r, sizeof r);
          if (rn)
            io.put(r, rn);
        }
      }
    }
    logNum("hud video: ended, ", drawn, " pictures drawn, ", dropped, " dropped while the plugin was busy");
    api->free_(pic);
    api->free_(au);
    api->free_(data);
    api->free_(px);
    api->free_(batch);
    api->free_(q);
    pic = au = data = 0;
    px = 0;
    batch = 0;
    q = 0;
  }
};

}  // namespace pip
