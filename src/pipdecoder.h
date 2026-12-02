// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// The G30 PiP's decoder: CarPlay's cluster stream (H.264 access units, Annex-B) decoded by the unit's own hardware and read back
// as the 522 x 313 picture the PiP shows. A port of NBT-AAD's hardware_session.hpp / hardware_capture.hpp (PR 232; their car
// tests ran it on a G30 with NBT EVO 007.039.008):
//   - a second context of the factory mm-renderer, "kombi_hw_<pid>", next to the one that decodes the main screen (which it does not
//     touch), with a private mdev push input ("/dev/name/local/kombi_hw_<pid>", fourcc H264, 800 x 480 at 30) and a Screen output
//     window (id 50000 + pid % 10000) in a group of ours, hidden at z-order -1000 on display 0; the input, context and output
//     parameters as theirs (low-latency decoder mode, the screen writer without cadence / media clock / sync);
//   - the first access unit must carry SPS, PPS and an IDR: the SPS / PPS go first as the codec configuration (packet type 4), then
//     every access unit (type 3) with the unit's monotonic microseconds;
//   - Screen scales the decoded 800 x 480 window into a 522 x 313 pixmap (usage read | write | native) in one read-back, at most
//     15 a second, bounded by a 1 s IPC timeout; a read-back that wrote nothing, a window of another geometry or format, or no
//     window 5 s after the first input, ends the session; a picture equal to the last one is not handed on;
//   - a worker thread of its own does the read-back; the caller takes only the newest finished picture (never waits for it).
// A (pipapi.h on the unit, a fake in tests/test_pipdecoder.py) supplies mm-renderer, libstrm, Screen, the mdev endpoint, time and
// threads. Nothing of this has run on our side in a car.
#pragma once
#include "pipscreen.h"

namespace pip {

enum {
  kSrcW = 800,
  kSrcH = 480,
  kMaxPayload = 1 << 20,
  kMaxConfig = 1024,
  kPktSync = 5,
  kPktFormat = 2,
  kPktConfig = 4,
  kPktData = 3
};

inline bool streq(const char *a, const char *b) {
  while (*a && *a == *b)
    a++, b++;
  return *a == *b;
}
// the start code length at i (3 or 4), else 0
inline u32 startCode(const u8 *d, u32 n, u32 i) {
  if (i + 3 >= n || d[i] || d[i + 1])
    return 0;
  if (d[i + 2] == 1)
    return 3;
  return !d[i + 2] && d[i + 3] == 1 ? 4 : 0;
}
// does an Annex-B access unit hold an IDR slice (NAL 5)?
inline bool annexbIdr(const u8 *d, u32 n) {
  for (u32 i = 0; i + 4 < n; i++) {
    u32 k = startCode(d, n, i);
    if (k && i + k < n && (d[i + k] & 31) == 5)
      return true;
  }
  return false;
}
// only its SPS / PPS NALs (with their start codes), for the codec-configuration packet; 0 unless both are there
inline u32 configOf(const u8 *d, u32 n, u8 *out, u32 cap) {
  u32 used = 0;
  bool sps = false, pps = false;
  for (u32 s = 0; s + 3 < n;) {
    u32 k = startCode(d, n, s);
    if (!k || s + k >= n) {
      s++;
      continue;
    }
    u32 e = s + k + 1;
    while (e + 3 < n && !startCode(d, n, e))
      e++;
    if (e + 3 >= n)
      e = n;
    u32 t = d[s + k] & 31;
    if (t == 7 || t == 8) {
      if (e - s > cap - used)
        return 0;
      memcpy(out + used, d + s, e - s);
      used += e - s;
      sps = sps || t == 7;
      pps = pps || t == 8;
    }
    s = e;
  }
  return sps && pps ? used : 0;
}
inline void fmtU(char *o, const char *pre, unsigned long v) {  // pre + decimal (no snprintf)
  u32 i = 0;
  while (pre[i]) {
    o[i] = pre[i];
    i++;
  }
  char t[24];
  u32 n = 0;
  do {
    t[n++] = (char)('0' + v % 10);  // a constant divisor: a multiply, no division helper
    v /= 10;
  } while (v && n < sizeof t);
  while (n)
    o[i++] = t[--n];
  o[i] = 0;
}

template <class A>
struct Decoder {
  A *api;
  void *conn, *renderer, *screen, *parent, *window, *event, *pixmap, *buffer, *pixels;
  int endpoint, stride;
  bool opened, configured, havePicture, failed;
  unsigned long pid;
  u32 generation, inputs, snapshots;
  unsigned long long firstInput, lastSample;
  u8 *previous, *fitted;
  char name[48], group[64], endpointName[96], windowId[24];
  // the read-back's size: 522 x 313 packed into the G30's 620 x 313 content, or (plainSize, the F54 HUD video) any size as plain
  // BGRA rows, w * h * 4 bytes
  u32 capW, capH;
  bool plain;
  int lastGeo[9];  // the output window's geometry last logged (plain)

