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
    } hd;
};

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

// game::isMultiplayer 0x4ce950 as the mod's handlers ask it: g_remoteOn, or the hot seat (g_mpNetProtocol 3). The
// game's mode, mirrored here by whoever runs the game (the play loop; the HD stand's tests).
inline bool& Multiplayer() {
    static bool multiplayer = false;
    return multiplayer;
}

// The SoD_SP option is in force: the pack is loaded and the option set.
inline bool SodSp(bool Options::SodSp::*option) {
    const Options::SodSp& s = Current().sodsp;
    return s.loaded && s.*option;
}
inline bool SodSpLoaded() { return Current().sodsp.loaded; }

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

// TSellArtifactWindow::windowHandler through SoD_SP's HiHook 0x5ee360 (handler 0x1000e3d0): in single player with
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
// hero: HeroFusion is not ported.
inline bool AngelWingsFlyNext() { return SodSp(&Options::SodSp::movementBugs) && !Multiplayer(); }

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
