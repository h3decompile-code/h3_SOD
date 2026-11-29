// Diff tests of castSpell, setNextArmy and the creature spells of a hidden battle (h3/combat/cast_spell, next_army)
// on the shared stand (combat_stand.h).
#include "difftest/combat_stand.h"
#include "h3/combat/battle_loop.h"

using namespace combat_stand;

// A VC6 std::set<int> of the image (+4 the head node; nodes: +0 left, +4 parent, +8 right, +0xc the value) in order.
std::set<int32_t> ReadImageSet(const uint8_t* set, uint32_t nil) {
    std::set<int32_t> out;
    const uint32_t head = U32At(set + 4);
    if (!head) return out;
    uint32_t n = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(head)));  // the leftmost
    for (int guard = 0; n != head && n != nil && guard < 1000; ++guard) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(n));
        out.insert(int32_t(U32At(p + 0xc)));
        uint32_t r = U32At(p + 8);
        if (r != nil) {
            while (U32At(reinterpret_cast<const uint8_t*>(uintptr_t(r))) != nil)
                r = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(r)));
            n = r;
        } else {
            uint32_t parent = U32At(p + 4);
            while (parent != head && n == U32At(reinterpret_cast<const uint8_t*>(uintptr_t(parent)) + 8)) {
                n = parent;
                parent = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(parent)) + 4);
            }
            n = parent;
        }
    }
    return out;
}

