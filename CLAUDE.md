# CLAUDE.md - Snakeskin technical handoff

Audience: Claude (Claude Code agent). No human developer works on this code.
This file describes the CURRENT state; `docs/HANDOFF.md` is the older chronological changelog (cp1252,
milestone by milestone) - consult it only for history/rationale.
Last consolidated: 2026-11-28 (HEAD at time of writing: `8feb87e` + this file).

---

## Folder layout (since 2026-12-19)

- `src/` - all C++ sources and headers, plus `snakeskin.rc` (the icon resource). File names in
  this document (`game.cpp`, `tiles.cpp`, ...) mean `src/<name>`; patch scripts must use `src/`.
- Top level - what the game runs from (it loads by relative path from its working folder):
  `snakeskin.exe` / `snakeskin_dev.exe` / `snakeskin_sdl.exe`, `data/`, `data_crazy/`, `gfx/`
  (tileset, `gfx/icon/`), `cuss/` (UI layouts), `save/`, SDL DLLs, `window.cfg`; plus the build
  files (`Makefile`, `Makefile.Windows`, `Makefile.emscripten`, `build.bat`), README, LICENSE,
  this file.
- `docs/` (notes, `HANDOFF.md` changelog), `tools/` (run.ps1 test harness, Python helpers),
  `web/` (Emscripten shell), `objwin/` `objsdl/` `objweb/` (build output), `testout/`.
- Makefiles compile `src/%.cpp` into `$(ODIR)/%.o`.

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
  - Anything new that can be seen (an item, terrain, furniture, creature, field, construction)
    must also look right through the camera (camera.cpp, 6.29): check `classify`, `PROP_NAMES` /
    `prop_box` / `prop_cell`, `look_for` (creatures) and `item_decal` (items on the ground), add
    what's missing, and verify with a scripted `{photo:..}` (and `{aim:0,-12}` for things on the
    ground) before calling the work done. Part of the job, not a follow-up.
  - Visual fidelity matters: use real tileset sprites where they exist, else make the picture out of the
    tileset's own art (tools/add_sprites.py, 6.42). No pictures drawn pixel by pixel in the game's code.
- Work style the user expects: implement, build, verify in game with screenshots, commit with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. One folder: work and commit in
  `snakeskin\Deadwater`, and push to GitHub (`git push`) only when the user asks. Keep `docs/HANDOFF.md` changelog appended
  (optional now that this file exists; update THIS file when architecture changes).

---

## 1. Build and run

- Toolchain: WinLibs GCC 16 (its default is C++20; the makefiles pin gnu++17, what the Linux build's GCC 11 uses). Not on PATH by default; prepend:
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
- Launcher and published builds (2026-12-27): `launcher/snakeskin_launcher.py` (Python + tkinter,
  standard library only; class `Game` = files, `run_window` = the window; tests:
  `python launcher/test_launcher.py`). It lists the GitHub releases `build-N`, installs
  `snakeskin-<windows|linux>.zip`, keeps the version before in `<game>/.launcher/previous`, backs up
  `save/` into `<game>/backups/`, and never touches the names in `YOURS`. A folder with `.git` or
  `src/main.cpp` is source: it can start the game there but won't install over it.
  `.github/workflows/build.yml` makes the builds: every push to master that touches the game or the
  launcher publishes a release. `tools/package.py` packs a zip (`build.json` says which build) and
  plays a few turns of it before it can be published. Commit subjects become "What's new", so
  write them for players. Crash logs from a published build: get the exe with line numbers from
  that run's `windows-debug` artifact (kept 90 days) and pass it to `tools/crashlog.ps1 -Exe`.
  To pack the launcher here: `python -m PyInstaller --onefile --windowed ...` as in the workflow.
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
- Browser (WebAssembly): `Makefile.emscripten` builds the SDL2 backend with Emscripten into
  `dist/` (index.html from `web/shell.html`, snakeskin.js/.wasm, snakeskin.data = data/ gfx/
  cuss/ preloaded), a static folder any web server can serve. `source <emsdk>/emsdk_env.sh;
  make -f Makefile.emscripten -j4` (`serve` target: python http.server on :8000). The
  `__EMSCRIPTEN__` paths in catacurse_sdl.cpp: fixed 960x640 canvas (the page scales it, SDL
  maps the mouse back), `plat_wait`/`plat_sleep` are `emscripten_sleep` (Asyncify: the blocking
  `getch` loop hands control back to the browser), no window.cfg, no exit on SDL_QUIT, no
  message box. Saves: `web/pre.js` mounts IDBFS on `/save` (SAVE_DIR `./save`, cwd `/`), reads it
  before main, writes it every 5 s, on hide/pagehide and on exit. Progress since the last `S`
  is lost if the page is closed, as on the desktop.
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
  ships, climate, map shift...; `Perf_timer` in game.cpp). `{wxstats:hours}` runs the weather
  forward (clock restored) and logs how often each weather came up per season. `{lapseshot:name}` saves
  each frame of the next time lapse; `{sightcheck:n}` compares n random `in_sight` answers with
  `line_of_sight`; `{chart:label}` counts charted and outlined leagues.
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
  the map like sailing, boat comes along if aboard), `t` skip N hours (480 = a season; the weather
  is then whatever is overhead), `w` set the weather 0-7 (clear cloudy fog drizzle rain thunder snow blizzard; snow
  only where the air is at or below freezing).
- Playing through by script (what worked): a scratch `play.ps1` that loads a save, plays keys, saves
  (`{esc}{esc}{esc}Sy`). Hunting from the deck: `.....v~{esc}` repeated (with nothing in sight Enter does
  nothing and the aim cursor stays open - the Esc closes it). Going ashore: `H`, a direction, `y`.
  Talking: `c~dy{esc}{esc}cdy{esc}{esc}` covers both the cursor case and the direct-talk case. A
  creature list from `{map:..}`: `Z` hostile, `p` other. log.txt shows creatures on the map, pending
  spawns, and world zombie spawn totals.
- New game in scripts: title `n`, settings `~`, worldgen `~` (opens the start picker), picker `~` (cursor starts on
  the island-0 settlement, NOT the top: send `k` x60 first for absolute positions), role screen `~`.
  `--new` does `n~~~~` with the name Test. Test mode (`--test`) generates the same world for a seed as
  normal mode. The `home` line in log.txt names the start settlement, faction kind and story chapter.
- `c` (talk) goes straight to the menu when the nearest islander is off-screen (e.g. aboard at the
  helm), else opens a cursor (then Enter). Script accordingly.
- Headless world inspection: `--dump-world`, then `python tools/render_world.py worlddump_color.txt out.png 3`
  or a land/sea mask from the `== altitude` layer of `worlddump.txt` ('~' = sea).
- `tools/tile_audit.py out.png` renders every terrain/furniture/monster/field/item with its tile. It reads
  names from the data files; the game knows better: `{letters:1}` checks every pool, and log.txt's
  `letters drawn:` lists what a run really drew as a letter (names made in play, like corpses).
- Screenshots: crop with PIL in the scratchpad; Read the PNG to view.

---

## 3. Editing conventions and pitfalls

- Large edits: write a Python script in the scratchpad that does exact `str.replace` with `assert a in s`
  guards, run it via PowerShell. Use raw strings (`r'''...'''`) or the Edit tool when C++ contains `\n`
  escapes (non-raw Python turns `\\n` into a real newline otherwise). After a failed partial patch,
  check which replacements already applied before re-running.
- `docs/HANDOFF.md` is cp1252: read/write with `encoding='cp1252'`; the Edit tool refuses it.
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

- World map: `WORLDMAP_SIZE` (a variable, 165-450, normally 255; 6.0) world tiles ("leagues") a side; must be a multiple of `SECTOR_SIZE` 15.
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
| `starts.cpp/.h` | Start picker rules: `start_difficulty` (kind base + location reasons), `start_blurb`, roles table (`start_roles`, 4-7 per kind: stats/skills/kit/cash), `Player::apply_role`, `Game::faction_start` (money, standing, boats, known harbors), `START_CHOICE` |
| `bandits.cpp` | `gang_friendly_at`, merchant luggers (`spawn_merchant`, `merchant_tick`, `rob_merchant`, `merchant_sunk`), `demand_tribute` |
| `burial.cpp` | Churchyard burials (`burials_tick`, `burial_turn`, `burial_plot`), headstones and grave robbing (`grave_interact`, `finish_dig_grave`) |
| `live_world.cpp` | History in play: `season_tick`, `world_turn`, `world_changed` (map, people, voided work) |
| `story.cpp` | Faction storylines: targets, `make_story_quest` (5 chapters x 7 kinds), `story_offer`, `track_story` (QUEST_REACH), `story_chapter_done`, `story_finale` |
| `camera.cpp` | The camera: `render_photo` (first-person ASCII raycast of where you face), `draw_photo`, `take_photo`, `photo_album`, `use_camera`, photo save lines (6.29) |
| `crashlog.cpp` | Crash and freeze logs (`crashlogs/`), section 6.37 |
| `testmode.cpp` | Scripted-run report (`Game::script_report` -> log.txt) and `{map:..}` dump (`Game::script_command`) |
| `ships.cpp` | Ships about their business: vessels with crew on deck - `ships_tick` (spawn, sail, carry crew, board, despawn), `spawn_ship`, `ship_tiles`/`ship_covering`/`ship_at`, `ship_hostile`/`crew_enemy`/`faction_of`, `ship_provoked`, `ship_talk`, `ship_interact` (strip), `ship_hull_hit`/`ship_sink` |
| `drawn.cpp` | The hand-drawn tiles in `gfx/drawn.tiles` (6.44) |
| `custom.cpp/.h` | What was made in the world editor, `data/places.dat` (6.47) |
| `looks.cpp`, `settings.cpp` | The player's looks (tables, drawing); the settings screen and `settings.cfg` |
| `climate.cpp` | Weather fronts (`Sky`, `weather_tick`, `weather_now`), air temperature, body heat/wetness per part (`body_tick`), cold/heat damage, HUD line (`climate_hud`) |
| `fuel.cpp` | Diesel: tanks, burn, cans, the harbor's fuel dock, siphoning (6.40) |
| `traps.cpp` | Traps you build: `trap_step` (who steps in, effects, faction attack), `trap_interact` (`e`: reset, bodies, cover, stakes, light, take apart), `trap_tick` (fire trenches), save/load, `trap_report` (6.35) |
| `plants.cpp` | Wild fruit: `fruit_season`, `is_tree_name` (everything `e`/construction can fell), `harvest_plant`, `plant_picked` |
| `market.cpp` | Commodity market, `price_factor` (per faction type), outfitter `WARES` + `ware_price` specialties, `item_value` |
| `cargo.cpp` | Cargo crates mirrored as inventory items |
| `quests.cpp` | Islander quests (`make_quest`, `make_first_boat_quest`), talk menu (`talk_to_islander`), `quest_event`, `check_quests` (retrieval item placement), `count_items`/`take_items` (charges + container contents) |
| `islanders.cpp` | People hostility (`Monster::is_enemy`), `faction_at`, `meet_islander`, grudges + `grudge_text`, `provoke_islanders`, rumours (`islander_rumour`) |
| `history.cpp/.h` | DF-style history sim: factions, settlements, islands, figures, events, wars, raids, colonies, nomad moves, bandits; `pick_island`, `found_settlement`, `settlement_near`, `resettled`, `link_islands`, `island_threat`, save/load |
| `worldmap.cpp/.h` | Worldmap: terrain grid, sea chart UI (`get_point`), chart state hooks (`chart_known`, `chart_harbors`, `charted`), roughness, save/load incl. overrides/footprints/landmarks |
| `worldmap_generate.cpp` | Worldgen pipeline (section 6.1), `separate_mainland`, `compute_danger`, `place_people`, `island_threats`, `advance_history` |
| `landmarks.cpp` | Abandoned places: kinds table, `place_landmarks`, `landmark_monsters`, `landmark_at`, `landmark_name`, `landmark_danger_word` |
| `world_params.cpp/.h` | World settings: table, presets, save line, `WORLDMAP_SIZE`, loot copies (6.0) |
| `worldgen_ui.cpp/.h` | Settings screen, worldgen screen (pixel map + live history), legends browser, political map, rename screen |
| `navdraw.cpp/.h` | Pixel nav rendering: `world_pixel()`, `Pix` primitives, `draw_chart_pixels()` |
| `navgame.cpp` | `draw_pixel_minimap()`, `reveal_island()` |
| `fishing.cpp`, `routines.cpp` | Fishing with a rod; what townspeople do all day (6.48) |
| `townwork.cpp`, `townlight.cpp` | The work they really do, stores, building; lamps and lit windows (6.49) |
| `survey.cpp` | What you've seen built, league by league, for the chart and minimap (6.46) |
| `tiles.cpp` | Tileset loading (`tiles.idx`), alias lookup (`data/tiles_map.txt`), multitile joining, tiles view (`draw_tiles_view`), `draw_vessel`, `draw_pier_tile`, `draw_ground_tile`, paper dolls / NPC looks, zoom, boat gallery |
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

### 6.0 World settings (world_params.cpp, 2026-12-23)
- `World_params` (int per `World_param` + seed) lives on each `Worldmap::params`. Table
  `WORLD_PARAM_DEFS` (key, name, lo, hi, step, normal, foot-of-screen text): size 165-450 step 15,
  land, heat, rain, years, factions, bandits (indices into range tables), calm, dead (not the
  mainland), trouble (sea encounters), season (days), loot, isles (noise frequency), shape (scattered /
  chains / ring / clusters), coast (depth of the mainland, % of the side). Normal values must draw no
  extra `rng` and leave the land as it was (check with `--dump-world`).
- 20 ready-made kinds (`world_preset`, NUM_WORLD_PRESETS). `--set kind=7` picks one in a test.
- `WORLDMAP_SIZE`, `DAYS_IN_SEASON` and `WORLD_RULES` are globals set by `Worldmap::make_current()`
  (called by generate, load_data, and the Worlds screen, which holds two worlds at once). Never use
  them for static arrays or cache them across worlds. `tiles`/`biomes` are `World_grid`s.
- Scaling with size: flotillas, gangs and late arrivals with the side; lairs and landmarks with the
  area; danger rings with the side (x calm), except that past the normal size the calm
  grows only a fifth as fast (`calm_scale`, 63 lg at 450; the user: a starter boat shouldn't go
  everywhere) and the heavy seas take the room. A* grids are on the heap (a big map overflowed the stack).
- Seed: letters and numbers, up to SEED_LETTERS (`seed_text`, hashed into `params.seed` by `set_seed`;
  plain numbers stay what they were; upper and lower case are the same; `seed_label()` to show it;
  saved as `seedtext_XXXX 1`). Typed, else `--seed` for the first world, else rolled (`roll_seed`, 8 letters). `seed_dice(salt)` /
  `free_dice()` bracket generate, set_start, advance_history and the random name (caves come from
  the name). `rand()` differs between Windows and Linux/web, so a seed only repeats on the same kind of build.
- Saved as one line after the name: `WORLD_SETTINGS n key value...`; missing = all normal, unknown
  keys skipped. New settings: append to the enum and table.
