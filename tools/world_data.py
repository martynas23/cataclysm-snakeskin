#!/usr/bin/env python3
"""The game's mobs, buildings and places as plain data, and back: what 629fm.com/admin/world edits.

  python tools/world_data.py roundtrip <folder>     every one of ours, unchanged, as if the editor had pushed it

read_world()     what the game comes with (tools/world_editor.py gives it to the site)
faults(entry)    what's wrong with one the editor pushed, if anything
write_custom()   data/custom, from what the editor pushed (tools/get_world.py)

An entry is {"kind": "mob" | "building" | "nature" | "town" | "ruin", "key": its name in the game's files,
"number": one of its own, never used again, "retired": no longer placed, "data": {...}}.  src/custom.cpp
says what the game makes of the files.
"""
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "data")
KINDS = ("mob", "building", "nature", "town", "ruin")
SIZES = ("tiny", "small", "medium", "large", "huge")
SENSES = ("sight", "sound", "echolocation", "smell", "omniscient")
DAMAGE = ("bash", "cut", "pierce", "fire")
GOALS = ("attack_enemies", "attack_neutrals", "flee", "eat_corpses", "collect_items")
HABITS = ("fields", "swims", "water_only")
COLOURS = ("black", "ltgray", "red", "green", "blue", "cyan", "magenta", "brown", "dkgray", "white", "ltred",
           "ltgreen", "ltblue", "ltcyan", "pink", "yellow")
HOUSES = ("cottage", "longhouse", "store", "workshop", "shed", "chapel", "clinic", "hut", "warehouse")
TOWNS = ("settlers", "military", "faith", "traders", "bandits", "nomads", "medics", "machinists")
# An ability's own lines: "word" alone, a number, dice, or a list ("w:5 zombie / w:1 drowned")
ABILITIES = {
    "summon": {"monster": "mobs", "number": "dice", "range": "number", "max_summons": "number"},
    "signal": {"signal": "text", "range": "number"},
    "terrain": {"terrain": "terrain", "range": "number", "tiles_affected": "dice", "damage": "dice",
                "always_replace": "word"},
    "teleport": {"range": "number", "always_use_max_range": "word", "controlled": "word", "phase": "word"},
    "fields": {"field_type": "fields", "range": "number", "duration": "dice", "tiles_affected": "dice",
               "affect_all_tiles": "word", "affect_self": "word"},
}
SIDE = 25
NAME = re.compile(r"^[a-z0-9][a-z0-9 '-]{0,39}$")
TEXT = re.compile(r"^[^\x00-\x1f\x7f-\uffff#/:=]{1,60}$")      # what a line of the game's files can hold
DICE = re.compile(r"^\s*(\d{1,4}d\d{1,4}|\d{1,5})(\s*[+-]\s*(\d{1,4}d\d{1,4}|\d{1,5}))*\s*$")


def text_of(path):
    with open(path, encoding="latin-1", newline="") as f:
        return f.read().replace("\r\n", "\n")


def blocks(path):
    """[(name, its lines)], the way src/custom.cpp cuts a file up"""
    out = []
    for line in text_of(path).split("\n"):
        if line[:5].lower() == "name:":
            out.append((line[5:].strip(), []))
        if out:
            out[-1][1].append(line)
    return out


def names(file):
    return [n for n, _ in blocks(os.path.join(DATA, file))]


def item_names():
    """items.dat nests: an item's name is two in, what it holds deeper"""
    return [m.group(1).strip() for m in re.finditer(r"^ {0,2}name:(.*)$", text_of(os.path.join(DATA, "items.dat")), re.M)]


def options(line, fallback=10):
    """"w:5 dirt / grass" -> [{"w": 5, "v": "dirt"}, {"w": 10, "v": "grass"}]"""
    out = []
    for part in re.split(r"(?:^|\s)/(?:\s|$)", line.strip()):
        w, words = fallback, []
        for word in part.split():
            if word[:2].lower() == "w:":
                w = int(re.match(r"-?\d*", word[2:]).group() or 0)
            else:
                words.append(word)
        out.append({"w": w, "v": " ".join(words)})
    return out


def option_line(opts):
    return " / ".join("w:%d %s" % (o["w"], o["v"]) for o in opts)


# ---- Mobs -------------------------------------------------------------------------------------------

def pair(line):
    head, _, rest = line.partition(":")
    return head.strip().lower(), rest.strip()


