# Building and testing

## Requirements

- Windows, Visual Studio 2019 (toolset 14.29), CMake and Ninja shipped with VS.
- Two configurations:
  - **x86** (32-bit) builds everything: the engine, the game, the unit and smoke tests, the diff tests and the HD
    stand (they load the 32-bit original exe into the process), and the frozen-build oracle;
  - **x64** (64-bit) is for the mod version only: the engine, `h3_game`, `h3_mcp`, `h3_unit` and the control smoke
    test. The original line (`main`) is 32-bit only.
- Python 3 for the two audit tests (optional: without it they are not registered). The audits also read the
  function names of [homm3-decomp](https://github.com/sushi-shi/homm3-decomp): clone it into
  `Reference\homm3-decomp-src` (revision `e5ffd06` is the one the baseline was made with).
- For the tests and for playing: your own installed game, read-only:
  - `H3_ORIGINAL_DIR`: a game folder with `Data\*.lod`, `Maps\` (and saves in `Games\` for the save tests);
  - `H3_GOG_EXE`: the English GOG Complete `HEROES3.EXE` (2,732,032 bytes, sha256 in [re/README.md](../re/README.md)).

  Defaults (when the variables are not set): `Original\` and `Reference\GOG_Complete\Heroes3_GOG_Complete.exe` next to
  the sources. Both paths are git-ignored here. Without game data the tests report SKIP instead of failing.

## Build

```
set H3_ORIGINAL_DIR=C:\Games\Heroes3
set H3_GOG_EXE=C:\Games\Heroes3\HEROES3.EXE
build.cmd
```

`build.cmd` builds Release into `build\Release` and runs ctest. `build.cmd Debug` builds Debug, `build.cmd nobuild`
only runs the tests of an existing build. `tools\build_release.cmd` builds everything without running the tests;
`tools\build_portable.cmd` builds a `h3_game.exe` to give away (no path of the build machine inside, finds the game
next to itself).

x64: `tools\build_x64.cmd` builds into `build\x64` without running the tests; `tools\build_both.cmd` builds both
configurations. The release archive (`h3_mod.exe`, 64-bit, portable) is made by `scripts\make_release.ps1`.

## Outputs

| Target | What |
|---|---|
| `build\Release\src\h3_game.exe` | the game on our engine (see [install/README.md](../install/README.md); options in `re/notes/app.md`) |
| `build\Release\tests\h3_unit.exe` | unit tests |
| `build\Release\tests\h3_difftest.exe` | diff tests against the original exe |
| `build\Release\tests\h3_hdstand.exe` | diff tests of the HD Mod / SoD_SP options against the real mods on the stand |
| `build\Release\src\h3_mcp.exe` | the MCP server over the game's control API |
| `build\x64\src\h3_game.exe` | the mod version, 64-bit |

## Tests

| ctest name | What it checks |
|---|---|
| `unit` | parsing of game formats, our helpers |
| `difftest` | every ported subsystem against the original exe loaded into the test process |
| `audit_callgraph` | `tools/scripts/callgraph_audit.py`: every callee of an original function is called or marked in our port (`re/audit/baseline.csv`) |
| `audit_branches` | `tools/scripts/branch_coverage.py`: every block of a ported function not reached by a test has a reason in `re/audit/branch_gaps.csv` |
| `audit_literals`, `lang_check` | constants of the original kept as named values; every interface text present in English and Russian |
| `*_smoke` | the running game, hidden: control API, options and the Mods window, HD windows, layouts, graphics, saves, replays, network |

The smoke tests start `h3_game` without a window and need the game data; with `H3_AV_MUTE=1` they make no sound.

The diff tests take a sample by default (every 8th installed map and save, part of the random cases); `H3_FULL=1` runs
everything (allow hours). `h3_difftest.exe <filter>` runs matching tests only; `--gog` (default) uses `H3_GOG_EXE`.

How the harness works: the test restarts itself as a suspended process, reserves the exe's address range, loads the
image at `0x400000`, resolves system imports for real and game DLL imports to traps, initializes the image's CRT, and
then calls original functions directly (`ref::CallThis/CallFast/CallCdecl` in `tests/difftest/ref_image.h`). Our
binaries are linked at `0x20000000` so the two never overlap.
