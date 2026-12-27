// Diff tests of the combat AI's values, targets, melee and shooter actions (h3/combat/ai_values, ai_targets,
// ai_melee, ai_order) on the shared stand (combat_stand.h).
#include "difftest/combat_stand.h"
#include "h3/combat/battle_loop.h"
#include "h3/core/refusal.h"

using namespace combat_stand;

// The combat AI's measures (h3/combat/ai_values): valueOfLuckAndMorale and its two users; the stacks' hit points,
// unit, total and loss combat values and the sides' totals; type_AI_combat_parameters built by its constructor in the
// image and compared; simulateAttack, both getSimpleAttackEffect, getRangedAttackValue and getExchangeEffect with the
// image's parameters (simulated on and off), at random difficulties.
TEST(Diff_CombatAi_Values) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const ref::Addr kValueOfLuckAndMorale = {0x4354a0, 0x435d50}, kAiMorale = {0x435480, 0x435d30},
                    kAiLuck = {0x4355b0, 0x435e60};
    const ref::Addr kHitPoints = {0x442da0, 0x443620}, kUnitValue = {0x442770, 0x442ff0},
                    kTotalValue = {0x442b80, 0x443400}, kLossValue = {0x442cf0, 0x443570},
                    kSideValue = {0x41ec40, 0x41eb70};
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0}, kSimulateAttack = {0x435600, 0x435eb0},
                    kSimpleEffect = {0x4357e0, 0x436090}, kSimpleEffect2 = {0x4358c0, 0x436170},
                    kRangedValue = {0x435900, 0x4361b0}, kExchange = {0x435a10, 0x4362c0};
    constexpr uint32_t kGameDifficulty = 0x1f6d8;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    std::mt19937 r(4444);
    Counter luck, values, params, effects;
    int refused = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        const int32_t v = int32_t(r() % 11) - 5, ch = int32_t(r() % 11) - 5;
        const double good = double(int32_t(r() % 200) - 100) / 1000.0, bad = double(int32_t(r() % 200) - 100) / 1000.0;
        const double i1 = ref::CallFast<double>(kValueOfLuckAndMorale, v, ch, good, bad);  // fastcall
        const double i2 = ref::CallFast<double>(kAiMorale, v, ch), i3 = ref::CallFast<double>(kAiLuck, v, ch);
        const double o1 = ValueOfLuckAndMorale(v, ch, good, bad), o2 = AiValueOfMorale(v, ch), o3 = AiValueOfLuck(v, ch);
        luck.Check(std::memcmp(&i1, &o1, 8) == 0 && std::memcmp(&i2, &o2, 8) == 0 && std::memcmp(&i3, &o3, 8) == 0,
                   "value " + Str(v) + " change " + Str(ch));

        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        for (int k = 0; k < 2; ++k) w.heroes[k].secSkill[20] = int8_t(r() % 4);  // Artillery
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const StackRef a = PickStack(r, b), e = PickStack(r, b);
        if (a.Null() || e.Null()) continue;
        uint8_t* ia = s.Stack(a.side, a.index);
        uint8_t* ie = s.Stack(e.side, e.index);
        const int32_t la = int32_t(r() % 30) - 10, ld = int32_t(r() % 30) - 10;
        const bool ranged = r() % 2, sim = r() % 2, kills = r() % 2;
        const int32_t damage = int32_t(r() % 500);
        // The stacks' values.
        {
            const std::optional<double> uv = UnitCombatValue(b, a, la, ld, ranged, c);
            const std::optional<int32_t> tv = StackCombatValue(b, a, la, ld, c);
            const std::optional<int32_t> lv = LossCombatValue(b, a, la, ld, ranged, damage, kills, c);
            const std::optional<int32_t> sv = SideCombatValue(b, a.side, la, ld, kills, c);
            if (!uv || !tv || !lv || !sv) {
                ++refused;
                continue;
            }
            const int32_t ihp = ref::CallThis<int32_t>(kHitPoints, Vp(ia), uint32_t(sim));
            const double iuv = ref::CallThis<double>(kUnitValue, Vp(ia), la, ld, uint32_t(ranged), uint32_t(0));
            const int32_t itv = ref::CallThis<int32_t>(kTotalValue, Vp(ia), la, ld);
            const int32_t ilv =
                ref::CallThis<int32_t>(kLossValue, Vp(ia), la, ld, uint32_t(ranged), damage, uint32_t(kills));
            const int32_t isv = ref::CallThis<int32_t>(kSideValue, Vp(s.cm), int32_t(a.side), la, ld, uint32_t(kills));
            values.Check(ihp == StackHitPoints(b.At(a), sim) && std::memcmp(&iuv, &*uv, 8) == 0 && itv == *tv && ilv == *lv && isv == *sv,
                         "stack " + Str(int(a.side)) + "/" + Str(int(a.index)) + ": hp " + Str(ihp) + "/" +
                             Str(StackHitPoints(b.At(a), sim)) + " unit " + std::to_string(iuv) + "/" +
                             std::to_string(*uv) + " total " + Str(itv) + "/" + Str(*tv) + " loss " + Str(ilv) + "/" +
                             Str(*lv) + " side " + Str(isv) + "/" + Str(*sv));
        }
        // The parameters.
        const int32_t side = int32_t(r() % 2);
        const std::optional<AiParams> p = MakeAiParams(b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        const bool same = int32_t(U32At(ip)) == p->lowestAttack && int32_t(U32At(ip + 4)) == p->lowestDefense &&
                          ip[8] == p->killsOnly && ip[9] == p->simulated &&
                          int32_t(U32At(ip + 0xc)) == p->friendlyValue && int32_t(U32At(ip + 0x10)) == p->enemyValue &&
                          int32_t(U32At(ip + 0x14)) == p->awakeFriendlyValue &&
                          int32_t(U32At(ip + 0x18)) == p->awakeEnemyValue &&
                          int32_t(U32At(ip + 0x1c)) == p->roundsLeft && int32_t(U32At(ip + 0x20)) == p->ourGroup &&
                          int32_t(U32At(ip + 0x24)) == p->enemyGroup;
        params.Check(same, "side " + Str(side) + ": rounds " + Str(int32_t(U32At(ip + 0x1c))) + "/" +
                               Str(p->roundsLeft) + " friendly " + Str(int32_t(U32At(ip + 0xc))) + "/" +
                               Str(p->friendlyValue) + " kills " + Str(ip[8]) + "/" + Str(p->killsOnly));
        AiParams q = *p;
        q.simulated = uint8_t(sim);
        ip[9] = q.simulated;
        // The exchanges.
        const int32_t distance = int32_t(r() % 12);
        int32_t ourHits = int32_t(r() % 2000), enemyHits = int32_t(r() % 2000);
        int32_t iOur = ourHits, iEnemy = enemyHits;
        if (!SimulateAttack(b, q, a, ourHits, e, enemyHits, ranged, distance, difficulty, c)) {
            ++refused;
            continue;
        }
        const int32_t ourTotal = int32_t(r() % 3000), enemyTotal = int32_t(r() % 3000);
        const std::optional<int32_t> se = SimpleAttackEffect(b, q, a, ourTotal, e, enemyTotal, ranged, distance, difficulty, c);
        const std::optional<int32_t> se2 = SimpleAttackEffect(b, q, a, e, ranged, distance, difficulty, c);
        const std::optional<int32_t> rv = RangedAttackValue(b, q, a, e, difficulty, c);
        const std::optional<int32_t> ex = ExchangeEffect(b, q, a, e, distance, difficulty, c);
        if (!se || !se2 || !rv || !ex) {
            ++refused;
            continue;
        }
        ref::CallThis<void>(kSimulateAttack, Vp(ip), Vp(ia), &iOur, Vp(ie), &iEnemy, uint32_t(ranged), distance);
        const int32_t ise = ref::CallThis<int32_t>(kSimpleEffect, Vp(ip), Vp(ia), ourTotal, Vp(ie), enemyTotal,
                                                   uint32_t(ranged), distance);
        const int32_t ise2 = ref::CallThis<int32_t>(kSimpleEffect2, Vp(ip), Vp(ia), Vp(ie), uint32_t(ranged), distance);
        const int32_t irv = ref::CallThis<int32_t>(kRangedValue, Vp(ip), Vp(ia), Vp(ie));
        const int32_t iex = ref::CallThis<int32_t>(kExchange, Vp(ip), Vp(ia), Vp(ie), distance);
        effects.Check(iOur == ourHits && iEnemy == enemyHits && ise == *se && ise2 == *se2 && irv == *rv && iex == *ex,
                      "stacks " + Str(int(a.side)) + "/" + Str(int(a.index)) + " vs " + Str(int(e.side)) + "/" +
                          Str(int(e.index)) + ": hits " + Str(iOur) + "," + Str(iEnemy) + "/" + Str(ourHits) + "," +
                          Str(enemyHits) + " simple " + Str(ise) + "/" + Str(*se) + " " + Str(ise2) + "/" + Str(*se2) +
                          " ranged " + Str(irv) + "/" + Str(*rv) + " exchange " + Str(iex) + "/" + Str(*ex));
    }
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  luck/morale %d, stack values %d, parameters %d, exchanges %d, refused %d\n", luck.runs, values.runs,
                params.runs, effects.runs, refused);
    for (const Counter* k : {&luck, &values, &params, &effects}) CHECK_EQ(k->bad, 0);
}

