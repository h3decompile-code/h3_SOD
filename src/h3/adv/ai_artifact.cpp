#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_ids.h"
#include "h3/map/player_record.h"

#include <cmath>
#include <cstring>
#include <utility>

#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/core/crt.h"
#include "h3/core/refusal.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/game/town_past.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

using combat::CombatContext;
using game::HeroArtifact;
using game::HeroState;

using A = content::ArtifactId;
using C = content::CreatureId;
using S = content::SecondarySkill;

constexpr int32_t kSpellScroll = Raw(A::SpellScroll), kGrail = Raw(A::Grail), kCatapult = Raw(A::Catapult),
                  kBallista = Raw(A::Ballista), kAmmoCart = Raw(A::AmmoCart), kFirstAidTent = Raw(A::FirstAidTent);
constexpr int kWisdom = Raw(S::Wisdom), kNecromancy = Raw(S::Necromancy), kArtillery = Raw(S::Artillery);
constexpr int kBasic = Raw(content::SecondarySkillLevel::Basic), kAdvanced = Raw(content::SecondarySkillLevel::Advanced),
              kExpert = Raw(content::SecondarySkillLevel::Expert);
constexpr int32_t kSkeleton = Raw(C::Skeleton), kWalkingDead = Raw(C::WalkingDead), kWight = Raw(C::Wight),
                  kLich = Raw(C::Lich);
constexpr uint32_t kShooter = 0x4, kAlive = 0x10;
constexpr int64_t kHeroSpellsLearned = 0x3ea, kHeroSpellsAvailable = 0x430;  // hero record offsets read unchecked
constexpr int kDwelling0 = Raw(content::BuildingId::Dwelling1), kDwelling0Upgraded = Raw(content::BuildingId::Dwelling1Upgraded),
              kCitadel = Raw(content::BuildingId::Citadel), kCastle = Raw(content::BuildingId::Castle);
constexpr int kAttack = Raw(content::PrimarySkill::Attack);
constexpr int kSpellPower = Raw(content::PrimarySkill::SpellPower);  // power and knowledge count as at least 1
constexpr int32_t kVictoryBonus = 5000000;
constexpr uint32_t kAlliedAlignments = 0xc7;  // getAngelicAllianceAlignments: Castle, Rampart, Tower, Stronghold, Fortress

uint32_t U(int32_t v) { return uint32_t(v); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(U(a) * U(b)); }
int32_t Add(int32_t a, int32_t b) { return int32_t(U(a) + U(b)); }
// C's signed division as the compiler emits it for a constant divisor (truncating towards zero).
int32_t Div(int32_t a, int32_t d) { return int32_t(int64_t(a) / d); }

// hero::getPrimarySkill(skill): at most 99; at least 0 for attack and defense, 1 for power and knowledge.
int32_t PrimarySkill(const HeroState& h, int skill) {
    const int8_t v = h.primarySkill[skill];
    if (v > kAiPrimarySkillCap) return kAiPrimarySkillCap;
    if (v > 0) return v;
    return skill >= kSpellPower ? 1 : 0;
}

const combat::CreatureStats* Creature(int32_t type, const CombatContext& c) {
    if (type < 0 || size_t(type) >= c.creatures->size()) return nullptr;
    return &(*c.creatures)[size_t(type)];
}

// A dwelling's creature: a hacked town type's row (TH-Q1) can name a creature past the creature table, which the
// original reads from the heap past its traits array (a fault or garbage): noted as kAiCreaturePastTable.
const combat::CreatureStats* DwellingStats(int32_t type, const CombatContext& c) {
    const combat::CreatureStats* cr = Creature(type, c);
    if (!cr) refusal::NoteWhat(kAiCreaturePastTable);
    return cr;
}

std::optional<int32_t> MagicTerrain(const HeroState& h, const AiArtifactWorld& w) {
    if (w.magicTerrain) return w.magicTerrain(h);
    if (h.x == -1 && h.y == -1 && h.z == -1) return -1;
    return std::nullopt;
}

std::optional<combat::SpellValue> Caster(const HeroState& h, const AiArtifactWorld& w) {
    const std::optional<int32_t> terrain = MagicTerrain(h, w);
    if (!terrain) return std::nullopt;
    return combat::MakeSpellValue(h, *terrain, w.c);
}

bool HasBuilding(const combat::TownBuildings& t, const uint32_t* built, int building, const combat::BuildingMasks& m) {
    (void)t;
    return ((built[0] & m.mask[building][0]) | (built[1] & m.mask[building][1])) != 0;
}

// The player's record, nullptr for an owner outside 0..7.
const combat::LuckMoraleWorld::Player* TownPlayer(const HeroState& h, const AiArtifactWorld& w) {
    if (h.owner < 0 || h.owner >= kAiPlayerCount) return nullptr;
    return &w.towns->players[size_t(h.owner)];
}

