Heroes of Might and Magic III: The Shadow of Death - our reimplementation, the mod version
https://github.com/h3decompile-code/h3_SOD (branch mod)

This archive holds our own program and the files listed below. It contains no files of the game: you need your own
installed copy of the game.

Requirements
  - Heroes of Might and Magic III: The Shadow of Death 3.2 or Complete, English (for example GOG Complete).
  - 64-bit Windows.

How to use
  1. Unpack everything into the game folder (the folder with HEROES3.EXE and Data\H3bitmap.lod).
  2. Start h3_mod.exe.
  Our program reads the game's files and the original exe's data tables. It does not change or replace any file of
  the game. Its own files go to H3SOD_Data\ in the game folder; saved games go to the game's Games\ folder.
  On the first start HD Mod and SoD_SP are switched on, and so is "Invite a hero in the tavern". Every option can be
  changed in the Mods window; with all mods off the game is the original.

What is in the archive
  h3_mod.exe              the mod version, 64-bit: the original game, with HD Mod and SoD_SP behavior and our own
                          mod (Extended Logic) as options in the Mods window (main menu)
  H3SOD_Data\lang\        the interface texts (English, Russian)
  H3SOD_Data\Replays\     recordings of a game played by our computer player (see below)
  Games\Paragon AI\       saved games of that game, after each of its days 1 to 8 (see below)

The computer player's game on the map Paragon
  Our AI player played the map "{Paragon} Ultimate Edition 3.3". The map is by its author and is not included: put it
  into the game's Maps folder to play the map yourself. The game was played with the HD Mod and SoD_SP options it
  recorded.
  - Watch it: main menu, Load game, tab "Replays". Choose a save: its recording plays from the start up to that save.
    In the viewer, "Play on from here" turns the moment into a normal game, also at the end of the recording. The
    door on the panel leaves a battle to the map; the cross in the corner closes the replay after a question.
  - Go on from a save: main menu, Load game, folder "Paragon AI".
  The recordings and the saves hold the state of the game on that map, as any saved game does.

Recording your own games
  A game is recorded only when you switch recording on for it: system options, "Record the replay (test)", or the
  Extended Logic page, group "Replays" (you are asked to confirm). A new game never records by itself; a loaded save
  goes on recording if it was made in a recording. When you switch it off, you choose to keep the recording or to put
  it into the recycle bin. The file appears when you save, end your turn or the game ends, in H3SOD_Data\Replays\;
  about 0.5 MB for each day of the game. The old RecordGame line of the ini is ignored.

How close it is to the original
  The game's rules are compared with the original program function by function and in whole games, over several
  hundred maps and saves, and HD Mod's and SoD_SP's changes with the real mods. In a game this large a rare
  difference may still turn up: if you see one, please open an issue with the saved game at
  https://github.com/h3decompile-code/h3_SOD/issues and it will be looked at.

Known limits
  - Replays are a test feature. For now a recording holds the players' clicks and keys; later it will hold the
    game's actions. Recordings made now will still open in later versions.
  - Files taken from an installed HD Mod (none of them is in this archive; all but the first are optional):
      an exe the game's tables are read from: GOG Complete's HEROES3.EXE or _HD3_Data\Heroes3.exe (one is needed);
      _HD3_Data\Common (about 19 MB): HD's frames, bars and larger windows' pictures, its cosmetic fixes and Russian
        fonts. Without it the original's windows stand in the middle of a large screen, and the battle's side
        panels (the order of moves, the quick spells) are not shown;
      _HD3_Data\Packs\SoD_SP\SoD_SP.lod: SoD_SP's own pictures. Without it the order of moves has no coloured
        frames, and the turrets', hidden events' and "find" button's pictures are left out;
      _HD3_Data\Templates: HD's templates of random maps.
    The simplest way: install HD Mod with its SoD_SP pack into the game folder, then unpack this archive there.
  - Not there: the tournament parts, simultaneous turns and the other network parts of the mods (the online lobby).
  Planned, without dates: recordings of actions instead of clicks, branching a game off at any step of a replay, the
  rest of HD Mod and SoD_SP, more of our own mod's features, a map editor, more languages.

Removing
  Delete h3_mod.exe, Games\Paragon AI and this README.txt from the game folder, and the H3SOD_Data folder (it also
  holds your settings and recordings: keep it if you want them).

License: MIT for our code (see the repository). Heroes of Might and Magic is a trademark of Ubisoft; this project is
not affiliated with Ubisoft or with the authors of HD Mod and SoD_SP.
