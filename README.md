# Snakeskin

A roguelike of sailing, salvage and survival among drowned islands.

The dead walk on the mainland. What's left of the living hold out on the islands
in fishing co-ops, garrisons, congregations, trading houses, sea-nomad flotillas,
clinics and bandit gangs, each with its own history, wars and grudges. You start
on one island with almost nothing. You earn a boat, and from there it's up to you
how you get by: trading, hauling cargo, taking jobs, raiding or scavenging the dead
towns.

## Features

- **Sailing.** Every boat is a real hull on the map. You steer every tile, with no
  autopilot. Fit out the deck with guns, nets, motors, lockers and plating. Heavy
  seas and the storm belt will break a boat that isn't built for them.
- **A world with history.** Each world is generated with decades of history:
  factions land, found settlements, go to war, fall to the dead, split and turn
  pirate. That history keeps going while you play, a season at a time.
- **Factions.** Seven kinds of faction, each with its own trade, prices, village
  style and storyline. Your standing with each changes what you're offered, and
  whether you're shot on sight.
- **People.** Islanders have names, ages and opinions, and will tell you some of
  it if they like you. They give jobs, keep watch at night and bury their dead.
  They notice theft, grave robbing and lock picking.
- **Ships at sea.** Fishing boats, traders, patrols and bandits go about their
  business, fight each other, board you, and can be stripped or claimed.
- **Survival.** Weather and body heat, hunger and thirst, broken bones and
  splints, fire, swimming and drowning.
- **Gear.** Item condition, from `++` to `..`, affects damage, accuracy and
  armour. Repair things yourself or pay a smith. Special ammunition, a choice of
  snap, aimed or precise shots, crafting tiers from stone tools to smithing, and
  construction.

## Playing

Get the launcher, choose a folder and press **Install game**. It keeps the game up to
date, can go back to the version before, and backs up your saves.

- **Windows:** [SnakeskinLauncher.exe](https://github.com/martynas23/cataclysm-snakeskin/releases/latest/download/SnakeskinLauncher.exe). Windows may warn about
  an unknown app the first time: choose "More info", then "Run anyway".
- **Linux:** [SnakeskinLauncher-linux](https://github.com/martynas23/cataclysm-snakeskin/releases/latest/download/SnakeskinLauncher-linux). Make it executable
  (`chmod +x SnakeskinLauncher-linux`) and start it. The game needs SDL2 and SDL2_image;
  the launcher says how to install them if they're missing.

Without the launcher: download `snakeskin-windows.zip` or `snakeskin-linux.zip` from the
[releases page](https://github.com/martynas23/cataclysm-snakeskin/releases), unpack it and
start `snakeskin` in the folder.

## Building it yourself

### Windows

You need a C++ compiler. The free WinLibs GCC works:

```
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

Then double-click **`build.bat`**, or run it from a terminal. It builds
`snakeskin.exe` and offers to start it. `build.bat run` builds and starts it
straight away. The first build takes a few minutes; later builds only recompile
what changed.

To build by hand: `mingw32-make -f Makefile.Windows -j8 CXX=g++ OTHERS=-O2 snakeskin.exe`

### Linux

The Linux build uses SDL2. Install a compiler and the SDL2 libraries:

```
sudo dnf install gcc-c++ make SDL2-devel SDL2_image-devel             # Fedora
sudo apt install g++ make pkg-config libsdl2-dev libsdl2-image-dev               # Debian, Ubuntu
```

Then, in this folder:

```
make -j$(nproc)
./snakeskin
```

`make run` builds and starts it.

### Either way

Start the game from this folder: it loads its data, tiles and font from the
folders beside it. The window can be resized or maximised, and it remembers its
size.

## Controls

Movement is `hjklyubn`, the numpad or the arrow keys. Other keys follow
Cataclysm: Dark Days Ahead.

| Key | | Key | |
|---|---|---|---|
| `e` | interact (talk, open, search, fell a tree) | `c` | talk |
| `H` | take or leave the helm | `P` | harbor menu |
| `J` | cargo, quests and standing | `M` | sea chart |
| `f` | fire (`s` snap, `f` aimed, `p` precise) | `v` | boat guns |
| `i` | inventory | `a` | apply or use |
| `w` / `W` / `T` | wield / wear / take off | `E` | eat or drink |
| `g` | grab and drag furniture | `s` | smash |
| `&` / `*` | craft / construct | `B` | boat editor |
| `$` / `|` | sleep / wait | `K` | skills |
| `V` | list what's around | `x` | look |
| `z` / `Z` | zoom in / out | `` ` `` | tiles or text |
| `w` (on the chart) | weather on or off | | |
| `S` | save and quit | | |

All bindings are in `data/keybindings.txt`.

## Credits and licence

Snakeskin is built on **Cataclysm II** by Whales
(https://github.com/Whales/Cataclysm2) and keeps its GPLv3 licence: see `LICENSE`.

The graphics are the **ChestHole** tileset from Cataclysm: Dark Days Ahead 0.C,
licensed CC-BY-SA 3.0: see `gfx/ChestHole/CREDITS.txt`.
