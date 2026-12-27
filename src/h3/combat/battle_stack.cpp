#include "h3/combat/battle_stack.h"
#include "h3/core/refusal.h"

#include <cmath>
#include <cstring>

#include "h3/game/hero_level.h"

namespace h3::combat {

namespace {

template <class S, class V>
void VisitStats(S& s, V&& v) {
    v("town", 0x00, s.town);
    v("level", 0x04, s.level);
    v("soundName", 0x08, s.soundName);
    v("defName", 0x0c, s.defName);
    v("flags", 0x10, s.flags);
    v("nameSingular", 0x14, s.nameSingular);
    v("namePlural", 0x18, s.namePlural);
    v("description", 0x1c, s.description);
    v("cost", 0x20, s.cost);
    v("fightValue", 0x3c, s.fightValue);
    v("aiValue", 0x40, s.aiValue);
    v("grow", 0x44, s.grow);
    v("hordeGrow", 0x48, s.hordeGrow);
    v("hitPoints", 0x4c, s.hitPoints);
    v("speed", 0x50, s.speed);
    v("attack", 0x54, s.attack);
    v("defence", 0x58, s.defence);
    v("damageLow", 0x5c, s.damageLow);
    v("damageHigh", 0x60, s.damageHigh);
    v("shots", 0x64, s.shots);
    v("spellCharges", 0x68, s.spellCharges);
    v("advMapLow", 0x6c, s.advMapLow);
    v("advMapHigh", 0x70, s.advMapHigh);
}

// Every field of the 0x548-byte record but the containers, in offset order (the creature copy field by field).
template <class S, class V>
void VisitFields(S& s, V&& v) {
    v("attackedAlready", 0x00, s.attackedAlready);
    v("unk01", 0x01, s.unk01);
    v("unk04", 0x04, s.unk04);
    v("state", 0x08, s.state);
    v("unk0c", 0x0c, s.unk0c);
    v("unk0d", 0x0d, s.unk0d);
    v("targetSide", 0x10, s.targetSide);
    v("targetIndex", 0x14, s.targetIndex);
    v("unk18", 0x18, s.unk18);
    v("destination", 0x1c, s.destination);
    v("fireShieldAnimation", 0x20, s.fireShieldAnimation);
    v("movementRelated", 0x21, s.movementRelated);
    v("unk22", 0x22, s.unk22);
    v("unk24", 0x24, s.unk24);
    v("cloneId", 0x28, s.cloneId);
    v("cloneDuration", 0x2c, s.cloneDuration);
    v("skipCountDraw", 0x30, s.skipCountDraw);
    v("unk31", 0x31, s.unk31);
    v("unk32", 0x32, s.unk32);
    v("type", 0x34, s.type);
    v("position", 0x38, s.position);
    v("animation", 0x3c, s.animation);
    v("animationFrame", 0x40, s.animationFrame);
    v("orientation", 0x44, s.orientation);
    v("unk48", 0x48, s.unk48);
    v("count", 0x4c, s.count);
    v("previousCount", 0x50, s.previousCount);
    v("foreverDead", 0x54, s.foreverDead);
    v("healthLost", 0x58, s.healthLost);
    v("slotIndex", 0x5c, s.slotIndex);
    v("startCount", 0x60, s.startCount);
    v("startSpeed", 0x64, s.startSpeed);
    v("unk68", 0x68, s.unk68);
    v("baseHitPoints", 0x6c, s.baseHitPoints);
    v("isLucky", 0x70, s.isLucky);
    VisitStats(s.info, [&](const char* name, uint32_t offset, auto& f) { v(name, 0x74 + offset, f); });
    v("applyFireShield", 0xe8, s.applyFireShield);
    v("hasLosses", 0xe9, s.hasLosses);
    v("isDead", 0xea, s.isDead);
    v("unkEb", 0xeb, s.unkEb);
    v("spellToApply", 0xec, s.spellToApply);
    v("hitThisAttack", 0xf0, s.hitThisAttack);
    v("unkF1", 0xf1, s.unkF1);
    v("side", 0xf4, s.side);
    v("sideIndex", 0xf8, s.sideIndex);
    v("lastAnimationTime", 0xfc, s.lastAnimationTime);
    v("yOffset", 0x100, s.yOffset);
    v("xOffset", 0x104, s.xOffset);
    v("unk108", 0x108, s.unk108);
    v("unk10c", 0x10c, s.unk10c);
    v("creatureAnimation", 0x110, s.creatureAnimation);
    v("resources", 0x164, s.resources);
    v("expectedMoveOrder", 0x190, s.expectedMoveOrder);
    v("activeSpellCount", 0x194, s.activeSpellCount);
    v("spellDuration", 0x198, s.spellDuration);
    v("spellLevel", 0x2dc, s.spellLevel);
    v("unk450", 0x450, s.unk450);
    v("retaliations", 0x454, s.retaliations);
    v("blessDamage", 0x458, s.blessDamage);
    v("curseDamage", 0x45c, s.curseDamage);
    v("antiMagic", 0x460, s.antiMagic);
    v("bloodlust", 0x464, s.bloodlust);
    v("precision", 0x468, s.precision);
    v("weakness", 0x46c, s.weakness);
    v("stoneSkin", 0x470, s.stoneSkin);
    v("unk474", 0x474, s.unk474);
    v("prayer", 0x478, s.prayer);
    v("mirth", 0x47c, s.mirth);
    v("sorrow", 0x480, s.sorrow);
    v("fortune", 0x484, s.fortune);
    v("misfortune", 0x488, s.misfortune);
    v("slayerType", 0x48c, s.slayerType);
    v("hexesTraveled", 0x490, s.hexesTraveled);
    v("counterstrike", 0x494, s.counterstrike);
    v("frenzyMultiplier", 0x498, s.frenzyMultiplier);
    v("blindEffect", 0x49c, s.blindEffect);
    v("fireShieldEffect", 0x4a0, s.fireShieldEffect);
    v("hitPointsFactor", 0x4a4, s.hitPointsFactor);
    v("protectAir", 0x4a8, s.protectAir);
    v("protectFire", 0x4ac, s.protectFire);
    v("protectWater", 0x4b0, s.protectWater);
    v("protectEarth", 0x4b4, s.protectEarth);
    v("shieldEffect", 0x4b8, s.shieldEffect);
    v("airShieldEffect", 0x4bc, s.airShieldEffect);
    v("blinded", 0x4c0, s.blinded);
    v("paralyzed", 0x4c1, s.paralyzed);
    v("unk4c2", 0x4c2, s.unk4c2);
    v("forgetfulnessLevel", 0x4c4, s.forgetfulnessLevel);
    v("slowEffect", 0x4c8, s.slowEffect);
    v("hasteEffect", 0x4cc, s.hasteEffect);
    v("diseaseAttack", 0x4d0, s.diseaseAttack);
    v("diseaseDefense", 0x4d4, s.diseaseDefense);
    v("onNativeTerrain", 0x4d8, s.onNativeTerrain);
    v("unk4d9", 0x4d9, s.unk4d9);
    v("unk4dc", 0x4dc, s.unk4dc);
    v("faerieDragonSpell", 0x4e0, s.faerieDragonSpell);
    v("magicMirror", 0x4e4, s.magicMirror);
    v("morale", 0x4e8, s.morale);
    v("luck", 0x4ec, s.luck);
    v("isDone", 0x4f0, s.isDone);
    v("highlightContour", 0x4f1, s.highlightContour);
    v("unk4f2", 0x4f2, s.unk4f2);
    v("aiExpectedDamage", 0x534, s.aiExpectedDamage);
    v("aiTarget", 0x538, s.aiTarget);
    v("aiTargetValue", 0x53c, s.aiTargetValue);
    v("aiTargetTime", 0x540, s.aiTargetTime);
    v("aiPossibleTargets", 0x544, s.aiPossibleTargets);
}

// Immediates of the stat bonuses.
constexpr int32_t kPrimarySkillCap = 99;  // a creature gets the hero's attack / defense up to 99
constexpr int32_t kDragonBloodBonus = 5;  // the Vial of Dragon Blood's attack and defense for dragons

// A cast rather than Raw(): a call here (Wears is inlined many times) changes MSVC's inlining of the callers.
bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, static_cast<int32_t>(artifact), *c.tables);
}

}  // namespace

