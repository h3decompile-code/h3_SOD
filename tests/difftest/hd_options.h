#pragma once
// The HD stand's option switches: SoD_SP's [options] bytes in the loaded SoD_SP.dll and h3::mod's options set alike,
// and the game's multiplayer mode (game::isMultiplayer) on both sides.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <array>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/ui/combat/sodsp_hints.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/mod/sodsp_state.h"
#include "h3/mod/sodsp_map.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"

namespace hd {
const std::vector<uint32_t>& Dropped();  // hd_stand.cpp: H3_HD_DROP
}
namespace hdopt {

// SoD_SP 1.19.3.x keeps its [options] as bytes at its image +0x66688 + index (tools/scripts/hd_sodsp_options.py prints
// the index of each name).
constexpr uint32_t kSodSpOptions = 0x66688;
enum SodSpIndex {
    kDisablePlague = 0,
    kDisableDoubleGrowth = 1,
    kDisableWeeklyGrowth = 2,
    kFixTurretBug = 3,
    kFixCreaturesOverflow = 4,
    kFixResourcesOverflow = 5,
    kFixPrimaryOverflow = 6,
    kCombatObstacles = 7,
    kCreaturesSplit = 8,
    kOriginalRng = 9,
    kBerserkAi = 10,
    kCombatRmbTextbox = 12,
    kCombatCoordinates = 13,
    kShowHitPoints = 14,
    kShowMoveSequence = 15,
    kTurboAnimation = 16,
    kAiCheats = 17,
    kRealKills = 20,
    kQuickSpellPanel = 21,
    kBattleQueuePanel = 22,
    kBattleQueueText = 23,
    kAdmiralBugFix = 24,
    kMovementBugs = 25,
    kCloneBug = 26,
    kEarthquake = 27,
    kEventBug = 28,
    kAiMinimap = 29,
    kVanish = 30,
    kAnchorBug = 31,
    kFastBattleBugs = 32,
    kNagaBank = 33,
    kHireable = 34,
    kQcOverflow = 35,
    kAiNecromancy = 36,
    kHeroFusion = 37,
    kAiMagicMirror = 38,
    kEnchantersFix = 39,
    kSodSpOptionCount = 40,
    // SoD_SP.ini [other] Development: its byte 0x1006666d, before the [options] (not one of the 40).
    kDevelopment = 0x6666d - int(kSodSpOptions),
    kNoOptionByte = -1  // an option that is a DLL of its own (its injections alone turn it on)
};

// The SoD_SP options our mod has (name as in SoD_SP.ini, byte index, our field) and the injections of each the mod
// reproduces (an option run keeps these in the image; the option's other injections stay undone).
struct SodSpOptionInfo {
    const char* name;
    int index;
    bool h3::mod::Options::SodSp::*field;
    std::vector<uint32_t> injections;
};
inline const std::vector<SodSpOptionInfo>& PortedSodSpOptions() {
    using S = h3::mod::Options::SodSp;
    static const std::vector<SodSpOptionInfo> options = {
        {"DisablePlague", kDisablePlague, &S::disablePlague, {0x4c8c1e}},
        {"DisableDoubleGrowth", kDisableDoubleGrowth, &S::disableDoubleGrowth, {0x4c8c1e}},
        {"DisableWeeklyGrowth", kDisableWeeklyGrowth, &S::disableWeeklyGrowth, {0x4c848e}},
        {"FixResourcesOverflow", kFixResourcesOverflow, &S::fixResourcesOverflow,
         {0x4e38a6, 0x4c7ead, 0x4cd43e, 0x5ed47b, 0x5ee360}},
        {"Hireable", kHireable, &S::hireable, {0x4d7bf0, 0x4a3d14}},
        // hero::checkLevel 0x4dab67 with the flag of newMap's processOnMapHeroes call 0x4bfcf7;
        // combatManager::initNonVisualVars 0x463976..0x463a64.
        {"FixPrimaryOverflow", kFixPrimaryOverflow, &S::fixPrimaryOverflow,
         {0x4a1d50, 0x4a2410, 0x4a35b0, 0x4a3ac0, 0x49e543, 0x4a2f92, 0x4a31d4, 0x4a786e, 0x4a4b7f, 0x49f8a2, 0x574157,
          0x5bdea0, 0x5bdf55, 0x5be143, 0x5be224, 0x4e2d73, 0x4e2dfe, 0x4dab67, 0x4bfcf7, 0x463976, 0x4639a4, 0x4639d2,
          0x4639fc, 0x463a2f, 0x463a64}},
        // game::nextPlayer 0x4c7196 is among the loaded fixes (its handler keeps the records whatever the option).
        {"MovementBugs", kMovementBugs, &S::movementBugs, {0x4e4d40, 0x4b2855, 0x573ed2, 0x480158, 0x4da26b}},
        // Block A6: doEventHero's heroSwap call, dispatchEvent's doEventPrison call, doEventShipyard's boat cell test,
        // getRandomLith's counting loop, testPossibleDirections' two LoHooks, validMove's hero arm, the canLand calls
        // of moveHero (2) and seedPosition, moveHero's minimumTerrainCost arguments (shared with MovementBugs), and
        // InitializeAdvObjectTypeTraitsTable's start-up write 0x41b79d (many tests rebuild the image's table: the
        // byte follows the option as after SoD_SP's start-up). The traits byte otherwise: SodSpGameState
        // (WriteFusion). splitArmy's HiHook 0x449b60 is a chain with HD+'s link: an option run puts SoD_SP's link
        // alone at the site (InstallSodSpSplitLink).
        {"HeroFusion", kHeroFusion, &S::heroFusion,
         {0x4a251a, 0x4a992c, 0x49e177, 0x4cd8d4, 0x4b25b2, 0x4b2a5c, 0x4817a6, 0x480728, 0x48087e, 0x56bb5c, 0x480158,
          0x41b79d}},
        {"AdmiralBugFix", kAdmiralBugFix, &S::admiralBugFix, {0x4a0cfb, 0x49e334}},
        {"NagaBank", kNagaBank, &S::nagaBank, {0x47a460}},
        {"Vanish", kVanish, &S::vanish, {0x4ac5f5}},
        {"Earthquake", kEarthquake, &S::earthquake, {0x465656}},
        // handleMapEvent's LoHook (its HiHook 0x4a0c1a on the giveBlackBoxReward call only feeds the hero screen).
        // CombatObstacles: its hook 0x4626cf and the seed's 0x463606 are always kept (LoadedInjections).
        {"CombatObstacles", kCombatObstacles, &S::combatObstacles, {}},
        // The options with HD+'s handlers behind them (h3/mod/hdplus.h): their sites are kept by the item HdPlus=1.
        {"OriginalRNG", kOriginalRng, &S::originalRng, {}},
        {"CreaturesSplit", kCreaturesSplit, &S::creaturesSplit, {}},
        {"BerserkAI", kBerserkAi, &S::berserkAi, {}},
        {"CloneBug", kCloneBug, &S::cloneBug, {}},
        {"EventBug", kEventBug, &S::eventBug, {0x4a0c22}},
        {"EnchantersFix", kEnchantersFix, &S::enchantersFix, {0x447da5, 0x447e53}},
        {"AINecromancy", kAiNecromancy, &S::aiNecromancy, {0x426ee0, 0x426fe4}},
        {"FastBattleBugs", kFastBattleBugs, &S::fastBattleBugs, {0x425ad9, 0x4265af}},
        {"AICheats", kAiCheats, &S::aiCheats, {0x42b146, 0x43020e, 0x4b2991, 0x56b344}},
        // SoD_SP's naked stubs at chooseBallistaTarget 0x41e39e, 0x41e4da and keepAttack 0x46593e are its own direct
        // writes (no patcher injection): an option run writes them (InstallSodSpStubs(TurretStubs())).
        {"FixTurretBug", kFixTurretBug, &S::fixTurretBug, {}},
        // doWhirlpool's HiHook; the four stubs (armyGroup::swap 0x44aa4f, aiArrangeArmy 0x42d922, 0x42da39, 0x42dad9)
        // are SoD_SP's direct jumps under HD.TE's LoHooks: an option run writes them again
        // (InstallSodSpStubs(CreaturesOverflowStubs())).
        {"FixCreaturesOverflow", kFixCreaturesOverflow, &S::fixCreaturesOverflow, {0x4ac790}},
        // setupAndLoadObstacles' HiHook and drawFrame's two LoHooks.
        {"AnchorBug", kAnchorBug, &S::anchorBug, {0x465e70, 0x4941fe, 0x494523}},
        // castSpell's HiHook 0x5a0140 is a chain with HD_SOD's and HD.TE's links: keeping the injection would keep
        // theirs too, so an option run puts SoD_SP's link alone at the site (InstallSodSpCastSpellLink).
        {"AIMagicMirror", kAiMagicMirror, &S::aiMagicMirror, {}},
        // doVictory's LoHook 0x476e12 is among the loaded fixes (its handler runs the original pass with the byte 0).
        // getNewHeroId's HiHook (A2: the reseed; its GetTickCount fixed on both sides, InstallSodSpTickCount).
        // A3: type_artifact_quest's isSatisfied and doProgressDialog vtable slots (each required copy counts).
        {"Development", kDevelopment, &S::development, {0x4bb2a0, 0x641890, 0x641898}},
        // getAIValue's and getAttack's splice HiHooks, initializeCreatures' push_back and aiValueOfCombat's adjustArmy
        // call hooks (block A5); initializeCreatures' zero-speed guard 0x42437d is among the loaded fixes.
        {"QCoverflow", kQcOverflow, &S::qcOverflow, {0x44a950, 0x426390, 0x42443b, 0x4274d4}},
        // Block B1 part 2. The hint line's four hooks, the results' count and the battle's speeds are loaded fixes.
        {"ShowHitPoints", kShowHitPoints, &S::showHitPoints, {}},
        {"ShowMoveSequence", kShowMoveSequence, &S::showMoveSequence, {}},
        {"CombatCoordinates", kCombatCoordinates, &S::combatCoordinates, {}},
        {"CombatRMBTextbox", kCombatRmbTextbox, &S::combatRmbTextbox, {0x476445}},
        // Block C4 part 3: the panels' hooks are called by their own tests (hd_diff_combat_panels.cpp).
        {"QuickSpellPanel", kQuickSpellPanel, &S::quickSpellPanel, {}},
        {"BattleQueuePanel", kBattleQueuePanel, &S::battleQueuePanel, {}},
        {"BattleQueueText", kBattleQueueText, &S::battleQueueText, {}},
        {"RealKills", kRealKills, &S::realKills, {0x4708f7}},
        // addArmy's fizzle call 0x479bed is a chain with HD_SOD's link (HiRezCore's fizzle with its own clock): SoD_SP's
        // link alone at the call (InstallSodSpFizzleLink).
        {"TurboAnimation", kTurboAnimation, &S::turboAnimation, {0x496590}},
        {"CombatAnimation", kNoOptionByte, &S::combatAnimation, {0x495c50, 0x4631e6}},
    };
    return options;
}

// HD Mod's settings our mod has (the setting's name in sod.ini, our field) and their injections. HD installs them at
// start-up: an option run keeps the injections for 1 and undoes them for 0 (the copy's sod.ini has them on).
struct HdOptionInfo {
    const char* name;
    bool h3::mod::Options::Hd::*field;
    std::vector<uint32_t> injections;
};
inline const std::vector<HdOptionInfo>& PortedHdOptions() {
    using H = h3::mod::Options::Hd;
    static const std::vector<HdOptionInfo> options = {
        {"HD.Fix.Crit.RandHeroRandCreatures", &H::fixRandHeroRandCreatures, {0x4d91c0}},
        {"HD.Fix.Crit.Tavern.Rumors", &H::fixTavernRumours, {0x4ccc40}},
        // HD.TE: the tavern window's constructor and handler (chains with SoD_SP's gates).
        {"HD.UI.Tavern.InviteHero", &H::inviteHero, {0x5d74b0, 0x5d7f30}},
        // selectPrisonHero's HiHook, generateToFile's and the lobby's LoHooks (hdopt::LobbyHeroes sets the record).
        {"HD.Fix.RMG.StartingHeroInPrison", &H::fixRmgStartingHeroInPrison, {0x54b5f0, 0x54c4db, 0x586634}},
        // Block A7. AnyUnknownErrors: the SEH frame around the lobby's generate call (no diff test: real faults only).
        {"HD.Fix.Crit.RMG.AnyUnknownErrors", &H::fixRmgAnyUnknownErrors, {0x5866f2}},
        // The LoHook in playRecordedEvents' replay loop; dead while HD.SoD.PlayRecordedEvents is kept.
        {"HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose", &H::fixReplayAi7Days, {0x49d5b1}},
        // HD.SoD's always-on hooks (no sod.ini setting; names of ours): the playRecordedEvents replacement, townGate's
        // question, getHeroBoat's dummy. The replacement's entry 0x49d410 also holds HD+'s and HD.Af's links (HD.Af
        // refreshes the screen and runs its repair function, which rewrites heroes): the chain stays undone and an
        // option run puts HD.SoD's link alone there (InstallHdSodReplayLink).
        {"HD.SoD.PlayRecordedEvents", &H::sodReplay, {}},
        {"HD.SoD.TownPortalConfirmation", &H::sodTownPortalConfirm, {0x41d4e0, 0x41d98b}},
        {"HD.SoD.GetHeroBoat", &H::sodHeroBoatDummy, {0x4ce5c0}},
        // Block A7b: newMap(path)'s second clearEventRecords (the map stand calls newMap(stream) and runs the handler
        // itself with the option: newmap_stand.cpp), setupShipyards' off-map hero, the restoreCell / obscureCell guards.
        {"HD.SoD.NewMapClearRecords", &H::sodNewMapClearRecords, {0x4c02aa}},
        {"HD.SoD.ShipyardsOffMap", &H::sodShipyardsOffMap, {0x4bc92b}},
        {"HD.SoD.CellGuards", &H::sodCellGuards, {0x4d7950, 0x4d7840}},
        // Block HD-D2: the sound settings (host effects: HdSound_AsyncSounds / HdSound_MusicPatch). AsyncSounds: the
        // waits' and loadPlaySample's HiHooks, castSpell's and attackWall's call-site hooks and NOPs, open's music
        // call, H3WavFile's release slot.
        {"HD.Option.AsyncSounds", &H::asyncSounds,
         {0x59a1c0, 0x59a710, 0x59a770, 0x59a7c0, 0x5a067e, 0x5a071a, 0x5a07e1, 0x5a0814, 0x5a088c, 0x5a0934,
          0x5a0a03, 0x5a0a37, 0x445eb9, 0x445fe8, 0x4461e7, 0x462c65, 0x6416e4}},
        {"HD.Option.MusicPatch", &H::musicPatch, {0x684af8}},
        {"HD.Option.NewSoundLibs", &H::newSoundLibs, {0x599b31}},
        // Block B0: completeDraw's LoHook (HdUi_MapGrid compares HD's handler's pixels with ours).
        {"HD.UI.MapGrid", &H::mapGrid, {0x40f509}},
        // Block B3 (HdAdv_PanelAndLists calls HD's handlers itself; the tests of the original's functions run without them).
        {"HD.UI.Ext.AdvMgr", &H::extAdvMgr, {}},
        {"HD.UI.ReplayOwnTurn", &H::replayOwnTurn, {}},
        {"HD.UI.Ext.TownPortalDlg", &H::townPortalDlg, {}},
        // Block B0 part 2: HD.TE's 94 call-site HiHooks on the visits' normalDialog calls, the three LoHooks that skip
        // a question and the two code patches that store the shrine's spell / witch hut's skill. Installed whatever the
        // setting; the run keeps them on in both states and sets HD's variable (hd_main.cpp ApplyOptionRun). Not
        // normalDialog's own HiHook (0x4f6c00): Diff_ObjectVisits takes that entry and calls HD's handler itself.
        {"HD.UI.AdvMgr.SkipMapMsgs", &H::skipMapMessages,
         {0x49f1fa, 0x49f536, 0x4a0ddf, 0x4a1025, 0x4a1109, 0x4a1155, 0x4a131b, 0x4a17b7, 0x4a1d0c, 0x4a1d43,
          0x4a1e06, 0x4a1eef, 0x4a1f27, 0x4a1f69, 0x4a1fb4, 0x4a2162, 0x4a223a, 0x4a22a8, 0x4a22e3, 0x4a23cc,
          0x4a2403, 0x4a2e5b, 0x4a2ea6, 0x4a2f3c, 0x4a2f8d, 0x4a3041, 0x4a32aa, 0x4a332f, 0x4a3361, 0x4a33e6,
          0x4a346f, 0x4a34a1, 0x4a356c, 0x4a35a3, 0x4a379b, 0x4a3805, 0x4a389c, 0x4a38ec, 0x4a3956, 0x4a398d,
          0x4a3a7c, 0x4a3ab3, 0x4a3c4f, 0x4a3f65, 0x4a417a, 0x4a41b1, 0x4a42e9, 0x4a4db4, 0x4a4df8, 0x4a524c,
          0x4a52b9, 0x4a53e8, 0x4a5517, 0x4a5572, 0x4a5635, 0x4a5696, 0x4a5bee, 0x4a5dbe, 0x4a5df0, 0x4a5e54,
          0x4a5f59, 0x4a5f92, 0x4a5fec, 0x4a603a, 0x4a63d2, 0x4a65f3, 0x4a6679, 0x4a6776, 0x4a7a00, 0x4a7aaf,
          0x4a7ae5, 0x4a7b56, 0x4a7b91, 0x4a7c8e, 0x4a7cc6, 0x4a7d0e, 0x4a7e25, 0x4a849b, 0x4a853a, 0x4a85a6,
          0x4a8645, 0x4a86cc, 0x4a885d, 0x4a8904, 0x4a8b88, 0x4a8bcb, 0x4a9156, 0x4a9341, 0x4a9385, 0x4a957a,
          0x4a95ea, 0x4a9630, 0x4a96b0, 0x4a9a0a, 0x4a9e8d, 0x4aa2b4, 0x4ac21d, 0x4ae34c, 0x573dde}},
        // Block B1: HD.TE's combat hooks under HD.UI.Ext.CombatMgr bit 2. Only checkWin's HiHook is outside a shared
        // chain (doCombat 0x4ad160, doSpellAI 0x422f20, main 0x473a00, 0x4786b0 share entries with SoD_SP / HD+);
        // the stand tests call HD's handlers directly (hd_diff_combat.cpp).
        {"HD.UI.Ext.CombatMgr", &H::extCombatMgr, {0x475c20}},
        // combatManager::open's save, clear and restore of the mouse hex option, NOPs (Diff_CombatStart).
        {"HD.UI.CombatMgr.CursorShadowAlwaysOn", &H::cursorShadowAlwaysOn, {0x46262e, 0x462636, 0x462be5}},
        // Block C4: bit 1 of the same setting (the bar's pictures, TCombatWindow's constructor, combatMessage, the
        // hover's vftable slot) with the chat's font, and HD.Fix.Cosmetic's patches of the bar. Run them together with
        // hires=1 and HD.SoD.CommonFiles=1 (the pictures): Diff_CombatInput then compares the bar's pixels.
        {"HD.UI.Ext.CombatMgr.Bar", &H::bigCombatBar, {0x46b7a4, 0x46bbc4, 0x471d20, 0x4729d0, 0x63d538, 0x471e6d}},
        {"HD.Fix.Cosmetic.CombatBar", &H::cosmeticCombatBar,
         {0x46b2ce, 0x46b2d0, 0x46b353, 0x46b355, 0x46b3d8, 0x46b3da, 0x46b45d, 0x46b45f, 0x46b4e5, 0x46b4e7, 0x46b56d,
          0x46b56f, 0x46b5f5, 0x46b5f7, 0x46b7a4, 0x46b806, 0x46b808, 0x46b87d, 0x46b87f, 0x46b916, 0x46b918, 0x46bbc4}},
        // The heroes' panels that stay (with hires=1 on a copy wider than 955): unShow's HiHook; main's part of it by
        // HdCombat_HeroInfo.
        {"HD.UI.Battle.ShowAlwaysHeroInfo", &H::alwaysHeroInfo, {0x46c9c0}},
        // Block D1: HD.SoD's file hooks (GetBitmap816's, GetBitmap16's loadBitmap16 call's and fopen's HiHooks, GetSprite's
        // LoHook), HD.Misc.Misc's GetSprite HiHook with the two silenced messages, the two silenced archive throws.
        // The diff tests' ResourceContext has no overlay; the handlers are compared by hd_diff_resources.cpp.
        {"HD.SoD.CommonFiles", &H::commonFiles, {0x55aa10, 0x55b22a, 0x55ca26, 0x619691}},
        {"HD.Misc.Misc", &H::defFallback, {0x55c9c0, 0x55caa4, 0x55cb23}},
        {"HD.Fix.LodNotFoundExeptionOff", &H::lodNotFoundOff, {0x55a5e6, 0x55a6a1}},
        {"HD.Fix.Crit.TextFilesBugs", &H::textFilesBugs, {0x55bfe0, 0x55c2b0}},
        {"HD.Misc.Misc.Defaults", &H::firstRunDefaults, {0x50b690}},
        // Block B2: TSpellbookWindow's constructor HiHook and the table patches of the constructor, gotoPage and
        // windowHandler (HdUi_SpellBookTables / HdUi_SpellBookHook).
        {"HD.UI.Ext.SpellBook", &H::spellBook,
         {0x59c0f0, 0x59c21e, 0x59c260, 0x59c291, 0x59c298, 0x59c29d, 0x59c2f4, 0x59c2f7, 0x59c304, 0x59c30e,
          0x59c315, 0x59c31a, 0x59c371, 0x59c374, 0x59c381, 0x59c3a2, 0x59c3a9, 0x59c3ae, 0x59c408, 0x59c40b,
          0x59c418, 0x59c422, 0x59c429, 0x59c42e, 0x59c488, 0x59c48b, 0x59c498, 0x59c4b9, 0x59c4c0, 0x59c4c5,
          0x59c4f6, 0x59c51f, 0x59c522, 0x59c52f, 0x59c539, 0x59c540, 0x59c545, 0x59c576, 0x59c59f, 0x59c5a2,
          0x59c5af, 0x59ca0d, 0x59ca19, 0x59ca1b, 0x59ca20, 0x59ca25, 0x59ce9c, 0x59cf85, 0x59cfb7, 0x59cfbd,
          0x59cfc0, 0x59cfc3, 0x59cfc6, 0x59d24b, 0x59d24d, 0x59d24e, 0x59d24f, 0x59d256, 0x59d269, 0x59d273,
          0x59d2a9, 0x59d2af, 0x59d2b2, 0x59d2b7, 0x59d396, 0x59d39e, 0x59d3a6, 0x59d3a8, 0x59d3ab, 0x59d4ae,
          0x59d4e0, 0x59d537, 0x59d5b6, 0x59d65f, 0x59d681, 0x59d6b6, 0x59d6b8, 0x59d6b9, 0x59d6be, 0x59d6c3,
          0x59d6c9, 0x59d6cd, 0x59d6d3, 0x59d6d6, 0x59d6db, 0x59d6dd, 0x59d6e2, 0x59d6e4, 0x59d6e6, 0x59d6eb,
          0x59d6f1, 0x59d715, 0x59d71d, 0x59d720, 0x59d722, 0x59d724, 0x59d728, 0x59d72a, 0x59d72d, 0x59d72f,
          0x59d733, 0x59d735, 0x59d738, 0x59d73b, 0x59d73e, 0x59d73f, 0x59d744, 0x59d747, 0x59d74b, 0x59d74d,
          0x59d74f, 0x59d752, 0x59d839, 0x59d8b0, 0x59d8f8, 0x59d940, 0x59d99a, 0x59da19, 0x59da25, 0x59da2f,
          0x59da30, 0x59da33}},
        // Block B6 (hd_diff_widgets.cpp calls HD's handlers directly). Not here: normalDialog's (0x4f6c00) and the main
        // menu's (0x4fbda0, 0x4d5b50) sites, chains shared with HD.TE's and SoD_SP's links, and appWndProc's hook
        // (HD.UI.ClipCursor: no injection of its own).
        {"HD.Fix.Font.HighlightedText", &H::fixFontHighlight, {0x4b51f0, 0x4b50a8, 0x4b50b5, 0x4b4f00}},
        {"HD.Fix.Font.NegativeShift", &H::fixFontNegativeShift, {0x4b534a, 0x4b53e6}},
        {"H3.TextColor", &H::textColors, {0x4b51fa, 0x4b54d4, 0x4b5196, 0x4b4f74, 0x5bafb7, 0x57d394}},
        {"HD.UI.Ext.TextEditBox", &H::textEditBox, {0x4ec7c0, 0x5bb500}},
        // Block B5: HD.SoD's town hooks under HD.UI.Ext.TownMgr bit 1 outside shared chains: setArmyCommand, doCommand
        // and the garrison window's handler (the town manager's main 0x5d3640 is a chain with HD.TE's rename and the
        // ExchangeHeroesCastle pack: the stand tests call HD's handlers directly, hd_diff_town.cpp). AutoSet: the
        // recruit window's open and main (the main's entry is HD+'s too: HD+ is not loaded on the stand). The mode
        // variables (HD.Option.ArmyMngMode, HD.UI.RecruitDlg.AutoSet.Max) have no injections: the stand tests set them.
        {"HD.UI.Ext.TownMgr", &H::extTownMgr, {0x5c7800, 0x5d5010, 0x5d0d10, 0x5c38d0, 0x5d382f, 0x5d590d}},
        {"HD.UI.RecruitDlg.AutoSet", &H::recruitAutoSet, {0x5502a0, 0x550d40}},
        {"HD.Town.ShowAvailableCreatures", &H::showAvailable, {0x5c3fdd, 0x5c5f40}},
        {"HD.Fix.Crit.MpNotMeTownQV", &H::fixTownQuickView, {0x5d4659}},
        // Block B4 (HdMenu_* runs HD's handlers itself).
        {"HD.Fix.Crit.ScenarioMgr.MapTime", &H::fixLobbyMapTime, {}},
        {"HD.UI.Ext.ScenarioMgr.Folders", &H::mapFolders, {}},
        {"HD.Fix.Crit.MapsOver5000", &H::fixMapsOver5000, {}},
        {"HD.UI.Ext.ScenarioMgr", &H::scenarioSetup, {}},
        {"HD.Misc.RenameRandMap", &H::renameRandomMaps, {}},
        {"HD.Misc.TournamentSaver", &H::dayStampSaves, {}},
        {"HD.Fix.Cosmetic", &H::fixLobbyArrows, {}},
        // Block C6 (HdWin_* runs HD's handlers itself; 0x5b0100, 0x46f300, 0x4dd540 and 0x4f0506 are chains with SoD_SP's).
        {"HD.UI.Ext.HeroDlg", &H::heroScreen, {}},
        {"HD.UI.Ext.LvlUpDlg", &H::levelUpWindow, {}},
        {"HD.UI.Ext.SwapMgr", &H::heroMeeting, {}},
        {"HD.UI.Ext.ArtMerchantDlg", &H::artMerchant, {}},
        {"HD.Fix.Crit.ArtMerchantDlg.Backpack", &H::fixMerchantBackpack, {}},
        {"HD.Fix.KingdomOverview.MultiDwelling", &H::kingdomDwellings, {}},
        {"HD.UI.Ext.CombatOptionsDlg", &H::extCombatOptions, {}},
        // The single rows: the windows' changes (with "modfiles=1": HD_QVBK.pcx and garripop.pcx are HD's files), the
        // slider's wheel message.
        {"HD.Fix.Cosmetic", &H::cosmetic,
         {0x402f00, 0x402f49, 0x4e76b0, 0x52efb0, 0x52fdd3, 0x530600, 0x530cb0, 0x5cec51, 0x5d52cf, 0x5ef8d0}},
        {"HD.Misc.Misc", &H::sliderWheel, {0x5967d0}},
        // HD+'s hooks on the AI's creature swapper (our name: HD+ has one setting for all it does).
        {"HD+.AiSwapper", &H::aiSwapper, {0x42c778, 0x42c8ad, 0x42c830}},
        // HD+'s windows and texts (Options::Hd::plus): the watched player's (hdopt::HdPlusWatch keeps HD+'s pointer), the
        // recruit window, the portal, the market, the army window, a text field's background, the web addresses, the
        // colours of game.pal, wzx_HW's quest log. Not here, in chains with others: townManager::main 0x5d3640
        // (hd_main.cpp keeps HD+'s links of it) and heroView 0x4e1a70 (hd_diff_hdplus_windows.cpp calls HD+'s handler).
        {"HD+.Windows", &H::plus,
         {0x40cba9, 0x40cd16, 0x40cd86, 0x40cf6c, 0x40d885, 0x40daa0, 0x40dc76, 0x40dd81, 0x4154e8, 0x415655, 0x4156c5,
          0x4158b2, 0x46133e, 0x413f35, 0x414699, 0x4149ef, 0x414cd4, 0x409c84, 0x409d68, 0x45298a, 0x4529a2, 0x55097e,
          0x5d4644, 0x4bd8c4, 0x4c0393, 0x4c73f5, 0x588a3b, 0x54ec50, 0x5d2ddc, 0x5ebaa0, 0x5ec280, 0x5ec950, 0x5ec7f5,
          0x5ed1e7, 0x5ee619, 0x5ee756, 0x5ee8c0, 0x5f37ea, 0x5f37f8, 0x5f3800, 0x5bb7f3, 0x5bb7f9, 0x5bc860, 0x55b5f0,
          0x52dda0, 0x55521b, 0x5555b9, 0x555626, 0x578e43}},
        // HD+'s and wzx_HW's rules on the adventure map and for the computer players (our names again). Not here:
        // sites shared with links the mod does not have (0x408710, 0x449b60, 0x4bfb30, 0x55c2b0: HD+'s links alone,
        // InstallHdPlus*Link), the map screen's (0x406f60, 0x4074bb, 0x407550: hd_diff_maprules.cpp calls the handlers)
        // and the saves' (0x4bca60, 0x4be0b0, 0x4bd880, 0x4beb40: HdStand_MarksInSave).
        {"HD+.MapRules", &H::mapRules,
         {0x402450, 0x40cb24, 0x415478, 0x41d3a4, 0x41d4c3, 0x41d8eb, 0x41d901, 0x49b710, 0x4a3d9a, 0x4aa22c,
          0x4bc538, 0x4bc55a, 0x4bee60, 0x4c1f8b, 0x4d7c4b, 0x4e259b, 0x4e2c70, 0x503b0f, 0x505e15, 0x534624}},
        {"HD+.AiRules", &H::aiRules,
         {0x42d922, 0x42d929, 0x42da39, 0x42dad9, 0x44aa4f, 0x44aa58, 0x528277, 0x528288, 0x528a95, 0x528d93, 0x56b270}},
        // HD's four radar hooks and its jump over the nwcphisherprice arm (no setting; `loaded` is our gate).
        {"HD.SoD.Radar", &H::loaded, {0x40a077, 0x5fccd6, 0x5fccee, 0x5fd156, 0x402947}},
        // The spell scroll's pictures (with "modfiles=1": def.SpScrArt is built for the stand): the drawing, the altar,
        // the dialogs' icons, the hero screen, the kingdom overview, the meeting, the artifact merchant. The pointer's
        // hook 0x50cea0 is not here: the stand records setPointer (HdAdv_SpellScrollPointer calls HD's handler).
        {"HD.UI.Ext.SpellScroll", &H::spellScroll,
         {0x47be90, 0x4eb0d0, 0x4f5540, 0x562ad0, 0x4db200, 0x4db460, 0x51e21a, 0x51e241, 0x51e452, 0x51e476, 0x5229ff,
          0x5af290, 0x5af4e0, 0x5ea9d0, 0x5ff3a0}},
    };
    return options;
}

// The injections of SoD_SP's fixes without an option that the mod has (Options::SodSp::loaded): with ours loaded they
// stay in the image too. The monster growth in perWeek; the hiring bit in hero::placeInMap and the prison (Hireable's
// handler, which also acts in single player whatever the option); the movement records (h3/mod/sodsp_movement.h:
// hero::initialize, game::nextPlayer's refills and unowned heroes, the two stables). Block A1's combat fixes:
// considerSingleEnchantment's Clone test, newTurn in the wait phase (nextArmy's patch and newTurn's LoHook), getCommand's
// First Aid Tent and own stack, doVictory's pass (Development), handleCastWallSpell's Force Field cells (two patches and
// a LoHook); setupCombat's and checkWin's hooks only keep and reset SoD_SP's own state (no effect on the game).
inline const std::vector<uint32_t>& LoadedInjections() {
    static const std::vector<uint32_t> injections = {
        0x4c8872, 0x4d7bf0, 0x4a3d14, 0x4d91c5, 0x4c70b0, 0x4c7103, 0x4c717b, 0x4c7196, 0x4a5d32, 0x5bddde,
        0x43a2c0, 0x446bcd, 0x464df1, 0x476143, 0x47617b, 0x476e12, 0x5a365d, 0x5a36a5, 0x5a37b9, 0x463606, 0x475c51,
        0x42437d,
        // A2: SoD_SP's save format (re/notes/hd-logic-specs.md 3.2): the header's 0x1f and the pools' dword counts on
        // save and load, the event decode after the timed events, loadGame's reset, the unsigned sign count (its
        // direct write); game::save's HiHook is a chain (InstallSodSpSaveLink).
        0x4c4bf5, 0x4b926d, 0x4b95ad, 0x4b8f67, 0x4bcb59, 0x4b9013, 0x4b93c3, 0x4b9063, 0x4b93f3, 0x4b8d93, 0x4b8de1,
        0x4fe541, 0x4beff0, 0x4b8dde,
        // The map maker's blob (readResourceData, h3/mod/sodsp_blob.h): a map with it locks options for the game.
        0x4ffbdd,
        // A2: the map start (the AI tactic, HeroExtra::reset, 48+ seers, WoG monoliths, the relic's def with its direct
        // write, loadMap's Development kind) and the experience guard with its three markers.
        0x4bfee3, 0x4b8150, 0x574d5c, 0x574df2, 0x4c1313, 0x4c140c, 0x4c9c07, 0x4c9700, 0x4c9662, 0x4c2145, 0x502b9c, 0x4e37b5,
        0x4025f5, 0x4a65ff, 0x4bfcf7,
        // A2 part 2: the map reader's limits (1024 boxes / events, 4096 monster messages and their 12-bit index, the
        // "does not grow" keep mask), readString's length, the shroud record's count (load and save).
        0x500392, 0x5010ba, 0x501c56, 0x501c74, 0x501d2e, 0x4c5d0b, 0x49b970, 0x49baa2,
        // A2 part 2: header 0x1f read as SoD (NewSMapHeader::read, initNewGame, the lobby's getHeader, update,
        // setCurrentMap, onBeginGame).
        0x4c4159, 0x51378c, 0x5836da, 0x5849ca, 0x585bd4, 0x58c165,
        // A7b: writeMapHeader's town choice names (rmg/generator.cpp; the generator's tests are GOG-only).
        0x54a4a2,
        // A3: the adventure spells (skuttleBoat's record, dimensionDoor's cost, townGate's charge), the 12-bit monster
        // record index, creatureBankEvent's mobilizeCurrHero, the WoG monoliths (getRandomLith, enterLith: chains with
        // wzx_HW's links, inactive without its rules), the maximum movement refreshes (doEventAnchor, doEventHero: a
        // chain with HD+'s link, inactive without <HD+>; doEvent, the Lighthouse, town::view, town::createBuilding),
        // equipArtifact / removeArtifact's second dword, splitArmy's zero limit.
        0x41d093, 0x41d433, 0x41d9d4, 0x41da12, 0x4a67bc, 0x4a73f0, 0x4ac157, 0x4cd840, 0x56a6d0, 0x49e340, 0x4a2470,
        0x4aa76b, 0x4a9173, 0x5be69a, 0x5bed30, 0x4e2ccb, 0x4e2f67, 0x42dda6,
        // A3: SoD_SP's direct writes (hd::DirectWrites): the object index read unsigned (eraseObj, recordEraseObject,
        // the AI's puzzle tile), doEventArena's other answer, getSpecialTerrain's hero -1.
        0x4aa82e, 0x49c021, 0x52cd26, 0x52cd2a, 0x52cd2d, 0x52cd36, 0x49e4ed, 0x4fd496,
        // The high scores' campaign tab with days and score (THighScoreWindow::update), the computer's hidden
        // teleports (teleportTo): direct writes too. Its four building pictures: InstallSodSpBuildingPictures.
        0x4e9fb7, 0x4e9fbc, 0x4ea08e, 0x4ea09e, 0x4ea0ac, 0x4ea0d4, 0x4ea1e3, 0x4ea21d, 0x4ea223, 0x4ea246, 0x41dbe9,
        // B1 part 2: the hint line (the damage range, combatMessage's last call, the spells' line and the teleport's
        // destination), the creature panels' durations, the results' counts past 9999, checkConfigFile's last speed
        // (the table's references: InstallSodSpCombatSpeeds). The options window with the ten marks: its constructor's
        // two writes (no speed buttons, none looked up) and the LoHook after it. Undone, the original's constructor
        // looked for the button of a speed past 2 and faulted on the null widget (Diff_CombatInput).
        0x493053, 0x492e4f, 0x5a8bf9, 0x5a8ad5, 0x46d12b, 0x46d4cb, 0x46d9f0, 0x470d82, 0x50b558,
        0x46e1f0, 0x46f07a, 0x4682b9,
        // The rest without an option (h3_hdstand's hd_diff_sodsp_rest.cpp): the hint text emptied first, the damage
        // estimate under Forgetfulness, the hidden events' pictures, a dialog's text in the middle, the garrison's
        // quick view with Alt, horizontal sliders, the sound archives' search, the town (every dwelling, the guild
        // without a book, upgrades with A, the hero with no slot chosen), the tavern, the gift, the artifact market's
        // arrows, View World's clipped symbols and its gates (with SoD_SP's writes into the switch's tables), the
        // compressed frames' source column, the combat's obstacles from the battle's own seed.
        0x40b0e2, 0x492f78, 0x4a0c1a, 0x411203, 0x411236, 0x4112d8, 0x4112ed, 0x4112f6, 0x4f6410, 0x530db8, 0x596520,
        0x5965c3, 0x596606, 0x596655, 0x5987a0, 0x55c46c, 0x5c380c, 0x5cea83, 0x5ceacb, 0x5d45fd, 0x5d52bf, 0x5d84d0,
        0x5eda0a, 0x5ee601, 0x5ee73e, 0x5f788c, 0x5f857f, 0x5f854f, 0x5f864e, 0x5f8650, 0x5f8686, 0x5f868a, 0x47ca04,
        0x47d69f, 0x4626cf, 0x4f49e0, 0x40755f,
        // Direct writes: the Cancel button's picture (the split window, the tavern) and the creature window's cast button,
        // moved to the left.
        0x449a41, 0x5d7aca, 0x5f3d9f, 0x5f3da4, 0x5f3df5, 0x5f3dfa};
    return injections;
}


// H3_HD_OPTIONS=HdPlus=1: HD+'s handlers behind SoD_SP's options with SoD_SP's gates over them: random and rand, the
// two seeds of the map's battles, berserkAttack, getBerserkTargets, goBerserk, the melee search's test and its two
// patches, damageClone's place. doCombat's entry 0x4ad160 (six other links there) is called alone (hd_diff_hdplus.cpp).
constexpr const char* kHdPlus = "HdPlus";
// Its handlers behind SoD_SP's options (h3/mod/hdplus.h HdPlusBehind).
inline const std::vector<uint32_t>& HdPlusBehindInjections() {
    static const std::vector<uint32_t> injections = {0x50c7c0, 0x61842c, 0x4abba9, 0x4ac2d6, 0x422440, 0x445305,
                                                     0x4454fd, 0x4b352f, 0x4b37a5, 0x4b37bc, 0x5a70c1};
    return injections;
}
inline const std::vector<uint32_t>& HdPlusInjections() {
    static const std::vector<uint32_t> injections = [] {
        std::vector<uint32_t> all = HdPlusBehindInjections();
        // block C7 (Options::Hd::plus): the winner's artifacts, the faerie dragon, removeObstacle, the hidden flight, no
        // hero's spell level; main ends after the opponent's placement; the round's number in the log
        all.insert(all.end(), {0x426fa2, 0x426fa3, 0x447270, 0x447297, 0x466710, 0x473e97, 0x475b19, 0x4b4b84, 0x4e52f0});
        return all;
    }();
    return injections;
}
// The state of HD_SOD.dll's own C runtime generator (_getptd()->_holdrand; its rand 0x010da42c starts with the call).
inline uint32_t* HdPlusRandState() {
    constexpr uint32_t kRand = 0xda42c;
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    if (!m || m[kRand] != 0xe8) return nullptr;
    int32_t rel;
    std::memcpy(&rel, m + kRand + 1, 4);
    return reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t* (*)()>(m + kRand + 5 + rel)() + 0x14);
}

