"""The pictures the game puts together in its code (src/emblem.cpp, looks.cpp, tiles.cpp), drawn the way
the game draws them: big trees, faction logos, flags, hair and bodies, hulls.  Used by tile_editor.py."""

import math
import os
import re

from PIL import Image

SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "src")


def drawn_pictures(cell, ids):
    """(name, group, how it stands, id, scenes, picture, more) for each"""
    X = []
    rd = lambda f: open(os.path.join(SRC, f), encoding="utf-8", errors="replace").read()
    h = lambda v: (v >> 16 & 255, v >> 8 & 255, v & 255)
    im = lambda w, hh: Image.new("RGBA", (w, hh), (0, 0, 0, 0))
    # big trees
    for n, i in (
        ("tree", "tree"),
        ("pine tree", "pine"),
        ("old oak", "oak"),
        ("dead tree", "dead"),
        ("fungal tree", "fungal"),
    ):
        for se, w in (("", ""), ("_season_winter", ", winter")):
            b = "sk_tall_" + i
            if b + se not in ids:
                continue
            p = im(24, 48)
            p.paste(cell(ids[b + "_top" + se][0]), (0, 0))
            p.paste(cell(ids[b + se][0]), (0, 24))
            X.append(
                (
                    n + w,
                    "Plants and rocks",
                    "obj",
                    b,
                    ["woods", "meadow"] if i != "tree" else ["meadow", "woods"],
                    p,
                    dict(e=se) if se else {},
                )
            )
    # logos
    s = rd("emblem.cpp")
    P = [tuple(map(int, m)) for m in re.findall(r'\{\s*(\d+),\s*(\d+),\s*(\d+), "\w+" \}', s)]
    names = re.search(r"enum \{ (P_RED.*?) \}", s).group(1).split(", ")
    col = lambda a: P[names.index(a)]
    for k, m in enumerate(
        re.finditer(r'\{ "([^"]+)", (?:true|false), (\d), \{(.*?)\}, \{\n(.*?)\} \}', s, re.S)
    ):
        sch = [[col(c) for c in g] for g in re.findall(r"\{ (P_\w+), (P_\w+), (P_\w+) \}", m.group(3))]
        rows = re.findall(r'"([.Xo]*)"', m.group(4))
        W = max(map(len, rows))
        oy, ox = (17 - len(rows)) // 2, (17 - W) // 2
        p = im(17, 17)
        for y, r in enumerate(rows):
            for x, c in enumerate(r):
                if c in "Xo":
                    p.putpixel((ox + x, oy + y), sch[0][1 if c == "X" else 2] + (255,))
        X.append(
            (
                m.group(1),
                "Faction logos",
                "logo",
                "x_logo_%d" % k,
                ["square", "badge"],
                p,
                dict(f=[list(q[0]) for q in sch]),
            )
        )
    nl = len([x for x in X if x[2] == "logo"])
    # the badge's rim
    p = im(31, 31)
    for y in range(31):
        for x in range(31):
            dx, dy = x - 15, y - 15
            r = math.hypot(dx, dy)
            if r > 15.4 or r <= 12.6:
                continue
            l = (-dx - dy) / (r * 1.414)
            v = 226 if l > 0.35 else 176 if l > -0.35 else 118
            if r < 13.3:
                v -= 50
            p.putpixel((x, y), (40, 40, 46, 255) if r > 14.6 else (v, v, v + 6, 255))
    X.append(("badge rim", "Faction logos", "badge", "x_badge", ["badge"], p, {}))
    # flags, in plain blue cloth
    T = 24
    RIM = (21, 19, 14)

    def shade(c, q):
        return tuple(max(0, min(255, v * q // 100)) for v in c)

    def cloth(c, x, y, q):
        u = lambda v: v & 0xFFFFFFFF
        l = (c[0] * 30 + c[1] * 59 + c[2] * 11) // 100
        a = u(x * 73856093) ^ u(y * 19349663)
        a = u((a ^ (a >> 13)) * 1274126177)
        q = int(q * (92 + ((a >> 16) % 15) + int(13 * math.sin(x * 1.15 + y * 0.12))) / 100)
        return shade(tuple((v * 4 + l) // 5 for v in c), q)

    def flag(kind, w, hh):
        p = im(w, hh)
        o = hh - 24
        B = (36, 70, 156)

        def put(x, y, c):
            if 0 <= x < w and 0 <= y + o < hh:
                p.putpixel((x, y + o), tuple(c) + (255,))

        metal = kind >= 2
        k0 = 1 if kind == 3 else kind
        WD, LT, MD = (
            ((110, 116, 124), (196, 202, 210), (150, 156, 164))
            if metal
            else ((90, 62, 38), (138, 100, 64), (90, 62, 38))
        )
        pw = 3 if k0 == 2 else 2
        pc = 12 - pw // 2
        base = 21
        top = 3 if k0 == 0 else -12 if k0 == 1 else -54
        for y in range(top, base + 1):
            put(pc - 1, y, RIM)
            put(pc + pw, y, RIM)
            for k in range(pw):
                put(pc + k, y, LT if k == 0 else WD if k == pw - 1 else MD)
        if metal and k0 == 1:
            for y in range(4):
                f = y * (pw + 1) // 4
                for k in range(-f, f + 1):
                    put(pc + pw // 2 + k, top - 4 + y, (216, 222, 230) if k < 0 else (138, 144, 152))
        else:
            for y in range(top - pw, top):
                for k in range(-1, pw + 1):
                    put(pc + k, y, (196, 154, 60))
        if k0 == 2:
            FW, FH = 54, 39
            for x in range(FW):
                a = x * 6.2832 * 1.3 / FW
                wob = round(math.sin(a) * x / FW)
                li = 100 + int(math.cos(a) * 14)
                for y in range(FH):
                    put(
                        pc + pw + x,
                        top + 1 + y + wob,
                        RIM if y < 1 or y >= FH - 1 or x >= FW - 1 else cloth(B, x, y, li),
                    )
            return p
        W = 12 if k0 == 0 else 18
        cx = pc + pw if k0 == 0 else 3
        bar = top + 2
        for x in range(cx - 1, cx + W + 1):
            put(x, bar, WD)
        H = W + W // 3
        no = W // 4
        for y in range(H):
            for x in range(W):
                mi = abs(2 * x - (W - 1))
                d = y - (H - no) + 1
                if d > 0 and mi < d * W // (2 * no):
                    continue
                be = d + 1
                edge = x < 1 or x >= W - 1 or y >= H - 1 or (be > 0 and mi < be * W // (2 * no))
                put(cx + x, bar + 1 + y, RIM if edge else cloth(B, x, y, 78 if y < 1 else 104 - 16 * y // H))
        return p

    for k, n, w, hh in (
        (0, "pennant", 26, 24),
        (1, "banner", 24, 40),
        (3, "standard", 24, 40),
        (2, "great flag", 72, 84),
    ):
        X.append((n, "Faction logos", "flag", "x_flag_%d" % k, ["square"], flag(k, w, hh), {}))
    # the player's body, hair and beards: fair skin, brown hair
    s = rd("looks.cpp")
    g = re.search(r"BODY\[24\] = \{(.*?)\};", s, re.S).group(1)
    BODY = re.findall(r'"([^"]*)"', g)
    SK = [h(v) for v in (0xB85A24, 0xE08A48, 0xF0B070, 0xFFCE90, 0xFFE2B4)]
    HR = dict(zip("DSHL", [h(v) for v in (0x4A2A10, 0x7A4A20, 0x9C6630, 0xBE8748)]))
    HR["O"] = h(0x331D0E)
    mix = lambda a, b, q: tuple((x * (100 - q) + y * q) // 100 for x, y in zip(a, b))
    for male in (1, 0):
        p = im(24, 24)
        C = dict(zip("12345", SK))
        C.update(
            O=HR["O"],
            W=h(0xE8E8E4),
            w=h(0xB8B8B4) if male else h(0x1E1410),
            i=h(0x6E3E14),
            b=mix(SK[1], HR["D"], 65) if male else h(0x1E1410),
            L=mix(SK[2], h(0xC8402C), 25 if male else 80),
            g=h(0x4A4A44),
        )
        for y, r in enumerate(BODY):
            for x, c in enumerate(r):
                if c != ".":
                    p.putpixel((x, y), C[c] + (255,))
        X.append(
            (
                "your body, " + ("a man" if male else "a woman"),
                "Hair and body",
                "look",
                "x_body_" + "fm"[male],
                ["close", "town"],
                p,
                {},
            )
        )
    for arr, kind in (("HAIR", "hair"), ("BEARD", "beard")):
        g = re.search(r"Look_art %s\[\] = \{(.*?)\n\};" % arr, s, re.S).group(1)
        for k, m in enumerate(re.finditer(r'\{ "([^"]+)", (\d+), \{(.*?)\} \}', g, re.S)):
            rows = re.findall(r'"([^"]*)"', m.group(3))
            p = im(24, 24)
            if not rows:
                continue
            for y, r in enumerate(rows):
                for x, c in enumerate(r):
                    if c != ".":
                        p.putpixel(
                            (x, int(m.group(2)) + y),
                            (mix(SK[2], HR["D"], 45) if c == "t" else HR[c]) + (255,),
                        )
            n = m.group(1)
            X.append(
                (
                    n + (" (hair)" if kind == "hair" else "" if "beard" in n else " (beard)"),
                    "Hair and body",
                    "look",
                    "x_%s_%d" % (kind, k),
                    ["close", "town"],
                    p,
                    {},
                )
            )
    # hulls, bow up, bare timber
    deck, rail = cell(ids["sk_boat_deck"][0]), cell(ids["sk_boat_rail"][0])
    for n, L, beam in (("skiff", 3, 1), ("cutter", 5, 1), ("trawler", 5, 2), ("coaster", 7, 3)):
        w, hh = beam * 24, L * 24
        p = im(w, hh)
        stern, tip, hw = -hh / 2, hh / 2, (beam - 1) * 12 + 24 * 0.49
        bb = tip - 25.2
        tx = lambda t, a, b: t.getpixel((int(math.floor(b)) % 24, int(math.floor(-a)) % 24))
        for y in range(hh):
            for x in range(w):
                a, b = hh / 2 - (y + 0.5), x + 0.5 - w / 2
                half = hw
                if a > bb:
                    half = hw * (1 - ((a - bb) / (tip - bb)) ** (beam + 1))
                if abs(b) > half:
                    continue
                e = min(half - abs(b), a - stern)
                if a > bb:
                    e *= 0.8
                lit = 112 if b * (-0.5) > 0 else 84
                if e < 1:
                    c = (26, 16, 9)
                elif e < 3.4:
                    c = tuple(min(255, v * lit // 100) for v in tx(rail, a, b)[:3])
                    if e >= 2.6:
                        c = tuple(v * 72 // 100 for v in c)
                else:
                    q = tx(deck, a, b + hw)
                    li = 62 if e < 5 else 100
                    be, tr = a - (bb + 2), a - stern - 5.28
                    if 0 <= be < 3 or 0 <= tr < 2:
                        q = tx(rail, b, a)
                        li = min(li, 88)
                    elif -1.5 < be < 0 or -1.5 < tr < 0:
                        li = 58
                    c = tuple(min(255, v * li * 118 // 10000) for v in q[:3])
                p.putpixel((x, y), c + (255,))
        X.append(
            (
                n + " (whole hull)",
                "Boats and harbor",
                "hull2",
                "x_hull_" + n,
                ["open", "river"] if beam < 2 else ["open"],
                p,
                {},
            )
        )
    return X