def parse_attack(lines, ranged):
    a = {"you": "", "they": "", "weight": 10, "speed": 100, "damage": {}}
    a.update({"charge": 0, "range": 1, "rounds": 1, "pellets": 1, "variance": "0", "pierce": {}, "wake": None,
              "target": None} if ranged else {"hit": 0})
    while lines:
        line = lines.pop(0)
        k, v = pair(line)
        if line.lower() == "done":
            return a
        if k == "verb":
            a["you"], a["they"] = [p.strip() for p in v.split("/")]
        elif k in ("weight", "speed", "range", "rounds", "pellets"):
            a[k] = int(v)
        elif k in ("charge", "charge_time"):
            a["charge"] = int(v)
        elif k == "to_hit":
            a["hit"] = int(v)
        elif k == "variance":
            a["variance"] = v
        elif k == "armor_pierce":
            kind, n = v.split()
            a["pierce"][kind] = int(n)
        elif k in ("wake_field", "target_field"):
            pool = {"type": "", "duration": "1", "tiles": "1"}
            while lines:
                kk, vv = pair(lines.pop(0))
                if kk == "done":
                    break
                pool[kk] = vv
            a[k.split("_")[0]] = pool
        elif k in DAMAGE:
            a["damage"][k] = int(v)
        else:
            raise ValueError("attack: " + line)
    return a


def sounds(chance, volume, line):
    return {"chance": chance, "volume": volume, "sounds": options(line, 0) if line else []}


def parse_mob(lines, m):
    """One block's lines over the values it starts with"""
    own = set()
    lines = [re.sub(r"\s+", " ", l).strip() for l in lines]
    lines = [l for l in lines if l and l[0] != "#"]

    def fresh(what, empty):
        if what not in own:
            own.add(what)
            m[what] = empty
        return m[what]
    while lines:
        line = lines.pop(0)
        k, v = pair(line)
        if line.lower() == "done":
            break
        if k == "name":
            pass
        elif k == "display_name":
            m["title"] = v
        elif k == "name_plural":
            m["plural"] = v
        elif k == "genus":
            m["family"] = v
        elif k == "glyph":
            m["glyph"] = ["ltgray" if g == "gray" else g for g in v.split()]
        elif k in ("size", "hp", "photo"):
            m[k] = v
        elif k in ("speed", "accuracy", "dodge", "chance"):
            m[k] = int(v)
        elif k == "senses":
            m["senses"] = [s for s in v.split() if s in SENSES]     # not "hearing": the game never knew that word
        elif k == "armor":
            armor = fresh("armor", {})
            while True:
                part = lines.pop(0).split()
                if part[0].lower() == "done":
                    break
                armor[part[0].lower()] = int(part[1])
        elif k == "attack":
            fresh("attacks", []).append(parse_attack(lines, False))
        elif k == "ranged_attack":
            fresh("ranged", []).append(parse_attack(lines, True))
        elif k == "ability":
            a = {"type": v, "freq": 0, "weight": 10, "ap": 0, "hp": 0, "verb": "", "props": {}}
            while True:
                line = lines.pop(0)
                if line.lower() == "done":
                    break
                kk, vv = pair(line)
                if kk in ("freq", "frequency"):
                    a["freq"] = int(vv)
                elif kk in ("weight", "verb"):
                    a[kk] = vv if kk == "verb" else int(vv)
                elif kk in ("ap_cost", "hp_cost"):
                    a[kk[:2]] = int(vv)
                else:
                    a["props"][kk] = vv if vv else True
            fresh("abilities", []).append(a)
        elif k == "loot":
            loot = fresh("loot", [])
            got = re.match(r"(\d+)% (?:(\d+)-(\d+)x )?(.*)$", v)
            if got:
                loot.append({"pct": int(got[1]), "lo": int(got[2] or 1), "hi": int(got[3] or 1),
                             "items": got[4].split(" / ")})
        elif k == "ai":
            while True:
                line = lines.pop(0)
                if line.lower() == "done":
                    break
                kk, vv = pair(line)
                if kk in ("awareness", "attention"):
                    m[kk] = int(vv)
                elif kk == "recognizes":
                    m["habits"] = m["habits"] + [vv]
                elif kk == "goals":
                    while True:
                        line = lines.pop(0)
                        if line.lower() == "done":
                            break
                        if line not in m["goals"]:
                            m["goals"] = m["goals"] + [line]
                else:
                    raise ValueError("AI: " + line)
        elif k in ("idle_sound_chance", "idle_sound_volume", "attack_sound_chance", "attack_sound_volume"):
            which, _, what = k.split("_")
            m[which] = dict(m[which], **{what: int(v)})
        elif k in ("idle_sounds", "attack_sounds"):
            m[k.split("_")[0]] = dict(m[k.split("_")[0]], sounds=options(v, 0))
        else:
            raise ValueError("mob: " + line)
    return m


