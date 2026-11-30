"""src/chachapoly.h (ChaCha20-Poly1305 open, RFC 8439) built for the Mac: RFC 8439's AEAD vector, and random messages of every
length class against Python's cryptography (when installed); a wrong tag or AAD is refused and leaves the buffer as it was."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

MAIN = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef unsigned char u8;
typedef unsigned int u32;
#include "chachapoly.h"
static int hex(const char *s, u8 *out) {
  int n = 0;
  for (; s[0] && s[1]; s += 2)
    sscanf(s, "%2hhx", &out[n++]);
  return n;
}
/* argv: key nonce aad buf (hex); prints "ok <plain hex>" or "bad <buf hex>" */
int main(int c, char **v) {
  static u8 key[32], nonce[12], aad[1024], buf[70000];
  hex(v[1], key);
  hex(v[2], nonce);
  int al = hex(v[3], aad), n = hex(v[4], buf);
  int r = cp_open(key, nonce, aad, (u32)al, buf, (u32)n);
  printf(r ? "bad " : "ok ");
  for (int i = 0; i < (r ? n : n - 16); i++)
    printf("%02x", buf[i]);
  printf("\n");
  return 0;
}
'''

try:
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
except ImportError:
    ChaCha20Poly1305 = None


class ChaChaPoly(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / 'm.c'
        src.write_text(MAIN)
        cls.exe = str(Path(cls.tmp.name) / 'm')
        subprocess.run(['cc', '-O2', '-Wall', '-Werror', '-I', str(ROOT / 'src'), '-o', cls.exe, str(src)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def open(self, key, nonce, aad, buf):
        r = subprocess.run([self.exe, key.hex(), nonce.hex(), aad.hex() or '', buf.hex() or ''], capture_output=True, text=True)
        word, _, data = r.stdout.strip().partition(' ')
        return word, bytes.fromhex(data)

    def test_rfc8439_vector(self):
        key = bytes(range(0x80, 0xa0))
        nonce = bytes.fromhex('070000004041424344454647')
        aad = bytes.fromhex('50515253c0c1c2c3c4c5c6c7')
        plain = (b"Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen "
                 b"would be it.")
        ct = bytes.fromhex(
            'd31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b'
            '2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586ce'
            'c64b6116')
        tag = bytes.fromhex('1ae10b594f09e26a7e902ecbd0600691')
        self.assertEqual(self.open(key, nonce, aad, ct + tag), ('ok', plain))

    @unittest.skipUnless(ChaCha20Poly1305, 'needs cryptography')
    def test_against_cryptography(self):
        for n in (0, 1, 15, 16, 17, 63, 64, 65, 127, 128, 1000, 4097):
            key, aad = os.urandom(32), os.urandom(128)
            nonce = b'\0\0\0\0' + n.to_bytes(8, 'little')
            plain = os.urandom(n)
            sealed = ChaCha20Poly1305(key).encrypt(nonce, plain, aad)
            self.assertEqual(self.open(key, nonce, aad, sealed), ('ok', plain), n)

    @unittest.skipUnless(ChaCha20Poly1305, 'needs cryptography')
    def test_wrong_tag_or_aad_refused_unchanged(self):
        key, aad, nonce = os.urandom(32), os.urandom(128), bytes(12)
        sealed = ChaCha20Poly1305(key).encrypt(nonce, os.urandom(200), aad)
        bad = sealed[:-1] + bytes([sealed[-1] ^ 1])
        self.assertEqual(self.open(key, nonce, aad, bad), ('bad', bad))
        self.assertEqual(self.open(key, nonce, aad[:-1] + b'x', sealed), ('bad', sealed))


if __name__ == '__main__':
    unittest.main()
