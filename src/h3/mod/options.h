#pragma once
// The behaviour options of our HD Mod / SoD_SP mod (re/notes/hd_mod.md). Each option mirrors one setting of HD Mod
// (_HD3_Data\Settings\*.ini) or SoD_SP (SoD_SP.ini [options]) and is diff-tested in both states against the original
// exe with HD Mod and its packs loaded (tests/difftest/hd_stand.h). All off: the original game.
#include <cstdint>
#include <map>
#include <string>

namespace h3::mod {

struct Options {
    // SoD_SP 1.19.3.x. It installs its hooks unconditionally when the pack is loaded (`loaded`: its fixes that have no
    // option) and checks its [options] at run time (a byte each, re/patchmap/sodsp_handler_options.csv). The options
    // below act only when `loaded` is set (SodSp(option) below). Most handlers apply only in single player: they ask
    // game::isMultiplayer (Multiplayer() below).
    struct SodSp {
        // The pack is loaded: its fixes without an option are in force. Each is listed at its hook:
        //  - perWeek's monster growth (LoHook 0x4c8872): see adv::GrowMonster.
        //  - hero::placeInMap and doEventPrison's heroMayBeHiredBy bit (0x4d7bf0, 0x4a3d14): see Hireable.
        //  - writeMapHeader's description names each town choice by the chosen town (0x54a4a2): rmg/generator.cpp.
        bool loaded = false;
        // FixResourcesOverflow: a resource gain that would pass 2^31 - 1 stops there instead of wrapping (and the
        // negative result then becoming 0). Single player only (not game::isMultiplayer: remote or hot seat).
        // Hooks: hero::giveResource and game::giveTimeEventReward (AddResource), game::perDay (AddIncome), the trade
        // window's purchase (AddResource), the sell window (FixSoldResources).
        bool fixResourcesOverflow = false;
        // FixPrimaryOverflow: a primary skill gain that would pass 127 (and wrap to a negative value) stops at 127.
        // Single player only. LoHooks on the stores of: the Marletto Tower, Garden of Revelation, Mercenary Camp,
        // Star Axis, the Arena, the Library of Enlightenment, the Schools of Magic and War, the Scholar, the Pandora's
        // boxes and events (giveBlackBoxReward), the seer huts' reward, town::applySpecialBuildingEffect's four
        // buildings and hero::equipArtifact's bonuses. See AddPrimary; hero::checkLevel's (LevelUpPrimary) and
        // combatManager::initNonVisualVars' six (SkipTownCombatBonus).
        bool fixPrimaryOverflow = false;
        // MovementBugs (single player and multiplayer alike): hero::getMobility counts the Castles' lighthouses of
        // the hero's owner only, not every Castle's (LoHook 0x4e4d40; LighthouseCounts). Not ported: its hooks in
        // searchArray::testPossibleDirections 0x4b2855, game::nextPlayer 0x4c7196, hero::deallocate 0x4da26b,
        // TSeerReward::getValue 0x573ed2 and advManager::moveHero 0x480158.
        bool movementBugs = false;
        // Vanish: in single player, combatMonsterEvent's survivors of a monster of one creature type are all its
        // stacks (getCreatureTotal(type) counted the base type only: when the upgraded stack alone survived, the
        // monster vanished). LoHook 0x4ac5f5; see VanishCountsAll.
        bool vanish = false;
        // Earthquake: in single player, combatManager::damageWall does not immobilize the stack of a tower's
        // armySlot when that stack's index in its side (+0xf8) is 0 — a tower without a stack of its own points at the
        // defender's first stack, which the original froze when the wall section fell (LoHook 0x465656).
        bool earthquake = false;
        // EnchantersFix (single player and multiplayer alike): army::castEnchanterSpell's target test looks at each of
        // the side's stacks, not the first one again and again (LoHooks 0x447da5, 0x447e53;
        // combat/next_army.cpp).
        bool enchantersFix = false;
        // DisablePlague, DisableDoubleGrowth: perMonth's Range(1, 10) (HiHook 0x4c8c1e) gives 0 — an ordinary month —
        // in single player instead of 10 (the plague) or 6..9 (a month of a creature: double growth); with both on,
        // always 0. See MonthRoll.
        bool disablePlague = false;
        bool disableDoubleGrowth = false;
        // DisableWeeklyGrowth: perWeek's Range(1, 4) (HiHook 0x4c848e) gives 0 in single player: no week of a
        // creature (its +5 growth).
        bool disableWeeklyGrowth = false;
        // Hireable: in multiplayer the new owner's bit in heroMayBeHiredBy[hero] (game+0x4dfb4, a bitset<8> per hero,
        // set by hero::placeInMap and the prison) is not set. In single player SoD_SP never sets it, whatever the
        // option (a fix of the loaded pack). See MarkHeroHired.
        bool hireable = false;
        // AINecromancy: the computer's quick battles raise skeletons from the loser's army as it was before the battle
        // (AiNecromancyLoserLast). Single player only.
        bool aiNecromancy = false;
        // FastBattleBugs: two fixes of the computer's quick battle (see FastBattleBugs below).
        bool fastBattleBugs = false;
        // AICheats: the computer player's own advantages the original gives it by mistake are taken away (see
        // AiCheatsDeathKnight and the others below).
        bool aiCheats = false;
        // AdmiralBugFix: boarding and landing with the Admiral's Hat keep the movement's share by SoD_SP's records
        // of the maxima (h3/mod/sodsp_movement.h), single player and multiplayer alike.
        bool admiralBugFix = false;
        // NagaBank: the Naga Bank rewards sulfur instead of gems (the bank table after crbanks.txt is read:
        // game/adventure_data.cpp; the game's own table already has sulfur, a modded one may not).
        bool nagaBank = false;
        // FixTurretBug: the arrow tower's damage is multiplied by the target's shooting reduction
        // (army::computeDefenderDamageReduction) instead of divided by it, in single player. SoD_SP's naked stubs
        // (re/notes/hd-sodsp-handlers.md: chooseBallistaTarget 0x41e39e, 0x41e4da; keepAttack 0x46593e) put `fmul`
        // where HD's regenerated exe has `fdivr`. The GOG exe we match already multiplies (docs/findings.md: keepAttack
        // and chooseBallistaTarget are two of the regenerated exe's 9 changed functions), so the option shows only
        // where the mods' exe is in force: see TowerReducedDamage.
        bool fixTurretBug = false;
        // FixCreaturesOverflow: creature counts that the original moves through 16 bits keep their 32 bits
        // (CreatureCount16), and advManager::doWhirlpool's weakest stack is chosen by a 64-bit count * fight value
        // (WhirlpoolWide). Single player and multiplayer alike (in a multiplayer game SoD_SP's four stubs jump to HD+'s
        // HD.TE hook at the site when one is installed; HD+ is not modelled).
        bool fixCreaturesOverflow = false;
        // AnchorBug: in single player, 40 of the 91 obstacle shapes get their "drawn here"
        // bit (obstacleBits 0x01) moved from the anchor to one of their cells after setupAndLoadObstacles
        // (HiHook 0x465e70, handler 0x10002f20), and drawFrame draws such an obstacle shifted back to where the
        // anchor would have drawn it (LoHooks 0x4941fe, 0x494523, handler 0x100031d0). See AnchorMoveOf.
        bool anchorBug = false;
        // AIMagicMirror: in single player, a computer hero's single-target spell aimed at an enemy stack under Magic
        // Mirror is turned onto a random stack of the caster's side by the mirror's chance, as the human's is
        // (combatManager::castSpell HiHook 0x5a0140, handler 0x1000b0c0). See AiMagicMirror.
        bool aiMagicMirror = false;
        // QCoverflow: the computer's army values and quick battles do not go negative when a sum passes 2^31 - 1
        // (re/notes/hd-logic-specs.md 5). Splice HiHooks on armyGroup::getAIValue 0x44a950 (only its 46 real calls:
        // QcOverflowArmyValue) and type_AI_combat_data::getAttack 0x426390 (QcOverflowAttack); call hooks on
        // initializeCreatures' push_back 0x42443b (QcOverflowTotal) and aiValueOfCombat's adjustArmy 0x4274d4
        // (QcOverflowKeepCounts, the only one asking game::isMultiplayer). The sums the exe inlines stay raw.
        bool qcOverflow = false;
        // SoD_SP.ini [other] Development (byte 0x1006666d, not one of the 40 [options]; default 0, also in SoD_SP's
        // shipped ini): the fixes "in development". The one in a combat file: doVictory's "the winner keeps one
        // creature" pass skips clones and summoned stacks (LoHook 0x476e12, handler 0x10010350).
        bool development = false;
        // EventBug: in single player, advManager::handleMapEvent forgets a one-time event the visible hero stands on
        // (LoHook 0x4a0c22, handler 0x100135b0: the hero's record of the object under it cleared), so the event does
        // not come back when the hero leaves. See EventBugClearUnder.
        bool eventBug = false;
        // CombatObstacles (option 7): a visible battle's screen opens with the C runtime's random numbers at the seed
        // setupCombat gave them (HiHooks 0x463606 and 0x4626cf, the opening sound's draw): nothing drawn between the
        // two changes the battle. Off (or multiplayer), HD+'s generator chooses the sounds and idle animations
        // (h3/mod/hdplus.h ShownStream).
        bool combatObstacles = false;
        // HD+'s handlers stand behind the options here (h3/mod/hdplus.h). Not an option: set with `loaded` in the game;
        // the stand's runs without HD+ leave it off. Without SoD_SP it is Options::Hd::plus that puts the handlers in
        // force (HdPlusBehind).
        bool hdPlus = false;
        // OriginalRNG (option 9): off (or multiplayer), HD+ draws safeRandom from its own generator (0x61842c) and mixes
        // the map's name into a creature bank's seed (0x4abba9); off, a battle without a seed gets one of its place
        // (0x4ad160). mod::SafeStream, PlaceSeed, SeedBattle.
        bool originalRng = false;
        // CreaturesSplit (option 8): off (or multiplayer), HD+ mixes the map's name into the seed that splits a
        // wandering monster into stacks (0x4ac2d6). mod::PlaceSeed.
        bool creaturesSplit = false;
        // CloneBug (option 26): on in single player, the original places a clone; else HD+ keeps it off the cells of the
        // cloned stack itself and off the cell in front of a double-wide one (0x5a70c1; combat/cast_spell.cpp).
        bool cloneBug = false;
        // BerserkAI (option 10): on in single player, the original berserk's attack and the original search of the attack
        // cells for a berserk stack and for the computer's; else HD+'s (0x422440, 0x4b352f; combat/ai_melee.cpp,
        // combat_path.cpp). HD+'s berserk target choice (0x445305, 0x4454fd) runs in both states.
        bool berserkAi = false;
        // HeroFusion (option 37): keeps two heroes off one cell (h3/mod/sodsp_fusion.h). The Border Gate's traits byte
        // (blocksLanding of type 212) follows it at newMap / loadGame (SodSpSession::fusionTraits); the guards of
        // splitArmy, heroSwap, the prison, getRandomLith, testPossibleDirections and validMove are single player only,
        // the shipyard's and canLand's are not.
        bool heroFusion = false;
        // Block B1 part 2: the combat screen (h3/ui/combat/sodsp_hints.h; re/notes/hd_mod.md "Block B1 part 2"). Display
        // only: none of them changes a battle's result.
        // ShowHitPoints (option 14): the hint line over a stack ends with its top creature's hit points.
        bool showHitPoints = false;
        // ShowMoveSequence (option 15): the hint line over a stack ends with its place in the round's order of moves.
        bool showMoveSequence = false;
        // CombatCoordinates (option 13): the hint line ends with the cell under the pointer (letter and number), and
        // for a melee attack the cell the attacker will stand on.
        bool combatCoordinates = false;
        // CombatRMBTextbox (option 12): in single player a right click on a stack of a side that is not the local
        // human's leaves its window open after the button is released (LoHook 0x476445, handler 0x1000a980).
        bool combatRmbTextbox = false;
        // RealKills (option 20): in single player the results window's losses leave out clones and summoned stacks
        // (LoHook 0x4708f7, handler 0x1000afa0). The experience and the necromancy are counted elsewhere: unchanged.
        bool realKills = false;
        // QuickSpellPanel (21), BattleQueuePanel (22): the panels beside the battle on a screen of 1076 x 630 or more
        // (h3/ui/combat/sodsp_panels.h), single player only. BattleQueueText (23): the queue shows the stacks' cells
        // in place of their counts.
        bool quickSpellPanel = false;
        bool battleQueuePanel = false;
        bool battleQueueText = false;
        // TurboAnimation (option 16): the spells' animations and a summoned stack's appearance get shorter with the
        // combat speed (TurboDelay).
        bool turboAnimation = false;
        // The pack H3.CombatAnimation, loaded beside SoD_SP (no option of its own): waiting creatures keep playing
        // their standing sequence (ui/combat/combat_screen.cpp AnimateWaitingStacks). It draws from the game's random
        // sequence, so a battle's rolls differ from the same battle without it.
        bool combatAnimation = false;
        // SpellDetails (option 18): a spell's description in the book (not the hover line) gets SoD_SP's extra line -
        // healing, hit points, bonus, percent, movement cost, elementals - and Land Mine and Fire Wall their damage
        // (LoHook 0x59bfbe, handler 0x1000aa10); Fire Wall's and Magic Arrow's shown damage take the hero's spell
        // specialty (LoHook 0x59c002, handler 0x1000ace0). Only the text: the spells themselves are unchanged
        // (ui/screens/spellbook.cpp SpellDescription).
        bool spellDetails = false;
        // SoD_SP.ini [color]: the names (or #rrggbb) of the {~colour} tags in the combat texts. The tags are drawn by
        // H3.TextColor's part of the fonts (block B6).
        std::string colorHitPoints = "H3Orange";
        std::string colorKillAll = "H3Green";
        std::string colorKillSome = "H3Red";
        std::string colorMoveSequence = "H3Yellow";
        std::string colorBattleCoord = "Black";
        // Block B3 part 1: the adventure screen (re/notes/hd_mod.md "Block B3 part 1"); all of it single player only.
        // ResourcesFormat (option 11): long numbers are easier to read: the resource bar 0x5591b9 (h3/mod/number_text.h
        // SodSpBarNumber), a message box's resource icon 0x4f55f8 and a quest's resources 0x571709 (SodSpCommas).
        bool resourcesFormat = false;
        // AIMinimap (option 29): the computer's shield does not cover the minimap during its turns
        // (game::showHeroesLogo's HiHook 0x4ca440, handler 0x10017770) and advManager::updateRadar draws on as in a
        // human's turn (LoHook 0x100177e0 on the radar's playerData::isHuman tests): ui/advmap/adv_radar.cpp.
        bool aiMinimap = false;
        // AdventureCoordinates (option 19): the status line of a hovered map cell ends with its coordinates; with Alt
        // held it tells the way's movement cost instead of the object (LoHook 0x40d0db, handler 0x1000ae20):
        // ui/advmap/adv_hover.cpp SodSpRolloverText.
        bool adventureCoordinates = false;
        std::string colorAdventureCoord = "H3Cyan";
    } sodsp;

