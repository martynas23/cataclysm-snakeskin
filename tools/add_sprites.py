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


SPRITES = [strongbox, seed_tin, logbook, skeleton, rotting_body, canopy, prickly_pear, whetstone,
           iron_ore, fire_drill, poultice, souwester, foot_wraps, rag_hood, soup, drawings]
WORN = {"sk_souwester": "hat_hard", "sk_rag_hood": "bandana", "boots_rubber": "boots_bunker"}


def main():
    png, idx = os.path.join(GFX, "tiles.png"), os.path.join(GFX, "tiles.idx")
    old = Image.open(png).convert("RGBA")
    per = old.width // T
    rows = BASE_ROWS + (len(SPRITES) + per - 1) // per
    new = Image.new("RGBA", (old.width, rows * T), (0, 0, 0, 0))
    new.paste(old.crop((0, 0, old.width, BASE_ROWS * T)), (0, 0))
    lines = [l for l in open(idx, encoding="utf-8").read().split("\n")
             if l and not l.startswith("sk_") and l.split()[0] not in ["overlay_worn_" + w for w in WORN]]
    at = {l.split()[0]: l.split()[1] for l in lines if len(l.split()) > 1}
    for i, f in enumerate(SPRITES):
        k = BASE_ROWS * per + i
        new.paste(f(), (k % per * T, k // per * T))
        lines.append("sk_%s %d -1 0" % (f.__name__, k))
    for w, like in WORN.items():
        lines.append("overlay_worn_%s %s -1 0" % (w, at["overlay_worn_" + like]))
    new.save(png)
    open(idx, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print(len(SPRITES), "sprites added")


if __name__ == "__main__":
    main()
