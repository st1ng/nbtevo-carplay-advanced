#!/usr/bin/env python3
"""Writes CarPlayMenu_ALL_Texts.zip (the plugin's text database, TextDBFile in CarPlayMenu.manifest): one <language>.txt per HMI
language, lines "id=text"; 100000 is the language name. The ids are the textId of the textIdModels in CarPlayMenu.xml. English in
every language but Chinese up to 2026-12-11; since then each language has its file in src/menu_texts/ (see LANGS). Run by build.sh,
which gives a second path for CarPlayMenu_ALL_Images.zip (ImageDBFile: <imageId>.png, see IMAGES)."""
import json, os, sys, zipfile

TEXTS = {
    # rows, in menu order (written by tools/menu_json.py from-json --texts)
    1: 'CarPlay Advanced Settings',
    2: 'Full-screen CarPlay',
    191: 'Cluster',
    109: 'Show',
    193: 'Turn-by-turn arrows',
    194: 'Map',
    195: 'Native guidance',
    196: 'Off',
    111: 'Arrow style',
    19: 'Fill toward the turn',
    20: 'Blink near the turn',
    112: 'Effect colour',
    22: 'Automatic',
    23: 'Grey',
    24: 'Black',
    26: 'Car and HUD type',
    27: 'Automatic',
    28: 'BMW 6WA cluster',
    29: 'BMW 6WB cluster',
    30: 'BMW 6WB cluster + HUD',
    33: 'BMW 6WB, HUD only',
    31: 'MINI',
    142: 'Guidance settings',
    143: 'With map',
    144: 'Apple Maps mode',
    145: 'Waze mode',
    106: 'Map settings',
    35: 'Map size',
    36: 'Normal',
    37: 'Full HUD',
    42: 'Map scale',
    43: 'Small: more map',
    44: 'Medium',
    45: 'Large: easier to read',
    46: 'Map detail',
    47: 'Normal (1x)',
    140: '1.25x',
    48: 'Sharper (1.5x)',
    141: '1.75x',
    49: 'Sharpest (2x)',
    38: 'Map colours',
    39: '64 colours',
    40: '128 colours',
    183: '1024 colours',
    184: '2048 colours',
    41: 'All colours',
    50: 'Keep map near turns',
    61: 'Black map background',
    185: 'Round map corners',
    192: 'HUD',
    9: 'iDrive controller',
    3: 'Knob tilts in CarPlay',
    10: 'Touchpad',
    4: 'Use touchpad',
    11: 'Tap to click',
    7: 'Two-finger tap goes back',
    12: 'Touchpad sensitivity',
    13: 'Low',
    14: 'Medium',
    15: 'High',
    51: 'Tester options',
    52: 'MOST type',
    53: 'Type 0 (small calls only)',
    54: 'Type 2 (MOST High)',
    149: 'Type 4 (batch)',
    154: 'Wait time',
    156: 'Wait for answer',
    157: '10 ms',
    158: '20 ms',
    159: '50 ms',
    160: '75 ms',
    55: 'All calls on MOST High',
    25: 'HUD debug log',
    56: 'Detailed clusterhud log',
    200: 'Save logs to USB',
    59: 'Old pinch zoom for the knob',
    150: 'Size probe',
    163: 'Sample video',
    161: 'FPS counter',
    179: 'Map only while guiding',
    165: 'Picture when free',
    167: 'No clear before picture',
    189: '6WB HUD: base + layer',
    187: 'Hardware video decoding',
    169: 'Frame rate',
    171: '10 fps',
    172: '15 fps',
    173: '20 fps',
    176: '25 fps',
    177: '30 fps',
    178: '40 fps',
    152: 'Check Control filter',
    32: 'Restart CarPlay',
    6: 'Restart to apply',
    64: 'CarPlay fills the whole screen instead of a window. Applies after a restart.',
    197: "What CarPlay shows in the instrument cluster: turn arrows, a map or the iPhone's own guidance. A map or guidance shows on one display at a time.",
    198: "What CarPlay shows in the head-up display: turn arrows, a map or the iPhone's own guidance. A map or guidance shows on one display at a time.",
    71: 'Knob tilts, knob zoom and the touchpad in CarPlay.',
    91: 'For testing and bug reports. Leave these alone unless someone asks you to change them.',
    72: 'Ends the CarPlay session and connects again. Takes a few seconds; the head unit keeps running.',
    73: 'Restarts the head unit so every changed setting takes effect. Takes about a minute, so do it while parked.',
    65: "The iPhone's next turn as an arrow, as BMW navigation shows it.",
    67: 'The CarPlay map in the cluster (G30 and Supra).',
    182: 'Route guidance in the cluster. Only Apple Maps and Waze.',
    199: 'Nothing from CarPlay on this display. Applies after a restart.',
    89: 'Fills up as the turn gets closer. Applies after a restart.',
    90: 'Blinks in the effect colour near the turn. Applies after a restart.',
    113: 'The colour that stands out best on this cluster, day and night.',
    114: "The cluster's own dim tone; it can look like roads not taken.",
    115: 'The filled part goes dark: the arrow seems to shrink.',
    70: 'Which cluster and HUD your car has. Leave it on Automatic unless the arrows are missing or in the wrong place.',
    82: "How much of the HUD, or of the MINI cluster's map box, the map covers. Applies after a restart.",
    83: 'How big the iPhone draws roads and names. Larger is easier to read but shows less area. Applies after a restart.',
    84: 'The iPhone draws a larger map and the head unit shrinks it: finer lines, but more work for the head unit. Applies after a restart.',
    85: 'All colours by default (4096 on the BMW 6WB). Fewer colours make each picture smaller to send. Applies after a restart.',
    86: 'On: the map stays up as a turn gets close. Off: the turn arrow covers the map near a turn. Applies after a restart.',
    87: 'The HUD map and turn card always use night colours. Black gives off no light in a HUD, so only roads and arrows glow. Applies after a restart.',
    186: 'The four corners of the HUD or cluster map go black (no light), so the map has rounded edges. Applies at once.',
    66: 'A live CarPlay map in the HUD.',
    68: 'Route guidance in the HUD. Works only with Apple Maps and Waze.',
    74: 'Tilt the knob to move around in CarPlay. Applies after a restart.',
    77: "Use the controller's touchpad in CarPlay, and set how it reacts.",
    78: 'Swipe on the touchpad to move around in CarPlay. Applies after a restart.',
    79: 'Tap the touchpad to select, like pressing the knob.',
    80: 'Tap with two fingers to go back.',
    81: 'How far one swipe moves the selection.',
    92: 'Detects the cluster and HUD by itself. Right for most cars.',
    93: 'Analogue dials with a colour screen between them (option 6WA).',
    94: 'Fully digital cluster (option 6WB), no HUD.',
    95: 'Fully digital cluster with a HUD: arrows show in both.',
    96: 'Fully digital cluster with a HUD: arrows show only in the HUD.',
    97: 'MINI cluster and HUD.',
    98: 'The map sits in the guidance box, where BMW draws its arrows.',
    99: 'The map uses the whole HUD. Works only on older cluster software.',
    146: "The turn bar over the navigator's map, as the iPhone draws it. Apple Maps and Waze. Applies after a restart.",
    147: 'Only the Apple Maps turn card: arrow, distance, street. Its grey background is left out. Nothing shows without a route. Applies after a restart.',
    148: 'Only the black Waze turn bar: arrow and distance. The map under it is left out; nothing shows until a turn is near. Applies after a restart.',
    100: 'How calls reach the cluster over the MOST bus. Pictures never go as type 0: Type 0 puts only the small calls there. Leave on Automatic unless asked.',
    155: 'Time between calls to the cluster. Wait for answer: the next call goes when the cluster answers. A time: it goes then, answered or not. Applies after a restart.',
    101: 'Sends the small calls on MOST High too (normally they go as type 0).',
    102: 'Writes HUD messages to the log, for bug reports.',
    103: 'Adds detail to the clusterhud service log, for bug reports.',
    201: 'Copies the logs to a USB stick in the car every few seconds, and logs every event, for bug reports. The logs then hold street names.',
    104: "Knob zoom uses the old two-finger pinch instead of CarPlay's own map zoom.",
    151: 'Sends test pictures of 2 to 63 KB through clusterhud, 2 s each, over the map. See the log.',
    164: 'Plays a 15 s moving test picture over the map through clusterhud, without an iPhone. Pictures a second go to the log.',
    162: 'Writes a number from 1 to 100 in the corner of the map picture, one up per picture. Shows how many pictures a second arrive. Applies after a restart.',
    180: 'Shows the map only while the iPhone guides a route (Apple Maps, and apps that send route guidance to the car). Waze may send none: then no map. At once.',
    166: 'Sends the newest map picture as soon as the cluster has taken the last one (on by default). Less delay. Applies after a restart.',
    168: 'Leaves out the clear before each map picture after the first: one call per picture instead of two. Applies after a restart.',
    190: '6WB HUD: the map goes whole once, then only what changed, as a layer over it: less data, a faster map. Off: every picture whole, two areas in turn. After a restart.',
    188: "Decodes the iPhone's map video in the head unit's video hardware (as NBT-AAD does), not in software: less load. Software takes over if it fails. Applies after a restart.",
    170: 'How many pictures a second the iPhone sends for the map (25 by default). More can mean less delay but more work for the head unit. Applies after a restart.',
    153: 'Hooks the HMI to log Check Control popups; IDs in cc_filter get none. Off by default. Applies after a restart.',
    16: 'Turn knob to zoom map',
    57: 'Reverse zoom direction',
}
# One text file per HMI language. Translations: src/menu_texts/<file>.json ({"<id>": text}, 2026-12-11: every text, made from the
# English in src/menu_texts/source.json; tests/test_menu_texts.py says which ids to translate again after the English changed).
# en-UK / en-US are TEXTS. A text missing in a translation is English.
LANGS = ['de', 'en-UK', 'en-US', 'es-ES', 'es-US', 'fr-CA', 'fr-FR', 'it', 'nl-NL', 'pt', 'ru', 'zh-CN', 'zh', 'zh-TW']
FILE_OF = {'de': 'de', 'es-ES': 'es', 'es-US': 'es', 'fr-CA': 'fr', 'fr-FR': 'fr', 'it': 'it', 'nl-NL': 'nl', 'pt': 'pt', 'ru': 'ru',
           'zh-CN': 'zh_hans', 'zh': 'zh_hans', 'zh-TW': 'zh_hant'}  # Chinese: simplified as tangshijiao's car-tested build had it
