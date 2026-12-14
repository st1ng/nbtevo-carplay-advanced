"""librghook.so's IdentificationInformation rewrite (src/rghook.c patch_ident), built for this computer.

Route guidance: messages 0x5200..0x5204 and a RouteGuidanceDisplayComponent (30) are added. CarPlay Ultra check (test switch
cp_theme): a car maker's theme asset identifier goes in as param 6 of the WirelessCarPlayTransportComponent (24) and the
USBHostTransportComponent (16), as LIVI sends it (iap2-csm identification.rs); other groups stay byte for byte."""
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
#define read rg_read_hook
#define write rg_write_hook
#include "rghook.c"
#undef read
#undef write
extern int open(const char *, int, ...); extern int close(int); extern long read(int, void *, unsigned long);
extern int printf(const char *, ...); extern int unlink(const char *); extern int sscanf(const char *, const char *, ...);
int spawnle(int m, const char *p, const char *a, ...) { return -1; }  /* the session watcher (rg_watch_once): not run here */
static long h_read(int fd, void *b, size_t n) { return read(fd, b, n); }
static int h_open(const char *p, int f, ...) { return open(p, f); }
int main(int argc, char **argv) {   /* argv[1]: the message in hex */
  r_open = h_open; r_read = (long (*)(int, void *, size_t))h_read; r_close = close; r_unlink = unlink; inited = 1; logfd = -1;
  static u8 in[8192], out[8192];
  u32 n = 0;
  for (const char *p = argv[1]; p[0] && p[1]; p += 2) { unsigned v; sscanf(p, "%2x", &v); in[n++] = (u8)v; }
  u32 m = patch_ident(in, n, out);
  for (u32 i = 0; i < m; i++) printf("%02x", out[i]);
  printf("\n%s|%s|%u\n", ident_ids, ident_theme, ident_themed);
  return 0;
}
'''


def tlv(pid, data):
    return struct.pack('>HH', 4 + len(data), pid) + data


def u16(v):
    return struct.pack('>H', v)


def message(params):
    body = b''.join(params)
    return b'\x40\x40' + struct.pack('>H', 6 + len(body)) + b'\x1d\x01' + body


def parse(b, start=0):
    """[(pid, data)] of a parameter list"""
    out, i = [], start
    while i + 4 <= len(b):
        ln, pid = struct.unpack('>HH', b[i:i + 4])
        out.append((pid, b[i + 4:i + ln]))
        i += ln
    return out


WIFI = tlv(24, tlv(0, u16(3)) + tlv(1, b'WiFi\0') + tlv(2, b'') + tlv(4, b''))
USBH = tlv(16, tlv(0, u16(2)) + tlv(1, b'USB\0') + tlv(2, b'') + tlv(3, b'\x01') + tlv(4, b''))
BT = tlv(17, tlv(0, u16(1)) + tlv(1, b'BT\0') + tlv(2, b'') + tlv(3, b'\x11\x22\x33\x44\x55\x66'))
IDENT = message([tlv(0, b'NBT\0'), tlv(6, u16(0x4E09)), tlv(7, u16(0x4E0A)), BT, USBH, WIFI])


class Ident(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not shutil.which('clang'):
            raise unittest.SkipTest('clang not found')
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'h.c').write_text(HARNESS)
        cls.exe = d / 'h'
        subprocess.run(['clang', '-w', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(d / 'h.c')], check=True)
        cls.cfg = d / 'cfg'
        cls.cfg.mkdir()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_patch(self, theme=None):
        sw = self.cfg / 'cp_theme'
        if theme is None:
            sw.unlink(missing_ok=True)
        else:
            sw.write_text(theme)
        env = dict(os.environ, RGHOOK_CFG=str(self.cfg))
        out = subprocess.run([str(self.exe), IDENT.hex()], env=env, capture_output=True, text=True, check=True).stdout
        hexs, info = out.splitlines()
        b = bytes.fromhex(hexs)
        self.assertEqual(struct.unpack('>H', b[2:4])[0], len(b))   # the message length fixed
        return dict((pid, d) for pid, d in parse(b, 6)), info

    def test_without_switch_no_theme(self):
        p, info = self.run_patch()
        self.assertEqual(p[24], parse(WIFI)[0][1])
        self.assertEqual(p[16], parse(USBH)[0][1])
        self.assertIn(30, p)                                      # route guidance as before
        self.assertEqual(info, ' 0 6 7 17 16 24||0')

    def test_theme_id_in_both_carplay_transports(self):
        p, info = self.run_patch('44C9FA31EC:985:19.0\n')         # LIVI's form: id:version:sdk; only the id goes in
        for pid, orig in ((24, WIFI), (16, USBH)):
            g = parse(p[pid])
            self.assertEqual(g[:-1], parse(parse(orig)[0][1]))     # the group's own params unchanged, in order
            self.assertEqual(g[-1], (6, b'44C9FA31EC\0'))
        self.assertEqual(p[17], parse(BT)[0][1])                   # Bluetooth untouched
        self.assertIn(30, p)
        self.assertEqual(info, ' 0 6 7 17 16 24|44C9FA31EC|2')

    def test_an_old_theme_id_is_replaced(self):
        global IDENT
        keep = IDENT
        try:
            IDENT = message([tlv(24, tlv(0, u16(3)) + tlv(6, b'OLD\0') + tlv(4, b''))])
            p, _ = self.run_patch('NEW')
            self.assertEqual(parse(p[24]), [(0, u16(3)), (4, b''), (6, b'NEW\0')])
        finally:
            IDENT = keep


if __name__ == '__main__':
    unittest.main()
