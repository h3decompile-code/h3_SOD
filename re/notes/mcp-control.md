# The control API and h3_mcp (first slice of docs/architecture-plan.md 3.7)

2026-11-27. The mod version's control layer: one versioned command/query API inside h3_game, a
local named pipe that serves it, and `h3_mcp`, a small MCP server over stdio that exposes it to agents. **No game logic
changes**: the layer exists only with `--control`, its queries read the state, and its commands reach the game only
the way a player's own input does.

## Pieces

| File | What |
|---|---|
| `src/app/control/json.{h,cpp}` | a small JSON value: parse (UTF-8, `\u` escapes and surrogates, depth limit 128), build, compact dump |
| `src/app/control/api.{h,cpp}` | the method table (name, kind, description, parameter JSON Schema), `ValidateParams`, `Dispatcher` (request line -> response line), `EventLog` |
| `src/app/control/image_file.{h,cpp}` | RGB565 -> RGB, PNG (stored deflate blocks, CRC-32 / Adler-32) and BMP writers |
| `src/app/control/pipe.{h,cpp}` | `PipeServer` (pipe thread does I/O only, the game thread answers) and `PipeClient` |
| `src/app/control/mcp.{h,cpp}` | the MCP protocol core (initialize, ping, tools/list, tools/call), transport-free |
| `src/app/control/mcp_main.cpp` | `h3_mcp.exe`: stdio <-> the pipe |
| `src/app/control/game_control.{h,cpp}` | `GameControl`: the queries over `App`, the safe commands, the event tracking |
| `tests/unit/test_control.cpp` | h3_unit: JSON, schemas, dispatcher, event log, PNG/BMP, MCP core, pipe on loopback |
| `tests/control_smoke.cpp` | ctest `control_smoke`: h3_game hidden with `--control` on a map, queried, h3_mcp attached, quit |

Libraries: `h3control` (everything portable plus the pipe) is linked by `h3app`, `h3_mcp`, `h3_unit` and the smoke test;
`game_control.cpp` is part of `h3app`. The call-graph audit skips `src/app/control/` (`SKIP_DIRS` in
`tools/scripts/callgraph_audit.py`): it ports nothing, and its common names (Find, Size, Start, ...) crowded the
audit's by-name call resolution (10 false "missing calls" in other modules before the skip).

