"""src/ccfilter.h, the Check Control popup filter (docs/CHECK_CONTROL_FILTER.md): the cc_filter switch parser, built for the host,
and the stub and hook words, checked by decoding them (no firmware needed). With CPA_HMI_1703 set to the plain HmiMain3D of
ID5_1703-490-1650ZD Build 139, the anchor words are also checked against the file, as the plugin checks them in the car."""
import os
import re
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
HEADER = (SRC / 'ccfilter.h').read_text()
CPM = (SRC / 'cpm.cpp').read_text()
HARNESS = r'''
#include <cstdio>
#include <cstring>
#include "ccfilter.h"
// stdin: one cc_filter file per line ("\n" inside written as "|"); stdout: the IDs it gives, then "stub" lines
int main(int argc, char **argv) {
  char line[256];
  while (fgets(line, sizeof line, stdin)) {
    line[strcspn(line, "\n")] = 0;
    for (char *q = line; *q; q++) if (*q == '|') *q = '\n';
    ccf::u16 ids[4]; ccf::u32 n = ccf::parse(line, (long)strlen(line), ids, 4);
    printf("IDS");
    for (ccf::u32 i = 0; i < n; i++) printf(" %u", ids[i]);
    printf("\n");
  }
  ccf::u32 t[ccf::kStubN]; ccf::stub(t, 0x12345678);
  printf("STUB"); for (ccf::u32 i = 0; i < ccf::kStubN; i++) printf(" %08x", t[i]); printf("\n");
}
'''


