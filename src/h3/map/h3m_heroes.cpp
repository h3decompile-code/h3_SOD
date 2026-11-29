#include "h3/map/h3m_heroes.h"

#include <cstring>
#include <string>
#include <vector>

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

using game::kHeroCount;
using HC = content::HeroClass;
using content::Raw;

constexpr int32_t kPrisonObject = Raw(content::ObjectType::Prison);
constexpr int32_t kCatapult = Raw(content::ArtifactId::Catapult);

bool Short(int r, uint32_t n) { return uint32_t(r) < n; }  // CMP EAX,n; JC: the unsigned check of the original

// Writes into the byte image of the hero setups; false where the original would hit a biography string or run past
// the 156 entries (into the rest of the game object).
bool Put(ScenarioState& s, size_t off, const void* v, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        const size_t b = off + k;
        if (b >= s.heroSetups.size()) return false;
        const size_t in = b % kHeroSetupSize;
        if (in >= kBiographyOffset && in < kBiographyOffset + 16) return false;
    }
    std::memcpy(&s.heroSetups[off], v, n);
    return true;
}

int32_t I32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// The two hero classes of each town type (the jump table of getStartingHeroId).
constexpr int32_t kTownClasses[game::kTownTypeCount][2] = {
    {Raw(HC::Knight), Raw(HC::Cleric)},          {Raw(HC::Druid), Raw(HC::Ranger)},
    {Raw(HC::Wizard), Raw(HC::Alchemist)},       {Raw(HC::Demoniac), Raw(HC::Heretic)},
    {Raw(HC::DeathKnight), Raw(HC::Necromancer)}, {Raw(HC::Overlord), Raw(HC::Warlock)},
    {Raw(HC::Barbarian), Raw(HC::BattleMage)},   {Raw(HC::Beastmaster), Raw(HC::Witch)},
    {Raw(HC::Planeswalker), Raw(HC::Elementalist)}};

}  // namespace

int32_t StartingHeroId(const ScenarioState& s, const GameStart& g, int32_t townType, int32_t player, Random& rng) {
    int32_t class1 = 0, class2 = 1;
    if (uint32_t(townType) <= uint32_t(game::kTownTypeCount - 1)) {  // JA: unsigned
        class1 = kTownClasses[townType][0];
        class2 = kTownClasses[townType][1];
    }
    std::vector<int32_t> found;  // the original's stack array of 156
    for (int pass = 0; pass < 2 && found.empty(); ++pass)
        for (int i = 0; i < kHeroCount; ++i) {
            if (s.heroOwner[size_t(i)] != kHeroOwnerNone) continue;
            if (uint32_t(player) >= uint32_t(kPlayerCount)) return -1;  // std::_Xran
            if (!((uint32_t(s.heroMayBeHiredBy[size_t(i)]) >> player) & 1)) continue;
            const int32_t c = g.heroClasses[size_t(i)];
            if (pass == 0 && c != class1 && c != class2) continue;
            found.push_back(i);
        }
    if (found.empty()) return -1;  // Range(1, 0) = 1: element 0, never written
    return found[size_t(rng.Range(1, int(found.size())) - 1)];
}

