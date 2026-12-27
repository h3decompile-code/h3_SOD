// Diff tests of the attack procedures of a hidden battle (h3/combat/battle, spell_effects, attack, morale_luck,
// turn) on the shared stand (combat_stand.h).
#include <climits>
#include <map>

#include "difftest/combat_stand.h"
#include "difftest/throw_catch.h"
#include "h3/combat/battle_end.h"

using namespace combat_stand;

// The constants and exe tables against the image; the adjacency table against the image's own.
TEST(Diff_CombatAttack_Layout) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    auto same = [](ref::Addr a, const void* v, size_t n) { return std::memcmp(At<void>(a), v, n) == 0; };
    CHECK(same(ca::kPercentA, &kPercent, 8));
    CHECK(same(ca::kHealthRoundA, &kHealthRound, 4));
    CHECK(same(ca::kAgingA, &kAgingFactor, 4));
    CHECK(same(ca::kPoisonStepA, &kPoisonStep, 4));
    CHECK(same(ca::kPoisonFloorA, &kPoisonFloor, 8));
    CHECK(same(ca::kHasteA, &kHasteAnimation, 8));
    CHECK(same(ca::kSlowA, &kSlowAnimation, 8));
    CHECK(same(ca::kChanceScaleA, &kChanceScale, 4));
    CHECK(same(ca::kAuraA, &kAuraFactor, 4));
    const double zero = 0.0;
    CHECK(same(ca::kBlindZeroA, &zero, 8));
    const AttackExeData d = ref::ExeFor<AttackExeData>();
    CHECK(std::memcmp(At<void>(d.circleIndex), s.attack.circleIndex, 32) == 0);
    CHECK(std::memcmp(At<void>(d.circleDir), s.attack.circleDir, 32) == 0);
    CHECK(std::memcmp(At<void>(d.resistance - 512), s.attack.resistance, sizeof s.attack.resistance) == 0);
    CHECK(std::memcmp(At<void>(d.luck - 512), s.attack.luck, sizeof s.attack.luck) == 0);
    CHECK(std::memcmp(At<void>(d.morale - 512), s.attack.morale, sizeof s.attack.morale) == 0);
    CHECK(std::memcmp(At<void>(uint32_t(ref::Addr{kBuildingMasksEng, kBuildingMasksRus})), s.masks.mask, sizeof s.masks.mask) == 0);
    Battle b;
    SetupAdjacency(b);
    std::memset(s.cm + ca::kCmAdjacency, 0x55, b.adjacency.size() * 2);
    ref::CallThis<void>(ca::kSetupAdjacency, Vp(s.cm));
    CHECK(std::memcmp(s.cm + ca::kCmAdjacency, b.adjacency.data(), b.adjacency.size() * 2) == 0);
    std::printf("  circle %d %d %d %d %d %d %d %d, resistance %g %g %g %g\n", s.attack.circleIndex[0],
                s.attack.circleIndex[1], s.attack.circleIndex[2], s.attack.circleIndex[3], s.attack.circleIndex[4],
                s.attack.circleIndex[5], s.attack.circleIndex[6], s.attack.circleIndex[7],
                double(s.attack.resistance[128]), double(s.attack.resistance[129]), double(s.attack.resistance[130]),
                double(s.attack.resistance[131]));
}

// The grid queries: adjacency by stack, validAttack, the attack mask, the attack directions, isEnemy,
// enemyIsAdjacent, canShoot, isIncapacitated (pure functions: return values; the state must not change).
TEST(Diff_CombatAttack_Grid) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::mt19937 r(101);
    Counter adj, valid, mask, dir, enemy, shoot, records;
    int refused = 0, canShootTrue = 0;
    for (int it = 0; it < test::Cases(1500); ++it) {
        World w;
        RandomWorld(r, s, w);
        Put32(s.Game() + ca::kMapKind, 2);
        const CombatContext c = s.Context(w.b.field, 2);
        WriteWorld(s, w);
        const std::vector<uint8_t> before = Snapshot(s);
        for (int k = 0; k < 6; ++k) {
            const StackRef self = PickStack(r, w.b);
            if (self.Null()) continue;
            const BattleStack& st = w.b.At(self);
            uint8_t* e = s.Stack(self);
            const int32_t hex = r() % 4 ? st.position : int32_t(r() % 200) - 5;
            const int32_t d = int32_t(r() % 10) - 1;
            {
                const std::optional<int32_t> a = AdjacentHex(st, w.b, hex, d), rl = RelativeHex(st, w.b, hex, d),
                                             na = AdjacentHexNoArmy(w.b, hex, d);
                if (a && rl && na) {
                    const int32_t ia = ref::CallThis<int32_t>(ca::kAdjacentHex, Vp(e), hex, d);
                    const int32_t ir = ref::CallThis<int32_t>(ca::kRelativeHex, Vp(e), hex, d);
                    const int32_t in = ref::CallFast<int32_t>(ca::kAdjacentNoArmy, hex, d);
                    adj.Check(ia == *a && ir == *rl && in == *na, "adjacent hex " + Str(hex) + " dir " + Str(d));
                } else {
                    ++refused;
                }
            }
            {
                const int32_t mode = int32_t(r() % 3), target = r() % 3 ? -1 : int32_t(r() % kHexCount);
                int32_t cell = -77, icell = -77;
                const std::optional<bool> v = ValidAttack(w.b, self, hex, d, mode, target, &cell);
                if (v) {
                    const bool iv = ref::CallThis<int32_t>(ca::kValidAttack, Vp(e), hex, d, mode, target, &icell) != 0;
                    valid.Check(iv == *v && icell == cell, "validAttack hex " + Str(hex) + " dir " + Str(d) + " mode " +
                                                               Str(mode) + ": " + Str(iv) + "/" + Str(*v));
                }
                const std::optional<uint32_t> m = AttackMask(w.b, self, hex, mode, target);
                if (m) {
                    const uint32_t im = ref::CallThis<uint32_t>(ca::kAttackMask, Vp(e), hex, mode, target);
                    mask.Check(im == *m, "getAttackMask " + Str(im) + "/" + Str(*m));
                }
            }
            {
                const StackRef t = PickStack(r, w.b);
                if (!t.Null()) {
                    const std::optional<int32_t> dh = DirectionToHex(w.b, st, st.position, w.b.At(t), w.b.At(t).position);
                    const std::optional<int32_t> ds = DirectionToStack(w.b, st, st.position, t);
                    if (dh && ds) {
                        const int32_t idh = ref::CallThis<int32_t>(ca::kDirToHex, Vp(e), st.position, Vp(s.Stack(t)),
                                                                   w.b.At(t).position);
                        const int32_t ids = ref::CallThis<int32_t>(ca::kDirToStack, Vp(e), st.position, Vp(s.Stack(t)));
                        dir.Check(idh == *dh && ids == *ds, "getAttackDirection " + Str(idh) + "/" + Str(*dh) + " " +
                                                                Str(ids) + "/" + Str(*ds));
                    }
                    const bool ie = ref::CallThis<uint8_t>(ca::kIsEnemy, Vp(e), Vp(s.Stack(t))) != 0;
                    const std::optional<bool> ea = EnemyAdjacent(w.b, self, t);
                    if (ea) {
                        const bool iea = ref::CallThis<uint8_t>(ca::kEnemyAdjacent, Vp(e), Vp(s.Stack(t))) != 0;
                        const bool ii = ref::CallThis<uint8_t>(ca::kIncapacitated, Vp(e)) != 0;
                        enemy.Check(ie == IsEnemy(st, self, t, w.b) && iea == *ea && ii == Incapacitated(st),
                                    "isEnemy/enemyIsAdjacent/isIncapacitated");
                    }
                    const std::optional<bool> cs = CanShoot(w.b, self, t, c);
                    if (cs) {
                        const bool ics = ref::CallThis<uint8_t>(ca::kCanShoot, Vp(e), Vp(s.Stack(t))) != 0;
                        if (ics) ++canShootTrue;
                        shoot.Check(ics == *cs, "canShoot type " + Str(st.type));
                    }
                }
            }
        }
        const std::string d = DiffWorld(s, w, before);
        records.Check(d.empty(), "state changed: " + d);
    }
    std::printf("  adjacent %d, validAttack %d, getAttackMask %d, directions %d, enemy %d, canShoot %d (true %d), "
                "refused %d\n",
                adj.runs, valid.runs, mask.runs, dir.runs, enemy.runs, shoot.runs, canShootTrue, refused);
    for (const Counter* k : {&adj, &valid, &mask, &dir, &enemy, &shoot, &records}) CHECK_EQ(k->bad, 0);
}

