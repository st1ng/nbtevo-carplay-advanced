"""Tester options > "Fuel range to iPhone (test)" (switch vehicle_status): the car's fuel range to the iPhone (iAP2 VehicleStatus).

  * librghook (rghook.c), built for this computer and driven over a socket pair as mm-ipod's driver and the iPhone would: the
    identification gets component 21 and the three messages; StartVehicleStatusUpdates (0xA100) reaches the driver as the substitute
    and is answered with VehicleStatusUpdate (0xA101) as the next packet of the link, later driver packets move up by one; updates
    only while the link is idle and at most once a second; StopVehicleStatusUpdates ends them; IdentificationRejected (0x1D03) turns
    it off until the next reboot; without the switch the identification is as before.
  * the menu plugin's MOST client (hud.h rangeSeen): the cluster's CRangeTankStatus (E0 0x512) and CKombiExternalDisplay (E0 0x504) to
    the range file."""
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINK = r'''
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
extern int open(const char *, int, ...); extern int close(int); extern long write(int, const void *, unsigned long);
extern long read(int, void *, unsigned long); extern int unlink(const char *); extern int rename(const char *, const char *);
extern int printf(const char *, ...); extern long strtol(const char *, char **, int); extern int fflush(void *);
#ifdef __APPLE__
#define HOST_WCT 0x601
#else
#define HOST_WCT 0x241
#endif
static int h_open(const char *p, int f, ...) { return f ? open(p, HOST_WCT, 0644) : open(p, 0); }
static long h_write(int fd, const void *b, size_t n) { return write(fd, b, n); }
static long h_read(int fd, void *b, size_t n) { return read(fd, b, n); }
static u32 fake_ms = 100000;
static int h_clock(int c, struct rg_ts *t) { t->sec = fake_ms / 1000; t->nsec = (long)(fake_ms % 1000) * 1000000; return 0; }
int spawnle(int m, const char *p, const char *a, ...) { return -1; }
/* commands on stdin, one a line:
     w <hex>    the driver writes these bytes (rg_write_hook)
     r          the driver reads once (rg_read_hook, a 4096-byte buffer): prints "drv <hex>" when it got bytes
     t <ms>     the clock moves on
   After each command, what the hook wrote to the iPhone is read from the other end ("tx <hex>" per write() of bytes). */
int main(int argc, char **argv) {   /* argv: transport fd */
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))h_write; r_read = (long (*)(int, void *, size_t))h_read;
  r_close = close; r_unlink = unlink; r_rename = rename; r_clock = h_clock; inited = 1; logfd = -2;
  transport_fd = (int)strtol(argv[1], 0, 10);
  static char line[20000];
  static unsigned char b[8192];
  for (;;) {
    long k = 0;
    char c;
    while ((k < (long)sizeof line - 1) && read(0, &c, 1) == 1 && c != '\n') line[k++] = c;
    line[k] = 0;
    if (!k) break;
    if (line[0] == 'w') {
      unsigned n = 0;
      for (const char *q = line + 2; q[0] && q[1]; q += 2) {
        unsigned v; char h[3] = { q[0], q[1], 0 }; v = (unsigned)strtol(h, 0, 16); b[n++] = (unsigned char)v;
      }
      rg_write_hook(transport_fd, b, n);
    } else if (line[0] == 'r') {
      long r = rg_read_hook(transport_fd, b, 4096);
      if (r > 0) { printf("drv "); for (long i = 0; i < r; i++) printf("%02x", b[i]); printf("\n"); }
    } else if (line[0] == 't') {
      fake_ms += (u32)strtol(line + 2, 0, 10);
    }
    printf(".\n");
    fflush(0);
  }
  return 0;
}
'''
HUD = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
static void inject(unsigned short fkt, const unsigned char *d, unsigned n) {
  static unsigned char m[96];
  memset(m, 0, sizeof m);
  m[4] = 2;
  m[12] = 0x20; m[13] = 0x20; m[14] = 0x01; m[15] = 0x01;
  m[16] = 0xE0; m[17] = 0; m[18] = (unsigned char)fkt; m[19] = (unsigned char)(fkt >> 8); m[20] = 0xC;
  m[28] = (unsigned char)n;
  memcpy(m + 32, d, n);
  static char is[0x50];
  memset(is, 0, sizeof is);
  *(unsigned *)(is + 0x48) = kInfoMessage;
  *(unsigned *)(is + 0x08) = 32 + n;
  *(const unsigned char **)(is + 0x10) = m;
  onData(0, is);
}
static void show() {
  char b[64] = "";
  int fd = open(RANGE_FILE, 0);
  if (fd >= 0) { long n = read(fd, b, sizeof b - 1); b[n > 0 ? n : 0] = 0; close(fd); }
  for (char *q = b; *q; q++) if (*q == '\n') *q = 0;
  printf("%s\n", fd >= 0 ? b : "(none)");
}
int main() {
  static const unsigned char f99[] = { 0, 0, 3, 0x0a, 0, 9, 0, 0, 0x63 }, f98[] = { 0, 0, 3, 0x0a, 0, 9, 1, 0, 0x62 },
                             bad[] = { 0, 0, 3, 0x0a, 0, 9, 2, 0, 0x50 }, unk[] = { 0, 0, 3, 0x0a, 0, 9, 0, 0x0f, 0xff },
                             d504[] = { 0, 0, 0, 0x5a, 0, 0, 0 }, d504bad[] = { 0, 0, 0x0f, 0xfd, 0, 0, 0 };
  inject(0x512, f99, 9); show();            /* off: nothing */
  listenRange(true);                        /* (no MOST service here: the client is not started) */
  inject(0x512, f99, 9); show();
  inject(0x512, f98, 9); show();
  inject(0x512, bad, 9); show();            /* state 2: not taken */
  inject(0x512, unk, 9); show();            /* 0xFFF: not taken */
  inject(0x512, f99, 8); show();            /* too short */
  inject(0x504, d504bad, 7); show();        /* 0xFFD: not taken */
  inject(0x504, d504, 7); show();           /* the displayed range wins */
  inject(0x512, f99, 9); show();            /* ... for a minute */
  listenRange(false); show();
  return 0;
}
'''


def cks(b):
    return (0x100 - (sum(b) & 0xff)) & 0xff


SESS = 1


def packet(seq, ack, payload=b'', sess=SESS, ctl=0x40):
    ln = 9 + (len(payload) + 1 if payload else 0)
    h = bytes([0xff, 0x5a]) + struct.pack('>H', ln) + bytes([ctl, seq & 0xff, ack & 0xff, sess])
    h += bytes([cks(h)])
    return h + (payload + bytes([cks(payload)]) if payload else b'')


def control(mid, params=b''):
    return b'\x40\x40' + struct.pack('>HH', 6 + len(params), mid) + params


def tlv(pid, v=b''):
    return struct.pack('>HH', len(v) + 4, pid) + v


def params(body):
    out, i = [], 0
    while i + 4 <= len(body):
        ln, pid = struct.unpack('>HH', body[i:i + 4])
        out.append((pid, body[i + 4:i + ln]))
        i += ln
    return out


def parse(pk):
    """(seq, ack, message id, params) of one link packet"""
    ln = struct.unpack('>H', pk[2:4])[0]
    assert len(pk) == ln and cks(pk[:8]) == pk[8] and cks(pk[9:-1]) == pk[-1], pk.hex()
    m = pk[9:-1]
    return pk[5], pk[6], struct.unpack('>H', m[4:6])[0], params(m[6:])


IDENT = control(0x1D01, tlv(0, b'Car\0') + tlv(6, struct.pack('>HH', 0xEA02, 0xAE00)) + tlv(7, struct.pack('>HHH', 0xEA00, 0xAE01, 0xAE02))
                + tlv(20, tlv(0, struct.pack('>H', 0x0F00)) + tlv(1, b'BMW\0')))
SYN = packet(0x2b, 0, bytes([1, 0x10, 0x10, 0x00, 0x03, 0xe8, 0x00, 0x64, 0x05, 0x1e]) + bytes([SESS, 0, 1, 2, 2, 1]), sess=0, ctl=0x80)


class Link:
    def __init__(self, exe, d):
        self.a, self.b = socket.socketpair()
        self.a.setblocking(False)
        self.b.settimeout(0.05)
        env = dict(os.environ, RGHOOK_CFG=str(d / 'cfg'), RGHOOK_PPS=str(d / 'pps'), RGHOOK_LOG=str(d / 'log'))
        self.p = subprocess.Popen([str(exe), str(self.a.fileno())], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                  pass_fds=[self.a.fileno()], env=env)
        self.a.close()

    def cmd(self, c):
        self.p.stdin.write(c + '\n')
        self.p.stdin.flush()
        out = []
        while True:
            line = self.p.stdout.readline()
            if line in ('.\n', ''):
                break
            out.append(line.strip())
        return out

    def phone_got(self):
        """the packets the hook wrote to the iPhone since the last call"""
        data = b''
        while True:
            try:
                k = self.b.recv(65536)
            except (socket.timeout, BlockingIOError):
                break
            if not k:
                break
            data += k
        pks, i = [], 0
        while i < len(data):
            ln = struct.unpack('>H', data[i + 2:i + 4])[0]
            pks.append(data[i:i + ln])
            i += ln
        return pks

    def drv_write(self, pk):
        self.cmd('w ' + pk.hex())
        return self.phone_got()

    def phone_send(self, pk):
        self.b.sendall(pk)
        out = self.cmd('r')
        return [bytes.fromhex(x[4:]) for x in out if x.startswith('drv ')]

    def close(self):
        self.p.stdin.close()
        self.p.wait(timeout=10)
        self.p.stdout.close()
        self.b.close()


class VehicleStatusLink(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='vehicle-status-')
        d = Path(cls.tmp.name)
        (d / 'h.c').write_text(LINK)
        cls.exe = d / 'h'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-DVS_RANGE="%s"' % (d / 'range'), '-DVS_REJECTED="%s"' % (d / 'rejected'),
                        '-o', str(cls.exe), str(d / 'h.c')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        self.d = Path(self.tmp.name)
        (self.d / 'cfg').mkdir(exist_ok=True)
        for f in ('cfg/vehicle_status', 'cfg/range_warn_km', 'range', 'rejected', 'log'):
            if (self.d / f).exists():
                (self.d / f).unlink()

    def identify(self, link):
        """SYN, the identification (patched by the hook), accepted and authenticated: (patched identification's params, the injected
        StartRouteGuidanceUpdates' seq)"""
        link.drv_write(SYN)
        got = link.drv_write(packet(10, 0x40, IDENT))
        self.assertEqual(len(got), 1)
        seq, _, mid, ps = parse(got[0])
        self.assertEqual((seq, mid), (10, 0x1D01))
        link.phone_send(packet(0x41, 10, control(0x1D02)))
        link.phone_send(packet(0x42, 10, control(0xAA05)))
        start = link.phone_got()
        self.assertEqual([parse(p)[2] for p in start], [0x5200])
        return dict(ps), parse(start[0])[0]

    def test_off(self):
        link = Link(self.exe, self.d)
        ps, _ = self.identify(link)
        self.assertNotIn(21, ps)
        self.assertEqual(ps[6], struct.pack('>HHHH', 0xEA02, 0xAE00, 0x5200, 0x5203))
        self.assertEqual(ps[7], struct.pack('>HHHHHH', 0xEA00, 0xAE01, 0xAE02, 0x5201, 0x5202, 0x5204))
        # an 0xA100 goes to the driver as it is (the hook does not declare it)
        drv = link.phone_send(packet(0x43, 11, control(0xA100, tlv(3))))
        self.assertEqual(parse(drv[0])[2], 0xA100)
        link.close()

    def test_updates(self):
        (self.d / 'cfg/vehicle_status').write_text('1')
        (self.d / 'range').write_text('CFR1 120 1\n')
        link = Link(self.exe, self.d)
        ps, s0 = self.identify(link)  # s0 = 11: the StartRouteGuidanceUpdates
        self.assertEqual(ps[6], struct.pack('>HHHHH', 0xEA02, 0xAE00, 0x5200, 0x5203, 0xA101))
        self.assertEqual(ps[7], struct.pack('>HHHHHHHH', 0xEA00, 0xAE01, 0xAE02, 0x5201, 0x5202, 0x5204, 0xA100, 0xA102))
        self.assertEqual(params(ps[21]), [(0, struct.pack('>H', 0x0F21)), (3, b''), (6, b'')])
        self.assertIn(20, ps)  # the factory's own components stay

        # the start request: the driver gets the substitute, the iPhone the range at the driver's next read
        drv = link.phone_send(packet(0x43, s0, control(0xA100, tlv(3) + tlv(4) + tlv(6))))
        self.assertEqual(parse(drv[0])[:3], (0x43, s0 - 1, 0xAE01))  # ack in the driver's numbering (one injected so far)
        self.assertEqual(link.phone_got(), [])
        link.cmd('r')
        got = link.phone_got()
        self.assertEqual(len(got), 1)
        seq, ack, mid, p = parse(got[0])
        self.assertEqual((seq, ack, mid), (s0 + 1, 0x43, 0xA101))
        self.assertEqual(p, [(3, struct.pack('>H', 120)), (6, b'\x00')])

        # the driver's next packet moves up by two (StartRouteGuidanceUpdates and this one)
        got = link.drv_write(packet(11, 0x43, control(0xAE00)))
        self.assertEqual(parse(got[0])[:3], (s0 + 2, 0x43, 0xAE00))

        # a change while the iPhone has not acknowledged that packet: held
        (self.d / 'range').write_text('CFR1 45 2\n')
        link.cmd('t 2000')
        link.cmd('r')
        self.assertEqual(link.phone_got(), [])
        # acknowledged: sent, the warning on (45 <= 50)
        link.phone_send(packet(0, s0 + 2))
        link.cmd('t 1000')
        link.cmd('r')
        got = link.phone_got()
        self.assertEqual(parse(got[0])[2:], (0xA101, [(3, struct.pack('>H', 45)), (6, b'\x01')]))
        link.phone_send(packet(0, s0 + 3))
        # at most once a second
        (self.d / 'range').write_text('CFR1 44 3\n')
        link.cmd('t 1001')
        link.cmd('r')
        self.assertEqual(len(link.phone_got()), 1)
        link.phone_send(packet(0, s0 + 4))
        (self.d / 'range').write_text('CFR1 43 4\n')
        link.cmd('t 300')
        link.cmd('r')
        self.assertEqual(link.phone_got(), [])
        link.cmd('t 800')
        link.cmd('r')
        self.assertEqual(parse(link.phone_got()[0])[3][0], (3, struct.pack('>H', 43)))
        link.phone_send(packet(0, s0 + 5))
        # hysteresis: off again only above 65 km
        (self.d / 'range').write_text('CFR1 60 5\n')
        link.cmd('t 1100')
        link.cmd('r')
        self.assertEqual(parse(link.phone_got()[0])[3], [(3, struct.pack('>H', 60)), (6, b'\x01')])
        link.phone_send(packet(0, s0 + 6))
        (self.d / 'range').write_text('CFR1 300 6\n')
        link.cmd('t 1100')
        link.cmd('r')
        self.assertEqual(parse(link.phone_got()[0])[3], [(3, struct.pack('>H', 300)), (6, b'\x00')])
        link.phone_send(packet(0, s0 + 7))
        # stopped: nothing more
        drv = link.phone_send(packet(0x44, s0 + 7, control(0xA102)))
        self.assertEqual(parse(drv[0])[2], 0xAE01)
        (self.d / 'range').write_text('CFR1 290 7\n')
        link.cmd('t 2000')
        link.cmd('r')
        self.assertEqual(link.phone_got(), [])
        log = (self.d / 'log').read_text()
        self.assertIn('VehicleStatus: the iPhone started the updates: range 1, warning 1 (temperature asked 1: not sent)', log)
        self.assertIn('VehicleStatus: the iPhone stopped the updates', log)
        link.close()

    def test_own_threshold_and_range_only(self):
        (self.d / 'cfg/vehicle_status').write_text('1')
        (self.d / 'cfg/range_warn_km').write_text('80\n')
        (self.d / 'range').write_text('CFR1 75 1\n')
        link = Link(self.exe, self.d)
        _, s0 = self.identify(link)
        link.phone_send(packet(0x43, s0, control(0xA100, tlv(3))))  # the range only
        link.cmd('r')
        self.assertEqual(parse(link.phone_got()[0])[3], [(3, struct.pack('>H', 75))])
        link.close()

    def test_no_range_yet(self):
        (self.d / 'cfg/vehicle_status').write_text('1')
        link = Link(self.exe, self.d)
        _, s0 = self.identify(link)
        link.phone_send(packet(0x43, s0, control(0xA100, tlv(3) + tlv(6))))
        link.cmd('r')
        self.assertEqual(link.phone_got(), [])  # nothing until the range file exists
        (self.d / 'range').write_text('CFR1 500 1\n')
        link.cmd('t 1000')
        link.cmd('r')
        self.assertEqual(parse(link.phone_got()[0])[3], [(3, struct.pack('>H', 500)), (6, b'\x00')])
        link.close()

    def test_rejected(self):
        (self.d / 'cfg/vehicle_status').write_text('1')
        link = Link(self.exe, self.d)
        link.drv_write(SYN)
        got = link.drv_write(packet(10, 0x40, IDENT))
        self.assertIn(21, dict(parse(got[0])[3]))
        link.phone_send(packet(0x41, 10, control(0x1D03, tlv(21))))
        self.assertTrue((self.d / 'rejected').exists())
        # the driver identifies again: as the factory's (with route guidance)
        got = link.drv_write(packet(11, 0x41, IDENT))
        ps = dict(parse(got[0])[3])
        self.assertNotIn(21, ps)
        self.assertNotIn(struct.pack('>H', 0xA101), ps[6])
        self.assertIn(30, ps)
        self.assertIn('IdentificationRejected: vehicle status off until the next reboot', (self.d / 'log').read_text())
        link.close()


class RangeFromMost(unittest.TestCase):
    def test_range_file(self):
        if not shutil.which('clang++'):
            self.skipTest('clang++ not found')
        with tempfile.TemporaryDirectory() as t:
            d = Path(t)
            (d / 'h.cpp').write_text(HUD)
            exe = d / 'h'
            subprocess.run(['clang++', '-std=c++17', '-w', '-I', str(ROOT), '-I', str(ROOT / 'src'),
                            '-DRANGE_FILE="%s"' % (d / 'range'), '-DHUD_SWITCHES="%s/"' % d, '-o', str(exe), str(d / 'h.cpp')], check=True)
            out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.splitlines()
            self.assertEqual(out, ['(none)', 'CFR1 99 1', 'CFR1 98 2', 'CFR1 98 2', 'CFR1 98 2', 'CFR1 98 2', 'CFR1 98 2', 'CFR1 90 3',
                                   'CFR1 90 3', '(none)'])


if __name__ == '__main__':
    unittest.main()
