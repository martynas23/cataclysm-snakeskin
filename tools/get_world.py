#!/usr/bin/env python3
"""Fetch the mobs, buildings and places pushed on 629fm.com/admin/world into data/custom.

  python tools/get_world.py

Prints what changed, as the commit's subject ("What's new" in the launcher), or nothing at all if
the game already has it.  One with something wrong stays as the game had it, and the others still
come in.  .github/workflows/tiles.yml runs it and makes a build.
"""
import json
import os
import sys
import urllib.request

import world_data

URL = os.environ.get("SNAKESKIN_WORLD_URL", "https://629fm.com/api/snakeskin/world.json")
FOLDER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "data", "custom")


def by_name(entries):
    return {(e["kind"], e["key"]): e for e in entries}


def sound(entries, before, game):
    """The entries that can go in, and what's wrong with the others: [(entry, why)]"""
    now, left_out = by_name(entries), []
    while True:
        lists = world_data.lists_of(game, [e for e in now.values() if not e["retired"]])
        wrong = [(name, why) for name, e in now.items() for why in [world_data.fault(e, game, lists)] if why]
        if not wrong:
            return list(now.values()), left_out
        for name, why in wrong:
            left_out.append((now[name], why))
            old = before.get(name)
            if old and old != now[name]:
                now[name] = old
            else:
                del now[name]


def told(new, old, game):
    """What changed, for the players"""
    title = lambda name, e: e["data"].get("title", name[1]) if name[1] not in game[name[0]] else name[1]
    kinds = {"New": [], "Changed": [], "Gone": [], "As it used to be": []}
    for name in sorted(set(new) | set(old), key=lambda n: (world_data.KINDS.index(n[0]), n[1])):
        now, was = new.get(name), old.get(name)
        if now == was:
            continue
        ours = name[1] in game[name[0]]
        alive, lived = bool(now and not now["retired"]), bool(was and not was["retired"])
        if not alive and not lived:
            continue
        what = ("Changed" if alive else "As it used to be") if ours or (alive and lived) else "New" if alive else "Gone"
        kinds[what].append(title(name, now or was).replace("_", " "))
    parts = ["%s: %s" % (k, ", ".join(v) if len(v) <= 5 else "%d things" % len(v)) for k, v in kinds.items() if v]
    return ". ".join(parts) or "Small changes to the world"


def main():
    request = urllib.request.Request(URL, headers={"User-Agent": "Snakeskin"})
    with urllib.request.urlopen(request, timeout=60) as answer:
        feed = json.loads(answer.read())
    if feed.get("format") != 1 or not isinstance(feed.get("entries"), list):
        raise SystemExit("That isn't the world")
    file, before = os.path.join(FOLDER, "world.json"), []
    if os.path.exists(file):
        with open(file, encoding="utf-8") as f:
            before = json.load(f)["entries"]
    game = world_data.read_world()
    entries, left_out = sound(feed["entries"], by_name(before), game)
    for e, why in left_out:
        print("::warning::%s %s isn't in: %s" % (e.get("kind"), e.get("key"), why), file=sys.stderr)
    new, old = by_name(entries), by_name(before)
    if new == old:
        return
    world_data.write_custom(entries, FOLDER, game)
    print(told(new, old, game))


if __name__ == "__main__":
    main()