// The spell effects: cancelIndividualSpell (every spell), setSpellInfluence (every spell, levels, heroes), addAura,
// the resistance chances (getSpellWorkChance, spellCastWorkChance, spellCastWorks), castSpell as creatures cast.
TEST(Diff_CombatAttack_Spells) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::mt19937 r(202);
    h3::Random rng;
    Counter cancel, apply, aura, chance, works, cast, records, rngs;
    int refused = 0;
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        WriteWorld(s, w);
        const StackRef self = r() % 4 ? PickStack(r, w.b) : StackRef{int8_t(r() % 2), int8_t(r() % 3)};
        if (self.Null()) continue;
        const uint32_t op = r() % 7;
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        const int32_t spell = int32_t(r() % 3 ? r() % kSpellSlots : (r() % 2 ? 0x3c : 0x48));
        const int32_t power = int32_t(r() % 5), level = int32_t(r() % 4), side = int32_t(r() % 2);
        const int heroSide = int(r() % 3);
        const HeroState* hero = heroSide < 2 ? ours.b.field.heroes[size_t(heroSide)] : nullptr;
        const int32_t hex = r() % 5 ? ours.b.At(self).position : int32_t(r() % kHexCount);
        static const int32_t kCast[] = {0x2a, 0x2d, 0x3e, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4e, 0x50, 0x1b, 0x35, 0x36};
        const int32_t castSpell = kCast[r() % 14];
        if (op == 6) {  // getSpellWorkChance and the resistance factor (no state)
            const int32_t sp = int32_t(r() % kSpellSlots), cr = int32_t(r() % h3::game::kCreatureCount);
            const int a = int(r() % 3), o = int(r() % 3);
            const HeroState* ha = a < 2 && w.hasHero[a] ? &ours.heroes[a] : nullptr;
            const HeroState* ho = o < 2 && w.hasHero[o] ? &ours.heroes[o] : nullptr;
            const double iv = ref::CallFast<double>(ca::kSpellWorkChance, sp, cr, Vp(ha ? s.heroes[a] : nullptr),
                                                    Vp(ho ? s.heroes[o] : nullptr));
            const float ov = SpellWorkChance(sp, cr, ha, ho, c);
            chance.Check(SameBits(iv, double(ov)), "getSpellWorkChance spell " + Str(sp) + " creature " + Str(cr) + ": " +
                                                       std::to_string(iv) + "/" + std::to_string(ov));
            if (ho) {
                const double ir = ref::CallThis<double>(ca::kResistance, Vp(s.heroes[o]));
                chance.Check(SameBits(ir, ResistanceFactor(*ho, c)), "getMagicResistanceFactor");
            }
            continue;
        }
        bool ok = true;
        std::optional<double> ch;
        std::optional<bool> wk;
        switch (op) {
        case 0: ok = CancelIndividualSpell(ours.b, self, spell); break;
        case 1: ok = ApplySpell(ours.b, self, spell, power, level, hero, c); break;
        case 2: ok = AddAura(ours.b, self); break;
        case 3: ch = CastWorkChance(ours.b, spell, side, self, true, true, c, 1); ok = ch.has_value(); break;
        case 4: wk = SpellCastWorks(ours.b, spell, side, self, c, rng); ok = wk.has_value(); break;
        default: ok = CastCreatureSpell(ours.b, castSpell, hex, level, 3, c, rng); break;
        }
        if (!ok) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        std::string what;
        switch (op) {
        case 0:
            ref::CallThis<void>(ca::kCancelSpell, Vp(e), spell);
            what = "cancelIndividualSpell " + Str(spell);
            break;
        case 1:
            ref::CallThis<void>(ca::kApplySpell, Vp(e), spell, power, level, Vp(hero ? s.heroes[heroSide] : nullptr));
            what = "setSpellInfluence " + Str(spell) + " level " + Str(level);
            break;
        case 2:
            ref::CallThis<void>(ca::kAddAura, Vp(e));
            what = "addAura";
            break;
        case 3: {
            const double iv = ref::CallThis<double>(ca::kWorkChance, Vp(s.cm), spell, side, Vp(e), 1, 1, 1);
            chance.Check(SameBits(iv, *ch), "spellCastWorkChance " + Str(spell) + ": " + std::to_string(iv) + "/" +
                                                std::to_string(*ch));
            what = "spellCastWorkChance";
            break;
        }
        case 4: {
            const bool iv = ref::CallThis<uint8_t>(ca::kCastWorks, Vp(s.cm), spell, side, Vp(e), 1, 1) != 0;
            works.Check(iv == *wk, "spellCastWorks " + Str(spell));
            what = "spellCastWorks";
            break;
        }
        default:
            ref::CallThis<void>(ca::kCastSpell, Vp(s.cm), castSpell, hex, 1, -1, level, 3);
            what = "castSpell " + Str(castSpell) + " level " + Str(level);
            break;
        }
        const std::string d = DiffWorld(s, ours, before);
        Counter& k = op == 0 ? cancel : op == 1 ? apply : op == 2 ? aura : op == 5 ? cast : records;
        k.Check(d.empty(), what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
    }
    std::printf("  cancel %d, apply %d, aura %d, chance %d, works %d, castSpell %d, refused %d\n", cancel.runs, apply.runs,
                aura.runs, chance.runs, works.runs, cast.runs, refused);
    for (const Counter* k : {&cancel, &apply, &aura, &chance, &works, &cast, &records, &rngs}) CHECK_EQ(k->bad, 0);
}

