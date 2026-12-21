""""Full-screen CarPlay" file changes: src/pbwpatch.h (the HMI layout) and src/iniwide.h (carplay.ini), built for the Mac.

No firmware is kept here. The synthetic cases build small protobuf files with the same structure as the HMI's layouts. The cases on
real files run only when CPA_LAYOUTS names a folder with them (anything below it is searched), for example the IDEmu repository's
cache/bmw-layouts with one folder per HMI build:
    <CPA_LAYOUTS>/006_017_006/.../ro/mini/id5/widget/generated/Spec_State_Merged.pbw   (MINI brand package, swfl 2716)
    <CPA_LAYOUTS>/006_017_006/.../ro/common/widget/generated/Spec_State_Merged.pbw     (HMI package, swfl 2720: BMW's CarPlay state)
    <CPA_LAYOUTS>/006_006_006/...                                                      (the same for ID5_1703-490 Build 139)
    <CPA_LAYOUTS>/006_017_006/.../opt/conn/data/carplay/carplay.ini                     (swfl 271a; 006_006_006 has the same file)
    <CPA_LAYOUTS>/007_047_001/.../opt/conn/data/carplay/carplay.ini                     (optional: 007's own full-width sections)
The outputs of the known input files are pinned by SHA-256 (the MINI ones as the plugin made them before BMW support).
"""
import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LAYOUTS = Path(os.environ['CPA_LAYOUTS']) if os.environ.get('CPA_LAYOUTS') else None

HARNESS = r'''
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "pbwpatch.h"
#include "iniwide.h"
static unsigned char b[1 << 21], o[(1 << 21) + 4096];
int main(int argc, char **argv) {  // mode in out
  FILE *f = fopen(argv[2], "rb");
  if (!f) return 2;
  unsigned n = fread(b, 1, sizeof b, f), m = 0;
  fclose(f);
  const char *w = 0, *k = argv[1];
  if (!strcmp(k, "mini006")) m = pbw::patch(b, n, o);
  else if (!strcmp(k, "mini1703")) m = pbw::patchFixed(b, n, o);
  else if (!strcmp(k, "bmw1703")) m = pbw::patchCommon1703(b, n, o);
  else if (!strcmp(k, "bmw1607")) m = pbw::patchCommon1607(b, n, o);
  else if (!strncmp(k, "wide:", 5)) m = pbw::wideCopy(pbw::wideLayout(k + 5, strlen(k + 5)), b, n, o);
  else if (!strcmp(k, "bmwref")) m = pbw::patchCommonRef(b, n, o);
  else if (!strcmp(k, "bmw006")) return pbw::hasFullscreen006(b, n) ? 0 : 3;
  else if (!strcmp(k, "bmwnamed")) return pbw::hasFullscreenNamed(b, n) ? 0 : 3;
  else if (!strcmp(k, "bmwidx")) return pbw::hasFullscreenIndexed(b, n) ? 0 : 3;
  else if (!strcmp(k, "ini")) m = ini::patch(b, n, o, true, false);
  else if (!strcmp(k, "narrowbmw")) return ini::supportedBmwTemplate(b, n, false) ? 0 : 3;
  else if (!strcmp(k, "dualbmw")) return ini::supportedBmwTemplate(b, n, true) ? 0 : 3;
  else if (!strcmp(k, "inibmw")) m = ini::patch(b, n, o, true, false, true);
  else if (!strcmp(k, "conn")) m = ini::patchConn(b, n, o, true, false, 0, false, 0, &w);
  else if (!strcmp(k, "connbmw")) m = ini::patchConn(b, n, o, true, false, 0, false, 0, &w, 1);
  else if (!strncmp(k, "connbmw", 7)) m = ini::patchConn(b, n, o, true, false, 0, false, 0, &w, 1, (unsigned)atoi(k + 7));
  else if (!strcmp(k, "connmini")) m = ini::patchConn(b, n, o, true, false, 0, false, 0, &w, 0);
  else if (!strncmp(k, "screen", 6)) return ini::matchesBmwScreen(b, n, atoi(k + 6)) ? 0 : 3;
  else if (!strcmp(k, "brand")) { printf("%d\n", ini::screenBrand(b, n)); return 0; }
  if (!m) return 3;
  f = fopen(argv[3], "wb");
  fwrite(o, 1, m, f);
  fclose(f);
  if (w) printf("%s\n", w);
  return 0;
}
'''

