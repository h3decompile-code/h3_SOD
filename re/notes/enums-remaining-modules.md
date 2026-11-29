# map, rmg, town, save, campaign, res and the rest of ui on content enums and named constants (phase 2, fourth slice)

2026-11-28. The remaining modules of phase 2 (`docs/architecture-plan.md`): `src/h3/map`, `src/h3/rmg`, `src/h3/town`,
`src/h3/save`, `src/h3/campaign`, `src/h3/res`, and `src/h3/ui` outside `ui/combat` and `ui/screens` (the root files,
`ui/advmap`, `ui/menu` except `main_menu.cpp/.h`, which the Mods window work changes). Same method as the earlier slices
(`re/notes/content-enums.md`, `enums-combat.md`, `enums-adv-game-screens.md`). **No behaviour change, proven by
identical machine code**: `asm_equal.py` per file group (each group's .cpp plus every .cpp including a header it
changed), then once more over every TU of `src` and `tests` in compile_commands together against the parent commit
(see the counts in docs/status.md). Plus the build, h3_unit, the three audits and the sampled diff suite.

Four groups ran in parallel on disjoint files, each proved on its own before it was committed: ui, map, save + res,
rmg + town + campaign.

## asm_equal notes (new this slice)

- compile_commands also lists the frozen oracle copy of every file (`build/Release/oracle-src/<hash>/src/...`); a plain
  `src/h3/x.cpp` pattern matches both and prints a meaningless second SAME. Select the real entry with
  `<worktree name>/src/...`.
- `asm_equal.py` only takes entries under `/src/`; the test TUs that include a changed header were proved with a scratch
  variant that also accepts `/tests/` (reference: `git archive <parent> src tests`).
- New ways to get a DIFF: a runtime `Raw()` call in an ordinary expression (the helper's out-of-line body is called -
  use a `constexpr int32_t` or a case label); a function-local `constexpr` variable (MSVC changed operand order; at
  namespace scope it was SAME); a named constant passed by `const&` (`std::fill`, `make_unique`: the global's address
  instead of a temporary, or another template instantiation - pass `int(kX)` or keep the literal).
- Give a constant the type of the literal it replaces (`int`, `uint32_t` for `u` literals); write AND masks as constant
  expressions (`kCellFlagsAll & ~kCellBlocked`) so they fold to the same immediate.

## h3/map

Counts (unnamed; id / bit / limit): 1860 -> 1177 (626->241 / 350->203 / 138->108). asm_equal: all 28 map .cpp plus
ai_hire, new_week, campaign_start (includers of newmap_recruits.h / newmap_victory.h): SAME.