// The town of a player's town entry; nullptr for -1 (a null town) or past the towns.
std::optional<size_t> TownIndex(int8_t id, const AiArtifactWorld& w) {
    if (id < 0 || size_t(id) >= w.towns->towns.size() || size_t(id) >= w.places.size()) return std::nullopt;
    return size_t(id);
}

// g_dwellingType[town][dwelling] (the creature-upgrade table) for a dwelling level, upgraded when built.
std::optional<int32_t> DwellingCreature(const combat::TownBuildings& t, int level, const AiArtifactWorld& w) {
    const combat::BuildingMasks& m = *w.towns->masks;
    int dwelling = level;
    if (HasBuilding(t, t.built2, kDwelling0Upgraded + level, m)) dwelling += kAiDwellingLevels;
    const int8_t type = int8_t(t.type);
    // A hacked type past 8 reads the .data after the 9 rows (TH-Q1, game::TownCreatureAt; AI-22: aiSwapArtifacts'
    // values of a hacked town); a negative type the run-time globals before them (refused there).
    if (type < 0 || type > kAiLastTownType) return game::TownCreatureAt(type, dwelling);
    return w.c.tables->constants->creatureUpgrades[size_t(type) * kAiTownCreatureLevels + size_t(dwelling)];
}

// The base necromancy evaluator (expanded in both necromancy getValue bodies).
std::optional<int32_t> BaseNecromancy(int32_t bonus, const HeroState& h, bool equipped, const AiArtifactWorld& w) {
    const std::optional<float> factor = combat::NecromancyFactor(h, false, w.c, *w.towns);
    if (!factor) return std::nullopt;
    int32_t effect = Ftol((double(1.0f) - double(*factor)) * double(100.0f));
    if (equipped) {
        if (effect > 0) effect = 0;
        effect = Add(effect, bonus);
    } else if (bonus < effect) {
        effect = bonus;
    }
    if (effect <= 0) return 0;
    const std::optional<int32_t> army = HeroArmyAiValue(h, w.c);
    if (!army) return std::nullopt;
    return Div(Mul(*army, effect), 250);
}

// The sum of AI value * count over an army's slots whose creature passes `keep` (types -1 skipped).
template <class Keep>
std::optional<int32_t> SlotValues(const int32_t* types, const int32_t* counts, const CombatContext& c, Keep keep) {
    int32_t total = 0;
    for (int i = 0; i < kAiArmySlots; ++i) {
        if (types[i] == -1) continue;
        // BT-Q8-7: a type past the table reads akCreatureTypeTraits' row unchecked: the exe's static rows (town +0,
        // flags +0x10, AI_value +0x40); unknown memory is refused.
        combat::CreatureStats row;
        const combat::CreatureStats* cr = Creature(types[i], c);
        if (!cr) {
            const uint8_t* bytes = c.tables ? game::CreatureRowAt(*c.tables, types[i]) : nullptr;
            if (!bytes) return std::nullopt;
            combat::StatsFromBytes(bytes, row);
            cr = &row;
        }
        const std::optional<bool> k = keep(types[i], *cr);
        if (!k) return std::nullopt;
        if (*k) total = Add(total, Mul(cr->aiValue, counts[i]));
    }
    return total;
}

// The Angelic Alliance's allied creatures: not the Conflux elementals 0x70..0x73 on RoE maps, a town in the bitset
// (a town past the bitset's nine throws: not reproduced).
std::optional<bool> Allied(int32_t type, const combat::CreatureStats& cr, const CombatContext& c) {
    if (c.mapKind == 0 && type >= kAiFirstElemental && type <= kAiLastElemental) return false;
    if (cr.town == -1) return false;
    if (uint32_t(cr.town) >= kAiTownTypeCount) return std::nullopt;
    return ((kAlliedAlignments >> cr.town) & 1) != 0;
}

// type_school_artifact::getValue GOG 0x432890 (owner, equipped, exact): the best change (the lowest for a negative
// bonus) of the raw value of the owner's available spells of the school with the 0x200 flag between its power without
// and with the bonus (exact: 0; no caster: 0).
std::optional<int32_t> SchoolValue(const ArtifactEffect& e, const HeroState& h, bool equipped, const AiArtifactWorld& w) {
    std::optional<combat::SpellValue> caster = Caster(h, w);
    if (!caster) return std::nullopt;
    if (caster->power <= 0) return 0;
    const int32_t bonus = e.a;
    int32_t power = PrimarySkill(h, 2), base;
    if (equipped) {
        base = power;
        if (Add(bonus, 100) == 0) return std::nullopt;  // IDIV by zero
        power = Div(Mul(power, 100), Add(bonus, 100));
    } else {
        base = Div(Mul(power, Add(bonus, 100)), 100);
    }
    int32_t best = 0;
    for (int32_t spell = 0; spell < game::kHeroSpellCount; ++spell) {
        if (!h.availableSpells[spell]) continue;
        const game::SpellInfo& sp = (*w.c.spells)[size_t(spell)];
        if (!(sp.school & uint32_t(e.b))) continue;
        if (!(sp.flags & 0x200)) continue;
        caster->power = power;  // type_spellvalue::setPower; getRawSpellValue GOG 0x5273d0 is combat::RawSpellValue
        const std::optional<int32_t> low = combat::RawSpellValue(*caster, spell, w.c);
        caster->power = base;
        const std::optional<int32_t> high = combat::RawSpellValue(*caster, spell, w.c);
        if (!low || !high) return std::nullopt;
        const int32_t v = int32_t(U(*high) - U(*low));
        if (bonus < 0)
            best = best < v ? best : v;
        else
            best = v < best ? best : v;
    }
    return best;
}

