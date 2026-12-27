#include "h3/game/hero_state.h"

#include <array>
#include <cstring>

#include "h3/core/crt.h"
#include "h3/core/refusal.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"

namespace h3::game {

namespace {

// Every field of the 0x492-byte record but the biography, in offset order.
template <class H, class V>
void VisitFields(H& h, V&& v) {
    v("x", 0x00, h.x);
    v("y", 0x02, h.y);
    v("z", 0x04, h.z);
    v("isVisible", 0x06, h.isVisible);
    v("mixedPosition", 0x07, h.mixedPosition);
    v("objectBelow", 0x0b, h.objectBelow);
    v("objectTypeUnder", 0x0c, h.objectTypeUnder);
    v("objectBelowFlag", 0x10, h.objectBelowFlag);
    v("unk11", 0x11, h.unk11);
    v("objectBelowSetup", 0x14, h.objectBelowSetup);
    v("spellPoints", 0x18, h.spellPoints);
    v("id", 0x1a, h.id);
    v("number", 0x1e, h.number);
    v("owner", 0x22, h.owner);
    v("name", 0x23, h.name);
    v("heroClass", 0x30, h.heroClass);
    v("picture", 0x34, h.picture);
    v("destX", 0x35, h.destX);
    v("destY", 0x39, h.destY);
    v("destZ", 0x3d, h.destZ);
    v("unk3f", 0x3f, h.unk3f);
    v("unk41", 0x41, h.unk41);
    v("unk43", 0x43, h.unk43);
    v("patrolX", 0x44, h.patrolX);
    v("patrolY", 0x45, h.patrolY);
    v("patrolRadius", 0x46, h.patrolRadius);
    v("unk47", 0x47, h.unk47);
    v("unk48", 0x48, h.unk48);
    v("maxMovement", 0x49, h.maxMovement);
    v("movement", 0x4d, h.movement);
    v("experience", 0x51, h.experience);
    v("level", 0x55, h.level);
    v("visitedObjects", 0x57, h.visitedObjects);
    v("unk7f", 0x7f, h.unk7f);
    v("levelSeed", 0x8f, h.levelSeed);
    v("unk90", 0x90, h.unk90);
    v("armyTypes", 0x91, h.armyTypes);
    v("armyCounts", 0xad, h.armyCounts);
    v("secSkill", 0xc9, h.secSkill);
    v("secSkillPosition", 0xe5, h.secSkillPosition);
    v("secSkillCount", 0x101, h.secSkillCount);
    v("flags", 0x105, h.flags);
    v("aiExperienceEffectiveness", 0x109, h.aiExperienceEffectiveness);
    v("dimDoorCastCount", 0x10d, h.dimDoorCastCount);
    v("disguisePower", 0x10e, h.disguisePower);
    v("flyPower", 0x112, h.flyPower);
    v("waterwalkPower", 0x116, h.waterwalkPower);
    v("moraleBonus", 0x11a, h.moraleBonus);
    v("luckBonus", 0x11b, h.luckBonus);
    v("isSleeping", 0x11c, h.isSleeping);
    v("unk11d", 0x11d, h.unk11d);
    v("visitedTowns", 0x121, h.visitedTowns);
    v("visionPower", 0x129, h.visionPower);
    v("bodyArtifacts", 0x12d, h.bodyArtifacts);
    v("blockedSlots", 0x1c5, h.blockedSlots);
    v("backpack", 0x1d4, h.backpack);
    v("backpackCount", 0x3d4, h.backpackCount);
    v("isFemale", 0x3d5, h.isFemale);
    v("customBio", 0x3d9, h.customBio);
    v("learnedSpells", 0x3ea, h.learnedSpells);
    v("availableSpells", 0x430, h.availableSpells);
    v("primarySkill", 0x476, h.primarySkill);
    v("aiAggressiveness", 0x47a, h.aiAggressiveness);
    v("aiSpellPowerEffectiveness", 0x47e, h.aiSpellPowerEffectiveness);
    v("aiSpellLengthEffectiveness", 0x482, h.aiSpellLengthEffectiveness);
    v("aiKnowledgeEffectiveness", 0x486, h.aiKnowledgeEffectiveness);
    v("aiDoubleSpellPointsEffectiveness", 0x48a, h.aiDoubleSpellPointsEffectiveness);
    v("aiExtraSpellPointsEffectiveness", 0x48e, h.aiExtraSpellPointsEffectiveness);
}

constexpr int kSpellbookSlot = 17;
constexpr int kCatapultSlot = 16;
constexpr int kMisc5Slot = 18;          // the fifth misc slot (SoD)
constexpr int32_t kSoDMap = 2;          // HeroWorld::mapKind: 0 RoE, 1 AB, 2 SoD
constexpr int8_t kMineLighthouse = 100;  // HeroWorld::Mine::type of a lighthouse

using A = content::ArtifactId;
using content::Raw;
constexpr int kSpellbook = Raw(A::Spellbook), kSpellScroll = Raw(A::SpellScroll), kCatapult = Raw(A::Catapult),
              kBallistaArtifact = Raw(A::Ballista), kFirstAidTentArtifact = Raw(A::FirstAidTent),
              kEquestriansGloves = Raw(A::EquestriansGloves),
              kNecklaceOfOceanGuidance = Raw(A::NecklaceOfOceanGuidance),
              kBootsOfSpeed = Raw(A::BootsOfSpeed), kSeaCaptainsHat = Raw(A::SeaCaptainsHat),
              kTitansThunder = Raw(A::TitansThunder);
constexpr int32_t kBallista = Raw(content::CreatureId::Ballista),
                  kFirstAidTent = Raw(content::CreatureId::FirstAidTent),
                  kAirElemental = Raw(content::CreatureId::AirElemental),
                  kWaterElemental = Raw(content::CreatureId::WaterElemental);
constexpr int kLogistics = Raw(content::SecondarySkill::Logistics),
              kNavigation = Raw(content::SecondarySkill::Navigation);
constexpr int kExpert = Raw(content::SecondarySkillLevel::Expert);
constexpr int kKnowledge = Raw(content::PrimarySkill::Knowledge);
constexpr int32_t kSkillSpecialty = Raw(content::SpecialtyType::Skill),
                  kCreatureSpecialty = Raw(content::SpecialtyType::CreatureLevel);
constexpr int kSolmyr = Raw(content::HeroId::Solmyr), kYog = Raw(content::HeroId::Yog);
constexpr int kCastleTown = Raw(content::TownType::Castle);

// The nibble table 0x67729c (0x6762bc) that bitset::count uses: the number of set bits.
int BitCount(uint32_t m) {
    int n = 0;
    for (; m != 0; m >>= 4) {
        static const int8_t kNibble[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
        n += kNibble[m & 0xf];
    }
    return n;
}

const ArtifactInfo& Art(const HeroTables& t, int artifact) { return (*t.artifacts)[size_t(artifact)]; }

bool InCombination(const CombinationArtifact& c, int part) { return (c.parts[part >> 5] >> (part & 31)) & 1; }

// Body slots of mask m that hold an artifact.
uint32_t OccupiedSlots(const HeroState& h, uint32_t m) {
    uint32_t n = 0;
    for (int k = 0; k < kArtifactSlotCount; ++k)
        if (((m >> k) & 1) && h.bodyArtifacts[k].id != -1) ++n;
    return n;
}

// One slot of canEquipArtifactInEmptySlot. The compares are unsigned (JNC): a negative "free" count passes.
bool FitsSlot(const HeroState& h, int artifact, int slot, const HeroTables& t) {
    if (h.bodyArtifacts[slot].id != -1) return false;
    const ArtifactInfo& art = Art(t, artifact);
    if (!((kArtifactSlotMasks[art.position] >> slot) & 1)) return false;
    const int32_t slotPos = (*t.artifactSlots)[size_t(slot)].position;
    const uint32_t blocked = h.blockedSlots[slotPos];
    if (blocked > 0) {
        const uint32_t m = kArtifactSlotMasks[slotPos];
        if (m == 0) return false;
        const uint32_t n = uint32_t(BitCount(m));
        if (blocked >= n) return false;
        if (blocked >= n - OccupiedSlots(h, m)) return false;
    }
    if (art.comboIndex == -1) return true;
    // A combination artifact: every part except the first one of its own position needs a free unblocked slot.
    uint32_t local[kArtifactPositionCount];
    for (int p = 0; p < kArtifactPositionCount; ++p) local[p] = h.blockedSlots[p];
    const CombinationArtifact& combo = t.combinations[art.comboIndex];
    bool first = false;
    for (int part = 0; part < kArtifactCount; ++part) {
        if (!InCombination(combo, part)) continue;
        const int32_t pos = Art(t, part).position;
        if (pos == art.position && !first) {
            first = true;
            continue;
        }
        const uint32_t m = kArtifactSlotMasks[pos];
        if (m == 0) return false;
        const uint32_t n = uint32_t(BitCount(m));
        if (local[pos] >= n) return false;
        const uint32_t taken = (art.position == pos ? 1u : 0u) + OccupiedSlots(h, m);
        if (local[pos] >= n - taken) return false;
        ++local[pos];
    }
    return true;
}

}  // namespace

namespace {
struct LookEntry {
    const HeroLook* owner;
    std::function<void(const HeroState&)> look;
};
std::vector<LookEntry>& Looks() {
    static std::vector<LookEntry> looks;
    return looks;
}
constexpr int kScouting = content::Raw(content::SecondarySkill::Scouting);
constexpr int32_t kSpeculum = content::Raw(content::ArtifactId::Speculum);
constexpr int32_t kSpyglass = content::Raw(content::ArtifactId::Spyglass);
}  // namespace

HeroLook::HeroLook(std::function<void(const HeroState&)> look) { Looks().push_back({this, std::move(look)}); }
HeroLook::~HeroLook() {
    std::vector<LookEntry>& all = Looks();
    all.erase(std::remove_if(all.begin(), all.end(), [this](const LookEntry& e) { return e.owner == this; }), all.end());
}

void HeroLooks(const HeroState& h) {
    constexpr int kSideLimit = 0x100, kLevelLimit = 3;  // as unsigned words
    if (!mod::HdMapRules() || Looks().empty() || h.owner < 0 || h.owner >= kPlayerCount) return;
    if (uint16_t(h.x) >= kSideLimit || uint16_t(h.y) >= kSideLimit || uint16_t(h.z) >= kLevelLimit) return;
    Looks().back().look(h);
}

void LookThrough(const HeroState& h, int32_t artifact) {
    if (artifact == kSpeculum || artifact == kSpyglass) HeroLooks(h);
}

static bool PutOnArtifact(HeroState& h, const HeroArtifact& art, int slot, const HeroTables& t, const HeroWorld& w);

bool EquipArtifact(HeroState& h, const HeroArtifact& art, int slot, const HeroTables& t, const HeroWorld& w) {
    const bool worn = PutOnArtifact(h, art, slot, t, w);
    if (worn) LookThrough(h, art.id);
    return worn;
}

// hero::equipArtifact(art, slot): slot -1 takes the first slot that fits.
static bool PutOnArtifact(HeroState& h, const HeroArtifact& art, int slot, const HeroTables& t, const HeroWorld& w) {
    if (slot == -1) {
        for (slot = 0; slot < kArtifactSlotCount; ++slot)
            if (CanPlaceArtifact(h, art.id, slot, t, w)) break;
        if (slot == kArtifactSlotCount) return false;
    } else if (!CanPlaceArtifact(h, art.id, slot, t, w)) {
        return false;
    }
    // SoD_SP (LoHook 0x4e2ccb, handler 0x10015660): the head (0) and slot 3 keep their second dword (only the id).
    if (mod::SodSpArtifactSlotKeepsExtra(slot, h.bodyArtifacts[slot].extra, art.extra))
        h.bodyArtifacts[slot].id = art.id;
    else
        h.bodyArtifacts[slot] = art;
    if (art.id == kTitansThunder && h.bodyArtifacts[kSpellbookSlot].id == -1)  // Titan's Thunder brings a spellbook
        EquipArtifact(h, HeroArtifact{kSpellbook, -1}, kSpellbookSlot, t, w);
    const ArtifactInfo& info = Art(t, art.id);
    const HeroConstants& c = *t.constants;
    bool spells = false;  // the stack byte [EBP+0xf] (the slot argument's top byte)
    if (info.comboIndex != -1) {
        const CombinationArtifact& combo = t.combinations[info.comboIndex];
        bool first = false;
        for (int part = 0; part < kArtifactCount; ++part) {
            if (!InCombination(combo, part)) continue;
            for (int k = 0; k < kPrimarySkillCount; ++k)  // SoD_SP's FixPrimaryOverflow: 0x4e2d73
                h.primarySkill[k] = mod::AddPrimary(h.primarySkill[k], int8_t(c.artifactPrimary[part][k]));
            if (!spells) spells = Art(t, part).grantsSpells != 0;
            const int32_t pos = Art(t, part).position;
            if (pos == info.position && !first)
                first = true;
            else
                ++h.blockedSlots[pos];
        }
    }
    for (int k = 0; k < kPrimarySkillCount; ++k)  // SoD_SP's FixPrimaryOverflow: 0x4e2dfe
        h.primarySkill[k] = mod::AddPrimary(h.primarySkill[k], int8_t(c.artifactPrimary[art.id][k]));
    if (spells || info.grantsSpells) UpdateAvailableSpells(h, t);
    return true;
}

// hero::removeBackpackArtifact 0x4e2fc0 (0x4e2cc0).
void RemoveBackpackArtifact(HeroState& h, int16_t index) {
    if (h.backpack[index].id == -1) return;
    int last = kBackpackSize - 1;
    while (last >= 0 && h.backpack[last].id == -1) --last;
    int i = index;
    for (; i < last; ++i) h.backpack[i] = h.backpack[i + 1];
    h.backpack[i].id = -1;  // the subtype stays
    --h.backpackCount;
}

// hero::getIntelligencePower 0x4e4b20 (0x4e4800).
std::optional<double> IntelligencePower(const HeroState& h, const HeroTables& t) {
    const int8_t level = h.secSkill[kIntelligenceSkill];
    float f = t.constants->intelligence[level + 128];
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= t.specialties->size()) return std::nullopt;
        const HeroSpecialty& sp = (*t.specialties)[size_t(h.id)];
        if (sp.type == kSkillSpecialty && sp.bonusId == kIntelligenceSkill)  // the Intelligence specialty
            f = float((double(float(h.level)) * double(kLogisticsPerLevel) + double(kOne)) * double(f));
    }
    return double(f) + double(kOne);  // returned on the x87 stack, not rounded to a float
}


