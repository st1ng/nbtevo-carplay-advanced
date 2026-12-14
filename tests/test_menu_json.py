"""tools/menu_json.py: the menu as JSON and back, and the web page."""
import ast
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import menu_json  # noqa: E402


def meaning(xml_text):
    """What the HMI reads from the XML, without the order of actions and models."""
    app = ET.fromstring(xml_text[xml_text.index('<pluginApps'):]).find('pluginApp')
    acts = {(a.tag, a.get('id'), a.get('target')) for a in app.find('actions').iter() if a.get('id')}
    mods = {(m.tag, tuple(sorted(m.attrib.items()))) for m in app.find('models')}
    states = [(s.get('id'), s.get('text'), s.get('textModel'), [(c.tag, sorted(c.attrib.items())) for c in s.find('components')])
              for s in app.find('hmiStates')]
    return (sorted(app.attrib.items()), sorted(app.find('entryButton').attrib.items()), acts, mods,
            [sorted(e.attrib.items()) for e in app.find('events')], states)


def check_menu(xml_text, texts_src):
    """Runs check_menu.py on a copy of the repo with this XML and texts.py; -> (rc, output)."""
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / '.claude/skills/hmi-menu').mkdir(parents=True)
        shutil.copy(ROOT / '.claude/skills/hmi-menu/check_menu.py', d / '.claude/skills/hmi-menu/')
        (d / 'plugin').mkdir()
        (d / 'src').mkdir()
        (d / 'plugin' / 'CarPlayMenu.xml').write_text(xml_text)
        (d / 'src/texts.py').write_text(texts_src)
        shutil.copy(ROOT / 'src/cpm.cpp', d / 'src/')
        p = subprocess.run([sys.executable, str(d / '.claude/skills/hmi-menu/check_menu.py')],
                           capture_output=True, text=True)
        return p.returncode, p.stdout + p.stderr


class RoundTrip(unittest.TestCase):
    def setUp(self):
        self.menu = menu_json.to_json()
        self.texts = menu_json.load_texts()

    def test_xml_back_means_the_same(self):
        xml, texts, _ = menu_json.from_json(self.menu, self.texts)
        self.assertEqual(meaning(xml), meaning(menu_json.XML.read_text()))
        self.assertEqual(texts, self.texts)

    def test_json_is_stable(self):
        xml, _, _ = menu_json.from_json(self.menu, self.texts)
        with tempfile.NamedTemporaryFile('w', suffix='.xml') as f:
            f.write(xml)
            f.flush()
            again = menu_json.to_json(f.name)
        strip = lambda m: json.loads(json.dumps(m, sort_keys=True))
        self.assertEqual(strip(again), strip(self.menu))

    def test_texts_block_keeps_every_text(self):
        src = menu_json.TEXTS.read_text()
        block = menu_json.texts_block(self.menu, self.texts)
        new = menu_json.TEXTS_RE.sub(lambda m: block, src, count=1)
        self.assertEqual(ast.literal_eval(menu_json.TEXTS_RE.search(new).group(1)), self.texts)
        self.assertLess(list(ast.literal_eval(block[len('TEXTS = '):])).index(18),   # "HUD settings" before its rows
                        list(ast.literal_eval(block[len('TEXTS = '):])).index(35))

    def test_notes_from_cpm(self):
        rows = {r.get('label'): r for p in self.menu['pages'] for r in p['rows']}
        self.assertEqual(rows['Full-screen CarPlay']['switch'], 'fullscreen')
        self.assertEqual(rows['Low']['value'], '100')
        self.assertNotIn('hud', rows['Full-screen CarPlay'])            # 1.6.0: one menu, rows hidden at run time

    def test_written_back_passes_check_menu(self):
        xml, _, _ = menu_json.from_json(self.menu, self.texts)
        rc, out = check_menu(xml, menu_json.TEXTS.read_text())
        self.assertEqual(rc, 0, out)