std::optional<int32_t> GrowthValue(const ArtifactEffect& e, const HeroState& h, bool exact, const AiArtifactWorld& w) {
    const combat::LuckMoraleWorld::Player* p = TownPlayer(h, w);
    if (!p) return std::nullopt;
    const combat::BuildingMasks& m = *w.towns->masks;
    if (e.a < 0 || e.a > 6) return std::nullopt;
    auto value = [&](const combat::TownBuildings& t) -> std::optional<int32_t> {
        const std::optional<int32_t> creature = DwellingCreature(t, e.a, w);
        if (!creature) return std::nullopt;
        const combat::CreatureStats* cr = DwellingStats(*creature, w.c);
        if (!cr) return std::nullopt;
        return Mul(cr->aiValue, e.b);
    };
    if (exact) {
        int32_t id = -1;  // game::getTownId(x, y, z): the first town at the hero's position (bytes against words)
        for (size_t i = 0; i < w.places.size(); ++i) {
            const AiTownPlace& q = w.places[i];
            if (q.x == h.x && q.y == h.y && q.z == h.z) {
                id = int32_t(i);
                break;
            }
        }
        if (id < 0) return 0;
        if (size_t(id) >= w.towns->towns.size()) return std::nullopt;
        const combat::TownBuildings& t = w.towns->towns[size_t(id)];
        if (!HasBuilding(t, t.built2, kDwelling0 + e.a, m)) return 0;
        if (w.places[size_t(id)].garrisonHero != h.id) return 1;
        return value(t);
    }
    int32_t best = 0;
    for (int i = 0; i < p->townsCount; ++i) {
        // townIds[i] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt).
        const std::optional<int8_t> slot = map::PlayerTownAt(p->towns, h.owner, i);
        if (!slot) return std::nullopt;
        const std::optional<size_t> id = TownIndex(*slot, w);
        if (!id) return std::nullopt;
        const combat::TownBuildings& t = w.towns->towns[*id];
        if (!HasBuilding(t, t.built2, kDwelling0 + e.a, m)) continue;
        const std::optional<int32_t> v = value(t);
        if (!v) return std::nullopt;
        if (best < *v) best = *v;
    }
    return best;
}

// type_angelic_alliance_artifact::getValue GOG 0x433130 (owner, equipped, exact).
std::optional<int32_t> AllianceValue(const HeroState& h, bool exact, const AiArtifactWorld& w) {
    // Inlined here: getAngelicAllianceAlignments GOG 0x44a460 (kAlliedAlignments, in Allied)
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the town's: below)
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (HeroArmyAiValue: type_might_artifact::getValue's part)
    if (h.owner < 0 || h.owner >= kAiPlayerCount) return std::nullopt;
    const AiArtifactWorld::Player& hp = w.players[size_t(h.owner)];
    const combat::LuckMoraleWorld::Player& tp = w.towns->players[size_t(h.owner)];
    auto allied = [&](int32_t type, const combat::CreatureStats& cr) { return Allied(type, cr, w.c); };
    int32_t total = 0;
    for (int i = 0; i < hp.heroCount; ++i) {
        // heroes[i] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
        const std::optional<int32_t> slot = map::PlayerHeroAt(hp.heroes, h.owner, i);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= w.heroes->size()) return std::nullopt;
        const HeroState& o = (*w.heroes)[size_t(id)];
        const std::optional<int32_t> v = SlotValues(o.armyTypes, o.armyCounts, w.c, allied);
        if (!v) return std::nullopt;
        total = Add(total, *v);
    }
    for (int i = 0; i < tp.townsCount; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(tp.towns, h.owner, i);
        if (!slot) return std::nullopt;
        const std::optional<size_t> id = TownIndex(*slot, w);
        if (!id) return std::nullopt;
        const AiTownPlace& q = w.places[*id];
        const int32_t* types = q.types.data();
        const int32_t* counts = q.counts.data();
        if (q.garrisonHero >= 0) {  // town::getArmy: the garrison hero's army
            if (size_t(q.garrisonHero) >= w.heroes->size()) return std::nullopt;
            const HeroState& g = (*w.heroes)[size_t(q.garrisonHero)];
            types = g.armyTypes;
            counts = g.armyCounts;
        }
        const std::optional<int32_t> v = SlotValues(types, counts, w.c, allied);
        if (!v) return std::nullopt;
        total = Add(total, *v);
    }
    int32_t might = 0;
    if (!exact) {
        const std::optional<int32_t> army = HeroArmyAiValue(h, w.c);
        if (!army) return std::nullopt;
        might = Div(Mul(*army, 8), 40);
    }
    return Add(Div(Mul(total, 5), 100), might);
}

