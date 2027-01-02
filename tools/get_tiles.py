#!/usr/bin/env python3
"""Fetch the hand-drawn tiles pushed on 629fm.com into gfx/drawn.tiles.

  python tools/get_tiles.py

Prints what changed, as the commit's subject ("What's new" in the launcher), or nothing at all if
the game already has them.  .github/workflows/tiles.yml runs it and makes a build.
"""
import json
import os
import re
import struct
import urllib.request

URL = os.environ.get("SNAKESKIN_TILES_URL", "https://629fm.com/api/snakeskin/tiles.bin")
FILE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gfx", "drawn.tiles")


def read_pack(data):
    """The pictures by name.  Fails on anything that isn't whole (see drawn.cpp)."""
    total = 0x811C9DC5
    for byte in data[:-4]:
        total = (total ^ byte) * 0x01000193 & 0xFFFFFFFF
    if data[:8] != b"SKTILES1" or struct.pack("<I", total) != data[-4:]:
        raise SystemExit("That isn't a whole tile file")
    tiles, at = {}, 12
    for _ in range(struct.unpack_from("<I", data, 8)[0]):
        name = data[at + 1:at + 1 + data[at]].decode("ascii")
        at += 1 + data[at]
        w, h, colours = struct.unpack_from("<HHH", data, at)
        size = 6 + (colours * 4 + w * h if colours else w * h * 4)
        tiles[name] = data[at:at + size]
        at += size
    return tiles


def made_mobs():
    """{"m_12": "marsh stalker"}: whose own pictures they are (tools/get_world.py)"""
    file = os.path.join(os.path.dirname(os.path.dirname(FILE)), "data", "custom", "world.json")
    if not os.path.exists(file):
        return {}
    with open(file, encoding="utf-8") as f:
        return {"m_%d" % e["number"]: e["data"].get("title", e["key"]) for e in json.load(f)["entries"] if e["kind"] == "mob"}


def plain(name):
    if re.match(r"m_\d+$", name):
        return made_mobs().get(name, "a creature")
    name = re.sub(r"\.bg$", "", name)
    name = re.sub(r"^(overlay_(wielded|worn)|t|f|fd|mon|sk|x)_", "", name)
    return re.sub(r"[_@.]+", " ", name.replace("_season", "")).strip()


def told(names, some, many):
    names = sorted({plain(n) for n in names})
    return some % ", ".join(names) if len(names) <= 5 else many % len(names)


def main():
    request = urllib.request.Request(URL, headers={"User-Agent": "Snakeskin"})
    with urllib.request.urlopen(request, timeout=60) as answer:
        data = answer.read()
    new, old = read_pack(data), {}
    if os.path.exists(FILE):
        with open(FILE, "rb") as f:
            old = read_pack(f.read())
    if new == old:
        return
    with open(FILE, "wb") as f:
        f.write(data)
    drawn = [n for n in new if new[n] != old.get(n)]
    if drawn:
        print(told(drawn, "New hand-drawn tiles: %s", "%d new hand-drawn tiles"))
    else:
        print(told(set(old) - set(new), "Back to the old tiles: %s", "%d tiles back to the old ones"))


if __name__ == "__main__":
    main()