class NewRows(unittest.TestCase):
    def test_new_checkbox_and_new_page_get_free_ids(self):
        menu = menu_json.to_json()
        texts = menu_json.load_texts()
        top = menu['pages'][0]
        top['rows'].append({'type': 'checkbox', 'label': 'Brand new option'})
        top['rows'].append({'type': 'button', 'label': 'Brand new page', 'target': -1})
        menu['pages'].append({'id': -1, 'title': 'Brand new page', 'rows': [{'type': 'radiobutton', 'label': 'Automatic'}]})
        xml, new_texts, filled = menu_json.from_json(menu, texts)
        ids = [int(e.get('id')) for e in ET.fromstring(xml[xml.index('<pluginApps'):]).iter() if e.get('id') and e.tag != 'property']
        self.assertEqual(len(ids), len(set(ids)))          # every element's id once in the whole app
        free = max(i for i in menu_json.Ids(menu_json.to_json()).used) + 1
        new_page = next(p for p in filled['pages'] if p['title'] == 'Brand new page')   # (description pages come after it)
        self.assertGreaterEqual(new_page['id'], free)
        self.assertEqual(filled['pages'][0]['rows'][-1]['target'], new_page['id'])
        self.assertEqual(new_page['textModel'], filled['pages'][0]['rows'][-1]['model'])
        self.assertEqual(new_texts[filled['pages'][0]['rows'][-2]['textId']], 'Brand new option')
        self.assertEqual(new_page['rows'][0]['textId'], 27)      # 'Automatic' already has a text: shared
        self.assertEqual(new_texts[new_page['textId']], 'Brand new page')
        # the XML half is right; check_menu then names the missing cpm.cpp handlers, and only those
        block = menu_json.texts_block(filled, new_texts)
        src = menu_json.TEXTS_RE.sub(lambda m: block, menu_json.TEXTS.read_text(), count=1)
        rc, out = check_menu(xml, src)
        self.assertEqual(rc, 1)
        problems = [ln for ln in out.splitlines() if 'no handler' in ln or 'not set' in ln or 'never' in ln]
        self.assertTrue(problems, out)

    def test_one_text_id_two_labels_is_refused(self):
        menu = menu_json.to_json()
        boxes = [r for p in menu['pages'] for r in p['rows'] if r['type'] == 'checkbox']
        boxes[0]['textId'] = boxes[1]['textId']
        with self.assertRaises(SystemExit):
            menu_json.from_json(menu, menu_json.load_texts())


FEATURES = """<?xml version="1.0" encoding="UTF-8"?>
<pluginApps>
  <pluginApp applicationType="Custom" insertStateID="20" insertAfterFocusID="8195" text="X" textModel="10">
    <entryButton action="2" id="1" model="10" imageModel="153" previewModel="30" text="X"><properties><property id="55" value="uuid-1"/></properties></entryButton>
    <actions>
      <combinedAction id="2"><actions><raAction id="3"/><hmiAction id="4" target="20"/></actions></combinedAction>
      <raAction id="5"/>
      <hmiAction id="6" target="40"/>
      <raAction id="7"/>
      <raAction id="8"/>
    </actions>
    <models>
      <imageIdModel id="153" imageId="56001"/>
      <textIdModel id="10" textId="1"><synonyms/></textIdModel>
      <textIdModel id="11" textId="2"><synonyms/></textIdModel>
      <raBoolModel id="12"/>
      <textIdModel id="13" textId="18"><synonyms/></textIdModel>
      <textIdModel id="14" textId="19"><synonyms/></textIdModel>
      <raPreviewModel id="30" modelType="StatePreview" previewState="50"/>
      <raPreviewModel id="31" modelType="StatePreview" previewState="50"/>
      <imageIdModel id="32" imageId="56002"/>
      <raDataModel id="33" modelType="Richtext"/>
      <raBoolModel id="35"/>
      <raPreviewModel id="34" modelType="StatePreview" previewState="60"/>
      <textIdModel id="61" textId="20"><synonyms/></textIdModel>
    </models>
    <events/>
    <hmiStates>
      <hmiState id="20" text="X" textModel="10">
        <components>
          <checkbox action="5" id="21" model="12" previewModel="31" text="" textModel="11"/>
          <separator id="22"/>
          <button action="6" id="23" model="13" imageModel="153" selectAction="7" text=""/>
          <label id="24" model="14" text=""><properties><property id="2" value="false"/></properties></label>
          <label id="25" model="33" text=""/>
          <checkbox action="8" id="26" model="35" previewModel="34" text="" textModel="11"/>
        </components>
      </hmiState>
      <hmiState id="40" parentId="20" text="HUD settings" textModel="13">
        <properties><property id="24" value="3"/></properties>
        <layoutGroups><layoutGroup name="List" width="700"/></layoutGroups>
        <components>
          <separator id="41"/>
        </components>
      </hmiState>
      <hmiState id="50" text="Preview" textModel="10">
        <components>
          <image id="51" model="32"><properties><property id="9" value="549"/><property id="10" value="484"/></properties></image>
        </components>
      </hmiState>
      <hmiState id="60" text="Full-screen CarPlay" textModel="11">
        <components>
          <label id="62" model="61" text=""><properties><property id="2" value="false"/></properties></label>
        </components>
      </hmiState>
    </hmiStates>
  </pluginApp>
</pluginApps>
"""


