"""1.6.0: "HUD settings" - the HUD map's size, colours, scale and detail rewrite their own fields of hud_video / alt_screen (or the
.off copies while the map is off), and the menu reads them back. The block of cpm.cpp is compiled on the host against a temporary
folder; the menu XMLs: the map and tester rows in both menus (1.6.0), the zoom tester row in the full one only."""
import re, subprocess, tempfile, unittest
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
static std::string g_dir, g_prefs;
#define kCfgDir g_dir.c_str()
#define kChsPrefs_override g_prefs.c_str()
u32 strLen(const char *s) { return (u32)strlen(s); }
bool flagGet(const char *p) { int fd = open(p, 0); if (fd < 0) return false; close(fd); return true; }
void logLine(const char *) {}
bool brandMini() { return getenv("TEST_MINI") != 0; }
void fileWrite(const char *path, const char *text) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666); if (fd < 0) return; long w = write(fd, text, strLen(text)); (void)w; close(fd); }
const char *const kHudVideoAlt = "248 116 2 1 2 16 1 300 25";
const char *const kHudVideoDef = "248 116 0 0 0 438 0 1 40";
BLOCK
static void cat(const char *name) { std::string p = g_dir + "/" + name; FILE *f = fopen(p.c_str(), "r"); char b[128] = {0}; if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); printf("%s=%s\n", name, b); } else printf("%s=-\n", name); }
int main(int argc, char **argv) {
  g_dir = argv[1];
  int size = atoi(argv[2]), col = atoi(argv[3]), dpi = atoi(argv[4]), det = atoi(argv[5]);
  if (size >= 0) mapApply(size, col, dpi, det);
  if (size == -2) dpiFollow();
  if (size == -3) fpsFollow();
  if (size == -4) someipFollow();
  int s, c, d, e; mapLevels(s, c, d, e);
  printf("levels %d %d %d %d\n", s, c, d, e);
  cat("hud_video"); cat("hud_video.off"); cat("alt_screen"); cat("alt_screen.off");
  return 0;
}
'''


class MenuHudMap(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        block = cpm[cpm.index('struct Pick {'):cpm.index('void pickTick(')]
        i = cpm.index('bool profileLine(const char *text, const char *key, const char **val) {')
        block = cpm[i:cpm.index('\nbool clusterArrows()', i)] + '\n' + block  # car_profile's reader (someipCar)
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        prefs = d / 'prefs'
        block = block.replace('"/var/opt/hmi/data/rw/clusterhud/prefs"', '"%s"' % prefs)
        (d / 'm.cpp').write_text(MAIN.replace('BLOCK', block))
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-o', cls.exe, str(d / 'm.cpp')],
                       check=True)
        cls.prefs = prefs

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_in(self, d, *a, mini=False):
        env = dict(__import__('os').environ)
        env.pop('TEST_MINI', None)
        if mini:
            env['TEST_MINI'] = '1'
        out = subprocess.run([self.exe, str(d), *map(str, a)], capture_output=True, text=True, check=True, env=env).stdout
        return dict(l.split('=', 1) if '=' in l else ('levels', l.split(' ', 1)[1]) for l in out.splitlines())

    def test_defaults_with_no_files(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, -1, 0, 0, 0)
            self.assertEqual(r['levels'], '0 2 2 0')  # normal, all colours (2.0.0-beta.8), 300 dpi, 1x: what the map's first switch-on writes
            self.assertEqual(r['hud_video'], '-')

    def test_full_hud_2x_with_the_map_off(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 1, 2, 2, 4)  # full HUD, all colours, 300 dpi, 2x
            self.assertEqual(r['hud_video'], '-')  # the map stays off: the settings go to the put-away copies
            self.assertEqual(r['hud_video.off'], '408 119 0 -158 0 438 0 1 40')
            self.assertEqual(r['alt_screen.off'], '816 240 2 1 2 16 1 600 10')  # the iPhone: twice the size, twice the dpi
            self.assertEqual(r['levels'], '1 2 2 4')
            self.assertEqual((self.prefs / 'bmp_colours').read_text(), '1')  # no cut in clusterhud either

    def test_bit_cuts(self):
        with tempfile.TemporaryDirectory() as d:
            for col, bits in ((3, '3 4 3'), (4, '4 4 3')):  # 1024, 2048: no count cut, clusterhud's bits a channel
                r = self.run_in(d, 0, col, 2, 0)
                self.assertEqual(r['levels'], '0 %d 2 0' % col)
                self.assertEqual(r['hud_video.off'], '248 116 0 0 0 438 0 1 40')
                self.assertEqual((self.prefs / 'bmp_colours').read_text(), '1')
                self.assertEqual((self.prefs / 'bmp_bits').read_text(), bits)
            r = self.run_in(d, 0, 2, 2, 0)  # All colours: clusterhud's own default (4096 on the 6WB)
            self.assertEqual(r['levels'], '0 2 2 0')
            self.assertFalse((self.prefs / 'bmp_bits').exists())

    def test_hand_numbers_kept(self):
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'hud_video').write_text('248 116 32 0 3 2002 1 1 25 0\n')
            Path(d, 'alt_screen').write_text('248 116 2 1 2 8 1 200 15\n')
            r = self.run_in(d, 0, 1, 2, 2)  # normal, 128, 300 dpi (the only one since 2.0.0-rc.1), 1.5x
            self.assertEqual(r['hud_video'], '248 116 128 0 3 2002 1 1 25')  # y, seg, tx, keep stay
            self.assertEqual(r['alt_screen'], '372 174 2 1 2 8 1 450 15')    # MB and maxFPS stay
            self.assertEqual(r['levels'], '0 1 2 2')

    def test_retired_dpi_back_to_300(self):
        # 2.0.0-rc.1: the "Map scale" page that picked 100 / 200 dpi is gone; dpiFollow (HMI start) puts its values back on 300
        # times the detail, a dpi set by hand stays, and nothing is written without a map set up
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, -2, 0, 0, 0)
            self.assertEqual(r['alt_screen'], '-')
            self.assertEqual(r['alt_screen.off'], '-')
            Path(d, 'hud_video').write_text('248 116 0 0 0 438 0 1 40')
            for alt, want in (('248 116 2 1 2 16 1 200 25', '248 116 2 1 2 16 1 300 25'),   # Medium, 1x
                              ('372 174 2 1 2 16 1 150 25', '372 174 2 1 2 16 1 450 25'),   # Small, 1.5x
                              ('248 116 2 1 2 16 1 300 25', '248 116 2 1 2 16 1 300 25'),   # already 300
                              ('248 116 2 1 2 16 1 250 25', '248 116 2 1 2 16 1 250 25')):  # by hand: stays
                Path(d, 'alt_screen').write_text(alt)
                r = self.run_in(d, -2, 0, 0, 0)
                self.assertEqual(r['alt_screen'], want, alt)
                self.assertEqual(r['levels'].split()[2], '2')

    def test_frame_rate_follows_the_car(self):
        # 2.0.0-rc.1: Map settings > Frame rate defaults to 10 on a MOST car and 25 on a SOME/IP one (car_profile's transport=, else
        # someip=, else the installer's cluster choice "kombi"); fpsFollow (HMI start) moves a never-picked alt_screen there, a pick
        # (map_fps_picked) stays, nothing is written without a map set up
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, -3, 0, 0, 0)
            self.assertEqual(r['alt_screen'], '-')
            Path(d, 'hud_video').write_text('248 116 0 0 0 438 0 1 40')
            for profile, cluster, want in ((None, None, 10), ('family=mini-f5x-hud\ntransport=most\n', None, 10),
                                           ('family=g30-high\ntransport=someip\n', None, 25), ('family=\ntransport=\nsomeip=1\n', None, 25),
                                           (None, 'kombi\n', 25), (None, 'both\n', 10), ('transport=most\n', 'kombi\n', 10)):
                for f in ('car_profile', 'cluster'):
                    Path(d, f).unlink(missing_ok=True)
                if profile:
                    Path(d, 'car_profile').write_text(profile)
                if cluster:
                    Path(d, 'cluster').write_text(cluster)
                Path(d, 'alt_screen').write_text('248 116 2 1 2 16 1 300 25')
                r = self.run_in(d, -3, 0, 0, 0)
                self.assertEqual(r['alt_screen'], '248 116 2 1 2 16 1 300 %d' % want, (profile, cluster))
            Path(d, 'cluster').unlink()
            Path(d, 'map_fps_picked').write_text('1')
            Path(d, 'alt_screen').write_text('248 116 2 1 2 16 1 300 25')
            self.assertEqual(self.run_in(d, -3, 0, 0, 0)['alt_screen'], '248 116 2 1 2 16 1 300 25')  # picked: stays

    def test_most_settings_off_on_someip(self):
        # HUD mode, HUD colours and Map scale are MOST settings: on a SOME/IP car someipFollow (HMI start) puts Full HUD, a colour count
        # and a scale back on Normal, all colours, 1x; a MOST car keeps them
        with tempfile.TemporaryDirectory() as d:
            self.run_in(d, 1, 0, 2, 2)  # Full HUD, 64 colours, 1.5x
            before = self.run_in(d, -1, 0, 0, 0)
            self.assertEqual(before['levels'], '1 0 2 2')
            Path(d, 'car_profile').write_text('family=mini-f5x-hud\ntransport=most\n')
            self.assertEqual(self.run_in(d, -4, 0, 0, 0)['levels'], '1 0 2 2')
            Path(d, 'car_profile').write_text('family=g30-high\ntransport=someip\n')
            r = self.run_in(d, -4, 0, 0, 0)
            self.assertEqual(r['levels'], '0 2 2 0')
            self.assertEqual(r['alt_screen.off'].split()[:2], ['248', '116'])
            self.assertEqual(self.run_in(d, -4, 0, 0, 0), r)  # nothing more to do

    def test_quarter_steps(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 0, 0, 2, 1)  # normal, 64 colours, 300 dpi, 1.25x
            self.assertEqual(r['alt_screen.off'], '310 146 2 1 2 16 1 375 10')
            self.assertEqual(r['levels'], '0 0 2 1')
            r = self.run_in(d, 0, 0, 2, 3)  # 1.75x
            self.assertEqual(r['alt_screen.off'], '434 204 2 1 2 16 1 525 10')
            self.assertEqual(r['levels'], '0 0 2 3')

    def test_cluster_map(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 2, 0, 2, 0)  # the cluster's picture-in-picture (G30 / Supra), 64 colours, 300 dpi, 1x
            self.assertEqual(r['hud_video.off'], '800 480 64 0 0 438 0 1 40 1')  # display 1
            self.assertEqual(r['alt_screen.off'], '800 480 2 1 2 16 1 300 10')
            self.assertEqual(r['levels'].split()[0], '2')
            r = self.run_in(d, 0, 0, 2, 0)  # back to the HUD: display 0 again
            self.assertEqual(r['hud_video.off'], '248 116 64 0 0 438 0 1 40')

    def test_cluster_map_takes_the_clusters_box(self):
        # map_area (the player saw the MINI digital's 356 x 144 junction view): the iPhone is told that box, not 800 x 480
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'map_area').write_text('356 144\n')
            Path(d, 'cluster_map_full').write_text('1')  # HUD mode Full HUD: the whole box (Normal: test_mini_cluster_map_size)
            r = self.run_in(d, 2, 0, 2, 2)  # the cluster, 64 colours, 300 dpi, 1.5x
            self.assertEqual(r['hud_video.off'], '356 144 64 0 0 438 0 1 40 1')
            self.assertEqual(r['alt_screen.off'], '534 216 2 1 2 16 1 450 10')
            self.assertEqual(r['levels'], '2 0 2 2')
            r = self.run_in(d, 0, 0, 2, 2)  # the HUD ignores it
            self.assertEqual(r['hud_video.off'], '248 116 64 0 0 438 0 1 40')
            Path(d, 'map_area').write_text('9999 1\n')  # nonsense: the 800 x 480 default
            r = self.run_in(d, 2, 0, 2, 0)
            self.assertEqual(r['hud_video.off'], '800 480 64 0 0 438 0 1 40 1')

    def test_full_hud_takes_the_huds_box(self):
        # hud_area (the player saw clusterhud's extended box): Full HUD is drawn there and the iPhone told its size. The 6WB's
        # 250 x 116 at (-66,-27) (issue #89; 0x2C at its bottom right) -> 248 x 116 there; the F54's box repeats its old numbers
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'hud_area').write_text('250 116 -66 -27\n')
            r = self.run_in(d, 1, 0, 2, 0)  # Full HUD, 64 colours, 300 dpi, 1x
            self.assertEqual(r['hud_video.off'], '248 116 64 -66 -27 438 0 1 40')
            self.assertEqual(r['alt_screen.off'], '248 116 2 1 2 16 1 300 10')
            self.assertEqual(r['levels'], '1 0 2 0')
            r = self.run_in(d, 1, 0, 2, 4)  # 2x: the iPhone twice the box, drawn at the box
            self.assertEqual(r['alt_screen.off'], '496 232 2 1 2 16 1 600 10')
            r = self.run_in(d, 0, 0, 2, 0)  # Normal: back to (0, 0)
            self.assertEqual(r['hud_video.off'], '248 116 64 0 0 438 0 1 40')
            Path(d, 'hud_area').write_text('410 119 -158 0\n')  # the F54
            r = self.run_in(d, 1, 0, 2, 0)
            self.assertEqual(r['hud_video.off'], '408 119 64 -158 0 438 0 1 40')
            self.assertEqual(r['alt_screen.off'], '408 120 2 1 2 16 1 300 10')
            Path(d, 'hud_area').write_text('9999 1 5 5\n')  # nonsense: the F54's numbers
            r = self.run_in(d, 1, 0, 2, 0)
            self.assertEqual(r['hud_video.off'], '408 119 64 -158 0 438 0 1 40')

    def test_mini_cluster_map_size(self):
        # 2.0.0-beta.10: a MINI tells the iPhone the MINI digital's box from the first start (not the G30's 800 x 480, which the player
        # fitted into a 240 x 144 far view); HUD mode Normal = 112 rows (above the mileage row), Full HUD = the whole 356 x 144
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 2, 0, 2, 0, mini=True)
            self.assertEqual(r['hud_video.off'], '356 112 64 0 0 438 0 1 40 1')
            self.assertEqual(r['alt_screen.off'], '356 112 2 1 2 16 1 300 10')
            Path(d, 'cluster_map_full').write_text('1')
            r = self.run_in(d, 2, 0, 2, 2, mini=True)
            self.assertEqual(r['hud_video.off'], '356 144 64 0 0 438 0 1 40 1')
            self.assertEqual(r['alt_screen.off'], '534 216 2 1 2 16 1 450 10')
            self.assertEqual(r['levels'], '2 0 2 2')
            Path(d, 'map_area').write_text('356 144\n')  # the box seen by the player: the same, and Normal shortens it as well
            Path(d, 'cluster_map_full').unlink()
            r = self.run_in(d, 2, 0, 2, 0)
            self.assertEqual(r['hud_video.off'], '356 112 64 0 0 438 0 1 40 1')
            r = self.run_in(d, 0, 0, 2, 0, mini=True)  # the HUD: its own sizes
            self.assertEqual(r['hud_video.off'], '248 116 64 0 0 438 0 1 40')

    def test_map_rows_on_both_display_pages(self):
        # 2.0: the map settings are rows of the display pages (Cluster 783, HUD 788), after the mode radios and the arrows' rows; the
        # map page 81, its opt-in (524) and its four place radios are gone
        def app(f):
            t = (ROOT / 'plugin' / f).read_text()
            return ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
        a = app('CarPlayMenu.xml')
        self.assertIsNone(a.find("hmiStates/hmiState[@id='81']"))
        for page in ('783', '788'):
            acts = [c.get('action') for c in a.find("hmiStates/hmiState[@id='%s']/components" % page) if c.get('action')]
            self.assertEqual(acts[-8:], ['565', '158', '202', '170', '671', '218', '266', '757'], page)  # 2.0.0-rc.1: Frame rate after HUD colours
            self.assertNotIn('186', acts, page)  # the old Map scale (the dpi): retired in 2.0.0-rc.1
            for gone in ('524', '154', '254', '262', '740'):
                self.assertNotIn(gone, acts, page)
        main = [c.get('action') for c in a.find("hmiStates/hmiState[@id='20']/components")]
        self.assertEqual([x for x in main if x][1:3], ['782', '787'])      # after Full-screen: Cluster >, HUD >
        cpp = (ROOT / 'src' / 'cpm.cpp').read_text()
        self.assertNotIn('kActMapUse', cpp)
        self.assertNotIn('kMapGated', cpp)

CARD_MAIN = r"""
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
typedef unsigned u32;
static std::string g_dir;
#define kCfgDir g_dir.c_str()
u32 strLen(const char *s) { return (u32)strlen(s); }
void logLine(const char *) {}
void fileWrite(const char *path, const char *text) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666); if (fd < 0) return; long w = write(fd, text, strLen(text)); (void)w; close(fd); }
int numsRead(const char *path, int *v, int cap) { FILE *f = fopen(path, "r"); if (!f) return -1; int n = 0; while (n < cap && fscanf(f, "%d", &v[n]) == 1) n++; fclose(f); return n; }
bool fullHudPicked() { return getenv("TEST_FULL") != 0; }
CONSTS
BLOCK
int main(int argc, char **argv) {
  g_dir = argv[1];
  urlFor(atoi(argv[2]));
  return 0;
}
"""


class MenuGuidanceUrl(unittest.TestCase):
    """2026-12-11: each place writes its own URL for the iPhone; Guidance in HUD by "Guidance settings" (hud_guidance_mode)."""
    MAP = 'maps:/car/instrumentcluster/map?showETA=no&maneuverLayout=topAligned&showSpeedLimit=no'
    CARD = 'maps:/car/instrumentcluster/instructioncard'
    GUIDE = 'maps:/car/instrumentcluster?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=no'
    CLUSTER = 'maps:/car/instrumentcluster/map'  # the plain map URL Klepic95's G-series build asks for

    @classmethod
    def setUpClass(cls):
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        consts = '\n'.join(l for l in cpm.splitlines()
                           if l.startswith(('const char *const kHudVideoUrl', 'const char *const kCardUrl', 'const char *const kGuideUrl',
                                             'const char *const kFullHudUrl', 'const char *const kClusterMapUrl')))
        guide = cpm[cpm.index('int guideMode() {'):]
        guide = guide[:guide.index('\n}\n') + 3]
        block = guide + cpm[cpm.index('void urlFor(int k)'):cpm.index('// ---- "HUD settings"')]
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'c.cpp').write_text(CARD_MAIN.replace('CONSTS', consts).replace('BLOCK', block))
        cls.exe = str(d / 'c')
        subprocess.run(['c++', '-std=c++11', '-Wall', '-o', cls.exe, str(d / 'c.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def url(self, d, k, mode=None, full=False):
        if mode is not None:
            Path(d, 'hud_guidance_mode').write_text('%d\n' % mode)
        env = dict(__import__('os').environ)
        env.pop('TEST_FULL', None)
        if full:
            env['TEST_FULL'] = '1'
        subprocess.run([self.exe, str(d), str(k)], check=True, env=env)
        return Path(d, 'alt_screen_url').read_text()

    def test_full_hud_asks_the_guidance_view(self):
        # Map in HUD with HUD mode Full HUD: map with the turn card in the top left corner (above the F54's speed box)
        full = 'maps:/car/instrumentcluster?showETA=no&maneuverLayout=leftAligned&showSpeedLimit=no'
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(self.url(d, 0, full=True), full)
            self.assertEqual(self.url(d, 0), self.MAP)            # Normal: the map
            self.assertEqual(self.url(d, 1, full=True), self.CLUSTER)  # Map in cluster: the plain map, not the HUD's
            self.assertEqual(self.url(d, 2, 1, full=True), self.CARD)  # Guidance in HUD keeps its own
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        self.assertIn('urlFollow();', cpm[cpm.index('void mapAreaFollow() {'):])

    def test_each_place_its_url(self):
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'alt_screen_url').write_text('maps:/hand-written')
            self.assertEqual(self.url(d, 0), self.MAP)            # Map in HUD
            self.assertEqual(self.url(d, 1), self.CLUSTER)        # Map in cluster: the plain map
            self.assertEqual(self.url(d, 2), self.GUIDE)          # Guidance in HUD, no mode yet: with map
            self.assertEqual(self.url(d, 2, 0), self.GUIDE)       # with map
            self.assertEqual(self.url(d, 2, 1), self.CARD)        # Apple Maps mode: the card alone
            self.assertEqual(self.url(d, 2, 2), self.GUIDE)       # Waze mode: the bar over the map, the player crops it

    def test_apple_and_waze_modes_force_black(self):
        # 2026-12-11: Apple Maps / Waze mode need the dark appearance: the menu writes hud_black_forced, greys "Force HUD black" (269)
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        ticks = cpm[cpm.index('void mapTicks() {'):]
        ticks = ticks[:ticks.index('\n}\n')]
        self.assertIn('bool forced = on && card && guideMode() != 0;', ticks)
        self.assertIn('hud_black_forced', ticks)
        self.assertIn('const unsigned kRowsBlack[] = { 269, 903 };', cpm)  # on the HUD and the Cluster page (2.0)
        alt = (ROOT / 'src' / 'altscreen.h').read_text()
        self.assertNotIn('flag_set("hud_black")) ', alt)
        self.assertIn('return flag_set("hud_black") || flag_set("hud_black_forced");', alt)
        self.assertEqual(alt.count('flag_set("hud_black")'), 1)  # only inside as_black_on

    def test_guidance_settings_page(self):
        t = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
        app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
        rows = [(c.tag, c.get('action')) for c in app.find("hmiStates/hmiState[@id='567']/components")]
        self.assertEqual(rows, [('radiobutton', '569'), ('radiobutton', '573'), ('radiobutton', '577')])
        # 2.0: "Guidance settings >" is the first row of Native guidance on both display pages, before the map rows
        for page in ('783', '788'):
            rows = [(c.tag, c.get('action')) for c in app.find("hmiStates/hmiState[@id='%s']/components" % page)]
            self.assertEqual(rows[rows.index(('button', '565')) + 1][0], 'label', page)   # then the header "Map settings"

if __name__ == '__main__':
    unittest.main()
