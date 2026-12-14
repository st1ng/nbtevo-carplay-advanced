"""libcppinch.so's corner masks (src/altscreen.h, test switch corner_mask) against the stand-in libconn_carplay.so of test_altscreen.py.

The stand-in gets booleans and CFData. The host program asks for "displays", then sets up the session and stream 110 with a
topLeftCornerMask in the stream's request entry (as the iPhone sends it to a receiver that announces cornerMasks); the probe keeps
it in /dev/shmem/corner_mask.png."""
import struct, subprocess, sys, tempfile, unittest, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_altscreen import FAKE_CONN, MAIN, ROOT  # noqa: E402

EXTRA = r'''
enum { T_BOOL = 11, T_DATA = 12 };
static obj btrue = { T_BOOL, 0, 1 }, bfalse = { T_BOOL, 0, 0 };
void *kCFLBooleanTrue = &btrue, *kCFLBooleanFalse = &bfalse;
unsigned CFBooleanGetTypeID(void) { return T_BOOL; }
int CFBooleanGetValue(const void *b) { return (int)((const obj *)b)->v; }
unsigned CFDataGetTypeID(void) { return T_DATA; }
void *CFDataCreateMutable(void *al, long c) { return mk(T_DATA); }
void CFDataAppendBytes(void *d, const unsigned char *p, long n) {
  obj *o = d; o->s = realloc(o->s, o->v + n); memcpy(o->s + o->v, p, n); o->v += n; }
long CFDataGetLength(const void *d) { return (long)((const obj *)d)->v; }
const unsigned char *CFDataGetBytePtr(const void *d) { return (const unsigned char *)((const obj *)d)->s; }
'''

SETUP_OLD = 'printf("stock setup 110 ends\\n"); fflush(stdout); main_done = 1; }\n  return 0; }'
SETUP_NEW = r'''printf("stock setup 110 ends\n"); fflush(stdout); main_done = 1;
    obj *a = CFArrayCreateMutable(0, 0, 0), *e = CFDictionaryCreateMutable(0, 0, 0, 0), *r = CFDictionaryCreateMutable(0, 0, 0, 0);
    CFDictionarySetInt64(e, S("type"), 110); CFDictionarySetInt64(e, S("dataPort"), 7000); CFArrayAppendValue(a, e);
    CFDictionarySetValue(r, S("streams"), a); *resp = r; }
  return 0; }'''

