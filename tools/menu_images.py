#!/usr/bin/env python3
"""Draws the menu's row icons and preview pictures into src/menu_images/ (IMAGES in src/texts.py puts them into
CarPlayMenu_ALL_Images.zip). Our own drawings, no third-party artwork. Needs Pillow (a development tool: the PNGs are committed and
build.sh needs nothing but python3). The entry row's icon is tools/menu_icon.py.

    python3 tools/menu_images.py          # writes src/menu_images/<imageId>.png

Row icons (imageModel on a button): 63 x 54, white on transparent, about 40 px of glyph and no frame, like the HMI's own; one stroke
width for all of them. Preview pictures (under a row's description, "picture" in the menu JSON): 549 x 272 on transparent, simple
diagrams of the HUD and the cluster in the head unit's colours: white for what lights up, grey for the outline of the display, the
CarPlay route blue, the effect colour orange.
"""
import math
import os
from PIL import Image, ImageDraw

K = 8                                     # drawn K times larger, then scaled down (anti-aliasing)
WHITE = (255, 255, 255, 255)
GREY = (150, 150, 150, 255)
DIM = (90, 90, 90, 255)
ROAD = (110, 110, 110, 255)
BLUE = (64, 156, 255, 255)
ORANGE = (243, 146, 0, 255)
FIELD = (20, 20, 20, 255)
DARK_ORANGE = (196, 56, 0, 255)            # a 6WB's night effect colour (C43800)
BLACK = (0, 0, 0, 255)

ICON_W, ICON_H, STROKE = 63, 54, 3.4      # the icon stroke, in final pixels
PIC_W, PIC_H = 549, 272


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new('RGBA', (w * K, h * K), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)

    def s(self, *v):
        return [round(x * K) for x in v]

    def line(self, pts, colour=WHITE, width=STROKE, round_ends=True):
        flat = self.s(*[c for p in pts for c in p])
        self.d.line(flat, fill=colour, width=round(width * K), joint='curve')
        if round_ends:
            r = width / 2
            for x, y in (pts[0], pts[-1]):
                self.d.ellipse(self.s(x - r, y - r, x + r, y + r), fill=colour)

    def arc(self, cx, cy, r, a0, a1, colour=WHITE, width=STROKE, round_ends=True):
        self.d.arc(self.s(cx - r - width / 2, cy - r - width / 2, cx + r + width / 2, cy + r + width / 2), a0, a1,
                   fill=colour, width=round(width * K))
        if round_ends:
            for a in (a0, a1):
                x, y = cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))
                self.d.ellipse(self.s(x - width / 2, y - width / 2, x + width / 2, y + width / 2), fill=colour)

    def rrect(self, x0, y0, x1, y1, r, outline=None, fill=None, width=STROKE):
        self.d.rounded_rectangle(self.s(x0, y0, x1, y1), radius=round(r * K), outline=outline, fill=fill,
                                 width=round(width * K) if outline else 0)

    def poly(self, pts, colour=WHITE):
        self.d.polygon(self.s(*[c for p in pts for c in p]), fill=colour)

    def circle(self, cx, cy, r, outline=None, fill=None, width=STROKE):
        self.d.ellipse(self.s(cx - r, cy - r, cx + r, cy + r), outline=outline, fill=fill,
                       width=round(width * K) if outline else 0)

    def save(self, path):
        self.im.resize((self.w, self.h), Image.LANCZOS).save(path, optimize=True)


# ---------------------------------------------------------------------------------------------------------------- row icons
# The glyphs keep to the factory box (about 12..51 x 7..47 of 63 x 54).

def icon_hud(c):
    """HUD settings: the windscreen's top edge and, under it, the projected field with an arrow in it."""
    c.arc(31.5, 62, 44, 233, 307)                                  # the windscreen, a wide arc
    c.rrect(15, 22, 48, 45, 5, outline=WHITE)                      # the HUD field
    c.line([(31.5, 40), (31.5, 30)])                               # an arrow up in it
    c.poly([(31.5, 25.5), (37, 32), (26, 32)])


