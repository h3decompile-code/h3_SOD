// The shared stand of the hidden-battle diff tests (see combat_stand.h).
// Case generators that outlive a call (function-level statics in the helpers below) are test::Stream / test::Tick:
// they restart in every test and every item (map, case) from seed = f(base, test name, item index) (tests/test.h),
// so a test's cases do not depend on the test order or on the suite runner's split, and a case reruns alone.
#include "difftest/combat_stand.h"

#include <cstdlib>

#include "difftest/leak_trace.h"
#include "difftest/rng_trace.h"

namespace combat_stand {

// Given back after the test unless the image frees it first (leak_trace.h).
uint8_t* ImageNew(size_t size) {
    uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(ca::kNew, unsigned(size ? size : 4)));
    std::memset(p, 0, size ? size : 4);
    leaktrace::Track(p);
    return p;
}

// The cell records of a stand-in searchArray (0x1e bytes each). A search may start from a stack off the field (an
// arrow tower's hex 0xfb..0xff, or -1): the original then writes that start cell, which the game's much larger array
// absorbs; here the buffer covers hexes -4..255 so such writes stay inside it.
uint8_t* SearchCells() { return ImageNew(260 * 0x1e + 64) + 4 * 0x1e; }
// Its moat bytes (hexes): setMoat clears the stack's own hexes, -1 or 0x100 for a stack off the field.
uint8_t* SearchMoat() { return ImageNew(256 + 32) + 16; }

void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(ca::kSrand, seed);
    rng.Seed(seed);
    if (TheSecondStream().seed) TheSecondStream().seed(seed);
}
SecondStream& TheSecondStream() {
    static SecondStream s;
    return s;
}
bool SameRng(h3::Random& rng) {
    const bool second = !TheSecondStream().same || TheSecondStream().same();
    return rngtrace::SameRng(ca::kRand, rng) && second;
}

std::vector<int32_t> ReadQueue(const uint8_t* e) {
    std::vector<int32_t> v;
    const int32_t* p = reinterpret_cast<const int32_t*>(Ptr(e + 0x42c));
    const int32_t* end = reinterpret_cast<const int32_t*>(Ptr(e + 0x428));
    const uint8_t* map = Ptr(e + 0x430);
    const int32_t* last = reinterpret_cast<const int32_t*>(Ptr(e + 0x43c));
    for (int guard = 0; p != last && guard < 100000; ++guard) {
        v.push_back(*p);
        if (++p == end) {
            map += 4;
            p = reinterpret_cast<const int32_t*>(Ptr(map));
            end = p + 1024;
        }
    }
    return v;
}

HeroState RandomHero(std::mt19937& r) {
    uint8_t raw[h3::game::kHeroStateSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    HeroState h;
    h3::game::HeroFromBytes(raw, h);
    h.biography.clear();
    h.id = int32_t(r() % h3::game::kHeroCount);
    h.owner = -1;
    h.flags = r() % 4 ? 0u : (r() % 2 ? 0x400000u : 0x800000u) | (r() & 0xffu);
    h.level = int16_t(r() % 6 == 0 ? int16_t(r()) : int16_t(r() % 40));
    for (int8_t& s : h.secSkill) s = int8_t(r() % 10 == 0 ? int8_t(r()) : int8_t(r() % 4));
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 5 == 0 ? int8_t(r()) : int8_t(r() % 30));
#ifdef H3_HD_STAND
    // The HD stand with H3_HD_SKILL_BIAS: also skills at the top (SoD_SP's FixPrimaryOverflow in the town bonuses of
    // initNonVisualVars); the GOG run's stream unchanged.
    static const bool bias = std::getenv("H3_HD_SKILL_BIAS") != nullptr;
    for (int k = 0; k < 4; ++k)
        if (bias && r() % 3 == 0) h.primarySkill[k] = int8_t(105 + r() % 23);
#endif
    h.luckBonus = int8_t(int(r() % 7) - 3);
    h.moraleBonus = int8_t(int(r() % 7) - 3);
    static const int32_t kUseful[] = {4, 5, 6, 45, 46, 47, 48, 49, 50, 51, 57, 58, 59, 60, 61, 62, 79, 80, 81, 82, 83,
                                      84, 85, 91, 92, 93, 100, 101, 102, 103, 104, 105, 106, 107, 108, 128, 134, 137};
    constexpr size_t kUsefulCount = sizeof kUseful / sizeof kUseful[0];
    for (int k = 0; k < h3::game::kArtifactSlotCount; ++k) {
        h3::game::HeroArtifact& a = h.bodyArtifacts[k];
        const uint32_t pick = r() % 6;
        a.id = pick < 2 ? -1 : pick < 4 ? kUseful[r() % kUsefulCount] : int32_t(r() % h3::game::kArtifactCount);
        a.extra = -1;
    }
    std::memset(h.blockedSlots, 0, sizeof h.blockedSlots);
    return h;
}

int32_t RealCreature(uint32_t v) {
    static const int32_t kUnused[] = {122, 124, 126, 128};
    int32_t t = int32_t(v % 141);  // 145 rows less the four unused
    for (int32_t u : kUnused)
        if (t >= u) ++t;
    return t;
}