// combatManager::findMoveOrder (h3/combat/ai_order): the keys, VC6's std::sort with its order of equal keys, the side
// alternation and the ranks, with the returned vector read back from the image. Many equal speeds (a few speed values)
// make the ties common; done, waiting, blind and stoned stacks and the waiting phase vary the keys.
TEST(Diff_CombatAi_MoveOrder) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const ref::Addr kFindMoveOrder = {0x41f2c0, 0x41f1f0};  // thiscall cm::(vector<army*>*)
    std::mt19937 r(5555);
    Counter runs;
    int stacks = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.waitPhase = uint8_t(r() % 5 == 0);
        b.currentMonSide = int32_t(r() % 2);
        for (int sd = 0; sd < 2; ++sd)
            for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                st.side = sd;
                st.sideIndex = i;
                st.info.speed = int32_t(3 + r() % 4);
                st.info.flags &= ~((1u << 25) | (1u << 26));
                if (r() % 6 == 0) st.info.flags |= 1u << 25;
                if (r() % 6 == 0) st.info.flags |= 1u << 26;
                if (r() % 10 == 0) st.spellDuration[62] = int32_t(r() % 3);
                if (r() % 10 == 0) st.spellDuration[70] = int32_t(r() % 3);
                if (r() % 20 == 0) st.type = 0x93 + int32_t(r() % 3);
            }
        WriteWorld(s, w);
        World ours = w;
        const std::optional<std::vector<StackRef>> order = FindMoveOrder(ours.b);
        if (!order) continue;
        const std::vector<uint8_t> snapshot = Snapshot(s);
        uint8_t* vec = ImageNew(16);
        ref::CallThis<void>(kFindMoveOrder, Vp(s.cm), r() % 4 == 0 ? nullptr : Vp(vec));
        std::string d = DiffWorld(s, ours, snapshot);
        const uint32_t first = U32At(vec + 4), last = U32At(vec + 8);
        if (first) {
            std::vector<StackRef> image;
            for (uint32_t p = first; p < last; p += 4) {
                const uint32_t flat = (U32At(reinterpret_cast<const uint8_t*>(uintptr_t(p))) -
                                       uint32_t(uintptr_t(s.cm)) - kStacksOffset) / kBattleStackSize;
                image.push_back(StackRef{int8_t(flat / kStacksPerSide), int8_t(flat % kStacksPerSide)});
            }
            bool same = image.size() == order->size();
            for (size_t k = 0; same && k < image.size(); ++k)
                same = image[k].side == (*order)[k].side && image[k].index == (*order)[k].index;
            if (!same) d += "order ";
        }
        stacks += int(order->size());
        runs.Check(d.empty(), "it " + Str(it) + ": " + d);
    }
    std::printf("  findMoveOrder %d (stacks ordered %d)\n", runs.runs, stacks);
    CHECK_EQ(runs.bad, 0);
}

// combatManager::findAITargets (h3/combat/ai_targets) with seedCombatPosition and considerAttack: random sides, the
// current stack excluded or not, meleeOnly, simulated parameters (the image's own, built by its constructor) and
// difficulties, on random battles with speeds, flyers, move orders and quicksand. Compared: the whole combat manager
// (the stacks' AI targets, values, times and reachable-target bits; the squares' valid moves).
TEST(Diff_CombatAi_Targets) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};  // searchArray*
    const ref::Addr kFindAiTargets = {0x422ca0, 0x422bd0};  // thiscall cm::(side, army*, bool, params*, searchArray*)
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0};
    constexpr uint32_t kCmObstacles = 0x13d58, kGameDifficulty = 0x1f6d8;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(7777);
    Counter runs;
    int refused = 0, targets = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;  // (no moat: without a town the image's defense modifier reads a null town)
        b.obstacles.resize(1 + r() % 5);
        for (Battle::Obstacle& o : b.obstacles) {
            o.ownerSide = int8_t(r() % 3) - 1;
            o.triggered = uint8_t(r() % 3 == 0);
        }
        for (int i = 0; i < kHexCount; ++i) b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                st.info.speed = int32_t(r() % 12);
                if (r() % 5 == 0) st.info.flags ^= 1u << 1;  // flyer
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {59, 60, 62, 70})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
                st.expectedMoveOrder = int32_t(r() % 20);
                st.aiTarget = r() % 3 ? 0 : uint32_t(1 + r() % 42);
                st.aiTargetTime = int32_t(r() % 20);
                st.aiExpectedDamage = r() % 3 ? 0 : int32_t(r() % 300);
            }
        const int32_t side = int32_t(r() % 2);
        const StackRef current = r() % 3 ? PickStack(r, b, side) : StackRef{};
        const bool meleeOnly = r() % 3 == 0, sim = r() % 2;
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            obs[k * 0x18 + 9] = uint8_t(b.obstacles[k].ownerSide);
            obs[k * 0x18 + 0xa] = b.obstacles[k].triggered;
        }
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        Put32(s.cm + kCmObstacles + 12, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        std::optional<AiParams> p = MakeAiParams(ours.b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        p->simulated = uint8_t(sim);
        CombatSearch q;
        const std::optional<bool> ro = FindAiTargets(ours.b, q, side, current, meleeOnly, *p, difficulty, pk, c);
        if (!ro) {
            ++refused;
            continue;
        }
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        ip[9] = uint8_t(sim);
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallThis<void>(kFindAiTargets, Vp(s.cm), side, current.Null() ? nullptr : Vp(s.Stack(current)),
                            uint32_t(meleeOnly), Vp(ip), nullptr);
        const std::string d = DiffWorld(s, ours, snapshot);
        for (int i = 0; i < kStacksPerSide; ++i) targets += ours.b.stacks[size_t(side)][size_t(i)].aiTarget != 0;
        runs.Check(d.empty(), "side " + Str(side) + " melee " + Str(int(meleeOnly)) + " sim " + Str(int(sim)) + ": " + d);
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  findAITargets %d (targets chosen %d), refused %d\n", runs.runs, targets, refused);
    CHECK_EQ(runs.bad, 0);
}

// combatManager::chooseBallistaTarget (h3/combat/battle_loop: the ballista's and the arrow towers' target) called
// directly on random battles, ours against the image's: both target groups, random difficulties, average damages
// around the values that kill nothing (0, 1, small) and past int range after the defender's reduction. Often the
// shooting side is the weak one (killsOnly), so the second scan without killsOnly runs when nothing dies.
TEST(Diff_CombatAi_BallistaTarget) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};  // searchArray*
    const ref::Addr kChoose = {0x41e310, 0x41e240};          // thiscall cm::(targetGroup, attackSkill, damage) -> int
    constexpr uint32_t kCmObstacles = 0x13d58, kGameDifficulty = 0x1f6d8;
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(4242);
    Counter runs;
    int refused = 0, none = 0, chosen = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        b.field.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        const int32_t group = int32_t(r() % 2);
        // The shooting side (1 - group) weak: its stacks thinned out, so friendly * 2 < enemy (killsOnly).
        if (r() % 2)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(1 - group)][size_t(i)];
                if (st.count > 1) st.count = 1 + int32_t(r() % 2);
            }
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {59, 60, 62, 70})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
                st.aiTarget = r() % 3 ? 0 : uint32_t(1 + r() % 42);
                st.aiTargetTime = int32_t(r() % 9);
            }
        static const int32_t kDamages[] = {0, 1, 2, 3, 5, 10, 0x7fffffff, int32_t(0x80000000), -1, -50};
        const int32_t damage = r() % 3 ? int32_t(r() % 400) : kDamages[r() % 10];
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        obs[0xa] = b.obstacles[0].triggered;
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + kCmObstacles + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        CombatSearch q;
        const std::optional<int32_t> got = ChooseBallistaTarget(ours.b, q, group, damage, difficulty, pk, c);
        if (!got) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        const int32_t want = ref::CallThis<int32_t>(kChoose, Vp(s.cm), group, int32_t(r() % 20), damage);
        const std::string d = DiffWorld(s, ours, snapshot);
        const std::string where = "it " + Str(it) + " group " + Str(group) + " damage " + Str(damage);
        runs.Check(d.empty() && want == *got, where + ": " + Str(*got) + "/" + Str(want) + " " + d);
        (*got < 0 ? none : chosen)++;
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  chooseBallistaTarget %d (a target %d, none %d), refused %d\n", runs.runs, chosen, none, refused);
    CHECK_EQ(runs.bad, 0);
    CHECK(chosen > 0);
}