def icon_car(c):
    """Car and HUD type: a car seen from the front."""
    c.line([(16, 30), (20, 17), (43, 17), (47, 30)])               # roof line and windscreen
    c.rrect(11, 29, 52, 41, 4, outline=WHITE)                      # the body
    c.rrect(14, 40, 21, 47, 2, fill=WHITE)                         # wheels
    c.rrect(42, 40, 49, 47, 2, fill=WHITE)
    c.circle(19, 35, 2.4, fill=WHITE)                              # lamps
    c.circle(44, 35, 2.4, fill=WHITE)


def icon_knob(c):
    """iDrive controller: the knob from above, with the four tilt directions."""
    c.circle(31.5, 27, 11.5, outline=WHITE)
    c.circle(31.5, 27, 4.2, fill=WHITE)
    for dx, dy in ((0, -1), (1, 0), (0, 1), (-1, 0)):              # small triangles out of the four sides
        x, y = 31.5 + dx * 16.5, 27 + dy * 16.5
        px, py = -dy, dx
        c.poly([(x + dx * 4.6, y + dy * 4.6), (x + px * 4.8, y + py * 4.8), (x - px * 4.8, y - py * 4.8)])


def icon_restart_carplay(c):
    """Restart CarPlay: a circular arrow around a play triangle."""
    c.arc(31.5, 27, 16, -60, 230)
    a = math.radians(-60)
    x, y = 31.5 + 16 * math.cos(a), 27 + 16 * math.sin(a)
    c.poly([(x + 6.5, y + 0.5), (x - 4.5, y - 3.5), (x + 0.5, y + 7.5)])  # the arrow head at the open end
    c.poly([(27.5, 20), (38.5, 27), (27.5, 34)])


def icon_power(c):
    """Restart to apply: the power symbol (the head unit restarts)."""
    c.arc(31.5, 28.5, 15.5, -50, 230)
    c.line([(31.5, 9), (31.5, 26)])


def icon_wrench(c):
    """Tester options: a wrench."""
    cx, cy = 38.5, 17.5                                            # the open jaw at the top right
    c.circle(cx, cy, 9, fill=WHITE)
    c.d.polygon(c.s(cx + 1, cy - 12, cx + 12, cy - 1, cx + 2, cy + 1, cx - 1, cy - 2), fill=(0, 0, 0, 0))
    c.line([(cx - 3, cy + 3), (17, 40)], width=6.2)                # the handle


def icon_map(c):
    """HUD and cluster map: a folded map (three panels) with a route across it."""
    pts = [(12, 13), (25, 9), (38, 13), (51, 9), (51, 41), (38, 45), (25, 41), (12, 45)]
    c.line(pts + [pts[0]])
    c.line([(25, 9), (25, 41)], width=2.4)
    c.line([(38, 13), (38, 45)], width=2.4)
    c.line([(17, 37), (30, 25), (45, 30)], width=3.0)


ICONS = {56002: icon_hud, 56008: icon_map, 56003: icon_car, 56004: icon_knob, 56005: icon_restart_carplay, 56006: icon_power, 56007: icon_wrench}


# ---------------------------------------------------------------------------------------------------------------- pictures

