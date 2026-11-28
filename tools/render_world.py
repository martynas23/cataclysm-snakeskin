"""Render a `snakeskin.exe --dump-world` dump to a PNG.

Usage: python tools/render_world.py [worlddump_color.txt] [out.png] [cell_px]
                                    [worlddump_political.txt]
Each world tile is drawn as its ASCII glyph in its game colours.  Settlement
markers (*) get a solid box so they show at small sizes.  If a political file is
given, islands are tinted by the faction that holds them (ruins in gray) and a
legend is added underneath.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

# nc_color order from color.h
PALETTE = [
    (0, 0, 0), (192, 192, 192), (192, 0, 0), (0, 160, 0), (0, 0, 200),
    (0, 160, 160), (180, 0, 180), (150, 90, 20), (96, 96, 96),
    (255, 255, 255), (255, 80, 80), (80, 255, 80), (90, 140, 255),
    (90, 255, 255), (255, 140, 200), (255, 255, 80), (0, 0, 0),
]

LINE = {4194410: "┘", 4194411: "┐", 4194412: "┌", 4194413: "└",
        4194414: "┼", 4194417: "─", 4194424: "│", 4194420: "├",
        4194421: "┤", 4194422: "┴", 4194423: "┬"}

src = sys.argv[1] if len(sys.argv) > 1 else "worlddump_color.txt"
out = sys.argv[2] if len(sys.argv) > 2 else "worlddump.png"
cell = int(sys.argv[3]) if len(sys.argv) > 3 else 8
political = sys.argv[4] if len(sys.argv) > 4 else None

rows = [line.split() for line in open(src) if line.strip()]
h, w = len(rows), len(rows[0])

owner, legend = None, []
if political:
    owner = []
    for line in open(political, encoding="utf-8", errors="replace"):
        line = line.rstrip("\n")
        if line.startswith("legend "):
            _, letter, color, name = line.split(" ", 3)
            legend.append((letter, int(color), name))
        elif line:
            owner.append(line)
colors = {letter: PALETTE[c] for letter, c, _ in legend}

legend_h = (len(legend) + 2) * 18 if political else 0
img = Image.new("RGB", (w * cell, h * cell + legend_h), (0, 0, 0))
draw = ImageDraw.Draw(img)
font = ImageFont.truetype("C:/Windows/Fonts/consolab.ttf", int(cell * 1.15))
small = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 14)


def dim(rgb, f):
    return tuple(int(v * f) for v in rgb)


for y, row in enumerate(rows):
    for x, cellv in enumerate(row):
        sym, fg, bg = (int(v) for v in cellv.split(","))
        x0, y0 = x * cell, y * cell
        box = [x0, y0, x0 + cell - 1, y0 + cell - 1]
        tint = None
        if owner:
            o = owner[y][x]
            if o in colors:
                tint = dim(colors[o], 0.35)
            elif o == "x":
                tint = (45, 45, 45)
        if sym == ord("~") and fg == 4 and bg == 0:   # sea: tint for contrast
            draw.rectangle(box, fill=(0, 10, 40))
        elif tint:
            draw.rectangle(box, fill=tint)
        elif bg not in (0, 16):
            draw.rectangle(box, fill=PALETTE[bg])
        if sym == ord("*"):                           # settlement / ruin marker
            draw.rectangle([x0 - 1, y0 - 1, x0 + cell, y0 + cell], fill=PALETTE[fg])
            draw.text((x0 + cell / 2, y0 + cell / 2), "*", fill=(0, 0, 0),
                      font=font, anchor="mm")
            continue
        ch = LINE.get(sym, chr(sym) if 32 <= sym < 127 else "+")
        draw.text((x0 + cell / 2, y0 + cell / 2), ch, fill=PALETTE[fg],
                  font=font, anchor="mm")

if political:
    ly = h * cell + 8
    for letter, c, name in legend:
        draw.rectangle([8, ly + 2, 20, ly + 14], fill=PALETTE[c])
        draw.text((28, ly), name, fill=(220, 220, 220), font=small)
        ly += 18
    draw.rectangle([8, ly + 2, 20, ly + 14], fill=(45, 45, 45))
    draw.text((28, ly), "ruins", fill=(220, 220, 220), font=small)

img.save(out)
print("saved", out, img.size)
