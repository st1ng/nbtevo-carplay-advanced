// libCarPlayMenu.so — native backend of the "CarPlay Advanced Settings" menu plugin (iDrive 5/6, HMI 006_017_006 and ID5_1703-490 Build 139).
// A native HMI plugin app, like libActiveSeating.so / libSecurityMenu.so.
//   pluginAppInfo = { u16 1, u16 0, name, vendor, u32 rhmiVersion 1, create, destroy }
//   create(IDispatcher&, const char* name, const Bundle& params, const Bundle& config) -> IPluginApp*
//   builds a bmw::PluginApp with the framework's constructor and gives it a copy of the vtable with onInit replaced,
//   to register the menu handlers (CarPlayMenu.xml). The entry button and the submenu come from the DescFile.
//   ABI mapped by the NBT-AAD project (github.com/Sq00ky/Supra-iDrive6-Android-Auto).
//
// Menu (CarPlayMenu.xml; raAction / raBoolModel; texts in texts.py):
//   CarPlay Advanced Settings
//     5 / 12   Full-screen CarPlay          MINI layout with a 1180 px CarPlay slot (pbwpatch.h), ln -sP, and the reads of the
//                                           CARPLAY_FULLSCREEN flag in CCarPlayActivity forced on (kFsCode): no coding needed
//                                           (BMW: the HMI's common layout, the whole screen; brandMini)
//     8 / 19   CarPlay directions in HUD    CarPlay maneuver (librghook) drawn on the cluster's HUDTerminal over MOST (hud.h)
//                                           (on an Ethernet KOMBI, G-series / J29: sent by librghook-kombi.so itself, src/rgkombi.cpp)
//     HUD effects
//       84 / 85  Fill toward the turn       hud_fill (hud.h): the maneuver fills with the effect colour over the last 300 m
//       88 / 89  Blink near the turn        hud_blink: it blinks route colour <-> effect colour in the last fifth
//       Effect colour (radios on Turn arrows) 96-98 / 99-101: Automatic / Grey / Black = hud_colour 5 / 3 / 9 (docs/HUD_COLOURS.md)
//       108 / 109 HUD debug log
//     120 > Car and HUD type (main menu, 1.4.2) 124-128 / 129-133: Automatic / BMW 6WA cluster / BMW 6WB cluster / BMW 6WB cluster + HUD /
//                                           MINI = hud_car auto / 6wa / 6wb / 6wb_hud / mini (1.4.0; hud.h readCar: the layout, the
//                                           picture box and the windscreen-HUD copies chosen instead of detected)
//     144        Restart CarPlay            1.4.3 (1.4.1 / 1.4.2: Restart head unit, a reboot): main menu, under Car and HUD type (1.4.4), both menus;
//                                           NBT-AAD's process restart aimed at CarPlay (cprestart.h): mm-ipod stopped, Connectivity starts
//                                           a fresh CarPlay session
//     iDrive control
//       6 / 17   Enable knob tilts          carplay_tilt patch (src/tilt_006.json) in the HMI's memory
//       Touchpad
//         7 / 18   Enable touchpad          CarPlay's own touchpad (Connectivity's carplay.ini) + the hook on CCarPlayActivity::
//                                           handleTouchInput that the three below need; one finger goes to CarPlay's touchpad
//         46 / 47  Tap touchpad as click    a short one-finger tap = knob press (CarPlay's touchpad has no select)
//         Touchpad sensitivity              52-54 / 55-57: Low / Medium / High = touchpad_mm 100 / 175 / 250 (how far a slide moves)
//         30 / 32  Two fingers tap to back  a short two-finger tap = back, two-finger slides = tilts
//       61 / 62  Enable rotation as zoom    knob rotation = a pinch on a hidden two-finger CarPlay touchscreen (libcppinch.so, pinch.c)
//     9        Restart to apply             restart.sh: makes the links again and restarts the HMI and the CarPlay drivers / Connectivity
// Test switches without a menu row (files in kCfgDir): media_gestures (two fingers: volume over MOST, hud.h, and track, iAP2PlaybackControl;
// only with "Enable touchpad" and without "Two fingers"), touchpad_tilts (one finger = tilts every kStep, as before 2026-11-12),
// alt_screen (Connectivity with libcppinch.so for its CarPlay alternate-screen probe, src/altscreen.h; read at the HMI's start).
// The options are stored in kCfgDir (they survive an HMI restart). Addresses: per HmiMain3D build (kBuilds); every word is checked before
// it is written, so another HMI version only logs the error and changes nothing.
extern "C" {
void *malloc(__SIZE_TYPE__);
void free(void *);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);
int open(const char *, int, ...);
long write(int, const void *, unsigned long);
int close(int);
int unlink(const char *);
int mkdir(const char *, unsigned);
void *mmap(void *, unsigned long, int, int, int, long);
int munmap(void *, unsigned long);
int msync(void *, unsigned long, int);
int mprotect(void *, unsigned long, int);
int getpid(void);
int kill(int, int);
int snprintf(char *, unsigned long, const char *, ...);
long read(int, void *, unsigned long);
int pathmgr_symlink(const char *path, const char *symlink);
int pathmgr_unlink(const char *path);
int chmod(const char *, unsigned);
int spawnl(int, const char *, const char *, ...);
char *getenv(const char *);
long readlink(const char *, char *, unsigned long);
long lseek(int, long, int);
int rename(const char *, const char *);
}
#define O_WRONLY 1
#define O_CREAT  0x100
#define O_APPEND 8
#define O_TRUNC  0x200

