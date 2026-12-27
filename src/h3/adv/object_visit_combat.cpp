// The battles of the visits (h3/adv/object_visit.h): advManager::doCombat 0x4ad470 (ENG 0x4ad160) for two computer
// sides — aiQuickCombat (h3/combat/auto_combat.h) with the turn-duration pause of the solo seat and the hero-defeat
// victory — and advManager::combatMonsterEvent 0x4ac580 (ENG 0x4ac270), the monsters of an object split into stacks.
// A battle with a human side goes to the host's combat screen (VisitWorld::humanCombat), else it is refused.
#include "h3/adv/env_sounds.h"
#include "h3/av/game_sound.h"
#include "h3/adv/object_visit_impl.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "h3/adv/ai_creatures.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/victory.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/net/net_combat.h"

namespace h3::adv::visit {

// advManager::heroLoses(hero, sound) with hero::deallocate's mobilizeCurrHero(0, 0, 1) and hideRoute(0, 0, 0) (a
// local human's or the debug AI's route) modelled.
int Visit::HeroLosesInPlay(int32_t id, int32_t sound) {
    HeroContextWorld& hc = *w.context;
    w.own->mobilize = [&hc]() {
        if (MobilizeCurrHero(hc, 0, false, true) != 0) return kNotReproduced;
        const int32_t p = hc.currentPlayer;
        const bool localHuman = p >= 0 && p < map::kPlayerCount && hc.game->players[size_t(p)].human && hc.isLocal[size_t(p)];
        if (localHuman || (hc.adv->debugLevel && hc.aiHeroMoveActive && *hc.aiHeroMoveActive)) hc.adv->routeShown = 0;
        return 0;
    };
    // heroLoses' fizzle reads g_completeDrawEnabled (the adventure context's).
    const bool completeDraw = w.own->completeDraw;
    w.own->completeDraw = hc.adv->completeDrawEnabled != 0 || humanQuickBattle;
    // Inlined here: LossConditionStruct::heroKilled GOG 0x5f2e10 (doCombat inlines heroLoses; HeroLoses calls
    // game::HeroKilled)
    // Inlined here: advManager::fizzleCenter GOG 0x4acbb0 (the inlined heroLoses'; HeroLoses: FizzleCenterSound and
    // fizzleDraw)
    // ui only: TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 - the inlined heroLoses' (-1, 1, 1): HeroLoses'
    // OwnershipContext::heroLost (the host's screen).
    const int r = HeroLoses(g, id, sound, *w.own);
    w.own->completeDraw = completeDraw;
    w.own->mobilize = nullptr;
    return r;
}


namespace {

// CTurnDurationPause::~CTurnDurationPause GOG 0x4ae9b0 (inlined at doCombat's returns): while the game goes solo and
// this machine is still the solo seat, that player is no longer local nor human.
// The timer's resume (CTurnDuration::resume GOG 0x557df0) is the host's VisitWorld::turnResume, called before this.
// The hero context and the level-ups keep their own copies of the local flags (HeroContextWorld::isLocal,
// HeroLevelWorld::localHuman): all change.
void EndTurnDurationPause(map::NewMapGame& g, game::EndGameState& st, HeroContextWorld& hc, game::HeroLevelWorld* level,
                          int32_t localPlayer) {
    if (!st.goSolo || localPlayer != st.soloPos) return;
    if (st.soloPos < 0 || st.soloPos >= 8) return;  // refused on the way in already
    g.players[size_t(st.soloPos)].human = 0;
    st.isLocal[size_t(st.soloPos)] = 0;
    hc.isLocal[size_t(st.soloPos)] = 0;
    if (level) level->localHuman[size_t(st.soloPos)] = 0;
}

// combatMonsterEvent's thresholds of the army's AI value over the monsters' (0x6776e0) and its stack orders by the
// first type's and the third type's numbers of stacks (0x63df94), from the exe.
constexpr double kThresholds[6] = {3.0, 2.0, 1.5, 1.0, 0.67, 0.5};
constexpr int8_t kReorder[7][7][7] = {
    {{0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0},
     {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}},
    {{1, 2, 3, 0, 4, 5, 6}, {1, 2, 0, 3, 6, 4, 5}, {1, 5, 2, 0, 3, 6, 4}, {1, 4, 2, 0, 5, 3, 6}, {3, 1, 4, 0, 5, 2, 6},
     {2, 3, 0, 4, 1, 5, 6}, {1, 2, 3, 0, 4, 5, 6}},
    {{2, 3, 0, 4, 1, 5, 6}, {2, 0, 3, 6, 4, 1, 5}, {2, 0, 5, 3, 6, 1, 4}, {4, 0, 2, 5, 3, 1, 6}, {3, 0, 4, 2, 5, 1, 6},
     {2, 3, 0, 4, 1, 5, 6}, {0, 0, 0, 0, 0, 0, 0}},
    {{3, 0, 4, 1, 5, 2, 6}, {0, 3, 1, 6, 4, 2, 5}, {0, 3, 5, 1, 6, 4, 2}, {0, 4, 1, 3, 5, 2, 6}, {3, 0, 4, 1, 5, 2, 6},
     {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}},
    {{0, 4, 1, 5, 2, 6, 3}, {0, 4, 1, 6, 2, 5, 3}, {0, 5, 1, 4, 2, 6, 3}, {0, 4, 1, 5, 2, 6, 3}, {0, 0, 0, 0, 0, 0, 0},
     {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}},
    {{0, 1, 5, 2, 6, 3, 4}, {0, 1, 5, 2, 6, 3, 4}, {0, 1, 5, 2, 6, 3, 4}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0},
     {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}},
    {{0, 1, 2, 6, 3, 4, 5}, {0, 1, 2, 6, 3, 4, 5}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0},
     {0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 0}},
};

}  // namespace

// getSpecialTerrain of the visit's cell (the object's special ground, under the heroes' objects).
std::optional<int32_t> Visit::CellSpecial() const {
    const map::MapBody& b = g.map.map.body;
    const int64_t ci = (int64_t(PointZ(point)) * b.size + PointY(point)) * b.size + PointX(point);
    if (ci < 0 || ci >= int64_t(b.cells.size())) return std::nullopt;
    std::vector<HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    return SpecialTerrain(b.cells[size_t(ci)], g.map.map.objects, under);
}

