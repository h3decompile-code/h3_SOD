#include "h3/map/h3m_heroes.h"

#include <array>
#include <climits>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {

using game::kHeroCount;
using HC = content::HeroClass;
using content::Raw;

constexpr int32_t kPrisonObject = Raw(content::ObjectType::Prison);
constexpr int32_t kCatapult = Raw(content::ArtifactId::Catapult);
constexpr int64_t kSetupHeroMaybeAt = 0x1a4;
constexpr int64_t kGameSetups = 0xa4;         // the 156 hero setups (game+0xa4, 0x334 bytes each)
constexpr int64_t kGameHeroOwner = 0x4df18;   // m_heroOwner[156]  // SGameSetupOptions: the first heroes (m_startingHero[8])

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

}  // namespace

bool BeforeSetupContainer(size_t k) {
    constexpr size_t kCampaign = 0x04;                                 // SCampaign at game+0x1f458
    constexpr size_t kFileName = kCampaign + 0x14, kStringBytes = 0x10;  // m_campaignFilename
    constexpr size_t kVectors = kCampaign + 0x3c, kVectorBytes = 4 * 0x10;  // carry-over heroes, artifacts, scores, assigned
    constexpr size_t kBlackMarkets = 0x1f680 - size_t(kGameBeforeSetup), kVectorSize = 0x10;
    return (k >= kFileName && k < kFileName + kStringBytes) || (k >= kVectors && k < kVectors + kVectorBytes) ||
           (k >= kBlackMarkets && k < kBlackMarkets + kVectorSize);
}

namespace {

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