const std::vector<HeroField>& HeroFields() {
    static const std::vector<HeroField> fields = [] {
        std::vector<HeroField> v;
        HeroState h;
        VisitFields(h, [&](const char* name, uint32_t offset, const auto& f) { v.push_back({name, offset, uint32_t(sizeof f)}); });
        return v;
    }();
    return fields;
}

void HeroToBytes(const HeroState& h, uint8_t* out) {
    VisitFields(h, [&](const char*, uint32_t offset, const auto& f) { std::memcpy(out + offset, &f, sizeof f); });
}

void HeroFromBytes(const uint8_t* in, HeroState& h) {
    VisitFields(h, [&](const char*, uint32_t offset, auto& f) { std::memcpy(&f, in + offset, sizeof f); });
}

namespace {
struct HeroByteRef {
    size_t hero;
    uint32_t at;
};
std::optional<HeroByteRef> HeroByteAt(const std::vector<HeroState>& heroes, const HeroState& h, int64_t off) {
    const int64_t base = int64_t(&h - heroes.data());
    if (base < 0 || size_t(base) >= heroes.size()) return std::nullopt;
    const int64_t size = int64_t(kHeroStateSize);
    const int64_t total = base * size + off;
    if (total < 0 || total >= int64_t(heroes.size()) * size) return std::nullopt;
    const HeroByteRef r{size_t(total / size), uint32_t(total % size)};
    constexpr uint32_t kBiographyBytes = 16;  // VC6 std::string
    if (r.at >= kHeroBiographyOffset && r.at < kHeroBiographyOffset + kBiographyBytes) return std::nullopt;
    return r;
}
}  // namespace