    // HD Mod (HD_SOD.dll) settings of _HD3_Data\Settings\sod.ini. HD installs a setting's injections at start-up
    // when it is on (here: whether the behaviour is in force).
    struct Hd {
        // HD.Fix.Crit.RandHeroRandCreatures [1]: hero::initialize(setup) turns the random creature codes of a placed
        // hero's custom army into its town's creatures (map/newmap_heroes.cpp).
        bool fixRandHeroRandCreatures = false;
        // HD.Fix.Crit.Tavern.Rumors [1]: game::setCannedRumour copies the rumour it marked used, not the one at the
        // random number's index (map/newmap_tail.cpp).
        bool fixTavernRumours = false;
        // HD.Fix.RMG.StartingHeroInPrison [1]: the random map generator's prisons hold a hero neither used nor one of
        // the seats' starting heroes the lobby recorded (mod::RmgLobbyHeroes, sodsp_state.h): the lobby's seat loop
        // records them (LoHook 0x586634, HD_SOD 0x01034870), generateToFile builds the exclusion from the record
        // (LoHook 0x54c4db, 0x010348c0) and selectPrisonHero picks among the rest in ascending order with Range
        // (HiHook 0x54b5f0, 0x01034790). rmg/placement.cpp, ui/menu/lobby.cpp.
        bool fixRmgStartingHeroInPrison = false;
        // HD.Fix.Crit.RMG.AnyUnknownErrors [1]: a fault inside TRandomMapRequest::generate (HiHook 0x5866f2 on the
        // lobby's call, handler 0x01039290: SEH around the call) gives HD's "RMG.UnknownError" message and the result
        // -1 (no map, the lobby stays). Ours: the generator's rmg::NotReproduced (where the original reads or writes
        // outside memory) caught in LobbyWindow::GenerateRandomMap (ui/menu/lobby.cpp); off: the refusal.
        bool fixRmgAnyUnknownErrors = false;
        // HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose [1]: game::playRecordedEvents' replay call (LoHook 0x49d5b1,
        // handler 0x01037c60) skips type_record_move_hero / hide_hero / show_hero records whose player is outside
        // 0..7 (their setPlayer would point outside the players). With HD.SoD loaded its replay (sodReplay) replaces
        // the whole function and this hook never runs. adv/event_replay.cpp.
        bool fixReplayAi7Days = false;
        // The following are HD.SoD's always-on hooks (no setting: in force whenever HD.SoD is loaded). Fields here so a
        // run (and the HD stand) can have each one or not; the mod's "hd" pack sets them all.
        //
        // HiHook 46 on game::playRecordedEvents 0x49d410 (handler 0x0103ba80, body 0x0104a2a0; never calls the
        // original): records whose player is outside 0..7 are neither undone nor replayed, the tile vision is
        // snapshot before and restored after the replay, only Esc interrupts the drawing and every poll that did not
        // interrupt is followed by process1WindowsMessage; the kept hero / town context takes no id below -1.
        bool sodReplay = false;
        // LoHooks 0x41d4e0 / 0x41d98b on advManager::townGate (handler 0x01037b20): below level 2 (the nearest
        // town) the question "TownPortalConfirmation" (the town's name) before the teleport; any answer but OK ends
        // the cast with nothing done. play/human_turn.cpp.
        bool sodTownPortalConfirm = false;
        // HiHook 0x4ce5c0 on game::getHeroBoat (handler 0x010486a0): an occupied boat not found gives HD's one
        // process-wide dummy boat (zeroed, +0x24 = 1) instead of NULL (HeroBoatDummy). adv/ownership.cpp,
        // adv/adv_step.cpp.
        bool sodHeroBoatDummy = false;
        // LoHook 0x4c02aa on game::newMap(path, name) +0xca (handler 0x0103bd00), after newMap(stream) returned: a
        // second game::clearEventRecords - every record newMap pushed (the shroud and show-hero records, the
        // placement's) is dropped. Not on the campaign's path (it calls newMap(stream) itself). app/new_game.cpp.
        bool sodNewMapClearRecords = false;
        // LoHook 0x4bc92b on game::setupShipyards +0x13b (handler 0x01048370): a hero on the cell whose saved
        // location (+7) is outside the map is not restored there: m_valid = 0 and the loop's own cell gets the saved
        // object, entrance bit and data (the town of type 98 with data != -1 loses its visitor, entrance bit or not).
        // save/load_game.cpp.
        bool sodShipyardsOffMap = false;
        // HiHooks 0x4d7950 / 0x4d7840 on type_obscuring_object::restoreCell / obscureCell (handlers 0x01048b30,
        // 0x01048cb0): nothing done when the saved location (restore) or the object's x, y, z (obscure) is outside
        // the map (x, y outside 0..size - 1, z outside 0..underground). mod::HdCellOutside; see its callers.
        bool sodCellGuards = false;
        // HD.Af's repair of the map's objects (HiHooks 0x5ff5e0 and 0x49d410; always on with the pack): hero lists,
        // garrisons, taverns and map cells that contradict each other are put right before the adventure window is
        // drawn and after a replay. adv/hd_map_repair.cpp.
        bool mapRepair = false;
        // HD+'s three hooks on the computer's creature swapper (HD+ = 1 in the shipped files; no setting of their own): a
        // creature of no town keeps its alignment -1 with the Angelic Alliance (LoHooks 0x42c778 / 0x42c8ad, handlers
        // 0x010987e0 / 0x01098810; the original's bitset::test throws and ends the game) and valueOfAddingArmy gives no
        // negative value (HiHook 0x42c830, 0x010992b0). adv/ai_creatures.cpp.
        bool aiSwapper = false;
        // HD+'s hooks and patches on the windows and the texts that hang on nothing but HD+ = 1 (the shipped files; no
        // setting of their own). Set with the HD group, as `loaded`. re/notes/hd_mod.md "HD+: the town and the other
        // windows".
        //  - The hints, the right-click windows, the kingdom panel, the end-turn and next-hero buttons, the hall, the
        //    recruit window and the town list read the player shown at this computer (g_curWatchPlayer), not the player
        //    in turn (0x40cba9 ..., HD_SOD 0x01098840): mod::ShownPlayer.
        //  - A town, its heroes, portal and market when it is not one's turn or not one's own (0x01099400, 0x0109db20,
        //    0x010999d0, 0x01099a20, 0x010997e0); the artifact seller's rates of the cell shown (0x0109dbc0); the
        //    army window's attack of a shooter (0x5f37ea).
        //  - The colours of the player names in game.pal (0x0104f890), a text field's background in its present size
        //    (0x5bb7f3), a click on a web address (0x01076000).
        //  - wzx_HW's Esc for the quest log (HW_SOD 0x10004d80).
        //  - The battle's rules and the other handlers without a flag (h3/mod/hdplus.h HdPlus).
        // Not a row: set with `loaded` in the game; the stand sets it by its item HdPlus=1.
        bool plus = false;
        // HD+'s and wzx_HW's rules on the adventure map (HD+ = 1 in the shipped files, no setting of their own; the rows
        // "adventure-rules", "ai-rules" and "save-format" of re/tasks/mods-later-rows.csv; re/notes/hd_mod.md "HD+'s
        // and wzx_HW's map rules"). mod::HdMapRules().
        bool mapRules = false;
        // Their part for the computer players: whole creature counts (HD.TE), the plain luck in the values of luck
        // objects, two-way use of one-way monoliths in the search. mod::HdAiRules().
        bool aiRules = false;
        // HD's sound settings (block HD-D2; re/notes/hd-render-system.md 2.6, re/notes/hd_mod.md "Block D2"). Registry
        // rows: HD-R's, after the merge.
        //
        // HD.Option.AsyncSounds: no sound waits. soundManager::waitSample, clearMemSample and waitEndSample return
        // at once (HiHooks 0x59a1c0 / 0x59a710 / 0x59a7c0, handler 0x010364f0); loadPlaySample becomes
        // launchSample(name, -1, 3), a "battle*" name with the music volume's low byte set marking the battle music
        // state 1 (HiHook 0x59a770, 0x010364a0; av::HdBattleMusicState); combatManager::open skips its combat music
        // while that state is 1 (0x462c65, 0x01036500); a released "battle*" sample makes it 2 (H3WavFile's vftable +4,
        // 0x01036540); castSpell's Quicksand / Land Mine and army::attackWall play their placement / hit sample by
        // launchSample(name, -1, 3) and neither load, wait for nor dispose of it (0x5a067e / 0x5a088c / 0x445eb9,
        // 0x5a071a / 0x5a0934 / 0x445fe8 and the NOPs 0x5a07e1, 0x5a0814, 0x5a0a03, 0x5a0a37, 0x4461e7). Host effects
        // only (which samples play, on which channel, whether the caller waits): no game state changes.
        bool asyncSounds = false;
        // HD.Option.MusicPatch: the 18 bytes at ENG 0x684af8 (the Miles output format: 22050 Hz mono in the ENG
        // exe) become 44100 Hz, 16 bits, stereo - the GOG reference's own values (av::SoundState::sampleRate...): on
        // and off play alike here (nothing to port).
        bool musicPatch = false;
        // HD.Option.NewSoundLibs: a 6-byte NOP of the Miles version check in soundManager::open (0x599b31); ours
        // has no such check (nothing to port).
        bool newSoundLibs = false;
        // HD.UI.MapGrid (block B0): LoHook 0x40f509 on advManager::completeDraw (handler HD_SOD 0x01037ce0), at the
        // join after the river / road / underlay passes (the puzzle map's skip lands there too), before the object
        // shadows: while HD's toggle HD.DrawMapGrid (mod::HdDrawMapGrid) is set, the 32-pixel grid of the map view
        // is darkened into the screen (ui/advmap/adv_draw.cpp DrawMapGrid). The toggle is HD's adventure-map popup's
        // "mapgrid.def" button (HD_SOD 0x0101b490, button 0xf: shown when this is on), which HD.UI.Ext.AdvMgr
        // installs (block B3); it starts off.
        bool mapGrid = false;
        // Block B0 part 2: HD.UI.AdvMgr.SkipMapMsgs (HD's variable, read at run time by HD.TE's always-installed
        // hooks, FUN_010ba530; re/notes/hd_mod.md "Block B0"). A human's visit shows no message box at the 94 hooked
        // `CALL normalDialog` sites (HiHooks -> 0x010b2870, the generic line through normalDialog's HiHook
        // 0x010b3080): the text (or its first line, or a site's own line) goes to the adventure bottom view for 7 s
        // with HD's icons (adv/object_visit_hd.cpp, ui/advmap/adv_window.cpp HdStatusLayout). It also skips three
        // questions (LoHooks): a dwelling's "recruit?" of the 1- and 4-creature dwellings (0x4a17b7 -> 0x010b1ea0),
        // the refugee camp's (0x4a42e9 -> 0x010b1fa0) and the war machine factory's (0x4aa2b4 -> 0x010b1f60): the
        // recruit window opens at once. The system options window's "animate spellbook" check box becomes "Show
        // object messages" (0x5b1aa0, 0x5b3450, 0x5b2dd5; ui/screens/system_options.cpp).
        bool skipMapMessages = false;
        // Block B1 part 1 (the combat screen). HD.UI.Ext.CombatMgr bit 2 (HD.TE's installer 0x010ba530): Q finishes
        // the battle as a quick combat, its 30-round stop, the human hero's spell turns skipped meanwhile
        // (combat/hd_quick_finish.h: doCombat 0x4ad160, main 0x473a00, doSpellAI 0x422f20, checkWin 0x475c20);
        // and (block B1 part 1b, ui/combat/hd_hover.h) the hover parts: a stack's reach under Ctrl / Shift, the
        // two-hex creatures' hover shadow, the attack hexes, the tactics phase's stack pick (updateMouseGrid
        // 0x493f10, checkSetMouseDirection 0x474330, drawBackground 0x4939d3, processNextAction 0x4786b0, main).
        bool extCombatMgr = false;
        // Bit 1 of the same setting (HD.SoD; block C4, ui/combat/combat_window.h CombatBarLook): the 66-line combat bar
        // with a hint line of its own, so the battle log keeps its two lines; the log in a window (a click on the log,
        // the key H), the mouse wheel over it. On a screen of 664 lines or more, as HD (ScreenLayout::TallHdWindows).
        bool bigCombatBar = false;
        // HD.Fix.Cosmetic's combat part (22 patches 0x46b2ce..0x46bbc4): hd_cbar.pcx / hd_copla.pcx and the bar's buttons
        // a pixel or two aside. At every size.
        bool cosmeticCombatBar = false;
        // HD.UI.Battle.ShowAlwaysHeroInfo (HD_SOD 0x020cba64): on a screen wider than 955, while the creature information
        // of the battle's options is on, the heroes' panels stay beside the field (ui/combat/combat_window.h
        // HeroInfoStays, CombatManager::Main: hooks 0x46c9c0, 0x473a00). The key I turns it on and off.
        bool alwaysHeroInfo = false;
        // HD.Option.AskQB (HD's run-time variable: 1 without HD+, 0 with it): with extCombatMgr, a network battle of the
        // local human against a non-human with quick combat on asks "Quick Combat?" first; No fights it on the screen.
        bool askQuickBattle = false;
        // HD+.ReplayableQB (always 1 outside a network game; no key in the files): after a battle against the computer
        // the results window can throw the result away and the battle is fought again (h3/combat/hd_replay.h).
        bool replayBattle = false;
        // HD.QuickCombat (HD's variable, 1 when the ini has no such key; HD.TE's HiHooks 0x5b1aa0 -> HD_SOD 0x01099ff0
        // and 0x5b3450 -> 0x0109a050): the Quick Combat box of the system options is this setting, and HD+'s doCombat
        // handler (0x01089dc3) copies it into g_config.quickCombat before every battle.
        bool quickCombat = false;
        // HD.UI.CombatMgr.CursorShadowAlwaysOn: combatManager::open's save, clear and restore of
        // g_config.showCombatMouseHex are NOPed (0x46262e, 0x462636, 0x462be5), so a quick combat no longer leaves the
        // hex shadow option off (combat/battle_start.cpp OpenBattle).
        bool cursorShadowAlwaysOn = false;
        // Block B2. HD.UI.Ext.SpellBook: the spell book at 800x600 with 24 spells per spread (ui/screens/spellbook.cpp,
        // re/notes/hd_mod.md "Block B2"): the constructor's HiHook 0x59c0f0 (HD_SOD 0x01013c10: the window 800x600,
        // centred, the widgets moved), 45 constructor patches (SpelBk2.pcx without player colours, the 3 x 4 grids
        // of the four widget kinds per page with new ids, the status bar HD_TStat.pcx), 18 gotoPage patches (24
        // slots, the slot's spell kept as a byte: an empty slot reads 255) and 58 windowHandler patches (the new
        // ids; the page turns' videos never play).
        bool spellBook = false;
        // Block B2 part 2. HD.UI.Ext.SpellScroll: a spell scroll shows its spell's picture (HD_SOD 0x01039830 builds
        // "def.SpScrArt", ui/hd_spell_scroll.h) where the original shows artifact.def's one scroll picture: the hero
        // screen's doll and backpack (HiHooks 0x4db200 -> 0x01039d00, 0x4db460 -> 0x01039c20), the dialogs' icons
        // (0x4f5540), the altar (0x4eb0d0, 0x562ad0), the hero meeting (0x5af290, 0x5af4e0), the kingdom overview
        // (0x51e21a, 0x51e241, 0x51e452, 0x51e476, 0x5229ff), the artifact merchant (0x5ea9d0, 0x5ff3a0) and the held
        // scroll's pointer (0x50cea0, App::SetPointer).
        bool spellScroll = false;
        // Block B0 part 3. The HD group is switched on (the registry's switch, not a row; set as sodsp.loaded is):
        // HD.TE's hooks that HD installs whatever its settings are in force - TBottomViewResourceMessage's
        // constructor HiHook 0x450ef0 -> HD_SOD 0x010b20a0 (ui/advmap/adv_window.cpp HdStatusLayout: a resource
        // message of a type outside 0..6, the game's own type -1 included, gets HD's layout) and the system options
        // window's "Show object messages" check box (0x5b1aa0, 0x5b3450, 0x5b2dd5: it replaces "animate spellbook"
        // and switches skipMapMessages).
        bool loaded = false;
        // Block B6: the system's widgets and the fonts (re/notes/hd_mod.md "Block B6").
        //
        // HD.Fix.Font.HighlightedText: a {highlighted} text stays highlighted on the string's next wrapped lines (the
        // original's flag is one line's): LoHooks 0x4b51f0, 0x4b50a8, 0x4b50b5 and the HiHook on font::DrawCharacter
        // 0x4b4f00 (HD_SOD 0x01036660). res/font.cpp.
        bool fixFontHighlight = false;
        // HD.Fix.Font.NegativeShift: a character from 0x80 with a negative margin at a line's edge is looked up with an
        // unsigned index (0x4b534a, 0x4b53e6: MOVSX -> MOVZX); the English original reads before its font. Our game
        // plays Russian texts and always uses the unsigned index, as the Russian exe does: on and off play alike
        // there. res/font.cpp.
        bool fixFontNegativeShift = false;
        // HD's pack H3.TextColor: "{~Name}text}" and "{~#RRGGBB}text}" in any drawn text give it a colour, and the
        // braces and '~' can be typed (LoHooks 0x4b51fa, 0x4b54d4, 0x4b5196, 0x4b4f74, patches 0x5bafb7, 0x57d394).
        // res/text_color.h, ui/widgets.cpp, ui/menu/lobby.cpp.
        bool textColors = false;
        // HD.UI.Ext.TextEditBox: bit 1, a typed key gives the character of the current keyboard layout (HiHook 0x4ec7c0
        // on inputManager::asciiConvert, HD_SOD 0x01038e20; ui/input.cpp); bit 2, the edit box's clipboard keys, word
        // moves and the mouse caret (HiHook 0x5bb500 on textEntryWidget::main, HD_SOD 0x01021bd0; ui/widgets.cpp).
        bool textEditBox = false;
        // HD.UI.MsgBox.DblClickSelect: a double click in a message box of a choice (types 7 and 10) presses Enter
        // (HiHook 0x4f6c00 on normalDialog, HD_SOD 0x0101b330; HD's window procedure 0x0101b090). app/hd_window.h.
        bool msgBoxDblClick = false;
        // HD.UI.MainMenu.ShowSysMenu: F5 or the middle mouse button opens the system options in the main menu, the game
        // type menu and the campaign choice (HiHooks 0x4fbda0, 0x4d5b50, 0x456fd0, HD_SOD 0x01039080).
        bool mainMenuSysMenu = false;
        // HD.UI.ClipCursor 1: while Ctrl is held the pointer cannot leave the game's window (HD's window procedure;
        // HD_SOD 0x0101ada0). app/hd_window.h.
        bool clipCursor = false;
        // HD.UI.ClipCursor 2: Ctrl+Tab locks and unlocks the pointer in the window. Goes before clipCursor when both
        // are on (HD has one value of the setting).
        bool clipCursorToggle = false;
        // HD.SmoothMovement (Graphics.OpenGl.SmoothMovement; HD_VGL.dll 0x600098d0): a hero's walk drawn at every
        // refresh of the display. HD has it with an OpenGL output only, which it is not set to as shipped: off.
        bool smoothWalk = false;
        // Block B5 part 1 (the town screen; re/notes/hd_mod.md "Block B5"). HD.UI.Ext.TownMgr bit 1 (HD.SoD's
        // installer 0x0103c0b0): the town manager's main 0x5d3640 (HD_SOD 0x0100f670: the quick army management on
        // the strips with Shift / Ctrl / Alt, Ctrl on a portrait and F10 swap the two armies, G the thieves' guild, B
        // the marketplace from any town, Space moves or swaps the heroes), setArmyCommand 0x5c7800 (0x010109b0: a
        // hero's last stack moves all but one creature), doCommand 0x5d5010 (0x01010c60: the network owner checks,
        // commands 10 / 11) and the garrison window's handler 0x5d0d10 (0x010105f0: the same quick army management).
        bool extTownMgr = false;
        // UI.QuickArmyManagementMode (HD's HD.Option.ArmyMngMode): the quick army management's Shift splits in half
        // into the first empty slot and Ctrl+Alt moves a stack to the same slot first (1); 0 splits evenly and merges.
        bool quickArmyMode = false;
        // UI.RecruitDlg.AutoSet (HD.UI.RecruitDlg.AutoSet; HD.SoD's HiHooks 0x5502a0 -> 0x01038d30, 0x550d40 ->
        // 0x01038b20): the recruit window opens with one creature to buy (or, with recruitAutoSetMax, all it can),
        // the Max button toggles between all and one, a change of creature keeps the amount.
        bool recruitAutoSet = false;
        bool recruitAutoSetMax = false;  // UI.RecruitDlg.AutoSet.Max
        // Block B5 part 1b. Town.ShowAvailableCreatures (UI.Ext.TownMgr.AvailableInsteadGrowth), with extTownMgr: the
        // creature panel shows the creatures to recruit instead of the weekly growth (TextWidget 0x5c3fdd ->
        // HD_SOD 0x0100c680, setBonusDisplay 0x5c5f40 -> 0x0100c870); the growth is told in the status line (0x0100f670).
        bool showAvailable = false;
        // HD.Fix.Crit.MpNotMeTownQV (patch 0x5d4659): a right click on an empty cell of the town list during another
        // player's turn (the current player has fewer towns) shows nothing; the original reads a NULL town.
        bool fixTownQuickView = false;
        // Block D1: HD's own resource files (res/overlay.h, res/loader.cpp).
        // HD.SoD (always on): GetBitmap816's HiHook 0x55aa10, GetBitmap16's 0x55b22a and GetSprite's LoHook 0x55ca26
        // look a picture up among the loose files of _HD3_Data\Common before the archives (a .pcx as a .bmp), and the
        // fopen HiHook 0x619691 gives the loaders' "file on disk" branch the same files.
        bool commonFiles = false;
        // HD.Misc.Misc's GetSprite part (HiHook 0x55c9c0, the two message calls 0x55caa4 / 0x55cb23): a missing DEF is
        // default.def without a message box; the frames spells.def, CPRSMALL.def and FlagPort.def hold in the wrong
        // order are swapped when the DEF is loaded.
        bool defFallback = false;
        // HD.Fix.LodNotFoundExeptionOff: ResourceManager::Open's calls 0x55a5e6 / 0x55a6a1 do nothing.
        bool lodNotFoundOff = false;
        // HD.Fix.Crit.TextFilesBugs (HiHooks GetSpreadsheet 0x55c2b0, GetText 0x55bfe0): crtraits.txt with a third
        // plural column, a decimal comma in hctraits.txt, genrltxt.txt lines whose %s / %d differ from HD's reference.
        bool textFilesBugs = false;
        // HD.Misc.Misc's setGameDefaults part (HiHook 0x50b690 -> HD_SOD 0x010384a0): the preferences of a first
        // start: a window, combat speed 2 of 0..2, no automatic spells, the battle's grid, mouse hex, movement
        // shade and army information on, no first-run video test.
        bool firstRunDefaults = false;
        // Block B3 part 1 (the adventure screen; re/notes/hd_mod.md "Block B3 part 1").
        //
        // HD.UI.Ext.AdvMgr bit 1 (HD.SoD): the current hero's or town's army in the bottom panel is moved there with
        // clicks and the quick army management (processSelect 0x409740 -> HD_SOD 0x0101c290, processDeSelect 0x4099d0
        // -> 0x0101bef0, processRightSelect 0x402e70 -> 0x0101ccf0), the lists are reordered with Alt / Shift / Ctrl,
        // the wheel turns the town list, F5 or the middle button opens HD's menu (0x0101b490), G the thieves' guild,
        // B the marketplace, R the Dimension Door's frame (0x0101d850), D asks before a whole day of digging
        // (processSearch 0x40ebf0 -> 0x0101ac00). ui/advmap/hd_panel.h, ui/screens/hd_adv_menu.h.
        bool extAdvMgr = false;
        // HD.UI.Ext.AdvMgr bit 4 (HD.TE): the movement points in a hero's status line (0x010bd4c0) and in the box of a
        // right click on its movement bar (0x010bd8a0); an artifact on the map is named in the status line
        // (0x010b5280) and shown with its picture on a right click (0x010b4f80).
        bool advMovementHints = false;
        // HD.UI.ReplayOwnTurn: HD's menu gets the button that replays the player's own last turn (HD_SOD 0x01049f80).
        bool replayOwnTurn = false;
        // HD.UI.Ext.TownPortalDlg: Town Portal and the Castle Gate choose the town in HD's window (HD_SOD 0x01037a30 on
        // the TTownGateWindow calls 0x41d6db and 0x5d88a0; the window 0x01036ce0): ui/screens/hd_town_portal.h.
        bool townPortalDlg = false;
        // HD.SoD's quest log (no setting of HD's own: HD_SOD 0x0100c240 on doQuestLog 0x52e910): the quests in rows
        // with their pictures and the way to their places (ui/screens/hd_quest_log.h). SoD_SP's map maker can switch
        // it off (kFeaturePlainQuestLog).
        bool questLog = false;
        // HD.UI.Suits: nine remembered sets of worn artifacts on the keys 1..9 (h3/game/hd_suits.h).
        bool suits = false;
        // HD.Misc.BattleSaver: the game is saved to games\BATTLE before each battle (h3/adv/battle_saver.h).
        bool battleSaver = false;
        // HD.Fix.Cosmetic, the windows' part (the battle bar's is cosmeticCombatBar, the lobby's fixLobbyArrows): the
        // quick views in HD's frame and the player's colours (0x52efb0, 0x530600, 0x530cb0, 0x52fdd3), their place by
        // the lists (0x402f00, 0x402f49), the hill fort's and the university's colours (0x4e76b0, 0x5ef8d0), the
        // garrison window 3 lines higher (0x5cec51) and no adventure screen drawn under it (0x5d52cf).
        bool cosmetic = false;
        // HD.Misc.Misc: the wheel moves the scroll bar the pointer is level with (Slider's vftable, HiHook 0x5967d0 ->
        // HD_SOD 0x01023270).
        bool sliderWheel = false;
        // HD.Misc.Misc: the system options' restart asks for the map's file first (HiHook 0x5b3450 -> 0x01038540).
        bool restartCheck = false;
        // Block B4 (the scenario selection; re/notes/hd_mod.md "Block C3"): ui/menu/lobby.cpp.
        //
        // HD.Fix.Crit.ScenarioMgr.MapTime: the map's file time is shown for a new game's maps too (LoHook 0x58447f ->
        // HD_SOD 0x01037e30) and taken from the random maps' own list in their mode (LoHook 0x5844a9 -> 0x01037df0).
        bool fixLobbyMapTime = false;
        // HD.UI.Ext.ScenarioMgr.Folders (module HD.TE, HD_SOD 0x010b57a0..0x010b7240): the sub-folders of Maps and games
        // in the lists of the scenario, load and save windows, with scenarioSetup only (ui/menu/hd_folders.h HdFoldersOn).
        bool mapFolders = false;
        // HD.UI.Ext.ScenarioMgr: the right button on a file's row shows its whole name (part of 0x010c3110).
        bool mapFileNames = false;
        // HD.UI.Ext.ScenarioMgr itself (module HD.TE): a random map's template, teams and kinds of roads, the settings
        // kept between runs, the choice of a town and a hero by a click on their icons, the larger information about a
        // hero (ui/menu/hd_random_map.h, rmg/hd_setup.h).
        bool scenarioSetup = false;
        // HD.Misc.RenameRandMap: a generated map's file and title hold the players, the date and the template
        // (0x54c5b4, 0x58c057, 0x54a24d, 0x54a25d).
        bool renameRandomMaps = false;
        // HD+'s changes of the random map generator (0x536630, 0x53c47f, 0x53c4b0, 0x54a1a0, 0x54a50c, 0x54a52c), behind
        // `<HD+> = 1` (rmg/hd_setup.h).
        bool randomMapRules = false;
        // The module wzx_HW of HD+ (HW_SOD.dll): on a random map the town, the hero and the bonus of a computer's seat may
        // be chosen as well (0x58d385, 0x586d81, 0x586e57, 0x583b90, 0x583de6), and stay chosen (0x577f21, 0x581a85). The
        // town starts the game; the hero does not (0x4c9e03 lets it through, but beginNewGame passes the humans' only).
        bool computerHeroes = false;
        // Module HD.TE, always on: the second player of a hot seat has a name from the start and Enter begins the game
        // (0x512090, 0x50e1aa).
        bool hotSeatNames = false;
        // HD.Misc.TournamentSaver: each new day's automatic save is copied to a file named after the map and the date,
        // "[hotseat]" in a hot seat game (0x4c6dce -> HD_SOD 0x010bc9d0).
        bool dayStampSaves = false;
        // HD.Fix.Crit.MapsOver5000: getHeaders' array of found files grows past 5000 (0x582e3b, 0x582ee1, 0x582efd,
        // 0x582ff1, 0x583053).
        bool fixMapsOver5000 = false;
        // HD.Fix.Cosmetic's part in the scenario selection (0x57b521, 0x57b5cb, 0x57b675): the starting options' right
        // arrows are drawn released, not pressed. A row of its own: the rest of HD's setting is other windows'.
        bool fixLobbyArrows = false;
        // Block C6 (HD's extensions of the game's windows; re/notes/hd_mod.md "Block C6").
        // HD.UI.Ext.HeroDlg: the hero screen 0x4dd540, 0x4de980 (ui/screens/hd_hero_screen.cpp) and, of HD.Misc.Misc,
        // its specialty in two lines (0x4ded18, 0x4e11f2, 0x4e11f4, 0x4e11f6).
        bool heroScreen = false;
        // HD.UI.Ext.LvlUpDlg: 0x4f8f10, 0x4f9e10 (ui/screens/level_up.cpp).
        bool levelUpWindow = false;
        // HD.UI.Ext.SwapMgr (2, as shipped): 0x5aad90, 0x5ae780, 0x5af150, 0x5b0100, 0x5b10b0
        // (ui/screens/hd_hero_meeting.cpp).
        bool heroMeeting = false;
        // HD.UI.Ext.ArtMerchantDlg (both bits, as shipped): 0x5ee360, 0x5e5b30, 0x5ec280, 0x643ac4
        // (ui/screens/hd_sell_artifact.cpp).
        bool artMerchant = false;
        // HD.Fix.Crit.ArtMerchantDlg.Backpack: 0x5e5b30's other hook, the backpack's gaps closed first.
        bool fixMerchantBackpack = false;
        // HD.Fix.KingdomOverview.MultiDwelling: 0x520da0, 0x520dc6 (ui/screens/overview.cpp).
        bool kingdomDwellings = false;
        // HD.UI.Ext.CombatOptionsDlg: 0x46df00, 0x46f300, 0x4f0506 (ui/combat/hd_combat_options.cpp).
        bool extCombatOptions = false;
        // HD.UI.Tavern.InviteHero: 0x5d74b0, 0x5d7f30 (ui/screens/hd_tavern_invite.cpp), 0x4c83b1 (hd_invite.h).
        bool inviteHero = false;
    } hd;

