#!/usr/bin/env python3
"""hud_c05.py: pictures on the cluster's MOST HUDTerminal as ImageAddBitmap (C05) calls, through the plugin's test channel (hud.h
runCmds, version 2). Runs on the computer; the head unit only gets the finished calls.

C05, as the cluster firmware takes it (found on the 6WB in emulation; the car's limits are what the live tests find out):
  each call   [handle u16][x u16][y u16][format u8][segment no u8, from 1][segments u8][00] + that segment's share of the data
  the data    [width u16][height u16] + the pixels, row by row, run-length coded:
                0x80 | n, then one pixel: that pixel n times (2..127)       n, then n pixels as they are (1..127)
              4 bytes a pixel (default order A, B, G, R; alpha 0 = nothing drawn), runs never cross a row, padded to 8 bytes
  format      0x81 on the 6WB (default); the MINI digital cluster answered only 0x83 / 0x03 (--fmt)

--f54: the MINI F54 HUD (and the MINI digital cluster), as seen in the car (2026-11-30) and in emulation:
  the data    [width u16][height u16] + 16-bit run-length pixels: c = 0x80 | (n - 1), one pixel (a run of n, 1..128), or n - 1, then
              n pixels; one stream over all rows, no padding but to 4 bytes; every 4 bytes reversed (the decoder reads 32-bit words)
  a pixel     big-endian ARGB1555: bit 15 set, then red, green, blue from the high bits (car: mixed colours); opaque (no alpha,
              no colour key: transparent pixels are sent black); each pair of neighbouring pixels pre-swapped (the HUD swaps them)
  the place   junction view 0x13 (frame 3), format 0x83, width a multiple of 4; x, y are ignored; drawn past the 250 x 116 box.
              --visible: SetVisibility 1 off, 0x10 and 0x13 on, SwitchVisibility 0x14 -> 0x13 (on buffer 5 nothing showed)
  calls       --seg 118 by default (128-byte calls: an older plugin's test channel cuts every call there; v2 takes up to 438), and
              batches of at most 8000 characters (the same plugin ran only the first ~8 KB of a batch)

  python3 tools/hud_c05.py encode <picture> [options] -o <batch>     the test channel batch (and <batch>.png: what the cluster should show)
  python3 tools/hud_c05.py pattern <solid|checker|bands|gradient|frame> <w>x<h> [options] -o <batch>
  python3 tools/hud_c05.py card --cover <picture> --title T [--artist A] <w>x<h> [options] -o <batch>   "now playing": the cover as
                         the picture, "T - A" as the HUD's street text (SetText 210 on --street, default 2; --coding auto | utf16 |
                         latin | utf8); --drawn draws the texts into the picture instead
  python3 tools/hud_c05.py push <batch> [--host root@169.254.199.99]    copy it into the test channel on hu-omap (waits while busy)
  python3 tools/hud_c05.py show <picture> [options]                     encode + push
  python3 tools/hud_c05.py loop --source <file | "command"> --every 5 [options]   re-encode and push whenever the picture changed
  python3 tools/hud_c05.py stats <picture> [options]                    sizes only: bytes, segments, test channel batches

options: --handle N (picture surface, default 5)  --xy X,Y (default 0,0)  --size WxH (scale first)  --colours N (posterize to N
colours, no dithering: runs stay long; 0 = as it is)  --alpha N (alpha below N = transparent, default 110)  --fmt 0x81  --order abgr
(byte order of a pixel: abgr, argb, rgba, bgra)  --seg 200 (data bytes per call, at most 2002; older plugins 438)  --tx 0|1|4 (1: each call one MOST High message)  --inst 0|2 (82/00 or 82/02)
--clear (ImageRemoveAllItems 220 on the handle first)  --visible (SetVisibility 204 on afterwards)  --gap MS (between calls, default 0:
the plugin waits 20 ms after each)  --pace "ack <ms>" | <ms> (the plugin's pacing, "#pace" line: each call waits for the cluster's
answer, or a fixed pause; --f54's default "ack 200"; plugins before it ignore the line and keep 20 ms)

The head unit: SSH lands on hu-jacinto; the test channel is on hu-omap (on -f hu-omap), as the installer does. The password is the
installer's (CPA_SSH_PASSWORD overrides; empty = ssh asks). Needs Pillow for pictures (python3 -m pip install pillow).
"""
import argparse
import hashlib
import os
import shlex
import subprocess
import sys
import tempfile
import time