- New `map/map_ids.h` (h3::map, included only by map .cpp; each constant keeps its literal's type): artifact class masks
  `kArtClass*` (H3API eArtifactType), packed point fields `kPoint*`, `MapCell::flags` bits `kCell*` (same bits as
  adv::cell_flag, separate so map does not include adv_ids.h), terrain / coast constants, the template mask 8 x 6,
  creature bank rows `kBank*`, `kVictory*` / `kLoss*` (H3API eVictory/eLoss), `kQuest*` / `kReward*` and the seer text
  layout, allowed-hero bits (156, RoE 128, last Conflux hero 143), RoE campaign hero bytes 0x80 / 0x81, hero owner bytes
  0xFF / 0x40 / 0x41, stack-slot byte indices.
- Object-type switches use `case Raw(O::X):`; other ids through file-local `constexpr int32_t kX = Raw(...)`; setup-word
  layouts the code's comments document got names (h3m_objects, h3m_randomize); bounds use game_ids / heroes / spells /
  artifacts counts; newmap_recruits.h / newmap_victory.h arrays by game::kPlayerCount.
- Fixed comments in RandomizeEvents (code was right, homm3-decomp adventureobjecttype.h): 29 Flotsam, 44 one-way monolith
  exit, 61 Star Axis, 100 Learning Stone, 107 School of War (counters renamed).
- Lesson: a runtime `Raw()` call in an ordinary expression (`x == Raw(O::Y)`, `c ? Raw(A) : Raw(B)`) changed register
  allocation in h3m_randomize.cpp (DIFF) - the out-of-line helper is a call in the object; use constexpr variables or
  case labels.
- Left: record offsets, read sizes / pad buffers, big-campaign indices, monster levels, balance, bank guard shapes 1..3
  (PROVISIONAL in the decomp), composite cell-setup keep masks, the excluded-creature list in RandomMonster, array bounds
  in widely included map headers (210-270 includers each).
- Open: duplicates map kCell* vs adv::cell_flag, kVictory* vs game::VictoryType, kQuest*/kReward* vs object_visit_impl.h,
  kHeroOwnerPrison vs newmap_heroes.h kPrisonOwner; spell flag bit 13 `kSpellFlagFromArtifact` named after the existing
  lambda only.

## h3/rmg, h3/town, h3/campaign

Counts (unnamed; id / bit / limit): h3/rmg 878 -> 471 (262->117 / 51->11 / 73->11); h3/town 201 -> 51 (43->1 / 5->2 /
38->6); h3/campaign 187 -> 76 (49->13 / 13->6 / 25->1). asm_equal: the 25 own .cpp and every src TU including a changed
header (69 TUs SAME).

- New `rmg/rmg_ids.h` (included by rmg_template.h, zones.h, generator.h and the rmg .cpp): counts, terrain constants and
  mask, directions in homm3-decomp's ERmgDirection order, the 8 x 6 footprint, the first AB / SoD object types, pre-SoD
  monolith subtypes, RoE / AB creature and dwelling counts, `kRmgSpellDisabledByDefault`, ERmgTileFlags bits,
  townPlacement indices, guard strength limits, monster alignments. rmg.txt / rand_trn.txt columns named in
  rmg_template.cpp / objects.cpp.
- town: market.h kMarketEfficiencyRows / kGiveRecipientSlots; town_services.h kSmith* (blacksmith tables built from
  ArtifactId / CreatureId); town_rules.h kHallMaxSlots; transformer.h kDeathCreatureRows.
- campaign: campaign_file.h kNoCampaign and `enum StartOptionType`; score.h kDifficultyCount / kScoreCreatureRows;
  arrays by game::kPlayerCount / kHeroCount, map::kHeroListSize / kTownListSize, kCampaignMapCount; campaign file
  versions 4 / 5 / 6, retain bits, RFC 1952 header constants.
- Fixed (code was right): generator.cpp WriteWitchHut's mask 0xefdf clears Navigation and Necromancy, not Leadership
  (RMG_WITCH_HUT_ALLOWED_SKILLS); transformer.h's g_deathCreature also turns the hydras 110 / 111 into bone dragons;
  upgrade.cpp specialty 6 is SpecialtyType::Conversion.
- Lessons: a function-local `constexpr` variable changed MSVC's operand order (ReadObjectPlacementRules) - the same
  constant at namespace scope was SAME; a named constant passed by `const&` (`std::fill(..., k)`) passes the global's
  address instead of a temporary - the literal stays there.
- Open: rmg_template.cpp clears `allowedMonsters[8]` (the Fortress) for RoE maps, as the original does (maybe an
  original bug; comment added). Not named: campaign numbers / scenario indices, prison hero counts 145 / 128,
  TerrainPainter's strength 4, the `/ 1296` map-size unit. recruit.h (~130 includers) and terrain_painter.h untouched.
  Duplicates to merge later: kPrimarySkillCap 99 / kFirstMagicSkill (campaign_state / place / bonus),
  kMaxHeroesPerPlayer 8 (strips / town_services), the elemental range and kRoeMap (upgrade / campaign_bonus).

## h3/save and h3/res

Counts (unnamed; id / bit / limit): h3/save 979 -> 833 (208->138 / 72->67 / 53->32); h3/res 849 -> 788 (132->90 /
141->136 / 41->41). asm_equal: the save .cpp plus every src .cpp including save_game.h / save_read.h / load_game.h
(29 SAME) and the 34 test .cpp including them (34 SAME, with a scratch variant of asm_equal that accepts tests/ paths);
res loader, def, font, gzip, gzip_writer SAME.

- Save I/O keeps every record layout offset; only id, count and flag literals are named. `save/save_ids.h`:
  `quest_type::` (H3API H3Quest 1..9), `kSaveVersionCurrent = 42`, map kinds `kSaveMapKindRoe/Ab/Sod` (0/1/2), the
  legacy (version < 25) hero pool of 128 and loadHeroId's 0x80 / 0x81 -> Catherine / General Kendal remap.
- Victory / loss switches in the readers and writers use `game::VictoryType` / `LossType`; UpgradeCell, the shipyard
  pass and the legacy scroll check use `ObjectType` / `ArtifactId`; counts from `game::`; header arrays
  `std::array<T, game::kPlayerCount>` (same types as before).
- `res/res_types.h`: the resource manager's types (`res_type::`, homm3-decomp RESOURCE_TYPE_*); gzip reader / writer
  name the gzio.c header flags, the magic and the OS code. The zlib ports keep their algorithm tables.
- Left: res headers (deflate.h, loader.h, def.h, pcx.h, font.h, lod.h: 350+ includers each), save version numbers
  (25, 28, 30, 31, 32, 36, 37, 40), player-record raw bytes, packed position bits, bigCampaignIndex 13 -> 20 / 21,
  keymaster / monolith / obelisk / merchant pool sizes, PCX / Victor header bytes, HSV sectors, DEF formats.

## h3/ui (root, advmap, menu)

Counts (unnamed; id / bit / limit): h3/ui 401 -> 382 (77->60 / 33->32 / 7->7); h3/ui/advmap 1200 -> 941 (222->76 / 78->28 / 53->32);
h3/ui/menu 2771 -> 2452 (485->304 / 12->12 / 121->99).

- The lobby's widget ids live in a new `menu/lobby_ids.h` (kLobby prefix, included only by lobby.cpp, on a former blank
  line so the `__LINE__` lines stay put). Ids from homm3-decomp's ESingleSelectionWidgetId; the random map panel's from
  the constructor's row table (the decomp's FILTER_* names do not fit this panel). Ally / enemy flags 112 / 120, player
  type 199, map sizes kLobbyMap36..144.
