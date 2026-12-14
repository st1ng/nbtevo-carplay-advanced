#!/usr/bin/env python3
"""Checks that the menu's three halves agree: plugin/CarPlayMenu.xml (RHMI description), src/texts.py (text ids) and src/cpm.cpp
(handlers and models). Prints the menu tree and every problem; exit status 1 if there is one.

    python3 .claude/skills/hmi-menu/check_menu.py           # plugin/CarPlayMenu.xml (one menu for both installs since 1.6.0)

Checks: ids unique across actions, models, states and components; every component's action / model / textModel exists and has the
right kind (checkbox and radiobutton: raAction + raBoolModel; button: hmiAction to an existing hmiState, or raAction); every
textIdModel's textId is in texts.py; separator, label and image rows (no action) and the optional previewModel (a raPreviewModel whose
previewState exists; that page counts as reachable), imageModel (an imageIdModel in IMAGES) and selectAction; every raAction has a handler in cpm.cpp (g_options, kSens, kColours, kActRestart, or the entry button's
combined action) and every raBoolModel is set by cpm.cpp; every hmiState is reachable from the entry button; every event's targetModel
exists and every event is fired by cpm.cpp (a kEvt... constant, triggerEvent); every component cpm.cpp hides, shows or greys
(kRows... / k...Gated tables) is in the XML."""
import ast
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def main():
    problems = []
    app = ET.parse(ROOT / 'plugin' / 'CarPlayMenu.xml').getroot().find('pluginApp')
    actions, models, states, ids = {}, {}, {}, {}

    def note(kind, el):
        i = int(el.get('id'))
        if i in ids:
            problems.append('id %d used twice (%s and %s)' % (i, ids[i], kind))
        ids[i] = kind
        return i

    for el in app.find('actions').iter():
        if el.tag in ('raAction', 'hmiAction', 'combinedAction'):
            actions[note(el.tag, el)] = el
    for el in app.find('models'):
        models[note(el.tag, el)] = el
    for st in app.find('hmiStates'):
        states[note('hmiState', st)] = st
        for c in st.find('components'):
            note('%s in state %s' % (c.tag, st.get('id')), c)
    entry = app.find('entryButton')
    note('entryButton', entry)
    events = {}
    for el in app.find('events'):
        events[note(el.tag, el)] = el

    src = (ROOT / 'src' / 'texts.py').read_text()
    texts = ast.literal_eval(re.search(r'TEXTS = (\{.*?\n\})', src, re.S).group(1))
    m = re.search(r'IMAGES = (\{[^}]*\})', src)
    images = ast.literal_eval(m.group(1)) if m else {}
    cpp = (ROOT / 'src' / 'cpm.cpp').read_text()
    comps = {int(c.get('id')) for st in app.find('hmiStates') for c in st.find('components')}
    for name, body in re.findall(r'const unsigned (kRows\w+|k\w+Gated)\[\] = \{([^}]*)\}', cpp):
        for i in map(int, re.findall(r'\d+', body)):
            if i not in comps:
                problems.append('cpm.cpp %s: %d is not a component in the XML' % (name, i))
    opt = [(int(a), int(m), f) for f, a, m in re.findall(r'\{ "(\w+)", (\d+), (\d+), "[^"]*", false \}', cpp)]
    sens = [(int(a), int(m)) for a, m in re.findall(r'\{ (\d+), (\d+), \d+, "\w+"(?:, 0)? \}', cpp)]  # kSens, kColours
    sens += [(int(a), int(m)) for a, m in re.findall(r'\{ (\d+), (\d+), "\w+", "[^"]*" \}', cpp)]  # kCars (hud_car words)
    commands = {int(a) for a in re.findall(r'kAct\w* = (\d+)', cpp)}  # command buttons: kActRestart, kActRestartCarPlay, ...
    handled = {a for a, _, _ in opt} | {a for a, _ in sens} | commands
    set_models = {m for _, m, _ in opt} | {m for _, m in sens}
    set_models |= {int(m) for m in re.findall(r'kMdl\w* = (\d+)', cpp)}  # models set by name: kMdlMapUse, ...
    fired = {int(e) for e in re.findall(r'kEvt\w* = (\d+)', cpp)}  # events the plugin fires (triggerEvent)
    for eid, e in events.items():
        if int(e.get('targetModel')) not in models:
            problems.append('%s %d: targetModel %s not in models' % (e.tag, eid, e.get('targetModel')))
        if eid not in fired:
            problems.append('%s %d is never fired by cpm.cpp (kEvt... constant)' % (e.tag, eid))

    def text_of(model_id):
        m = models.get(model_id)
        if m is None or m.tag != 'textIdModel':
            return None
        return texts.get(int(m.get('textId')))

    for mid, m in models.items():
        if m.tag == 'textIdModel' and int(m.get('textId')) not in texts:
            problems.append('textIdModel %d: textId %s not in texts.py' % (mid, m.get('textId')))
        if m.tag == 'raBoolModel' and mid not in set_models:
            problems.append('raBoolModel %d is never set by cpm.cpp (g_options / kSens / kColours)' % mid)

    combined = set()
    for aid, a in actions.items():
        if a.tag == 'combinedAction':
            combined |= {int(x.get('id')) for x in a.iter() if x is not a and x.get('id')}
    for aid, a in actions.items():
        if a.tag == 'raAction' and aid not in handled and aid not in combined:
            problems.append('raAction %d has no handler in cpm.cpp' % aid)
    for a, m, f in opt:
        if a not in actions or actions[a].tag != 'raAction':
            problems.append('cpm.cpp option %s: action %d is not an raAction in the XML' % (f, a))
        if m not in models or models[m].tag != 'raBoolModel':
            problems.append('cpm.cpp option %s: model %d is not an raBoolModel in the XML' % (f, m))

    if int(entry.get('model')) not in models:
        problems.append('entryButton model %s missing' % entry.get('model'))
    reach, todo = set(), []
    ea = actions.get(int(entry.get('action')))
    if ea is not None:
        todo += [int(x.get('target')) for x in ea.iter() if x.tag == 'hmiAction']

    tree = []

    def check_extras(sid, c):
        """previewModel (the page drawn on the right while the row has the focus), imageModel (row icon), selectAction."""
        where = 'state %s: %s %s' % (sid, c.tag, c.get('id'))
        if c.get('previewModel'):
            pm = models.get(int(c.get('previewModel')))
            if pm is None or pm.tag != 'raPreviewModel':
                problems.append('%s: previewModel %s is not a raPreviewModel' % (where, c.get('previewModel')))
            elif int(pm.get('previewState', -1)) not in states:
                problems.append('%s: raPreviewModel %s shows state %s, which does not exist' % (where, c.get('previewModel'), pm.get('previewState')))
            else:
                return int(pm.get('previewState'))
        if c.get('imageModel'):
            im = models.get(int(c.get('imageModel')))
            if im is None or im.tag not in ('imageIdModel', 'raImageModel'):
                problems.append('%s: imageModel %s is not an imageIdModel' % (where, c.get('imageModel')))
            elif im.tag == 'imageIdModel' and int(im.get('imageId')) not in images:
                problems.append('%s: imageId %s is not in IMAGES (texts.py)' % (where, im.get('imageId')))
        if c.get('selectAction') and int(c.get('selectAction')) not in actions:
            problems.append('%s: selectAction %s missing' % (where, c.get('selectAction')))
        return None

    def walk(sid, depth, preview=False):
        if sid in reach:
            return
        reach.add(sid)
        st = states.get(sid)
        if st is None:
            problems.append('hmiAction target %d is not an hmiState' % sid)
            return
        tree.append('%s%s[%d] %s' % ('  ' * depth, '~ preview ' if preview else '', sid,
                                       text_of(int(st.get('textModel', -1))) or st.get('text')))
        for c in st.find('components'):
            pv = check_extras(sid, c)
            row(sid, depth, c)
            if pv is not None:                        # the page drawn on the right while the row has the focus
                walk(pv, depth + 2, preview=True)

    def row(sid, depth, c):
        if True:
            if c.tag == 'separator':
                tree.append('%s----' % ('  ' * (depth + 1)))
                return
            if c.tag in ('label', 'image'):
                m = int(c.get('model', -1))
                want = ('textIdModel', 'raDataModel', 'raListModel', 'formatDataModel') if c.tag == 'label' else ('imageIdModel', 'raImageModel')
                if models.get(m) is None or models[m].tag not in want:
                    problems.append('state %d: %s %s: model %s is not one of %s' % (sid, c.tag, c.get('id'), c.get('model'), '/'.join(want)))
                elif models[m].tag == 'imageIdModel' and int(models[m].get('imageId')) not in images:
                    problems.append('state %d: image %s: imageId %s is not in IMAGES (texts.py)' % (sid, c.get('id'), models[m].get('imageId')))
                if c.tag == 'image' and models.get(m) is not None and models[m].tag == 'imageIdModel':
                    tree.append('%simage %s' % ('  ' * (depth + 1), models[m].get('imageId')))
                else:
                    tree.append('%s%s %s' % ('  ' * (depth + 1), c.tag, text_of(m) or '(model %d)' % m))
                return
            a, m, tm = actions.get(int(c.get('action', -1))), int(c.get('model', -1)), c.get('textModel')
            if a is None:
                problems.append('state %d: %s %s: action %s missing' % (sid, c.tag, c.get('id'), c.get('action')))
                return
            if m not in models:
                problems.append('state %d: %s %s: model %d missing' % (sid, c.tag, c.get('id'), m))
            if c.tag in ('checkbox', 'radiobutton'):
                if a.tag != 'raAction' or models.get(m) is None or models[m].tag != 'raBoolModel':
                    problems.append('state %d: %s %s needs an raAction and an raBoolModel' % (sid, c.tag, c.get('id')))
                if tm is None or models.get(int(tm)) is None or models[int(tm)].tag != 'textIdModel':
                    problems.append('state %d: %s %s: textModel %s is not a textIdModel' % (sid, c.tag, c.get('id'), tm))
                label = text_of(int(tm)) if tm else None
                tree.append('%s%s %s  (action %d, model %d)' % ('  ' * (depth + 1), '[x]' if c.tag == 'checkbox' else '(o)', label,
                                                                int(c.get('action')), m))
            elif c.tag == 'button':
                label = text_of(m)
                if a.tag == 'hmiAction':
                    tree.append('%s> %s  (action %d -> state %s)' % ('  ' * (depth + 1), label, int(c.get('action')), a.get('target')))
                    walk(int(a.get('target')), depth + 2)
                else:
                    tree.append('%s* %s  (action %d)' % ('  ' * (depth + 1), label, int(c.get('action'))))
            else:
                problems.append('state %d: unknown component %s' % (sid, c.tag))

    pv = check_extras('entry', entry)
    for t in todo:
        walk(t, 0)
    if pv is not None:
        walk(pv, 0, preview=True)
    for sid in states:
        if sid not in reach:
            problems.append('hmiState %d is not reachable from the entry button' % sid)

    print('\n'.join(tree))
    used = sorted(ids)
    print('\nids in use: %s' % ', '.join(map(str, used)))
    print('free from %d up' % (used[-1] + 1))
    if problems:
        print('\nPROBLEMS:\n  ' + '\n  '.join(problems))
        sys.exit(1)
    print('\nOK: XML, texts.py and cpm.cpp agree')


if __name__ == '__main__':
    main()
