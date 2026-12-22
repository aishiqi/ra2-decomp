# Native macOS build (Apple Silicon, SDL2)

A third build of the same sources, next to the VC6 matching build and the modern MSVC build.
It compiles the game with clang for arm64 and draws, plays audio and reads input through SDL2.
Everything specific to it is behind the `RA2_SDL` macro, so the Windows builds compile exactly
the text they did before; every edited `src/` file still prints MATCH under `tools/check.py`.

Status: every source compiles and `gamemd` links. It has not been run yet.

## Build

```bash
brew install sdl2 cmake
cmake -S . -B build/macos
cmake --build build/macos -j12
```

The TibSun archive must be in `reference/tibsun` (as for the other builds). `port/compile_check.py`
runs every source through clang with `-fsyntax-only` and summarises the errors.

## Layout

- `port/win32/include/`: a small Win32 layer for kernel32/advapi32 and the C runtime, COM/OLE/ATL,
  winmm timers, Winsock and IPX. There is no user32, GDI, DirectDraw or DirectSound emulation:
  `win32_user.h` and `win32_gdi.h` hold only constants, plain types and trivial inlines.
- `port/sdl/*.cpp`: that layer's implementation. Files resolve Windows paths case-insensitively;
  the registry persists under `~/Library/Application Support/ra2-decomp`.
- `port/sdl/media/`: the SDL window, message queue, keyboard and mouse, the 16-bit video surfaces
  presented through an SDL texture, and an SDL audio mixer for the game's sound voices.
- `port/sdl/menu/`: the shell menus redrawn with the game's own gadgets and art, laid out from the
  dialog templates in `src/resources/gamemd.rc` (`gen_dialogs.py` generates `dialog_templates.inc`).
- `port/sdl/asm/`: C versions of every x86 assembly routine.
- `port/inspect/`: the live state inspector (below).
- `port/assets/`: the asset extractor and its checker, and `port/sdl/asset_folder.cpp` serves the
  extracted folder to the game (below).

## Behind other windows

On the Mac the game goes on while another application is in front, at the speed it is set to, and
draws nothing until it is in front again. Unlimited speed is held to 60 frames a second meanwhile,
and the sound is off. On iPhone and iPad the game pauses instead.

## Inspecting a running game

With `RA2_INSPECT=1` (or a port number) the game serves its memory read-only on 127.0.0.1:5577,
and keeps running while another window has focus. `port/inspect/inspector.py` shows a live tree of
the game's globals (houses, every object list, the type lists, rules, map, session), with each
object's fields, bases, vector elements, and pointers followed to the most-derived class. Layouts
come from the build's debug information through LLDB, so the tree covers every field without
per-class code.

Selecting a row fills the panel on the right: for a unit, infantry, aircraft or building, its cameo
and a live crop of the battlefield around it, then its type, owner, health, position, mission,
experience and target; for a type, its cost, strength, armour, speed and weapons; for a house, its
country, credits and power. The game reads cameo files through its own file system on its main
thread, between frames.

The language button (or `--lang zh`) switches the interface between English and Chinese. Values that
quote a known INI identifier get a comment with its name and what the abbreviation means, for
example `"E2"    // Conscript: Soviet basic infantry`; the table is `port/inspect/names.py`. The
Description column explains each property name, and the panel lists all of the selected object's
properties with the same explanations. `port/inspect/property_names.py` holds hand-written entries
for the main classes; other names are translated word by word through its glossary.

```bash
RA2_INSPECT=1 build/macos-dbg/gamemd -win --skirmish
python3 port/inspect/inspector.py
python3 port/inspect/inspect_backend.py --print "Units/[0]" --depth 2
python3 port/inspect/inspect_backend.py --print "Units/[0]" --details
```

The window needs a `python3` with Tk 8.6 (python.org or Homebrew). It starts
`inspect_backend.py` under Xcode's Python, the only one that can load LLDB, so Xcode must be
installed. Type a global's name, or `0xADDRESS TypeName`, in the box to add it as a root; the
right-click menu copies values and pins rows. Live mode re-reads the open rows and the preview every
second.

## Recording and replaying skirmishes

With `--record` a skirmish is recorded to `Replays/<date>-<time>.rec` in the game folder, through
the game's own record and playback code: the scenario, random seed and options, the skirmish setup,
then each frame's events, camera position and selection. `--record=PATH` records to a given file;
without either, nothing is recorded. `--replay` plays back the newest recording, and
`--replay=PATH` a given one.