void MakeHeroInRange(std::mt19937& rh, const AttackStand& s, HeroState& h) {
    h.id = int32_t(uint32_t(h.id) % h3::game::kHeroCount);
    if (size_t(h.id) < s.db.heroes.size()) h.heroClass = s.db.heroes[size_t(h.id)].heroClass;
    h.name[sizeof h.name - 1] = 0;  // a name ends within its 13 bytes
    h.level = int16_t(1 + rh() % 40);
    h.secSkillCount = 0;
    for (int k = 0; k < h3::game::kSecondarySkillCount; ++k) {
        h.secSkill[k] = 0;
        h.secSkillPosition[k] = 0;
    }
    for (int n = int(rh() % 9); n > 0; --n) {
        const int k = int(rh() % h3::game::kSecondarySkillCount);
        if (h.secSkill[k]) continue;
        h.secSkill[k] = int8_t(1 + rh() % 3);
        h.secSkillPosition[k] = int8_t(++h.secSkillCount);
    }
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t((k >= 2 ? 1 : 0) + rh() % 30);
    h.spellPoints = int16_t(rh() % 151);
    for (int k = 0; k < h3::game::kHeroSpellCount; ++k) {
        h.learnedSpells[k] = uint8_t(rh() % 3 == 0);
        h.availableSpells[k] = h.learnedSpells[k];
    }
    for (int k = h3::game::kHeroSpellCount; k < int(sizeof h.learnedSpells); ++k) h.learnedSpells[k] = h.availableSpells[k] = 0;
    for (h3::game::HeroArtifact& a : h.bodyArtifacts) {
        if (a.id >= int32_t(s.db.artifacts.size()) || a.id < -1 || (a.id >= 0 && s.db.artifacts[size_t(a.id)].disabled))
            a.id = -1;
        a.extra = -1;
    }
    h.luckBonus = int8_t(int(rh() % 7) - 3);
    h.moraleBonus = int8_t(int(rh() % 7) - 3);
    h.flags &= 0x40002u;  // the boat (bit 18) and the stables (bit 1)
    for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
        const bool filled = rh() % 3 != 0;
        h.armyTypes[k] = filled ? RealCreature(rh()) : -1;
        h.armyCounts[k] = filled ? int32_t(1 + rh() % 50) : 0;
    }
}

void PutHero(uint8_t* e, const HeroState& h) {
    std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
    h3::game::HeroToBytes(h, buf.data());
    std::memset(buf.data() + h3::game::kHeroBiographyOffset, 0, 16);
    std::memcpy(e, buf.data(), buf.size());
}

float RandomFloat(std::mt19937& r) {
    static const float kValues[] = {0.0f, 0.5f, 0.3f, 1.5f, 1.0f, 0.75f, 0.2f, 0.1f, 2.0f, 0.25f};
    if (r() % 6 == 0) return float(int32_t(r() % 4000) - 1000) / 997.0f;
    return kValues[r() % 10];
}

// The creatures the attack code treats specially, picked often.
extern const int32_t kSpecial[];
const int32_t kSpecial[] = {0x16, 0x17, 0x18, 0x19, 0x3b, 0x42, 0x43, 0x8d, 0x45, 0x4c, 0x4d, 0x6a, 0x6b, 0x51, 0x6d,
                            0x87, 0x3f, 0x67, 0x5d, 0x68, 0x69, 0x2f, 0x6e, 0x6f, 0x2d, 0x40, 0x41, 0x92, 0x1a, 0x1b,
                            0x52, 0x53, 0x84, 0x04, 0x05, 0x10, 0x11, 0x35, 0x0c, 0x0d, 0x70, 0x71, 0x7f, 0x1e, 0x1f,
                            0x93, 0x94, 0x91, 0x22, 0x88};
const size_t kSpecialCount = sizeof kSpecial / sizeof kSpecial[0];

