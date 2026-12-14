"""libcppinch.so's CarPlay alternate-screen probe (src/altscreen.h, test switch alt_screen) against a stand-in libconn_carplay.so.

The stand-in has a small CFLite of its own (strings, 64-bit numbers, arrays, dictionaries; nothing is freed; CFRetain / CFRelease
count only the host's session) and the originals: the session's "displays" property (one display, as the stock receiver), /info
(with extendedFeatures), SETUP (records the call; 111 unsupported), TEARDOWN, and AirPlayReceiverSessionSendCommand (prints each
command, completes it at once).
A host program loads pinch.c's library first (as LD_PRELOAD puts it), redirects the switch folder and /dev/shmem to a temporary
folder, calls the hooks and prints what came back."""
import os, re, shutil, struct, subprocess, sys, tempfile, unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

FAKE_CONN = r'''
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
enum { T_STR = 7, T_NUM = 8, T_ARR = 9, T_DICT = 10 };
typedef struct { int t; char *s; long long v; int n; void *k[32]; void *x[32]; } obj;
const int kCFLArrayCallBacksCFLTypes = 1, kCFLDictionaryKeyCallBacksCFLTypes = 2, kCFLDictionaryValueCallBacksCFLTypes = 3;
static obj *mk(int t) { obj *o = calloc(1, sizeof *o); o->t = t; return o; }
void *CFStringCreateWithCString(void *a, const char *s, unsigned e) { obj *o = mk(T_STR); o->s = strdup(s); return o; }
int CFStringGetCString(void *s, char *b, long n, unsigned e) {
  obj *o = s; if (!o || o->t != T_STR) return 0; snprintf(b, n, "%s", o->s); return 1; }
unsigned CFGetTypeID(const void *o) { return ((const obj *)o)->t; }
unsigned CFArrayGetTypeID(void) { return T_ARR; }
unsigned CFDictionaryGetTypeID(void) { return T_DICT; }
long CFArrayGetCount(const void *a) { return ((const obj *)a)->n; }
void *CFArrayGetValueAtIndex(const void *a, long i) { return ((const obj *)a)->x[i]; }
void *CFArrayCreateMutable(void *al, long c, const void *cb) { return mk(T_ARR); }
void CFArrayAppendValue(void *a, const void *v) { obj *o = a; o->x[o->n++] = (void *)v; }
void *CFDictionaryCreateMutable(void *al, long c, const void *kc, const void *vc) { return mk(T_DICT); }
void *CFDictionaryCreateMutableCopy(void *al, long c, const void *d) { obj *o = mk(T_DICT); memcpy(o, d, sizeof *o); return o; }
static int find(const obj *d, const void *k) {
  for (int i = 0; i < d->n; i++) if (!strcmp(((obj *)d->k[i])->s, ((const obj *)k)->s)) return i;
  return -1; }
void *CFDictionaryGetValue(const void *d, const void *k) { int i = find(d, k); return i < 0 ? 0 : ((const obj *)d)->x[i]; }
void CFDictionarySetValue(void *d, const void *k, const void *v) {
  obj *o = d; int i = find(o, k); if (i < 0) { i = o->n++; o->k[i] = (void *)k; } o->x[i] = (void *)v; }
int CFDictionarySetInt64(void *d, const void *k, long long v) { obj *n = mk(T_NUM); n->v = v; CFDictionarySetValue(d, k, n); return 0; }
long long CFDictionaryGetInt64(const void *d, const void *k, int *e) {
  obj *n = CFDictionaryGetValue(d, k); if (e) *e = n ? 0 : -1; return n ? n->v : 0; }
int calls_prop, calls_info, calls_setup, calls_send, send_fail, main_done, retains, releases, setup110_ms;
extern int usleep(unsigned);
char fake_session[64]; /* the session the host program passes; only its retains and releases are counted */
const void *CFRetain(const void *o) { if (o == fake_session) retains++; return o; }
void CFRelease(const void *o) { if (o == fake_session) releases++; }
/* for the probe's dump */
unsigned CFStringGetTypeID(void) { return T_STR; }
unsigned CFNumberGetTypeID(void) { return T_NUM; }
int CFNumberGetValue(const void *n, int type, void *out) { *(long long *)out = ((const obj *)n)->v; return 1; }
long CFDictionaryGetCount(const void *d) { return ((const obj *)d)->n; }
void CFDictionaryGetKeysAndValues(const void *d, const void **k, const void **v) {
  const obj *o = d; for (int i = 0; i < o->n; i++) { k[i] = o->k[i]; v[i] = o->x[i]; } }
static void *S(const char *s) { return CFStringCreateWithCString(0, s, 0); }
static const char *txt(obj *o) { return o && o->t == T_STR ? o->s : "-"; }
/* AirPlayReceiverSessionSendCommand(session, request, completion, context): prints the command; the first send_fail calls fail
   with kStateErr (as before AirPlayReceiverSessionStart); otherwise the completion gets {status: 0} at once */
typedef void (*done_fn)(int, const void *, void *);
int AirPlayReceiverSessionSendCommand(void *ses, const void *req, done_fn done, void *ctx) {
  calls_send++;
  obj *p = CFDictionaryGetValue(req, S("params"));
  printf("cmd %s uuid %s url %s session %s main %d\n", txt(CFDictionaryGetValue(req, S("type"))),
         p ? txt(CFDictionaryGetValue(p, S("uuid"))) : "-", p ? txt(CFDictionaryGetValue(p, S("url"))) : "-",
         ses == fake_session ? "ok" : "other", main_done);
  obj *zd = p ? CFDictionaryGetValue(p, S("zoomDirection")) : 0;
  if (zd) printf("zoom direction %lld\n", zd->v);
  for (int i = 0; p && i < p->n; i++) {
    obj *k = p->k[i], *v = p->x[i];
    if (!strcmp(k->s, "uuid") || !strcmp(k->s, "url") || !strcmp(k->s, "zoomDirection")) continue;
    if (v->t == T_NUM) printf("param %s %lld\n", k->s, v->v);
    else if (v->t == T_STR) printf("param %s %s\n", k->s, v->s);
    else printf("param %s other\n", k->s);
  }
  fflush(stdout);
  if (send_fail > 0) { send_fail--; return -6709; }
  obj *r = CFDictionaryCreateMutable(0, 0, 0, 0);
  CFDictionarySetInt64(r, S("status"), 0);
  if (done) done(0, r, ctx);
  return 0;
}
void *AirPlayReceiverSessionPlatformCopyProperty(void *s, unsigned f, void *key, void *q, int *err) {
  calls_prop++; *err = 0;
  if (strcmp(((obj *)key)->s, "displays")) return S("other");
  obj *d = CFDictionaryCreateMutable(0, 0, 0, 0);
  CFDictionarySetValue(d, S("uuid"), S("main-uuid"));
  CFDictionarySetInt64(d, S("widthPixels"), 1440); CFDictionarySetInt64(d, S("heightPixels"), 540);
  obj *a = CFArrayCreateMutable(0, 0, 0); CFArrayAppendValue(a, d); return a; }
void *AirPlayCopyServerInfo(void *a, void *b, void *c, int *err) {
  calls_info++; *err = 0;
  obj *d = CFDictionaryCreateMutable(0, 0, 0, 0), *x = CFArrayCreateMutable(0, 0, 0);
  CFArrayAppendValue(x, S("audioFormats"));
  CFDictionarySetValue(d, S("extendedFeatures"), x);
  CFDictionarySetValue(d, S("sourceVersion"), S("280.33.8"));
  CFDictionarySetInt64(d, S("features"), 0x5A7FFFF7ll);
  return d; }
/* SETUP: stream 111 is unsupported (as the stock code), anything else set up; stream 110 marks the main screen set up */
int AirPlayReceiverSessionSetup(void *s, void *req, void **resp) {
  calls_setup++;
  obj *st = CFDictionaryGetValue(req, S("streams"));
  int has110 = 0;
  for (int i = 0; st && i < st->n; i++) {
    long long t = CFDictionaryGetInt64(st->x[i], S("type"), 0);
    if (t == 111) return -6735;
    has110 |= t == 110;
  }
  if (has110) { printf("stock setup 110 begins\n"); fflush(stdout); if (setup110_ms) usleep(setup110_ms * 1000);
                printf("stock setup 110 ends\n"); fflush(stdout); main_done = 1; }
  return 0; }
/* the pairing session's key derivation: a fixed key (byte i = i * 7 + 1), whatever the salt */
int PairingSessionDeriveKey(void *ps, const void *salt, unsigned long sl, const void *info, unsigned long il, unsigned long kl,
                            unsigned char *out) { for (unsigned long i = 0; i < kl; i++) out[i] = (unsigned char)(i * 7 + 1); return 0; }
void AirPlayReceiverSessionTearDown(void *s, void *req, int reason, unsigned char *done) { if (done) *done = 1; }
'''

