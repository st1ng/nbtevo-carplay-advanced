#!/usr/bin/env python3
"""speedprobe.py: one C05 picture to the F54 HUD through the test channel; how long until the cluster answers its last call.

  python3 tools/speedprobe.py <picture> [--pace "ack 300"] [--tx 0|1|4] [--seg 438] [--size 248x116] [--colours 8] [--xy 0,0]
  python3 tools/speedprobe.py <picture> --table      the steps 4.1 / 4.2 / 4.6 of docs/NEXT_CAR_SESSION.md one after the other

Each run: the plugin log's line count first (QNX has no `tail -n +N`, and `grep -c ''` fails there: `grep -c '^'`), the picture (tools/hud_c05.py's coding, --f54,
cleared and shown), then the log every 0.2 s until the last C05 segment is answered (`fkt c05 op d ... 00 13 00 <k>`), an ErrorAck
counts as an error, at most 30 s. The time includes ~1 s of SSH. One line per run; with --out a copy of the new log lines.
"""
import argparse
import os
import re
import sys
import time

os.environ.setdefault('CPA_F54_BATCH', '60000')  # the v2 test channel takes a 60000-character batch
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hud_c05 as C  # noqa: E402

LOG = '/dev/shmem/carplaymenu.log'
TABLE = [  # (label, pace, tx, seg): 4.1 pacing, 4.2 type 4, 4.6 type 1 with ~2 KB calls
    ('4.1 ack 300 (reference)', 'ack 300', None, 438),
    ('4.1 ack 70', 'ack 70', None, 438),
    ('4.1 ack 50', 'ack 50', None, 438),
    ('4.2 tx 4', 'ack 300', 4, 438),
    ('4.6a tx 1, 1000 bytes', 'ack 300', 1, 1000),
    ('4.6a tx 1, 2002 bytes', 'ack 300', 1, 2002),
    ('4.6a tx 0, 2002 bytes (expect refusal)', 'ack 300', 0, 2002),
    ('4.6a tx 4, 2002 bytes (expect error 03)', 'ack 300', 4, 2002),
]


def log_lines(hu):
    return int((hu.omap("grep -c '^' %s" % LOG).strip() or '0').split()[0])


def one(hu, picture, pace, tx, seg, size, colours, xy, out=None, label=''):
    ap = argparse.ArgumentParser()
    C.opts(ap)
    args = ['--f54', '--clear', '--visible', '--seg', str(seg), '--pace', pace, '--xy', xy, '--colours', str(colours)]
    if size:
        args += ['--size', size]
    if tx is not None:
        args += ['--tx', str(tx)]
    a = ap.parse_args(args)
    C.defaults(a)
    im, data, calls, batches = C.build(C.load(picture, a.size), a)
    start = log_lines(hu)
    t0 = time.time()
    for b in batches:
        hu.push(b)
    total, acks, errs, last, ran, new = len(calls), set(), [], None, '', []
    while time.time() - t0 < 30:
        new = hu.omap('cat %s' % LOG).splitlines()[start:]
        text = '\n'.join(new)
        acks = {int(k, 16) for k in re.findall(r'fkt c05 op d len 4: 00 13 00 ([0-9a-f]{2})', text)}
        errs = re.findall(r'fkt c05 op [9f] len \d+:[0-9a-f ]*', text)
        m = re.search(r'test channel ran (\d+) calls(?: in (\d+) ms)?[^\n]*', text)
        ran = m.group(0) if m else ''
        if total in acks or (ran and errs):
            last = time.time() - t0
            break
        time.sleep(0.2)
    line = '%-42s pace %-8s tx %-2s seg %4d: %d calls, %d answered, %d errors, last answer after %s s  %s%s' % (
        label, pace, tx if tx is not None else '-', seg, total, len(acks), len(errs), '%.1f' % last if last else '>30', ran,
        ('  first error: ' + errs[0]) if errs else '')
    print(line, flush=True)
    if out:
        with open(out, 'a') as f:
            f.write('### %s\n%s\n' % (line, '\n'.join(new)))
    return line


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('picture')
    ap.add_argument('--pace', default='ack 300')
    ap.add_argument('--tx', type=int, choices=(0, 1, 4))
    ap.add_argument('--seg', type=int, default=438)
    ap.add_argument('--size', default='248x116')
    ap.add_argument('--colours', type=int, default=8)
    ap.add_argument('--xy', default='0,0')
    ap.add_argument('--table', action='store_true')
    ap.add_argument('--gap', type=float, default=3.0, help='seconds between table runs')
    ap.add_argument('--out', help='append the log lines of each run to this file (keep it in BACKUP/)')
    ap.add_argument('--host', default=C.DEFAULT_HOST)
    a = ap.parse_args()
    hu = C.HeadUnit(a.host)
    try:
        runs = TABLE if a.table else [('', a.pace, a.tx, a.seg)]
        for k, (label, pace, tx, seg) in enumerate(runs):
            if k:
                time.sleep(a.gap)
            one(hu, a.picture, pace, tx, seg, a.size, a.colours, a.xy, a.out, label)
    finally:
        hu.close()


if __name__ == '__main__':
    main()
