// Diff tests of the battle loop (h3/combat/battle_loop) on the shared stand (combat_stand.h).
#include "difftest/ai_artifact_stand.h"
#include "difftest/combat_stand.h"
#include "difftest/human_stand.h"
#include "difftest/pointer_view.h"
#include "difftest/throw_catch.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/core/refusal.h"

using namespace combat_stand;

namespace {

constexpr uint32_t kNowSentinel = 0x5a1e7000;  // c.now: stacks the battle creates get the image's time instead

// The fidget frequency of a stack (H3MonsterAnimation +0x44 at army +0x154).
void SetFidget(BattleStack& st, int32_t f) { std::memcpy(st.creatureAnimation + 0x44, &f, 4); }
int32_t Fidget(const BattleStack& st) {
    int32_t f = 0;
    std::memcpy(&f, st.creatureAnimation + 0x44, 4);
    return f;
}

// The image's combatManager::computeMaxExtent over the fidgeting stacks (their sprites are not in this stand).
int g_extents = 0;
void __fastcall ImageExtent(void*, void*) { ++g_extents; }

}  // namespace

// The battle loop of a hidden battle (h3/combat/battle_loop), ours against the image's: combatManager::resetRound;
// processNextAction with a given action (defend, wait, nothing, first aid, the creature spells, a shot or a melee
// strike from where the stack stands); one combatManager::main step (the computer's choice — doCompAI or the
// retreat —, the action, nextArmy and the next stack's setNextArmy); and whole battles of up to 60 main steps.
// After every step the combat manager, the heroes, g_surrenderCost and the RNG must match. The times the image takes
// from timeGetTime (resetCycleTimers, the stacks it creates) are copied from the image. Most battles have army groups
// (the luck and morale of the real armies); a step that ends the battle is followed by our FinishBattle (doVictory)
// and compared with the image's main, the army groups and the end globals included.
TEST(Diff_CombatLoop) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    CHECK(av.ok);
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kMain = {0x473a00, 0x474060};           // thiscall cm::(message&) -> int
    const ref::Addr kNextAction = {0x4786b0, 0x478d10};     // thiscall cm::(message&, bool) -> int
    const ref::Addr kResetRound = {0x475800, 0x475e60};     // thiscall cm::()
    const ref::Addr kSurrenderCostVar = {0x695080, 0x6940a0};  // g_surrenderCost
    const ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};   // the image's ballistics table (the catapult's shots)
    CHECK(ref::CallFast<uint8_t>(kInitBallistics) == 1);
    // The end of the battle (as in Diff_CombatVictory): the hero and class tables, no results window, stand-ins for
    // the sound and mouse managers.
    for (ref::Addr init : {ref::Addr{0x4e6850, 0x4e6530}, ref::Addr{0x4e69d0, 0x4e66b0}})
        CHECK(ref::CallFast<uint8_t>(init) == 1);
    const ref::Addr kSetCtor = {0x462470, 0x462a20};
    uint8_t* retreatedG = At<uint8_t>(ref::Addr{0x6985f3, 0x697613});
    uint8_t* surrenderedG = At<uint8_t>(ref::Addr{0x697794, 0x6967b4});
    uint8_t* goSoloG = At<uint8_t>(ref::Addr{0x691259, 0x690279});
    uint32_t* soundSlot = At<uint32_t>(ref::Addr{0x699414, 0x69843c});
    uint32_t* mouseSlot = At<uint32_t>(ref::Addr{0x6992b0, 0x6982d8});
    uint32_t* seedG = At<uint32_t>(ref::Addr{0x67fbe4, 0x67ebec});
    const uint32_t savedEnd[5] = {*goSoloG, *soundSlot, *mouseSlot, *seedG, U32At(At<uint8_t>(ref::Addr{0x6977d4, 0x6967f4}))};
    // g_config's combat options (+0x3c..+0x4f): the commanded battles write them (WriteOptions); put back at the end, a
    // later test's g_goSolo battle would read them (HD-T1: Diff_CombatStart's AI spell choice for a human side).
    uint8_t* combatOptions = At<uint8_t>(human_stand::hc::kConfig) + 0x3c;
    const std::vector<uint8_t> savedOptions(combatOptions, combatOptions + 0x14);
    *goSoloG = 1;
    *soundSlot = uint32_t(uintptr_t(ImageNew(0x200)));
    uint8_t* mouse = ImageNew(0x100);
    Put32(mouse + 0x68, 1000000);
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mouse + 0x78));
    *mouseSlot = uint32_t(uintptr_t(mouse));
    h3::game::HeroLevelConstants levelConsts;
    CHECK(h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts));
    constexpr uint32_t kBanned = 0x4e658, kMapInfo = 0x1f86c;
    std::memset(s.Game() + kBanned, 0, 28);
    s.Game()[kMapInfo + 0x0b] = 0;
    const std::array<uint8_t, 28> banned{};
    constexpr uint32_t kCmSprites = 0x5404, kCmAutoCombat = 0x132c4, kCmArmyGroups = 0x54c4;
    uint8_t* sprites[2] = {ImageNew(0x400), ImageNew(0x400)};
    const ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    *advSlot = uint32_t(uintptr_t(ImageNew(0x400)));
    constexpr uint32_t kVictory = 0x1f89c, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614;
    constexpr uint32_t kGameDifficulty = 0x1f6d8;
    constexpr int kTownCount = 6;
    std::vector<uint8_t> savedGame(s.Game() + kVictory, s.Game() + kPlayers + 8 * kPlayerSize);
    const uint32_t savedTowns = U32At(s.Game() + kTowns);
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    int32_t* costVar = At<int32_t>(kSurrenderCostVar);
    const int32_t savedCost = *costVar;
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    h3::game::HeroLevelWorld outsideLev;
    OutsideSetup outside(s, outsideLev);  // the level-ups weigh the heroes' armies
    std::mt19937 r(4711);
    std::mt19937 rt(1717);
    std::mt19937 rs(2323);  // retreats, surrenders and the players they pay (their own stream too)  // the tactics phase of main steps and battles (its own stream: the cases stay as they were)
    std::mt19937 rh(5150);  // the human sides (their own stream: the other cases stay as they were)
    std::mt19937 ro(1919);  // resetRound's spell obstacles and expiring clones (cov19; their own stream too)
    std::mt19937 rx(0x4797c6);  // cov23: wait / defend of a stack of a type past the table (its own stream)
    std::mt19937 rc(0x473c00);  // OU-3: the catapult's turn against walls all above 100 hit points (its own stream)
    int strongWallTurns = 0;
    std::mt19937 r150(0x479831);  // BT-Q8-2: wait / defend of a type-150 stack (its own stream)
    std::mt19937 rm(0x479142);  // cov25: a late action's move (its own stream)
    std::mt19937 rwin(0x4743c1);  // uitest19: main's own checkWin ends the battle (its own stream)
    std::mt19937 roff(0x44596f);  // OORR3-1: a peer's move order to a hex outside 0..186 (its own stream)
    int offWalks = 0, offWalkAttacks = 0;
    int mainEnds = 0, lateBerserks = 0, berserkSteps = 0, berserkEnds = 0, berserkRefused = 0;
    int lateMoves = 0;
    int pastTable = 0, shackled = 0;
    int row150Cases = 0, row150Faults = 0, row150Strikes = 0, row150StandEnds = 0;
    std::vector<FakeObstacleDef> obstacleDefs(4);
    int obstacleRounds = 0, obstaclesRemoved = 0, clonesExpiring = 0, lateActions = 0;
    int tacticsRuns = 0, tacticsSteps = 0, surrenders = 0;
    int humanBattles = 0, commandedBattles = 0, humanRefused = 0, prompts[2] = {};
    human_stand::TurnCounters humanTurns;
    Counter dialogs;
    h3::Random rng;
    Counter result, world, rngs, cost;
    int refused = 0, over = 0, steps = 0, battles = 0, longest = 0, explicitActions = 0, autoResolved = 0;
    int actions[13] = {}, roundsReset = 0, placementEnded = 0, timers = 0, berserk = 0, automated = 0;
    int retreatChecks = 0, resets = 0, fidgeting = 0, refusedBy[4] = {}, refusedFirst = 0;
    int ended = 0, endRefused = 0, withGroups = 0, towerTurns = 0, demonsRaised = 0;
    // A battle hidden while its stacks fidget (HD Mod's quick finish, Q): the game's view is there, nothing is drawn.
    PointerView fidgetView;
    fidgetView.time = kNowSentinel;
    const human_stand::EntryPatch extentPatch(ref::Addr{0x495770, 0}, reinterpret_cast<const void*>(&ImageExtent));
    int fidgetBattles = 0, fidgetRefused = 0;
    g_extents = 0;
    for (int it = 0; it < test::Cases(1600); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const uint32_t op = r() % 4;  // 0 resetRound, 1 a main step, 2 a given action, 3 a battle
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        if ((op == 1 || op == 3) && rt() % 5 == 0) {  // a placement turn: the side's stacks are placed
            b.tacticsPhase = 1;
            b.placementDepth = int32_t(rt() % 2 ? 1 + rt() % 3 : -int32_t(1 + rt() % 3));
            ++tacticsRuns;
        }
        f.siege = r() % 4 == 0 ? int32_t(1 + r() % 3) : 0;
        f.hasTown = f.siege != 0 || r() % 3 == 0;
        for (int32_t& wl : b.wallLevel) wl = int32_t(r() % 3);
        for (int k = 0; k < 2; ++k) {
            static const int32_t kSummoned[] = {-1, -1, 0x70, 0x71, 0x72, 0x73};
            b.summonedElemental[size_t(k)] = kSummoned[r() % 6];
        }
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        b.thisNetHasControl = 1;
        b.turnNumber = int32_t(r() % 8 == 0 ? 25 + r() % 6 : r() % 6);
        b.anyActionTaken = uint8_t(r() % 2);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = 0;  // computer sides: a human side's turn shows dialogs
            b.hasArmyGroup[size_t(k)] = false;
            b.reactionPlayed[size_t(k)] = uint8_t(r() % 2);
            b.heroReaction[size_t(k)] = uint8_t(r() % 2);
            for (int sk : {10, 14, 15, 16, 17, 25, 27}) w.heroes[k].secSkill[sk] = combat_stand::SkillLevel(r, sk);
            if (r() % 2) {
                w.heroes[k].bodyArtifacts[17].id = 0;  // a spellbook
                for (int sl : {7, 8, 9}) if (w.heroes[k].bodyArtifacts[sl].id == 0x7e) w.heroes[k].bodyArtifacts[sl].id = -1;
                w.heroes[k].spellPoints = int16_t(r() % 60);
            }
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(1 + r() % 9);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 30, 31, 32, 33, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.morale = int32_t(r() % 9) - 4;
                st.luck = int32_t(r() % 9) - 4;
                st.info.flags &= ~((1u << 24) | (1u << 25) | (1u << 26) | (1u << 27));
                if (r() % 4 == 0) st.info.flags |= 1u << 26;  // done
                if (r() % 8 == 0) st.info.flags |= 1u << 25;  // waiting
                st.isDone = uint8_t(r() % 3 == 0);
                for (int32_t& lv : st.spellLevel) lv = int32_t(r() % 4);
                st.slowEffect = 0.5f;
                st.animation = 2;  // cs_wait (a fidgeting stack is redrawn)
                SetFidget(st, r() % 3 ? int32_t(r() % 200) : 0);
                if (r() % 30 == 0) {  // war machines and casters
                    static const int32_t kTypes[] = {0x91, 0x92, 0x93, 0x0d, 0x25, 0x5b, 0x7b, 0x7d, 0x7f, 0x81, 0x86};
                    st.type = kTypes[r() % (sizeof kTypes / sizeof kTypes[0])];
                    st.info = s.stats[size_t(st.type)];
                }
            }
        }
        if (op == 0) {
            b.tacticsPhase = uint8_t(r() % 4 == 0);
            b.waitPhase = uint8_t(r() % 2);
            b.castleAttackDone = uint8_t(r() % 2);
            for (uint8_t& v : b.vanish) v = uint8_t(r() % 10 == 0);
        }
        // resetRound (cov19): spell obstacles running down (a force field's or fire wall's last round: removeObstacle
        // and the dispel effect's call), and clones whose last round ends (processDeath marks them to vanish:
        // makeCreaturesVanish).
        const bool spellObstacles = op == 0 && ro() % 2 == 0;
        if (spellObstacles) {
            ++obstacleRounds;
            b.obstacles.resize(1 + ro() % 4);
            for (Battle::Obstacle& o : b.obstacles) {
                o.present = true;
                o.anchor = uint8_t(ro() % kHexCount);
                o.ownerSide = int8_t(ro() % 2);
                o.duration = int32_t(ro() % 4);
                o.dispelEffect = ro() % 3 ? -1 : int32_t(ro() % 80);
                o.cells.resize(ro() % 3);
                for (int8_t& cl : o.cells) cl = int8_t(int32_t(ro() % 7) - 3);
            }
            for (int i = 0; i < kHexCount; ++i) b.obstacleIndex[size_t(i)] = int32_t(ro() % b.obstacles.size());
        }
        if (op == 0 && ro() % 3 == 0) {
            const int32_t k = int32_t(ro() % 2);
            if (b.stackCount[size_t(k)] > 0) {
                BattleStack& cl = b.stacks[size_t(k)][size_t(ro() % uint32_t(b.stackCount[size_t(k)]))];
                if (cl.count > 0 && !(cl.info.flags & kStackGone)) {
                    cl.cloneDuration = 1;
                    cl.info.flags |= kVanishes;
                    ++clonesExpiring;
                }
            }
        }
        // A given action after round 30 (auto-resolved by checkWin first) or with one side already gone (cov19):
        // processNextAction's checkWin ends the battle before the action (GOG 0x478fbb..0x478fc8).
        // (The side is wiped right before the world is written: the cases' own draws stay as they were.)
        bool wipeOther = false, lateAction = false, shackles = false;
        if (op == 2 && ro() % 10 == 0) {
            lateAction = true;
            b.turnNumber = int32_t(31 + ro() % 3);
            wipeOther = ro() % 2 != 0;
            ++lateActions;
        } else if (op == 2 && rm() % 5 == 0) {  // cov25: more late actions (their own stream), both sides standing
            lateAction = true;
            b.turnNumber = int32_t(31 + rm() % 3);
            ++lateActions;
        }
        // uitest19 (its own stream): a main step (a step or a battle) whose checkWin ends the battle - the other side
        // already gone when main starts (GOG 0x4743c1, after the automatic turns), or a berserked stack after round
        // 30: the first checkWin's autoResolveCombat may leave both sides standing (it draws its own luck), the one
        // after goBerserk may end it (0x47460a).
        bool lateBerserk = false, mainEnd = false;
        if ((op == 1 || op == 3) && !b.tacticsPhase) {
            const uint32_t k = rwin() % 8;
            if (k == 0) {
                wipeOther = mainEnd = true;
                ++mainEnds;
            } else if (k < 3) {
                b.turnNumber = int32_t(31 + rwin() % 3);
                lateBerserk = true;
            }
        }
        const int32_t side = int32_t(r() % 2);
        StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        bool towerTurn = false;
        if ((op == 1 || op == 3) && r() % 3 == 0) {  // a castle with its arrow towers (the keep, the lower, the upper)
            f.siege = int32_t(2 + r() % 2);
            f.hasTown = true;
            static const int32_t kTowerHex[3] = {0xfe, 0xfb, 0xff};
            for (int k = 0; k < (f.siege == 3 ? 3 : 1) && b.stackCount[1] < 20; ++k) {
                const int32_t i = b.stackCount[1]++;
                BattleStack& t = b.stacks[1][size_t(i)];
                t.type = 0x95;
                t.info = s.stats[0x95];
                t.position = kTowerHex[k];
                t.count = int32_t(1 + r() % 20);
                t.side = 1;
                t.sideIndex = i;
                t.animation = 2;
                b.towers[size_t(k)].armySlot = i;
                if (r() % 2) b.wallLevel[size_t(k == 0 ? 14 : k == 1 ? 13 : 5)] = int32_t(1 + r() % 2);
            }
            if (r() % 2) {
                cur = StackRef{1, int8_t(b.stackCount[1] - 1)};
                towerTurn = true;
            }
        }
        // OU-3 (its own stream): a main step of side 0's catapult in a siege whose walls all have more than 100 hit
        // points (an edited WALLS.TXT): automateCatapult's weakest stays 100, sRandom(1, 0) is drawn and the loop ends
        // at 4; walls[4] is the .rdata word after the table (GOG 0x63d55c: 0), the target issued.
        if (op == 1 && cur.side == 0 && !towerTurn && w.hasHero[0] && rc() % 6 == 0) {
            BattleStack& cat = b.At(cur);
            const uint32_t wide = cat.info.flags & kDoubleWide;
            cat.type = 0x91;
            cat.info = s.stats[0x91];
            cat.info.flags = (cat.info.flags & ~kDoubleWide) | wide;
            if (!f.siege) f.siege = int32_t(1 + rc() % 3);
            f.hasTown = true;
            for (int32_t& wl : b.wallLevel) wl = int32_t(101 + rc() % 100);
            ++strongWallTurns;
        }
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        if (lateBerserk && b.At(cur).type != 0x95) {
            b.At(cur).spellDuration[59] = int32_t(1 + rwin() % 3);
            ++lateBerserks;
        }
        b.nextAction = 0;
        bool row150 = false;
        if (op == 2) {  // a given action
            BattleStack& st = b.At(cur);
            static const int32_t kActions[] = {3, 8, 12, 11, 10, 7, 7, 9, 1, 1};
            b.nextAction = kActions[r() % (sizeof kActions / sizeof kActions[0])];
            b.nextActionExtra = -1;
            b.nextActionGridIndex = int32_t(r() % kHexCount);
            if (b.nextAction == 11) {
                st.type = 0x93;
                st.info = s.stats[0x93];
            } else if (b.nextAction == 10) {
                static const int32_t kCasters[] = {0x0d, 0x25, 0x5b, 0x7b, 0x7d, 0x7f, 0x81, 0x86};
                st.type = kCasters[r() % (sizeof kCasters / sizeof kCasters[0])];
                st.info = s.stats[size_t(st.type)];
                st.info.spellCharges = int32_t(1 + r() % 3);
                static const int32_t kFaerie[] = {22, 23, 21, 15, 16, 19, 24, 25};
                st.faerieDragonSpell = kFaerie[r() % 8];
            }
            if (b.nextAction != 3 && r() % 4) {  // aim at a stack
                const StackRef t = PickStack(r, b, b.nextAction == 11 || (b.nextAction == 10 && r() % 2) ? cur.side
                                                                                                           : 1 - cur.side);
                if (!t.Null()) b.nextActionGridIndex = b.At(t).position;
            }
            if (b.nextAction == 7 && r() % 2) BringEnemy(r, w, cur);
            if (b.nextAction == 10 && r() % 3 == 0) {  // the pit lord at a free cell with a corpse of its side
                st.type = 0x33;
                st.info = s.stats[0x33];
                st.info.spellCharges = int32_t(1 + r() % 3);
                for (int tries = 0; tries < 50; ++tries) {
                    const int32_t hex = int32_t(r() % kHexCount);
                    const int col = hex % 17;
                    if (col == 0 || col == 16 || f.cellSide[size_t(hex)] >= 0) continue;
                    const int32_t j = int32_t(r() % uint32_t(b.stackCount[size_t(cur.side)]));
                    DeadList& dl = b.dead[size_t(hex)];
                    dl.count = 1;
                    dl.side[0] = cur.side;
                    dl.index[0] = int8_t(j);
                    dl.second[0] = -1;
                    if (j == cur.index) break;
                    BattleStack& corpse = b.stacks[size_t(cur.side)][size_t(j)];
                    for (int32_t h = 0; h < kHexCount; ++h)  // off the grid: a dead stack lying on the hex
                        if (f.cellSide[size_t(h)] == cur.side && f.cellIndex[size_t(h)] == j) {
                            f.cellSide[size_t(h)] = f.cellIndex[size_t(h)] = f.cellSecondHex[size_t(h)] = -1;
                        }
                    corpse.info.flags = (corpse.info.flags | kAlive | kStackGone) & ~kDoubleWide;
                    corpse.position = hex;
                    corpse.count = 0;
                    b.links[size_t(cur.side)][size_t(j)] = StackLinks{};
                    b.nextActionGridIndex = hex;
                    break;
                }
            }
            // cov23 (its own stream): now and then a wait or a defend of a stack of a type past the table (a hacked
            // map's stack) whose record the original reads from the exe's data after it (151..181): processNextAction
            // formats the action's line with getName's "" (0x4797c6 / 0x479831 / 0x47996e / 0x479a0a).
            if ((b.nextAction == 3 || b.nextAction == 8) && rx() % 3 == 0) {
                st.type = int32_t(151 + rx() % 31);
                if (rx() % 2) st.count = 1;
                ++pastTable;
            }
            // BT-Q8-2 (its own stream): a wait or a defend of a type-150 stack. getName's guard takes 150 (cmp eax,96h;
            // jg), so the name pointers come from the row past the table (8 / 0x0a): formatString faults in a hidden
            // battle too, where the line is formatted before combatMessage's quick-combat test. Ours refuses there.
            if ((b.nextAction == 3 || b.nextAction == 8) && r150() % 6 == 0) {
                st.type = 150;
                if (r150() % 2) st.count = 1;
                row150 = true;
            }
            // BT-Q8-2: a melee strike of a Vampire Lord (life drain) or a Mighty Gorgon (death stare) at a type-150
            // stack: army::doPostAttack formats the target's name before the quick-combat test (GOG 0x440d38 / 0x440d9c,
            // 0x440feb / 0x44109c).
            if (b.nextAction == 7 && r150() % 4 == 0) {
                BringEnemy(r150, w, cur);
                // At least two live stacks on the target's side: a strike that ends the battle runs doVictory, which
                // ours refuses in this stand (no army groups) whatever the target's type.
                int live = 0;
                for (int32_t k = 0; k < b.stackCount[size_t(1 - cur.side)] && k < kStacksPerSide; ++k) {
                    const BattleStack& o = b.stacks[size_t(1 - cur.side)][size_t(k)];
                    live += o.count > 0 && !(o.info.flags & kStackGone);
                }
                for (int d = 0; d < 6 && live >= 2; ++d) {
                    const std::optional<int32_t> h = AdjacentHex(st, b, st.position, d);
                    if (!h || !OnGrid(*h) || f.cellSide[size_t(*h)] != 1 - cur.side) continue;
                    BattleStack& t = b.stacks[size_t(1 - cur.side)][size_t(f.cellIndex[size_t(*h)])];
                    if (t.info.flags & kStackGone) continue;
                    st.type = r150() % 2 ? 63 : 103;  // the Vampire Lord / the Mighty Gorgon
                    st.startCount = st.count + int32_t(1 + r150() % 5);  // lost vampires: the drain has life to give
                    t.type = 150;
                    b.nextActionGridIndex = *h;
                    row150 = true;
                    ++row150Strikes;
                    break;
                }
            }
            if (b.nextAction == 9) {  // the catapult (its hero's Ballistics) at a wall target
                st.type = 0x91;
                st.info = s.stats[0x91];
                if (!f.siege) f.siege = int32_t(1 + r() % 3);
                f.hasTown = true;
                b.nextActionGridIndex = kWallTargets[r() % kWallTargetCount].targetHex;
                // cov23 (its own stream): now and then the shooter is a stack of a type past the table whose record
                // (the exe's data after it) has the wall-attack bit (151, 153): army::attackWall's default arm takes
                // the wall's index as the ballistics row (GOG 0x445dba).
                if (rx() % 3 == 0) {
                    st.type = rx() % 2 ? 151 : 153;
                    ++pastTable;
                }
            } else if (b.nextAction == 1) {  // the hero's spell (+0x40) at the hex
                static const int32_t kSpells[] = {15, 16, 17, 20, 41, 42, 53, 54, 27, 28, 37, 45};
                b.nextActionExtra = kSpells[r() % (sizeof kSpells / sizeof kSpells[0])];
                b.nextActionGridIndex2 = -1;
                const int hs = ControllingSide(st);
                if (hs >= 0 && hs <= 1 && r() % 4) {  // a hero who can cast: a spellbook, no Orb of Inhibition
                    w.hasHero[hs] = true;
                    f.heroes[size_t(hs)] = &w.heroes[hs];
                    w.heroes[hs].bodyArtifacts[17].id = 0;
                    w.heroes[hs].spellPoints = int16_t(10 + r() % 50);
                    w.heroes[hs].heroClass = int8_t(r() % 18);  // the cast animation reads the class and sex tables
                    w.heroes[hs].id = int32_t(r() % 156);
                    for (int k = 0; k < 2; ++k)
                        for (int sl : {7, 8, 9}) if (w.heroes[k].bodyArtifacts[sl].id == 0x7e) w.heroes[k].bodyArtifacts[sl].id = -1;
                    b.antiMagicGarrison = 0;
                }
            }
        }
        b.currentActiveSide = ControllingSide(b.At(cur));
        if (b.currentActiveSide < 0 || b.currentActiveSide > 1) continue;
        // The owner's players and towns, the victory condition (both heroes share the owner: either side may act).
        const int8_t owner = int8_t(r() % 8);
        w.heroes[0].owner = w.heroes[1].owner = owner;
        uint8_t* towns = ImageNew(kTownCount * kPlayerSize);
        uint64_t full[kTownCount];
        for (int t = 0; t < kTownCount; ++t) {
            towns[t * kPlayerSize + 4] = uint8_t(r() % 9);
            full[t] = (uint64_t(r()) << 32 | r()) & ~((1ull << 5) | (1ull << 17));
            if (r() % 4) full[t] |= 1ull << 5;
            if (r() % 2) full[t] |= 1ull << 17;
            std::memcpy(towns + t * kPlayerSize + 0x158, &full[t], 8);
        }
        const int defending = int(r() % kTownCount);
        if (f.hasTown) f.townType = towns[defending * kPlayerSize + 4];
        RetreatWorld rw;
        rw.difficulty = difficulty;
        rw.victoryType = int8_t(r() % 8 == 0 ? 5 : r() % 10);
        for (int k = 0; k < 2; ++k) {
            w.heroes[k].experience = int32_t(r() % 3 ? r() % 5000 : r() % 3000000);
            for (h3::game::HeroArtifact& art : w.heroes[k].bodyArtifacts)
                if (art.id >= int32_t(s.db.artifacts.size())) art.id = -1;
            for (h3::game::HeroArtifact& art : w.heroes[k].backpack) {
                art.id = r() % 4 ? -1 : int32_t(r() % s.db.artifacts.size());
                art.extra = -1;
            }
        }
        if (r() % 3 == 0) {  // a weak side: the computer may retreat
            const int32_t weak = int32_t(r() % 2);
            for (int32_t j = 0; j < b.stackCount[size_t(weak)]; ++j)
                if (r() % 3) b.stacks[size_t(weak)][size_t(j)].count = 1;
        }
        rw.victoryHeroId = r() % 2 ? w.heroes[side].id : int32_t(r() % 156);
        rw.playerId = 0;
        rw.defendingBuilt = full[defending];
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            pe[1] = 0;     // no heroes: aiGetValueOfArtifact values every artifact 10
            pe[0xe2] = 0;  // not human
            const int n = p == owner ? int(1 + r() % 3) : int(r() % 4);
            pe[0x3e] = uint8_t(n);
            for (int t = 0; t < n; ++t) pe[0x40 + t] = uint8_t(r() % 40 == 0 ? -1 : int(r() % kTownCount));
            Put32(pe + 0xb4, uint32_t(r() % 3 ? r() % 200000 : r() % 20000));
            if (p == owner) {
                rw.gold = int32_t(U32At(pe + 0xb4));
                for (int t = 0; t < n; ++t) {
                    const int8_t id = int8_t(pe[0x40 + t]);
                    RetreatWorld::Town tn;
                    tn.exists = id >= 0;
                    if (id >= 0) {
                        tn.built = full[id];
                        tn.defending = f.hasTown && id == defending;
                    }
                    rw.towns.push_back(tn);
                }
            }
        }
        s.Game()[kVictory] = uint8_t(rw.victoryType);
        Put32(s.Game() + kVictory + 0x34, uint32_t(rw.victoryHeroId));
        Put32(s.Game() + kTowns, uint32_t(uintptr_t(towns)));
        av.Read(s.Game());  // aiGetValueOfArtifact: our port on the image's state (the players have no heroes: 10)
        rw.artifactValue = [&](const h3::game::HeroArtifact& art, int32_t player) { return av.Value(art, player); };
        bool groups = r() % 4 != 0;
        // cov25 (its own stream, no draw from the others): a late action's battle has an attacking hero (aiAutoCombat
        // writes the attacker's mana through it) and magic schools within expert (a level past it reads the
        // mastery tables' neighbours: refused), so that its auto-resolved end runs on both sides (processNextAction
        // GOG 0x478fbb / 0x478fc8).
        if (lateAction || lateBerserk) {
            w.hasHero[0] = true;
            f.heroes[0] = &w.heroes[0];
            for (int k = 0; k < 2; ++k)
                for (int sk = 14; sk <= 17; ++sk)
                    if (w.heroes[k].secSkill[sk] < 0 || w.heroes[k].secSkill[sk] > 3) w.heroes[k].secSkill[sk] = 3;
        }
        // cov25 (its own stream): one late action in two is the acting stack's step to a free neighbouring hex
        // of its row. checkWin's autoResolveCombat before it may leave both sides standing (it draws its own luck);
        // the one after the move may end the battle (processNextAction's move arm, GOG 0x479135 / 0x479142).
        if (lateAction && rm() % 2 == 0) {
            const BattleStack& st = b.At(cur);
            const int32_t at = st.position;
            const int32_t to = at + (rm() % 2 ? 1 : -1);
            bool free = at >= 0 && at < kHexCount && to >= 0 && to < kHexCount && to % 17 != 0 && to % 17 != 16 &&
                        at / 17 == to / 17 && !(st.info.flags & kDoubleWide) && f.obstacleBits[size_t(to)] == 0;
            for (int sd = 0; sd < 2 && free; ++sd)
                for (int32_t j = 0; j < b.stackCount[size_t(sd)] && free; ++j) {
                    const BattleStack& o = b.stacks[size_t(sd)][size_t(j)];
                    if (o.position == to || ((o.info.flags & kDoubleWide) && (o.position - 1 == to || o.position + 1 == to)))
                        free = false;
                }
            if (free) {
                b.nextAction = 2;
                b.nextActionExtra = -1;
                b.nextActionGridIndex = to;
                b.At(cur).spellDuration[kSpellBinding] = 0;
                ++lateMoves;
            }
        }
        // OORR3-1 (its own stream): a peer's CCombatMainMsg is copied into m_nextAction* unchecked, so a non-original
        // client can order a move to a hex outside 0..186 (army::simpleMove GOG 0x445950: the targets cleared, then
        // `jl` / `cmp edi,0BBh` -> block 0x44596f returns 0): a Walk to 187, -1 or 500, or a move-then-attack whose
        // move hex (+0x40) is 187 or 500 and whose attack hex is a random one.
        if (op == 2 && !row150 && roff() % 10 == 0) {
            static const int32_t kOffHexes[] = {187, -1, 500, -2, 0x7fffffff};
            if (roff() % 2) {
                b.nextAction = 2;
                b.nextActionExtra = -1;
                b.nextActionGridIndex = kOffHexes[roff() % 5];
                ++offWalks;
            } else {
                b.nextAction = 6;
                b.nextActionExtra = roff() % 2 ? 187 : 500;
                b.nextActionGridIndex = int32_t(roff() % kHexCount);
                ++offWalkAttacks;
            }
        }
        // cov23: a late action's battle has the army groups (doVictory's updateArmyGroup reads them without a null
        // test, so ours refuses the end without them): its end runs on both sides (processNextAction 0x478fbb /
        // 0x478fc8). The draws stay as they were.
        if (lateAction || lateBerserk || mainEnd) groups = true;
        withGroups += groups;
        for (int k = 0; k < 2; ++k) {
            b.hasArmyGroup[size_t(k)] = groups;
            b.angelicAlliance[size_t(k)] = uint8_t(r() % 4 == 0);
            for (int q = 0; q < 7; ++q) {
                b.armyGroupTypes[size_t(k)][size_t(q)] = r() % 3 ? -1 : int32_t(r() % 145);
                b.armyGroupCounts[size_t(k)][size_t(q)] = int32_t(r() % 50);
            }
            b.playerIds[size_t(k)] = int32_t(owner);
        }
        if (rs() % 2) b.playerIds[size_t(rs() % 2)] = int32_t(rs() % 8);  // a surrender pays another player
        // A human side (op 1, 3): the owner is a human player; the defender sometimes has no player (monsters). A
        // quick combat leaves its stacks to the computer but asks the human (auto retreat, buying the army free);
        // a commanded battle has the human's turns chosen as in a visible battle (clicks and buttons).
        const bool humanBattle = (op == 1 || op == 3) && rh() % 2 == 0;
        const bool commanded = humanBattle && rh() % 3 != 0;
        DialogAnswers answers;
        CombatOptions options;
        int32_t autoCombat = 1;
        if (humanBattle) {
            ++humanBattles;
            commandedBattles += commanded;
            uint8_t* pe = s.Game() + kPlayers + owner * kPlayerSize;
            pe[0xe2] = 1;
            pe[0xe1] = 0;  // not the local human: doVictory's results window is another test's
            if (rh() % 2) b.playerIds[1] = -1;
            for (int k = 0; k < 2; ++k) b.notAi[size_t(k)] = uint8_t(b.playerIds[size_t(k)] == owner);
            b.autoRetreat = uint8_t(rh() % 2);
            for (int k = 0; k < 6; ++k) answers.answers.push_back(uint8_t(rh() % 2));
            if (!commanded && rh() % 2) {  // the human is losing: the computer playing for it gives up (prompts)
                const int32_t weak = b.notAi[1] && rh() % 2 ? 1 : 0;
                for (int32_t j = 0; j < b.stackCount[size_t(weak)]; ++j)
                    if (rh() % 4) b.stacks[size_t(weak)][size_t(j)].count = 1;
            }
            if (commanded) {
                options.autoCreatures = int32_t(rh() % 2);
                options.autoSpells = int32_t(rh() % 2);
                options.catapult = int32_t(rh() % 2);
                options.ballista = int32_t(rh() % 2);
                options.firstAidTent = int32_t(rh() % 2);
                autoCombat = int32_t(rh() % 4 == 0);
            }
        }
        if (op == 2 && rs() % 8 == 0) {  // retreat or surrender (the cost in nextActionExtra)
            b.nextAction = int32_t(4 + rs() % 2);
            b.nextActionExtra = int32_t(rs() % 5000);
            // cov23 (its own stream): now and then a hero of the battle wears the Shackles of War: the retreat or the
            // surrender is refused with its message (processNextAction 0x4795b6 / 0x479602 for the surrender); the
            // image's normalDialog is trapped as in the human battles.
            if (rx() % 2) {
                const int k = int(rx() % 2);
                if (w.hasHero[k]) {
                    w.heroes[k].bodyArtifacts[9] = {0x7d, -1};
                    shackles = true;
                    ++shackled;
                }
            }
        }
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < kStacksPerSide; ++i) b.stacks[size_t(k)][size_t(i)].slotIndex = int32_t(r() % 8);
        // uitest19: the berserked stack's battle is made close (both army groups alike) and one side keeps a stack
        // the auto-resolution leaves alone (a summoned one: no group slot). The first checkWin may then leave both
        // sides standing (that side lost but keeps it) and the second end the battle (the other side lost).
        // (The groups are not empty: aiAutoCombat divides by the army's value.)
        if (lateBerserk) {
            const int32_t scale = int32_t(80 + rwin() % 100);  // the defender's share: some fights come out even
            for (int q = 0; q < 7; ++q) {
                if (q == 0 || rwin() % 2) {
                    b.armyGroupTypes[0][size_t(q)] = int32_t(rwin() % 112);  // the towns' creatures
                    b.armyGroupCounts[0][size_t(q)] = int32_t(1 + rwin() % 30);
                }
                b.armyGroupTypes[1][size_t(q)] = b.armyGroupTypes[0][size_t(q)];
                b.armyGroupCounts[1][size_t(q)] = b.armyGroupCounts[0][size_t(q)] * scale / 100;
            }
            // Every stack on a slot of its group (a slot 7 reads the next copy's field: such a stack never dies), the
            // slots past the side's stacks empty (combatIsOver looks at all 20).
            for (int sd = 0; sd < 2; ++sd)
                for (int i = 0; i < kStacksPerSide; ++i) {
                    BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                    st.slotIndex = int32_t(i % 7);
                    if (i >= b.stackCount[size_t(sd)]) st.type = -1;  // the slots past the side's stacks: empty
                }
            const int k = int(rwin() % 2);
            if (b.stackCount[size_t(k)] > 0) b.stacks[size_t(k)][size_t(rwin() % uint32_t(b.stackCount[size_t(k)]))].slotIndex = -1;
        }
        // The luck and morale world: the players' towns (built2 +0x158) and the defending town.
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = mapKind;
        for (int t = 0; t < kTownCount; ++t) {
            TownBuildings tb;
            tb.type = towns[t * kPlayerSize + 4];
            std::memcpy(tb.built2, &full[t], 8);
            lw.towns.push_back(tb);
        }
        for (int p = 0; p < 8; ++p) {
            const uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            lw.players[size_t(p)].townsCount = int8_t(pe[0x3e]);
            for (int t = 0; t < 48; ++t) lw.players[size_t(p)].towns[t] = int8_t(pe[0x40 + t]);
        }
        if (wipeOther)
            for (BattleStack& gone : b.stacks[size_t(1 - cur.side)])
                if (gone.type != -1) {
                    gone.count = 0;
                    gone.info.flags |= kStackGone;
                }
        std::mt19937 rf(uint32_t(it) * 7841u + 0x79deu);
        const bool fidgets = rf() % 4 == 0;
        if (fidgets) {
            ++fidgetBattles;
            for (auto& side : b.stacks)
                for (BattleStack& st : side)
                    if (rf() % 3 == 0) st.animation = h3::combat::kSeqFidget;
        }
        WriteWorld(s, w);
        TownBuildings defendingTown;
        if (f.hasTown) {
            defendingTown.type = f.townType;
            std::memcpy(defendingTown.built, &f.townBuilt, 8);
            std::memcpy(defendingTown.built2, &full[defending], 8);
            lw.towns[size_t(defending)] = defendingTown;
        }
        if (f.hasTown) {
            std::memcpy(towns + defending * kPlayerSize, w.town.data(), std::min<size_t>(w.town.size(), kPlayerSize));
            std::memcpy(towns + defending * kPlayerSize + 0x158, &full[defending], 8);
            Put32(s.cm + ca::kCmTown, uint32_t(uintptr_t(towns + defending * kPlayerSize)));
        }
        // The army groups (types at +0, counts at +0x1c) and the Eagle Eye sets.
        uint8_t* group[2] = {ImageNew(0x38), ImageNew(0x38)};
        for (int k = 0; k < 2; ++k) {
            Put32(s.cm + kCmArmyGroups + 4 * k, 0);
            if (w.b.hasArmyGroup[size_t(k)]) {
                for (int q = 0; q < 7; ++q) {
                    Put32(group[k] + 4 * q, uint32_t(w.b.armyGroupTypes[size_t(k)][size_t(q)]));
                    Put32(group[k] + 0x1c + 4 * q, uint32_t(w.b.armyGroupCounts[size_t(k)][size_t(q)]));
                }
                Put32(s.cm + kCmArmyGroups + 4 * k, uint32_t(uintptr_t(group[k])));
            }
            ref::CallThis<void*>(kSetCtor, Vp(s.cm + 0x545c + 0x10 * k));
        }
        Put32(s.cm + kCmAutoCombat, uint32_t(autoCombat));
        s.cm[0x1402f] = b.autoRetreat;
        std::unique_ptr<human_stand::Patches> humanPatches;
        if (humanBattle) {
            humanPatches = std::make_unique<human_stand::Patches>();
            human_stand::Patches::Script(answers.answers);
            human_stand::WriteOptions(options);
            *goSoloG = 1;
        } else if (shackles) {  // only the image's dialogs trapped (cov23)
            humanPatches = std::make_unique<human_stand::Patches>();
            human_stand::Patches::Script(answers.answers);
        }
        for (int k = 0; k < 2; ++k) Put32(s.cm + kCmSprites + 4 * k, uint32_t(uintptr_t(sprites[k])));
        uint8_t* obs = ImageNew(0x18 * b.obstacles.size());
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        std::vector<std::vector<uint8_t>> obstacleInfos(b.obstacles.size());
        if (spellObstacles)  // the whole records: DEF stand-ins, the shapes (count +6, offsets +8), the countdown
            for (size_t k = 0; k < b.obstacles.size(); ++k) {
                const Battle::Obstacle& o = b.obstacles[k];
                obstacleInfos[k].assign(8 + o.cells.size() + 4, 0);
                obstacleInfos[k][6] = uint8_t(o.cells.size());
                std::memcpy(obstacleInfos[k].data() + 8, o.cells.data(), o.cells.size());
                obstacleDefs[k].released = 0;
                uint8_t* e = obs + k * 0x18;
                Put32(e, uint32_t(uintptr_t(&obstacleDefs[k])));
                Put32(e + 4, uint32_t(uintptr_t(obstacleInfos[k].data())));
                e[8] = o.anchor;
                e[9] = uint8_t(o.ownerSide);
                Put32(e + 0x10, uint32_t(o.duration));
                Put32(e + 0x14, uint32_t(o.dispelEffect));
            }
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18 * b.obstacles.size())));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18 * b.obstacles.size())));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        if (fidgets) ours.b.view = &fidgetView;
        ours.b.autoCombat = autoCombat;
        ours.b.options = options;
        CombatContext c = s.Context(ours.b.field, mapKind);
        c.now = kNowSentinel;
        CombatSearch q;
        LoopInputs in;
        in.heroes = {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        in.search = &q;
        in.retreat = &rw;
        in.path = &pk;
        in.ballistics = &s.db.ballistics;
        in.now = 0;
        in.surrenderCost = int32_t(0x5ec0ffee);
        *costVar = in.surrenderCost;
        in.luckWorld = &lw;
        in.town = f.hasTown ? &defendingTown : nullptr;
        AiTown aiTown{f.townBuilt};  // autoResolveCombat after round 30 (no map cell: +0x53bc is 0)
        in.aiTown = f.hasTown ? &aiTown : nullptr;
        LoopCounters counters;
        in.trace = &counters;
        std::array<int32_t, 8> gold{};
        for (int p = 0; p < 8; ++p) gold[size_t(p)] = int32_t(U32At(s.Game() + kPlayers + p * kPlayerSize + 0xb4));
        in.gold = &gold;
        if (humanBattle || shackles) in.answers = &answers;
        // The end of the battle's inputs.
        h3::game::HeroWorld hw;
        hw.mapKind = mapKind;
        h3::game::HeroLevelWorld lev;
        lev.tables = &s.tables;
        lev.constants = &levelConsts;
        lev.world = &hw;
        lev.bannedSkills = banned.data();
        std::memcpy(lev.terrain, At<void>(ref::Addr{0x6818b0, 0x6808b8}), sizeof lev.terrain);
        lev.rng = &rng;
        lev.lastSeed = *seedG;
        OutsideSetup::Read(s, lev);
        BattleEndInputs end;
        end.heroes = in.heroes;
        end.level = &lev;
        end.heroWorld = &hw;
        end.world = &lw;
        *retreatedG = 0;
        *surrenderedG = 0;
        const std::vector<uint8_t> snapshot = Snapshot(s);
        Seed(rng, r());
        const int stepLimit = op == 3 ? 60 : 1;
        if (op == 3) ++battles;
        if (op == 2) ++explicitActions;
        int done = 0;
        for (int step = 0; step < stepLimit; ++step) {
            const uint32_t state = rng.State();
            const int autoBefore = counters.autoResolved;
            LoopTrace tr;
            std::optional<LoopStep> o;
            const int32_t action = ours.b.nextAction;
            const bool placing = op != 0 && ours.b.tacticsPhase != 0;
            human_stand::HumanTurn turn;
            if (commanded && ours.b.nextAction == 0 &&
                !human_stand::ChooseHumanTurn(rh, ours.b, in, pk, c, rng, turn, humanTurns)) {
                ++refused;
                ++humanRefused;
                break;
            }
            if (op == 0) {
                if (ResetBattleRound(ours.b, c, rng, &tr)) o = LoopStep::Continue;
            } else if (op == 2) {
                o = ProcessNextAction(ours.b, false, in, c, rng, &tr);
            } else if (turn.endPlacement) {
                o = LoopStep::Continue;  // the placement ended: the next stack's turn is the next step
            } else {
                o = CombatMain(ours.b, in, c, rng, &tr);
            }
            int32_t imageResult = 1;
            bool imageDone = false;
            std::optional<BattleResult> finished;
            bool finishedRan = false;
            if (row150 && op == 2) {  // BT-Q8-2: the image under the fault guard; ours refuses where it faults
                ref::CallCdecl<void>(ca::kSrand, state);
                uint8_t m[0x20] = {};
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { imageResult = ref::CallThis<int32_t>(kNextAction, Vp(s.cm), Vp(m), int32_t(0)); });
                ++row150Cases;
                row150Faults += fault != 0;
                // A retreat or a surrender (the action changed after the type was set) ends the battle inside
                // processNextAction: checkWin's doVictory names the casualties. Ours does that in FinishBattle (run
                // here only when the image faulted: otherwise its refusals, the stand's missing army groups among
                // them, count as the end refusals below).
                const std::string where = h3::refusal::FirstText();
                bool oursRefused = !o;
                if (fault && o && *o == LoopStep::Over) {
                    ++over;
                    finished = FinishBattle(ours.b, end, c);
                    finishedRan = true;
                    oursRefused = !finished;
                }
                // Where the image faults ours refuses. Where it ran on and ours refused, ours' processNextAction ran on
                // into the next stack's AI turn and the auto-resolve, whose refusals in this stand (slots, army
                // groups) have nothing to do with the type: counted as refused, not compared.
                row150StandEnds += !fault && oursRefused;
                if (fault)
                    result.Check(oursRefused, "it " + Str(it) + " type 150 action " + Str(action) + ": image fault " +
                                 Str(int(fault != 0)) + ", ours refused " + Str(int(oursRefused)) + " (" +
                                 where + ")");
                if (fault || oursRefused) {
                    ++refused;
                    break;  // the image's state after its fault is not compared
                }
                imageDone = true;
            }
            if (!o) {
                berserkRefused += lateBerserk && step == 0;
                ++refused;
                ++refusedBy[op];
                refusedFirst += step == 0;
                fidgetRefused += fidgets && step == 0;
                break;
            }
            if (*o == LoopStep::Over && !finishedRan) {
                ++over;
                finished = FinishBattle(ours.b, end, c);
                if (!finished) {
                    ++endRefused;
                    break;
                }
            }
            if (!imageDone) ref::CallCdecl<void>(ca::kSrand, state);
            if (!turn.inputs.empty()) {
                *goSoloG = 0;
                human_stand::ReplayHumanTurn(s, turn);
                *goSoloG = 1;
            }
            uint8_t msg[0x20] = {};
            int32_t i = 1;
            if (op == 0) ref::CallThis<void>(kResetRound, Vp(s.cm));
            else if (op == 2) i = imageDone ? imageResult : ref::CallThis<int32_t>(kNextAction, Vp(s.cm), Vp(msg), int32_t(0));
            else if (!turn.endPlacement) i = ref::CallThis<int32_t>(kMain, Vp(s.cm), Vp(msg));
            if (lateBerserk && step == 0) {
                ++berserkSteps;
                berserkEnds += i == 2 && tr.berserk && tr.action == 0;  // the checkWin after goBerserk
                if (std::getenv("H3_U19")) {
                    int alive[2] = {};
                    for (int sd = 0; sd < 2; ++sd)
                        for (int k = 0; k < kStacksPerSide; ++k) {
                            const BattleStack& st = ours.b.stacks[size_t(sd)][size_t(k)];
                            alive[sd] += st.type != -1 && !(st.info.flags & (kStackGone | kSiegeWeapon));
                        }
                    std::printf("    u19 it %d: main %d, ours %d, alive %d/%d, berserk %d, action %d, auto %d\n", it, i,
                                int(*o), alive[0], alive[1], tr.berserk, tr.action, counters.autoResolved);
                }
            }
            // The times the image read: resetCycleTimers (ours ran with now 0) and the stacks it created.
            const uint32_t imageNow = U32At(s.cm + 0x53fc);
            if (tr.cycleTimers || ours.b.heroFidgetTime[0] == kNowSentinel) ours.b.heroFidgetTime = {imageNow, U32At(s.cm + 0x5400)};
            for (int sd = 0; sd < 2; ++sd)
                for (int k = 0; k < kStacksPerSide; ++k) {
                    BattleStack& st = ours.b.stacks[size_t(sd)][size_t(k)];
                    if (st.lastAnimationTime == kNowSentinel) {
                        st.lastAnimationTime = U32At(s.Stack(sd, k) + 0xfc);
                    } else if (tr.cycleTimers && k < ours.b.stackCount[size_t(sd)] && Fidget(st) > 51) {
                        st.lastAnimationTime += imageNow;
                        ++fidgeting;
                    }
                }
            const std::string where = "it " + Str(it) + " op " + Str(int(op)) + " step " + Str(step) + " action " +
                                      Str(action) + "/" + Str(tr.action);
            // processNextAction returns 2 when the action ended the battle, but 1 when its checkWin before the action
            // did (GOG 0x478fbb..0x479d8c: the executive then consumes the terminate message; re/notes/cov25-logic.md).
            // So does main when it hands over to processNextAction and that checkWin ends the battle (after round 30:
            // a third auto-resolution after main's own one or two, the berserked stack's order never carried out;
            // uitest19).
            const bool nextActionEnded = (op == 1 || op == 3) && tr.action == 0 &&
                                         counters.autoResolved - autoBefore > (tr.berserk ? 2 : 1);
            const int expected = !finished ? 1 : (op == 2 && tr.action == 0) || nextActionEnded ? 1 : 2;
            result.Check(i == expected, where + ": " + Str(i));
            std::string d = DiffWorld(s, ours, snapshot, [&ours, kCmAutoCombat](uint8_t* e) {
                Put32(e + kCmAutoCombat, uint32_t(ours.b.autoCombat));
                e[0x1402f] = ours.b.autoRetreat;
            });
            if (humanBattle || shackles) {
                dialogs.Check(int(answers.shown.size()) == human_stand::Patches::Dialogs(),
                              where + " dialogs " + Str(int(answers.shown.size())) + "/" +
                                  Str(human_stand::Patches::Dialogs()));
                for (int32_t id : answers.shown) {
                    prompts[0] += id == kTextRetreatOverwhelmed;
                    prompts[1] += id == kTextSaveArmyPrompt;
                }
                answers.shown.clear();
                human_stand::Patches::Script(std::vector<uint8_t>(answers.answers.begin() + ptrdiff_t(answers.next),
                                                                  answers.answers.end()));
            }
            if (finished) {
                ++ended;
                for (int k = 0; k < 2; ++k)
                    for (int q = 0; q < 7 && ours.b.hasArmyGroup[size_t(k)]; ++q)
                        if (int32_t(U32At(group[k] + 4 * q)) != ours.b.armyGroupTypes[size_t(k)][size_t(q)] ||
                            int32_t(U32At(group[k] + 0x1c + 4 * q)) != ours.b.armyGroupCounts[size_t(k)][size_t(q)])
                            d += "group" + Str(k) + " ";
                if (*retreatedG != uint8_t(end.retreated) || *surrenderedG != uint8_t(end.surrendered) ||
                    *seedG != lev.lastSeed || U32At(msg) != 0x4000)
                    d += "end globals ";
            }
            for (int p = 0; p < 8; ++p)
                if (int32_t(U32At(s.Game() + kPlayers + p * kPlayerSize + 0xb4)) != gold[size_t(p)]) d += "gold" + Str(p) + " ";
            if (spellObstacles)  // the obstacle vector by content: the DEF released (removeObstacle), the countdown
                for (size_t k = 0; k < ours.b.obstacles.size() && k < b.obstacles.size(); ++k) {
                    const uint8_t* e = obs + k * 0x18;
                    const Battle::Obstacle& o = ours.b.obstacles[k];
                    if ((U32At(e) != 0) != o.present || int32_t(U32At(e + 0x10)) != o.duration ||
                        obstacleDefs[k].released != (o.present ? 0 : 1))
                        d += "obstacle" + Str(int64_t(k)) + " ";
                    obstaclesRemoved += !o.present;
                }
            surrenders += tr.action == 5;
            world.Check(d.empty(), where + " world: " + d);
            rngs.Check(SameRng(rng), where + " rng");
            cost.Check(*costVar == in.surrenderCost, where + " g_surrenderCost " + Str(*costVar) + "/" +
                                                         Str(in.surrenderCost));
            ++steps;
            tacticsSteps += placing;
            ++done;
            if (op != 0) ++actions[size_t(tr.action >= 0 && tr.action <= 12 ? tr.action : 0)];
            towerTurns += step == 0 && towerTurn;
            if (op == 2 && action == 10 && w.b.At(cur).type == 0x33)
                for (int k = 0; k < kStacksPerSide; ++k)
                    demonsRaised += ours.b.stacks[size_t(cur.side)][size_t(k)].type == 0x30 &&
                                    w.b.stacks[size_t(cur.side)][size_t(k)].type != 0x30;
            if (op == 0) ++resets;
            roundsReset += tr.roundsReset;
            placementEnded += tr.placementEnded;
            timers += tr.cycleTimers;
            berserk += tr.berserk;
            automated += tr.automated;
            retreatChecks += tr.retreatChecks;
            if (!d.empty() || finished) break;
        }
        if (done > longest) longest = done;
        autoResolved += counters.autoResolved;
    }
    *pfSlot = savedPf;
    *advSlot = savedAdv;
    *costVar = savedCost;
    *goSoloG = uint8_t(savedEnd[0]);
    *soundSlot = savedEnd[1];
    *mouseSlot = savedEnd[2];
    *seedG = savedEnd[3];
    Put32(At<uint8_t>(ref::Addr{0x6977d4, 0x6967f4}), savedEnd[4]);
    std::memcpy(combatOptions, savedOptions.data(), savedOptions.size());
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::memcpy(s.Game() + kVictory, savedGame.data(), savedGame.size());
    Put32(s.Game() + kTowns, savedTowns);
    std::printf("  resetRound with spell obstacles %d (removed %d), expiring clones %d, actions after round 30 %d\n",
                obstacleRounds, obstaclesRemoved, clonesExpiring, lateActions);
    std::printf("  battles hidden with fidgeting stacks %d (stopped by a reset in the image %d, refused at the first step "
                "%d)\n", fidgetBattles, g_extents, fidgetRefused);
    // The stand refuses a part of the first steps (slots, army groups): not more of these than of the others.
    CHECK(g_extents > 20 && fidgetRefused * test::Cases(1600) * 2 < refusedFirst * fidgetBattles * 3);
    std::printf("  cov25: late moves %d\n", lateMoves);
    std::printf("  OORR3-1: given moves to a hex outside 0..186 %d, move-then-attacks with such a move hex %d\n", offWalks,
                offWalkAttacks);
    CHECK(offWalks > 0 && offWalkAttacks > 0);
    std::printf("  uitest19: main steps with the other side gone %d, berserked stacks after round 30 %d (first steps "
                "%d, ended after goBerserk %d, refused %d)\n", mainEnds, lateBerserks, berserkSteps, berserkEnds, berserkRefused);
    std::printf("  waits / defends / catapult shots of a type past the table (cov23) %d, retreats or surrenders under the "
                "Shackles of War %d\n", pastTable, shackled);
    std::printf("  catapult turns against walls above 100 hit points (OU-3) %d\n", strongWallTurns);
    CHECK(strongWallTurns > 0);
    std::printf("  waits / defends / strikes (%d) with a type-150 stack (BT-Q8-2) %d, the image faulted %d (ours refused "
                "alike), ours refused later (not compared) %d\n", row150Strikes, row150Cases, row150Faults, row150StandEnds);
    CHECK(row150Faults > 0);
    std::printf("  steps %d (resetRound %d, given actions %d, battles %d, longest %d), over %d, refused %d\n", steps,
                resets, explicitActions, battles, longest, over, refused);
    std::printf("  with army groups %d; battles ended %d (refused at the end %d); arrow tower turns %d; demons raised "
                "%d; auto-resolved %d\n", withGroups, ended, endRefused, towerTurns, demonsRaised, autoResolved);
    std::printf("  refused by op: resetRound %d, main %d, given %d, battle %d (at the first step %d)\n", refusedBy[0],
                refusedBy[1], refusedBy[2], refusedBy[3], refusedFirst);
    std::printf("  actions:");
    for (int k = 1; k <= 12; ++k) std::printf(" %d:%d", k, actions[k]);
    std::printf("\n  rounds reset %d (placement ended %d), cycle timers %d (stacks %d), berserk %d, automated %d, "
                "retreat checks %d\n", roundsReset, placementEnded, timers, fidgeting, berserk, automated,
                retreatChecks);
    for (const Counter* k : {&result, &world, &rngs, &cost}) CHECK_EQ(k->bad, 0);
    std::printf("  placement turns %d (steps in the tactics phase %d), surrenders %d\n", tacticsRuns, tacticsSteps,
                surrenders);
    std::printf("  human battles %d (commanded %d, refused %d): turns %d, clicks %d, buttons %d, placements ended %d, "
                "auto combat on %d, fallbacks %d; prompts: overwhelmed %d, buy the army %d\n", humanBattles,
                commandedBattles, humanRefused, humanTurns.turns, humanTurns.clicks, humanTurns.buttons,
                humanTurns.endPlacements, humanTurns.autoOn, humanTurns.fallbacks, prompts[0], prompts[1]);
    std::printf("  human commands:");
    for (int k = 0; k <= 22; ++k)
        if (humanTurns.commands[k]) std::printf(" %d:%d", k, humanTurns.commands[k]);
    std::printf("\n");
    CHECK_EQ(dialogs.bad, 0);
    if (!g_bias) {  // the counts of rare events: of the plain generator only (Diff_Combat*_Biased reruns)
    CHECK(humanBattles > 0 && humanTurns.clicks > 0 && humanTurns.endPlacements > 0 && humanTurns.autoOn > 0);
    CHECK(tacticsSteps > 0);
    CHECK(resets > 0 && battles > 0 && longest >= 5 && roundsReset > 0 && placementEnded > 0 && autoResolved > 0);
    CHECK(timers > 0 && fidgeting > 0 && retreatChecks > 0 && ended > 0 && towerTurns > 0 && demonsRaised > 0);
    for (int k : {1, 2, 3, 6, 7, 8, 9, 10, 11, 12}) CHECK(actions[k] > 0);
    }
}
