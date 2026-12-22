"""2.0: the menu's display pages "Cluster >" and "HUD >" - one mode each (Turn-by-turn arrows / Map / Native guidance / Off), the mode's
rows shown under it. The mode block of cpm.cpp (dispMode, modeTicks, modeSet) is compiled on the host with the switches it reads and
writes stubbed: what each mode switches, the one map player, the mode a car that updates gets from its switches, the rows shown,
and dispForCar: no Cluster arrows on the plain MINI cluster (car_profile), a page left with Off alone hidden."""
import os, re, subprocess, tempfile, unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

MAIN = r'''
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
namespace bmw { struct Parcel; }
typedef unsigned u32;
static std::string g_dir;
#define kCfgDir g_dir.c_str()
u32 strLen(const char *s) { return (u32)strlen(s); }
bool flagGet(const char *p) { int fd = open(p, 0); if (fd < 0) return false; close(fd); return true; }
void fileWrite(const char *path, const char *text) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666); if (fd < 0) return; long w = write(fd, text, strLen(text)); (void)w; close(fd); }
void logLine(const char *s) { printf("log %s\n", s); }
static int fileNum(const char *name, int def) { std::string p = g_dir + "/" + name; FILE *f = fopen(p.c_str(), "r"); int v = def; if (f) { if (fscanf(f, "%d", &v) != 1) v = def; fclose(f); } return v; }
struct Pick { unsigned action, model; const char *word, *label; };
enum { OPT_HUD, OPT_N };
struct Option { bool on; } g_options[OPT_N];
bool toggle(int i) { g_options[i].on = !g_options[i].on; printf("hud_guidance %d\n", (int)g_options[i].on); return true; }
// the map player's switches: hud_video (present = on), hud_map_mode, and the size level (2 = the cluster) as mapLevels gives it
void mapLevels(int &size, int &col, int &dpi, int &det) { size = fileNum("test_size", 0); col = dpi = det = 0; }
int mapMode() { return fileNum("hud_map_mode", 0); }
void mapModeSet(int k) { char b[4] = { (char)('0' + k), '\n', 0, 0 }; fileWrite((g_dir + "/hud_map_mode").c_str(), b); }
bool mapUse(int k, bool on, bool) {
  printf("map %d %d\n", k, (int)on);
  std::string v = g_dir + "/hud_video";
  if (on) { fileWrite(v.c_str(), "1\n"); fileWrite((g_dir + "/test_size").c_str(), k == 1 || k == 3 ? "2\n" : "0\n"); }
  else unlink(v.c_str());
  return on;
}
const int kHideCap = 128;
unsigned g_hide[kHideCap];
int g_hideN;
const unsigned kRowsDisp[] = { 781, 786 };
const unsigned kRowsSetSep[] = { 513 };
bool rowHidden(unsigned id) {
  for (int j = 0; j < g_hideN; j++) if (g_hide[j] == id) return true;
  const char *h = getenv("TEST_HIDDEN"); char b[16]; snprintf(b, sizeof b, " %u ", id); return h && strstr(h, b);
}
void rowsShow(const unsigned *ids, u32 n, bool on) { for (u32 j = 0; j < n; j++) printf("row %u %d\n", ids[j], (int)(on && !rowHidden(ids[j]))); }
// the car's transport as cpm.cpp's someipCar reads it (car_profile's transport=someip; its other sources are test_menu_hud_map's)
bool someipCar() { std::string p = g_dir + "/car_profile"; FILE *f = fopen(p.c_str(), "r"); char b[512] = {0}; if (!f) return false; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; return strstr(b, "transport=someip") != 0; }
struct App { void updateModel(unsigned m, bool on) { printf("model %u %d\n", m, (int)on); } } g_obj, *g_app = &g_obj;
BLOCK
int main(int argc, char **argv) {
  g_dir = argv[1];
  g_options[OPT_HUD].on = getenv("TEST_HUD") != 0;
  if (argc > 3)
    modeSet(atoi(argv[2]), atoi(argv[3]));
  else if (argc > 2) {  // "car": start as appOnInit does after rowsForCar
    dispForCar();
    modeTicks();
  } else
    modeTicks();
  for (int d = 0; d < DISP_N; d++)
    printf("mode %d %d\n", d, dispMode(d));
  return 0;
}
'''

ARROWS, MAP, GUIDE, OFF = range(4)
CLUSTER, HUD = 0, 1


