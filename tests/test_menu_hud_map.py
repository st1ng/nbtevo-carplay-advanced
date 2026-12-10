"""1.6.0: "HUD settings" - the HUD map's size, colours, scale and detail rewrite their own fields of hud_video / alt_screen (or the
.off copies while the map is off), and the menu reads them back. The block of cpm.cpp is compiled on the host against a temporary
folder; the menu XMLs: the map and tester rows in the full menu only."""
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
void fileWrite(const char *path, const char *text) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666); if (fd < 0) return; long w = write(fd, text, strLen(text)); (void)w; close(fd); }
const char *const kHudVideoAlt = "248 116 2 1 2 16 1 300 10";
const char *const kHudVideoDef = "248 116 64 0 0 438 0 1 40";
BLOCK
static void cat(const char *name) { std::string p = g_dir + "/" + name; FILE *f = fopen(p.c_str(), "r"); char b[128] = {0}; if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); printf("%s=%s\n", name, b); } else printf("%s=-\n", name); }
int main(int argc, char **argv) {
  g_dir = argv[1];
  int size = atoi(argv[2]), col = atoi(argv[3]), dpi = atoi(argv[4]), det = atoi(argv[5]);
  if (size >= 0) mapApply(size, col, dpi, det);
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

    def run_in(self, d, *a):
        out = subprocess.run([self.exe, str(d), *map(str, a)], capture_output=True, text=True, check=True).stdout
        return dict(l.split('=', 1) if '=' in l else ('levels', l.split(' ', 1)[1]) for l in out.splitlines())

    def test_defaults_with_no_files(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, -1, 0, 0, 0)
            self.assertEqual(r['levels'], '0 0 2 0')  # normal, 64 colours, 300 dpi, 1x: what the map's first switch-on writes
            self.assertEqual(r['hud_video'], '-')

    def test_full_hud_2x_with_the_map_off(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 1, 2, 2, 2)  # full HUD, all colours, 300 dpi, 2x
            self.assertEqual(r['hud_video'], '-')  # the map stays off: the settings go to the put-away copies
            self.assertEqual(r['hud_video.off'], '408 119 0 -158 0 438 0 1 40')
            self.assertEqual(r['alt_screen.off'], '816 240 2 1 2 16 1 600 10')  # the iPhone: twice the size, twice the dpi
            self.assertEqual(r['levels'], '1 2 2 2')
            self.assertEqual((self.prefs / 'bmp_colours').read_text(), '1')  # no cut in clusterhud either

    def test_hand_numbers_kept(self):
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'hud_video').write_text('248 116 32 0 3 2002 1 1 25 0\n')
            Path(d, 'alt_screen').write_text('248 116 2 1 2 8 1 200 15\n')
            r = self.run_in(d, 0, 1, 0, 1)  # normal, 128, 100 dpi, 1.5x
            self.assertEqual(r['hud_video'], '248 116 128 0 3 2002 1 1 25')  # y, seg, tx, keep stay
            self.assertEqual(r['alt_screen'], '372 174 2 1 2 8 1 150 15')    # MB and maxFPS stay
            self.assertEqual(r['levels'], '0 1 0 1')

    def test_cluster_map(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_in(d, 2, 0, 2, 0)  # the cluster's picture-in-picture (G30 / Supra), 64 colours, 300 dpi, 1x
            self.assertEqual(r['hud_video.off'], '800 480 64 0 0 438 0 1 40 1')  # display 1
            self.assertEqual(r['alt_screen.off'], '800 480 2 1 2 16 1 300 10')
            self.assertEqual(r['levels'].split()[0], '2')
            r = self.run_in(d, 0, 0, 2, 0)  # back to the HUD: display 0 again
            self.assertEqual(r['hud_video.off'], '248 116 64 0 0 438 0 1 40')

    def test_full_menu_only(self):
        def app(f):
            t = (ROOT / 'plugin' / f).read_text()
            return ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
        full = [c.get('action') for c in app('CarPlayMenu.xml').find("hmiStates/hmiState[@id='81']/components")]
        hud = [c.get('action') for c in app('CarPlayMenu-hud.xml').find("hmiStates/hmiState[@id='81']/components")]
        self.assertEqual(full[:5], ['158', '170', '186', '202', '218'])  # map size, colours, scale, detail, covers the arrow
        self.assertEqual(full[-1], '222')                                 # tester options last
        self.assertEqual(hud, ['92', '84', '88', '108'])                  # the HUD-only menu: the effects only


if __name__ == '__main__':
    unittest.main()
