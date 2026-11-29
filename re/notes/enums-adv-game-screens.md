# h3/adv, h3/game and the town / hero screens on content enums and named constants (phase 2, third slice)

2026-11-28. `src/h3/adv`, `src/h3/game` and the town / hero screens of `src/h3/ui/screens` converted from numeric
literals to the `h3::content` enums, named flags and named limits, the same way as the combat module
(`re/notes/enums-combat.md`, `re/notes/content-enums.md` "How other modules convert"). **No behaviour change, proven by
identical machine code**: `tools/scripts/asm_equal.py` over **all 295 .cpp files of `src`** (reference: `git archive`
of the parent commit) - 295 / 295 SAME, no DIFF, no compile failure. Plus the build, h3_unit, the three audits and the
sampled diff suite.

## How it was split

Four groups, each edited and proved on its own (asm_equal over its files and every .cpp that includes a header it
changed), then the whole of `src` checked once more together:

| group | files | new shared header |
|---|---|---|
| game | all of `src/h3/game` | `game/game_ids.h`: kPlayerCount, kResourceCount, kPrimarySkillCount, kTownTypeCount (moved from town_data.h), kSkillMasteryCount, kArmySlotCount, kDwellingLevelCount, kTownCreatureCount, kMaxMapSize |
| adv | `src/h3/adv` except `ai_*` | `adv/adv_ids.h`: `cell_flag::` (NewmapCell +0x0c bits), `hero_flag::` (hero +0x105 bits, H3API names), terrain / player / resource / elemental constants |
| adv AI | `src/h3/adv/ai_*` | `adv/ai_ids.h` (included only by the ai_*.cpp): Ai-prefixed counts, the hero / cell flags, the visitedObjects indices |
| screens | town_screen, castle_window, hall, mage_guild, buy_build, blacksmith, tavern, recruit_window, market_window, hero_screen, hero_meeting, spellbook, garrison_window, hill_fort, university_window, view_army, quick_views, thieves_guild, sacrifice_window, skeleton_window, overview | per-screen `*_ids` namespaces in each screen's own header (`town_screen_ids`, `hero_screen_ids` (also the group's shared names), `overview_ids`, ...) |