// type_AI_attack_hex_chooser (h3/combat/ai_melee): the search from the attacker run by both sides (findCombatPath),
// random threat arrays, attackers that are often multi-headed, breathing or double-wide, cavaliers and champions;
// the image's parameters from its constructor. Compared: the chooser's troops, best value, hex and time.
TEST(Diff_CombatAi_AttackHex) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kFindCombatPath = {0x4b3160, 0x4b3230};  // thiscall sa::(army*, side, dest, bool, maxCost, speed)
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0};
    const ref::Addr kChooserCtor = {0x435d10, 0x4365c0};  // thiscall (army*, army*, long*, searchArray*, params*)
    const ref::Addr kFindAttackHex = {0x436490, 0x436d40};
    constexpr uint32_t kGameDifficulty = 0x1f6d8;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::vector<int32_t> special;  // multi-headed or breathing creatures, Cerberi, cavaliers, champions
    for (size_t k = 0; k < s.stats.size(); ++k)
        if (s.stats[k].flags & ((1u << 19) | (1u << 3))) special.push_back(int32_t(k));
    for (int32_t k : {0x2f, 0x0a, 0x0b}) special.push_back(k);
    std::mt19937 r(8888);
    Counter runs;
    int refused = 0, found = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                st.info.speed = int32_t(r() % 12);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                st.slowEffect = 0.5f;
            }
        const StackRef attacker = PickStack(r, b);
        if (attacker.Null()) continue;
        const StackRef defender = PickStack(r, b, 1 - attacker.side);
        if (defender.Null()) continue;
        if (r() % 2) {
            BattleStack& a = b.At(attacker);
            const int32_t type = special[r() % special.size()];
            const int32_t pos = a.position;
            a.type = type;
            a.info = s.stats[size_t(type)];
            if (a.info.flags & kDoubleWide) a.info.flags &= ~kDoubleWide;  // keep the cells as placed
            a.position = pos;
        }
        b.currentActiveSide = b.At(attacker).side;
        const int32_t side = b.currentActiveSide;
        std::array<int32_t, kHexCount> attacks{};
        for (int32_t& v : attacks) v = r() % 3 ? 0 : int32_t(r() % 2000) - 1000;
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);  // quicksand's owner (setMoat: visible to it)
        obs[0xa] = b.obstacles[0].triggered;
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        std::optional<AiParams> p = MakeAiParams(ours.b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        const bool sim = r() % 2;
        p->simulated = uint8_t(sim);
        CombatSearch q;
        if (!FindCombatPath(ours.b, q, attacker, side, -1, false, 0x7f, -1, pk)) {
            ++refused;
            continue;
        }
        std::optional<AttackHexChooser> h = MakeAttackHexChooser(ours.b, attacker, defender, attacks, q, *p, c);
        std::optional<bool> ok;
        if (h) ok = FindAttackHex(ours.b, *h, difficulty, c);
        if (!h || !ok) {
            ++refused;
            continue;
        }
        ref::CallThis<uint8_t>(kFindCombatPath, Vp(sa), Vp(s.Stack(attacker)), side, -1, uint32_t(0), 0x7f, -1);
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        ip[9] = uint8_t(sim);
        int32_t* ia = reinterpret_cast<int32_t*>(ImageNew(kHexCount * 4));
        std::memcpy(ia, attacks.data(), kHexCount * 4);
        uint8_t* ih = ImageNew(0x2c);
        ref::CallThis<void*>(kChooserCtor, Vp(ih), Vp(s.Stack(attacker)), Vp(s.Stack(defender)), Vp(ia), Vp(sa), Vp(ip));
        const uint8_t image = ref::CallThis<uint8_t>(kFindAttackHex, Vp(ih));
        found += *ok;
        const bool same = (image != 0) == *ok && int32_t(U32At(ih + 0x14)) == h->enemyTroopsLeft &&
                          int32_t(U32At(ih + 0x18)) == h->ourTroops && int32_t(U32At(ih + 0x1c)) == h->bestValue &&
                          int32_t(U32At(ih + 0x20)) == h->bestHex && int32_t(U32At(ih + 0x24)) == h->bestTime;
        runs.Check(same, "attacker " + Str(int(attacker.side)) + "/" + Str(int(attacker.index)) + " type " +
                             Str(b.At(attacker).type) + ": hex " + Str(int32_t(U32At(ih + 0x20))) + "/" +
                             Str(h->bestHex) + " value " + Str(int32_t(U32At(ih + 0x1c))) + "/" + Str(h->bestValue) +
                             " time " + Str(int32_t(U32At(ih + 0x24))) + "/" + Str(h->bestTime) + " troops " +
                             Str(int32_t(U32At(ih + 0x14))) + "," + Str(int32_t(U32At(ih + 0x18))) + "/" +
                             Str(h->enemyTroopsLeft) + "," + Str(h->ourTroops) + " speed " + Str(h->speed) +
                             " cost/moat at ours " +
                             (h->bestHex >= 0 ? Str(int(cells[h->bestHex * 0x1e + 0x18] | cells[h->bestHex * 0x1e + 0x19] << 8)) + "/" +
                                                    Str(int(q.cells[size_t(h->bestHex)].cost)) + " " +
                                                    Str(int(moat[h->bestHex])) + "/" + Str(int(q.moat[size_t(h->bestHex)]))
                                              : std::string("-")));
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  findAttackHex %d (found %d), refused %d\n", runs.runs, found, refused);
    CHECK_EQ(runs.bad, 0);
}

// combatManager::markEnemyAttacks (h3/combat/ai_melee) with markMultiheadedEnemy: random threat arrays, many
// multi-headed enemies, both computer and human sides, all difficulties, simulated parameters. Compared: the threat
// array, the dangerous-enemy bits and the whole combat manager (the squares' valid moves of the last search).
TEST(Diff_CombatAi_EnemyAttacks) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0};
    const ref::Addr kMarkEnemyAttacks = {0x4203e0, 0x420310};  // thiscall cm::(army*, long*, long&, params&)
    constexpr uint32_t kGameDifficulty = 0x1f6d8;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::vector<int32_t> heads;
    for (size_t k = 0; k < s.stats.size(); ++k)
        if (s.stats[k].flags & (1u << 19)) heads.push_back(int32_t(k));
    heads.push_back(0x2f);
    std::mt19937 r(9999);
    Counter runs;
    int refused = 0, marked = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int sd = 0; sd < 2; ++sd) {
            b.notAi[size_t(sd)] = uint8_t(r() % 2);
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                st.slowEffect = 0.5f;
                if (r() % 4 == 0) {
                    const int32_t type = heads[r() % heads.size()];
                    const uint32_t wide = st.info.flags & kDoubleWide;
                    st.type = type;
                    st.info = s.stats[size_t(type)];
                    st.info.flags = (st.info.flags & ~kDoubleWide) | wide;
                }
            }
        }
        const int32_t side = int32_t(r() % 2);
        const StackRef us = PickStack(r, b, side);
        if (us.Null()) continue;
        b.currentActiveSide = side;
        std::array<int32_t, kHexCount> attacks{};
        for (int32_t& v : attacks) v = r() % 3 ? 0 : int32_t(r() % 400) - 200;
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        obs[0xa] = b.obstacles[0].triggered;
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        std::optional<AiParams> p = MakeAiParams(ours.b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        const bool sim = r() % 2;
        p->simulated = uint8_t(sim);
        CombatSearch q;
        std::array<int32_t, kHexCount> mine = attacks;
        uint32_t dangerous = 0;
        if (!MarkEnemyAttacks(ours.b, q, us, mine, dangerous, *p, difficulty, pk, c)) {
            ++refused;
            continue;
        }
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        ip[9] = uint8_t(sim);
        int32_t* ia = reinterpret_cast<int32_t*>(ImageNew(kHexCount * 4));
        std::memcpy(ia, attacks.data(), kHexCount * 4);
        int32_t* idanger = reinterpret_cast<int32_t*>(ImageNew(4));
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallThis<void>(kMarkEnemyAttacks, Vp(s.cm), Vp(s.Stack(us)), Vp(ia), Vp(idanger), Vp(ip));
        std::string d = DiffWorld(s, ours, snapshot);
        if (std::memcmp(ia, mine.data(), kHexCount * 4) != 0) d += "attacks ";
        if (uint32_t(*idanger) != dangerous) d += "dangerous " + Str(*idanger) + "/" + Str(int32_t(dangerous)) + " ";
        for (int k = 0; k < kHexCount; ++k) marked += mine[size_t(k)] != attacks[size_t(k)];
        runs.Check(d.empty(), "us " + Str(int(us.side)) + "/" + Str(int(us.index)) + ": " + d);
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  markEnemyAttacks %d (cells changed %d), refused %d\n", runs.runs, marked, refused);
    CHECK_EQ(runs.bad, 0);
}

