// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// The unit's side of pipdecoder.h / pipscreen.h: mm-renderer's client, libstrm, Screen and the QNX calls, all looked up at run time
// (no new imports; a missing library or symbol only turns the PiP off). A port of NBT-AAD's renderer_api.hpp / hardware_decoder.cpp
// binding (PR 232). QNX 6.5 values used here (from its headers, not seen in a car on our side): RTLD_NOW 2, RTLD_GLOBAL 0x100,
// CLOCK_MONOTONIC 2, _NTO_TIMEOUT_SEND 0x10 / _NTO_TIMEOUT_REPLY 0x40 (1 << STATE_SEND 4 / STATE_REPLY 6), iov_t = {base, u32 len},
// P_WAIT 0. Library paths as NBT-AAD's on a G30 (007.039.008); on other images the plain names are tried.
#pragma once
#include "pipdecoder.h"

namespace pip {

struct UnitApi {
  // mm-renderer, libstrm
  void *(*mmr_connect_)(const char *);
  void (*mmr_disconnect_)(void *);
  void *(*mmr_context_create_)(void *, const char *, unsigned, unsigned);
  void (*mmr_context_destroy_)(void *);
  int (*mmr_context_parameters_)(void *, void *);
  int (*mmr_output_attach_)(void *, const char *, const char *);
  int (*mmr_output_parameters_)(void *, unsigned, void *);
  int (*mmr_input_attach_)(void *, const char *, const char *);
  int (*mmr_input_parameters_)(void *, void *);
  int (*mmr_speed_set_)(void *, int);
  int (*mmr_play_)(void *);
  int (*mmr_stop_)(void *);
  void *(*strm_dict_new_)();
  void *(*strm_dict_set_)(void *, const char *, const char *);
  void (*strm_dict_destroy_)(void *);
  // Screen
  int (*sc_create_context)(void **, int);
  int (*sc_destroy_context)(void *);
  int (*sc_get_context_iv)(void *, int, int *);
  int (*sc_get_context_pv)(void *, int, void **);
  int (*sc_get_display_iv)(void *, int, int *);
  int (*sc_create_window)(void **, void *);
  int (*sc_destroy_window)(void *);
  int (*sc_create_window_group)(void *, const char *);
  int (*sc_create_window_buffers)(void *, int);
  int (*sc_set_window_iv)(void *, int, const int *);
  int (*sc_set_window_pv)(void *, int, void **);
  int (*sc_set_window_cv)(void *, int, int, const char *);
  int (*sc_get_window_iv)(void *, int, int *);
  int (*sc_get_window_cv)(void *, int, int, char *);
  int (*sc_get_window_pv)(void *, int, void **);
  int (*sc_get_buffer_pv)(void *, int, void **);
  int (*sc_get_buffer_iv)(void *, int, int *);
  int (*sc_post_window)(void *, void *, int, const int *, int);
  int (*sc_flush_context)(void *, int);
  int (*sc_create_event)(void **);
  int (*sc_destroy_event)(void *);
  int (*sc_get_event)(void *, void *, unsigned long long);
  int (*sc_get_event_iv)(void *, int, int *);
  int (*sc_get_event_pv)(void *, int, void **);
  int (*sc_create_pixmap)(void **, void *);
  int (*sc_destroy_pixmap)(void *);
  int (*sc_set_pixmap_iv)(void *, int, const int *);
  int (*sc_create_pixmap_buffer)(void *);
  int (*sc_get_pixmap_pv)(void *, int, void **);
  int (*sc_read_window)(void *, void *, int, const int *, int);
  // libc (QNX)
  int (*name_open_)(const char *, int);
  int (*name_close_)(int);
  int (*msg_sendvs_r)(int, const void *, int, void *, int);
  int (*timer_timeout)(int, int, const void *, const unsigned long long *, unsigned long long *);
  int (*clock_gettime_)(int, void *);
  int (*getpid_)(void);
  int (*usleep_)(unsigned);
  void *(*malloc__)(unsigned long);
  void (*free__)(void *);
  int (*pthread_create_)(int *, const void *, void *(*)(void *), void *);
  int (*pthread_join_)(int, void **);
  int (*mutex_init)(void *, const void *);
  int (*mutex_lock)(void *);
  int (*mutex_trylock)(void *);
  int (*mutex_unlock)(void *);
  int (*spawnl_)(int, const char *, const char *, ...);
  int thread;