// The attack procedures on random battles: army::doAttack(dir) (melee with retaliation and the second strike),
// army::doAttack(target, dir) (one strike), army::rangeAttack() (shots, the second shot, the ballista, the arrow
// towers), army::rangeAttack(target), army::processDeath and powEffect on their own.
TEST(Diff_CombatAttack_Attacks) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::mt19937 r(303);
    h3::Random rng;
    Counter melee, strike, range, shoot, tower, death, after, cheats, rngs;
    int refused = 0, retaliations = 0, kills = 0, abilities = 0, gone = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const uint32_t op = r() % 8;
        StackRef self = PickStack(r, w.b);
        if (self.Null()) continue;
        if (op <= 1 && r() % 4) BringEnemy(r, w, self);
        const int32_t dir = PickDirection(r, w.b, self, r() % 4 != 0);
        if (op <= 1 && dir < 0) continue;
        StackRef target = PickStack(r, w.b, 1 - self.side);
        if (target.Null()) target = PickStack(r, w.b);
        if (target.Null()) continue;
        if (op == 2 || op == 3) {
            BattleStack& st = w.b.At(self);
            if (r() % 3) st.info.flags |= kShooter;
            if (r() % 4 == 0) st.type = r() % 3 == 0 ? 0x2d : r() % 2 ? 0x40 : 0x92;
            st.targetSide = target.side;
            st.targetIndex = target.index;
            st.destination = w.b.At(target).position;
        }
        if (op == 4) {  // an arrow tower shooting at army[0][i]
            static const int32_t kTowerPos[] = {0xfb, 0xfe, 0xff};
            BattleStack& st = w.b.At(self);
            if (OnGrid(st.position) && w.b.field.cellSide[size_t(st.position)] == self.side) {
                w.b.field.cellSide[size_t(st.position)] = -1;
                w.b.field.cellIndex[size_t(st.position)] = -1;
            }
            st.type = kArrowTower;
            st.info.flags &= ~kDoubleWide;
            st.position = kTowerPos[r() % 3];
            st.targetSide = 0;
            st.targetIndex = int32_t(r() % uint32_t(w.b.stackCount[0]));
            w.b.currentMonSide = self.side;
            w.b.currentMonIndex = self.index;
        }
        if (op == 5) w.b.At(self).isDead = 1;
        if (op == 6)
            for (int k = int(r() % 3); k >= 0; --k) {
                const StackRef d = PickStack(r, w.b);
                if (!d.Null()) w.b.At(d).isDead = uint8_t(r() % 3 != 0);
            }
        StackRef struck;
        if (op == 1) struck = CellStack(w.b, *AdjacentHex(w.b.At(self), w.b, w.b.At(self).position, dir));
        WriteWorld(s, w);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        bool ok = false;
        switch (op) {
        case 0: ok = MeleeAttack(ours.b, self, dir, c, rng); break;
        case 1: ok = Strike(ours.b, self, struck, dir, c, rng).has_value(); break;
        case 2:
        case 4: ok = RangeAttack(ours.b, self, c, rng); break;
        case 3: ok = Shoot(ours.b, self, target, c, rng); break;
        case 5: ok = ProcessDeath(ours.b, self, rng); break;
        case 7: {
            bool cheated = false;
            ok = CheatKillSide(ours.b, self.side, cheated, rng) && cheated;
            break;
        }
        default: ok = AfterHit(ours.b, c, rng); break;
        }
        if (!ok) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        std::string what = "type " + Str(w.b.At(self).type) + " ";
        Counter* k = &after;
        switch (op) {
        case 0:
            ref::CallThis<void>(ca::kMelee, Vp(e), dir);
            what += "doAttack(dir " + Str(dir) + ")";
            k = &melee;
            break;
        case 1:
            ref::CallThis<uint8_t>(ca::kStrike, Vp(e), Vp(s.Stack(struck)), dir);
            what += "doAttack(target, dir " + Str(dir) + ") vs " + Str(w.b.At(struck).type);
            k = &strike;
            break;
        case 2:
        case 4:
            ref::CallThis<void>(ca::kRangeAttack, Vp(e));
            what += "rangeAttack()";
            k = op == 2 ? &range : &tower;
            break;
        case 3:
            ref::CallThis<void>(ca::kShoot, Vp(e), Vp(s.Stack(target)));
            what += "rangeAttack(target)";
            k = &shoot;
            break;
        case 5:
            ref::CallThis<void>(ca::kProcessDeath, Vp(e), 0);
            what += "processDeath";
            k = &death;
            break;
        case 7: {
            uint8_t* cheater = s.Game() + 0x1f69c;  // game::m_isCheater (restored: the stand's game is shared)
            const uint8_t was = *cheater;
            *cheater = 0;
            // One case in two in a campaign (g_inCampaign 0x69774c): markGameAsCheated marks the campaign too
            // (game+0x1f458), which CheatKillSide's `cheated` leaves to its caller (net-leftovers).
            uint8_t* inCampaign = At<uint8_t>(ref::Addr{0x69779c, 0});  // g_inCampaign (GOG 0x69774c)
            uint8_t* campaignCheater = s.Game() + 0x1f458;
            const uint8_t wasIn = *inCampaign, wasCampaign = *campaignCheater;
            static int flip = 0;
            const bool campaign = flip++ % 2 == 0;
            *inCampaign = campaign ? 1 : 0;
            *campaignCheater = 0;
            ref::CallThis<void>(ca::kCheatKillSide, Vp(s.cm), int32_t(self.side));
            if (*cheater != 1) what += " (isCheater not set)";
            if (*campaignCheater != (campaign ? 1 : 0)) what += " (the campaign's mark not set)";
            *cheater = was;
            *inCampaign = wasIn;
            *campaignCheater = wasCampaign;
            what += "cheatKillSide(" + Str(self.side) + ")";
            k = &cheats;
            break;
        }
        default:
            ref::CallThis<void>(ca::kPowEffect, Vp(s.cm), -1, 0);
            what += "powEffect";
            break;
        }
        const std::string d = DiffWorld(s, ours, before);
        k->Check(d.empty() && what.find("not set") == std::string::npos, what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                const BattleStack& a = w.b.stacks[size_t(side)][size_t(i)];
                const BattleStack& o = ours.b.stacks[size_t(side)][size_t(i)];
                if (o.count < a.count) ++kills;
                if (o.retaliations < a.retaliations) ++retaliations;
                if ((o.info.flags & kStackGone) && !(a.info.flags & kStackGone)) ++gone;
                if (o.activeSpellCount > a.activeSpellCount) ++abilities;
            }
    }
    std::printf("  doAttack(dir) %d, doAttack(target) %d, rangeAttack() %d, rangeAttack(target) %d, towers %d, "
                "processDeath %d, powEffect %d, cheatKillSide %d, refused %d\n",
                melee.runs, strike.runs, range.runs, shoot.runs, tower.runs, death.runs, after.runs, cheats.runs,
                refused);
    std::printf("  stacks hurt %d, retaliations %d, stacks gone %d, spells gained %d\n", kills, retaliations, gone,
                abilities);
    for (const Counter* k : {&melee, &strike, &range, &shoot, &tower, &death, &after, &cheats, &rngs})
        CHECK_EQ(k->bad, 0);
}

