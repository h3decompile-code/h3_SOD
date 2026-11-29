#include "h3/map/h3m_objects.h"

#include <cstdio>

#include "h3/game/adventure_data.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_towns.h"

namespace h3::map {

namespace {

// Remembers whether the original would have met a stream error (a read result of −1) inside the object.
class ErrorTrackingFile : public MapFile {
public:
    explicit ErrorTrackingFile(MapFile& f) : f_(f) {}
    int Read(void* buf, int n) override {
        const int r = f_.Read(buf, n);
        if (r < 0) error = true;
        return r;
    }
    bool error = false;

private:
    MapFile& f_;
};

bool Short(int r, uint32_t n) { return uint32_t(r) < n; }  // CMP EAX,n; JC: the unsigned check of the original

// readTreasureData 0x4ff4a0 (0x4ff1c0): message (its result is not checked), guards, 4 padding bytes. 0 or −1.
int ReadTreasure(MapFile& f, Treasure& t, int32_t version) {
    bool undefined = false;
    ReadString(f, t.message, &undefined);
    if (undefined) return kNotReproduced;
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    t.hasGuards = b != 0;
    if (t.hasGuards)
        for (int k = 0; k < 7; ++k) {
            if (version == kVersionRoE) {
                int8_t type = 0;
                f.Read(&type, 1);  // not checked
                t.guards.types[k] = type;
            } else {
                int16_t type = 0;
                f.Read(&type, 2);  // not checked
                t.guards.types[k] = type;
            }
            int16_t count = 0;
            if (Short(f.Read(&count, 2), 2)) return -1;
            t.guards.counts[k] = count;
        }
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// The common start of readArtifactData 0x4ff770, readSpellScrollData 0x4ff940 and readResourceData 0x4ffb20: setup
// := 0; "has message and guards"; a TreasureData is appended while there are fewer than 4000, and bit 31 plus bits
// 19..30 of setup then hold its index. 1 (appended), 0 (no data, or the list is full), −1.
int ReadTreasurePrefix(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    const size_t count = s.treasures.size();
    o.setup = 0;
    uint8_t has = 0;
    if (Short(f.Read(&has, 1), 1)) return -1;
    if (!has) return 0;
    Treasure t;
    const int r = ReadTreasure(f, t, version);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    if (count >= 4000) return 0;
    s.treasures.push_back(std::move(t));
    o.setup = (o.setup & 0x7FFFF) | 0x80000000u | uint32_t(count & 0xFFF) << 19;
    return 1;
}

int ReadArtifact(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    return ReadTreasurePrefix(f, o, s, version);
}

int ReadSpellScroll(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    const int r = ReadTreasurePrefix(f, o, s, version);
    if (r < 0) return r;
    uint8_t spell = 0;
    if (Short(f.Read(&spell, 1), 1)) return -1;
    o.setup = (o.setup & ~0xFFu) | spell;
    uint8_t pad[3];
    return Short(f.Read(pad, 3), 3) ? -1 : 0;
}

int ReadResource(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    const int r = ReadTreasurePrefix(f, o, s, version);
    if (r < 0) return r;
    uint32_t amount = 0;
    if (Short(f.Read(&amount, 4), 4)) return -1;
    o.setup = (o.setup & ~0x7FFFFu) | (amount & 0x7FFFF);
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// A count byte (signed) for one of the box's vectors: 0 clears it, a positive count resizes it (the elements are then
// overwritten by the reads), a negative one asks for about 4e9 elements (length_error in the original).
template <class T>
bool ResizeForCount(std::vector<T>& v, int8_t n) {
    if (n < 0) return false;
    v.resize(size_t(n));
    return true;
}

// NewfullMap::readBlackBox GOG 0x4ff6b0 (ENG 0x4ffd00, RUS 0x4ffa20): 0 or -1.
// kNotReproduced: a negative vector count, or more than 7 creatures, where the original writes past the army into its
// caller's stack frame.
int ReadBlackBox(MapFile& f, BlackBox& b, int32_t version) {
    uint8_t u8 = 0;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    b.hasTreasure = u8 != 0;
    if (b.hasTreasure) {
        const int r = ReadTreasure(f, b.treasure, version);
        if (r == kNotReproduced) return r;
        if (r != 0) return -1;
    }
    uint32_t u32 = 0;
    if (Short(f.Read(&u32, 4), 4)) return -1;
    b.experience = int32_t(u32);
    if (Short(f.Read(&u32, 4), 4)) return -1;
    b.mana = int32_t(u32);
    if (Short(f.Read(&u8, 1), 1)) return -1;
    b.morale = int8_t(u8);
    if (Short(f.Read(&u8, 1), 1)) return -1;
    b.luck = int8_t(u8);
    for (int k = 0; k < 7; ++k) {
        if (Short(f.Read(&u32, 4), 4)) return -1;
        b.resources[k] = int32_t(u32);
    }
    for (int k = 0; k < 4; ++k) {
        if (Short(f.Read(&u8, 1), 1)) return -1;
        b.primary[k] = u8;
    }
    if (Short(f.Read(&u8, 1), 1)) return -1;
    if (!ResizeForCount(b.skills, int8_t(u8))) return kNotReproduced;
    for (auto& sk : b.skills) {
        if (Short(f.Read(&u8, 1), 1)) return -1;
        sk.first = int8_t(u8);
        if (Short(f.Read(&u8, 1), 1)) return -1;
        sk.second = int8_t(u8);
    }
    if (Short(f.Read(&u8, 1), 1)) return -1;
    if (!ResizeForCount(b.artifacts, int8_t(u8))) return kNotReproduced;
    for (int32_t& a : b.artifacts) {
        if (version == kVersionRoE) {
            int8_t v = 0;
            f.Read(&v, 1);  // not checked
            a = v;
        } else {
            int16_t v = 0;
            f.Read(&v, 2);  // not checked
            a = v;
        }
    }
    if (Short(f.Read(&u8, 1), 1)) return -1;
    if (!ResizeForCount(b.spells, int8_t(u8))) return kNotReproduced;
    for (int32_t& sp : b.spells) {
        if (Short(f.Read(&u8, 1), 1)) return -1;
        sp = int8_t(u8);
    }
    if (Short(f.Read(&u8, 1), 1)) return -1;
    const int n = int8_t(u8);
    b.creatures = Army{};  // armyGroup::initialize
    if (n > 7) return kNotReproduced;
    for (int k = 0; k < n; ++k) {
        if (version == kVersionRoE) {
            int8_t type = 0;
            f.Read(&type, 1);  // not checked
            b.creatures.types[k] = type;
        } else {
            int16_t type = 0;
            f.Read(&type, 2);  // not checked
            b.creatures.types[k] = type;
        }
        int16_t count = 0;
        if (Short(f.Read(&count, 2), 2)) return -1;
        b.creatures.counts[k] = count;
    }
    uint8_t pad[8];
    return Short(f.Read(pad, 8), 8) ? -1 : 0;
}

// readBlackBoxData 0x500240 (0x4fff60), Pandora's box: setup bits 0..9 = the box's index while there are fewer than
// 400 boxes; otherwise setup stays 0 (the first box).
int ReadPandora(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    const size_t count = s.blackBoxes.size();
    o.setup = 0;
    BlackBox b;
    const int r = ReadBlackBox(f, b, version);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    if (count < 400) {
        s.blackBoxes.push_back(std::move(b));
        o.setup = (o.setup & ~0x3FFu) | uint32_t(count & 0x3FF);
    }
    return 0;
}

// readEventData 0x500f00 (0x500c20): the box, then players (bits 10..17), "for AI" (bit 18), "once only" (bit 19).
int ReadEvent(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    const size_t count = s.blackBoxes.size();
    o.setup = 0;
    BlackBox b;
    const int r = ReadBlackBox(f, b, version);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    uint8_t u8 = 0;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & 0xFFFC03FFu) | uint32_t(u8) << 10;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & 0xFFFBFFFFu) | uint32_t(u8 & 1) << 18;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & 0xFFF7FFFFu) | uint32_t(u8 & 1) << 19;
    if (count < 400) {
        s.blackBoxes.push_back(std::move(b));
        o.setup = (o.setup & ~0x3FFu) | uint32_t(count & 0x3FF);
    }
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// H3Army::AddStack 0x44a9b0 (0x44b240) with slot −1: the slot holding the type, else the first empty one (none: no
// change); a negative count there is reset to 0 before the addition.
void AddStack(Army& a, int32_t type, int32_t count) {
    int k = 0;
    while (k < 7 && a.types[k] != type) ++k;
    if (k == 7) {
        k = 0;
        while (k < 7 && a.types[k] != -1) ++k;
        if (k == 7) return;
    }
    a.types[k] = type;
    if (a.counts[k] < 0) a.counts[k] = 0;
    a.counts[k] += count;
}

}  // namespace

int InitDwelling(Dwelling& d, int32_t owner, const ObjectReadContext& ctx) {
    for (int k = 0; k < 4; ++k) {
        d.creatures[k] = -1;
        d.counts[k] = 0;
    }
    d.guards = Army{};
    const int sub = int8_t(d.subtype);
    if (d.type == 17) {
        if (sub < 0 || sub >= game::kDwellingSubtypeCount) return kNotReproduced;  // reads past the table
        d.creatures[0] = game::kDwellingCreatures[sub];
    } else {
        if (sub < 0 || sub >= game::kDwelling4SubtypeCount) return kNotReproduced;
        for (int k = 0; k < 4; ++k) d.creatures[k] = game::kDwelling4Creatures[sub][k];
    }
    d.unknown58 = 0xFF;
    d.owner = 0xFF;
    d.guards = Army{};  // grow: armyGroup::initialize
    for (int k = 0; k < 4; ++k) {
        const int32_t c = d.creatures[k];
        if (c == -1) continue;
        if (c < 0 || size_t(c) >= ctx.creatures->size()) return kNotReproduced;
        const game::CreatureInfo& ci = (*ctx.creatures)[size_t(c)];
        d.counts[k] = int16_t(ci.grow);
        if (ci.level >= 4) AddStack(d.guards, c, 3 * d.counts[k]);
    }
    if (owner == -1) return 0;  // the owner stays −1
    // Refuses generator::setOwner's town::changeGeneratorBonus GOG 0x5bfe50 for an owner with towns (their dwelling
    // bonus is not read yet here).
    if (owner < 0 || owner > 7 || ctx.playerTownCounts[size_t(owner)] != 0) return kNotReproduced;
    d.owner = uint8_t(owner);
    return 0;
}

namespace {

// readGeneratorData 0x4ff390 (0x4ff0b0): the owner read must return exactly 1 (−1 fails here).
int ReadDwelling(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    Dwelling d;
    uint8_t owner = 0;
    if (f.Read(&owner, 1) != 1) return -1;
    uint8_t pad[3];
    if (Short(f.Read(pad, 3), 3)) return -1;
    const ObjectTemplate& t = (*ctx.templates)[o.templateIndex];
    d.type = uint8_t(t.type);
    d.subtype = uint8_t(t.subtype);
    int32_t x, y;
    if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
    d.x = uint8_t(x);
    d.y = uint8_t(y);
    d.z = o.z;
    if (InitDwelling(d, int8_t(owner), ctx) == kNotReproduced) return kNotReproduced;
    s.dwellings.push_back(d);
    o.setup = uint32_t(s.dwellings.size() - 1);
    return 0;
}

// The cell of a type_obscuring_object's position bitfields (x, y: signed 10 bits, z: signed 4 bits); nullptr outside the
// cell array.
MapCell* ObscuredCell(const Boat& b, MapBody& body) {
    const int32_t cx = int32_t(uint32_t(b.px & 0x3FF) << 22) >> 22, cy = int32_t(uint32_t(b.py & 0x3FF) << 22) >> 22;
    const int32_t cz = int32_t(uint32_t(b.pz & 0xF) << 28) >> 28;
    const int64_t cell = (int64_t(cz) * body.size + cy) * body.size + cx;
    if (cell < 0 || cell >= int64_t(body.cells.size())) return nullptr;
    return &body.cells[size_t(cell)];
}

}  // namespace

bool ObscureCell(Boat& b, int32_t type, uint32_t setup, MapBody& body) {
    if (b.obscuring) return true;
    b.px = uint16_t(b.x & 0x3FF);
    b.py = uint16_t(b.y & 0x3FF);
    b.pz = uint8_t(b.z & 0xF);
    MapCell* c = ObscuredCell(b, body);
    if (!c) return false;
    b.obscuring = 1;
    b.cellObjectType = c->objectType;
    b.cellEntrance = uint8_t((c->flags >> 12) & 1);
    b.cellSetup = c->setup;
    c->flags |= 0x1000;
    c->objectType = type;
    c->setup = setup;
    return !(b.cellObjectType == 98 && b.cellEntrance);  // writes into the town (or through NULL)
}

bool RestoreCell(Boat& b, MapBody& body) {
    if (!b.obscuring) return true;
    MapCell* c = ObscuredCell(b, body);
    if (!c) return false;
    b.obscuring = 0;
    c->objectType = b.cellObjectType;
    c->flags = uint16_t((c->flags & 0xEFFF) | (b.cellEntrance & 1) << 12);
    c->setup = b.cellSetup;
    return !(b.cellObjectType == 98 && b.cellEntrance);  // −1 into the town (or through NULL)
}

namespace {

// The boat object (8): findTrigger, then game::createBoat 0x4baf10 (0x4bb020)(x, y, z, owner −1, no network message,
// subtype) — a free boat record is reused, otherwise one is appended while there are fewer than 64 —, then
// ObscureCell(8, index): the cell's object type, entrance flag and data are saved in the boat and replaced by {type 8,
// the boat's index}, and the entrance flag 0x1000 is set.
int ReadBoat(MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    const ObjectTemplate& t = (*ctx.templates)[o.templateIndex];
    int32_t x, y;
    if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
    size_t index = 0;
    while (index < s.boats.size() && s.boats[index].active) ++index;
    if (index == s.boats.size()) {
        if (s.boats.size() >= 64) {
            o.setup = 0xFFFFFFFF;
            return 0;
        }
        s.boats.push_back(Boat{});  // constructor 0x4d76e0; the fields it leaves alone are set below
    }
    Boat& b = s.boats[index];
    b = Boat{};
    b.y = uint16_t(y);
    b.subtype = uint8_t(t.subtype);
    b.x = uint16_t(x);
    b.z = o.z;
    b.index = uint8_t(index);
    b.active = 1;
    b.unknown1b = 2;
    b.owner = 0xFF;
    b.hero = -1;
    b.unknown24 = 0;
    if (!ObscureCell(b, 8, uint32_t(index), *ctx.body)) return kNotReproduced;
    o.setup = uint32_t(index);
    return 0;
}

// game::recordMonsterIdentifier GOG 0x4ced40 (identifier, point): appended to the game's list (push_back).
void RecordMonsterIdentifier(MapObjects& s, uint32_t id, uint8_t x, uint8_t y, uint8_t z) {
    s.monsterIds.push_back({id, x, y, z});  // Inlined here: the vector's insert GOG 0x404140
}

// readMonsterData 0x501a00 (0x501720). setup: bits 0..11 count, 12..16 disposition, 17 "never flees", 18 "does not
// grow", 19..26 the message index (only its low 8 bits!), 31 "has message".
int ReadMonster(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    const size_t count = s.monsterMessages.size();
    o.setup = 0;
    uint32_t id = 0;
    if (ctx.version != kVersionRoE) f.Read(&id, 4);  // not checked
    uint16_t n = 0;
    if (Short(f.Read(&n, 2), 2)) return -1;
    o.setup = (o.setup & 0xFFFFF000u) | (n & 0xFFF);
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    uint32_t disposition;
    switch (int8_t(b)) {
    case 0: disposition = 0xFC; break;  // compliant: −4
    case 1: disposition = uint32_t(ctx.rng->Range(1, 7)); break;
    case 2: disposition = uint32_t(ctx.rng->Range(1, 10)); break;
    case 3: disposition = uint32_t(ctx.rng->Range(4, 10)); break;
    case 4: disposition = 10; break;
    default: disposition = b; break;  // 5..255 (the switch compares the sign-extended byte unsigned)
    }
    o.setup = (o.setup & 0xFFFE0FFFu) | (disposition & 0x1F) << 12;
    if (Short(f.Read(&b, 1), 1)) return -1;
    if (b) {
        MonsterMessage m;
        bool undefined = false;
        ReadString(f, m.message, &undefined);  // the result is not checked
        if (undefined) return kNotReproduced;
        for (int k = 0; k < 7; ++k) {
            int32_t v = 0;
            if (Short(f.Read(&v, 4), 4)) return -1;
            m.resources[k] = v;
        }
        if (ctx.version == kVersionRoE) {
            int8_t art = 0;
            f.Read(&art, 1);  // not checked
            m.artifact = art;
        } else {
            int16_t art = 0;
            f.Read(&art, 2);  // not checked
            m.artifact = art;
        }
        if (count < 4000) {
            s.monsterMessages.push_back(std::move(m));
            o.setup = (o.setup & 0xF807FFFFu) | 0x80000000u | uint32_t(count & 0xFF) << 19;
        }
    }
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & ~(1u << 17)) | uint32_t(b & 1) << 17;
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & 0x87FBFFFFu) | uint32_t(b & 1) << 18;
    uint8_t pad[2];
    if (Short(f.Read(pad, 2), 2)) return -1;
    RecordMonsterIdentifier(s, id, o.x, o.y, uint8_t(o.z & 0xF));
    return 0;
}

