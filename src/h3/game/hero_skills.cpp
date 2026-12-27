#include "h3/game/hero_skills.h"

#include <algorithm>
#include <iterator>

#include "h3/mod/options.h"

namespace h3::game {
namespace {
using content::Raw;
constexpr int kRogue = Raw(content::CreatureId::Rogue);
constexpr int kVisions = Raw(content::SpellId::Visions);
constexpr int32_t kSpellbook = Raw(content::ArtifactId::Spellbook), kCatapult = Raw(content::ArtifactId::Catapult),
                  kFirstAidTent = Raw(content::ArtifactId::FirstAidTent);
constexpr int kFireMagic = Raw(content::SecondarySkill::FireMagic), kAirMagic = Raw(content::SecondarySkill::AirMagic),
              kWaterMagic = Raw(content::SecondarySkill::WaterMagic),
              kEarthMagic = Raw(content::SecondarySkill::EarthMagic);
constexpr int kSpellPower = Raw(content::PrimarySkill::SpellPower);
constexpr int kGold = Raw(content::Resource::Gold);
constexpr int kVisitedArena = 7;  // HeroState::visitedObjects: the arenas' bits
bool IsWarMachine(int32_t id) { return id >= kCatapult && id <= kFirstAidTent; }
}  // namespace

int TakeSecondarySkill(HeroState& h, int skill, int levels) {
    int8_t& level = h.secSkill[skill];
    const int old = level;
    if (level > 0) {
        level = int8_t(uint8_t(level) - uint8_t(levels));
        if (level < 0) level = 0;
        if (level == 0) {
            const uint8_t place = uint8_t(h.secSkillPosition[skill]);
            for (int8_t& p : h.secSkillPosition)
                if (uint8_t(p) > place) p = int8_t(uint8_t(p) - 1);
            h.secSkillPosition[skill] = 0;
            --h.secSkillCount;
        }
    }
    return old - level;
}

void SetSecondarySkill(HeroState& h, int skill, int level) {
    if (level == 0) {
        TakeSecondarySkill(h, skill, 3);
        return;
    }
    if (h.secSkill[skill] == 0) {
        LearnSecondarySkill(h, skill, level);
        return;
    }
    h.secSkill[skill] = int8_t(level);
}

int32_t NthSecondarySkill(const HeroState& h, int n) {
    for (int s = 0; s < kSecondarySkillCount; ++s)
        if (int32_t(uint8_t(h.secSkillPosition[s])) == n + 1) return s;
    return -1;
}

int32_t EquippedArtifactCount(const HeroState& h, bool countWarMachines) {
    int32_t n = 0;
    for (const HeroArtifact& a : h.bodyArtifacts)
        if (a.id != -1 && a.id != kSpellbook && !countWarMachines && !IsWarMachine(a.id)) ++n;
    return n;
}

int32_t BackpackArtifactCount(const HeroState& h, bool countWarMachines) {
    if (countWarMachines) return h.backpackCount;
    int32_t n = 0;
    for (const HeroArtifact& a : h.backpack)
        if (a.id != -1 && !IsWarMachine(a.id)) ++n;
    return n;
}

int32_t LastBackpackIndex(const HeroState& h) {
    for (int32_t k = kBackpackSize - 1; k >= 0; --k)
        if (h.backpack[k].id != -1) return k;
    return -1;
}

void RotateBackpackLeft(HeroState& h) {
    const int32_t last = LastBackpackIndex(h);
    if (last < 0) return;
    const HeroArtifact saved = h.backpack[last];
    for (int32_t k = last; k > 0; --k) h.backpack[k] = h.backpack[k - 1];
    h.backpack[0] = saved;
}

void RotateBackpackRight(HeroState& h) {
    const int32_t last = LastBackpackIndex(h);
    if (last <= 0) return;
    const HeroArtifact saved = h.backpack[0];
    for (int32_t k = 0; k < last; ++k) h.backpack[k] = h.backpack[k + 1];
    h.backpack[last] = saved;
}

std::optional<uint32_t> HighestSchool(const HeroState& h, uint32_t mask) {
    static const struct {
        uint32_t school;
        int skill;
    } kOrder[] = {{1, kAirMagic}, {2, kFireMagic}, {8, kEarthMagic}, {4, kWaterMagic}};  // spell school bits
    int best = -1;
    // No school above -1 (every level of the mask's schools negative, a hacked hero): the asm's result register
    // still holds the mask (0x4e51e6 loads it on the path past the air test), not an undefined value.
    std::optional<uint32_t> school = mask;
    for (const auto& o : kOrder)
        if ((mask & o.school) && h.secSkill[o.skill] > best) {
            best = h.secSkill[o.skill];
            school = o.school;
        }
    return school;
}

int32_t MobilityFrame(const HeroState& h) {
    const int32_t m = h.movement;
    if (m <= 0) return 0;
    if (m < 2300) return m / 100;
    if (m < 2500) return 23;
    return m >= 2800 ? 25 : 24;
}

int32_t ManaFrame(const HeroState& h) {
    const int32_t m = h.spellPoints;
    if (m < 116) return (m + 4) / 5;
    if (m < 145) return 23;
    return m >= 170 ? 25 : 24;
}

bool VisitedArena(const HeroState& h, uint32_t extraInfo) {
    return (h.visitedObjects[kVisitedArena] & (1u << (extraInfo & 31))) != 0;
}

void SetVisitedArena(HeroState& h, uint32_t extraInfo) { h.visitedObjects[kVisitedArena] |= 1u << (extraInfo & 31); }

void GiveResource(std::array<int32_t, kResourceCount>& resources, int resource, int32_t amount, bool multiplayer) {
    if (resource < 0 || resource > kGold) return;
    int32_t& v = resources[size_t(resource)];
    v = mod::AddResource(v, amount, multiplayer);
    if (v < 0) v = 0;
}

void GiveResource(int32_t (&resources)[kResourceCount], int resource, int32_t amount, bool multiplayer) {
    std::array<int32_t, kResourceCount> r;
    std::copy(std::begin(resources), std::end(resources), r.begin());
    GiveResource(r, resource, amount, multiplayer);
    std::copy(r.begin(), r.end(), std::begin(resources));
}

int16_t PrimarySkillTotal(const HeroState& h) {
    int16_t total = 0;
    for (int k = 0; k < kPrimarySkillCount; ++k) {
        const int8_t v = h.primarySkill[k];
        total = int16_t(total + (v > 99 ? 99 : v > 0 ? v : k >= kSpellPower ? 1 : 0));
    }
    return total;
}

bool ArmyGroupAdd(int32_t* types, int32_t* counts, int32_t type, int32_t count, int32_t index) {
    for (int i = 0; i < kArmySlotCount && index == -1; ++i)
        if (types[i] == type) index = i;
    for (int i = 0; i < kArmySlotCount && index == -1; ++i)
        if (types[i] == -1) index = i;
    if (index == -1) return false;
    types[index] = type;
    if (counts[index] < 0) counts[index] = 0;
    counts[index] = int32_t(uint32_t(counts[index]) + uint32_t(count));
    return true;
}

void ArmyGroupSwap(int32_t* srcTypes, int32_t* srcCounts, int32_t srcIndex, int32_t* destTypes, int32_t* destCounts,
                   int32_t destIndex) {
    const int32_t type = srcTypes[srcIndex];
    srcTypes[srcIndex] = destTypes[destIndex];
    destTypes[destIndex] = type;
    // `mov di, word [src + 0x1c]` ... `movsx eax, di` (0x44aa4f): 16 bits, whole with SoD_SP's FixCreaturesOverflow.
    const int32_t troops = mod::CreatureCount16(srcCounts[srcIndex], "FixCreaturesOverflow: swap");
    srcCounts[srcIndex] = destCounts[destIndex];
    destCounts[destIndex] = troops;
}

int32_t CreatureTotal(const HeroState& h, int32_t type) {
    int32_t n = 0;
    for (int k = 0; k < kArmySlotCount; ++k)
        if (h.armyTypes[k] == type) n += h.armyCounts[k];
    return n;
}

int32_t IdentifyLevel(const HeroState& h) {
    if (h.visionPower < 3 && CreatureTotal(h, kRogue) != 0) return 3;
    // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0 (CreatureTotal)
    return h.visionPower;
}

std::optional<bool> InIdentifyRange(const HeroState& h, uint32_t point, const std::vector<SpellInfo>& spells) {
    const int32_t level = IdentifyLevel(h);
    // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0 (getIdentifyLevel's, through IdentifyLevel)
    // m_effect[level] unchecked: a vision power past 0..3 reads the record's next fields (SpellEffectAt).
    const std::optional<int32_t> effect = SpellEffectAt(spells, kVisions, level);
    if (!effect) return std::nullopt;
    const int8_t p = h.primarySkill[kSpellPower];
    const int32_t power = p > 99 ? 99 : p > 0 ? p : 1;
    int32_t range = *effect * power;
    if (range < 3) range = 3;
    const auto sext = [](uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); };
    const int32_t z = sext(point >> 26, 4);
    if (h.z != z) return false;
    const int32_t dx = sext(point, 10) - sext(uint32_t(h.x), 10);
    const int32_t dy = sext(point >> 16, 10) - sext(uint32_t(h.y), 10);
    return dy * dy + dx * dx < range * range;
}

}  // namespace h3::game
