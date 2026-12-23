"""Safe mode in the HUD-only menu: "Touchpad sensitivity" is saved, but carplay.ini's copy is not written or linked."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class HudSafeMode(unittest.TestCase):
    def test_sensitivity_is_only_saved(self):
        src = (Path(__file__).resolve().parents[1] / 'src/cpm.cpp').read_text()
        start = src.index('bool setSens(int k) {')
        body = src[start:src.index('\n}\n', start) + 3]
        code = r'''
#include <cassert>
#include <cstdio>
enum { O_WRONLY = 1, O_CREAT = 2, O_TRUNC = 4 };
const char *const kCfgDir = "", *const kPadMm = "";
struct { unsigned mm; int model; const char *label; } kSens[3] = {{100, 0, "a"}, {150, 1, "b"}, {250, 2, "c"}};
struct App { void updateModel(int, bool) {} } app, *g_app = &app;
bool kHudOnly, g_safe;
int saved, hud, full;
void mkdir(const char *, int) {}
int open(const char *, int, int) { return 0; }
long write(int, const char *, unsigned long n) { saved++; return (long)n; }
void close(int) {}
void logLine(const char *) {}
bool touchAny() { return true; }
void hudPadApply() { hud++; }
void iniApply() { full++; }
''' + body + r'''
int main() {
  for (int mode = 0; mode < 2; ++mode)
    for (int safe = 0; safe < 2; ++safe) {
      kHudOnly = mode, g_safe = safe;
      saved = hud = full = 0;
      assert(setSens(1));
      assert(saved == 1);
      if (hud != (mode && !safe) || full != (!mode && !safe)) {
        printf("HUD-only=%d safe mode=%d: hudPadApply %d, iniApply %d\n", mode, safe, hud, full);
        return 1;
      }
    }
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'sens'
            subprocess.run([os.environ.get('CXX', 'c++'), '-x', 'c++', '-', '-o', exe], input=code, text=True, check=True)
            run = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == '__main__':
    unittest.main()