// combatManager::castSpell, parts 1 to 3 (h3/combat/cast_spell): heroes (a spellbook, mana, spell power, school skills,
// the duration artifacts, sometimes an Orb of Inhibition), creatures and artifacts casting the single-target spells
// (damage, influence, Stone, Poison, Bind, Age, the dispels, the acid breath) on random battles, with Magic Mirror's
// second hex, the resistance roll, magic plains, an anti-magic garrison and the opponent's army for the mana cost;
// Eagle Eye (the opponent's skill, specialty and artifacts; the image's sets built by their constructor and compared);
// the mass influence spells, mass Dispel (with the magic obstacles) and Cure; the area spells, Chain Lightning (the
// stacks' image heights random), Death Ripple, Destroy Undead, Armageddon and Berserk. The spells not ported yet are
// refused.
TEST(Diff_CombatAttack_CastSpell) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    constexpr uint32_t kCmSprites = 0x5404, kCmArmyGroups = 0x54c4;
    static const int32_t kSpells[] = {0x0f, 0x10, 0x11, 0x12, 0x39, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22,
                                      0x23, 0x24, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x30, 0x31, 0x32, 0x33, 0x34,
                                      0x35, 0x36, 0x37, 0x38, 0x3a, 0x3c, 0x3d, 0x3e, 0x46, 0x47, 0x48, 0x49, 0x4a,
                                      0x4b, 0x4e, 0x50, 0x25, 0x0d, 0x26, 0x13, 0x14, 0x15, 0x16, 0x17,
                                      0x18, 0x19, 0x1a, 0x3b, 0x2f, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44,
                                      0x45, 0x27, 0x28, 0x26, 0x27, 0x28, 0x0e, 0x0e, 0x0a, 0x0b, 0x0c, 0x0d};
    uint8_t* sprites[2] = {ImageNew(0x400), ImageNew(0x400)};
    uint8_t* groups[2] = {ImageNew(0x38), ImageNew(0x38)};
    const ref::Addr kSetCtor = {0x462470, 0x462a20};  // thiscall std::set<SpellID>::set (the cm constructor's)
    constexpr uint32_t kCmEagleEye = 0x545c, kCmObstacles = 0x13d58;
    std::vector<FakeObstacleDef> defs(8);
    // hero::useSpell reads g_advManager->m_status (+0x34; the hero locator update when active): a zeroed stand-in.
    const ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    *advSlot = uint32_t(uintptr_t(ImageNew(0x400)));
    // chainLightning hides and shows the pointer: a stand-in mouseManager whose hide count (+0x68) stays above 0 and
    // whose critical section (+0x78) is initialized.
    const ref::Addr kMouseManager = {0x6992b0, 0x6982d8};
    uint32_t* mouseSlot = At<uint32_t>(kMouseManager);
    const uint32_t savedMouse = *mouseSlot;
    uint8_t* mouse = ImageNew(0x100);
    Put32(mouse + 0x68, 1);
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mouse + 0x78));
    *mouseSlot = uint32_t(uintptr_t(mouse));
    std::mt19937 r(1111);
    h3::Random rng;
    Counter hero, creature, artifact, rngs;
    int refused = 0, resisted = 0, hurt = 0, influenced = 0, learned = 0, added = 0, raised = 0, placed = 0;
    int cloneSurrounded = 0, summonAtGate = 0;  // round 21: Clone sources surrounded, elementals at the gate
    std::array<int, 0x51> perSpell{}, refusedBy{};
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.currentActiveSide = int32_t(r() % 2);
        b.antiMagicGarrison = uint8_t(r() % 12 == 0);
        if (r() % 5 == 0) b.field.specialTerrain = 1;  // magic plains
        for (int k = 0; k < 2; ++k) {
            b.spellPower[size_t(k)] = int32_t(r() % 12);
            b.heroFrameType[size_t(k)] = int32_t(r() % 5);
            b.heroFrameIndex[size_t(k)] = int32_t(r() % 9);
            b.spellsCast[size_t(k)] = int32_t(r() % 2);
            b.hasArmyGroup[size_t(k)] = r() % 3 != 0;
            for (int32_t& t : b.armyGroupTypes[size_t(k)]) t = r() % 6 == 0 ? int32_t(0x14 + r() % 2) : int32_t(r() % 150);
            HeroState& h = w.heroes[k];
            h.bodyArtifacts[17] = {r() % 10 ? 0 : -1, -1};  // the spellbook
            if (r() % 15 == 0) h.bodyArtifacts[0] = {0x7e, -1};  // Orb of Inhibition
            if (r() % 6 == 0) h.bodyArtifacts[3] = {int32_t(std::array<int, 4>{0x4c, 0x4d, 0x4e, 0x8b}[r() % 4]), -1};
            h.spellPoints = int16_t(r() % 60);
            h.heroClass = int8_t(r() % 18);
            h.id = int32_t(r() % 156);
            h.secSkill[11] = int8_t(r() % 3 == 0 ? 1 + r() % 3 : 0);  // Eagle Eye
            if (r() % 4 == 0) h.bodyArtifacts[4] = {int32_t(0x3f + r() % 3), -1};
            h.level = int16_t(1 + r() % 30);
            for (int sp = 0; sp < 70; ++sp) h.learnedSpells[sp] = uint8_t(r() % 3 == 0);
            for (int sk : {14, 15, 16, 17}) h.secSkill[sk] = combat_stand::SchoolLevel(r);
        }
        // Familiars on either side.
        for (int k = 0; k < 2; ++k)
            if (r() % 4 == 0) b.stacks[size_t(k)][r() % size_t(b.stackCount[size_t(k)])].type = 0x2b;
        const int32_t spell = kSpells[r() % (sizeof kSpells / sizeof kSpells[0])];
        const Caster caster = r() % 5 == 0 ? Caster::Creature : r() % 6 == 0 ? Caster::Artifact : Caster::Hero;
        StackRef t = PickStack(r, b);
        int32_t hex = t.Null() ? int32_t(r() % kHexCount) : b.At(t).position;
        int32_t hex2 = -1;
        if (spell == 0x3f && r() % 8 != 0) {
            hex2 = int32_t(r() % kHexCount);  // Teleport's destination
        } else if (r() % 6 == 0) {
            const StackRef t2 = PickStack(r, b);
            hex2 = t2.Null() ? int32_t(r() % kHexCount) : b.At(t2).position;
        }
        const int32_t level = int32_t(r() % 4), power = int32_t(r() % 10);
        for (uint8_t& n : b.onNativeTerrain) n = uint8_t(r() % 2);
        // Earthquake: standing walls (a siege).
        if (spell == 0x0e && r() % 4 != 0)
            for (int32_t& wl : b.wallLevel) wl = int32_t(r() % 4);
        Put32(mouse + 0x68, spell == 0x0e ? 0 : 1);  // Earthquake only shows the pointer
        // Free slots for the stacks the spells add (summoning, clone), sometimes a gone summoned stack to replace.
        for (int sd = 0; sd < 2; ++sd) {
            b.summonedElemental[size_t(sd)] = int32_t(r() % 3) - 1;
            if (r() % 3 != 0)
                for (int32_t i = b.stackCount[size_t(sd)]; i < kStacksPerSide; ++i) b.stacks[size_t(sd)][size_t(i)].type = -1;
            if (r() % 6 == 0) {
                BattleStack& g = b.stacks[size_t(sd)][r() % size_t(b.stackCount[size_t(sd)])];
                if (g.position < 0 || g.position >= kHexCount || b.field.cellSide[size_t(g.position)] != sd) {
                    g.count = 0;
                    g.info.flags |= kStackGone | (1u << 22);
                }
            }
        }
        // Corpses for the resurrection spells: gone stacks off the grid become dead stacks of their cells.
        if (spell == 0x26 || spell == 0x27 || spell == 0x28) {
            if (r() % 4 != 0)
                for (DeadList& dl : b.dead) dl.count = 0;  // no random corpse lists (their stack indices are noise)
            std::vector<int32_t> corpses;
            for (int sd = 0; sd < 2; ++sd)
                for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                    BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                    if (r() % 3 == 0 && !(st.info.flags & kStackGone) && st.position >= 0 && st.position < kHexCount &&
                        b.field.cellSide[size_t(st.position)] == sd)
                        st.count = int32_t(r() % std::max(1, st.startCount));  // a living stack below its count
                    // A single-hex stack of the caster's side dies here now and then.
                    if (sd == b.currentActiveSide && r() % 3 == 0 && !(st.info.flags & (kStackGone | kDoubleWide)) &&
                        st.position >= 0 && st.position < kHexCount && b.field.cellSide[size_t(st.position)] == sd &&
                        b.field.cellIndex[size_t(st.position)] == i) {
                        b.field.cellSide[size_t(st.position)] = -1;
                        b.field.cellIndex[size_t(st.position)] = -1;
                        st.info.flags |= kStackGone;
                    }
                    if (!(st.info.flags & kStackGone) || st.position < 0 || st.position >= kHexCount) continue;
                    if (b.field.cellSide[size_t(st.position)] >= 0) continue;
                    st.count = 0;
                    st.isDead = 0;  // processDeath has run
                    if (spell == 0x27 && r() % 4 != 0) {  // a Necropolis creature (the table's undead flag decides)
                        st.type = int32_t(0x38 + r() % 14);
                        st.info = s.stats[size_t(st.type)];
                    }
                    st.startCount = std::max(1, st.startCount);
                    st.info.flags |= spell == 0x27 ? (1u << 18) : kAlive;  // undead / alive, now and then not
                    if (r() % 5 == 0) st.info.flags ^= spell == 0x27 ? (1u << 18) : kAlive;
                    DeadList& d = b.dead[size_t(st.position)];
                    if (d.count >= kDeadPerHex || d.count < 0) d.count = 0;
                    d.side[d.count] = int8_t(sd);
                    d.index[d.count] = int8_t(i);
                    d.second[d.count] = (st.info.flags & kDoubleWide) ? int8_t(r() % 2) : int8_t(-1);
                    ++d.count;
                    corpses.push_back(st.position);
                }
            if (!corpses.empty() && r() % 3 != 0) hex = corpses[r() % corpses.size()];
            for (int32_t& p : b.spellPower) p += int32_t(r() % 40);  // enough for a creature's hit points
            if (spell == 0x28 && r() % 4 != 0) {
                const StackRef v = PickStack(r, b);
                hex2 = v.Null() ? -1 : b.At(v).position;  // the stack sacrificed
            }
        }
        for (int sd = 0; sd < 2; ++sd)
            for (BattleStack& a : b.stacks[size_t(sd)]) a.resources[2] = uint32_t(60 + r() % 80);  // the image height
        // Magic obstacles for mass Dispel (none for Clone: computeMaxExtent asks the obstacles' sprites for their frames).
        if (r() % 3 == 0 && spell != 0x41) {
            b.obstacles.resize(1 + r() % 4);
            for (Battle::Obstacle& o : b.obstacles) {
                o.anchor = uint8_t(r() % kHexCount);
                o.ownerSide = int8_t(r() % 2);
                o.cells.clear();
                b.obstacleIndex[o.anchor] = int32_t(&o - b.obstacles.data());
                b.field.obstacleBits[o.anchor] = uint8_t(r() % 2 ? 0x10 | 1 : 0x04 | 1);
                o.dispelEffect = r() % 4 == 0 ? -1 : int32_t(r() % 80);
            }
        }
        if (spell == 0x40 && !b.obstacles.empty() && r() % 4 != 0)
            hex = b.obstacles[r() % b.obstacles.size()].anchor;  // Remove Obstacle on an obstacle
        // Round 21 (its own stream: the cases above stay as they were): Clone on a double-wide stack whose head has
        // no free cell at distance 1 (the six cells blocked, obstacle bit 2), so mirrorImage goes on to the tail's
        // search (GOG 0x5a6cd7..0x5a6d73, both facings).
        if (spell == 0x41) {
            std::mt19937 rc(uint32_t(it) * 7919u + 21u);
            if (rc() % 4 != 0) {
                std::vector<StackRef> wide;
                for (int sd = 0; sd < 2; ++sd)
                    for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                        const BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                        if ((st.info.flags & kDoubleWide) && !(st.info.flags & kStackGone) && st.position >= 0 &&
                            st.position < kHexCount && b.field.cellSide[size_t(st.position)] == sd &&
                            b.field.cellIndex[size_t(st.position)] == i)
                            wide.push_back(StackRef{int8_t(sd), int8_t(i)});
                    }
                if (!wide.empty()) {
                    const StackRef w2 = wide[rc() % wide.size()];
                    BattleStack& st = b.At(w2);
                    hex = st.position;
                    const int32_t tail = st.position + (st.orientation ? 1 : -1);
                    // One time in two the tail's ring too (the tail's search then reaches its direction checks).
                    const bool both = rc() % 2 == 0;
                    for (int32_t dir = 0; dir < 6; ++dir) {
                        const std::optional<int32_t> n = AdjacentHexNoArmy(b, st.position, dir);
                        if (n && *n >= 0 && *n < kHexCount && *n != tail) b.field.obstacleBits[size_t(*n)] |= 2;
                        if (!both || tail < 0 || tail >= kHexCount) continue;
                        const std::optional<int32_t> m = AdjacentHexNoArmy(b, tail, dir);
                        if (m && *m >= 0 && *m < kHexCount && *m != st.position) b.field.obstacleBits[size_t(*m)] |= 2;
                    }
                    ++cloneSurrounded;
                }
            }
        }
        // Round 21: the defender summons an elemental in a siege with the drawbridge up (siege kind 3) while columns
        // 12..15 and column 11 but its gate row are blocked: the elemental lands on the gate (hex 96), so
        // shouldLowerDoor holds and the door is lowered first (summonElemental GOG 0x5a71e0 / 0x5a71ef).
        if (spell >= 0x42 && spell <= 0x45) {
            std::mt19937 rc(uint32_t(it) * 6007u + 21u);
            if (rc() % 2 == 0 && b.field.cellSide[0x5f] < 0 && b.field.cellSide[0x60] < 0 &&
                b.field.cellSide[0x5e] < 0 && b.dead[0x5f].count == 0 && b.dead[0x5e].count == 0) {
                b.currentActiveSide = 1;
                b.field.siege = 1;
                b.field.siegeKind = 3;
                for (int32_t row = 0; row < 11; ++row)
                    for (int32_t col = 11; col <= 15; ++col)
                        if (!(col == 11 && row == 5)) b.field.obstacleBits[size_t(row * 17 + col)] |= 2;
                b.field.obstacleBits[0x60] &= uint8_t(~2u);
                ++summonAtGate;
            }
        }
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18 + 4);
        std::vector<std::vector<uint8_t>> infos(b.obstacles.size(), std::vector<uint8_t>(16, 0));
        for (size_t q = 0; q < b.obstacles.size(); ++q) {
            uint8_t* e = obs + q * 0x18;
            defs[q].released = 0;
            Put32(e, uint32_t(uintptr_t(&defs[q])));
            Put32(e + 4, uint32_t(uintptr_t(infos[q].data())));
            e[8] = b.obstacles[q].anchor;
            e[9] = uint8_t(b.obstacles[q].ownerSide);
            e[0xa] = b.obstacles[q].triggered;
            Put32(e + 0xc, uint32_t(b.obstacles[q].damage));
            Put32(e + 0x10, uint32_t(b.obstacles[q].duration));
            Put32(e + 0x14, uint32_t(b.obstacles[q].dispelEffect));
        }
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        Put32(s.cm + kCmObstacles + 0xc, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));  // full: push_back moves it
        uint32_t nil = 0;
        for (int k = 0; k < 2; ++k) {
            ref::CallThis<void*>(kSetCtor, Vp(s.cm + kCmEagleEye + 0x10 * k));
            nil = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(U32At(s.cm + kCmEagleEye + 4))) + 4);
        }
        for (int k = 0; k < 2; ++k) {
            Put32(s.cm + kCmSprites + 4 * k, uint32_t(uintptr_t(sprites[k])));
            std::memcpy(groups[k], b.armyGroupTypes[size_t(k)].data(), 28);
            Put32(s.cm + kCmArmyGroups + 4 * k, b.hasArmyGroup[size_t(k)] ? uint32_t(uintptr_t(groups[k])) : 0);
        }
        World ours = w;
        CombatContext c = s.Context(ours.b.field, mapKind);
        constexpr uint32_t kNow = 0x5eed0000;  // the new stacks' GameTime::get, taken from the image after the call
        c.now = kNow;
        const uint32_t seed = r();
        Seed(rng, seed);
        const std::optional<bool> ro = CastSpell(ours.b, spell, hex, caster, hex2, level, power,
                                                 {ours.hasHero[0] ? &ours.heroes[0] : nullptr,
                                                  ours.hasHero[1] ? &ours.heroes[1] : nullptr},
                                                 c, rng);
        if (!ro) {
            ++refused;
            ++refusedBy[size_t(spell)];
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        ref::CallThis<void>(ca::kCastSpell, Vp(s.cm), spell, hex, int32_t(caster), hex2, level, power);
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& o = ours.b.stacks[size_t(sd)][size_t(i)];
                if (o.lastAnimationTime == kNow) o.lastAnimationTime = U32At(s.Stack(sd, i) + 0xfc);
            }
        std::string d = DiffWorld(s, ours, snapshot);
        for (int k = 0; k < 2; ++k)
            if (ReadImageSet(s.cm + kCmEagleEye + 0x10 * k, nil) != ours.b.eagleEye[size_t(k)]) d += "eagle eye ";
        {
            // The obstacles as the image has them now (the spells push new ones; the vector may have moved).
            const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(s.cm + kCmObstacles + 4)));
            const uint32_t n = (U32At(s.cm + kCmObstacles + 8) - U32At(s.cm + kCmObstacles + 4)) / 0x18;
            if (n != ours.b.obstacles.size()) d += "obstacles " + Str(int(n)) + "/" + Str(int(ours.b.obstacles.size())) + " ";
            for (uint32_t q = 0; q < n && q < ours.b.obstacles.size(); ++q) {
                const uint8_t* e = first + q * 0x18;
                const Battle::Obstacle& o = ours.b.obstacles[q];
                const uint8_t* info = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(e + 4)));
                std::vector<int8_t> cells(info[6], 0);
                for (size_t k = 0; k < cells.size(); ++k) cells[k] = int8_t(info[8 + k]);
                if ((U32At(e) != 0) != o.present || e[8] != o.anchor || int8_t(e[9]) != o.ownerSide ||
                    e[0xa] != o.triggered || int32_t(U32At(e + 0xc)) != o.damage ||
                    int32_t(U32At(e + 0x10)) != o.duration || int32_t(U32At(e + 0x14)) != o.dispelEffect ||
                    cells != o.cells)
                    d += "obstacle[" + Str(int(q)) + "] ";
            }
            placed += int(ours.b.obstacles.size() - b.obstacles.size());
            // The new obstacles' sprites leave the image's resource cache again (vftable slot 1: the release), so
            // the DEF tests that run later find it as they expect.
            for (uint32_t q = uint32_t(b.obstacles.size()); q < n; ++q) {
                const uint32_t sprite = U32At(first + q * 0x18);
                if (!sprite) continue;
                const uint32_t release = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(U32At(
                                                   reinterpret_cast<const uint8_t*>(uintptr_t(sprite))))) + 4);
                ref::CallThis<void>(release, reinterpret_cast<void*>(uintptr_t(sprite)));
            }
        }
        learned += int(ours.b.eagleEye[0].size() + ours.b.eagleEye[1].size());
        ++perSpell[size_t(spell)];
        added += ours.b.stackCount[0] + ours.b.stackCount[1] - w.b.stackCount[0] - w.b.stackCount[1];
        Counter* k = caster == Caster::Hero ? &hero : caster == Caster::Creature ? &creature : &artifact;
        k->Check(d.empty(), "spell " + Str(spell) + " caster " + Str(int(caster)) + " hex " + Str(hex) + "/" + Str(hex2) +
                                ": " + d);
        rngs.Check(SameRng(rng), "spell " + Str(spell) + " rng");
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                const BattleStack& a = w.b.stacks[size_t(sd)][size_t(i)];
                const BattleStack& o = ours.b.stacks[size_t(sd)][size_t(i)];
                hurt += o.count < a.count;
                raised += o.count > a.count;
                influenced += o.activeSpellCount != a.activeSpellCount;
            }
        resisted += ours.heroes[b.currentActiveSide].spellPoints != w.heroes[b.currentActiveSide].spellPoints;
    }
    *advSlot = savedAdv;
    *mouseSlot = savedMouse;
    std::printf("  hero casts %d, creature casts %d, artifact casts %d (stacks hurt %d, influenced %d, mana paid %d, "
                "eagle eye %d, stacks added %d, raised %d, obstacles placed %d), refused %d\n",
                hero.runs, creature.runs, artifact.runs, hurt, influenced, resisted, learned, added, raised, placed, refused);
    std::printf("  clone sources surrounded %d, elementals summoned at the gate %d\n", cloneSurrounded, summonAtGate);
    std::string never;
    for (int32_t sp : kSpells)
        if (perSpell[size_t(sp)] == 0) never += " " + Str(sp);
    if (!never.empty()) std::printf("  never run:%s\n", never.c_str());
    if (std::getenv("H3_VERBOSE")) {
        std::string why;
        for (size_t sp = 0; sp < refusedBy.size(); ++sp)
            if (refusedBy[sp]) why += " " + Str(int(sp)) + ":" + Str(refusedBy[sp]) + "/" + Str(perSpell[sp]);
        std::printf("  refused/run by spell:%s\n", why.c_str());
    }
    for (const Counter* c : {&hero, &creature, &artifact, &rngs}) CHECK_EQ(c->bad, 0);
}

