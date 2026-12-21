"""Exercise the HUD-only startup and rollback code without a head unit or firmware."""
from pathlib import Path
import subprocess
import tempfile
import unittest

try:
    from test_layout import ld, vi, nref, vec3, state_1607
except ImportError:
    from tests.test_layout import ld, vi, nref, vec3, state_1607

SRC = Path(__file__).resolve().parents[1] / 'src'


def layout():
    flag = ld(3, nref(2276, 0))
    preview = ld(5, vi(1, 0) + vi(2, 11) + flag)
    select = vi(1, 18) + vi(2, 11) + vi(2, 2) + vi(2, 2) + flag + ld(3, nref(4683)) + ld(3, nref(25912))
    slot = vec3(ld(2, ld(5, select)), nref(23831), nref(4399, 1))
    return state_1607(ld(4, preview + ld(5, slot)))


def screen(w, h):
    return (f'[Screen]\nWidth={w}\nHeight={h}\nPhysicalWidth=131\n'
            f'VideoURL=screen:/any?dstw={w}&dsth={h}\n').encode()


TEMPLATE = b'Option: 800_480\n' + screen(800, 480) + b'Option: 900_540\n' + screen(900, 540)


def fingerprint(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return hex(h)


def harness():
    src = (SRC / 'cpm.cpp').read_text()

    def part(start, end):
        i = src.index(start)
        return src[i:src.index(end, i)]

    return STUBS + ''.join([
        part('bool connIniApply(', '// The copies of carplay.ini'),
        part('bool iniTemplate(bool wide, bool nudge) {', '// Which layout has'),
        part('const pbw::WideLayout *hudWideLayout() {', '// "Add route guidance to HUD", part 1:'),
        part('void fullscreenOff() {', '// Bootloop guard'),
        part('void hudPadApply() {', '// Connectivity with libcppinch'),
        'void boot() { g_fsOk = false;\n',
        part('    if (g_options[OPT_FS].on && fsAvailable())', '    if (g_altScreen)'),
        '}\n', MAIN])


STUBS = r"""
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <unistd.h>
#include <fcntl.h>
#include "iniwide.h"
#include "pbwpatch.h"
using u32 = unsigned;
using u8 = unsigned char;
int coded, writes;
int fsCoded() { return coded; }
struct Build { u32 pbw, pbwBmw; } *g_build;
bool mini, kHudOnly = true, g_fsOk;
bool brandMini() { return mini; }
unsigned width = 1280, g_dispH = 480;
unsigned displayWidth() { return width; }
const char *kIni="ini", *kConnFs="conn.fs", *kIniFs="ini.fs", *kSsmPaths[2]={"mini","mini2"},
    *kSsmCommonPaths[2]={"layout","other"}, *kSsmFs="mini.fs", *kSsmCommonFs="layout.fs",
    *kConn="conn", *kVersion="version", *kConnOurs="ours", *kIdrive6="id6";
bool startsWith(const char *s, const char *t) { return !strncmp(s,t,strlen(t)); }
void logLine(const char *s) { puts(s); }
bool flagGet(const char *p) { return access(p,F_OK)==0; }
void flagSet(const char *p, bool v) { if (v) close(creat(p,0600)); else unlink(p); }
unsigned padMm() { return 100; }
enum { OPT_FS, OPT_PAD };
struct Opt { bool on; } g_options[2]={{true},{false}};
const char *fail = "";
// Model QNX overlays by moving the stock file aside until unlink.
void pathmgr_unlink(const char *p) {
  ++writes;
  char name[80];
  snprintf(name,sizeof name,"%s.orig",p);
  if (flagGet(name)) { unlink(p); assert(!rename(name,p)); }
  else if (!strcmp(p,"other")) unlink(p);
}
int pathmgr_symlink(const char *from, const char *to) {
  ++writes;
  if (!strcmp(fail,to)) return -1;
  char name[80];
  snprintf(name,sizeof name,"%s.orig",to);
  if (flagGet(to)) assert(!rename(to,name));
  return symlink(from,to);
}
"""

MAIN = r"""
int main(int argc, char **argv) {
  const char *scenario = argv[1];
  auto is = [&](const char *name) { return !strcmp(scenario,name); };
  coded = -1; assert(!fullscreenLayout(false));
  coded = 0; mini = true; assert(!fullscreenLayout(false));
  mini = false; kHudOnly = false; assert(!fullscreenLayout(false));
  kHudOnly = true;
  if (is("manual") || is("manualpad") || is("manualini")) {
    flagSet(kIdrive6,true);
    g_options[OPT_PAD].on = !is("manual");
    assert(!fullscreenLayout(false) && !writes);
    boot();
    assert(!g_fsOk);
    return 0;
  }
  if (is("pad") || is("restorefail")) {
    flagSet(kIdrive6,true);
    g_options[OPT_PAD].on = true;
    hudPadApply();
    writes = 0;
  }
  if (is("coded")) coded = 1;
  assert(fullscreenLayout(false) && !writes);
  if (is("link") || is("pad") || is("restorefail")) fail = argv[2];
  boot();
  if (is("coded")) {
    assert(g_fsOk && !flagGet(kSsmCommonFs) && flagGet(kIniFs) && flagGet(kConnOurs));
    g_options[OPT_FS].on = false;
    fullscreenOff();
    boot();
  }
  if (is("restart") || is("changed") || is("display")) {
    assert(g_fsOk && flagGet(kSsmCommonFs) && flagGet(kConnOurs));
    boot();
    assert(g_fsOk);
    if (is("changed")) flagSet("ini.orig",true);
    if (is("display")) width = 800;
    coded = 1;
    boot();
    assert(!flagGet(kSsmCommonFs));
    if (is("restart")) {
      assert(g_fsOk && flagGet(kConnFs) && flagGet(kIniFs));
      coded = 0; boot();
      assert(g_fsOk && flagGet(kSsmCommonFs));
      coded = -1; boot();
    }
  }
  assert(!g_fsOk && !flagGet(kSsmCommonFs) && !flagGet(kIniFs));
  assert(flagGet(kConnOurs) == is("pad") && flagGet(kConnFs) == is("pad"));
}
"""


class HudFullscreen(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        folder = Path(tmp.name)
        # Substitute only the fixture fingerprints in private copies of the headers.
        pbw = (SRC / 'pbwpatch.h').read_text().replace('229264, 0xab19fdd0', f'{len(layout())}, {fingerprint(layout())}')
        ini = (SRC / 'iniwide.h').read_text().replace('4793', str(len(TEMPLATE))).replace('0x1a9d8ab2', fingerprint(TEMPLATE))
        (folder / 'pbwpatch.h').write_text(pbw)
        (folder / 'iniwide.h').write_text(ini)
        cls.exe = folder / 'check'
        subprocess.run(['c++', '-std=c++11', '-I', str(folder), '-x', 'c++', '-', '-o', cls.exe],
                       input=harness(), text=True, check=True, cwd=folder)

    def check(self, scenario, fail=''):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            files = {'layout': layout(), 'ini': TEMPLATE, 'version': b'ID5_1911-490-1922L Build 32',
                     'conn': screen(900 if scenario == 'mismatch' else 800, 480)}
            if scenario == 'manualini':
                files['ini.fs'] = b'custom'
            if scenario in ('manual', 'manualpad'):
                files['conn.fs'] = b'custom'
            for name, data in files.items():
                (folder / name).write_bytes(data)
            result = subprocess.run([self.exe, scenario, fail], cwd=folder, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            if scenario == 'changed':
                files['ini'] = b''
            if scenario == 'pad':
                self.assertIn(b'[TouchPadInput]', (folder / 'conn').read_bytes())
                self.assertNotIn(b'Width=1280', (folder / 'conn').read_bytes())
                files['conn.orig'] = files.pop('conn')
            for name, data in files.items():
                self.assertEqual((folder / name).read_bytes(), data, name)

    def test_boot_and_coding_changes(self):
        for case in ('restart', 'changed', 'display', 'manual', 'manualpad', 'manualini', 'mismatch', 'coded'):
            with self.subTest(case=case):
                self.check(case)

    def test_failed_links(self):
        for target in ('layout', 'ini', 'conn'):
            with self.subTest(target=target):
                self.check('link', target)

    def test_rollback_keeps_touchpad(self):
        self.check('pad', 'ini')
        self.check('restorefail', 'conn')
