#include "h3/game/hero_level.h"

#include <cstring>

#include "h3/core/crt.h"
#include "h3/mod/options.h"

namespace h3::game {

namespace {

constexpr int kWisdom = 7;
constexpr int kMaxGrowthSteps = 100000;  // LevelForExperience / ExperienceForLevel: beyond this the result is nullopt

bool IsSchool(int s) { return s >= 14 && s <= 17; }

const HeroClassInfo* ClassOf(const HeroState& h, const HeroTables& t) {
    if (h.heroClass < 0 || size_t(h.heroClass) >= t.classes->size()) return nullptr;
    return &(*t.classes)[size_t(h.heroClass)];
}

bool CampaignHero45(const HeroState& h, const HeroLevelWorld& w) {
    return w.world && w.world->campaign && w.world->bigCampaignIndex == 14 && h.id == 45;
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
    d.firstAidValue = 0x63f37c;
    d.pathfindingDivisor = 0x63f560;
    d.navigationDivisor = 0x639c20;
    d.schools = 0x678cdc;
    d.campaignBanned = 0x678cc0;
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
    for (int k = 0; k < 7; ++k) c.cost[k] = f[8 + k];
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
    const uint8_t* firstAid = exe.At(data.firstAidValue - 128 * 4, sizeof out.firstAidValue);
    const uint8_t* mysticism = exe.At(data.mysticism - 128 * 4, sizeof out.mysticism);
    const uint8_t* estates = exe.At(data.estates - 128 * 4, sizeof out.estates);
    const uint8_t* path = exe.At(data.pathfindingDivisor, 8);
    const uint8_t* nav = exe.At(data.navigationDivisor, 8);
    const uint8_t* schools = exe.At(data.schools, sizeof out.schools);
    const uint8_t* banned = exe.At(data.campaignBanned, sizeof out.campaignBanned);
    if (!xp || !growth || !scouting || !archery || !firstAid || !path || !nav || !schools || !banned || !mysticism ||
        !estates)
        return false;
    std::memcpy(out.mysticism, mysticism, sizeof out.mysticism);
    std::memcpy(out.estates, estates, sizeof out.estates);
    std::memcpy(out.experience, xp, sizeof out.experience);
    std::memcpy(&out.experienceGrowth, growth, 8);
    std::memcpy(out.scouting, scouting, sizeof out.scouting);
    std::memcpy(out.archeryValue, archery, sizeof out.archeryValue);
    std::memcpy(out.firstAidValue, firstAid, sizeof out.firstAidValue);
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
    if (level == 3) return 0;
    if (level == 0 && h.secSkillCount == 8) return 0;
    int32_t e = 1000, shooters = 500;
    if (complex) {  // the army's AI value (and its shooters')
        const std::vector<CreatureInfo>& creatures = *w.tables->creatures;
        for (int k = 0; k < 7; ++k) {
            const int32_t type = h.armyTypes[k];
            if (type == -1) continue;
            if (type < 0 || size_t(type) >= creatures.size()) return std::nullopt;
            const int32_t v = int32_t(uint32_t(creatures[size_t(type)].aiValue) * uint32_t(h.armyCounts[k]));
            e += v;
            if (creatures[size_t(type)].flags & 4) shooters += v;
        }
    }
    const HeroLevelConstants& c = *w.constants;
    const int8_t power = h.primarySkill[2];
    const int32_t powerSkill = Clamp99(power, 1), knowledgeSkill = Clamp99(h.primarySkill[3], 1);
    const int32_t valueOfPower = int32_t(h.aiSpellPowerEffectiveness);       // hero::getValueOfPower
    const int32_t valueOfKnowledge = int32_t(h.aiKnowledgeEffectiveness);    // hero::getValueOfKnowledge
    auto power10 = [&]() { return power > 99 ? 990 : 10 * (power > 0 ? power : 1); };
    auto school = [&]() -> std::optional<int32_t> {
        if (!w.schoolValue) return std::nullopt;
        return w.schoolValue(h, skill);
    };
    switch (skill) {
    case 0:  // Pathfinding: FILD, FMUL double [0x6818b0 + 8·level], FDIV double 4.0
        if (level < 0 || level > 2) return std::nullopt;
        return Ftol(double(e) * w.terrain[level] / c.pathfindingDivisor);
    case 1: return int32_t(uint32_t(c.archeryValue[level + 128]) * uint32_t(shooters)) / 100;
    case 2: return e / 10;
    case 4: return e / 100;
    case 5: return Ftol(double(e) * w.terrain[3] / c.navigationDivisor);
    case 6:
    case 9:
    case 19: return e / 50;
    case 7:
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 2;
        return power > 99 ? 2475 : 25 * (power > 0 ? power : 1);
    case 8: return complex ? valueOfKnowledge / 10 : 1;
    case 10: return e / 8;
    case 11:
        if (h.secSkill[kWisdom] == 0) return 0;
        return complex ? valueOfPower / 5 : 2;
    case 13:
        if (complex) {  // the owner's AI value of gold
            if (h.owner < 0 || h.owner > 7) return std::nullopt;
            return Ftol(double(c.firstAidValue[level + 128]) * w.goldValue[size_t(h.owner)]);
        }
        return c.firstAidValue[level + 128];
    case 14:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 0 : power10();
    case 15:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 25 : power10();
    case 16:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 3 : power10();
    case 17:
        if (complex) return school();
        return h.secSkill[kWisdom] == 0 ? 30 : power10();
    case 18:
        if (h.secSkill[kWisdom] == 0) return 0;
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 10;
        return power > 99 ? 495 : 5 * (power > 0 ? power : 1);
    case 20: {
        if (complex && !WearsArtifact(h, 4, *w.tables)) return 0;  // the ballista
        const int8_t attack = h.primarySkill[0];
        return attack > 99 ? 990 : (attack > 0 ? 10 * attack : 0);
    }
    case 22:
    case 23: return e * 7 / 100;
    case 24:
        if (complex) return int32_t(uint32_t(valueOfKnowledge) * uint32_t(knowledgeSkill)) / 4;
        return 10 * knowledgeSkill;
    case 25:
        if (complex) return int32_t(uint32_t(valueOfPower) * uint32_t(powerSkill)) / 20;
        return 2 * powerSkill;
    case 26: return e / 40;
    case 27:
        if (complex && !WearsArtifact(h, 6, *w.tables)) return 0;  // the first aid tent
        return 250;
    case 3:
    case 12:
    case 21: return e / 20;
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
    int32_t free = 8 - h.secSkillCount;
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
    if (h.secSkillCount >= 8) minLevel = 1;
    if (minLevel >= maxLevel) return -1;
    const int32_t c = h.heroClass;
    const bool might = c == 1 || c == 3 || c == 5 || c == 7 || c == 9 || c == 11 || c == 13 || c == 15;
    const int32_t wisdomEvery = might ? 3 : 6, schoolEvery = might ? 3 : 4;
    const int32_t level = h.level;
    auto allowed = [&](int s) { return h.secSkill[s] < maxLevel && h.secSkill[s] >= minLevel; };
    if (int32_t(h.unk90) + wisdomEvery <= level && allowed(kWisdom) && exclude != kWisdom && banned[kWisdom] == 0)
        return kWisdom;
    if (int32_t(h.unk3f) + schoolEvery <= level && !IsSchool(exclude)) {
        const int32_t* schools = w.constants->schools;
        for (int k = 0; k < 4; ++k)
            if (schools[k] < 0 || schools[k] >= kSecondarySkillCount) return std::nullopt;
        auto weight = [&](int s) { return h.secSkill[s] > 0 ? 1 : int32_t(int8_t(cls->secondaryChance[s])); };
        int32_t sum = 0;
        for (int k = 0; k < 4; ++k)
            if (allowed(schools[k]) && banned[schools[k]] == 0) sum += weight(schools[k]);
        if (sum > 0) {
            int32_t r = w.rng->Range(1, sum);
            for (int k = 0; k < 4; ++k) {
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

bool CheckLevel(HeroState& h, HeroLevelWorld& w) {
    const std::optional<int32_t> target = LevelForExperience(h.experience, *w.constants);
    if (!target || *target > 32767) return false;
    const int32_t level = *target;
    if (h.level == level) return true;
    if (h.level < level) {
        do {
            h.level = int16_t(h.level + 1);
            // sRand(level * 214013 + 154079 + levelSeed * 156823): the seed also goes into [0x67fbe4].
            const uint32_t seed = uint32_t(int32_t(h.level)) * 0x343fdu + 0x259dfu + uint32_t(h.levelSeed) * 0x26497u;
            w.lastSeed = seed;
            w.rng->Seed(seed);
            int32_t r = w.rng->Range(1, 100);
            const HeroClassInfo* cls = ClassOf(h, *w.tables);
            if (!cls) return false;
            const uint8_t* chances = h.level <= 9 ? cls->primaryLow : cls->primaryHigh;
            if (CampaignHero45(h, w)) {
                if (w.tables->classes->size() <= 12) return false;
                const HeroClassInfo& c12 = (*w.tables->classes)[12];
                chances = h.level <= 9 ? c12.primaryLow : c12.primaryHigh;
                r = w.rng->Range(1, int32_t(int8_t(chances[1])) + int8_t(chances[0]));
            }
            int k = 0;
            if (r > int8_t(chances[0])) {
                do {
                    r -= int8_t(chances[k]);
                    ++k;
                    if (k > 3) return false;  // reads past the four chances and writes past the primary skills
                } while (r > int8_t(chances[k]));
            }
            h.primarySkill[k] = mod::LevelUpPrimary(h.primarySkill[k]);  // SoD_SP: 0x4dab67
            std::optional<int32_t> first = SkillAward(h, 1, 3, -1, w);
            if (first && *first == -1) first = SkillAward(h, 0, 3, -1, w);
            if (!first) return false;
            if (IsSchool(*first)) h.unk3f = h.level;
            std::optional<int32_t> second = SkillAward(h, 0, 1, *first, w);
            if (second && *second == -1) second = SkillAward(h, 0, 3, *first, w);
            if (!second) return false;
            for (const int32_t s : {*first, *second}) {
                if (s == kWisdom) h.unk90 = uint8_t(h.level);
                if (IsSchool(s)) h.unk3f = h.level;
            }
            // In game::newMap ([0x698450] set) the AI chooses without its army; later an owned hero's choice weighs
            // its army, and a local human's level-up opens the window.
            const bool complex = !w.inSetup && h.owner >= 0;
            if (complex && h.owner <= 7 && w.localHuman[size_t(h.owner)]) {
                if (!w.levelUpWindow) return false;
                const auto icon = [&](int32_t s) { return s == -1 ? -1 : s * 3 + 3 + h.secSkill[s]; };
                const int32_t ret = w.levelUpWindow(h, k, icon(*first), icon(*second));
                int32_t learn = -1;
                if (*first == -1) {
                } else if (*second == -1) {
                    learn = *first;
                } else if (ret == kDialogTimeout) {
                    const std::optional<int32_t> chosen = ChooseSecondarySkill(h, *first, *second, w, true);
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

std::optional<int32_t> GiveExperience(HeroState& h, int32_t amount, bool check, HeroLevelWorld& w) {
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
            return 0;  // the message branch (the third argument) is not taken here
        }
    }
    h.experience = int32_t(uint32_t(h.experience) + uint32_t(amount));
    const std::optional<int32_t> level = LevelForExperience(h.experience, *w.constants);
    if (!level) return std::nullopt;
    if (check && !CheckLevel(h, w)) return std::nullopt;
    return *level - old;
}

std::optional<int32_t> ScoutingRadius(const HeroState& h, const HeroTables& t, const HeroLevelConstants& c) {
    const int8_t level = h.secSkill[3];
    int32_t radius = c.scouting[level + 128];
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= t.specialties->size()) return std::nullopt;
        const HeroSpecialty& spec = (*t.specialties)[size_t(h.id)];
        if (spec.type == 0 && spec.bonusId == 3)  // FILD/FSTP float level, FMUL 0.05f, FADD 1.0f, FMUL float radius
            radius = Ftol((double(float(h.level)) * double(kLogisticsPerLevel) + double(kOne)) * double(float(radius)));
    }
    if (WearsArtifact(h, 52, t)) ++radius;  // Speculum
    if (WearsArtifact(h, 53, t)) ++radius;  // Spyglass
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
            for (int k = 0; k < 4; ++k)
                h.primarySkill[k] = int8_t(uint8_t(h.primarySkill[k]) - uint8_t(c.artifactPrimary[part][k]));
            const ArtifactInfo& p = (*t.artifacts)[size_t(part)];
            if (!spells) spells = p.grantsSpells != 0;
            if (p.position == info.position && !first)
                first = true;
            else
                --h.blockedSlots[p.position];
        }
    }
    h.bodyArtifacts[slot] = HeroArtifact{};
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(uint8_t(h.primarySkill[k]) - uint8_t(c.artifactPrimary[id][k]));
    if (spells || info.grantsSpells) UpdateAvailableSpells(h, t);
    return true;
}

int AddToBackpack(HeroState& h, const HeroArtifact& art, int slot) {
    if (int8_t(h.backpackCount) >= kBackpackSize) return 0;
    if (art.id >= 3 && art.id <= 6) return 0;  // war machines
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
