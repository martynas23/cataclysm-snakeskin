# CLAUDE.md - Snakeskin technical handoff

Audience: Claude (Claude Code agent). No human developer works on this code.
This file describes the CURRENT state; `HANDOFF.md` is the older chronological changelog (cp1252,
milestone by milestone) - consult it only for history/rationale.
Last consolidated: 2026-11-28 (HEAD at time of writing: `8feb87e` + this file).

---

## 0. Project identity and standing directives

- Snakeskin (renamed from "Deadwater" on 2026-11-28; the repo folder is still `Deadwater`, the exe is
  `snakeskin.exe`, save tags are `SNAKESKIN_SAVE` / `SNAKESKIN_HISTORY`, old `DEADWATER_HISTORY` world
  files still load): single-player roguelike (sailing, boat-building, zombies, island factions) forked from
  Whales/Cataclysm2 (C++, GPLv3, upstream dead since 2016). Repo:
  `C:\Users\disco\Desktop\Deadwater\snakeskin\Deadwater` (moved there 2026-11-29; the outer
  `Deadwater\.git` is a stale old copy - run git inside `snakeskin\Deadwater`), branch `master`,
  remote `origin` = https://github.com/martynas23/cataclysm-snakeskin (public). Builds on Windows
  (GDI, `Makefile.Windows`, `build.bat`) and Linux (SDL2, `Makefile`; see 1).
- Design target: "OSRS sailing + Feudalism" archipelago sandbox with Dwarf-Fortress-style worldgen/history,
  CDDA-style controls and feel.