- advmap: object-type switches on `Raw(ObjectType::X)` case labels; `adv_cells.h` object constants from `ObjectType`;
  hero visit flags via `adv::hero_flag`; the cell `extraInfo` bit fields named from decomp mapcell.h; quest types,
  adv commands, creature-bank rows in adv_hover; river / road mirror bits, cloud edge masks in adv_draw.
- lobby.h's 16 per-player arrays sized by `game::kPlayerCount`; high_scores.h `kHighScoreRows = 11`.
- root: widgets.cpp (button repeat timer slot, walk sequences, kModMask), menubar.cpp (WM_* / IDOK), normal_dialog.cpp
  (kDialogIconCount, local to avoid re-proving normal_dialog.h's includers).
- Fixed names: adv_hover object 14 is the Swan Pond (the original's CloverField; type 222 is the Clover Field);
  lobby.cpp widget 306 is the computer-only row's label. Found, not changed: lobby.cpp ~1707 local names
  (`bonusLeft/Right` hold the town arrows 215 / 223; `townLeft/Right/heroButton` the hero / town / bonus hotspots).
- Left: geometry, lobby_net message offsets, DirectPlay flags, palette indices, the 156 / 163 hero / portrait counts,
  widget ids of uncertain meaning (101-105, 132-134, 179-189, 336-344, 361), `kMbPopup`/`kMbYesNo` in campaign_window and
  high_scores (an include line would move the `__LINE__` lines). main_menu.cpp untouched (the Mods window work).
- Lesson met again: a `constexpr int` passed to `make_unique` binds `const int&` and creates another instantiation.
