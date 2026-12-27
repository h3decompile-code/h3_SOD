#include "h3/map/h3m_towns.h"

#include <climits>
#include <cstring>

#include "h3/map/h3m_heroes.h"
#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

bool Short(int r, uint32_t n) { return uint32_t(r) < n; }  // CMP EAX,n; JC: the unsigned check of the original

// The town types PickAlignment draws from: all nine, or all but the Conflux.
constexpr int kAllTownTypes = (1 << game::kTownTypeCount) - 1;  // 0x1FF
constexpr int kTownTypesButConflux = kAllTownTypes & ~(1 << content::Raw(content::TownType::Conflux));  // 0xFF
constexpr int32_t kRandomTownObject = content::Raw(content::ObjectType::RandomTown);

// 9 file bytes into a bitset<70>, bit by bit (bits 70 and 71 of the bytes are ignored).
void SetSpells(std::bitset<game::kHeroSpellCount>& b, const uint8_t* bytes) {
    for (size_t i = 0; i < size_t(game::kHeroSpellCount); ++i) b[i] = ((bytes[i >> 3] >> (i & 7)) & 1) != 0;
}

}  // namespace

namespace {

// SGameSetupOptions' fields laid over the record: the town types at +0x10, the bytes before the first heroes at +0x1a0,
// the first heroes at +0x1a4.
constexpr int64_t kSetupBytes = kSetupRecordSize, kSetupTownTypes = 0x10;
constexpr int64_t kSetupHeroMaybeBefore = 0x1a0, kSetupHeroMaybe = 0x1a4;
constexpr int64_t kDword = sizeof(int32_t);
constexpr int64_t kPlayerDwords = kDword * game::kPlayerCount;  // a dword per player (town types, first heroes)

// mapInfo's containers: the placeholders' vector, the custom heroes' map with the name and description strings, and
// each player slot's heroes vector from +0x34 of the slot.
constexpr size_t kPlaceholdersAt = 0x20, kPlaceholdersEnd = 0x30;
constexpr size_t kCustomHeroesAt = 0x2C0, kStringsEnd = 0x2F0;
constexpr size_t kSlotHeroesAt = 0x34;

}  // namespace

// The placeholders (+0x20), each slot's heroes (+0x34 of the slot), the custom heroes, the name and the description
// (+0x2C0..+0x2EF).
bool HeaderContainerByte(size_t off) {
    if (off >= kPlaceholdersAt && off < kPlaceholdersEnd) return true;
    if (off >= kCustomHeroesAt && off < kStringsEnd) return true;
    if (off >= kSlotOffset && off < kSlotOffset + kSlotSize * game::kPlayerCount)
        return (off - kSlotOffset) % kSlotSize >= kSlotHeroesAt;
    return false;
}

bool GameSetupOrHeaderByte(const ObjectReadContext& ctx, int64_t at, int& out) {
    if (at >= kGameSetup && at < kGameSetup + kSetupBytes) {
        const int64_t off = at - kGameSetup;
        uint8_t bytes[kDword];
        // The town types of the players 0..7 need no record.
        const bool townType = off >= kSetupTownTypes && off < kSetupTownTypes + kPlayerDwords;
        if (!ctx.setup && !townType) return false;
        if (townType) {
            const auto& types = ctx.start ? ctx.start->townType : ctx.townTypes;  // the live copy (GF-IO-03a writes it)
            std::memcpy(bytes, &types[size_t((off - kSetupTownTypes) / kDword)], kDword);
            out = bytes[(off - kSetupTownTypes) % kDword];
        } else if (ctx.start && off >= kSetupHeroMaybeBefore && off < kSetupHeroMaybe) {
            std::memcpy(bytes, &ctx.start->heroMaybeBefore, kDword);
            out = bytes[off - kSetupHeroMaybeBefore];
        } else if (ctx.start && off >= kSetupHeroMaybe && off < kSetupHeroMaybe + kPlayerDwords) {
            std::memcpy(bytes, &ctx.start->heroMaybe[size_t((off - kSetupHeroMaybe) / kDword)], kDword);
            out = bytes[(off - kSetupHeroMaybe) % kDword];
        } else {
            out = (*ctx.setup)[size_t(off)];
        }
        return true;
    }
    if (ctx.header && at >= kGameHeader && at < kGameHeader + int64_t(kHeaderSize)) {
        const size_t off = size_t(at - kGameHeader);
        if (HeaderContainerByte(off)) return false;
        out = ctx.header->U8(off);
        return true;
    }
    // GF-IO-01c: a sample player of -18 and below reads its slot bytes from m_heroSetup (game+0xa4, 156 x 0x334): the
    // map's hero setups, read before the map's objects (the biography strings are VC6 std::string: heap).
    constexpr int64_t kGameHeroSetups = 0xa4;
    if (ctx.scenario && at >= kGameHeroSetups && at < kGameHeroSetups + int64_t(ctx.scenario->heroSetups.size())) {
        const size_t off = size_t(at - kGameHeroSetups);
        const size_t in = off % kHeroSetupSize;
        constexpr size_t kVcStringBytes = 16;
        if (in >= kBiographyOffset && in < kBiographyOffset + kVcStringBytes) return false;
        out = ctx.scenario->heroSetups[off];
        return true;
    }
    return false;
}

