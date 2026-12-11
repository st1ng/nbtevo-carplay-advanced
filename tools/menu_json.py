#!/usr/bin/env python3
"""The CarPlay Advanced Settings menu as one JSON file, and back; and a web page that shows and edits that JSON.

    python3 tools/menu_json.py to-json [-o menu.json]            # plugin/CarPlayMenu.xml + src/texts.py (+ cpm.cpp) -> JSON
    python3 tools/menu_json.py from-json menu.json [--xml OUT] [--texts]   # JSON -> CarPlayMenu.xml (and the TEXTS block of texts.py)
    python3 tools/menu_json.py html [menu.json] [-o menu.html]   # the page: iDrive-style preview, tree with ids, editor, JSON download

The JSON holds what a menu author thinks in: pages, and in each page its rows in display order, every row with its label. Ids are
kept, so a round trip changes nothing that matters (the XML comes back in a canonical order: actions and models in menu order, the
tree in the header comment drawn from the pages). A row or page without ids (one added in the page's editor, or by hand) gets the
first free ids when the XML is written; a row without textId gets the next free text id. Two rows may share a textId only with the
same label.

Rows:
  {"type": "checkbox",    "label": ..., "id", "action", "model", "textModel", "textId"}   raAction + raBoolModel + textIdModel
  {"type": "radiobutton", ...same...}
  {"type": "button", "label": ..., "target": <page id>, "id", "action", "model", "textId"}  a submenu (hmiAction)
  {"type": "button", "label": ..., "command": true, "id", "action", "model", "textId"}      a command (raAction, e.g. Restart)
  any row may have "description" (the text on the right while it has the focus), "picture" (an imageId drawn under that text),
  and a button "icon" (an imageId: the row icon, 63 x 54).
Read-only notes the converter adds and ignores on the way back: "switch" (the switch file of a checkbox, from g_options in cpm.cpp),
"value" (a radio button's value from cpm.cpp's tables). One menu serves both installs (1.6.0): the rows a car cannot use are hidden
at run time by cpm.cpp (rowsForCar), not cut from the XML.
The behaviour half (handlers in cpm.cpp) is not written: check_menu.py says what a new row still needs there.
"""
import argparse
import ast
import base64
import importlib.util
import json
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
XML = ROOT / 'plugin' / 'CarPlayMenu.xml'
TEXTS = ROOT / 'src' / 'texts.py'
CPP = ROOT / 'src' / 'cpm.cpp'
PAGE = Path(__file__).resolve().parent / 'menu_page.html'
TEXTS_RE = re.compile(r'TEXTS = (\{.*?\n\})', re.S)


def load_texts(path=TEXTS):
    return ast.literal_eval(TEXTS_RE.search(Path(path).read_text()).group(1))


def cpp_notes(path=CPP):
    """action -> switch file (checkboxes) and action -> value (radio tables: kSens, kColours, kCars, kMap...)."""
    if not Path(path).exists():
        return {}, {}
    cpp = Path(path).read_text()
    switches = {int(a): f for f, a in re.findall(r'\{ "(\w+)", (\d+), \d+, "[^"]*", false \}', cpp)}
    values = {int(a): v for a, v in re.findall(r'\{ (\d+), \d+, "?([\w.]+)"?, "[^"]*"', cpp)}
    return switches, values


def xml_comment(path):
    m = re.search(r'<!--(.*?)-->', Path(path).read_text(), re.S)
    if not m:
        return ''
    # the part before the drawn tree (lines "   <id> Title: rows")
    lines = m.group(1).strip('\n').split('\n')
    keep = []
    for ln in lines:
        if re.match(r'\s+\d+ ', ln):
            break
        keep.append(ln.strip())
    return ' '.join(keep).strip()


