#!/usr/bin/env python3
"""hud_gauge.py: simple gauges (speed, rpm) as F54 HUD pictures, their C05 size, and an fps test in the car.

  python3 tools/hud_gauge.py sizes [-o DIR]         every gauge style at its sizes, worst-case values: coded bytes (F54 16-bit RLE,
                                                    tools/hud_c05.py --f54), calls of 2002 / 438 bytes; a contact sheet DIR/gauges.png
  python3 tools/hud_gauge.py render <style> <value> [--size WxH] -o pic.png     one picture (styles: speed, rpm-bar, rpm-arc, combo)
  python3 tools/hud_gauge.py fps <style> [--size WxH] [--frames 40] [--tx 1] [--seg 2002] [--pace "ack 300"] [--xy X,Y]
                                                    the fps test through the plugin's test channel: <frames> pictures with a
                                                    changing value, one batch each, sent one after the other (the next only after
                                                    the plugin's done mark); prints frames a second and ms a frame (the plugin's
                                                    "test channel ran N calls in M ms" lines). Car data (log copy) in BACKUP/.
  python3 tools/hud_gauge.py frames <style> [--size WxH] [--frames 40] -o frames.bgra   the same pictures as raw BGRA, one after the
                                                    other (for clusterhud: tools/car_session.py fps)

Drawn without anti-aliasing (one colour per shape): the RLE runs stay long, which is what keeps a gauge small. Black is the
background (the HUD shows nothing there). The C05 data is [w u16][h u16] + the runs; a call carries up to 2002 of it with a
10-byte header (one MOST High block, tx 1), or 438 on the control channel.
"""
import argparse
import math
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hud_c05 as C  # noqa: E402

WHITE, ORANGE, GREY, RED, GREEN = (252, 252, 252, 255), (252, 92, 0, 255), (84, 92, 96, 255), (252, 32, 32, 255), (152, 252, 0, 255)
BLACK = (0, 0, 0, 255)
STYLES = {  # style: (default size, sizes for the table, the worst-case value)
    'speed': ((120, 56), [(80, 40), (120, 56), (160, 72)], 188),
    'rpm-bar': ((248, 28), [(160, 20), (248, 28)], 6800),
    'rpm-arc': ((120, 72), [(96, 60), (120, 72)], 6800),
    'combo': ((248, 116), [(248, 72), (248, 116)], (188, 6800)),
    # lean: what one 2002-byte call holds (few colour edges a row, few rows)
    'rpm-seg10': ((248, 12), [(248, 12), (248, 20)], 6800),
    'rpm-solid': ((248, 16), [(248, 16), (248, 28)], 6800),
    'combo-lean': ((248, 56), [(248, 56), (248, 64)], (188, 6800)),
}


def font(px):
    from PIL import ImageFont
    for f in ('/System/Library/Fonts/Supplemental/Arial Bold.ttf', '/System/Library/Fonts/Supplemental/Arial.ttf',
              '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'):
        if os.path.exists(f):
            return ImageFont.truetype(f, px)
    return ImageFont.load_default()


def canvas(w, h):
    from PIL import Image, ImageDraw
    im = Image.new('RGBA', (w, h), BLACK)
    d = ImageDraw.Draw(im)
    d.fontmode = '1'  # no anti-aliasing
    return im, d


def text_right(d, x, y, s, f, fill):
    b = d.textbbox((0, 0), s, font=f)
    d.text((x - (b[2] - b[0]) - b[0], y - b[1]), s, font=f, fill=fill)


def speed(w, h, v, d=None, x0=0, y0=0):
    im = None
    if d is None:
        im, d = canvas(w, h)
    big, small = font(int(h * 0.82)), font(max(9, int(h * 0.26)))
    unit_w = int(w * 0.30)
    text_right(d, x0 + w - unit_w - 2, y0 + int(h * 0.08), '%d' % v, big, WHITE)
    d.text((x0 + w - unit_w + 2, y0 + h - int(h * 0.36)), 'km/h', font=small, fill=GREY)
    return im


def rpm_solid(w, h, rpm, d=None, x0=0, y0=0, top=7000, red=6000):
    """one filled bar (orange, red past the red line) and a thin grey track: 2-4 colour edges a row"""
    im = None
    if d is None:
        im, d = canvas(w, h)
    fill = int(w * min(rpm, top) / top) & ~1
    rl = int(w * red / top) & ~1
    d.rectangle([x0, y0 + h - 2, x0 + w - 1, y0 + h - 1], fill=GREY)
    if fill > 0:
        d.rectangle([x0, y0, x0 + min(fill, rl) - 1, y0 + h - 1], fill=ORANGE)
    if fill > rl:
        d.rectangle([x0 + rl, y0, x0 + fill - 1, y0 + h - 1], fill=RED)
    return im


