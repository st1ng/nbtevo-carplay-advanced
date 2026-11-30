// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// The G30 PiP's picture output: a Screen window on display index 1 (the cluster's video link) that carries the 800 x 480 backing,
// row 0 the 84-byte metadata (pip.h), the picture from row 1. A port of NBT-AAD's native_screen.hpp (PR 232, car-verified on
// NBT EVO 007.039.008): the same Screen 6.5 SP1 property numbers (NBT's Screen header is not in the base SDP), the same window
// (id "268444456", RGBA8888 format 8, usage 6, two buffers, source transparency 0, alpha 255, z-order 1000, hidden until its first
// post), the same check of the window's properties before and after every post, the same HUD scaling (bilinear, from the 620 x 313
// content into 267 x 160 with 5-pixel sides). The Screen calls come from S (pipapi.h: looked up in libscreen.so.1 on the unit; a
// fake in tests/test_pipscreen.py). Nothing of this has run on our side in a car.
#pragma once
#include "pip.h"

namespace pip {

// Screen 6.5 SP1 property ids verified on NBT (ABI constants, not newer Screen SDK values)
enum ScreenProp {
  kScBufferSize = 5,
  kScDisplay = 11,
  kScFormat = 14,
  kScAlpha = 16,
  kScPipeline = 17,
  kScIdString = 20,
  kScPointer = 34,
  kScPosition = 35,
  kScRenderBuffers = 37,
  kScSize = 40,
  kScSourcePosition = 41,
  kScSourceSize = 42,
  kScStride = 44,
  kScTransparency = 46,
  kScType = 47,
  kScUsage = 48,
  kScVisible = 51,
  kScWindow = 52,
  kScRenderCount = 53,
  kScZOrder = 54,
  kScDisplayCount = 59,
  kScDisplays = 60
};
enum {
  kScRgba8888 = 8,
  kScUsageOutput = 6,
  kScTransparencySource = 0,
  kScAlphaOpaque = 255,
  kScZOrderPip = 1000,
  kScContextFlags = 1,  // window-management access, for our own window only
  kScDisplays2 = 2,
  kScDisplayIndex = 1,
  kContentBytes = kClusterW * kClusterH * 4
};
static const char kWindowId[] = "268444456";  // display index 1 in the high nibble, private surface 9000 (NBT-AAD)

// The capture's 522 x 313 picture (Screen already scaled it) into the 620 x 313 content with 49-pixel opaque sides
inline bool packScaled(const u8 *src, u32 w, u32 h, u32 stride, u8 *content) {
  if (!src || !content || w != kClusterFitW || h != kClusterH || stride < w * 4 || stride > 65536)
    return false;
  for (u32 y = 0; y < kClusterH; y++) {
    u8 *row = content + y * kClusterW * 4;
    memset(row, 0, kClusterW * 4);
    memcpy(row + kClusterPad * 4, src + y * stride, w * 4);
    for (u32 x = 0; x < kClusterW; x++)
      row[x * 4 + 3] = 255;
  }
  return true;
}

// one HUD row (277 wide) from the 620 x 313 content: only the picture part, bilinear (NBT-AAD hud_row)
inline void hudRow(const u8 *content, u8 *row, u32 y) {
  const u32 fy = y * (kClusterH - 1) * 256 / (kHudH - 1);
  const u32 y0 = fy >> 8, y1 = y0 + (y0 + 1 < kClusterH);
  const u8 *top = content + (y0 * kClusterW + kClusterPad) * 4, *bottom = content + (y1 * kClusterW + kClusterPad) * 4;
  for (u32 x = 0; x < kHudW; x++)
    row[x * 4 + 3] = 255;
  for (u32 x = 0; x < kHudFitW; x++) {
    const u32 fx = x * (kClusterFitW - 1) * 256 / (kHudFitW - 1);
    const u32 left = fx >> 8, right = left + (left + 1 < kClusterFitW), wx = fx & 255, wy = fy & 255;
    u8 *p = row + (kHudPad + x) * 4;
    for (u32 c = 0; c < 3; c++) {
      const u32 a = top[left * 4 + c] * (256 - wx) + top[right * 4 + c] * wx;
      const u32 b = bottom[left * 4 + c] * (256 - wx) + bottom[right * 4 + c] * wx;
      p[c] = (u8)((a * (256 - wy) + b * wy + 32768) >> 16);
    }
  }
}

template <class S>
struct ScreenOutput {
  S *api;
  void *context, *window, *display;
  u32 posts, profile;  // kMetaMap or kMetaHudMap
  void (*sleepMs)(u32);

