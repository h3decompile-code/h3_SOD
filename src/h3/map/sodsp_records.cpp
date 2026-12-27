#include "h3/map/sodsp_records.h"

#include <optional>

#include "h3/content/ids.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/map_ids.h"
#include "h3/mod/options.h"

namespace h3::map {

namespace {

using content::ObjectType;
constexpr int32_t T(ObjectType t) { return content::Raw(t); }

constexpr uint8_t kUnset = 0xff;          // a record byte the editor left open (or the check cleared)
constexpr uint32_t kNoData = 0xffffffffu;  // a cell whose data is unset: most types leave it alone
// The record's artifact range (the DLL's own: 141..143 are not offered) and the trait class byte it tests.
constexpr int kFirstArtifact = 7, kArtifactEnd = 0x8d;
// Spells the pyramid record accepts: 0..69, level 5, not disabled and not 57 (Titan's Lightning Bolt).
constexpr int kSpellEnd = 70, kPyramidLevel = 5, kNotPyramidSpell = 57;
constexpr int kSkillCount = 28;           // secondary skills (bitset<28> of the university)
constexpr uint32_t kListIndexShift = 13;  // bank / university index in bits 13..24 of the cell data
constexpr uint32_t kListIndexMask = 0xfff;
constexpr uint16_t kTriggerFlag = 0x1000;  // the cell flags' "trigger" bit (byte +0x0d & 0x10)

int8_t S8(const SodSpRecord& r, int i) { return int8_t(r[size_t(i)]); }

// The trait's class as the DLL reads it (the byte at +0x0c of the 0x20-byte record).
uint8_t ClassByte(const std::vector<game::ArtifactInfo>& arts, int i) {
    return size_t(i) < arts.size() ? uint8_t(arts[size_t(i)].artClass) : 0;
}

// The DLL's artifact test, inlined in every check: an artifact 7..140 not banned is valid when its class meets the
// mask; one of another class is invalid unless no artifact 7..140 has a class of the mask (banned or not), when it is
// kept.
enum class ArtTest { Valid, NoneOfClass, Invalid };
ArtTest TestArtifact(uint8_t x, uint8_t mask, const RandomizeState& st, const RandomizeContext& ctx) {
    const std::vector<game::ArtifactInfo>& arts = *ctx.objects.artifacts;
    if (x < kFirstArtifact || x >= kArtifactEnd || st.scenario->artifactBanned[x] != 0) return ArtTest::Invalid;
    if (ClassByte(arts, x) & mask) return ArtTest::Valid;
    for (int i = kFirstArtifact; i < kArtifactEnd; ++i)
        if (ClassByte(arts, i) & mask) return ArtTest::Invalid;
    return ArtTest::NoneOfClass;
}
// The form of the test most records use: an invalid artifact becomes 0xff.
void ClearInvalidArtifact(SodSpRecord& r, int i, uint8_t mask, const RandomizeState& st, const RandomizeContext& ctx) {
    if (TestArtifact(r[size_t(i)], mask, st, ctx) == ArtTest::Invalid) r[size_t(i)] = kUnset;
}

// "Random artifact" as the DLL draws it: the used flags (game+0x4e224) cleared, then getRandomArtifactOfLevel.
std::optional<int32_t> FreshRandomArtifact(int32_t level, const RandomizeContext& ctx) {
    ctx.objects.randomArtifacts->fill(0);
    return RandomArtifactOfLevel(level, ctx.objects);
}

// FUN_100192d0: the black market's seven artifacts (three treasures, three minors, a major).
constexpr uint8_t kMarketClasses[7] = {kArtClassTreasure, kArtClassTreasure, kArtClassTreasure, kArtClassMinor,
                                       kArtClassMinor,    kArtClassMinor,    kArtClassMajor};
constexpr int kMarketFirst = 9;
bool CheckBlackMarket(SodSpRecord& r, const RandomizeState& st, const RandomizeContext& ctx) {
    for (int i = 0; i < 7; ++i) ClearInvalidArtifact(r, kMarketFirst + i, kMarketClasses[i], st, ctx);
    for (int i = 0; i < 7; ++i)
        if (r[size_t(kMarketFirst + i)] != kUnset) return true;
    return false;
}

// FUN_10018770: Dragon Utopia's guard level (byte 9) and its four reward artifacts (bytes 10..13), whose classes
// follow the level.
constexpr uint8_t kUtopiaClasses[4][4] = {
    {kArtClassTreasure, kArtClassMinor, kArtClassMajor, kArtClassRelic},
    {kArtClassMinor, kArtClassMajor, kArtClassRelic, kArtClassRelic},
    {kArtClassMajor, kArtClassRelic, kArtClassRelic, kArtClassRelic},
    {kArtClassRelic, kArtClassRelic, kArtClassRelic, kArtClassRelic},
};
constexpr int kUtopiaLevel = 9, kUtopiaFirst = 10;
bool CheckDragonUtopia(SodSpRecord& r, const RandomizeState& st, const RandomizeContext& ctx) {
    const uint8_t level = r[kUtopiaLevel];
    if (level > 3) {  // no level: only the last artifact is tested, and an invalid one fails the record
        return TestArtifact(r[kUtopiaFirst + 3], kArtClassRelic, st, ctx) != ArtTest::Invalid;
    }
    for (int i = 0; i < 4; ++i) ClearInvalidArtifact(r, kUtopiaFirst + i, kUtopiaClasses[level][i], st, ctx);
    return true;
}

// FUN_1003b3c0 (thiscall bank, type, level): the level's guards, resources and reward creature from the bank table
// (initializeCreatureBank's state, the table address read from the code at 0x47a3c2; the artifacts stay), then the
// guards split as initializeCreatureBank splits them (H3Army::GetStackCount 0x44a990, H3Army::AddStack 0x44a9b0
// into the first free slot): one stack into five, two into 2 + 3, three into 2 + 2. No upgrade. false: a type or level
// outside the table (the DLL reads past it).
bool SetBankLevel(CreatureBank& b, int32_t type, int32_t level, const RandomizeContext& ctx) {
    const std::vector<game::CreatureBankSetup>& banks = *ctx.banks;
    if (type < 0 || size_t(type) >= banks.size() || level < 0 || level >= game::kBankLevelCount) return false;
    const game::CreatureBankState& s = banks[size_t(type)].states[level];
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        b.guards.types[k] = s.guardType[k];
        b.guards.counts[k] = s.guardCount[k];
        b.resources[size_t(k)] = s.resources[k];
    }
    b.rewardType = s.rewardType;
    b.rewardCount = s.rewardCount;
    Army& g = b.guards;
    int stacks = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (g.types[k] != -1) ++stacks;
    // Part of stack `stack` by `divisor` into the first free slot (none: nothing moves).
    auto split = [&](int stack, int divisor) {
        for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
            if (g.types[slot] != -1) continue;
            const int32_t part = g.counts[stack] / divisor;
            g.counts[stack] -= part;
            g.types[slot] = g.types[stack];
            if (g.counts[slot] < 0) g.counts[slot] = 0;
            g.counts[slot] += part;
            return;
        }
    };
    switch (stacks) {
    case 1:
        for (int d = 5; d > 1; --d) split(0, d);
        break;
    case 2:
        split(1, 2);
        for (int d = 3; d > 1; --d) split(0, d);
        break;
    case 3:
        split(1, 2);
        split(0, 2);
        break;
    default:
        break;
    }
    return true;
}

