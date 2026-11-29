# The frozen-build oracle and the replay recorder (2026-11-27)

Implementation of `docs/oracle-replay-design.md` (plan section 5, items 2 and 3) on the mod version. Both tools check
**whole games** of the refactored engine: the image harness (`tests/difftest`) stays the oracle per function; these
two catch what a refactoring changes in a game as a whole (the economy, the turn order, the AI, the visible battles)
without any image.

## How they work

Both drive h3_game's `App` itself, headless (`Platform::headless` with a feeder, as the E2E menu stand's "ours" side):
the same oldmain, menus, lobby, newMap, adventure loop, AI turns, battles and windows the game runs, no window, no
sound, a fixed registry (the first-run defaults, then `First Time` 0 and `Show Intro` 0) and a fixed `time()`.

- **The driver** (`tests/oracle/driver.{h,cpp}`) runs one engine on its own fiber. At every pump of the game's loops
  it ticks a deterministic clock (1 ms per non-idle pump, 1 ms per 20000 reads, +500 ms per input step: the E2E
  stand's model), takes the checkpoints and, when the game waits in an idle loop with its input queue drained, gives
  it the next input step: the script's, then the end-turn **policy**'s (End Turn on the adventure screen, Enter on a
  window over it (every third try a click on the level-up window's left skill, which Enter does not close), Escape in
  a town; in a visible battle A (auto combat) until the battle's auto flag is on, then no input ("idle" steps: any
  key would stop the auto combat; each such wait lets the clock run 1 ms) until a window opens over the battle (the
  results: Enter); it quits past the day limit, when the game is over (no adventure screen, battle or town, one
  window, Enter does not leave it) or when the probe stops changing for 40 inputs).
- **Checkpoints**: `turn d=D p=P` at the first pump of player P's turn on day D (D = (month-1)*28 + (week-1)*7 +
  day), hashing the classic save of the state (`play::SaveFromState` into memory, the bytes the format leaves
  undefined zeroed) plus the session fields the save does not hold (current player, the end of the game); `battle n=N
  r=R` at each round of a visible battle (`App::battle`), hashing the stacks in the exe's 0x548-byte layout (DEF /
  sound handles, the animation time and the AI's target pointer zeroed), the turn's control fields and the
  obstacles. The hash is FNV-1a 64. Computer turns do not pump on every step, so the checkpoint of a computer's turn
  is taken at its first pump (often the hand-over); this is deterministic, so it compares.
- **The adapter** (`tests/oracle/oracle_engine.cpp` over `oracle_api.h`, plain types only) is one source compiled
  twice: against the current tree, and against the frozen tree with `ORACLE_FROZEN`.

### The frozen build (h3_oracle)

- `tools/scripts/oracle_sources.py` exports `src/` of the pinned commit (`H3_FREEZE_REF`, default
  the tag `original-freeze-1`; until the tag was made, 2026-11-30, the commit `235d8781caa3` was pinned, never the
  moving branch) with `git archive` into `build/<cfg>/oracle-src/<commit>/` at configure time (again
  only when the commit changes) and writes `sources.cmake` from the frozen tree's **own** `src/CMakeLists.txt`
  (its `add_library` / `target_sources` blocks of h3core and h3app).