// readSignData 0x5018c0 (0x5015e0): the message's readString result decides "has message" (> 0) and is not checked
// otherwise.
int ReadSign(MapFile& f, MapObject& o, MapObjects& s) {
    Sign sign;
    bool undefined = false;
    const int r = ReadString(f, sign.message, &undefined);
    if (undefined) return kNotReproduced;
    sign.hasMessage = r > 0;
    s.signs.push_back(std::move(sign));
    o.setup = uint32_t(s.signs.size() - 1);
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// readScholarData 0x501180 (0x500ea0). setup: bits 0..2 bonus type (0 primary skill, 1 secondary skill, 2 spell; 0xFF
// in the file — Range(0, 2)), 3..5 primary skill, 6..12 secondary skill, 13..22 spell; the fields start as 3, 0x7F,
// 0x3FF. A random value is drawn from the allowed skills/spells (spells 0..69 with a school and not disabled).
int ReadScholar(MapFile& f, MapObject& o, const ObjectReadContext& ctx) {
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    bool random = false;
    if (b == 0xFF) {
        random = true;
        o.setup = (o.setup & ~7u) | (uint32_t(ctx.rng->Range(0, 2)) & 7);
    } else {
        o.setup = (o.setup & ~7u) | (b & 7);
    }
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & ~0x20u) | 0x7FFFD8;
    switch (int32_t(o.setup << 29) >> 29) {  // the 3-bit field, sign-extended
    case 0:
        if (random) o.setup = (o.setup & 0xFFFFFFC7u) | (uint32_t(ctx.rng->Range(0, 3)) & 7) << 3;
        else o.setup = (o.setup & 0xFFFFFFC7u) | uint32_t(b & 7) << 3;
        break;
    case 1:
        if (random) {
            std::vector<int32_t> allowed;
            for (int i = 0; i < game::kSecondarySkillCount; ++i)
                if (!ctx.scenario->bannedSkills[size_t(i)]) allowed.push_back(i);
            if (allowed.empty()) return kNotReproduced;  // the original reads element 0 of an empty vector
            const int32_t k = allowed[size_t(ctx.rng->Range(0, int(allowed.size()) - 1))];
            o.setup = (o.setup & 0xFFFFE03Fu) | uint32_t(k & 0x7F) << 6;
        } else {
            o.setup = (o.setup & 0xFFFFE03Fu) | uint32_t(b & 0x7F) << 6;
        }
        break;
    case 2:
        if (random) {
            std::vector<int32_t> allowed;
            for (int i = 0; i < game::kHeroSpellCount; ++i)
                if ((*ctx.spells)[size_t(i)].school != 0 && !ctx.scenario->disabledSpells[size_t(i)]) allowed.push_back(i);
            if (allowed.empty()) return kNotReproduced;
            const int32_t k = allowed[size_t(ctx.rng->Range(0, int(allowed.size()) - 1))];
            o.setup = (o.setup & 0xFF801FFFu) | uint32_t(k & 0x3FF) << 13;
        } else {
            o.setup = (o.setup & 0xFF801FFFu) | uint32_t(int32_t(int8_t(b)) & 0x3FF) << 13;
        }
        break;
    default: break;
    }
    uint8_t pad[6];
    return Short(f.Read(pad, 6), 6) ? -1 : 0;
}

