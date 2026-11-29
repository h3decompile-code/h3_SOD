# Building and testing

## Requirements

- Windows, Visual Studio 2019 (toolset 14.29, x86), CMake and Ninja shipped with VS. The build is 32-bit only: data
  layouts and the diff-test harness assume x86.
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

## Outputs

| Target | What |
|---|---|
| `build\Release\src\h3_game.exe` | the game on our engine (see [install/README.md](../install/README.md); options in `re/notes/app.md`) |
| `build\Release\tests\h3_unit.exe` | unit tests |
| `build\Release\tests\h3_difftest.exe` | diff tests against the original exe |

## Tests

| ctest name | What it checks |
|---|---|
| `unit` | parsing of game formats, our helpers |
| `difftest` | every ported subsystem against the original exe loaded into the test process |
| `audit_callgraph` | `tools/scripts/callgraph_audit.py`: every callee of an original function is called or marked in our port (`re/audit/baseline.csv`) |
| `audit_branches` | `tools/scripts/branch_coverage.py`: every block of a ported function not reached by a test has a reason in `re/audit/branch_gaps.csv` |

The diff tests take a sample by default (every 8th user map and save, part of the random cases); `H3_FULL=1` runs
everything (allow hours). `h3_difftest.exe <filter>` runs matching tests only; `--gog` (default) uses `H3_GOG_EXE`.

How the harness works: the test restarts itself as a suspended process, reserves the exe's address range, loads the
image at `0x400000`, resolves system imports for real and game DLL imports to traps, initializes the image's CRT, and
then calls original functions directly (`ref::CallThis/CallFast/CallCdecl` in `tests/difftest/ref_image.h`). Our
binaries are linked at `0x20000000` so the two never overlap.