std::optional<int32_t> CloakValue(const HeroState& h, bool equipped, const AiArtifactWorld& w) {
    const int8_t skill = h.secSkill[kNecromancy];
    if (skill == 0) return BaseNecromancy(30, h, equipped, w);
    int32_t creature;
    switch (skill) {
    case kBasic: creature = kWalkingDead; break;
    case kAdvanced: creature = kWight; break;
    case kExpert: creature = kLich; break;
    default:
        // `mov eax,[ebp+0Ch]` (0x433455): the creature is the caller's whole `equipped` dword (BT-Q8-6): known only
        // where AiEquipValue derived it (a row of the table); else the caller's stale EDX: refused.
        if (!w.equippedDword) return std::nullopt;
        creature = *w.equippedDword;
        break;
    }
    const combat::CreatureStats* cr = Creature(creature, w.c);
    const combat::CreatureStats* sk = Creature(kSkeleton, w.c);
    if (!cr || !sk) return std::nullopt;
    // QR-Q8-2 (a): fild / fsub / fdiv on the x87 (0x433469..0x433484): a skeleton AI value of 0 gives +-inf or NaN,
    // and _ftol of those is the integer indefinite's low dword, 0 (Ftol does the same).
    const float skeleton = float(sk->aiValue);
    const float multiplier = float((double(float(cr->aiValue)) - double(skeleton)) / double(skeleton));
    const std::optional<int32_t> base = BaseNecromancy(30, h, equipped, w);
    if (!base) return std::nullopt;
    return Ftol(double(float(*base)) * double(multiplier));
}

std::optional<int32_t> StatueValue(const HeroState& h, const AiArtifactWorld& w) {
    const combat::LuckMoraleWorld::Player* p = TownPlayer(h, w);
    if (!p) return std::nullopt;
    const combat::BuildingMasks& m = *w.towns->masks;
    int32_t total = 0;
    for (int i = 0; i < p->townsCount; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(p->towns, h.owner, i);
        if (!slot) return std::nullopt;
        const std::optional<size_t> id = TownIndex(*slot, w);
        if (!id) return std::nullopt;
        const combat::TownBuildings& t = w.towns->towns[*id];
        for (int level = 0; level < 7; ++level) {
            if (!HasBuilding(t, t.built2, kDwelling0 + level, m)) continue;
            const std::optional<int32_t> creature = DwellingCreature(t, level, w);
            if (!creature) return std::nullopt;
            const combat::CreatureStats* cr = DwellingStats(*creature, w.c);
            if (!cr) return std::nullopt;
            // town::getCastleGrowthBonus: the castle the growth, the citadel half of it (the town's built mask).
            int32_t bonus = 0;
            if (HasBuilding(t, t.built, kCastle, m))
                bonus = cr->grow;
            else if (HasBuilding(t, t.built, kCitadel, m))
                bonus = Div(cr->grow, 2);
            total = Add(total, Div(Mul(cr->aiValue, Add(cr->grow, bonus)), 2));
        }
    }
    return total;
}

}  // namespace

// initializeArtifactEffects GOG 0x434100 over the definition stream (see the header; confirmed by the asm where the
// decompilation is not exact and by Diff_AiArtifactValue's table comparison).
std::optional<ArtifactEffects> BuildArtifactEffects(const int32_t* stream, size_t count) {
    ArtifactEffects out;
    size_t i = 0;
    auto next = [&]() -> std::optional<int32_t> {
        if (i >= count) return std::nullopt;
        return stream[i++];
    };
    for (;;) {
        if (i >= count) return std::nullopt;
        if (stream[i] < 0) break;
        const int32_t artifact = stream[i++];
        if (artifact >= game::kArtifactCount) return std::nullopt;
        std::vector<ArtifactEffect>& effects = out[size_t(artifact)];
        effects.clear();
        for (;;) {
            if (i >= count) return std::nullopt;
            if (stream[i] < 0) break;
            ArtifactEffect e = CombatArtifactEffect(stream[i++], 0);
            int args;
            switch (e.kind) {
            case kEffectSchool:
            case kEffectIncome:
            case kEffectCreatureGrowth:
                args = 2;
                break;
            case kEffectAntimorale:
            case kEffectAntiluck:
            case kEffectAngelicAlliance:
            case kEffectUndeadKingCloak:
            case kEffectElixirOfLife:
            case kEffectStatueOfLegion:
                args = 0;
                break;
            default:
                if (e.kind >= kEffectKindCount) return std::nullopt;
                args = 1;
            }
            if (args >= 1) {
                const std::optional<int32_t> v = next();
                if (!v) return std::nullopt;
                e.a = *v;
            }
            if (args == 2) {
                const std::optional<int32_t> v = next();
                if (!v) return std::nullopt;
                e.b = *v;
            }
            // The school's stream is (school, bonus), its object (bonus +4, school +8); the tome keeps the school at
            // +8 (+4 is type_combat_artifact's 0).
            if (e.kind == kEffectSchool) std::swap(e.a, e.b);
            if (e.kind == kEffectTome) {
                e.b = e.a;
                e.a = 0;
            }
            if (e.kind == kEffectUndeadKingCloak) e.a = 30;
            if (e.kind == kEffectAngelicAlliance) e.a = 8;
            effects.push_back(e);
        }
        ++i;
    }
    return out;
}