// readGarrisonData 0x503050 (0x502d40).
int ReadGarrison(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    Garrison g;
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    g.owner = b;
    uint8_t pad[8];
    if (Short(f.Read(pad, 3), 3)) return -1;
    for (int k = 0; k < 7; ++k) {
        if (ctx.version == kVersionRoE) {
            int8_t type = 0;
            f.Read(&type, 1);  // not checked
            g.army.types[k] = type;
        } else {
            int16_t type = 0;
            f.Read(&type, 2);  // not checked
            g.army.types[k] = type;
        }
        int16_t count = 0;
        if (Short(f.Read(&count, 2), 2)) return -1;
        g.army.counts[k] = count;
    }
    if (ctx.version == kVersionRoE) {
        g.removable = 1;
    } else {
        f.Read(&b, 1);  // not checked
        g.removable = b != 0;
    }
    int32_t x, y;
    if (!FindTrigger(o, (*ctx.templates)[o.templateIndex], ctx, x, y)) return kNotReproduced;
    g.x = uint8_t(x);
    g.y = uint8_t(y);
    g.z = o.z;
    s.garrisons.push_back(g);
    o.setup = uint32_t(s.garrisons.size() - 1);
    return Short(f.Read(pad, 8), 8) ? -1 : 0;
}

// readMineData 0x501670 (0x501390): mines and lighthouses (type 100).
int ReadMine(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    Mine m;
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    m.owner = b;
    uint8_t pad[3];
    if (Short(f.Read(pad, 3), 3)) return -1;
    const ObjectTemplate& t = (*ctx.templates)[o.templateIndex];
    m.type = t.type == 42 ? 100 : uint8_t(t.subtype);
    int32_t x, y;
    if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
    m.x = uint8_t(x);
    m.y = uint8_t(y);
    m.z = o.z;
    s.mines.push_back(m);
    o.setup = uint32_t(s.mines.size() - 1);
    return 0;
}