// combatManager::getAreaEffect and markFriendlyArmies (h3/combat/ai_melee): enemy heroes with the area spells
// (Frost Ring, Fireball, Inferno, Meteor Shower), mana, spell power and school skills; fireball shooters and breathing
// stacks among the marked enemies and our friends; random threat arrays. Compared: the area value and the array.
TEST(Diff_CombatAi_FriendlyArmies) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0};
    const ref::Addr kAreaEffect = {0x41faa0, 0x41f9d0};     // thiscall cm::(side, army*, marked, params&) -> long
    const ref::Addr kMarkFriendly = {0x41fce0, 0x41fc10};   // thiscall cm::(army*, long*, marked, params&)
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    std::vector<int32_t> special;  // fireball shooters and breathers
    for (size_t k = 0; k < s.stats.size(); ++k)
        if (s.stats[k].flags & ((1u << 20) | (1u << 3))) special.push_back(int32_t(k));
    std::mt19937 r(1212);
    Counter area, friendly;
    int refused = 0, positive = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        s.Game()[kGameDifficulty] = uint8_t(r() % 5);
        b.antiMagicGarrison = uint8_t(r() % 12 == 0);
        for (int k = 0; k < 2; ++k) {
            b.hasArmyGroup[size_t(k)] = false;
            b.spellPower[size_t(k)] = int32_t(r() % 15);
            HeroState& h = w.heroes[k];
            h.bodyArtifacts[17] = {r() % 6 ? 0 : -1, -1};
            h.spellPoints = int16_t(r() % 40);
            for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 4 == 0);
            for (int sp : {0x14, 0x15, 0x16, 0x17}) h.availableSpells[sp] = uint8_t(r() % 2);
            for (int sk : {14, 15, 16, 17}) h.secSkill[sk] = combat_stand::SchoolLevel(r);
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                if (r() % 4 == 0 && !special.empty()) {
                    const int32_t type = special[r() % special.size()];
                    const uint32_t wide = st.info.flags & kDoubleWide;
                    st.type = type;
                    st.info = s.stats[size_t(type)];
                    st.info.flags = (st.info.flags & ~kDoubleWide) | wide;
                }
            }
        }
        const int32_t side = int32_t(r() % 2);
        const StackRef us = PickStack(r, b, side);
        if (us.Null()) continue;
        const uint32_t marked = r() % 3 ? uint32_t(r()) : 0xffffffffu;
        std::array<int32_t, kHexCount> attacks{};
        for (int32_t& v : attacks) v = r() % 3 ? 0 : int32_t(r() % 400) - 200;
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const int32_t difficulty = s.Game()[kGameDifficulty];
        const std::optional<AiParams> p = MakeAiParams(w.b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        const std::optional<int32_t> av = AreaEffectThreat(w.b, 1 - side, us, marked, *p, c);
        std::array<int32_t, kHexCount> mine = attacks;
        const std::optional<bool> ok = MarkFriendlyArmies(w.b, us, mine, marked, *p, c);
        if (!av || !ok) {
            ++refused;
            continue;
        }
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        const int32_t iav = ref::CallThis<int32_t>(kAreaEffect, Vp(s.cm), 1 - side, Vp(s.Stack(us)), marked, Vp(ip));
        int32_t* ia = reinterpret_cast<int32_t*>(ImageNew(kHexCount * 4));
        std::memcpy(ia, attacks.data(), kHexCount * 4);
        ref::CallThis<void>(kMarkFriendly, Vp(s.cm), Vp(s.Stack(us)), Vp(ia), marked, Vp(ip));
        positive += *av > 0;
        area.Check(iav == *av, "us " + Str(int(us.side)) + "/" + Str(int(us.index)) + ": " + Str(iav) + "/" + Str(*av));
        friendly.Check(std::memcmp(ia, mine.data(), kHexCount * 4) == 0,
                       "us " + Str(int(us.side)) + "/" + Str(int(us.index)) + " attacks");
    }
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  getAreaEffect %d (positive %d), markFriendlyArmies %d, refused %d\n", area.runs, positive,
                friendly.runs, refused);
    for (const Counter* k : {&area, &friendly}) CHECK_EQ(k->bad, 0);
}

// type_spellvalue (h3/combat/ai_spell_value): heroes with random armies, primary skills, spells, school skills,
// Sorcery and Intelligence, the spellbook, the Orb of Inhibition, the Recanter's Cloak and the duration artifacts;
// the image's object built by its constructor. Compared: the fields, the sorted slot list, getRawSpellValue of every
// spell and getBestSpellValue of each class and of all.
TEST(Diff_CombatAi_SpellValue) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const ref::Addr kCtor = {0x527220, 0x527070};   // thiscall (hero*)
    const ref::Addr kRaw = {0x5278b0, 0x527700};    // thiscall (spell) -> long
    const ref::Addr kBest = {0x527a90, 0x5278e0};   // thiscall (bits) -> long
    std::mt19937 r(1313);
    Counter fields, raw, best;
    int refused = 0, castable = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int k = int(r() % 2);
        HeroState& h = w.heroes[k];
        h.x = h.y = h.z = -1;  // off the map: no magic ground under it
        h.bodyArtifacts[17] = {r() % 8 ? 0 : -1, -1};
        if (r() % 12 == 0) h.bodyArtifacts[0] = {0x7e, -1};
        if (r() % 6 == 0) h.bodyArtifacts[1] = {0x53, -1};
        if (r() % 6 == 0) h.bodyArtifacts[3] = {int32_t(std::array<int, 4>{0x4c, 0x4d, 0x4e, 0x8b}[r() % 4]), -1};
        for (int i = 0; i < 7; ++i) {
            h.armyTypes[i] = r() % 4 == 0 ? -1 : int32_t(r() % h3::game::kCreatureCount);
            h.armyCounts[i] = int32_t(r() % 3 == 0 ? r() % 100000 : 1 + r() % 60);
        }
        for (int8_t& p : h.primarySkill) p = int8_t(r() % 3 == 0 ? int32_t(r() % 256) - 128 : int32_t(r() % 30));
        for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 3 == 0);
        for (int sk : {14, 15, 16, 17, 24, 25}) h.secSkill[sk] = combat_stand::SkillLevel(r, sk);
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, 2);
        const std::optional<SpellValue> v = MakeSpellValue(h, -1, c);
        if (!v) {
            ++refused;
            continue;
        }
        uint8_t* iv = ImageNew(0x24);
        ref::CallThis<void*>(kCtor, Vp(iv), Vp(s.heroes[k]));
        bool same = int32_t(U32At(iv + 4)) == v->stackValue && int32_t(U32At(iv + 8)) == v->power &&
                    int32_t(U32At(iv + 0xc)) == v->duration && int32_t(U32At(iv + 0x10)) == v->mana;
        const uint32_t first = U32At(iv + 0x18), last = U32At(iv + 0x1c);
        same = same && (first ? (last - first) / 12 : 0) == v->list.size();
        for (size_t i = 0; same && i < v->list.size(); ++i) {
            const uint8_t* e = reinterpret_cast<const uint8_t*>(uintptr_t(first + 12 * i));
            same = int32_t(U32At(e)) == v->list[i].type && int32_t(U32At(e + 4)) == v->list[i].value &&
                   int16_t(e[8] | e[9] << 8) == v->list[i].amount;
        }
        fields.Check(same, "hero " + Str(k) + ": stack " + Str(int32_t(U32At(iv + 4))) + "/" + Str(v->stackValue) +
                               " power " + Str(int32_t(U32At(iv + 8))) + "/" + Str(v->power) + " mana " +
                               Str(int32_t(U32At(iv + 0x10))) + "/" + Str(v->mana));
        castable += v->power > 0;
        for (int32_t spell = 0; spell < 70; ++spell) {
            const std::optional<int32_t> ours = RawSpellValue(*v, spell, c);
            if (!ours) {
                ++refused;
                continue;
            }
            const int32_t image = ref::CallThis<int32_t>(kRaw, Vp(iv), spell);
            raw.Check(image == *ours, "spell " + Str(spell) + ": " + Str(image) + "/" + Str(*ours));
        }
        for (uint32_t bits : {0x8000u, 0x10000u, 0x20000u, 0x40000u, 0x80000u, 0x100000u, 0x38000u, 0x1f8000u}) {
            const std::optional<int32_t> ours = BestSpellValue(*v, bits, c);
            if (!ours) {
                ++refused;
                continue;
            }
            const int32_t image = ref::CallThis<int32_t>(kBest, Vp(iv), bits);
            best.Check(image == *ours, "bits " + Str(int32_t(bits)) + ": " + Str(image) + "/" + Str(*ours));
        }
    }
    std::printf("  type_spellvalue %d (with power %d), raw %d, best %d, refused %d\n", fields.runs, castable, raw.runs,
                best.runs, refused);
    for (const Counter* q : {&fields, &raw, &best}) CHECK_EQ(q->bad, 0);
}

