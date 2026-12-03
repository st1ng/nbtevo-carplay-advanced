#!/usr/bin/env python3
"""altscreen_live.py: the CarPlay cluster map (stream 111) on the F54 HUD as C05 pictures, through the computer.

The probe in Connectivity (alt_screen "... 2 1 2 <MB>", src/altscreen.h) decrypts the iPhone's cluster stream on the unit and
keeps /dev/shmem/cluster.h264: the parameter sets and every picture since the last keyframe, plain Annex-B. Every --every
seconds this tool copies that file, decodes its newest picture (ffmpeg), scales it into --size (the width a multiple of 4) and
draws it with tools/hud_c05.py --f54 (junction view 0x13 under frame 3), only when it changed. Without cluster.h264 (an older
probe) it uses /dev/shmem/altscreen.raw and .key (tools/altscreen_decode.py).

  python3 tools/altscreen_live.py [--every 5] [--size 152x116] [--colours 16] [--count N]       live, on the head unit
  python3 tools/altscreen_live.py --local RAW KEY --out DIR [--count 1]                          offline: pictures + batches
  python3 tools/altscreen_live.py --plain H264 --out DIR [--count 1]                             into DIR, nothing sent
Needs ffmpeg, Pillow and cryptography on the computer. A stream file stops growing at the probe's size limit (sixth number of
alt_screen, MB): the picture then stays the last one kept.
"""
import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import altscreen_decode as dec  # noqa: E402
import hud_c05 as hud  # noqa: E402


def newest_picture(raw, key, work, plain=None):
    """the newest decodable picture of the stream (or of plain Annex-B H.264) as a PNG path, or None"""
    if plain is not None:
        codec, data, st = ('h265' if plain[4:5] and (plain[4] >> 1 & 0x3f) == 32 else 'h264'), plain, \
            {'frames': plain.count(b'\x00\x00\x00\x01'), 'bad': 0}
    else:
        codec, data, st = dec.decode(raw, key)
    if not data or not st['frames']:
        return None, st
    es = os.path.join(work, 'cluster.' + ('hevc' if codec == 'h265' else 'h264'))
    with open(es, 'wb') as f:
        f.write(data)
    png = os.path.join(work, 'newest.png')
    r = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'hevc' if codec == 'h265' else 'h264', '-i', es, '-update', '1',
                        png], capture_output=True)
    return (png if r.returncode == 0 and os.path.exists(png) else None), st


def fit(path, box):
    """the picture scaled to fit box, its width rounded down to a multiple of 4"""
    from PIL import Image
    im = Image.open(path).convert('RGBA')
    bw, bh = box
    s = min(bw / im.width, bh / im.height)
    w, h = max(4, int(im.width * s) // 4 * 4), max(1, int(im.height * s))
    return im.resize((w, h), Image.LANCZOS)


def hud_args(a):
    # x / y are signed 16-bit on the HUD (car 2026-12-02: x = -158 puts the picture at the left edge of the whole HUD)
    xy = ','.join(str(int(v) & 0xFFFF) for v in a.xy.split(','))
    ns = argparse.Namespace(handle=None, f54=True, fmt=None, seg=a.seg, xy=xy, colours=a.colours, alpha=0, order='abgr',
                            inst=0, tx=None, clear=True, visible=True, gap=0, pace=a.pace)
    hud.defaults(ns)
    return ns


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--every', type=float, default=5.0)
    ap.add_argument('--size', type=hud.wh, default=(152, 116))
    ap.add_argument('--xy', default='0,0', help='picture position, signed: "-158,0" with --size 408x120 fills the F54 HUD')
    ap.add_argument('--colours', type=int, default=16)
    ap.add_argument('--count', type=int, default=0)
    ap.add_argument('--seg', type=int, help='data bytes a call (default 118: the older plugin cuts calls at 128 bytes; '
                    'up to 438 with test channel v2)')
    ap.add_argument('--pace', default='ack 200', help='the plugin\'s pacing: "ack <timeout ms>" (default) or a fixed pause in ms')
    ap.add_argument('--host', default=hud.DEFAULT_HOST)
    ap.add_argument('--local', nargs=2, metavar=('RAW', 'KEY'))
    ap.add_argument('--plain', metavar='H264')
    ap.add_argument('--out')
    a = ap.parse_args(argv)
    if (a.local or a.plain) and not a.out:
        sys.exit('--local / --plain need --out (nothing is sent without the head unit)')
    ha = hud_args(a)
    hu = None if a.local or a.plain else hud.HeadUnit(a.host)
    work = tempfile.mkdtemp(prefix='altlive.')
    last, n, key = None, 0, None
    try:
        while True:
            t0 = time.time()
            plain = None
            if a.plain:
                plain, raw, kf = open(a.plain, 'rb').read(), b'', b'-' * 32
            elif a.local:
                raw, kf = open(a.local[0], 'rb').read(), open(a.local[1], 'rb').read()
            else:
                plain = hu.omap('cat /dev/shmem/cluster.h264 2>/dev/null').encode('latin1') or None
                raw = b'' if plain else hu.omap('cat /dev/shmem/altscreen.raw').encode('latin1')
                kf = b'-' * 32 if plain else key or hu.omap('cat /dev/shmem/altscreen.key').encode('latin1')
            if len(kf) >= 32:
                key = kf
                png, st = newest_picture(raw, key[:32], work, plain)
                if png:
                    im = fit(png, a.size)
                    im2, data, c, b = hud.build(im, ha)
                    h = hashlib.sha1(data).hexdigest()
                    tag = '%d bytes, %d frames, %d bad: %dx%d picture, %d calls' % (len(plain or raw), st['frames'], st['bad'],
                                                                                     im.width, im.height, len(c))
                    if h != last:
                        if a.out:
                            os.makedirs(a.out, exist_ok=True)
                            im.save(os.path.join(a.out, 'hud-%03d.png' % n))
                            hud.write(b, os.path.join(a.out, 'hud-%03d.batch' % n), data, ha.order, True)
                        if hu:
                            for t in b:
                                hu.push(t)
                        last = h
                        print('drawn:', tag)
                    else:
                        print('same picture:', tag)
                else:
                    print('no picture yet: %d bytes, %d frames, %d not authenticated' % (len(raw), st['frames'], st['bad']))
            else:
                print('no key yet (/dev/shmem/altscreen.key): is stream 111 taken?')
            n += 1
            if a.count and n >= a.count:
                break
            time.sleep(max(0.0, a.every - (time.time() - t0)))
    except KeyboardInterrupt:
        pass
    finally:
        if hu:
            hu.close()


if __name__ == '__main__':
    main()
