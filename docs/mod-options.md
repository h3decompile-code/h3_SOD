# Options and mods of the mod version

The mod version (`h3_mod.exe`, branch `mod`) can behave like the original game, like HD Mod, like SoD_SP, or like a
mix of them. Every difference from the original is an option. With all options off, the game behaves exactly like the
original (branch `main`).

## The Mods window

The window opens from the main menu and from the system options window. It lists:
- three built-in mods: HD Mod, SoD_SP and Extended Logic;
- the third-party mod packages found in `H3SOD_Data\Mods` of the game folder (`--mods FOLDER` overrides it).

Each mod has a switch, a reset and its options, grouped in pages. The choices are kept in `H3SOD_Data\h3_mod.ini`.
On the first start (no `h3_mod.ini` yet) HD Mod and SoD_SP are switched on with their own defaults, and so is HD's
"Invite a hero in the tavern". A run with `--hidden` or `--script` begins as the original unless `--first-start` is given.
A saved game and a recording keep the options they were made with. A network game asks every player for the options
that change the rules.

## HD Mod and SoD_SP

These are not the mods themselves. No code or file of HD Mod or SoD_SP is used or needed: their behavior is
reimplemented in our code from the analysis of their patches (`re/patchmap/`, `re/notes/hd_mod.md`). The settings of
an installed HD Mod (`sod.ini`, `SoD_SP.ini`) are not read.

- **HD Mod**: high resolutions and the 32-bit picture, the larger windows and their layout, HD's interface additions
  (the adventure map, towns, battles, the hero screen, the load window with folders, ...), its fixes of the original.
- **SoD_SP**: the single-player fix pack: each of its options is a switch of ours, with the same default as SoD_SP's
  and the name it has in SoD_SP's own F12 menu.

Each reimplemented option is compared with the real mod running on the test stand (`tests/difftest/hd_*`) in both
states. Off means the original, on means as the mod.

**Not reimplemented, on purpose:**
- HD Mod's "Balance and gameplay" pack;
- the HeroesWorld online lobby (wzx_HW);
- HD.TE's tournament parts;
- simultaneous turns and the other network parts of the mods.

HD Mod's own pictures and fonts, and SoD_SP's pictures, are drawn from an installed HD Mod's files; without them the
game has the mods' behavior without those pictures. Which files and what each one adds:
[README, Known limits](../README.md#known-limits).

**Not done yet:** some rows of the patch maps are still open: `re/patchmap/hd_test_ledger.csv` lists each injection
and its state.

## Extended Logic (our own mod)

This mod holds features that neither HD Mod nor SoD_SP has. It is on by default, and each of its features has its own
option. With the mod or a feature off, the game behaves as before: the original, or HD Mod / SoD_SP when those are on.

| Option | What it does |
|---|---|
| Exchange of heroes in a town | With a hero in the garrison and another at the gates, the key E or a button between the two portraits opens the window of their meeting |

New features are added as rows of one table (`src/h3/mod/our_mod.cpp`). A feature that changes the rules marks saved
games and is required from every player of a network game. A convenience feature does neither.

## Third-party mods

A mod package is a folder in `H3SOD_Data\Mods` with:
- `mod.json`: the manifest, its options and texts;
- optionally `settings.json`;
- optionally `lang\<language>.json`.

Examples: [docs/mod-settings/examples](mod-settings/examples).