// The computer battles' world: the visit's constants with the game's fields (the victory and loss conditions, the
// teams, the human players, the local player, the difficulty).
std::optional<combat::AiCombatWorld> Visit::CombatWorld() const {
    if (!w.aiCombat) return std::nullopt;
    combat::AiCombatWorld cw = *w.aiCombat;
    const map::MapHeader& hd = g.map.header;
    cw.victoryType = int8_t(hd.U8(0x30));
    cw.victoryForComputer = int8_t(hd.U8(0x32));
    cw.victoryHeroId = hd.I32(0x64);
    cw.lossType = int8_t(hd.U8(0x7c));
    cw.lossHeroId = hd.I32(0x98);
    for (int p = 0; p < 8; ++p) {
        cw.teams[size_t(p)] = int8_t(hd.U8(0x0d + uint32_t(p)));
        cw.isHuman[size_t(p)] = g.players[size_t(p)].human;
    }
    cw.localPlayer = w.localPlayer;
    cw.difficulty = g.difficulty;
    return cw;
}

// advManager::doCombat(point, leftHero, leftArmy, rightPlayer, rightTown, rightHero, rightArmy, seed, finishHeroes,
// 0) for the visiting hero: the turn-duration pause (with g_goSolo the solo seat is a local human for the battle;
// after it only when it is the local player); a seed of −1 draws Range(1, 1000); demobilizeCurrHero(0, 1), reseed;
// two computer sides fight aiQuickCombat (on the object's cell's special terrain; a town's battle claims the town for
// the winner, townArmy: rightArmy is the town's army, which the claim clears), the hero-defeat victory is checked
// (checkEndGame) and the hero mobilized again. winner: 0 the hero won; else 1 (the quick combat) or the visible
// battle's m_winner (-1 none, 1 the right side, a remote message's other values).
int Visit::DoCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed,
                    int& winner, bool townArmy, bool alternateLayout) {
    if (rightHero >= 0 && size_t(rightHero) < g.heroes.size())
        rightPlayer = mod::DefendingPlayer(rightPlayer, true, g.heroes[size_t(rightHero)].owner);
    // not ported: advManager::updateRadar GOG 0x413790 — the minimap redraw (UI).
    // not ported (the host's): advManager::sendHeroTownData GOG 0x4aeb50 (VisitWorld::NetBattle::sendHeroTownData:
    // h3/net SendHeroTownData over the session); CWaitForRemoteBattleDlg::wait GOG 0x557090 and CLevelPickWaitDlg::
    // waitForLevels GOG 0x556ba0 (the dialogs, h3/ui net_dialogs); transmitRemoteData GOG 0x5545f0 (sendLevelUpdate).
    struct Observed {
        BattleSeen seen;
        const int& winner;
        ~Observed() {
            seen.over = true, seen.winner = winner;
            if (g_battleObserver) g_battleObserver(seen);
        }
    } observed{{hero, rightPlayer, rightHero, rightTown, &rightArmy}, winner};
    if (g_battleObserver) g_battleObserver(observed.seen);
    const int32_t leftPlayer = h.owner;
    // host: turnPause — CTurnDuration::pause GOG 0x557dd0 (CTurnDurationPause's constructor, L2B-A01).
    if (w.turnPause) w.turnPause();
    game::EndGameState& st = *w.victory->state;
    const int32_t solo = st.soloPos;
    if (st.goSolo) {  // CTurnDurationPause
        if (solo < 0 || solo >= 8) return Refuse("doCombat: the solo seat past the players");
        g.players[size_t(solo)].human = 1;
        st.isLocal[size_t(solo)] = 1;
        w.context->isLocal[size_t(solo)] = 1;  // the hero context's copy (isLocalHuman in heroLoses, mobilizeCurrHero)
        if (w.level) w.level->localHuman[size_t(solo)] = 1;  // and checkLevel's (a local human's level-up window)
    }
    const bool rightHuman = rightPlayer >= 0 && game::IsHuman(g, rightPlayer);
    const bool leftHuman = leftPlayer >= 0 && game::IsHuman(g, leftPlayer);
    bool seeded = false;
    seed = mod::SeedBattle(seed, PointX(point), PointY(point), PointZ(point), g.map.header.name, g.map.header.Size(),
                           g.rng, seeded);
    if (seeded && w.level) w.level->lastSeed = uint32_t(seed);
    if (seed == -1) seed = g.rng.Range(1, 1000);
    // covers: hero::deallocate GOG 0x4d9ec0 via HeroLosesInPlay -> HeroLoses -> DeallocateHero
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("doCombat: demobilizeCurrHero");
    w.context->adv->seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80
    const bool replay = st.goSolo && w.goSoloTest;
    if (!replay && (rightHuman || leftHuman) && w.humanCombat)
        return HumanCombat(rightPlayer, rightTown, rightHero, rightArmy, seed, winner, townArmy, alternateLayout);
    // host: humanCombat — combatManager::setupCombat GOG 0x4639f0 (src/app/combat.cpp, through HumanCombat)
    if (replay || ((rightHuman || leftHuman) && !w.humanQuickCombat)) return Refuse("doCombat: a battle with a human side");
    // An unowned visitor (owner -1) against a hero or a town (ADV-F40): aiQuickCombat does not index a player record
    // by the attacker's owner (type_AI_combat_data's constructor and simulateCombat read the heroes and armies only;
    // doAftermath's giveExperience takes checkLevel's simple arm, isLocalHuman(-1) is none; claimTown(town, -1)
    // makes the town neutral; checkForHeroDefeatWin records winner -1): the image goes on, and so does ours - the
    // parts that cannot model an owner refuse on their own.
    // aiQuickCombat(hero, rightHero, rightArmy, rightTown, getCell(point)).
    const std::optional<int32_t> special = CellSpecial();
    if (!special) return Refuse("doCombat: getSpecialTerrain");
    std::optional<combat::AiCombatWorld> world = CombatWorld();
    if (!world || !w.combat) return Refuse("doCombat: no combat world");
    combat::AiCombatWorld& cw = *world;
    combat::QuickCombatHooks hooks;
    hooks.heroLoses = [this](HeroState& x) { return HeroLosesInPlay(int32_t(&x - g.heroes.data()), 0) == 0; };
    // getNecromancyFactor in doAftermath's createSkeletons reads m_players[owner]'s town list as it is then: a town the
    // battle claims (claimTown, before createSkeletons) counts for its winner (a Necropolis' Necromancy Amplifier and
    // Grail). The world's copy of the lists (taken before the battle) follows the claim.
    std::optional<combat::LuckMoraleWorld> liveTowns;
    if (cw.towns) {
        liveTowns = *cw.towns;
        cw.towns = &*liveTowns;
    }
    hooks.claimTown = [this, &liveTowns](int32_t number, int32_t owner) {
        if (ClaimTown(g, number, owner, false, true, *w.own) != 0) return false;
        if (liveTowns)
            for (size_t p = 0; p < size_t(map::kPlayerCount); ++p) {
                liveTowns->players[p].townsCount = g.playerTowns[p].count;
                for (size_t k = 0; k < size_t(map::kPlayerTownCapacity); ++k)
                    liveTowns->players[p].towns[k] = g.playerTowns[p].towns[k];
            }
        return true;
    };
    combat::AiTown town;  // the defending town's fortifications, owner and number
    if (rightTown >= 0) {
        if (size_t(rightTown) >= g.towns.size()) return Refuse("doCombat: a town past the towns");
        const game::TownState& t = g.towns[size_t(rightTown)];
        town.built = t.built;
        town.owner = t.owner;
        town.number = t.number;
        hooks.townArmy = townArmy;
    }
    HeroState* defender = rightHero >= 0 ? &g.heroes[size_t(rightHero)] : nullptr;
    humanQuickBattle = rightHuman || leftHuman;
    const std::optional<bool> won = combat::AiQuickCombat(h, defender, rightArmy, rightTown >= 0 ? &town : nullptr,
                                                          *special, cw, *w.level, *w.combat, g.rng, &hooks);
    humanQuickBattle = false;
    if (!won) return Refuse("aiQuickCombat");
    ++w.battles;
    winner = *won ? 0 : 1;
    if ((rightHuman || leftHuman) && w.humanQuickCombat) w.humanQuickCombat(hero, *won);
    const int32_t winningPlayer = *won ? leftPlayer : rightPlayer;
    const int32_t loser = *won ? rightHero : hero;
    const int victory = game::CheckForHeroDefeatWin(g, winningPlayer, loser, *w.victory);
    if (victory == kNotReproduced) return Refuse("checkForHeroDefeatWin");
    if (victory && game::CheckEndGame(g, 0, *w.victory) != 0) return Refuse("checkEndGame");
    if (MobilizeCurrHero(*w.context, 0, false, true) != 0) return Refuse("doCombat: mobilizeCurrHero");
    // host: turnResume — CTurnDuration::resume GOG 0x557df0 (CTurnDurationPause's destructor, inlined at the return).
    if (w.turnResume) w.turnResume();
    EndTurnDurationPause(g, st, *w.context, w.level, w.localPlayer);
    return 0;
}

