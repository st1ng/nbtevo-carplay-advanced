"""The menu's translations (src/menu_texts/, 2026-12-11): complete, made from the current English, short enough to show."""
import json, sys, unittest, zipfile, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'src'))
sys.path.insert(0, str(ROOT / 'tools'))
import texts      # noqa: E402
import menu_json  # noqa: E402

DIR = ROOT / 'src' / 'menu_texts'
FILES = sorted(set(texts.FILE_OF.values()))
WIDE = ('zh_hans', 'zh_hant')  # wide glyphs: about half as many fit


def load(name):
    return {int(k): v for k, v in json.loads((DIR / (name + '.json')).read_text(encoding='utf-8')).items()}


def kinds():
    """textId -> 'label' / 'description' / 'picture' (a description over a picture: two short lines)."""
    menu = menu_json.to_json()
    out = {}

    def walk(o):
        if isinstance(o, dict):
            d = o.get('descriptionIds') or {}
            if 'textId' in d:
                out[int(d['textId'])] = 'picture' if o.get('picture') else 'description'
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)
    walk(menu)
    return {k: out.get(k, 'label') for k in texts.TEXTS}


class MenuTexts(unittest.TestCase):
    def test_english_is_ascii(self):
        for k, v in texts.TEXTS.items():
            self.assertTrue(v.isascii(), (k, v))

    def test_translated_from_the_current_english(self):
        src = {int(k): v for k, v in json.loads((DIR / 'source.json').read_text(encoding='utf-8')).items()}
        changed = sorted(k for k in texts.TEXTS if src.get(k) != texts.TEXTS[k])
        self.assertEqual(changed, [], 'English changed or added since the translation: translate these ids again in every file of '
                                      'src/menu_texts/, then copy the English into source.json')

    def test_every_language_has_every_text(self):
        for name in FILES:
            t = load(name)
            self.assertEqual(sorted(set(t) - {100000}), sorted(texts.TEXTS), name)
            for k, v in t.items():
                self.assertTrue(v.strip() and '\n' not in v and v == v.strip(), (name, k, v))

    def test_short_enough(self):
        kind = kinds()
        for name in FILES:
            wide = name in WIDE
            limit = {'label': 15 if wide else 30, 'picture': 30 if wide else 65, 'description': 85 if wide else 175}
            for k, v in load(name).items():
                if k in kind:
                    self.assertLessEqual(len(v), limit[kind[k]], (name, k, kind[k], v))

    def test_kept_names(self):
        for name in FILES:
            t = load(name)
            for k, en in texts.TEXTS.items():
                for word in ('CarPlay', 'iPhone', 'HUD', 'MOST', '6WA', '6WB', 'clusterhud'):
                    if word in en:
                        self.assertIn(word, t[k], (name, k, word))

    def test_zip_has_every_language(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d, 't.zip')
            texts.main(str(out))
            with zipfile.ZipFile(out) as z:
                self.assertEqual(sorted(z.namelist()), sorted('%s.txt' % lang for lang in texts.LANGS))
                de = z.read('de.txt').decode('utf-8')
                self.assertIn('1=%s\n' % load('de')[1], de)
                self.assertIn('100000=Deutsch\n', de)
                self.assertIn('1=%s\n' % texts.TEXTS[1], z.read('en-UK.txt').decode('utf-8'))


if __name__ == '__main__':
    unittest.main()
