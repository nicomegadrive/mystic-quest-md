# Mystic Quest MD

An unofficial, non-commercial fan project that turns **your own** Super Nintendo copy of *Final Fantasy Mystic Quest* (North American version,
revision 1.0 or 1.1) into a Sega Mega Drive / Genesis ROM.

**This is not a ROM, and it contains no game data.** It is a converter: it reads the maps, graphics, scripts and music from your ROM, on your
computer, and builds them together with a native Mega Drive engine written for this project.

*[Version française](README.fr.md)*

## Quick start

You need your own *Final Fantasy Mystic Quest* (USA) ROM, as a `.sfc` or `.smc` file. The European and Japanese versions do not work.

### Windows 10 or 11

1. Click the green **Code** button, then **Download ZIP**, and unzip it to a plain folder such as `C:\mystic-quest-md`.
2. Copy your ROM into that folder.
3. Double-click `setup.bat`, or drop your ROM onto it.

If Python is missing, setup offers to install it. Windows may show a warning because the script comes from the internet: choose
**More info**, then **Run anyway**.

### Linux

1. Install Python 3.10 or newer, and Wine with 32-bit support (the SGDK compiler is a set of 32-bit Windows programs).
   On Mint, Ubuntu or Debian: `sudo apt install python3 python3-venv wine`
2. Copy your ROM into this folder.
3. Run `./setup.sh`

### What happens

Setup asks once before it downloads anything, and keeps everything in this folder:

| What | From | Size |
|---|---|---:|
| numpy and Pillow | pip | about 20 MB |
| SGDK 2.11, the Mega Drive compiler | github.com/Stephane-D/SGDK | about 75 MB |

It then converts the data and compiles the game. The result is **`mystic_quest_md.bin`**: open it in an emulator such as BlastEm, Ares or
Genesis Plus GX, or copy it to a flash cartridge.

To update, unzip the new version over the old one and run setup again.

### Options

`setup.bat --help` (Windows) or `./setup.sh --help` (Linux) lists them all. The most useful:

| Option | Effect |
|---|---|
| `--yes` | do not ask before downloading |
| `--verbose` | show everything on screen |
| `--sgdk FOLDER` | use an SGDK 2.11 you already have |
| `--png` | also draw every area of the game in `out/zones/` |
| `--check` | install the tools and test the compiler, without a ROM |

Messages follow your system language, English or French; set `MQ_LANG=en` or `MQ_LANG=fr` to choose.

### If something goes wrong

- The full log is `out/setup.log`. Running setup again keeps what is already done.
- On Windows, avoid folders synced by OneDrive or Dropbox.
- When you open an issue, attach the log, but **never a ROM**, nor the `out/` and `src/bin/` folders.

## Controls

| Button | On the map | In battle |
|---|---|---|
| D-pad | walk, push boulders; world map: next place (yellow/red arrow: open path, grey arrow: closed) | choose |
| A | talk, open, use a tool, enter a place | confirm |
| C | next weapon; world map: enter a place | confirm |
| B | jump (one or two squares) | go back |
| START | menu | |

The right tool is picked for what stands in front of you: sword, axe for trees and bushes, bombs for cracked walls, Dragon Claw for hooks.
With a claw, walk into a climbable wall to climb it. If there is nothing to do, A tries the current weapon, so a bomb placed there is a bomb spent.

In battle, CONTROL switches your partner between AUTO and MANUAL. In the menu, CUSTOMIZE changes the window color and holds two
testing aids: travel to any area, and walk through walls.

## What works

- The whole story, from the first scene to the ending: the console runs the original event scripts read from your ROM.
- The original interface, title screen, name entry, dialogue windows next to the speaker, and area transitions.
- All the maps, with animated scenery, hidden rooms, chests, shops, puzzles and the world map.
- The battles: 81 monsters and bosses, their attacks and weaknesses, weapons, spells, items, statuses, experience and levels.
- The 26 songs, played on the FM and PSG chips with the game's own drum samples, and the sound effects.
- Saving to the cartridge (one slot).