// advManager::doCombat's visible branch (a human side; a network game's arms through VisitWorld::netBattle): the battle on the
// combat screen (the host's humanCombat: setupCombat, the computer's aiArrangeArmyForCombat, callManager), both heroes'
// checkLevel, the defeated heroes' and monsters' quests (notifyHeroDefeated, notifyMonsterDefeated), the
// hero-defeat victory, the necromancy message for the local human winner (its pickup sample on sRandom(1, 7)) with
// checkForTotalCreatures, the losers' heroLoses (finishHeroes), mobilizeCurrHero and checkEndGame.
int Visit::HumanCombat(int32_t rightPlayer, int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy,
                       int32_t seed, int& winner, bool townArmy, bool alternateLayout) {
    const int32_t leftPlayer = h.owner;
    // host: combatPointer - mouseManager::setPointer GOG 0x50cca0 (2, DEFAULT_SET), showPointer GOG 0x50d5b0 (1)
    if (w.combatPointer) w.combatPointer();
    // g_completeDrawEnabled is 1 for the battle and what follows it (the levels, the quests, heroLoses and its
    // setHeroContext) and is put back before the last mobilizeCurrHero (saveShowIt).
    AdvContext& a = *w.context->adv;
    const int32_t saveShowIt = a.completeDrawEnabled;
    // g_remoteOn is w.netBattle here (set exactly in a network game).
    // Before setupCombat: a human defender who is not this machine's is the network battle (sendHeroTownData, the
    // remote side's result); a local human defender of a computer's (or another machine's) attack gets
    // game::waitForPlayer's "under attack" message (genrltxt 48 with the target: 49 a town, 50 a hero, 430 a
    // garrison), after g_completeDrawEnabled = 1 and turnOffAIMusic.
    VisitWorld::HumanBattle in;
    in.leftHero = hero;
    in.rightPlayer = rightPlayer;
    in.rightTown = rightTown;
    in.rightHero = rightHero;
    in.rightArmy = &rightArmy;
    in.rightPlace = std::exchange(rightPlace, {});
    in.point = point;
    in.seed = seed;
    in.townArmy = townArmy;
    in.alternateLayout = alternateLayout;
    in.level = w.level;
    in.artifacts = w.artifacts;
    std::optional<VisitWorld::HumanBattleResult> remote;  // a computer's battle fought at the defender's machine
    if (leftPlayer >= 0 && rightPlayer >= 0 && game::IsHuman(g, rightPlayer)) {
        if (!game::IsLocalHuman(g, rightPlayer, *w.victory)) {
            // The defender plays at another machine: the battle's data goes there (sendHeroTownData); a human
            // attacker fights on both machines' combat screens, a computer's battle is fought there alone and its
            // result waited for (CWaitForRemoteBattleDlg, receiveHeroTownData).
            if (!w.netBattle || !w.netBattle->sendHeroTownData) return Refuse("doCombat: the network battle (no session)");
            if (w.netBattle->controlNetPos)
                *w.netBattle->controlNetPos = {game::LocalPlayerGamePos(g, *w.victory), rightPlayer};
            if (!w.netBattle->sendHeroTownData(in)) return Refuse("doCombat: sendHeroTownData");
            if (!game::IsHuman(g, leftPlayer)) {
                if (!w.netBattle->remoteBattle) return Refuse("doCombat: the remote battle's wait");
                remote = RemoteBattle(in, rightArmy);
                if (!remote) return kNotReproduced;
            }
        } else if (!game::IsLocalHuman(g, leftPlayer, *w.victory)) {
            a.completeDrawEnabled = 1;
            // host: SetPlaySounds — game::turnOffAIMusic GOG 0x4c6fd0 (m_playSounds 1: the defender's battle is heard;
            // left out, the computer's silent turn kept the whole battle silent)
            if (av::GameSoundSink* s = av::GameSound()) s->SetPlaySounds(1);
            const std::string target = General(rightTown >= 0 ? 49 : rightHero >= 0 ? 50 : 430);
            const std::string name = game::GetPlayerName(g, rightPlayer, *w.victory);
            char text[256];  // sprintf into a 256-byte buffer
            std::snprintf(text, sizeof text, General(48).c_str(), name.c_str(), target.c_str());
            // waitForPlayer's gate: nothing in a network game (g_remoteOn).
            if (w.blackoutPlayer && w.numHumanPlayers > 1 && !w.netBattle) {
                if (w.waitForPlayer)
                    w.waitForPlayer(text, rightPlayer);
                else if (!DialogArgs(text, {1, -1, -1, 10, rightPlayer, -1, 0, -1, 0, -1, 0}))
                    return Refuse("waitForPlayer: the message");
            }
        }
    }
    // (The remote battle's result jumps past g_completeDrawEnabled = 1 to combatFinished.)
    if (!remote) a.completeDrawEnabled = 1;
    // After setupCombat (which only keeps the armies' pointers) a computer side arranges its army:
    // aiArrangeArmyForCombat GOG 0x42db20 for the left hero against the right army; for the right hero (whose army
    // rightArmy copies) against the left hero's army when its Tactics is above the left hero's.
    const bool leftHuman = leftPlayer >= 0 && game::IsHuman(g, leftPlayer);
    const bool rightHuman = rightPlayer >= 0 && game::IsHuman(g, rightPlayer);
    if (!remote && (!leftHuman || (!rightHuman && rightHero >= 0))) {
        if (!w.townVisit || !w.townVisit->creatures) return Refuse("aiArrangeArmyForCombat: no creature world");
        const AiCreatureWorld& cw = *w.townVisit->creatures;
        if (rightHero >= 0 && size_t(rightHero) >= g.heroes.size()) return Refuse("doCombat: a hero past the heroes");
        game::HeroState* right = rightHero >= 0 ? &g.heroes[size_t(rightHero)] : nullptr;
        constexpr int kTactics = 19;  // eSecSkillBattleTactics
        if (!leftHuman && !AiArrangeArmyForCombat(h, right, rightArmy, cw))
            return Refuse("aiArrangeArmyForCombat");
        // hero::getSecondarySkill(Tactics) of both heroes.
        if (!rightHuman && right && right->secSkill[kTactics] > h.secSkill[kTactics]) {
            combat::AiArmy left;
            for (int k = 0; k < game::kArmySlotCount; ++k) {
                left.types[size_t(k)] = h.armyTypes[k];
                left.counts[size_t(k)] = h.armyCounts[k];
            }
            if (!AiArrangeArmyForCombat(*right, &h, left, cw)) return Refuse("aiArrangeArmyForCombat");
            for (int k = 0; k < game::kArmySlotCount; ++k) {
                rightArmy.types[size_t(k)] = right->armyTypes[k];
                rightArmy.counts[size_t(k)] = right->armyCounts[k];
            }
        }
    }
    // (The remote battle's result jumps to combatFinished: no setupCombat, no checkLevel.)
    // host: humanCombat — combatManager::setupCombat GOG 0x4639f0 and executive::callManager GOG 0x4b0c70 (the battle).
    const std::optional<VisitWorld::HumanBattleResult> r = remote ? remote : w.humanCombat(in);
    if (!r) return Refuse("doCombat: the combat screen");
    ++w.battles;
    // After callManager (not for the remote result, which jumps to combatFinished): the adventure pointer
    // host: combatAdventurePointer - mouseManager::setPointer GOG 0x50cca0 (0, ADVENTURE_SET) and showPointer(1)
    if (!remote && w.combatAdventurePointer) w.combatAdventurePointer();
    if (!remote) {
        // A refused checkLevel (e.g. a level-up's choice valuing an army creature past the table, which the original
        // reads wildly) stops the visit: the original goes on with the rest of the level-ups.
        if (!game::CheckLevel(h, *w.level)) return Refuse("checkLevel");
        if (rightHero >= 0) {
            game::HeroState& right = g.heroes[size_t(rightHero)];
            if (w.netBattle && rightHuman && leftHuman && r->winner == 1) {
                // A network battle of two humans the right hero won: its player picks the level-ups.
                // host: sendLevelUpdate — transmitRemoteData GOG 0x5545f0 (&CHeroLevelUpdateMsg, g_netLocalGamePos, 0, 1).
                if (game::IsLocalHuman(g, right.owner, *w.victory)) {
                    if (!game::CheckLevel(right, *w.level)) return Refuse("checkLevel");
                    if (w.netBattle->sendLevelUpdate)
                        w.netBattle->sendLevelUpdate(net::HeroLevelUpdateMessage(right), w.localPlayer);
                } else if (!w.netBattle->waitForLevels || w.netBattle->waitForLevels(right.owner)) {
                    // host: waitForLevels - CLevelPickWaitDlg::CLevelPickWaitDlg GOG 0x556ab0 (the dialog on the stack)
                    if (!game::CheckLevel(right, *w.level)) return Refuse("checkLevel");
                }
            } else {
                if (!game::CheckLevel(right, *w.level)) return Refuse("checkLevel");
            }
        }
    }
    // doCombat returns combatManager->m_winner as it stands at the end (GOG 0x4ae8c3): the battle's -1..1, a remote
    // message's signed char (any value) or 0 without one - not a 0 / 1 (ADV-G12: combatMonsterEvent returns it, and
    // doNetCombat sends it back as the CCombatInitMsg's winner).
    winner = r->winner;
    if (r->winner != 0) NotifyHeroDefeated(g, hero, rightPlayer);
    if (r->winner != 1) {
        if (rightHero >= 0) NotifyHeroDefeated(g, rightHero, leftPlayer);
        else NotifyMonsterDefeated(g, point, leftPlayer);
    }
    if (r->winner == -1) {
        const int a = game::CheckForHeroDefeatWin(g, leftPlayer, rightHero, *w.victory);
        const int b = a ? 0 : game::CheckForHeroDefeatWin(g, rightPlayer, hero, *w.victory);
        if (a == kNotReproduced || b == kNotReproduced) return Refuse("checkForHeroDefeatWin");
        if ((a || b) && game::CheckEndGame(g, 0, *w.victory) != 0) return Refuse("checkEndGame");
    } else if (r->winner != 0 && r->winner != 1) {
        // A winner past -1..1 (only a remote battle's message carries one: m_winner is its signed char): winningPlayer
        // and loser are never assigned; the compiler keeps both in finishHeroes' argument slot (GOG 0x4ae4f5: mov eax /
        // ecx, [ebp+28h]), so the call is checkForHeroDefeatWin(finishHeroes, (hero*)finishHeroes). With finishHeroes 0
        // (doNetCombat) the null loser returns false; with 1 a "defeat a hero" condition reads hero 1's id (the
        // original faults), any other condition returns false before the loser is read.
        if (finishHeroes) {
            const std::optional<bool> reads = game::HeroDefeatReadsLoser(g, *w.victory);
            if (!reads) return Refuse("checkForHeroDefeatWin: the local player past the players");
            if (*reads) return Refuse("checkForHeroDefeatWin: a winner past -1..1 reads (hero*)1 (the original faults)");
        }
    } else {
        const int32_t winningPlayer = r->winner == 0 ? leftPlayer : rightPlayer;
        const int32_t loser = r->winner == 0 ? rightHero : hero;
        if (game::CheckForHeroDefeatWin(g, winningPlayer, loser, *w.victory) == kNotReproduced)
            return Refuse("checkForHeroDefeatWin");
    }
    if (r->raisedCount > 0 && r->winner == 0 && leftPlayer >= 0 && game::IsLocalHuman(g, leftPlayer, *w.victory)) {
        constexpr int32_t kFirst = 1, kLast = 7;  // pickup01..07 (sRandom)
        const int32_t sample = av::LoadPlaySample(PickupSampleName(g.rng.Range(kFirst, kLast)).c_str());
        const std::string name = CreatureName(r->raisedType, r->raisedCount != 1);
        const std::string fmt = General(r->raisedCount == 1 ? 147 : 146);
        char text[512];
        if (r->raisedCount == 1)
            std::snprintf(text, sizeof text, fmt.c_str(), name.c_str());
        else
            std::snprintf(text, sizeof text, fmt.c_str(), r->raisedCount, name.c_str());
        const int32_t raised = int32_t((uint32_t(uint16_t(r->raisedCount)) << 16) | uint16_t(r->raisedType));
        if (mod::Current().hd.skipMapMessages) {
            // HD.TE's hooked site 0x4ae34c (Options::Hd::skipMapMessages): the status line, no box.
            if (MapMessage(0x4ae34c, text, 0x15, raised) != 0) return kNotReproduced;
        } else if (!DialogArgs(text, {1, -1, -1, 0x15, raised, -1, 0, -1, 15000, -1, 0})) {
            return Refuse("the necromancy message");
        }
        if (game::CheckForTotalCreatures(g, *w.victory) == kNotReproduced) return Refuse("checkForTotalCreatures");
        av::ClearMemSample(sample);
    }
    // finishHeroes: heroLoses of the defeated by combatManager::m_winner (a town's garrison hero with sound -1; a
    // draw takes the visiting hero first), with g_combatRetreated / g_combatSurrendered as the battle left them; both
    // cleared after it. heroLoses(NULL) returns at once.
    const bool garrison = rightTown >= 0 && rightHero >= 0 && size_t(rightTown) < g.towns.size() &&
                          g.towns[size_t(rightTown)].garrisonHero == rightHero;
    w.own->combatRetreated = r->retreated;
    w.own->combatSurrendered = r->surrendered;
    if (finishHeroes) {
        if (r->winner == 1 || r->winner == -1)
            if (HeroLosesInPlay(hero, 0) != 0) return Refuse("heroLoses");
        if (r->winner == 0 || r->winner == -1)
            if (rightHero >= 0 && HeroLosesInPlay(rightHero, garrison ? -1 : 0) != 0) return Refuse("heroLoses");
    }
    a.completeDrawEnabled = saveShowIt;
    // A computer's turn (!g_currentPlayer->isHuman()): showComputerScreen outside a network game, turnOnAIMusic
    // (startAITheme's random(1, 3) on the game's generator, GOG 0x4c6f90; m_playSounds 0) and setNoDialogMenus(0);
    // a human's: setNoDialogMenus(1). The screen and the menus are the host's (VisitWorld::combatEnd).
    if (w.currentPlayer < 0 || w.currentPlayer >= map::kPlayerCount) return Refuse("doCombat: no current player");
    // Inlined here: playerData::isHuman GOG 0x4bada0 (g_currentPlayer's: game::IsHuman of its index)
    const bool computerTurn = !game::IsHuman(g, w.currentPlayer);
    if (computerTurn) {
        // host: PlayAiTheme — game::turnOnAIMusic GOG 0x4c6f80 (the theme's draw here, the playback the sink's)
        // rng: GOG 0x4c6f90 (startAITheme inlined in turnOnAIMusic, called by doCombat)
        constexpr int32_t kFirstAiTheme = 1, kAiThemes = 3;  // AITheme0..2
        const int32_t theme = g.rng.Range(kFirstAiTheme, kAiThemes);
        if (av::GameSoundSink* s = av::GameSound()) {
            s->PlayAiTheme(theme);
            s->SetPlaySounds(0);
        }
    }
    // host: combatEnd - setNoDialogMenus GOG 0x4f81e0 (0 for a computer's turn, else 1)
    if (w.combatEnd) w.combatEnd(computerTurn, w.netBattle != nullptr);
    if (MobilizeCurrHero(*w.context, 0, false, true) != 0) return Refuse("doCombat: mobilizeCurrHero");
    if (finishHeroes) {
        w.own->combatRetreated = false;
        w.own->combatSurrendered = false;
    }
    // g_adventureCombatActive (GOG 0x699540) = 0: not kept (the exe only writes it, GOG 0x4ad6dc and 0x4ae917).
    if (w.combatShowPointer) w.combatShowPointer();  // mouseManager::showPointer(1)
    if (game::CheckEndGame(g, 0, *w.victory) != 0) return Refuse("checkEndGame");
    // CTurnDurationPause's destructor runs at the return, after checkEndGame.
    // host: turnResume — CTurnDuration::resume GOG 0x557df0
    if (w.turnResume) w.turnResume();
    EndTurnDurationPause(g, *w.victory->state, *w.context, w.level, w.localPlayer);
    return 0;
}

