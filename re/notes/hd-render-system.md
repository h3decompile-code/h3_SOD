# HD Mod: the render, system and localization injections (research block R-GFX)

Scope: the injections `injection_map.csv` classes as `render` (1315), `system` (167) and `localization` (179) in
HD.SoD, HD.True32, HD.Pack.SuperRus, H3.LodTable, HD.MCR, HD.scx2, HD and the small modules, plus HD.Af (6) and the 57
menu places HD's own patcher instance writes from a compatibility folder's Pack.ini. The per-row table is
[`re/patchmap/hd_render_features.csv`](../patchmap/hd_render_features.csv) (1723 rows; made by
`tools/scripts/hd_render_features.py`): injection -> feature -> option -> `logic_relevant` -> plan block -> our target,
with the hook handler and, for byte patches, the old and new bytes. Plan: `docs/hd-options-plan.md` groups C and D.

## 0. Verdict per module (what it is, is it needed)

Verdicts: **feature** = we offer it as an option (our own code, behaviour as HD's); **ours** = our renderer / Russian
build / VFS replaces it, nothing of HD's code is ported; **not needed** = no user-visible effect in our build;
**logic** = touches game state, data or the RNG, so it is ported or reproduced exactly and diff-tested.

| Module | Inj. | What the player sees | Gate | Verdict | Why |
|---|---|---|---|---|---|
| HD.True32 (HD_TC2.dll) | 176 | 32-bit colour: smoother gradients, the 32-bit pictures of packs | `<Graphics.Mode>` 4/5 | **ours** (C0) | a 32-bit copy of the whole 16-bit pipeline; our surface (S32) gives the same. One check kept: drawBolt keeps the original's RNG draws (verified) |
| HD.MCR (HD_MCR.dll) | 16 | scaled window / full screen, 12 scaling filters (Ctrl+numpad), window toggle | `<Graphics.Mode>` 5 | **ours** (C0 output backend) | presentation only; the features (window mode, filter, mouse mapping) become our output options |
| HD.scx2 (HD_SCX2.dll) | 8 | hardware (system) cursors, no cursor lag | `Graphics.SystemCursors` | **feature** (C5, our code) | presentation only |
| HD.Pack.SuperRus (SUPER_RUS.DLL) | 179 (+ 57 of HD's own, §2.10) | Russian texts fit: wider fields, moved controls, Russian fonts, campaigns from the pack folder | MegaPack_Rus pack + ENG exe (`HD.ExeVersion = 1`) | **ours** (D3: our Russian build) | the RUS exe already has this layout; we add Russian ourselves. The campaign-from-pack rule goes to the VFS (D1) |
| H3.LodTable | 102 | packs with `.lod` / `.pac` archives work; more than 8 archives | any `<Packs>` | **feature + logic** (D1, our VFS) | capability: the LOD slot table (8 slots) and the per-type search lists (2-3 entries) become ~1000-entry lists; every active pack's `*.lod` / `*.pac` (same LOD format) is opened at start-up and searched before the game's archives, packs in `<Packs>` order. Logic: a pack archive can replace data tables |
| HD.SoD: high resolution (HiRezCore, Rez.X/Y) | 1022 | the game at any resolution, a larger adventure map view, centred windows | `UI.HiRezCore`, `Graphics.Resolution` | **feature** (C1-C4, our layouts) | layout constants (W, H, centring, the view grown by whole tiles); our layout data does it. Open check: no logic reads the view size |
| HD.SoD: resources / VFS | 12 | pack files replace the game's (images, DEFs, texts, the RMG template file); a missing DEF does not crash | always; `HD.Fix.LodNotFoundExeptionOff` | **feature + logic** (D1, our VFS) | a pack can change data tables and `rmg.txt` (`HD.File.RMG`) |
| HD.SoD: TextFilesBugs | 2 | broken translated text tables do not break the game | `HD.Fix.Crit.TextFilesBugs` | **logic** (D1) | changes parsed CRTRAITS / HCTRAITS / GENRLTXT values on localized tables |
| HD.SoD: sound | 20 | no pauses on combat sounds, 44 kHz music, newer Miles | `AsyncSounds`, `MusicPatch`, `NewSoundLibs` | **feature** (D2) / newer libs **not needed** | timing only; the logic's sound calls stay |
| HD.SoD: fonts / widgets | 9 | Cyrillic kerning, highlighted text, slider wheel, restart check | `Fix.Font.*`, `HD.Misc.Misc` | **feature** (B6) | pixel-checkable at 16 bpp |
| HD.SoD: sprites, transitions, drawing tweaks | 27 | no crash on a bad DEF frame, dark transitions | `HD.Misc.Misc`, `UI.DarkTransitions` | **feature** (C5) | presentation |
| HD.SoD: system (registry -> ini, ddraw lock, start-up) | 11 | settings in the ini | always | **not needed** | ours keeps settings in its own ini; no ddraw threads |
| HD.SoD: obscureCell guard | 2 | no crash on a hacked map's object outside the map | always | **logic** (A, out-of-range) | the original's out-of-bounds write is reproduced in the original mode |
| HD (_HD3_.dll) own rows | 28 | - | always | **not needed** | start-up, IAT binding |
| HD.Af | 6 | network / replay hooks, one layout row | `<HD+>` | **E1** (1 row C1) | network |
| HD+ system rows | 18 | HD+ palette, Common DEFs, network sockets, in-memory saves; **Naga Bank gives gems** | `<HD+>` | naga fix **logic** (A / H3); palette C5; rest E1 | the naga fix changes a reward |
| H3.CombatAnimation | 1 | livelier creature idle animation in battle | the SoD_SP pack | **logic** (B1) | extra game-RNG draws every 94 ms in a visible battle |

## 1. Method

- The HD stand (`h3_hdstand.exe`) on a scratch copy of `Reference/HD_Stand/game` (the reference install:
  `<Graphics.Mode> = 5`, `<UI.HiRezCore> = 1`, `<HD+> = 1`, 1707x1067, packs ExchangeHeroesCastle, MegaPack_Rus 1.2,
  SoD_SP), run at Idle priority with `H3_HD_HOOKS` (the patch objects and the bridge code) and `H3_HD_JUMPS=1`.
- `hd_hook_handlers.py` names the handler of every hook object (1335, all resolved). A patch object keeps the original
  bytes at +0x08 and the written bytes at +0x0c (size: low word of +0x18): 2569 objects, so every byte patch in the CSV
  has `old_bytes` / `new_bytes`.
- The handlers were decompiled on copies of the HD DLL Ghidra project (HD_SOD.dll at 0x01000000, HD_TC2.dll at
  0x02000000, H3.LodTable.dll, SUPER_RUS.DLL, HD_MCR.dll, HD_SCX2.dll, H3.CombatAnimation.dll). The dumps stay outside
  the repository.
- The original side was read in our port (`src/h3/...`) and in homm3-decomp (GOG addresses in this note are translated
  with `gog_map.inc`).

## 2. Feature catalogue

`logic` = whether a diff test (game state, save, map, RNG sequence) can see the feature. "check" = not proven either
way; the reason is given.

### 2.1 HD.True32 (HD_TC2.dll, 176; installed with `<Graphics.Mode>` 4 or 5) - C0, logic: no

| Feature | Rows | What |
|---|---|---|
| t32.bitmap | 18 | HiHooks replace Bitmap16Bit (ctor, Remap, reference, Draw, Grab, FillRect, FrameRect, Darken, Colorize), Bitmap24Bit::Draw, Bitmap816 (importPCX, Draw, SetPalette, ResetPalette) with 32-bit (8888) versions. The surface keeps its 16-bit API; the pitch doubles. |
| t32.sprite | 18 | CSpriteFrame DrawCreatureImpl / DrawAdvObjShadowImpl / DrawTile / DrawTileShadow / DrawSpellEffect, army::drawToBuffer (9 LoHooks at the pixel writes), font::DrawCharacter. |
| t32.palette | 14 | TPalette16 ctors, Cycle, AdjustSaturation, AdjustHSV, Gray; setPlayerPaletteColors; ResourceManager::SetPixelFormat. Each 16-bit palette gets a parallel 32-bit table. |
| t32.view_world | 138 | byte patches in the viewport blitters (vwDrawAdvObj, vwDrawAdvObjShadow, vwDrawRiver, vwDrawRoad, vwDrawShroud, vwDrawUnderlay, vwDrawGround, vwClipScaleToScreenBuffer): word stores -> dword stores, pixel shifts 1 -> 2. |
| t32.output | 8 | DirectDraw bpp 0x10 -> 0x20 (ddRestoreFrontBuffer, getDesktopInfo, ddInitGraphics, ddSetFullScreenStatus); videoDrawRects; IAT slots 0x63a454 / 0x63a458. |
| t32.video | 4 | Bink open / play flags (32-bit blit), videoRealignBuffers. |
| t32.transition | 3 | heroWindowManager fizzleForwardX and fadeToBlack replaced (the original fizzle draws no random numbers: checked). |
| t32.bolt | 1 | drawBolt: the handler sets the 565 masks (0xf800 / 0x7e0 / 0x1f) and calls the original; the bolt's `rng.Range(7, 12)` and resetBoltAngle draws are unchanged. |

### 2.2 HD.MCR (HD_MCR.dll, 16; `<Graphics.Mode> = 5`) - C0, logic: no

Window / full-screen toggle (appCommand 0x9c49), window sizing (AdjustWindowRect, SetWindowPos), mouse coordinates
scaled back to the game's frame in appWndProc (messages 0x200-0x209), Ctrl + numpad +/- cycling 12 scaling filters
(with SetProcessAffinityMask and an info popup through NormalDialog 0x4f6c00, 15000 ms), doQuickView synchronised with
the render threads, ddInitGraphics / ddSetFullScreenStatus / WinMain hooks, IAT +0x58 / +0xbc / +0xc0. The game draws
into its own frame; MCR only presents it.

### 2.3 HD.scx2 (HD_SCX2.dll, 8; `Graphics.SystemCursors`) - C5, logic: no

Each cursor DEF frame becomes a cached HCURSOR (the cache is sized by the artifact count, HotA-aware); the software
cursor is skipped in mouseManager::update / showPointer and in robAppBlit; doQuickView swaps the cursor.

### 2.4 H3.LodTable (102; always, with any `<Packs>`) - D1, logic: yes (data)

- Format: the original LOD table at 0x69d8a8 has 8 slots of 0x190 bytes; each resource category has a lookup list
  `{count, ptr}` (counts 2-3 at start-up). LodTable relocates the slot table to its own larger one and the lists to
  arrays of 4000 bytes (about 1000 entries), patching every reference in ResourceManager Open / Close / Get* / load*.
- A LoHook at oldmain 0x4eea79 walks `<Packs>` in order and opens every `_HD3_Data\Packs\<pack>\*.lod` and `*.pac`
  (the ordinary LOD format) at the head of the sprite and the bitmap lists of every mode (the mixed list stays), so a
  pack's file wins over the game's and a later pack's over an earlier one's.
- Corrected 2026-12-23 (D1 part 2): oldmain runs after earlySetup, which has already read the game's tables
  (`*TRAITS.TXT`, `CrBanks.txt`, ...). A table inside a pack's **archive** therefore changes nothing; a **loose** table in a
  pack's folder does (the fopen hook works from the start): "Balance and gameplay 1.3" has loose ones. An archive counts for
  what is loaded later: pictures, sprites, fonts, palettes, `rmg.txt`. Details: `hd_mod.md` "Block D1 part 2".

### 2.5 HD.SoD resources (VFS, always on) - D1

| Feature | Logic | What |
|---|---|---|
| vfs.redirect | yes | the fopen hook (HD_SOD.dll+0x14420) passes every name through the packs' lookup service; `rmg.txt` -> `HD.File.RMG` (the RMG template file). A pack's loose file replaces the original: RMG templates and data tables. |
| vfs.replace_images | no | GetBitmap816 / GetBitmap16: a loose `.bmp` of the same name in a pack replaces the PCX (24/32-bit images); GetSprite LoHook: loose DEFs from packs. |
| vfs.def_fallback | no | HD.Misc.Misc GetSprite: a missing DEF -> `default.def` with a log line; frame order fixes in spells.def (Sp04VwEr), CPRSMALL.def, FlagPort.def. |
| vfs.lod_not_found | no | HD.Fix.LodNotFoundExeptionOff: the error call in Open is a no-op. |
| vfs.common_defs | no | HD+ GetSprite: DEFs with HD+'s 9-character prefix come from `_HD3_Data\Common`. |
| data.text_fixes | **yes** | HD.Fix.Crit.TextFilesBugs (section 3.2). |
| prefs.defaults | check | HD.Misc.Misc setGameDefaults: the original runs first, then full screen from the ini and fields 0x69883c = 2, 0x6987e8 = 0, 0x69880c..0x698818 = 1, 0x699574 = 0 (display / first-run preferences). Prefs are not game state, but whether one of them is copied into a new game's options is not checked. |

### 2.6 Sound (D2), logic: no

- sound.async (HD.Option.AsyncSounds, 18): waitSample returns 0; the waits and loads of the quicksand / land-mine samples in castSpell and attackWall are NOPed; the battle-start music does not wait. Only the host waits: the logic's calls stay (the sound policy treats waits as host effects).
- sound.music_rate (HD.Option.MusicPatch): the MP3 wave format byte 22050 -> 44100.
- sound.new_libs (HD.Option.NewSoundLibs, owned by HD): a 6-byte NOP in soundManager::open (the Miles version check).
- sound.headers (SoD_SP): GetSoundFile / loadSoundHeaders sort the headers and search them by binary search (speed only).

D2 handlers decompiled (2026-12-20, HD_SOD.dll; ENG addresses; 0x59a890 is launchSample GOG 0x59a590, fastcall
(name in ecx, maxTime in edx, channel on the stack)). Corrected by block HD-D2 from the handlers' asm and the stand's
bytes (`re/notes/hd_mod.md` "Block D2"):
- soundManager::waitSample 0x59a1c0, clearMemSample 0x59a710, waitEndSample 0x59a7c0: hooks to 0x010364f0 =
  `return 0` (RET 8; the original never runs): no wait, and clearMemSample neither stops nor disposes (the waiter
  threads of launchSample do: it is inlined there).
- loadPlaySample 0x59a770 -> 0x010364a0 (the original never runs): a name with `_strnicmp(name, "battle", 6) == 0` and
  the low byte of ENG 0x6987b0 (g_config.m_musicVolume, GOG 0x698760) set: battle music state 0x01116b30 = 1; then
  launchSample(name, **-1**, 3) (`or edx, -1`: 10 s; not edx as left). The caller gets no SAMPLE2 (eax/edx
  launchSample's leftovers): the callers only pass it on to waitEndSample / clearMemSample, which do nothing.
- the castSpell / attackWall call sites: 0x5a067e, 0x5a088c, 0x445eb9 (the GetSample calls) -> 0x010365a0, `return ecx`:
  the "sample" is the name; 0x5a071a, 0x5a0934, 0x445fe8 (the memorySample calls, HiHook stdcall (hook, this, sample))
  -> 0x010365b0: launchSample(sample = the name, -1, 3), returns -1. The NOPs (HD's bytes read on the stand): 0x5a07e1 /
  0x5a0a03, 17 bytes: the placement's waitSample; 0x5a0814 / 0x5a0a37, 45 bytes: the dispose and the TPickANumber
  destructor's free (a leak of the picker's buffer per cast; no state); 0x4461e7, 31 bytes: the hit sample's waitSample,
  the dispose and attackWall's `pop esi` / `pop ebx` (attackWall then returns with edi = its caller's esi and esi / ebx
  its own; the only caller, ENG 0x445be0 / GOG 0x445ec0, pops its own saved registers right after: no effect).
- combatManager::open's call 0x462c65 (startMP3("combat%02d", 0, 1), after the Range(1, 4) draw) -> 0x01036500: the
  original call skipped while the state is 1 (the HiHook's `[vtable + 0x2c]` is patcher_x86's default-function getter,
  not a game call). H3WavFile's vftable +4 (0x6416e4, vEraseFromResourceManager: every release, two links of one
  handler) -> 0x01036540: a "battle*" name (+4) with the state not 0 and the music byte set: the state becomes 2; then
  the original release.
- the state 2 is used by HD.UI.HiRezCore's combatManager::main hook (0x473a00 -> 0x01021590, group C): on its next
  message the state becomes 0 and, with the quick combat option ENG 0x6987cc off, startMP3("combat%02d" with HD's own
  CRT rand 1..4 - not the game's generator, 0, 1). Only the release hook makes 2: launchSample's waiter thread
  (waitEndSampleThread ENG 0x59a9b0) has clearMemSample inlined and calls the resource's vftable +4 itself (0x59aa9d),
  so the hook of clearMemSample does not hold it back: the combat music starts when the opening sample has ended.
  (Until 2026-12-25 this note said the opposite and the battles with HD on had no music.)
- MusicPatch 0x684af8 (18 bytes; 9 differ): the ENG exe's output format 22050 Hz / 16 bits / mono becomes 44100 / 16 /
  stereo, which is the GOG reference's own (0x684aa8) and ours' SoundState default: nothing to port. NewSoundLibs
  0x599b31 (6 bytes NOP, _HD3_.dll's): the Miles version check in soundManager::open (our playback has none).
Logic impact: none of these reads or writes game state; they change which samples play, on which channel and
whether the caller waits - host effects (sound policy: the exe's calls are compared on both sides). Task HD-D2.

### 2.7 Fonts and widgets (B6), logic: no

font.unsigned_widths (HD.Fix.Font.NegativeShift: movsx -> movzx on the width table, needed for chars > 127, i.e.
Cyrillic), font.highlighted (HD.Fix.Font.HighlightedText: `{}` stays on across wrapped lines, block B6), font.color_override
(DrawCharacter takes a colour from DAT_011168a8), font.text_color (H3.TextColor: colour codes in DrawStringExecute /
DrawBoundedString), widget.text_entry (HD.TE), widget.slider_wheel and options.restart_check (HD.Misc.Misc: mouse wheel
on sliders; Restart refused when the map file is gone).

### 2.8 Layout: HD.UI.HiRezCore and HD.Rez.X / Y (C1-C4), logic: no

1022 rows. The byte patches are constants of a few classes (the `detail` column, from old/new bytes at 1707x1067):

| Class | Rows | Rule |
|---|---|---|
| screen width / height | 161 / 154 | 800 -> W, 600 -> H |
| centre x / y | 43 / 32 | + (W - 800) / 2 (also + 15 for the 468 group), + (H - 600) / 2 |
| adventure view in whole tiles | 61 / 51 | + 448 / + 896 x, + 240 / + 480 y; the radar's - 896 / - 480: the view grows by whole 32-px tiles (896 = 28 tiles, 480 = 15) |
| pointers | 23 | to HD_SOD tables (bigger buffers, new layout records) |
| code | 149 | jumps into HD_SOD |
| hooks | 270 | handlers that re-place or clip (e.g. DrawSpellEffect clipped to 800x600) |

HiRezCore's other patches: lostGame Sleep(500) -> 0; doAdvCommand's view-centre offsets +9 -> +23 and +8 -> +15;
viewPuzzle NOPs a call to 0x40f250; the screenScroll margins; videoPlay / videoOpen `xor eax, eax`; the drawBolt LoHooks
(HD_SOD+0x205d0, +0x206b0 x2, +0x20790) and the doBolt / missile / earthquake hooks (section 3.4).

### 2.9 Other always-on HD.SoD render / system hooks (C5, D-not-needed)

adv.draw_flags (drawHeroPart / Shadow and drawCursor set flag 0x40 when 0x4ce5c0 refuses; updateRadar),
sprite.frame_guard (CSprite::Draw* skip a frame outside the DEF; `HD.Fix.DefFrame.Draw.ExceptionHandlerOn`),
transition.dark (fadeScreen: `UI.DarkTransitions`, skipped below 808x608), out.ddraw_lock (a critical section around
ddraw for HD's threads), settings.ini (HD.Sys.WriteToIniInsteadRegistry: 5 IAT hooks on the registry API), app.close
(appWndProc: shutDown plus DestroyWindow), hd.app (start-up).

### 2.10 SuperRus (SUPER_RUS.DLL; MegaPack_Rus active and `HD.ExeVersion = 1`, the ENG exe) - D3, logic: no

236 rows: 179 under its own module, and 57 of HD's own (corrected 2026-12-24: not SUPER_RUS.DLL's; _HD3_.dll 0x10072080
writes them from `_HD3_Data\Compability\<exe>\Pack.ini`, which has menu places only for a Russian exe, `#sod_ru`; the
port and the details are in `hd_mod.md` "Block D3"). What the 236 do:

- layout constants for the Russian texts: TCombatHeroSubWindow (48), TCombatCreatureSubWindow (44), TGameTypeWindow,
  THeroScreenWindow (HD.Misc.Misc writes the same bytes), the progress bar; .rdata coordinate tables 0x63bbf0..,
  0x63e6b0.., 0x63ff38.. (Ghidra misnames them as vftable slots);
- a HiHook at 0x456ba0 that sets the positions of items 100 / 101;
- 12 in oldmain (0x4ef913..0x4efe5a): the loading bar inlined there, moved like the other (corrected 2026-12-24; the
  CSV calls them rus.fonts). The "eng+rus fonts" packs are taken out of HD's list without a patch;
- rus.campaign_files (HiHook 0x4884a5 CampaignHeaderStruct::load): the campaign file is opened from `<cwd>\<pack>`
  first (a VFS rule for campaigns, no format change).

On the RUS exe the module installs nothing: the Russian layout is already in the RUS exe. For us: D3 is the Russian
layout data on top of our ENG reference, keyed by language, not an HD option.

### 2.11 HD (_HD3_.dll) and HD.Af

- HD: the WinMain hook (start-up), the IAT binding patches 0x63a3c4-0x63a43c, data 0x67f554 2 -> 3, the RMG ctor event
  0x536638, the checkAdvCheatCode jump 0x402947 (map: not_needed). Not needed.
- HD.Af (6): TAdventureMapWindow ctor (layout, C1), the adventure and swap network message handlers, combatManager::main,
  game::playRecordedEvents (E1; logic: check - the replay path belongs to A7 / E1).

### 2.12 HD+ system rows (18)

data.crbanks_naga (logic: **yes**, section 3.1), hdplus.palette (game.pal entries, C5), vfs.common_defs (D1),
vfs.memory_gz (TGzFile ctor / dtor: in-memory gz files for the battle saver and the save transfer, E1), hdplus.app
(oldmain 0x4f04bf dispatch on timing points and lobby work; appWndProc +0x56b90 async socket receive: E1),
hdplus.combat_main (combatManager::main, H2). Not decompiled yet: textWidget::main, mouseCoords, updateScreen.

## 3. Logic-relevant findings (move out of C/D)

1. **HD+ CrBanks naga fix (group A, `rules.hdPlus`, H3).** HD+'s GetSpreadsheet handler (HD_SOD.dll+0x96c10) checks
   CrBanks.txt: when the Naga Bank's reward column reads resource 8 ("got sulfur in nagabank" in its log), it swaps
   columns 0x10 / 0x12 so the bank gives gems. The original table gives what the localized table says. A data fix that
   changes a reward: a rule under `rules.hdPlus` (H3), tested with a crafted CrBanks.txt.
2. **HD.Fix.Crit.TextFilesBugs (D1 with logic tests).**
   - GENRLTXT.TXT: a localized line whose `%s` / `%d` pattern differs from the reference line is replaced by the
     reference; fewer lines than the reference stops the game ("RunWithAB" error and shutDown).
   - CRTRAITS.TXT: a "Plural2" column (more than 25 columns, some translations) is moved to the end, so the columns the
     parser reads keep their meaning.
   - HCTRAITS.TXT: a comma in column 1 (the AI aggression factor) becomes a dot, so `atof` reads `0,8` as 0.8, not 0.
     The AI's hero valuation changes on such tables.
   - The reference of GENRLTXT.TXT is `GENRLTXT.RUS`, a file of HD's `Common`, asked through the game's own GetText.
   With the original tables (ours, GOG) nothing changes; with localized tables the rules and the AI read other numbers.
   The test: parse crafted tables with each defect in both states and compare the parsed records with the stand.
3. **Packs and HD.File.RMG are data sources (D1, logic).** The fopen redirect loads a pack's loose files before the
   game's, LodTable its archives (not for the tables read in earlySetup, see 2.4): data tables, `rmg.txt` (as `HD.File.RMG`), campaign files. The game rules therefore depend on the active
   pack set. Requirements: the VFS resolves the same file as HD for every name; a save or a network game must record
   the pack set (or its data hash) because a pack can change the rules; the diff tests run with a pinned pack set.
4. **H3.CombatAnimation draws the game RNG (B1, logic).** Installed by the SoD_SP pack (not by a setting): a
   cycleCombatScreen HiHook (H3.CombatAnimation.dll+0x1000) advances every stack's idle animation every 94 ms with a
   MultiplayerRandom draw (ENG 0x50b3c0, GOG 0x50b1d0; in single player this is the game `rand`), then calls the
   original, which draws its own. A LoHook at 0x4631e6 (combat open) clears its state. So a visible battle consumes
   more of the shared random sequence than in the original, and later rolls (damage, morale, luck, AI) differ.
   `TurboAnimation` / the pack belongs in B1 with an RNG check, and our renderer's frame pacing must not change the
   number of these draws (section 5).
5. **The obscureCell / restoreCell guard (A, out-of-range).** Two always-on hooks skip a moving object's cell write
   outside the map (logged "MovableObject_PlaceToMap"). In range nothing changes; out of range the original writes out
   of bounds. Per the out-of-range rule the original's write is reproduced in the original mode, and the guard is an
   always-on HD fix.
6. **SoD_SP's handleAppSpecificMenuCommands** refuses menu commands by a map maker's feature (A2: map-defined, logic of
   the session).

Checked and not logic-relevant: fizzleForwardX draws no random numbers; True32's drawBolt keeps the RNG calls; the
sound waits are host effects; the MCR / scx2 / HiRezCore layout hooks change no game state, with one exception found by
R-LEFT: HiRezCore's two bytes in matchPuzzle (0x52d882 / 0x52d89f) move the AI's grail guess (plan risk 15).

## 4. The UI-animation RNG coupling (our original code)

The original itself draws the game RNG from drawing code. These draws are game state, and the hybrid renderer must keep
their count and order exactly:

| Where (our code) | Draw |
|---|---|
| `ui/combat/combat_screen.cpp` CycleCombatScreen / SafeRandom (MultiplayerRandom) | idle animation delays per stack |
| `ui/combat/combat_bolts.cpp` drawBolt: `rng.Range(7, 12)`; resetBoltAngle | lightning segment lengths and distortion (x clamped to 0..799, y to 0..555) |
| `adv/env_sounds.cpp` FizzleCenterSound | only when `completeDrawEnabled` |
| `ui/widgets.cpp` IconWidget::NextRandomFrame | town, recruit and view-army animated icons |
| puzzle map | the reveal order |

Consequence: a renderer that skips or adds frames (vsync, smooth movement, a higher refresh) changes the random
sequence. Animation ticks must stay on the original's timer (logical frames), and the output may interpolate or repeat
frames but never run an extra logical tick. The drawBolt clamp uses the 800x600 field; HiRezCore's drawBolt LoHooks sit
at the pixel writes (`66 89 1c 41`), not at the clamp, so the number of `Range` draws looks unchanged (open question 1).

## 5. What the hybrid renderer must offer

Phases from the architecture plan: **S32** (16/32-bit surface), **OUT** (output backends), **LY** (declarative layouts),
**VFS**, **ST** (string tables).

| Need | Feature rows | Our code today | Reuse |
|---|---|---|---|
| A surface type with two pixel formats (565 and 8888) behind Bitmap16Bit's API; each 16-bit operation has a 32-bit twin (draw, grab, fill, frame, darken, colorize, remap) | t32.bitmap | `ui/bitmap16.*` | the ported 16-bit code stays the 800x600 reference path; the 32-bit twin is new code, tested by converting its output to 565 and comparing with the 16-bit path where the inputs are 16-bit |
| Sprite, tile, shadow, spell-effect and font drawing in both formats | t32.sprite, t32.view_world | `ui/sprite.*`, `res/def.cpp`, `res/font.cpp`, `ui/advmap/view_world.cpp` | same: one template over the pixel type |
| Palettes with a parallel 32-bit table, player colours, palette cycling, HSV / saturation / grey adjust | t32.palette, hdplus.palette | `res/` palette code, `ui/sprite.cpp` | the 16-bit math stays; the 32-bit table is derived |
| 24/32-bit images from the VFS (pack `.bmp`) | vfs.replace_images | `res/pcx.cpp` | a new decoder next to PCX |
| An output backend: present the frame (window / full screen, scaling filters, a GPU path), map mouse coordinates back | mcr.*, t32.output | `app/` | the DirectDraw-era calls become one backend interface; ours: software blit + GPU |
| Hardware cursors from DEF frames | cursor.system | `app/` cursor, `ui/` mouse manager | the software cursor stays for 800x600 pixel tests |
| Transitions (fizzle, fade, dark transitions) in both formats | t32.transition, transition.dark, hirez.transition | the window manager's fades | |
| Video into the 32-bit surface | t32.video | `av/` | |
| Resolution-parametrised layout: W, H, centre offsets, the adventure view in whole tiles, larger buffers | hirez.layout, hirez.town_scale | window code in `ui/` | the 800x600 constants become layout data (LY); the classes of section 2.8 give the formulas |
| Logical frame ticks separate from presentation | section 4 | the window manager's timers | |
| A VFS: LOD set > 8 archives, packs in `<Packs>` order, loose files, `HD.File.RMG`, campaign files from the pack directory, `default.def` fallback | vfs.*, rus.campaign_files | `res/loader.cpp`, `res/lodset.cpp` | the LOD reader stays (packs use the same format) |
| Text tables with HD's fixes, language-keyed layout data | data.text_fixes, rus.*, font.* | `res/` text tables, `res/font.cpp` | |

## 6. Test approach

- **Pixel-exact:** 16 bpp at 800x600 (`<Graphics.Mode>` 0-3, `<UI.HiRezCore> = 0`): our frame equals the original's
  (the existing UI tests). The 32-bit path is checked by down-converting to 565 where the source is 16-bit (palettes,
  sprites, fonts): equal pixels. Font fixes and the DEF frame fixes: pixel compare at 16 bpp with the option on.
- **Layout, not pixels, at HD sizes:** the stand with `<UI.HiRezCore> = 1` at 800x600, 1024x768 and 1707x1067; after
  each window's construction compare the widget list (ids, rectangles, hit areas) with ours. The adventure view size in
  tiles and the radar's rectangle are part of it.
- **Behaviour:** MCR (window toggle, mouse mapping: a scripted click at a scaled position hits the same widget), system
  cursors (the cursor id per state), transitions (on / off), sound waits (the exe's sound calls logged on both sides).
- **Logic (diff tests):** data.text_fixes, data.crbanks_naga, the VFS resolution over every name with a pinned pack set,
  the obscureCell guard (crafted out-of-range object), and the RNG count of section 4: run a visible battle on the stand
  with and without the SoD_SP pack and count the RNG calls per logical tick (the stand's RNG trace), and the same on
  ours with the renderer at different refresh rates: the sequence must not depend on the refresh rate.

## 7. Open questions

1. **Answered (R-LEFT, `hd-logic-specs.md` section 9):** the four LoHooks replace only the pixel store (x + 0x01116b3c,
   y + 0x01116afc, 16 or 32 bpp); the clamp and `Range(7, 12)` are untouched: no RNG change. Side finding: the hook at
   0x5a5a88 covers 5 bytes, so the original store at 0x5a5a8d still runs with eax = the screen object (a stray write;
   HD bug, not reproduced, logged as a divergence).
2. **Answered (R-LEFT):** not saved, not in network messages, not used by visibility (completeDrawEnabled is the
   visibility bits); every other reader is screen, input or sound - except **matchPuzzle** (the AI's grail guess):
   HiRezCore rewrites its result offsets +9 / +8, a logic change at HD sizes (plan risk 15).
3. setGameDefaults: what are the fields 0x69883c, 0x6987e8, 0x69880c..0x698818, 0x699574, and does a new game copy any
   of them into game state?
4. **Answered (R-LEFT):** 0x4ce5c0 (GOG 0x4ce900) is game::getHeroBoat(hero, occupied); HD.SoD's always-on HiHook
   (010486a0) returns a process-wide static boat instead of NULL for occupied = 1 (guard, A7).
5. HD+'s textWidget::main, mouseCoords, updateScreen hooks: not decompiled (expected UI).
6. Whether a pack set should be recorded in saves / the network handshake (section 3.3): a user decision for D1 / E1.
