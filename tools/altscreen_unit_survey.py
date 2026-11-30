#!/usr/bin/env python3
"""altscreen_unit_survey.py: what the head unit offers for decoding the cluster stream there (read-only; runs on the computer).

Stage 3 of the CarPlay cluster stream (AGENTS.md, "CarPlay alternate-screen probe"): the probe leaves plain H.264 in
/dev/shmem/cluster.h264; to show it on the HUD without a computer, the unit must decode it and read the pixels back. This tool
copies the libraries that could do that into BACKUP/unit-survey-<time>/ (car data, gitignored: never commit them) and reports,
from their dynamic symbols, which of the needed functions exist:
  libscreen       screen_create_context / _window_type (an off-screen window), screen_get_window_property_pv (its buffers),
                  screen_get_buffer_property_pv (SCREEN_PROPERTY_POINTER: the pixels), screen_read_window (a copy of a window)
  mm-renderer     mmr_connect, mmr_context_create, mmr_output_attach ("screen:" output), mmr_input_attach (a file), mmr_play
  the decoders    the OMAP hardware decoder plug-in, the CarPlay video path (libconn_carplay_video_mmr.so)
It also lists the screen and mm-renderer processes and the shared-memory files. Nothing on the head unit is written or started.

  python3 tools/altscreen_unit_survey.py [--host root@169.254.199.99]
"""
import argparse
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hud_c05 import DEFAULT_HOST, HeadUnit  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIND = ('for d in /lib /usr/lib /opt/lib /opt/conn/lib /opt/mm/lib /proc/boot /usr/lib/graphics/omap5430 /lib/dll /lib/dll/mmedia '
        '/usr/lib/mmedia /opt/conn/lib/carplay /opt/conn/lib/carplay/devctrl; do [ -d $d ] && ls $d 2>/dev/null | '
        'grep -i -e libscreen -e libmmrndclient -e libmmrenderer -e mmr -e ivahd -e screen_writer -e video_mmr -e libWFD '
        '-e libEGL -e libGLES | while read f; do echo $d/$f; done; done')
WANT = {
    'libscreen': ['screen_create_context', 'screen_create_window_type', 'screen_create_window', 'screen_get_context_property_pv',
                  'screen_get_window_property_pv', 'screen_get_buffer_property_pv', 'screen_read_window', 'screen_read_display',
                  'screen_create_window_buffers', 'screen_create_pixmap', 'screen_get_pixmap_property_pv'],
    'mm-renderer': ['mmr_connect', 'mmr_context_create', 'mmr_output_attach', 'mmr_input_attach', 'mmr_play', 'mmr_stop',
                    'mmr_output_parameters', 'strm_dict_new'],
}


def symbols(path):
    od = shutil.which('llvm-objdump') or subprocess.run(['xcrun', '-f', 'llvm-objdump'], capture_output=True,
                                                         text=True).stdout.strip()
    r = subprocess.run([od, '-T', path], capture_output=True, text=True)
    return {line.split()[-1] for line in r.stdout.splitlines() if ' DF ' in line}  # defined functions only


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--host', default=DEFAULT_HOST)
    a = ap.parse_args(argv)
    out = os.path.join(ROOT, 'BACKUP', 'unit-survey-' + time.strftime('%Y%m%d-%H%M%S'))
    os.makedirs(os.path.join(out, 'files'))
    hu = HeadUnit(a.host)
    lines = []
    try:
        files = [f for f in hu.omap(FIND).split() if f.startswith('/')]
        for f in files:
            data = hu.omap('cat ' + f).encode('latin1')
            dst = os.path.join(out, 'files', f.lstrip('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, 'wb') as fh:
                fh.write(data)
            lines.append('%-70s %8d bytes' % (f, len(data)))
        lines.append('')
        lines.append('== processes')
        lines.append(hu.omap('pidin -f an 2>/dev/null | grep -i -e screen -e mm-renderer -e mmrender -e carplay -e Connectivity'
                             ' | head -20'))
        lines.append('== /dev/shmem')
        lines.append(hu.omap('ls -l /dev/shmem 2>/dev/null | head -60'))
        lines.append('== /dev/screen, /dev/mmr')
        lines.append(hu.omap('ls /dev/screen /dev/mmr* /pps/services/multimedia 2>&1 | head -30'))
    finally:
        hu.close()
    lines.append('== functions found (dynamic symbols of the copies)')
    have = {}
    for f in files:
        p = os.path.join(out, 'files', f.lstrip('/'))
        try:
            have[f] = symbols(p)
        except Exception as e:
            lines.append('%s: %s' % (f, e))
    for group, names in WANT.items():
        lines.append(group + ':')
        for n in names:
            where = [os.path.basename(f) for f, s in have.items() if n in s]
            lines.append('  %-34s %s' % (n, ', '.join(where) if where else '-'))
    rep = '\n'.join(lines) + '\n'
    with open(os.path.join(out, 'report.txt'), 'w') as fh:
        fh.write(rep)
    print(rep)
    print('report:', os.path.join(out, 'report.txt'), '(car data: keep it out of git)')


if __name__ == '__main__':
    main()
