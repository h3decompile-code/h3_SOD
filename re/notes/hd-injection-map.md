# HD Mod / SoD_SP injections -> our code: the variation points

The basis of the architecture plan's variation points (`docs/architecture-plan.md` 3.5, phase 7): every one of the
2951 injections of `re/patchmap/hd_sodsp_patches.csv` (HD Mod and its plugins, SoD_SP, the packs; ENG HD addresses)
gets a home in our code and a kind for our design, before its option is implemented. No code change in `src/`.

## Files

| File | What |
|---|---|
| `re/patchmap/injection_map.csv` | one row per injection (2951): address, hook kind, patcher instance, original function (homm3-decomp name, ENG and GOG entries), **our port** (function, file, status), **subsystem**, **options** and where that knowledge comes from, **kind**, **point** (value pipeline / event / screen), whether `h3::mod` already reproduces it, the rule that decided it, SoD_SP's handler, a note |
| `re/patchmap/injection_points.csv` | one row per variation point (973): subsystem x our function x kind x point, with the original functions, injections, modules and options that hook it and how many are already done |
| `re/patchmap/injection_overrides.csv` | the manual decisions (address, function, option or module matches; `basis`: where the option comes from) |
| `re/patchmap/stand_installs.csv` | per injection (2951): whether the HD stand installs it with the reference install's settings, and the setting variants under which it is not installed (run-time install conditions) |
| `tools/scripts/hd_stand_installs.py` | builds `stand_installs.csv`: `run` (the stand once per setting variant, patcher_x86's dump each), `compare`, `list` (the injections one dump holds: re-verifying the map under any ini) |
| `tools/scripts/hd_injection_map.py` | builds both CSVs: `python -I tools/scripts/hd_injection_map.py <repo>` |

Inputs of the script: `hd_injections.csv` (function, homm3-decomp name, option per injection: `hd_patch_functions.py`,
see `hd_mod.md`), `sodsp_handler_options.csv`, `re/audit/ports.csv` + `not_planned.csv` (our ports by GOG / ENG
entry), `tests/difftest/hd_options.h` (the injections `h3::mod` reproduces), `stand_installs.csv` (the run-time
install conditions: they add the option an injection is installed under, after the kind is decided), the overrides.

### Kinds

| Kind | Meaning for our design | Injections | Points |
|---|---|---|---|
| option_branch | a compiled-in branch of a built-in option inside our function (`if (opts.sodsp.x)`), as group A does | 109 | 68 |
| modifier | a change of a computed value: the original computation, then the option's modifier in a fixed order (`point` = the value) | 63 | 47 |
| event | before / after / instead handler on a game action (`point` = the event; `:instead` = HiHook at the entry) | 400 | 210 |
| ui_extension | a behaviour change of a screen (controls, keys, texts, panels) | 595 | 207 |
| render | resolution layouts, 32-bit colour, scaling, sprites, cursors, fonts: our renderer / layout data (3.9) | 1315 | 359 |
| system | resources VFS (LOD table, packs, folders), settings storage, sound backend, app shell | 167 | 48 |
| localization | MegaPack_Rus text and layout fixes: our Russian build | 179 | 11 |
| data_table | patches of .rdata/.data tables: our content tables | 18 | 5 |
| not_needed | HD's own plumbing or guards our port does not need (the note says why) | 105 | 18 |
| unknown | none left (the two one-byte wzx_HW patches are switch-table bytes: option_branch, "Unknowns") | 0 | 0 |

How the rules decide (in order; `rule` column): the data sections -> data_table / render / localization / not_needed
(`_HD3_.dll`'s 85 exe-version data patches and IAT slots); HD.True32, HD.MCR, HD.scx2 -> render; MegaPack_Rus ->
localization; H3.LodTable -> system; platform settings (NoCD, disk space, registry, sounds) -> system / not_needed;
HiRezCore / `HD.Rez.*` / `HD.Misc.Misc` / font and sprite fixes alone -> render (layout); UI options -> ui_extension;
render / sound / system functions by name; then for game logic: a known value (option or function: getMobility,
giveResource, perWeek, getAIValue...) -> modifier, a HiHook at an action's entry -> event `:instead`, a hook inside an
action without an option -> event, the rest -> option_branch. 97 injections carry a manual decision (the group A ports
with their exact point, the HD+-choosing SoD_SP options, the catch funclets, the functions outside the export).

## Where our code stands

- **Our port**: 2671 injections land in functions we ported (1912 by a function entry in `ports.csv`, 759 by a module
  claim), 66 in host code (`src/app`, platform), 173 in data, 4 outside the exe's code (system DLLs at their load
  address, SoD_SP's own code). **35 are in functions we did not port**: the save-transfer catch funclets of
  game::transmitSaveGame / receiveSaveGame (7, HD+ and HD.TE network, refused in `marked_calls.csv`), H3.LodTable's
  static constructor/destructor of the LOD slot table and its catch funclet (10: our VFS has no slot table), the CRT
  thread wrappers, `fopen`, `_chdir`, `WinMainCRTStartup` (7: host), four combat spell-target handlers and the two view
  world handlers that only HiRezCore moves (6, render), `campaignSetArmHandler`, `type_record_hide_hero::undo`, a 3-byte
  stub 0x495590.
- **Already reproduced by `h3::mod`**: 66 injections (`mod_done`), all of group A (`hd_mod.md`).

## Summary per subsystem

Injections by kind (`ui` folds the windows; `render` = drawing functions).

| Subsystem | All | option_branch | modifier | event | ui_extension | render | system | localization | data_table | not_needed | unknown |
|---|---|---|---|---|---|---|---|---|---|---|---|
| ui (windows) | 1125 | 1 | 2 | 1 | 551 | 454 | 1 | 115 |  |  |  |
| render | 578 | 2 |  |  | 7 | 565 |  |  |  | 4 |  |
| adventure | 349 | 32 | 16 | 167 | 3 | 130 |  |  | 1 |  |  |
| system | 244 |  |  | 2 | 8 | 67 | 140 | 12 |  | 15 |  |
| data | 169 |  |  |  |  | 7 | 8 | 52 | 17 | 85 |  |
| game (turns, map start, save/load, RNG) | 151 | 27 | 11 | 89 | 5 | 19 |  |  |  |  |  |
| combat | 96 | 11 | 7 | 39 | 4 | 24 | 11 |  |  |  |  |
| network | 77 | 10 |  | 27 | 9 | 30 |  |  |  | 1 |  |
| rmg | 60 | 10 |  | 48 | 2 |  |  |  |  |  |  |
| town | 37 | 1 | 5 | 10 | 5 | 16 |  |  |  |  |  |
| ai (adventure + combat AI) | 32 | 11 | 11 | 9 | 1 |  |  |  |  |  |  |
| hero | 23 | 4 | 11 | 8 |  |  |  |  |  |  |  |
| sound | 10 |  |  |  |  | 3 | 7 |  |  |  |  |

The windows (injections): scenario selection 201, adventure map 182, combat screen 173, spellbook 127, town screen
104, widgets 39, other 36, campaign 34, hero screen 33, hero meeting 33, main menu 30, view army 21, market 20,
message box 17, progress bar 17, view world 15, options 11, town dialogs 10, kingdom overview 8, level up 5,
tavern/recruit 5, quest log 4.

## Summary per option

Injections (an injection under two settings counts for both), then their kinds and main subsystems; `done` =
reproduced by `h3::mod`. `[basis] module` rows are the injections no setting drives: always on with the pack or behind
a pack/exe gate. The HD stand's run-time install conditions (`stand_installs.csv`, 2026-11-27) tied HD.True32 and
HD+, and showed that wzx_HW and part of HD.TE need `<HD+> = 1` too.

| Option | Inj. | Kinds | Subsystems | Done |
|---|---|---|---|---|
| HD.UI.HiRezCore | 1041 | render 1003, ui_extension 35, event 3 | render 273, adventure 130, adventure map 107 | |
| HD+.On (ini `<HD+>`) | 496 | event 218, ui_extension 176, option_branch 50, system 22, modifier 13, data 13, render 4 | game 75, scenario selection 72, adventure 60, rmg 48; modules HD+ 223, wzx_HW 211, HD.TE 58, SoD_SP 3, HD.SoD 1 | |
| HD.Option.ColorMode (ini `<Graphics.Mode>`) | 198 | render 193, not_needed 4, ui_extension 1 | render 192; modules HD.True32 176 (modes 4, 5: 32-bit colour), HD.MCR 16 (mode 5 only), HD.SoD 4, SoD_SP 2 | |
| [pack loaded] HD.Pack.SuperRus | 179 | localization | combat screen 92, data 52 | |
| [SoD_SP gate] SoD_SP | 153 | event 60, ui_extension 60, render 11, option_branch 7, system 6, modifier 5, data 2, not_needed 2 | game 29, adventure 17, combat 13 | 8 |
| [always] HD.TE | 112 | event 100, ui_extension 11, option_branch 1 | adventure 99 (the visit hooks: installed with and without `<HD+>`) | |
| HD.UI.Ext.SpellBook | 122 | ui_extension | spellbook | |
| [always] H3.LodTable | 102 | system | VFS | |
| [always] HD.SoD | 98 | render 65, ui_extension 12, event 7, system 7, not_needed 4, option_branch 2, data 1 | render 65 | |
| [HD start-up] HD | 94 | not_needed 86, ui_extension 6, system 1, event 1 | data 85 | |
| HD.Fix.Cosmetic | 37 | ui_extension | combat screen 24, town screen 4 | |
| HD.UI.Ext.AdvMgr | 34 | ui_extension | adventure map 31 | |
| HD.Rez.X / HD.Rez.Y | 34 / 30 | render | town screen 30 | |
| HD.UI.Ext.ScenarioMgr (+ .Folders) | 31 (+17) | ui_extension | scenario selection | |
| HD.Misc.Misc | 27 | render | render 14, system 6 | |
| SoD_SP.FixPrimaryOverflow | 24 | modifier `hero.primary_skill` | adventure 11, combat 6, town 4 | 24 |
| [non-setting condition] HD.SoD / H3.CombatAnimation / HD.scx2 | 2 / 2 / 1 | ui_extension, event, render | | |
| SoD_SP.HeroFusion | 21 | option_branch 20, modifier 1 | adventure 13, game 8 | 1 |
| HD.UI.ShowTimer | 18 | ui_extension 16, event 2 | network 8 | |
| HD.Option.AsyncSounds | 18 | system | combat 11, sound 4 | |
| HD.UI.Ext.CombatMgr | 17 | ui_extension 14, event 2, render 1 | combat screen 8 | |
| HD.UI.Ext.SpellScroll | 17 | ui_extension 15, not_needed 2 | widgets 6 | |
| HD.MCR | 15 | render (all also need `<Graphics.Mode> = 5`) | render | |
| SoD_SP.BattleQueuePanel | 13 | ui_extension 8, option_branch 4, render 1 | combat screen 7 | |
| SoD_SP.OriginalRNG | 10 | option_branch (`rng`) | adventure 6, game 4 | |
| HD.UI.Ext.TownMgr | 10 | ui_extension | town screen | |
| HD.Misc.BattleSaver | 9 | event `combat.battle_start` | adventure 6 | |
| SoD_SP.MovementBugs | 6 | modifier 4, option_branch 1, event 1 | | 6 |
| SoD_SP.FixResourcesOverflow | 5 | modifier `resources.gain` | | 5 |
| HD.Sys.WriteToIniInsteadRegistry | 5 | system | data | |
| HD.Fix.Crit.MapsOver5000 | 5 | ui_extension | scenario selection | |
| SoD_SP.QCoverflow, SoD_SP.AICheats | 4 each | modifier `ai.value` / option_branch 3 + modifier | ai | 0 / 4 |
| HD.Misc.RenameRandMap | 4 | option_branch `rmg.file_name` | rmg | |
| HD.Fix.DefFrame.Draw.ExceptionHandlerOn | 4 | not_needed | render | |
| HD.Fix.Font.HighlightedText / NegativeShift | 4 / 2 | render | fonts | |
| SoD_SP.AnchorBug | 3 | option_branch | combat | |
| HD.Fix.RMG.StartingHeroInPrison | 3 | option_branch | rmg | |
| HD.Option.NoCD | 3 | not_needed | system | |
| the rest (1-3 each) | 60 | see the CSV | | 17 |

## The variation points

973 points (`injection_points.csv`). By kind: render 359, event 210, ui_extension 207, option_branch 68, system 48,
modifier 47, not_needed 18, localization 11, data_table 5. The game-logic points (modifier, event,
option_branch) are listed below in full; UI, render and system points per window/function are in the CSV.

### Modifier pipelines needed

One pipeline per computed value: the original computation stays bit-exact, then the registered modifiers run in a
fixed order (built-in options first, then mods).

| Value | Sites (original function) | Options / modules |
|---|---|---|
| `hero.primary_skill` (gain clamped at 127) | TSeerReward::giveReward, doEventArena, DefenseTower, Garden, Library, MagicSchool, MercenaryCamp, PowerSchool, Scholar, WarSchool, giveBlackBoxReward, combatManager::initNonVisualVars (town bonuses), hero::checkLevel, hero::equipArtifact, town::applySpecialBuildingEffect | SoD_SP.FixPrimaryOverflow (done: `mod::AddPrimary`, `LevelUpPrimary`, `SkipTownCombatBonus`) |
| `resources.gain` / `resources.income` / trade | hero::giveResource, game::perDay, game::giveTimeEventReward, the trade and sell windows | SoD_SP.FixResourcesOverflow (done: `mod::AddResource`, `AddIncome`, `FixSoldResource`); wzx_HW (perDay, always) |
| `movement.points` | hero::getMobility, hero::deallocate, doEventAnchor / doEventBoat (Admiral's Hat), doEventStables, the Castle's stables (town::applySpecialBuildingEffect) | SoD_SP.MovementBugs, AdmiralBugFix, the SoD_SP movement records (all done) |
| `movement.cost` | advManager::moveHero (Angel Wings), searchArray::testPossibleDirections, army::fly | SoD_SP.MovementBugs (done), HeroFusion, AICheats; HD+ (army::fly, `<HD+>`) |
| `growth.week` / `growth.week_type` / `growth.wandering_monsters` | game::perWeek | SoD_SP.DisableWeeklyGrowth (done: `mod::WeekRoll`), SoD_SP monster growth (done), wzx_HW |
| `growth.month` / `growth.month_type` | game::perMonth, NewfullMap::readResourceData (the plague flag in saves) | SoD_SP.DisablePlague, DisableDoubleGrowth (done: `mod::MonthRoll`; the save part not), wzx_HW |
| `ai.value` | armyGroup::getAIValue (~35 inlined callers), aiValueOfCombat, type_AI_combat_data::getAttack / initializeCreatures, type_AI_creature_swapper::valueOfAddingArmy / chooseWeakestArmy, TSeerReward::getValue | SoD_SP.QCoverflow (not done: needs one shared `ArmyAiValue`), MovementBugs (done); HD+ swapper (`<HD+>`; likely cures the AI swapper hang, `hd_mod.md`) |
| `ai.quick_combat` | type_AI_combat_data::castEnchantment, doGeneralMelee, initializeCreatures | SoD_SP.FastBattleBugs (done), SoD_SP gate |
| `hero.experience` | hero::giveExperience | SoD_SP gate, wzx_HW |
| `necromancy.factor` / `.creature` | hero::getNecromancyFactor, getNecromancyCreature | wzx_HW |
| `spell.level` | hero::getSpellLevel | HD+ (`<HD+>`) |
| `rng` (option_branch: the RNG source) | rand, Range/random, creatureBankEvent, doCombat | SoD_SP.OriginalRNG / CreaturesSplit / CombatObstacles choose between the original and HD+'s RNG: core's RNG streams |

### Events needed

| Event | Functions (original) | Who hooks it |
|---|---|---|
| `adventure.visit_object` | 57: dispatchEvent and every doEvent* (fountains, schools, mines, banks, prisons, shrines, ...), combatMonsterEvent, creatureBankEvent, monstersJoin / SellOut / GiveReward, doWhirlpool, townEvent, TSeerHut::doSeerEvent | HD.TE (always: one or two hooks in nearly every visit, likely around the visit's message box - the turn timer's pause/resume; to confirm), wzx_HW, SoD_SP, HD+ |
| `adventure.cast_spell` | dimensionDoor, townGate, skuttleBoat | wzx_HW, SoD_SP, HD.SoD |
| `adventure.move` | searchArray::enterLith, moveHero | wzx_HW, SoD_SP |
| `combat.battle_start` | advManager::doCombat, combatManager::setupCombat / loadArmies / determineCombatTerrain; the battle saver's TGzFile, doAdvCommand, doEvent, moveHero, dimensionDoor | HD.Misc.BattleSaver (save before a battle), HD+, HD.TE, SoD_SP, H3.CombatAnimation, wzx_HW |
| `combat.turn` | combatManager::main, processNextAction, getCommand, getControl, processCombatMsg, resetRound, army::newTurn | HD+, SoD_SP, wzx_HW, HD.Af |
| `combat.action` | berserk (goBerserk, getBerserkTargets, berserkAttack), doSpellAI, removeObstacle, the AI spellcaster | HD+ (`<HD+>`), SoD_SP, wzx_HW |
| `combat.cast_spell` | combatManager::castSpell (a HiHook chain of HD_SOD, SoD_SP, HD.TE), mirrorImage, demonicResurrection, handleCastSpell, handleCastWallSpell | SoD_SP.AIMagicMirror, CloneBug, HD.TE, HD+ |
| `combat.battle_end` | doVictory, checkWin, type_AI_combat_data::doAftermath | HD+, SoD_SP (AINecromancy done) |
| `game.map_start` | newMap, initNewGame, loadMap, processRandomObjects, randomizeEvents, convertObject, claimTown, giveTroopsToNeutralTown, setupFirstPlayer, setupOrigData, setupShipyards, NewfullMap::readHeroData / calcCellExtra | SoD_SP, wzx_HW, HD+, HD.SoD |
| `game.new_day` / `new_week` | doNewTurn, nextPlayer, checkForTimeEvent, checkForTownEvent; setWeeklyRecruits | HD+, SoD_SP (movement records done), wzx_HW |
| `game.turn_start` | advManager::startLocalPlayerTurn, popupPlayerTurnInfo | HD+, HD.TE (timers) |
| `game.save` / `game.load` | game::save / load / saveGame / loadGame, SavedGameHeader, NewSMapHeader, NewfullMap::save, the garrison / mine / sign / boat pools, saveObjectVector, receiveSaveGame, HeroExtra::reset | SoD_SP (its save chunk), HD+, wzx_HW, HD.TE: **the save-tail extension chunks of 3.4/3.6** |
| `game.replay` | playRecordedEvents, clearEventRecords, type_record_* replay/undo | HD+, HD.SoD, HD.Af |
| `hero.hire` | hero::placeInMap, hero::initialize, getNewHeroId, getStartingHeroId, replaceRecruit, createTownHeroes, setRandomHeroArmies, the prison | SoD_SP.Hireable (done), wzx_HW, HD+ |
| `hero.level_up`, `hero.artifact` | checkLevel; equipArtifact, removeArtifact | wzx_HW, SoD_SP |
| `town.build`, `town.recruit`, `town.visit` | createBuilding, initializeBuildings; recruitUnit::*, doTavern; town::view | SoD_SP, wzx_HW, HD+ |
| `army.transfer` | advManager::heroSwap, armyGroup::swap / splitArmy | ExchangeHeroesCastle, HD.TE, SoD_SP |
| `rmg.generate` | 21 generator functions (zones, roads, monoliths, prison hero, writeMap / writeMapHeader, templates) | wzx_HW (online templates), HD+, HD.Fix.RMG.* |
| `network.*` | net message handlers, player drop, chat, turn duration, hot seat, save transfer | HD+, HD.TE, wzx_HW (group E) |

### The list (game logic)

Format: `point` subsystem - our function (file) = original <- options [modules: injections]. "SoD_SP gate" = installed
with SoD_SP, the handler reads no option directly; "always" = installed whenever the module is loaded; `HD+.On` =
installed only with `<HD+> = 1` (HD+, wzx_HW and part of HD.TE; what the handler then does may depend on the run-time
`HD+.Settings` fields, see "Unknowns").

#### modifier (47 points)

- `ai.quick_combat` ai - `InitializeCreatures` (`src/h3/combat/auto_combat.cpp`) = type_AI_combat_data::initializeCreatures <- SoD_SP gate [SoD_SP:1]
- `ai.quick_combat` ai - `Sim::CastEnchantment` (`src/h3/combat/auto_combat.cpp`) = type_AI_combat_data::castEnchantment <- SoD_SP.FastBattleBugs [SoD_SP:1] - **done 1/1**
- `ai.quick_combat` ai - `Sim::GeneralMelee` (`src/h3/combat/auto_combat.cpp`) = type_AI_combat_data::doGeneralMelee <- SoD_SP.FastBattleBugs [SoD_SP:1] - **done 1/1**
- `ai.value` ai - `AiValueOfCombat` (`src/h3/combat/auto_combat.cpp`) = aiValueOfCombat <- SoD_SP.QCoverflow [SoD_SP:1]
- `ai.value` ai - `Eval::ArmyValue` (`src/h3/adv/ai_event.cpp`) = armyGroup::getAIValue <- SoD_SP.QCoverflow [SoD_SP:1]
- `ai.value` ai - `Eval::SeerReward` (`src/h3/adv/ai_event.cpp`) = TSeerReward::getValue <- SoD_SP.MovementBugs [SoD_SP:1] - **done 1/1**
- `ai.value` ai - `InitializeCreatures` (`src/h3/combat/auto_combat.cpp`) = type_AI_combat_data::initializeCreatures <- SoD_SP.QCoverflow [SoD_SP:1]
- `ai.value` ai - `Swap::ValueOfAdding` (`src/h3/adv/ai_creatures.cpp`) = type_AI_creature_swapper::valueOfAddingArmy <- HD+.On [HD+:2]
- `ai.value` ai - module `src/h3/adv/ai_creatures` = type_AI_creature_swapper::chooseWeakestArmy <- HD+.On [HD+:1]
- `ai.value` ai - module `src/h3/combat/auto_combat` = type_AI_combat_data::getAttack <- SoD_SP.QCoverflow [SoD_SP:1]
- `growth.month` game - `PerMonth` (`src/h3/adv/new_week.cpp`) = game::perMonth <- HD+.On [wzx_HW:3]
- `growth.month` game - `ReadTreasurePrefix` (`src/h3/map/h3m_objects.cpp`) = NewfullMap::readResourceData <- SoD_SP.DisablePlague [SoD_SP:1]
- `growth.month_type` game - `PerMonth` (`src/h3/adv/new_week.cpp`) = game::perMonth <- SoD_SP.DisableDoubleGrowth, SoD_SP.DisablePlague [SoD_SP:1] - **done 1/1**
- `growth.wandering_monsters` game - `PerWeek` (`src/h3/adv/new_week.cpp`) = game::perWeek <- SoD_SP gate [SoD_SP:1] - **done 1/1**
- `growth.week` game - `PerWeek` (`src/h3/adv/new_week.cpp`) = game::perWeek <- HD+.On [wzx_HW:1]
- `growth.week_type` game - `PerWeek` (`src/h3/adv/new_week.cpp`) = game::perWeek <- SoD_SP.DisableWeeklyGrowth [SoD_SP:1] - **done 1/1**
- `hero.experience` hero - `GiveExperience` (`src/h3/game/hero_level.cpp`) = hero::giveExperience <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:1]
- `hero.primary_skill` adventure - `Visit::Arena` (`src/h3/adv/object_visit.cpp`) = advManager::doEventArena <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::GiveBlackBoxReward` (`src/h3/adv/object_visit_boxes.cpp`) = advManager::giveBlackBoxReward <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::GiveSeerReward` (`src/h3/adv/object_visit_quests.cpp`) = TSeerReward::giveReward <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::Library` (`src/h3/adv/object_visit.cpp`) = advManager::doEventLibrary <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::Scholar` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventScholar <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::SchoolOfMagic` (`src/h3/adv/object_visit.cpp`) = advManager::doEventMagicSchool <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - `Visit::SchoolOfWar` (`src/h3/adv/object_visit.cpp`) = advManager::doEventWarSchool <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` adventure - module `src/h3/adv/object_visit` = advManager::doEventDefenseTower advManager::doEventGarden advManager::doEventMercenaryCamp advManager::doEventPowerSchool <- SoD_SP.FixPrimaryOverflow [SoD_SP:4] - **done 4/4**
- `hero.primary_skill` combat - `InitNonVisualVars` (`src/h3/combat/battle_start.cpp`) = combatManager::initNonVisualVars <- SoD_SP.FixPrimaryOverflow [SoD_SP:6] - **done 6/6**
- `hero.primary_skill` hero - `CheckLevel` (`src/h3/game/hero_level.cpp`) = hero::checkLevel <- SoD_SP.FixPrimaryOverflow [SoD_SP:1] - **done 1/1**
- `hero.primary_skill` hero - `EquipArtifact` (`src/h3/game/hero_state.cpp`) = hero::equipArtifact <- SoD_SP.FixPrimaryOverflow [SoD_SP:2] - **done 2/2**
- `hero.primary_skill` town - `ApplySpecialBuildingEffect` (`src/h3/adv/town_buy.cpp`) = town::applySpecialBuildingEffect <- SoD_SP.FixPrimaryOverflow [SoD_SP:4] - **done 4/4**
- `movement.cost` adventure - `Search::Directions` (`src/h3/adv/pathfinder.cpp`) = searchArray::testPossibleDirections <- SoD_SP.AICheats [SoD_SP:1] - **done 1/1**
- `movement.cost` adventure - module `src/h3/adv/adv_step` = advManager::moveHero <- SoD_SP.HeroFusion, SoD_SP.MovementBugs [SoD_SP:1] - **done 1/1**
- `movement.cost` combat - `Fly` (`src/h3/combat/movement.cpp`) = army::fly <- HD+.On [HD+:1]
- `movement.points` adventure - `Visit::Anchor` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doEventAnchor <- SoD_SP.AdmiralBugFix [SoD_SP:1] - **done 1/1**
- `movement.points` adventure - `Visit::Boat` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doEventBoat <- SoD_SP.AdmiralBugFix [SoD_SP:1] - **done 1/1**
- `movement.points` adventure - `Visit::Stables` (`src/h3/adv/object_visit.cpp`) = advManager::doEventStables <- SoD_SP gate [SoD_SP:1] - **done 1/1**
- `movement.points` hero - `CalcMaxMovement` (`src/h3/game/hero_state.cpp`) = hero::getMobility <- SoD_SP.MovementBugs [SoD_SP:1] - **done 1/1**
- `movement.points` hero - `DeallocateHero` (`src/h3/adv/ownership.cpp`) = hero::deallocate <- SoD_SP.MovementBugs [SoD_SP:1] - **done 1/1**
- `movement.points` town - `ApplySpecialBuildingEffect` (`src/h3/adv/town_buy.cpp`) = town::applySpecialBuildingEffect <- SoD_SP gate [SoD_SP:1] - **done 1/1**
- `necromancy.creature` hero - module `src/h3/combat/battle_end` = hero::getNecromancyCreature <- HD+.On [wzx_HW:1]
- `necromancy.factor` hero - module `src/h3/combat/battle_end` = hero::getNecromancyFactor <- HD+.On [wzx_HW:1]
- `resources.gain` game - `GiveTimeEventReward` (`src/h3/play/next_player.cpp`) = game::giveTimeEventReward <- SoD_SP.FixResourcesOverflow [SoD_SP:1] - **done 1/1**
- `resources.gain` game - `PerDay` (`src/h3/adv/new_day.cpp`) = game::perDay <- SoD_SP.FixResourcesOverflow [SoD_SP:1] - **done 1/1**
- `resources.gain` hero - `GiveResource` (`src/h3/adv/object_visit.cpp`) = hero::giveResource <- SoD_SP.FixResourcesOverflow [SoD_SP:1] - **done 1/1**
- `resources.gain` ui:market - `FixSoldResource` (`src/h3/mod/options.h`) = TSellArtifactWindow::windowHandler <- SoD_SP.FixResourcesOverflow [SoD_SP:1] - **done 1/1**
- `resources.gain` ui:market - `SellCreatureWindow::WindowHandler` (`src/h3/ui/screens/market_window.cpp`) = TTradeResourceWindow::windowHandler <- SoD_SP.FixResourcesOverflow [SoD_SP:1] - **done 1/1**
- `resources.income` game - `PerDay` (`src/h3/adv/new_day.cpp`) = game::perDay <- HD+.On [wzx_HW:1]
- `spell.level` hero - `SpellExpertise` (`src/h3/adv/hero_magic.cpp`) = hero::getSpellLevel <- HD+.On [HD+:1]

#### event (210 points)

- `adventure.cast_spell` adventure - `HumanTurn::DimensionDoor` (`src/h3/play/human_turn.cpp`) = advManager::dimensionDoor <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:2]
- `adventure.cast_spell` adventure - `HumanTurn::ScuttleBoat` (`src/h3/play/human_turn.cpp`) = advManager::skuttleBoat <- SoD_SP gate [SoD_SP:1]
- `adventure.cast_spell` adventure - `HumanTurn::TownGate` (`src/h3/play/human_turn.cpp`) = advManager::townGate <- HD+.On, SoD_SP gate, always [HD.SoD:2, SoD_SP:2, wzx_HW:2]
- `adventure.cast_spell:instead` adventure - `HumanTurn::DimensionDoor` (`src/h3/play/human_turn.cpp`) = advManager::dimensionDoor <- HD+.On [wzx_HW:1]
- `adventure.cast_spell:instead` adventure - `HumanTurn::TownGate` (`src/h3/play/human_turn.cpp`) = advManager::townGate <- HD+.On [wzx_HW:1]
- `adventure.move` adventure - `Search::EnterLith` (`src/h3/adv/pathfinder.cpp`) = searchArray::enterLith <- HD+.On [wzx_HW:6]
- `adventure.move:instead` adventure - `Search::EnterLith` (`src/h3/adv/pathfinder.cpp`) = searchArray::enterLith <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:2]
- `adventure.visit_object` adventure - `DispatchEvent` (`src/h3/adv/object_visit.cpp`) = advManager::dispatchEvent <- HD+.On, SoD_SP gate, always [HD+:1, HD.TE:19, SoD_SP:1, wzx_HW:3]
- `adventure.visit_object` adventure - `HumanTurn::DoEvent` (`src/h3/play/human_turn.cpp`) = advManager::doEvent <- SoD_SP gate [SoD_SP:1]
- `adventure.visit_object` adventure - `Visit::Anchor` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doEventAnchor <- SoD_SP gate [SoD_SP:1]
- `adventure.visit_object` adventure - `Visit::Artifact` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventArtifact <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Campfire` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventCampfire <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::CombatMonsterEvent` (`src/h3/adv/object_visit_combat.cpp`) = advManager::combatMonsterEvent <- HD+.On [wzx_HW:2]
- `adventure.visit_object` adventure - `Visit::Corpse` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventSkeleton <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::CoverOfDarkness` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doEventCoverOfDarkness <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::CreatureBank` (`src/h3/adv/object_visit_banks.cpp`) = advManager::doEventCreatureBank <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::CreatureBankEvent` (`src/h3/adv/object_visit_banks.cpp`) = advManager::creatureBankEvent <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:2]
- `adventure.visit_object` adventure - `Visit::CustomArtifact` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doCustomArtifact <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::DragonUtopia` (`src/h3/adv/object_visit_banks.cpp`) = advManager::doEventDragonCity <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Dwelling` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventCreatureGenerator <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Flotsam` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventFlotsam <- always [HD.TE:4]
- `adventure.visit_object` adventure - `Visit::FountainOfFortune` (`src/h3/adv/object_visit.cpp`) = advManager::doEventFountain <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::Idol` (`src/h3/adv/object_visit.cpp`) = advManager::doEventIdol <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::LeanTo` (`src/h3/adv/object_visit.cpp`) = advManager::doEventLeanTo <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::LearningStone` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventTrainingGrounds <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::Library` (`src/h3/adv/object_visit.cpp`) = advManager::doEventLibrary <- always [HD.TE:3]
- `adventure.visit_object` adventure - `Visit::MagicSpring` (`src/h3/adv/object_visit.cpp`) = advManager::doEventMagicSpring <- always [HD.TE:3]
- `adventure.visit_object` adventure - `Visit::MagicWell` (`src/h3/adv/object_visit.cpp`) = advManager::doEventMagicWell <- always [HD.TE:3]
- `adventure.visit_object` adventure - `Visit::Mine` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventMine <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::MonstersGiveReward` (`src/h3/adv/object_visit_monsters.cpp`) = advManager::monstersGiveReward <- SoD_SP gate [SoD_SP:1]
- `adventure.visit_object` adventure - `Visit::MysticalGarden` (`src/h3/adv/object_visit.cpp`) = advManager::doEventMysticalGarden <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::Prison` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventPrison <- HD+.On, always [HD.TE:1, wzx_HW:1]
- `adventure.visit_object` adventure - `Visit::Pyramid` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventPyramid <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::RefugeeCamp` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventRefugeeCamp <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::SeaChest` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventSeaChest <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::SeerHut` (`src/h3/adv/object_visit_quests.cpp`) = TSeerHut::doSeerEvent <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Shrine` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventShrine <- always [HD.TE:4]
- `adventure.visit_object` adventure - `Visit::Sirens` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventSiren <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::SpellScroll` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventSpellScroll <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Stables` (`src/h3/adv/object_visit.cpp`) = advManager::doEventStables <- always [HD.TE:3]
- `adventure.visit_object` adventure - `Visit::Temple` (`src/h3/adv/object_visit.cpp`) = advManager::doEventTemple <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::TreeOfKnowledge` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventTreeOfKnowledge <- SoD_SP gate, always [HD.TE:2, SoD_SP:1]
- `adventure.visit_object` adventure - `Visit::UndeadLair` (`src/h3/adv/object_visit_banks.cpp`) = advManager::doEventUndeadLair <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::Wagon` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventWagon <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::WarriorsTomb` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventWarriorTomb <- always [HD.TE:1]
- `adventure.visit_object` adventure - `Visit::WaterWheel` (`src/h3/adv/object_visit.cpp`) = advManager::doEventWaterWheel <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::Windmill` (`src/h3/adv/object_visit.cpp`) = advManager::doEventWindmill <- always [HD.TE:2]
- `adventure.visit_object` adventure - `Visit::WitchHut` (`src/h3/adv/object_visit_pickups.cpp`) = advManager::doEventWitchHut <- always [HD.TE:2]
- `adventure.visit_object` adventure - module `src/h3/adv/object_visit` = advManager::doEventDefenseTower advManager::doEventFountainOfYouth advManager::doEventGarden advManager::doEventMercenaryCamp advManager::doEventOasis advManager::doEventPowerSchool advManager::doEventRallyFlag advManager::doEventWateringHole advManager::doWanderingMonsterResult <- SoD_SP gate, always [HD.TE:16, SoD_SP:1]
- `adventure.visit_object:instead` adventure - `Visit::Hero` (`src/h3/adv/object_visit_heroes.cpp`) = advManager::doEventHero <- HD+.On, SoD_SP gate [HD+:1, SoD_SP:1]
- `adventure.visit_object:instead` adventure - `Visit::Mine` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventMine <- HD+.On [HD+:1]
- `adventure.visit_object:instead` adventure - `Visit::Monolith` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doEventLithOneWay advManager::doEventLithTwoWay <- HD+.On [wzx_HW:3]
- `adventure.visit_object:instead` adventure - `Visit::MonstersJoin` (`src/h3/adv/object_visit_monsters.cpp`) = advManager::monstersJoin <- HD+.On [wzx_HW:1]
- `adventure.visit_object:instead` adventure - `Visit::MonstersSellOut` (`src/h3/adv/object_visit_monsters.cpp`) = advManager::monstersSellOut <- HD+.On [wzx_HW:1]
- `adventure.visit_object:instead` adventure - `Visit::TownEvent` (`src/h3/adv/object_visit_heroes.cpp`) = advManager::townEvent <- HD+.On [HD+:1]
- `adventure.visit_object:instead` adventure - `Visit::Whirlpool` (`src/h3/adv/object_visit_moves.cpp`) = advManager::doWhirlpool <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:1]
- `ai.adventure_turn` ai - `AiArrangeArmy` (`src/h3/adv/ai_creatures.cpp`) = aiArrangeArmy <- HD+.On [HD.TE:3]
- `army.transfer` adventure - `ArmyGroupSwap` (`src/h3/game/hero_skills.cpp`) = armyGroup::swap <- HD+.On [HD.TE:2]
- `army.transfer` adventure - module `src/h3/adv/object_visit` = advManager::heroSwap <- always [HD.Plugin.ExchangeHeroesCastle:1]
- `army.transfer` ai - `SplitArmy` (`src/h3/adv/ai_creatures.cpp`) = splitArmy <- SoD_SP gate [SoD_SP:1]
- `combat.action` combat - `BerserkTargets` (`src/h3/combat/battle_loop.cpp`) = army::getBerserkTargets <- HD+.On [HD+:1]
- `combat.action` combat - `GoBerserk` (`src/h3/combat/battle_loop.cpp`) = army::goBerserk <- HD+.On [HD+:1]
- `combat.action:instead` ai - `BerserkAttack` (`src/h3/combat/ai_melee.cpp`) = combatManager::berserkAttack <- HD+.On [HD+:1]
- `combat.action:instead` ai - `CastSpellChoice` (`src/h3/combat/ai_consider.cpp`) = type_AI_spellcaster::castSpell <- HD+.On [wzx_HW:1]
- `combat.action:instead` ai - `ConsiderSingleEnchantment` (`src/h3/combat/ai_enchant.cpp`) = type_AI_spellcaster::considerSingleEnchantment <- SoD_SP gate [SoD_SP:1]
- `combat.action:instead` ai - `DoSpellAi` (`src/h3/combat/ai_retreat.cpp`) = combatManager::doSpellAI <- HD+.On [HD+:1]
- `combat.action:instead` combat - `RemoveObstacle` (`src/h3/combat/movement.cpp`) = combatManager::removeObstacle <- HD+.On [HD+:1]
- `combat.battle_end` combat - `CheckWin` (`src/h3/combat/battle_loop.cpp`) = combatManager::checkWin <- SoD_SP gate [SoD_SP:1]
- `combat.battle_end` combat - `DoVictory` (`src/h3/combat/battle_end.cpp`) = combatManager::doVictory <- HD+.On, SoD_SP gate [HD+:3, SoD_SP:1]
- `combat.battle_end:instead` ai - module `src/h3/combat/auto_combat` = type_AI_combat_data::doAftermath <- SoD_SP.AINecromancy [SoD_SP:1] - **done 1/1**
- `combat.battle_start` adventure - `HumanTurn::DimensionDoor` (`src/h3/play/human_turn.cpp`) = advManager::dimensionDoor <- HD+.On, HD.Misc.BattleSaver [HD.TE:1]
- `combat.battle_start` adventure - `HumanTurn::DoEvent` (`src/h3/play/human_turn.cpp`) = advManager::doEvent <- HD+.On, HD.Misc.BattleSaver [HD.TE:1]
- `combat.battle_start` adventure - `Visit::DoCombat` (`src/h3/adv/object_visit_combat.cpp`) = advManager::doCombat <- HD+.On, HD.Misc.BattleSaver, HD.UI.Ext.CombatMgr, always [HD+:4, HD.TE:3]
- `combat.battle_start` adventure - module `src/h3/adv/adv_step` = advManager::moveHero <- HD+.On, HD.Misc.BattleSaver, HD.UI.ShowTimer [HD.TE:2]
- `combat.battle_start` combat - `DetermineCombatTerrain` (`src/h3/combat/battle_start.cpp`) = combatManager::determineCombatTerrain <- HD+.On [wzx_HW:1]
- `combat.battle_start` combat - `LoadArmies` (`src/h3/combat/battle_start.cpp`) = combatManager::loadArmies <- non-setting condition: [H3.CombatAnimation:1]
- `combat.battle_start` combat - `SetupCombat` (`src/h3/combat/battle_start.cpp`) = combatManager::setupCombat <- SoD_SP gate [SoD_SP:1]
- `combat.battle_start` system - module `src/h3/net/save_transfer` = TGzFile::TGzFile TGzFile::~TGzFile <- HD+.On, HD.Misc.BattleSaver [HD.TE:2]
- `combat.battle_start` ui:adventure-map - `HumanTurn::HeroScreenOpen` (`src/h3/play/human_turn.cpp`) = advManager::doAdvCommand <- HD+.On, HD.Misc.BattleSaver [HD.TE:1]
- `combat.cast_spell` combat - `CastSpell` (`src/h3/combat/cast_spell.cpp`) = combatManager::castSpell <- HD+.On, SoD_SP.AIMagicMirror [HD+:2, HD.TE:1, SoD_SP:1, wzx_HW:1]
- `combat.cast_spell` combat - `CombatManager::HandleCastWallSpell` (`src/h3/ui/combat/combat_manager.cpp`) = handleCastWallSpell <- SoD_SP gate [SoD_SP:1]
- `combat.cast_spell:instead` combat - `CombatManager::HandleCastSpell` (`src/h3/ui/combat/combat_manager.cpp`) = handleCastSpell <- SoD_SP gate [SoD_SP:1]
- `combat.cast_spell:instead` combat - `CombatManager::HandleCastWallSpell` (`src/h3/ui/combat/combat_manager.cpp`) = handleCastWallSpell <- SoD_SP gate [SoD_SP:1]
- `combat.cast_spell:instead` combat - `DemonicResurrection` (`src/h3/combat/battle_loop.cpp`) = combatManager::demonicResurrection <- HD+.On [HD.TE:1]
- `combat.cast_spell:instead` combat - `MirrorImage` (`src/h3/combat/cast_spell.cpp`) = combatManager::mirrorImage <- HD+.On [HD.TE:1]
- `combat.turn` combat - `CombatManager::Main` (`src/h3/ui/combat/combat_manager.cpp`) = combatManager::main <- HD+.On, SoD_SP gate, always [HD+:3, HD.Af:1, SoD_SP:1, wzx_HW:1]
- `combat.turn` combat - `CombatManager::ProcessCombatMsg` (`src/h3/ui/combat/combat_manager.cpp`) = combatManager::processCombatMsg <- HD+.On, HD.UI.HiRezCore [SoD_SP:1, wzx_HW:1]
- `combat.turn` combat - `GetCommand` (`src/h3/combat/human.cpp`) = combatManager::getCommand <- SoD_SP gate [SoD_SP:2]
- `combat.turn` combat - `GetControl` (`src/h3/combat/human.cpp`) = combatManager::getControl <- HD+.On [wzx_HW:1]
- `combat.turn` combat - `NewTurn` (`src/h3/combat/turn.cpp`) = army::newTurn <- SoD_SP gate [SoD_SP:1]
- `combat.turn` combat - `ProcessNextAction` (`src/h3/combat/battle_loop.cpp`) = combatManager::processNextAction <- HD+.On [HD+:2]
- `combat.turn` combat - module `src/h3/combat/battle_loop` = combatManager::resetRound <- HD+.On [wzx_HW:2]
- `combat.turn:instead` combat - `CombatManager::ProcessCombatMsg` (`src/h3/ui/combat/combat_manager.cpp`) = combatManager::processCombatMsg <- HD+.On, HD.UI.HiRezCore [wzx_HW:1]
- `combat.turn:instead` combat - `ProcessNextAction` (`src/h3/combat/battle_loop.cpp`) = combatManager::processNextAction <- HD.UI.HiRezCore [SoD_SP:1]
- `game.load` game - `LoadGame` (`src/h3/save/load_game.cpp`) = game::load <- HD+.On, SoD_SP gate [HD+:1, SoD_SP:1, wzx_HW:1]
- `game.load` game - `LoadGarrisonPool` (`src/h3/save/save_read.cpp`) = game::loadGarrisonPool <- SoD_SP gate [SoD_SP:2]
- `game.load` game - `LoadMapHeaderAt` (`src/h3/save/save_read.cpp`) = NewSMapHeader::load <- HD+.On [HD.TE:1]
- `game.load` game - `LoadMinePool` (`src/h3/save/save_read.cpp`) = game::loadMinePool <- SoD_SP gate [SoD_SP:2]
- `game.load` game - `LoadSavedGameData` (`src/h3/save/save_read.cpp`) = SavedGameHeader::load <- HD+.On [HD+:1, wzx_HW:1]
- `game.load` game - `LoadSignPool` (`src/h3/save/save_read.cpp`) = game::loadSignPool <- SoD_SP gate [SoD_SP:2]
- `game.load` game - `ReceiveSaveGame` (`src/h3/net/save_transfer.cpp`) = game::receiveSaveGame <- HD+.On [HD+:1]
- `game.load` game - module `src/h3/map/h3m_header` = NewSMapHeader::read <- HD+.On, SoD_SP gate [HD+:1, SoD_SP:1]
- `game.load:instead` game - `LoadGame` (`src/h3/save/load_game.cpp`) = game::load <- HD+.On [HD+:2, wzx_HW:1]
- `game.load:instead` game - `LoadSavedGameData` (`src/h3/save/save_read.cpp`) = SavedGameHeader::load <- HD+.On [HD+:1]
- `game.load:instead` game - module `src/h3/map/h3m_header` = NewSMapHeader::read <- HD+.On [HD+:1]
- `game.load:instead` hero - `ResetHeroSetup` (`src/h3/map/game_setup.cpp`) = HeroExtra::reset <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `App::NewMap` (`src/app/new_game.cpp`) = game::newMap <- HD+.On, always [HD.SoD:1, wzx_HW:1]
- `game.map_start` game - `BuildBuilding` (`src/h3/adv/town_buy.cpp`) = game::convertObject <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `CalcCellExtra` (`src/h3/map/h3m_place.cpp`) = NewfullMap::calcCellExtra <- HD+.On [HD+:1]
- `game.map_start` game - `InitNewGame` (`src/h3/ui/menu/lobby.cpp`) = game::initNewGame <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `LoadMap` (`src/h3/map/h3m_load.cpp`) = game::loadMap <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `NewMap` (`src/h3/map/newmap.cpp`) = game::newMap <- HD+.On, SoD_SP gate [SoD_SP:2, wzx_HW:4]
- `game.map_start` game - `ProcessRandomObjects` (`src/h3/map/h3m_random.cpp`) = game::processRandomObjects <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `RandomizeEvents` (`src/h3/map/h3m_randomize.cpp`) = game::randomizeEvents <- SoD_SP gate [SoD_SP:2]
- `game.map_start` game - `ReadHeroObject` (`src/h3/map/h3m_heroes.cpp`) = NewfullMap::readHeroData <- SoD_SP gate [SoD_SP:1]
- `game.map_start` game - `SetupFirstPlayer` (`src/h3/play/next_player.cpp`) = game::setupFirstPlayer <- HD+.On [HD+:1]
- `game.map_start` game - module `src/h3/save/load_game` = game::setupShipyards <- always [HD.SoD:1]
- `game.map_start:instead` game - `ClaimTown` (`src/h3/adv/ownership.cpp`) = game::claimTown <- HD+.On [wzx_HW:1]
- `game.map_start:instead` game - `GiveTroopsToNeutralTown` (`src/h3/adv/new_week.cpp`) = game::giveTroopsToNeutralTown <- HD+.On [wzx_HW:1]
- `game.map_start:instead` game - `SetupOrigData` (`src/h3/map/game_setup.cpp`) = game::setupOrigData <- HD+.On [HD+:1]
- `game.new_day` game - `NextPlayer` (`src/h3/play/next_player.cpp`) = game::nextPlayer <- HD+.On, SoD_SP gate, SoD_SP.MovementBugs [HD+:2, SoD_SP:4] - **done 4/6**
- `game.new_day:instead` game - `CheckForTimeEvent` (`src/h3/play/next_player.cpp`) = game::checkForTimeEvent <- HD+.On [HD+:1]
- `game.new_day:instead` game - `CheckForTownEvent` (`src/h3/play/next_player.cpp`) = game::checkForTownEvent <- HD+.On [HD+:1]
- `game.new_day:instead` game - `DoNewTurn` (`src/h3/play/next_player.cpp`) = game::doNewTurn <- HD+.On [HD+:1, wzx_HW:1]
- `game.new_week` game - `SetWeeklyRecruits` (`src/h3/map/newmap_recruits.cpp`) = game::setWeeklyRecruits <- HD+.On [wzx_HW:1]
- `game.new_week:instead` game - `SetWeeklyRecruits` (`src/h3/map/newmap_recruits.cpp`) = game::setWeeklyRecruits <- HD+.On [wzx_HW:1]
- `game.replay:instead` game - `ClearEventRecords` (`src/h3/play/next_player.cpp`) = game::clearEventRecords <- HD+.On [HD+:1]
- `game.replay:instead` game - `PlayRecordedEvents` (`src/h3/adv/event_replay.cpp`) = game::playRecordedEvents <- HD+.On, always [HD+:1, HD.Af:1, HD.SoD:1]
- `game.replay:instead` game - `ReplayErase` (`src/h3/adv/event_replay.cpp`) = type_record_erase::replay <- always [HD.SoD:1]
- `game.replay:instead` game - `ReplayPlayerDeath` (`src/h3/adv/event_replay.cpp`) = type_record_player_death::replay <- HD+.On [HD+:1]
- `game.replay:instead` game - type_record_hide_hero::undo (not ported) <- always [HD.SoD:1]
- `game.save` game - `Game::SaveGame` (`src/app/adventure.cpp`) = saveGame <- HD+.On [HD+:1, wzx_HW:1]
- `game.save` game - `SaveBoatPool` (`src/h3/save/save_game.cpp`) = game::saveBoatPool <- HD+.On [HD+:1]
- `game.save` game - `SaveCreatureBanks` (`src/h3/save/save_game.cpp`) = saveObjectVector <- HD+.On [HD+:1]
- `game.save` game - `SaveFullMap` (`src/h3/save/save_map.cpp`) = NewfullMap::save <- HD+.On [HD+:1]
- `game.save` game - `SaveGarrisonPool` (`src/h3/save/save_game.cpp`) = game::saveGarrisonPool <- SoD_SP gate [SoD_SP:1]
- `game.save` game - `SaveMapHeader` (`src/h3/save/save_game.cpp`) = NewSMapHeader::save <- SoD_SP gate [SoD_SP:1]
- `game.save` game - `SaveMinePool` (`src/h3/save/save_game.cpp`) = game::saveMinePool <- SoD_SP gate [SoD_SP:1]
- `game.save` game - `SaveSavedGameHeader` (`src/h3/save/save_game.cpp`) = SavedGameHeader::save <- HD+.On [HD+:1]
- `game.save` game - `SaveSignPool` (`src/h3/save/save_game.cpp`) = game::saveSignPool <- SoD_SP gate [SoD_SP:1]
- `game.save` game - module `src/h3/save/save_game` = game::save <- HD+.On [HD+:6, wzx_HW:1]
- `game.save:instead` game - `SaveGame` (`src/h3/save/save_game.cpp`) = game::saveGame <- HD+.On [HD+:1]
- `game.save:instead` game - `SaveSavedGameHeader` (`src/h3/save/save_game.cpp`) = SavedGameHeader::save <- HD+.On [HD+:1]
- `game.save:instead` game - module `src/h3/save/save_game` = game::save <- HD+.On, SoD_SP gate [HD+:1, SoD_SP:1, wzx_HW:1]
- `game.turn_start` adventure - `PopupPlayerTurnInfo` (`src/h3/net/net_game.cpp`) = popupPlayerTurnInfo <- HD+.On [HD+:1]
- `game.turn_start` adventure - `StartLocalPlayerTurn` (`src/h3/net/net_game.cpp`) = advManager::startLocalPlayerTurn <- HD+.On [HD+:4, HD.TE:1]
- `hero.artifact` hero - `EquipArtifact` (`src/h3/game/hero_state.cpp`) = hero::equipArtifact <- SoD_SP gate [SoD_SP:1]
- `hero.artifact` hero - `RemoveArtifact` (`src/h3/game/hero_level.cpp`) = hero::removeArtifact <- SoD_SP gate [SoD_SP:1]
- `hero.artifact:instead` hero - `EquipArtifact` (`src/h3/game/hero_state.cpp`) = hero::equipArtifact <- HD+.On [wzx_HW:1]
- `hero.hire` adventure - `Visit::Prison` (`src/h3/adv/object_visit_owned.cpp`) = advManager::doEventPrison <- SoD_SP.Hireable [SoD_SP:1] - **done 1/1**
- `hero.hire` game - `CreateTownHeroes` (`src/h3/map/newmap_heroes.cpp`) = game::createTownHeroes <- HD+.On [wzx_HW:2]
- `hero.hire` game - `ReplaceRecruit` (`src/h3/adv/ai_hire.cpp`) = game::replaceRecruit <- HD+.On [HD+:1]
- `hero.hire` game - `SetRandomHeroArmies` (`src/h3/game/hero_state.cpp`) = game::setRandomHeroArmies <- HD+.On [wzx_HW:2]
- `hero.hire` game - `StartingHeroId` (`src/h3/map/h3m_heroes.cpp`) = game::getStartingHeroId <- HD+.On [wzx_HW:1]
- `hero.hire` hero - `InitializeHeroFromSetup` (`src/h3/map/newmap_heroes.cpp`) = hero::initialize <- SoD_SP gate [SoD_SP:1] - **done 1/1**
- `hero.hire` hero - `PlaceHeroInPlay` (`src/h3/adv/ownership.cpp`) = hero::placeInMap <- HD+.On, SoD_SP.Hireable [SoD_SP:1, wzx_HW:1] - **done 1/2**
- `hero.hire:instead` game - `GetNewHeroId` (`src/h3/map/newmap_recruits.cpp`) = game::getNewHeroId <- SoD_SP gate [SoD_SP:1]
- `hero.level_up` hero - `CheckLevel` (`src/h3/game/hero_level.cpp`) = hero::checkLevel <- HD+.On [wzx_HW:1]
- `network.CAdvMgrNetMsgHandler` network - `NetMsgHandlerPause::HandleNetMsg` (`src/h3/net/net_game.cpp`) = CAdvMgrNetMsgHandler::handleNetMsg <- HD+.On, always [HD+:2, HD.Af:1]
- `network.CDPlayHeroes` network - `DPlayHeroes::PollRemote` (`src/h3/net/remote.cpp`) = CDPlayHeroes::pollRemote <- HD+.On [HD+:1]
- `network.CHotSeatDlg` network - `HotSeatDialog::HotSeatDialog` (`src/h3/ui/menu/multiplayer_window.cpp`) = CHotSeatDlg::CHotSeatDlg <- always [HD.TE:1]
- `network.CNetPlayerHandler` network - `LobbyWindow::AddNewPlayer` (`src/h3/ui/menu/lobby.cpp`) = CNetPlayerHandler::addNewPlayer <- HD+.On [wzx_HW:1]
- `network.CNetPlayerHandler` network - `LobbyWindow::SetNextPlayer` (`src/h3/ui/menu/lobby.cpp`) = CNetPlayerHandler::setNextPlayer <- HD+.On [wzx_HW:2]
- `network.CNetPlayerHandler` network - CNetPlayerHandler::deletePlayer (not ported) <- HD+.On [wzx_HW:1]
- `network.CNewPlayerUpdateProc` network - `NewPlayerUpdateProc::Finish` (`src/h3/ui/menu/lobby_net.cpp`) = CNewPlayerUpdateProc::finish <- HD+.On [wzx_HW:2]
- `network.CSingleSelectionChatEdit` network - `LobbyWindow::SendChat` (`src/h3/ui/menu/lobby_net.cpp`) = CSingleSelectionChatEdit::sendChat <- HD+.On [HD+:1]
- `network.CSwapMgrNetMsgHandler` network - `SwapNetMsgHandler::HandleNetMsg` (`src/h3/ui/screens/hero_meeting.cpp`) = CSwapMgrNetMsgHandler::handleNetMsg <- HD+.On, always [HD+:1, HD.Af:1]
- `network.CTurnDuration` network - `TurnDuration::IsExpired` (`src/h3/adv/turn_duration.cpp`) = CTurnDuration::isExpired <- HD+.On [HD+:1]
- `network.TMultiPlayerWindow` network - `MpInputDialog::OnWidgetDeselect` (`src/h3/ui/menu/multiplayer_window.cpp`) = TMultiPlayerWindow::onWidgetDeselect <- HD+.On [HD+:1]
- `network.TMultiPlayerWindow` network - `MultiPlayerWindow::MultiPlayerWindow` (`src/h3/ui/menu/multiplayer_window.cpp`) = TMultiPlayerWindow::TMultiPlayerWindow <- HD+.On [HD+:1]
- `network.advManager` network - `LoadRemote` (`src/h3/net/net_game.cpp`) = advManager::loadRemote <- HD+.On [HD+:1]
- `network.combatManager` network - `HandleCombatPlayerDrop` (`src/h3/net/net_combat.cpp`) = combatManager::handleCombatPlayerDrop <- HD+.On [HD+:1]
- `network.handlePlayerDrop` network - `HandlePlayerDrop` (`src/h3/net/net_game.cpp`) = handlePlayerDrop <- HD+.On [HD+:1, HD.TE:1]
- `network.onPlayerDropUpdateMsg` network - `OnPlayerDropUpdateMsg` (`src/h3/net/net_game.cpp`) = onPlayerDropUpdateMsg <- HD+.On [HD+:1]
- `network.sendChat` network - `SendChat` (`src/h3/ui/advmap/adv_chat.cpp`) = sendChat <- HD+.On [HD+:1]
- `network.transmitRemoteData` network - `TransmitRemoteData` (`src/h3/game/remote_local.cpp`) = transmitRemoteData <- HD+.On [HD+:2]
- `network.transmitRemoteDataDPID` network - `TransmitRemoteDataDpid` (`src/h3/game/remote_local.cpp`) = transmitRemoteDataDPID <- HD+.On [HD+:1]
- `network.updateCurrentPlayers` network - `UpdateCurrentPlayers` (`src/h3/net/net_game.cpp`) = updateCurrentPlayers <- HD+.On [HD+:1]
- `rmg.generate` rmg - `BuildZoneBoundaries` (`src/h3/rmg/boundaries.cpp`) = type_random_map_generator::propagateZoneDistances <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `GenerateToFile` (`src/h3/rmg/generator.cpp`) = TRandomMapRequest::generateToFile <- HD+.On [wzx_HW:4]
- `rmg.generate` rmg - `Generator::BuildRoadCostMap` (`src/h3/rmg/roads_rivers.cpp`) = type_random_map_generator::buildRoadCostMap <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::CalculateQuestZoneDistances` (`src/h3/rmg/placement.cpp`) = type_random_map_generator::calculateQuestZoneDistances <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::ConnectZones` (`src/h3/rmg/connections.cpp`) = type_random_map_generator::connectZones <- HD+.On [wzx_HW:2]
- `rmg.generate` rmg - `Generator::CreateMonolithConnection` (`src/h3/rmg/connections.cpp`) = type_random_map_generator::createMonolithConnection <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::Generate` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::generate <- HD+.On [wzx_HW:2]
- `rmg.generate` rmg - `Generator::GeneratePrison` (`src/h3/rmg/objects.cpp`) = type_prison_def::generate <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::MarkZoneBoundaryObstacles` (`src/h3/rmg/connections.cpp`) = type_random_map_generator::markZoneBoundaryObstacles <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::RepairWaterZoneBorders` (`src/h3/rmg/connections.cpp`) = type_random_map_generator::repairWaterZoneBorders <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - `Generator::WriteMap` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::writeMap <- HD+.On [wzx_HW:6]
- `rmg.generate` rmg - `Generator::WriteMapHeader` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::writeMapHeader <- HD+.On, SoD_SP gate [HD+:3, SoD_SP:1, wzx_HW:5]
- `rmg.generate` rmg - `InitializeZones` (`src/h3/rmg/zones.cpp`) = type_random_map_generator::initializeZones <- HD+.On [HD+:1]
- `rmg.generate` rmg - `LoadTemplates` (`src/h3/rmg/rmg_template.cpp`) = type_random_map_generator::loadTemplates <- HD+.On [wzx_HW:3]
- `rmg.generate` rmg - `Placer::FilterZonePositions` (`src/h3/rmg/zones.cpp`) = type_random_map_generator::filterZonePositions <- HD+.On [wzx_HW:2]
- `rmg.generate` rmg - `Placer::PositionZone` (`src/h3/rmg/zones.cpp`) = type_random_map_generator::positionZone <- HD+.On [wzx_HW:1]
- `rmg.generate` rmg - module `src/h3/rmg/generator` = t_abstract_random_generator::t_abstract_random_generator type_random_map_generator::type_random_map_generator <- HD start-up: exe version / module gate, HD+.On [HD:1, HD+:1, wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::Generate` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::generate <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::GeneratePrison` (`src/h3/rmg/objects.cpp`) = type_prison_def::generate <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::ReleaseObject (src/h3/rmg/objects.cpp)` = FUN_00534590 <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::SelectPrisonHero` (`src/h3/rmg/placement.cpp`) = type_random_map_generator::selectPrisonHero <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::WriteMap` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::writeMap <- HD+.On [HD+:1]
- `rmg.generate:instead` rmg - `Generator::WriteMapHeader` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::writeMapHeader <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - `Generator::WriteObjectBase` (`src/h3/rmg/generator.cpp`) = type_object::write <- HD+.On [wzx_HW:1]
- `rmg.generate:instead` rmg - module `src/h3/rmg/generator` = type_random_map_generator::type_random_map_generator <- HD+.On [wzx_HW:1]
- `town.build` town - `InitializeBuildings` (`src/h3/map/town_setup.cpp`) = initializeBuildings <- HD+.On [wzx_HW:2]
- `town.build:instead` town - `CreateBuilding` (`src/h3/game/town_state.cpp`) = town::createBuilding <- SoD_SP gate [SoD_SP:1]
- `town.recruit` town - `RunTavern` (`src/h3/ui/screens/tavern.cpp`) = doTavern <- SoD_SP gate [SoD_SP:1]
- `town.recruit:instead` town - `RecruitManager::Main` (`src/h3/ui/screens/recruit_window.cpp`) = recruitUnit::main <- HD+.On [HD+:2, wzx_HW:1]
- `town.recruit:instead` town - `RecruitManager::Open` (`src/h3/ui/screens/recruit_window.cpp`) = recruitUnit::open <- HD+.On [wzx_HW:1]
- `town.recruit:instead` town - `Update` (`src/h3/town/recruit.cpp`) = recruitUnit::update <- HD+.On [wzx_HW:1]
- `town.visit` town - `TownViewEnd` (`src/h3/adv/hero_context.cpp`) = town::view <- SoD_SP gate [SoD_SP:1]

