"""Alignment of the buffers the committed plugin/ libraries hand to QNX libc as structs (issue #38).

librghook-kombi.so / librghook-both.so pass `inherit` (rgkombi.cpp, Slog::start) to spawn() as a struct inheritance. It used to be a
u8 array, so the linker could put it at any address; at an unaligned one spawn() dies with SIGBUS inside mm-ipod, the head unit resets
and the plugin removes itself. Read from the ELF symbol tables of the built libraries (no clang needed), so it checks what goes to the
car: a source change that is not rebuilt into plugin/ fails here."""
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLUGIN = ROOT / 'plugin'


def elf32_objects(path):
    """{symbol name: (value, size)} of the OBJECT symbols in an ELF32 little-endian file's .symtab and .dynsym."""
    d = path.read_bytes()
    if d[:4] != b'\x7fELF' or d[4] != 1 or d[5] != 1:
        raise ValueError('%s: not ELF32 LE' % path)
    shoff, = struct.unpack_from('<I', d, 0x20)
    shentsize, shnum = struct.unpack_from('<HH', d, 0x2e)
    secs = [struct.unpack_from('<IIIIIIIIII', d, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for s in secs:
        if s[1] not in (2, 11):  # SHT_SYMTAB, SHT_DYNSYM
            continue
        strtab = secs[s[6]]
        for off in range(s[4], s[4] + s[5], 16):
            name, value, size, info = struct.unpack_from('<IIIB', d, off)
            if info & 0xf != 1:  # STT_OBJECT
                continue
            p = strtab[4] + name
            out[d[p:d.index(b'\0', p)].decode()] = (value, size)
    return out


class SpawnInheritance(unittest.TestCase):
    def test_inherit_is_8_byte_aligned(self):
        found = 0
        for so in sorted(PLUGIN.glob('*.so')):
            for name, (value, size) in elf32_objects(so).items():
                if 'inherit' not in name or 'Slog' not in name:
                    continue
                found += 1
                self.assertEqual(size, 512, '%s %s' % (so.name, name))
                self.assertEqual(value % 8, 0, '%s: %s at 0x%x, not 8-byte aligned (rebuild plugin/)' % (so.name, name, value))
        self.assertGreaterEqual(found, 2, 'Slog::start inherit not found in librghook-kombi.so / librghook-both.so')

    def test_source_not_a_byte_array(self):
        src = (ROOT / 'src' / 'rgkombi.cpp').read_text()
        self.assertNotIn('u8 inherit[', src)
        self.assertIn('unsigned long long inherit[', src)


if __name__ == '__main__':
    unittest.main()
