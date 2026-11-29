#include "h3/map/h3m_towns.h"

#include <cstring>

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
        if (ReadTownTimedEvent(f, e.event, ctx.version, &complete) == kNotReproduced) return kNotReproduced;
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
        bool sample = false;
        if (alignment != -1) {
            if (alignment < 0 || alignment > game::kPlayerCount - 1) return kNotReproduced;  // past the 8 player slots
            const size_t slot = kSlotOffset + kSlotSize * size_t(alignment);
            sample = ctx.header->U8(slot) != 0 || ctx.header->U8(slot + 1) != 0;
        }
        if (sample) {
            t.type = ctx.townTypes[size_t(alignment)];
        } else if (t.owner != 0xFF) {
            const int8_t owner = int8_t(t.owner);
            if (owner < 0 || owner > game::kPlayerCount - 1) return kNotReproduced;  // reads past playersInfo.townType
            t.type = ctx.townTypes[size_t(owner)];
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
