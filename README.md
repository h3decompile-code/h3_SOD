# Heroes 3 AI — a reimplementation of Heroes of Might and Magic III: SoD 3.2

This project rewrites the engine of Heroes of Might and Magic III: The Shadow of Death 3.2 from scratch in C++.

The reference is the original English `HEROES3.EXE` (GOG Complete, engine 3.2). Every ported function is checked by a
diff test: the test loads the original exe into its own process and compares its results with ours on the same inputs.
There are no hooks and no code patching inside the original game. This is a separate program that reads the data of a
game you own.

**This is the `mod` branch**: the mod version, built on top of the frozen 1:1 original (branch `main`, tag
`original-freeze-1`). It adds:
- the behavior of HD Mod and SoD_SP as options, each one checked with the option off (the original) and on (as the mod);
- our own built-in mod, Extended Logic;
- a Mods window and third-party mod packages;
- recordings of games and a replay viewer;
- English and Russian interface texts;
- a control API with an MCP server;
- a 64-bit build.

Some of this work is unfinished: see [How close it is to the original](#how-close-it-is-to-the-original),
[Known limits](#known-limits) and [docs/status.md](docs/status.md).

## Two lines

| Branch | What |
|---|---|
| `main` | the 1:1 reimplementation of the original game, frozen at `original-freeze-1`. It only gets fixes of bugs the original also has, each with a diff test |
| `mod` | the mod version on top of `main` (this branch) |

## Repository layout

The layout mirrors the working project, so paths in notes and code comments (`re/notes/...`, `src/h3/...`) resolve as written.

```
src/          the engine: src/h3/** (game code by subsystem), src/app/** (the h3_game executable: Win32, output, AV, replays)
tests/        unit tests, smoke tests of the running game, diff tests against the original exe (tests/difftest)
re/           analysis of the original and of HD Mod / SoD_SP: notes on every subsystem, audits, names, types, patch maps
tools/        analysis and test scripts (tools/scripts), build helpers (tools/*.cmd)
lang/         interface texts of the mod version (English, Russian)
docs/         status, building and testing, options and mods, replays, findings log
install/      how to play: a release archive over an installed game, or a build of your own
scripts/      maintenance of this repository (sync from the working project, release packaging)
```

## Where to start

| I want to | Go to |
|---|---|
| Play on our engine | [install/README.md](install/README.md). You need your own copy of the game |
| Learn about the options (HD Mod, SoD_SP, Extended Logic) and mods | [docs/mod-options.md](docs/mod-options.md) |
| Record a game and watch it | [docs/replays.md](docs/replays.md) |
| Build and run the tests | [docs/building.md](docs/building.md) |
| Use the analysis results | [re/README.md](re/README.md) |
| Load our names and types into Ghidra | [re/exports/markup/README.md](re/exports/markup/README.md) |
| See what is done and how | [docs/status.md](docs/status.md), [docs/findings.md](docs/findings.md) |

## How close it is to the original

The game's rules are compared with the original program function by function (535 diff tests over the 3662 ported
functions) and in whole games: the state of the game, day by day, on several hundred maps and saves, games of 21
days with the computer players among them. HD Mod's and SoD_SP's changes are compared with the real mods running on
a test stand. In a game this large a rare difference may still turn up: if you see one, please
[open an issue](https://github.com/h3decompile-code/h3_SOD/issues) with the saved game, and it will be looked at.

## Known limits

- **Replays are a test feature.** A game is recorded only when you switch recording on for it; a new game never
  records by itself. For now a recording holds the players' clicks and keys; later it will hold the game's actions.
  Recordings made now will still open in later versions.
- **Files taken from an installed HD Mod.** None of them is in our archive. All but the first are optional:
  - an exe the game's tables are read from: GOG Complete's `HEROES3.EXE` or HD Mod's `_HD3_Data\Heroes3.exe`
    (one of them is needed);
  - `_HD3_Data\Common` (about 19 MB): HD's frames and bars of the large resolutions and the pictures of its larger
    windows, with its cosmetic fixes (`Fix.Cosmetic`) and Russian fonts (`Rus.Fonts`) inside. Without it the game
    runs at large resolutions with the original's windows in the middle, and the battle's side panels (the order of
    moves, the quick spells) are not shown;
  - `_HD3_Data\Packs\SoD_SP\SoD_SP.lod`: SoD_SP's own pictures. Without it the order of moves is shown without its
    coloured frames, and the pictures of the turrets, of hidden events and of the "find" window's button are left out;
  - `_HD3_Data\Templates`: HD's templates of random maps.

  The simplest way: install HD Mod with its SoD_SP pack into the game folder, then unpack our archive there.
- **Not there:** the tournament parts, simultaneous turns and the other network parts of the mods (the online lobby).

Planned, without dates: recordings of actions instead of clicks; branching a game off at any step of a replay; the
rest of HD Mod and SoD_SP; more Extended Logic features; a map editor; more languages.

## License

[MIT](LICENSE) for the code and analysis in this repository.

No original game files are in git. A release archive holds only our program, its texts and the files listed in its
README. You need your own copy of the game.

Heroes of Might and Magic is a trademark of Ubisoft. This is an unofficial non-commercial project, not affiliated with
Ubisoft or with the authors of HD Mod and SoD_SP. Third-party materials are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