// The melee choice's helpers (h3/combat/ai_melee): markFirewalls, markMoat, getAttackChange, hasRangedAdvantage,
// shouldStayInCastle and inCastle on random sieges (fortification, walls, the town's buildings, moats of both widths,
// fire walls of both owners) with heroes holding damage spells; the image's parameters from its constructor.
TEST(Diff_CombatAi_MeleeHelpers) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kParamsCtor = {0x435b10, 0x4363c0};
    const ref::Addr kMarkFirewalls = {0x421670, 0x4215a0}, kMarkMoat = {0x421710, 0x421640};
    const ref::Addr kAttackChange = {0x41f530, 0x41f460}, kRanged = {0x420c00, 0x420b30};
    const ref::Addr kStayInCastle = {0x421570, 0x4214a0}, kInCastle = {0x467040, 0x4675f0};  // inCastle: fastcall
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    std::mt19937 r(1414);
    Counter firewalls, moat, change, ranged, stay, castle;
    int refused = 0, advantage = 0, stays = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        f.siege = int32_t(r() % 4);
        f.hasTown = f.siege > 0 || r() % 4 == 0;
        f.townType = uint8_t(r() % 9);
        f.hasMoat = uint8_t(f.hasTown && r() % 2);
        b.moatSecond = uint8_t(r() % 2);
        f.siegeKind = int32_t(r() % 4);
        for (int32_t& wl : b.wallLevel) wl = r() % 3 ? int32_t(r() % 3) : 0;
        b.obstacles.resize(1 + r() % 4);
        for (Battle::Obstacle& o : b.obstacles) {
            o.ownerSide = int8_t(r() % 2);
            o.damage = int32_t(r() % 60);
        }
        for (int i = 0; i < kHexCount; ++i) {
            b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
            if (r() % 12 == 0) f.obstacleBits[size_t(i)] |= 0x10;
        }
        for (int k = 0; k < 2; ++k) {
            b.hasArmyGroup[size_t(k)] = false;
            HeroState& h = w.heroes[k];
            h.bodyArtifacts[17] = {r() % 5 ? 0 : -1, -1};
            for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 3 == 0);
            for (int sk : {14, 15, 16, 17, 25}) h.secSkill[sk] = combat_stand::SkillLevel(r, sk);
            for (int i = 0; i < 7; ++i) {
                h.armyTypes[i] = r() % 3 ? int32_t(r() % h3::game::kCreatureCount) : -1;
                h.armyCounts[i] = int32_t(1 + r() % 50);
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef us = PickStack(r, b, side), enemy = PickStack(r, b, 1 - side);
        if (us.Null() || enemy.Null()) continue;
        // The grid shade bytes shouldStayInCastle reads as the attributes of "cell -1" (drawing state, 0 in a hidden
        // battle; the blocked bit 2 now and then).
        if (r() % 4 == 0) b.gridShade[0x5d] = uint8_t(r() % 4);
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            obs[k * 0x18 + 9] = uint8_t(b.obstacles[k].ownerSide);
            Put32(obs + k * 0x18 + 0xc, uint32_t(b.obstacles[k].damage));
        }
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        const CombatContext c = s.Context(w.b.field, mapKind);
        std::optional<AiParams> p = MakeAiParams(w.b, side, difficulty, c);
        if (!p) {
            ++refused;
            continue;
        }
        p->simulated = uint8_t(r() % 2);
        uint8_t* ip = ImageNew(0x28);
        ref::CallThis<void*>(kParamsCtor, Vp(ip), Vp(s.cm), side);
        ip[9] = p->simulated;
        std::array<int32_t, kHexCount> attacks{};
        for (int32_t& v : attacks) v = r() % 3 ? 0 : int32_t(r() % 400) - 200;
        auto firstDiff = [&](const int32_t* a, const std::array<int32_t, kHexCount>& m) {
            for (int k = 0; k < kHexCount; ++k)
                if (a[k] != m[size_t(k)]) return " hex " + Str(k) + " " + Str(a[k]) + "/" + Str(m[size_t(k)]) + " was " + Str(attacks[size_t(k)]);
            return std::string();
        };
        auto imageArray = [&]() {
            int32_t* a = reinterpret_cast<int32_t*>(ImageNew(kHexCount * 4));
            std::memcpy(a, attacks.data(), kHexCount * 4);
            return a;
        };
        const std::string what = "it " + Str(it) + " us " + Str(int(us.side)) + "/" + Str(int(us.index)) + ": ";
        {
            std::array<int32_t, kHexCount> mine = attacks;
            if (MarkFirewalls(w.b, us, mine, *p, c)) {
                int32_t* a = imageArray();
                ref::CallThis<void>(kMarkFirewalls, Vp(s.cm), Vp(s.Stack(us)), Vp(a), Vp(ip));
                firewalls.Check(std::memcmp(a, mine.data(), kHexCount * 4) == 0, what + "firewalls" + firstDiff(a, mine));
            } else {
                ++refused;
            }
        }
        {
            std::array<int32_t, kHexCount> mine = attacks;
            if (MarkMoat(w.b, us, mine, *p, pk, c)) {
                int32_t* a = imageArray();
                ref::CallThis<void>(kMarkMoat, Vp(s.cm), Vp(s.Stack(us)), Vp(a), Vp(ip));
                moat.Check(std::memcmp(a, mine.data(), kHexCount * 4) == 0, what + "moat" + firstDiff(a, mine) + " town " + Str(int(f.townType)) + " kills " + Str(int(p->killsOnly)));
            } else {
                ++refused;
            }
        }
        if (const std::optional<int32_t> ch = AttackChange(w.b, us, enemy, *p, c)) {
            const int32_t image = ref::CallThis<int32_t>(kAttackChange, Vp(s.cm), Vp(s.Stack(us)), Vp(s.Stack(enemy)), Vp(ip));
            change.Check(image == *ch, what + "change " + Str(image) + "/" + Str(*ch));
        } else {
            ++refused;
        }
        if (const std::optional<bool> ra = HasRangedAdvantage(w.b, *p, c)) {
            const bool image = ref::CallThis<uint8_t>(kRanged, Vp(s.cm), Vp(ip)) != 0;
            advantage += *ra;
            ranged.Check(image == *ra, what + "ranged " + Str(int(image)) + "/" + Str(int(*ra)));
        } else {
            ++refused;
        }
        if (const std::optional<bool> st = ShouldStayInCastle(w.b, *p, c)) {
            const bool image = ref::CallThis<uint8_t>(kStayInCastle, Vp(s.cm), Vp(ip)) != 0;
            stays += *st;
            stay.Check(image == *st, what + "stay " + Str(int(image)) + "/" + Str(int(*st)));
        } else {
            ++refused;
        }
        const int32_t hex = int32_t(r() % kHexCount);
        castle.Check((ref::CallFast<uint8_t>(kInCastle, hex) != 0) == InCastle(hex, c), what + "inCastle " + Str(hex));
    }
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  markFirewalls %d, markMoat %d, getAttackChange %d, hasRangedAdvantage %d (true %d), "
                "shouldStayInCastle %d (true %d), inCastle %d, refused %d\n",
                firewalls.runs, moat.runs, change.runs, ranged.runs, advantage, stay.runs, stays, castle.runs, refused);
    for (const Counter* k : {&firewalls, &moat, &change, &ranged, &stay, &castle}) CHECK_EQ(k->bad, 0);
}

