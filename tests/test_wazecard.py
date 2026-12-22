"""Waze arrows (Tester options > "Waze arrows (test)"): src/wazecard.h (Waze's turn card read off a picture of the CarPlay screen),
src/wazeread.h (the reader process: the window, the BMP, the log) and the line librghook-chs.so takes (rghook.c rg_waze_view).

The cards are drawn here (Pillow): a black card at Waze's place on a 1280 x 480 screen, an arrow, a distance in a bold sans-serif
(not Waze's own font, nor the Inter the templates come from). WAZE_FRAMES=<dir of *.ppm.gz frames from a car> also reads real
frames, which never go into this repository: each must read as a right turn, 50 m (the one turn recorded so far, 2026-12-15)."""
import glob
import gzip
import math
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:  # pragma: no cover
    Image = None

FONTS = ['/System/Library/Fonts/Supplemental/Arial Bold.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',
         '/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf']

CARD = r'''
#include <cstdio>
#include <cstdlib>
#include "src/wazecard.h"
int main(int argc, char **argv) {  // argv: width height; stdin: BGRx
  int w = atoi(argv[1]), h = atoi(argv[2]);
  unsigned char *b = (unsigned char *)malloc((size_t)w * h * 4);
  if (fread(b, 1, (size_t)w * h * 4, stdin) != (size_t)w * h * 4) return 2;
  wz::Pic p = { b, w, h, w * 4, 0, 0, 0, 0 };
  wz::Result r;
  wz::read(p, r);
  printf("%s|%d|%d|%u|%d|%s\n", wz::whyText(r.why), r.type, r.angle, r.dist_m, r.units, r.dist_s);
  return 0;
}
'''
READER = r'''
#include <cstdio>
#include "src/wazeread.h"
int main() { wzr::run(); return 0; }
'''
RG = r'''
#define RGHOOK_CHS 1
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
extern int printf(const char *, ...);
int spawnle(int m, const char *p, const char *a, ...) { return -1; }
void rgc_kick(void) {}
static void show(const char *line, u32 now) {
  struct rg_view v;
  int r = rg_waze_view(&v, line, now);
  if (r) printf("1 %d %u %d %u %u %u '%s' %u\n", v.active, v.type, v.angle, v.dist, v.units, v.rs, v.dist_s, v.index);
  else printf("0\n");
}
int main(void) {
  show("CPW1 1 2 90 50 2 50 m\n", 1000);
  show("CPW1 2 2 90 40 2 40 m\n", 2000);   /* same turn: same index */
  show("CPW1 3 49 -45 1200 0 1.2 km\n", 3000);
  show("CPW1 3 49 -45 1200 0 1.2 km\n", 9500);  /* seq unchanged for 6.5 s: stale */
  show("CPW1 4 none\n", 9600);
  show("CPW1 5 7 0 50 2 50 m\n", 9700);    /* a type the reader never writes */
  show("CPW1 6 2 90 50 9 50 m\n", 9800);   /* units out of range */
  show("XYZ1 7 2 90 50 2 50 m\n", 9900);
  show("CPW1 9 6 -90 280 2 280 m\n", 9950);  /* a roundabout */
  show("CPW1 8 4 -180 300 4 1000 ft\n", 10000);
  return 0;
}
'''


def bold_font(size):
    for f in FONTS:
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return None