def read_mobs():
    empty = {"title": "", "plural": "", "family": "", "glyph": ["?", "white", "black"], "chance": 100, "size": "medium",
             "hp": "1", "speed": 100, "accuracy": 0, "dodge": 0, "senses": [], "armor": {}, "attacks": [], "ranged": [],
             "abilities": [], "loot": [], "habits": [], "goals": [], "awareness": 0, "attention": 0,
             "idle": sounds(0, 0, ""), "attack": sounds(0, 0, ""), "photo": ""}
    families, mobs = {}, {}
    for name, lines in blocks(os.path.join(DATA, "monster_genera.dat")):
        lines = [l for l in lines[1:] if l.strip() and l.strip()[0] != "#"]
        title = name
        while lines and lines[0].strip().lower() != "default:":
            k, v = pair(lines.pop(0))
            if k == "display_name":
                title = v
        families[name] = (title, parse_mob(lines[1:], json.loads(json.dumps(empty))))
    for name, lines in blocks(os.path.join(DATA, "monsters.dat")):
        family = [pair(l)[1] for l in lines if pair(l)[0] == "genus"][0]
        start = json.loads(json.dumps(families[family][1]))
        start["title"] = name
        mobs[name] = parse_mob(lines, start)
        mobs[name]["plural"] = mobs[name]["plural"] or mobs[name]["title"] + "s"
    return {n: t for n, (t, _) in families.items()}, mobs


def sound_lines(which, s):
    if not s["sounds"]:
        return []
    return ["  %s_sound_chance: %d" % (which, s["chance"]), "  %s_sound_volume: %d" % (which, s["volume"]),
            "  %s_sounds: %s" % (which, option_line(s["sounds"]))]


def attack_lines(a, ranged):
    out = ["  ranged_attack:" if ranged else "  attack:", "    verb: %s / %s" % (a["you"], a["they"]),
           "    weight: %d" % a["weight"], "    speed: %d" % a["speed"]]
    if ranged:
        out += ["    charge: %d" % a["charge"], "    range: %d" % a["range"], "    rounds: %d" % a["rounds"],
                "    pellets: %d" % a["pellets"], "    variance: %s" % a["variance"]]
        out += ["    armor_pierce: %s %d" % p for p in a["pierce"].items()]
    else:
        out.append("    to_hit: %d" % a["hit"])
    out += ["    %s: %d" % d for d in a["damage"].items()]
    for which in ("wake", "target") if ranged else ():
        if a[which]:
            out += ["    %s_field:" % which] + ["      %s: %s" % p for p in a[which].items()] + ["    done"]
    return out + ["  done"]


def mob_block(e, known):
    m = e["data"]
    chance = 0 if e["retired"] and m["family"] != e["key"] else m["chance"]
    out = ["name: " + e["key"], "# id %d" % e["number"], "  display_name: " + m["title"], "  name_plural: " + m["plural"],
           "  genus: " + m["family"], "  replace", "  glyph: " + " ".join(m["glyph"]), "  size: " + m["size"],
           "  hp: " + m["hp"], "  speed: %d" % m["speed"], "  accuracy: %d" % m["accuracy"], "  dodge: %d" % m["dodge"],
           "  chance: %d" % chance, "  senses: " + " ".join(m["senses"]), "  armor:"]
    out += ["    %s %d" % p for p in m["armor"].items()] + ["  done"]
    for a in m["attacks"]:
        out += attack_lines(a, False)
    for a in m["ranged"]:
        out += attack_lines(a, True)
    for a in m["abilities"]:
        props = dict(a["props"])
        if "monster" in props:             # a mob that's been taken back can't be summoned
            there = [o for o in options(props["monster"]) if o["v"] in known["mob"]]
            if not there:
                continue
            props["monster"] = option_line(there)
        out += ["  ability: " + a["type"], "    freq: %d" % a["freq"], "    weight: %d" % a["weight"],
                "    ap_cost: %d" % a["ap"], "    hp_cost: %d" % a["hp"], "    verb: " + a["verb"]]
        out += ["    " + (k if v is True else "%s: %s" % (k, v)) for k, v in props.items()] + ["  done"]
    out += ["  AI:", "    awareness: %d" % m["awareness"], "    attention: %d" % m["attention"]]
    out += ["    recognizes: " + h for h in m["habits"]] + ["    goals:"] + ["      " + g for g in m["goals"]]
    out += ["    done", "  done"] + sound_lines("idle", m["idle"]) + sound_lines("attack", m["attack"])
    for l in m["loot"]:
        out.append("  loot: %d%% %s%s" % (l["pct"], "" if (l["lo"], l["hi"]) == (1, 1) else "%d-%dx " % (l["lo"], l["hi"]),
                                         " / ".join(l["items"])))
    if m["photo"] and m["photo"] in known["mob"]:
        out.append("  photo: " + m["photo"])
    return "\n".join(out + ["done", ""])


# ---- Buildings --------------------------------------------------------------------------------------

