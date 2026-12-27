#include "h3/game/hero_level.h"
#include "h3/av/game_sound.h"

#include <cstdio>
#include <cstring>

#include "h3/core/crt.h"
#include "h3/game/adventure_data.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"

namespace h3::game {

namespace {

using S = content::SecondarySkill;
using content::Raw;
constexpr int kPathfinding = Raw(S::Pathfinding), kArchery = Raw(S::Archery), kLogistics = Raw(S::Logistics),
              kScouting = Raw(S::Scouting), kDiplomacy = Raw(S::Diplomacy), kNavigation = Raw(S::Navigation),
              kLeadership = Raw(S::Leadership), kWisdom = Raw(S::Wisdom), kMysticism = Raw(S::Mysticism),
              kLuck = Raw(S::Luck), kBallistics = Raw(S::Ballistics), kEagleEye = Raw(S::EagleEye),
              kNecromancy = Raw(S::Necromancy), kEstates = Raw(S::Estates), kFireMagic = Raw(S::FireMagic),
              kAirMagic = Raw(S::AirMagic), kWaterMagic = Raw(S::WaterMagic), kEarthMagic = Raw(S::EarthMagic),
              kScholar = Raw(S::Scholar), kTactics = Raw(S::Tactics), kArtillery = Raw(S::Artillery),
              kLearning = Raw(S::Learning), kOffense = Raw(S::Offense), kArmorer = Raw(S::Armorer),
              kIntelligence = Raw(S::Intelligence), kSorcery = Raw(S::Sorcery), kResistance = Raw(S::Resistance),
              kFirstAid = Raw(S::FirstAid);
constexpr int kExpert = Raw(content::SecondarySkillLevel::Expert);
constexpr int kAttack = Raw(content::PrimarySkill::Attack), kSpellPower = Raw(content::PrimarySkill::SpellPower),
              kKnowledge = Raw(content::PrimarySkill::Knowledge);
using HC = content::HeroClass;
constexpr int32_t kCleric = Raw(HC::Cleric), kDruid = Raw(HC::Druid), kWizard = Raw(HC::Wizard),
                  kHeretic = Raw(HC::Heretic), kNecromancer = Raw(HC::Necromancer), kWarlock = Raw(HC::Warlock),
                  kBattleMage = Raw(HC::BattleMage), kWitch = Raw(HC::Witch);
constexpr int kBarbarian = Raw(HC::Barbarian);
constexpr int kBallista = Raw(content::ArtifactId::Ballista), kFirstAidTent = Raw(content::ArtifactId::FirstAidTent),
              kCatapult = Raw(content::ArtifactId::Catapult), kSpeculum = Raw(content::ArtifactId::Speculum),
              kSpyglass = Raw(content::ArtifactId::Spyglass);
constexpr int32_t kSkillSpecialty = Raw(content::SpecialtyType::Skill);
constexpr int kSolmyr = Raw(content::HeroId::Solmyr);
constexpr int kMaxGrowthSteps = 100000;  // LevelForExperience / ExperienceForLevel: beyond this the result is nullopt

bool IsSchool(int s) { return s >= kFireMagic && s <= kEarthMagic; }

const HeroClassInfo* ClassOf(const HeroState& h, const HeroTables& t) {
    if (h.heroClass < 0 || size_t(h.heroClass) >= t.classes->size()) return nullptr;
    return &(*t.classes)[size_t(h.heroClass)];
}

bool CampaignHero45(const HeroState& h, const HeroLevelWorld& w) {
    return w.world && w.world->campaign && w.world->bigCampaignIndex == 14 && h.id == kSolmyr;
}

// The thresholds past level 12: the step from level 11 to 12 grown by 1.2 (FILD, FMUL double, _ftol) per level.
int32_t GrowStep(int32_t step, const HeroLevelConstants& c) { return Ftol(double(step) * c.experienceGrowth); }

int16_t Threshold(const HeroLevelConstants& c, int level) { return c.experience[level - 1]; }

int32_t Clamp99(int8_t v, int32_t low) { return v > 99 ? 99 : (v > 0 ? v : low); }

}  // namespace

HeroLevelExeData HeroLevelExeData::Rus() {
    HeroLevelExeData d;
    d.experience = 0x678ca8;
    d.experienceGrowth = 0x639c00;
    d.scouting = 0x63d9b8;
    d.mysticism = 0x63d9a8;
    d.estates = 0x63d9f8;
    d.archeryValue = 0x63f370;
    d.estatesAiValue = 0x63f37c;
    d.pathfindingDivisor = 0x63f560;
    d.navigationDivisor = 0x639c20;
    d.schools = 0x678cdc;
    d.campaignBanned = 0x678cc0;
    d.productionHandicap = 0x6769b8;
    d.mineProduction = 0x676998;
    return d;
}

bool LoadCreatureWindow(const res::ExeImage& exe, const CreatureWindowExeData& data, std::vector<uint8_t>& out) {
    const uint32_t first = data.traits + uint32_t(kCreatureWindowFirst * kCreatureRecordSize);
    const size_t size = size_t(kCreatureWindowRows) * size_t(kCreatureRecordSize);
    const uint8_t* p = exe.At(first, size);
    if (!p) return false;
    out.assign(p, p + size);
    return true;
}

bool LoadCreatureWindowBelow(const res::ExeImage& exe, const CreatureWindowExeData& data, std::vector<uint8_t>& out) {
    const size_t size = size_t(kCreatureWindowBelowRows) * size_t(kCreatureRecordSize);
    const uint8_t* p = exe.At(data.traits - uint32_t(size), size);
    if (!p) return false;
    out.assign(p, p + size);
    return true;
}

const uint8_t* CreatureRowAt(const HeroTables& t, int32_t type) {
    if (t.creatures && type >= 0 && size_t(type) < t.creatures->size()) return nullptr;
    if (t.creatureWindowBelow && type < 0 && type >= -kCreatureWindowBelowRows &&
        t.creatureWindowBelow->size() == size_t(kCreatureWindowBelowRows) * size_t(kCreatureRecordSize))
        return t.creatureWindowBelow->data() + size_t(type + kCreatureWindowBelowRows) * size_t(kCreatureRecordSize);
    if (t.creatureWindow && type >= kCreatureWindowFirst) {
        const size_t at = size_t(type - kCreatureWindowFirst) * size_t(kCreatureRecordSize);
        if (at + size_t(kCreatureRecordSize) <= t.creatureWindow->size()) return t.creatureWindow->data() + at;
    }
    if (!t.exe || !t.creatureTraits) return nullptr;
    // akCreatureTypeTraits + type * 0x74 with the pointer arithmetic's 32-bit wrap.
    const uint32_t va = t.creatureTraits + uint32_t(type) * uint32_t(kCreatureRecordSize);
    // UI round 21: the static .data block around g_pointerSetSprites (rows 555..603; kCreatureStaticBefore / After).
    if (t.creatureStatic) {
        const uint32_t first = t.creatureStatic - kCreatureStaticBefore, end = t.creatureStatic + kCreatureStaticAfter;
        if (va >= first && va <= end - uint32_t(kCreatureRecordSize)) return t.exe->At(va, size_t(kCreatureRecordSize));
    }
    // UI round 22: advmgr.obj's DEF name tables (row -596; kAdvNameTablesSize).
    if (t.creatureAdvNames && va >= t.creatureAdvNames &&
        va <= t.creatureAdvNames + kAdvNameTablesSize - uint32_t(kCreatureRecordSize))
        return t.exe->At(va, size_t(kCreatureRecordSize));
    return t.exe->AtConstant(va, size_t(kCreatureRecordSize));
}

std::optional<int32_t> Generator1CreatureAt(const HeroTables* t, int32_t subtype) {
    if (subtype >= 0 && subtype < kDwellingSubtypeCount) return kDwellingCreatures[subtype];
    if (!t || !t->exe || !t->generator1Types) return std::nullopt;
    // g_creatureGenerator1Types + subtype * 4 with the pointer arithmetic's 32-bit wrap.
    const uint8_t* at = t->exe->AtReadOnly(t->generator1Types + uint32_t(subtype) * uint32_t(sizeof(int32_t)), sizeof(int32_t));
    if (!at) return std::nullopt;
    int32_t v;
    std::memcpy(&v, at, sizeof v);
    return v;
}

std::optional<CreatureInfo> CreatureInfoAt(const HeroTables& t, int32_t type) {
    if (!t.creatures) return std::nullopt;
    if (type >= 0 && size_t(type) < t.creatures->size()) return (*t.creatures)[size_t(type)];
    const uint8_t* row = CreatureRowAt(t, type);
    if (!row) return std::nullopt;
    int32_t f[kCreatureRecordSize / 4];
    std::memcpy(f, row, sizeof f);
    auto str = [&](int field) { return t.exe ? t.exe->CString(uint32_t(f[field])) : std::string(); };
    CreatureInfo c;
    c.town = f[0];
    c.level = f[1];
    c.soundName = str(2);
    c.defName = str(3);
    c.flags = uint32_t(f[4]);
    c.nameSingular = str(5);
    c.namePlural = str(6);
    c.description = str(7);
    for (int k = 0; k < kResourceCount; ++k) c.cost[k] = f[8 + k];
    c.fightValue = f[15];
    c.aiValue = f[16];
    c.grow = f[17];
    c.hordeGrow = f[18];
    c.hitPoints = f[19];
    c.speed = f[20];
    c.attack = f[21];
    c.defence = f[22];
    c.damageLow = f[23];
    c.damageHigh = f[24];
    c.shots = f[25];
    c.spellCharges = f[26];
    c.advMapLow = f[27];
    c.advMapHigh = f[28];
    return c;
}

std::optional<int32_t> CreatureRowI32(const HeroTables& t, int32_t type, size_t offset) {
    const uint8_t* row = CreatureRowAt(t, type);
    if (!row || offset + 4 > size_t(kCreatureRecordSize)) return std::nullopt;
    int32_t v;
    std::memcpy(&v, row + offset, 4);
    return v;
}

std::optional<int32_t> HeroClassTownAt(const HeroTables& t, int32_t heroClass) {
    if (t.classes && heroClass >= 0 && size_t(heroClass) < t.classes->size())
        return (*t.classes)[size_t(heroClass)].town;
    constexpr int32_t kClassRow = 0x40, kReferenceRow = 18;          // the akHeroTraits reference cell
    constexpr uint32_t kLiteralsFirst = 0x48c, kLiteralsEnd = 0x18ec;  // the portrait-name literals, from the storage
    if (!t.exe || t.heroClassTraits == 0 || heroClass < kReferenceRow) return std::nullopt;
    const uint32_t offset = uint32_t(heroClass) * kClassRow;
    int32_t v;
    if (heroClass != kReferenceRow && (offset < kLiteralsFirst || offset + sizeof v > kLiteralsEnd))
        return std::nullopt;
    const uint8_t* p = t.exe->At(t.heroClassTraits + offset, sizeof v);
    if (!p) return std::nullopt;
    std::memcpy(&v, p, sizeof v);
    return v;
}

std::optional<int32_t> CreatureLevelAt(const HeroTables& t, int32_t type) {
    if (!t.creatures) return std::nullopt;
    if (type >= 0 && size_t(type) < t.creatures->size()) return (*t.creatures)[size_t(type)].level;
    return CreatureRowI32(t, type, 4);
}

bool LoadHeroLevelConstants(const res::ExeImage& exe, const HeroLevelExeData& data, HeroLevelConstants& out) {
    const uint8_t* xp = exe.At(data.experience, sizeof out.experience);
    const uint8_t* before = exe.At(data.experience - sizeof out.experienceBefore, sizeof out.experienceBefore);
    if (before) std::memcpy(out.experienceBefore, before, sizeof out.experienceBefore);
    const uint8_t* growth = exe.At(data.experienceGrowth, 8);
    const uint8_t* scouting = exe.At(data.scouting - 128 * 4, sizeof out.scouting);
    const uint8_t* archery = exe.At(data.archeryValue - 128 * 4, sizeof out.archeryValue);
    const uint8_t* estatesAi = exe.At(data.estatesAiValue - 128 * 4, sizeof out.estatesAiValue);
    const uint8_t* mysticism = exe.At(data.mysticism - 128 * 4, sizeof out.mysticism);
    const uint8_t* estates = exe.At(data.estates - 128 * 4, sizeof out.estates);
    const uint8_t* path = exe.At(data.pathfindingDivisor, 8);
    const uint8_t* nav = exe.At(data.navigationDivisor, 8);
    const uint8_t* schools = exe.At(data.schools, sizeof out.schools);
    const uint8_t* banned = exe.At(data.campaignBanned, sizeof out.campaignBanned);
    const uint8_t* handicap =
        exe.At(data.productionHandicap - sizeof out.productionHandicap / 2, sizeof out.productionHandicap);  // [-128]
    const uint8_t* mines = exe.At(data.mineProduction - sizeof out.mineProduction / 2, sizeof out.mineProduction);  // [-128]
    if (!xp || !growth || !scouting || !archery || !estatesAi || !path || !nav || !schools || !banned || !mysticism ||
        !estates || !handicap || !mines)
        return false;
    std::memcpy(out.mineProduction, mines, sizeof out.mineProduction);
    std::memcpy(out.productionHandicap, handicap, sizeof out.productionHandicap);
    std::memcpy(out.mysticism, mysticism, sizeof out.mysticism);
    std::memcpy(out.estates, estates, sizeof out.estates);
    std::memcpy(out.experience, xp, sizeof out.experience);
    std::memcpy(&out.experienceGrowth, growth, 8);
    std::memcpy(out.scouting, scouting, sizeof out.scouting);
    std::memcpy(out.archeryValue, archery, sizeof out.archeryValue);
    std::memcpy(out.estatesAiValue, estatesAi, sizeof out.estatesAiValue);
    std::memcpy(&out.pathfindingDivisor, path, 8);
    std::memcpy(&out.navigationDivisor, nav, 8);
    std::memcpy(out.schools, schools, sizeof out.schools);
    std::memcpy(out.campaignBanned, banned, sizeof out.campaignBanned);
    return true;
}

std::optional<int32_t> ExperienceForLevel(int32_t level, const HeroLevelConstants& c) {
    if (level <= 12) {
        if (level < 1) {  // g_experienceForLevel[level - 1] unchecked: the words before the table
            if (level < 1 - 64) return std::nullopt;
            return c.experienceBefore[64 + level - 1];
        }
        return Threshold(c, level);
    }
    if (level - 13 > kMaxGrowthSteps) return std::nullopt;
    int32_t step = GrowStep(int32_t(Threshold(c, 12)) - Threshold(c, 11), c);
    uint32_t total = uint32_t(int32_t(Threshold(c, 12))) + uint32_t(step);
    for (int32_t k = level - 13; k > 0; --k) {
        step = GrowStep(step, c);
        total += uint32_t(step);
    }
    return int32_t(total);
}

std::optional<int32_t> LevelForExperience(int32_t experience, const HeroLevelConstants& c) {
    // The table loop: 0x679c88..0x679c9e, the counter from 1.
    for (int level = 1; level <= 12; ++level)
        if (experience < Threshold(c, level)) return level - 1;
    int32_t step = GrowStep(int32_t(Threshold(c, 12)) - Threshold(c, 11), c);
    uint32_t next = uint32_t(int32_t(Threshold(c, 12))) + uint32_t(step);
    int32_t counter = 13;
    while (experience >= int32_t(next)) {
        if (counter - 13 > kMaxGrowthSteps) return std::nullopt;
        step = GrowStep(step, c);
        next += uint32_t(step);
        ++counter;
    }
    return counter - 1;
}

std::optional<int32_t> SkillValue(const HeroState& h, int skill, const HeroLevelWorld& w, bool complex) {
    const int8_t level = h.secSkill[skill];
    if (level == kExpert) return 0;
    if (level == 0 && h.secSkillCount == kMaxSecondarySkills) return 0;
    int32_t e = 1000, shooters = 500;
    if (complex) {  // the army's AI value (and its shooters')
        for (int k = 0; k < kArmySlotCount; ++k) {
            const int32_t type = h.armyTypes[k];
            if (type == -1) continue;
            // Any other type reads its traits row unchecked (DI-Q7-2: a hacked type past the table reads the exe's
            // neighbouring data, CreatureInfoAt; not reproduced where that is not constant data).
            const std::optional<CreatureInfo> cr = CreatureInfoAt(*w.tables, type);
            if (!cr) return std::nullopt;
            const int32_t v = int32_t(uint32_t(cr->aiValue) * uint32_t(h.armyCounts[k]));
            e += v;
            if (cr->flags & kCreatureShooterFlag) shooters += v;
        }
    }
    const HeroLevelConstants& c = *w.constants;
    const int8_t power = h.primarySkill[kSpellPower];
    const int32_t powerSkill = Clamp99(power, 1), knowledgeSkill = Clamp99(h.primarySkill[kKnowledge], 1);
    const int32_t valueOfPower = int32_t(h.aiSpellPowerEffectiveness);       // hero::getValueOfPower
    const int32_t valueOfKnowledge = int32_t(h.aiKnowledgeEffectiveness);    // hero::getValueOfKnowledge
    auto power10 = [&]() { return power > 99 ? 990 : 10 * (power > 0 ? power : 1); };
    auto school = [&]() -> std::optional<int32_t> {
        if (!w.schoolValue) return std::nullopt;
        // host: schoolValue — getSchoolValue GOG 0x524d20
        return w.schoolValue(h, skill);
    };
    switch (skill) {
    case kPathfinding:  // FILD, FMUL double [0x6818b0 + 8·level], FDIV double 4.0
        // movsx level unchecked: level 3 returns earlier; a hacked negative level or 4..127 reads aiExamineMap's
        // neighbouring runtime globals (not modelled: not reproduced, docs/findings.md).
        if (level < 0 || level > 2) return std::nullopt;
        return Ftol(double(e) * w.terrain[level] / c.pathfindingDivisor);
    case kArchery: return int32_t(uint32_t(c.archeryValue[level + 128]) * uint32_t(shooters)) / 100;
    case kLogistics: return e / 10;
    case kDiplomacy: return e / 100;
    case kNavigation: return Ftol(double(e) * w.terrain[3] / c.navigationDivisor);
    case kLeadership:
    case kLuck:
    case kTactics: return e / 50;
    case kWisdom:
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 2;
        return power > 99 ? 2475 : 25 * (power > 0 ? power : 1);
    case kMysticism: return complex ? valueOfKnowledge / 10 : 1;
    case kBallistics: return e / 8;
    case kEagleEye:
        if (h.secSkill[kWisdom] == 0) return 0;
        return complex ? valueOfPower / 5 : 2;
    case kEstates:
        if (complex) {  // the owner's AI value of gold
            // g_aiPlayers[owner] unchecked: an owner outside 0..7 reads the neighbouring AI player records' runtime
            // state (not modelled: not reproduced, docs/findings.md).
            if (h.owner < 0 || h.owner > 7) return std::nullopt;
            return Ftol(double(c.estatesAiValue[level + 128]) * w.goldValue[size_t(h.owner)]);
        }
        return c.estatesAiValue[level + 128];
    case kFireMagic:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 0 : power10();
    case kAirMagic:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 25 : power10();
    case kWaterMagic:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 3 : power10();
    case kEarthMagic:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 30 : power10();
    case kScholar:
        if (h.secSkill[kWisdom] == 0) return 0;
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 10;
        return power > 99 ? 495 : 5 * (power > 0 ? power : 1);
    case kArtillery: {
        if (complex && !WearsArtifact(h, kBallista, *w.tables)) return 0;
        const int8_t attack = h.primarySkill[kAttack];
        return attack > 99 ? 990 : (attack > 0 ? 10 * attack : 0);
    }
    case kOffense:
    case kArmorer: return e * 7 / 100;
    case kIntelligence:
        if (complex) return int32_t(uint32_t(valueOfKnowledge) * uint32_t(knowledgeSkill)) / 4;
        return 10 * knowledgeSkill;
    case kSorcery:
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 20;
        return 2 * powerSkill;
    case kResistance: return e / 40;
    case kFirstAid:
        if (complex && !WearsArtifact(h, kFirstAidTent, *w.tables)) return 0;
        return 250;
    case kScouting:
    case kNecromancy:
    case kLearning: return e / 20;
    default: return 0;  // above 27 (JA)
    }
}

std::optional<bool> WantsSkill(const HeroState& h, int skill, const HeroLevelWorld& w, bool complex) {
    const HeroClassInfo* cls = ClassOf(h, *w.tables);
    if (!cls) return std::nullopt;
    int32_t value[kSecondarySkillCount];
    int32_t order[kSecondarySkillCount];
    for (int s = 0; s < kSecondarySkillCount; ++s) {
        value[s] = 0;
        if (h.secSkill[s] <= 0 && (cls->secondaryChance[s] != 0 || s == skill)) {
            const std::optional<int32_t> v = SkillValue(h, s, w, complex);
            if (!v) return std::nullopt;
            value[s] = *v;
        }
        order[s] = s;
    }
    for (int i = 1; i < kSecondarySkillCount; ++i)
        for (int j = i; j < kSecondarySkillCount; ++j)
            if (value[order[i - 1]] > value[order[j]]) {
                const int32_t t = order[i - 1];
                order[i - 1] = order[j];
                order[j] = t;
            }
    int32_t free = kMaxSecondarySkills - h.secSkillCount;
    for (int k = kSecondarySkillCount - 1; k >= 0; --k) {
        const int32_t s = order[k];
        if (h.secSkill[s] != 0) continue;
        if (s == skill) return true;
        if (--free <= 0) return false;
    }
    return true;
}

std::optional<int32_t> ChooseSecondarySkill(const HeroState& h, int first, int second, const HeroLevelWorld& w,
                                            bool complex) {
    if ((h.secSkill[first] > 0) == (h.secSkill[second] > 0)) {
        const std::optional<int32_t> a = SkillValue(h, first, w, complex), b = SkillValue(h, second, w, complex);
        if (!a || !b) return std::nullopt;
        return *a < *b ? second : first;
    }
    int wanted = first, other = second;
    if (h.secSkill[second] == 0) {
        wanted = second;
        other = first;
    }
    const std::optional<bool> want = WantsSkill(h, wanted, w, complex);
    if (!want) return std::nullopt;
    return *want ? wanted : other;
}

std::optional<int32_t> SkillAward(const HeroState& h, int minLevel, int maxLevel, int exclude, HeroLevelWorld& w) {
    const HeroClassInfo* cls = ClassOf(h, *w.tables);
    if (!cls) return std::nullopt;
    const uint8_t* banned = CampaignHero45(h, w) ? w.constants->campaignBanned : w.bannedSkills;
    if (h.secSkillCount >= kMaxSecondarySkills) minLevel = 1;
    if (minLevel >= maxLevel) return -1;
    const int32_t c = h.heroClass;
    const bool magic = c == kCleric || c == kDruid || c == kWizard || c == kHeretic || c == kNecromancer ||
                       c == kWarlock || c == kBattleMage || c == kWitch;
    const int32_t wisdomEvery = magic ? 3 : 6, schoolEvery = magic ? 3 : 4;
    const int32_t level = h.level;
    auto allowed = [&](int s) { return h.secSkill[s] < maxLevel && h.secSkill[s] >= minLevel; };
    if (int32_t(h.unk90) + wisdomEvery <= level && allowed(kWisdom) && exclude != kWisdom && banned[kWisdom] == 0)
        return kWisdom;
    if (int32_t(h.unk3f) + schoolEvery <= level && !IsSchool(exclude)) {
        const int32_t* schools = w.constants->schools;
        for (int k = 0; k < kMagicSchoolCount; ++k)
            if (schools[k] < 0 || schools[k] >= kSecondarySkillCount) return std::nullopt;
        auto weight = [&](int s) { return h.secSkill[s] > 0 ? 1 : int32_t(int8_t(cls->secondaryChance[s])); };
        int32_t sum = 0;
        for (int k = 0; k < kMagicSchoolCount; ++k)
            if (allowed(schools[k]) && banned[schools[k]] == 0) sum += weight(schools[k]);
        if (sum > 0) {
            int32_t r = w.rng->Range(1, sum);
            for (int k = 0; k < kMagicSchoolCount; ++k) {
                const int s = schools[k];
                if (!allowed(s) || banned[s] != 0) continue;
                r -= weight(s);
                if (r <= 0) return s;
            }
        }
    }
    auto weight = [&](int s) {
        int32_t v = banned[s] != 0 ? 0 : int32_t(int8_t(cls->secondaryChance[s]));
        if (v == 0 && h.secSkill[s] > 0) v = 1;
        return v;
    };
    int32_t sum = 0;
    for (int s = 0; s < kSecondarySkillCount; ++s)
        if (allowed(s) && s != exclude) sum += weight(s);
    if (sum == 0) return -1;
    int32_t r = w.rng->Range(1, sum);
    for (int s = 0; s < kSecondarySkillCount; ++s) {
        if (!allowed(s) || s == exclude) continue;
        r -= weight(s);
        if (r <= 0) return s;
    }
    return -1;
}

LevelObserver g_levelObserver = nullptr;

bool CheckLevel(HeroState& h, HeroLevelWorld& w) {
    const std::optional<int32_t> target = LevelForExperience(h.experience, *w.constants);
    if (!target || *target > 32767) return false;
    const int32_t level = *target;
    if (h.level == level) return true;
    if (h.level < level) {
        do {
            const Doing doing(Did::kLevelUp, h.id);
            h.level = int16_t(h.level + 1);
            // sRand(level * 214013 + 154079 + levelSeed * 156823): the seed also goes into [0x67fbe4].
            const uint32_t seed = uint32_t(int32_t(h.level)) * 0x343fdu + 0x259dfu + uint32_t(h.levelSeed) * 0x26497u;
            w.lastSeed = seed;
            w.rng->Seed(seed);
            // Inlined here: sRand GOG 0x50c5f0 (rng->Seed)
            int32_t r = w.rng->Range(1, 100);
            const HeroClassInfo* cls = ClassOf(h, *w.tables);
            if (!cls) return false;
            const uint8_t* chances = h.level <= 9 ? cls->primaryLow : cls->primaryHigh;
            if (CampaignHero45(h, w)) {
                if (w.tables->classes->size() <= kBarbarian) return false;
                const HeroClassInfo& c12 = (*w.tables->classes)[kBarbarian];
                chances = h.level <= 9 ? c12.primaryLow : c12.primaryHigh;
                r = w.rng->Range(1, int32_t(int8_t(chances[1])) + int8_t(chances[0]));
            }
            int k = 0;
            if (r > int8_t(chances[0])) {
                do {
                    r -= int8_t(chances[k]);
                    ++k;
                    if (k > kKnowledge) return false;  // reads past the four chances and writes past the primary skills
                } while (r > int8_t(chances[k]));
            }
            h.primarySkill[k] = mod::LevelUpPrimary(h.primarySkill[k]);  // SoD_SP: 0x4dab67
            std::optional<int32_t> first = SkillAward(h, 1, kExpert, -1, w);
            if (first && *first == -1) first = SkillAward(h, 0, kExpert, -1, w);
            if (!first) return false;
            if (IsSchool(*first)) h.unk3f = h.level;
            std::optional<int32_t> second = SkillAward(h, 0, 1, *first, w);
            if (second && *second == -1) second = SkillAward(h, 0, kExpert, *first, w);
            if (!second) return false;
            for (const int32_t s : {*first, *second}) {
                if (s == kWisdom) h.unk90 = uint8_t(h.level);
                if (IsSchool(s)) h.unk3f = h.level;
            }
            // In game::newMap ([0x698450] set) the AI chooses without its army; later an owned hero's choice weighs
            // its army, and a local human's level-up opens the window.
            const bool complex = !w.inSetup && h.owner >= 0;
            if (complex && h.owner <= 7 && w.localHuman[size_t(h.owner)]) {
                // Inlined here: game::isLocalHuman GOG 0x4ce970 (localHuman[owner], the owner 0..7)
                // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (g_currentPlayer's under g_remoteOn: the result is discarded)
                // host: levelUpWindow — CTurnDuration::isExpired GOG 0x557aa0 (checkLevel's 15 s g_dialogDeadline in a multiplayer game)
                av::LaunchSample("nwherolv.82m", av::kNoTimeLimit, av::kSampleChannel);  // before the window
                if (!w.levelUpWindow) return false;
                if (g_levelObserver) g_levelObserver(h, k, *first, *second, true);
                const auto icon = [&](int32_t s) { return s == -1 ? -1 : s * 3 + 3 + h.secSkill[s]; };
                // host: levelUpWindow - TLevelUpWindow::TLevelUpWindow GOG 0x4f8880, heroWindow::doModal GOG 0x5ff460
                // host: levelUpWindow - TLevelUpWindow::~TLevelUpWindow GOG 0x4f9730
                const int32_t ret = w.levelUpWindow(h, k, icon(*first), icon(*second));
                int32_t learn = -1;
                if (*first == -1) {
                } else if (*second == -1) {
                    learn = *first;
                } else if (ret == kDialogTimeout) {
                    // The original tests `!g_inSetup && m_owner >= 0` again after the window (GOG 0x4dac67 /
                    // 0x4dac76): whatever the modal loop did to the hero, the same expression (OORD-4 rows 74-75).
                    const std::optional<int32_t> chosen =
                        ChooseSecondarySkill(h, *first, *second, w, !w.inSetup && h.owner >= 0);
                    if (!chosen) return false;
                    learn = *chosen;
                } else if (ret == kLevelUpFirstSkill) {
                    learn = *first;
                } else if (ret == kLevelUpSecondSkill) {
                    learn = *second;
                }
                if (learn != -1) LearnSecondarySkill(h, learn, 1);
            } else if (*first != -1) {
                int32_t learn = *first;
                if (*second != -1) {
                    if (g_levelObserver) g_levelObserver(h, k, *first, *second, false);
                    const std::optional<int32_t> chosen = ChooseSecondarySkill(h, *first, *second, w, complex);
                    if (!chosen) return false;
                    learn = *chosen;
                }
                LearnSecondarySkill(h, learn, 1);
            }
        } while (h.level < level);
    }
    h.level = int16_t(level);
    return true;
}

namespace {

// SoD_SP's FUN_10039e80: the skill levels the hero can still learn, minus one (0..23): min(8·3 − the levels held,
// the 3 − level of each skill not banned or known, less 3 for the class's never-offered skill when neither known nor
// banned), at least 1. The 8 is the exe's immediate at 0x4e256a (the secondary skill limit).
int32_t SodSpSkillsLeft(const HeroState& h, const uint8_t* banned) {
    constexpr int32_t kSkillLimit = 8, kMaxLevel = 3;
    int32_t held = 0;
    for (int i = 0; i < kSecondarySkillCount; ++i) held += h.secSkill[i];
    if (kSkillLimit * kMaxLevel <= held) return 0;
    int32_t avail = 0;
    for (int i = 0; i < kSecondarySkillCount; ++i)
        if (banned[i] == 0 || h.secSkill[i] > 0) avail += kMaxLevel - h.secSkill[i];
    auto never = [&](int skill) {
        if (h.secSkill[skill] == 0 && banned[skill] == 0) avail -= kMaxLevel;
    };
    const int32_t cls = h.heroClass;
    never(cls == 8 || cls == 9 ? 6 : 12);  // Leadership for Death Knight / Necromancer, else Necromancy (raw offsets)
    if (cls == 10 || cls == 11) never(16);
    if (cls == 2 || cls == 3) never(14);
    int32_t left = kSkillLimit * kMaxLevel - held;
    if (avail < left) left = avail;
    if (left < 1) left = 1;
    return left - 1;
}

// SoD_SP's LoHook 0x4e37b5 (hero::giveExperience +0x195, handler 0x1000c360) on the uncapped store: near the 32-bit
// experience limit the level jumps so that checkLevel's remaining level-ups fill the learnable skills (primaries 127),
// or the gain is cut. markers: bit 0 newMap's processOnMapHeroes (nothing), bit 1 the cheat, bit 2 the Tree of
// Knowledge. Returns the experience to store; nullopt when k is needed without the banned skills (game+0x4e658).
std::optional<int32_t> SodSpExperienceGuard(HeroState& h, int32_t e, const uint8_t* banned) {
    const bool cheat = mod::CheatExperience(), tree = mod::TreeExperience();
    if (mod::ProcessingMapHeroes()) return e;
    const int32_t L = h.level;
    bool missing = false;
    auto cap = [&](int32_t top) {  // level := top - k, primaries 127
        if (!banned) {
            missing = true;
            return;
        }
        h.level = int16_t(uint16_t(top) - uint16_t(SodSpSkillsLeft(h, banned)));
        for (int8_t& p : h.primarySkill) p = 0x7f;
    };
    auto past = [&] {  // level := ~k, primaries 127
        if (!banned) {
            missing = true;
            return;
        }
        h.level = int16_t(~uint16_t(SodSpSkillsLeft(h, banned)));
        for (int8_t& p : h.primarySkill) p = 0x7f;
    };
    const std::optional<int32_t> result = [&]() -> int32_t {
        if (!cheat && !tree) {
            if (e < 0x7fd4a34b) return e;
            if (L < 0x364 && e < 0x7ff1cf4f) {
                cap(0x363);
            } else if (L < 0xe94 && uint32_t(e) + 0x800e30b1u < 0x1d352u) {
                cap(0xe93);
            } else if (0x171f < L || 0x97542u < uint32_t(e) + 0x800c5d5fu) {
                if (L < 0x1918 && 0x7ffd17e3 < e) {
                    if (e < 0x7ffebbd1) {
                        cap(0x1917);
                        return e;
                    }
                } else if (e < 0x7ffebbd1) {
                    return e;
                }
                past();
                return 0;
            } else {
                cap(0x171f);
            }
            return e;
        }
        if (!tree) {  // the cheat
            switch (L) {
            case 0x6c: cap(0x363); return 0x7fd4a34b;
            case 0: return 0;
            case 0x4a: return 0x6be2ee1f;
            case 0x58: return 0x7b9abfa7;
            case 100: return 0x7d25f3ec;
            case 0x1720: cap(0x1917); return 0x7ffd17e4;
            case 0x364: cap(0xe93); return 0x7ff1cf4f;
            case 0xe94: cap(0x171f); return 0x7ff3a2a1;
            case 0x1918: past(); return 0;
            default: return e;
            }
        }
        switch (L) {  // the Tree of Knowledge (with or without the cheat's bit)
        case 0: return 0;
        case 0x4a: return 0x6be2ee1f;
        case 0x58: return 0x7b9abfa7;
        case 0x6c:
        case 100:
        case 0x364:
        case 0xe94:
        case 0x1720:
        case 0x1918: return h.experience;  // no gain
        default: return e;
        }
    }();
    if (missing) return std::nullopt;
    return result;
}

}  // namespace

std::optional<int32_t> GiveExperience(HeroState& h, int32_t amount, bool check, HeroLevelWorld& w, bool showCapWindow,
                                      bool* capped) {
    const int32_t old = h.level;
    if (w.maxHeroLevel != 0) {
        const std::optional<int32_t> cap = ExperienceForLevel(w.maxHeroLevel, *w.constants);
        if (!cap) return std::nullopt;
        if (int32_t(uint32_t(h.experience) + uint32_t(amount)) > *cap) {
            if (h.experience < *cap) {
                h.experience = *cap;
                if (check && !CheckLevel(h, w)) return std::nullopt;
            }
            if (h.experience > *cap) h.experience = *cap;
            if (capped) *capped = true;
            // isLocalHuman(m_owner): an owner outside 0..7 is no local human.
            if (showCapWindow && h.owner >= 0 && h.owner < kPlayerCount && w.localHuman[size_t(h.owner)]) {
                // Inlined here: game::isLocalHuman GOG 0x4ce970 (localHuman[owner], an owner outside 0..7 is none)
                if (!w.limitWindow) return std::nullopt;
                w.limitWindow(h);  // normalDialog(text, 1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0)
                // host: limitWindow — formatString GOG 0x50c600 (the level-limit text, ExperienceLimitText)
            }
            return 0;
        }
    }
    int32_t gained = int32_t(uint32_t(h.experience) + uint32_t(amount));
    if (mod::SodSpLoaded()) {
        const std::optional<int32_t> guarded = SodSpExperienceGuard(h, gained, w.bannedSkills);
        if (!guarded) return std::nullopt;
        gained = *guarded;
    }
    h.experience = gained;
    const std::optional<int32_t> level = LevelForExperience(h.experience, *w.constants);
    if (!level) return std::nullopt;
    if (check && !CheckLevel(h, w)) return std::nullopt;
    return *level - old;
}

std::string ExperienceLimitText(const HeroState& h, const std::vector<std::string>& general) {
    const std::string& f = size_t(kTextExperienceLimitLine) < general.size() ? general[size_t(kTextExperienceLimitLine)]
                                                                              : std::string();
    constexpr size_t kFormatBuffer = 1024;  // formatString's working buffer here
    char buf[kFormatBuffer];
    std::snprintf(buf, sizeof buf, f.c_str(), HeroNameText(h).c_str());  // formatString GOG 0x50c600
    return buf;
}

std::optional<int32_t> ScoutingRadius(const HeroState& h, const HeroTables& t, const HeroLevelConstants& c) {
    const int8_t level = h.secSkill[kScouting];
    int32_t radius = c.scouting[level + 128];
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= t.specialties->size()) return std::nullopt;
        const HeroSpecialty& spec = (*t.specialties)[size_t(h.id)];
        if (spec.type == kSkillSpecialty && spec.bonusId == kScouting)  // FILD/FSTP float level, FMUL 0.05f, FADD 1.0f, FMUL float radius
            radius = Ftol((double(float(h.level)) * double(kLogisticsPerLevel) + double(kOne)) * double(float(radius)));
    }
    if (WearsArtifact(h, kSpeculum, t)) ++radius;
    if (WearsArtifact(h, kSpyglass, t)) ++radius;
    return radius;
}