# known inputs (SHA-256) -> the output the plugin must write (SHA-256); None = nothing is written (006 BMW: the HMI's own slot)
KNOWN = {
    'mini006': ('01175b85ad8156b93bb1ab23e2367a6ed6f5d58f0584b56838c66aba4008e782',
                '92fd52f35b68331e5234a20c46d62a75e1deec348dd5cbf9548cc7ff87bec10e'),
    'mini1703': ('e8263cac770e957befea2b3299f01d6f07a5d6c8025e2d53e3f428300037dd9a',
                 '16ec36d9f666ce1956c43a3a4347780bd1711eff5c77fc00092a7c492f1f2bf0'),
    'bmw006': ('e7d86ccb3fa4b72ac190a3d87546807f237cc0e45550de2aeeea2945e5a87250', None),
    'bmwnamed': ('e860277a07c824355d31b7305c0be953994402372eab69819758458091383656', None),   # 1903-490 Build 41 (issue #10)
    'bmw1703': ('ba7989d773baaa87941e752a94c1d770b68a524cdb8ba0a4b3761fc4ea9cc196',
                'b9ff4218ba4752286a39bba7e405e21fc1b3b91412c60cdb546fb64d9c487b29'),
    'bmwref': ('f71d18d4798b85a066b4713d5bd44a024db45169b5f106a485224b8d32de1702',      # 1703-490-1650HA Build 79 (issue #40)
               '1736eb5a5e6ef6fbd5133dfcf1a6d2b8bf47af67a68877f821161fe7acf973d0'),
    'bmw1607': ('ee50dd548e2e6b4fc2bd59a77863512ca4e76d4103c42298a753908f38372558',
                '62ba4c592bba9472cf611eb556dffc4197ba8e90b6b8fc376947cc4ed6efe078'),
}
# common layouts of PSdZData's NBT Evo HMI SWFL (swfl_00002720): 006's slot keyed on IsCarPlayFullscreen with the build's own name
# indices (pbw::hasFullscreenIndexed), nothing written
KNOWN_IDX = {
    '006_025_001': 'f121ae14fe9edb17d8c5d68bc441dbce6f501c6ca3f018cc5918e0c7f6718bec',   # ID5_1807-490-1809H Build 29
    '006_027_001': 'd98e1d59002fdee9253487bc9adbbf0685b62e0f14669c6b3b00401927095ba7',   # ID5_1811-490-1827D Build 34
    '007_001_016': '526e9481e0a632abd39dd0269306e996a5b1190809d8fa2d8d0e339d0ab5fee0',   # ID5_1911-490-1922A Build 22
    '007_005_013': '72c9666699acd7af9cc8109f6a97f6e122ce50f0d3da5e9f26ea5fb3c984a4f0',   # ID5_1911-490-1922L Build 32
    '007_007_008': '88605f6740244ad2fd813ccbe5d63f389d0632575bbd861c6d6702312685881d',   # ID5_2003-490-1936A Build 1
    '007_030_001': '15e70b99e173097efbca1b410949be432e62375eff6c2868fcf8a15759f27b48',   # ID5_2103-520-2051A Build 37
    '007_039_008': '2e3c3b37f4c602f50cff9413e0412aca31b271c7ae02b7b575ae4d4a13acf3b0',   # ID5_2111-540-2142A Build 28
}


# ---- a minimal protobuf writer / reader ----------------------------------------------------------------------------------------
def varint(v):
    out = bytearray()
    while v >= 0x80:
        out.append(v & 0x7f | 0x80)
        v >>= 7
    out.append(v)
    return bytes(out)


def ld(field, payload):          # length-delimited field
    return varint(field << 3 | 2) + varint(len(payload)) + payload


def vi(field, v):                # varint field
    return varint(field << 3) + varint(v)


def parse(d):
    i, out = 0, []
    while i < len(d):
        k, i = _rv(d, i)
        f, t = k >> 3, k & 7
        if t == 0:
            v, i = _rv(d, i)
        elif t == 1:
            v, i = d[i:i + 8], i + 8
        elif t == 5:
            v, i = d[i:i + 4], i + 4
        elif t == 2:
            n, i = _rv(d, i)
            v, i = d[i:i + n], i + n
        else:
            raise ValueError('wire type %d' % t)
        out.append((f, t, v))
    if i != len(d):
        raise ValueError('trailing bytes')
    return out


def _rv(d, i):
    r = s = 0
    while True:
        b = d[i]
        i += 1
        r |= (b & 0x7f) << s
        s += 7
        if b < 0x80:
            return r, i


def decodes_fully(test, b, depth=0):
    """every length-delimited value that decodes as a message re-encodes to the same bytes (the lengths were fixed)"""
    for f, t, v in parse(b):
        if t == 2 and depth < 60:
            try:
                sub = parse(v)
            except (ValueError, IndexError):
                continue
            if sub:
                decodes_fully(test, v, depth + 1)


# the HMI's layout pieces (as in HMI ID5_1703-490: names in strings)
def name(s):
    return ld(1, ld(2, s.encode()))


def ref(s, kind):               # operand: a name; kind 0/1 own parameter, 4 constant
    return ld(1, ld(2, s.encode())) + ld(2, vi(4, kind))


def lit(v):                     # operand: a float literal
    return ld(2, ld(1, ld(5, varint(3 << 3 | 5) + struct.pack('<f', v))))


def vec3(*ops):                 # expression vec3(float, float, float)
    return vi(1, 21) + vi(2, 2) + vi(2, 2) + vi(2, 2) + b''.join(ld(3, o) for o in ops)


def widget(wname, size, pos):   # a layout entry: name, size (field 3), position (field 5)
    return ld(1, ld(1, ld(2, wname.encode())) + ld(3, ld(2, ld(5, size))) + ld(5, ld(2, ld(5, pos))))


def state(sname, *body):
    return ld(1, name(sname) + ld(2, ld(2, b'eWidgetType_BasicTablet')) + b''.join(body))


def bmw_carplay_1703(slot_w=None, panel_x=None):
    slot_w = slot_w or ref('smallScreenW', 4)
    panel_x = panel_x or ref('smallScreenW', 4)
    slot = widget('Table', vec3(slot_w, ref('defaultD', 4), ref('eParam_WidgetHeight', 1)), vec3(lit(0), lit(0), lit(0)))
    panel = widget('ContentPreview', vec3(ref('contentPreviewW', 4), ref('defaultD', 4), ref('contentPreviewH', 4)),
                   vec3(panel_x, lit(0), ref('contentPreviewMB', 4)))
    return state('LT_State_CarPlay', ld(4, ld(1, ld(2, b'spec') + ld(2, slot + panel))))


# the older common layout (HMI ID5_1607-490 Build 153): names are numeric indices, the CarPlay state's header is 21238
def nref(idx, kind=4):          # operand: a name index; kind 0/1 own parameter, 4 constant
    return ld(1, vi(1, idx)) + ld(2, vi(4, kind))


def state_1607(*body, id=21238):
    return ld(1, ld(1, vi(1, id)) + b''.join(body))


def bmw_carplay_1607(slot_w=None, panel_x=None, slot_extra=None):
    slot_w = lit(900.0) if slot_w is None else slot_w
    panel_x = nref(19001) if panel_x is None else panel_x
    slot = vec3(slot_w, nref(17357), slot_extra if slot_extra is not None else nref(8416, 1))
    panel = vec3(panel_x, lit(0), nref(17263))
    return state_1607(ld(4, ld(1, ld(2, b'spec') + ld(2, slot + panel))))