// readAbandonedMineData 0x501780 (0x5014a0): the resource is a random set bit of the file's mask (8 if none).
int ReadAbandonedMine(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    Mine m;
    uint8_t mask = 0;
    if (Short(f.Read(&mask, 1), 1)) return -1;
    int bits = 0;
    for (int i = 0; i < 8; ++i) bits += (mask >> i) & 1;
    const int k = ctx.rng->Range(1, bits);
    int i = 0;
    for (int seen = 0; i < 8; ++i)
        if (((mask >> i) & 1) && ++seen == k) break;
    m.type = uint8_t(i);
    uint8_t pad[3];
    if (Short(f.Read(pad, 3), 3)) return -1;
    int32_t x, y;
    if (!FindTrigger(o, (*ctx.templates)[o.templateIndex], ctx, x, y)) return kNotReproduced;
    m.x = uint8_t(x);
    m.y = uint8_t(y);
    m.z = o.z;
    m.abandoned = 1;
    s.mines.push_back(m);
    o.setup = uint32_t(s.mines.size() - 1);
    return 0;
}

// Random dwellings 216..218 (inline in readObject): no read is checked.
void ReadRandomDwelling(MapFile& f, uint32_t index, MapObjects& s, const ObjectTemplate& t) {
    RandomDwelling d;
    f.Read(&d.owner, 1);
    uint8_t pad[3];
    f.Read(pad, 3);
    if (t.type == 218) {  // faction fixed by the subtype, level random
        d.town = 0;
        d.factions = uint16_t(1u << (t.subtype & 31));
    } else {
        uint32_t town = 0;
        f.Read(&town, 4);
        d.town = int32_t(town);
        if (town == 0) f.Read(&d.factions, 2);
    }
    if (t.type == 217) {  // level fixed by the subtype
        d.minLevel = d.maxLevel = uint8_t(t.subtype);
    } else {
        f.Read(&d.minLevel, 1);
        f.Read(&d.maxLevel, 1);
    }
    d.object = index;
    s.randomDwellings.push_back(d);
}

}  // namespace

