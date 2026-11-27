"""Write cuss/i_hud.cuss: the in-game HUD, laid out for the 55-column panel on
the right of a 120x40 terminal (see data/FONTDATA).

Usage: python tools/make_hud.py

The cuss format: "i_hud </> W H N" then N elements, one per line:
  <type> <name> </> x y w h selectable align valign <type data>
type 1 = drawing (data: count, then "x y symbol fg bg" per glyph),
type 2 = text box (data: text </>), type 5 = number (data: value).
Element names are what game.cpp fills in (update_hud).
"""
import os

W, H = 55, 40
FRAME, LABEL = 9, 1          # colours as the old layout used them
TL, TR, BL, BR, HZ, VT = 4194412, 4194411, 4194413, 4194410, 4194417, 4194424

glyphs = {}


def text(x, y, s, col=LABEL):
    for i, ch in enumerate(s):
        if ch != ' ':
            glyphs[(x + i, y)] = (ord(ch), col)


def box(x0, y0, x1, y1):
    for x in range(x0 + 1, x1):
        glyphs[(x, y0)] = (HZ, FRAME)
        glyphs[(x, y1)] = (HZ, FRAME)
    for y in range(y0 + 1, y1):
        glyphs[(x0, y)] = (VT, FRAME)
        glyphs[(x1, y)] = (VT, FRAME)
    glyphs[(x0, y0)] = (TL, FRAME)
    glyphs[(x1, y0)] = (TR, FRAME)
    glyphs[(x0, y1)] = (BL, FRAME)
    glyphs[(x1, y1)] = (BR, FRAME)


def rule(y):
    for x in range(W):
        glyphs[(x, y)] = (HZ, FRAME)


# Minimap box, top left
box(0, 0, 20, 10)
# Labels
text(22, 8, "Wielding:")
text(0, 11, "Head:")
text(14, 11, "Torso:")
text(29, 11, "Speed:")
text(0, 12, "L.Arm:")
text(14, 12, "R.Arm:")
text(0, 13, "L.Leg:")
text(14, 13, "R.Leg:")
rule(14)
text(0, 15, "In sight", 9)
rule(21)
text(0, 22, "Quests", 9)
rule(26)

elements = []
drawing = ' '.join('%d %d %d %d 0' % (x, y, s, c)
                   for (x, y), (s, c) in sorted(glyphs.items()))
elements.append('1 BG </> 0 0 %d %d 0 0 0 %d %s' % (W, H, len(glyphs), drawing))
elements.append('1 draw_minimap </> 1 1 19 9 0 0 0 0 ')


def tb(name, x, y, w, h, align=0, valign=0):
    elements.append('2 %s </> %d %d %d %d 0 %d %d  </>' % (name, x, y, w, h, align, valign))


tb('text_date', 22, 0, 33, 1)
tb('text_location', 22, 1, 33, 1)
tb('text_status', 22, 2, 33, 6)
tb('text_weapon', 32, 8, 23, 1)
tb('hp_head', 6, 11, 6, 1)
tb('hp_torso', 21, 11, 6, 1)
elements.append('5 num_speed </> 36 11 5 1 0 0 0 0')
tb('hp_l_arm', 7, 12, 6, 1)
tb('hp_r_arm', 21, 12, 6, 1)
tb('hp_l_leg', 7, 13, 6, 1)
tb('hp_r_leg', 21, 13, 6, 1)
tb('text_nearby', 0, 16, 55, 5)
tb('text_quests', 0, 23, 55, 3)
tb('text_messages', 0, 27, 55, 13, 0, 1)   # bottom-aligned: newest last

out = 'i_hud </> %d %d %d ' % (W, H, len(elements)) + '\n'.join(elements) + '\n0 \n'
path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                    'cuss', 'i_hud.cuss')
open(path, 'w', newline='\r\n').write(out)
print('wrote', path, len(elements), 'elements,', len(glyphs), 'glyphs')