int32_t Ftol(double v) {
    if (!(std::fabs(v) < 9223372036854775808.0)) return 0;  // the integer indefinite 0x8000000000000000: low word 0
    return int32_t(uint32_t(uint64_t(int64_t(std::trunc(v)))));
}

void StatsToBytes(const CreatureStats& s, uint8_t* out) {
    VisitStats(s, [&](const char*, uint32_t offset, const auto& f) { std::memcpy(out + offset, &f, sizeof f); });
}

void StatsFromBytes(const uint8_t* in, CreatureStats& s) {
    VisitStats(s, [&](const char*, uint32_t offset, auto& f) { std::memcpy(&f, in + offset, sizeof f); });
}

// UI round 22: akCreatureTypeTraits[type] unchecked (army::initialize GOG 0x43d757 copies it through the pointer at
// 0x6747b0): the table's record, else the exe's row.
std::optional<CreatureStats> CreatureStatsAt(const CombatContext& c, int32_t type) {
    if (type >= 0 && size_t(type) < c.creatures->size()) return (*c.creatures)[size_t(type)];
    const uint8_t* row = c.tables ? game::CreatureRowAt(*c.tables, type) : nullptr;
    if (!row) return H3_REFUSED;
    CreatureStats out;
    StatsFromBytes(row, out);
    return out;
}