BattleStack RandomStack(std::mt19937& r, const std::vector<CreatureStats>& stats, int side, int index) {
    uint8_t raw[kBattleStackSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    BattleStack s;
    StackFromBytes(raw, s);
    s.type = r() % 2 ? kSpecial[r() % kSpecialCount] : int32_t(r() % h3::game::kCreatureCount);
    s.info = stats[size_t(s.type)];
    if (r() % 6 == 0) s.info.flags ^= 1u << (r() % 32);
    s.info.flags &= ~(kStackGone | (1u << 22) | (1u << 28) | kClone);
    if (r() % 12 == 0) s.info.flags |= r() % 2 ? (1u << 22) : (1u << 28);
    if (r() % 20 == 0) s.info.flags |= kClone;
    if (s.info.hitPoints < 1) s.info.hitPoints = 1;
    if (r() % 5 == 0) s.info.hitPoints = int32_t(1 + r() % 300);
    s.info.attack = r() % 5 == 0 ? int32_t(r() % 90) : s.info.attack + int32_t(r() % 20);
    s.info.defence = r() % 5 == 0 ? int32_t(r() % 90) : s.info.defence + int32_t(r() % 20);
    if (r() % 6 == 0) s.info.level = int32_t(r() % 7);
    s.info.shots = int32_t(r() % 4 == 0 ? 0 : r() % 24);
    s.count = int32_t(r() % 8 == 0 ? 0 : 1 + r() % (r() % 3 ? 30 : 3000));
    s.startCount = s.count + int32_t(r() % 3 ? 0 : r() % 50);
    s.healthLost = s.info.hitPoints > 1 ? int32_t(r() % uint32_t(s.info.hitPoints)) : 0;
    s.side = side;
    s.sideIndex = index;
    s.orientation = r() % 6 ? 1 - side : int32_t(r() % 2);
    for (uint32_t& h : s.resources) h = 0;
    for (int k = 0; k < kSpellSlots; ++k) s.spellDuration[k] = r() % 9 == 0 ? int32_t(1 + r() % 3) : 0;
    if (r() % 3) s.spellDuration[kSpellHypnotize] = 0;
    if (r() % 2) s.spellDuration[kSpellBerserk] = 0;
    for (int k = 0; k < kSpellSlots; ++k) s.spellLevel[k] = int32_t(r() % 4);
    s.activeSpellCount = int32_t(r() % 6);
    s.spellQueue.clear();
    for (int k = 0; k < kSpellSlots; ++k)
        if (s.spellDuration[k] && r() % 4) s.spellQueue.push_back(k);
    s.isLucky = 0;
    s.slayerType = int32_t(r() % 4);
    s.blessDamage = int32_t(r() % 10);
    s.curseDamage = int32_t(r() % 10);
    s.weakness = int32_t(r() % 7);
    s.stoneSkin = int32_t(r() % 7);
    s.prayer = int32_t(r() % 5);
    s.bloodlust = int32_t(r() % 7);
    s.precision = int32_t(r() % 7);
    s.fortune = int32_t(r() % 4);
    s.misfortune = int32_t(r() % 4);
    s.mirth = int32_t(r() % 4);
    s.sorrow = int32_t(r() % 4);
    s.counterstrike = int32_t(r() % 3);
    s.antiMagic = int32_t(r() % 6);
    s.hasteEffect = int32_t(r() % 4);
    s.diseaseAttack = int32_t(r() % 3);
    s.diseaseDefense = int32_t(r() % 3);
    s.forgetfulnessLevel = int32_t(r() % 4);
    s.hexesTraveled = int32_t(r() % 3 == 0 ? r() % 20 : 0);
    s.frenzyMultiplier = RandomFloat(r);
    s.blindEffect = r() % 4 == 0 ? 0.0f : RandomFloat(r);
    s.fireShieldEffect = RandomFloat(r);
    s.hitPointsFactor = r() % 2 ? 1.0f : RandomFloat(r);
    s.baseHitPoints = s.info.hitPoints + int32_t(r() % 4 == 0 ? r() % 20 : 0);
    s.protectAir = RandomFloat(r);
    s.protectFire = RandomFloat(r);
    s.protectWater = RandomFloat(r);
    s.protectEarth = RandomFloat(r);
    s.shieldEffect = RandomFloat(r);
    s.airShieldEffect = RandomFloat(r);
    s.blinded = 0;
    s.paralyzed = 0;
    s.luck = int32_t(r() % 7) - 3;
    s.retaliations = int32_t(r() % 4);
    s.spellToApply = r() % 10 == 0 ? (r() % 2 ? kSpellAcid : kSpellCurseAbility) : -1;
    s.isDead = 0;
    s.hasLosses = uint8_t(r() % 2);
    s.applyFireShield = uint8_t(r() % 8 == 0);
    s.hitThisAttack = uint8_t(r() % 6 == 0);
    s.unk24 = -1;
    s.cloneId = -1;
    s.targetSide = -1;
    s.targetIndex = -1;
    return s;
}

int g_bias = 0;

namespace {
// The bias (combat_stand.h g_bias) over a drawn battle; its own stream, restarted with every bias value.
void BiasWorld(World& w) {
    static test::Stream rb(0xb1a5);
    static int last = 0;
    if (last != g_bias) rb.seed(0xb1a5u + uint32_t(g_bias)), last = g_bias;
    Battle& b = w.b;
    BattleField& f = b.field;
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (st.info.flags & kStackGone) continue;
            if (g_bias & kBiasHypnotized) {
                const uint32_t v = rb() % 8;
                if (v < 4) st.spellDuration[kSpellHypnotize] = int32_t(1 + rb() % 3);
                if (v == 4 || v == 0) st.spellDuration[kSpellBerserk] = int32_t(1 + rb() % 3);
            }
            if ((g_bias & kBiasEdges) && rb() % 3 == 0 && !(st.info.flags & kDoubleWide) && OnGrid(st.position) &&
                f.cellSide[size_t(st.position)] == side && f.cellIndex[size_t(st.position)] == i) {
                const int32_t row = st.position / kHexColumns;
                const int32_t p = row * kHexColumns + (rb() % 2 ? 0 : kHexColumns - 1);
                if (f.cellSide[size_t(p)] < 0) {
                    f.cellSide[size_t(st.position)] = -1;
                    f.cellIndex[size_t(st.position)] = -1;
                    f.cellSecondHex[size_t(st.position)] = -1;
                    st.position = p;
                    f.cellSide[size_t(p)] = int8_t(side);
                    f.cellIndex[size_t(p)] = int8_t(i);
                    f.cellSecondHex[size_t(p)] = 0;
                }
            }
            if ((g_bias & kBiasOnes) && rb() % 2) {
                st.count = 1;
                if (rb() % 2) st.startCount = 1;
                if (rb() % 2) st.healthLost = 0;
            }
            if ((g_bias & kBiasMachines) && rb() % 4 == 0) {
                static const int32_t kTypes[] = {0x91, 0x92, 0x93, 0x94, 0x3c, 0x3d, kArrowTower};
                const int32_t type = kTypes[rb() % 7];
                const bool onOwnCell = OnGrid(st.position) && f.cellSide[size_t(st.position)] == side &&
                                       f.cellIndex[size_t(st.position)] == i;
                if (type != kArrowTower) {
                    st.type = type;
                } else if (onOwnCell && !(st.info.flags & kDoubleWide)) {  // a tower stands off the grid
                    f.cellSide[size_t(st.position)] = -1;
                    f.cellIndex[size_t(st.position)] = -1;
                    f.cellSecondHex[size_t(st.position)] = -1;
                    static const int32_t kTowerPos[] = {0xfb, 0xfe, 0xff};
                    st.position = kTowerPos[rb() % 3];
                    st.type = type;
                }
            }
            if (g_bias & kBiasZeros) {
                const uint32_t v = rb() % 8;
                if (v == 0) st.info.speed = 0;
                if (v == 1) st.info.damageLow = st.info.damageHigh = 0;
                if (v == 2) st.info.shots = 0;
                if (v == 3) st.healthLost = 0, st.startCount = st.count;
                if (v == 4) st.info.damageLow = 0, st.info.damageHigh = int32_t(rb() % 2);
                if (v == 5) st.retaliations = 0;
            }
        }
    if (g_bias & kBiasMachines) {
        if (rb() % 2) b.removeDeadCreatures = 1;
        if (rb() % 2) f.siege = int32_t(1 + rb() % 3), f.hasTown = true;
    }
}
}  // namespace