CMD = '/dev/shmem/carplaymenu-hudcmd'
CMD_BYTES = 60000          # one batch's text (the plugin reads up to 65535)
MAX_SEG = 2002             # one MOST High block (2012 bytes with the C05 header; the plugin's kCmdData is 2048 since
                           # the car-session build; older plugins take 438)
DEFAULT_HOST = 'root@169.254.199.99'
DEFAULT_PASSWORD = 'ts&SK412'  # the head unit's root login, as in carplay-advanced.sh
ORDERS = {'abgr': (3, 2, 1, 0), 'argb': (3, 0, 1, 2), 'rgba': (0, 1, 2, 3), 'bgra': (2, 1, 0, 3)}   # indexes into (r, g, b, a)


# ---------------------------------------------------------------------------------------------------------------- the coding
def rle(width, height, px):
    """px(i, j) -> 4 bytes; the C05 data: [w][h] + run-length rows, padded to 8 bytes"""
    d = bytearray([width >> 8, width & 255, height >> 8, height & 255])
    for j in range(height):
        row = [bytes(px(i, j)) for i in range(width)]
        i = 0
        while i < width:
            n = 1
            while i + n < width and row[i + n] == row[i] and n < 127:
                n += 1
            if n >= 2:
                d.append(0x80 | n)
                d += row[i]
                i += n
                continue
            n = 1
            while i + n < width and n < 127 and (i + n + 1 >= width or row[i + n] != row[i + n + 1]):
                n += 1
            d.append(n)
            for q in row[i:i + n]:
                d += q
            i += n
    d += bytes(-len(d) % 8)
    return bytes(d)


def unrle(data):
    """the other way (a check, and the preview): -> (w, h, rows of 4-byte pixels)"""
    w, h = data[0] << 8 | data[1], data[2] << 8 | data[3]
    rows, p = [], 4
    for _ in range(h):
        row = []
        while len(row) < w:
            c = data[p]
            p += 1
            if c & 0x80:
                row += [bytes(data[p:p + 4])] * (c & 0x7F)
                p += 4
            else:
                for _ in range(c):
                    row.append(bytes(data[p:p + 4]))
                    p += 4
        if len(row) != w:
            raise ValueError('row %d: %d pixels, not %d' % (len(rows), len(row), w))
        rows.append(row)
    return w, h, rows


# 16-bit coding (--f54)
def px16(r, g, b, a):
    return 0x8000 if a == 0 else 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3


def rgb16(v):
    return ((v >> 10 & 31) << 3, (v >> 5 & 31) << 3, (v & 31) << 3, 255)


def rev4(d):
    d = bytes(d) + bytes(-len(d) % 4)
    return b''.join(d[i:i + 4][::-1] for i in range(0, len(d), 4))


def rle16(width, height, px):
    """px(i, j) -> a 16-bit pixel; the --f54 C05 data: [w][h] + the 4-byte reversed run-length stream"""
    if width % 4:
        raise ValueError('--f54: the width must be a multiple of 4 (%d)' % width)
    d = bytearray()
    for j in range(height):
        row = [px(i, j) for i in range(width)]
        row = [row[i ^ 1] for i in range(width)]
        i = 0
        while i < width:
            n = 1
            while i + n < width and row[i + n] == row[i] and n < 128:
                n += 1
            if n >= 2:
                d += bytes([0x80 | (n - 1), row[i] >> 8, row[i] & 255])
                i += n
                continue
            n = 1
            while i + n < width and n < 128 and (i + n + 1 >= width or row[i + n] != row[i + n + 1]):
                n += 1
            d.append(n - 1)
            for v in row[i:i + n]:
                d += bytes([v >> 8, v & 255])
            i += n
    return bytes([width >> 8, width & 255, height >> 8, height & 255]) + rev4(d)