// A hacked map or save can give a hero or a town a stack of creature type below -1 (with a count): in a battle the
// original reads the creature table (a heap block) before its start for it: unknown memory. The attacks with such a
// stack as the attacker or the target. Most of the attack reads the stack's own copy of its traits: where ours runs,
// the image must run alike (guarded); where ours refuses (a read of the table), the image may fault or run on what it
// reads (the stand's world is written again before every case). Reaches army::getName's "" arm at the message sites of
// doAttack, rangeAttack, doPostAttack, doMultiHeadAttack and computeAttackerBonus.
TEST(Diff_CombatAttack_NegativeType) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::mt19937 r(4047);
    h3::Random rng;
    int bad = 0, cases = 0, faults = 0, ran = 0, compared = 0, refused = 0;
    std::map<std::string, int> ops;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const uint32_t op = r() % 4;
        StackRef self = PickStack(r, w.b);
        if (self.Null()) continue;
        if (op <= 1) BringEnemy(r, w, self);
        const int32_t dir = PickDirection(r, w.b, self, true);
        if (op <= 1 && dir < 0) continue;
        StackRef target = PickStack(r, w.b, 1 - self.side);
        if (target.Null()) continue;
        StackRef struck;
        if (op == 1) {
            const auto hex = AdjacentHex(w.b.At(self), w.b, w.b.At(self).position, dir);
            if (!hex) continue;
            struck = CellStack(w.b, *hex);
            if (struck.Null()) continue;
        }
        if (op >= 2) {
            BattleStack& st = w.b.At(self);
            st.info.flags |= kShooter;
            st.targetSide = target.side;
            st.targetIndex = target.index;
            st.destination = w.b.At(target).position;
        }
        // The hacked type: just below -1 (the bytes right before the table) or far below; on the attacker, the target
        // or both.
        static const int32_t kTypes[] = {-2, -3, -5, -50, -1000, -0x10000, INT32_MIN};
        const StackRef victim = op == 1 ? struck : target;
        const uint32_t who = r() % 3;
        if (who != 1) w.b.At(self).type = kTypes[r() % 7];
        if (who != 0) w.b.At(victim).type = kTypes[r() % 7];
        WriteWorld(s, w);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        bool ok = false;
        switch (op) {
        case 0: ok = MeleeAttack(ours.b, self, dir, c, rng); break;
        case 1: ok = Strike(ours.b, self, struck, dir, c, rng).has_value(); break;
        case 2: ok = RangeAttack(ours.b, self, c, rng); break;
        default: ok = Shoot(ours.b, self, target, c, rng); break;
        }
        static const char* const kOps[] = {"doAttack(dir)", "doAttack(target, dir)", "rangeAttack()", "rangeAttack(target)"};
        const std::string what = std::string(kOps[op]) + " types " + Str(w.b.At(self).type) + " / " +
                                 Str(w.b.At(victim).type);
        ++cases;
        ++ops[kOps[op]];
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        throwcatch::ThrowCatcher tc;
        const uint32_t fault = throwcatch::CallGuarded([&] {
            switch (op) {
            case 0: ref::CallThis<void>(ca::kMelee, Vp(e), dir); break;
            case 1: ref::CallThis<uint8_t>(ca::kStrike, Vp(e), Vp(s.Stack(struck)), dir); break;
            case 2: ref::CallThis<void>(ca::kRangeAttack, Vp(e)); break;
            default: ref::CallThis<void>(ca::kShoot, Vp(e), Vp(s.Stack(target))); break;
            }
        });
        ++(fault ? faults : ran);
        if (!ok) {
            ++refused;
            continue;
        }
        // Ours ran: the stack's own copy of its traits is what the attack reads; the image must run alike.
        std::string d;
        if (fault) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "the image faults (0x%x at 0x%x)", fault, throwcatch::g_faultAt);
            d = buf;
        } else {
            d = DiffWorld(s, ours, before);
            if (d.empty() && !SameRng(rng)) d = "rng";
        }
        ++compared;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": " + d);
    }
    std::printf("  %d cases: ours ran and compared %d, refused %d; the image faulted in %d, ran in %d;", cases,
                compared, refused, faults, ran);
    for (const auto& [k, v] : ops) std::printf(" %s %d", k.c_str(), v);
    std::printf("\n");
    CHECK_EQ(bad, 0);
}