std::optional<uint8_t> HeroRecordByte(const std::vector<HeroState>& heroes, const HeroState& h, int64_t off) {
    const std::optional<HeroByteRef> r = HeroByteAt(heroes, h, off);
    if (!r) return std::nullopt;
    std::array<uint8_t, kHeroStateSize> raw{};
    HeroToBytes(heroes[r->hero], raw.data());
    return raw[r->at];
}

bool SetHeroRecordByte(std::vector<HeroState>& heroes, const HeroState& h, int64_t off, uint8_t v) {
    const std::optional<HeroByteRef> r = HeroByteAt(heroes, h, off);
    if (!r) return false;
    std::array<uint8_t, kHeroStateSize> raw{};
    HeroToBytes(heroes[r->hero], raw.data());
    raw[r->at] = v;
    HeroFromBytes(raw.data(), heroes[r->hero]);
    return true;
}

bool GiveSecondarySkillRaw(std::vector<HeroState>& heroes, const HeroState& h, int32_t skill, int32_t levels) {
    constexpr int64_t kLevels = 0xc9, kOrder = 0xe5, kCount = 0x101;
    constexpr int kCountBytes = int(sizeof(int32_t)), kByteBits = 8;
    constexpr int8_t kTopLevel = 3;  // expert
    const int64_t at = kLevels + skill;
    const auto count = [&]() -> std::optional<int32_t> {
        uint32_t v = 0;
        for (int k = 0; k < kCountBytes; ++k) {
            const std::optional<uint8_t> b = HeroRecordByte(heroes, h, kCount + k);
            if (!b) return std::nullopt;
            v |= uint32_t(*b) << (kByteBits * k);
        }
        return int32_t(v);
    };
    const std::optional<uint8_t> level = HeroRecordByte(heroes, h, at);
    if (!level) return false;
    if (int8_t(*level) > 0) {
        if (!SetHeroRecordByte(heroes, h, at, uint8_t(*level + uint8_t(levels)))) return false;
    } else {
        const std::optional<int32_t> n = count();
        if (!n) return false;
        if (*n < kMaxSecondarySkills) {
            if (!SetHeroRecordByte(heroes, h, at, uint8_t(levels))) return false;
            const std::optional<uint8_t> low = HeroRecordByte(heroes, h, kCount);
            if (!low || !SetHeroRecordByte(heroes, h, kOrder + skill, uint8_t(*low + 1))) return false;
            const std::optional<int32_t> n2 = count();
            if (!n2) return false;
            for (int k = 0; k < kCountBytes; ++k)
                if (!SetHeroRecordByte(heroes, h, kCount + k, uint8_t(uint32_t(*n2 + 1) >> (kByteBits * k)))) return false;
        }
    }
    const std::optional<uint8_t> now = HeroRecordByte(heroes, h, at);
    if (!now) return false;
    if (int8_t(*now) > kTopLevel && !SetHeroRecordByte(heroes, h, at, uint8_t(kTopLevel))) return false;
    return true;
}