    // Inlined here: readHeroId GOG 0x4ba1c0 (the byte goes into a slot that holds the file pointer).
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
    int32_t mapVersion = version;  // g_game->m_mapHeader.m_version (the same value unless written below)
    int32_t* maybe = player == -1 ? &g.heroMaybeBefore
                     : player >= 0 && player < kPlayerCount ? &g.heroMaybe[size_t(player)]
                                                            : nullptr;
    if (!maybe) {
        // GOG 0x50235c: m_startingHero[owner] at game+0x1f844 + 4*owner, unchecked (GF-IO-03): owners -105..-2 read the
        // setup record before the first heroes (the town types for -101..-94), 8 and 9 its last 8 bytes (the starting
        // bonuses and 4 unknown bytes), 10..127 mapInfo's bytes. A dword of -1 there takes the hero id (GF-IO-03a): 8
        // with four random starting bonuses, a random town type, mapInfo's -1 fields. Not reproduced: the owners
        // -128..-106 (game fields before the setup record: the system id, the merchant, the black market vector's
        // heap pointers, the grail, the game version) and mapInfo's containers (heap pointers).
        int32_t first = 0;
        const int64_t at = kGameSetup + kSetupHeroMaybeAt + int64_t(sizeof(int32_t)) * player;
        if (!GameSetupOrHeaderI32(ctx, at, first)) return kNotReproduced;
        if (first == -1) {
            if (!SetGameSetupOrHeaderI32(ctx, at, index)) return kNotReproduced;
            // Owner 10's dword is mapInfo's version: from the artifacts on the reader tests
            // g_game->m_mapHeader.m_version (the army the version argument), so the hero id written is the version.
            if (at == kGameHeader) mapVersion = index;
        }
    } else if (*maybe == -1) {
        *maybe = index;
    }
    // The record is game + 0xa4 + index*0x334, unchecked (GF-IO-03c, BT-Q7-4). Past the 156 setups it lies on what
    // follows them (PastSetupByte): 156 (RoE's 0x81, General Kendal; SoD's 0x9c) on the game fields before
    // SGameSetupOptions (ctx.beforeSetup) and the setup record, 157 on the setup record's tail and mapInfo, 158..166 on
    // mapInfo's tail, NewfullMap and the players' records (their containers and the players: refused at the first such
    // byte), 167+ on the hero records (ctx.heroes), which setupOrigData and randomizeHeroPool have filled before
    // newMap's loadMap. Negative ids (a lobby value) are not reproduced.
    if (index < 0) return kNotReproduced;
    const bool past = index >= kHeroCount;
    const size_t base = size_t(index) * kHeroSetupSize;
    const int64_t at0 = kGameSetups + int64_t(index) * int64_t(kHeroSetupSize);
    bool lost = false;  // a record byte the context does not hold was read
    // The hero records a past-the-setups write reaches, in the exe's layout while the record is read (HeroToBytes);
    // put back with HeroFromBytes (commit) before the reader returns.
    std::vector<std::pair<size_t, std::array<uint8_t, game::kHeroStateSize>>> staged;
    auto pastByte = [&](int64_t at) -> uint8_t* {
        if (at >= kGameBeforeSetup && at < kGameBeforeSetup + int64_t(kGameBeforeSetupSize))
            return ctx.beforeSetup ? &(*ctx.beforeSetup)[size_t(at - kGameBeforeSetup)] : nullptr;
        if (uint8_t* p = GameSetupOrHeaderBytePtr(ctx, at)) return p;
        if (!ctx.heroes || at < int64_t(game::kGameHeroes)) return nullptr;
        const int64_t rel = at - int64_t(game::kGameHeroes);
        const size_t i = size_t(rel / int64_t(game::kHeroStateSize)), in = size_t(rel % int64_t(game::kHeroStateSize));
        if (i >= ctx.heroes->size() || i >= size_t(kHeroCount)) return nullptr;
        if (in >= game::kHeroBiographyOffset && in < game::kHeroBiographyOffset + game::kHeroBiographySize)
            return nullptr;  // a VC6 std::string: its allocator byte and heap pointer
        for (auto& e : staged)
            if (e.first == i) return &e.second[in];
        staged.emplace_back(i, std::array<uint8_t, game::kHeroStateSize>{});
        game::HeroToBytes((*ctx.heroes)[i], staged.back().second.data());
        return &staged.back().second[in];
    };
    // A container byte of the before-setup block keeps its value or the write is not reproduced (a heap pointer).
    auto containerChanged = [&](int64_t at, uint8_t v, const uint8_t* p) {
        return at >= kGameBeforeSetup && at < kGameBeforeSetup + int64_t(kGameBeforeSetupSize) &&
               BeforeSetupContainer(size_t(at - kGameBeforeSetup)) && *p != v;
    };
    auto commit = [&] {
        for (const auto& e : staged) {
            game::HeroFromBytes(e.second.data(), (*ctx.heroes)[e.first]);
            // getStartingHeroId reads the class from the record (+0x30): the copy ours keeps for it follows.
            if (ctx.start) ctx.start->heroClasses[e.first] = (*ctx.heroes)[e.first].heroClass;
        }
        staged.clear();
    };
    auto bytePtr = [&](size_t off) -> uint8_t* {
        return past ? pastByte(at0 + int64_t(off)) : &s.heroSetups[base + off];
    };
    auto put = [&](size_t off, const void* v, size_t n) -> bool {
        if (!past) return Put(s, base + off, v, n);
        for (size_t k = 0; k < n; ++k) {
            const uint8_t* p = bytePtr(off + k);
            if (!p || containerChanged(at0 + int64_t(off + k), static_cast<const uint8_t*>(v)[k], p)) return false;
        }
        for (size_t k = 0; k < n; ++k) *bytePtr(off + k) = static_cast<const uint8_t*>(v)[k];
        return true;
    };
    auto putb = [&](size_t off, uint8_t v) { return put(off, &v, 1); };
    auto getb = [&](size_t off) -> uint8_t {
        const uint8_t* b = past ? bytePtr(off) : (base + off < s.heroSetups.size() ? &s.heroSetups[base + off] : nullptr);
        if (!b) {
            lost = true;
            return 0;
        }
        return *b;
    };
    auto get32 = [&](size_t off) {
        uint32_t v = 0;
        for (size_t k = 0; k < sizeof v; ++k) v |= uint32_t(getb(off + k)) << (CHAR_BIT * k);
        return int32_t(v);
    };
    if (!put(0x08, &identifier, 4)) return kNotReproduced;
    if (!putb(0x00, uint8_t(owner))) return kNotReproduced;
    if (!put(0x04, &index, 4)) return kNotReproduced;
    o.setup = uint32_t(index);
    if (hasName) {
        if (!putb(0x0C, uint8_t(1))) return kNotReproduced;
        // strcpy(+0x0D, name): the field holds 12 characters; a longer name runs over the experience, portrait and
        // skill fields (at most 160 bytes, so not into the biography).
        if (!put(0x0D, name, std::strlen(reinterpret_cast<const char*>(name)) + 1)) return kNotReproduced;
    }
    if (customExp) {
        if (!putb(0x1A, uint8_t(1))) return kNotReproduced;
        if (!put(0x1C, &exp, 4)) return kNotReproduced;
    }

    f.Read(&arg[kTopByte], 1);  // portrait (a random hero's only in a campaign)
    if (arg[kTopByte]) {
        f.Read(&arg[kTopByte], 1);
        if (!random || g.campaign) {
            if (!putb(0x20, uint8_t(1))) return kNotReproduced;
            if (!putb(0x21, uint8_t(arg[kTopByte]))) return kNotReproduced;
        }
    }