def header_words(name):
    block = HEADER[HEADER.index(name):]
    block = block[block.index('{') + 1:block.index('}')]
    return [int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', block)]


def entries_of_header():
    """{name: (fn, w0, w1, [(addr, word)] * 3)} of the ccf::Entry constants."""
    out = {}
    for m in re.finditer(r'const Entry (\w+) = \{([^;]*)\};', HEADER):
        v = [int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', m.group(2))]
        out[m.group(1)] = (v[0], v[1], v[2], [(v[3 + 2 * i], v[4 + 2 * i]) for i in range(3)])
    return out


def ldr_pc_target(addr, w):
    """ldr<c> rX, [pc, #imm12] -> the literal's address."""
    assert (w & 0x0f7f0000) == 0x051f0000, hex(w)
    imm = w & 0xfff
    return addr + 8 + (imm if w & (1 << 23) else -imm)


class CcFilterTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src = Path(cls.tmp.name) / 'c.cpp'
        src.write_text(HARNESS)
        cls.exe = Path(cls.tmp.name) / 'c'
        subprocess.run(['c++', '-std=c++11', '-I', str(SRC), '-o', str(cls.exe), str(src)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_lines(self, lines):
        r = subprocess.run([str(self.exe)], input='\n'.join(lines) + '\n', capture_output=True, text=True, check=True)
        return r.stdout.splitlines()

    def ids(self, text):
        return [int(x) for x in self.run_lines([text])[0].split()[1:]]

    def test_parse(self):
        self.assertEqual(self.ids('631'), [631])
        self.assertEqual(self.ids('0x277'), [0x277])
        self.assertEqual(self.ids('0X1A, 26'), [0x1a, 26])
        self.assertEqual(self.ids('1a2'), [0x1a2])                    # a-f digits without 0x: hex
        self.assertEqual(self.ids('12,34 56|78'), [12, 34, 56, 78])
        self.assertEqual(self.ids('  0x10\r|'), [16])                  # an echo'd file with CR LF
        self.assertEqual(self.ids('65535,65536,0x10000,7'), [65535, 7])   # above 0xffff dropped
        self.assertEqual(self.ids('12x,0xg,abc'), [0xabc])             # bad tokens dropped
        self.assertEqual(self.ids(''), [])
        self.assertEqual(self.ids('1,2,3,4,5,6'), [1, 2, 3, 4])        # at most max IDs

    def test_stub_words(self):
        t = [int(x, 16) for x in self.run_lines([])[-1].split()[1:]]
        self.assertEqual(len(t), 13)
        base = 0x100000
        a = lambda i: base + 4 * i
        self.assertEqual(t[0], 0xe92d500f)                             # push {r0-r3, ip, lr}
        self.assertEqual(t[6], 0xe8bd500f)                             # pop, the same registers
        self.assertEqual(t[1], 0xe15b01b8)                             # ldrh r0, [fp, #-0x18]: the CC-ID
        self.assertEqual(t[2], 0xe51b1028)                             # ldr r1, [fp, #-0x28]: the type
        self.assertEqual(ldr_pc_target(a(3), t[3]), a(10))             # ip = the function
        self.assertEqual(t[3] >> 12 & 0xf, 12)
        self.assertEqual(t[4], 0xe12fff3c)                             # blx ip
        self.assertEqual(t[5], 0xe58d000c)                             # result -> saved r3 (sp + 12)
        self.assertEqual(t[7], 0xe3530001)                             # cmp r3, #1
        self.assertEqual(t[8] >> 28, 0x8)                              # hi
        self.assertEqual(ldr_pc_target(a(8), t[8]), a(11))
        self.assertEqual(t[9] >> 28, 0xe)
        self.assertEqual(ldr_pc_target(a(9), t[9]), a(12))
        self.assertEqual(t[10:], [0x12345678, 0x154e3d4, 0x154e310])   # fn, type C path, popup path

    def test_hook_words_match_the_anchor(self):
        anchor = header_words('kAnchorWords[9]')
        self.assertEqual(len(anchor), 9)
        # cpm.cpp writes over the 6th and 7th anchor words (0x154e304, 0x154e308) with ldr pc, [pc, #-4] and the stub's address
        m = re.search(r'\{ ccf::kHookAt, 0x([0-9a-f]+), 0x([0-9a-f]+) \}, \{ ccf::kHookAt \+ 4, 0x([0-9a-f]+),', CPM)
        self.assertIsNotNone(m)
        self.assertEqual(int(m.group(1), 16), anchor[5])
        self.assertEqual(int(m.group(3), 16), anchor[6])
        self.assertEqual(int(m.group(2), 16), 0xe51ff004)
        self.assertEqual(ldr_pc_target(0x154e304, 0xe51ff004), 0x154e308)
        # the branches the anchor keeps go to the stub's type C target
        for addr, w in ((0x154e300, anchor[4]), (0x154e30c, anchor[7])):
            off = w & 0xffffff
            off -= 0x1000000 if off & 0x800000 else 0
            self.assertEqual(addr + 8 + 4 * off, 0x154e3d4)
        self.assertIn('installCcHook();', CPM[CPM.index('void applyAtStart()'):])

    def test_entry_hooks(self):
        """The adapter's popup slot and CDevCarCheckControl::handlePopupRequest: hooked words are a push and 'add fp, sp', the
        trampoline jumps back past them, and cpm.cpp installs both."""
        entries = entries_of_header()
        self.assertEqual(sorted(entries), ['kAdapterPopup', 'kCheckControlPopup'])
        for name, (fn, w0, w1, checks) in entries.items():
            self.assertEqual(w0 >> 16, 0xe92d, name)                   # push {..., fp, lr}
            self.assertTrue(w0 & 0x4800 == 0x4800, name)
            self.assertEqual(w1 & 0xffff0000, 0xe28d0000, name)        # add fp, sp, #n
            self.assertEqual(len(checks), 3, name)
            self.assertIn('ccf::%s' % name, CPM)
        # the adapter's thunk (vtable 0x2e723ec slot +4) falls into the hooked entry
        fn, _, _, checks = entries['kAdapterPopup']
        self.assertEqual(checks[0], (fn - 8, 0xe240001c))              # sub r0, r0, #0x1c
        self.assertEqual(checks[1], (fn - 4, 0xeaffffff))              # b fn
        tramp = re.search(r't\[2\] = 0x([0-9a-f]+);[^\n]*\n  t\[3\] = e\.fn \+ 8;', HEADER)
        self.assertIsNotNone(tramp)
        self.assertEqual(int(tramp.group(1), 16), 0xe51ff004)
        self.assertIn('"ID5_1703-490-1650ZD Build 139"', CPM[CPM.index('bool installCcHook()'):])


@unittest.skipUnless(os.environ.get('CPA_HMI_1703'), 'CPA_HMI_1703: the plain HmiMain3D of ID5_1703-490-1650ZD Build 139')
class CcFilter1703(unittest.TestCase):
    def test_anchor_in_the_file(self):
        d = Path(os.environ['CPA_HMI_1703']).read_bytes()
        phoff, = struct.unpack_from('<I', d, 0x1c)
        phentsize, phnum = struct.unpack_from('<HH', d, 0x2a)
        for i in range(phnum):
            p_type, p_off, p_vaddr, _, p_filesz, _, p_flags, _ = struct.unpack_from('<8I', d, phoff + i * phentsize)
            if p_type == 1 and p_flags & 1:
                o = p_off + 0x154e2f0 - p_vaddr
                self.assertEqual(list(struct.unpack_from('<9I', d, o)), header_words('kAnchorWords[9]'))
                at = lambda a: struct.unpack_from('<I', d, p_off + a - p_vaddr)[0]
                for name, (fn, w0, w1, checks) in entries_of_header().items():
                    self.assertEqual((at(fn), at(fn + 4)), (w0, w1), name)
                    for a, w in checks:
                        self.assertEqual(at(a), w, (name, hex(a)))
                return
        self.fail('no executable segment')


if __name__ == '__main__':
    unittest.main()
