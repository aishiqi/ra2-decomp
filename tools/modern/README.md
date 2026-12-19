# Modern MSVC build

`build.py` builds `gamemd.exe` from `src/` with the current Visual C++ toolset (x86) instead
of VC6. It is for running and debugging the game: nothing it produces is compared with the
original, and it changes nothing about the VC6 matching build or the checker.

## Building

Needs Visual Studio 2022 or later with the C++ desktop workload (x86 tools, ATL), Python
with `uv`, and the TibSun archive at `reference/tibsun` (step 1 of the main README clones it;
the compiler itself is not needed).

From an **x86 Native Tools Command Prompt**:

```bat
uv run tools/modern/build.py
uv run tools/modern/build.py --artwork-from orig\gamemd.exe
```

The second form also takes the icons and cursors from your copy of the game; without it the
exe has the dialogs, menu and version block but no icons. Output goes to `build/modern/`:
`gamemd.exe`, `gamemd.pdb` (for the Visual Studio debugger), `gamemd.map`, one compiler log
per failing source in `logs/`, and `summary.json`.

The **Modern MSVC build** workflow (`.github/workflows/modern-msvc.yml`) runs the same build
on `windows-latest` and uploads the exe, PDB and map as an artifact.

## How it differs from the VC6 build

- Flags keep VC6's code model where the source depends on it: `/arch:IA32` (x87), `/Gr`
  (fastcall default), no C++ exceptions, `/Zc:forScope-`, `/Zc:wchar_t-`, `/permissive`.
- `_CONST_RETURN=` restores the CRT's non-const `strchr`/`wcsstr` returns, and
  `compat.h` (forced into every source) adds VC6's `abs` conversion for unsigned arguments.
- `vc6_literals.asm` defines the one string literal that `src/ra2asm/cell.asm` names by its
  VC6 decoration.
- A few sources carry `#ifdef RA2_MODERN_MSVC` blocks where current MSVC rejects what VC6
  accepted. VC6 never defines that macro, so it compiles exactly the code it did before.
- The link is unpinned: functions and data sit wherever the linker puts them.

## Running it

Copy the built `gamemd.exe` into a **copy** of your Yuri's Revenge 1.001 install, never over
your only original. The game still needs its own data files and DLLs (`binkw32.dll` and the
rest of the install).