// The bank of a cell's data (bits 13..24), or null when the data is unset or the index is past the banks.
CreatureBank* BankOf(const MapCell& cell, const RandomizeState& st) {
    if (cell.setup == kNoData) return nullptr;
    const uint32_t index = (cell.setup >> kListIndexShift) & kListIndexMask;
    std::vector<CreatureBank>& banks = st.lists->creatureBanks;
    return index < banks.size() ? &banks[index] : nullptr;
}

// FUN_10018500 (Derelict Ship, the reward at levels 2 and 3), FUN_100183d0 (Crypt) and FUN_10018640 (Shipwreck; both
// at level 3): the guards' level (byte 11) and the reward artifact (byte 13). Another level drops the artifacts; at
// the reward level an artifact given replaces the first one (or is added), an open one is drawn when the bank has
// none (a treasure, or a minor one for the Derelict Ship's level 3).
int ApplyBankReward(const SodSpRecord& r, MapCell& cell, int32_t bankType, bool derelict, const RandomizeState& st,
                    const RandomizeContext& ctx) {
    CreatureBank* b = BankOf(cell, st);
    if (!b) return 0;
    const int8_t level = S8(r, 11);
    if (level != -1 && !SetBankLevel(*b, bankType, level, ctx)) return kNotReproduced;
    const bool reward = derelict ? level == 2 || level == 3 : level == 3;
    if (!reward) {
        if (level != -1) b->artifacts.clear();  // FUN_10008840 frees the vector (when it has any)
        return 0;
    }
    if (r[13] == kUnset) {
        if (!b->artifacts.empty()) return 0;
        const std::optional<int32_t> art =
            FreshRandomArtifact(derelict && level != 2 ? kArtClassMinor : kArtClassTreasure, ctx);
        if (!art) return kNotReproduced;
        b->artifacts.push_back(*art);
        return 0;
    }
    if (!b->artifacts.empty()) b->artifacts[0] = r[13];
    else b->artifacts.push_back(r[13]);
    return 0;
}