// combatManager::chooseMeleeAction (h3/combat/ai_melee): the whole melee choice of a walking stack — move order, AI
// targets, the threat map, the attack hexes, the exchange values, Range(75, 100) per enemy, the move or the move and
// attack — simulated and not, at all difficulties, for both computer and human sides, on random battles with fire
// walls, moats and sieges. Our side refuses what it does not port (creature spells, the shooter defense, running,
// the castle wall walk). Compared: the value, the whole combat manager (next action, AI fields, valid moves), the RNG.
TEST(Diff_CombatAi_MeleeAction) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kChooseMeleeAction = {0x422100, 0x422030};  // thiscall cm::(army*, bool, bool, side) -> long
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(1515);
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, casters = 0, stillCasters = 0;
    std::set<int32_t> castBy;  // the creature types that chose a spell
    std::array<int, 11> actions{};
    std::mt19937 rc(6060);  // the casters (their own stream: the cases stay as they were)
    std::mt19937 rs22(2222);  // coverage round 22's still casters (their own stream)
    std::mt19937 rs23(0x422001);  // coverage round 23's blocking casters (their own stream)
    int blockingCasters = 0;
    // Coverage round 26: the blocking casters' cases are run again with more seeds (their own stream, rs26): the
    // accepted second chooseSpellAction (GOG 0x422001) needs chooseMeleeTarget's blocking stay on the caster's own cell
    // (0x421d0a: bestValue and bestHexValue are then equal, so both chooseSpellAction calls get the same bar) and
    // chooseCreatureSpell's 30% Random to refuse the first call but not the second (one seed in five).
    std::mt19937 rs26(0x422001 + 26);
    int reruns = 0, blockingCasters26 = 0;
    // oor-recheck-combat (its own stream, rsOor): CRTRAITS.TXT's spell column is atoi'd into m_hasSpell unchecked
    // (initializeCreatureTypeTraits, homm3-decomp creaturetype.cpp); an edited LOD gives an archangel or a pit lord a
    // negative count, which army::initialize copies into the stack. chooseSpellAction's `m_hasSpell == 0` test lets
    // it through and chooseResurrectAction's inlined canCastResurrect refuses it (m_hasSpell <= 0, GOG 0x421047).
    std::mt19937 rsOor(0x421047);
    int negativeCharges = 0;
    // Every case in the sample too (about 5 s): 0x422001 is met once in the 4000.
    for (int it = 0; it < 4000; ++it) {
        // COV-4: each case its own coverage segment (the blocks the image reaches count as compared in the cases ours
        // did not refuse; one segment for the whole test left every block of a test with a refusal not compared).
        h3::refusal::Clear();
        bool blocking = false;
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        b.waitPhase = uint8_t(r() % 4 == 0);
        f.siege = r() % 4 == 0 ? int32_t(1 + r() % 3) : 0;
        f.hasTown = f.siege > 0 || r() % 4 == 0;
        f.townType = uint8_t(r() % 9);
        f.hasMoat = uint8_t(f.hasTown && r() % 2);
        b.moatSecond = uint8_t(r() % 2);
        for (int32_t& wl : b.wallLevel) wl = r() % 3 ? int32_t(r() % 3) : 0;
        b.obstacles.resize(1 + r() % 3);
        for (Battle::Obstacle& o : b.obstacles) {
            o.ownerSide = int8_t(r() % 2);
            o.triggered = uint8_t(r() % 3 == 0);
            o.damage = int32_t(r() % 40);
        }
        for (int i = 0; i < kHexCount; ++i) {
            b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
            if (r() % 25 == 0) f.obstacleBits[size_t(i)] |= 0x10;
        }
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {59, 60, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
                st.info.flags &= ~kShooter;  // walkers
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef us = PickStack(r, b, side);
        if (us.Null()) continue;
        b.currentMonSide = us.side;
        b.currentMonIndex = us.index;
        const bool simulated = r() % 2;
        if (rc() % 3 == 0) {  // a creature with a spell: chooseSpellAction
            static const int32_t kCasters[] = {0x0d, 0x33, 0x25, 0x5b, 0x86};
            static const int32_t kDragonSpells[] = {15, 16, 17, 19, 20, 21, 22, 23};
            BattleStack& st = b.At(us);
            const uint32_t wide = st.info.flags & kDoubleWide;
            st.type = kCasters[rc() % 5];
            const CreatureStats& cs = s.stats[size_t(st.type)];
            st.info.flags = ((cs.flags & ~kDoubleWide) | wide) & ~kShooter;
            st.info.spellCharges = int32_t(rc() % 4);
            if ((st.type == 0x0d || st.type == 0x33) && rsOor() % 3 == 0) {  // oor-recheck-combat: an edited CRTRAITS.TXT
                st.info.spellCharges = -int32_t(1 + rsOor() % 3);
                ++negativeCharges;
            }
            st.faerieDragonSpell = kDragonSpells[rc() % 8];
            if (rc() % 2) st.count = int32_t(1 + rc() % 30);
            if ((st.type == 0x0d || st.type == 0x33) && rc() % 2) {  // a friendly stack dies: a corpse to raise
                const int32_t j = int32_t(rc() % uint32_t(b.stackCount[size_t(us.side)]));
                BattleStack& dead = b.stacks[size_t(us.side)][size_t(j)];
                if (j != us.index && !(dead.info.flags & kStackGone) && dead.type != 0x95) {
                    dead.count = 0;
                    h3::Random deathRng;
                    Seed(deathRng, rc());
                    if (!ProcessDeath(b, StackRef{us.side, int8_t(j)}, deathRng)) continue;
                }
            }
            ++casters;
            // Coverage round 22 (its own stream): one caster in two cannot move (speed 0), so chooseMeleeTarget
            // finds nothing out of its reach and chooseMeleeAction falls to chooseSpellAction (GOG 0x421ff8),
            // aimed at its accepted cast (0x422001); not reached: chooseMeleeTarget calls chooseSpellAction first
            // on the same state (re/notes/cov22-combat-ai.md).
            if (!simulated && rs22() % 2) {
                st.info.speed = 0;
                ++stillCasters;
            } else if (!simulated && rs23() % 2) {
                // Coverage round 23 (its own stream): a master genie or an ogre mage next to a strong enemy, its side
                // with shooters (hasRangedAdvantage) at a difficulty above 0: chooseMeleeTarget's blocking stay on its
                // own cell returns 0 with bestHexValue after its chooseSpellAction lost chooseCreatureSpell's 30%
                // Random, and chooseMeleeAction's second chooseSpellAction (GOG 0x421ff8) may win it (0x422001).
                st.type = rs23() % 2 ? 0x25 : 0x5b;
                const CreatureStats& cs2 = s.stats[size_t(st.type)];
                st.info.flags = ((cs2.flags & ~kDoubleWide) | wide) & ~kShooter;
                st.info.spellCharges = int32_t(1 + rs23() % 3);
                st.info.speed = int32_t(3 + rs23() % 6);
                BringEnemy(rs23, w, us);
                for (int32_t i = 0; i < b.stackCount[size_t(us.side)]; ++i) {
                    if (i == us.index) continue;
                    BattleStack& o = b.stacks[size_t(us.side)][size_t(i)];
                    if (rs23() % 3 == 0) continue;
                    o.info.flags |= kShooter;
                    o.info.shots = int32_t(5 + rs23() % 20);
                    o.count = int32_t(20 + rs23() % 200);
                }
                for (int32_t i = 0; i < b.stackCount[size_t(1 - us.side)]; ++i)
                    if (rs23() % 2) b.stacks[size_t(1 - us.side)][size_t(i)].count *= int32_t(5 + rs23() % 40);
                if (difficulty == 0) {
                    difficulty = int32_t(1 + rs23() % 4);
                    s.Game()[kGameDifficulty] = uint8_t(difficulty);
                }
                ++blockingCasters;
                blocking = true;
            } else if (!simulated && rs26() % 2) {
                // Coverage round 26 (rs26): the blocking stay made likelier. The enemy brought next to the genie or
                // ogre mage is a shooter (standing there blocks it: the chooser's hex value for the caster's own
                // cell is the shooter's lost value, so the own cell wins the ties as the cheapest), strong enough
                // that attacking it is a loss (change < 0); the caster's side has the bigger shooters
                // (hasRangedAdvantage) - also the targets chooseCreatureSpell values most.
                st.type = rs26() % 2 ? 0x25 : 0x5b;
                const CreatureStats& cs3 = s.stats[size_t(st.type)];
                st.info.flags = ((cs3.flags & ~kDoubleWide) | wide) & ~kShooter;
                st.info.spellCharges = int32_t(1 + rs26() % 3);
                st.info.speed = int32_t(3 + rs26() % 6);
                st.count = int32_t(1 + rs26() % 20);
                BringEnemy(rs26, w, us);
                for (int32_t i = 0; i < b.stackCount[size_t(1 - us.side)]; ++i) {
                    BattleStack& e = b.stacks[size_t(1 - us.side)][size_t(i)];
                    if (!OnGrid(e.position)) continue;
                    bool adjacent = false;
                    for (int32_t dd = 0; dd < 6 && !adjacent; ++dd) {
                        const std::optional<int32_t> h = AdjacentHex(st, b, st.position, dd);
                        adjacent = h && *h == e.position;
                    }
                    if (adjacent) {
                        e.info.flags |= kShooter;
                        e.info.shots = int32_t(3 + rs26() % 20);
                        e.count = int32_t(20 + rs26() % 300);
                    } else {
                        e.info.flags &= ~kShooter;
                    }
                }
                for (int32_t i = 0; i < b.stackCount[size_t(us.side)]; ++i) {
                    if (i == us.index) continue;
                    BattleStack& o = b.stacks[size_t(us.side)][size_t(i)];
                    o.info.flags |= kShooter;
                    o.info.shots = int32_t(5 + rs26() % 20);
                    o.count = int32_t(100 + rs26() % 2000);
                }
                if (difficulty == 0) {
                    difficulty = int32_t(1 + rs26() % 4);
                    s.Game()[kGameDifficulty] = uint8_t(difficulty);
                }
                ++blockingCasters26;
                blocking = true;
            }
        }
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            obs[k * 0x18 + 9] = uint8_t(b.obstacles[k].ownerSide);
            obs[k * 0x18 + 0xa] = b.obstacles[k].triggered;
            Put32(obs + k * 0x18 + 0xc, uint32_t(b.obstacles[k].damage));
        }
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        CombatSearch q;
        const std::optional<int32_t> value =
            ChooseMeleeAction(ours.b, q, us, false, simulated, side, difficulty, pk, c, rng);
        if (!value) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        const int32_t image = ref::CallThis<int32_t>(kChooseMeleeAction, Vp(s.cm), Vp(s.Stack(us)), uint32_t(0),
                                                     uint32_t(simulated), side);
        std::string d = DiffWorld(s, ours, snapshot);
        if (image != *value) d += "value " + Str(image) + "/" + Str(*value) + " ";
        if (ours.b.nextAction >= 0 && ours.b.nextAction < 11) ++actions[size_t(ours.b.nextAction)];
        if (ours.b.nextAction == 10) castBy.insert(ours.b.At(us).type);
        runs.Check(d.empty(), "it " + Str(it) + " us " + Str(int(us.side)) + "/" + Str(int(us.index)) + " sim " +
                                  Str(int(simulated)) + ": " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
        // The blocking casters again from the same state with other seeds (round 26, see rs26 above): the image's
        // combat manager put back from the snapshot, the search arrays from their copies.
        if (blocking) {
            const std::vector<uint8_t> cellsCopy(cells, cells + kHexCount * 0x1e), moatCopy(moat, moat + 256);
            for (int k = 0; k < 8; ++k) {
                std::memcpy(s.cm, snapshot.data(), snapshot.size());
                std::memcpy(cells, cellsCopy.data(), cellsCopy.size());
                std::memcpy(moat, moatCopy.data(), moatCopy.size());
                World again = w;
                const CombatContext c2 = s.Context(again.b.field, mapKind);
                const uint32_t seed2 = rs26();
                Seed(rng, seed2);
                CombatSearch q2;
                const std::optional<int32_t> value2 =
                    ChooseMeleeAction(again.b, q2, us, false, simulated, side, difficulty, pk, c2, rng);
                if (!value2) break;
                ref::CallCdecl<void>(ca::kSrand, seed2);
                const int32_t image2 = ref::CallThis<int32_t>(kChooseMeleeAction, Vp(s.cm), Vp(s.Stack(us)),
                                                              uint32_t(0), uint32_t(simulated), side);
                std::string d2 = DiffWorld(s, again, snapshot);
                if (image2 != *value2) d2 += "value " + Str(image2) + "/" + Str(*value2) + " ";
                if (again.b.nextAction == 10) castBy.insert(again.b.At(us).type);
                ++reruns;
                runs.Check(d2.empty(), "it " + Str(it) + " seed " + Str(int(k)) + ": " + d2);
                rngs.Check(SameRng(rng), "it " + Str(it) + " seed " + Str(int(k)) + " rng");
            }
        }
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  chooseMeleeAction %d (move %d, defend %d, attack %d, wait %d, creature spell %d of %d casters), "
                "refused %d\n", runs.runs, actions[2], actions[3], actions[6], actions[8], actions[10], casters, refused);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
    std::printf("  creature types casting: %d; casters made unable to move (cov22) %d, next to a strong enemy with "
                "shooters behind (cov23) %d, next to an enemy shooter (cov26) %d (both run %d more times with other "
                "seeds, cov26)\n", int(castBy.size()), stillCasters, blockingCasters, blockingCasters26, reruns);
    std::printf("  archangels / pit lords with a negative spell count (an edited CRTRAITS.TXT) %d\n", negativeCharges);
    CHECK(actions[10] > 0 && castBy.size() == 5);
    CHECK(negativeCharges > 0);
}