// advManager::doCombat GOG 0x4ad470's remote battle: a computer attacks a human of another machine; the battle is
// fought there and its outcome comes back. CWaitForRemoteBattleDlg (constructor GOG 0x556f20, wait GOG 0x557090: the
// host's NetBattle::remoteBattle) gives the received CCombatInitMsg; receiveHeroTownData GOG 0x4aeee0 reads it (the
// owners' gold above player 0, the control seats) and the records are copied back in the original's order: the
// town, the right hero, the left hero (town::operator= and hero::operator= inlined: whole records), the left army
// into the visiting hero, the right army; m_winner is the message's (signed char), g_combatRetreated /
// g_combatSurrendered the message's flags. Without the message m_winner is 0 and the flags stay. A record the message
// carries for a side the battle does not have (a null town or hero in the original) refuses.
// Inlined here: the copies' deletes (operator delete GOG 0x60ab30; ours are values), CCombatInitMsg's destructor
// GOG 0x4ad130, CNetMsgHandlerPause's GOG 0x557ee0 and CAnimatedDlg's GOG 0x554ab0 (the host's dialog).
std::optional<VisitWorld::HumanBattleResult> Visit::RemoteBattle(const VisitWorld::HumanBattle& in,
                                                                 combat::AiArmy& rightArmy) {
    auto refuse = [this](const char* what) {
        Refuse(what);
        return std::nullopt;
    };
    net::CombatInitMessage msg;
    const int got = w.netBattle->remoteBattle(in, msg);
    if (got < 0) return refuse("doCombat: the remote battle's wait");
    VisitWorld::HumanBattleResult r;
    r.retreated = w.own->combatRetreated;
    r.surrendered = w.own->combatSurrendered;
    if (got == 0) {
        r.winner = 0;
        return r;
    }
    if (msg.refused) return refuse("doCombat: the remote battle's message");
    // receiveHeroTownData over the session's mirror of the game's records (the gold, the human and local flags, the
    // local seat for getLocalPlayerGamePos).
    net::NetGameState s;
    for (int p = 0; p < map::kPlayerCount; ++p) {
        uint8_t* e = s.Player(p);
        std::memcpy(e + net::player_field::kResources + 24, &g.players[size_t(p)].resources[6], 4);
        e[net::player_field::kIsHuman] = g.players[size_t(p)].human;
        e[net::player_field::kIsLocal] = w.victory->state->isLocal[size_t(p)];
    }
    s.mpNetProtocol = w.victory->mpProtocol;
    s.localGamePos = w.victory->localGamePos;
    s.netLocalGamePos = w.victory->own ? w.victory->own->localPlayer : 0;
    net::NetCombatReceived out;
    if (!net::ReceiveHeroTownData(s, msg, out)) return refuse("receiveHeroTownData: an owner past the players");
    for (int32_t owner : {msg.data.leftOwner, msg.data.rightOwner})
        if (owner > 0) std::memcpy(&g.players[size_t(owner)].resources[6], s.Player(owner) + net::player_field::kResources + 24, 4);
    if (w.netBattle->controlNetPos) *w.netBattle->controlNetPos = s.combatControlNetPos;
    w.own->combatRetreated = out.retreatWin != 0;
    w.own->combatSurrendered = out.combatSurrender != 0;
    if (out.rightTown) {
        if (in.rightTown < 0 || size_t(in.rightTown) >= g.towns.size()) return refuse("doCombat: a received town without one");
        g.towns[size_t(in.rightTown)] = *out.rightTown;
    }
    if (out.rightHero) {
        if (in.rightHero < 0 || size_t(in.rightHero) >= g.heroes.size()) return refuse("doCombat: a received hero without one");
        g.heroes[size_t(in.rightHero)] = *out.rightHero;
    }
    if (out.leftHero) h = *out.leftHero;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        h.armyTypes[k] = out.leftArmy->types[k];
        h.armyCounts[k] = out.leftArmy->counts[k];
        rightArmy.types[size_t(k)] = out.rightArmy->types[k];
        rightArmy.counts[size_t(k)] = out.rightArmy->counts[k];
    }
    // With a right hero rightArmyGroup is its own army (a garrison hero's too: town::getArmy): the copy goes there.
    if (in.rightHero >= 0 && size_t(in.rightHero) < g.heroes.size()) {
        game::HeroState& right = g.heroes[size_t(in.rightHero)];
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            right.armyTypes[k] = rightArmy.types[size_t(k)];
            right.armyCounts[k] = rightArmy.counts[size_t(k)];
        }
    }
    r.winner = out.winner;
    r.retreated = w.own->combatRetreated;
    r.surrendered = w.own->combatSurrendered;
    return r;
}

