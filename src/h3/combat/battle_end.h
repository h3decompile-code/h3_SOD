#pragma once
// The end of a hidden (quick combat) battle: who won, the casualties back into the army groups, the experience, the
// necromancy, Eagle Eye's spells, the dead hero's artifacts and the heroes' battle-long bonuses. Reference is the
// original English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by
// the asm and Diff_CombatVictory:
//  - combatManager::checkWin GOG 0x4762f0 (ENG 0x475c20, RUS 0x476280; the battle-over branch), doVictory 0x477470
//    (0x476da0, 0x477400), updateArmyGroup 0x4641f0 (0x463dd0, 0x464380), calculateGainedExperience 0x46a350
//    (0x469f30, 0x46a4e0), raiseSkeletons 0x469f20 (0x469b00, 0x46a0b0), learnSpellFromEagleEye 0x469fe0 (0x469bc0,
//    0x46a170), lootDeadHero 0x46a070 (0x469c50, 0x46a200);
//  - hero::getNecromancyFactor 0x4e3cd0 (0x4e3f40, 0x4e3c20), getNecromancyCreature 0x4e3c60 (0x4e3ed0, 0x4e3bb0),
//    getExperienceBonusFactor 0x4e4840 (0x4e4ab0, 0x4e4790), removeArtifact(id) 0x4e2dd0 (0x4e3040, 0x4e2d40),
//    applyBattleWinTemps 0x4da510 (0x4da780, 0x4da490) (applyBattleLossTemps jumps to it), armyGroup::add 0x44ace0
//    (0x44a9b0, 0x44b240).
// UI-only parts not ported: the results window (TCombatResultsWindow), the Eagle Eye and loot dialogs, the cursor, the
// sound (freeArmies stops the samples) and the screen darkening.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap_tail.h"