def parse_spec(name, lines):
    s = {"name": name, "subname": "", "level": 0, "weight": 100, "neighbors": 0, "adjacent": False, "adjOn": "",
         "flags": [], "base": "", "lines": [], "map": []}
    kind, in_map = "", False
    for line in lines[1:]:
        if in_map:
            if line.strip().lower() == "endmap":
                in_map = False
            else:
                s["map"].append(line)
            continue
        line = line.strip()
        k, v = pair(line)
        if line.lower() == "done":
            break
        if k == "map" and not v:
            in_map = True
        elif k == "type":
            kind = v
        elif k in ("subname", "adj_on", "adjacent_on"):
            s["subname" if k == "subname" else "adjOn"] = v
        elif k in ("level", "floor"):
            s["level"] = int(v.split()[0])
        elif k in ("weight", "neighbors"):
            s[k] = int(v.split()[0])
        elif line.lower() == "adjacent":
            s["adjacent"] = True
        elif k == "flags":
            s["flags"] += v.split()
        elif k == "base_terrain":
            s["base"] = v
        elif line and line[0] != "#":
            s["lines"].append(line)
    s["map"] = s["map"] or [" " * SIDE] * SIDE        # all of it is the base terrain
    return kind, s


def read_buildings():
    out = {}
    for name, lines in blocks(os.path.join(DATA, "world_terrain.dat")):
        b = {"title": name, "glyph": ["?", "white", "black"], "shop": False, "specs": []}
        for line in lines:
            k, v = pair(line)
            if k == "display_name":
                b["title"] = v
            elif k == "glyph":
                b["glyph"] = v.split()
            elif k == "flags":
                b["shop"] = b["shop"] or "shop" in v.split()
        out[name] = b
    for path in sorted(glob.glob(os.path.join(DATA, "mapgen", "*.map"))):
        for name, lines in blocks(path):
            kind, s = parse_spec(name, lines)
            if kind in out:
                out[kind]["specs"].append(s)
    return out


def spec_block(kind, s, weight=None):
    out = ["name: " + s["name"]]
    if s["subname"]:
        out.append("subname: " + s["subname"])
    out.append("type: " + kind)
    if s["flags"]:
        out.append("flags: " + " ".join(s["flags"]))
    if s["adjacent"]:
        out.append("adjacent")
    if s["adjOn"]:
        out.append("adj_on: " + s["adjOn"])
    out += ["neighbors: %d" % s["neighbors"], "level: %d" % s["level"],
            "weight: %d" % (s["weight"] if weight is None else weight)]
    if s["base"]:
        out.append("base_terrain: " + s["base"])
    return "\n".join(out + s["lines"] + ["map:"] + s["map"] + ["endmap", "done", ""])


def land_block(e):
    b = e["data"]
    return "\n".join(["Name: " + e["key"], "# id %d" % e["number"], "  Display_name: " + b["title"],
                      "  Glyph: " + " ".join(b["glyph"]),
                      "  Flags: face_road" + (" shop" if b["shop"] and not e["retired"] else ""),
                      "  Road_cost: 500", "  Spread_cost: 10", "Done", ""])


# ---- Places -----------------------------------------------------------------------------------------

def biome_of(land):
    return "grassland" if land == "field" else land


def read_places():
    nature, towns, ruins, now = {}, {}, {}, None
    for line in text_of(os.path.join(DATA, "places.dat")).split("\n"):
        line = line.strip()
        if not line or line[0] == "#":
            continue
        k, v = pair(line)
        if k == "nature":
            now = nature.setdefault(v, {"animals": [], "bonuses": None, "roads": None})
        elif k == "town":
            now = towns.setdefault(v, {"lo": 4, "hi": 7, "buildings": {}})
        elif k == "ruin":
            now = ruins.setdefault(v, {"title": v, "difficulty": 1, "tiles": []})
        elif k == "animals":
            g = re.match(r"1 in (\d+), (\d+)-(\d+) (.*?)( \(not home\))?$", v)
            now["animals"].append({"family": g[4], "oneIn": int(g[1]), "lo": int(g[2]), "hi": int(g[3]), "notHome": bool(g[5])})
        elif k == "houses":
            now["lo"], now["hi"] = map(int, v.split("-"))
        elif k == "building":
            n, what = v.split(" ", 1)
            now["buildings"][what] = int(n)
        elif k == "difficulty":
            now["difficulty"] = int(v)
        elif k == "tiles":
            now["tiles"] = v.split(" / ")
    for name, lines in blocks(os.path.join(DATA, "biomes.dat")):
        land = "field" if name == "grassland" else name
        got = dict(pair(l) for l in lines)
        if name in ("ocean", "lake", "city") or (name != "grassland" and got["terrain"].split()[-1] not in name):
            continue
        n = nature.setdefault(land, {"animals": [], "bonuses": None, "roads": None})
        for mine, theirs in (("bonuses", "bonuses"), ("roads", "road_bonuses")):
            n[mine] = options(got[theirs]) if theirs in got else []
    return nature, towns, ruins


