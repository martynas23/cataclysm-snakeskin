"""What the tile editor on 629fm.com/admin/tiles knows about the tileset: every tile with its name,
its kind and the scenes it belongs in, and the pictures themselves.

Usage: python tools/tile_editor.py <629fm-N>/629fm/apps/web/src/data/tiles

Run it again when tiles are added or change, then publish the site.  A tile's key (k) is its name in
tiles.idx (".bg" for the picture behind it) or an x_ name for what the game draws in code; the
drawings are stored under it and src/drawn.cpp looks it up, so keys mustn't change.
"""

import collections
import json
import os
import re
import sys

from PIL import Image

from tile_audit import DATA, GFX, ROOT, alias, ids, resolve, things
from tile_editor_drawn import drawn_pictures

sh = Image.open(os.path.join(GFX, "tiles.png")).convert("RGBA")
cell = lambda c: sh.crop((c % 16 * 24, c // 16 * 24, c % 16 * 24 + 24, c // 16 * 24 + 24))
rotf = {}
for l in open(os.path.join(GFX, "tiles.idx"), encoding="utf-8"):
    p = l.split()
    if len(p) > 3:
        rotf[p[0]] = int(p[3] != "0")
L = open(os.path.join(DATA, "items.dat"), encoding="utf-8", errors="replace").read().split("\n")
itype = {}
for i, l in enumerate(L):
    m = re.match(r"  name: (.*)", l)
    if m:
        k = i - 1
        while not re.match(r"^[a-z]\w*\s*$", L[k]):
            k -= 1
        itype[m.group(1).strip()] = L[k].strip()
R = lambda rules, n, d: next((s for r, s in rules if re.search(r, n)), d).split()
TER = [
    (r"season|^snow", "meadow"),
    (r"vein|seam|pocket|solid rock|cave|stalag|rock column|fungus patch|timber|rocky|seeping", "cave mine"),
    (r"packed earth|root-bound|buried stone|earth floor|dug steps", "cellar"),
    (r"grave|churchyard", "graveyard"),
    (r"snare|tripwire|pit$|nail board|broken glass|deadfall|net trap|trench|spear|log$|leg-hold", "woods"),
    (r"soil|crop|rain barrel|field fence", "farm"),
    (r"drying|smoking rack", "farm camp"),
    (r"reef", "sea"),
    (r"pier|salt", "beach pier"),
    (r"beach sand|^sand|cactus|dry grass", "beach desert"),
    (r"water$", "river"),
    (r"hatch|hole in the floor|stairs|ladder|escalator|staircase", "warehouse cellar"),
    (r"roof|^empty", "roof"),
    (r"hole$|dirt mound", "woods"),
    (r"broken door|^ash", "burnt"),
    (r"locked door|glass door|display|conveyor|snack|ticket|mall map|glass wall|bulletproof", "shop street"),
    (r"^(stone|brick|concrete|sheet metal|mudbrick|plaster|canvas|wood) wall|door|window", "house town"),
    (r"short .*wall|cubicle", "yard office"),
    (r"fence|palisade|railing", "yard"),
    (r"banner|pennant|flag", "town"),
    (r"pavement|dumpster|gas pump|air pump", "street"),
    (r"stone path", "town"),
    (r"^(wood stove|stove|sink|fridge|counter|tiled floor)", "kitchen bar"),
    (r"toilet", "bathroom"),
    (r"fireplace|woven rug|affixed|wood floor|^floor$|shelves", "living bedroom"),
    (r"clay floor", "workshop"),
    (r"^(bed|dresser)", "bedroom"),
    (r"server|machinery|projector|safe|concrete floor", "office warehouse"),
    (r"forge|anvil|workbench", "workshop"),
    (r"flagstone|column|rock floor", "hall"),
    (r"fire pit", "camp"),
    (r"fountain", "town"),
    (r"apple|pear|cherry|plum|blueberry", "orchard"),
    (r"fungal|dead tree|struck|rag-tied|cross-cut|old oak", "woods"),
    (r"rubble", "burnt street"),
    (r"mud", "river"),
    (r"", "meadow woods"),
]
FUR = [
    (r"crate", "warehouse pier"),
    (r"job board", "town"),
    (r"billiard", "bar"),
    (r"statue|skeleton|cannon|sculpture", "hall"),
    (r"trash", "street"),
    (r"large log|tent", "camp"),
    (r"raft|bottle", "sea"),
    (r"desk", "study office"),
    (r"sofa", "living"),
    (r"bench", "town hall"),
    (r"stool|plastic", "bar living"),
    (r"", "living kitchen"),
]
MON = [
    (r"drowned", "beach sea"),
    (r"crab", "beach"),
    (r"cave|crawler|miner", "cave mine"),
    (r"rabbit", "meadow woods"),
    (r"dog|wolf", "woods street"),
    (r"lugger|skiff|cutter", "pier"),
    (r"horde|zombie", "street graveyard"),
    (r"guard|militia|settler", "town house"),
    (r"bandit", "camp pier"),
    (r"blinker", "woods"),
    (r"", "meadow"),
]
ITM = {
    "weapon": [
        (
            r"^(rock|tree branch|log|chunk|wooden stake|stone |digging|wooden (shovel|club|spear|needle)|plant fibre|cordage|tool handle|charcoal|knife spear|steel spear)",
            "camp woods",
        ),
        (r"iron ore|^coal|pickaxe|diamond", "mine cave"),
        (r"frying|chef|cooking pot|^salt|ice pick", "kitchen"),
        (r"^rope|^tarp|cargo|armor plate|deck |outboard|fishing|^bunk|solar|canvas", "pier boat"),
        (r"shower", "bathroom"),
        (r"golf|bowling|hockey|baseball|dumbbell|blanket|^rag$|broom|mannequin", "bedroom living"),
        (r"hoe|rake|pitchfork|pruner|^spade|seed|dead plant", "farm"),
        (r"money|strongbox|photographs|logbook|drawings|processor|^RAM|cable", "office study"),
        (r"body|skeleton", "graveyard street"),
        (r"medicine|splint", "clinic"),
        (r"combat|baton|machete|sword|halberd|nail bat|ballistic|ceramic|hunting", "armoury"),
        (r"", "workshop warehouse"),
    ],
    "clothing": [
        (r"oilskin|sou.wester|sea boots|fisherman|wetsuit", "pier bedroom"),
        (r"hard hat|work gloves|safety|steel-toed|dust mask", "workshop"),
        (r"vest|carrier|helmet$|combat|tactical|holster", "armoury"),
        (r"rag |foot wraps|patchwork|tarp|blanket", "camp bedroom"),
        (r"", "bedroom shop"),
    ],
    "ammo": [(r"nails|batteries", "workshop"), (r"arrow|bolt", "camp armoury"), (r"", "armoury street")],
    "launcher": [(r"nail", "workshop"), (r"bow", "camp armoury"), (r"", "armoury street")],
    "food": [
        (r"beer|vodka|whisky|rum|tequila|wine|cigar", "bar"),
        (r"aspirin|codeine|tramadol|oxy|amphet|pills|remedy", "clinic"),
        (r"raw fish|salt fish", "pier kitchen"),
        (r"seeds|birdseed|^wheat|^carrot|^cabbage|^potato$|herbs", "farm kitchen"),
        (r"^apple|^pear|cherries|plums|blueberr|prickly", "orchard kitchen"),
        (r"dried|salted|cured|smoked|hardtack|raw meat", "camp kitchen"),
        (r"lamp oil", "boat warehouse"),
        (r"MRE", "armoury"),
        (r"", "kitchen shop"),
    ],
    "tool": [
        (r"^crate", "warehouse pier"),
        (r"paint|hull", "pier workshop"),
        (r"poultice|bandage|first aid|sewing", "clinic bedroom"),
        (r"leg-hold|fire drill|lighter", "woods camp"),
        (r"pruning|^shovel|funnel", "farm"),
        (r"diesel", "street workshop"),
        (r"camera|marker|flashlight", "study"),
        (r"", "workshop"),
    ],
    "book": [(r"", "study bedroom")],
    "container": [(r"watering|flower|bucket", "farm"), (r"tank|cask", "warehouse"), (r"", "kitchen bar")],
    "corpse": [(r"", "street")],
}
T = []
by = {}
blank = lambda c: cell(c).getchannel("A").getbbox() is None
PIECE = {
    "center": "middle",
    "edge": "straight",
    "corner": "corner",
    "end_piece": "end",
    "t_connection": "T-piece",
    "unconnected": "on its own",
}


def add(c, n, g, how, id, sc, key, se=""):
    if c < 0 or blank(c):
        return
    if c in by:
        u = by[c]["u"]
        if n not in u:
            u.append(n)
        return
    by[c] = t = dict(k=key, n=n, g=g, h=how, i=id, s=sc, c=c, u=[n])
    if se:
        t["e"] = se
    T.append(t)


SEA = {
    "_season_winter": "winter",
    "_season_autumn": "autumn",
    "_season_summer": "summer",
    "_season_spring": "spring",
    "_harvested": "picked",
}


def family(base, n, g, how, sc):
    """every picture the game can use for this id: joining pieces, up-down twins, seasons"""
    for tw in ([base, base[:-2] + "_v"] if base.endswith("_h") else [base]):
        for se in [""] + list(SEA):
            f = tw + se
            ps = [(p, ids[f + "@" + p]) for p in PIECE if f + "@" + p in ids]
            m = n + (", up and down" if tw != base else "") + (", " + SEA[se] if se else "")
            multi = len({q[1][0] for q in ps}) > 1
            seen = set()
            for p, (fg, bg) in ps:
                c = fg if fg >= 0 else bg
                same = [PIECE[a] for a, b in ps if (b[0] if b[0] >= 0 else b[1]) == c]
                if c not in seen:
                    add(c, m + (" (" + same[0] + ")" if multi else ""), g, how, base, sc, f + "@" + p, se)
                seen.add(c)
            if not ps and f in ids:
                fg, bg = ids[f]
                add(fg if fg >= 0 else bg, m, g, how, base, sc, f, se)


GROUND = r"^(dirt|grass|mud|sand|beach sand|.*water|.*floor|.*pavement|stone path|woven rug|roof|glass roof|packed earth|solid rock|tilled soil)$"


def thow(n):
    if re.search(r"vein|seam|pocket|buried stone|root-bound", n):
        return "ore"
    if re.search(r"hole in|floor_lock", n):
        return "obj"
    if re.search(GROUND, n):
        return "ground"
    if "door" in n:
        return "door"
    if re.search(r"^window", n):
        return "window"
    if re.search(r"fence|palisade|railing|short .*wall|cubicle", n):
        return "fence"
    if re.search(r"wall$|bulletproof", n):
        return "wall"
    return "obj"


TH = {}


def group(n, h):
    if re.search(
        r"vein|seam|pocket|cave|stalag|rocky|timber|packed|solid|root-b|buried|seeping|dug|fungus|rock column|earth floor|hatch|hole in",
        n,
    ):
        return "Underground"
    if h == "ground":
        return "Ground and water"
    if re.search(r"snare|wire|pit$|nail board|deadfall|net trap|trench|spear|swung|swinging|leg-hold", n):
        return "Traps"
    if re.search(r"soil|crop|barrel|drying|smoking", n):
        return "Farm"
    if re.search(
        r"tree|oak|pine|brush|hedge|stump|bush|flowers|bluebells|heather|dry grass|cactus|tall grass|boulder|rubble|ash$|undergrowth|hole$|mound",
        n,
    ):
        return "Plants and rocks"
    if h in ("door", "window", "fence", "wall") or re.search(
        r"column|stairs|ladder|escal|banner|flag|pennant|standard|grave|fountain", n
    ):
        return "Buildings"
    return "Furniture"


for k, n in things:
    t, _ = resolve(k, n)
    TH[k + ":" + n] = (t or "").split("+") if t and t != "(nothing)" else []
for a, l in alias.items():
    if a.startswith("tall:"):
        TH["terrain:" + a[5:]] = l.split("+")
XT = drawn_pictures(cell, ids)
for k, n in things:
    la = TH[k + ":" + n]
    if not la or k not in ("terrain", "furniture"):
        continue
    h = thow(n) if k == "terrain" else "obj"
    g = group(n, h) if k == "terrain" else "Furniture"
    sc = R(TER if k == "terrain" else FUR, n, "meadow")
    for a, l in enumerate(la):
        if l.startswith(("draw_", "sk_tall_")):
            continue
        if a + 1 < len(la) and l in (
            "t_dirt",
            "t_grass",
            "t_sand",
            "t_rock_floor",
            "t_dirtfloor",
            "t_swater_dp",
            "t_swater_sh",
            "t_dirtmound",
            "sk_cut_pit",
            "t_tree_deadpine",
            "t_tree_blackjack",
            "t_tree_pine",
            "t_shrub",
        ):
            continue
        family(l, n, g, h if len(la) == 1 or h in ("fence", "ground", "ore") else "obj", sc)


def one(i, n, g, how, sc):
    if i in ids:
        fg, bg = ids[i]
        add(fg if fg >= 0 else bg, n, g, how, i, sc, i)


for a in "abcd":
    one("sk_earth_" + a, "packed earth " + a.upper(), "Underground", "auto", ["cellar"])
    one("sk_rock_" + a, "solid rock " + a.upper(), "Underground", "auto", ["cave"])
for a in "ab":
    one("sk_earth_face_" + a, "dug earth edge " + a.upper(), "Underground", "auto", ["cellar"])
    one("sk_rock_face_" + a, "dug rock edge " + a.upper(), "Underground", "auto", ["cave"])
one("sk_crop_sown", "sown seeds", "Farm", "auto", ["farm"])
for c in ("wheat", "potatoes", "carrot", "carrots", "cabbage"):
    for s in "123":
        one(
            "sk_crop_%s_%s" % (c, s),
            c + ", " + ("young", "growing", "ripe")[int(s) - 1],
            "Farm",
            "crop",
            ["farm"],
        )
one("sk_rack", "drying rack", "Farm", "rack", ["farm", "camp"])
one("sk_smoke_rack", "smoking rack", "Farm", "rack", ["farm", "camp"])
for a in ("raw", "done", "rotten"):
    one("sk_strip_" + a, "strip on a rack, " + a, "Farm", "strip", ["farm", "camp"])
one("sk_pier", "wooden pier", "Boats and harbor", "auto", ["pier"])
one("sk_pier_edge", "pier edge", "Boats and harbor", "auto", ["pier"])
for a, b in (("nw", "top left"), ("ne", "top right"), ("se", "bottom right"), ("sw", "bottom left")):
    one("sk_pier_post_" + a, "pier post, " + b, "Boats and harbor", "auto", ["pier"])
for a, b in (("deck", "boat deck"), ("plate", "boat deck, steel"), ("rail", "boat rail")):
    one("sk_boat_" + a, b, "Boats and harbor", "hull", ["boat"])
for a in ("bow", "mid", "stern"):
    one(
        "sk_raft_" + a,
        "raft, " + dict(bow="front", mid="middle", stern="back")[a],
        "Boats and harbor",
        "auto",
        ["raft"],
    )
for a, b in (
    ("helm", "helm"),
    ("lamp", "deck lantern"),
    ("still", "solar still"),
    ("mg", "machine gun"),
    ("cannon", "deck cannon"),
    ("plate", "armour plate"),
    ("canopy", "canopy"),
    ("locker", "cargo locker"),
    ("net", "fishing net"),
):
    one("sk_deck_" + a, b + " (on deck)", "Boats and harbor", "obj", ["boat"])
one("vp_engine_1cyl", "motor (on deck)", "Boats and harbor", "obj", ["boat"])
one("vp_bed", "bunk (on deck)", "Boats and harbor", "obj", ["boat"])
one("sk_lamp_post_lit", "lamp post, lit", "Furniture", "obj", ["meadow", "woods"])
one("oil_lamp_on", "oil lamp, lit", "Furniture", "obj", ["pier", "boat"])
one("sk_flag_staff", "flag staff", "Boats and harbor", "auto", ["boat"])
one("sk_flag_cloth", "flag cloth", "Boats and harbor", "auto", ["boat"])
one("sk_picket_v", "churchyard fence, up and down", "Buildings", "fence", ["graveyard"])
for a, b in (("camp", "camp"), ("hamlet", "hamlet"), ("village", "village"), ("town", "town"), ("ruins", "ruins")):
    one("sk_map_" + a, b + " (on the sea chart)", "Buildings", "obj", ["meadow"])
for a, b in (("pin", "marked harbor's pin"), ("crate", "cargo"), ("cross", "hostile harbor's cross"), ("place", "deserted place"),
             ("boat", "a boat of yours"), ("note", "a note"), ("told", "an island you were told of"), ("you", "you, ashore")):
    one("sk_map_" + a, b + " (on the sea chart)", "Buildings", "obj", ["meadow"])
one("f_dahlia", "dahlia", "Plants and rocks", "obj", ["meadow"])
for i, n in (
    ("npc_male", "man"),
    ("npc_female", "woman"),
    ("player_male", "you, a man"),
    ("player_female", "you, a woman"),
):
    one(i, n, "People and creatures", "obj", ["town", "house"])
for k, n in things:
    la = TH[k + ":" + n]
    if not la or k not in ("monster", "field"):
        continue
    if k == "monster" and any(x.startswith(("npc_", "boat_")) for x in la):
        continue
    family(
        la[-1],
        n,
        "People and creatures" if k == "monster" else "Fire and smoke",
        "obj" if k == "monster" else "field",
        (
            R(MON, n, "")
            if k == "monster"
            else ("burnt camp" if re.search("fire|smoke", n) else "office street").split()
        ),
    )
IG = {
    "weapon": "Tools, weapons and bits",
    "tool": "Tools, weapons and bits",
    "ammo": "Guns and ammo",
    "launcher": "Guns and ammo",
    "food": "Food and medicine",
    "book": "Books",
    "container": "Containers",
    "clothing": "Clothes",
    "corpse": "Tools, weapons and bits",
}
for k, n in things:
    la = TH[k + ":" + n]
    if k == "item" and la:
        for l in la:
            family(l, n, IG[itype.get(n, "weapon")], "item", R(ITM[itype.get(n, "weapon")], n, "street"))
# clothes and weapons as worn: what you can carry, and what the islanders dress in
code = open(os.path.join(ROOT, "src", "tiles.cpp"), encoding="utf-8", errors="replace").read()
a = code.index("void outfit_for")
fits = set(re.findall(r'"(?:wield:)?([A-Za-z0-9_]+)"', code[a : code.index("void draw_outfit")]))
real = {}
for k, n in things:
    if k == "item":
        for l in TH[k + ":" + n]:
            real.setdefault(l, n)
for o in sorted(set(real) | fits, key=lambda o: (real.get(o, o.replace("_", " ")), not o.startswith("sk_"), o)):
    n = real.get(o, o.replace("_", " "))
    for pre, w in (
        ("overlay_male_worn_", ", worn by a man"),
        ("overlay_female_worn_", ", worn by a woman"),
        ("overlay_worn_", ", worn"),
        ("overlay_wielded_", ", in hand"),
    ):
        if pre + o in ids:
            one(
                pre + o,
                n + w,
                "Worn and held",
                "wear",
                (["armoury", "street"] if "wielded" in pre else ["bedroom", "town"]),
            )
for i, n in (
    ("overlay_mutation_ALBINO", "pale face"),
    ("overlay_female_mutation_PRETTY", "face 1, woman"),
    ("overlay_female_mutation_BEAUTIFUL", "face 2, woman"),
    ("overlay_female_mutation_BEAUTIFUL2", "face 3, woman"),
):
    one(i, n, "Worn and held", "wear", ["bedroom", "town"])
SHADOW = ids["mon_zombie"][1]
add(SHADOW, "shadow under creatures", "People and creatures", "auto", "", ["town"], "mon_zombie.bg")
add(
    ids["t_dirt_season_winter"][0],
    "snowy ground",
    "Ground and water",
    "auto",
    "t_wall_log",
    ["house"],
    "t_dirt_season_winter",
    "_season_winter",
)
ORD = [
    "Ground and water",
    "Plants and rocks",
    "Buildings",
    "Furniture",
    "Farm",
    "Traps",
    "Underground",
    "Boats and harbor",
    "People and creatures",
    "Fire and smoke",
    "Food and medicine",
    "Tools, weapons and bits",
    "Guns and ammo",
    "Clothes",
    "Worn and held",
    "Hair and body",
    "Faction logos",
    "Books",
    "Containers",
]
for q, (n, gg, how, i, sc, p, mo) in enumerate(XT):
    T.append(
        dict(
            k=i + mo.get("e", ""),
            n=n,
            g=gg,
            h=how,
            i=i,
            s=sc,
            c=-1 - q,
            u=[n],
            **mo,
            **(dict(W=p.width, H=p.height) if p.size != (24, 24) else {})
        )
    )
T.sort(key=lambda t: ORD.index(t["g"]))
# ids the page needs: those of the tiles and of every scene thing, with pieces and seasons
need = (
    {t["i"] for t in T if t["i"]}
    | {l for v in TH.values() for l in v}
    | {i for i in ids if i.startswith("sk_")}
)
keep = {}
ids = {i: v for i, v in ids.items() if not i.startswith("sk_tall_")}
fam = lambda i: re.sub(r"(_harvested)?(_season_\w+?)?(@.*)?$", "", i)
for i in ids:
    f = fam(i)
    if i in need or f in need or (f.endswith("_v") and f[:-2] + "_h" in need):
        keep[i] = ids[i]
cs = sorted(
    {c for v in keep.values() for c in v if c >= 0 and not blank(c)} | {t["c"] for t in T if t["c"] >= 0}
)
ix = {c: k for k, c in enumerate(cs)}
W = 32
im = Image.new("RGBA", (W * 24, (len(cs) + W - 1) // W * 24))
for c, k in ix.items():
    im.paste(cell(c), (k % W * 24, k // W * 24))
CE = im.width // 24 * (im.height // 24)
for t in T:
    t["c"] = ix[t["c"]] if t["c"] >= 0 else CE - 1 - t["c"]
bx, by_, bm, XR = 0, 0, 0, []
for a in XT:
    w_, h_ = a[5].size
    if bx + w_ > 512:
        bx = 0
        by_ += bm
        bm = 0
    XR.append([bx, by_, w_, h_])
    bx += w_
    bm = max(bm, h_)
xi = Image.new("RGBA", (512, by_ + bm))
for a, (x_, y_, _, _) in zip(XT, XR):
    xi.paste(a[5], (x_, y_))
IDS = {i: [ix.get(f, -1), ix.get(b, -1), rotf.get(i, 0)] for i, (f, b) in keep.items()}
for q, a in enumerate(XT):
    IDS[a[3] + a[6].get("e", "")] = [CE + q, -1, 0]
keys = [t["k"] for t in T]
twice = [k for k, n in collections.Counter(keys).items() if n > 1]
if twice:
    sys.exit("two tiles are called " + ", ".join(twice))
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
im.save(os.path.join(out, "sheet.png"), optimize=True)
xi.save(os.path.join(out, "drawn.png"), optimize=True)
with open(os.path.join(out, "tiles.json"), "w", encoding="utf-8", newline="\n") as f:
    json.dump(
        {
            "tiles": T,
            "ids": IDS,
            "things": {k: v for k, v in TH.items() if v and not k.startswith("item")},
            "drawn": XR,
            "shadow": ix[SHADOW],
        },
        f,
        separators=(",", ":"),
    )
print(len(T), "tiles,", len(cs) + len(XT), "pictures")
