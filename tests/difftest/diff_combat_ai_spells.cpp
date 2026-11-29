// Diff tests of the AI spellcaster (h3/combat/ai_spellcaster, ai_spell_value) on the shared stand (combat_stand.h).
#include "difftest/combat_stand.h"

#include <map>

using namespace combat_stand;

// type_AI_spellcaster's construction (h3/combat/ai_spellcaster): the simulation, both sides' AI targets,
// findEnemyAttacks (setMeleeEnemies — which only ever reads the first stack —, addEnemy, setWorstEnemies) for the
// caster and its enemy's view; the image's object built by its constructor and compared field by field with the army
// pointers read as indices, then the combat manager and the RNG.
TEST(Diff_CombatAi_Spellcaster) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kCtor = {0x436610, 0x436ec0};  // thiscall (cm*, side, u8 creatureSpell)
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
    std::mt19937 r(1919);
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, likely = 0, threatened = 0;
    std::mt19937 r22(2222);  // coverage round 22's cases (their own stream)
    int emptyEnemies = 0;
    for (int it = 0; it < test::Cases(2000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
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
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const bool creatureSpell = r() % 2;
        if (r22() % 8 == 0) {
            // Coverage round 22 (its own stream): one side without stacks (a hero with an empty army from a
            // hex-edited map). The deputy caster (for the other side, inlined in the constructor) checks the
            // caster's own side: with the caster's side empty its checkSimulation finds no stack at all and takes
            // the win-likely arm before findEnemyAttacks (GOG 0x436bc0); with the other side empty, the caster's
            // own checkSimulation does.
            b.stackCount[size_t(r22() % 2 ? side : 1 - side)] = 0;
            ++emptyEnemies;
        }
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
        const std::optional<std::unique_ptr<AiSpellcaster>> a =
            MakeAiSpellcaster(ours.b, q, side, creatureSpell, difficulty, pk, c, rng);
        if (!a) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* ia = ImageNew(0x410);
        ref::CallThis<void*>(kCtor, Vp(ia), Vp(s.cm), side, uint32_t(creatureSpell));
        std::string d = DiffWorld(s, ours, snapshot);
        auto army = [&](uint32_t p) -> uint32_t {
            if (!p) return 0;
            return (p - uint32_t(uintptr_t(s.cm)) - kStacksOffset) / kBattleStackSize + 1;
        };
        auto compare = [&](const uint8_t* o, const AiSpellcaster& m, const char* who) {
            const char* bad = nullptr;
            if (int32_t(U32At(o + 0xc)) != m.side) bad = "side";
            else if (U32At(o + 0x14) != m.enemyCanAttack) bad = "enemyCanAttack";
            else if (U32At(o + 0x18) != m.canBeAttacked) bad = "canBeAttacked";
            else if (o[0x1c] != m.winLikely) bad = "winLikely";
            else if (o[0x1d] != m.isCreatureSpell) bad = "creatureSpell";
            else if (int32_t(U32At(o + 0x20)) != m.estimate.lowestAttack || int32_t(U32At(o + 0x2c)) != m.estimate.friendlyValue)
                bad = "estimate";
            for (int arr = 0; arr < 3 && !bad; ++arr) {
                const auto& v = arr == 0 ? m.meleeEnemies : arr == 1 ? m.attacks : m.worstEnemies;
                for (size_t i = 0; i < 20 && !bad; ++i) {
                    const uint8_t* e = o + 0x50 + arr * 0x140 + i * 0x10;
                    if (army(U32At(e)) != v[i].enemy || int32_t(U32At(e + 4)) != v[i].damage ||
                        int32_t(U32At(e + 8)) != v[i].count || int32_t(U32At(e + 0xc)) != v[i].totalDamage)
                        bad = arr == 0 ? "meleeEnemies" : arr == 1 ? "attacks" : "worstEnemies";
                }
            }
            if (bad) d += std::string(who) + " " + bad + " ";
        };
        compare(ia, **a, "caster");
        const uint8_t* ie = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(ia + 0x48)));
        if (ie) compare(ie, *(*a)->enemyCaster, "enemy");
        else d += "no enemy caster ";
        likely += (*a)->winLikely;
        threatened += (*a)->canBeAttacked != 0;
        runs.Check(d.empty(), "it " + Str(it) + " side " + Str(side) + ": " + d);
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  type_AI_spellcaster %d (win likely %d, threatened %d), refused %d\n", runs.runs, likely, threatened,
                refused);
    std::printf("  an enemy side without stacks (cov22) %d\n", emptyEnemies);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
}