// combatManager::setNextArmy (h3/combat/next_army) with getControl and doSpellAI's early exits: the acting stack and
// side, the pending artifact casts (Angelic Alliance, Armor of the Damned), Wraiths draining mana, Faerie Dragons
// choosing a spell, Enchanters casting; the AI's own spell choice is refused by our side and not run. Auto combat is on
// in the image (getControl then leaves the input alone).
TEST(Diff_CombatAttack_SetNextArmy) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    constexpr uint32_t kCmSprites = 0x5404, kCmArmyGroups = 0x54c4, kCmAutoCombat = 0x132c4;
    const ref::Addr kSetNextArmy = {0x464f10, 0x4654c0};  // thiscall cm::(side, index)
    uint8_t* sprites[2] = {ImageNew(0x400), ImageNew(0x400)};
    uint8_t* groups[2] = {ImageNew(0x38), ImageNew(0x38)};
    const ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    *advSlot = uint32_t(uintptr_t(ImageNew(0x400)));
    std::mt19937 r(2222);
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, artifactCasts = 0, drained = 0, faerie = 0, enchanted = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.tacticsPhase = uint8_t(r() % 6 == 0);
        b.waitPhase = uint8_t(r() % 4 == 0);
        b.antiMagicGarrison = uint8_t(r() % 12 == 0);
        if (r() % 5 == 0) b.field.specialTerrain = 1;
        b.nextAction = int32_t(r() % 5);
        b.thisNetHasControl = int32_t(r() % 2);
        b.lastCellIndex = int32_t(r() % 200);
        b.lastCommand = int32_t(r() % 12);
        for (int k = 0; k < 2; ++k) {
            b.spellPower[size_t(k)] = int32_t(r() % 12);
            b.spellsCast[size_t(k)] = int32_t(r() % 4 != 0);
            b.artifactCast[size_t(k)] = uint8_t(r() % 2);
            b.turnSinceLastEnchanter[size_t(k)] = int32_t(r() % 5);
            b.hasArmyGroup[size_t(k)] = r() % 3 != 0;
            for (int32_t& g : b.armyGroupTypes[size_t(k)]) g = int32_t(r() % 150);
            HeroState& h = w.heroes[k];
            h.bodyArtifacts[17] = {r() % 10 ? 0 : -1, -1};  // the spellbook
            if (r() % 3 == 0) h.bodyArtifacts[5] = {0x81, -1};  // Angelic Alliance
            if (r() % 3 == 0) h.bodyArtifacts[6] = {0x84, -1};  // Armor of the Damned
            h.spellPoints = int16_t(int32_t(r() % 12) - 1);
            h.heroClass = int8_t(r() % 18);
            h.id = int32_t(r() % 156);
            for (int sk : {14, 15, 16, 17}) h.secSkill[sk] = combat_stand::SchoolLevel(r);
        }
        // The stack whose turn begins, sometimes a Wraith, a Faerie Dragon or an Enchanter.
        const int32_t side = int32_t(r() % 2);
        const int32_t index = int32_t(r() % uint32_t(b.stackCount[size_t(side)]));
        BattleStack& st = b.stacks[size_t(side)][size_t(index)];
        if (r() % 2) {
            st.type = std::array<int32_t, 3>{0x3d, 0x86, 0x88}[r() % 3];
            st.info = s.stats[size_t(st.type)];
            if (r() % 5 == 0) st.info.spellCharges = 0;
        }
        for (int sd = 0; sd < 2; ++sd)  // a second Enchanter somewhere
            if (r() % 4 == 0) {
                BattleStack& e = b.stacks[size_t(sd)][r() % size_t(b.stackCount[size_t(sd)])];
                e.type = 0x88;
                e.info = s.stats[0x88];
            }
        WriteWorld(s, w);
        Put32(s.cm + kCmAutoCombat, 1);
        for (int k = 0; k < 2; ++k) {
            Put32(s.cm + kCmSprites + 4 * k, uint32_t(uintptr_t(sprites[k])));
            std::memcpy(groups[k], b.armyGroupTypes[size_t(k)].data(), 28);
            Put32(s.cm + kCmArmyGroups + 4 * k, b.hasArmyGroup[size_t(k)] ? uint32_t(uintptr_t(groups[k])) : 0);
        }
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        // The AI's spell choice (doSpellAI past its early exits) is checked by Diff_CombatAi_Retreat.
        const std::optional<bool> ro =
            BeginStackTurn(ours.b, side, index,
                           {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr}, c,
                           rng);
        const std::optional<bool> skips = ro ? SpellAiSkips(ours.b, c) : std::nullopt;
        if (!ro || !skips || !*skips) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        ref::CallThis<void>(kSetNextArmy, Vp(s.cm), side, index);
        const std::string d = DiffWorld(s, ours, snapshot);
        runs.Check(d.empty(), "side " + Str(side) + " index " + Str(index) + " type " + Str(st.type) + ": " + d);
        rngs.Check(SameRng(rng), "side " + Str(side) + " index " + Str(index) + " rng");
        for (int k = 0; k < 2; ++k) {
            artifactCasts += w.b.artifactCast[size_t(k)] && !ours.b.artifactCast[size_t(k)];
            drained += ours.heroes[k].spellPoints != w.heroes[k].spellPoints;
            enchanted += ours.b.turnSinceLastEnchanter[size_t(k)] != w.b.turnSinceLastEnchanter[size_t(k)];
        }
        faerie += ours.b.At(StackRef{int8_t(side), int8_t(index)}).faerieDragonSpell != st.faerieDragonSpell;
    }
    *advSlot = savedAdv;
    std::printf("  setNextArmy %d (artifact casts %d, mana changed %d, faerie spells %d, enchanter casts %d), "
                "refused %d\n",
                runs.runs, artifactCasts, drained, faerie, enchanted, refused);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
}

