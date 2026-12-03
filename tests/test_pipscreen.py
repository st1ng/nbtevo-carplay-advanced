"""src/pipscreen.h (the G30 PiP's Screen window on display index 1) against a fake Screen 6.5 that keeps window properties and a real
800 x 480 buffer: the refusals before anything is created (display count, display 1's size), the window as NBT-AAD's car-verified one
(id, format, usage, size, hidden until the first post, then source transparency, alpha 255, z-order 1000, visible, flushed), the
backing of a map and of a HUD map (metadata row, content from row 1, the HUD's sides and scaling), a window whose properties the
manager changed (not posted), and the clean-up."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include "src/pipscreen.h"
static void say(const char *t) { printf("LOG %s\n", t); }
struct FakeScreen {
  int displays = 2, d1w = 800, d1h = 480, ctx = 0, win = 0, dsp[2] = {0}, buf = 0;
  std::map<int, std::vector<int> > iv; void *dispv = 0; std::string id; int posts = 0, flushes = 0, destroyed = 0;
  std::vector<std::string> calls; unsigned char mem[800 * 480 * 4]; int changeAlphaAfterPost = 0;
  int screen_create_context(void **c, int f) { calls.push_back("context " + std::to_string(f)); *c = &ctx; return 0; }
  int screen_destroy_context(void *) { destroyed++; return 0; }
  int screen_get_context_property_iv(void *, int p, int *v) { if (p == 59) { *v = displays; return 0; } return -1; }
  int screen_get_context_property_pv(void *, int p, void **v) { if (p == 60) { v[0] = &dsp[0]; v[1] = &dsp[1]; return 0; } return -1; }
  int screen_get_display_property_iv(void *d, int p, int *v) { if (p == 40) { v[0] = d == &dsp[1] ? d1w : 1440; v[1] = d == &dsp[1] ? d1h : 540; return 0; } return -1; }
  int screen_create_window(void **w, void *) { *w = &win; iv[5] = {0, 0}; return 0; }
  int screen_destroy_window(void *) { destroyed++; return 0; }
  int screen_set_window_property_iv(void *, int p, const int *v) {
    calls.push_back("set " + std::to_string(p) + " " + std::to_string(v[0]));
    iv[p] = (p == 5 || p == 40 || p == 42 || p == 35) ? std::vector<int>{v[0], v[1]} : std::vector<int>{v[0]}; return 0; }
  int screen_set_window_property_pv(void *, int p, void **v) { if (p == 11) dispv = *v; return 0; }
  int screen_set_window_property_cv(void *, int p, int n, const char *s) { if (p == 20) id = std::string(s, n); return 0; }
  int screen_get_window_property_iv(void *, int p, int *v) {
    if (p == 53) { *v = 2; return 0; }
    auto it = iv.find(p); if (it == iv.end()) return -1; for (size_t i = 0; i < it->second.size(); i++) v[i] = it->second[i]; return 0; }
  int screen_get_window_property_pv(void *, int p, void **v) {
    if (p == 11) { *v = dispv; return 0; } if (p == 37) { v[0] = &buf; v[1] = &buf; return 0; } return -1; }
  int screen_create_window_buffers(void *, int n) { calls.push_back("buffers " + std::to_string(n)); return 0; }
  int screen_get_buffer_property_iv(void *, int p, int *v) {
    if (p == 44) { *v = 3200; return 0; } if (p == 5) { v[0] = 800; v[1] = 480; return 0; } if (p == 14) { *v = 8; return 0; } return -1; }
  int screen_get_buffer_property_pv(void *, int p, void **v) { if (p == 34) { *v = mem; return 0; } return -1; }
  int screen_post_window(void *, void *, int, const int *, int) {
    posts++; calls.push_back("post"); if (changeAlphaAfterPost) iv[16] = {128}; return 0; }
  int screen_flush_context(void *, int) { flushes++; calls.push_back("flush"); return 0; }
};
static FakeScreen S;
static unsigned char content[620 * 313 * 4];
int main(int argc, char **argv) {
  pip::g_log = say;
  std::string mode = argv[1];
  if (mode == "displays1") S.displays = 1;
  if (mode == "small") S.d1w = 640;
  if (mode == "alpha") S.changeAlphaAfterPost = 1;
  pip::ScreenOutput<FakeScreen> o; o.init(&S, 0);
  bool in = o.inspect(), cr = in && o.create();
  printf("inspect %d create %d id %s\n", in, cr, S.id.c_str());
  if (!cr) { printf("close %d\n", o.close()); return 0; }
  printf("before post: visible %d\n", S.iv[51][0]);
  for (int y = 0; y < 313; y++) for (int x = 0; x < 620; x++) {
    unsigned char *p = content + (y * 620 + x) * 4; p[0] = x < 49 || x >= 571 ? 0 : 200; p[1] = (unsigned char)y; p[2] = 9; p[3] = 255; }
  o.profile = mode == "hud" ? pip::kMetaHudMap : pip::kMetaMap;
  bool p1 = o.present(content, 0x1234), p2 = o.present(content, 0x1235);
  printf("present %d %d posts %d flushes %d visible %d z %d alpha %d transparency %d\n", p1, p2, S.posts, S.flushes,
         S.iv[51][0], S.iv[54].empty() ? -1 : S.iv[54][0], S.iv[16][0], S.iv[46][0]);
  for (auto &c : S.calls) printf("CALL %s\n", c.c_str());
  FILE *f = fopen(argv[2], "wb"); fwrite(S.mem, 1, sizeof S.mem, f); fclose(f);
  printf("close %d destroyed %d hidden %d\n", o.close(), S.destroyed, S.iv[51][0]);
  return 0;
}
'''


class PipScreen(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        cls.d = d
        (d / 'm.cpp').write_text(MAIN)
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++11', '-O1', '-DPIP_HOST', '-I', str(ROOT), '-o', cls.exe,
                        str(d / 'm.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_mode(self, mode):
        out = self.d / ('mem-' + mode)
        r = subprocess.run([self.exe, mode, str(out)], capture_output=True, text=True, timeout=30)
        return r.stdout, (out.read_bytes() if out.exists() else b'')

    def test_refusals_before_anything(self):
        out, _ = self.run_mode('displays1')
        self.assertIn('inspect 0 create 0', out)
        self.assertIn('not two displays', out)
        out, _ = self.run_mode('small')
        self.assertIn('inspect 0 create 0', out)
        self.assertIn('not 800 x 480', out)

    def test_map_window_and_backing(self):
        out, mem = self.run_mode('map')
        self.assertIn('inspect 1 create 1 id 268444456', out)
        self.assertIn('before post: visible 0', out)
        self.assertIn('present 1 1 posts 2 flushes 1 visible 1 z 1000 alpha 255 transparency 0', out)
        calls = [l[5:] for l in out.splitlines() if l.startswith('CALL ')]
        self.assertEqual(calls[0], 'context 1')
        self.assertIn('set 14 8', calls)                                # RGBA8888
        self.assertIn('set 48 6', calls)                                # usage
        self.assertIn('buffers 2', calls)
        first = calls.index('post')
        self.assertLess(first, calls.index('set 51 1'))                 # shown only after the first post
        self.assertLess(calls.index('set 54 1000'), calls.index('flush'))
        row = lambda y: mem[y * 3200:(y + 1) * 3200]
        self.assertEqual(mem[:8], bytes.fromhex('1235000001000001'))   # the last post's metadata, plane 1
        self.assertEqual(mem[18:20], bytes.fromhex('0fa2'))
        self.assertEqual(row(1)[49 * 4:49 * 4 + 4], bytes([200, 0, 9, 255]))
        self.assertEqual(row(313)[100 * 4:100 * 4 + 4], bytes([200, 312 & 255, 9, 255]))   # content row 312 at row 313
        self.assertEqual(row(1)[620 * 4:], bytes(180 * 4))              # right of the content: clear
        self.assertEqual(row(314), bytes(3200))                         # below it
        self.assertIn('close 1 destroyed 2 hidden 0', out)

    def test_hud_backing(self):
        out, mem = self.run_mode('hud')
        self.assertIn('present 1 1', out)
        self.assertIn('HUD map, plane 0', out)
        self.assertEqual(mem[:8], bytes.fromhex('1235000000010001'))
        self.assertEqual(mem[18:20], bytes.fromhex('0fa1'))
        row = lambda y: mem[y * 3200:(y + 1) * 3200]
        self.assertEqual(row(1)[0:4], bytes([0, 0, 0, 255]))            # 5-pixel opaque black side
        self.assertEqual(row(1)[4 * 4:5 * 4], bytes([0, 0, 0, 255]))
        self.assertEqual(row(1)[5 * 4:6 * 4], bytes([200, 0, 9, 255]))  # the picture from x 5 (content x 49)
        self.assertEqual(row(160)[5 * 4 + 1], 312 & 255)               # the last HUD row is the content's last row
        self.assertEqual(row(1)[272 * 4:273 * 4], bytes([0, 0, 0, 255]))
        self.assertEqual(row(1)[277 * 4:], bytes((800 - 277) * 4))
        self.assertEqual(row(161), bytes(3200))

    def test_changed_window_not_posted_again(self):
        out, _ = self.run_mode('alpha')
        # the first post sets alpha 255 again itself; the manager's change after the second post fails that post's check
        self.assertIn('present 1 0 posts 2', out)
        self.assertIn('properties changed', out)


if __name__ == '__main__':
    unittest.main()