  bool load() {
    void *dict = dlopen("/opt/conn/lib/carplay/libstrm.so.1", 0x102);  // RTLD_NOW | RTLD_GLOBAL: the client imports it undeclared
    if (!dict)
      dict = dlopen("libstrm.so.1", 0x102);
    void *mm = dlopen("/opt/conn/lib/carplay/libmmrndclient.so.1", 2);
    if (!mm)
      mm = dlopen("libmmrndclient.so.1", 2);
    void *sc = dlopen("libscreen.so.1", 2), *c = dlopen("libc.so.3", 2);
    if (!dict || !mm || !sc || !c) {
      if (g_log)
        g_log(!dict ? "pip: libstrm.so.1 not found"
              : !mm ? "pip: libmmrndclient.so.1 not found"
              : !sc ? "pip: libscreen.so.1 not found"
                    : "pip: libc.so.3 not found");
      return false;
    }
    struct Sym {
      void *lib;
      const char *name;
      void **to;
    } syms[] = {
      { mm, "mmr_connect", (void **)&mmr_connect_ },
      { mm, "mmr_disconnect", (void **)&mmr_disconnect_ },
      { mm, "mmr_context_create", (void **)&mmr_context_create_ },
      { mm, "mmr_context_destroy", (void **)&mmr_context_destroy_ },
      { mm, "mmr_context_parameters", (void **)&mmr_context_parameters_ },
      { mm, "mmr_output_attach", (void **)&mmr_output_attach_ },
      { mm, "mmr_output_parameters", (void **)&mmr_output_parameters_ },
      { mm, "mmr_input_attach", (void **)&mmr_input_attach_ },
      { mm, "mmr_input_parameters", (void **)&mmr_input_parameters_ },
      { mm, "mmr_speed_set", (void **)&mmr_speed_set_ },
      { mm, "mmr_play", (void **)&mmr_play_ },
      { mm, "mmr_stop", (void **)&mmr_stop_ },
      { dict, "strm_dict_new", (void **)&strm_dict_new_ },
      { dict, "strm_dict_set", (void **)&strm_dict_set_ },
      { dict, "strm_dict_destroy", (void **)&strm_dict_destroy_ },
      { sc, "screen_create_context", (void **)&sc_create_context },
      { sc, "screen_destroy_context", (void **)&sc_destroy_context },
      { sc, "screen_get_context_property_iv", (void **)&sc_get_context_iv },
      { sc, "screen_get_context_property_pv", (void **)&sc_get_context_pv },
      { sc, "screen_get_display_property_iv", (void **)&sc_get_display_iv },
      { sc, "screen_create_window", (void **)&sc_create_window },
      { sc, "screen_destroy_window", (void **)&sc_destroy_window },
      { sc, "screen_create_window_group", (void **)&sc_create_window_group },
      { sc, "screen_create_window_buffers", (void **)&sc_create_window_buffers },
      { sc, "screen_set_window_property_iv", (void **)&sc_set_window_iv },
      { sc, "screen_set_window_property_pv", (void **)&sc_set_window_pv },
      { sc, "screen_set_window_property_cv", (void **)&sc_set_window_cv },
      { sc, "screen_get_window_property_iv", (void **)&sc_get_window_iv },
      { sc, "screen_get_window_property_cv", (void **)&sc_get_window_cv },
      { sc, "screen_get_window_property_pv", (void **)&sc_get_window_pv },
      { sc, "screen_get_buffer_property_pv", (void **)&sc_get_buffer_pv },
      { sc, "screen_get_buffer_property_iv", (void **)&sc_get_buffer_iv },
      { sc, "screen_post_window", (void **)&sc_post_window },
      { sc, "screen_flush_context", (void **)&sc_flush_context },
      { sc, "screen_create_event", (void **)&sc_create_event },
      { sc, "screen_destroy_event", (void **)&sc_destroy_event },
      { sc, "screen_get_event", (void **)&sc_get_event },
      { sc, "screen_get_event_property_iv", (void **)&sc_get_event_iv },
      { sc, "screen_get_event_property_pv", (void **)&sc_get_event_pv },
      { sc, "screen_create_pixmap", (void **)&sc_create_pixmap },
      { sc, "screen_destroy_pixmap", (void **)&sc_destroy_pixmap },
      { sc, "screen_set_pixmap_property_iv", (void **)&sc_set_pixmap_iv },
      { sc, "screen_create_pixmap_buffer", (void **)&sc_create_pixmap_buffer },
      { sc, "screen_get_pixmap_property_pv", (void **)&sc_get_pixmap_pv },
      { sc, "screen_read_window", (void **)&sc_read_window },
      { c, "name_open", (void **)&name_open_ },
      { c, "name_close", (void **)&name_close_ },
      { c, "MsgSendvs_r", (void **)&msg_sendvs_r },
      { c, "TimerTimeout", (void **)&timer_timeout },
      { c, "clock_gettime", (void **)&clock_gettime_ },
      { c, "getpid", (void **)&getpid_ },
      { c, "usleep", (void **)&usleep_ },
      { c, "malloc", (void **)&malloc__ },
      { c, "free", (void **)&free__ },
      { c, "pthread_create", (void **)&pthread_create_ },
      { c, "pthread_join", (void **)&pthread_join_ },
      { c, "pthread_mutex_init", (void **)&mutex_init },
      { c, "pthread_mutex_lock", (void **)&mutex_lock },
      { c, "pthread_mutex_trylock", (void **)&mutex_trylock },
      { c, "pthread_mutex_unlock", (void **)&mutex_unlock },
      { c, "spawnl", (void **)&spawnl_ },
    };
    for (u32 i = 0; i < sizeof syms / sizeof syms[0]; i++) {
      *syms[i].to = dlsym(syms[i].lib, syms[i].name);
      if (!*syms[i].to) {
        if (g_log) {
          char m[96] = "pip: symbol missing: ";
          u32 k = 21;
          for (u32 j = 0; syms[i].name[j] && k + 1 < sizeof m; j++)
            m[k++] = syms[i].name[j];
          m[k] = 0;
          g_log(m);
        }
        return false;
      }
    }
    return true;
  }

