"""Factory signs for the clusterhud service (src/hudseen.h, part of src/hud.h), built for the Mac with the DSI stream stubbed.

MINI F54, 2026-12-09: with clusterhud as the MOST sender (installer cluster "chs") the service never saw BMW's navigation draw -
its DSI client gets only what is addressed to it - so BMW's arrow drew over ours and the HUD then stayed blank. The HMI plugin's
client sees everything and forwards the messages the service needs as CHS_M_SEEN datagrams (clusterhud docs/PROTOCOL.md "Factory
signs"). Checked here, against a UDP socket of the test:
  * the cluster's answers to another client's drawing calls go (all the HMI sees of BMW's navigation in the car logs:
    "HUD seen 0101>201f ... op d"), and another client's calls themselves; ours (isOurs) and answers to us do not; the first 32
    data bytes, the whole length, the FNV-1a hash over all of it; HUDSelection status and CarPlay's night mode go;
  * up to 8 records a datagram, at most one datagram per 50 ms, a record waits at most 100 ms (or the worker's flush); what does not
    fit is counted in `dropped`;
  * nothing at all without the cluster "chs" (g_seenOn 0);
  * end to end with clusterhud's own host service (null back end, from CLUSTERHUD_SRC, default ../clusterhud): the service reads
    every record as it was sent (its log), and answers nothing. The factory logic the records feed is clusterhud's own test
    (tests/most/test_most.c t_factory_seen)."""
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHS = Path(os.environ.get('CLUSTERHUD_SRC') or ROOT.parent / 'clusterhud').resolve()
HAVE_CHS = (CHS / 'src/proto/chs_wire.h').exists() and 'CHS_M_SEEN' in (CHS / 'src/proto/chs_wire.h').read_text()