def to_json(xml=XML, texts=TEXTS, cpp=CPP):
    app = ET.parse(xml).getroot().find('pluginApp')
    T = load_texts(texts)
    switches, values = cpp_notes(cpp)
    models = {int(m.get('id')): m for m in app.find('models')}
    actions = {int(a.get('id')): a for a in app.find('actions').iter() if a.get('id')}

    def text_of(model_id):
        tid = int(models[model_id].get('textId'))
        return tid, T.get(tid, '')

    entry = app.find('entryButton')
    comb = actions[int(entry.get('action'))]
    ra = comb.find('actions/raAction')
    hm = comb.find('actions/hmiAction')
    img = models.get(int(entry.get('imageModel'))) if entry.get('imageModel') else None
    out = {
        'comment': xml_comment(xml),
        'app': {k: (int(v) if v.isdigit() else v) for k, v in app.attrib.items() if k not in ('text', 'textModel')},
        'entry': {'id': int(entry.get('id')), 'action': int(entry.get('action')), 'raAction': int(ra.get('id')),
                  'hmiAction': int(hm.get('id')), 'model': int(entry.get('model')),
                  'textId': text_of(int(entry.get('model')))[0], 'label': text_of(int(entry.get('model')))[1]},
        'root': int(hm.get('target')),
        'pages': [],
        'events': [dict({'tag': e.tag}, **{k: int(v) for k, v in e.attrib.items()}) for e in app.find('events')],
        'otherModels': [],
    }
    if img is not None:
        out['entry'].update(imageModel=int(img.get('id')), imageId=int(img.get('imageId')))
    if entry.get('previewModel'):
        out['entry']['previewModel'] = int(entry.get('previewModel'))
    if props_of(entry):
        out['entry']['properties'] = props_of(entry)
    used_models = {int(entry.get('model'))} | ({int(img.get('id'))} if img is not None else set())
    for st in app.find('hmiStates'):
        sid = int(st.get('id'))
        tid, title = text_of(int(st.get('textModel')))
        page = {'id': sid, 'title': title, 'textModel': int(st.get('textModel')), 'textId': tid, 'rows': []}
        if st.get('text') != title:
            page['xmlText'] = st.get('text')
        used_models.add(int(st.get('textModel')))
        if st.get('parentId'):
            page['parentId'] = int(st.get('parentId'))
        if props_of(st):
            page['properties'] = props_of(st)
        if st.find('layoutGroups') is not None:
            page['layoutGroups'] = [dict(g.attrib) for g in st.find('layoutGroups')]
        for c in st.find('components'):
            if c.tag not in ('checkbox', 'radiobutton', 'button'):
                row = {'type': c.tag, 'id': int(c.get('id'))}
                if c.tag in ('label', 'image') and c.get('model'):
                    row['model'] = int(c.get('model'))
                    m = models.get(row['model'])
                    if c.tag == 'label' and m is not None and m.tag == 'textIdModel':
                        row['textId'], row['label'] = text_of(row['model'])
                        used_models.add(row['model'])
                elif c.tag != 'separator':
                    row = {'type': 'raw', 'xml': ET.tostring(c, encoding='unicode').strip()}
                if row['type'] != 'raw':
                    row.update({k: int(c.get(k)) for k in EXTRA if c.get(k)})
                    if props_of(c):
                        row['properties'] = props_of(c)
                page['rows'].append({k: row[k] for k in ('type', *[k for k in row if k != 'type'])})
                continue
            act = actions[int(c.get('action'))]
            row = {'type': c.tag, 'id': int(c.get('id')), 'action': int(c.get('action')), 'model': int(c.get('model'))}
            row.update({k: int(c.get(k)) for k in EXTRA if c.get(k)})
            if props_of(c):
                row['properties'] = props_of(c)
            icon = models.get(row.get('imageModel'))
            if icon is not None and icon.tag == 'imageIdModel':
                row['icon'], row['iconModel'] = int(icon.get('imageId')), row.pop('imageModel')
                used_models.add(row['iconModel'])
            if c.tag == 'button':
                row['textId'], row['label'] = text_of(row['model'])
                if act.tag == 'hmiAction':
                    row['target'] = int(act.get('target'))
                else:
                    row['command'] = True
            else:
                row['textModel'] = int(c.get('textModel'))
                row['textId'], row['label'] = text_of(row['textModel'])
                used_models.add(row['textModel'])
            used_models.add(row['model'])
            if c.tag == 'checkbox' and row['action'] in switches:
                row['switch'] = switches[row['action']]
            if c.tag == 'radiobutton' and row['action'] in values:
                row['value'] = values[row['action']]
            # key order for reading: type, label first
            page['rows'].append({k: row[k] for k in ('type', 'label', *[k for k in row if k not in ('type', 'label')])})
        out['pages'].append(page)
    used_actions = {int(a.get('id')) for a in comb.iter() if a.get('id')}
    used_actions |= {r['action'] for p in out['pages'] for r in p['rows'] if r.get('action') is not None}
    out['otherActions'] = [ET.tostring(a, encoding='unicode').strip() for a in app.find('actions')
                           if int(a.get('id')) not in used_actions]   # e.g. a selectAction's raAction
    for mid, m in models.items():
        if mid not in used_models:
            out['otherModels'].append(dict({'tag': m.tag}, **m.attrib))
    collapse_descriptions(out)
    return out