HOST = MAIN[:MAIN.index('int main(int argc')] + r'''
typedef struct { int t; char *s; long long v; int n; void *k[32]; void *x[32]; } obj;
static obj *get(const obj *d, const char *k) {
  for (int i = 0; d && i < d->n; i++) if (!strcmp(((obj *)d->k[i])->s, k)) return d->x[i];
  return 0; }
int main(int argc, char **argv) {
  snprintf(dir, sizeof dir, "%s", argv[3]);
  void *pin = dlopen(argv[2], RTLD_NOW | RTLD_GLOBAL), *conn = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
  if (!pin || !conn) { printf("dlopen %s\n", dlerror()); return 1; }
  void *(*S_)(void *, const char *, unsigned) = dlsym(conn, "CFStringCreateWithCString");
  prop_fn prop = dlsym(pin, "AirPlayReceiverSessionPlatformCopyProperty");
  setup_fn setup = dlsym(pin, "AirPlayReceiverSessionSetup");
  void *(*dnew)(void *, long, const void *, const void *) = dlsym(conn, "CFDictionaryCreateMutable");
  void *(*anew)(void *, long, const void *) = dlsym(conn, "CFArrayCreateMutable");
  void *(*data)(void *, long) = dlsym(conn, "CFDataCreateMutable");
  void (*dapp)(void *, const unsigned char *, long) = dlsym(conn, "CFDataAppendBytes");
  void (*app)(void *, const void *) = dlsym(conn, "CFArrayAppendValue");
  void (*set)(void *, const void *, const void *) = dlsym(conn, "CFDictionarySetValue");
  int (*seti)(void *, const void *, long long) = dlsym(conn, "CFDictionarySetInt64");
  int err = 0;
  obj *ds = prop(0, 0, S_(0, "displays", 0), 0, &err);
  for (int i = 0; ds && i < ds->n; i++) {
    obj *c = get(ds->x[i], "cornerMasks");
    printf("display %d cornerMasks %s\n", i, c ? (c->v ? "true" : "false") : "absent");
    obj *va = get(ds->x[i], "viewAreas"), *iv = get(ds->x[i], "initialViewArea");
    for (int j = 0; i == 0 && va && j < va->n; j++) {
      obj *v = va->x[j], *sa = get(v, "safeArea");
      printf("main view %d: %lldx%lld at %lld,%lld safe %lldx%lld at %lld,%lld initial %lld\n", j, get(v, "widthPixels")->v,
             get(v, "heightPixels")->v, get(v, "originXPixels")->v, get(v, "originYPixels")->v, get(sa, "widthPixels")->v,
             get(sa, "heightPixels")->v, get(sa, "originXPixels")->v, get(sa, "originYPixels")->v, iv ? iv->v : -1);
    }
  }
  info_fn info = dlsym(pin, "AirPlayCopyServerInfo");
  obj *in = info(0, 0, 0, &err), *x = get(in, "extendedFeatures");
  printf("ext");
  for (int j = 0; x && j < x->n; j++) printf(" %s", ((obj *)x->x[j])->s);
  printf("\n");
  void *resp = 0;
  printf("session %d\n", setup(0, dnew(0, 0, 0, 0), &resp));
  void *req = dnew(0, 0, 0, 0), *st = anew(0, 0, 0), *s1 = dnew(0, 0, 0, 0);
  seti(s1, S_(0, "type", 0), 110); app(st, s1); set(req, S_(0, "streams", 0), st);
  if (argc > 4) { /* the mask: argv[4]'s bytes */
    FILE *f = fopen(argv[4], "rb"); unsigned char b[65536]; long n = fread(b, 1, sizeof b, f); fclose(f);
    void *m = data(0, 0); dapp(m, b, n); set(s1, S_(0, "topLeftCornerMask", 0), m);
  }
  resp = 0;
  int r = setup(0, req, &resp);
  obj *ss = get(resp, "streams");
  printf("main %d streams %d port %lld\n", r, ss ? ss->n : -1, ss ? ((obj *)get(ss->x[0], "dataPort"))->v : -1);
  obj *ms[2] = { ss ? get(ss->x[0], "topLeftCornerMask") : 0, get(resp, "topLeftCornerMask") };
  for (int i = 0; i < 2; i++) if (ms[i]) {
    char p[600]; snprintf(p, sizeof p, "%s/sent_%s.png", dir, i ? "top" : "entry");
    FILE *f = fopen(p, "wb"); fwrite(ms[i]->s, 1, ms[i]->v, f); fclose(f);
  }
  return 0;
}
'''