MAIN = r'''
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
static char dir[512];
int open(const char *p, int fl, ...) {
  static int (*real)(const char *, int, ...);
  if (!real) real = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
  va_list a; va_start(a, fl); int mode = va_arg(a, int); va_end(a);
  char q[1024];
  const char *sw = "/var/opt/hmi/data/rw/carplaymenu/", *sh = "/dev/shmem/";
  if (!strncmp(p, sw, strlen(sw))) { snprintf(q, sizeof q, "%s/sw/%s", dir, p + strlen(sw)); p = q; }
  else if (!strncmp(p, "/fs/sda1/", 9)) { snprintf(q, sizeof q, "%s/none", dir); p = q; }
  else if (!strncmp(p, sh, strlen(sh))) { snprintf(q, sizeof q, "%s/%s", dir, p + strlen(sh)); p = q; }
  int fm = 0;  /* QNX flags as pinch.c passes them: 1 O_WRONLY, 8 O_APPEND, 0x100 O_CREAT, 0x200 O_TRUNC */
  if (fl & 0x30d) {
    fm = (fl & 3) | (fl & 8 ? O_APPEND : 0) | (fl & 0x100 ? O_CREAT : 0) | (fl & 0x200 ? O_TRUNC : 0);
  } else fm = fl;
  return real(p, fm, mode);
}
/* the same redirection for unlink (the command file and the keyframe request are removed after reading) */
int unlink(const char *p) {
  static int (*real)(const char *);
  if (!real) real = (int (*)(const char *))dlsym(RTLD_NEXT, "unlink");
  char q[1024];
  const char *sh = "/dev/shmem/", *sw = "/var/opt/hmi/data/rw/carplaymenu/";
  if (!strncmp(p, sh, strlen(sh))) { snprintf(q, sizeof q, "%s/%s", dir, p + strlen(sh)); p = q; }
  else if (!strncmp(p, sw, strlen(sw))) { snprintf(q, sizeof q, "%s/sw/%s", dir, p + strlen(sw)); p = q; }
  return real(p);
}
#include <time.h>
/* pinch.c's now_ms asks for QNX's CLOCK_MONOTONIC, 2 (on the Mac and on Linux another clock or none) */
int clock_gettime(clockid_t c, struct timespec *t) {
  static int (*real)(clockid_t, struct timespec *);
  if (!real) real = (int (*)(clockid_t, struct timespec *))dlsym(RTLD_NEXT, "clock_gettime");
  return real(c == 2 ? CLOCK_MONOTONIC : c, t);
}
typedef void *(*prop_fn)(void *, unsigned, void *, void *, int *);
typedef void *(*info_fn)(void *, void *, void *, int *);
typedef int (*setup_fn)(void *, void *, void **);
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
/* a stand-in for the PiP player (libcppip.so): connects to the probe's feed and keeps what comes in feed.bin */
static int g_feedPort;
static void *feedReader(void *) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET; a.sin_port = htons((unsigned short)g_feedPort); a.sin_addr.s_addr = htonl(0x7f000001);
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) return 0;
  char p[600]; snprintf(p, sizeof p, "%s/feed.bin", dir);
  FILE *f = fopen(p, "wb");
  char b[65536]; long n;
  while ((n = read(fd, b, sizeof b)) > 0) { fwrite(b, 1, n, f); fflush(f); }
  fclose(f); close(fd);
  return 0;
}
__attribute__((visibility("default"))) int cppip_spawn_test(int port) {
  g_feedPort = port; pthread_t t; pthread_create(&t, 0, feedReader, 0); pthread_detach(t); return 4242; /* a pid, as spawnle answers */
}
/* the main-screen lock's signals to the player: printed, not sent */
__attribute__((visibility("default"))) int cppip_signal_test(int pid, int sig) {
  printf("signal %d %s\n", pid, sig == 23 ? "STOP" : sig == 25 ? "CONT" : "other"); fflush(stdout); return 0;
}
static setup_fn g_setup; static void *g_ses, *g_mreq;
static void *mainLater(void *) { void *resp = 0; printf("main %d\n", g_setup(g_ses, g_mreq, &resp)); fflush(stdout); return 0; }
int main(int argc, char **argv) {
  snprintf(dir, sizeof dir, "%s", argv[3]);
  if (argc > 5 && !strcmp(argv[4], "take")) { /* stream 111 taken: SETUP it, then send argv[5]'s bytes to the port given */
    /* argv[6], options: "main" a SETUP of stream 110 after the 111 one, "mainfirst" before it; "fail<n>" the first n sends fail;
       "waitcmd[<n>]" the bytes only after the n-th command (2); "teardown" the session torn down right after its SETUPs;
       "linger<ms>" that long before the end */
    const char *opt = argc > 6 ? argv[6] : "";
    void *pin = dlopen(argv[2], RTLD_NOW | RTLD_GLOBAL), *conn = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!conn || !pin) { printf("load failed %s\n", dlerror()); return 1; }
    int (*derive)(void *, const void *, unsigned long, const void *, unsigned long, unsigned long, unsigned char *) =
        dlsym(pin, "PairingSessionDeriveKey");
    setup_fn setup = (setup_fn)dlsym(pin, "AirPlayReceiverSessionSetup");
    void (*teardown)(void *, void *, int, unsigned char *) = dlsym(pin, "AirPlayReceiverSessionTearDown");
    void *ses = dlsym(conn, "fake_session");
    int *sends = dlsym(conn, "calls_send"), *retains = dlsym(conn, "retains"), *releases = dlsym(conn, "releases");
    const char *fl = strstr(opt, "fail");
    if (fl) *(int *)dlsym(conn, "send_fail") = atoi(fl + 4);
    void *(*S)(void *, const char *, unsigned) = dlsym(conn, "CFStringCreateWithCString");
    long (*cnt)(const void *) = dlsym(conn, "CFArrayGetCount");
    void *(*at)(const void *, long) = dlsym(conn, "CFArrayGetValueAtIndex");
    void *(*get)(const void *, const void *) = dlsym(conn, "CFDictionaryGetValue");
    long long (*gi)(const void *, const void *, int *) = dlsym(conn, "CFDictionaryGetInt64");
    void *(*dnew)(void *, long, const void *, const void *) = dlsym(conn, "CFDictionaryCreateMutable");
    void *(*anew)(void *, long, const void *) = dlsym(conn, "CFArrayCreateMutable");
    void (*app)(void *, const void *) = dlsym(conn, "CFArrayAppendValue");
    void (*set)(void *, const void *, const void *) = dlsym(conn, "CFDictionarySetValue");
    int (*seti)(void *, const void *, long long) = dlsym(conn, "CFDictionarySetInt64");
    unsigned char k[32];
    derive((void *)0x1234, "Control-Salt", 12, "Control-Read-Encryption-Key", 27, 32, k); /* as the session does first */
    void *resp = 0;
    setup(ses, dnew(0, 0, 0, 0), &resp);
    void *mreq = dnew(0, 0, 0, 0), *mst = anew(0, 0, 0), *m1 = dnew(0, 0, 0, 0);
    seti(m1, S(0, "type", 0), 110); app(mst, m1);
    set(mreq, S(0, "streams", 0), mst);
    if (strstr(opt, "mainfirst")) { resp = 0; printf("main %d\n", setup(ses, mreq, &resp)); }
    void *req = dnew(0, 0, 0, 0), *st = anew(0, 0, 0), *s1 = dnew(0, 0, 0, 0);
    seti(s1, S(0, "type", 0), 111); seti(s1, S(0, "streamConnectionID", 0), 12345); app(st, s1);
    set(req, S(0, "streams", 0), st);
    resp = 0;
    int r = setup(ses, req, &resp), x = 0;
    long long port = resp ? gi(at(get(resp, S(0, "streams", 0)), 0), S(0, "dataPort", 0), &x) : 0;
    printf("take %d port %lld streams %ld\n", r, port, resp ? cnt(get(resp, S(0, "streams", 0))) : 0);
    fflush(stdout);
    if (strstr(opt, "main") && !strstr(opt, "mainfirst")) { resp = 0; printf("main %d\n", setup(ses, mreq, &resp)); }
    if (strstr(opt, "teardown")) { unsigned char d = 0; teardown(ses, dnew(0, 0, 0, 0), 0, &d); printf("teardown %d\n", d); }
    fflush(stdout);
    if (!port && !strstr(opt, "knob") && !strstr(opt, "cmdfile")) return 0;
    if (!port) goto knobs; /* "knob" without the probe: no stream 111 to feed */
    const char *w = strstr(opt, "waitcmd");
    if (w)
      for (int i = 0, want = atoi(w + 7) ? atoi(w + 7) : 2; i < 100 && *sends < want; i++) usleep(50000);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(0x7f000001);
    if (connect(fd, (void *)&a, sizeof a)) { printf("connect failed\n"); return 1; }
    FILE *f = fopen(argv[5], "rb");
    static char buf[1 << 16];
    size_t n, sent = 0;
    /* "mainmid": half the bytes, then a SETUP of 110 whose stock call takes 600 ms, the rest sent while it runs (the main-screen lock) */
    long half = 0; pthread_t mt = 0; int joined = 0;
    if (strstr(opt, "mainmid")) { fseek(f, 0, SEEK_END); half = ftell(f) / 2; fseek(f, 0, SEEK_SET); }
    while ((n = fread(buf, 1, 997, f)) > 0) { /* odd pieces: messages split across reads */
      write(fd, buf, n); sent += n;
      if (half && sent >= (size_t)half && !mt) {
        usleep(300000);
        *(int *)dlsym(conn, "setup110_ms") = 600; g_setup = setup; g_ses = ses; g_mreq = mreq;
        pthread_create(&mt, 0, mainLater, 0); usleep(100000);
      }
      if (mt && !joined && sent >= (size_t)half * 3 / 2) { pthread_join(mt, 0); joined = 1; usleep(100000); } /* the last quarter after it */
    }
    if (mt && !joined) pthread_join(mt, 0);
    fclose(f);
    usleep(300000);
    close(fd);
    usleep(300000);
    if (strstr(opt, "urlswap")) { /* "urlswap": a new URL in the switch file, as written in the car */
      char up[600]; snprintf(up, sizeof up, "%s/sw/alt_screen_url", dir);
      FILE *u = fopen(up, "w"); fputs("maps:/car/instrumentcluster/instructioncard?showETA=yes&maneuverLayout=\n", u); fclose(u);
    }
  knobs:;
    const char *kn = strstr(opt, "knob"); /* "knob<n>": n knob steps clockwise, then one back (setKnobEvt as the HMI calls it) */
    if (kn) {
      int (*knob)(void *, int, int, int, int, int, int) = dlsym(pin, "_ZN18CCarplayServiceMgr10setKnobEvtEbbbiii");
      int n = atoi(kn + 4), e = 0;
      void *(*cprop)(void *, unsigned, void *, void *, int *) = dlsym(pin, "AirPlayReceiverSessionPlatformCopyProperty");
      if (cprop) cprop(ses, 0, S(0, "displays", 0), 0, &e); /* as /info asks for it: the main display's uuid */
      usleep(100000);
      for (int i = 0; i < n; i++) printf("knob +1 -> %d\n", knob ? knob(0, 0, 0, 0, 0, 0, 1) : -1);
      printf("knob -1 -> %d\n", knob ? knob(0, 0, 0, 0, 0, 0, -1) : -1);
      fflush(stdout);
    }
    if (strstr(opt, "cmdfile")) { /* "cmdfile": commands by hand, as tools/car_session.py cpcmd writes them */
      int e = 0;
      void *(*cprop)(void *, unsigned, void *, void *, int *) = dlsym(pin, "AirPlayReceiverSessionPlatformCopyProperty");
      if (cprop) cprop(ses, 0, S(0, "displays", 0), 0, &e);
      char cp[600]; snprintf(cp, sizeof cp, "%s/cppinch.cmd", dir);
      FILE *c = fopen(cp, "w");
      fputs("mapAppearanceUpdate @main appearanceMode=1 appearanceSetting=2\nupdateViewArea @alt viewAreaIndex=1\n"
            "setLimitedUI limitedUI=true\nsetNightMode nightMode=false\n", c);
      fclose(c);
    }
    const char *l = strstr(opt, "linger");
    if (l) usleep(atoi(l + 6) * 1000);
    printf("sent\nsends %d retains %d releases %d\n", *sends, *retains, *releases);
    return 0;
  }
  void *pin = dlopen(argv[2], RTLD_NOW | RTLD_GLOBAL);
  void *conn = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
  if (!conn || !pin) { printf("load failed %s\n", dlerror()); return 1; }
  prop_fn prop = (prop_fn)dlsym(pin, "AirPlayReceiverSessionPlatformCopyProperty");
  info_fn info = (info_fn)dlsym(pin, "AirPlayCopyServerInfo");
  setup_fn setup = (setup_fn)dlsym(pin, "AirPlayReceiverSessionSetup");
  void *(*S)(void *, const char *, unsigned) = dlsym(conn, "CFStringCreateWithCString");
  int (*cs)(void *, char *, long, unsigned) = dlsym(conn, "CFStringGetCString");
  long (*cnt)(const void *) = dlsym(conn, "CFArrayGetCount");
  void *(*at)(const void *, long) = dlsym(conn, "CFArrayGetValueAtIndex");
  void *(*get)(const void *, const void *) = dlsym(conn, "CFDictionaryGetValue");
  long long (*gi)(const void *, const void *, int *) = dlsym(conn, "CFDictionaryGetInt64");
  void *(*dnew)(void *, long, const void *, const void *) = dlsym(conn, "CFDictionaryCreateMutable");
  void *(*anew)(void *, long, const void *) = dlsym(conn, "CFArrayCreateMutable");
  void (*app)(void *, const void *) = dlsym(conn, "CFArrayAppendValue");
  void (*set)(void *, const void *, const void *) = dlsym(conn, "CFDictionarySetValue");
  int (*seti)(void *, const void *, long long) = dlsym(conn, "CFDictionarySetInt64");
  int err = 1;
  void *d = prop(0, 0, S(0, "displays", 0), 0, &err);
  printf("displays %ld err %d\n", cnt(d), err);
  for (long i = 0; i < cnt(d); i++) {
    void *e = at(d, i); int x;
    long long t = gi(e, S(0, "type", 0), &x), w = gi(e, S(0, "widthPixels", 0), &x), h = gi(e, S(0, "heightPixels", 0), &x);
    void *va = get(e, S(0, "viewAreas", 0));
    char u[64] = "-"; void *uu = get(e, S(0, "uuid", 0)); if (uu) cs(uu, u, sizeof u, 0);
    long long sw = -1;
    if (va) { void *sa = get(at(va, 0), S(0, "safeArea", 0)); if (sa) sw = gi(sa, S(0, "widthPixels", 0), &x); }
    printf("display %lld %lld %lld views %ld safe %lld uuid %s\n", t, w, h, va ? cnt(va) : 0, sw, u);
    if (t == 111) printf("physical %lld %lld\n", gi(e, S(0, "widthPhysical", 0), &x), gi(e, S(0, "heightPhysical", 0), &x));
    char iu[200]; void *iuo = get(e, S(0, "initialURL", 0));
    if (iuo) { cs(iuo, iu, sizeof iu, 0); printf("initialURL %s\n", iu); }
    if (t == 111 && get(e, S(0, "uiAppearanceMode", 0)))
      printf("appearance ui %lld %lld map %lld %lld\n", gi(e, S(0, "uiAppearanceMode", 0), &x), gi(e, S(0, "uiAppearanceSetting", 0), &x),
             gi(e, S(0, "mapAppearanceMode", 0), &x), gi(e, S(0, "mapAppearanceSetting", 0), &x));
  }
  void *o = prop(0, 0, S(0, "audioFormats", 0), 0, &err);
  char b[64]; cs(o, b, sizeof b, 0); printf("other %s\n", b);
  void *in = info(0, 0, 0, &err);
  void *x = get(in, S(0, "extendedFeatures", 0));
  printf("ext");
  for (long i = 0; i < cnt(x); i++) { cs(at(x, i), b, sizeof b, 0); printf(" %s", b); }
  printf("\n");
  void *req = dnew(0, 0, 0, 0), *st = anew(0, 0, 0), *s1 = dnew(0, 0, 0, 0), *s2 = dnew(0, 0, 0, 0);
  seti(s1, S(0, "type", 0), 110); seti(s2, S(0, "type", 0), 111); app(st, s1); app(st, s2);
  set(req, S(0, "streams", 0), st);
  void *resp = 0;
  int r1 = setup(0, dnew(0, 0, 0, 0), &resp), r2 = setup(0, req, &resp);
  printf("setup %d %d calls %d\n", r1, r2, *(int *)dlsym(conn, "calls_setup"));
  return 0;
}
'''


