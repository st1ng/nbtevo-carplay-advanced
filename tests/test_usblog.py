"""The menu's "Save logs to USB" (src/usblog.h), built for this computer with a folder in place of / and of /mnt: the three logs are
followed onto the first writable umass* stick, whole lines only, across sticks pulled and changed and logs started again. And the
switch: its row in both menus, and the per-event lines it turns on in all three processes."""
import os, re, subprocess, tempfile, unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# one round per line of input ("step"), so nothing here waits
MAIN = r'''
#define CPR_HOST
#define USBLOG_HOST
#include "usblog.h"
static void lg(const char *m) { puts(m); }
int main() {
  char l[64];
  usblog::g_log = lg;
  while (fgets(l, sizeof l, stdin)) {
    unsigned ms;
    if (sscanf(l, "alive %u", &ms) == 1)       // the HMI's copier says it runs
      usblog::markAlive(ms);
    else if (sscanf(l, "hmi %u", &ms) == 1)    // mm-ipod's copier asks
      puts(usblog::hmiCopying(ms) ? "hmi copies" : "hmi does not copy");
    else
      usblog::step();
    puts(".");
    fflush(stdout);
  }
  return 0;
}
'''


class UsbLog(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        t = Path(self.tmp.name)
        self.mnt, self.root = t / 'mnt', t / 'root'
        self.menu = self.root / 'dev/shmem/carplaymenu.log'
        self.conn = self.root / 'dev/shmem/cppinch.log'
        self.ipod = self.root / 'var/iap/rghook.log'
        for d in (self.mnt, self.menu.parent, self.ipod.parent):
            d.mkdir(parents=True)
        self.menu.write_text('m1\nm2\n')
        (t / 'main.cpp').write_text(MAIN)
        subprocess.run(['c++', '-std=c++11', '-DUSBLOG_MNT="%s"' % self.mnt, '-DUSBLOG_SRC="%s"' % self.root, '-DUSBLOG_MAX=3000L',
                        '-I', str(ROOT / 'src'), '-o', str(t / 'usblog'), str(t / 'main.cpp')], check=True, capture_output=True)
        self.start()
        self.addCleanup(self.stop)

    def start(self):  # a copier: the HMI's, or one mm-ipod (each CarPlay session a new one)
        self.p = subprocess.Popen([str(Path(self.tmp.name) / 'usblog')], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def stop(self):
        if self.p.stdin.closed:
            return
        self.p.stdin.close()
        self.p.wait(10)
        self.p.stdout.close()

    def step(self, cmd='step'):
        self.p.stdin.write(cmd + '\n')
        self.p.stdin.flush()
        out = []
        while True:
            l = self.p.stdout.readline()
            self.assertNotEqual(l, '', 'the program ended')
            if l == '.\n':
                return ''.join(out)
            out.append(l)

    def stick(self, name='umass01200t12'):
        d = self.mnt / name
        d.mkdir()
        return d

    def head(self, f):
        return '==== %s, from its start ====\n' % f

    def add(self, f, s):
        with open(f, 'a') as h:
            h.write(s)

    def test_follows_the_three_logs(self):
        (self.mnt / 'other').mkdir()
        self.assertIn('no stick found yet', self.step())
        self.assertEqual(self.step(), '')                                       # said once
        s = self.stick()                                                        # plugged in later: the whole log so far
        self.assertIn('saving the logs to %s' % s, self.step())
        self.assertEqual((s / 'carplay-advanced.log').read_text(), self.head(self.menu) + 'm1\nm2\n')
        self.assertEqual([f.name for f in s.iterdir()], ['carplay-advanced.log'])   # a log not there yet makes no file
        self.assertEqual(list((self.mnt / 'other').iterdir()), [])
        self.add(self.menu, 'm3\nhalf')
        self.conn.write_text('c1\n')
        self.ipod.write_text('i1\n')
        self.step()
        self.step()
        self.assertEqual((s / 'carplay-advanced.log').read_text(), self.head(self.menu) + 'm1\nm2\nm3\n')
        self.assertEqual((s / 'carplay-advanced-connectivity.log').read_text(), self.head(self.conn) + 'c1\n')
        self.assertEqual((s / 'carplay-advanced-mm-ipod.log').read_text(), self.head(self.ipod) + 'i1\n')
        self.add(self.menu, ' done\n')
        self.step()
        self.assertTrue((s / 'carplay-advanced.log').read_text().endswith('m3\nhalf done\n'))
        self.assertEqual(self.ipod.read_text(), 'i1\n')                         # the logs themselves are only read

    def test_log_started_again(self):
        # rghook.log is truncated with every CarPlay session: shorter, and also when it is longer again by the next round
        s = self.stick()
        self.ipod.write_text('first session, line 1\nline 2\n')
        self.step()
        self.ipod.write_text('second\n')
        self.step()
        self.ipod.write_text('third session, much longer than the second one was\n')
        self.step()
        h = self.head(self.ipod)
        self.assertEqual((s / 'carplay-advanced-mm-ipod.log').read_text(),
                         h + 'first session, line 1\nline 2\n' + h + 'second\n' + h +
                         'third session, much longer than the second one was\n')

    def test_stick_pulled_and_changed(self):
        s = self.stick()
        self.step()
        s.rename(self.mnt / 'pulled')
        self.add(self.menu, 'm3\n')
        self.assertIn('stick gone', self.step())
        (self.mnt / 'pulled').rename(s)                                         # the same one: goes on, nothing lost or twice
        self.step()
        self.assertEqual((s / 'carplay-advanced.log').read_text(), self.head(self.menu) + 'm1\nm2\nm3\n')
        s.rename(self.mnt / 'pulled')
        t = self.stick('umass02200t12')                                         # another one: everything
        self.step()
        self.assertEqual((t / 'carplay-advanced.log').read_text(), self.head(self.menu) + 'm1\nm2\nm3\n')

    @unittest.skipIf(os.geteuid() == 0, 'root writes everywhere')
    def test_stick_that_cannot_be_written(self):
        s = self.stick()
        s.chmod(0o555)
        self.addCleanup(s.chmod, 0o755)
        self.assertIn('no stick that can be written (errno 13)', self.step())
        t = self.stick('umass02200t12')                                         # a second one that can
        self.assertIn('saving the logs to %s' % t, self.step())
        self.assertIn('m2\n', (t / 'carplay-advanced.log').read_text())

    def test_big_log_moves_to_old(self):
        s = self.stick()
        lines = ['line %04d\n' % i for i in range(2000)]                        # more than one buffer (8192) and USBLOG_MAX
        self.menu.write_text(''.join(lines))
        self.step()
        self.add(self.menu, 'new\n')
        self.step()
        self.assertEqual((s / 'carplay-advanced.old.log').read_text(), self.head(self.menu) + ''.join(lines))
        self.assertEqual((s / 'carplay-advanced.log').read_text(), 'new\n')     # goes on, not from the start again

    def test_next_copier_goes_on(self):
        # 1.5.4: mm-ipod's copier lives for one CarPlay session; the next one (or the HMI's) goes on where it ended (USBLOG_STATE)
        s = self.stick()
        self.ipod.write_text('session 1\n')
        self.assertIn('saving the logs to', self.step())
        self.stop()
        self.add(self.menu, 'm3\n')
        self.add(self.ipod, 'more\n')
        self.start()
        self.assertNotIn('saving the logs to', self.step())                     # the same stick: nothing to say
        self.assertEqual((s / 'carplay-advanced.log').read_text(), self.head(self.menu) + 'm1\nm2\nm3\n')
        self.assertEqual((s / 'carplay-advanced-mm-ipod.log').read_text(), self.head(self.ipod) + 'session 1\nmore\n')
        self.stop()
        self.ipod.write_text('session 2\n')                                    # rghook.log started again with the session
        self.start()
        self.step()
        self.assertEqual((s / 'carplay-advanced-mm-ipod.log').read_text(),
                         self.head(self.ipod) + 'session 1\nmore\n' + self.head(self.ipod) + 'session 2\n')

    def test_state_after_a_reboot_or_damaged(self):
        s = self.stick()
        state = self.root / 'dev/shmem/carplaymenu-usblog.state'
        self.step()
        self.assertTrue(state.exists())
        state.write_bytes(b'junk')                                              # not ours: as without one
        self.stop()
        self.start()
        self.assertIn('saving the logs to', self.step())

    def test_hmi_copier_alive(self):
        alive = self.root / 'dev/shmem/carplaymenu-usblog'
        self.assertIn('hmi does not copy', self.step('hmi 5000'))                # no file: the plugin is not running
        self.step('alive 1000')
        self.assertEqual(alive.read_text(), 'USB1 0000001000\n')
        self.assertIn('hmi copies', self.step('hmi 5000'))
        self.assertIn('hmi does not copy', self.step('hmi 11000'))              # 10 s without a round: gone (or "off")
        self.step('alive 4294967000')                                           # the clock's wrap
        self.assertIn('hmi copies', self.step('hmi 500'))
        alive.write_text('junk')
        self.assertIn('hmi does not copy', self.step('hmi 500'))

    def test_mm_ipod_copier(self):
        # src/rgusb.cpp: usblog.h as a guest in every librghook build, started with the iAP2 link, below mm-ipod's threads
        src = (ROOT / 'src' / 'rgusb.cpp').read_text()
        for k in ('#define USBLOG_GUEST', 'rg_lower_priority(10)', 'rg_switch("usb_log")', 'usblog::hmiCopying(rg_ms())'):
            self.assertIn(k, src)
        rg = (ROOT / 'src' / 'rghook.c').read_text()
        self.assertIn('restart_watch_once();\n    rgu_start();', rg)
        self.assertIn('__attribute__((weak)) void rgu_start(void)', rg)
        b = (ROOT / 'build.sh').read_text()
        self.assertIn('out/rghook.o out/rgusb.o', b)
        self.assertIn('out/rghook-kombi.o out/rgkombi.o out/rgusb.o', b)
        self.assertIn('-DRGUSB_NO_AEABI -c src/rgusb.cpp -o out/chs/rgusb.o', b)   # -chs: clusterhud's chs_aeabi.c is the one set
        self.assertIn('out/chs/rgusb.o', b[b.index('librghook-chs.so out/'):])
        h = (ROOT / 'src' / 'usblog.h').read_text()
        self.assertIn('markAlive(cpr::nowMs())', h)


class UsbLogSwitch(unittest.TestCase):
    def test_row_on_tester_options(self):
        # 2.0: one menu for both installs; the row is a checkbox on Tester options (state 223), action 977, model 978
        t = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
        app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
        rows = [(c.tag, c.get('action'), c.get('model')) for c in app.find("hmiStates/hmiState[@id='223']/components")]
        self.assertIn(('checkbox', '977', '978'), rows)
        self.assertIsNotNone(app.find("models/raBoolModel[@id='978']"))
        cpm = (ROOT / 'src' / 'cpm.cpp').read_text()
        enum = re.search(r'enum \{\n(  OPT_FS,.*?)  OPT_N\n', cpm, re.S).group(1).split()
        stubs = re.search(r'stubs\[OPT_N\] = \{ (.*?) \}', cpm).group(1).split(', ')
        self.assertEqual(enum.index('OPT_USBLOG,'), stubs.index('onUsbLog'))
        self.assertEqual(len(enum), len(stubs))

    def test_turns_the_per_event_lines_on(self):
        self.assertIn('flag_set("debug_log") || flag_set("usb_log")', (ROOT / 'src' / 'pinch.c').read_text())
        self.assertIn('cfg_switch("debug_log") || cfg_switch("usb_log")', (ROOT / 'src' / 'rghook.c').read_text())
        self.assertIn('carplaymenu/usb_log', (ROOT / 'src' / 'cpm.cpp').read_text())


if __name__ == '__main__':
    unittest.main()