NAMES = {'de': 'Deutsch', 'es': 'Español', 'fr': 'Français', 'it': 'Italiano', 'nl': 'Nederlands', 'pt': 'Português', 'ru': 'Русский',
         'zh_hans': '中文', 'zh_hant': '中文'}  # 100000 when the file has none


def translation(lang):
    name = FILE_OF.get(lang)
    if not name:
        return {}
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'menu_texts', name + '.json')
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as f:
        t = {int(k): v for k, v in json.load(f).items()}
    t.setdefault(100000, NAMES[name])
    return t


def body_for(lang):
    t = translation(lang)
    return '100000=%s\n' % t.get(100000, 'English') + ''.join('%d=%s\n' % (k, t.get(k, TEXTS[k])) for k in sorted(TEXTS))


# imageId -> file in src/: the imageIdModels of CarPlayMenu.xml. 56001 the entry row's icon (tools/menu_icon.py); 5600x the row
# icons and 561xx the preview pictures (tools/menu_images.py, src/menu_images/)
IMAGES = {56001: 'menu_icon.png',
          56002: 'menu_images/56002.png',
          56003: 'menu_images/56003.png',
          56004: 'menu_images/56004.png',
          56005: 'menu_images/56005.png',
          56006: 'menu_images/56006.png',
          56007: 'menu_images/56007.png',
          56008: 'menu_images/56008.png',
          56009: 'menu_images/56009.png',
          56101: 'menu_images/56101.png',
          56102: 'menu_images/56102.png',
          56103: 'menu_images/56103.png',
          56104: 'menu_images/56104.png',
          56105: 'menu_images/56105.png',
          56106: 'menu_images/56106.png',
          56107: 'menu_images/56107.png',
          56108: 'menu_images/56108.png',
          56109: 'menu_images/56109.png',
          56110: 'menu_images/56110.png',
          56111: 'menu_images/56111.png'}


def write_images(out):
    here = os.path.dirname(os.path.abspath(__file__))
    with zipfile.ZipFile(out, 'w') as z:
        for image_id, name in sorted(IMAGES.items()):
            with open(os.path.join(here, name), 'rb') as f:
                z.writestr(zipfile.ZipInfo('%d.png' % image_id, (2026, 11, 11, 0, 0, 0)), f.read(), zipfile.ZIP_STORED)


def main(out, images_out=None):
    if images_out:
        write_images(images_out)
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        for lang in LANGS:
            z.writestr(zipfile.ZipInfo('%s.txt' % lang, (2026, 11, 11, 0, 0, 0)), body_for(lang).encode('utf-8'), zipfile.ZIP_DEFLATED)


if __name__ == '__main__':
    main(*sys.argv[1:3])