// The creature abilities that fire on a melee hit (and the multi-headed and two-hex attacks): the attacker is one of
// the creatures with an ability (its own table record), an enemy is moved next to it, and it strikes
// (army::doAttack(target, dir)) or attacks with retaliation (army::doAttack(dir)).
TEST(Diff_CombatAttack_Abilities) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    static const int32_t kAbility[] = {0x16, 0x17, 0x18, 0x19, 0x3b, 0x42, 0x43, 0x8d, 0x45, 0x4c, 0x4d, 0x6a, 0x6b,
                                       0x51, 0x6d, 0x87, 0x3f, 0x67, 0x5d, 0x68, 0x69, 0x2f, 0x6e, 0x6f, 0x1a, 0x1b,
                                       0x52, 0x53, 0x84, 0x85, 0x05, 0x0c, 0x0d};
    constexpr size_t kAbilityCount = sizeof kAbility / sizeof kAbility[0];
    std::mt19937 r(505);
    h3::Random rng;
    Counter strike, melee, rngs;
    int refused = 0, spells = 0, kills = 0, hackedCases = 0;
    std::vector<int> perType(kAbilityCount, 0);
    for (int it = 0; it < test::Cases(12000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        if (r() % 2) w.b.field.specialTerrain = 0;
        const StackRef self = PickStack(r, w.b);
        if (self.Null()) continue;
        BattleStack& st = w.b.At(self);
        const size_t pick = r() % kAbilityCount;
        const int32_t type = kAbility[pick];
        const bool wide = (s.stats[size_t(type)].flags & kDoubleWide) != 0;
        if (wide != ((st.info.flags & kDoubleWide) != 0)) continue;  // keep the grid consistent
        st.type = type;
        const uint32_t keepWide = st.info.flags & kDoubleWide;
        st.info = s.stats[size_t(type)];
        st.info.flags = (st.info.flags & ~kDoubleWide) | keepWide;
        if (st.count == 0) st.count = int32_t(1 + r() % 200);
        if (r() % 2) {
            for (int k = 0; k < kSpellSlots; ++k) st.spellDuration[k] = 0;
            st.spellQueue.clear();
        }
        // Round 8 (its own stream): one attacker in four hypnotized (the ability's controlling side flips:
        // checkSpecialAttack's, goBerserk's and doPostAttack's 1 - side arms).
        std::mt19937 ry(uint32_t(it) * 40503u + 17u);
        if (ry() % 4 == 0) st.spellDuration[kSpellHypnotize] = int32_t(1 + ry() % 3);
        if (ry() % 6 == 0) st.count = 1;  // the messages' singular names
        BringEnemy(r, w, self);
        const int32_t dir = PickDirection(r, w.b, self, true);
        if (dir < 0) continue;
        const StackRef target = CellStack(w.b, *AdjacentHex(st, w.b, st.position, dir));
        BattleStack& t = w.b.At(target);
        if (t.count == 0) t.count = int32_t(1 + r() % 200);
        if (ry() % 6 == 0) t.count = 1;
        if (r() % 2) t.info.flags |= kAlive;
        if (r() % 3) w.hasHero[1 - self.side] = false, w.b.field.heroes[size_t(1 - self.side)] = nullptr;
        const bool full = r() % 2;
        // One case in three (its own stream): the target's type hacked below -1 (a hacked map or save). The ability
        // messages name it through army::getName's "" arm; the image runs guarded.
        std::mt19937 rh(uint32_t(it) * 2654435761u + 5u);
        const bool hacked = rh() % 3 == 0;
        if (hacked) {
            static const int32_t kTypes[] = {-2, -3, -50, -0x10000, INT32_MIN};
            t.type = kTypes[rh() % 5];
            ++hackedCases;
        }
        WriteWorld(s, w);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        const bool ok = full ? MeleeAttack(ours.b, self, dir, c, rng) : Strike(ours.b, self, target, dir, c, rng).has_value();
        if (!ok) {
            ++refused;
            continue;
        }
        ++perType[pick];
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        auto runImage = [&] {
            if (full)
                ref::CallThis<void>(ca::kMelee, Vp(s.Stack(self)), dir);
            else
                ref::CallThis<uint8_t>(ca::kStrike, Vp(s.Stack(self)), Vp(s.Stack(target)), dir);
        };
        uint32_t fault = 0;
        if (hacked) {
            throwcatch::ThrowCatcher tc;
            fault = throwcatch::CallGuarded(runImage);
        } else {
            runImage();
        }
        const std::string d = fault ? "the image faults" : DiffWorld(s, ours, before);
        const std::string what = "type " + Str(type) + (full ? " doAttack(dir)" : " doAttack(target)") + " vs " +
                                 Str(w.b.At(target).type);
        (full ? melee : strike).Check(d.empty(), what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        if (ours.b.At(target).activeSpellCount != w.b.At(target).activeSpellCount) ++spells;
        if (ours.b.At(target).count < w.b.At(target).count) ++kills;
    }
    int covered = 0;
    for (int n : perType)
        if (n) ++covered;
    std::printf("  doAttack(target) %d, doAttack(dir) %d, refused %d; %d of %zu ability creatures, target spells "
                "changed %d, targets hurt %d; %d targets of a hacked type\n",
                strike.runs, melee.runs, refused, covered, kAbilityCount, spells, kills, hackedCases);
    for (const Counter* k : {&strike, &melee, &rngs}) CHECK_EQ(k->bad, 0);
}

// armyGroup::getLuck / getMorale and the hero bonuses, with the owner's towns in the game object.
TEST(Diff_CombatAttack_LuckMorale) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::mt19937 r(404);
    Counter heroLuck, heroMorale, groupLuck, groupMorale;
    int refused = 0, nonZero = 0, nullTowns = 0;
    std::vector<uint8_t> townRecords(16 * 0x168);
    for (int it = 0; it < test::Cases(4000); ++it) {
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(lw.mapKind));
        lw.towns.resize(16);
        std::fill(townRecords.begin(), townRecords.end(), uint8_t(0));
        for (size_t t = 0; t < lw.towns.size(); ++t) {
            TownBuildings& tb = lw.towns[t];
            tb.type = uint8_t(r() % 9);
            for (int k = 0; k < 2; ++k) {
                tb.built[k] = r() % 2 ? uint32_t(r()) : 0;
                tb.built2[k] = r() % 2 ? uint32_t(r()) : 0;
            }
            uint8_t* rec = townRecords.data() + t * 0x168;
            rec[4] = tb.type;
            std::memcpy(rec + 0x150, tb.built, 8);
            std::memcpy(rec + 0x158, tb.built2, 8);
        }
        Put32(s.Game() + ca::kTowns, uint32_t(uintptr_t(townRecords.data())));
        for (int p = 0; p < 8; ++p) {
            LuckMoraleWorld::Player& pl = lw.players[size_t(p)];
            pl.townsCount = int8_t(r() % 4);
            for (int8_t& t : pl.towns) t = int8_t(r() % 16);
            uint8_t* rec = s.Game() + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            rec[0x3e] = uint8_t(pl.townsCount);
            std::memcpy(rec + 0x40, pl.towns, sizeof pl.towns);
        }
        HeroState h[2] = {RandomHero(r), RandomHero(r)};
        for (HeroState& x : h) x.owner = int8_t(r() % 3 ? -1 : int(r() % 8));
        // COV-3 (a stream of its own): one case in six a hacked hero's luck of -4 .. -12: armyGroup::getLuck's clamp
        // to -3 (GOG 0x44b39d) and the hero's own.
        {
            std::mt19937 rl(uint32_t(it) * 0x44b39du + 1u);
            if (rl() % 6 == 0) h[0].luckBonus = int8_t(-4 - int(rl() % 9));
        }
        // A hacked save's -1 first in the owner's town list: getTown(-1) is NULL and the image faults reading it.
        const bool nullTown = r() % 8 == 0;
        if (nullTown) {
            h[0].owner = int8_t(r() % 8);
            LuckMoraleWorld::Player& pl = lw.players[size_t(h[0].owner)];
            pl.townsCount = int8_t(1 + r() % 3);
            pl.towns[0] = -1;
            h[0].secSkill[12] = int8_t(1 + r() % 3);  // Necromancy: getNecromancyFactor reads the town list too
            uint8_t* rec = s.Game() + ca::kPlayers + size_t(h[0].owner) * ca::kPlayerSize;
            rec[0x3e] = uint8_t(pl.townsCount);
            std::memcpy(rec + 0x40, pl.towns, sizeof pl.towns);
        }
        PutHero(s.heroes[0], h[0]);
        PutHero(s.heroes[1], h[1]);
        BattleField f;
        const CombatContext c = s.Context(f, lw.mapKind);
        const bool cursed = r() % 6 == 0, clamp = r() % 2;
        const bool enemy = r() % 2;
        const std::optional<int32_t> ol = HeroLuckBonus(h[0], enemy ? &h[1] : nullptr, cursed, clamp, c, lw);
        if (ol) {
            const int32_t il = ref::CallThis<int32_t>(ca::kLuckBonus, Vp(s.heroes[0]), Vp(enemy ? s.heroes[1] : nullptr),
                                                      uint8_t(cursed), uint8_t(clamp));
            heroLuck.Check(il == *ol, "hero luck " + Str(il) + "/" + Str(*ol));
        } else {
            ++refused;
            if (nullTown) {
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<int32_t>(ca::kLuckBonus, Vp(s.heroes[0]), Vp(enemy ? s.heroes[1] : nullptr),
                                           uint8_t(cursed), uint8_t(clamp));
                });
                ++nullTowns;
                heroLuck.Check(fault == EXCEPTION_ACCESS_VIOLATION, "hero luck with a town -1: the image's fault " + Str(int(fault)));
            }
        }
        const std::optional<int32_t> om = HeroMoraleBonus(h[0], enemy ? &h[1] : nullptr, cursed, clamp, c, lw);
        if (om) {
            const int32_t im = ref::CallThis<int32_t>(ca::kMoraleBonus, Vp(s.heroes[0]), Vp(enemy ? s.heroes[1] : nullptr),
                                                      uint8_t(cursed), uint8_t(clamp));
            heroMorale.Check(im == *om, "hero morale " + Str(im) + "/" + Str(*om));
        } else {
            ++refused;
            if (nullTown) {
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<int32_t>(ca::kMoraleBonus, Vp(s.heroes[0]), Vp(enemy ? s.heroes[1] : nullptr),
                                           uint8_t(cursed), uint8_t(clamp));
                });
                ++nullTowns;
                heroMorale.Check(fault == EXCEPTION_ACCESS_VIOLATION, "hero morale with a town -1: the image's fault " + Str(int(fault)));
            }
        }
        // hero::getNecromancyFactor GOG 0x4e3cd0 over the town list with the -1 (the Necropolis bonuses).
        if (nullTown) {
            const bool limit = r() % 2;
            const std::optional<float> on = h3::combat::NecromancyFactor(h[0], limit, c, lw);
            const uint32_t fault = throwcatch::CallGuarded(
                [&] { ref::CallThis<float>(ref::Addr{0x4e3f40, 0}, Vp(s.heroes[0]), uint8_t(limit)); });
            ++nullTowns;
            heroMorale.Check(!on && fault == EXCEPTION_ACCESS_VIOLATION,
                             "necromancy with a town -1: ours " + std::string(on ? "ran" : "refused") +
                                 ", the image's fault " + Str(int(fault)));
        }
        // Army groups (H3Army: 7 types, 7 counts).
        int32_t group[14], enemyGroup[14];
        static const int32_t kGroupTypes[] = {0x0c, 0x0d, 0x36, 0x37, 0x44, 0x45, 0x70, 0x71, 0x72, 0x73, 0x92, 0x38, 0x40};
        for (int k = 0; k < 7; ++k) {
            group[k] = r() % 4 == 0 ? -1 : r() % 3 == 0 ? kGroupTypes[r() % 13] : int32_t(r() % h3::game::kCreatureCount);
            enemyGroup[k] =
                r() % 4 == 0 ? -1 : r() % 3 == 0 ? kGroupTypes[r() % 13] : int32_t(r() % h3::game::kCreatureCount);
            group[7 + k] = enemyGroup[7 + k] = 1;
        }
        const bool withHero = r() % 4 != 0, withTown = r() % 2, withEnemyGroup = r() % 2, mixed = r() % 2;
        const size_t townIndex = r() % 16;
        const TownBuildings* town = withTown ? &lw.towns[townIndex] : nullptr;
        const uint8_t* townRec = withTown ? townRecords.data() + townIndex * 0x168 : nullptr;
        const std::optional<int32_t> gl = GroupLuck(withHero ? &h[0] : nullptr, town, enemy ? &h[1] : nullptr,
                                                    withEnemyGroup ? enemyGroup : nullptr, cursed, clamp, c, lw);
        if (gl) {
            const int32_t igl = ref::CallThis<int32_t>(ca::kGroupLuck, Vp(group), Vp(withHero ? s.heroes[0] : nullptr),
                                                       Vp(townRec), Vp(enemy ? s.heroes[1] : nullptr),
                                                       Vp(withEnemyGroup ? enemyGroup : nullptr), uint8_t(cursed),
                                                       uint8_t(clamp));
            groupLuck.Check(igl == *gl, "group luck " + Str(igl) + "/" + Str(*gl));
            if (*gl) ++nonZero;
        } else {
            ++refused;
        }
        const std::optional<int32_t> gm = GroupMorale(group, withHero ? &h[0] : nullptr, town, enemy ? &h[1] : nullptr,
                                                      withEnemyGroup ? enemyGroup : nullptr, cursed, mixed, clamp, c, lw);
        if (gm) {
            const int32_t igm = ref::CallThis<int32_t>(ca::kGroupMorale, Vp(group), Vp(withHero ? s.heroes[0] : nullptr),
                                                       Vp(townRec), Vp(enemy ? s.heroes[1] : nullptr),
                                                       Vp(withEnemyGroup ? enemyGroup : nullptr), uint8_t(cursed),
                                                       uint8_t(mixed), uint8_t(clamp));
            groupMorale.Check(igm == *gm, "group morale " + Str(igm) + "/" + Str(*gm));
            if (*gm) ++nonZero;
        } else {
            ++refused;
        }
    }
    Put32(s.Game() + ca::kTowns, 0);
    std::printf("  hero luck %d, hero morale %d, group luck %d, group morale %d (non-zero %d), refused %d (a town -1 in "
                "the owner's list: the image faulted %d times)\n",
                heroLuck.runs, heroMorale.runs, groupLuck.runs, groupMorale.runs, nonZero, refused, nullTowns);
    for (const Counter* k : {&heroLuck, &heroMorale, &groupLuck, &groupMorale}) CHECK_EQ(k->bad, 0);
}

