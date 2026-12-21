// iniwide.h — the plugin's copies of Connectivity's carplay.ini: the template (/opt/conn/data/carplay/carplay.ini, the same file in
// 006_017_006 and ID5_1703-490; patch) and Connectivity's working copy that CarPlay reads (patchConn, below). No libc. Tested on the Mac
// against the car's files.
//   wide   "Full-screen CarPlay", the size the iPhone renders: the MINI sections (750_480; 711_480 with display resolution 1) 1184 wide,
//          PhysicalWidth=194 (the stock 6.1 px/mm), and the picture drawn 1180 wide (dstw=1180 in the VideoURL), the layout's slot. The iPhone
//          declines 1180 x 480 (car, 2026-11-12: it joins the car's Wi-Fi and never offers CarPlay, also after a re-pair and with 194 mm)
//          but takes 1024, 1152 and 1184 (multiples of 16); 1184 -> 1180 is invisible. A smaller size does not scale up: 1024 x 416
//          (a "Lower resolution" try, car 2026-11-13) showed CarPlay cut off; 1200 x 480 and 1472 x 600 fill the slot whole.
//          BMW (the HMI's common layout, slot 900 of 1440 design units at x 0): the sections 900_540 (10.25" 1440 x 540) and 800_480
//          (8.8" 1280 x 480) become the whole screen, 1440 x 540 / 1280 x 480, with HMI 007_047_001's own values (its carplay.ini sections
//          1440_540 and 1280_480: PhysicalWidth 242 / 208, dstw = Width; both widths are multiples of 16).
//   nudge  knob directions: NudgeSupport=YES in [KnobInput]. libconn_carplay's knob HID (CCarPlayVirtualHID::knobUpdate,
//          CCarPlayServiceCore::getHIDDescriptor_Knob) carries X/Y only when [KnobInput] NudgeSupport is set (0x36- instead of 0x23-byte
//          descriptor, 4- instead of 2-byte report); the stock file has PrimaryInput and BackKeySupport only, so the iPhone never had
//          directions (found on the car's libconn_carplay.so, identical to 006's).
#pragma once