  // what pipdecoder.h / pipscreen.h call
  void *mmr_connect(const char *a) {
    return mmr_connect_(a);
  }
  void mmr_disconnect(void *a) {
    mmr_disconnect_(a);
  }
  void *mmr_context_create(void *a, const char *b, unsigned c, unsigned d) {
    return mmr_context_create_(a, b, c, d);
  }
  void mmr_context_destroy(void *a) {
    mmr_context_destroy_(a);
  }
  int mmr_context_parameters(void *a, void *b) {
    return mmr_context_parameters_(a, b);
  }
  int mmr_output_attach(void *a, const char *b, const char *c) {
    return mmr_output_attach_(a, b, c);
  }
  int mmr_output_parameters(void *a, unsigned b, void *c) {
    return mmr_output_parameters_(a, b, c);
  }
  int mmr_input_attach(void *a, const char *b, const char *c) {
    return mmr_input_attach_(a, b, c);
  }
  int mmr_input_parameters(void *a, void *b) {
    return mmr_input_parameters_(a, b);
  }
  int mmr_speed_set(void *a, int b) {
    return mmr_speed_set_(a, b);
  }
  int mmr_play(void *a) {
    return mmr_play_(a);
  }
  int mmr_stop(void *a) {
    return mmr_stop_(a);
  }
  void *strm_dict_new() {
    return strm_dict_new_();
  }
  void *strm_dict_set(void *a, const char *b, const char *c) {
    return strm_dict_set_(a, b, c);
  }
  void strm_dict_destroy(void *a) {
    strm_dict_destroy_(a);
  }
  int screen_create_context(void **a, int b) {
    return sc_create_context(a, b);
  }
  int screen_destroy_context(void *a) {
    return sc_destroy_context(a);
  }
  int screen_get_context_property_iv(void *a, int b, int *c) {
    return sc_get_context_iv(a, b, c);
  }
  int screen_get_context_property_pv(void *a, int b, void **c) {
    return sc_get_context_pv(a, b, c);
  }
  int screen_get_display_property_iv(void *a, int b, int *c) {
    return sc_get_display_iv(a, b, c);
  }
  int screen_create_window(void **a, void *b) {
    return sc_create_window(a, b);
  }
  int screen_destroy_window(void *a) {
    return sc_destroy_window(a);
  }
  int screen_create_window_group(void *a, const char *b) {
    return sc_create_window_group(a, b);
  }
  int screen_create_window_buffers(void *a, int b) {
    return sc_create_window_buffers(a, b);
  }
  int screen_set_window_property_iv(void *a, int b, const int *c) {
    return sc_set_window_iv(a, b, c);
  }
  int screen_set_window_property_pv(void *a, int b, void **c) {
    return sc_set_window_pv(a, b, c);
  }
  int screen_set_window_property_cv(void *a, int b, int c, const char *d) {
    return sc_set_window_cv(a, b, c, d);
  }
  int screen_get_window_property_iv(void *a, int b, int *c) {
    return sc_get_window_iv(a, b, c);
  }
  int screen_get_window_property_cv(void *a, int b, int c, char *d) {
    return sc_get_window_cv(a, b, c, d);
  }
  int screen_get_window_property_pv(void *a, int b, void **c) {
    return sc_get_window_pv(a, b, c);
  }
  int screen_get_buffer_property_pv(void *a, int b, void **c) {
    return sc_get_buffer_pv(a, b, c);
  }
  int screen_get_buffer_property_iv(void *a, int b, int *c) {
    return sc_get_buffer_iv(a, b, c);
  }
  int screen_post_window(void *a, void *b, int c, const int *d, int e) {
    return sc_post_window(a, b, c, d, e);
  }
  int screen_flush_context(void *a, int b) {
    return sc_flush_context(a, b);
  }
  int screen_create_event(void **a) {
    return sc_create_event(a);
  }
  int screen_destroy_event(void *a) {
    return sc_destroy_event(a);
  }
  int screen_get_event(void *a, void *b, unsigned long long c) {
    return sc_get_event(a, b, c);
  }
  int screen_get_event_property_iv(void *a, int b, int *c) {
    return sc_get_event_iv(a, b, c);
  }
  int screen_get_event_property_pv(void *a, int b, void **c) {
    return sc_get_event_pv(a, b, c);
  }
  int screen_create_pixmap(void **a, void *b) {
    return sc_create_pixmap(a, b);
  }
  int screen_destroy_pixmap(void *a) {
    return sc_destroy_pixmap(a);
  }
  int screen_set_pixmap_property_iv(void *a, int b, const int *c) {
    return sc_set_pixmap_iv(a, b, c);
  }
  int screen_create_pixmap_buffer(void *a) {
    return sc_create_pixmap_buffer(a);
  }
  int screen_get_pixmap_property_pv(void *a, int b, void **c) {
    return sc_get_pixmap_pv(a, b, c);
  }

