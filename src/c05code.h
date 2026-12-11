// The F54 HUD terminal's C05 picture data (format 0x83), as tools/hud_c05.py rle16: [w][h] + the 4-byte reversed run-length
// stream. Shared by the HUD video player (hudvideo.h hvRle16) and the size probe (hud.h sizeProbe), so both send the same bytes.
#pragma once

namespace c05 {

enum { kMaxW = 800, kMaxH = 480 };

// rows of 16-bit pixels with neighbouring pairs swapped; a run of 2..128 equal: 0x80 | (n - 1), the pixel; else n - 1 and n pixels.
// Returns the length, 0 when it does not fit in cap (or w is not a multiple of 4, or the picture is larger than kMaxW x kMaxH).
inline unsigned rle16(unsigned w, unsigned h, const unsigned short *px, unsigned char *out, unsigned cap) {
  typedef unsigned char u8;
  typedef unsigned short u16;
  typedef unsigned u32;
  if (w % 4 || w > kMaxW || h > kMaxH || cap < 8)
    return 0;
  u16 row[kMaxW];
  u32 n = 4;
  out[0] = (u8)(w >> 8), out[1] = (u8)w, out[2] = (u8)(h >> 8), out[3] = (u8)h;
  for (u32 j = 0; j < h; j++) {
    for (u32 i = 0; i < w; i++)
      row[i] = px[j * w + (i ^ 1)];
    u32 i = 0;
    while (i < w) {
      u32 k = 1;
      while (i + k < w && row[i + k] == row[i] && k < 128)
        k++;
      if (k >= 2) {
        if (n + 3 > cap)
          return 0;
        out[n++] = (u8)(0x80 | (k - 1));
        out[n++] = (u8)(row[i] >> 8);
        out[n++] = (u8)row[i];
        i += k;
        continue;
      }
      k = 1;
      while (i + k < w && k < 128 && (i + k + 1 >= w || row[i + k] != row[i + k + 1]))
        k++;
      if (n + 1 + 2 * k > cap)
        return 0;
      out[n++] = (u8)(k - 1);
      for (u32 q = 0; q < k; q++) {
        out[n++] = (u8)(row[i + q] >> 8);
        out[n++] = (u8)row[i + q];
      }
      i += k;
    }
  }
  while ((n - 4) % 4) {  // pad the stream to whole words, then reverse each word
    if (n >= cap)
      return 0;
    out[n++] = 0;
  }
  for (u32 p = 4; p < n; p += 4) {
    u8 a = out[p], b = out[p + 1];
    out[p] = out[p + 3];
    out[p + 1] = out[p + 2];
    out[p + 2] = b;
    out[p + 3] = a;
  }
  return n;
}

}  // namespace c05