// The battle loop's bookkeeping (h3/combat/turn): GetStackSpeed, actsBefore, isWinner, the morale and fear rolls,
// army::newTurn and army::resetRound on random battles with random loop flags (tactics and wait phase, computer
// sides, the per-side end flags), morale, slow, defending, frenzy, poison and clone lifetimes.
TEST(Diff_CombatAttack_Turn) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kSpeed = {0x4489f0, 0x449270};       // thiscall army::() -> int
    const ref::Addr kActsBefore = {0x464b30, 0x4650e0};  // thiscall cm::(army*, army*) -> u8
    const ref::Addr kIsWinner = {0x465490, 0x465a40};    // thiscall cm::(side) -> u8
    const ref::Addr kGoodMoraleFn = {0x464500, 0x464ab0};  // thiscall cm::(side, index)
    const ref::Addr kBadMorale = {0x464720, 0x464cd0};   // thiscall cm::(side, index) -> int
    const ref::Addr kFear = {0x464920, 0x464ed0};        // thiscall cm::(army*) -> u8
    const ref::Addr kNewTurn = {0x446b50, 0x4473d0};     // thiscall army::()
    const ref::Addr kResetRound = {0x446e40, 0x4476c0};  // thiscall army::()
    static const int32_t kTurnTypes[] = {0x3c, 0x3d, 0x90, 4, 5, 0x84, 0x95, 0x91, -1};
    static const uint32_t kTurnFlags[] = {kGoodMorale, kWaiting, kSkipsTurn, kDefending, kSiegeWeapon, kNoMorale};
    std::mt19937 r(505);
    h3::Random rng;
    Counter speed, before, winner, good, bad, fear, newTurn, reset, rngs;
    int refused = 0, moved = 0, skipped = 0, regen = 0, died = 0;
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.tacticsPhase = uint8_t(r() % 6 == 0);
        b.waitPhase = uint8_t(r() % 4 == 0);
        for (int k = 0; k < 2; ++k) {
            b.notAi[size_t(k)] = uint8_t(r() % 2);
            b.f132b0[size_t(k)] = uint8_t(r() % 10 == 0);
            b.f132b2[size_t(k)] = uint8_t(r() % 10 == 0);
        }
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                if (r() % 6 == 0) {
                    st.type = kTurnTypes[r() % 9];
                    if (st.type >= 0) {
                        const uint32_t keep = st.info.flags & (kStackGone | (1u << 22) | (1u << 28));
                        st.info.flags = (s.stats[size_t(st.type)].flags & ~(kStackGone | (1u << 22) | (1u << 28))) | keep;
                    }
                }
                st.morale = r() % 3 ? int32_t(r() % 9) - 4 : int32_t(r() % 2001) - 1000;
                st.slowEffect = r() % 2 ? 0.5f : RandomFloat(r);
                if (r() % 3 == 0) st.spellDuration[kSpellSlow] = int32_t(r() % 3);
                st.info.speed = int32_t(r() % 25);
                st.unk4dc = uint32_t(r() % 8);
                st.isDone = uint8_t(r() % 3 == 0);
                st.cloneDuration = r() % 3 ? -1 : int32_t(r() % 3);
                if (r() % 4 == 0) st.spellDuration[kSpellPoison] = int32_t(r() % 4);
                if (r() % 4 == 0) st.spellDuration[kSpellFrenzy] = int32_t(r() % 3);
                if (r() % 4 == 0) st.info.flags ^= kTurnFlags[r() % 6];
            }
        if (r() % 2) w.heroes[r() % 2].bodyArtifacts[9] = {kElixirOfLife, -1};
        const uint32_t op = r() % 8;
        StackRef self = PickStack(r, b);
        if (self.Null()) self = StackRef{int8_t(r() % 2), int8_t(r() % 20)};
        const StackRef other{int8_t(r() % 2), int8_t(r() % 20)};
        const int32_t side = int32_t(r() % 2);
        WriteWorld(s, w);
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        std::string what = "type " + Str(b.At(self).type) + " ";
        Counter* k = nullptr;
        int32_t oursValue = 0;
        bool ok = true;
        std::optional<bool> v;
        switch (op) {
        case 0: oursValue = StackSpeed(ours.b.At(self)); k = &speed; what += "GetStackSpeed"; break;
        case 1:
            oursValue = ActsBefore(ours.b, ours.b.At(self), ours.b.At(other));
            k = &before;
            what += "actsBefore";
            break;
        case 2: v = IsWinner(ours.b, side); k = &winner; what += "isWinner"; break;
        case 3: ok = CheckGoodMorale(ours.b, self.side, self.index, rng); k = &good; what += "good morale"; break;
        case 4: v = CheckBadMorale(ours.b, self.side, self.index, rng); k = &bad; what += "bad morale"; break;
        case 5: v = AzureDragonFear(ours.b, self, rng); k = &fear; what += "fear"; break;
        case 6: ok = NewTurn(ours.b, self, c); k = &newTurn; what += "newTurn"; break;
        default: ok = ResetRound(ours.b, self, c, rng); k = &reset; what += "resetRound"; break;
        }
        if (op == 2 || op == 4 || op == 5) {
            ok = v.has_value();
            oursValue = v.value_or(false);
        }
        if (!ok) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        int32_t imageValue = 0;
        switch (op) {
        case 0: imageValue = ref::CallThis<int32_t>(kSpeed, Vp(e)); break;
        case 1: imageValue = ref::CallThis<uint8_t>(kActsBefore, Vp(s.cm), Vp(e), Vp(s.Stack(other))); break;
        case 2: imageValue = ref::CallThis<uint8_t>(kIsWinner, Vp(s.cm), side); break;
        case 3: ref::CallThis<void>(kGoodMoraleFn, Vp(s.cm), int32_t(self.side), int32_t(self.index)); break;
        case 4: imageValue = ref::CallThis<int32_t>(kBadMorale, Vp(s.cm), int32_t(self.side), int32_t(self.index)); break;
        case 5: imageValue = ref::CallThis<uint8_t>(kFear, Vp(s.cm), Vp(e)); break;
        case 6: ref::CallThis<void>(kNewTurn, Vp(e)); break;
        default: ref::CallThis<void>(kResetRound, Vp(e)); break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        if (imageValue != oursValue) d += "result " + Str(imageValue) + "/" + Str(oursValue) + " ";
        k->Check(d.empty(), what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        const BattleStack& a0 = w.b.At(self);
        const BattleStack& o0 = ours.b.At(self);
        if ((o0.info.flags & kGoodMorale) && !(a0.info.flags & kGoodMorale)) ++moved;
        if ((o0.info.flags & kSkipsTurn) && !(a0.info.flags & kSkipsTurn)) ++skipped;
        if (o0.healthLost < a0.healthLost) ++regen;
        if ((o0.info.flags & kStackGone) && !(a0.info.flags & kStackGone)) ++died;
    }
    std::printf("  speed %d, actsBefore %d, isWinner %d, good morale %d (moved %d), bad morale %d, fear %d (skipped %d), "
                "newTurn %d (regenerated %d), resetRound %d (died %d), refused %d\n",
                speed.runs, before.runs, winner.runs, good.runs, moved, bad.runs, fear.runs, skipped, newTurn.runs, regen,
                reset.runs, died, refused);
    for (const Counter* k : {&speed, &before, &winner, &good, &bad, &fear, &newTurn, &reset, &rngs}) CHECK_EQ(k->bad, 0);
}