  unsigned long process_id() {
    return (unsigned long)getpid_();
  }
  unsigned long long now_us() {
    struct {
      long sec, nsec;
    } t = { 0, 0 };
    clock_gettime_(2 /* CLOCK_MONOTONIC */, &t);
    return (unsigned long long)t.sec * 1000000ull + (unsigned long long)((unsigned long)t.nsec / 1000);
  }
  void sleep_ms(unsigned ms) {
    usleep_(ms * 1000);
  }
  int open_endpoint(const char *n) {
    return name_open_(n, 0);
  }
  void close_endpoint(int h) {
    name_close_(h);
  }
  // Screen's scaled read-back with a 1 s bound on its IPC (NBT-AAD: TimerTimeout SEND | REPLY, cancelled afterwards)
  int read_picture(void *window, void *buffer) {
    unsigned long long to = 1000000000ull;
    if (timer_timeout(2, 0x10 | 0x40, 0, &to, 0) < 0)
      return -1;
    int r = sc_read_window(window, buffer, 0, 0, 0);
    timer_timeout(2, 0, 0, 0, 0);
    return r;
  }
  // one packet to the mdev input: header {0, 0, 0, 0, type, size (+8 with a timestamp)}, [timestamp], data; 250 ms bound
  int send_packet(int h, unsigned type, const void *d, unsigned n, const unsigned long long *ts) {
    u32 hdr[6] = { 0, 0, 0, 0, type, n + (ts ? 8u : 0u) };
    struct {
      const void *base;
      u32 len;
    } iov[3] = { { hdr, sizeof hdr }, { ts ? (const void *)ts : d, ts ? 8u : n }, { d, n } };
    unsigned long long to = 250000000ull;
    if (timer_timeout(2, 0x10 | 0x40, 0, &to, 0) < 0)
      return -1;
    int r = msg_sendvs_r(h, iov, ts ? 3 : 2, 0, 0);
    timer_timeout(2, 0, 0, 0, 0);
    return r;
  }
  void *malloc_(unsigned long n) {
    return malloc__(n);
  }
  void free_(void *p) {
    if (p)
      free__(p);
  }
  void *mutex_new() {
    void *m = malloc__(32);  // pthread_mutex_t is 8 bytes on QNX 6.5; room to spare
    if (m && mutex_init(m, 0)) {
      free__(m);
      return 0;
    }
    return m;
  }
  void lock(void *m) {
    mutex_lock(m);
  }
  bool trylock(void *m) {
    return mutex_trylock(m) == 0;
  }
  void unlock(void *m) {
    mutex_unlock(m);
  }
  bool thread_start(void *(*f)(void *), void *a) {
    return pthread_create_(&thread, 0, f, a) == 0;
  }
  void thread_join() {
    pthread_join_(thread, 0);
  }
  // a command, waited for (the producer address, pip_address)
  int run(const char *path, const char *a0, const char *a1, const char *a2, const char *a3, const char *a4, const char *a5) {
    return spawnl_(0 /* P_WAIT */, path, a0, a1, a2, a3, a4, a5, (const char *)0);
  }
};

}  // namespace pip