// A random battle: stacks of both sides on free cells (columns 1..15), some off the grid or gone, links between
// them, dead lists, heroes (and an owner with towns), the combat manager flags.
void RandomWorld(std::mt19937& r, const AttackStand& s, World& w) {
    Battle& b = w.b;
    b = Battle{};
    SetupAdjacency(b);
    BattleField& f = b.field;
    f.hidden = true;
    for (int k = 0; k < 2; ++k) {
        w.heroes[k] = RandomHero(r);
        w.hasHero[k] = r() % 5 != 0;
        f.heroes[size_t(k)] = w.hasHero[k] ? &w.heroes[k] : nullptr;
    }
    f.landType = int32_t(r() % 10);
    f.siegeKind = int32_t(r() % 4);
    f.hasMoat = uint8_t(r() % 4 == 0 ? 1 : 0);
    // The magic ground: -1 (no map cell), 0, or one of the nine (magic plains 1 .. magic clouds 9; 7..9 take the
    // creature casters' school arms of spellIsExpertOnMagicTerrain).
    f.specialTerrain = int32_t(r() % 10 < 7 ? 0 : int32_t(r() % 11) - 1);
    f.hasTown = f.hasMoat != 0 || r() % 3 == 0;
    f.townType = uint8_t(r() % 9);
    f.siege = int32_t(r() % 4 == 0);
    for (uint8_t& o : f.obstacleBits) o = uint8_t(r() % 6 == 0 ? r() % 8 : 0);
    f.cellSide.fill(-1);
    f.cellIndex.fill(-1);
    f.cellSecondHex.fill(-1);
    for (int i = 0; i < kHexCount; ++i) {
        b.squareX[size_t(i)] = int16_t(int32_t(r() % 900) - 50);
        b.squareY[size_t(i)] = int16_t(int32_t(r() % 700) - 50);
        DeadList& d = b.dead[size_t(i)];
        d.count = r() % 10 == 0 ? int32_t(r() % 15) : 0;
        for (int k = 0; k < kDeadPerHex; ++k) {
            d.side[k] = int8_t(r());
            d.index[k] = int8_t(r());
            d.second[k] = int8_t(r());
        }
    }
    for (int side = 0; side < 2; ++side) {
        // At most 20 stacks: a redraw mark for stack 20 of side 1 lands on heroAnimation[0], and the stand's
        // RefreshCreatures (UI) then draws a hero without a loaded DEF.
        const int32_t n = int32_t(r() % 8 == 0 ? 1 + r() % 20 : 1 + r() % 8);
        b.stackCount[size_t(side)] = n;
        for (int32_t i = 0; i < kStacksPerSide; ++i) {
            BattleStack st = RandomStack(r, s.stats, side, i);
            b.stacks[size_t(side)][size_t(i)] = st;
        }
        for (int32_t i = 0; i < n; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (r() % 12 == 0) {  // gone
                st.info.flags |= kStackGone;
                st.position = int32_t(r() % kHexCount);
                continue;
            }
            if (r() % 25 == 0) {  // off the grid (a tower position)
                static const int32_t kTowerPos[] = {0xfb, 0xfe, 0xff, -1};
                st.position = kTowerPos[r() % 4];
                continue;
            }
            // A free cell (and its second half).
            for (int tries = 0; tries < 50; ++tries) {
                const int32_t p = int32_t(r() % kHexCount);
                const int32_t col = p % kHexColumns;
                if (col == 0 || col == 16 || f.cellSide[size_t(p)] >= 0) continue;
                const bool wide = (st.info.flags & kDoubleWide) != 0;
                const int32_t second = p + (st.orientation != 0 ? 1 : -1);
                if (wide && (!OnGrid(second) || second % kHexColumns == 0 || second % kHexColumns == 16 ||
                             f.cellSide[size_t(second)] >= 0))
                    continue;
                st.position = p;
                f.cellSide[size_t(p)] = int8_t(side);
                f.cellIndex[size_t(p)] = int8_t(i);
                f.cellSecondHex[size_t(p)] = 0;
                if (wide) {
                    f.cellSide[size_t(second)] = int8_t(side);
                    f.cellIndex[size_t(second)] = int8_t(i);
                    f.cellSecondHex[size_t(second)] = st.orientation != 0 ? 1 : 0;
                    f.cellSecondHex[size_t(p)] = st.orientation == 0 ? 1 : 0;
                }
                break;
            }
        }
    }
    // Links between existing stacks.
    auto any = [&]() {
        const int side = int(r() % 2);
        return StackRef{int8_t(side), int8_t(r() % uint32_t(b.stackCount[size_t(side)]))};
    };
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            StackLinks& l = b.links[size_t(side)][size_t(i)];
            if (r() % 4) continue;
            for (int k = int(r() % 3); k > 0; --k) l.binds.push_back(any());
            for (int k = int(r() % 3); k > 0; --k) l.boundBy.push_back(any());
            for (int k = int(r() % 3); k > 0; --k) l.auraTargets.push_back(any());
            for (int k = int(r() % 3); k > 0; --k) l.auraSources.push_back(any());
        }
    // Clones: a stack and its clone on the same side.
    if (r() % 3 == 0) {
        const int side = int(r() % 2);
        const int32_t n = b.stackCount[size_t(side)];
        if (n >= 2) {
            const int32_t o = int32_t(r() % uint32_t(n)), cl = int32_t(r() % uint32_t(n));
            if (o != cl) {
                b.stacks[size_t(side)][size_t(o)].cloneId = cl;
                b.stacks[size_t(side)][size_t(cl)].unk24 = o;
            }
        }
    }
    b.currentMonSide = int32_t(r() % 2);
    b.currentMonIndex = int32_t(r() % uint32_t(b.stackCount[size_t(b.currentMonSide)]));
    b.currentActiveSide = int32_t(r() % 2);
    if (r() % 3 == 0) b.activeStack = any();
    b.blueHighlight = uint8_t(r() % 4 == 0);
    b.creatureAtMousePos = -1;
    if (b.blueHighlight) {
        for (int tries = 0; tries < 50; ++tries) {
            const int32_t p = int32_t(r() % kHexCount);
            if (f.cellSide[size_t(p)] >= 0) {
                b.creatureAtMousePos = p;
                break;
            }
        }
        if (b.creatureAtMousePos < 0) b.blueHighlight = 0;
    }
    for (uint8_t& v : b.massSpellTarget) v = uint8_t(r() % 5 == 0);
    for (uint8_t& v : b.redraw) v = uint8_t(r() % 5 == 0);
    for (uint8_t& v : b.vanish) v = uint8_t(r() % 9 == 0);
    for (uint8_t& v : b.heroReaction) v = uint8_t(r() % 5 == 0);
    b.removeDeadCreatures = uint8_t(r() % 5 == 0);
    for (TowerState& t : b.towers) {
        t = TowerState{};
        t.orientation = int32_t(r() % 2);
        t.defGroup = int32_t(r() % 5);
    }
    w.town.assign(0x168, 0);
    w.town[4] = f.townType;
    for (int k = 0x150; k < 0x160; ++k) w.town[size_t(k)] = uint8_t(r() % 3 == 0 ? r() : 0);
    f.townBuilt = (uint64_t(r()) << 32 | r()) & (r() % 2 ? ~0ull : 0xffffull);
    f.townLegal = uint64_t(r()) << 32 | r();
    for (int k = 0; k < 2; ++k) w.heroes[k].x = w.heroes[k].y = w.heroes[k].z = -1;  // off the map
    if (g_bias) BiasWorld(w);
}