# The description label: not selectable, 560 x 620 at 0,0. Without a size and a position the HMI draws one line and cuts it; with
# them the text wraps, in the small preview on the right and on the full page that tilting the controller right opens (IDEmu,
# MINI 1703, 2026-12-10). On the full page the size is in pixels; the preview draws the same page smaller.
DESCRIPTION_PROPS = {'2': 'false', '9': '560', '10': '620', '20': '0', '21': '0'}
# With a picture ("picture" on the row: an imageId of CarPlayMenu_ALL_Images.zip) the text keeps two lines at the top (about 30
# characters a line in the preview: keep it under about 65) and the picture goes under it. The HMI fits a picture into its box keeping the aspect, the preview
# draws the page at about 0.6 and from its left edge, and the full page draws it 1:1 from y 58 of the 480 lines of the MINI's screen:
# a 549 x 484 picture runs off the bottom there, so the pictures are 549 x 272 (IDEmu, MINI 1703, 2026-12-10).
# 2026-12-11: a 100 high text box showed only the first line in the preview (about 49 page pixels a line), 160 two; words wrap whole,
# so a 63 character text can need three lines, and translations are longer: 210 for three, the picture box under it 190 high (the
# picture shrinks to fit; on the full page 58 + 410 < 480).
PICTURE_TEXT_PROPS = {'2': 'false', '9': '560', '10': '210', '20': '0', '21': '0'}
PICTURE_PROPS = {'9': '549', '10': '190', '20': '0', '21': '220'}


def collapse_descriptions(menu):
    """A row whose previewModel shows a page holding only one text label (the HMI draws it on the right while the row has the
    focus) becomes row["description"] = that text; the page and the raPreviewModel go into row["descriptionIds"]."""
    pages = {p['id']: p for p in menu['pages']}
    models = {int(m['id']): m for m in menu['otherModels']}
    opened = {r.get('target') for p in menu['pages'] for r in p['rows']} | {menu['root']}
    users = {}
    for p in menu['pages']:
        for r in p['rows']:
            if r.get('previewModel') is not None:
                users.setdefault(r['previewModel'], []).append(r)
    if menu['entry'].get('previewModel') is not None:
        users.setdefault(menu['entry']['previewModel'], []).append(menu['entry'])
    gone_pages, gone_models = set(), set()
    for pm, rows in users.items():
        m = models.get(pm)
        if len(rows) != 1 or m is None or m.get('tag') != 'raPreviewModel' or m.get('modelType') != 'StatePreview' or rows[0] is menu['entry']:
            continue
        st = pages.get(int(m.get('previewState', 0)))
        if st is None or st['id'] in opened or len(st['rows']) not in (1, 2) or st.get('properties') or st.get('layoutGroups'):
            continue
        lab = st['rows'][0]
        if lab['type'] != 'label' or 'label' not in lab or set(lab.get('properties', {})) - set(DESCRIPTION_PROPS):
            continue
        pic = st['rows'][1] if len(st['rows']) == 2 else None
        pic_model = models.get(pic.get('model')) if pic is not None and pic['type'] == 'image' else None
        if pic is not None and (pic_model is None or pic_model.get('tag') != 'imageIdModel'
                                or set(pic) - {'type', 'id', 'model', 'properties'}):
            continue
        if any(int(o.get('previewState', 0)) == st['id'] for k, o in models.items() if k != pm):
            continue
        r = rows[0]
        r['description'] = lab['label']
        r['descriptionIds'] = {'previewModel': pm, 'page': st['id'], 'title': st['title'], 'titleModel': st['textModel'],
                               'titleTextId': st['textId'], 'label': lab['id'], 'labelModel': lab['model'], 'textId': lab['textId'],
                               'labelProperties': lab.get('properties', {})}
        if pic is not None:
            r['picture'] = int(pic_model['imageId'])
            r['descriptionIds'].update(image=pic['id'], imageModel=pic['model'], imageProperties=pic.get('properties', {}))
            gone_models.add(pic['model'])
        del r['previewModel']
        gone_pages.add(st['id'])
        gone_models.add(pm)
    menu['pages'] = [p for p in menu['pages'] if p['id'] not in gone_pages]
    menu['otherModels'] = [m for m in menu['otherModels'] if int(m['id']) not in gone_models]