  void init(A *a) {
    memset(this, 0, sizeof *this);
    api = a;
    endpoint = -1;
    capW = kClusterFitW;
    capH = kClusterH;
  }
  // before open(): read back w x h (w * 4 a row, no padding) instead of the G30's picture
  void plainSize(u32 w, u32 h) {
    capW = w;
    capH = h;
    plain = true;
  }
  u32 outBytes() const {
    return plain ? capW * capH * 4 : (u32)kContentBytes;
  }
  bool okRc(int rc, const char *stage) {
    if (rc < 0 && g_log) {
      char m[96] = "pip: decoder failed at ";
      u32 k = 23;
      for (u32 i = 0; stage[i] && k + 1 < sizeof m; i++)
        m[k++] = stage[i];
      m[k] = 0;
      g_log(m);
    }
    return rc >= 0;
  }
  // target 0 the context, 1 the input, 2 an output
  bool parameters(u32 target, u32 output = 0) {
    void *v = api->strm_dict_new();
    if (!v)
      return false;
    static const char *const inK[3] = { "prefetch_mode", "VideoDecoderLowLatencyMode", "ColorSpaceMode" };
    static const char *const inV[3] = { "-1", "1", "1" };
    static const char *const outK[3] = { "mmf.SCREEN_WRITER_DISABLE_CADENCE", "mmf.SCREEN_WRITER_DISABLE_MEDIACLOCK",
                                         "mmf.SCREEN_WRITER_POST_BUFFER_NOSYNC" };
    for (u32 i = 0; i < 3; i++) {
      void *next = api->strm_dict_set(v, target == 2 ? outK[i] : inK[i], target == 2 ? "1" : inV[i]);
      if (!next) {
        api->strm_dict_destroy(v);
        return false;
      }
      v = next;
    }
    // the factory client takes the dictionary over, on success and on failure
    return okRc(target == 2   ? api->mmr_output_parameters(renderer, output, v)
                : target == 1 ? api->mmr_input_parameters(renderer, v)
                              : api->mmr_context_parameters(renderer, v),
                "parameters");
  }
  bool makeScreen() {
    if (!okRc(api->screen_create_context(&screen, 1), "screen context"))
      return false;
    int count = 0;
    void *displays[8] = { 0 };
    if (!okRc(api->screen_get_context_property_iv(screen, kScDisplayCount, &count), "display count") || count < 1 || count > 8 ||
        !okRc(api->screen_get_context_property_pv(screen, kScDisplays, displays), "displays") ||
        !okRc(api->screen_create_window(&parent, screen), "parent"))
      return false;
    int dims[2] = { kSrcW, kSrcH }, origin[2] = { 0, 0 }, format = 8, usage = 8, hidden = 0, z = -1000;
    if (!okRc(api->screen_set_window_property_pv(parent, kScDisplay, &displays[0]), "parent display") ||
        !okRc(api->screen_create_window_group(parent, group), "group") ||
        !okRc(api->screen_set_window_property_iv(parent, kScUsage, &usage), "parent usage") ||
        !okRc(api->screen_set_window_property_iv(parent, kScFormat, &format), "parent format") ||
        !okRc(api->screen_set_window_property_iv(parent, kScBufferSize, dims), "parent buffer") ||
        !okRc(api->screen_set_window_property_iv(parent, kScSize, dims), "parent size") ||
        !okRc(api->screen_set_window_property_iv(parent, kScSourceSize, dims), "parent source") ||
        !okRc(api->screen_set_window_property_iv(parent, kScPosition, origin), "parent position") ||
        !okRc(api->screen_set_window_property_iv(parent, kScVisible, &hidden), "parent hidden") ||
        !okRc(api->screen_set_window_property_iv(parent, kScZOrder, &z), "parent z") ||
        !okRc(api->screen_create_window_buffers(parent, 1), "parent buffers") || !okRc(api->screen_create_event(&event), "event"))
      return false;
    // the group's anchor posted once before the renderer joins it (hidden, never the picture)
    void *anchor = 0;
    int rect[4] = { 0, 0, kSrcW, kSrcH };
    if (!okRc(api->screen_get_window_property_pv(parent, kScRenderBuffers, &anchor), "anchor") || !anchor ||
        !okRc(api->screen_post_window(parent, anchor, 1, rect, 0), "anchor post"))
      return false;
    int cap[2] = { (int)capW, (int)capH };
    usage = 14;  // read | write | native: a server-side read-back
    if (!okRc(api->screen_create_pixmap(&pixmap, screen), "pixmap") ||
        !okRc(api->screen_set_pixmap_property_iv(pixmap, kScFormat, &format), "capture format") ||
        !okRc(api->screen_set_pixmap_property_iv(pixmap, kScBufferSize, cap), "capture size") ||
        !okRc(api->screen_set_pixmap_property_iv(pixmap, kScUsage, &usage), "capture usage") ||
        !okRc(api->screen_create_pixmap_buffer(pixmap), "capture buffer") ||
        !okRc(api->screen_get_pixmap_property_pv(pixmap, kScRenderBuffers, &buffer), "capture render buffer") || !buffer ||
        !okRc(api->screen_get_buffer_property_pv(buffer, kScPointer, &pixels), "capture pointer") || !pixels ||
        !okRc(api->screen_get_buffer_property_iv(buffer, kScStride, &stride), "capture stride"))
      return false;
    int size[2] = { 0, 0 }, fmt = 0;
    if (!okRc(api->screen_get_buffer_property_iv(buffer, kScBufferSize, size), "capture geometry") ||
        !okRc(api->screen_get_buffer_property_iv(buffer, kScFormat, &fmt), "capture format back"))
      return false;
    if (size[0] != (int)capW || size[1] != (int)capH || fmt != 8 || stride < (int)capW * 4 || stride > 65536) {
      if (g_log)
        g_log(plain ? "pip: decoder: the capture pixmap is not the asked size in RGBA"
                    : "pip: decoder: the capture pixmap is not 522 x 313 RGBA");
      return false;
    }
    return true;
  }
  // Screen events: find the renderer's output window by the id our URL asked for (hidden at once); false on its close
  bool events() {
    for (u32 i = 0; i < 32; i++) {
      if (api->screen_get_event(screen, event, 0))
        return false;
      int type = 0;
      void *cand = 0;
      if (api->screen_get_event_property_iv(event, kScType, &type))
        return false;
      if (!type)
        break;
      if (type != 1 && type != 2 && type != 3 && type != 9)
        continue;
      if (api->screen_get_event_property_pv(event, kScWindow, &cand) || !cand || cand == parent)
        continue;
      if (type == 3 && cand == window) {
        api->screen_destroy_window(window);
        window = 0;
        if (g_log)
          g_log("pip: decoder: the renderer closed its window");
        return false;
      }
      char id[64] = { 0 };
      if (type == 3 || api->screen_get_window_property_cv(cand, kScIdString, sizeof id - 1, id) || !streq(id, windowId) ||
          cand == window)
        continue;
      if (window) {
        if (g_log)
          g_log("pip: decoder: a second output window");
        return false;
      }
      window = cand;
      int hidden = 0, z = -1000;
      if (api->screen_set_window_property_iv(window, kScVisible, &hidden) ||
          api->screen_set_window_property_iv(window, kScZOrder, &z))
        return false;
    }
    return true;
  }
  void close() {
    if (endpoint >= 0)
      api->close_endpoint(endpoint);
    endpoint = -1;
    if (renderer) {
      api->mmr_stop(renderer);
      api->mmr_context_destroy(renderer);
      renderer = 0;
    }
    if (conn) {
      api->mmr_disconnect(conn);
      conn = 0;
    }
    if (window) {
      api->screen_destroy_window(window);
      window = 0;
    }
    if (event) {
      api->screen_destroy_event(event);
      event = 0;
    }
    if (pixmap) {
      api->screen_destroy_pixmap(pixmap);
      pixmap = 0;
    }
    if (parent) {
      api->screen_destroy_window(parent);
      parent = 0;
    }
    if (screen) {
      api->screen_destroy_context(screen);
      screen = 0;
    }
    api->free_(previous);
    api->free_(fitted);
    previous = fitted = 0;
    pixels = buffer = 0;
    opened = configured = havePicture = failed = false;
  }
  bool open() {
    close();
    inputs = snapshots = 0;
    firstInput = lastSample = 0;
    generation++;
    pid = api->process_id();
    fmtU(name, "kombi_hw_", pid);
    char g[32];
    fmtU(g, "_", generation);
    fmtU(group, "kombi_hw_group_", pid);
    u32 gl = 0, k = 0;
    while (group[gl])
      gl++;
    while (g[k] && gl + 1 < sizeof group)
      group[gl++] = g[k++];
    group[gl] = 0;
    fmtU(endpointName, "/dev/name/local/kombi_hw_", pid);
    fmtU(windowId, "", 50000ul + (pid - (pid / 10000) * 10000));
    previous = (u8 *)api->malloc_(outBytes());
    fitted = (u8 *)api->malloc_(outBytes());
    if (!previous || !fitted || !makeScreen())
      return false;
    conn = api->mmr_connect(0);
    if (!conn) {
      if (g_log)
        g_log("pip: decoder: no connection to the renderer");
      return false;
    }
    renderer = api->mmr_context_create(conn, name, 0, 0600);
    if (!renderer || !parameters(0))
      return false;
    char url[512];
    {
      // screen:/any?winid=<id>&nodstviewport=0&dstx=0&dsty=0&dstw=800&dsth=480&wingrp=<group>
      const char *parts[] = { "screen:/any?winid=", windowId, "&nodstviewport=0&dstx=0&dsty=0&dstw=800&dsth=480&wingrp=", group };
      u32 n = 0;
      for (u32 i = 0; i < 4; i++)
        for (u32 j = 0; parts[i][j] && n + 1 < sizeof url; j++)
          url[n++] = parts[i][j];
      url[n] = 0;
    }
    int output = api->mmr_output_attach(renderer, url, "video");
    if (!okRc(output, "output attach") || !parameters(2, (u32)output) || !parameters(1) ||
        !okRc(api->mmr_speed_set(renderer, 1000), "speed"))
      return false;
    {
      const char *parts[] = { "mdevpush:", endpointName,
                              "?fourcc=H264&queue_capacity=8&video.frame_rate=30&video.depth=16&video.width=800&video.height=480" };
      u32 n = 0;
      for (u32 i = 0; i < 3; i++)
        for (u32 j = 0; parts[i][j] && n + 1 < sizeof url; j++)
          url[n++] = parts[i][j];
      url[n] = 0;
    }
    if (!okRc(api->mmr_input_attach(renderer, url, "track"), "input attach") || !parameters(0) || !parameters(1) ||
        !okRc(api->mmr_speed_set(renderer, 1000), "speed before play") || !okRc(api->mmr_play(renderer), "play"))
      return false;
    unsigned long long until = api->now_us() + 3000000;
    do {
      endpoint = api->open_endpoint(endpointName);
      if (endpoint >= 0)
        break;
      api->sleep_ms(20);
    } while (api->now_us() < until);
    if (endpoint < 0) {
      if (g_log)
        g_log("pip: decoder: the mdev input did not appear");
      return false;
    }
    u32 sync = 1, format[8] = { 2, 0x48323634, kSrcW, kSrcH, 16, 30, 0, 0 };
    if (api->send_packet(endpoint, kPktSync, &sync, sizeof sync, 0) ||
        api->send_packet(endpoint, kPktFormat, format, sizeof format, 0))
      return false;
    opened = true;
    if (g_log)
      g_log("pip: decoder ready (second renderer context, 800x480 -> 522x313)");
    return true;
  }
  // one access unit (Annex-B); 0 sent, -1 failed (wait for a new IDR / reopen)
  int decode(const u8 *d, u32 n) {
    if (!opened || !d || !n || n > kMaxPayload || failed)
      return -1;
    if (!configured) {
      u8 cfg[kMaxConfig];
      u32 len = configOf(d, n, cfg, sizeof cfg);
      if (!len || !annexbIdr(d, n)) {
        if (g_log)
          g_log("pip: decoder: the first access unit has no SPS / PPS / IDR");
        return -1;
      }
      if (api->send_packet(endpoint, kPktConfig, cfg, len, 0))
        return -1;
      configured = true;
    }
    unsigned long long ts = api->now_us();
    if (api->send_packet(endpoint, kPktData, d, n, &ts))
      return -1;
    if (!inputs++)
      firstInput = ts;
    return 0;
  }
  void logGeometry(const char *head, const int *g) {
    if (!g_log)
      return;
    g_log(head);
    const char *names[5] = { "pip: decoder: window buffer ", "pip: decoder: window source position ", "pip: decoder: window source size ",
                             "pip: decoder: window size ", "pip: decoder: window format " };
    for (int i = 0; i < 5; i++) {
      char m[96], t[24];
      fmtU(m, names[i], (unsigned long)(unsigned)g[2 * i]);
      if (i < 4) {
        fmtU(t, " x ", (unsigned long)(unsigned)g[2 * i + 1]);
        u32 k = 0, j = 0;
        while (m[k])
          k++;
        while (t[j] && k + 1 < sizeof m)
          m[k++] = t[j++];
        m[k] = 0;
      }
      g_log(m);
    }
  }
  // a read-back if one is due: 1 a new 620 x 313 picture in out, 0 none, -1 failed
  int poll(u8 *out) {
    if (!opened)
      return 0;
    if (failed)
      return -1;
    if (!events()) {
      failed = true;
      return -1;
    }
    unsigned long long now = api->now_us();
    if (!inputs || now - lastSample < 66666)  // at most 15 read-backs a second
      return 0;
    lastSample = now;
    if (!window) {
      if (now - firstInput < 5000000)
        return 0;
      if (g_log)
        g_log("pip: decoder: no output window 5 s after the first input");
      failed = true;
      return -1;
    }
    int alloc[2] = { 0, 0 }, origin[2] = { 0, 0 }, source[2] = { 0, 0 }, size[2] = { 0, 0 }, format = 0;
    bool got = !api->screen_get_window_property_iv(window, kScBufferSize, alloc) &&
               !api->screen_get_window_property_iv(window, kScSourcePosition, origin) &&
               !api->screen_get_window_property_iv(window, kScSourceSize, source) &&
               !api->screen_get_window_property_iv(window, kScSize, size) &&
               !api->screen_get_window_property_iv(window, kScFormat, &format);
    // the G30's: exactly the 800 x 480 the URL asked for, RGBA / RGBX. The HUD video (plain) reads back whatever the renderer made
    // (car 2026-12-02, a 248 x 116 stream: buffer 384 x 224, source 896 x 576, size 800 x 480, format 12, and the first read-back
    // worked): its geometry is only logged when it changes
    bool fits = plain || (source[0] == kSrcW && source[1] == kSrcH && size[0] == kSrcW && size[1] == kSrcH &&
                          (format == 12 || format == 8) && alloc[0] >= source[0] && alloc[1] >= source[1] && origin[0] >= 0 &&
                          origin[1] >= 0 && origin[0] <= alloc[0] - source[0] && origin[1] <= alloc[1] - source[1]);
    int geo[9] = { alloc[0], alloc[1], origin[0], origin[1], source[0], source[1], size[0], size[1], format };
    if (got && plain && memcmp(geo, lastGeo, sizeof geo)) {
      memcpy(lastGeo, geo, sizeof geo);
      logGeometry("pip: decoder: the output window (HUD video: read back as it is)", geo);
    }
    if (!got || !fits) {
      if (!havePicture && now - firstInput < 5000000)
        return 0;
      logGeometry("pip: decoder: the output window has another geometry or format", geo);
      failed = true;
      return -1;
    }
    for (u32 y = 0; y < capH; y++)  // a marker: did the read-back write?
      memset((u8 *)pixels + y * (u32)stride, 0xa5, capW * 4);
    if (api->read_picture(window, buffer)) {
      if (!havePicture && now - firstInput < 5000000)
        return 0;
      if (g_log)
        g_log("pip: decoder: the scaled read-back failed");
      failed = true;
      return -1;
    }
    bool written = false;
    for (u32 y = 0; y < capH && !written; y++)
      for (u32 x = 0; x < capW * 4; x++)
        if (((u8 *)pixels)[y * (u32)stride + x] != 0xa5) {
          written = true;
          break;
        }
    if (!written) {
      if (!havePicture && now - firstInput < 5000000)
        return 0;
      if (g_log)
        g_log("pip: decoder: the read-back wrote no pixels");
      failed = true;
      return -1;
    }
    if (plain) {
      for (u32 y = 0; y < capH; y++)
        memcpy(fitted + y * capW * 4, (const u8 *)pixels + y * (u32)stride, capW * 4);
    } else if (!packScaled((const u8 *)pixels, kClusterFitW, kClusterH, (u32)stride, fitted))
      return -1;
    lastSample = api->now_us();
    snapshots++;
    if (havePicture && !memcmp(previous, fitted, outBytes()))
      return 0;
    memcpy(previous, fitted, outBytes());
    memcpy(out, fitted, outBytes());
    havePicture = true;
    return 1;
  }
};

// The read-back on a thread of its own (it may take up to 1 s): the caller decodes on its thread and takes the newest picture.
template <class A>
struct Capture {
  A *api;
  Decoder<A> *dec;
  void *mutex;  // api's mutex
  volatile bool stopping, failed, pending, started;
  u8 *work, *latest;