# HMI ID5_1703-490-1650HA Build 79 (BMW F22, issue #40): names as indices (as 1607), the CarPlay state shaped as 1703 Build 139's
# (the slot's width the reference smallScreenW); the indices are Build 79's
def bmw_carplay_ref(slot_w=None, panel_x=None, slot_h=None, id=26192, w=23606):
    slot_w = nref(w) if slot_w is None else slot_w
    panel_x = nref(w) if panel_x is None else panel_x
    slot = vec3(slot_w, nref(21653), nref(4272, 1) if slot_h is None else slot_h)
    size = vec3(nref(21546), nref(21653), nref(3499))           # the panel's size: no own (kind 1) height, not a slot
    panel = vec3(panel_x, lit(0), nref(21540))
    return state_1607(ld(4, ld(1, ld(2, b'spec') + ld(2, slot + size + panel))), id=id)


def a4a_ref():                  # Build 79's A4A state: a literal 819 slot, its panel at another reference
    body = vec3(lit(819.0), nref(21653), nref(3499)) + vec3(nref(21541), lit(0), nref(21540))
    return state_1607(ld(4, ld(1, ld(2, b'spec') + ld(2, body))), id=26188)


def other_state_1703():         # another state with the same side-panel position: only the CarPlay state may change
    panel = widget('ContentPreview', vec3(ref('contentPreviewW', 4), ref('defaultD', 4), ref('contentPreviewH', 4)),
                   vec3(ref('smallScreenW', 4), lit(0), ref('contentPreviewMB', 4)))
    return state('LT_State_Media', ld(4, ld(1, ld(2, b'spec') + ld(2, panel))))