// advManager::doNetCombat GOG 0x4acd70's battle at the defender's machine: doCombat(point, the attacker's hero, the
// defender's side, the seed, finishHeroes 0, alternate 0). The message's copies of the heroes, the town and the
// armies stand in the game's records while it runs (the host's: h3/net's DoNetCombat receives and frees them).
int NetDefenderCombatVisit(map::NewMapGame& g, VisitWorld& w, int32_t leftHero, uint32_t point, int32_t rightPlayer,
                      int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed, int& winner,
                      VisitWorld::HumanBattleResult* result) {
    if (leftHero < 0 || size_t(leftHero) >= g.heroes.size()) return kNotReproduced;
    Visit v{w, g, g.heroes[size_t(leftHero)], leftHero, nullptr, point, false};
    v.finishHeroes = false;
    const int r = v.DoCombat(rightPlayer, rightTown, rightHero, rightArmy, seed, winner);
    if (result) {
        result->winner = winner;
        result->retreated = w.own->combatRetreated;
        result->surrendered = w.own->combatSurrendered;
    }
    w.own->combatRetreated = false;  // doNetCombat clears both after its send
    w.own->combatSurrendered = false;
    return r;
}

// The battle against an army of the map (guards, a garrison): doCombat with the army as AiArmy, written back.
int Visit::FightArmy(int32_t rightPlayer, map::Army& army, int& winner) {
    combat::AiArmy a;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        a.types[size_t(i)] = army.types[i];
        a.counts[size_t(i)] = army.counts[i];
    }
    rightPlace = {army.types, army.counts};
    const int fought = DoCombat(rightPlayer, -1, -1, a, -1, winner);
    rightPlace = {};
    if (fought != 0) return kNotReproduced;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        army.types[i] = a.types[size_t(i)];
        army.counts[i] = a.counts[size_t(i)];
    }
    return 0;
}