// H3_HD_OPTIONS=hires=1: HD.SoD's hooks and patches that put the combat screen at HD.Battle on a larger surface
// (block C4's combat rows). Left out: main's hook 0x473a00 (the wheel, the log: tested on its own), the side panels'
// constructors 0x46bec0 / 0x46ca00 (HdLayout_CombatPanels), unShow's 0x46c9c0 (its own option), viewArmy's 0x468499 (HdLayout_CombatPlaces).
constexpr const char* kHiRezCombat = "hires";
inline const std::vector<uint32_t>& HiRezCombatInjections() {
    static const std::vector<uint32_t> injections = {
        0x43e3c0, 0x43e462, 0x43e4aa, 0x43f413, 0x43f45f, 0x43f4aa, 0x43f52d, 0x43f57a, 0x43f58c, 0x446173, 0x4461a5,
        0x44663f, 0x446799, 0x44692e, 0x462bca, 0x462bcf, 0x466cb7, 0x466cf7, 0x467815, 0x46784b, 0x4678d9, 0x467909,
        0x467c3e, 0x467c87, 0x467cbe, 0x467d41, 0x467db9, 0x467dcb, 0x46810b, 0x468153, 0x46818d, 0x46820b, 0x468256,
        0x468268, 0x468c7b, 0x46bb8b, 0x46beaf, 0x46df36, 0x46fe58, 0x47167a, 0x47167f, 0x4725e4, 0x472604,
        0x472da8, 0x472dad, 0x4746b0, 0x47714e, 0x477153, 0x477168, 0x47716d, 0x47811f, 0x479bab, 0x47ba90, 0x479bed, 0x49333d,
        0x493a0a, 0x493e19, 0x493e4c, 0x49407d, 0x4940e8, 0x494137, 0x4946e9, 0x494771, 0x494d11, 0x494e1a, 0x494f18,
        0x4951af, 0x495442, 0x495576, 0x495590, 0x49679b, 0x4b4a6b, 0x4b4b53, 0x59f15f, 0x59f306, 0x5a1e8a, 0x5a1f0a, 0x5a1fbb,
        0x5a2004, 0x5a304c, 0x5a31dc, 0x5a33cf, 0x5a35dc, 0x5a38aa, 0x5a3b0a, 0x5a5a02, 0x5a5a88, 0x5a5cbb, 0x5a5cdc,
        0x5a615a, 0x5a7fd8, 0x5a8048, 0x5a82ec, 0x5a830c,
        // the surface's edges in updateScreen, saveFizzleSourceX and fizzleForwardX
        0x6031bc, 0x6031c3, 0x6031d2, 0x6031da, 0x6032d5, 0x6032dc, 0x6032e6, 0x6032ed, 0x6033e5, 0x6033ec, 0x6033fd,
        0x603404,
        // the Smacker version of every video (Diff_VideoPlayer)
        0x5975f5, 0x597888};
    return injections;
}

