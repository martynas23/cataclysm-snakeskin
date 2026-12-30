"""Snakeskin's own item sprites, added after the tileset's in tiles.png.

Usage: python tools/add_sprites.py          (run again after convert_tileset.py)

Draws each one (24x24, dark outline, a few flat shades like the tileset's) into
the rows below the tileset's last sprite and lists it in tiles.idx as sk_<name>;
data/tiles_map.txt says which item uses it.  Running it twice changes nothing.
WORN gives an item a look when worn: the overlay of something like it.
"""
import os
from PIL import Image, ImageDraw

GFX = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gfx", "ChestHole")
BASE_ROWS = 168          # 384 x 4032: the tileset itself
T = 24


def rgb(h):
    return (h >> 16 & 255, h >> 8 & 255, h & 255, 255)


class S:
    def __init__(self):
        self.im = Image.new("RGBA", (T, T), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)

    def poly(self, c, *p):
        self.d.polygon([tuple(q) for q in p], fill=rgb(c)); return self

    def box(self, c, x0, y0, x1, y1):
        self.d.rectangle((x0, y0, x1, y1), fill=rgb(c)); return self

    def oval(self, c, x0, y0, x1, y1):
        self.d.ellipse((x0, y0, x1, y1), fill=rgb(c)); return self

    def line(self, c, *p, w=1):
        self.d.line([tuple(q) for q in p], fill=rgb(c), width=w); return self

    def dots(self, c, *p):
        for q in p:
            self.im.putpixel(q, rgb(c))
        return self

    def outline(self, c=0x100C0A):
        a = self.im.copy()
        for x in range(T):
            for y in range(T):
                if a.getpixel((x, y))[3]:
                    continue
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    u, v = x + dx, y + dy
                    if 0 <= u < T and 0 <= v < T and a.getpixel((u, v))[3]:
                        self.im.putpixel((x, y), rgb(c))
                        break
        return self.im


def strongbox():
    s = S().box(0x5C6670, 4, 9, 19, 18).box(0x7D8892, 4, 9, 19, 11).box(0x3E464E, 4, 17, 19, 18)
    s.box(0x2E343A, 4, 12, 19, 12).box(0x8E9AA4, 4, 9, 5, 18).box(0x46505A, 18, 9, 19, 18)
    s.box(0xC9A23A, 10, 11, 13, 15).dots(0x2A1E08, (11, 13), (12, 13), (11, 14)).line(0x9AA6B0, (9, 7), (14, 7))
    return s.dots(0x9AA6B0, (8, 8), (15, 8)).outline()


def seed_tin():
    s = S().box(0xB9C0C4, 7, 7, 16, 19).oval(0xDDE3E6, 7, 4, 16, 9).oval(0x9AA2A6, 9, 5, 14, 8)
    s.box(0xC8702A, 7, 11, 16, 16).box(0xE08A3C, 7, 11, 9, 16).box(0x8A979C, 15, 7, 16, 10)
    return s.oval(0xF0CC48, 10, 11, 13, 16).dots(0xC79A20, (11, 12), (12, 13), (11, 14), (12, 15)).outline()


def logbook():
    s = S().poly(0x6A3E22, (3, 10), (14, 5), (21, 11), (10, 17)).poly(0xE4D8B8, (3, 11), (10, 18), (21, 12), (21, 14), (10, 20), (3, 13))
    s.poly(0x7E4C2A, (4, 10), (14, 6), (20, 11), (10, 16)).line(0x4A2814, (6, 9), (12, 15)).line(0xC9A23A, (10, 9), (15, 13))
    return s.dots(0x4A2814, (17, 9), (8, 12), (16, 11)).outline()


def skeleton():
    b, d = 0xE2DCC8, 0xA9A28A
    s = S().oval(b, 2, 8, 8, 14).dots(0x1A1612, (3, 10), (3, 12), (4, 10), (4, 12)).line(d, (7, 9), (7, 13))
    s.line(b, (9, 11), (16, 11)).line(b, (10, 8), (10, 14)).line(b, (12, 7), (12, 15)).line(b, (14, 8), (14, 14))
    s.line(b, (10, 7), (15, 4)).line(b, (10, 15), (15, 18)).box(d, 16, 9, 17, 13)
    return s.line(b, (18, 9), (22, 7)).line(b, (18, 13), (22, 16)).outline(0x2A2620)