def meaning_full(xml_text):
    """meaning() plus the properties, layout groups and every attribute of every component."""
    root = ET.fromstring(xml_text[xml_text.index('<pluginApps'):])
    return sorted(ET.tostring(e, encoding='unicode').replace(' ', '') for e in root.find('pluginApp/hmiStates')), meaning(xml_text)


class Features(unittest.TestCase):
    def test_previews_icons_separators_labels_properties_round_trip(self):
        with tempfile.NamedTemporaryFile('w', suffix='.xml') as f:
            f.write(FEATURES)
            f.flush()
            menu = menu_json.to_json(f.name)
        rows = menu['pages'][0]['rows']
        self.assertEqual([r['type'] for r in rows], ['checkbox', 'separator', 'button', 'label', 'label', 'checkbox'])
        self.assertEqual(rows[5]['description'], 'Blink near the turn')      # page 60 + model 34 folded into the row
        self.assertNotIn(60, [p['id'] for p in menu['pages']])
        self.assertNotIn('previewModel', rows[5])
        self.assertEqual(rows[0]['previewModel'], 31)
        self.assertEqual((rows[2]['icon'], rows[2]['iconModel'], rows[2]['selectAction']), (56001, 153, 7))   # row icon
        self.assertEqual(rows[3]['label'], 'Fill toward the turn')
        self.assertNotIn('label', rows[4])                      # raDataModel: text set by the plugin at runtime
        self.assertEqual(menu['entry']['previewModel'], 30)
        self.assertEqual(menu['pages'][1]['layoutGroups'], [{'name': 'List', 'width': '700'}])
        xml, _, _ = menu_json.from_json(menu, menu_json.load_texts())
        a, b = meaning_full(xml), meaning_full(FEATURES)
        self.assertEqual(a[1][2], b[1][2])                       # actions (the selectAction's raAction 7 too)
        self.assertEqual(a[1][3], b[1][3])                       # models (previews, image, raDataModel)
        self.assertEqual(a[0], b[0])                             # pages, components, properties, layout groups
        self.assertIn('previewModel="30"', xml)
        self.assertIn('<property id="55" value="uuid-1"/>', xml)

    def test_a_new_description_becomes_a_preview_page(self):
        menu = menu_json.to_json()
        row = menu['pages'][0]['rows'][0]
        row['description'] = 'Uses the whole screen for CarPlay.'
        xml, texts, filled = menu_json.from_json(menu, menu_json.load_texts())
        pm = filled['pages'][0]['rows'][0]['previewModel']
        model = next(m for m in filled['otherModels'] if int(m['id']) == pm)
        page = next(p for p in filled['pages'] if p['id'] == int(model['previewState']))
        self.assertEqual(page['rows'][0]['type'], 'label')
        self.assertEqual(texts[page['rows'][0]['textId']], 'Uses the whole screen for CarPlay.')
        self.assertIn('previewModel="%d"' % pm, xml)
        with tempfile.TemporaryDirectory() as d:                          # and it reads back as the same description
            Path(d, 'm.xml').write_text(xml)
            Path(d, 't.py').write_text(menu_json.texts_block(filled, texts) + '\n')
            back = menu_json.to_json(Path(d, 'm.xml'), Path(d, 't.py'))
        self.assertEqual(back['pages'][0]['rows'][0]['description'], 'Uses the whole screen for CarPlay.')
        self.assertEqual(len(back['pages']), len(menu['pages']))