namespace ini {

typedef unsigned char u8;
typedef unsigned u32;

// Stock narrow-only template shared by 1703 Build 79 and 1911 Build 22.
// Fingerprint the complete file (FNV-1a) to exclude custom and native wide profiles.
// With coding off, Connectivity may select the narrow sections even when wide ones exist.
inline bool supportedBmwTemplate(const u8 *b, u32 n, bool allowDual) {
  if (n != 4793 && !(allowDual && n == 6433))
    return false;
  u32 h = 2166136261u;
  for (u32 i = 0; i < n; i++)
    h = (h ^ b[i]) * 16777619u;
  return h == (n == 4793 ? 0x1a9d8ab2u : 0x6f11683bu);
}

inline bool startsWith(const u8 *l, u32 n, const char *w) {
  u32 k = 0;
  while (w[k] && k < n && l[k] == (u8)w[k])
    k++;
  return !w[k];
}
inline void put(u8 *o, u32 &m, const char *s) {
  for (u32 k = 0; s[k]; k++)
    o[m++] = (u8)s[k];
}

// The full-screen values for a [Screen] section by the width it has: Width, PhysicalWidth, dstw.
struct Wide {
  const char *w, *pw, *dstw;
};
const Wide kWideMini = { "Width=1184", "PhysicalWidth=194", "dstw=1180" };  // 750_480 / 711_480
const Wide kWide1440 = { "Width=1440", "PhysicalWidth=242", "dstw=1440" };  // 900_540, BMW 10.25"
const Wide kWide1280 = { "Width=1280", "PhysicalWidth=208", "dstw=1280" };  // 800_480, BMW 8.8"
const Wide kWide800 = { "Width=800", "PhysicalWidth=131", "dstw=800" };      // 800_480 on a 6.5" 800 x 480 screen: already all of it
// test switch mini_full_width: the MINI's whole 1280 x 480 screen (with pbw::patchFixed's full slot at x 0) in place of 1184 / 1180
inline bool &miniFull() {
  static bool f = false;
  return f;
}
inline const Wide &miniWide() { return miniFull() ? kWide1280 : kWideMini; }
// The number after "key=" in the line l[0..n) (0 if none)
inline u32 numAfter(const u8 *l, u32 n, u32 k) {
  u32 v = 0;
  while (k < n && l[k] == ' ')
    k++;
  for (; k < n && l[k] >= '0' && l[k] <= '9' && v < 100000; k++)
    v = v * 10 + (u32)(l[k] - '0');
  return v;
}
// Width and Height of the [Screen] section whose lines start at b[i] (0 = not there)
inline void sectionSize(const u8 *b, u32 n, u32 i, u32 &w, u32 &h) {
  w = h = 0;
  while (i < n) {
    u32 e = i;
    while (e < n && b[e] != '\n')
      e++;
    u32 len = e > i && b[e - 1] == '\r' ? e - i - 1 : e - i;
    if (startsWith(b + i, len, "["))
      break;
    if (!w && startsWith(b + i, len, "Width="))
      w = numAfter(b + i, len, 6);
    if (!h && startsWith(b + i, len, "Height="))
      h = numAfter(b + i, len, 7);
    i = e + 1;
  }
}
// Accept one positive decimal per key. URL values end at the next query parameter.
inline bool screenNumber(const u8 *l, u32 n, u32 k, u32 &value, bool url = false) {
  if (value || k == n || l[k] < '1' || l[k] > '9')
    return false;
  while (k < n && l[k] >= '0' && l[k] <= '9') {
    if (value > 999)
      return false;
    value = value * 10 + (l[k++] - '0');
  }
  return k == n || (url && l[k] == '&');
}
// The HUD-only BMW override changes widths only. Reject a stale or incomplete working profile
// rather than combining one display's width with another display's height.
inline bool matchesBmwScreen(const u8 *b, u32 n, u32 display) {
  bool screen = false, found = false, video = false;
  u32 w = 0, h = 0, dw = 0, dh = 0, physical = 0;
  for (u32 i = 0; i < n;) {
    u32 e = i;
    while (e < n && b[e] != '\n')
      e++;
    const u8 *l = b + i;
    u32 len = e - i;
    if (len && l[len - 1] == '\r')
      len--;
    if (startsWith(l, len, "[")) {
      screen = startsWith(l, len, "[Screen]");
      if (screen && (found || len != 8))
        return false;
      found |= screen;
    } else if (screen && startsWith(l, len, "Width=")) {
      if (!screenNumber(l, len, 6, w))
        return false;
    } else if (screen && startsWith(l, len, "Height=")) {
      if (!screenNumber(l, len, 7, h))
        return false;
    } else if (screen && startsWith(l, len, "PhysicalWidth=")) {
      if (!screenNumber(l, len, 14, physical))
        return false;
    } else if (screen && startsWith(l, len, "VideoURL=")) {
      if (video)
        return false;
      video = true;
      for (u32 k = 9; k < len; ++k) {
        if (l[k - 1] != '?' && l[k - 1] != '&')
          continue;
        if (startsWith(l + k, len - k, "dstw=")) {
          if (!screenNumber(l, len, k + 5, dw, true))
            return false;
        } else if (startsWith(l + k, len - k, "dsth=")) {
          if (!screenNumber(l, len, k + 5, dh, true))
            return false;
        }
      }
    }
    i = e + 1;
  }
  return physical && dw == w && dh == h &&
         ((display == 1280 && h == 480 && (w == 800 || w == 1280)) ||
          (display == 1440 && h == 540 && (w == 900 || w == 1440)));
}
// The full-screen values for Connectivity's [Screen] w x h. brand: the layout the HMI draws CarPlay in.
//   1 (BMW, the HMI's common layout): its slot is the whole screen at x 0, whatever section Connectivity picked, so the size is the
//     screen's: the display's own width when the head unit gives it (dispW: CID_DISPLAY_RES, what start_screen.sh sets the QNX
//     screen up with: 1440 x 540, 1280 x 480, 800 x 480), else by the section's height, 540 -> 1440 x 540, otherwise 1280 x 480.
//   0 (MINI layout): the 1180 slot at x 49, 1184 for the iPhone.
//   -1 (not known): by the section, as Connectivity picks it by its own brand coding: 900 -> 1440, 800 -> 1280, others the MINI's.
inline const Wide &wideOf(u32 w, u32 h, int brand, u32 dispW = 0) {
  if (brand == 1 && (dispW == 1440 || dispW == 1280 || dispW == 800))
    return dispW == 1440 ? kWide1440 : dispW == 1280 ? kWide1280 : kWide800;
  if (brand == 1)
    return h >= 540 ? kWide1440 : kWide1280;
  if (brand == 0)
    return miniWide();
  return w == 900 || w == 1440 ? kWide1440 : w == 800 || w == 1280 ? kWide1280 : miniWide();
}
// Which brand Connectivity picked its [Screen] for (it chooses the section by its own brand coding: MINI 750_480 / 711_480, BMW
// 800_480 / 900_540; the plugin's own copies have 1184, 1280, 1440): 1 BMW, 0 MINI, -1 unknown or no [Screen].
inline int screenBrand(const u8 *b, u32 n) {
  for (u32 i = 0; i < n;) {
    u32 e = i;
    while (e < n && b[e] != '\n')
      e++;
    u32 len = e > i && b[e - 1] == '\r' ? e - i - 1 : e - i;
    if (startsWith(b + i, len, "[Screen]")) {
      u32 w, h;
      sectionSize(b, n, e + 1, w, h);
      return w == 900 || w == 800 || w == 1440 || w == 1280 ? 1 : w == 750 || w == 711 || w == 1184 ? 0 : -1;
    }
    i = e + 1;
  }
  return -1;
}

// b[0..n) -> o (needs n + 64 bytes). Returns the length written, or 0 if an asked change has no place in this file (wide: exactly the
// 6 lines of the two sections; nudge: one [KnobInput] section). bmw: the BMW sections (900_540, 800_480) instead of the MINI ones.
inline u32 patch(const u8 *b, u32 n, u8 *o, bool wide, bool nudge, bool bmw = false) {
  bool sec = false, knob = false, nudged = false;
  const Wide *v = &miniWide();
  u32 m = 0, hits = 0, knobs = 0;
  for (u32 i = 0; i < n;) {
    u32 e = i;
    while (e < n && b[e] != '\n')
      e++;
    const u8 *l = b + i;
    u32 len = e - i;
    const char *rep = 0;
    bool skip = false;
    if (startsWith(l, len, "Option: ")) {
      sec = bmw ? startsWith(l, len, "Option: 900_540") || startsWith(l, len, "Option: 800_480")
                : startsWith(l, len, "Option: 750_480") || startsWith(l, len, "Option: 711_480");
      v = !bmw ? &miniWide() : startsWith(l, len, "Option: 900_540") ? &kWide1440 : &kWide1280;
    } else if (wide && sec && startsWith(l, len, "Width="))
      rep = v->w;
    else if (wide && sec && startsWith(l, len, "PhysicalWidth="))
      rep = v->pw;
    if (startsWith(l, len, "["))
      knob = startsWith(l, len, "[KnobInput]");
    if (nudge && knob && startsWith(l, len, "NudgeSupport="))
      skip = true;  // replaced by our line below
    if (rep) {
      put(o, m, rep);
      hits++;
    } else if (skip) {
    } else if (wide && sec && startsWith(l, len, "VideoURL=")) {  // ...&dstw=750&... -> dstw=1180
      for (u32 k = 0; k < len;) {
        if (startsWith(l + k, len - k, "dstw=")) {
          put(o, m, v->dstw);
          k += 5;
          while (k < len && l[k] >= '0' && l[k] <= '9')
            k++;
          hits++;
        } else
          o[m++] = l[k++];
      }
    } else {
      for (u32 k = 0; k < len; k++)
        o[m++] = l[k];
    }
    if (skip) {
      i = e + 1;
      continue;
    }
    if (e < n)
      o[m++] = '\n';
    if (nudge && startsWith(l, len, "[KnobInput]")) {
      put(o, m, "NudgeSupport=YES\n");
      knobs++;
      nudged = true;
    }
    i = e + 1;
  }
  if (wide && hits != 6)
    return 0;
  if (nudge && (!nudged || knobs != 1))
    return 0;
  return m;
}
// "Full-screen CarPlay" only (kept for the Mac test and older callers)
inline u32 widen(const u8 *b, u32 n, u8 *o) {
  return patch(b, n, o, true, false);
}

// Connectivity's working copy, /var/opt/conn/carplay/carplay.ini: what CarPlay actually reads (CCarplayServiceMgr::start parses it
// once, when Connectivity starts). Connectivity writes it from the template above only when coded values change ("Dipo: no values
// have changed in carplay.ini"), so in the car the template's changes never got there (2026-11-12, HMI ID5_1703-490). It has the
// chosen options only: one [Screen] section, [KnobInput], no touchpad on the MINI. Changes:
//   wide   [Screen] Width=1184, PhysicalWidth=194, dstw=1180 (as above; with 1180 the iPhone stays at "connecting"); on a BMW (the
//          HMI's common layout: the whole screen at x 0) the display's own size (CID_DISPLAY_RES), else by the section's height,
//          540 -> 1440, 480 -> 1280, whichever section Connectivity picked (wideOf). The plugin writes this when the HMI starts, before the iPhone's first
//          connection: a [Screen] written by hand before a reboot never reaches the iPhone. For size tries, scr (the test switch
//          screen_size) replaces Width, Height, PhysicalWidth, PhysicalHeight.
//   nudge  [KnobInput] NudgeSupport=YES
//   pad    a [TouchPadInput] section (an existing one is replaced), given by the caller (kConnPad): the template's touch_pad option
//          with the HMI's own range (0..511, what Connectivity's setTouchPadEvt gets; 4096 made every slide an eighth of the pad) and
//          PrimaryInput=YES (readConfig: primaryInputDevice 2 = touchpad, after the knob's 3; with the knob primary the iPhone ignored
//          the touchpad). WidthMM/HeightMM set how far the iPhone moves per slide (car: 50 and 100 mm slow, 250 mm faster).
//   ts     "Enable rotation as zoom": a [TouchScreen] section (kConnTouch) when the file has none, without PrimaryInput (readConfig:
//          primaryInputDevice 1 only with PrimaryInput=YES; the touchpad or the knob stay the primary input). Connectivity then creates
//          CarPlay's touchscreen HID (getHIDDescriptor_Touch: X 0..[Screen] Width, Y 0..Height) for libcppinch.so's pinches. A file
//          that has one (a car with a touchscreen) keeps it.
const char kConnPad[] = "[TouchPadInput]\nName=TouchPadInput\nPrimaryInput=YES\nWidth=511\nHeight=511\nWidthMM=%u\nHeightMM=%u\n";
const char kConnTouch[] = "[TouchScreen]\nName=TouchScreen\n";
// b[0..n) -> o (needs n + 512 bytes; pad at most 200 bytes, 0 = no touchpad). Returns the length written, or 0 if an asked change has
// no place in this file.
// scr (with wide): whole lines that replace [Screen] Width=, Height=, PhysicalWidth=, PhysicalHeight= (0 = as above)
// wout (with wide): the full-screen Width line used (kWideMini / kWide1440 / kWide1280).
// brand: the HMI's layout (wideOf): 1 BMW, 0 MINI, -1 by the section's width; dispW: the display's width (0 = not known).
inline u32 patchConn(const u8 *b, u32 n, u8 *o, bool wide, bool nudge, const char *pad, bool ts = false, const char *const *scr = 0,
                     const char **wout = 0, int brand = -1, u32 dispW = 0) {
  bool screen = false, knob = false, tpad = false, hasTs = false;
  const Wide *v = &miniWide();
  u32 m = 0, hits = 0, knobs = 0;
  for (u32 i = 0; i < n;) {
    u32 e = i;
    while (e < n && b[e] != '\n')
      e++;
    const u8 *l = b + i;
    u32 len = e - i;
    const char *rep = 0;
    bool skip = false;
    if (startsWith(l, len, "[")) {
      screen = startsWith(l, len, "[Screen]");
      if (screen) {
        u32 sw, sh;
        sectionSize(b, n, e + 1, sw, sh);
        v = &wideOf(sw, sh, brand, dispW);
        if (wide && wout)
          *wout = v->w;
      }
      knob = startsWith(l, len, "[KnobInput]");
      tpad = startsWith(l, len, "[TouchPadInput]");
      if (startsWith(l, len, "[TouchScreen]"))
        hasTs = true;
    }
    if (pad && tpad)
      skip = true;  // the old touchpad section: ours goes at the end
    else if (nudge && knob && startsWith(l, len, "NudgeSupport="))
      skip = true;
    else if (wide && screen && startsWith(l, len, "Width="))
      rep = scr && scr[0] ? scr[0] : v->w;
    else if (wide && screen && scr && scr[1] && startsWith(l, len, "Height=")) {
      put(o, m, scr[1]);
      o[m++] = '\n';
      i = e + 1;
      continue;
    } else if (wide && screen && startsWith(l, len, "PhysicalWidth="))
      rep = scr && scr[2] ? scr[2] : v->pw;
    else if (wide && screen && scr && scr[3] && startsWith(l, len, "PhysicalHeight=")) {
      put(o, m, scr[3]);
      o[m++] = '\n';
      i = e + 1;
      continue;
    }
    if (skip) {
      i = e + 1;
      continue;
    }
    if (rep) {
      put(o, m, rep);
      hits++;
    } else if (wide && screen && startsWith(l, len, "VideoURL=")) {
      for (u32 k = 0; k < len;) {
        if (startsWith(l + k, len - k, "dstw=")) {
          put(o, m, v->dstw);
          k += 5;
          while (k < len && l[k] >= '0' && l[k] <= '9')
            k++;
          hits++;
        } else
          o[m++] = l[k++];
      }
    } else
      for (u32 k = 0; k < len; k++)
        o[m++] = l[k];
    if (e < n)
      o[m++] = '\n';
    if (nudge && startsWith(l, len, "[KnobInput]")) {
      put(o, m, "NudgeSupport=YES\n");
      knobs++;
    }
    i = e + 1;
  }
  if (wide && hits != 3)
    return 0;
  if (nudge && knobs != 1)
    return 0;
  if (ts && !hasTs) {
    if (m && o[m - 1] != '\n')
      o[m++] = '\n';
    put(o, m, kConnTouch);
  }
  if (pad) {
    if (m && o[m - 1] != '\n')
      o[m++] = '\n';
    put(o, m, pad);
  }
  return m;
}

}  // namespace ini