def arrow_right(c, x, y, size, colour=WHITE, fill_to=None, fill_colour=ORANGE):
    """A turn-right maneuver arrow (stem up, then right), its foot at (x, y). fill_to 0..1 fills it from the bottom up."""
    w = size * 0.22
    stem_top = y - size * 0.62
    pts_stem = [(x - w / 2, y), (x + w / 2, y), (x + w / 2, stem_top + w / 2), (x - w / 2, stem_top - w / 2)]
    head_x = x + size * 0.55
    shape = [(x - w / 2, y), (x + w / 2, y), (x + w / 2, stem_top + w / 2), (head_x - size * 0.2, stem_top + w / 2),
             (head_x - size * 0.2, stem_top + w / 2 + size * 0.16), (head_x + size * 0.1, stem_top),
             (head_x - size * 0.2, stem_top - w / 2 - size * 0.16), (head_x - size * 0.2, stem_top - w / 2),
             (x - w / 2 + 0, stem_top - w / 2), ]
    c.poly(shape, colour)
    if fill_to:
        top = y - (y - (stem_top - w / 2 - size * 0.16)) * fill_to
        mask = Image.new('L', c.im.size, 0)
        ImageDraw.Draw(mask).polygon(c.s(*[v for p in shape for v in p]), fill=255)
        band = Image.new('L', c.im.size, 0)
        ImageDraw.Draw(band).rectangle(c.s(0, top, c.w, c.h), fill=255)
        from PIL import ImageChops
        layer = Image.new('RGBA', c.im.size, fill_colour)
        c.im.paste(layer, (0, 0), ImageChops.multiply(mask, band))
    return pts_stem


def text_bars(c, x, y, widths, colour=GREY, h=7, gap=13):
    """Lines of text, drawn as bars (no lettering in the pictures)."""
    for i, w in enumerate(widths):
        c.rrect(x, y + i * gap, x + w, y + i * gap + h, h / 2, fill=colour)


def windscreen(c):
    """The windscreen's top edge across the picture: the HUD field floats under it."""
    c.arc(PIC_W / 2, 900, 880, 252, 288, colour=DIM, width=4)


HUD_BOX = (130, 70, 419, 200)            # the HUD's field in the pictures


def hud_field(c, box=HUD_BOX):
    x0, y0, x1, y1 = box
    c.rrect(x0, y0, x1, y1, 14, outline=GREY, fill=FIELD, width=3)


def map_in(c, x0, y0, x1, y1, car=True):
    """A small map: grey streets, the blue route turning right, the car."""
    c.d.rectangle(c.s(x0, y0, x1, y1), fill=(34, 34, 34, 255))
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    w, h = x1 - x0, y1 - y0
    for fx in (0.18, 0.82):
        c.line([(x0 + w * fx, y0), (x0 + w * fx, y1)], ROAD, 5, round_ends=False)
    for fy in (0.25, 0.8):
        c.line([(x0, y0 + h * fy), (x1, y0 + h * fy)], ROAD, 5, round_ends=False)
    c.line([(x0 + w * 0.05, y0 + h * 0.55), (x1, y0 + h * 0.45)], ROAD, 4, round_ends=False)
    c.line([(cx, y1), (cx, y0 + h * 0.25), (x1, y0 + h * 0.25)], ROAD, 7, round_ends=False)
    c.line([(cx, y1 - 4), (cx, y0 + h * 0.25), (x1 - 2, y0 + h * 0.25)], BLUE, 7)
    if car:
        cy2 = y0 + h * 0.72
        c.poly([(cx, cy2 - 11), (cx + 8, cy2 + 8), (cx, cy2 + 3), (cx - 8, cy2 + 8)], WHITE)


def pic_turn_arrows(c):
    windscreen(c)
    hud_field(c)
    arrow_right(c, 200, 178, 95)
    text_bars(c, 262, 100, [96, 132], WHITE, h=12, gap=26)       # distance, street
    text_bars(c, 262, 152, [74], GREY, h=8)


def pic_map_hud(c):
    windscreen(c)
    hud_field(c)
    x0, y0, x1, y1 = HUD_BOX
    map_in(c, x0 + 46, y0 + 10, x1 - 46, y1 - 10)
    c.rrect(x0, y0, x1, y1, 14, outline=GREY, width=3)


def pic_card_hud(c):
    """The iPhone's turn card: a card of its own (rounded, lighter) with a smaller arrow, the distance and the street."""
    windscreen(c)
    hud_field(c)
    c.rrect(158, 84, 391, 186, 16, fill=(52, 52, 52, 255))
    arrow_right(c, 196, 168, 74)
    text_bars(c, 250, 106, [90], WHITE, h=13)
    text_bars(c, 250, 134, [112, 80], GREY, h=9, gap=20)