def run(switch, stream=None, pip=False, opt='', sw=None):
    """the host program's output, all of it, the probe log; with stream (bytes): the take mode (opt: its options, see MAIN), and
    the files it left; sw: more switch files {name: text}"""
    tmp = tempfile.TemporaryDirectory()
    d = Path(tmp.name)
    (d / 'sw').mkdir()
    if switch is not None:
        (d / 'sw' / 'alt_screen').write_text(switch)
    if pip:
        (d / 'sw' / 'pip').write_text('')
    for name, text in (sw or {}).items():
        (d / 'sw' / name).write_text(text)
    (d / 'conn.c').write_text(FAKE_CONN)
    (d / 'main.c').write_text(MAIN)
    conn, pin, exe = d / 'libconn_carplay.so', d / 'libcppinch.so', d / 'main'
    cc = ['cc', '-w']
    mac = sys.platform == 'darwin'
    name = '-Wl,-install_name,libconn_carplay.so' if mac else '-Wl,-soname,libconn_carplay.so'
    subprocess.run(cc + ['-shared', '-fPIC', name, '-o', str(conn), str(d / 'conn.c')], check=True)
    flat = ['-Wl,-flat_namespace'] if mac else []
    subprocess.run(cc + ['-shared', '-fPIC'] + flat + ['-o', str(pin), str(ROOT / 'src' / 'pinch.c')], check=True)
    subprocess.run(cc + ['-rdynamic', '-o', str(exe), str(d / 'main.c'), '-ldl'], check=True)
    extra = []
    if stream is not None:
        (d / 'stream.bin').write_bytes(stream)
        extra = ['take', str(d / 'stream.bin'), opt]
    r = subprocess.run([str(exe), str(conn), str(pin), str(d)] + extra, capture_output=True, text=True, timeout=30,
                       env={'DYLD_LIBRARY_PATH' if mac else 'LD_LIBRARY_PATH': str(d), 'PATH': '/usr/bin:/bin'})
    log = (d / 'cppinch.log').read_text() if (d / 'cppinch.log').exists() else ''
    log = re.sub(r'altscreen: \+\d+ ', 'altscreen: ', log)  # the milliseconds since the probe started
    files = {n: (d / n).read_bytes() for n in ('cluster.h264', 'altscreen.key', 'altscreen.raw', 'feed.bin') if (d / n).exists()}
    tmp.cleanup()
    if stream is not None:
        return r.stdout, r.stdout + r.stderr, log, files
    return r.stdout, r.stdout + r.stderr, log