#### option_branch (68 points)

- `adventure` adventure - module `src/h3/map/h3m_quests` = TSeerHut::read <- SoD_SP gate [SoD_SP:2]
- `adventure.move` adventure - `Search::CheckTownPortal` (`src/h3/adv/pathfinder.cpp`) = searchArray::checkTownPortal <- SoD_SP.AICheats [SoD_SP:1] - **done 1/1**
- `adventure.move` adventure - `Search::EnterTrigger` = 0x0056b270 <- HD+.On [wzx_HW:1]
- `adventure.visit_object` adventure - `Visit::CombatMonsterEvent` (`src/h3/adv/object_visit_combat.cpp`) = advManager::combatMonsterEvent <- HD+.On, SoD_SP.CreaturesSplit, SoD_SP.Vanish [HD+:1, SoD_SP:2] - **done 1/3**
- `adventure.visit_object` adventure - `Visit::MapEvent` (`src/h3/adv/object_visit_boxes.cpp`) = advManager::handleMapEvent <- SoD_SP.EventBug [SoD_SP:2]
- `ai.adventure_turn` ai - `AiArrangeArmy` (`src/h3/adv/ai_creatures.cpp`) = aiArrangeArmy <- HD+.On [HD.TE:4]
- `ai.adventure_turn` ai - `AiAttemptMove` (`src/h3/adv/ai_move.cpp`) = aiAttemptMove <- SoD_SP.AICheats [SoD_SP:1] - **done 1/1**
- `ai.adventure_turn` ai - `PurchaseBuilding` (`src/h3/adv/ai_end_turn.cpp`) = type_AI_player::purchaseBuilding <- SoD_SP.AICheats [SoD_SP:1] - **done 1/1**
- `ai.value` ai - `AiValueOfEvent` (`src/h3/adv/ai_event.cpp`) = aiValueOfEvent <- HD+.On [HD+:2]
- `ai.value` hero - `Eval::LuckIncrease` (`src/h3/adv/ai_event.cpp`) = hero::luckIncreaseValue <- HD+.On [HD+:2]
- `combat.action` adventure - `FindCombatPath` (`src/h3/combat/combat_path.cpp`) = searchArray::findCombatPath <- HD+.On, SoD_SP.BerserkAI [HD+:3, SoD_SP:1]
- `combat.action` combat - `CastEnchanterSpell` (`src/h3/combat/next_army.cpp`) = army::castEnchanterSpell <- SoD_SP.EnchantersFix [SoD_SP:2] - **done 2/2**
- `combat.action` combat - `ChooseFaerieDragonSpell` (`src/h3/combat/next_army.cpp`) = army::chooseFaerieDragonSpell <- HD+.On [HD+:2]
- `combat.battle_end` ai - module `src/h3/combat/auto_combat` = type_AI_combat_data::doAftermath <- HD+.On, SoD_SP.AINecromancy [HD+:2, SoD_SP:1] - **done 1/3**
- `combat.battle_start` combat - `SetupAndLoadObstacles` (`src/h3/combat/battle_start.cpp`) = combatManager::setupAndLoadObstacles <- SoD_SP.AnchorBug [SoD_SP:1]
- `combat.battle_start` render - `DrawFrame` (`src/h3/ui/combat/combat_screen.cpp`) = combatManager::drawFrame <- SoD_SP.AnchorBug [SoD_SP:2]
- `combat.cast_spell` combat - `CombatManager::HandleCastWallSpell` (`src/h3/ui/combat/combat_manager.cpp`) = handleCastWallSpell <- SoD_SP gate [SoD_SP:2]
- `combat.cast_spell` combat - `DamageWall` (`src/h3/combat/siege.cpp`) = combatManager::damageWall <- SoD_SP.Earthquake [SoD_SP:1] - **done 1/1**
- `combat.cast_spell` combat - `MirrorImage` (`src/h3/combat/cast_spell.cpp`) = combatManager::mirrorImage <- HD+.On, SoD_SP.CloneBug [HD+:1, SoD_SP:1]
- `combat.turn` combat - `NextArmy` (`src/h3/combat/next_army.cpp`) = combatManager::nextArmy <- SoD_SP gate [SoD_SP:1]
- `game` game - `CheckEndGame` (`src/h3/game/victory.cpp`) = checkEndGame <- HD+.On [HD+:1]
- `game` game - `FindSummonableBoat` (`src/h3/adv/hero_magic.cpp`) = game::getHeroBoat <- always [HD.SoD:1]
- `game` game - `IsLocalHuman` (`src/h3/adv/adv_manager.cpp`) = playerData::isLocalHuman <- always [HD.SoD:1]
- `game` game - `Visit::RandomLith` (`src/h3/adv/object_visit_moves.cpp`) = game::getRandomLith <- HD+.On, SoD_SP gate [SoD_SP:1, wzx_HW:2]
- `game` game - module `src/h3/adv/object_visit` = game::getRandomLithExit <- HD+.On [wzx_HW:2]
- `game.load` game - `LoadSavedGameData` (`src/h3/save/save_read.cpp`) = SavedGameHeader::load <- HD+.On [wzx_HW:1]
- `game.map_start` game - `NewMap` (`src/h3/map/newmap.cpp`) = game::newMap <- SoD_SP gate [SoD_SP:1] - **done 1/1**
- `game.map_start` game - `RandomizeEvents` = 0x004c1f8b <- HD+.On [wzx_HW:1]
- `game.map_start` game - `ReadMapObject` (`src/h3/map/h3m_objects.cpp`) = NewfullMap::readObject <- HD+.On [HD+:1]
- `game.new_week` game - `SetCannedRumour` (`src/h3/map/newmap_tail.cpp`) = game::setCannedRumour <- HD.Fix.Crit.Tavern.Rumors [HD.SoD:1] - **done 1/1**
- `game.replay` game - `PlayRecordedEvents` (`src/h3/adv/event_replay.cpp`) = game::playRecordedEvents <- HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose [HD.SoD:1]
- `hero` hero - `LearnSecondarySkill` (`src/h3/game/hero_state.cpp`) = hero::giveSS <- HD+.On [wzx_HW:1]
- `hero.fusion` adventure - `DispatchEvent` (`src/h3/adv/object_visit.cpp`) = advManager::dispatchEvent <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - `DoEventShipyard` (`src/h3/adv/object_visit.cpp`) = advManager::doEventShipyard <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - `LoadObjectTypeTable` (`src/h3/game/adventure_data.cpp`) = InitializeAdvObjectTypeTraitsTable <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - `Search::Directions` (`src/h3/adv/pathfinder.cpp`) = searchArray::testPossibleDirections <- SoD_SP.HeroFusion [SoD_SP:2]
- `hero.fusion` adventure - `SeedPosition` (`src/h3/adv/pathfinder.cpp`) = searchArray::seedPosition <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - `SplitArmy` (`src/h3/ui/screens/split_window.cpp`) = armyGroup::splitArmy <- HD+.On, SoD_SP.HeroFusion [HD+:1, SoD_SP:1]
- `hero.fusion` adventure - `Step::ValidMove` (`src/h3/adv/adv_step.cpp`) = advManager::validMove <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - `Visit::Hero` (`src/h3/adv/object_visit_heroes.cpp`) = advManager::doEventHero <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` adventure - module `src/h3/adv/adv_step` = advManager::moveHero <- SoD_SP.HeroFusion [SoD_SP:2]
- `hero.fusion` game - `App::LoadGame` (`src/app/new_game.cpp`) = game::loadGame <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` game - `NewMap` (`src/h3/map/newmap.cpp`) = game::newMap <- HD+.On, SoD_SP.HeroFusion [HD+:1, SoD_SP:1, wzx_HW:3]
- `hero.fusion` game - `ReadFullMap` (`src/h3/save/save_read.cpp`) = NewfullMap::load <- SoD_SP.DisablePlague, SoD_SP.HeroFusion [SoD_SP:1]
- `hero.fusion` game - `Visit::RandomLith` (`src/h3/adv/object_visit_moves.cpp`) = game::getRandomLith <- SoD_SP.HeroFusion [SoD_SP:1]
- `hero.hire` game - `CreateTownHeroes` (`src/h3/map/newmap_heroes.cpp`) = game::createTownHeroes <- HD+.On [HD+:1]
- `hero.hire` hero - `InitializeHeroFromSetup` (`src/h3/map/newmap_heroes.cpp`) = hero::initialize <- HD.Fix.Crit.RandHeroRandCreatures [HD.SoD:1] - **done 1/1**
- `movement.pathfinder` adventure - `Search::Directions` (`src/h3/adv/pathfinder.cpp`) = searchArray::testPossibleDirections <- SoD_SP.MovementBugs [SoD_SP:1] - **done 1/1**
- `network.CAnimatedDlg` network - `AnimatedDialog::TickAnimation` (`src/h3/ui/net_dialogs.cpp`) = CAnimatedDlg::tickAnimation <- HD+.On [HD.TE:1]
- `network.CHotSeatEdit` network - `MpInputEdit::OnKeyPress` (`src/h3/ui/menu/multiplayer_window.cpp`) = CHotSeatEdit::onKeyPress <- always [HD.TE:1]
- `network.CNewPlayerUpdateProc` network - `NewPlayerUpdateProc::Tick` (`src/h3/ui/menu/lobby_net.cpp`) = CNewPlayerUpdateProc::tick <- HD+.On [HD.TE:1]
- `network.CWaitForReadyPlayersDlg` network - `WaitForReadyPlayersHandle` (`src/h3/net/net_game.cpp`) = CWaitForReadyPlayersDlg::handleMessage <- HD+.On [HD.TE:2]
- `network.save_transfer` network - `ReceiveSaveGame (src/h3/net/save_transfer.cpp)` = FUN_004cc240 <- HD+.On [HD+:1, HD.TE:1]
- `network.save_transfer` network - `TransmitSaveGame (src/h3/net/save_transfer.cpp)` = FUN_004caec6 <- HD+.On [HD+:2, HD.TE:1]
- `rmg.file_name` rmg - `Generator::Generate` (`src/h3/rmg/generator.cpp`) = TRandomMapRequest::generate <- HD.Misc.RenameRandMap [HD.TE:1]
- `rmg.file_name` rmg - `Generator::WriteMapHeader` (`src/h3/rmg/generator.cpp`) = type_random_map_generator::writeMapHeader <- HD.Misc.RenameRandMap [HD.TE:2]
- `rmg.file_name` rmg - `LobbyWindow::OnBeginGame` (`src/h3/ui/menu/lobby.cpp`) = TSingleSelectionWindow::onBeginGame <- HD.Misc.RenameRandMap [HD.TE:1]
- `rmg.generate` rmg - `GenerateToFile` (`src/h3/rmg/generator.cpp`) = TRandomMapRequest::generateToFile <- HD.Fix.RMG.StartingHeroInPrison [HD.SoD:1]
- `rmg.generate` rmg - `Generator::SelectPrisonHero` (`src/h3/rmg/placement.cpp`) = type_random_map_generator::selectPrisonHero <- HD.Fix.RMG.StartingHeroInPrison [HD.SoD:1]
- `rmg.generate` rmg - `InitializeZones` (`src/h3/rmg/zones.cpp`) = type_random_map_generator::initializeZones <- HD+.On [HD+:1]
- `rmg.generate` rmg - `LobbyWindow::GenerateRandomMap` (`src/h3/ui/menu/lobby.cpp`) = TSingleSelectionWindow::generateRandomMap <- HD.Fix.Crit.RMG.AnyUnknownErrors, HD.Fix.RMG.StartingHeroInPrison [HD.SoD:2]
- `rmg.generate` rmg - module `src/h3/rmg/generator` = type_witch_hut::write <- HD+.On [HD+:1]
- `rng` adventure - `Visit::CreatureBankEvent` (`src/h3/adv/object_visit_banks.cpp`) = advManager::creatureBankEvent <- HD+.On, SoD_SP.OriginalRNG [HD+:1, SoD_SP:1]
- `rng` adventure - `Visit::DoCombat` (`src/h3/adv/object_visit_combat.cpp`) = advManager::doCombat <- HD+.On, SoD_SP.BattleQueuePanel, SoD_SP.OriginalRNG [HD+:2, SoD_SP:2]
- `rng` game - `Random::Range` (`src/h3/core/random.cpp`) = random <- SoD_SP.OriginalRNG [HD+:1, SoD_SP:1]
- `rng` game - rand (not ported) <- SoD_SP.OriginalRNG [HD+:1, SoD_SP:1]
- `town.recruit` town - `Update` (`src/h3/town/recruit.cpp`) = recruitUnit::update <- HD+.On [HD+:1]
- `ui:combat-screen` ui:combat-screen - `OpenBattle` (`src/h3/combat/battle_start.cpp`) = combatManager::open <- SoD_SP.CombatObstacles [SoD_SP:1]