// combatManager::chooseShooterAction (h3/combat/ai_melee) with chooseShooterTarget, getAreaAttackValue and
// chooseCyclopsAction: shooters (many liches, power liches and magogs; cyclopes in sieges with standing walls), the
// enemies' AI targets, simulated or not, at all difficulties. Compared: the whole combat manager and the RNG.
TEST(Diff_CombatAi_ShooterAction) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kChooseShooterAction = {0x41f1e0, 0x41f110};  // thiscall cm::(army*, bool simulated, side)
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(1616);
    std::mt19937 rw(0x41eea0);  // OU-3: sieges whose walls all have more than 100 hit points (its own stream)
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, strongWallCases = 0, strongWallShots = 0;
    std::array<int, 11> actions{};
    for (int it = 0; it < test::Cases(4000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        f.siege = r() % 3 == 0 ? int32_t(1 + r() % 3) : 0;
        f.hasTown = f.siege > 0;
        f.townType = uint8_t(r() % 9);
        f.hasMoat = 0;
        for (int32_t& wl : b.wallLevel) wl = r() % 3 ? int32_t(r() % 3) : 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef us = PickStack(r, b, side);
        if (us.Null()) continue;
        b.currentMonSide = us.side;
        b.currentMonIndex = us.index;
        {
            BattleStack& a = b.At(us);
            if (r() % 2) {
                const int32_t type = std::array<int32_t, 5>{45, 0x40, 65, 0x5e, 0x5f}[r() % 5];
                const uint32_t wide = a.info.flags & kDoubleWide;
                a.type = type;
                a.info = s.stats[size_t(type)];
                a.info.flags = (a.info.flags & ~kDoubleWide) | wide;
            }
            a.info.flags |= kShooter;
            a.info.shots = int32_t(1 + r() % 10);
        }
        // OU-3: now and then a Cyclops (King) in a siege whose walls all have more than 100 hit points (an edited
        // WALLS.TXT): chooseCyclopsAction's weakest stays 100, sRandom(1, 0) is drawn and the loop ends at 4, walls[4]
        // the .rdata word after the table (GOG 0x63abe0: 6).
        const bool strongWalls = f.siege > 0 && rw() % 3 == 0;
        if (strongWalls) {
            for (int32_t& wl : b.wallLevel) wl = int32_t(101 + rw() % 100);
            BattleStack& a = b.At(us);
            const int32_t type = rw() % 2 ? 0x5e : 0x5f;
            const uint32_t wide = a.info.flags & kDoubleWide;
            a.type = type;
            a.info = s.stats[size_t(type)];
            a.info.flags = (a.info.flags & ~kDoubleWide) | wide | kShooter;
            a.info.shots = int32_t(1 + rw() % 10);
            ++strongWallCases;
        }
        const bool simulated = r() % 2;
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        CombatSearch q;
        const std::optional<bool> ro = ChooseShooterAction(ours.b, q, us, simulated, side, difficulty, pk, c, rng);
        if (!ro) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        ref::CallThis<void>(kChooseShooterAction, Vp(s.cm), Vp(s.Stack(us)), uint32_t(simulated), side);
        const std::string d = DiffWorld(s, ours, snapshot);
        if (ours.b.nextAction >= 0 && ours.b.nextAction < 11) ++actions[size_t(ours.b.nextAction)];
        strongWallShots += strongWalls && ours.b.nextAction == 9;
        runs.Check(d.empty(), "it " + Str(it) + " us " + Str(int(us.side)) + "/" + Str(int(us.index)) + " type " +
                                  Str(b.At(us).type) + ": " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  chooseShooterAction %d (shoot %d, defend %d, wall %d), refused %d\n", runs.runs, actions[7],
                actions[3], actions[9], refused);
    std::printf("  cyclopes in sieges with every wall above 100 hit points (OU-3) %d, wall shots %d\n", strongWallCases,
                strongWallShots);
    CHECK(strongWallShots > 0);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
}

// combatManager::simulateCombat (h3/combat/ai_melee) with simulateActions, simulateMeleeAttack and
// simulateSimpleAttack: the AI's look-ahead over a round — every stack's simulated choice (melee and shooting) and the
// expected damage it deals — for one side or both (surrender check), at all difficulties, on random battles with
// shooters, multi-headed and breathing stacks, fire shields. Compared: the whole combat manager and the RNG.
TEST(Diff_CombatAi_Simulate) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kSimulateCombat = {0x422bc0, 0x422af0};  // thiscall cm::(side, bool checkingSurrender)
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::vector<int32_t> special;
    for (size_t k = 0; k < s.stats.size(); ++k)
        if (s.stats[k].flags & ((1u << 19) | (1u << 3) | (1u << 2))) special.push_back(int32_t(k));
    std::mt19937 r(1717);
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, expected = 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        b.waitPhase = uint8_t(r() % 5 == 0);
        f.siege = 0;
        f.hasTown = false;
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
                if (r() % 5 == 0 && !special.empty()) {
                    const int32_t type = special[r() % special.size()];
                    const uint32_t wide = st.info.flags & kDoubleWide;
                    st.type = type;
                    st.info = s.stats[size_t(type)];
                    st.info.flags = (st.info.flags & ~kDoubleWide) | wide;
                }
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const bool checking = r() % 2;
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        CombatSearch q;
        if (!SimulateCombat(ours.b, q, side, checking, difficulty, pk, c, rng)) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        ref::CallThis<void>(kSimulateCombat, Vp(s.cm), side, uint32_t(checking));
        const std::string d = DiffWorld(s, ours, snapshot);
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) expected += ours.b.stacks[size_t(sd)][size_t(i)].aiExpectedDamage > 0;
        runs.Check(d.empty(), "it " + Str(it) + " side " + Str(side) + " checking " + Str(int(checking)) + ": " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  simulateCombat %d (stacks expecting damage %d), refused %d\n", runs.runs, expected, refused);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
}