// FUN_10018dc0: Dragon Utopia's level and its four artifacts, written over the bank's first four (no size check). At
// level 0 each open slot is drawn; at levels 1..3 the DLL tests only byte 10: open, all four are drawn, else all four
// bytes are written as they are (an open 0xff included). A draw clears the used flags and bans the given artifacts
// (artifactBanned, for the rest of the game) first.
int ApplyDragonUtopia(const SodSpRecord& r, MapCell& cell, const RandomizeState& st, const RandomizeContext& ctx) {
    CreatureBank* b = BankOf(cell, st);
    if (!b) return 0;
    const int8_t level = S8(r, kUtopiaLevel);
    if (level != -1 && !SetBankLevel(*b, kBankDragonUtopia, level, ctx)) return kNotReproduced;
    if (level < 0 || level > 3) return 0;
    if (b->artifacts.size() < 4) return kNotReproduced;  // the DLL writes past the vector
    for (int i = 0; i < 4; ++i) {
        const bool open = level == 0 ? r[size_t(kUtopiaFirst + i)] == kUnset : r[kUtopiaFirst] == kUnset;
        if (!open) {
            b->artifacts[size_t(i)] = r[size_t(kUtopiaFirst + i)];
            continue;
        }
        ctx.objects.randomArtifacts->fill(0);
        for (int k = 0; k < 4; ++k) {
            const uint8_t given = r[size_t(kUtopiaFirst + k)];
            if (given == kUnset) continue;
            if (given >= game::kArtifactCount) return kNotReproduced;
            st.scenario->artifactBanned[given] = 1;
        }
        const std::optional<int32_t> art = RandomArtifactOfLevel(kUtopiaClasses[level][i], ctx.objects);
        if (!art) return kNotReproduced;
        b->artifacts[size_t(i)] = *art;
    }
    return 0;
}

// FUN_10019570: the black market (index = the whole cell data) gets the given artifacts; when two of the seven bytes
// are equal (two open ones too) the used flags are cleared, the given artifacts banned for the rest of the game and
// every open slot of such a pair drawn again.
int ApplyBlackMarket(const SodSpRecord& r, MapCell& cell, const RandomizeState& st, const RandomizeContext& ctx) {
    if (cell.setup == kNoData) return 0;
    const int32_t index = int32_t(cell.setup);
    std::vector<BlackMarket>& markets = st.lists->blackMarkets;
    if (index < 0 || size_t(index) >= markets.size()) return kNotReproduced;  // no bounds check in the DLL
    std::array<int32_t, 7>& m = markets[size_t(index)].artifacts;
    for (int i = 0; i < 7; ++i)
        if (r[size_t(kMarketFirst + i)] != kUnset) m[size_t(i)] = r[size_t(kMarketFirst + i)];
    bool twin[7] = {};
    bool any = false;
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 7; ++j)
            if (r[size_t(kMarketFirst + i)] == r[size_t(kMarketFirst + j)]) any = twin[i] = twin[j] = true;
    if (!any) return 0;
    ctx.objects.randomArtifacts->fill(0);
    for (int i = 0; i < 7; ++i) {
        const uint8_t given = r[size_t(kMarketFirst + i)];
        if (given == kUnset) continue;
        if (given >= game::kArtifactCount) return kNotReproduced;
        st.scenario->artifactBanned[given] = 1;
    }
    for (int i = 0; i < 7; ++i) {
        if (r[size_t(kMarketFirst + i)] != kUnset || !twin[i]) continue;
        const std::optional<int32_t> art = RandomArtifactOfLevel(kMarketClasses[i], ctx.objects);
        if (!art) return kNotReproduced;
        m[size_t(i)] = *art;
    }
    return 0;
}