class AltScreenProbe(unittest.TestCase):
    def test_off_passes_everything_through(self):
        out, raw, log = run(None)
        self.assertIn('displays 1 err 0', out, raw)
        self.assertIn('display 0 1440 540 views 0 safe -1 uuid main-uuid', out, raw)
        self.assertIn('ext audioFormats\n', out, raw)
        self.assertIn('setup 0 -6735 calls 2', out, raw)
        self.assertNotIn('altscreen', log)

    def test_second_view_area(self):
        # alt_view2 "<w> <h> <x> <y>": a second view area on the alternate display, for updateViewArea {viewAreaIndex 1}
        out, raw, log = run('408 120 2 1 2\n', sw={'alt_view2': '248 116 158 0\n'})
        self.assertRegex(out, r'display 111 408 120 views 2 safe 408 uuid [0-9a-f-]{36}\n', raw)
        out, raw, log = run('408 120 2 1 2\n', sw={'alt_view2': '0 116 158 0\n'})  # no width: none
        self.assertRegex(out, r'display 111 408 120 views 1 ', raw)

    def test_defaults_add_the_alternate_display(self):
        out, raw, log = run('')
        self.assertIn('displays 2 err 0', out, raw)
        self.assertIn('display 110 1440 540 views 0 safe -1 uuid main-uuid', out, raw)         # the main one, typed
        self.assertRegex(out, r'display 111 640 480 views 1 safe 640 uuid [0-9a-f-]{36}\n')
        self.assertIn('other other', out, raw)                                                  # other properties untouched
        self.assertIn('ext audioFormats\n', out, raw)                                           # extendedFeatures as it was
        self.assertIn('setup 0 -6735 calls 2', out, raw)
        self.assertIn('altscreen: probe on: alternate display 640x480, extendedFeatures 0, main type 1', log)
        self.assertIn('altscreen: displays: main 1440x540, alternate 640x480 added (2 entries)', log)
        self.assertIn('altscreen: property audioFormats -> value', log)
        self.assertIn('altscreen: info: features 0x000000005a7ffff7 sourceVersion 280.33.8 extendedFeatures audioFormats', log)
        self.assertIn('altscreen: SETUP session -> 0', log)
        self.assertIn('altscreen: SETUP streams 110 111 (alternate screen) -> -6735', log)

    def test_second_alternate_display_and_a_strip(self):
        out, raw, log = run('304 44\n', sw={'alt_screen2': '640 480\n'})
        self.assertIn('displays 3 err 0', out, raw)
        self.assertIn('display 111 304 44 ', out, raw)                                         # 44 high: allowed (>= 16)
        self.assertRegex(out, r'display 111 640 480 views 1 safe 640 uuid [0-9a-f-]{35}5\n')  # the second, its own uuid
        self.assertIn('altscreen: displays: main 1440x540, alternate 304x44 added, second alternate 640x480 (alt_screen2) '
                      '(3 entries)', log)
        out, raw, log = run('', sw={'alt_screen2': '640 8\n'})                                # too low: no second one
        self.assertIn('displays 2 err 0', out, raw)

    def test_source_version_for_the_ultra_check(self):
        out, raw, log = run('', sw={'cp_source_version': '950.7.1\n'})
        self.assertIn('altscreen: info: sourceVersion 280.33.8 -> 950.7.1 (cp_source_version: CarPlay Ultra check)', log)
        self.assertIn('sourceVersion 950.7.1 extendedFeatures audioFormats', log)
        self.assertIn('ext audioFormats\n', out, raw)                                           # the rest as it was
        out, raw, log = run('', sw={'cp_source_version': '950;rm\n'})                         # not a version: ignored
        self.assertNotIn('cp_source_version', log)
        self.assertIn('sourceVersion 280.33.8 extendedFeatures', log)

    def test_numbers_set_size_features_and_main_type(self):
        out, raw, log = run('300 200 1 0\n')
        self.assertIn('display 0 1440 540', out, raw)                                           # main left without a type
        self.assertIn('display 111 300 200 views 1 safe 300', out, raw)
        self.assertIn('ext audioFormats altScreen viewAreas\n', out, raw)
        self.assertIn('altScreen and viewAreas added to extendedFeatures', log)

    def test_livi_mode_keeps_the_session_working(self):
        out, raw, log = run('640 480 2 1\n')
        self.assertIn('displays 2 err 0', out, raw)
        self.assertRegex(out, r'display 111 640 480 views 1 safe 640 uuid [0-9a-f-]{36}\n')
        self.assertIn('ext audioFormats\n', out, raw)                                           # extendedFeatures as it was
        self.assertIn('setup 0 -6735 calls 2', out, raw)
        self.assertIn('extendedFeatures 2', log)

    def test_force_hud_black_in_the_display_entry(self):
        # hud_black: the alternate display described dark (1), always (2), for UI and map, from the start (LIVI info.rs)
        out, all_, log = run('640 480 2 1\n', sw={'hud_black': '1'})
        self.assertIn('appearance ui 1 2 map 1 2', out, all_)
        out, raw, log = run('640 480 2 1\n')
        self.assertIn('appearance ui 0 0 map 0 0', out, raw)

    def test_refuse_111_answers_unsupported_without_the_stock_code(self):
        out, raw, log = run('640 480 2 1 1\n')
        self.assertIn('setup 0 -6735 calls 1', out, raw)                                       # the 110 111 SETUP never reaches it
        self.assertIn('stream 111 1', log)
        self.assertIn('altscreen: SETUP streams 110 111 (alternate screen) -> refused (-6735)', log)

    def test_take_111_decrypts_to_plain_h264(self):
        try:
            import test_altscreen_decode as T
        except ImportError:
            from tests import test_altscreen_decode as T
        if not T.ChaCha20Poly1305 or not shutil.which('ffmpeg'):
            self.skipTest('needs cryptography and ffmpeg')
        key = bytes((i * 7 + 1) & 255 for i in range(32))  # the stand-in's PairingSessionDeriveKey
        with tempfile.TemporaryDirectory() as d:
            raw, _, sps, pics = T.stream(d, 30, key=key, gop=10)
        out, all_, log, files = run('640 480 2 1 2 1\n', raw)
        self.assertIn('take 0 port ', out, all_ + log)
        self.assertIn('sent', out, all_)
        self.assertIn('stream 111: key for id 12345 -> 0', log)
        self.assertIn('derive: salt "Control-Salt" (12) info "Control-Read-Encryption-Key" key 32 bytes -> 0', log)
        self.assertEqual(files['altscreen.raw'], raw)                                           # kept as it came
        self.assertEqual(files['altscreen.key'][:32], key)
        h264 = files['cluster.h264']
        self.assertTrue(h264.startswith(b'\x00\x00\x00\x01' + sps), h264[:40].hex())      # the last keyframe's file
        self.assertIn('%d frames decrypted, 0 not, 3 keyframes, 1 configs (h264)' % len(pics), log)
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, 'c.h264')
            open(p, 'wb').write(h264)
            r = subprocess.run(['ffprobe', '-v', 'error', '-count_frames', '-select_streams', 'v:0', '-show_entries',
                                'stream=width,height,nb_read_frames', '-of', 'csv=p=0', p], capture_output=True, text=True)
            self.assertEqual(r.stdout.strip(), '640,480,10')                                    # the last GOP, whole

    def test_take_111_feeds_the_pip_player(self):
        try:
            import test_altscreen_decode as T
        except ImportError:
            from tests import test_altscreen_decode as T
        if not T.ChaCha20Poly1305 or not shutil.which('ffmpeg'):
            self.skipTest('needs cryptography and ffmpeg')
        key = bytes((i * 7 + 1) & 255 for i in range(32))
        with tempfile.TemporaryDirectory() as d:
            raw, _, sps, pics = T.stream(d, 30, key=key, gop=10)
        out, all_, log, files = run('640 480 2 1 2 1\n', raw, pip=True)
        self.assertIn('pip: player connected (feed port', log, log)
        self.assertIn('pip: %d access units fed to the player' % len(pics), log)
        feed = files['feed.bin']
        units, at = [], 0
        while at + 4 <= len(feed):
            n = int.from_bytes(feed[at:at + 4], 'big')
            units.append(feed[at + 4:at + 4 + n])
            at += 4 + n
        self.assertEqual(at, len(feed))
        self.assertEqual(len(units), len(pics))
        self.assertTrue(units[0].startswith(b'\x00\x00\x00\x01' + sps))      # a keyframe unit: SPS / PPS first
        self.assertTrue(all(u.startswith(b'\x00\x00\x00\x01') for u in units))
        self.assertEqual(sum(1 for u in units if u.startswith(b'\x00\x00\x00\x01' + sps)), 3)
        self.assertEqual(b''.join(units[20:]), files['cluster.h264'])         # the last keyframe group, the same bytes

    def _lock_stream(self):
        try:
            import test_altscreen_decode as T
        except ImportError:
            from tests import test_altscreen_decode as T
        if not T.ChaCha20Poly1305 or not shutil.which('ffmpeg'):
            self.skipTest('needs cryptography and ffmpeg')
        key = bytes((i * 7 + 1) & 255 for i in range(32))
        with tempfile.TemporaryDirectory() as d:
            raw, _, sps, pics = T.stream(d, 60, key=key, gop=10)
        return raw, sps, pics

    def test_main_screen_setup_stops_the_player_and_holds_stream_111(self):
        raw, sps, pics = self._lock_stream()
        out, all_, log, files = run('640 480 2 1 2 1 0\n', raw, pip=True, opt='mainmid')
        lines = [l for l in out.splitlines() if l.startswith(('signal', 'stock setup 110', 'main '))]
        # 'mainmid' also has the plain 'main' SETUP right after the take, before the player runs: held without a player
        self.assertEqual(lines[:3], ['stock setup 110 begins', 'stock setup 110 ends', 'main 0'], all_)
        self.assertIn('main-screen lock: SETUP 110, no player, stream 111 held', log)
        self.assertEqual(lines[3:], ['signal 4242 STOP', 'stock setup 110 begins', 'stock setup 110 ends', 'signal 4242 CONT', 'main 0'], all_)
        self.assertIn('main-screen lock: SETUP 110, player 4242 stopped (0), stream 111 held', log)
        m = re.search(r'main-screen lock: SETUP 110 -> 0 after (\d+) ms; player 4242 continued \(0\), (\d+) stream-111 messages passed by', log)
        self.assertTrue(m, log)
        self.assertGreaterEqual(int(m.group(1)), 590)
        skipped = int(m.group(2))
        self.assertGreater(skipped, 0, log)
        self.assertIn('%d frames decrypted, 0 not' % (len(pics) - skipped), log)   # the nonce counter kept in step: no failures after
        feed = files['feed.bin']
        units, at = [], 0
        while at + 4 <= len(feed):
            n = int.from_bytes(feed[at:at + 4], 'big')
            units.append(feed[at + 4:at + 4 + n])
            at += 4 + n
        self.assertLess(len(units), len(pics) - skipped)                           # after the lock the feed waited for a keyframe
        keyunits = [i for i, u in enumerate(units) if u.startswith(b'\x00\x00\x00\x01' + sps)]
        self.assertGreaterEqual(len(keyunits), 2)
        self.assertEqual(len(units) - keyunits[-1], len(pics) % 10 or 10)           # the last group whole, from its keyframe

    def test_main_screen_lock_off_with_no_main_lock(self):
        raw, sps, pics = self._lock_stream()
        out, all_, log, files = run('640 480 2 1 2 1 0\n', raw, pip=True, opt='mainmid', sw={'no_main_lock': ''})
        self.assertNotIn('signal 4242', out, all_)
        self.assertIn('main-screen lock: off (no_main_lock)', log)
        self.assertIn('%d frames decrypted, 0 not' % len(pics), log)

    def test_main_screen_setup_without_stream_111_is_left_alone(self):
        out, all_, log = run('640 480 2 1 1\n')
        self.assertNotIn('main-screen lock', log)

    def test_take_111_without_pip_feeds_nothing(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', b'')
        self.assertNotIn('pip:', log)
        self.assertNotIn('feed.bin', files)

    def test_bad_size_keeps_the_default(self):
        out, raw, log = run('9 9999\n')
        self.assertIn('display 111 640 480', out, raw)


try:
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
except ImportError:
    ChaCha20Poly1305 = None

# the car's opcode-1 body (MINI F54 1703, iPhone iOS 27.2.1, 2026-12-02): a bare AVCDecoderConfigurationRecord, no "avcC" marker
CAR_AVCC = bytes.fromhex('01 64 00 1f ff e1 00 14 27 64 00 1f ac 13 14 50 28 0f 69 b8 08 68 30 36 82 21 19 60 01 00 04 28 ee 3c b0'
                         ' 02 00 00 00')
CAR_SPS, CAR_PPS = CAR_AVCC[8:28], CAR_AVCC[31:35]
UUID = '4c50a7e2-91d3-4f0b-8e6a-2b7d5c19f304'
MAP = 'maps:/car/instrumentcluster/map'
KEY = bytes((i * 7 + 1) & 255 for i in range(32))  # the stand-in's PairingSessionDeriveKey
IDR, P = b'\x65\x88\x84\x00\x10', b'\x41\x9a\x02\x03'


def car_stream(pictures=(IDR, P, P)):
    """stream 111 as the car's iPhone sent it: the bare avcC config, then each picture (one NAL, 4-byte length) encrypted"""
    def header(size, op):
        return struct.pack('<IB', size, op) + bytes(123)
    aead = ChaCha20Poly1305(KEY)
    raw = header(len(CAR_AVCC), 1) + CAR_AVCC
    for k, nal in enumerate(pictures):
        pic = struct.pack('>I', len(nal)) + nal
        h = header(len(pic) + 16, 0)
        raw += h + aead.encrypt(b'\0\0\0\0' + struct.pack('<Q', k), pic, h)
    return raw


@unittest.skipUnless(ChaCha20Poly1305, 'needs cryptography')
class AltScreenShowUI(unittest.TestCase):
    """the seventh number: showUI + forceKeyFrame for the alternate display once streams 111 (taken) and 110 are set up;
    and the bare avcC configuration the car's iPhone sends"""

    def cmds(self, out):
        return [l for l in out.splitlines() if l.startswith('cmd ')]

    def test_car_config_bytes(self):
        self.assertEqual(len(CAR_AVCC), 39)
        self.assertEqual((len(CAR_SPS), CAR_SPS[0], len(CAR_PPS), CAR_PPS[0]), (20, 0x27, 4, 0x28))

    def test_bare_avcc_config_gives_sps_and_pps(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='linger800')
        self.assertIn('3 frames decrypted, 0 not, 1 keyframes, 1 configs (h264)', log, log)
        start = b'\x00\x00\x00\x01'
        self.assertEqual(files['cluster.h264'], start + CAR_SPS + start + CAR_PPS + start + IDR + start + P + start + P)
        self.assertEqual(self.cmds(out), [], out)                                   # no stream 110: nothing asked
        self.assertIn('sends 0 retains 0 releases 0', out, all_)

    def test_showui_and_forcekeyframe_after_110_when_111_is_taken(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='main waitcmd linger300')
        self.assertIn('altscreen: probe on: alternate display 640x480, extendedFeatures 2, main type 1, stream 111 2, keep 1 MB, '
                      'show 1 ' + MAP, log)
        self.assertEqual(self.cmds(out), ['cmd showUI uuid %s url %s session ok main 1' % (UUID, MAP),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID], all_ + log)
        self.assertIn('altscreen: showUI: streams 111 and 110 set up: showUI %s and forceKeyFrame for %s in 0.5 s' % (MAP, UUID), log)
        self.assertIn('altscreen: showUI %s -> 0 (attempt 1)' % MAP, log)
        self.assertIn('altscreen: forceKeyFrame -> 0 (attempt 1)', log)
        self.assertIn('altscreen: showUI completion -> 0, response: {status: 0}', log)
        self.assertIn('altscreen: forceKeyFrame completion -> 0, response: {status: 0}', log)
        self.assertRegex(log, r'altscreen: showUI: new keyframe after \d+ ms \(keyframes 0 -> 1, frames 0 -> \d\)')
        self.assertIn('sends 2 retains 1 releases 1', out, all_ + log)              # the session held only while it ran

    def test_force_hud_black_after_showui(self):
        # "Force HUD black" (hud_black): the alternate display's map and UI asked for the dark appearance, always, after showUI
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='main waitcmd linger800', sw={'hud_black': '1'})
        self.assertEqual(self.cmds(out), ['cmd showUI uuid %s url %s session ok main 1' % (UUID, MAP),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID,
                                          'cmd mapAppearanceUpdate uuid %s url - session ok main 1' % UUID,
                                          'cmd uiAppearanceUpdate uuid %s url - session ok main 1' % UUID], all_ + log)
        self.assertEqual(out.count('param appearanceMode 1'), 2, out)
        self.assertEqual(out.count('param appearanceSetting 2'), 2, out)
        self.assertIn('altscreen: black: mapAppearanceUpdate @alt appearanceMode=1 appearanceSetting=2 -> 0', log)

    def test_showui_when_110_came_before_111(self):
        out, all_, log, files = run('640 480 2 1 2 1 1\n', car_stream(), opt='mainfirst waitcmd linger300')
        self.assertEqual(self.cmds(out), ['cmd showUI uuid %s url %s session ok main 1' % (UUID, MAP),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID], all_ + log)
        self.assertIn('sends 2 retains 1 releases 1', out, all_ + log)

    def test_show_0_sends_nothing(self):
        out, all_, log, files = run('640 480 2 1 2 1 0\n', car_stream(), opt='main linger1200')
        self.assertIn('show 0', log)
        self.assertEqual(self.cmds(out), [], out)
        self.assertNotIn('showUI', log)
        self.assertIn('sends 0 retains 0 releases 0', out, all_)

    def test_a_failed_send_is_tried_again(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='main fail1 waitcmd4 linger300')
        self.assertIn('altscreen: showUI %s -> -6709 (attempt 1)' % MAP, log, log)
        self.assertIn('altscreen: forceKeyFrame -> 0 (attempt 1)', log)
        self.assertIn('altscreen: showUI %s -> 0 (attempt 2)' % MAP, log)
        self.assertIn('altscreen: forceKeyFrame -> 0 (attempt 2)', log)
        self.assertRegex(log, r'showUI: new keyframe after \d+ ms')
        self.assertIn('sends 4 retains 1 releases 1', out, all_ + log)

    def test_not_ready_sends_are_not_counted_as_tries(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='main fail5 waitcmd8 linger300')
        for n in (1, 2, 3):                                                      # the session not started yet: -6709
            self.assertIn('altscreen: showUI %s -> -6709 (attempt %d)' % (MAP, n), log, log)
        self.assertIn('altscreen: showUI %s -> 0 (attempt 4)' % MAP, log)
        self.assertIn('altscreen: forceKeyFrame -> 0 (attempt 4)', log)
        self.assertRegex(log, r'showUI: new keyframe after \d+ ms')
        self.assertNotIn('given up', log)
        self.assertIn('sends 8 retains 1 releases 1', out, all_ + log)

    def test_no_new_keyframe_three_tries(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', b'', opt='main linger10000')
        self.assertEqual(self.cmds(out), ['cmd showUI uuid %s url %s session ok main 1' % (UUID, MAP),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID] * 3, all_ + log)
        self.assertEqual(log.count('showUI: no new keyframe within 3 s (keyframes 0, frames 0 -> 0)'), 3, log)
        self.assertIn('altscreen: showUI: given up after 3 tries', log)
        self.assertIn('sends 6 retains 1 releases 1', out, all_ + log)

    def test_teardown_stops_it(self):
        out, all_, log, files = run('640 480 2 1 2 1\n', car_stream(), opt='main teardown linger800')
        self.assertIn('teardown 1', out, all_)
        self.assertEqual(self.cmds(out), [], out)
        self.assertIn('altscreen: showUI: torn down: stopped', log, log)
        self.assertIn('sends 0 retains 1 releases 1', out, all_ + log)

    def test_show_2_puts_initial_url_in_the_display_and_takes_the_url_file(self):
        url = 'maps:/car/instrumentcluster'
        out, raw, log = run('640 480 2 1 2 1 2\n', sw={'alt_screen_url': '  %s\nrest\n' % url})
        self.assertRegex(out, r'display 111 640 480 views 1 safe 640 uuid [0-9a-f-]{36}\nphysical 81 60\ninitialURL %s\n' % url)
        self.assertEqual(out.count('initialURL'), 1, out)                          # the main display has none
        self.assertIn('show 2 ' + url, log)
        out, all_, log, files = run('640 480 2 1 2 1 2\n', car_stream(), opt='main waitcmd linger300',
                                    sw={'alt_screen_url': url})
        self.assertEqual(self.cmds(out)[0], 'cmd showUI uuid %s url %s session ok main 1' % (UUID, url), all_ + log)

    def test_live_url_sends_showui_again_on_a_change(self):
        new = 'maps:/car/instrumentcluster/instructioncard?showETA=yes&maneuverLayout='
        out, all_, log, files = run('640 480 2 1 2 1 1\n', car_stream(), opt='main waitcmd urlswap linger3600',
                                    sw={'alt_screen_url_live': ''})
        self.assertIn(', URL live', log, log)
        self.assertIn('altscreen: showUI: watching alt_screen_url (every second)', log, log)
        self.assertIn('altscreen: showUI: alt_screen_url changed: ' + new, log, log)
        self.assertEqual(self.cmds(out), ['cmd showUI uuid %s url %s session ok main 1' % (UUID, MAP),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID,
                                          'cmd showUI uuid %s url %s session ok main 1' % (UUID, new),
                                          'cmd forceKeyFrame uuid %s url - session ok main 1' % UUID], all_ + log)
        self.assertRegex(log, r'showUI %s: \+2 s: \d+ frames \(\d+ keyframes\), \d+ bytes a second' % re.escape(new))

    def test_rotation_zooms_the_main_map(self):
        # "Enable rotation as zoom" (knob_zoom): knob steps become changeMapZoomLevel for the MAIN display (its uuid from the stock
        # displays property), one every 50 ms from the zoom thread; the rotation is not passed on. Without alt_screen: the probe is
        # not needed for it
        out, all_, log, files = run(None, car_stream(), opt='main knob3 linger1500', sw={'knob_zoom': '1'})
        self.assertEqual(out.count('knob +1 -> 1'), 3, all_ + log)
        zooms = [l for l in out.splitlines() if l.startswith('cmd changeMapZoomLevel')]
        self.assertEqual(zooms, ['cmd changeMapZoomLevel uuid main-uuid url - session ok main 1'] * 4, all_ + log)
        self.assertEqual(re.findall(r'zoom direction (\d)', out), ['0', '0', '0', '1'], out)
        self.assertIn('zoom: main display uuid main-uuid', log)
        self.assertIn('zoom: changeMapZoomLevel in for main-uuid -> 0 (1)', log)
        self.assertIn('retains 1 releases 0', out)  # the session held by the zoom thread (no TEARDOWN here)

    def test_commands_by_hand(self):
        # cp_cmds: each line of /dev/shmem/cppinch.cmd is a command, @main / @alt the displays' uuids, numbers and booleans typed
        out, all_, log, files = run(None, car_stream(), opt='main cmdfile linger1800', sw={'cp_cmds': '1'})
        cmds = [l for l in out.splitlines() if l.startswith('cmd ')]
        self.assertEqual(cmds, ['cmd mapAppearanceUpdate uuid main-uuid url - session ok main 1',
                                'cmd updateViewArea uuid %s url - session ok main 1' % UUID,
                                'cmd setLimitedUI uuid - url - session ok main 1',
                                'cmd setNightMode uuid - url - session ok main 1'], all_ + log)
        self.assertIn('param appearanceMode 1', out)
        self.assertIn('param appearanceSetting 2', out)
        self.assertIn('param viewAreaIndex 1', out)
        self.assertIn('param limitedUI 1', out)  # a boolean (the stand-in has no CF booleans: 1 / 0)
        self.assertIn('cmd: updateViewArea @alt viewAreaIndex=1 -> 0', log)
        self.assertNotIn('cppinch.cmd', [f.name for f in files] if files and hasattr(files[0], 'name') else files)  # removed

    def test_rotation_by_pinch_sends_no_command(self):
        # zoom_pinch (tester option): the old two-finger pinch path, no changeMapZoomLevel; without knob_zoom nothing is taken
        for sw in ({'knob_zoom': '1', 'zoom_pinch': '1'}, {}):
            out, all_, log, files = run(None, car_stream(), opt='main knob2 linger800', sw=sw)
            self.assertNotIn('changeMapZoomLevel', out, sw)
            self.assertNotIn('zoom: changeMapZoomLevel ready', log, sw)

    def test_without_live_the_url_file_is_read_once(self):
        out, all_, log, files = run('640 480 2 1 2 1 1\n', car_stream(), opt='main waitcmd urlswap linger1500')
        self.assertNotIn('watching', log)
        self.assertEqual(len(self.cmds(out)), 2, out)
        self.assertIn('sends 2 retains 1 releases 1', out, all_ + log)

    def test_dpi_eighth_number(self):
        out, raw, log = run('640 480 2 1 2 1 1 100\n')
        self.assertIn('physical 162 121', out, raw)                                  # 640 / 100 in x 25.4
        self.assertIn(', 100 dpi', log)
        out, raw, log = run('640 480 2 1 2\n')
        self.assertIn('physical 81 60', out, raw)                                    # the default 200
        self.assertIn(', 200 dpi', log)

    def test_default_display_has_no_initial_url(self):
        out, raw, log = run('640 480 2 1 2\n')
        self.assertNotIn('initialURL', out)
        self.assertIn('show 1 ' + MAP, log)


if __name__ == '__main__':
    unittest.main()