// isCreatureSpellUsefulOnTarget (h3/combat/next_army): the enchanters' and the AI's test of a creature spell on a
// stack, for the spells with their own rules and some without, on random battles.
TEST(Diff_CombatAttack_CreatureSpellUseful) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kUseful = {0x4477a0, 0x448020};  // fastcall (spell, army*) -> bool
    static const int32_t kSpells[] = {0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x24, 0x25, 0x29, 0x2a,
                                      0x2b, 0x2c, 0x2d, 0x2e, 0x30, 0x34, 0x35, 0x36, 0x37};
    std::mt19937 r(3333);
    Counter runs;
    int useful = 0, refused = 0;
    for (int it = 0; it < test::Cases(20000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.currentActiveSide = int32_t(r() % 2);
        for (int k = 0; k < 2; ++k) w.heroes[k].bodyArtifacts[17] = {r() % 3 ? 0 : -1, -1};
        const StackRef target = PickStack(r, b);
        if (target.Null()) continue;
        const int32_t spell = kSpells[r() % (sizeof kSpells / sizeof kSpells[0])];
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const std::optional<bool> ours = CreatureSpellUseful(w.b, spell, target, c);
        if (!ours) {
            ++refused;
            continue;
        }
        const bool image = ref::CallFast<uint8_t>(kUseful, spell, Vp(s.Stack(target.side, target.index))) != 0;
        useful += *ours;
        runs.Check(image == *ours, "spell " + Str(spell) + " target " + Str(int(target.side)) + "/" +
                                       Str(int(target.index)) + ": " + Str(int(image)) + "/" + Str(int(*ours)));
    }
    std::printf("  isCreatureSpellUsefulOnTarget %d (useful %d), refused %d\n", runs.runs, useful, refused);
    CHECK_EQ(runs.bad, 0);
}