def run(sw, mask=None):
    """the host program's output, the log, /dev/shmem/corner_mask.png (or None), and the masks in the SETUP answer
    {'entry'|'top': bytes}; sw: switch files {name: text|bytes};
    mask: the bytes the "iPhone" sends in its stream-110 SETUP request"""
    with tempfile.TemporaryDirectory() as t:
        d = Path(t)
        (d / 'sw').mkdir()
        for name, v in sw.items():
            (d / 'sw' / name).write_bytes(v if isinstance(v, bytes) else v.encode())
        assert SETUP_OLD in FAKE_CONN, 'test_altscreen.py FAKE_CONN changed: update SETUP_OLD'
        (d / 'conn.c').write_text(FAKE_CONN.replace(SETUP_OLD, SETUP_NEW) + EXTRA)
        (d / 'main.c').write_text(HOST)
        conn, pin, exe = d / 'libconn_carplay.so', d / 'libcppinch.so', d / 'main'
        cc = ['cc', '-w']
        mac = sys.platform == 'darwin'
        name = '-Wl,-install_name,libconn_carplay.so' if mac else '-Wl,-soname,libconn_carplay.so'
        subprocess.run(cc + ['-shared', '-fPIC', name, '-o', str(conn), str(d / 'conn.c')], check=True)
        flat = ['-Wl,-flat_namespace'] if mac else []
        subprocess.run(cc + ['-shared', '-fPIC'] + flat + ['-o', str(pin), str(ROOT / 'src' / 'pinch.c')], check=True)
        subprocess.run(cc + ['-rdynamic', '-o', str(exe), str(d / 'main.c'), '-ldl'], check=True)
        extra = []
        if mask is not None:
            (d / 'mask.bin').write_bytes(mask)
            extra = [str(d / 'mask.bin')]
        r = subprocess.run([str(exe), str(conn), str(pin), str(d)] + extra, capture_output=True, text=True, timeout=30,
                           env={'DYLD_LIBRARY_PATH' if mac else 'LD_LIBRARY_PATH': str(d), 'PATH': '/usr/bin:/bin'})
        log = (d / 'cppinch.log').read_text() if (d / 'cppinch.log').exists() else ''
        kept = (d / 'corner_mask.png').read_bytes() if (d / 'corner_mask.png').exists() else None
        sent = {n: (d / f'sent_{n}.png').read_bytes() for n in ('entry', 'top') if (d / f'sent_{n}.png').exists()}
        return r.stdout + r.stderr, log, kept, sent