namespace {

// The bytes from +0x23 up to the first NUL before the biography; known = a NUL was found.
std::string NameBytes(const HeroState& h, bool& known) {
    known = true;
    if (const void* end = std::memchr(h.name, 0, sizeof h.name)) return std::string(h.name, static_cast<const char*>(end));
    std::array<uint8_t, kHeroStateSize> b{};
    HeroToBytes(h, b.data());
    for (size_t k = kHeroNameOffset; k < kHeroBiographyOffset; ++k)
        if (b[k] == 0) return std::string(reinterpret_cast<const char*>(b.data() + kHeroNameOffset), k - kHeroNameOffset);
    known = false;
    return std::string(reinterpret_cast<const char*>(b.data() + kHeroNameOffset), kHeroBiographyOffset - kHeroNameOffset);
}

}  // namespace

std::optional<std::string> HeroNameAsRead(const HeroState& h) {
    bool known = false;
    std::string s = NameBytes(h, known);
    if (!known) return std::nullopt;
    return s;
}

std::string HeroNameText(const HeroState& h) {
    bool known = false;
    return NameBytes(h, known);
}

HeroExeData HeroExeData::Rus() {
    HeroExeData d;
    d.intelligence = 0x63da68;
    d.logistics = 0x63da48;
    d.artifactPrimary = 0x63d738;
    d.creatureUpgrades = 0x6737d4;
    d.terrainCost = 0x63d4f0;
    d.masteryMoveCost = 0x6768cc;
    return d;
}