// army::canCastSpell(hex) (CreatureCanCastAt in h3/combat/ai_creature_spell): the creature spell casters (Archangel
// and Pit Lord through canCastResurrect, Master Genie, Faerie Dragon, the four elementals, Ogre Mage) and others,
// hypnotized ones (the controlling side flips), charges of -1..2, cells with an enemy, an own stack, any cell and
// cells off the grid, on random battles.
TEST(Diff_CombatAttack_CanCastAt) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kCanCast = {0x4473e0, 0};       // thiscall army::(hex) -> bool
    const ref::Addr kCanResurrect = {0x4470f0, 0};  // thiscall army::canCastResurrect(hex) -> bool
    static const int32_t kCasters[] = {0x0d, 0x33, 0x25, 0x86, 0x7f, 0x7b, 0x81, 0x7d, 0x5b, 0x0c, 0x88};
    static const int32_t kDragonSpells[] = {0x0f, 0x10, 0x11, 0x14, 0x15, 0x16, 0x17, 0x1d, 0x1e, 0x2b, 0x36, -1, 70};
    static const int32_t kOddHexes[] = {-1, 0, 16, 17, 186, 187, 188, 200, -100};
    std::mt19937 r(5150);
    Counter runs;
    int can = 0, refused = 0, hypnotized = 0;
    for (int it = 0; it < test::Cases(12000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.currentActiveSide = int32_t(r() % 2);
        for (int k = 0; k < 2; ++k) w.heroes[k].bodyArtifacts[17] = {r() % 3 ? 0 : -1, -1};
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        BattleStack& a = b.At(self);
        a.type = kCasters[r() % (sizeof kCasters / sizeof kCasters[0])];
        a.info = s.stats[size_t(a.type)];
        a.info.spellCharges = int32_t(r() % 4) - 1;
        a.faerieDragonSpell = kDragonSpells[r() % (sizeof kDragonSpells / sizeof kDragonSpells[0])];
        a.spellDuration[kSpellHypnotize] = r() % 4 == 0 ? int32_t(1 + r() % 3) : 0;
        hypnotized += a.spellDuration[kSpellHypnotize] != 0;
        // Wounded stacks (below their starting count): the raisers' targets, so getResurrectionSize runs.
        if (r() % 2)
            for (int sd = 0; sd < 2; ++sd)
                for (int i = 0; i < b.stackCount[size_t(sd)]; ++i)
                    if (r() % 2) {
                        BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                        st.startCount = st.count + int32_t(1 + r() % 30);
                    }
        int32_t hex;
        const uint32_t pick = r() % 8;
        if (pick < 5) {
            const StackRef t = PickStack(r, b, pick < 2 ? 1 - self.side : self.side);
            hex = t.Null() ? int32_t(r() % kHexCount) : b.At(t).position;
        } else if (pick == 5) {
            hex = kOddHexes[r() % (sizeof kOddHexes / sizeof kOddHexes[0])];
        } else {
            hex = int32_t(r() % kHexCount);
        }
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const std::optional<bool> ours = CreatureCanCastAt(w.b, self, hex, c);
        if (!ours) {
            ++refused;
            continue;
        }
        const bool image = ref::CallThis<uint8_t>(kCanCast, Vp(s.Stack(self.side, self.index)), hex) != 0;
        // canCastResurrect(hex) on its own (getCommand's and the AI's call) for the two raisers on the grid: the
        // same answer (it skips only canCastSpell's grid check).
        if ((a.type == 0x0d || a.type == 0x33) && hex >= 0 && hex < kHexCount) {
            const bool raise = ref::CallThis<uint8_t>(kCanResurrect, Vp(s.Stack(self.side, self.index)), hex) != 0;
            runs.Check(raise == *ours, "it " + Str(it) + " canCastResurrect type " + Str(a.type) + " hex " +
                                           Str(hex) + ": " + Str(int(raise)) + "/" + Str(int(*ours)));
        }
        can += *ours;
        runs.Check(image == *ours, "it " + Str(it) + " type " + Str(a.type) + " charges " + Str(a.info.spellCharges) +
                                       " hex " + Str(hex) + ": " + Str(int(image)) + "/" + Str(int(*ours)));
    }
    std::printf("  canCastSpell %d (can %d, hypnotized casters %d), refused %d\n", runs.runs, can, hypnotized,
                refused);
    CHECK_EQ(runs.bad, 0);
    CHECK(can > 0);
}