- User directives (treat as hard constraints unless the user reverses them):
  - NO autopilot. NO route lines, NO waypoint arrows. Chart marks only the destination point; HUD shows
    straight-line bearing/distance ("Name N lg DIR"). Player steers every tile.
  - Controls should follow modern CDDA conventions (e = examine/interact, E = eat, V = list, etc.).
  - Message log is for in-game events only. UI chatter (zoom level, "press direction") must NOT go to
    the log; prompts are drawn over the map (`Game::ask_direction`).
  - No tutorial asides in game text: no "(sail onto it to haul it in)", "it's on your chart now",
    explanations of mechanics in messages, screens or item descriptions. A bare key hint is OK where the
    user kept one ("Talk to the islanders (c).", "Press H to take the helm.", "board (P)", "K to spend
    it"). Key-help footers on menu screens are fine. When adding text, state the event, nothing more.
  - If an action has exactly one valid adjacent target, act without asking (`Game::pick_adjacent`).
  - Uncharted chart areas are plain black (no hatching). Rumour reveals on the chart are wanted.
  - Factions spread across the whole map; distinct faction types with specialties.
  - Visual fidelity matters: use real tileset sprites where they exist; hand-draw (pixel code) where the
    tileset lacks a good sprite (pier, stone wall, boats are tileset-based with procedural shaping).
- Work style the user expects: implement, build, verify in game with screenshots, commit with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. One folder: work and commit in
  `snakeskin\Deadwater`, and push to GitHub (`git push`) only when the user asks. Keep `HANDOFF.md` changelog appended
  (optional now that this file exists; update THIS file when architecture changes).

---

## 1. Build and run

- Toolchain: WinLibs GCC 16 (C++17 default). Not on PATH by default; prepend:
  `%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin`
- Build (PowerShell, from repo root):
  ```
  Get-Process snakeskin -ErrorAction SilentlyContinue | Stop-Process -Force   # exe is locked while running
  mingw32-make -f Makefile.Windows -j8 CXX=g++ OTHERS=-O2 snakeskin.exe
  # check $LASTEXITCODE: grepping output for 'error' misses 'No rule to make target ... Stop.' (builds nothing)
  ```
  `Makefile.Windows` compiles every `*.cpp` except `cuss_editor.cpp`/`cusstest.cpp` (wildcard; new .cpp
  files are picked up automatically). Filter output with `Select-String "error"`.
- Flags: `--test` / `--debug` (test mode: start aboard at helm, $5000, 15x sea encounters, debug key `D`),
  `--dump-world` (headless: generate a world, write `worlddump.txt`, `worldhistory.txt`,
  `worlddump_political.txt`, `worlddump_color.txt`; prints landmark list and an island-terrain census
  (share of island land per world terrain) at top of worlddump.txt).
- The exe is GUI-subsystem: bash does not wait for it. Use `Start-Process -Wait` in PowerShell when you
  need completion (e.g. `--dump-world`).
- Terminal: 120x40 cells (from `data/FONTDATA`), font 8x16 => 960x640 back buffer.
- Two backends for the curses emulation and back buffer (2026-11-30): shared code is
  `catacurse_common.cpp` (curses windows, DrawWindow, sprite sheets, tiles_*, the scripted-run
  harness); the backend interface is `catacurse_plat.h` (`plat_init` returns the 32-bit back
  buffer, `plat_pump/wait/ticks/sleep/present/sync/text/load_png/save_png/mkdir/flush_keys/
  message`). `catacurse.cpp` = Windows GDI (window, DIB, GDI font, GDI+ PNGs; `CATACURSE_WIN32`,
  the default on Windows). `catacurse_sdl.cpp` = SDL2 (`SNAKESKIN_SDL`): resizable window scaled
  like the GDI one (nearest at whole scales, linear otherwise), keys from SDL_TEXTINPUT plus
  KEYDOWN for Enter/Esc/Tab/Backspace/arrows/keypad-without-NumLock/Ctrl+letter, the font read
  straight from `data/termfont` (a Windows .fon: NE resource table -> FNT v2/v3 bitmaps, the strike
  nearest the cell height; no FreeType), PNGs via SDL_image, `window.cfg` like Windows. Scripted
  runs open no window (headless). `catacurse.h` no longer pulls in windows.h outside the GDI build,
  so it includes the standard headers code used to get from it (cstdarg, cmath, ...).
  FONTDATA has CRLF: the typeface line is now trimmed, so GDI really uses Terminus (before, it got
  "Terminus
" and fell back to a lookalike).
- Linux: `Makefile` (pkg-config sdl2 SDL2_image, `-DSNAKESKIN_SDL -fsigned-char`, objects in
  `objsdl/`, `make run`). Fedora: `sudo dnf install gcc-c++ make SDL2-devel SDL2_image-devel`.
  Not yet built on real Linux. Test the SDL build on Windows: unpack the SDL2 and SDL2_image
  MinGW devel archives (scratchpad), then `mingw32-make -f Makefile.Windows ODIR=objsdl
  TARGET=snakeskin_sdl.exe CXX=g++ "OTHERS=-O2 -fsigned-char -DSNAKESKIN_SDL -I<sdl>/include/SDL2
  -I<img>/include/SDL2" "LDFLAGS=-L<sdl>/lib -L<img>/lib -lSDL2_image -lSDL2 -mwindows"
  snakeskin_sdl.exe`, copy SDL2.dll and SDL2_image.dll beside it (`*.dll` is gitignored), and
  `tools
un.ps1 -Exe snakeskin_sdl.exe ...`; `$env:SDL_VIDEODRIVER='offscreen'` with `-Show`
  exercises the window path without a visible window.
- The window is resizable and maximisable (2026-11-30): `blit_to_window` (catacurse.cpp) scales the
  960x640 back buffer to the client area, aspect kept, black bars; whole-number scales use
  COLORONCOLOR (crisp), others HALFTONE. WM_PAINT and `present_screen` go through it. The size and
  maximised state are kept in `window.cfg` (cwd, gitignored; not written in script mode). Minimum
  is half size. Screenshots (`{shot}`) still read the unscaled back buffer.

---

## 2. Test harness (how to verify things)

- PRIMARY: `tools/run.ps1` - scripted runs with NO visible window (the user dislikes windows popping
  up). Keys go straight into the game's input queue, nothing sleeps, worldgen runs flat out; a whole new
  game takes ~5 s. Examples:
  ```
  tools\run.ps1 -New -Seed 1 -Keys 'ZZ{shot:harbor}{map:map}'      # new game, default character
  tools\run.ps1 -Test -New -Seed 3 -Keys 'Pm{shot:market}'           # test mode (aboard, $5000)
  tools\run.ps1 -Load Monopen -Keys 'P{text:port}' -Out testout\port  # start inside a save
  tools\run.ps1 -Build ...                                            # rebuild first
  ```
  Key syntax (`script_add_keys`, catacurse.cpp): chars; `~` Enter; `{esc} {tab} {bs} {enter} {up}
  {down} {left} {right} {lb} {tilde}`; `{shot:x}` -> `<out>/x.png` (back buffer, exact pixels);
  `{text:x}` -> text grid of the screen; `{map:x}` -> the whole loaded 325x325 local map as glyphs
  (`@` you, `B` hull, sight ignored; testmode.cpp); `{turn:label}` -> log note with turn, action
  points, position and the terrain underfoot (time step costs with it); `{note:..}`; `{N}` ignored.
  log.txt also lists every monster within 30 tiles (name, position, asleep/posted/hostile), and a
  `climate:` line (weather, air, base, local mean, body heat and wetness per part) plus worn items.
  Spawning items with `D i` inside a settlement counts as theft (they get taken back) - test elsewhere.
  `{hull:n}` knocks your boat's hull to n (0 sinks her); `{toship:x}` puts you in the water west
  of an empty ship (`{toship:any}`: any ship) so `l` climbs/swims into her. Commands need the
  `{name:arg}` form. Debug `D l 7` = an empty (derelict) fishing boat.
  `{season:x}` runs a world turn now (live history, 6.19); `{fall:name}` overruns the living
  settlement whose name starts so and applies it like a world turn (map, people, voided work);
  `{pop:name=n}` sets a settlement's population (village grows/shrinks); `{kill:x}` the nearest
  of the people on land dies, not by you (`{kill:any}` includes ship crew); `{goto:x,y}` /
  `{goto:grave|fresh}` steps you ashore onto a tile / beside the nearest grave; `{dig:grave|fresh}`
  digs the adjacent one (no popup); `{age:days}` backdates every fresh grave's burial.
  Screenshots: `{seeall:1}` ignores sight, `{zoom:px}` tile size, `{view:x,y}` or
  `{view:wx,wy,dx,dy}` (world tile middle + offset) centres the view, `{view:off}`; stitch shots
  at zoom 8 with offsets +-32/+-40 for a whole settlement. log.txt `burials:` line and a
  `settlement` line per living one (founded, pop, kind, world tile).
  Local coordinates depend on the map origin (a reload re-centres it) - find things by command
  or map dump, not by remembered coordinates.
  log.txt's `history:` line: season index, settlements alive, stale tiles, then every event
  since play began.
  `perf:` line: average and worst milliseconds per turn phase (draw, hud, tiles, monsters, fields,
  ships, climate, map shift...; `Perf_timer` in game.cpp). `{wxstats:hours}` runs the weather roller
  forward (clock restored) and logs how often each weather came up per season.
- If the user's game is running, snakeskin.exe is locked: never kill it (it may be their session).
  Build `mingw32-make -f Makefile.Windows -j8 CXX=g++ OTHERS=-O2 TARGET=snakeskin_dev.exe
  snakeskin_dev.exe` and run tests with `tools\run.ps1 -Exe snakeskin_dev.exe ...`. The run ends when keys run
  out: `<out>/final.png`, `final.txt`, `log.txt` (world, turn, position, HP, cash, boat, quests,
  contracts, every message, every popup/query text, debugmsgs). Default out dir `testout/run`
  (gitignored). Exe flags behind it: `--keys --script <file> --load <world> --new --seed <n> --out
  <dir> --show`.
- Script mode rules: reads with a timeout (animations, worldgen "hurry") return ERR without using keys;
  only blocking reads take keys. `debugmsg` logs instead of waiting. A death in a scripted run does NOT
  delete the save, and nothing is saved unless the keys do `S y` - fixture saves stay reusable.
  `--seed` makes worldgen deterministic, but the world name avoids existing save/sector folders.
  Pass keys with spaces only through run.ps1 (raw `Start-Process -ArgumentList` splits them).
- `tools/drive.ps1 -Launch [-GameArgs "--test"] -Keys "<keys>" -Gap <ms> -Wait <s> -Out <png>`
  launches the game, types keys, screenshots the window. Without `-Launch` it types into the running
  instance. Key syntax: literal chars; `{N}` = wait N seconds; `~` = Enter; ESC via `[char]27` in PS.
  Use single quotes or escaping for `$` in PowerShell.
- New game from title (default character, named Test): `n{3} {4}~{1}llll>> >Test>y{6}`
  (`{3}` wait for worldgen screen, space = hurry history, Enter = accept world, char creation keys).
- Every new game rolls a new random world. For multi-step play, save and reload a fixed save:
  title `l` opens load menu (letters a.., alphabetical by world name). Loading takes ~6-10 s; send keys
  only after `{10}`. After a load the player is AT THE HELM with throttle 0 (so `H` lets go). Save is
  `S` then `y` (save and quit); give it `{8}` before killing the process - sector files are large and a
  premature kill can leave a save that fails to load ("damaged (game): expected GAME, read ...").
  Close any open screen (ESC) before sending `S`, or the keys go to that screen.
- Scratch helper used last session: a `play.ps1` that loads slot X, plays keys, screenshots, ESC ESC,
  saves. Recreate in the scratchpad when needed. Running many launches visibly opens/closes the game
  window on the user's machine - the user dislikes this; batch steps and prefer headless checks
  (`--dump-world`, Python renders) where possible.
- Debug keys (test mode, prefix `D`): `i` create item (type partial name, Enter; aboard it goes into
  your pack), `m` spawn monster
  (then pick tile with cursor), `M` build mapgen layout on current submap, `x` +100 XP,
  `c` chart the whole sea + know every harbor, `?` map info, `b` place bonus, `l` a ship 2-4 tiles off
  (0 fishing, 1 trader, 2 patrol, 3 nomad, 4 bandit; 9 = merchant lugger), `s` finish the current storyline chapter (pays it; chapter 5 runs the finale),
  `g` go to (`story`, `home`, `sea` = calm open water, `storm`, a harbor name prefix, or `x,y`; shifts
  the map like sailing, boat comes along if aboard), `t` skip N hours (480 = a season; also rerolls
  the weather), `w` set the weather 0-7 (clear cloudy fog drizzle rain thunder snow blizzard; snow
  only where the air is at or below freezing).
- Playing through by script (what worked): a scratch `play.ps1` that loads a save, plays keys, saves
  (`{esc}{esc}{esc}Sy`). Hunting from the deck: `.....v~{esc}` repeated (with nothing in sight Enter does
  nothing and the aim cursor stays open - the Esc closes it). Going ashore: `H`, a direction, `y`.
  Talking: `c~dy{esc}{esc}cdy{esc}{esc}` covers both the cursor case and the direct-talk case. A
  creature list from `{map:..}`: `Z` hostile, `p` other. log.txt shows creatures on the map, pending
  spawns, and world zombie spawn totals.
- New game in scripts: title `n`, worldgen `~` (opens the start picker), picker `~` (cursor starts on
  the island-0 settlement, NOT the top: send `k` x60 first for absolute positions), role screen `~`.
  `--new` does `n~~~` with the name Test. Test mode (`--test`) generates the same world for a seed as
  normal mode. The `home` line in log.txt names the start settlement, faction kind and story chapter.
- `c` (talk) goes straight to the menu when the nearest islander is off-screen (e.g. aboard at the
  helm), else opens a cursor (then Enter). Script accordingly.
- Headless world inspection: `--dump-world`, then `python tools/render_world.py worlddump_color.txt out.png 3`
  or a land/sea mask from the `== altitude` layer of `worlddump.txt` ('~' = sea).
- `tools/tile_audit.py out.png` renders every terrain/furniture/monster/field/item with its tile.
- Screenshots: crop with PIL in the scratchpad; Read the PNG to view.

---

## 3. Editing conventions and pitfalls

- Large edits: write a Python script in the scratchpad that does exact `str.replace` with `assert a in s`
  guards, run it via PowerShell. Use raw strings (`r'''...'''`) or the Edit tool when C++ contains `\n`
  escapes (non-raw Python turns `\\n` into a real newline otherwise). After a failed partial patch,
  check which replacements already applied before re-running.
- `HANDOFF.md` is cp1252: read/write with `encoding='cp1252'`; the Edit tool refuses it.
- Windows headers define `near` and `far` macros: never use them as identifiers.
- C++17: `std::random_shuffle` is removed - use a manual Fisher-Yates with `rng()`.
- Many helpers live in file-local anonymous namespaces (e.g. `count_items`/`take_items` in quests.cpp,
  `list_menu` in worldgen_ui.cpp). Expose wrappers (`quest_item_count`) instead of extern-declaring them.
- `History` has a `private:` section after line ~152 of history.h - public API goes above it.
- Curses text (`DrawWindow`, catacurse.cpp) goes out in runs of one colour (one ExtTextOut with
  exact cell spacing), spaces and empty cells skipped; a run must break on any non-printing cell.
  `getch` no longer sleeps 25 ms after a blocking read (that was input lag); polling reads sleep 10.
  Measured frame: ~9.5 ms (tiles view ~8, HUD ~1.3; game logic < 1 ms a turn).
- Pixel drawing after curses output: call `tiles_sync()` (GdiFlush) before writing pixels;
  `tiles_text()` flushes after GDI text. Draw pixels AFTER the curses `Window::refresh()` of the same
  area, then `present_screen()` (or let the next `getch` blit).
- Mapgen (`data/mapgen/*.map`): one `item_group` per map character; a duplicate raises a blocking debugmsg.
- `Window(0,0,80,25)` legacy screens: prefer `extern int TERM_COLS, TERM_ROWS; Window w(0,0,TERM_COLS,TERM_ROWS)`.
- `Faction_type` enum: only APPEND before `FACTION_MAX` (values are saved). Same for `Quest_type`.
- Outfitter stock per faction must stay <= 26 (keys a-z); check when adding `WARES` entries.

---

## 4. Coordinates and core loop

- World map: `WORLDMAP_SIZE` 255x255 world tiles ("leagues"); must be a multiple of `SECTOR_SIZE` 15.
- Local map: submaps of `SUBMAP_SIZE` 25x25 tiles; `Map` holds `MAP_SIZE` 13x13 submaps around the player,
  shifting as you move. One world tile == one submap.
- Absolute tile coords = world tile * 25 + offset. `Game::to_absolute(local)` / `to_local(abs)` use
  `map->posx/posy`. `Game::player_world_tile()` = boat.pos/25 when aboard else player abs/25.
  `Boat::pos` is ABSOLUTE (survives map shifts).
- Sector cache: `save/<world>/map.X.Y` (and `saves/<world>.sectors/` for saves).
- Main loop (game.cpp): player acts -> `boat_tick()` (boat moves |throttle| tiles) -> monsters -> per-turn
  checks (`check_contracts()` -> `track_goals()`, `check_quests()`, harbor arrival) -> `draw_all()`
  (`update_hud()` then tiles view or ASCII).

---

## 5. File map

| File | Role |
|---|---|
| `game.cpp/.h` | Game class: main loop, input dispatch (`handle_action`), HUD (`update_hud`), player_move, look/talk cursor (`look_around`), `ask_direction`, `pick_adjacent`, `interact_adjacent`, `list_around` (V), property crime, debug commands, starting state |
| `helm.cpp` | Deck slots, helm, throttle, steering cursor (`steer_hx/hy`), `drive_input`, `boat_tick`, `walk_deck`, `board_boat`, `clear_islanders_ahead`, `gun_tile` |
| `boat_shape.cpp` | Hull footprint (`boat_offsets`, `boat_beam`), `footprint_ok`, `boat_occupies`, `hull_distance`, `berth_near` (prefers `berth_roomy`), `relocate_boat` |
| `shipyard.cpp` | `BOAT_CLASSES`, `Boat::recompute`, shipyard menu, boat guns (`fire_boat_guns`, `aim_boat_gun`) |
| `workshop.cpp` | Crafting `&`, construction `*`, boat editor `B`, `PART_DEFS`, timed work, sleep `$`, wait, paint, `chop_tree` |
| `sea.cpp` | Sea encounters (`sea_tick`), drowned/raiders/patrols, castaways, bottles, flotsam, minimap ASCII fallback, nav target/heading, rough water + seaworthiness |
| `port.cpp` | Harbor menu `P` (job board, deliver, sell, market/outfitter/shipyard/charts/clinic), contracts `J`, standing, chart reveal (`reveal_chart`, `reveal_island`), chart shop (`buy_charts`, `buy_island_chart`), `clinic`, `check_contracts` |
| `port_gen.cpp` | Local harbor layouts (`randomize_port`), piers that run into the neighbouring sea submap (`pier_plan` hashed from the harbor's world tile + side; `extend_piers` builds the sea part; `SUBMAP_GEN_MAP/POS` globals set in `Submap::generate`), walled settlements (`wall_settlement`), guard posts |
| `port_gen.cpp` (villages) | `Submap::randomize_village`: every village block laid out by hand in its faction's style (see 6.21) |
| `starts.cpp/.h` | Start picker rules: `start_difficulty` (kind base + location reasons), `start_blurb`, roles table (`start_roles`, 3 per kind: stats/skills/kit/cash), `Player::apply_role`, `Game::faction_start` (money, standing, boats, known harbors), `START_CHOICE` |
| `bandits.cpp` | `gang_friendly_at`, merchant luggers (`spawn_merchant`, `merchant_tick`, `rob_merchant`, `merchant_sunk`), `demand_tribute` |
| `burial.cpp` | Churchyard burials (`burials_tick`, `burial_turn`, `burial_plot`), headstones and grave robbing (`grave_interact`, `finish_dig_grave`) |
| `live_world.cpp` | History in play: `season_tick`, `world_turn`, `world_changed` (map, people, voided work) |
| `story.cpp` | Faction storylines: targets, `make_story_quest` (5 chapters x 7 kinds), `story_offer`, `track_story` (QUEST_REACH), `story_chapter_done`, `story_finale` |
| `testmode.cpp` | Scripted-run report (`Game::script_report` -> log.txt) and `{map:..}` dump (`Game::script_command`) |
| `ships.cpp` | Ships about their business: vessels with crew on deck - `ships_tick` (spawn, sail, carry crew, board, despawn), `spawn_ship`, `ship_tiles`/`ship_covering`/`ship_at`, `ship_hostile`/`crew_enemy`/`faction_of`, `ship_provoked`, `ship_talk`, `ship_interact` (strip), `ship_hull_hit`/`ship_sink` |
| `climate.cpp` | Weather (`weather_tick`, `weather_now`), air temperature, body heat/wetness per part (`body_tick`), cold/heat damage, HUD line (`climate_hud`) |
| `plants.cpp` | Wild fruit: `fruit_season`, `is_tree_name` (everything `e`/construction can fell), `harvest_plant`, `plant_picked` |
| `market.cpp` | Commodity market, `price_factor` (per faction type), outfitter `WARES` + `ware_price` specialties, `item_value` |
| `cargo.cpp` | Cargo crates mirrored as inventory items |
| `quests.cpp` | Islander quests (`make_quest`, `make_first_boat_quest`), talk menu (`talk_to_islander`), `quest_event`, `check_quests` (retrieval item placement), `count_items`/`take_items` (charges + container contents) |
| `islanders.cpp` | People hostility (`Monster::is_enemy`), `faction_at`, `meet_islander`, grudges + `grudge_text`, `provoke_islanders`, rumours (`islander_rumour`) |
| `history.cpp/.h` | DF-style history sim: factions, settlements, islands, figures, events, wars, raids, colonies, nomad moves, bandits; `pick_island`, `found_settlement`, `settlement_near`, `resettled`, `link_islands`, `island_threat`, save/load |
| `worldmap.cpp/.h` | Worldmap: terrain grid, sea chart UI (`get_point`), chart state hooks (`chart_known`, `chart_harbors`, `charted`), roughness, save/load incl. overrides/footprints/landmarks |
| `worldmap_generate.cpp` | Worldgen pipeline (section 6.1), `separate_mainland`, `compute_danger`, `place_people`, `island_threats`, `advance_history` |
| `landmarks.cpp` | Abandoned places: kinds table, `place_landmarks`, `landmark_monsters`, `landmark_at`, `landmark_name`, `landmark_danger_word` |
| `worldgen_ui.cpp/.h` | Worldgen screen (pixel map + live history), legends browser, political map, rename screen |
| `navdraw.cpp/.h` | Pixel nav rendering: `world_pixel()`, `Pix` primitives, `draw_chart_pixels()` |
| `navgame.cpp` | `draw_pixel_minimap()`, `reveal_island()` |
| `tiles.cpp` | Tileset loading (`tiles.idx`), alias lookup (`data/tiles_map.txt`), multitile joining, tiles view (`draw_tiles_view`), `draw_vessel`, `draw_pier_tile`, `draw_stone_wall_tile`, paper dolls / NPC looks, zoom, boat gallery |
| `catacurse.cpp/.h` | Windows GDI curses emulation; 32-bit DIB back buffer; `tiles_blit`, `tiles_style` (tint/taper), `tiles_fill`, `tiles_text`, `tiles_sync`, `present_screen` |
| `savegame.cpp` | Save/load (section 8) |
| `player.cpp` | Player, inventory UI (`inventory_ui`, full-window rewrite), skills UI |
| `monster.cpp` | Monster, death + loot tables (`Monster::drop_loot`) |
| `entity.cpp` | Entity base: senses (`can_sense` uses player sight range), XP, attacks |
| `keybind.cpp/.h` | Action enums + names (must add both enum and name string for new actions) |
| `main.cpp` | Entry, CLI flags, `dump_world()` |
| `data/*.dat` | items, monsters, monster_genera, terrain, furniture, recipes, constructions, item_groups, biomes, world_terrain, professions; `keybindings.txt`; `tiles_map.txt`; `mapgen/*.map` |
| `gfx/ChestHole/` | Tileset (CDDA 0.C ChestHole): `tiles.png` (16 sprites/row, 24px), `tile_config.json`, generated `tiles.idx` |
| `cuss/*.cuss` | Legacy UI layouts (HUD generated by `tools/make_hud.py`) |
| `tools/` | `run.ps1` (scripted hidden runs), `drive.ps1`, `render_world.py`, `tile_audit.py`, `convert_tileset.py`, `make_hud.py` |

---

## 6. Systems reference

### 6.1 Worldgen pipeline (`Worldmap::generate`)
1. `generate_landforms` (fbm noise + ridges; mainland band on one random edge; sea level = 80th percentile
   of open-sea elevation; region noise weight 0.08; home island bump near centre; stores `COASTLINE[along]`).
2. `separate_mainland`: mainland = land within `COASTLINE+0.5` reached from the edge; other land within 4
   tiles of mainland sinks (channel); islands opened with radius-2 disc (removes spits/necks < 5 wide;
   islets that vanish entirely and are <= 16 tiles are kept).
3. `find_islands` (reroll up to 20x until home island is 40-300 tiles and not mainland). Ids: 0 home,
   1 mainland, rest by size.
4. climate, hydrology, biomes (`assign_biomes`, section 6.14), `place_cities` (mainland), bonuses.
5. `compute_danger`: mainland 100, home 3; else `ring=(d+24)/144 + 0.10*noise` from home centre,
   `danger = 8 + 82*max(0.8*ring^1.3, m^1.5)` where m = proximity to mainland. => calm <~55 tiles,
   heavy seas to ~100, storm belt beyond / near mainland.
6. `history.simulate` -> `apply_history` (harbors, village/camp/ruin footprints) -> `place_monsters` ->
   `place_people` -> `place_landmarks` -> `island_threats` -> `compute_roughness`.
- `advance_history(years)` (worldgen `a`) re-runs danger/apply/monsters/people/threats/`landmark_monsters`.
- Roughness: 0/1/2 from danger (>=38 heavy, >=62 storm) plus storm within 4 tiles of non-mainland edges.
  Seaworthiness = boat class (0..3) + plating; heavy needs 2, storm needs 4 (`rough_water_tick`).

### 6.2 History (`history.cpp`)
- Fall year = STARTING_YEAR - 45..70. 9-13 flotillas at the Fall: #0 settlers (takes home island 0),
  #1-2 (sometimes #3) bandits, rest `random_civil_type()` (settlers 28, military 18, faith 15, traders 15,
  nomads 13, medics 11 %). Each lands from a random point (spread).
- Yearly: growth/famine, storms, walls, overrun by the dead (`p = 0.0015 + 0.05*d^2*(1-defense)`),
  wars/raids, colonies (civil at pop>=200, bandits at 100 1-in-3), nomad relocation (1-in-9/yr, up to 80
  lg), late flotillas (years 3-35, 1-in-6), bandit respawn when < 2 gangs.
- `pick_island(f, from, range, reclaim)`: civil weight `capacity*10/(d/3+12) * (220-danger)/220`;
  nomads prefer small islands; bandits prefer small, >= 14 lg from home, far from other lairs;
  all non-bandits multiplied by `(nearest living settlement + 4)/16` (spread). Islands >= 110 tiles
  (not home) can take a second settlement of another faction (weight x0.4).
- `finish()`: tops bandit lairs up to clamp(settleable islands/12, 4, 8).
- Figures age: sitting leaders of landed factions die in `faction_affairs` (announced); everyone
  else in `age_figures` (yearly, 1% + (age-45)^2/4 per mille, certain at 95; a dead leader of a
  landless/unlanded faction is replaced at once - arrivals read `figures[fac.leader]`).
  `settle_ages` on load retires anyone over 100 (old worlds had 700-year-old warlords).
- Big islands: `Hist_island::settlement` + `second`. `settlement_near(island, p)` picks the nearer;
  `resettled(s)` = a living settlement within 3 tiles of ruin s. `second` is not saved; `link_islands()`
  rebuilds it on load.
- `island_threat(id)`: 0 quiet / 1 troubled / 2 half overrun (hash + danger; faith -25, military -15).

### 6.3 Factions (types and specialties)
| Type | Specialty |
|---|---|
| settlers | food 70% at outfitter; sell Ruger 10/22 + .22; fetch quests |
| military | guns/ammo 80%; island threat -15; extra bounty quests; defense +15 |
| faith | island threat -25 (burn the dead) |
| traders | outfitter 90%, cargo pay +25%, cheaper charts, "every harbor" chart |
| bandits | lairs; outfitter +20%; black-market shipyard |
| nomads | relocate over history; chart shop `r` sea-roads (harbors + landmarks within 70 lg, $110); repair $2/pt; rope/tarp/bottles/planks/nails 60% |
| medics | port `h` clinic: full heal $2/missing HP ($1 if trusted); medical 60% |
- Names/titles per type in `faction_name()` / `title_for()`; NPC guard looks per type in tiles.cpp.

### 6.4 Landmarks (abandoned places, `landmarks.cpp`)
- 10-20 per world on WILD/RUINS islands (not home/mainland); up to 3 quiet ones reserved in calm waters
  (islands >= 8 tiles there, else >= 15). Difficulty from island danger: <30 quiet, <60 dangerous, else deadly.
- Kinds (world-terrain building tiles, first = main building):
  quiet: fishing hamlet, hunting cabins, lonely farm; dangerous: ranger outpost, graveyard chapel,
  roadside stop; deadly: dead town, gun street, drowned museum. Loot comes from each building's mapgen.
- Zombie population per landmark tile: 1-3 / 4-8 / 9-15 (`landmark_monsters`).
- Shown on chart/minimap (diamond green/amber/red + name) when `charted(pos)`. Rumours may name one
  (charts it only if that line is the one spoken).
- Rumours (`islander_rumour`): "tips" are news you don't have - nearest UNKNOWN bandit nest (<= 70 lg),
  a random unknown non-bandit harbor (3-50 lg), an uncharted ruin (< 60 lg), an uncharted landmark
  (<= 50 lg). Each tip is weighted x2 against small talk; only the spoken tip is applied (know_harbor
  if a harbor + `reveal_chart(spot, 1, true)`).

### 6.5 Settlements, people, property
- Footprints: villages (1 + pop/150 tiles, <= 9), bandit camps (2), ruins (3, only if not resettled).
  `Worldmap::footprint` maps world tile -> settlement; `footprint_settlement(x,y)` is the public accessor.
- Islanders shown scale with population (`Worldmap::people_total`: pop/18, 4..60; lairs pop/15,
  4..30), split over the harbor + village tiles (`settlement_tiles`, `people_target`) - plus gate
  guards (posts) and ship crews. `Game::settle_people(sets)` (live_world.cpp) keeps them in step
  after a season (every settlement whose total moved) and in `world_changed`: per tile, those
  about + the tile's pending spawn vs the target; short -> a spawn is added (they turn up when
  the area next loads); over -> pending cut, then spare ones out of your 13x13 map removed
  quietly. Measured (seed 3): Coldpoint 131 people -> 13 on the map, Windcove 762 -> 59; set to
  200 / 1300 while away -> 22 / 80. Saves from before keep the old 2-4 per tile until changed.
- Guards scale with the town (`Game::guard_for`, islanders.cpp; gate posts and every spawned
  `guard` in Map::spawn_monsters): pop < 150 mostly `militiaman` (3d6+50 HP, shotgun range 9,
  pierce 12; drops Remington 870 / double-barrel, 00 shot), < 450 `guard`, < 800 55/45
  guard/`veteran guard`, bigger 75% veterans (5d6+95 HP, armour 10/14/12, battle rifle range
  20 pierce 26; drops FN FAL / Mini-14, ballistic vest 25%, helmet 18%). Military factions count
  pop x1.5. Looks: militia carry shotguns/.22s, veterans a kevlar vest, army helmet, battle
  rifle over the faction uniform (`outfit_for` roles "militia"/"veteran"). Militia sleep like
  guards (half); veterans don't.
- Walls (`wall_settlement`) by the settlement: stockade fence (hp 12); `log palisade` (hp 90,
  bash 10) at defense 15+ or 200 people; stone wall (hp 800) and a second pair of gate guards at
  defense 40+ or 500 people.
- People: genus `people` (settler, guard) and `bandits` (bandit, bandit rifleman); stats in
  `monster_genera.dat`/`monsters.dat` (buffed: settler ~59 HP, guard 4d6+70 HP armor 6/8/4, rifle pierce 22
  var 6d10; bandits 4d6+50).
- Hostility: people hostile to player only if angry or standing <= -40 with island faction.
- Property crime (`property_crime`): taking items (pickup/`e`) or smashing in a living settlement's
  footprint, if an islander of that faction within 15 tiles can see you: theft -12 + GRUDGE_THEFT,
  vandalism -15 + GRUDGE_DAMAGE. Grudges: THEFT=1, BLOOD=2, DAMAGE=4.
  Pickups go through `carried_snapshot()` (also snapshots ground uids in the 3x3 around you into
  `ground_before`) then `theft_check(before, where)`: if every item that left that tile is in
  `yours_on_ground` (uids you dropped; saved as optional `YOURS` block) it's not theft. Witnessed theft
  -> `confiscate()` hands items back. Tiles you built (`built_by_you`, saved `BUILT`) are never property.
- NOTE: another Claude session has been committing in parallel (hordes, armour/clothing, abandoned
  ships, story quest chapters, "Snakeskin" code comments). Re-read files before editing; never assume
  this document lists every system.
- Loot on death (`Monster::drop_loot`): settlers (clothes, tools, food), guards (Ruger Mini-14, 5.56,
  baton, clothes), bandits (blades, booze, money; riflemen FN FAL + 7.62), zombies/drowned (clothes ->
  rags, pocket items; brutes work gear).

### 6.6 Chart, fog, navigation
- `Game::chart` (flag per world tile), `known_harbors` (set). Start: 6 lg around home (whole islands).
  Sailing reveals 2 lg (1 ashore) WITHOUT whole-island expansion; harbor arrival reveals 4 lg whole
  islands; purchases/quests/rumours/bottles use `reveal_chart(c, r, true)` -> `reveal_island(id, 2)` for
  every touched island (never mainland). Taking a cargo job reveals 1 lg at the destination + knows it.
- Chart shop `n`: 15 lg, 35 lg, faction harbors, all harbors (traders), bandit nests (military/traders),
  `i` single island chart (10-70 lg, price 15 + size/6 + d/2), `r` nomad sea-roads.
- Nav: `nav_target` (settlement) marked via J/chart Enter/jobs; `nav_heading()` = "Name N lg DIR"
  (straight line). No route computation exists anymore.
- Pixel chart (`draw_chart_pixels`): zoom `z` cycles 6/3/12 px per tile; black = uncharted; harbors as
  owner-colour squares, ruins hollow, landmarks diamonds, marked harbor magenta ring, boat arrow.
  Harbors whose people attack you on sight (`Game::attacks_on_sight`: bandit gangs unless you're a
  bandit on > -20 with them, others at standing <= -40) get a red cross, on the minimap too; the
  cursor panel says "attack you on sight" / "wary of you (n)" / "neutral (n)" / "friendly (n)".
- Pixel minimap (`draw_pixel_minimap`, HUD element `draw_minimap` blanked then overdrawn): ~40x36 tiles
  at 4 px, sub-tile smooth scrolling.

### 6.7 Boats
- Classes (`BOAT_CLASSES`): skiff hull60 hold6 mounts1 len3; cutter 90/8/2/5 $2200; trawler 130/14/2/5
  $1600; coaster 220/26/3/7 $4200. Beam 1/1/2/3 (`boat_beam`).
- Footprint: rotated rectangle at 8 headings (`boat_offsets`); all collision/boarding/drawing use it.
- Deck: one part per hull tile (`deck_slots(cls)`, sorted stern->bow, slot (0,0) = helm). Parts
  (`PART_DEFS`): locker, plate, mg, cannon, motor (stern), net, lantern, bunk, still. `Boat::recompute`.
- Helm: `H` on the helm tile. Up/down = throttle (-1..`max_throttle()`); left/right move the steering
  cursor (max +-90 deg off bow). Boat never turns stationary: each tile moved in `boat_tick` turns one
  heading toward the cursor if the footprint fits, else goes straight. Blocked: rams/aground damage.
  Friendly islanders in the path step aside. Cursor drawn 2 tiles past the bow (`draw_cursor`, ASCII 'X').
- Berths: `berth_near` prefers `berth_roomy` (touches boardable land; 3 tiles clear ahead or astern then
  a turn fits).
- Drawing: `draw_vessel` (tileset vehicle sprites, tint by plating/paint, bow taper at cardinal headings,
  rails on open edges; at diagonals rails are skipped and corner diamonds fill gaps).
- Guns fire from their own deck tiles. Paint 1-7 (items "tin of X paint").

### 6.8 Economy and quests
- Contracts: pay = crates*value*20% + dist*crates + 15 (traders +25%); deadline = dist*TURNS_PER_LEAGUE*2
  + 1h; fast bonus +20%; missed deadline = theft. Hold mirrored as items (`cargo.cpp`).
- Market (`m`): 10 commodities, `price_factor` by faction type, stock depletion.
- Outfitter (`o`): `WARES` with faction masks; `ware_price` applies specialties; `item_value` for selling
  (weapons valued by total damage/2+2).
- Starting cash by faction kind (6.10). No job board/shipyard until you own a boat.
- First-boat quest (`make_first_boat_quest`, `target_place == -2`): 6 planks / 3 rope / 10 bandages /
  14 jerky / 8 branches / cull 2-3 zombies. Reward: the Gull skiff (`place_boat_near_player`).
- Quest types: BOUNTY, CULL, COURIER, FETCH, SCOUT, SALVAGE, RETRIEVE, RAID, EXTORT, HIT, REACH
  (append-only enum).
  RETRIEVE stores landmark index as `target_place = -10 - i` (`quest_landmark()`), `have` = item placed;
  item spawns on an indoor floor of the landmark's main building when the player is ashore within 1 world
  tile. FETCH/RETRIEVE hand-in counts charges and container contents.
- XP spent with `K` (cost (3*(lvl+1))^2+50, rounded to 5). Skills with Snakeskin effects: Barter, Speech,
  Mechanics, Seamanship (Driving).

### 6.10 Starts (start picker, roles, faction kinds)
- Worldgen final screen Enter -> `start_picker` (worldgen_ui.cpp): every living settlement, easiest first,
  with `start_difficulty` word (Easy..Brutal) and reasons; moving the cursor calls
  `Worldmap::preview_start` (danger + roughness only) so the map shows the rings round that choice.
  Enter -> `role_screen` (a-c role, n name, s sex, w season: summer Easy / spring Normal / autumn
  Hard / winter Brutal; `START_CHOICE.season`, the game clock starts in it) ->
  `Worldmap::set_start(s)`: `start_island`, then
  compute_danger, apply_history, monsters, people, landmarks (old ones' ground restored from
  `Landmark::original`, unsaved), threats, roughness. Loaded world files run the picker in
  `setup_new_game`. The old stats/traits/profession screens are no longer used for new games.
- Kind base difficulty: settlers/traders 1, medics/faith 2, military/nomads 3, bandits 6; plus mainland
  <25 lg +2 (<45 +1), storm edge <18 +1, lairs within 25 +1/+2, war enemies within 30 +1, <=1 friendly
  harbor within 35 +1 (>=5: -1), island threat +1/+2.
- `faction_start`: cash settlers/faith 40, traders 120, medics/military 60, nomads 15, bandits 20 (+role
  cash; test 5000). Standing: own +25 (bandits +40); allies +10; at war -30 (military -40); faith +10 to
  all non-bandits not at war; bandits: every non-bandit -60 (harbors shut, guards hostile; a castaway rescue is +8, a paid fine +25), other gangs
  -10 (at war -30). Nomads and bandits start with the Gull. Known harbors: own within 60, traders own +
  allies, nomads all within 50, bandits lairs within 70.
- `home_settlement/home_faction/home_role` (save tag `HOME`), `home_kind()`.

### 6.11 Bandit play (bandits.cpp)
- Genus `bandits` friendly to the player iff home kind is bandits and standing with the gang at that
  spot (`faction_at`, else your own gang) > -20; then `is_islander` is true (talk, HUD green). Lair gate
  posts spawn `bandit rifleman` instead of `guard`.
- Merchant lugger (monster `merchant lugger`, genus the sea, never hostile; `merchant_faction[uid]` =
  nearest non-lair harbor's faction within 40 lg). Sea encounter weight 10 (30 for bandits); bandits get
  no raider skiffs. Non-bandits: she sails to you; bandits: she runs within 14. Alongside (hull distance
  <= 1, once): popup buy water/bandages/hull patch or `r` rob (unarmed: 50% beaten off; armed = boat gun
  or wielded launcher): 2-4 own-goods crates (or $30-90 if hold full), owner -15 + THEFT. Sinking her:
  3 floating crates, owner -20 + BLOOD. Both count for QUEST_RAID.
- Tribute: port menu at a shut harbor, bandit with boat, `x`: chance 50 + 10*(guns*2/3 + class + wielded
  gun - defense/10 - pop/100 - military 3), clamp 10-90; pays 20 + pop/5 + fire*5; 5-day cooldown per
  settlement (`tribute_day`, tag `TRIBUTE`); owner -8 + THEFT; counts for QUEST_EXTORT.
- Gang jobs (`make_gang_quest`, at a lair): RAID (rob/sink 1-3), EXTORT (a harbor within 60), HIT (kill 2-3
  of a faction's people; kill key `islander:<faction>`), BOUNTY on a rival gang.

### 6.12 Storylines (story.cpp)
- Offered by "<leader> wants a word" (talk menu `d`) at any settlement of your faction, if you have a boat
  and no story quest is active. `story_chapter` 1..5 (6 = done), `story_target/2` picked at chapter 1.
  Chapters are Quests with `story` = chapter (giver = home settlement, no deadline); handing in goes
  through `pay_quest` -> `story_chapter_done`. A chapter the world can't supply is skipped.
- QUEST_REACH: `target_place` island id (within 2 lg) or -3 (any storm-belt tile aboard), checked each turn
  in `track_story`, then report back.
- Arcs and finales (`story_finale`, all on reporting chapter 5):
  settlers New Ground (wild island 12-50 lg) -> `History::colonize`; traders The Sea-Road (far harbor +
  wild island halfway) -> trading post colony, +10 with all non-bandits; nomads The Far Water (rough-water
  island) -> haven colony; military Clear the Sea (nearest lair) -> `History::fall(RAZED)`; bandits King
  of the Sea (weak harbor within 55) -> `History::change_hands`; faith Burn the Dead (troubled island) ->
  `History::cleansed` (threat 0, zombie spawns cleared); medics The Cure (deadly landmark) ->
  `History::threat_relief = 1` (every island one threat level lower), +15 with all non-bandits.
- World changes during play: `Worldmap::history_changed(settlements)` = `apply_history(false)` (no danger
  change) + respawn people on the touched tiles (also every tile whose footprint owner changed:
  villages grow and shrink); `Submap_pool::refresh_tiles` regenerates pooled submaps outside the
  player's 13x13 map at once and marks the rest `stale` (redone in `init_submaps` when their
  sector next loads from disk; saved in `LIVE`), so sector files are never deleted.
- Saved: tag `STORY chapter target target2 threat_relief ncleansed ids... nstoryquests (idx chapter)...`
  (before `TRIBUTE`; story quest marks applied after QUESTS load).

### 6.13 Night and seasons
- Day length (`Time::sunrise_minute/sunset_minute`): 12 h +- 4.5 h by day of the year (longest at
  midsummer, shortest midwinter); `daylight()` 0..1 with 40-minute twilights drives light level and the
  tiles tint; `people_asleep()` = 20 min before sunrise until an hour after sunset.
- Tiles view: pass 2b `season_cell` recolours seen tiles by `season_ground` (plants / sand / water /
  built): spring fresh + flower specks, summer lush, autumn turning (per-tile amount), winter snow
  (thicker on bright pixels) and a grey sea; pass 4b `daylight_tint` darkens and blues the view at night
  and warms it at dawn/dusk.
- Islanders at night (`Monster::night_turn`, islanders.cpp): `sleeper()` = settlers, plain bandits and
  half of the free guards (not posted gate guards, not riflemen). They walk to the nearest indoor/floor
  tile (opening doors), else sleep where they stand after 40 tries; `asleep` monsters skip their turn.
  Noise (`make_sound` -> `wake_sleepers`, volume >= 12, radius volume/2) and damage wake them for an hour;
  bumping one shakes them awake. Witnesses (`property_crime`): never asleep; at night only within 6 tiles
  (15 by day). Smashing is loud and wakes people; picking things up is quiet. HUD/list/look show
  "asleep", tiles draw a z.
- Property includes the harbor tile itself (office, warehouses, crates), not only village footprints.
- Caught stealing (`theft_check` -> `property_crime` returns the witness): `confiscate` compares what
  you carry with a `carried_snapshot` taken before the pickup and puts everything gained (new items,
  extra count or charges) back where it came from: "<witness> takes it back from you." Pickups, `e`
  on containers and fruit picking all go through it.

### 6.14 Biomes and ground (2026-11-28)
- `assign_biomes` (worldmap_generate.cpp) after ocean/lake/rocky/swamp/fungus: a rain-shadow noise
  (`shadow`, 1/34) subtracts up to ~140 rainfall regionally; then desert (t>=14, r<26), scrubland
  (t>=10, r<38), moor (t<9, r<46), wild orchard (10<=t<=21, r<62, `orchard` noise > 0.40, small
  patches), woods for r>=46 or t<9: pine woods (t<10 or alt>330), deep forest (r>=66), else forest;
  any woods where `fire` noise > 0.47 become burnt woods; the rest meadow (`flowers` noise > 0) or
  field. Typical island share: forest ~12%, scrub 2-11%, desert 2-9%, deep forest 1-6%, pine 3-7%,
  moor 1-5%, meadow 1-5%, orchard and burnt ~1% each (beach ~25% is the coast ring).
- Data: world terrains + biomes in `world_terrain.dat`/`biomes.dat` (each has bonuses: cabin,
  campsite, pond, barn, graveyard...), local layouts `data/mapgen/<biome>.map` (deep forest: glade,
  deadfall, berry thicket; pine: dense, rocky; burnt: regrowth; orchard: rows/scatter; meadow: copses;
  scrub: thorny; desert: dunes, cactus field, rare oasis; moor: bog, standing stones).
- New local terrains: pine tree, old oak, dead tree, stump, apple/pear/cherry/plum tree, blueberry
  bush, cactus, dry grass, wildflowers, bluebells, heather, ash. Settlement capacity counts meadow,
  orchard, pine, deep forest and scrub as farmland (desert, moor, burnt don't).
- Chart colours: `world_pixel` has an explicit colour per land terrain (LAND table), lightened by height.
- Fruit (`plants.cpp`): `e` on apple/pear (autumn), cherry/plum/blueberry/cactus (summer) picks 1-6
  fruit items; once per plant per season (`plants_picked`, save tag `PICKED`, only the current season
  is kept). Out of season or picked, a fruit tree falls through to the felling question.
- Move costs (terrain.dat, CDDA-like; `Entity::move_to` charges player and monsters alike, monster
  pathing weighs them): underbrush/berry bush/rubble/shallow water 300, small tree 250 (passable),
  stump 200, tall grass/heather/dirt mound 150, dry grass 120. Swimmers and boats pay 100 in water.
- Tiles: `TILE_SEASON` swaps in the tileset's `_season_winter/_autumn/_summer` sprites during the
  ground pass, `TILE_PICKED` the `_harvested` ones; later layers of an alias (`a+b`) and standing
  plants (`standing_plant`: trees, bushes, stump, boulder, heather, tall grass) draw without their
  sprite's own background, over `ground_under` (commonest neighbouring grass/sand/ash/dirt), so trees
  stand on grass and cactus on sand. Flowers vanish in winter. `season_cell` classes: plants,
  evergreen (pine: no autumn turn), heather (purple-brown), ash (grey), sand, water, built; a standing
  plant on sand/ash takes that class. `daylight_tint` scales channels (no additive tint: unlit black
  stays black).

### 6.15 Weather and body temperature (climate.cpp)
- Weather (saved): clear, cloudy, fog, drizzle, rain, thunderstorm, snow, blizzard. A new spell every
  1-6 h (rain 1-3 h), weighted by season and local terrain (desert 15% of the rain, scrub 50%,
  swamp/mangrove/deep forest 150%), with a pull to keep the current one (+30 dry, +12 wet).
  Measured (`wxstats`, a year): drizzle+rain+thunder ~8-20% of hours by season. Rain becomes snow and thunder a blizzard when the
  base air is <= 0.5 C. Sea storms (`storm_left`) and fog banks (`fog_left`) override it. Messages
  on change ("It starts to rain.", "Fog rolls in."...). Light cap (sight): fog 5, blizzard 6, thunder
  12, rain 16, snow 18, drizzle 24.
- Air: worldgen mean temperature of the tile (latitude, height) + season (+-9 C sine, peak
  midsummer) + hour (+-4, peak 15:00; halved under cloud; desert +5 and +-9, scrub +2 and +-6) +
  weather (rain -3, thunder -5, blizzard -6, clear night -2) - 2 aboard. Home island: spring ~10 C by
  day, ~4 at night; winter days ~6; the far north goes well below freezing.
- Body (per HP part, once a minute): felt = air (indoors pulled halfway to 18) + clothing warmth
  (`warmth:` per item, hands/feet/face count half; halved when wet) - wet/10 (+12 near a fire field);
  under water (swimming, or legs when wading) felt = sea temperature. Heat drifts 10%/min toward
  (felt-16)*4 below 16 or (felt-30)*5 above 30, clamped +-100. Bands +-25/50/75: cold/very
  cold/freezing, warm/hot/scorching. Very cold hurts limbs (1 HP / 12 min), freezing everything
  (limbs 1 / 3 min, head/torso 1 / 6 min); hot hurts the torso, scorching head and torso.
  Wetness: rain 1/3/5 per minute outdoors (waterproof cover /5), spray aboard in rough water +2;
  dries 1-6 per minute (warm, indoors, fire). Getting very cold/hot or taking damage cancels any
  activity (waiting, sleeping, work). HUD status line: "Rain, 4 C  Soaked  Very cold: head arms".
- Tiles pass 4c: overcast dims and greys the view, fog/blizzard whiten seen tiles with distance,
  rain streaks / snowflakes (shadowed) except over indoor tiles, lightning flashes in thunderstorms.
- Clothing: every piece has `warmth`; waterproof wear also counts under water (wetsuit). Added:
  oilskin coat, wool hat, wool mittens, sou'wester, sea boots, fisherman's sweater, wool socks,
  long johns, straw hat, linen shirt, wetsuit (traders/nomads), crafted rag wraps, foot wraps, rag
  hood, patchwork cloak, tarp poncho, blanket coat; materials sewing kit (tool) and wool blanket.
  Recipes (category clothes) in recipes.dat; found in clothing shops/houses (item groups), on the
  drowned (sea gear) and settlers. Outfitter page 2 (Tab) sells 25 (<= 26 keys). Starting clothes
  include a jean jacket. Plural-named clothes need `flags: plural` (else "a sea boots").
- Player only: NPCs and monsters don't feel the weather.

### 6.16 Ships about their business (ships.cpp)
- A ship is a vessel record, not a creature: `Game::ships[id]` Ship_info (faction, home settlement,
  kind, hull class, ABSOLUTE centre `pos`, cardinal heading, dest/goal absolute tiles, stuck/best_d,
  sated, angry, derelict, hull/hull_max by class 40/80/90/160, `crew` uids, `hold` items) and her
  crew: ordinary `settler`/`guard`/`bandit`/`bandit rifleman` monsters standing on her deck tiles
  (`crew_ship[uid]` = ship id, has_post). Crew: fisher 1-2 settlers, trader settler+guard(+settler),
  patrol 2-3 guards, nomad 2 settlers, bandit rifleman+bandit. Not saved (ships and crew are left out
  of the save; new ones sail in).
- Crew turns (`Monster::take_turn`, before night_turn): never move (the ship carries them; reseated
  middle-first every time she moves), melee if adjacent, ranged 35% of turns (pitching deck);
  bandits hold fire within 5 tiles of you aboard (they close in to board). `Monster::is_enemy` ->
  `crew_enemy`: you iff `ship_hostile`, plus zombies/drowned. `is_islander(crew)` = ship not
  hostile (so `c` talks to them -> `talk_to_islander` -> `ship_talk`). `faction_of(ent)` gives the
  crew's ship faction (kill keys, clothes colours).
- Hitting a crewman or the hull (`ship_provoked`): ship angry, all crew angry, owners -10 + BLOOD
  (not bandits), "Shouts carry across the water". Angry fishers/traders/nomads flee; patrols and
  bandits chase. Crew killed: loot goes into her `hold` (`loot_into_ship` routes `drop_from`), no
  corpse. Last crewman dead -> derelict ("drifts, nobody left at her helm"), stops.
- Gunfire into the hull: a round that hits nobody and ends on a hull tile (`launch_projectile`,
  per round `!stopped`) -> `ship_hull_hit` (damage/3); half hull "holed and settling"; 0 ->
  `ship_sink` (crew go down, traders 2-4 / nomads 1-2 floating crates, owners -20 if by you).
- `e` aboard: first a floating crate within 2 of any hull tile (boathook -> `check_flotsam`). Then,
  aboard or ashore/on a pier, `ship_interact` on a derelict within 2 (or the one you're on):
  a) search her hold (`ship_hold_menu`: take items one by one or `,` all that fit; `stow_item`
  never prompts - what doesn't fit stays), b) strip her (an hour): planks 2+2*class, nails, rope,
  rags, scrap metal, gear by kind go into her hold, then the hold menu opens ("what you leave goes
  down with her") and she sinks. Traders'/nomads' cargo goes into your hold if your boat is within
  6 tiles (or you're aboard), else floats off in crates.
- Boarding (`on_ship` = ship id, not saved): walking from your deck (`walk_deck`), a pier or the
  shore onto a derelict's hull (`step_onto_ship`); `player_move` walks her deck, steps off onto land
  or your boat. Not "in water" for the climate. A ship you're on is never despawned; removing it
  puts you back aboard your boat if it's within 2.
- Hostility (`ship_hostile`): angry; bandit boats unless you're a bandit with standing > -20 with
  that gang; patrols at standing <= -40. Bandit boats board from hull distance 2 (cargo or half your
  cash) then sail off sated.
- Landing parties: a hostile patrol/bandit ship within 10 tiles of you while you're on dry land
  puts her crew ashore (`land_crew`; a rifleman stays aboard if crew >= 3) - "X leap ashore from
  the bandit boat." They stay in `crew_ship` and in `Ship_info::ashore`; `Monster::take_turn` gives
  them normal pathing/fighting (no sleeping). Recall (`si.recall`) when you're aboard/at sea, the
  ship is no longer hostile, one strays > 45 tiles, or none has seen you for 30 turns:
  `crew_return` walks them back (unseen ones just get there) and seats them; once all are back she
  is sated and sails off. Ashore dead leave corpses; all dead and none aboard = derelict.
- Spawning/sailing as before: want = 1 + living settlements within 22 lg (max 7, 1 in the storm
  belt), placed out of sight (`spawn_ship(kind, s, close)`), fishing boats sail in 4-12 tiles off
  and set nets, others pass 6-12 tiles to one side then go on; cardinal headings with sideways
  edging; give up a point after 12 moves without progress; removed beyond sight+30. Your boat can't
  enter a hull (`footprint_ok` -> `ship_at`).
- Drawing: pass 3 after your boat, `draw_vessel` style 3 (wood deck, gunwale in owner paint,
  bandits black), flag at the stern (not derelicts), net beside fishing boats; crew drawn in pass 4.
- Test mode `D l`: 0-4 a ship 2-5 tiles off, 8 a floating crate alongside, 9 a merchant lugger.

### 6.17 Construction (data/constructions.dat, workshop.cpp)
- 43 jobs in categories: walls (plank, log, half, dry-stone, low stone, door/window frames, picket,
  stockade, brushwood fences), doors (door, hang in frame, glaze a window frame with a pane of glass,
  shutter, board up), floors (plank and flagstone floors are `indoors` = shelter; stone path),
  harbor (wooden pier, log pier without nails, fill in the shallows with rocks -> dirt), furniture
  (crate, table, chair, bench, shelves, counter, bed, tent, fire pit), earthworks (pit, fill, earth
  mound), salvage (chop tree, cut brush -> branches, break a boulder / knock down a stone wall ->
  rocks, clear rubble -> rocks, tear down a wooden wall, take out a window -> pane of glass, take a
  door off -> planks + scrap metal, pull up floorboards, break up wooden furniture).
- `needs` kinds handled in `site_ok`: ground, water, shallows, window, window_frame, door_frame,
  door, hole, rubble, tree, brush, boulder, wood_wall, stone_wall, wood_floor, wood_furniture.
- Skill gates are Construction 1 at most (caps start at 1; books raise them). Nails can always be
  swapped for wood dowels (recipe: 2 from a plank). Materials: logs (chop trees) -> planks (recipe),
  branches (trees, brush) -> chunks of wood, rocks (beaches, rubble, boulders, stone walls), rope
  (rags), nails (shops, salvage, recipe "nails from scrap": 3 scrap metal), scrap metal (garages,
  hardware, trash, doors, stripped ships), panes of glass (hardware stores, windows).
- The menu remembers its selection between openings (scripts: `{up}` x50 to reset).
- Requirements (2026-11-29, recipes and constructions alike, `Game::job_ready`):
  `skill:` lines (several = all), `quality: <id> <level>` (tool qualities from
  `data/qualities.dat`: cutting, chopping, hammering, sawing, prying, digging, mining,
  screwing, wrenching, sewing, tongs, fire; levels 1 stone/makeshift, 2 proper, 3 best;
  `Game::best_quality` looks in pack, hands and the 3x3 ground), `near: a | b` (beside
  terrain/furniture by name; `fire` = any lit hearth or fire field; `lit forge` = forge
  terrain with a hearth fire), plus the old exact `tool:` lines. No alternatives inside a
  `quality:` line - use `tool: a | b` for that. XP scales with skill levels asked (`job_xp`).
- Menus: category tabs along the top (left/right/Tab; "all" first; remembered per menu),
  `r` shows only what you can do now. Category labels must fit in 120 columns.
- Recipe tiers (90 recipes): basics, primitive (stone knife/hammer/axe, digging stick,
  wooden shovel/club/spear, stone/knife spear, short/long bow, wood arrows/bolts), wood
  (saw planks from a log: 6 vs 4), smithing (steel bar from scrap, tongs, every metal tool
  and blade: hammer, hatchet, large axe, knives, machete, forged sword, spears, sledge,
  crowbar, pickaxe, shovel/spade/hoe/pitchfork, screwdriver, wrench, hand saw, steel
  arrows/bolts), medicine, food, boat, clothes, leather. Mechanics 3+ smithing needs a real
  `anvil`; rough work takes a `stone anvil`. Skills above the int/5 cap need books.
- Workshop constructions: workbench / rough workbench, forge (a hearth: `is_hearth`,
  lit and fed with `e`; charcoal is a fuel), stone anvil, anvil (built beside a lit
  forge); log palisade (construction 3). Terrain in terrain.dat, tiles f_forge/f_anvil/f_table.
- Grave digging takes digging 2 (`best_quality`), not a named shovel.
- `fire_lasts(job)`: a job needing `fire`/`lit forge` won't start unless the adjacent fire
  outlasts it. Hearths take fuel from the 3x3 ground too (`have_amount`/`use_amount`).
  Failed finishes name the missing requirement. Crafting takes portions out of bottles and
  bags and leaves the container (`take_from`).
- Fixed: `Map::add_field` re-listed a tile in `field_points` when merging, so a fed
  hearth (and spreading fire) was processed once more per turn per merge.
- Cooking (category food, 16 recipes): animals drop `raw meat` / `crab meat`
  (`Monster::drop_loot`); `cooking pot` (boiling) and `frying pan` (frying) qualities;
  smoked fish/meat, fried fish, fish soup, meat stew, rice, pasta, flatbread, hardtack,
  fruit pie, tea, coffee. Food items have no `fun:` field (books only - it fails to load).

### 6.17b Learning by doing (practice)
- Free XP (spent with K) now comes only from quests, contracts, goals, castaway rescues.
- `Entity::practice_skill(sk, pts)`: `skills.practice[sk]` builds to `improve_cost`, then the
  level rises ("Your X rises to N."); a capped mental skill holds at the cost and says once
  that it takes study now (books raise the cap, the next practice levels it).
- Sources: crafting/construction (`job_practice`: the job's `practice:` line, else its
  `skill:` lines, else by category - smithing mechanics, medicine first aid, food cooking,
  basics/primitive/clothes/leather survival, else construction; points `job_xp(j, 4 +
  minutes/5)`); chop tree / cut brush train survival; fitting boat parts mechanics; mending
  survival; grave digging construction; kills (`Game::kill_practice`: launcher skill + 1/3
  launchers, melee weapon's main damage kind + 1/2 melee, unarmed + 1/2 melee; points
  max_hp/6 clamped 3..30); each league sailed at the helm driving 2; each outfitter
  purchase/sale barter 1 + price/40.
- Saved as optional `PRACTICE n v...` after BURIED. Test log has a `skills:` line
  (level (practice/next)). Test commands: `{give:item=n}` (on the ground, yours),
  `{skill:name=n}`, `{fire:label}` (fire turns left beside you).
- Hunger/thirst can kill (`Player::natural_healing`, player.cpp): thirst >= 360 (36 h dry)
  costs 1 torso HP / 30 min, hunger >= 960 (4 days) 1 / hour; torso 0 = "killed by thirst" /
  "starvation" (~3.5 / ~8 days in all). Healing stops at thirst 240 / hunger 480. Verified by
  script with `{thirst:n}` / `{hunger:n}` + the wait menu (`|c` = 3 hours).
- Broken limbs (0 HP) no longer regrow on their own timer: `Player::mend_limbs` adds a
  minute of `mend[part]` (2 asleep) while fed and watered; at `mend_needed` (2880 - 240 x
  first aid, x5 without a splint: ~2 days / ~10 days) the limb comes back at 25 HP. `a` on a
  `splint` (recipe: medicine) -> `Game::apply_splint` sets `splinted[part]`; the splint comes
  back to your pack when the bone knits. Bandages/kits don't heal a broken limb
  (`Player::heal_damage`). HUD shows `splint`. Saved as optional `MENDING n (mend splint)...`
  after PRACTICE. Test: `{hp:Left Leg=0}` (HP_part_name spelling). Cold interrupts waits, so
  long scripted waits need a fed fire beside you.
- Outfitter has three pages (Tab: provisions -> tools -> clothes); `TOOLS[]` in market.cpp
  (pocket knife, hand saw, charcoal, steel bar, books...). Each page <= 26 per faction.

### 6.18 Fire, clothes, sinking, arson (2026-11-28)
- Hearths (`hearth.cpp`): `e` on a wood stove / fireplace / fire pit lights it (lighter, or a crafted
  fire drill, 150 turns) or feeds it (log 3 h, plank 1 h, chunk, branch, dowel, rag; 10 h cap).
  The fire is field `hearth fire` (one level, no spread, solid so it sits on a stove; saved with the
  map). `near_fire()` (climate): open fire within 3, hearth within 2, or within 6 in the same
  indoor space. Tiles draw hand-made flames (fd_fire is a solid square). Constructions: wood stove
  (scrap metal 8 + nails), stone fireplace (rock 14). Only lit fires give light at night.
- Clothing layers (`Item_type_clothing::layer`, data `layer: under|outer`, default normal): one
  of each layer per body part (`Entity::wear_conflict`) - socks + one pair of shoes, shirt +
  sweater + coat. Under: t shirt, tank top, socks, long johns, foot wraps, cotton gloves, wetsuit.
- Armour now works: `Player::absorb_damage` subtracts rng(a/2, a) of `get_armor` x10 /
  `hit_armor_divisor` (a bullet's ammo `pierce`, set around the call in the projectile code;
  rifles 15-18, AP 30, 9mm 8), never below a quarter of the hit (the old
  `Item::absorb_damage` skipped clothing, so worn armour never reduced a hit). Clothing condition
  `Item::wear` (-1 `++` reinforced, 0, 1 scratched, 2 ripped, 3 torn, 4 shredded, then gone; saved
  as `Wear:`): armour x1.25/1/.85/.65/.45/.25, warmth -10%/level. The outermost piece over the hit
  spot wears (chance 3%/point absorbed, bash 1%). `a` on a sewing kit -> `mend_clothing`
  (WORK_MEND): 1 piece of the clothing's `repair:` material (default rag) mends a level
  (70%+5*Survival), 2 reinforce new clothes (35%+8*Survival), minus `repair_difficulty`.
  Leather goods/boots: leather scrap; soft combat armour: ballistic panel (-15..-25); plate
  carrier: ceramic plate (-25); helmets: scrap metal. Panels/plates: gun shops, security stores,
  or cut from spare armour (recipes); leather scraps from leather clothes.
  Combat armour (rare: gun shops, security stores, guards 5-6%, riflemen): ballistic vest, plate
  carrier, combat helmet, tactical gloves, combat boots, combat trousers.
- Smashing: terrain `debris: 1-3 wood plank / 0-2 nails` (parsed at destroy time, terrain loads
  before items) dropped by `Tile::destroy`; fridges, counters, columns, walls, stoves, sinks etc.
  got smash blocks. "You smash the X to pieces." `built_by_you` (abs tiles, save tag `BUILT`):
  your constructions are never settlement property.
- Sinking (`swim.cpp`): hull 0 -> `boat_sunk()` (boat gone, 0-2 floating crates, you in the
  water). Deep water: `swim_move` (220 ap a stroke, asks before going in from the shallows),
  `swim_tick`: breath 80, -1/turn (+1 heavy pack, +1 rough water), 0 = 5-9 torso damage a turn
  (~90 turns treading water; crates and waiting don't help - `swimming()` reads the terrain, so
  a floating crate's tile is still deep water). Out of deep water: +3/turn. Escapes: your boat
  (`board_boat`), an empty ship (`step_onto_ship`), a friendly crewed ship (`rescue_aboard` ->
  `rescue_by`: popup, put ashore at her home harbor, hours pass).
- Hailing (`hail_for_help`): `c` while swimming, or with no boat and nobody to talk to
  (`stranded()`): shout (noise 15); the nearest friendly crewed ship whose hull you can see within
  30 gets `fetch`: she steers for you every turn (nets up), and picks you up at hull distance 1
  (3 if you're ashore). Gives up after 25 turns without moving ("can't get any closer").
- Death at sea: "You drowned, lost at sea." / "The sea took your body N leagues DIR of X."
- Claiming (`claim_ship`): `H` on an empty ship's deck -> she becomes `boat` (class, hull scaled,
  heading, owner paint); her hold opens first (mode 2: what you leave goes over the side); your
  old boat becomes a derelict Ship_info with `owned` = true and `stored` = the whole Boat (deck,
  guns, paint, upgrades). Owned ships never despawn, are saved (tag `FLEET`, after CLIMATE, one
  line each via `boat_save_line`), show on the chart as blue dots (`Worldmap::chart_fleet`), and
  `ship_label` names them ("the Gull"). Taking an owned ship's helm restores her `stored` boat.
- Ships at war (`ships_at_war`: bandit vs non-bandit): crews shoot each other; patrols/bandits
  chase the nearest enemy ship within 25, fishers/traders/nomads run from bandits within 15.
- Mainland hordes: new worlds give mainland tiles 5-12 zombies (1 in 7 a mass of +20-35, cities
  +10-20). `Map::spawn_monsters` swaps zombie / fast zombie / zombie brute on the mainland for
  horde zombie / horde runner / horde brute (zombie genus, chance 0 so they never spawn
  otherwise). A mainland map holds ~1500 zombies (~9 per world tile; ~80 within 30 tiles of you,
  15+ within 5 after 20 turns standing still). Performance measures that keep it ~3 ms a turn:
  zombies > 40 tiles off with no plan idle; victim search skips anyone > 60 tiles away first;
  zombies > 10 tiles from their target step straight at it (no A*, `make_plans` clears the
  path; take_turn's straight-step branch sidles and smashes); close-up paths are reused while
  the target stays put; `Entity_pool` has a positions grid (uids, `index_begin/index_end`
  around `move_entities` and `draw_all`, kept by `move_to`/add/erase/`index_moved`) so
  `entity_at` is O(1) there - direct `pos =` writes inside a monster turn must call
  `entities.index_moved(e, old)`. Ranged attacks (~90 ms) are the projectile animation.
  perf line also reports `victims`/`paths`/`acts` ms per turn; `{perfreset:x}` clears timers.
- Arson: a lighter's fire on settlement property -> `property_crime` with `crime_by_fire` (-25,
  the witness's people turn on you). Fire fields keep their creator when they spread (Map::add_field
  dropped it); a fire of yours that burns away a tile of theirs -> `arson_burned` ("Smoke and
  flame pour from the buildings of X" once a day per settlement, -10 + DAMAGE grudge, -4 per 3
  tiles, nearby islanders who see you turn hostile). Rain burns open fires down faster.
- Fire heat (`fire_heat_tick`, after fields each turn): a raging fire burns anyone adjacent
  3-6 a turn (1-2 every other turn at 2 tiles), a fire 1-2 every other turn adjacent; small fires
  only warm. Creatures (not crew aboard) step away from the hottest tile.
- Projectile hits on you now apply armour before the message, so "shoots you for N" is after
  armour; monsters keep their old path (take_damage: rng(0, armor)).

### 6.19 Live history (live_world.cpp, 2026-11-29)
- At every change of season (`Game::season_tick` in the turn checks after `check_contracts`;
  `world_season` = year*4+season, up to 8 turns caught up after a long skip) `world_turn(year)`
  runs `History::live_season(year, home_settlement, changed)`: arrivals (1 in 4: stragglers,
  bandit respawn), tend_settlements, faction_affairs, diplomacy, bury_dead_factions, age_figures,
  with `live` set so each settlement / faction / faction pair / raider / figure takes its yearly
  step with a 1 in 4 chance (`skip_live`) - a year of seasons ~ a year of worldgen (~4 logged
  events a year). `keep` (your home settlement) never falls, moves, breaks away or turns pirate,
  and can't be burned or taken in raids. `touched` collects settlements founded, fallen or
  changing faction. Events are logged at the season's own year.
- `world_changed(changed)`: history_changed + refresh_tiles (see 6.12); people/bandit
  creatures (not crew) standing on world tiles of places that fell, outside your 13x13 map,
  die (overrun/razed: bodies and loot stay) or vanish (abandoned) - creatures otherwise keep
  their place in the world while you're away. Contracts to a fallen place become your own goods
  ("Word reaches you: the dead have taken X." / "The crates you carry for X are yours now.");
  non-story quests whose giver fell, or courier/extort targets that fell, are dropped
  ("<giver>'s job is off."). New factions: schisms inherit the parent's standing, new gangs
  -60 (-10 if you're a bandit); a faction that turns pirate drops to <= -60.
- News: `islander_rumour` adds a tip from the last 10 events since play (`live_events` index,
  this year or last) - "Have you heard? ..."; the grandmother lines only use events from before
  play. Ships of factions at war fight (`ships_at_war`: bandit vs other, or `war_since` set).
- Spared during play (`History::keep_set/keep_isl`, `kept(s)`): your home, and while the story
  is on (chapters 1-5) its targets - settlers/nomads' island and traders' road island can't be
  colonised (`pick_island`), traders' far harbor and military/bandit target settlements can't
  fall, be burned, taken or abandoned. New gangs never come out of your home. Gang HIT jobs on a
  faction that has died out are called off ("Word reaches you: X are no more.").
- Verified by script: a village grows (40 -> 1300 people: walls 533 -> 1035, people 8 -> 45) and
  shrinks back; colonies appear with harbor and people; a fallen harbor becomes zombie ruins.
- Not done: the chart shows the present state of charted harbors (no memory of what you last
  saw); the sea submap of a harbor's pier isn't refreshed, so a stub of pier can outlive it.

### 6.20 Churchyards, burials, grave robbing (burial.cpp, 2026-11-29)
- Every non-bandit harbor layout (`randomize_port` step 3b, laid out right after the office so
  it gets room) gets a churchyard (`churchyard()` in port_gen.cpp): `churchyard fence`
  (hand-drawn white picket, `draw_picket`, see-through) round 9x8 .. 6x5, gate facing the office,
  rows of `grave plot` every other row (walks between), filled from the far row by the place's
  age (15% + 1%/year, max 85%) with `grave` (hand-drawn headstone, `draw_grave`, impassable).
  A fallen harbor's ruins keep one (`Submap::ruin_churchyard`, from Submap::generate for world
  terrain "ruins" on the settlement's tile, not if resettled or a lair): graves for the years
  it stood, fence broken 1 in 4, no gate path; it clears rubble but not walls or water.
- Burials (`burials_tick` every 20 turns by day, `burial_turn` from `Monster::take_turn` before
  night_turn): a `people` corpse in a living non-bandit settlement (its footprint or within 1 lg of
  the harbor) gets the nearest free islander (awake, not posted, not angry, not crew, within 30):
  walk to the body (A*, routing round people within 3, opening doors), lift it ("The settler lifts
  the dead guard."), carry it to a plot (beside a filled one first; churchyard full: open ground
  next to a grave), dig 30 turns, `fresh grave` (hand-drawn mound + cross, passable) and an
  inscription. An enemy within 7 or anger: body set down, retried in 10 minutes; no way there:
  retried in an hour (`burial_retry`). Max 4 at once. Not saved: `drop_burial_bodies` before a
  save puts carried bodies down.
- `e` on a grave: popup with the inscription (`grave_text`, made on first look, saved in
  `GRAVES`: name, years, epitaph; crosses: name, season, year) and `a) Dig it up` (shovel or
  spade; 60 min, fresh 25) -> `open grave` (t_pit_shallow) with 1-3 of `items_grave` /
  `items_grave_fresh` and the body: fresh graves by days since burial (`grave_buried`, saved as
  `BURIED`): < 2 days a corpse, < 30 a `rotting body`, then a `skeleton`; old graves a skeleton. An islander of the place who sees you at it
  (`property_crime` with `crime_grave`, checked at the start and every turn of the work): standing
  to -60 at once ("Grave robber!" / "X shun you."), the work stops. Unowned graves (ruins,
  landmark graveyards) are free to rob. Night doesn't help much at a harbor: gate guards and ship
  crews don't sleep.

### 6.21 Village layouts (port_gen.cpp, 2026-11-29)
- World terrain "village" tiles: the village.map template is stripped to its ground and
  `randomize_village` lays the block out: lanes from a square near the middle to the middle of
  every side with land beyond (meeting the next block or wall_settlement's gate), as L-shaped
  legs through 0-2 bends; the square (fountain/tree/bench/fire pit); houses placed near the lane
  with doors facing it and a path; gardens (fenced rows of dirt mounds) beside some homes; trees.
- House kinds: cottage, longhouse, store (counter, racks, food), workshop, shed, chapel (pews in
  rows, an aisle, an altar table), clinic (beds, counter, shelves, drugs), hut (dirt floor, fire
  pit outside), warehouse (crates, goods).
- Faction kind sets the base (`village_style`): settlers cottages/gardens; military straight
  lanes, stone barracks, no gardens; faith chapel + fountain; traders stores/warehouses, wide
  lanes; nomads huts round fire pits, dirt tracks; medics clinic + herb gardens. A seed from the
  faction id, world fall year and name gives each faction its own touches: lane bends, lane
  surface (stone path/pavement/dirt), floors (wood/flagstone/concrete/dirt), sometimes stone
  walls, garden fence (picket/field/stockade/low stone), house size (-1..+1), tree cover, a
  favourite building kind, square feature. All towns of one faction match.

### 6.22 Fog of war: what you see, hear and remember (2026-11-29)
- Sight is `Entity::can_see` (light and weather cap; `Game::player_sees(local)`). Melee messages
  show only if you see attacker or target (was `can_sense`, a fixed 20 tiles that ignored fog);
  projectile hit messages only if you shoot, are hit, or see the one hit; a gun fired out of
  sight with nobody seen hit is `hear_gunfire` ("To the West, you hear gunfire.", "distant"
  past 35 tiles, nothing past 60; once per 10 turns per direction; wakes sleepers). Ships
  going derelict or sinking (and the lugger) say so only in sight.
- Tile memory: 1 = seen, 2 = seen with furniture on it (`memory_at`, `remember(abs, furn)`).
  Remembered tiles draw current terrain, and furniture only where there was some when seen, so
  crates bobbing up out of sight stay unknown till seen. Saved as `MEMFURN` (same hex format as
  `MEMORY`) right after it; older saves treat every remembered tile as 2.
- Wading: from your deck or a derelict's you can step into shallow water (`Game::wadeable`:
  water with movecost > 0) - "Go ashore?" as for land. Deep water still refuses.
- Test commands: `{crate:dx,dy}` floats a crate there; `{sinkship:far|near}` sinks a ship by you.
- Rounds fly on past the aimed tile (`launch_projectile`): the path is extended along the same
  line to the attack's `range` (min the distance aimed, max 60, clipped at the map edge);
  thrown things still land on the tile. `aim` = index of the aimed tile: the fine hit roll
  (headshot/critical) is made there, other tiles on the way hit 1 in 3, islanders don't hit
  their own people anywhere but at `aim`. From `aim` on, the first ship hull a round of yours
  meets takes it (`ship_hull_hit`) and stops it. Scripted runs log `shot: aimed x,y (tile n),
  path n tiles, ended x,y stopped|flew out` for every player round.

- `<`/`>` change level only on stairs (Cataclysm II had a debug line that moved you up/down
  anywhere; climbing 5 into the air then stepping off asked "fall 0 floors?" and crashed). The
  fall count stops at the bottom of the loaded levels; a fall of 0 isn't taken.
- Z-levels (as of 2026-11-29): Cataclysm II's upper floors work - houses, bars, banks, factories,
  library (mainland and landmark buildings; harbors and our villages have none) have stairs; the
  floor above is `Submap::generate_above` (a spec of the same `subname`, `floor: n`). Verified by
  script: up, walk, down, save/load upstairs. Limits: Map::generate builds z 0 and up only (no
  basements); monsters spawn on z 0 only; tile memory is z 0 only; open air upstairs is drawn
  black (no view down). Test: `{goto:stairs}` puts you on the nearest stairs up.

### 6.22b Seas your boat can take (2026-11-29)
- `Game::sea_reachable(from, target, radius)` (sea.cpp): flood over world tiles that are water +
  salty whose roughness your boat can take (heavy needs seaworthiness 2, storm 4), from the 5x5
  round a harbor; cached per (harbor tile, seaworthiness). Quests (`make_quest` harbors, lairs,
  ruins, landmarks; gang quest targets) and job-board cargo (`make_board`) only use places within
  2 (landmarks 4) of a reachable sea tile while you have a boat. Seed 3, Coldpoint, skiff: the
  board offers only Blackgate (before: Ashrock 51 lg, New Dawn 129 lg across heavy seas).
- `place_boat_near_player` (quest reward skiff etc.): first a berth within 3 water steps of an
  "ocean" world tile (`Game::sea_steps`: BFS over local water from ocean world tiles, cap 60;
  `berth_near(..., &near_sea)`), then any berth, then any water. Was putting the Gull in salt
  marsh pools. Test `{placeboat:1}` logs where it lands.
- Rough water shows: tiles view pass 2a darkens water by the world tile's roughness, eased
  bilinearly between tile centres (alpha 62 per level, colour 0x050A1C); chart/minimap
  `world_pixel` heavy (13,25,72) and storm (6,11,38) made darker.

### 6.22c Item condition, aiming (2026-11-30)
- `Item::wear` (-1..4, saved as `Wear:`) now covers weapons, guns and tools as well as clothes
  (`Item::has_condition`: clothing, launchers, tools, misc in qualities.dat or with 6+ damage).
  Names show a CDDA bar before the item (`condition_bar`): ++ reinforced (ltcyan), || good, |  worn, |. damaged, \. badly damaged, .. almost broken (red); `condition_word` for text.
  Effects: `Item::get_damage` x 1.1/1/.9/.8/.65/.5 (melee, item info, value); guns
  (`get_fired_attack`) damage x the same and spread (`Ranged_attack::variance_mult`) x
  .9/1/1.15/1.3/1.5/1.8; tools at wear >= 3 work a quality level lower (`item_quality`, min 1);
  clothes as before (armour/warmth). Wear from use: your gun 1 in 250 shots, your melee weapon 1
  in 120 hits ("Your X is getting worn." / "takes some damage."); no repair for weapons yet.
  Item info (`get_description_full`): Condition line (with % effects) and, for a loaded gun,
  "Loaded: <ammo> - N damage a round, range R".
- NPC guns (`drop_from`, monster.cpp): at the table's chance in working order (wear 0, 1 in 5
  wear 1); otherwise 75% a battered one (wear 2-4), else none. Guards: Mini-14 35% good.
- Fixed: `Entity::fire_weapon` built the attack after spending the rounds (the last round of a
  magazine fired an empty attack) and returned it without the perception/skill adjustments.
  Now `preview_fire()` builds it (also used for the aim panel), fire_weapon spends the rounds.
- Aiming (`f`): `path_selector` with `aiming_gun` draws `draw_aim_info` over the map: gun,
  condition, damage per round (x pellets), range, target and distance; then for each way of
  firing its AP and hit chance (`hit_chance`: 400 rolls of the shot's spread at that distance,
  same rule as launch_projectile's aimed tile, pellets combined, rounded to 5%). Keys:
  `s` snap (0.6x time, 1.6x spread), `f`/Enter aimed (1x), `p` precise (2x time, 0.55x spread);
  `aim_mode` is applied in IACTION_FIRE (variance_mult and action_points).

- Repairs (2026-11-30). Yourself (`Game::repair_gear`/`finish_repair`, workshop.cpp, WORK_REPAIR):
  `a` on a screwing tool (screwdriver, pocket knife) for guns, a `whetstone` (new item: recipe 2
  rocks, hardware stores, outfitter $8) for blades (cut >= bash), a hammering-2 tool (hammer,
  sledge) for clubs and tools (`repair_tool_kind`). Materials: guns scrap metal (1 step) or
  another gun of the same kind stripped for parts (asked; 2 steps, +20%); blades nothing, but at
  `\.`/`..` an anvil (stone or iron) beside you and scrap metal; others scrap metal or a wood
  plank. Skill (mechanics; survival for blades) caps the result: < 3 worn `|\`, 3+ good, 5+ at a
  workbench reinforced. Chance 55 + 8 x skill (+20 donor) - 5 x wear, reinforce 25 + 8 x skill;
  a failure 1 in 4 makes it a step worse; 30/60/90 min (+30 anvil work); practice 6/10.
  Paid: harbor menu `s` smith (`smith_menu`, port.cpp): everything you carry with wear > 0 back to
  `||`; reinforce `++` at military harbors (not clothes) and traders. Price 5 + value x wear x 15%
  (reinforce value x 60% + 25) x faction (guns: military 60%, traders 90%, others 110%; clothes:
  settlers/faith 80%; tools/blades: settlers 70%, nomads 80%; bandits 140% for all), 80% at
  standing 50+. Seed 3 Coldpoint: a `\.` Ruger 10/22 costs $45.
- Items with a condition never stack (`Item::combines`), and wielding one off a stack gives it its
  own uid (`Item::new_uid`): two identical guns used to share a uid.
- Fixed in `Entity::remove_item`: the inventory search returned at the first container with
  contents (anything packed after a water bottle couldn't be removed by uid), and the wielded
  check read `(&weapon == it || uid) == uid` (only worked for uid 1).

- Dragging furniture (`Entity::move_to`): the items on a dragged piece's tile (a crate's contents
  are just the tile's items) move with it, and a pile on a tile it's dragged onto goes to the
  nearest tile it left (before: contents stayed behind, piles vanished into it). Test commands
  `{furn:name,dx,dy}`, `{itemsat:dx,dy}`.

- Smashing (`s`) uses your weapon and strength (`std_attack` + `adjust_with_stats`). Trees
  (tree/pine 80 hp, old oak 150, fruit trees 70; armour bash 2d6+10..14, cut 1d6+4..7, pierce 60)
  fall to a `stump` and drop a log or two and branches; stumps (60) to dirt; boulders (300, bash
  2d6+16, cut/pierce 60: a sledgehammer) to rubble and rocks; heather and fungal trees too. Fists
  do nothing to a tree; a large axe takes ~15 blows, a hatchet many more. `e` still fells trees
  properly (the chop job).
- Naming things: a `permanent marker` (tool; misc goods, behind counters, factory tools, house
  drawers) - `a` with it, pick an item, write a name (empty scrubs it off; 40 chars).
  `Item::custom_name` (saved as `Named:`, copied with the item, keeps it from stacking) is shown by
  `display_name()`, `get_name_full`, `get_name_definite/indefinite/plural` (so "You wield Old
  Bessie."); `get_name()` stays the item kind for every lookup (qualities, counting, shops).

- Special ammo (items.dat, cloned from the base rounds): `5.56 NATO AP/incendiary/hollow point/
  match`, `7.62 NATO AP/incendiary/match`, `9mm AP/hollow point`, `.22 LR hollow point`,
  `dragon's breath` (8 incendiary pellets), plus the old `shotgun slug`. AP: damage x.85, pierce
  x2; hollow point: damage x1.3, pierce 3-5; match: tighter accuracy dice; incendiary
  (`Item_type_ammo::effect`): +8 fire damage on a hit (3 a pellet, armour ignored, folded into the
  hit message) and a fire field where the round stops (`Ranged_attack::target_field`, 2d10+10;
  water puts it out). Ammo pierce now counts against monsters' armour too
  (`Monster::take_damage` divides by `GAME.hit_armor_divisor`, set around the projectile hit).
  Sold on the outfitter tools page: military AP 9mm/5.56/7.62, 7.62 match, slugs; bandits 9mm AP,
  incendiary 5.56/7.62, 5.56 hollow point, dragon's breath, slugs. Veterans drop 7.62 AP 12%,
  bandit riflemen 7.62 incendiary 10%; a gun store group carries AP and hollow points.
  Loot tables now pass `sizeof` lengths (they were hard-coded counts).

- Settlement crates are stocked when their submap is generated (`stock_crates`, port_gen.cpp,
  end of randomize_port / randomize_village): 70% of crates / tall crates get 1-3 (tall 1-4)
  items from `crate_<kind>` item groups (settlers food/tools, military rations/ammo incl. AP,
  faith grain/rags/aspirin, traders goods, bandits ammo/incendiary/lock picks, nomads rope/tarp,
  medics medicine). The contents are the tile's items, so `e` on a crate lists them and taking
  them is theft if seen (`theft_check`). Areas generated before this keep empty crates.
- Storerooms: harbor warehouses (3 in 4) and village warehouses (3 in 4) get a `locked door`
  (`lock_door`). `e` on one from outside (`pick_lock`, workshop.cpp; from an indoors tile the
  door's own signal unlocks it): with a `lock pick` (new tool: bandit outfitter $35, bandit and
  settler crates, house drawers) 8 min, base 55%; with a screwing tool 15 min, base 20%; +8 per
  mechanics, +3 per dex over 10; a lock pick snaps 1 in 8 on failure; success -> closed door.
  WORK_LOCKPICK is witness-checked every turn (`crime_lock` in `property_crime`: theft grudge,
  -20, "X catches you at the lock. "Thief! Guards!"", islanders nearby turn on you). Locked doors
  display as "door": compare `terrain->name`, not `map->get_name`. Test `{survey:r}` counts
  crates/goods/locked doors and puts you outside the nearest locked door (logs its direction);
  wait a turn after it before working (the map re-centres).

- Flotsam (2026-11-30, sea.cpp): a lone floating crate is sea-encounter weight 5 (was 16); a
  wreck leaves 1-2 crates (was 2-4). Hauling one (`haul_flotsam`): 1 in 5 a body, then 40% junk
  (nothing), else salvage 40 / food 30 / fuel 15 / liquor 10 / medical 5 (was even odds).
  Measured by script: 3 of 9 hooked crates were worth keeping.

- Fixes 2026-11-30 (playtest): the GDI font path is built with GetFullPathNameA from
  "data\termfont" (the SDL split had written "data	ermfont" = a tab: "Failed to load default
  font"); start picker rows show the short kind ("military", "nomads") cut to 9, the highlighted
  row the full one, scrolled by `input_scrolling` (worldgen_ui.cpp: a 1-line Window, timeout
  140 ms, pause at each start; plain `input()` in scripted runs) when it doesn't fit; shipyard
  boat descriptions on the class row (col 76) and the note row padded; chart labels try right,
  left, above, below and never cover a known harbor's square; storerooms always locked; cargo
  pay `crates * (value * min(dist, 15)% + 1.5 * dist) + 10` (+25% traders), the fast bonus only
  for trips of 5+ leagues; sea events announce only what you can see (`spawn_seen`/`player_sees`;
  unseen castaways are heard shouting, raiders' motors heard, patrols' hails heard with a
  direction); `e` from the deck hooks bottles/rafts as well as crates within 2 of the hull, `e`
  off the boat takes one beside you, and `g` on a floating crate/bottle/raft takes it;
  `sea_reachable` radius 1 for harbors (3 for landmarks). Storm waves ("A wave slams into the
  hull", `storm_left`) hit any boat - that's not the heavy-seas check. Test command
  `{reach:from=to}` logs seaworthiness, reachability and roughness between two harbors.

### 6.23 People you know, quest givers (2026-11-29)
- `Quest::giver_uid`: the islander you took it from (offer_quest/first-boat quest); the quest's
  `giver_name` is that person's own name (`Game::person`). Not tied to hand-in: anyone of the
  settlement still takes the report. `quest_giver(q)` = the entity if loaded.
- J screen: a-e opens `quest_details` - objective, "From <name>, a settler of X (faction)", due,
  pay, and where the giver is: "<name> is 5 tiles southwest" if loaded and within 2 submaps
  (50 tiles), else "X is N lg DIR" (or "You don't see <name> about"). `c` charts it (the old
  J letter behaviour), `m` marks/unmarks the giver (`quest_mark_uid`: magenta cursor on them when
  in sight, name in magenta in the HUD in-sight list). `h` (all harbors) is now `harbors_list`.
- `Person` (game.h; `people_known` uid -> name, age, known, asked today, last topic): made on
  first need from a hash of the uid (45 names, ages 15-80, fighters 18-55). Talk menu `e) Tell
  me about yourself.` -> `ask_about_self` (islanders.cpp): one of name (until known), age (with
  "remember the world before the Fall" / "born after" by fall_year), their own faction, another
  faction (prefers war/ally/strong relations; bandits count as hated), or yours (if you're not
  of theirs; sour if your standing < -10). Lines per faction kind: bandits sneer and threaten,
  medics kind to everyone, faith preach, military curt, traders talk money, nomads the sea.
  Refusal chance bandits 40, military 30, nomads 25, settlers/traders 15, faith 10, medics 5;
  +20 at negative standing, halved at 40+. Three questions a day each, then "You ask a lot of
  questions." Known names show after the creature in the HUD in-sight list and in the talk
  header ("Vesna, the settler."). Sex: `Game::islander_male(uid, role)` (tiles.cpp) drives the
  sprite (npc_male/npc_female) and the name (`History::random_first_name(male)`); a Person keeps
  it (`Person::male`, saved), others hash it from the uid (settlers 50/50, others 70% men).
  Monsters reload with new uids, so GIVERS / PEOPLE (now `PEOPLE2`, with the sex) are saved
  by the islander's absolute position and re-linked after the monsters load.

### 6.9 UI notes
- HUD: `cuss/i_hud.cuss` (generated by `tools/make_hud.py`), status text built in `update_hud`.
- Inventory: full-window custom renderer (`Player::inventory_ui(single, remove, title)`).
- V list: creatures + items in sight, nearest first.
- Talk `c`: nearest sensed islander; if off-screen, talks directly.
- Worldgen screen: pixel map of the whole world with live history overlay; keys Enter play, `a` +10 years,
  `r` reroll, `l` legends, `p` political, `n` rename (world/factions/settlements/islands/people; chronicle
  text is string-replaced), Esc back.
- Tiles: aliases in `data/tiles_map.txt` (`terrain: name = id[+id...]`, `draw_*` pseudo ids for
  hand-drawn tiles: `draw_pier`, `draw_stone_wall`, `draw_stone_wall_half`). Windows use
  `t_window_enhanced` (plain `t_window` reads as a door in ChestHole).

### 6.24 Runs, load screen, fences, emblems (2026-11-30)

- **Back to the start menu**: death, suicide (`Q`) and save-and-quit (`S`) end `main_loop`; `main.cpp`
  then destroys and placement-news `GAME` (`GAME.~Game(); new (&GAME) Game();`), wipes the screen,
  re-runs `setup_ui()` and `starting_menu()`. Nothing of the old run survives except globals:
  `TILES_MODE` keeps the player's toggle (`tiles_init` runs once; `tiles_ready()`), `SUBMAP_POOL` is
  reset by both new game and load. New per-game state belongs in `Game`, never in a function static.
- **Load screen** (`Game::load_menu`, savegame.cpp): saves on the left; the highlighted one is read
  straight from its .sav by `peek_save` (Worldmap + history + overrides, time, name, then scans tokens
  for `HOME` and `CHART`/`HARBORS`) - nothing extra is saved. Right side: world, "name of faction,
  from settlement", date, charted leagues/% and harbors, home faction emblem, and the chart zoomed to
  what's explored via `draw_chart_pixels(..., cursor=false)`. `d` deletes a save (asks). Text note:
  `Window::putstr_n` goes through printf twice - a literal % in an argument must be written `%%`.
- **Climbing** (`e`): `climbable_terrain` = any "fence" except "log palisade", "wood railing",
  "short stone/wood wall". `climb_target` needs the square beyond free (passable, not another fence,
  no one there); not aboard or swimming. Cost 100 + 3*height AP; fences of height >= 60 can slip
  you back (40 - 3*Dex %, half the time spent). `adjacent_fits` kind 3 counts climbable fences, so a
  lone fence is climbed at once and several ask for a direction. Test command `{ter:name,dx,dy}`.
- **Opening lines** (`Game::opening_lines`): built from your start - place, faction, role, kind;
  a boatless start adds "Without a boat you're going nowhere...". The old "wash up with nothing but
  the clothes on your back" only shows if there's no home settlement.
- **Faction emblems** (emblem.cpp, redrawn 2026-12-01 after the user's reference sheets of
  classical shield emblems: our own pixel versions of the symbols, no lettering):
  `draw_faction_emblem(h, id, px, py, size)` draws a 31x31-grid medallion scaled by whole
  numbers: silver bevelled rim, glossy field, pattern (plain / ring / 12 studs / darker half /
  border band), a 17x17 motif (`X` ink, `o` accent for discs, eyes, gems) with a drop shadow.
  40 motifs (anchor, chevron, crested helm, double axe, eagle, two-headed eagle, wolf, laurel,
  cross, dagger, lion, bow, star, ankh, eye, disc between horns, sunburst, figure with raised
  arms, crescent, winged staff, diamond, owl, crown, peacock, octopus, palm, wheel,
  serpent, trident, thunderbolt, boar, stag, stag's head, running horse, horse's head, hound,
  thunderbird, swallow, ram, serpent staff). Each has 2-3 colour schemes (field/ink/accent from
  `PALETTE`); `nearest_scheme` takes the one whose field is closest to the faction's map colour.
  Pools per faction kind in `pool_for` (military chevron/helm/axe/eagle/wolf..., faith ankh/eye/
  horned disc/sunburst..., traders crown/anchor/peacock..., bandits wolf/serpent/axe/trident...,
  nomads horses/thunderbird/swallow..., medics serpent staff/owl/swallow..., settlers boar/stag/
  palm/peacock...). Filled shapes where line art won't read at 17 px (heads, helm, crown, axe).
  All from an FNV hash of name+id; `design_for` walks factions in order so motifs aren't reused
  while any in the pool are free. Shown on legends faction and settlement pages, the start
  picker, the role screen and the Worlds screen. `emblem_description` -> "a gold owl on blue".
  Test `{emblems:k,copies}` screenshots every motif in every scheme (copies > 1: patterns too).
- **Banners and flags** (terrains `faction pennant` / `faction banner` (wood: logs, rags) /
  `faction standard` / `great flag` (steel poles: scrap metal, rags): solid, see-through,
  smashable. tiles_map `draw_flagpost` (draws nothing) + `standing_object`, so they stand on the
  neighbours' ground. Stone-walled towns' gates and 500+ harbor avenues get standards (spear
  point). Smashing one where a townsman sees (`crime_colours`): standing to min(-25, -40),
  `provoke_islanders`. By size
  (`wall_settlement`, `harbor_banners` in port_gen.cpp): under 150 people a single pennant
  on one side of some gates (1 in 2, under 40 1 in 3; hashed per gate); 150+ a banner either
  side of every gate; 250+ a pair of banners before the harbor office door, 500+ two pairs (an
  avenue, `door + out*(1|3) +- across*2`) and a great flag on a tall pole 2-6 tiles from the
  door whose 2x2 cloth (up and right of the pole) must fly over open ground or water (no
  walls, doors, furniture, banners). Drawing (tiles.cpp `draw_banner`): pass 1 lists them,
  pass 4a draws them after people and boats, so the cloth hides whoever is behind it (north of
  the post; the player too, no see-through - the user wants plain layering); never over
  unexplored tiles (`Canvas::known`). Pennant: short post, small cloth to one side. Banner:
  crossbar, swallowtail, rising half a tile. Great flag: pole 2.25 tiles up, cloth 2.25 x 1.6
  tiles rippling (phase from the turn). Motif scaled onto the cloth (`faction_banner_design`,
  emblem.cpp; shrinking keeps any ink in a block, growing by whole pixels). The faction is
  looked up when drawn (footprint, else the living settlement within 1 lg): a town that
  changes hands flies its new owner's colours, a dead one torn grey rags. Areas generated
  before this have none.

### 6.25 Playtest fixes, 2026-11-30 (second round)

- **Gate guards scale with population** (port_gen.cpp `wall_settlement`): 2 per gate from 150
  people, 1 below that, and under 40 only every other gate has one. Each walled side of every
  village/port submap has a gate, so a hamlet used to get a crowd of guards.
- **Starter (skiff) quests are always doable** (`make_first_boat_quest`): each kind is offered only
  if it can be done here - planks: afford 6 or (island wooded and an axe/afford a hatchet); rope:
  afford 3 or 18 rags, or wooded; bandages: afford 10 or 15 rags; jerky: afford 14; branches:
  wooded; zombies: >= 6 actually on the island. "10 rocks from the beach" is always possible and
  always in the pool. Helpers `Game::island_zombies(island)` (spawns on its tiles + loaded live
  zombies) and `island_wooded(island)` (>= 2 forest/woods/orchard/mangrove tiles);
  `outfitter_price(item, faction_type)` in market.cpp (-1 if not stocked). Regular quests and the
  harbor header ("quiet / troubled by the dead / half overrun") use real zombie counts too.
- **Villages laid out after the coast**: `Submap::generate` now runs the adjacency maps (a sea
  neighbour reshaping the shore) *before* randomize_port/randomize_village/ruin_churchyard/
  wall_settlement, so layouts work around the water instead of having pools carved into finished
  streets and churchyards. Sectors already cached on disk keep the old shapes.
- **Boat gallery removed** (the G "all hulls" screen in the deck editor and `boat_gallery()`).
- **Canvas canopy** deck part (`canopy`, item "canvas canopy", recipe tarp + 3 planks + nails or
  rope, sprite vp_roof, yard $60): aboard, rain/snow don't wet you (spray in rough water still
  does) and you dry as if indoors (climate.cpp). Part keys are `PART_KEYS` = "acdefgimoprstvwz" -
  never a move key (the bunk used to be on h, which moved the cursor instead).
- **Held keys don't answer prompts** (window.cpp `deliberate_key`, used by popup_getkey and
  query_yn): flushes, drops keys in the first 0.4 s and any key still auto-repeating (< 200 ms
  apart). SCRIPT_MODE skips it.
- **Moving encounters sail in from off-screen**: `find_sea_spot_offscreen()` picks water 2-10 cells
  past the view's edge (view_cells, so zoom counts) and out of sight; patrol cutters and merchant
  luggers spawn there (`spawn_sea_monster_offscreen`), luggers steer for you until they've hailed
  (within 40), vanish only past 50. Raiders are now a real bandit ship (`send_raiders(fac)`:
  `spawn_ship(SHIP_BANDIT, nearest lair)` - a skiff hull, rifleman + bandit, boards you via the
  ships code) instead of the 1-tile "raider skiff" monster (still defined; nothing spawns it).
  `spawn_ship` itself now spawns past max(sight, half the view). Drowned still surface close.
  Test `{raid:1}`.
- **Look (x) beyond the zoomed view**: the cursor roams as far as the view would show at the
  smallest zoom (12 px) and the tiles view pans to follow it (`SCRIPT_VIEW` set while looking,
  restored by a guard). Text mode doesn't pan (Map::draw computes sight from its centre).
- **Port screen `put()` uses the window width** (was 80 columns: "117 l", cut-off header). Charts
  menu prices line up after the longest offer.
- **Start menu wipes the screen** each time it's drawn (leaving the load screen left its chart).

---

### 6.26 Playtest fixes, 2026-12-01
- Worlds screen (start menu `l` and `w`, `Game::worlds_menu` in savegame.cpp; replaces the old
  Load screen and Cataclysm II's cuss world screen): saved voyages (`save/saves/*.sav`) and kept
  worlds (`save/worlds/*.map`) in one list, plus "A new world each game". A voyage shows its
  explored chart (never the whole map). Enter loads a voyage / makes a kept world the New Game
  world (marked *, named on the start menu's bottom line, kept between games); `n` on a voyage
  keeps its world as it stands (`save_to_name`) for new games; `c` runs
  `worldgen_screen(world, false)` (Enter keeps the world, no start picker); `d` deletes (save,
  world or both). `l` opens it on the first voyage, `w` on the New Game world. A new game in a
  kept world takes a free name ("Berra 2") so its save and sector folder are its own.
- Harbors face the open sea: `Worldmap::open_sea` (sea joined to the world's edge, lazy mask,
  cleared on generate/load); `found_settlement` only takes a coast tile beside it (a second pass
  allows any sea for an island with no such coast). Before, a pocket of sea shut inside an island
  could get the harbor (a lake harbor; a bandit start's boat stuck in it). Old worlds keep theirs.
  Test log: `lagoon harbors: n`.
- River harbors (2026-12-01): `Worldmap::sea_river` / `river_depth` (river world tiles joined
  through river tiles to the open sea; depth 1 = the mouth, BFS, lazy mask cleared with
  `open_sea_mask`), `navigable` = open sea or such a river. `found_settlement`: where the island
  has a dry bank beside a sea-linked river at depth >= 2 (not on the coast), half the time the
  harbor goes there (nearest the middle). ~6 worlds in 10 get 1-4. Rivers on local maps are now
  `Submap::randomize_river` (port_gen.cpp): a winding channel (deep ~9 wide, shallows, mud, banks
  in the local style) from the middle to the middle of every side with river/lake/bridge (kind 1),
  sea (estuary flare) or a harbor (basin flare) next door; the river's adjacency maps are skipped
  (no more water strips along every neighbour). The harbor carves a matching basin on its river
  side, `harbor_water` makes that side a sea side for piers/`extend_piers` (now also run on river
  tiles), `sea_steps` counts sea-linked rivers as a way out (berths), `sea_reachable` follows them
  (calm) so quests/contracts reach river harbors. Old saves keep cached full-water river
  submaps next to new channels. Test commands: `{rivers:1}` / `{rivers:near}` (census, river
  harbors, depths round you), `{sailout:1|3}` (can a hull that wide get from your boat to the open
  sea on the loaded map). Test log `lagoon harbors:` counts harbors with no navigable water.
- Quest givers: `giver_died` (from `clean_up_dead_entities`) sets `giver_uid = -2`; anyone in
  the settlement takes the hand-in (talk already matched by settlement), J says "X is dead.
  Anyone in Y can settle it.", the Gull's line changes. `find_lost_givers` (each turn via
  `check_quests`): a giver off the loaded map, or lost to a reload (`-3`), is moved/recreated
  (settler/bandit with their name) out of sight inside the settlement when you're there. J shows
  a giver anywhere on the loaded map (was 50 tiles). `settle_people` never removes givers or
  people who told you their name. GIVERS save: -2 / -3 markers. Test `{kill:giver}`.
- `unstick_people` (each turn): a non-swimmer standing on a tile with move cost 0 (deep water,
  wall) and not on a ship's deck steps to the nearest open tile within 8, else drowns. (A guard
  was seen in deep water; cause not pinned down.) The dotted lines beside a boat are a fishing
  boat's net.
- Fences: `e` puts you ON the fence (`player->pos` = fence tile), then "Climb down which way?";
  Esc stays up; a move key from the top climbs down (`on_climbable`, `climb_down`; not onto
  anything solid or deep water).
- Tiles: hand-drawn `draw_boulder` (the tileset gave boulders the rubble sprite).
  `stands_on_ground`: trees (`standing_plant`), `standing_object` (boulder, forge, anvils,
  workbench) and any terrain whose alias starts with t_dirt/t_grass/t_sand (rubble, low walls,
  graves, fences; not flowers/ash/dry grass) draw over `ground_under` (sides weigh double;
  water when water is most of what's round it, and the water then joins up under it) and
  skip their own ground layer. Non-plants get their ground seasoned in pass 1 and are left alone
  in pass 2b (no green boulders).
- Women: ChestHole has one body (short blond crop). `draw_bob_hair` adds a chin bob after the
  clothes, before hats and wielded items (`headwear_tile`); every woman, the player too, gets
  `overlay_female_mutation_PRETTY` (lashes, lips).
- Jobs belong to people, not places (`offer_quest`): only the islander who gave you a job says
  "You've still got my last job"; storyline chapters and the skiff job never block work; a
  settlement has at most 2 of your jobs open and gives 2 a day (`quest_taken_day` = day*4 +
  count); the 5-job cap counts regular jobs only. Talk `c` hands in every finished job of the
  place at once, labelled by whose it is ("About Ezra's job", "Tell <leader> it's done").
- `f` with no gun in hand: draws one from the pack (a loaded one first; asks), else "You've no
  gun to fire." Sheathing no longer says "You pick up ...".
- Nails weigh 5 per 100 (were 25: more than a plank). Opening lines say you're new here (why you
  don't know anyone). Start picker key hint shortens to fit the panel.

## 7. Keybindings (data/keybindings.txt)

Movement hjklyubn / numpad / arrows; `.` wait; `,` pick up; `o` open; `C` close; `s` smash; `e` interact;
`E` eat; `x` examine cursor; `X`/`;` look; `g` grab; `i` inventory; `d` drop; `w` wield; `W` wear;
`T` take off; `a` apply; `R` read; `r`/`(` reload; `t` throw; `f` fire; `F` fire mode; `-`/`+` scroll log;
`M`/`:` sea chart; `L` legends; `P` port; `J` contracts; `v` boat guns; backtick toggles tiles;
`z`/`]` zoom in; `Z`/`[` zoom out; `V` list around; `c` talk; `&` craft; `*` construct; `B` boat editor;
`$` sleep; `|` wait menu; `H` helm; `@` status; `K` skills; `S` save+quit; `Q` quit; `D` debug (test).
Adding an action: enum in keybind.h + name in keybind.cpp `interface_action_name` + binding line +
case in game.cpp. Rebinding a key already bound logs a debugmsg at startup.

---

## 8. Save format (`save/saves/<world>.sav`, `SAVE_VERSION` 1, text, tokens)

Order: `SNAKESKIN_SAVE 1` / world data (`Worldmap::save_data`) / history (`History::save_data`) /
overrides (`OVERRIDES`, `FOOTPRINT`, optional `LANDMARKS`, optional `START island settlement`) / `GAME 1` / time / uids / player (name, pos,
stats, skills, traits, inventory...) / cash, last_port, nav_target, weather / contracts / standing /
`GRUDGE` / `HOME` / `STORY` / `TRIBUTE` / monsters around you / `BOARDS` / `MARKETS` / `GOALS` / `VISITED` / `SEARCHED` (ruins) /
`CHART` (run-length) / `HARBORS` / `MEMORY` / optional `MEMFURN` / `PAINT` / `DECK` / `QUESTS` / optional `PICKED` /
optional `CLIMATE weather until band (heat wet clock) x7` / optional `FLEET` / optional `BUILT` /
optional `YOURS` / optional `LIVE world_season live_events nstale tiles...` / optional
`GRAVES n (x y inscription)...` / optional `BURIED n (x y turn)...` / optional `PRACTICE` /
optional `MENDING` / optional `GIVERS n (x y marked)...` / optional `PEOPLE2 n (x y known age male name)...` (old `PEOPLE` loads) / `END`.
- Strings: `save_str`/`load_str` (spaces -> `|`, empty -> `~`).
- Optional/late blocks are tag-peeked so older saves load. Peek with `in >> std::ws; in.peek()` on the
  tag's first letter - NOT tellg/seekg: on Windows text-mode streams the seek-back drifts and corrupts
  the next read (cost one broken load already). Keep new blocks optional or bump `SAVE_VERSION`.
- Rebuilt on load (not saved): job boards' derived data, wake, `Hist_island::second`, history markers,
  roughness. Load puts the player at the helm with throttle 0 if aboard.
- World files (`SAVE_DIR/worlds/<name>.map`, written by Create World / world menu) end with
  `SNAKESKIN_HISTORY` + history + overrides.

---

## 9. Known issues / backlog (as of 2026-11-28)

- Coastlines are hard to read from the chart: beach world tiles are mostly sand locally; the boat runs
  aground often near islands. Candidate fixes: show beach/shallows on the pixel chart at close zoom,
  shallow-water warning, or a lookout hint when land is within N tiles ahead.
- Early cargo pay generous ($131 for 21 lg in ~30 game min vs 1h54m deadline); deadlines loose.
- Combat retune untested in play (people much stronger now); zombies not retuned.
- Landmarks + retrieval quests are untested in live play (generation, chart, save/load verified).
- One-target actions and the rename screen compile but were not exercised in game.
- Long voyages may be empty; sea event pacing untested over long trips.
- Live history (6.19) changes the world each season; raids and wars happen off-screen (no
  attack fleets you can see sailing in yet; ships of warring factions do fight when they meet).
- Played through by script (2026-11-28): settlers arc to the colony, bandit arc to the captured harbor
  (luggers sunk, tribute, hits), nomad storm belt + haven. Shortcuts used: teleport for long sails,
  spawned targets for culls/hits (the local dead were too sparse / the harbor's people gone).
- Still untested live: robbing a lugger alongside by sailing up to her (only via `D l`), hauling the
  crates a sunk lugger leaves, finale tiles inside the player's 13x13 map (skipped, stay stale),
  islanders reaching beds through doors in every layout.
- Night theft verified by script: an awake free guard within 6 tiles catches you; the sixth theft turns
  the faction hostile and the guards open fire.
- Biomes: harbors/villages keep their own layouts whatever the biome; deep forest and dense pine cut
  sight to a few tiles (intended, untested for fun); no biome-specific creatures or weather yet.
- Luggers' owner (`merchant_faction`) isn't saved: after a reload a lugger has no owner (no standing hit).
- Ships: played by script - hailing crews, killing a fishing boat's crew and stripping her, bandit
  crews shooting and boarding, angry ships fleeing, crates hooked with e. Not seen live: a patrol
  crew's guards fighting it out, sinking a big trader by gunfire alone. Ships don't fight each other;
  no sea traffic on the chart/minimap.
- Combat balance (2026-11-28): ranged criticals 1.2-1.8x (was 1-2.5), headshots 2-3x (was 3-5);
  7.62 damage 30 (was 44), 5.56 26 (was 40); Gunman starts with a Ruger 10/22; FAL drops 25%,
  Mini-14 35%. Starting roles hold their gun (else best melee weapon) in hand.
- Hitting an islander or bandit turns everyone of theirs within 40 tiles (sleepers too); the
  is_islander check is made before the hit makes him angry (it wasn't, so bandit camps never heard).
- No mainland expedition / endgame beyond the faction arcs.
- Legacy Cataclysm II screens remain (title banner, crafting menu, some 80x25 layouts).
- "smoke zombie shoots the guard for 0 damage" oddity; trees cast shadow stripes on water.
- `--dump-world` writes into the repo root (worlddump*.txt are untracked noise).

---

## 10. User/assistant memory

The user's auto-memory (outside the repo) records: Snakeskin vision + milestones
(`snakeskin-boat-roguelike`), show art drafts early, examine text is flavour. Do not store secrets.