// checkCombatCheatCode GOG 0x472010 on random battles: the three codes (any case, the current side's hero or none, a
// spellbook worn or not) and other lines (near misses, non-ASCII bytes, long lines); the line, the cheater flag, the
// whole combat manager and the heroes compared.
namespace {
constexpr ref::Addr kCheckCombatCheatCode = {0x471b60, 0};  // GOG 0x472010; the line in ECX (std::string&), no stack arguments
constexpr ref::Addr kGeneralTextPtr = {0x6a5dc4, 0};     // g_generalText, GOG 0x6a5d5c (a TTextResource: +0x20 the lines)
constexpr ref::Addr kStrAssignCheat = {0x404180, 0x404140};  // thiscall H3String::Assign(const char*, size_t)
uint32_t Rd32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
std::string CheatLine(std::mt19937& r) {
    static const char* const kCodes[] = {"nwcbluepill", "nwcredpill", "nwcthereisnospoon", "NWCBluePill",
                                         "nWcReDpIlL", "NWCTHEREISNOSPOON", "nwcbluepil", "nwcredpill ",
                                         "nwcthereisnospoo", "nwcagents", "nwcbluepill\xe0", "\xcd\xc2\xd1redpill"};
    std::string s = kCodes[r() % (sizeof kCodes / sizeof kCodes[0])];
    if (r() % 6 == 0) {  // random bytes
        s.clear();
        const int n = int(r() % 230);
        for (int i = 0; i < n; ++i) s += char(1 + r() % 255);
    }
    return s;
}
}  // namespace