def rotting_body():
    s = S().oval(0x4A1E16, 3, 9, 21, 19).oval(0x7C8A5A, 2, 8, 8, 14).dots(0x20140E, (4, 10), (4, 12))
    s.poly(0x59603C, (8, 8), (16, 7), (17, 15), (8, 15)).poly(0x47506A, (16, 8), (22, 8), (22, 11), (17, 11))
    s.poly(0x3C4459, (16, 12), (22, 13), (22, 16), (16, 15)).line(0x7C8A5A, (10, 15), (14, 19), w=2)
    s.dots(0x9E2A20, (10, 10), (11, 11), (13, 9), (6, 9), (12, 13)).dots(0xD8D0BC, (12, 11), (13, 11), (12, 12))
    return s.outline()


def canopy():
    s = S().line(0x7A5230, (4, 9), (4, 20), w=2).line(0x7A5230, (18, 9), (18, 20), w=2)
    s.poly(0xD8CBA4, (2, 10), (7, 3), (17, 3), (21, 10)).poly(0xB8A97E, (2, 10), (21, 10), (21, 12), (2, 12))
    return s.line(0xB8A97E, (8, 4), (6, 9)).line(0xB8A97E, (12, 4), (12, 9)).line(0xB8A97E, (16, 4), (18, 9)).outline()


def prickly_pear():
    s = S().oval(0xC23A5A, 6, 6, 17, 20).oval(0xDE5E78, 7, 7, 13, 15).oval(0x7E2038, 9, 4, 14, 8).oval(0x9E3048, 10, 5, 13, 7)
    return s.dots(0xF4E2B8, (9, 11), (13, 10), (15, 13), (11, 15), (8, 16), (14, 17), (11, 8)).outline()


def whetstone():
    s = S().poly(0x9AA0A2, (3, 13), (16, 6), (21, 9), (8, 17)).poly(0x6E7476, (3, 13), (8, 17), (8, 20), (3, 16))
    s.poly(0x565C5E, (8, 17), (21, 9), (21, 12), (8, 20))
    return s.line(0xC2C8CA, (7, 13), (15, 8)).line(0xB0B6B8, (10, 14), (17, 9)).outline()


def iron_ore():
    s = S().poly(0x6E4A3A, (4, 15), (7, 8), (12, 6), (17, 8), (20, 14), (17, 19), (7, 19)).poly(0x8C6250, (7, 9), (12, 7), (13, 12), (8, 13))
    s.poly(0x4E342A, (13, 12), (19, 13), (17, 18), (12, 18))
    return s.line(0xB8481E, (6, 15), (11, 16)).line(0xD0642C, (13, 9), (17, 11)).dots(0xE08A4A, (9, 10), (15, 15), (8, 16), (14, 10), (11, 13)).outline()


def fire_drill():
    s = S().poly(0x8A6238, (2, 17), (18, 14), (21, 17), (5, 21)).line(0x5C3E20, (5, 19), (19, 16)).line(0xC49A62, (12, 3), (12, 16), w=2)
    s.line(0x9A6E3C, (3, 7), (6, 11), (18, 11), (21, 8)).line(0xE8DCC0, (3, 7), (12, 9), (21, 8))
    return s.box(0x2A1A10, 11, 16, 13, 17).dots(0xF07820, (10, 16), (14, 16)).outline()


def poultice():
    s = S().poly(0xD9CFB4, (3, 12), (12, 6), (21, 11), (12, 19)).poly(0xB9AE90, (3, 12), (12, 19), (21, 11), (21, 13), (12, 21), (3, 14))
    s.oval(0x4E7A34, 8, 9, 16, 15).oval(0x6E9E48, 9, 9, 13, 13)
    return s.dots(0x365A22, (11, 13), (14, 12), (13, 14)).dots(0xE05A78, (12, 10)).outline()


