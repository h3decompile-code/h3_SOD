# HD Mod / SoD_SP logic options: verdicts and implementation specs (block R-SPEC)

Research block HD-R-SPEC (`re/tasks/hd.md`) for `docs/hd-options-plan.md` groups A and H. No `src/` change. Sources:
the decompiled handlers (SoD_SP.dll 1.19.3.15, HD_SOD.dll, HW_SOD.dll; dumps outside the repository, see
`re/notes/hd-sodsp-handlers.md` "Method"), `re/patchmap/injection_map.csv` and the notes of A0a / A0b.

Order (2026-12-16): (1) SoD_SP's options and loaded fixes, and HD.SoD's `HD.Fix.*` logic fixes;
(2) HD+ only after those. wzx_HW and HD.TE's tournament / timer / chat parts get a short summary only until it is
decides whether they are needed.

## 1. Verdict table (what each module is, before any more spec work)

Counts are `injection_map.csv` rows; "logic" = kinds option_branch, event, modifier, data_table (the rest is UI,
render, system, localization, not_needed). "Done" = ported and diff-tested on the HD stand (`re/notes/hd_mod.md`
"Group A", blocks A1, A4).

| Module / group | What it is | Inj. (logic) | Gameplay effect | Needed? | Why |
|---|---|---|---|---|---|
| **SoD_SP options** (40 `[options]` of `SoD_SP.ini`) | the SoD single-player fix pack: each option a switch read at run time | 96 logic rows over ~25 logic options; ~70 done (FixPrimaryOverflow, FixResourcesOverflow, FixCreaturesOverflow, FixTurretBug, growth x3, MovementBugs, AdmiralBugFix, Hireable, Vanish, Earthquake, EnchantersFix, AINecromancy, FastBattleBugs, AICheats, NagaBank, AnchorBug, AIMagicMirror) | left: **EventBug** (handleMapEvent), **HeroFusion** (17 hooks: guards that keep two heroes off one cell; Border Gates become landing-blocked), **QCoverflow** (AI army value overflow, 4), **DisablePlague**'s save part, **Development**'s rest (loadMap, getNewHeroId reseed, two data tables); OriginalRNG, CreaturesSplit, CombatObstacles, CloneBug, BerserkAI only choose between the original and HD+'s code (no-ops without HD+) | **yes** | the `hd_sodsp` preset turns most on; the reference games run with SoD_SP; the five HD+-choosers only with HD+ |
| **SoD_SP loaded fixes** (no option) | fixes that act whenever the pack is loaded | 65 logic rows (~15 done: A1 combat, movement records, monster growth) | adventure: Dimension Door / Town Gate / Scuttle Boat details, 12-bit monster index (4096 custom monsters), WoG monolith subtypes > 7, movement records after visits, artifact slots 0/3, zero counts become 1 (splitArmy, quick combat), the experience overflow guard, seer names past 48; town: createBuilding, doTavern | **yes** | they are the pack's behaviour itself (`rules.sodsp`); maps from extended editors depend on some (monoliths, 4096 monsters) |
| **SoD_SP save / map format** | the extended save (header version 0x1f, dword pool counts), the SoD_SP event in the timed-event list, the map maker's blob (Unleashed editor), the map reading limits (1024 events, 4096 monsters) | 19 save + 10 map-feature rows + ~15 direct writes | none by itself; it carries the option locks, the map features, the quick-spell slots, FindMe | **yes** | format compatibility is the main promise: all 209 test saves carry the event and the 0x1f header |
| **SoD_SP UI options** | QuickSpellPanel, BattleQueue*, ShowHitPoints, coordinates, ResourcesFormat... | 87 ui + 12 render | screen only | yes (group B) | not in this block |
| **HD.Fix.\* logic** (HD.SoD, default 1) | HD's own crash and logic fixes | 8 logic rows; 2 done (RandHeroRandCreatures, Tavern.Rumors) | **RMG.StartingHeroInPrison** (3): the generator's prison hero is never a player's starting hero (one `Range` draw over the remaining heroes); **ReplayTurn.AI7DaysExpireLose** (1): never runs in HD (HD.SoD's always-on replacement of playRecordedEvents does not call the original body; that replacement skips every record whose player byte is outside 0..7); **Crit.RMG.AnyUnknownErrors** (1): an SEH guard around the lobby's random map generation (crash -> error); Crit.TextFilesBugs (D1), DoubleDeleteNetMsg / FirstStart / DiskFreeSpace / NoCD / DefFrame guard: not needed | **yes** (3 small) | default on in HD; RMG and replay results differ from the plain game otherwise |
| **HD.SoD always-on logic hooks** (no setting) | HD's own hooks outside any `HD.Fix` key | 18 logic rows | Town Portal confirmation question at basic level (a yes/no box; "no" cancels the cast: UI with a choice), the isLocalHuman(NULL) guard (returns 0 instead of a crash), the replay record hooks (erase, hide hero, playRecordedEvents), getHeroBoat, setupShipyards, newMap +0xca, a data table | to read (part 1 of the specs) | always on with HD: the `hd` preset's behaviour; mostly guards and UI |
| **HD+** (`<HD+> = 1`, 225) | HD's "plus" rule group: quick-combat replay, chess timer, online protection, AI and combat fixes, its own RNG | 130 logic (20 network) | combat: berserk targets, faerie dragon spell, mirror image / clone, obstacle removal, fly, processNextAction, doVictory's aftermath; adventure: new-day / time / town events replaced, hero / mine / town visits replaced, the AI creature swapper (cures the swapper hang), getSpellLevel, luck and event values, recruit, starting hero for AI; its own RNG for 18 combat call sites; the save tail (`HD3\0`, timer state, the visited-object bitmask shown in rollovers) | **user to decide** (HD's default is on) | a whole: its 14 settings are lobby / network / timer / replay switches; the game rules hang on `<HD+>` alone. Specs only after part 1 |
| **wzx_HW** (HW_SOD.dll, 211; loaded only with `<HD+> = 1`) | the HeroesWorld online lobby and its "HW rules" | 127 logic | gated by HW flags (settable offline in the lobby's "HW Rules" dialog or by a `mt`/`mir` template): castle / conflux structures and four creatures refused, neutrals never join, necromancy always skeletons, Dimension Door / Town Gate limits, mirror-template RMG (31 hooks), one-way monoliths both ways. **Ungated** with HD+: monolith switch bytes (AI path search, exit pools), Dimension Door refusal no longer charged, Town Gate's z term, fog revealed at once (4 places), Quick Combat forced on at every load, a 4106-byte save chunk, older save versions refused | **user to decide** (summary only) | online tournament rules; only the ungated list matters for an HD+ game |
| **HD.TE** (HD_SOD's tournament extensions, 224) | turn timer, chat, hot seat, battle saver, scenario-list folders, "skip map messages" | 36 logic (9 network) | 99 hooks = `SkipMapMsgs` (messages to the status bar: UI, B0); timer / chat / hot seat / save transfer (~40: group E); BattleSaver (a file before each battle); RenameRandMap (the file name); the four count stubs over SoD_SP's FixCreaturesOverflow sites (whole counts); a castSpell / mirrorImage / demonicResurrection link (to read with HD+) | UI part yes (B); tournament / timer / chat: **user to decide** (summary only) | no game rule except the castSpell-chain links and the count stubs, which come with HD+ |
| HD.Af (6), H3.CombatAnimation (2), ExchangeHeroesCastle (2), HD.Suits (2) | HD's network glue; the turbo combat animation; hero exchange in towns; hero suits | 4 + 1 + 1 + 0 | none (network, animation); ExchangeHeroesCastle: heroSwap in a town (army transfer path) | ExchangeHeroesCastle yes (B5), others no logic | small |

Proposed order of the specs: SoD_SP options and loaded fixes (A2, A3, A5, A6), HD.Fix and HD.SoD's always-on hooks
(A7), then HD+ (H1-H3) if it is kept; wzx_HW and HD.TE's tournament parts stay summaries.

## 2. Findings across the blocks (part 1: SoD_SP and HD.Fix)

Specs of part 1 are sections 3-6 (A2, A3, A5/A6, A7); `re/patchmap/hd_logic_specs.csv` has one row per (option,
injection) with our function, save and RNG impact, the stand test and the basis; rows whose `behaviour` starts with
`OVERRIDE:` are proposed corrections of `injection_overrides.csv` (not applied here: that file belongs to the
injection-map owner).

Surprises (hidden logic, format, RNG):
- **SoD_SP's map blob rewrites objects at map start** (newMap +0x18e around randomizeEvents): ~20 object types' setup
  words from per-cell records, with game RNG draws (getRandomArtifactId) and SoD_SP CRT rand draws; the hero block
  sets every hero's level-up seed (+0x8f). newMap +0x3b3: the map's AI tactic replaces the computer's personality roll
  (the roll is still drawn).
- **SoD_SP's save event** must be re-encoded with SoD_SP's own rand seeded alike (53 draws per save plus redraws): the
  triple base64 spreads the noise over all 244 characters. The first save that turns a game extended skips the fresh
  event when a version is already set. Map locks overwrite the option bytes for the rest of the session.
- **Six more SoD_SP hooks write hero +0x49 `maxMovement`** after visits (anchor, hero meeting, event, lighthouse, town
  view, building 17): saved, read by the AI in the same turn.
- **Dimension Door / Town Portal**: SoD_SP charges the mana at the cast-time terrain, drops Dimension Door's minimum of
  1 and truncates Town Portal's cost to 16 bits.
- **EventBug**: the logic is one LoHook (single player): the hero's "object under" record is cleared when it is a
  one-time event; the HiHook only feeds the hero screen (B1).
- **QCoverflow is a clamp on the 46 real calls** of getAIValue and getAttack (the exe's inlined sums are untouched):
  no refactor of ~35 sums; our port already routes the calls through 5 helpers and 7 loops.
- **HeroFusion is "no two heroes on one cell"**, not merging; it also makes Border Gates (object 212) landing-blocked,
  read by ~12 unhooked functions (AI, pathfinder, moveHero, cursor). Two SoD_SP slips to emulate or log (a pointer
  read as coordinates at 0x4b2a5c; a rejected keyboard flight takes the hero off its cell).
- **HD.SoD replaces playRecordedEvents completely** (always on): AI7DaysExpireLose never runs in HD; the replacement
  (skip records of players outside 0..7, vision snapshot, Esc-only interrupt) is the `hd` pack's replay rule.
- **StartingHeroInPrison changes the RNG**: `Range(0, n-1)` (no draw when n = 1) and the r-th eligible hero counted
  ascending (the original: `rand() % n`, descending): every prison with n >= 2 gets another hero.
- **newMap +0xca clears the event records again** (always on in HD): saves made before the first replay differ.
- **RenameRandMap writes the map name into the .h3m header** (player names, UTC time, HD's template name).
- Two slips inside SoD_SP to reproduce: getRandomLith compares its result pointer with 0x6f; TSeerHut's 48+ seer fix
  is off by one.

Plan corrections (applied to `docs/hd-options-plan.md` 3.2 and 4.1):
- **A2 does not need X**: SoD_SP keeps everything inside the game's records (one fake global timed event, field
  widths chosen by the header version 0x1f). A2 needs the blob codec and the dialect read from the header; it can go
  before X. X stays for HD+'s tail (H3) and wzx_HW's chunk.
- **A5 is S**: no refactor, no wait for phase 5; it also takes the loaded zero-speed guard 0x42437d.
- **A6 needs neither X nor A2** (A2 only for the map lock; the ini value until then).
- **A3 is M-L (~28)**; it takes randomizeEvents' WoG monolith pair from A2; five rows go to B1 / A5 / A7; the
  experience overflow guard (giveExperience +0x195 with its three markers) is an M item of its own (in A2's spec).
- **A7 is ~15 injections**: the prison hero, the HD.SoD replay replacement (AI7Days folded in), the always-on guards
  (Town Portal question, getHeroBoat dummy, setupShipyards restore, newMap clear, isLocalHuman), AnyUnknownErrors;
  RenameRandMap's name rule goes with B4 (it needs ScenarioMgr's templates).
- **Stand gaps** (closed by HD-S1..S3, 2026-12-19, `re/notes/hd_mod.md` "The stand pieces HD-S1..S3"): SoD_SP's
  direct writes turned out not to be in force on the stand at all (its installers' VirtualProtect with
  PAGE_EXECUTE_WRITECOPY fails on the privately mapped image; only 8 sites under other modules' injections differ);
  the snapshot now writes SoD_SP's bytes for the "on" state (`hd::DirectWritesOf`); A2's per-game state helper and the
  rand seed sync at game::save are `hdopt::SodSpGameState` / `SetSodSpSaveSeed`, which also write HeroFusion's traits
  byte; StartingHeroInPrison is ported with `hdopt::LobbyHeroes` poking HD's lobby record per case.

## 3. A2: SoD_SP map start and save chunk

Summary (SoD_SP 1.19.3.15; all handlers read in `sodsp_all.c`, doubtful spots checked against the DLL and exe bytes).
- Covered: the 9 map-start hooks, the map maker's blob (readResourceData decoder + the newMap applier), the save / load
  format (game::save decision, the SoD_SP event, header version 0x1f, the pool counts, the sign pool, NewfullMap::load's
  event reader, the lobby's 0x1f hooks), the experience overflow guard with its three markers, the three
  `SoD_SP.Development` items (loadMap game kind, getNewHeroId reseed, the artifact-quest vtable pair) and the 9 direct
  writes that change the map / save format.
- Surprises: (1) newMap +0x3b3 is **the map's AI tactic** (header slot +0x04, an int32) replacing the computer's
  personality roll (the roll still happens). (2) game::newMap +0x18e wraps **game::randomizeEvents** (0x4c0980): NagaBank's
  FUN_10016ea0 runs only when a map blob exists; the blob's per-cell records rewrite the setup word of 20 object types
  (artifacts, resources, spells, banks, university skills ...), with **game RNG draws** (getRandomArtifactId 0x4c9190 after
  zeroing game+0x4e224, the "already generated" artifact table) and **SoD_SP CRT rand draws** (wagon, university).
  (3) the map blob's hero block sets **hero +0x8f levelSeed** (the level-up roll seed) of the 156 heroes. (4) The save's
  event text is base64 x3 of a blob whose locks / features carry noise (`+3k`, `+2k`), so the noise is spread over all
  244 characters: "equal modulo the noise bytes" is not a byte mask; the stand must seed SoD_SP's rand (53+ draws per
  save). (5) game::save does **not** append a fresh event on the save that first turns a game extended when the
  save:version is already non-zero (bytes checked). (6) NewSMapHeader::save's hook writes 0x1f **into the game's mapInfo**
  (the in-memory header stays 0x1f). (7) Map locks overwrite SoD_SP's option bytes for the rest of the session (the reset
  does not restore them). (8) readHeroData +0x38c compares mapKind (game+0x1f698) with 0x1f: never true, a no-op.
  (9) HeroExtra::reset pre-clears the stale skills / artifacts / spells of every hero setup. (10) TSeerHut::read's fix for
  48+ seers has an off-by-one (marks huts B-1 .. B+m-2). (11) convertObject +0xb0: a random relic that rolled an
  artifact id > 127 gets the def name `ava%04d.def` of **id + 1** (saved in the template list).
- Plan corrections: (a) **A2 does not need X**: SoD_SP keeps nothing after the game's records; the event is an ordinary
  global timed event (our reader already round-trips it) and the rest are field widths chosen by the header version.
  A2 needs a small codec (blob <-> event) and the dialect decided from the header, not a chunk format. Order: A2 can go
  before X; X stays for HD+'s tail (H3). (b) `injection_map.csv` misreads 0x4fe541 / 0x4ffbdd as DisablePlague /
  DisableDoubleGrowth (the handlers write all 40 option bytes from the locks; the tool saw DAT_10066688/9) and as
  "install condition on the setting" (installed always, `stand_installs.csv`); 0x4c9700's port is
  RefreshMapItemAppearance (map/h3m_random.cpp), not BuildBuilding. (c) The artifact-quest pair (0x641890/0x641898) is
  quest logic, also used by the AI's valuation: better in A3 with the other quest items (or a "Development" row);
  randomizeEvents' monolith pair stays in A2 (map start; A3 reuses the helper for getRandomLith / enterLith).
  (d) Prerequisite: the stand needs a SoD_SP per-game state reset/set helper and an rand seed sync at game::save; the
  user-save load tests must feed the original (extended) bytes when the save hooks are in force. (e) The direct writes
  (1024 boxes, 4096 monster messages, the header string limit, the shroud count, the sign byte) were thought to be in
  force on the HD stand in every run; HD-S1 found they never take effect there (VirtualProtect with
  PAGE_EXECUTE_WRITECOPY fails on the stand's image), so "off" runs see the file's bytes and a block keeps the sites
  it ports with `hd::DirectWritesOf(option)` (SoD_SP's parsed bytes written by UseOriginal).
- Size: ~30 injections + 9 direct writes; M-L (the blob's per-type appliers are the bulk).
- **Status (2026-12-20, part 1 done):** ported and checked on the HD stand with SoD_SP loaded
  (`H3_HD_OPTIONS`; the new sites in `hdopt::LoadedInjections`) and on GOG (off): the save decision and event
  (`save/sodsp_save.{h,cpp}`: the base64 x3 codec, the 96-byte blob with SoD_SP's rand noise, `SodSpPrepareSave` on a
  copy of the state with the live game's event list modelled in `mod::SodSpSession::liveEvents / liveDropped`), the
  extended format (header 0x1f, dword pool counts, the sign pool's dword only past event version 0x49c, the 0x4b8dde
  movzx), the load side (`SaveDialect::SodSp`, the event decoded after the full map: locks into the options through
  `mod::SodSpOptionField`, features, quick spells, FindMe; extended set, never cleared, on header 0x1f), the two resets
  (game start: App::LoadGame / NewMap; game end: after game.Run), the map start's AI tactic, HeroExtra::reset's
  pre-clear, the 48+ seer names, the WoG monolith skip, the relic def (+1, movzx index), loadMap's Development kind
  (`mod/sodsp_map.h`), and the experience guard with its three markers (hero_level.cpp `SodSpExperienceGuard`,
  `mod::CheatExperienceScope` / `TreeExperienceScope`). Part 2 (2026-12-20): the map-limit direct writes
  (`mod::MapReaderLimits`, ReadString, the shroud record), the lobby's 0x1f hooks (`mod::SodSpEditionVersion`, the
  list's frame 3), the newMap / loadGame resets' g_buildAllBuildings, getNewHeroId's reseed (`mod::SodSpHeroSeed`),
  the map maker's blob decoder (`mod/sodsp_blob.*`: marker, base64 x3, checks, locks / features / options) and the
  applier's hero level seeds. Part 3 (2026-12-20): the blob's 16-byte object records (`map/sodsp_records.*`:
  FUN_100196f0 / FUN_10019f00 and the reward helpers; `HdSodSp_MapBlobRecords` against the DLL's functions, 0
  differences; `re/notes/hd_mod.md` "Block A2, part 3" lists what the summary below leaves out). **Not yet:**
  HeroFusion's traits byte at the resets (needs A6's option field), the artifact-quest pair (A3).

Notation: context fields of a LoHook handler = patcher_x86 HookContext (eax 0, ecx 1, edx 2, ebx 3, esp 4, ebp 5, esi 6,
edi 7, return address 8, eflags 9). "loaded" = `rules.sodsp` loaded (`mod::SodSpLoaded()`), no option byte.
`isMultiplayer` = game::isMultiplayer 0x4ce950. Defaults (stand copy `SoD_SP.ini`): [other] Development = 0.

### SoD_SP map start: the computer's AI tactic (loaded)
1. Identity: loaded only; A2; no multiplayer test.
2. LoHook 0x4bfee3 = game::newMap +0x3b3, handler 0x10010170. Site: `mov [ecx],eax; lea edi,[ecx+0x68]` right after
   `call 0x50c7c0` = Random(0, 2) of a computer player's personality (`m_personality = random(0, 2)`).
3. Off: `aiType = Range(0, 2)`. On: `t = *(int32*)(game + 0x1f910 + player*0x44)` = mapInfo slot[player] +0x04 (our
   `MapHeader::I32(kSlotOffset + kSlotSize*p + 4)`, the h3m AI tactic byte sign-extended, -1 by the constructor); if
   `t != 0` then `aiType = t - 1`. Out of range kept: t = -1 gives -2, t = 0x7f gives 126 (no clamp). Human players and
   the tutorial are untouched (the hook is in the computer branch). The Range draw stays.
4. Ours: `GiveStartingBonuses` (map/newmap_tail.cpp:274). Helper `int32_t mod::SodSpMapAiType(int32_t rolled,
   int32_t tactic)`; needs the header in `StartingBonusContext`.
5. Save: aiType is saved (player record) — the value differs, format unchanged. 6. RNG: none.
7. None. 8. Diff_NewMapTail_StartingBonuses / Diff_NewMapTail_UserMaps (maps with a set AI tactic; most SoD maps set
   it), Diff_NewMap_UserMaps. On the HD stand: add 0x4bfee3 to `hdopt::LoadedInjections`.

### SoD_SP map start: loadMap's game kind (SoD_SP.Development)
1. `SoD_SP.ini [other] Development` (0x1006666d), default 0; A2; no multiplayer test.
2. HiHook 0x4c2145 = game::loadMap +0x35 on its call of NewSMapHeader::read 0x4c4050; handler 0x10010010.
3. Before the read: `v = *(int32*)this` = the version **already in game's mapInfo** (the header the lobby put there;
   the read has not run yet). If Development and `v < 0x1c`: v == 0x0e -> mapKind (game+0x1f698) = 0, v == 0x15 -> 1;
   then the original read. Off: newMap's mapKind (2 for a SoD game from the lobby) stays.
4. Ours: `NewMap` (map/newmap.cpp:109) / `LoadMap` (h3m_load.cpp:61). The version to test must be the mapInfo held before
   the read: in our flow the lobby's selected header (`NewMapGame` has it) — confirm against the stand (open question).
   Helper `int32_t mod::SodSpDevelopmentMapKind(int32_t mapKind, int32_t previousVersion)`.
5. Save: mapKind is saved; RoE/AB maps get RoE/AB rules (tavern pool, banned artifacts 127+/129+, Conflux).
6. RNG: indirectly (fewer heroes / artifacts in the pools). 8. Diff_NewMap_UserMaps with RoE/AB maps, option run
   `SoD_SP.Development=1` (needs a stand switch: Development is not one of the 40 bytes; `hd_options.h` has kDevelopment).

### SoD_SP map start: random relic def name (loaded)
1. Loaded only; A2.
2. HiHook 0x4c9c07 = game::processRandomObjects +0x177 on `call 0x4c9190` getRandomArtifactId(0x10) (the random relic),
   handler 0x10010070; LoHook 0x4c9700 = game::convertObject (H3Main::RefreshMapItemAppearance) +0xb0, handler
   0x100100b0. Direct write 0x4c9662 (convertObject +0x12 movsx -> movzx).
3. processRandomObjects: the returned id > 0x7f sets a flag. convertObject, artifact case, before
   `sprintf(buf, "ava%04d.def", subtype)` (subtype in ecx, movsx): if the flag is set, clear it, **ecx += 1**, format
   "ava%04d.msk" with the new ecx (a varargs formatter), PointToSpriteResource (ENG 0x55d160, no default.msk) and, when
   found, ReadFromBitmapResource (0x55d2e0) 2 bytes (discarded), 6 into the new template's +0x14 (colors) and 6 into
   its +0x24 (shadow) (asm read 2026-12-20: edi = the hooked esi, the template). Effect: the new template's def name
   and its two .msk masks are those of id + 1 for a relic roll that gave a combination artifact (128+); the A2 port
   in RefreshMapItemAppearance (Diff_H3m_NewMapRandom hits it on 2 user maps).
4. Ours: `RefreshMapItemAppearance` (map/h3m_random.cpp:288) and `ProcessRandomObjects` (h3m_random.cpp:304). Helper
   `int32_t mod::SodSpRelicDefNumber(int32_t subtype, bool relicAbove127)`.
5. Save: the template's def name (and maybe its masks) is in the saved template list. 6. RNG: none.
8. Diff_H3mRandom_* / Diff_NewMap_UserMaps (maps with random relics; only ids 128+ differ: rare, a bias that makes
   getRandomArtifactId return 128+ is needed). 9. Open: what 0x55d160 / 0x55d2e0 read and write (asm read needed);
   whether "id + 1" is the intended def (the combination artifacts' def numbering).

### SoD_SP map start: seer names with 48+ seer huts (loaded)
1. Loaded only; A2.
2. LoHook 0x574d5c (TSeerHut::read +0x37c, handler 0x1000ce10), LoHook 0x574df2 (+0x412, handler 0x1000cef0).
3. Off: every hut read so far marks its name taken (movsx index), then `rand() % (N - huts)` (N = names, 48): 48+ huts
   divide by zero / take an index past the table (our port: kNotReproduced). On, when `huts >= 48` (huts = vector size,
   0x13-byte records at game+0x1fbd4): `B = (huts/48)*48, m = huts % 48`; the free table gets 0 at
   `name of hut[B-1+j]` for j = 0..m-1 (movzx; **off by one**: the last hut of the previous block is marked, hut B+m-1 is
   not — bytes `imul eax,eax,0x13; add eax,-2` checked); the original loop is skipped (edx = m, edi = game, return
   0x574db3). At +0x412 (`mov ecx,[ebp+8]; xor edx,edx; sub ecx,edi; div ecx`): edi (the hut count again) > 47 ->
   edi % 48. So the divisor is `N - huts % 48` (unsigned; N < 48 can still divide by 0 or wrap: emulate), the draw is the
   same single game rand, the pick walks the free table as before.
4. Ours: `ReadSeerHut` (map/h3m_quests.cpp:294). Helper `bool mod::SodSpSeerNamePool(size_t huts, size_t& first,
   size_t& taken, uint32_t& divisorHuts)`.
5. Map read only (the name is saved as before). 6. RNG: one rand as before; huts >= 48 now draw instead of failing.
8. Diff_H3m_* over a crafted map with 49..100 seer huts (none of the test maps has 48).

### SoD_SP map start: HeroExtra::reset clears the stale setup (loaded)
1. Loaded only; A2. 2. HiHook 0x4b8150 = HeroExtra::reset entry, handler 0x100104f0.
3. Before the original reset of each hero setup (0x334 bytes): +0x68..+0x2ff (the 83 type_artifact) = 0xff..;
   +0x300 (backpack count) = 0; +0x28..+0x2f (custom skill ids) = 0xff; +0x30..+0x37 (skill levels) = 0;
   +0x320, +0x324, +0x328 (the spell bitset, all 96 bits) = 0. Then the original (which rewrites +0x00, +0x04, +0x08,
   +0x0c, +0x1a, +0x20, +0x22, +0x38, +0x66, +0x67, +0x301..+0x306, +0x318, +0x31c, +0x32c and the biography).
   Off: those bytes keep the previous game's values (our `ScenarioState` constructor values in a fresh process).
4. Ours: `ResetHeroSetup` (map/game_setup.cpp:13). Helper `void mod::SodSpClearHeroSetup(uint8_t* setup)`.
5. Hero setups are not in the save; visible to newMap's heroes only through readers that run past the flags
   (h3m_scenario.cpp: more than 8 skills, 65 backpack items). 8. Diff_NewMap_UserMaps / Diff_NewMapTail_HeroArtifacts
   compare game memory after several maps in one process: this matters there.

### SoD_SP map start: WoG monolith subtypes in randomizeEvents (loaded, single player)
1. Loaded only, `!isMultiplayer`; A2 (A3 takes getRandomLith / enterLith with the same helper).
2. LoHooks 0x4c1313 (+0x993, one-way exits) and 0x4c140c (+0xa8c, two-way), handler 0x10014d30.
3. Off: `movsx subtype; shl 4` indexes the teleport pools from game+0x4e67c (subtype > 7 runs into the next pools:
   our `PushTeleport`). On: single player and `int16 subtype > 7` -> continue at 0x4c1e2f (the object is in no pool).
   Negative subtypes take the original path.
4. Ours: `RandomizeEvents` (map/h3m_randomize.cpp:538). Helper `bool mod::SodSpSkipWogMonolith(int16_t subtype)`.
5. The pools are saved (game lists): fewer entries. 6. RNG: none here (the pools feed later random picks).
8. A crafted map with monolith subtypes 8+; `mp=1` run for the off branch.

### SoD_SP map start: readHeroData artifact slots
LoHook 0x502b9c (NewfullMap::readHeroData +0x38c, handler 0x1001c390): the original `cmp [game+0x1f86c],0x1c` (header
version) decides 19 or 18 worn slots; the handler instead tests `mapKind (game+0x1f698) == 0x1f` (bytes
`83 b8 98 f6 01 00 1f`): then 19 slots, else the original cmp runs (a map of header version 0x1f, accepted by
NewSMapHeader::read's hook, reads 18). A new game's kind is 0..2; a scenario started again takes the kind of the game being left, which a
save's header can hold as any number. Ported: `mod::SodSpAllWornSlots` (HdSodSp_MapHeroSlots).

### SoD_SP experience overflow guard (loaded) with its three markers
1. Loaded only (no multiplayer test); A2 per the brief (it is hero logic: A3 would fit too).
2. LoHook 0x4e37b5 (hero::giveExperience +0x195, handler 0x1000c360) on `mov eax,0x679c88; mov [edi+0x51],ecx`:
   ecx = experience + amount (32-bit), edi = hero. Markers (DAT_10066678): bit 0 = HiHook 0x4bfcf7 (newMap's
   processOnMapHeroes call, handler 0x1000e630; ours `mod::ProcessingMapHeroesScope`, done), bit 1 = HiHook 0x4025f5
   (checkAdvCheatCode +0x1a5, handler 0x1000c260: the cheat's giveExperience call), bit 2 = HiHook 0x4a65ff
   (doEventTreeOfKnowledge +0x27f, handler 0x1000c2e0).
3. `L = hero.level (+0x55, int16)`, `e = new experience`, `k = FUN_10039e80(hero)` = skill levels still learnable:
   `min(8*3 - sum of the 28 skill levels, sum over skills not banned (game+0x4e658) or known of (3 - level) - 3 for the
   class's never-offered skill (classes 8/9: Leadership +0xcf; others: Necromancy +0xd5; 10/11: +0xd9; 2/3: +0xd7) when
   not known and not banned)`, clamped to >= 1, minus 1 (0..23). "Cap(n)" below = `level := n - k; primarySkill[0..3]
   (+0x476) := 127`.
   - bit 0: nothing.
   - no bit 1/2: if `e < 0x7fd4a34b` nothing; else: L < 868 and e < 0x7ff1cf4f -> Cap(867); else L < 3732 and
     `(uint)(e - 0x7ff1cf4f) < 0x1d352` -> Cap(3731); else L <= 5919 and `(uint)(e - 0x7ff3a2a1) <= 0x97542` ->
     Cap(5919); else if L < 6424 and e > 0x7ffd17e3: e < 0x7ffebbd1 -> Cap(6423), else -> `level := ~k`, primaries
     127, e := 0; else (L >= 6424 or e <= 0x7ffd17e3) with e < 0x7ffebbd1 -> nothing; else -> `level := ~k`, primaries 127,
     e := 0.
   - bit 1 only (cheat): by L: 108 -> e := 0x7fd4a34b, Cap(867); 100 -> e := 0x7d25f3ec; 868 -> e := 0x7ff1cf4f,
     Cap(3731); 3732 -> e := 0x7ff3a2a1, Cap(5919); 5920 -> e := 0x7ffd17e4, Cap(6423); 6424 -> e := 0, `level := ~k`,
     primaries 127; 0 -> e := 0; 74 -> 0x6be2ee1f; 88 -> 0x7b9abfa7; other L: nothing.
   - bit 2 (Tree, with or without bit 1): L 0 -> e := 0; 74 -> 0x6be2ee1f; 88 -> 0x7b9abfa7; 100, 108, 868, 3732, 5920,
     6424 -> e := old experience (+0x51: no gain); other L: nothing.
   (The decompiled switch interleaves the cheat and Tree branches; the case values above are as read; an asm pass at
   implementation is advised.)
4. Ours: `GiveExperience` (game/hero_level.cpp:574, the uncapped store), markers in adv/adv_cheat.cpp:103 and
   adv/object_visit_pickups.cpp (Visit::TreeOfKnowledge). Helper `int32_t mod::SodSpExperienceGuard(HeroState&, int32_t
   newExperience)` with two scopes like `ProcessingMapHeroesScope` (`CheatExperienceScope`, `TreeExperienceScope`).
5. Experience, level and primaries are saved: values only. 6. RNG: none (the later checkLevel draws as before, fewer).
8. Diff_HeroLevel_* style tests with experience near 0x7fd4a34b (a new bias on the amount) and the cheat / Tree paths.

### SoD_SP.Development: getNewHeroId reseed
1. Development (default 0). 2. HiHook 0x4bb2a0 (game::getNewHeroId entry), handler 0x10010430.
3. On: `rand()` (the game's CRT rand 0x61842c) once, and once more when the 4th argument (forcedClass) == 0x12; save the
   CRT state (ptd+0x14), `srand(GetTickCount())`, the original getNewHeroId, restore the state. So the game stream
   advances by exactly 1 or 2 and the hero choice comes from a time seed. Off: the original's draws from the game stream.
4. Ours: `GetNewHeroId` (map/newmap_recruits.cpp:23). Helper `uint32_t mod::SodSpDevelopmentHeroSeed()` (default the
   tick count; test switch: a value both sides share, the stand hooks GetTickCount or passes the seed).
6. RNG: changes the count of game draws per call (1 or 2 instead of the original's). 8. Not deterministic on the stand
   without a GetTickCount override (stand obstacle).

### SoD_SP.Development: artifact quests count each copy (done in A3)
1. Development. 2. HiHooks on two vtable slots of type_artifact_quest: 0x641890 (-> 0x56f950, the "hero meets it" test;
   handler 0x10010630) and 0x641898 (-> 0x56f9f0, the progress dialog; handler 0x100107e0).
3. On: the test copies the hero (0x406410) and for each required artifact: `hasArtifact` (0x4d9420) on the copy, then
   removes it from the copy (0x4e3040), so two required copies need two owned copies; an empty list returns 0. The
   dialog lists only the missing artifacts (components type 8) with the quest's text. Off: each requirement tested
   against the same hero.
4. Ours: adv/object_visit_quests.cpp:155 (doProgressDialog) and the quest test; adv/ai_value.h:7 shows the AI calls the
   same slot (its valuation changes too). 8. Diff_ObjectVisits with a quest requiring a duplicate artifact.

### SoD_SP map maker's blob (map read and newMap)
1. Loaded only (the blob's locks / features are SoD_SP state, not options); A2 (HeroFusion's flag noted for A6).
2. LoHook 0x4ffbdd (NewfullMap::readResourceData +0xbd, handler 0x1001a990) on `cmp esi,4000; jge`; HiHook 0x4bfcbe
   (game::newMap +0x18e on `call 0x4c0980` game::randomizeEvents, handler 0x1001acd0).
3. Decoder (0x4ffbdd): the Random Resource being read is the marker when: x == (byte)mapWidth (0x6783c8), y == 0,
   z == 0; its template (game+0x1fb74 + idx*0x44): type 0x4c, subtype 13, +0x10 == 2, +0x11 == 2, +0x1c == -1,
   +0x20 == 0x7f3f, name `_strcmpi` "AVWdwrx0.def"; and no blob held yet. Then: the TreasureData message (the string at
   [ebp-0x60]) is decoded (base64 x3, below); it is valid when size >= 0x60 and with `o1=[+0x0b], o2=[+0x10],
   o3=[+0x15], o4=[+0x1a]` (int32), `n1=[o1], n2=[o2], N=[o4]`: `o1+4 < size`, `n1+99 < size`, `o2+4 < size`,
   `n1+n2+0x67 < size`, `o3+0x138 < size`, `o4 < size`, and N == 0 or `N*16 + n1+n2+0x67 + 0x13c <= size` (bounds mix
   block sizes and offsets: emulate). Valid: features[i] = byte[o2+4+i] & 1 (i < min(n2, 11)), locks[i] =
   byte[o1+4+i] % 3 (i < min(n1, 40)), and option[i] := lock[i] where lock != 2 (all 40 SoD_SP option bytes, kept for
   the session). Invalid: the blob is dropped. In both cases the message is zeroed and emptied, and the handler sets OF
   := SF and skips the cmp, so `jge` is taken: **the marker never gets a TreasureData** (setup 0, no 4000-count use).
   Applier (0x4bfcbe), only when a blob is held: before randomizeEvents FUN_10016ea0 (NagaBank's bank table) and, with
   feature 7, wzx_HW's rules object (+0x44); after it: for each of the N 16-byte records r: `cell = getCell(r[6], r[7],
   r[8])` (0x4086d0), not the entrance (flags +0xd & 0x10 == 0) -> the object's entrance cell (0x4fd0f0); applied when
   `cell.objectType (int16 +0x1e) == r[0]` and `cell.objectSubtype (uint16 +0x22) == r[1]` and the type's check passes;
   then the hero block: for h in 0..155 (the immediate at 0x4bd145): `b = byte[o3 + 2h + 1]`, non-zero -> hero[h].levelSeed
   (+0x8f) = b; the blob is freed. Per-type (field r[i] signed char unless noted; "art(m)" = r[j] when 7..140, not banned
   (game+0x4e2b4) and its traits class & m, else the record's random marker; "rand art(m)" = memset(game+0x4e224, 0,
   0x90) then getRandomArtifactId(m)):
   - 7 black market: r[9..15] artifacts into the market (game+0x1f684 + idx*0x1c) when != 0xff; duplicates -> clear the
     generated table, ban the given ones, re-roll the duplicate 0xff slots with getRandomArtifactId(2,2,2,4,4,4,8).
   - 12 campfire: r[0xb] 4..6 -> setup bits 4..7, r[0xd] 0..5 -> bits 0..3.
   - 16 creature bank: r[0xb] < 4 -> FUN_1003b3c0(bank(setup bits 13..24), subtype, level); r[0xd] decides bank[2]
     (0/1 explicit, else the upgraded test 0x47aa50 / 0x47aad0).
   - 22 corpse: r[0xb] 0 -> bit 16 clear; 1 -> bit 16 set, artifact bits 6..15 = art(6) or rand art(6).
   - 24 derelict ship / 84 crypt / 85 shipwreck / 25 dragon utopia: guards level via FUN_1003b3c0 and the reward
     artifacts (given or rand art of the level's class) — FUN_10018500 / 100183d0 / 10018640 / 10018dc0.
   - 29 flotsam: r[0xc] < 4 -> setup = r[0xc]. 39 lean-to: r[0xd] 0..5 -> bits 10..13, r[0xb] 1..5 -> bits 6..9.
   - 63 pyramid: spell r[0xc] (0..69, != 57, not disabled, level 5) -> bits 13..20.
   - 82 sea chest: r[0xc] 0/1 -> bits 0..1; 2 -> artifact (art(2) or rand art(2)) bits 3..12, bits 0..1 = 2.
   - 86 shipwreck survivor: setup = art(0x1e). 108 warrior's tomb: bits 13..22 = art(0x1e).
   - 101 treasure chest: r[0xc] 0..2 -> bits 0..9 = 0x3ff, bit 10 = 0, bits 11..14 = r[0xc] + 2; 3 -> bits 10..14 =
     0x1f, bits 0..9 = art(2) or rand art(2).
   - 102 tree of knowledge: r[0xc] < 3 -> bits 13..14.
   - 104 university: r[10..13] skills (0..27, not banned, duplicates -> 0xff) into the university record (game+0x4e3cc
     + idx*16); missing ones drawn with SoD_SP rand (`r < 0x8000 - 0x8000 % n`, index `r / (0x8000 / n)`).
   - 105 wagon: r[10] 0 -> empty; 1 -> artifact (art(6) or rand art(6)) bits 15..24; 2 -> resource bits 0..4 = r[0xe] or
     `SodSpRand() >> 13 + 2`, amount bits 25..28 = r[0xc] or `SodSpRand() / 0x1555` (redraw while > 0x7ffd).
4. Ours (as built): `ReadTreasurePrefix` with `map::SodSpBlobMarker` hands the message to `mod::SodSpTakeMapBlob`
   (`h3/mod/sodsp_blob.{h,cpp}`: the blob kept in `mod::SodSpSession`); `NewMap` (map/newmap.cpp) right after
   RandomizeEvents applies the records (`mod::SodSpMapBlobRecords`, `map::ApplySodSpRecords` of
   `h3/map/sodsp_records.{h,cpp}`), then the hero level seeds (`mod::SodSpMapBlobHeroSeeds` into
   `game::HeroState::levelSeed`), then frees the blob. The locks go straight into `mod::Current().sodsp`.
5. The marker's message is not saved (emptied); everything the records write is game state (setup words, pools, the
   generated table game+0x4e224 which the save holds as `randomArtifacts`).
6. RNG: game Random through getRandomArtifactId for each 0xff artifact (order: record order, then the type's slot order),
   plus the memset of the generated table before each; SoD_SP CRT rand for the wagon and university (stand: seed SoD_SP's
   rand before newMap, `SodSpRandFollowsGame`-like).
7. NagaBank (A1, done) is re-applied here only with a blob; feature 7 starts wzx_HW's rules (not modelled); HeroFusion
   reads the lock of option 37 (A6). 8. No user map is known to carry a blob (check `Original/Maps` for "AVWdwrx0");
   crafted maps (an encoder in the test) through Diff_NewMap_UserMaps' path and Diff_SaveGame_Maps.

### SoD_SP save: the decision and the event (game::save)
1. Loaded only (state: extended `0x1006666e`, version `0x10066684`, locks `0x100666b0`[40], features `0x100666d8`[11],
   quick spells `0x10065900`..[10 x 12 bytes], FindMe `0x10065980`). Reset (LoHook 0x4f051b, FUN_1000da40) to
   extended 0, version 0, locks 2, features 0, blob dropped; the option bytes are not restored.
2. HiHook 0x4be0b0 (game::save entry), handler 0x1001c670 -> FUN_1001b3b0 / FUN_1001a760 / FUN_1001b420 (blob) /
   FUN_10017ec0 (encode). Chain at the site: HD+ (HD_SOD, inner) -> SoD_SP -> wzx_HW (outer) with `<HD+> = 1`.
3. Before the original save (bytes checked):
   ```
   if (!extended) {
     if (garrisons <= 255 && mines <= 255 && signs <= 255     // (end-begin)/64, /64, /20 of game+0x4e3ac/38c/37c
         && no feature i (i != 5, 6) == 1 && all 40 locks == 2) {
       drop the last timed event if it is SoD_SP's; append a fresh one;      // plain format
       goto save;
     }
     extended = 1;
     if (version != 0) goto save;          // no new event, the old one (if any) stays as loaded
     version = 0x1229ab;
   } else {
     drop the last timed event if it is SoD_SP's;
   }
   append a fresh one;
   save: original game::save
   ```
   "SoD_SP's event" (FUN_1001a6e0): the list is not empty and its last event has computers == 0, humans == 0,
   firstDay == 0, and either period == 0 with players == 0, or period >= 0x493 with players == 0 and
   `_strcmpi(resources as a C string, signature) == 0`; and a non-empty text. Drop = `end -= 0x34` + the string's free.
   The fresh event (appended to the list in game memory: it stays there after the save):
   | Field | Value |
   |---|---|
   | text (int16 length, bytes) | base64x3(blob), 244 bytes for the 96-byte blob |
   | resources (28 bytes) | `fe 3c ac 8b 98 30 a8 05 9c 9a e5 10 ab 4c c9 85 73 ae b5 72` + 8 x 00 |
   | players, humans, computers | 0, 0, 0 |
   | firstDay, period | 0, 0x04a6 |
   base64 (FUN_10017be0): alphabet `A-Za-z0-9+/`, `=` padding, a `\n` after every 72 output characters and one at the end
   unless the length is a multiple of 72; three rounds: 96 -> 130 -> 179 -> 244 bytes.
   Blob (96 bytes): `[0]` noise `rand() >> 7`; `[1..4]` 0x1229ab; `[5]` noise `rand() >> 7`; `[6..9]` 40; `[10..49]`
   `lock[i] + 3 * (r / 0x181)` with `r = rand()` redrawn while `r > 0x7fd4`; `[0x32..0x35]` 11; `[0x36..0x40]`
   `feature[i] + 2 * (rand() >> 8)`; `[0x41 + 3j]` (j = 0..9) slot spell (low byte), `[0x42+3j]` target != 0,
   `[0x43+3j]` target ? (int8)((target - (combatManager + 0x54cc)) / 0x548) : (int8)hex; `[0x5f]` FindMe (low byte).
   Draw order: 40 lock draws (with redraws), 11 feature draws, byte 0, byte 5: **53 SoD_SP rand draws + the redraws**
   (each lock draw redraws with probability 43/32768).
4. Ours: `SaveGame` (save/save_game.cpp) via a pre-pass `mod::SodSpPrepareSave(SaveGameState&)` that edits the state's
   timed events (`s.map.events`) and decides `s.sodSpCounts`; state `SaveGameState::sodsp` {extended, version, locks[40],
   features[11], quickSpells[10]{spell, hasTarget, value}, findMe} filled on load and at new game; codec in
   `h3/mod/sodsp_blob.cpp` (`EncodeSaveBlob(const SodSpSaveData&, SodSpRand&)`, `Base64x3Encode`). The live game must keep
   the appended event (as the image's list does) and the mapInfo version 0x1f after an extended save.
5. Below (format). 6. RNG: SoD_SP's own LCG (`mod::SodSpRand`), 53+ draws per save; none from the game.
7. Quick spells (B1) and FindMe (B1/A0a) feed the blob; with `<HD+> = 1` HD+'s tail follows the records (H3).
8. Diff_SaveGame_Maps / Diff_SaveGame_UserSavesImage / Diff_SaveGame_Synthetic on the HD stand with the save hooks in
   `LoadedInjections`; the stand seeds SoD_SP's rand (`+0x4134b`) at game::save entry and ours sets `SodSpRandState()`
   to the same value; SoD_SP's state globals set per case (a new `hdopt::SetSodSpGameState`, module base + RVA, the DLL is
   relocated in the stand). Pass: equal recordings.

### SoD_SP save / load format: header version, pool counts, signs
1. Loaded only; state `extended`.
2. LoHook 0x4c4bf5 (NewSMapHeader::save +0x25, 0x1001c570): extended -> `*(int32*)header = 0x1f` before the 4-byte write
   (the game's mapInfo keeps 0x1f). LoHooks 0x4b926d / 0x4b95ad (saveMinePool / saveGarrisonPool +0x2d, 0x1001c0f0) and
   0x4b8f67 (saveSignPool +0x37, 0x100239c0): extended -> a 4-byte count instead of the byte (failure paths as the
   original's). HiHook 0x4bcb59 (game::load +0xf9 on `call 0x45c8b0` with the read header, 0x1001c5f0): header version
   0x1f -> extended = 1. LoHooks 0x4b9013 / 0x4b93c3 (loadMinePool / loadGarrisonPool +0x13, 0x1001c1d0): extended ->
   read a dword count; 0x4b9063 / 0x4b93f3 (+0x63 / +0x43, 0x1001c290): extended -> `count &= 0x7fffffff`.
   LoHooks 0x4b8d93 (loadSignPool +0x23, 0x10023880) / 0x4b8de1 (+0x71, 0x10023940): extended **and version > 0x49c**
   -> a dword count (no sign clearing); otherwise the byte, read unsigned (direct write 0x4b8dde movsx -> movzx).
   HiHook 0x4fe541 (NewfullMap::load +0x331 on `call 0x4fcb90`, 0x1001ae80): after the call, if the last timed event
   is SoD_SP's: decode (base64x3; decoder skips non-alphabet bytes, needs a valid-character count that is a non-zero
   multiple of 4); valid when size >= 10, `n1 = [+6]`, `n1+10 <= size`, `n1+14 <= size`, `n2 = [n1+10]`,
   `n1+n2+14 <= size`; then version = [+1]; features = first min(n2,11) bytes & 1; locks = first min(n1,40) bytes % 3;
   quick spells from `[n1+n2+14 ..+30]` when version > 0x122937 and present (spell, hasTarget -> target =
   int8 * 0x548 + combatManager + 0x54cc, else hex = int8); FindMe = int8 % 3 (signed: 0xff gives -1) when version >
   0x12299c and present; option[i] := lock where lock != 2; feature 7 -> wzx_HW; `[[0x660428] + 0xd40] = (option 37
   HeroFusion != 0)`. The event stays in the list.
3. Off: byte counts (the original truncates > 255 to a byte), header 0x1c, signed sign byte. Our reader takes the
   dialect from the caller; the stand's rule is: dword mine / garrison counts iff header version == 0x1f; dword sign
   count iff that and event version > 0x49c.
4. Ours: `ReadSavedGame` / `LoadSavedGameData` (save/save_read.cpp:2454, 2482): decide `sodSpCounts` from the header
   read (`mapInfo.Version() == 0x1f`) instead of the caller; `PoolCount` (save_read.cpp:1738) gets `mask31` for mines /
   garrisons, the sign pool's dword gated on the event version, the byte read unsigned when SoD_SP is loaded;
   `SaveMapHeader` (save_game.cpp:250) writes 0x1f when extended; `SaveSignPool/SaveMinePool/SaveGarrisonPool` already
   take `dword`. After the read: `mod::SodSpReadSaveEvent(const SaveGameState&)` (the event decode above).
5. Compatibility: (a) ours with rules.sodsp == the stand's file when the state, the decision and the rand seed agree
   (the noise is the only free input); (b) round trip: the event is kept verbatim by our reader, re-generated on save as
   the stand does; (c) a stand save in our plain game: header 0x1f + dword counts cannot be read by the original
   (policy question below); (d) our plain save in the stand: no event -> "no SoD_SP data", plain counts; (e) a plain SoD
   save saved again under SoD_SP gets the event, format stays plain while the pools are <= 255 and the map set nothing.
6. RNG: none on load.
8. Diff_LoadGame_UserSaves on the HD stand: with these hooks in force the image must get the **original extended bytes**
   (today the test converts them to plain because no hook runs: a plain file with header 0x1f would be read with dword
   counts by the hooked image); Diff_SaveGame_UserSaves (our reader/writer only) already round-trips the 209 saves.

### SoD_SP lobby: header version 0x1f (loaded)
LoHooks with `ZF := 1, skip` when the value is 0x1f (handler 0x1001c310): NewSMapHeader::read +0x109 (0x4c4159: an
.h3m of version 0x1f is read as SoD and keeps 0x1f), initNewGame +0x25c (0x51378c: mapKind 2), getHeader +0x29a
(0x5836da). update +0x1aa (0x5849ca, 0x1001c410): `version - 0x1c == 3` -> the list's kind 1. setCurrentMap +0x404
(0x585bd4, 0x1001c490) and onBeginGame +0x1b5 (0x58c165, 0x1001c500): 0x1f passed on as 0x1c. Ours: `ReadMapHeader`
(h3m_header.cpp:248 accepts 0x1f), `InitNewGame` / `LobbyWindow::GetHeader / Update / SetCurrentMap / OnBeginGame`
(ui/menu/lobby.cpp:240, 961, 1576, 1394, 2378). Helper `int32_t mod::SodSpHeaderVersion(int32_t v)` (0x1f -> 0x1c when
loaded). Tests: Diff_MainMenu_* save list cases with the test saves (all 0x1f).

### SoD_SP format: the direct writes
Installed with the pack (constants; not patcher injections). In the game they take effect; on the HD stand they do
not (HD-S1: the installers' VirtualProtect with PAGE_EXECUTE_WRITECOPY fails on the stand's image), and a test gets
them with `UseOriginal(hd::DirectWritesOf(...))`, which writes the bytes parsed from `sodsp_direct_writes.csv`:
| Site | Change | Effect when loaded |
|---|---|---|
| 0x500392 readBlackBoxData+0x152 | 400 -> 0x400 | Pandora's boxes and events share up to 1024 records (index bits 0..9 full) |
| 0x5010ba readEventData+0x1ba | 400 -> 0x400 | the same limit for events |
| 0x501c56 readMonsterData+0x256 | 4000 -> 0x1000 | up to 4096 monster messages |
| 0x501c74 readMonsterData+0x274 | `and ebx,0xff` -> 0xfff | the message index uses setup bits 19..30 |
| 0x501d2e readMonsterData+0x32e | keep mask 0x87fbffff -> 0xfffbffff | the "does not grow" store keeps bits 27..30 |
| 0x4b8dde loadSignPool+0x6e | movsx -> movzx | the byte sign count is unsigned (0..255) |
| 0x49b970 type_record_shroud::load+0x70 | movsx -> movzx | the shroud record's word count is unsigned |
| 0x49baa2 type_record_shroud::save+0x42 | `jle` -> `je` | a count >= 0x8000 is not skipped; the loop's `movsx` exit test then writes **one** element (the stand's file is then short of count-1 records: emulate) |
| 0x4c5d0b NewSMapHeader::readString+0x3b | `jge` rel32 -> 0 | the `>= 0xffff` length check falls through: such strings are read whole (ours: `ReadString` h3m_io.cpp:33 returns without consuming) |
Ours: `ReadPandora` / `ReadEvent` (`kMaxBlackBoxes`), `ReadMonster` (`kMaxMonsterMessages`, `kMonsterMessageMask`,
`kMonsterNoGrowKeep`) in map/h3m_objects.cpp; `LoadSignPool`; the shroud record in save_game.cpp:617 and its reader;
`ReadString` in map/h3m_io.cpp. Helpers: `mod::SodSpMapLimits()` returning {1024, 4096, 0xfff, 0xfffbffff}. The 12-bit
monster index's consumers (monstersGiveReward, doWanderingMonsterResult) are A3's. Stand: a map with 401+ boxes / 4001+
monster messages, a header string of 65535+ bytes (crafted).

### Does A2 need the X block?
No. Everything SoD_SP adds sits in the game's own fields: the event is element `n-1` of the global timed events (read and
written by our existing TimedEvent code), the extended format is three count widths and the header version, decided by
state the reader can derive (header 0x1f, the event's version). A2 needs: the dialect decided inside the reader, the
event codec, the save-time decision, and SoD_SP's per-game state in `SaveGameState`. X (a chunk after the records) is
only HD+'s tail (H3) and our own future data. Recommendation: drop "X" from A2's prerequisites; keep A2 and H3 apart
(both touch save_game.cpp) but A2 may land first.

### Open questions
1. Policy: should our plain game (rules.sodsp off) still read SoD_SP's extended saves (header 0x1f -> dword counts)? The
   original cannot; the format-compatibility rule suggests yes (read always, write plain). Today `new_game.cpp:230`
   falls back to the HdSodSp dialect: make the header the switch.
2. loadMap's Development test reads the mapInfo version before the read: confirm what the stand's game object holds then
   (the lobby's header for the same map, or the previous map's).
3. convertObject's mask load (0x55d160 / 0x55d2e0) destination; FUN_1003b3c0 (banks) and the four reward helpers'
   exact RNG order: decompile at implementation.
4. The giveExperience switch (cheat vs Tree branch values) from the asm.
5. Locks persisting into later games (option bytes not restored): emulate for the session or reset on leaving? (The
   image keeps them; a test running several saves in one process sees the first save's locks; the test saves lock
   FixPrimaryOverflow = 0, which forces that option off in any option run that loads them.)
6. An old SoD_SP save (event version <= 0x49c) that becomes extended keeps its old event: its dword sign count is read
   back as a byte — a SoD_SP bug to emulate or refuse.

## 4. A3: SoD_SP adventure (EventBug and the SoD_SP-loaded visit / spell / town / hero / army fixes)

Status (2026-12-20): **done** - every item below and the Development artifact-quest pair of 3 (`re/notes/hd_mod.md`
"Block A3"). Found in the port: the town::view refresh belongs in `adv::TownViewEnd` (the AI stand calls it directly);
SoD_SP's artifact-quest dialog tests the dword at type_quest +0x04 (the seer-hut byte and three bytes of heap garbage).
Moved out as planned: initializeCreatures (A5, done), writeMapHeader (A7b), combatManager::main / doTavern / EventBug's
HiHook (B1).

Summary
- Covered: EventBug (2 hooks); 3 adventure spells (skuttleBoat, dimensionDoor, townGate x2); monstersGiveReward /
  doWanderingMonsterResult (12-bit index); creatureBankEvent; the WoG monolith group (randomizeEvents x2, getRandomLith,
  enterLith); six max-movement refresh hooks (doEventAnchor, doEventHero, doEvent, dispatchEvent/Lighthouse,
  town::view, town::createBuilding) plus the two stables already ported; equipArtifact / removeArtifact; splitArmy;
  initializeCreatures (A5); writeMapHeader (A7); combatManager::main (B1); doTavern (B1); SoD_SP's direct writes.
- Surprise 1: the six new "movement record" hooks do NOT write the records +0x1b1/+0x1b9; they write hero +0x49
  (`maxMovement`) = getMobility. Saved field, read by the AI (ai_move.cpp 448/778/925, ai_event.cpp 740/885,
  ai_turn.cpp 800, ai_artifact.cpp 462) and by the boat share, so AI decisions in the same turn can change.
- Surprise 2: EventBug's HiHook 0x4a0c1a acts only with EventBug = **0** and only feeds SoD_SP's heroView HiHook
  0x4e1a70 (UI). The logic is the LoHook 0x4a0c22 alone: it clears the hero's "object under" record (+0x0c/+0x14) when
  that record is a one-time event, single player only. Both hooks are installed unconditionally (injection_map says
  "install condition on the setting": wrong). `Visit::MapEvent` is ported (hd_mod.md "not ported" is stale).
- Surprise 3: SoD_SP's getRandomLith handler tests its *result pointer* against 0x6f (meant: the type), so whirlpools
  are not excluded there (enterLith's test is right). Emulate.
- Surprise 4: dimensionDoor / townGate change the mana charged (cast-time terrain instead of the destination's).
- Surprise 5: no RNG draw is added or removed anywhere in A3; getRandomLith keeps one `Range(1, n)` but over a
  differently ordered list (map scan order) for WoG subtypes > 7.
- Plan corrections: (a) move randomizeEvents 0x4c1313/0x4c140c from A2 to A3 (one feature with getRandomLith/enterLith;
  the saved lith pools change); (b) monstersGiveReward's 12-bit index changes nothing until A2 lands readMonsterData's
  0x1000/0xfff direct writes (A2 is a prerequisite of that item); (c) initializeCreatures 0x42437d -> A5;
  combatManager::main 0x473f5d -> B1 (QuickSpellPanel); doTavern 0x5d84d0 -> B1 (a portrait message code);
  writeMapHeader 0x54a4a2 -> A7 (RMG description text); EventBug's HiHook 0x4a0c1a -> B1 (heroView); (d) the plan's
  doEventTreeOfKnowledge (0x4a65ff) is only the marker of giveExperience's overflow guard (0x4e37b5, a 100-line
  level-table clamp): a separate M item, not specified here; getNewHeroId (0x4bb2a0) is `[other] Development`
  (default 0) and reseeds rand with GetTickCount: not diff-testable, leave out. (e) Size: ~27 logic injections + 5
  direct-write sites => **M-L (~28)**, split holds: part 1 (visits, spells, liths, EventBug: ~20), part 2 (town::view,
  createBuilding, equip/remove, splitArmy, getSpecialTerrain: ~7, S).

Common facts. `FUN_100335b0` around every LoHook handler is SoD_SP's context save/restore (no effect). LoHook context
`param_2[]`: 0 eax, 1 ecx, 2 edx, 3 ebx, 4 esp, 5 ebp, 6 esi, 7 edi, 8 return address. `0x4ce950` =
game::isMultiplayer = our `mod::Multiplayer()`. "Loaded only" = `Options::SodSp::loaded` (`mod::SodSpLoaded()`), no
option byte, single player and multiplayer alike unless stated. All new injection addresses go into
`hdopt::LoadedInjections` (tests/difftest/hd_options.h).

### EventBug (SoD_SP.ini `EventBug`, default 1 in game_logic's SoD_SP.ini; option byte 0x100666a4 = index 28)

1. Identity: SoD_SP option `EventBug` ("Cancel after first visit" event fix), plan `rules.eventBug`, block A3.
   Gate: the LoHook acts only when `!isMultiplayer()`. Map lock: option locks at 0x100666b0+28 apply (as every option).
2. Injections (both installed unconditionally: LoHook at sodsp_all.c line 3607 in the main installer, HiHook at line
   12057 in FUN_10010c10's batch; handlers read the byte at run time):
   - 0x4a0c22 LoHook, advManager::handleMapEvent +0xe2 (GOG 0x4a0ed0), handler 0x100135b0. Logic.
   - 0x4a0c1a HiHook (call site of giveBlackBoxReward, ENG 0x49f700), handler 0x100105e0. UI only (see below).
3. Off (original, GOG handleMapEvent): `giveBlackBoxReward(text, hero, cell, point, human, box);` then
   `if (cell->m_extraInfo & 0x80000) { cell->m_cellFlags &= 0xefff; cell->m_extraInfo = 0; cell->m_typeValue = NOTHING; }`
   The hero's own record of what lies under it (+0x0c type, +0x10 entrance byte, +0x14 setup) is untouched, so when the
   hero (standing on the event) leaves, `restoreCell` puts the one-time event back.
   On (LoHook 0x4a0c22: after giveBlackBoxReward, before the original's `test [cell],0x80000`; returns 1):
   ```
   if (!isMultiplayer() && EventBug && hero->isVisible(+6) != 0
       && hero->objectTypeUnder(+0x0c, int) == 0x1a && (hero->objectBelowSetup(+0x14) & 0x80000)) {
       hero->objectTypeUnder = 0; hero->objectBelowSetup = 0;   // +0x10 (objectBelowFlag) is NOT cleared
   }
   ```
   `hero` = ebx = handleMapEvent's currentHero. Not reached when the guards' battle is lost (the original returns
   first). Consequence to keep: a later `restoreCell` writes type 0, setup 0 and the entrance flag from +0x10 (normally
   1): an empty trigger cell of type 0 remains (pathfinder/moveHero treat it as a trigger with nothing to dispatch).
   HiHook 0x4a0c1a: with EventBug == 0 and a hero, `DAT_1006578c = hero->id` for the duration of giveBlackBoxReward
   (reset to -1 after); SoD_SP's heroView HiHook (0x4e1a70, FUN_10023810, "loaded only (UI)") then writes it into
   `g_currentPlayer->currHeroId` if the hero screen opens during the reward. The reward's dialogs are modal; no logic
   path calls heroView there. Treat as UI (B1); no logic port.
4. Our code: `Visit::MapEvent()` src/h3/adv/object_visit_boxes.cpp:277 (ported), insert after `GiveBlackBoxReward(...)`
   and before the `cell->setup & 0x80000` test. New field `Options::SodSp::eventBug`; helper in options.h:
   `void EventBugClearUnder(game::HeroState& h)` (SodSp(&eventBug) && !Multiplayer() && h.isVisible &&
   h.objectTypeUnder == 0x1a && (h.objectBelowSetup & 0x80000): zero both; NoteChange("EventBug")).
5. Save: hero +0x0c and +0x14 (saved hero record) get 0 instead of the event's type/setup; the cell then never
   regains the event. No format change; loads both ways.
6. RNG: none.
7. Interactions: none at 0x4a0c22 (single LoHook). FixPrimaryOverflow's giveBlackBoxReward hooks run inside the call
   before it (order irrelevant).
8. Stand test: Diff_AiMoveVisits / Diff_AiMoveHero and Diff_E2E_HumanDays, Diff_E2E_AiDays (walks onto events via
   adv_step's mapEvent callback), Diff_ObjectVisits (MapEvent cases), Diff_H3m_Events. The "on" branch needs the
   hero visible on a one-time event cell when handleMapEvent runs; whether ordinary moves reach it (the hero's
   obscureCell before the event) is not established: check `mod::Changes()["EventBug"]` > 0; if 0, a crafted
   Diff_VisitGen target (hero placed on a one-time event cell, isVisible 1, under = 0x1a with bit 19, then
   MapEvent) is needed. Runs `EventBug=0` and `=1`, `mp=1` once (no change expected).
9. Doubt: the natural scenario (when the hero already obscures the event cell during handleMapEvent) is inferred
   from the handler's test, not traced.

### Adventure spells (loaded only): skuttleBoat, dimensionDoor, townGate

1. Identity: loaded fixes, no option, single and multiplayer. Human casts only: these advManager functions are called
   only from advManager::castSpell (the human's spellbook); the AI has its own casting code.
2/3. Injections and behaviour:
   - **0x41d093 LoHook skuttleBoat +0x123** (GOG 0x41cdf0), handler 0x10005040, success branch only (after
     `getBoat(cell->m_extraInfo)`, before `restoreCell`): calls `game::recordHideBoat(boat = edi, 1, caster(esi)->id)`
     (ENG 0x49c1d0 = GOG 0x49c560); returns 1. Off: the scuttled boat leaves no event record. On: one
     `type_record_hide_boat` (0x18 bytes: replay state occupied 1 / hero id; snapshot of the boat) is appended to
     `game.playRecords`, as boarding does (adv_step.cpp:497 `RecordBoat(kHideBoat, index, 1, h.id, 0)`).
   - **0x41d433 LoHook dimensionDoor +0x223** (GOG 0x41d090), handler 0x10004770: `eax = akSpellTraits[8].manaCost
     [level]` (`[[0x687fa8] + 0x460 + level*4]`, level = the function's argument = castSpell's getSpellLevel at cast
     time) and continue at 0x41d444 (`push eax; call removeSpellPoints`), skipping
     `getManaCost(8, 0, getSpecialTerrain())`. Off: cost = max(1, manaCost[getSpellLevel(8, terrain)]) where the
     terrain is the one *after* teleportTo (destination). On: manaCost[level] at the cast-time mastery, no `< 1 -> 1`
     clamp (a 0 in a modded SPTRAITS costs 0). Reached on both branches (teleported or blocked).
   - **0x41d9d4 LoHook townGate +0x4f4** (GOG 0x41d360), handler 0x100047f0, runs just before `teleportTo`: `hero(esi)
     ->useSpell((uint16_t) hero->getManaCost(9, 0, hero->getSpecialTerrain()))` (ENG 0x4e5210, 0x4e54b0, 0x4d9540;
     `movzx eax, ax` on the cost); returns 1.
   - **0x41da12 LoHook townGate +0x532**, handler 0x10004880: continue at 0x41da2b, skipping the original's charge
     after teleportTo. Net: Town Portal's mana is charged at the origin's special terrain (before the teleport), with
     the cost truncated to 16 bits; off: at the destination town's terrain.
4. Our code: `HumanTurn::DimensionDoor` (play/human_turn.cpp ~489-560, `adv::UseSpell(h, kSpellDimensionDoor, ...)` at
   553), `HumanTurn::ScuttleBoat` (589-636), `HumanTurn::TownGate` (748-820, UseSpell at 820). Helpers:
   `std::optional<int32_t> mod::DimensionDoorCost(const SpellTable&, int level)` (loaded: table cost, else nullopt ->
   UseSpell as now); TownGate: when loaded call UseSpell before TeleportTo (cost masked `& 0xffff`) and skip the later
   one; ScuttleBoat: a shared `adv::RecordHideBoat(g, boatIndex, occupied, heroId, player)` (lift Step::RecordBoat out
   of adv_step.cpp) called when `SodSpLoaded()`.
5. Save: the scuttle record is saved (save_game.cpp kRecordHideBoat 0x49aa00): one more record in a SoD_SP-loaded game;
   loads both ways (a plain game replays it to the next human). Mana: hero +0x18 values only.
6. RNG: none (the scuttle chance draw `sRandom(1,100)` and `reseed(0,0)` are unchanged; the record is pushed after the
   draw).
7. Interactions: none at these sites.
8. Stand test: Diff_E2E_HumanSpells (casts through the screen stand; e2e_human.cpp has kDimensionDoor/kTownGate) and
   Diff_MapTownGateWindow; "on" needs a terrain change across the teleport (Magic Plains / Cursed Ground / special
   grounds at the origin or the destination town) — a bias that places the caster on Magic Plains, or a crafted map.
   Scuttle Boat: a human with Scuttle Boat next to a boat (Diff_E2E_HumanSpells), compare playRecords.
9. Doubt: none on semantics (ecx = esi verified in SoD_SP.dll bytes).

### monstersGiveReward / doWanderingMonsterResult: 12-bit custom-monster index (loaded only)

1. Loaded fix, prerequisite A2 (readMonsterData's direct writes 0x501c56 = 0x1000, 0x501c74 = 0xfff, 0x501d2e =
   0xfffbffff make > 256 customised monsters possible).
2. 0x4a67bc LoHook monstersGiveReward +0x1c (GOG 0x4a6b30) and 0x4a73f0 LoHook doWanderingMonsterResult +0x40 (GOG
   0x4a7740), one handler 0x1000cf70, both replace `and eax, 0xff` (returns 0 = skip it).
3. eax = setup >> 19 (the cell's monster setup). Off: index = eax & 0xff. On:
   `index = ((eax & 0xfff) < (int)monsterMessages.size()) ? eax & 0xfff : eax & 0xff` (the vector at game+0x1fbb4,
   0x30-byte records = `g.map.map.objects.monsterMessages`). With <= 256 records the result equals the original's
   (a 12-bit value below the count has bits 27..30 clear), so only A2's extended maps differ. In doWanderingMonsterResult
   the index is only used for a human (as our code).
4. Our code: `Visit::MonstersGiveReward` (adv/object_visit_monsters.cpp:240) and the message read at :463. Helper
   `uint32_t mod::MonsterRecordIndex(uint32_t setup, size_t count)`.
5. Save: none by itself (the record count is A2's format extension).
6. RNG: none. 7. none.
8. Stand test: Diff_VisitGen_MonsterRewards, Diff_ObjectVisits; needs a crafted map with > 256 customised monsters
   and A2's reader; otherwise the option run must show 0 changes.

### creatureBankEvent +0x6a7 (loaded only)

2. 0x4ac157 LoHook (GOG 0x4abdc0), handler 0x100044a0, at the end after the rewards, before
   `cell->m_creatureBankInfo.m_empty = 1` (eax = cell).
3. On: `if (*(int16_t*)(cell + 0x1e) == 0x22 /*HERO*/) advManager::mobilizeCurrHero(0, 0, 0)` (ENG 0x417540 = GOG
   0x4175e0). The original already called `mobilizeCurrHero(0, 0, 1)` after the battle; this second call returns at once
   when `m_curHeroMobile` is set, else sets the hero context of `g_currentPlayer->currHeroId` (or nextHero / nextTown)
   without drawing. Logic-visible only through playerData.currentHero / advManager's mobile flag.
4. `Visit::CreatureBankEvent` adv/object_visit_banks.cpp (MobilizeCurrHero already at :102): add
   `if (SodSpLoaded() && cell->objectType(16-bit) == 0x22) MobilizeCurrHero(ctx, 0, false, false)` before the empty bit.
5. Save: possibly playerData +4 currentHero. 6. RNG: none (nextHero draws none). 8. Diff_VisitGen_Banks,
   Diff_CreatureBanks, Diff_ObjectVisits (compare the hero context). 9. Doubt: when the cell is a hero cell here.

### WoG monolith subtypes > 7 (loaded only, single player): randomizeEvents x2, getRandomLith, enterLith

1. Loaded fix, `!isMultiplayer()` in every handler. Plan put randomizeEvents in A2: keep the four together.
2. - 0x4c1313 LoHook randomizeEvents +0x993 (one-way exit, pool slot 8+subtype) and 0x4c140c +0xa8c (two-way, slot
     subtype), handler 0x10014d30.
   - 0x4cd840 HiHook game::getRandomLith(points, &result, cellType, excluded) entry (GOG 0x4cdb80), handler 0x10015010.
   - 0x56a6d0 HiHook searchArray::enterLith(hero, list, cellType, excluded, &entry, limit, searchType) entry (GOG
     0x56a400), handler 0x10014ec0 (wzx_HW's HiHooks at the same address chain with it; mod.HWrules off: original).
3. Off: randomizeEvents pushes the cell into the pool `slot = (oneWayExit ? 8 : 0) + subtype` with the signed subtype
   unchecked (ours: `PushTeleport`, h3m_randomize.cpp:59/539: 8..15 alias the one-way pools, 16 whirlpools, 17/18
   gates, else not reproduced) and stores the pool index into the cell's setup. The visits read pool `subtype` the
   same way (object_visit_moves.cpp:196).
   On:
   - randomizeEvents: `if (!isMultiplayer() && (int16_t)cell->subtype(+0x22) > 7)` continue at 0x4c1e2f (the next
     cell): not pushed anywhere, setup left as read from the map.
   - getRandomLith: if `!isMultiplayer() && result_ptr != 0x6f` (always true: SoD_SP's slip, it meant cellType) and the
     current player's current hero exists (`getHero(g_currentPlayer->currHeroId)`) and the cell under that hero's
     position has `(int16_t)subtype > 7`: build a list (FUN_10014dc0) by scanning z = 0..underground, y, x (cell index
     order) of every cell `c != heroCell` with the entrance flag (+0x0c & 0x1000) and either
     (`(int16)c.type == cellType && (int16)c.subtype == s`) or (`c.type == 0x22 && hero(c.setup)->objectTypeUnder ==
     cellType && c.subtype == s`); push `((z & 1) << 10 | y & 0x3ff) << 16 | x & 0x3ff`; call the original with
     (list, result, cellType, excluded = -2). Else the original unchanged.
   - enterLith: the same with the entry cell (`*(uint32*)entry` point) instead of the current hero's cell and a correct
     `cellType != 0x6f` test; original called with (hero, list, cellType, -2, entry, limit, searchType).
   Note: the AI's own lith tables (ai_start_turn.cpp:93 reads `g.lists.monolithsTwoWay`) are not hooked: the AI's
   planning does not see subtype > 7 monoliths, only searchArray's path search does.
4. Our code: map/h3m_randomize.cpp (the two monolith cases ~539), adv/object_visit_moves.cpp `Visit::Monolith`/
   `RandomLith` (~186-230), adv/pathfinder.cpp `Search::EnterLith` (~864). Helper
   `std::optional<std::vector<uint32_t>> mod::WogLithList(const map::NewMapGame&, const map::MapCell* source,
   int32_t cellType, int16_t subtype)` returning nullopt when the fix does not apply.
5. Save: the saved lith pools (save_game.cpp:806, game+0x4e67c) lack the subtype > 7 monoliths and those cells keep
   the map's setup. A plain game loading such a save indexes past the pools (original behaviour); our port must read
   it as saved.
6. RNG: getRandomLith keeps one `Range(1, open)` (game RNG); the list's order (map scan) and membership differ, so the
   exit chosen differs. enterLith: none.
7. Interactions: wzx_HW HiHooks at 0x4cd890/0x4cd97a/0x56a6d0 (fc1/fc4 templates; inactive with mod.HWrules off);
   HeroFusion LoHook 0x4cd8d4 (A6) inside the original.
8. Stand test: Diff_VisitGen_LithHeroes, Diff_ObjectVisits, Diff_Pathfinder_Maps / _Synthetic, Diff_NewMap_UserMaps;
   needs a crafted map with monolith subtypes 8+ (WoG templates; or synthetic cells with subtype 8..20) and `mp=1`
   once. 9. Doubt: for the AI, `g_currentPlayer->currHeroId` is assumed to be the moving hero.

### Max-movement refresh hooks (loaded only; hero +0x49 `maxMovement`)

1. Loaded fixes installed with the movement records (re/notes/hd-sodsp-handlers.md called them "movement records";
   they write +0x49, not +0x1b1/+0x1b9). getMobility(sea) = ENG 0x4e4c00 (GOG 0x4e4990), CalcMaxMovement =
   ENG 0x4e5000 (GOG 0x4e4d90) = getMobility of the current boat state. Our `game::CalcMaxMovement` and the
   `Mobility(h, sea, ...)` copy trick in mod/sodsp_movement.cpp.
2/3. | site | handler | what (all return 1 / call the original first) |
   |---|---|---|
   | 0x49e340 LoHook doEventAnchor +0x60 (GOG 0x49e670), the no-Admiral's-Hat branch (`movePoints = 0`) | 0x10004970 | `hero(esi).maxMovement = getMobility(0 /*land*/)`; off: the max stays the sea value until the next refill |
   | 0x4a2470 HiHook doEventHero entry (GOG 0x4a2800) | 0x10004ae0 | before: `other = getHero(cell->setup)`, `same = other && other.owner(+0x22) == visitor.owner`; calls the original; after: `if (humanPlayer && same) other.maxMovement = other.CalcMaxMovement()` |
   | 0x4aa76b LoHook doEvent +0x5b (GOG 0x4aaaa0), after dispatchEvent | 0x100049f0 | `currentHero(edi).maxMovement = CalcMaxMovement()` (human local events only) |
   | 0x4a9173 LoHook dispatchEvent +0x1013 (GOG 0x4a84f0), the Lighthouse's end after `claimMine` (only reached when the lighthouse was not of the local team) | 0x10004c20 | `if (humanPlayer) for id in g_currentPlayer->heroes[0..7]: h = getHero(id); if (h && (h.flags & 0x40000)) h.maxMovement = getMobility(1)` (FUN_10004ba0) |
   | 0x5be69a LoHook town::view +0x8a (GOG 0x5be210), the branch `visitor.owner == g_curWatchPlayer` | 0x10004a70 | `visitor.maxMovement = CalcMaxMovement()` |
   | 0x5bed30 HiHook town::createBuilding entry (GOG 0x5be930) | 0x10004c90 | calls the original; then if the return address is 0x5bf262 (the call in town::buildBuilding), `town.type(+4) == 0` (Castle), building == 17 (Lighthouse) and `town.owner(+1) == g_netLocalGamePos [0x69ccf4]`: FUN_10004ba0 (above, without the human test) |
   | 0x4a5d32 / 0x5bddde stables | 0x10015760 / 0x10015830 | already ported (`mod::RecordStables`, object_visit.cpp:348, town_buy.cpp:149), in LoadedInjections |
4. Our code: `Visit::Anchor` (adv/object_visit_moves.cpp:110; the no-hat `h.movement = 0` is in `Visit::BoatMovement` :41, shared with doEventBoat: apply only on landing), `Visit::Hero`
   (adv/object_visit_heroes.cpp:54), `HumanTurn::DoEvent` (play/human_turn.cpp:1842, after the dispatch),
   `Visit::Lighthouse` (adv/object_visit.cpp:523), `adv::TownViewEnd` (adv/hero_context.cpp:147), `adv::BuildBuilding`
   (adv/town_buy.cpp:203, right after its CreateBuilding call; not game/town_state.cpp's CreateBuilding, which other
   callers use). Helpers in mod/sodsp_movement.h: `bool RefreshMaxMovement(HeroState&, tables, world)` (Calc),
   `bool LandMaxAfterAnchor(HeroState&, ...)`, `bool RefreshBoatHeroesMax(NewMapGame&, int currentPlayer, ...)`;
   false = getMobility not reproduced.
5. Save: hero +0x49 (saved). No format change. 6. RNG: none directly; AI choices reading maxMovement can change later
   draws (Admiral's share in doEventBoat, AI thresholds), so the stand must run them on.
7. Interactions: doEventHero chain: HD+ HiHook (HD_SOD+0x84df0, only with <HD+> = 1) installed first, SoD_SP's
   outermost; HeroFusion LoHook 0x4a251a (A6) inside. AdmiralBugFix (0x49e334) runs in the hat branch of the same
   function (exclusive with 0x49e340).
8. Stand test: Diff_VisitGen_BoatAnchor (AI and human landing without the hat), Diff_AiMoveVisits, Diff_ObjectVisits,
   Diff_E2E_HumanDays / _AiDays / Diff_E2E_NewMapDays (the next-day refill hides the change: compare within the turn),
   Diff_TownBuyBuild (Castle building 17 with a boat hero of the current player), Diff_TownScreen (town::view).
9. Doubt: in single player `g_netLocalGamePos` follows the current player (our comments say so), so the AI's lighthouse
   builds count.

### hero::equipArtifact / removeArtifact (loaded only)

2. 0x4e2ccb LoHook equipArtifact +0x5b (GOG 0x4e2a00), handler 0x10015660 (esi = slot); 0x4e2f67 LoHook removeArtifact
   +0x127 (GOG 0x4e2bd0), handler 0x100156e0 (edx = slot). Installed by FUN_10017860 with the movement records.
3. Each returns 0 for slot 0 (head) or 3 (right hand... index 3 of bodyArtifacts) = skip the store of the slot's second
   dword: equip `bodyArtifacts[slot].extra = artifact.extra`, remove `bodyArtifacts[slot].extra = -1`. Other slots:
   original. The id is still written. Effect only when that dword differs (normally -1 both ways; a map artifact with
   an extra or an earlier value left there). No SoD_SP code reads +0x131/+0x149: purpose unknown.
4. `EquipArtifact` game/hero_state.cpp:154, `RemoveArtifact` game/hero_level.cpp:507: `if (!(SodSpLoaded() && (slot ==
   0 || slot == 3)))` around the extra store. 5. Save: those two dwords (saved). 6. none.
8. Diff_HeroState_Artifacts, Diff_AiEquipArtifacts, Diff_Artifacts (need extra != -1 in slots 0/3: a synthetic case).

### splitArmy +0x36 (loaded only)

2. 0x42dda6 LoHook splitArmy (GOG 0x42dd70), handler 0x10003990, before `idiv ebx` (ebx = limit, movsx short).
3. `if (limit == 0) limit = 1`. Off: integer division by zero (our port refuses: ai_creatures.cpp:519). On: pieces =
   aiValue * count / 1. limit = int16(enemyMaxValue * 5) or int16(enemyMaxValue) (ai_creatures.cpp:587, 631): 0 when
   that value is a multiple of 65536 or 0.
4. `SplitArmy` adv/ai_creatures.cpp:515: `if (limit == 0) { if (!SodSpLoaded()) return nullopt; limit = 1; }`.
5/6. none. 8. Diff_AiArrangeArmyForCombat (diff_ai_enter_town.cpp:429 calls splitArmy directly: add limit 0 cases).

### type_AI_combat_data::initializeCreatures +0x25d -> A5

0x42437d LoHook (GOG 0x424120), handler 0x10003ac0: `if (edi == 0) edi = 1` before `idiv edi`
(`(7 - level + 2*x) / edi`); a division by zero in the quick combat. Belongs to A5 (`ai.quick_combat`,
combat/auto_combat.cpp:598 InitializeCreatures).

### Not logic (move out of A3)

- 0x473f5d combatManager::main +0x55d (handler 0x10006170): single player, if a defence was asked for with
  Ctrl + Z (DAT_10067798, the round in DAT_1006779c) the active stack defends: `action(+0x3c) = 3`. Ported with the
  battle's keys (`SodSpDefend`).
- 0x5d84d0 doTavern +0x210 (handler 0x10010300): before `msg.m_codeY = 6` (the second recruit's portrait) sets
  `msg.m_codeX([ebp-0x2c]) = 11` (WIDGET_SET_IMAGE): with an empty first slot the original sends the portrait as text.
  UI, B1.
- 0x54a4a2 writeMapHeader +0x302 (handler 0x10004f20): `eax = (char)m_townChoices[player] << 2` before
  `mov edi,[eax+0x68277c]`: the description's town name by the chosen town instead of the player index (the retail bug
  homm3-decomp notes). Changes the generated map file's description text: A7 (Diff_RmgGenerateFile with a town choice
  != player index).

### SoD_SP's direct writes that touch A3 (re/patchmap/sodsp_direct_writes.csv; installers 0x1000c820, 0x100050c0;
unconditional, not patcher injections, so the stand's hd::UseOriginal does not undo them)

- movsx -> movzx of the cell's object index (+0x24, ours `MapCell::drawnObject` uint16): with indexes 0..0x7fff and 0xffff
  ("none") all behave as the original; only maps with >= 0x8000 objects differ (original: such an object counts as
  none; SoD_SP: valid if below the count; 0xffff stays none through `== -1` tests or `>= count`).
  - logic, A3: advManager::eraseObj+0xe 0x4aa82e (ours `EraseObj` object_visit_pickups.cpp:159 `int16_t(c.drawnObject)`:
    an object >= 0x8000 is never erased in the original), game::recordEraseObject+0x21 0x49c021 (the record's object
    field, saved: same function, r.erase.object), type_AI_puzzle_tile+0xd6..0xe6 0x52cd26-0x52cd36 (adv/puzzle.cpp:91,
    the AI's grail guess).
  - A2 (map start): game::convertObject+0x12 0x4c9662 (h3m_random.cpp:271 `RefreshMapItemAppearance`, MOVSX),
    NewfullMap::calcCellExtra+0x15..0x3f 0x505c75-0x505c9f (h3m_place.cpp:161, the setup written back into the object).
  - UI: doEventWanderingMonster+0xf 0x4a763f and dispatchEvent+0x12c3 0x4a9423 (advManager+0x218 moving object index,
    ours `movingObjectIndex` adv_step.cpp:322 / adv_draw.cpp), NewmapCell::getTriggerCell+0x3a..0x74 (hover, radar,
    cell adjuster only).
  Helper: `int32_t mod::ObjectIndex(uint16_t raw)` = SodSpLoaded() ? (raw == 0xffff ? -1 : raw) : int16_t(raw).
  Test: a synthetic map with >= 0x8000 objects (Diff_ObjectVisits_Crafted / Diff_VisitGen_Pickups).
- advManager::doEventArena+0xad 0x49e4ed (0x47 -> 0x63): a human's dialog return that is neither choice (0x7809 /
  0x780a) returns without the +2 and without marking the arena visited; the original gives +2 attack (whichStat 0) and
  marks it. Ours `Visit::Arena` (adv/object_visit.cpp:160): needs a dialog answer outside the two choices (crafted
  dialog script in Diff_VisitGen).
- NewmapCell::getSpecialTerrain+0x26 0x4fd496 (0x11 -> 0x0a): a hero cell (0x22, entrance) with setup -1 reads hero 0
  instead of dereferencing NULL (the original crashes). Ours `adv::SpecialTerrain` terrain_cost.cpp:59 refuses
  `setup == 0xFFFFFFFF`: with SodSpLoaded() use heroes[0]. Out-of-range only.
- UI / system, skip: advManager::teleportTo+0x139 0x41dbe9 (blackout computer: the AI's teleport not drawn even when
  the destination is visible: g_completeDrawEnabled only); appCommand+0x68 0x4f8758 (the Help menu does nothing);
  0x41b43b (an epilogue `mov esp,ebp; pop ebp; ret` over HD's nops).
- Format, A2: readMonsterData 0x501c56/0x501c74/0x501d2e, readBlackBoxData/readEventData 0x400, loadSignPool,
  type_record_shroud save/load.

Stand (HD-S1, done 2026-12-19): hd::SnapshotPatches records these sites from sodsp_direct_writes.csv; they are not
in force on the stand (VirtualProtect with PAGE_EXECUTE_WRITECOPY fails there), so an "off" run is the original and the
"on" state of the >= 0x8000 / arena / getSpecialTerrain cases comes from keeping the sites
(`UseOriginal(hd::DirectWritesOf("SoD_SP.loaded"))` or single addresses from `hd::DirectWrites()`).

## 5. A5 / A6: SoD_SP QCoverflow; SoD_SP HeroFusion (+ MovementBugs' Angel Wings half)

Summary
- Covered: QCoverflow (option byte index 35, 0x100666ab; 4 hooks) plus the loaded-only zero-speed guard 0x42437d; HeroFusion
  (index 37, 0x100666ad; 17 hooks of SoD_SP, the Angel Wings condition shared with MovementBugs, and the traits flag).
- **A5 is small, the planned refactor is not needed.** Both QCoverflow hooks on whole functions are SPLICE HiHooks
  (installer FUN_100050c0: `HiHook(0x44a950, type 1 = splice)`, `HiHook(0x426390, 1)`), so they change only the real
  calls: 46 `call 0x44a950` sites in 32 exe functions (scan of the ENG exe; the GOG exe has the same 46 to 0x44ac80).
  Inlined sums in the exe are NOT hooked and must stay raw. Our port already funnels the 46 calls through 5 helpers and
  7 explicit loops (all marked `Inlined here: armyGroup::getAIValue`): about 12 edit points + 3 quick-battle points.
- QCoverflow is a clamp, not 64-bit arithmetic: getAIValue `< 0` -> 0x7ffffe0b (= 0x7fffffff - 500, room for
  valueOfAddingArmy's `+ 500`); the quick-battle total saturates to 0x7fffffff after each stack's add; getAttack `< 0`
  -> 0x7fffffff when the side's total `> 0`; aiValueOfCombat's attacker adjustArmy may not raise any surviving count
  (single player only). Only that last one has the multiplayer gate.
- **HeroFusion is the opposite of "hero merging"** (the map's note is wrong): the ini text is "Two heroes may no longer
  occupy the same tile, trade with each other, or create object copies". It is a set of guards against two heroes ending
  on one cell, plus one global data change: **Border Gate (object 212) becomes landing-blocked** (`akAdvObjectTypeTraits
  [212].m_blocksLanding = 1`, ENG `[0x660428] + 0xd40`). That byte is read by ~12 functions nobody hooks (AI danger
  zones and destination values, the pathfinder's trigger/stop tests, moveHero's return cell, doAdvCommand, the hover
  cursor): hidden logic of the option; three canLand calls are hooked back to the original answer.
- RNG: QCoverflow none directly. HeroFusion: getRandomLith's `random(1, openCount)` gets a smaller range for whirlpools
  with a hero on an exit, or no draw at all (count 0); only the counting loop is hooked (the picking loop is not), so the
  pick is skewed (reproduce as is).
- Save/map format: none for either option (no new bytes). HeroFusion's only save link is SoD_SP's option-lock blob
  (index 37 lockable by the Unleashed editor / saved in the SoD_SP event), which is A2's code.
- **Plan corrections:** A5: drop "needs ArmyAiValue refactor / wait for phase 5"; size ~S (5 + 12 edit points); the
  0x42437d LoHook is a loaded-pack crash guard (speed 0 divisor -> 1), port it with A5 under `Options::SodSp::loaded`
  and add it to `hdopt::LoadedInjections`. A6: does **not** need X (nothing new is saved) and needs A2 only for the lock
  (stub it: effective option = ini value until A2 lands); A6 contains one SoD_SP bug that reads a cell through a
  pointer misused as a `type_point` (0x4b2a5c, address-dependent: cannot be reproduced exactly; see Open questions).
  The "install condition on the setting" on every row of both options is wrong: both installers (FUN_100050c0,
  FUN_1001c840) install unconditionally when the pack loads; the options are read at run time.

### QCoverflow (SoD_SP)

**Identity.** `SoD_SP.ini [options] QCoverflow`, byte 0x10066688 + 35 (0x100666ab; `hdopt::kQcOverflow = 35`). Stand copy
default 1 (`_HD3_Data\Packs\SoD_SP\SoD_SP.ini` line 396). Ini text: "Prevents negative overflows of army strength in
Ai-Ai Quick Combat". Block A5. Proposed field `Options::SodSp::qcOverflow` (rules.qcOverflow). Gate: only 0x4274d4 asks
`game::isMultiplayer` (acts in single player); the other three act in multiplayer too. Lockable by the map's SoD_SP blob
(A2).

**Injections** (all installed by FUN_100050c0 unconditionally):

| ENG | Kind | Original | Handler |
|---|---|---|---|
| 0x44a950 | HiHook splice (type 1) | armyGroup::getAIValue (GOG 0x44ac80) entry | 0x10003ea0 |
| 0x426390 | HiHook splice | type_AI_combat_data::getAttack (GOG 0x426390) entry | 0x10003c40 |
| 0x42443b | HiHook call (type 0) | initializeCreatures +0x31b: `call 0x427780` (m_creatures.push_back(unit)) | 0x10003cc0 |
| 0x4274d4 | HiHook call | aiValueOfCombat +0x1a4: `call 0x424880` (attacker.adjustArmy(1)) | 0x10003d40 |
| 0x42437d | LoHook (loaded only, no option) | initializeCreatures +0x25d: `idiv edi` (inlined getCatagory) | 0x10003ac0 |

**Off (original).** `getAIValue`: `value += akCreatureTypeTraits[type].AI_value * m_numTroops[i]` over the 7 slots with a
type, all 32-bit wrapping (homm3-decomp `armygrp.cpp:722`). initializeCreatures: `unit.m_totalValue = m_value * m_number`
(wrapping), `m_totalCombatValue += unit.m_totalValue; m_creatures.push_back(unit)` (`ai_combat.cpp:228`). getAttack:
`value = (long)(number * value * modifier + value)` per stack (ftol: out of range -> 0x80000000). aiValueOfCombat:
`attacker.adjustArmy(1)` writes each surviving `unit.m_number` into the local army (`ai_combat.cpp:1367`).

**On.**
1. getAIValue (0x10003ea0): `r = original(); if (opt && r < 0) r = 0x7ffffe0b;` No multiplayer gate. Per sum, not per
   stack: each product and the sum still wrap; a sum that wraps twice back to positive is not caught; a hacked
   negative count giving a negative sum becomes 0x7ffffe0b (huge). Empty army 0 stays 0.
2. initializeCreatures +0x31b (0x10003cc0): the hook sits on the push_back after `[this+0x1c] = m_totalCombatValue +=
   unit.m_totalValue`: `if (opt && this->m_totalCombatValue < 0) this->m_totalCombatValue = 0x7fffffff;` then push_back.
   Per stack: once saturated, the next positive add wraps negative again and is saturated again; a negative
   `m_totalValue` (wrapped product or negative count) that drives the running total below 0 also gives 0x7fffffff.
3. getAttack (0x10003c40): `r = original(); if (opt && this->m_totalCombatValue > 0 && r < 0) r = 0x7fffffff;` (the
   total read at call time; it changes during the simulation).
4. aiValueOfCombat +0x1a4 (0x10003d40): `sp = !isMultiplayer() && opt;` (the handler also constructs a throwaway
   armyGroup, 0x44a750, no effect); if sp, save `c[i] = m_currentArmy->m_numTroops[i]` (attacker +0x28 = the local
   army; +0x1c..+0x34); call adjustArmy(1); then for i in 0..6: `if (types[i] != -1 && c[i] < numTroops[i])
   numTroops[i] = c[i]` (signed compare; dismissed slots stay dismissed). Only this call site: doAftermath's
   adjustArmy calls are untouched.
5. 0x42437d (0x10003ac0, no option, every game): bytes `lea eax,[edi+eax*2]; cdq; idiv edi` with edi = speed
   (`traits.speed + speedBonus`): `if (edi == 0) edi = 1`. So a non-shooter of speed 0 gets category `2 * (7 -
   tacticsAdvantage)` (then the `> 4 -> 4` cap and the wall rule) instead of the divide error. Our code refuses there
   (`auto_combat.cpp:663 if (speed == 0) return H3_REFUSED`).

**Our code.** Helper `int32_t mod::QcOverflowArmyValue(int32_t v)` (`SodSp(qcOverflow) && v < 0 ? 0x7ffffe0b : v`, with
`NoteChange`), `mod::QcOverflowTotal(int32_t& total)`, `mod::QcOverflowAttack(int32_t total, int32_t r)`, `bool
mod::QcOverflowKeepCounts()` (`SodSp(qcOverflow) && !Multiplayer()`), and `mod::SodSpLoaded()` for the speed guard.
The 46 exe calls of getAIValue (ENG call site -> exe function -> our site):

| Exe function (ENG fn, calls) | Our site |
|---|---|
| aiValueOfCombat 0x427330 (3) | `combat/auto_combat.cpp` AiValueOfCombat: `ArmyAiValue` x3 (original, left, defendingArmy) |
| valueOfExperience 0x527bf0 (1) | `auto_combat.cpp` ValueOfExperience: `ArmyAiValue` (also reached from `adv/ai_turn.cpp` AiSetHeroBonuses 0x527c40 (1)) |
| aiApproximateStrength(hero) 0x427650 (1), (hero, army) 0x427690 (1) | `adv/object_visit_monsters.cpp:470` (doWanderingMonsterResult: `HeroArmyAiValue`), `ui/screens/thieves_guild.cpp` `ArmyAiValue` (HeroStrength, AiApproximateStrength -> also `quick_views.cpp:468` monsterQuickView; line 209 town army) |
| type_AI_player::purchaseBuilding 0x42ae00 (1) | `adv/ai_end_turn.cpp` the Fortress Glyphs/Blood Obelisk town army loop (~line 272, comment at 374) |
| valueOfAddingArmy 0x42c830 (1) | `adv/ai_creatures.cpp` `AiValue(a)` (line 206, `+ 500`) |
| the 12 artifact getValue functions 0x432560..0x432bd0 (13), angelic alliance 0x433130 (1), undead king cloak 0x4333a0 (2), aiGetValueOfArtifact 0x4336c0 (1) | `adv/ai_artifact.cpp` `HeroArmyAiValue` (lines 127, 285, the lambda at 459, 626; 248 comment) |
| combatMonsterEvent 0x4ac270 (2; the first result is unused) | `adv/object_visit_combat.cpp:546` loop |
| philAI moveHero 0x5266d0 (2) | `adv/ai_move.cpp:1171/1172` `ArmyAiValue` (-> HeroArmyAiValue) |
| type_spellvalue ctor 0x527220 (1) | `combat/ai_spell_value.cpp:132` MakeSpellValue loop (`v.stackValue`) |
| moraleIncreaseValue 0x5281d0, luckIncreaseValue 0x528260, aiValueOfEvent 0x528520 (6), valueOfGenerator, valueOfMoveSource, valueOfPrison, valueOfRallyFlag, valueOfSirens (3), valueOfReinforcing (1 each) | `adv/ai_event.cpp` `ArmyValue` / `HeroArmy` (one place: clamp at the return of `ArmyValue`) |
| aiBribeMonsters 0x528440 (1) | `adv/object_visit_monsters.cpp:358` loop (one type, `unitValue`) |

So: clamp at the return of 5 helpers (`ai_event` ArmyValue, `ai_artifact` HeroArmyAiValue, `auto_combat` ArmyAiValue,
`thieves_guild` ArmyAiValue, `ai_creatures` AiValue) and after 5 loops (ai_end_turn, object_visit_combat,
object_visit_monsters:358, ai_spell_value; ai_move goes through HeroArmyAiValue). Before editing, confirm each helper
is used only for exe calls of getAIValue (grep done: yes for all five). **Do not clamp** sums the exe inlines (not
getAIValue calls): e.g. homm3-decomp `ai_player.cpp:4898` / `:4992` (artifact totals), `seerhut.cpp:1136`,
`ai_creatures.cpp` moraleArmyValue loop, `ExperienceValueOfStack`. Quick battle: `auto_combat.cpp` InitializeCreatures
(`d.total += m.totalValue` -> `QcOverflowTotal(d.total)`), `Attack` (line 521), AiValueOfCombat's `AdjustAiArmy(*attacker)`
(save/compare `localArmy` counts), speed guard at line 663 (`speed == 0 && SodSpLoaded()` -> divisor 1, numerator
computed with 0). `int32` `+=` must be done as `uint32` (no UB).

**Save / map.** None. **RNG.** None directly (decisions change, so later draws follow different paths: both sides must
agree on the values, nothing to seed).

**Interactions.** FastBattleBugs (0x425ad9, 0x4265af) and AINecromancy (0x426ee0/0x426fe4) touch the same quick battle,
independent bytes. SoD_SP's own Advanced Dialogs (FUN_1003a0a0, FUN_1003b5d0: monster preview) call 0x44a950 /
0x427650 and get the clamp: UI, B blocks. No HD+/HD.TE/wzx_HW hook at these five addresses (grep of hdsod_all.c,
hwsod_all.c: none).

**Stand test.** `QCoverflow=0/1` over Diff_AiValueOfEvent, Diff_AiArtifactValue, Diff_AiArtifactEffects, Diff_AiMoveHero,
Diff_AiMoveVisits, Diff_AiDangerGrid, Diff_AiChooseDestination*, Diff_AiPurchaseBuildings*, Diff_AiBuyCreaturesGrid
(valueOfAddingArmy), Diff_CombatAutoResolve, Diff_AiQuickCombatAftermath, Diff_ObjectVisits (combatMonsterEvent,
doWanderingMonsterResult, bribe), Diff_TownThievesGuild, Diff_MapQuickViews. "On" needs sums >= 2^31: a new bias
`H3_HD_ARMY_BIAS` (stand only) that sets some hero/town/monster counts to `0x7fffffff / aiValue + k` (e.g. Azure
Dragon AI value 78845: >= 27237 overflows; a negative count too), and for the speed guard a creature row with speed 0
(the `CreatureStatsAt` past-table rows or a patched row). Pass: identical results both states; the bias run must show
`NoteChange("QCoverflow")`. No stand obstacle (no other hook at these sites; 0x42437d must stay in the image in every
run: add to `LoadedInjections`).

### HeroFusion (SoD_SP)

Status (2026-12-20): **done** (block A6, `re/notes/hd_mod.md` "Block A6"). Differences from the plan below: the
shared object table is not written; `mod::BlocksLanding` gives the session byte (`SodSpSession::fusionTraits`) for type
212 to every reader; the 0x4b2a5c pointer test reads cell (0, 0, 0) (getCell of an invalid point: the record's address
decodes to a valid point only by chance; on the stand a hero at (0, 0, 0) of God Eater III made the image skip the
directions, so "taken as false" was wrong); the stand keeps the start-up write 0x41b79d (its tests rebuild the image's
table) and installs SoD_SP's splitArmy link alone.

**Identity.** `SoD_SP.ini [options] HeroFusion`, byte 0x10066688 + 37 (0x100666ad; `hdopt::kHeroFusion = 37`). Stand
copy default 0 (`Packs\SoD_SP\SoD_SP.ini` line 410; the 1.19.3.15 folder copy has 1). Options-dialog key
`prevent_hero_fusion`. Block A6. Proposed `Options::SodSp::heroFusion`. Most handlers: single player only
(`!isMultiplayer()`); not gated: the traits flag, the three canLand overrides, the shipyard check. Lockable by the map's
SoD_SP blob (A2). Can be toggled in game (SoD_SP's dialog, case 0x151 of FUN_10034xxx, re-applies the flag).

**What it is.** In SoD several paths put two heroes on one cell (a boat built under the visiting hero, whirlpool exits,
prisons, border gates, keyboard flights); then a hero can meet itself (exchange with itself, split a stack onto itself:
creature/artifact copies). HeroFusion guards those paths. State: none of its own; it writes one byte of the exe's
object-type table (not saved).

**Injections** (installer FUN_1001c840, unconditional):

| ENG | Kind | Original | Handler | Behaviour on |
|---|---|---|---|---|
| 0x41b79d | LoHook | InitializeAdvObjectTypeTraitsTable +0xed (start of the enterable-from-north loop) | 0x1001c010 | `if (opt) traits[212].m_blocksLanding = 1` (start-up; never clears) |
| 0x4bfb30 | LoHook | game::newMap entry | 0x1000dee0 | (A2's reset of locks/features/FindMe/quick spells) then `traits[212].m_blocksLanding = (opt != 0)` |
| 0x4beff0 | LoHook | game::loadGame entry | 0x1000e020 | the same |
| 0x4fe541 | HiHook call | NewfullMap::load +0x331 (`call 0x4fcb90` loadTimedEventList) | 0x1001ae80 | A2's event decode; when the SoD_SP event is recognised, after the locks are applied: flag = opt |
| 0x449b60 | HiHook splice | armyGroup::splitArmy (GOG 0x449e90) | 0x1001ba00 | SP && opt && `this == ag && srcIndex == destIndex`: return without the split window |
| 0x4a251a | HiHook call | doEventHero +0xaa: `call heroSwap(currentHero, otherHero)` (humanPlayer branch) | 0x1001ba90 | SP && opt && left == right: skip heroSwap (exchangeSpells already ran; the AI branch aiFriendlyHeroMeeting is not guarded) |
| 0x4a992c | HiHook call | dispatchEvent +0x17cc: `call doEventPrison(hero, cell, point, human)` | 0x1001bb10 | SP && opt && `hero.x == point.x && hero.y == point.y` (z not compared; point x = bits 0-9, y = bits 16-25): skip the prison; if `human`, normalDialog(text, 1, -1 x8...) with SoD_SP's string at 0x10067468 (Lang `prison_fusion`: "{Hero Fusion} is disabled.\nPlease move off the Prison and try again.") |
| 0x49e177 | LoHook | doEventShipyard +0x227 (`jz` after `test boatCell.isTrigger`) | 0x1001bfa0 | opt (no MP gate): h = getHero(g_currentPlayer->currHeroId) (`[[0x69ccfc]+4]`); if h && getCell(h.x,h.y,h.z) == boatCell: jump 0x49e190 (the "cannot build a boat" dialog). The visiting hero is mobilized (off the cell) here, which is why the original lets it buy a boat under itself |
| 0x4cd8d4 | LoHook | getRandomLith +0x94 (first, counting loop: `test [cell+0xd],0x10` of the HERO branch) | 0x1001bbf0 | SP && opt && cellType ([ebp+0x10]) == 111 (whirlpool): jump 0x4cd928 = skip this exit (any exit whose cell type is HERO, any owner, trigger or not) |
| 0x4b25b2 | LoHook | testPossibleDirections +0x552 (`test [destCell+0xd],0x10` of `destCell.type == HERO && isTrigger`; reached only when the type is HERO) | 0x1001bed0 | SP && opt: h = the current player's current hero (not the searching hero); if h in a boat (flags & 0x40000) && destCell.groundSet == 8 (water): occ = getHero(destCell.extraInfo); if occ && occ not in a boat: jump 0x4b2adb (skip this direction) |
| 0x4b2a5c | LoHook (6 bytes `mov edx,[0x660428]`) | testPossibleDirections +0x9fc (the stop decision `traits[type].m_blocksLanding == 0 && type != TOWN`, findpath.cpp:814 area) | 0x1001bc80 | eax = dest type; if type == 212 && opt && SP: if `game[+0x4e364 + destCell.objectIndex(+0x22)] & g_curPlayerBit` (key visited): jump 0x4b2a6d (skip the blocksLanding test: stoppable as before); else if `getCell(<the source pathCell POINTER as a type_point>)->type == HERO`: jump 0x4b2adb (skip direction) [SoD_SP bug, see Open questions]; else continue (blocked by the flag) |
| 0x4817a6 | LoHook | validMove +0x2a6 (`call getMapObject` of `destCell.type == HERO && getMapObject() == SANCTUARY`; ecx = destCell, edi = hero) | 0x1001bd50 | see below; "invalid" = jump 0x481708 (`return 0`) |
| 0x480728 | HiHook call | moveHero +0x828: canLand inside `isFlying(1)` (HERO case) | 0x1001c090 | `r = canLand(); if (opt && getCell(hero.x,y,z).type == 212) r = 1` (no MP gate) |
| 0x48087e | HiHook call | moveHero +0x97e: canLand inside `isFlying(1)` (default case: `blocksLanding && !isFlying(1)`) | 0x1001c090 | same |
| 0x56bb5c | HiHook call | seedPosition +0x44c: canLand inside `isFlying(1)` (`if (isFlying(1) || canWalkOnWater(1)) canStop = 0`) | 0x1001c090 | same; the canWalkOnWater(1) call 0x56bb85 is NOT hooked |
| 0x480158 | LoHook | moveHero +0x258 (minimumTerrainCost's arguments; edx = fly level, ebx = destCell) | 0x1001c7a0 | SP && (MovementBugs \|\| (HeroFusion && destCell.type == HERO)) && hero wears Angel Wings (72): fly level = 3 |
| 0x449b60 (HD+) | HiHook splice | splitArmy | HD_SOD+0x9d780 | not HeroFusion (map row wrong): HD+'s rule, calls the original only when `this.getCreatureTotal() > 1` or (`ag.types[destIndex] != -1` and `ag.getCreatureTotal() > 1`) |
| 0x4bfb30 (HD+) | HiHook splice | newMap | HD_SOD+0x99150 | not HeroFusion: clears HD+'s visited bitmask |

validMove +0x2a6 (0x1001bd50), SP && opt, dest type is HERO (h = mover):
1. h in a boat: occ = getHero(destCell.extraInfo); occ null or occ in a boat -> original (sanctuary test); else
   invalid.
2. h not in a boat and can fly (`flightLevel (+0x112) != -1 || wears Angel Wings`; reachable only with
   `normalMoveOnly = 1`, i.e. the keyboard move advmgr.cpp:1584, because validMove returns 1 earlier for fliers):
   src = cell at h's own position; if src.isBlocked (+0xd bit 0) or groundSet 8 (water) or 9 (rock): invalid.
   `t = src.type; if (t == HERO) { t = h.obscuredType (+0xc); occ = getHero(src.extraInfo); if (occ && occ.m_valid (+6))
   occ->restoreCell(); }` (SIDE EFFECT: the hero shown on src, normally the mover itself, is taken off the map cell:
   `m_valid = 0`, the cell gets the obscured object back; confirmed in the bytes: `mov ecx,eax; call 0x4d7950`);
   `if (traits[t].m_blocksLanding == 0 && h.canLand())` -> original; else invalid.
3. otherwise (no fly) -> original.

**The flag's hidden readers** (traits[212].m_blocksLanding = 1 while opt; not gated by multiplayer): hero::canLand at
the unhooked calls (doAdvCommand's `isFlying(1)`/`canWalkOnWater(1)` 0x407ea6/0x407ed7 -> `play/human_turn.cpp`
CanLand; moveHero's return-cell test 0x480e39 -> `adv_step.cpp:686`; seedPosition's canWalkOnWater 0x56bb85 ->
`pathfinder.cpp` CanFlyOnTile's second use); moveHero's default case (cursor.cpp:577; BORDER_GATE has its own case, so
not reached for 212); testPossibleDirections' push test (findpath.cpp:814 -> `pathfinder.cpp:670`, with the 0x4b2a5c
handler in front); searchArray::enter_trigger's default (search.cpp:454 -> `pathfinder.cpp:903`); aiMarkDangerZones
(ai_player.cpp:2986/3001 -> `ai_move.cpp:96/407..425`); netValueOfLocation (ai_player.cpp:3582/3599 ->
`ai_move.cpp:334/348`); advManager::getNormalCursor (advmgr.cpp:3570 -> `ui/advmap/adv_hover.cpp:1205`, screen only);
RMG (rmg.cpp:950/9098/9833): excluded by `!m_clearedOnVisit` (212 is cleared-on-visit) and the RMG places no gates.

**Our code.** One switch for the flag: `void mod::ApplyHeroFusionTraits(std::vector<game::ObjectTypeTraits>& t)`
(`t[212].cannotEnter = SodSp(heroFusion)`), applied in `game/adventure_data.cpp` LoadObjectTypeTable (start-up, set only
when on), `map/newmap.cpp` NewMap entry, `src/app/new_game.cpp` App::LoadGame entry, the save-event read (A2,
`save/save_read.cpp` ReadFullMap) and the in-game settings toggle; equivalent: `cannotEnter[212] == effective option`
during a game (a per-game copy of the table, since the database table is shared). Then:
- `adv/adv_step.cpp`: `CanLand(h, bool gateLands)` used by FlyingOver at lines 517 (+0x828) and 555 (+0x97e) with the
  override (`SodSp(heroFusion) && Cell(h).objectType == 212 -> true`), not at 686; ValidMove (line 144) the
  +0x2a6 branch (`mod::HeroFusionValidMove`, including restoreCell on the source hero); MinimumCost (line 152):
  `mod::AngelWingsFlyNext(int32_t destType)` = `!Multiplayer() && (SodSp(movementBugs) || (SodSp(heroFusion) &&
  destType == 34))` (NoteChange names the option that decided).
- `adv/pathfinder.cpp` Search::Directions (line 411: the two LoHooks), SeedPosition (line 1190/1245: override only for
  the isFlying(1) CanFlyOnTile call).
- `adv/object_visit.cpp` DoEventShipyard (1063), DispatchEvent's prison case (1026; message text needed from SoD_SP's
  Lang), `adv/object_visit_heroes.cpp` Visit::Hero (24), `adv/object_visit_moves.cpp` Visit::RandomLith (107: first loop
  only), `ui/screens/split_window.cpp` SplitArmy (170).
All are ported functions (map: ported); App::LoadGame is host code.

**Save / map.** No bytes. The option can be locked by a map/save (A2's blob, lock index 37; `!= 2` replaces the ini
value). Our saves, stand saves and plain saves are unaffected both ways.

**RNG.** getRandomLith only (game's `Random(1, n)`): for whirlpools n excludes hero-occupied exits; the second loop
still counts enemy-hero exits, so the drawn index can land on an enemy-hero exit and the last eligible exits are never
picked; n = 0 -> no draw (return 0). No SoD_SP CRT rand.

**Interactions.** MovementBugs (Angel Wings condition shared; `mod::AngelWingsFlyNext` must take the dest type). HD+
splitArmy HiHook (installed with `<HD+> = 1`; SoD_SP was installed later, so its link is outermost: SoD_SP's check
first, then HD+'s, then the original). newMap: SoD_SP LoHook + HD+ HiHook + wzx_HW (+0x29da0), independent. wzx_HW
LoHooks inside getRandomLith (+0x50 0x4cd890, +0x13a 0x4cd97a; HW in-game rules) and SoD_SP's loaded entry HiHook
0x4cd840 (0x10015010: monolith subtypes > 7, single player; it skips whirlpools, so the original body with our LoHook
runs). A2 (locks; the newMap entry handler is shared).

**Stand test.** `HeroFusion=0/1` over Diff_Pathfinder_* (flag + 0x4b25b2/0x4b2a5c/seed), Diff_AiMove*, Diff_AiDangerGrid,
Diff_AiChooseDestination* (flag readers), Diff_ObjectVisits (shipyard, prison, hero, whirlpool), Diff_SplitWindow,
Diff_HeroMeeting / Diff_HeroSwapTrade, Diff_AdvMapControl (keyboard validMove), Diff_AdvMapHover (cursor),
Diff_HeroState_Movement, Diff_NewMap_UserMaps, Diff_LoadGame_UserSaves (flag set on entry). Reachability: border gates
exist in user maps (any map with keymaster tents); the rest needs crafted states: a hero standing on a shipyard's boat
tile, a whirlpool exit holding a hero, a hero on a prison cell, a split of a slot onto itself, a hero meeting itself
(two heroes on one cell, or `cell.extraInfo` = own id), a flier with keyboard move onto a hero. Stand obstacles:
(1) the flag byte is exe data set at start-up from the stand's ini (0): option runs must write
`*(u8*)(*(u32*)0x660428 + 0xd40) = opt` at the start and restore it, since many tests do not pass game::newMap /
loadGame; (2) undo HD+'s splitArmy link and wzx_HW's getRandomLith LoHooks in A6 runs (not modelled); (3) the 0x4b2a5c
pointer bug (below) can make the stand differ in rare cases: log, do not count as failure, or avoid gates whose start
cell analysis hits it.

**Open questions.**
- 0x4b2a5c (FUN_1001bc80): `push [ebp+0xc]; call advManager::getCell` passes the `source` pathCell **reference** (a
  pointer; [ebp+0xc] is never reassigned in testPossibleDirections) as a by-value type_point: the point is decoded from
  the address bits (x = bits 0-9, y = 16-25, z = 26-29, signed), getCell returns cell(0,0,0) when invalid. Not
  reproducible from our side; proposal: treat the test as false (no skip) and accept/log the rare mismatch.
- The validMove restoreCell side effect (keyboard move of a flier onto a hero cell, rejected): the mover stays off its
  cell until it next obscures one; looks like an SoD_SP bug; reproduce as is and confirm on the stand.
- newMap's entry handler resets the locks before the map is read; a map lock of HeroFusion changes the option byte
  later but not the flag (the flag keeps the ini value for that game): A2 to confirm the order.
- The prison message text is taken from the Lang key `prison_fusion` by name match only (the string object 0x10067468
  is filled at run time; its loader was not traced).

## 6. A7: HD.Fix.* RMG / replay fixes, HD.Misc.RenameRandMap (rule half) and HD.SoD's always-on logic hooks

Summary
- Covered: HD.Fix.RMG.StartingHeroInPrison (3 inj.), HD.Fix.Crit.RMG.AnyUnknownErrors (1), HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose (1),
  HD.Misc.RenameRandMap (4 + the HD.TE onBeginGame HiHook 0x58bfb0 that builds the name), and the HD.SoD always-on hooks: townGate (2),
  isLocalHuman, playRecordedEvents (replacement), type_record_erase::replay / type_record_hide_hero::undo, getHeroBoat, setupShipyards +0x13b,
  newMap +0xca, the CreateFileA IAT slot 0x63a108, the ArtMerchantDlg vtable slot 0x643ac4.
- **Surprise 1 (plan correction):** HD.SoD's HiHook 46 on game::playRecordedEvents 0x49d410 (always on, applied with `ApplyInsert(0)`:
  innermost of the HD.SoD / HD+ / HD.Af chain) is a **complete re-implementation that never calls the original**. The original body, and
  with it the AI7DaysExpireLose LoHook at 0x49d5b1 inside it, never runs while HD.SoD is loaded: the option has no observable effect in
  the real HD game. The replacement itself skips **every** record (all classes, undo and replay passes) whose player byte is outside
  0..7, snapshots/restores the whole vision array around the replay, interrupts only on Esc, and guards the context restore.
- **Surprise 2:** StartingHeroInPrison changes the RNG use: `Random::Range(0, n-1)` (no draw when n == 1; the original always draws
  `rand() % n`) and picks the r-th eligible hero **ascending** (the original counts descending): even with no starting hero excluded,
  every prison with n >= 2 gets a different hero. HD's lobby record is a static `int[8]` in BSS (zero at start-up = hero 0 excluded
  when generateToFile runs without the lobby, e.g. Diff_RmgGenerate on the stand).
- **Surprise 3:** our port's App::GenerateRandomMap does not catch `rmg::NotReproduced` at all (the exception would end the program);
  AnyUnknownErrors is the natural "on" path for it (HD's message, result -1, the lobby stays).
- **Surprise 4:** newMap +0xca calls game::clearEventRecords() again after newMap(stream): every record made during newMap (after its own
  clear) is dropped - always on, changes the record block of every save made before the first replay (save impact).
- **Surprise 5:** RenameRandMap writes HD's map name into the .h3m header (map name field, not only the file name): the name contains
  control bytes 0x12/0x01/0x02, the player names, the UTC time (GetSystemTime) and HD's template name (ScenarioMgr): the save's scenario
  name changes; non-deterministic (clock) for the stand.
- Plan's A7 row (9 inj., M): should be (a) StartingHeroInPrison 3 inj. (S/M, Diff_RmgGenerate with the record poked on the stand),
  (b) AnyUnknownErrors 1 inj. (S, no diff test: SEH on real faults only), (c) the HD.SoD playRecordedEvents replacement as the `hd`
  pack's replay rule (M; AI7Days folded into it), (d) RenameRandMap 4+1 inj. (S, clock as input; better with B4 because the name
  needs ScenarioMgr's template list), plus (e) the always-on guards (townGate question, getHeroBoat dummy, setupShipyards restore,
  newMap clear, isLocalHuman NULL) ~ 7 inj. Total ~15 injections, M/L. The erase/hide-hero hooks, 0x63a108 and 0x643ac4 are not A7.

Conventions: ENG addresses; HookContext of patcher_x86 LoHooks = {eax +0, ecx +4, edx +8, ebx +0xc, esp +0x10, ebp +0x14, esi +0x18,
edi +0x1c, return_address +0x20, eflags +0x24}. All four HD.Fix/Misc keys here default 1 (`_HD3_Data/Settings/#default#default.ini`;
HD.SoD's pack defaults also set them to 1, hdsod_all.c ~line 17869); the stand copy's sod.ini does not override them.

### HD.Fix.RMG.StartingHeroInPrison

1. **Identity**: HD.SoD install-time setting `Fix.RMG.StartingHeroInPrison` (variable `HD.Fix.RMG.StartingHeroInPrison`), default 1;
   our `rules.rmgPrisonHero` (plan 3.2), block A7. No multiplayer gate (the lobby record also covers network seats).
2. **Injections**:
   - 0x54b5f0 HiHook (type_random_map_generator::selectPrisonHero entry; GOG 0x54b100), handler HD_SOD 0x01034790. Never calls the
     original. Chain: wzx_HW 0x10029950 is outermost with `<HD+> = 1` (acts only under HW rules fc3, else calls down to HD.SoD's).
   - 0x54c4db LoHook (TRandomMapRequest::generateToFile +0x8b; GOG 0x54bf60+0x8b): right after the generator's constructor call
     (0x538000 ENG = GOG 0x537b10), before the seats loop. Handler 0x010348c0, returns 1.
   - 0x586634 LoHook (TSingleSelectionWindow::generateRandomMap +0x284; GOG 0x5860e0): inside the request's seat loop at
     `mov eax,[eax+0x24]` (townIndex read); eax = CNetPlayerHandlerPlayer* of position i, ecx = i. Handler 0x01034870, returns 1.
3. **Behaviour off** (original, rmg.cpp `selectPrisonHero`):
   ```
   for (hero = (m_mapVersion >= 1 ? 145 : 128) - 1; hero >= 0; --hero) if (!m_disabledHeroes[hero]) ++available;
   if (!available) return -1;
   int selected = rand() % available;                       // one draw whenever available >= 1
   for (hero = count - 1; hero >= 0; --hero) if (!m_disabledHeroes[hero] && --selected < 0) break;
   m_disabledHeroes[hero] = 1; return hero;
   ```
   **Behaviour on**:
   - Lobby (0x01034870), per seat position i = 0..7 while the request is built:
     `record[i] = player->m_heroIndex (+0x20) < 0 ? -1 : player->m_availableHeroes[m_heroIndex] (+0x2c + 4*idx)` (idx unchecked:
     past 15 it reads +0x6c.. of the record: emulate the read). `record` = HD static `int32[8]` at 0x01116ac4 (BSS: **all 0 at
     start-up**, never reset; only this hook writes it). Random-hero seats (-1) exclude nothing.
   - generateToFile (0x010348c0): `excl[156] = {0}` (0x011167e8); `for i in 0..7: if record[i] != -1: excl[record[i]] = 1`
     (index unchecked: a value outside 0..155 other than -1 writes outside HD's array - our port: ignore, note as unreproducible).
   - selectPrisonHero (0x01034790), ECX = generator (+0xf88 = m_disabledHeroes[156], movsx byte != 0):
     ```
     n = 0; for (h = 0; h < 0x9c; ++h) if (!disabled[h] && !excl[h]) ++n;
     if (n > 0) { r = Random::Range(0, n - 1);   // asm: edx = n-1, ecx = 0, call 0x50c7c0
                  for (h = 0; h < 0x9c; ++h) if (!disabled[h] && !excl[h]) { if (r < 1) { disabled[h] = 1; return h; } --r; } }
     return -1;
     ```
     The 0..155 scan instead of 128/145 is harmless: the constructor disables campaign heroes and, by map version, the heroes
     outside RoE/AB (our objects.cpp:261-270), so the candidate set is the same apart from `excl`. ReleaseReservation (GOG 0x533c70)
     clears `disabled[hero]` as before. No hero left: -1 (type_prison_def::generate then makes no object, as now).
4. **Our code**: `Generator::SelectPrisonHero` (src/h3/rmg/placement.cpp:872, ported), `GenerateToFile` (src/h3/rmg/generator.cpp:580;
   the hook sits after `Generator generator(...)`), `LobbyWindow::GenerateRandomMap` (src/h3/ui/menu/lobby.cpp:2529, the seat loop at
   :2579; `LobbyPlayer::heroIndex/availableHeroes` exist, lobby.h:192-195). Proposal: a process-wide `std::array<int32_t,8>
   mod::RmgLobbyHeroes()` (initial {0,...}) written by the lobby; `GeneratorRequest` gets `const std::array<int32_t,8>* startingHeroes`;
   helper `int32_t mod::PrisonHero(const uint8_t* disabled, const uint8_t* excluded, Random& rng)` (or a branch in SelectPrisonHero:
   `if (mod::Rules().rmgPrisonHero) return HdPrisonHero();`).
5. **Save / map format**: the generated .h3m differs (prison heroes; the header's allowed-heroes bitmap since `disabled` differs) - the
   format is unchanged. No save bytes.
6. **RNG**: the game's CRT rand (the generator's `rng`, seeded with time() by the constructor). Off: 1 draw per prison call while
   available >= 1. On: 1 draw while n >= 2, **0 draws when n == 1** (Range(0,0) returns 0 without rand). Same value `rand() % n`, but
   ascending selection and the exclusion: hero choice differs on every prison. The stand needs both generators seeded alike (it already
   is: Diff_RmgGenerate passes the same seed).
7. **Interactions**: wzx_HW HiHook at 0x54b5f0 and its two LoHooks at 0x54c4db / two at 0x586634 (only `<HD+> = 1`, HW rules fc3).
   A1's `mod::SodSpRandFollowsGame` not involved (HD_SOD uses the game's Range here, not its own rand).
8. **Stand test**: Diff_RmgGenerate / Diff_RmgGenerateFile / Diff_RmgLoadGenerated / Diff_E2E_AiGamesRmg (tests/difftest/diff_rmg_generate.cpp,
   diff_object_visit.cpp) call the image's generateToFile 0x54bf60 / generate 0x54c090 directly: the lobby hook never runs there, so the
   image's exclusion = HD's static record as left by earlier tests (zeros at start-up: **hero 0 excluded**; Diff_LobbyRandomMap in the
   same process writes it). The stand must poke `HD_SOD.dll + 0x116ac4` (8 dwords) before each case and hand ours the same record
   (draw random hero ids / -1 there on the HD stand only, `#ifdef H3_HD_STAND`). Pass: identical .h3m stream and RNG trace with the
   injections kept (on) and undone (off). Prisons appear in most templates, so the "on" state is reached on almost every map.
9. **Open**: whether HD's lobby record is also reached by network clients (the hook runs where generateRandomMap runs: the host).

### HD.Fix.Crit.RMG.AnyUnknownErrors

1. **Identity**: `Fix.Crit.RMG.AnyUnknownErrors`, default 1; `rules.rmgErrors`; A7. Install-time.
2. **Injection**: 0x5866f2 HiHook on the call `TRandomMapRequest::generate(path, progress)` (0x54c580 ENG = GOG 0x54c090) at
   generateRandomMap +0x342; handler 0x01039290 (`__except_handler4` frame, scope table 0x0110eb10: filter 0x010392fb, handler 0x01039314).
3. **Off**: the original crashes on an access violation inside the generator. **On**: `result = -1; __try { result = generate(this, path,
   progress); } __except (HD.func.ExceptionFilterRMG(GetExceptionInformation())) { result = -1; [0x6992d0]+0x38 = -1;
   normalDialog(HD text "RMG.UnknownError" (HD.Ini.Txt, default HD.Ini.Txt.En), 1, -1,-1,-1,0,-1,0,-1,0,-1,0); }`. -1 matches no case of
   generateRandomMap's switch: no game message, returns 0, the lobby stays (no map, no game). The filter is a function HD registers
   elsewhere (crash log `HD_CRASH_LOG.TXT`; the text asks to mail it) - its verdict is not in HD_SOD.dll (guess: EXECUTE_HANDLER).
   No C++ unwinding of the generator's frames (leaks; the gz file left open).
4. **Our code**: `App::GenerateRandomMap` (src/app/new_game.cpp:461) / `LobbyWindow::GenerateRandomMap` (lobby.cpp:2529). Today
   `rmg::NotReproduced` (generator.h:37, thrown where the original reads/writes outside memory) is **not caught anywhere** (no
   `catch` in src/app or src/h3/rmg). Proposal: catch it in App::GenerateRandomMap; `rules.rmgErrors` on: return -1 after HD's dialog
   text (content key for "RMG.UnknownError"); off: the existing refusal path (a "not reproduced" dialog) - never terminate.
5. **Save**: none. 6. **RNG**: none (the draws before the fault already happened). 7. **Interactions**: wraps the same generate call
   whose TGzFile path RenameRandMap's 0x54c5b4 replaces.
8. **Stand test**: none meaningful: the SEH fires only on a real fault of the image, while our NotReproduced spots include silent
   out-of-range accesses that never fault. Classify as a crash guard (UI path), verify by a unit test of the lobby result (-1 => no
   dialog of the switch, lobby stays). 9. **Open**: the filter's return value (HD3 module).

### HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose and HD.SoD's playRecordedEvents replacement

1. **Identity**: `Fix.Crit.ReplayTurn.AI7DaysExpireLose`, default 1 (`rules.ai7Days`); installer `cmp [HD.Fix.Crit.ReplayTurn.
   AI7DaysExpireLose],1; jne` at HD_SOD ~0x0103cdad (installer 0x0103c0b0, not decompiled: read from bytes). The replacement (HiHook 46) is unconditional (no setting).
2. **Injections**: 0x49d5b1 LoHook (game::playRecordedEvents +0x1a1, GOG 0x49d7a0), handler 0x01037c60. 0x49d410 HiHook 46 (entry),
   handler 0x0103ba80 -> body 0x0104a2a0 (undo loop 0x0101ba60, replay loop 0x0103bb50). Chain at 0x49d410 (patcher dump): HD.SoD 46
   innermost (`ApplyInsert(0)`), HD+ 1712 (only `<HD+> = 1`), HD.Af 1625 outermost (0x01004890: sets HD.Af.ReplayingTurn, calls down,
   then advManager 0x417380 refresh + HD.Af.Fixed).
3. **The LoHook alone** (as if the original body ran): the hooked 6 bytes are `push eax; mov edx,[ecx]; call [edx+0x10]` (record->replay
   (draw)). Handler: `vt4 = record->vtbl[4]; if ((vt4 != 0x49a3c0 && vt4 != 0x49b1c0 && vt4 != 0x49b460) || (0 <= (int8)record[4] < 8))
   vt4(record, draw); return 0;` - i.e. type_record_move_hero::replay (GOG 0x49a7c0), type_record_hide_hero::replay (GOG 0x49b570) and
   type_record_show_hero::replay (GOG 0x49b800) are skipped when their m_playerId (+4) is outside 0..7 (those three call the inlined
   setPlayer(m_playerId): `g_currentPlayer = &m_players[id]` out of range -> crash). Teleport (GOG 0x49a9c0) also calls setPlayer but is
   NOT in HD's list. Original: unchecked (crash / garbage). Ours: `SetPlayer` refuses ("setPlayer: a player outside 0..7",
   event_replay.cpp:71) -> PlayRecordedEvents returns kNotReproduced.
   **But in real HD this LoHook is dead**: HiHook 46 replaces the whole function and never calls the original (FUN_0103ba80 has no
   call through the hook's original; it ends with `ret 8` after FUN_0104a2a0).
   **The replacement (always on)**, in order (ENG addresses; GOG in brackets):
   1. If `HD.Af.RepareFunc` set: `HD.Af.ReplayingTurn = 1`.
   2. `size = g_mapWidth[0x6783c8] * 2 * g_mapHeight[0x6783cc] * (twoLevels[game+0x1fc48] + 1)`; `copy = operator new(size)`;
      `memcpy(copy, g_mapExtra[0x698a48], size)` - a snapshot of the vision words before anything.
   3. `saved = g_netLocalGamePos [0x69ccf4]`; g_completeDrawMessageBypass [0x696a54] = 1.
   4. Context: `hero = player->m_currHeroId (+4) >= 0 ? &heroes[id] : NULL`; `town = player->m_currTownId (+0x3f, int8) >= 0 ? town :
      NULL`; if both NULL: `numHeroes (+1, int8) >= 1 ? hero = heroes[m_heroes[0] (+8)] : (townIds[0] (+0x40, int8) >= 0 ? town : NULL)`.
      Differs from the original only for ids < -1 (original: getCurrHero / getTown with the bad id; ours refuses "a town slot below -1").
   5. Undo loop (0x0101ba60): `for i = count-1 .. 0: if ((uint8)rec[i]->player < 8) rec[i]->undo();` (all classes).
   6. completeDraw(0) [0x40f7d0], updateScreen(0,0) [0x40f1d0]; walk speed [0x6987a8] clamped to 4; blackout [0x6987e0] = 0.
   7. Replay loop (0x0103bb50): `interrupted = 0; for j: { if ((uint8)rec[j]->player < 8) rec[j]->replay(!interrupted &&
      (int8)rec[j]->player != saved); getEvent [0x4ec660, GOG 0x4ec590](&msg); if (msg.id == 1 /*KEY_DOWN*/ && msg.sub == 1 /*Esc*/)
      interrupted = 1; if (!interrupted) process1WindowsMessage [0x4f8640, GOG 0x4f7fb0](); }`. Original: interrupts on KEY_DOWN (any
      key), LBUTTON_DOWN, RBUTTON_DOWN, WIDGET; calls process1WindowsMessage only for another non-NONE message.
   8. `memcpy(g_mapExtra, copy, size); delete copy` - **the vision array returns to its pre-replay state** (normally equal to the
      original's undo+replay result; differs whenever records were skipped or a replay is not symmetric).
   9. bypass = 0, g_completeDrawEnabled [0x698a10] = 1; inline setPlayer(saved) (deactivateCurrTown/Hero [0x4174d0/0x417500](0) if the
      local pos changed; g_currentPlayer, g_curPlayerBit); setHeroContext [0x417a80](hero->id, 0, 0, 1); setTownContext [0x417790]
      (town->id, 0, 1); walk speed and blackout restored; completeDraw / updateScreen; then HD.Af's repair function if set.
4. **Our code**: `PlayRecordedEvents`, `UndoRecord`, `ReplayRecord`, `SetPlayer` (src/h3/adv/event_replay.cpp:453, :413, :387, :71).
   Proposal: `bool mod::ReplaySkips(uint8_t player)` = `pack HD loaded && player >= 8` used in both loops; `mod::ReplaySnapshotVision`
   (copy/restore of `tileVision` around the loops); the Esc-only interrupt and the per-record processMessage go through the host
   callbacks (`w.getEvent` must return the key code too). `rules.ai7Days` alone (the three classes, replay only) only for a stand run
   that keeps 0x49d5b1 but undoes 46; in the game it is subsumed by the pack rule.
5. **Save**: no bytes read/written by the hooks; the vision array (saved in every game) can differ after the replay when records were
   skipped; the records themselves are untouched (they are cleared later as before).
6. **RNG**: none in the hooks; a skipped replay skips any draw that replay would make (none of the 12 classes draws, as ported).
7. **Interactions**: HD.Af (replay-own-turn button, `HD.UI.ReplayOwnTurn`=1) calls 0x49d410 too (a key-0x40 handler, hdsod_all.c line 10572);
   HD+ 1712; the always-on logging hooks 0x49aec0 / 0x49b2d0 (below) and the restore/obscure guards 0x4d7950 / 0x4d7840.
8. **Stand test**: the E2E games replay at each human turn: Diff_E2E_HumanDays / HumanSpells / NetDays / AiDays (E2eGames,
   diff_object_visit.cpp:9065 calls the image's 0x49d410 through the chain), Diff_CrashProbe_NullRecords, Diff_LoadGame_PoisonedRecords;
   Diff_AdvOptionsWrappers only traps 0x49d7a0. Diff_RecordedDialogs is not a replay diff (ours only, the dialog screen). Obstacle:
   E2eGames patches getEvent / processMessage *inside the original body* (0x49d410..+0x2c1); HD's replacement calls 0x4ec660 / 0x4f8640
   from HD_SOD.dll: trap them at the function entries instead, and give the getEvent stub a key code (Esc = 1). Out-of-range players need
   a crafted record (hex-edited save, `H3_HD_*` bias in the stand's record generator). Pass: same world, vision, screens count.
9. **Open**: how a real game produces a record with player outside 0..7 (the option name suggests the AI's 7-days-without-town loss;
   not traced); whether HD+'s 1712 handler calls down (read with HD+).

### HD.Misc.RenameRandMap (rule half: the map's name and file)

1. **Identity**: HD.TE install-time `Misc.RenameRandMap`, default 1 (`#default#default.ini`); interface.renameRandomMap (B4) + A7.
2. **Injections** (installer HD_SOD ~0x010bd1a0, under `HD.Misc.RenameRandMap != 0`): 0x54a24d and 0x54a25d Patch (WriteDword
   &0x01119fc8) in writeMapHeader +0xad/+0xbd (GOG 0x549cb0): the operands of `mov edi,0x682950` and `push 0x682950` ("Random Map",
   the map name string's strlen and write) -> HD's map name buffer. 0x54c5b4 HiHook (generate +0x34, the TGzFile ctor 0x4d6eb0 call),
   handler 0x010bd3f0: the path becomes `sprintf("%s\\random_maps\\%s.h3m", HD.Dir.Game, name)` (the caller's path ignored, mode kept).
   0x58c057 HiHook (onBeginGame +0xa7, the getHeader 0x583440 call), handler 0x010bd460: the file name argument becomes `"%s.h3m"`
   (name). Not in the row but required: HD.TE's always-on onBeginGame HiHook 0x58bfb0 (handler 0x010c4440) calls the name builder
   0x010bccf0 when the window's +0x37f (random map chosen) is set.
3. **Off**: name "Random Map" in the header; file `random_maps\<getRandomMapName()>` (the original's rotating slot names).
   **On** (0x010bccf0; two streams, s1 = file name, s2 = map name):
   - `s2 << '\x12'`.
   - single player (`[0x69959c] == 0 && [0x698a40] != 3`): `s1 << name0; s2 << '\x01' << name0` with name0 = the string at 0x698867
     (the local player's name); otherwise for each lobby record i = 0..7 (`[0x69fc44]+0x1064 + i*0x7c`) with `+0 != 0` (human):
     `s1 << (first ? "" : ",") << rec+4 (name); s2 << '\x01' << rec+4`.
   - `date = sprintf("%.4u.%.2u.%.2u %.2u;%.2u", GetSystemTime: year, month, day, hour, minute)` (UTC).
   - `s1 << " " << date << " " << tmpl; s2 << '\x02' << date << '\x02' << tmpl` where tmpl = HD's template list entry
     `[0x020bb24c][DAT_01119dac]` (ScenarioMgr's chosen rmg template; index 0 = default).
   - file name buffer 0x01119db8 = s1, then `"*/:<>?\|` -> `_` (0x0104d5b0); map name buffer 0x01119fc8 = s2 (unsanitised).
4. **Our code**: `Generator::WriteMapHeader` (generator.cpp:202: `w.String("Random Map")`), `GenerateRandomMap` (generator.cpp:589,
   the path), `LobbyWindow::OnBeginGame` (lobby.cpp, getHeader's name), `LobbyWindow::GetRandomMapName`. Proposal: a
   `mod::RandomMapName(clock, players, template)` returning {file, header}; GeneratorRequest gets `std::string mapName`. The header
   length changes the description's stack-overrun limit nowhere (the name is written separately).
5. **Save / map**: the .h3m header's name field = s2 (length-prefixed string: compatible both ways); every save of the game carries it
   as the scenario name. The file lives in HD.Dir.Game\random_maps (absolute) instead of the relative user folder.
6. **RNG**: none. 7. **Interactions**: needs ScenarioMgr's template list (B4) for `tmpl`; the HD.File.RMG redirect (0x63a108 /
   0x01014420) uses the same index.
8. **Stand test**: Diff_RmgGenerateFile / Diff_LobbyRandomMap could compare the header bytes only with GetSystemTime trapped (HD_SOD
   imports it: patch its IAT entry on the stand) and the player names/template fixed. 9. **Open**: the exact s2 separators are read
   from the call arguments (`operator<<(ostream&, char)` with 0x12 / 1 / 2); confirm by one stand run.

### HD.SoD always-on: townGate's Town Portal confirmation

1. No setting (pack behaviour, HD.SoD). Installer HD_SOD 0x0103c3c0.. unconditional.
2. 0x41d4e0 LoHook (advManager::townGate entry, GOG 0x41d360) and 0x41d98b LoHook (+0x4ab), one handler 0x01037b20 telling them apart
   by the hook address. Entry: `level = [esp+4]` saved in 0x020bb30c. +0x4ab is the jump target after the "town occupied" check, just
   before `teleportTo(who, destination->getLocation(), ...)` (edi = destination town).
3. Off: no question. On: `if (level < 2 /*signed*/) { text = sprintf(HD text "TownPortalConfirmation" (#en: "Do you really want to
   teleport to {%s}?"), town->m_name.c_str() (+0xc8)); [0x6992d0]+0x38 = -1; normalDialog(text, 2 /*question*/, -1,-1,-1,0,-1,0,-1,0,
   -1,0); if ([0x6992d0]+0x38 != 0x7805 /*OK*/) jump 0x41da95 (the epilogue): nothing happens - no teleport, no giveSpells, no
   movement or mana spent, no artifact-transport check. }` No isLocalHuman test (townGate is reached only by the local human's
   castSpell; the AI teleports through its own path, ai_player.cpp:4036).
4. Ours: `HumanTurn::TownGate` (src/h3/play/human_turn.cpp:749): insert after the visitingHero check (:799) and before TeleportTo
   (:805): `if (mod::Pack().hd && level < 2 && !c.confirmTownPortal(townName)) return 0;` (a SpellWindows callback; the stand answers it).
5. Save: none directly (a cancelled cast leaves the hero's mana/movement). 6. RNG: none. 7. HD.UI.Ext.TownPortalDlg (=1) is the
   expert-level window (separate). wzx_HW 0x41d4e0 HiHook (HW rules only).
8. Stand: Diff_E2E_HumanSpells (E2eGames(true, true)). Obstacle: the question is a direct call of normalDialog 0x4f6c00 from HD_SOD:
   trap 0x4f6c00 at its entry and set [0x6992d0]+0x38 to the answer the test chose (both answers). Undone in option runs unless kept.

### HD.SoD always-on: playerData::isLocalHuman NULL guard

0x4baa40 HiHook (GOG 0x4bad80), handler 0x0103b9e0: `if (this == NULL) { log "IsHumanAndOnThisComputer(NULL) from %X" if
HD.Func.LOG_WRITE; return 0; } return original(this);`. Crash guard. Ours: `IsLocalHuman` (src/h3/adv/adv_manager.cpp:35) already
returns false for players outside 0..7; the callers that would pass NULL (`game::getPlayer(-1)`-style) must return false instead of a
refusal when the pack is loaded. No save/RNG. Injection-map kind `option_branch` is wrong: a guard.

### HD.SoD always-on: game::getHeroBoat dummy boat

0x4ce5c0 HiHook (GOG 0x4ce900), handler 0x010486a0: `b = original(hero, occupied); if (occupied && !b) { if (!dummy) dummy =
operator new(0x28) zeroed with byte +0x24 = 1; b = dummy; } return b;` - one static dummy for the process (active +0x18 = 0, hero
+0x20 = 0, x/y/z 0), modified by callers and kept between calls. Ours: two inlined `getHeroBoat(id, 1)` refuse on NULL: adv_step.cpp:461
(disembarking at an anchor point: HD then moves the dummy to the hero's cell, `ObscureCell` of the dummy writes a boat into the cell -
a map change that is saved) and ownership.cpp:271 (hero removed while in a boat: HD only clears the dummy's active and the hero's boat
flag). Proposal: `map::Boat* mod::HeroBoatOrDummy()` with a per-game dummy. Stand: a hacked save (boat flag without a boat).

### HD.SoD always-on: game::setupShipyards +0x13b (restoreCell of an out-of-map hero)

0x4bc92b LoHook (GOG 0x4bcb30 + 0x13b; the hooked call is `ecx = hero or NULL; call 0x4d7950 restoreCell`), handler **0x01048370**
(the map lacks it; installed via getter 0x01048570). `if (ecx && hero's m_obscuredLocation (+7, packed x:10 y:10 z:4) is outside
the map) { log; hero->m_valid (+6) = 0; cell(esi)->m_type (+0x1e) = m_obscuredType (+0xc); cell+0xc bit 12 = m_wasTrigger (+0x10)&1;
cell->m_extraInfo (+0) = m_extraInfo (+0x14); if (type == 98 /*town*/ && extraInfo != -1) towns[extraInfo].visitingHero (+0x10) = -1;
return 0 /*skip the call*/; } return 1;` - the current cell is restored instead of the out-of-range one, without testing m_valid and
m_wasTrigger. game::load path (save loading). Ours: the Shipyards pass in src/h3/save/load_game.cpp:186 (refuses today, presumably).
Save: the loaded cells differ from the original's UB. Related always-on guards (not in this list): 0x4d7950 restoreCell HiHook (69,
handler 0x01048b30: out-of-map location -> skip) and 0x4d7840 obscureCell HiHook (73, 0x01048cb0: out-of-map -> skip): the map
marks them `render`; they are logic guards.

### HD.SoD always-on: game::newMap +0xca clearEventRecords

0x4c02aa LoHook (newMap(path) GOG 0x4c0520 + 0xca, right after `newMap(&file, faces, NULL, version)` returned, before the TGzFile
destructor), handler 0x0103bd00: `game::clearEventRecords()` (0x49d2a0 ENG = GOG 0x49d630: delete every record, clear the vector).
The original clears them inside newMap(stream) before processRandomObjects etc.; records pushed later in newMap (processOnMapTowns,
createTownHeroes...: our `NewMapRecords`, play/game_state.cpp:205) are dropped by HD. Ours: `App::NewMapWith` (src/app/new_game.cpp:122,
after `h3::map::NewMap`; the GF-IO-26 poisoned-block check then sees 0 records). Save impact: the records block of any save before
the first replay; the first replay at the human's turn has nothing from newMap. Campaign scenarios go through the other newMap path?
(campaign.cpp also calls the stream overload - check).

### Not A7 logic

- 0x49aec0 (type_record_erase::replay, GOG 0x49b280) and 0x49b2d0 (type_record_hide_hero::undo; ours `UndoHideHero`,
  event_replay.cpp:235 - the map says "not ported"): HiHooks 72/71, handlers 0x01048c70 / 0x01048c30: `last_replay_owner
  (0x01114a3c) = (uint8)record->player; return original(...)` - only for the log text of the obscure/restore guards. No effect.
- 0x63a108: CreateFileA IAT slot (handler 0x010141a0): `rmg.txt` with `HD.File.RMG` set (ScenarioMgr template, B4); for callers
  0x598547 / 0x598987 a retry in `HD.Dir\CD Data\`; OPEN_EXISTING through HD's file redirector. Content/file source (B4 / resources).
- 0x643ac4 (HD.UI.Ext.ArtMerchantDlg vtable slot, handler 0x01036430): restores the merchant dialog's swapped list (+0x175/+0x179 of
  [0x6aaae0]) saved by the dialog's backpack mode before the original slot runs: part of ArtMerchantDlg's backpack selling (B block);
  no logic of its own.

## 7. Part 2 (not started): HD+, wzx_HW, HD.TE

Waiting for the decision (section 1). wzx_HW and HD.TE's tournament / timer / chat parts stay summaries.

## 8. Decisions taken (decision, 2026-12-16)

- **HD+, wzx_HW and HD.TE's tournament parts are deferred** (online lobby, tournament rules, turn timer, chat, hot
  seat): not researched or planned until they are taken up again. Groups A-D go on without them (section 7 stays a
  summary). HD.TE's UI parts (B blocks) and its RMG options are not affected.
- **SoD_SP bugs that are reproducible are reproduced** in the SoD_SP state (the 48+ seer off-by-one, the validMove
  restoreCell side effect, the shroud record's one-element write, the old event's byte count read back, ...). The one
  address-dependent bug, HeroFusion's 0x4b2a5c (a pathCell pointer decoded as a point), cannot be reproduced: our side
  treats the test as false and the stand logs a mismatch there as a known divergence, not a failure. The same holds for
  HD's address-dependent drawBolt stray write (section 9, item 1).
- **SoD_SP's map locks act for the whole session**, as SoD_SP does: a map's locks overwrite the option bytes and stay
  until the program ends (leaving the game or loading another one does not restore them). Our per-session SoD_SP state
  keeps them; the stand's per-game state helper (task HD-S2) can reset them between test cases or keep them to test
  exactly this. Open question 3.5 is closed by this.

## 9. R-LEFT: the research leftovers closed (task HD-R-LEFT, 2026-12-16)

Static research (asm read in own copies of `re\ghidra` and the HD stand's Ghidra project); no `src/` change, no test run.
The injection map rows are in `re/patchmap/injection_overrides.csv` section "R-LEFT".

**1. drawBolt at high resolution: no RNG change.** HiRezCore's LoHooks 0x5a5a02 / 0x5a5a88 / 0x5a5cbb / 0x5a5cdc
(handlers HD_SOD 010205d0, 010206b0 x2, 01020790) are identical apart from the colour register (ebx, ecx, ecx, edx):
they write that colour at `(edi + [0x01116b3c]) * bpp + (esi + [0x01116afc]) * pitch` of the screen bitmap (16 or 32
bpp by byte 0x5fa22b) and return 0 (skip the original store). edi / esi are the pixel x / y after drawBolt's own clamp
(0x5a57f1..0x5a5827: 0..799, 0..555) and its in-field test (0x5a5881..0x5a58a3: < 800, < 556); `Range(7, 12)` at
0x5a5788 and every other draw sit outside the hooks, and HD patches no byte of drawBolt or addBolt. So the bolt is the
800x556 field translated by the combat window offset, with the original's draw count and order. doBolt's HiHook
0x5a615a (010140a0) only shifts updateScreen's rectangle (0x603190). Spec consequence: none for the logic; C4 draws the
bolt into the translated field and keeps the clamp at 799 / 555 (no stand RNG test needed beyond C4's planned RNG trace).
Side finding (HD bug): the hook at 0x5a5a88 covers 5 bytes (`add edx,edi; mov eax,[eax+0x30]`), so after the skip the
original `mov [eax+edx*2],cx` at 0x5a5a8d still runs with eax = the screen bitmap object and edx = y * 800: a stray
16-bit write at object + y * 1600 for the colour cases that reach 0x5a5a10. Address-dependent heap damage: not
reproduced, logged as a divergence (section 8).

**2. The adventure view's size and logic.** Readers of the view geometry (the radar origin advManager +0xe4, the view
centre origin + (9, 8), the view's 19 x 17 / 28 x 15 extra tiles, the screen width / height constants), each with what
HiRezCore does to it:

| Reader | What it does with the view | Class |
|---|---|---|
| matchPuzzle 0x52d3f0 (ours `adv/puzzle.cpp` Match) | the AI's grail estimate = matched origin + (9, 8); HD rewrites the bytes at 0x52d882 / 0x52d89f to the view's centre offsets (23 / 15 at 1707x1067) and the board's origin through getPuzzleOrigin, which aiAttemptPuzzleGuess calls (0x52cfd9; the next row); the 19 x 17 board stays | **logic (AI)** |
| getPuzzleOrigin 0x4ce730 (ours `PuzzleOrigin`) | -9 / -8 -> -23 / -15: the puzzle window's board origin; sRand and the two `Range(-2, 2)` draws unchanged; the AI's guess calls it (0x52cfd9) | screen, AI |
| setInitialMapOrigin, doAdvCommand, advManager::main, moveHero, animateMove, handleStopOnTrigger, teleportTo, mobilize paths (all `- 9 / - 8` -> `- 23 / - 15`) | the view origin around a hero / town | screen (the origin is not saved and not sent) |
| adv_step / setInitialMapOrigin's centre cell (origin + (9, 8)) | the terrain music and the environment sounds' origin | host effect (sound) |
| type_cell_adjuster 0x40af10 (centre cell lifts the current hero) | hover / cursor over the view centre | input |
| summonBoat's 19 x 17 test (-> 47 x 32) | fizzle of the boat's old cell only when in view | screen |
| doEvent* / eraseAndFizzle / fizzleCenter rectangles (192 / 160 -> 640 / 400), drawCursor clips | the fizzle and cursor areas | screen |
| processRadarSelect, screenScroll margins, mouse coordinates (processCombatMsg / adventure input hooks) | clicks to cells | input |
| CAdvMgrNetMsgHandler / CSwapMgrNetMsgHandler, game::waitForPlayer / receiveSaveGame / doNewTurn | window placement (800 / 600 -> W / H) | screen |
| skuttleBoat / dimensionDoor HiHooks (HD_SOD 010161f0 / 01016220) | bracket the call with `HD.DimDoor.ShowRect` 1 / 0 | screen |

completeDrawEnabled (whether a computer's move is shown, which gates FizzleCenterSound's draw) comes from the local
team's visibility bits (SeenAround), never from the view; the radar origin is not in the save or any network message.
**Only the grail guess is logic** (corrected 2026-12-23: the board's origin moves too, 0x4ce744 / 0x4ce762 are called by
the guess, so four constants take part, not two; ported so, Diff_AiPuzzleGuess): with HiRezCore at any resolution above 800x600 the AI guesses the grail (extra columns /
2, extra rows / 2) cells away from its match and then searches +-2 around that. Spec: rule under
`graphics.hdInterface`, value = the layout's view centre offset (9 + (viewTilesX - 19) / 2 style, exactly the byte HD
writes, taken from C1's layout data); our Match adds that offset instead of 9 / 8 for the result only (the rectangle
bounds keep 9 / 8, as HD leaves them). The AI runs on the host, so a network game stays consistent; a replay or a
save continued at another resolution plays the AI differently (HD does the same). Stand test: Diff_AiPuzzleGuess with
the stand at 1024x768 and 1707x1067 (HiRezCore 1) and ours with the same offsets.

**3. The HD.SoD UI leftovers.**
- FUN_01029b90 (TSwapWindow ctor HiHook, 26 KB): widget construction only - trade3.pcx / HD_TStat.pcx, 7 + 7 "move one
  stack" arrows (mov1rm / mov1lm), the army / artifact transfer and exchange buttons (SwCMR, SwXCh, SwCML, SwAMR_M,
  SwAML_M), two backpack buttons, primary / secondary skill icons, 64 artifact icons per side, the flag buttons; calls
  only the dialog primitives (H3DlgPcx / Def / DefButton / Text / Edit ::Create, AddItem), game::getPlayerID and the
  original updateArrows (0x5ae780). **Screen** (B5 part 2 / C4 layout).
- FUN_01030860 (swapManager::main HiHook, 13 KB): a switch over the clicked id (0x190..0x1f6, 0x1f40 / 0x1f41) with
  Ctrl / Shift / Alt read by GetAsyncKeyState. State changes only through the original primitives: hero::canPlaceArtifact,
  giveArtifact, removeArtifact, giveBackpackArtifact, removeBackpackArtifact; HD's QAM helpers (010c8ab0, 010c8be0,
  010c8c90, 010c9680, 010c9b20, 010ca180), the artifact menu (01010ea0), the backpack window (01034120), a free-slot
  finder (01030630: slots 0..12 and, with game+0x1f698 >= 2 i.e. SoD, slot 18). Every state-changing branch ends in
  010304e0 = updateSlots(0), updateSlots(1), 0x5ae900, **sendHeroUpdate (0x5aff80)**, update (0x5b1200), redraw; the
  plain backpack click calls handleBackpackClick + sendHeroUpdate itself. Each action is gated by 01030590, HD's copy of
  canModHero (hot seat: same team; a live trade: only the local owner's hero, and only while receiving). HeroL / HeroR
  (msg -> 0x7800, i.e. close) make that hero the player's current hero (player +4, saved), move the view (radar origin =
  hero - HD.MapView.CX / CY), reseed the route (0x419400, 0x418d30). **Logic through the original primitives** (B5 part 2
  state diffs, as R-UI said); the current-hero change is a selection like a hero-list click.
- **Button 0x8fc** is the tactics-phase "next creature" button (our `kCombatPlacementWait` / `kButtonPlacementWait`,
  handled as `kActionWait`). HD.TE's loop (010b3e70) runs only when combat+0x13d68 (tacticsPhase) is set, quick combat
  is off ([0x6987cc] = 0), the side to act is a local human, and the left-clicked stack is that side's (not a war machine
  0x91..0x96) and not the active one: it posts msg 0x200 / 0xd / 0x8fc to the original main until that stack is active.
  The state equals N clicks of the original's button (the stacks marked waiting, the turn counter as the original
  advances it): an input macro, no rule change. Test: the battle state after the macro = after N original clicks.
- **getHeroBoat's dummy** (010486a0 on 0x4ce5c0): the second argument is `occupied`, not "create". With occupied = 1 and no
  boat it returns one static boat (malloc 0x28 once, zeroed, +0x24 = 1, never re-zeroed: writes persist for the
  process). The original returns NULL and its callers dereference it (crash). Reached only by a hero with the boat flag
  (+0x105 bit 0x40000) and no active boat of its own with +0x24 = 1: a crafted map or save. Occupied = 1 callers: moveHero
  to an anchor point (ours adv_step.cpp:461), deallocate (ownership.cpp:271), the hero / cursor / view-world drawing
  (adv_cells.cpp HeroBoat). FindSummonableBoat (occupied = 0) is unaffected. Spec: an always-on HD guard; original state
  = refused (kNotReproduced, as now); HD state = one process-wide static boat object with the same persistence.
- **Network of the HD shortcuts**: the original keeps a turn's actions local and hands the state to the others with the
  turn's save transfer (game::transmitSaveGame / receiveSaveGame), so the town (buy all, QAM, Space swap), hero screen
  and adventure (bottom-panel QAM, list reorder) shortcuts need no message of their own. The only live exchange is the
  meeting between two human players (CSwapMgrNetMsgHandler): HD sends the original's CHeroUpdateMsg after every HD action
  (010304e0). Our B3 / B5 therefore need no new net message; a two-stand run is not required for them.

**4. SoD_SP's experience overflow guard: rechecked against the asm** (handler 0x1000c360, helper 0x10039e80, markers
0x1000c260 / 0x1000c2e0). The spec of section 3 is right; corrections and precisions:
- All experience / level comparisons are **signed** (`jl` / `jge`); a negative new experience (already wrapped) does
  nothing in the no-marker branch. In the marker branches a negative level does nothing (the jump tables index with an
  unsigned `L <= 100` test). The level is stored as a 16-bit word (`Cap(n)`: `level := n - k`; `level := ~k`).
- `k`'s cap is `3 * byte[0x4e256a] - (sum of the 28 skill levels)`: the exe's own max-skills byte (8 in the plain exe),
  read live, not a constant 24.
- The class terms are cumulative: every class but 8 / 9 loses 3 for Necromancy (+0xd5) when unknown and allowed; 8 / 9
  lose 3 for Leadership (+0xcf) instead; classes 10 / 11 lose another 3 for +0xd9 and classes 2 / 3 another 3 for +0xd7.
  So classes 2, 3, 10, 11 can lose 6. A skill counts (3 - level) when its allowed byte (game+0x4e658 + i) is 0 or its
  level is > 0; levels above 3 subtract.
- The Tree branch (bit 2) wins over bit 1 and never computes k. The jump tables (L 0, 74, 88, 100) were read from the DLL:
  Tree 0 -> e := 0, 74 -> 0x6be2ee1f, 88 -> 0x7b9abfa7, 100 -> old experience; cheat 0 -> 0, 74 -> 0x6be2ee1f, 88 ->
  0x7b9abfa7, 100 -> 0x7d25f3ec - as written in section 3. Open question 3.4 is closed.

**5. The OVERRIDE rows** of `hd_logic_specs.csv` (21) were checked and applied as section "R-LEFT" of
`injection_overrides.csv` (the generator gained optional `our_file` / `handler` columns for the rows that named a
handler or file). Kinds that changed (2951 rows): render 1319 -> 1315, event 283 -> 280, option_branch 115 -> 119,
not_needed 105 -> 108, ui_extension 701 -> 702, modifier 65 -> 64; unknown kind 0, unknown option 0. The 12 rows: the
guards (0x4bc92b, 0x4d7840, 0x4d7950) and the playRecordedEvents replacement (0x49d410) -> option_branch; the two log
context hooks (0x49aec0, 0x49b2d0) and the readHeroData no-op (0x502b9c) -> not_needed; the EventBug HiHook (0x4a0c1a) ->
ui_extension; the SoD_SP save / blob hooks (0x4fe541, 0x4ffbdd) -> event; matchPuzzle's two bytes (0x52d882 / 0x52d89f,
item 2) -> option_branch in `ai`.

**6. The three stand pieces** are tasks HD-S1 (SoD_SP's direct writes undone for "off" runs), HD-S2 (a per-game SoD_SP
state helper with the rand seed sync at game::save) and HD-S3 (HD's lobby record for StartingHeroInPrison) in
`re/tasks/hd.md`, each with a short design; all three done 2026-12-19 (StartingHeroInPrison ported with HD-S3).