bool RemoveArtifact(HeroState& h, int slot, const HeroTables& t) {
    const int32_t id = h.bodyArtifacts[slot].id;
    if (id == -1) return true;
    if (id < 0 || id >= kArtifactCount) return false;
    const ArtifactInfo& info = (*t.artifacts)[size_t(id)];
    const HeroConstants& c = *t.constants;
    bool spells = false;
    if (info.comboIndex != -1) {
        const CombinationArtifact& combo = t.combinations[info.comboIndex];
        bool first = false;
        for (int part = 0; part < kArtifactCount; ++part) {
            if (!((combo.parts[part >> 5] >> (part & 31)) & 1)) continue;
            for (int k = 0; k < kPrimarySkillCount; ++k)
                h.primarySkill[k] = int8_t(uint8_t(h.primarySkill[k]) - uint8_t(c.artifactPrimary[part][k]));
            const ArtifactInfo& p = (*t.artifacts)[size_t(part)];
            if (!spells) spells = p.grantsSpells != 0;
            if (p.position == info.position && !first)
                first = true;
            else
                --h.blockedSlots[p.position];
        }
    }
    // SoD_SP (LoHook 0x4e2f67, handler 0x100156e0): the head (0) and slot 3 keep their second dword (only the id).
    if (mod::SodSpArtifactSlotKeepsExtra(slot, h.bodyArtifacts[slot].extra, HeroArtifact{}.extra))
        h.bodyArtifacts[slot].id = HeroArtifact{}.id;
    else
        h.bodyArtifacts[slot] = HeroArtifact{};
    for (int k = 0; k < kPrimarySkillCount; ++k)
        h.primarySkill[k] = int8_t(uint8_t(h.primarySkill[k]) - uint8_t(c.artifactPrimary[id][k]));
    if (spells || info.grantsSpells) UpdateAvailableSpells(h, t);
    return true;
}

int AddToBackpack(HeroState& h, const HeroArtifact& art, int slot) {
    if (int8_t(h.backpackCount) >= kBackpackSize) return 0;
    if (art.id >= kCatapult && art.id <= kFirstAidTent) return 0;  // war machines
    if (slot < 0) {
        slot = 0;
        while (slot < kBackpackSize && h.backpack[slot].id != -1) ++slot;
    }
    if (slot >= kBackpackSize) return -1;
    if (h.backpack[slot].id != -1) {
        int last = kBackpackSize - 1;  // hero::getLastBackpackIndex
        while (last >= 0 && h.backpack[last].id == -1) --last;
        if (last >= kBackpackSize - 1) return -1;
        for (int i = last; i >= slot; --i) h.backpack[i + 1] = h.backpack[i];
    }
    h.backpack[slot] = art;
    ++h.backpackCount;
    return 1;
}

}  // namespace h3::game