A replay runs in an inspector mode: the camera is free (scroll at the screen edge, `F` centres on
the selection), any unit or building can be selected to see it, and no order can be given, because
every click on the map can only select. The sidebar shows the recorded player's money and
production. The command bar holds only a slower and a faster button and the current speed; `+` and
`-` do the same, stepping through 1/4x, 1/2x, 1x, 2x, 4x, 8x and as fast as the machine runs.
Space pauses and Esc ends the replay. `--replay-speed=2` (or `max`) sets the starting speed, and 1x
is the speed the game was recorded at. The speed changes how fast the port's clock runs, not the
game-speed setting: that setting also sets infantry animation rates, so a replay keeps the recorded
one to play out the same way.

```bash
build/macos-dbg/gamemd -win --skirmish --speed=1
build/macos-dbg/gamemd -win --replay --replay-speed=4
```

A recording plays back only on the build that made it, because the events hold the build's own
structure layouts. `RA2_REPLAY_CRC=PATH` writes each frame's game CRC, to compare a recording with
its replay. They differ for about 30 frames after each mouse order, while the `RING` animation the
game draws at the clicked cell (made from the mouse, so only on the recording side) is on the map.

## Running from an extracted asset folder

`port/assets/extract.py` unpacks every MIX archive in a game folder into a folder tree, and the
port can run from that tree instead of the MIX files:

```bash
python3 port/assets/extract.py GAME_DIR GAME_DIR/Assets
build/macos-dbg/gamemd -win --assets
```

`--assets` reads `Assets` in the game folder; `--assets=DIR` or `RA2_ASSETS=DIR` names another.
Each archive becomes a directory of the same name, nested archives included, so a file sits where
the archives held it: `Assets/ra2.mix/local.mix/rules.ini`. Shapes (`.shp`, `.sha`, and the
theater objects), isometric tiles and PCX pictures become indexed PNG files named after the
original with `.png` added; string tables (`.csf`) and palettes (`.pal`) become text with `.txt`
added; sound, voxels, movies, maps and INI files stay as they were. A MIX keeps only a hash of each
name, so names come from the exe and the game's own text files; a file whose name stays unknown
goes in `_unnamed/` under its hash, which the game still finds it by. `_files.txt` lists every file
with its hash.

A shape's PNG holds one canvas-sized cell per frame; a tile set's holds one row per tile with the
diamond, its extra image and then both depth layers. Index 0 is transparent and the preview
palette is a guess, since the game picks palettes at draw time. The PNG's `ra2` text chunk keeps
the header fields, so edit the pixels in a tool that keeps the image indexed and the chunk intact.

At start the port rebuilds every converted file in memory and serves each top-level directory as a
plain MIX in the game folder; nothing is written back. The extractor checks every conversion
rebuilds the original bytes, and `RA2_ASSETS_CHECK=LIST` makes the game list what it serves, for
`python3 port/assets/verify.py GAME_DIR LIST` to compare with the original archives.

## iPhone and iPad

The same sources build an iOS app in landscape. SDL2 has to be built for the iOS SDK first, from
the SDL2 source release unpacked into `build/ios-sdl-src` (use `iphoneos` for a device):

```bash
cmake -S build/ios-sdl-src/SDL2-2.32.10 -B build/ios-sdl-b-iphonesimulator -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF -DCMAKE_INSTALL_PREFIX=$PWD/build/ios-sdl-iphonesimulator
cmake --build build/ios-sdl-b-iphonesimulator -j12 && cmake --install build/ios-sdl-b-iphonesimulator
cmake -S . -B build/ios-sim -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_BUILD_TYPE=Release -DSDL2_DIR=$PWD/build/ios-sdl-iphonesimulator/lib/cmake/SDL2
cmake --build build/ios-sim -j12
```

The game reads its files from the app's Documents folder (Finder can copy them there), or from
`RA2_GAME_DIR`. A launch with no arguments takes them from `arguments.txt` in that folder. The game
size defaults to 608 pixels tall (768 on an iPad) at the screen's proportions, drawn at
`--high_dpi_scale=2`. The GPU converts the picture's colours unless `--no-gpu` is given.

```bash
xcrun simctl install booted build/ios-sim/gamemd.app
SIMCTL_CHILD_RA2_GAME_DIR=/path/to/game xcrun simctl launch --console-pty booted org.ra2decomp.gamemd --assets --skirmish
```

Touch: a tap is a left click, a finger that moves or is held drags (a selection box), two fingers
drag and pinch-zoom the battlefield, and a two-finger tap is a right click. A connected keyboard
and mouse work as on the Mac; the mouse takes over the pointer where the last touch left it.

## Known gaps

- Bink movies are not played (`BinkOpen` always fails).
- Westwood Online and the modem menus, and the diplomacy dialog, behave as cancelled. The Internet
  button uses Supabase or a game server instead; see `port/server/README.md`. Score screens show
  their layout without the statistics rows.
- The game keeps pointers in 32-bit integers in places; arm64 macOS has no memory below 4 GB, so
  those sites need fixing before the game can run.
- Save games use this build's own format and are not compatible with the Windows game.