bool LoadHeroConstants(const res::ExeImage& exe, const HeroExeData& data, HeroConstants& out) {
    const uint8_t* intel = exe.At(data.intelligence - 128 * 4, kSignedByteWindow * 4);
    const uint8_t* logi = exe.At(data.logistics - 128 * 4, kSignedByteWindow * 4);
    const uint8_t* prim = exe.At(data.artifactPrimary, sizeof out.artifactPrimary);
    const uint8_t* up = exe.At(data.creatureUpgrades, sizeof out.creatureUpgrades);
    const uint8_t* terrain = exe.At(data.terrainCost - HeroConstants::kTerrainCostWindow * 4, sizeof out.terrainCost);
    const uint8_t* mastery = exe.At(data.masteryMoveCost - 128 * 4, sizeof out.masteryMoveCost);
    if (!intel || !logi || !prim || !up || !terrain || !mastery) return false;
    std::memcpy(out.terrainCost, terrain, sizeof out.terrainCost);
    std::memcpy(out.masteryMoveCost, mastery, sizeof out.masteryMoveCost);
    std::memcpy(out.intelligence, intel, sizeof out.intelligence);
    std::memcpy(out.logistics, logi, sizeof out.logistics);
    std::memcpy(out.artifactPrimary, prim, sizeof out.artifactPrimary);
    std::memcpy(out.creatureUpgrades, up, sizeof out.creatureUpgrades);
    return true;
}

int LearnSecondarySkill(HeroState& h, int skill, int increase) {
    int8_t& level = h.secSkill[skill];
    const int old = level;
    if (level > 0) {
        level = int8_t(uint8_t(level) + uint8_t(increase));
    } else if (h.secSkillCount < kMaxSecondarySkills) {
        level = int8_t(increase);
        h.secSkillPosition[skill] = int8_t(uint8_t(h.secSkillCount) + 1);
        ++h.secSkillCount;
    }
    if (level > kExpert) level = kExpert;
    if (skill == kScouting && level > old) HeroLooks(h);
    return level - old;
}

void InitializeHero(HeroState& h, int16_t id, const HeroTables& t, Random& rng) {
    const HeroInfo& info = (*t.heroes)[size_t(id)];
    h.x = h.y = h.z = -1;
    h.isVisible = 0;
    h.objectTypeUnder = 0;
    h.objectBelowFlag = 0;
    h.objectBelowSetup = 0;
    std::memset(h.learnedSpells, 0, sizeof h.learnedSpells);
    std::memset(h.availableSpells, 0, sizeof h.availableSpells);
    for (HeroArtifact& a : h.bodyArtifacts) a = HeroArtifact{};
    std::memset(h.blockedSlots, 0, sizeof h.blockedSlots);
    for (HeroArtifact& a : h.backpack) a = HeroArtifact{};
    h.backpackCount = 0;
    std::memset(h.secSkill, 0, sizeof h.secSkill);
    std::memset(h.secSkillPosition, 0, sizeof h.secSkillPosition);
    h.patrolY = 0xff;
    h.patrolX = 0xff;
    h.id = id;
    h.picture = uint8_t(id);
    h.isFemale = info.female;
    h.visitedTowns[0] = h.visitedTowns[1] = 0;
    h.owner = -1;
    h.unk47 = 2;
    // strncpy(name, info.name, 13), then name[12] = 0.
    const char* src = info.name.c_str();
    const size_t len = strnlen(src, sizeof h.name);
    for (size_t k = 0; k < sizeof h.name; ++k) h.name[k] = k < len ? src[k] : '\0';
    h.name[kHeroNameSize - 1] = '\0';
    h.heroClass = info.heroClass;
    h.secSkillCount = 0;
    const HeroClassInfo& cls = (*t.classes)[size_t(h.heroClass)];
    for (int k = 0; k < kPrimarySkillCount; ++k) h.primarySkill[k] = int8_t(cls.primaryStart[k]);
    for (int k = 0; k < kHeroStartingSkills; ++k)
        if (info.skill[k][0] != -1) LearnSecondarySkill(h, info.skill[k][0], info.skill[k][1]);
    if (info.hasSpellbook) h.bodyArtifacts[kSpellbookSlot].id = kSpellbook;  // only the id: the second dword stays -1
    if (info.startingSpell != -1) {
        h.learnedSpells[info.startingSpell] = 1;
        h.availableSpells[info.startingSpell] = 1;
    }
    // x87 at 53 bits: FILD/FSTP float, FMUL float, FSTP float [EBP-4]; then FILD/FSTP float, FDIV, FSTP float.
    const int r1 = rng.Range(75, 100);
    const float scaled = float(double(float(r1)) * double(cls.aggression));
    const int r2 = rng.Range(100, 125);
    h.aiAggressiveness = float(double(scaled) / double(float(r2)));
    h.bodyArtifacts[kCatapultSlot].id = kCatapult;  // only the id
    for (int32_t& type : h.armyTypes) type = -1;  // the counts stay
    h.destY = -1;
    h.destX = -1;
    h.level = 1;
    // Spell points: Knowledge (1..99) * 10 * (1 + Intelligence), the Intelligence specialty multiplies by 1.05.
    const int8_t knowledge = h.primarySkill[kKnowledge];
    const int k = knowledge > 99 ? 99 : (knowledge > 0 ? knowledge : 1);
    const int8_t intelligence = h.secSkill[kIntelligenceSkill];
    float factor = t.constants->intelligence[intelligence + 128];
    if (intelligence > 0) {
        const HeroSpecialty& spec = (*t.specialties)[size_t(h.id)];
        if (spec.type == kSkillSpecialty && spec.bonusId == kIntelligenceSkill)
            factor = float(double(factor) * double(kIntelligenceSpecialty));
    }
    h.spellPoints = int16_t(Ftol((double(factor) + double(kOne)) * double(float(k * 10))));
    h.maxMovement = 0;
    h.movement = 0;
    h.flyPower = -1;
    h.waterwalkPower = -1;
    h.disguisePower = -1;
    h.dimDoorCastCount = 0;
    h.visionPower = -1;
    h.customBio = 0;
    h.biography.clear();  // = the global empty string 0x691260 (0x690280)
    h.isSleeping = 0;
    h.unk48 = 2;
    h.flags = 0;
    std::memset(h.visitedObjects, 0, sizeof h.visitedObjects);
    std::memset(h.unk7f, 0, sizeof h.unk7f);
    h.moraleBonus = 0;
    h.luckBonus = 0;
}

