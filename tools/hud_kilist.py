#!/usr/bin/env python3
"""hud_kilist.py: the cluster's own entertainment list ("KI list") in the HUD with a "now playing" line, through the plugin's test channel.

The F-series cluster is a client of MOST FBlock CA/00 (KombiMiscFkts): it asks the registry for it and takes three status messages as one
transaction, matched by a counter byte (found on the MINI F54 HUD firmware 23c8 in HMIEmu, runs 14-19; the car's own head unit fills
the same list on steering-wheel presses):
  C01 KIListInfo     counter, list type (03 media, 08 phone, 0B voice), flag, u16, 00, head-line text, 00, second text,
                     layout a b c (a: 0 hidden, 1/2 icon only, 3 a scrolling list, 4 three fixed lines; the last three 00 00 00 hide it)
  C02 KIListContent  00 00 00, then entries {u16 index, counter, icon (0 empty, 1 text, 3 arrow), flag, v, 00, text, last}, an end
                     entry with index FFFF; texts UTF-16 big-endian ending 00 00; with a = 4 an arrow entry shows ">>>" (last 1) or "<<<" (last 2)
  C03 KIListPosition counter, u16 count, u16 checked (playing), u16 cursor (exactly 7 bytes)
Sent as test channel v2 "msg ca 0 <fkt> c <hex>" lines (op C = status, to the cluster's device), with a pause between them.
Nothing of this has been tried in a car: whether the cluster takes the list from our client, and the pacing, are what the test shows.

  python3 tools/hud_kilist.py now "Artist - Song Title" [--push]     the car-like screen: <<< / the title (orange) / >>>
  python3 tools/hud_kilist.py list "Track 1" "Track 2" "Track 3" [--playing 2] [--push]   a scrolling media list
  python3 tools/hud_kilist.py hide [--push]                                               the list off
  options: --gap MS (between the three messages, default 1000; the emulator needed up to 4000) --counter N --type 3 -o FILE
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hud_c05 as hud  # noqa: E402


def text(s):
    return s.encode('utf-16-be') + b'\0\0'


def c01(counter, kind, a, b, c):
    return bytes([counter, kind, 0, 0, 0, 0]) + text('') + b'\0' + text('') + bytes([a, b, c])


def c02(counter, items):
    """items: (icon, flag, v, last, text)"""
    d = b'\0\0\0'
    for i, (icon, flag, v, last, t) in enumerate(items, 1):
        d += bytes([0, i, counter, icon, flag, v, 0]) + text(t) + bytes([last])
    return d + bytes([0xFF, 0xFF, counter, 1, 0, 1, 0]) + text('') + b'\0'


def c03(counter, count, checked, cursor):
    return bytes([counter, count >> 8, count & 255, checked >> 8, checked & 255, cursor >> 8, cursor & 255])


def transaction(kind, args, counter, media_type, playing):
    """the three status messages: [(fkt, bytes)]"""
    if kind == 'now':
        title = (args or ['Artist - Song Title'])[0]
        return [(0xC01, c01(counter, media_type, 4, 2, 3)),
                (0xC02, c02(counter, [(3, 0, 0, 2, 'x'), (1, 0, 0, 0, title), (3, 0, 0, 1, 'x')])),
                (0xC03, c03(counter, 3, 2, 2))]
    if kind == 'list':
        items = [(1, 0, 0, 0, t) for t in args] or [(1, 0, 0, 0, 'Track 1')]
        p = max(1, min(playing or 1, len(items)))
        return [(0xC01, c01(counter, media_type, 3, 1, 3)), (0xC02, c02(counter, items)), (0xC03, c03(counter, len(items), p, p))]
    return [(0xC01, c01(counter, media_type, 0, 0, 0)), (0xC02, c02(counter, [])), (0xC03, c03(counter, 0, 0, 0))]


def batch(msgs, gap):
    lines = ['#v2']
    for k, (fkt, d) in enumerate(msgs):
        if k:
            lines.append('sleep %d' % gap)
        lines.append('msg ca 0 %x c %s' % (fkt, d.hex()))
    return '\n'.join(lines + ['#end']) + '\n'


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('kind', choices=('now', 'list', 'hide'))
    ap.add_argument('texts', nargs='*')
    ap.add_argument('--playing', type=int)
    ap.add_argument('--counter', type=lambda v: int(v, 0), default=0x31)
    ap.add_argument('--type', type=lambda v: int(v, 0), default=3)
    ap.add_argument('--gap', type=int, default=1000)
    ap.add_argument('--push', action='store_true')
    ap.add_argument('--host', default=hud.DEFAULT_HOST)
    ap.add_argument('-o', '--out')
    a = ap.parse_args(argv)
    b = batch(transaction(a.kind, a.texts, a.counter & 255, a.type, a.playing), min(max(a.gap, 0), 5000))
    if a.out:
        with open(a.out, 'w') as f:
            f.write(b)
    if not a.push:
        sys.stdout.write(b)
        return
    hu = hud.HeadUnit(a.host)
    try:
        hu.push(b)
        print('taken by the plugin; the cluster\'s answers: ksh /var/hud_probe.sh log 40 (lines "in  ca/00")')
    finally:
        hu.close()


if __name__ == '__main__':
    main()