def arrow(d, kind, x=162, y_tail=88, width=7):
    """A Waze-like arrow: up from the tail, then a bend to the given angle (degrees, positive right), and a head."""
    white = (255, 255, 255)
    if isinstance(kind, tuple):  # a roundabout ('ring', exit angle) as Waze 5.30 draws it (CarPlay Simulator, 2026-12-22)
        a, cx, cy, r = kind[1], x, 48, 11  # the way driven white, anticlockwise from below; the rest of the ring dark grey
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=(58, 63, 66), width=4)
        if a == 'noexit':  # a white ring without an arrow
            d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=white, width=4)
            d.line((cx, cy + r - 2, cx, cy + 26), fill=white, width=5)
            return
        if a == 180:  # no stub: the ring's line runs down on the left into the head
            d.arc((cx - r, cy - r, cx + r, cy + r), 180, 45, fill=white, width=4)
            d.line((cx - r + 2, cy, cx - r + 2, cy + 19), fill=white, width=4)
            d.polygon([(cx - r - 7, cy + 18), (cx - r + 11, cy + 18), (cx - r + 2, cy + 29)], fill=white)
            return
        d.arc((cx - r, cy - r, cx + r, cy + r), a - 90, 90, fill=white, width=4)
        d.line((cx, cy + r - 2, cx, cy + 26), fill=white, width=5)
        ux, uy = math.sin(math.radians(a)), -math.cos(math.radians(a))
        d.line((cx + 9 * ux, cy + 9 * uy, cx + 19 * ux, cy + 19 * uy), fill=white, width=5)
        px, py = -uy, ux
        d.polygon([(cx + 18 * ux + 9 * px, cy + 18 * uy + 9 * py), (cx + 18 * ux - 9 * px, cy + 18 * uy - 9 * py),
                   (cx + 29 * ux, cy + 29 * uy)], fill=white)
        return
    if kind == 'uturn':  # up, round to the left, down, head down
        d.line((x, y_tail, x, 56), fill=white, width=width)
        d.arc((x - 30, 38, x, 74), 180, 360, fill=white, width=width)
        d.line((x - 30, 56, x - 30, 70), fill=white, width=width)
        d.polygon([(x - 42, 66), (x - 18, 66), (x - 30, 84)], fill=white)
        return
    a = math.radians(kind)
    bend = (x, 62)
    end = (bend[0] + 24 * math.sin(a), bend[1] - 24 * math.cos(a))
    d.line([(x, y_tail), bend], fill=white, width=width)
    d.line([bend, end], fill=white, width=width)
    d.ellipse((bend[0] - width / 2, bend[1] - width / 2, bend[0] + width / 2, bend[1] + width / 2), fill=white)
    ux, uy = math.sin(a), -math.cos(a)
    px, py = -uy, ux
    tip = (end[0] + 14 * ux, end[1] + 14 * uy)
    d.polygon([(end[0] + 10 * px, end[1] + 10 * py), (end[0] - 10 * px, end[1] - 10 * py), tip], fill=white)


def card(kind, text='50 m', street='Main Street', day=True):
    """A 1280 x 480 screen (BGRx) with a Waze turn card"""
    im = Image.new('RGB', (1280, 480), (236, 238, 240) if day else (40, 44, 52))
    d = ImageDraw.Draw(im)
    d.line((0, 120, 1280, 300), fill=(255, 255, 255), width=18)  # a road behind the card
    d.rounded_rectangle((106, 9, 545, 212), radius=24, fill=(0, 0, 0))
    d.line((106, 160, 545, 160), fill=(71, 71, 71), width=1)
    if kind is not None:
        arrow(d, kind)
    f = bold_font(30)
    if text:
        d.text((212, 48), text, fill=(255, 255, 255), font=f)
    if street:
        d.text((132, 108), street, fill=(255, 255, 255), font=bold_font(24))
    d.text((122, 172), 'and then', fill=(255, 255, 255), font=bold_font(20))
    return im


def bgrx(im):
    r, g, b = im.split()
    return Image.merge('RGBA', (b, g, r, Image.new('L', im.size, 255))).tobytes()