// type_AI_spellcaster's damage valuations (h3/combat/ai_spellcaster): getDamageValue, getDamageSpellValue,
// getMassDamageEffect, getAreaEffectValue, getChainLightningValue and considerChainLightning on the image's caster
// (built by its constructor) and ours, with random spells, masteries, powers, hexes and targets; then the combat
// manager (the effect marks the area and chain valuations leave).
TEST(Diff_CombatAi_SpellDamageValues) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kCtor = {0x436610, 0x436ec0};
    const ref::Addr kDamageValue = {0x436a80, 0x437330};       // (spell, base, hero*, army*) -> long
    const ref::Addr kDamageSpellValue = {0x436bb0, 0x437460};  // (army*, type_enchant_data) -> long
    const ref::Addr kMassEffect = {0x436c00, 0x4374b0};        // (enemy, friendly) -> long
    const ref::Addr kAreaValue = {0x436c90, 0x437540};         // (spell, base, mastery, hex) -> long
    const ref::Addr kChainValue = {0x436de0, 0x437690};        // (power, mastery, army*) -> long
    const ref::Addr kConsiderChain = {0x436f60, 0x437810};     // (type_spell_choice&)
    struct EnchantData {
        int32_t spell, mastery, power, duration;
        uint32_t checkResistance;
    };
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
    std::mt19937 r(2020);
    h3::Random rng;
    Counter damage, spellValue, mass, area, chain, consider, world;
    int refused = 0;
    std::mt19937 r22(2222);  // coverage round 22's cases (their own stream)
    int berserkAreas = 0;
    for (int it = 0; it < test::Cases(1200); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        f.siege = 0;
        f.hasTown = false;
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int sk : {14, 15, 16, 17, 25}) w.heroes[k].secSkill[sk] = combat_stand::SkillLevel(r, sk);
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 30, 31, 32, 33, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.slowEffect = 0.5f;
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const bool creatureSpell = r() % 2;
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
        const std::optional<std::unique_ptr<AiSpellcaster>> a =
            MakeAiSpellcaster(ours.b, q, side, creatureSpell, difficulty, pk, c, rng);
        if (!a) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* ia = ImageNew(0x410);
        ref::CallThis<void*>(kCtor, Vp(ia), Vp(s.cm), side, uint32_t(creatureSpell));
        bool ok = true;
        for (int n = 0; n < 12 && ok; ++n) {
            const StackRef t = PickStack(r, ours.b);
            if (t.Null()) break;
            const int32_t op = int32_t(r() % 6);
            const int32_t mastery = int32_t(r() % 4), power = int32_t(r() % 20);
            if (op == 0) {
                const int32_t spell = std::array<int32_t, 9>{0x0f, 0x10, 0x11, 0x12, 0x39, 0x13, 0x18, 0x19, 0x1a}[r() % 9];
                const int32_t base = int32_t(r() % 300);
                const std::optional<int32_t> o = AiDamageValue(ours.b, **a, spell, base, t, c);
                if (!o) { ok = false; break; }
                const int32_t i = ref::CallThis<int32_t>(kDamageValue, Vp(ia), spell, base, nullptr, Vp(s.Stack(t)));
                damage.Check(i == *o, "spell " + Str(spell) + " base " + Str(base) + ": " + Str(i) + "/" + Str(*o));
            } else if (op == 1) {
                SpellChoice sc;
                sc.spell = std::array<int32_t, 5>{0x0f, 0x10, 0x11, 0x12, 0x39}[r() % 5];
                sc.mastery = mastery;
                sc.power = power;
                const std::optional<int32_t> o = AiDamageSpellValue(ours.b, **a, t, sc, c);
                if (!o) { ok = false; break; }
                const EnchantData ed{sc.spell, mastery, power, power, 1};
                const int32_t i = ref::CallThis<int32_t>(kDamageSpellValue, Vp(ia), Vp(s.Stack(t)), ed);
                spellValue.Check(i == *o, "spell " + Str(sc.spell) + ": " + Str(i) + "/" + Str(*o));
            } else if (op == 2) {
                const int32_t e = int32_t(r() % 20000) - 2000, fr = int32_t(r() % 20000) - 2000;
                const int32_t o = AiMassDamageEffect(**a, e, fr);
                const int32_t i = ref::CallThis<int32_t>(kMassEffect, Vp(ia), e, fr);
                mass.Check(i == o, "mass " + Str(e) + "," + Str(fr) + ": " + Str(i) + "/" + Str(o));
            } else if (op == 3) {
                int32_t spell = 0x14 + int32_t(r() % 4);
                // Coverage round 22 (its own stream): Berserk (59) one time in five: markAreaEffect's own arm
                // (markBerserkAreaEffect, GOG 0x5a492b), the one the human's aim and the cast use; the AI's area
                // valuation is the stand's way to call it.
                if (r22() % 5 == 0) {
                    spell = 0x3b;
                    ++berserkAreas;
                }
                const int32_t base = int32_t(r() % 300), hex = int32_t(r() % kHexCount);
                const std::optional<int32_t> o = AiAreaEffectValue(ours.b, **a, spell, base, mastery, hex, c);
                if (!o) { ok = false; break; }
                const int32_t i = ref::CallThis<int32_t>(kAreaValue, Vp(ia), spell, base, mastery, hex);
                area.Check(i == *o, "area " + Str(spell) + " hex " + Str(hex) + ": " + Str(i) + "/" + Str(*o));
            } else if (op == 4) {
                const std::optional<int32_t> o = AiChainLightningValue(ours.b, **a, power, mastery, t, c);
                if (!o) { ok = false; break; }
                const int32_t i = ref::CallThis<int32_t>(kChainValue, Vp(ia), power, mastery, Vp(s.Stack(t)));
                chain.Check(i == *o, "chain from " + Str(int(t.side)) + "/" + Str(int(t.index)) + ": " + Str(i) + "/" + Str(*o));
            } else {
                SpellChoice sc;
                sc.spell = 0x13;
                sc.mastery = mastery;
                sc.power = power;
                sc.duration = power;
                if (!ConsiderChainLightning(ours.b, **a, sc, c)) { ok = false; break; }
                uint8_t* ic = ImageNew(0x24);
                Put32(ic, 0x13);
                Put32(ic + 4, uint32_t(mastery));
                Put32(ic + 8, uint32_t(power));
                Put32(ic + 0xc, uint32_t(power));
                ic[0x10] = 1;
                Put32(ic + 0x14, uint32_t(-1));
                Put32(ic + 0x18, uint32_t(-1));
                ref::CallThis<void>(kConsiderChain, Vp(ia), Vp(ic));
                consider.Check(int32_t(U32At(ic + 0x14)) == sc.target && int32_t(U32At(ic + 0x1c)) == sc.value &&
                                   ic[0x20] == sc.castNow,
                               "consider chain: target " + Str(int32_t(U32At(ic + 0x14))) + "/" + Str(sc.target) +
                                   " value " + Str(int32_t(U32At(ic + 0x1c))) + "/" + Str(sc.value));
            }
        }
        if (!ok) {
            ++refused;
            continue;
        }
        world.Check(DiffWorld(s, ours, snapshot).empty(), "it " + Str(it) + " world");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::printf("  getDamageValue %d, getDamageSpellValue %d, getMassDamageEffect %d, getAreaEffectValue %d, "
                "getChainLightningValue %d, considerChainLightning %d, refused %d\n",
                damage.runs, spellValue.runs, mass.runs, area.runs, chain.runs, consider.runs, refused);
    std::printf("  Berserk's area valued (cov22) %d\n", berserkAreas);
    for (const Counter* k : {&damage, &spellValue, &mass, &area, &chain, &consider, &world}) CHECK_EQ(k->bad, 0);
}