def souwester():
    s = S().poly(0xD8A818, (2, 15), (8, 12), (17, 12), (22, 17), (13, 20), (5, 19)).oval(0xF2C62E, 6, 5, 18, 17)
    s.poly(0xF2C62E, (3, 15), (8, 13), (16, 13), (20, 17), (12, 18), (6, 18)).line(0xB88A10, (6, 14), (12, 15), (18, 14))
    return s.oval(0xFFE070, 8, 7, 12, 11).line(0xB88A10, (15, 7), (16, 12)).outline()


def foot_wraps():
    s = S()
    for x, y in ((3, 6), (12, 8)):
        s.box(0xCFC3A2, x, y, x + 4, y + 9).poly(0xCFC3A2, (x, y + 8), (x + 8, y + 9), (x + 8, y + 12), (x, y + 12))
        for k in (2, 5, 8):
            s.line(0x988C6C, (x, y + k + 1), (x + 4, y + k))
        s.line(0x988C6C, (x + 5, y + 9), (x + 6, y + 12)).line(0xE8DEC2, (x, y), (x + 3, y))
    return s.outline()


def rag_hood():
    s = S().oval(0x8C7A5C, 4, 3, 19, 17).poly(0x8C7A5C, (4, 11), (19, 11), (22, 20), (2, 20)).oval(0x2A2018, 8, 7, 16, 17)
    s.line(0xAE9A78, (6, 7), (9, 4), (14, 4)).line(0x665640, (4, 17), (8, 19), (15, 19), (20, 17))
    return s.box(0x6A7A88, 16, 5, 18, 8).box(0x9A5040, 4, 14, 6, 16).outline()


def soup():
    s = S().poly(0xB88A5A, (3, 11), (20, 11), (17, 19), (7, 19)).oval(0xD8AC78, 2, 7, 21, 14).oval(0xC2662A, 4, 8, 19, 13)
    s.box(0x5E9A3C, 7, 10, 8, 10).box(0xF08A2C, 11, 9, 13, 10).box(0xF0E0A8, 15, 11, 16, 11).box(0x5E9A3C, 10, 12, 12, 12)
    return s.line(0x8E6238, (5, 16), (8, 18), (15, 18)).outline()


def drawings():
    s = S().poly(0x2E5E9E, (3, 7), (18, 4), (21, 16), (6, 19)).oval(0x9CC4EC, 9, 8, 15, 14).oval(0x2E5E9E, 11, 10, 13, 12)
    s.line(0x9CC4EC, (5, 9), (8, 9)).line(0x9CC4EC, (16, 12), (19, 14)).line(0x9CC4EC, (7, 16), (18, 14))
    return s.poly(0x5E8EC8, (2, 6), (5, 5), (8, 19), (5, 20)).line(0xBFDCF4, (3, 7), (6, 19)).outline()


def machinery():
    s = S().box(0x4A5058, 2, 10, 21, 20).box(0x6E767E, 3, 11, 20, 13).box(0x343A40, 2, 19, 21, 21)
    s.box(0x7E868E, 3, 4, 9, 10).box(0x5A626A, 4, 5, 8, 9).oval(0x2A2E32, 11, 2, 21, 12).oval(0x8E969E, 12, 3, 20, 11)
    s.oval(0x4A5058, 14, 5, 18, 9).dots(0xC8CED4, (16, 7), (13, 6), (14, 4)).line(0x6A4A2A, (9, 6), (13, 4)).line(0x6A4A2A, (9, 9), (13, 10))
    s.dots(0xD04030, (5, 16)).dots(0x50B050, (8, 16)).dots(0xE0C040, (11, 16)).box(0x2A2E32, 14, 15, 19, 17)
    return s.dots(0x9E5A2A, (3, 18), (20, 14), (12, 18), (4, 13)).outline()


def deck_cannon():
    s = S().oval(0x4A4E54, 4, 11, 19, 22).oval(0x686E76, 6, 13, 17, 20).box(0x7E858E, 7, 10, 16, 18).box(0x5A6068, 7, 15, 16, 18)
    s.box(0x3A3E44, 10, 1, 13, 13).line(0x8A929A, (11, 2), (11, 13)).box(0x2A2D32, 9, 1, 14, 3)
    return s.dots(0x2A2D32, (8, 16), (15, 16), (6, 17), (17, 17)).outline()