ArtifactEffect CombatArtifactEffect(int32_t kind, int32_t bonus) {
    ArtifactEffect e;
    e.kind = kind;
    e.a = bonus;
    return e;
}

void AiShutDown(ArtifactEffects& effects) {
    for (std::vector<ArtifactEffect>& v : effects) v.clear();
}

bool LoadArtifactEffects(const res::ExeImage& exe, uint32_t va, ArtifactEffects& out) {
    const uint8_t* p = exe.At(va, kArtifactEffectDefinitionCount * 4);
    if (!p) return false;
    std::vector<int32_t> stream(kArtifactEffectDefinitionCount);
    std::memcpy(stream.data(), p, stream.size() * 4);
    const std::optional<ArtifactEffects> e = BuildArtifactEffects(stream.data(), stream.size());
    if (!e) return false;
    out = *e;
    return true;
}

std::optional<int32_t> HeroArmyAiValue(const HeroState& h, const CombatContext& c) {
    const std::optional<int32_t> v = SlotValues(h.armyTypes, h.armyCounts, c,
                      [](int32_t, const combat::CreatureStats&) -> std::optional<bool> { return true; });
    if (!v) return std::nullopt;
    return mod::QcOverflowArmyValue(*v);  // a real call of the exe at every use (SoD_SP's QCoverflow)
}

std::optional<int32_t> AiSpellValue(const HeroState& h, int32_t spell, const AiArtifactWorld& w) {
    const std::optional<combat::SpellValue> caster = Caster(h, w);
    if (!caster) return std::nullopt;
    if (caster->power <= 0) return 0;
    if (spell < 0 || size_t(spell) >= w.c.spells->size()) return std::nullopt;
    const std::optional<int32_t> raw = combat::RawSpellValue(*caster, spell, w.c);
    if (!raw) return std::nullopt;
    const uint32_t damage = (*w.c.spells)[size_t(spell)].flags & combat::kSpellValueAnyDamage;
    if (damage == 0) return raw;
    const std::optional<int32_t> best = combat::BestSpellValue(*caster, damage, w.c);
    if (!best) return std::nullopt;
    if (*best >= *raw) return 1;
    return int32_t(U(*raw) - U(*best));
}