## How it was tested

The Super Nintendo game and this one were played side by side in two emulators to compare pictures, speed, damage, chests and dialogue.
Battle rules (damage, critical hits, ailments, healing, counterattacks) are read from the original code and give the same numbers in both games.
A robot also played the converted game: it has followed the story from the first scene to "THE END" over several sessions, with refilled
hit points and weakened enemies. So the real difficulty of the battles still needs human players, and testing on real hardware is limited.
Reports are welcome.

## Known differences

- Instruments are FM equivalents, not the original samples; the SNES echo is only suggested. After a battle, the area's music starts over.
- Some ambient sounds (falls...) are missing.
- Story scene effects are drawn (earthquakes, flashes, crystals, boss deaths, lava, the walking tree...), within the console's limits: coarser fades, mosaic in 8-pixel squares.
- In battle, Quake only shakes the screen, Meteor uses the monsters' meteors, and a few boss attacks (Pazuzu's shield, spider webs, the final boss's own moves) only knock the character back.
- Colors are approximated: the Mega Drive shows 61 colors at once out of 512. Transparency is computed in advance.
- The transition mosaic has two pixel sizes instead of growing smoothly, and loading an area takes a little longer.
- A dialogue window does not dim when the other character speaks.
- Your partner's choices in AUTO mode are approximated.
- After a defeat, you restart the battle with full hit points, which is kinder than the original.

The [French readme](README.fr.md) has the complete list.

## How it works

| File | Role |
|---|---|
| `tools/setup.py` | runs all the steps; `setup.bat` and `setup.sh` only find Python and start it |
| `tools/convert.py` | converts everything to Mega Drive formats, into `src/data.*` and `src/bin/` |
| `tools/ffmq.py`, `scripts.py`, `screens.py`, `motion.py` | read the game's maps, scripts, interface and animations |
| `tools/title.py`, `cpu816.py` | run the original title screen on a small 65816 processor and record each frame |
| `tools/akao.py`, `music.py`, `synth.py`, `spc700.py` | read the scores and the sound driver, and convert them for SGDK's XGM2 driver |
| `tools/revision.py` | turns a 1.0 ROM into a 1.1, whose addresses the converter knows |
| `tools/build.py` | compiles |
| `src/` | the game engine, in C with SGDK |

The comments in the source code are in French.

## Disassembly

- `disasm/mystic_quest.cdl`: the code found in the ROM (39,046 instructions). In [DiztinGUIsh](https://github.com/diztools/diztinguish),
  create a project with your US 1.1 ROM, then import this file as a BizHawk CDL. It only holds markers, no game data.
- `disasm/labels.csv`: names of the routines this port follows, for the label window.

It starts from the ffmq-info project's DiztinGUIsh disassembly, with 4,218 more instructions where that one stopped short.

## Credits

- [FFMQRando](https://github.com/wildham0/FFMQRando) (MIT): where the game's data is and what it means, battle formulas, fixes from revision 1.0 to 1.1
- [ffmq-info](https://github.com/TheAnsarya/ffmq-info) (public domain): disassembly of the game
- [ff6gen](https://github.com/BlitzProcessing/ff6gen) (MIT): overall method, `tools/colorconv.py` and `tools/xgc.py`
- [VGMTrans](https://github.com/vgmtrans/vgmtrans) (zlib): meaning of the music commands
- [SGDK](https://github.com/Stephane-D/SGDK) (MIT): Mega Drive tools and library

This engine and converter were written with the help of Claude, Anthropic's AI assistant.

## Legal

The code of this project is under the [MIT license](LICENSE); the licenses of the projects it borrows from are in `ext/`.

*Final Fantasy Mystic Quest* belongs to Square Enix, which has nothing to do with this project, nor do Nintendo and Sega.
Use only a ROM of a game you own. Do not share your ROM, the ROM this program builds, or the `out/` and `src/bin/` folders.