def fruit_pie():
    s = S().oval(0x8E949A, 2, 9, 21, 20).oval(0xC8843C, 3, 7, 20, 17).oval(0x9E2440, 5, 8, 18, 15)
    for k in (7, 11, 15):
        s.line(0xE0A85C, (k, 8), (k, 15), w=2)
    return s.line(0xE0A85C, (5, 10), (18, 10)).line(0xE0A85C, (5, 13), (18, 13)).outline()


def straw_hat():
    s = S().oval(0xB8903E, 1, 10, 22, 19).oval(0xDDB85E, 2, 10, 21, 17).oval(0xE8CB7C, 6, 4, 17, 14)
    s.line(0x9E3A2A, (6, 11), (9, 13)).line(0x9E3A2A, (9, 13), (14, 13)).line(0x9E3A2A, (14, 13), (17, 11))
    return s.dots(0xB8903E, (9, 7), (12, 6), (14, 9), (10, 10), (4, 13), (19, 13), (7, 16), (15, 16)).outline()


def castaway():
    s = S()
    for k in range(4):
        s.box((0x8A5E34, 0x7A5230)[k % 2], 1, 5 + k * 4, 22, 8 + k * 4).line(0x5A3A20, (1, 8 + k * 4), (22, 8 + k * 4))
    s.line(0xC8B078, (4, 5), (4, 20)).line(0xC8B078, (19, 5), (19, 20))
    s.box(0x4A6A8A, 8, 10, 15, 16).box(0x3A4454, 8, 16, 15, 18).oval(0xD2A078, 8, 3, 15, 10).box(0x5A3A22, 8, 3, 15, 5)
    s.dots(0x20140E, (10, 7), (13, 7)).line(0xD2A078, (7, 11), (7, 14)).line(0xD2A078, (16, 11), (17, 5))
    return s.outline()


def gold_ring():
    s = S().oval(0xB07818, 5, 7, 18, 20).oval(0xF0C038, 5, 6, 18, 19)
    for x in range(8, 16):
        for y in range(9, 17):
            if (x - 11.5) ** 2 + (y - 12.5) ** 2 < 17:
                s.im.putpixel((x, y), (0, 0, 0, 0))
    return s.dots(0xFFF0A8, (7, 9), (8, 8), (9, 7), (6, 11)).dots(0x8A5A10, (16, 17), (17, 15), (14, 18)).outline()


def diamond():
    s = S().poly(0x9CDCF0, (7, 6), (16, 6), (21, 11), (12, 20), (11, 20), (2, 11)).poly(0xE4F8FF, (7, 6), (16, 6), (14, 11), (9, 11))
    return s.poly(0x5CACD0, (14, 11), (21, 11), (12, 20)).poly(0xC4ECF8, (9, 11), (14, 11), (12, 19)).dots(0xFFFFFF, (5, 10), (9, 7), (10, 7)).outline(0x16303C)


def diamond_necklace():
    s = S()
    for x, y in ((4, 4), (4, 7), (5, 10), (7, 13), (9, 15), (19, 4), (19, 7), (18, 10), (16, 13), (14, 15)):
        s.box(0xD8DCE4, x - 1, y - 1, x, y).dots(0xFFFFFF, (x - 1, y - 1))
    return s.poly(0x9CDCF0, (8, 17), (14, 17), (11, 22)).poly(0xE4F8FF, (9, 17), (13, 17), (11, 19)).outline(0x283038)


def showerhead():
    s = S().line(0x9AA2AA, (18, 3), (12, 9), w=3).line(0xD8DEE4, (17, 3), (12, 8)).oval(0x7E868E, 3, 8, 16, 18).oval(0xB4BCC4, 3, 7, 15, 16)
    return s.dots(0x3A4048, (6, 10), (9, 9), (12, 10), (6, 13), (9, 12), (12, 13), (9, 15)).outline()


def dumbbell():
    s = S().line(0xA8B0B8, (6, 16), (17, 7), w=3).box(0x3E444A, 2, 12, 5, 21).box(0x565E66, 5, 11, 8, 19)
    return s.box(0x565E66, 15, 4, 18, 12).box(0x3E444A, 18, 2, 21, 11).line(0x7E868E, (5, 11), (5, 18)).line(0x7E868E, (15, 4), (15, 11)).outline()