std::optional<int32_t> ArtifactEffectValue(const ArtifactEffect& e, const HeroState& h, bool equipped, bool exact,
                                           const AiArtifactWorld& w) {
    auto army = [&]() { return HeroArmyAiValue(h, w.c); };
    switch (e.kind) {
    case kEffectScouting:
        return Div(Mul(h.maxMovement, e.a), 100);
    case kEffectCombat: {
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        return Div(Mul(*a, e.a), 100);
    }
    case kEffectMight: {
        if (exact) return 0;
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        return Div(Mul(*a, e.a), 40);
    }
    case kEffectPower:
        return exact ? 0 : Mul(int32_t(h.aiSpellPowerEffectiveness), e.a);
    case kEffectKnowledge:
        return exact ? 0 : Mul(int32_t(h.aiKnowledgeEffectiveness), e.a);
    case kEffectDuration:
        return exact ? 0 : Mul(int32_t(h.aiSpellLengthEffectiveness), e.a);
    case kEffectNecromancy:
        if (h.secSkill[kNecromancy] == 0) return 0;
        return BaseNecromancy(e.a, h, equipped, w);
    case kEffectMovement: {
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        return Div(Mul(Add(*a, 2500), e.a), 100);
    }
    case kEffectSpellcaster: {
        if (h.aiSpellPowerEffectiveness == 0) return 0;
        if (h.secSkill[kWisdom] == 0) return 0;
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        return Div(Mul(*a, e.a), 100);
    }
    case kEffectMorale:
    case kEffectLuck: {
        if (exact) return 0;
        const bool morale = e.kind == kEffectMorale;
        const std::optional<int32_t> level = morale ? combat::HeroMoraleBonus(h, nullptr, false, false, w.c, *w.towns)
                                                    : combat::HeroLuckBonus(h, nullptr, false, false, w.c, *w.towns);
        if (!level) return std::nullopt;
        int32_t v = *level;
        if (equipped) v = int32_t(U(v) - U(e.a));
        const double value = morale ? combat::AiValueOfMorale(v, e.a) : combat::AiValueOfLuck(v, e.a);
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        return Ftol(value * double(*a));
    }
    case kEffectSchool:
        if (exact) return 0;
        return SchoolValue(e, h, equipped, w);
    case kEffectAntimagic: {
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        const int32_t value = e.a == 0 ? Div(*a, 5) : Div(*a, 8);
        if (exact || !equipped) return value;
        return int32_t(U(value) - U(PrimarySkill(h, 2) * (e.a == 0 ? 50 : 25)));
    }
    case kEffectAntimorale:
    case kEffectAntiluck: {
        const bool morale = e.kind == kEffectAntimorale;
        const std::optional<int32_t> a = army();
        if (!a) return std::nullopt;
        const double armyD = double(*a);
        int32_t result = Ftol((morale ? combat::AiValueOfMorale(0, 2) : combat::AiValueOfLuck(0, 2)) * armyD);
        if (exact) return result;
        const std::optional<int32_t> level = morale ? combat::HeroMoraleBonus(h, nullptr, false, true, w.c, *w.towns)
                                                    : combat::HeroLuckBonus(h, nullptr, false, true, w.c, *w.towns);
        if (!level) return std::nullopt;
        if (*level > 0) {
            const double change = morale ? combat::AiValueOfMorale(*level, -*level) : combat::AiValueOfLuck(*level, -*level);
            result = Ftol(change * armyD + double(result));
        }
        return result;
    }
    case kEffectTome: {
        if (exact) return 0;
        const std::optional<combat::SpellValue> caster = Caster(h, w);
        if (!caster) return std::nullopt;
        if (caster->power <= 0) return 0;
        int32_t best = 0;
        for (int32_t spell = 0; spell < game::kHeroSpellCount; ++spell) {
            if (h.learnedSpells[spell]) continue;
            if (!equipped && h.availableSpells[spell]) continue;
            if (!((*w.c.spells)[size_t(spell)].school & uint32_t(e.b))) continue;
            const std::optional<int32_t> v = combat::RawSpellValue(*caster, spell, w.c);
            if (!v) return std::nullopt;
            if (best < *v) best = *v;
        }
        return best;
    }
    case kEffectIncome: {
        if (h.owner < 0 || h.owner >= kAiPlayerCount || e.b < 0 || e.b >= kAiResourceCount) return std::nullopt;
        return Ftol(double(e.a) * w.resourceValue[size_t(h.owner)][size_t(e.b)] * 3.0);
    }
    case kEffectCreatureGrowth:
        return GrowthValue(e, h, exact, w);
    case kEffectSpell: {
        if (exact) return 0;
        if (e.a < 0 || e.a >= game::kHeroSpellCount) return std::nullopt;
        if (h.learnedSpells[e.a]) return 0;
        if (!equipped && h.availableSpells[e.a]) return 0;
        const std::optional<combat::SpellValue> caster = Caster(h, w);
        if (!caster) return std::nullopt;
        if (caster->power <= 0) return 0;
        return combat::RawSpellValue(*caster, e.a, w.c);
    }
    case kEffectShooterBonus: {
        const std::optional<int32_t> total = SlotValues(
            h.armyTypes, h.armyCounts, w.c,
            [](int32_t, const combat::CreatureStats& cr) -> std::optional<bool> { return (cr.flags & kShooter) != 0; });
        if (!total) return std::nullopt;
        return Div(Mul(e.a, *total), 100);
    }
    case kEffectAngelicAlliance:
        return AllianceValue(h, exact, w);
    case kEffectUndeadKingCloak:
        return CloakValue(h, equipped, w);
    case kEffectElixirOfLife: {
        const std::optional<int32_t> total = SlotValues(
            h.armyTypes, h.armyCounts, w.c,
            [](int32_t, const combat::CreatureStats& cr) -> std::optional<bool> { return (cr.flags & kAlive) != 0; });
        if (!total) return std::nullopt;
        return Div(*total, 8);
    }
    case kEffectStatueOfLegion:
        return StatueValue(h, w);
    default:
        return std::nullopt;
    }
}