def expand_descriptions(menu, ids):
    """The other way: every row with "description" gets its preview page (one label, not selectable) and raPreviewModel."""
    for p in list(menu['pages']):
        for r in p['rows']:
            if 'description' not in r:
                continue
            d = r.pop('descriptionIds', None) or {}
            text = r.pop('description')
            picture = r.pop('picture', None)
            if not text:
                continue
            # the size and place are this tool's (a page it wrote has all five properties: it gets today's values); a page made by
            # hand with fewer keeps its own
            props = PICTURE_TEXT_PROPS if picture else DESCRIPTION_PROPS
            old = d.get('labelProperties') or {}
            if old and set(old) != set(DESCRIPTION_PROPS) and bool(d.get('image')) == bool(picture):
                props = old
            title = d.get('title', r.get('label', 'Description'))
            if d.get('titleTextId') is not None and d.get('titleTextId') == r.get('textId'):
                title = r.get('label', title)          # the row's own text: a renamed row renames its description's title
            page = {'id': d.get('page') or ids.new(), 'title': title,
                    'textModel': d.get('titleModel'), 'textId': d.get('titleTextId'),
                    'rows': [{'type': 'label', 'label': text, 'id': d.get('label'), 'model': d.get('labelModel'),
                              'textId': d.get('textId'), 'properties': dict(props)}]}
            if picture:
                im = d.get('imageModel') or ids.new()
                page['rows'].append({'type': 'image', 'id': d.get('image') or ids.new(), 'model': im,
                                     'properties': dict(PICTURE_PROPS)})
                menu['otherModels'].append({'tag': 'imageIdModel', 'id': str(im), 'imageId': str(picture)})
            if page['textId'] is None and r.get('textId') is not None and page['title'] == r.get('label'):
                page['textId'] = r['textId']
            menu['pages'].append(page)
            pm = d.get('previewModel') or ids.new()
            menu['otherModels'].append({'tag': 'raPreviewModel', 'id': str(pm), 'modelType': 'StatePreview', 'previewState': str(page['id'])})
            r['previewModel'] = pm


EXTRA = ('previewModel', 'imageModel', 'tooltipModel', 'selectAction')   # optional row attributes (model / action ids), kept as they are


def props_of(el):
    """<properties><property id= value=/></properties> -> {"id": "value"} (ids as strings: JSON keys)."""
    return {p.get('id'): p.get('value') for p in el.findall('properties/property')}


def comp(tag, attrs, r):
    if r.get('properties'):
        return '          <%s %s>%s</%s>' % (tag, attrs, props_xml(r['properties']), tag)
    return '          <%s %s/>' % (tag, attrs)


def props_xml(props):
    return '<properties>%s</properties>' % ''.join('<property id="%s" value="%s"/>' % (k, esc(str(v))) for k, v in props.items())


class Ids:
    def __init__(self, menu):
        self.used = set()
        e = menu['entry']
        self.used |= {e.get(k) for k in ('id', 'action', 'raAction', 'hmiAction', 'model', 'imageModel')}
        for p in menu['pages']:
            self.used |= {p.get('id'), p.get('textModel')}
            for r in p['rows']:
                self.used |= {r.get(k) for k in ('id', 'action', 'model', 'textModel', 'iconModel') + EXTRA}
                d = r.get('descriptionIds') or {}
                self.used |= {d.get(k) for k in ('previewModel', 'page', 'titleModel', 'label', 'labelModel', 'image', 'imageModel')}
        for e in menu.get('events', []):
            self.used.add(e.get('id'))
        for m in menu.get('otherModels', []):
            self.used.add(int(m['id']))
        self.used.discard(None)

    def new(self):
        i = max(self.used | {0}) + 1
        self.used.add(i)
        return i