- Screen: `world_settings_screen` (worldgen_ui.cpp), CDDA "Create World" style (the user's pick):
  name, kind of world (`world_preset`), seed, two columns of sliders, `f` finish, `r` reset, `a`
  randomize, Tab other column. Esc on the finished world returns to it. It replaced the
  name popup (still shown if a world was renamed to something unusable).
- The finished world, the political map and the start picker share a `World_view` (`VIEW`, zoom
  1/2/4/8): every tile <-> pixel conversion goes through it. Arrows or numbers scroll, `+ -` / `[ ]` / `z`
  or the wheel zoom, drag pans (`view_key`, `view_mouse`, `view_input`; the picker only zooms and
  follows the start picked). Names from zoom 2 (`draw_view_names`), the place under the pointer in the panel.
- Storylines: `story_pick_targets` looks at any distance if nothing lies in the usual range (settlers:
  then a ruined island too). Medics need a landmark, which a small crowded map may not have.
- Tests: `--set size=450,land=30` (run.ps1 `-Set`), `{storycheck:1}` (targets found per faction kind),
  `{lootcount:1}`, `{seachance:1}`.

### 6.1 Worldgen pipeline (`Worldmap::generate`)
1. `generate_landforms` (fbm noise + ridges; mainland band on one random edge; sea level = 80th percentile
   of open-sea elevation; region noise weight 0.08; home island bump near centre; stores `COASTLINE[along]`).
2. `separate_mainland`: mainland = land within `COASTLINE+0.5` reached from the edge; other land within 4
   tiles of mainland sinks (channel); islands opened with radius-2 disc (removes spits/necks < 5 wide;
   islets that vanish entirely and are <= 16 tiles are kept).
3. `find_islands` (reroll up to 60x until home island is 40-300 tiles and not mainland). Ids: 0 home,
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
  #1-2 (sometimes #3) bandits, rest `civil_type()`: the peoples this world has (`World_params::mix`, 6.41), each once first, then by
  weight (settlers 28, military 18, faith 15, traders 15, nomads 13, medics 11, machinists 14). Each lands from a random point (spread).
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
| machinists | engine levels 3-4, tuning, engine work 70%, motors 55%; tools and metal 70% (6.41) |
- Names/titles per type in `faction_name()` / `title_for()`; NPC guard looks per type in tiles.cpp.
- Place names (history.cpp): settlements `PLACE_WHOLE` 1 in 6, else `PLACE_PRE`+`PLACE_SUF`; islands
  40% `REAL_ISLANDS` (real world), else prefix/surname + `ISLAND_KIND`, `ISLAND_SUF`, `ISLAND_WHOLE`.
  `join_name` drops ugly joins. Lists: ASCII, <= 20 chars; no bare common words ("Man", "Rum"): the
  rename screen and legends match names as substrings of the chronicle.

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
- `Game::chart` (a `Chart_mark` per world tile: none, seen, outline), `known_harbors` (set). The user:
  don't show islands you haven't explored. Start: what's in sight, plus your harbor's name. The chart fills only with what has
  been in your line of sight (`look_round`, 6.49). Whatever you're told or buy (purchases,
  rumours, a castaway's home: `reveal_chart(c, r, true)` -> `reveal_island(id, 2)` for every touched island, never
  mainland) is an outline: water and shoreline (`chart_pixel`, `is_shore`), dark inside; when it's about one
  spot (r <= 3) that tile counts as seen. `charted()` = either; `seen()` guards terrain, ruins, landmarks,
  the panel and `/` search. Saved as `CHART` runs (either) then `OUTLINE` runs; old saves are all seen. Jobs (cargo, quests, story)
  outline nothing (6.45): `mark_place(s)` knows the harbor, and sees the one tile of a dead one; `mark_spot(p)` sees one tile.
- Chart shop `n`: 15 lg, 35 lg, faction harbors, all harbors (traders), bandit nests (military/traders),
  `i` single island chart (10-70 lg, price 15 + size/6 + d/2), `r` nomad sea-roads.
- Nav: `nav_target` (settlement) marked via J/chart Enter/jobs; `nav_heading()` = "Name N lg DIR"
  (straight line). No route computation exists anymore.
- Weather on the chart (`w`, off by default, only with a weather radio: 6.45; `chart_turn`): `Sky::at` over the whole map, the weather under
  the cursor and the drift in the panel; text mode shows rain and worse as CDDA's `8`.
- Pixel chart (`draw_chart_pixels`): zoom 3/6/12/24 px per tile (`CHART_ZOOMS`, `z` or the wheel); black =
  uncharted. Its look and its marks: 6.46.
  Harbors whose people attack you on sight (`Game::attacks_on_sight`: bandit gangs unless you're a
  bandit on > -20 with them, others at standing <= -40) get a red cross, on the minimap too; the
  cursor panel says "attack you on sight" / "wary of you (n)" / "neutral (n)" / "friendly (n)".
- Pixel minimap (`draw_pixel_minimap`, HUD element `draw_minimap` blanked then overdrawn): ~40x36 tiles
  at 4 px, sub-tile smooth scrolling.

### 6.6b Time, speed and held keys (2026-12-29)
- **Time lapse** (`Game::time_lapse`, end of each turn): anything of a minute or more (waiting, sleeping,
  building, reading) plays out in 0.5-6 s with clock, light and people moving; the turns are the same. Any
  key skips, Esc stops (not reading or reloading). Scripts get six frames.
- **Held keys**: `release_held_keys` after the boat, the sea and the ships have moved: any new message, a
  wound or an enemy newly in sight calls `unhold_keys`, which ignores that key's auto-repeats
  (`held_blocked`) until it's pressed afresh. Only aboard.
- **Shots** (`animate_projectile`): the scene is drawn once, then the bullet moves over it by the clock,
  sharing `SHOT_MS_A_TURN` between all the shots of a turn. Never redraw everything per step.
- **Speed**: `Sight_scope` (per-turn cache of what blocks sight, `Map::in_sight`) and `Entity_index_scope`
  (creatures by tile) are valid only while nothing moves or changes: open them round a read-only
  pass. Submaps come from a spare pool. Ten-gun fight, zoom 12: 1,180 -> 21 ms/turn; drawing 19 -> 6 ms.
- Real windows can be tested unseen: a desktop of their own (CreateDesktop) and posted messages.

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
- Drawing: `draw_vessel`, 6.42.
- Guns fire from their own deck tiles. Paint 1-7 (items "tin of X paint").

### 6.7b Rafts and buying a boat (2026-12-14)
- `BOAT_RAFT` (= 4, appended to `BOAT_CLASSES`; `NUM_BOAT_CLASSES` stays 4 = what yards build):
  hull 25, hold 2, no mounts, length 3 beam 1, move cost 95. Construction `log raft` (harbor:
  6 logs, 4 rope, cutting 1, 180 min, `needs: raft` = a water tile and no boat) ->
  `Game::launch_raft` (berth within 8 of the spot). Drawn from
  `sk_raft_bow/mid/stern`, no helm sprite. Shipyards won't upgrade a raft (trade it in). Anything that sums
  class numbers must use `boat_rank(cls)` (raft = 0): seaworthiness, board range, tribute, yard
  work prices.
- `buy_boat_menu` (shipyard `y` with no boat): used skiff $350 (`boat_price`), the other
  classes at list price, x the yard's standing %. The skiff job's reward when you already own a
  real boat is $150 instead (a raft is replaced by the Gull). Test commands `{cash:n}`,
  `{goto:shore}` (dry tile beside deep water).

### 6.7c Castaway starts (2026-12-14)
- The start picker also lists ruins (`castaway_site`, starts.cpp): a dead settlement on a
  non-mainland island with nobody living on it, the lowest-index ruin per island, >= 2 wooded
  world tiles and a beach, a living non-bandit harbor within 45 lg. Shown as "castaway"
  (base difficulty 3 + the usual location reasons). `set_start(ruin)` works as for a harbor.
- In play: `home_settlement` = the ruin, `home_faction` = -1 (so `home_kind()` = -1:
  `start_roles(-1)` = Deckhand / Woodcutter / Beachcomber, all survival >= 1 and a knife or
  hatchet; $3). You start on the island's beach tile nearest the ruin; `castaway_wreck`
  scatters 2 logs, 2 rope, 6 rags, 3 planks, 2 water, 2 jerky and a lighter round you;
  `castaway_harbor` (nearest living non-bandit harbor) is known and named in the opening.
  Raft = 6 logs (2 + four trees) and 4 rope (2-3 + one from the rags).

### 6.8 Economy and quests
- Contracts: pay = crates*value*20% + dist*crates + 15 (traders +25%); deadline = dist*TURNS_PER_LEAGUE*2
  + 1h; fast bonus +20%; missed deadline = interest, then theft (6.28). Hold mirrored as items (`cargo.cpp`).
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
  Enter -> `role_screen` (a-g role, n name, s sex, w season: summer Easy / spring Normal / autumn
  Hard / winter Brutal; `START_CHOICE.season`, the game clock starts in it) ->
  `Worldmap::set_start(s)` (a world someone has lived in: `settle_start`, see 6.26): `start_island`, then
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
- Roles (2026-12-17): 4-7 per kind, counted by `sizeof` in `start_roles` (new ones appended, so
  saved `home_role` indices hold). Added: Miner (settlers, nomads: pickaxe, flashlight),
  Photographer (faith, traders: camera, $20, Speech 2), Smith (settlers, military: hammer, tongs,
  2 steel bars, Mechanics 3), Sapper (military: shovel, rope, flashlight), Burglar (bandits: lock
  pick, screwdriver, pocket knife), Trapper (settlers, nomads: short bow, 20 arrows), Cook
  (settlers, medics: pot, pan, lighter, jerky), Tailor (faith, traders: sewing kit, rags, wool
  blanket), Grave robber (bandits: shovel, crowbar), Diver (traders, nomads: wetsuit carried -
  a kit name starting `^` goes in the pack, not worn - and breath 120 not 80: swim.cpp
  `BREATH_MAX` via `Game::role_is`). The role screen's key hint follows the count; `kit_list`
  shows bundled ammo as rounds ("20 wood arrows").
- Selling photos (camera.cpp `photo_price`/`sell_photos`, harbor menu `p` when you have any,
  any role): a print of a place 12+ lg from that harbor, $6 + d/4 (d capped 120), x2 for a
  landmark tile or the mainland, +5% per Speech; once per harbor per 3x3 block of leagues
  (`photos_sold`, optional save block `SOLDPHOTOS` after PHOTOS). The photo stays yours.
  `Photo::wx/wy` = world tile taken on (photo save line ends `L wx wy`; older photos -1 =
  "nobody can say where it is"). Seed 4: Quarantine photo sold at Rustgate for $28.

### 6.11 Bandit play (bandits.cpp)
- Genus `bandits` friendly to the player iff home kind is bandits and standing with the gang at that
  spot (`faction_at`, else your own gang) > -20; then `is_islander` is true (talk, HUD green). Lair gate
  posts spawn `bandit rifleman` instead of `guard`.
- Merchant lugger (2026-12-14): now a real ship (`spawn_merchant` -> `spawn_ship(SHIP_TRADER, s,
  close, lugger=true)`, cutter hull, settler + guard; `Ship_info::lugger/hailed/sighted`). She
  sails in from off-screen ("standing toward you" when first seen), steers for you while you're
  aboard within 40 (bandits: runs within 14), and `lugger_hail` pops up only once she's seen and
  alongside (hull distance 2; bandits 1): water, bandages, MG rounds (if mounted), `t` her goods
  (outfitter of her home), `r` rob (she turns angry and runs). No hull patch. The old sea.cpp
  "trader's lugger" popup encounter now spawns one too. Old notes on the monster version follow.
- (old) Merchant lugger (monster `merchant lugger`, genus the sea, never hostile; `merchant_faction[uid]` =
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
- One climate for the whole map (user, 2026-12-29): the `temperature` layer, `t` below, no longer follows
  latitude. It's noise (1/38) saying which country grows where, and only picks biomes; the real
  mean is `World_params::mean_temperature()` (15 + heat) everywhere, which `get_temperature` returns.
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
- Weather: clear, cloudy, fog, drizzle, rain, thunderstorm, snow, blizzard, as fronts that drift over the
  whole world like CDDA's (user, 2026-12-29). `Sky(params, turn).at(x, y)` is 3D noise (along the wind,
  across it, time) from the seed and the clock alone: nothing to save, the same for everyone, any turn
  can be asked for. The wind has one direction per world, 8 lg/h plus a sway. `share[season]` says how much
  of the time each kind gets (`Ranks` turns that into thresholds), blended between seasons, times
  the rain setting; fog is a second noise, thicker at dawn. `weather_tick` takes what's overhead once it has
  lasted 5 minutes; `weather_until` only holds a weather set by hand (`{weather:n}`). Measured
  (`wxstats`): drizzle+rain+thunder ~11-17% of hours. Rain becomes snow and thunder a blizzard when the
  base air is <= 0.5 C. Sea storms (`storm_left`) and fog banks (`fog_left`) override it. Messages
  on change ("It starts to rain.", "Fog rolls in."...). Light cap (sight): fog 5, blizzard 6, thunder
  12, rain 16, snow 18, drizzle 24.
- Air: the world's mean temperature (the same everywhere) + season (+-9 C sine, peak
  midsummer) + hour (+-4, peak 15:00; halved under cloud) +
  weather (rain -3, thunder -5, blizzard -6, clear night -2) - 2 aboard. Home island: spring ~10 C by
  day, ~4 at night; winter days ~6.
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
- Test mode `D l`: 0-4 a ship 2-5 tiles off, 6 a gunboat, 8 a floating crate alongside, 9 a merchant lugger.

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
  fried fish (smoked fish/meat now come off a smoking rack, 6.34), fish soup, meat stew, rice, pasta, flatbread, hardtack,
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
- Dodge (2026-12-17): `Player::dodge_roll` = 1-10 + rng(0, Dodge + (Dex-10)/2, max 8), -3
  overloaded, -3 on a broken leg, nothing extra swimming, 0 asleep (monsters and NPCs still
  roll a flat 1-10). A melee blow that misses you practises Dodge 2. Against to-hit 0 blows
  (`{dodgetest:n}`): dodge 0 45% missed, 4 62%, 10 75%. Before, Dodge only softened falls.
- Botany (2026-12-17): fruit picking +Botany/2 and practice 1; `e` standing on wildflowers,
  bluebells, heather, tall grass or underbrush with nothing else beside you forages
  (`forage_spot`/`forage_herbs`, plants.cpp; not winter; once a season per tile in
  `plants_picked`): 25% + 12%/level (max 90) for 1-2 `wild herbs` (+1 at 3 and 6), practice 2.
  Recipes (medicine): `herbal remedy` (3 herbs + water, boiling 1, near fire, botany 1:
  painkill_mild 450) and `herbal poultice` (2 herbs + rag, botany 2: heal 2-9, like bandages).
- Speech, Throwing, Electronics (2026-12-17): asking about themselves (`ask_about_self`)
  Speech 2 (1 when the roll would refuse), handing in any job (`pay_quest`) 4 + xp/20, tribute
  paid 4; every throw Throwing 1, and a kill the turn you threw (`last_throw_turn`) goes to
  Throwing in `kill_practice`; fitting a motor or lantern Electronics 4 + minutes/10, the
  construction `strip out the wiring` (salvage, screwing 1, `needs: appliance` = fridges,
  snack machines, machinery; 45 min) gives 2 data cable + 3 scrap metal and trains
  Electronics, and recipe `flashlight` (basics, electronics 1) uses a data cable.
- Throwing was broken from Cataclysm II (fixed 2026-12-17): `launch_projectile` read a thrown
  item as a launcher (crash), the aim range was the wielded gun's (0 bare-handed: everything
  landed at your feet), only pierce damage counted (rocks did 0), armour got the round's pierce
  divisor (1 = x10 armour), and a throw cost no AP (endless throws in one turn, the dead kept
  standing). Now thrown things hit (verb "hit") for all their damage as bash against plain
  armour and cost the attack's speed (a rock ~75 AP). `{who:name}` logs monster HP.
- Hunger/thirst can kill (`Player::natural_healing`, player.cpp): thirst >= 360 (36 h dry)
  costs 1 torso HP / 30 min, hunger >= 960 (4 days) 1 / hour; torso 0 = "killed by thirst" /
  "starvation" (~3.5 / ~8 days in all). Healing stops at thirst 240 / hunger 480. Verified by
  script with `{thirst:n}` / `{hunger:n}` + the wait menu (`|c` = 3 hours).