def places_block(e, known):
    d, kind = e["data"], e["kind"]
    if kind == "nature":
        out = ["nature: " + e["key"]]
        for a in d["animals"]:
            if a["family"] in known["family"]:
                out.append("  animals: 1 in %d, %d-%d %s%s" % (a["oneIn"], a["lo"], a["hi"], a["family"], " (not home)" if a["notHome"] else ""))
        for mine, theirs in (("bonuses", "bonuses"), ("roads", "road_bonuses")):
            if d[mine] is not None:
                there = [o for o in d[mine] if o["v"] in known["land"] and o["w"] > 0]
                out.append("  %s: %s" % (theirs, option_line(there) if there else "none"))
    elif kind == "town":
        out = ["town: " + e["key"], "  houses: %d-%d" % (d["lo"], d["hi"])]
        there = {k: w for k, w in d["buildings"].items() if k in known["house"] and w > 0}
        out += ["  building: %d %s" % (w, k) for k, w in (there or {"cottage": 1}).items()]
    else:
        tiles = [t for t in d["tiles"] if t in known["land"]]
        if not tiles:
            tiles = ["house"]
        out = ["ruin: " + d["title"], "# id %d" % e["number"], "  difficulty: %d" % d["difficulty"], "  tiles: " + " / ".join(tiles)]
        if e["retired"]:
            out.append("  retired")
    return "\n".join(out + ["done", ""])


def read_world():
    """Everything the game comes with"""
    families, mobs = read_mobs()
    nature, towns, ruins = read_places()
    return {"families": families, "mob": mobs, "building": read_buildings(), "nature": nature, "town": towns, "ruin": ruins}


# ---- What the editor pushed ---------------------------------------------------------------------------

class Fault(Exception):
    pass


def need(ok, what, *words):
    if not ok:
        raise Fault(what % words if words else what)


def whole(v, lo, hi, what):
    need(isinstance(v, int) and not isinstance(v, bool) and lo <= v <= hi, "%s has to be from %d to %d", what, lo, hi)


def dice(v, what):
    need(isinstance(v, str) and len(v) < 40 and DICE.match(v), "%s: '%s' isn't a number or dice like 3d6 + 10", what, v)


def words(v, what):
    need(isinstance(v, str) and TEXT.match(v) and v == v.strip(), "%s: '%s' can't be written in the game", what, v)


def check_glyph(g):
    need(isinstance(g, list) and len(g) == 3 and isinstance(g[0], str) and re.match(r"^[!-~]$", g[0]) and g[0] != "#" and
         g[1] in COLOURS and g[2] in COLOURS, "its letter isn't one the game has")


def check_mob(e, game, lists):
    m = e["data"]
    words(m["title"], "name")
    words(m["plural"], "name for several")
    need(m["family"] == e["key"] or m["family"] in lists["families"], "there's no family '%s'", m["family"])
    check_glyph(m["glyph"])
    need(m["size"] in SIZES, "size")
    dice(m["hp"], "health")
    for k, lo, hi in (("speed", 10, 1000), ("accuracy", 0, 100), ("dodge", 0, 100), ("chance", 0, 1000),
                      ("awareness", 0, 100), ("attention", 0, 1000)):
        whole(m[k], lo, hi, k)
    need(all(s in SENSES for s in m["senses"]) and m["senses"], "it needs at least one sense")
    need(all(h in HABITS for h in m["habits"]) and all(g in GOALS for g in m["goals"]), "behaviour")
    for k, v in m["armor"].items():
        need(k in DAMAGE, "armor")
        whole(v, 0, 1000, "armor")
    need(m["attacks"] or m["ranged"] or m["abilities"], "it needs at least one attack")
    for ranged, attacks in ((False, m["attacks"]), (True, m["ranged"])):
        for a in attacks:
            words(a["you"], "attack")
            words(a["they"], "attack")
            whole(a["weight"], 1, 1000, "how often an attack is used")
            whole(a["speed"], 1, 2000, "attack speed")
            for k, v in a["damage"].items():
                need(k in DAMAGE, "attack damage")
                whole(v, 0, 1000, "attack damage")
            if not ranged:
                whole(a["hit"], -50, 50, "to hit")
                continue
            for k, lo, hi in (("charge", 0, 1000), ("range", 1, 60), ("rounds", 1, 50), ("pellets", 1, 50)):
                whole(a[k], lo, hi, k)
            dice(a["variance"], "spread")
            for k, v in a["pierce"].items():
                need(k in DAMAGE, "armor piercing")
                whole(v, 1, 1000, "armor piercing")
            for pool in (a["wake"], a["target"]):
                if pool:
                    need(pool["type"] in lists["fields"], "there's no '%s' to leave behind", pool["type"])
                    dice(pool["duration"], "how long it lasts")
                    dice(pool["tiles"], "how many tiles")
    for a in m["abilities"]:
        need(a["type"] in ABILITIES, "there's no ability '%s'", a["type"])
        words(a["verb"], "ability")
        for k, lo, hi in (("freq", 0, 1000), ("weight", 1, 1000), ("ap", 0, 10000), ("hp", 0, 10000)):
            whole(a[k], lo, hi, "ability")
        for k, v in a["props"].items():
            kind = ABILITIES[a["type"]].get(k)
            need(kind, "ability: '%s'", k)
            if kind == "word":
                need(v is True, "ability: '%s'", k)
            elif kind == "number":
                need(re.match(r"^\d{1,3}$", str(v)), "ability: %s has to be a number", k)
            elif kind == "dice":
                dice(v, "ability: " + k)
            else:
                known = {"mobs": lists["mobs"], "terrain": lists["terrain"], "fields": lists["fields"]}.get(kind)
                for o in options(v):
                    words(o["v"], "ability: " + k)
                    need(known is None or o["v"] in known, "ability: there's no '%s'", o["v"])
    for s in (m["idle"], m["attack"]):
        whole(s["chance"], 0, 100000, "sound")
        whole(s["volume"], 0, 200, "sound")
        for o in s["sounds"]:
            words(o["v"], "sound")
            whole(o["w"], 1, 1000, "sound")
        need(not s["sounds"] or s["chance"] > 0, "a sound it makes one turn in none")
    for l in m["loot"]:
        whole(l["pct"], 1, 100, "loot")
        whole(l["lo"], 0, 50, "loot")
        whole(l["hi"], max(1, l["lo"]), 50, "loot")
        need(l["items"], "a loot line with nothing in it")
        for i in l["items"]:
            need(i in lists["items"], "there's no item '%s'", i)
    need(not m["photo"] or m["photo"] in game["mob"], "there's no photo look '%s'", m["photo"])
    need(e["key"] in game["mob"] or m["photo"], "pick who it looks like in photos")
    need(not m.get("tile") or re.match(r"^[A-Za-z0-9_@+.-]{1,120}$", m["tile"]), "its picture")