def fill_ids(menu, texts):
    """Give every page and row without ids its ids (and its textId), and labels to texts. Returns texts (id -> label)."""
    menu.setdefault('otherModels', [])
    ids = Ids(menu)
    expand_descriptions(menu, ids)
    texts = dict(texts)
    by_label = {}
    owner = {}

    def text_id(obj, label_key):
        label = obj[label_key]
        tid = obj.get('textId')
        if tid is None:
            tid = by_label.get(label) or max(set(texts) | set(owner) | {0}) + 1
            obj['textId'] = tid
        if tid in owner and owner[tid] != label:
            raise SystemExit('textId %d has two labels: %r and %r' % (tid, owner[tid], label))
        owner[tid] = label
        by_label.setdefault(label, tid)
        texts[tid] = label

    e = menu['entry']
    text_id(e, 'label')
    pages = {p['id']: p for p in menu['pages'] if (p.get('id') or 0) > 0}
    renamed = {}
    for p in menu['pages']:
        if (p.get('id') or 0) <= 0:           # a new page (the web page gives new pages negative ids)
            old, p['id'] = p.get('id'), ids.new()
            renamed[old] = p['id']
            pages[p['id']] = p
        text_id(p, 'title')
    for p in menu['pages']:
        for r in p['rows']:
            if r.get('target') in renamed and r['type'] == 'button' and not r.get('command'):
                r['target'] = renamed[r['target']]
    if menu['root'] in renamed:
        menu['root'] = renamed[menu['root']]
    titles = {}
    for p in menu['pages']:
        for r in p['rows']:
            if r['type'] == 'button' and not r.get('command') and r.get('model') is None and r.get('target') in pages:
                # a new submenu button shares its model with the page title when the page has one
                r['model'] = pages[r['target']].get('textModel')
            need = {'checkbox': ('id', 'action', 'model', 'textModel'), 'radiobutton': ('id', 'action', 'model', 'textModel'),
                    'button': ('id', 'action', 'model'), 'label': ('id', 'model') if 'label' in r else ('id',),
                    'separator': ('id',), 'image': ('id',)}.get(r['type'], ())
            for k in need:
                if r.get(k) is None:
                    r[k] = ids.new()
            if r.get('icon') is not None and r.get('iconModel') is None:
                r['iconModel'] = ids.new()
            if 'label' in r:
                text_id(r, 'label')
            if r['type'] == 'button' and not r.get('command'):
                titles.setdefault(r['target'], r['model'])
    for p in menu['pages']:
        if p.get('textModel') is None:
            p['textModel'] = titles.get(p['id']) or ids.new()
    return texts