Hooks added to the app (all inert without `--control`): `Platform::onPump` (called at the end of every `Pump`,
before the quit check), `Platform::QueueInput` / `ScriptPending` (the script's step queue, now also fed at run time),
`App::SetPhase` + `App::onPhase` (adventure.cpp sets the loop's phase only through it; a computer turn that never
pumps would otherwise hide its turn event), `App::controlApi`, `Options::controlPipe`. The dialog events chain the
existing `App::onNormalDialog` / `onExtendedDialog` hooks (a test's hook keeps working).

## Threading and the safe point

The pipe has its own thread, which only reads lines, queues them and writes the answers. The game thread answers in
`GameControl::Service`, called from `Platform::Pump` after the window messages, the script step and the menu commands,
and before the quit check. Every pump is between two messages of the game's loops: no handler of the game is running,
so the state is the state the screen shows. Where the game waits for input (a modal loop's `IdlePoll`),
`waitingForInput` is true; during animations and the computers' turns pumps also happen and queries answer there (the
hero being walked may be between cells). A long stretch without a pump (a computer turn of a big map) delays the
answer: clients time out (`h3_mcp --timeout`, default 30 s; error "did not answer in time"). Re-entry is guarded (a
handler that pumped would not be served again inside itself).

## Wire format

One JSON value per line, UTF-8, JSON-RPC 2.0 shaped:

```
-> {"jsonrpc":"2.0","id":7,"method":"game.hero","params":{"id":27}}
<- {"jsonrpc":"2.0","id":7,"result":{"id":27,"name":"...","owner":0,"position":[17,64,1],...}}
<- {"jsonrpc":"2.0","id":8,"error":{"code":-32602,"message":"missing parameter 'id'"}}
```

Errors: -32700 parse, -32600 invalid request, -32601 no such method, -32602 invalid params (checked against the
method's schema before the handler runs), -32603 internal, -32001 not available now (no game, wrong screen, a window
open, input queued), -32002 busy (client side). The pipe is `\\.\pipe\<NAME>`, one client at a time, remote clients
rejected, default security (the account that started the game and administrators can write).

**Versioning.** `kApiVersion` (now 1) grows only when a method changes incompatibly; new methods and new result fields
keep it (clients ignore what they do not know). `api.version` gives the version and the method names,
`api.describe` every method with its kind, description, parameter schema and whether this server serves it.

Texts (names, map name, dialog texts) come from the game's data in the system's ANSI code page (the Russian LODs:
1251) and are converted to UTF-8.

## Methods (version 1)

Queries (read only):

| Method | Params | Result |
|---|---|---|
| `api.version` | - | `version`, `server`, `methods` |
| `api.describe` | - | `methods[]`: name, kind, description, params (schema), available |
| `game.date` | - | `running`, `day`, `week`, `month`, `dayNumber` |
| `game.players` | - | `currentPlayer`, `players[8]`: player, color, name, human, aiType, alive, resources{wood..gold}, income{...}, tavern[2] (the heroes offered, -1 none), heroes[], currentHero, towns[] |
| `game.heroes` | `player?`, `all?` | `heroes[]`: id, name, owner, position[x,y,z], class, level, experience, movement, maxMovement, spellPoints, army[] (default: heroes owned by a player) |
| `game.hero` | `id` | the summary plus female, picture, sleeping, inBoat, flags, morale/luck bonus, primary{attack..knowledge}, secondary[] (skill, name, level, position in the hero screen), artifacts[] (slot, artifact, name, extra), backpack[], spells[], spellsAvailable[] |
| `game.towns` | `player?` (-1 neutral) | `towns[]`: id, name, type, typeName, owner, position, garrisonHero, visitingHero, builtThisTurn |
| `game.town` | `id` | the summary plus mageGuildLevel, built[] / builtWithIncluded[] / buildable[] (building, name), garrison[], recruits[14] (level, upgraded, creature, name, available), mageGuild[levels][spells] |
| `map.info` | - | name, description, version, size, underground, difficulty, objects, towns |
| `map.cells` | `x`, `y`, `z?`, `w?`, `h?` (<= 16384 cells) | `rows[h][w]`: terrain, terrainName, river, road, objectType, objectSubtype, hero (on a hero cell), flags; `heroes[]` standing in the rectangle |
| `map.objects` | `x?`, `y?`, `z?`, `w?`, `h?`, `type?` | `objects[]`: index, x, y, z (the template's bottom right cell), type, subtype, def, width, height, setup |
| `ui.screen` | - | screen (menu / adventure / town / battle / game), phase, gameRunning, waitingForInput, inputQueued, battlesFought, windows[] (class, x, y, w, h; head first) |
| `ui.screenshot` | `path`, `format?` | writes the presented 800x600 frame (with the pointer) as PNG or BMP; path, format, width, height, bytes |
| `events.poll` | `since?`, `max?` | `events[]` {seq, type, data}, `next` (the next `since`), `dropped` |

Commands (as a player):

| Method | Params | Effect |
|---|---|---|
| `input.click` | `x`, `y`, `button?`, `press?` | a click queued like the script's `click` / `rclick`; `press` down / up: the right button held and let go |
| `input.hold` | `keys` | Shift, Ctrl, Alt and one letter kept down for what comes after; an empty list lets them go |
| `input.move` | `x`, `y` | the mouse moved |
| `input.key` | `key` (scan code or name: letters, digits, enter, esc, space, tab, backspace, arrows, pageup/down, home, end, delete, shift, ctrl, alt, f1..f10) | a key pressed and released |
| `input.wait` | `ms` | a pause in the queue |
| `input.menu` | `id` | a menu bar command (WM_COMMAND) |
| `game.end_turn` | - | the adventure screen's End Turn key (E); only on a local human's turn, the adventure window alone, waiting for input, nothing queued. A "heroes can still move" box may follow: answer with `input.key enter` |
| `app.quit` | - | closes h3_game at once, as the script's `quit` (the answer is written before the pipe closes) |

Input steps share the script's queue (`Platform::RunScript`): each waits until the game took the earlier input.

Events (`events.poll`; the last 1000 kept): `game_started` / `game_ended` (date), `day_started` (date),
`phase_changed` {from, to}, `turn_started` {player, kind human / computer / remote, date}, `battle_started` /
`battle_ended` {winner, battlesFought} (battles on the screen), `screen_changed` {from, to}, `window_opened`
{class, x, y, w, h} / `window_closed` {class}, `dialog_opened` {kind normal / extended, text, type or rewards}. Phase
and turn events are recorded when the loop sets the phase; the others at the pumps.

Notes on the data: the selected hero of a human's turn is lifted off its cell (advManager's mobilizeCurrHero, as in
the original), so `map.cells` lists the heroes of the rectangle separately. Values are the raw stored ones
(out-of-range values of hacked maps are reported as they are; names only where the id is in its table). The API sees
the whole state (no fog of war): it is a debugging and testing interface.

### The AI player's methods

`play_look.cpp` reads, `play_control.cpp` orders; the driver is `tools/play/h3play.py`, the manual
[docs/skills/heroes3-play](../../docs/skills/heroes3-play/SKILL.md). Every order goes through the game's own input and
is an action: it answers `{action}`, `play.result` tells `running`, `done`, `no_effect`, `failed` (with the reason) or
`timeout`, with what changed for the player meanwhile. Nothing here shows a future roll.

| Method | Params |
|---|---|
| `look.state`, `look.battle`, `look.texts` | - |
| `look.window` | `all?` |
| `look.battle_orders` | `stack?` (a letter of `look.battle`, the enemy's too) |
| `look.objects` | `x? y? z? w? h? type? maxCost? max?` |
| `look.path` | `x y z` |
| `play.result` | `action` |
| `play.select` | `hero` |
| `play.go` | `x y z hero?` |
| `play.click` | `widget` or `x y`, `right?` |
| `play.answer` | `yes` |
| `play.key` | `key` |
| `play.end_turn` | - |
| `play.battle` | `order`, `hex? from? spell? hex2? rounds?` |

## How to use

Start the game with the pipe:

```
h3_game.exe --control h3_control
h3_game.exe --hidden --nosound --control h3_control --map "A Hard Journey.h3m" --script start.txt
```

Any language can talk to the pipe; Python:

```python
f = open(r"\\.\pipe\h3_control", "r+b", buffering=0)
f.write(b'{"id":1,"method":"game.date"}\n'); print(f.readline())
```

### Registering h3_mcp with Claude Code

`h3_mcp.exe` is built next to h3_game (`build\Release\src\h3_mcp.exe`). It connects to the game on the first tool
call (and again after the game restarts), so it can be registered once and the game started later.

```
claude mcp add h3-game -- "<workdir>\build\Release\src\h3_mcp.exe" --pipe h3_control
```

(`--scope project` writes it to the repository's `.mcp.json`, `--scope user` for every project.) The same by hand in
`.mcp.json`:

```json
{"mcpServers": {"h3-game": {"command": "<workdir>\\build\\Release\\src\\h3_mcp.exe",
                             "args": ["--pipe", "h3_control"]}}}
```

The tools are named `h3_<method with _>` (`h3_game_hero`, `h3_map_cells`, `h3_ui_screenshot`, `h3_input_click`,
...); queries carry `readOnlyHint`. A result is the game's JSON as text plus `structuredContent`; a refused call is a
tool error with the game's message. `h3_mcp --timeout MS` bounds one call; `H3_CONTROL_PIPE` sets the default pipe.

## The command design (not implemented in this slice)

Principles: a command runs on the game thread at a safe point (a pump where `waitingForInput` is true, and for map
commands the adventure screen of a local human's turn with no window over it), and **through the same rule functions
the UI uses**, never by writing fields, so the invariants the UI keeps (the cell's object, the player's hero list,
the visibility, the event records for replays, the hero's mobility) hold. Every state-changing command marks the game
as cheated exactly as the original's cheats do (the save's cheater flag), records what it did as an event
(`command_applied`), and refuses in network games. Randomness a command needs comes from its own RNG stream
(architecture-plan 3.1) so the original's rolls stay where they would be; a command that must roll as the game would
(starting a battle) says so.

| Command | Through | Notes |
|---|---|---|
| `game.save {name}` | the adventure screen's save path: `App::SaveGame` / `WriteSavedGame` with the advSave hooks (demobilize, buttons, redraw) | only on the adventure screen, no window open; the file in the per-user folder's Games |
| `game.load {name}` | oldmain's LOAD_GAME command (the game command the adventure screen leaves with), then `App::LoadGame` | from the adventure screen or the main menu; refused while a battle runs |
| `hero.move {id, x, y, z}` | the pathfinder and the walk of the human's move (`adv` move with the visits) | a path the hero could walk this turn; the visits happen as by mouse |
| `hero.teleport {id, x, y, z}` | the town portal / dimension door placement (hero::placeInMap's obscure / restore of the cells, the view centred: `App::testTeleport` exists for the script runs) | a free, passable cell; no visit |
| `hero.give_army {id, creature, count, slot?}` | `army` add/merge of the hero's army (the same as the cheat menu's creature commands, `HandleAppSpecificMenuCommands` 0xa028..) | a full army refused |
| `player.give_resources {player, resources}` | the player's resources as the resources cheat (`kMenuResources`) | |
| `hero.give_artifact {id, artifact, extra?}` | `hero::giveArtifact` (equip or backpack, spells of the book updated) | the cheat menu's artifact range uses the same |
| `hero.give_spell {id, spell}` / `hero.set_skill {id, skill, level}` | the spell cheat arm / `hero::giveSS` | levels as stored (out-of-range values allowed, as hacked maps carry them) |
| `hero.set_value {id, field, value}` | a named field of the typed facade (phase 4 of the plan), never a raw offset | for testing out-of-range behaviour |
| `battle.start {attacker, defender}` | `doCombat` of the adventure visit (the monster / hero visit's combat path) | visible when a local human takes part |
| `town.build {id, building}` | the town screen's build (`BuyBuild` path: requirements, cost, builtThisTurn) | |
| `ui.wait {condition, timeout}` | polling in h3_mcp | e.g. until `waitingForInput` and a phase |

Later: `game.replay_hash` (a state hash per day for the replay checks of plan section 5), push events (a subscription
on the pipe instead of polling), a fog-of-war view ("as player p"), the battle state (stacks, positions, the active
stack), a second pipe instance for several clients, and the same API for `--script` and the test harness (the plan's
"one API for every transport").

## Tests

- h3_unit `Control_*` (9 tests): JSON round trip and errors, the method table (unique names and tool names, every
  schema parses, required keys exist), the schema check, the dispatcher (results, errors, built-ins), the event log
  (sequence numbers, capacity, dropped), PNG/BMP bytes (IHDR, CRC, stored block layout), the MCP core with a fake
  backend, the pipe on loopback (two servers on one name refused, a 200 KB request, reconnect, the timeout without a
  game thread).
- ctest `control_smoke` (`h3_control_smoke <h3_game> <h3_mcp>`, skipped without the game data): h3_game hidden with
  `--control` on "A Hard Journey.h3m" (New Game through the menus by `--script`), the map's start box answered with
  `input.key enter`, then every query checked on day 1 (players, heroes, a hero in its rectangle, cells, objects, a
  town, a PNG screenshot, the events), the refusals (no underground level, hero 9999, a second End Turn), End Turn
  through day 2 with the computers' turn events, then h3_mcp attached over stdio (initialize, tools/list, h3_game_date,
  h3_app_quit) and the game's exit. About 8 s.
