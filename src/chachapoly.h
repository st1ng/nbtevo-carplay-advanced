/* chachapoly.h — ChaCha20-Poly1305 decryption (RFC 8439), freestanding: 32-bit arithmetic and 32 x 32 -> 64-bit products only
 * (no division, no 64 x 64 multiply, so no __aeabi helpers on ARM). Used by altscreen.h for the CarPlay alternate-screen stream;
 * checked against Python's cryptography and RFC 8439's AEAD test vector (tests/test_chachapoly.py). Needs u8 / u32 and memcpy. */
#ifndef CHACHAPOLY_H
#define CHACHAPOLY_H

static u32 cp_le32(const u8 *p) {
  return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}
static void cp_put32(u8 *p, u32 v) {
  p[0] = (u8)v;
  p[1] = (u8)(v >> 8);
  p[2] = (u8)(v >> 16);
  p[3] = (u8)(v >> 24);
}
#define CP_ROTL(v, n) ((v) << (n) | (v) >> (32 - (n)))
#define CP_QR(a, b, c, d)                                                                                                          \
  a += b;                                                                                                                          \
  d ^= a;                                                                                                                          \
  d = CP_ROTL(d, 16);                                                                                                              \
  c += d;                                                                                                                          \
  b ^= c;                                                                                                                          \
  b = CP_ROTL(b, 12);                                                                                                              \
  a += b;                                                                                                                          \
  d ^= a;                                                                                                                          \
  d = CP_ROTL(d, 8);                                                                                                               \
  c += d;                                                                                                                          \
  b ^= c;                                                                                                                          \
  b = CP_ROTL(b, 7)

/* one 64-byte ChaCha20 block: key 32 bytes, counter, nonce 12 bytes */
static void cp_block(const u8 *key, u32 counter, const u8 *nonce, u8 *out) {
  u32 s[16], x[16];
  s[0] = 0x61707865;
  s[1] = 0x3320646e;
  s[2] = 0x79622d32;
  s[3] = 0x6b206574;
  for (int i = 0; i < 8; i++)
    s[4 + i] = cp_le32(key + 4 * i);
  s[12] = counter;
  s[13] = cp_le32(nonce);
  s[14] = cp_le32(nonce + 4);
  s[15] = cp_le32(nonce + 8);
  for (int i = 0; i < 16; i++)
    x[i] = s[i];
  for (int i = 0; i < 10; i++) {
    CP_QR(x[0], x[4], x[8], x[12]);
    CP_QR(x[1], x[5], x[9], x[13]);
    CP_QR(x[2], x[6], x[10], x[14]);
    CP_QR(x[3], x[7], x[11], x[15]);
    CP_QR(x[0], x[5], x[10], x[15]);
    CP_QR(x[1], x[6], x[11], x[12]);
    CP_QR(x[2], x[7], x[8], x[13]);
    CP_QR(x[3], x[4], x[9], x[14]);
  }
  for (int i = 0; i < 16; i++)
    cp_put32(out + 4 * i, x[i] + s[i]);
}

