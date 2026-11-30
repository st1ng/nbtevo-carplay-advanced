"""tools/altscreen_pip_stub.py: the video tap and the stand-in of LIVI's core socket that feed HMIEmu's emulated G30 PiP input.
A test card from ffmpeg is played; the tap's records are read the way HMIEmu's tap client reads them (length, channel, time, Annex B), the
core socket is greeted like HMIEmu's bridge does, and, when an HMIEmu checkout is next to this one (or HMIEMU_ROOT), its own tap client and
decoder read the stream."""
import importlib.util
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('altscreen_pip_stub', ROOT / 'tools' / 'altscreen_pip_stub.py')
S = importlib.util.module_from_spec(spec)
spec.loader.exec_module(S)
FF = shutil.which('ffmpeg')


def card(tmp, fps=10, seconds=3):
    p = os.path.join(tmp, 'card.h264')
    r = subprocess.run([FF, '-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc2=size=160x96:rate=%d' % fps, '-t', str(seconds),
                        '-c:v', 'libx264', '-profile:v', 'baseline', '-g', str(fps), '-bf', '0', '-bsf:v', 'h264_mp4toannexb', '-f', 'h264', p])
    return p if r.returncode == 0 and os.path.getsize(p) else None


def read_records(sock, n, timeout=8.0):
    buf = b''; out = []; end = time.time() + timeout
    while len(out) < n and time.time() < end:
        try: d = sock.recv(1 << 16)
        except socket.timeout: continue
        if not d: break
        buf += d
        while len(buf) >= 4:
            ln, = struct.unpack_from('<I', buf, 0)
            if len(buf) < 4 + ln: break
            rec, buf = buf[4:4 + ln], buf[4 + ln:]
            out.append((rec[0], struct.unpack_from('<Q', rec, 1)[0], rec[9:]))
    return out


@unittest.skipUnless(FF, 'needs ffmpeg')
class StubTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='pipstub')
        self.clip = card(self.tmp)
        if not self.clip: self.skipTest('this ffmpeg cannot encode H.264')
        self.data = open(self.clip, 'rb').read()

    def test_pictures_are_cut_at_each_first_slice_and_key_frames_found(self):
        pics = S.pictures(self.data)
        self.assertEqual(len(pics), 30)                                     # 3 s at 10 a second, one slice each
        keys = [i for i, (k, _) in enumerate(pics) if k]
        self.assertEqual(keys, [0, 10, 20])                                 # -g 10
        self.assertEqual(Tap_types(pics[0][1]), [7, 8, 6, 5])               # the first picture: SPS, PPS, x264's SEI, the IDR slice
        self.assertEqual(Tap_types(pics[10][1]), [5])                       # a later key frame has no parameter sets: the tap's cache supplies them
        self.assertTrue(all(p.startswith(b'\x00\x00\x00\x01') for _, p in pics))

    def test_tap_sends_cluster_records_and_a_late_client_starts_at_a_key_frame(self):
        pics = S.pictures(self.data)
        tap = S.Tap(0, pics, 50.0); tap.start()
        try:
            time.sleep(0.35)                                                # some pictures have gone: not at a key frame any more
            c = socket.create_connection(('127.0.0.1', tap.port)); c.settimeout(0.5)
            recs = read_records(c, 8)
            self.assertGreaterEqual(len(recs), 8)
            self.assertTrue(all(ch == 19 for ch, _, _ in recs))
            self.assertEqual(Tap_types(recs[0][2]), [7, 8], 'the first thing a late client gets is the parameter sets')
            first_pic = next(d for _, _, d in recs[1:])
            self.assertIn(Tap_types(first_pic)[0], (5, 1))
            self.assertEqual(Tap_types(recs[1][2])[0], 5, 'then the last key frame')
            times = [t for _, t, _ in recs[1:]]
            self.assertEqual(times, sorted(times))
            c.close()
        finally: tap.close()

    def test_core_socket_answers_a_hello_with_an_active_navigation(self):
        path = os.path.join(self.tmp, 'core.sock'); core = S.Core(path); core.start()
        try:
            c = socket.socket(socket.AF_UNIX); c.connect(path); c.settimeout(3)
            c.sendall(S.encode_msg(dict(type='hello', protocol=11, client='hmiemu')))
            n, = struct.unpack('<I', c.recv(4)); import json
            body = b''
            while len(body) < n: body += c.recv(n - len(body))
            m = json.loads(body)
            self.assertEqual((m['type'], m['protocol']), ('welcome', 11))
            nav = m['state']['navigation']
            self.assertTrue(nav['active']); self.assertIsInstance(nav['maneuverType'], int); self.assertEqual(nav['maneuverDistanceText'], '300 m')
            c.sendall(S.encode_msg(dict(type='action', id=1, action=dict(kind='show', screen='cluster', front='cluster'))))
            time.sleep(0.2)
            self.assertEqual(core.hellos[0]['client'], 'hmiemu'); self.assertEqual(core.actions[0]['screen'], 'cluster')
            c.close()
        finally: core.close()

    def test_hmiemus_tap_client_and_decoder_read_it(self):
        root = Path(os.environ.get('HMIEMU_ROOT') or ROOT.parent.parent / 'HMIEmu')
        if not (root / 'hmiemu' / 'ports' / 'aa_tap.py').exists(): self.skipTest('no HMIEmu checkout (HMIEMU_ROOT)')
        sys.path.insert(0, str(root))
        try:
            from hmiemu.ports import aa_tap
            ff, err = aa_tap.find_ffmpeg()
            if err: self.skipTest(err)
            tap = S.Tap(0, S.pictures(self.data), 20.0); tap.start()
            client = aa_tap.AaTap(tap.port); dec = aa_tap.ClusterDecoder(ff, 160, 96, fps=10)
            try:
                end = time.time() + 12; pic = None; client.tick(time.time())
                while time.time() < end and pic is None:
                    if client.sock:
                        import select
                        if select.select([client.sock], [], [], 0.1)[0]:
                            for ch, _, d in client.on_readable():
                                if ch == aa_tap.CLUSTER_CHANNEL: dec.feed(d)
                    pic = dec.take()
                self.assertIsNotNone(pic, 'no picture came out of the decoder')
                self.assertEqual(len(pic), 160 * 96 * 4)
                self.assertGreater(len(set(pic[::4])), 8, 'the test card has colour')
            finally: client.close(); dec.close(); tap.close()
        finally: sys.path.remove(str(root))


def Tap_types(annex_b): return [n[0] & 31 for _, n in S.split_nals(annex_b)]


if __name__ == '__main__':
    unittest.main()