  static void *entry(void *self) {
    ((Capture *)self)->run();
    return 0;
  }
  void run() {
    while (!stopping) {
      int r = dec->poll(work);
      api->lock(mutex);
      if (r < 0)
        failed = true;
      if (r > 0) {
        u8 *t = latest;
        latest = work;
        work = t;
        pending = true;
      }
      api->unlock(mutex);
      if (failed)
        break;
      api->sleep_ms(20);
    }
  }
  bool start(A *a, Decoder<A> *d) {
    api = a;
    dec = d;
    stopping = failed = pending = started = false;
    mutex = api->mutex_new();
    work = (u8 *)api->malloc_(dec->outBytes());
    latest = (u8 *)api->malloc_(dec->outBytes());
    if (!mutex || !work || !latest || !api->thread_start(entry, this))
      return false;
    started = true;
    return true;
  }
  // 1 a new picture copied to out, 0 none, -1 the capture failed
  int take(u8 *out) {
    if (!started)
      return 0;
    if (!api->trylock(mutex))
      return 0;
    int r = failed ? -1 : 0;
    if (!failed && pending) {
      memcpy(out, latest, dec->outBytes());
      pending = false;
      r = 1;
    }
    api->unlock(mutex);
    return r;
  }
  void stop() {
    if (started) {
      stopping = true;
      api->thread_join();
      started = false;
    }
    api->free_(work);
    api->free_(latest);
    work = latest = 0;
  }
};

}  // namespace pip