// army::canFit(hex, allowShifting, &newHex) (CanFit, CanFitShifting in h3/combat/combat_path) called directly: single
// and double-wide stacks facing both ways, with and without shifting, cells with own and other stacks, the acting
// stack's cells, the edge columns and hexes off the grid, sieges (the gate hexes).
TEST(Diff_CombatAttack_CanFit) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kCanFit = {0x446960, 0};  // thiscall army::(hex, allowShifting, int* newHex) -> int
    static const int32_t kOddHexes[] = {-1, 0, 1, 15, 16, 17, 18, 186, 187, 188, 0xfe, -100};
    std::mt19937 r(6161);
    Counter runs;
    int fit = 0, shifted = 0, refused = 0;
    for (int it = 0; it < test::Cases(12000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        f.hasMoat = 0;
        b.obstacles.clear();
        b.obstacleIndex.fill(-1);
        if (r() % 4 == 0) {
            f.siege = int32_t(1 + r() % 3);
            f.hasTown = true;
            f.siegeKind = int32_t(r() % 4);
        }
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        BattleStack& a = b.At(self);
        if (r() % 2) a.info.flags |= kDoubleWide;
        a.orientation = int32_t(r() % 2);
        const StackRef acting = PickStack(r, b);
        if (!acting.Null()) {
            b.currentMonSide = acting.side;
            b.currentMonIndex = acting.index;
        }
        int32_t hex;
        const uint32_t pick = r() % 6;
        if (pick < 2) {
            const StackRef t = PickStack(r, b);
            hex = t.Null() ? int32_t(r() % kHexCount) : b.At(t).position + int32_t(r() % 3) - 1;
        } else if (pick == 2) {
            hex = kOddHexes[r() % (sizeof kOddHexes / sizeof kOddHexes[0])];
        } else {
            hex = int32_t(r() % kHexCount);
        }
        const bool shifting = r() % 2;
        WriteWorld(s, w);
        int32_t newHex = -7;
        const std::optional<bool> ours = shifting ? CanFitShifting(w.b, self, hex, newHex) : CanFit(w.b, self, hex);
        if (!ours) {
            ++refused;
            continue;
        }
        int32_t imageHex = -7;
        const bool image = ref::CallThis<int32_t>(kCanFit, Vp(s.Stack(self.side, self.index)), hex,
                                                  int32_t(shifting), shifting ? &imageHex : nullptr) != 0;
        fit += *ours;
        shifted += shifting && *ours && newHex != hex;
        runs.Check(image == *ours && imageHex == newHex,
                   "it " + Str(it) + " hex " + Str(hex) + (shifting ? " shifting" : "") + ": " + Str(int(image)) +
                       "/" + Str(int(*ours)) + " new " + Str(imageHex) + "/" + Str(newHex));
    }
    std::printf("  canFit %d (fits %d, shifted %d), refused %d\n", runs.runs, fit, shifted, refused);
    CHECK_EQ(runs.bad, 0);
    CHECK(fit > 0 && shifted > 0);
}

