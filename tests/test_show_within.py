"""1.5.3: the menu's "Show directions" (Always / Within 100 / 200 / 500 m / 1 km, switch file hud_show_within): the directions are
drawn only when the next maneuver is that close.
  * within.h itself: the threshold, the quarter more before a shown maneuver goes again (no blinking at the threshold), a new maneuver
    starting hidden, the file's number and the values that count as Always;
  * hud.h (MOST HUDTerminal), on test_hud_6wb_path.py's harness: the file read, nothing drawn while far, the picture drawn when near,
    the terminal cleared when the maneuver moves away again or the next one comes, and Always (no file, 0) as before;
  * the menu: both XMLs have the page with the five radio buttons, cpm.cpp's table writes the numbers within.h reads.
The KOMBI path (rgkombi.cpp) is in test_rgkombi.py (test_show_directions_within*)."""
import re
import shutil
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

from test_hud_6wb_path import HARNESS

ROOT = Path(__file__).resolve().parents[1]

GATE = r'''
#include <cstdio>
#include <cstring>
#include "within.h"
int main() {
  within::Gate g; memset(&g, 0, sizeof g);
  char line[128];
  while (fgets(line, sizeof line, stdin)) {
    unsigned a = 0, b = 0;
    if (sscanf(line, "set %u", &a) == 1) printf("SET %d %u\n", g.set(a), g.metres);
    else if (sscanf(line, "show %u %u", &a, &b) == 2) printf("%d\n", g.show(a, b));
    else if (!strncmp(line, "parse ", 6)) { line[strcspn(line, "\n")] = 0; printf("%u\n", within::parse(line + 6, (long)strlen(line + 6))); }
    fflush(stdout);
  }
  return 0;
}
'''


def build(tmp, name, src, *flags):
    if not shutil.which('clang++'):
        raise unittest.SkipTest('clang++ not found')
    (tmp / (name + '.cpp')).write_text(src)
    exe = tmp / name
    subprocess.run(['clang++', '-std=c++11', '-w', *flags, '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', str(exe),
                    str(tmp / (name + '.cpp'))], check=True)
    return exe