// FUN_100190c0: the university (bits 13..24) gets the given skills (bytes 10..13); when two of its four skills are
// then equal, the open slots of those pairs are drawn with SoD_SP's rand from the skills neither banned nor given.
// The DLL's draw is broken and kept: the count starts one above the skills left (n + 1, less one per draw), and the
// search counts the unavailable skills it passes, so the k-th draw writes the count found (not a skill of the pool)
// at the position reached (not the slot drawn for: possibly a later university, or past the list) and marks that
// count used; a k it never reaches writes nothing.
int ApplyUniversity(const SodSpRecord& r, MapCell& cell, const RandomizeState& st) {
    if (cell.setup == kNoData) return 0;
    const uint32_t index = (cell.setup >> kListIndexShift) & kListIndexMask;
    std::vector<University>& list = st.lists->universities;
    if (index >= list.size()) return kNotReproduced;  // no bounds check in the DLL
    // The skills as one array of ints from this university on (the DLL's pointer arithmetic).
    auto skill = [&](size_t i) -> int32_t* {
        const size_t at = size_t(index) * 4 + i;
        return at < list.size() * 4 ? &list[at / 4].skills[at % 4] : nullptr;
    };
    for (int i = 0; i < 4; ++i)
        if (S8(r, 10 + i) != -1) *skill(size_t(i)) = S8(r, 10 + i);
    bool twin[4] = {};
    bool any = false;
    for (int i = 0; i < 3; ++i)
        for (int j = i + 1; j < 4; ++j)
            if (*skill(size_t(i)) == *skill(size_t(j))) any = twin[i] = twin[j] = true;
    if (!any) return 0;
    uint8_t avail[kSkillCount];
    for (int s = 0; s < kSkillCount; ++s) avail[s] = st.scenario->bannedSkills[size_t(s)] == 0;
    for (int i = 0; i < 4; ++i) {
        const int8_t given = S8(r, 10 + i);
        if (given == -1) continue;
        if (given < 0 || given >= kSkillCount) return kNotReproduced;  // the check leaves only 0..27
        avail[given] = 0;
    }
    int32_t n = 0;
    for (uint8_t a : avail) n += a;
    int32_t count = n + 1;
    for (int slot = 0; slot < 4; ++slot) {
        const int32_t left = count - 1;
        if (left < 1) return 0;
        if (S8(r, 10 + slot) != -1 || !twin[slot]) continue;
        const int32_t step = mod::kSodSpRandMask + 1;  // 0x8000
        const int32_t below = step - step % count;
        int32_t v;
        do v = mod::SodSpRand();
        while (v >= below);
        const int32_t k = v / (step / count);
        int32_t found = 0;
        for (int at = 0; at < kSkillCount; ++at) {
            if (found == k) {
                avail[found] = 1;
                int32_t* p = skill(size_t(at));
                if (!p) return kNotReproduced;  // past the universities
                *p = found;
                break;
            }
            if (avail[at] == 0) ++found;
        }
        count = left;
    }
    return 0;
}