CreatureStats StatsFromInfo(const game::CreatureInfo& c) {
    CreatureStats s;
    s.town = c.town;
    s.level = c.level;
    s.flags = c.flags;
    std::memcpy(s.cost, c.cost, sizeof s.cost);
    s.fightValue = c.fightValue;
    s.aiValue = c.aiValue;
    s.grow = c.grow;
    s.hordeGrow = c.hordeGrow;
    s.hitPoints = c.hitPoints;
    s.speed = c.speed;
    s.attack = c.attack;
    s.defence = c.defence;
    s.damageLow = c.damageLow;
    s.damageHigh = c.damageHigh;
    s.shots = c.shots;
    s.spellCharges = c.spellCharges;
    s.advMapLow = c.advMapLow;
    s.advMapHigh = c.advMapHigh;
    return s;
}

const std::vector<StackField>& StackFields() {
    static const std::vector<StackField> fields = [] {
        std::vector<StackField> v;
        BattleStack s;
        VisitFields(s, [&](const char* name, uint32_t offset, const auto& f) { v.push_back({name, offset, uint32_t(sizeof f)}); });
        return v;
    }();
    return fields;
}

void StackToBytes(const BattleStack& s, uint8_t* out) {
    VisitFields(s, [&](const char*, uint32_t offset, const auto& f) { std::memcpy(out + offset, &f, sizeof f); });
}

void StackFromBytes(const uint8_t* in, BattleStack& s) {
    VisitFields(s, [&](const char*, uint32_t offset, auto& f) { std::memcpy(&f, in + offset, sizeof f); });
}

// army::army 0x43cf70 (0x43d7f0).
void ConstructStack(BattleStack& s) {
    s.resources[0] = s.resources[1] = s.resources[2] = 0;
    for (int k = kFirstSoundResource; k < kStackResources; ++k) s.resources[k] = 0;
    s.spellQueue.clear();
    s.position = 0;
    s.targetSide = -1;
    s.targetIndex = -1;
    s.unk18 = 0;
    s.destination = 0;
    s.unk10c = 0;
    s.unk0c = 1;
    s.yOffset = 0;
    s.xOffset = 0;
    s.retaliations = 1;
    s.skipCountDraw = 0;
    s.unk31 = 0;
}

