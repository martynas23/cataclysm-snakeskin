#ifndef _LOOKS_H_
#define _LOOKS_H_

// Snakeskin: how you look (looks.cpp).  Saved; append new styles at the end.
enum Look_part { LOOK_HAIR = 0, LOOK_HAIR_COLOR, LOOK_BEARD, LOOK_EYES, LOOK_SKIN, LOOK_MAX };

struct Looks
{
  bool set;                    // false: a voyage from before looks, drawn as it was
  int hair, hair_color, beard, eyes, skin;
  Looks() : set(false), hair(2), hair_color(2), beard(0), eyes(0), skin(1) { }
  int& part(int p);            // a Look_part
  void randomize(bool male);
};

int looks_count(int part);
const char* looks_name(int part, int v);
void draw_look_body(const Looks &l, bool male, int px, int py, int tw, int th, bool clothed);
void draw_look_hair(const Looks &l, bool male, int px, int py, int tw, int th, bool hat);

#endif