def from_json(menu, texts):
    """-> (xml text, texts dict, the menu with every id filled in)."""
    menu = json.loads(json.dumps(menu))
    texts = fill_ids(menu, texts)
    pages = {p['id']: p for p in menu['pages']}
    e = menu['entry']
    acts, mods, seen = [], [], set()

    def act(s, i):
        if i not in seen:
            seen.add(i)
            acts.append(s)

    def mod(s, i):
        if i not in seen:
            seen.add(i)
            mods.append(s)

    def tmodel(mid, tid):
        mod('      <textIdModel id="%d" textId="%d"><synonyms/></textIdModel>' % (mid, tid), mid)

    if e.get('imageModel') is not None:
        mod('      <imageIdModel id="%d" imageId="%d"/>' % (e['imageModel'], e['imageId']), e['imageModel'])
    tmodel(e['model'], e['textId'])
    states = []
    for p in menu['pages']:
        tmodel(p['textModel'], p['textId'])
        comps = []
        for r in p['rows']:
            if r.get('icon') is not None:
                r['imageModel'] = r['iconModel']
                mod('      <imageIdModel id="%d" imageId="%d"/>' % (r['iconModel'], r['icon']), r['iconModel'])
            extra = ''.join(' %s="%d"' % (k, r[k]) for k in EXTRA if r.get(k) is not None)
            if r['type'] == 'button':
                if r.get('command'):
                    act('      <raAction id="%d"/>' % r['action'], r['action'])
                else:
                    if r['target'] not in pages:
                        raise SystemExit('row %r opens page %s, which is not in the JSON' % (r['label'], r['target']))
                    act('      <hmiAction id="%d" target="%d"/>' % (r['action'], r['target']), r['action'])
                tmodel(r['model'], r['textId'])
                comps.append(comp('button', 'action="%d" id="%d" model="%d"%s text=""' % (r['action'], r['id'], r['model'], extra), r))
            elif r['type'] in ('checkbox', 'radiobutton'):
                act('      <raAction id="%d"/>' % r['action'], r['action'])
                mod('      <raBoolModel id="%d"/>' % r['model'], r['model'])
                tmodel(r['textModel'], r['textId'])
                comps.append(comp(r['type'], 'action="%d" id="%d" model="%d"%s text="" textModel="%d"'
                                  % (r['action'], r['id'], r['model'], extra, r['textModel']), r))
            elif r['type'] == 'separator':
                comps.append(comp('separator', 'id="%d"%s' % (r['id'], extra), r))
            elif r['type'] in ('label', 'image'):
                if r['type'] == 'label' and 'label' in r:
                    tmodel(r['model'], r['textId'])
                comps.append(comp(r['type'], 'id="%d"%s%s%s' % (r['id'], ' model="%d"' % r['model'] if r.get('model') else '', extra,
                                                                 ' text=""' if r['type'] == 'label' else ''), r))
            elif r['type'] == 'raw':
                comps.append('          ' + r['xml'])
            else:
                raise SystemExit('unknown row type %r' % r['type'])
        text = p.get('xmlText', p['title'])
        head_attrs = 'id="%d"%s text="%s" textModel="%d"' % (p['id'], ' parentId="%d"' % p['parentId'] if p.get('parentId') else '',
                                                             esc(text), p['textModel'])
        inner = ''
        if p.get('properties'):
            inner += '        %s\n' % props_xml(p['properties'])
        if p.get('layoutGroups'):
            inner += '        <layoutGroups>%s</layoutGroups>\n' % ''.join(
                '<layoutGroup %s/>' % ' '.join('%s="%s"' % (k, esc(str(v))) for k, v in g.items()) for g in p['layoutGroups'])
        states.append('      <hmiState %s>\n%s        <components>\n%s\n        </components>\n'
                      '      </hmiState>' % (head_attrs, inner, '\n'.join(comps)))
    for a in menu.get('otherActions', []):
        acts.append('      ' + a)
    for m in menu.get('otherModels', []):
        attrs = ' '.join('%s="%s"' % (k, esc(str(v))) for k, v in m.items() if k != 'tag')
        mod('      <%s %s/>' % (m['tag'], attrs), int(m['id']))
    events = ['      <%s %s/>' % (ev['tag'], ' '.join('%s="%s"' % (k, v) for k, v in ev.items() if k != 'tag'))
              for ev in menu.get('events', [])]
    app_attrs = ' '.join('%s="%s"' % (k, esc(str(v))) for k, v in menu['app'].items())
    head = ('<?xml version="1.0" encoding="UTF-8"?>\n<!-- %s\n%s -->\n'
            % (wrap(menu.get('comment', '')), tree_comment(menu)))
    xml = (head + '<pluginApps>\n  <pluginApp %s text="%s" textModel="%d">\n'
           '    <entryButton action="%d" id="%d" model="%d"%s text="%s"%s\n'
           '    <actions>\n      <combinedAction id="%d">\n        <actions>\n          <raAction id="%d"/>\n'
           '          <hmiAction id="%d" target="%d"/>\n        </actions>\n      </combinedAction>\n%s\n    </actions>\n'
           '    <models>\n%s\n    </models>\n    <events>\n%s\n    </events>\n    <hmiStates>\n%s\n    </hmiStates>\n'
           '  </pluginApp>\n</pluginApps>\n'
           % (app_attrs, esc(e['label']), e['model'],
              e['action'], e['id'], e['model'], (' imageModel="%d"' % e['imageModel'] if e.get('imageModel') is not None else '') +
              (' previewModel="%d"' % e['previewModel'] if e.get('previewModel') is not None else ''),
              esc(e['label']), ('>%s</entryButton>' % props_xml(e['properties'])) if e.get('properties') else '/>', e['action'], e['raAction'], e['hmiAction'], menu['root'],
              '\n'.join(acts), '\n'.join(mods), '\n'.join(events), '\n'.join(states)))
    return xml, texts, menu


def esc(s):
    return s.replace('&', '&amp;').replace('"', '&quot;').replace('<', '&lt;').replace('>', '&gt;')


def wrap(s, width=130):
    out, line = [], ''
    for w in s.split():
        if line and len(line) + 1 + len(w) > width:
            out.append(line)
            line = '    ' + w
        else:
            line = (line + ' ' + w) if line else w
    return '\n'.join(out + [line]) if line else ''