bool GameSetupOrHeaderI32(const ObjectReadContext& ctx, int64_t at, int32_t& out) {
    uint32_t v = 0;
    for (int k = 0; k < kDword; ++k) {
        int b = 0;
        if (!GameSetupOrHeaderByte(ctx, at + k, b)) return false;
        v |= uint32_t(b) << (CHAR_BIT * k);
    }
    out = int32_t(v);
    return true;
}

// Where the game byte at `at` lives for a write: a byte of a live dword (town types, first heroes), of the setup
// record or of mapInfo; nullptr where the read would be refused or the record is read-only here.
uint8_t* GameSetupOrHeaderBytePtr(const ObjectReadContext& ctx, int64_t at) {
    if (at >= kGameSetup && at < kGameSetup + kSetupBytes) {
        const int64_t off = at - kGameSetup;
        auto in = [](auto& dword, int64_t k) { return reinterpret_cast<uint8_t*>(&dword) + k; };
        if (off >= kSetupTownTypes && off < kSetupTownTypes + kPlayerDwords)
            return ctx.start ? in(ctx.start->townType[size_t((off - kSetupTownTypes) / kDword)], (off - kSetupTownTypes) % kDword)
                             : nullptr;
        if (!ctx.setup) return nullptr;
        if (ctx.start && off >= kSetupHeroMaybeBefore && off < kSetupHeroMaybe)
            return in(ctx.start->heroMaybeBefore, off - kSetupHeroMaybeBefore);
        if (ctx.start && off >= kSetupHeroMaybe && off < kSetupHeroMaybe + kPlayerDwords)
            return in(ctx.start->heroMaybe[size_t((off - kSetupHeroMaybe) / kDword)], (off - kSetupHeroMaybe) % kDword);
        return &(*ctx.setup)[size_t(off)];
    }
    if (ctx.header && ctx.writableHeader && at >= kGameHeader && at < kGameHeader + int64_t(kHeaderSize)) {
        const size_t off = size_t(at - kGameHeader);
        if (HeaderContainerByte(off)) return nullptr;
        return &ctx.writableHeader->raw[off];
    }
    return nullptr;
}

bool SetGameSetupOrHeaderI32(const ObjectReadContext& ctx, int64_t at, int32_t v) {
    uint8_t* p[kDword];
    for (int k = 0; k < kDword; ++k) {
        p[k] = GameSetupOrHeaderBytePtr(ctx, at + k);
        if (!p[k]) return false;
    }
    for (int k = 0; k < kDword; ++k) *p[k] = uint8_t(uint32_t(v) >> (CHAR_BIT * k));
    return true;
}

int32_t PickAlignment(uint32_t mask, bool noRandom, Random& rng) {
    int n = 0;
    for (int i = 0; i < game::kTownTypeCount; ++i)
        if (mask & (1u << i)) ++n;
    int k = 1;
    if (!noRandom && n > 0) k = rng.Range(1, n);
    for (int i = 0; i < game::kTownTypeCount; ++i)
        if ((mask & (1u << i)) && --k == 0) return i;
    return 0;
}

