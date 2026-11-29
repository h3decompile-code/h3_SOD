# Playing on our engine

Neither the repository nor the releases contain original game files. You need your own installed copy of the game.
Our programs only read it.

## Requirements

- Heroes of Might and Magic III: The Shadow of Death 3.2 or Complete, **English** (for example GOG Complete). Other
  languages are not supported yet.
- The game folder must hold:
  - `Data\H3bitmap.lod` and the other LOD/SND/VID files;
  - the English exe: `HEROES3.EXE` of GOG Complete, or the one HD Mod regenerates in `_HD3_Data\Heroes3.exe`.

  Our engine reads the original's constant tables from that exe as data. Nothing of the game folder is run, changed
  or replaced.

## From a release

1. Download `h3_SOD-release-N-win32.zip` from the
   [releases page](https://github.com/h3decompile-code/h3_SOD/releases).
2. Unpack it into the game folder.
3. Start one of the two programs:

| Program | Line |
|---|---|
| `h3_original.exe` | the 1:1 reimplementation (branch `main`) |
| `h3_mod.exe` | the mod version (branch `mod`); its interface texts are in `lang\` |

Saves go to the game's `Games\` folder, as the original's do. To remove our files, delete `h3_original.exe`,
`h3_mod.exe`, `lang\` and `README.txt`.

## Build it yourself

1. Build a portable exe with `tools\build_portable.cmd` (see [docs/building.md](../docs/building.md)). The result
   is one file, `build\Portable\src\h3_game.exe`; on the `mod` branch the `lang\` folder next to it is needed too.
2. Copy it into the game folder and start it there.

   Alternatively, start it anywhere:
   `h3_game.exe --game <game folder> --exe <game folder>\HEROES3.EXE`.

Command-line options are listed in [re/notes/app.md](../re/notes/app.md).