## Unknowns

**None left (2026-11-27): option unknown 327 -> 0, kind unknown 2 -> 0.** How they were closed:

- **The HD stand's run-time install conditions** (`tools/scripts/hd_stand_installs.py`, `stand_installs.csv`): the stand
  starts HD exactly as the game does and writes patcher_x86's dump; it ran once with the reference install's `sod.ini` and once
  per variant with one setting changed (32 runs: `<HD+>`, `<Graphics.Mode>` 0-4, `<UI.HiRezCore>`,
  `<Misc.BattleSaver>`, `<Misc.TournamentSaver>`, `<HD.QuickCombat>`, the cursor / transition / clip / army-mode /
  threads / CPU / hero-info settings, each of the 14 `<HD+.Settings>` fields flipped alone). An injection missing
  under a variant is installed only under the other value. Results:
  - **HD.True32's 175** (and its one statically tied hook): installed only with `<Graphics.Mode>` 4 or 5
    (`HD.Option.ColorMode`; modes 0-3 run HD at 16 bpp: `HD.BPP` = 16). Kind render, as before. HD.MCR's 16 need mode
    5 alone (mode 4 drops them); modes 6 and 7 are not valid (HD's start-up stops before the dump). Four HD.SoD
    hooks and one SoD_SP hook also need a 32-bit mode.
  - **HD+'s 146 not tied**: 144 are installed only with `<HD+> = 1` (`HD+.On`); so are HD+'s 51 "always" and 14 of
    its 15 "non-setting" ones: the HD+ instance holds no patch at all with `<HD+> = 0`. The last three (patch ids
    2946-2948: the system options window and checkEndGame, which were not tied, and the combat options window) are
    installed later in the game, not at start-up (the stand's dump never has them): tied to `HD+.On` by the instance
    (override basis "HD+ instance (late install)").
  - **wzx_HW is loaded only with `<HD+> = 1`**: all 211 of its injections (187 were "always", 21 "non-setting")
    disappear with `<HD+> = 0` (the `mod.HWrules.*` variables too). So do 58 of HD.TE's (30 "always", the turn
    timer's `HD.UI.ShowTimer` 16, the battle saver's 7...) and 3 SoD_SP hooks; HD.TE's 99 visit hooks stay installed
    either way.
  - `<UI.HiRezCore> = 0` also removes 1 HD+, 1 HD.Af, 1 HD.TE, 1 wzx_HW, 1 HD.MCR and 6 SoD_SP hooks besides the
    HD.SoD ones tied statically (the extra option is added to their row).
  - **`<HD+.Settings>` installs nothing**: no field changes the dump; the handlers read the fields at run time.
    Three fields are mirrored in HD's shared variables (the dump's variable list): field 0 = `HD+.Option2`,
    field 6 = `HD+.TimerWaitOk`, field 11 = `HD+.PvP`; `HD+.ReplayableQB` (1) and `HD.UI.ReplayOwnTurn` follow
    none of the single flips. Which handler reads which field: block A0b part 1 (`hd-plus-handlers.md`,
    `re/patchmap/hd_plus_handlers.csv`): 26 injections read a field, all lobby / network / timer / replay code.
  - `<Misc.TournamentSaver> = 1` adds one HD.TE and one HD+ hook (not in the reference install's dump: the option is 0 there).
- **By hand** (overrides with a `basis`):
  - wzx_HW's two one-byte patches (were kind unknown) are bytes of MSVC switch index tables: **0x4c1f8b** in
    `game::randomizeEvents`' table (0x4c1f64 + object type - 4): type 43, the one-way monolith entrance, takes the
    case of type 44 (exit) instead of the default, so the entrances are added to the exit pools (`lith_exits`);
    **0x56b270** in `searchArray::enter_trigger`'s table (0x56b24c + type - 8): type 44, the exit, takes the case of
    type 43, so the path search enters exits as entrances. Together a HeroesWorld monolith rule, installed with
    `<HD+> = 1` (wzx_HW); kind option_branch (`game.map_start`, `adventure.move`). To check in a game whether it acts
    outside HW games (`mod.HWrules.InGameFeatures` = 0 in the reference install's settings).
  - HD 0x4f3d20 (`_HD3_.dll`'s HiHook on shutDown, first of a chain with HD+'s two): always on, HD's own teardown:
    not_needed. MegaPack_Rus 0x57a283: with the pack (installed under every variant).
  - The four hooks outside the exe: SoD_SP's two LoHooks are inside **HD_SOD.dll** (HD's updateRadar,
    +0x16d56 and +0x17e63; the second only in a 32-bit mode), its HiHook is on **user32!CreateDialogParamA**
    (+0x2c600), all with SoD_SP loaded; H3.TextColor's LoHook (0x3244939 in the reference install's process) is installed later in
    the game, inside HD_TC2.dll's 32-bit character drawing. What each does: `hd_mod.md` "SoD_SP's own option windows and its
    last rows".