- Food (2027-01-02): hunger and thirst rise 10 an hour; a day is ~240 food (two MREs). The stomach holds 120 food, 100 water; what the
  body has no room for (`food_surplus`, `water_surplus`) stays there. `Entity::overfed`, at each bite: from a quarter of a stomach too much
  "stuffed", past half a growing chance (to 75%) of throwing up (+40 hunger, +25 thirst). Tests: `{eat:item=n}`, `{fed:x}`.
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
  (white picket, `sk_picket_h`, see-through) round 9x8 .. 6x5, gate facing the office,
  rows of `grave plot` every other row (walks between), filled from the far row by the place's
  age (15% + 1%/year, max 85%) with `grave` (headstone, `sk_grave`, impassable).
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
  script: up, walk, down, save/load upstairs. Open air upstairs shows the floors below.
  Test: `{goto:stairs}` puts you on the nearest stairs up.
- Underground, phase 1 (2026-12-15): the world goes down to `UNDERGROUND_MIN` (-2); the pool
  saves levels -2..`SUBMAP_Z_TOP` (8). `Submap_pool::generate_submap` makes z < 0 with
  `Submap::generate_underground`: all `packed earth` at z -1, `solid rock` below (opaque, no
  smash). Dug space is `earth floor` / `rock floor` (indoors: no rain, climate as indoors);
  `dug steps down` / `dug steps up` (tiles t_slope_*). A tile can't be both, so deeper steps
  go beside the ones you came down. `Map::generate` loads your level, one above and one below
  (upstairs: 0 and up), never under -2, and NULLs the other slots first (they could point at
  submaps the pool had freed). `add_item`/`items_at` check for a NULL submap. Load builds
  the map at the saved z (savegame.cpp; it was always 0 - a save made off the ground put
  you on a NULL tile). Stale world tiles regenerate z >= 0 only (basements survive a town
  falling). Light: `Game::ambient_light()` = 1 below ground (only your lamp/fire beyond
  that; no weather cap), used by `get_light_level` and the fire-light check; the tiles view
  gives the underground a dim, warm lamplight tint (`daylight_tint(..., under)`, ~55%; the night
  tint it had turned brown earth grey-blue) and skips the weather pass. Tile memory keys add z * 1e9
  (z 0 keys unchanged, so old saves load). Compact sectors: a submap whose tiles all share
  one bare terrain and hp (`Submap::uniform`) saves as `Fill: hp name` - open air above and
  untouched earth below are one line each (sector folders ~45 MB -> ~10.5 MB with two more
  levels). Older builds can't read the new sector files.
  Creatures per level and on stairs: phase 4, below.