def unrle16(data):
    """the other way, as the HUD shows it: -> (w, h, rows of 16-bit pixels)"""
    w, h = data[0] << 8 | data[1], data[2] << 8 | data[3]
    s, rows, p = rev4(data[4:]), [], 0
    for _ in range(h):
        row = []
        while len(row) < w:
            c = s[p]
            p += 1
            n = (c & 0x7F) + 1
            if c & 0x80:
                row += [s[p] << 8 | s[p + 1]] * n
                p += 2
            else:
                row += [s[q] << 8 | s[q + 1] for q in range(p, p + 2 * n, 2)]
                p += 2 * n
        if len(row) != w:
            raise ValueError('row %d: %d pixels, not %d' % (len(rows), len(row), w))
        rows.append([row[i ^ 1] for i in range(w)])
    return w, h, rows


F54_HANDLE, F54_SEG = 0x13, 118
F54_BATCH = int(os.environ.get('CPA_F54_BATCH', 8000))  # the older plugin cuts a batch's text at about 8 KB; v2 takes 60000
F54_SHOW = ['204 000100', '204 001001', '204 001301', '20e 00140013']


def calls(handle, x, y, data, fmt=0x81, seg=200):
    """the C05 calls (hex strings, without the function) for one picture"""
    if not 1 <= seg <= MAX_SEG:
        raise ValueError('--seg must be 1..%d' % MAX_SEG)
    parts = [data[i:i + seg] for i in range(0, len(data), seg)]
    if len(parts) > 255:
        raise ValueError('%d segments: more than 255 (a bigger --seg, a smaller picture or fewer --colours)' % len(parts))
    out = []
    for k, part in enumerate(parts):
        head = bytes([handle >> 8, handle & 255, x >> 8, x & 255, y >> 8, y & 255, fmt, k + 1, len(parts), 0])
        out.append((head + part).hex())
    return out


SET_TEXT, SET_VISIBILITY = 0x210, 0x204
CODINGS = {'utf16': 0, 'latin': 1, 'utf8': 2}


def text_lines(handle, text, coding='auto', fmt=0x81):
    """SetText (210) as the plugin's setText sends it: [handle u16][coding: 00 UTF-16BE, 01 ISO-8859-15, 02 UTF-8][text][end: 00 00
    for UTF-16, else 00], at most 32 characters, then SetVisibility (204) on. "auto": ISO-8859-15 on a 6WB (format 0x81) when every
    character fits, else UTF-16BE (the 6WA and MINI coding)"""
    text = ''.join(c if c.isprintable() and ord(c) <= 0xffff else ' ' for c in text)[:32]
    if coding == 'auto':
        coding = 'latin' if fmt == 0x81 and all(ord(c) <= 0xff or c == '\u20ac' for c in text) else 'utf16'
    if coding not in CODINGS:
        raise ValueError('text coding %r: one of auto, %s' % (coding, ', '.join(sorted(CODINGS))))
    if coding == 'latin':
        body = text.encode('iso8859_15', 'replace').replace(b'?', b' ').rstrip(b' ') + b'\0'
    elif coding == 'utf8':
        body = text.encode('utf-8') + b'\0'
    else:
        body = text.encode('utf-16-be') + b'\0\0'
    d = bytes([handle >> 8, handle & 0xff, CODINGS[coding]]) + body
    return ['%x %s' % (SET_TEXT, d.hex()), '%x %04x01' % (SET_VISIBILITY, handle)]