    // Our own mod (h3/mod/our_mod.h): features of ours. A field is set only while the mod is on, so the code asks it alone.
    struct Ours {
        // E in a town with a garrison hero and a visiting hero opens their meeting: HD's pack ExchangeHeroesCastle (HiHook
        // 0x5d3640 -> 0x10001000, LoHook 0x4aac1b), which is no option of HD Mod's group for that reason.
        bool exchangeHeroes = false;
    } ours;
    // The Russian MegaPack's module (SUPER_RUS.DLL, HD.Pack.SuperRus): the places and sizes its pictures and texts
    // need. No setting: on for the whole run when a pack in use brings the module (hd_packs.h UseHdPacks), as HD
    // loads it at the start.
    bool superRus = false;
    // The game's texts are Russian (not a setting: the app sets it from the installed data). The Russian exe gives its
    // longer words more room than the English one, whose numbers the code has: the battle's hero panel (RUS 0x46c520),
    // the spell book's names (0x59c280), the level-up question (0x4f8c30), the quick hero view's counts (0x52ee00), the
    // battle stack's ability line (0x5f3b20), the scenario choice's and the campaign's allies (0x579980, 0x4591b0).
    // Off in the diff tests and on the stand: they compare with English exes.
    bool russianPlaces = false;
};

// The battle and morale lines that are in the exe, not in the game's text files: the English exe's. With the Russian
// game the app sets the Russian exe's (0x65fadc, 0x65fb00, 0x65fb80, 0x6874c0), with the russianPlaces above.
struct ExeTextLines {
    std::string faerieReady = "The %s readies %s (press F to cast)", faeriesReady = "The %s ready %s (press F to cast)";
    std::string alwaysLucky = "%s are always lucky";
    std::string acidBreath = "Acid breath reduces the defense of the %s by %i";
};
inline ExeTextLines& ExeTexts() {
    static ExeTextLines texts;
    return texts;
}

// How many times each option changed what the original would do (diagnostics: the HD stand prints them after a run to
// show the options were exercised).
inline std::map<std::string, int>& Changes() {
    static std::map<std::string, int> changes;
    return changes;
}
inline void NoteChange(const char* option) { ++Changes()[option]; }

// The options in force (process-wide, as HD's settings are).
inline Options& Current() {
    static Options options;
    return options;
}

// The HD stand's source of the game's mode for Multiplayer below: the image's own two globals, which its diff tests
// change per case (null: none).
using MultiplayerProbeFn = bool (*)();
inline MultiplayerProbeFn& MultiplayerProbe() {
    static MultiplayerProbeFn probe = nullptr;
    return probe;
}

// game::isMultiplayer 0x4ce950 as the mod's handlers ask it: g_remoteOn, or the hot seat (g_mpNetProtocol 3). The
// game's mode, mirrored here by whoever runs the game (the play loop; the HD stand's tests). With a probe set the value
// is read from it on each call.
inline bool& Multiplayer() {
    static bool multiplayer = false;
    if (MultiplayerProbe()) multiplayer = MultiplayerProbe()();
    return multiplayer;
}

// HD's run-time variable HD.DrawMapGrid: the map grid is shown (Options::Hd::mapGrid). Not an option: a session
// toggle, 0 at start and not saved (HD keeps it in no ini).
inline bool& HdDrawMapGrid() {
    static bool shown = false;
    return shown;
}

// HD's run-time variable HD.DimDoor.ShowRect: on a screen larger than 800x600 the map darkens what
// Dimension Door cannot reach (ui/advmap/adv_draw.cpp DrawDimDoorRect). A session toggle too: R and HD's menu flip it,
// the windows of Dimension Door and Scuttle Boat set and clear it, a suppressed drawing (a computer's turn) clears it.
inline bool& HdDimDoorRect() {
    static bool shown = false;
    return shown;
}

// The SoD_SP option is in force: the pack is loaded and the option set.
inline bool SodSp(bool Options::SodSp::*option) {
    const Options::SodSp& s = Current().sodsp;
    return s.loaded && s.*option;
}
inline bool SodSpLoaded() { return Current().sodsp.loaded; }
// The samples' prefix of a creature. SoD_SP loaded (its write into the creature table's row 143, 0x67448c): the Rogue has
// its own samples; the original plays "agrm", another creature's.
inline const char* CreatureSoundName(int32_t type, const std::string& name) {
    constexpr int32_t kRogue = 143;
    return type == kRogue && SodSpLoaded() ? "rogu" : name.c_str();
}
// The Cancel button of the window that splits an army and of the tavern: SoD_SP names the picture of the buttons of 64 x
// 32 there (its writes 0x449a41 and 0x5d7aca).
inline const char* SodSpCancelPicture() { return SodSpLoaded() ? "iCN6432.def" : "iCancel.def"; }

// SoD_SP's header version 0x1f (its extended saves; a map saved by its editor) taken as SoD's 0x1c where the game
// tests the version against its three editions (A2): LoHooks with ZF := 1 (handler 0x1001c310) at
// NewSMapHeader::read +0x109, initNewGame +0x25c, getHeader +0x29a, and the 0x1f -> 0x1c rewrites at setCurrentMap
// +0x404 (0x1001c490) and onBeginGame +0x1b5 (0x1001c500). The version itself stays 0x1f.
constexpr int32_t kSodSpHeaderVersion = 0x1f;
inline int32_t SodSpEditionVersion(int32_t version) {
    return SodSpLoaded() && version == kSodSpHeaderVersion ? 0x1c : version;
}

// SoD_SP's 40 option bytes (0x10066688, SoD_SP.ini [options] in order) that are fields of ours: a map's or a save's
// option locks set them for the session (h3::save::SodSpApplyLoadedEvent). nullptr: an option we do not have.
inline bool Options::SodSp::*SodSpOptionField(int index) {
    using S = Options::SodSp;
    constexpr int kCombatObstacles = 7;
    constexpr int kCreaturesSplit = 8, kOriginalRng = 9, kBerserkAi = 10, kCloneBug = 26;
    // the adventure screen's (block B3)
    constexpr int kResourcesFormat = 11, kSpellDetails = 18, kAdventureCoordinates = 19, kAiMinimap = 29;
    constexpr int kQuickSpellPanel = 21, kBattleQueuePanel = 22, kBattleQueueText = 23;
    switch (index) {
    case 0: return &S::disablePlague;
    case 1: return &S::disableDoubleGrowth;
    case 2: return &S::disableWeeklyGrowth;
    case 3: return &S::fixTurretBug;
    case 4: return &S::fixCreaturesOverflow;
    case 5: return &S::fixResourcesOverflow;
    case 6: return &S::fixPrimaryOverflow;
    case kCombatObstacles: return &S::combatObstacles;
    case kCreaturesSplit: return &S::creaturesSplit;
    case kOriginalRng: return &S::originalRng;
    case kBerserkAi: return &S::berserkAi;
    case kResourcesFormat: return &S::resourcesFormat;
    case 12: return &S::combatRmbTextbox;
    case 13: return &S::combatCoordinates;
    case 14: return &S::showHitPoints;
    case 15: return &S::showMoveSequence;
    case 16: return &S::turboAnimation;
    case 17: return &S::aiCheats;
    case kSpellDetails: return &S::spellDetails;
    case kAdventureCoordinates: return &S::adventureCoordinates;
    case 20: return &S::realKills;
    case kQuickSpellPanel: return &S::quickSpellPanel;
    case kBattleQueuePanel: return &S::battleQueuePanel;
    case kBattleQueueText: return &S::battleQueueText;
    case 24: return &S::admiralBugFix;
    case 25: return &S::movementBugs;
    case kCloneBug: return &S::cloneBug;
    case 27: return &S::earthquake;
    case 28: return &S::eventBug;
    case kAiMinimap: return &S::aiMinimap;
    case 30: return &S::vanish;
    case 31: return &S::anchorBug;
    case 32: return &S::fastBattleBugs;
    case 33: return &S::nagaBank;
    case 34: return &S::hireable;
    case 35: return &S::qcOverflow;
    case 36: return &S::aiNecromancy;
    case 37: return &S::heroFusion;
    case 38: return &S::aiMagicMirror;
    case 39: return &S::enchantersFix;
    default: return nullptr;
    }
}
inline constexpr int kSodSpHeroFusionOption = 37;

inline constexpr int32_t kSodSpLastCombatSpeed = 9;  // the loaded pack's combat speeds 0..9 (the game's 0..2)
// The last combat speed checkConfigFile keeps (SoD_SP writes 9 over the 2 at 0x50b558), and the speed it reset at
// start-up, before the options were in force (-1: none): the host puts it back when the pack is on (app.cpp).
inline int32_t LastCombatSpeed() { return SodSpLoaded() ? kSodSpLastCombatSpeed : 2; }
inline int32_t& ResetCombatSpeed() {
    static int32_t speed = -1;
    return speed;
}
// SoD_SP's TurboAnimation (HiHooks on combatManager::spellEffect on a hex 0x496590 and addArmy's fizzle call 0x479bed): a delay
// in ms by the combat speed, 0..9 with the pack loaded; any other speed keeps it.
inline int32_t TurboDelay(int32_t delay, int32_t combatSpeed) {
    if (!SodSp(&Options::SodSp::turboAnimation) || combatSpeed < 0 ||
        combatSpeed > kSodSpLastCombatSpeed)
        return delay;
    NoteChange("TurboAnimation");
    return combatSpeed >= 8 ? 0 : delay >> (combatSpeed / 2 + 1);
}

// `current + amount` as the game adds a resource gain (32-bit wrapping), with SoD_SP's FixResourcesOverflow when on:
// both non-negative and the sum past 2^31 - 1 gives 2^31 - 1 (SoD_SP's LoHook on the add: the amount becomes
// 0x7fffffff - current).
inline int32_t AddResource(int32_t current, int32_t amount, bool multiplayer) {
    const uint32_t sum = uint32_t(current) + uint32_t(amount);
    if (SodSp(&Options::SodSp::fixResourcesOverflow) && !multiplayer && current >= 0 && amount >= 0 &&
        sum > 0x7fffffffu) {
        NoteChange("FixResourcesOverflow");
        return 0x7fffffff;
    }
    return int32_t(sum);
}

// A primary skill gain `old + amount` as the game stores it (8-bit wrapping), with SoD_SP's FixPrimaryOverflow in
// single player: both non-negative and the sum past 127 gives 127. (The handlers test the stored byte against the
// gain's bytes; for these sites it comes to this.)
inline int8_t AddPrimary(int8_t old, int8_t amount) {
    if (SodSp(&Options::SodSp::fixPrimaryOverflow) && !Multiplayer() && old >= 0 && amount >= 0 &&
        int32_t(old) + int32_t(amount) > 127) {
        NoteChange("FixPrimaryOverflow");
        return 127;
    }
    return int8_t(uint8_t(old) + uint8_t(amount));
}
// The same in advManager::giveBlackBoxReward (handler 0x1000e860): its test skips an amount of exactly 127 (the sum
// wraps as in the original).
inline int8_t AddPrimaryBlackBox(int8_t old, int8_t amount) {
    if (amount == 127) return int8_t(uint8_t(old) + uint8_t(amount));
    return AddPrimary(old, amount);
}

// SoD_SP's flag bit 1 (its global 0x10066678): set while game::newMap calls processOnMapHeroes (HiHook 0x4bfcf7,
// handler 0x1000e630). hero::checkLevel's FixPrimaryOverflow is off meanwhile. (Its doCombat hook 0x1000a2b0 sets the
// bit too with OriginalRNG and a seed of -1, but the inner hook 0x1000dde0 clears it before the battle.)
inline bool& ProcessingMapHeroes() {
    static bool on = false;
    return on;
}
struct ProcessingMapHeroesScope {
    ProcessingMapHeroesScope() { ProcessingMapHeroes() = true; }
    ~ProcessingMapHeroesScope() { ProcessingMapHeroes() = false; }
};
// The flag's values 2 and 4 (task A2, the experience overflow guard): HiHook 0x4025f5 on checkAdvCheatCode's
// giveExperience call (handler 0x1000c260) and HiHook 0x4a65ff on doEventTreeOfKnowledge's (0x1000c2e0).
inline bool& CheatExperience() {
    static bool on = false;
    return on;
}
inline bool& TreeExperience() {
    static bool on = false;
    return on;
}
struct CheatExperienceScope {
    CheatExperienceScope() { CheatExperience() = true; }
    ~CheatExperienceScope() { CheatExperience() = false; }
};
struct TreeExperienceScope {
    TreeExperienceScope() { TreeExperience() = true; }
    ~TreeExperienceScope() { TreeExperience() = false; }
};

// hero::checkLevel's primary skill of a level: `skill + 1` (LoHook 0x4dab67, handler 0x1000e6a0 skips the store when the
// new byte is -128) with FixPrimaryOverflow in single player outside processOnMapHeroes.
inline int8_t LevelUpPrimary(int8_t old) {
    if (old == 127 && SodSp(&Options::SodSp::fixPrimaryOverflow) && !Multiplayer() && !ProcessingMapHeroes()) {
        NoteChange("FixPrimaryOverflow: checkLevel");
        return old;
    }
    return int8_t(uint8_t(old) + 1);
}

// combatManager::initNonVisualVars' town bonuses for the defending hero (LoHooks 0x463976, 0x4639a4, 0x4639d2,
// 0x4639fc, 0x463a2f, 0x463a64): with FixPrimaryOverflow in single player a bonus is skipped when the tested skill is at
// least `from` (signed). The handlers test (town type: bonus): Inferno's +2 power: power 126.. (0x1000eca0);
// Dungeon's +12 power: power 116.. (0x1000ed30); Stronghold's +20 attack: attack 108.. (0x1000edc0); Fortress's +2
// attack: *defense* 126.. (0x1000eee0) and +2 defense: *attack* 126.. (0x1000ee50) — each tests the other skill;
// Fortress's +10 to both: each skill itself 117.. (0x1000ef70).
inline bool SkipTownCombatBonus(int8_t tested, int8_t from) {
    if (tested < from || !SodSp(&Options::SodSp::fixPrimaryOverflow) || Multiplayer()) return false;
    NoteChange("FixPrimaryOverflow: initNonVisualVars");
    return true;
}

// game::perDay's income of each player in the game: `resource += income` (32-bit wrapping). SoD_SP's LoHook 0x4c7ead
// (handler 0x1000e130, its helper 0x10039060) replaces the loop in single player with FixResourcesOverflow: a positive
// resource that a positive income wraps becomes 2^31 - 1, one that a negative (or zero) income turns negative becomes
// 0; a resource of 0 or below is added to as before.
inline int32_t AddIncome(int32_t current, int32_t income) {
    const int32_t sum = int32_t(uint32_t(current) + uint32_t(income));
    if (current <= 0 || !SodSp(&Options::SodSp::fixResourcesOverflow) || Multiplayer()) return sum;
    if (income > 0 ? sum <= 0 : sum < 0) {
        NoteChange("FixResourcesOverflow: perDay");
        return income > 0 ? 0x7fffffff : 0;
    }
    return sum;
}

// SoD_SP's HiHook (handler 0x1000e3d0) on TSellArtifactWindow::windowHandler, not ported here (ENG 0x5ee360):
// the handler's port is SellArtifactWindow::WindowHandler, this is the hook's tail. In single player with
// FixResourcesOverflow, when the current player is the local one (game::getLocalPlayer, g_localGamePos), each of their
// resources that was positive before the handler and is negative after becomes 2^31 - 1 (only a sale changes them).
inline int32_t FixSoldResource(int32_t before, int32_t after, int32_t currentPlayer, int32_t localGamePos) {
    if (before <= 0 || after >= 0 || !SodSp(&Options::SodSp::fixResourcesOverflow) || Multiplayer() ||
        currentPlayer != localGamePos)
        return after;
    NoteChange("FixResourcesOverflow: sell window");
    return 0x7fffffff;
}

// hero::getMobility: whether a Castle's lighthouse adds to the sea movement of a hero (every one in the original).
inline bool LighthouseCounts(int8_t townOwner, int8_t heroOwner) {
    if (!SodSp(&Options::SodSp::movementBugs) || townOwner == heroOwner) return true;
    NoteChange("MovementBugs");
    return false;
}

// searchArray::testPossibleDirections: a boat Summon Boat would bring is not offered onto a cell of an event (object
// type 26) with MovementBugs, single player and multiplayer alike (LoHook 0x4b2855, handler 0x1000f920 skips the
// spell's test: only a bought boat, cell flag 0x800, is left).
inline bool NoBoatSummonOnEvent(int32_t objectType) {
    if (objectType != 26 || !SodSp(&Options::SodSp::movementBugs)) return false;
    NoteChange("MovementBugs: summoned boat onto an event");
    return true;
}

// advManager::moveHero's minimumTerrainCost of the next step (not in a boat): in single player with MovementBugs a hero
// wearing the Angel Wings flies at expert level (LoHook 0x480158, handler 0x1001c7a0 sets the fly level argument to 3;
// the original passes the level of a cast Fly). The handler also does it with HeroFusion when the step's cell holds a
// hero (destType 34).
inline bool AngelWingsFlyNext(int32_t destType) {
    if (Multiplayer()) return false;
    if (SodSp(&Options::SodSp::movementBugs)) return true;
    return SodSp(&Options::SodSp::heroFusion) && destType == 34;
}

// type_AI_combat_data::doAftermath (aiQuickCombat): in single player with AINecromancy the loser's adjustArmy(1) comes
// after the rest (LoHook 0x426fe4, handler 0x10003b30 skips it; HiHook 0x426ee0, handler 0x10003bc0 calls it after the
// original), so createSkeletons sees the loser's army before its losses are written back.
inline bool AiNecromancyLoserLast() {
    if (!SodSp(&Options::SodSp::aiNecromancy) || Multiplayer()) return false;
    NoteChange("AINecromancy");
    return true;
}

// SoD_SP's FastBattleBugs (single player and multiplayer alike), in the computer's quick battle (type_AI_combat_data):
// a mass enchantment's monster total is set to value * number (LoHook 0x425ad9), and doGeneralMelee zeroes the total
// of a side whose melee value is 0 or below (LoHook 0x4265af).
inline bool FastBattleBugs() { return SodSp(&Options::SodSp::fastBattleBugs); }

// type_AI_player::purchaseBuilding's value of the Necropolis' Necromancy Amplifier (+1000 per Necromancer of the player):
// with AICheats a Death Knight (class 8) counts too, single player and multiplayer alike (LoHook 0x42b146, handler
// 0x10003f10 skips the class test).
inline bool AiCheatsDeathKnight(int32_t heroClass) {
    if (heroClass != 8 || !SodSp(&Options::SodSp::aiCheats)) return false;
    NoteChange("AICheats: amplifier");
    return true;
}

// aiAttemptMove's fly step (the path's fly flag) of a hero not flying: with AICheats in single player, when the hero has
// no Fly (learned or granted) but Water Walk, checkMoveSpell(Fly) is skipped (LoHook 0x43020e, handler 0x10003a00):
// 1 — the step goes to the Water Walk check (Water Walk not cast: level -1), 2 — the move ends (it is cast); 0 — the
// original.
inline int AiCheatsFlyStep(bool flying, uint8_t learnedFly, uint8_t grantedFly, uint8_t learnedWater,
                           uint8_t grantedWater, int32_t waterWalkLevel) {
    if (flying || !SodSp(&Options::SodSp::aiCheats) || Multiplayer() || learnedFly || grantedFly ||
        (!learnedWater && !grantedWater))
        return 0;
    NoteChange("AICheats: fly step");
    return waterWalkLevel == -1 ? 1 : 2;
}

// searchArray::testPossibleDirections' step over water by a spell: the original takes Water Walk when its level is not
// below Fly's. With AICheats in single player (LoHook 0x4b2991, handler 0x10017000) a hero with only one of the two
// takes that one: 1 — Fly, 2 — Water Walk; 0 — the original's comparison.
inline int AiCheatsSpellOfTwo(uint8_t canFly, uint8_t canWaterWalk) {
    if (!canFly == !canWaterWalk || !SodSp(&Options::SodSp::aiCheats) || Multiplayer()) return 0;
    NoteChange("AICheats: fly or water walk");
    return canFly ? 1 : 2;
}

// searchArray::checkTownPortal: with AICheats in single player the AI does not plan a Town Portal from cursed ground
// (LoHook 0x56b344 at the start, handler 0x100038f0 tests hero::getSpecialTerrainObjectType for 21).
inline bool AiCheatsTownPortalChecked() { return SodSp(&Options::SodSp::aiCheats) && !Multiplayer(); }

// TSeerReward::getValue's luck reward (type 4): with MovementBugs (single player and multiplayer alike) the value is
// hero::luckIncreaseValue's result (LoHook 0x573ed2, handler 0x1000f960 returns past the resource arm the original
// falls into).
inline bool SeerLuckRewardFixed() {
    if (!SodSp(&Options::SodSp::movementBugs)) return false;
    NoteChange("MovementBugs: seer's luck reward");
    return true;
}

// advManager::handleMapEvent after giveBlackBoxReward (SoD_SP's EventBug, LoHook 0x4a0c22): in single player, when the
// hero is visible and stands on a one-time event (its record of the object under it: type 26 with bit 19 of the
// setup), that record's type and setup become 0 (the entrance byte +0x10 stays). True when it cleared them.
inline bool EventBugClearUnder(uint8_t isVisible, int32_t& objectTypeUnder, uint32_t& objectBelowSetup) {
    if (!SodSp(&Options::SodSp::eventBug) || Multiplayer() || isVisible == 0 || objectTypeUnder != 26 ||
        !(objectBelowSetup & 0x80000))
        return false;
    objectTypeUnder = 0;
    objectBelowSetup = 0;
    NoteChange("EventBug");
    return true;
}

// advManager::monstersGiveReward / doWanderingMonsterResult: the customised monster's record index from its setup
// (bits 19..). The original takes 8 bits; with SoD_SP loaded (LoHooks 0x4a67bc / 0x4a73f0, handler 0x1000cf70) 12 bits
// when that is below the record count (its map reader keeps up to 4096 records), else the 8 bits.
inline uint32_t MonsterRecordIndex(uint32_t setup, size_t count) {
    const uint32_t v = setup >> 19;
    if (SodSpLoaded() && (v & 0xfff) < count) {
        if ((v & 0xfff) != (v & 0xff)) NoteChange("SoD_SP: monster record index");
        return v & 0xfff;
    }
    return v & 0xff;
}

// A map cell's object index (+0x24, 16 bits) as advManager::eraseObj, game::recordEraseObject and the AI's puzzle tile
// read it: the original sign-extends it (0x8000.. count as none); SoD_SP's direct writes (movsx -> movzx, always with
// the pack) read it unsigned, 0xffff still none (-1).
inline int32_t ObjectIndex(uint16_t raw) {
    if (!SodSpLoaded()) return int16_t(raw);
    if (raw >= 0x8000 && raw != 0xffff) NoteChange("SoD_SP loaded: object index above 0x7fff");
    return raw == 0xffff ? -1 : int32_t(raw);
}

// hero::equipArtifact / removeArtifact (LoHooks 0x4e2ccb / 0x4e2f67, handlers 0x10015660 / 0x100156e0, installed with
// SoD_SP's movement records): with the pack loaded the store of the slot's second dword (type_artifact +4) is skipped
// for slots 0 (head) and 3; the id is still written. True: keep it (noted when it would have changed).
inline bool SodSpArtifactSlotKeepsExtra(int slot, int32_t now, int32_t stored) {
    if (!SodSpLoaded() || (slot != 0 && slot != 3)) return false;
    if (now != stored) NoteChange("SoD_SP loaded: artifact slot's second dword kept");
    return true;
}

// advManager::combatMonsterEvent: whether the survivors are every stack's count (SoD_SP's Vanish in single player,
// for a monster without a second and third type: the handler 0x100045b0 tests the arguments type2 and type3 for -1).
inline bool VanishCountsAll(int32_t type2, int32_t type3) {
    return SodSp(&Options::SodSp::vanish) && !Multiplayer() && type2 == -1 && type3 == -1;
}

// combatManager::damageWall: whether the fallen section's tower stack keeps moving (SoD_SP's Earthquake, handler
// 0x10004520: skips the OR of the immobilized flag when the stack's side index is 0).
inline bool EarthquakeKeepsStack(int32_t sideIndex) {
    if (!SodSp(&Options::SodSp::earthquake) || Multiplayer() || sideIndex != 0) return false;
    NoteChange("Earthquake");
    return true;
}

// perMonth's month roll r = Range(1, 10) through SoD_SP's HiHook 0x4c8c1e (handler 0x1000a0b0): in single player
// DisableDoubleGrowth makes it 0 when DisablePlague is on too or r is 6..9; DisablePlague alone makes 10 into 0. 0 is
// an ordinary month like 1..5.
inline int MonthRoll(int r) {
    if (!SodSpLoaded() || Multiplayer()) return r;
    const Options::SodSp& s = Current().sodsp;
    if (s.disableDoubleGrowth ? (s.disablePlague || (r > 5 && r <= 9)) : (s.disablePlague && r == 10)) {
        if (r > 5) NoteChange(r == 10 ? "DisablePlague" : "DisableDoubleGrowth");
        return 0;
    }
    return r;
}

// perWeek's week roll r = Range(1, 4) through SoD_SP's HiHook 0x4c848e (handler 0x1000a150): 0 in single player with
// DisableWeeklyGrowth (only 1 makes a week of a creature).
inline int WeekRoll(int r) {
    if (!SodSp(&Options::SodSp::disableWeeklyGrowth) || Multiplayer()) return r;
    if (r == 1) NoteChange("DisableWeeklyGrowth");
    return 0;
}

// The arrow tower's damage (keepAttack's sum of Range(2, 4), chooseBallistaTarget's average damage) and the target's
// shooting reduction. The original (the GOG exe, `fmul`: ENG 0x465943's place, GOG 0x465d63, 0x41e223): a product. HD
// Mod never runs that exe but the one it regenerates, whose code divides there (`fdivr`, ENG 0x465943, 0x41e3a3, 0x41e4df):
// with HD or SoD_SP on (SoD_SP runs on that exe only) damage / reduction, so an Air Shield makes the arrows stronger.
// SoD_SP's FixTurretBug (stubs 0x10003f90, 0x10003fd0, 0x10004010) puts the product back in single player. Ftol and the
// minimum of 1 stay with the callers.
inline bool RegeneratedExe() { return Current().hd.loaded || Current().sodsp.loaded; }
inline double TowerReducedDamage(double damage, double reduction) {
    if (!RegeneratedExe() || (SodSp(&Options::SodSp::fixTurretBug) && !Multiplayer())) return damage * reduction;
    if (damage / reduction != damage * reduction) NoteChange("HD's exe: the arrow tower's damage divided");
    return damage / reduction;
}

// HD+'s and wzx_HW's rules (Options::Hd::mapRules, aiRules).
inline bool HdMapRules() { return Current().hd.mapRules; }
inline bool HdAiRules() { return Current().hd.aiRules; }
// HD+'s witch hut mask (0x503b0f, 0x534624): neither Navigation nor Leadership nor Necromancy among the first 16
// skills; the bits above stay set (a skill past 27 does not exist).
inline constexpr uint32_t kHdWitchHutSkills = 0xFFFFEF9F;

// A creature count the original moves through a 16-bit register (sign-extended back): SoD_SP's FixCreaturesOverflow
// keeps the whole count. Sites: armyGroup::swap's moved count (stub 0x1000f020 at 0x44aa4f) and aiArrangeArmy's
// type_creature_value amount (stubs 0x1000f080 at 0x42d922, 0x1000f0d0 at 0x42da39, 0x1000f110 at 0x42dad9). `site`
// names the change for the diagnostics.
inline int32_t CreatureCount16(int32_t count, const char* site) {
    const int32_t narrow = int16_t(count);
    // HD.TE's code patches (0x42d922, 0x42da39, 0x42dad9, 0x44aa4f) read 32 bits in every game.
    if (narrow == count || !(SodSp(&Options::SodSp::fixCreaturesOverflow) || HdAiRules())) return narrow;
    NoteChange(site);
    return count;
}

// advManager::doWhirlpool through SoD_SP's HiHook 0x4ac790 (handler 0x1000f150) with FixCreaturesOverflow: no loss and
// no message when the army has no stack (armyGroup::getNumArmies 0); the weakest stack is the first of the least
// unsigned 64-bit count * fight value (both sign-extended) among the stacks with troops, without the original's
// 99999999 start (none: no loss and no message); the halving as the original's.
inline bool WhirlpoolWide() { return SodSp(&Options::SodSp::fixCreaturesOverflow); }

/// --- Block A5: SoD_SP's QCoverflow and the quick battle's zero-speed guard ---

// What QCoverflow puts in place of a negative army value: 2^31 - 1 less 500, the room valueOfAddingArmy's `+ 500` needs.
inline constexpr int32_t kQcOverflowArmyValue = 0x7ffffe0b;
inline constexpr int32_t kQcOverflowMax = 0x7fffffff;

// armyGroup::getAIValue's result at a real call (splice HiHook 0x44a950, handler 0x10003ea0; single player and
// multiplayer alike): a negative sum becomes kQcOverflowArmyValue. Per sum, not per stack: a sum that wraps twice back
// to positive stays as it is; an empty army's 0 stays 0.
inline int32_t QcOverflowArmyValue(int32_t value) {
    if (value >= 0 || !SodSp(&Options::SodSp::qcOverflow)) return value;
    NoteChange("QCoverflow: getAIValue");
    return kQcOverflowArmyValue;
}

// type_AI_combat_data::initializeCreatures' running total m_totalCombatValue after each stack's add (call hook on the
// push_back 0x42443b, handler 0x10003cc0): a negative total becomes 2^31 - 1. Single player and multiplayer alike.
inline int32_t QcOverflowTotal(int32_t total) {
    if (total >= 0 || !SodSp(&Options::SodSp::qcOverflow)) return total;
    NoteChange("QCoverflow: initializeCreatures");
    return kQcOverflowMax;
}

// type_AI_combat_data::getAttack's result (splice HiHook 0x426390, handler 0x10003c40): negative with the side's total
// (read at the call) above 0 gives 2^31 - 1. Single player and multiplayer alike.
inline int32_t QcOverflowAttack(int32_t sideTotal, int32_t attack) {
    if (attack >= 0 || sideTotal <= 0 || !SodSp(&Options::SodSp::qcOverflow)) return attack;
    NoteChange("QCoverflow: getAttack");
    return kQcOverflowMax;
}

// aiValueOfCombat's attacker.adjustArmy(1) (call hook 0x4274d4, handler 0x10003d40): in single player with QCoverflow
// no surviving stack's count may grow past what the army had before the call.
inline bool QcOverflowKeepCounts() { return SodSp(&Options::SodSp::qcOverflow) && !Multiplayer(); }

// type_AI_combat_data::initializeCreatures' speed category `(speed + 2 * (7 - tactics)) / speed` of a non-shooter: with
// SoD_SP loaded (LoHook 0x42437d on the `idiv`, handler 0x10003ac0; no option) a divisor of 0 becomes 1 (the numerator
// already taken with 0); the original faults.
inline bool ZeroSpeedDivisorGuard() {
    if (!SodSpLoaded()) return false;
    NoteChange("SoD_SP loaded: zero speed category");
    return true;
}

/// --- Block A7: HD's RMG and replay fixes, HD.SoD's always-on logic hooks ---

// HD's texts of _HD3_Data\Lang\#en.ini (HD.Ini.Txt; the Russian one in #ru.ini). RMG.UnknownError's second paragraph
// (HD_CRASH_LOG.TXT was written, mail it to HD's author) is about HD's crash log, which ours does not write: left out.
inline constexpr const char* kHdTownPortalConfirmation = "Do you really want to teleport to {%s}?";
// Town.Growth of #en.ini: the status line over a creature of the town screen's panel (block B5; a creature's plural
// name, the weekly growth).
inline constexpr const char* kHdTownGrowth = "%s. {Growth: %d per week.}";
inline constexpr const char* kHdTownAvailable = "%s. {Available: %d.}";
inline constexpr const char* kHdTownRecruit = "Recruit %s";
inline constexpr const char* kHdTownRecruitAll =
    "Recruit all available creatures {([Ctrl] - without confirmation, [Alt] - no upgraded)}";
inline constexpr const char* kHdRmgUnknownError = "An error occurred while generating a map.";
// The players a record's player byte may name (0..7).
inline constexpr int kHdReplayPlayers = 8;
// advManager::townGate's level from which the town is picked in TTownGateWindow (advanced); below it the nearest town.
inline constexpr int32_t kTownGatePickLevel = 2;

// HD.Fix.Crit.RMG.AnyUnknownErrors: the generator's fault becomes HD's message and the result -1.
inline bool RmgCatchUnknownErrors() {
    if (!Current().hd.fixRmgAnyUnknownErrors) return false;
    NoteChange("HD.Fix.Crit.RMG.AnyUnknownErrors");
    return true;
}

// playRecordedEvents' replay of a record whose player byte is `player` is skipped: HD.SoD's replacement skips every
// record (undo and replay) with the byte outside 0..7 (unsigned); HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose alone
// (the original body) only the replay of move_hero / hide_hero / show_hero (heroRecord) with the signed byte outside
// 0..7.
inline bool ReplaySkips(uint8_t player, bool heroRecord) {
    const Options::Hd& h = Current().hd;
    if (h.sodReplay) {
        if (player < kHdReplayPlayers) return false;
        NoteChange("HD.SoD: playRecordedEvents skips a player outside 0..7");
        return true;
    }
    if (!h.fixReplayAi7Days || !heroRecord || (int8_t(player) >= 0 && int8_t(player) < kHdReplayPlayers))
        return false;
    NoteChange("HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose");
    return true;
}
inline bool SodReplay() { return Current().hd.sodReplay; }

// townGate asks HD's question before the teleport (below level 2: the nearest town, no window).
inline bool TownPortalConfirm(int32_t level) {
    if (!Current().hd.sodTownPortalConfirm || level >= kTownGatePickLevel) return false;
    NoteChange("HD.SoD: Town Portal confirmation");
    return true;
}

/// --- Block A1: SoD_SP's combat options and its loaded combat fixes ---

// AnchorBug's move of one obstacle (handlers 0x10002f20 and 0x100031d0, the same switch on the shape: the obstacle's
// TObstacleInfo* minus s_obstacleInfo, over 0x14, i.e. our shape id 0..90; the spell and wall obstacles' infos lie
// outside the cases). `cell` = anchor - (anchor row & 1) + offset gets the bit 0x01 the anchor loses; drawFrame draws
// the obstacle from that cell at x - dx, y + dy (the anchor's place: the cell is dx pixels right, one row up when
// dy = 42).
struct AnchorMove {
    int32_t offset = 0;  // the cell relative to the anchor (the row parity term added by AnchorCell)
    bool parity = false; // whether the anchor's row parity is subtracted (the cells in the row above)
    int32_t dx = 0, dy = 0;
};
// The handlers' eight cases, then each s_obstacleInfo shape's case (-1: none).
inline constexpr AnchorMove kAnchorMoves[] = {
    {1, false, 44, 0},     {-15, true, 66, 42},  {-16, true, 22, 42},   {2, false, 88, 0},
    {3, false, 132, 0},    {-10, true, 286, 42}, {-13, true, 154, 42},  {-14, true, 110, 42},
};
inline constexpr int32_t kAnchorShapes = 91;  // s_obstacleInfo's shapes
inline constexpr int8_t kAnchorMoveOfShape[kAnchorShapes] = {
    -1, -1, -1, -1, -1,  0,  1, -1,  2, -1, -1, -1, -1,  0,  3,  0,  1,  0,  0, -1, -1, -1,  0,
     0, -1,  0, -1, -1,  0,  0, -1, -1,  3,  4, -1,  5, -1, -1,  6,  2, -1,  7,  0,  2,  1, -1,
    -1, -1,  7, -1,  6, -1,  7,  6,  6,  1,  0, -1,  0,  0, -1, -1, -1,  0, -1, -1, -1, -1, -1,
     0,  0, -1, -1,  0, -1, -1, -1, -1,  0, -1, -1, -1,  0, -1, -1, -1, -1,  0, -1,  0, -1,
};
inline constexpr int32_t kAnchorRowCells = 17;  // the battlefield's cells per row
inline bool AnchorMoveOf(int32_t shape, AnchorMove& m) {
    if (shape < 0 || shape >= kAnchorShapes || kAnchorMoveOfShape[shape] < 0) return false;
    m = kAnchorMoves[kAnchorMoveOfShape[shape]];
    return true;
}
inline int32_t AnchorCell(int32_t anchor, const AnchorMove& m) {
    return anchor - (m.parity ? (anchor / kAnchorRowCells) & 1 : 0) + m.offset;
}
// Both AnchorBug hooks act in single player with the option on.
inline bool AnchorBugOn() { return SodSp(&Options::SodSp::anchorBug) && !Multiplayer(); }

// SoD_SP's own rand() (its static CRT's, FUN_1004132a; state in its per-thread data, seeded with GetTickCount when
// the pack is installed, FUN_1001c840): MSVC's LCG, not the game's generator. AIMagicMirror rolls the mirror with it.
inline constexpr uint32_t kSodSpRandMultiplier = 214013u, kSodSpRandIncrement = 2531011u;
inline constexpr int32_t kSodSpRandShift = 16, kSodSpRandMask = 0x7fff;
inline uint32_t& SodSpRandState() {
    static uint32_t state = 1;
    return state;
}
inline int SodSpRand() {
    uint32_t& s = SodSpRandState();
    s = s * kSodSpRandMultiplier + kSodSpRandIncrement;
    return int((s >> kSodSpRandShift) & kSodSpRandMask);
}
// The game (App) and the HD stand: SoD_SP's rand state is taken from the game generator's state at each roll of
// AIMagicMirror. The stands of the original do the same for its SoD_SP, so the two games roll alike while their battles
// agree, and a recorded battle repeats whatever was saved before it (each save draws from the same generator).
inline bool& SodSpRandFollowsGame() {
    static bool on = false;
    return on;
}

// AIMagicMirror's roll (handler 0x1000b0c0, before the original castSpell): rand() redrawn while 0x7fbc or more,
// mirrored when rand / 327 + 1 is below the target's chance (1..100; the human's roll is Range(1, 100) <= chance).
inline constexpr int kMirrorRedrawFrom = 0x7fbc, kMirrorPercentStep = 327;
inline bool AiMagicMirrorRoll(int32_t chance) {
    int r;
    do r = SodSpRand();
    while (r >= kMirrorRedrawFrom);
    return r / kMirrorPercentStep + 1 < chance;
}

// Whether newTurn runs for a stack whose turn comes in the wait phase: the original skips it (combatManager::nextArmy
// tests +0x13de4); SoD_SP loaded calls it always (patch 0x464df1) and newTurn then skips its regeneration (LoHook
// 0x446bcd, handler 0x100043b0 sets ZF on the healthLost test when +0x13de4 is set).
inline bool WaitPhaseNewTurn() { return SodSpLoaded(); }

// Whether the new owner's heroMayBeHiredBy bit is set (hero::placeInMap 0x4d7bf0, advManager::doEventPrison
// 0x4a3d14): always in the original; with SoD_SP (LoHook handler 0x10004660 skipping the load, OR and store) only in
// multiplayer without Hireable.
inline bool MarkHeroHired() {
    if (!SodSpLoaded()) return true;
    if (Multiplayer() && !Current().sodsp.hireable) return true;
    NoteChange(Multiplayer() ? "Hireable" : "SoD_SP loaded: hiring bit");
    return false;
}

}  // namespace h3::mod