    f.Read(&arg[kTopByte], 1);  // secondary skills: no limit of 8, ids at +0x28+i and levels at +0x30+i
    if (arg[kTopByte]) {
        if (!putb(0x22, uint8_t(1))) return kNotReproduced;
        f.Read(arg, 4);
        if (!put(0x24, arg, 4)) return kNotReproduced;
        if (I32(arg) > 0) {
            int32_t i = 0;
            do {
                f.Read(&arg[kTopByte], 1);
                if (!put(0x28 + size_t(i), &arg[kTopByte], 1)) return kNotReproduced;
                f.Read(&nameFlag, 1);
                if (!put(0x30 + size_t(i), &nameFlag, 1)) return kNotReproduced;
                ++i;
            } while (!lost && i < get32(0x24));  // re-read every iteration
            if (lost) return kNotReproduced;
        }
    }

    f.Read(&arg[kTopByte], 1);  // army (the version argument decides the type size)
    if (arg[kTopByte]) {
        if (!putb(0x38, uint8_t(1))) return kNotReproduced;
        uint8_t typeWord[2] = {}, countWord[2] = {};  // [EBP-0x10], [EBP-0x16]: uninitialized before the first read
        // Which of their bytes a read has defined: a short read (a cut file) keeps the earlier bytes, and before the
        // first read those are the stack's (H3_FULL: the image wrote count words 0x008b) - not reproduced.
        bool typeDefined[2] = {}, countDefined[2] = {};
        auto define = [](bool (&defined)[2], int r) {
            for (int i = 0; i < 2; ++i) defined[i] = defined[i] || i < r;
            return defined[0] && defined[1];
        };
        for (size_t k = 0; k < size_t(game::kArmySlotCount); ++k) {
            int32_t type;
            if (version == kVersionRoE) {
                f.Read(&arg[kTopByte], 1);
                type = int8_t(arg[kTopByte]);
            } else {
                if (!define(typeDefined, f.Read(typeWord, 2))) return kNotReproduced;
                type = int16_t(typeWord[0] | typeWord[1] << 8);
            }
            if (!put(0x3C + 4 * k, &type, 4)) return kNotReproduced;
            if (!define(countDefined, f.Read(countWord, 2))) return kNotReproduced;
            if (!put(0x58 + 2 * k, countWord, 2)) return kNotReproduced;
        }
    }

    f.Read(&ver[kTopByte], 1);  // formation
    if (!putb(0x66, uint8_t(ver[kTopByte] != 0))) return kNotReproduced;

    f.Read(&ver[kTopByte], 1);  // artifacts: 19 slots with the map mapVersion SoD, otherwise 18; only the ids are written
    if (ver[kTopByte]) {
        if (!putb(0x67, uint8_t(1))) return kNotReproduced;
        auto readArt = [&]() -> int32_t {
            if (mapVersion == kVersionRoE) {
                f.Read(&ver[kTopByte], 1);
                return int8_t(ver[kTopByte]);
            }
            f.Read(&arg[kHighWord], 2);
            return int16_t(arg[kHighWord] | arg[kTopByte] << 8);
        };
        // RoE / AB have no fifth misc slot (18).
        const bool allSlots = mapVersion == kVersionSoD || mod::SodSpAllWornSlots(ctx.mapKind);
        const size_t slots = allSlots ? game::kArtifactSlotCount : game::kArtifactSlotCount - 1;
        for (size_t k = 0; k < slots; ++k) {
            const int32_t id = readArt();
            if (!put(0x68 + 8 * k, &id, 4)) return kNotReproduced;
        }
        f.Read(&ver[kHighWord], 2);
        if (!putb(0x300, uint8_t(ver[kHighWord]))) return kNotReproduced;  // the low byte of the backpack count
        if (getb(0x300) != 0) {
            // 64 entries fit before +0x300; the 65th overwrites the count itself (re-read every iteration).
            int i = 0;
            do {
                const int32_t id = readArt();
                if (!put(0x100 + 8 * size_t(i), &id, 4)) return kNotReproduced;
                ++i;
            } while (!lost && i < getb(0x300));
            if (lost) return kNotReproduced;
        }
        const int32_t catapult = kCatapult, none = -1;  // slot 16
        if (!put(0xE8, &catapult, 4)) return kNotReproduced;
        if (!put(0xEC, &none, 4)) return kNotReproduced;
    }

    f.Read(&ver[kTopByte], 1);  // patrol radius
    if (!putb(0x305, uint8_t(ver[kTopByte]))) return kNotReproduced;

