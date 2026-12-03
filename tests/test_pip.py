"""src/pip.h (the G30 picture-in-picture for CarPlay's cluster screen) built for the Mac with PIP_HOST, against fake peers on
127.0.0.1: service discovery (UDP) receives the subscription, DisplaySink (TCP) answers it with newDisplaySink and takes the
completion, Guidance (TCP) answers every call with E_OK (a controller handle for method 1). Checked: every message's bytes as
NBT-AAD's car-verified producer sends them, the call order (create, resource check / configure / activate, the 97-frame route
start with the PiP resource and empty labels, the 6-frame cancel), the HUD selection, a refused geometry, a refused call, a
selection change while streaming, and the backing: metadata row, sidebars, the picture's place."""
import os
import socket
import struct
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "src/pip.h"
static void say(const char *t) { printf("LOG %s\n", t); fflush(stdout); }
int main(int argc, char **argv) {
  pip::g_log = say;
  if (!strcmp(argv[1], "meta")) {  /* meta <profile> <picture> */
    unsigned char d[84];
    if (!pip::metadata(d, (unsigned short)atoi(argv[3]), (unsigned)atoi(argv[2]))) { printf("refused\n"); return 0; }
    for (int i = 0; i < 84; i++) printf("%02x", d[i]);
    printf("\n");
    return 0;
  }
  if (!strcmp(argv[1], "sd")) {  /* sd <session> <port> <ttl>: the subscription; completion <selection> */
    unsigned char p[56]; const unsigned char lo[4] = { 127, 0, 0, 1 };
    pip::subscribe(p, (unsigned short)atoi(argv[2]), true, lo, (unsigned short)atoi(argv[3]), (unsigned)atoi(argv[4]));
    for (int i = 0; i < 56; i++) printf("%02x", p[i]);
    printf("\n");
    return 0;
  }
  if (!strcmp(argv[1], "completion")) {
    unsigned char p[18]; pip::completion(p, (unsigned)atoi(argv[2]));
    for (int i = 0; i < 18; i++) printf("%02x", p[i]);
    printf("\n");
    return 0;
  }
  if (!strcmp(argv[1], "pack")) {  /* pack <cluster|hud> <out>: a 640 x 480 picture of 4 colour quadrants */
    static unsigned char src[640 * 480 * 4], back[800 * 480 * 4];
    for (int y = 0; y < 480; y++)
      for (int x = 0; x < 640; x++) {
        unsigned char *p = src + (y * 640 + x) * 4;
        p[0] = x < 320 ? 255 : 0; p[1] = y < 240 ? 255 : 0; p[2] = 7; p[3] = 0;
      }
    bool ok = pip::pack(back, !strcmp(argv[2], "hud") ? pip::kHudSink : pip::kClusterSink, src, 640, 480, 640 * 4, 0x1234);
    FILE *f = fopen(argv[3], "wb"); fwrite(back, 1, sizeof back, f); fclose(f);
    printf("pack %d\n", ok);
    return 0;
  }
  /* session <sink port> <guidance port> <discovery port> <producer address 0|1> <own controller 0|1> [producer a.b.c.d] */
  pip::Config c;
  c.g30();
  const unsigned char lo[4] = { 127, 0, 0, 1 };
  memcpy(c.cluster, lo, 4); memcpy(c.producer, lo, 4);
  c.sinkPort = (unsigned short)atoi(argv[2]); c.guidancePort = (unsigned short)atoi(argv[3]);
  c.discoveryPort = (unsigned short)atoi(argv[4]); c.timeoutMs = 2000;
  c.producerAddress = atoi(argv[5]) != 0; c.ownController = atoi(argv[6]) != 0;
  if (argc > 7) { unsigned a, b, d, e; sscanf(argv[7], "%u.%u.%u.%u", &a, &b, &d, &e);
                  c.producer[0] = a; c.producer[1] = b; c.producer[2] = d; c.producer[3] = e; }
  static pip::Session s;
  s.init(c);
  bool ok = s.start();
  printf("start %d sink %d handle %u why %s\n", ok, (int)s.sink, s.handle, s.why); fflush(stdout);
  if (ok) {
    for (int i = 0; i < 40; i++) { if (!s.pump()) break; usleep(10000); }
    printf("after pump sink %d sel %u\n", (int)s.sink, s.sel); fflush(stdout);
  }
  printf("stop %d\n", s.stop());
  return 0;
}
'''


def some_ip(service, method, body, client=0, session=0, kind=0, rc=0):
    return struct.pack('>HHIHHBBBB', service, method, len(body) + 8, client, session, 1, 1, kind, rc) + body


def new_sink(w, h, sel):
    return some_ip(0xb009, 0x8001, struct.pack('>dHHB', 1.0, w, h, sel), kind=2)


class Peers:
    """the cluster's three services on 127.0.0.1"""
    def __init__(self, w=620, h=313, sel=1, refuse_method=None, change_to=None):
        self.w, self.h, self.sel, self.refuse, self.change_to = w, h, sel, refuse_method, change_to
        self.sd, self.completions, self.calls = [], [], []
        self.subscribed = threading.Event()
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(('127.0.0.1', 0))
        self.udp.settimeout(0.2)
        self.sink = socket.socket()
        self.sink.bind(('127.0.0.1', 0))
        self.sink.listen(1)
        self.g = socket.socket()
        self.g.bind(('127.0.0.1', 0))
        self.g.listen(1)
        self.stop = False
        self.threads = [threading.Thread(target=f, daemon=True) for f in (self.run_udp, self.run_sink, self.run_g)]
        for t in self.threads:
            t.start()

    def ports(self):
        return self.sink.getsockname()[1], self.g.getsockname()[1], self.udp.getsockname()[1]

    def run_udp(self):
        while not self.stop:
            try:
                p, _ = self.udp.recvfrom(1000)
            except OSError:
                continue
            self.sd.append(p)
            self.subscribed.set()

    @staticmethod
    def recv_all(c, n):
        b = b''
        while len(b) < n:
            k = c.recv(n - len(b))
            if not k:
                return None
            b += k
        return b

    def run_sink(self):
        c, _ = self.sink.accept()
        c.settimeout(5)
        self.subscribed.wait(5)
        c.sendall(some_ip(0xffff, 0x8000, b''))  # a cookie first
        c.sendall(new_sink(self.w, self.h, self.sel))
        try:
            p = self.recv_all(c, 18)
            if p:
                self.completions.append(p)
            if self.change_to and p:
                c.sendall(new_sink(*self.change_to))
                p = self.recv_all(c, 18)
                if p:
                    self.completions.append(p)
            while c.recv(100):
                pass
        except OSError:
            pass

    def run_g(self):
        c, _ = self.g.accept()
        c.settimeout(5)
        try:
            while True:
                h = self.recv_all(c, 16)
                if not h:
                    return
                sv, m, ln, cl, ss = struct.unpack('>HHIHH', h[:12])
                body = self.recv_all(c, ln - 8)
                self.calls.append((m, body, cl, ss, h[12:16]))
                if len(self.calls) == 3:
                    c.sendall(some_ip(0xffff, 0x8000, b''))  # a cookie between replies
                if m == self.refuse:
                    c.sendall(some_ip(0xb006, m, b'', cl, ss, 0x81, 1))
                    continue
                c.sendall(some_ip(0xb006, m, struct.pack('>II', 0x1234, 0) if m == 1 else b'', cl, ss, 0x80, 0))
        except OSError:
            pass

    def close(self):
        self.stop = True
        for s in (self.udp, self.sink, self.g):
            s.close()


class Pip(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN)
        cls.exe = str(d / 'm')
        cls.d = d
        subprocess.run(['c++', '-std=c++11', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                        '-DPIP_HOST', '-I', str(ROOT), '-o', cls.exe, str(d / 'm.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_main(self, *args):
        r = subprocess.run([self.exe] + [str(a) for a in args], capture_output=True, text=True, timeout=60)
        return r.stdout

    def session(self, address=1, controller=1, producer=None, **kw):
        p = Peers(**kw)
        try:
            out = self.run_main('session', *p.ports(), address, controller, *([producer] if producer else []))
            for _ in range(50):                                        # the last datagram (the unsubscription) read first
                if p.sd and p.sd[-1][35] == 0:
                    break
                time.sleep(0.02)
        finally:
            p.close()
        return out, p

    def test_cluster_session_bytes(self):
        out, p = self.session()
        self.assertIn('start 1 sink 1 handle 4660', out, out)
        self.assertIn('stop 1', out)
        # the subscription: 56 bytes, DisplaySink event group 1, our endpoint, TTL 30; the last one TTL 0
        sd = p.sd[0]
        self.assertEqual(len(sd), 56)
        self.assertEqual(sd[:8], bytes.fromhex('ffff810000000030'))
        self.assertEqual(sd[16], 0xc0)
        self.assertEqual(sd[28:32], bytes.fromhex('b0090001'))
        self.assertEqual(sd[35], 30)
        self.assertEqual(sd[48:52], bytes([127, 0, 0, 1]))
        self.assertEqual(sd[53], 6)
        self.assertEqual(p.sd[-1][35], 0)                              # unsubscribed at the stop
        self.assertEqual(p.sd[-1][54:56], sd[54:56])                   # the same advertised port
        # the completion for selection 1
        self.assertEqual(p.completions[0], bytes.fromhex('b0090001' '0000000a' '0001' '0000' '010101' '00' '01' '00'))
        # the Guidance calls: create, check / configure / activate the resource, 97 route frames, 6 cancel frames
        methods = [c[0] for c in p.calls]
        self.assertEqual(methods[:4], [1, 2, 3, 4])
        self.assertEqual(len(p.calls), 4 + 97 + 6)
        self.assertTrue(all(c[2] == 0x434e for c in p.calls))
        self.assertEqual([c[3] for c in p.calls], list(range(1, len(p.calls) + 1)))
        self.assertTrue(all(c[4] == bytes([1, 1, 0, 0]) for c in p.calls))
        create = p.calls[0][1]
        self.assertIn('BMW.IC.Guidance'.encode('utf-16-be'), create)
        self.assertEqual(create[-12:], bytes.fromhex('00000003' '00000002' '00000010'))
        self.assertEqual(p.calls[1][1], bytes.fromhex('00001234' '02000000' '02'))
        self.assertEqual(p.calls[2][1], bytes.fromhex('00001234' '02000000' '02' '0000000b' '00000003' '02000000' '02'
                                                      '0320' '01e0' '00' '01'))
        self.assertEqual(p.calls[3][1], bytes.fromhex('00001234'))
        for m, body, *_ in p.calls[4:]:
            self.assertEqual(body[:4], bytes.fromhex('00001234'))      # every frame on our controller
        maneuver = [b for m, b, *_ in p.calls if m == 11 and len(b) == 71 and b[8] == 7]
        self.assertTrue(maneuver and all(b[35:39] == bytes.fromhex('02000000') for b in maneuver))
        roads = [b for m, b, *_ in p.calls[4:-6] if m == 3 and len(b) > 9 and b[8] == 3]
        self.assertTrue(roads and all(b[24:28] == bytes.fromhex('00000004') and b[28:32] == bytes.fromhex('feff0000')
                                      for b in roads), [r.hex() for r in roads[:1]])
        dist = [b for m, b, *_ in p.calls[4:-6] if m == 10 and len(b) > 9 and b[8] == 29]
        self.assertTrue(dist and all(b[22] == 255 for b in dist))

    def test_defaults_factory_instance_and_own_address(self):
        # both switches off (the defaults): no create, the PiP on the factory's instance 0xC8; the sockets are not bound to the
        # producer address (here one the Mac does not have), the subscription names the connection's own address
        out, p = self.session(address=0, controller=0, producer='10.255.255.1')
        self.assertIn('start 1 sink 1 handle 200', out, out)
        self.assertIn('factory instance 0xC8', out)
        self.assertEqual([c[0] for c in p.calls[:3]], [2, 3, 4])
        self.assertEqual(len(p.calls), 3 + 97 + 6)
        self.assertTrue(all(c[1][:4] == bytes.fromhex('000000c8') for c in p.calls))
        self.assertEqual(p.calls[0][1], bytes.fromhex('000000c8' '02000000' '02'))
        self.assertEqual(p.sd[0][48:52], bytes([127, 0, 0, 1]))

    def test_producer_address_is_bound_when_on(self):
        out, p = self.session(address=1, controller=0, producer='10.255.255.1')
        self.assertIn('start 0', out, out)
        self.assertIn('DisplaySink connect failed', out)
        self.assertEqual(p.calls, [])

    def test_hud_selection(self):
        out, p = self.session(w=277, h=160, sel=0)
        self.assertIn('start 1 sink 2', out, out)
        self.assertEqual(p.completions[0][16], 0)

    def test_other_geometry_refused(self):
        out, p = self.session(w=640, h=480, sel=1)
        self.assertIn('start 0 sink 0', out, out)
        self.assertIn('refused', out)
        self.assertEqual(p.completions, [])
        self.assertEqual(p.calls, [])                                  # no Guidance without a sink

    def test_refused_call_stops_the_start(self):
        out, p = self.session(refuse_method=3)
        self.assertIn('start 0', out, out)
        self.assertIn('guidance: refused', out)
        self.assertEqual([c[0] for c in p.calls[:3]], [1, 2, 3])

    def test_selection_change_while_streaming(self):
        out, p = self.session(change_to=(277, 160, 0))
        self.assertIn('after pump sink 2 sel 0', out, out)
        self.assertEqual([c[16] for c in p.completions], [1, 0])

    def test_metadata_rows(self):
        m = bytes.fromhex(self.run_main('meta', 0, 0x1234).strip())
        self.assertEqual(len(m), 84)
        self.assertEqual(m[:8], bytes.fromhex('1234000001000001'))
        self.assertEqual(m[18:20], bytes.fromhex('0fa2'))
        h = bytes.fromhex(self.run_main('meta', 2, 7).strip())
        self.assertEqual(h[:8], bytes.fromhex('0007000000010001'))
        self.assertEqual(h[18:20], bytes.fromhex('0fa1'))
        x = bytes.fromhex(self.run_main('meta', 1, 1).strip())
        self.assertEqual((x[16], x[18]), (0x0f, 0))
        self.assertEqual(self.run_main('meta', 3, 1).strip(), 'refused')

    def check_pack(self, kind, cw, ch, pad, fw):
        out = self.d / ('b-' + kind)
        self.assertIn('pack 1', self.run_main('pack', kind, out))
        b = out.read_bytes()
        self.assertEqual(len(b), 800 * 480 * 4)
        px = lambda x, y: b[(y * 800 + x) * 4:(y * 800 + x) * 4 + 4]
        self.assertEqual(b[:2], bytes.fromhex('1234'))                  # row 0: the metadata
        self.assertEqual(px(0, 1), bytes([0, 0, 0, 255]))               # left side, opaque black
        self.assertEqual(px(pad - 1, ch), bytes([0, 0, 0, 255]))
        self.assertEqual(px(pad + fw, 1), bytes([0, 0, 0, 255]))        # right side
        self.assertEqual(px(pad, 1), bytes([255, 255, 7, 255]))         # the picture's top left quadrant, opaque
        self.assertEqual(px(pad + fw - 1, ch), bytes([0, 0, 7, 255]))   # bottom right
        self.assertEqual(px(cw, 1), bytes(4))                           # outside the content: untouched
        self.assertEqual(px(0, ch + 1), bytes(4))

    def test_pack_cluster(self):
        self.check_pack('cluster', 620, 313, 49, 522)

    def test_pack_hud(self):
        self.check_pack('hud', 277, 160, 5, 267)

    @unittest.skipUnless(os.environ.get('HMIEMU'), 'set HMIEMU to an HMIEmu checkout to compare with its display-sink encoder')
    def test_same_bytes_as_hmiemu(self):
        import importlib.util
        spec = importlib.util.spec_from_file_location('display_sink',
                                                      Path(os.environ['HMIEMU']) / 'hmiemu' / 'ports' / 'display_sink.py')
        ds = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(ds)
        self.assertEqual(bytes.fromhex(self.run_main('sd', 7, 51234, 30).strip()), ds.subscribe_message(51234, 7))
        for sel in (0, 1):
            self.assertEqual(bytes.fromhex(self.run_main('completion', sel).strip()), ds.complete_message(sel))


if __name__ == '__main__':
    unittest.main()
