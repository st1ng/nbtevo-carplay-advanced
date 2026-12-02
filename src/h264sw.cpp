// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// h264sw.h on OpenH264's decoder (third_party/openh264). Built into libcppip.so (build.sh); on the computer the tests build it with
// the system's headers (PIP_HOST: the runtime pieces below come from the system there).
#include "codec_api.h"
#include "h264sw.h"
#include <string.h>

namespace {
struct Sw {
  ISVCDecoder *dec;
};
}  // namespace

extern "C" void *malloc(size_t);
extern "C" void free(void *);

extern "C" void *h264swOpen(void) {
  ISVCDecoder *dec = 0;
  if (WelsCreateDecoder(&dec) || !dec)
    return 0;
  int level = WELS_LOG_QUIET;  // no trace (it would go nowhere on the unit anyway)
  dec->SetOption(DECODER_OPTION_TRACE_LEVEL, &level);
  SDecodingParam p;
  memset(&p, 0, sizeof p);
  p.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
  p.eEcActiveIdc = ERROR_CON_SLICE_COPY;  // a damaged picture is concealed from the last one, not dropped
  if (dec->Initialize(&p)) {
    WelsDestroyDecoder(dec);
    return 0;
  }
  Sw *s = (Sw *)malloc(sizeof(Sw));
  if (!s) {
    dec->Uninitialize();
    WelsDestroyDecoder(dec);
    return 0;
  }
  s->dec = dec;
  return s;
}

extern "C" int h264swDecode(void *d, const unsigned char *au, unsigned n, H264Pic *pic) {
  Sw *s = (Sw *)d;
  if (!s || !au || !n || !pic)
    return -1;
  unsigned char *dst[3] = { 0, 0, 0 };
  SBufferInfo bi;
  memset(&bi, 0, sizeof bi);
  DECODING_STATE r = s->dec->DecodeFrameNoDelay(au, (int)n, dst, &bi);
  if (bi.iBufferStatus != 1) {
    // High profile: OpenH264 keeps a decoded picture for display reordering (B-frames) until the next one comes; the iPhone sends
    // pictures only when the map changes, so the last one would wait, possibly for seconds. Flushed at once: each access unit gives
    // its own picture, the same as ffmpeg's in order (checked 2026-12-02: 728 of 728 pictures of a car capture, 50 of 50 of x264)
    memset(&bi, 0, sizeof bi);
    dst[0] = dst[1] = dst[2] = 0;
    s->dec->FlushFrame(dst, &bi);
  }
  if (bi.iBufferStatus == 1 && dst[0] && dst[1] && dst[2]) {
    pic->y = dst[0], pic->u = dst[1], pic->v = dst[2];
    pic->w = bi.UsrData.sSystemBuffer.iWidth, pic->h = bi.UsrData.sSystemBuffer.iHeight;
    pic->ys = bi.UsrData.sSystemBuffer.iStride[0], pic->uvs = bi.UsrData.sSystemBuffer.iStride[1];
    return 1;
  }
  return r == dsErrorFree ? 0 : -1;
}

extern "C" void h264swClose(void *d) {
  Sw *s = (Sw *)d;
  if (!s)
    return;
  s->dec->Uninitialize();
  WelsDestroyDecoder(s->dec);
  free(s);
}

#ifndef PIP_HOST
// ---- what the unit's libc does not give a freestanding C++ library (hidden: libcppip.so's own) --------------------------------
#define CPA_HIDDEN __attribute__((visibility("hidden")))
extern "C" void _exit(int);
void *operator new(size_t n) {
  return malloc(n ? n : 1);
}
void *operator new[](size_t n) {
  return malloc(n ? n : 1);
}
void operator delete(void *p) noexcept {
  free(p);
}
void operator delete[](void *p) noexcept {
  free(p);
}
extern "C" {
// static locals: one thread (the player's), so a flag is enough
CPA_HIDDEN int __cxa_guard_acquire(long long *g) {
  return !*(volatile char *)g;
}
CPA_HIDDEN void __cxa_guard_release(long long *g) {
  *(volatile char *)g = 1;
}
CPA_HIDDEN void __cxa_guard_abort(long long *) {}
CPA_HIDDEN void __cxa_pure_virtual() {
  _exit(1);
}
// int64 -> double (VFP has no 64-bit integer conversion); the halves kept apart so the compiler does not call this again
CPA_HIDDEN double __aeabi_l2d(long long v) {
  volatile int hi = (int)(v >> 32);
  volatile unsigned lo = (unsigned)v;
  return (double)hi * 4294967296.0 + (double)lo;
}
// libm is not in the player's process: OpenH264 uses these only for FMO slice groups (Baseline) and PSNR statistics
CPA_HIDDEN double ceil(double x) {
  if (!(x > -2147483647.0 && x < 2147483647.0))
    return x;
  int i = (int)x;
  double d = (double)i;
  return d < x ? d + 1.0 : d;
}
CPA_HIDDEN double log(double x) {
  if (!(x > 0))
    return -1e308;
  int e = 0;
  while (x >= 2.0)
    x *= 0.5, e++;
  while (x < 1.0)
    x *= 2.0, e--;
  double s = (x - 1.0) / (x + 1.0), s2 = s * s, t = s, sum = 0;  // ln(x) = 2 atanh((x - 1) / (x + 1)), x in [1, 2)
  for (int k = 1; k < 60; k += 2) {
    sum += t / k;
    t *= s2;
  }
  return 2.0 * sum + e * 0.69314718055994530942;
}
}
#endif