def decode(png):
    """(width, height, rows) of an 8-bit grayscale PNG; checks every chunk's CRC"""
    assert png[:8] == b'\x89PNG\r\n\x1a\n'
    p, idat = 8, b''
    while p < len(png):
        n, = struct.unpack('>I', png[p:p + 4])
        t = png[p + 4:p + 8]
        assert zlib.crc32(png[p + 4:p + 8 + n]) == struct.unpack('>I', png[p + 8 + n:p + 12 + n])[0], t
        if t == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', png[p + 8:p + 18])
            assert (bd, ct) == (8, 0)
        if t == b'IDAT':
            idat += png[p + 8:p + 8 + n]
        p += 12 + n
    raw = zlib.decompress(idat)
    rows = []
    for y in range(h):
        assert raw[y * (w + 1)] == 0  # filter none
        rows.append(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
    return w, h, rows


class CornerMask(unittest.TestCase):
    MASK = (ROOT / 'src' / 'menu_icon.png').read_bytes()  # any PNG

    def test_off_leaves_everything(self):
        out, log, kept, sent = run({}, self.MASK)
        self.assertIn('display 0 cornerMasks absent', out)
        self.assertIn('main 0 streams 1 port 7000', out)
        self.assertIsNone(kept)
        self.assertEqual(sent, {})
        self.assertNotIn('corner:', log)

    def test_announced_and_the_iphones_mask_kept(self):
        out, log, kept, sent = run({'corner_mask': ''}, self.MASK)
        self.assertIn('display 0 cornerMasks true', out)
        self.assertIn('main 0', out)
        self.assertEqual(kept, self.MASK)
        self.assertEqual(sent, {})  # receive only: nothing of ours in the answer
        self.assertIn(f'corner: SETUP request: topLeftCornerMask in stream 110, {len(self.MASK)} bytes (PNG), written', log)

    def test_no_mask_sent(self):
        out, log, kept, sent = run({'corner_mask': ''})
        self.assertIn('display 0 cornerMasks true', out)
        self.assertIsNone(kept)
        self.assertNotIn('SETUP request: topLeftCornerMask', log)

    def test_both_ways_generated_mask_in_the_stream_entry(self):
        out, log, kept, sent = run({'corner_mask': '40\n'}, self.MASK)
        self.assertIn('display 0 cornerMasks true', out)
        self.assertIn('main 0 streams 1 port 7000', out)
        self.assertEqual(kept, self.MASK)
        self.assertEqual(set(sent), {'entry'})
        w, h, rows = decode(sent['entry'])
        self.assertEqual((w, h), (40, 40))
        self.assertEqual(rows[0][0], 0)       # the screen's corner: cut away
        self.assertEqual(rows[-1][-1], 255)   # the inner end: shown
        self.assertEqual(rows[0][-1], 255)    # along the top edge, at the radius
        self.assertEqual(rows[-1][0], 255)    # along the left edge
        for y in range(h):                    # symmetric about the diagonal, never darker towards the inside
            for x in range(w):
                self.assertEqual(rows[y][x], rows[x][y])
                if x:
                    self.assertGreaterEqual(rows[y][x], rows[y][x - 1])
        self.assertIn('corner: also sending ours: generated', log)
        self.assertIn('corner: SETUP 110: topLeftCornerMask', log)

    def test_send_where_top_level_and_both(self):
        out, log, kept, sent = run({'corner_mask': '24 1\n'})
        self.assertEqual(set(sent), {'top'})
        self.assertEqual(decode(sent['top'])[:2], (24, 24))
        out, log, kept, sent = run({'corner_mask': '24 2\n'})
        self.assertEqual(sent['top'], sent['entry'])

    def test_send_png_file_as_it_is(self):
        out, log, kept, sent = run({'corner_mask': '40\n', 'corner_mask.png': self.MASK})
        self.assertEqual(sent['entry'], self.MASK)
        self.assertIn('corner_mask.png', log)

    def test_radius_out_of_range_receives_only(self):
        out, log, kept, sent = run({'corner_mask': '4\n'}, self.MASK)
        self.assertIn('display 0 cornerMasks true', out)
        self.assertEqual(kept, self.MASK)
        self.assertEqual(sent, {})

    def test_with_the_probe_on_too(self):
        out, log, kept, sent = run({'corner_mask': '', 'alt_screen': '640 480\n'}, self.MASK)
        self.assertIn('display 0 cornerMasks true', out)
        self.assertIn('display 1 cornerMasks absent', out)  # the probe's alternate display (extendedFeatures 0)
        self.assertEqual(kept, self.MASK)
        out, log, kept, sent = run({'corner_mask': '40\n', 'alt_screen': '640 480\n'})
        self.assertEqual(decode(sent['entry'])[:2], (40, 40))



class MainView(unittest.TestCase):
    """switch main_view: the main display (1440 x 540 in the stand-in) gets one view area with a safe area inset from the corners"""

    def test_off(self):
        out, log, kept, sent = run({})
        self.assertNotIn('main view', out)
        self.assertIn('ext audioFormats\n', out)

    def test_left_right(self):
        out, log, kept, sent = run({'main_view': '40 40\n'})
        self.assertIn('main view 0: 1440x540 at 0,0 safe 1360x540 at 40,0 initial 0', out)
        self.assertNotIn('main view 1', out)
        self.assertIn('display 0 cornerMasks absent', out)
        self.assertIn('ext audioFormats\n', out)  # extendedFeatures as they were
        self.assertIn('view: main display 1440x540: view area 1440x540 at 0,0, safe area 1360x540 at 40,0', log)

    def test_all_four_and_extended_features(self):
        out, log, kept, sent = run({'main_view': '30 50 10 20 1\n'})
        self.assertIn('main view 0: 1440x540 at 0,0 safe 1360x510 at 30,10 initial 0', out)
        self.assertIn('ext audioFormats viewAreas\n', out)

    def test_too_big_insets_leave_it(self):
        out, log, kept, sent = run({'main_view': '500 40\n'})
        self.assertNotIn('main view', out)
        self.assertIn('do not fit', log)

    def test_with_corner_masks_and_the_probe(self):
        out, log, kept, sent = run({'main_view': '40 40\n', 'corner_mask': '', 'alt_screen': '640 480\n'}, CornerMask.MASK)
        self.assertIn('display 0 cornerMasks true', out)
        self.assertIn('main view 0: 1440x540 at 0,0 safe 1360x540 at 40,0 initial 0', out)
        self.assertIn('display 1 cornerMasks absent', out)  # the probe's alternate display after it
        self.assertEqual(kept, CornerMask.MASK)


if __name__ == '__main__':
    unittest.main()