class DisplayModes(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        block = cpm[cpm.index('// ---- 2.0: "Cluster >" and "HUD >"'):cpm.index('// "Touchpad sensitivity": one of the radio buttons')]
        cls.cpm = cpm
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN.replace('BLOCK', block))
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++11', '-Wall', '-o', cls.exe, str(d / 'm.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_in(self, d, *a, hud=False, hidden=()):
        env = dict(os.environ)
        env.pop('TEST_HUD', None)
        if hud:
            env['TEST_HUD'] = '1'
        env['TEST_HIDDEN'] = ' %s ' % ' '.join(map(str, hidden))
        out = subprocess.run([self.exe, str(d), *map(str, a)], capture_output=True, text=True, check=True, env=env).stdout.splitlines()
        r = {'mode': {}, 'row': {}, 'model': {}, 'map': [], 'hud': None, 'log': []}
        for l in out:
            k, _, v = l.partition(' ')
            if k == 'mode':
                d_, m = v.split()
                r['mode'][int(d_)] = int(m)
            elif k in ('row', 'model'):
                i, on = v.split()
                r[k][int(i)] = on == '1'
            elif k == 'map':
                r['map'].append(tuple(map(int, v.split())))
            elif k == 'hud_guidance':
                r['hud'] = v == '1'
            elif k == 'log':
                r['log'].append(v)
        return r

    def files(self, d):
        return {p.name: p.read_text().strip() for p in Path(d).iterdir()}

    def test_a_car_that_updates_keeps_what_it_had(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(self.run_in(d)['mode'], {CLUSTER: OFF, HUD: OFF})              # nothing on
            self.assertEqual(self.run_in(d, hud=True)['mode'], {CLUSTER: ARROWS, HUD: ARROWS})  # the arrows: both displays
            Path(d, 'hud_video').write_text('1\n')
            Path(d, 'hud_map_mode').write_text('2\n')                                       # guidance in the HUD
            self.assertEqual(self.run_in(d, hud=True)['mode'], {CLUSTER: ARROWS, HUD: GUIDE})
            Path(d, 'hud_map_mode').write_text('1\n')
            Path(d, 'test_size').write_text('2\n')                                          # the map in the cluster
            self.assertEqual(self.run_in(d)['mode'], {CLUSTER: MAP, HUD: OFF})

    def test_the_switches_win_over_a_stale_file(self):
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'hud_mode_hud').write_text('map\n')                                     # but no map player on
            Path(d, 'hud_mode_cluster').write_text('off\n')
            self.assertEqual(self.run_in(d, hud=True)['mode'], {CLUSTER: OFF, HUD: ARROWS})
            self.assertEqual(self.run_in(d)['mode'], {CLUSTER: OFF, HUD: OFF})              # hud_guidance off: nothing

    def test_arrows_off_per_display(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, CLUSTER, OFF, hud=True)
            self.assertEqual(self.files(d)['hud_mode_cluster'], 'off')
            self.assertEqual(self.files(d)['hud_mode_hud'], 'arrows')
            self.assertIsNone(r['hud'])                                                      # hud_guidance stays on
            self.assertEqual(r['mode'], {CLUSTER: OFF, HUD: ARROWS})
            r = self.run_in(d, HUD, OFF, hud=True)
            self.assertEqual(r['hud'], False)                                                # both off: no librghook
            self.assertEqual(self.files(d)['hud_mode_hud'], 'off')

    def test_map_moves_the_one_player(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, HUD, MAP)
            self.assertEqual(r['map'], [(0, 1)])                                             # map in the HUD (hud_map_mode 0)
            self.assertEqual(r['hud'], True)                                                 # librghook on: guiding, arrows near turns
            self.assertEqual(r['mode'], {CLUSTER: OFF, HUD: MAP})
            r = self.run_in(d, CLUSTER, GUIDE, hud=True)
            self.assertEqual(r['map'], [(3, 1)])                                             # guidance in the cluster
            self.assertEqual(r['mode'], {CLUSTER: GUIDE, HUD: ARROWS})                       # the HUD falls back to its arrows
            self.assertIn('one map player', r['log'][-1])
            self.assertEqual(self.files(d)['hud_map_mode'], '3')
            r = self.run_in(d, CLUSTER, ARROWS, hud=True)
            self.assertEqual(r['map'], [(3, 0)])                                             # no display left with the player: off
            self.assertEqual(r['mode'], {CLUSTER: ARROWS, HUD: ARROWS})

    def test_fallback_off_where_the_arrows_row_is_hidden(self):
        with tempfile.TemporaryDirectory() as d:
            self.run_in(d, HUD, MAP)
            r = self.run_in(d, CLUSTER, MAP, hud=True, hidden=(807,))                        # the HUD's arrows row (menu_hide)
            self.assertEqual(r['mode'], {CLUSTER: MAP, HUD: OFF})

    def test_only_the_modes_rows_show(self):
        cpp = self.cpm
        table = lambda n: [int(x) for x in re.search(r'%s\[\] = \{([^}]*)\}' % n, cpp).group(1).split(',')]
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, HUD, GUIDE, hud=True)
            for i in table('kRowsGuideH') + table('kRowsMapH'):
                self.assertTrue(r['row'][i], i)
            for i in table('kRowsArrowsH') + table('kRowsGuideC') + table('kRowsMapC'):
                self.assertFalse(r['row'][i], i)
            for i in table('kRowsArrowsC'):
                self.assertTrue(r['row'][i], i)                                              # the cluster: arrows
            self.assertTrue(r['model'][815])                                                 # HUD: Native guidance ticked
            self.assertFalse(r['model'][812])
            r = self.run_in(d, HUD, MAP, hidden=(169,))
            self.assertFalse(r['row'][169])                                                  # a row menu_hide hides stays hidden
            self.assertFalse(r['row'][566])                                                  # Guidance settings: not with Map
            self.assertTrue(r['row'][217])                                                  # Map scale: with Map

    def car(self, profile, hidden=(), hud=True):
        with tempfile.TemporaryDirectory() as d:
            if profile is not None:
                Path(d, 'car_profile').write_text(profile)
            return self.run_in(d, 'car', hud=hud, hidden=hidden)

    def test_no_cluster_arrows_on_the_plain_mini_cluster(self):
        arrows = [int(x) for x in re.search(r'kRowsArrowsC\[\] = \{([^}]*)\}', self.cpm).group(1).split(',')]
        # the app's family, without the cluster_arrows fact (as the installer app writes it now); the map rows are menu_hide's (cluster_pictures 0)
        r = self.car('family=mini-f5x-hud\nsource=clusterhud\nmost=1\ncluster_pictures=0\n', hidden=(794, 797))
        self.assertFalse(r['row'][791])
        for i in arrows:
            self.assertFalse(r['row'][i], i)
        self.assertFalse(r['row'][781])                                                  # Off alone: no Cluster page
        self.assertNotIn(786, r['row'])                                                  # the HUD page stays
        self.assertNotIn(513, r['row'])
        self.assertEqual(r['mode'][CLUSTER], OFF)                                        # not the hidden arrows
        self.assertEqual(r['mode'][HUD], ARROWS)
        self.assertIn('plain MINI cluster', r['log'][0])
        r = self.car('family=mini-f5x-hud\ncluster_arrows=1\n')                          # the app's fact wins over the family
        self.assertTrue(r['row'].get(791, True))
        self.assertFalse(self.car('family=mini-digital\ncluster_arrows=0\n')['row'][791])

    def test_most_map_settings_hidden_on_someip(self):
        # HUD mode, Map scale and HUD colours (both pages) are MOST settings: hidden on a SOME/IP car, even in Map mode; Frame rate stays
        most = (898, 900, 901, 169, 217, 185)
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'car_profile').write_text('family=g30-high\ntransport=someip\n')
            Path(d, 'hud_video').write_text('1')
            r = self.run_in(d, 'car', hud=True)
        for i in most:
            self.assertFalse(r['row'][i], i)
        self.assertTrue(r['row'][678])                                                   # Frame rate (HUD page, Map mode)
        self.assertIn('SOME/IP car', r['log'][0])
        r = self.car('family=mini-f5x-hud\ntransport=most\n')
        self.assertFalse(any('SOME/IP' in l for l in r['log']))

    def test_every_other_cluster_has_arrows(self):
        for profile in (None, '', 'family=\n', 'family=mini-digital\n', 'family=bmw-6wb\n', 'family=g30-mid\n', 'family=supra-mid\n'):
            r = self.car(profile)
            self.assertTrue(r['row'].get(791, True), profile)
            self.assertNotIn(781, r['row'], profile)
            self.assertEqual(r['mode'][CLUSTER], ARROWS, profile)

    def test_both_pages_gone_take_the_separator(self):
        r = self.car('family=mini-f5x-hud\n', hidden=(794, 797, 807, 810, 813))
        self.assertFalse(r['row'][781])
        self.assertFalse(r['row'][786])
        self.assertFalse(r['row'][513])

    def test_tables_match_the_pages(self):
        # every mode's rows are the page's rows, in its order, after the header "Show" and the four radio buttons; the radio buttons'
        # actions and models are kModesC / kModesH
        t = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
        app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
        table = lambda n: [int(x) for x in re.search(r'%s\[\] = \{([^}]*)\}' % n, self.cpm).group(1).split(',')]
        for page, s in (('783', 'C'), ('788', 'H')):
            comps = list(app.find("hmiStates/hmiState[@id='%s']/components" % page))
            self.assertEqual([int(c.get('id')) for c in comps[1:5]], table('kRowsMode' + s))
            modes = re.search(r'kModes%s\[MODE_N\] = \{(.*?)\};' % s, self.cpm, re.S).group(1)
            pairs = [(int(a), int(m)) for a, m in re.findall(r'\{ (\d+), (\d+), "', modes)]
            self.assertEqual([(int(c.get('action')), int(c.get('model'))) for c in comps[1:5]], pairs)
            self.assertEqual([int(c.get('id')) for c in comps[5:]], table('kRowsArrows' + s) + table('kRowsGuide' + s) + table('kRowsMap' + s))


if __name__ == '__main__':
    unittest.main()
