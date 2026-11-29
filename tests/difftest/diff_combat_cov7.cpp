// Branch coverage round 7 of the combat files: the random battle tests run again under generator biases (states the
// plain generators draw seldom: hypnotized and berserk stacks, stacks on the edge columns, stacks of one creature,
// zero speed / damage / shots), and direct cases of small functions with every argument value.
#include "difftest/combat_stand.h"
#include "h3/combat/human.h"

using namespace combat_stand;

namespace {

// Runs the registered test `name` (its checks count for the running test).
bool RunRegistered(const char* name) {
    for (const test::Case& c : test::Registry())
        if (std::string(c.name) == name) {
            c.fn();
            return true;
        }
    return false;
}

void BiasedRun(const std::initializer_list<const char*>& names, const std::initializer_list<int>& biases, int divisor) {
    const char* self = test::Current().name;
    for (int bias : biases) {
        g_bias = bias;
        test::CaseDivisor() = divisor;
        for (const char* name : names) {
            const int before = test::Current().failures;
            std::printf("  bias %d: %s\n", bias, name);
            std::fflush(stdout);
            const bool found = RunRegistered(name);
            CHECK(found);
            if (test::Current().failures != before) std::printf("  bias %d: %s FAILED\n", bias, name);
            test::Current().skipped = false;
        }
    }
    g_bias = 0;
    test::CaseDivisor() = 1;
    test::Current().name = self;
}

}  // namespace

// The attack, turn, spell and movement tests under the biases (combat_stand.h g_bias).
TEST(Diff_Combat_Biased) {
    BiasedRun({"Diff_CombatAttack_Attacks", "Diff_CombatAttack_Abilities", "Diff_CombatAttack_Turn",
               "Diff_CombatAttack_CastSpell", "Diff_CombatAttack_Spells", "Diff_CombatAttack_Walk",
               "Diff_CombatAttack_Movement", "Diff_CombatAttack_CanCastAt", "Diff_CombatAttack_SpellHelpers",
               "Diff_CombatAttack_ValidSpellTarget", "Diff_CombatAttack_SetNextArmy",
               "Diff_CombatAttack_CreatureSpellUseful"},
              {kBiasHypnotized, kBiasEdges | kBiasOnes, kBiasZeros | kBiasHypnotized, kBiasMachines}, 2);
}

// The battle loop, the human's commands, the victory and the siege tests under the biases (all their cases: their own
// checks count rare events).
TEST(Diff_CombatLoop_Biased) {
    BiasedRun({"Diff_CombatLoop", "Diff_CombatHuman_Commands", "Diff_CombatVictory", "Diff_CombatAttack_Siege",
               "Diff_CombatAttack_Obstacles", "Diff_CombatAttack_Path", "Diff_CombatCastleTowers",
               "Diff_CombatAutoResolve"},
              {kBiasHypnotized | kBiasOnes, kBiasMachines | kBiasZeros, kBiasMachines | kBiasEdges}, 1);
}

// The combat AI's tests under the biases.
TEST(Diff_CombatAi_Biased) {
    BiasedRun({"Diff_CombatAi_Values", "Diff_CombatAi_Targets", "Diff_CombatAi_AttackHex", "Diff_CombatAi_EnemyAttacks",
               "Diff_CombatAi_FriendlyArmies", "Diff_CombatAi_SpellValue", "Diff_CombatAi_MeleeHelpers",
               "Diff_CombatAi_MeleeAction", "Diff_CombatAi_ShooterAction", "Diff_CombatAi_Simulate",
               "Diff_CombatAi_CompAi", "Diff_CombatAi_Retreat", "Diff_CombatAi_Spellcaster",
               "Diff_CombatAi_SpellDamageValues", "Diff_CombatAi_EnchantValues", "Diff_CombatAi_ConsiderSpell"},
              {kBiasHypnotized, kBiasEdges | kBiasOnes, kBiasZeros | kBiasHypnotized, kBiasMachines}, 2);
}

// army::cancelSpellType GOG 0x4444d0 with every kind (1 Berserk; 2 Blind, Stone Gaze, Paralyze; others nothing) on
// stacks that hold those spells.
TEST(Diff_CombatCov_CancelSpellType) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const ref::Addr kCancelSpellType = {0x4441f0, 0x444a70};  // thiscall army::(kind)
    std::mt19937 r(7001);
    Counter cancel;
    int refused = 0;
    for (int it = 0; it < test::Cases(2400); ++it) {
        World w;
        RandomWorld(r, s, w);
        const StackRef self = PickStack(r, w.b);
        if (self.Null()) continue;
        BattleStack& st = w.b.At(self);
        for (int32_t spell : {kSpellBerserk, kSpellBlind, kSpellStoneGaze, kSpellParalyze})
            if (r() % 2) {
                if (!st.spellDuration[spell]) st.spellQueue.push_back(spell);
                st.spellDuration[spell] = int32_t(1 + r() % 3);
            }
        static const int32_t kKinds[] = {0, 1, 2, 3, -1, 0x7fffffff};
        const int32_t kind = kKinds[r() % 6];
        WriteWorld(s, w);
        World ours = w;
        if (!CancelSpellType(ours.b, self, kind)) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallThis<void>(kCancelSpellType, Vp(s.Stack(self)), kind);
        const std::string d = DiffWorld(s, ours, before);
        cancel.Check(d.empty(), "cancelSpellType(" + Str(kind) + ") type " + Str(st.type) + ": " + d);
    }
    std::printf("  cancelSpellType %d, refused %d\n", cancel.runs, refused);
    CHECK_EQ(cancel.bad, 0);
}

// combatManager::isComputerAction() GOG 0x474ba0 and isComputerAction(army) 0x474bf0 in a quick combat (the stand's
// hidden battles, every fourth a network game): the computer acts for every stack.
TEST(Diff_CombatCov_IsComputerAction) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;
    const ref::Addr kIsComputerNow = {0x4744d0, 0x474b30};   // thiscall cm::() -> u8
    const ref::Addr kIsComputerArmy = {0x474520, 0x474b80};  // thiscall cm::(army*) -> u8
    std::mt19937 r(7002);
    Counter now, army;
    int refused = 0;
    for (int it = 0; it < test::Cases(2400); ++it) {
        World w;
        RandomWorld(r, s, w);
        const StackRef self = PickStack(r, w.b);
        if (self.Null()) continue;
        WriteWorld(s, w);
        const std::optional<bool> a = IsComputerAction(w.b), b = IsComputerAction(w.b, self);
        if (!a || !b) {
            ++refused;
            continue;
        }
        now.Check((ref::CallThis<uint8_t>(kIsComputerNow, Vp(s.cm)) != 0) == *a, "isComputerAction() it " + Str(it));
        army.Check((ref::CallThis<uint8_t>(kIsComputerArmy, Vp(s.cm), Vp(s.Stack(self))) != 0) == *b,
                   "isComputerAction(army) it " + Str(it) + " type " + Str(w.b.At(self).type));
    }
    std::printf("  isComputerAction() %d, isComputerAction(army) %d, refused %d\n", now.runs, army.runs, refused);
    CHECK_EQ(now.bad, 0);
    CHECK_EQ(army.bad, 0);
}
