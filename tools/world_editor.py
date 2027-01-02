"""What the world editor on 629fm.com/admin/world knows about the game: every mob, building and place as it is,
the names they can be made from, and the tileset's creatures that nothing in the game uses yet.

Usage: python tools/world_editor.py <629fm-N>/629fm/apps/web/src/data/world

Run it again when any of that changes (and tools/tile_editor.py, whose pictures the page shows), then publish the
site.  tools/get_world.py brings back what was pushed there.
"""

import json
import os
import re
import sys

from PIL import Image

import world_data as world
from tile_audit import GFX, alias, ids

ACROSS = 16


def creatures():
    """{id: its place in creatures.png}, and the picture"""
    sheet = Image.open(os.path.join(GFX, "tiles.png")).convert("RGBA")
    used = {l for k, v in alias.items() if k.startswith("monster:") for l in v.split("+")} | {"mon_wolf"}
    there, cells = {}, []
    for i, (fg, _) in sorted(ids.items()):
        if i.startswith("mon_") and "@" not in i and "_season_" not in i and i not in used and fg >= 0:
            c = sheet.crop((fg % 16 * 24, fg // 16 * 24, fg % 16 * 24 + 24, fg // 16 * 24 + 24))
            if c.getbbox():
                there[i] = len(cells)
                cells.append(c)
    im = Image.new("RGBA", (ACROSS * 24, (len(cells) + ACROSS - 1) // ACROSS * 24))
    for k, c in enumerate(cells):
        im.paste(c, (k % ACROSS * 24, k // ACROSS * 24))
    return there, im


def signs(file):
    """[name, its letter, its colour, can something stand on it] of everything in one of the game's files"""
    out = []
    for name, lines in world.blocks(os.path.join(world.DATA, file)):
        glyph = next((world.pair(l)[1].split() for l in lines if world.pair(l)[0] == "glyph"), ["?", "white"])
        cost = next((int(world.pair(l)[1].split()[0]) for l in lines if world.pair(l)[0] == "movecost"), 0)
        out.append([name.lower() if file == "terrain.dat" else name, glyph[0], glyph[1], int(cost > 0)])
    return out


def loot():
    """{group: what's in it, the likeliest first}"""
    out = {}
    for name, lines in world.blocks(os.path.join(world.DATA, "item_groups.dat")):
        things = []
        for l in lines:
            k, v = world.pair(l)
            if k in ("items", "groups", "item_groups"):
                things += [(-o["w"], re.sub(r"^c:\d+ ", "", o["v"])) for o in world.options(v)]
        out[name] = [v for _, v in sorted(things)]
    return out


def by_the_road():
    """Buildings the game turns to face the road: drawn with that side at the top"""
    return [n for n, lines in world.blocks(os.path.join(world.DATA, "world_terrain.dat"))
            if any(world.pair(l)[0] == "flags" and "face_road" in l.lower() for l in lines)]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    game = world.read_world()
    there, picture = creatures()
    known = dict(game, terrain=signs("terrain.dat"), furniture=signs("furniture.dat"), fields=world.names("fields.dat"),
                 items=sorted(set(world.item_names())), loot=loot(), roadside=by_the_road(),
                 creatures=there, colours=world.COLOURS,
                 houses=world.HOUSES, sizes=world.SIZES, senses=world.SENSES, damage=world.DAMAGE, goals=world.GOALS,
                 habits=world.HABITS, abilities=world.ABILITIES)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "world.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(known, f, separators=(",", ":"))
    picture.save(os.path.join(out, "creatures.png"), optimize=True)
    print("%d mobs, %d buildings, %d spare creatures" % (len(game["mob"]), len(game["building"]), len(there)))


if __name__ == "__main__":
    main()