// The adventure view's constants in the game's logic (events, spells, the hero's and the town's context, the hero's
// steps): HD's larger view for the ordinary logic tests, on a stand copy with <UI.HiRezCore> = 1.
constexpr const char* kHiRezMap = "hiresmap";
inline const std::vector<uint32_t>& HiRezMapInjections() {
    static const std::vector<uint32_t> injections = {
        0x40af56, 0x40af5c, 0x4174b0, 0x4174b5, 0x417721, 0x417726, 0x417812, 0x417832, 0x41794f, 0x417970, 0x417db1,
        0x417dd0, 0x417fee, 0x417ff3, 0x418013, 0x41803c, 0x419341, 0x419346, 0x4195ef, 0x4195f3, 0x4195fe, 0x419607,
        0x41960b, 0x419617, 0x4196e6, 0x4196eb, 0x41994a, 0x41996a, 0x419a06, 0x419a25, 0x419ab9, 0x419ada, 0x41cc84,
        0x41ccb9, 0x41dc9f, 0x41dcc2, 0x41dd9b, 0x41dda0, 0x41ddc5, 0x41ddca, 0x41de41, 0x41de62, 0x47fbee, 0x47fc0d,
        0x47fd40, 0x47fd6d, 0x47fdb3, 0x47fdb8, 0x47fe9f, 0x47fea4, 0x480b9c, 0x480bc3, 0x480cf4, 0x480d18, 0x49debf,
        0x49dec4, 0x49dee9, 0x49deee, 0x49e3e3, 0x49e3e8, 0x49e40d, 0x49e412, 0x49e63e, 0x49e643, 0x49e668, 0x49e66d,
        0x49e94c, 0x49e951, 0x49e976, 0x49e97b, 0x49ec08, 0x49ec0d, 0x49ec32, 0x49ec37, 0x49f3d4, 0x49f3d9, 0x49f3fe,
        0x49f403, 0x4a0ada, 0x4a0adf, 0x4a0b04, 0x4a0b09, 0x4a0ea5, 0x4a0eaa, 0x4a0ecf, 0x4a0ed4, 0x4a206e, 0x4a2073,
        0x4a2098, 0x4a209d, 0x4a3df6, 0x4a3dfb, 0x4a3e1f, 0x4a3e24, 0x4a4635, 0x4a463a, 0x4a465f, 0x4a4664, 0x4a47ed,
        0x4a47f2, 0x4a4817, 0x4a481c, 0x4a49cb, 0x4a49d0, 0x4a49f5, 0x4a49fa, 0x4a4c22, 0x4a4c27, 0x4a4c4c, 0x4a4c51,
        0x4a4e99, 0x4a4e9e, 0x4a4ec3, 0x4a4ec8, 0x4a5079, 0x4a507e, 0x4a50a3, 0x4a50a8, 0x4a5aa7, 0x4a5aac, 0x4a5ad1,
        0x4a5ad6, 0x4a5cac, 0x4a5cb1, 0x4a5cd6, 0x4a5cdb, 0x4a6316, 0x4a631b, 0x4a6340, 0x4a6345, 0x4a69f8, 0x4a69fd,
        0x4a6a22, 0x4a6a27, 0x4a6bea, 0x4a6bef, 0x4a6c14, 0x4a6c19, 0x4a6e58, 0x4a6e5d, 0x4a6e82, 0x4a6e87, 0x4a71cc,
        0x4a71d1, 0x4a71f7, 0x4a71fc, 0x4a8fc0, 0x4a8fc5, 0x4a9893, 0x4a9898, 0x4a98bd, 0x4a98c2, 0x4aaa0b, 0x4aaa21,
        0x4ac6ec, 0x4ac6f1, 0x4ac716, 0x4ac71b, 0x4ac93a, 0x4ac93f, 0x4ac964, 0x4ac969,
        // the computers' guess of the grail (getPuzzleOrigin, matchPuzzle): a visited obelisk's
        0x4ce744, 0x4ce762, 0x52d882, 0x52d89f,
        // viewPuzzle: the ambient sounds' point after it
        0x41a9f0, 0x41a9fe,
        // g_advMapViewLimits' initializer: the right and bottom edges a boat's dissolve is cut at
        0x405d4b, 0x405d5f,
        // the whole screen shown again: by the first new turn, the town's mage guild (its message without a book; found
        // by 21 days of Diff_E2E_HumanDays), hall and castle
        0x4cc582, 0x4cc587, 0x5cebc6, 0x5cebcb, 0x5d2cae, 0x5d2cb3, 0x5d5914, 0x5d5919};
    return injections;
}

