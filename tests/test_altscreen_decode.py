"""tools/altscreen_decode.py against a made-up stream 111: a test clip from ffmpeg, wrapped as the iPhone sends it (an avcC
configuration, then each picture as length-prefixed NAL units, ChaCha20-Poly1305 with the header as AAD), decoded back."""
import importlib.util
import os
import re
import shutil
import struct
import sys
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('altscreen_decode', ROOT / 'tools' / 'altscreen_decode.py')
D = importlib.util.module_from_spec(spec)
spec.loader.exec_module(D)

try:
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
except ImportError:
    ChaCha20Poly1305 = None


def header(size, op):
    return struct.pack('<IB', size, op) + bytes(123)


def nals(annexb):
    """NAL units of an Annex-B stream (3- or 4-byte start codes)"""
    return [p for p in re.split(b'\x00\x00\x00?\x01', annexb) if p]


def stream(d, frames=5, key=None, gop=0):
    """(raw, key, sps, pictures) of an encrypted test clip, as the iPhone would send stream 111"""
    src = os.path.join(d, 'src.h264')
    subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc=size=640x480:rate=10', '-frames:v', str(frames),
                    '-c:v', 'libx264'] + (['-g', str(gop), '-keyint_min', str(gop), '-sc_threshold', '0'] if gop else []) +
                   ['-f', 'h264', src], check=True)
    units = nals(open(src, 'rb').read())
    sps = [u for u in units if (u[0] & 0x1f) == 7][0]
    pps = [u for u in units if (u[0] & 0x1f) == 8][0]
    avcc = bytes([1, sps[1], sps[2], sps[3], 0xff, 0xe1]) + struct.pack('>H', len(sps)) + sps + b'\x01' + \
        struct.pack('>H', len(pps)) + pps
    key = key or os.urandom(32)
    aead = ChaCha20Poly1305(key)
    body = b'\0\0\0\0avcC' + avcc
    raw = header(len(body), 1) + body
    pics, cur = [], b''
    for u in units:
        t = u[0] & 0x1f
        if t in (7, 8, 6, 9):
            continue
        cur += struct.pack('>I', len(u)) + u
        if t in (1, 5):
            pics.append(cur)
            cur = b''
    for k, pic in enumerate(pics):
        h = header(len(pic) + 16, 0)
        raw += h + aead.encrypt(D.nonce(k), pic, h)
    raw += header(500, 0)[:60]  # a cut-off message at the end, as a capture ends
    return raw, key, sps, pics


@unittest.skipUnless(ChaCha20Poly1305 and shutil.which('ffmpeg'), 'needs cryptography and ffmpeg')
class Decode(unittest.TestCase):
    def test_clip_round_trip(self):
        with tempfile.TemporaryDirectory() as d:
            raw, key, sps, pics = stream(d)
            codec, out, st = D.decode(raw, key)
            self.assertEqual(codec, 'h264')
            self.assertEqual((st['configs'], st['frames'], st['bad']), (1, len(pics), 0))
            self.assertTrue(out.startswith(b'\x00\x00\x00\x01' + sps))
            path = os.path.join(d, 'out.h264')
            open(path, 'wb').write(out)
            r = subprocess.run(['ffprobe', '-v', 'error', '-count_frames', '-select_streams', 'v:0', '-show_entries',
                                'stream=width,height,nb_read_frames', '-of', 'csv=p=0', path], capture_output=True, text=True)
            self.assertEqual(r.stdout.strip(), '640,480,%d' % len(pics))

    def test_wrong_key_counts_bad_frames(self):
        key = os.urandom(32)
        h = header(20 + 16, 0)
        raw = h + ChaCha20Poly1305(key).encrypt(D.nonce(0), bytes(20), h)
        _, _, st = D.decode(raw, os.urandom(32))
        self.assertEqual((st['frames'], st['bad']), (0, 1))


    def test_live_offline_draws_the_newest_picture(self):
        try:
            import PIL  # noqa: F401
        except ImportError:
            self.skipTest('needs Pillow')
        with tempfile.TemporaryDirectory() as d:
            raw, key, sps, pics = stream(d, 12)
            rf, kf, out = os.path.join(d, 'a.raw'), os.path.join(d, 'a.key'), os.path.join(d, 'out')
            open(rf, 'wb').write(raw)
            open(kf, 'wb').write(key + b'1234')
            r = subprocess.run([sys.executable, str(ROOT / 'tools' / 'altscreen_live.py'), '--local', rf, kf, '--out', out,
                                '--count', '1', '--every', '0'], capture_output=True, text=True)
            self.assertIn('drawn: ', r.stdout, r.stdout + r.stderr)
            self.assertIn('%d frames, 0 bad: 152x114 picture' % len(pics), r.stdout)
            names = sorted(os.listdir(out))
            self.assertIn('hud-000.png', names)
            batch = open(os.path.join(out, [n for n in names if n.startswith('hud-000.batch')][0])).read()
            self.assertIn('c05 0013', batch)
            self.assertIn('20e 00140013', ''.join(open(os.path.join(out, n)).read() for n in names if '.batch' in n
                                                  and not n.endswith('.png')))


if __name__ == '__main__':
    unittest.main()