def cover(line):
    """A legend line: (word, the letters it's for, what they are)"""
    k, v = pair(line)
    at = v.find(" = ")
    if k == "shuffle":
        return k, v.replace(" ", ""), ""
    need(at > 0, "'%s' has no ' = '", line)
    letters = v[:at]
    if k in ("item_group", "items"):
        n, _, letters = letters.partition(" ")
        need(re.match(r"^\d{1,2}$", n) and 1 <= int(n) <= 99, "'%s': how often has to be 1 to 99", line)
    return k, letters.replace(" ", ""), v[at + 3:].strip()


def check_spec(s, lists, house):
    need(isinstance(s["name"], str) and re.match(r"^[A-Za-z0-9_. '()&!,-]{1,80}$", s["name"]), "a layout's name")
    need(isinstance(s["subname"], str) and re.match(r"^[A-Za-z0-9_. '()&!,-]{0,80}$", s["subname"]), "a layout's floors")
    whole(s["level"], -1, 9, "floor")
    whole(s["weight"], 0, 100000, "how often a layout is used")
    need(s["neighbors"] in (0, 1, 2, 3, 4, 11), "neighbors")
    need(all(f in ("autostairs", "norotate", "separate_furniture") for f in s["flags"]), "flags")
    need(not s["adjOn"] or s["adjOn"] in lists["land"], "adj_on")
    need(len(s["map"]) == SIDE and all(isinstance(r, str) and re.match(r"^[ -~]{25}$", r) for r in s["map"]), "the drawing has to be 25 by 25")
    defined, seen = {}, {}
    if s["base"]:
        for o in options(s["base"]):
            need(o["v"].lower() in lists["terrain"] or (o["v"] == "nothing" and s["adjacent"]), "there's no ground '%s'", o["v"])
            need(o["v"].lower() != "empty" or s["level"] != 0, "the ground floor has a hole in it")
    subst = {}
    for line in s["lines"]:
        need(isinstance(line, str) and len(line) < 600 and re.match(r"^[ -~]+$", line), "a line of the legend")
        k, letters, rest = cover(line)
        group = {"tile_group": "tile", "all_item_group": "item_group", "items": "item_group", "all_items": "item_group",
                 "substitution": "subst"}.get(k, k)
        need(group in ("tile", "item_group", "num_item_group", "num_items", "subst", "shuffle", "furniture"), "'%s'", line)
        if group != "shuffle":
            for c in letters:
                need(c not in seen.setdefault(group, set()), "'%s' is used twice for %s", c, group)
                seen[group].add(c)
        if group == "tile":
            for o in options(rest):
                need(o["v"].lower() in lists["terrain"] or (o["v"] == "nothing" and s["adjacent"]), "there's no tile '%s'", o["v"])
                need(o["v"].lower() != "empty" or s["level"] != 0, "the ground floor has a hole in it")
            for c in letters:
                defined[c] = [o["v"] for o in options(rest)]
        elif k in ("item_group", "all_item_group"):
            need(rest.lower() in lists["groups"], "there's no kind of loot '%s'", rest)
        elif k in ("items", "all_items"):
            for o in options(rest):
                need(o["v"] in lists["items"], "there's no item '%s'", o["v"])
        elif group in ("num_item_group", "num_items"):
            for o in options(rest):
                g = re.match(r"^[cC]: ([^;]+); (.*)$", o["v"])
                need(g and DICE.match(g[1].replace("-", " - ").replace("+", " + ")), "loot: '%s'", o["v"])
                there = lists["groups"] if group == "num_item_group" else lists["items"]
                need((g[2].lower() if group == "num_item_group" else g[2]) in there, "there's no loot '%s'", g[2])
        elif group == "furniture":
            need(rest in lists["furniture"], "there's no furniture '%s'", rest)
        elif group == "subst":
            for c in letters:
                subst[c] = "".join(o["v"] for o in options(rest))
    used = set("".join(s["map"]))
    if not s["base"] and not s["adjacent"]:
        for c in used - ({" "} if house else set()):      # a town house is only what's painted
            for d in subst.get(c, c):
                need(d in defined, "'%s' is drawn but isn't anything", d)
    reach = set(used)
    for c in used:
        reach |= set(subst.get(c, ""))
    return any("door" in t or "stairs" in t for c in reach for t in defined.get(c, [])), bool(reach & set(defined))