inline uint8_t* SodSpOption(int index) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + kSodSpOptions + index : nullptr;
}

// HD.SoD's link of game::playRecordedEvents' HiHook chain alone (block A7): a jump at 0x49d410 to a thunk that calls
// HD_SOD.dll's handler (RVA 0x3ba80, stdcall (hook, this); it reads only the globals and never calls the original);
// the body's (RVA 0x4a2a0) read of HD.Af.RepareFunc (`mov eax, [eax]` at +0x16) made `xor eax, eax`: HD.Af's repair
// function (another module's, it rewrites heroes) does not run. False: HD_SOD.dll missing or other bytes there.
inline bool InstallHdSodReplayLink() {
    constexpr uint32_t kPlayRecorded = 0x49d410, kHandler = 0x3ba80, kRepairRead = 0x4a2a0 + 0x16;
    static const uint8_t kPrologue[3] = {0x55, 0x8b, 0xec};
    HMODULE m = GetModuleHandleA("HD_SOD.dll");
    if (!m || std::memcmp(reinterpret_cast<const void*>(uintptr_t(kPlayRecorded)), kPrologue, 3) != 0) return false;
    const uintptr_t base = reinterpret_cast<uintptr_t>(m);
    uint8_t* repair = reinterpret_cast<uint8_t*>(base + kRepairRead);
    if (!(repair[0] == 0x8b && repair[1] == 0x00) && !(repair[0] == 0x33 && repair[1] == 0xc0)) return false;
    static uint8_t* code = nullptr;
    if (!code) code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!code) return false;
    const uint32_t handler = uint32_t(base + kHandler);
    const uint8_t thunk[] = {0x51,                                      // push ecx (this)
                             0x6a, 0x00,                                // push 0 (the hook object, unread)
                             0xb8, uint8_t(handler), uint8_t(handler >> 8), uint8_t(handler >> 16),
                             uint8_t(handler >> 24),                    // mov eax, handler
                             0xff, 0xd0,                                // call eax (ret 8)
                             0xc3};                                     // ret
    std::memcpy(code, thunk, sizeof thunk);
    DWORD old = 0;
    VirtualProtect(repair, 2, PAGE_EXECUTE_READWRITE, &old);
    repair[0] = 0x33;
    repair[1] = 0xc0;
    VirtualProtect(repair, 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), repair, 2);
    uint8_t jump[5] = {0xe9};
    const uint32_t rel = uint32_t(uintptr_t(code)) - (kPlayRecorded + 5);
    std::memcpy(jump + 1, &rel, 4);
    uint8_t* site = reinterpret_cast<uint8_t*>(uintptr_t(kPlayRecorded));
    VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(site, jump, 5);
    VirtualProtect(site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return true;
}