def rpm_bar(w, h, rpm, d=None, x0=0, y0=0, top=7000, red=6000, seg=20):
    im = None
    if d is None:
        im, d = canvas(w, h)
    gap = 2
    sw = ((w - gap * (seg - 1)) // seg) & ~1  # even widths and places: the HUD's pixel pairs stay whole
    for k in range(seg):
        at = (k + 1) * top / seg
        on = rpm >= at - top / seg / 2
        col = (RED if at > red else ORANGE) if on else GREY
        x = x0 + k * (sw + gap)
        if on:
            d.rectangle([x, y0, x + sw - 1, y0 + h - 1], fill=col)
        else:
            d.rectangle([x, y0 + h - 3, x + sw - 1, y0 + h - 1], fill=col)
    return im


def rpm_arc(w, h, rpm, top=7000, red=6000):
    im, d = canvas(w, h)
    cx, cy, r = w // 2, h - 4, min(w // 2, h) - 4
    d.arc([cx - r, cy - r, cx + r, cy + r], 180, 360, fill=GREY, width=3)
    d.arc([cx - r, cy - r, cx + r, cy + r], 180 + 180 * red / top, 360, fill=RED, width=3)
    for k in range(8):
        a = math.pi * (1 + k / 7.0)
        d.line([cx + (r - 8) * math.cos(a), cy + (r - 8) * math.sin(a), cx + r * math.cos(a), cy + r * math.sin(a)], fill=WHITE, width=2)
    a = math.pi * (1 + min(rpm, top) / top)
    d.line([cx, cy, cx + (r - 4) * math.cos(a), cy + (r - 4) * math.sin(a)], fill=ORANGE, width=3)
    f = font(int(h * 0.26))
    text_right(d, cx + int(w * 0.18), cy - int(h * 0.40), '%d' % (rpm // 100 * 100), f, WHITE)
    return im


def combo_lean(w, h, v):
    s, rpm = v
    im, d = canvas(w, h)
    bar_h = 10
    speed(int(w * 0.6) & ~3, h - bar_h - 4, s, d, 0, 0)
    rpm_solid(w, bar_h, rpm, d, 0, h - bar_h)
    return im


def combo(w, h, v):
    s, rpm = v
    im, d = canvas(w, h)
    bar_h = max(12, h // 5)
    speed(w - 20, h - bar_h - 6, s, d, 0, 0)
    rpm_bar(w, bar_h, rpm, d, 0, h - bar_h)
    return im


def render(style, v, w, h):
    return {'speed': speed, 'rpm-bar': rpm_bar, 'rpm-arc': rpm_arc, 'combo': combo, 'combo-lean': combo_lean, 'rpm-solid': rpm_solid,
            'rpm-seg10': lambda w, h, v: rpm_bar(w, h, v, seg=10)}[style](w, h, v)


def coded(im):
    w, h = im.size
    if w % 4:
        raise ValueError('width must be a multiple of 4')
    pv = im.load()
    return C.rle16(w, h, lambda i, j: C.px16(*pv[i, j]))


def calls(n, seg):
    return -(-n // seg)


def values(style, k, frames):
    """a frame's value: speed 0..188, rpm 800..6800 and back"""
    t = k / max(1, frames - 1)
    tri = 1 - abs(2 * t - 1)
    s, r = int(30 + 158 * tri), int(800 + 6000 * tri)
    return (s, r) if style.startswith('combo') else (s if style == 'speed' else r)


def cmd_sizes(a):
    from PIL import Image, ImageDraw
    rows, tiles = [], []
    for style, (_, sizes, worst) in STYLES.items():
        for w, h in sizes:
            im = render(style, worst, w, h)
            n = len(coded(im))
            # the spread over a sweep of values (the size depends on the digits / the bar)
            ns = [len(coded(render(style, values(style, k, 9), w, h))) for k in range(9)]
            rows.append((style, w, h, n, min(ns), max(ns), w * h * 2))
            tiles.append((style, w, h, im))
    print('%-8s %8s %7s %9s %10s %8s %8s' % ('style', 'size', 'raw', 'coded', 'sweep', '2002-calls', '438-calls'))
    for style, w, h, n, lo, hi, raw in rows:
        print('%-8s %4dx%-3d %7d %9d %4d..%-5d %8d %8d%s' % (style, w, h, raw, n, lo, hi, calls(hi, 2002), calls(hi, 438),
                                                         '   fits one 2002 call' if hi <= 2002 else ''))
    pad, scale = 8, 2
    W = max(w for _, w, _, _ in tiles) * scale + 2 * pad
    H = sum(h * scale + 28 for _, _, h, _ in tiles) + pad
    sheet = Image.new('RGB', (W, H), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    y = pad
    for (style, w, h, im), r in zip(tiles, rows):
        d.text((pad, y), '%s %dx%d: %d bytes coded (sweep %d..%d) -> %d call(s) of 2002' % (style, w, h, r[3], r[4], r[5],
                                                                                         calls(r[5], 2002)), fill=(220, 220, 220))
        y += 16
        sheet.paste(im.convert('RGB').resize((w * scale, h * scale), Image.NEAREST), (pad, y))
        y += h * scale + 12
    os.makedirs(a.out or '.', exist_ok=True)
    p = os.path.join(a.out or '.', 'gauges.png')
    sheet.save(p)
    print('contact sheet:', p)


def cmd_render(a):
    w, h = a.size or STYLES[a.style][0]
    if a.style.startswith('combo') and ',' not in a.value:
        sys.exit('%s takes speed,rpm (e.g. 188,6800)' % a.style)
    v = tuple(int(x) for x in a.value.split(',')) if a.style.startswith('combo') else int(a.value)
    im = render(a.style, v, w, h)
    im.save(a.o)
    print('%s %dx%d value %s: %d bytes coded, %d call(s) of 2002, %d of 438' % (a.style, w, h, a.value, len(coded(im)),
                                                                                  calls(len(coded(im)), 2002), calls(len(coded(im)), 438)))


def cmd_frames(a):
    w, h = a.size or STYLES[a.style][0]
    with open(a.o, 'wb') as f:
        for k in range(a.frames):
            im = render(a.style, values(a.style, k, a.frames), w, h)
            r, g, b, al = im.split()
            from PIL import Image
            f.write(Image.merge('RGBA', (b, g, r, al)).tobytes())
    print('%d frames of %dx%d BGRA in %s' % (a.frames, w, h, a.o))


def cmd_fps(a):
    w, h = a.size or STYLES[a.style][0]
    x, y = (int(v) for v in a.xy.split(','))
    hu = C.HeadUnit(a.host)
    log0 = int((hu.omap("grep -c '^' /dev/shmem/carplaymenu.log").strip() or '0').split()[0])
    sizes, t0 = [], time.time()
    try:
        for k in range(a.frames):
            im = render(a.style, values(a.style, k, a.frames), w, h)
            data = coded(im)
            sizes.append(len(data))
            c = C.calls(C.F54_HANDLE, x, y, data, 0x83, a.seg)
            after = C.F54_SHOW if k == 0 else []
            for b in C.batches(c, C.F54_HANDLE, 0, a.tx, True, False, 0, limit=60000, after=after, pace=a.pace):
                hu.omap('rm -f /dev/shmem/carplaymenu-hudcmd.done')
                hu.push(b)
                tw = time.time()
                while hu.omap('[ -f /dev/shmem/carplaymenu-hudcmd.done ] && echo y').strip() != 'y' and time.time() - tw < 15:
                    time.sleep(0.05)
        total = time.time() - t0
        log = hu.omap('cat /dev/shmem/carplaymenu.log').splitlines()[log0:]
    finally:
        hu.close()
    ran = [(int(m.group(1)), int(m.group(2))) for m in (re.search(r'test channel ran (\d+) calls in (\d+) ms', l) for l in log) if m]
    errs = [l for l in log if re.search(r'fkt c05 op [9f] ', l)]
    unit_ms = sum(ms for _, ms in ran)
    print('%s %dx%d, tx %s, seg %d, %s: %d frames, coded %d..%d bytes (%d..%d calls a frame)' % (
        a.style, w, h, a.tx, a.seg, a.pace, a.frames, min(sizes), max(sizes), calls(min(sizes), a.seg), calls(max(sizes), a.seg)))
    print('  on the computer: %.1f s = %.2f fps (with SSH round trips)' % (total, a.frames / total))
    if ran:
        print('  the plugin: %d batches, %d ms in all = %.2f fps, %.0f ms a frame (the cluster\'s answers only)' % (
            len(ran), unit_ms, 1000.0 * len(ran) / max(1, unit_ms), unit_ms / float(len(ran))))
    print('  errors: %d%s' % (len(errs), (': ' + errs[0][:120]) if errs else ''))
    if a.out:
        with open(a.out, 'a') as f:
            f.write('### fps %s %dx%d tx %s seg %d %s: %.2f fps computer, %s\n%s\n' % (
                a.style, w, h, a.tx, a.seg, a.pace, a.frames / total, ran, '\n'.join(log)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('sizes')
    p.add_argument('-o', '--out')
    p = sub.add_parser('render')
    p.add_argument('style', choices=sorted(STYLES))
    p.add_argument('value')
    p.add_argument('--size', type=C.wh)
    p.add_argument('-o', required=True)
    p = sub.add_parser('frames')
    p.add_argument('style', choices=sorted(STYLES))
    p.add_argument('--size', type=C.wh)
    p.add_argument('--frames', type=int, default=40)
    p.add_argument('-o', required=True)
    p = sub.add_parser('fps')
    p.add_argument('style', choices=sorted(STYLES))
    p.add_argument('--size', type=C.wh)
    p.add_argument('--frames', type=int, default=40)
    p.add_argument('--tx', type=int, choices=(0, 1, 4), default=1)
    p.add_argument('--seg', type=int, default=2002)
    p.add_argument('--pace', default='ack 300')
    p.add_argument('--xy', default='0,0')
    p.add_argument('--out', help='append the log lines (keep it in BACKUP/)')
    p.add_argument('--host', default=C.DEFAULT_HOST)
    a = ap.parse_args()
    C.need_pil()
    {'sizes': cmd_sizes, 'render': cmd_render, 'frames': cmd_frames, 'fps': cmd_fps}[a.cmd](a)


if __name__ == '__main__':
    main()
