"""Contact sheet of what tile every Snakeskin thing gets.

Usage: python tools/tile_audit.py [out.png]

Reads data/terrain.dat, furniture.dat, monsters.dat, fields.dat, resolves each
name the same way tiles.cpp does (tiles_map.txt alias, then t_/f_/mon_/fd_ +
name) and draws one row per thing: the sprite (or "--" when it falls back to a
letter), the name, and the tile id.  Handy after adding terrain or monsters.
"""
import os
import re
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GFX = os.path.join(ROOT, "gfx", "ChestHole")
DATA = os.path.join(ROOT, "data")

ids = {}
for line in open(os.path.join(GFX, "tiles.idx"), encoding="utf-8"):
    p = line.split()
    if len(p) >= 3 and p[0] not in ("TILESIZE", "TILESHEET", "FALLBACK"):
        try:
            ids[p[0]] = (int(p[1]), int(p[2]))
        except ValueError:
            pass

alias = {}
for line in open(os.path.join(DATA, "tiles_map.txt"), encoding="utf-8"):
    line = line.rstrip("\r\n")
    if not line or line.startswith("#") or ":" not in line or " = " not in line:
        continue
    kind, rest = line.split(":", 1)
    name, tid = rest.split(" = ", 1)
    alias[kind + ":" + name.strip()] = tid.strip()


def norm(s):
    s = s.lower().replace(" ", "_").replace("-", "_")
    return re.sub(r"[^a-z0-9_]", "", s)


PREFIX = {"terrain": "t_", "furniture": "f_", "monster": "mon_", "field": "fd_",
          "item": ""}


def resolve(kind, name):
    tries = []
    if kind + ":" + name in alias:
        tries.append(alias[kind + ":" + name])
    tries.append(PREFIX[kind] + norm(name))
    for t in tries:
        if t == "none":
            return "(nothing)", (-1, -1)
        layers = t.split("+")
        if all(l in ids or l.startswith(("boat_", "draw_")) for l in layers):
            fg, bg = -1, -1
            for l in layers:
                if l in ids:
                    lfg, lbg = ids[l]
                    bg = lbg if bg < 0 else bg
                    fg = lfg if lfg >= 0 else fg
            return t, (fg, bg)
    return None, (-1, -1)


def names(fn):
    out = []
    for line in open(os.path.join(DATA, fn), encoding="utf-8", errors="replace"):
        st = line.strip()
        if st[:5].lower() == "name:" and (line[:5].lower() == "name:" or fn == "items.dat"):
            if line[:5].lower() != "name:" and line[:4].strip() == "" and line.startswith("    "):
                continue      # nested names (sub-blocks), not items
            out.append(st[5:].strip())
    return out


things = []
for kind, fn in (("terrain", "terrain.dat"), ("furniture", "furniture.dat"),
                 ("monster", "monsters.dat"), ("field", "fields.dat"),
                 ("item", "items.dat")):
    for n in names(fn):
        things.append((kind, n))

def contact_sheet(out):
    sheet = Image.open(os.path.join(GFX, "tiles.png")).convert("RGBA")
    TW = 24
    per_row = sheet.size[0] // TW

    def sprite(i):
        return sheet.crop(((i % per_row) * TW, (i // per_row) * TW,
                           (i % per_row) * TW + TW, (i // per_row) * TW + TW))

    S = 48
    cols = 3
    rows = (len(things) + cols - 1) // cols
    cw = 330
    img = Image.new("RGB", (cols * cw, rows * (S + 4) + 4), (20, 20, 20))
    d = ImageDraw.Draw(img)
    missing = []
    for k, (kind, n) in enumerate(things):
        x = (k // rows) * cw + 4
        y = (k % rows) * (S + 4) + 4
        tid, (fg, bg) = resolve(kind, n)
        cell = Image.new("RGBA", (TW, TW), (0, 0, 0, 255))
        if bg >= 0:
            cell.alpha_composite(sprite(bg))
        if fg >= 0:
            cell.alpha_composite(sprite(fg))
        if tid:
            img.paste(cell.resize((S, S), Image.NEAREST).convert("RGB"), (x, y))
        else:
            d.text((x + 14, y + 18), "--", fill=(255, 80, 80))
            missing.append(kind + ": " + n)
        d.text((x + S + 6, y + 8), "%s: %s" % (kind[0], n), fill=(230, 230, 230))
        d.text((x + S + 6, y + 26), tid or "(letter)", fill=(140, 180, 255))

    img.save(out)
    print("wrote", out, "-", len(things), "things,", len(missing), "without tiles")
    for m in missing:
        print("  ", m)


if __name__ == "__main__":
    contact_sheet(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "tile_audit.png"))