// SoD_SP's naked stubs (re/notes/hd-sodsp-handlers.md "The naked stubs"): the exe site, the stub's offset in
// SoD_SP.dll, the offset of the dword holding the address the stub continues at and the length of the original
// instructions the stub stands for (it continues at site + length). SoD_SP writes `E9 rel32` at each site itself, so
// the sites are no injections of the stand. On the stand they are not in force: the turret stubs' jumps are absolute
// for SoD_SP's preferred base 0x10000000, which _HD3_.dll holds in the stand (the sites keep the file's bytes), and
// <HD+> = 1 puts HD.TE's LoHooks over the four FixCreaturesOverflow stubs (the stub then serves them in multiplayer
// only). The mod models SoD_SP without HD+, so an option run writes SoD_SP's jumps again (InstallSodSpStubs).
struct SodSpStub {
    uint32_t site, stub, back, length;
    uint32_t previous = 0;  // the offset of the hook the stub found at the site and goes to in a multiplayer game
};
inline const std::vector<SodSpStub>& TurretStubs() {
    static const std::vector<SodSpStub> stubs = {
        {0x41e39e, 0x3f90, 0x65764, 8},  // chooseBallistaTarget: call computeDefenderDamageReduction; fdivr [ebp-8]
        {0x41e4da, 0x3fd0, 0x65760, 8},  // the same, the second scan
        {0x46593e, 0x4010, 0x65768, 8},  // keepAttack: the same on [ebp-0x2c]
    };
    return stubs;
}
inline const std::vector<SodSpStub>& CreaturesOverflowStubs() {
    static const std::vector<SodSpStub> stubs = {
        {0x44aa4f, 0xf020, 0x659bc, 16, 0x69a40},  // armyGroup::swap: the moved count
        {0x42d922, 0xf080, 0x659c4, 11, 0x69a38},  // aiArrangeArmy: the amount stored
        {0x42da39, 0xf0d0, 0x659b8, 5, 0x69a3c},   // aiArrangeArmy: read back (shooters)
        {0x42dad9, 0xf110, 0x659c0, 5, 0x69a34},   // aiArrangeArmy: read back (the rest)
    };
    return stubs;
}
// In multiplayer the four overflow stubs jump on to the code that was at their sites before SoD_SP: HD.TE's LoHooks, which
// keep the whole counts too. An option run takes those hooks out and the jump would end in the original's 16 bits, a game
// that does not exist: without the link the stubs answer by the option in every game.
inline void UnlinkOverflowStubs() {
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!m) return;
    for (uint32_t link : {0x69a34u, 0x69a38u, 0x69a3cu, 0x69a40u}) *reinterpret_cast<uint32_t*>(m + link) = 0;
}
// SoD_SP's writes into the campaign bonuses' building pictures (the table 0x6755b8, 9 x 44 names; installer 0x100050c0,
// not in force on the stand). Returns how many were written.
inline constexpr struct { uint32_t offset; char name[13]; } kSodSpPictures[] = {
        {0x108, "BoRDwf1T.pcx"}, {0x1b4, "BoTCastW.pcx"}, {0x7c, "BoCsCrs1.pcx"}, {0x98, "BoCsCrs2.pcx"}};
// Whether a byte of the table (which the reads past g_dwellingType's rows reach) belongs to one of the four.
inline bool SodSpPictureSlot(uint32_t address) {
    if (!GetModuleHandleA("SoD_SP.dll")) return false;
    for (const auto& p : kSodSpPictures)
        if ((address & ~3u) == 0x6755b8 + p.offset) return true;
    return false;
}
inline int InstallSodSpBuildingPictures() {
    if (!GetModuleHandleA("SoD_SP.dll")) return 0;
    int n = 0;
    for (const auto& p : kSodSpPictures) {
        const char** slot = reinterpret_cast<const char**>(uintptr_t(0x6755b8 + p.offset));
        DWORD old = 0;
        if (!VirtualProtect(slot, 4, PAGE_READWRITE, &old)) continue;
        *slot = p.name;
        VirtualProtect(slot, 4, old, &old);
        ++n;
    }
    return n;
}
// What InstallSodSpStubs overwrote: the site's 5 bytes and the continuation dword.
struct SavedSite {
    uint32_t site;
    uint8_t bytes[5];
    uint32_t* back;
    uint32_t backValue;
};
inline void WriteCode(uint32_t site, const uint8_t* bytes) {
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(site));
    DWORD old = 0;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(p, bytes, 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}
// Writes `E9 rel32` to SoD_SP's stub at each site and the stub's continuation (site + length) where SoD_SP's dword
// holds 0 (a dword holding another address: the site is skipped); `saved` gets what was there (RestoreStubs). Returns how many sites were written.
inline int InstallSodSpStubs(const std::vector<SodSpStub>& stubs, std::vector<SavedSite>* saved = nullptr) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return 0;
    const uintptr_t base = reinterpret_cast<uintptr_t>(m);
    int n = 0;
    for (const SodSpStub& s : stubs) {
        uint32_t* back = reinterpret_cast<uint32_t*>(base + s.back);
        if (*back != 0 && *back != s.site + s.length) continue;  // not this site's stub
        if (saved) {
            SavedSite v{s.site, {}, back, *back};
            std::memcpy(v.bytes, reinterpret_cast<const void*>(uintptr_t(s.site)), 5);
            saved->push_back(v);
        }
        if (s.previous) {  // HD.TE's hook is out of the image: as SoD_SP leaves it without HD+ (0x1000f410)
            uint32_t* previous = reinterpret_cast<uint32_t*>(base + s.previous);
            if (saved) {
                SavedSite v = saved->back();
                v.back = previous, v.backValue = *previous;
                saved->push_back(v);
            }
            *previous = 0;
        }
        *back = s.site + s.length;
        uint8_t jump[5] = {0xe9};
        const uint32_t rel = uint32_t(base + s.stub) - (s.site + 5);
        std::memcpy(jump + 1, &rel, 4);
        WriteCode(s.site, jump);
        ++n;
    }
    return n;
}
// doCombat with the seed of SoD_SP's gate and HD+'s handler (hd_diff_hdplus.cpp); false when the entry is another.
bool InstallHdPlusBattleSeed();
// SoD_SP's two gates of BerserkAI that are direct jumps over HD+'s changes (installer 0x1000d93e): berserkAttack, whose
// stub goes on to HD+'s function through the dword +0x69a30, and the direction store HD+ took out of findCombatPath.
// Written where HD+'s jump and NOPs are, as the installer does; returns how many sites were written.
inline int InstallSodSpBerserkStubs() {
    static const std::vector<SodSpStub> attack = {{0x422440, 0xc7e0, 0x659b0, 7}};
    static const std::vector<SodSpStub> store = {{0x4b37a5, 0xc790, 0x659ac, 26}};
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!m) return 0;
    int n = 0;
    const uint8_t* site = reinterpret_cast<const uint8_t*>(uintptr_t(0x422440));
    if (*site == 0xe9) {
        int32_t rel;
        std::memcpy(&rel, site + 1, 4);
        const uint32_t target = 0x422445u + uint32_t(rel);
        if (target != uint32_t(uintptr_t(m)) + 0xc7e0) {
            *reinterpret_cast<uint32_t*>(m + 0x69a30) = target;
            n += InstallSodSpStubs(attack);
        } else {
            ++n;  // in force already
        }
    }
    const uint32_t* nops = reinterpret_cast<const uint32_t*>(uintptr_t(0x4b37a5));
    if (*nops == 0x90909090u)
        n += InstallSodSpStubs(store);
    else if (*reinterpret_cast<const uint8_t*>(nops) == 0xe9)
        ++n;
    return n;
}
inline void RestoreStubs(const std::vector<SavedSite>& saved) {
    for (auto v = saved.rbegin(); v != saved.rend(); ++v) {
        WriteCode(v->site, v->bytes);
        *v->back = v->backValue;
    }
}

// SoD_SP's ten combat speeds: the image's 18 references to s_combatSpeedMod (their addresses at +0x5aa58) moved to its
// table (+0x5aa2c), as its installer 0x10002c20 does in the game. Returns the references written.
constexpr uint32_t kSodSpSpeedTable = 0x5aa2c, kSodSpSpeedSites = 0x5aa58;
constexpr int kSodSpSpeedSiteCount = 18;
constexpr uint32_t kImageSpeedTable = 0x63cf7c;
inline int InstallSodSpCombatSpeeds(bool on = true) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return 0;
    const uint32_t table = on ? uint32_t(reinterpret_cast<uintptr_t>(m)) + kSodSpSpeedTable : kImageSpeedTable;
    const uint32_t other = on ? kImageSpeedTable : uint32_t(reinterpret_cast<uintptr_t>(m)) + kSodSpSpeedTable;
    const uint32_t* sites = reinterpret_cast<const uint32_t*>(reinterpret_cast<uint8_t*>(m) + kSodSpSpeedSites);
    int n = 0;
    for (int i = 0; i < kSodSpSpeedSiteCount; ++i) {
        uint32_t* at = reinterpret_cast<uint32_t*>(uintptr_t(sites[i]));
        if (*at != other && *at != table) continue;  // not a reference to the table (another build)
        DWORD old = 0;
        VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &old);
        *at = table;
        VirtualProtect(at, 4, old, &old);
        ++n;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    return n;
}

