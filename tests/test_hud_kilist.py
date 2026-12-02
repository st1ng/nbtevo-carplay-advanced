"""tools/hud_kilist.py: the KI list ("now playing") transaction as the emulator's sender built it (HMIEmu runs 14-19, calist2.py): C01 /
C02 / C03 with one counter, texts UTF-16 big-endian, the car-like screen (<<< / title / >>>), a list, hiding, and the test channel batch."""
import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('hud_kilist', ROOT / 'tools' / 'hud_kilist.py')
K = importlib.util.module_from_spec(spec)
spec.loader.exec_module(K)


class KiList(unittest.TestCase):
    def test_now_playing_screen(self):
        m = dict(K.transaction('now', ['A - B'], 0x31, 3, None))
        self.assertEqual(m[0xC01], bytes.fromhex('31 03 00 0000 00 0000 00 0000 040203'.replace(' ', '')))
        self.assertEqual(m[0xC03], bytes.fromhex('31000300020002'))
        c02 = m[0xC02]
        self.assertEqual(c02[:3], b'\0\0\0')
        self.assertEqual(c02[3:10], bytes([0, 1, 0x31, 3, 0, 0, 0]))           # entry 1: an arrow
        self.assertIn(bytes([0, 2, 0x31, 1, 0, 0, 0]) + 'A - B'.encode('utf-16-be') + b'\0\0' + b'\0', c02)
        self.assertTrue(c02.endswith(bytes([0xFF, 0xFF, 0x31, 1, 0, 1, 0]) + b'\0\0' + b'\0'))

    def test_same_bytes_as_the_emulator_sender(self):
        # calist2.py: c02 += bytes([0, i, c, a, b, v, 0]) + u(t) + bytes([l]); end bytes([0xFF, 0xFF, c, 1, 0, 1, 0]) + u('') + b'\0'
        u = lambda s: s.encode('utf-16-be') + b'\0\0'
        items = [((3, 0, 0, 2), 'x'), ((1, 0, 0, 0), 'Artist - Song Title'), ((3, 0, 0, 1), 'x')]
        want = b'\0\0\0'
        for i, ((a, b, v, l), t) in enumerate(items, 1):
            want += bytes([0, i, 0x40, a, b, v, 0]) + u(t) + bytes([l])
        want += bytes([0xFF, 0xFF, 0x40, 1, 0, 1, 0]) + u('') + b'\0'
        self.assertEqual(dict(K.transaction('now', ['Artist - Song Title'], 0x40, 3, None))[0xC02], want)

    def test_list_and_hide(self):
        m = dict(K.transaction('list', ['T1', 'T2', 'T3'], 5, 3, 2))
        self.assertEqual(m[0xC01][-3:], bytes([3, 1, 3]))
        self.assertEqual(m[0xC03], bytes([5, 0, 3, 0, 2, 0, 2]))
        h = dict(K.transaction('hide', [], 6, 3, None))
        self.assertEqual(h[0xC01][-3:], bytes(3))

    def test_batch(self):
        b = K.batch(K.transaction('now', ['x'], 1, 3, None), 1000)
        lines = b.splitlines()
        self.assertEqual(lines[0], '#v2')
        self.assertEqual(lines[-1], '#end')
        self.assertTrue(lines[1].startswith('msg ca 0 c01 c 01'))
        self.assertEqual(lines[2], 'sleep 1000')
        self.assertTrue(lines[3].startswith('msg ca 0 c02 c 000000'))
        self.assertTrue(lines[5].startswith('msg ca 0 c03 c 01'))


if __name__ == '__main__':
    unittest.main()