// The Wagon's resource draw: rand redrawn from 0x8000 (never), resource 2 + rand / 0x2000 (mercury .. gems); the
// amount: rand redrawn from 0x7ffe, amount rand / 0x1555 (0..5).
constexpr int32_t kWagonResourceStep = 0x2000, kWagonFirstResource = 2;
constexpr int32_t kWagonAmountLimit = 0x7ffd, kWagonAmountStep = 0x1555;

}  // namespace

bool SodSpRecordCheck(SodSpRecord& r, const MapCell* cell, const RandomizeState& st, const RandomizeContext& ctx) {
    if (!cell) return false;
    if (int32_t(int16_t(cell->objectType)) != int32_t(r[0])) return false;
    if (uint16_t(cell->objectSubtype) != uint16_t(r[1])) return false;
    auto clearOutside = [&](int i, int lo, int hi) {
        if (S8(r, i) < lo || S8(r, i) > hi) r[size_t(i)] = kUnset;
    };
    auto set = [&](int i) { return r[size_t(i)] != kUnset; };
    switch (int32_t(r[0])) {
    case T(ObjectType::BlackMarket):
        return CheckBlackMarket(r, st, ctx);
    case T(ObjectType::Campfire):  // byte 11: the resource 4..6 (bits 4..7), byte 13: the amount 0..5 (bits 0..3)
        clearOutside(11, 4, 6);
        clearOutside(13, 0, 5);
        return set(11) || set(13);
    case T(ObjectType::CreatureBank):  // byte 11: the level; byte 13: the upgraded stack (not for the Dragon Fly Hive)
        if (r[11] < 4) return true;
        if (r[1] != 6) return set(13);
        return false;
    case T(ObjectType::Corpse):  // byte 11: 0 nothing, 1 an artifact (byte 13, treasure or minor)
        if (r[11] == 0) return true;
        if (r[11] != 1) return false;
        if (TestArtifact(r[13], kArtClassTreasure | kArtClassMinor, st, ctx) == ArtTest::Invalid) r[13] = kUnset;
        return true;
    case T(ObjectType::DerelictShip): {  // byte 11: the level 0..3; byte 13: the reward (treasure, minor at 3)
        uint8_t mask = 0;
        switch (r[11]) {
        case 0: r[13] = kUnset; return true;
        case 1:
        case 2: mask = kArtClassTreasure; break;
        case 3: mask = kArtClassMinor; break;
        default: return false;
        }
        if (TestArtifact(r[13], mask, st, ctx) == ArtTest::Invalid) r[13] = kUnset;
        return true;
    }
    case T(ObjectType::DragonUtopia):
        return CheckDragonUtopia(r, st, ctx);
    case T(ObjectType::Flotsam):  // byte 12: the contents 0..3
        return r[12] < 4;
    case T(ObjectType::LeanTo):  // byte 13: the amount 0..5 (bits 10..13), byte 11: the resource 1..5 (bits 6..9)
        clearOutside(13, 0, 5);
        clearOutside(11, 1, 5);
        return set(13) || set(11);
    case T(ObjectType::Pyramid): {  // byte 12: the spell
        const int8_t s = S8(r, 12);
        return s != kNotPyramidSpell && s >= 0 && s < kSpellEnd && st.scenario->disabledSpells[size_t(s)] == 0 &&
               size_t(s) < ctx.spells->size() && (*ctx.spells)[size_t(s)].level == kPyramidLevel;
    }
    case T(ObjectType::SeaChest): {  // byte 12: 0 nothing, 1 gold, 2 gold and an artifact (byte 14, treasure)
        const int8_t c = S8(r, 12);
        if (c < 0 || c > 2) return false;
        if (c < 2) {
            r[14] = kUnset;
            return true;
        }
        if (TestArtifact(r[14], kArtClassTreasure, st, ctx) != ArtTest::Invalid) return true;
        r[14] = kUnset;
        return false;
    }
    case T(ObjectType::Crypt):
    case T(ObjectType::Shipwreck): {  // byte 11: the level 0..3; byte 13: the reward at level 3 (treasure)
        const int8_t level = S8(r, 11);
        if (level < 0 || level > 3) return false;
        if (level < 3) return true;
        if (TestArtifact(r[13], kArtClassTreasure, st, ctx) == ArtTest::Invalid) r[13] = kUnset;
        return true;
    }
    case T(ObjectType::ShipwreckSurvivor):  // byte 12: the artifact (any class but special); invalid: no record
        return TestArtifact(r[12], kArtClassAll, st, ctx) != ArtTest::Invalid;
    case T(ObjectType::TreasureChest): {  // byte 12: 0..2 gold (1000..3000), 3 an artifact (byte 14, treasure)
        const int8_t c = S8(r, 12);
        if (c < 0 || c > 3) return false;
        if (c == 3 && TestArtifact(r[14], kArtClassTreasure, st, ctx) != ArtTest::Invalid) return true;
        r[14] = kUnset;
        return true;
    }
    case T(ObjectType::TreeOfKnowledge):  // byte 12: the price 0..2
        return r[12] < 3;
    case T(ObjectType::University): {  // bytes 10..13: the skills
        for (int i = 10; i < 14; ++i) {
            const int32_t s = S8(r, i);
            if (uint32_t(s) >= uint32_t(kSkillCount) || st.scenario->bannedSkills[size_t(s)] != 0) r[size_t(i)] = kUnset;
        }
        for (int i = 0; i < 3; ++i)
            for (int j = i + 1; j < 4; ++j)
                if (r[size_t(10 + i)] == r[size_t(10 + j)]) r[size_t(10 + j)] = kUnset;
        return set(10) || set(11) || set(12) || set(13);
    }
    case T(ObjectType::Wagon):  // byte 10: 0 empty, 1 an artifact (byte 13), 2 a resource (byte 14) and amount (12)
        switch (S8(r, 10)) {
        case 0:
            r[12] = r[13] = r[14] = kUnset;
            return true;
        case 1:
            if (TestArtifact(r[13], kArtClassTreasure | kArtClassMinor, st, ctx) == ArtTest::Invalid) r[13] = kUnset;
            r[12] = r[14] = kUnset;
            return true;
        case 2:
            if (S8(r, 12) > 5) r[12] = kUnset;  // a negative amount stays
            clearOutside(14, 2, 5);
            r[13] = kUnset;
            return true;
        default:
            return false;
        }
    case T(ObjectType::WarriorsTomb):  // byte 12: the artifact (any class but special); invalid: no record
        if (TestArtifact(r[12], kArtClassAll, st, ctx) != ArtTest::Invalid) return true;
        r[12] = kUnset;
        return false;
    default:
        return false;
    }
}