def batches(c05, handle, inst=0, tx=None, clear=False, visible=False, gap=0, limit=CMD_BYTES, after=(), pace=None):
    """the test channel batches (#v2 ... #end) for a list of C05 calls; more than one when they do not fit one. after: more lines
    (e.g. text_lines) after the picture"""
    head = ['#v2'] + (['#pace ' + pace] if pace else []) + (['tx %d' % tx] if tx is not None else []) + \
        (['@2'] if inst == 2 else [])
    body = (['220 %04x' % handle] if clear else [])
    for k, c in enumerate(c05):
        body.append('c05 ' + c)
        if gap and k + 1 < len(c05):
            body.append('sleep %d' % gap)
    if visible:
        body.append('204 %04x01' % handle)
    body += list(after)
    out, cur, size = [], [], 0
    base = sum(len(s) + 1 for s in head) + 5
    for line in body:
        if cur and base + size + len(line) + 1 > limit:
            out.append(cur)
            cur, size = [], 0
        cur.append(line)
        size += len(line) + 1
    if cur:
        out.append(cur)
    return ['\n'.join(head + b + ['#end']) + '\n' for b in out]


# ---------------------------------------------------------------------------------------------------------------- pictures
def need_pil():
    try:
        from PIL import Image  # noqa: F401
    except ImportError:
        sys.exit('needs Pillow: python3 -m pip install pillow')


def load(path, size=None):
    need_pil()
    from PIL import Image
    im = Image.open(path).convert('RGBA')
    if size:
        im = im.resize(size, Image.LANCZOS)
    return im


