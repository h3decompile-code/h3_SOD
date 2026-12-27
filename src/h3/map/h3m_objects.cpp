#include "h3/map/h3m_objects.h"
#include "h3/mod/hd_sod.h"

#include <cstdio>

#include "h3/game/adventure_data.h"
#include "h3/game/hero_level.h"
#include "h3/game/town_past.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_towns.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_blob.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {

using O = content::ObjectType;
using content::Raw;

constexpr int32_t kGenerator1 = Raw(O::CreatureGenerator1);
constexpr int32_t kTownObject = Raw(O::Town);
constexpr int32_t kBoatObject = Raw(O::Boat);
constexpr int32_t kLighthouseObject = Raw(O::Lighthouse);
constexpr int32_t kRandomDwellingLevel = Raw(O::RandomDwellingLevel);
constexpr int32_t kRandomDwellingFaction = Raw(O::RandomDwellingFaction);
constexpr int kMineTypeLighthouse = 100;     // Mine::type of a lighthouse (the mines' own are the resources 0..6)
constexpr int kAbandonedMineSubtype = 7;     // object 53's subtype of the abandoned mine
constexpr int kDwellingCreatureSlots = 4;    // Dwelling::creatures / counts
constexpr int kEntranceFlag = 0x1000;        // MapCell::flags bit 12: the object's entrance (trigger) cell
constexpr int kEntranceBit = 12;
constexpr size_t kMaxTreasures = 4000;       // TreasureData records the game keeps (the index has 12 bits)
// The monster messages (4000) and Pandora's boxes / events (400) the game keeps: mod::MapReaderLimits() (SoD_SP's
// direct writes raise them).
constexpr size_t kMaxBoats = 64;
// The monster's disposition byte (H3API eDisposition).
constexpr int kDispositionCompliant = 0, kDispositionFriendly = 1, kDispositionAggressive = 2,
              kDispositionHostile = 3, kDispositionSavage = 4;
// The scholar's bonus type (setup bits 0..2).
constexpr int kScholarPrimarySkill = 0, kScholarSecondarySkill = 1, kScholarSpell = 2;
// The RoE witch hut's skill mask: skills 0..15 except Leadership and Necromancy.
constexpr uint32_t kRoeWitchHutSkills =
    0xFFFFu & ~(1u << Raw(content::SecondarySkill::Leadership)) & ~(1u << Raw(content::SecondarySkill::Necromancy));
static_assert(kRoeWitchHutSkills == 0xEFBF);