HARNESS = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
extern "C" {
int open(const char *, int, ...);
long read(int, void *, unsigned long);
long write(int, const void *, unsigned long);
int close(int);
int unlink(const char *);
int usleep(unsigned) { return 0; }
}
#include "src/hud.h"
using namespace hud;
static void inject(unsigned char fb, unsigned char inst, unsigned short src, unsigned short dst, unsigned short fkt,
                   unsigned char op, const unsigned char *d, unsigned n) {
  static unsigned char m[2100];
  memset(m, 0, sizeof m);
  m[4] = 2;
  m[12] = (unsigned char)dst; m[13] = (unsigned char)(dst >> 8);
  m[14] = (unsigned char)src; m[15] = (unsigned char)(src >> 8);
  m[16] = fb; m[17] = inst; m[18] = (unsigned char)fkt; m[19] = (unsigned char)(fkt >> 8); m[20] = op;
  m[28] = (unsigned char)n; m[29] = (unsigned char)(n >> 8);
  memcpy(m + 32, d, n);
  static char is[0x50];
  memset(is, 0, sizeof is);
  *(unsigned *)(is + 0x48) = kInfoMessage;
  *(unsigned *)(is + 0x08) = 32 + n;
  *(const unsigned char **)(is + 0x10) = m;
  onData(0, is);
}
static void sCtor(void *, void *, void *, int, unsigned, unsigned, unsigned, const void *, const void *, int) {}
static void sWrite(void *, const void *, unsigned) {}
static int sSend(void *, int) { return 0; }
static void sDtor(void *) {}
static void logLine(const char *m) { printf("# %s\n", m); }
int main() {
  g_log = logLine;
  S.streamCtor = sCtor; S.streamWrite = sWrite; S.streamSend = sSend; S.streamDtor = sDtor;
  static char cli[0x400];
  g_cli = cli; g_attached = 1; g_registered = 1; g_client = 7; g_self = 0x205e; g_host = 0x0101; g_hostOf[0] = 0x0101;
  char line[256];
  static unsigned char d[2000];
  while (fgets(line, sizeof line, stdin)) {
    char cmd[16] = "";
    unsigned a = 0, b = 0, c = 0, e = 0;
    int k = sscanf(line, "%15s %x %x %x %x", cmd, &a, &b, &c, &e);
    (void)k;
    if (!strcmp(cmd, "clock")) g_fakeMs = (unsigned)strtoul(line + 6, 0, 10);
    else if (!strcmp(cmd, "on")) { g_seenOn = (int)a; g_seenPort = b; }
    else if (!strcmp(cmd, "wanted")) printf("WANTED %d\n", seenWanted());
    else if (!strcmp(cmd, "m")) {   // m <fb> <inst> <src> <dst> then a second line: <fkt> <op> <len> <seed>: data seed + i
      char l2[128];
      if (!fgets(l2, sizeof l2, stdin)) break;
      unsigned fkt = 0, op = 0, n = 0, seed = 0;
      sscanf(l2, "%x %x %x %x", &fkt, &op, &n, &seed);
      for (unsigned i = 0; i < n; i++) d[i] = (unsigned char)(seed + i);
      inject((unsigned char)a, (unsigned char)b, (unsigned short)c, (unsigned short)e, (unsigned short)fkt, (unsigned char)op, d, n);
    }
    else if (!strcmp(cmd, "ours")) {  // ours <fkt> <len> <seed>: one of our calls, echoed back from the node (0x2000)
      for (unsigned i = 0; i < b; i++) d[i] = (unsigned char)(c + i);
      noteSent((unsigned short)a, d, b);
      inject(0x82, 0, 0x2000, 0x0101, (unsigned short)a, 6, d, b);
    }
    else if (!strcmp(cmd, "flush")) seenFlush(true);
    else if (!strcmp(cmd, "stats")) printf("STATS %u %u %u\n", g_seenDgrams, g_seenRecs, g_seenLostTotal);
    printf("ok\n");
    fflush(stdout);
  }
}
'''


def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xffffffff
    return h


def data(n, seed):
    return bytes((seed + i) & 255 for i in range(n))


def decode(dg):
    magic, ver, typ, session, seq = struct.unpack_from('<IHHII', dg, 0)
    count, _, dropped, _ = struct.unpack_from('<BBHI', dg, 16)
    recs = []
    for k in range(count):
        o = 24 + k * 52
        src, dst, fb, inst, op, n, fkt, age, full, h = struct.unpack_from('<HHBBBBHHII', dg, o)
        recs.append(dict(src=src, dst=dst, fb=fb, inst=inst, op=op, n=n, fkt=fkt, age=age, full=full, hash=h,
                         d=dg[o + 20:o + 20 + n], pad=dg[o + 20 + n:o + 52]))
    return dict(magic=magic, ver=ver, type=typ, session=session, seq=seq, count=count, dropped=dropped, recs=recs, size=len(dg),
                tail=dg[24 + count * 52:])


def m(fb, inst, src, dst, fkt, op, n, seed=0):
    return ['m %x %x %x %x' % (fb, inst, src, dst), '%x %x %x %x' % (fkt, op, n, seed)]


def nav(fkt, n=8, seed=0, op=6):   # the BMW navigation's call as the HMI sees it (from the node, to the cluster)
    return m(0x82, 0, 0x2000, 0x0101, fkt, op, n, seed)


class HudSeen(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang++'):
            raise unittest.SkipTest('clang++ not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='hud-seen-')
        cls.dir = Path(cls.tmp.name)
        (cls.dir / 'h.cpp').write_text(HARNESS)
        cls.exe = cls.dir / 'h'
        subprocess.run(['clang++', '-std=c++11', '-w', '-DHUD_FAKE_CLOCK', '-DHUD_SWITCHES="%s/sw/"' % cls.dir,
                        '-DHUD_PPS="%s/routeguidance"' % cls.dir, '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', str(cls.exe),
                        str(cls.dir / 'h.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        sw = self.dir / 'sw'
        if sw.exists():
            shutil.rmtree(sw)
        sw.mkdir()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(('127.0.0.1', 0))
        self.sock.settimeout(0.3)
        self.port = self.sock.getsockname()[1]
        self.addCleanup(self.sock.close)

    def run_h(self, *cmds, on=True, port=None):
        pre = ['on 1 %x' % (port or self.port)] if on else []
        r = subprocess.run([str(self.exe)], input='\n'.join(pre + list(cmds)) + '\n', capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.splitlines()

    def got(self):
        out = []
        try:
            while True:
                out.append(decode(self.sock.recv(2000)))
        except socket.timeout:
            pass
        return out

    def recs(self):
        return [r for g in self.got() for r in g['recs']]

    def test_navigation_burst_goes_in_one_datagram(self):
        cmds = ['clock 1000']
        for i, f in enumerate((0x220, 0x21d, 0x21d, 0x20e)):
            cmds += nav(f, n=40 if f == 0x21d else 4, seed=0x10 * i)
        cmds += ['clock 1090'] + nav(0x210, n=6, seed=0x77) + ['clock 1120', 'flush']   # the worker's cycle: all five go
        self.run_h(*cmds)
        g = self.got()
        self.assertEqual(len(g), 1)
        g = g[0]
        self.assertEqual((g['magic'], g['ver'], g['type'], g['session'], g['size']), (0x31534843, 1, 16, 0, 16 + 424))
        self.assertEqual((g['count'], g['dropped']), (5, 0))
        self.assertEqual(g['tail'], bytes(len(g['tail'])))                  # records past count are zero
        r = g['recs']
        self.assertEqual([x['fkt'] for x in r], [0x220, 0x21d, 0x21d, 0x20e, 0x210])
        self.assertEqual({(x['src'], x['dst'], x['fb'], x['inst'], x['op']) for x in r}, {(0x2000, 0x0101, 0x82, 0, 6)})
        p = r[1]                                                            # a 40-byte polygon: 32 bytes, the whole length and hash
        self.assertEqual((p['n'], p['full'], p['d'], p['hash']), (32, 40, data(32, 0x10), fnv(data(40, 0x10))))
        self.assertEqual(p['pad'], b'')
        self.assertEqual((r[0]['n'], r[0]['full'], r[0]['hash']), (4, 4, fnv(data(4, 0))))
        self.assertEqual([x['age'] for x in r], [120, 120, 120, 120, 30])

    def test_our_calls_and_answers_to_us_do_not_go(self):
        self.run_h('clock 1000', 'ours 21d 1c 5', 'ours 220 2 0',
                   *m(0x82, 0, 0x0101, 0x205e, 0x21d, 0xd, 3),          # the cluster's answer to us
                   *m(0x82, 0, 0x205e, 0x0101, 0x21d, 6, 8),            # from our own device
                   *m(0x82, 0, 0x0101, 0x205e, 0x22b, 0xd, 7),          # a set-up answer to us
                   *m(0x82, 0, 0x0101, 0x205a, 0xc02, 0xd, 6),          # an answer outside 200..22B / C03..C09
                   *m(0x82, 0, 0x0101, 0x205a, 0x21d, 0x9, 3),          # an ErrorAck to another client
                   *m(0x82, 0, 0x2000, 0x0101, 0x300, 0, 8),            # a type 4 batch: not a call the service counts
                   *m(0x52, 0, 0x2000, 0x0101, 0x21d, 6, 8),            # another FBlock
                   'clock 2000', 'flush')
        self.assertEqual(self.recs(), [])

    def test_answers_to_the_navigation_go(self):
        # BMW's navigation drawing, as the HMI sees it: the cluster's answers to its client 201f
        self.run_h('clock 1000', *m(0x82, 0, 0x0101, 0x201f, 0x220, 0xd, 2, 0), *m(0x82, 0, 0x0101, 0x201f, 0x21d, 0xd, 3, 5),
                   *m(0x82, 0, 0x0101, 0x201f, 0x20e, 0xd, 4, 9), *m(0x82, 0, 0x0101, 0x201f, 0x210, 0xd, 3, 0xc),
                   'clock 1200', 'flush')
        r = self.recs()
        self.assertEqual([(x['src'], x['dst'], x['fkt'], x['op'], x['full']) for x in r],
                         [(0x0101, 0x201f, 0x220, 0xd, 2), (0x0101, 0x201f, 0x21d, 0xd, 3), (0x0101, 0x201f, 0x20e, 0xd, 4),
                          (0x0101, 0x201f, 0x210, 0xd, 3)])
        self.assertEqual(r[1]['hash'], fnv(data(3, 5)))

    def test_hudselection_setup_texts_and_night_go(self):
        self.run_h('clock 1000',
                   *m(0x82, 0, 0x0101, 0x205a, 0xc01, 0xc, 2, 0x7c),    # HUDSelection status to the HMI
                   *m(0x82, 2, 0x0101, 0x205a, 0x22b, 0xd, 7, 0),       # FrameAddItem answer to the navigation (82/02)
                   *m(0x82, 0, 0x0101, 0x205a, 0x200, 0xd, 4, 0),       # CreateInstance answer
                   *m(0x82, 0, 0x0101, 0x205a, 0x210, 0xd, 3, 0),       # SetText answer
                   *m(0x24, 0x70, 0x2000, 0x0102, 0xcd7, 6, 3, 0),      # CarPlay's night mode (24/70 CD7)
                   'clock 1200', 'flush')
        r = self.recs()
        self.assertEqual([(x['fb'], x['inst'], x['fkt'], x['op']) for x in r],
                         [(0x82, 0, 0xc01, 0xc), (0x82, 2, 0x22b, 0xd), (0x82, 0, 0x200, 0xd), (0x82, 0, 0x210, 0xd),
                          (0x24, 0x70, 0xcd7, 6)])
        self.assertEqual(r[0]['d'], bytes([0x7c, 0x7d]))

    def test_rate_eight_a_datagram_one_per_50_ms_rest_counted(self):
        cmds = ['clock 1000']
        for i in range(30):                                     # 30 calls in the same millisecond
            cmds += nav(0x21d, n=8, seed=i)
        cmds += ['stats', 'clock 1030'] + nav(0x21d, n=8, seed=0x40) + ['clock 1060', 'flush', 'stats']
        out = self.run_h(*cmds)
        g = self.got()
        self.assertEqual([x['count'] for x in g], [8, 8])
        self.assertEqual([x['recs'][0]['d'][0] for x in g], [0, 8])    # the first 8, then the next 8 that found room
        self.assertEqual(g[0]['dropped'], 0)
        # 8 sent at once (the first datagram may go at once), 8 queued behind them (the 50 ms gap), 14 + the one at 1030 left out
        self.assertEqual(g[1]['dropped'], 15)
        st = [l for l in out if l.startswith('STATS')]
        self.assertEqual(st[-1], 'STATS 2 16 15')

    def test_tail_waits_for_the_next_message_or_the_worker(self):
        self.run_h('clock 1000', *nav(0x21d), 'clock 1050', *m(0x82, 0, 0x0101, 0x205e, 0x210, 0xd, 3))  # 50 ms: not yet
        self.assertEqual(self.got(), [])
        self.run_h('clock 1000', *nav(0x21d), 'clock 1100', *m(0x82, 0, 0x0101, 0x205e, 0x210, 0xd, 3))  # 100 ms: goes
        self.assertEqual(len(self.recs()), 1)
        self.run_h('clock 1000', *nav(0x21d), 'clock 1010', 'flush')                                      # the worker: goes
        self.assertEqual(len(self.recs()), 1)

    def test_nothing_without_chs(self):
        self.run_h('clock 1000', *nav(0x21d), *nav(0x220), 'clock 2000', 'flush', 'stats', on=False)
        self.assertEqual(self.got(), [])
        (self.dir / 'sw' / 'cluster').write_text('most\n')
        self.assertIn('WANTED 0', self.run_h('wanted', on=False))
        (self.dir / 'sw' / 'cluster').write_text('chs\n')
        self.assertIn('WANTED 1', self.run_h('wanted', on=False))


@unittest.skipUnless(HAVE_CHS and shutil.which('clang++') and shutil.which('make'),
                     'no clusterhud checkout with CHS_M_SEEN (CLUSTERHUD_SRC)')
class HudSeenService(unittest.TestCase):
    """The records through clusterhud's own host service (null back end), as the HMI plugin sends them on the unit."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='hud-seen-svc-')
        d = Path(cls.tmp.name)
        svc = os.environ.get('CLUSTERHUD_SVC')
        if not svc:
            out = d / 'svc-out'
            subprocess.run(['make', '-C', str(CHS), 'OUT=%s' % out, '%s/clusterhud-svc' % out], check=True, capture_output=True)
            svc = str(out / 'clusterhud-svc')
        cls.svc = svc
        (d / 'h.cpp').write_text(HARNESS)
        cls.exe = d / 'h'
        subprocess.run(['clang++', '-std=c++11', '-w', '-DHUD_FAKE_CLOCK', '-DHUD_SWITCHES="%s/sw/"' % d,
                        '-DHUD_PPS="%s/routeguidance"' % d, '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', str(cls.exe),
                        str(d / 'h.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_service_reads_every_record(self):
        t = Path(tempfile.mkdtemp(prefix='hud-seen-'))
        self.addCleanup(shutil.rmtree, t, True)
        (t / 'shm').mkdir()
        (t / 'home' / 'prefs').mkdir(parents=True)
        (t / 'home' / 'prefs' / 'keep').write_text('')
        (t / 'home' / 'prefs' / 'log').write_text('2')
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
        s.close()
        env = dict(os.environ, CHS_PORT=str(port), CHS_SHM_DIR=str(t / 'shm'), CLUSTERHUD_HOME=str(t / 'home'),
                   CHS_NULL_FAMILY='mini-f5x-hud')
        p = subprocess.Popen([self.svc], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(p.wait)
        self.addCleanup(p.kill)
        for _ in range(100):
            if (t / 'shm' / 'clusterhud-state').exists():
                break
            time.sleep(0.05)
        cmds = ['on 1 %x' % port, 'clock 1000']
        for i, f in enumerate((0x220, 0x21d, 0x21d, 0x20e)):
            cmds += nav(f, n=40 if f == 0x21d else 4, seed=0x10 * i)
        cmds += m(0x82, 0, 0x0101, 0x205a, 0xc01, 0xc, 2, 0x7c) + ['clock 1200', 'flush']
        r = subprocess.run([str(self.exe)], input='\n'.join(cmds) + '\n', capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr)
        log = t / 'shm' / 'clusterhud-null.log'
        want = ['seen 2000>0101 82/00 fkt 220 op 6 n 4 full 4 hash %08x d0 00' % fnv(data(4, 0)),
                'seen 2000>0101 82/00 fkt 21d op 6 n 32 full 40 hash %08x d0 10' % fnv(data(40, 0x10)),
                'seen 2000>0101 82/00 fkt 21d op 6 n 32 full 40 hash %08x d0 20' % fnv(data(40, 0x20)),
                'seen 2000>0101 82/00 fkt 20e op 6 n 4 full 4 hash %08x d0 30' % fnv(data(4, 0x30)),
                'seen 0101>205a 82/00 fkt c01 op c n 2 full 2 hash %08x d0 7c' % fnv(data(2, 0x7c))]
        text = ''
        for _ in range(60):
            text = log.read_text() if log.exists() else ''
            if all(w in text for w in want):
                break
            time.sleep(0.05)
        lines = [l for l in text.splitlines() if ' seen ' in l or l.startswith('seen ')]
        self.assertEqual([l[l.index('seen '):] for l in lines], want, text)
        svclog = (t / 'shm' / 'clusterhud.log').read_text() if (t / 'shm' / 'clusterhud.log').exists() else ''
        self.assertIn('MOST messages from another process (SEEN)', svclog)


if __name__ == '__main__':
    unittest.main()
