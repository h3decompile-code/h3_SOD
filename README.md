# Heroes 3 AI — a reimplementation of Heroes of Might and Magic III: SoD 3.2

The engine of Heroes of Might and Magic III: The Shadow of Death 3.2, rewritten from scratch in C++.
The reference is the original English `HEROES3.EXE` (GOG Complete, engine 3.2). Behavior matches it 1:1: every ported
function is checked by a diff test that loads the original exe into the test process and compares its results with
ours on the same inputs. There are no hooks and no code patching inside the original game; this is a separate program
that reads the data of a game you own.

**State (2026-11-27):** porting is done: 3662 of the 3672 functions of the original game code are ported or replaced
by our own implementation (99.7%; the other 10 are never called by the original). The game runs on our code
(`h3_game`): menus, lobby, adventure map, towns, heroes, battles, AI, random maps, campaigns, network.
Details: [docs/status.md](docs/status.md).

## Two lines

| Branch | What |
|---|---|
| `main` | the 1:1 reimplementation of the original game; after the freeze (`original-freeze-*` tags) it only gets fixes of bugs the original also has, each with a diff test |
| `mod` (after the freeze) | the mod version on top of it: refactoring, HD Mod / SoD_SP behavior as options, a control API (MCP), mods |

## Repository layout

The layout mirrors the working project, so paths in notes and code comments (`re/notes/...`, `src/h3/...`) resolve as written.

```
src/          the engine: src/h3/** (game code by subsystem), src/app/** (the h3_game executable: Win32, output, AV)
tests/        unit tests and diff tests against the original exe (tests/difftest)
re/           analysis of the original: notes on every subsystem, audits, names, types, classes, build maps, Ghidra markup
tools/        analysis and test scripts (tools/scripts), build helpers (tools/*.cmd)
docs/         status, building and testing, findings log, architecture plan
install/      how to put our exe into the folder of an installed game
scripts/      maintenance of this repository (sync from the working project)
```

## Where to start

| I want to | Go to |
|---|---|
| Build and run the tests | [docs/building.md](docs/building.md) |
| Play on our engine | [install/README.md](install/README.md). You need your own copy of the game |
| Use the analysis results | [re/README.md](re/README.md) |
| Load our names and types into Ghidra | [re/exports/markup/README.md](re/exports/markup/README.md) |
| See what is done and how | [docs/status.md](docs/status.md), [docs/findings.md](docs/findings.md) |

## License

[MIT](LICENSE) for the code and analysis in this repository.
No original game files are included in any form: neither in git nor in releases. You need your own copy of the game.

Heroes of Might and Magic is a trademark of Ubisoft. This is an unofficial non-commercial project.
Third-party materials are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