bool IsHiddenBattle(const HiddenBattleInput& in) {
    if (in.tutorial != 0) return false;
    if (in.network != 0 && in.notAi[0] != 0 && in.notAi[1] != 0) return in.playerFlag[0] != 0 && in.playerFlag[1] != 0;
    return in.quickCombat != 0;
}

CombatExeData CombatExeData::Rus() {
    CombatExeData d;
    d.archery = 0x63d9c8;
    d.offense = 0x63d9d8;
    d.armorer = 0x63d9e8;
    d.diplomacy = 0x63da18;
    d.eagleEye = 0x63da08;
    d.sorcery = 0x63da58;
    d.firstAid = 0x63da78;
    d.necromancy = 0x63d998;
    d.learning = 0x63da38;
    d.artillery = 0x63a7f0;
    d.artilleryValue = 0x63a7d0;
    d.spellBonusA = 0x63da88;
    d.spellBonusB = 0x63daa4;
    d.nativeTerrain = 0x642680;
    d.wallColumns = 0x63ace0;
    d.moatA = 0x63acc8;
    d.moatB = 0x63acd4;
    d.wallTargets = 0x63ae40;
    d.gateTargets = 0x639bc0;
    d.berserkRadius = 0x64124c;
    d.chainStrikes = 0x64125c;
    d.quicksandCount = 0x6411fc;
    d.landMineCount = 0x64120c;
    d.hypnotizeTurns = 0x65f888;
    d.aiChainTargets = 0x63a7a8;
    d.creatureTable = 0x66f3d8;
    return d;
}