def watering_can():
    s = S().line(0x4E8A5A, (14, 12), (21, 6), w=2).box(0x6EAA78, 19, 4, 22, 7).box(0x4E8A5A, 5, 9, 15, 19).box(0x6EAA78, 5, 9, 8, 18)
    return s.line(0x3A6A44, (3, 16), (2, 12)).line(0x3A6A44, (2, 12), (5, 7)).line(0x3A6A44, (5, 6), (13, 5)).line(0x3A6A44, (13, 5), (14, 9)).box(0x2E5236, 6, 9, 14, 10).outline()


def pretzels():
    s = S()
    for x, y in ((3, 4), (11, 10)):
        s.d.arc((x, y, x + 9, y + 9), 0, 360, fill=rgb(0xA8642A), width=2)
        s.line(0xC07C38, (x + 1, y + 8), (x + 6, y + 3), w=2).line(0xC07C38, (x + 8, y + 8), (x + 3, y + 3), w=2)
        s.dots(0xF4ECD8, (x + 1, y + 3), (x + 5, y + 1), (x + 8, y + 4), (x + 4, y + 5))
    return s.outline()


def chocolate_bar():
    s = S().poly(0x4E2A18, (4, 8), (15, 3), (20, 14), (9, 20)).poly(0xB02A2A, (6, 13), (17, 8), (20, 14), (9, 20)).poly(0xE0C060, (6, 12), (17, 7), (17, 8), (6, 14))
    return s.line(0x7A4A2C, (8, 7), (10, 11)).line(0x7A4A2C, (12, 5), (14, 9)).line(0x7A4A2C, (5, 10), (16, 5)).outline()


def rake():
    s = S().line(0x8A6236, (3, 20), (15, 8), w=2).line(0x7E868E, (11, 4), (19, 12), w=2)
    for k in range(4):
        s.line(0xA8B0B8, (12 + k * 2, 3 + k * 3), (15 + k * 2, 1 + k * 3))
    return s.outline()


def pitchfork():
    s = S().line(0x8A6236, (3, 20), (13, 10), w=2).line(0x7E868E, (11, 8), (16, 13), w=2)
    for x, y in ((11, 8), (13, 10), (15, 12)):
        s.line(0xB4BCC4, (x, y), (x + 6, y - 6))
    return s.outline()


def pruning_shears():
    s = S().line(0xB03A2E, (4, 20), (10, 12), w=2).line(0xB03A2E, (11, 21), (12, 13), w=2).line(0xB8C0C8, (11, 12), (19, 4), w=2)
    return s.line(0x8E969E, (12, 13), (15, 3), w=2).box(0x5A626A, 10, 11, 12, 13).outline()


def cooked_rice():
    s = S().oval(0xF4F0E4, 4, 5, 19, 15).poly(0x4A7AA8, (2, 11), (21, 11), (17, 19), (6, 19)).line(0x7AA8D0, (2, 11), (21, 11)).box(0x34587C, 7, 19, 16, 20)
    return s.dots(0xCCC4B0, (8, 8), (12, 7), (15, 9), (10, 10), (6, 10)).outline()


def crab(c=0xD8542E, d=0x9E3218):
    s = S().oval(d, 5, 9, 18, 18).oval(c, 5, 8, 18, 16).oval(c, 1, 3, 6, 9).oval(c, 17, 3, 22, 9)
    s.dots(0xF4A080, (8, 10), (9, 9), (11, 10)).dots(0x100C0A, (9, 7), (14, 7), (3, 4), (20, 4))
    for y in (13, 16):
        s.line(d, (5, y), (2, y + 2)).line(d, (18, y), (21, y + 2))
    return s.outline()


def fish(c, light, d):
    s = S().poly(d, (15, 12), (21, 6), (20, 12), (21, 18)).oval(c, 2, 7, 17, 17).oval(light, 4, 11, 15, 16).poly(d, (8, 8), (12, 4), (14, 8))
    return s.dots(0x100C0A, (5, 10)).line(d, (7, 9), (7, 14)).dots(d, (10, 11), (12, 13), (13, 10)).outline()