// CObject::getObjectTypePtr GOG 0x4fec10.
const ObjectTemplate* ObjectTypeOf(const MapObjects& s, const MapObject& o) {
    return o.templateIndex < s.templates.size() ? &s.templates[o.templateIndex] : nullptr;
}

bool FindTrigger(const MapObject& o, const ObjectTemplate& t, const ObjectReadContext& ctx, int32_t& x, int32_t& y) {
    x = y = -1;
    for (int dy = 0; dy < int8_t(t.height); ++dy) {
        const int32_t cy = int32_t(o.y) - dy;
        if (cy < 0 || cy >= ctx.mapHeight) continue;
        for (int dx = 0; dx < int8_t(t.width); ++dx) {
            const int32_t cx = int32_t(o.x) - dx;
            if (cx < 0 || cx >= ctx.mapWidth) continue;
            const int bit = 0x2F - dy * 8 - dx;
            if (bit < 0) return false;
            if ((t.entrances >> bit) & 1) {
                x = cx;
                y = cy;
                return true;
            }
        }
    }
    return true;
}

int ReadMapObject(MapFile& file, MapObject& o, uint32_t index, MapObjects& s, const ObjectReadContext& ctx) {
    ErrorTrackingFile f(file);
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.x = b;
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.y = b;
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.z = b;
    uint32_t templ = 0;
    if (Short(f.Read(&templ, 4), 4)) return -1;
    o.templateIndex = uint16_t(templ);  // the low word only
    uint8_t pad[5];
    if (Short(f.Read(pad, 5), 5)) return -1;
    if (f.error || o.templateIndex >= ctx.templates->size()) return kNotReproduced;  // not bounds-checked
    const ObjectTemplate& t = (*ctx.templates)[o.templateIndex];

    int r = 0;
    switch (t.type) {
    case 5: case 65: case 66: case 67: case 68: case 69: r = ReadArtifact(f, o, s, ctx.version); break;
    case 93: r = ReadSpellScroll(f, o, s, ctx.version); break;
    case 76: case 79: r = ReadResource(f, o, s, ctx.version); break;
    case 54: case 71: case 72: case 73: case 74: case 75: case 162: case 163: case 164:
        r = ReadMonster(f, o, s, ctx);
        break;
    case 59: case 91: r = ReadSign(f, o, s); break;
    case 81: r = ReadScholar(f, o, ctx); break;
    case 33: r = ReadGarrison(f, o, s, ctx); break;
    case 42: r = ReadMine(f, o, s, ctx); break;
    case 53: r = t.subtype == 7 ? ReadAbandonedMine(f, o, s, ctx) : ReadMine(f, o, s, ctx); break;
    case 36: {  // grail
        if (Short(f.Read(&b, 1), 1)) break;
        s.grail = {o.x, o.y, o.z, b, true};
        uint8_t p3[3];
        f.Read(p3, 3);  // not checked
        break;
    }
    case 87: {  // shipyard: the owner in the low byte, bits 8..23 set
        if (Short(f.Read(&b, 1), 1)) break;
        o.setup = (o.setup & ~0xFFu) | b;
        uint8_t p3[3];
        if (Short(f.Read(p3, 3), 3)) break;
        o.setup |= 0xFFFF00;
        break;
    }
    case 88: case 89: case 90: {  // shrines: the spell in bits 13..22, the other bits stay as in the prototype
        if (Short(f.Read(&b, 1), 1)) break;
        o.setup = (o.setup & 0xFF801FFFu) | (uint32_t(int32_t(int8_t(b))) & 0x3FF) << 13;
        uint8_t p3[3];
        f.Read(p3, 3);  // not checked
        break;
    }
    case 113:  // witch hut: RoE — every skill except Leadership and Necromancy
        if (ctx.version == kVersionRoE) {
            o.setup = 0xEFBF;
        } else {
            uint32_t v = 0;
            f.Read(&v, 4);  // not checked
            o.setup = v;
        }
        break;
    case 214: {  // hero placeholder (no read is checked)
        HeroPlaceholder p;
        p.object = index;
        f.Read(&p.owner, 1);
        f.Read(&b, 1);
        p.hero = b;
        if (b == 0xFF) {
            p.hero = -1;
            f.Read(&p.power, 1);
        }
        s.placeholders.push_back(p);
        break;
    }
    case 216: case 217: case 218: ReadRandomDwelling(f, index, s, t); break;
    case 6: r = ReadPandora(f, o, s, ctx.version); break;
    case 26: r = ReadEvent(f, o, s, ctx.version); break;
    case 17: case 20: r = ReadDwelling(f, o, s, ctx); break;
    case 8: r = ReadBoat(o, s, ctx); break;
    case 77: case 98: r = ReadTown(f, o, s, ctx); break;
    case 83: r = ReadSeerHutObject(f, o, s, ctx); break;
    case 215: r = ReadQuestGuardObject(f, o, s, ctx); break;
    case 34: case 62: case 70: r = ReadHeroObject(f, o, t, ctx); break;
    default: break;  // no data
    }
    if (r == kNotReproduced || f.error) return kNotReproduced;
    return 1;  // the reader's own result is ignored
}