/* Poly1305 (poly1305-donna, 26-bit limbs) */
struct cp_poly {
  u32 r[5], h[5], pad[4];
};
static void cp_poly_init(struct cp_poly *p, const u8 *k) {
  p->r[0] = cp_le32(k) & 0x3ffffff;
  p->r[1] = cp_le32(k + 3) >> 2 & 0x3ffff03;
  p->r[2] = cp_le32(k + 6) >> 4 & 0x3ffc0ff;
  p->r[3] = cp_le32(k + 9) >> 6 & 0x3f03fff;
  p->r[4] = cp_le32(k + 12) >> 8 & 0x00fffff;
  for (int i = 0; i < 5; i++)
    p->h[i] = 0;
  for (int i = 0; i < 4; i++)
    p->pad[i] = cp_le32(k + 16 + 4 * i);
}
/* one 16-byte block (hibit 1 << 24 for a full block; a short last block is padded by the caller with 0x01 and zeros, hibit 0) */
static void cp_poly_block(struct cp_poly *p, const u8 *m, u32 hibit) {
  u32 r0 = p->r[0], r1 = p->r[1], r2 = p->r[2], r3 = p->r[3], r4 = p->r[4];
  u32 s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
  u32 h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4];
  h0 += cp_le32(m) & 0x3ffffff;
  h1 += cp_le32(m + 3) >> 2 & 0x3ffffff;
  h2 += cp_le32(m + 6) >> 4 & 0x3ffffff;
  h3 += cp_le32(m + 9) >> 6 & 0x3ffffff;
  h4 += cp_le32(m + 12) >> 8 | hibit;
  unsigned long long d0 = (unsigned long long)h0 * r0 + (unsigned long long)h1 * s4 + (unsigned long long)h2 * s3 +
                          (unsigned long long)h3 * s2 + (unsigned long long)h4 * s1;
  unsigned long long d1 = (unsigned long long)h0 * r1 + (unsigned long long)h1 * r0 + (unsigned long long)h2 * s4 +
                          (unsigned long long)h3 * s3 + (unsigned long long)h4 * s2;
  unsigned long long d2 = (unsigned long long)h0 * r2 + (unsigned long long)h1 * r1 + (unsigned long long)h2 * r0 +
                          (unsigned long long)h3 * s4 + (unsigned long long)h4 * s3;
  unsigned long long d3 = (unsigned long long)h0 * r3 + (unsigned long long)h1 * r2 + (unsigned long long)h2 * r1 +
                          (unsigned long long)h3 * r0 + (unsigned long long)h4 * s4;
  unsigned long long d4 = (unsigned long long)h0 * r4 + (unsigned long long)h1 * r3 + (unsigned long long)h2 * r2 +
                          (unsigned long long)h3 * r1 + (unsigned long long)h4 * r0;
  u32 c = (u32)(d0 >> 26);
  h0 = (u32)d0 & 0x3ffffff;
  d1 += c;
  c = (u32)(d1 >> 26);
  h1 = (u32)d1 & 0x3ffffff;
  d2 += c;
  c = (u32)(d2 >> 26);
  h2 = (u32)d2 & 0x3ffffff;
  d3 += c;
  c = (u32)(d3 >> 26);
  h3 = (u32)d3 & 0x3ffffff;
  d4 += c;
  c = (u32)(d4 >> 26);
  h4 = (u32)d4 & 0x3ffffff;
  h0 += c * 5;
  c = h0 >> 26;
  h0 &= 0x3ffffff;
  h1 += c;
  p->h[0] = h0;
  p->h[1] = h1;
  p->h[2] = h2;
  p->h[3] = h3;
  p->h[4] = h4;
}
/* data, zero-padded to 16 bytes (as RFC 8439's AEAD pads AAD and ciphertext) */
static void cp_poly_pad16(struct cp_poly *p, const u8 *m, u32 n) {
  while (n >= 16) {
    cp_poly_block(p, m, 1u << 24);
    m += 16;
    n -= 16;
  }
  if (n) {
    u8 b[16];
    for (u32 i = 0; i < 16; i++)
      b[i] = i < n ? m[i] : 0;
    cp_poly_block(p, b, 1u << 24);
  }
}
static void cp_poly_finish(struct cp_poly *p, u8 *tag) {
  u32 h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4], c;
  c = h1 >> 26;
  h1 &= 0x3ffffff;
  h2 += c;
  c = h2 >> 26;
  h2 &= 0x3ffffff;
  h3 += c;
  c = h3 >> 26;
  h3 &= 0x3ffffff;
  h4 += c;
  c = h4 >> 26;
  h4 &= 0x3ffffff;
  h0 += c * 5;
  c = h0 >> 26;
  h0 &= 0x3ffffff;
  h1 += c;
  u32 g0 = h0 + 5;
  c = g0 >> 26;
  g0 &= 0x3ffffff;
  u32 g1 = h1 + c;
  c = g1 >> 26;
  g1 &= 0x3ffffff;
  u32 g2 = h2 + c;
  c = g2 >> 26;
  g2 &= 0x3ffffff;
  u32 g3 = h3 + c;
  c = g3 >> 26;
  g3 &= 0x3ffffff;
  u32 g4 = h4 + c - (1u << 26);
  u32 mask = (g4 >> 31) - 1; /* all ones if h >= p */
  g0 &= mask;
  g1 &= mask;
  g2 &= mask;
  g3 &= mask;
  g4 &= mask;
  mask = ~mask;
  h0 = (h0 & mask) | g0;
  h1 = (h1 & mask) | g1;
  h2 = (h2 & mask) | g2;
  h3 = (h3 & mask) | g3;
  h4 = (h4 & mask) | g4;
  h0 = (h0 | h1 << 26);
  h1 = (h1 >> 6 | h2 << 20);
  h2 = (h2 >> 12 | h3 << 14);
  h3 = (h3 >> 18 | h4 << 8);
  unsigned long long f = (unsigned long long)h0 + p->pad[0];
  h0 = (u32)f;
  f = (unsigned long long)h1 + p->pad[1] + (f >> 32);
  h1 = (u32)f;
  f = (unsigned long long)h2 + p->pad[2] + (f >> 32);
  h2 = (u32)f;
  f = (unsigned long long)h3 + p->pad[3] + (f >> 32);
  h3 = (u32)f;
  cp_put32(tag, h0);
  cp_put32(tag + 4, h1);
  cp_put32(tag + 8, h2);
  cp_put32(tag + 12, h3);
}

/* RFC 8439 AEAD open in place: buf holds ciphertext then the 16-byte tag (n = both); 0 and the plaintext in buf[0 .. n - 16), or
 * -1 (tag wrong, buf unchanged) */
static int cp_open(const u8 *key, const u8 *nonce, const u8 *aad, u32 aadlen, u8 *buf, u32 n) {
  if (n < 16)
    return -1;
  u32 clen = n - 16;
  u8 blk[64], tag[16];
  cp_block(key, 0, nonce, blk);
  struct cp_poly p;
  cp_poly_init(&p, blk);
  cp_poly_pad16(&p, aad, aadlen);
  cp_poly_pad16(&p, buf, clen);
  u8 lens[16];
  cp_put32(lens, aadlen);
  cp_put32(lens + 4, 0);
  cp_put32(lens + 8, clen);
  cp_put32(lens + 12, 0);
  cp_poly_block(&p, lens, 1u << 24);
  cp_poly_finish(&p, tag);
  u8 diff = 0;
  for (int i = 0; i < 16; i++)
    diff |= (u8)(tag[i] ^ buf[clen + i]);
  if (diff)
    return -1;
  for (u32 at = 0, ctr = 1; at < clen; at += 64, ctr++) {
    cp_block(key, ctr, nonce, blk);
    for (u32 i = 0; i < 64 && at + i < clen; i++)
      buf[at + i] ^= blk[i];
  }
  return 0;
}
#endif
