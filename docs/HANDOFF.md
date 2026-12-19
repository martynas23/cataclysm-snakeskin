# Snakeskin: handoff prompt

Paste everything below the line into a new Claude Code session opened in `C:\Users\disco\Desktop\Deadwater`.

---

I'm building **Snakeskin** (working title), an ASCII roguelike about sailing and boat-building with zombies. It's forked from Whales/Cataclysm2 (C++, GPLv3, last upstream commit 2016) and lives in `C:\Users\disco\Desktop\Deadwater`, a git repo on branch master with 2 commits so far. I love Cataclysm2's ASCII look, colours and screen layout, so keep them.

## The game I want
An open-ended sandbox. The world is a random map that's mostly ocean, islands and archipelagos. You take quests to deliver cargo from one place to another, earn money, and upgrade your boat. There are dangers both on the islands (zombies and the like) and in the water.

## Done so far (milestone 1, commit 5d9af1f)
- **World generation** (`worldmap_generate.cpp`): `Worldmap::generate()` places a home island (id 0) near the centre, then about 40–60 bounded islands, some in chains, using the new `Worldmap::draw_islet()`. The original `draw_island()` flood-fills the whole map, so don't use it for this. In `data/world_terrain.dat`, ocean now has `no_road`, `Road_cost: 100000` and `Spread_cost: 100000` (no bridges across the sea, and biome bonuses can't spread over water). About 20% of the map is land.
- **The boat** (`game.h` / `game.cpp`): `struct Boat` (exists, pos, name "Gull", hull, hull_max, move_cost 50, headx/heady). `Game::boat` and `Game::aboard`. The boat's position is in world-absolute coordinates: `worldmap tile * SUBMAP_SIZE(25) + offset`. The helpers `to_absolute()` / `to_local()` use `map->posx/posy`, which is the upper-left submap of the 13×13 loaded map, so map shifts never need handling.
  - **Movement** (`Game::player_move`): aboard, you can move onto any `TF_WATER` tile. Moving onto land asks "Go ashore?". Walking onto the moored boat boards it.
  - **Drawing** (`Game::draw_boat()` and `put_map_glyph()`, an overlay drawn after `map->draw`): a 3-tile hull, with a bow `> < ^ v / \` pointing along the heading, the deck `@` white on brown, and a stern `= H #`. The bow and stern are cosmetic and only drawn over water.
  - **HUD:** shows "Aboard the Gull (hull x/y)".
- **Start:** `setup_new_game()` centres the map on a beach of island 0, and `place_boat_near_player()` puts you aboard on the nearest deep water.
- **Prompts:** `msg_query_yn` accepts y or Y; any other key means no.
- **Other:** the window title says "Snakeskin", the exe is `snakeskin.exe`, and there's a dev flag `--dump-world` that writes the generated world as ASCII to `worlddump.txt` (useful for tuning world generation).

## Done: milestone 2a, physical world (DF-style worldgen, layer 1)
`Worldmap::generate()` in `worldmap_generate.cpp` is now staged, and `draw_islet()` has been removed:
- **`generate_landforms`:** one fractal height field built from value-noise fbm, plus ridged noise for island arcs and a low-frequency "archipelago region" field. A random edge (`mainland_side`, 0=N 1=E 2=S 3=W) rises into the mainland along a wandering coast, and a shelf off it makes islands denser nearby. The other three edges are kept as open sea. Sea level is a percentile, so about 14% of the open sea is land. A bump guarantees a home island near the centre.
- **`find_islands`:** labels 4-connected landmasses. Id 0 is home, id 1 is the mainland, and the rest are numbered by size. Generation rerolls if home touches the mainland or isn't 40–300 tiles.
- **`generate_climate`:** temperature from latitude (north is cold) and altitude. Rainfall from noise, distance to the sea and altitude.
- **`generate_hydrology`:** fills depressions with a priority flood, then accumulates flow downstream. Tiles with enough upstream rain become river, and deep pits become lakes. One or two big rivers flow in from off-map at the mainland edge.
- **`assign_biomes`:** picks biomes from climate (rocky, swamp, mushroom forest, forest, grassland), then coasts become beach, mangrove (warm forest), salt marsh (swamp) or cliffs (rocky).
- **`place_cities`:** a great city of radius 12–15 on the mainland coast, 3–5 mainland towns, and towns on bigger islands, with roads within each landmass. It reuses the upstream block-fill code.
- **`compute_danger`:** the mainland is 100, home is 3, and danger rises toward the mainland, with 8–20 on the far side. `place_monsters` adds zombies with probability equal to danger, and more of them in cities.
- The layers are `get_altitude/temperature/rainfall/danger/island_id`. They're stored as heap vectors (Worldmap sometimes lives on the stack) and saved after the biomes in `.map` files; older files simply don't have them.
- **Monster tiles:** the world map view (`M`) highlights them in red only in `--test`/`--debug` mode.
- **`--dump-world`:** writes `worlddump.txt` (terrain plus altitude, temperature, rainfall and danger layers, and stats) and `worlddump_color.txt`. `python tools/render_world.py worlddump_color.txt out.png 6` renders the colour file as a PNG.
- **Running exe tools:** the exe is a GUI-subsystem program, so bash doesn't wait for it. Use PowerShell `Start-Process .\snakeskin.exe -ArgumentList "--dump-world" -Wait`.

## Done: milestone 2b, history simulation (DF-style, layer 2)
The code is in `history.h` and `history.cpp`. `Worldmap::history` (a `History`) runs at the end of `generate()`, after `compute_danger()` and before `place_monsters()`.
- **Timeline:** the Fall is `STARTING_YEAR` minus 45–70 years. The mainland city gets a name (`mainland_city`), and named islands come from `setup_islands()`, which also records size, centre, average danger and capacity (based on farmland and old-town tiles).
- **Founding:** four to six flotillas sail in the year of the Fall. Faction 0 is always settlers and always takes the home island. Faction 1 is always rifle-armed deserters (bandits). The rest are weighted: settlers 35%, military 20%, faith 20%, traders 25%.
- **Each year:**
  - stragglers and late flotillas arrive;
  - settlements grow or starve, small events happen (first child, storms, lighthouses), walls go up, and the dead may overrun them (more likely with high island danger, less with walls);
  - leaders age and die and successors take over; colonies are founded or ruins reclaimed;
  - expeditions go into the dead city: they're lost, come back with salvage, or come back with an outbreak;
  - factions split off (schisms) and starving military factions turn to piracy;
  - diplomacy shifts (neighbours grow tense; alliances, wars and peace), followed by raids (repelled, looted, captured or razed).
- **Bandits:** their lairs are hidden (60% of hunts find nothing) and fortified. When every gang is gone, a new one breaks off from some settlement, and at least one exists in the present day.
- **Home settlement:** it never falls to the dead, can't be razed and never empties.
- **Results:** `island_state(id)` gives wild, settled, lair, ruins or mainland. `apply_history()` cuts danger on held islands by 65% and adds 25 on ruins. `marker_at()` draws a `*` in the faction's colour (dark gray for ruins) through `Worldmap::get_glyph`, so markers show on the world map and the minimap.
- **`--dump-world`:** also writes `worldhistory.txt` (the chronicle, factions and islands) and `worlddump_political.txt`. `python tools/render_world.py worlddump_color.txt out.png 6 worlddump_political.txt` draws a political map with a legend.
- **Not done yet:** History is not saved in `.map` files, so worlds loaded from the world menu have no history; do this with save/load. The world map's info panel doesn't name islands or settlements yet (planned for layer 3, and it needs `cuss/i_world_map.cuss` edited in cussed). Settlements have no real map content (docks, NPCs, walls) yet; that comes with ports.