// cov20: a living double-wide stack on the grid moved to an edge column, turned round so its head is in column 0 (the
// tail in column 1) or column 16 (the tail in 15), as a wide stack at the field's edge stands after turning to strike
// backwards; false when no free pair of cells is found.
static bool TurnAtEdge(Battle& b, StackRef t, std::mt19937& rg) {
    BattleStack& st = b.At(t);
    BattleField& f = b.field;
    if (!(st.info.flags & kDoubleWide) || (st.info.flags & kStackGone) || !OnGrid(st.position)) return false;
    const int32_t old = st.position, oldSecond = old + (st.orientation != 0 ? 1 : -1);
    auto mine = [&](int32_t h) { return f.cellSide[size_t(h)] == t.side && f.cellIndex[size_t(h)] == t.index; };
    const int32_t row0 = int32_t(rg() % 11);
    for (int k = 0; k < 11; ++k) {
        const int32_t row = (row0 + k) % 11;
        const bool left = rg() % 2 == 0;
        const int32_t head = row * kHexColumns + (left ? 0 : 16), tail = head + (left ? 1 : -1);
        if ((f.cellSide[size_t(head)] >= 0 && !mine(head)) || (f.cellSide[size_t(tail)] >= 0 && !mine(tail))) continue;
        for (int32_t h : {old, oldSecond})
            if (OnGrid(h) && mine(h)) {
                f.cellSide[size_t(h)] = -1;
                f.cellIndex[size_t(h)] = -1;
                f.cellSecondHex[size_t(h)] = -1;
            }
        st.position = head;
        st.orientation = left ? 1 : 0;
        for (int32_t h : {head, tail}) {
            f.cellSide[size_t(h)] = t.side;
            f.cellIndex[size_t(h)] = t.index;
        }
        f.cellSecondHex[size_t(head)] = left ? 0 : 1;  // as RandomWorld marks the pair by the orientation
        f.cellSecondHex[size_t(tail)] = left ? 1 : 0;
        return true;
    }
    return false;
}

// combatManager::doCompAI and berserkAttack (h3/combat/ai_melee): the computer's choice for the acting stack
// (shooters, the ballista, walkers, flyers; not simulated, so the shooter defense, running and the castle wall walk
// take part; creature spells are refused) and a berserk stack's attack on a random stack. Compared: the whole combat
// manager and the RNG.
TEST(Diff_CombatAi_CompAi) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kDoCompAi = {0x422370, 0x4222a0};       // thiscall cm::(side)
    const ref::Addr kBerserkAttack = {0x422440, 0x422370};  // thiscall cm::(army*, army*)
    const ref::Addr kGoBerserk = {0x4453f0, 0};             // thiscall army::goBerserk() (GOG 0x4456d0)
    constexpr uint32_t kGameDifficulty = 0x1f6d8, kCmArmyGroups = 0x54c4;
    // The game's difficulty is set per case: restored at the end (later tests read it).
    const uint8_t savedDifficulty = s.Game()[kGameDifficulty];
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(1818);
    std::mt19937 rg(2020);  // cov20's goBerserk cases and edge targets
    int goes = 0, goAlone = 0, goShooters = 0, edgeTargets = 0;
    h3::Random rng;
    Counter comp, berserk, rngs;
    int placed = 0, meleePlaced = 0, berserkPlaced = 0;
    int refused = 0;
    std::array<int, 13> actions{};
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = uint8_t(r() % 5 == 0);  // placeShooter and the melee placement (moveToward)
        b.placementDepth = int32_t(r() % 4);
        b.waitPhase = uint8_t(r() % 5 == 0);
        f.siege = r() % 4 == 0 ? int32_t(1 + r() % 3) : 0;
        f.hasTown = f.siege > 0;
        f.townType = uint8_t(r() % 9);
        f.hasMoat = 0;
        for (int32_t& wl : b.wallLevel) wl = r() % 3 ? int32_t(r() % 3) : 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef us = PickStack(r, b, side);
        if (us.Null()) continue;
        b.currentMonSide = us.side;
        b.currentMonIndex = us.index;
        const bool doBerserk = r() % 3 == 0;
        const StackRef target = PickStack(r, b);
        if (doBerserk && (target.Null() || target == us)) continue;
        // cov20 (its own stream): one choice in four army::goBerserk itself (GOG 0x4456d0: the target list, the shot
        // with a hypnotized shooter's 1 - side and Forgetfulness below advanced, or berserkAttack), a third of those with
        // every other stack gone (no target: defend); berserkAttack on a double-wide target turned round at the edge
        // column (its head in column 0 or 16, the tail next to it: berserkAttack aims at getSecondGridIndex).
        const bool doGo = !doBerserk && rg() % 4 == 0;
        if (doGo && rg() % 3 == 0) {
            ++goAlone;
            for (int k = 0; k < 2; ++k)
                for (int i = 0; i < b.stackCount[size_t(k)]; ++i)
                    if (StackRef{int8_t(k), int8_t(i)} != us) b.stacks[size_t(k)][size_t(i)].info.flags |= kStackGone;
        }
        if (doGo && rg() % 2 == 0) {  // a hypnotized shooter with shots, now and then under Forgetfulness
            BattleStack& st = b.At(us);
            st.info.flags |= kShooter;
            st.info.shots = int32_t(1 + rg() % 12);
            st.spellDuration[kSpellHypnotize] = int32_t(1 + rg() % 3);
            st.spellDuration[kSpellForgetfulness] = rg() % 2 ? int32_t(1 + rg() % 3) : 0;
            st.forgetfulnessLevel = int32_t(rg() % 4);
            ++goShooters;
        }
        if (doBerserk && rg() % 2 == 0 && TurnAtEdge(b, target, rg)) ++edgeTargets;
        WriteWorld(s, w);
        Put32(s.cm + kCmArmyGroups, 0);
        Put32(s.cm + kCmArmyGroups + 4, 0);
        uint8_t* obs = ImageNew(0x18);
        obs[9] = uint8_t(b.obstacles[0].ownerSide);
        Put32(s.cm + 0x13d58 + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + 0x13d58 + 8, uint32_t(uintptr_t(obs + 0x18)));
        Put32(s.cm + 0x13d58 + 12, uint32_t(uintptr_t(obs + 0x18)));
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        CombatSearch q;
        const std::optional<bool> ro = doBerserk ? BerserkAttack(ours.b, q, us, target, difficulty, pk, rng)
                                       : doGo    ? GoBerserk(ours.b, q, us, difficulty, pk, c, rng)
                                                 : DoCompAi(ours.b, q, difficulty, pk, c, rng);
        if (!ro) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        if (doBerserk)
            ref::CallThis<void>(kBerserkAttack, Vp(s.cm), Vp(s.Stack(us)), Vp(s.Stack(target)));
        else if (doGo)
            ref::CallThis<void>(kGoBerserk, Vp(s.Stack(us)));
        else
            ref::CallThis<void>(kDoCompAi, Vp(s.cm), side);
        const std::string d = DiffWorld(s, ours, snapshot);
        if (ours.b.nextAction >= 0 && ours.b.nextAction < 13) ++actions[size_t(ours.b.nextAction)];
        if (!doBerserk && ours.b.tacticsPhase) {
            ++placed;
            const std::optional<bool> shoots = CanShoot(w.b, us, StackRef{}, c);
            if (shoots && !*shoots && w.b.At(us).type != 0x92 && ours.b.nextAction == 2) ++meleePlaced;
        }
        if (doBerserk && ours.b.tacticsPhase) ++berserkPlaced;
        goes += doGo;
        (doBerserk || doGo ? berserk : comp).Check(d.empty(), "it " + Str(it) + " us " + Str(int(us.side)) + "/" +
                                                          Str(int(us.index)) + ": " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  doCompAI %d (in tactics %d, melee placed %d), berserkAttack %d (in tactics %d; move %d, defend %d, attack %d, shoot %d, wait %d, wall %d, none %d), "
                "refused %d\n",
                comp.runs, placed, meleePlaced, berserk.runs, berserkPlaced, actions[2], actions[3], actions[6], actions[7], actions[8], actions[9],
                actions[12], refused);
    std::printf("  cov20: goBerserk %d (alone %d, hypnotized shooters %d), berserkAttack on a wide target turned at the edge %d\n", goes, goAlone,
                goShooters, edgeTargets);
    for (const Counter* k : {&comp, &berserk, &rngs}) CHECK_EQ(k->bad, 0);
    CHECK(meleePlaced > 0 && berserkPlaced > 0);
}