bool MakeWorldInRange(std::mt19937& ri, const AttackStand& s, World& w) {
    Battle& b = w.b;
    BattleField& f = b.field;
    for (int k = 0; k < 2; ++k) MakeHeroInRange(ri, s, w.heroes[k]);
    if (f.siege) f.hasTown = true;
    if (!f.hasTown) f.hasMoat = 0;
    for (uint8_t& o : f.obstacleBits) o &= 0x02;
    for (DeadList& d : b.dead) d.count = 0;
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < kStacksPerSide; ++i) {
            b.links[size_t(side)][size_t(i)] = StackLinks{};
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            st.cloneId = -1;
            st.unk24 = -1;
            if (i >= b.stackCount[size_t(side)]) continue;
            const bool gone = (st.info.flags & kStackGone) != 0;
            const bool wide = (st.info.flags & kDoubleWide) != 0;
            // A real creature of the same width (the grid cells RandomWorld gave it stay right).
            int32_t t = st.type;
            for (int tries = 0; tries < 400; ++tries) {
                const bool real = t >= 0 && t < 145 && t != 122 && t != 124 && t != 126 && t != 128;
                if (real && ((s.stats[size_t(t)].flags & kDoubleWide) != 0) == wide) break;
                t = RealCreature(ri());
            }
            st.type = t;
            const uint32_t keep = st.info.flags & kStackGone;
            st.info = s.stats[size_t(t)];
            st.info.flags = (st.info.flags & ~kStackGone) | keep;
            st.info.attack += int32_t(ri() % 21);
            st.info.defence += int32_t(ri() % 21);
            st.info.shots = s.stats[size_t(t)].shots ? int32_t(ri() % uint32_t(s.stats[size_t(t)].shots + 1)) : 0;
            st.baseHitPoints = st.info.hitPoints;
            st.hitPointsFactor = 1.0f;
            if (st.count < 1) st.count = int32_t(1 + ri() % 30);
            if (st.startCount < st.count) st.startCount = st.count;
            st.healthLost = st.info.hitPoints > 1 ? int32_t(ri() % uint32_t(st.info.hitPoints)) : 0;
            st.spellQueue.clear();
            for (int k = 0; k < kSpellSlots; ++k)
                if (st.spellDuration[k] > 0) st.spellQueue.push_back(k);
                else st.spellDuration[k] = 0;
            st.activeSpellCount = int32_t(st.spellQueue.size());
            st.side = side;
            st.sideIndex = i;
            (void)gone;
        }
    // The current stack: a living one on the grid (of the current side when it has one).
    std::vector<StackRef> alive;
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (!(st.info.flags & kStackGone) && OnGrid(st.position) && f.cellSide[size_t(st.position)] == side &&
                f.cellIndex[size_t(st.position)] == i)
                alive.push_back({int8_t(side), int8_t(i)});
        }
    if (alive.empty()) return false;
    const StackRef cur = alive[ri() % alive.size()];
    b.currentMonSide = cur.side;
    b.currentMonIndex = cur.index;
    return true;
}

void WriteLinks(uint8_t* v, const std::vector<StackRef>& refs, AttackStand& s) {
    std::memset(v, 0, 16);
    if (refs.empty()) return;
    uint8_t* data = ImageNew(refs.size() * 4);
    for (size_t k = 0; k < refs.size(); ++k) Put32(data + 4 * k, uint32_t(uintptr_t(s.Stack(refs[k]))));
    Put32(v + 4, uint32_t(uintptr_t(data)));
    Put32(v + 8, uint32_t(uintptr_t(data + 4 * refs.size())));
    Put32(v + 12, uint32_t(uintptr_t(data + 4 * refs.size())));
}

std::vector<StackRef> ReadLinks(const uint8_t* v, const AttackStand& s) {
    std::vector<StackRef> out;
    const uint32_t first = U32At(v + 4), last = U32At(v + 8);
    if (!first) return out;
    for (uint32_t p = first; p != last && out.size() < 1000; p += 4) out.push_back(s.RefOf(*At<uint32_t>(p)));
    return out;
}