Other new names in group headers: town_state.h (kBuildingBitCount, kHordesPerTown, kHordeBuildingCount, kNoDock,
kVillageHall), town_data.h, heroes.h, hero_state.h (hero flags, kMaxSecondarySkills), hero_level.h, artifacts.h,
spells.h (kSpellSchool* - named apart from combat's kSchool*), creatures.h, adventure_data.h, combat_data.h;
pathfinder.h (point masks / shifts, search types, directions, pathCell flag shifts), object_visit.h (the `object::` enum
derived from ObjectType), object_visit_impl.h, hero_magic.h, terrain_cost.h, visit_state.h (`VisitState::` counts).

## What changed

- Building, town type, creature, artifact, spell, secondary / primary skill, mastery, resource, object type, hero,
  hero class, specialty and terrain literals -> the enums (`constexpr int32_t kX = Raw(Id::X)` constants, comparisons
  on the raw fields, `switch (FromRaw<ObjectType>(...))` with `default:` untouched: env_sounds' EventSoundName,
  terrain_cost's SpecialTerrain, hero_magic's MagicTerrainType, adv_step's trigger switch).
- Bit flags named (cell flags, hero flags, pathfinder point and pathCell fields, widget status bits, input modifiers,
  monster setup masks, artifact class bits, spell flags); loop bounds and array sizes over resources, army slots,
  players, dwellings, artifact slots named; the combination-artifact table in artifacts.cpp built from ArtifactId.
- The screens' .cpp files record `__LINE__` in their refusals: every one keeps its line count (checked against the
  parent commit); new names went into the screens' headers. `town_screen.cpp` takes `h3/ui/normal_dialog.h` on a
  former blank line - including it from town_screen.h broke a test that includes `<windows.h>` first
  (`DialogBox` is a windows.h macro).
- Lessons met again (see enums-combat.md): an anonymous enum constant returned into `std::optional<int32_t>` needs
  `int32_t(k...)`; MSVC names an unnamed enum after its first enumerator (tavern.h keeps `kRecruit0` first, or every
  mangled name using that enum changes); enum arguments to `make_unique` instantiate another template (`int(...)`);
  a local constant in an anonymous namespace clashes with the same public name of an included header
  (`economy.h`'s kGrailBuilding / kResourceSilo in ai_end_turn.cpp - the local copies were dropped).

## Names and comments corrected (the code was right)

- ai_artifact.cpp: `kBallistics = 20` -> `kArtillery` (skill 20 is Artillery, the ballista's skill; Ballistics is 10).
- ai_event.cpp: object type 14 was named `kCloverField`; it is the Swan Pond.
- ai_player.cpp: the old `kDwelling2 = 32` is `BuildingId::Dwelling3` (the old name counted from 0).
- hero_level.cpp SkillAward: the flag `might` was true for classes 1, 3, 5... (Cleric, Druid, Wizard...), the magic
  classes - renamed `magic`.
- town_screen.cpp: `kTextGrailPrompt = 0` (unused, wrong) is 598, GENERAL_TEXT_GRAIL_HOME_PROMPT, now used.
- economy.cpp: the "cornucopia-like artifact" is the Cornucopia; pathfinder.cpp: an obsolete note on kCastleGate.

## Counts (`re/audit/literals_summary.md`)

| module | unnamed | id | bit | limit | balance | unclassified | named | limit rows |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| h3/adv before | 2924 | 836 | 484 | 287 | 502 | 722 | 1768 | 152 |
| h3/adv after | 1742 | 365 | 232 | 96 | 467 | 489 | 1500 | 27 |
| h3/game before | 1337 | 351 | 45 | 136 | 258 | 426 | 898 | 28 |
| h3/game after | 960 | 215 | 39 | 54 | 216 | 317 | 830 | 10 |
| h3/ui/screens before | 5892 | 904 | 37 | 183 | 170 | 552 | 3588 | 115 |
| h3/ui/screens after | 5398 | 525 | 23 | 106 | 208 | 556 | 3501 | 56 |

`named` went down where local id tables now derive from the enums (no literal left). ui/screens' remaining literals
are mostly UI geometry (3969), and the screens outside this block (adventure_options, system_options, map_pick,
scenario_info, quest_log, puzzle_window, view_world, adv_popup, morale_texts, screen) were not touched.

## Left on purpose / open points

- Text line numbers (`Event(67)`, genrltxt rows) mostly stay numbers; named only where homm3-decomp's GENERAL_TEXT_*
  gives the meaning. Dialog type / picture codes outside town_screen stay (naming them needs normal_dialog.h in widely
  included headers).
- Cell setup bit-field layouts (dwelling, lean-to, windmill), sign-extension shifts, balance numbers whose name was not
  certain, the exe data tables (kDwellingCreatures, kTownCreatures: compared with the image by the diff tests).
- ai_*.h headers were not edited (reached by hundreds of TUs; their array sizes stay numbers for now).
- Duplicated names across groups (ai_ids.h's kHeroFlag* vs adv_ids.h's hero_flag::, game's kSpellSchool* vs
  combat's kSchool*, the creature flags game redefines because game must not include combat): merging them is a
  rename across files, to be proved the same way.
- Local constants for ids with no enum: kMineLighthouse (Mine::type 100), mapKind 0 RoE / 1 AB / 2 SoD, the
  visitedObjects indices, the creature bank index kNagaBank, artifact.def frames 0x90 / 0x91, hero 45 in campaign 14
  (the mage guild's LEVEL_UP_OVERRIDE_HERO_ID; not named after Solmyr on purpose).
- Unclear, unchanged: hero_level.cpp SkillValue's Estates case reads `c.firstAidValue[level + 128]` while a separate
  `c.estates` table is loaded - behaviour as ported; the field naming may be wrong (check against homm3-decomp).