def pic_map_cluster(c):
    """The cluster: two round dials and the map between them."""
    c.rrect(14, 24, 535, 250, 60, outline=GREY, fill=FIELD, width=3)
    for cx in (110, 439):
        c.circle(cx, 137, 74, outline=DIM, width=4)
        for i in range(9):                                          # the scale
            a = math.radians(135 + i * 33.75)
            c.line([(cx + 60 * math.cos(a), 137 + 60 * math.sin(a)), (cx + 68 * math.cos(a), 137 + 68 * math.sin(a))], DIM, 3)
    map_in(c, 196, 56, 353, 218)


def pic_size_normal(c):
    windscreen(c)
    hud_field(c)
    x0, y0, x1, y1 = HUD_BOX
    map_in(c, x0 + 14, y0 + 14, x0 + 140, y1 - 14)                # the map in the guidance box only
    text_bars(c, x0 + 160, y0 + 40, [80, 104], DIM, h=10, gap=24)
    c.rrect(x0, y0, x1, y1, 14, outline=GREY, width=3)


def pic_size_full(c):
    windscreen(c)
    hud_field(c)
    x0, y0, x1, y1 = HUD_BOX
    map_in(c, x0 + 6, y0 + 6, x1 - 6, y1 - 6)
    c.rrect(x0, y0, x1, y1, 14, outline=GREY, width=3)


def distance_scale(c, y, marks):
    """Under the arrows: the way to the turn, with a mark where each arrow is."""
    c.line([(60, y), (489, y)], DIM, 4)
    c.poly([(489, y - 9), (505, y), (489, y + 9)], DIM)
    for x in marks:
        c.circle(x, y, 6, fill=GREY)


def pic_fill(c):
    xs = (110, 274, 438)
    for x, f in zip(xs, (0.12, 0.55, 1.0)):
        arrow_right(c, x - 25, 196, 120, fill_to=f)
    distance_scale(c, 238, xs)


def pic_blink(c):
    xs = (110, 274, 438)
    for x, colour in zip(xs, (WHITE, ORANGE, WHITE)):
        arrow_right(c, x - 25, 196, 120, colour=colour)
    for a in (200, 240, 300, 340):                                 # the blink: short rays around the orange one
        r0, r1, cx, cy = 78, 94, 274, 150
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        c.line([(cx + r0 * ca, cy + r0 * sa), (cx + r1 * ca, cy + r1 * sa)], ORANGE, 5)
    distance_scale(c, 238, xs)


def pic_effect_auto(c):
    """Automatic: the cluster's own effect colour, apart from the route by day (white) and by night (orange)."""
    arrow_right(c, 150, 226, 150, fill_to=0.5)
    arrow_right(c, 360, 226, 150, colour=ORANGE, fill_to=0.5, fill_colour=DARK_ORANGE)


def pic_effect_grey(c):
    arrow_right(c, 250, 226, 150, fill_to=0.5, fill_colour=GREY)


def pic_effect_black(c):
    """Black: the filled part is not lit, so the arrow seems to shrink toward the turn."""
    arrow_right(c, 250, 226, 150, fill_to=0.5, fill_colour=(34, 34, 34, 255))  # a trace of the dark part, else it reads as a short arrow


PICTURES = {56101: pic_turn_arrows, 56102: pic_map_hud, 56103: pic_map_cluster, 56104: pic_card_hud, 56105: pic_fill,
            56106: pic_blink, 56107: pic_size_normal, 56108: pic_size_full, 56109: pic_effect_auto, 56110: pic_effect_grey,
            56111: pic_effect_black}


def main(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    for image_id, draw in ICONS.items():
        c = Canvas(ICON_W, ICON_H)
        draw(c)
        c.save(os.path.join(out_dir, '%d.png' % image_id))
    for image_id, draw in PICTURES.items():
        c = Canvas(PIC_W, PIC_H)
        draw(c)
        c.save(os.path.join(out_dir, '%d.png' % image_id))


if __name__ == '__main__':
    main(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src', 'menu_images'))