// The hint line's texts and colours: ours take SoD_SP.dll's (its std::strings from +0x66a28; its colour slots from
// +0x666fc, 16 bytes each, get ours by name).
constexpr uint32_t kSodSpColors = 0x666fc, kSodSpHintTexts = 0x66a28;
inline std::string SodSpString(uint32_t rva) {  // a std::string of the DLL: the characters or a pointer, +0x10 size
    const uint8_t* at = reinterpret_cast<const uint8_t*>(GetModuleHandleA("SoD_SP.dll")) + rva;
    const uint32_t size = *reinterpret_cast<const uint32_t*>(at + 0x10);
    const uint32_t capacity = *reinterpret_cast<const uint32_t*>(at + 0x14);
    return std::string(capacity >= 16 ? *reinterpret_cast<const char* const*>(at) : reinterpret_cast<const char*>(at),
                       size);
}
inline void ShareSodSpHintTexts() {
    h3::ui::SodSpColorTags() = true;
    auto text = [](uint32_t i) { return SodSpString(kSodSpHintTexts + i * 0x18); };
    h3::ui::SodSpTexts() = {text(0), text(1), text(2), text(3), text(4), text(5)};
    static std::string names[5];
    const h3::mod::Options::SodSp& s = h3::mod::Current().sodsp;
    const std::string* ours[5] = {&s.colorHitPoints, &s.colorKillAll, &s.colorKillSome, &s.colorMoveSequence,
                                  &s.colorBattleCoord};
    uint8_t* slots = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")) + kSodSpColors;
    for (uint32_t i = 0; i < 5; ++i) {
        names[i] = *ours[i];
        *reinterpret_cast<const char**>(slots + i * 16) = names[i].c_str();
    }
}

// The image's CRT rand state (_getptd()->_holdrand, +0x14). _getptd by its address: rand 0x61842c starts with the call
// to it in the original, but with HD+'s link kept there with a jump.
inline uint32_t ImageRandState() {
    constexpr uint32_t kGetptd = 0x61d8c3;
    const uint8_t* ptd = reinterpret_cast<uint8_t* (*)()>(uintptr_t(kGetptd))();
    return *reinterpret_cast<const uint32_t*>(ptd + 0x14);
}

// SoD_SP's link of a HiHook chain alone at the site (the other mods' links stay undone, as the mod keeps them the
// original): a jump at the site to a thunk that calls SoD_SP's handler (stdcall (hook, this, the arguments)) with a
// stand-in hook object whose default function (vtable +0x2c, stdcall (hook)) is a bridge to the original - the
// function's first 5 bytes (push ebp; mov ebp, esp; push -1) and a jump back. With syncRand (castSpell) the thunk first
// seeds SoD_SP's rand (its srand +0x4134b) from the image's rand state when mod::SodSpRandFollowsGame, as ours takes
// the game generator's at the same point.
struct HiHookLink {
    uint32_t object[1] = {};  // first: the handler's hook argument points here
    uint32_t vtable[16] = {};
    uint8_t* code = nullptr;  // the thunk, then the bridge at +32
    uint8_t saved[5] = {};
};
inline HiHookLink& CastSpellLinkState() {
    static HiHookLink link;
    return link;
}
inline HiHookLink& SaveLinkState() {
    static HiHookLink link;
    return link;
}
inline HiHookLink& OptionsHandlerLinkState() {
    static HiHookLink link;
    return link;
}
inline HiHookLink& SplitLinkState() {
    static HiHookLink link;
    return link;
}
inline void* __stdcall HiHookDefault(void* hook) { return static_cast<HiHookLink*>(hook)->code + 32; }
inline void __cdecl SyncSodSpRand() {
    if (!h3::mod::SodSpRandFollowsGame()) return;
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return;
    reinterpret_cast<void(__cdecl*)(uint32_t)>(reinterpret_cast<uintptr_t>(m) + 0x4134b)(ImageRandState());
}
// Returns false without the DLL or when the site does not hold the function's original first bytes (`prologue`: whole
// instructions, at least the jump's five bytes).
inline bool InstallHiHookLink(HiHookLink& l, const char* module, uint32_t site, uint32_t handler, bool syncRand,
                              const std::vector<uint8_t>& prologue) {
    const std::vector<uint32_t>& dropped = hd::Dropped();  // H3_HD_DROP: left out as an injection is
    if (std::find(dropped.begin(), dropped.end(), site) != dropped.end()) return false;
    HMODULE m = GetModuleHandleA(module);
    if (!m || std::memcmp(reinterpret_cast<const void*>(uintptr_t(site)), prologue.data(), prologue.size()) != 0)
        return false;
    if (!l.code)
        l.code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!l.code) return false;
    l.vtable[0x2c / 4] = uint32_t(uintptr_t(&HiHookDefault));
    l.object[0] = uint32_t(uintptr_t(l.vtable));
    uint8_t* p = l.code;
    auto put8 = [&](uint8_t v) { *p++ = v; };
    auto put32 = [&](uint32_t v) {
        std::memcpy(p, &v, 4);
        p += 4;
    };
    auto rel = [&](uint32_t to) { return to - (uint32_t(uintptr_t(p)) + 4); };
    if (syncRand) {
        put8(0x60);  // pushad
        put8(0x9c);  // pushfd
        put8(0xe8);  // call SyncSodSpRand
        put32(rel(uint32_t(uintptr_t(&SyncSodSpRand))));
        put8(0x9d);  // popfd
        put8(0x61);  // popad
    }
    put8(0x58);  // pop eax: the return address
    put8(0x51);  // push ecx: this
    put8(0x68);  // push the hook object
    put32(uint32_t(uintptr_t(l.object)));
    put8(0x50);  // push eax
    put8(0xe9);  // jmp the handler
    put32(rel(uint32_t(reinterpret_cast<uintptr_t>(m)) + handler));
    p = l.code + 32;  // the bridge
    for (uint8_t b : prologue) put8(b);
    put8(0xe9);
    put32(rel(site + uint32_t(prologue.size())));
    FlushInstructionCache(GetCurrentProcess(), l.code, 64);
    std::memcpy(l.saved, reinterpret_cast<const void*>(uintptr_t(site)), 5);
    uint8_t jump[5] = {0xe9};
    const uint32_t to = uint32_t(uintptr_t(l.code)) - (site + 5);
    std::memcpy(jump + 1, &to, 4);
    WriteCode(site, jump);
    return true;
}
inline bool InstallSodSpHiHookLink(HiHookLink& l, uint32_t site, uint32_t handler, bool syncRand,
                                   const std::vector<uint8_t>& prologue = {0x55, 0x8b, 0xec, 0x6a, 0xff}) {
    return InstallHiHookLink(l, "SoD_SP.dll", site, handler, syncRand, prologue);
}
// HD+'s links of two chains (HD+.MapRules): Space before a town in advManager::main, splitArmy without a window.
inline bool InstallHdPlusMainLink() {
    static HiHookLink link;
    return InstallHiHookLink(link, "HD_SOD.dll", 0x408710, 0x9d7e0, false, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x14});
}
inline bool InstallHdPlusSplitLink() {
    static HiHookLink link;
    return InstallHiHookLink(link, "HD_SOD.dll", 0x449b60, 0x9d780, false, {0x55, 0x8b, 0xec, 0x6a, 0xff});
}
inline bool InstallHdPlusNewMapLink() {  // a new game starts without the marks of the last one
    static HiHookLink link;
    return InstallHiHookLink(link, "HD_SOD.dll", 0x4bfb30, 0x99150, false, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x20});
}
inline bool InstallHdPlusSpreadsheetLink() {  // the naga bank's gems, without HD.SoD's link of the same chain
    static HiHookLink link;
    return InstallHiHookLink(link, "HD_SOD.dll", 0x55c2b0, 0x96c10, false, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x1c});
}
// SoD_SP's import of GetTickCount (its IAT slot +0x55008; getNewHeroId's reseed with Development) made to return a
// fixed seed, which ours takes too (mod::SodSpHeroSeed). Returns false without SoD_SP.
constexpr uint32_t kSodSpHeroSeed = 0x2a2a2a2a;
inline DWORD WINAPI SodSpFixedTickCount() { return kSodSpHeroSeed; }
inline bool InstallSodSpTickCount() {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return false;
    const uint32_t f = uint32_t(uintptr_t(&SodSpFixedTickCount));
    uint8_t* slot = reinterpret_cast<uint8_t*>(m) + 0x55008;
    DWORD old = 0;
    if (!VirtualProtect(slot, 4, PAGE_READWRITE, &old)) return false;
    std::memcpy(slot, &f, 4);
    VirtualProtect(slot, 4, old, &old);
    h3::mod::SodSpHeroSeed().fixed = true;
    h3::mod::SodSpHeroSeed().seed = kSodSpHeroSeed;
    return true;
}

// castSpell's HiHook 0x5a0140: SoD_SP's handler +0xb0c0 (six arguments).
inline bool InstallSodSpCastSpellLink() { return InstallSodSpHiHookLink(CastSpellLinkState(), 0x5a0140, 0xb0c0, true); }
// game::save's HiHook 0x4be0b0 (a chain with HD+'s and wzx_HW's links): SoD_SP's handler +0x1c670 (task A2: its event
// and the extended format decided before the save).
inline bool InstallSodSpSaveLink() { return InstallSodSpHiHookLink(SaveLinkState(), 0x4be0b0, 0x1c670, false); }
// combatOptionsWindowHandler's HiHook 0x46f300 (a chain with HD_SOD's link): SoD_SP's handler +0x1de0 (the ten marks).
inline bool InstallSodSpOptionsHandlerLink() {
    return InstallSodSpHiHookLink(OptionsHandlerLinkState(), 0x46f300, 0x1de0, false, {0x53, 0x56, 0x57, 0x8b, 0xf1});
}
// SoD_SP's HeroFusion prison message (Lang `prison_fusion`, its std::string at +0x67468: the text or a pointer at +0,
// the size at +0x10, the capacity at +0x14), handed to ours (mod::PrisonFusionText). False without SoD_SP.
inline bool TakeSodSpPrisonFusionText() {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return false;
    const uint8_t* s = reinterpret_cast<const uint8_t*>(m) + 0x67468;
    uint32_t size = 0, capacity = 0;
    std::memcpy(&size, s + 0x10, 4);
    std::memcpy(&capacity, s + 0x14, 4);
    if (size > capacity || size > 4096) return false;
    const char* text = reinterpret_cast<const char*>(s);
    if (capacity >= 16) std::memcpy(&text, s, 4);
    if (!text) return false;
    h3::mod::PrisonFusionText().assign(text, size);
    return true;
}
// armyGroup::splitArmy's HiHook 0x449b60 (a chain with HD+'s link): SoD_SP's HeroFusion handler +0x1ba00 (block A6).
inline bool InstallSodSpSplitLink() { return InstallSodSpHiHookLink(SplitLinkState(), 0x449b60, 0x1ba00, false); }

// addArmy's call of heroWindowManager::fizzleForward 0x603380 at 0x479bed: SoD_SP's HiHook handler +0xc1d0 (stdcall
// (hook, this, the five arguments)) with the image's own function as its original (the hook's vtable +0x2c).
inline uint32_t g_fizzleHandler = 0;
inline uint32_t __stdcall FizzleOriginal(void*) { return 0x603380; }
inline const void* g_fizzleVtable[12] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                         nullptr, nullptr, nullptr, nullptr, nullptr, &FizzleOriginal};
inline const void* const* g_fizzleHook = g_fizzleVtable;
__declspec(naked) inline void FizzleLink() {
    __asm {
        pop eax
        push ecx
        push offset g_fizzleHook
        push eax
        jmp dword ptr [g_fizzleHandler]
    }
}
inline bool InstallSodSpFizzleLink() {
    constexpr uint32_t kSite = 0x479bed;
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m || *reinterpret_cast<const uint8_t*>(uintptr_t(kSite)) != 0xe8) return false;
    g_fizzleHandler = uint32_t(uintptr_t(m)) + 0xc1d0;
    std::vector<uint8_t> call(5, 0xe8);
    const uint32_t to = uint32_t(uintptr_t(&FizzleLink)) - (kSite + 5);
    std::memcpy(call.data() + 1, &to, 4);
    WriteCode(kSite, call.data());
    return true;
}