class Layout(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cxx = shutil.which('clang++') or shutil.which('c++')
        if not cxx:
            raise unittest.SkipTest('clang++ not found')
        cls.tmp = tempfile.TemporaryDirectory(prefix='cpa-layout-')
        cls.d = Path(cls.tmp.name)
        (cls.d / 'h.cpp').write_text(HARNESS)
        cls.exe = cls.d / 'h'
        subprocess.run([cxx, '-std=c++11', '-I', str(ROOT / 'src'), '-o', str(cls.exe), str(cls.d / 'h.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_h(self, mode, data):
        src = self.d / ('in-' + mode)
        out = self.d / ('out-' + mode)
        src.write_bytes(data)
        r = subprocess.run([str(self.exe), mode, str(src), str(out)], capture_output=True)
        self.assertIn(r.returncode, (0, 3), r.stderr)
        self.last_stdout = r.stdout.decode().strip()
        if mode in ('bmw006', 'bmwnamed', 'brand', 'bmwidx', 'narrowbmw', 'dualbmw', 'screen1280', 'screen1440'):
            return r.returncode == 0
        return out.read_bytes() if r.returncode == 0 else None

    # ---- synthetic ----------------------------------------------------------------------------------------------------------------
    def test_bmw_working_screen(self):
        for panel, height, narrow in ((1280, 480, 800), (1440, 540, 900)):
            for width in (narrow, panel):
                data = (f'[Screen]\r\nWidth={width}\r\nHeight={height}\r\nPhysicalWidth=131\r\n'
                        f'VideoURL=screen:/any?dstw={width}&dsth={height}\r\n[Other]\nWidth=1\n').encode()
                mode = f'screen{panel}'
                self.assertTrue(self.run_h(mode, data))
                self.assertFalse(self.run_h('screen1440' if panel == 1280 else 'screen1280', data))
                for bad in (data + data, data.replace(b'dsth=', b'dsth=1'), data.replace(b'dstw=', b'x='),
                            data.replace(b'Height=', b'Other='), data.replace(b'Width=', b'Width=1\nWidth='),
                            data.replace(b'Height=', b'Height=0\nHeight='), data.replace(b'[Screen]', b'[Screen]junk'),
                            data.replace(b'VideoURL=', b'VideoURL=bad\nVideoURL='), data.replace(b'&dsth', b'x&dsth'),
                            data.replace(b'dstw=', b'dstw=0&dstw='), data.replace(b'dstw=', b'dstw= ')):
                    self.assertFalse(self.run_h(mode, bad))

    def test_fullscreen_coding(self):
        src = (ROOT / 'src/cpm.cpp').read_text()
        fn = src[src.index('int checkedFullscreen('):src.index('int g_fsCoded =')]
        exe = self.d / 'coding'
        code = fn + """
int main() {
  // Bit order: HMI, active, inactive. Only 001 and 110 are unambiguous.
  const int expected[] = {-1, 0, -1, -1, -1, -1, 1, -1};
  for (int i = 0; i < 8; ++i)
    if (checkedFullscreen(i & 4, i & 2, i & 1) != expected[i]) return 1;
  return 0;
}
"""
        subprocess.run([shutil.which('clang++') or 'c++', '-x', 'c++', '-', '-o', str(exe)],
                       input=code, text=True, check=True)
        subprocess.run([str(exe)], check=True)

    def test_bmw1703_synthetic(self):
        src = state('LT_State_Start', name('x')) + other_state_1703() + bmw_carplay_1703() + other_state_1703()
        out = self.run_h('bmw1703', src)
        want = (state('LT_State_Start', name('x')) + other_state_1703() + bmw_carplay_1703(ref('screenW', 4), lit(2000)) +
                other_state_1703())
        self.assertEqual(out, want)
        self.assertEqual(len(out), len(src) - 14)
        decodes_fully(self, out)
        self.assertIsNone(self.run_h('bmw1703', out))                       # already changed: refused

    def test_bmw1703_refuses_unexpected(self):
        self.assertIsNone(self.run_h('bmw1703', other_state_1703()))      # no CarPlay state
        self.assertIsNone(self.run_h('bmw1703', bmw_carplay_1703() * 2))  # two CarPlay states
        self.assertIsNone(self.run_h('bmw1703', bmw_carplay_1703(panel_x=ref('layoutScreenW', 4))))   # side panel elsewhere
        self.assertIsNone(self.run_h('bmw1703', bmw_carplay_1703(lit(844))))   # the MINI slot (844): patchFixed's, not this
        self.assertIsNotNone(self.run_h('bmw1703', bmw_carplay_1703()))
        self.assertIsNone(self.run_h('bmw1703', b'\x0a\x05abc'))           # not protobuf

    def test_bmw1607_synthetic(self):
        src = state_1607(ld(2, vi(1, 7)), id=21239) + bmw_carplay_1607() + state_1607(ld(2, vi(1, 8)), id=21240)
        out = self.run_h('bmw1607', src)
        want = (state_1607(ld(2, vi(1, 7)), id=21239) +
                bmw_carplay_1607(slot_w=lit(1440.0), panel_x=lit(2000.0)) +
                state_1607(ld(2, vi(1, 8)), id=21240))
        self.assertEqual(out, want)
        self.assertEqual(len(out), len(src) + 1)
        decodes_fully(self, out)
        self.assertIsNone(self.run_h('bmw1607', out))                       # already changed: refused

    def test_bmw1607_refuses_unexpected(self):
        self.assertIsNone(self.run_h('bmw1607', state_1607(ld(2, vi(1, 7)), id=21239)))   # no CarPlay state
        self.assertIsNone(self.run_h('bmw1607', bmw_carplay_1607() * 2))               # two CarPlay states
        self.assertIsNone(self.run_h('bmw1607', bmw_carplay_1607(slot_w=lit(819.0))))  # the A4A slot
        self.assertIsNone(self.run_h('bmw1607', bmw_carplay_1607(panel_x=nref(19002))))  # panel elsewhere
        self.assertIsNone(self.run_h('bmw1607', b'\x0a\x05abc'))                       # not protobuf
        self.assertIsNotNone(self.run_h('bmw1607', bmw_carplay_1607()))

    def test_bmwref_synthetic(self):
        other = state_1607(ld(2, vi(1, 8)), id=26193)
        src = a4a_ref() + bmw_carplay_ref() + other
        out = self.run_h('bmwref', src)
        want = a4a_ref() + bmw_carplay_ref(slot_w=lit(1440.0), panel_x=lit(2000.0)) + other
        self.assertEqual(out, want)
        self.assertEqual(len(out), len(src) + 2)                            # two references (3-byte indices) -> literals
        decodes_fully(self, out)
        self.assertIsNone(self.run_h('bmwref', out))                        # already changed: refused
        self.assertEqual(self.run_h('bmwref', bmw_carplay_ref(id=30001, w=300)),     # other indices: found by shape
                         bmw_carplay_ref(slot_w=lit(1440.0), panel_x=lit(2000.0), id=30001, w=300))

    def test_bmwref_refuses_unexpected(self):
        self.assertIsNone(self.run_h('bmwref', a4a_ref()))                                   # no CarPlay state
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_ref() * 2))                       # two CarPlay states
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_ref(id=26192) + bmw_carplay_ref(id=26199, w=23607)))  # two slots
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_ref(panel_x=nref(23607))))        # panel at another reference
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_ref(slot_h=nref(4272, 4))))       # no own height: not the slot
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_ref(slot_w=lit(900.0))))          # 1607's literal slot
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_1607()))                          # 1607's layout: patchCommon1607's
        self.assertIsNone(self.run_h('bmwref', bmw_carplay_1703()))                          # named (1703 Build 139): never
        self.assertIsNone(self.run_h('bmwref', b'\x0a\x05abc'))                              # not protobuf
        self.assertIsNone(self.run_h('bmw1607', bmw_carplay_ref()))                          # and the other patches leave it
        self.assertIsNone(self.run_h('bmw1703', bmw_carplay_ref()))

    def test_bmw006_synthetic(self):
        def ix(i, kind):
            return ld(1, vi(1, i)) + ld(2, vi(4, kind))
        sel = ld(2, ld(5, vi(1, 18) + vi(2, 11) + vi(2, 2) + vi(2, 2) + ld(3, ix(2243, 0)) + ld(3, ix(4631, 4)) + ld(3, ix(25094, 4))))
        slot = vi(1, 21) + vi(2, 2) + vi(2, 2) + vi(2, 2) + ld(3, sel) + ld(3, ix(23046, 4)) + ld(3, ix(4353, 1))
        good = ld(1, ld(1, vi(1, 27810)) + ld(4, ld(3, ld(2, ld(5, slot)))))
        other = ld(1, ld(1, vi(1, 12345)) + ld(4, ld(3, ld(2, ld(5, slot)))))
        self.assertTrue(self.run_h('bmw006', other + good))
        self.assertFalse(self.run_h('bmw006', other))                       # the slot, but not in LT_State_CarPlay
        self.assertFalse(self.run_h('bmw006', good.replace(ix(4631, 4), ix(4632, 4))))
        self.assertTrue(self.run_h('bmwidx', good))                         # the shape check finds 006's slot too...
        self.assertFalse(self.run_h('bmwidx', other + good))                # ...but only one ('other' holds a second)

    def test_bmwidx_synthetic(self):
        """Indexed layouts including 1807 Build 29 (issue #59): 006's slot with the build's own name indices, found by shape."""
        def ix(i, kind):
            return ld(1, vi(1, i)) + ld(2, vi(4, kind))
        def slot(flag=(2276, 0), on=(4683, 4), off=(25912, 4), d=(23831, 4), h=(4399, 1), sel_ops=None):
            ops = sel_ops if sel_ops is not None else ld(3, ix(*flag)) + ld(3, ix(*on)) + ld(3, ix(*off))
            sel = ld(2, ld(5, vi(1, 18) + vi(2, 11) + vi(2, 2) + vi(2, 2) + ops))
            return vi(1, 21) + vi(2, 2) + vi(2, 2) + vi(2, 2) + ld(3, sel) + ld(3, ix(*d)) + ld(3, ix(*h))
        def st(body, id=28001):
            return ld(1, ld(1, vi(1, id)) + ld(4, ld(3, ld(2, ld(5, body)))))
        other = st(vec3(nref(100), lit(0), nref(200)), id=12345)
        good = other + st(slot())
        self.assertTrue(self.run_h('bmwidx', good))
        self.assertFalse(self.run_h('bmw006', good))                        # 006's indices only
        self.assertTrue(self.run_h('bmwidx', other + st(slot(flag=(9, 0), on=(100000, 4)))))   # 1- and 3-byte indices
        self.assertFalse(self.run_h('bmwidx', other))                       # no such slot
        self.assertFalse(self.run_h('bmwidx', good + st(slot(), id=28002)))  # two of them
        self.assertFalse(self.run_h('bmwidx', other + st(slot(flag=(2276, 4)))))   # the condition not an own parameter
        self.assertFalse(self.run_h('bmwidx', other + st(slot(off=(25912, 1)))))   # a branch not a constant
        self.assertFalse(self.run_h('bmwidx', other + st(slot(h=(4399, 4)))))      # the height not an own parameter
        self.assertFalse(self.run_h('bmwidx', other + st(slot(sel_ops=ld(3, ix(2276, 0)) + lit(1440.0) + ld(3, ix(25912, 4))))))
        self.assertFalse(self.run_h('bmwidx', other + st(slot(sel_ops=ld(3, ix(2276, 0)) + ld(3, ix(4683, 4))))))   # two operands
        self.assertFalse(self.run_h('bmwidx', bmw_carplay_ref() + a4a_ref()))       # 1703 Build 79's slot (no select)
        self.assertFalse(self.run_h('bmwidx', bmw_carplay_1607()))
        self.assertFalse(self.run_h('bmwidx', bmw_carplay_1703()))
        for mode in ('bmw1703', 'bmw1607', 'bmwref', 'mini006', 'mini1703'):
            self.assertIsNone(self.run_h(mode, good), mode)                 # nothing to write there

    def test_bmw_named_synthetic(self):
        """1903-490 Build 41 (issue #10): string names as in 1703, the slot keyed on IsCarPlayFullscreen as in 006."""
        def carplay(slot_w):
            slot = widget('Table', vec3(slot_w, ref('defaultD', 4), ref('eParam_WidgetHeight', 1)), vec3(lit(0), lit(0), lit(0)))
            return state('LT_State_CarPlay', ld(4, ld(1, ld(2, b'spec') + ld(2, slot))))
        sel = ld(2, ld(5, vi(1, 18) + vi(2, 11) + vi(2, 2) + vi(2, 2) + ld(3, ref('IsCarPlayFullscreen', 0)) +
                       ld(3, ref('screenW', 4)) + ld(3, ref('smallScreenW', 4))))
        good = carplay(sel)
        self.assertTrue(self.run_h('bmwnamed', other_state_1703() + good))
        self.assertFalse(self.run_h('bmwnamed', other_state_1703()))                     # no CarPlay state
        self.assertFalse(self.run_h('bmwnamed', good * 2))                               # two CarPlay states
        self.assertFalse(self.run_h('bmwnamed', bmw_carplay_1703()))                     # 1703's fixed slot
        self.assertFalse(self.run_h('bmwnamed', good.replace(b'screenW\x12', b'screenX\x12')))
        for mode in ('bmw1703', 'mini1703', 'mini006'):
            self.assertIsNone(self.run_h(mode, good), mode)                              # nothing to write there
        self.assertFalse(self.run_h('bmw006', good))
        self.assertFalse(self.run_h('bmwidx', good))                       # string names: hasFullscreenNamed's

    def test_ini_synthetic(self):
        sec = lambda o, w, h, mm: ('Option: %s\n###\n[Screen]\nWidth=%d\nHeight=%d\nPhysicalWidth=%d\nPhysicalHeight=78\n'
                                   'VideoURL=screen:/any?winid=1280&dstx=0&dsty=0&dstw=%d&dsth=%d\n###\n\n' % (o, w, h, mm, w, h))
        tpl = (sec('900_540', 900, 540, 152) + sec('800_480', 800, 480, 131) + sec('750_480', 750, 480, 123) +
               sec('711_480', 711, 480, 127)).encode()
        mini = self.run_h('ini', tpl).decode()
        self.assertEqual(mini, tpl.decode().replace('Width=750\n', 'Width=1184\n').replace('Width=711\n', 'Width=1184\n')
                         .replace('PhysicalWidth=123', 'PhysicalWidth=194').replace('PhysicalWidth=127', 'PhysicalWidth=194')
                         .replace('dstw=750', 'dstw=1180').replace('dstw=711', 'dstw=1180'))
        bmw = self.run_h('inibmw', tpl).decode()
        self.assertEqual(bmw, tpl.decode().replace('Width=900\n', 'Width=1440\n').replace('Width=800\n', 'Width=1280\n')
                         .replace('PhysicalWidth=152', 'PhysicalWidth=242').replace('PhysicalWidth=131', 'PhysicalWidth=208')
                         .replace('dstw=900', 'dstw=1440').replace('dstw=800', 'dstw=1280'))
        for w, want in ((900, (1440, 242)), (800, (1280, 208)), (750, (1184, 194)), (711, (1184, 194))):
            conn = ('[General]\nName=x\n[Screen]\nUUID=1\nWidth=%d\nHeight=480\nPhysicalWidth=100\n'
                    'VideoURL=screen:/any?dstw=%d&dsth=480\n[KnobInput]\nPrimaryInput=YES\n' % (w, w)).encode()
            out = self.run_h('conn', conn).decode()
            dst = 1180 if want[0] == 1184 else want[0]
            self.assertIn('\nWidth=%d\nHeight=480\nPhysicalWidth=%d\n' % want, out)
            self.assertIn('dstw=%d&' % dst, out)
            self.assertEqual(self.last_stdout, 'Width=%d' % want[0])

    def test_conn_by_layout(self):
        """The HMI's layout decides the size: a BMW (common layout, whole screen at x 0) by the screen's height, whichever section
        Connectivity picked; the MINI layout always 1184 / 1180."""
        def conn(w, h):
            return ('[General]\nName=x\n[Screen]\nUUID=1\nWidth=%d\nHeight=%d\nPhysicalWidth=100\n'
                    'VideoURL=screen:/any?dstx=0&dstw=%d&dsth=%d\n[KnobInput]\nPrimaryInput=YES\n' % (w, h, w, h)).encode()
        for w, h, want in ((900, 540, (1440, 242)), (800, 480, (1280, 208)), (750, 480, (1280, 208)),
                           (711, 480, (1280, 208)), (1024, 540, (1440, 242))):
            out = self.run_h('connbmw', conn(w, h)).decode()
            self.assertIn('\nWidth=%d\nHeight=%d\nPhysicalWidth=%d\n' % (want[0], h, want[1]), out)
            self.assertIn('dstx=0&dstw=%d&' % want[0], out)
            self.assertEqual(self.last_stdout, 'Width=%d' % want[0])
        # the display's own width (CID_DISPLAY_RES) wins over the section: an 8.8" coded 900_540 stays 1280, a 6.5" stays 800
        for disp, w, h, want in ((1280, 900, 540, (1280, 208)), (1440, 800, 480, (1440, 242)), (800, 800, 480, (800, 131)),
                                 (1920, 800, 480, (1280, 208))):
            out = self.run_h('connbmw%d' % disp, conn(w, h)).decode()
            self.assertIn('\nWidth=%d\n' % want[0], out)
            self.assertIn('\nPhysicalWidth=%d\n' % want[1], out)
            self.assertIn('dstx=0&dstw=%d&' % want[0], out)
        for w, h in ((900, 540), (800, 480), (750, 480)):
            out = self.run_h('connmini', conn(w, h)).decode()
            self.assertIn('\nWidth=1184\nHeight=%d\nPhysicalWidth=194\n' % h, out)
            self.assertIn('dstw=1180&', out)

    def test_screen_brand(self):
        def brand(w):
            self.run_h('brand', ('[General]\nWidth=5\n[Screen]\r\nUUID=1\r\nWidth=%d\r\nHeight=480\r\n' % w).encode())
            return int(self.last_stdout)
        for w, want in ((900, 1), (800, 1), (1440, 1), (1280, 1), (750, 0), (711, 0), (1184, 0), (1024, -1)):
            self.assertEqual(brand(w), want, w)
        self.run_h('brand', b'[General]\nWidth=800\n')
        self.assertEqual(int(self.last_stdout), -1)                         # no [Screen]

    # ---- real files (CPA_LAYOUTS) -----------------------------------------------------------------------------------------------------
    def find(self, build, tail):
        if not LAYOUTS:
            self.skipTest('CPA_LAYOUTS not set (real layout files)')
        hits = sorted((LAYOUTS / build).rglob('Spec_State_Merged.pbw' if tail.endswith('.pbw') else Path(tail).name))
        hits = [h for h in hits if h.as_posix().endswith(tail)]
        if not hits:
            self.skipTest('%s: no %s under %s' % (build, tail, LAYOUTS))
        return hits[0].read_bytes()

    def check_known(self, mode, src, out):
        want = KNOWN[mode]
        if hashlib.sha256(src).hexdigest() != want[0]:
            return                                                          # another file: only the structural checks
        self.assertEqual(hashlib.sha256(out).hexdigest() if out is not None else None, want[1])

    def test_real_mini006(self):
        src = self.find('006_017_006', 'mini/id5/widget/generated/Spec_State_Merged.pbw')
        out = self.run_h('mini006', src)
        self.assertEqual(len(out), len(src) + 61)
        decodes_fully(self, out)
        self.check_known('mini006', src, out)
        self.assertIsNone(self.run_h('mini006', out))
        self.assertIsNone(self.run_h('bmw1703', src))
        self.assertFalse(self.run_h('bmw006', src))                         # the MINI state overrides the common one

    def test_real_mini1703(self):
        src = self.find('006_006_006', 'mini/id5/widget/generated/Spec_State_Merged.pbw')
        out = self.run_h('mini1703', src)
        self.assertEqual(len(out), len(src) - 9)
        decodes_fully(self, out)
        self.check_known('mini1703', src, out)
        self.assertIsNone(self.run_h('bmw1703', src))                       # MINI's slot is the literal 844

    def test_real_bmw006(self):
        src = self.find('006_017_006', 'ro/common/widget/generated/Spec_State_Merged.pbw')
        self.assertTrue(self.run_h('bmw006', src))
        self.assertTrue(self.run_h('bmwidx', src))
        self.check_known('bmw006', src, None)
        for mode in ('mini006', 'mini1703', 'bmw1703'):
            self.assertIsNone(self.run_h(mode, src), mode)

    def test_real_bmw1607(self):
        if not LAYOUTS:
            self.skipTest('CPA_LAYOUTS not set (real layout files)')
        src = None
        for p in sorted(LAYOUTS.rglob('Spec_State_Merged.pbw')):
            if 'common' in p.as_posix():
                d = p.read_bytes()
                if hashlib.sha256(d).hexdigest() == KNOWN['bmw1607'][0]:
                    src = d
                    break
        if src is None:
            self.skipTest('the 1607 common layout is not under CPA_LAYOUTS')
        out = self.run_h('bmw1607', src)
        self.assertEqual(len(out), len(src) + 1)
        decodes_fully(self, out)
        self.check_known('bmw1607', src, out)
        a, b = parse(src), parse(out)
        changed = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
        self.assertEqual(len(a), len(b) + 1)                                # one byte added (the panel ref -> literal)
        self.assertEqual(len(changed), 1)                                   # only the CarPlay state
        self.assertEqual(b[changed[0]][2][:6], ld(1, vi(1, 21238))[:6])     # header: LT_State_CarPlay (21238)
        st = b[changed[0]][2]
        self.assertIn(vec3(lit(1440), nref(17357), nref(8416, 1)), st)
        self.assertIn(vec3(lit(2000), lit(0), nref(17263)), st)
        self.assertIsNone(self.run_h('bmw1607', out))
        self.assertIsNone(self.run_h('bmw1703', src))

    def test_real_bmw1703(self):
        src = self.find('006_006_006', 'ro/common/widget/generated/Spec_State_Merged.pbw')
        out = self.run_h('bmw1703', src)
        self.assertEqual(len(out), len(src) - 14)
        decodes_fully(self, out)
        self.check_known('bmw1703', src, out)
        a, b = parse(src), parse(out)
        changed = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
        self.assertEqual(len(a), len(b))
        self.assertEqual(len(changed), 1)                                   # only LT_State_CarPlay
        self.assertTrue(b[changed[0]][2].startswith(name('LT_State_CarPlay')))
        st = b[changed[0]][2]
        self.assertIn(vec3(ref('screenW', 4), ref('defaultD', 4), ref('eParam_WidgetHeight', 1)), st)
        self.assertIn(vec3(lit(2000), lit(0), ref('contentPreviewMB', 4)), st)
        self.assertIsNone(self.run_h('bmw1703', out))
        for mode in ('mini006', 'mini1703'):
            self.assertIsNone(self.run_h(mode, src), mode)
        self.assertFalse(self.run_h('bmw006', src))

    def test_real_bmwref(self):
        """<CPA_LAYOUTS>/1703-490-1650HA_Build_79/.../ro/common/widget/generated/Spec_State_Merged.pbw (BMW F22, issue #40)."""
        src = self.find('1703-490-1650HA_Build_79', 'ro/common/widget/generated/Spec_State_Merged.pbw')
        out = self.run_h('bmwref', src)
        self.assertEqual(len(out), len(src) + 2)                            # two 3-byte references -> literals
        decodes_fully(self, out)
        self.check_known('bmwref', src, out)
        a, b = parse(src), parse(out)
        changed = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
        self.assertEqual(len(a), len(b))
        self.assertEqual(len(changed), 1)                                   # only the CarPlay state
        if hashlib.sha256(src).hexdigest() == KNOWN['bmwref'][0]:
            st = b[changed[0]][2]
            self.assertEqual(st[:6], ld(1, vi(1, 26192)))                   # header: the CarPlay state (26192)
            self.assertIn(vec3(lit(1440), nref(21653), nref(4272, 1)), st)
            self.assertIn(vec3(lit(2000), lit(0), nref(21540)), st)
        self.assertIsNone(self.run_h('bmwref', out))
        for mode in ('bmw1703', 'bmw1607', 'mini006', 'mini1703'):
            self.assertIsNone(self.run_h(mode, src), mode)
        self.assertFalse(self.run_h('bmw006', src))
        self.assertFalse(self.run_h('bmwidx', src))

    def test_real_bmw1607(self):
        """<CPA_LAYOUTS>/1607/.../ro/common/widget/generated/Spec_State_Merged.pbw (BMW F20, issue #8): checked in that car."""
        src = self.find('1607', 'ro/common/widget/generated/Spec_State_Merged.pbw')
        out = self.run_h('bmw1607', src)
        self.assertEqual(len(out), len(src) + 1)
        decodes_fully(self, out)
        a, b = parse(src), parse(out)
        self.assertEqual(sum(1 for x, y in zip(a, b) if x != y), 1)
        if hashlib.sha256(src).hexdigest().startswith('ee50dd54'):         # the car's file (202,554 bytes) -> its copy in the car
            self.assertTrue(hashlib.sha256(out).hexdigest().startswith('62ba4c59'))
        self.assertIsNone(self.run_h('bmw1607', out))
        for mode in ('bmw1703', 'mini006', 'mini1703'):
            self.assertIsNone(self.run_h(mode, src), mode)

    def test_real_bmwidx(self):
        """<CPA_LAYOUTS>/<SWFL>/.../ro/common/widget/generated/Spec_State_Merged.pbw (see KNOWN_IDX): keyed on IsCarPlayFullscreen by index, found by shape; every other check refuses them."""
        seen = 0
        for build, want in KNOWN_IDX.items():
            if not LAYOUTS or not (LAYOUTS / build).is_dir():
                continue
            src = self.find(build, 'ro/common/widget/generated/Spec_State_Merged.pbw')
            seen += 1
            self.assertEqual(hashlib.sha256(src).hexdigest(), want, build)
            self.assertTrue(self.run_h('bmwidx', src), build)
            self.assertFalse(self.run_h('bmw006', src), build)
            self.assertFalse(self.run_h('bmwnamed', src), build)
            for mode in ('bmw1703', 'bmw1607', 'bmwref', 'mini006', 'mini1703'):
                self.assertIsNone(self.run_h(mode, src), (build, mode))
        if not seen:
            self.skipTest('CPA_LAYOUTS: none of %s' % ', '.join(KNOWN_IDX))

    def test_wide_copy_rejects_unknown_layouts(self):
        for src in (b'', bytes(229260), bytes(229264), bmw_carplay_ref()):
            self.assertIsNone(self.run_h('wide:ID5_1911-490-1922A Build 22', src))

    def test_real_wide_copy(self):
        # Independently re-encode the two boolean expressions and all containing lengths.
        cases = {
            '006_025_001': ('ID5_1807-490-1809H Build 29', 2246),
            '006_027_001': ('ID5_1811-490-1827D Build 34', 2258),
            '007_001_016': ('ID5_1911-490-1922A Build 22', 2276),
            '007_005_013': ('ID5_1911-490-1922L Build 32', 2276),
            '007_007_008': ('ID5_2003-490-1936A Build 1', 2276),
            '007_030_001': ('ID5_2103-520-2051A Build 37', 2289),
            '007_039_008': ('ID5_2111-540-2142A Build 28', 2289),
            '1903': ('ID5_1903-490-1837J Build 41', 0),
            '007_051_002': ('ID5_2403-525-2403A Build 1', 0),
        }
        yes = ld(2, ld(1, vi(1, 1)))

        def change(data):
            if data == flag:
                return yes
            if flag not in data:
                return data
            return b''.join(ld(f, change(v)) if k == 2 else vi(f, v) if k == 0 else varint(f << 3 | k) + v
                            for f, k, v in parse(data))

        seen = 0
        for build, (version, idx) in cases.items():
            if not LAYOUTS or not (LAYOUTS / build).is_dir():
                continue
            src = self.find(build, 'ro/common/widget/generated/Spec_State_Merged.pbw')
            flag = nref(idx, 0) if idx else ld(1, ld(2, b'IsCarPlayFullscreen')) + ld(2, vi(4, 0))
            mode = 'wide:' + version
            out = self.run_h(mode, src)
            seen += 1
            self.assertEqual(src.count(flag), 2)
            self.assertEqual(out, change(src), (build, len(src)-len(change(src))))
            if build == '007_051_002':
                alt = 'wide:NBTEvo_ID5_2403_Release-ID5_2403-525-2403A-Build-1'
                self.assertEqual(self.run_h(alt, src), out)
                self.assertIsNone(self.run_h(alt + '0', src))
            self.assertEqual([i for i, (a, b) in enumerate(zip(parse(src), parse(out))) if a != b], [38])
            self.assertIsNone(self.run_h(mode, out))
            self.assertIsNone(self.run_h(mode, src[:-1] + bytes([src[-1] ^ 1])))
            self.assertIsNone(self.run_h(mode + '0', src))
            wrong = '007_007_008' if build == '007_005_013' else '007_005_013'
            self.assertIsNone(self.run_h('wide:' + cases[wrong][0], src))
        if not seen:
            self.skipTest('CPA_LAYOUTS: no eligible layout')

    def test_real_dual_template(self):
        src = self.find('007_030_001', 'opt/conn/data/carplay/carplay.ini')
        self.assertFalse(self.run_h('narrowbmw', src))
        self.assertTrue(self.run_h('dualbmw', src))
        self.assertFalse(self.run_h('dualbmw', src[:-1] + bytes([src[-1] ^ 1])))
        wide = self.run_h('inibmw', src)
        self.assertEqual(wide.split(b'Option: 1440_540')[1], src.split(b'Option: 1440_540')[1])

    def test_real_bmw1903(self):
        """<CPA_LAYOUTS>/1903/.../ro/common/widget/generated/Spec_State_Merged.pbw: the common layout of 1903-490 Build 41."""
        src = self.find('1903', 'ro/common/widget/generated/Spec_State_Merged.pbw')
        self.assertTrue(self.run_h('bmwnamed', src))
        self.check_known('bmwnamed', src, None)
        self.assertFalse(self.run_h('bmw006', src))
        self.assertFalse(self.run_h('bmwidx', src))
        for mode in ('bmw1703', 'mini006', 'mini1703'):
            self.assertIsNone(self.run_h(mode, src), mode)

    def test_narrow_template_unknown(self):
        for data in (b'', bytes(4793), b'Option: 800_480\nWidth=800\n', b'Option: 1280_480\nWidth=1280\n'):
            self.assertFalse(self.run_h('narrowbmw', data))

    def test_real_narrow_template(self):
        src = self.find('007_001_016', 'opt/conn/data/carplay/carplay.ini')
        self.assertTrue(self.run_h('narrowbmw', src))
        for data in (src[:-1], src + b'x', src[:-1] + bytes([src[-1] ^ 1]), self.run_h('inibmw', src)):
            self.assertFalse(self.run_h('narrowbmw', data))

    def test_real_carplay_ini(self):
        src = self.find('006_017_006', 'opt/conn/data/carplay/carplay.ini').decode()
        sections = {}
        for mode in ('ini', 'inibmw'):
            out = self.run_h(mode, src.encode()).decode()
            sec, diff = None, []
            for x, y in zip(src.split('\n'), out.split('\n')):
                if x.startswith('Option: '):
                    sec = x[8:]
                if x != y:
                    diff.append((sec, y.split('&dsty')[-1] if y.startswith('VideoURL') else y))
            sections[mode] = diff
        self.assertEqual(sorted({s for s, _ in sections['ini']}), ['711_480', '750_480'])
        self.assertEqual(sorted({s for s, _ in sections['inibmw']}), ['800_480', '900_540'])
        self.assertEqual(len(sections['ini']), 6)
        self.assertEqual(len(sections['inibmw']), 6)
        bmw = self.run_h('inibmw', src.encode()).decode()
        try:
            ref007 = self.find('007_047_001', 'opt/conn/data/carplay/carplay.ini').decode()
        except unittest.SkipTest:
            return
        # the BMW sections are what 007_047_001 has as its own full-width sections (1440_540, 1280_480)
        def screen(text, option):
            body = text.split('Option: ' + option + '\n', 1)[1].split('\nOption: ', 1)[0]
            keep = ('Width=', 'Height=', 'PhysicalWidth=', 'PhysicalHeight=', 'VideoURL=')
            return [l for l in body.split('\n') if l.startswith(keep)]
        self.assertEqual(screen(bmw, '900_540'), screen(ref007, '1440_540'))
        self.assertEqual(screen(bmw, '800_480'), screen(ref007, '1280_480'))


if __name__ == '__main__':
    unittest.main()
