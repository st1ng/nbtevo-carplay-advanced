"""librghook-chs.so's clusterhud client (src/rgchs.c and src/rgchsdraw.cpp, rghook.c built with RGHOOK_CHS), built for the Mac.

The clusterhud client library is compiled in from a clusterhud checkout, as build.sh does it for the head unit: CLUSTERHUD_SRC (default
../clusterhud, which in the main checkout is the sibling directory). Without one these tests are skipped.

1. The mapping (rgchs_map): rg_view snapshots in, struct chs_guidance out: a left turn, a roundabout exit 3, arrival, lanes, rerouting,
   no route, units and the distance text, junction angles.
2. The texts and effects as 1.5.x worded and timed them (rgchs_text, rgchs_split_dist, rgchs_effects).
3. The pictures (rgd_picture): the same polygons as 1.5.x's own path (hudshapes.h shapeOf -> applyFill / allTone -> addLanes ->
   mergePieces -> toMiniPoly / toWidePoly / the 6WA box) for the three boxes 1.5.x knew; the area's limits (points, polygons, convex
   only, no filled polygons, no room) respected up front; tones and the effect colour.
4. End to end: iAP2 route-guidance messages through the real rghook.c, the worker thread, the client library and clusterhud's own host
   service with the null back end; its log ($CHS_SHM_DIR/clusterhud-null.log) shows the drawings (a MOST-like family: MINI HUD) or the
   guidance data only (a SOME/IP family: G30 High); the menu's fill and blink switches as further drawings; removal at the end. A
   service that is not there ends the worker quietly after 10 s.
"""
import re
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHS = Path(os.environ.get('CLUSTERHUD_SRC') or ROOT.parent / 'clusterhud').resolve()
HAVE = all((CHS / p).exists() for p in ('include/clusterhud.h', 'src/client/clusterhud_client.c', 'src/maneuver/maneuver.c'))
CFLAGS = ['-std=gnu99', '-w', '-DCHS_HOST', '-DRGHOOK_CHS', '-I', str(ROOT / 'src'), '-I', str(CHS / 'include'),
          '-I', str(CHS / 'src/proto'), '-I', str(CHS / 'src/port')]

# stand-ins for what rghook.c provides, and a text interface: "key value" lines of an rg_view in, the chs_guidance out
MAP_HARNESS = r'''
#include "chs_port.h"
#include "clusterhud.h"
#include "rgview.h"
int rgchs_map(const struct rg_view *v, int have, struct chs_guidance *g);
int rg_view_get(struct rg_view *v) { memset(v, 0, sizeof *v); return 0; }
int rg_file_write(const char *p, const char *t) { return 0; }
void rg_file_unlink(const char *p) {}
void rg_log_line(const char *s) {}
int rg_lower_priority(int m) { return -1; }
int rg_debug_log(void) { return 0; }
int rg_file_read(const char *p, char *b, unsigned cap) { return -1; }
void rgchs_text(char *d, unsigned cap, const char *s, int dist, unsigned max, int comma, int roman);
void rgchs_split_dist(const char *dist_s, unsigned dist, unsigned units, char *num, char *unit);
void rgchs_effects(unsigned type, unsigned dist, unsigned step, unsigned cap, int fill, int blink, unsigned *level, int *zone_in);
int main(int argc, char **argv) {
  if (argc > 1 && !strcmp(argv[1], "text")) {      /* text <dist> <max> <comma> <roman> <cap> <s>: [result] */
    char d[256]; rgchs_text(d, (unsigned)atoi(argv[6]), argv[7], atoi(argv[2]), (unsigned)atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
    printf("[%s]\n", d); return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "split")) {     /* split <dist_s> <dist> <units>: [num] [unit] */
    char n[9], u[8]; rgchs_split_dist(argv[2], (unsigned)atoi(argv[3]), (unsigned)atoi(argv[4]), n, u); printf("[%s] [%s]\n", n, u); return 0;
  }
  if (argc > 1 && !strcmp(argv[1], "fx")) {        /* fx <type> <dist> <step> <cap> <fill> <blink>: level zone */
    unsigned l; int z; rgchs_effects((unsigned)atoi(argv[2]), (unsigned)atoi(argv[3]), (unsigned)atoi(argv[4]), (unsigned)atoi(argv[5]),
                                     atoi(argv[6]), atoi(argv[7]), &l, &z);
    printf("%u %d\n", l, z); return 0;
  }
  struct rg_view v; struct chs_guidance g; char line[512]; int have = 1;
  memset(&v, 0, sizeof v);
  while (fgets(line, sizeof line, stdin)) {
    char k[32], s[400]; int n = 0; s[0] = 0;
    if (sscanf(line, "%31s %n", k, &n) < 1) continue;
    strncpy(s, line + n, sizeof s - 1); s[strcspn(s, "\n")] = 0;
    if (!strcmp(k, "have")) have = atoi(s);
    else if (!strcmp(k, "rs")) v.rs = atoi(s);
    else if (!strcmp(k, "active")) v.active = atoi(s);
    else if (!strcmp(k, "known")) v.known = atoi(s);
    else if (!strcmp(k, "index")) v.index = atoi(s);
    else if (!strcmp(k, "type")) v.type = atoi(s);
    else if (!strcmp(k, "side")) v.side = atoi(s);
    else if (!strcmp(k, "angle")) v.angle = atoi(s);
    else if (!strcmp(k, "dist")) v.dist = atoi(s);
    else if (!strcmp(k, "units")) v.units = atoi(s);
    else if (!strcmp(k, "dist_s")) strcpy(v.dist_s, s);
    else if (!strcmp(k, "road")) strcpy(v.road, s);
    else if (!strcmp(k, "roadfb")) v.roadfb = atoi(s);
    else if (!strcmp(k, "exitno")) strcpy(v.exitno, s);
    else if (!strcmp(k, "curroad")) strcpy(v.curroad, s);
    else if (!strcmp(k, "jtype")) v.jtype = atoi(s);
    else if (!strcmp(k, "step_m")) v.step_m = atoi(s);
    else if (!strcmp(k, "rem")) v.rem = atoi(s);
    else if (!strcmp(k, "ang")) { char *p = s; while (*p && v.nang < 8) { v.ang[v.nang++] = (int)strtol(p, &p, 10); if (*p == ',') p++; } }
    else if (!strcmp(k, "lane")) {  /* status/hl/a,b */
      struct rg_lane *L = &v.lanes[v.nl++]; char *p = s; L->status = (unsigned)strtol(p, &p, 10); p++;
      L->hl = (int)strtol(p, &p, 10); p++;
      while (*p && L->na < 4) { L->ang[L->na++] = (int)strtol(p, &p, 10); if (*p == ',') p++; }
    }
  }
  int st = rgchs_map(&v, have, &g);
  printf("ret %d\nstate %u\nsource %u\nside %u\nmaneuver %u\ndirection %u\nsharpness %u\nangle %d\nexit_number %u\njunction %u\n"
         "raw_type %u\nn_angles %u\nn_lanes %u\ndistance_m %u\nstep_m %u\ndest_m %u\nindex %u\ndist_unit %u\ndist_text %s\nroad %s\n"
         "now_road %s\n", st, g.state, g.source, g.side, g.maneuver, g.direction, g.sharpness, g.angle, g.exit_number, g.junction,
         g.raw_type, g.n_angles, g.n_lanes, g.distance_m, g.step_m, g.dest_m, g.index, g.dist_unit, g.dist_text, g.road, g.now_road);
  printf("angles"); for (int i = 0; i < g.n_angles; i++) printf(" %d", g.angles[i]); printf("\n");
  for (int i = 0; i < g.n_lanes; i++) printf("lane%d %04x %04x\n", i, g.lanes[i].shapes, g.lanes[i].take);
  return 0;
}
'''

