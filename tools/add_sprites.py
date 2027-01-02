"""Snakeskin's own item sprites, added after the tileset's in tiles.png.

Usage: python tools/add_sprites.py          (run again after convert_tileset.py)

Makes each one, nearly all from the tileset's own pictures (see BASE), and puts it in
the rows below the tileset's last sprite and lists it in tiles.idx as sk_<name>;
data/tiles_map.txt says which item uses it.  Running it twice changes nothing.
WORN gives an item a look when worn: the overlay of something like it.
"""
import os
import random
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageOps

GFX = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gfx", "ChestHole")
BASE_ROWS = 168          # 384 x 4032: the tileset itself
T = 24


def rgb(h):
    return (h >> 16 & 255, h >> 8 & 255, h & 255, 255)


# The style is the tileset's: small shaded paintings with grain, muted colours and a soft
# dark rim.  So a new picture is made out of its own ones - dyed, turned, cut and put
# together - and only what it has nothing for is drawn, big and shaded, then shrunk.
BASE = {}                                       # name -> its picture, filled in by main()


def t(name):
    return BASE[name].copy()


def lum(q):
    return (q[0] * 3 + q[1] * 6 + q[2]) / 10.0


def each(im, f):
    im, px = im.copy(), im.load()
    out = im.load()
    for x in range(im.width):
        for y in range(im.height):
            if px[x, y][3]:
                out[x, y] = tuple(int(max(0, min(255, v))) for v in f(x, y, px[x, y]))
    return im


