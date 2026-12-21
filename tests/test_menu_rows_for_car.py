"""1.6.0: one menu for both installs. cpm.cpp's rowsForCar hides (RHMI property 3, VISIBLE) the rows a car cannot use, instead of the
HUD-only install's own cut-down XML: the ids it names must be those rows, and no page may be left with a separator first, last or
twice in a row (the HMI does not merge them, IDEmu 2026-12-11)."""
import re
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = (ROOT / 'src' / 'cpm.cpp').read_text()


def ids(name):
    return [int(x) for x in re.search(r'%s\[\] = \{([^}]*)\}' % name, CPP).group(1).split(',')]


def pages():
    t = (ROOT / 'plugin' / 'CarPlayMenu.xml').read_text()
    app = ET.fromstring(t[t.index('<pluginApps'):]).find('pluginApp')
    return {int(s.get('id')): [(c.tag, int(c.get('id')), c.get('action')) for c in s.find('components')]
            for s in app.find('hmiStates')}


def visible(rows, hidden):
    return [r for r in rows if r[1] not in hidden]


class RowsForCar(unittest.TestCase):
    def setUp(self):
        self.p = pages()
        self.fs, self.patch, self.pad, self.ctl = ids('kRowsFs'), ids('kRowsPatch'), ids('kRowsPad'), ids('kRowsCtl')

    def test_the_ids_are_those_rows(self):
        root = {i: (t, a) for t, i, a in self.p[20]}
        self.assertEqual(root[self.fs[0]], ('checkbox', '5'))              # Full-screen CarPlay
        self.assertEqual(root[self.fs[1]][0], 'separator')                 # ... and the separator under it
        self.assertEqual(root[self.ctl[0]], ('button', '40'))              # iDrive controller >
        acts = {i: a for s in self.p.values() for t, i, a in s}
        self.assertEqual([acts[i] for i in self.patch], ['6', '46', '30', '258'])  # tilts, tap, two, pinch (knob zoom rows out 2026-12-11)
        self.assertEqual([acts[i] for i in self.pad], ['43'])              # Touchpad >
        self.assertEqual({i for t, i, a in self.p[41]}, set(self.patch[:1] + self.pad))  # the controller page: nothing else

    def no_bad_separators(self, hidden):
        for sid, rows in self.p.items():
            v = [t for t, i, a in visible(rows, hidden) if t in ('checkbox', 'radiobutton', 'button', 'separator')]
            if not v:
                continue
            self.assertNotEqual(v[0], 'separator', (sid, hidden))
            self.assertNotEqual(v[-1], 'separator', (sid, hidden))
            self.assertFalse(any(a == b == 'separator' for a, b in zip(v, v[1:])), (sid, hidden))

    def test_every_case_leaves_clean_pages(self):
        # (patch, pad, fs) as rowsForCar computes them: known build, known build without the layout, unknown build or HUD-only
        # without iDrive 6, HUD-only on iDrive 6
        for patch, pad, fs in ((1, 1, 1), (1, 1, 0), (0, 0, 0), (0, 0, 1), (0, 1, 0), (0, 1, 1)):
            hidden = set()
            hidden |= set() if fs else set(self.fs)
            hidden |= set() if patch else set(self.patch)
            hidden |= set() if pad else set(self.pad)
            hidden |= set() if (patch or pad) else set(self.ctl)
            self.no_bad_separators(hidden)

    def test_called_at_init(self):
        init = CPP[CPP.index('bool appOnInit('):]
        self.assertIn('rowsForCar();', init[:init.index('\n}\n')])
        self.assertIn('setProperty(ids[j], 3,', CPP)                       # VISIBLE
        self.assertNotIn('CPM_HUD_ONLY', CPP.replace('CPM_HUD_ONLY, and a cut-down XML', ''))


if __name__ == '__main__':
    unittest.main()
