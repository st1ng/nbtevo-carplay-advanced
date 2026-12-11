// Check Control popup filter (docs/CHECK_CONTROL_FILTER.md). Header-only and free of libc, so the host test
// (tests/test_ccfilter.py) builds the same code.
//
// HmiMain3D of ID5_1703-490-1650ZD Build 139, CDevCarCCMDriverMOST::onPxyNewCCMessage (0x154de9c) decides at 0x154e2f0 whether a
// new message from the cluster (MOST KombiInterface 0xE0 NewCCMessage) opens the full-screen popup:
//   0154e2f0..0154e300  the record's CC-ID == 0        -> 0x154e3d4 ("Type C ... -> ignored")
//   0154e304  e51b3028  ldr r3, [fp, #-0x28]           ; type: 0 = A, 1 = B, 2 = C
//   0154e308  e3530001  cmp r3, #1
//   0154e30c  8a000030  bhi 0x154e3d4                  ; type C: no popup (the message stays in the CC list)
//   0154e310  ...                                      ; type A/B: the popup
// The hook replaces 0x154e304 / 0x154e308 with "ldr pc, [pc, #-4]; <stub>". The stub calls ccFilter(CC-ID at [fp,#-0x18], type)
// and goes on to 0x154e3d4 when the type it returns is above 1, else to 0x154e310. Nothing branches to 0x154e304..0x154e30c.
#ifndef CCFILTER_H
#define CCFILTER_H

namespace ccf {
typedef unsigned int u32;
typedef unsigned short u16;

const u32 kAnchor = 0x154e2f0;  // first of the 9 words checked before the hook is written
const u32 kAnchorWords[9] = { 0xe59f31a0, 0xe24b1014, 0xe19130b3, 0xe3530000, 0x0a000033,
                              0xe51b3028, 0xe3530001, 0x8a000030, 0xe51b3020 };
const u32 kHookAt = 0x154e304;   // ldr r3, [fp, #-0x28] -> ldr pc, [pc, #-4]
const u32 kIgnored = 0x154e3d4;  // type C path ("-> ignored")
const u32 kPopup = 0x154e310;    // type A/B path (the popup)
const u32 kStubN = 13;

// The stub's words at t (an executable page), calling fn(u32 id, u32 type) -> u32 type.
inline void stub(u32 *t, u32 fn) {
  t[0] = 0xe92d500f;   // push {r0-r3, ip, lr}       (6 words: sp stays 8-aligned)
  t[1] = 0xe15b01b8;   // ldrh r0, [fp, #-0x18]      CC-ID
  t[2] = 0xe51b1028;   // ldr  r1, [fp, #-0x28]      type
  t[3] = 0xe59fc014;   // ldr  ip, [pc, #20]         -> t[10]
  t[4] = 0xe12fff3c;   // blx  ip
  t[5] = 0xe58d000c;   // str  r0, [sp, #12]         the result into the saved r3
  t[6] = 0xe8bd500f;   // pop  {r0-r3, ip, lr}
  t[7] = 0xe3530001;   // cmp  r3, #1
  t[8] = 0x859ff004;   // ldrhi pc, [pc, #4]         -> t[11]
  t[9] = 0xe59ff004;   // ldr  pc, [pc, #4]          -> t[12]
  t[10] = fn;
  t[11] = kIgnored;
  t[12] = kPopup;
}

// Entry hooks: the function's first two words (push; add fp) go to a trampoline (t[0..3]) and are replaced by
// "ldr pc, [pc, #-4]; <hook>". The hook gets the function's own arguments and calls the trampoline to run the original.
//
// 1. CDevCarCCMAdapter, IDevCarCCMListener slot +4 (the popup request; vtable 0x2e723ec reaches it through the thunk 0x1539e10
//    "sub r0, r0, #0x1c; b 0x1539e18"): (adapter, const SCCM &) with the CC-ID in the record's first halfword (copied to
//    adapter+0x60, which the removal at slot +8 compares). The CAN, MOST and ETH drivers all open the popup through it
//    (CDevCarCCMDriverMOST at 0x154e3b0, CDevCarCCMDriverCAN in handlePopupRemoval 0x15482cc, CDevCarCCMDriverETH 0x154ae54).
// 2. CDevCarCheckControl::handlePopupRequest (the CommonAPI / SOME/IP KombiInterface path): (this, const CCMessage *, r2) with the
//    type at +0x10 (2 = C: "ignored because type C") and the CC-ID at +0x18; a null message is "no message".
struct Entry {
  u32 fn, w0, w1;      // the hooked words
  u32 check[3][2];     // more words compared before anything is written: { address, word }
};
const Entry kAdapterPopup = { 0x1539e18, 0xe92d4870, 0xe28db010,
                              { { 0x1539e10, 0xe240001c }, { 0x1539e14, 0xeaffffff }, { 0x1539e40, 0xebfffed7 } } };
const Entry kCheckControlPopup = { 0x152dd48, 0xe92d48f0, 0xe28db014,
                                   { { 0x152dd88, 0xe5943010 }, { 0x152dd8c, 0xe3530002 }, { 0x152dd94, 0xe1d431b8 } } };
const u32 kTrampN = 4;
inline void trampoline(u32 *t, const Entry &e) {
  t[0] = e.w0;
  t[1] = e.w1;
  t[2] = 0xe51ff004;  // ldr pc, [pc, #-4]
  t[3] = e.fn + 8;
}

// The test switch cc_filter: CC-IDs separated by commas, spaces or new lines; "0x1a2" (or with a-f digits) is hex, plain digits are
// decimal. IDs above 0xffff and anything after max IDs are dropped. Returns the number of IDs.
inline u32 parse(const char *s, long n, u16 *ids, u32 max) {
  u32 k = 0;
  long i = 0;
  while (i < n && k < max) {
    while (i < n && !((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F')))
      i++;
    long b = i;
    bool hex = false;
    if (i + 1 < n && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
      hex = true;
      i += 2;
      b = i;
    }
    long e = b;
    while (e < n && ((s[e] >= '0' && s[e] <= '9') || (s[e] >= 'a' && s[e] <= 'f') || (s[e] >= 'A' && s[e] <= 'F'))) {
      if (!(s[e] >= '0' && s[e] <= '9'))
        hex = true;
      e++;
    }
    bool bad = e == b || (e < n && s[e] != ',' && s[e] != ' ' && s[e] != '\n' && s[e] != '\r' && s[e] != '\t');
    u32 v = 0;
    for (long j = b; j < e && !bad; j++) {
      u32 d = s[j] >= '0' && s[j] <= '9' ? (u32)(s[j] - '0') : s[j] >= 'a' ? (u32)(s[j] - 'a' + 10) : (u32)(s[j] - 'A' + 10);
      v = hex ? v * 16 + d : v * 10 + d;
      if (v > 0xffff)
        bad = true;
    }
    if (!bad)
      ids[k++] = (u16)v;
    i = e;
    while (i < n && s[i] != ',' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' && s[i] != '\t')
      i++;  // skip the rest of a bad token
  }
  return k;
}

inline bool listed(const u16 *ids, u32 n, u32 id) {
  for (u32 i = 0; i < n; i++)
    if (ids[i] == id)
      return true;
  return false;
}
}  // namespace ccf

#endif
