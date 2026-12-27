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

| Release | Archive | What is in it |
|---|---|---|
| 1 | `h3_SOD-release-1-win32.zip` | `h3_original.exe` (branch `main`) and `h3_mod.exe` (branch `mod`, 32-bit) with `lang\` |
| 2 and later | `h3_SOD-release-N-win64.zip` | `h3_mod.exe` (branch `mod`, 64-bit) with `H3SOD_Data\lang\`, and the files its README lists |

1. Download the archive from the [releases page](https://github.com/h3decompile-code/h3_SOD/releases).
2. Unpack it into the game folder.
3. Start the program. The archive's README says what else it holds and how to remove it.

Saved games go to the game's `games\` folder, as the original's do. The mod version keeps its own files (settings,
recordings, mods) in `H3SOD_Data\` of the game folder.

## Build it yourself

1. Build a portable exe with `tools\build_portable.cmd` (see [docs/building.md](../docs/building.md)). The result
   is `build\Portable\src\h3_game.exe`; on the `mod` branch copy the `H3SOD_Data\lang\` folder next to it too.
   The 64-bit release of the mod version is built by `scripts\make_release.ps1`.
2. Copy it into the game folder and start it there.

   Alternatively, start it anywhere:
   `h3_game.exe --game <game folder> --exe <game folder>\HEROES3.EXE`.

Command-line options are listed in [re/notes/app.md](../re/notes/app.md).