// The setup words the readers below build (bit layouts as the comments of each reader give them). The `Keep` masks are
// the original's AND masks: they keep every bit but the field (some clear neighbouring bits too, as noted).
// Artifacts, spell scrolls, resources: bit 31 "has message and guards", bits 19..30 the TreasureData index.
constexpr int kTreasureIndexMask = 0xFFF, kTreasureIndexShift = 19;
constexpr int kTreasureKeep = 0x7FFFF;                // bits 0..18
constexpr uint32_t kTreasureHasData = 0x80000000u;
constexpr uint32_t kScrollSpellMask = 0xFFu;          // a spell scroll's spell: bits 0..7
constexpr int kResourceAmountMask = 0x7FFFF;          // a resource's amount: bits 0..18
// Pandora's boxes and events: bits 0..9 the box index.
constexpr int kBoxIndexMask = 0x3FF;
// Events: bits 10..17 the players, 18 "for AI", 19 "once only".
constexpr int kEventPlayersShift = 10, kEventForAiBit = 18, kEventOnceBit = 19;
constexpr uint32_t kEventPlayersKeep = 0xFFFC03FFu, kEventForAiKeep = 0xFFFBFFFFu, kEventOnceKeep = 0xFFF7FFFFu;
// Monsters: bits 0..11 count, 12..16 disposition, 17 "never flees", 18 "does not grow", 19..26 the message index,
// 31 "has message".
constexpr int kMonsterCountMask = 0xFFF;
constexpr uint32_t kMonsterCountKeep = 0xFFFFF000u;
constexpr int kMonsterDispositionMask = 0x1F, kMonsterDispositionShift = 12;
constexpr uint32_t kMonsterDispositionKeep = 0xFFFE0FFFu;
constexpr int kMonsterMessageShift = 19;  // the index's mask: mod::MapReaderLimits() (0xff, SoD_SP 0xfff)
constexpr uint32_t kMonsterMessageKeep = 0xF807FFFFu, kMonsterHasMessage = 0x80000000u;
constexpr int kMonsterNeverFleesBit = 17, kMonsterNoGrowBit = 18;
// The "does not grow" store's keep mask (0x87fbffff: also clears bits 27..30): mod::MapReaderLimits().
// Scholars: bits 0..2 bonus type, 3..5 primary skill, 6..12 secondary skill, 13..22 spell.
constexpr uint32_t kScholarTypeMaskU = 7u;
constexpr int kScholarTypeMask = 7, kScholarTypeBits = 3;
constexpr int kScholarPrimaryShift = 3;
constexpr uint32_t kScholarPrimaryKeep = 0xFFFFFFC7u;
constexpr int kScholarSecondaryMask = 0x7F, kScholarSecondaryShift = 6;
constexpr uint32_t kScholarSecondaryKeep = 0xFFFFE03Fu;
// Scholars and shrines: the spell in bits 13..22.
constexpr int kSetupSpellMask = 0x3FF, kSetupSpellShift = 13;
constexpr uint32_t kSetupSpellKeep = 0xFF801FFFu;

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
        for (int k = 0; k < game::kArmySlotCount; ++k) {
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
// sodSpMarker: the object is SoD_SP's map maker's marker (readResourceData's LoHook 0x4ffbdd, before the count test).
int ReadTreasurePrefix(MapFile& f, MapObject& o, MapObjects& s, int32_t version, bool sodSpMarker = false) {
    const size_t count = s.treasures.size();
    o.setup = 0;
    uint8_t has = 0;
    if (Short(f.Read(&has, 1), 1)) return -1;
    if (!has) return 0;
    Treasure t;
    const int r = ReadTreasure(f, t, version);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    if (sodSpMarker) {
        const mod::SodSpBlobTake take = mod::SodSpTakeMapBlob(t.message);
        if (take == mod::SodSpBlobTake::Undefined) return kNotReproduced;
        if (take == mod::SodSpBlobTake::Taken) return 0;  // the JGE taken: no TreasureData
    }
    if (count >= kMaxTreasures) return 0;
    s.treasures.push_back(std::move(t));
    o.setup = (o.setup & kTreasureKeep) | kTreasureHasData | uint32_t(count & kTreasureIndexMask) << kTreasureIndexShift;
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
    o.setup = (o.setup & ~kScrollSpellMask) | spell;
    uint8_t pad[3];
    return Short(f.Read(pad, 3), 3) ? -1 : 0;
}


int ReadResource(MapFile& f, MapObject& o, MapObjects& s, int32_t version, bool sodSpMarker) {
    const int r = ReadTreasurePrefix(f, o, s, version, sodSpMarker);
    if (r < 0) return r;
    uint32_t amount = 0;
    if (Short(f.Read(&amount, 4), 4)) return -1;
    o.setup = (o.setup & ~uint32_t(kResourceAmountMask)) | (amount & kResourceAmountMask);
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// A count byte (signed) for one of the box's vectors: 0 clears it, a positive count resizes it (the elements are then
// overwritten by the reads), a negative one asks for about 4e9 elements: VC6's resize has no length_error, the
// count wraps to operator new(0) and the fill writes past the block (an access violation in the original).
template <class T>
bool ResizeForCount(std::vector<T>& v, int8_t n) {
    if (n < 0) return false;
    v.resize(size_t(n));
    return true;
}

// The caller's stack frame past its temporary BlackBoxData (0xe4 bytes) that the stack loop of readBlackBox writes into
// for 8 and more creatures (GF-IO13-B4): stack k's type goes to m_armies[k] (box+0xac+4k), its count to m_numTroops[k]
// (box+0xc8+4k). For k = 7..13 the type lands on m_numTroops[k-7] (counts[k-7]); the count of k = 7.. on the caller's
// frame: `stacks` of them (k < 7 + stacks) land on slots the caller never reads again or reads only after writing them,
// the one at `indexStack` on the caller's box-count local (the box index the object gets and the 400-box test), the
// next on the frame's SEH record (not reproduced).
struct BlackBoxFrame {
    int maxStacks = game::kArmySlotCount;  // more is not reproduced
    int indexStack = -1;                   // the stack whose count overwrites the box count local
};
// readBlackBoxData GOG 0x4ffbf0 (box at EBP-0xfc): +0xe4 the saved `this` (EBP-0x18, dead after the call), +0xe8
// EBP-0x14 (unused), +0xec the box count (EBP-0x10), +0xf0 the SEH record's next pointer (EBP-0xc).
constexpr BlackBoxFrame kPandoraFrame{10, 9};
// readEventData GOG 0x5008b0 (box at EBP-0x104): +0xe4 the 4-byte padding buffer (EBP-0x20, read into before use),
// +0xe8 the saved `this` (EBP-0x1c, dead), +0xec EBP-0x18 (unused), +0xf0 the box count (EBP-0x14), +0xf4 the flag
// byte buffer (EBP-0x10: a 1-byte read before each use of its low byte), +0xf8 the SEH record (EBP-0xc).
constexpr BlackBoxFrame kEventFrame{12, 10};

// NewfullMap::readBlackBox GOG 0x4ff6b0 (ENG 0x4ffd00, RUS 0x4ffa20): 0 or -1.
// kNotReproduced: a negative vector count, or more creatures than `frame` holds (the stack loop's writes past the army
// into the caller's frame, see BlackBoxFrame). boxIndex: the caller's box count local, overwritten by frame.indexStack.
int ReadBlackBox(MapFile& f, BlackBox& b, int32_t version, const BlackBoxFrame& frame, int32_t& boxIndex) {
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
    for (int k = 0; k < game::kResourceCount; ++k) {
        if (Short(f.Read(&u32, 4), 4)) return -1;
        b.resources[k] = int32_t(u32);
    }
    for (int k = 0; k < game::kPrimarySkillCount; ++k) {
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
    if (n > frame.maxStacks) return kNotReproduced;
    constexpr int kSlots = game::kArmySlotCount;
    for (int k = 0; k < n; ++k) {
        int32_t type;
        if (version == kVersionRoE) {
            int8_t v = 0;
            f.Read(&v, 1);  // not checked
            type = v;
        } else {
            int16_t v = 0;
            f.Read(&v, 2);  // not checked
            type = v;
        }
        if (k < kSlots) b.creatures.types[k] = type;
        else b.creatures.counts[k - kSlots] = type;  // m_armies[k] is m_numTroops[k - 7]
        int16_t count = 0;
        if (Short(f.Read(&count, 2), 2)) return -1;
        if (k < kSlots) b.creatures.counts[k] = count;
        else if (k == frame.indexStack) boxIndex = count;  // MOVSX into the box count local
    }
    uint8_t pad[8];
    return Short(f.Read(pad, 8), 8) ? -1 : 0;
}

// readBlackBoxData 0x500240 (0x4fff60), Pandora's box: setup bits 0..9 = the box's index while there are fewer than
// 400 boxes; otherwise setup stays 0 (the first box).
int ReadPandora(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    int32_t count = int32_t(s.blackBoxes.size());  // [EBP-0x10]: (end - begin) / 0xe4
    o.setup = 0;
    BlackBox b;
    const int r = ReadBlackBox(f, b, version, kPandoraFrame, count);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    if (count < mod::MapReaderLimits().blackBoxes) {  // JGE: signed
        s.blackBoxes.push_back(std::move(b));
        o.setup = (o.setup & ~uint32_t(kBoxIndexMask)) | uint32_t(count & kBoxIndexMask);
    }
    return 0;
}

// readEventData 0x500f00 (0x500c20): the box, then players (bits 10..17), "for AI" (bit 18), "once only" (bit 19).
int ReadEvent(MapFile& f, MapObject& o, MapObjects& s, int32_t version) {
    int32_t count = int32_t(s.blackBoxes.size());  // [EBP-0x14]
    o.setup = 0;
    BlackBox b;
    const int r = ReadBlackBox(f, b, version, kEventFrame, count);
    if (r == kNotReproduced) return r;
    if (r != 0) return -1;
    uint8_t u8 = 0;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & kEventPlayersKeep) | uint32_t(u8) << kEventPlayersShift;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & kEventForAiKeep) | uint32_t(u8 & 1) << kEventForAiBit;
    if (Short(f.Read(&u8, 1), 1)) return -1;
    o.setup = (o.setup & kEventOnceKeep) | uint32_t(u8 & 1) << kEventOnceBit;
    if (count < mod::MapReaderLimits().blackBoxes) {
        s.blackBoxes.push_back(std::move(b));
        o.setup = (o.setup & ~uint32_t(kBoxIndexMask)) | uint32_t(count & kBoxIndexMask);
    }
    uint8_t pad[4];
    return Short(f.Read(pad, 4), 4) ? -1 : 0;
}

// H3Army::AddStack 0x44a9b0 (0x44b240) with slot −1: the slot holding the type, else the first empty one (none: no
// change); a negative count there is reset to 0 before the addition.
void AddStack(Army& a, int32_t type, int32_t count) {
    int k = 0;
    while (k < game::kArmySlotCount && a.types[k] != type) ++k;
    if (k == game::kArmySlotCount) {
        k = 0;
        while (k < game::kArmySlotCount && a.types[k] != -1) ++k;
        if (k == game::kArmySlotCount) return;
    }
    a.types[k] = type;
    if (a.counts[k] < 0) a.counts[k] = 0;
    a.counts[k] += count;
}

}  // namespace