- The frozen h3core / h3app build as `h3freeze_core` / `h3freeze_app` with **`/Dh3=h3frz /Dapp=appfrz`**: every
  declaration and mangled name moves to `h3frz::` / `appfrz::`, include paths (string literals) are untouched; each
  engine has its own globals. C++17 (the freeze predates phase 1's C++20), `/W1` (its warnings are not ours to fix).
- **Why one process with renamed namespaces, not a second process**: the frozen h3_game cannot be given hash hooks
  without editing the frozen tree, while in-process the adapter reads `App::state` / `App::battle` of both engines
  directly; the lockstep also stops at the first differing checkpoint with both states at hand. The renaming worked
  without any change to either tree.
- `tools/scripts/oracle_symbols.py` (ctest `oracle_symbols`): dumpbin over both sides' libraries; fails when a symbol
  outside `h3frz` / `appfrz` that is not the standard library's or the CRT's is defined by both (a COMDAT duplicate of
  a static library would be silently bound to one engine for both).
- `H3_ORACLE` (CMake option, default ON) builds it; the frozen libraries compile once (the exported tree never
  changes), so a refactoring build only relinks h3_oracle. `-DH3_ORACLE=OFF` leaves it out.

### Differences from the design (`docs/oracle-replay-design.md`)

- The driver is h3_game's App (headless), not the headless loop of `h3/play/headless.h`: the App already loads the
  data, runs the lobby, newMap, the AI, battles and windows, so whole games run without new adapters over the loop.
  The adapter interface is therefore App-level (probe, feed, save bytes, battle bytes), not `RunDay` / `Apply`.
- The states are compared by hash at each checkpoint (lockstep on fibers), the bytes kept only for the dump; no
  `ExtraState` beyond the session tail (current player, end of the game).
- The tag `original-freeze-1` is pinned (a commit before the tag existed); moving `H3_FREEZE_REF` is the same act.
- Recording: `h3_replay record` over a source script (scripted steps + the end-turn policy); `h3_game --record` with
  the control API's commands is not done.

## Usage

```
build\Release\tests\oracle\h3_replay.exe record re\replays\sources\good_to_go_14d.txt re\replays\good_to_go_14d.h3replay
build\Release\tests\oracle\h3_replay.exe check re\replays
build\Release\tests\oracle\h3_oracle.exe --self-test --days 3
build\Release\tests\oracle\h3_oracle.exe --no-maps --replays re\replays
build\Release\tests\oracle\h3_oracle.exe --days 8                      (the sampled maps: every 8th of Maps\**\*.h3m)
build\Release\tests\oracle\h3_oracle.exe --map "Good to Go.h3m" --days 28
```

Environment: `H3_ORIGINAL_DIR` (the game), `H3_GOG_EXE` (the tables' exe; a worktree has neither: point them to the
main checkout's `Original` and `Reference\GOG_Complete\Heroes3_GOG_Complete.exe`), `H3_FULL=1` (every map),
`H3_REPLAY_MINUTES` (h3_replay's per-file time-out). Every case runs in its own child process (one game per process:
an engine's globals are its game's) at Idle priority, killed by its own handle on a time-out. Exit codes 0 / 1 / 77.

ctest: `replays` (h3_replay check re/replays), `oracle_self_test`, `oracle_replays` (the fixtures on both engines),
`oracle_symbols`.

### The replay file

`*.h3replay` (format in `tests/oracle/common.h`): `map <name> sha256=`, `exe sha256=`, then `in <step>` and `hash
<label> <hex>` lines in the order they happened, `end <why>`. Maps are found by name under the game's Maps (any
subfolder) and must match the recorded SHA-256 (else SKIP); no game file is committed. Source scripts
(`re/replays/sources/*.txt`) use `newgame` and `auto days=N`; `record` writes the policy's inputs as explicit `in`
lines (its waits in a battle as `in idle N`: no input at N waits in a row), so a check replays inputs, never the
policy.

Re-recording is a deliberate act: only when a behaviour change is intended (a fix ported from the frozen branch,
which also moves `H3_FREEZE_REF`), with the reason in the commit.

## In a refactoring block

- Before committing a step: `ctest -R "replays|oracle"` (or the commands above), next to the sampled diff suite.
- Per finished module: `h3_oracle --days 8` over the sampled maps (or `H3_FULL=1`).
- A failure names the first differing checkpoint; `h3_oracle` writes `frozen.bin` / `current.bin` (the save bytes +
  the session tail) in its temp folder: the first differing offset is printed; decode it with the save layout
  (`whole_compare`'s categories) or compare the two with a hex diff.

## Run times and limits

Measured 2026-11-27 (Release, Idle priority, next to other sessions' work):

| What | Time |
|---|---|
| First build of the frozen engine (h3freeze_core / h3freeze_app, ~280 files, `-j 4`) | part of a full build (~1 h total with the two diff stands); afterwards only a relink of h3_oracle |
| `h3_replay record` / `check` of a fixture | 2-9 s each (good_to_go_14d: 14 days, 57 checkpoints, 4 battle rounds, 8 s) |
| ctest `replays` (the 4 fixtures) | ~25 s alone; 6 min next to the sampled diff suite (Idle priority both) |
| ctest `oracle_self_test` | ~2 s |
| ctest `oracle_replays` (4 fixtures on both engines) | ~80 s |
| ctest `oracle_maps` (52 sampled maps, 8 days each) | ~8 min alone, ~9.5 min next to the diff suite; `H3_FULL=1` (412 maps) about an hour |
| ctest `oracle_symbols` | ~11 s |

Verified on this branch: the 52 sampled maps and the 4 fixtures equal on both engines (47 runs to the day limit, 5
"game over" on day 1 or 7: maps whose loss condition the end-turn player meets or whose start the policy does not
pass); the self test caught the injected +1 gold at checkpoint #3; a real code change (`CalculateProduction` giving
one gold more, `src/h3/adv/economy.cpp`, reverted) was caught at "turn d=2 p=0" (the day after: perDay).

Gate run on this branch: full Release build, ctest without the diff suite 10/10 (h3_unit, the three audits,
control_smoke, replays, oracle_symbols, oracle_self_test, oracle_replays, oracle_maps); the sampled diff suite in one
process 528 passed, 2 failed, 6 skipped - the two (Diff_SoundManager, Diff_MouseManager) are the known stand-order bug
of this base (Diff_ObjectVisit's stand patches undone front to back, fixed on master in 23bc2d33) and pass alone.

Limits:

- **What a checkpoint sees**: the classic save of the state (all a save holds) plus the current player and the end of
  the game; in battles the stacks, the turn's control fields and the obstacles. Not: the screen (pixels), sounds, the
  windows' own state, globals outside the save (the AI's caches, the RNG's position is only seen through its
  effects), hidden battles' rounds (the AI's battles and quick combat: only their result in the next turn's save).
  Pixel equality stays the image harness's.
- **Where checkpoints fall**: a computer's turn is hashed at its first pump; on maps where the computers' turns never
  pump (nothing visible), only the human's turns are hashed (A Hard Journey: 9 checkpoints in 8 days). A change in
  a computer's turn still shows in the next human turn's hash.
- **The policy** plays a weak human: End Turn every day, auto combat, the level-up window's left skill, Enter for
  every message box. It exercises the computers, the calendar, the economy, sieges and the end of a game, not the
  human's own actions (moves, visits, town building). Human play is recorded as scripted `in` steps (by hand, from
  `h3_game --script`'s click/key lines without the waits), not yet from the control API (its `--control` commands
  are not recorded: a later step, the design's 2.3 `h3_game --record`).
- **Input timing**: a step is given when the game waits in an idle loop with its queue drained (the E2E menu stand's
  rule); waits in milliseconds are not used, so a replay never depends on the machine's speed. The clock is the
  driver's (deterministic), `time()` is fixed (1700000000: the new game's seed).
- **One game per process** (the engines' globals are their game's): each case is a child process.
- **The shared CRT**: both engines run in one thread on fibers, so anything they take from the CRT's per-thread state
  is shared. The only use found is `std::rand()` in a normal dialog's timeout answer (`App::NormalDialogHandler`,
  choice dialogs with a deadline): not met by the policy; a replay that meets it would still compare, but the oracle's
  two sides would take different values.
- **The game data is not hashed** (the LODs): replays pin the map's and the tables' exe's SHA-256 only.
- **The frozen tree is C++17 and its headers must not use `h3` / `app` as identifiers in a way the renaming breaks**
  (it does not today). `oracle_symbols.py`'s allow list (std, CRT inline functions, WRL, the oracle interface, any
  `??$` template) is a heuristic: a global-namespace template of ours would pass unseen.