inline void *operator new(__SIZE_TYPE__, void *p) {
  return p;
}  // placement new
// clang calls these EABI helpers for memsets of aligned blocks; QNX libc.so.3 does not export them (the HMI refuses the plugin:
// "Unresolved symbols"). Local to the plugin.
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memclr8(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memclr4(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memclr(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memcpy8(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memcpy4(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
extern "C" __attribute__((visibility("hidden"))) void __aeabi_memcpy(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}

namespace bmw {
class IDispatcher;
class Bundle;
class Parcel;
template <typename T>
class BasicString {
public:
  BasicString(const T *s);
  ~BasicString();
  T *m_data;
};
enum RHMIInterfaceVersion {
  RHMI_INTERFACE_VERSION_1 = 1
};
// Delegate<bool, const Parcel&, void, void, void> -> the addHandler handler (object + stub)
template <typename R, typename A1, typename A2, typename A3, typename A4>
struct Delegate {
  void *object;
  R (*stub)(void *, A1);
};
typedef Delegate<bool, const Parcel &, void, void, void> ActionDelegate;
class PluginApp {
public:
  PluginApp(IDispatcher &disp, BasicString<char> name, unsigned major, unsigned minor, RHMIInterfaceVersion rhmi,
            const Bundle &params, const Bundle &config);              // _ZN3bmw9PluginAppC1E...
  void addHandler(unsigned actionId, const ActionDelegate &handler);  // _ZN3bmw9PluginApp10addHandlerEjRK...
  void updateModel(unsigned modelId, bool value);                     // _ZN3bmw9PluginApp11updateModelEjb
  void triggerEvent(unsigned eventId);                                // _ZN3bmw9PluginApp12triggerEventEj
  void setProperty(unsigned componentId, unsigned propertyId, const Parcel &value);  // _ZN3bmw9PluginApp11setPropertyEjjRKNS_6ParcelE
  bool onInit();                                                      // _ZN3bmw9PluginApp6onInitEv (base)
  unsigned char m_storage[0x200];
};
// A value for setProperty (libCoreFramework). 20 bytes on HMI 1703 (data, size, capacity, an allocator word, position: Parcel(bool)
// and Parcel() clear the four words and take the allocator, ~Parcel frees the data); kept larger here. Only the D2 destructor is
// exported (the same code as D1 for a class without virtual bases), so both are named directly.
struct ParcelBox {
  unsigned words[16];
};
}  // namespace bmw
extern "C++" void bmwParcelBool(bmw::ParcelBox *p, bool v) __asm__("_ZN3bmw6ParcelC1Eb");
extern "C++" void bmwParcelFree(bmw::ParcelBox *p) __asm__("_ZN3bmw6ParcelD2Ev");

namespace {

typedef unsigned u32;
typedef unsigned short u16;
typedef unsigned char u8;

const char *const kLog = "/dev/shmem/carplaymenu.log";
// "Enable fullscreen": the MINI iDrive 5 layout with the wide CarPlay slot (pbwpatch.h), written to kCfgDir and linked over the original
// with a path-manager link (ln -sP). The HMI reads the layouts when it starts: applies at the next HMI start.
// The HMI reads /opt/hmi/data/ro/... (-ro=, starter.cfg) and /opt/hmi/data is a launcher link to the ID5 folder: boot.sh links both
// paths, and so does the plugin. Both links are removed before the original is read (with only one, it read its own copy, did not
// recognise it and deleted it: fullscreen worked every other start).
const char *const kSsmPaths[2] = { "/opt/hmi/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw",
                                   "/opt/hmi/ID5/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw" };
const char *const kSsmFs = "/var/opt/hmi/data/rw/carplaymenu/Spec_State_Merged.pbw";
// BMW (and BMW i, Rolls-Royce): their brand packages have no CarPlay state for iDrive 5, the HMI's common layout has it (pbwpatch.h,
// "BMW"). Its patched copy has a name of its own, so boot.sh links each file over its own two paths.
const char *const kSsmCommonPaths[2] = { "/opt/hmi/data/ro/common/widget/generated/Spec_State_Merged.pbw",
                                         "/opt/hmi/ID5/data/ro/common/widget/generated/Spec_State_Merged.pbw" };
const char *const kSsmCommonFs = "/var/opt/hmi/data/rw/carplaymenu/Spec_State_Merged-common.pbw";
const char *const kCfgDir = "/var/opt/hmi/data/rw/carplaymenu";  // one file per option, present = on
const char *const kRestart = "/dev/shmem/carplaymenu-restart";   // restart request (when restart.sh cannot run)

void logLine(const char *s) {
  int n = 0;
  while (s[n] && n < 240)
    n++;
  int fd = open(kLog, O_WRONLY | O_CREAT | O_APPEND, 0666);
  if (fd >= 0) {
    long w = write(fd, s, n);
    (void)w;
    w = write(fd, "\n", 1);
    (void)w;
    close(fd);
  }
}

bool flagGet(const char *path) {
  int fd = open(path, 0);
  if (fd < 0)
    return false;
  close(fd);
  return true;
}
// Switch debug_log: the per-event lines (touchpad gestures, knob directions, HUD calls) only with it. Read once, on first use; also
// on the disk, as boot.sh's wrappers do, in case /var is not linked yet.
bool debugLog() {
  static int on = -1;
  if (on < 0)
    on = flagGet("/var/opt/hmi/data/rw/carplaymenu/debug_log") || flagGet("/fs/sda1/opt/hmi/data/ID5/carplaymenu/debug_log");
  return on;
}
void dlogLine(const char *s) {  // logLine with debug_log only
  if (debugLog())
    logLine(s);
}
void flagSet(const char *path, bool on) {
  if (on) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
      long w = write(fd, "1", 1);
      (void)w;
      close(fd);
    }
  } else {
    unlink(path);
  }
}

// ---- options -----------------------------------------------------------------------------------------------------------------------
struct Option {
  const char *file;
  unsigned action, model;
  const char *label;
  bool on;
};
// The files and ids of earlier versions stay (an update keeps what was on; loadOptions converts the old menu).
enum {
  OPT_FS,
  OPT_KNOB,
  OPT_PAD,
  OPT_TAP,
  OPT_TWO,
  OPT_ZOOM,
  OPT_HUD,
  OPT_FILL,
  OPT_BLINK,
  OPT_HUDDBG,
  OPT_HUDVIDEO,
  OPT_ZREV,
  OPT_CLMAP,
  OPT_ZCMD,
  OPT_CARD,
  OPT_BLACK,
  OPT_CCF,
  OPT_FPS,
  OPT_EAG,
  OPT_GUIDED,
  OPT_CLCARD,
  OPT_ROUND,
  OPT_HW,
  OPT_N
};
Option g_options[OPT_N] = {
  { "fullscreen", 5, 12, "Full-screen CarPlay", false },
  { "remap_knob", 6, 17, "Enable knob tilts", false },
  { "remap_touchpad", 7, 18, "Enable touchpad", false },
  { "tap_click", 46, 47, "Tap touchpad as click", false },
  { "two_finger", 30, 32, "Two fingers tap to back", false },
  { "knob_zoom", 61, 62, "Enable rotation as zoom", false },
  // 2.0: no row of its own (action and model 0): the display modes set it (modeSet: on while a display is not Off)
  { "hud_guidance", 0, 0, "CarPlay directions in the HUD", false },
  { "hud_fill", 84, 85, "Fill toward the turn", false },
  { "hud_blink", 88, 89, "Blink near the turn", false },
  { "hud_debug", 108, 109, "HUD debug log", false },  // hud.h checks the file every 5 s: in the HMI and in mm-ipod (HUD-only)
  // 1.6.0: the HUD video (hudvideo.h in libcppip.so, started by the alt-screen probe): its own switch files, see hudVideoSet
  { "hud_video", 0, 0, "CarPlay map in HUD", false },  // 2.0: set by the modes (Map on the HUD page), as the three below
  { "zoom_reverse", 250, 251, "Reverse zoom direction", false },  // pinch.c reads it (cached_flag): applies after restart
  // 1.6.0: the same player and files as "CarPlay map in HUD", hud_video's display 1 = the G30 / Supra cluster's picture-in-picture
  // through clusterhud's someip-pip back end (800 x 480); the two rows are exclusive (mapTicks)
  { "hud_video", 0, 0, "CarPlay map in cluster", false },
  // Tester options: "Enable rotation as zoom" sends CarPlay's changeMapZoomLevel for the main screen's map (altscreen.h, pinch.c);
  // this goes back to the hidden two-finger pinch of up to 1.6.0-beta.2 (pinch.c reads it every second)
  { "zoom_pinch", 258, 259, "Rotation zoom by pinch (old)", false },
  // 1.6.0: "native guidance": the same player and files as "CarPlay map in HUD", but the iPhone is asked for its own turn card
  // (alt_screen_url by urlFor: kCardUrl or kGuideUrl, "Guidance settings") instead of the map; the three rows are exclusive (mapTicks)
  { "hud_video", 0, 0, "CarPlay guidance in HUD", false },
  // HUD settings: the alternate display asked for the dark appearance, always (altscreen.h as_black, after each showUI)
  { "hud_black", 266, 267, "Force HUD black", false },
  // Tester options: the Check Control filter's three HMI hooks (installCcHook), off by default since reboots and map lag on the drive after
  // they went in (2026-12-11, cause not known yet); read at start
  { "cc_filter_on", 604, 605, "Check Control filter", false },
  // Tester options: the HUD / cluster video player stamps a picture number 1-100 (hudvideo.h stamp); read when the player starts
  { "hud_video_fps", 640, 641, "FPS counter", false },
  { "hud_video_eager", 655, 656, "Picture when free", false },
  // 2.0.0-beta.7: the map player lets the area go while the iPhone guides no route (pipplayer.cpp chsGuiding); read every second
  { "hud_video_guided", 732, 733, "Map only while guiding", false },
  // 2.0.0-beta.9: "Guidance in cluster": native guidance as "Guidance in HUD" (the same URLs and Guidance settings), drawn in the
  // cluster's map area (hud_video's display 1, as "Map in cluster"; on the MINI digital cluster its junction view); hud_map_mode 3
  { "hud_video", 0, 0, "CarPlay guidance in cluster", false },
  // 2.0.0-beta.14: the map player makes the four corners of a map picture transparent (pipplayer.cpp, hud_map_round); read every 16 pictures
  { "hud_map_round", 757, 758, "Round map corners", false },
  // 2.0.0-beta.15: Tester options: hud_video_hw, the map video decoded by the unit's own hardware (a second context of the factory
  // mm-renderer, NBT-AAD's path; pipdecoder.h) instead of OpenH264; hudvideo.h falls back to OpenH264 when it fails. Read when the
  // player starts
  { "hud_video_hw", 765, 766, "Hardware video decoding", false },
};
const unsigned kActRestart = 9;
bool g_media, g_padTilts;  // test switches media_gestures, touchpad_tilts
bool g_altScreen;          // test switch alt_screen: libcppinch.so's CarPlay alternate-screen probe (altscreen.h)

// "Touchpad sensitivity": radio buttons for the touchpad's size in Connectivity's carplay.ini (touchpad_mm, iniwide.h kConnPad); the
// iPhone moves further per slide on a bigger pad (car 2026-11-12: 50 and 100 mm slow, 250 mm good).
struct Level {
  unsigned action, model;
  u32 mm;
  const char *label;
};
const Level kSens[3] = { { 52, 55, 100, "Low" }, { 53, 56, 175, "Medium" }, { 54, 57, 250, "High" } };  // High = the car's 250
const char *const kPadMm = "/var/opt/hmi/data/rw/carplaymenu/touchpad_mm";
u32 flagNum(const char *path, u32 def, u32 lo, u32 hi);
u32 padMm() {
  return flagNum(kPadMm, 250, 10, 1000);
}
int sensLevel(u32 mm) {
  return mm < 138 ? 0 : mm < 213 ? 1 : 2;
}  // a hand-written value shows as the nearest level

// "HUD effects > Effect colour": radio buttons for hud_colour, the fill / blink colour index (hud.h). What each index looks like on
// every cluster, day and night: docs/HUD_COLOURS.md. Black 9 (1.5.2) replaced White 4, the route's own index, which never showed;
// a hud_colour of 4 left from before counts as Black (here and in hud.h).
struct Colour {
  unsigned action, model;
  u32 index;
  const char *label;
  int pad;
};
// 2026-12-11: radio buttons on "Turn arrows" (no page of their own); 5 is "Automatic" (the unit's own effect colour through clusterhud,
// was "Orange"), Grey goes as clusterhud's context tone (rgchs.c). The values and the file stay, so cars keep their choice.
const Colour kColours[3] = { { 96, 99, 5, "Automatic", 0 }, { 97, 100, 3, "Grey", 0 }, { 98, 101, 9, "Black", 0 } };
const char *const kHudColour = "/var/opt/hmi/data/rw/carplaymenu/hud_colour";
int colourLevel() {
  u32 c = flagNum(kHudColour, 5, 0, 31);
  if (c == 4)
    c = 9;  // White before 1.5.2
  for (int k = 0; k < 3; k++)
    if (kColours[k].index == c)
      return k;
  return -1;
}

// "Car and HUD type" (1.4.0; in the main menu since 1.4.2): radio buttons for hud_car, which hud.h reads when it starts (readCar). The words and
// what each sets are in hud.h; Automatic keeps the detection.
struct CarType {
  unsigned action, model;
  const char *word, *label;
};
// 1.5.0 (issue #1, BMW F06 with a 6WB and a windscreen HUD: "HUD only or 6WB only?"): "BMW 6WB, HUD only" draws on 82/02 alone
const int kCarN = 6;
const CarType kCars[kCarN] = { { 124, 129, "auto", "Automatic" },
                               { 125, 130, "6wa", "BMW 6WA cluster" },
                               { 126, 131, "6wb", "BMW 6WB cluster" },
                               { 127, 132, "6wb_hud", "BMW 6WB cluster + HUD" },
                               { 147, 148, "hud_only", "BMW 6WB, HUD only" },
                               { 128, 133, "mini", "MINI" } };
const char *const kHudCar = "/var/opt/hmi/data/rw/carplaymenu/hud_car";
// the radio button for the word in hud_car (no file or a word it does not know: Automatic)
int carLevel() {
  char w[16] = { 0 };
  int fd = open(kHudCar, 0);
  if (fd < 0)
    return 0;
  long n = read(fd, w, sizeof w - 1);
  close(fd);
  if (n < 0)
    n = 0;
  w[n] = 0;
  for (long i = 0; i < n; i++) {
    if (w[i] >= 'A' && w[i] <= 'Z')
      w[i] = (char)(w[i] - 'A' + 'a');
    if (w[i] == '-')
      w[i] = '_';
    if (w[i] == '\n' || w[i] == '\r' || w[i] == ' ')
      w[i] = 0;
  }
  for (int k = kCarN - 1; k > 0; k--) {
    const char *a = w, *b = kCars[k].word;
    while (*b && *a == *b)
      a++, b++;
    if (!*b && !*a)
      return k;
  }
  return 0;
}

void optPath(int i, char *buf, unsigned cap) {
  snprintf(buf, cap, "%s/%s", kCfgDir, g_options[i].file);
}
void coloursAllOnce();
void loadOptions() {
  char p[128];
  for (int i = 0; i < OPT_N; i++) {
    optPath(i, p, sizeof p);
    g_options[i].on = flagGet(p);
  }
  snprintf(p, sizeof p, "%s/media_gestures", kCfgDir);
  g_media = flagGet(p);
  snprintf(p, sizeof p, "%s/touchpad_tilts", kCfgDir);
  g_padTilts = flagGet(p);
  snprintf(p, sizeof p, "%s/alt_screen", kCfgDir);
  g_altScreen = flagGet(p);
  // The menu of 2026-11-12 ("iDrive control"): every touchpad gesture needs "Enable touchpad", and a tap selects only with "Tap
  // touchpad as click". Switches from the menu before that keep doing what they did: once, on the first start with this plugin.
  snprintf(p, sizeof p, "%s/menu_v2", kCfgDir);
  if (!flagGet(p)) {
    mkdir(kCfgDir, 0777);
    char q[128];
    if ((g_options[OPT_TWO].on || g_media) && !g_options[OPT_PAD].on) {
      g_options[OPT_PAD].on = true;
      optPath(OPT_PAD, q, sizeof q);
      flagSet(q, true);
    }
    if (g_options[OPT_PAD].on) {
      g_options[OPT_TAP].on = true;
      optPath(OPT_TAP, q, sizeof q);
      flagSet(q, true);
    }
    flagSet(p, true);
    logLine("CarPlayMenu: switches of the old menu carried over (Enable touchpad / Tap touchpad as click)");
  }
  coloursAllOnce();
  unlink(kRestart);
}

// ---- code patches in HmiMain3D ----------------------------------------------------------------------------------------------------
// The executable's text cannot be made writable: the page is replaced by a private anonymous copy.
// The words are written into the temporary copy before the swap, so the page is without code only during the mmap+memcpy.
struct Word {
  u32 addr, orig, neu;
};
// kTilt006 / kTilt1703 / kTilt1607 / kTilt1811 / kTilt1903 / kTilt1807 / kTilt1803i / kTilt1703b79: generated by build.sh from
// src/tilt_*.json
#include "out/tilt.inc"
// "Full-screen CarPlay" without the CARPLAY_FULLSCREEN coding. With it, variant 0x9C71 is set and CCarPlayActivity keeps it at +0x108
// (in the constructors, 0x43cd5c / 0x43ce68); with the flag it hides the side panel and sets IsCarPlayFullscreen in state 74001, which
// the MINI layout of fullscreenOn() uses for the 1180 px slot (the BMW common layout: the whole screen). The constructors run before
// the plugin loads, so the reads of the flag are what is forced "on": the six ldrb [rN, #0x108] in CCarPlayActivity and the variant
// query at 0x43c0c0 (blx -> mov r0, #1).
// clang-format off
const Word kFsCode[] = {
  { 0x43bbe0, 0xe5d00108, 0xe3a00001 },  // ldrb r0, [r0, #0x108] -> mov r0, #1
  { 0x43bbfc, 0xe5d00108, 0xe3a00001 },
  { 0x43c9ec, 0xe5d43108, 0xe3a03001 },  // ldrb r3, [r4, #0x108] -> mov r3, #1
  { 0x43d1f0, 0xe5d43108, 0xe3a03001 },
  { 0x43e4d0, 0xe5d43108, 0xe3a03001 },
  { 0x43e974, 0xe5d43108, 0xe3a03001 },
  { 0x43c0c0, 0xe12fff33, 0xe3a00001 },  // isVariantSet(0x9C71): blx r3 -> mov r0, #1
};
// The same seven places in ID5_1903-490-1837J Build 41 (issue #10): the getters, the reads in CCarPlayActivity and the variant query
// (movw r1, #0x9c71 before it). The fifth read is ldrb r3, [r5, #0x108] (the activity in r5, 006: r4), which is why the installer's
// scan (window f5) does not find the flag code in this build; mapped by hand from the stock file (sha256 027cf939...).
const Word kFsCode1903[] = {
  { 0x44d0dc, 0xe5d00108, 0xe3a00001 },  // ldrb r0, [r0, #0x108] -> mov r0, #1
  { 0x44d0f8, 0xe5d00108, 0xe3a00001 },
  { 0x44defc, 0xe5d43108, 0xe3a03001 },  // ldrb r3, [r4, #0x108] -> mov r3, #1
  { 0x44e770, 0xe5d43108, 0xe3a03001 },
  { 0x44fa40, 0xe5d53108, 0xe3a03001 },  // ldrb r3, [r5, #0x108] -> mov r3, #1
  { 0x44fee8, 0xe5d43108, 0xe3a03001 },
  { 0x44d5d0, 0xe12fff33, 0xe3a00001 },  // isVariantSet(0x9C71): blx r3 -> mov r0, #1
};
// The same seven places in ID5_1807-490-1809H Build 29 (BMW F11 retrofit, ghackt/Carplay-advanced-installer issue #2): 006_017_006's
// code moved by 0x2f28 (the last two reads by 0x2f40), all found by the installer's scan (f1..f7) and checked against the stock file
// (sha256 5e74cde5...); the variant query follows movw r1, #0x9c71 as in 006.
const Word kFsCode1807[] = {
  { 0x43eb08, 0xe5d00108, 0xe3a00001 },  // ldrb r0, [r0, #0x108] -> mov r0, #1
  { 0x43eb24, 0xe5d00108, 0xe3a00001 },
  { 0x43f914, 0xe5d43108, 0xe3a03001 },  // ldrb r3, [r4, #0x108] -> mov r3, #1
  { 0x440118, 0xe5d43108, 0xe3a03001 },
  { 0x441410, 0xe5d43108, 0xe3a03001 },
  { 0x4418b4, 0xe5d43108, 0xe3a03001 },
  { 0x43efe8, 0xe12fff33, 0xe3a00001 },  // isVariantSet(0x9C71): blx r3 -> mov r0, #1
};
// The same seven places in ID5_1803-510-1749I Build 66 (BMW F30 335d, issue #22): the installer's HMI scan of the car's own
// HmiMain3D (sha256 084d0d32..., scan 2d921287...), with which the full install ran in that car (full screen, tilts, touchpad).
const Word kFsCode1803i[] = {
  { 0x43bc38, 0xe5d00108, 0xe3a00001 },  // ldrb r0, [r0, #0x108] -> mov r0, #1
  { 0x43bc54, 0xe5d00108, 0xe3a00001 },
  { 0x43ca44, 0xe5d43108, 0xe3a03001 },  // ldrb r3, [r4, #0x108] -> mov r3, #1
  { 0x43d248, 0xe5d43108, 0xe3a03001 },
  { 0x43e528, 0xe5d43108, 0xe3a03001 },
  { 0x43e9cc, 0xe5d43108, 0xe3a03001 },
  { 0x43c118, 0xe12fff33, 0xe3a00001 },  // isVariantSet(0x9C71): blx r3 -> mov r0, #1
};
// clang-format on

// ID5_1703-490-1650HA Build 79 (issue #40) has no CARPLAY_FULLSCREEN flag. Its CCarPlayActivity (vtable 0x2aad3f0) lines up slot by slot
// with 1911-490 Build 22's (0x2a9c110), where the flag changes slot 18, a per-state value: 1911 returns flag ? 2 : 1, 1703 always 1.
// Returning 2 makes this build treat CarPlay as full screen as 18-03 and newer do: the split screen is no longer offered (OPTION
// shows it greyed out) and CarPlay keeps the whole screen. Tested in the car (2026-12-08) together with the layout patch.
// clang-format off
const Word kFsCode1703b79[] = {
  { 0x8e2b5c, 0xe3a00001, 0xe3a00002 },  // CCarPlayActivity slot 18 (0x8e2b58): mov r0, #1 -> mov r0, #2
};
// clang-format on

// ID5_1811-490-1827D Build 34: the CARPLAY_FULLSCREEN flag reads, forced on (read from the car; same six ldrb + the variant query).
// clang-format off
const Word kFsCode1811[] = {
  { 0x4427d8, 0xe5d00108, 0xe3a00001 },  // ldrb r0, [r0, #0x108] -> mov r0, #1
  { 0x4427f4, 0xe5d00108, 0xe3a00001 },
  { 0x4435e4, 0xe5d43108, 0xe3a03001 },  // ldrb r3, [r4, #0x108] -> mov r3, #1
  { 0x443de8, 0xe5d43108, 0xe3a03001 },
  { 0x4450e0, 0xe5d43108, 0xe3a03001 },
  { 0x445584, 0xe5d43108, 0xe3a03001 },
  { 0x442cb8, 0xe12fff33, 0xe3a00001 },  // isVariantSet(0x9C71): blx r3 -> mov r0, #1
};
// clang-format on

// ---- HMI builds ---------------------------------------------------------------------------------------------------------------------
// Addresses and offsets that depend on HmiMain3D. The build is chosen from version.txt; every word is still checked before it is written.
//   006_017_006  ID5_1803-510-1749MA Build 71
//   1703         ID5_1703-490-1650ZD Build 139 (NBTevo_M17345I, read from a car), mapped by matching functions with 006_017_006.
//                CCarPlayActivity::handleTouchInput 0x8f55cc and handleControllerInput 0x8f5e94 have the same code; CTouchData has one
//                more field before the finger list (list at +8/+0xc, origin at +0x1c, time at +0x18, each field 4 bytes later).
//                The CARPLAY_FULLSCREEN flag does not exist in this build's CCarPlayActivity (the getters return constants): "Full-screen
//                CarPlay" only changes the size, the layout's slot and side panel (names in strings; MINI pbw::patchFixed, BMW
//                pbw::patchCommon1703) and carplay.ini; no HMI word is written.
//   1607         ID5_1607-490-1610T Build 153 (NBTevo_ID5_1607_Release, BMW F20, read from a car; issue #8), mapped from 1703.
//                handleTouchInput 0x8b4d24 is restructured (each finger copied into the activity's own lists at +0xb8 / +0xc4 before
//                the send), but takes the same CTouchData (list +8/+0xc, origin +0x1c, 10-byte fingers) and has the same entry.
//                handleControllerInput 0x8b568c is 1703's code; the proxies of *(activity + 0xb0) sit 0xfc lower (controller +0x4d64,
//                playback +0x51b4, touchpad +0x4dd0, touchscreen +0x4e3c); the two send functions (0x1ec2a24 controller, 0x1ec2984
//                playback) are 0xa0 apart as in 1703 and serialise the same fields. No CARPLAY_FULLSCREEN flag. Its common layout
//                (202 KB) names everything by index (no LT_State_CarPlay string): pbw::patchCommon1607 widens the CarPlay state
//                (index 21238) as patchCommon1703 does (pbwBmw 3; tested in a BMW F20, 1.2.12), carplay.ini to 1440 / 1280. Its MINI
//                layout (17 KB) has no such state: a MINI of this build keeps the option off (pbw 0).
//   1903         ID5_1903-490-1837J Build 41 (NBTevo_ID5_1903_Release, head unit NBTevo_Q18491I; BMW F25 X3 issue #9, BMW F36 issue #10).
//                Found by the installer's scan and checked by hand against the stock HmiMain3D (sha256 027cf939...): handleTouchInput
//                0x44d53c and handleControllerInput 0x44e644 are 006's code (CTouchData +4/+8, origin +0x18), the proxies are 006's
//                (+0x4e60, +0x52b0), the send functions 0x2137d88 / 0x2137ce8; the controller send keeps "pressed" in r7 (tilt_1903.json).
//                It has 006's CARPLAY_FULLSCREEN flag (+0x108, kFsCode1903). Its common layout names its operands with strings (as
//                1703) but is already keyed on IsCarPlayFullscreen like 006's (pbw::hasFullscreenNamed): the flag is all it takes.
//   1807         ID5_1807-490-1809H Build 29 (NBTevo_ID5_1807_Release; BMW F11 NBT Evo retrofit, 6WB cluster with HUD;
//                ghackt/Carplay-advanced-installer issue #2). The installer's scan finds every place; checked by hand against the stock
//                HmiMain3D (sha256 5e74cde5...): handleTouchInput 0x43ef54 and handleControllerInput are 006_017_006's code moved by
//                0x2f28 (CTouchData +4/+8, time +0x14, origin +0x18; proxies +0x4e60 / +0x52b0), the send functions 0x1fd9fe4 /
//                0x1fd9f44 (0xa0 apart, the hook prologue push {r4-r8,fp,lr}; add fp,sp,#0x18 checked); "pressed" in r7 as in 1903
//                (tilt_1807.json). 006's CARPLAY_FULLSCREEN flag (+0x108, kFsCode1807).
//                Issue #59: the 223,402-byte common layout has the same slot as 006 with different indices.
//                pbw::hasFullscreenIndexed recognises it without changing the layout. carplay.ini remains unverified
//                (iniwide.h only rewrites the narrow 900_540 / 800_480 sections and writes nothing if they are not there).
//   1803i        ID5_1803-510-1749I Build 66 (NBTevo_N18032I, 006_016_002; BMW F30 335d, issue #22): the installer's HMI scan of the car's
//                own HmiMain3D (sha256 084d0d32...), every value as the scan found it and as the full install ran in the car (full screen,
//                knob tilts, touchpad, onInit OK): 006_017_006's code ("pressed" in r8, CTouchData +4/+8, time +0x14, origin +0x18,
//                proxies +0x4e60 / +0x52b0) at its own addresses, its CARPLAY_FULLSCREEN flag (kFsCode1803i).
//   1703b79      ID5_1703-490-1650HA Build 79 (head unit NBTevo_K17052I; BMW F22 230i xDrive, 6WA, issue #40): the installer's HMI scan of
//                the car's own HmiMain3D (sha256 a9bc4109..., scan 745426de...), every value as the scan found it and as the full install
//                ran in the car (knob tilts, touchpad, full screen): 1703 Build 139's code ("pressed" in r8, CTouchData list +8/+0xc,
//                time +0x18, origin +0x1c, proxies +0x4e60 / +0x52b0) at its own addresses. No CARPLAY_FULLSCREEN flag: kFsCode1703b79
//                sets CarPlay's full-screen state instead (no split screen; tested in the car). Its common
//                layout (215 KB) names everything by index, as 1607's, but its CarPlay state has 1703 Build 139's shape (the slot's width
//                the reference smallScreenW): pbw::patchCommonRef (pbwBmw 5, tested in the car). No MINI layout on that unit (pbw 0).
struct Build {
  const char *id, *tag;
  u32 touchFn, ctlSetFn, ctlProxy, playFn, playObj;  // see the touchpad hook below
  u32 tdFirst, tdEnd, tdTime, tdOrigin;  // CTouchData: finger list [first, end), time (ms), origin (1 screen, 2/3 touchpad)
  const Word *tilt;
  u32 tiltN;
  const Word *fs;
  u32 fsN;     // CARPLAY_FULLSCREEN flag reads forced on (1703 Build 79: CarPlay's full-screen state); 0 = nothing
  u32 pbw;     // MINI layout: 1 = pbw::patch (006, IsCarPlayFullscreen ?), 2 = pbw::patchFixed
  u32 pbwBmw;  // common layout (BMW): 1 = already "IsCarPlayFullscreen ? screenW" (pbw::hasFullscreen006 / hasFullscreenNamed /
               // hasFullscreenIndexed, nothing written),
               // 2 = pbw::patchCommon1703 (then pbw::patchCommonRef: a scanned build of that shape), 3 = pbw::patchCommon1607 (names
               // as indices), 5 = pbw::patchCommonRef (names as indices, the slot's width a reference: 1703 Build 79)
  u32 ini;     // 1 = carplay.ini full width too (iniwide.h: 1184 on the MINI, 1440 / 1280 on a BMW); 0 = layout only
};
// clang-format off
const Build kBuilds[] = {
  { "ID5_1803-510-1749MA Build 71", "006_017_006",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x43c02c, 0x1fd0d8c, 0x4e60, 0x1fd0cec, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             4, 8, 0x14, 0x18,
    /* tilt */ kTilt006, sizeof kTilt006 / sizeof kTilt006[0],
    /* fs */   kFsCode, sizeof kFsCode / sizeof kFsCode[0],
    /* pbw, pbwBmw, ini */ 1, 1, 1 },
  { "ID5_1703-490-1650ZD Build 139", "1703-490 Build 139",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x8f55cc, 0x20d9e50, 0x4e60, 0x20d9db0, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             8, 0xc, 0x18, 0x1c,
    /* tilt */ kTilt1703, sizeof kTilt1703 / sizeof kTilt1703[0],
    /* fs */   0, 0,                      // no CARPLAY_FULLSCREEN flag in this build
    /* pbw, pbwBmw, ini */ 2, 2, 1 },     // ini 1: the iPhone renders 1184 wide in the car (2026-11-12); 1180 kept it at "connecting"
  { "ID5_1811-490-1827D Build 34", "1811-490",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x442c24, 0x1fec17c, 0x4e60, 0x1fec0dc, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             4, 8, 0x14, 0x18,   // CTouchData like 006; pressed reg r7 (handled in tilt words)
    /* tilt */ kTilt1811, sizeof kTilt1811 / sizeof kTilt1811[0],
    /* fs */   kFsCode1811, sizeof kFsCode1811 / sizeof kFsCode1811[0],
    /* pbw, pbwBmw, ini */ 1, 1, 1 },
  { "ID5_1607-490-1610T Build 153", "1607-490 Build 153",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x8b4d24, 0x1ec2a24, 0x4d64, 0x1ec2984, 0x51b4,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             8, 0xc, 0x18, 0x1c,
    /* tilt */ kTilt1607, sizeof kTilt1607 / sizeof kTilt1607[0],
    /* fs */   0, 0,                      // no CARPLAY_FULLSCREEN flag in this build
    /* pbw, pbwBmw, ini */ 0, 3, 1 },     // common layout by index (patchCommon1607); the MINI layout has no CarPlay state
  { "ID5_1903-490-1837J Build 41", "1903-490 Build 41",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x44d53c, 0x2137d88, 0x4e60, 0x2137ce8, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             4, 8, 0x14, 0x18,
    /* tilt */ kTilt1903, sizeof kTilt1903 / sizeof kTilt1903[0],
    /* fs */   kFsCode1903, sizeof kFsCode1903 / sizeof kFsCode1903[0],
    /* pbw, pbwBmw, ini */ 1, 1, 0 },     // common layout keyed on IsCarPlayFullscreen (checked, nothing written); MINI: not seen;
                                          // ini 0: its carplay.ini is already 1440 / 1280 wide in every section (as 007's)
  { "ID5_1807-490-1809H Build 29", "1807-490 Build 29",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x43ef54, 0x1fd9fe4, 0x4e60, 0x1fd9f44, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             4, 8, 0x14, 0x18,
    /* tilt */ kTilt1807, sizeof kTilt1807 / sizeof kTilt1807[0],
    /* fs */   kFsCode1807, sizeof kFsCode1807 / sizeof kFsCode1807[0],
    /* pbw, pbwBmw, ini */ 1, 1, 1 },     // as 006_017_006, whose code it is
  { "ID5_1803-510-1749I Build 66", "1803-510 Build 66",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x43c084, 0x1fd081c, 0x4e60, 0x1fd077c, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             4, 8, 0x14, 0x18,
    /* tilt */ kTilt1803i, sizeof kTilt1803i / sizeof kTilt1803i[0],
    /* fs */   kFsCode1803i, sizeof kFsCode1803i / sizeof kFsCode1803i[0],
    /* pbw, pbwBmw, ini */ 1, 1, 1 },     // the scan's values, as the car ran them (issue #22)
  { "ID5_1703-490-1650HA Build 79", "1703-490 Build 79",
    /* touchFn, ctlSetFn, ctlProxy, playFn, playObj */ 0x8e3008, 0x1f9fc1c, 0x4e60, 0x1f9fb7c, 0x52b0,
    /* tdFirst, tdEnd, tdTime, tdOrigin */             8, 0xc, 0x18, 0x1c,
    /* tilt */ kTilt1703b79, sizeof kTilt1703b79 / sizeof kTilt1703b79[0],
    /* fs */   kFsCode1703b79, sizeof kFsCode1703b79 / sizeof kFsCode1703b79[0],  // no flag: CarPlay's full-screen state instead
    /* pbw, pbwBmw, ini */ 0, 5, 1 },     // common layout by index, slot width by reference (patchCommonRef); the scan's values (#40)
};
// clang-format on
const Build *g_build;  // 0 = unknown build: menu only, nothing is written into the HMI

const char *const kVersion = "/opt/hmi/ID5/data/ro/version.txt";
bool contains(const char *s, const char *w) {
  for (; *s; s++) {
    int k = 0;
    while (w[k] && s[k] == w[k])
      k++;
    if (!w[k])
      return true;
  }
  return false;
}
// build.tab: the installer's scan of an HMI build that is not in kBuilds (hmi_scan in carplay-advanced.sh, from HmiMain3D itself).
// It is used only when its first line ("hmi <version line>") is the running HMI's version line; every word is still compared with
// its expected original before it is written (patchWords), so a wrong scan changes nothing. Lines: "<name> <hex>" for the Build
// values, "tilt|fs <addr> <orig> <new>" for the patch words, "#" comments.
const char *const kBuildTab = "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/build.tab";
Build g_tab;
Word g_tabTilt[40], g_tabFs[16];
char g_tabText[4096];

const char *hexWord(const char *p, u32 *out) {
  while (*p == ' ')
    p++;
  u32 n = 0;
  int k = 0;
  for (;; p++, k++) {
    int d = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : -1;
    if (d < 0)
      break;
    n = n * 16 + (u32)d;
  }
  *out = n;
  return k ? p : 0;
}
u32 strLen(const char *s) {
  u32 n = 0;
  while (s[n])
    n++;
  return n;
}
bool startsWith(const char *s, const char *w) {
  while (*w)
    if (*s++ != *w++)
      return false;
  return true;
}
bool loadBuildTab(const char *version) {
  int fd = open(kBuildTab, 0);
  if (fd < 0)
    return false;
  long n = read(fd, g_tabText, sizeof g_tabText - 1);
  close(fd);
  if (n <= 0)
    return false;
  g_tabText[n] = 0;
  static const char *const kNames[] = { "touchFn",  "ctlSetFn", "ctlProxy", "playFn", "playObj", "tdFirst",
                                        "tdEnd",    "tdTime",   "tdOrigin", "pbw",    "pbwBmw",  "ini" };
  u32 *const fields[] = { &g_tab.touchFn, &g_tab.ctlSetFn, &g_tab.ctlProxy, &g_tab.playFn, &g_tab.playObj, &g_tab.tdFirst,
                          &g_tab.tdEnd,   &g_tab.tdTime,   &g_tab.tdOrigin, &g_tab.pbw,    &g_tab.pbwBmw,  &g_tab.ini };
  u32 seen = 0, nt = 0, nf = 0;
  bool hmiOk = false, bad = false;
  for (char *l = g_tabText; *l && !bad;) {
    char *e = l;
    while (*e && *e != '\n')
      e++;
    char *next = *e ? e + 1 : e;
    *e = 0;
    if (startsWith(l, "hmi ")) {
      const char *a = l + 4, *b = version;
      while (*a && *a == *b)
        a++, b++;
      hmiOk = !*a && !*b;
    } else if (startsWith(l, "tilt ") || startsWith(l, "fs ")) {
      bool tilt = l[0] == 't';
      Word w;
      const char *p = hexWord(l + (tilt ? 5 : 3), &w.addr);
      p = p ? hexWord(p, &w.orig) : 0;
      p = p ? hexWord(p, &w.neu) : 0;
      if (!p || (tilt ? nt >= sizeof g_tabTilt / sizeof g_tabTilt[0] : nf >= sizeof g_tabFs / sizeof g_tabFs[0]))
        bad = true;
      else if (tilt)
        g_tabTilt[nt++] = w;
      else
        g_tabFs[nf++] = w;
    } else if (*l && *l != '#') {
      u32 i = 0;
      while (i < sizeof kNames / sizeof kNames[0] && !(startsWith(l, kNames[i]) && l[strLen(kNames[i])] == ' '))
        i++;
      if (i == sizeof kNames / sizeof kNames[0] || !hexWord(l + strLen(kNames[i]), fields[i]))
        bad = true;
      else
        seen |= 1u << i;
    }
    l = next;
  }
  char b[240];
  if (bad || !hmiOk || seen != (1u << (sizeof kNames / sizeof kNames[0])) - 1) {
    snprintf(b, sizeof b, "CarPlayMenu: build.tab not used (%s)", bad ? "unreadable line" : !hmiOk ? "for another HMI build" : "values missing");
    logLine(b);
    return false;
  }
  g_tab.id = version;
  g_tab.tag = "scanned (build.tab)";
  g_tab.tilt = nt ? g_tabTilt : 0;
  g_tab.tiltN = nt;
  g_tab.fs = nf ? g_tabFs : 0;
  g_tab.fsN = nf;
  return true;
}

void detectBuild() {
  static char v[160];   // g_tab.id points here when build.tab is used
  int fd = open(kVersion, 0);
  long n = fd >= 0 ? read(fd, v, sizeof v - 1) : -1;
  if (fd >= 0)
    close(fd);
  if (n < 0)
    n = 0;
  v[n] = 0;
  for (long i = 0; i < n; i++)
    if (v[i] == '\n' || v[i] == '\r') {
      v[i] = 0;
      break;
    }
  g_build = 0;
  for (u32 i = 0; i < sizeof kBuilds / sizeof kBuilds[0]; i++)
    if (contains(v, kBuilds[i].id))
      g_build = &kBuilds[i];
  if (!g_build && loadBuildTab(v))
    g_build = &g_tab;
  char b[240];
  if (g_build)
    snprintf(b, sizeof b, "CarPlayMenu: HMI build %s (%s)", g_build->tag, v);
  else
    snprintf(b, sizeof b, "CarPlayMenu: HMI build '%s' unknown: menu only, nothing is patched", v);
  logLine(b);
}

#define PROT_RW              0x300
#define PROT_RWX             0x700
#define PROT_RX              0x500
#define MAP_PRIV_ANON        0x80002
#define MAP_PRIV_ANON_FIXED  0x80012
#define MS_INVALIDATE_ICACHE 0x10

// In place when the page can be made writable: the words of this page are stored last to first, so a hook's entry word (the
// first of its list: "ldr pc, [pc, #-4]") goes in after the address it jumps through. The fallback replaces the whole page with a
// patched copy (mmap MAP_FIXED, then memcpy): for that copy the page holds zeros, and an HMI thread running code in it at that
// moment crashes (the check-control review, 2026-12-11), so it is used only when mprotect is refused.
bool writePage(u32 pg, const Word *w, u32 n) {
  if (mprotect((void *)pg, 0x1000, PROT_RWX) == 0) {
    for (u32 i = n; i-- > 0;)
      if ((w[i].addr & ~0xfffu) == pg)
        *(volatile u32 *)w[i].addr = w[i].neu;
    msync((void *)pg, 0x1000, MS_INVALIDATE_ICACHE);
    mprotect((void *)pg, 0x1000, PROT_RX);
    return true;
  }
  logLine("CarPlayMenu: patch: mprotect refused, the page is swapped");
  u8 *tmp = (u8 *)mmap(0, 0x1000, PROT_RW, MAP_PRIV_ANON, -1, 0);
  if ((long)tmp == -1) {
    logLine("CarPlayMenu: patch: mmap tmp failed");
    return false;
  }
  memcpy(tmp, (void *)pg, 0x1000);
  for (u32 i = 0; i < n; i++)
    if ((w[i].addr & ~0xfffu) == pg)
      *(u32 *)(tmp + (w[i].addr & 0xfff)) = w[i].neu;
  void *r = mmap((void *)pg, 0x1000, PROT_RWX, MAP_PRIV_ANON_FIXED, -1, 0);
  if ((long)r == -1) {
    munmap(tmp, 0x1000);
    logLine("CarPlayMenu: patch: mmap fixed failed");
    return false;
  }
  memcpy((void *)pg, tmp, 0x1000);
  munmap(tmp, 0x1000);
  msync((void *)pg, 0x1000, MS_INVALIDATE_ICACHE);
  return true;
}
// Checks all originals (a word that already has the new value counts as done); nothing is written if any differs.
bool patchWords(const char *name, const Word *w, u32 n) {
  char b[160];
  for (u32 i = 0; i < n; i++) {
    u32 cur = *(volatile u32 *)w[i].addr;
    if (cur != w[i].orig && cur != w[i].neu) {
      snprintf(b, sizeof b, "CarPlayMenu: %s: word at %x is %x, expected %x: other HMI build, nothing written", name, w[i].addr,
               cur, w[i].orig);
      logLine(b);
      return false;
    }
  }
  u32 done[16];
  u32 nd = 0;
  for (u32 i = 0; i < n; i++) {
    u32 pg = w[i].addr & ~0xfffu, k = 0;
    while (k < nd && done[k] != pg)
      k++;
    if (k < nd)
      continue;
    if (nd == 16 || !writePage(pg, w, n))
      return false;
    done[nd++] = pg;
  }
  snprintf(b, sizeof b, "CarPlayMenu: %s: %u words written", name, n);
  logLine(b);
  return true;
}

// ---- controller touchpad ("Enable touchpad" and its options) --------------------------------------------------------------------
// CCarPlayActivity::handleTouchInput (0x43c02c) gets the CTouchData of the controller's touchpad (origin 2/3) and sends it to CarPlay as
// CarPlayTouchPadInput. With "Enable touchpad" (OPT_PAD) the hook decides per gesture (from the first finger down to the last one up)
// what goes to CarPlay:
//   * one finger goes on to CarPlay's touchpad (declared in Connectivity's carplay.ini, iniwide.h); with the test switch touchpad_tilts it
//     scrolls instead: every kStep of slide from the anchor is a tilt in the dominant direction, already while moving, and the anchor
//     moves along. The tilt goes out through the same send handleControllerInput uses (CAuxIn_CarPlayControllerInput,
//     0x1fd0d8c: proxy, rotation, press, back, up, down, left, right, voice).
//   * "Tap touchpad as click" (OPT_TAP): a short one-finger tap = press (CarPlay's touchpad has no select).
//   * "Two fingers" (OPT_TWO): two-finger slides (their centre) = tilts, a short two-finger tap = back.
//   * test switch media_gestures (without "Two fingers"): two fingers up/down change the volume every kVolStep while sliding
//     (AudioMaster VolumeActual over MOST, hud.h); right/left, once per gesture, next/previous track (the
//     CAuxIn_iAP2PlaybackControl request to the iPhone that the HMI uses for the steering wheel's track buttons).
// Two fingers only become a slide if the centre moves more than the distance between them changes; otherwise it is a pinch and goes to
// CarPlay as a two-finger touchpad (original code + libcppinch.so in Connectivity; in the car the controller does not report the second
// finger's position, so this does not happen). Screen touches (origin 1) and the touchpad without "Enable touchpad" go to the original code.
// Per build (Build): touchFn = CCarPlayActivity::handleTouchInput(this, CTouchData**); ctlSetFn = CPxyAuxiliaryInput::
// CAuxIn_CarPlayControllerInput "Set", at *(activity + 0xb0) + ctlProxy (as in handleControllerInput); playFn =
// CAuxIn_iAP2PlaybackControl "StartResult"(u8 code), at *(activity + 0xb0) + playObj (CDevExternalDevicesSkipDevice: +0x52b0).
const int kStep = 64;     // slide per tilt, of 0..511
const int kVolStep = 40;  // vertical two-finger slide per volume step
const int kTrack = 90;    // horizontal two-finger slide to change track
const int kDecide = 24;   // movement before deciding between slide and pinch
const u32 kTapMs = 350;   // tap: shorter than this and without moving kDecide

typedef void (*TouchFn)(void *, void **);
typedef void (*CtlSetFn)(void *, u32 rot, u32 press, u32 back, u32 up, u32 down, u32 left, u32 right, u32 voice);
typedef int (*PlayFn)(void *, u32 code);
TouchFn g_touchOrig;
bool g_touchHooked;

struct Finger {
  bool on;
  int x0, y0, x, y;
};
Finger g_fingers[2];
enum Mode {
  M_NONE,
  M_ONE,
  M_UNDECIDED,
  M_PINCH,
  M_ARROWS,
  M_VOLUME,
  M_TRACK,
  M_PASS
};
struct Gesture {
  bool active;
  u32 t0;
  int maxF, first;
  bool moved;
  int travel;
  int ax, ay;
  Mode two;
  bool fwd;
  int dist0;
};  // first: id of the 1st finger
Gesture g_gesture;

void ctlSend(void *act, u32 rot, int dir, u32 on, u32 press = 0, u32 back = 0) {
  void *proxy = (void *)(*(u32 *)((u8 *)act + 0xb0) + g_build->ctlProxy);
  u32 d[4] = { 0, 0, 0, 0 };
  if (dir >= 0)
    d[dir] = on;
  ((CtlSetFn)g_build->ctlSetFn)(proxy, rot, press, back, d[0], d[1], d[2], d[3], 0);
}
void ctlDirection(void *act, int dir) {  // 0 up, 1 down, 2 left, 3 right
  static const char *const nm[4] = { "up", "down", "left", "right" };
  char b[80];
  snprintf(b, sizeof b, "CarPlayMenu: touchpad -> %s", nm[dir]);
  dlogLine(b);
  ctlSend(act, 0, dir, 1);
  ctlSend(act, 0, dir, 0);
}
void ctlButton(void *act, bool back) {
  dlogLine(back ? "CarPlayMenu: touchpad two-finger tap -> back" : "CarPlayMenu: touchpad tap -> select");
  if (back) {
    ctlSend(act, 0, -1, 0, 0, 1);
    ctlSend(act, 0, -1, 0, 0, 0);
  } else {
    ctlSend(act, 0, -1, 0, 1, 0);
    ctlSend(act, 0, -1, 0, 0, 0);
  }
}
void playControl(void *act, bool next) {  // track button: press (0x80 | code) and release (code); 2 next, 3 previous
  void *obj = (void *)(*(u32 *)((u8 *)act + 0xb0) + g_build->playObj);
  u32 c = next ? 2 : 3;
  dlogLine(next ? "CarPlayMenu: media gesture -> next track" : "CarPlayMenu: media gesture -> previous track");
  ((PlayFn)g_build->playFn)(obj, 0x80 | c);
  ((PlayFn)g_build->playFn)(obj, c);
}
void mediaVolume(int steps);  // hud.h: AudioMaster VolumeActual Increment / Decrement
int absInt(int v) {
  return v < 0 ? -v : v;
}
// direction of a slide (dx, dy): 0 up, 1 down, 2 left, 3 right
int dirOf(int dx, int dy) {
  return absInt(dx) > absInt(dy) ? (dx > 0 ? 3 : 2) : (dy > 0 ? 1 : 0);
}

void padWrite(const Finger *f);
// Calls the original code with each finger's state changed: from -> to (0 = all) — "move" becomes "down" in the first send of a gesture
// that starts in the middle, and all become "up" (3) when the gesture stops going to CarPlay.
void origWith(void *self, void **ref, u8 from, u8 to) {
  u8 *td = (u8 *)*ref, *e = *(u8 **)(td + g_build->tdEnd);
  u8 saved[2] = { 0, 0 };
  int k = 0;
  for (u8 *q = *(u8 **)(td + g_build->tdFirst); q && q + 10 <= e && k < 2; q += 10, k++) {
    saved[k] = q[7];
    if (!from || q[7] == from)
      q[7] = to;
  }
  g_touchOrig(self, ref);
  k = 0;
  for (u8 *q = *(u8 **)(td + g_build->tdFirst); q && q + 10 <= e && k < 2; q += 10, k++)
    q[7] = saved[k];
}

// The first event after the hook goes to the log with the start of the CTouchData, to check the build's offsets in a car.
void logTouchHeader(const u8 *td) {
  static bool done;
  if (done || !td)
    return;
  done = true;
  const u32 *w = (const u32 *)td;
  char b[200];
  snprintf(b, sizeof b, "CarPlayMenu: touch data (%s): %x %x %x %x %x %x %x %x", g_build->tag, w[0], w[1], w[2], w[3], w[4], w[5],
           w[6], w[7]);
  logLine(b);
}

// Test switch touch_log: the first 120 touchpad events after the HMI starts go to the log raw (origin, time, entry bytes), to read
// how the car's controller reports one and two fingers.
void logTouchRaw(const u8 *td) {
  static int left = -1;
  if (left < 0) {
    char p[128];
    snprintf(p, sizeof p, "%s/touch_log", kCfgDir);
    left = flagGet(p) ? 120 : 0;
  }
  if (left <= 0 || !td)
    return;
  left--;
  const u8 *f = *(u8 *const *)(td + g_build->tdFirst), *e = *(u8 *const *)(td + g_build->tdEnd);
  long n = (f && e > f) ? (long)(e - f) : 0;
  if (n > 48)
    n = 48;
  char b[200];
  int o = snprintf(b, sizeof b, "CarPlayMenu: touch raw org %u t %u n %ld:", *(const u32 *)(td + g_build->tdOrigin),
                   *(const u32 *)(td + g_build->tdTime), (long)((f && e > f) ? e - f : 0));
  for (long i = 0, k = 0; i < n && o < (int)sizeof b - 4; i++, k = k == 9 ? 0 : k + 1)  // a space before each 10-byte entry
    o += snprintf(b + o, sizeof b - o, "%s%02x", k ? "" : " ", f[i]);
  logLine(b);
}

void touchHook(void *self, void **ref) {
  u8 *td = ref ? (u8 *)*ref : 0;
  logTouchHeader(td);
  logTouchRaw(td);
  u32 origin = td ? *(u32 *)(td + g_build->tdOrigin) : 0;
  bool pad = g_options[OPT_PAD].on, tapClick = g_options[OPT_TAP].on, two = g_options[OPT_TWO].on, media = g_media && !two;
  if (!pad || (origin != 2 && origin != 3)) {
    g_touchOrig(self, ref);
    return;
  }
  u32 now = *(u32 *)(td + g_build->tdTime);  // time of the touch (ms), from the CTouchData
  Gesture &gesture = g_gesture;
  u8 *f = *(u8 **)(td + g_build->tdFirst), *e = *(u8 **)(td + g_build->tdEnd);
  int fingersBefore = g_fingers[0].on + g_fingers[1].on;  // fingers before this event: the last movement may come with the release
  // finger: u16 x, u16 y, u16 z, u8 type, u8 state (1 down, 2 move, 3 up), u8 id. In the car (HMI 1703, touch_log 2026-11-12) the
  // second finger comes without a position: x = y = z = 0xffff and the same id 0 as the first; it counts as finger 2 resting on finger 1
  // (the two-finger slide moves with the first one's point; a pinch cannot be measured).
  for (int k = 0; f && f + 10 <= e; f += 10, k++) {
    u32 id = f[8];
    int x = *(u16 *)f, y = *(u16 *)(f + 2);
    u8 st = f[7];
    bool blind = x == 0xffff && y == 0xffff;
    if (blind) {
      if (k == 0)
        continue;
      id = 1;
      x = g_fingers[0].x;
      y = g_fingers[0].y;
    }
    if (id > 1)
      continue;
    Finger &g = g_fingers[id];
    if (st == 1 || (st == 2 && !g.on)) {
      g.on = true;
      g.x0 = g.x = x;
      g.y0 = g.y = y;
    } else if (st == 2) {
      g.x = x;
      g.y = y;
    } else {
      g.on = false;
      g.x = x;
      g.y = y;
    }
  }
  int fingersDown = g_fingers[0].on + g_fingers[1].on;
  if (fingersDown && !gesture.active) {  // start of the gesture
    gesture.active = true;
    gesture.t0 = now;
    gesture.maxF = 0;
    gesture.moved = false;
    gesture.travel = 0;
    gesture.two = M_NONE;
    gesture.fwd = false;
    gesture.first = g_fingers[0].on ? 0 : 1;
    gesture.ax = g_fingers[gesture.first].x;
    gesture.ay = g_fingers[gesture.first].y;
  }
  bool oneMine = g_padTilts && !two;  // one finger: our tilts (touchpad_tilts); otherwise it goes to CarPlay as touchpad
  if (fingersDown > gesture.maxF) {
    gesture.maxF = fingersDown;
    if (fingersDown == 2) {  // the second finger came: anchor at the centre, starting distance for the pinch
      gesture.ax = (g_fingers[0].x + g_fingers[1].x) / 2;
      gesture.ay = (g_fingers[0].y + g_fingers[1].y) / 2;
      gesture.dist0 = absInt(g_fingers[0].x - g_fingers[1].x) + absInt(g_fingers[0].y - g_fingers[1].y);
      gesture.two = M_UNDECIDED;
      if (gesture.fwd) {
        origWith(self, ref, 0, 3);
        gesture.fwd = false;
      }  // the finger that went to CarPlay leaves; two fingers wait for the decision
    }
  }
  bool lift = fingersDown < fingersBefore;  // the final position of the finger that lifted still counts (an idle HMI merges events)
  if (gesture.maxF == 1 && (fingersDown == 1 || (lift && fingersBefore == 1))) {  // ---- one finger ----
    const Finger &a = g_fingers[gesture.first];
    gesture.travel =
        absInt(a.x - a.x0) + absInt(a.y - a.y0) > gesture.travel ? absInt(a.x - a.x0) + absInt(a.y - a.y0) : gesture.travel;
    if (oneMine) {
      int dx = a.x - gesture.ax, dy = a.y - gesture.ay;
      if (absInt(dx) >= kStep || absInt(dy) >= kStep) {
        ctlDirection(self, dirOf(dx, dy));
        gesture.ax = a.x;
        gesture.ay = a.y;
        gesture.moved = true;
      }
    } else {
      g_touchOrig(self, ref);
      gesture.fwd = fingersDown > 0;
    }
  } else if (gesture.maxF == 2 && (fingersDown == 2 || (lift && fingersBefore == 2))) {  // ---- two fingers ----
    int cx = (g_fingers[0].x + g_fingers[1].x) / 2, cy = (g_fingers[0].y + g_fingers[1].y) / 2, dx = cx - gesture.ax,
        dy = cy - gesture.ay;
    int dd = absInt(g_fingers[0].x - g_fingers[1].x) + absInt(g_fingers[0].y - g_fingers[1].y) - gesture.dist0;
    if (gesture.two == M_UNDECIDED && (absInt(dx) >= kDecide || absInt(dy) >= kDecide || absInt(dd) >= kDecide)) {
      bool slide = absInt(dx) + absInt(dy) > absInt(dd);
      if (!slide)
        gesture.two = M_PINCH;
      else if (two)
        gesture.two = M_ARROWS;
      else if (media)
        gesture.two = absInt(dx) > absInt(dy) ? M_TRACK : M_VOLUME;
      else
        gesture.two = M_PASS;
      gesture.moved = true;
      if (gesture.two == M_PINCH)
        dlogLine("CarPlayMenu: touchpad two fingers -> pinch to CarPlay");
      if (gesture.two == M_PASS)
        dlogLine("CarPlayMenu: touchpad two fingers -> passed to CarPlay");
    }
    if (gesture.two == M_PINCH || gesture.two == M_PASS) {
      if (gesture.fwd)
        g_touchOrig(self, ref);
      else if (!lift) {
        origWith(self, ref, 2, 1);
        gesture.fwd = true;
      }
    } else if (gesture.two == M_ARROWS) {
      if (absInt(dx) >= kStep || absInt(dy) >= kStep) {
        ctlDirection(self, dirOf(dx, dy));
        gesture.ax = cx;
        gesture.ay = cy;
      }
    } else if (gesture.two == M_VOLUME) {
      if (absInt(dy) >= kVolStep) {
        int n = dy / kVolStep;
        mediaVolume(-n);
        gesture.ay += n * kVolStep;
      }  // up (smaller y) = louder
    } else if (gesture.two == M_TRACK) {
      if (absInt(dx) >= kTrack) {
        playControl(self, dx > 0);
        gesture.two = M_NONE;
      }  // once per gesture
    }
  } else if (gesture.fwd)
    g_touchOrig(self, ref);              // a finger leaving a gesture that went to CarPlay
  if (!fingersDown && gesture.active) {  // ---- end of the gesture ----
    gesture.active = false;
    bool tap = !gesture.moved && now - gesture.t0 < kTapMs && gesture.travel < kDecide &&
               (gesture.two == M_UNDECIDED || gesture.two == M_NONE);
    if (tap && gesture.maxF == 2 && two)
      ctlButton(self, true);
    else if (tap && gesture.maxF == 1 && (tapClick || oneMine))
      ctlButton(self, false);  // CarPlay's touchpad has no select (car)
    if (gesture.fwd)
      gesture.fwd = false;
  }
  padWrite(g_fingers);  // both fingers for libcppinch.so (pinch in Connectivity)
}

// ---- knob directions ------------------------------------------------------------------------------------------------------------
// Up/down/left/right never reach the iPhone through the HMI's controller message: Connectivity turns it into a KnobEvent without
// directions (button type, rotation, pressed), and the knob HID has X/Y only with [KnobInput] NudgeSupport (iniwide.h). Found in the car
// (HMI ID5_1703-490) and the same in 006_017_006. So the send function (CAuxIn_CarPlayControllerInput "Set", g_build->ctlSetFn) is hooked:
// every direction there — the controller tilts once the carplay_tilt patch routes them here, and the touchpad gestures (ctlSend) —
// goes to /dev/shmem/carplaymenu-knob, where libcppinch.so in Connectivity turns it into CCarplayServiceMgr::setKnobEvt(..., x, y, 0)
// (src/pinch.c); the HMI's own call goes on with the directions cleared (they came out as "select" otherwise).
const char *const kKnob = "/dev/shmem/carplaymenu-knob";
void knobWrite(int x, int y, u32 released = 0) {  // struct knob in pinch.c; "ms" carries the flag: 1 = the direction x, y let go
  struct {
    u32 magic, seq, ms;
    int x, y;
  } r;
  static u32 seq;
  r.magic = 0x4b4e4231u;
  r.seq = ++seq;
  r.ms = released;
  r.x = x;
  r.y = y;
  int fd = open(kKnob, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0)
    return;
  long w = write(fd, &r, sizeof r);
  (void)w;
  close(fd);
}
CtlSetFn g_ctlOrig;
bool g_ctlHooked;
// A call without a direction after one is its release: written with the flag, so libcppinch can repeat a held tilt until then (its
// test switch knob_repeat); the direction goes with it, in case the press was overwritten before libcppinch read it (the touchpad
// sends both at once). The test switch ctl_log logs every call (to see what the controller sends while a tilt is held).
bool g_ctlHeld;
int g_ctlX, g_ctlY;
void controllerHook(void *proxy, u32 rot, u32 press, u32 back, u32 up, u32 down, u32 left, u32 right, u32 voice) {
  static int logLeft = -1;
  if (logLeft < 0) {
    char p[128];
    snprintf(p, sizeof p, "%s/ctl_log", kCfgDir);
    logLeft = flagGet(p) ? 200 : 0;
  }
  if (logLeft > 0) {
    logLeft--;
    char b[120];
    snprintf(b, sizeof b, "CarPlayMenu: ctl #%d rot=%d press=%u back=%u up=%u down=%u left=%u right=%u voice=%u", 200 - logLeft,
             (int)rot, press, back, up, down, left, right, voice);
    logLine(b);
  }
  if (up || down || left || right) {
    int x = right ? 1 : left ? -1 : 0, y = down ? 1 : up ? -1 : 0;
    knobWrite(x, y);
    g_ctlHeld = true;
    g_ctlX = x;
    g_ctlY = y;
    char b[64];
    snprintf(b, sizeof b, "CarPlayMenu: knob direction x=%d y=%d", x, y);
    dlogLine(b);
  } else if (g_ctlHeld) {
    knobWrite(g_ctlX, g_ctlY, 1);
    g_ctlHeld = false;
  }
  if (rot || press || back || voice || !(up || down || left || right))  // a direction alone is not passed on
    g_ctlOrig(proxy, rot, press, back, 0, 0, 0, 0, voice);
}
// Entry hook: the first two instructions (push {r4-r8,fp,lr}; add fp,sp,#0x18 in both builds) go to a trampoline.
bool installCtlHook() {
  if (g_ctlHooked)
    return true;
  if (!g_build) {
    logLine("CarPlayMenu: knob: unknown HMI build, not hooked");
    return false;
  }
  u32 fn = g_build->ctlSetFn, *p = (u32 *)fn;
  if (p[0] != 0xe92d49f0 || p[1] != 0xe28db018) {
    logLine("CarPlayMenu: knob: controller send not found (other HMI build), not hooked");
    return false;
  }
  u32 *t = (u32 *)mmap(0, 0x1000, PROT_RWX, MAP_PRIV_ANON, -1, 0);
  if ((long)t == -1) {
    logLine("CarPlayMenu: knob: mmap failed");
    return false;
  }
  t[0] = p[0];
  t[1] = p[1];
  t[2] = 0xe51ff004;
  t[3] = fn + 8;
  msync(t, 0x1000, MS_INVALIDATE_ICACHE);
  g_ctlOrig = (CtlSetFn)(void *)t;
  Word w[2] = { { fn, 0xe92d49f0, 0xe51ff004 }, { fn + 4, 0xe28db018, (u32)(void *)&controllerHook } };
  g_ctlHooked = patchWords("knob directions hook", w, 2);
  return g_ctlHooked;
}

bool installTouchHook() {
  if (g_touchHooked)
    return true;
  if (!g_build) {
    logLine("CarPlayMenu: touchpad: unknown HMI build, not hooked");
    return false;
  }
  const u32 kTouchFn = g_build->touchFn;
  u32 *p = (u32 *)kTouchFn;
  if (p[0] != 0xe92d4ff0 || p[1] != 0xe28db020 || *(u32 *)g_build->ctlSetFn != 0xe92d49f0 ||
      *(u32 *)g_build->playFn != 0xe92d4870) {
    logLine("CarPlayMenu: touchpad: handleTouchInput / controller send not found (other HMI build), not hooked");
    return false;
  }
  u32 *t = (u32 *)mmap(0, 0x1000, PROT_RWX, MAP_PRIV_ANON, -1, 0);  // trampoline: the 2 original instructions and the jump back
  if ((long)t == -1) {
    logLine("CarPlayMenu: touchpad: mmap failed");
    return false;
  }
  t[0] = p[0];
  t[1] = p[1];
  t[2] = 0xe51ff004;
  t[3] = kTouchFn + 8;  // ldr pc,[pc,#-4]
  msync(t, 0x1000, MS_INVALIDATE_ICACHE);
  g_touchOrig = (TouchFn)(void *)t;
  Word w[2] = { { kTouchFn, 0xe92d4ff0, 0xe51ff004 }, { kTouchFn + 4, 0xe28db020, (u32)(void *)&touchHook } };
  g_touchHooked = patchWords("touchpad hook", w, 2);
  return g_touchHooked;
}

}  // namespace
#include "pbwpatch.h"
#include "iniwide.h"
#include "hud.h"
#include "cprestart.h"
#include "ccfilter.h"
#include "addontab.h"
namespace {

// ---- Check Control popup filter (docs/CHECK_CONTROL_FILTER.md) ---------------------------------------------------------------------
// 1703-490 Build 139 only. Three hooks see the Check Control popups, each logs the CC-ID, and an ID listed in the test switch
// cc_filter gets no popup (the message stays in Vehicle status -> Check Control, and the cluster still shows it):
//   * "CC id 0x.. type .."        CDevCarCCMDriverMOST::onPxyNewCCMessage, a new message from a MOST cluster: listed -> type C
//   * "CC popup id 0x.. (adapter)" CDevCarCCMAdapter's popup request, which the CAN, MOST and ETH drivers all call: listed -> dropped
//   * "CC popup id 0x.. type .. (CheckControl)" CDevCarCheckControl::handlePopupRequest (CommonAPI): listed -> dropped
// The switch is read at every popup, so a change applies at the next one.
const char *const kCcFilter = "/var/opt/hmi/data/rw/carplaymenu/cc_filter";
bool g_ccHooked;
bool ccListed(u32 id) {
  ccf::u16 ids[16];
  u32 n = 0;
  int fd = open(kCcFilter, 0);
  if (fd >= 0) {
    char t[128];
    long r = read(fd, t, sizeof t);
    close(fd);
    if (r > 0)
      n = ccf::parse(t, r, ids, 16);
  }
  return ccf::listed(ids, n, id);
}
void ccLogFiltered(u32 id, const char *where) {
  char b[96];
  snprintf(b, sizeof b, "CarPlayMenu: CC id 0x%x filtered (cc_filter, %s): no popup", id, where);
  logLine(b);
}
u32 ccFilter(u32 id, u32 type) {
  char b[96];
  snprintf(b, sizeof b, "CarPlayMenu: CC id 0x%x type %u", id, type);
  logLine(b);
  if (type > 1 || !ccListed(id))
    return type;
  ccLogFiltered(id, "MOST");
  return 2;
}
typedef void (*CcPopupFn)(void *, const void *, u32, u32);
CcPopupFn g_ccAdapterOrig, g_ccCheckOrig;
void ccAdapterPopupHook(void *self, const void *rec, u32 a2, u32 a3) {
  u32 id = rec ? *(const ccf::u16 *)rec : 0;
  char b[80];
  snprintf(b, sizeof b, "CarPlayMenu: CC popup id 0x%x (adapter)", id);
  logLine(b);
  if (rec && ccListed(id)) {
    ccLogFiltered(id, "adapter");
    return;
  }
  g_ccAdapterOrig(self, rec, a2, a3);
}
void ccCheckPopupHook(void *self, const void *msg, u32 a2, u32 a3) {
  u32 id = msg ? *(const ccf::u16 *)((const u8 *)msg + 0x18) : 0, type = msg ? *(const u32 *)((const u8 *)msg + 0x10) : 0;
  char b[96];
  snprintf(b, sizeof b, "CarPlayMenu: CC popup id 0x%x type %u (CheckControl)%s", id, type, msg ? "" : " no message");
  logLine(b);
  if (msg && type <= 1 && ccListed(id)) {
    ccLogFiltered(id, "CheckControl");
    return;
  }
  g_ccCheckOrig(self, msg, a2, a3);
}
bool ccEntryHook(const char *name, const ccf::Entry &e, void *hook, CcPopupFn *orig) {
  char b[120];
  const u32 *p = (const u32 *)e.fn;
  bool ok = p[0] == e.w0 && p[1] == e.w1;
  for (u32 i = 0; i < 3 && ok; i++)
    ok = *(const u32 *)e.check[i][0] == e.check[i][1];
  if (!ok) {
    snprintf(b, sizeof b, "CarPlayMenu: %s: not found (other HMI build), not hooked", name);
    logLine(b);
    return false;
  }
  u32 *t = (u32 *)mmap(0, 0x1000, PROT_RWX, MAP_PRIV_ANON, -1, 0);
  if ((long)t == -1) {
    snprintf(b, sizeof b, "CarPlayMenu: %s: mmap failed", name);
    logLine(b);
    return false;
  }
  ccf::trampoline(t, e);
  msync(t, 0x1000, MS_INVALIDATE_ICACHE);
  *orig = (CcPopupFn)(void *)t;
  Word w[2] = { { e.fn, e.w0, 0xe51ff004 }, { e.fn + 4, e.w1, (u32)hook } };
  return patchWords(name, w, 2);
}
bool installCcHook() {
  if (g_ccHooked)
    return true;
  if (!g_build || g_build == &g_tab || !contains(g_build->id, "ID5_1703-490-1650ZD Build 139")) {
    logLine("CarPlayMenu: Check Control filter: only for HMI 1703-490 Build 139, not hooked");
    return false;
  }
  g_ccHooked = true;  // each hook at most once, whatever the others do
  ccEntryHook("check control adapter popup hook", ccf::kAdapterPopup, (void *)&ccAdapterPopupHook, &g_ccAdapterOrig);
  ccEntryHook("check control CommonAPI popup hook", ccf::kCheckControlPopup, (void *)&ccCheckPopupHook, &g_ccCheckOrig);
  const u32 *p = (const u32 *)ccf::kAnchor;
  for (u32 i = 0; i < sizeof ccf::kAnchorWords / sizeof ccf::kAnchorWords[0]; i++)
    if (p[i] != ccf::kAnchorWords[i]) {
      logLine("CarPlayMenu: Check Control filter: MOST popup decision not found (other HMI build), not hooked");
      return false;
    }
  u32 *t = (u32 *)mmap(0, 0x1000, PROT_RWX, MAP_PRIV_ANON, -1, 0);
  if ((long)t == -1) {
    logLine("CarPlayMenu: Check Control filter: mmap failed");
    return false;
  }
  ccf::stub(t, (u32)(void *)&ccFilter);
  msync(t, 0x1000, MS_INVALIDATE_ICACHE);
  Word w[2] = { { ccf::kHookAt, 0xe51b3028, 0xe51ff004 }, { ccf::kHookAt + 4, 0xe3530001, (u32)(void *)t } };
  return patchWords("check control filter hook", w, 2);
}

bool touchAny() {
  return g_options[OPT_PAD].on;
}  // the touchpad options act only with "Enable touchpad"
// "Media gestures", volume: the same request as a volume control on MOST, AudioMaster (0x20/00) VolumeActual (0x200) Increment /
// Decrement with the number of steps (u8, like the Increment sends of the HMI's CPxyAudioMaster proxy), through hud.h's MOST client.
void mediaVolume(int steps) {
  if (!steps)
    return;
  char b[80];
  snprintf(b, sizeof b, "CarPlayMenu: media gesture -> volume %s%d", steps > 0 ? "+" : "", steps);
  dlogLine(b);
  if (!hud::volume(steps))
    logLine("CarPlayMenu: media gesture: AudioMaster not reachable on MOST");
}

// The size the iPhone draws comes from Connectivity's carplay.ini (section 750_480 on the MINI, 711_480 with display resolution 1; the same
// file in 006_017_006 and 1703): without changing it, the 750 px video would be stretched over the 1180 slot. A copy with both sections at
// 1184 (Width, PhysicalWidth 194; dstw 1180: the iPhone declines 1180, iniwide.h) is linked over it (ln -sP); Connectivity reads it when
// it starts (restart.sh restarts the CONN_MOCCA package; boot.sh makes the link again). On a BMW the sections are 900_540 (10.25") and
// 800_480 (8.8"), made 1440 x 540 and 1280 x 480: the whole screen, as the common layout's full-width slot.
const char *const kIni = "/opt/conn/data/carplay/carplay.ini";
const char *const kIniFs = "/var/opt/hmi/data/rw/carplaymenu/carplay.ini";
bool fsAvailable();
bool g_fsOk;  // fullscreenOn() put the wide layout in place (or the HMI's own full-width slot is there)
bool brandMini();
u32 displayWidth();
bool knobDirs() {
  return g_options[OPT_KNOB].on || touchAny();
}  // the knob directions are used (tilts or touchpad gestures)
bool needConn() {
  return knobDirs() || g_options[OPT_ZOOM].on || g_altScreen;
}  // Connectivity with libcppinch.so (directions, rotation as zoom, the alt_screen probe)
// Connectivity's working copy (ini::patchConn): what CarPlay reads, once, when Connectivity starts; boot.sh links the plugin's copy
// before that. The template copy below stays for the case Connectivity writes the working copy anew (coding change).
const char *const kConn = "/var/opt/conn/carplay/carplay.ini";
const char *const kConnFs = "/var/opt/hmi/data/rw/carplaymenu/carplay-conn.ini";
// a number in a test switch file (e.g. touchpad_mm "80"), def if absent or out of lo..hi
u32 flagNum(const char *path, u32 def, u32 lo, u32 hi) {
  int fd = open(path, 0);
  if (fd < 0)
    return def;
  char b[16];
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  u32 v = 0;
  bool any = false;
  for (long i = 0; i < n && b[i] >= '0' && b[i] <= '9' && v < 100000; i++) {
    v = v * 10 + (u32)(b[i] - '0');
    any = true;
  }
  return any && v >= lo && v <= hi ? v : def;
}
bool connIniApply(bool wide, bool nudge, bool pad, bool ts, bool checkScreen = false) {
  pathmgr_unlink(kConn);  // reads Connectivity's own file
  if (!wide && !nudge && !pad && !ts) {
    unlink(kConnFs);
    logLine("CarPlayMenu: Connectivity's carplay.ini: original");
    return true;
  }
  int fd = open(kConn, 0);
  if (fd < 0) {
    unlink(kConnFs);
    logLine("CarPlayMenu: Connectivity's carplay.ini not there (yet)");
    return false;
  }
  const u32 cap = 64 * 1024;
  u8 *b = (u8 *)malloc(cap), *o = (u8 *)malloc(cap + 512);
  u32 n = 0, m = 0;
  long r;
  while (b && o && n < cap && (r = read(fd, b + n, cap - n)) > 0)
    n += (u32)r;
  close(fd);
  // the touchpad's size for the iPhone, which scales a slide by it ("Touchpad sensitivity"; 50 and 100 mm felt slow in the car, 250 better)
  u32 mm = padMm();
  char ps[200];
  snprintf(ps, sizeof ps, ini::kConnPad, mm, mm);
  // test switch screen_size "<width> <height> <mm wide> <mm high>" (with Full-screen): what the iPhone is told, for size tries
  char sw[24], sh[24], spw[32], sph[32];
  const char *scr[4] = { 0, 0, 0, 0 };
  char sl[64] = "";
  const char *ww = "Width=1184";  // the full-screen width patchConn used
  {
    u32 v[4] = { 0, 0, 0, 0 };
    int k = 0;
    int fd = checkScreen ? -1 : open("/var/opt/hmi/data/rw/carplaymenu/screen_size", 0);
    if (fd >= 0) {
      char t[64];
      long r = read(fd, t, sizeof t - 1);
      close(fd);
      for (long j = 0; j < r && k < 4; j++)
        if (t[j] >= '0' && t[j] <= '9') {
          v[k] = v[k] * 10 + (u32)(t[j] - '0');
          if (j + 1 == r || t[j + 1] < '0' || t[j + 1] > '9')
            k++;
        }
    }
    if (k >= 1 && v[0] >= 320 && v[0] <= 4096) {
      snprintf(sw, sizeof sw, "Width=%u", v[0]);
      scr[0] = sw;
    }
    if (k >= 2 && v[1] >= 240 && v[1] <= 2160) {
      snprintf(sh, sizeof sh, "Height=%u", v[1]);
      scr[1] = sh;
    }
    if (k >= 3 && v[2] >= 50 && v[2] <= 1000) {
      snprintf(spw, sizeof spw, "PhysicalWidth=%u", v[2]);
      scr[2] = spw;
    }
    if (k >= 4 && v[3] >= 20 && v[3] <= 1000) {
      snprintf(sph, sizeof sph, "PhysicalHeight=%u", v[3]);
      scr[3] = sph;
    }
    if (wide && k)
      snprintf(sl, sizeof sl, " screen_size %u x %u, %u x %u mm", v[0], v[1], v[2], v[3]);
  }
  if (b && o && n < cap && (!checkScreen || (r == 0 && ini::matchesBmwScreen(b, n, displayWidth()))))
    m = ini::patchConn(b, n, o, wide, nudge, pad ? ps : 0, ts, scr, &ww, brandMini() ? 0 : 1, displayWidth());
  if (m) {
    int w = open(kConnFs, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (w < 0 || write(w, o, m) != (long)m)
      m = 0;
    if (w >= 0)
      close(w);
  }
  free(b);
  free(o);
  if (!m) {
    unlink(kConnFs);
    logLine("CarPlayMenu: Connectivity's carplay.ini: not the expected sections, left as it is");
    return false;
  }
  if (pathmgr_symlink(kConnFs, kConn) != 0) {
    logLine("CarPlayMenu: Connectivity's carplay.ini: ln -sP failed");
    return false;
  }
  char lb[220];
  snprintf(lb, sizeof lb, "CarPlayMenu: Connectivity's carplay.ini linked:%s%s%s%s%s%s%s (read when Connectivity starts)",
           wide ? " " : "", wide ? ww + 6 : "", wide ? " wide" : "", sl, nudge ? " NudgeSupport" : "", pad ? " touchpad" : "",
           ts ? " touchscreen" : "");
  logLine(lb);
  if (pad) {
    snprintf(lb, sizeof lb, "CarPlayMenu: touchpad for CarPlay: 0..511, %u x %u mm, primary input", mm, mm);
    logLine(lb);
  }
  return true;
}
// The copies of carplay.ini for what is switched on: 1184 wide (fullscreen, on builds with ini 1 or the test switch fullscreen_ini),
// NudgeSupport (knob directions) and, in the working copy, the touchpad ("Enable touchpad") and the hidden touchscreen that "Enable
// rotation as zoom" pinches on. Nothing: the originals again.
bool iniTemplate(bool wide, bool nudge);
bool iniApply() {
  ini::miniFull() = flagGet("/var/opt/hmi/data/rw/carplaymenu/mini_full_width");  // test switch: 1280 x 480 on the MINI
  // only with the wide layout in place: a full-width picture in the stock slot would be cut off (e.g. a scanned build whose layout
  // pbwpatch.h does not know)
  bool wide = g_options[OPT_FS].on && fsAvailable() && g_fsOk &&
              (!g_build || g_build->ini || flagGet("/var/opt/hmi/data/rw/carplaymenu/fullscreen_ini"));
  bool nudge = knobDirs();
  connIniApply(wide, nudge, touchAny(), g_options[OPT_ZOOM].on);
  return iniTemplate(wide, nudge);
}
// the template's copy (Connectivity rewrites its working copy from it when coded values change)
bool iniTemplate(bool wide, bool nudge) {
  pathmgr_unlink(kIni);  // reads the original
  if (!wide && !nudge) {
    unlink(kIniFs);
    logLine("CarPlayMenu: carplay.ini: original");
    return true;
  }
  int fd = open(kIni, 0);
  if (fd < 0) {
    logLine("CarPlayMenu: carplay.ini not found");
    return false;
  }
  const u32 cap = 64 * 1024;
  u8 *b = (u8 *)malloc(cap), *o = (u8 *)malloc(cap + 64);
  u32 n = 0, m = 0;
  long r;
  while (b && o && n < cap && (r = read(fd, b + n, cap - n)) > 0)
    n += (u32)r;
  close(fd);
  if (b && o && n < cap)
    m = ini::patch(b, n, o, wide, nudge, !brandMini());
  if (m) {
    int w = open(kIniFs, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (w < 0 || write(w, o, m) != (long)m)
      m = 0;
    if (w >= 0)
      close(w);
  }
  free(b);
  free(o);
  if (!m) {
    unlink(kIniFs);
    logLine("CarPlayMenu: carplay.ini: not the expected sections, left as it is");
    return false;
  }
  if (pathmgr_symlink(kIniFs, kIni) != 0) {
    logLine("CarPlayMenu: carplay.ini: ln -sP failed");
    return false;
  }
  char lb[120];
  snprintf(lb, sizeof lb, "CarPlayMenu: carplay.ini linked:%s%s (Connectivity reads it when it starts)",
           !wide         ? ""
           : brandMini() ? (ini::miniFull() ? " 1280 wide (mini_full_width)" : " 1184 wide")
                         : " full width (900_540 1440, 800_480 1280)",
           nudge ? " NudgeSupport" : "");
  logLine(lb);
  return true;
}

// Which layout has the CarPlay state: MINI's own (mini/id5, kSsmPaths) or the HMI's common one (BMW, BMW i, Rolls-Royce;
// kSsmCommonPaths). The launcher exports the coded brand to the processes it starts (sloginfo "StarterPlugin: ENV: HMI_BRAND=02" on
// the MINI; the others by the order of the coding's va_HMI_BRAND values: 00 BMW, 01 BMW i, 03 Rolls-Royce, 04 BMW M, 05 J29; only 02
// seen in a car). The folder alone does not say it: which brand packages a unit carries follows its part number (the smaller-screen
// parts carry the MINI one whatever the car). Without the variable, a unit with the MINI layout counts as a MINI (the behaviour
// before BMW support).
// Without the variable, Connectivity's own pick says it: it chooses its CarPlay [Screen] by its brand coding (MINI 750_480 / 711_480,
// BMW 800_480 / 900_540; ini::screenBrand). The MINI layout's presence alone was wrong on BMW units that carry the MINI package (a
// BMW got the MINI's 1184 x 480 in the slot of the whole screen); it is only the last guess.
int connBrand() {
  int fd = open(kConn, 0);  // the plugin's copy when linked: 1184 / 1280 / 1440 say the same
  if (fd < 0)
    return -1;
  static u8 t[8192];
  long n = read(fd, t, sizeof t);
  close(fd);
  return n > 0 ? ini::screenBrand(t, (u32)n) : -1;
}
// The head unit's display width, as the QNX screen was set up with it: start_screen.sh maps CID_DISPLAY_RES (the coding, exported by
// the launcher to every process it starts as HMI_BRAND: "ENV: CID_DISPLAY_RES=02" in the MINI's sloginfo) 01 800 x 480, 02 1280 x 480,
// 03 1440 x 540, 04 1600 x 600, 05 1920 x 720, and links /lib/graphics/omap5430/graphics.conf to graphics-<W>_<H>.conf, the second
// source. 0 = not known.
u32 g_dispW, g_dispH;
bool g_dispDone;
u32 displayWidth() {
  if (g_dispDone)
    return g_dispW;
  g_dispDone = true;
  static const u32 kRes[5][2] = { { 800, 480 }, { 1280, 480 }, { 1440, 540 }, { 1600, 600 }, { 1920, 720 } };
  const char *v = getenv("CID_DISPLAY_RES");
  const char *how = "CID_DISPLAY_RES";
  if (v && v[0] == '0' && v[1] >= '1' && v[1] <= '5' && !v[2]) {
    g_dispW = kRes[v[1] - '1'][0];
    g_dispH = kRes[v[1] - '1'][1];
  } else {
    char t[128];
    long n = readlink("/lib/graphics/omap5430/graphics.conf", t, sizeof t - 1);
    how = "graphics.conf";
    for (long i = 0; n > 0 && i + 9 < n; i++)  // ".../graphics-1280_480.conf"
      if (t[i] == 'g' && t[i + 1] == 'r' && t[i + 2] == 'a' && t[i + 3] == 'p' && t[i + 4] == 'h' && t[i + 5] == 'i' &&
          t[i + 6] == 'c' && t[i + 7] == 's' && t[i + 8] == '-') {
        u32 w = 0, h = 0;
        long k = i + 9;
        while (k < n && t[k] >= '0' && t[k] <= '9')
          w = w * 10 + (u32)(t[k++] - '0');
        if (k < n && t[k] == '_')
          for (k++; k < n && t[k] >= '0' && t[k] <= '9';)
            h = h * 10 + (u32)(t[k++] - '0');
        if (w >= 320 && w <= 4096 && h >= 240 && h <= 2160) {
          g_dispW = w;
          g_dispH = h;
        }
        break;
      }
  }
  char b[120];
  if (g_dispW)
    snprintf(b, sizeof b, "CarPlayMenu: display %u x %u (%s)", g_dispW, g_dispH, how);
  else
    snprintf(b, sizeof b, "CarPlayMenu: display size not known (no CID_DISPLAY_RES, no graphics.conf link)");
  logLine(b);
  return g_dispW;
}
u8 g_brand;  // 0 = not looked up yet, 1 = MINI, 2 = other
bool brandMini() {
  if (!g_brand) {
    const char *v = getenv("HMI_BRAND");
    char b[160];
    int c = -1;
    if (v && v[0] == '0' && v[1] >= '0' && v[1] <= '5' && !v[2]) {
      g_brand = v[1] == '2' ? 1 : 2;
      snprintf(b, sizeof b, "CarPlayMenu: brand HMI_BRAND=%s: %s layout", v, g_brand == 1 ? "MINI" : "common (BMW)");
    } else if ((c = connBrand()) >= 0) {
      g_brand = c ? 2 : 1;
      snprintf(b, sizeof b, "CarPlayMenu: brand: HMI_BRAND %s, Connectivity's CarPlay screen is %s: %s layout",
               v ? "has an unknown value" : "not set", c ? "BMW's" : "MINI's", c ? "common (BMW)" : "MINI");
    } else {
      int fd = open(kSsmPaths[0], 0);
      if (fd < 0)
        fd = open(kSsmPaths[1], 0);
      if (fd >= 0)
        close(fd);
      g_brand = fd >= 0 ? 1 : 2;
      snprintf(b, sizeof b, "CarPlayMenu: brand: HMI_BRAND %s, %s layout", v ? "has an unknown value" : "not set",
               g_brand == 1 ? "MINI layout present: MINI" : "no MINI layout: common (BMW)");
    }
    logLine(b);
  }
  return g_brand == 1;
}
// Is CARPLAY_FULLSCREEN coded (variant 0x9C71, what CCarPlayActivity reads into its flag)? Asked of the HMI's own variant server:
// hmiplugin::getVariantServerFast() (libhmidb.so, which HmiMain3D loads) gives its plugin-cache record, whose word at +8 is the
// IHmiVariantServer (read from 1703's libhmidb: get<IHmiVariantServer> returns the record, the users load +8); that object counts only
// when its vtable slot 3 is CHmiVariantServer::isVariantSet (libhmicoding.so's export), which is then called. Anything else: not known
// (-1), nothing called. Once per HMI start.
bool kHudOnly;  // read once in CarPlayMenu_create (named as the constant it replaced)
const pbw::WideLayout *hudWideLayout();
// On the nine BMW layouts, the HMI's 0x9C71 forwards to 0xEDC. A failed lookup also returns false.
// Only accept matching readings with exactly one raw value selected (3000, byte 39, mask 0x80).
int checkedFullscreen(bool hmi, bool active, bool inactive) {
  return active != inactive && hmi == active ? (active ? 1 : 0) : -1;
}
int g_fsCoded = -2;  // -2 not asked yet, -1 not known, 0 not coded, 1 coded
int fsCoded() {
  if (g_fsCoded != -2)
    return g_fsCoded;
  g_fsCoded = -1;
  typedef void *(*GetFn)();
  typedef bool (*IsSetFn)(void *, unsigned);
  void *db = dlopen("libhmidb.so", 2), *co = dlopen("libhmicoding.so", 2);
  GetFn get = db ? (GetFn)dlsym(db, "_ZN9hmiplugin20getVariantServerFastEv") : 0;
  IsSetFn isSet = co ? (IsSetFn)dlsym(co, "_ZN17CHmiVariantServer12isVariantSetEj") : 0;
  void *rec = get && isSet ? get() : 0;
  // the pointers are checked to look like ones before they are read (word-aligned, above the first 64 KB)
  void *srv = rec && !((u32)rec & 3) && (u32)rec >= 0x10000 ? *(void **)((u8 *)rec + 8) : 0;
  if (srv && (((u32)srv & 3) || (u32)srv < 0x10000))
    srv = 0;
  void *const *vt = srv ? *(void *const *const *)srv : 0;
  if (vt && (((u32)vt & 3) || (u32)vt < 0x10000)) {
    vt = 0;
    srv = 0;
  }
  const char *why = !db || !co               ? "libhmidb / libhmicoding not loaded"
                    : !get || !isSet         ? "functions not found"
                    : !srv                   ? "no variant server"
                    : vt[3] != (void *)isSet ? "not the expected variant server"
                                             : 0;
  if (!why) {
    bool hmi = isSet(srv, 0x9c71);
    g_fsCoded = hmi ? 1 : 0;
    if (kHudOnly && !brandMini() && hudWideLayout()) {
      g_fsCoded = checkedFullscreen(hmi, isSet(srv, 0xedc), isSet(srv, 0xedb));
      if (g_fsCoded < 0)
        why = "missing or conflicting fullscreen variants";
    }
  }
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: CARPLAY_FULLSCREEN coding (variant 0x9C71): %s%s",
           g_fsCoded == 1   ? "coded"
           : g_fsCoded == 0 ? "not coded"
                            : "not known: ",
           why ? why : "");
  logLine(b);
  return g_fsCoded;
}
const char *const kConnOurs = "/var/opt/hmi/data/rw/carplaymenu/carplay-conn.ours";
// 4 uses existing coding. 6 is the experimental HUD-only layout with coding confirmed off.
// Neither path loads a build table or changes executable code.
const pbw::WideLayout *hudWideLayout() {
  char version[160];
  int fd = open(kVersion, 0);
  if (fd < 0)
    return 0;
  long n = read(fd, version, sizeof version);
  close(fd);
  return n > 0 && n < sizeof version ? pbw::wideLayout(version, (u32)n) : 0;
}
u32 fsLayout() {
  if (!g_build) {
    int coded = fsCoded();
    if (coded == 1)
      return 4;
    return kHudOnly && coded == 0 && !brandMini() && hudWideLayout() ? 6 : 0;
  }
  return brandMini() ? g_build->pbw : g_build->pbwBmw;
}
bool fsAvailable() {
  return fsLayout() != 0;
}
// MINI: writes kSsmFs from the original MINI layout and links both MINI paths (kSsmPaths) to it. BMW: the same with the common layout
// (kSsmCommonFs, kSsmCommonPaths), or on 006_017_006 only checks that the common layout already has the full-width slot. The original
// is read without the links, removed first; the other brand's links and copy go.
// apply false: only whether it would work (the menu row; nothing unlinked, written or linked, nothing logged but the verdict).
bool fullscreenLayout(bool apply = true);
void fullscreenOff();
bool fullscreenOn() {
  g_fsOk = fullscreenLayout();
  if (!g_fsOk && kHudOnly && !brandMini() && flagGet(kSsmCommonFs))
    fullscreenOff();
  return g_fsOk;
}
// Kind 4 (no known build, CARPLAY_FULLSCREEN coded): the patchers in turn, each checks the structure and refuses anything else.
u32 patchByContent(bool mini, const u8 *b, u32 n, u8 *o) {
  u32 m = mini ? pbw::patch(b, n, o) : pbw::patchCommon1703(b, n, o);
  return m ? m : mini ? pbw::patchFixed(b, n, o) : pbw::patchCommon1607(b, n, o);
}
// A coded BMW can widen the slot while Connectivity still offers only split-screen video.
// A menu probe never unlinks files. On restart read the original behind our own link.
bool needsWideVideo(bool applying = false, bool allowDual = false) {
  u32 w = displayWidth();
  if (!((w == 1280 && g_dispH == 480) || (w == 1440 && g_dispH == 540)))
    return false;
  // A touchpad-only copy still leaves the stock template visible for probing.
  if (flagGet(kConnFs) && !flagGet(kConnOurs))
    return false;
  if (flagGet(kIniFs)) {
    if (!applying || !flagGet(kConnOurs))
      return false;
    pathmgr_unlink(kIni);  // check the stock template even after boot.sh relinked our copy
  }
  int fd = open(kIni, 0);
  if (fd < 0)
    return false;
  u8 *b = (u8 *)malloc(8192);
  long n = b ? read(fd, b, 8192) : -1;
  u8 extra;
  bool ok = n > 0 && ini::supportedBmwTemplate(b, (u32)n, allowDual) && read(fd, &extra, 1) == 0;
  free(b);
  close(fd);
  return ok;
}

bool fullscreenLayout(bool apply) {
  u32 kind = fsLayout();
  if (!kind) {
    if (apply)
      logLine(g_build ? "CarPlayMenu: fullscreen: not available on this HMI build, nothing changed"
                      : "CarPlayMenu: fullscreen: HMI build not known and CARPLAY_FULLSCREEN not coded, nothing changed");
    return false;
  }
  bool mini = brandMini();
  const char *const *paths = mini ? kSsmPaths : kSsmCommonPaths;
  const char *fs = mini ? kSsmFs : kSsmCommonFs;
  const pbw::WideLayout *verified = kHudOnly && !mini ? hudWideLayout() : 0;
  // A saved switch can skip the menu probe. Recheck the template on every boot.
  // Keep an existing override through a coding change, but never offer a new one
  // for a coded display with native wide profiles.
  bool allowDual = kind == 6 || (apply && flagGet(kIniFs) && flagGet(kConnOurs));
  if ((kind == 6 && !verified) || (verified && !needsWideVideo(apply, allowDual))) {
    if (apply)
      logLine("CarPlayMenu: unsupported display or video template for experimental fullscreen");
    return false;
  }
  if (apply) {
    for (int i = 0; i < 2; i++) {
      pathmgr_unlink(kSsmPaths[i]);
      pathmgr_unlink(kSsmCommonPaths[i]);
    }
    unlink(mini ? kSsmCommonFs : kSsmFs);
  }
  int source = -1;
  {  // made again every time from the original: a plugin update changes it (1703: + the panel)
    int fd = -1;
    for (int i = 0; i < 2 && fd < 0; i++) {
      source = i;
      fd = open(paths[i], 0);
    }
    if (fd < 0) {
      if (apply)
        logLine(mini ? "CarPlayMenu: fullscreen: MINI layout not found" : "CarPlayMenu: fullscreen: common layout not found");
      return false;
    }
    const u32 cap = mini ? 256 * 1024 : 1024 * 1024;  // the common layout: 223 KB (006), 429 KB (1703), 453 KB (1903)
    u8 *b = (u8 *)malloc(cap), *o = (u8 *)malloc(cap + 256);
    u32 n = 0;
    long r;
    while (b && o && n < cap && (r = read(fd, b + n, cap - n)) > 0)
      n += (u32)r;
    close(fd);
    if (verified && (!b || !o || n == cap || r != 0 || (kind == 4 && !pbw::matchesWideLayout(verified, b, n)))) {
      free(b);
      free(o);
      if (apply)
        logLine("CarPlayMenu: fullscreen: BMW layout does not match the HMI version");
      return false;
    }
    // A coded display uses the HMI's own slot. A verified layout already passed the slot check.
    bool nativeSlot = !mini && (kind == 1 || kind == 4) && b && o && n < cap &&
                      (verified || pbw::hasFullscreen006(b, n) || pbw::hasFullscreenNamed(b, n) || pbw::hasFullscreenIndexed(b, n));
    if (!mini && (kind == 1 || nativeSlot)) {
      bool ok = nativeSlot;
      free(b);
      free(o);
      if (!apply)
        return ok && (kind == 1 || verified);
      unlink(fs);
      logLine(ok ? "CarPlayMenu: fullscreen: common layout has the full-width slot (IsCarPlayFullscreen), no layout change"
                 : "CarPlayMenu: fullscreen: not the common iDrive 5 layout of this HMI build, nothing changed");
      return ok;
    }
    u32 m = !(b && o && n < cap) ? 0
            : kind == 6          ? pbw::wideCopy(verified, b, n, o)
            : kind == 4          ? patchByContent(mini, b, n, o)
            : !mini              ? (kind == 3   ? pbw::patchCommon1607(b, n, o)
                                    : kind == 5 ? pbw::patchCommonRef(b, n, o)
                                                : pbw::patchCommon1703(b, n, o))
            : kind == 2          ? pbw::patchFixed(b, n, o, flagGet("/var/opt/hmi/data/rw/carplaymenu/mini_full_width"))
                                 : pbw::patch(b, n, o);
    // 1703 Build 79 and other index-named common layouts with 1703's CarPlay shape (no IsCarPlayFullscreen, the slot's width a
    // reference): found by shape, so a scanned build (pbwBmw 2) gets it too; a named layout never matches it
    if (!m && !mini && kind == 2 && b && o && n < cap && (m = pbw::patchCommonRef(b, n, o)) != 0 && apply)
      logLine("CarPlayMenu: fullscreen: common layout by index with the slot width by reference (1703-490 Build 79 shape)");
    if (!apply) {
      free(b);
      free(o);
      return m != 0;
    }
    if (m) {
      int w = open(fs, O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (w < 0 || write(w, o, m) != (long)m)
        m = 0;
      if (w >= 0)
        close(w);
    }
    // a layout keyed on IsCarPlayFullscreen needs the HMI's flag code (kind 1), which the build table (or the scan) did not give
    bool keyed = !m && !mini && b && n < cap && (pbw::hasFullscreenNamed(b, n) || pbw::hasFullscreenIndexed(b, n));
    free(b);
    free(o);
    if (!m) {
      unlink(fs);
      logLine(kind == 4 ? "CarPlayMenu: fullscreen: CARPLAY_FULLSCREEN coded, but no layout this plugin knows, nothing changed"
              : keyed
                  ? "CarPlayMenu: fullscreen: the common layout is keyed on IsCarPlayFullscreen, but no CARPLAY_FULLSCREEN flag "
                    "code is known for this HMI build, nothing changed"
              : mini ? "CarPlayMenu: fullscreen: not the MINI iDrive 5 layout of this HMI build, nothing changed"
                     : "CarPlayMenu: fullscreen: not the common iDrive 5 layout of this HMI build, nothing changed");
      return false;
    }
    logLine("CarPlayMenu: fullscreen: wide CarPlay layout written");
  }
  int linked = 0;
  for (int i = 0; i < 2; i++) {
    bool ok = pathmgr_symlink(fs, paths[i]) == 0;
    if (ok && (!verified || i == source))
      linked++;
  }
  if (!linked) {
    logLine("CarPlayMenu: fullscreen: ln -sP failed");
    return false;
  }
  logLine("CarPlayMenu: fullscreen: layout linked (HMI reads it when it starts)");
  return true;
}
// "Add route guidance to HUD", part 1: the iPhone only sends guidance to an accessory that declares it in its iAP2 identification. That is
// done by librghook.so (src/rghook.c) inside mm-ipod, the iAP2 process Connectivity starts: it puts the route guidance messages and a
// RouteGuidanceDisplayComponent into IdentificationInformation, asks for StartRouteGuidanceUpdates and writes what arrives to
// /var/iap/pps/routeguidance (a session alias to RAM snapshots). To get into mm-ipod whoever starts it, /opt/conn/bin/carplay/mm-ipod is shadowed (ln -sP) by a script
// that puts librghook.so in front of LD_PRELOAD (it passes the other write() calls on) and runs a copy of the original binary. Applies at mm-ipod's next start.
const char *const kMmipod = "/opt/conn/bin/carplay/mm-ipod";
const char *const kMmipodBin = "/var/opt/hmi/data/rw/carplaymenu/bin/mm-ipod";  // same name: slay/pidin find it
const char *const kMmipodWrap = "/var/opt/hmi/data/rw/carplaymenu/mm-ipod";
const char *const kRghook = "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/librghook.so";
long fileSize(const char *path) {  // -1 = no such file (or not readable)
  int fd = open(path, 0);
  if (fd < 0)
    return -1;
  long n = lseek(fd, 0, 2 /* SEEK_END */);
  close(fd);
  return n;
}
long elfSize(const char *path) {  // the size of an ELF file; -1 = none, or not ELF (a script: another installer's wrapper)
  int fd = open(path, 0);
  if (fd < 0)
    return -1;
  u8 m[4] = { 0, 0, 0, 0 };
  long k = read(fd, m, 4);
  long n = k == 4 && m[0] == 0x7f && m[1] == 'E' && m[2] == 'L' && m[3] == 'F' ? lseek(fd, 0, 2 /* SEEK_END */) : -1;
  close(fd);
  return n;
}
// The copy is made as <to>.tmp, checked against the original's size and only then renamed into place (1.4.4). Until then it was
// written under its own name: a power cut during the copy (1-2 MB) left a cut binary that was never copied again (only a missing copy
// was), so mm-ipod or Connectivity could not start while the option stayed on.
bool copyFile(const char *from, const char *to, unsigned mode) {
  char tmp[160];
  snprintf(tmp, sizeof tmp, "%s.tmp", to);
  int in = open(from, 0);
  if (in < 0)
    return false;
  int out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (out < 0) {
    close(in);
    return false;
  }
  static u8 b[16384];
  long r, total = 0;
  bool ok = true;
  while ((r = read(in, b, sizeof b)) > 0) {
    if (write(out, b, (unsigned long)r) != r) {
      ok = false;
      break;
    }
    total += r;
  }
  long want = lseek(in, 0, 2 /* SEEK_END */);
  close(in);
  close(out);
  if (!ok || r < 0 || total != want || fileSize(tmp) != want) {
    unlink(tmp);
    return false;
  }
  chmod(tmp, mode);
  if (rename(tmp, to) != 0) {
    unlink(tmp);
    return false;
  }
  return true;
}
// A system binary shadowed (ln -sP) by a script that puts a library of ours in front of LD_PRELOAD and runs a copy of the original
// (same name, for slay/pidin/starter). Applies at the process's next start; boot.sh makes the link again at every boot.
struct Shadow {
  const char *sys, *bin, *wrap, *preload, *pre, *label;
};
const Shadow kRouteGuidanceShadow = {
  kMmipod, kMmipodBin, kMmipodWrap, kRghook, "[ -d /var/iap/pps ] || mkdir -p /var/iap/pps\n", "route guidance: mm-ipod"
};
// "Remap iDrive touch panel", two-finger pinch: libcppinch.so (src/pinch.c) in Connectivity replaces CarPlay's touchpad HID
// with a two-finger one; the second finger comes from the file touchHook writes (kPad).
const Shadow kConnectivityShadow = { "/opt/conn/bin/Connectivity",
                                     "/var/opt/hmi/data/rw/carplaymenu/bin/Connectivity",
                                     "/var/opt/hmi/data/rw/carplaymenu/Connectivity",
                                     "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/libcppinch.so",
                                     "",
                                     "touchpad pinch: Connectivity" };
bool shadowOn(const Shadow &s) {
  char b[200];
  if (!flagGet(s.preload)) {
    snprintf(b, sizeof b, "CarPlayMenu: %s: %s missing in the plugin folder", s.label, s.preload);
    logLine(b);
    return false;
  }
  pathmgr_unlink(s.sys);  // reads the original, not its own script
  mkdir("/var/opt/hmi/data/rw/carplaymenu/bin", 0777);
  // The copy again when it is missing or not a binary, or when its size is not the original's (1.4.4): a copy cut by a power cut, or
  // one from before a software update of the head unit (an old binary with the new libraries) kept mm-ipod / Connectivity from
  // running. Only ever from an ELF original: a system path that is not one (another installer's script) leaves a good copy alone.
  long want = elfSize(s.sys), have = elfSize(s.bin);
  if (have < 0 || (want > 0 && have != want)) {
    if (want <= 0) {
      snprintf(b, sizeof b, "CarPlayMenu: %s: %s is not a binary%s", s.label, s.sys, have < 0 ? ": nothing to copy" : ": the copy kept");
      logLine(b);
      if (have < 0)
        return false;
    } else {
      if (have >= 0 || flagGet(s.bin)) {
        snprintf(b, sizeof b, "CarPlayMenu: %s: the copy (%ld bytes) is not the original (%ld bytes): copied again", s.label, have,
                 want);
        logLine(b);
      }
      if (!copyFile(s.sys, s.bin, 0755)) {
        snprintf(b, sizeof b, "CarPlayMenu: %s: binary not copied", s.label);
        logLine(b);
        return false;
      }
    }
  }
  // In the car /var is a link the launcher makes during boot: the wrapper uses the same files on the disk if it does not exist yet.
  const char *rw = "/var/opt/hmi/data/rw/";
  u32 rl = 0;
  while (rw[rl])
    rl++;
  const char *pre = s.preload, *bin = s.bin;
  bool rel = true;
  for (u32 k = 0; k < rl; k++)
    if (pre[k] != rw[k] || bin[k] != rw[k])
      rel = false;
  // 1.4.4: the process starts even when a file of ours is gone: without the library if it is missing, and the original binary from
  // the disk (/fs/sda0, not through this link) if the copy is missing (before, exec failed and CarPlay / Connectivity did not start).
  char sc[1024];
  int n;
  if (rel)
    n = snprintf(sc, sizeof sc,
                 "#!/bin/ksh\n# CarPlayMenu: %s with %s\nR=/var/opt/hmi/data/rw; [ -d $R ] || R=/fs/sda1/opt/hmi/data/ID5\n"
                 "%sL=$R/%s\nB=$R/%s\n[ -x $B ] || B=/fs/sda0%s\n[ -f $L ] && export LD_PRELOAD=$L${LD_PRELOAD:+:$LD_PRELOAD}\n"
                 "exec $B \"$@\"\n",
                 s.label, s.preload, s.pre, pre + rl, bin + rl, s.sys);
  else
    n = snprintf(sc, sizeof sc,
                 "#!/bin/ksh\n# CarPlayMenu: %s with %s\n%sL=%s\nB=%s\n[ -x $B ] || B=/fs/sda0%s\n"
                 "[ -f $L ] && export LD_PRELOAD=$L${LD_PRELOAD:+:$LD_PRELOAD}\nexec $B \"$@\"\n",
                 s.label, s.preload, s.pre, s.preload, s.bin, s.sys);
  int fd = n > 0 && n < (int)sizeof sc ? open(s.wrap, O_WRONLY | O_CREAT | O_TRUNC, 0755) : -1;
  if (fd < 0 || write(fd, sc, (unsigned long)n) != n) {
    if (fd >= 0)
      close(fd);
    snprintf(b, sizeof b, "CarPlayMenu: %s: wrapper not written", s.label);
    logLine(b);
    return false;
  }
  close(fd);
  chmod(s.wrap, 0755);
  if (pathmgr_symlink(s.wrap, s.sys) != 0) {
    snprintf(b, sizeof b, "CarPlayMenu: %s: ln -sP failed", s.label);
    logLine(b);
    return false;
  }
  snprintf(b, sizeof b, "CarPlayMenu: %s now loads %s (from its next start)", s.label, s.preload);
  logLine(b);
  return true;
}
void shadowOff(const Shadow &s) {
  pathmgr_unlink(s.sys);
  unlink(s.wrap);
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: %s: original binary again (from its next start)", s.label);
  logLine(b);
}
bool routeGuidanceOn() {
  return shadowOn(kRouteGuidanceShadow);
}
// Connectivity with libcppinch.so: knob directions (tilts, touchpad gestures), rotation as zoom and the two-finger touchpad (pinch).
// The test switch no_pinch in kCfgDir only keeps the one-finger touchpad HID (the library reads it); the rest still needs the library.
bool connOn() {
  return shadowOn(kConnectivityShadow);
}
void routeGuidanceOff() {
  shadowOff(kRouteGuidanceShadow);
}

// Both touchpad fingers for libcppinch.so in Connectivity (struct pad in pinch.c), at every touchpad event.
const char *const kPad = "/dev/shmem/carplaymenu-pad";
void padWrite(const Finger *f) {
  struct {
    u32 magic, seq, ms;
    u16 x1, y1, x2, y2;
    u8 down1, down2, pad[2];
  } r;
  static u32 seq;
  r.magic = 0x50414432u;
  r.seq = ++seq;
  r.ms = hud::nowMs();
  r.x1 = (u16)f[0].x;
  r.y1 = (u16)f[0].y;
  r.x2 = (u16)f[1].x;
  r.y2 = (u16)f[1].y;
  r.down1 = f[0].on;
  r.down2 = f[1].on;
  r.pad[0] = r.pad[1] = 0;
  int fd = open(kPad, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0)
    return;
  long w = write(fd, &r, sizeof r);
  (void)w;
  close(fd);
}

void fullscreenOff() {
  g_fsOk = false;
  for (int i = 0; i < 2; i++) {
    pathmgr_unlink(kSsmPaths[i]);
    pathmgr_unlink(kSsmCommonPaths[i]);
  }
  unlink(kSsmFs);
  unlink(kSsmCommonFs);
  logLine("CarPlayMenu: fullscreen: original layout");
}

// Bootloop guard (boot.sh): boot.sh writes boot_pending at every boot; a boot counts as good once the HMI has run kStableS with the
// plugin, and then the file goes. Three failed boots in a row put boot.sh in safe mode (safe_mode): nothing below is applied, the menu
// only saves the switches. "Restart to apply" leaves safe mode, and its reboot does not count as a failed boot.
const char *const kBootPending = "/var/opt/hmi/data/rw/carplaymenu/boot_pending";
const char *const kSafeMode = "/var/opt/hmi/data/rw/carplaymenu/safe_mode";
const char *const kRestartAsked = "/var/opt/hmi/data/rw/carplaymenu/restart_asked";  // boot.sh: the next boot is not a failed one
// boot_pending deleted, or a line in the log that says why not (a path that does not reach boot.sh's folder would count every boot)
void bootPendingGone(const char *why) {
  if (unlink(kBootPending) != 0 && flagGet(kBootPending)) {
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: boot guard: %s: %s could not be deleted (the boot may count as failed)", why, kBootPending);
    logLine(b);
  }
}
const u32 kStableS = 60;
bool g_safe;
void *stableThread(void *) {
  for (u32 i = 0; i < kStableS * 2; i++)
    usleep(500000);
  bootPendingGone("HMI up for a minute");
  logLine(g_safe ? "CarPlayMenu: boot guard: HMI up for a minute (safe mode stays until Restart to apply)"
                 : "CarPlayMenu: boot guard: HMI up for a minute, this boot counts as good");
  return 0;
}
void startStableTimer() {
  int t;
  if (pthread_create(&t, 0, stableThread, 0) == 0)
    return;
  bootPendingGone("no timer");  // no timer: the old rule (the plugin started)
  logLine("CarPlayMenu: boot guard: timer thread failed, boot counted as good now");
}

// Applied when the plugin loads (HMI start), from what was stored: hence "Restart to apply".
// HUD-only mode (one plugin since 1.6.0; until then a second build, libCarPlayMenu-hud.so with CPM_HUD_ONLY, and a cut-down XML):
// the installer's turn-by-turn install (--hud, the default on iDrive 6 and for HMI builds it does not know) writes the marker hud_only
// into the plugin folder. Then the plugin patches no HMI code and installs no hook, so any build will do; the directions are drawn
// from mm-ipod (librghook, which reads the same switch files when a CarPlay session starts), so its rows apply at the next CarPlay
// connection. On iDrive 6 the menu shows only with the car coded for apps (A4A); without that the HMI never starts it and nothing
// else changes (boot.sh skips its bootloop guard with hud_only). The rows this mode cannot use are hidden at start (rowsShown).
const char *const kHudOnlyMark = "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/hud_only";
// The HUD-only menu's "Enable touchpad" and "Touchpad sensitivity" (1.5.0, issue #29: BMW F06, iDrive 6 HMI ID5_2403-525-2403A
// Build 1, a --hud install): iDrive 6's HMI passes the touchpad to CarPlay itself, but Connectivity's carplay.ini there had no
// [TouchPadInput] and its coding could not add one, so the touchpad did nothing in CarPlay. Its owner put a copy with the section
// (iniwide.h kConnPad) as carplaymenu/carplay-conn.ini, which boot.sh already links over the working copy at boot: a swipe then
// moved CarPlay's selection. This writes that copy (connIniApply, the touchpad only; Restart to apply, then Connectivity reads it).
// Only on iDrive 6 (the installer's marker idrive6): iDrive 5's HMI needs the full plugin's touch hook. A copy is removed only when
// this wrote it (carplay-conn.ours), so one made by hand stays.
const char *const kIdrive6 = "/var/opt/hmi/data/rw/carplaymenu/idrive6";
void hudPadApply() {
  bool pad = g_options[OPT_PAD].on && flagGet(kIdrive6);
  if (g_options[OPT_PAD].on && !pad)
    logLine("CarPlayMenu: touchpad: the HUD-only menu sets it up on iDrive 6 only (iDrive 5 needs the full install's hook)");
  // Only request wide video after the corresponding layout succeeded.
  bool wide = g_options[OPT_FS].on && fsAvailable() && g_fsOk;
  if (!wide && !flagGet(kConnOurs) && (!pad || flagGet(kConnFs) || flagGet(kIniFs))) {
    return;  // Leave unowned copies alone.
  }
  bool checked = wide && !brandMini() && hudWideLayout();
  bool ok = connIniApply(wide, false, pad, false, checked);
  flagSet(kConnOurs, ok && (pad || wide));
  if (!wide) {
    if (flagGet(kIniFs))
      pathmgr_unlink(kIni);
    unlink(kIniFs);
    return;
  }
  if (!checked && fsLayout() != 6) {
    iniTemplate(true, false);
    return;
  }
  if (!ok || !flagGet(kConnOurs) || !iniTemplate(true, false)) {
    fullscreenOff();
    pathmgr_unlink(kConn);
    pathmgr_unlink(kIni);
    unlink(kConnFs);
    unlink(kIniFs);
    // A failed fullscreen change must not silently disable a working touchpad.
    bool restored = pad && connIniApply(false, false, true, false);
    if (!restored)
      unlink(kConnFs);
    flagSet(kConnOurs, restored);
    logLine("CarPlayMenu: experimental video setup failed, reverted the layout");
  }
}

// Connectivity with libcppinch.so for the HUD picture (the alt-screen probe and the player). Full install: whenever something needs it
// (needConn). HUD-only (1.6.0): only while a HUD picture row is on (alt_screen), and with no_pinch, so libcppinch.so keeps CarPlay's
// own one-finger touchpad (iDrive 6's HMI does the touchpad itself); off: the wrapper goes at the next boot.
const char *const kNoPinch = "/var/opt/hmi/data/rw/carplaymenu/no_pinch";
void hudConn() {
  if (!kHudOnly) {
    if (needConn())
      connOn();
    return;
  }
  if (g_altScreen) {
    flagSet(kNoPinch, true);
    connOn();
  } else
    shadowOff(kConnectivityShadow);
}

void mapAreaFollow();
void applyAtStart() {
  char b[200];
  if (kHudOnly) {
    snprintf(b, sizeof b, "CarPlayMenu: start (HUD-only menu): hud=%d fill=%d blink=%d colour=%u touchpad=%d (%u mm)%s",
             g_options[OPT_HUD].on, g_options[OPT_FILL].on, g_options[OPT_BLINK].on, flagNum(kHudColour, 5, 0, 31),
             g_options[OPT_PAD].on, padMm(), flagGet(kIdrive6) ? " iDrive 6" : "");
    logLine(b);
    if (g_safe) {  // boot.sh guards the turn-by-turn install too: no layout link, carplay.ini copy or Connectivity wrapper
      logLine("CarPlayMenu: SAFE MODE (boot.sh: 3 failed boots in a row): no switch applied; Restart to apply leaves safe mode");
      return;
    }
    if (g_options[OPT_FS].on && fsAvailable())
      fullscreenOn();  // recreate the layout link after reboot
    else if (g_options[OPT_FS].on) {
      fullscreenLayout();  // logs why not
      // boot.sh can already have linked the previous run's layout before coding was read.
      if (flagGet(kSsmCommonFs))
        fullscreenOff();
    }
    hudPadApply();  // Connectivity's carplay.ini copy for the next boot (iDrive 6 touchpad, full screen)
    if (g_altScreen)
      hudConn();  // the HUD picture: Connectivity's wrapper made again (a new binary copy after a software update)
    return;  // the rest: mm-ipod reads the switches when CarPlay connects
  }
  if (g_safe) {
    logLine("CarPlayMenu: SAFE MODE (boot.sh: 3 failed boots in a row): no switch applied; Restart to apply leaves safe mode");
    return;
  }
  mapAreaFollow();
  snprintf(b, sizeof b, "CarPlayMenu: start: fullscreen=%d knob=%d touchpad=%d (%u mm) tap=%d two-finger=%d zoom=%d hud=%d%s%s",
           g_options[OPT_FS].on, g_options[OPT_KNOB].on, g_options[OPT_PAD].on, padMm(), g_options[OPT_TAP].on,
           g_options[OPT_TWO].on, g_options[OPT_ZOOM].on, g_options[OPT_HUD].on, g_media ? " media_gestures" : "",
           g_padTilts ? " touchpad_tilts" : "");
  logLine(b);
  if (debugLog())
    logLine("CarPlayMenu: debug_log: per-event lines on");
  hud::g_log = logLine;
  hud::g_debug = debugLog;
  if (g_options[OPT_HUD].on) {
    routeGuidanceOn();
    hud::enable(true);
  }  // the iPhone sends guidance (librghook) + drawing on the HUDTerminal (hud.h)
  if (g_options[OPT_FS].on && fsAvailable()) {
    fullscreenOn();  // the link goes away at a reboot: made again for the next HMI start
    if (g_build && g_build->fsN)
      patchWords("carplay_fullscreen (no CARPLAY_FULLSCREEN coding needed)", g_build->fs, g_build->fsN);
  } else if (g_options[OPT_FS].on)
    logLine("CarPlayMenu: fullscreen: not available on this HMI build");
  if (g_options[OPT_KNOB].on) {
    if (g_build)
      patchWords("carplay_tilt", g_build->tilt, g_build->tiltN);
    else
      logLine("CarPlayMenu: carplay_tilt: unknown HMI build");
  }
  if (touchAny())
    installTouchHook();
  if (knobDirs())
    installCtlHook();
  if (g_options[OPT_CCF].on)
    installCcHook();  // logs every Check Control message; cc_filter IDs get no popup
  else
    logLine("CarPlayMenu: Check Control filter: off (Tester options), not hooked");
  if (needConn())
    connOn();  // directions and zoom: Connectivity with libcppinch.so (its next start)
  iniApply();  // width, NudgeSupport, touchpad, touchscreen (Connectivity's next start)
  if (g_media && touchAny() && !g_options[OPT_TWO].on)
    hud::start();  // MOST client for the volume
}

// ---- menu handlers ------------------------------------------------------------------------------------------------------------------
bmw::PluginApp *g_app;

void setOpt(int i, bool on) {
  Option &o = g_options[i];
  o.on = on;
  char p[128];
  optPath(i, p, sizeof p);
  mkdir(kCfgDir, 0777);
  flagSet(p, on);
  g_app->updateModel(o.model, on);
}
// "CarPlay map in HUD (beta)": the iPhone's cluster map (CarPlay's alternate screen, altscreen.h) decoded and drawn in the HUD's map
// area through clusterhud (hudvideo.h, sender 1). Needs two switch files with numbers, so not setOpt's "1":
//  - hud_video: on = back from hud_video.off (the numbers set before, e.g. the full-width HUD of the F54) or, the first time, the
//    nominal map box "248 116 0 0 0 438 0 1 40" (all colours since 2.0.0-beta.8, 64 before; sender 1 = clusterhud, palette kept at 40 %; full width stays an opt-in
//    by hand); off = renamed to hud_video.off, numbers kept;
//  - alt_screen (and alt_screen_url) when there is none: "248 116 2 1 2 16 1 300 10" (LIVI's description, stream 111 taken, show the
//    map, 300 dpi, 10 fps) and URL 9 of the car session of 2026-12-09 (map only, the car centred); written only then, marked by
//    hud_video.ours, and removed again with the option. One set by hand stays.
// Connectivity reads alt_screen when it starts and libcppinch.so comes with the wrapper (needConn): applies after Restart to apply.
// Full install only (the HUD-only install has no libcppinch.so). Car 2026-12-09: CarPlay dropped with reason 248 at times with the
// video on (open): hence beta, off by default.
const char *const kHudVideoAlt = "248 116 2 1 2 16 1 300 25";
const char *const kHudVideoUrl = "maps:/car/instrumentcluster/map?showETA=no&maneuverLayout=topAligned&showSpeedLimit=no";
const char *const kHudVideoDef = "248 116 0 0 0 438 0 1 40";
// "CarPlay guidance in HUD (beta)", native guidance: CarPlay's own turn card (DashBoard's instruction card, itemType 2: maneuver arrow,
// distance, street; no map) asked for with this URL and drawn by the same player as C05 pictures. The card changes only at a new
// distance or maneuver (DiPlay: 0-5 kbit/s against 0.3-4 Mbit/s for the map), so few pictures go over MOST. Car-untested.
const char *const kCardUrl = "maps:/car/instrumentcluster/instructioncard";
// "Guidance in HUD" with map / Waze mode (car 2026-12-11): the cluster screen with the turn bar across the top (Waze: a black bar
// over its map; Apple Maps: its card). Apple Maps mode asks for the card alone (kCardUrl): nothing at all without a route.
const char *const kGuideUrl = "maps:/car/instrumentcluster?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=no";
// "Map in HUD" with "HUD mode" Full HUD: the guidance view (map, the turn card in the top left corner, no ETA, no speed limit), so the
// card sits above the HUD's own speed on the left (the F54: pipplayer.cpp's speed box) instead of across the map's top
const char *const kFullHudUrl = "maps:/car/instrumentcluster?showETA=no&maneuverLayout=leftAligned&showSpeedLimit=no";
// "Map in cluster" (the G-series picture-in-picture): the plain map URL, without options, as Klepic95's car-verified G-series build
// asks for it; there a URL with options made the iPhone withdraw the map (an empty suggestUI)
const char *const kClusterMapUrl = "maps:/car/instrumentcluster/map";
// "Guidance settings" (hud_guidance_mode): 0 with map, 1 Apple Maps mode (the card, its grey drawn transparent by the player),
// 2 Waze mode (kGuideUrl, the player keeps only the top bar)
int numsRead(const char *path, int *v, int cap);
int guideMode() {
  char p[128];
  int v[1];
  snprintf(p, sizeof p, "%s/hud_guidance_mode", kCfgDir);
  return numsRead(p, v, 1) == 1 && v[0] >= 0 && v[0] <= 2 ? v[0] : 0;
}
void fileWrite(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0)
    return;
  long w = write(fd, text, strLen(text));
  (void)w;
  close(fd);
}
int fpsDefault();
// alt_screen's first numbers: kHudVideoAlt with the car's frame rate in place of its 25
void altWriteDefault(const char *path) {
  char b[64];
  snprintf(b, sizeof b, "248 116 2 1 2 16 1 300 %d", fpsDefault());
  fileWrite(path, b);
}
void hudVideoSet(bool on) {
  char v[128], off[128], alt[128], altOff[128], url[128], ours[128];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  snprintf(off, sizeof off, "%s/hud_video.off", kCfgDir);
  snprintf(alt, sizeof alt, "%s/alt_screen", kCfgDir);
  snprintf(altOff, sizeof altOff, "%s/alt_screen.off", kCfgDir);
  snprintf(url, sizeof url, "%s/alt_screen_url", kCfgDir);
  snprintf(ours, sizeof ours, "%s/hud_video.ours", kCfgDir);
  mkdir(kCfgDir, 0777);
  if (on) {
    if (!flagGet(v) && !(flagGet(off) && rename(off, v) == 0))
      fileWrite(v, kHudVideoDef);
    if (!flagGet(alt)) {
      if (!(flagGet(altOff) && rename(altOff, alt) == 0))
        altWriteDefault(alt);
      if (!flagGet(url))
        fileWrite(url, kHudVideoUrl);
      flagSet(ours, true);
    }
  } else {
    if (flagGet(v)) {
      unlink(off);
      rename(v, off);
    }
    if (flagGet(ours)) {  // ours: written with the option, so put away with it (its numbers kept for the map settings)
      unlink(altOff);
      rename(alt, altOff);
      unlink(url);
      flagSet(ours, false);
    }
  }
  g_options[OPT_HUDVIDEO].on = flagGet(v);
  g_altScreen = flagGet(alt);
  g_app->updateModel(g_options[OPT_HUDVIDEO].model, g_options[OPT_HUDVIDEO].on);
}
// The URL the iPhone is asked for, written whenever the place or the guidance mode is picked (read when Connectivity starts):
// k 2 (Guidance in HUD): kCardUrl in Apple Maps mode, else kGuideUrl; the map in the HUD with Full HUD: kFullHudUrl; the map in the
// HUD: kHudVideoUrl; the map in the cluster (k 1): kClusterMapUrl
bool fullHudPicked();
void urlFor(int k) {
  char url[128];
  snprintf(url, sizeof url, "%s/alt_screen_url", kCfgDir);
  unlink(url);
  fileWrite(url, k >= 2                      ? (guideMode() == 1 ? kCardUrl : kGuideUrl)  // 2 and 3: guidance in HUD / in cluster
                 : k == 0 && fullHudPicked() ? kFullHudUrl
                 : k == 1                    ? kClusterMapUrl
                                             : kHudVideoUrl);
}

// ---- "HUD settings": the HUD map's settings and the tester options ---------------------------------------------------------------
// The map's numbers live in hud_video (what is drawn: w h colours x y seg tx sender keep display) and alt_screen (what the iPhone is
// told: w h description main 111 MB show dpi maxFPS appearance); with the map off in hud_video.off / alt_screen.off. A choice
// rewrites only its own fields there, so numbers set by hand in the other fields stay. What the menu shows is read back from them.
//  - HUD mode: Normal = the map box 248 x 116 at 0 (the iPhone 248 x 116); Full HUD = the HUD's whole box as the player saw it from
//    clusterhud (carplaymenu/hud_area "w h x y", width down to a multiple of 4): the 6WB's 250 x 116 at (-66,-27) -> 248 x 116 there
//    (issue #89); without it 408 x 119 at -158, the F54's whole HUD (car 2026-12-09; the iPhone 408 x 120), which hud_area repeats.
//  - HUD colours: hud_video's colours and clusterhud's bmp_colours: 64, 128 or all (0 / 1 = no cut; ~400 ms a picture at full width);
//    1024 / 2048: no count cut, clusterhud's bmp_bits "3 4 3" / "4 4 3" (bits a channel of a 32-bit picture, the 6WB's). All colours
//    leaves bmp_bits to clusterhud: 4096 (4 4 4) on the 6WB since 0.5.11, every colour of the 16-bit MINI digital.
//  - The dpi told to the iPhone is 300 (times Map scale below). Up to 2.0.0-beta.19 a "Map scale" page picked 100, 200 or 300 (its ids
//    186-200, states 187 / 862 / 316, rows 899 / 201, texts 42-45 and 83 are retired, never to be reused); dpiFollow puts a car that
//    kept 100 or 200 back on 300.
//  - Map scale (was "Map detail"): the iPhone is told a screen 1x, 1.25x, 1.5x, 1.75x or 2x the drawn size (and the dpi times the same, so the scale stays); the
//    player averages it down to the drawn size (hudvideo.h toBgra). Whether the iPhone draws finer or just more map: a car test.
// Applies after Restart to apply (Connectivity and the player read the files when they start; clusterhud its prefs).
struct Pick {
  unsigned action, model;
  const char *word, *label;
};
const Pick kMapSize[2] = { { 161, 162, "normal", "Normal" }, { 165, 166, "full", "Full HUD" } };
// index 2 stays All colours (older ticks and tests); the menu shows 64, 128, 1024, 2048, All
const Pick kMapCol[5] = { { 173, 174, "64", "64 colours" },       { 177, 178, "128", "128 colours" }, { 181, 182, "all", "All colours" },
                          { 749, 750, "1024", "1024 colours" },  { 753, 754, "2048", "2048 colours" } };
// Map scale ("Map detail" up to 2.0.0-beta.19) in hundredths; on the car (2026-12-11) a higher one gave more map and a smaller position arrow, not finer lines
const Pick kMapDet[5] = { { 205, 206, "100", "1x" }, { 557, 558, "125", "1.25x" }, { 209, 210, "150", "1.5x" },
                          { 561, 562, "175", "1.75x" }, { 213, 214, "200", "2x" } };
const Pick kGuide[3] = { { 569, 570, "0", "With map" }, { 573, 574, "1", "Apple Maps mode" }, { 577, 578, "2", "Waze mode" } };
const unsigned kRowsBlack[] = { 269, 903 };  // "Black map background" on the HUD and the Cluster page
// Type 4 (the packetizer batch) and MOST High are the two the MINI digital cluster takes (2026-12-11): forcing one. MOST High is type 2
// since 2.0.0-beta.15 (clusterhud 0.5.16 sends every MOST High call as type 2, the fastest in the car, issue #89; a kept 1 or 3 is read
// as 2 by the service and shows on this row). Type 0 puts only the small calls on the control channel: clusterhud 0.5.17 never sends a
// picture (C05) as type 0, it goes as type 2 (or inside a type 4 batch), hence "Type 0 (small calls only)"
const Pick kMostTx[4] = { { 228, 229, "auto", "Automatic" }, { 232, 233, "0", "Type 0" }, { 236, 237, "2", "Type 2" }, { 593, 594, "4", "Type 4" } };
// Tester options > Wait time: clusterhud prefs/call_wait, ms a single call waits for its answer at most (none = the answer or 300 ms)
const Pick kCallWait[5] = { { 620, 621, "ack", "Wait for answer" }, { 624, 625, "10", "10 ms" }, { 628, 629, "20", "20 ms" },
                            { 632, 633, "50", "50 ms" }, { 636, 637, "75", "75 ms" } };
const int kCallWaitMs[5] = { 0, 10, 20, 50, 75 };
// Map settings > Frame rate (Tester options up to 2.0.0-beta.19): alt_screen's ninth number, the maxFPS the iPhone is told for the
// map. The default follows the car (fpsDefault): 10 on a MOST cluster or HUD, where every picture goes over MOST as C05 calls and more
// only queue up, 25 on a SOME/IP cluster (the G-series picture-in-picture takes H.264 over Ethernet). A pick is kept as map_fps_picked
// and wins from then on; until then fpsFollow puts alt_screen on the car's default at every start (up to 2.0.0-beta.19 every car had
// 25, since 2.0.0-beta.5; the MINI digital cluster took the sample video at about 40 pictures a second in a car, 2026-12-12)
const Pick kFps[6] = { { 679, 680, "10", "10 fps" }, { 683, 684, "15", "15 fps" }, { 687, 688, "20", "20 fps" },
                       { 720, 721, "25", "25 fps" }, { 724, 725, "30", "30 fps" }, { 728, 729, "40", "40 fps" } };
const int kFpsVal[6] = { 10, 15, 20, 25, 30, 40 };
bool profileLine(const char *text, const char *key, const char **val);
// The car's cluster speaks SOME/IP: car_profile's transport=someip (else its someip=1), written by the installer app from what the car
// answered; without a profile, the installer's cluster choice (carplaymenu/cluster "kombi": an Ethernet KOMBI answered, no MOST
// HUDTerminal wanted). Anything else (most, both, none) is a MOST car.
bool someipCar() {
  char p[128], b[512];
  snprintf(p, sizeof p, "%s/car_profile", kCfgDir);
  int fd = open(p, 0);
  if (fd >= 0) {
    long n = read(fd, b, sizeof b - 1);
    close(fd);
    b[n > 0 ? n : 0] = 0;
    const char *v;
    if (profileLine(b, "transport=", &v) && (*v == 's' || *v == 'm'))
      return *v == 's';
    if (profileLine(b, "someip=", &v) && (*v == '0' || *v == '1'))
      return *v == '1';
  }
  snprintf(p, sizeof p, "%s/cluster", kCfgDir);
  fd = open(p, 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, 8);
  close(fd);
  return n >= 5 && b[0] == 'k' && b[1] == 'o' && b[2] == 'm' && b[3] == 'b' && b[4] == 'i';
}
int fpsDefault() {
  return someipCar() ? 25 : 10;
}
// clusterhud prefs as checkboxes: the file with its value when ticked, none when not (read when the service starts).
// bmp_swap 0 (2.0.0-beta.16, Tester options "6WB HUD: base + layer"): the 6WB HUD's map as a whole base on one picture surface and
// layers of what changed on the other (clusterhud's bmp_delta), instead of its default since 0.5.16 (CHS_QUIRK_BMP_SWAP: every picture
// whole into the hidden surface, then swapped, the sender a car runs daily, issue #89). Unticked = no file = the profile's default.
const int kPrefBoxN = 5;
const Pick kPrefBox[kPrefBoxN] = { { 218, 219, "near_off_carplay", "Map covers the arrow" },
                                   { 241, 242, "most_mix", "All calls on MOST High" },
                                   { 245, 246, "log", "clusterhud detailed log" },
                                   { 663, 664, "bmp_noclear", "No clear before picture" },
                                   { 773, 774, "bmp_swap", "6WB HUD: base + layer" } };
const char *const kPrefOn[kPrefBoxN] = { "1", "0", "2", "1", "0" };
const char *const kChsPrefs = "/var/opt/hmi/data/rw/clusterhud/prefs";
// size 2: the cluster's picture-in-picture (CarPlay map in cluster), hud_video's display 1
const int kMapW[3] = { 248, 408, 800 }, kMapH[3] = { 116, 119, 480 }, kMapX[3] = { 0, -158, 0 }, kAltH[3] = { 116, 120, 480 };
const int kCols[5] = { 64, 128, 0, 0, 0 }, kDpis[3] = { 100, 200, 300 }, kDpiFixed = 2, kDets[5] = { 100, 125, 150, 175, 200 };

// The numbers of a file into v (at most cap): decimal, whitespace between them, anything else ends the list; -1 without the file.
// b (size bytes) holds the text: a longer file is cut at its last whitespace there, so no number is read in part.
int numsReadIn(const char *path, int *v, int cap, char *b, long size) {
  int fd = open(path, 0);
  if (fd < 0)
    return -1;
  long n = read(fd, b, size - 1);
  close(fd);
  if (n < 0)
    n = 0;
  if (n == size - 1)
    while (n > 0 && b[n - 1] != ' ' && b[n - 1] != '\t' && b[n - 1] != '\n' && b[n - 1] != '\r')
      n--;
  b[n] = 0;
  int k = 0;
  for (const char *p = b; *p && k < cap;) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
      p++;
    if (!*p)
      break;
    int neg = *p == '-';
    if (neg)
      p++;
    if (*p < '0' || *p > '9')
      break;
    int x = 0;
    while (*p >= '0' && *p <= '9')
      x = x * 10 + (*p++ - '0');
    v[k++] = neg ? -x : x;
  }
  return k;
}
int numsRead(const char *path, int *v, int cap) {
  char b[128];
  return numsReadIn(path, v, cap, b, sizeof b);
}
void numsWrite(const char *path, const int *v, int n) {
  char b[128];
  int k = 0;
  for (int i = 0; i < n && k < (int)sizeof b - 16; i++)
    k += snprintf(b + k, sizeof b - (unsigned)k, i ? " %d" : "%d", v[i]);
  b[k] = 0;
  fileWrite(path, b);
}
// the file in use (on) or put away (off); with neither, the put-away one with the defaults
void mapFile(const char *name, const char *def, char *out, unsigned cap) {
  snprintf(out, cap, "%s/%s", kCfgDir, name);
  if (flagGet(out))
    return;
  snprintf(out, cap, "%s/%s.off", kCfgDir, name);
  if (!flagGet(out)) {
    mkdir(kCfgDir, 0777);
    fileWrite(out, def);
  }
}
// 2.0.0-beta.8: the CarPlay map in all colours by default everywhere (clusterhud 0.5.9 sends the client's pixels as given; 64 was the
// default up to beta.7). Once per car (marker colours_all): a hud_video / hud_video.off still at the old default 64 becomes 0; a
// tester's 128, or 64 picked again after this, stays.
void prefWrite(const char *key, const char *value);
void coloursAllOnce() {
  char m[128];
  snprintf(m, sizeof m, "%s/colours_all", kCfgDir);
  if (flagGet(m))
    return;
  const char *const names[2] = { "hud_video", "hud_video.off" };
  for (int i = 0; i < 2; i++) {
    char p[128];
    int v[10];
    snprintf(p, sizeof p, "%s/%s", kCfgDir, names[i]);
    int n = numsRead(p, v, 10);
    if (n >= 3 && v[2] == 64) {
      v[2] = 0;
      numsWrite(p, v, n);
      prefWrite("bmp_colours", 0);  // no tester cut in the service either
      logLine("CarPlayMenu: HUD colours: All colours (the new default; 64 was the old one)");
    }
  }
  mkdir(kCfgDir, 0777);
  fileWrite(m, "1");
}
void mapRead(int *hv, int *as) {
  char p[128];
  int dh[10] = { 248, 116, 0, 0, 0, 438, 0, 1, 40, 0 }, da[10] = { 248, 116, 2, 1, 2, 16, 1, 300, 25, 0 };
  da[8] = fpsDefault();
  for (int i = 0; i < 10; i++)
    hv[i] = dh[i], as[i] = da[i];
  int t[10];
  snprintf(p, sizeof p, "%s/hud_video", kCfgDir);
  int n = numsRead(p, t, 10);
  if (n < 0) {
    snprintf(p, sizeof p, "%s/hud_video.off", kCfgDir);
    n = numsRead(p, t, 10);
  }
  for (int i = 0; i < n; i++)
    hv[i] = t[i];
  snprintf(p, sizeof p, "%s/alt_screen", kCfgDir);
  n = numsRead(p, t, 10);
  if (n < 0) {
    snprintf(p, sizeof p, "%s/alt_screen.off", kCfgDir);
    n = numsRead(p, t, 10);
  }
  for (int i = 0; i < n; i++)
    as[i] = t[i];
}
// a / b (b > 0) by shift and subtract: a "/" by a variable needs __aeabi_idiv, which the head unit's libc does not have (a missing
// EABI import made the HMI refuse the plugin, car 2026-11-13); as hudshapes.h's udiv, here so this block also builds on its own
int divPos(int a, int b) {
  unsigned n = a < 0 ? 0u - (unsigned)a : (unsigned)a, q = 0, r = 0;
  for (int i = 31; i >= 0; i--) {
    r = (r << 1) | ((n >> i) & 1u);
    if (r >= (unsigned)b) {
      r -= (unsigned)b;
      q |= 1u << i;
    }
  }
  return a < 0 ? -(int)q : (int)q;
}
int nearest(int v, const int *set, int n) {
  int best = 0;
  for (int k = 1; k < n; k++)
    if ((v > set[k] ? v - set[k] : set[k] - v) < (v > set[best] ? v - set[best] : set[best] - v))
      best = k;
  return best;
}
// the menu's view of the files: size, colours (-1 none of the three), dpi, detail
// The drawn box of a map size; "Map in cluster" (2) takes the cluster's own box when the player has seen it (carplaymenu/map_area,
// written by pipplayer.cpp from clusterhud's answer: the MINI digital's 356 x 144 junction view), else the G30 picture-in-picture's
// 800 x 480. The iPhone is told the same box (times Map scale): the picture is drawn at the cluster's own size and aspect.
// A MINI with "Map in cluster" and no map_area yet: the MINI digital cluster's box (no other MINI cluster takes a map). Up to
// 2.0.0-beta.9 the first start told the iPhone the G30's 800 x 480 and the player fitted it whole into 356 x 144 (a 240 x 144 far
// view); after the player had seen the box, the next starts told 356 x 144 (a close view, wide): which one a start showed also
// depended on whether Connectivity read alt_screen before or after mapAreaFollow rewrote it.
// The MINI digital's junction view starts at a fixed (9, 334) of its 368 x 480 display and reaches the bottom edge, over the
// mileage row (its rule at about y 447). "HUD mode" picks for it too (cluster_map_full): Full HUD = the whole 356 x 144, Normal =
// 112 rows, ending above the mileage row (HMIEmu mini-digital; car unmeasured).
const int kMiniDigW = 356, kMiniDigH = 144, kMiniDigShortH = 112;
bool clusterFull() {
  char p[128];
  snprintf(p, sizeof p, "%s/cluster_map_full", kCfgDir);
  return flagGet(p);
}
// the HUD's whole box the player saw (carplaymenu/hud_area "w h x y", pipplayer.cpp hudAreaKeep): false if none or out of range
bool hudArea(int &w, int &h, int &x, int &y) {
  char p[128];
  int v[4];
  snprintf(p, sizeof p, "%s/hud_area", kCfgDir);
  if (numsRead(p, v, 4) != 4 || v[0] < 64 || v[0] > 800 || v[1] < 32 || v[1] > 480 || v[2] < -400 || v[2] > 0 || v[3] < -240 || v[3] > 0)
    return false;
  w = v[0] & ~3, h = v[1], x = v[2], y = v[3];
  return true;
}
void mapBox(int size, int &w, int &h, int &ah, int &x, int &y) {
  w = kMapW[size], h = kMapH[size], ah = kAltH[size], x = kMapX[size], y = 0;
  if (size == 1 && hudArea(w, h, x, y))
    ah = (h + 1) & ~1;  // the iPhone: an even height
  if (size != 2)
    return;
  char p[128];
  int v[2];
  snprintf(p, sizeof p, "%s/map_area", kCfgDir);
  if (numsRead(p, v, 2) == 2 && v[0] >= 64 && v[0] <= 800 && v[1] >= 32 && v[1] <= 480)
    w = v[0] & ~3, h = v[1], ah = v[1];
  else if (brandMini())
    w = kMiniDigW, h = ah = kMiniDigH;
  if (w == kMiniDigW && h == kMiniDigH && !clusterFull())
    h = ah = kMiniDigShortH;
}
void mapLevels(int &size, int &col, int &dpi, int &det);
// "HUD mode" Full HUD for the HUD (hud_video's x below 0, not the cluster's display)
bool fullHudPicked() {
  int size, col, dpi, det;
  mapLevels(size, col, dpi, det);
  return size == 1;
}
void mapLevels(int &size, int &col, int &dpi, int &det) {
  int hv[10], as[10];
  mapRead(hv, as);
  size = hv[9] == 1 ? 2 : hv[3] < 0 ? 1 : 0;
  col = hv[2] == 64 ? 0 : hv[2] == 128 ? 1 : hv[2] == 0 ? 2 : -1;
  if (col == 2) {  // no count cut: clusterhud's bmp_bits says 1024 / 2048, none = All colours (its own default)
    char p[160];
    int b[3];
    snprintf(p, sizeof p, "%s/bmp_bits", kChsPrefs);
    if (numsRead(p, b, 3) == 3 && b[0] == 3 && b[1] == 4 && b[2] == 3)
      col = 3;
    else if (numsRead(p, b, 3) == 3 && b[0] == 4 && b[1] == 4 && b[2] == 3)
      col = 4;
  }
  det = nearest(divPos(as[0] * 100, hv[0] > 0 ? hv[0] : kMapW[size] ? kMapW[size] : 248), kDets, 5);
  dpi = kDpiFixed;  // the "Map scale" page that picked another is gone (dpiFollow)
}
void prefWrite(const char *key, const char *value) {
  char p[160];
  mkdir(kChsPrefs, 0777);
  snprintf(p, sizeof p, "%s/%s", kChsPrefs, key);
  if (value)
    fileWrite(p, value);
  else
    unlink(p);
}
void mapApply(int size, int col, int dpi, int det) {
  char hp[128], ap[128];
  int hv[10], as[10];
  mapRead(hv, as);
  int bw, bh, ah, bx, by;
  mapBox(size, bw, bh, ah, bx, by);
  hv[0] = bw, hv[1] = bh, hv[3] = bx, hv[9] = size == 2;
  hv[4] = size == 1 ? by : hv[4] < 0 ? 0 : hv[4];  // y: Full HUD's (the 6WB's -27); a y set by hand for Normal stays, one above the box goes
  if (col >= 0)
    hv[2] = kCols[col];
  as[0] = (bw * kDets[det] / 100 + 1) & ~1, as[1] = (ah * kDets[det] / 100 + 1) & ~1;
  as[7] = kDpis[dpi] * kDets[det] / 100;
  mapFile("hud_video", kHudVideoDef, hp, sizeof hp);
  mapFile("alt_screen", kHudVideoAlt, ap, sizeof ap);
  numsWrite(hp, hv, 9 + (hv[9] != 0));
  numsWrite(ap, as, 9 + (as[9] != 0));
  if (col >= 0) {
    prefWrite("bmp_colours", col >= 2 ? "1" : kMapCol[col].word);
    prefWrite("bmp_bits", col == 3 ? "3 4 3" : col == 4 ? "4 4 3" : 0);
  }
}
// At the HMI's start: an alt_screen dpi that the retired "Map scale" page wrote (100 or 200, times Map scale) goes back to 300, as
// the menu can no longer show or change it. A dpi set by hand (any other number) stays. Connectivity reads it at its start.
void dpiFollow() {
  char ap[128];
  snprintf(ap, sizeof ap, "%s/alt_screen", kCfgDir);
  if (!flagGet(ap)) {
    snprintf(ap, sizeof ap, "%s/alt_screen.off", kCfgDir);
    if (!flagGet(ap))
      return;  // no map set up: nothing written
  }
  int hv[10], as[10], size, col, dpi, det;
  mapRead(hv, as);
  mapLevels(size, col, dpi, det);
  if (as[7] != kDpis[0] * kDets[det] / 100 && as[7] != kDpis[1] * kDets[det] / 100)
    return;
  int was = as[7];
  as[7] = kDpis[kDpiFixed] * kDets[det] / 100;
  numsWrite(ap, as, 9 + (as[9] != 0));
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: map dpi %d from the retired Map scale page -> %d, from the next restart", was, as[7]);
  logLine(b);
}
// At the HMI's start: while the frame rate was never picked (no map_fps_picked), alt_screen's maxFPS follows the car (fpsDefault): a
// MOST car that kept the 25 of up to 2.0.0-beta.19 goes to 10. Connectivity reads it at its start: from the next restart on.
void fpsFollow() {
  char ap[128], pk[128];
  snprintf(pk, sizeof pk, "%s/map_fps_picked", kCfgDir);
  if (flagGet(pk))
    return;
  snprintf(ap, sizeof ap, "%s/alt_screen", kCfgDir);
  if (!flagGet(ap)) {
    snprintf(ap, sizeof ap, "%s/alt_screen.off", kCfgDir);
    if (!flagGet(ap))
      return;  // no map set up: the first alt_screen gets the default (altWriteDefault)
  }
  int hv[10], as[10], def = fpsDefault();
  mapRead(hv, as);
  if (as[8] == def)
    return;
  int was = as[8];
  as[8] = def;
  numsWrite(ap, as, 9 + (as[9] != 0));
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: map frame rate %d -> %d fps (the default on a %s car), from the next restart", was, def,
           def == 25 ? "SOME/IP" : "MOST");
  logLine(b);
}
// HUD mode, HUD colours and Map scale are MOST settings: they size and colour the C05 pictures clusterhud sends over MOST. A SOME/IP
// car (someipCar: the G-series picture-in-picture, H.264 over Ethernet) hides their rows (dispForCar) and uses Normal, all colours
// and 1x: carLevels at every switch-on, someipFollow at the HMI's start for values picked before (a car that changed hands, or an
// install before the installer app knew the car).
void carLevels(int &size, int &col, int &det) {
  if (!someipCar())
    return;
  if (size == 1)
    size = 0;
  col = 2, det = 0;
}
void someipFollow() {
  char ap[128];
  snprintf(ap, sizeof ap, "%s/alt_screen", kCfgDir);
  if (!flagGet(ap)) {
    snprintf(ap, sizeof ap, "%s/alt_screen.off", kCfgDir);
    if (!flagGet(ap))
      return;  // no map set up: the first switch-on uses carLevels
  }
  int size, col, dpi, det;
  mapLevels(size, col, dpi, det);
  int s0 = size, c0 = col, d0 = det;
  carLevels(size, col, det);
  if (size == s0 && col == c0 && det == d0)
    return;
  mapApply(size, col, dpi, det);
  logLine("CarPlayMenu: SOME/IP car: HUD mode Normal, HUD colours all, Map scale 1x (MOST settings), from the next restart");
}
void pickTick(const Pick *g, int n, int k) {
  for (int j = 0; j < n; j++)
    g_app->updateModel(g[j].model, j == k);
}
// At the HMI's start, Map in HUD on: an alt_screen_url still the map's while Full HUD is picked (a car updated from 2.0.0-beta.16) or
// Full HUD's while Normal is becomes the other; Map in cluster: the HUD map's URL becomes kClusterMapUrl. One set by hand stays.
int mapMode();
void urlFollow() {
  char v[128], u[128], t[160];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  int mode = mapMode();
  if ((mode != 0 && mode != 1) || !flagGet(v))
    return;
  snprintf(u, sizeof u, "%s/alt_screen_url", kCfgDir);
  int fd = open(u, 0);
  if (fd < 0)
    return;
  long n = read(fd, t, sizeof t - 1);
  close(fd);
  t[n > 0 ? n : 0] = 0;
  while (n > 0 && (t[n - 1] == '\n' || t[n - 1] == '\r' || t[n - 1] == ' '))
    t[--n] = 0;
  // Map in cluster: the HUD map's URL (with options) that up to 2.0.0-beta.17 went to the cluster too becomes the plain one
  bool full = mode == 0 && fullHudPicked();
  const char *other = mode == 1 ? kHudVideoUrl : full ? kHudVideoUrl : kFullHudUrl;
  u32 i = 0;
  while (other[i] && t[i] == other[i])
    i++;
  if (other[i] || t[i])
    return;
  urlFor(mode);
  if (mode == 1) {
    logLine("CarPlayMenu: Map in cluster: the iPhone asked for the plain map URL, from the next restart");
    return;
  }
  logLine(full ? "CarPlayMenu: Full HUD: the iPhone asked for the guidance view (turn card top left), from the next restart"
               : "CarPlayMenu: Map in HUD: the iPhone asked for the map, from the next restart");
}
// At the HMI's start: "Map in cluster" still told the iPhone a box other than the cluster's own (map_area, seen by the player in an
// earlier session), or "Full HUD" another than the HUD's whole box (hud_area): hud_video and alt_screen rewritten for it, Map scale /
// scale / colours kept. Connectivity reads alt_screen at its start: from the next restart on.
void mapAreaFollow() {
  someipFollow();  // before urlFollow: Full HUD's URL goes with it
  urlFollow();
  dpiFollow();
  fpsFollow();
  int hv[10], as[10], bw, bh, ah, bx, by, ax, ay, aw, ahh;
  mapRead(hv, as);
  bool cluster = hv[9] == 1, full = !cluster && hv[3] < 0 && hudArea(aw, ahh, ax, ay);
  if (!cluster && !full)
    return;
  int target = cluster ? 2 : 1;
  mapBox(target, bw, bh, ah, bx, by);
  if (hv[0] == bw && hv[1] == bh && (cluster || (hv[3] == bx && hv[4] == by)))
    return;
  int size, col, dpi, det;
  mapLevels(size, col, dpi, det);
  mapApply(target, col, dpi, det);
  char b[200];
  snprintf(b, sizeof b, cluster ? "CarPlayMenu: Map in cluster: the cluster's box %dx%d (map_area) instead of %dx%d, from the next restart"
                                : "CarPlayMenu: Full HUD: the HUD's whole box %dx%d (hud_area) instead of %dx%d, from the next restart",
           bw, bh, hv[0], hv[1]);
  logLine(b);
}
// CarPlay's second screen (alt_screen): hud_video on = the map player runs; hud_map_mode says where and what (0 map in the HUD, 1 map in
// the cluster, 2 guidance in the HUD, 3 guidance in the cluster). Since 2.0 the display modes (modeSet) switch both; up to then "Use map
// or turn card" (action 524) and four radio buttons did.
int mapMode() {
  char p[128];
  int v[1];
  snprintf(p, sizeof p, "%s/hud_map_mode", kCfgDir);
  return numsRead(p, v, 1) == 1 && v[0] >= 0 && v[0] <= 3 ? v[0] : 0;
}
void mapModeSet(int k) {
  char p[128], b[4] = { (char)('0' + k), '\n', 0, 0 };
  snprintf(p, sizeof p, "%s/hud_map_mode", kCfgDir);
  mkdir(kCfgDir, 0777);
  fileWrite(p, b);
}
// Greys rows out (on false) or back (property 1, ENABLED). A greyed row keeps the focus and its description but cannot be pressed.
void rowsEnable(const unsigned *ids, u32 n, bool on) {
  for (u32 j = 0; j < n; j++) {
    bmw::ParcelBox v;
    bmwParcelBool(&v, on);
    g_app->setProperty(ids[j], 1, *reinterpret_cast<const bmw::Parcel *>(&v));
    bmwParcelFree(&v);
  }
}
// Hides rows (on false) or shows them (property 3, VISIBLE; IDEmu 2026-12-11: applied at once, the list closes up, a hidden row
// cannot take the focus and the focus moves to the next row; the HMI keeps the state until the plugin changes it). Separators are
// rows too and are not merged by the HMI: the callers hide the ones that would end up first, last or doubled.
// menu_hide (kCfgDir, written by the installer app from plugin/menu_rules.json and what it found in the car: the cluster family, a
// HUD, which displays take pictures): the component ids of rows this car cannot use, decimal, whitespace between them, at most
// kHideCap (more are ignored; anything that is not a number ends the list). Read once by rowsForCar at start; rowsShow never shows
// one of them again (mapTicks shows "Guidance settings >" later). A hidden submenu button leaves its page unreachable.
const int kHideCap = 128;  // 64 up to 2.0, where the two display pages hold a mode's rows twice
unsigned g_hide[kHideCap];
int g_hideN;
bool rowHidden(unsigned id) {
  for (int j = 0; j < g_hideN; j++)
    if (g_hide[j] == id)
      return true;
  return false;
}
void rowsShow(const unsigned *ids, u32 n, bool on) {
  for (u32 j = 0; j < n; j++) {
    bmw::ParcelBox v;
    bmwParcelBool(&v, on && !rowHidden(ids[j]));
    g_app->setProperty(ids[j], 3, *reinterpret_cast<const bmw::Parcel *>(&v));
    bmwParcelFree(&v);
  }
}
// The rows this car cannot use, hidden once at start (one menu for both installs since 1.6.0; the HUD-only install had its own XML).
// Patching = the full install on a known (or scanned) HMI build: full screen (when the build has the layout), the knob tilts, the
// rotation zoom, the touchpad's tap and two-finger hooks. HUD-only mode (hud_only) patches nothing; there the touchpad row is iDrive
// 6's (idrive6: carplay.ini's [TouchPadInput], hudPadApply), and "iDrive controller" goes when nothing is left on its page.
const unsigned kRowsFs[] = { 21, 508 };                      // Full-screen CarPlay and the separator under it
const unsigned kRowsPatch[] = { 22, 73, 26, 261 };  // knob tilts, tap, two-finger, old pinch (the knob zoom rows left the menu 2026-12-11)
const unsigned kRowsPad[] = { 71 };                          // "Touchpad >" on the iDrive controller page
const unsigned kRowsCtl[] = { 70 };                          // "iDrive controller >"
// "Cluster >" and "HUD >" (2.0), and the separator under them (it would meet the one above when both go): dispForCar
const unsigned kRowsDisp[] = { 781, 786 };
const unsigned kRowsSetSep[] = { 513 };
// menu_hide into g_hide (see rowsShow): how many, -1 without the file
int hideRead() {
  char p[128], b[1280];  // kHideCap numbers of up to 4 digits and a separator, with room
  int v[kHideCap];
  snprintf(p, sizeof p, "%s/menu_hide", kCfgDir);
  int n = numsReadIn(p, v, kHideCap, b, sizeof b);
  g_hideN = 0;
  for (int j = 0; j < n; j++)
    if (v[j] > 0)
      g_hide[g_hideN++] = (unsigned)v[j];
  return n < 0 ? -1 : g_hideN;
}
void rowsForCar() {
  int hide = hideRead();
  bool patch = !kHudOnly && g_build;
  bool pad = kHudOnly ? flagGet(kIdrive6) : patch;
  // full screen: with HMI patching where the build has the layout; without (HUD-only, unknown build) where CARPLAY_FULLSCREEN is
  // coded and this plugin knows the layout and would change it (or while the switch is on, so it can be turned off)
  bool fs = patch ? fsAvailable() : g_options[OPT_FS].on || fullscreenLayout(false);
  rowsShow(kRowsFs, sizeof kRowsFs / sizeof kRowsFs[0], fs);
  rowsShow(kRowsPatch, sizeof kRowsPatch / sizeof kRowsPatch[0], patch);
  rowsShow(kRowsPad, 1, pad);
  rowsShow(kRowsCtl, 1, patch || pad);
  if (hide >= 0) {
    rowsShow(g_hide, (u32)g_hideN, false);  // the separator under the display pages: dispForCar
    char h[80];
    snprintf(h, sizeof h, "CarPlayMenu: menu_hide: %d rows hidden for this car", hide);
    logLine(h);
  }
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: menu rows for this car: %s; full screen %s, iDrive controller %s, touchpad %s",
           kHudOnly  ? "HUD-only install"
           : g_build ? "HMI build known"
                     : "HMI build unknown (menu only)",
           fs ? "shown" : "hidden", patch ? "shown" : "hidden", pad ? "shown" : "hidden");
  logLine(b);
}
void mapTicks() {
  int size, col, dpi, det;
  mapLevels(size, col, dpi, det);
  char v[128];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  bool on = flagGet(v);
  bool card = on && mapMode() >= 2;  // guidance: 2 in the HUD, 3 in the cluster (where its picture goes: size 2 = the cluster)
  g_options[OPT_HUDVIDEO].on = on && !card && size != 2;
  g_options[OPT_CLMAP].on = on && !card && size == 2;
  g_options[OPT_CARD].on = card && size != 2;
  g_options[OPT_CLCARD].on = card && size == 2;
  pickTick(kMapSize, 2, size == 2 ? clusterFull() : size);  // the cluster: Full HUD = the MINI digital's whole box
  pickTick(kMapCol, 5, col);
  pickTick(kMapDet, 5, det);
  pickTick(kGuide, 3, guideMode());
  // Apple Maps / Waze mode cut the grey card / black bar out of the dark appearance: "Force HUD black" is forced on (its own switch
  // hud_black stays as the user left it; altscreen.h reads hud_black_forced too) and its row is ticked and greyed while so
  bool forced = on && card && guideMode() != 0;
  char f[128];
  snprintf(f, sizeof f, "%s/hud_black_forced", kCfgDir);
  if (forced != flagGet(f)) {
    if (forced)
      fileWrite(f, "1\n");
    else
      unlink(f);
  }
  g_app->updateModel(g_options[OPT_BLACK].model, forced || g_options[OPT_BLACK].on);
  if (on)
    rowsEnable(kRowsBlack, sizeof kRowsBlack / sizeof kRowsBlack[0], !forced);
}
int mostTxLevel() {
  char p[160];
  int v[1];
  snprintf(p, sizeof p, "%s/most_tx", kChsPrefs);
  int n = numsRead(p, v, 1);
  return n == 1 && v[0] == 0 ? 1 : n == 1 && v[0] >= 1 && v[0] <= 3 ? 2 : n == 1 && v[0] == 4 ? 3 : 0;
}
int fpsLevel() {
  int hv[10], as[10];
  mapRead(hv, as);
  for (int k = 0; k < 6; k++)
    if (as[8] == kFpsVal[k])
      return k;
  return as[8] < 13 ? 0 : as[8] < 18 ? 1 : as[8] < 23 ? 2 : as[8] < 28 ? 3 : as[8] < 35 ? 4 : 5;
}
int callWaitLevel() {
  char p[160];
  int v[1];
  snprintf(p, sizeof p, "%s/call_wait", kChsPrefs);
  if (numsRead(p, v, 1) != 1)
    return 0;
  for (int k = 1; k < 5; k++)
    if (v[0] == kCallWaitMs[k])
      return k;
  return 0;
}
bool prefBoxOn(int k) {
  char p[160], b[8] = { 0 };
  snprintf(p, sizeof p, "%s/%s", kChsPrefs, kPrefBox[k].word);
  int fd = open(p, 0);
  if (fd < 0)
    return false;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  return n > 0 && b[0] == kPrefOn[k][0];
}
// G: 0 size (HUD mode), 1 colours, 2 retired (the old Map scale), 3 detail (Map scale), 4 MOST type, 5 a clusterhud pref checkbox, 6 the guidance mode, 7 wait time
bool pickSet(int G, int k) {
  const char *group = "?", *label = "?";
  if (G <= 3 && someipCar()) {
    logLine("CarPlayMenu: HUD mode, HUD colours and Map scale are MOST settings: not used on this SOME/IP car");
    return true;
  } else if (G <= 3) {
    int size, col, dpi, det;
    mapLevels(size, col, dpi, det);
    if (G == 0 && size == 2) {  // the cluster keeps its place: the pick is the MINI digital box's height (mapBox)
      char p[128];
      snprintf(p, sizeof p, "%s/cluster_map_full", kCfgDir);
      mkdir(kCfgDir, 0777);
      flagSet(p, k == 1);
      group = "HUD mode (cluster)", label = kMapSize[k].label;
    } else if (G == 0)
      size = k, group = "HUD mode", label = kMapSize[k].label;
    bool urlNow = G == 0 && size != 2;
    if (G == 1)
      col = k, group = "HUD colours", label = kMapCol[k].label;
    if (G == 3)
      det = k, group = "Map scale", label = kMapDet[k].label;
    mapApply(size, col, dpi, det);
    char v[128];
    snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
    if (urlNow && mapMode() == 0 && flagGet(v))
      urlFor(0);  // Map in HUD: the map URL or Full HUD's guidance view
    mapTicks();
  } else if (G == 6) {
    char p[128], b[4] = { (char)('0' + k), '\n', 0, 0 };
    snprintf(p, sizeof p, "%s/hud_guidance_mode", kCfgDir);
    mkdir(kCfgDir, 0777);
    fileWrite(p, b);
    char v[128];
    snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
    if (mapMode() >= 2 && flagGet(v))
      urlFor(mapMode());
    pickTick(kGuide, 3, k);
    group = "Guidance settings", label = kGuide[k].label;
  } else if (G == 8) {
    char ap[128];
    int hv[10], as[10];
    mapRead(hv, as);
    as[8] = kFpsVal[k];
    mapFile("alt_screen", kHudVideoAlt, ap, sizeof ap);
    numsWrite(ap, as, 9 + (as[9] != 0));
    char pk[128];
    snprintf(pk, sizeof pk, "%s/map_fps_picked", kCfgDir);
    mkdir(kCfgDir, 0777);
    flagSet(pk, true);  // the user's pick: fpsFollow leaves it alone
    pickTick(kFps, 6, k);
    group = "Frame rate", label = kFps[k].label;
  } else if (G == 7) {
    prefWrite("call_wait", k ? kCallWait[k].word : 0);
    pickTick(kCallWait, 5, k);
    group = "Wait time", label = kCallWait[k].label;
  } else if (G == 4) {
    prefWrite("most_tx", k ? kMostTx[k].word : 0);
    pickTick(kMostTx, 4, k);
    group = "MOST type", label = kMostTx[k].label;
  } else {
    bool on = !prefBoxOn(k);
    prefWrite(kPrefBox[k].word, on ? kPrefOn[k] : 0);
    g_app->updateModel(kPrefBox[k].model, on);
    group = kPrefBox[k].label, label = on ? "ON" : "OFF";
  }
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (applies after restart)", group, label);
  logLine(b);
  return true;
}
template <int G, int K>
bool onPick(void *, const bmw::Parcel &) {
  return pickSet(G, K);
}
void pickRegister(bmw::PluginApp *self, const Pick *g, int n, bool (*const *stubs)(void *, const bmw::Parcel &)) {
  for (int k = 0; k < n; k++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = stubs[k];
    self->addHandler(g[k].action, d);
  }
}

// What applies at once: the HUD drawing and "Tap touchpad as click" / "Two fingers" with the touchpad hook already installed (it reads the
// options at every touch). After "Restart to apply": full screen (layout read at the HMI start), controller tilts (patch at the plugin's
// start), the touchpad, the sensitivity and the zoom (carplay.ini and libcppinch.so, read when Connectivity starts) and the iPhone's
// guidance (mm-ipod with librghook.so).
// The map on (place k) or off. switching false (a pick): with the map off only the ticks change. Returns whether it is on.
bool mapUse(int k, bool on, bool switching) {
  char v[128];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  bool used = flagGet(v);
  if (!switching && !used) {
    mapTicks();
    return false;
  }
  int size, col, dpi, det;
  mapLevels(size, col, dpi, det);
  carLevels(size, col, det);
  if (on) {
    mapApply(k == 1 || k == 3 ? 2 : size == 2 ? 0 : size, col, dpi, det);  // the cluster (1, 3) or the HUD's size
    hudVideoSet(true);
    urlFor(k);
  } else {
    hudVideoSet(false);  // the pick (hud_map_mode) stays for the next time it is switched on
  }
  mapTicks();
  if (!g_safe)
    hudConn();  // Connectivity with libcppinch.so (the alt-screen probe) from its next start
  return on;
}
bool toggle(int i) {
  bool on = !g_options[i].on;
  if (i == OPT_HUDVIDEO || i == OPT_CLMAP || i == OPT_CARD || i == OPT_CLCARD) {  // one player: HUD map, cluster map or guidance
    int k = i == OPT_HUDVIDEO ? 0 : i == OPT_CLMAP ? 1 : i == OPT_CARD ? 2 : 3;  // in the HUD or the cluster (radio buttons):        // the pick is kept, and moves the player when the map is used
    mapModeSet(k);
    bool used = mapUse(k, true, false);
    char b[200];
    snprintf(b, sizeof b, "CarPlayMenu: Show -> %s (%s)", g_options[i].label,
             used ? "applies after restart" : "kept: Use map or turn card is off");
    logLine(b);
    return true;
  }
  setOpt(i, on);
  if (g_safe) {  // saved only: applied after Restart to apply, which leaves safe mode
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (safe mode: applies after restart)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  if (i == OPT_GUIDED || i == OPT_ROUND) {  // no restart: the map player reads the file every second (every 16 pictures for the corners)
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (at once)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  if (i == OPT_HUDDBG) {  // no restart: the HUD (here, or in mm-ipod with the HUD-only menu) sees the file within 5 s
    char b[200];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (HUDTerminal calls and answers go to %s)", g_options[i].label, on ? "ON" : "OFF",
             kHudOnly ? "/var/iap/rghook.log" : "this log");
    logLine(b);
    return true;
  }
  if (kHudOnly && i == OPT_FS) {
    if (on && !fsAvailable()) {
      setOpt(OPT_FS, false);
      fullscreenLayout();  // logs why, the switch goes back to off
      return true;
    }
    if (on)
      fullscreenOn();
    else
      fullscreenOff();
    hudPadApply();
    if (on && !g_fsOk && !brandMini() && hudWideLayout()) {
      setOpt(OPT_FS, false);
      return true;
    }
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (applies after Restart to apply)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  if (kHudOnly && i == OPT_PAD) {
    hudPadApply();
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (applies after Restart to apply)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  if (kHudOnly) {  // the HUD-only menu: mm-ipod (route guidance and drawing) reads it all when CarPlay connects
    if (i == OPT_HUD) {
      if (on)
        routeGuidanceOn();
      else
        routeGuidanceOff();
    }
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (applies at the next CarPlay connection)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  bool now = i == OPT_HUD;
  if (i == OPT_FS) {
    if (on && !fsAvailable()) {
      setOpt(OPT_FS, false);
      fullscreenOn();
      return true;
    }  // logs why, the switch goes back to off
    if (on)
      fullscreenOn();
    else
      fullscreenOff();
    iniApply();
  }
  if (i == OPT_HUD) {
    if (on)
      routeGuidanceOn();
    else
      routeGuidanceOff();
    hud::enable(on);
  }
  if (i == OPT_FILL || i == OPT_BLINK) {  // read when the HUD starts
    char b[160];
    snprintf(b, sizeof b, "CarPlayMenu: %s -> %s (applies after restart)", g_options[i].label, on ? "ON" : "OFF");
    logLine(b);
    return true;
  }
  if (i == OPT_KNOB || i == OPT_PAD || i == OPT_TAP || i == OPT_TWO || i == OPT_ZOOM) {
    if ((i == OPT_TAP || i == OPT_TWO) && g_touchHooked)
      now = true;
    if (touchAny())
      installTouchHook();
    if (knobDirs())
      installCtlHook();
    if (needConn())
      connOn();
    else
      shadowOff(kConnectivityShadow);  // Connectivity and carplay.ini: after the restart
    iniApply();
  }
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: %s -> %s%s", g_options[i].label, on ? "ON" : "OFF", now ? "" : " (applies after restart)");
  logLine(b);
  return true;
}
// ---- 2.0: "Cluster >" and "HUD >": one mode per display ------------------------------------------------------------------------------
// Each display page opens with the mode as radio buttons (Turn-by-turn arrows / Map / Native guidance / Off) and shows under them only
// the rows of the chosen mode (rowsShow, RHMI property 3 VISIBLE, at once when the mode changes; the rows menu_hide hides stay hidden).
// The rows of a mode are the same settings on both pages (the same actions and models, their own components): Fill, Blink and the
// effect colour change the arrows on every display, the map rows the one map player.
// The mode is kept in hud_mode_cluster / hud_mode_hud (a word; hud_* is kept by the turn-by-turn update). It switches what the rows of
// before 2.0 switched:
//  - hud_guidance (librghook in mm-ipod: the iPhone's guidance) is on while a display is not Off; rgchs.c leaves a display whose mode
//    is "off" unclaimed and claims the others (on a map display the arbiter raises the arrow near a turn, "Keep map near turns" off).
//  - hud_video and hud_map_mode: Map or Native guidance moves the one map player to that display; the other display, if it had Map or
//    Native guidance, goes to Turn-by-turn arrows (Off where its arrows row is hidden).
// A missing or stale file reads as the switches say (dispMode), so a car that updates keeps what it had.
// A new mode: a radio button on each page before Off, a MODE_ entry before MODE_OFF, its row in kModes and kRowsMode*,
// its rows in a kRows*C / kRows*H pair and kModeRows, and what it switches in modeSet. The words in the files keep older choices.
enum { DISP_CLUSTER, DISP_HUD, DISP_N };
enum { MODE_ARROWS, MODE_MAP, MODE_GUIDE, MODE_OFF, MODE_N };
const char *const kModeFile[DISP_N] = { "hud_mode_cluster", "hud_mode_hud" };
const char *const kDispName[DISP_N] = { "Cluster", "HUD" };
const Pick kModesC[MODE_N] = { { 792, 793, "arrows", "Turn-by-turn arrows" }, { 795, 796, "map", "Map" },
                               { 798, 799, "guidance", "Native guidance" }, { 801, 802, "off", "Off" } };
const Pick kModesH[MODE_N] = { { 808, 809, "arrows", "Turn-by-turn arrows" }, { 811, 812, "map", "Map" },
                               { 814, 815, "guidance", "Native guidance" }, { 817, 818, "off", "Off" } };
const Pick *const kModes[DISP_N] = { kModesC, kModesH };
const unsigned kRowsModeC[] = { 791, 794, 797, 800 };  // the radio buttons (components), in MODE_ order
const unsigned kRowsModeH[] = { 807, 810, 813, 816 };
const unsigned *const kRowsMode[DISP_N] = { kRowsModeC, kRowsModeH };
// the rows of each mode (components): Arrow style, Fill, Blink, Effect colour, Automatic, Grey, Black, Car and HUD type >
const unsigned kRowsArrowsC[] = { 888, 889, 890, 891, 892, 893, 894, 895 };
const unsigned kRowsArrowsH[] = { 532, 87, 91, 546, 105, 106, 107, 123 };
const unsigned kRowsGuideC[] = { 896 };  // Guidance settings >
const unsigned kRowsGuideH[] = { 566 };
// Map settings, HUD mode >, Map scale >, HUD colours >, Keep map near turns, Black map background, Round map corners: the player's
// settings, for Map and Native guidance alike
const unsigned kRowsMapC[] = { 897, 898, 900, 901, 1200, 902, 903, 904 };
const unsigned kRowsMapH[] = { 515, 169, 217, 185, 678, 221, 269, 760 };
// HUD mode >, Map scale >, HUD colours > on both pages: MOST only (carLevels)
const unsigned kRowsMost[] = { 898, 900, 901, 169, 217, 185 };
struct ModeRows {
  const unsigned *ids;
  u32 n;
  unsigned modes;  // the modes that show them: bits 1 << MODE_...
};
const int kModeRowsN = 3;
const ModeRows kModeRows[DISP_N][kModeRowsN] = {
  { { kRowsArrowsC, 8, 1u << MODE_ARROWS }, { kRowsGuideC, 1, 1u << MODE_GUIDE }, { kRowsMapC, 8, (1u << MODE_MAP) | (1u << MODE_GUIDE) } },
  { { kRowsArrowsH, 8, 1u << MODE_ARROWS }, { kRowsGuideH, 1, 1u << MODE_GUIDE }, { kRowsMapH, 8, (1u << MODE_MAP) | (1u << MODE_GUIDE) } },
};
bool modePlayer(int m) {
  return m == MODE_MAP || m == MODE_GUIDE;
}
// what the switches say for display d: the player's display gets Map or Native guidance, every other display Turn-by-turn arrows
// while hud_guidance is on, else Off
int dispModeSwitches(int d) {
  char v[128];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  if (flagGet(v)) {
    int size, col, dpi, det;
    mapLevels(size, col, dpi, det);
    if ((size == 2) == (d == DISP_CLUSTER))  // size 2: the player draws in the cluster
      return mapMode() >= 2 ? MODE_GUIDE : MODE_MAP;
  }
  return g_options[OPT_HUD].on ? MODE_ARROWS : MODE_OFF;
}
// the file's word; the switches win where they disagree (the player is elsewhere or off, or hud_guidance is off)
int dispModeFile(int d) {
  int sw = dispModeSwitches(d);
  char p[128], b[16] = { 0 };
  snprintf(p, sizeof p, "%s/%s", kCfgDir, kModeFile[d]);
  int fd = open(p, 0);
  if (fd < 0)
    return sw;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  int m = -1;
  for (int k = 0; k < MODE_N && n > 0; k++) {
    const char *w = kModes[d][k].word;
    u32 l = 0;
    while (w[l] && b[l] == w[l])
      l++;
    if (!w[l] && (b[l] == 0 || b[l] == '\n' || b[l] == ' '))
      m = k;
  }
  if (m < 0 || modePlayer(sw) || modePlayer(m) || !g_options[OPT_HUD].on)
    return sw;
  return m;  // Turn-by-turn arrows or Off while hud_guidance is on
}
int dispMode(int d) {
  int m = dispModeFile(d);
  if (m == MODE_ARROWS && rowHidden(kRowsMode[d][MODE_ARROWS]))
    return MODE_OFF;  // no arrows on this display (menu_hide, or the plain MINI cluster: dispForCar)
  return m;
}
void modeTicks() {
  for (int d = 0; d < DISP_N; d++) {
    int m = dispMode(d);
    for (int k = 0; k < MODE_N; k++)
      g_app->updateModel(kModes[d][k].model, k == m);
    for (int g = 0; g < kModeRowsN; g++)
      rowsShow(kModeRows[d][g].ids, kModeRows[d][g].n, (kModeRows[d][g].modes >> m) & 1u);
  }
}
// The cluster's own turn arrows: the plain (analogue) MINI F5x cluster has none, every other cluster has them (the user's finding).
// The installer app's car_profile ("key=value" lines, in kCfgDir) gives it as cluster_arrows=0 / 1; while the app does not write
// that fact (it counts as true in menu_rules.json then), its family= line decides: mini-f5x-* = none.
bool profileLine(const char *text, const char *key, const char **val) {
  u32 l = strLen(key);
  for (const char *p = text; *p;) {
    u32 k = 0;
    while (k < l && p[k] == key[k])
      k++;
    if (k == l) {
      *val = p + l;
      return true;
    }
    while (*p && *p != '\n')
      p++;
    if (*p)
      p++;
  }
  return false;
}
bool clusterArrows() {
  char p[128], b[512];
  snprintf(p, sizeof p, "%s/car_profile", kCfgDir);
  int fd = open(p, 0);
  if (fd < 0)
    return true;
  long n = read(fd, b, sizeof b - 1);
  close(fd);
  b[n > 0 ? n : 0] = 0;
  const char *v;
  if (profileLine(b, "cluster_arrows=", &v) && (*v == '0' || *v == '1'))
    return *v == '1';
  return !(profileLine(b, "family=", &v) && v[0] == 'm' && v[1] == 'i' && v[2] == 'n' && v[3] == 'i' && v[4] == '-' &&
           v[5] == 'f' && v[6] == '5' && v[7] == 'x');
}
void hideAdd(const unsigned *ids, u32 n) {
  for (u32 j = 0; j < n; j++)
    if (!rowHidden(ids[j]) && g_hideN < kHideCap)
      g_hide[g_hideN++] = ids[j];
  rowsShow(ids, n, false);
}
// At start, after rowsForCar: the cluster page's arrows rows on the plain MINI cluster; then a display page left with Off alone, and
// the separator under the display pages when both go
void dispForCar() {
  if (someipCar()) {
    hideAdd(kRowsMost, sizeof kRowsMost / sizeof kRowsMost[0]);
    logLine("CarPlayMenu: SOME/IP car: HUD mode, Map scale and HUD colours hidden (MOST settings)");
  }
  if (!clusterArrows()) {
    hideAdd(&kRowsModeC[MODE_ARROWS], 1);
    hideAdd(kRowsArrowsC, sizeof kRowsArrowsC / sizeof kRowsArrowsC[0]);
    logLine("CarPlayMenu: no turn arrows in this cluster (the plain MINI cluster): the Cluster page's arrows rows hidden");
  }
  for (int d = 0; d < DISP_N; d++)
    if (rowHidden(kRowsMode[d][MODE_ARROWS]) && rowHidden(kRowsMode[d][MODE_MAP]) && rowHidden(kRowsMode[d][MODE_GUIDE]))
      hideAdd(&kRowsDisp[d], 1);
  if (rowHidden(kRowsDisp[0]) && rowHidden(kRowsDisp[1]))
    hideAdd(kRowsSetSep, 1);
}
bool modeSet(int d, int m) {
  int mode[DISP_N];
  for (int e = 0; e < DISP_N; e++)
    mode[e] = dispMode(e);
  mode[d] = m;
  int other = 1 - d;
  bool moved = false;
  if (modePlayer(m) && modePlayer(mode[other])) {  // one map player: the other display goes back to its arrows
    mode[other] = rowHidden(kRowsMode[other][MODE_ARROWS]) ? MODE_OFF : MODE_ARROWS;
    moved = true;
  }
  mkdir(kCfgDir, 0777);
  for (int e = 0; e < DISP_N; e++) {
    char p[128], b[16];
    snprintf(p, sizeof p, "%s/%s", kCfgDir, kModeFile[e]);
    snprintf(b, sizeof b, "%s\n", kModes[e][mode[e]].word);
    fileWrite(p, b);
  }
  bool guide = false;
  int k = -1;  // hud_map_mode: 0 map in the HUD, 1 map in the cluster, 2 guidance in the HUD, 3 guidance in the cluster
  for (int e = 0; e < DISP_N; e++) {
    guide = guide || mode[e] != MODE_OFF;
    if (modePlayer(mode[e]))
      k = (mode[e] == MODE_GUIDE ? 2 : 0) + (e == DISP_CLUSTER ? 1 : 0);
  }
  if (g_options[OPT_HUD].on != guide)
    toggle(OPT_HUD);  // librghook in mm-ipod, as the row "Turn arrows in cluster and HUD" did
  char v[128];
  snprintf(v, sizeof v, "%s/hud_video", kCfgDir);
  if (k >= 0) {
    mapModeSet(k);
    mapUse(k, true, true);
  } else if (flagGet(v)) {
    mapUse(mapMode(), false, true);  // the place (hud_map_mode) stays for the next time
  }
  modeTicks();
  char b[200];
  snprintf(b, sizeof b, "CarPlayMenu: %s -> %s%s%s%s (applies after restart)", kDispName[d], kModes[d][m].label,
           moved ? "; " : "", moved ? kDispName[other] : "", moved ? " -> Turn-by-turn arrows (one map player)" : "");
  logLine(b);
  return true;
}
template <int D, int M>
bool onMode(void *, const bmw::Parcel &) {
  return modeSet(D, M);
}
// "Touchpad sensitivity": one of the radio buttons; the others go off (the HMI does not do it for a plugin's models)
bool setSens(int k) {
  char v[16];
  int n = snprintf(v, sizeof v, "%u", kSens[k].mm);
  mkdir(kCfgDir, 0777);
  int fd = open(kPadMm, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd >= 0) {
    long w = write(fd, v, (unsigned long)n);
    (void)w;
    close(fd);
  }
  for (int j = 0; j < 3; j++)
    g_app->updateModel(kSens[j].model, j == k);
  if (kHudOnly)
    hudPadApply();  // iDrive 6: the touchpad's size in the carplay.ini copy
  else if (touchAny() && !g_safe)
    iniApply();  // the touchpad's size in Connectivity's carplay.ini
  char b[120];
  snprintf(b, sizeof b, "CarPlayMenu: Touchpad sensitivity -> %s (%u mm, applies after restart)", kSens[k].label, kSens[k].mm);
  logLine(b);
  return true;
}
bool setColour(int k) {
  char v[16];
  int n = snprintf(v, sizeof v, "%u", kColours[k].index);
  mkdir(kCfgDir, 0777);
  int fd = open(kHudColour, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd >= 0) {
    long w = write(fd, v, (unsigned long)n);
    (void)w;
    close(fd);
  }
  for (int j = 0; j < 3; j++)
    g_app->updateModel(kColours[j].model, j == k);
  char b[120];
  snprintf(b, sizeof b, "CarPlayMenu: Effect colour -> %s (%u, applies after restart)", kColours[k].label, kColours[k].index);
  logLine(b);
  return true;
}
bool onColOrange(void *, const bmw::Parcel &) {
  return setColour(0);
}
bool onColGrey(void *, const bmw::Parcel &) {
  return setColour(1);
}
bool onColBlack(void *, const bmw::Parcel &) {
  return setColour(2);
}
bool setCar(int k) {
  mkdir(kCfgDir, 0777);
  int fd = open(kHudCar, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd >= 0) {
    unsigned long n = 0;
    while (kCars[k].word[n])
      n++;
    long w = write(fd, kCars[k].word, n);
    (void)w;
    close(fd);
  }
  for (int j = 0; j < kCarN; j++)
    g_app->updateModel(kCars[j].model, j == k);
  char b[160];
  snprintf(b, sizeof b, "CarPlayMenu: Car and HUD type -> %s (hud_car %s; %s)", kCars[k].label, kCars[k].word,
           kHudOnly ? "applies at the next CarPlay connection, or Restart CarPlay" : "applies after Restart to apply");
  logLine(b);
  return true;
}
bool onCar0(void *, const bmw::Parcel &) {
  return setCar(0);
}
bool onCar1(void *, const bmw::Parcel &) {
  return setCar(1);
}
bool onCar2(void *, const bmw::Parcel &) {
  return setCar(2);
}
bool onCar3(void *, const bmw::Parcel &) {
  return setCar(3);
}
bool onCar4(void *, const bmw::Parcel &) {
  return setCar(4);
}
bool onCar5(void *, const bmw::Parcel &) {
  return setCar(5);
}
bool onFullscreen(void *, const bmw::Parcel &) {
  return toggle(OPT_FS);
}
bool onKnob(void *, const bmw::Parcel &) {
  return toggle(OPT_KNOB);
}
bool onPad(void *, const bmw::Parcel &) {
  return toggle(OPT_PAD);
}
bool onTap(void *, const bmw::Parcel &) {
  return toggle(OPT_TAP);
}
bool onTwo(void *, const bmw::Parcel &) {
  return toggle(OPT_TWO);
}
bool onZoom(void *, const bmw::Parcel &) {
  return toggle(OPT_ZOOM);
}
bool onHud(void *, const bmw::Parcel &) {
  return toggle(OPT_HUD);
}
bool onFill(void *, const bmw::Parcel &) {
  return toggle(OPT_FILL);
}
bool onHudDbg(void *, const bmw::Parcel &) {
  return toggle(OPT_HUDDBG);
}
bool onZoomCmd(void *, const bmw::Parcel &) {
  return toggle(OPT_ZCMD);
}
bool onClMap(void *, const bmw::Parcel &) {
  return toggle(OPT_CLMAP);
}
bool onCard(void *, const bmw::Parcel &) {
  return toggle(OPT_CARD);
}
bool onRound(void *, const bmw::Parcel &) {
  return toggle(OPT_ROUND);
}
bool onHw(void *, const bmw::Parcel &) {
  return toggle(OPT_HW);
}
bool onBlack(void *, const bmw::Parcel &) {
  return toggle(OPT_BLACK);
}
bool onCcf(void *, const bmw::Parcel &) {
  return toggle(OPT_CCF);
}
bool onFps(void *, const bmw::Parcel &) {
  return toggle(OPT_FPS);
}
bool onEag(void *, const bmw::Parcel &) {
  return toggle(OPT_EAG);
}
bool onClCard(void *, const bmw::Parcel &) {
  return toggle(OPT_CLCARD);
}
bool onGuided(void *, const bmw::Parcel &) {
  return toggle(OPT_GUIDED);
}
bool onZoomRev(void *, const bmw::Parcel &) {
  return toggle(OPT_ZREV);
}
bool onHudVideo(void *, const bmw::Parcel &) {
  return toggle(OPT_HUDVIDEO);
}
bool onBlink(void *, const bmw::Parcel &) {
  return toggle(OPT_BLINK);
}
bool onSensLow(void *, const bmw::Parcel &) {
  return setSens(0);
}
bool onSensMid(void *, const bmw::Parcel &) {
  return setSens(1);
}
bool onSensHigh(void *, const bmw::Parcel &) {
  return setSens(2);
}
// "Restart to apply": restart.sh (in the plugin folder) in a process of its own, which outlives the HMI. It makes the links again (boot.sh)
// and restarts the HMI and the CarPlay drivers through the system starter (starterPackageCtrl), which does not start them again by
// itself. Without restart.sh the HMI is stopped directly.
const char *const kRestartSh = "/var/opt/hmi/data/rw/Plugins/CarPlayMenu/restart.sh";
bool onRestart(void *, const bmw::Parcel &) {
  logLine("CarPlayMenu: Restart to apply -> restart.sh");
  flagSet(kRestartAsked, true);  // a reboot asked for, not a failed boot (bootloop guard: boot.sh resets the count)
  bootPendingGone("Restart to apply");
  if (g_safe) {
    unlink(kSafeMode);
    logLine("CarPlayMenu: leaving safe mode: the switches apply after the restart");
  }
  if (flagGet(kRestartSh) && spawnl(3 /* P_NOWAITO */, "/bin/ksh", "ksh", kRestartSh, (char *)0) != -1)
    return true;
  logLine("CarPlayMenu: restart.sh not started: stopping the HMI directly");
  flagSet(kRestart, true);
  kill(getpid(), 15);
  return true;
}

// "Restart CarPlay" (action 144, in the main menu right under "Car and HUD type >", both menus; 1.4.1 / 1.4.2 "Restart head unit",
// which rebooted the unit): NBT-AAD's process restart aimed at CarPlay (cprestart.h): the CarPlay session process mm-ipod is stopped (SIGTERM, then
// SIGKILL) and Connectivity starts a fresh session, which reads the HUD-only install's switches again. Never Connectivity. In a
// thread of its own, one at a time; every step in /dev/shmem/carplaymenu.log ("Restart CarPlay: ..."). The head unit itself is
// restarted by "Restart to apply" (full menu, restart.sh).
// Before the restart the HMI is sent to the home screen (focusEvent 152 -> raIntModel 151, modelType NativeStateID,
// value 3): CarPlay opens as a popup over whatever page has the focus, and if that was this menu, leaving the
// reversing camera showed the menu instead of CarPlay (issue #51: the camera closes CarPlay and the HMI goes back to the page under it).
const unsigned kActRestartCarPlay = 144;
const unsigned kActSizeProbe = 597;    // Tester options > Size probe (cptest.h in libcppip.so, through clusterhud)
const unsigned kActSampleVideo = 648;  // Tester options > Sample video (the same)
const unsigned kEvtToHome = 152;
// Since 2.0.0-beta.7 the tester pictures go through clusterhud like everything else (no MOST call of this plugin's own): a
// libcppip.so process of its own draws them (CPM_TEST=size|video, cptest.h), started as the alt-screen probe starts the player.
// Its log: /dev/shmem/cppip.log ("test: ...").
void testStart(const char *env, const char *what) {
  int (*sp)(int, const char *, const char *, ...) =
      (int (*)(int, const char *, const char *, ...))dlsym(dlopen("libc.so.3", 2), "spawnle");
  const char *envp[] = { "LD_PRELOAD=/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu/libcppip.so", env, 0 };
  int r = sp ? sp(3 /* P_NOWAITO */, "/bin/cat", "cat", (char *)0, envp) : -1;
  char m[160];
  snprintf(m, sizeof m, r == -1 ? "CarPlayMenu: %s: could not be started" : "CarPlayMenu: %s: started, through clusterhud (log: /dev/shmem/cppip.log)",
           what);
  logLine(m);
}
// Addons (docs/ADDONS.md, addontab.h): the rows the installer app merged into the menu (addons.tab, actions 10000 and up; the plugin's
// own stay below) and the runners of process addons. No addon code runs in the HMI: a row's use writes its file and the addon's
// command file; a process addon runs in a process of its own (libcpaddon.so preloaded into /bin/cat, src/addonrun.cpp), started
// here at the HMI start as the tester pictures are (testStart), or with its row (addon.ini start=flag). The runner restarts an addon
// that ended on a failure itself (max_restarts, src/addonrun.cpp). Not started in safe mode (the rows still save and forward).
const char *const kAddonRunner = "LD_PRELOAD=/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu/libcpaddon.so";
void addonSpawn(const char *name) {
  int (*sp)(int, const char *, const char *, ...) =
      (int (*)(int, const char *, const char *, ...))dlsym(dlopen("libc.so.3", 2), "spawnle");
  char env[48];
  snprintf(env, sizeof env, "CPA_ADDON=%s", name);
  const char *envp[] = { kAddonRunner, env, 0 };
  int r = sp ? sp(3 /* P_NOWAITO */, "/bin/cat", "cat", (char *)0, envp) : -1;
  char m[160];
  snprintf(m, sizeof m, r == -1 ? "CarPlayMenu: addon %s: the runner could not be started"
                                : "CarPlayMenu: addon %s: runner started (log: /dev/shmem/cpa-%s.log)",
           name, name);
  logLine(m);
}
void addonsAtStart() {
  addons::g_log = logLine;
  addons::load();                              // the rows (also in safe mode: they save and forward)
  addons::g_start = g_safe ? 0 : addonSpawn;  // start=boot now, start=flag with its row (addons::act)
  addons::startProcesses();
}
void addonModel(unsigned model, bool on) {
  g_app->updateModel(model, on);
}
// one stub for every addon row: the handler's object is the row (addHandler's delegate passes it back); anything else is not
// acted on
bool onAddonRow(void *row, const bmw::Parcel &) {
  if (!addons::act(static_cast<const addons::Row *>(row), addonModel))
    logLine("CarPlayMenu: addons: a handler call without one of the rows: not forwarded");
  return true;
}
bool onSizeProbe(void *, const bmw::Parcel &) {
  logLine("CarPlayMenu: Size probe");
  testStart("CPM_TEST=size", "Size probe");
  return true;
}
bool onSampleVideo(void *, const bmw::Parcel &) {
  logLine("CarPlayMenu: Sample video");
  testStart("CPM_TEST=video", "Sample video");
  return true;
}
bool onRestartCarPlay(void *, const bmw::Parcel &) {
  logLine("CarPlayMenu: Restart CarPlay");
  if (__atomic_exchange_n(&cpr::g_busy, 1, __ATOMIC_ACQ_REL)) {
    logLine("CarPlayMenu: Restart CarPlay: already restarting");
    return true;
  }
  g_app->triggerEvent(kEvtToHome);
  logLine("CarPlayMenu: Restart CarPlay: to the home screen");
  cpr::g_log = logLine;
  int t;
  if (pthread_create(&t, 0, cpr::restartThread, 0) != 0) {
    cpr::g_busy = 0;
    logLine("CarPlayMenu: Restart CarPlay: thread failed: not restarted");
  } else {
    pthread_detach(t);  // nobody joins it: its slot goes when it ends
  }
  return true;
}

// own vtable: a copy of bmw::PluginApp's vtable with onInit replaced.
enum {
  kSlotOnInit = 22,
  kVtblSlots = 41
};  // vtable _ZTVN3bmw9PluginAppE = 0xac = 2 header + 41 slots
void *g_vtbl[2 + kVtblSlots];

#include "cds.h"

bool appOnInit(bmw::PluginApp *self) {
  typedef bool (*Stub)(void *, const bmw::Parcel &);
  static const Stub stubs[OPT_N] = { onFullscreen, onKnob, onPad, onTap, onTwo, onZoom, onHud, onFill, onBlink, onHudDbg, onHudVideo, onZoomRev, onClMap, onZoomCmd, onCard, onBlack, onCcf, onFps, onEag, onGuided, onClCard, onRound, onHw };
  static const Stub sens[3] = { onSensLow, onSensMid, onSensHigh };
  for (int i = 0; i < OPT_N; i++) {
    if (!g_options[i].action)
      continue;  // no row of its own (2.0: hud_guidance and hud_video, set by the display modes)
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = stubs[i];
    self->addHandler(g_options[i].action, d);
  }
  for (int k = 0; k < 3; k++) {  // the HUD-only menu has them too (1.5.0, iDrive 6)
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = sens[k];
    self->addHandler(kSens[k].action, d);
  }
  static const Stub cols[3] = { onColOrange, onColGrey, onColBlack };
  for (int k = 0; k < 3; k++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = cols[k];
    self->addHandler(kColours[k].action, d);
  }
  static const Stub cars[kCarN] = { onCar0, onCar1, onCar2, onCar3, onCar4, onCar5 };
  for (int k = 0; k < kCarN; k++) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = cars[k];
    self->addHandler(kCars[k].action, d);
  }
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = onRestartCarPlay;
    self->addHandler(kActRestartCarPlay, d);
  }
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = onSizeProbe;
    self->addHandler(kActSizeProbe, d);
  }
  {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = onSampleVideo;
    self->addHandler(kActSampleVideo, d);
  }
  {  // both menus (1.5.0: the HUD-only install has restart.sh too, for the touchpad's carplay.ini)
    bmw::ActionDelegate r;
    r.object = self;
    r.stub = onRestart;
    self->addHandler(kActRestart, r);
  }
  {  // "HUD settings": the map and the tester options (both menus since 1.6.0)
    typedef bool (*PStub)(void *, const bmw::Parcel &);
    static const PStub size[2] = { onPick<0, 0>, onPick<0, 1> };
    static const PStub col[5] = { onPick<1, 0>, onPick<1, 1>, onPick<1, 2>, onPick<1, 3>, onPick<1, 4> };
    static const PStub det[5] = { onPick<3, 0>, onPick<3, 1>, onPick<3, 2>, onPick<3, 3>, onPick<3, 4> };
    static const PStub tx[4] = { onPick<4, 0>, onPick<4, 1>, onPick<4, 2>, onPick<4, 3> };
    static const PStub box[kPrefBoxN] = { onPick<5, 0>, onPick<5, 1>, onPick<5, 2>, onPick<5, 3>, onPick<5, 4> };
    static const PStub guide[3] = { onPick<6, 0>, onPick<6, 1>, onPick<6, 2> };
    static const PStub wait[5] = { onPick<7, 0>, onPick<7, 1>, onPick<7, 2>, onPick<7, 3>, onPick<7, 4> };
    pickRegister(self, kMapSize, 2, size);
    pickRegister(self, kMapCol, 5, col);
    pickRegister(self, kMapDet, 5, det);
    pickRegister(self, kMostTx, 4, tx);
    pickRegister(self, kPrefBox, kPrefBoxN, box);
    pickRegister(self, kGuide, 3, guide);
    pickRegister(self, kCallWait, 5, wait);
    static const PStub fps[6] = { onPick<8, 0>, onPick<8, 1>, onPick<8, 2>, onPick<8, 3>, onPick<8, 4>, onPick<8, 5> };
    pickRegister(self, kFps, 6, fps);
  }
  {  // 2.0: the display modes (Cluster >, HUD >)
    typedef bool (*MStub)(void *, const bmw::Parcel &);
    static const MStub mc[MODE_N] = { onMode<DISP_CLUSTER, 0>, onMode<DISP_CLUSTER, 1>, onMode<DISP_CLUSTER, 2>, onMode<DISP_CLUSTER, 3> };
    static const MStub mh[MODE_N] = { onMode<DISP_HUD, 0>, onMode<DISP_HUD, 1>, onMode<DISP_HUD, 2>, onMode<DISP_HUD, 3> };
    pickRegister(self, kModesC, MODE_N, mc);
    pickRegister(self, kModesH, MODE_N, mh);
  }
  for (int i = 0; i < addons::g_nRows; i++) {  // addon rows (addons.tab): one stub, the row as the handler's object
    bmw::ActionDelegate d;
    d.object = &addons::g_rows[i];
    d.stub = onAddonRow;
    self->addHandler(addons::g_rows[i].action, d);
  }
  bool ok = self->onInit();  // non-virtual call = the base implementation
  for (int i = 0; i < addons::g_nRows; i++)
    if (addons::g_rows[i].type != addons::kButton)
      self->updateModel(addons::g_rows[i].model, addons::on(addons::g_rows[i]));
  for (int i = 0; i < OPT_N; i++)
    if (g_options[i].model)
      self->updateModel(g_options[i].model, g_options[i].on);
  int lv = sensLevel(padMm());
  for (int k = 0; k < 3; k++)
    self->updateModel(kSens[k].model, k == lv);
  int cl = colourLevel();
  for (int k = 0; k < 3; k++)
    self->updateModel(kColours[k].model, k == cl);
  int ct = carLevel();
  for (int k = 0; k < kCarN; k++)
    self->updateModel(kCars[k].model, k == ct);
  {
    mapTicks();
    pickTick(kMostTx, 4, mostTxLevel());
    pickTick(kCallWait, 5, callWaitLevel());
    pickTick(kFps, 6, fpsLevel());
    for (int k = 0; k < kPrefBoxN; k++)
      self->updateModel(kPrefBox[k].model, prefBoxOn(k));
  }
  rowsForCar();
  dispForCar();
  modeTicks();  // after rowsForCar: a row menu_hide hides stays hidden (rowsShow)
  cds::start(self);  // the car's values for gauges (cds.h), subscribed 1.5 s later on the plugin's thread
  logLine("CarPlayMenu: onInit, handlers registered");
  return ok;
}

}  // namespace

extern "C" void *CarPlayMenu_create(bmw::IDispatcher &disp, const char *name, const bmw::Bundle &params,
                                    const bmw::Bundle &config) {
  void *obj = malloc(0x200);
  if (!obj)
    return 0;
  memset(obj, 0, 0x200);
  new (obj) bmw::PluginApp(disp, bmw::BasicString<char>(name ? name : "CarPlayMenu"), 1, 0, bmw::RHMI_INTERFACE_VERSION_1, params,
                           config);
  void **base = *reinterpret_cast<void ***>(obj);  // bmw::PluginApp's vtable (entry point)
  memcpy(g_vtbl, base - 2, sizeof(g_vtbl));        // [offset-to-top, typeinfo, 41 slots]
  g_vtbl[2 + kSlotOnInit] = reinterpret_cast<void *>(&appOnInit);
  *reinterpret_cast<void ***>(obj) = g_vtbl + 2;
  g_app = reinterpret_cast<bmw::PluginApp *>(obj);
  logLine("CarPlayMenu: create ok");
  kHudOnly = flagGet(kHudOnlyMark);
  if (!kHudOnly)
    detectBuild();  // HUD-only: no build needed (g_build stays 0), nothing is written into the HMI
  loadOptions();
  g_safe = flagGet(kSafeMode);
  applyAtStart();
  addonsAtStart();     // addons.tab's rows and the process addons' runners (docs/ADDONS.md)
  startStableTimer();  // boot.sh's bootloop guard: boot_pending goes after kStableS
  return obj;
}
extern "C" void CarPlayMenu_destroy(void *app) {
  if (!app)
    return;
  void **vt = *reinterpret_cast<void ***>(app);  // vtable[0] = complete destructor (~D1), without free
  reinterpret_cast<void (*)(void *)>(vt[0])(app);
  free(app);
}

struct pai {
  unsigned version;
  const char *name;
  const char *vendor;
  unsigned rhmi;
  void *create;
  void *destroy;
};
__attribute__((used, visibility("default"))) struct pai pluginAppInfo = {
  1, "CarPlay Advanced Settings", "CarPlay Advanced", 1, (void *)CarPlayMenu_create, (void *)CarPlayMenu_destroy
};