int SodSpRecordApply(SodSpRecord& r, MapCell& cell, const RandomizeState& st, const RandomizeContext& ctx) {
    uint32_t& d = cell.setup;
    // A field of the data: bits `mask` from v << shift (the DLL's ((v << s) ^ d) & mask ^ d).
    auto put = [&](int32_t v, int shift, uint32_t mask) { d = ((uint32_t(v) << shift) ^ d) & mask ^ d; };
    switch (int32_t(r[0])) {
    case T(ObjectType::BlackMarket):
        return ApplyBlackMarket(r, cell, st, ctx);
    case T(ObjectType::Campfire):
        if (d == kNoData) return 0;
        if (S8(r, 11) != -1) d = uint32_t(int32_t(S8(r, 11)) << 4) | (d & 0xf);  // drops bits 8 and up
        if (S8(r, 13) != -1) put(S8(r, 13), 0, 0xf);
        return 0;
    case T(ObjectType::CreatureBank): {
        CreatureBank* b = BankOf(cell, st);
        if (!b) return 0;
        const int32_t first = b->guards.types[0], third = b->guards.types[2];
        const int8_t level = S8(r, 11);
        if (level != -1 && !SetBankLevel(*b, r[1], level, ctx)) return kNotReproduced;
        if (r[1] == 6) return 0;  // the Dragon Fly Hive has no upgraded stack
        bool plain;
        if (r[13] < 2) {
            plain = r[13] == 0;
        } else {
            if (level == -1) return 0;
            plain = first == third;  // as it was: the third stack not upgraded
        }
        int32_t stack = b->guards.types[0];
        if (!plain) {
            const std::optional<bool> has = CreatureHasUpgrade(stack, *ctx.objects.creatures);
            if (!has) return kNotReproduced;
            if (!*has) return 0;
            const std::optional<int32_t> up = CreatureUpgrade(stack, *ctx.objects.creatures);
            if (!up) return kNotReproduced;
            stack = *up;
        }
        b->guards.types[2] = stack;
        return 0;
    }
    case T(ObjectType::Corpse):
        if (d == kNoData) return 0;
        if (r[11] == 0) {
            d &= ~0x10000u;
        } else if (r[11] == 1) {
            d |= 0x10000u;
            if (r[13] == kUnset) {
                const std::optional<int32_t> art = FreshRandomArtifact(kArtClassTreasure | kArtClassMinor, ctx);
                if (!art) return kNotReproduced;
                d = (d & 0xffff003fu) | (uint32_t(*art) & 0x3ff) << 6;
            } else {
                d = uint32_t(r[13]) << 6 | (d & 0xffff003fu) | 0x10000u;
            }
        }
        return 0;
    case T(ObjectType::DerelictShip):
        return ApplyBankReward(r, cell, kBankDerelictShip, true, st, ctx);
    case T(ObjectType::DragonUtopia):
        return ApplyDragonUtopia(r, cell, st, ctx);
    case T(ObjectType::Flotsam):
        if (S8(r, 12) != -1) d = uint32_t(int32_t(S8(r, 12)));  // whatever the data held
        return 0;
    case T(ObjectType::LeanTo):
        if (d == kNoData) return 0;
        if (S8(r, 13) != -1) put(S8(r, 13), 10, 0x3c00);
        if (S8(r, 11) != -1) put(S8(r, 11), 6, 0x3c0);
        return 0;
    case T(ObjectType::Pyramid):
        if (d != kNoData && S8(r, 12) != -1) put(S8(r, 12), 13, 0x1fe000);
        return 0;
    case T(ObjectType::SeaChest): {
        const int8_t c = S8(r, 12);
        if (d == kNoData || c < 0 || c > 2) return 0;
        if (c == 2) {
            uint32_t art;
            if (r[14] == kUnset) {
                const std::optional<int32_t> a = FreshRandomArtifact(kArtClassTreasure, ctx);
                if (!a) return kNotReproduced;
                art = uint32_t(*a) & 0x3ff;
            } else {
                art = r[14];
            }
            d = (d & 0xffffe007u) | art << 3;
        }
        put(c, 0, 3);
        return 0;
    }
    case T(ObjectType::Crypt):
        return ApplyBankReward(r, cell, kBankCrypt, false, st, ctx);
    case T(ObjectType::Shipwreck):
        return ApplyBankReward(r, cell, kBankShipwreck, false, st, ctx);
    case T(ObjectType::ShipwreckSurvivor):
        if (r[12] != kUnset) d = r[12];  // whatever the data held
        return 0;
    case T(ObjectType::TreasureChest): {
        const int8_t c = S8(r, 12);
        if (d == kNoData || c < 0 || c > 3) return 0;
        if (c < 3) {  // gold: no artifact (0x3ff), bit 10 clear, bits 11..14 = c + 2
            d = (d & ~0x400u) | 0x3ff;
            put(c + 2, 11, 0x7800);
            return 0;
        }
        d |= 0x7c00;  // an artifact: bits 10..14 set
        if (r[14] == kUnset) {
            const std::optional<int32_t> a = FreshRandomArtifact(kArtClassTreasure, ctx);
            if (!a) return kNotReproduced;
            d ^= (d ^ uint32_t(*a)) & 0x3ff;
        } else {
            d = (d & 0xfffffc00u) | r[14];
        }
        return 0;
    }
    case T(ObjectType::TreeOfKnowledge):
        if (d != kNoData && S8(r, 12) != -1) put(S8(r, 12), 13, 0x6000);
        return 0;
    case T(ObjectType::University):
        return ApplyUniversity(r, cell, st);
    case T(ObjectType::Wagon):
        if (d == kNoData) return 0;
        switch (S8(r, 10)) {
        case 0:  // empty: bits 15..28 set, 13..14 and 0..4 clear
            d = (d & 0xffff9fe0u) | 0x1fff8000u;
            return 0;
        case 1:  // an artifact in bits 15..24
            d = (d & 0xffffffe0u) | 0x1e006000u;
            if (r[13] == kUnset) {
                const std::optional<int32_t> a = FreshRandomArtifact(kArtClassTreasure | kArtClassMinor, ctx);
                if (!a) return kNotReproduced;
                d = (d & 0xfe007fffu) | (uint32_t(*a) & 0x3ff) << 15;
            } else {
                d = uint32_t(r[13]) << 15 | (d & 0xfe007fe0u) | 0x1e006000u;
            }
            return 0;
        case 2: {  // a resource (bits 0..4) and its amount (bits 25..28)
            d = (d & 0xffffbfffu) | 0x1ffa000u;
            if (S8(r, 14) == -1) {
                int32_t v;
                do v = mod::SodSpRand();
                while (v > mod::kSodSpRandMask);
                put(v / kWagonResourceStep + kWagonFirstResource, 0, 0x1f);
            } else {
                put(S8(r, 14), 0, 0x1f);
            }
            if (S8(r, 12) == -1) {
                int32_t v;
                do v = mod::SodSpRand();
                while (v > kWagonAmountLimit);
                put(v / kWagonAmountStep, 25, 0x1e000000u);
            } else {
                put(S8(r, 12), 25, 0x1e000000u);
            }
            return 0;
        }
        default:
            return 0;
        }
    case T(ObjectType::WarriorsTomb):
        if (d != kNoData && r[12] != kUnset) d = uint32_t(r[12]) << 13 | (d & 0xff801fffu);
        return 0;
    default:
        return 0;
    }
}