int InitDwelling(Dwelling& d, int32_t owner, const ObjectReadContext& ctx) {
    for (int k = 0; k < kDwellingCreatureSlots; ++k) {
        d.creatures[k] = -1;
        d.counts[k] = 0;
    }
    d.guards = Army{};
    const int sub = int8_t(d.subtype);
    if (d.type == kGenerator1) {
        const std::optional<int32_t> creature = game::Generator1CreatureAt(ctx.tables, sub);  // movsx byte
        if (!creature) return kNotReproduced;
        d.creatures[0] = *creature;
    } else {
        if (sub >= 0 && sub < game::kDwelling4SubtypeCount) {
            for (int k = 0; k < kDwellingCreatureSlots; ++k) d.creatures[k] = game::kDwelling4Creatures[sub][k];
        } else {
            // The signed byte past the 2 rows: the .data around the table (ADV-F33).
            const std::optional<std::array<int32_t, 4>> past = game::Generator4CreaturesPast(sub);
            if (!past) return kNotReproduced;
            for (int k = 0; k < kDwellingCreatureSlots; ++k) d.creatures[k] = (*past)[size_t(k)];
        }
    }
    d.unknown58 = 0xFF;
    d.owner = 0xFF;
    d.guards = Army{};  // grow: armyGroup::initialize
    for (int k = 0; k < kDwellingCreatureSlots; ++k) {
        const int32_t c = d.creatures[k];
        if (c == -1) continue;
        // generator::grow 0x4b8a60: akCreatureTypeTraits[c] unchecked (its grow word and level).
        std::optional<game::CreatureInfo> past;
        if (c < 0 || size_t(c) >= ctx.creatures->size()) {
            if (ctx.tables) past = game::CreatureInfoAt(*ctx.tables, c);
            if (!past) return kNotReproduced;
        }
        const game::CreatureInfo& ci = past ? *past : (*ctx.creatures)[size_t(c)];
        d.counts[k] = int16_t(ci.grow);
        if (ci.level >= 4) AddStack(d.guards, c, 3 * d.counts[k]);
    }
    if (owner == -1) return 0;  // the owner stays −1
    // Refuses generator::setOwner's town::changeGeneratorBonus GOG 0x5bfe50 for an owner with towns (their dwelling
    // bonus is not read yet here).
    if (owner < 0 || owner > kPlayerCount - 1 || ctx.playerTownCounts[size_t(owner)] != 0) return kNotReproduced;
    d.owner = uint8_t(owner);
    return 0;
}

