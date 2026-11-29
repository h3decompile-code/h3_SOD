# Project status

Updated: 2026-11-27 (working project `c83d4836`). The detailed working log is [findings.md](findings.md); every
subsystem has a write-up in [re/notes](../re/notes).

## Goal

A complete reimplementation of Heroes of Might and Magic III: The Shadow of Death 3.2 as a new C++ program whose
behavior matches the original 1:1, then a mod version on top of it that stays compatible with the original's maps and
saves.

## Reference

The original English `HEROES3.EXE` of GOG Complete (engine 3.2, 2,732,032 bytes, MSVC 6). The diff tests load this
exe; addresses in code and notes are its addresses unless a file says otherwise (several tables also carry the
addresses of the English SoD 3.2 exe that HD Mod runs and of the Russian SoD 3.2 build, see
[re/README.md](../re/README.md)). The matching decompilation [homm3-decomp](https://github.com/sushi-shi/homm3-decomp)
(CC0) of the same exe was the main reading aid; every ported function is confirmed against the exe itself.

## Method

1. Read the function (homm3-decomp, the assembly, our Ghidra database with names and types from H3API and homm3-decomp).
2. Port it to C++ (`src/h3/...`), keeping the original's data layouts where saves or out-of-range values depend on them.
3. Diff test (`tests/difftest`): the harness loads the original exe into its own 32-bit process at `0x400000`, puts
   the same state into both, calls the original and ours, and compares results, memory and, for drawing code, pixels.
4. Audits keep the port honest: a call-graph audit (every callee of an original function is called or marked) and
   branch coverage (every block of a ported function not reached by a test has a recorded reason: dead, proven
   unreachable, a crash of the original, ...). Tables in [re/audit](../re/audit).

## Done

- **Porting**: 3662 of the 3672 functions of the game code are ported or replaced by our own implementation (99.7%;
  STL / iostream internals by `std`, DirectDraw by our output, and so on); the other 10 are never called by the
  original.
- **The game** `h3_game` runs on our code end to end: startup, main menu, lobby (single, hot seat, network), new
  games and saves of every version, adventure map, object visits, towns, heroes, battles (visible and hidden),
  adventure and combat AI, random map generator, campaigns, sound and video, the Windows menu bar.
- **Tests**: 535 diff tests, all passing in the full run (`H3_FULL=1`: every installed map and save); unit tests;
  both audits pass.
- **The freeze**: this state is tagged `original-freeze-1` (branch `main`): from here `main` only gets fixes of bugs
  the original also has.
- **Out-of-range values**: hex-edited maps and saves (ids past the tables, odd player numbers) behave as in the
  original: reads past the exe's tables are modeled, crashes of the original are documented
  ([re/audit](../re/audit)).
- **Analysis**: names, signatures, vtables and types from H3API and homm3-decomp ported onto three builds (English
  GOG, English SoD 3.2 run by HD Mod, Russian SoD 3.2); a map of all HD Mod / SoD_SP patches by address; the whole
  Ghidra markup exported as text ([re/exports/markup](../re/exports/markup/README.md)).

## Next

1. The mod version (branch `mod`): refactoring by layers, HD Mod and SoD_SP behavior as options tested in both states,
   a control API with an MCP server, mods.
2. Later: Russian texts of the exe, a map editor, a release with an installer for an owned copy of the game.