def raw_fish():
    return fish(0x6E90A8, 0xC8D8E0, 0x44647C)


def cooked_fish():
    return fish(0xA8682E, 0xD09A54, 0x6E3E1A)


def dried_fish():
    return fish(0x9E8A5E, 0xC4B486, 0x6A5836)


def patchwork_cloak():
    s = S().poly(0x7A5A3A, (8, 3), (15, 3), (21, 20), (2, 20)).poly(0x4E6A7E, (8, 4), (12, 4), (11, 11), (6, 11)).poly(0x9E4A3A, (12, 11), (17, 10), (19, 17), (12, 18))
    return s.poly(0x7E8A4A, (5, 13), (11, 12), (11, 19), (3, 19)).line(0xD8C8A0, (12, 5), (11, 19)).line(0xD8C8A0, (6, 12), (17, 10)).oval(0x2A1E14, 9, 2, 14, 5).outline()


def bunk():
    s = S().poly(0x6A4A2A, (2, 9), (17, 4), (22, 12), (7, 19)).poly(0x5E7A94, (3, 9), (17, 5), (21, 11), (7, 17)).poly(0xE8E4D8, (3, 9), (8, 7), (11, 14), (7, 16))
    return s.line(0x44607A, (11, 8), (15, 13)).box(0x4A321C, 7, 18, 8, 21).box(0x4A321C, 20, 12, 21, 16).outline()


def flower_pot():
    s = S().poly(0xB85E34, (5, 10), (18, 10), (16, 21), (7, 21)).box(0xD07848, 4, 7, 19, 11).oval(0x3A2618, 6, 6, 17, 9)
    return s.line(0xE09A6C, (7, 12), (8, 19)).line(0x8E4424, (16, 12), (15, 20)).outline()


def wooden_bucket():
    s = S().poly(0x9A6C3C, (4, 9), (19, 9), (17, 21), (6, 21)).oval(0x5A3A1E, 4, 6, 19, 12).oval(0x3A2614, 6, 7, 17, 11)
    s.line(0x6E767E, (5, 13), (18, 13)).line(0x6E767E, (6, 18), (17, 18)).line(0x6E4A26, (9, 13), (9, 21)).line(0x6E4A26, (14, 13), (14, 21))
    s.d.arc((4, 1, 19, 17), 180, 360, fill=rgb(0x8E969E))
    return s.outline()


def ice_pick():
    return S().line(0x8A5A2E, (4, 19), (9, 14), w=4).line(0xC8D0D8, (10, 13), (20, 3)).line(0x9AA2AA, (10, 14), (14, 10)).box(0x6E767E, 9, 13, 11, 15).outline()


def fishing_net():
    s = S()
    for k in range(-16, 24, 5):
        for x in range(3, 21):
            for y in (x + k, 23 - x + k):
                if 4 <= y <= 19 and (x - 11.5) ** 2 / 81 + (y - 11.5) ** 2 / 60 < 1:
                    s.dots(0xC8B888, (x, y))
    s.d.arc((2, 3, 21, 20), 0, 360, fill=rgb(0x8E7A4A))
    return s.dots(0xD8603A, (4, 7), (3, 8), (11, 3), (12, 3), (19, 7), (20, 8)).outline(0x2A2214)


def plastic_bag():
    s = S().poly(0xDCE4EA, (5, 8), (18, 8), (20, 20), (3, 20)).poly(0xB8C4CE, (14, 9), (18, 8), (20, 20), (15, 20))
    s.line(0xDCE4EA, (6, 8), (7, 3), w=2).line(0xDCE4EA, (16, 8), (15, 3), w=2).line(0xFFFFFF, (7, 10), (6, 18)).line(0x9AAAB8, (11, 11), (12, 19))
    return s.outline(0x3A444E)


def beef_jerky():
    s = S().poly(0x7A3420, (3, 6), (18, 3), (20, 7), (5, 11)).poly(0x8E4028, (3, 12), (19, 9), (21, 13), (4, 16)).poly(0x6A2A1A, (5, 17), (18, 15), (19, 19), (6, 21))
    return s.line(0xB86A4A, (5, 8), (16, 5)).line(0xB86A4A, (6, 13), (17, 11)).line(0xA0583C, (8, 18), (16, 17)).outline()