int ReadHeroObject(MapFile& f, MapObject& o, const ObjectTemplate& t, const ObjectReadContext& ctx) {
    ScenarioState& s = *ctx.scenario;
    GameStart& g = *ctx.start;
    const int32_t version = ctx.version;  // the argument [EBP+0x10] and pH3Main->mapInfo.version: the same value
    // No read but the last one is checked. Stack slots the original reads into keep their previous bytes after a short
    // read: the file argument [EBP+8] (initially the file pointer) and the version argument [EBP+0x10].
    uint8_t arg[4], ver[4];
    std::memcpy(arg, &ctx.filePointer, 4);
    std::memcpy(ver, &version, 4);

    int32_t identifier = 0;
    if (version != kVersionRoE) {
        f.Read(arg, 4);
        identifier = I32(arg);
    }
    uint8_t owner = 0;
    if (f.Read(&owner, 1) != 1) return kNotReproduced;  // [EBP-0xD] is uninitialized, and the owner is an index

    // readHeroId: the byte goes into a slot that holds the file pointer.
    uint8_t heroByte[4];
    std::memcpy(heroByte, &ctx.filePointer, 4);
    f.Read(heroByte, 1);
    int32_t hero = heroByte[kBottomByte];
    if (hero == 0xFF) hero = -1;
    else if (version == kVersionRoE && hero == kRoeByteCatherine) hero = kHeroCatherine;
    else if (version == kVersionRoE && hero == kRoeByteGeneralKendal) hero = kHeroGeneralKendal;  // past the heroes
    const bool random = hero == -1;

    // The name: a 100-byte zeroed stack buffer, no length check; name[len] := 0. Up to 160 bytes the read only covers
    // locals that are not live yet (ENG: the padding buffer, an exception object, a string temporary; RUS has more room);
    // byte 160 is the saved NewfullMap pointer.
    f.Read(&arg[kTopByte], 1);
    uint8_t nameFlag = arg[kTopByte] != 0;  // [EBP-0xF], reused below as the skill level buffer
    const bool hasName = nameFlag != 0;
    uint8_t name[160];
    std::memset(name, 0, 100);
    if (hasName) {
        f.Read(arg, 4);
        const int32_t len = I32(arg);
        if (len < 0 || len >= 160) return kNotReproduced;
        const int r = f.Read(name, len);
        if (len > 100 && r != len) return kNotReproduced;  // stale stack bytes past the buffer would be copied
        name[len] = 0;
    }

    // Experience: RoE/AB — present if not 0; SoD — a flag and the value. In a campaign less than 40 is dropped.
    int32_t exp = 0;  // [EBP-0x14]
    if (version == kVersionRoE || version == kVersionAB) {
        f.Read(arg, 4);
        exp = I32(arg);
        arg[kTopByte] = exp != 0 && !(g.campaign && exp < 40);
    } else {
        f.Read(&arg[kTopByte], 1);
        arg[kTopByte] = arg[kTopByte] != 0;
        if (arg[kTopByte]) {
            uint8_t e[4] = {};  // uninitialized in the original before this read
            const int r = f.Read(e, 4);
            // A short read leaves (part of) the value undefined; in a campaign it decides the flag, which a later short
            // read can turn into a list count.
            if (Short(r, 4) && g.campaign) return kNotReproduced;
            exp = I32(e);
            if (g.campaign && exp < 40) arg[kTopByte] = 0;
        }
    }
    const bool customExp = arg[kTopByte] != 0;

    // The hero index. Owners outside 0..7 index other fields of the game object and other globals (−1 is modelled for
    // heroMaybe only: prisons).
    const int32_t player = int8_t(owner);  // MOVSX
    int32_t index = hero;
    if (random) {
        if (player < 0 || player >= kPlayerCount) return kNotReproduced;
        int32_t& lobby = g.lobbyHeroes[size_t(player)];
        if (lobby != -1) {
            index = lobby;
            lobby = -1;
        } else {
            index = StartingHeroId(s, g, g.townType[size_t(player)], player, *ctx.rng);
            if (index == -1) return kNotReproduced;
        }
    }
    int32_t* maybe = player == -1 ? &g.heroMaybeBefore
                     : player >= 0 && player < kPlayerCount ? &g.heroMaybe[size_t(player)]
                                                            : nullptr;
    if (!maybe) return kNotReproduced;
    if (*maybe == -1) *maybe = index;
    if (index < 0 || index >= kHeroCount) return kNotReproduced;  // a setup past the 156 (RoE 0x81, the lobby)

    const size_t base = size_t(index) * kHeroSetupSize;
    uint8_t* p = s.Setup(index);
    std::memcpy(p + 0x08, &identifier, 4);
    p[0x00] = owner;
    std::memcpy(p + 0x04, &index, 4);
    o.setup = uint32_t(index);
    if (hasName) {
        p[0x0C] = 1;
        // strcpy(+0x0D, name): the field holds 12 characters; a longer name runs over the experience, portrait and
        // skill fields (at most 160 bytes, so not into the biography).
        std::memcpy(p + 0x0D, name, std::strlen(reinterpret_cast<const char*>(name)) + 1);
    }
    if (customExp) {
        p[0x1A] = 1;
        std::memcpy(p + 0x1C, &exp, 4);
    }

    f.Read(&arg[kTopByte], 1);  // portrait (a random hero's only in a campaign)
    if (arg[kTopByte]) {
        f.Read(&arg[kTopByte], 1);
        if (!random || g.campaign) {
            p[0x20] = 1;
            p[0x21] = arg[kTopByte];
        }
    }

    f.Read(&arg[kTopByte], 1);  // secondary skills: no limit of 8, ids at +0x28+i and levels at +0x30+i
    if (arg[kTopByte]) {
        p[0x22] = 1;
        f.Read(arg, 4);
        std::memcpy(p + 0x24, arg, 4);
        if (I32(arg) > 0) {
            int32_t i = 0;
            do {
                f.Read(&arg[kTopByte], 1);
                if (!Put(s, base + 0x28 + size_t(i), &arg[kTopByte], 1)) return kNotReproduced;
                f.Read(&nameFlag, 1);
                if (!Put(s, base + 0x30 + size_t(i), &nameFlag, 1)) return kNotReproduced;
                ++i;
            } while (i < I32(p + 0x24));  // re-read every iteration
        }
    }

    f.Read(&arg[kTopByte], 1);  // army (the version argument decides the type size)
    if (arg[kTopByte]) {
        p[0x38] = 1;
        uint8_t typeWord[2] = {}, countWord[2] = {};  // [EBP-0x10], [EBP-0x16]: uninitialized before the first read
        for (size_t k = 0; k < size_t(game::kArmySlotCount); ++k) {
            int32_t type;
            if (version == kVersionRoE) {
                f.Read(&arg[kTopByte], 1);
                type = int8_t(arg[kTopByte]);
            } else {
                f.Read(typeWord, 2);
                type = int16_t(typeWord[0] | typeWord[1] << 8);
            }
            std::memcpy(p + 0x3C + 4 * k, &type, 4);
            f.Read(countWord, 2);
            std::memcpy(p + 0x58 + 2 * k, countWord, 2);
        }
    }

    f.Read(&ver[kTopByte], 1);  // formation
    p[0x66] = ver[kTopByte] != 0;

    f.Read(&ver[kTopByte], 1);  // artifacts: 19 slots with the map version SoD, otherwise 18; only the ids are written
    if (ver[kTopByte]) {
        p[0x67] = 1;
        auto readArt = [&]() -> int32_t {
            if (version == kVersionRoE) {
                f.Read(&ver[kTopByte], 1);
                return int8_t(ver[kTopByte]);
            }
            f.Read(&arg[kHighWord], 2);
            return int16_t(arg[kHighWord] | arg[kTopByte] << 8);
        };
        // RoE / AB have no fifth misc slot (18).
        const size_t slots = version == kVersionSoD ? game::kArtifactSlotCount : game::kArtifactSlotCount - 1;
        for (size_t k = 0; k < slots; ++k) {
            const int32_t id = readArt();
            std::memcpy(p + 0x68 + 8 * k, &id, 4);
        }
        f.Read(&ver[kHighWord], 2);
        p[0x300] = ver[kHighWord];  // the low byte of the backpack count
        if (p[0x300] != 0) {
            // 64 entries fit before +0x300; the 65th overwrites the count itself (re-read every iteration).
            int i = 0;
            do {
                const int32_t id = readArt();
                if (!Put(s, base + 0x100 + 8 * size_t(i), &id, 4)) return kNotReproduced;
                ++i;
            } while (i < s.heroSetups[base + 0x300]);
        }
        const int32_t catapult = kCatapult, none = -1;  // slot 16
        std::memcpy(p + 0xE8, &catapult, 4);
        std::memcpy(p + 0xEC, &none, 4);
    }

    f.Read(&ver[kTopByte], 1);  // patrol radius
    p[0x305] = ver[kTopByte];

    // [EBP-0x24..-0x1C]: the spell buffer. Its bytes 4..7 become the high bits of the position words below; only the
    // spell reads define them (uninitialized otherwise — 0 here).
    uint8_t frame[12] = {};
    if (version != kVersionRoE) {
        f.Read(&ver[kTopByte], 1);  // biography
        if (ver[kTopByte]) {
            p[0x306] = 1;
            std::string bio;
            if (!ReadLengthPrefixedString(f, bio)) return kNotReproduced;
            s.biographies[size_t(index)] = bio;
        }

        f.Read(&ver[kTopByte], 1);  // gender: −1 keeps the default
        if (int8_t(ver[kTopByte]) != -1) {
            const int32_t gender = int8_t(ver[kTopByte]);
            std::memcpy(p + 0x318, &gender, 4);
        }

        if (version == kVersionAB) {  // one spell: 0xFE — none given; 0xFF — an empty set (ENG only)
            f.Read(&ver[kTopByte], 1);
            const int32_t spell = int8_t(ver[kTopByte]);
            if (spell != -2) {
                p[0x31C] = 1;
                std::memset(frame, 0, sizeof frame);
                std::memset(p + 0x320, 0, 12);
                const bool none = spell == -1 && !g.rus;  // RUS has no CMP ECX,-1 here
                if (!none) {
                    if (uint32_t(spell) >= uint32_t(game::kHeroSpellCount))
                        return kNotReproduced;  // bitset<70>::set throws std::out_of_range
                    p[0x320 + size_t(spell >> 3)] |= uint8_t(1 << (spell & 7));
                }
            }
        } else {
            f.Read(&ver[kTopByte], 1);  // spells: bits 0..69, the rest of the bitset is left alone
            if (ver[kTopByte]) {
                p[0x31C] = 1;
                f.Read(frame, 9);
                for (int i = 0; i < game::kHeroSpellCount; ++i) {
                    const uint8_t m = uint8_t(1 << (i & 7));
                    if ((frame[i >> 3] >> (i & 7)) & 1) p[0x320 + size_t(i >> 3)] |= m;
                    else p[0x320 + size_t(i >> 3)] &= uint8_t(~m);
                }
            }
            f.Read(&ver[kTopByte], 1);  // primary skills
            if (ver[kTopByte]) {
                p[0x32C] = 1;
                for (size_t k = 0; k < size_t(game::kPrimarySkillCount); ++k) {
                    f.Read(&ver[kTopByte], 1);
                    p[0x32D + k] = ver[kTopByte];
                }
            }
        }
    }

    uint8_t pad[16];
    if (Short(f.Read(pad, 16), 16)) return -1;

    s.heroOwner[size_t(index)] = t.type == kPrisonObject ? uint8_t(kHeroOwnerPrison) : owner;  // a prison's hero belongs to nobody yet
    int32_t x, y;
    if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
    // +0x301: x in bits 0..9 of a word; +0x303: y in bits 0..9, z in bits 10..13. The other bits come from the stack.
    uint16_t wx = uint16_t(frame[4] | frame[5] << 8), wy = uint16_t(frame[6] | frame[7] << 8);
    wx = uint16_t((wx & 0xFC00) | (x & kPointCoordMask));
    wy = uint16_t((wy & 0xC000) | (y & kPointCoordMask) | (o.z & kPointZMask) << kPointCoordBits);
    std::memcpy(p + 0x301, &wx, 2);
    std::memcpy(p + 0x303, &wy, 2);
    return 0;
}

}  // namespace h3::map
