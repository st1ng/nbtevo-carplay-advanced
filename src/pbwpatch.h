// pbwpatch.h — "Full-screen CarPlay": the patch of the CarPlay layout, made on the head unit by the plugin.
// In the MINI iDrive 5 layout of HMI 006_017_006 (mini/id5/widget/generated/Spec_State_Merged.pbw), the width of the "Table" slot of state
// LT_State_CarPlay, where the CarPlay video goes, is the literal 844. It becomes "IsCarPlayFullscreen ? screenW - 112 : 844" (as in HMI
// 007_047_001), and the HMI gives the video 1180 px when CARPLAY_FULLSCREEN is coded. The file is protobuf: the operand is replaced and the
// length of every message that contains it is recomputed. No libc: memcpy only. Tested on the Mac against a reference implementation.
// BMW and the other brands use the HMI's common layout (see "BMW" below).
#pragma once

namespace pbw {

typedef unsigned char u8;
typedef unsigned u32;

// The operand "literal 844" with the context that identifies it: field 3 (operand) of vec3(844, defaultD, eParam_WidgetHeight).
// clang-format off
static const u8 kOld[] = { 0x1a, 0x0b, 0x12, 0x09, 0x0a, 0x07, 0x2a, 0x05, 0x1d, 0x00, 0x00, 0x53, 0x44,   // operand 844.0f
                           0x1a, 0x0a, 0x0a, 0x04, 0x08, 0x86, 0xb4, 0x01 };                             // next: ref defaultD (23046)
const u32 kOpOff = 2, kOpLen = 11;          // the field's value inside kOld
// sub(IsCarPlayFullscreen ? screenW - 112 : 844), name indices of 006_017_006
static const u8 kNew[] = {
  0x12,0x46,0x2a,0x44,0x08,0x12,0x10,0x0b,0x10,0x02,0x10,0x02,0x1a,0x09,0x0a,0x03,0x08,0xc3,0x11,0x12,0x02,0x20,0x00,0x1a,0x22,0x12,
  0x20,0x2a,0x1e,0x08,0x07,0x10,0x02,0x10,0x02,0x1a,0x09,0x0a,0x03,0x08,0x97,0x24,0x12,0x02,0x20,0x04,0x1a,0x0b,0x12,0x09,0x0a,0x07,
  0x2a,0x05,0x1d,0x00,0x00,0xe0,0x42,0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d,0x00,0x00,0x53,0x44 };
// clang-format on

inline bool varint(const u8 *b, u32 n, u32 &i, u32 &v) {
  v = 0;
  for (u32 s = 0; i < n && s < 35; s += 7) {
    u8 c = b[i++];
    v |= (u32)(c & 0x7f) << s;
    if (!(c & 0x80))
      return true;
  }
  return false;
}
inline u32 putVarint(u8 *o, u32 v) {
  u32 k = 0;
  while (v >= 0x80) {
    o[k++] = (u8)(v | 0x80);
    v >>= 7;
  }
  o[k++] = (u8)v;
  return k;
}

// A value to replace: the one that takes exactly [t, t + ol) of the whole file becomes nw[0..nl).
struct Rep {
  u32 t, ol;
  const u8 *nw;
  u32 nl;
};
// Copies the message b[0..n), which starts at offset base of the file, to o, replacing the values r[0..rn) (they must not overlap) and
// fixing the lengths of the messages that contain them. Returns the size written, or 0 if the message does not decode.
inline u32 rewrite(const u8 *b, u32 n, u32 base, const Rep *r, u32 rn, u8 *o) {
  u32 i = 0, w = 0;
  while (i < n) {
    u32 f0 = i, tag, v;
    if (!varint(b, n, i, tag))
      return 0;
    switch (tag & 7) {
      case 0:
        if (!varint(b, n, i, v))
          return 0;
        break;
      case 1:
        i += 8;
        break;
      case 5:
        i += 4;
        break;
      case 2: {
        u32 len;
        if (!varint(b, n, i, len) || len > n - i)
          return 0;
        u32 s = i;
        i += len;
        const Rep *hit = 0;
        bool inside = false;
        for (u32 k = 0; k < rn; k++)
          if (r[k].t >= base + s && r[k].t + r[k].ol <= base + i) {  // a value to replace is inside this one
            inside = true;
            if (r[k].t == base + s && r[k].ol == len)
              hit = r + k;
          }
        if (inside) {
          u32 hdr = 0;
          u8 tmp[5];
          hdr = putVarint(tmp, tag);
          memcpy(o + w, tmp, hdr);
          w += hdr;
          if (hit) {
            w += putVarint(o + w, hit->nl);
            memcpy(o + w, hit->nw, hit->nl);
            w += hit->nl;
          } else {
            u8 *sub = o + w + 5;  // writes the content 5 bytes ahead and moves it after the length
            u32 sl = rewrite(b + s, len, base + s, r, rn, sub);
            if (!sl)
              return 0;
            u32 k = putVarint(tmp, sl);
            memcpy(o + w, tmp, k);
            for (u32 q = 0; q < sl; q++)
              o[w + k + q] = sub[q];
            w += k + sl;
          }
          continue;
        }
        break;
      }
      default:
        return 0;
    }
    if (i > n)
      return 0;
    memcpy(o + w, b + f0, i - f0);
    w += i - f0;
  }
  return w;
}
// One value: b[t, t + ol) -> nw[0..nl).
inline u32 rewriteAt(const u8 *b, u32 n, u32 t, u32 ol, const u8 *nw, u32 nl, u8 *o) {
  Rep r = { t, ol, nw, nl };
  return rewrite(b, n, 0, &r, 1, o);
}

// Finds the operand (exactly once); out needs n + 64 bytes. Returns the new size, 0 if it is not the expected layout (or already changed).
inline u32 patch(const u8 *b, u32 n, u8 *out) {
  u32 hit = 0, cnt = 0;
  for (u32 i = 0; i + sizeof kOld <= n; i++) {
    u32 k = 0;
    while (k < sizeof kOld && b[i + k] == kOld[k])
      k++;
    if (k == sizeof kOld) {
      hit = i + kOpOff;
      cnt++;
    }
  }
  if (cnt != 1)
    return 0;
  u32 r = rewriteAt(b, n, hit, kOpLen, kNew, sizeof kNew, out);
  return (r == n - kOpLen + sizeof kNew) ? r : 0;
}

// MINI iDrive 5 layout of HMI ID5_1703-490 Build 139: the names are in the file itself (strings, not indices), and CCarPlayActivity has
// no IsCarPlayFullscreen. The "Table" slot of LT_State_CarPlay is vec3(844, defaultD, eParam_WidgetHeight); with the option on the width
// becomes the literal 1328 (screenW 1440 - 2 * 56, the 1180 px of 007_047_001 at x 49), always: the file is only linked with the option on.
// Same size (a float in place), no length changes. Tested against the car's file.
// clang-format off
static const u8 kOld1703[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                    // vec3(float, float, float)
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x53,0x44,           // literal 844.0f
  0x1a,0x10,0x0a,0x0a,0x12,0x08,'d','e','f','a','u','l','t','D',0x12,0x02,0x20,0x04,
  0x1a,0x1b,0x0a,0x15,0x12,0x13,'e','P','a','r','a','m','_','W','i','d','g','e','t','H','e','i','g','h','t',0x12,0x02,0x20,0x01 };
const u32 kWidthOff1703 = 17;
static const u8 kWide1703[4] = { 0x00, 0x00, 0xa6, 0x44 };                    // 1328.0f

// The side panel ("Apple CarPlay / iPhone", widget ContentPreview of LT_State_CarPlay) sits at x = smallScreenW, inside the wide slot.
// 007 hides it in code when CARPLAY_FULLSCREEN is coded; this HMI has no such flag, so the layout moves it off the screen: the operand
// smallScreenW of its position vec3(smallScreenW, 0, contentPreviewMB) becomes the literal 2000 (the design screen is 1440 wide).
static const u8 kPanel1703[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                    // vec3(float, float, float)
  0x1a,0x14,0x0a,0x0e,0x12,0x0c,'s','m','a','l','l','S','c','r','e','e','n','W',0x12,0x02,0x20,0x04,   // ref smallScreenW (constant)
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d,0x00,0x00,0x00,0x00 };          // literal 0
const u32 kPanelOff1703 = 10, kPanelLen1703 = 20;                             // the operand's value
static const u8 kPanelNew1703[] = { 0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0xfa,0x44 };   // literal 2000.0f
// clang-format on

inline u32 findOnce(const u8 *b, u32 n, const u8 *p, u32 pn) {
  u32 hit = 0, cnt = 0;
  for (u32 i = 0; i + pn <= n; i++) {
    u32 k = 0;
    while (k < pn && b[i + k] == p[k])
      k++;
    if (k == pn) {
      hit = i;
      cnt++;
    }
  }
  return cnt == 1 ? hit + 1 : 0;  // position + 1, 0 = not exactly once
}
// The slot's position, vec3(55, 0, 0) before TabletCurrentContentOffset_Table: x 55 of 1440 is the 49 px margin on the screen.
// clang-format off
static const u8 kPos1703[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                    // vec3(float, float, float)
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x5c,0x42,           // literal 55.0f
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x00,0x00,           // literal 0
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x00,0x00,           // literal 0
  0x1a,0x28,0x0a,0x22,0x12,0x20,'T','a','b','l','e','t','C','u','r','r','e','n','t','C','o','n','t','e','n','t',
  'O','f','f','s','e','t','_','T','a','b','l','e' };
const u32 kPosOff1703 = 17;
static const u8 kFull1703[4] = { 0x00, 0x00, 0xb4, 0x44 };                    // 1440.0f: the whole design screen
// clang-format on

// out needs n + 64 bytes. Width (one byte) and the side panel's position; 0 if either place is not found exactly once.
// full (test switch mini_full_width): the slot 1440 wide at x 0, the whole 1280 px screen, instead of 1328 at x 55.
inline u32 patchFixed(const u8 *b, u32 n, u8 *out, bool full = false) {
  u32 w = findOnce(b, n, kOld1703, sizeof kOld1703), p = findOnce(b, n, kPanel1703, sizeof kPanel1703);
  u32 x = full ? findOnce(b, n, kPos1703, sizeof kPos1703) : 0;
  if (!w || !p || (full && !x))
    return 0;
  u32 r = rewriteAt(b, n, p - 1 + kPanelOff1703, kPanelLen1703, kPanelNew1703, sizeof kPanelNew1703, out);
  if (r != n - kPanelLen1703 + sizeof kPanelNew1703)
    return 0;
  u32 wo = w - 1 + kWidthOff1703;
  if (wo > p - 1)
    wo -= kPanelLen1703 - sizeof kPanelNew1703;  // the width comes after the panel?
  if (out[wo] != 0x00 || out[wo + 2] != 0x53 || out[wo + 3] != 0x44)
    return 0;
  memcpy(out + wo, full ? kFull1703 : kWide1703, 4);
  if (full) {
    u32 xo = x - 1 + kPosOff1703;
    if (xo > p - 1)
      xo -= kPanelLen1703 - sizeof kPanelNew1703;
    if (out[xo] != 0x00 || out[xo + 2] != 0x5c || out[xo + 3] != 0x42)
      return 0;
    out[xo] = out[xo + 1] = out[xo + 2] = out[xo + 3] = 0;
  }
  return r;
}

// ---- BMW ------------------------------------------------------------------------------------------------------------------------
// The brand packages of BMW (bmw/), BMW i (bmwi/) and Rolls-Royce (rr/) have no LT_State_CarPlay of their own for iDrive 5 (bmw/id5
// has no Spec_State_Merged.pbw at all; rr/id5 has one without it), so the HMI uses the state in its common layout,
// /opt/hmi/ID5/data/ro/common/widget/generated/Spec_State_Merged.pbw (HMI package). Its design screen is 1440 x 540 (common
// constregistry: screenW 1440, smallScreenW 900; the 10.25" 1440 x 540 screen 1:1, the 8.8" 1280 x 480 at 8/9). The CarPlay "Table"
// slot is at x 0, and the side panel (ContentPreview, 540 wide) at x smallScreenW, shown while the tablet is wider than
// smallScreenW. (A third constant group, the small screen, has screenW = smallScreenW = 972: no side panel there, and the changes
// below change nothing on it.)

// The common LT_State_CarPlay state, by its header (field 1: the name): exactly one top-level state starts with hdr. Its message is
// b[s..e). The file is a list of field-1 messages.
inline bool stateRange(const u8 *b, u32 n, const u8 *hdr, u32 hn, u32 &s, u32 &e) {
  u32 i = 0, cnt = 0;
  while (i < n) {
    u32 tag, len;
    if (!varint(b, n, i, tag) || tag != 0x0a || !varint(b, n, i, len) || len > n - i)
      return false;
    u32 k = 0;
    while (k < hn && k < len && b[i + k] == hdr[k])
      k++;
    if (k == hn) {
      s = i;
      e = i + len;
      cnt++;
    }
    i += len;
  }
  return cnt == 1;
}

// HMI 006_017_006: the common slot is already "vec3(IsCarPlayFullscreen ? screenW : smallScreenW, defaultD, eParam_WidgetHeight)"
// (as in 007_047_001), and the side panel is hidden with IsCarPlayFullscreen. The flag the plugin forces on (kFsCode in cpm.cpp) is
// all it takes: 1440 design units, the whole screen. Nothing is written; this only checks that the layout is that one (name indices
// of 006_017_006).
// clang-format off
static const u8 kState006[] = { 0x0a,0x04,0x08,0xa2,0xd9,0x01 };                 // LT_State_CarPlay (27810)
static const u8 kSlot006[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                      // vec3(float, float, float)
  0x1a,0x2e,0x12,0x2c,0x2a,0x2a,0x08,0x12,0x10,0x0b,0x10,0x02,0x10,0x02,           //   select(bool, float, float)
  0x1a,0x09,0x0a,0x03,0x08,0xc3,0x11,0x12,0x02,0x20,0x00,                         //     IsCarPlayFullscreen (2243, own)
  0x1a,0x09,0x0a,0x03,0x08,0x97,0x24,0x12,0x02,0x20,0x04,                         //     screenW (4631, constant)
  0x1a,0x0a,0x0a,0x04,0x08,0x86,0xc4,0x01,0x12,0x02,0x20,0x04,                    //     smallScreenW (25094, constant)
  0x1a,0x0a,0x0a,0x04,0x08,0x86,0xb4,0x01,0x12,0x02,0x20,0x04,                    //   defaultD (23046, constant)
  0x1a,0x09,0x0a,0x03,0x08,0x81,0x22,0x12,0x02,0x20,0x01 };                      //   eParam_WidgetHeight (4353, own)
// clang-format on
inline bool hasFullscreen006(const u8 *b, u32 n) {
  u32 s, e;
  return stateRange(b, n, kState006, sizeof kState006, s, e) && findOnce(b + s, e - s, kSlot006, sizeof kSlot006);
}

// HMI ID5_1903-490-1837J Build 41 (issue #10, read from the car's backup): the names are strings (as in 1703), but LT_State_CarPlay is
// 006's: the slot is "vec3(IsCarPlayFullscreen ? screenW : smallScreenW, defaultD, eParam_WidgetHeight)" and the side panel's
// eParam_Visible has "!IsCarPlayFullscreen". As on 006 the flag the plugin forces on is all it takes; this only checks the slot.
// clang-format off
static const u8 kSlotNamed[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                      // vec3(float, float, float)
  0x1a,0x50,0x12,0x4e,0x2a,0x4c,0x08,0x12,0x10,0x0b,0x10,0x02,0x10,0x02,           //   select(bool, float, float)
  0x1a,0x1b,0x0a,0x15,0x12,0x13,'I','s','C','a','r','P','l','a','y','F','u','l','l','s','c','r','e','e','n',0x12,0x02,0x20,0x00,
  0x1a,0x0f,0x0a,0x09,0x12,0x07,'s','c','r','e','e','n','W',0x12,0x02,0x20,0x04,
  0x1a,0x14,0x0a,0x0e,0x12,0x0c,'s','m','a','l','l','S','c','r','e','e','n','W',0x12,0x02,0x20,0x04,
  0x1a,0x10,0x0a,0x0a,0x12,0x08,'d','e','f','a','u','l','t','D',0x12,0x02,0x20,0x04,
  0x1a,0x1b,0x0a,0x15,0x12,0x13,'e','P','a','r','a','m','_','W','i','d','g','e','t','H','e','i','g','h','t',0x12,0x02,0x20,0x01 };
// clang-format on
inline bool hasFullscreenNamed(const u8 *b, u32 n) {
  // clang-format off
  static const u8 hdr[] = { 0x0a,0x12,0x12,0x10,'L','T','_','S','t','a','t','e','_','C','a','r','P','l','a','y' };   // LT_State_CarPlay
  // clang-format on
  u32 s, e;
  return stateRange(b, n, hdr, sizeof hdr, s, e) && findOnce(b + s, e - s, kSlotNamed, sizeof kSlotNamed);
}

// HMI ID5_1703-490 Build 139: names in strings, no IsCarPlayFullscreen. The slot is vec3(smallScreenW, defaultD,
// eParam_WidgetHeight) at x 0; its width becomes the constant screenW (1440: the whole screen; the 972 small screen keeps its
// width). The side panel is moved off the screen as on the MINI (kPanel1703: x smallScreenW -> 2000). Both places must be found
// exactly once inside LT_State_CarPlay.
// clang-format off
static const u8 kState1703[] = { 0x0a,0x12,0x12,0x10,'L','T','_','S','t','a','t','e','_','C','a','r','P','l','a','y' };
static const u8 kSlotCommon1703[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                      // vec3(float, float, float)
  0x1a,0x14,0x0a,0x0e,0x12,0x0c,'s','m','a','l','l','S','c','r','e','e','n','W',0x12,0x02,0x20,0x04,   // ref smallScreenW (constant)
  0x1a,0x10,0x0a,0x0a,0x12,0x08,'d','e','f','a','u','l','t','D',0x12,0x02,0x20,0x04,
  0x1a,0x1b,0x0a,0x15,0x12,0x13,'e','P','a','r','a','m','_','W','i','d','g','e','t','H','e','i','g','h','t',0x12,0x02,0x20,0x01 };
const u32 kSlotOff1703 = 10, kSlotLen1703 = 20;                               // the width operand's value
static const u8 kScreenW1703[] = { 0x0a,0x09,0x12,0x07,'s','c','r','e','e','n','W',0x12,0x02,0x20,0x04 };   // ref screenW (constant)
// clang-format on
// out needs n + 64 bytes. Returns the new size (n - 14), 0 if it is not the expected layout (or already changed).
inline u32 patchCommon1703(const u8 *b, u32 n, u8 *out) {
  u32 s, e;
  if (!stateRange(b, n, kState1703, sizeof kState1703, s, e))
    return 0;
  u32 w = findOnce(b + s, e - s, kSlotCommon1703, sizeof kSlotCommon1703),
      p = findOnce(b + s, e - s, kPanel1703, sizeof kPanel1703);
  if (!w || !p)
    return 0;
  Rep r[2] = { { s + w - 1 + kSlotOff1703, kSlotLen1703, kScreenW1703, sizeof kScreenW1703 },
               { s + p - 1 + kPanelOff1703, kPanelLen1703, kPanelNew1703, sizeof kPanelNew1703 } };
  u32 m = rewrite(b, n, 0, r, 2, out);
  return m == n - kSlotLen1703 + sizeof kScreenW1703 - kPanelLen1703 + sizeof kPanelNew1703 ? m : 0;
}

// HMI ID5_1607-490-1610T Build 153 (BMW F20, issue #8): the common layout is an older format — no LT_State_CarPlay name, the names are
// numeric indices. Its CarPlay state is the only one whose header is the index 21238; the "Table" slot is the literal 900.0 (the design
// smallScreenW, the same 900 the car's carplay.ini uses), and the side panel sits at x = smallScreenW. As on 1703 the width becomes
// the design screenW (1440, the whole screen; the 972 small screen keeps its width) and the panel moves to 2000. The state has one
// slot and one panel position, and both patterns include their operands, so a match is also the check.
// clang-format off
static const u8 kState1607[] = { 0x0a,0x04,0x08,0xf6,0xa5,0x01 };              // header: LT_State_CarPlay (21238)
static const u8 kSlot1607[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                      // vec3(float, float, float)
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x61,0x44,           // literal 900.0f
  0x1a,0x0a,0x0a,0x04,0x08,0xcd,0x87,0x01,0x12,0x02,0x20,0x04 };               // defaultD (17357, constant)
static const u8 kWide1607[4] = { 0x00,0x00,0xb4,0x44 };                        // 1440.0f
static const u8 kPanel1607[] = {
  0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02,                                      // vec3(float, float, float)
  0x1a,0x0a,0x0a,0x04,0x08,0xb9,0x94,0x01,0x12,0x02,0x20,0x04,                  // ref smallScreenW (19001, constant)
  0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x00,0x00 };          // literal 0
static const u8 kPanelNew1607[] = { 0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0xfa,0x44 };   // literal 2000.0f
// clang-format on
// out needs n + 64 bytes. Returns the new size (n + 1), 0 if it is not the expected layout (or already changed).
inline u32 patchCommon1607(const u8 *b, u32 n, u8 *out) {
  u32 s, e;
  if (!stateRange(b, n, kState1607, sizeof kState1607, s, e))
    return 0;
  u32 w = findOnce(b + s, e - s, kSlot1607, sizeof kSlot1607),
      p = findOnce(b + s, e - s, kPanel1607, sizeof kPanel1607);
  if (!w || !p)
    return 0;
  Rep r = { s + p - 1 + 10, 10, kPanelNew1607, sizeof kPanelNew1607 };      // the smallScreenW ref
  u32 m = rewrite(b, n, 0, &r, 1, out);
  if (m != n + sizeof kPanelNew1607 - 10)
    return 0;
  u32 wo = s + w - 1 + 17;                                                  // the 900.0f operand
  if (wo > s + p - 1)                                                       // after the panel? then its offset moved
    return 0;
  if (out[wo] != 0x00 || out[wo + 2] != 0x61 || out[wo + 3] != 0x44)        // still 900.0f
    return 0;
  memcpy(out + wo, kWide1607, 4);
  return m;
}

// HMI ID5_1703-490-1650HA Build 79 (BMW F22, head unit NBTevo_K17052I, issue #40): the common layout names everything by index, as
// 1607, but its CarPlay state has 1703 Build 139's shape: the slot is vec3(smallScreenW, defaultD, eParam_WidgetHeight) with the width a
// reference (no literal 900, no IsCarPlayFullscreen), and the side panel's position is vec3(smallScreenW, 0, contentPreviewMB). The
// indices differ from build to build, so the state is found by that shape, not by its header: exactly one slot in the whole file is a
// vec3(ref W [constant], ref [constant], ref [own]), and the state that holds it has exactly one position vec3(ref W, literal 0, ref).
// In Build 79 that is the state 26192 (W = 23606); the A4A state with the literal 819 slot is 26188 (21234 / 21238 on 1607). As on 1607
// the slot's width becomes the literal 1440.0 (the design screenW) and the panel's x the literal 2000.0 (off the screen); a layout
// already changed has a literal there and is refused. Named layouts (1703 Build 139) never match: their references are strings.
// clang-format off
static const u8 kVec3[] = { 0x08,0x15,0x10,0x02,0x10,0x02,0x10,0x02 };            // vec3(float, float, float)
static const u8 kLit1440[] = { 0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0xb4,0x44 };   // literal 1440.0f
static const u8 kLitZero[] = { 0x1a,0x0b,0x12,0x09,0x0a,0x07,0x2a,0x05,0x1d, 0x00,0x00,0x00,0x00 };  // operand: literal 0
// clang-format on
// The operand at b[p] (field 3: 1a <len> 0a <len> 08 <index> 12 02 20 <kind>) as a reference by index: its index, kind and the value
// range [vs, vs + vl) inside the operand; next is the byte after it. False for any other operand (a literal, a string name, an expression).
inline bool refOperand(const u8 *b, u32 e, u32 p, u32 &idx, u32 &kind, u32 &vs, u32 &vl, u32 &next) {
  u32 i = p, tag, len;
  if (i >= e || !varint(b, e, i, tag) || tag != 0x1a || !varint(b, e, i, len) || len > e - i)
    return false;
  u32 ve = i + len, j = i, t, il;
  if (!varint(b, ve, j, t) || t != 0x0a || !varint(b, ve, j, il) || il > ve - j)
    return false;
  u32 ie = j + il;
  if (!varint(b, ie, j, t) || t != 0x08 || !varint(b, ie, j, idx) || j != ie)
    return false;
  if (ie + 4 != ve || b[ie] != 0x12 || b[ie + 1] != 0x02 || b[ie + 2] != 0x20)
    return false;
  kind = b[ie + 3];
  vs = i;
  vl = len;
  next = ve;
  return true;
}
inline bool sameBytes(const u8 *a, const u8 *b, u32 n) {
  for (u32 k = 0; k < n; k++)
    if (a[k] != b[k])
      return false;
  return true;
}
// 1807 Build 29 (issue #59), 1811, 1911, 2003, 2103 and 2111 use the same indexed CarPlay slot as
// 006_017_006. The IsCarPlayFullscreen condition and its operands have build-specific indices,
// so hasFullscreen006, which matches 006's indices, refuses them. Found by shape instead: exactly one slot in the whole file
//   vec3(select(ref own, ref constant, ref constant), ref constant, ref own)
// that is 006's "vec3(IsCarPlayFullscreen ? screenW : smallScreenW, defaultD, eParam_WidgetHeight)". Nothing is written: the flag
// the plugin forces on is all it takes. Named layouts never match (their references are strings: hasFullscreenNamed).
// clang-format off
static const u8 kSelect3[] = { 0x08,0x12,0x10,0x0b,0x10,0x02,0x10,0x02 };         // select(bool, float, float)
// clang-format on
// The operand at b[p] as "select(ref own, ref constant, ref constant)" (1a <len> 12 <len> 2a <len> select, three references,
// nothing else); next is the byte after it.
static inline bool selectOperand(const u8 *b, u32 e, u32 p, u32 &next) {
  u32 i = p, t, len;
  if (i >= e || !varint(b, e, i, t) || t != 0x1a || !varint(b, e, i, len) || len > e - i)
    return false;
  u32 oe = i + len;
  if (!varint(b, oe, i, t) || t != 0x12 || !varint(b, oe, i, len) || i + len != oe)
    return false;
  if (!varint(b, oe, i, t) || t != 0x2a || !varint(b, oe, i, len) || i + len != oe)
    return false;
  if (i + sizeof kSelect3 > oe || !sameBytes(b + i, kSelect3, sizeof kSelect3))
    return false;
  u32 q = i + sizeof kSelect3, idx, kind, vs, vl;
  static const u32 kinds[3] = { 0, 4, 4 };
  for (int k = 0; k < 3; k++)
    if (!refOperand(b, oe, q, idx, kind, vs, vl, q) || kind != kinds[k])
      return false;
  if (q != oe)
    return false;
  next = oe;
  return true;
}
static inline bool hasFullscreenIndexed(const u8 *b, u32 n) {
  u32 slots = 0;
  for (u32 p = 0; p + sizeof kVec3 <= n; p++) {
    if (!sameBytes(b + p, kVec3, sizeof kVec3))
      continue;
    u32 q = p + sizeof kVec3, i1, k1, v1, l1, i2, k2, v2, l2;
    if (selectOperand(b, n, q, q) && refOperand(b, n, q, i1, k1, v1, l1, q) && k1 == 4 && refOperand(b, n, q, i2, k2, v2, l2, q) &&
        k2 == 1)
      slots++;
  }
  return slots == 1;
}

// HUD-only, coding off. Bind each version to the complete tested BMW layout.
// A zero index denotes a named reference. Identical lengths can have different contents.
struct WideLayout {
  const char *version;
  u32 size, hash, index;
};
static const WideLayout kWideLayouts[] = {
  {"ID5_1807-490-1809H Build 29", 223402, 0xf10c4984, 2246},
  {"ID5_1811-490-1827D Build 34", 227882, 0xfaf12a46, 2258},
  {"ID5_1903-490-1837J Build 41", 463887, 0x703328f9, 0},
  {"ID5_1911-490-1922A Build 22", 229260, 0xa8c873da, 2276},
  {"ID5_1911-490-1922L Build 32", 229264, 0xab19fdd0, 2276},
  {"ID5_2003-490-1936A Build 1", 229264, 0x616e049d, 2276},
  {"ID5_2103-520-2051A Build 37", 229404, 0x0325b478, 2289},
  {"ID5_2111-540-2142A Build 28", 229404, 0x0438a266, 2289},
  {"ID5_2403-525-2403A Build 1", 466840, 0x24a5de8d, 0},
  {"NBTEvo_ID5_2403_Release-ID5_2403-525-2403A-Build-1", 466840, 0x24a5de8d, 0},
};
inline const WideLayout *wideLayout(const char *version, u32 n) {
  while (n && (version[n - 1] == '\r' || version[n - 1] == '\n'))
    n--;
  for (const auto &layout : kWideLayouts) {
    u32 len = 0;
    while (layout.version[len])
      len++;
    if (n >= len && (n == len || version[n - len - 1] == ' ') &&
        sameBytes((const u8 *)version + n - len, (const u8 *)layout.version, len))
      return &layout;
  }
  return 0;
}

inline bool matchesWideLayout(const WideLayout *layout, const u8 *b, u32 n) {
  if (!layout || n != layout->size)
    return false;
  u32 h = 2166136261u;
  for (u32 i = 0; i < n; i++)
    h = (h ^ b[i]) * 16777619u;
  return h == layout->hash && (layout->index ? hasFullscreenIndexed(b, n) : hasFullscreenNamed(b, n));
}

// Replace only the preview's negated flag and the width selector's condition.
inline u32 wideCopy(const WideLayout *layout, const u8 *b, u32 n, u8 *out) {
  if (!matchesWideLayout(layout, b, n))
    return 0;
  const u32 idx = layout->index;
  const u8 indexed[] = { 0x1a, 9, 0x0a, 3, 8, (u8)(128 | (idx & 127)), (u8)(idx >> 7), 0x12, 2, 0x20, 0 };
  const u8 *flag = idx ? indexed : kSlotNamed + sizeof kVec3 + 6 + sizeof kSelect3;
  const u32 len = 2 + flag[1];
  const u8 negate[] = { 8, 0, 0x10, 11 };
  const u8 yes[] = { 0x12, 4, 0x0a, 2, 8, 1 };
  Rep r[2];
  unsigned count = 0;
  for (u32 i = sizeof kSelect3; i + len <= n; i++) {
    if (!sameBytes(b + i, flag, len))
      continue;
    if (count >= 2 || (count == 0 ? !sameBytes(b + i - sizeof negate, negate, sizeof negate)
                                  : !sameBytes(b + i - sizeof kSelect3, kSelect3, sizeof kSelect3)))
      return 0;
    r[count++] = { i + 2, len - 2, yes, sizeof yes };
  }
  if (count != 2)
    return 0;
  u32 size = rewrite(b, n, 0, r, count, out);
  // Named operands also shrink three enclosing protobuf length fields.
  return size == n - (idx ? 6 : 45) ? size : 0;
}

// out needs n + 64 bytes. Returns the new size (n + 2 in Build 79), 0 if it is not the expected layout (or already changed).
inline u32 patchCommonRef(const u8 *b, u32 n, u8 *out) {
  u32 slots = 0, ss = 0, se = 0, w = 0, wvs = 0, wvl = 0;
  for (u32 i = 0; i < n;) {  // the file: a list of field-1 messages (the states)
    u32 tag, len;
    if (!varint(b, n, i, tag) || tag != 0x0a || !varint(b, n, i, len) || len > n - i)
      return 0;
    u32 s = i, e = i + len;
    i = e;
    for (u32 p = s; p + sizeof kVec3 <= e; p++) {
      if (!sameBytes(b + p, kVec3, sizeof kVec3))
        continue;
      u32 q = p + sizeof kVec3, i0, k0, v0, l0, i1, k1, v1, l1, i2, k2, v2, l2;
      if (refOperand(b, e, q, i0, k0, v0, l0, q) && k0 == 4 && refOperand(b, e, q, i1, k1, v1, l1, q) && k1 == 4 &&
          refOperand(b, e, q, i2, k2, v2, l2, q) && k2 == 1) {
        slots++;
        ss = s;
        se = e;
        w = i0;
        wvs = v0;
        wvl = l0;
      }
    }
  }
  if (slots != 1)
    return 0;
  u32 panels = 0, pvs = 0, pvl = 0;
  for (u32 p = ss; p + sizeof kVec3 <= se; p++) {
    if (!sameBytes(b + p, kVec3, sizeof kVec3))
      continue;
    u32 q = p + sizeof kVec3, i0, k0, v0, l0, i2, k2, v2, l2;
    if (refOperand(b, se, q, i0, k0, v0, l0, q) && i0 == w && k0 == 4 && q + sizeof kLitZero <= se &&
        sameBytes(b + q, kLitZero, sizeof kLitZero) && refOperand(b, se, q + sizeof kLitZero, i2, k2, v2, l2, q)) {
      panels++;
      pvs = v0;
      pvl = l0;
    }
  }
  if (panels != 1)
    return 0;
  Rep r[2] = { { wvs, wvl, kLit1440, sizeof kLit1440 }, { pvs, pvl, kPanelNew1703, sizeof kPanelNew1703 } };
  u32 m = rewrite(b, n, 0, r, 2, out);
  return m == n - wvl + sizeof kLit1440 - pvl + sizeof kPanelNew1703 ? m : 0;
}

}  // namespace pbw
