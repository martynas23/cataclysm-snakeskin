#include "drawn.h"
#include "catacurse.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#ifndef __EMSCRIPTEN__
#include <chrono>
#include <mutex>
#include <thread>
#endif

namespace {

typedef std::map<std::string, Drawn_picture> Pictures;

const char* SITE = "https://629fm.com/api/snakeskin/tiles.bin";
const char* CACHE = "tiles.cache";        // the etag on a line of its own, then the file as it came
const int EVERY_SECONDS = 60;

Pictures PICTURES;                        // the ones that aren't cells
std::vector<int> PATCHED;                 // the cells that are drawn over

// The file the site makes (snakeskinTilePack.js there): "SKTILES1", how many, then for each its
// name, size, colours and pixels; last an FNV-1a of it all.  False: not one of ours, or cut short
struct Reader
{
  const std::string &s;
  size_t at;
  bool ok;
  Reader(const std::string &str) : s(str), at(0), ok(true) { }
  bool have(size_t n) { return ok = ok && n <= s.size() - at; }
  unsigned int num(int bytes)
  {
    unsigned int v = 0;
    if (!have(bytes)) return 0;
    for (int i = 0; i < bytes; i++) v |= (unsigned int)(unsigned char)s[at++] << (8 * i);
    return v;
  }
  std::string text(size_t n)
  {
    if (!have(n)) return "";
    at += n;
    return s.substr(at - n, n);
  }
  unsigned int colour()
  {
    unsigned int v = num(4);                                      // R G B A
    return (v & 0xFF00FF00) | ((v & 255) << 16) | ((v >> 16) & 255);
  }
};

bool read_pack(const std::string &pack, Pictures &out)
{
  if (pack.size() < 16) return false;
  unsigned int sum = 0x811C9DC5;
  for (size_t i = 0; i + 4 < pack.size(); i++) sum = (sum ^ (unsigned char)pack[i]) * 0x01000193;
  Reader r(pack);
  if (r.text(8) != "SKTILES1") return false;
  for (unsigned int left = r.num(4); left > 0 && r.ok; left--) {
    std::string name = r.text(r.num(1));
    Drawn_picture p;
    p.w = r.num(2);
    p.h = r.num(2);
    unsigned int colours = r.num(2);
    if (p.w < 1 || p.h < 1 || p.w > 200 || p.h > 200 || colours > 256) return false;
    std::vector<unsigned int> palette(colours);
    for (unsigned int i = 0; i < colours; i++) palette[i] = r.colour();
    if (!r.have((size_t)p.w * p.h * (colours ? 1 : 4))) return false;
    p.px.resize(p.w * p.h);
    for (size_t i = 0; i < p.px.size(); i++) {
      if (!colours) { p.px[i] = r.colour(); continue; }
      unsigned int k = r.num(1);
      if (k >= colours) return false;
      p.px[i] = palette[k];
    }
    out[name] = p;
  }
  return r.num(4) == sum && r.ok && r.at == pack.size();
}

void draw_over(const std::string &id, const Drawn_picture &p, int from)
{
  int cell = tile_cell(id);
  if (cell < 0) return;                   // drawn for a tile this build doesn't have
  tiles_patch(cell, &p.px[from * p.w]);
  PATCHED.push_back(cell);
}

void use_pictures(const Pictures &all)
{
  for (size_t i = 0; i < PATCHED.size(); i++) tiles_patch(PATCHED[i], NULL);
  PATCHED.clear();
  PICTURES.clear();
  for (Pictures::const_iterator it = all.begin(); it != all.end(); ++it) {
    const std::string &id = it->first;
    const Drawn_picture &p = it->second;
    if (id.compare(0, 2, "x_") == 0) {
      PICTURES[id] = p;
    } else if (p.w == 24 && p.h == 24) {
      draw_over(id, p, 0);
    } else if (p.w == 24 && p.h == 48) {                // a big tree: its top is a cell of its own
      size_t season = id.find("_season_");
      std::string top = season == std::string::npos ? id + "_top" : id.substr(0, season) + "_top" + id.substr(season);
      draw_over(top, p, 0);
      draw_over(id, p, 24);
    }
  }
  tiles_changed();
}

void keep(const std::string &etag, const std::string &pack)
{
  std::ofstream out(CACHE, std::ios::binary);
  out << etag << "\n" << pack;
}

// Scripted runs leave the web alone, unless they're told where to look
std::string where()
{
  const char* other = getenv("SNAKESKIN_TILES_URL");
  return other ? other : SCRIPT_MODE ? "" : SITE;
}

#ifndef __EMSCRIPTEN__
// Never destroyed, so the thread can't outlive it when the game closes
struct Post
{
  std::mutex lock;
  Pictures came;
  bool news;
  Post() : news(false) { }
};

Post &post()
{
  static Post* p = new Post;
  return *p;
}

void ask(const std::string &url, std::string &etag)
{
  std::string tag = etag, body;
  if (web_get(url, tag, body) != 200) return;
  Pictures all;
  if (!read_pack(body, all)) return;
  etag = tag;
  if (!SCRIPT_MODE) keep(tag, body);
  std::lock_guard<std::mutex> hold(post().lock);
  post().came.swap(all);
  post().news = true;
}
#endif

} // namespace

const Drawn_picture* drawn_picture(const std::string &key)
{
  Pictures::iterator it = PICTURES.find(key);
  return it == PICTURES.end() ? NULL : &it->second;
}

void drawn_update()
{
#ifndef __EMSCRIPTEN__
  std::lock_guard<std::mutex> hold(post().lock);
  if (!post().news) return;
  use_pictures(post().came);
  post().came.clear();
  post().news = false;
#endif
}

void drawn_start()
{
#ifndef __EMSCRIPTEN__
  std::string url = where(), etag;
  if (url.empty()) return;
  if (SCRIPT_MODE) {
    ask(url, etag);
    drawn_update();
    return;
  }
  std::ifstream in(CACHE, std::ios::binary);
  if (std::getline(in, etag)) {
    std::stringstream pack;
    pack << in.rdbuf();
    Pictures all;
    if (read_pack(pack.str(), all)) use_pictures(all);
    else etag.clear();
  }
  std::thread([url, etag]() mutable {
    while (true) {
      ask(url, etag);
      std::this_thread::sleep_for(std::chrono::seconds(EVERY_SECONDS));
    }
  }).detach();
#endif
}