- Digging, phase 2 (2026-12-15; constructions.dat category `digging`, workshop.cpp): `dig steps
  down` (needs `dig_soil`: a clear floor square beside you at z 0, digging 2, 240 min; house
  floors count, so a cellar under your own house works) and `cut steps down into the rock`
  (`dig_rock`: at z -1, mining 2, 480 min, 6 rocks) set the square to `dug steps down` and the
  one below to `dug steps up`; refused within 1 of water on the same level or if the foot
  would flood. `dig out earth` (`earth`, digging 2, 60 min) / `dig out rock` (`rock`, mining 2,
  180 min, 6 rocks) on the square beside you. `Game::dig_floods(p)`: any water in the 3x3 on
  the level above, and for z -2 also a WTF_WATER world tile over any of them (z 0 isn't loaded
  from there) -> the dug square becomes `seeping water` (wadeable, indoors) with "Water seeps
  in as you break through." Under the harbor that starts ~5 tiles from the quay. `fill in the
  shallows` (10 rocks) works on seeping water and leaves earth floor underground.
  Hatch (`hatch over the steps`, needs `steps_down`: 4 planks, nails/dowels, 1 scrap metal):
  `closed hatch` (floor, walk over it; `o` -> `open hatch` = stairs_down; `C` shuts it);
  from below, `C` on the steps under an open hatch -> `barred hatch` ("You pull the hatch shut
  and bar it."), whose open signal always fails ("It won't budge - barred from below.", hp 250,
  smash bash 14, destroyed to bare steps); `<` under a closed or barred hatch pushes it open
  first (game.cpp IACTION_MOVE_UP). Terrain signals with success 0 no longer print "(0 percent
  success rate)". Tiles: t_manhole_cover / t_manhole for the hatch, t_water_sh for seeping.
  Test commands: `{quickwork:1}` (timed work ends next turn - raids and cold otherwise break
  off long digs at the harbor), `{pack:item=n}` (into your pack). The construction menu
  remembers its category per run: the first `*{left}` reaches `digging`, later `*` opens there. Test: `{digdown:r}` makes steps down where you stand
  (beside them if you're on steps up), hollows radius r at the foot and takes you down;
  log.txt's player line now has z.
- Caves and ore, phase 3 (2026-12-15; map.cpp anonymous namespace `cave_*`): z -2 is carved
  from world coordinates (bilinear value noise seeded by an FNV hash of the world name), so
  every submap joins its neighbours: tunnels where a two-octave noise is near 0.5 (`cave_open`,
  wider on world terrain "rocky", none under water/beach/swamp/marsh/mangrove/harbors), chambers
  where another is high; `cave floor` (1 in 31 `rubble`). In the rock: `iron vein` and `coal
  seam` as thin streaks (a contour of one noise) inside patches (another), ~1-2% each, `gem
  pocket` 1 in 9000. Mouths (`cave_mouth_at(wx, wy)`): 1 in 4 "rocky" world tiles, 1 in 14 pine
  woods/moor/scrubland/desert (most islands of size have one); `place_cave_mouth` puts a `cave
  mouth` (stairs down) on the surface, z -1 has a short passage (`rocky slope up`, floor, `rocky
  slope down`), z -2 a small chamber round the slope up. Mining jobs (digging category,
  mining 2): `mine iron ore` (120 min, 4 iron ore + 2 rock), `dig out coal` (90, 6 coal),
  `prise out the gems` (60, diamond + 3 rock); each leaves rock floor. Items `iron ore`, `coal`
  (fuel 2 h in FUELS; also an alternative in the steel bar recipe). Recipe `smelt iron ore`
  (smithing): 3 ore + 3 charcoal/coal beside a lit forge and an anvil, hammering 2, mechanics 1
  -> steel bar. HUD location underground: "A cave" / "Underground".
- Level minimap (navgame.cpp `draw_level_minimap`): off z 0 and not aboard, the minimap is a
  close map of your level at 4 px a tile, remembered tiles only (`level_pixel`: earth/rock dark,
  floors light, water blue, stairs yellow/amber, veins red/black/cyan, walls grey/brown, open
  air dark), you as a white dot, labelled "Below ground n" / "Floor n".
- Floors below (2027-01-02): upstairs, a square you haven't seen on your level shows the nearest level under it that you
  remember (`Game::known_below`, down to the ground), faded in the tiles view and at half brightness on the level minimap.
- Test commands: `{census:1}` counts terrains on your level of the loaded map; `{cave:1}` puts
  you on the nearest cave mouth on the map, `{cave:far}` first goes to the nearest world tile
  with one. Removed pathfind.cpp's "A*'d over Z-level" debugmsg (fired whenever a path went
  down stairs).
- Creatures underground, phase 4 (2026-12-15): genus `the deep` (monster_genera.dat; smell
  and hearing, not placed by biomes): `cave rat` (packs of 2-4), `cave spider` (rare, hits
  hard); `crawler` (zombies genus, slow, the dead that fell in). `generate_underground` picks
  them per z -2 submap (`Submap::cave_spawns`, not saved; `Map::generate` spawns them when
  the submap first loads, then clears the list): rats 1 in 3, spider 1 in 9, crawlers 1 in 7
  (1 in 2, up to 3, under the mainland), none within 5 of a mouth's slope. Seed 1: an
  island cave map ~17 rats, 4 spiders, 4 crawlers; under Windstead ~46/4/6.
  Sight no longer crosses levels (`Map::line_of_sight` returns empty for z0 != z1: guards on
  the street were shooting crawlers in a cellar through the ground); smell does, so the
  dead track you up and down. Pathing already crossed stairs (A* goes_up/goes_down);
  `get_movement_map` drops goes_up under a closed or barred hatch. `Monster::
  level_step_blocked` re-checks each step between levels (a path made before the hatch
  shut); a creature below a shut hatch whose target is right above opens a closed one
  (people) or smashes it - a zombie brute breaks a closed hatch (hp 60) in under 160
  turns, a barred one (250) holds. Monsters on a level that isn't loaded (2+ from yours,
  NULL tiles) wait (`take_turn`; NULL tiles had move cost 100). Test `{who:name}` logs
  every creature of that name with x,y,z and the terrain under it; `{census:1}` also
  counts creatures on your level.
- Underground dressing, deep camps, digging up (2026-12-17): z -1 (`generate_underground`,
  not under harbors/beaches/water) has `buried stone` (noise blobs + 1 in 170; `break out
  the stone`, mining 2 -> 4 rocks) and under woods/orchards/fields `root-bound earth` (`cut
  through the roots`, chopping 1 -> 2 branches), and 1 in 5 submaps a small hollow, half with
  something from `items_buried`; `dig out earth` turns up an `items_buried` thing 1 in 14.
  z -2 caves: `cave pool` (water), `rock column` / `stalagmite` (only where the cave is wide),
  `fungus patch`, odd `items_cave_floor` finds. Old mines (`mine_tile`: 3x3 world-tile blocks,
  1 in 14): galleries along each tile's middle row/column joining the next mine tile, `timber
  prop`s every 5 tiles (smashable to planks), `items_mine` lying about, a crate of ore; the
  block's middle tile has a mine shaft (a cave mouth at local 10,12). Deep camps
  (`deep_camp_at`: 1 in 6 mine tiles, 1 in 180 elsewhere, none within 2 lg of a settlement;
  seed 1 ~200, ~40 living): an oval chamber cut to open ground, fire pit, 4 beds, table, 3
  crates of `items_deep_camp`. Living (1 in 2, never mainland): 2-4 `miner`s (people genus;
  talk is their own short exchange in `talk_to_islander`) and the fire lit when they spawn;
  dead: skeletons and 2-4 crawlers (no random cave spawns in a camp submap). Sounds lose 10
  volume per level between you and them (`make_sound`).
- Digging up (constructions `dig steps up` from z -1, digging 2, 300 min; `cut steps up through
  the rock` from z -2, mining 2): the square beside you becomes `dug steps up`, the one above
  by `Game::surface_kind`: ground -> `dug steps down`; an indoor floor -> `hole in the floor`
  (stairs down, "broken floorboards"); a crate -> its bottom gives way, contents and a plank
  fall to your square, crate gone (indoors a hole, outdoors steps). Refused: water or pier
  above ("Water above - it would pour in."), trees/stumps/bushes ("Roots"), walls, doors,
  windows, fences, anything with move cost 0 ("Solid footings above"), other furniture or
  non-floor indoor terrain ("Something heavy"), stairs/graves; and `dig_floods`. Breaking a
  floor or crate (`break_through_above`) wakes sleepers (volume 14) and is vandalism if an
  islander up there sees the spot (`property_crime` with you counted as standing on it).
  Items that fell are on your square below - picking them up there has no witness on your
  level. Verified by script: tunnel under Windstead's locked gun shop and up through its floor;
  a crate's goods fell; a tree and a gun rack refused; a guard on the street saw the crate go.
  Harbor warehouse raid (seed 4, Quarantine, by day): steps down outside, two squares of
  tunnel under the wall, steps up into a stocked crate - its goods land on the steps (the
  square becomes steps before anything falls), picked up below unseen, `<` into the locked
  storeroom. Every harbor now builds its storeroom first (`randomize_port` step 4: b == 0 is
  a warehouse; big harbors used to spend every slot on homes). Dig-down refusals name a
  buried stone or roots below.
- Upper floors at harbors and villages (port_gen.cpp `maybe_upstairs`, map.cpp
  `generate_upper_floors`): a building gets `stairs up` in a clear inside corner at
  `upper_chance(pop)` % (none under 120 people, 8% + 1 per 7 people over that, max 65%); not
  sheds/huts/chapels; a 250+ harbor's office always. With no mapgen spec for the floor above
  (`generate_above`), the room the stairs stand in is flood-filled on the floor below and
  built over: same floor, walls over walls, windows over windows, `stairs down` over the
  stairs; beds and a table over homes, a loft of crates over a storeroom (2+ crates below).
  Windstead (343): 6 upper rooms. Upstairs, open air shows the level below faded (tiles.cpp
  pass 1, `below_cell`: 3/4 to grey, 62% bright; remembered 40%).
- Digging on their ground (2026-12-17): any `digging`/`earthworks` construction at z >= 0 on
  a living settlement's property (`Game::digging_work`) is witness-checked every turn like a
  lock (`crime_dig` in `property_crime`: -15 -8, damage grudge, "X catches you digging. \"What
  are you digging there? Get away from that!\"", `provoke_islanders`); work under the ground
  never is. Holes you leave on their ground (steps dug down, pits, steps or a hole broken up
  from below) go in `dig_marks` (abs tile -> faction; optional save block `DIGMARKS` after
  PHOTOS); `dig_marks_tick` (every 10 turns) - the first awake islander of theirs who sees
  one (15 tiles by day, 6 at night): -6 standing, "X finds the hole dug in the ground there."
  or, if you don't see it, "Word goes round <place>: someone has been digging there."; a
  filled-in one is dropped. So a raid starts outside their land. Seed 4 Quarantine: caught
  at once by day and at 2 AM in the harbor (guards are awake). Test `{digmark:dx,dy}`.
- Ground (`draw_ground_tile`, sprites in 6.42): `draw_earth` / `draw_rock` pick one of `sk_earth_a..d` /
  `sk_rock_a..d` by place, with a ragged `_face_a/b` on every side that's been dug away (toward anything not
  in `connect_group` 4 = earth/stone/roots, 5 = rock/ore). What's in it (`+sk_ore_iron`, `+sk_buried`,
  `+sk_roots`) is a second layer that joins its own kind only. The user: rock walls must look natural,
  never laid blocks. `cave pool` / `seeping water` = `sk_pool`.
- Test commands: `{raidplan:r}` (a stocked crate behind a locked door with dry, plain earth
  2 and 3 squares north of it; stands you 2 north), `{tile:dx,dy,dz}` (terrain there),
  `{build:job name,dx,dy}` starts a construction as the menu does (logs why
  not), `{deep:mine|camp|alive}` goes to the nearest one (camps: you stand over the middle;
  `{digdown:0}` twice lands you in it).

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
  wreck leaves 1-2 crates (was 2-4; now a real hull, 6.36). Hauling one (`haul_flotsam`): 1 in 5 a body, then 40% junk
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
- Inventory: full-window custom renderer (`Player::inventory_ui(single, remove, title)`). Identical items
  (`Item::same_as`) share a line, "rock x5"; dropping, a letter again takes one more, `3` then the letter
  three, `*` then the letter all.
- V list: creatures + items in sight, nearest first.
- Talk `c`: nearest sensed islander; if off-screen, talks directly.
- Worldgen screen: pixel map of the whole world with live history overlay; keys Enter play, `a` +10 years,
  `r` reroll, `l` legends, `p` political, `n` rename (world/factions/settlements/islands/people; chronicle
  text is string-replaced), Esc back.
- Tiles: aliases in `data/tiles_map.txt` (`terrain: name = id[+id...]`, `draw_*` pseudo ids for
  what code puts together from sprites: `draw_pier`, `draw_earth`, `draw_rock`, `draw_crop`, `draw_rack`).
  Windows use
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
  worlds (`save/worlds/*.map`) in one list (no "new world" row or New Game marker: `n`
  on the start menu always makes a fresh world, 2026-12-22). A voyage shows its
  explored chart (never the whole map). Enter loads a voyage; `n` on a voyage, or Enter/`n` on a
  kept world, starts a new character there at once (worlds_menu returns 2, `starting_menu` calls
  `setup_new_game(name)`; no bounce to the start menu). `c` runs `worldgen_screen(world, false)` (Enter keeps the world, no start
  picker); `d` deletes (save, world or both). `l` opens it on the first voyage, `w` at the top. See "New character in an old world" below.
- **New character in an old world** (2026-12-19; `setup_new_game`, game.cpp; `read_world_carry`,
  `copy_world_sectors`, `save_name_for`, savegame.cpp): from a voyage the world is taken exactly
  as that save left it, not regenerated. World state carried: the save's Worldmap + history +
  overrides (settlements fallen/grown, factions, wars, landmarks, footprints, map changes), its
  sector files (the `.sectors` snapshot, else the live folder, mirrored into the new save's
  folder: digs, buildings, graves, holes, items lying about, opened crates), and from the GAME
  part (`World_carry`, found by token scan): the clock (`time` + `TIME_BASE_YEAR`; the game
  starts at the next 8 AM, or the next start of the season picked on the role screen, which
  defaults to the world's current season; skipped seasons are caught up by `season_tick`), item
  and furniture uid counters (sector items keep their uids), `STORY`'s threat_relief + cleansed
  islands, `SEARCHED` ruins, `PICKED`, `LIVE` (world_season, live_events, stale tiles),
  `GRAVES`, `BURIED`, and every living creature in the save's monster list (islanders, guards,
  the dead - placed like `load_game` does; the old map's spawns were spent). Not carried (the
  old character's own): pack, wielded/worn, stats/skills, boat + lockers + `FLEET`, cash,
  contracts, standing, grudges, story chapter, tribute, quests, goals, boards/markets (rebuilt),
  chart, known harbors, tile memory, visited, people known, `BUILT`/`YOURS` (their things are
  just things now), `DIGMARKS`, `ADRIFT`, photos. The start picker runs with `settled` =
  true: Enter calls `Worldmap::settle_start` (start settlement/island + danger + roughness)
  instead of `set_start`, which would re-place landmarks and monsters. Ruins of fallen places
  show as castaway starts. The old save is untouched and still loads.
  Naming: `save_name_for` = "<world> (<character>)" ("Kinuvia (Gil Salter)"), " 2".. if a
  save, sector folder, snapshot or kept world has it. `Worldmap::title` (optional overrides tag
  `WORLD`, after START) keeps the world's own name: `world_title()` (title or name, less an old
  " 2") is shown in play (welcome back, save popup, death); `seed_name()` (title or name) seeds
  the caves, so a new save keeps the old one's caves. A kept world's new game is named the same
  way ("Berra (Name)"); fresh worlds have no title. Verified (scratch folder with its own
  save/, data junctioned): seed 5 Kinuvia, two stone walls + `{fall:Windcove}`, `S y`, then
  `w n ~ ~`: straight into "Kinuvia (Test)", walls there, map dump identical (54 people, 2
  zombies), Windcove still fallen, 3 stale tiles; the old Kinuvia still loads. A start at
  Shellhead in autumn: clock +40 days, new random name.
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
- Tiles: `sk_boulder` (the tileset gave boulders the rubble sprite).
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

### 6.27 Combat fixes, 2026-12-02
- `Entity::can_attack_ranged`: monsters fire only with `Map::line_of_sight` to the target (they
  were shooting at what they heard through walls). `launch_projectile`: a solid but see-through
  tile whose name has fence/railing/banner/pennant/flag/standard stops a round 1 in 5 (it
  stopped every one: standing by a flagpole was near-perfect cover); glass and opaque things as
  before.
- `Monster::opens_doors` (people, bandits): where a path or straight step meets something
  smashable, they try `apply_signal("open")` first (locked doors still get smashed).
- `Monster::shots_fired` (counted in `attack_ranged`): an NPC's gun drops with what's left of
  cap x 2-3 rounds - the rest of the magazine in the gun, the remainder as a box
  (`npc_ammo_for`: FAL 7.62, Mini-14 5.56, shotguns 00 shot, 10/22 .22 LR). The plain ammo
  entries left the loot tables (special rounds stay). Test `{kill:veteran guard}` logs `dropped:`.
- Monster ranged `charge` 1 = a shot every turn (special_timer is decremented before the check):
  guard, veteran and militia now fire every turn; militia shotgun 8 pellets x pierce 6 (5d10).
  Settler melee bash 14 cut 12 (was 10/5).
- Aiming (`path_selector`): the view pans to the cursor when it's past the edge (tiles; the
  `Look_view_guard` moved above it), and auto-targets only creatures hostile to you
  (`Monster::is_enemy(player)`); it used to start on the nearest guard or settler.
  Shooting yourself: no spread or armour, head, at least 150 damage.
- Flags over remembered (not seen) tiles are greyed like the ground (`draw_banner` put()).
- Harbors (`randomize_port` 2b): the 5 x 4 ground inside each gate wall_settlement will make is
  kept clear of buildings, then a path runs from the gate to the office; homes =
  min(5, pop / 30) extra houses (a 90-person harbor had two huts).
### 6.28 Late cargo, lost crates, dock bumps, chart by sight (2026-12-06)
- Contracts: `Contract::overdue` now means late (interest running), `Contract::thief` means it
  became theft (saved in the old flag: 0 on time, 2 late, 1 thief - old saves' 1 stays thief).
  Deadline passed: no standing loss; `late_percent` = 5% of the goods' value at once + 5% a day,
  `late_fee(c, crates)`. Delivering late pays full less the fee (+2 standing); `DEBT_GRACE`
  (3 days, port.cpp) after the deadline with the load not settled: -40, theft grudge, and the
  old rules (half pay, +25 on delivery). Lost crates: `c` at the hirer's harbor or the
  destination costs value + the late fee. J and the port screen show fee and time left.
- Crates lost over the side in a storm (`lose_cargo` -> `float_crate`) become a floating crate
  1-3 tiles off, recorded in `Game::adrift` (abs tile -> cargo/contract fields; optional save
  block `ADRIFT`, last before END). `check_flotsam` on one -> `recover_crate`: back into the
  contract it came from (lost--), or your own goods if that's settled. Raiders' takings don't float.
- `boat_way` (tiles made last turn): blocked by land from a standstill she "noses against the
  shore" - no hull damage (throttle at a pier used to cost 2-4 a go). With way on, as before.
- `track_goals`: sailing charts 2 lg (1 ashore) only at sight >= 20; one less at 10-19; just
  your own tile under 10 (fog, storm, night).
- `holds_stolen(faction)`: a thief load of theirs with crates or lost crates still on the
  books shuts their job boards and islander jobs (`offer_quest`) until it's delivered or paid
  for with `c`. Selling a hired load now keeps the record (every crate becomes `lost`, thief)
  instead of erasing it, so the debt stands.
- Test commands: `{losecrate:n}`, `{late:hours}`, `{chart:label}` (charted count, sight, hull,
  throttle, cash). log.txt contract lines show lost/pay/late/thief/standing. A `.` may not end
  the turn (spare AP) - use `..` before checking per-turn effects.

### 6.29 The camera (camera.cpp, 2026-12-12)
- Item `camera` (tool; misc goods / behind counters 2%, outfitter tools page for settlers,
  traders, faith, medics $60). `a` with it: no photos yet -> takes one; else a menu (take /
  look through). Photos live on `Game::photos` (cap `PHOTO_MAX` 60; `next_photo` numbers them).
- Facing: `face_dx/face_dy`, set by every `player_move`; at the helm the boat's heading.
- `render_photo` -> `Photo` (96x30 cells: `ch` printable ASCII or 1-6 = drawn patterns full/
  dark/med/light/upper-half/dot, `rgb` fg, `bg` per-cell background). Raycaster: DDA per column
  (`classify` tile -> floor / wall slab (height from terrain `height`, furniture that blocks) /
  fence (posts+rails) / glass (frame + see-through pane, tints what's behind, `gd`) / bush /
  tree sprite); ground cast from the terrain under each row (grass, sand, water waves, decks,
  pier, floors, fire, snow); ceiling indoors. Projection: K = W*0.379 (cells 1:2), FOV 0.66, eye
  0.85, wall 1.6. Creatures are billboards with a depth buffer; detail by projected height: glyph
  < 2.5 rows, stick art < 6, else a silhouette sampled per cell (`biped/quad/rabbit/crab/orb`).
  `look_for` dresses people by role and faction type (guards' looks follow tiles.cpp
  `outfit_for` loosely), zombies by kind, dogs/wolves, rabbits, crabs, the blinker, sea vessels.
  A short subject (< 0.9) in the middle of the shot tilts the camera down.
- Backdrops (user's choice): every cell has a dim background of its own colour
  (`PHOTO_TINT_ALL`, `{tintall:0}` = sky only); particles (rain, snow, flash drops, fog glare)
  take the backdrop of what they cover; creature/tree/boat art characters (`Cell::spr`) get a
  stronger backdrop of their own colour (45%, not smoothed); thin glyphs (`! | / \ '`) the nearest solid neighbour's,
  and the tint is smoothed 3x3 so speckled ground isn't patchwork.
- Sky: dots thickening and paling to the horizon over a dim per-cell background tint of the
  sky's colour (the user wants characters on a tinted background, never solid colour blocks);
  sun (by sunrise/sunset), moon by phase, stars, clouds (generated, not stamped: `cloud()` grows
  cumulus from 2-5 puffs on a flat base, stratus streaks, wide banks; outline chars from each
  cell's own edges, `:`/`%` fill at a per-cloud density, lit top / darker belly, smaller and
  flatter toward the horizon, bearings spread evenly round the compass; overcast = 40 pale-rimmed
  banks and streaks), gulls,
  lightning, distant land from the world map along each column's bearing. Weather: clear, cloudy,
  fog, drizzle/rain/thunder, snow/blizzard; particles have a random depth and draw only in
  front of what's there. Sight distance = `get_light_level` (fade to haze). Night (daylight <
  0.25) flashes: near things lit, nearest overexposed, the rest dark, vignette; rain/snow catch
  it, fog glares back.
- Screens: after a shot "Enter keep / n name it / d throw it away" (100 AP; the flash wakes
  sleepers within 6); album: < > browse, n name, d delete. Caption `PHOTO #n · name · date`
  (dots drawn as pixels; the GDI font is ASCII). Default name: harbor / settlement / island /
  "Open sea".
- Saved: optional `PHOTOS next n` then one line each (`photo_save_line`: number, name, when, w,
  h, flash, chars as hex, fg colour runs, bg colour runs), after ADRIFT.
- Buildings: ceilings are cast over indoor tiles and full-height walls/windows/doors (not stone
  walls or fences) whether you're inside or not, so a room seen through a window or door has
  its roof; from outside, a room's floor, ceiling and furniture are dimmed. Windows are slim
  frames (sill, head, jambs) with see-through panes; a ray that went through glass skips the
  wall tiles right beside that window (the wall is thin), else an angled look in showed the
  wall's own inside face. Furniture slabs: edged boxes; shelves/racks: boards with goods.
  No rain inside a room seen from outside, none indoors except past the glass.
  Fog and lying snow likewise: a cell with `gd` INF while you're `inside` is in the room with you (no fog,
  `room_V` for sight); a sprite in front of a window clears its `gd`.
- Levels (2026-12-17): below ground (`under`, z < 0) a photo always uses the flash, has no
  sky, sun or weather (cells past the flash are black), and every tile has a ceiling of earth
  (z -1, brown) or rock (z -2, grey). Packed earth, roots, buried stone, solid rock, veins and
  seams are `tex` 6 (lumps, grit, pebbles; veins glint) instead of laid stone blocks. Upstairs,
  ground rows that land on open air (`TF_OPEN_SPACE`) are recast a storey lower (eye + WALL) on
  the level below: floors as usual, walls/roofs `#`, trees `%`, slightly dimmed. Upper floors'
  own walls/windows/ceilings worked already. `{deep:..}` now stands you on the nearest open
  tile to the camp's middle (call it twice: the first only moves the map).
- Debug: `{raydbg:col}` logs what that screen column's ray meets and the column's cells;
  `{names:r}` logs terrain names within r of you.
- Test commands: `{photo:name}` takes one and screenshots it, `{face:dx,dy}`, `{mon:name,dx,dy}`
  spawns a creature, `{weather:n}` (0-7, 6000 turns), `{clock:h}` runs the clock to that hour.
- Props (2026-12-19): `T_PROP` tiles (terrain or furniture named in `PROP_NAMES`: banners/
  pennant/great flag/standard, grave (headstone), fresh grave (mound + cross), stump, boulder,
  rubble, dirt mound, stalagmite, timber prop, columns, ladders/stairs up, every piece of
  furniture, counters, beds, sinks, pumps, machines, stoves, forge, fireplace...) are billboards
  like creatures: `prop_box` (half width, height) + `prop_cell` (what one cell shows, x/y in world
  units, pw/ph = a cell's size so thin parts never vanish). Banner cloth = the faction holding
  where you stand (`faction_banner_design`, motif from its 17x17 mask), else a grey rag. The ground
  under a terrain prop is borrowed from a floor neighbour. Before, walk-over furniture was
  invisible and banners were flat stripes on the ground; machines were full-tile flat boxes.
  Fences by kind (`Tile_look::fence`: picket, churchyard, chain-link mesh, iron bars with tips,
  railing, field fence), posts a fixed world width (not 28% of the tile). Stockade fence and log
  palisade: `tex` 11 (upright pointed logs, solid). Doors `tex` 10 (frame, panels, knob; broken =
  holes). Open doors, door frames, window frames: `frame_only` glass (no pane, doors no sill).
  Low climbables with a height (short walls, field fence, railing) now stand up.
  Audit: `{ter:name,dx,dy}` / `{furn:name,0,-3}` + `{photo:..}` per object on cleared grass.
- Viewfinder (2026-12-19): taking a photo (`take_photo(true)`) first shows a live preview:
  left/right turn 15 deg, up/down tilt 3 rows (`render_photo(yaw, pitch)`; pitch moves the
  horizon, auto-tilt only when pitch 0), Enter/space/a takes it, Esc puts it away (no AP).
  The lowest tilt (pitch -PH/2) is a straight-down shot of the ground at your feet (2.4 x 1.5
  tiles, your boots at the bottom). Items on the ground are drawn where they lie
  (`item_decal`: up to 4 a tile, shape by glyph - long tools, lumps, bottles, cloth, paper,
  stones, coils, boxes) in both views. Test: `{aim:deg,rows}` for scripted photos.

### 6.30 Playtest fixes, 2026-12-19
- World edge: `WORLD_EDGE` 3 (game.h). `Game::beyond_world_edge(local)` (boat_shape.cpp):
  absolute tile within 3 leagues of the rim. `footprint_ok` refuses it (why "world edge"; no hull
  damage: "A wall of fog stands across her bow..."), `player_move` refuses walking/swimming
  into it. Tiles pass 4d draws a fog bank ramping up over the last 16 tiles. Before, sailing off
  the chart hit `load_area_centered_on(-1, y)` (debugmsg, map stuck).
- Counted items (nails, ammo) from debris, furniture components and construction yields go
  through `add_counted` (map.cpp): one box holding n, not n boxes of 100 ("500 nails from a
  chair"). Smashed furniture gives a third to a half of its components; crate 4 planks, tall
  crate 6 (were 12). `drop_debris(spec, items, careful)`: careful = the most (nails x3).
- Construction `take something apart` (salvage, `needs: deconstruct`): any furniture with
  components or terrain with debris (not trees/brush/boulders/props). `deconstruct_need` picks
  tool and time by material (wood: hammering 1 or prying 1; metal: wrenching/screwing; stone:
  hammering 2 or mining); `take_apart` gives everything and leaves the destroy result (rubble ->
  dirt / floor). `break up wooden furniture` now gives the piece's components + 6 nails.
  Salvage work (not trees/brush/boulders/rubble) on their property is witness-checked every
  turn (`salvage_work`).
- Work resumes: `paused_work/paused_at/paused_left` track an interrupted WORK activity;
  `start_work` with the same kind/index/cell/part/target continues ("You go back to X (n of m
  minutes left)").
- Wait menu `f) until the weather clears` (only in foul weather; `wait_clear`).
- Yes/No: `yn_select` (window.cpp) - a box with Yes/No (arrows/Tab + Enter; y; anything else
  no). `query_yn` and `msg_query_yn` both use it (msg variant has no held-key delay). Start
  menu has a highlight bar (up/down/j/k, Enter).
- Pickup (`pickup_items`): identical items group ("3x log"); letter toggles the lot, digits
  first take that many ("1a"), `,` all/none, letters a-z then A-Z. The list message was removed
  (Player::add_item already says "You pick up X").
- Craft/construct menus: `/` searches names (category ignored while searching; Esc clears).
- Boat lockers: `Boat::lockers` (items), room `locker_room()` = 120 + 40 x hold_max volume
  (cargo lockers and hold upgrades raise it). `e` aboard with nothing to hook / no derelict, or
  `e` on your hull from ashore -> `boat_lockers()` (helm.cpp); `d` aboard stows (crates of cargo
  still go to the deck tile). Saved as optional `LOCKERS n` + item save_data blocks before END.
  Stored fleet boats keep lockers in memory only (not saved).
- Ship decks: standing on a ship's hull with `on_ship` unset (she came up under you) now sets
  it on the next move; `H` there says "She isn't yours to sail."
- Water: outfitter sells "bottle of water" (prepped into its plastic bottle; was loose `water`,
  $6 base) and `+` fills your bottles at $1 a drink (`Game::fill_bottles`, market.cpp); lugger
  hail has `w) fill your bottles`.
- AK-47 (7.62x39, 30 rds) and `7.62x39mm` ammo; bandit riflemen drop them (was FN FAL), bandit
  outfitters sell them, FN FAL is military only. Tiles `ak47`.
- Melee footing (`Entity::footing`, move cost of the square: <=120 0, <200 1, <300 2, else 3):
  attacker to-hit minus footing and damage x(1 - 0.2 x footing); defender's dodge roll minus
  footing. Zombie genus: hp 6d6+70, speed 95, accuracy 13, bash 15, bite pierce 17. A zombie's
  damaging hit grabs you 1 in 3 (`grab_uid`); stepping away needs `break_grab` (35% + 8%/Str
  over 8 + 4%/Unarmed, 15-90), a failed try costs the turn. Mainland horde types unchanged.
- Test commands: `{hull:n}` now also raises the hull; `{kill:name}` takes any genus when named.
- Harbor crates (furniture `crate`/`tall crate`, stocked by `stock_crates`) are nailed shut:
  `e` with a prying tool in pack/hand (`crate_interact`, workshop.cpp) asks, then WORK_PRY
  (2/4/8 min by prying 3/2/1, +2 tall) turns it into `open crate`/`open tall crate` (tile
  `f_crate_o`) and lists what's inside; `e` on an open crate is the pickup list (theft_check).
  Prying their crate is witness-checked each turn (`crime_pry`, -6 standing, provokes).
- New games start knowing only their own harbor (castaways: the one harbor they saw);
  starts.cpp no longer charts the faction's/allies' harbors.
- Test commands: `{tocrate:1}` stands you south of the nearest stocked crate.
- Menus: `popup_getkey` treats lines shaped "  a) ..." as choices (up/down highlight, Enter
  returns that key; other keys as before); `menu_vec` likewise. `Row_picker` (window.h): a
  highlight bar for full-screen lettered lists - begin()/add(x,y,w,key,text)/draw()/key(ch)
  (arrows move, left/right jumps column, Enter = the row's key, 0 = just redraw). Used by the
  outfitter, cargo market, lockers, ship hold, harbor job board + hold. Job/craft lists wrap
  round at the ends and draw a highlight bar.
- Look (`describe_tile`) has a second line: movement cost % and the footing penalty.
- Smashing a crate: 25% of each thing inside is lost with it; an unstocked crate holds
  1-2 things from `items_ruins_crate` 40% of the time.
- Window sprites turn for east-west runs, like everything else that turns (6.43).
- Landing parties (`land_crew`): from 24 tiles (was 10); they land on dry ground or wade in
  from shallows within 2 of the hull.
- Start picker wraps the settlement/faction lines instead of cutting them at the emblem.
- Program icon: gfx/icon/snakeskin.ico (a gold serpent on green - a faction emblem, rendered
  with the test command `{factionemblems:first}`, which draws 12 big emblems and a shot).
  snakeskin.rc -> objwin/snakeskin_res.o (windres) is linked into the exe; the window class
  loads it (catacurse.cpp, resource 1).

### 6.31 Bug hunt fixes: crashes and save/load (2026-12-19)
Found by a save/load round-trip check, a scripted play-bot (~200 runs) and a content audit.
- Crashes: (1) `launch_projectile`'s "already hit this entity" loop stepped one past the match
  (no break), so a second pellet into the same target wrote past `total_damage`/`best_hit`:
  heap corruption with shotguns/militiamen, that pellet's damage lost (the old "0 damage"
  comment). (2) Projectile `end_point` was z 0: underground, acid/smoke and thrown items went
  to the surface, or crashed two levels down (`add_field` on an unloaded level). Now the
  shooter's z; `add_field`/`field_at`/`contains_field`/`field_uid_at` cope with a NULL tile;
  `process_fields` drops points it can't reach. (3) `Map::generate` now rebuilds
  `field_points` from the loaded tiles: the list kept stale local spots after every shift and
  level change (a miner camp's hearth two levels down crashed you on climbing back up), and
  fields loaded from a save were never processed.
- Save: block `XTRA` ... `XEND` after LOCKERS (tag lines; unknown tags skipped so later ones
  don't break older builds' reads): `serials` (contract serials + `next_cargo_serial`: crates on
  the ground matched the wrong job after a reload), `ap` (a save is mid-turn: loading sets
  `resume_turn`, and `main_loop` skips active items, AP gain, `start_turn`, healing once - before,
  every load refilled AP and re-ran hunger/timers), `breath`, `mons` (per saved monster, same
  order: has_post, post, asleep, angry, awake_until, shots_fired - guards left their posts and
  everyone woke), `fleetlockers k nl nh` (moored boats' lockers and hold), `derelict ...` (+hold
  items; `on_ship` restored if you stand on her). Older saves load unchanged and save in the
  new form.
- Load: `Item::load_data` now keeps `active` (lit things went out); carried active items are
  re-registered after a load, and `active_items` is cleared (it held pointers into the last
  game). Hull clamp re-applied after DECK's `recompute` (each reload added the plating bonus:
  50 -> 62/72). `entities.clear()` before `map->generate` (creatures it spawned were thrown away
  after their world-tile population was spent).
- Test log: ship lines no longer index `factions[-1]` for your moored boats (the log stopped
  there); they show `lockers n`.
- Not changed (by design): AI ships and their crews aren't saved (they sail off).
- Verified in isolated folders: the 3 crash repros (seeds 1-3, 2, 5, 7, 19) run clean; crate
  contract after reload = no-reload control; hull 50/72 stays; moored lockers kept; flashlight
  still on and draining; 21 asleep / guards posted kept; AP 50 kept; derelict + hold kept; an
  old-format save loads and resaves.

### 6.32 Wildlife (2026-12-19)
- No animal ever spawned: biomes.dat lists `monsters:` only for the city biome (zombies), so
  crabs, rabbits, dogs and wolves existed only through the debug menu; the "kill crabs" goal
  couldn't be done and raw/crab meat recipes had no source.
- `Worldmap::place_wildlife()` (worldmap_generate.cpp, by world terrain, not biome, so it
  works on loaded worlds whose biome grid isn't saved): beach / salt marsh / mangrove 1 in 3
  `crabs` 1-3; field, meadow, scrubland, wild orchard, moor, farm plot, burnt woods 1 in 4
  `mutant rabbits` 1-3; forest / deep forest / pine woods 1 in 7 `canis` 1-2 (never on
  `start_island`), else 1 in 6 rabbits. Not on the mainland or settlement footprints. Runs
  after `place_people` in generate, `set_start` and `advance_history`. Worlds made before
  (`has_wildlife()` false) get it on `load_game` and in `settle_start` (new game in an old
  world). Seed 1: ~1700 crabs, ~1100 rabbits, ~390 canis waiting in the world.
- Crab kinds weighted (monsters.dat `chance`): hermit 62, giant 30, gargantuan 8 (were even).
  Wolves drop 3-4 raw meat (`drop_loot`; they dropped none).
- Not done: animals don't come back once hunted out (spawns are spent when the area loads).
- Test: `{wild:genus}` goes to the nearest other world tile where that genus waits; log.txt
  `world animal spawns:` line.

### 6.33 Farming and rain barrels (farming.cpp, 2026-12-19)
- Construction `till a plot` (earthworks, digging 1, 20 min, `needs: soil` = z 0, outdoors,
  grass/dirt/tall or dry grass/wildflowers/bluebells/heather/underbrush/dirt mound, nothing on
  it) -> terrain `tilled soil`. `e` on it (`farm_interact`, also when standing on it) sows one
  portion of what you carry (`CROPS[]`): potatoes (a `potato`, 10 days, 4-7), carrots (`carrot
  seeds` packet of 6, 8 days, 3-6 + 2-4 seeds back), cabbage (`cabbage seeds`, 12 days, 1-2 +
  2-3 seeds), wheat (a sheaf of `wheat`, 14 days, 3-5). +Botany/3 at harvest; practice 1 sowing,
  3 harvesting. Growth counts only outside winter (sown in winter: "Nothing will come up
  before spring."). Stages by terrain: `planted soil` -> `young crop` (1/7) -> `growing crop`
  (1/2) -> `ripe crop`; left ripe to 160% it's lost (back to tilled soil).
- `Game::crops` (abs Tripoint -> {kind, grown minutes}) and `rain_water` (abs -> drinks, cap
  40); `farm_tick` every 10 minutes grows crops (loaded or not), sets the stage terrain on
  loaded squares, drops records whose square is no longer a crop/barrel. Saved in XTRA as
  `crops n` / `rain n` lines (`farm_save`/`farm_load`).
- Construction `rain barrel` (furniture: 6 planks, 10 nails or 6 dowels, a `funnel`, hammering
  1, 60 min, `needs: open_sky`; registered by `rain_barrel_built`). Catches per hour: drizzle 1,
  rain 3, thunder 6, snow 0.5, blizzard 1.5. `e`: drink (30 thirst a drink, up to 6) or fill
  your bottles (`fill_bottles`). Funnel: recipe (plastic bottle, cutting 1), outfitter $4.
- Items: potato, baked potato (recipe, near fire), carrot, cabbage, wheat (`grind flour`: 4
  wheat, hammering 1 -> flour), carrot/cabbage seeds, vegetable soup (boiling, fire), funnel.
  Outfitter provisions: potato, seed packets, funnel (settlers/faith/nomads/medics/traders by
  item); settler crates have potatoes, seeds and wheat; nomad crates potatoes and funnels.
- Only at z 0: `soil` refuses other levels, and sowing tilled soil off z 0 says "Nothing would
  grow here." (checked underground and upstairs).
- Watering: `Crop::wet` (minutes of moisture, a watering or any drizzle/rain/thunder sets 2
  days; dries 10 a tick, 15 in summer, not in winter) and `Crop::dry`. A crop grows only while
  wet (ripe ones just age); dry 4 days after it has started growing -> withered (lost). Seeds
  never watered lie dormant. Sown dry ("The ground wants water."). `e` on a growing crop under
  1 day of moisture waters it: 1 drink from your bottles, else from a rain barrel within 4
  tiles; botany practice 1. Saved as `crops2` (x y z kind grown wet dry); `crops` still reads.
- Tiles: crop terrains are `t_dirtmound+draw_crop` -> `draw_crop_tile` (tiles.cpp, `crop_look` from
  farming.cpp, by `TILE_AT`): soil dark when wet, pale when dry, under `sk_crop_<name>_1..3`; potatoes leafy
  bushes, flowering, then yellow with a tuber; carrots
  fronds, orange shoulders ripe; cabbages rosettes to round heads; wheat blades, stalks, gold
  ears; sown = holes along furrows. Tilled soil `t_dirtmound`, barrel `keg` (standing_object).
  `season_ground` keeps farm plots SG_BUILT ("crop" in the name made spring paint them green).
- Water containers (items.dat; a drink = volume 10, ~5 a litre): `5 L` / `10 L` / `20 L water
  tank` (capacity 250/500/1000; smithing at a lit forge + anvil: 1/2/3 steel bars + 2/3/5 scrap,
  mechanics 2/3/4), `watering can` (5 L, smithing, 1 bar + 1 scrap), `wooden watering can` (3 L),
  `wooden bucket` (8 L), `wooden cask` (20 L, planks + 2 scrap) - wood recipes. Empty volumes are
  small (a full one's bulk is its water). Outfitter: watering can (settlers, faith), bucket
  (settlers, nomads), 5 L (traders, military, nomads), 10 L (traders, military); crates and
  hardware stores. `water_vessel` (market.cpp): only bottles, cans, tanks, watering cans,
  bucket and cask take water in `fill_bottles` (paper boxes and bags used to). A watering can
  with water in it (`can_water`, farming.cpp) waters the plot and every growing crop in the 3x3
  round it under a day's moisture, a drink each, one action.
- Camera (camera.cpp): tilled/planted soil shows as furrows ('='); young/growing/ripe crops are
  PR_CROP props named "crop <kind> <stage>" (classify looks up the crop record), drawn per crop
  and stage standing in their furrows - potato haulm (white flowers, then yellowing, tubers),
  carrot fronds (orange shoulders when ripe), cabbage leaves then round heads, wheat stalks
  going gold with ears. The rain barrel is PR_BARREL: staves, two iron hoops, a funnel.
- Not done: pests, islanders' fields.
- Test: `{farm:x}` logs crops (% grown, stage) and barrels; `{grow:days}` adds growing time to
  every crop and sets stages now; `{farmtime:hours}` runs the farm clock only (drying, rain,
  growth); `{rainfill:n}` sets every barrel.

### 6.34 Spoiling food and curing it (curing.cpp, 2026-12-19)
- Food with `spoils: <hours>` (items.dat; hours it keeps at 15 C) rots. `Item::rot` = minutes
  of spoiling at 15 C, `Item::rot_turn` = turn last brought up to date (-1: unset, starts when
  first ticked; old saves' food starts fresh). Saved as `Rot: rot turn`. Rate `rot_rate(c)`:
  0 at or below 0 C (frozen keeps), 0.15-0.4 under 5 C, 0.4-1.0 to 15 C, then +6%/C (cap 3).
  `Game::air_at(wx, wy, z, turn)` (climate.cpp): the place's air without weather; below
  ground a steady 8 C (a cellar keeps food ~1.7x longer). `freshness()` 0 fresh, 1 old (last
  quarter, "(old)" yellow), 2 rotten ("(rotten)", >= 100%). Shelf lives: raw fish 24 h, raw
  meat 36, crab 18, cooked dishes 48-96, fruit 5-30 days, potato 60, salted 40-45, smoked
  20-25, dried 60, cured meat / salt fish 100, dried fruit 80. Packaged food and grain keep.
- `food_tick` (main loop): every hour `age_all_food` - pack, wielded, boat lockers, owned
  boats' lockers, derelict holds, and every item on every loaded submap by its own world tile
  and level; a stack whose clock is more than 2 h behind (an area just loaded) catches up in
  3-hour steps of that tile's day/season warmth. Measured < 1 ms.
- Rotten food: eating asks first ("It's rotten. Eat it anyway?", both `E` and the item
  screen), gives half its food and 85% `STATUS_FOOD_POISON` 4-8 h (speed -15, Str -2, Dex/Per
  -1; every 15 min 1 in 4 you throw up: stomach emptied, thirst +25, any activity stops).
  Raw meat 25%, raw fish 10%, crab meat 30% give it too (data `effect:`). Rotten food is no
  ingredient (`item_amount` in workshop.cpp counts 0), no quest hand-in (quests.cpp), worth
  nothing at an outfitter ("Nobody wants that - it's rotten."); old is half price. Food
  stacks only with food as fresh (fresh/old/rotten), averaging age by quantity. Crafted
  food takes the oldest ingredient's age fraction (`TAKEN_ROT`, capped 95%).
- Salt (`salt`, misc): outfitters (traders, nomads, faith, military, medics $3), settler/
  trader/nomad crates, food shelves; recipe `boil sea water for salt` (boiling 1, beside a
  fire and `near: sea water` = `near_sea_water()`: a water tile whose world tile or a
  neighbour is salty, not a lake/river/pond tile) -> 2. `salt meat` / `salt fish`: 2 raw + 1
  salt -> 2 salted (keep ~45 days, salty: water -4). `soak salted meat and cook it`.
- Racks (constructions, furniture: `drying rack` 4 tree branches + rope, `smoking rack` 6 +
  rope; cutting 1; terrains with movecost 0, debris branches). `racks` (abs tile -> kind +
  `Rack_item {Item, done 0..1000}`, max 12 pieces; save tag `racks` in XTRA, items in
  save_data form). `e` on one (`rack_interact`): a menu headed by its conditions and what
  hangs there; hang a stack (raw/salted meat or fish; fruit on the drying rack), take down
  what's ready or spoiled, take everything down (unfinished starts over, asks). Every 10 min
  `rack_tick_now`: drying ~28 h in clear sun (x1.6 day, x0.5 night, cloud x1/0.4, fog 0.15,
  indoors 0.5, below 8 C x0.6, freezing x0.3, over 25 C x1.3, underground barely), rain or
  snow outdoors sets it back 8 a tick; smoking ~10 h with a `fire`/`hearth fire` field in the
  3x3 round the rack (only while it's on the loaded map), none without. Salted pieces cure
  x1.5 faster and spoil far slower; hanging slows spoiling (drying x0.6, smoke x0.3, halved
  again past half done). Done -> drying: dried meat / dried fish / cured meat (salted) / salt
  fish (salted) / dried fruit; smoking: smoked meat / smoked fish (charges now 1 a piece).
  Output keeps the piece's age fraction. A rack that's gone (smashed, taken apart) drops what
  hung there on its tile on the next tick. The old quick `smoke meat`/`smoke fish` recipes are
  gone. Racks aren't carried into a new character's game in an old world.
- Drawing: tiles `t_dirt+draw_rack` (`draw_rack_tile`: `sk_rack` / `sk_smoke_rack`,
  up to 6 `sk_strip_raw/done/rotten`; `rack_look`), camera
  `PR_RACK` (pname "rack kind pieces cured rotten").
- Fixed on the way: `Entity::remove_item` took 1 off a stack whatever count was asked (now
  the count; 0 = all); the item screen's drop removed one and dropped the whole stack
  (duplication) - now removes the stack; `Player::add_item`/`Entity::add_item` dropped an
  item on the ground when it failed to stack with the first of its kind (named items too) -
  now tries every stack, else a new one; `menu_vec` takes a several-line title and escapes
  `%` (putstr_raw printf's twice).
- Test commands: `{curing:x}` (racks and carried food with rot %), `{spoil:hours}` (winds
  perishable clocks back - pack and 25 tiles round - and catches up; logs ms), `{racktime:h}`,
  `{rot:name=pct}`, `{temp:x}` (air, cellar, poisoned?, stomach, thirst), `{craft:recipe}`.

### 6.35 Traps (traps.cpp, 2026-12-20)
- Construction category `traps`, 13 kinds (needs: `ground`, `pit_site` = soil to dig in or a
  `hole`, `by_tree` = open ground beside a tree, `hole` for the fire trench). Skill gates (user's
  request: easier and harder traps by level): survival 1 snare (fibre/rope), tripwire (rope + 3
  bottles/cans), stake pit (6 `wooden stake`, digging 1); construction 1 nail board, broken glass;
  survival 2 deadfall (log, branches), net trap (`fishing net`, by a tree); construction 2 covered
  spike pit (8 stakes + cover, digging 2), fire trench (on a dug pit: 1 bottle of `lamp oil`, or
  vodka/rum 10, + 4 branches); survival 3 spring spear (by a tree); construction 3 swinging log
  (by a tree), covered iron spike pit (+ mechanics 2, 6 `iron spike`); `set a leg-hold trap`
  (the forged item; no digging, so it can go on their ground unseen).
- New items: wooden stake (recipe from a branch, cutting 1), iron spike (smithing x3, mechanics 2),
  leg-hold trap (smithing, mechanics 3, anvil + tongs), lamp oil (liquid in a glass bottle, 2
  portions; garages, hardware, nomad crates, the lamp oil cargo crate; poisons if drunk).
- Each trap is a terrain (armed / second state: sprung, uncovered or burning) plus a record
  `Game::traps` (abs Tripoint -> kind, uses left, burn turns, ground it was set on), saved in XTRA
  as `traps n` (x y z kind uses burn under, spaces in `under` as `_`). `trap_at` makes a record for
  a trap terrain that lacks one and drops one whose square is no longer a trap (never for an
  unloaded square). Trap terrains keep movecost 100: nothing paths round them.
- Who steps in (user's rule): everything - zombies, animals and islanders. `Entity::move_to` calls
  `trap_step(this, was)` after any move. An islander or a ship's crewman caught (held or hurt) is
  YOUR attack: `trap_provokes` -> `provoke_islanders` / `ship_provoked` (verified: a settler fell
  into a stake pit in Windstead and the Free Families turned on the player). Damage is dealt with
  `player_acting` set, so kills count as yours (`Monster::trap_kill` -> survival practice in
  `kill_practice`). Tripwire is harmless and never an attack.
- Effects (`trap_step` switch): damage dice, `Monster::trapped` turns held (`trap_pinned`: pit or
  net, can't fight; snare/leg-hold: still attacks what's in reach - Monster::take_turn), size
  rules (tiny creatures don't set off tripwire, spear, log, leg-hold or a covered pit; snares
  hold small game 20-40 turns, snag people 1, large tear free; huge tear nets apart and wrench
  out of leg-holds), wear (`uses`: stake pit 3, nail board 8, glass 12, spike pit 6, spear 5;
  spent pits go back to `hole`, the rest to the ground they were set on), the swinging log knocks
  its victim back a square. Pits fill: corpses on the square >= 2 (stake) / 3 (spike, iron) and
  it's walked across.
- Tripwire: 30-volume clatter (`make_sound` only when unseen, else `wake_sleepers`), sets
  `trap_alarm` which `sleep_interrupted` / `work_interrupted` / `danger_near` turn into "your
  tripwire rattled", and lights every fire trench within 3. Fire trench: `e` lights it (fire
  quality or a nearby fire); burns 80 turns as a `fire` field kept alive by `trap_tick`, 1d6 a
  turn to what's in it, 2d6 stepping in; then back to `hole`. Creatures path round a lit one.
- You step round your own traps (+50 AP) unless light <= 3 (night), then 1 in 3 you're caught
  (the same effects, "your own ..."). `e` on a trap (`trap_interact`): set it again, haul out the
  bodies, cover a pit again (4 branches, 3 fibre), fit new stakes, set it alight, take it apart
  (some materials back), pick up a leg-hold trap. Site check refuses building anything on a trap.
- Tiles: tileset sprites where they exist (`tr_light_snare`, `tr_snare`, `tr_tripwire`,
  `tr_nailboard`, `glass_shard`, `t_pit_spiked(_covered)`, `tr_blade`, `tr_boobytrap`,
  `tr_beartrap`, `beartrap`); `tr_*` keep their picture in `bg`, so `blit_ref` now draws an upper
  layer's bg when it has no fg. Our own `sk_trap_<kind>`:
  snapped tripwire, deadfall set/fallen, net spread/heaped, brushwood in a trench, log slung up /
  swung down, iron spikes.
- Camera: `PR_TRAP` props named by terrain (`prop_box` / `prop_cell`): peg and noose, stakes and
  wire with bottles, plank with nails, glass glints, propped / fallen log, net on the ground with
  its line into the tree, net heap, bent sapling with lashed stakes, slung log on ropes, steel jaws
  open/shut, brushwood in a trench; open pits are a dark hole with an earth rim and stakes or iron
  spikes standing up; covered pits a mat of brush (`#`). Burning trenches show the fire field.
- Reload: XTRA `montraps n` (index into the `mons` order, turns held, pinned, action points)
  for every creature held or below zero AP; `ap` is restored whatever its sign. A trench doused
  by rain is re-lit each turn while it has burn left (`trap_tick` checks `field.is_valid()`).
- Not done: islanders don't set traps of their own; nobody but you knows where your traps are.
- Test: `{traps:x}` logs every trap (state, uses, burn, under, bodies, light level) and every
  held creature;
  `{clearmon:r}` takes every creature within r off the map (quiet test bench). Recipe used:
  `{goto:200,50}{clearmon:40}` + grass cleared with `{ter:grass,..}`, `{ter:<trap>,0,-2}`,
  `{mon:zombie,0,-4}`, `........` (seed 1).

### 6.36 Roofs, things adrift, one hull shape (2026-12-22)
- `Game::under_roof(local[, known])` (game.cpp) is what "out of the weather" means now, not bare
  `TF_INDOORS`: concrete/dirt floors have no `indoors` flag because they're used outside too, so
  those count when walls/doors/windows close them in (flood fill, max 150 squares, any grass,
  water or open air = outside); walls, doors, counters, stairs follow the floor beside them. Pass
  a `known` vector to share answers over one map. Used by the tiles weather pass (rain/snow
  clipped per pixel, no fog inside the room you're in), body_tick, rain_on_fire, the camera's `inside`.
- `Game::sight_to(target)`: fog/rain/snow cap your sight outdoors, not across the room you're in
  (`light_no_weather`). Used by the player's can_see/can_sense, look, V list and the tiles view.
- Things adrift (sea.cpp): crates, rafts, bottles and wrecks are put down past the view's edge,
  ahead of the bow (`drift_in(Drift_kind)`, `find_drift_spot`), and announced by `drift_sighted`
  when they come into view (`drifters`, not saved). A wreck is a real derelict fishing boat with
  1-2 crates round her, half the time drowned crew. `ship_swamped(si)` = derelict, not yours,
  hull <= 1/4: drawn heeled and half under, can be searched/stripped, can't be claimed; needs
  no save field.
- Harbor: Enter or the number on cargo bound for that harbor delivers it.
- Test commands: `{drift:0-3}` (crate raft bottle wreck), `{head:dx,dy}`, `{wetroof:r}`.

### 6.37 Crash logs, bug hunt fixes (crashlog.cpp, 2026-12-27)

- **Crash logs**: a crash writes `crashlogs/crash-<date>-<time>.txt` (scripted runs: into their
  `--out` dir), and 30 s without a turn or a key read, while not waiting for a key, writes
  `freeze-...txt` (at most 5 a session; the game carries on if it was only slow). In the log: what
  went wrong, the game at the start of the turn (`Game::note_state`), last 80 keys, last 30
  messages, call stack. The handler reads only fixed buffers filled as the game goes
  (`crashlog_key/_message/_state`), never the Game. The report is written by its own thread, so a
  stack overflow is logged too. Function names come from the exe's symbol table (don't strip it);
  `tools/crashlog.ps1 [log] [-Exe snakeskin_dev.exe]` adds files and lines, but only with the
  same build that wrote the log. Linux gets signal handlers, the web build nothing.
  A slow job that never reads a key or takes a turn should call `crashlog_beat()` now and then.
- Test command `{crash:null|abort|throw|overflow|freeze}`. All other test commands need a game
  in progress and do nothing at the start menu.
- `path_a_star` returns an empty path when start == end or either is off the grid. A hurt
  settler "fleeing" to its own square at the map's edge walked off the arrays: crash or freeze.
- `Entity::sheath_weapon` empties the hand (it used to copy the weapon into the pack).
  `Game::wield_item(Item)` is the one way for the player to swap weapons; Esc changes nothing,
  `-` puts the weapon away, no room asks to drop it.
- Lists lettered a-z must not also take `q` for "leave" (outfitter, lockers, ship's hold, photos).
- Outfitter: 26 of your things a page, `<` `>` for more; part-used ammo boxes are priced by
  what's left.
- Popups wrap at 76 characters (`popup_lines` in window.cpp); menus don't.
- Faction names from places like "The Breakwater" drop the second "the" (`bare`); old saves are
  mended on load (`one_the`).

### 6.38 Waters, notes and treasure, shelves, fair pay (2026-12-30)

- **Territories** (history.cpp `pick_island`): a people with a harbor settles close to it and hardly
  ever nearer to someone else's; newcomers and nomads look for open sea; bandits go anywhere. Only a
  far shore breaks away in a schism, and it takes what lies nearer to it. `finish()` keeps a minimum
  of civil harbors (founded in their own waters). ~87% of harbors have their own people as nearest
  neighbor (61% before). `History::waters_of(Point)` / `reach_of(s)`: whose waters (bandits, nomads
  hold none).
- `Game::enter_waters`: the HUD place line says "<faction> waters" aboard, and crossing in logs a
  buoy line by faction type, once a day per people. Crossing or visiting puts them in `factions_met`.
- **Political map in play** (`legends_browser(world, true)`): only charted tiles, known harbors, met
  peoples (`faction_known`). From the worldgen screen it shows everything. The Legends lists still
  name everything in play. The chart has no grid; its panel says whose waters are under the cursor.
- **Yards** (`Game::yard_level`): 0 skiffs and small jobs, 1 (140+ people) trawlers, engines, machine
  gun, 2 (400+ people or the biggest town) cutters, coasters, cannon. Military count x5/4. Lairs: 55+
  people for cannon. Parts in the deck editor follow it (`yard_fits`). What's out of reach is greyed
  "not here".
- **Shelves** (`outfitter_left`, market.cpp): stock from a hash of place, item and delivery (every
  2 days), scaled by size; `shops[key].delta` holds what you bought and sold. Water, jerky, bandages
  and rope never run out by themselves. A new ware needs only its row in the list.
- **Job pay** (`voyage_pay`, port.cpp): by the league, more per league the further; crates, goods and
  danger only add a share (4 crates = x1.6). Medians: $36 at 5-10 lg, $141 at 20-30, $450 at 45+.
- **Stripping a ship** is `WORK_STRIP`, an hour of real time; the haul goes in her hold
  (`finish_strip_ship`), and she sinks once empty and you're off her. `ship_hold_menu`: a-z take, A-Z
  into your lockers, `,` all to the pack, `.` all to the lockers.
- **Castaway rafts** need 3 (at worst 2) leagues of sea all round, else a bottle drifts in instead.
- **Notes** (notes.cpp, key `N`): a bottle's note is kept in `sea_notes`. Words, a cache on a wild
  island ("10 paces north of the pine with a red rag, on an islet several leagues west of X"), or a
  cache in a fallen village. The chest is real: `place_cache` runs when the island loads, puts the
  marked tree and the spot down, `dig_for_cache` (e with a shovel) finds it. A note names the
  reference island, never the exact spot, and puts nothing on the chart (6.45).
- Marked trees: `lightning-struck tree`, `cross-cut oak`, `rag-tied pine` (terrain.dat,
  `draw_tree_mark` in tiles.cpp, camera tree styles 4-6). Loot: `items_sea_chest*`.
- Save tags (optional, in XTRA): `stripped`, `shop`, `met`, `note`.
- Test commands: `{bottle:0-2}` (words, cache, ruins), `{cache:go|tree|dig|x}`, `{economy:x}`,
  `{holdings:x}`, `{click:x,y}` (mouse, in pixels).

### 6.39 Looks, settings, own notes, boarding, gunboats, faction styles (2026-12-30)

- **Settings** (settings.cpp, key `O`, also on the title menu): checkboxes for the alerts that let go of
  a held key or stop a swim (`SETTINGS.stops[ALERT_*]`). `release_held_keys(serial, alert)` logs
  "You spot ..." with what and where. Kept in `save/settings.cfg`, not in the world's save.
- **Looks** (looks.cpp, `l` on the role screen): hair, hair color, beard, eyes, skin. `Looks` sits in
  `Start_choice` and `Player`; unset (older saves) draws the old way.
- **Own notes** (notes.cpp, `NOTE_OWN` = kind 3): in `N`, `w` write, `e` change, `t` retitle, `d` throw
  away. Player-typed text goes through `plain()` so a `<c=...>` can't turn into a color, and saves
  escaped. The print functions in window.cpp no longer format twice: write a plain `%`.
- **Boarding** (`Game::gangway`, helm.cpp): walk at any ship within one water tile that isn't under
  way, crewed or not; it steps round whoever stands at the rail. `on_ship` keeps her from despawning.
- **Raids** (`raid_weight`, sea.cpp): anywhere, but about 20x likelier within 8 leagues of a lair than
  far from all of them. `waters_of` returns bandit waters where nobody else holds them.
- **Gunboats** (ships.cpp, `cannon` on a ship): rare (`gunboat_odds`), five crew, a cannon that fires
  at range (`ship_cannon`), worse at a moving boat. Claimed, she keeps the gun on her foredeck and a
  few shells; stripped, the gun is in the haul.
- **Faction styles**: clothes from the DRESS table (tiles.cpp) and matching camera colors; walls and
  floors from `faction_materials` (port_gen.cpp). Bandits: turbans, keffiyehs, long shirts, chest rigs,
  AK-47s on riflemen; mudbrick villages with walled yards and rugs. Only clothes and gear differ,
  faces are as mixed as everyone's. New ground is only laid where a map hasn't been generated yet.
- **Bandit names** (bandit_names.cpp, `History::bandit_name(male)`): four peoples (North Caucasus twice
  as likely, Georgian, Armenian, Azerbaijani), first name and surname from the same one, mostly from
  behindthename.com. Women's surnames take -a only after -ov, -ev, -in. A short list keeps real,
  well-known people from turning up. Used for bandit leaders, "X's Raiders", job givers in lairs and
  any bandit met (`Game::person`). `{banditnames:n}` logs samples.
- Save tags (optional, in XTRA): `looks`, `visiting`, `gunboat`; `note` kind 3.
- Test commands: `Dg<kind>{enter}` biggest harbor of settlers|military|faith|traders|bandits|nomads|
  medics|machinists (`<kind>2` a village or camp beside it), `D l 6` a gunboat, `{alongside:gap}` your boat beside
  the newest ship, `{abandon:x}` kills her crew, `{raids:x}` raid odds by distance from a lair. `{names:x}`
  names of people about and of lair job givers, `{hp:all}` full health.
  Scripts that start worlds should pass `--save-dir` so they stay out of `save/`.

### 6.40 Diesel, asking how much (fuel.cpp, 2026-12-30)
- The user: about 40 cents a league for a skiff, 70 leagues a tank, limp along when it's dry.
- `Boat_class::tank` (litres) / `burn` (ml a tile at ahead 2): skiff 35/20, cutter 60/30, trawler 90/36,
  coaster 160/56, raft 0/0 (no gauge). `Boat::fuel`, `fuel_max` are in ml. `burn_rate(throttle)`: ahead
  1/2/3/4 = 75/100/125/150 %, +10 % an engine level, +15 % a motor. `burn_fuel` after each tile made under
  power (`boat_step`); messages at a quarter, a tenth and dry. Dry: `max_throttle()` is 1. HUD line "Diesel n/m L".
- Sources: harbor key `u` (`fuel_dock`, 80 c/L x the market's fuel price held to 80-125 %, less barter), item
  `diesel can` (charges = litres, 10; `a` pours), crate of fuel (40 L: tank, then cans), lugger (20 L at
  1.5x), empty ships (`ship_fuel`: 10-60 % of a tank, rolled at the first look; `siphon_ship`; stripping
  drains her too). Crewed ships don't track fuel. Bought boats come full; a claimed ship keeps her tank.
- Save tags (optional, in XTRA): `fuel`, `fleetfuel`, `wreckfuel`; missing = a full tank (old saves).
- `amount_popup` (window.cpp): the one way to ask how much. The user wants it wherever the amount is
  open: repair, fuel, siphoning, pouring a can, filling bottles, market and outfitter, selling a load,
  taking several of a kind off a ship. It opens on all you can have (buying goods opens on 1), up/down wrap
  round, digits type, and with only one to be had it doesn't ask.
- `ware_label` (market.cpp): the outfitter lists how much a price buys, "9mm (50 rounds)".
- Test command `{fuel:ml}`; `{chart:label}` logs fuel, position and cash.

### 6.41 Machinists, a mix of peoples per world, own sprites (2026-12-30)
- The user: every faction the best at one specific thing, and not all of them in every world. Agreed for
  later, only when asked: shipwrights, refiners, scholars, salvors, gunsmiths, a real specialty for the
  faith. Nothing that could be had before may come to depend on a faction that can be missing.
- **Mix**: settlers and bandits always; of the rest (`WORLD_PEOPLES`, world_params.cpp) `pick_mix` takes 3-5
  from the seed, without the dice. `WP_PEOPLES` 0 = at random, else bits `1 << Faction_type` (bit 0 marks
  "picked by hand"); on the settings screen Left/Right and Space. The result is `World_params::mix`, saved as
  `mix` in the WORLD_SETTINGS line; a world without it has the old five and no machinists. `civil_type(true)`
  deals each people a flotilla first; `finish()` founds a harbor for any that has none. A seed's land is
  what it was, its history isn't. A new faction: enum, `PEOPLES` (history.cpp), `WORLD_PEOPLES`, and never
  `OLD_MIX`.
- **Machinists**: `Game::engine_pct(settlement)` = percent of the usual price, 0 = not machinists; 50 at your own
  faction's yards once the story is done. Engine levels to 4 (`WORKS_ENGINE`; other yards `MAX_ENGINE` 2), any
  yard of theirs to 3, level 4 from yard level 1; the move cost floor is 17 past level 2, else 20. `Boat::tuning`
  0-3, -15 % burn each (key `t`); XTRA tags `tuning`, `fleettuning`; lost with a trade-in.
  Town: `sheet metal wall` (`draw_wall_sheet`; camera tex 12), concrete floors, paved straight lanes,
  machine shops (`H_WORKSHOP` with `GEAR`). Item group `crate_machinists`, cargo "engine parts", `PARTS` and
  `DRAWINGS` jobs, roles `ROLES_MACHINISTS`, story The Great Engine (scrap, drawings from a landmark, steel,
  bandits, an island) -> an engine yard colony. Emblems cog, propeller, spanners, anvil.
- **Sprites of our own**: `tools/add_sprites.py` puts them below the tileset in tiles.png as `sk_<name>`; run it
  again after convert_tileset.py. `tools/tile_audit.py` lists what has only a letter: nothing now but
  militiaman and veteran guard, which are drawn as people. Run it after adding anything.
- `ground_under` (whole rule: 6.42): an anvil, forge, workbench or rack beside a `room_floor` stands on that floor. Concrete floor
  is `indoors` now (rain came through).
- No pits, trap pits or mounds above ground level (`site_ok`); filling an old one up there leaves boards.
- Test commands: `Dgmachinists~`, `{view:<kind>2}` centres on that village, `--set peoples=239` = everyone.

### 6.42 Pictures and what's behind them (2026-12-30)
- The user: nothing on the map may show as a letter, and every background must match what a thing stands on.
- Order in `draw_tiles_view`: ground (pass 1), season (2b), then furniture, items and fields (2c): the
  season's green and snow used to be painted over whatever lay on the grass.
- `stands_on_ground` (cached by name) = plants, `standing_object`, aliases that start with a ground tile, and
  any terrain whose sprite leaves part of its square bare (`shows_ground`, `tiles_cover`). They're drawn over
  `ground_under`: the commonest ground within 1, then 2, 3 tiles. Indoor things take the room's floor, fences,
  walls, flags and rubble the commoner side, plants only soil (or water right beside them).
- New sprites must look like the tileset's (the user, 2026-12-30: flat icons with black outlines didn't). Its
  items are small shaded paintings: grain, muted colours, a soft dark rim, about 130 shades and 18 x 15 px. So
  look through the tileset first (it has fish, tins, bowls, tents, engines) and make the new one out of its
  pictures: `dye`, `turn`, `size`, `keep`, `put`. Only what it has nothing for is drawn, with `paint` (big, lit
  from the upper left, then shrunk). Compare them side by side with their neighbours before calling it done.
- Boulders (hay heap in grey), graves, the churchyard fence (`sk_picket_h`, turned `t_fence_h`, with its `_v`
  twin) and flags (`cloth` in `draw_banner`: woven, folds, dark rim) are tileset art.
- Since 2026-12-31 so is everything that used to be drawn in code. The pier is the dock's boards, side beam and
  post heads (`draw_pier_tile`; boards lie across the longer run). What's set in the ground or a deck is seen
  from straight above (the user turned down upright pier posts). `JOINED` in add_sprites.py: families with all
  six multitile pieces (`sk_wall_*`, `sk_floor_rug`, `sk_ore_*`, `sk_buried`, `sk_pool`), made with `like(base,
  f)` from a tileset wall or with `lode(arms, ..)`, an uneven patch that reaches toward its own kind.
- Boats (`draw_vessel`): the hull is shaped in code at any heading, 1.27x on diagonals, blunter with more beam,
  and laid with `sk_boat_deck` / `_plate` / `_rail` read a pixel at a time (`tiles_texel`), in 24ths of a tile so
  her pixels match everyone's when zoomed in. Paint and plating dye them. Parts are `sk_deck_*` (vehicle parts
  without the red car round them), turned with her by `blit_turned` on a diagonal; those on the foremost squares
  are smaller and further in. Rafts, the gunboat's gun and nets are sprites laid by `blit_turned` too.
  Anything on or beside a ship goes through it: it keeps to the map and to what you can see. `tiles_blit` does
  neither (a ship out of view once flew her flag over the side panel).
- `CUTS` in tools/add_sprites.py: stairs, holes, pits and mounds with the floor or earth painted into them
  taken out (`sk_cut_*`). A sprite with a ground baked in goes there.
- Corpses (`draw_corpse`): the creature's own picture on its side (crabs, rats, rabbits, spiders on their
  back) in blood, people in the clothes they died in: `Item::set_body(uid, faction)`, saved as `Body:`.
  `draw_pile`: loot lies small on top of a body. In photos: `item_decal`.
- `draw_mark`: the boat gun's aim, dots and a cross-hair.
- Look at the picture, not only that there is one: a gold ring was a watch, machinery a letter "&".
- Tests: `{things:terrain|bare|furniture|item|corpse|field,<ground>,<page>}` lays them all out round you,
  `{body:guard,1,0}`, `{aimgun:1}`, `{dress:class,plating,paint,hx,hy,part,part..}` (your boat becomes that one),
  `{sow:kind,days,wet,dx,dy}`, `{hang:raw meat,n,done,smoking,dx,dy}`. After `{ter:..}` a shot needs a redraw: put
  `.` or `{zoom:24}` before `{shot:x}`. `D l` asks for a number and Enter (`Dl6~`).
- Ceilings in photos come from `under_roof` (what keeps the rain off): counters, stairs and stoves have one too.
  Earth and rock walls in photos (`tex` 6) are lumps from `rough()`, eased noise that runs on from square to
  square, with ore in streaks; plaster is `tex` 13.

### 6.43 What joins up, shores, tall trees (2027-01-01)
- The tileset draws everything that turns (doors, windows, benches, `@edge` walls, `t_fence_h`) for a
  north-south run. `draw_id` turns it a quarter for an east-west one (`lies`: neighbours both sides beat one
  across). Glass doors are the exception: drawn for an east-west wall.
- Fences with `_h` + `_v` twins: each way its own picture, and at a corner the half of each that goes to a
  neighbour (`blit_part`). `field fence` = `sk_field_h/_v`.
- A multitile short of pieces (pool table, sofa) is put together in quarters from its corner and its edge or end
  (`blit_pieced`). The tileset's glass wall had corner and T swapped; add_sprites.py puts them right, so run
  it after convert_tileset.py.
- Water (`draw_sea`): `sk_water_shallow` / `_deep` have no bank of their own. Under them goes the commonest
  land beside them (`shore_ground`), and shallows under deep water. Ripples only on open water.
- Big trees are two squares high, like the flags: `tall: <terrain> = sk_tall_x[+mark]` in tiles_map.txt, `sk_tall_x`
  the square itself, `sk_tall_x_top` the one north of it (and `_season_winter` of both), made by `tall()` in
  add_sprites.py. `draw_tall` paints them after the creatures, far ones first, the season a pixel at a time
  (`season_pixel`), top see-through where somebody stands behind it. Small and fruit trees stay one square.
- After touching any of this, lay out rooms, corners, T and crosses with `{ter:..}` / `{furn:..}` and look.

### 6.44 Hand-drawn tiles (drawn.cpp, 2027-01-01)
- The user is redrawing every picture by hand: no AI art, no one else's. The editor is 629fm.com/admin/tiles (repo
  `Desktop\629fm-N`, `docs/snakeskin-tiles.md` there: storage, history, file format). A pushed tile replaces ours
  from the next build on, the others stay.
- **The game never goes online** (the user, 2027-01-01, after a first version asked the site once a minute).
  `.github/workflows/tiles.yml` does: every half hour `tools/get_tiles.py` fetches the pushed tiles into
  `gfx/drawn.tiles`; if they changed, it commits that as github-actions[bot] and starts build.yml. So origin/master
  moves by itself: `git pull --rebase` before pushing. Don't edit `gfx/drawn.tiles` by hand.
- `drawn.cpp` reads the file once, at the end of `tiles_init`, and refuses a damaged one. A key that's an id of
  `tiles.idx` goes over that cell (`tiles_patch`), `id.bg` over the picture behind it, 24x48 over the two cells of a
  tall tree.
- `x_...` keys are pictures the code makes, read with `drawn_picture`: `x_logo_<motif>` (17x17, own colours,
  never mirrored; `nearest_scheme` avoids fields it would be lost on), `x_badge`, `x_flag_0..3` (blue cloth takes the
  faction's colour), `x_hull_<class>` (bow up, dyed), `x_body_m/f`, `x_hair_n`, `x_beard_n` (drawn in fair skin and
  brown hair, dyed along `SKIN` / `HAIR_COLOR`). A new or changed one needs its branch here.
- **After adding or renaming pictures** run `python tools/tile_editor.py <629fm-N>/629fm/apps/web/src/data/tiles` and
  commit that in 629fm-N, or the editor doesn't know them. New code-made pictures go in `tools/tile_editor_drawn.py`.
  Never reuse a key, a motif's number or a hair's index for something else: drawings are kept under it.
- Check: a `gfx/drawn.tiles` of every original picture must give the same screenshots but for logos.

### 6.45 Less handed to you: weather radio, bottles, jobs (2027-01-01)
- The user: weather off by default and only with a device; a bottle that shows you the island isn't realistic; no
  island outlines for a delivery.
- **Weather radio** (`WEATHER_RADIO`, game.h; item in items.dat, the tileset's `radio`): `has_weather_radio` = in hand, in
  the pack, or in the lockers of the boat you're aboard. `prepare_chart` sets `Worldmap::chart_radio`; `w` switches
  `chart_sky` (off in a new or loaded game) and does nothing without one. `a` on it opens the chart with the weather on.
  $150 on every outfitter's tools page, and in some crates, sea chests, pawn and hiking shops.
- **Bottles**: no outline, distance or chart link for any note out of the sea; only your own notes (`NOTE_OWN`) open the
  chart. Ruins notes say "the village", not its name. `note_landmark` and the choice of site prefer a reference
  island that's on your chart, since the name is all there is to go by. Notes read before this keep their text.
- **Jobs** mark the harbor or the one spot. Arriving at a harbor tells you only of that harbor (6.46).
- Title menu: Quit is last, after Settings; rows 5 and 6 are drawn in code over i_starting_menu.cuss.

### 6.46 The chart in the game's own art, notes on it, more settings (2027-01-02)
- The user saw a first version and wanted: no coordinates, no compass, no faction logos on the map itself, no
  snapping, nothing smooth or bright; it should look like the game. Don't bring those back.
- **The cursor is always the middle of the map** and a key moves it one league at every zoom (it used to move two
  or four, so many harbors couldn't be pointed at). HJKL jump. A drag moves the chart, the wheel zooms.
- **Ground** (`draw_chart_ground`, navdraw.cpp; the minimap uses it too): `tile_art(id)` reads a 24x24 tile's pixels
  (hand-drawn ones included), laid at the game's pixel size and cut to a rounded coast with hard edges.
  `LAND_LOOKS`: world terrain -> ground, tint, what grows on it. Only charted tiles are ever read. It's laid out in world
  pixels, so it keeps still under a moving view.
- **Marks** (`draw_chart_icon`): one set of pixel pictures for the chart, the minimap and the legend; change them there
  only. All are sprites from tools/add_sprites.py (`sk_map_*`; only your boat's arrow is drawn in code). Settlements:
  `sk_map_camp|hamlet|village|town|ruins`, under 70, 200, 600 people or more, flying a flag in their owner's colour, half size at 3-4 px a tile, double at 24. The marked harbor has a pin.
- **Whose waters**: pointing at a people's harbor or waters shows their emblem, name and standing in the panel and a dashed
  line round their waters (`chart_waters`, filled in while the chart is open). Only peoples you've met.
- **Notes on the chart**: `m` puts one on the league under the cursor or renames it, `e` writes more, `d` throws it away.
  They're `NOTE_OWN` notes with `mark` = 1, so they're in `N` too, where `m` takes one off or on the chart.
- **Settings**: `SETTINGS.load()` ran before `SAVE_DIR` was set and read `/settings.cfg`, so nothing survived a restart.
  Scripted runs hid it (their own folder); with `--save-dir` they now keep settings there like a real game.
  `SETTINGS.opt[OPT_*]`, table `OPTIONS` in settings.cpp: a new one needs a row there and an enum entry. Time lapse, shots,
  asking before going ashore, autosave (`Game::autosave`: at each harbor or every day; off), view size (also
  remembers `[` `]`), 24 h clock, Fahrenheit (`temperature_text`), rain and snow, lightning flash, the chart's zoom, names, waters.
- `putstr_raw` prints its text as it is: it used to take a "%" in a note's title for a format.
- Test commands: `{click:x,y}` then `{drag:x,y}`, `{wheel:up|down}`. The chart opens with `:`.
- **What's built** (survey.cpp): `Game::survey`, league -> 24 x 24 letters, for every league you've seen that's on the loaded
  map and has something built. The user called raw tiles ugly (scraps of wall, black roads, speckled ground), so it's a
  little map instead: `raise_roofs` puts everything walls shut in under one roof (wood or stone, ridge the long way, dark
  eaves), roads get an edge, the ground there is evened out (`Cell::calm`). Half-seen walls and rooms never show.
  The 5 x 5 leagues round you are read again every turn, so building, digging and fire show at once; all 13 x 13 when the
  map moves. About 0.5 ms a turn with the drawing, 2.3 at worst (`minimap` in the perf line). Saved as XTRA `survey`.
- `draw_survey` paints it: every square from 24 px a league, at 12, 6 and 3 what most of a pixel's squares are. Seen but never
  near: `draw_far_built` (roads joined up, a small roof for a house).
- **Towns as they are**: from 12 px a league (`TOWN_SCALE`) a living settlement you've been near is its layout with a flag
  over it; otherwise, and at the far zooms, the picture by size.
- **Minimap**: ashore 24, 12 or 4 px a league (`OPT_MINIMAP`: close, normal, wide), at sea 4.

### 6.47 The world editor: mobs, buildings and places (custom.cpp, 2027-01-02)
- 629fm.com/admin/world (repo `Desktop\629fm-N`, `docs/snakeskin-world.md` there) changes every mob, building, biome,
  town and abandoned place, and makes new ones. Same road as the tiles (6.44): the game never goes online, `tiles.yml`
  runs `tools/get_world.py` every half hour, which checks what was pushed and writes `data/custom/`. Never edit that
  folder by hand. A faulty entry keeps its last good version, or is left out.
- `tools/world_data.py` is the heart of it: reads our data as plain entries, `fault()` checks one, `write_custom()` writes
  the files. The site's `check.js` has the same rules in the page's words: change both. `roundtrip` mode pushes every one of ours unchanged.
- `data/custom/*.dat` and `layouts.map` are in the game's own formats and load over ours by name (`load_over`, globals.cpp).
  New things have ids `CUSTOM_ID` (10000) + their number, so saves keep their meaning whatever either side adds. They're
  retired, never deleted.
- `data/places.dat`: which animals live where, what each faction builds (`town`), the abandoned places (`ruin`). These were tables in code.
- **After changing mobs, buildings, terrain, loot or places** run `python tools/world_editor.py
  <629fm-N>/629fm/apps/web/src/data/world` and commit that in 629fm-N (with tile_editor.py, 6.44).
- Pictures: `mob_look` / `mob_role` (tiles.cpp): a mob's own drawing `m_<number>`, else the mob named in its `photo:`, which
  the camera uses too. Clothes only over an `npc_*` picture.
- Town houses (`place: house` in the editor): `place_made_house` (port_gen.cpp) puts them along the lanes. Drawn with the
  front at the top, like buildings that face a road.
- **Floors**: one `subname`, `level: n`. `generate_above` as before; `Submap::generate_basement` sets a `level: -1` layout into the
  earth of z -1, turned with the house, stairs up under every stairs down. What isn't painted stays earth. Without such a
  layout, a closed room with `stairs down` gets a dug cellar with stores, as `generate_upper_floors` gives one with
  `stairs up` a room above. That's how town houses have both. Nothing deeper, and no caves from the editor.
- Tests: `{goto:stairsdown}`, and `landmark <name> at x,y` lines in log.txt (`Dg x,y~` goes there). To try what's pushed on a local site:
  `SNAKESKIN_WORLD_URL`, `SNAKESKIN_TILES_URL`, in a copy of the game.

## 7. Keybindings (data/keybindings.txt)

Movement hjklyubn / numpad / arrows; `.` wait; `,` pick up; `o` open; `C` close; `s` smash; `e` interact;
`E` eat; `x` examine cursor; `X`/`;` look; `g` grab; `i` inventory; `d` drop; `w` wield; `W` wear;
`T` take off; `a` apply; `R` read; `r`/`(` reload; `t` throw; `f` fire; `F` fire mode; `-`/`+` scroll log;
`M`/`:` sea chart; `L` legends; `P` port; `J` contracts; `N` notes; `O` settings; `v` boat guns; backtick toggles tiles;
`z`/`]` zoom in; `Z`/`[` zoom out; `V` list around; `c` talk; `&` craft; `*` construct; `B` boat editor;
`$` sleep; `|` wait menu; `H` helm; `@` status; `K` skills; `S` save+quit; `Q` quit; `D` debug (test).
Adding an action: enum in keybind.h + name in keybind.cpp `interface_action_name` + binding line +
case in game.cpp. Rebinding a key already bound logs a debugmsg at startup.

---

## 8. Save format (`save/saves/<world>.sav`, `SAVE_VERSION` 1, text, tokens)

Order: `SNAKESKIN_SAVE 1` / world data (`Worldmap::save_data`) / history (`History::save_data`) /
overrides (`OVERRIDES`, `FOOTPRINT`, optional `LANDMARKS`, optional `START island settlement`, optional `WORLD title`) / `GAME 1` / time / uids / player (name, pos,
stats, skills, traits, inventory...) / cash, last_port, nav_target, weather / contracts / standing /
`GRUDGE` / `HOME` / `STORY` / `TRIBUTE` / monsters around you / `BOARDS` / `MARKETS` / `GOALS` / `VISITED` / `SEARCHED` (ruins) /
`CHART` (run-length) / `HARBORS` / `MEMORY` / optional `MEMFURN` / `PAINT` / `DECK` / `QUESTS` / optional `PICKED` /
optional `CLIMATE weather until band (heat wet clock) x7` / optional `FLEET` / optional `BUILT` /
optional `YOURS` / optional `LIVE world_season live_events nstale tiles...` / optional
`GRAVES n (x y inscription)...` / optional `BURIED n (x y turn)...` / optional `PRACTICE` /
optional `MENDING` / optional `GIVERS n (x y marked)...` / optional `PEOPLE2 n (x y known age male name)...` (old `PEOPLE` loads) / ... / optional `ADRIFT` /
optional `PHOTOS` / `END`.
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

### 6.48 Dead towns, stuck jobs, fishing, townspeople's days (2027-01-02)
- **Survey** (6.46) now holds 2 x 24x24 letters a league: what stands there, then the ground (`survey_ground` letters in
  survey.cpp), so close up the coast, ponds, woods and dug ground are the real ones. Saved run-length packed; a league
  from an older save is read again when seen. `survey_hash` skips leagues that haven't changed.
- **Dead towns** (`check_dead_towns`, live_world.cpp, every 20 turns, settlements on the loaded map): fewer than 3 heads
  (`town_heads`: those about + pending spawns), or six killed this season for each one left -> `History::fall` and
  `world_changed(.., witnessed = true)`, which leaves the ground as it is. Everything that asks for `SETTLEMENT_ALIVE`
  (harbor menu, jobs, cargo) then stops by itself. Camps that never had 10 need a death first. Each death takes its share of `population`.
  Your home can die this way; its story chapters are told at another harbor of your people.
- **Culls** (`check_culls`): `need` shrinks to what's left on the giver's island, whoever killed the rest; none left = done.
- **Another job** (`swap_quest`): `Quest::taken` + 3 hours, then asking for work offers to hand back the open one. Not for chapters.
- **Fishing** (`WORK_FISH`): `e` on water with nothing else beside you, or `a` on the `fishing rod`. `cast_lands` picks the
  deepest water within 6, never over land. Chance by survival, depth, dusk, rain, and how many you took from that league today (`fished`).
- **Routines** (`routine_turn`, from `Monster::take_turn` once there's no plan): a trade from the uid (`trade_of`), places
  from `town_places` (cached 200 turns), company in the evening and in rain, rounds for free guards. Not saved.
  `routine_text` is what the lists say, `routine_tool` what they hold. "What do you do here?" = `ask_about_work`: standing 15+, 5+ if you know their name.
- **Walking**: `Game::walk_route` (burial.cpp) for anyone not fighting: through doors only. The fighters' A*
  (`get_movement_map`) goes through windows and locked doors, meaning to smash them; never use it for townspeople.
- **Burials** also in bandit camps (bandits and people). No graves about: clear open ground away from walls, the next ones beside it.
- Tests: `{job:n|target}`, `{cleardead:1}`, `{belong:name=standing}`; log.txt `routines:` line.

### 6.49 Towns at work, lamps, a chart of what you've seen (2027-01-02)
- **Jobs** (townwork.cpp): `find_job` gives a person a queue of `Job_step`s (stand at `at`, work `turns` on `thing`), `job_turn`
  does them; `Routine::load` is what they carry. No job: the old routines (6.48). Everything is real items on real tiles, so it can be stolen.
  Woodcutters fell trees outside the streets and replant stumps (`saplings`, 20 days), crafters saw a log into 6 planks, gardeners
  work `crops`, fishers' catch and harvests go in the crates, cooks cook (raw perishables first), everyone takes two meals a day,
  someone lights the hearths at dusk, builders mend (`find_broken`: what stood there is read from its neighbours) and put up
  sheds and cottages plank by plank (`plan_house` -> `town_sites`, at most pop/120 + 1, two days apart). Never on `built_by_you`.
- Stores: food in crates, wood on `Town_places::piles` (clear floor by the crates). `town_find` / `town_stock` take a name or "meal", "raw", "rotten".
- Past 70 tiles from you they get to the next step in the time the walk takes, without walking it.
- Doors: townspeople have keys (`walk_route(.., keys)`); `doors_left` shuts and relocks behind them. `town_put_down` before a save
  puts loads in the stores and shuts the doors. Jobs aren't saved; `townready`, `townbuilt`, `saplings`, `townsites` are.
- `settle_town`: once per settlement, when it's first loaded whole: growing gardens, some wood, `wood stove`s in homes, lamps if pop >= `LAMP_TOWN`.
- **Bed** (`Game::bed_down`, `find_bed`, routines.cpp; from `Monster::night_turn`): each has a place of their own (`Routine::bed`): a free
  `bed`, else floor in a room with a window (a quarter of it at most), walked to by the doors (`burial_step`, keys). No way in four
  tries, or no settlement: the old "nearest roof, else where you stand". `{who:name}` says who's asleep.
- **Trades nobody has** (`trades_covered`, routines.cpp): trades fall by uid, so a town may lack a woodcutter, sawyer, builder, cook or fisher;
  one person of another trade does that too (worked out with `town_places`), and says so when asked. `covered x` in the town report.
- **Plots** (`plan_house`): every spot in the town is tried, then again for a shed; a walled town can simply be full.
- **Beasts**: melee armour comes off in full, so a settler can't dent a hermit crab. `Monster::no_match_for` (settlers only): not attacked, and
  within 6 they run (`flee_from`, homeward if they can). No felling or planting within 14 of an enemy. Scripted runs log `died:` for islanders.
- **Building pace**: two builders at most on a site, 2-3 hours a piece: a shed ~2-3 days, a cottage ~5. Mending is quick.
- **What you haven't seen** (end of `draw_chart_ground`): laid over everything else, so no tree or roof hangs out of a half-seen league. Land
  only told of is plain dark with a thin shoreline. What's seen is blurred a little and cut at a level: round edges, no slivers.
- **Chart and change**: a league already surveyed is redrawn only once a changed square is in sight (`survey_league`, `survey_again`).
- **Light** (townlight.cpp): `town_light` (0..255 a tile, every 10 turns at night) from `lamp post`s, hearths and the `oil lamp`s
  (furniture) in rooms (`find_rooms`), which go out one by one. `hang_lamps` gives every room with a window one to three, once per
  settlement (`townlit`); no lamp, no light. `lamps_on` = the burning ones: lit pictures, `lamp_glow` round them (tiles.cpp), photos. A lit tile shows from `lit_range()` at night (tiles pass 1, `sight_to`, camera), and witnesses
  see you as by day. Drawn warm in `daylight_tint`. People turn in over two and a half hours, not all at once.
- **Sight on the chart** (`look_round`, survey.cpp): `sighted[league]` = which of its 24x24 squares have been in line of sight;
  the entry goes when it's (nearly) all seen. CHART_SEEN from a quarter of it on. `draw_chart_ground` blacks out the rest,
  or draws it as told of. Leagues seen in older saves stay whole. Minimap scale aboard: `MINIMAP_SEA`.
- Tests: `{live:hours}` runs the town without you, undrawn (you can't die in it: take bandits' side first); log.txt `town` lines
  (stores, trees, site, jobs as trade letter + step).
