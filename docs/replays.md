# Recordings and the replay viewer

The mod version (`h3_mod.exe`) can record a game you play and play it back later in the game's own window.

**A test feature.** A game is recorded only when you switch recording on for it. For now a recording holds the players' clicks and keys; later it
will hold the game's actions. Recordings made now will still open in later versions.

## Recording

Recording is chosen **for each game**; there is no option that records every game.
- **A new game** (and a scenario begun anew) is never recorded by itself.
- **Switch it on by hand**: system options, "Record the replay (test)", or the Extended Logic page, group "Replays"
  (dimmed in the main menu: it belongs to the game being played). The game asks you to confirm; the recording starts
  at that moment, and what was played before is not in it.
- **Switch it off**: you choose "Stop and keep the recording" or "Stop and delete the recording"; deleting puts the
  whole recording into the recycle bin. The saved games stay either way. Switched on again with nothing done since,
  it goes on in the same file.
- **A loaded save** follows its game: a save made in a recording goes on in it; any other save is not recorded.
- **A replay played on** ("Play on from here") is recorded.
- The file appears when you save, end your turn or the game ends; if you leave before that, nothing of the recording
  stays. It takes about 0.5 MB for each day of the game.
- The `RecordGame` line of earlier versions' ini is ignored.

Each game goes into one file:

```
<game folder>\H3SOD_Data\Replays\<date>_<time>_<map>.h3r
```

The file records:
- the starting state of the game;
- every input of the players: clicks, keys, the choices in windows;
- the options of the mods in force, also when they change during the game;
- snapshots of the state at intervals, so a recording can be rewound quickly.

A recording does not contain the map file. It contains the state of the game made from the map, as a saved game does.
The format is described in [re/notes/replay-format.md](../re/notes/replay-format.md).

## Watching

Main menu, "Load game", tab "Replays". It lists the saves that have a recording. Choose one, and its recording plays
from the start up to that save. From the command line, run `h3_mod.exe --replay <file or folder>`.

The viewer runs as a separate process with its own work folder, so your settings and saves are not touched.
- **The panel at the top left**: the day, the timeline and the play buttons.
- **The list at the right**: one row per step: a walk, a visit, a battle, a turn of another player.
- **On pause** you can look around the map, open your heroes and towns, and read right-click hints, without changing
  anything. The viewer answers at once: the picture changes once, when the new place is whole, with no black or
  half-drawn screen between.
- **The list folds** and unfolds in one change of the picture.

Keys:

| Key | Action |
|---|---|
| Space | play or pause |
| Left, Right | one row back or forward, over the borders of days too |
| R, B, T, D | the next round, battle, turn or day |
| `+`, `-` | faster, slower |
| M | the whole map |
| U | the other level |
| C | a comment on this step |
| Esc | close |

A battle's row enters the battle at its first order, also when the list has no rows for its rounds. The door on the
panel leaves the battle to the map; the cross in the corner closes the replay after the question "Close the replay?".

**Play on from here** turns the window into a normal game at that moment, on the map or in a battle, at your full
window size at once, also at the end of the recording and in a computer's turn; only where the recorded game was over
there is nothing to go on with. It is saved as "replay N" among the viewer's own games; from a battle, nothing is
saved before the map.

The viewer is described in detail in [re/notes/replay-viewer.md](../re/notes/replay-viewer.md).