def posterize(im, colours, alpha):
    """N colours, no dithering (long runs); alpha thresholded to 0 / 255"""
    from PIL import Image
    a = im.getchannel('A').point(lambda v: 255 if v >= alpha else 0)
    rgb = im.convert('RGB')
    if colours:
        rgb = rgb.quantize(colors=colours, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert('RGB')
    out = rgb.convert('RGBA')
    out.putalpha(a)
    return out


def pattern(name, w, h):
    need_pil()
    from PIL import Image, ImageDraw
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if name == 'solid':
        d.rectangle([0, 0, w - 1, h - 1], fill=(255, 160, 0, 255))
    elif name == 'checker':
        for j in range(0, h, 8):
            for i in range(0, w, 8):
                if (i // 8 + j // 8) % 2:
                    d.rectangle([i, j, i + 7, j + 7], fill=(255, 255, 255, 255))
    elif name == 'bands':          # red, green, blue, white, orange: which byte order is right shows at once
        cols = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (255, 160, 0)]
        for k, c in enumerate(cols):
            d.rectangle([k * w // len(cols), 0, (k + 1) * w // len(cols) - 1, h - 1], fill=c + (255,))
    elif name == 'gradient':
        for i in range(w):
            d.line([i, 0, i, h - 1], fill=(255 * i // max(1, w - 1), 128, 255 - 255 * i // max(1, w - 1), 255))
    elif name == 'frame':          # the surface's edges and a cross: where it is and how big
        d.rectangle([0, 0, w - 1, h - 1], outline=(255, 255, 255, 255), width=2)
        d.line([0, 0, w - 1, h - 1], fill=(255, 160, 0, 255), width=2)
        d.line([0, h - 1, w - 1, 0], fill=(255, 160, 0, 255), width=2)
    else:
        sys.exit('pattern: solid, checker, bands, gradient or frame')
    return im


def font(size):
    from PIL import ImageFont
    for f in ('/System/Library/Fonts/Supplemental/Arial Bold.ttf', '/System/Library/Fonts/SFNS.ttf',
              '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'):
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return ImageFont.load_default()


def cover_picture(cover, w, h):
    """the "now playing" picture: only the cover, fitted into w x h (aspect kept, centred, the rest transparent). The track name goes
    to the HUD's own street text (text_lines), not into the picture"""
    need_pil()
    from PIL import Image
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    c = Image.open(cover).convert('RGBA')
    k = min(float(w) / c.width, float(h) / c.height)
    c = c.resize((max(1, int(c.width * k)), max(1, int(c.height * k))), Image.LANCZOS)
    im.paste(c, ((w - c.width) // 2, (h - c.height) // 2))
    return im


def card(cover, title, artist, w, h):
    """a picture with the cover and the texts drawn in (the earlier form, kept for comparison: "card --drawn")"""
    need_pil()
    from PIL import Image, ImageDraw
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    side = h
    if cover:
        c = Image.open(cover).convert('RGBA').resize((side, side), Image.LANCZOS)
        im.paste(c, (0, 0))
    d = ImageDraw.Draw(im)
    x = side + 6 if cover else 4
    room = w - x - 2

    def fit(text, size):
        while size > 8:
            f = font(size)
            if d.textlength(text, font=f) <= room:
                return f, text
            size -= 1
        f = font(8)
        while text and d.textlength(text + '...', font=f) > room:
            text = text[:-1]
        return f, text + '...'
    ft, t = fit(title or '', max(10, h * 2 // 5))
    d.text((x, 2), t, font=ft, fill=(255, 255, 255, 255))
    if artist:
        fa, a = fit(artist, max(9, h * 3 // 10))
        d.text((x, h - h * 3 // 10 - 6), a, font=fa, fill=(255, 160, 0, 255))
    return im


def pixels(im, order):
    idx = ORDERS[order]
    data = im.load()

    def px(i, j):
        v = data[i, j]
        return (0, 0, 0, 0) if v[3] == 0 else tuple(v[k] for k in idx)
    return px


def encode_image(im, a):
    im = posterize(im, a.colours, a.alpha)
    w, h = im.size
    if a.f54:
        pv = im.load()
        data = rle16(w, h, lambda i, j: px16(*pv[i, j]))
        return im, data
    data = rle(w, h, pixels(im, a.order))
    return im, data


def preview(data, order, path, f54=False):
    """what the cluster should show, from the coded data itself"""
    from PIL import Image
    if f54:
        w, h, rows = unrle16(data)
        im = Image.new('RGBA', (w, h))
        im.putdata([rgb16(v) for row in rows for v in row])
        im.save(path)
        return
    w, h, rows = unrle(data)
    idx = ORDERS[order]
    im = Image.new('RGBA', (w, h))
    pv = im.load()
    for j, row in enumerate(rows):
        for i, q in enumerate(row):
            rgba = [0, 0, 0, 0]
            for k, at in enumerate(idx):
                rgba[at] = q[k]
            pv[i, j] = tuple(rgba)
    im.save(path)


# ---------------------------------------------------------------------------------------------------------------- the head unit
class HeadUnit(object):
    """one SSH master connection (as the installer: ssh-rsa host key, the password from an askpass helper), commands on hu-omap"""
    def __init__(self, host):
        self.host = host
        self.tmp = tempfile.mkdtemp(prefix='hudc05.')
        self.sock = os.path.join(self.tmp, 's')
        pw = os.environ.get('CPA_SSH_PASSWORD', DEFAULT_PASSWORD)
        env = dict(os.environ)
        opts = ['-o', 'LogLevel=ERROR', '-o', 'HostKeyAlgorithms=+ssh-rsa', '-o', 'ConnectTimeout=15']
        if pw:
            ap = os.path.join(self.tmp, 'askpass')
            with open(ap, 'w') as f:
                f.write('#!/bin/sh\nprintf \'%s\\n\' "$HUDC05_PW"\n')
            os.chmod(ap, 0o700)
            env.update(HUDC05_PW=pw, SSH_ASKPASS=ap, SSH_ASKPASS_REQUIRE='force', DISPLAY=env.get('DISPLAY', 'none'))
            opts += ['-o', 'PreferredAuthentications=keyboard-interactive,password', '-o', 'NumberOfPasswordPrompts=1',
                     '-o', 'StrictHostKeyChecking=accept-new']
        r = subprocess.run(['ssh'] + opts + ['-o', 'ControlMaster=yes', '-o', 'ControlPath=' + self.sock, '-fN', host],
                           env=env, stdin=subprocess.DEVNULL)
        if r.returncode:
            sys.exit('cannot connect to %s (ENET cable, ignition on?)' % host)
        node = self.remote('uname -n').strip()
        self.on = '' if node.startswith('hu-omap') else 'on -f hu-omap '

    def remote(self, cmd, data=None):
        r = subprocess.run(['ssh', '-o', 'LogLevel=ERROR', '-o', 'ControlPath=' + self.sock, '-o', 'BatchMode=yes', self.host, cmd],
                           input=data, capture_output=True)
        return r.stdout.decode('latin1') if r.returncode == 0 else ''

    def omap(self, cmd, data=None):
        return self.remote(self.on + '/bin/ksh -c ' + shlex.quote(cmd), data)

    def push(self, text, wait=20.0):
        """one batch into the test channel: waits while an earlier one is there, then until the plugin has taken this one"""
        t0 = time.time()
        while self.omap('[ -f %s ] && echo busy' % CMD).strip() == 'busy':
            if time.time() - t0 > wait:
                sys.exit('the test channel stays busy (%s): is "CarPlay directions in HUD" on and the plugin running?' % CMD)
            time.sleep(0.5)
        # written beside it, then renamed: the plugin polls the file and takes an empty one (opened before cat wrote
        # anything) as a finished batch and deletes it unread (car 2026-12-02: whole batches lost from live pictures)
        self.omap('ksh -c "cat > %s.tmp && mv -f %s.tmp %s"' % (CMD, CMD, CMD), text.encode())
        t0 = time.time()
        while self.omap('[ -f %s ] && echo busy' % CMD).strip() == 'busy':
            if time.time() - t0 > wait:
                sys.exit('the plugin did not take the batch in %d s (%s)' % (wait, CMD))
            time.sleep(0.5)

    def close(self):
        subprocess.run(['ssh', '-o', 'ControlPath=' + self.sock, '-O', 'exit', self.host], capture_output=True)


# ---------------------------------------------------------------------------------------------------------------- commands
def wh(s):
    w, h = s.lower().split('x')
    return int(w), int(h)


def opts(p):
    p.add_argument('--handle', type=lambda v: int(v, 0))
    p.add_argument('--f54', action='store_true')
    p.add_argument('--xy', default='0,0')
    p.add_argument('--size', type=wh)
    p.add_argument('--colours', type=int, default=0)
    p.add_argument('--alpha', type=int, default=110)
    p.add_argument('--fmt', type=lambda v: int(v, 0))
    p.add_argument('--order', choices=sorted(ORDERS), default='abgr')
    p.add_argument('--seg', type=int)
    p.add_argument('--tx', type=int, choices=(0, 1, 4))
    p.add_argument('--inst', type=int, choices=(0, 2), default=0)
    p.add_argument('--clear', action='store_true')
    p.add_argument('--visible', action='store_true')
    p.add_argument('--gap', type=int, default=0)
    p.add_argument('--pace')
    p.add_argument('--host', default=DEFAULT_HOST)
    p.add_argument('-o', '--out')


def defaults(a):
    if not hasattr(a, 'f54'):
        return
    if a.handle is None:
        a.handle = F54_HANDLE if a.f54 else 5
    if a.fmt is None:
        a.fmt = 0x83 if a.f54 else 0x81
    if a.seg is None:
        a.seg = F54_SEG if a.f54 else 200
    if getattr(a, 'pace', None) is None:
        a.pace = 'ack 200' if a.f54 else None


def build(im, a):
    im, data = encode_image(im, a)
    x, y = (int(v) for v in a.xy.split(','))
    c = calls(a.handle, x, y, data, a.fmt, a.seg)
    after = list(getattr(a, 'texts', ()))
    if a.f54 and a.visible:
        b = batches(c, a.handle, a.inst, a.tx, a.clear, False, a.gap, limit=F54_BATCH, after=F54_SHOW + after, pace=a.pace)
        return im, data, c, b
    b = batches(c, a.handle, a.inst, a.tx, a.clear, a.visible, a.gap, after=after, pace=getattr(a, 'pace', None))
    return im, data, c, b


def report(im, data, c, b, bpp=4):
    w, h = im.size
    print('%dx%d: %d bytes coded (%d raw, %.0f %%), %d call(s), %d test channel batch(es) of %s characters'
          % (w, h, len(data), w * h * bpp, 100.0 * len(data) / max(1, w * h * bpp), len(c), len(b), '/'.join(str(len(x)) for x in b)))


def write(b, out, data, order, f54=False):
    if len(b) == 1:
        with open(out, 'w') as f:
            f.write(b[0])
    else:
        for k, t in enumerate(b):
            with open('%s.%d' % (out, k + 1), 'w') as f:
                f.write(t)
    preview(data, order, out + '.png', f54)
    print('written: %s%s, preview %s.png' % (out, '' if len(b) == 1 else '.1..%d' % len(b), out))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name in ('encode', 'show', 'stats'):
        p = sub.add_parser(name)
        p.add_argument('picture')
        opts(p)
    p = sub.add_parser('pattern')
    p.add_argument('name')
    p.add_argument('dims', type=wh)
    p.add_argument('--push', action='store_true')
    opts(p)
    p = sub.add_parser('card')
    p.add_argument('dims', type=wh)
    p.add_argument('--cover')
    p.add_argument('--title', default='')
    p.add_argument('--artist', default='')
    p.add_argument('--street', type=lambda v: int(v, 0), default=2)
    p.add_argument('--coding', default='auto')
    p.add_argument('--drawn', action='store_true')
    p.add_argument('--push', action='store_true')
    opts(p)
    p = sub.add_parser('push')
    p.add_argument('batch', nargs='+')
    p.add_argument('--host', default=DEFAULT_HOST)
    p = sub.add_parser('loop')
    p.add_argument('--source', required=True)
    p.add_argument('--every', type=float, default=5.0)
    p.add_argument('--count', type=int, default=0)
    opts(p)
    a = ap.parse_args(argv)
    defaults(a)
    try:
        run(a)
    except ValueError as e:
        sys.exit('hud_c05: %s' % e)


def run(a):

    if a.cmd == 'push':
        hu = HeadUnit(a.host)
        try:
            for f in a.batch:
                hu.push(open(f).read())
                print('taken:', f)
        finally:
            hu.close()
        return
    if a.cmd in ('encode', 'show', 'stats'):
        im = load(a.picture, a.size)
    elif a.cmd == 'pattern':
        im = pattern(a.name, *a.dims)
    elif a.cmd == 'card':
        if a.drawn:
            im = card(a.cover, a.title, a.artist, *a.dims)
        else:
            if not a.cover:
                raise ValueError('card needs --cover (the picture is the cover only)')
            im = cover_picture(a.cover, *a.dims)
            name = ' - '.join(t for t in (a.title, a.artist) if t)
            a.texts = text_lines(a.street, name, a.coding, a.fmt) if name and a.street else ()
    if a.cmd == 'loop':
        hu = HeadUnit(a.host)
        last, n = None, 0
        try:
            while True:
                t0 = time.time()
                path = a.source
                if not os.path.exists(path):          # a command that writes a picture to standard output
                    r = subprocess.run(a.source, shell=True, capture_output=True)
                    path = os.path.join(hu.tmp, 'frame')
                    with open(path, 'wb') as f:
                        f.write(r.stdout)
                try:
                    im, data, c, b = build(load(path, a.size), a)
                except Exception as e:
                    print('frame not usable:', e)
                else:
                    h = hashlib.sha1(data).hexdigest()
                    if h != last:
                        for t in b:
                            hu.push(t)
                        last = h
                        report(im, data, c, b, 2 if a.f54 else 4)
                n += 1
                if a.count and n >= a.count:
                    break
                time.sleep(max(0.0, a.every - (time.time() - t0)))
        finally:
            hu.close()
        return
    if a.size and a.cmd in ('pattern', 'card'):
        im = im.resize(a.size)
    im, data, c, b = build(im, a)
    report(im, data, c, b, 2 if a.f54 else 4)
    if a.cmd == 'stats':
        return
    if a.out:
        write(b, a.out, data, a.order, a.f54)
    if a.cmd == 'show' or getattr(a, 'push', False):
        hu = HeadUnit(a.host)
        try:
            for t in b:
                hu.push(t)
            print('taken by the plugin; its log: ksh /var/hud_probe.sh log 60')
        finally:
            hu.close()


if __name__ == '__main__':
    main()