class Base(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang++') or not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory()
        cls.d = Path(cls.tmp.name)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @classmethod
    def build(cls, name, src, lang='c++'):
        (cls.d / (name + '.src')).write_text(src)
        exe = cls.d / name
        cmd = ['clang++', '-std=c++11', '-x', 'c++'] if lang == 'c++' else ['clang', '-x', 'c', '-w']
        subprocess.run(cmd + ['-O1', '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', str(exe), str(cls.d / (name + '.src'))], check=True)
        return exe


@unittest.skipIf(Image is None, 'Pillow not installed')
class Card(Base):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        if bold_font(20) is None:
            raise unittest.SkipTest('no bold sans-serif font found')
        cls.exe = cls.build('card', CARD)

    def read(self, im):
        out = subprocess.run([str(self.exe), str(im.width), str(im.height)], input=bgrx(im), capture_output=True, check=True)
        why, t, a, m, u, s = out.stdout.decode().strip().split('|')
        return why, int(t), int(a), int(m), int(u), s

    def test_turns(self):
        for kind, typ, ang in ((0, 3, 0), (45, 50, 45), (-45, 49, -45), (90, 2, 90), (-90, 1, -90), (135, 48, 135),
                               (-135, 47, -135), ('uturn', 4, -180)):
            for day in (True, False):
                with self.subTest(kind=kind, day=day):
                    why, t, a, m, u, s = self.read(card(kind, day=day))
                    self.assertEqual((why, t, a), ('ok', typ, ang))
                    self.assertEqual((m, u, s), (50, 2, '50 m'))

    def test_distances(self):
        for text, m, u, s in (('350 m', 350, 2, '350 m'), ('1.2 km', 1200, 0, '1.2 km'), ('1,2 km', 1200, 0, '1.2 km'),
                              ('800 ft', 244, 4, '800 ft'), ('0.5 mi', 805, 1, '0.5 mi'), ('9 m', 9, 2, '9 m'),
                              ('15 km', 15000, 0, '15 km')):
            with self.subTest(text=text):
                self.assertEqual(self.read(card(90, text)), ('ok', 2, 90, m, u, s))

    def test_point_under_the_digit(self):
        # Waze's 7 hangs over the decimal point: no empty column between them ("7.2 km" was read as 72 km); a full card in that shape
        im = card(90, text='')
        d = ImageDraw.Draw(im)
        f = bold_font(30)
        d.text((212, 48), '7', fill=(255, 255, 255), font=f)
        l, t, rt, b = d.textbbox((212, 48), '7', font=f)
        d.rectangle((rt - 5, b - 4, rt - 2, b - 1), fill=(255, 255, 255))
        d.text((rt + 3, 48), '2 km', fill=(255, 255, 255), font=f)
        self.assertEqual(self.read(im), ('ok', 2, 90, 7200, 0, '7.2 km'))
        self.assertEqual(self.read(card(90, '1,000 ft')), ('ok', 2, 90, 305, 4, '1000 ft'))

    def test_roundabouts(self):
        for a, ang in ((90, 90), (45, 45), (0, 0), (-45, -45), (-90, -90), (180, -180)):
            with self.subTest(exit=a):
                self.assertEqual(self.read(card(('ring', a), '170 m')), ('ok', 6, ang, 170, 2, '170 m'))

    def test_not_read(self):
        self.assertEqual(self.read(card(('ring', 'noexit')))[0], 'roundabout (ring)')
        self.assertEqual(self.read(card(90, text=''))[0], 'no distance')
        im = card(90)
        ImageDraw.Draw(im).rectangle((0, 0, 1279, 479), fill=(236, 238, 240))
        self.assertEqual(self.read(im)[0], 'no card')

    def test_real_frames(self):
        d = os.environ.get('WAZE_FRAMES')
        if not d:
            self.skipTest('WAZE_FRAMES not set (frames from a car stay outside the repository)')
        n = 0
        for f in sorted(glob.glob(os.path.join(d, '*-ok.ppm.gz')) + glob.glob(os.path.join(d, '*-trace.ppm.gz'))):
            with gzip.open(f) as g:
                im = Image.open(g).convert('RGB')
            with self.subTest(frame=os.path.basename(f)):
                self.assertEqual(self.read(im), ('ok', 2, 90, 50, 2, '50 m'))
            n += 1
        self.assertGreater(n, 0)


@unittest.skipIf(Image is None, 'Pillow not installed')
class Reader(Base):
    """wazeread.h against a fake /dev/screen: a 1408 x 576 bottom-up BMP with the 1280 x 480 picture at (32, 24), as in the car"""

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        if bold_font(20) is None:
            raise unittest.SkipTest('no bold sans-serif font found')
        cls.exe = cls.build('reader', READER)

    def setUp(self):
        self.root = Path(tempfile.mkdtemp(dir=self.d))
        for p in ('dev/shmem', 'var/opt/hmi/data/rw/carplaymenu', 'dev/screen/704605/win-6', 'dev/screen/704605/win-7'):
            (self.root / p).mkdir(parents=True)
        (self.root / 'var/opt/hmi/data/rw/carplaymenu/waze_arrows').write_text('1')
        (self.root / 'dev/shmem/carplaymenu-chs.active').write_text('1')
        (self.root / 'dev/screen/704605/win-6/win-6').write_text('id string = 1280\nusage = SCREEN_USAGE_NATIVE\n')
        (self.root / 'dev/screen/704605/win-7/win-7').write_text(
            'id string = video\nusage = SCREEN_USAGE_VIDEO\nbuffer size = 1408x576\nsource viewport = (32,24 1280x480)\n')
        big = Image.new('RGB', (1408, 576), (10, 200, 10))
        big.paste(card(90, '1.2 km'), (32, 24))
        rows = bgrx(big.transpose(Image.FLIP_TOP_BOTTOM))
        head = b'BM' + struct.pack('<IHHI', 54 + len(rows), 0, 0, 54) + struct.pack('<IiiHHIIiiII', 40, 1408, 576, 1, 32, 0, len(rows), 0, 0, 0, 0)
        (self.root / 'dev/screen/704605/win-7/win-7-1.bmp').write_bytes(head + rows)

    def run_reader(self):
        env = dict(os.environ, CPW_ROOT=str(self.root), CPW_ONCE='2')
        subprocess.run([str(self.exe)], env=env, check=True, timeout=30)
        log = self.root / 'dev/shmem/carplaymenu-waze.log'
        return log.read_text() if log.exists() else None

    def test_reads_the_card(self):
        log = self.run_reader()
        self.assertIn('/dev/screen/704605/win-7/win-7-1.bmp, viewport 32,24 1280x480', log)
        self.assertIn('waze: ok type 2 angle 90 1.2 km', log)
        self.assertIn('waze: reader ended', log)
        self.assertFalse((self.root / 'dev/shmem/carplaymenu-waze').exists())  # nothing left for librghook to show
        self.assertFalse((self.root / 'dev/shmem/carplaymenu-waze.pid').exists())

    def test_paused_while_the_iphone_guides(self):
        (self.root / 'dev/shmem/carplaymenu-waze.native').write_text('1')
        log = self.run_reader()
        self.assertNotIn('waze: ok', log)

    def test_off(self):
        (self.root / 'var/opt/hmi/data/rw/carplaymenu/waze_arrows').unlink()
        self.run_reader()
        self.assertFalse((self.root / 'dev/shmem/carplaymenu-waze.log').exists())


class Line(Base):
    """rghook.c rg_waze_view: the reader's line as the iPhone's guidance"""

    def test_lines(self):
        exe = self.build('rg', RG, 'c')
        out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.splitlines()
        self.assertEqual(out, ["1 1 2 90 50 2 1 '50 m' 65537", "1 1 2 90 40 2 1 '40 m' 65537", "1 1 49 -45 1200 0 1 '1.2 km' 65538",
                               '0', '0', '0', '0', '0', "1 1 6 -90 280 2 1 '280 m' 65539",
                               "1 1 4 -180 300 4 1 '1000 ft' 65540"])


if __name__ == '__main__':
    unittest.main()