// The model's non-container fields of the combat manager into a buffer (the image's layout).
void SerializeBattle(const Battle& b, uint8_t* cm, uint32_t cmAddress) {
    const BattleField& f = b.field;
    for (int i = 0; i < kHexCount; ++i) {
        uint8_t* sq = cm + ca::kCmSquares + size_t(i) * ca::kSquareSize;
        Put16(sq + 0, uint16_t(b.squareX[size_t(i)]));
        Put16(sq + 2, uint16_t(b.squareY[size_t(i)]));
        sq[0x10] = f.obstacleBits[size_t(i)];
        Put32(sq + 0x14, uint32_t(b.obstacleIndex[size_t(i)]));
        sq[0x4a] = b.availableLeft[size_t(i)];
        sq[0x4b] = b.availableRight[size_t(i)];
        sq[0x18] = uint8_t(f.cellSide[size_t(i)]);
        sq[0x19] = uint8_t(f.cellIndex[size_t(i)]);
        sq[0x1a] = uint8_t(f.cellSecondHex[size_t(i)]);
        const DeadList& d = b.dead[size_t(i)];
        Put32(sq + 0x1c, uint32_t(d.count));
        std::memcpy(sq + 0x20, d.side, kDeadPerHex);
        std::memcpy(sq + 0x2e, d.index, kDeadPerHex);
        std::memcpy(sq + 0x3c, d.second, kDeadPerHex);
    }
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i)
        {
            uint8_t* dst = cm + kStacksOffset + (size_t(side) * kStacksPerSide + size_t(i)) * kBattleStackSize;
            const BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            StackToBytes(st, dst);
            // +0x538: the model's target index + 1 is the image's army*.
            if (st.aiTarget) Put32(dst + 0x538, cmAddress + kStacksOffset + (st.aiTarget - 1) * kBattleStackSize);
        }
    Put32(cm + ca::kCmLand, uint32_t(f.landType));
    Put32(cm + ca::kCmSiegeKind, uint32_t(f.siegeKind));
    Put32(cm + ca::kCmMoat, f.hasMoat);
    cm[ca::kCmMoat + 1] = b.moatSecond;
    std::memcpy(cm + 0x14031, b.traversed.data(), b.traversed.size());
    std::memcpy(cm + 0x13f60, b.wallLevel.data(), sizeof b.wallLevel);
    std::memcpy(cm + 0x13fa8, b.wallFrame.data(), sizeof b.wallFrame);
    cm[0x53c4] = b.antiMagicGarrison;
    std::memcpy(cm + 0x53d4, b.spellPower.data(), 8);
    std::memcpy(cm + 0x53e4, b.heroFrameType.data(), 8);
    std::memcpy(cm + 0x53ec, b.heroFrameIndex.data(), 8);
    std::memcpy(cm + 0x54b4, b.spellsCast.data(), 8);
    Put32(cm + ca::kCmSpecial, uint32_t(f.specialTerrain));
    Put32(cm + ca::kCmSiege, uint32_t(f.siege));
    std::memcpy(cm + ca::kCmMass, b.massSpellTarget.data(), b.massSpellTarget.size());
    std::memcpy(cm + ca::kCmReaction, b.heroReaction.data(), b.heroReaction.size());
    Put32(cm + ca::kCmCount, uint32_t(b.stackCount[0]));
    Put32(cm + ca::kCmCount + 4, uint32_t(b.stackCount[1]));
    Put32(cm + ca::kCmCurrentMon, uint32_t(b.currentMonSide));
    Put32(cm + ca::kCmCurrentMon + 4, uint32_t(b.currentMonIndex));
    Put32(cm + ca::kCmActiveSide, uint32_t(b.currentActiveSide));
    Put32(cm + ca::kCmActiveStack,
          b.activeStack.Null() ? 0u
                               : cmAddress + kStacksOffset +
                                     uint32_t(b.activeStack.side * kStacksPerSide + b.activeStack.index) * kBattleStackSize);
    cm[ca::kCmBlue] = b.blueHighlight;
    Put32(cm + ca::kCmMouse, uint32_t(b.creatureAtMousePos));
    std::memcpy(cm + ca::kCmVanish, b.vanish.data(), b.vanish.size());
    cm[ca::kCmRemoveDead] = b.removeDeadCreatures;
    std::memcpy(cm + 0x54a4, b.notAi.data(), 2);
    std::memcpy(cm + 0x132b0, b.f132b0.data(), 2);
    std::memcpy(cm + 0x132a8, b.summonedElemental.data(), 8);
    std::memcpy(cm + 0x132b2, b.f132b2.data(), 2);
    std::memcpy(cm + 0x1329c, b.onNativeTerrain.data(), 2);
    Put32(cm + 0x3c, uint32_t(b.nextAction));
    Put32(cm + 0x40, uint32_t(b.nextActionExtra));
    Put32(cm + 0x44, uint32_t(b.nextActionGridIndex));
    Put32(cm + 0x48, uint32_t(b.nextActionGridIndex2));
    std::memcpy(cm + 0x54b0, b.artifactCast.data(), 2);
    std::memcpy(cm + 0x132a0, b.turnSinceLastEnchanter.data(), 8);
    Put32(cm + 0x132b4, uint32_t(b.thisNetHasControl));
    Put32(cm + 0x132d4, uint32_t(b.lastCellIndex));
    Put32(cm + 0x132dc, uint32_t(b.lastCommand));
    Put32(cm + 0x132d8, uint32_t(b.lastMoveToIndex));
    Put32(cm + 0x132e0, uint32_t(b.combatCommand));
    std::memcpy(cm + 0x133cc, b.combatDirections.data(), sizeof b.combatDirections);
    Put32(cm + 0x1342c, uint32_t(b.lastAttackCursor));
    cm[0x13d68] = b.tacticsPhase;
    Put32(cm + 0x13d70, uint32_t(b.placementDepth));
    cm[0x13de4] = b.waitPhase;
    Put32(cm + 0x13d6c, uint32_t(b.turnNumber));
    cm[0x14030] = b.anyActionTaken;
    cm[0x132e4] = b.castleAttackDone;
    std::memcpy(cm + 0x53e0, b.reactionPlayed.data(), 4);
    std::memcpy(cm + 0x53fc, b.heroFidgetTime.data(), 8);
    std::memcpy(cm + 0x54a6, b.localHuman.data(), 2);
    std::memcpy(cm + 0x54b2, b.angelicAlliance.data(), 2);
    std::memcpy(cm + 0x54a8, b.playerIds.data(), 8);
    Put32(cm + 0x13de8, uint32_t(b.originalAttack));
    Put32(cm + 0x13dec, uint32_t(b.originalDefense));
    Put32(cm + 0x13df0, uint32_t(b.originalPower));
    Put32(cm + 0x13df4, uint32_t(b.originalMana));
    Put32(cm + 0x13d4c, uint32_t(b.raisedCount));
    Put32(cm + 0x13d50, uint32_t(b.raisedType));
    Put32(cm + 0x132f8, uint32_t(b.battleOver));
    Put32(cm + 0x13d48, uint32_t(b.winner));
    std::memcpy(cm + ca::kCmAdjacency, b.adjacency.data(), b.adjacency.size() * 2);
    std::memcpy(cm + ca::kCmRedraw, b.redraw.data(), b.redraw.size());
    std::memcpy(cm + 0x107, b.gridShade.data(), b.gridShade.size());
    for (int k = 0; k < 3; ++k) {
        uint8_t* t = cm + ca::kCmTowers + size_t(k) * 0x24;
        Put32(t + 0x14, uint32_t(b.towers[size_t(k)].orientation));
        Put32(t + 0x18, uint32_t(b.towers[size_t(k)].defGroup));
        Put32(t + 0x1c, uint32_t(b.towers[size_t(k)].frame));
        Put32(t + 0x20, uint32_t(b.towers[size_t(k)].armySlot));
    }
}