# the real rghook.c with its read()/write() hooks renamed (as tests/test_rgkombi.py); stdin: "msg <id hex> <payload hex>", "sleep <ms>"
E2E_HARNESS = r'''
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
extern int open(const char *, int, ...); extern int close(int); extern long write(int, const void *, unsigned long);
extern long read(int, void *, unsigned long); extern int unlink(const char *);
extern long strtol(const char *, char **, int); extern char *fgets(char *, int, void *);
#ifdef __APPLE__
extern void *__stdinp, *__stdoutp;
#define H_IN __stdinp
#define H_OUT __stdoutp
#else
extern void *stdin, *stdout;
#define H_IN stdin
#define H_OUT stdout
#endif
extern int strncmp(const char *, const char *, unsigned long);
extern int fflush(void *); extern int printf(const char *, ...); extern void exit(int);
#ifdef __APPLE__
#define HOST_WCT 0x601
#else
#define HOST_WCT 0x241
#endif
static int mac_open(const char *p, int f, ...) { return f ? open(p, HOST_WCT, 0644) : open(p, 0); }
static long mac_write(int fd, const void *b, size_t n) { return write(fd, b, n); }
static long mac_read(int fd, void *b, size_t n) { return read(fd, b, n); }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10; }
int main(void) {
  r_open = mac_open; r_write = (long (*)(int, const void *, size_t))mac_write; r_read = (long (*)(int, void *, size_t))mac_read;
  r_close = close; r_unlink = unlink; inited = 1;
  char line[8192];
  while (fgets(line, sizeof line, H_IN)) {
    if (!strncmp(line, "sleep ", 6)) usleep((unsigned)strtol(line + 6, 0, 10) * 1000);
    else if (!strncmp(line, "exit", 4)) { printf("ok\n"); fflush(H_OUT); exit(0); }   /* runs the destructor: the session ends */
    else if (!strncmp(line, "msg ", 4)) {
      char *e; u32 mid = (u32)strtol(line + 4, &e, 16); while (*e == ' ') e++;
      static u8 b[4096]; u32 n = 0;
      for (const char *h = e; h[0] > ' ' && h[1] > ' ' && n < sizeof b; h += 2) b[n++] = (u8)(hexv(h[0]) << 4 | hexv(h[1]));
      on_rg(mid, b, n);
    }
    printf("ok\n"); fflush(H_OUT);
  }
  return 0;
}
'''


# rgd_picture next to 1.5.x's own path. argv: family type angle side [jtype a1 a2 ...]; env HUD_FILL / HUD_HIGH / HUD_LANES as in
# tests/test_hud_shapes.py, PTS / POLYS / FLAGS / W / H / NOARROW change the area, MONO / PIECES / FX the look. Prints "res <bits>",
# then "got <tone> <colour> x,y ..." per polygon of the drawing and "ref <tone> x,y ..." per polygon of the 1.5.x path (mergePieces +
# the family's mapping, as hud.h sent them).
PIC_HARNESS = r'''
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "hudshapes.h"
#include "rgchsdraw.h"
static int env(const char *n, int d) { const char *v = getenv(n); return v ? atoi(v) : d; }
int main(int argc, char **argv) {
  const char *fam = argv[1];
  int ang[8]; unsigned n = 0, jt = 0;
  if (argc > 5) { jt = atoi(argv[5]); for (int i = 6; i < argc && n < 8; i++) ang[n++] = atoi(argv[i]); }
  static struct chs_area_info ai; memset(&ai, 0, sizeof ai);
  int kind = 0;  /* 0 6WA, 1 MINI, 2 6WB */
  if (!strcmp(fam, "mini")) { kind = 1; ai.width = 120; ai.height = 72; ai.arrow.x = 35; ai.arrow.y = 15; ai.arrow.w = 50; ai.arrow.h = 50; }
  else if (!strcmp(fam, "6wb")) { kind = 2; ai.width = 221; ai.height = 158; ai.arrow.x = 66; ai.arrow.y = 18; ai.arrow.w = 100; ai.arrow.h = 125; }
  else { ai.width = 240; ai.height = 140; ai.arrow.x = 70; ai.arrow.y = 20; ai.arrow.w = 100; ai.arrow.h = 100; }
  ai.poly_points = (uint16_t)env("PTS", 96); ai.poly_count = (uint16_t)env("POLYS", 0);
  ai.poly_flags = (uint8_t)env("FLAGS", CHS_POLY_FILLED | CHS_POLY_CONCAVE);
  ai.width = (uint16_t)env("W", ai.width); ai.height = (uint16_t)env("H", ai.height);
  if (getenv("NOARROW")) memset(&ai.arrow, 0, sizeof ai.arrow);
  static struct rgd_pic p; memset(&p, 0, sizeof p);
  p.type = atoi(argv[2]); p.angle = atoi(argv[3]); p.side = atoi(argv[4]); p.jtype = jt; p.nang = n;
  for (unsigned i = 0; i < n; i++) p.ang[i] = ang[i];
  p.level = env("HUD_FILL", 0); p.high = getenv("HUD_HIGH") != 0;
  static hud::Lane L[8]; unsigned nl = 0;
  if (const char *ls = getenv("HUD_LANES")) {
    for (const char *q = ls; *q && nl < 8; ) {
      hud::Lane &l = L[nl]; l.na = 0; char *e;
      l.status = strtoul(q, &e, 10); q = e + 1; l.hl = strtol(q, &e, 10); q = e + 1;
      while (*q && *q != ';') { long v = strtol(q, &e, 10); if (e == q) break; if (l.na < 4) l.ang[l.na++] = (int)v; q = e; if (*q == ',') q++; }
      if (*q == ';') q++;
      p.lanes[nl].status = l.status; p.lanes[nl].hl = l.hl; p.lanes[nl].na = l.na;
      for (unsigned j = 0; j < l.na; j++) p.lanes[nl].ang[j] = l.ang[j];
      nl++;
    }
  }
  p.nl = nl;
  struct rgd_look lk; memset(&lk, 0, sizeof lk);
  lk.mono = (unsigned char)env("MONO", 0); lk.pieces = (unsigned char)env("PIECES", 0); lk.fx_colour = (unsigned char)env("FX", 0); lk.outline = (unsigned char)env("OUTLINE", 0);
  static struct chs_drawing d; memset(&d, 0, sizeof d);
  unsigned res = rgd_picture(&p, &lk, &ai, &d);
  printf("res %u\n", res);
  for (unsigned i = 0; i < d.n_poly; i++) {
    printf((d.poly[i].flags & CHS_DRAW_FILLED) ? "got %u %u" : "outl %u %u", d.poly[i].tone, d.poly[i].colour);
    for (unsigned j = 0; j < d.poly[i].n; j++) printf(" %d,%d", d.pt[d.poly[i].first + j].x, d.pt[d.poly[i].first + j].y);
    printf("\n");
  }
  static hud::Shape s; s = hud::shapeOf(p.type, p.angle, p.side, jt, n ? ang : 0, n);
  if (p.type != 11) { if (p.high) hud::allTone(s, 0, 2); else hud::applyFill(s, p.level); }
  if (nl) hud::addLanes(s, L, nl, p.side == 1);
  static hud::Polys m; hud::mergePieces(s, m);
  for (unsigned i = 0; i < m.n; i++) {
    static hud::Pt q[hud::kPolyPts]; unsigned k = m.q[i].n; for (unsigned j = 0; j < k; j++) q[j] = m.q[i].p[j];
    if (kind == 1) k = hud::toMiniPoly(q, k); else if (kind == 2) k = hud::toWidePoly(q, k);
    if (k < 3) continue;
    printf("ref %d", m.q[i].t); for (unsigned j = 0; j < k; j++) printf(" %d,%d", q[j].x, q[j].y); printf("\n");
  }
  return 0;
}
'''