// FindMe's state on both sides with its picture (the pack's FMEvent.pcx): the image's a Bitmap816 of ours at SoD_SP's
// pointer, which its start-up hook 0x4eea81 fills in the game; ours by h3::ui... AdvMapWorld::eventPicture.
inline h3::res::Pcx8& EventPicture() {
    static h3::res::Pcx8 p;
    return p;
}
inline bool ShowHiddenEvents(int state) {
    constexpr uint32_t kFindMe = 0x65980, kPicture = 0x6577c;
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return false;
    char path[MAX_PATH] = {};
    GetModuleFileNameA(m, path, MAX_PATH);
    std::string lodPath = path;
    lodPath.replace(lodPath.size() - 3, 3, "lod");
    h3::res::LodArchive lod;
    std::vector<uint8_t> bytes;
    h3::res::Pcx8& p = EventPicture();
    if (!lod.Open(lodPath) || !lod.Read(lod.FindIndex("FMEvent.pcx"), bytes) ||
        !h3::res::ParsePcx8(bytes.data(), bytes.size(), "FMEvent.pcx", h3::res::PixelFormat::Rgb565(), p))
        return false;
    static std::vector<uint8_t> raw(0x56c, 0);
    const void* pixels = p.pixels.data();
    std::memcpy(&raw[0x24], &p.width, 4), std::memcpy(&raw[0x28], &p.height, 4), std::memcpy(&raw[0x2c], &p.scanline, 4);
    std::memcpy(&raw[0x30], &pixels, 4);
    std::memcpy(&raw[0x50], p.pal16.Colors<uint16_t>(), 512);
    *reinterpret_cast<uint8_t**>(reinterpret_cast<uint8_t*>(m) + kPicture) = raw.data();
    *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(m) + kFindMe) = state;
    h3::mod::SodSpSessionState().findMe = state;
    return true;
}

constexpr uint32_t kRemoteOn = 0x69959c;    // g_remoteOn (ENG HD)
constexpr uint32_t kNetProtocol = 0x698a40; // g_mpNetProtocol: 3 hot seat
// game::isMultiplayer 0x4ce950 of the image: g_remoteOn or the hot seat protocol.
inline bool ImageIsMultiplayer() {
    return *reinterpret_cast<const uint32_t*>(uintptr_t(kRemoteOn)) != 0 ||
           *reinterpret_cast<const uint32_t*>(uintptr_t(kNetProtocol)) == 3;
}

// For a test that answers game::isMultiplayer itself (a trap on the image's side, mod::Multiplayer() on ours): in an
// option run ours would ask the image's globals instead (hd_main.cpp sets the probe).
struct OwnMode {
    h3::mod::MultiplayerProbeFn probe = h3::mod::MultiplayerProbe();
    OwnMode() { h3::mod::MultiplayerProbe() = nullptr; }
    ~OwnMode() { h3::mod::MultiplayerProbe() = probe; }
    OwnMode(const OwnMode&) = delete;
    OwnMode& operator=(const OwnMode&) = delete;
};

// One state of the options under test (the others off) and the game mode.
struct SodSpState {
    bool disablePlague = false, disableDoubleGrowth = false, disableWeeklyGrowth = false;
    bool fixResourcesOverflow = false, hireable = false;
    bool hotSeat = false;  // game::isMultiplayer through the hot seat protocol (g_remoteOn stays 0)
    bool loaded = true;    // ours: SoD_SP's fixes without an option (off while the image runs as the original)

    std::string Describe() const {
        std::string s;
        auto add = [&](bool on, const char* name) {
            if (on) s += (s.empty() ? "" : " ") + std::string(name);
        };
        add(disablePlague, "DisablePlague");
        add(disableDoubleGrowth, "DisableDoubleGrowth");
        add(disableWeeklyGrowth, "DisableWeeklyGrowth");
        add(fixResourcesOverflow, "FixResourcesOverflow");
        add(hireable, "Hireable");
        add(hotSeat, "hot seat");
        return s.empty() ? "none" : s;
    }
};

// For the length of a test: SoD_SP's option bytes and the image's multiplayer globals are saved and restored, the
// mod's SoD_SP is loaded (its fixes without an option on, as in the image).
class SodSpRun {
public:
    // What a case starts from (BeginSodSpCase, called by a new map's run): the options of this run, not the process's.
    static void SetCaseStart(const uint8_t* options);
    SodSpRun() : base_(SodSpOption(0)) {
        if (!base_) return;
        for (int i = 0; i < kSodSpOptionCount; ++i) saved_[i] = base_[i];
        remote_ = *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn));
        protocol_ = *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol));
        Set({});
    }
    ~SodSpRun() {
        if (!base_) return;
        for (int i = 0; i < kSodSpOptionCount; ++i) base_[i] = saved_[i];
        SetCaseStart(saved_);
        *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn)) = remote_;
        *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol)) = protocol_;
        h3::mod::Current() = h3::mod::Options{};
        h3::mod::Multiplayer() = false;
    }
    SodSpRun(const SodSpRun&) = delete;
    SodSpRun& operator=(const SodSpRun&) = delete;
    bool Ok() const { return base_ != nullptr; }

    // Both sides: every SoD_SP option byte 0 but those of the state and OriginalRNG (1: the game's own rand(), not
    // HD+'s); the image's g_remoteOn 0 and the protocol 3 for the hot seat (else 0).
    void Set(const SodSpState& s) {
        for (int i = 0; i < kSodSpOptionCount; ++i) base_[i] = 0;
        base_[kOriginalRng] = 1;
        base_[kDisablePlague] = s.disablePlague;
        base_[kDisableDoubleGrowth] = s.disableDoubleGrowth;
        base_[kDisableWeeklyGrowth] = s.disableWeeklyGrowth;
        base_[kFixResourcesOverflow] = s.fixResourcesOverflow;
        base_[kHireable] = s.hireable;
        *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn)) = 0;
        *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol)) = s.hotSeat ? 3 : 0;
        SetCaseStart(base_);
        SetOurs(s);
    }
    // Ours only (the image keeps what Set gave it).
    static void SetOurs(const SodSpState& s) {
        h3::mod::Options o;
        o.sodsp.loaded = s.loaded;
        o.sodsp.disablePlague = s.disablePlague;
        o.sodsp.disableDoubleGrowth = s.disableDoubleGrowth;
        o.sodsp.disableWeeklyGrowth = s.disableWeeklyGrowth;
        o.sodsp.fixResourcesOverflow = s.fixResourcesOverflow;
        o.sodsp.hireable = s.hireable;
        h3::mod::Current() = o;
        h3::mod::Multiplayer() = s.hotSeat;
    }

private:
    uint8_t* base_;
    uint8_t saved_[kSodSpOptionCount] = {};
    uint32_t remote_ = 0, protocol_ = 0;
};


// --- SoD_SP's per-game state outside the option bytes (task HD-S2) ---
// SoD_SP.dll's globals that a game changes and that outlive it (the map's option locks overwrite the option bytes for
// the session, the experience-guard markers, EventBug's hero, the save event's version and format, the quick spells,
// FindMe), its CRT rand state and HeroFusion's byte in the exe's object traits. Read and written through SoD_SP.dll's
// base (the DLL is relocated on the stand) at RVAs each checked by a byte signature of code that uses the global: a
// failed signature means another SoD_SP build, and the run is refused. The stand snapshots the state the run starts
// with (Start(), after LoadHd and the option run's bytes) and applies it before every test (hd_main.cpp), so a test
// starts with no locks or markers an earlier one left; a test that compares several games applies it per case
// (BeginSodSpCase) or keeps the session (the locks then persist, as SoD_SP keeps them).
struct SodSpGameState {
    // RVAs in SoD_SP 1.19.3.x (preferred base 0x10000000).
    static constexpr uint32_t kLocks = 0x666b0, kFeatures = 0x666d8, kMarkers = 0x66678, kEventBugHero = 0x6578c,
                              kSaveVersion = 0x66684, kExtended = 0x6666e, kQuickSpells = 0x65900, kFindMe = 0x65980,
                              kSrand = 0x4134b, kRelicFlag = 0x69a48;
    static constexpr uint32_t kTraits = 0x660428, kFusionTraitsByte = 0xd40;  // exe: object traits*, [212] +0x0
    static constexpr int kHeroFusion = 37;

    uint8_t options[kSodSpOptionCount] = {};
    h3::mod::SodSpSession session;
    bool fusionKnown = false;  // the exe's traits table was loaded when captured (fusionTraits read from it)
    uint32_t randState = 0;    // SoD_SP's CRT rand state (_holdrand, its per-thread data +0x18)