int32_t CreatureTypeCount(const HeroState& h, int32_t type) {
    int32_t count = 0;
    for (int slot = 0; slot < kArmySlotCount; ++slot)
        if (h.armyTypes[slot] == type && h.armyCounts[slot] > 0) ++count;
    return count;
}

void UpgradeCreatures(HeroState& h, int32_t from, int32_t to) {
    for (int slot = 0; slot < kArmySlotCount; ++slot)
        if (h.armyTypes[slot] == from) h.armyTypes[slot] = to;
}

bool WearsArtifact(const HeroArtifact* body, size_t slots, int artifact, const HeroTables& t) {
    if (artifact == kSpellbook) return body[kSpellbookSlot].id == kSpellbook;
    for (size_t k = 0; k < slots; ++k)
        if (body[k].id == artifact) return true;
    const int32_t combo = Art(t, artifact).partOfCombo;
    if (combo == -1) return false;
    return WearsArtifact(body, slots, t.combinations[combo].id, t);
}

bool WearsArtifact(const HeroState& h, int artifact, const HeroTables& t) {
    return WearsArtifact(h.bodyArtifacts, std::size(h.bodyArtifacts), artifact, t);
}

bool CanPlaceArtifact(const HeroState& h, int artifact, int slot, const HeroTables& t, const HeroWorld& w) {
    if (!w.rus && w.mapKind < kSoDMap && slot == kMisc5Slot) return false;  // ENG: no fifth misc slot on RoE/AB maps
    int count = 1;
    if (slot == -1) {
        slot = 0;
        count = kArtifactSlotCount;
    }
    for (;; ++slot) {
        if (FitsSlot(h, artifact, slot, t)) return true;
        if (--count == 0) return false;
    }
}

namespace {
constexpr int64_t kAvailableSpellsOffset = 0x430;  // hero::m_availableSpells

// Whether the port models the scroll spell byte at +off: in the contiguous records when the hero is in them (not a
// biography's std::string), else (a stand-alone hero) inside its own record but its biography.
bool ScrollSpellByteModelled(const HeroState& h, const HeroTables& t, int64_t off) {
    const bool inRecords = t.records && &h >= t.records->data() && &h < t.records->data() + t.records->size();
    if (inRecords) return HeroRecordByte(*t.records, h, off).has_value();
    if (off < 0 || off >= int64_t(kHeroStateSize)) return false;
    return off < int64_t(kHeroBiographyOffset) || off >= int64_t(kHeroBiographyOffset + kHeroBiographySize);
}

// A scroll spell's byte at +off: through the contiguous records when the hero is in them, else (a stand-alone hero)
// only inside its own record, as the original's write lands there (e.g. spell -1: +0x42f, learnedSpells[69]).
bool SetScrollSpellByte(HeroState& h, const HeroTables& t, int64_t off) {
    if (t.records && SetHeroRecordByte(*t.records, h, off, 1)) return true;
    // Outside the contiguous records: the game object's byte there (m_heroes at kGameHeroes).
    if (t.records && t.gameByte) {
        const int64_t base = int64_t(&h - t.records->data());
        if (base >= 0 && size_t(base) < t.records->size()) {
            const int64_t size = int64_t(kHeroStateSize);
            const int64_t at = base * size + off;
            if (at < 0 || at >= int64_t(t.records->size()) * size) return t.gameByte(int64_t(kGameHeroes) + at, 1);
        }
    }
    if (!ScrollSpellByteModelled(h, t, off)) return false;
    std::array<uint8_t, kHeroStateSize> raw{};
    HeroToBytes(h, raw.data());
    raw[size_t(off)] = 1;
    HeroFromBytes(raw.data(), h);
    return true;
}
}  // namespace

bool ScrollSpellModelled(const HeroState& h, const HeroTables& t, int32_t spell) {
    return (spell >= 0 && spell < kHeroSpellCount) || ScrollSpellByteModelled(h, t, kAvailableSpellsOffset + spell);
}