namespace h3::combat {

// The texts the victory pages read: genrltxt.txt's lines and the spells' names (empty when not set).
struct VictoryPageTexts {
    std::function<std::string(int32_t line)> general;
    std::function<std::string(int32_t spell)> spellName;
};

// One page doVictory shows after the results window: extendedDialog(text, rewards, -1, -1, timeout) with its rewards
// (resource row, qualifier), after launchSample of "pickup%02d.82M" (the number from sRandom(1, 7)).
struct VictoryPage {
    std::string text;
    std::vector<std::pair<int32_t, int32_t>> rewards;
    // The sample's number; 0 when the host draws it just before it shows the page (BattleEndInputs::windowHost:
    // PickupSampleRoll), so that each roll comes after the page before it, as in the original (R-1).
    int32_t pickupSample = 0;
};

// The pickup sample's roll of a page, sRandom(1, 7) (showEagleEye / showLootedArtifacts, before each page).
int32_t PickupSampleRoll(Random& rng);

// combatManager::showEagleEye GOG 0x476fe0 (winningGroup, dialogTimeout): the spells Eagle Eye taught, eight per page
// (spell row 9): "<hero> learns <spell>" (general 222) and the rest joined by ", " with " and " (general 142) before
// the page's last, then ".". The winner without a hero shows nothing. The hero's name is read as "%s" reads it (past
// its 13 bytes into the record when it has no NUL); nullopt: no NUL in the rest of the hero record.
std::optional<std::vector<VictoryPage>> EagleEyePages(const std::set<int32_t>& spells, const game::HeroState* winner,
                                                      const VictoryPageTexts& texts, Random& rng, bool drawRolls = true);
// combatManager::showLootedArtifacts GOG 0x4772b0 (lootedArtifacts, dialogTimeout): the artifacts taken from the dead
// hero, eight per page (artifact row 8, qualifier extra << 16 | id), each page with general 31.
std::vector<VictoryPage> LootedArtifactPages(const std::vector<game::HeroArtifact>& looted, const VictoryPageTexts& texts,
                                             Random& rng, bool drawRolls = true);

struct BattleEndInputs {
    std::array<game::HeroState*, kSides> heroes{};  // the two heroes as mutable records
    game::HeroLevelWorld* level = nullptr;     // giveExperience's level-ups (checkLevel; inSetup 0 in a battle)
    const game::HeroWorld* heroWorld = nullptr;  // giveArtifact
    // lootDeadHero's hero::giveArtifact(art, 1, 0) owner branches for a winner of owner 0..7 (the combination bits,
    // a completed combination's assembly with its question to the local player). Null: refused where they run.
    map::OwnedArtifactContext* owned = nullptr;
    const LuckMoraleWorld* world = nullptr;      // getNecromancyFactor: the owner's towns
    bool retreated = false, surrendered = false;  // g_combatRetreated / g_combatSurrendered (read and set)
    // The host shows the results window (a visible battle): DoVictory leaves the local human winner's experience and
    // the pages' pickup rolls to VictoryAfterWindow, which the host calls after the window as doVictory does.
    bool windowHost = false;
    const VictoryPageTexts* pageTexts = nullptr;  // the pages' texts (empty strings without)
    // doVictory's g_dialogDeadline (L2A-G2-2): g_thisNetGotAdventureControl GOG 0x697788 (g_remoteOn and g_goSolo are
    // the battle's b.options.network / goSolo) and GameTime::get GOG 0x4f82e0 (read only where the original reads it;
    // empty: 0).
    bool adventureControl = true;
    std::function<uint32_t()> time;
};

struct BattleResult {
    int32_t winner = -1;  // +0x13d48: the side that won, -1 none
    int32_t experience = 0;
    std::vector<game::HeroArtifact> looted;
    bool resultsWindow = false;  // the local human won: TCombatResultsWindow, then its hero's experience
    // The results window doVictory opens (h3/ui/combat/combat_results.h): for the local human winner (its side, the
    // experience), else unless playing solo for the loser (1 - winner: 2 when nobody won; experience 0). -1: none.
    int32_t windowSide = -1;
    int32_t windowExperience = 0;
    int32_t dialogPages = 0;     // the pages of Eagle Eye's spells and of the looted artifacts shown after it
    std::vector<VictoryPage> pages;  // those pages: Eagle Eye's, then the looted artifacts'
    // g_dialogDeadline while the results window runs (its handler accepts once it has passed; 0: none): GameTime::get
    // + 15000 in a network game on a machine without the adventure control, GameTime::get + 2000 with g_goSolo. The
    // pages' extendedDialog timeout: 15000 in the network case, else 0. doVictory clears g_dialogDeadline at its end.
    uint32_t dialogDeadline = 0;
    int32_t dialogTimeout = 0;
};

// hero::getNecromancyCreature GOG 0x4e3c60: skeletons; with the Cloak of the Undead King (130) walking dead, wights or liches by the
// Necromancy level.
int32_t NecromancyCreature(const game::HeroState& h, const CombatContext& c);
// hero::getNecromancyFactor GOG 0x4e3cd0 (applyLimit): the Necromancy table by level; with the skill, the specialty (x (level * 0.05
// + 1)), +0.05 / +0.1 / +0.15 for artifacts 54, 55, 56, and for each of the owner's Necropolis towns +0.1 (building 21)
// and +0.2 (the Grail, 26) built; without it the Cloak (130) gives +0.3; at most 1 with applyLimit. nullopt: a hero
// id outside the specialties, a town entry -1 (a null town read) or past the towns.
std::optional<float> NecromancyFactor(const game::HeroState& h, bool applyLimit, const CombatContext& c,
                                      const LuckMoraleWorld& w);
// hero::getExperienceBonusFactor GOG 0x4e4840: the Learning table (the specialty: x (level * 0.05 + 1)) + 1 (the x87 value).
std::optional<double> ExperienceBonusFactor(const game::HeroState& h, const CombatContext& c);
// hero::removeArtifact GOG 0x4e2dd0 (artifact): not a spell scroll; the first such backpack entry (up to the last used
// one) is removed, else the first body slot. Whether one was removed.
bool RemoveArtifactById(game::HeroState& h, int32_t artifact, const game::HeroTables& t);
// hero::applyBattleWinTemps GOG 0x4da510 (and applyBattleLossTemps GOG 0x4da710, a jump to it): the morale and luck
// bonuses (+0x11a, +0x11b) and the visited objects' battle-long flags (+0x105: 0x3e31fffc) cleared.
void ApplyBattleTemps(game::HeroState& h);
// combatManager::updateArmyGroup(side): the side's army group is emptied, then every stack with creatures that is not
// gone, summoned (when the side has a player), a clone or a siege weapon goes back to its slot (+0x5c, 0..6). false: no
// army group.
bool UpdateArmyGroup(Battle& b, int32_t side);

// combatManager::doVictory(winner): the loser's Grail is lost (both heroes' with no winner); the creatures resurrected
// for the battle (+0x54) are taken back (a side left without creatures keeps one in its last stack); the winner's
// necromancy (per dead stack min(hit points, the raised creature's) * killed * factor / the raised creature's hit
// points, at most the killed, at least 1 if anything died); the army groups updated; the defender's attack, defense,
// power and (in a town) mana restored; the winner's experience (calculateGainedExperience; given here unless the side
// is the local human: after the results window, without a level-up check), raiseSkeletons (the upgrade, two thirds rounded up, when the group is full), Eagle Eye's
// spells (a spellbook, level <= Wisdom + 2), the dead hero's artifacts (not after a retreat or surrender; not the
// Grail, the spellbook or the war machines), the battle-long bonuses of both heroes cleared. nullopt: not reproduced (a
// missing army group, a refused level-up or giveArtifact branch). Then, for the local human winner, the results
// window, the experience and a pickup sound (sRandom(1, 7)) per page of 8 spells Eagle Eye learned or artifacts
// looted.
// Not the original's: told when doVictory has settled the battle (armies, experience of a computer's hero, necromancy, Eagle Eye, the
// loot), before its window; null: nobody listens.
using VictoryObserver = void (*)(const Battle& b);
extern VictoryObserver g_victoryObserver;
std::optional<BattleResult> DoVictory(Battle& b, int32_t winner, BattleEndInputs& in, const CombatContext& c);
// combatManager::checkWin's battle-over branch: +0x132f8 = 1, the winner (isWinner of the current side, then of the
// other — both winning is no winner), the retreat and surrender globals, doVictory. nullopt as DoVictory.
std::optional<BattleResult> FinishBattle(Battle& b, BattleEndInputs& in, const CombatContext& c);
// doVictory after TCombatResultsWindow for the local human winner (BattleEndInputs::windowHost): the hero's
// experience without a level-up check, then the pickup sample of each page of Eagle Eye's spells and of the looted
// artifacts (sRandom(1, 7)). false: refused.
bool VictoryAfterWindow(Battle& b, BattleResult& result, BattleEndInputs& in);

}  // namespace h3::combat
