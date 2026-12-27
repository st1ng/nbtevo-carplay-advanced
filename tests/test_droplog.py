"""The drop recorder (src/droplog.h in the HMI, the link record of src/rghook.c in mm-ipod), built for this computer: a real process
stands for mm-ipod, its record is written by hand, and the clock is given with every tick. And the record itself, from the real hook."""
import os, re, shutil, socket, subprocess, sys, tempfile, unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_rghook_link import SESS, control, packet

ROOT = Path(__file__).resolve().parent.parent
MAIN = r'''
#define CPR_HOST
#define USBLOG_HOST
#define DROPLOG_HOST
#include "droplog.h"
static void lg(const char *m) { puts(m); }
int main() {
  static char l[1024];
  droplog::g_log = lg;
  while (fgets(l, sizeof l, stdin)) {
    unsigned ms; int n = 0; char c[200];
    l[strcspn(l, "\n")] = 0;
    if (sscanf(l, "tick %u", &ms) == 1) droplog::tick(ms, 1797616212u + ms / 1000);   // 2026-12-18 17:50:12 UTC
    else if (sscanf(l, "slog %u %n", &ms, &n) == 1) droplog::slogLine(l + n, ms);
    else if (!strncmp(l, "clean ", 6)) puts(droplog::clean(l + 6, c, sizeof c) ? c : "(no)");
    puts("."); fflush(stdout);
  }
  return 0;
}
'''
FIELDS = ('pid start now last_in last_out wait in out again_in again_out eak_in eak_out rst_in rst_out err_rd err_wr empty offers rs').split()