std::optional<int32_t> SpellBonusAt(const CombatConstants& k, bool slayer, int32_t level) {
    constexpr int32_t kLevels = 7;
    if (level >= 0 && level < kLevels) return slayer ? k.spellBonusB[level] : k.spellBonusA[level];
    if (!k.exe) return std::nullopt;
    // The 32-bit wrap as the asm's.
    const uint32_t va = (slayer ? k.spellBonusBVa : k.spellBonusAVa) + uint32_t(level) * uint32_t(sizeof(int32_t));
    const uint8_t* p = k.exe->AtReadOnly(va, 4);
    if (!p) return std::nullopt;
    int32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

bool LoadCombatConstants(const res::ExeImage& exe, const CombatExeData& d, CombatConstants& out) {
    out.exe = &exe;
    out.spellBonusAVa = d.spellBonusA;
    out.spellBonusBVa = d.spellBonusB;
    auto read = [&](uint32_t va, void* dst, size_t size) {
        const uint8_t* p = exe.At(va, size);
        if (!p) return false;
        std::memcpy(dst, p, size);
        return true;
    };
    return read(d.archery - 128 * 4, out.archery, sizeof out.archery) &&
           read(d.offense - 128 * 4, out.offense, sizeof out.offense) &&
           read(d.armorer - 128 * 4, out.armorer, sizeof out.armorer) &&
           read(d.diplomacy - 128 * 4, out.diplomacy, sizeof out.diplomacy) &&
           read(d.sorcery - 128 * 4, out.sorcery, sizeof out.sorcery) &&
           read(d.firstAid - 128 * 4, out.firstAid, sizeof out.firstAid) &&
           read(d.necromancy - 128 * 4, out.necromancy, sizeof out.necromancy) &&
           read(d.learning - 128 * 4, out.learning, sizeof out.learning) &&
           read(d.eagleEye - 128 * 4, out.eagleEye, sizeof out.eagleEye) &&
           read(d.artillery - 128 * 4, out.artillery, sizeof out.artillery) &&
           read(d.artilleryValue - 128 * 8, out.artilleryValue, sizeof out.artilleryValue) &&
           read(d.spellBonusA, out.spellBonusA, sizeof out.spellBonusA) &&
           read(d.spellBonusB, out.spellBonusB, sizeof out.spellBonusB) &&
           read(d.nativeTerrain - 4, out.nativeTerrain, sizeof out.nativeTerrain) &&
           read(d.nativeTerrain - 128 * 4, out.townNativeTerrain, sizeof out.townNativeTerrain) &&
           read(d.wallColumns, out.wallColumns, sizeof out.wallColumns) && read(d.moatA, out.moatA, sizeof out.moatA) &&
           read(d.moatB, out.moatB, sizeof out.moatB) &&
           read(d.berserkRadius - 128 * 4, out.berserkRadius, sizeof out.berserkRadius) &&
           read(d.chainStrikes - 128 * 4, out.chainStrikes, sizeof out.chainStrikes) &&
           read(d.quicksandCount - 128 * 4, out.quicksandCount, sizeof out.quicksandCount) &&
           read(d.landMineCount - 128 * 4, out.landMineCount, sizeof out.landMineCount) &&
           read(d.hypnotizeTurns - 128 * 4, out.hypnotizeTurns, sizeof out.hypnotizeTurns) &&
           read(d.aiChainTargets - 128 * 4, out.aiChainTargets, sizeof out.aiChainTargets) && [&]() {
               for (uint32_t k = 0; k < 8; ++k)
                   if (!read(d.creatureTable - (8 - k) * 0x74 + 0x4c, &out.hitPointsBefore[k], 4)) return false;
               return true;
           }() && [&]() {
               if (!read(d.gateTargets, out.gateTargets.data(), sizeof out.gateTargets)) return false;
               for (size_t k = 0; k < 5; ++k) {
                   int16_t row = 0;
                   if (!read(d.wallTargets + uint32_t(out.gateTargets[k]) * 0xc + 2, &row, 2)) return false;
                   uint8_t hex = 0;
                   if (row != -1 && !read(d.wallColumns + uint32_t(int32_t(row)), &hex, 1)) return false;
                   out.gateBlockedHex[k] = row == -1 ? -1 : int32_t(hex);
               }
               return true;
           }();
}

int32_t ControllingSide(const BattleStack& s) {
    return s.spellDuration[kSpellHypnotize] != 0 ? 1 - s.side : s.side;
}

const game::HeroState* Controller(const BattleStack& s, const BattleField& f) {
    return f.heroes[size_t(ControllingSide(s))];
}

const game::HeroState* Owner(const BattleStack& s, const BattleField& f) { return f.heroes[size_t(s.side)]; }

int32_t SecondHex(const BattleStack& s) {
    if (!(s.info.flags & kDoubleWide)) return s.position;
    return s.position + (s.orientation != 0 ? 1 : -1);
}

// hero::applyCreatureStatBonuses 0x4e6390 (0x4e6070); its two bonuses are CombatSpeedBonus and HitPointBonus.
std::optional<bool> ApplyCreatureStatBonuses(const game::HeroState& h, int32_t creature, CreatureStats& info,
                                             const CombatContext& c) {
    auto clamp99 = [](int8_t v) { return v > kPrimarySkillCap ? kPrimarySkillCap : v > 0 ? int32_t(v) : 0; };
    info.attack += clamp99(h.primarySkill[Raw(PrimarySkill::Attack)]);
    info.defence += clamp99(h.primarySkill[Raw(PrimarySkill::Defense)]);
    const game::HeroSpecialty& spec = (*c.tables->specialties)[size_t(h.id)];
    if (Wears(h, ArtifactId::VialOfDragonBlood, c) && (info.flags & kDragon)) {
        info.attack += kDragonBloodBonus;
        info.defence += kDragonBloodBonus;
    }
    // akCreatureTypeTraits[creature] unchecked (UI round 22: a type outside the table reads the exe's row).
    const std::optional<CreatureStats> traits = CreatureStatsAt(c, creature);
    if (!traits) return H3_REFUSED;
    if (spec.type == Raw(SpecialtyType::CreatureLevel) || spec.type == Raw(SpecialtyType::StaticCreature)) {
        int32_t bonus = spec.bonusId;
        bool match = creature == bonus;
        if (!match && bonus != Raw(CreatureId::Ballista)) {
            const int32_t up =
                c.mapKind == 0 && bonus >= Raw(CreatureId::AirElemental) && bonus <= Raw(CreatureId::WaterElemental)
                    ? -1
                    : game::CreatureUpgrade(bonus, *c.tables);
            match = creature == up;
        }
        if (match) {
            if (spec.type == Raw(SpecialtyType::CreatureLevel)) {
                if (info.level + 1 == 0) return H3_REFUSED;  // IDIV by zero
                const double factor = double(int32_t(h.level) / (info.level + 1)) * kAttackStep;
                const CreatureStats& base = *traits;
                info.attack = Ftol(std::ceil(double(base.attack) * factor) + double(info.attack));
                info.defence = Ftol(std::ceil(double(base.defence) * factor) + double(info.defence));
                if (!(info.flags & kSiegeWeapon)) ++info.speed;
            } else {
                info.attack += spec.attackBonus;
                info.defence += spec.defenseBonus;
                info.damageLow += spec.damageBonus;
                info.damageHigh += spec.damageBonus;
                if (h.id == Raw(content::HeroId::Xeron)) ++info.speed;  // Xeron (hero 155, homm3-decomp g_heroXeron)
            }
        }
    } else if (spec.type == Raw(SpecialtyType::Dragon) && (traits->flags & kDragon)) {
        info.attack += spec.attackBonus;
        info.defence += spec.defenseBonus;
        info.damageLow += spec.damageBonus;
        info.damageHigh += spec.damageBonus;
    }
    if (!(info.flags & kSiegeWeapon)) {
        const std::optional<int32_t> speed = CombatSpeedBonus(h, c);
        if (!speed) return H3_REFUSED;
        info.speed += *speed;
    }
    const std::optional<int32_t> hp = HitPointBonus(h, creature, c);
    if (!hp) return H3_REFUSED;
    info.hitPoints += *hp;
    return true;
}

std::optional<int32_t> CombatSpeedBonus(const game::HeroState& h, const CombatContext& c) {
    int32_t bonus = 0;
    if (Wears(h, ArtifactId::NecklaceOfSwiftness, c)) ++bonus;
    if (Wears(h, ArtifactId::RingOfTheWayfarer, c)) ++bonus;
    if (Wears(h, ArtifactId::CapeOfVelocity, c)) bonus += 2;
    if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
    if ((*c.tables->specialties)[size_t(h.id)].type == Raw(SpecialtyType::Speed)) bonus += 2;
    return bonus;
}

std::optional<int32_t> HitPointBonus(const game::HeroState& h, int32_t creature, const CombatContext& c) {
    int32_t bonus = 0;
    if (Wears(h, ArtifactId::RingOfVitality, c)) bonus = 1;
    if (Wears(h, ArtifactId::RingOfLife, c)) ++bonus;
    if (Wears(h, ArtifactId::VialOfLifeblood, c)) bonus += 2;
    const std::optional<CreatureStats> traits = CreatureStatsAt(c, creature);  // the exe's row past the table
    if (!traits) return H3_REFUSED;
    if ((traits->flags & kAlive) && Wears(h, ArtifactId::ElixirOfLife, c)) bonus += traits->hitPoints / 4;
    return bonus;
}

// army::initClean 0x43d2e0 (0x43db60): the resource handles are released (resources[3..10] are the 8 sounds) and
// cleared, the spells, the deque and the clone link reset, the time stamp taken.
void InitCleanStack(BattleStack& s, uint32_t now) {
    // Inlined here: GameTime::get GOG 0x4f82e0 (the callers' read, passed as now: the view's clock when shown)
    for (int k = kFirstSoundResource; k < kStackResources; ++k) s.resources[k] = 0;
    s.cloneDuration = -1;
    s.activeSpellCount = 0;
    std::memset(s.spellDuration, 0, sizeof s.spellDuration);
    s.spellQueue.clear();
    s.lastAnimationTime = now;
    s.resources[0] = 0;
    s.resources[2] = 0;
    s.fireShieldAnimation = 0;
    s.isDone = 0;
    s.spellToApply = -1;
    s.unk24 = -1;
    s.cloneId = -1;
    s.slotIndex = -1;
    s.previousCount = -1;
    s.hexesTraveled = 0;
    s.highlightContour = 0;
}

// army::initClean + army::initialize 0x43d450 (0x43dcd0).
std::optional<bool> InitializeStack(BattleStack& s, int32_t type, int32_t count, const game::HeroState* hero,
                                    int32_t side, int32_t sideIndex, int32_t position, uint32_t now,
                                    const CombatContext& c) {
    InitCleanStack(s, now);
    // initialize.
    s.type = type;
    s.count = count;
    s.state = 4;
    // *traits = akCreatureTypeTraits[type] (unchecked: a type outside the table copies the exe's row, UI round 22);
    // game::getAlignment (inlined): -1 for the AB creatures 0x70..0x73 in RoE, else the row's town.
    const std::optional<CreatureStats> traits = CreatureStatsAt(c, type);
    if (!traits) return H3_REFUSED;
    s.info = *traits;
    s.info.town = c.mapKind == 0 && type >= Raw(CreatureId::AirElemental) && type <= Raw(CreatureId::WaterElemental)
                      ? -1
                      : traits->town;
    if (hero && !ApplyCreatureStatBonuses(*hero, type, s.info, c)) return H3_REFUSED;
    const BattleField& f = *c.field;
    if (f.specialTerrain == kSpecialCursedGround) {
        s.onNativeTerrain = 0;
    } else {
        if (s.info.town < Raw(TownType::Neutral) || s.info.town > Raw(TownType::Conflux)) return H3_REFUSED;
        s.onNativeTerrain = c.constants->nativeTerrain[s.info.town + 1] == f.landType ? 1 : 0;
    }
    if (s.onNativeTerrain) {
        if (!(s.info.flags & kSiegeWeapon)) ++s.info.speed;
        ++s.info.attack;
        ++s.info.defence;
    }
    s.animation = 2;
    s.side = side;
    s.targetSide = -1;
    s.targetIndex = -1;
    s.orientation = 1 - side;
    s.sideIndex = sideIndex;
    s.position = position;
    s.foreverDead = 0;
    s.animationFrame = 0;
    s.isLucky = 0;
    s.healthLost = 0;
    s.attackedAlready = 0;
    s.blinded = 0;
    s.paralyzed = 0;
    s.isDead = 0;
    s.hasLosses = 0;
    s.applyFireShield = 0;
    s.startCount = s.count;
    s.startSpeed = s.info.speed;
    s.baseHitPoints = s.info.hitPoints;
    s.hitPointsFactor = 1.0f;
    return true;
}

// army::init 0x43d5d0 (0x43de50).
std::optional<bool> InitStack(BattleStack& s, int32_t type, int32_t count, const game::HeroState* hero, int32_t side,
                              int32_t sideIndex, int32_t position, int32_t slotIndex, uint32_t now, BattleField& field,
                              const CombatContext& c) {
    if (!InitializeStack(s, type, count, hero, side, sideIndex, position, now, c)) return H3_REFUSED;
    if (s.position >= 0 && s.position < kHexCount) {
        const size_t p = size_t(s.position);
        field.cellSide[p] = int8_t(s.side);
        field.cellIndex[p] = int8_t(s.sideIndex);
        field.cellSecondHex[p] = -1;
        if (s.info.flags & kDoubleWide) {
            const int32_t second = s.position + (s.orientation != 0 ? 1 : -1);
            if (second < 0 || second >= kHexCount) return H3_REFUSED;  // written outside the grid
            field.cellSide[size_t(second)] = int8_t(s.side);
            field.cellIndex[size_t(second)] = int8_t(s.sideIndex);
            field.cellSecondHex[size_t(second)] = s.orientation != 0 ? 1 : 0;
            field.cellSecondHex[p] = s.orientation == 0 ? 1 : 0;
        }
        // not called here: army::addAura GOG 0x43ea70 - by design: both callers (Deploy, the summon) call AddAura
        // right after InitStack; the retaliation count set first here reads nothing addAura writes.
    }
    s.slotIndex = slotIndex;
    s.retaliations = 1;
    if (IsCreature(s, CreatureId::Griffin)) s.retaliations = kGriffinRetaliations;
    if (IsCreature(s, CreatureId::RoyalGriffin)) s.retaliations = kRoyalGriffinRetaliations;
    if (s.spellDuration[kSpellCounterstrike] != 0) s.retaliations += s.counterstrike;
    if (s.info.flags & kSiegeWeapon) s.retaliations = 0;
    return true;
}

// army::setLuck 0x43dc40 (0x43e4c0).
void SetLuck(BattleStack& s, const game::HeroState* hero, std::optional<int32_t> groupLuck,
             const game::HeroState* enemyHero, int32_t specialTerrain, const CombatContext& c) {
    int32_t luck = 0;
    // Inlined here: armyGroup::getLuck GOG 0x44b2d0 (the caller's GroupLuck, UpdateArmyLuckAndMorale: groupLuck)
    if (specialTerrain != kSpecialCursedGround && !(hero && Wears(*hero, ArtifactId::HourglassOfTheEvilHour, c)) &&
        !(enemyHero && Wears(*enemyHero, ArtifactId::HourglassOfTheEvilHour, c))) {
        if (groupLuck) luck = *groupLuck;
        if (s.spellDuration[kSpellFortune] != 0) luck += s.fortune;
        if (s.spellDuration[kSpellMisfortune] != 0) luck -= s.misfortune;
        if (specialTerrain == kSpecialCloverField && s.info.town >= Raw(TownType::Stronghold) &&
            s.info.town <= Raw(TownType::Conflux))
            luck += 2;  // clover field, neutral towns
        if (IsCreature(s, CreatureId::Halfling) && luck < 1) luck = 1;
    }
    s.luck = luck;
}

// army::setMorale 0x43dd20 (0x43e5a0).
void SetMorale(BattleStack& s, const game::HeroState* hero, std::optional<int32_t> groupMorale,
               const game::HeroState* enemyHero, int32_t specialTerrain, const CombatContext& c) {
    int32_t morale = 0;
    // Inlined here: armyGroup::getMorale GOG 0x44ae60 (the caller's GroupMorale, UpdateArmyLuckAndMorale: groupMorale)
    if (specialTerrain != kSpecialCursedGround && !(s.info.flags & kNoMorale)) {
        if (groupMorale) morale = *groupMorale;
        if (s.spellDuration[kSpellMirth] != 0) morale += s.mirth;
        if (s.spellDuration[kSpellSorrow] != 0) morale -= s.sorrow;
        const int32_t town = s.info.town;
        const bool good = town >= Raw(TownType::Castle) && town <= Raw(TownType::Tower),
                   evil = town >= Raw(TownType::Inferno) && town <= Raw(TownType::Dungeon);
        if (specialTerrain == kSpecialHolyGround) {
            if (good) ++morale;
            if (evil) --morale;
        } else if (specialTerrain == kSpecialEvilFog) {
            if (good) --morale;
            if (evil) ++morale;
        }
        if ((IsCreature(s, CreatureId::Minotaur) || IsCreature(s, CreatureId::MinotaurKing)) && morale < 1) morale = 1;
        if (hero && Wears(*hero, ArtifactId::SpiritOfOppression, c) && morale > 0) morale = 0;
        if (enemyHero && Wears(*enemyHero, ArtifactId::SpiritOfOppression, c) && morale > 0) morale = 0;
    }
    s.morale = morale;
}

}  // namespace h3::combat
