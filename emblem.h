#ifndef _EMBLEM_H_
#define _EMBLEM_H_

#include <string>

/* Snakeskin: every faction's emblem - a round pixel-art medallion with a
 * silver rim, a field in the faction's colour and a motif suited to its kind
 * (fish and wheat for settlers, blades and stars for soldiers, a skull for
 * raiders...).  It's worked out from the faction itself, so nothing is
 * saved, and no two factions in a world share a motif while there are motifs
 * to go round.  See emblem.cpp.
 */

class History;

// Draw faction `id`'s emblem into the pixel buffer with its top-left corner
// at pixel (px, py), `size` pixels across (rounded down to a multiple of 31).
// Call after the text windows are refreshed, before input().
void draw_faction_emblem(History &h, int id, int px, int py, int size);

// "a white fish on blue", for text
std::string emblem_description(History &h, int id);

// Test runs ({emblems}): copies of every motif, k = pixels per grid square
void draw_emblem_gallery(int px, int py, int k, int copies);

#endif