    // [EBP-0x24..-0x1C]: the spell buffer. Its bytes 4..7 become the high bits of the position words below; only the
    // spell reads define them (uninitialized otherwise — 0 here).
    uint8_t frame[12] = {};
    if (mapVersion != kVersionRoE) {
        f.Read(&ver[kTopByte], 1);  // biography
        if (ver[kTopByte]) {
            if (!putb(0x306, uint8_t(1))) return kNotReproduced;
            std::string bio;
            if (!ReadLengthPrefixedString(f, bio)) return kNotReproduced;
            if (past) return kNotReproduced;  // a std::string assigned over the bytes there (+0x224): their pointer
            s.biographies[size_t(index)] = bio;
        }

        f.Read(&ver[kTopByte], 1);  // gender: −1 keeps the default
        if (int8_t(ver[kTopByte]) != -1) {
            const int32_t gender = int8_t(ver[kTopByte]);
            if (!put(0x318, &gender, 4)) return kNotReproduced;
        }

        if (mapVersion == kVersionAB) {  // one spell: 0xFE — none given; 0xFF — an empty set (ENG only)
            f.Read(&ver[kTopByte], 1);
            const int32_t spell = int8_t(ver[kTopByte]);
            if (spell != -2) {
                if (!putb(0x31C, uint8_t(1))) return kNotReproduced;
                std::memset(frame, 0, sizeof frame);
                static constexpr uint8_t kZero12[12] = {};
                if (!put(0x320, kZero12, 12)) return kNotReproduced;
                const bool none = spell == -1 && !g.rus;  // RUS has no CMP ECX,-1 here
                if (!none) {
                    if (uint32_t(spell) >= uint32_t(game::kHeroSpellCount))
                        return kNotReproduced;  // bitset<70>::set throws std::out_of_range
                    if (!putb(0x320 + size_t(spell >> 3), uint8_t(getb(0x320 + size_t(spell >> 3)) | 1 << (spell & 7))))
                        return kNotReproduced;
                }
            }
        } else {
            f.Read(&ver[kTopByte], 1);  // spells: bits 0..69, the rest of the bitset is left alone
            if (ver[kTopByte]) {
                if (!putb(0x31C, uint8_t(1))) return kNotReproduced;
                // A short read leaves the buffer's other bytes as the stack held them (uninitialized): their bits would
                // be copied into the spells.
                if (Short(f.Read(frame, 9), 9)) return kNotReproduced;
                for (int i = 0; i < game::kHeroSpellCount; ++i) {
                    const uint8_t m = uint8_t(1 << (i & 7));
                    const size_t at = 0x320 + size_t(i >> 3);
                    const uint8_t b = getb(at);
                    if (!putb(at, (frame[i >> 3] >> (i & 7)) & 1 ? uint8_t(b | m) : uint8_t(b & ~m))) return kNotReproduced;
                }
            }
            f.Read(&ver[kTopByte], 1);  // primary skills
            if (ver[kTopByte]) {
                if (!putb(0x32C, uint8_t(1))) return kNotReproduced;
                for (size_t k = 0; k < size_t(game::kPrimarySkillCount); ++k) {
                    f.Read(&ver[kTopByte], 1);
                    if (!putb(0x32D + k, uint8_t(ver[kTopByte]))) return kNotReproduced;
                }
            }
        }
    }

    if (lost) return kNotReproduced;  // the spell bits of a byte the context does not hold

    uint8_t pad[16];
    if (Short(f.Read(pad, 16), 16)) {
        commit();
        return -1;
    }

    const uint8_t heroOwner = t.type == kPrisonObject ? uint8_t(kHeroOwnerPrison) : owner;  // a prison's hero belongs to nobody yet
    if (past) {
        // m_heroOwner[id] (game+0x4df18 + id): 156.. are the bytes of heroMayBeHiredBy (156 its first).
        uint8_t* b = GameTailByte(s, ctx.tail, kGameHeroOwner + index);
        if (!b) return kNotReproduced;
        *b = heroOwner;
    } else {
        s.heroOwner[size_t(index)] = heroOwner;
    }
    int32_t x, y;
    if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
    // +0x301: x in bits 0..9 of a word; +0x303: y in bits 0..9, z in bits 10..13. The other bits come from the stack.
    uint16_t wx = uint16_t(frame[4] | frame[5] << 8), wy = uint16_t(frame[6] | frame[7] << 8);
    wx = uint16_t((wx & 0xFC00) | (x & kPointCoordMask));
    wy = uint16_t((wy & 0xC000) | (y & kPointCoordMask) | (o.z & kPointZMask) << kPointCoordBits);
    if (!put(0x301, &wx, 2)) return kNotReproduced;
    if (!put(0x303, &wy, 2)) return kNotReproduced;
    commit();
    return 0;
}

}  // namespace h3::map