// type_AI_spellcaster's enchantment valuations (h3/combat/ai_enchant): the image's getEnchantmentFunction picks the
// valuation, called on the image's caster (built by its constructor) and compared with AiEnchantValue for random
// spells, masteries, durations and resistance checks on random stacks; then the combat manager.
TEST(Diff_CombatAi_EnchantValues) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kCtor = {0x436610, 0x436ec0};
    const ref::Addr kEnchantFunction = {0x43b2e0, 0x43bb90};  // (spell) -> the member pointer (4 bytes)
    const ref::Addr kConsiderSingle = {0x43a2c0, 0x43ab70};      // (type_spell_choice&, group)
    const ref::Addr kConsiderEnchantment = {0x43a560, 0x43ae10};  // (type_spell_choice&, group)
    struct EnchantData {
        int32_t spell, mastery, power, duration;
        uint32_t checkResistance;
    };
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
    std::mt19937 r(2121);
    h3::Random rng;
    Counter values, consider, world;
    std::array<int, 81> nonzero{};
    int refused = 0, refusedCaster = 0;
    std::mt19937 r22(2222);  // coverage round 22's cases (their own stream)
    int weakEnemies = 0;
    int sorrows = 0;
    std::map<std::string, int> refusedBy;  // spell/mastery of a refused valuation
    for (int it = 0; it < test::Cases(1500); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        s.Game()[kGameDifficulty] = uint8_t(difficulty);
        b.tacticsPhase = 0;
        f.siege = 0;
        f.hasTown = false;
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int sk : {14, 15, 16, 17, 25}) w.heroes[k].secSkill[sk] = combat_stand::SkillLevel(r, sk);
            if (r() % 2) {
                w.heroes[k].bodyArtifacts[17].id = 0;  // a spellbook
                for (int sl : {7, 8, 9}) if (w.heroes[k].bodyArtifacts[sl].id == 0x7e) w.heroes[k].bodyArtifacts[sl].id = -1;
                w.heroes[k].spellPoints = int16_t(r() % 60);
            }
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 30, 31, 32, 33, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.morale = int32_t(r() % 9) - 4;
                st.luck = int32_t(r() % 9) - 4;
                if (r() % 3 == 0) st.info.flags |= 1u << 26;  // done
                for (int32_t& lv : st.spellLevel) lv = int32_t(r() % 4);
                st.slowEffect = 0.5f;
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const bool creatureSpell = r() % 2;
        int32_t sorrowOn = -1;  // coverage round 22: the own stack to value Sorrow on (the Ballista's index)
        if (r22() % 4 == 0) {
            // Coverage round 22 (its own stream): the other side down to one creature per stack, so the
            // constructor's simulation leaves the caster's side winning (winLikely) while those stacks can still
            // reach it: getSorrowValue's winLikely arm (GOG 0x43831a), getCounterstrokeValue's and others'.
            for (int32_t i = 0; i < b.stackCount[size_t(1 - side)]; ++i) b.stacks[size_t(1 - side)][size_t(i)].count = 1;
            // One of them a Ballista (146): a siege weapon, which checkSimulation leaves out, so it alone keeps the
            // enemy-can-attack bit of its index while the win is likely. Its creatures have no morale (every war
            // machine's traits carry the flag), so getSorrowValue's winLikely test (GOG 0x43831a) is reached only
            // on the caster's own stack of the same index - a call the AI never makes (it values Sorrow on the
            // enemy), which the stand's direct calls do.
            if (r22() % 2) {
                const int32_t k = int32_t(r22() % uint32_t(b.stackCount[size_t(1 - side)]));
                if (k < b.stackCount[size_t(side)]) sorrowOn = k;
                BattleStack& wm = b.stacks[size_t(1 - side)][size_t(k)];
                wm.type = 146;
                wm.info = s.stats[146];
                wm.healthLost = 0;
                wm.info.flags &= ~kStackGone;
            }
            ++weakEnemies;
        }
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
        const char* casterWhy = nullptr;
        const std::optional<std::unique_ptr<AiSpellcaster>> a =
            MakeAiSpellcaster(ours.b, q, side, creatureSpell, difficulty, pk, c, rng, &casterWhy);
        if (!a) {
            ++refused;
            ++refusedCaster;
            ++refusedBy[std::string("caster: ") + (casterWhy ? casterWhy : "?")];
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* ia = ImageNew(0x410);
        ref::CallThis<void*>(kCtor, Vp(ia), Vp(s.cm), side, uint32_t(creatureSpell));
        bool ok = true;
        for (int n = 0; n < 12 && ok; ++n) {
            StackRef t = PickStack(r, ours.b);
            if (t.Null()) break;
            static const int32_t kSpells[] = {75, 28, 36, 41, 62, 74, 43, 65, 58, 42, 47, 15, 16, 17, 18, 57, 73, 61, 51,
                                              29, 56, 49, 52, 54, 71, 48, 44, 30, 33, 31, 32, 27, 55, 50, 53, 46, 45,
                                              72, 10, 38, 34, 35, 37, 59, 60, 34, 35, 37, 59, 60};
            SpellChoice sc;
            sc.spell = kSpells[r() % (sizeof kSpells / sizeof kSpells[0])];
            // Branch completeness: mostly the real masteries, durations and powers; one in eight a value at a limit
            // or out of range (a hacked mastery past expert reads effect[] on, a duration at and past the rounds
            // left, negative and huge powers).
            static const int32_t kMasteries[] = {-2, -1, 4, 5, 7};
            static const int32_t kDurations[] = {-1, 0, 1, 9, 10, 100, 0x7fffffff};
            static const int32_t kPowers[] = {-1, 0, 1, 99, 1000, 0x7fffffff};
            sc.mastery = r() % 8 ? int32_t(r() % 4) : kMasteries[r() % 5];
            sc.power = r() % 8 ? int32_t(r() % 20) : kPowers[r() % 6];
            sc.duration = r() % 8 ? int32_t(r() % 9) : kDurations[r() % 7];
            sc.checkResistance = uint8_t(r() % 2);
            const bool sorrowCase = sorrowOn >= 0;
            if (sorrowCase) {  // coverage round 22: Sorrow on the caster's own stack of the Ballista's index, first
                t = StackRef{int8_t(side), int8_t(sorrowOn)};
                sc.spell = 50;
                sorrowOn = -1;
                ++sorrows;
            }
            if (r() % 4 == 0 && !sorrowCase) {  // considerSingleEnchantment / considerEnchantment
                const bool single = r() % 2;
                const int32_t group = int32_t(r() % 2);
                sc.value = r() % 3 ? 0 : int32_t(r() % 500);
                const SpellChoice before = sc;
                const std::optional<bool> ro = single ? ConsiderSingleEnchantment(ours.b, q, **a, sc, group, pk, c)
                                                      : ConsiderEnchantment(ours.b, q, **a, sc, group, pk, c);
                if (!ro) {
                    ++refusedBy[(single ? "single " : "group ") + Str(sc.spell) + "/" + Str(sc.mastery)];
                    ok = false;
                    break;
                }
                uint8_t* ic = ImageNew(0x24);
                Put32(ic, uint32_t(before.spell));
                Put32(ic + 4, uint32_t(before.mastery));
                Put32(ic + 8, uint32_t(before.power));
                Put32(ic + 0xc, uint32_t(before.duration));
                ic[0x10] = before.checkResistance;
                Put32(ic + 0x14, uint32_t(before.target));
                Put32(ic + 0x18, uint32_t(before.secondTargetHex));
                Put32(ic + 0x1c, uint32_t(before.value));
                ic[0x20] = before.castNow;
                ref::CallThis<void>(single ? kConsiderSingle : kConsiderEnchantment, Vp(ia), Vp(ic), group);
                consider.Check(int32_t(U32At(ic + 0x14)) == sc.target && int32_t(U32At(ic + 0x1c)) == sc.value &&
                                   ic[0x20] == sc.castNow,
                               "it " + Str(it) + (single ? " single " : " group ") + Str(sc.spell) + " side " +
                                   Str(group) + ": target " + Str(int32_t(U32At(ic + 0x14))) + "/" + Str(sc.target) +
                                   " value " + Str(int32_t(U32At(ic + 0x1c))) + "/" + Str(sc.value) + " now " +
                                   Str(int(ic[0x20])) + "/" + Str(int(sc.castNow)));
                continue;
            }
            const std::optional<int32_t> o = AiEnchantValue(ours.b, q, **a, t, sc, pk, c);
            if (!o) {
                ++refusedBy[Str(sc.spell) + "/" + Str(sc.mastery)];
                ok = false;
                break;
            }
            const EnchantData ed{sc.spell, sc.mastery, sc.power, sc.duration, sc.checkResistance};
            const uint32_t fn = ref::CallThis<uint32_t>(kEnchantFunction, Vp(ia), sc.spell);
            const int32_t i = ref::CallThis<int32_t>(fn, Vp(ia), Vp(s.Stack(t)), ed);
            if (*o) ++nonzero[size_t(sc.spell)];
            values.Check(i == *o, "it " + Str(it) + " spell " + Str(sc.spell) + " mastery " + Str(sc.mastery) +
                                      " duration " + Str(sc.duration) + " power " + Str(sc.power) + " resist " +
                                      Str(int(sc.checkResistance)) + " side " + Str(side) + " type " +
                                      Str(ours.b.At(t).type) + " count " + Str(ours.b.At(t).count) + " on " +
                                      Str(int(t.side)) + "/" +
                                      Str(int(t.index)) + ": " + Str(i) + "/" + Str(*o));
        }
        if (!ok) {
            ++refused;
            continue;
        }
        world.Check(DiffWorld(s, ours, snapshot).empty(), "it " + Str(it) + " world");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::string seen;
    for (int sp = 0; sp < 81; ++sp)
        if (nonzero[size_t(sp)]) seen += " " + Str(sp) + ":" + Str(nonzero[size_t(sp)]);
    std::string why;
    for (const auto& e : refusedBy) why += " " + e.first + ":" + Str(e.second);
    std::printf("  enchantment values %d, refused %d (the caster %d; by spell/mastery:%s); non-zero by spell:%s\n",
                values.runs, refused, refusedCaster, why.c_str(), seen.c_str());
    std::printf("  considerSingleEnchantment/considerEnchantment %d\n", consider.runs);
    std::printf("  enemy sides of one creature per stack (cov22) %d, Sorrow on the Ballista's index %d\n", weakEnemies,
                sorrows);
    for (const Counter* k : {&values, &consider, &world}) CHECK_EQ(k->bad, 0);
}