SPRITES = [strongbox, seed_tin, logbook, skeleton, rotting_body, canopy, prickly_pear, whetstone,
           iron_ore, fire_drill, poultice, souwester, foot_wraps, rag_hood, soup, drawings,
           machinery, deck_cannon, fruit_pie, straw_hat, castaway,
           gold_ring, diamond, diamond_necklace, showerhead, dumbbell, watering_can, pretzels, chocolate_bar, rake,
           pitchfork, pruning_shears, cooked_rice, crab, raw_fish, cooked_fish, dried_fish, patchwork_cloak,
           bunk, flower_pot, wooden_bucket, ice_pick, fishing_net, plastic_bag, beef_jerky]
# The tileset's own pictures with the floor or earth painted into them taken out, so
# they stand on whatever they're really on: name -> the ground in it
CUTS = {"t_stairs_up": "t_floor", "t_stairs_down": "t_floor", "t_hole": "t_dirt", "t_pit": "t_dirt",
        "t_pit_shallow": "t_dirt", "t_pit_spiked": "t_dirt", "t_pit_spiked_covered": "t_dirt", "t_dirtmound": "t_dirt"}
# What it looks like in the hand: the same as something like it
HELD = {"sk_rake": "hoe", "sk_pitchfork": "hoe", "sk_pruning_shears": "hoe", "sk_dumbbell": "hammer", "sk_ice_pick": "knife_combat"}
WORN = {"sk_souwester": "hat_hard", "sk_rag_hood": "bandana", "sk_straw_hat": "straw_hat", "sk_patchwork_cloak": "cloak", "boots_rubber": "boots_bunker"}


def main():
    png, idx = os.path.join(GFX, "tiles.png"), os.path.join(GFX, "tiles.idx")
    old = Image.open(png).convert("RGBA")
    per = old.width // T
    rows = BASE_ROWS + (len(SPRITES) + len(CUTS) + per - 1) // per
    new = Image.new("RGBA", (old.width, rows * T), (0, 0, 0, 0))
    new.paste(old.crop((0, 0, old.width, BASE_ROWS * T)), (0, 0))
    lines = [l for l in open(idx, encoding="utf-8").read().split("\n")
             if l and not l.startswith("sk_") and l.split()[0] not in ["overlay_worn_" + w for w in WORN] + ["overlay_wielded_" + w for w in HELD]]
    at = {l.split()[0]: l.split()[1] for l in lines if len(l.split()) > 1}
    for i, f in enumerate(SPRITES):
        k = BASE_ROWS * per + i
        new.paste(f(), (k % per * T, k // per * T))
        lines.append("sk_%s %d -1 0" % (f.__name__, k))
    where = {l.split()[0]: l.split() for l in lines if len(l.split()) > 2}

    def tile(name):
        k = int(where[name][1])
        k = k if k >= 0 else int(where[name][2])
        return old.crop((k % per * T, k // per * T, k % per * T + T, k // per * T + T))
    for i, (n, ground) in enumerate(CUTS.items()):
        k, a, g = BASE_ROWS * per + len(SPRITES) + i, tile(n), tile(ground)
        for x in range(T):
            for y in range(T):
                rim = ground == "t_dirt" and (min(x, y) < 2 or max(x, y) > T - 3)     # its shaded frame
                if rim or a.getpixel((x, y)) == g.getpixel((x, y)):
                    a.putpixel((x, y), (0, 0, 0, 0))
        new.paste(a, (k % per * T, k // per * T))
        lines.append("sk_cut_%s %d -1 0" % (n[2:], k))
    for w, like in WORN.items():
        lines.append("overlay_worn_%s %s -1 0" % (w, at["overlay_worn_" + like]))
    for w, like in HELD.items():
        lines.append("overlay_wielded_%s %s -1 0" % (w, at["overlay_wielded_" + like]))
    new.save(png)
    open(idx, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print(len(SPRITES), "sprites added")


if __name__ == "__main__":
    main()