// Small spell helpers called directly with values around their limits: getElementalType (every spell id from -3 to
// 100), combatManager::findSpellTarget (hexes past both ends of the grid, the resurrection spells, first and second
// targets) and isValidTeleport (cells the stack does not fit on, its own cell, any cell, off the grid).
TEST(Diff_CombatAttack_SpellHelpers) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kElementalType = {0x5a9670, 0};  // fastcall (spell) -> creature
    const ref::Addr kFindTarget = {0x5a3c60, 0};     // thiscall cm::(spell, side, hex, first, creatureSpell) -> army*
    const ref::Addr kValidTeleport = {0x5a3a10, 0};  // thiscall cm::(army*, hex) -> bool
    Counter types;
    for (int32_t spell = -3; spell <= 100; ++spell) {
        const int32_t image = ref::CallFast<int32_t>(kElementalType, spell);
        types.Check(image == ElementalType(spell), "getElementalType " + Str(spell) + ": " + Str(image) + "/" +
                                                       Str(ElementalType(spell)));
    }
    static const int32_t kOddHexes[] = {-1, 0, 16, 17, 186, 187, 188, 200, -100, 0x7fffffff};
    static const int32_t kSpells[] = {0x26, 0x27, 0x28, 0x0f, 0x10, 0x2b, 0x1b, -1, 70};
    std::mt19937 r(7171);
    Counter targets, teleports;
    int refused = 0, found = 0, valid = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.field.hasMoat = 0;
        b.obstacles.clear();
        b.obstacleIndex.fill(-1);
        b.currentActiveSide = int32_t(r() % 2);
        int32_t hex = r() % 4 == 0 ? kOddHexes[r() % (sizeof kOddHexes / sizeof kOddHexes[0])] : int32_t(r() % kHexCount);
        const StackRef self = PickStack(r, b);
        if (!self.Null() && r() % 4 == 0) hex = b.At(self).position;
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const int32_t spell = kSpells[r() % (sizeof kSpells / sizeof kSpells[0])];
        const int32_t side = int32_t(r() % 2);
        const bool first = r() % 2;
        const int32_t creatureSpell = int32_t(r() % 2);
        if (spell >= 0 && spell < 70) {
            const std::optional<StackRef> ours = FindSpellTarget(w.b, spell, side, hex, first, creatureSpell, c);
            if (!ours) {
                ++refused;
            } else {
                const uint8_t* image = ref::CallThis<uint8_t*>(kFindTarget, Vp(s.cm), spell, side, hex,
                                                               int32_t(first), creatureSpell);
                const uint8_t* want = ours->Null() ? nullptr : s.Stack(ours->side, ours->index);
                found += image != nullptr;
                targets.Check(image == want, "findSpellTarget spell " + Str(spell) + " hex " + Str(hex));
            }
        }
        if (!self.Null() && hex >= -1 && hex <= 200) {  // canFit inside reads the cell only for hexes on the grid
            const std::optional<bool> ours = ValidTeleport(w.b, self, hex, c);
            if (!ours) {
                ++refused;
            } else {
                const bool image = ref::CallThis<uint8_t>(kValidTeleport, Vp(s.cm), Vp(s.Stack(self.side, self.index)),
                                                          hex) != 0;
                valid += image;
                teleports.Check(image == *ours, "isValidTeleport hex " + Str(hex) + ": " + Str(int(image)) + "/" +
                                                    Str(int(*ours)));
            }
        }
    }
    std::printf("  getElementalType %d; findSpellTarget %d (a stack %d); isValidTeleport %d (valid %d); refused %d\n",
                types.runs, targets.runs, found, teleports.runs, valid, refused);
    for (const Counter* k : {&types, &targets, &teleports}) CHECK_EQ(k->bad, 0);
    CHECK(found > 0 && valid > 0);
}

// combatManager::validSpellTarget GOG 0x5a39c0 and hasValidSpellTarget 0x5a40d0 (h3/combat/cast_spell ValidSpellTarget,
// HasValidSpellTarget) called directly on random battles whose cells carry obstacles (the obstacle index and the
// obstacle bits, magic ones and fire walls among them): Remove Obstacle on and off an obstacle at every mastery (a
// hacked map's -2..7 too), Fire Wall and Force Field near the edges and obstacles, the stack spells, other spells,
// odd hexes.
TEST(Diff_CombatAttack_ValidSpellTarget) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kValid = {0x5a3cd0, 0};     // thiscall cm::(spell, mastery, hex, side, first, creatureSpell) -> bool
    const ref::Addr kHasValid = {0x5a43e0, 0};  // thiscall cm::(spell, mastery, side, first, creatureSpell) -> bool
    static const int32_t kOddHexes[] = {-1, 0, 16, 17, 186, 187, 188, 200, -100};
    static const int32_t kSpells[] = {64, 64, 64, 13, 12, 15, 16, 18, 0x1b, 0x26, 53, 41, 1, 7};
    static const int32_t kMasteries[] = {-2, -1, 4, 5, 7};
    std::mt19937 r(6464);
    Counter valid, has;
    int refused = 0, yes = 0, removable = 0, hasYes = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.field.hasMoat = 0;
        b.obstacles.clear();
        b.obstacleIndex.fill(-1);
        for (int h = 0; h < kHexCount; ++h)
            if (r() % 5 == 0) {
                b.obstacleIndex[size_t(h)] = int32_t(r() % 4);
                b.field.obstacleBits[size_t(h)] = uint8_t(r() % 3 ? r() % 0x40 : r());
            }
        b.currentActiveSide = int32_t(r() % 2);
        int32_t hex = r() % 6 == 0 ? kOddHexes[r() % std::size(kOddHexes)] : int32_t(r() % kHexCount);
        const StackRef self = PickStack(r, b);
        if (!self.Null() && r() % 4 == 0) hex = b.At(self).position;
        WriteWorld(s, w);
        const CombatContext c = s.Context(w.b.field, mapKind);
        const int32_t spell = kSpells[r() % std::size(kSpells)];
        const int32_t mastery = r() % 6 == 0 ? kMasteries[r() % std::size(kMasteries)] : int32_t(r() % 4);
        const int32_t side = int32_t(r() % 2);
        const bool first = r() % 2;
        const int32_t creatureSpell = int32_t(r() % 2);
        const std::optional<bool> ours = ValidSpellTarget(w.b, spell, mastery, hex, side, first, creatureSpell, c);
        if (!ours) {
            ++refused;
        } else {
            const bool image = ref::CallThis<uint8_t>(kValid, Vp(s.cm), spell, mastery, hex, side, int32_t(first),
                                                      creatureSpell) != 0;
            yes += image;
            removable += image && spell == 64;
            valid.Check(image == *ours, "validSpellTarget spell " + Str(spell) + " mastery " + Str(mastery) + " hex " +
                                            Str(hex) + ": " + Str(int(image)) + "/" + Str(int(*ours)));
        }
        if (it % 4 == 0) {
            const std::optional<bool> any = HasValidSpellTarget(w.b, spell, mastery, side, first, creatureSpell, c);
            if (!any) {
                ++refused;
            } else {
                const bool image = ref::CallThis<uint8_t>(kHasValid, Vp(s.cm), spell, mastery, side, int32_t(first),
                                                          creatureSpell) != 0;
                hasYes += image;
                has.Check(image == *any, "hasValidSpellTarget spell " + Str(spell) + " mastery " + Str(mastery) + ": " +
                                             Str(int(image)) + "/" + Str(int(*any)));
            }
            // Round 21: Chain Lightning (19) on the same field: the caster side's own stacks are skipped before
            // validSpellTarget (GOG 0x5a4111..0x5a4120). Its own stream: the cases above stay as they were.
            std::mt19937 rc(uint32_t(it) * 40503u + 21u);
            const int32_t m19 = int32_t(rc() % 4), side19 = int32_t(rc() % 2);
            const bool first19 = rc() % 2 != 0;
            const int32_t creature19 = int32_t(rc() % 2);
            const std::optional<bool> any19 = HasValidSpellTarget(w.b, 19, m19, side19, first19, creature19, c);
            if (!any19) {
                ++refused;
            } else {
                const bool image = ref::CallThis<uint8_t>(kHasValid, Vp(s.cm), 19, m19, side19, int32_t(first19),
                                                          creature19) != 0;
                hasYes += image;
                has.Check(image == *any19, "hasValidSpellTarget spell 19 mastery " + Str(m19) + ": " + Str(int(image)) +
                                               "/" + Str(int(*any19)));
            }
        }
    }
    std::printf("  validSpellTarget %d (valid %d, an obstacle to remove %d), hasValidSpellTarget %d (any %d); refused "
                "%d\n", valid.runs, yes, removable, has.runs, hasYes, refused);
    for (const Counter* k : {&valid, &has}) CHECK_EQ(k->bad, 0);
    CHECK(removable > 0);
}