def run(exe, *cmds):
    r = subprocess.run([str(exe)], input='\n'.join(cmds) + '\n', capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stderr
    return r.stdout.splitlines()


class Gate(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='within-')
        cls.exe = build(Path(cls.tmp.name), 'g', GATE)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def shows(self, metres, steps):
        out = run(self.exe, 'set %d' % metres, *('show %d %d' % s for s in steps))
        return [int(x) for x in out[1:]]

    def test_always(self):
        self.assertEqual(self.shows(0, [(0, 5000), (0, 10), (1, 99999)]), [1, 1, 1])

    def test_threshold(self):
        # 200 m: hidden at 800 and 201, shown from 200 on
        self.assertEqual(self.shows(200, [(0, 800), (0, 201), (0, 200), (0, 120), (0, 0)]), [0, 0, 1, 1, 1])

    def test_no_blinking_at_the_threshold(self):
        # shown at 198: stays through 203 and up to 250 (a quarter more), goes past it, comes back only within 200 again
        self.assertEqual(self.shows(200, [(0, 198), (0, 203), (0, 199), (0, 250), (0, 251), (0, 230), (0, 200)]),
                         [1, 1, 1, 1, 0, 0, 1])

    def test_new_maneuver_starts_hidden(self):
        # after the turn the next maneuver is 230 m on: within the old margin, but it was never shown -> hidden until 200
        self.assertEqual(self.shows(200, [(3, 50), (4, 230), (4, 210), (4, 190)]), [1, 0, 0, 1])

    def test_no_distance_shows(self):
        self.assertEqual(self.shows(500, [(0, 0)]), [1])

    def test_set_and_bounds(self):
        out = run(self.exe, 'set 100', 'set 100', 'set 1000', 'set 49', 'set 5000', 'set 5001', 'set 0')
        self.assertEqual(out, ['SET 1 100', 'SET 0 100', 'SET 1 1000', 'SET 1 0', 'SET 1 5000', 'SET 1 0', 'SET 0 0'])

    def test_a_new_threshold_decides_again(self):
        out = run(self.exe, 'set 500', 'show 0 400', 'set 100', 'show 0 400', 'show 0 90')
        self.assertEqual(out[1:2] + out[3:], ['1', '0', '1'])

    def test_parse(self):
        self.assertEqual(run(self.exe, 'parse 200', 'parse 1000\n', 'parse  500 m', 'parse 0', 'parse x', 'parse 12345678'),
                         ['200', '1000', '500', '0', '0', '123456'])


class Hud(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='within-hud-')
        d = Path(cls.tmp.name)
        cls.dir = d
        cls.exe = build(d, 'h', HARNESS, '-DHUD_FAKE_CLOCK', '-DHUD_SWITCHES="%s/"' % d, '-DHUD_PPS="%s/routeguidance"' % d)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.sw = self.dir / 'hud_show_within'
        self.addCleanup(lambda: self.sw.unlink() if self.sw.exists() else None)

    @staticmethod
    def results(out):
        return [tuple(int(x) for x in l.split()[1::2]) for l in out if l.startswith('SHOW ')]

    def test_no_file_is_always(self):
        out = run(self.exe, 'readwithin', 'within 0 3000', 'within 0 2000')
        self.assertIn('WITHIN 0', out)
        r = self.results(out)
        self.assertEqual([x[:2] for x in r], [(1, 1), (1, 1)])
        self.assertGreater(r[0][2], 0)                                    # drawn at 3 km, as before

    def test_zero_is_always(self):
        self.sw.write_text('0')
        self.assertIn('WITHIN 0', run(self.exe, 'readwithin'))

    def test_within_200(self):
        self.sw.write_text('200')
        out = run(self.exe, 'readwithin', 'within 0 800', 'within 0 400', 'within 0 190', 'within 0 230', 'within 0 300',
                  'within 0 150', 'within 1 1200', 'within 1 180')
        self.assertIn('WITHIN 200', out)
        self.assertIn('# CarPlayMenu: HUD: directions shown within 200 m of the maneuver (Show directions)', out)
        r = self.results(out)
        self.assertEqual([x[:2] for x in r], [(0, 0), (0, 0),             # far: nothing drawn, no calls
                                              (1, 1),                     # within 200 m: the picture
                                              (1, 1),                     # 230 m: kept (a quarter more)
                                              (0, 0),                     # 300 m (a U-turn): cleared
                                              (1, 1),                     # near again: drawn again
                                              (0, 0),                     # after the turn, the next one 1.2 km on: cleared
                                              (1, 1)])                    # ... and drawn at 180 m
        self.assertEqual(r[0][2] + r[1][2], 0)
        self.assertGreater(r[2][2], 0)
        self.assertGreater(r[4][2], 0)                                    # the clear sent its calls

    def test_switch_file_values(self):
        for text, want in (('1000\n', 1000), ('100', 100), ('20', 0), ('99999', 0), ('', 0)):
            self.sw.write_text(text)
            self.assertIn('WITHIN %d' % want, run(self.exe, 'readwithin'), text)


class Menu(unittest.TestCase):
    def test_both_menus_have_the_page(self):
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        block = cpm[cpm.index('const Within kWithin[kWithinN] = {'):]
        block = block[:block.index('};')]
        table = [(int(a), int(m), int(v)) for a, m, v in re.findall(r'\{ (\d+), (\d+), (\d+), "\w+", 0 \}', block)]
        self.assertEqual([t[2] for t in table], [0, 100, 200, 500, 1000])
        for f in ('CarPlayMenu.xml', 'CarPlayMenu-hud.xml'):
            t = (ROOT / 'plugin' / f).read_text()
            app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
            main = [c.get('action') for c in app.find("hmiStates/hmiState[@id='20']/components")]
            self.assertEqual(main.index('154'), main.index('8') + 1, f)  # right under "CarPlay directions in HUD"
            self.assertEqual(app.find("actions/hmiAction[@id='154']").get('target'), '155', f)
            radios = app.find("hmiStates/hmiState[@id='155']/components").findall('radiobutton')
            self.assertEqual([(int(r.get('action')), int(r.get('model'))) for r in radios], [t[:2] for t in table], f)

    def test_switch_file_name(self):
        # the installer keeps hud_* settings over a turn-by-turn update (1.3.3); within.h's readers use the same name
        self.assertIn('"/var/opt/hmi/data/rw/carplaymenu/hud_show_within"', (ROOT / 'src' / 'cpm.cpp').read_text())
        self.assertIn('"hud_show_within"', (ROOT / 'src' / 'hud.h').read_text())
        self.assertIn('/hud_show_within"', (ROOT / 'src' / 'rgkombi.cpp').read_text())


if __name__ == '__main__':
    unittest.main()