  void init(S *a, void (*sl)(u32)) {
    api = a;
    context = window = display = 0;
    posts = 0;
    profile = kMetaMap;
    sleepMs = sl;
  }
  bool set(int prop, const int *v) {
    return api->screen_set_window_property_iv(window, prop, v) == 0;
  }
  // the context and display index 1, which must be 800 x 480 (two displays, distinct handles)
  bool inspect() {
    if (api->screen_create_context(&context, kScContextFlags))
      return false;
    int count = 0;
    if (api->screen_get_context_property_iv(context, kScDisplayCount, &count) || count != kScDisplays2) {
      if (g_log)
        g_log("pip: Screen: not two displays: refused");
      return false;
    }
    void *d[kScDisplays2] = { 0, 0 };
    if (api->screen_get_context_property_pv(context, kScDisplays, d) || !d[0] || !d[1] || d[0] == d[1])
      return false;
    int size[2] = { 0, 0 };
    if (api->screen_get_display_property_iv(d[kScDisplayIndex], kScSize, size) || size[0] != kBackW || size[1] != kBackH) {
      if (g_log)
        g_log("pip: Screen: display 1 is not 800 x 480: refused");
      return false;
    }
    display = d[kScDisplayIndex];
    return true;
  }
  bool create() {
    if (!display || api->screen_create_window(&window, context))
      return false;
    int dims[2] = { kBackW, kBackH }, origin[2] = { 0, 0 }, format = kScRgba8888, usage = kScUsageOutput, hidden = 0,
        transparency = kScTransparencySource, alpha = kScAlphaOpaque;
    return !api->screen_set_window_property_pv(window, kScDisplay, &display) && set(kScVisible, &hidden) &&
           !api->screen_set_window_property_cv(window, kScIdString, (int)sizeof kWindowId - 1, kWindowId) &&
           set(kScFormat, &format) && set(kScUsage, &usage) && set(kScBufferSize, dims) && set(kScSize, dims) &&
           set(kScSourceSize, dims) && set(kScPosition, origin) && set(kScTransparency, &transparency) && set(kScAlpha, &alpha) &&
           !api->screen_create_window_buffers(window, 2);
  }
  // the manager-controlled properties as created (the metadata survives only with this size, format and source blend)
  bool contract(bool visibleToo) {
    void *d = 0;
    int dims[2] = { 0, 0 }, pos[2] = { 1, 1 }, format = 0, alpha = 0, transparency = -1, visible = 0;
    bool ok = !api->screen_get_window_property_pv(window, kScDisplay, &d) && d == display &&
              !api->screen_get_window_property_iv(window, kScBufferSize, dims) && dims[0] == kBackW && dims[1] == kBackH &&
              !api->screen_get_window_property_iv(window, kScSize, dims) && dims[0] == kBackW && dims[1] == kBackH &&
              !api->screen_get_window_property_iv(window, kScSourceSize, dims) && dims[0] == kBackW && dims[1] == kBackH &&
              !api->screen_get_window_property_iv(window, kScPosition, pos) && !pos[0] && !pos[1] &&
              !api->screen_get_window_property_iv(window, kScFormat, &format) && format == kScRgba8888 &&
              !api->screen_get_window_property_iv(window, kScAlpha, &alpha) && alpha == kScAlphaOpaque &&
              !api->screen_get_window_property_iv(window, kScTransparency, &transparency) && transparency == kScTransparencySource;
    if (visibleToo)
      ok = ok && !api->screen_get_window_property_iv(window, kScVisible, &visible) && visible == 1;
    if (!ok && g_log)
      g_log("pip: Screen: the window's properties changed: not posted");
    return ok;
  }
  // one picture: content = 620 x 313 BGRA (packScaled's), sequence = the picture counter
  bool present(const u8 *content, u32 sequence) {
    const bool hud = profile == kMetaHudMap;
    if ((profile != kMetaMap && profile != kMetaHudMap) || !content || !window || !contract(posts != 0))
      return false;
    int count = 0, stride = 0, format = 0, dims[2] = { 0, 0 };
    void *bufs[2] = { 0, 0 }, *mem = 0;
    if (api->screen_get_window_property_iv(window, kScRenderCount, &count) || count < 1 || count > 2 ||
        api->screen_get_window_property_pv(window, kScRenderBuffers, bufs) || !bufs[0] ||
        api->screen_get_buffer_property_iv(bufs[0], kScStride, &stride) || stride < kBackW * 4 || stride > 16384 ||
        api->screen_get_buffer_property_iv(bufs[0], kScBufferSize, dims) || dims[0] != kBackW || dims[1] != kBackH ||
        api->screen_get_buffer_property_iv(bufs[0], kScFormat, &format) || format != kScRgba8888 ||
        api->screen_get_buffer_property_pv(bufs[0], kScPointer, &mem) || !mem)
      return false;
    u8 *base = (u8 *)mem;
    for (u32 y = 0; y < (u32)kBackH; y++) {  // the whole backing cleared, the picture copied in
      u8 *row = base + y * (u32)stride;
      memset(row, 0, kBackW * 4);
      if (y < (u32)kContentY)
        continue;
      u32 cy = y - kContentY;
      if (hud) {
        if (cy < (u32)kHudH)
          hudRow(content, row, cy);
      } else if (cy < (u32)kClusterH)
        memcpy(row, content + cy * kClusterW * 4, kClusterW * 4);
    }
    if (!metadata(base, (u16)sequence, profile))
      return false;
    int damage[4] = { 0, 0, kBackW, kBackH };
    if (api->screen_post_window(window, bufs[0], 1, damage, 0))
      return false;
    if (++posts == 1) {
      // the manager's first POST handler finishes before our window is shown (NBT-AAD: 200 ms), then shown on top of its z-order
      if (sleepMs)
        sleepMs(200);
      void *d = 0;
      if (api->screen_get_window_property_pv(window, kScDisplay, &d) || d != display)
        return false;
      int transparency = kScTransparencySource, alpha = kScAlphaOpaque, visible = 1, z = kScZOrderPip;
      if (!set(kScTransparency, &transparency) || !set(kScAlpha, &alpha) || !set(kScZOrder, &z) || !set(kScVisible, &visible) ||
          api->screen_flush_context(context, 1))
        return false;
      if (g_log)
        g_log(hud ? "pip: Screen: first picture posted (HUD map, plane 0)" : "pip: Screen: first picture posted (map, plane 1)");
    }
    return contract(true);
  }
  bool close() {
    bool ok = true;
    if (window) {
      int hide = 0;
      set(kScVisible, &hide);
      ok = api->screen_destroy_window(window) == 0;
      window = 0;
    }
    if (context) {
      ok = api->screen_destroy_context(context) == 0 && ok;
      context = 0;
    }
    display = 0;
    posts = 0;
    return ok;
  }
};

}  // namespace pip