def tree_comment(menu):
    pages = {p['id']: p for p in menu['pages']}
    lines, done = [], set()

    def walk(pid, depth):
        if pid in done or pid not in pages:
            return
        done.add(pid)
        p = pages[pid]
        names = [r.get('label', '(%s)' % r['type']) + (' >' if r['type'] == 'button' and not r.get('command') else '') for r in p['rows']]
        prefix = '%5d %s' % (pid, '  ' * depth)
        body = wrap('%s: %s' % (p['title'], ', '.join(names)), 133 - len(prefix)).replace('\n    ', '\n' + ' ' * (len(prefix) + 3))
        lines.append(prefix + body)
        for r in p['rows']:
            if r['type'] == 'button' and not r.get('command'):
                walk(r['target'], depth + 1)

    walk(menu['root'], 0)
    for p in menu['pages']:
        walk(p['id'], 0)
    return '\n'.join(lines)


def texts_block(menu, texts):
    """The TEXTS dict of texts.py, in menu order (page titles before their rows), texts no row uses at the end."""
    pages = {p['id']: p for p in menu['pages']}
    order, done = [], set()

    def add(tid):
        if tid not in order:
            order.append(tid)

    def walk(pid):
        if pid in done or pid not in pages:
            return
        done.add(pid)
        for r in pages[pid]['rows']:
            if r.get('textId') is not None:
                add(r['textId'])
            if r['type'] == 'button' and not r.get('command'):
                walk(r['target'])

    add(menu['entry']['textId'])
    walk(menu['root'])
    for p in menu['pages']:
        add(p['textId'])
        walk(p['id'])
    order += [t for t in texts if t not in order]
    body = '\n'.join('    %d: %r,' % (t, texts[t]) for t in order)
    return 'TEXTS = {\n    # rows, in menu order (written by tools/menu_json.py from-json --texts)\n%s\n}' % body


def page_html(menu):
    """The page with the menu and the pictures of IMAGES (texts.py) inside it, as data URLs: icons and previews show as on the unit."""
    data = json.dumps(menu, ensure_ascii=False, indent=1).replace('</', '<\\/')
    spec = importlib.util.spec_from_file_location('menu_texts_py', TEXTS)
    texts = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(texts)
    here = Path(TEXTS).parent
    images = {k: 'data:image/png;base64,' + base64.b64encode((here / v).read_bytes()).decode()
              for k, v in texts.IMAGES.items() if (here / v).exists()}
    return (PAGE.read_text().replace('/*MENU_JSON*/null', data)
            .replace('/*IMAGES_JSON*/{}', json.dumps(images)))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    a = sub.add_parser('to-json')
    a.add_argument('--xml', default=XML)
    a.add_argument('-o', '--out')
    b = sub.add_parser('from-json')
    b.add_argument('json')
    b.add_argument('--xml', default=XML, help='where to write the XML (default plugin/CarPlayMenu.xml)')
    b.add_argument('--texts', action='store_true', help='also rewrite the TEXTS block of src/texts.py')
    c = sub.add_parser('html')
    c.add_argument('json', nargs='?', help='default: the menu as it is now')
    c.add_argument('-o', '--out', default=str(ROOT / 'out' / 'menu.html'))
    args = ap.parse_args(argv)
    if args.cmd == 'to-json':
        s = json.dumps(to_json(args.xml), ensure_ascii=False, indent=1) + '\n'
        Path(args.out).write_text(s) if args.out else sys.stdout.write(s)
    elif args.cmd == 'from-json':
        menu = json.loads(Path(args.json).read_text())
        xml, texts, filled = from_json(menu, load_texts())
        Path(args.xml).write_text(xml)
        print('wrote', args.xml)
        if args.texts:
            src = TEXTS.read_text()
            TEXTS.write_text(TEXTS_RE.sub(lambda m: texts_block(filled, texts), src, count=1))
            print('wrote', TEXTS)
        print('next: python3 .claude/skills/hmi-menu/check_menu.py (it lists what cpm.cpp still needs)')
    else:
        menu = json.loads(Path(args.json).read_text()) if args.json else to_json()
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(page_html(menu))
        print('wrote', args.out)


if __name__ == '__main__':
    main()