def cc(args):
    subprocess.run(['clang'] + args, check=True)


def draw_obj(d):
    """src/rgchsdraw.cpp for the Mac, as build.sh compiles it for the head unit (C++, no exceptions, no RTTI, no runtime library)."""
    o = d / 'rgchsdraw.o'
    subprocess.run(['clang++', '-std=c++11', '-Wall', '-Werror', '-fno-exceptions', '-fno-rtti', '-DRGHOOK_CHS', '-I', str(ROOT / 'src'),
                    '-I', str(CHS / 'include'), '-c', '-o', str(o), str(ROOT / 'src/rgchsdraw.cpp')], check=True)
    return str(o)


def client_sources():
    return [str(p) for p in sorted((CHS / 'src/client').glob('*.c'))] + [str(CHS / 'src/maneuver/maneuver.c')]


def tlv(pid, v):
    return struct.pack('>HH', len(v) + 4, pid) + v


def maneuver(idx, mtype, road, angle=0, step=0):
    m = (tlv(0, struct.pack('>H', 0x0F0E)) + tlv(1, struct.pack('>H', idx)) + tlv(3, bytes([mtype])) + tlv(4, road.encode() + b'\0')
         + tlv(11, struct.pack('>h', angle)) + tlv(8, b'\x00'))
    if step:
        m += tlv(5, struct.pack('>I', step))
    return m


def update(state=1, idx=0, metres=450, text='450', units=2, road='', rem=0):
    m = (tlv(0, struct.pack('>H', 0x0F0E)) + tlv(1, bytes([state])) + tlv(10, struct.pack('>I', metres))
         + tlv(11, text.encode() + b'\0') + tlv(12, bytes([units])) + tlv(13, struct.pack('>H', idx)))
    if road:
        m += tlv(3, road.encode() + b'\0')
    if rem:
        m += tlv(7, struct.pack('>I', rem))
    return m


def lane_msg(idx, *lanes):
    def lane(pos, status, angles, hl=None):
        v = tlv(0, struct.pack('>H', pos)) + tlv(1, bytes([status])) + tlv(2, b''.join(struct.pack('>h', a) for a in angles))
        return tlv(2, v + (tlv(3, struct.pack('>h', hl)) if hl is not None else b''))
    return tlv(0, struct.pack('>H', 0x0F0E)) + tlv(1, struct.pack('>H', idx)) + b''.join(lane(i, *l) for i, l in enumerate(lanes)) + tlv(3, b'x\0')