## Done: milestone 2c, bigger world, worldgen screen and legends (layer 3)
- **Bigger world:** `WORLDMAP_SIZE` is now 255; it must stay a multiple of `SECTOR_SIZE` (15). Landform noise is coarser (base 1/12, ridge 1/52, region 1/64), giving about 100–130 islands with real shapes plus a deep mainland. History starts with six to nine flotillas. `Game::create_world` keeps its Worldmap on the heap because the object is about 2 MB. Upstream's `Window::~Window` never removes itself from `WINDOWLIST`, so **never call `refresh_all()`** after a temporary Window has been destroyed (it crashes).
- **Progress hook:** `WORLDGEN_PROGRESS` (in `worldmap.h`) is called at each generation stage and once per simulated year. It's NULL for `--dump-world`.
- **`worldgen_ui.cpp`, `worldgen_screen(world)`:** runs on New Game and on Create World. It draws a 50×25 overview of the world (`draw_world_overview`, where each character covers about 5×10 tiles and coasts show as their island's inland terrain) as the land rises and history plays out at 70 ms per year, with a live event log. Any key speeds it up. At the end you can press Enter (play), r (reroll), l (legends), p (political map) or Esc (back).
- **Advance history:** **`a`** on the worldgen screen runs the same history on for 10 more years (`Worldmap::advance_history` → `History::advance`, then danger and monsters are rebuilt). It can be pressed repeatedly. The game starts in `history.present_year` (STARTING_YEAR if there's no history).
- **`legends_browser(world)`:** reachable from the worldgen screen and in game with **`L`** (`IACTION_LEGENDS`, bound in `data/keybindings.txt`). It has the chronicle, factions (holdings, wars, allies, people of note, history), settlements, islands, people and a political map. A detail page's history is every event that mentions that name.
- **World map (`M`):** the info panel names the island and settlement under the cursor (drawn straight onto rows 7–8 of the legend window), and Esc now closes the map.
- **Known issue:** the local map draws a few columns into the HUD area. This is upstream and predates Snakeskin.

## Done: milestone 3, ports, cargo contracts, reputation, autopilot
- **Harbors:** every living settlement sits on its island's coast (`History::found_settlement` picks the dry tile next to open sea that is nearest the island's middle). `Worldmap::apply_history` stamps a `port` world terrain there and puts the old terrain back when a settlement falls (`port_original`). `port` is relational with `Connector: ocean`, and `data/mapgen/port.map` has specs for 0/1/11/2/3/4 sea sides, rotated by the engine. Each has piers, a harbor office with a `job board` furniture, and crates; the one-side variant also has a stockade. Don't use `=` as a mapgen tile character; the parser uses it as the separator. You now start moored at your home harbor.
- **Economy (`port.cpp`, Game members):**
  - `cash` (start $60) and the `Boat::hold_max` hold (6 crates).
  - `contracts` (cargo in the hold), `standing` per faction (home faction starts at +25), and `boards` (job boards per settlement, refreshed every 12 game hours).
- **Port screen** (**`P`** at a harbor, or examine the job board):
  - **Jobs:** keys `abcefg` (skipping `d`). Destinations are weighted toward nearby harbors, never bandits or enemies of the issuer. Pay = crates × value × 15% + distance × crates + 10. Time allowed = 3× the sailing estimate + 2 hours.
  - **`d`, deliver:** pays in full and gives standing +6 with the issuer and +3 with the receiver. Late delivery pays half and gives +25 back.
  - **`1-9`, sell:** 50% of value at a market, 80% at a bandit fence. Selling to the issuer or its ally is refused, at −10 standing. Selling contract cargo, or missing the deadline (`check_contracts`, every turn), is theft: −40 with the issuer, a third of that with its allies, and a small gain with its enemies.
  - **Standing bands:** distrusted (≤ −15) means no work, hostile (≤ −40) means the harbor is closed. Bandit lairs give no jobs but fence anything.
- **`J`, contracts screen:** your cargo with direction, distance and time left, plus standing with every faction. **`1-9`** marks that cargo's harbor on the chart, and **`h`** lists every harbor, nearest first, so you can mark any of them. The user asked for **no autopilot**, so you sail yourself; marking a harbor only gives you a route and a heading.
- **HUD:** shows `$cash hold x/6 (J)` in the status box, and the location reads "<Settlement> harbor" at a port. Coming alongside a harbor prints a message.
- **Not yet:** saving (contracts, standing and cash are lost on quit, like everything else); losing cargo to attacks (comes with sea dangers); hostile factions shooting at you; buying anything (supplies, repairs, upgrades). Ruined settlements have no ruin map yet.

## Done: milestone 4, sea dangers on the map, navigation, sea chart
Everything happens in the game, not in pop-ups (the user asked for that):
- **Encounters (`sea.cpp`):** each new world tile you sail into rolls (140 + danger×6)/10000. `--test` multiplies that by 15 for playtesting. There's no trouble in harbor or for 5 tiles after an encounter. The weighted options are:
  - **storm** (`storm_left`, `wind_dx/dy`): the wind shoves the boat (onto reefs too), waves hit the hull, crates go overboard, light drops to 6, and the HUD shows STORM;
  - **drowned:** real `drowned` monsters (swimmers) spawn 4–7 tiles away and fight you on deck; they also claw at the hull;
  - **raiders:** a `raider skiff` (water-only, speed 215, rifle) spawns 8–11 tiles away and shoots the hull. If it comes alongside, the bandits board, take 50–100% of your crates (or half your cash) and leave;
  - **patrol:** only near a faction that considers you hostile. A `patrol cutter` (deck gun) shoots the hull; alongside, it offers a fine (y/n) that restores +25 standing;
  - **flotsam:** a `floating crate` furniture appears in the water; sailing onto it hauls in a crate of your own goods (`check_flotsam` runs on every boat step).
- **Monster pathing:** new `PATHFEAT_SWIMS` and `PATHFEAT_WATER_ONLY` (data: `recognizes: swims` / `water_only`), handled in `Entity::can_move_to`, `Map::get_movement_map` and the movement AP cost. Sea monsters belong to the genus "the sea" (`monster_genera.dat`) and are never placed by biomes. They despawn more than 45 tiles away.
- **Reefs:** a `reef` terrain (`%` brown, water). `Submap::add_reefs` scatters clusters along ocean-submap edges that touch land, plus 1 in 40 in open sea. Sailing over one costs 2–5 hull.
- **Lost cargo:** `Contract::lost` crates stay owed; the deadline still makes you a thief. At any of the issuer's harbors, **`c`** pays value × lost to clear it. Short deliveries pay pro rata. Your own goods (`faction -1`) sell at 60%, or 70% at a fence, without theft. Harbors **repair** the hull with **`r`** ($3/pt, $5 at lairs). At hull 0 the boat sinks and the game is over.
- **Navigation:** `set_nav_target` (breadth-first search over sea world tiles) builds `nav_route`. The HUD shows `<harbor> NNlg, steer DIR`, aiming 4 route tiles ahead of the nearest route point. The target clears when you arrive.
- **Sea chart (`M`, a rewritten `Worldmap::get_point`):** the map has overlays for you (`@`), the marked harbor (`X`), cargo destinations (`!`) and the route (green `.`, or `:` zoomed out), plus a side panel with what's under the cursor, your target, a legend and the keys. `z` zooms out 4×; Enter marks the harbor under the cursor; `/` finds harbors, islands or terrain; `t` jumps to the target; `0` returns to you; HJKL moves 10. The game fills in `Worldmap::chart_*` before opening it. Upstream's testing-mode teleport from the world map has been removed.
- **Minimap:** `Game::update_minimap`, centered on the boat, with the route, target and cargo marks.
- **Water:** `draw_sea_overlay` ripples open-sea `~` by a hash of the world position plus time/5, choosing by terrain name because `Window::glyphat` colours don't map back to nc_color. The boat leaves a 6-tile fading wake.
- **Fixed a big upstream bug:** map sectors are cached on disk in `SAVE_DIR/<world name>/map.X.Y`. New Game worlds had no name, so every new world loaded the previous world's terrain from `save/`, and the minimap and local map disagreed. New worlds are now named `current_world`, and stale `map.*` files are deleted at game start.
- **Known rough edges:**
  - Bumping into land while aboard asks "Go ashore?" every time.
  - The heading follows the world-scale route, so near harbors you still have to work around piers and coasts.
  - The local map view is narrow (about 25 columns), so threats appear close.

## Done: milestone 5, boats, shipyards, boat guns
The code is in `shipyard.cpp`; `Boat` and `Boat_class` are in `game.h`.
- **Boat classes (`BOAT_CLASSES`):**

  | Class | Hull | Hold | Mounts | Length | Move cost | Price |
  |---|---|---|---|---|---|---|
  | skiff | 60 | 6 | 1 | 3 | 50 | $0 (you start with one) |
  | cutter | 90 | 8 | 2 | 5 | 38 | $2200 |
  | trawler | 130 | 14 | 2 | 5 | 55 | $1600 |
  | coaster | 220 | 26 | 3 | 7 | 64 | $4200 |

  `Boat::recompute()` derives hull_max, hold_max, move_cost, length and mounts from the class plus the upgrade levels:
  - plating ×3: +20% hull each;
  - engine ×2: −7 move cost each;
  - hold ×2: +half the class's hold each.

  Hull damage carries over through upgrades.
- **Shipyard (`y` on the port screen):**
  - Prices go up for bigger classes. Standing gives a discount: trusted −15%, friendly −5%.
  - Upgrades, a machine gun ($400 with 50 rounds), a deck cannon ($650 with 5 shells), 50 rounds for $40, 5 shells for $60, renaming, and new boats.
  - The trade-in is half the class price plus half the upgrade spending plus half the guns' value. Guns move to the new boat if it has the mounts; the rest are sold with the old boat. Upgrade levels reset on a new boat.
  - Bandit lairs are a **black market**: guns and ammo only, at +25%.
- **Boat guns (`v`, `IACTION_FIRE_BOAT`):** if you have both guns, it asks which. `aim_boat_gun` is its own aiming cursor: it starts on the nearest visible entity, can target walls (the hand-weapon `target_selector` cancels on tiles you can't see through), and draws the path.
  - **Machine gun:** a burst of 5 rounds per gun via `launch_projectile` (pierce 14, range 18), so hits land on body parts.
  - **Deck cannon:** range 20. Shots beyond 8 tiles may scatter. The shell bursts on the first entity or solid non-water tile in its path, deals 220 direct bash damage to the tile it hits (wood wall HP 400, so two shells), then explodes (radius 1–2, force ~73, shrapnel, smoke). It reloads for 3 turns, shown as `*` on the HUD.
- **HUD:** shows `MG <rounds> gun <shells>`. The boat is drawn `length` tiles long along its heading, in gray once it carries guns.
- **`--test`:** you start with $5000 for trying the shipyard, and sea encounters are 15× more frequent.
- **Watch out for Windows macros:** `near` and `far` are defined as macros in the Windows headers, so don't use them as variable names.

## Balance pass (2026-11-26)
- **Delivery pay:** crates × value × 20% + distance × crates + 15 (was 15% / +10).
- **Fence prices:** fences pay 70% for contract cargo (was 80%). Markets still pay 50%; your own goods sell for 60%, or 70% at a fence.
- **Starting cash:** $100, so you can afford a repair. `--test` still starts with $5000.
- **Storms:** waves now hit at 1%/turn and crates go overboard at 0.2%/turn (were 2.5% and 0.4%), which works out to roughly 10 hull and about 1 crate per storm.
- **Raider skiffs:** speed 205, only a little faster than the starting skiff. Once more than 4 tiles away they give up at 1/60 per turn; patrol cutters give up at 1/80.
- **Harbors on marsh coasts fixed:** a settlement could fall back to an inland tile on islands rimmed with salt marsh or mangrove, leaving its harbor with no sea and the player starting away from it. Now it takes a marsh or mangrove coast tile if there's no dry coast. `--dump-world` lists each harbor's sea sides; 73 out of 73 checked across 4 worlds touched the sea.
- **Islands today:** upstream Cataclysm2 land (fields, forests, rocks, beaches), old-world towns of houses and shops with loot, zombies according to danger, and harbor maps (pier, office, job board, crates, and a stockade with a 3-tile gate on the one-side variant). There are **no NPCs** (Cataclysm2 never had them). Settlements are only their harbor tile, and ruins look like ordinary terrain.

## Done: milestone 6, island life (villages, bandit camps, ruins, people)
- **Footprints (`Worldmap::apply_history`, after the harbors):**
  - **Living settlements** get **village** tiles around their harbor: 1 + population/150 tiles, up to 9, on the same island.
  - **Bandit lairs** get 2 **bandit camp** tiles.
  - **Fallen settlements** become **ruins** (their old harbor tile plus 2 more), *only if the island hasn't been resettled* (the user asked for this).
  - Old terrain is remembered in `port_original` and restored when history advances. `footprint` maps each tile to its settlement.
- **Maps:**
  - `data/mapgen/village.map`: lane and square layouts with shacks, gardens, a fountain or well, a market counter and racks.
  - `bandit_camp.map`: tents, a fire pit, crates and logs, with or without a stockade.
  - `ruins.map`: burned shacks and rubble, with item groups for leftovers.
  - New item groups `items_camp_crate`, `items_ruins_floor` and `items_ruins_crate` are in `item_groups.dat`. **Each mapgen character can have only one `item_group`**: a duplicate pops up a debugmsg that blocks loading (it looks like a black window).
  - Ruins on coastal tiles come out half-flooded, because the ocean adjacency maps turn floor terrain into water. Walls and window frames stay standing, which looks right for a drowned ruin.
- **People (genera in `monster_genera.dat`, types in `monsters.dat`):**
  - genus `people`: `settler` (wanders, no attack goals) and `guard` (rifle, attacks enemies);
  - genus `bandits`: `bandit` and `bandit rifleman` (3-round Kalashnikov bursts).
- **Spawning (`Worldmap::place_people`, after `place_monsters`, in `generate` and `advance_history`):**
  - living harbor and village tiles: zombies cleared, 2–4 people;
  - camp tiles and lair harbors: 3–5 bandits;
  - ruins: 3–7 zombies if overrun, 0–2 if razed, none if abandoned.
- **Hostility (`islanders.cpp`):** `Monster::is_enemy` makes people hostile to every monster outside their genus, but to the player only when `people_hostile_at` (standing with the island's faction ≤ −40). Zombies and bandits treat people as enemies through the normal genus rule, so villages fight off whatever turns up.
- **Talking:** walking into a friendly islander gives a choice of (t)alk, (a)ttack or leave (`meet_islander`). Talking gives a random line (`talk_to_islander`): a welcome, a guard's warning, job board advice, a chronicle event about this place or faction ("my grandmother used to talk about 2041..."), where the nearest bandit lair is, or a nearby unresettled ruin worth scavenging. Attacking, once confirmed, costs −50 standing with the faction (spreading to its allies and enemies) and then attacks normally.

## Done: milestone 7, save and load
- **Saving:** **`S`** saves and quits (`IACTION_SAVE` → `Game::save_game`).
- **Loading:** **Load Character** on the start menu lists `save/saves/*.sav` (`Game::load_menu` → `load_game`).
- **Death:** a save is *not* deleted when you die.
- **The save file, `save/saves/<world>.sav`, in order:**
  - a `SNAKESKIN_SAVE <version>` header;
  - `Worldmap::save_data`: terrain, spawn lists, biomes, layers;
  - `History::save_data`: islands, figures, factions with relations, wars and alliances, settlements, events;
  - `Worldmap::save_overrides`: `port_original` and `footprint`, so that advancing history or rebuilding works after a load;
  - `GAME`: the clock (`Time::save_data`), item and furniture uids, the player (name, sex, profession, absolute position, stats, `Skill_set::save_data`, traits, needs, HP, status effects, chapters read, weapon, inventory and worn items through `Item::save_data`), the boat (everything), cash, last port, nav target, storm and wind, contracts, standing, and the monsters around you (type, absolute position, HP).
- **Strings:** written as single tokens with `save_str`/`load_str` (spaces become `|`, empty becomes `~`).
- **Rebuilt on load rather than saved:** job boards, the wake, the nav route (`set_nav_target`), and history markers. Upstream missions are dropped.
- **The local map:** lives in `save/<world>/map.X.Y` sector files. `Submap_pool::save_all()` flushes the loaded sectors on save, and `Submap_pool::reset()` clears the pool for a new game or a load.
- **World names:** every New Game world now gets a unique `randomize_name()` name, so each has its own sector folder and save. The old shared `current_world` folder is no longer used.
- **Access:** `Player` and `Entity` declare `friend class Game` for this.
- **Checked:** saved at a harbor with a contract, a machine gun, a marked target and $4620, quit, relaunched and loaded. Position, HUD, contract, standing and chronicle all matched.

## Done: milestone 8, settlement trading
The code is in `market.cpp`.
- **Market (`m` on the port screen):** 10 commodities (food, fresh water, seed stock, tools, salvage, fuel, liquor, medical supplies, ammunition, rifles). `price_factor(s, c)` (×100) combines:
  - **faction type:** settlers make food, seed and water and want tools; the military makes ammo and rifles and wants food, medicine and liquor; faith makes food and wants medicine; traders make salvage, liquor and fuel and want food; bandits make guns and liquor and want medicine and food;
  - **hunger:** starving doubles food, crowded islands pay ×1.5, empty ones ×0.8;
  - **island danger** raises medicine and ammo prices;
  - **war** with a non-bandit faction makes ammo and rifles ×1.3;
  - a fixed local quirk (±10%) and a daily drift (±5%).

  Buying costs +8% and selling pays −8%. Each crate bought that day adds 6% to the price, and each crate sold takes 7% off (down to a floor of 55%). Stock (`Market_state`, by day) is about 8 for goods the place makes and fewer otherwise, refilled daily. Markets aren't saved; they rebuild.
- **Your crates:** owned goods are `Contract`s with `faction -1`. They stack by commodity (`add_own_crate`/`remove_own_crate`), and selling them from the harbor screen also uses the market price. Floating crates are now `food`, not `tinned food`, so they match a market good.
- **Outfitter (`o`):** sells provisions and gear for yourself: water, jerky, MREs, bandages, first aid kits, a lighter, flashlight, rope, hatchet and machete. Guns and ammo depend on the faction type (9mm and Glock 19, 00 shot and Remington 870, 7.62 NATO and FN FAL), and bandits charge +20%. It also buys from your pack: `item_value` is half the listed price for known wares, otherwise a value by class, and stacks sell by count.
- **Trade gossip:** islanders tell you where a good fetches a fortune or goes cheap (`price_rumour`), and the harbor list (`J`, `h`) shows each faction's type, so you can plan routes.
- **Fixes:**
  - `DAYS()` in `time.h` was missing its closing parenthesis.
  - Monster paths went stale when the map shifted under a fast boat: upstream popped a "jumping N steps" debugmsg and teleported the monster. The monster now drops the plan and re-plans.
  - The test-mode "0 ranged damage" debugmsg no longer fires on grazes.
- **Checked in the game:** bought six crates of food at a settlers' harbor (the price rose with each), sailed 12 leagues through a storm and a drowned attack (real melee), and sold at the next harbor (the price fell with each sale). The outfitter's buying and the pack's selling work.

## Done: tiles (ChestHole from CDDA 0.C)
The local map can be drawn with the ChestHole tileset (CC-BY-SA 3.0, credits in `gfx/ChestHole/CREDITS.txt`). The HUD, menus and sea chart stay text. Backtick (`` ` ``) toggles tiles and ASCII; tiles are on by default when `gfx/ChestHole` exists.
- **Back buffer:** `catacurse.cpp` now draws into a 32-bit DIB (it was 8-bit paletted), so sprites can be alpha-blended into it. PNG sheets load through GDI+ (`tiles_load_sheet`, `tiles_blit`, `tiles_fill`). LDFLAGS gained `-lgdiplus -lole32`.
- **Bigger window:** `data/FONTDATA` can give a terminal size after the font size (now 120�40, a 960�640 window). The map window takes everything left of the 55-column HUD.
- **Tile lookup (`tiles.cpp`):** `gfx/ChestHole/tiles.idx` is generated from `tile_config.json` by `tools/convert_tileset.py` (`id fg bg` per line; multitiles use their centre/unconnected sprite). `tile_for(kind, name)` checks `data/tiles_map.txt` aliases (`terrain: deep salt water = t_swater_dp`), then tries `t_`/`f_`/`mon_`/`fd_` + the name, and anything still unmatched is drawn as its normal letter from the tileset's ASCII sheet. Add aliases there when new terrain or monsters show up as letters.
- **Joining up:** the converter also writes multitile pieces (`id@center`, `@corner`, `@edge`, `@end_piece`, `@t_connection`, `@unconnected`). `draw_id()` picks the piece from the four neighbours and turns it (`tiles_blit` takes quarter turns). What joins is `connect_group()`: water with water and reef, fences with fences, walls with doors, windows and columns, everything else only with itself. Doors and windows (non-multitile `rotates` tiles) turn 90� in north-south walls, and `_h` ids switch to their `_v` twin there.
- **Layers:** an alias can stack ids with `+`, drawn bottom first. Lower layers use their centre piece: `reef = t_swater_sh+f_rubble_rock`, `wooden pier = t_swater_dp+t_dock`. `none` draws nothing. Port piers are now their own `wooden pier` terrain (it was indoor `wood floor`).
- **Hand-drawn:** the tileset has no boats. `draw_hull()` paints a top-down hull (pointed bow, planks, gunwale, shadow), sized and oriented from `boat.length`/`headx`/`heady`/`cls`. The trawler and coaster get a wheelhouse, the cutter and coaster a mast, and fitted guns appear on the foredeck. Monsters aliased `boat_raider+npc_male` / `boat_patrol+npc_female` get a hull turned toward you, with a smaller crew sprite. The wake is soft foam (`draw_foam`) and open water gets drifting wave crests (`draw_ripple`). In tiles mode, `draw_sea_overlay()` no longer records wake glyphs.
- **Drawing order (`Game::draw_tiles_view()`):** ground, furniture or top item, and fields; then ripples and foam; then your boat; then entities; then overlays, the selector path (tinted yellow) and the cursor (yellow corner brackets). `put_map_glyph()` records overlays in tiles mode, and `refresh_map_view()` redraws after them.
- **Zoom:** `[` `]` and `z` (cycle) switch between 12, 16, 24, 32 and 48 px tiles (`TILE_ZOOM`). Sheets are resampled once per size with a 4�4 supersampled box filter (`scaled_sheet()` in catacurse.cpp), so shrinking stays smooth.
- **Look cursor:** `x` (examine) and `X`/`;` (look) open a cursor over the whole view (`look_around()`), with a text panel at the top or bottom showing the terrain, furniture, field, your boat's bow and stern, the creature with a health word and hostility, and items. Tab jumps to the next creature in sight. With `x`, Enter or `x` on an adjacent tile does the old examine (`examine_tile()`: pick up, job board); on a far tile it prints the details. The targeting selector (guns, debug) draws through `draw_selector()` in both modes; before this it only worked in ASCII.
- **Audit:** `python tools/tile_audit.py out.png` draws every terrain, furniture, monster, field and item with the tile it resolves to, and lists the ones without one. All 404 resolve at the moment. Items were mapped by hand (books by subject or genre) because CDDA's item ids don't match Cataclysm2's names. Re-run it after adding data.
- **Gotcha:** the converter must skip blank ids. One empty id in 0.C's config desynced the old stream parser halfway through the index. The loader now reads line by line.

## Done: playtest fixes (death, AI, cargo items, paper dolls, routes)
- **Death:** a head or torso at 0 kills you (`Player::take_damage_no_armor` sets `killed` / `killed_by`). `Game::check_player_death()` (savegame.cpp) runs after every action, the monsters' turn and the sea update; it shows how you died and deletes that world's .sav (permadeath). Damage with no body part now lands somewhere random instead of vanishing into `HP_PART_NULL`.
  - **Limbs:** a limb stops at 0 (broken), and half the damage past that goes to the torso. A broken leg costs 25 speed (both 60); a broken arm costs 3 to hit.
  - **Healing:** `Player::natural_healing()`: 1 HP per part every 45 minutes if you're fed and watered, broken limbs every 6 hours. Dying of thirst (thirst 360+) or starving (hunger 960+) wears the torso down instead.
- **The AI bug behind "monsters don't fight":** `Entity_plan::generate_path_to_target` dropped the target whenever there was no walking path, so anything that couldn't walk to you (you on the boat, across water) went back to wandering and never shot. It now keeps entity targets without a path.
- **Projectiles over water:** `launch_projectile` treated deep water (move cost 0) as a wall, so every shot across open water stopped. Water tiles now let bullets through.
- **Settlements fight back:** settlers (genus `people`) have goals `flee` and `attack_enemies`, plus a work-tool attack. Fleeing is conditional now (`Monster::pick_flee_target`): below 35% HP with an enemy within 12 tiles, they run directly away. Upstream ran to a random map corner always, which crabs also used. Any damage you deal sets `Monster::angry`. Hurting an islander calls `provoke_islanders()`: their faction drops to -60, and every islander within 30 tiles turns on you.
- **Grudges:** `Game::grudge` records, per faction, theft and/or blood (`add_grudge`). `grudge_text()` words the hostile harbor line, the cutter's hail and the fine to match, so attacking someone no longer gets you called a thief. Saved after standing, under the tag `GRUDGE` (older saves load fine).
- **Talking at range:** `c` opens the look cursor on the nearest islander, and `t`/Enter talks to whoever is under it (up to 15 tiles; "isn't in a talking mood" if they're hostile). In `x`/`X`, `t` talks too. The look panel shows the creature's real attitude to you.
- **Cargo as items (`cargo.cpp`):** contracts stay the record of the hold, and your inventory mirrors them with one weightless `crate of X` item per crate (12 item types at the end of items.dat). The crate's `charges` holds its contract's `serial`. `sync_cargo()` runs after every action and sea update: crates you drop, unpack or pick up change their contract (a hired crate leaving the hold counts as `lost`, still owed), and the game's own contract changes add or remove items. Applying a crate (`unpack_crate`) breaks it open into real items (food, water, medicine, guns and ammo...) and asks first if it's hired cargo. After a load, `reset_cargo_items()` rebuilds the crates from the contracts.
- **Paper dolls (tiles.cpp):** you're drawn as `player_male`/`player_female` with `overlay_worn_<item>` for each worn item and `overlay_wielded_<item>` for your weapon. Islanders get a base body plus an outfit from `outfit_for()`:
  - settlers: random everyday clothes;
  - guards: a uniform per faction (hashed from the faction id), styled by faction type (army kit, robes, traders' coats, militia flannel) with a matching rifle;
  - bandits: keffiyehs, masks and AKs; boat crews look like bandits or guards.
- **Full-screen menus:** `Window` gives an 80�24/25 window at the origin the whole terminal (it still reports 80�25), so the map and HUD no longer show through the inventory, port or market screens. The harbor key help is now two lines.
- **Routes:** `compute_nav_route()` (sea.cpp) is Dijkstra: shortest in moves, and among equally short paths it prefers fewer diagonals and keeping off the coast. `nav_heading()` re-plots from your position whenever you're off the line, so the heading is always the fastest way from where you are.
- **Fixed from a code review:**
  - the job keys clashed with `c` (pay for lost cargo); offer keys are now `abefgh`;
  - selling the rest of a partly lost contract cost standing twice;
  - paying for lost crates brought back full pay;
  - rerolling a world kept the old world's settlement footprints (`generate()` now clears them);
  - the trade-in paid for guns that move to the new boat and threw away the surplus when trading down;
  - the patrol cutter asked every turn and forgot whose cutter it was (`cutter_faction` / `cutter_asked`);
  - a `%` in the boat name broke the look panel;
  - container contents (water in bottles, beans in cans) weren't saved (`Item::save_data` now writes `Contents:`);
  - worlds made with Create World had no history (the .map file now carries `SNAKESKIN_HISTORY` plus the overrides).
- **Save-scumming closed:**
  - Job boards and markets are saved (`BOARDS` / `MARKETS` after the monsters, read by tag so older saves still load), so reloading doesn't reroll offers or reset prices and stock.
  - Sector files (`SAVE_DIR/<world>/map.X.Y`) are written whenever you leave a sector, not at save time. A save now mirrors them to `SAVE_DIR/saves/<world>.sectors`, and a load mirrors that copy back (`mirror_sectors()` in savegame.cpp), so the map always matches the .sav and dropped or looted things can't be duplicated or restored. Death deletes the copy along with the save.
- **Quests from islanders (`quests.cpp`):** talking (bump + `t`, or `c` / `t` at range) opens a menu with three options: news (the old rumour, now `islander_rumour`), "any work going?", and "it's done" for reporting back. Each living settlement offers one job a day, built from the world around it:
  - bounty: kill bandits from the nearest lair;
  - cull: zombies, or drowned at sea;
  - courier: a letter to another harbor, paid on arrival;
  - fetch: bring bandages, water, ammo and so on;
  - scout: the ruins of a dead settlement;
  - salvage: haul in floating crates.

  `quest_event()` counts kills (from the kill hook in `clean_up_dead_entities`), flotsam (`haul_flotsam`), ruins and harbor arrivals (`track_goals`). Report to anyone of the giving settlement. Rewards are cash (+5% per Speech level), standing and experience. Deadlines drop the quest and cost 5 standing. At most 5 quests at once. They're saved (`QUESTS`) and shown on the HUD and the J screen; `a`�`e` there charts a quest's destination.
- **Experience and skills:** random goals are off (`personal_mission_cap()` returns 0). Experience comes from quests, plus cargo deliveries (15 per load + pay/8). Spend it with `K`. Skills that now do something in Snakeskin: Barter (2% better buy and sell prices per level), Speech (quest pay), Mechanics (level 3+ makes repairs cheaper), and Driving, renamed Seamanship (3% less time per tile at sea per level). The combat and first aid skills work as upstream.
- **UI for the 120�40 window:**
  - `tools/make_hud.py` writes `cuss/i_hud.cuss` (a 19�9 minimap, status lines, health block, "In sight" list, quests, message log). The old HUD had a direction grid, monster list, weather and power that nothing ever filled.
  - The worldgen and legends screens size themselves to the terminal (`fit_screen()` in worldgen_ui.cpp: an 80�40 overview and a 40-column panel).
  - Popups are centred in the real terminal.
- **Visible shots:** `launch_projectile` calls `animate_projectile()` for the first pellet of each round when any of the path is in sight: a tracer in tiles (`tile_bullet_*`, drawn in tiles.cpp's last pass), a dark ball with smoke for cannon shells (bash 20+), or a moving `*` in ASCII. `present_screen()` (catacurse.cpp) blits the back buffer straight away for animation.
- **Fields now get their tiles:** they're looked up by type ("acid"), not by strength ("acid splatter").
- **The chart starts unknown:**
  - `Game::chart` (a flag per world tile) and `known_harbors` drive the fog. `Worldmap::chart_glyph()` and `charted()` blank uncharted tiles on the sea chart (M) and the HUD minimap, but known harbors show even in uncharted water. Chart search and the J harbor list only offer what you know.
  - A new game knows 6 leagues around home (`ensure_chart()`). Sailing reveals 2 leagues around you (1 ashore), and making port at a new harbor reveals 4.
  - Taking a cargo job or a quest marks its destination. A bandit warning in the news marks the lair.
  - Harbors sell charts (`n` in the port menu, `buy_charts()`): these waters (15 leagues), the wider sea (35), every harbor of this faction and its allies, every harbor (traders only), and bandit nests (military and traders). Traders sell 20% cheaper, and Barter takes 3% off per level.
  - Saved as `CHART` (run lengths) and `HARBORS`; older saves keep the whole chart.
- **Remembered map:** `Game::tile_memory` holds a flag per local tile, per submap. Tiles you've seen but can't see now are drawn, ground and furniture only, greyed out in tiles mode (`grey_cell`) and in dark grey in ASCII. Saved as `MEMORY` (hex, 157 characters per submap).
- **Crafting `&`, construction `*`, boat editor `B` (`workshop.cpp`):**
  - **Data:** recipes and constructions live in `data/recipes.dat` and `data/constructions.dat` (format in each file's header): tools (alternatives with `|`, one line per required group), components (used up), a skill level, and time.
  - **Where materials come from:** your pack, your hands, or the ground within one tile (`have_amount` / `use_amount`).
  - **Timed work:** jobs run as `PLAYER_ACTIVITY_WORK` (`start_work`). Components are used only at the end (`finish_work`), and a hostile in sight within 10 tiles interrupts (`work_interrupted`).
  - **Construction:** sets terrain or places furniture on the square you pick (`site_ok` checks for ground, water, a window, a door frame, a pit or rubble; never under your boat). Recipes cover rags, rope, wood, bandages, first aid kits, cooked fish, hull patches and all the boat parts. Constructions cover walls, floors, doors, boarded windows, stockades, piers over water, fire pits, beds, crates, and digging, filling and clearing.
  - **Boat editor:**
    - **Deck:** `Boat::deck` holds one part id per square, two squares abeam per tile of length.
    - **Parts and effects** (`PART_DEFS`):
      - locker: +2 hold;
      - plate: +12 hull;
      - mg / cannon: the boat's guns, still limited by the class's mounts;
      - motor: -10 time per tile, stern only;
      - net: raw fish while aboard;
      - lantern: light at night;
      - bunk: faster healing aboard;
      - still: a bottle of water every 3 hours.
    - **Stats:** `Boat::recompute()` derives hold, hull, speed and gun counts from the deck. Boats from before decks get their guns put onto it.
    - **Fitting it yourself:** away from a yard you fit parts from items you carry, with a hammer or wrench, time, and Mechanics for guns and motors.
    - **At a shipyard:** `p` lets the yard sell and fit parts instantly for cash. Guns bought with `d`/`e` go onto a free square.
    - **Changing boats:** `fit_deck()` sells off parts that don't fit the new hull at half price.
    - **Drawing:** parts appear on the hull using CDDA vehicle sprites (`part_sprite()` in tiles.cpp).
    - **Hull patch:** an item; apply it at the boat for +15 hull.
    - **Saving:** the deck is saved as `DECK`.
  - New items for the fish and parts are at the end of items.dat; `tile_audit` reports all 428 things with tiles.
- **Guards don't shoot through friends:** NPC shots skip entities they aren't hostile to, except at the end of the path. Before, guards killed settlers who stood in the line of fire.
- **Every harbor is laid out differently (`port_gen.cpp`):** after the port spec places the coastline, `Submap::randomize_port()` strips what the template built and lays out 1-3 piers (random lengths, some wide, some with a T-head), a harbor office (random size, door facing the water, counter, job board), 1-3 warehouses, houses or sheds, crate stacks by the piers, and stone paths.
- **Wider hulls:** the half-beam is (0.44 + 0.07 x class) x tile.
- **Living on the islands:**
  - **Sleep (`$`):** `PLAYER_ACTIVITY_SLEEP` runs until fatigue is gone (fatigue drops 1 every 3 minutes asleep). Danger within 6 tiles, or losing HP, wakes you (`sleep_interrupted`). You heal a third faster asleep, faster again in a bunk, and your flashlight switches off.
  - **Wait (`|`):** 30 minutes, 1 hour, 3 hours, until dark, or until morning. Danger interrupts (`danger_near`).
  - **New characters** start with two waters and jerky (`Player::prep_new_character`).
- **Materials:**
  - **Outfitter:** sells planks, nails, rags, tarp, bottles, batteries, hammer, screwdriver, wrench, shovel, and steel pipe (military and traders only), in two columns, a-z.
  - **Loot:** ruins and village houses now hold planks, nails, rope, rags and tarps.
  - **Constructions that give materials** (`yields:`): chop down a tree gives a log and 3 branches; tearing down a wooden wall or fence gives 3 planks and 10 nails; breaking up wooden furniture gives 2 planks and 5 nails.
- **Walled settlements:** `Submap::wall_settlement()` (port_gen.cpp) puts a stockade on every side of a harbor or village submap that faces open land, with a 3-tile gate and two guard posts inside it. `Map::spawn_monsters` puts guards on the posts (`Monster::has_post` / `post`, absolute). A posted guard walks back to his post when he has nothing to fight.
- **Island danger:** `History::island_threat(id)` gives 0 (quiet), 1 (troubled) or 2 (half overrun), fixed per island from its danger and name. `Worldmap::island_threats()` (run after `place_people`) clears zombie spawns on quiet settled islands and adds them on 70% of the land tiles of half-overrun ones. The harbor screen and islanders' news say which kind of island it is.
- **Follow the course:** removed. The user wants **no autopilot**: you steer every tile. The route dots and the heading in the HUD still show the way. Route dots show through chart fog.
- **Playtest fixes:**
  - the message log is bottom-aligned again, so the newest messages show;
  - no friendly idle chatter while you're busy, and people's idle-sound chance is 2;
  - construction wording ("You set to work: ...", "Done: ...") and the menu says where a build goes and what it gives;
  - courier jobs are less frequent and their pitches vary;
  - the island line on the harbor screen is shortened.
- **Balance notes from a long playthrough** (normal mode, $100 start):
  - **Money:** a 3-crate 55-league contract pays ~$216 for a ~2 hour trip; a courier quest ~$190. $100 buys a hammer and materials for a hull patch.
  - **Contract deadlines** (5-7 hours) are generous for 1-2 hour trips, and could be tighter for more pay.
  - **Open water near home is empty:** no encounters in ~70 leagues of quiet sea, apart from one storm (which lost a crate, as designed).
  - **Night** is near-blind (sight 1-4 tiles) without a light. A flashlight gives about 8 tiles. Fire pits give no light yet.
  - **Survival:** one water item lasts about 6 hours.
  - **Trees cast shadow stripes** on open water, which looks odd.
  - **Known oddity:** "smoke zombie shoots the guard for 0 damage".
- **Busier seas (sea.cpp):** the encounter chance per league sailed is now 9% + 0.1% per danger point (it was 1.4%), with at least 3 leagues between events. New events, each a real thing in the water where it makes sense:
  - castaway raft: sail onto it to rescue; a gift, +8 standing, and their home harbor goes on your chart;
  - message bottle: reveals a ruin within 60 leagues;
  - derelict boat: a cluster of floating crates, sometimes with drowned crew;
  - shoal: fish if you have nets;
  - fog bank: sight capped at 4 at sea for 30-60 minutes (`fog_left`);
  - sea beast: flavour, sometimes 1-3 hull damage;
  - trader lugger: buy water, bandages, a hull patch or MG rounds at sea.

  Storm weight is lowered to 14.
- **Nights:** moonlight is 3 / 4 / 7 / 4 (new, waxing, full, waning). It was 1 / 2 / 4 / 2, and new-moon sight was about one tile. Fire pits and fires light 7 tiles within 6 squares (`boat_part_light`).
- **Contracts:** time allowed is distance x 26 turns + 1 hour (was x 39 + 2 hours). Delivering with more than 40% of the window left pays +20% ("That was quick!").
- **The chart is labelled, CDDA style:** island names in black on yellow (islands of size 12+, or 40+ zoomed out) and harbor names in black on cyan (red for bandit lairs), for places you've charted or know of. Labels never overlap. `c` toggles them.
- **Fix:** arriving at the marked harbor clears the course.
- **Playtest notes:**
  - an 84-league run in normal mode had a floating crate, drowned, fog, a shoal, and a raider skiff that chased me to the harbor (hull 60 to 45, torso 100 to 80);
  - the fast-run bonus fired and paid $277 for 3 crates;
  - raider skiffs both shoot you (now that bullets cross water) and damage the hull - one chase is survivable, but watch it.
- **Islands stand off the mainland:** `Worldmap::separate_mainland()` (run after `generate_landforms`) erodes all land by 2 tiles, keeps the eroded core that touches the mainland edge, and grows it back over the original land. Any other land within 2 tiles of that mainland sinks (altitude -20), so there's always a channel and thin necks break.
- **Rough water:** `Worldmap::roughness(x, y)` returns 0 calm, 1 heavy seas or 2 storm belt. It's computed lazily from danger (38+ heavy, 62+ storm belt) and from distance to the non-mainland map edges (under 13 tiles heavy, under 5 storm belt, but not within 30 tiles of home). Not saved; derived.
  - **Seaworthiness:** class (skiff 0 .. coaster 3) plus plating. Heavy seas need 2, the storm belt 4.
  - **An undersized boat** takes hull damage with probability 10% + 10% per point short, per tile (`rough_water_tick` in sea.cpp).
  - **Display:** the chart (at either zoom) and the minimap colour heavy seas cyan and the storm belt white. The HUD shows "Heavy seas (seaworthy x/y)". The boat editor header shows seaworthiness.
- **Hull colour follows plating:** `paint_for(style, plating)` gives bare timber, tarred with an ochre rail, painted blue plate with a white rail, or grey armour with a red stripe. `Game::boat_gallery()` (`G` in the boat editor, or in the yard's fit-out screen) draws every class at every plating level.
- **New start: no boat.** You start ashore in the harbor with `boat.exists = false`. Asking any islander for work gives a first-boat job (`make_first_boat_quest`; quest `target_place == -2` marks it): bring 4 planks, 2 ropes, 3 bandages, 2 jerky or 6 branches, or put down 2-3 zombies on troubled islands. The reward is the Gull, moored nearby (`place_boat_near_player`). Cargo jobs and the shipyard refuse you until you have a boat.
- **Choosing your work:** after that, asking for work offers a job on the water (bounty, drowned cull, courier, scout, salvage), a job on the island (fetch supplies, firewood, planks or rags, or zombie culls on troubled islands), or anything (`make_quest(s, q, pref)`).
- **Wide boats (`boat_shape.cpp`):** beam is 1 for the skiff and cutter, 2 for the trawler and 3 for the coaster (`boat_beam`).
  - **Footprint:** `boat_offsets(length, beam, heading)` gives every tile whose centre lies in the rotated rectangle. It works at all 8 headings; a beam of 2 is offset half a tile so the deck tile is always covered. That one shape drives everything below.
  - **Sailing:** `sail_step()` moves only if `footprint_ok` (every tile in bounds, water, nobody in it). Otherwise it slides keeping the heading; otherwise "no room" or "X is in the way". The reef check uses the whole hull, but damages only when the hull moves onto a new reef tile. Flotsam is picked up from under any hull tile.
  - **Going ashore and boarding:** you go ashore onto the first land tile beyond the hull in the direction you press, and board by walking into any hull tile (you land on the deck).
  - **Monsters:** `Entity::can_move_to` refuses hull tiles to everything but the player, and `Map::spawn_monsters` skips them. In sea.cpp, distance for drowned, raiders and cutters is `hull_distance()`.
  - **Building:** construction refuses hull tiles.
  - **Berths:** `berth_near` / `relocate_boat` find somewhere she fits after a class change (the purchase is refused and refunded if nowhere in the harbor fits) and after loading. `place_boat_near_player` uses them too.
  - **Drawing:** tiles and ASCII both draw the footprint (ASCII uses the bow glyph on the front row). `near_boat()` means within 1 tile of any hull tile.
- **Paint:** `Boat::paint` (0 means colour by plating; 1-7 are red, blue, green, yellow, white, purple, black) overrides the plank colour in `paint_for`.
  - **Using it:** "tin of X paint" items, applied at the boat (`use_paint`).
  - **Where to get it:** ruin crates and houses; outfitters (white for traders and settlers, red for traders, black for military and bandits); and a 1-in-4 chance as an extra on any paid quest.
  - **Saving and display:** saved as `PAINT`; the gallery has a paint row.
- **Piers are drawn by hand** (`draw_pier_tile`, alias `t_swater_dp+draw_pier`). ChestHole's pier pieces are a narrow walkway with water baked in, which looked too thin. Fences and railings use similar thin art on purpose.
- **Test mode (`--test`)** starts aboard a boat; normal games start without one.
- **Driving like a CDDA car (`helm.cpp`):**
  - **Deck slots:** every hull tile is a deck slot (`deck_slots(cls)`: the footprint at heading east, sorted stern to bow), and slot (0,0), the boat's position, is the wheel. `Boat::recompute()` re-lays a deck built for another hull (older saves, class changes) and keeps parts in order. `fit_deck(old_deck)` refunds what didn't fit.
  - **At the helm** (`at_helm`; `H` on the wheel tile): up and down change `throttle` (-1 astern, 0 stopped, 1..`max_throttle()`, which is speed_rating/50 rounded, +1 at Seamanship 4). Left and right turn one heading if the hull fits turned (`boat_try_turn`); diagonals do both. Each costs 25 AP.
  - **Each turn** she makes |throttle| tiles, spread through the turn: after every player action `boat_advance(spent, speed)` moves her in proportion to the AP it took (`boat_progress` in hundredths of a tile; `boat_step()` makes one tile; `boat_turn_start()` resets `boat_way`). Under way, `.` waits 25 AP instead of 100, so each tile shows. She moves along her heading (`boat_try_move`: footprint, reefs, flotsam, rough water, sea events). If blocked, she rams creatures (6-12 bash x speed) or runs aground (2-4 hull x speed) and stops. A crash interrupts waiting or sleep.
  - **No autopilot** (user request): `/`, `follow_course`, `course_step` and `toggle_autopilot` are gone. You steer every tile yourself.
  - **Off the helm:** movement walks the deck (`walk_deck`; `deck_uv` remembers your slot). `carry_player()` keeps you on your slot as she moves and turns. You can't step ashore while she's under way. Boarding puts you on the tile you climbed onto (`board_boat`). Loading puts you at the wheel, stopped.
  - **Guns** fire from their own tiles (`gun_tile("mg")` / `gun_tile("cannon")`).
- **Boats are drawn from the tileset (`draw_vessel` in tiles.cpp):** each hull tile is a vehicle sprite: `vp_frame_wood_cover` planks (tarred tint at plating 1), or `vp_trunk_floor` plate (blue at plating 2, steel at plating 3, or tinted to the paint colour).
  - **Bow:** at cardinal headings the front row is cut to one point (`tiles_style` taper in catacurse.cpp: the whole row, across the beam).
  - **Rail:** a 2-colour rail runs along open edges, plus a drop shadow.
  - **Parts:** the wheel (`vp_controls`) and other parts are drawn on their own tiles, turned to the heading.
  - **Diagonals:** tiles stay square and step, as CDDA's vehicles do.
  - **Other boats:** raider and patrol boats use the same drawing on one tile. The gallery shows the new look.
- **World shape, zones and the worldgen map (user asks):**
  - **Mouse (start picker only):** `mouse_events(true)` makes getch return `KEY_MOUSE_MOVE` / `KEY_MOUSE_CLICK` (catacurse.h) and `mouse_pixel()` gives the back-buffer pixel, undoing the window's scaling and black bars (WM_MOUSEMOVE/WM_LBUTTONDOWN in catacurse.cpp, SDL_MOUSEMOTION/BUTTONDOWN with HiDPI in catacurse_sdl.cpp). Off by default so no other screen sees mouse keys. In the start picker (`picker_hit`) hovering a list row or an island selects that start (on the island, else nearest within 6 leagues); a click chooses it, or selects it first if it wasn't selected. Scripted runs can't test it. Castaway starts get the white ring there too.
  - **Faction map colours** (`History::pick_colors`, history.cpp): each faction has `rgb` (0xRRGGBB) for the pixel maps (worldgen, political map with matching swatches, chart, minimap) and `color` (nearest terminal colour) for text. Picked from HSV candidates (hues 32-328, three strengths) to be as far as possible, in OKLab with lightness at half weight, from living factions and from what the maps already use (sea, land green, ruins grey, mainland red, white, magenta ring, bandit rust/red). Breakaways take a shade near their parent's; bandits pick from their own family of reds and rusts; pirates turning get one. Saved since HISTORY 2; older saves use their terminal colour.
  - **No peninsulas** (`separate_mainland()`, worldmap_generate.cpp). The mainland ends at its noise coastline (`COASTLINE`, filled by `generate_landforms`): land past it is never mainland. Other land within 4 tiles of the mainland sinks, so there is always a channel. Islands get channels too: where two are closer than their channel, the smaller one's near shore sinks (the home island never gives way). The channel is 2 tiles for rocks under 20, 3 under 60, 4 under 150, 5 under 300, else 6, plus 1 beside an island of 400+ (max 7). Islands are opened (eroded, then grown back) with a disc 5 tiles across, which trims every spit and neck narrower than that. Rocks too small to survive the opening at all are kept as they were.
  - **Denser, more even archipelago:** sea level at the 80th percentile of open sea (was 86th), and the region noise weight is 0.08 (was 0.20), so there's less empty sea.
  - **Balanced danger** (`compute_danger`): danger climbs with distance from home in every direction (noisy rings), and toward the mainland. Roughly: calm within ~45 tiles of home, heavy seas to ~95, the storm belt beyond (rim and corners) and along the mainland approach. Rough water follows danger (`compute_roughness`), plus storms within 4 tiles of the world edge. Island threat and zombie density follow danger too.
  - **Worldgen screen in pixels** (`draw_world_pixels`, worldgen_ui.cpp): the world fills the window height (`PIX_SIZE`, scaled, not a whole multiple). Land is shaded by height (green to tan, lit from the NW) with terrain tinted in; there are shallows round coasts, and once the world is finished, heavy seas and a stippled storm belt. History draws on top every year as it runs: each faction's islands washed in its colour, ruins greyed, settlements as dots (hollow when ruined), and a white ring at your start. The final panel adds a map legend and the latest events. The political map (`p`) uses it with a stronger wash. If the window is too small, it falls back to the old character overview.
  - Event-log continuation lines are wrapped one column narrower (they lost their last letter to the indent).
- **Navigation in pixels: chart, minimap, waypoints (navdraw.cpp, navgame.cpp):**
  - `world_pixel()` is the one place a world tile gets its colour. Worldgen, the chart and the minimap all use it. `Pix` is a clipped back-buffer view with lines, discs, rings, triangles, outlined arrows, diamonds, squares and outlined text (`tiles_text()` in catacurse.cpp draws GDI text at a pixel position; `tiles_sync()` is GdiFlush, called before touching pixels after GDI). `pix_route()` draws a dashed gold line with a dark outline.
  - **Job preview:** picking a job on the board (`a`-`h`) opens the sea chart (`Game::preview_job`, port.cpp) on the job's harbor, ringed in magenta, with the job in the panel; Enter takes it (`chart_job` / `chart_accepted` on Worldmap), Esc goes back. `Game::prepare_chart()` sets the chart overlays for both this and `M`.
  - **Sea chart (M)** (`draw_chart_pixels`, called from `Worldmap::get_point` when `pixel_screen_ok()`): uncharted tiles are black; charted ones are shaded land and sea, with rough water and a faint grid every 10 leagues. Harbors you know are squares in their owner's colour; charted ruins are hollow grey. The route is dashed gold, the marked harbor a magenta ring with its name and distance, cargo destinations yellow diamonds, your boat a white arrow along her heading (`chart_heading`), and the cursor corner brackets. Labels never overlap and try the left side if the right won't fit. `z` cycles 6 / 3 / 12 pixels per tile (normal, wide, close). The ASCII chart is still the fallback.
  - **Minimap** (`draw_pixel_minimap`, called at the end of `update_hud`): `update_minimap` blanks the cuss element and records where it is. It shows about 40x36 world tiles at 4 px each, positioned to a fraction of a tile so it scrolls smoothly. It draws your boat's arrow (a dot ashore), the route ahead of you, harbors and cargo diamonds. The marked harbor is a ring when in view, else a magenta arrow on the rim. An "N" sits in the corner.
  - **Waypoint arrow** (`draw_waypoint_arrow`, last in `draw_tiles_view`): a magenta arrow at the edge of the play view toward `nav_aim` (the route point `nav_heading()` steers for; the harbor itself ashore), with "Name N lg" beside it.
  - **Charts reveal whole islands:** `reveal_chart(c, r, true)` charts any island the circle touches in full, plus 2 leagues round it (`reveal_island()`; never the mainland). Used for bought charts, the start, harbor talk, quest leads, bottles and rescues. Sailing past still reveals only what you see. After a sea chart purchase, every harbor now on the chart becomes known.
  - **Island charts:** `i` in the chart shop (`buy_island_chart`) lists up to 9 islands 10-70 leagues away that aren't fully charted, with size, distance, direction and price (15 + size/6 + distance/2, trader and Barter discounts apply). Buying one charts it plus 3 leagues round, harbor and all.
- **No routes, more bandits, shared islands (user asks):**
  - **No routes or waypoint arrows.** The user rejected both. The route planner (`compute_nav_route`, `nav_route`, `chart_route`), the play-view arrow and the minimap's rim arrow are gone. Marking a harbor rings it on the chart and minimap, and the HUD shows only "Name N lg DIR", the straight-line bearing. Taking a cargo job charts a 1-league spot round its harbor. The chart's marked-harbor label is just the name. Uncharted tiles are plain black on the chart and minimap.
  - **Bandits spread out:** 2-3 gangs flee at the Fall; a new gang rises whenever fewer than 2 are alive. Gangs colonise at 100 people, 1 in 3 a year, up to 70 leagues. `pick_island` for bandits skips islands within 14 leagues of home and weights by distance from the nearest living lair, so lairs spread across the sea. `finish()` tops lairs up to one per dozen settleable islands (4-8), with new gangs or new lairs of old ones. Use `bandit_gangs()` and `bandit_lairs()`.
  - **Two settlements on a big island:** `Hist_island::second`. An island of 110+ tiles (never home) can take a second settlement of another faction, settlers or bandits (weighted 2/5 of an empty island). It settles on the coast farthest from the first. When the first falls, the second becomes `settlement`. `settlement_near(island, p)` gives the nearer living one; islander faction, rumours, `settlement_at`, the chart panel and the worldgen wash use it, so a shared island shows in two colours. `resettled(s)` means a living settlement stands within 3 tiles of a ruin; it replaced the "island has no settlement" checks for ruins. `second` isn't saved: `link_islands()` rebuilds it on load, so old saves work.
- **Controls, steering, property, inventory (user asks):**
  - **Keys:** `e` interact, `E` eat, `z` zoom out, `Z` zoom in, `D` debug (test scripts: `Di` spawns an item, `Dm` a monster). Zoom posts no message. Direction prompts (`ask_direction`) draw over the top of the map, not into the message log; open, close, smash, grab and interact use it. Messages are for what happens in the game only.
  - **`e` interact** (`interact_adjacent`, CDDA's examine): talk to a friendly islander there, else open a door, else `examine_tile` (a sealed container says so; items open the pickup list; the job board; otherwise "That is ...").
  - **Property crimes** (`property_owner`, `property_crime`): taking items (pickup or `e`) or smashing anything on a living settlement's footprint (`Worldmap::footprint_settlement`) counts only if one of its islanders within 15 tiles can see you. Theft costs 12 standing and adds the THEFT grudge; smashing costs 15 and adds the new GRUDGE_DAMAGE (they call you a "vandal"). At -40 or below their guards turn on you. `grudge_text` builds its lists from all three grudges. Limitation: items you dropped there yourself count as theirs.
  - **No boat:** the port menu shows no job board (just a note to ask the islanders), no hold, and no deliver, sell or shipyard keys. The HUD hides hull and hold.
  - **Steering like CDDA:** left/right move the steering cursor (`steer_hx/hy`, up to 90 degrees off the bow; drawn with `draw_cursor` two tiles past the bow, or an `X` in ASCII). She never turns standing still: each tile she makes in `boat_tick`, she swings one heading toward the cursor if the footprint fits, else she goes straight. In-place turning (`boat_try_turn`) and the throttle and "no room to turn" messages are gone; the HUD shows the throttle. Friendly islanders where the hull is about to go step aside (`clear_islanders_ahead`) instead of being rammed.
  - **Berths you can leave:** `berth_near` first looks for a `berth_roomy` spot: touching land you can step aboard from, with 3 clear tiles ahead or astern and then room to turn. Failing that, any fit.
  - **Inventory** (`Player::inventory_ui`, rewritten without the cuss file): full window. Carried items on the left by kind, wielded and worn on the right, weight, volume and "holds" columns, names trimmed with `~`, letters in screen order, `< >` pages, and an "after" line when dropping. Every action passes a title ("Wield what?" and so on).
- **Playtest fixes: chart, walls, tougher people, quest items, trees, loot:**
  - The chart panel shows only "uncharted" for tiles you haven't charted; the terrain name stays hidden.
  - **Stone walls** are hand-drawn (`draw_stone_wall_tile`, tiles.cpp; aliases `draw_stone_wall`, `t_dirt+draw_stone_wall_half`), because the tileset's rock wall is a white lattice. They have staggered grey blocks with mortar and joining, an outline on open sides and a shadow on the south face.
  - **Islanders are tougher:**
    - Islanders genus: 4d6+45 HP, accuracy 10, dodge 6.
    - Settlers' tools: bash 10, cut 5.
    - Guards: 4d6+70 HP, armour 6/8/4. Club bash 14 + cut 4. Rifle pierce 22, variance 6d10, charge 2.
    - Bandits: 4d6+50 HP, cut 12. Riflemen: 3 rounds of pierce 14.
  - **Quest items count real quantities:** `item_qty` uses charges or stack size, and looks inside bags and bottles, so a "plastic bag of beef jerky (6)" is 6. `take_items` empties containers but leaves you the container. This was why the jerky quest couldn't be handed in.
  - **`e` on a tree** offers to chop it down (`chop_tree`, workshop.cpp: the "chop down a tree" construction, giving a log and branches, with a hatchet or axe). Split the log with the "planks from a log" recipe (`&`). The construction prompt uses `ask_direction`.
  - **Loot** (`Monster::drop_loot`): settlers drop clothes, a work tool, food, rags and sometimes money. Guards drop a Ruger Mini-14, 5.56 rounds, a baton, boots, a jacket and bandages. Bandits drop blades, liquor, cigarettes, jackets and money; riflemen also an FN FAL and 7.62 rounds. The dead (genus zombies, and anything named drowned) drop what they died in: a shirt 75% of the time (cut it into 4 rags), trousers, shoes, loose rags, and sometimes pocket items (lighter, cigarettes, knife, jerky, money, bandages). Brutes may have work gloves, a hard hat or steel-toed boots.
- **Abandoned places, retrieval quests, V list (user asks):**
  - **Landmarks** (`landmarks.cpp`, `Worldmap::landmarks`): clusters of old-world building tiles (the game's own mapgen layouts) on wild or ruined islands. `place_landmarks()` runs in `generate()` after `place_people`. There are 10-20 per world, with up to 3 quiet ones reserved for home waters (small islands allowed there). Difficulty follows danger at the island (<30 quiet, <60 dangerous, else deadly), and the kind matches it:
    - quiet: fishing hamlet, hunting cabins, lonely farm
    - dangerous: ranger outpost, graveyard chapel, roadside stop
    - deadly: dead town, gun street, drowned museum
    The buildings bring their own loot groups, so gun streets have gun stores. `landmark_monsters()` sets zombie populations on their tiles (1-3 / 4-8 / 9-15) and is re-run by `advance_history`. Saved as an optional `LANDMARKS` block after FOOTPRINT; `load_overrides` peeks and seeks back if it's absent, so old saves still load.
  - **Chart:** a diamond plus a name in green, amber or red once charted. The panel shows "abandoned <kind> (danger)", and ruins show their danger too. The minimap shows small diamonds.
  - **Rumours:** a rumour can name an uncharted landmark. What's said is charted only if that line is actually the one spoken (the bandit nest warning used to be charted even when the islander said something else, which put a lair on the chart at almost every start).
  - **QUEST_RETRIEVE:** fetch a quest item (battered logbook, strongbox, medicine case, tin of seed corn, bundle of photographs; in items.dat) from a landmark 6-70 leagues away. The landmark is stored as `target_place = -10 - index` (`quest_landmark()`); `have` = 1 once the item's placed. Pay is $70/$160/$320 + 2 per league, XP 50/110/200. Taking the job charts the landmark. When you're ashore within 1 world tile of it, `check_quests()` drops the item on an indoor floor tile of its main building and tells you which building. Hand it in like a fetch job. In `J`, the quest key charts the place until you have the item, then marks the giver.
  - **`V`** (`list_around`): creatures (hostile red, islanders green) and every item in sight, nearest first, with distance and direction; `< >` pages.
  - **Sight:** your own `can_sense` uses `sight_range(light)`, so darkness and sea fog hide things in the HUD and lists (the drowned showed through fog before).
  - **Keys:** `z` zooms in, `Z` zooms out. Debug `D` then `c` charts the whole sea and every harbor (test mode).
- **Factions all over the map, new kinds, specialties (user asks):**
  - **Spread:**
    - 9-13 flotillas at the Fall, each making landfall from its own random point (not all from the mainland side).
    - Late flotillas arrive 1 year in 6, in years 3-35.
    - `pick_island` for civil factions uses a weak distance term `(d/3+12)` and a mild danger penalty `(220-danger)/220`, and multiplies by `(nearest living settlement + 4)/16`, so empty corners of the sea fill.
    - Overrun chance is halved: `0.0015 + 0.05*d^2*(1-defense)`.
  - **New types** (appended to `Faction_type`, so old saves keep their values):
    - `FACTION_NOMADS`: Drifters, Flotilla, Tidewalkers, Raft Folk; leaders are Skipper or Navigator. They prefer small islands. 1 year in 9 a camp pulls up stakes and resettles up to 80 leagues away (the old camp becomes abandoned). They sell "Nomad sea-roads" (`r` in the chart shop: every harbor and landmark within 70 leagues, $110), repair hulls at $2 a point, and sell rope, tarp, bottles, planks and nails at 60%.
    - `FACTION_MEDICS`: Infirmary, Mercy Ship, Physicians, Clinic; leaders are Doctor or Matron. Their harbors have `h` "see the doctor" (`clinic()`: restores every HP part for $2 per missing point, $1 if trusted). They sell bandages, first aid kits, aspirin, codeine and Basic First Aid at 60%.
    - Both have their own cargo lists and guard looks (ponchos and shotguns; lab coats).
  - **Specialties of the old types:**
    - Military: guns and ammo at 80% (`ware_price`), a quieter island (threat roll -15), and extra bounty jobs.
    - Faith: island threat roll -25 (they burn their dead).
    - Traders: everything 10% off, cargo pays +25%, cheaper charts (as before).
    - Settlers: food at 70%, and they sell Ruger 10/22 and .22.
    - Bandits: +20% prices.
  - Each faction's outfitter stock is kept to 26 wares (keys a-z).
- **Early-game playtest fixes, one-target actions, renaming (2026-11-28):**
  - **Playtest** (save-driven, `Monopen`): starter job, then boat, then a cargo run to Skerryford. Findings fixed:
    - `c` now talks to the nearest islander you can see even if they're past the edge of the view.
    - The starter job was trivial: $100 start, and 3 bandages cost $8 because a pack holds 3. Now you start with $40, and the jobs ask for 6 planks / 3 rope / 10 bandages / 14 jerky (you start with 6) / 8 branches.
    - One "You've enough experience to improve a skill (K)" message instead of "You can improve 20 new skills!".
    - "You come alongside ... harbor" only when arriving by boat.
    - Loading re-marks your harbor quietly (`set_nav_target(s, true)`).
    - Windows draw as `t_window_enhanced` (clear glass); plain `t_window` looked like a door.
    - Diagonal hulls skip per-tile rails and fill the corners between tiles, so they don't look like crates.
    - The outfitter, port menu and contracts screen use the whole window. Job lines get 70 columns; the outfitter's names get 26 and the pack 38.
    - Weapons sell for (total damage / 2 + 2): a hunting knife was $1.
    - A load that fails at the GAME tag now says what it read.
  - **Not yet fixed from the playtest:** coasts are hard to judge from the chart (a beach world tile is mostly sand locally, and the boat ran aground several times near Crow Cay). Cargo pay is generous early ($131 for a 21-league run, with time to spare: the run took ~30 game minutes against a 1h54m deadline).
  - **One target, no question** (`pick_adjacent(what, kind)`, game.cpp): open, close, smash, grab and `e` count the fitting squares around you (`adjacent_fits`: doors by `Tile::signal_applies`, smashables, furniture, islanders, trees, items). One means act on it, none gives a message, several means ask.
  - **Rename anything** (worldgen final screen `n`, `rename_screen()`): the world, living factions, settlements, islands (6+ tiles), living people. `rename_everywhere()` rewrites the chronicle text to match.
- **Goals (now switched off) replaced the Cataclysm II missions:** the personal-mission system (your experience source; spend it with `K`) now only hands out Snakeskin goals, three at a time and one of each kind. `init_missions()` in globals.cpp has the list (type, target, count range, XP):
  - deliver cargo contracts;
  - sell crates of your own;
  - kill drowned, zombies, bandits or crabs;
  - make port at harbors you've never been to;
  - sail N leagues;
  - haul in flotsam;
  - search the ruins of a dead settlement;
  - fit out your boat;
  - hear the news from islanders.

  Where each kind is counted is listed at the top of `Mission::get_description()` (mission.cpp); `Game::track_goals()` (port.cpp) handles visits, leagues and ruins every turn. Goals, visited harbors and searched ruins are saved (`GOALS`, `VISITED`, `SEARCHED`). The "talk" key and Tab in the look cursor only pick people inside the view.

- **Renamed to Snakeskin, quieter text, scripted test runs, longer piers (2026-11-28):**
  - **Name:** Snakeskin everywhere (window title, `snakeskin.exe`, version string, title banner, MOTD, comments, save tags). The repo folder is still `Deadwater`. World files tagged `DEADWATER_HISTORY` still load.
  - **Text:** tutorial asides removed or cut down, as the user chose line by line (start messages, boarding, the market notes, flotsam, bottle and chart lines, the gallery's paint hint, part descriptions, the chop prompt). The crate descriptions show the stolen-cargo warning in red.
  - **Scripted runs** (`tools/run.ps1`; `--keys/--script/--load/--new/--seed/--out/--show`): hidden window, keys from a queue, PNG screenshots and text dumps written by the game itself, `log.txt` with state and messages. A new game takes about 5 s.
  - **Piers:** each sea side of a harbor gets 1-2 planned piers from the shore to the edge of the harbor submap and 2-4 tiles on into the sea submap next door (`pier_plan`, `extend_piers`), some wide, some with a T-head. Harbors with no sea side still get the old short random piers.

- **Starting factions, roles, bandit play, storylines (2026-11-28):**
  - **Start picker:** after worldgen you choose any living settlement, sorted by difficulty (the faction kind plus what's around it). The danger and rough-water rings recentre on it (`Worldmap::set_start`).
  - **Roles:** a role screen (three roles per faction kind) replaces the stats, traits and profession screens.
  - **Faction kinds** set money, standing, boats and known harbors. Bandits are hostile to everyone but other lairs.
  - **Bandit play:** friendly gangs, gang jobs (raid, extort, hit, rival bounty), and tribute at harbors that are shut to you.
  - **Merchant luggers:** they trade with anyone, run from bandits, and can be robbed or sunk.
  - **Storylines:** five chapters per faction kind, ending in a world change (colony, razed lair, cleansed island, trading post, haven, cure, captured harbor).
  - **Debug keys:** `D l` puts a lugger alongside; `D s` finishes the current chapter.

- **Story playthroughs, playtest fixes, night and seasons (2026-11-28):**
  - **Bugs found by playing the settlers, bandit and nomad arcs:**
    - Fresh spawns landed a submap off whenever the map shifted.
    - Ranged kills never counted as yours.
    - Boat guns could shoot you.
    - A chapter asked for 12 planks, but you can only carry 8.
    - Sea-side gate guards belonged to no settlement.
    - The harbor tile wasn't anyone's property.
    - Islanders opening doors printed "You open the door".
    - Turns jumped by months at the first change of season, because the season was counted twice and the year not at all; turns now count from the game's first year, saved in HOME.
  - **Night:** settlers, plain bandits and half of the free guards go indoors and sleep. Gate guards and riflemen keep watch. Noise wakes sleepers. At night a guard spots you only within 6 tiles, so quiet theft can go unseen.
  - **Seasons:** day length follows the year (16.5 hours of light at midsummer, 7.5 at midwinter). The tiles are recoloured by season (spring flowers, summer greens, autumn colours, winter snow) and by light (warm dawn and dusk, blue night).
  - **Test mode:** `D g` teleport and `D t` time skip.

- **Biomes, fruit, move costs, season sprites (2026-11-28):**
  - **New biomes:** deep forest, pine woods, burnt woods, wild orchard, meadow, scrubland, desert and moor, placed by temperature, rainfall and a rain-shadow noise. Each has its own local layouts (glades, an oasis, standing stones) and its own chart colour.
  - **Fruit:** fruit trees, blueberry bushes and cactus bear in season. Pick with `e`, once per plant per season (save tag PICKED).
  - **Move costs:** set CDDA-style for both the player and NPCs (underbrush, rubble and shallows 3x; young trees now passable at 2.5x).
  - **Season visuals:** the tileset's seasonal and picked sprites are used. Plants stand on the neighbouring ground instead of a dirt square. Night and dusk tints scale the colours instead of adding to them.
  - **Night theft:** a guard catching a night thief is now verified by script.

- **Weather, body temperature, confiscation (2026-11-28):**
  - **Weather:** a weather system (clear, cloudy, fog, drizzle, rain, thunderstorm, snow, blizzard) weighted by season and local climate, drawn over the map.
  - **Air temperature:** set by latitude, height, season, hour and weather.
  - **Body temperature:** each body part warms or cools with clothing warmth, wetness (rain, spray, wading, swimming), shelter and fires. Very cold and freezing hurt the limbs (freezing reaches the head and torso too). Heat hurts the torso and head.
  - **Clothing:** clothing has warmth; new oilskin coat, wool hat and wool mittens; a clothes page in the outfitter (Tab); a jean jacket in the starting clothes.
  - **Confiscation:** a witness to a theft takes the goods back.
  - **Test mode:** `D w` sets the weather.

- **Ships about their business, more clothes (2026-11-28):**
  - **Ship types:** fishing boats, traders, patrols, nomad boats and bandit boats from nearby factions.
  - **Seamless traffic:** they spawn out of sight (more near busy harbors), sail past you or come in to fish, and leave over the horizon.
  - **Drawing:** real hulls with the owner's colours and flag, crew, and nets.
  - **Hailing (c):** news, trade, and fish.
  - **Fighting:** fire on a ship and patrols fight back while others flee; sinking a ship costs standing and leaves crates. Bandit boats shoot and board.
  - **Clothes:** 14 new pieces plus a sewing kit and wool blanket; 9 clothing recipes; sea gear on the drowned.

- **Ships rebuilt as vessels with crews; combat retune; playtest fixes (2026-11-28):**
  - **Ships:** each is a hull record carrying real crew on deck. You shoot the crew; with nobody left aboard she drifts and can be stripped with `e`. Gunfire into the planking sinks her. Talking goes to the crew with `c`.
  - **Bandit crews:** they are real bandits, so a bandit player's own gang no longer fights its boats. They shoot (35% of turns from a pitching deck) and board.
  - **Settlement anger:** the islander check ran after the anger flag was set, so bandit camps never heard about attacks. Everyone within 40 tiles now turns on you.
  - **Boathook:** `e` hooks a crate within 2 tiles of the hull. The "Finders keepers" text is gone.
  - **Guns:** criticals and headshots toned down; rifle rounds weaker; the Gunman starts with a Ruger 10/22; FAL and Mini-14 drop less often.

- **Hostile harbors on the chart; construction from scratch (2026-11-28):**
  - **Chart:** harbors that attack you on sight get a red cross on the chart and minimap, with standing in the cursor panel.
  - **Construction:** 43 jobs covering walls, doors and windows, floors, piers, land reclamation, furniture and earthworks, plus salvage jobs that yield rocks, glass, scrap and planks. There's a recipe for nails from scrap, and dowels can replace nails.

- **Boarding derelicts, hold search, less rain, faster drawing (2026-11-28):**
  - **Ships:** board empty ships from your deck, a pier or the shore. `e` searches her hold (the dead crew's things go there) or strips her, from land too. Items go in quietly or stay put, so no wear/wield popup storm.
  - **Rain:** wet spells hold less strongly and rain spells are shorter (about 8-20% of hours).
  - **Text rendering:** batched into runs; the HUD went from 5.5 ms to 1.3 ms, and a frame from 14 ms to 9.5 ms.
  - **Input lag:** removed the 25 ms sleep after every key.
  - **Test tools:** perf timers and `{wxstats}`, plus `run.ps1 -Exe` for the dev build.

- **Mortal figures, tougher zombies, landing parties (2026-11-28):** everyone in the legends now ages and dies (old worlds retire anyone over 100 on load). Zombies: genus hp 6d6+60, speed 85, accuracy 12, hit 12 bash, bite 14 pierce; fast/brute/drowned scaled up too. Plain zombies draw as one of mon_zombie_rot/tough/survivor by uid (the old mon_zombie looked like a gnome). Hostile bandit/patrol boats put their crews ashore after you, then call them back and sail off.

- **Hearths, layers, armour and wear, smashing loot, swimming, claiming ships, ship fights, arson (2026-11-28):**
  - **Hearths:** stoves, fireplaces and fire pits can be lit and fed.
  - **Clothes:** one item per layer on each body part; armour works for the first time (it never did); clothing wears and can be mended or reinforced (++); rare combat armour.
  - **Smashing:** breakable terrain drops debris.
  - **Sinking:** a sunk boat is survivable - swim, drown, cling to wreckage, get rescued by a friendly crew.
  - **Ships:** take abandoned ships with H; bandit and honest ships fight each other.
  - **Arson:** fires you set count as arson and turn the owners against you.
  - Details in CLAUDE.md 6.18.

- **Your boats stay, armour balance, fire heat (2026-11-28):**
  - **Boats:** boats you leave are saved whole and can be reboarded; they show on the chart.
  - **Bullets:** penetration applies to your armour, at least a quarter of any hit gets through, and hit messages show the damage after armour.
  - **Fire:** blazes burn people standing next to them, and creatures back away.

- **Hail a ship, no crate rest, death at sea, mainland hordes (2026-11-28):**
  - **Hailing:** shout and wave to bring a friendly ship over to pick you up.
  - **Drowning:** crates no longer stop it.
  - **Death message:** names where the sea took you.
  - **Mainland:** bigger hordes of tougher horde zombies, runners and brutes; far-off zombies idle, keeping turns fast.

## Engine fixes already made (needed for modern GCC and Windows)
`catacurse.cpp` (the Windows GDI version of curses):
- the colour-pair table held 50 entries but 64 are used (heap overflow)
- `wresize` deleted the window and left the caller with a dangling pointer
- `newwin(0, 0, ...)` must mean full screen (menus were drawn into a 0×0 window)
- `waddch` writes are now bounds-checked
- `flushinp()` added
- `delete[]` is used for array allocations

Other files: `files.cpp` (no `d_type` on Windows), `stringfunc.cpp` (out-of-bounds read), `mapgen.cpp` (a false "item chance 0" warning). `map.cpp` and `map.h` were reverted to the commit before upstream's broken last one.

## Build and test
- **Toolchain:** WinLibs GCC 16 (installed via winget), in `%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin`. Add it to PATH first.
- **Build:** `mingw32-make -f Makefile.Windows -j8 CXX=g++ OTHERS=-O2 snakeskin.exe`
  - **Always use -O2.** GCC 16 turns on libstdc++ assertions in unoptimized builds, and they abort on the engine's old latent bugs.
  - Header dependencies are tracked (`-MMD`). If a build behaves strangely, do a clean rebuild with `rm -rf objwin`.
  - Close a running `snakeskin.exe` before relinking, or the link fails with "Permission denied".
- **Playtesting:** `tools/drive.ps1` launches the game, sends keystrokes via PostMessage, and saves a screenshot of the window:
  - Example: `& tools\drive.ps1 -Launch -Keys "n{1}llll>> >Test>y{18}llll" -Out shot.png`
  - `{N}` waits N seconds and `~` is Enter. That key string creates a character and starts a game; world generation takes about 15 seconds.
  - Read the PNG to check the result.
- **Crash debugging:** `_NO_DEBUG_HEAP=1 gdb -batch -ex run -ex bt ./snakeskin.exe` (the debug heap hides heap corruption).
- **Engine notes:** the Makefile has no Linux build changes. The data is in `data/*.dat`, the map layout templates in `data/mapgen/*.map`, and the UI layouts in `cuss/*.cuss` (edit them with `cussed.exe`).

## Vision additions (from the user)
- Different island types: overrun islands, human settlements, faction strongholds.
- Boat weapons: a machine gun for limb damage, a cannon to breach walls.
- Factions and reputation: if you steal a cargo (or lose it to an attack), that faction becomes your enemy.
- The finite map's edge is the deadly overrun mainland.
- A bandit faction with AKs. Base them on an in-world identity, not a real ethnicity.
- Worldgen and history like Dwarf Fortress, drawn in Cataclysm2's ASCII look.

## Not done yet (roadmap)
4. **Sea dangers:** sea zombies, storms, reefs, hull damage. Re-theme island monsters (there are only 13 types today).
5. **Polish:** the title screen still shows the Cataclysm II banner (`cuss/i_starting_menu.cuss`), and the starting missions are leftovers ("take some codeine"). The Help menu's Key Commands, Item Index and Monster Index pages were never implemented upstream (`help.cpp`). Long sea trips are slow (about 25 tiles per world tile); the user has ruled out autopilot, so speed has to come from faster boats or shorter routes.

Build in playable milestones, test each one with drive.ps1 screenshots, show me the screenshots, and commit when a milestone works. Start by asking me which milestone to do next, or do #1 (ports and cargo) if I don't say.

## 2026-11-29 - History goes on in play; start season

- Every change of season runs a world turn (live_world.cpp, History::live_season): the yearly
  history steps with a 1 in 4 chance each, so settlements grow/starve/fall, factions war, raid,
  colonize, split, and leaders die while you play. Your home never falls.
- Changed submaps are rebuilt when their sector next loads (Submap_pool::stale, saved in LIVE);
  sector files are no longer deleted (story finales benefit too). People of fallen places are
  removed off-screen. Contracts/quests tied to fallen places are called off with news.
- Rumours carry recent events; ships of factions at war fight.
- Role screen `w`: start season (summer easy .. winter brutal).
- Tests: {season:x}, {fall:name}, history line in log.txt.

## 2026-11-29 - Churchyards, burials, grave robbing; live-history fixes

- Harbors get fenced churchyards with old graves; islanders carry their dead there and bury
  them (fresh grave with a cross). Headstones can be read (e); graves dug up with a shovel for
  loot; being seen by a local shuns you (-60) on the spot.
- Live history spares story targets and never spawns gangs from your home; hit jobs on dead
  factions are called off. Village growth/shrink verified by script.
- Test commands: {pop:name=n}, {kill:x|any}, {goto:x,y|grave}.

## 2026-11-29 - Churchyards in ruins; bodies rot

- A fallen harbor's ruins keep its churchyard (broken fence, its graves). Harbors lay the
  churchyard out before their other buildings so small ones get one too.
- Digging up a fresh grave gives a corpse (< 2 days), a rotting body (< 30 days) or a skeleton;
  old graves give skeletons. Burial times saved (BURIED).
- Test screenshots: {seeall}, {zoom}, {view}; {dig}, {age}, {goto:fresh}.

## 2026-11-30 - Back to the menu, load screen, fence climbing, faction emblems

- Death, suicide and save-and-quit return to the start menu: main.cpp rebuilds GAME with
  placement new, so nothing of the old run carries over.
- Load screen: save list plus a preview read straight from each .sav (world, who and where
  from, date, charted %, harbors, home emblem, explored chart zoomed to fit). d deletes.
- e climbs fences, railings and low walls (not log palisades) if the far side is free;
  tall fences can slip you back. Test command {ter:name,dx,dy}.
- Opening messages fit your start instead of "the clothes on your back".
- emblem.cpp: seeded pixel-art medallions per faction (rim, glossy field, pattern, motif by
  kind), on legends pages, start picker, role screen and load screen.

## 2026-11-30 - Playtest fixes (second round)

- Gate guards scale with population; starter quests only offer what the island and your
  purse allow (rocks off the beach always work); real zombie counts drive culls.
- Villages are laid out after the coast is shaped, so the sea no longer floods streets.
- Canvas canopy deck part keeps rain off; part keys never clash with movement.
- Held keys can't dismiss prompts; raiders come as a real bandit boat from off-screen,
  luggers and cutters sail in; x looks past the zoomed view; charts/port text fixed.