int ApplySodSpRecords(std::vector<SodSpRecord>& records, const MapObjects& s, const RandomizeState& st,
                      const RandomizeContext& ctx) {
    MapBody& body = *ctx.objects.body;
    const int64_t size = body.size;
    for (SodSpRecord& r : records) {
        const int64_t at = (int64_t(r[8]) * size + r[7]) * size + r[6];
        if (at < 0 || at >= int64_t(body.cells.size())) return kNotReproduced;
        MapCell* cell = &body.cells[size_t(at)];
        // H3MapItem::GetEntrance 0x4fd0f0 (NewmapCell::getTriggerCell GOG 0x4fcaa0): the cell itself when it is a
        // trigger; none for nothing, an anchor point, an event or the grail, or a drawn object outside the list;
        // else the object's trigger cell (findTrigger and the object's level; game::getCell, no check).
        if (!(cell->flags & kTriggerFlag)) {
            const int32_t t = cell->objectType;
            MapCell* trigger = nullptr;
            const int16_t index = int16_t(cell->drawnObject);
            if (t != T(ObjectType::Nothing) && t != T(ObjectType::AnchorPoint) && t != T(ObjectType::Event) &&
                t != T(ObjectType::Grail) && index >= 0 && size_t(index) < s.objects.size()) {
                const MapObject& o = s.objects[size_t(index)];
                const ObjectTemplate* type = ObjectTypeOf(s, o);
                if (!type) return kNotReproduced;  // the original's getObjectTypePtr reads past the vector
                ObjectReadContext oc;
                oc.mapWidth = ctx.objects.mapWidth;
                oc.mapHeight = ctx.objects.mapHeight;
                int32_t x = -1, y = -1;
                if (!FindTrigger(o, *type, oc, x, y)) return kNotReproduced;
                if (x >= 0) {
                    const int64_t tat = (int64_t(o.z) * size + y) * size + x;
                    if (tat < 0 || tat >= int64_t(body.cells.size())) return kNotReproduced;
                    trigger = &body.cells[size_t(tat)];
                }
            }
            cell = trigger;
        }
        if (!SodSpRecordCheck(r, cell, st, ctx)) continue;
        const int e = SodSpRecordApply(r, *cell, st, ctx);
        if (e != 0) return e;
    }
    return 0;
}

}  // namespace h3::map
