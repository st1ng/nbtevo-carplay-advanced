#!/usr/bin/env python3
"""Draws the menu's row icon, src/menu_icon.png (63 x 54, white on transparent, like the HMI's own row icons, no frame:
a gear (settings) that has a play triangle (CarPlay) in its hub. Our own drawing, no third-party artwork. Needs Pillow (a development
tool: the PNG is committed and build.sh needs nothing but python3).

    python3 tools/menu_icon.py            # writes src/menu_icon.png
"""
import math
import os
from PIL import Image, ImageDraw

W, H, K = 63, 54, 8        # the icon, and the factor it is drawn at before it is scaled down (anti-aliasing)


def main(out):
    mask = Image.new('L', (W * K, H * K), 0)
    d = ImageDraw.Draw(mask)

    def s(*v):
        return [round(x * K) for x in v]

    cx, cy = W / 2, H / 2
    teeth, r_out, r_body, r_hole = 8, 17.8, 13.8, 9.6   # about 40 px across, as the factory glyphs (12..51 x 7..47)
    d.ellipse(s(cx - r_body, cy - r_body, cx + r_body, cy + r_body), fill=255)
    for i in range(teeth):                                # a tooth: a trapezoid, narrower at its tip
        a = 2 * math.pi * i / teeth
        ux, uy, vx, vy = math.cos(a), math.sin(a), -math.sin(a), math.cos(a)
        pts = [(r_body - 2, 3.7), (r_out, 2.7), (r_out, -2.7), (r_body - 2, -3.7)]
        d.polygon(s(*[c for r, t in pts for c in (cx + ux * r + vx * t, cy + uy * r + vy * t)]), fill=255)
    d.ellipse(s(cx - r_hole, cy - r_hole, cx + r_hole, cy + r_hole), fill=0)          # the hub is a hole ...
    d.polygon(s(cx - 3.3, cy - 5.5, cx + 6.1, cy, cx - 3.3, cy + 5.5), fill=255)        # ... with the play triangle in it
    alpha = mask.resize((W, H), Image.LANCZOS)
    im = Image.new('RGBA', (W, H), (255, 255, 255, 0))
    im.putalpha(alpha)
    im.save(out, optimize=True)


if __name__ == '__main__':
    main(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src', 'menu_icon.png'))