void UpdateAvailableSpells(HeroState& h, const HeroTables& t) {
    std::memcpy(h.availableSpells, h.learnedSpells, sizeof h.availableSpells);
    auto grant = [&](int artifact) {
        const SpellSet s = ArtifactSpells(artifact, *t.spells);
        for (int i = 0; i < kHeroSpellCount; ++i) h.availableSpells[i] = (h.availableSpells[i] != 0 || s[size_t(i)]) ? 1 : 0;
    };
    for (const HeroArtifact& a : h.bodyArtifacts) {
        if (a.id == -1) continue;
        if (a.id == kSpellScroll) {
            // m_availableSpells[artifact.extra] = 1, unchecked: a hacked scroll's spell past 0..69 writes the byte at
            // +0x430 + spell of the contiguous records (ADV-F09); outside them (or without them) the port refuses.
            if (a.extra >= 0 && a.extra < kHeroSpellCount)
                h.availableSpells[a.extra] = 1;
            else if (!SetScrollSpellByte(h, t, kAvailableSpellsOffset + int64_t(a.extra)))
                refusal::Note(__FILE__, __LINE__);
            continue;
        }
        const ArtifactInfo& info = Art(t, a.id);
        if (info.grantsSpells) grant(a.id);
        if (info.comboIndex == -1) continue;
        const CombinationArtifact& combo = t.combinations[info.comboIndex];
        for (int part = 0; part < kArtifactCount; ++part)
            if (InCombination(combo, part) && Art(t, part).grantsSpells) grant(part);
    }
}

GiveArtifactResult GiveArtifact(HeroState& h, const HeroArtifact& art, const HeroTables& t, const HeroWorld& w) {
    const bool player = h.owner >= 0 && h.owner < kPlayerCount;
    GiveArtifactResult result;
    if (EquipArtifact(h, art, -1, t, w)) {
        if ((w.rus || w.mapKind >= kSoDMap) && Art(t, art.id).partOfCombo != -1 && player)
            return GiveArtifactResult::NotModelled;
        result = GiveArtifactResult::Body;
    } else {
        const int added = AddToBackpack(h, art);
        if (added == 0) return GiveArtifactResult::None;
        if (added < 0) return GiveArtifactResult::NotModelled;
        result = GiveArtifactResult::Backpack;
    }
    if (Art(t, art.id).comboIndex != -1 && player) return GiveArtifactResult::NotModelled;
    return result;
}

int32_t CreatureUpgrade(int32_t creature, const HeroTables& t) {
    const CreatureInfo& c = (*t.creatures)[size_t(creature)];
    if (c.town == -1) return -1;
    const int32_t* table = t.constants->creatureUpgrades;
    int32_t level = c.level;
    if (creature != table[c.town * kTownCreatureCount + c.level]) {
        level = c.level + kDwellingLevelCount;
        if (creature != table[c.town * kTownCreatureCount + level]) return -1;
    }
    if (level < 0 || level >= kDwellingLevelCount) return -1;
    return table[c.town * kTownCreatureCount + level + kDwellingLevelCount];
}

std::optional<int32_t> SeaMovement(const MovementTable& mv, int32_t navigation) {
    if (navigation >= 0 && navigation < 4) return mv.sea[navigation];
    if (navigation >= -21 && navigation < 0) return mv.land[21 + navigation];
    if (navigation == -22) return mv.bonus[4];                     // the stables, 0x698ae4
    if (navigation >= 4 && navigation < 8) return mv.bonus[navigation - 4];
    if (navigation == 8) return mv.bonus[5];                       // the lighthouse
    return std::nullopt;
}

std::optional<int32_t> CalcMaxMovement(const HeroState& h, const HeroTables& t, const HeroWorld& w) {
    if (h.flags & kHeroFlagSpeedCheat) return 1000000;
    const MovementTable& mv = *t.movement;
    // The specialty is read only where the original reads it (a creature in the army, a skill level above 0).
    auto spec = [&]() -> const HeroSpecialty& { return (*t.specialties)[size_t(h.id)]; };
    uint32_t total;  // 32-bit wrapping arithmetic as in the original
    if ((h.flags >> kHeroInBoatBit) & 1) {
        // In a boat.
        const int8_t navigation = h.secSkill[kNavigation];
        const std::optional<int32_t> sea = SeaMovement(mv, navigation);
        if (!sea) return std::nullopt;
        uint32_t base = uint32_t(*sea);
        if (navigation > 0 && spec().type == kSkillSpecialty && spec().bonusId == kNavigation)
            base += uint32_t(int32_t(uint32_t(int32_t(h.level)) * uint32_t(mv.sea[0])) / 20);
        total = base;
        if (h.owner != -1) {
            // Inlined here: game::mineTypesOwned GOG 0x4bae70 (owner, 100): the owner's lighthouses.
            uint32_t lighthouses = 0;
            for (const HeroWorld::Mine& m : w.mines)
                if (m.owner == h.owner && m.type == kMineLighthouse) ++lighthouses;
            total = lighthouses * uint32_t(mv.bonus[5]) + base;
        }
        // getMobility inlines isWieldingArtifact for these ids (other than 0: the same result).
        if (WearsArtifact(h, kSeaCaptainsHat, t)) total += uint32_t(mv.bonus[5]);
        // Every Castle with a lighthouse, of any owner; SoD_SP's MovementBugs (LoHook 0x4e4d40): only the hero's
        // owner's.
        for (const HeroWorld::Town& town : w.towns)
            if (town.type == kCastleTown && mod::LighthouseCounts(town.owner, h.owner) &&
                ((town.built[0] & kLighthouseMask[0]) | (town.built[1] & kLighthouseMask[1])) != 0)
                total += uint32_t(mv.bonus[5]);
        if (WearsArtifact(h, kNecklaceOfOceanGuidance, t)) total += uint32_t(mv.bonus[2]);
    } else {
        int32_t slowest = 20;
        for (const int32_t type : h.armyTypes) {
            if (type == -1) continue;
            // akCreatureTypeTraits[type].speed (+0x50) unchecked: a type past the table reads the exe's data there
            // (CreatureRowAt); unknown memory: not reproduced.
            int32_t speed = 0;
            if (type >= 0 && size_t(type) < t.creatures->size()) {
                speed = (*t.creatures)[size_t(type)].speed;
            } else {
                const std::optional<int32_t> row = CreatureRowI32(t, type, 0x50);
                if (!row) return std::nullopt;
                speed = *row;
            }
            if (spec().type == kCreatureSpecialty) {  // +1 to the creature and its upgrade
                const int32_t bonus = spec().bonusId;
                if (type == bonus) {
                    ++speed;
                } else if (bonus != kBallista) {
                    const int32_t up =
                        w.mapKind == 0 && bonus >= kAirElemental && bonus <= kWaterElemental ? -1
                                                                                               : CreatureUpgrade(bonus, t);
                    if (type == up) ++speed;
                }
            }
            if (speed < slowest) slowest = speed;
        }
        if (slowest < 0) return std::nullopt;
        const int8_t logistics = h.secSkill[kLogistics];
        float factor = t.constants->logistics[logistics + 128];
        if (logistics > 0 && spec().type == kSkillSpecialty && spec().bonusId == kLogistics)
            factor = float((double(float(h.level)) * double(kLogisticsPerLevel) + double(kOne)) * double(factor));
        total = uint32_t(Ftol((double(factor) + double(kOne)) * double(float(mv.land[slowest]))));
        if (WearsArtifact(h, kBootsOfSpeed, t)) total += uint32_t(mv.bonus[1]);
        if (WearsArtifact(h, kEquestriansGloves, t)) total += uint32_t(mv.bonus[0]);
        if (h.flags & kHeroFlagStables) total += uint32_t(mv.bonus[4]);
    }
    // Computer players 0..5 (sic) above difficulty 2.
    if (h.owner >= 0 && h.owner < 6 && !w.players[size_t(h.owner)].isHuman && w.difficulty > 2) {
        // Inlined here: game::isHuman GOG 0x4ce940 (the owner is 0..5 here)
        total += 75;
        if (w.players[size_t(h.owner)].aiType == 2) total += 50;
    }
    return int32_t(total);
}