namespace {
uint32_t PlaceSeedOf(int32_t x, int32_t y, int32_t z) {
    constexpr uint32_t kOfX = 0x3c907, kOfY = 0x4386d, kOfZ = 0x4bb5f, kBase = 0x25ea7;
    return uint32_t(x) * kOfX + uint32_t(z) * kOfZ + uint32_t(y) * kOfY + kBase;
}

constexpr size_t kMonsterTypes = 3;
using OfTypes = std::array<int32_t, kMonsterTypes>;
constexpr int kUpgradedPercent = 50;  // a stack of upgraded creatures in the middle
// combatMonsterEvent's stacks of up to three creature types (see below), with the generator where sRand left it. The
// hero's army is read for its AI value (none: 0). nullptr, or why they are not reproduced.
const char* ArrangeMonsters(combat::AiArmy& a, const OfTypes& types, const OfTypes& numbers,
                            const OfTypes& stacks, const int32_t* heroTypes, const int32_t* heroCounts,
                            const game::HeroTables& tables, int32_t mapKind, Random& rng) {
    const auto [type, type2, type3] = types;
    const auto [number, number2, number3] = numbers;
    const int32_t groups2 = stacks[1], groups3 = stacks[2];
    const std::vector<game::CreatureInfo>& cr = *tables.creatures;
    auto creature = [&cr](int32_t t) { return t >= 0 && size_t(t) < cr.size(); };
    if (!creature(type) || (type2 != -1 && !creature(type2)) || (type3 != -1 && !creature(type3)))
        return "combatMonsterEvent: a creature past the table";
    int32_t combatValue = int32_t(uint32_t(cr[size_t(type)].aiValue) * uint32_t(number));
    if (type2 != -1) combatValue = int32_t(uint32_t(combatValue) + uint32_t(cr[size_t(type2)].aiValue) * uint32_t(number2));
    if (type3 != -1) combatValue = int32_t(uint32_t(combatValue) + uint32_t(cr[size_t(type3)].aiValue) * uint32_t(number3));
    // Skips hero::getPrimarySkillTotal GOG 0x4e5960: the original's first ratio (value * (total + 40) / 40) is
    // overwritten unread by the plain quotient below.
    int32_t armyValue = 0;  // Inlined here: armyGroup::getAIValue GOG 0x44ac80
    for (int k = 0; heroTypes && k < game::kArmySlotCount; ++k) {
        if (heroTypes[k] == -1) continue;
        if (!creature(heroTypes[k])) return "combatMonsterEvent: a creature past the table";
        armyValue = int32_t(uint32_t(armyValue) + uint32_t(cr[size_t(heroTypes[k])].aiValue) * uint32_t(heroCounts[k]));
    }
    armyValue = mod::QcOverflowArmyValue(armyValue);  // the second (used) real call (SoD_SP's QCoverflow)
    const double ratio = double(armyValue) / double(combatValue);
    int32_t groups = game::kArmySlotCount;
    for (int t = 5; t > 0 && ratio >= kThresholds[t]; --t) --groups;
    const int32_t chance = rng.Range(1, 100);
    if (chance <= 20) --groups;
    if (chance >= 80 && groups < game::kArmySlotCount) ++groups;
    if (type2 != -1) groups -= groups2;
    if (type3 != -1) groups -= groups3;
    if (groups < 1) groups = 1;
    if (groups > number) groups = number;
    for (int i = 0; i < groups; ++i) {
        if (i >= game::kArmySlotCount) return "combatMonsterEvent: more than 7 stacks";
        a.types[size_t(i)] = type;
        a.counts[size_t(i)] = number / groups + (number % groups > i);
    }
    const bool elemental = mapKind == 0 && type >= kAirElemental && type <= kWaterElemental;
    const game::CreatureInfo& c = cr[size_t(type)];
    const int32_t* table = tables.constants->creatureUpgrades;
    // Inlined here: IsBaseCreature GOG 0x47b120 (the town's base row; a level of -7..-1 whose +7 row holds the type
    // counts as base in the original: unreachable, the traits are the exe's constants).
    const bool base = c.town != -1 && c.level >= 0 && c.level < game::kDwellingLevelCount && table[c.town * game::kTownCreatureCount + c.level] == type;
    if (!elemental && base && groups > 1 && type2 == -1 && type3 == -1 && rng.Range(1, 100) <= kUpgradedPercent)
        a.types[size_t(groups / 2)] = game::CreatureUpgrade(type, tables);
    int32_t total = groups;
    if (type2 != -1) {
        for (int i = 0; i < groups2; ++i) {
            if (groups + i >= game::kArmySlotCount) return "combatMonsterEvent: more than 7 stacks";
            a.types[size_t(groups + i)] = type2;
            a.counts[size_t(groups + i)] = number2 / groups2 + (number2 % groups2 > i);
        }
        total += groups2;
    }
    if (type3 != -1) {
        for (int i = 0; i < groups3; ++i) {
            if (total + i >= game::kArmySlotCount) return "combatMonsterEvent: more than 7 stacks";
            a.types[size_t(total + i)] = type3;
            a.counts[size_t(total + i)] = number3 / groups3 + (number3 % groups3 > i);
        }
    }
    if (type2 != -1 || type3 != -1) {
        if (groups >= game::kArmySlotCount || groups3 < 0 || groups3 >= game::kArmySlotCount) return "combatMonsterEvent: an order past the table";
        const combat::AiArmy copy = a;
        for (int i = 0; i < game::kArmySlotCount; ++i) {
            const int k = kReorder[groups][groups3][i];
            a.types[size_t(i)] = copy.types[size_t(k)];
            a.counts[size_t(i)] = copy.counts[size_t(k)];
        }
    }
    return nullptr;
}
}  // namespace