// type_AI_spellcaster's considerSpell (h3/combat/ai_consider): every spell's choice (Teleport through chooseMeleeAction,
// Resurrection, Animate Dead, Sacrifice, Earthquake in sieges, the summonings, Dispel and the enchantments, the
// damage spells) on the image's caster and ours; the choices, then the combat manager and the RNG.
TEST(Diff_CombatAi_ConsiderSpell) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kCtor = {0x436610, 0x436ec0};
    const ref::Addr kConsiderSpell = {0x43b770, 0x43c020};  // (type_spell_choice&)
    const ref::Addr kOgreMage = {0x43bf80, 0x43c830};       // (army*) -> long
    const ref::Addr kCaliph = {0x43c0f0, 0x43c9a0};         // (army*) -> long
    const ref::Addr kFaerieDragon = {0x43c270, 0x43cb20};   // (hex, power, spell) -> long
    const ref::Addr kCastSpell = {0x43c450, 0x43cd00};      // (bool retreating) -> bool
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
    std::mt19937 r(2222);
    h3::Random rng;
    Counter values, creature, cast, world, rngs;
    int castChosen = 0;
    std::mt19937 r22(2222);  // coverage round 22's cases (their own stream)
    int walledSieges = 0;
    std::array<int, 81> nonzero{};
    int refused = 0;
    for (int it = 0; it < test::Cases(1500); ++it) {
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
        f.hasTown = false;
        const bool standing = r() % 2;
        for (int32_t& wl : b.wallLevel) wl = int32_t(standing ? 1 + r() % 2 : r() % 3);
        for (int k = 0; k < 2; ++k) {
            static const int32_t kSummoned[] = {-1, -1, 0x70, 0x71, 0x72, 0x73};
            b.summonedElemental[size_t(k)] = kSummoned[r() % 6];
        }
        f.hasMoat = 0;
        b.obstacles.resize(1);
        b.obstacleIndex.fill(0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = false;
            for (int sk : {14, 15, 16, 17, 25}) w.heroes[k].secSkill[sk] = combat_stand::SkillLevel(r, sk);
            if (r() % 2) {
                w.heroes[k].bodyArtifacts[17].id = 0;  // a spellbook
                for (int sl : {7, 8, 9}) if (w.heroes[k].bodyArtifacts[sl].id == 0x7e) w.heroes[k].bodyArtifacts[sl].id = -1;
                w.heroes[k].spellPoints = int16_t(r() % 60);
            }
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                for (int sp : {29, 30, 31, 32, 33, 59, 60, 61, 62, 70, 74})
                    if (r() % 4) st.spellDuration[sp] = 0;
                st.morale = int32_t(r() % 9) - 4;
                st.luck = int32_t(r() % 9) - 4;
                if (r() % 3 == 0) st.info.flags |= 1u << 26;  // done
                for (int32_t& lv : st.spellLevel) lv = int32_t(r() % 4);
                st.slowEffect = 0.5f;
            }
        }
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const bool creatureSpell = r() % 2;
        bool walled = false;
        if (side == 0 && r22() % 3 != 0) {
            // Coverage round 22 (its own stream): the attacker's caster in a siege whose walls stand and block the
            // line of sight (the wall hexes' obstacle bit 2, as setupAndLoadObstacles marks them), no Golden Bow or
            // Bow of the Sharpshooter on its hero: a shooter outside aiming at a stack inside shoots through the
            // wall, and considerEarthquake values it (GOG 0x43bacc).
            f.siege = int32_t(1 + r22() % 3);
            for (int32_t& wl : b.wallLevel) wl = int32_t(1 + r22() % 2);
            for (int row = 0; row < 11; ++row) f.obstacleBits[size_t(s.constants.wallColumns[row])] |= 2;
            for (h3::game::HeroArtifact& art : w.heroes[0].bodyArtifacts)
                if (art.id == 91 || art.id == 137) art = {-1, -1};
            walled = true;
            ++walledSieges;
        }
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
        const std::optional<std::unique_ptr<AiSpellcaster>> a =
            MakeAiSpellcaster(ours.b, q, side, creatureSpell, difficulty, pk, c, rng);
        if (!a) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* ia = ImageNew(0x410);
        ref::CallThis<void*>(kCtor, Vp(ia), Vp(s.cm), side, uint32_t(creatureSpell));
        std::string trace;
        bool ok = true;
        for (int n = 0; n < 6 && ok; ++n) {
            const uint32_t op = r() % 8;
            trace += Str(int(op)) + " ";
            if (op < 3) {  // the creature spell values
                const StackRef t = PickStack(r, ours.b);
                if (t.Null()) continue;
                std::optional<int32_t> o;
                int32_t i = 0;
                std::string what;
                if (op == 0) {
                    o = OgreMageValue(ours.b, q, **a, t, pk, c);
                    if (o) i = ref::CallThis<int32_t>(kOgreMage, Vp(ia), Vp(s.Stack(t)));
                    what = "ogre mage";
                } else if (op == 1) {
                    o = CaliphValue(ours.b, q, **a, t, pk, c);
                    if (o) i = ref::CallThis<int32_t>(kCaliph, Vp(ia), Vp(s.Stack(t)));
                    what = "caliph";
                } else {
                    const int32_t hex = r() % 4 ? ours.b.At(t).position : int32_t(r() % kHexCount);
                    if (hex < 0 || hex >= kHexCount) continue;
                    const int32_t power = int32_t(r() % 20);
                    const int32_t spell = std::array<int32_t, 10>{15, 16, 17, 18, 19, 20, 21, 22, 23, 27}[r() % 10];
                    o = FaerieDragonSpellValue(ours.b, **a, hex, power, spell, c);
                    if (o) i = ref::CallThis<int32_t>(kFaerieDragon, Vp(ia), hex, power, spell);
                    what = "faerie dragon " + Str(spell) + " hex " + Str(hex);
                }
                if (!o) { ok = false; break; }
                creature.Check(i == *o, "it " + Str(it) + " " + what + ": " + Str(i) + "/" + Str(*o));
                continue;
            }
            if (op == 3) {  // castSpell, the last call of the case (retreating sets killsOnly)
                if (!(*a)->ourHero) continue;
                const bool retreating = r() % 4 == 0;
                const std::optional<bool> o = CastSpellChoice(ours.b, q, **a, retreating, pk, c, rng);
                if (!o) { ok = false; break; }
                const bool i = ref::CallThis<bool>(kCastSpell, Vp(ia), uint32_t(retreating));
                cast.Check(i == *o, "it " + Str(it) + " castSpell: " + Str(int(i)) + "/" + Str(int(*o)));
                castChosen += *o;
                break;
            }
            SpellChoice sc;
            sc.spell = r() % 4 ? int32_t(10 + r() % 60)
                               : std::array<int32_t, 8>{0x26, 0x27, 0x28, 0x0e, 0x3f, 0x23, 0x42, 0x45}[r() % 8];
            if (walled) {  // coverage round 22: Earthquake first in the walled sieges
                sc.spell = 0x0e;
                walled = false;
            }
            sc.mastery = int32_t(r() % 4);
            sc.power = int32_t(r() % 20);
            sc.duration = int32_t(r() % 9);
            trace += "s" + Str(sc.spell) + "/" + Str(sc.mastery) + " ";
            const SpellChoice before = sc;
            const std::optional<bool> ro = ConsiderSpell(ours.b, q, **a, sc, pk, c, rng);
            if (!ro) { ok = false; break; }
            uint8_t* ic = ImageNew(0x24);
            Put32(ic, uint32_t(before.spell));
            Put32(ic + 4, uint32_t(before.mastery));
            Put32(ic + 8, uint32_t(before.power));
            Put32(ic + 0xc, uint32_t(before.duration));
            ic[0x10] = before.checkResistance;
            Put32(ic + 0x14, uint32_t(before.target));
            Put32(ic + 0x18, uint32_t(before.secondTargetHex));
            Put32(ic + 0x1c, uint32_t(before.value));
            ic[0x20] = before.castNow;
            ref::CallThis<void>(kConsiderSpell, Vp(ia), Vp(ic));
            if (sc.value) ++nonzero[size_t(sc.spell)];
            values.Check(int32_t(U32At(ic + 0x14)) == sc.target && int32_t(U32At(ic + 0x18)) == sc.secondTargetHex &&
                             int32_t(U32At(ic + 0x1c)) == sc.value && ic[0x20] == sc.castNow,
                         "[" + trace + "] " + "it " + Str(it) + " spell " + Str(sc.spell) + " mastery " + Str(sc.mastery) + ": target " +
                             Str(int32_t(U32At(ic + 0x14))) + "/" + Str(sc.target) + " second " +
                             Str(int32_t(U32At(ic + 0x18))) + "/" + Str(sc.secondTargetHex) + " value " +
                             Str(int32_t(U32At(ic + 0x1c))) + "/" + Str(sc.value) + " now " + Str(int(ic[0x20])) +
                             "/" + Str(int(sc.castNow)));
        }
        if (!ok) {
            ++refused;
            continue;
        }
        world.Check(DiffWorld(s, ours, snapshot).empty(), "it " + Str(it) + " world: " + DiffWorld(s, ours, snapshot));
        rngs.Check(SameRng(rng), "it " + Str(it) + " rng");
    }
    *pfSlot = savedPf;
    s.Game()[kGameDifficulty] = savedDifficulty;
    std::string seen;
    for (int sp = 0; sp < 81; ++sp)
        if (nonzero[size_t(sp)]) seen += " " + Str(sp) + ":" + Str(nonzero[size_t(sp)]);
    std::printf("  considerSpell %d, refused %d; non-zero by spell:%s\n", values.runs, refused, seen.c_str());
    std::printf("  creature spell values %d, castSpell %d (cast %d)\n", creature.runs, cast.runs, castChosen);
    std::printf("  sieges with the walls blocking the shots (cov22) %d\n", walledSieges);
    for (const Counter* k : {&values, &creature, &cast, &world, &rngs}) CHECK_EQ(k->bad, 0);
}