TEST(Diff_CombatCheatCode) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    std::vector<std::string> lines;
    for (int i = 0; i < 300; ++i) lines.push_back("general text " + std::to_string(i));
    std::vector<const char*> linePtrs;
    for (const std::string& l : lines) linePtrs.push_back(l.c_str());
    alignas(4) uint8_t fakeText[0x40] = {};
    Put32(fakeText + 0x20, uint32_t(uintptr_t(linePtrs.data())));
    uint32_t* generalText = At<uint32_t>(kGeneralTextPtr);
    const uint32_t savedText = *generalText;
    *generalText = uint32_t(uintptr_t(fakeText));
    std::mt19937 r(472010);
    std::mt19937 rc(0x4721bc);  // cov23: g_inCampaign one case in two (a stream of its own)
    uint8_t* inCampaign = At<uint8_t>(ref::Addr{0x69779c, 0});  // g_inCampaign (GOG 0x69774c)
    const uint8_t savedInCampaign = *inCampaign;
    h3::Random rng;
    Counter cheats, rngs;
    int refused = 0, recognized = 0, spellCodes = 0, campaignMarks = 0;
    h3::game::HeroWorld hw;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        hw.mapKind = mapKind;
        w.b.currentActiveSide = int32_t(r() % 2);
        const int32_t side = w.b.currentActiveSide;
        if (w.hasHero[side] && r() % 2) w.heroes[side].bodyArtifacts[17].id = r() % 2 ? 0 : -1;  // the spellbook slot
        const std::string line = CheatLine(r);
        WriteWorld(s, w);
        World ours = w;
        h3::combat::CombatCheatContext c;
        c.hero = ours.hasHero[side] ? &ours.heroes[side] : nullptr;
        c.tables = &s.tables;
        c.heroWorld = &hw;
        c.cheaterText = lines[261].c_str();
        const bool campaign = rc() % 2 != 0;
        uint8_t myCampaignCheater = 0;
        c.campaignCheater = campaign ? &myCampaignCheater : nullptr;
        std::string myLine = line;
        bool cheated = false;
        const uint32_t seed = r();
        Seed(rng, seed);
        const std::optional<bool> mine = CheckCombatCheatCode(ours.b, myLine, c, cheated, rng);
        if (!mine) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> before = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* cheater = s.Game() + 0x1f69c;  // game::m_isCheater (restored: the stand's game is shared)
        const uint8_t was = *cheater;
        *cheater = 0;
        uint8_t* campaignCheater = s.Game() + 0x1f458;  // the campaign's cheater flag (restored too)
        const uint8_t campaignWas = *campaignCheater;
        *campaignCheater = 0;
        *inCampaign = uint8_t(campaign);
        alignas(4) uint8_t str[16] = {};
        ref::CallThis<void*>(uint32_t(kStrAssignCheat), static_cast<void*>(str), line.c_str(), unsigned(line.size()));
        if (std::getenv("H3_TRACE"))
            std::printf("  case %d %s ptr %08x len %u mb %d pctype %08x s_b %08x\n", it, line.c_str(), Rd32(str + 4), Rd32(str + 8), *reinterpret_cast<int*>(0x68fb60), *reinterpret_cast<uint32_t*>(0x68fb6c), *reinterpret_cast<uint32_t*>(0x65f224));
        uint32_t* cmPtr = At<uint32_t>(ca::kCombatManager);
        const uint32_t savedCm = *cmPtr;
        *cmPtr = uint32_t(uintptr_t(s.cm));
        ref::CallFast<void>(kCheckCombatCheatCode, static_cast<void*>(str));
        *cmPtr = savedCm;
        const std::string refLine = TakeImageString(str);
        const bool refCheated = *cheater != 0;
        *cheater = was;
        const uint8_t refCampaignCheater = *campaignCheater;
        *campaignCheater = campaignWas;
        *inCampaign = savedInCampaign;
        campaignMarks += refCampaignCheater != 0;
        std::string what = "line '" + line + "' side " + Str(side);
        if (refLine != myLine) what += " (line '" + refLine + "' vs '" + myLine + "')";
        if (refCheated != cheated) what += " (cheater flag)";
        if (refCampaignCheater != myCampaignCheater) what += " (campaign cheater flag)";
        const std::string d = DiffWorld(s, ours, before);
        cheats.Check(d.empty() && refLine == myLine && refCheated == cheated && refCampaignCheater == myCampaignCheater,
                     what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        if (*mine) {
            ++recognized;
            if (line.size() > 12) ++spellCodes;
        }
    }
    *generalText = savedText;
    std::printf("  lines %d, codes recognized %d (nwcthereisnospoon %d, in a campaign %d), refused %d\n", cheats.runs,
                recognized, spellCodes, campaignMarks, refused);
    CHECK(campaignMarks > 0);
    CHECK_EQ(cheats.bad, 0);
    CHECK_EQ(rngs.bad, 0);
}