- **Driven by no setting, kind by location only** (unchanged; the rule's best guess, to confirm per handler before
  porting): SoD_SP's 153 gate-only handlers (fixes without an option, or reading one through a helper), HD.TE's 112
  always-on hooks (99 in the visits), HD.SoD's 98, H3.LodTable's 102.
- 35 injections in functions we did not port (listed above).

Re-verifying (after an HD update, or for another ini): `python -I tools/scripts/hd_stand_installs.py run <repo>
<HD copy> <out dir>` (a copy of the game folder, never `Original\`; its sod.ini is restored afterwards), then `compare`
and `hd_injection_map.py`; for one hand-made ini, run the stand with `H3_HD_DUMP=<file>` and the `list` command.

## What the catalogue in `hd_mod.md` missed

Added to the catalogue (`hd_mod.md` "The option catalogue", 2026-11-27): **`HD+.On`** (ini `<HD+>`: HD+'s master
switch; it also gates wzx_HW and 58 of HD.TE's hooks), **`HD.Option.ColorMode`** (ini `<Graphics.Mode>`: HD.True32
with 4 and 5, HD.MCR with 5), the `HD+.Settings` fields mirrored in HD's variables (`HD+.Option2`, `HD+.TimerWaitOk`,
`HD+.PvP`), **`HD.Fix.DefFrame.Draw.ExceptionHandlerOn`** (an SEH guard in four sprite-drawing functions: not needed
by our drawing, kept as a no-op option), **`HD.Fix.Font.HighlightedText`** and **`HD.Fix.Font.NegativeShift`** (font
drawing fixes: render), **`HD.Option.NewSoundLibs`** (soundManager::open; the catalogue's "Sound.NewerLibraries" is
probably its ini name - not checked), `HD.Rez.Y`, and the modules without an entry: **HD.TE's 99 visit hooks**
(installed with and without `<HD+>`; probably the turn timer around the visits' dialogs - to confirm per handler),
**HD.Af** (6: adventure-map window, net handlers, combat main, playRecordedEvents), **HD.Suits** (2:
advManager::main, the hero screen), **H3.CombatAnimation**'s loadArmies hook (besides TurboAnimation), H3.TextColor's
hooks (fonts), ExchangeHeroesCastle's town-screen hook.

Still open there:
- SoD_SP behaviour without an option: done by block A0a (`hd-sodsp-handlers.md`): each of the 154 gate rows has an
  override with a `basis` (loaded only 97, the save format 19, the map maker's features 10, the settings dialog 9,
  `[other] Development` 6, the FindMe state 5, options through helpers / the quick-spell panel 8); the save chunk
  (extended format with header version 0x1f, and a fake global timed event) is documented there. SoD_SP's 100 direct
  exe writes (`re/patchmap/sodsp_direct_writes.csv`, FixTurretBug's and FixCreaturesOverflow's stubs among them) are
  not in this map yet: patcher_x86's dump does not see them.
- Options in the catalogue with no injection of their own (read at run time by handlers or by HD's renderer; the
  stand confirms none of them changes what is installed): FixTurretBug, FixCreaturesOverflow (naked stubs behind
  SoD_SP's direct jumps, traced in `hd-sodsp-handlers.md`),
  BattleQueueText, `UI.QuickArmyManagementMode`, `UI.DarkTransitions`, `UI.ClipCursor`, `Graphics.SystemCursors`,
  `Graphics.Threads`, `Sys.CPU.ReduceUsage`, `UI.Battle.ShowAlwaysHeroInfo`, `HD.QuickCombat`; `HD.Misc.TournamentSaver`
  adds one HD.TE and one HD+ hook when on (0 in the reference install's settings, so not in the dump).

## Next

1. Which `HD+.Settings` field each HD+ handler reads (the handlers through the stand's jump scan `H3_HD_JUMPS=1` and
   their pseudocode): the run-time options inside the 223 HD+ injections. HD.TE's 99 visit hooks and SoD_SP's 153
   gate-only handlers still have their kind by location only.
2. The modifier pipelines and events above are the phase 7 API of `h3::mod` (3.5): start with `hero.primary_skill`,
   `resources.*`, `movement.*`, `growth.*` (group A already uses them as helper calls) and the `game.save/load` chunk
   events (format compatibility: SoD_SP's and HD's save tails must survive our load and save).
3. When a block ports an option, add its injections to `hd_options.h`; the script's `mod_done` column follows. After
   an HD update re-run `hd_stand_installs.py run` / `compare` and this script.
