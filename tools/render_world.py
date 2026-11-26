"""Render worlddump_color.txt (written by `deadwater.exe --dump-world`) to a PNG.

Usage: python tools/render_world.py [worlddump_color.txt] [out.png] [cell_px]
Each world tile is drawn as its ASCII glyph in its game colours.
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

src = sys.argv[1] if len(sys.argv) > 1 else "worlddump_color.txt"
out = sys.argv[2] if len(sys.argv) > 2 else "worlddump.png"
cell = int(sys.argv[3]) if len(sys.argv) > 3 else 8

rows = [line.split() for line in open(src) if line.strip()]
h, w = len(rows), len(rows[0])
img = Image.new("RGB", (w * cell, h * cell), (0, 0, 0))
draw = ImageDraw.Draw(img)
font = ImageFont.truetype("C:/Windows/Fonts/consolab.ttf", int(cell * 1.15))

LINE = {4194410: "┘", 4194411: "┐", 4194412: "┌", 4194413: "└",
        4194414: "┼", 4194417: "─", 4194424: "│", 4194420: "├",
        4194421: "┤", 4194422: "┴", 4194423: "┬"}

for y, row in enumerate(rows):
    for x, cellv in enumerate(row):
        sym, fg, bg = (int(v) for v in cellv.split(","))
        x0, y0 = x * cell, y * cell
        if sym == ord("~") and fg == 4 and bg == 0:   # sea: tint for contrast
            bg = -1
            draw.rectangle([x0, y0, x0 + cell - 1, y0 + cell - 1], fill=(0, 10, 40))
        if bg not in (0, 16, -1):
            draw.rectangle([x0, y0, x0 + cell - 1, y0 + cell - 1], fill=PALETTE[bg])
        ch = LINE.get(sym, chr(sym) if 32 <= sym < 127 else "+")
        draw.text((x0 + cell / 2, y0 + cell / 2), ch, fill=PALETTE[fg],
                  font=font, anchor="mm")
img.save(out)
print("saved", out, img.size)