// The image's containers of the previous battle are freed (the deque blocks of the nodes begin..end and the map, the
// vectors' arrays): thousands of battles would exhaust the image's heap otherwise.
void ReleaseContainers(AttackStand& s) {
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i) {
            uint8_t* e = s.Stack(side, i);
            if (U32At(e + 0x44c) != 0) {  // deque size
                for (uint32_t node = U32At(e + 0x430); node && node <= U32At(e + 0x440); node += 4)
                    ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(*At<uint32_t>(node))));
                ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(U32At(e + 0x444))));
            }
            for (uint32_t v : {kBindsOffset, kBoundByOffset, kAuraTargetsOffset, kAuraSourcesOffset})
                if (U32At(e + v + 4)) ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(U32At(e + v + 4))));
        }
}

void WriteWorld(AttackStand& s, World& w) {
    uint8_t* cm = s.cm;
    ReleaseContainers(s);
    std::memset(cm, 0, kCombatManagerSize);
    SerializeBattle(w.b, cm, uint32_t(uintptr_t(cm)));
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i) {
            uint8_t* e = s.Stack(side, i);
            std::memset(e + kSpellQueueOffset, 0, kSpellQueueSize);
            for (int32_t id : w.b.stacks[size_t(side)][size_t(i)].spellQueue)
                ref::CallThis<void>(ca::kDequePush, Vp(e + kSpellQueueOffset), &id);
            const StackLinks& l = w.b.links[size_t(side)][size_t(i)];
            WriteLinks(e + kBindsOffset, l.binds, s);
            WriteLinks(e + kBoundByOffset, l.boundBy, s);
            WriteLinks(e + kAuraTargetsOffset, l.auraTargets, s);
            WriteLinks(e + kAuraSourcesOffset, l.auraSources, s);
        }
    for (int k = 0; k < 2; ++k) {
        PutHero(s.heroes[k], w.heroes[k]);
        Put32(cm + ca::kCmHeroes + 4 * k, w.hasHero[k] ? uint32_t(uintptr_t(s.heroes[k])) : 0);
    }
    w.town[4] = w.b.field.townType;
    std::memcpy(w.town.data() + 0x150, &w.b.field.townBuilt, 8);
    std::memcpy(w.town.data() + 0x160, &w.b.field.townLegal, 8);
    Put32(cm + ca::kCmTown, w.b.field.hasTown ? uint32_t(uintptr_t(w.town.data())) : 0);
    // With networkBattles every fourth battle is a network one (g_remoteOn) where it stays hidden: isQuickCombat's network arm (both
    // sides' +0x54a4 set: the players' quick-combat words, +0xe4, are read) or the option (the stand's 1). The two
    // players' words are set to 1 for the battle and put back at the next one. The count does not draw from the
    // tests' random sequences.
    static test::Tick<uint32_t> battles{"battles"};
    for (int k = 0; k < 2; ++k)
        if (s.quickWordPlayer[k] >= 0) {
            Put32(s.Game() + ca::kPlayers + size_t(s.quickWordPlayer[k]) * ca::kPlayerSize + 0xe4, s.quickWordSaved[k]);
            s.quickWordPlayer[k] = -1;
        }
    const bool players = w.b.playerIds[0] >= 0 && w.b.playerIds[0] < 8 && w.b.playerIds[1] >= 0 && w.b.playerIds[1] < 8;
    w.network = s.networkBattles && ++battles % 4 == 0 && players;
    *At<uint32_t>(ca::kNetwork) = w.network ? 1u : 0u;
    if (w.network)
        for (int k = 0; k < 2; ++k) {
            uint8_t* word = s.Game() + ca::kPlayers + size_t(w.b.playerIds[size_t(k)]) * ca::kPlayerSize + 0xe4;
            if (k == 0 || w.b.playerIds[1] != w.b.playerIds[0]) {
                s.quickWordPlayer[k] = w.b.playerIds[size_t(k)];
                s.quickWordSaved[k] = U32At(word);
            }
            Put32(word, 1);
        }
}

