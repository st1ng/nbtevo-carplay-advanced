// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// rgusb.cpp — part of every librghook build (1.5.4): "Save logs to USB" (switch usb_log) from inside mm-ipod, for cars where the menu
// plugin never runs and so never copies (iDrive 6 without apps coding, the turn-by-turn install: e.g. a G31 with an Ethernet KOMBI,
// where the KOMBI's lane row was to be checked). The copying is the plugin's own (usblog.h, built with USBLOG_GUEST):
//   * rghook.c calls rgu_start() when it finds the iAP2 transport (each CarPlay session); one thread, at priority 10 at most, so
//     mm-ipod's own threads never wait for it, and nothing of mm-ipod's (no lock of rghook's) is held while it writes to the stick;
//   * every kPollMs: with usb_log in the settings folder and the HMI's copier not running (its USBLOG_ALIVE older than kAliveMs), one
//     round; once more after usb_log goes, for its own last line. Where each log was copied up to is shared with the HMI's copier and
//     the next session through USBLOG_STATE, so nothing is copied twice;
//   * it ends with mm-ipod: what the logs get between two sessions is copied at the next one.
// Lines go to rghook.log ("usb: ..."), which is itself one of the logs copied.
extern "C" {
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
int close(int);
int snprintf(char *, unsigned long, const char *, ...);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);
int usleep(unsigned);
}
#include "rgview.h"

#define O_WRONLY 1
#define O_CREAT 0x100
#define O_APPEND 8
#define USBLOG_GUEST
#define USBLOG_TAG "usb: "
namespace hud {  // cprestart.h's clock (in the plugin it is hud.h's)
inline unsigned nowMs() {
  return rg_ms();
}
}  // namespace hud
#include "cprestart.h"
#include "usblog.h"

#ifndef RGUSB_NO_AEABI  // librghook-chs.so: clusterhud's chs_aeabi.c is that object's one set (build.sh checks there is one)
extern "C" {  // clang's EABI helpers for aligned block copies; QNX's libc.so.3 does not export them
__attribute__((visibility("hidden"))) void __aeabi_memcpy8(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memcpy4(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memcpy(void *d, const void *s, __SIZE_TYPE__ n) {
  memcpy(d, s, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr8(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr4(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
__attribute__((visibility("hidden"))) void __aeabi_memclr(void *p, __SIZE_TYPE__ n) {
  memset(p, 0, n);
}
}
#endif

namespace {

volatile int g_started;

void logLine(const char *m) {
  rg_log_line(m);
}

void *copier(void *) {
  rg_lower_priority(10);
  usblog::g_log = logLine;
  bool was = false;
  int hmi = -1;  // what was said last: 1 the HMI's copier runs, 0 this one copies
  for (;;) {
    bool on = rg_switch("usb_log") != 0;
    bool other = on && usblog::hmiCopying(rg_ms());
    if (on && (int)other != hmi) {
      rg_log_line(other ? "usb: the menu plugin copies the logs" : "usb: copying the logs from mm-ipod");
      hmi = other;
    }
    if ((on && !other) || (was && !on))
      usblog::step();
    was = on && !other;
    usleep(usblog::kPollMs * 1000);
  }
  return 0;
}

}  // namespace

extern "C" void rgu_start(void) {
  if (__atomic_exchange_n(&g_started, 1, __ATOMIC_ACQ_REL))
    return;
  pthread_t t;
  if (pthread_create(&t, 0, copier, 0) != 0) {
    rg_log_line("usb: no thread: the logs are not saved to USB from mm-ipod");
    return;
  }
  pthread_detach(t);
}
