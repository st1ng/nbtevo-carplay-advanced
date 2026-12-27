"""librghook.so's iAP2 link layer (src/rghook.c read() / write() hooks), built for this computer: what mm-ipod's driver receives.

An iAP2 byte stream (link packets of the control session, route-guidance messages among them) is written into one end of a socket
pair in uneven chunks, with pauses, as a Bluetooth or Wi-Fi transport delivers it; the hooked read() is called on the other end with
the driver's buffer size. The driver must get exactly the stream it would get without the hook, in order, except that every
route-guidance packet (0x5201 / 0x5202 / 0x5204) is replaced by the 16-byte substitute (an empty PowerUpdate 0xAE01, same header).
Small buffers matter: a route-guidance packet split across reads is held back whole, and the driver's reads on a wireless link can
be smaller than such a packet."""
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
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
extern void *__stdoutp;
#define H_OUT __stdoutp
#else
#define HOST_WCT 0x241
extern void *stdout;
#define H_OUT stdout
#endif
static int h_open(const char *p, int f, ...) { return f ? open(p, HOST_WCT, 0644) : open(p, 0); }
static long h_write(int fd, const void *b, size_t n) { return write(fd, b, n); }
static long h_read(int fd, void *b, size_t n) { return read(fd, b, n); }
int spawnle(int m, const char *p, const char *a, ...) { return -1; }
int main(int argc, char **argv) {   /* argv: transport fd, the driver's buffer size, control session id */
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))h_write; r_read = (long (*)(int, void *, size_t))h_read;
  r_close = close; r_unlink = unlink; r_rename = rename; inited = 1; logfd = -1;
  transport_fd = (int)strtol(argv[1], 0, 10);
  unsigned n = (unsigned)strtol(argv[2], 0, 10);
  ctl_sess = (int)strtol(argv[3], 0, 10);
  static unsigned char b[70000];
  for (;;) {
    long r = rg_read_hook(transport_fd, b, n);
    if (r <= 0) break;
    if ((unsigned long)r > n) { printf("OVERRUN %ld > %u\n", r, n); return 2; }
    for (long i = 0; i < r; i++) printf("%02x", b[i]);
    printf("\n");
    fflush(H_OUT);
  }
  printf("END %u\n", held_len);
  return 0;
}
'''


def cks(b):
    return (0x100 - (sum(b) & 0xff)) & 0xff


def packet(seq, ack, sess, payload=b'', ctl=0x40):
    """one iAP2 link packet: ff 5a len ctl seq ack session hcs, payload, pcs"""
    ln = 9 + (len(payload) + 1 if payload else 0)
    h = bytes([0xff, 0x5a]) + struct.pack('>H', ln) + bytes([ctl, seq & 0xff, ack & 0xff, sess])
    h += bytes([cks(h)])
    return h + (payload + bytes([cks(payload)]) if payload else b'')


def control(mid, params=b''):
    return b'\x40\x40' + struct.pack('>HH', 6 + len(params), mid) + params


def tlv(pid, v):
    return struct.pack('>HH', len(v) + 4, pid) + v


def substitute(pkt):
    """what the hook hands the driver for a route-guidance packet: same header, 40 40 00 06 ae 01"""
    h = bytearray(pkt[:9])
    h[2:4] = struct.pack('>H', 16)
    h[8] = cks(h[:8])
    pl = b'\x40\x40\x00\x06\xae\x01'
    return bytes(h) + pl + bytes([cks(pl)])


SESS = 1


def stream():
    """(bytes on the wire, bytes the driver must get): control traffic, data on another session, acks, and route guidance with
    long names (a few hundred bytes each, larger than a small read)"""
    wire, want = b'', b''
    seq = 10
    road = b'Avenue of the Long Street Names Which Do Not End Soon ' * 4
    for k in range(12):
        items = [
            packet(seq, 5, SESS, control(0xAE01)),                                       # a message the driver knows
            packet(seq + 1, 5, 2, bytes(range(200)) * 2),                               # another session's data (400 bytes)
            packet(0, 5, SESS),                                                          # ack only
            packet(seq + 2, 5, SESS, control(0x5201, tlv(1, b'\x01') + tlv(3, road + b'\0')
                                             + tlv(13, struct.pack('>H', k)))),          # RouteGuidanceUpdate, ~250 bytes
            packet(seq + 3, 5, SESS, control(0x5202, tlv(1, struct.pack('>H', k)) + tlv(3, b'\x02')
                                             + tlv(4, road + b'\0') + tlv(2, road + road + b'\0'))),   # maneuver, ~700 bytes
        ]
        for p in items:
            wire += p
            mid = struct.unpack('>H', p[13:15])[0] if len(p) > 15 and p[9:11] == b'\x40\x40' and p[7] == SESS else 0
            want += substitute(p) if mid in (0x5201, 0x5202, 0x5204) else p
        seq += 4
    return wire, want


class RgHookLink(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='rghook-link-')
        d = Path(cls.tmp.name)
        (d / 'h.c').write_text(HARNESS)
        cls.exe = d / 'h'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'h.c')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def through(self, wire, n, chunks, pause=0.004):
        """the wire bytes written in the given chunk sizes (cycled), the hooked read() with buffer n: the bytes the driver got"""
        a, b = socket.socketpair()
        env = dict(os.environ, RGHOOK_PPS=str(Path(self.tmp.name) / 'pps'), RGHOOK_LOG=str(Path(self.tmp.name) / 'log'))
        p = subprocess.Popen([str(self.exe), str(a.fileno()), str(n), str(SESS)], stdout=subprocess.PIPE, text=True,
                             pass_fds=[a.fileno()], env=env)
        a.close()

        def feed():
            i = k = 0
            while i < len(wire):
                c = chunks[k % len(chunks)]
                b.sendall(wire[i:i + c])
                i += c
                k += 1
                time.sleep(pause)
            b.close()
        t = threading.Thread(target=feed)
        t.start()
        out, _ = p.communicate(timeout=60)
        t.join()
        lines = out.split('\n')
        self.assertNotIn('OVERRUN', out)
        end = [i for i, l in enumerate(lines) if l.startswith('END ')]
        self.assertEqual(len(end), 1, out[-200:])
        return bytes.fromhex(''.join(lines[:end[0]])), int(lines[end[0]].split()[1])

    def test_large_reads(self):
        wire, want = stream()
        for chunks in ([4096], [1000, 37, 512], [9, 3, 100], [1]):
            got, held = self.through(wire, 65536, chunks, pause=0.001 if chunks == [1] else 0.004)
            self.assertEqual(got, want, chunks)
            self.assertEqual(held, 0)

    def test_small_reads_keep_the_order(self):
        """the driver's buffer smaller than a route-guidance packet that arrives split (a wireless link's small reads)"""
        wire, want = stream()
        for n in (64, 200, 512):
            for chunks in ([300, 50], [700, 10, 400], [128]):
                got, held = self.through(wire, n, chunks)
                self.assertEqual(got, want, (n, chunks))
                self.assertEqual(held, 0, (n, chunks))

    def test_tiny_reads(self):
        """buffers smaller than the 16-byte substitute: what does not fit comes with the next read, still in order"""
        wire, want = stream()
        for n in (12, 9):
            got, held = self.through(wire[:6000], n, [300, 50], pause=0.001)
            self.assertEqual(got, want[:len(got)], n)
            self.assertGreater(len(got), 2000, n)

    def test_route_guidance_longer_than_the_hold_buffer(self):
        """one that cannot be held whole goes on unchanged (the driver gets it as before 1.3.1); the stream stays in order"""
        road = b'Avenue of the Long Street Names Which Do Not End Soon ' * 400          # ~21 KB
        big = packet(40, 5, SESS, control(0x5202, tlv(1, struct.pack('>H', 3)) + tlv(4, road + b'\0')))
        small = packet(41, 5, SESS, control(0x5201, tlv(1, b'\x01')))
        known = packet(42, 5, SESS, control(0xAE01))
        wire = known + big + small + known
        got, held = self.through(wire, 4096, [1500])
        self.assertEqual(got, known + big + substitute(small) + known)
        self.assertEqual(held, 0)


WRITE_HARNESS = r"""
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
extern int open(const char *, int, ...); extern int close(int); extern long write(int, const void *, unsigned long);
extern long read(int, void *, unsigned long); extern int unlink(const char *); extern int rename(const char *, const char *);
extern int printf(const char *, ...); extern long strtol(const char *, char **, int);
int spawnle(int m, const char *p, const char *a, ...) { return -1; }
static unsigned cap;
static long h_write(int fd, const void *b, size_t n) { return write(fd, b, cap && n > cap ? cap : n); }  /* a transport taking cap bytes a call */
static int h_open(const char *p, int f, ...) { return -1; }
int main(int argc, char **argv) {   /* argv: transport fd, delta, control session, cap, then one hex string per write() call */
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))h_write; r_close = close; r_unlink = unlink; r_rename = rename;
  inited = 1; logfd = -1;
  transport_fd = (int)strtol(argv[1], 0, 10);
  delta = (unsigned)strtol(argv[2], 0, 10);
  ctl_sess = (int)strtol(argv[3], 0, 10);
  cap = (unsigned)strtol(argv[4], 0, 10);
  static unsigned char b[70000];
  for (int a = 5; a < argc; a++) {
    unsigned n = 0;
    for (const char *q = argv[a]; q[0] && q[1]; q += 2) {
      char t[3] = { q[0], q[1], 0 };
      b[n++] = (unsigned char)strtol(t, 0, 16);
    }
    printf("%ld\n", rg_write_hook(transport_fd, b, n));
  }
  return 0;
}
"""


def renumbered(pkt, delta):
    """what the phone must get for a driver packet once StartRouteGuidanceUpdates went out: its sequence number + delta"""
    h = bytearray(pkt[:9])
    h[5] = (h[5] + delta) & 0xff
    h[8] = cks(h[:8])
    return bytes(h) + pkt[9:]


class RgHookWrite(unittest.TestCase):
    """the driver's packets on their way out after the injection: renumbered however they are written"""

    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='rghook-write-')
        d = Path(cls.tmp.name)
        (d / 'w.c').write_text(WRITE_HARNESS)
        cls.exe = d / 'w'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'w.c')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def writes(self, pieces, delta=1, cap=0):
        """each piece one write() of the driver; what the phone got, and what each write() returned"""
        a, b = socket.socketpair()
        p = subprocess.Popen([str(self.exe), str(a.fileno()), str(delta), str(SESS), str(cap)] + [x.hex() for x in pieces],
                             pass_fds=[a.fileno()], stdout=subprocess.PIPE, text=True)
        a.close()
        got = []

        def drain():   # read while it writes: many small writes fill a socket's buffer long before their bytes do
            while True:
                c = b.recv(65536)
                if not c:
                    break
                got.append(c)
        t = threading.Thread(target=drain)
        t.start()
        out, _ = p.communicate(timeout=60)
        t.join(10)
        b.close()
        return b''.join(got), [int(x) for x in out.split()]

    def driver_packets(self):
        return [packet(20, 7, SESS, control(0xAE02, tlv(1, b'\x05' * 300))),   # a longer message
                packet(21, 7, SESS, control(0x4E09, tlv(0, b'x' * 40))),
                packet(21, 8, SESS),                                            # ack only
                packet(22, 8, 2, bytes(range(256)) * 3)]                        # another session's data

    def test_packets_written_in_pieces(self):
        pk = self.driver_packets()
        wire = b''.join(pk)
        want = b''.join(renumbered(p, 1) for p in pk)
        for cut in ([9], [4, 100], [9, 1, 2, 500], [333], [1]):                # headers alone or cut, payloads cut
            pieces, i, k = [], 0, 0
            while i < len(wire):
                c = cut[k % len(cut)]
                pieces.append(wire[i:i + c])
                i += c
                k += 1
            got, ret = self.writes(pieces)
            self.assertEqual(ret, [len(x) for x in pieces], cut)
            self.assertEqual(got, want, cut)

    def test_short_transport_writes_are_finished(self):
        pk = self.driver_packets()
        got, ret = self.writes(pk, cap=7)
        self.assertEqual(ret, [len(p) for p in pk])
        self.assertEqual(got, b''.join(renumbered(p, 1) for p in pk))

    def test_without_injection_unchanged(self):
        pk = self.driver_packets()
        got, _ = self.writes([b''.join(pk)[:50], b''.join(pk)[50:]], delta=0)
        self.assertEqual(got, b''.join(pk))


POSITION_HARNESS = r"""
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
int spawnle(int m, const char *p, const char *a, ...) { return -1; }  /* the session watcher (rg_watch_once): not run here */
extern int open(const char *, int, ...); extern int close(int); extern long write(int, const void *, unsigned long);
extern long read(int, void *, unsigned long); extern int unlink(const char *); extern long strtol(const char *, char **, int);
static int h_open(const char *p, int f, ...) { return f ? -1 : open(p, 0); }
static unsigned char b[70000];
static unsigned hex(const char *q) {
  unsigned n = 0;
  for (; q[0] && q[1]; q += 2) {
    char t[3] = { q[0], q[1], 0 };
    b[n++] = (unsigned char)strtol(t, 0, 16);
  }
  return n;
}
int main(int argc, char **argv) {   /* argv: the driver's fd, the phone's fd, control session, then "o<hex>" / "i<hex>" [*times]; log on stdout */
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))write; r_read = (long (*)(int, void *, size_t))read;
  r_close = close; r_unlink = unlink; inited = 1; logfd = 1; injected = 1;
  transport_fd = (int)strtol(argv[1], 0, 10);
  int phone = (int)strtol(argv[2], 0, 10);
  ctl_sess = (int)strtol(argv[3], 0, 10);
  for (int a = 4; a + 1 < argc; a += 2) {
    for (long t = strtol(argv[a + 1], 0, 10); t > 0; t--) {
      unsigned n = hex(argv[a] + 1);
      if (argv[a][0] == 'o') {
        rg_write_hook(transport_fd, b, n);
        read(phone, b, sizeof b);
      } else {
        write(phone, b, n);
        rg_read_hook(transport_fd, b, sizeof b);
      }
    }
  }
  return 0;
}
"""


class RgHookPosition(unittest.TestCase):
    """the car's position for the iPhone in the log: always there, as a count, never the position"""
    NMEA = b'$GPGGA,120000,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n'

    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='rghook-pos-')
        d = Path(cls.tmp.name)
        (d / 'p.c').write_text(POSITION_HARNESS)
        cls.exe = d / 'p'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'p.c')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def log(self, steps, debug=True):
        cfg = Path(self.tmp.name) / ('on' if debug else 'off')
        cfg.mkdir(exist_ok=True)
        if debug:
            (cfg / 'usb_log').write_text('1')
        a, b = socket.socketpair()
        args = [x for d, mid, par, times in steps for x in (d + packet(30, 5, SESS, control(mid, par)).hex(), str(times))]
        r = subprocess.run([str(self.exe), str(a.fileno()), str(b.fileno()), str(SESS)] + args, pass_fds=[a.fileno(), b.fileno()],
                           env=dict(os.environ, RGHOOK_CFG=str(cfg)), stdout=subprocess.PIPE, text=True, timeout=60, check=True)
        a.close()
        b.close()
        return r.stdout

    def position(self, *a, **k):
        return [x for x in self.log(*a, **k).splitlines() if x.startswith('position:')]

    def test_after_the_message_limit(self):
        log = self.log([('i', 0xAE01, b'', 450), ('i', 0xFFFA, tlv(1, b''), 1), ('o', 0xFFFB, tlv(0, self.NMEA), 130),
                        ('i', 0xFFFC, b'', 1), ('i', 0xFFFA, tlv(1, b''), 1), ('o', 0xFFFB, tlv(0, self.NMEA), 1)])
        self.assertEqual(log.count('in  ae01'), 400)
        self.assertEqual([x for x in log.splitlines() if 'ae01' not in x],
                         ["position: the iPhone asks for the car's position (in  fffa): GGA (1)",
                          'position: the car sends its position (out fffb)',
                          'position: t=0 s, sends GPGGA fix 1, satellites 08',
                          'position: sent 60 times (out fffb)', 'position: t=0 s, sends GPGGA fix 1, satellites 08',
                          'position: sent 120 times (out fffb)', 'position: t=0 s, sends GPGGA fix 1, satellites 08',
                          'position: the iPhone stops it (in  fffc), sent 130 times',
                          "position: the iPhone asks for the car's position (in  fffa): GGA (1)",
                          'position: the car sends its position (out fffb)',
                          'position: t=0 s, sends GPGGA fix 1, satellites 08'])
        for secret in ('4807', '01131', '545.4'):   # the sentence's name is logged, its position never
            self.assertNotIn(secret, log)

    def test_without_the_detailed_log(self):
        self.assertEqual(self.position([('i', 0xFFFA, b'', 1), ('o', 0xFFFB, tlv(0, self.NMEA), 130), ('i', 0xFFFC, b'', 1)], debug=False),
                         ["position: the iPhone asks for the car's position (in  fffa): nothing",
                          'position: the car sends its position (out fffb)', 'position: t=0 s, sends GPGGA fix 1, satellites 08',
                          'position: the iPhone stops it (in  fffc), sent 130 times'])

    def test_whether_the_car_offers_it(self):
        sent = lambda *m: tlv(0, b'car\0') + tlv(6, b''.join(struct.pack('>H', x) for x in m)) + tlv(7, struct.pack('>H', 0xFFFA))
        self.assertEqual(self.position([('o', 0x1D01, sent(0xAE00, 0xFFFB), 1)]),
                         ['position: the car offers its position to the iPhone: no location component (22)'])
        self.assertEqual(self.position([('o', 0x1D01, sent(0xAE00), 1)]),
                         ['position: the car does not offer its position to the iPhone: no location component (22)'])
        comp = tlv(22, tlv(0, b'\x00\x05') + tlv(1, b'GPS\0') + tlv(17, b'') + tlv(18, b'') + tlv(20, b'') + tlv(25, b''))
        self.assertEqual(self.position([('o', 0x1D01, sent(0xFFFB) + comp, 1)]),
                         ['position: the car offers its position to the iPhone: GGA RMC PASCD param25 (17 18 20 25)'])

    def test_what_the_iphone_asks_for(self):
        ask = tlv(1, b'') + tlv(2, b'') + tlv(4, b'') + tlv(5, b'') + tlv(7, b'')
        self.assertEqual(self.position([('i', 0xFFFA, ask, 1)], debug=False),
                         ["position: the iPhone asks for the car's position (in  fffa): GGA RMC PASCD PAGCD HDT (1 2 4 5 7)"])

    def test_each_kind_in_a_message_of_its_own(self):
        """as the G31 sends them: a line per kind when it changes, not one for every message"""
        gga = lambda q: tlv(0, b'$GPGGA,120000,4807.038,N,01131.000,E,%s,07,0.9,545.4,M,46.9,M,,*47\r\n' % q)
        rmc, pascd = tlv(0, b'$GPRMC,120000,A,4807.038,N,01131.000,E,022.4,084.4,181226,,,A*6A\r\n'), tlv(0, b'$PASCD,1,2,3*00\r\n')
        steps = [('i', 0xFFFA, b'', 1)] + [('o', 0xFFFB, x, 1) for x in (pascd, rmc, gga(b'2')) * 20] + [('o', 0xFFFB, gga(b'6'), 2)]
        lines = [x for x in self.position(steps) if 'sends ' in x][1:]
        self.assertEqual(lines, ['position: t=0 s, sends PASCD', 'position: t=0 s, sends GPRMC A',
                                 'position: t=0 s, sends GPGGA fix 2, satellites 07',
                                 'position: t=0 s, sends GPGGA fix 2; PASCD; GPRMC A, satellites 07',   # the 60th
                                 'position: t=0 s, sends GPGGA fix 6, satellites 07'])

    def test_a_tunnel(self):
        """the fix quality and RMC status as they change, once each; never the coordinates"""
        def loc(gga_q, sats, rmc):
            gga = b'$GPGGA,120000,4807.038,N,01131.000,E,%s,%s,0.9,545.4,M,46.9,M,,*47\r\n' % (gga_q, sats)
            rmc_s = b'$GPRMC,120000,%s,4807.038,N,01131.000,E,022.4,084.4,181226,,,A*6A\r\n' % rmc
            return tlv(0, gga) + tlv(0, rmc_s) + tlv(0, b'$PASCD,1,2,3*00\r\n')
        steps = [('i', 0xFFFA, tlv(1, b''), 1), ('o', 0xFFFB, loc(b'1', b'09', b'A'), 5), ('o', 0xFFFB, loc(b'1', b'04', b'A'), 2),
                 ('o', 0xFFFB, loc(b'6', b'00', b'A'), 4), ('o', 0xFFFB, loc(b'0', b'00', b'V'), 3), ('o', 0xFFFB, loc(b'1', b'07', b'A'), 2),
                 ('o', 0xFFFB, tlv(0, b''), 1)]
        log = self.log(steps, debug=False)
        self.assertEqual([x for x in log.splitlines() if 'sends' in x],
                         ['position: the car sends its position (out fffb)',
                          'position: t=0 s, sends GPGGA fix 1, GPRMC A, PASCD, satellites 09',
                          'position: t=0 s, sends GPGGA fix 6, GPRMC A, PASCD, satellites 00',
                          'position: t=0 s, sends GPGGA fix 0, GPRMC V, PASCD, satellites 00',
                          'position: t=0 s, sends GPGGA fix 1, GPRMC A, PASCD, satellites 07',
                          'position: t=0 s, sends no NMEA sentence'])
        for secret in ('4807', '01131', '120000', '022.4', '181226'):
            self.assertNotIn(secret, log)


RESTART_HARNESS = POSITION_HARNESS[:POSITION_HARNESS.index('int main(')] + r"""
#ifdef __APPLE__
#define H_PEEK 0x82   /* MSG_PEEK | MSG_DONTWAIT */
#else
#define H_PEEK 0x42
#endif
extern long recv(int, void *, unsigned long, int);
static char peek[4];
static unsigned now_s = 1;
static int h_clock(int c, struct rg_ts *t) { t->sec = now_s; t->nsec = 0; return 0; }
static void out(const char *t, long n) {
  char x[700]; int k = snprintf(x, sizeof x, "%s ", t);
  for (long i = 0; i < n; i++) k += snprintf(x + k, sizeof x - k, "%02x", b[i]);
  x[k++] = '\n'; write(1, x, k);
}
int main(int argc, char **argv) {   /* as above; "i<hex>" / "o<hex>", "w<seconds>": time goes by, the watcher looks every second; "b<n>": the driver's buffer */
  r_open = h_open; r_write = (long (*)(int, const void *, size_t))write; r_read = (long (*)(int, void *, size_t))read;
  r_close = close; r_unlink = unlink; r_clock = h_clock; inited = 1; logfd = 1; injected = 1;
  transport_fd = (int)strtol(argv[1], 0, 10);
  int phone = (int)strtol(argv[2], 0, 10);
  ctl_sess = (int)strtol(argv[3], 0, 10);
  unsigned cap = sizeof b;
  for (int a = 4; a < argc; a++) {
    if (argv[a][0] == 'w') { for (long t = strtol(argv[a] + 1, 0, 10); t > 0; t--) { now_s++; pos_watch(now_s * 1000); } continue; }
    if (argv[a][0] == 'b') { cap = strtol(argv[a] + 1, 0, 10); continue; }
    unsigned n = hex(argv[a] + 1);
    if (argv[a][0] == 'o') { rg_write_hook(transport_fd, b, n); read(phone, b, sizeof b); continue; }
    write(phone, b, n);
    static unsigned char all[2000]; long k = 0, got;
    do { got = rg_read_hook(transport_fd, b, cap); memcpy(all + k, b, got); k += got; } while (held_len || ready_len || recv(transport_fd, peek, 1, H_PEEK) > 0);
    memcpy(b, all, k);
    out("driver", k);
  }
  return 0;
}
"""


class RgHookPositionRestart(unittest.TestCase):
    """1.5.4: a position feed that goes silent without the iPhone's stop is stopped and started again, in place of two route
    guidance messages; nothing else on the link changes"""
    ASK = tlv(1, b'') + tlv(2, b'') + tlv(4, b'') + tlv(32769, b'')
    LOC = 'o' + packet(30, 5, SESS, control(0xFFFB, tlv(0, RgHookPosition.NMEA))).hex()

    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='rghook-restart-')
        d = Path(cls.tmp.name)
        (d / 'p.c').write_text(RESTART_HARNESS)
        cls.exe = d / 'p'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'p.c')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @staticmethod
    def rg(seq, road=b'A street with a name long enough\0'):
        return packet(seq, 5, SESS, control(0x5201, tlv(1, b'\x01') + tlv(3, road)))

    def ask(self, seq=1):
        return 'i' + packet(seq, 5, SESS, control(0xFFFA, self.ASK)).hex()

    def run_steps(self, *steps, switch=None):
        """-> (the packets the driver got, the position lines)"""
        cfg = Path(tempfile.mkdtemp(dir=self.tmp.name))
        if switch:
            (cfg / switch).write_text('1')
        a, b = socket.socketpair()
        args = [x if isinstance(x, str) else 'i' + x.hex() for x in steps]
        r = subprocess.run([str(self.exe), str(a.fileno()), str(b.fileno()), str(SESS)] + args, pass_fds=[a.fileno(), b.fileno()],
                           env=dict(os.environ, RGHOOK_CFG=str(cfg)), stdout=subprocess.PIPE, text=True, timeout=60, check=True)
        a.close()
        b.close()
        l = r.stdout.splitlines()
        return [bytes.fromhex(x[7:]) for x in l if x.startswith('driver ')], [x for x in l if x.startswith('position:')]

    def test_stop_and_start_in_place_of_two_messages(self):
        p = [self.rg(k) for k in range(2, 7)]
        stop, start = packet(3, 5, SESS, control(0xFFFC)), packet(4, 5, SESS, control(0xFFFA, self.ASK))
        for cap in ('b70000', 'b64', 'b20', 'b9'):
            with self.subTest(cap):
                got, log = self.run_steps(cap, self.ask(), self.LOC, 'w5', p[0], 'w6', p[1], p[2], p[3], self.LOC, p[4])
                self.assertEqual(got[1:], [substitute(p[0]), stop, start, substitute(p[3]), substitute(p[4])])
                self.assertIn('position: t=11 s, silent: the car has sent none for 10 s, the iPhone did not stop it', log)
                self.assertEqual(len([x for x in log if 'restart 1: stop and start' in x]), 1)
                self.assertFalse([x for x in log if 'the iPhone stops it' in x])

    def test_never_sent_after_the_request(self):
        got, log = self.run_steps(self.ask(), 'w11', self.rg(2), self.rg(3))
        self.assertEqual([x[13:15] for x in got], [b'\xff\xfa', b'\xff\xfc', b'\xff\xfa'])

    def test_again_after_30_and_60_seconds(self):
        steps = [self.ask(), self.LOC]
        for k in range(200):
            steps += ['w1', self.rg(k)]
        log = [x for x in self.run_steps(*steps)[1] if ', restart ' in x]
        times = [int(x.split('t=')[1].split()[0]) for x in log]
        self.assertEqual([b - a for a, b in zip(times, times[1:])], [31, 61, 61])

    def test_left_alone(self):
        p = [self.rg(k) for k in range(2, 4)]
        subs = [substitute(x) for x in p]
        stop = packet(2, 5, SESS, control(0xFFFC))
        self.assertEqual(self.run_steps('w60', *p)[0], subs)                                    # the iPhone never asked
        self.assertEqual(self.run_steps(self.ask(), self.LOC, 'w2', stop, 'w60', *p)[0][2:], subs)   # the iPhone stopped it
        self.assertEqual(self.run_steps(self.ask(), self.LOC, 'w11', self.LOC, 'w1', *p)[0][1:], subs)   # it came back by itself
        got, log = self.run_steps(self.ask(), self.LOC, 'w60', *p, switch='no_pos_restart')
        self.assertEqual(got[1:], subs)
        self.assertEqual(len([x for x in log if 'silent:' in x]), 1)

    def test_the_iphone_asks_in_between(self):
        got, _ = self.run_steps(self.ask(), self.LOC, 'w11', self.rg(2), self.ask(3), self.rg(4))
        self.assertEqual([x[13:15] for x in got], [b'\xff\xfa', b'\xff\xfc', b'\xff\xfa', b'\xae\x01'])

    def test_a_message_too_short_for_it(self):
        short = packet(2, 5, SESS, control(0x5201, tlv(1, b'\x01')))
        got, _ = self.run_steps(self.ask(), self.LOC, 'w11', short, self.rg(3), self.rg(4))
        self.assertEqual([x[13:15] for x in got[1:]], [b'\xae\x01', b'\xff\xfc', b'\xff\xfa'])


if __name__ == '__main__':
    unittest.main()