@unittest.skipUnless(HAVE, 'no clusterhud checkout (CLUSTERHUD_SRC)')
class Mapping(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='rgchs-map-')
        d = Path(cls.tmp.name)
        (d / 'h.c').write_text(MAP_HARNESS)
        cls.exe = d / 'h'
        cc(CFLAGS + ['-o', str(cls.exe), str(d / 'h.c'), str(ROOT / 'src/rgchs.c'), draw_obj(d)] + client_sources() + ['-lpthread'])

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def map(self, **kw):
        lines = []
        for k, v in kw.items():
            for x in (v if isinstance(v, list) else [v]):
                lines.append('%s %s' % (k, x))
        r = subprocess.run([str(self.exe)], input='\n'.join(lines) + '\n', text=True, capture_output=True, check=True).stdout
        out = {}
        for l in r.splitlines():
            k, _, v = l.partition(' ')
            out[k] = v
        return out

    BASE = dict(rs=1, active=1, known=1, index=3, dist=450, units=2, dist_s='450 m', road='Main Street', curroad='Old Road')

    def test_left_turn(self):
        g = self.map(**dict(self.BASE, type=1, angle=-90, step_m=800, rem=12345))
        self.assertEqual((g['state'], g['source'], g['maneuver'], g['direction'], g['sharpness'], g['junction']), ('1', '1', '3', '1', '0', '0'))
        self.assertEqual((g['distance_m'], g['step_m'], g['dest_m'], g['angle'], g['raw_type'], g['index']), ('450', '800', '12345', '-90', '1', '3'))
        self.assertEqual((g['dist_text'], g['dist_unit'], g['road'], g['now_road']), ('450', '1', 'Main Street', 'Old Road'))

    def test_roundabout_exit_3_with_junction_angles(self):
        g = self.map(**dict(self.BASE, type=30, angle=170, jtype=1, ang='-90,0,90,180', side=0))
        self.assertEqual((g['maneuver'], g['exit_number'], g['junction'], g['direction'], g['raw_type']), ('10', '3', '1', '2', '30'))
        self.assertEqual(g['angles'], '-90 0 90 180')
        self.assertEqual(g['n_angles'], '4')
        # left-hand traffic is passed on (the table turns the U-turn and ramps with it)
        self.assertEqual(self.map(**dict(self.BASE, type=4, side=1))['direction'], '2')
        self.assertEqual(self.map(**dict(self.BASE, type=4, side=0))['direction'], '1')
        self.assertEqual(self.map(**dict(self.BASE, type=9, side=1))['side'], '1')

    def test_arrive(self):
        g = self.map(**dict(self.BASE, rs=2, active=0, type=12, dist=0, dist_s='0 m'))
        self.assertEqual((g['state'], g['maneuver'], g['ret']), ('3', '13', '3'))

    def test_rerouting_and_loading(self):
        self.assertEqual(self.map(**dict(self.BASE, rs=5, type=2))['state'], '2')
        g = self.map(**dict(self.BASE, rs=3, active=0, type=2))          # Loading: still the current maneuver, ACTIVE
        self.assertEqual((g['state'], g['maneuver']), ('1', '3'))

    def test_inactive(self):
        for kw in (dict(have=0), dict(rs=0), dict(have=0, rs=3)):
            g = self.map(**dict(self.BASE, type=2, **kw))
            self.assertEqual((g['ret'], g['state'], g['maneuver'], g['distance_m'], g['road']), ('0', '0', '0', '0', ''), kw)

    def test_maneuver_data_not_arrived_yet(self):
        g = self.map(**dict(self.BASE, known=0, type=0))
        self.assertEqual((g['state'], g['maneuver'], g['raw_type'], g['distance_m']), ('1', '0', '65535', '450'))

    def test_no_distance_is_chs_dist_none(self):
        # the iPhone's distance (0x5201) has not arrived: no metres and no text is "no distance", never a near maneuver
        g = self.map(**dict(self.BASE, type=2, dist=0, dist_s=''))
        self.assertEqual((g['state'], g['distance_m']), ('1', '4294967295'))
        g = self.map(**dict(self.BASE, type=2, dist=0, dist_s='0 m'))                   # a real 0 m
        self.assertEqual(g['distance_m'], '0')
        g = self.map(**dict(self.BASE, rs=5, type=2, dist=0, dist_s=''))                # rerouting: no distance either
        self.assertEqual(g['distance_m'], '4294967295')
        g = self.map(**dict(self.BASE, rs=2, active=0, type=12, dist=0, dist_s=''))     # arrival: 0
        self.assertEqual(g['distance_m'], '0')

    def test_unknown_type_keeps_its_number(self):
        g = self.map(**dict(self.BASE, type=99))
        self.assertEqual((g['maneuver'], g['raw_type']), ('0', '99'))

    def test_distance_text_and_units(self):
        for text, units, want in (('1.4 km', 0, ('1.4', '2')), ('0.3 mi', 1, ('0.3', '4')), ('350', 2, ('350', '1')), ('120 yd', 3, ('120', '5')),
                                  ('400 ft', 4, ('400', '3')), ('', 2, ('', '1')), ('Arrived', 2, ('', '1')), ('2,5 km', 0, ('2,5', '2'))):
            g = self.map(**dict(self.BASE, type=2, dist_s=text, units=units))
            self.assertEqual((g['dist_text'], g['dist_unit']), want, (text, units))
        self.assertEqual(self.map(**dict(self.BASE, type=2, units=9))['dist_unit'], '0')

    def test_road_fallback_is_the_current_road(self):
        g = self.map(**dict(self.BASE, type=2, roadfb=1, road='Old Road', curroad='Old Road'))
        self.assertEqual((g['road'], g['now_road']), ('Old Road', 'Old Road'))
        g = self.map(**dict(self.BASE, type=2, roadfb=1, road='Old Road', curroad=''))
        self.assertEqual(g['now_road'], 'Old Road')

    def test_exit_number_leads_the_road_on_exits_only(self):   # "Exit 23B  Ring Road", as the KOMBI's street line
        g = self.map(**dict(self.BASE, type=8, road='Ring Road', exitno='23B'))
        self.assertEqual(g['road'], 'Exit 23B  Ring Road')
        g = self.map(**dict(self.BASE, type=8, roadfb=1, road='Old Road', exitno='23B'))   # no road of its own: the number alone
        self.assertEqual(g['road'], 'Exit 23B')
        g = self.map(**dict(self.BASE, type=2, road='Ring Road', exitno='23B'))           # a plain right turn: no exit line
        self.assertEqual(g['road'], 'Ring Road')
        g = self.map(**dict(self.BASE, type=8, road='Ring Road'))                          # an exit without a number
        self.assertEqual(g['road'], 'Ring Road')

    def test_lanes(self):
        # lanes left to right: not good, left; good straight; preferred straight + right with the right highlighted; good with two ways
        # and no highlight (the one nearest the exit angle is taken)
        g = self.map(**dict(self.BASE, type=2, angle=90,
                            lane=['0/1000/-90', '1/1000/0', '2/90/0,90', '1/1000/-45,50']))
        self.assertEqual(g['n_lanes'], '4')
        self.assertEqual(g['lane0'], '0004 0000')        # LEFT, not for the route
        self.assertEqual(g['lane1'], '0001 0001')        # STRAIGHT, take straight
        self.assertEqual(g['lane2'], '0041 0040')        # STRAIGHT + RIGHT, take RIGHT (highlighted)
        self.assertEqual(g['lane3'], '0022 0020')        # SLIGHT_LEFT + SLIGHT_RIGHT, nearest the exit angle 90 is 50: SLIGHT_RIGHT

    def test_lane_angle_ranges(self):
        cases = {0: 0x1, 20: 0x1, -20: 0x1, 21: 0x20, 59: 0x20, -21: 0x2, -59: 0x2, 60: 0x40, 119: 0x40, -60: 0x4, 120: 0x80, 159: 0x80,
                 -120: 0x8, -159: 0x8, 160: 0x100, -160: 0x10, 135: 0x80, 180: None, 270: 0x4}
        for a, want in cases.items():
            if want is None:
                continue
            g = self.map(**dict(self.BASE, type=2, lane='1/1000/%d' % a))
            self.assertEqual(int(g['lane0'].split()[0], 16), want, a)
        # exactly 180: the driving side's U-turn side (left in right-hand traffic, right in left-hand)
        self.assertEqual(int(self.map(**dict(self.BASE, type=2, side=0, lane='1/1000/180'))['lane0'].split()[0], 16), 0x10)
        self.assertEqual(int(self.map(**dict(self.BASE, type=2, side=1, lane='1/1000/180'))['lane0'].split()[0], 16), 0x100)

    def test_at_most_eight_lanes_and_angle_less_lane(self):
        g = self.map(**dict(self.BASE, type=2, lane=['1/1000/0'] * 10))
        self.assertEqual(g['n_lanes'], '8')
        self.assertEqual(self.map(**dict(self.BASE, type=2, lane='2/1000/'))['lane0'], '0001 0001')


    # the pure parts of rgchs.c: the texts and the effects as hud.h worded and timed them
    def call(self, *args):
        return subprocess.run([str(self.exe)] + [str(a) for a in args], text=True, capture_output=True, check=True).stdout.strip()

    def text(self, s, dist=0, mx=32, comma=0, roman=0, cap=128):
        return self.call('text', dist, mx, comma, roman, cap, s)[1:-1]

    def test_texts_as_1_5_worded_them(self):
        self.assertEqual(self.text('Main Street'), 'Main Street')
        self.assertEqual(self.text('2,5', dist=1), '2.5')                              # a comma in the distance: a point ...
        self.assertEqual(self.text('2,5', dist=1, comma=1), '2,5')                     # ... hud_comma: the comma
        self.assertEqual(self.text('Rue A, Paris'), 'Rue A  Paris')                     # elsewhere a space
        self.assertEqual(self.text('A–B “C” D…'), 'A-B "C" D.')        # typographic characters made plain
        self.assertEqual(self.text('Ab​c­'), 'Abc')                           # invisible ones left out
        self.assertEqual(self.text('x' * 40), 'x' * 32)                                # 32 characters at most (1.5.x)
        self.assertEqual(self.text('x' * 40, mx=12), 'x' * 12)                         # or the area's text_chars
        self.assertEqual(self.text('Straße ' * 6), ('Straße ' * 6)[:32])                # characters, not bytes
        self.assertEqual(self.text('서울로'), '서울로')                 # Hangul as sent ...
        self.assertEqual(self.text('서울로 한강', roman=1), 'Seoulro Hangang')   # ... or romanized, syllable by syllable (hud.h)
        self.assertEqual(self.text('\U0001F600 A'), '  A')                              # outside the BMP: a space
        self.assertEqual(self.text('Straße', cap=6), 'Stra')                            # cut at a character boundary

    def test_distance_split_as_1_5(self):   # also hud.h's cut: the 9th digit goes to the unit, as 1.5.x had it
        for args, want in ((('450 m', 450, 2), '[450] [m]'), (('1.4 km', 1400, 0), '[1.4] [km]'), (('0.3', 480, 1), '[0.3] [mi]'),
                           (('', 450, 2), '[450] [m]'), (('', 2345, 0), '[2.3] [km]'), (('123456789 m', 0, 2), '[12345678] [9 m]'),
                           (('  120 yd', 110, 3), '[120] [yd]'), (('400', 122, 4), '[400] [ft]'), (('400', 122, 9), '[400] []')):
            self.assertEqual(self.call('split', *args), want, args)

    def test_effects_as_1_5(self):
        def fx(t, dist, step=0, cap=300, fill=1, blink=0):
            return tuple(int(x) for x in self.call('fx', t, dist, step, cap, fill, blink).split())
        self.assertEqual(fx(2, 450), (0, 0))                       # further than the range: nothing filled
        self.assertEqual(fx(2, 300), (0, 0))
        self.assertEqual(fx(2, 150), (4, 0))                       # half way: 4 eighths
        self.assertEqual(fx(2, 0), (8, 0))
        self.assertEqual(fx(2, 100, step=200), (4, 0))             # a shorter step is the range (mib2q's bargraph rule)
        self.assertEqual(fx(2, 50, step=0, cap=100), (4, 0))       # hud_fill's cap
        self.assertEqual(fx(2, 60, fill=0, blink=1), (0, 1))       # blink: the last fifth of the range
        self.assertEqual(fx(2, 61, fill=0, blink=1), (0, 0))
        self.assertEqual(fx(11, 0, blink=1), (0, 0))               # the start marker neither fills nor blinks
        self.assertEqual(fx(2, 0, fill=0), (0, 0))                 # switches off: nothing