int ReadTown(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    const size_t index = s.townSetups.size();
    o.setup = uint32_t(index);
    const ObjectTemplate& tp = (*ctx.templates)[o.templateIndex];
    TownSetup t;  // the stack record: an empty army, name and spell sets; the type starts as the template subtype
    t.type = tp.subtype;
    if (ctx.version != kVersionRoE) {  // the global version
        uint32_t id = 0;
        f.Read(&id, 4);  // not checked (into the file argument's slot; after a short read the next read fails)
        t.id = id;
    }
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.owner = b;
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.customName = b;
    if (b) {
        bool undefined = false;
        ReadString(f, t.name, &undefined);  // the result is not checked
        if (undefined) return kNotReproduced;
    }
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.customGarrison = b;
    if (b)
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            if (ctx.version == kVersionRoE) {  // the argument
                int8_t type = 0;
                f.Read(&type, 1);  // not checked
                t.garrison.types[k] = type;
            } else {
                int16_t type = 0;
                f.Read(&type, 2);  // not checked
                t.garrison.types[k] = type;
            }
            int16_t count = 0;
            if (Short(f.Read(&count, 2), 2)) return -1;
            t.garrison.counts[k] = count;
        }
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.formation = b;
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.customBuildings = b;
    if (b) {
        uint8_t bits[6] = {};
        if (Short(f.Read(bits, 6), 6)) return -1;
        std::memcpy(&t.built, bits, 6);
        if (Short(f.Read(bits, 6), 6)) return -1;
        std::memcpy(&t.disabled, bits, 6);
    } else {
        if (Short(f.Read(&b, 1), 1)) return -1;
        t.fort = b;
    }
    uint8_t spells[9] = {};
    if (ctx.version != kVersionRoE) {  // the global version
        f.Read(spells, 9);             // not checked (after a short read the next read fails)
        SetSpells(t.forcedSpells, spells);
    }
    if (Short(f.Read(spells, 9), 9)) return -1;
    SetSpells(t.possibleSpells, spells);
    int32_t count = 0;
    if (Short(f.Read(&count, 4), 4)) return -1;
    if (count > kMaxTownEvents) return kNotReproduced;

    // One stack temporary serves every event: the text and the buildings are reset each time, the other fields keep
    // the previous event's values where a read fails (the results of these reads only decide what is read next).
    TownEvent e;
    for (int32_t k = 0; k < count; ++k) {
        e.event.text.clear();
        e.buildings = 0;
        bool complete = false;
        if (ReadTownTimedEvent(f, e.event, ctx.version, &complete, ctx.filePointer) == kNotReproduced)
            return kNotReproduced;
        bool creatures = false;
        uint8_t bits[6] = {};
        if (!Short(f.Read(bits, 6), 6)) {
            std::memcpy(&e.buildings, bits, 6);
            if (!Short(f.Read(e.creatures, 14), 14)) {
                creatures = true;
                uint8_t pad[4];
                f.Read(pad, 4);  // not checked
            }
        }
        if (k == 0 && !(complete && creatures)) return kNotReproduced;  // fields never written: stack garbage
        e.town = uint8_t(index);  // the number of town setups, truncated to a byte
        s.townEvents.push_back(e);
    }

    int8_t alignment = -1;  // the sample player of a random town
    if (ctx.version >= kVersionSoD) {  // the argument
        uint8_t a = uint8_t(uint32_t(ctx.version) >> 24);  // the buffer is the high byte of the version argument
        f.Read(&a, 1);  // not checked
        alignment = int8_t(a);
    }
    if (tp.type == kRandomTownObject) {
        // GOG 0x502089..0x502162: the slot bytes at game+0x1f90c + 0x44*player (+1) and the town type at game+0x1f6b0 +
        // 4*player, the player a signed byte, both unchecked (GF-IO-01). Held: the setup, mapInfo, and the hero setups
        // (slot bytes of sample players -18..-128, GF-IO-01c). Not held (refused): the game fields between the hero
        // setups and the setup record (sample players -10..-17; an owner or sample player of -5 and below for the town
        // type), mapInfo's containers (sample player 8) and the fields after mapInfo (sample player 9 and above: the
        // world map's vectors, the player records as playerData::init leaves them, the hero records); the table is in
        // docs/findings.md (GF-IO-01c).
        constexpr int64_t kGameSlots = kGameHeader + int64_t(kSlotOffset), kGameTownTypes = kGameSetup + kSetupTownTypes;
        bool sample = false;
        if (alignment != -1) {
            int b0 = 0, b1 = 0;
            const int64_t at = kGameSlots + int64_t(kSlotSize) * alignment;
            if (!GameSetupOrHeaderByte(ctx, at, b0) || (b0 == 0 && !GameSetupOrHeaderByte(ctx, at + 1, b1)))
                return kNotReproduced;
            sample = b0 != 0 || b1 != 0;
        }
        if (sample) {
            if (!GameSetupOrHeaderI32(ctx, kGameTownTypes + kDword * alignment, t.type)) return kNotReproduced;
        } else if (t.owner != 0xFF) {
            const int8_t owner = int8_t(t.owner);
            if (!GameSetupOrHeaderI32(ctx, kGameTownTypes + kDword * owner, t.type)) return kNotReproduced;
        } else {
            const bool conflux = (ctx.resourceMode == 1 || ctx.resourceMode == 3) && ctx.mapKind >= 1;
            t.type = PickAlignment(conflux ? kAllTownTypes : kTownTypesButConflux, false, *ctx.rng);
        }
    }
    s.townSetups.push_back(std::move(t));
    uint8_t pad[3];
    return Short(f.Read(pad, 3), 3) ? -1 : 0;
}

}  // namespace h3::map