class PicturesIcons(unittest.TestCase):
    """2026-12-10: "picture" under a description, button "icon"."""

    def test_picture_and_icon_round_trip(self):
        menu = menu_json.to_json()
        rows = [r for p in menu['pages'] for r in p['rows']]
        row = next(r for r in rows if r['type'] == 'checkbox' and r.get('picture'))
        self.assertTrue(row['description'])
        button = next(r for r in rows if r['type'] == 'button' and r.get('icon'))
        xml, texts, filled = menu_json.from_json(menu, menu_json.load_texts())
        app = ET.fromstring(xml[xml.index('<pluginApps'):]).find('pluginApp')
        comp = app.find(".//*[@id='%d']" % row['id'])
        pm = app.find("models/raPreviewModel[@id='%s']" % comp.get('previewModel'))
        page = app.find("hmiStates/hmiState[@id='%s']" % pm.get('previewState'))
        kinds = [c.tag for c in page.find('components')]
        self.assertEqual(kinds, ['label', 'image'])                    # the text on top, the picture under it
        image = page.find('components/image')
        self.assertEqual(app.find("models/imageIdModel[@id='%s']" % image.get('model')).get('imageId'), str(row['picture']))
        self.assertEqual(menu_json.props_of(image), menu_json.PICTURE_PROPS)
        self.assertEqual(menu_json.props_of(page.find('components/label')), menu_json.PICTURE_TEXT_PROPS)
        bcomp = app.find(".//button[@id='%d']" % button['id'])
        self.assertEqual(app.find("models/imageIdModel[@id='%s']" % bcomp.get('imageModel')).get('imageId'), str(button['icon']))
        with tempfile.TemporaryDirectory() as d:
            Path(d, 'm.xml').write_text(xml)
            Path(d, 't.py').write_text(menu_json.texts_block(filled, texts) + '\n')
            back = menu_json.to_json(Path(d, 'm.xml'), Path(d, 't.py'))
        brow = next(r for r in (r for p in back['pages'] for r in p['rows']) if r.get('id') == row['id'])
        self.assertEqual((brow['picture'], brow['description']), (row['picture'], row['description']))

    def test_new_picture_and_icon_get_ids(self):
        menu = menu_json.to_json()
        top = menu['pages'][0]['rows']
        top.append({'type': 'checkbox', 'label': 'Picture row', 'description': 'Text.', 'picture': 56101})
        top.append({'type': 'button', 'label': 'Icon row', 'command': True, 'icon': 56002})
        xml, _, filled = menu_json.from_json(menu, menu_json.load_texts())
        ids = [int(e.get('id')) for e in ET.fromstring(xml[xml.index('<pluginApps'):]).iter() if e.get('id') and e.tag != 'property']
        self.assertEqual(len(ids), len(set(ids)))
        self.assertIsNotNone(filled['pages'][0]['rows'][-1]['iconModel'])

    def test_every_picture_and_icon_is_in_images(self):
        src = menu_json.TEXTS.read_text()
        images = ast.literal_eval(__import__('re').search(r'IMAGES = (\{[^}]*\})', src).group(1))
        menu = menu_json.to_json()
        used = {r[k] for p in menu['pages'] for r in p['rows'] for k in ('picture', 'icon') if r.get(k)}
        self.assertTrue(used)
        for i in used:
            self.assertIn(i, images)
            self.assertTrue((ROOT / 'src' / images[i]).exists(), images[i])


class Page(unittest.TestCase):
    def test_html_embeds_the_menu(self):
        html = menu_json.page_html(menu_json.to_json())
        self.assertNotIn('/*MENU_JSON*/null', html)
        start = html.index('const MENU = ') + len('const MENU = ')
        data = json.JSONDecoder().raw_decode(html[start:])[0]
        self.assertEqual(data['root'], 20)


if __name__ == '__main__':
    unittest.main()
