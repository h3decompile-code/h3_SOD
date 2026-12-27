# Project status (the mod line)

## The original: frozen

Branch `main`, tag `original-freeze-1`.
- **Porting**: 3662 of the 3672 functions of the game code are ported or replaced by our own implementation (99.7%).
  The other 10 are never called by the original.
- **Tests**: 535 diff tests pass in the full run against the original exe; both audits pass.
- Since the freeze, `main` only gets fixes of bugs the original also has. Each fix comes with a diff test.

## The mod version: in progress

Branch `mod`.

| Part | State |
|---|---|
| HD Mod and SoD_SP as options | Large parts are done: the high resolutions and the 32-bit picture, HD's windows and interface additions, SoD_SP's options and fixes. Each option is compared with the real mod in both states. Some injections are still open (`re/patchmap/hd_test_ledger.csv`). Left out on purpose: the "Balance and gameplay" pack, the online lobby, simultaneous turns, the tournament parts |
| Extended Logic (our mod) | started: the exchange of heroes in a town |
| Mods window, third-party mod packages | done: options, sets, reset, saved games and network games carry the options |
| Recordings and the replay viewer | a test feature, switched on for each game by hand: recording (the players' clicks and keys; actions later), the viewer's panel and list, one row per press, battles entered, pause, rewind, play on from a step on the map or in a battle |
| Interface texts | English and Russian (`lang/`) |
| Control API and MCP server | done: `h3_mcp`, `re/notes/mcp-control.md` |
| x64 build | the mod version builds and runs as a 64-bit program. The diff tests stay 32-bit: they load the original exe |
| Refactoring by layers | in progress: content enums, a model facade, a frozen-build oracle that compares whole games with the frozen original (`re/notes/oracle-replay.md`) |

How the game is compared with the original, and how to report a difference: [README](../README.md#how-close-it-is-to-the-original).
Each difference found becomes a test and a fix. A fix of a bug the original line shares goes into `main` too.

## Next

1. The rest of HD Mod and SoD_SP, then more Extended Logic features.
2. Recordings of the game's actions instead of clicks (old recordings keep opening); branching a game off at any step of a replay.
3. Comparing whole recorded games of the computer players with the original (`re/notes/paragon-replay.md`).
4. Later: a map editor, more languages.

Details of every subsystem are in [re/notes](../re/notes) and [findings.md](findings.md).