def check_building(e, game, lists):
    b = e["data"]
    ours = game["building"].get(e["key"])
    there = {s["name"] for s in ours["specs"]} if ours else set()
    off = set(b.get("off", []))
    need(off <= there, "a layout that isn't there is turned off")
    words(b["title"], "name")
    house = b.get("place") == "house"
    need(not (ours and house), "only new buildings can be town houses")
    if not ours:
        check_glyph(b["glyph"])
        need(b["specs"], "nothing's drawn yet")
    told = set()
    for s in b["specs"]:
        try:
            door, drawn = check_spec(s, lists, house)
            need(s["name"].lower() not in told, "there are two layouts called that")
            told.add(s["name"].lower())
            need(s["name"] in there or s["name"].lower() not in lists["specs"], "another building has a layout called that")
            need(ours or door or s["level"] != 0, "it has no door")
            need(drawn or ours, "nothing's drawn yet")
            if house:
                need(s["level"] == 0, "a town house has its ground floor only")
                box = [(x, y) for y, r in enumerate(s["map"]) for x, c in enumerate(r) if c != " "]
                w, h = [max(p[i] for p in box) - min(p[i] for p in box) + 1 for i in (0, 1)]
                need(w <= 16 and h <= 16, "a town house can be 16 by 16 at most; this one's %d by %d", w, h)
        except Fault as f:
            raise Fault("layout %s: %s" % (s.get("name"), f))
    left = [s for s in (ours["specs"] if ours else []) if s["name"] not in told] + b["specs"]
    need([s for s in left if s["level"] == 0 and s["weight"] > 0 and s["name"] not in off], "every layout is turned off")


def check_nature(e, game, lists):
    d = e["data"]
    need(e["key"] in game["nature"], "there's no such land")
    for a in d["animals"]:
        need(a["family"] in lists["families"], "there's no family '%s'", a["family"])
        whole(a["oneIn"], 1, 1000, "how often")
        whole(a["lo"], 1, 50, "how many")
        whole(a["hi"], a["lo"], 50, "how many")
    for k in ("bonuses", "roads"):
        need((d[k] is None) == (game["nature"][e["key"]][k] is None), "nothing gets built here")
        for o in d[k] or []:
            need(o["v"] in lists["land"], "there's no building '%s'", o["v"])
            whole(o["w"], 0, 10000, "how often")


def check_town(e, game, lists):
    d = e["data"]
    need(e["key"] in TOWNS, "there's no such town")
    whole(d["lo"], 1, 14, "houses")
    whole(d["hi"], d["lo"], 14, "houses")
    need(any(d["buildings"].values()), "it has no buildings")
    for k, w in d["buildings"].items():
        need(k in lists["houses"], "there's no town house '%s'", k)
        whole(w, 0, 1000, "how often")


def check_ruin(e, game, lists):
    d = e["data"]
    words(d["title"], "name")
    need(e["key"] not in game["ruin"] or d["title"] == e["key"], "the game's own keep their names")
    need(e["key"] in game["ruin"] or d["title"] not in game["ruin"], "there's already a '%s'", d["title"])
    whole(d["difficulty"], 1, 3, "how dangerous it is")
    need(1 <= len(d["tiles"]) <= 8, "it's made of one to eight buildings")
    for t in d["tiles"]:
        need(t in lists["land"], "there's no building '%s'", t)


CHECK = {"mob": check_mob, "building": check_building, "nature": check_nature, "town": check_town, "ruin": check_ruin}


