"""librghook-chs.so's clusterhud client (src/rgchs.c, rghook.c built with RGHOOK_CHS), built for the Mac.

The clusterhud client library is compiled in from a clusterhud checkout, as build.sh does it for the head unit: CLUSTERHUD_SRC (default
../clusterhud, which in the main checkout is the sibling directory). Without one these tests are skipped.

1. The mapping (rgchs_map): rg_view snapshots in, struct chs_guidance out: a left turn, a roundabout exit 3, arrival, lanes, rerouting,
   no route, units and the distance text, junction angles.
2. End to end: iAP2 route-guidance messages through the real rghook.c, the worker thread, the client library and clusterhud's own host
   service with the null back end; its log ($CHS_SHM_DIR/clusterhud-null.log) shows the maneuvers. A service that is not there ends
   the worker quietly after 10 s.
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
int main(void) {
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


def cc(args):
    subprocess.run(['clang'] + args, check=True)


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
        cc(CFLAGS + ['-o', str(cls.exe), str(d / 'h.c'), str(ROOT / 'src/rgchs.c')] + client_sources() + ['-lpthread'])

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


@unittest.skipUnless(HAVE, 'no clusterhud checkout (CLUSTERHUD_SRC)')
class EndToEnd(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='rgchs-e2e-')
        d = Path(cls.tmp.name)
        svc = os.environ.get('CLUSTERHUD_SVC') or str(CHS / 'out/host/clusterhud-svc')
        if not Path(svc).exists():                     # build it where nothing else of clusterhud is touched
            out = d / 'svc-out'
            subprocess.run(['make', '-C', str(CHS), 'OUT=%s' % out], check=True, capture_output=True)
            svc = str(out / 'clusterhud-svc')
        shutil.copy(svc, d / 'clusterhud-svc')
        cls.svc = d / 'clusterhud-svc'
        (d / 'h.c').write_text(E2E_HARNESS)
        cc(['-w', '-DRGHOOK_CHS', '-I', str(ROOT / 'src'), '-c', '-o', str(d / 'h.o'), str(d / 'h.c')])
        cc(CFLAGS + ['-c', '-o', str(d / 'chs.o'), str(ROOT / 'src/rgchs.c')])
        cc(CFLAGS + ['-o', str(d / 'h'), str(d / 'h.o'), str(d / 'chs.o')] + client_sources() + ['-lpthread'])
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

    def test_route_on_the_null_back_end(self):
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 1, 'Main Street', -90, 800))                          # left turn
        self.msg(0x5201, update(idx=0, metres=450, text='450 m'))
        text = self.wait_log(lambda t: re.search(r'dist=450 .*road=\"Main Street\"', t))
        self.assertRegex(text, r'show_guidance d=1 .*man=3 dir=1 dist=450 .*road=\"Main Street\"')    # TURN, LEFT, 450 m
        self.msg(0x5201, update(idx=0, metres=400, text='400 m'))
        self.wait_log(lambda t: re.search(r'dist=400 .*road=\"Main Street\"', t))
        self.msg(0x5202, maneuver(1, 30, 'Ring Road', 150))                                 # roundabout, exit 3
        self.msg(0x5201, update(idx=1, metres=300, text='300 m'))
        text = self.wait_log(lambda t: re.search(r'dist=300 .*road=\"Ring Road\"', t))
        self.assertRegex(text, r'show_guidance d=1 .*man=10 dir=2 dist=300 .*road=\"Ring Road\"')
        self.assertIn('OWNED', self.rglog())                                                # the events go to rghook.log
        self.assertTrue((self.shm / 'clusterhud-state').exists())
        self.msg(0x5201, update(state=2, idx=1, metres=0, text='0 m'))                      # arrived: shown, then taken back
        self.wait_log(lambda t: 'man=13' in t or 'man=10 dir=2 dist=0' in t)

    def test_session_end_takes_the_picture_back(self):
        self.start_service()
        self.start_client()
        self.msg(0x5202, maneuver(0, 2, 'Oak Avenue', 90))
        self.msg(0x5201, update(idx=0, metres=200, text='200 m'))
        self.wait_log(lambda t: re.search(r'dist=200 .*road=\"Oak Avenue\"', t))
        self.send('exit')                                                                   # the destructor: INACTIVE, chs_close
        self.client.wait(timeout=10)
        text = self.wait_log(lambda t: 'clear' in re.split(r'dist=200 .*road="Oak Avenue"', t)[-1])
        self.assertIn('clear', text)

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
