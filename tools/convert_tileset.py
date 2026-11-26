"""Turn a CDDA-format tileset's tile_config.json into Deadwater's simple index.

Usage: python tools/convert_tileset.py gfx/ChestHole

Writes <dir>/tiles.idx:
    TILESIZE <w> <h>
    TILESHEET <file> <tiles per row>
    FALLBACK <file> <tiles per row>
    <id> <fg> <bg>          (one per tile id; -1 = none)
fg/bg are indices into the tile sheet (row * tiles_per_row + col).  For
multitile entries (walls, furniture that joins up) the "unconnected" or
"center" piece is used; for entries with several variant sprites, the first.
"""
import json
import os
import sys

from PIL import Image

d = sys.argv[1] if len(sys.argv) > 1 else "gfx/ChestHole"
cfg = json.load(open(os.path.join(d, "tile_config.json"), encoding="utf-8"))
info = cfg["tile_info"][0]
tw, th = info["width"], info["height"]


def first(v):
    if isinstance(v, list):
        if not v:
            return -1
        v = v[0]
        if isinstance(v, dict):  # weighted variants: {"weight": n, "sprite": i}
            v = v.get("sprite", -1)
            if isinstance(v, list):
                v = v[0] if v else -1
    if isinstance(v, dict):
        v = v.get("sprite", -1)
    return v if isinstance(v, int) else -1


lines = ["TILESIZE %d %d" % (tw, th)]
sheet_file = fallback_file = None
count = 0
for sheet in cfg["tiles-new"]:
    f = os.path.basename(sheet["file"])
    im = Image.open(os.path.join(d, f))
    per_row = im.size[0] // tw
    if "ascii" in sheet:
        fallback_file = f
        lines.append("FALLBACK %s %d" % (f, per_row))
        continue
    sheet_file = f
    lines.append("TILESHEET %s %d" % (f, per_row))
    for t in sheet.get("tiles", []):
        fg, bg = first(t.get("fg", -1)), first(t.get("bg", -1))
        if t.get("multitile"):
            subs = {s["id"]: s for s in t.get("additional_tiles", [])}
            for key in ("unconnected", "center"):
                if key in subs and fg == -1:
                    fg = first(subs[key].get("fg", -1))
                    if bg == -1:
                        bg = first(subs[key].get("bg", -1))
        ids = t["id"] if isinstance(t["id"], list) else [t["id"]]
        for i in ids:
            if not i or not i.strip() or " " in i:
                continue  # blank / malformed ids would break the index
            lines.append("%s %d %d" % (i, fg, bg))
            count += 1

open(os.path.join(d, "tiles.idx"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
print("wrote %s: %d ids, %dx%d tiles, sheet %s, fallback %s" % (
    os.path.join(d, "tiles.idx"), count, tw, th, sheet_file, fallback_file))