def lists_of(game, entries):
    """The names that can be used: the game's and the editor's"""
    made = {k: [e for e in entries if e["kind"] == k] for k in KINDS}
    houses = [e["key"] for e in made["building"] if e["data"].get("place") == "house"]
    return {
        "mobs": set(game["mob"]) | {e["key"] for e in made["mob"]},
        "families": set(game["families"]) | {e["key"] for e in made["mob"] if e["data"].get("family") == e["key"]},
        "land": set(game["building"]) | {e["key"] for e in made["building"]} - set(houses),
        "houses": set(HOUSES) | set(houses),
        "specs": {s["name"].lower() for b in game["building"].values() for s in b["specs"]},
        "terrain": set(names("terrain.dat")), "furniture": set(names("furniture.dat")), "fields": set(names("fields.dat")),
        "groups": {n.lower() for n in names("item_groups.dat")}, "items": set(item_names()),
    }


def fault(e, game, lists):
    """What's wrong with it, or None"""
    try:
        need(e.get("kind") in KINDS and isinstance(e.get("number"), int) and 0 < e["number"] < 1000000, "not an entry")
        need(isinstance(e.get("key"), str) and (e["key"] in game[e["kind"]] or NAME.match(e["key"])), "its name")
        need(not (e["retired"] and e["key"] in game[e["kind"]]), "the game's own can't be retired")
        CHECK[e["kind"]](e, game, lists)
    except Fault as f:
        return str(f)
    except (KeyError, TypeError, ValueError, AttributeError, IndexError) as f:
        return "not whole (%s %s)" % (type(f).__name__, f)
    return None


def write_custom(entries, folder, game=None):
    """data/custom from entries that have no faults"""
    game = game or read_world()
    entries = sorted(entries, key=lambda e: e["number"])
    alive = [e for e in entries if not e["retired"]]
    lists = lists_of(game, alive)
    known = {"mob": lists_of(game, entries)["mobs"], "family": lists["families"], "land": lists["land"], "house": lists["houses"]}
    files = {"world_terrain.dat": [], "monster_genera.dat": [], "monsters.dat": [], "layouts.map": [], "places.dat": [], "tiles_map.txt": []}
    for e in entries:
        d, new = e["data"], e["key"] not in game[e["kind"]]
        if e["kind"] == "mob":
            if d["family"] == e["key"]:
                files["monster_genera.dat"].append("\n".join(["Name: " + e["key"], "# id %d" % e["number"],
                                                              "  display_name: " + d["plural"], "  Default:", "    size: " + d["size"],
                                                              "  done", "done", ""]))
            files["monsters.dat"].append(mob_block(e, known))
            if d.get("tile"):
                files["tiles_map.txt"].append("monster: %s = %s" % (e["key"], d["tile"]))
            if d.get("own"):
                files["tiles_map.txt"].append("own: %s = m_%d" % (e["key"], e["number"]))
        elif e["kind"] == "building":
            house = d.get("place") == "house"
            if new and not house:
                files["world_terrain.dat"].append(land_block(e))
            off, told = d.get("off", []), set()
            for s in d["specs"]:
                told.add(s["name"])
                if house:
                    s = dict(s, base="dirt")           # the game wants one; it isn't used (place_made_house)
                files["layouts.map"].append(spec_block(e["key"], s, 0 if s["name"] in off else None))
            for s in [] if new else game["building"][e["key"]]["specs"]:
                if s["name"] in off and s["name"] not in told:
                    files["layouts.map"].append(spec_block(e["key"], s, 0))
        else:
            files["places.dat"].append(places_block(e, known))
    os.makedirs(folder, exist_ok=True)
    for name, parts in files.items():
        with open(os.path.join(folder, name), "w", encoding="latin-1", newline="\n") as f:
            f.write("# Made by tools/world_data.py from what was pushed on 629fm.com/admin/world: change it there\n" + "\n".join(parts) + "\n")
    with open(os.path.join(folder, "world.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"format": 1, "entries": entries}, f, indent=1, sort_keys=True)
        f.write("\n")


def main():
    if len(sys.argv) != 3 or sys.argv[1] != "roundtrip":
        sys.exit(__doc__)
    game = read_world()
    entries = [{"kind": k, "key": key, "number": 0, "retired": False, "data": d} for k in KINDS for key, d in game[k].items()]
    for i, e in enumerate(entries):
        e["number"] = i + 1
    lists = lists_of(game, entries)
    bad = [(e["kind"], e["key"], f) for e in entries for f in [fault(e, game, lists)] if f]
    for b in bad:
        print("%s %s: %s" % b)
    write_custom(entries, sys.argv[2], game)
    print("%d mobs, %d buildings with %d layouts, %d lands, %d towns, %d abandoned places; %d faults" % (
        len(game["mob"]), len(game["building"]), sum(len(b["specs"]) for b in game["building"].values()), len(game["nature"]),
        len(game["town"]), len(game["ruin"]), len(bad)))


if __name__ == "__main__":
    main()