std::optional<int32_t> AiValueOfArtifact(const HeroArtifact& a, const HeroState& h, bool equipped, bool exact,
                                         const AiArtifactWorld& w) {
    if (a.id == -1) return 0;
    if (a.id < 0 || a.id >= game::kArtifactCount) return std::nullopt;
    int32_t value = 0;
    switch (a.id) {
    case kSpellScroll:
        if (a.extra < 0 || a.extra >= game::kHeroSpellCount) {
            // AI-F04: isInSpellbook / spellIsAvailable read hero+0x3ea+spell and hero+0x430+spell unchecked: a spell
            // past the 70 reads the record's next bytes; aiGetSpellValue then decides.
            if (!w.heroes) return std::nullopt;
            const std::optional<uint8_t> learned = game::HeroRecordByte(*w.heroes, h, kHeroSpellsLearned + int64_t(a.extra));
            if (!learned) return std::nullopt;
            if (*learned) return 0;
            if (!equipped) {
                const std::optional<uint8_t> available =
                    game::HeroRecordByte(*w.heroes, h, kHeroSpellsAvailable + int64_t(a.extra));
                if (!available) return std::nullopt;
                if (*available) return 0;
            }
            return AiSpellValue(h, a.extra, w);
        }
        if (h.learnedSpells[a.extra]) return 0;
        if (!equipped && h.availableSpells[a.extra]) return 0;
        return AiSpellValue(h, a.extra, w);
    case kGrail:
    case kCatapult:
        break;
    case kBallista: {
        const int8_t attack = h.primarySkill[kAttack];
        const int32_t skill = (attack > kAiPrimarySkillCap ? kAiPrimarySkillCap : attack > 0 ? attack : 0) + 1;
        int32_t v = Ftol(std::sqrt(double(skill)) * 500.0);
        v = Add(v, Div(Mul(v, h.secSkill[kArtillery]), 2));
        const std::optional<int32_t> army = HeroArmyAiValue(h, w.c);
        if (!army) return std::nullopt;
        const int16_t total = game::PrimarySkillTotal(h);
        const int32_t armyValue = Div(Mul(*army, Add(total, 40)), 40);
        const int32_t sum = Add(armyValue, v);
        if (sum == 0) return std::nullopt;  // IDIV by zero
        return int32_t(int64_t(Mul(armyValue, v)) / sum);
    }
    case kAmmoCart: {
        for (int i = 0; i < kAiArmySlots; ++i) {
            if (h.armyTypes[i] == -1) continue;
            const combat::CreatureStats* cr = Creature(h.armyTypes[i], w.c);
            if (!cr) return std::nullopt;
            if (cr->flags & kShooter) value = Add(value, Div(Mul(cr->aiValue, h.armyCounts[i]), 40));
        }
        return value;
    }
    case kFirstAidTent: {
        const std::optional<double> factor = combat::FirstAidFactor(h, w.c);
        if (!factor) return std::nullopt;
        const int32_t firstAid = Ftol(*factor * double(25.0f));
        for (int i = 0; i < kAiArmySlots; ++i) {
            if (h.armyTypes[i] == -1) continue;
            const combat::CreatureStats* cr = Creature(h.armyTypes[i], w.c);
            if (!cr) return std::nullopt;
            int32_t v;
            if (firstAid >= cr->hitPoints) {
                v = cr->aiValue;
            } else {
                if (cr->hitPoints == 0) return std::nullopt;
                v = int32_t(int64_t(Mul(cr->aiValue, firstAid)) / cr->hitPoints);
            }
            if (value < v) value = v;
        }
        return value;
    }
    default:
        break;
    }
    if ((w.victoryType == 0 || w.victoryType == 10) && w.victoryArtifact == a.id) value = kVictoryBonus;
    for (const ArtifactEffect& e : (*w.effects)[size_t(a.id)]) {
        const std::optional<int32_t> v = ArtifactEffectValue(e, h, equipped, exact, w);
        if (!v) return std::nullopt;
        value = Add(value, *v);
    }
    const int32_t combo = (*w.c.tables->artifacts)[size_t(a.id)].comboIndex;
    if (combo != -1) {
        if (combo < 0 || combo >= game::kCombinationArtifactCount) return std::nullopt;
        const game::CombinationArtifact& parts = w.c.tables->combinations[combo];
        for (int part = 0; part < game::kArtifactCount; ++part) {
            if (!((parts.parts[part >> 5] >> (part & 31)) & 1)) continue;
            for (const ArtifactEffect& e : (*w.effects)[size_t(part)]) {
                const std::optional<int32_t> v = ArtifactEffectValue(e, h, equipped, exact, w);
                if (!v) return std::nullopt;
                value = Add(value, *v);
            }
        }
    }
    return value;
}

std::optional<bool> CanReplaceArtifactInSlot(HeroState& h, int32_t artifact, int32_t slot, const game::HeroTables& t,
                                             const game::HeroWorld& hw) {
    if (artifact < 0 || artifact >= game::kArtifactCount || slot < 0 || slot >= game::kArtifactSlotCount)
        return std::nullopt;
    const int32_t position = (*t.artifacts)[size_t(artifact)].position;
    if (!((game::kArtifactSlotMasks[position] >> slot) & 1)) return false;
    const HeroArtifact displaced = h.bodyArtifacts[slot];
    if (displaced.id == -1) return game::CanPlaceArtifact(h, artifact, slot, t, hw);
    if (displaced.id < 0 || displaced.id >= game::kArtifactCount) return std::nullopt;
    if (!game::RemoveArtifact(h, slot, t)) return std::nullopt;
    const bool accepted = game::CanPlaceArtifact(h, artifact, slot, t, hw);
    game::EquipArtifact(h, displaced, slot, t, hw);
    return accepted;
}

