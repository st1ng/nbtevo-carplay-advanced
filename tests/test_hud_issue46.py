"""Issue #46 (MINI F56, digital cluster: blank and restarted on the first lane picture). The cluster's HMI stops drawing for good on a filled
polygon whose first point lies inside a vertical edge run upward (clockwise ring, convex corners on both sides): found in the HMIEmu emulation
of that cluster. src/hud.h drops every point that lies on the line of its neighbours before AddPolygon (dropStraight in polygon()).
Built for the Mac: every maneuver type at several angles, both sides, with and without lanes, in the MINI, 6WB and 6WA layouts, sends no
filled polygon with such a point; dropStraight itself keeps the corners and only them."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" {
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
int close(int);
int unlink(const char *);
}
namespace hud { extern unsigned g_fakeMs; }
extern "C" int usleep(unsigned us) { hud::g_fakeMs += us / 1000; return 0; }
#include "src/hud.h"
using namespace hud;
static unsigned g_id;
static Lane t_lanes[8];
static void sCtor(void *, void *, void *, int, unsigned, unsigned, unsigned id, const void *, const void *, int) { g_id = id; }
static void sWrite(void *, const void *pv, unsigned n) {  // the AddPolygon calls as sent: "ADD" and the data bytes
  const unsigned char *p = (const unsigned char *)pv;
  if (g_id != kReqProcessMessage || n < 36 || (p[22] | p[23] << 8) != kAddPolygon) return;
  printf("ADD");
  for (unsigned i = 36; i < n; i++) printf(" %02x", p[i]);
  printf("\n");
}
static int sSend(void *, int) { return 0; }
static void sDtor(void *) {}
static void quiet(const char *) {}
int main() {
  g_log = quiet;
  S.streamCtor = sCtor; S.streamWrite = sWrite; S.streamSend = sSend; S.streamDtor = sDtor;
  static char cli[0x400];
  g_cli = cli; g_attached = 1; g_registered = 1; g_client = 7; g_self = 0x205b; g_host = 0x0101; g_hostOf[0] = 0x0101;
  g_concave = true;
  char line[400];
  while (fgets(line, sizeof line, stdin)) {
    char cmd[16] = "";
    sscanf(line, "%15s", cmd);
    if (!strcmp(cmd, "mini")) { g_boxMode = kBoxMini; g_6wb = false; }
    else if (!strcmp(cmd, "box6wa")) { g_boxMode = kBox6wa; g_6wb = false; }
    else if (!strcmp(cmd, "use6wb")) use6wb("test");
    else if (!strcmp(cmd, "lane")) {  // i status hl na a0 a1 a2
      int v[7] = {0}; sscanf(line, "%*s %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
      Lane &L = t_lanes[v[0]]; L.status = v[1]; L.hl = v[2]; L.na = v[3]; L.ang[0] = v[4]; L.ang[1] = v[5]; L.ang[2] = v[6];
    } else if (!strcmp(cmd, "pic")) {  // type angle side lanes
      int t = 0, a = 0, sd = 0, nl = 0; sscanf(line, "%*s %d %d %d %d", &t, &a, &sd, &nl);
      Guide g; memset(&g, 0, sizeof g);
      g.active = true; g.type = t; g.index = 1; g.angle = a; g.side = sd; g.dist = 300; g.step = 800; strcpy(g.road, "Main"); strcpy(g.distS, "300 m");
      g.nl = nl; for (int i = 0; i < nl; i++) g.lanes[i] = t_lanes[i];
      printf("BEGIN %d %d %d %d\n", t, a, sd, nl);
      drawPicture(hBufA, g, 0, false);
      printf("END\n");
    } else if (!strcmp(cmd, "drop")) {  // x,y ...: dropStraight's result
      static Pt q[kPolyPts]; u32 k = 0; char *s = line + 4, *e;
      while (k < kPolyPts) { long x = strtol(s, &e, 10); if (e == s) break; s = e + 1; long y = strtol(s, &e, 10); s = e; q[k].x = (s16)x; q[k].y = (s16)y; k++; }
      k = dropStraight(q, k);
      printf("DROP");
      for (u32 i = 0; i < k; i++) printf(" %d,%d", q[i].x, q[i].y);
      printf("\n");
    }
    fflush(stdout);
  }
}
'''
LANES_1221 = ['lane 0 0 1000 1 0 0 0', 'lane 1 1 1000 1 0 0 0', 'lane 2 2 90 2 0 90 0']   # the bench's IMG-1221: three lanes, the third turns


def straight(q):
    """indices of points on the line of their neighbours"""
    n = len(q)
    return [i for i in range(n) if (q[i][0] - q[i - 1][0]) * (q[(i + 1) % n][1] - q[i][1]) - (q[i][1] - q[i - 1][1]) * (q[(i + 1) % n][0] - q[i][0]) == 0]


class HudIssue46(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang++'):
            raise unittest.SkipTest('clang++ not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='hud46-')
        d = Path(cls.tmp.name); (d / 'sw').mkdir()
        (d / 'h.cpp').write_text(HARNESS)
        cls.exe = str(d / 'h')
        subprocess.run(['clang++', '-std=c++11', '-w', '-DHUD_FAKE_CLOCK', '-DHUD_SWITCHES="%s/sw/"' % d, '-DHUD_PPS="%s/rg"' % d,
                        '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', cls.exe, str(d / 'h.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_harness(self, lines):
        return subprocess.run([self.exe], input='\n'.join(lines) + '\n', capture_output=True, text=True, timeout=600, check=True).stdout

    def pictures(self, layout):
        cmds = [layout] + LANES_1221
        for t in range(54):
            for a in (-135, -90, -45, 0, 45, 90, 135, 180):
                for sd in (0, 1):
                    cmds += ['pic %d %d %d 0' % (t, a, sd), 'pic %d %d %d 3' % (t, a, sd)]
        pics, cur = {}, None
        for l in self.run_harness(cmds).splitlines():
            if l.startswith('BEGIN'): cur = tuple(int(x) for x in l.split()[1:]); pics[cur] = []
            elif l.startswith('ADD') and cur is not None:
                b = bytes(int(x, 16) for x in l.split()[1:])
                pics[cur].append((b[4], [(int.from_bytes(b[6 + 4 * i:8 + 4 * i], 'big'), int.from_bytes(b[8 + 4 * i:10 + 4 * i], 'big')) for i in range(b[5])]))
        return pics

    def check_layout(self, layout):
        pics = self.pictures(layout)
        self.assertEqual(len(pics), 54 * 8 * 2 * 2)
        bad = [(k, q) for k, polys in pics.items() for kind, q in polys if kind == 3 and (len(q) < 3 or straight(q))]
        self.assertEqual(bad[:3], [], '%s: filled polygons with a point on the line of its neighbours' % layout)
        self.assertTrue(pics[(2, 90, 0, 3)], '%s: the IMG-1221 picture still draws' % layout)
        return pics

    def test_mini_layout(self):
        self.check_layout('mini')

    def test_6wb_layout(self):
        pics = self.check_layout('use6wb')
        outlines = [q for polys in pics.values() for kind, q in polys if kind == 2]
        # outline copies go only with the hud_outline switch since 1.5.2; any that go are closed, corners only
        self.assertTrue(all(q[0] == q[-1] and not straight(q[:-1]) for q in outlines))

    def test_6wa_layout(self):
        self.check_layout('box6wa')

    def test_drop_straight(self):
        out = self.run_harness(['drop 40,40 40,20 80,20 80,60 40,60',            # the emulation's trigger square: its first point goes
                                'drop 40,20 60,20 80,20 80,60 60,60 40,60 40,40',  # points on lines anywhere
                                'drop 40,20 80,20 80,60 40,60',                    # corners only: unchanged
                                'drop 40,20 50,20 60,20',                          # all on one line: nothing left
                                'drop 40,20 80,20 60,20 60,60'])                   # a spike back along the edge
        r = [l.split()[1:] for l in out.splitlines() if l.startswith('DROP')]
        self.assertEqual(r[0], ['40,20', '80,20', '80,60', '40,60'])
        self.assertEqual(r[1], ['40,20', '80,20', '80,60', '40,60'])
        self.assertEqual(r[2], ['40,20', '80,20', '80,60', '40,60'])
        self.assertLess(len(r[3]), 3)
        self.assertFalse(straight([tuple(int(v) for v in p.split(',')) for p in r[4]]) if len(r[4]) >= 3 else False)


if __name__ == '__main__':
    unittest.main()