class Recorder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        t = cls.t = Path(cls.tmp.name)
        (t / 'm.cpp').write_text(MAIN)
        subprocess.run(['c++', '-std=c++11', '-w', '-DDROPLOG_LINK="%s"' % (t / 'link'), '-DDROPLOG_OUT="%s"' % (t / 'drops.log'),
                        '-DCPR_REQ="%s"' % (t / 'req'), '-I', str(ROOT / 'src'), '-o', str(t / 'm'), str(t / 'm.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        for f in ('link', 'drops.log', 'req'):
            (self.t / f).unlink(missing_ok=True)
        self.p = subprocess.Popen([str(self.t / 'm')], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.procs = []

    def tearDown(self):
        for q in self.procs:
            q.kill()
            q.wait()
        self.p.stdin.close()
        self.p.wait(10)
        self.p.stdout.close()

    def do(self, cmd):
        self.p.stdin.write(cmd + '\n')
        self.p.stdin.flush()
        r = ''
        while True:
            l = self.p.stdout.readline()
            self.assertNotEqual(l, '', 'the program ended')
            if l == '.\n':
                return r.rstrip('\n')
            r += l

    def ipod(self):
        q = subprocess.Popen(['sleep', '600'])
        self.procs.append(q)
        return q

    def end(self, q):
        q.kill()
        q.wait()

    def link(self, **k):
        s = 'LNK1 ' + ' '.join(str(k.get(f, 0)) for f in FIELDS) + '\n'
        (self.t / 'link').write_bytes(s.encode().ljust(256, b'\0'))

    def report(self):
        f = self.t / 'drops.log'
        return f.read_text() if f.exists() else ''

    def test_a_drop(self):
        q = self.ipod()
        base = dict(pid=q.pid, start=1000, offers=1, rs=1)
        for s in range(1, 81):           # the iPhone is heard until second 65, the car goes on: the G31's drop of 2026-12-18
            now = 1000 + s * 1000
            i = min(s, 65)
            self.link(now=now, last_in=1000 + i * 1000, last_out=now, wait=0 if s <= 65 else 67000, out=3 * s, again_out=max(0, s - 65),
                      **{'in': 2 * i}, **base)
            self.do('slog %d Dec 18 10:12:%02d hostapd line %d' % (now, s % 60, s))
            self.do('tick %d' % now)
        self.end(q)
        said = self.do('tick 82000')
        self.assertIn('CarPlay session ended after 1 min 21 s: the car went on sending', said)
        r = self.report()
        self.assertIn('head unit clock 2026-12-18 17:51:34, after 1 min 21 s', r)
        self.assertIn('last heard from the iPhone 16.0 s before the end, last sent by the car 1.0 s before', r)
        self.assertIn('a route was guiding', r)
        rows = {m[0].strip(): [int(x) for x in m[1].split()] for m in re.findall(r'^  (from the iPhone|from the car|sent again): *([\d ]+)$', r, re.M)}
        self.assertEqual(rows['from the iPhone'], [2] * 45 + [0] * 15)
        self.assertEqual(rows['from the car'], [3] * 60)
        self.assertEqual(rows['sent again'], [0] * 45 + [1] * 15)
        self.assertNotIn('hostapd line 20\n', r)        # older than a minute
        self.assertIn('hostapd line 21\n', r)
        self.assertIn('hostapd line 80\n', r)
        # after it: the system log goes on for a minute, the Bluetooth session, then CarPlay again
        self.do('slog 83000 Dec 18 10:13:23 hostapd after')
        b = self.ipod()
        self.link(pid=b.pid, start=90000, now=93500)
        self.do('tick 91000')
        self.end(b)
        self.do('tick 94000')
        w = self.ipod()
        self.link(pid=w.pid, start=95000, now=95500)
        self.do('tick 96000')
        self.link(pid=w.pid, start=95000, now=96500, offers=1)
        self.do('tick 97000')
        self.link(pid=w.pid, start=95000, now=142800, offers=1)
        self.do('tick 143000')
        self.link(pid=w.pid, start=95000, now=149800, offers=1)
        self.do('slog 144000 Dec 18 10:14:23 hostapd much later')
        r = self.report().split('system log after it:\n')[1]
        self.assertEqual(r.split('\n')[:-1], [
            'Dec 18 10:13:23 hostapd after',
            '-- the iPhone is connected again 9 s after the end (mm-ipod pid %d)' % b.pid,
            '-- Bluetooth set-up session ended after 4 s (normal: CarPlay goes on over Wi-Fi), mm-ipod pid %d' % b.pid,
            '-- the iPhone is connected again 14 s after the end (mm-ipod pid %d)' % w.pid,
            '-- CarPlay is back 15 s after the end', '-- end of this report'])
        self.end(w)
        self.do('tick 150000')                          # the next end is a report of its own
        self.assertEqual(self.report().count('==== CarPlay session ended'), 2)

    def test_record_stops(self):
        # still listed (hung, or ended and not collected): the end is where its record stopped
        q = self.ipod()
        self.link(pid=q.pid, start=1000, now=100000, last_in=99900, last_out=99900, offers=1)
        self.do('tick 100200')
        self.do('tick 107000')
        self.assertEqual(self.report(), '')
        self.do('tick 108500')
        self.assertIn('after 1 min 39 s', self.report())
        self.assertIn('last heard from the iPhone 0.1 s before', self.report())
        self.do('tick 109500')
        self.assertEqual(self.report().count('===='), 2)
        self.link(pid=q.pid, start=1000, now=110000, last_in=109900, offers=1)                    # it was only held up
        self.do('tick 110100')
        self.assertIn('-- CarPlay is back 10 s after the end', self.report())

    def reading(self, req=None, **k):
        q = self.ipod()
        d = dict(pid=q.pid, start=1000, now=70000, last_in=69900, last_out=69900, offers=1)
        d.update(k)
        self.link(**d)
        self.do('tick 70000')
        if req:
            (self.t / 'req').write_text(req)
        self.end(q)
        return self.do('tick 71000')

    def test_readings(self):
        self.assertIn('nothing shows a lost link', self.reading())
        self.assertIn('nothing shows a lost link', self.reading(last_in=40000, last_out=40010))   # idle, nothing unanswered
        self.assertIn('the iPhone reset the link', self.reading(rst_in=1))
        self.assertIn('the car reset the link', self.reading(rst_out=1))
        self.assertIn('transport gave an error', self.reading(err_rd=260))
        self.assertIn('no longer answered', self.reading(last_in=60000, wait=60500))
        self.assertIn('asked for in the menu', self.reading(req='CPR1 70500\n', rst_out=1))

    def test_not_a_session(self):
        self.do('tick 1000')                            # no record at all
        (self.t / 'link').write_text('junk')
        self.do('tick 2000')
        q = self.ipod()
        self.end(q)
        self.link(pid=q.pid, start=1, now=100000, offers=1)   # left by one long gone (the HMI restarted)
        self.do('tick 3000')
        self.assertEqual(self.report(), '')

    def test_system_log_lines(self):
        c = lambda s: self.do('clean ' + s)
        t = 'Dec 18 10:12:13 '
        # what is wanted stays readable
        for s in ('5 10 0 hostapd: uap0: STA disassociated, reason 8', '5 10 0 mlan0 link loss rssi -87 err 0x80004005',
                  '5 10 0 CCarplayServiceMgr::onDisconnect state 3 -> 0'):
            self.assertEqual(c(t + s), t + s)
        self.assertEqual(c(t + 'audio: volume 5'), '(no)')
        # addresses, names, passwords do not
        self.assertEqual(c(t + 'hostapd: STA a4:83:e7:01:02:03 deauthenticated'), t + 'hostapd: STA * deauthenticated')
        self.assertEqual(c(t + 'bluetooth a483e7010203 gone'), t + 'bluetooth * gone')
        self.assertEqual(c(t + 'dhcp 172.16.222.101 fe80::1c2b:33ff:fe44:5566 x'), t + 'dhcp * * x')
        self.assertEqual(c(t + 'wlan "Meine Karre" up'), t + 'wlan * up')
        self.assertEqual(c(t + 'wlan BMW12345 up'), t + 'wlan * up')
        for s in ("bluetooth Anna's iPhone connected", 'bluetooth Anna’s iPhone connected', 'bluetooth iPhone von Anna connected',
                  'bluetooth deviceName=Anna', 'wifi ssid Anna', 'wpa passphrase=Anna1x', 'hostapd wpa_psk Anna', 'wifi mySsid: Anna',
                  'iap2 0x41, 0x6e, 0x6e, 0x61, 0x20, 0x31, 0x32, 0x33, 0x34, Anna', 'iap2 41 6e 6e 61 20 31 32 33 34 |Anna|'):
            self.assertNotIn('Anna', c(t + s), s)
            self.assertNotIn('41 6e', c(t + s), s)
            self.assertNotEqual(c(t + s), '(no)', s)
        self.assertLess(len(c(t + 'wifi ' + 'x y ' * 200)), 200)
        self.assertLess(len(c(t + 'wifi ' + 'x y ' * 43 + 'ssid')), 200)

    def test_wiring(self):
        h, rg, cpm = ((ROOT / 'src' / f).read_text() for f in ('droplog.h', 'rghook.c', 'cpm.cpp'))
        link = re.search(r'#define RG_LINK "(.*?)"', rg).group(1)
        self.assertIn('#define DROPLOG_LINK "%s"' % link, h)
        out = re.search(r'#define DROPLOG_OUT "(.*?)"', h).group(1)
        self.assertIn('USBLOG_SRC "%s", "carplay-advanced-drops"' % out, (ROOT / 'src' / 'usblog.h').read_text())
        self.assertEqual(cpm.count('droplog::enable('), 2)
        n = re.search(r'struct Link \{.*?\n  u32 (.*?);', h, re.S).group(1).count(',') + 1
        self.assertEqual(n, len(FIELDS))
        self.assertEqual(re.search(r'"LNK1 (.*?)\\n"', rg).group(1).count('%u'), n)


HOOK = r'''
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
int spawnle(int m, const char *p, const char *a, ...) { return -1; }  /* the session watcher (rg_watch_once): not run here */
extern int close(int); extern long write(int, const void *, unsigned long); extern long read(int, void *, unsigned long);
extern int unlink(const char *); extern int printf(const char *, ...); extern long strtol(const char *, char **, int);
static int fail;
static int *h_errno_p(void) { static int e = 5; return &e; }
static u32 clk;
static int h_clock(int c, struct rg_ts *t) { t->sec = clk; t->nsec = 0; return 0; }
static long h_write(int fd, const void *b, size_t n) { return fail ? -1 : write(fd, b, n); }
static int h_open(const char *p, int f, ...) { return -1; }
static u32 hex(const char *q, u8 *b) { u32 n = 0; for (; q[0] && q[1]; q += 2) { char t[3] = { q[0], q[1], 0 }; b[n++] = strtol(t, 0, 16); } return n; }
int main(int argc, char **argv) {   /* argv: transport fd, then in:<n> | out:<hex> | fail:<hex>; a second passes with each */
  static u8 b[70000]; char t[RG_LINK_SIZE];
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))h_write; r_read = (long (*)(int, void *, size_t))read;
  r_close = close; r_unlink = unlink; r_clock = h_clock; r_errno = h_errno_p; inited = 1; logfd = -1; ctl_sess = 1;
  rg_pid = 77; transport_fd = strtol(argv[1], 0, 10);
  for (int a = 2; a < argc; a++) {
    clk++;
    if (argv[a][0] == 'i') rg_read_hook(transport_fd, b, strtol(argv[a] + 3, 0, 10));
    else { fail = argv[a][0] == 'f'; u32 n = hex(argv[a] + (fail ? 5 : 4), b); rg_write_hook(transport_fd, b, n); fail = 0; }
  }
  link_text(t, clk * 1000);
  printf("%s", t);
  return 0;
}
'''


@unittest.skipUnless(shutil.which('clang'), 'clang not found')
class LinkRecord(unittest.TestCase):
    def test_counts(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            (d / 'h.c').write_text(HOOK)
            subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(d / 'h'), str(d / 'h.c')], check=True)

            def run(wire, *ops):
                a, b = socket.socketpair()
                b.sendall(wire)
                out = subprocess.run([str(d / 'h'), str(a.fileno())] + list(ops), pass_fds=[a.fileno()], capture_output=True, text=True,
                                     timeout=20, env=dict(os.environ, RGHOOK_PPS=str(d / 'pps'))).stdout
                a.close()
                b.close()
                self.assertTrue(out.startswith('LNK1 ') and out.endswith('\n'), out)
                return dict(zip(FIELDS, map(int, out.split()[1:])))
            msg = control(0xAE01)
            o = lambda s, p='out:': p + packet(s, 5, SESS, msg).hex()
            rg = packet(21, 5, SESS, control(0x5201, b'\x00\x05\x00\x01\x01'))
            wire = packet(20, 5, SESS, msg) + rg + packet(20, 5, SESS, msg) + packet(0, 5, SESS) + packet(22, 5, SESS, msg, ctl=0x60)
            r = run(wire, o(254), o(255), o(0), o(255), 'in:4096')
            self.assertEqual((r['pid'], r['in'], r['again_in'], r['eak_in'], r['rst_in']), (77, 4, 1, 1, 0))
            self.assertEqual((r['out'], r['again_out'], r['wait']), (4, 1, 0))          # 255 twice; 0 follows 255
            self.assertEqual((r['last_out'], r['last_in'], r['rs']), (4000, 5000, 1))
            r = run(packet(0, 5, SESS, ctl=0x10), 'in:4096', o(1), o(2))
            self.assertEqual((r['rst_in'], r['wait'], r['last_in']), (1, 2000, 1000))   # unanswered since the first one
            r = run(b'', o(1), o(2, 'fail:'), o(2))                                     # nothing went out: not "sent again"
            self.assertEqual((r['out'], r['again_out'], r['err_wr']), (2, 0, 5))


if __name__ == '__main__':
    unittest.main()