    static HMODULE Module() { return GetModuleHandleA("SoD_SP.dll"); }
    static uint8_t* At(uint32_t rva) {
        HMODULE m = Module();
        return m ? reinterpret_cast<uint8_t*>(m) + rva : nullptr;
    }
    // The signatures: code at an RVA (the opcode bytes, then the global's address as the relocated code holds it).
    struct Signature {
        const char* field;
        uint32_t code;
        std::vector<uint8_t> opcode;
        uint32_t data;      // RVA of the global (relocated) or, with absolute, the exe address
        bool absolute;
    };
    static const std::vector<Signature>& Signatures() {
        static const std::vector<Signature> sigs = {
            {"options", 0x3f9e, {0x0f, 0xb6, 0x0d}, kSodSpOptions + kFixTurretBug, false},  // turret stub: movzx ecx,[opt 3]
            {"locks", 0xdaa8, {0x0f, 0x11, 0x05}, kLocks, false},          // the reset 0x1000da40: movups [locks],xmm0
            {"features", 0xda81, {0x66, 0x0f, 0xd6, 0x05}, kFeatures, false},  // the reset: movq [features],xmm0
            {"extended", 0xdaf2, {0xc6, 0x05}, kExtended, false},          // the reset: mov byte [extended],0
            {"saveVersion", 0xdaf9, {0xc7, 0x05}, kSaveVersion, false},    // the reset: mov dword [version],0
            {"markers", 0xc398, {0xa1}, kMarkers, false},                  // experience guard 0x1000c360: mov eax,[m]
            {"eventBugHero", 0x105f7, {0xa3}, kEventBugHero, false},       // EventBug 0x1000a5c0..: mov [hero],eax
            {"quickSpells", 0x1b03d, {0xc7, 0x05}, kQuickSpells, false},   // the blob's decode: mov [slot 0],-1
            {"findMe", 0xdf70, {0xc7, 0x05}, kFindMe, false},              // mov [findMe],0
            {"fusionTraits", 0x1b362, {0xa1}, kTraits, true},              // NewfullMap::load hook: mov eax,[traits]
            {"relicFlag", 0x100cb, {0x80, 0x3d}, kRelicFlag, false},       // convertObject hook 0x100100b0: cmp [flag],0
        };
        return sigs;
    }
    // false (with the failing field in err): SoD_SP missing or another build.
    static bool Check(std::string* err = nullptr) {
        HMODULE m = Module();
        if (!m) {
            if (err) *err = "SoD_SP.dll not loaded";
            return false;
        }
        const uintptr_t base = reinterpret_cast<uintptr_t>(m);
        for (const Signature& s : Signatures()) {
            const uint8_t* code = reinterpret_cast<const uint8_t*>(base + s.code);
            uint32_t v = 0;
            std::memcpy(&v, code + s.opcode.size(), 4);
            const uint32_t want = s.absolute ? s.data : uint32_t(base + s.data);
            if (std::memcmp(code, s.opcode.data(), s.opcode.size()) != 0 || v != want) {
                if (err) *err = std::string("SoD_SP signature of ") + s.field + " failed (another SoD_SP build?)";
                return false;
            }
        }
        // srand: mov edi,edi; push ebp; mov ebp,esp; call _getptd; mov ecx,[ebp+8]; mov [eax+0x18],ecx; pop ebp; ret
        static const uint8_t kHead[] = {0x8b, 0xff, 0x55, 0x8b, 0xec, 0xe8};
        static const uint8_t kTail[] = {0x8b, 0x4d, 0x08, 0x89, 0x48, 0x18, 0x5d, 0xc3};
        const uint8_t* sr = reinterpret_cast<const uint8_t*>(base + kSrand);
        if (std::memcmp(sr, kHead, sizeof kHead) != 0 || std::memcmp(sr + 10, kTail, sizeof kTail) != 0) {
            if (err) *err = "SoD_SP signature of srand failed (another SoD_SP build?)";
            return false;
        }
        return true;
    }
    // SoD_SP's CRT per-thread data (its _getptd, called by its srand).
    static uint8_t* SodSpPtd() {
        const uint8_t* sr = At(kSrand);
        if (!sr) return nullptr;
        int32_t rel = 0;
        std::memcpy(&rel, sr + 6, 4);
        auto getptd = reinterpret_cast<uint8_t* (*)()>(uintptr_t(sr + 10 + rel));
        return getptd();
    }
    static void SodSpSrand(uint32_t seed) {
        if (uint8_t* sr = At(kSrand)) reinterpret_cast<void(__cdecl*)(uint32_t)>(sr)(seed);
    }
    // The exe's object traits table (null until a test loads it) and HeroFusion's byte in it.
    static uint8_t* FusionTraitsByte() {
        const uint32_t table = *reinterpret_cast<const uint32_t*>(uintptr_t(kTraits));
        if (!table) return nullptr;
        MEMORY_BASIC_INFORMATION mbi{};
        uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(table + kFusionTraitsByte));
        if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            return nullptr;
        return p;
    }

    static SodSpGameState Capture() {
        SodSpGameState g;
        if (!Module()) return g;
        std::memcpy(g.options, At(kSodSpOptions), kSodSpOptionCount);
        h3::mod::SodSpSession& s = g.session;
        std::memcpy(s.locks.data(), At(kLocks), s.locks.size());
        std::memcpy(s.features.data(), At(kFeatures), s.features.size());
        std::memcpy(&s.experienceMarkers, At(kMarkers), 4);
        std::memcpy(&s.eventBugHero, At(kEventBugHero), 4);
        std::memcpy(&s.saveVersion, At(kSaveVersion), 4);
        s.extended = *At(kExtended);
        std::memcpy(s.quickSpells.data(), At(kQuickSpells), sizeof(int32_t) * s.quickSpells.size());
        std::memcpy(&s.findMe, At(kFindMe), 4);
        s.relicFlag = *At(kRelicFlag);
        if (const uint8_t* f = FusionTraitsByte()) {
            g.fusionKnown = true;
            s.fusionTraits = *f;
        } else {
            s.fusionTraits = g.options[kHeroFusion] != 0;
        }
        if (const uint8_t* ptd = SodSpPtd()) std::memcpy(&g.randState, ptd + 0x18, 4);
        return g;
    }
    // The image's SoD_SP gets this state; HeroFusion's traits byte only with writeFusion (a run with HeroFusion on:
    // SoD_SP writes it when a game loads, and many tests start without loading one) and a loaded traits table.
    void Apply(bool writeFusion = false) const {
        if (!Module()) return;
        std::memcpy(At(kSodSpOptions), options, kSodSpOptionCount);
        const h3::mod::SodSpSession& s = session;
        std::memcpy(At(kLocks), s.locks.data(), s.locks.size());
        std::memcpy(At(kFeatures), s.features.data(), s.features.size());
        std::memcpy(At(kMarkers), &s.experienceMarkers, 4);
        std::memcpy(At(kEventBugHero), &s.eventBugHero, 4);
        std::memcpy(At(kSaveVersion), &s.saveVersion, 4);
        *At(kExtended) = s.extended;
        std::memcpy(At(kQuickSpells), s.quickSpells.data(), sizeof(int32_t) * s.quickSpells.size());
        std::memcpy(At(kFindMe), &s.findMe, 4);
        *At(kRelicFlag) = s.relicFlag;
        if (writeFusion)
            if (uint8_t* f = FusionTraitsByte()) *f = s.fusionTraits;
        SodSpSrand(randState);
    }
    // Ours gets the same: the session state, SoD_SP's rand and (with `options`) the ported options' fields of
    // mod::Current() from the option bytes.
    void SetOurs(bool withOptions) const {
        h3::mod::SodSpSessionState() = session;
        h3::mod::SodSpRandState() = randState;
        if (!withOptions) return;
        for (const SodSpOptionInfo& o : PortedSodSpOptions())
            if (o.index >= 0 && o.index < kSodSpOptionCount) h3::mod::Current().sodsp.*o.field = options[o.index] != 0;
    }
    // Field by field: empty when equal, else the first difference.
    std::string Diff(const SodSpGameState& o, bool withRand = true) const {
        for (int i = 0; i < kSodSpOptionCount; ++i)
            if (options[i] != o.options[i]) return "option " + std::to_string(i);
        const h3::mod::SodSpSession &a = session, &b = o.session;
        if (a.locks != b.locks) return "locks";
        if (a.features != b.features) return "features";
        if (a.experienceMarkers != b.experienceMarkers) return "experience markers";
        if (a.eventBugHero != b.eventBugHero) return "EventBug's hero";
        if (a.saveVersion != b.saveVersion) return "save version";
        if (a.extended != b.extended) return "extended";
        if (a.quickSpells != b.quickSpells) return "quick spells";
        if (a.findMe != b.findMe) return "FindMe";
        if (a.relicFlag != b.relicFlag) return "the relic flag";
        if (fusionKnown && o.fusionKnown && a.fusionTraits != b.fusionTraits) return "HeroFusion's traits byte";
        if (withRand && randState != o.randState) return "rand state";
        return {};
    }
    // Ours as a state (the option bytes: the ported options' fields of mod::Current(), the rest as `like`'s).
    static SodSpGameState Ours(const SodSpGameState& like) {
        SodSpGameState g = like;
        for (const SodSpOptionInfo& o : PortedSodSpOptions())
            if (o.index >= 0 && o.index < kSodSpOptionCount) g.options[o.index] = h3::mod::Current().sodsp.*o.field;
        g.session = h3::mod::SodSpSessionState();
        g.randState = h3::mod::SodSpRandState();
        return g;
    }

    // The run's start state (hd_main.cpp captures it once the option run has set the bytes) and whether the run
    // writes HeroFusion's byte.
    static SodSpGameState& Start() {
        static SodSpGameState start;
        return start;
    }
    static bool& WriteFusion() {
        static bool on = false;
        return on;
    }
};
// What HeroFusion's byte held before the run's first write (restored after each test: RestoreFusionTraits).
inline std::pair<uint8_t*, uint8_t>& SavedFusionTraits() {
    static std::pair<uint8_t*, uint8_t> saved{nullptr, 0};
    return saved;
}
// A new case: the start state on both sides (the image's SoD_SP, ours), unless the case keeps the session (then the
// locks, markers and the rest stay as the previous game left them, as in one game session).
inline void SodSpRun::SetCaseStart(const uint8_t* options) {
    std::memcpy(SodSpGameState::Start().options, options, kSodSpOptionCount);
}
inline void BeginSodSpCase(bool keepSession = false) {
    if (keepSession || !SodSpGameState::Module()) return;
    const SodSpGameState& start = SodSpGameState::Start();
    if (SodSpGameState::WriteFusion())
        if (uint8_t* f = SodSpGameState::FusionTraitsByte())
            if (SavedFusionTraits().first != f) SavedFusionTraits() = {f, *f};
    start.Apply(SodSpGameState::WriteFusion());
    start.SetOurs(h3::mod::Current().sodsp.loaded);
}
// HD.Misc.Misc's fallback keeps its first default.def in a static (HD_SOD.dll 0x01116af8) and only counts it up: once
// the last user released it the pointer dangles and the next missing DEF is freed memory (a bug of HD's, in a game after
// a map with a missing DEF was closed). A case that starts from released DEFs forgets it, so HD asks for it again.
inline void ForgetDefaultDef() {
    constexpr uint32_t kDefaultDefStatic = 0x116af8;
    if (uint8_t* sod = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")))
        *reinterpret_cast<uint32_t*>(sod + kDefaultDefStatic) = 0;
}
inline void RestoreFusionTraits() {
    auto& [p, v] = SavedFusionTraits();
    if (p && SodSpGameState::FusionTraitsByte() == p) *p = v;
    p = nullptr;
}

// game::save's rand seed sync: both SoD_SP rands at `seed` before the image's game::save (save_stand's ImageSave) and
// at our game::save's start (mod::SodSpBeginSave), so the SoD_SP event's base64 noise matches byte for byte.
inline void SetSodSpSaveSeed(uint32_t seed) {
    h3::mod::SodSpSaveSeed() = {true, seed};
}
inline void SyncSodSpSaveRand() {
    if (h3::mod::SodSpSaveSeed().set) SodSpGameState::SodSpSrand(h3::mod::SodSpSaveSeed().seed);
}

// --- HD's lobby record for HD.Fix.RMG.StartingHeroInPrison (task HD-S3) ---
// HD_SOD.dll's static int32[8] (+0x116ac4): the lobby's starting hero per seat, written only by the lobby's LoHook
// 0x586634 (handler +0x34870), read by generateToFile's LoHook 0x54c4db (+0x348c0) into the exclusion (+0x1167e8).
// The generator tests call generateToFile directly, so the lobby never runs and the record is whatever an earlier test
// left (zeros at start-up: hero 0 excluded). LobbyHeroes sets the case's record on both sides and restores the image's
// and ours at the end.
constexpr uint32_t kHdLobbyHeroes = 0x116ac4, kHdPrisonExcluded = 0x1167e8;
constexpr uint32_t kHdLobbyHandler = 0x34870, kHdExclusionHandler = 0x348c0, kHdPrisonHeroHandler = 0x34790;
// The record in HD_SOD.dll, null (err set) without HD_SOD or when the exclusion handler does not read it there
// (cmp dword [ecx*4 + record], -1 at +0x348f3: another HD build).
inline int32_t* HdLobbyRecord(std::string* err = nullptr) {
    HMODULE m = GetModuleHandleA("HD_SOD.dll");
    if (!m) {
        if (err) *err = "HD_SOD.dll not loaded";
        return nullptr;
    }
    const uintptr_t base = reinterpret_cast<uintptr_t>(m);
    const uint8_t* code = reinterpret_cast<const uint8_t*>(base + 0x348f3);
    static const uint8_t kOp[] = {0x83, 0x3c, 0x8d};
    uint32_t v = 0;
    std::memcpy(&v, code + 3, 4);
    if (std::memcmp(code, kOp, 3) != 0 || v != uint32_t(base + kHdLobbyHeroes) || code[7] != 0xff) {
        if (err) *err = "HD_SOD's exclusion handler signature failed (another HD build?)";
        return nullptr;
    }
    return reinterpret_cast<int32_t*>(base + kHdLobbyHeroes);
}
using LobbyRecord = std::array<int32_t, h3::mod::kRmgLobbySeats>;
class LobbyHeroes {
public:
    LobbyHeroes() : image_(HdLobbyRecord()), oursSaved_(h3::mod::RmgLobbyHeroes()) {
        if (image_) std::memcpy(imageSaved_.data(), image_, sizeof imageSaved_);
    }
    ~LobbyHeroes() {
        if (image_) std::memcpy(image_, imageSaved_.data(), sizeof imageSaved_);
        h3::mod::RmgLobbyHeroes() = oursSaved_;
    }
    LobbyHeroes(const LobbyHeroes&) = delete;
    LobbyHeroes& operator=(const LobbyHeroes&) = delete;
    bool Ok() const { return image_ != nullptr; }
    void Set(const LobbyRecord& r) {
        if (image_) std::memcpy(image_, r.data(), sizeof r);
        h3::mod::RmgLobbyHeroes() = r;
    }
    LobbyRecord Image() const {
        LobbyRecord r{};
        if (image_) std::memcpy(r.data(), image_, sizeof r);
        return r;
    }
    // A case's record from its seed: a third all -1 (no exclusion), a third the start-up zeros (hero 0 excluded), a
    // third 1..8 seats with a random hero 0..155 (the rest -1). Never another value (outside 0..155 but -1 the
    // image writes outside HD's array).
    static LobbyRecord ForCase(uint32_t seed) {
        std::mt19937 r(seed * 2654435761u + 0x5eed);
        LobbyRecord rec;
        switch (r() % 3) {
        case 0: rec.fill(-1); break;
        case 1: rec.fill(0); break;
        default: {
            rec.fill(-1);
            const int seats = 1 + int(r() % 8);
            for (int k = 0; k < seats; ++k) rec[size_t(r() % 8)] = int32_t(r() % 156);
        }
        }
        return rec;
    }

private:
    int32_t* image_;
    LobbyRecord imageSaved_{};
    LobbyRecord oursSaved_;
};

// Block B0 part 2: an HD variable (HdCommon's store, as HD_SOD's code reads it: thiscall HD_SOD+0x4b30(the store at
// HD_SOD+0x1167c4, name) -> int*); nullptr without HD_SOD.dll.
inline int32_t* HdVariable(const char* name) {
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    if (!m) return nullptr;
    void* store = *reinterpret_cast<void**>(m + 0x1167c4);
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + 0x4b30)(store, name);
}
// The option whose injections stay in both states (HD reads its variable at run time).
constexpr const char* kSkipMapMsgs = "HD.UI.AdvMgr.SkipMapMsgs";

}  // namespace hdopt