// advManager::combatMonsterEvent(hero, type, &number, cell, point, type2, number2, groups2, type3, number3, groups3):
// demobilizeCurrHero(0, 1); sRand(x · 0x3c907 + z · 0x4bb5f + y · 0x4386d + 0x25ea7); the stacks of the first type:
// 7, one fewer for each threshold the army's AI value over the monsters' reaches (from 0.5 up), Range(1, 100): ≤ 20
// one fewer, ≥ 80 one more (up to 7), less the other types' stacks, 1..number; a base creature alone in two or more
// stacks has its middle stack upgraded on Range(1, 100) ≤ 50 (not RoE's elementals); the other types' stacks after
// them and the order of kReorder; doCombat(point, hero, -1, ..., seed, finishHeroes); the first type's survivors
// into number; mobilizeCurrHero(0, 0, 1).
int Visit::CombatMonsterEvent(int32_t type, int32_t& number, int32_t type2, int32_t number2, int32_t groups2,
                              int32_t type3, int32_t number3, int32_t groups3, int& winner) {
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("combatMonsterEvent: demobilizeCurrHero");
    const int32_t px = PointX(point), py = PointY(point), pz = PointZ(point);
    const int32_t seed = int32_t(PlaceSeedOf(px, py, pz));
    const uint32_t splitSeed =
        mod::PlaceSeed(uint32_t(seed), &mod::Options::SodSp::creaturesSplit, g.map.header.name, g.map.header.Size());
    g.rng.Seed(splitSeed);  // Inlined here: sRand GOG 0x50c5f0
    w.level->lastSeed = splitSeed;  // the visit keeps sRand's seed in the level world (DispatchEvent)
    combat::AiArmy a;
    if (const char* refused = ArrangeMonsters(a, {type, type2, type3}, {number, number2, number3}, {0, groups2, groups3},
                                              h.armyTypes, h.armyCounts, *w.own->tables, g.mapKind, g.rng))
        return Refuse(refused);
    if (DoCombat(-1, -1, -1, a, seed, winner) != 0) return kNotReproduced;
    number = 0;  // Inlined here: armyGroup::getCreatureTotal(type) GOG 0x44adc0
    // SoD_SP's Vanish (LoHook 0x4ac5f5): with one creature type, every survivor counts (the upgraded middle stack's
    // too: the original drops them, and the monster vanishes when only they survive).
    const bool all = mod::VanishCountsAll(type2, type3);
    int32_t upgraded = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        if (all || a.types[size_t(i)] == type) number = int32_t(uint32_t(number) + uint32_t(a.counts[size_t(i)]));
        if (all && a.types[size_t(i)] != type) upgraded |= a.counts[size_t(i)];
    }
    if (upgraded) mod::NoteChange("Vanish");
    return MobilizeCurrHero(*w.context, 0, false, true) == 0 ? 0 : Refuse("combatMonsterEvent: mobilizeCurrHero");
}

}  // namespace h3::adv::visit