// The whole combat manager against the model (the containers by content, the update rectangle excluded), and the
// heroes.
std::string DiffWorld(AttackStand& s, const World& w, const std::vector<uint8_t>& before,
                      const std::function<void(uint8_t*)>& extra, const std::function<bool(uint32_t)>& skipAlso) {
    std::vector<uint8_t> expect = before;
    SerializeBattle(w.b, expect.data(), uint32_t(uintptr_t(s.cm)));
    if (extra) extra(expect.data());
    std::string out;
    auto skip = [&](uint32_t off) {
        if (skipAlso && skipAlso(off)) return true;
        if (off >= ca::kCmUpdateRect && off < ca::kCmUpdateRect + 16) return true;
        if (off >= 0x545c && off < 0x547c) return true;  // the Eagle Eye sets (compared by content)
        if (off >= 0x13d5c && off < 0x13d68) return true;  // the obstacle vector (compared by content where it matters)
        if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
            const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
            if (in >= kSpellQueueOffset && in < kSpellQueueOffset + kSpellQueueSize) return true;
            if (in >= kStackVectorsOffset && in < kStackVectorsOffset + kStackVectorsSize) return true;
        }
        return false;
    };
    int shown = 0;
    for (uint32_t off = 0; off < kCombatManagerSize; ++off) {
        if (skip(off) || expect[off] == s.cm[off]) continue;
        if (shown++ < 6) {
            char tmp[96];
            if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
                const uint32_t flat = (off - kStacksOffset) / kBattleStackSize, in = (off - kStacksOffset) % kBattleStackSize;
                const char* name = "?";
                for (const StackField& fl : StackFields())
                    if (in >= fl.offset && in < fl.offset + fl.size) name = fl.name;
                std::snprintf(tmp, sizeof tmp, "stack[%u][%u].%s(+%x) %02x/%02x ", flat / 21, flat % 21, name, in,
                              s.cm[off], expect[off]);
            } else {
                std::snprintf(tmp, sizeof tmp, "cm+%x %02x/%02x ", off, s.cm[off], expect[off]);
            }
            out += tmp;
        }
    }
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i) {
            const uint8_t* e = s.Stack(side, i);
            const StackRef r{int8_t(side), int8_t(i)};
            if (ReadQueue(e) != w.b.At(r).spellQueue) out += "queue[" + Str(side) + "][" + Str(i) + "] ";
            const StackLinks& l = w.b.links[size_t(side)][size_t(i)];
            auto same = [](const std::vector<StackRef>& a, const std::vector<StackRef>& c) {
                if (a.size() != c.size()) return false;
                for (size_t k = 0; k < a.size(); ++k)
                    if (a[k] != c[k]) return false;
                return true;
            };
            if (!same(ReadLinks(e + kBindsOffset, s), l.binds) || !same(ReadLinks(e + kBoundByOffset, s), l.boundBy) ||
                !same(ReadLinks(e + kAuraTargetsOffset, s), l.auraTargets) ||
                !same(ReadLinks(e + kAuraSourcesOffset, s), l.auraSources))
                out += "links[" + Str(side) + "][" + Str(i) + "] ";
        }
    for (int k = 0; k < 2; ++k) {
        std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
        h3::game::HeroToBytes(w.heroes[k], buf.data());
        std::memset(buf.data() + h3::game::kHeroBiographyOffset, 0, 16);
        if (std::memcmp(buf.data(), s.heroes[k], buf.size()) != 0) out += "hero" + Str(k) + " ";
    }
    return out;
}

std::vector<uint8_t> Snapshot(const AttackStand& s) { return std::vector<uint8_t>(s.cm, s.cm + kCombatManagerSize); }

// A stack on the grid of the given side (or any), else null.
StackRef PickStack(std::mt19937& r, const Battle& b, int side) {
    for (int tries = 0; tries < 40; ++tries) {
        const int sd = side < 0 ? int(r() % 2) : side;
        const int32_t n = b.stackCount[size_t(sd)];
        const int32_t i = int32_t(r() % uint32_t(n));
        const BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
        if (OnGrid(st.position) && !(st.info.flags & kStackGone) && b.field.cellSide[size_t(st.position)] == sd)
            return StackRef{int8_t(sd), int8_t(i)};
    }
    return StackRef{};
}

// A direction from the stack to an adjacent stack (an enemy when possible), -1 if none.
int32_t PickDirection(std::mt19937& r, const Battle& b, StackRef self, bool enemyOnly) {
    const BattleStack& s = b.At(self);
    const int32_t n = (s.info.flags & kDoubleWide) ? 8 : 6;
    std::vector<int32_t> found;
    for (int32_t d = 0; d < n; ++d) {
        const std::optional<int32_t> h = AdjacentHex(s, b, s.position, d);
        if (!h || !OnGrid(*h)) continue;
        const StackRef t = CellStack(b, *h);
        if (t.Null() || t.Bad() || t == self) continue;
        if (enemyOnly && b.At(t).side == s.side) continue;
        found.push_back(d);
    }
    if (found.empty()) return -1;
    return found[r() % found.size()];
}

// Move an enemy stack next to `self` (so that attacks find targets): picks a free neighbour cell for a single-hex
// enemy.
void BringEnemy(std::mt19937& r, World& w, StackRef self) {
    Battle& b = w.b;
    const BattleStack& s = b.At(self);
    const int enemy = 1 - s.side;
    for (int tries = 0; tries < 20; ++tries) {
        const int32_t d = int32_t(r() % 6);
        const std::optional<int32_t> h = AdjacentHex(s, b, s.position, d);
        if (!h || !OnGrid(*h) || b.field.cellSide[size_t(*h)] >= 0) continue;
        if (*h % kHexColumns == 0 || *h % kHexColumns == 16) continue;
        const int32_t i = int32_t(r() % uint32_t(b.stackCount[size_t(enemy)]));
        BattleStack& t = b.stacks[size_t(enemy)][size_t(i)];
        if ((t.info.flags & kDoubleWide) || (t.info.flags & kStackGone)) continue;
        if (OnGrid(t.position) && b.field.cellSide[size_t(t.position)] == enemy &&
            b.field.cellIndex[size_t(t.position)] == i) {
            b.field.cellSide[size_t(t.position)] = -1;
            b.field.cellIndex[size_t(t.position)] = -1;
            b.field.cellSecondHex[size_t(t.position)] = -1;
        }
        t.position = *h;
        b.field.cellSide[size_t(*h)] = int8_t(enemy);
        b.field.cellIndex[size_t(*h)] = int8_t(i);
        b.field.cellSecondHex[size_t(*h)] = 0;
        return;
    }
}

OutsideSetup::OutsideSetup(AttackStand& s, h3::game::HeroLevelWorld& lev)
    : flag(At<uint8_t>(ref::Addr{0x698450, 0x697470})), saved(*flag) {
    *flag = 0;
    Read(s, lev);
}

void OutsideSetup::Read(AttackStand& s, h3::game::HeroLevelWorld& lev) {
    lev.inSetup = 0;
    const uint8_t* ai = At<uint8_t>(ref::Addr{0x692a30, 0x691a50});  // g_aiPlayers (0x98 each): +0 the value of gold
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = s.Game() + ca::kPlayers + size_t(p) * ca::kPlayerSize;
        lev.localHuman[size_t(p)] = uint8_t(e[0xe2] && e[0xe1]);
        std::memcpy(&lev.goldValue[size_t(p)], ai + 0x98 * p, 8);
    }
    static const BattleField noField;
    const CombatContext c = s.Context(noField, 2);
    lev.schoolValue = [c](const HeroState& h, int skill) { return SchoolValue(h, skill, -1, c); };
}

}  // namespace combat_stand
