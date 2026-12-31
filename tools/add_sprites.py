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


def pier():                                     # the dock's planks, the width of the square
    return t("t_dock@edge").crop((8, 0, 16, T)).resize((T, T), Image.LANCZOS)


def pier_edge():
    im = Image.new("RGBA", (T, T), (0, 0, 0, 0))
    for x in range(T):
        for y, a in enumerate((235, 150, 60)):
            im.putpixel((x, y), (26, 17, 10, a))
    return im


def pier_post(x, y):                            # seen from straight above: a stump's sawn top, bark round it
    wood = tight(t("t_trunk"))
    wood = dye(wood.crop((4, 1, wood.width - 4, 8)), 0x8A673F, 0.85, 0.85).resize((48, 48), Image.BICUBIC).convert("RGB")
    out, top, all_ = Image.new("RGB", (48, 48), (58, 40, 24)), Image.new("L", (48, 48), 0), Image.new("L", (48, 48), 0)
    ImageDraw.Draw(top).ellipse((7, 7, 39, 39), fill=255)
    ImageDraw.Draw(all_).ellipse((0, 0, 47, 47), fill=255)
    out.paste(wood, (0, 0), top)
    out.putalpha(all_)
    return rim(put((out.convert("RGBa").resize((6, 6), Image.BOX).convert("RGBA"), x + 1, y + 1)))


def pier_post_nw():
    return pier_post(0, 0)


def pier_post_ne():
    return pier_post(16, 0)


def pier_post_se():
    return pier_post(16, 16)


def pier_post_sw():
    return pier_post(0, 16)


SPRITES = [strongbox, seed_tin, logbook, skeleton, rotting_body, canopy, prickly_pear, whetstone,
           iron_ore, fire_drill, poultice, souwester, foot_wraps, rag_hood, soup, drawings,
           machinery, deck_cannon, fruit_pie, straw_hat, castaway,
           gold_ring, diamond, diamond_necklace, showerhead, dumbbell, watering_can, pretzels, chocolate_bar, rake,
           pitchfork, pruning_shears, cooked_rice, crab, raw_fish, cooked_fish, dried_fish, patchwork_cloak,
           bunk, flower_pot, wooden_bucket, ice_pick, fishing_net, plastic_bag, beef_jerky, crisps, loppers, wooden_can,
           boulder, grave, fresh_grave, picket_h, picket_v, pier, pier_edge,
           pier_post_nw, pier_post_ne, pier_post_se, pier_post_sw]
# The tileset's own pictures with the floor or earth painted into them taken out, so
# they stand on whatever they're really on: name -> the ground in it
CUTS = {"t_stairs_up": "t_floor", "t_stairs_down": "t_floor", "t_hole": "t_dirt", "t_pit": "t_dirt",
        "t_pit_shallow": "t_dirt", "t_pit_spiked": "t_dirt", "t_pit_spiked_covered": "t_dirt", "t_dirtmound": "t_dirt"}
# What it looks like in the hand: the same as something like it
HELD = {"sk_loppers": "hoe", "sk_rake": "hoe", "sk_pitchfork": "hoe", "sk_pruning_shears": "hoe", "sk_dumbbell": "hammer", "sk_ice_pick": "knife_combat"}
WORN = {"sk_souwester": "hat_hard", "sk_rag_hood": "bandana", "sk_straw_hat": "straw_hat", "sk_patchwork_cloak": "cloak", "boots_rubber": "boots_bunker"}


def main():
    png, idx = os.path.join(GFX, "tiles.png"), os.path.join(GFX, "tiles.idx")
    old = Image.open(png).convert("RGBA")
    per = old.width // T
    rows = BASE_ROWS + (len(SPRITES) + len(CUTS) + per - 1) // per
    new = Image.new("RGBA", (old.width, rows * T), (0, 0, 0, 0))
    new.paste(old.crop((0, 0, old.width, BASE_ROWS * T)), (0, 0))
    lines = [l for l in open(idx, encoding="utf-8").read().split("\n")
             if l and not l.startswith("sk_") and l.split()[0] not in ["overlay_worn_" + w for w in WORN] + ["overlay_wielded_" + w for w in HELD]]
    at = {l.split()[0]: l.split()[1] for l in lines if len(l.split()) > 1}
    for l in lines:
        f = l.split()
        if len(f) > 1 and f[1].isdigit() and f[0] not in BASE and int(f[1]) < BASE_ROWS * per:
            k = int(f[1])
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
    for w, like in WORN.items():
        lines.append("overlay_worn_%s %s -1 0" % (w, at["overlay_worn_" + like]))
    for w, like in HELD.items():
        lines.append("overlay_wielded_%s %s -1 0" % (w, at["overlay_wielded_" + like]))
    new.save(png)
    open(idx, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print(len(SPRITES), "sprites added")


if __name__ == "__main__":
    main()