def parse_pic(out):
    res, got, ref, outl = 0, [], [], []
    parse_pic.outlines = outl
    for line in out.splitlines():
        f = line.split()
        if f[0] == 'res':
            res = int(f[1])
        elif f[0] == 'got':
            got.append((int(f[1]), int(f[2]), [tuple(int(v) for v in x.split(',')) for x in f[3:]]))
        elif f[0] == 'outl':
            outl.append((int(f[1]), int(f[2]), [tuple(int(v) for v in x.split(',')) for x in f[3:]]))
        else:
            ref.append((int(f[1]), [tuple(int(v) for v in x.split(',')) for x in f[2:]]))
    return res, got, ref


RGD_DRAWN, RGD_LANES_DROPPED, RGD_TOO_BIG, RGD_NO_FILL, RGD_NO_ROOM, RGD_CLAMPED, RGD_CONVEX = 1, 2, 4, 8, 0x10, 0x20, 0x40


@unittest.skipUnless(HAVE and shutil.which('clang++'), 'no clusterhud checkout (CLUSTERHUD_SRC) or no clang++')
class Pictures(unittest.TestCase):
    """rgd_picture: 1.5.x's pictures, laid out into the area the service reports, within its limits."""
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='rgchs-pic-')
        d = Path(cls.tmp.name)
        (d / 'p.cpp').write_text(PIC_HARNESS)
        cls.exe = d / 'p'
        subprocess.run(['clang++', '-std=c++11', '-Wall', '-Werror', '-I', str(ROOT / 'src'), '-I', str(CHS / 'include'), '-o', str(cls.exe),
                        str(d / 'p.cpp'), draw_obj(d)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def pic(self, fam, *args, **env):
        e = dict(os.environ, **{k: str(v) for k, v in env.items()})
        return parse_pic(subprocess.run([str(self.exe), fam] + [str(a) for a in args], env=e, text=True, capture_output=True, check=True).stdout)

    CASES = [(1, -90, 0), (2, 90, 0), (3, 0, 0), (4, 0, 0), (4, 0, 1), (5, 0, 0), (6, 30, 0), (8, -150, 0), (11, 0, 0), (12, 0, 0),
             (17, 0, 0), (20, 45, 0), (22, -30, 0), (28, 170, 0, 1, -90, 0, 90, 180), (30, 150, 0, 1, -90, 0, 90, 180), (32, -90, 1),
             (40, 0, 0), (47, 0, 0), (53, 0, 0)]

    def test_same_polygons_as_1_5_for_its_three_boxes(self):
        lanes = '0/1000/-90;1/1000/0;2/0/0,45;1/1000/90'
        for fam in ('mini', '6wb', '6wa'):
            for case in self.CASES:
                for env in ({}, {'HUD_FILL': 3}, {'HUD_FILL': 8}, {'HUD_HIGH': 1}, {'HUD_LANES': lanes}):
                    res, got, ref = self.pic(fam, *case, **env)
                    what = (fam, case, env)
                    self.assertTrue(res & RGD_DRAWN, what)
                    self.assertFalse(res & ~(RGD_DRAWN | RGD_CLAMPED), what)
                    if res & RGD_CLAMPED:              # a lane strip past the 6WA box's frame: only those points moved
                        self.assertEqual(len(got), len(ref), what)
                        continue
                    self.assertEqual([(t, pts) for t, _, pts in got], ref, what)

    def test_tones_and_colours(self):
        res, got, _ = self.pic('mini', 2, 90, 0, HUD_FILL=4, FX=10)
        tones = {t for t, _, _ in got}
        self.assertIn(2, tones)                                                  # the filled part: CHS_TONE_EFFECT ...
        self.assertTrue(all(c == 10 for t, c, _ in got if t == 2))               # ... in the menu's colour
        self.assertTrue(all(c == 0 for t, c, _ in got if t != 2))                # the others: the unit's own colours
        _, got, _ = self.pic('mini', 2, 90, 0, HUD_HIGH=1)
        self.assertTrue(got and all(t == 2 for t, _, _ in got))                 # the blink's bright phase: all in the effect colour
        lanes = '0/1000/-90;1/1000/0'
        _, got, _ = self.pic('6wa', 2, 90, 0, HUD_LANES=lanes)
        self.assertIn(1, {t for t, _, _ in got})                                 # context tone (lanes not taken)
        _, got, _ = self.pic('6wa', 2, 90, 0, HUD_LANES=lanes, MONO=1)
        self.assertNotIn(1, {t for t, _, _ in got})                              # hud_mono: drawn in the route colour

    def test_outlines_only_where_asked_and_offered(self):
        flags = 1 | 2 | 4                                                              # filled, outline, concave: the 6WB's
        for fam in ('6wb', 'mini'):
            res, got, _ = self.pic(fam, 2, 90, 0, HUD_FILL=4, FLAGS=flags)
            self.assertEqual(parse_pic.outlines, [], fam)                              # not asked for: none
            res, got2, _ = self.pic(fam, 2, 90, 0, HUD_FILL=4, FLAGS=flags, OUTLINE=1)
            outl = parse_pic.outlines
            self.assertEqual(got2, got, fam)                                           # the fills are the same ...
            self.assertEqual([(t, c, p) for t, c, p in outl], got, fam)                # ... and every polygon again as an outline, same tone / points

    def test_limits_respected_up_front(self):
        for fam in ('mini', '6wb', '6wa'):
            for case in self.CASES:
                res, got, _ = self.pic(fam, *case, PTS=40)                          # a MOST type 4 batch
                self.assertTrue(res & RGD_DRAWN, (fam, case))
                self.assertTrue(all(3 <= len(p) <= 40 for _, _, p in got), (fam, case))
                res, got, _ = self.pic(fam, *case, FLAGS=1)                         # convex only (MINI digital)
                self.assertTrue(res & RGD_CONVEX and res & RGD_DRAWN, (fam, case))
                for _, _, p in got:
                    self.assertTrue(3 <= len(p) <= 10, (fam, case))
                    sgn = {(b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0]) > 0
                           for a, b, c in zip(p, p[1:] + p[:1], p[2:] + p[:2])
                           if (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0])}
                    self.assertLessEqual(len(sgn), 1, (fam, case, p))
                res, got, _ = self.pic(fam, *case)
                w, h = {'mini': (120, 72), '6wb': (221, 158), '6wa': (240, 140)}[fam]
                self.assertTrue(all(0 <= x <= w and 0 <= y <= h for _, _, p in got for x, y in p), (fam, case))
        res, got, _ = self.pic('6wa', 30, 150, 0, 1, -90, 0, 90, 180, HUD_LANES='1/1000/0;1/1000/0;1/1000/0;1/1000/0', POLYS=3)
        self.assertTrue(res & RGD_LANES_DROPPED or res & RGD_TOO_BIG, res)        # over the polygon count: lanes go first
        res, got, _ = self.pic('6wa', 30, 150, 0, 1, -90, 0, 90, 180, POLYS=1, PIECES=1)
        self.assertTrue(res & RGD_TOO_BIG and not got, res)                         # still over it: nothing (texts only)
        self.assertEqual(self.pic('6wa', 2, 90, 0, FLAGS=0)[0], RGD_NO_FILL)         # no filled polygons: texts only
        self.assertEqual(self.pic('6wa', 2, 90, 0, W=0, H=0)[0], RGD_NO_ROOM)        # no picture: texts only

    def test_other_boxes(self):
        res, got, _ = self.pic('6wa', 2, 90, 0, W=300, H=200, NOARROW=1)            # no box, room for 6WA's: 6WA's
        self.assertTrue(res & RGD_DRAWN)
        _, ref6wa, _ = self.pic('6wa', 2, 90, 0)
        self.assertEqual(got, ref6wa)
        res, got, _ = self.pic('6wa', 2, 90, 0, W=120, H=72, NOARROW=1)             # no box, MINI's size: MINI's box (fitBox)
        _, refmini, _ = self.pic('mini', 2, 90, 0)
        self.assertEqual(got, refmini)
        res, got, _ = self.pic('6wa', 3, 0, 0, W=100, H=60, NOARROW=1)              # another size: a square box, inside the area
        self.assertTrue(res & RGD_DRAWN)
        xs = [x for _, _, p in got for x, _ in p]
        ys = [y for _, _, p in got for _, y in p]
        self.assertTrue(min(xs) >= 0 and max(xs) <= 100 and min(ys) >= 0 and max(ys) <= 60)