bool SetRandomHeroArmies(HeroState& h, int hero, bool oneUnit, const HeroTables& t, const HeroWorld& w, Random& rng) {
    const HeroInfo* info = &(*t.heroes)[size_t(hero)];
    if (w.campaign && hero == kSolmyr && w.bigCampaignIndex == 14 && w.campaignMapIndex != 0)
        info = &(*t.heroes)[kYog];
    for (int k = 0; k < kArmySlotCount; ++k) {
        h.armyTypes[k] = -1;
        h.armyCounts[k] = 0;
    }
    h.armyTypes[0] = info->armyType[0];
    h.armyCounts[0] = rng.Range(info->armyLow[0], info->armyHigh[0]);
    if (oneUnit) {
        h.armyCounts[0] = 1;
        return true;
    }
    int slot = 1;
    if (rng.Range(1, 100) <= 88) {
        const int32_t type = info->armyType[1];
        if (type == kBallista || type == kFirstAidTent) {  // a ballista or a first aid tent: the war machine artifact
            const HeroArtifact art{type == kBallista ? kBallistaArtifact : kFirstAidTentArtifact, -1};
            if (GiveArtifact(h, art, t, w) == GiveArtifactResult::NotModelled) return false;
        } else if (type != -1) {
            h.armyTypes[1] = type;
            h.armyCounts[1] = rng.Range(info->armyLow[1], info->armyHigh[1]);
            slot = 2;
        }
    }
    if (rng.Range(1, 100) <= 25) {
        const int32_t type = info->armyType[2];
        if (type != -1) {
            h.armyTypes[slot] = type;
            h.armyCounts[slot] = rng.Range(info->armyLow[2], info->armyHigh[2]);
        }
    }
    return true;
}

// game::giveArmy GOG 0x4ca340.
bool GiveArmy(uint8_t* army, size_t size, int32_t type, int32_t count, int32_t slot) {
    auto at = [&](uint64_t offset) -> int32_t* {
        return offset + 4 <= size ? reinterpret_cast<int32_t*>(army + offset) : nullptr;
    };
    auto get = [&](uint64_t offset) {
        int32_t v;
        std::memcpy(&v, army + offset, 4);
        return v;
    };
    auto put = [&](uint64_t offset, int32_t v) { std::memcpy(army + offset, &v, 4); };
    constexpr uint64_t kCounts = 0x1c;
    if (slot >= 0) {
        // m_armies[slot] then m_numTroops[slot]: both unchecked (the type's write may land in the counts first).
        const uint64_t t = uint64_t(slot) * 4, c = kCounts + uint64_t(slot) * 4;
        if (!at(t) || !at(c)) return false;
        put(t, type);
        put(c, count);
        return true;
    }
    if (size < 0x38) return false;
    for (uint64_t i = 0; i < kArmySlotCount; ++i)
        if (get(i * 4) == type) {
            put(kCounts + i * 4, int32_t(uint32_t(get(kCounts + i * 4)) + uint32_t(count)));
            return true;
        }
    for (uint64_t j = 0; j < kArmySlotCount; ++j)
        if (get(j * 4) < 0) {
            put(j * 4, type);
            put(kCounts + j * 4, count);
            return true;
        }
    return true;
}

}  // namespace h3::game