std::optional<int32_t> AiEquipValue(const HeroArtifact& a, HeroState& h, bool exact, const AiArtifactWorld& w) {
    if (a.id < 0 || a.id >= game::kArtifactCount) return std::nullopt;
    const game::HeroTables& t = *w.c.tables;
    int slot = 0;
    for (; slot < game::kArtifactSlotCount; ++slot)
        if (game::CanPlaceArtifact(h, a.id, slot, t, *w.heroWorld)) break;
    // The first aiGetValueOfArtifact gets EDX as canEquipArtifactInEmptySlot 0x4e2550 left it with DL cleared
    // (0x433a09). With no slot taking the artifact the last call was for slot 0x12: an ENG pre-SoD map returns at
    // 0x4e2570 with EDX = the map kind (0..2), an occupied slot at 0x4e25b0 with EDX = 0x12: either way creature 0.
    // Its other exits leave 1 << slot, a table pointer or a stack address (a slot that took it too): unknown.
    w.equippedDword.reset();
    if (slot == game::kArtifactSlotCount) {
        constexpr int kLastSlot = game::kArtifactSlotCount - 1;
        constexpr int32_t kSoDMap = 2;  // HeroWorld::mapKind: 0 RoE, 1 AB, 2 SoD
        const int32_t kind = w.heroWorld->mapKind;
        if (!w.heroWorld->rus && kind < kSoDMap) {
            if (kind >= 0) w.equippedDword = 0;  // a negative (hacked) kind leaves 0xffffff00-like dwords: unknown
        } else if (h.bodyArtifacts[kLastSlot].id != -1) {
            w.equippedDword = 0;
        }
    }
    const std::optional<int32_t> v = AiValueOfArtifact(a, h, false, exact, w);
    w.equippedDword.reset();
    if (!v) return std::nullopt;
    int32_t value = *v < 0 ? 0 : *v;
    if (slot < game::kArtifactSlotCount) return value;
    int32_t replaced = 0;
    for (int s = 0; s < game::kArtifactSlotCount; ++s) {
        const std::optional<bool> can = CanReplaceArtifactInSlot(h, a.id, s, t, *w.heroWorld);
        if (!can) return std::nullopt;
        if (!*can) continue;
        const std::optional<int32_t> r = AiValueOfArtifact(h.bodyArtifacts[s], h, true, exact, w);
        if (!r) return std::nullopt;
        replaced = *r;
    }
    value = int32_t(U(value) - U(replaced));
    return value > 0 ? value : 0;
}

std::optional<int32_t> AiValueOfArtifactForPlayer(const HeroArtifact& a, int32_t player, AiArtifactWorld& w) {
    if (a.id == -1) return 0;
    if (player < 0 || player >= kAiPlayerCount) {
        // OORR-Q7-10: &g_game->m_players[playerId] unchecked (GOG 0x433ab4): an ownerless hero's owner puts the record
        // over other fields of the game object; its m_numHeroes (+0x01, signed) and m_heroes (+0x08) are read there.
        if (!w.overlaidPlayerByte) return std::nullopt;
        constexpr uint32_t kCount = 0x01, kList = 0x08;
        const std::optional<uint8_t> count = w.overlaidPlayerByte(player, kCount);
        if (!count) return std::nullopt;
        int32_t best = 10;
        for (int i = 0; i < int8_t(*count); ++i) {
            uint32_t id = 0;
            for (uint32_t b = 0; b < 4; ++b) {
                const std::optional<uint8_t> v = w.overlaidPlayerByte(player, kList + 4 * uint32_t(i) + b);
                if (!v) return std::nullopt;
                id |= uint32_t(*v) << (8 * b);
            }
            // g_game->getHero(id) unchecked: an id past the heroes is refused.
            if (int32_t(id) < 0 || size_t(id) >= w.heroes->size()) return std::nullopt;
            const std::optional<int32_t> v = AiEquipValue(a, (*w.heroes)[size_t(id)], false, w);
            if (!v) return std::nullopt;
            if (*v > best) best = *v;
        }
        return best;
    }
    const AiArtifactWorld::Player& p = w.players[size_t(player)];
    int32_t best = 10;
    for (int i = 0; i < p.heroCount; ++i) {
        // heroes[i] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= w.heroes->size()) return std::nullopt;
        const std::optional<int32_t> v = AiEquipValue(a, (*w.heroes)[size_t(id)], false, w);
        if (!v) return std::nullopt;
        if (*v > best) best = *v;
    }
    return best;
}

}  // namespace h3::adv
