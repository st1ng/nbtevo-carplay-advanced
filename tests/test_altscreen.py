"""libcppinch.so's CarPlay alternate-screen probe (src/altscreen.h, test switch alt_screen) against a stand-in libconn_carplay.so.

The stand-in has a small CFLite of its own (strings, 64-bit numbers, arrays, dictionaries; nothing is freed) and the three originals:
the session's "displays" property (one display, as the stock receiver), /info (with extendedFeatures) and SETUP (records the call).
A host program loads pinch.c's library first (as LD_PRELOAD puts it), redirects the switch folder and /dev/shmem to a temporary
folder, calls the hooks and prints what came back."""
import re, subprocess, sys, tempfile, unittest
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
void CFRelease(const void *o) {}
int calls_prop, calls_info, calls_setup;
static void *S(const char *s) { return CFStringCreateWithCString(0, s, 0); }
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
int AirPlayReceiverSessionSetup(void *s, void *req, void **resp) { calls_setup++; return calls_setup == 2 ? -6735 : 0; }
'''

MAIN = r'''
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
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
  int fm = 0;  /* QNX flags as pinch.c passes them: 0x109 = O_WRONLY|O_CREAT|O_APPEND there */
  if (fl == 0x109) fm = O_WRONLY | O_CREAT | O_APPEND; else fm = fl;
  return real(p, fm, mode);
}
typedef void *(*prop_fn)(void *, unsigned, void *, void *, int *);
typedef void *(*info_fn)(void *, void *, void *, int *);
typedef int (*setup_fn)(void *, void *, void **);
int main(int argc, char **argv) {
  snprintf(dir, sizeof dir, "%s", argv[3]);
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


def run(switch):
    tmp = tempfile.TemporaryDirectory()
    d = Path(tmp.name)
    (d / 'sw').mkdir()
    if switch is not None:
        (d / 'sw' / 'alt_screen').write_text(switch)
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
    r = subprocess.run([str(exe), str(conn), str(pin), str(d)], capture_output=True, text=True, timeout=30,
                       env={'DYLD_LIBRARY_PATH' if mac else 'LD_LIBRARY_PATH': str(d), 'PATH': '/usr/bin:/bin'})
    log = (d / 'cppinch.log').read_text() if (d / 'cppinch.log').exists() else ''
    log = re.sub(r'altscreen: \+\d+ ', 'altscreen: ', log)  # the milliseconds since the probe started
    tmp.cleanup()
    return r.stdout, r.stdout + r.stderr, log


class AltScreenProbe(unittest.TestCase):
    def test_off_passes_everything_through(self):
        out, raw, log = run(None)
        self.assertIn('displays 1 err 0', out, raw)
        self.assertIn('display 0 1440 540 views 0 safe -1 uuid main-uuid', out, raw)
        self.assertIn('ext audioFormats\n', out, raw)
        self.assertIn('setup 0 -6735 calls 2', out, raw)
        self.assertNotIn('altscreen', log)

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

    def test_refuse_111_answers_unsupported_without_the_stock_code(self):
        out, raw, log = run('640 480 2 1 1\n')
        self.assertIn('setup 0 -6735 calls 1', out, raw)                                       # the 110 111 SETUP never reaches it
        self.assertIn('stream 111 1', log)
        self.assertIn('altscreen: SETUP streams 110 111 (alternate screen) -> refused (-6735)', log)

    def test_bad_size_keeps_the_default(self):
        out, raw, log = run('9 9999\n')
        self.assertIn('display 111 640 480', out, raw)


if __name__ == '__main__':
    unittest.main()
