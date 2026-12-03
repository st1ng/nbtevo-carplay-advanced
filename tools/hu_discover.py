#!/usr/bin/env python3
"""hu_discover.py: read-only look at the head unit for the live tests that need to know where things are (runs on the computer).

  python3 tools/hu_discover.py [--host root@169.254.199.99] [--no-fetch]

What it looks at (nothing on the head unit is written, started or stopped):
  now playing    mm-ipod's PPS folder (/var/iap/pps) and /pps: the objects and their keys (title / artist / album / artwork names);
                 picture files that look like artwork in the RAM and temporary folders (name, size, time)
  second screen  the CarPlay libraries (/opt/conn/lib/carplay), the carplay.ini in use, the running Connectivity / mm-ipod with their
                 arguments, the QNX screen's windows when its tools are there
Everything goes into BACKUP/discovery-<time>/ (gitignored: it holds car data, e.g. track names; never commit it): report.txt, and with
fetching (the default) copies of the CarPlay libraries and carplay.ini, which are then searched for second-screen keys (alternate /
cluster / instrument screens, displays, view areas), and the PPS objects.
"""
import argparse
import os
import re
import shlex
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hud_c05 import DEFAULT_HOST, HeadUnit  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOOKS = [
    ('system', 'uname -a; date'),
    ('processes', 'pidin -f an 2>/dev/null | grep -i -E "connectivity|mm-ipod|carplay|iap|screen|renderer|mm-renderer" | head -40'),
    ('ipod pps folders', 'ls -lR /var/iap/pps 2>&1 | head -200'),
    ('pps services', 'ls -l /pps /pps/services /pps/services/multimedia /pps/services/multimedia/renderer 2>&1 | head -120'),
    ('pps objects with media words', 'for f in $(find /var/iap/pps /pps -type f 2>/dev/null | head -400); do case "$f" in *[Nn]ow*|*[Pp]lay*|*[Tt]rack*|*[Mm]edia*|*[Aa]rt*|*[Mm]etadata*|*[Ss]ong*) echo "== $f"; head -c 1500 "$f"; echo;; esac; done 2>&1 | head -400'),
    ('artwork-like files', 'for d in /var/iap /dev/shmem /tmp /var/tmp /var/opt/conn; do find $d \\( -name "*.jpg" -o -name "*.jpeg" -o -name "*.png" -o -name "*.bmp" -o -name "*[Aa]rt*" -o -name "*[Cc]over*" \\) 2>/dev/null | head -40; done | while read f; do ls -l "$f"; done 2>&1 | head -80'),
    ('carplay libraries', 'ls -lR /opt/conn/lib/carplay 2>&1 | head -80'),
    ('carplay.ini files', 'for f in $(find /opt/conn /var/opt/conn /etc -name "carplay*.ini" 2>/dev/null); do echo "== $f"; cat "$f"; done 2>&1'),
    ('screen windows', '(/usr/bin/screeninfo 2>/dev/null || /usr/sbin/screeninfo 2>/dev/null || ls -l /dev/screen 2>/dev/null) | head -80'),
]
FETCH = ['/opt/conn/lib/carplay/devctrl/libconn_carplay.so']
KEYS = re.compile(rb'(?i)(alt.?screen|alternate|cluster|instrument|secondary.?(screen|display)|displays|view.?areas?|viewarea|'
                  rb'screens?\[|screen.?uuid|\[screen|WindowName|VideoURL|NativeWindow|PPSServicePath|MaxFPS|uiAlt|altVideo|'
                  rb'primaryInputDevice|features|showsInstruments|adjacentViewAreas|safeArea|viewAreaStatusBar|focusTransfer|'
                  rb'InstrumentCluster|Dashboard|heightPixels|widthPixels|uuid)')


def strings(path, n=5):
    data = open(path, 'rb').read()
    for m in re.finditer(rb'[\x20-\x7e]{%d,}' % n, data):
        yield m.group()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--host', default=DEFAULT_HOST)
    ap.add_argument('--no-fetch', action='store_true')
    a = ap.parse_args()
    out = os.path.join(ROOT, 'BACKUP', 'discovery-' + time.strftime('%Y%m%d-%H%M%S'))
    os.makedirs(out)
    hu = HeadUnit(a.host)
    rep = open(os.path.join(out, 'report.txt'), 'w')
    try:
        for title, cmd in LOOKS:
            text = hu.omap(cmd)
            rep.write('######## %s\n$ %s\n%s\n' % (title, cmd, text))
            print('%-30s %6d bytes' % (title, len(text)))
        if not a.no_fetch:
            # the carplay libraries listed, plus the fixed ones
            libs = hu.omap('find /opt/conn/lib/carplay -name "*.so*" 2>/dev/null; '
                           'find /opt/conn /var/opt/conn /etc -name "carplay*.ini" 2>/dev/null').split()
            for path in sorted(set(FETCH + libs)):
                data = subprocess.run(['ssh', '-o', 'LogLevel=ERROR', '-o', 'ControlPath=' + hu.sock, '-o', 'BatchMode=yes', a.host,
                                       hu.on + '/bin/cat ' + shlex.quote(path)], capture_output=True).stdout
                if not data:
                    continue
                local = os.path.join(out, 'files', path.lstrip('/'))
                os.makedirs(os.path.dirname(local), exist_ok=True)
                with open(local, 'wb') as f:
                    f.write(data)
                hits = sorted({s.decode('latin1') for s in strings(local) if KEYS.search(s)})
                rep.write('######## second-screen words in %s (%d bytes)\n%s\n' % (path, len(data), '\n'.join(hits[:300])))
                print('%-30s %6d bytes, %d matching strings' % (os.path.basename(path), len(data), len(hits)))
    finally:
        rep.close()
        hu.close()
    print('report: %s/report.txt (car data: keep it out of git)' % out)


if __name__ == '__main__':
    main()