def dye(im, c, mix=1.0, light=1.0, only=None):
    """The same painting in another colour: its light and shade kept, dark rim and all."""
    c = rgb(c)
    ls = sorted(lum(q) for x in range(im.width) for y in range(im.height)
                for q in [im.getpixel((x, y))] if q[3] > 200 and lum(q) > 40 and (not only or only(x, y, q)))
    mid = ls[len(ls) // 2] if ls else 128.0

    def f(x, y, q):
        if only and not only(x, y, q):
            return q
        k = lum(q) / mid * light
        new = [v * k if k <= 1 else v + (255 - v) * min(1, (k - 1) * 0.55) for v in c[:3]]
        return tuple(a + (b - a) * mix for a, b in zip(q[:3], new)) + (q[3],)
    return each(im, f)


def size(im, w, h):
    return im.convert("RGBa").resize((w, h), Image.LANCZOS).convert("RGBA")


def turn(im, deg):
    return im.convert("RGBa").rotate(deg, Image.BICUBIC, expand=True).convert("RGBA")


def tight(im):
    return im.crop(im.getchannel("A").point(lambda a: 255 if a > 60 else 0).getbbox())


def put(*parts):
    """(picture, x, y), ... on an empty square, the later over the earlier."""
    out = Image.new("RGBA", (T, T), (0, 0, 0, 0))
    for im, x, y in parts:
        lay = Image.new("RGBA", (T, T), (0, 0, 0, 0))
        lay.paste(im, (x, y))
        out = Image.alpha_composite(out, lay)
    return out


def mid(im):
    im = tight(im)
    return put((im, (T - im.width) // 2, (T - im.height) // 2))


def keep(im, f):
    return each(im, lambda x, y, q: q if f(x, y, q) else (0, 0, 0, 0))


def rim(im):
    """The soft dark edge the tileset's things have."""
    out, a = im.copy(), im.getchannel("A").load()
    for x in range(T):
        for y in range(T):
            n = [a[u, v] for u, v in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)) if 0 <= u < T and 0 <= v < T]
            d = max(n) * 0.85
            if a[x, y] < d:
                q, k = im.getpixel((x, y)), a[x, y] / 255.0
                out.putpixel((x, y), tuple(int(c * k + e * (1 - k)) for c, e in zip(q[:3], (18, 17, 12))) + (int(d),))
    return out


Z = 8                                           # drawn this many times bigger


def paint(*shapes):
    """(colour, function that draws the shape in white, bulge) lit from the upper left."""
    big = Image.new("RGBA", (T * Z, T * Z), (0, 0, 0, 0))
    dice = random.Random(7)
    grain = Image.new("L", (T, T))
    grain.putdata([dice.randint(112, 144) for _ in range(T * T)])
    grain = grain.resize(big.size, Image.BILINEAR)
    for c, f, bulge in shapes:
        m = Image.new("L", big.size, 0)
        f(ImageDraw.Draw(m))
        h = m.filter(ImageFilter.GaussianBlur(bulge * Z))
        lit = ImageChops.subtract(h, ImageChops.offset(h, 5, 7), 0.42, 128)          # which way it faces
        lit = ImageChops.add(lit, grain, 1, -128)
        ramp = [ImageOps.colorize(lit, (12, 11, 10), tuple(min(255, int(v + (255 - v) * 0.62)) for v in rgb(c)[:3]),
                                  rgb(c)[:3], 0, 255, 128)]
        big.paste(ramp[0], (0, 0), m)
    return rim(big.convert("RGBa").resize((T, T), Image.BOX).convert("RGBA"))


def ln(w, *p):
    return lambda d: [d.line([(x * Z, y * Z) for x, y in p], fill=255, width=int(w * Z), joint="curve")] + \
        [d.ellipse((x * Z - w * Z / 2, y * Z - w * Z / 2, x * Z + w * Z / 2, y * Z + w * Z / 2), fill=255) for x, y in p]


def pg(*p):
    return lambda d: d.polygon([(x * Z, y * Z) for x, y in p], fill=255)


def ov(x0, y0, x1, y1, w=0):
    b = [v * Z for v in (x0, y0, x1, y1)]
    return lambda d: d.ellipse(b, outline=255, width=int(w * Z)) if w else d.ellipse(b, fill=255)


def lying(name):                                # someone on their side
    return mid(turn(t(name), 90))


def strongbox():
    s = dye(t("toolbox"), 0x6C747A)
    return put((s, 0, 0), (size(tight(dye(t("gold"), 0xB08A34)), 5, 4), 10, 12))


def seed_tin():
    return put((t("can_food"), 0, 0), (size(tight(t("can_corn")), 9, 6), 8, 10))


def logbook():
    return dye(t("holybook_bible2"), 0x6E4A2C, 0.6)


def skeleton():
    return dye(lying("mon_skeleton"), 0xB4AA90, 0.9)


def rotting_body():
    return dye(lying("mon_zombie_rot"), 0x5E5A38, 0.45, 0.9)


def canopy():
    return t("tent_kit")


def prickly_pear():
    s = dye(turn(tight(t("irradiated_kiwi")), 35), 0xA8324E)
    dice = random.Random(3)
    return mid(each(s, lambda x, y, q: (208, 150, 116, q[3]) if dice.random() < 0.09 and lum(q) > 45 else q))


def whetstone():
    return dye(t("tallow"), 0x767A78)


def iron_ore():
    s = dye(t("bismuth"), 0x7A4A34)
    return each(s, lambda x, y, q: (q[0] + 50, q[1] + 18, q[2]) + (q[3],) if (x * 7 + y * 5) % 11 < 2 and lum(q) > 50 else q)


def fire_drill():
    bow = paint((0x8C6A3E, ln(1.5, (3, 9), (7, 6.5), (15, 6.5), (20, 9)), 0.5), (0xB8AC8C, ln(0.7, (3, 9), (20, 9)), 0.3))
    return put((size(tight(dye(t("log"), 0x7E6038, 0.8)), 21, 8), 1, 14), (size(tight(turn(t("shaft_wood"), 45)), 4, 16), 10, 1), (bow, 0, 0))


def poultice():
    return put((t("towel"), 0, 0), (size(tight(t("veggy_wild")), 9, 7), 8, 9))


def souwester():
    return dye(t("cowboy_hat"), 0xD0A41C)


def foot_wraps():
    s = dye(t("socks_bowling"), 0xA8987A)
    s = each(s, lambda x, y, q: tuple(int(v * 0.6) for v in q[:3]) + (q[3],) if (y + x // 2) % 4 == 0 and lum(q) > 40 else q)
    s = tight(s)
    return put((s, 2, 2), (s, 11, 6))


def rag_hood():
    return dye(t("hoodie"), 0x7C6E58)


def soup():
    red = lambda x, y, q: 7 < y < 15 and lum(q) > 60
    s = t("oatmeal_deluxe")
    return dye(s, 0xB8682C, 0.75, 1.0, lambda x, y, q: abs(q[0] - q[2]) > 24 and lum(q) > 60)


def drawings():
    s = t("alloy_plate")
    lay = Image.new("RGBA", (T * Z, T * Z), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    d.ellipse((8.5 * Z, 9.5 * Z, 14.5 * Z, 14 * Z), outline=(214, 226, 240, 255), width=6)
    for a in ((6, 14.5, 17.5, 14.5), (15.5, 9.5, 18.5, 9.5), (15, 11.5, 18, 11.5), (11.5, 8.5, 11.5, 15)):
        d.line([v * Z for v in a], fill=(200, 214, 232, 255), width=5)
    return Image.alpha_composite(dye(s, 0x2E5486), size(lay, T, T))


def machinery():
    return t("weldrig")


def deck_cannon():
    red = lambda q: q[0] > q[1] * 1.45 and q[0] > 38
    s = keep(t("vp_mounted_browning"), lambda x, y, q: not red(q) and 5 < x < 18 and y > 1)
    return rim(put((size(tight(t("vp_wheel_caster")), 16, 9), 4, 14), (size(tight(s), 13, 20), 5, 1)))


def fruit_pie():
    crust = size(tight(dye(t("bread"), 0xBC8440, 0.8)), 21, 15)
    hole = lambda x, y: 3 < x < 17 and 2 < y < 10 and (x + y) % 4 < 2 and (x - y) % 4 < 2
    dish = size(tight(t("bowl_pewter")), 21, 11)
    pie = each(crust, lambda x, y, q: (128 - y * 4, 26, 40, q[3]) if hole(x, y) else q)
    return put((dish, 1, 10), (pie.crop((0, 0, 21, 12)), 1, 4))


def straw_hat():
    return dye(t("cowboy_hat"), 0xCDAE62)


def castaway():
    log = size(tight(dye(t("log"), 0x7A5A34, 0.8)), 24, 8)
    skin = dye(t("npc_male"), 0xB07C54, 0.75, 1.0, lambda x, y, q: q[0] > q[2] * 1.8 and lum(q) > 40)
    man = Image.alpha_composite(Image.alpha_composite(skin, t("overlay_worn_jeans")), t("overlay_worn_tshirt"))
    return put(*[(log, 0, y) for y in (0, 5, 10, 16)], (size(tight(man), 14, 18), 5, 1))


def gold_ring():
    return paint((0xC8962A, ov(7, 8, 17, 18, 2.4), 0.8))


def gem(x, y, k=1.0):
    q = lambda *p: pg(*[(x + a * k, y + b * k) for a, b in p])
    return [(0x86AEC0, q((2, 0), (9, 0), (11, 3.5), (5.5, 10), (0, 3.5)), 0.5), (0xCFE2EA, q((2, 0), (9, 0), (7.5, 3.5), (3.5, 3.5)), 0.4),
            (0x5C8AA2, q((7.5, 3.5), (11, 3.5), (5.5, 10)), 0.4), (0xA9CBD8, q((3.5, 3.5), (7.5, 3.5), (5.5, 10)), 0.4)]


def diamond():
    return paint(*gem(6.5, 7))


def diamond_necklace():
    s = dye(t("leather_collar"), 0xB4B8BC, 1.0, 1.7, lambda x, y, q: lum(q) > 22)
    return put((s, 0, 0), (paint(*gem(1, 1, 0.6)).crop((0, 0, 9, 9)), 8, 13))


def showerhead():
    s = put((tight(size(t("pipe"), 20, 20)).rotate(0), 0, 0))
    head = size(tight(t("tr_brazier")), 11, 9)
    holes = lambda x, y, q: (58, 60, 62, q[3]) if x % 2 and y % 2 and 2 <= x <= 8 and 2 <= y <= 6 else q
    return put((tight(size(turn(t("pipe"), 25), 18, 18)), 8, 4), (each(head, holes), 3, 9))


def dumbbell():
    puck = size(tight(turn(t("puck"), 90)), 7, 11)
    return put((size(tight(turn(t("shaft_metal"), -45)), 16, 4), 4, 10), (puck, 3, 6), (puck, 14, 6))


def watering_can():
    pot = size(tight(dye(t("rock_pot"), 0x4E7656)), 14, 14)
    arm = paint((0x4E7656, ln(1.8, (13, 15), (19, 7)), 0.6), (0x6E9474, pg((17, 6), (20, 4), (22.5, 7), (20, 9)), 0.6),
                (0x44684C, ln(1.2, (4, 9), (6, 5), (11, 5), (12, 9)), 0.4))
    return put((arm, 0, 0), (pot, 2, 7))


def pretzels():
    return dye(t("bag_plastic"), 0x8A5A30, 0.8)


def crisps():
    return t("bag_plastic")


def chocolate_bar():
    s = size(tight(t("hard_plate")), 17, 13)
    s = dye(s, 0x5A3420, 0.8)
    return mid(each(s, lambda x, y, q: tuple(int(v * 0.55) for v in q[:3]) + (q[3],)
                    if ((x + y // 3) % 5 == 0 or (y + x // 6) % 5 == 0) and lum(q) > 30 else q))


def pole():                                     # the tileset's own wooden shaft
    return keep(t("spear_wood"), lambda x, y, q: x - y < 6)


def rake():
    return put((pole(), 0, 0), (paint((0x7C8084, ln(1.5, (12.5, 3.5), (20, 11)), 0.5),
               *[(0x8E9296, ln(1.0, (12.5 + i * 2.5, 3.5 + i * 2.5), (14.7 + i * 2.5, 1.3 + i * 2.5)), 0.4) for i in range(4)]), 0, 0))


def pitchfork():
    return put((pole(), 0, 0), (paint((0x7C8084, ln(1.3, (13, 6), (18, 11)), 0.5),
               *[(0x969A9E, ln(1.0, (13 + i * 2.5, 6 + i * 2.5), (17.5 + i * 2.5, 1.5 + i * 2.5)), 0.4) for i in range(3)]), 0, 0))


def pruning_shears():
    return t("scissors")


def loppers():
    return t("boltcutters")


def cooked_rice():
    return dye(t("oatmeal_cooked"), 0xDCD8C8, 0.85, 1.0, lambda x, y, q: q[0] - q[2] > 18 and lum(q) > 90)


def crab():
    return mid(size(tight(t("mon_giant_crayfish")), 19, 17))


def raw_fish():
    return mid(t("mon_fish_whitefish"))


def cooked_fish():
    return mid(dye(t("mon_fish_bullhead"), 0x9A6428, 0.55))


def dried_fish():
    return mid(dye(t("mon_fish_trout"), 0x8E7E56, 0.8))


def patchwork_cloak():
    s = dye(t("optical_cloak"), 0x6E5A42)
    for c, x0, y0, x1, y1 in ((0x5A6A78, 6, 5, 12, 11), (0x84463A, 12, 10, 18, 16), (0x74743E, 4, 13, 10, 20), (0x8A7A58, 15, 17, 21, 22)):
        s = dye(s, c, 0.9, 1.0, lambda x, y, q: x0 <= x + y // 6 <= x1 and y0 <= y <= y1 and lum(q) > 26)
    return s


def bunk():
    return put((dye(t("tr_rollmat"), 0x56687A), 0, 0), (size(tight(turn(t("pillow"), 24)), 9, 8), 4, 8))


def flower_pot():
    s = dye(t("bowl_clay"), 0xA45C38)
    return dye(s, 0x3C2A1C, 1.0, 1.0, lambda x, y, q: 7 < y < 11 and 7 < x < 16 and lum(q) < 95)


def wooden_bucket():
    s = size(tight(dye(t("bowl_clay"), 0x80592F)), 17, 17)
    s = each(s, lambda x, y, q: tuple(int(v * 0.68) for v in q[:3]) + (q[3],) if x % 4 == 0 and y > 6 and lum(q) > 30 else q)
    s = each(s, lambda x, y, q: (92 + x * 3, 94 + x * 3, 96 + x * 3, q[3]) if y in (8, 14) and lum(q) > 30 else q)
    bail = paint((0x8A8E92, lambda d: d.arc([v * Z for v in (4.5, 1.5, 19.5, 15)], 180, 360, fill=255, width=9), 0.4))
    return put((bail, 0, 0), (s, 3, 6))


def wooden_can():
    return dye(t("teapot"), 0x86603A, 0.9)


def ice_pick():
    return put((paint((0x9A9EA2, ln(1.0, (10, 13), (19, 4)), 0.4)), 0, 0), (paint((0x7C4E2A, ln(3.2, (5.5, 17.5), (9.5, 13.5)), 1.0)), 0, 0))


def fishing_net():
    s = dye(t("bag_canvas"), 0x9C8A5C)
    a = s.getchannel("A").load()
    s = each(s, lambda x, y, q: q if (x + y) % 4 == 0 or (x - y) % 4 == 0 or a[x, y] < 250 or lum(q) < 40 else q[:3] + (40,))
    cork = size(tight(t("rock")), 5, 4)
    return put((s, 0, 0), (cork, 4, 1), (cork, 14, 2))


def lamp_on_post(lamp):                         # a ship's lantern on a post
    post = bit("t_fence_post", 5, 12, 0x6A4A2C, 0.9)
    return rim(put((post, 10, 12), (bit(lamp, 9, 14), 8, 0)))


def lamp_post():
    return lamp_on_post("oil_lamp")


def lamp_post_lit():
    return lamp_on_post("oil_lamp_on")


def fishing_rod():                              # a long shaft, its line wound at the grip and hanging from the tip
    s = dye(t("q_staff"), 0x8A5C30, 0.8)
    line = dye(t("string_36"), 0xC8C4B0, 0.6)
    b = tight(line)
    reel = size(b, 7, 7)
    hang = [(0xC8C4B0, ln(0.6, (19, 4), (20, 15)), 0.2), (0x8E9296, ln(0.8, (20, 15), (19, 17), (17.5, 15.5)), 0.4)]
    return put((s, 0, 0), (reel, 4, 13), (paint(*hang), 0, 0))


def plastic_bag():
    return dye(t("bag_meat_vac"), 0xB9C0C2, 0.9)


def beef_jerky():
    return dye(t("bacon"), 0x6E3826, 0.75)


def boulder():
    s = dye(t("f_hay"), 0x77756E)
    cleft = lambda x, y, q: tuple(int(v * 0.6) for v in q[:3]) + (q[3],) if abs(x - 15 + (y - 6) // 3) < 1 and 6 < y < 15 else q
    return each(s, cleft)


def mound():                                    # the tileset's heap of earth without its square
    return keep(t("t_dirtmound"), lambda x, y, q: ((x - 11.5) / 9.5) ** 2 + ((y - 12) / 8.5) ** 2 < 1)


def grave():
    slab = paint((0x8C8C84, lambda d: (d.rectangle([v * Z for v in (6.5, 6.5, 17.5, 16.5)], fill=255),
                                       d.ellipse([v * Z for v in (6.5, 1.5, 17.5, 12)], fill=255)), 0.9))
    grit = t("t_concrete")
    g = [[lum(grit.getpixel((x, y))) for y in range(T)] for x in range(T)]
    m = sum(map(sum, g)) / T / T
    slab = each(slab, lambda x, y, q: tuple(v + (g[x][y] - m) * 1.2 for v in q[:3]) + (q[3],) if lum(q) > 40 else q)
    cut = {(x, y) for x in range(9, 16) for y in (7, 10)} - {(9, 10), (15, 10)} | {(x, 13) for x in range(10, 14)}
    slab = each(slab, lambda x, y, q: tuple(v * 0.6 for v in q[:3]) + (q[3],) if (x, y) in cut else q)
    turf = dye(size(mound(), 20, 11), 0x4E5426, 0.8, 0.9)
    return put((each(turf, lambda x, y, q: q[:3] + (q[3] * 0.75,)), 2, 13), (slab, 0, 0))


def fresh_grave():
    wood = dye(t("frame_wood"), 0x94704A, 0.9)
    post = tight(keep(wood, lambda x, y, q: 8 < x < 16 and q[3] > 60))
    bar = tight(wood).crop((0, 7, 24, 16))
    return put((size(mound(), 24, 18), 0, 8), (size(post, 6, 16), 9, 0), (size(bar, 14, 6), 5, 3), (size(post, 6, 16).crop((1, 0, 5, 6)), 10, 0))


def picket_h():
    return dye(turn(t("t_fence_h"), 90), 0xBDB6A2, 0.9)


def picket_v():
    return dye(t("t_fence_v"), 0xBDB6A2, 0.9)


def flat(rows):
    """A picture from rows of pixels."""
    im = Image.new("RGBA", (len(rows[0]), len(rows)))
    im.putdata([q for r in rows for q in r])
    return im


def field_h():                                  # posts and three rails
    return dye(t("t_fence_wire"), 0x9A7448, 1.0, 1.15)


def field_v():                                  # the same seen along it: the top rail, a post at each end
    board = tight(t("t_fence_post"))
    rail = size(board.crop((0, 6, board.width, board.height - 2)), 3, T)
    post = size(tight(field_h()).crop((0, 0, 3, 8)), 5, 5)
    rail = dye(rail, 0x9A7448, 1.0, 1.0)
    return rim(put((rail, 10, 0), (post, 9, 0), (post, 9, T - 5)))


# --- big trees, two squares high: crowns of the tileset's trees heaped on a longer trunk
def water_shape(im, a, deep):
    """Water with its bank left out, so whatever ground it's really in shows there."""
    wet = lambda x, y: 0 <= x < T and 0 <= y < T and im.getpixel((x, y))[2] > im.getpixel((x, y))[0]
    sea = t("t_water_dp@center" if deep else "t_water_sh@center")

    def f(x, y, q):
        if wet(x, y):
            return sea.getpixel((x, y)) if deep else q
        near = any(wet(x + u, y + v) for u, v in ((1, 0), (-1, 0), (0, 1), (0, -1)))
        return (38, 29, 18, 150) if near and not deep else (0, 0, 0, 0)
    return each(im, f)


def water_shallow():
    return like("t_water_sh", lambda im, a: water_shape(im, a, False))


def water_deep():
    return like("t_water_sh", lambda im, a: water_shape(im, a, True))


def heap(parts):
    out = Image.new("RGBA", (T, 2 * T), (0, 0, 0, 0))
    for im, x, y in parts:
        lay = Image.new("RGBA", (T, 2 * T), (0, 0, 0, 0))
        lay.paste(im, (x, y))
        out = Image.alpha_composite(out, lay)
    return out


def tall(kind, season):
    """One big tree, 24 x 48."""
    im = t("t_tree" + kind + season)
    crown = lambda a, b: tight(im.crop((0, a, T, b)))
    flip = ImageOps.mirror
    dark = lambda i, k: each(i, lambda x, y, q: tuple(int(v * k) for v in q[:3]) + (q[3],))
    if kind == "_pine":                         # tiers, each wider than the one above
        tier = crown(0, 20)
        foot = im.crop((0, 17, T, 24))
        w = tier.width
        return heap([(foot, 0, 41)] + [(dark(size(flip(tier) if n % 2 else tier, int(w * k), int(tier.height * h)), d),
                                        (T - int(w * k)) // 2, y)
                                       for n, (k, h, y, d) in enumerate(((1.0, 1.0, 24, 0.82), (0.95, 1.0, 15, 0.9), (0.78, 0.95, 7, 0.97), (0.55, 0.8, 1, 1.05)))])
    if kind == "_deadpine":                     # bare: the same snag twice, the upper one thinner
        top, low = tight(im), tight(im.crop((0, 8, T, 24)))
        return heap([(size(low, low.width, 24), (T - low.width) // 2, 23), (size(flip(top), top.width, 26), (T - top.width) // 2, 1)])
    cut = {"": 17, "_blackjack": 17, "_fungal": 17}[kind]
    leaf = im if kind == "_fungal" else keep(im, lambda x, y, q: not (q[0] > q[1] + 6 and q[0] > q[2] + 12))    # its halo of earth
    top, foot = tight(leaf.crop((0, 0, T, cut))), im.crop((4, cut + 2, T - 4, T))
    trunk = im.crop((8, cut + 1, 16, cut + 4))
    puff = lambda w, h, k, turned=False: dark(size(flip(top) if turned else top, w, h), k)
    out = heap([(foot, 4, 2 * T - foot.height)] + [(trunk, 8, y) for y in (40, 38, 35, 32, 29)] +
               [(puff(15, 12, 0.62), 1, 21), (puff(15, 12, 0.66, True), 8, 22), (puff(23, 17, 0.8, True), 0, 12),
                (puff(15, 13, 0.92), 0, 8), (puff(15, 13, 0.9, True), 9, 7), (puff(18, 15, 1.04, True), 3, 1)])
    edge = out.copy()                           # one soft dark edge round the whole crown
    for x in range(T):
        for y in range(36):
            n = [out.getpixel((u, v))[3] for u, v in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)) if 0 <= u < T and 0 <= v < 2 * T]
            if out.getpixel((x, y))[3] < 60 and max(n) > 150:
                edge.putpixel((x, y), (18, 20, 12, 170))
    return edge


def halves():
    """sk_tall_<tree> is its lower square, sk_tall_<tree>_top the one above."""
    out = []
    for name, kind, seasons in (("tree", "", 1), ("pine", "_pine", 1), ("oak", "_blackjack", 1), ("dead", "_deadpine", 1), ("fungal", "_fungal", 0)):
        for season in ("", "_season_winter")[:1 + seasons]:
            for part, y in (("", T), ("_top", 0)):
                def f(kind=kind, season=season, y=y):
                    return tall(kind, season).crop((0, y, T, y + T))
                f.__name__ = "tall_" + name + part + season
                out.append(f)
    return out


def pier():                                     # the dock's own boards, laid the width of the square
    a, b = t("t_dock@end_piece"), t("t_dock@edge")
    rows = [(a, y) for y in range(8, 23)] + [(b, y) for y in range(15, 24)]
    return flat([[im.getpixel((8 + (x % 16 if x % 16 < 8 else 15 - x % 16), y)) for x in range(T)] for im, y in rows])


def pier_edge():                                # its side beam
    im, dock = Image.new("RGBA", (T, T), (0, 0, 0, 0)), t("t_dock@edge")
    for x in range(T):
        im.putpixel((x, 0), dock.getpixel((6, x)))
        im.putpixel((x, 1), (30, 18, 8, 90))
    return im


def pier_post(x, y):                            # and its post heads
    wood, dark = t("t_dock@end_piece").getpixel((6, 6)), t("t_dock@end_piece").getpixel((7, 6))
    im = Image.new("RGBA", (T, T), (0, 0, 0, 0))
    for u in range(5):
        for v in range(5):
            if (u in (0, 4)) and (v in (0, 4)):
                continue
            c = dark if u in (0, 4) or v in (0, 4) else wood
            k = 1.25 if (u, v) in ((1, 1), (2, 1), (1, 2)) else 0.8 if u in (0, 4) or v in (0, 4) else 1
            im.putpixel((x + u, y + v), tuple(min(255, int(q * k)) for q in c[:3]) + (255,))
    return im


def pier_post_nw():
    return pier_post(0, 0)


def pier_post_ne():
    return pier_post(19, 0)


def pier_post_se():
    return pier_post(19, 19)


def pier_post_sw():
    return pier_post(0, 19)


# --- things that join up: a picture for each way of joining (see piece_for in tiles.cpp)
ARMS = {"center": "NESW", "corner": "ES", "edge": "NS", "end_piece": "S", "t_connection": "ESW", "unconnected": ""}


def like(base, f):
    """The tileset's own joined-up thing, each piece changed by f(picture, its arms)."""
    return {p: f(t(base + "@" + p) if base + "@" + p in BASE else t(base), a) for p, a in ARMS.items()}


def grey(im, by):
    return each(im, lambda x, y, q: tuple(v + (lum(q) - v) * by for v in q[:3]) + (q[3],))


def two(im, stones, cap, light=1.0, cap_light=1.0):
    """A wall in new colours: its stones, and the pale coping along its top."""
    pale = lambda q: lum(q) > 118 and max(q[:3]) - min(q[:3]) < 62 and q[0] >= q[1] >= q[2]
    a, b = dye(im, stones, 1, light, lambda x, y, q: not pale(q)), dye(im, cap, 1, cap_light, lambda x, y, q: pale(q))
    return each(im, lambda x, y, q: b.getpixel((x, y)) if pale(q) else a.getpixel((x, y)))


def stonework(stones, cap):
    """The tileset's block wall in other colours; its T piece has no stem, so that one's cut from the log wall."""
    out = like("t_rock", lambda im, a: two(im, stones, cap))
    tee = t("t_wall_log@t_connection")
    top = lambda x, y: 10 <= y <= 13 or (10 <= x <= 13 and y > 13)
    a, b = dye(tee, stones, 1, 1.0), dye(tee, cap, 1, 0.95)
    out["t_connection"] = each(tee, lambda x, y, q: (b if top(x, y) else a).getpixel((x, y)))
    return out


def wall_stone():                               # dry stone, grey
    return stonework(0x85827A, 0xB4AEA2)


def wall_brick():
    return like("t_wall_h", lambda im, a: two(im, 0x8E4A34, 0xB09A84, 1.0))


def wall_mudbrick():
    return stonework(0x9A7446, 0xC6A472)


def wall_concrete():
    return like("t_wall_metal_v", lambda im, a: two(im, 0x83857F, 0xBDBCB2, 1.0))


def wall_plaster():
    return like("t_wall_log", lambda im, a: dye(im, 0xB9BBB0, 0.95, 0.95))


def wall_sheet():                               # corrugated sheets, rust running down them
    def f(im, a):
        dice = random.Random(len(a) * 7 + 3)
        rust = {(x, y) for _ in range(6) for x0, y0, n in [(dice.randrange(1, 22), dice.randrange(T), dice.randrange(3, 9))]
                for x in (x0, x0 + 1) for y in range(y0, min(T, y0 + n))}
        im = two(im, 0x6E7C84, 0xA9B4B8)
        r = dye(im, 0x8A5630, 0.8)
        along = "N" in a or "S" in a             # the ribs stand across the run of the wall
        across = "E" in a or "W" in a

        def px(x, y, q):
            if q[3] < 200 or lum(q) < 40:
                return q
            if (x, y) in rust:
                q = r.getpixel((x, y))
            k = y if along and not across or (along and across and abs(x - 11.5) < 11.5 and not 1 < y < 22) else x
            return tuple(int(min(255, v * (1.16, 1.0, 0.74)[k % 3])) for v in q[:3]) + (q[3],)
        return each(im, px)
    return like("t_wall_metal_v", f)


def wall_canvas():                              # canvas laced over poles
    def f(im, a):
        flat_ = dye(im, 0xA08E64, 1.0)
        return each(flat_, lambda x, y, q: q if lum(q) < 34 else tuple(int(q[i] * 0.55 + (150, 132, 92)[i] * 0.45) for i in range(3)) + (q[3],))
    return like("t_wall_log", f)


def low(im, arms, wide=7):
    """Only the middle of a wall: one low enough to climb, the ground showing beside it."""
    def on(x, y):
        dx, dy = x - 11.5, y - 11.5
        return (abs(dx) < wide and abs(dy) < wide) or \
            (abs(dx) < wide and ((dy < 0 and "N" in arms) or (dy > 0 and "S" in arms))) or \
            (abs(dy) < wide and ((dx < 0 and "W" in arms) or (dx > 0 and "E" in arms)))
    return rim(keep(im, lambda x, y, q: on(x, y)))


def wall_low():
    return {p: low(im, ARMS[p]) for p, im in wall_stone().items()}


def floor_clay():
    return dye(t("t_dirt"), 0x8C6A48, 0.85, 1.0)


def floor_tiled():
    return grey(dye(t("t_floor_green"), 0xA9B4A6, 0.8, 0.95), 0.2)


def floor_rug():                                # red carpet, bordered where it ends
    red, gold, blue = dye(t("t_carpet_red"), 0x7E2A2C, 0.9), dye(t("t_carpet_yellow"), 0xA8843C, 0.9), dye(t("t_carpet_red"), 0x2C3A56, 1)

    def f(im, arms):
        def c(x, y, q):
            d = min([99] + [n for k, n in (("N", y), ("E", 23 - x), ("S", 23 - y), ("W", x)) if k not in arms])
            m = abs(x - 11.5) + abs(y - 11.5)
            src = (gold if (x + y) % 2 else blue) if d == 0 else blue if d <= 2 else gold if d == 3 else \
                gold if 5 < m < 7 or m > 22 else blue if m < 3 else red
            return src.getpixel((x, y))
        return each(red, c)
    return like("t_carpet_red", f)


# --- the ground, dug: earth, its cut face, roots
def earth(k):
    im = t("t_dirt")
    im = [im, ImageOps.mirror(im), ImageOps.flip(im), im.rotate(180)][k]
    return dye(im, 0x553C26, 0.85, 1.0)


def earth_a():
    return earth(0)


def earth_b():
    return earth(1)


def earth_c():                                  # with a few stones in it
    st = tight(dye(t("f_rubble_rock"), 0x6E604E, 0.8))
    return Image.alpha_composite(earth(2), put((size(st.crop((0, 0, 11, 10)), 7, 6), 3, 5), (size(st.crop((9, 8, 20, 18)), 6, 5), 14, 14)))


def earth_d():
    return earth(3)


def face(seed, lip, deep):
    """Where it's been cut away: a dark ragged edge, light catching the lip behind it."""
    dice, im, n = random.Random(seed), Image.new("RGBA", (T, T), (0, 0, 0, 0)), 3
    for x in range(T):
        n = max(2, min(deep, n + dice.choice((-2, -1, 0, 0, 1, 2)))) if 2 < x < T - 3 else 3
        for y in range(n):
            im.putpixel((x, y), (15, 12, 9, 255 if y < n - 1 else 190))
        for y, a in ((n, 80), (n + 1, 45), (n + 2, 20)):
            im.putpixel((x, y), lip + (a,))
    return im


def earth_face_a():
    return face(5, (158, 118, 76), 6)


def earth_face_b():
    return face(11, (158, 118, 76), 6)


def rock_face_a():
    return face(6, (186, 184, 174), 8)


def rock_face_b():
    return face(23, (186, 184, 174), 8)


def veins(share, light=True):
    """Only the winding lines of the fungus ground (or, not light, the hollows between)."""
    im = t("t_fungus")
    ls = sorted(lum(im.getpixel((x, y))) for x in range(T) for y in range(T))
    cut = ls[int(len(ls) * (1 - share if light else share))]
    return keep(im, lambda x, y, q: lum(q) >= cut if light else lum(q) <= cut)


def roots():                                    # roots, winding like the veins of the fungus ground
    im = dye(veins(0.12), 0x866944, 0.9, 1.0)
    dark = ImageChops.offset(each(im, lambda x, y, q: (24, 16, 10, 150)), 0, 1)
    return Image.alpha_composite(dark, im)


def rock(k):                                    # living rock: rough and cracked, nothing laid or squared
    im = grey(dye(t("t_dirt"), 0x64635E, 0.95), 0.2)
    if k % 2:
        im = ImageOps.flip(im)
    big = t("fd_rubble") if "fd_rubble" in BASE else im           # broken up into uneven lumps
    lump = size(big.crop((0, 0, 12, 12)), T, T)
    if k > 1:
        lump = lump.rotate(90 * k)
    ls = sorted(lum(lump.getpixel((x, y))) for x in range(T) for y in range(T))
    m = max(1.0, ls[len(ls) // 2])
    im = each(im, lambda x, y, q: tuple(v * (0.55 + 0.45 * max(0.5, min(1.6, lum(lump.getpixel((x, y))) / m))) for v in q[:3]) + (255,))
    cracks = veins(0.10).rotate(90 * k)
    return each(im, lambda x, y, q: tuple(v * 0.5 for v in q[:3]) + (255,) if cracks.getpixel((x, y))[3] else q)


def rock_a():
    return rock(0)


def rock_b():
    return rock(1)


def rock_c():
    return rock(2)


def rock_d():
    return rock(3)


def lode(arms, seed, r):                        # which part of the square the ore runs through: an uneven patch,
    dice, big = random.Random(seed), Image.new("L", (T * Z, T * Z), 0)          # reaching to the squares that have it too
    d = ImageDraw.Draw(big)

    def blob(x, y, w):
        d.ellipse(((x - w) * Z, (y - w) * Z, (x + w) * Z, (y + w) * Z), fill=255)
    for _ in range(9):
        blob(12 + dice.uniform(-r, r) * 0.7, 12 + dice.uniform(-r, r) * 0.7, r * dice.uniform(0.35, 0.6))
    for k, dx, dy in (("N", 0, -1), ("E", 1, 0), ("S", 0, 1), ("W", -1, 0)):
        for i in range(0, 16, 2) if k in arms else ():
            side = dice.uniform(-2.5, 2.5) * (1 - i / 15.0)
            blob(12 + dx * i + dy * side, 12 + dy * i + dx * side, r * (0.75 if i > 11 else dice.uniform(0.55, 0.95)))
    for a, b, x, y in (("N", "E", 18, 6), ("E", "S", 18, 18), ("S", "W", 6, 18), ("W", "N", 6, 6)):
        if a in arms and b in arms:              # squares of it all round that corner: solid there
            d.rectangle(((x - 6) * Z, (y - 6) * Z, (x + 6) * Z, (y + 6) * Z), fill=255)
    return big.resize((T, T), Image.BOX)


def ore(base, colour, light, seed, r):
    """The coloured grains of the tileset's ore in a patch, the rock dark round them."""
    src, out = dye(t(base), colour, 0.9, light), {}
    grain = keep(t(base), lambda x, y, q: max(q[:3]) - min(q[:3]) > 48)
    for n, (p, arms) in enumerate(ARMS.items()):
        m, im = lode(arms, seed + n, r).load(), Image.new("RGBA", (T, T), (0, 0, 0, 0))
        for x in range(T):
            for y in range(T):
                if m[x, y] > 100:
                    im.putpixel((x, y), src.getpixel((x, y)) if grain.getpixel((x, y))[3] else (30, 27, 25, 110))
        out[p] = im
    return out


def ore_iron():
    return ore("t_rock_red", 0x8A4C30, 0.95, 4, 8)


def ore_coal():
    return {p: each(im, lambda x, y, q: (20, 19, 22, 235) if q[3] < 200 else (62, 62, 70, 255) if (x * 7 + y * 3) % 11 == 0 else (28, 27, 31, 255))
            for p, im in ore("t_rock_blue", 0x1D1C20, 0.9, 9, 9).items()}


def ore_gem():
    return ore("t_rock_green", 0x58B8AC, 1.1, 2, 5)


def pool():                                     # still water in a hollow of the floor
    src, out = dye(t("t_water_pool"), 0x35606A, 0.6, 0.85), {}
    for n, (p, arms) in enumerate(ARMS.items()):
        m, im = lode(arms, 60 + n, 11).load(), Image.new("RGBA", (T, T), (0, 0, 0, 0))
        solid = lambda x, y: m[max(0, min(T - 1, x)), max(0, min(T - 1, y))] > 110
        for x in range(T):
            for y in range(T):
                if solid(x, y):
                    q = src.getpixel((x, y))
                    f = 0.5 if not solid(x, y - 1) or not solid(x - 1, y) else 1.0       # under the near lip
                    im.putpixel((x, y), tuple(int(v * f) for v in q[:3]) + (255,))
                elif solid(x, y - 1) or solid(x - 1, y) or solid(x, y + 1) or solid(x + 1, y):
                    im.putpixel((x, y), (9, 9, 10, 170))
        out[p] = im
    return out


def buried():                                   # rock showing through the earth, one mass where there's more of it
    src, out = rock(0), {}
    for n, (p, arms) in enumerate(ARMS.items()):
        m, im = lode(arms, 40 + n, 10).load(), Image.new("RGBA", (T, T), (0, 0, 0, 0))
        solid = lambda x, y: m[max(0, min(T - 1, x)), max(0, min(T - 1, y))] > 110
        for x in range(T):
            for y in range(T):
                if solid(x, y):
                    q, f = src.getpixel((x, y)), 1.0
                    if not solid(x, y + 1) or not solid(x + 1, y):
                        f = 0.45
                    elif not solid(x, y - 1) or not solid(x - 1, y):
                        f = 1.35
                    im.putpixel((x, y), tuple(int(min(255, v * f)) for v in q[:3]) + (255,))
                elif solid(x, y - 1) or solid(x - 1, y):
                    im.putpixel((x, y), (16, 11, 7, 150))
        out[p] = im
    return out


# --- crops, made of the tileset's plants and vegetables
def patch(*plants):
    """(picture, x, y): plants standing in a plot, by the middle of the foot, the far ones first.
    A fourth number lifts one up: a flower or a head on the plant before it."""
    plants = sorted([(q + (0,))[:4] for q in plants], key=lambda q: q[2])
    return put(*[(im, x - im.width // 2, y - up - im.height + 1) for im, x, y, up in plants])


FOUR, SIX = ((7, 11), (17, 10), (6, 21), (17, 22)), ((5, 9), (12, 8), (19, 9), (5, 20), (12, 21), (19, 20))


def bit(name, w, h, c=None, light=1.0, mix=0.9, deg=0):
    im = t(name)
    if c is not None:
        im = dye(im, c, mix, light)
    im = tight(im)
    if deg:
        im = tight(turn(im, deg))
    return size(im, w, h)


def crop_sown():
    s = bit("seed_barley", 7, 5, 0x2E2014)
    return patch(*[(s, x, y) for x in (6, 17) for y in (8, 15, 22)])


def crop_potatoes_1():
    return patch(*[(bit("t_shrub_blueberry_harvested", 8, 7), x, y) for x, y in FOUR])


def crop_potatoes_2():
    bush, fl = bit("t_shrub_blueberry_harvested", 12, 11, 0x4C7A34, 1.0, 0.6), bit("f_dahlia", 10, 7)
    return patch(*([(bush, x, y) for x, y in FOUR] + [(fl, x, y, 3) for x, y in FOUR[1:3]]))


def crop_potatoes_3():
    bush, spud = bit("t_shrub_blueberry_harvested", 11, 9, 0x8C8436, 1.0, 0.85), bit("potato_raw", 7, 5, 0x94703E, 1.1, 0.7)
    return patch(*([(bush, x, y - 2) for x, y in FOUR] + [(spud, x + 2, y + 1) for x, y in FOUR]))


def fronds(w, h, light=1.0):
    return bit("veggy_wild", w, h, 0x4E9A3C, light, 0.7, 45)


def crop_carrots_1():
    return patch(*[(fronds(6, 6, 1.1), x, y - 1) for x, y in SIX])


def crop_carrots_2():
    return patch(*[(fronds(8, 10), x, y) for x, y in SIX])


def crop_carrots_3():
    root = size(tight(dye(turn(t("carrot"), -45), 0xD8772A, 0.0)), 6, 16).crop((0, 6, 6, 10))
    return patch(*([(root, x, y + 1) for x, y in SIX] + [(fronds(8, 9), x, y - 2) for x, y in SIX]))


def crop_cabbage_1():
    return patch(*[(bit("f_plant_seedling", 9, 8, 0x86B070, 1.0, 0.6), x, y) for x, y in FOUR])


def cabbage(leaf, head):
    a, b = bit("t_shrub", leaf, leaf - 2, 0x4E7E62, 1.0, 0.85), bit("lettuce", head, head - 1, 0x8CBC82, 1.0, 0.75)
    return patch(*[q for x, y in FOUR for q in ((a, x, y), (b, x, y, 1))])


def crop_cabbage_2():
    return cabbage(10, 6)


def crop_cabbage_3():
    return cabbage(12, 9)


def blades(w, h, c, light=1.0):
    return bit("t_underbrush", w, h, c, light, 0.9)


def crop_wheat_1():
    return patch(*[(blades(8, 5, 0x6E9A3A), x, y) for x, y in SIX])


def crop_wheat_2():
    return patch(*[(blades(9, 11, 0x7E9A3C), x + d, y) for x, y in ((5, 11), (12, 11), (19, 11), (4, 17), (12, 17), (20, 17), (5, 23), (12, 23), (19, 23)) for d in (0,)])


def crop_wheat_3():
    stalk, ear = blades(8, 11, 0xB08A3A), bit("wheat", 4, 8, 0xD8AE54, 1.05, 0.5)
    at = ((5, 13), (12, 12), (19, 13), (5, 22), (12, 23), (19, 22))
    return patch(*([(stalk, x, y) for x, y in at] + [(ear, x + d, y - 6 - (d > 0)) for x, y in at for d in (-2, 2)]))


# --- racks, traps, marks on trees
def shade(x0, y0, x1, y1, a=90):
    big = Image.new("L", (T * Z, T * Z), 0)
    ImageDraw.Draw(big).ellipse((x0 * Z, y0 * Z, x1 * Z, y1 * Z), fill=a)
    im = Image.new("RGBA", (T, T), (10, 8, 5, 0))
    im.putalpha(big.resize((T, T), Image.BOX))
    return im


def frame(c, light=1.0):
    im = dye(t("vp_frame_wood_horizontal2"), c, 0.7, light)
    return tight(im)


def rack():
    f = frame(0x8A6236)
    rail = f.crop((3, 0, f.width - 3, 4))
    return put((shade(1, 18, 23, 24), 0, 0), (size(f, 24, 20), 0, 3), (size(rail, 18, 3), 3, 12))


def smoke_rack():
    f = frame(0x4E3A2A, 0.9)
    rail = f.crop((3, 0, f.width - 3, 4))
    return put((shade(1, 18, 23, 24), 0, 0), (bit("f_ash", 14, 6), 5, 18), (size(f, 24, 20), 0, 3), (size(rail, 18, 3), 3, 12))


def strip(c, light):                            # one strip of meat, hung up; the rack puts up to six side by side
    im = size(tight(turn(dye(t("bacon"), c, 0.8, light), 90)).crop((1, 0, 6, 17)), 4, 11)
    return put((im, 0, 0))


def strip_raw():
    return strip(0xB4443C, 1.05)


def strip_done():
    return strip(0x6E3A22, 0.95)


def strip_rotten():
    return strip(0x6E7A3C, 0.95)


def rope(h, c=0xB49A62):                        # a length of rope, straight down
    im = dye(t("vp_frame_wood_vertical"), c, 0.9)
    return size(tight(im).crop((0, 0, tight(im).width, 24)), 3, h)


def trunk(w, h, deg=0):
    im = dye(t("log"), 0x6E5236, 0.75, 1.05)
    return size(tight(turn(im, deg) if deg else im), w, h)


def stake(w, h, deg=45, c=0x9A7444):
    return size(tight(turn(dye(t("shaft_wood_heavy"), c, 0.6), deg)), w, h)


def trap_snapped():
    wire = keep(t("tr_tripwire"), lambda x, y, q: not (8 <= x <= 14 and 5 <= y <= 14))
    return put((wire, 0, 0), (bit("can_food", 6, 7), 13, 15), (bit("bottle_glass", 5, 7), 8, 16))


def trap_deadfall():
    return put((shade(2, 15, 22, 23), 0, 0), (stake(3, 11), 16, 10), (bit("meat", 7, 5), 11, 17), (trunk(22, 14, 28), 1, 2))


def trap_fallen():
    return put((shade(1, 13, 23, 22), 0, 0), (trunk(23, 11), 0, 9), (stake(9, 3, -45), 14, 19))


def mesh():
    return dye(t("fishing_net") if "fishing_net" in BASE else keep(t("fd_web@center"), lambda x, y, q: q[3] > 60), 0xB8A680, 0.85)


def trap_net():
    return put((shade(2, 8, 22, 23, 45), 0, 0), (rope(8), 11, 0), (size(tight(mesh()), 20, 16), 2, 7))


def trap_netheap():
    n = tight(mesh())
    return put((shade(3, 12, 21, 22), 0, 0), (rope(11), 11, 0), (rim(put((size(n, 17, 9), 3, 11))), 0, 0), (size(n, 11, 7), 7, 9))


def trap_brush():
    st = lambda w, h, d: size(tight(turn(dye(t("stick"), 0x7A5630, 0.7), d)), w, h)
    return put((stake(17, 4, -45, 0x6A4A2A), 3, 8), (st(14, 9, 0), 4, 7), (stake(16, 5, -35, 0x7A5630), 5, 12), (st(13, 9, 180), 8, 9),
               (bit("splinter", 11, 8, 0x7E5C36), 3, 10))


def trap_log():
    return put((shade(3, 18, 21, 23, 60), 0, 0), (rope(6), 5, 0), (rope(6), 16, 0), (trunk(21, 9), 1, 3),
               (dye(size(tight(t("vp_xlframe_vertical")), 1, 11), 0xA8A8A0), 12, 11))


def trap_swung():
    return put((shade(2, 17, 22, 23), 0, 0), (rope(13), 5, 0), (rope(13), 16, 0), (trunk(22, 10), 1, 10))


def trap_iron():
    sp = size(tight(turn(t("spike"), 45)), 4, 10)
    sp = dye(sp, 0x9AA0A6, 0.7, 1.05)
    return patch(*[(sp, x, y) for x, y in ((8, 14), (13, 13), (17, 14), (6, 18), (11, 19), (16, 18))])


def mark_struck():                              # split and burnt down the trunk, the wood pale in the split
    return paint((0x1E1A17, ln(2.8, (12, 2), (13, 7), (11.3, 12), (12.5, 17), (12, 22)), 0.7),
                 (0xB08850, ln(1.1, (12, 4), (13, 7.5), (11.4, 12), (12.4, 16), (12, 20)), 0.4))


def mark_cross():
    return paint((0x3A2816, ln(2.6, (8, 12), (16, 20)), 0.5), (0x3A2816, ln(2.6, (16, 12), (8, 20)), 0.5),
                 (0xBC965E, ln(1.3, (8.5, 12.5), (15.5, 19.5)), 0.4), (0xBC965E, ln(1.3, (15.5, 12.5), (8.5, 19.5)), 0.4))


def mark_rag():
    return put((bit("bandana", 15, 8), 4, 13))


# --- boats: the hull is shaped in tiles.cpp and laid with these; everything has the bow upward
def boat_deck():
    return pier().rotate(90)


def boat_plate():
    return t("t_metal_floor").convert("RGBA")


def boat_rail():                                # the log wall's cap, lying fore and aft
    im = t("t_wall_log@edge")
    return flat([[im.getpixel((10 + x % 4, 4 + y % 16)) for x in range(T)] for y in range(T)])


def raft_logs(cut_top, cut_end):
    """Four logs side by side, a length of them; roped across, sawn at the ends."""
    bark = tight(dye(t("log"), 0x7A5A38, 0.6, 1.1))
    bark = bark.crop((3, 3, 15, bark.height - 2))
    lash, out = size(turn(rope(12), 90), 24, 2), Image.new("RGBA", (T, T), (0, 0, 0, 0))
    for k in range(4):
        n = size(turn(ImageOps.flip(bark) if k % 2 else bark, 90), 6, 24)
        top, end = (1 + k * 3 % 4) if cut_top else 0, 24 - (1 + k * 5 % 4 if cut_end else 0)
        for x in range(6):
            for y in range(top, end):
                q = n.getpixel((x, y))
                f = (0.35, 0.95, 1.2, 1.1, 0.85, 0.35)[x]
                if (cut_top and y < top + 2) or (cut_end and y >= end - 2):
                    q = (186, 150, 100)
                out.putpixel((k * 6 + x, y), tuple(int(min(255, v * f)) for v in q[:3]) + (255,))
    y = 7 if cut_top else 15 if cut_end else 11
    return put((out, 0, 0), (each(lash, lambda x, y, q: (30, 22, 12, 150)), 0, y + 1), (lash, 0, y))


def raft_bow():
    return raft_logs(True, False)


def raft_mid():
    return raft_logs(False, False)


def raft_stern():
    return raft_logs(False, True)


def no_red(im):                                 # the car it was painted on
    return keep(im, lambda x, y, q: not (q[0] > q[1] * 1.45 and q[0] > 38) and 0 < y < 23 and 0 < x < 23)


def deck_helm():
    return rim(no_red(t("vp_controls")))


def deck_mg():
    return rim(put((size(tight(t("vp_wheel_caster")), 14, 8), 5, 15), (no_red(t("vp_m249")), 0, 0)))


def deck_lamp():
    return rim(put((bit("oil_lamp", 10, 18), 7, 3)))


def deck_still():
    return rim(dye(t("vp_water_tank"), 0xA8703E, 1.0, 1.0))


def deck_plate():
    return rim(put((dye(t("t_metal_floor"), 0x80868C).crop((2, 2, 22, 22)), 2, 2)))


def deck_canopy():
    im = dye(t("vp_roof"), 0xB09A70, 1.0)
    im = each(im, lambda x, y, q: tuple(int(v * (1.12 if x in (1, 12) else 0.82 if x in (11, 22) else 1)) for v in q[:3]) + (255,))
    return rim(put((im.crop((1, 1, 23, 23)), 1, 1)))


def deck_locker():
    return t("f_crate_c")


def deck_net():
    return mesh()


def flag_staff():
    return rim(put((dye(size(tight(t("vp_frame_wood_vertical")), 2, 17), 0x6E5030), 11, 1)))


def flag_cloth():                               # pale: her owners' colour goes on in the game
    weave = grey(t("t_carpet_red") if "t_carpet_red" in BASE else t("vp_roof"), 1.0)
    im, dip = Image.new("RGBA", (T, T), (0, 0, 0, 0)), (0, 0, 0, 1, 1, 1, 0, 0, 0, 1)
    for x in range(10):
        for y in range(7):
            v = min(255, lum(weave.getpixel((x + 2, y + 2))) * 0.3 + (205, 215, 205, 175, 160, 185, 215, 205, 180, 160)[x])
            im.putpixel((13 + x, 2 + y + dip[x]), (int(v),) * 3 + (255,))
    return rim(im)


# ---- Settlements on the sea chart, by size: seen small and from the front, built of the
# tileset's own canvas, logs and planks.  Each stands in the middle of its square.

def cloth_of(name, c, mix=0.6, light=1.0):
    return dye(t(name), c, mix, light)


def cut_to(tex, w, h, inside, shade):
    """w x h of a texture where inside(x, y), each pixel's light by shade(x, y)."""
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    for x in range(w):
        for y in range(h):
            if inside(x, y):
                q, k = tex.getpixel(((x * 2 + 3) % T, (y * 2 + 3) % T)), shade(x, y)
                out.putpixel((x, y), tuple(int(max(0, min(255, v * k))) for v in q[:3]) + (255,))
    return out


def tent(w, h, c=0x8E8A6C):
    m = (w - 1) / 2.0
    im = cut_to(cloth_of("f_canvas_wall", c), w, h, lambda x, y: abs(x - m) <= (y + 1) * (m + 0.6) / h,
                lambda x, y: 1.22 if x < m else 0.72)
    for y in range(h - max(2, h // 2), h):                      # the way in
        im.putpixel((int(m), y), (22, 18, 14, 255))
    return im


def house(w, wall_h, roof_h, roof=0x6B4A30, wall=0x8A6A44, door=None, light=None):
    """A gable end: planked roof over a log wall."""
    h = wall_h + roof_h
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    wl = cut_to(cloth_of("t_wall_log", wall, 0.7), w - 2, wall_h, lambda x, y: True,
                lambda x, y: (1.15 if x < (w - 2) / 2 else 0.85) * (0.7 if y == 0 else 1))
    im.paste(wl, (1, roof_h), wl)
    rf = cut_to(cloth_of("vp_roof_wood", roof, 0.8), w, roof_h, lambda x, y: min(x, w - 1 - x) >= (roof_h - 1 - y) * 0.8,
                lambda x, y: (1.5 if y == 0 else 1.2 if y % 2 else 0.95) * (1.1 if x < w / 2 else 0.8))
    im.alpha_composite(rf, (0, 0))
    if door is not None:
        for y in range(h - min(3, wall_h), h):
            im.putpixel((door, y), (26, 19, 13, 255))
            im.putpixel((door + 1, y), (26, 19, 13, 255))
    if light is not None:
        im.putpixel((light, h - wall_h + 1), (226, 182, 92, 255))
    return im


def dark_rim(im, light=1.42):
    """One dark pixel round it, as the tileset rims its things; lightened, to stand out on an island."""
    im = each(im, lambda x, y, q: tuple(v * light + 6 for v in q[:3]) + (q[3],) if lum(q) > 34 else q)
    a, out = im.getchannel("A").load(), im.copy()
    for x in range(T):
        for y in range(T):
            if a[x, y] < 128 and any(0 <= u < T and 0 <= v < T and a[u, v] >= 128
                                     for u, v in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))):
                out.putpixel((x, y), (18, 17, 12, 255))
    return out


def map_camp():
    return dark_rim(put((tent(7, 6, 0x7C7A62), 11, 7), (tent(9, 7), 5, 9)))


def map_hamlet():
    return dark_rim(put((house(6, 3, 4, 0x5E4630), 12, 7), (house(9, 4, 5, 0x7A5234, door=5, light=2), 5, 8)))


def map_village():
    return dark_rim(put((house(7, 3, 4, 0x5E4630), 3, 6), (house(7, 3, 4, 0x6A3E30, light=4), 14, 6),
                        (house(9, 4, 5, 0x7A5234, door=5, light=2), 7, 9)))


def map_town():
    tower = house(6, 8, 5, 0x66382E, 0x86847A, light=2)
    stakes = dye(t("t_wall_log"), 0x7A5C3C, 0.7)
    wall = Image.new("RGBA", (22, 4), (0, 0, 0, 0))
    for x in range(22):
        for y in range(x % 2, 4):
            if 9 < x < 13 and y > 0:
                wall.putpixel((x, y), (26, 19, 13, 255))
                continue
            q, k = stakes.getpixel((x * 2 % T, y * 3 + 4)), 1.2 if x % 2 == 0 else 0.8
            wall.putpixel((x, y), tuple(int(min(255, v * k)) for v in q[:3]) + (255,))
    return dark_rim(put((tower, 9, 4), (house(7, 3, 4, 0x5E4630), 2, 7), (house(7, 3, 4, 0x6A3E30, light=4), 15, 7),
                        (house(8, 3, 4, 0x7A5234, light=2), 3, 10), (house(8, 3, 4, 0x664A32, light=5), 13, 10),
                        (wall, 1, 15)))


# The chart's other marks: a pin, a crate, a cross and so on, small and out of the same art
def hard(im):
    return each(im, lambda x, y, q: q[:3] + (255 if q[3] > 110 else 0,))


def map_pin():
    """The marked harbor; its point is the lowest pixel."""
    steel = cut_to(cloth_of("t_wall_log", 0xA0A09A, 1), 1, 6, lambda x, y: True, lambda x, y: 1.3 - y * 0.08)
    ball = cut_to(cloth_of("f_canvas_wall", 0xA83428, 1), 7, 7, lambda x, y: (x - 3) ** 2 + (y - 3) ** 2 < 11.5,
                  lambda x, y: 1.5 if (x, y) in ((1, 2), (2, 1), (2, 2)) else 1.12 - (x + y - 5) * 0.08)
    return dark_rim(put((steel, 12, 12), (ball, 9, 5)), 1.1)


def map_crate():
    """Planks in a lighter frame."""
    def light(x, y):
        return 1.3 if x in (0, 9) or y in (0, 8) else 0.5 if y in (3, 6) else 0.85
    return dark_rim(put((cut_to(cloth_of("t_wall_wood", 0xA07C50, 0.8), 10, 9, lambda x, y: True, light), 7, 7)), 1.1)


def map_cross():
    """People who attack on sight."""
    return dark_rim(put((hard(size(tight(dye(mark_cross(), 0xC23A2E)), 8, 8)), 8, 8)), 1.15)


def map_place():
    """A deserted place; the game tints it by danger."""
    return dark_rim(put((cut_to(cloth_of("t_rock_floor", 0xC8C8C8, 1), 9, 9, lambda x, y: abs(x - 4) + abs(y - 4) <= 4,
                                lambda x, y: 1.15 if y < 4 and x < 4 else 0.7 if y > 5 else 0.95), 7, 7)), 1.0)


def map_boat():
    """A boat of yours from the side, her sail up."""
    hull = cut_to(cloth_of("t_wall_log", 0x94693F, 0.8), 13, 4, lambda x, y: y <= x <= 12 - y,
                  lambda x, y: 1.3 if y == 0 else 0.85)
    mast = cut_to(cloth_of("t_wall_log", 0x6A4A2C, 0.8), 1, 9, lambda x, y: True, lambda x, y: 0.9)
    sail = cut_to(cloth_of("f_canvas_wall", 0xC8BC98, 0.9), 5, 7, lambda x, y: x <= y * 0.75, lambda x, y: 1.12 - x * 0.07)
    return dark_rim(put((mast, 10, 4), (sail, 11, 5), (hull, 5, 13)), 1.1)


def map_note():
    page = cut_to(cloth_of("f_canvas_wall", 0xD8C694, 1), 9, 11, lambda x, y: x - y < 7,
                  lambda x, y: 0.72 if x - y >= 5 and y < 3 else 0.45 if y in (4, 6, 8) and 1 < x < (7 if y != 6 else 6) else 1.05)
    return dark_rim(put((page, 7, 6)), 1.05)


def map_told():
    """An island you were only told of: a shore round the dark."""
    rows = ("...ttttt.....", "..ttdddttt...", ".ttddddddttt.", "ttdddddddddtt", "tdddddddddddt",
            "ttdddddddddtt", ".tttddddddtt.", "...ttdddtt...", "....ttttt....")
    return put((cut_to(cloth_of("t_sand", 0x94805A, 0.6), 13, 9, lambda x, y: rows[y][x] != ".",
                       lambda x, y: 0.16 if rows[y][x] == "d" else 1), 5, 7))


def map_you():
    """You, ashore."""
    return dark_rim(put((cut_to(cloth_of("f_canvas_wall", 0xE0E0D8, 1), 5, 5, lambda x, y: abs(x - 2) + abs(y - 2) < 4,
                                lambda x, y: 1.1 if x + y < 5 else 0.8), 9, 9)), 1.05)


def map_ruins():
    grey = house(9, 4, 5, 0x55504A, 0x6E6A62, door=5)
    gone = each(grey, lambda x, y, q: q[:3] + (0 if y < 5 and (x > 3 or y < 2) or y < 7 and x > 6 or (x, y) == (2, 2) else 255,))
    stub = house(6, 4, 3, 0x55504A, 0x625E58)
    stub = each(stub, lambda x, y, q: q[:3] + (0 if y < 4 + x % 3 else 255,))
    rubble = size(tight(t("f_rubble_rock")), 7, 4)
    return dark_rim(put((stub, 13, 8), (gone, 5, 8), (rubble, 12, 13)))


SPRITES = [strongbox, seed_tin, logbook, skeleton, rotting_body, canopy, prickly_pear, whetstone,
           iron_ore, fire_drill, poultice, souwester, foot_wraps, rag_hood, soup, drawings,
           machinery, deck_cannon, fruit_pie, straw_hat, castaway,
           gold_ring, diamond, diamond_necklace, showerhead, dumbbell, watering_can, pretzels, chocolate_bar, rake,
           pitchfork, pruning_shears, cooked_rice, crab, raw_fish, cooked_fish, dried_fish, patchwork_cloak,
           bunk, flower_pot, wooden_bucket, ice_pick, fishing_net, plastic_bag, beef_jerky, crisps, loppers, wooden_can,
           boulder, grave, fresh_grave, picket_h, picket_v, pier, pier_edge,
           pier_post_nw, pier_post_ne, pier_post_se, pier_post_sw,
           floor_clay, floor_tiled, earth_a, earth_b, earth_c, earth_d, earth_face_a, earth_face_b, roots,
           rock_a, rock_b, rock_c, rock_d, rock_face_a, rock_face_b, crop_sown,
           crop_potatoes_1, crop_potatoes_2, crop_potatoes_3, crop_carrots_1, crop_carrots_2, crop_carrots_3,
           crop_cabbage_1, crop_cabbage_2, crop_cabbage_3, crop_wheat_1, crop_wheat_2, crop_wheat_3,
           rack, smoke_rack, strip_raw, strip_done, strip_rotten, trap_snapped, trap_deadfall, trap_fallen, trap_net,
           trap_netheap, trap_brush, trap_log, trap_swung, trap_iron, mark_struck, mark_cross, mark_rag,
           boat_deck, boat_plate, boat_rail, raft_bow, raft_mid, raft_stern, deck_helm, deck_mg, deck_lamp, deck_still,
           deck_plate, deck_canopy, deck_locker, deck_net, flag_staff, flag_cloth, field_h, field_v, map_camp, map_hamlet, map_village, map_town, map_ruins,
           map_pin, map_crate, map_cross, map_place, map_boat, map_note, map_told, map_you, fishing_rod, lamp_post, lamp_post_lit] + halves()
JOINED = [wall_stone, wall_brick, wall_mudbrick, wall_concrete, wall_plaster, wall_sheet, wall_canvas, wall_low, floor_rug,
          ore_iron, ore_coal, ore_gem, buried, pool, water_shallow, water_deep]
# The tileset's own pictures with the floor or earth painted into them taken out, so
# they stand on whatever they're really on: name -> the ground in it
CUTS = {"t_stairs_up": "t_floor", "t_stairs_down": "t_floor", "t_hole": "t_dirt", "t_pit": "t_dirt",
        "t_pit_shallow": "t_dirt", "t_pit_spiked": "t_dirt", "t_pit_spiked_covered": "t_dirt", "t_dirtmound": "t_dirt"}
# What it looks like in the hand: the same as something like it
HELD = {"sk_fishing_rod": "fishing_rod_basic", "sk_loppers": "hoe", "sk_rake": "hoe", "sk_pitchfork": "hoe", "sk_pruning_shears": "hoe", "sk_dumbbell": "hammer", "sk_ice_pick": "knife_combat"}
WORN = {"sk_souwester": "hat_hard", "sk_rag_hood": "bandana", "sk_straw_hat": "straw_hat", "sk_patchwork_cloak": "cloak", "boots_rubber": "boots_bunker"}


def main():
    png, idx = os.path.join(GFX, "tiles.png"), os.path.join(GFX, "tiles.idx")
    old = Image.open(png).convert("RGBA")
    per = old.width // T
    rows = BASE_ROWS + (len(SPRITES) + len(CUTS) + len(JOINED) * len(ARMS) + per - 1) // per
    new = Image.new("RGBA", (old.width, rows * T), (0, 0, 0, 0))
    new.paste(old.crop((0, 0, old.width, BASE_ROWS * T)), (0, 0))
    lines = [l for l in open(idx, encoding="utf-8").read().split("\n")
             if l and not l.startswith("sk_") and l.split()[0] not in ["overlay_worn_" + w for w in WORN] + ["overlay_wielded_" + w for w in HELD]]
# The tileset lists its glass wall's corner and T-piece the wrong way round
    for w in ("t_wall_glass_h", "t_wall_glass_v", "t_wall_glass_h_alarm", "t_wall_glass_v_alarm"):
        for i, l in enumerate(lines):
            f = l.split()
            if f[0] == w + "@corner" and f[1] == "2130" or f[0] == w + "@t_connection" and f[1] == "2133":
                lines[i] = " ".join([f[0], "2133" if f[1] == "2130" else "2130"] + f[2:])
    at = {l.split()[0]: l.split()[1] for l in lines if len(l.split()) > 1}
    for l in lines:
        f = l.split()
        if len(f) < 3 or not f[1].lstrip("-").isdigit() or f[0] in BASE:
            continue
        k = int(f[1]) if int(f[1]) >= 0 else int(f[2])          # some are all background
        if 0 <= k < BASE_ROWS * per:
            BASE[f[0]] = old.crop((k % per * T, k // per * T, k % per * T + T, k // per * T + T))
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
    k = BASE_ROWS * per + len(SPRITES) + len(CUTS)
    for f in JOINED:
        for p, im in f().items():
            new.paste(im, (k % per * T, k // per * T))
            lines += ["sk_%s %d -1 0" % (f.__name__, k)] * (p == "center") + ["sk_%s@%s %d -1 1" % (f.__name__, p, k)]
            k += 1
    for w, as_ in WORN.items():
        lines.append("overlay_worn_%s %s -1 0" % (w, at["overlay_worn_" + as_]))
    for w, as_ in HELD.items():
        lines.append("overlay_wielded_%s %s -1 0" % (w, at["overlay_wielded_" + as_]))
    new.save(png)
    open(idx, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print(len(SPRITES), "sprites added")


if __name__ == "__main__":
    main()