@unittest.skipUnless(HAVE, 'no clusterhud checkout (CLUSTERHUD_SRC)')
class EndToEnd(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='rgchs-e2e-')
        d = Path(cls.tmp.name)
        svc = os.environ.get('CLUSTERHUD_SVC')
        if not svc:                                    # built from the checkout as it is, where nothing else of clusterhud is touched
            out = d / 'svc-out'
            subprocess.run(['make', '-C', str(CHS), 'OUT=%s' % out, '%s/clusterhud-svc' % out], check=True, capture_output=True)
            svc = str(out / 'clusterhud-svc')
        shutil.copy(svc, d / 'clusterhud-svc')
        cls.svc = d / 'clusterhud-svc'
        (d / 'h.c').write_text(E2E_HARNESS)
        cc(['-w', '-DRGHOOK_CHS', '-I', str(ROOT / 'src'), '-c', '-o', str(d / 'h.o'), str(d / 'h.c')])
        cc(CFLAGS + ['-c', '-o', str(d / 'chs.o'), str(ROOT / 'src/rgchs.c')])
        cc(CFLAGS + ['-o', str(d / 'h'), str(d / 'h.o'), str(d / 'chs.o'), draw_obj(d)] + client_sources() + ['-lpthread'])
        cls.exe = d / 'h'

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.dir = Path(tempfile.mkdtemp(prefix='rgchs-'))
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.shm = self.dir / 'shm'
        self.home = self.dir / 'home'
        self.shm.mkdir()
        self.home.mkdir()
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind(('127.0.0.1', 0))
        self.port = s.getsockname()[1]
        s.close()
        self.env = dict(os.environ, CHS_PORT=str(self.port), CHS_SHM_DIR=str(self.shm), CLUSTERHUD_HOME=str(self.home),
                        RGHOOK_PPS=str(self.dir / 'routeguidance'), RGHOOK_LOG=str(self.dir / 'rghook.log'), RGHOOK_CFG=str(self.dir),
                        RGHOOK_NO_WATCH='1', CHS_NULL_FAMILY='mini-f5x-hud')
        self.log = self.shm / 'clusterhud-null.log'
        self.procs = []
        self.addCleanup(self.stop_all)

    def stop_all(self):
        for p in self.procs:
            if p.poll() is None:
                p.kill()
            p.wait()
            for f in (p.stdin, p.stdout):
                if f:
                    f.close()

    def start_service(self):
        p = subprocess.Popen([str(self.svc)], env=self.env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.procs.append(p)
        for _ in range(100):
            if (self.shm / 'clusterhud-state').exists():
                return
            time.sleep(0.05)
        self.fail('service did not start')

    def start_client(self):
        p = subprocess.Popen([str(self.exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=self.env)
        self.procs.append(p)
        self.client = p
        return p

    def send(self, *lines):
        for l in lines:
            self.client.stdin.write(l + '\n')
            self.client.stdin.flush()
            self.assertEqual(self.client.stdout.readline().strip(), 'ok')

    def msg(self, mid, payload):
        self.send('msg %x %s' % (mid, payload.hex()))

    def wait_log(self, pred, timeout=8.0):
        t = time.time() + timeout
        while time.time() < t:
            text = self.log.read_text() if self.log.exists() else ''
            if pred(text):
                return text
            time.sleep(0.1)
        self.fail('not in the null back end log: %s\nrghook.log: %s' % (
            self.log.read_text() if self.log.exists() else '(none)',
            (self.dir / 'rghook.log').read_text() if (self.dir / 'rghook.log').exists() else '(none)'))

    def rglog(self):
        f = self.dir / 'rghook.log'
        return f.read_text() if f.exists() else ''

    def wait_rglog(self, pred, timeout=8.0):
        t = time.time() + timeout
        while time.time() < t:
            if pred(self.rglog()):
                return self.rglog()
            time.sleep(0.1)
        self.fail('not in rghook.log: %s' % self.rglog())

    DRAW = r'show_drawing d=1 a=0 polys=(\d+) points=(\d+) texts=3 text0="%s" text1="%s" text2="%s" bar=255'

    def test_route_on_a_most_family_draws_carplays_pictures(self):
        self.start_service()                                                                # MINI HUD: takes drawings
        self.start_client()
        self.msg(0x5202, maneuver(0, 1, 'Main Street', -90, 800))                          # left turn
        self.msg(0x5201, update(idx=0, metres=450, text='450 m'))
        text = self.wait_log(lambda t: re.search(self.DRAW % ('Main Street', '450', 'm'), t))
        m = re.search(self.DRAW % ('Main Street', '450', 'm'), text)
        self.assertGreater(int(m.group(1)), 0)                                              # CarPlay's own picture, no bar (1.5.x)
        self.assertNotIn('show_guidance', text)                                             # a drawing area gets drawings only
        self.msg(0x5201, update(idx=0, metres=400, text='400 m'))
        self.wait_log(lambda t: re.search(self.DRAW % ('Main Street', '400', 'm'), t))
        self.msg(0x5202, maneuver(1, 30, 'Ring Road', 150))                                 # roundabout, exit 3
        self.msg(0x5201, update(idx=1, metres=1300, text='1,3 km'))
        text = self.wait_log(lambda t: re.search(self.DRAW % ('Ring Road', '1.3', 'km'), t))   # the comma as a point (hud_comma off)
        polys = [int(x) for x in re.findall(r'show_drawing d=1 a=0 polys=(\d+)', text)]
        self.assertTrue(all(n > 0 for n in polys), polys)
        rg = self.rglog()
        self.assertIn('takes drawings: CarPlay draws its own pictures there', rg)
        self.assertIn('OWNED', rg)                                                          # the events go to rghook.log
        self.assertTrue((self.shm / 'clusterhud-state').exists())
        self.msg(0x5201, update(state=2, idx=1, metres=0, text='0 m'))                      # arrived: the drawing goes at once (hud.h)
        self.wait_log(lambda t: 'clear d=1' in t.split('text0="Ring Road"')[-1])

    def test_fill_and_blink_as_further_drawings(self):
        for f, v in (('hud_fill', '300 5\n'), ('hud_blink', '1\n'), ('debug_log', '1\n')):
            (self.dir / f).write_text(v)
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 2, 'Oak Avenue', 90, 800))                            # right turn, step 800 m: range 300 m
        levels = {}
        for metres, want in ((450, 0), (200, 2), (100, 5)):
            self.msg(0x5201, update(idx=0, metres=metres, text='%d m' % metres))
            rg = self.wait_rglog(lambda t: re.search(r"in the effect colour, level %d, high 0, texts 'Oak Avenue' '%d' 'm'" % (want, metres), t))
            levels[want] = int(re.findall(r"(\d+) in the effect colour, level %d, high 0, texts 'Oak Avenue' '%d'" % (want, metres), rg)[-1])
        self.assertEqual(levels[0], 0)                                                      # nothing filled out of range ...
        self.assertGreater(levels[2], 0)                                                    # ... then more and more in the effect colour
        self.assertGreaterEqual(levels[5], levels[2])
        self.msg(0x5201, update(idx=0, metres=50, text='50 m'))                             # the last fifth: the blink
        rg = self.wait_rglog(lambda t: len(re.findall(r"level 0, high [01], texts 'Oak Avenue' '50'", t)) >= 4, timeout=10)
        phases = re.findall(r"(\d+) in the effect colour, level 0, high ([01]), texts 'Oak Avenue' '50'", rg)
        highs = [h for _, h in phases]
        self.assertEqual(highs[0], '0')                                                     # the low phase first (hud.h)
        self.assertTrue(all(a != b for a, b in zip(highs, highs[1:])), highs)               # then alternating
        self.assertTrue(all((int(e) > 0) == (h == '1') for e, h in phases), phases)         # the bright one in the effect colour
        log = self.wait_log(lambda t: len(re.findall(self.DRAW % ('Oak Avenue', '50', 'm'), t)) >= 4)
        self.assertGreaterEqual(len(re.findall(self.DRAW % ('Oak Avenue', '50', 'm'), log)), 4)   # each phase a drawing of its own
        self.send('exit')
        self.client.wait(timeout=10)
        self.wait_log(lambda t: 'clear d=1' in t.split('text1="50"')[-1])

    # ---- colours, night, outlines, refusals: the null log's `tones=R#C#E#X#` and `each=` (tone letter + palette index, "o" outline)
    def drawn(self, d, text=None):
        """The null log's drawing lines of display d, each as (tones, [(letter, index, outline)]), in order."""
        out = []
        for line in (text if text is not None else self.log.read_text()).splitlines():
            m = re.search(r'show_drawing d=%d a=0 .* tones=(R\d+C\d+E\d+X\d+)(?: each=(\S+))?' % d, line)
            if m:
                each = [(e[0], int(re.match(r'\d+', e[1:]).group()), e.endswith('o')) for e in (m.group(2) or '').split(',') if e]
                out.append((m.group(1), each))
        return out

    def route_near(self, metres=200, family=None):
        """6WB-like set-up: night file, fill on, a turn with a step of 800 m and a distance in the fill's range."""
        (self.dir / 'hud_fill').write_text('300 5\n')
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 2, 'Oak Avenue', 90, 800))
        self.msg(0x5201, update(idx=0, metres=metres, text='%d m' % metres))

    def wait_last(self, d, pred, timeout=8.0, what=''):
        t = time.time() + timeout
        while time.time() < t:
            dr = self.drawn(d)
            if dr and pred(dr[-1]):
                return dr[-1]
            time.sleep(0.1)
        self.fail('no such drawing on display %d (%s): %s\nrghook.log: %s' % (d, what, self.drawn(d)[-3:], self.rglog()))

    def test_6wb_orange_follows_the_units_effect_tone_day_and_night(self):
        # Orange (5) is colour 0 = tone EFFECT; clusterhud maps it: 6WB cluster 11 day and night, 6WB HUD 11 by day and 6 at night (1.5.x)
        self.env['CHS_NULL_FAMILY'] = 'bmw-6wb'
        (self.shm / 'clusterhud-null-night').write_text('day\n')
        self.route_near()
        has = lambda idx: (lambda dr: any(l == 'E' and i == idx for l, i, _ in dr[1]))
        hud = self.wait_last(1, has(11), what='HUD effect 11 by day')
        self.assertRegex(hud[0], r'^R\d+C\d+E[1-9]\d*X0$')                              # effect polygons by tone, none by colour
        self.wait_last(0, has(11), what='cluster effect 11 by day')
        (self.shm / 'clusterhud-null-night').write_text('night\n')                    # the car flips; the same picture again is free in the
        self.wait_log(lambda t: '\nnight night' in t)                                  # service (the MOST back end redraws the tones itself)
        self.msg(0x5201, update(idx=0, metres=150, text='150 m'))                      # the next picture is mapped with the night tones
        self.wait_last(1, has(6), what='HUD effect 6 at night')
        self.wait_last(0, has(11), what='cluster stays 11 at night')
        self.assertIn('tones day 4/3/11 night 4/3/6', self.rglog())                       # the area info as the client logs it

    def test_6wb_other_colours_are_explicit_palette_colours_by_day_or_night(self):
        self.env['CHS_NULL_FAMILY'] = 'bmw-6wb'
        (self.shm / 'clusterhud-null-night').write_text('day\n')
        (self.dir / 'hud_colour').write_text('3\n')                                    # Grey
        (self.dir / 'hud_colour_day').write_text('9\n')                                # Black while the car says day
        self.route_near()
        x = lambda idx: (lambda dr: any(l == 'X' and i == idx for l, i, _ in dr[1]))
        dr = self.wait_last(1, x(9), what='Black by day')
        self.assertRegex(dr[0], r'E0X[1-9]')
        (self.shm / 'clusterhud-null-night').write_text('night\n')
        # 2026-12-11: Grey is the unit's context tone (C), mapped by the service: 3 on a 6WB, day and night
        c = lambda idx: (lambda dr: any(l == 'C' and i == idx for l, i, _ in dr[1]) and not any(l in 'EX' for l, i, _ in dr[1]))
        self.wait_last(1, c(3), what='Grey at night: a redraw on the flip alone, no new distance')
        self.wait_last(0, c(3), what='Grey at night on the cluster')

    def test_colours_outside_the_palette_and_without_one(self):
        # 6WA reports no palette (colours 0): the index goes as it is below 12 (as 1.5.x), above that it is the unit's own colour
        self.env['CHS_NULL_FAMILY'] = 'bmw-6wa'
        (self.dir / 'hud_colour').write_text('9\n')
        self.route_near()
        self.wait_last(1, lambda dr: any(l == 'X' and i == 9 for l, i, _ in dr[1]), what='index 9 as it is')
        self.assertIn('0 colours', self.rglog())
        self.send('exit')
        self.client.wait(timeout=10)
        self.stop_all()
        self.log.unlink()
        (self.dir / 'hud_colour').write_text('15\n')
        (self.dir / 'rghook.log').unlink()
        self.env['CHS_PORT'] = str(self.port + 1)
        self.route_near()
        self.wait_last(1, lambda dr: any(l == 'E' for l, i, _ in dr[1]), what='index 15 is not a colour of the unit')
        self.wait_rglog(lambda t: 'effect colour 15 is not in the unit' in t)

    def test_hud_outline_where_the_unit_has_outlines_only(self):
        self.env['CHS_NULL_FAMILY'] = 'bmw-6wb'
        (self.dir / 'hud_outline').write_text('1\n')
        self.route_near()
        dr = self.wait_last(1, lambda dr: any(o for _, _, o in dr[1]), what='outlines on a 6WB')
        n = len(dr[1])
        self.assertEqual(n % 2, 0)                                                      # every polygon: its fill, then its outline
        self.assertEqual([o for _, _, o in dr[1]], [False, True] * (n // 2))
        self.assertNotIn('hud_outline ignored', self.rglog())

    def test_hud_outline_is_ignored_with_one_line_elsewhere(self):
        (self.dir / 'hud_outline').write_text('1\n')                                   # MINI HUD: filled polygons only
        self.route_near()
        self.wait_last(1, lambda dr: len(dr[1]) > 0, what='a drawing')
        self.assertFalse(any(o for _, e in self.drawn(1) for _, _, o in e))
        self.msg(0x5201, update(idx=0, metres=100, text='100 m'))
        self.wait_last(1, lambda dr: len(dr[1]) > 0)
        self.assertEqual(self.rglog().count('hud_outline ignored'), 1)

    def test_a_refused_drawing_is_named_by_its_call_and_drawn_again_with_less(self):
        self.env['CHS_NULL_DRAW_POLYS'] = '1'                                           # the service refuses more than one polygon
        (self.dir / 'hud_fill').write_text('300 5\n')
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 30, 'Ring Road', 150))                             # a roundabout: several polygons
        self.msg(0x5201, update(idx=0, metres=450, text='450 m'))
        rg = self.wait_rglog(lambda t: "REFUSED display 1 area 0 detail" in t and "app 'draw'" in t, timeout=10)
        self.assertIn('drawing refused', rg)
        self.assertNotIn('app \'claim\'', rg)

    def test_some_ip_family_gets_guidance_data_only(self):
        self.env['CHS_NULL_FAMILY'] = 'g30-high'                                            # draws its own guidance
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 1, 'Main Street', -90, 800))
        self.msg(0x5201, update(idx=0, metres=450, text='450 m'))
        text = self.wait_log(lambda t: re.search(r'dist=450 .*road=\"Main Street\"', t))
        self.assertRegex(text, r'show_guidance d=\d .*man=3 dir=1 dist=450 .*road=\"Main Street\"')    # TURN, LEFT, 450 m
        self.msg(0x5202, maneuver(1, 30, 'Ring Road', 150))
        self.msg(0x5201, update(idx=1, metres=300, text='300 m'))
        text = self.wait_log(lambda t: re.search(r'dist=300 .*road=\"Ring Road\"', t))
        self.assertRegex(text, r'show_guidance d=\d .*man=10 dir=2 dist=300 .*road=\"Ring Road\"')
        self.assertNotIn('show_drawing', text)
        self.assertIn('guidance data only', self.rglog())

    def test_session_end_takes_the_picture_back(self):
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 2, 'Oak Avenue', 90))
        self.msg(0x5201, update(idx=0, metres=200, text='200 m'))
        self.wait_log(lambda t: re.search(self.DRAW % ('Oak Avenue', '200', 'm'), t))
        self.send('exit')                                                                   # the destructor: removal, INACTIVE, chs_close
        self.client.wait(timeout=10)
        text = self.wait_log(lambda t: 'clear d=1' in t.split('text0="Oak Avenue"')[-1])
        self.assertIn('clear d=1', text)

    def test_no_service_ends_the_worker_quietly(self):
        self.env['CLUSTERHUD_HOME'] = str(self.dir / 'nothing-installed')                  # the client cannot start one either
        self.start_client()
        self.msg(0x5202, maneuver(0, 1, 'Main Street', -90))
        self.msg(0x5201, update())
        time.sleep(0.5)
        self.assertTrue((self.dir / 'routeguidance').exists())                              # the file is written as in every build
        t = time.time() + 20
        while time.time() < t and 'stopping' not in self.rglog():
            time.sleep(0.2)
        self.assertIn('the clusterhud service does not answer', self.rglog())
        self.msg(0x5201, update(metres=300, text='300 m'))                                  # mm-ipod runs on as before
        self.assertIn('dist_to_maneuver:n:300', (self.dir / 'routeguidance').read_text())


if __name__ == '__main__':
    unittest.main()