namespace {

// readGeneratorData 0x4ff390 (0x4ff0b0): the owner read must return exactly 1 (−1 fails here).
int ReadDwelling(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    // Inlined here: generator::generator GOG 0x4b8550 (Dwelling's initializers)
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

}  // namespace

// The saved location's sign-extended coordinates.
void ObscuredXyz(const Boat& b, int32_t& cx, int32_t& cy, int32_t& cz) {
    constexpr int kCoordShift = 32 - kPointCoordBits, kZShift = 32 - kPointZBits;  // sign extension
    cx = int32_t(uint32_t(b.px & kPointCoordMask) << kCoordShift) >> kCoordShift;
    cy = int32_t(uint32_t(b.py & kPointCoordMask) << kCoordShift) >> kCoordShift;
    cz = int32_t(uint32_t(b.pz & kPointZMask) << kZShift) >> kZShift;
}

namespace {

// The cell of a type_obscuring_object's position bitfields (x, y: signed 10 bits, z: signed 4 bits); nullptr outside the
// cell array.
MapCell* ObscuredCell(const Boat& b, MapBody& body) {
    int32_t cx, cy, cz;
    ObscuredXyz(b, cx, cy, cz);
    const int64_t cell = (int64_t(cz) * body.size + cy) * body.size + cx;
    if (cell < 0 || cell >= int64_t(body.cells.size())) return nullptr;
    return &body.cells[size_t(cell)];
}

// game::getTown(id)->m_visitingHeroId (town +0x10) = value: false (not reproduced) without the towns (the loader), for
// -1 (getTown's NULL) and for an id past the vector (the heap after it).
bool SetTownVisiting(std::vector<game::TownState>* towns, uint32_t id, int32_t value) {
    if (!towns || id >= towns->size()) return false;
    (*towns)[id].visitingHero = value;
    return true;
}

}  // namespace

bool ObscureCell(Boat& b, int32_t type, uint32_t setup, MapBody& body, std::vector<game::TownState>* towns) {
    if (b.obscuring) return true;
    // HD.SoD's guard 0x4d7840 (the shorts as signed)
    if (mod::HdCellOutside(int16_t(b.x), int16_t(b.y), int16_t(b.z), body)) return true;
    b.px = uint16_t(b.x & kPointCoordMask);
    b.py = uint16_t(b.y & kPointCoordMask);
    b.pz = uint8_t(b.z & kPointZMask);
    MapCell* c = ObscuredCell(b, body);
    if (!c) return false;
    b.obscuring = 1;
    b.cellObjectType = c->objectType;
    b.cellEntrance = uint8_t((c->flags >> kEntranceBit) & 1);
    b.cellSetup = c->setup;
    c->flags |= kEntranceFlag;
    c->objectType = type;
    c->setup = setup;
    // getTown(m_extraInfo)->m_visitingHeroId = setup (0x4d769a..0x4d76c4): NULL for -1 faults, an id past the vector
    // writes the heap (refused); a town of the vector gets the new object's data (BT-Q8-12).
    if (b.cellObjectType == kTownObject && b.cellEntrance) return SetTownVisiting(towns, b.cellSetup, int32_t(setup));
    return true;
}

bool RestoreCell(Boat& b, MapBody& body, std::vector<game::TownState>* towns) {
    if (!b.obscuring) return true;
    int32_t ox, oy, oz;
    ObscuredXyz(b, ox, oy, oz);
    if (mod::HdCellOutside(ox, oy, oz, body)) return true;  // HD.SoD's guard 0x4d7950
    MapCell* c = ObscuredCell(b, body);
    if (!c) return false;
    b.obscuring = 0;
    c->objectType = b.cellObjectType;
    c->flags = uint16_t((c->flags & (0xFFFF & ~kEntranceFlag)) | (b.cellEntrance & 1) << kEntranceBit);
    c->setup = b.cellSetup;
    // getTown(m_extraInfo)->m_visitingHeroId = -1 (0x4d7787..): as in ObscureCell.
    if (b.cellObjectType == kTownObject && b.cellEntrance) return SetTownVisiting(towns, b.cellSetup, -1);
    return true;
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
        if (s.boats.size() >= kMaxBoats) {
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
    if (!ObscureCell(b, kBoatObject, uint32_t(index), *ctx.body)) return kNotReproduced;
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
    o.setup = (o.setup & kMonsterCountKeep) | (n & kMonsterCountMask);
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    uint32_t disposition;
    switch (int8_t(b)) {
    case kDispositionCompliant: disposition = 0xFC; break;  // −4
    case kDispositionFriendly: disposition = uint32_t(ctx.rng->Range(1, 7)); break;
    case kDispositionAggressive: disposition = uint32_t(ctx.rng->Range(1, 10)); break;
    case kDispositionHostile: disposition = uint32_t(ctx.rng->Range(4, 10)); break;
    case kDispositionSavage: disposition = 10; break;
    default: disposition = b; break;  // 5..255 (the switch compares the sign-extended byte unsigned)
    }
    o.setup = (o.setup & kMonsterDispositionKeep) | (disposition & kMonsterDispositionMask) << kMonsterDispositionShift;
    if (Short(f.Read(&b, 1), 1)) return -1;
    if (b) {
        MonsterMessage m;
        bool undefined = false;
        ReadString(f, m.message, &undefined);  // the result is not checked
        if (undefined) return kNotReproduced;
        for (int k = 0; k < game::kResourceCount; ++k) {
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
        if (count < mod::MapReaderLimits().monsterMessages) {
            s.monsterMessages.push_back(std::move(m));
            o.setup = (o.setup & kMonsterMessageKeep) | kMonsterHasMessage |
                      uint32_t(count & mod::MapReaderLimits().monsterMessageMask) << kMonsterMessageShift;
        }
    }
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & ~(1u << kMonsterNeverFleesBit)) | uint32_t(b & 1) << kMonsterNeverFleesBit;
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & mod::MapReaderLimits().monsterNoGrowKeep) | uint32_t(b & 1) << kMonsterNoGrowBit;
    uint8_t pad[2];
    if (Short(f.Read(pad, 2), 2)) return -1;
    RecordMonsterIdentifier(s, id, o.x, o.y, uint8_t(o.z & kPointZMask));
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
        o.setup = (o.setup & ~kScholarTypeMaskU) |
                  (uint32_t(ctx.rng->Range(kScholarPrimarySkill, kScholarSpell)) & kScholarTypeMask);
    } else {
        o.setup = (o.setup & ~kScholarTypeMaskU) | (b & kScholarTypeMask);
    }
    if (Short(f.Read(&b, 1), 1)) return -1;
    o.setup = (o.setup & ~0x20u) | 0x7FFFD8;
    switch (int32_t(o.setup << (32 - kScholarTypeBits)) >> (32 - kScholarTypeBits)) {  // the 3-bit field, sign-extended
    case kScholarPrimarySkill:
        if (random)
            o.setup = (o.setup & kScholarPrimaryKeep) | (uint32_t(ctx.rng->Range(0, 3)) & 7) << kScholarPrimaryShift;
        else
            o.setup = (o.setup & kScholarPrimaryKeep) | uint32_t(b & 7) << kScholarPrimaryShift;
        break;
    case kScholarSecondarySkill:
        if (random) {
            std::vector<int32_t> allowed;
            for (int i = 0; i < game::kSecondarySkillCount; ++i)
                if (!ctx.scenario->bannedSkills[size_t(i)]) allowed.push_back(i);
            if (allowed.empty()) return kNotReproduced;  // the original reads element 0 of an empty vector
            const int32_t k = allowed[size_t(ctx.rng->Range(0, int(allowed.size()) - 1))];
            o.setup = (o.setup & kScholarSecondaryKeep) | uint32_t(k & kScholarSecondaryMask) << kScholarSecondaryShift;
        } else {
            o.setup = (o.setup & kScholarSecondaryKeep) | uint32_t(b & kScholarSecondaryMask) << kScholarSecondaryShift;
        }
        break;
    case kScholarSpell:
        if (random) {
            std::vector<int32_t> allowed;
            for (int i = 0; i < game::kHeroSpellCount; ++i)
                if ((*ctx.spells)[size_t(i)].school != 0 && !ctx.scenario->disabledSpells[size_t(i)]) allowed.push_back(i);
            if (allowed.empty()) return kNotReproduced;
            const int32_t k = allowed[size_t(ctx.rng->Range(0, int(allowed.size()) - 1))];
            o.setup = (o.setup & kSetupSpellKeep) | uint32_t(k & kSetupSpellMask) << kSetupSpellShift;
        } else {
            o.setup = (o.setup & kSetupSpellKeep) | uint32_t(int32_t(int8_t(b)) & kSetupSpellMask) << kSetupSpellShift;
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
    for (int k = 0; k < game::kArmySlotCount; ++k) {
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

// readMineData 0x501670 (0x501390): mines and lighthouses (Mine::type 100).
int ReadMine(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx) {
    Mine m;
    uint8_t b = 0;
    if (Short(f.Read(&b, 1), 1)) return -1;
    m.owner = b;
    uint8_t pad[3];
    if (Short(f.Read(pad, 3), 3)) return -1;
    const ObjectTemplate& t = (*ctx.templates)[o.templateIndex];
    m.type = t.type == kLighthouseObject ? kMineTypeLighthouse : uint8_t(t.subtype);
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
    if (t.type == kRandomDwellingFaction) {  // faction fixed by the subtype, level random
        d.town = 0;
        d.factions = uint16_t(1u << (t.subtype & 31));
    } else {
        uint32_t town = 0;
        f.Read(&town, 4);
        d.town = int32_t(town);
        if (town == 0) f.Read(&d.factions, 2);
    }
    if (t.type == kRandomDwellingLevel) {  // level fixed by the subtype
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
    case Raw(O::Artifact):
    case Raw(O::RandomArt):
    case Raw(O::RandomTreasureArt):
    case Raw(O::RandomMinorArt):
    case Raw(O::RandomMajorArt):
    case Raw(O::RandomRelicArt): r = ReadArtifact(f, o, s, ctx.version); break;
    case Raw(O::SpellScroll): r = ReadSpellScroll(f, o, s, ctx.version); break;
    case Raw(O::RandomResource): case Raw(O::Resource):
        r = ReadResource(f, o, s, ctx.version, SodSpBlobMarker(o, t, ctx.mapWidth));
        break;
    case Raw(O::Monster):
    case Raw(O::RandomMonster):
    case Raw(O::RandomMonsterL1):
    case Raw(O::RandomMonsterL2):
    case Raw(O::RandomMonsterL3):
    case Raw(O::RandomMonsterL4):
    case Raw(O::RandomMonsterL5):
    case Raw(O::RandomMonsterL6):
    case Raw(O::RandomMonsterL7):
        r = ReadMonster(f, o, s, ctx);
        break;
    case Raw(O::OceanBottle): case Raw(O::Sign): r = ReadSign(f, o, s); break;
    case Raw(O::Scholar): r = ReadScholar(f, o, ctx); break;
    case Raw(O::Garrison): r = ReadGarrison(f, o, s, ctx); break;
    case Raw(O::Lighthouse): r = ReadMine(f, o, s, ctx); break;
    case Raw(O::Mine):
        r = t.subtype == kAbandonedMineSubtype ? ReadAbandonedMine(f, o, s, ctx) : ReadMine(f, o, s, ctx);
        break;
    case Raw(O::Grail): {
        if (Short(f.Read(&b, 1), 1)) break;
        s.grail = {o.x, o.y, o.z, b, true};
        uint8_t p3[3];
        f.Read(p3, 3);  // not checked
        break;
    }
    case Raw(O::Shipyard): {  // the owner in the low byte, bits 8..23 set
        if (Short(f.Read(&b, 1), 1)) break;
        o.setup = (o.setup & ~0xFFu) | b;
        uint8_t p3[3];
        if (Short(f.Read(p3, 3), 3)) break;
        o.setup |= 0xFFFF00;
        break;
    }
    case Raw(O::ShrineOfMagicIncantation):
    case Raw(O::ShrineOfMagicGesture):
    case Raw(O::ShrineOfMagicThought): {  // the spell in bits 13..22, the other bits stay as in the prototype
        if (Short(f.Read(&b, 1), 1)) break;
        o.setup = (o.setup & kSetupSpellKeep) | (uint32_t(int32_t(int8_t(b))) & kSetupSpellMask) << kSetupSpellShift;
        uint8_t p3[3];
        f.Read(p3, 3);  // not checked
        break;
    }
    case Raw(O::WitchHut):  // RoE: every skill except Leadership and Necromancy
        if (ctx.version == kVersionRoE) {
            o.setup = mod::HdMapRules() ? mod::kHdWitchHutSkills : kRoeWitchHutSkills;
        } else {
            uint32_t v = 0;
            f.Read(&v, 4);  // not checked
            o.setup = v;
        }
        break;
    case Raw(O::HeroPlaceholder): {  // no read is checked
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
    case Raw(O::RandomDwelling):
    case Raw(O::RandomDwellingLevel):
    case Raw(O::RandomDwellingFaction): ReadRandomDwelling(f, index, s, t); break;
    case Raw(O::PandorasBox): r = ReadPandora(f, o, s, ctx.version); break;
    case Raw(O::Event): r = ReadEvent(f, o, s, ctx.version); break;
    case Raw(O::CreatureGenerator1): case Raw(O::CreatureGenerator4): r = ReadDwelling(f, o, s, ctx); break;
    // covers: CObject::findTrigger GOG 0x4fec30 via ReadBoat -> FindTrigger
    case Raw(O::Boat): r = ReadBoat(o, s, ctx); break;
    case Raw(O::RandomTown): case Raw(O::Town): r = ReadTown(f, o, s, ctx); break;
    // Inlined here: TSeerHut::TSeerHut GOG 0x573580 (ReadSeerHutObject's SeerHut, its initializers)
    // Inlined here: TQuestGuard::TQuestGuard GOG 0x572b50 (ReadQuestGuardObject's QuestGuard, its initializers)
    case Raw(O::SeerHut): r = ReadSeerHutObject(f, o, s, ctx); break;
    case Raw(O::QuestGuard): r = ReadQuestGuardObject(f, o, s, ctx); break;
    case Raw(O::Hero): case Raw(O::Prison): case Raw(O::RandomHero): r = ReadHeroObject(f, o, t, ctx); break;
    default: break;  // no data
    }
    if (r == kNotReproduced || f.error) return kNotReproduced;
    return 1;  // the reader's own result is ignored
}

// GF-IO13-B6: readMapObjects resizes its vectors to the file's counts (VC6 vector::insert: n * 0x44 template bytes,
// n * 0xC object bytes, no overflow or NULL check). A block the 32-bit image's heap gives is read (a short file then
// fails at the first short read, the vector already resized); past kHostBlockLimit (map_ids.h) the allocation fails
// or not with the heap and a count whose size wraps (0x80000000 x 0xC) writes past a small block: refused as
// host-dependent.
namespace {
constexpr uint64_t kImageTemplateSize = 0x44, kImageObjectSize = 0xC;
}  // namespace

int ReadMapObjects(MapFile& f, MapObjects& s, MapObjectsReadContext& ctx) {
    auto progress = [&]() {
        if (ctx.progress) ctx.progress();
    };
    s.noMaskTemplates.clear();
    uint32_t n = 0;
    int r = f.Read(&n, 4);
    if (Short(r, 4)) return -1;
    if (r < 0) return kNotReproduced;  // −1 passes the check; the count is then stack garbage
    if (!HostAllocates(n, kImageTemplateSize)) return kNotReproduced;
    s.templates.resize(n, ObjectTemplate{});  // existing entries stay; new ones copy the prototype
    for (uint32_t i = 0; i < n; ++i) {
        r = ReadObjectTemplate(f, s.templates[i], ctx.templates);
        if (r == kNotReproduced) return r;
        if (r < 0) return -1;
        if (i == n / 2) progress();
        if (r == kTemplateNoMask) s.noMaskTemplates.push_back(int32_t(i));
    }
    if (ctx.rebuildIndex && !ctx.rebuildIndex()) return kNotReproduced;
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
    if (!HostAllocates(count, kImageObjectSize)) return kNotReproduced;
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

// SoD_SP's LoHook 0x4ffbdd (handler 0x1001a990): the marker test.
bool SodSpBlobMarker(const MapObject& o, const ObjectTemplate& t, int32_t mapWidth) {
    return mod::SodSpLoaded() && int32_t(o.x) == mapWidth && o.y == 0 && o.z == 0 && t.type == 0x4c &&
           t.subtype == 13 && t.width == 2 && t.height == 2 && t.passability == 0x00007f3fffffffffull &&
           t.defName.size() == 12 && _stricmp(t.defName.c_str(), "AVWdwrx0.def") == 0;
}

}  // namespace h3::map