namespace h3::adv {

BattleObserver g_battleObserver = nullptr;

std::optional<map::Army> PredictedMonsters(const map::NewMapGame& g, const game::HeroTables& tables, const game::HeroState* hero,
                                           int32_t x, int32_t y, int32_t z, int32_t type, int32_t number, int32_t type2,
                                           int32_t number2, int32_t groups2) {
    auto rng = g.rng;  // the game's own generator stays where it was
    rng.Seed(mod::PlaceSeed(visit::PlaceSeedOf(x, y, z), &mod::Options::SodSp::creaturesSplit, g.map.header.name, g.map.header.Size()));
    combat::AiArmy a;
    if (visit::ArrangeMonsters(a, {type, type2, -1}, {number, number2, 0}, {0, groups2, 0}, hero ? hero->armyTypes : nullptr,
                        hero ? hero->armyCounts : nullptr, tables, g.mapKind, rng))
        return std::nullopt;
    map::Army out;
    for (int i = 0; i < game::kArmySlotCount; ++i) out.types[i] = a.types[size_t(i)], out.counts[i] = a.counts[size_t(i)];
    return out;
}
int NetDefenderCombat(map::NewMapGame& g, VisitWorld& w, int32_t leftHero, uint32_t point, int32_t rightPlayer,
                      int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed, int& winner,
                      VisitWorld::HumanBattleResult* result) {
    return visit::NetDefenderCombatVisit(g, w, leftHero, point, rightPlayer, rightTown, rightHero, rightArmy, seed, winner,
                                         result);
}
}  // namespace h3::adv