int ReadMapObjects(MapFile& f, MapObjects& s, MapObjectsReadContext& ctx) {
    auto progress = [&]() {
        if (ctx.progress) ctx.progress();
    };
    s.noMaskTemplates.clear();
    uint32_t n = 0;
    int r = f.Read(&n, 4);
    if (Short(r, 4)) return -1;
    if (r < 0) return kNotReproduced;  // −1 passes the check; the count is then stack garbage
    s.templates.resize(n, ObjectTemplate{});  // existing entries stay; new ones copy the prototype
    for (uint32_t i = 0; i < n; ++i) {
        r = ReadObjectTemplate(f, s.templates[i], ctx.templates);
        if (r == kNotReproduced) return r;
        if (r < 0) return -1;
        if (i == n / 2) progress();
        if (r == kTemplateNoMask) s.noMaskTemplates.push_back(int32_t(i));
    }
    if (ctx.rebuildIndex) ctx.rebuildIndex();
    progress();

    // Template DEFs: the old pointers are released only after the new ones are loaded (shared DEFs stay cached).
    const std::vector<res::Def*> old = s.templateDefs;
    s.templateDefs.resize(n, nullptr);
    for (uint32_t i = 0; i < n; ++i) {
        s.templateDefs[i] = res::LoadDef(*ctx.resources, s.templates[i].defName.c_str());
        if (i == n / 3) progress();
        if (i == n / 3 * 2) progress();
    }
    for (res::Def* d : old) {
        if (!d) return kNotReproduced;  // the original calls through a NULL resource
        ctx.resources->cache->Release(d);
    }
    progress();

    uint32_t count = 0;
    r = f.Read(&count, 4);
    if (Short(r, 4)) return -1;
    if (r < 0) return kNotReproduced;
    MapObject proto;
    proto.random = uint8_t(ctx.objects.rng->Range(0, 255));
    s.objects.resize(count, proto);
    ctx.objects.templates = &s.templates;
    for (uint32_t i = 0; i < count; ++i) {
        MapObject& o = s.objects[i];
        r = ReadMapObject(f, o, i, s, ctx.objects);
        if (r == kNotReproduced || r == kObjectNotPorted) return r;
        if (r < 0) return -1;
        for (int32_t t : s.noMaskTemplates)
            if (o.templateIndex == uint32_t(t) && ctx.templates.messages) {
                const int32_t type = s.templates[o.templateIndex].type;
                const char* typeName = ctx.templates.objectNames && type >= 0 && size_t(type) < ctx.templates.objectNames->size()
                                           ? (*ctx.templates.objectNames)[size_t(type)].c_str()
                                           : "";
                char text[512];
                std::snprintf(text, sizeof text, "Invalid Object Referenced!\n\nx: %d y: %d z: %d - Type: %s", o.x, o.y, o.z,
                              typeName);
                ctx.templates.messages->push_back(text);
            }
        o.random = uint8_t(ctx.objects.rng->Range(0, 255));
    }
    progress();
    return 1;
}

}  // namespace h3::map
