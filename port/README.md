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

## Known gaps

- Bink movies are not played (`BinkOpen` always fails).
- Network, Westwood Online and modem menus, the hotkey and sound dialogs, and the diplomacy dialog
  behave as cancelled. Score screens show their layout without the statistics rows.
- The game keeps pointers in 32-bit integers in places; arm64 macOS has no memory below 4 GB, so
  those sites need fixing before the game can run.
- Save games use this build's own format and are not compatible with the Windows game.
