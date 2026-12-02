// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// CarPlay's cluster stream decoded in software (third_party/openh264, see its README.md) behind a plain C interface, for the HUD video
// player (hudvideo.h). One decoder, one thread; an access unit = the probe's feed unit (Annex-B; the first carries SPS / PPS / IDR).
#pragma once

extern "C" {
struct H264Pic {
  const unsigned char *y, *u, *v;  // I420 planes, valid until the next h264swDecode
  int w, h, ys, uvs;               // the picture's size (cropping applied) and the strides of Y and of U / V
};
void *h264swOpen(void);  // 0: the decoder could not be made
// 1 a picture in pic, 0 none (more data needed, or waiting for parameter sets / a keyframe), -1 a decode error (concealed)
int h264swDecode(void *d, const unsigned char *au, unsigned n, H264Pic *pic);
void h264swClose(void *d);
}