// army::castSpell GOG 0x448260 (h3/combat/battle_loop CreatureCastSpell) of a pit lord, called directly on random
// hidden battles (cov23): a free cell holding a corpse of the pit lord's controlling side, the pit lord now and then
// hypnotized (combatManager::demonicResurrection GOG 0x5a7390 raises the demons for the controller, 1 - side:
// 0x5a743c), with one or more lords; the corpse's life above or below the lords' power. The world and the RNG compared.
TEST(Diff_CombatCreatureCast_PitLord) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    constexpr uint32_t kArmyCastSpell = 0x448260;  // GOG: thiscall army::castSpell(hex)
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(0x5a743c);
    h3::Random rng;
    Counter runs, rngs;
    int refused = 0, hypnotized = 0, raised = 0, hypnoRaised = 0, noCorpse = 0;
    for (int it = 0; it < test::Cases(1500); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t side = int32_t(r() % 2);
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        BattleStack& pit = b.At(cur);
        pit.type = 0x33;
        pit.info = s.stats[0x33];
        pit.info.spellCharges = int32_t(1 + r() % 3);
        pit.count = r() % 3 ? int32_t(1 + r() % 4) : int32_t(1 + r() % 60);
        const bool hypno = r() % 2 != 0;
        if (hypno) pit.spellDuration[60] = int32_t(1 + r() % 3);
        const int32_t ctrl = ControllingSide(pit);
        // A corpse of the controlling side on a free cell (not the field's edge columns).
        int32_t hex = int32_t(r() % kHexCount);
        if (b.stackCount[size_t(ctrl)] > 0 && r() % 8) {
            for (int tries = 0; tries < 50; ++tries) {
                const int32_t h = int32_t(r() % kHexCount);
                const int col = h % 17;
                if (col == 0 || col == 16 || f.cellSide[size_t(h)] >= 0) continue;
                const int32_t j = int32_t(r() % uint32_t(b.stackCount[size_t(ctrl)]));
                if (ctrl == cur.side && j == cur.index) continue;
                DeadList& dl = b.dead[size_t(h)];
                dl.count = 1;
                dl.side[0] = int8_t(ctrl);
                dl.index[0] = int8_t(j);
                dl.second[0] = -1;
                BattleStack& corpse = b.stacks[size_t(ctrl)][size_t(j)];
                for (int32_t q = 0; q < kHexCount; ++q)  // off the grid: a dead stack lying on the hex
                    if (f.cellSide[size_t(q)] == ctrl && f.cellIndex[size_t(q)] == j)
                        f.cellSide[size_t(q)] = f.cellIndex[size_t(q)] = f.cellSecondHex[size_t(q)] = -1;
                corpse.info.flags = (corpse.info.flags | kAlive | kStackGone) & ~uint32_t(kDoubleWide);
                corpse.position = h;
                corpse.count = 0;
                if (r() % 3 == 0) corpse.info.hitPoints = int32_t(1 + r() % 20);  // too little for one demon
                corpse.startCount = int32_t(1 + r() % 30);
                b.links[size_t(ctrl)][size_t(j)] = StackLinks{};
                hex = h;
                break;
            }
        } else {
            ++noCorpse;
        }
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        b.currentActiveSide = ctrl;
        WriteWorld(s, w);
        World ours = w;
        CombatContext c = s.Context(ours.b.field, int32_t(r() % 3));
        constexpr uint32_t kNow = 0x5a1e7000;  // the demons' animation time: the image's (GameTime) taken after
        c.now = kNow;
        LoopInputs in;
        in.heroes = {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        const uint32_t seed = r();
        Seed(rng, seed);
        const int before = ours.b.stackCount[size_t(ctrl)];
        const std::optional<bool> done = CreatureCastSpell(ours.b, cur, hex, in, c, rng);
        if (!done) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        ref::CallThis<void>(kArmyCastSpell, Vp(s.Stack(cur)), hex);
        for (int sd = 0; sd < 2; ++sd)
            for (int k = 0; k < kStacksPerSide; ++k) {
                BattleStack& st = ours.b.stacks[size_t(sd)][size_t(k)];
                if (st.lastAnimationTime == kNow) st.lastAnimationTime = U32At(s.Stack(sd, k) + 0xfc);
            }
        const std::string where = "it " + Str(it) + " side " + Str(side) + (hypno ? " hypnotized" : "") + " hex " + Str(hex);
        const std::string d = DiffWorld(s, ours, snapshot);
        runs.Check(d.empty(), where + ": " + d);
        rngs.Check(SameRng(rng), where + " rng");
        hypnotized += hypno;
        const bool added = ours.b.stackCount[size_t(ctrl)] != before || ours.b.dead[size_t(hex)].count == 0;
        raised += added;
        hypnoRaised += hypno && added;
    }
    std::printf("  pit lord casts %d (hypnotized %d, raised %d, by a hypnotized lord %d, without a corpse %d), refused "
                "%d\n", runs.runs, hypnotized, raised, hypnoRaised, noCorpse, refused);
    for (const Counter* k : {&runs, &rngs}) CHECK_EQ(k->bad, 0);
    CHECK(raised > 0);
}
