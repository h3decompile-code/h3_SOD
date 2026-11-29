#include "h3/save/save_read.h"

#include <algorithm>
#include <cstring>

#include "h3/game/hero_level.h"
#include "h3/game/spells.h"
#include "h3/game/victory.h"
#include "h3/map/player_record.h"
#include "h3/save/save_ids.h"
#include "h3/save/save_records.h"

namespace h3::save {

namespace {

// A bounded little-endian reader with a sticky failure: reads past the end return zeros. Two modes: the parser
// (ReadSavedGame: the current version, anything the writers cannot produce is refused) and game::load
// (LoadSavedGameData: any version the original takes, only its checks; Undefined marks undefined behaviour).
class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    bool Ok() const { return error_.empty(); }
    size_t Pos() const { return pos_; }
    const std::string& Error() const { return error_; }
    void Fail(const std::string& why) {
        if (error_.empty()) error_ = why + " at " + std::to_string(pos_);
    }
    // game::load mode and the save's version.
    bool load = false;
    int32_t version = kSaveVersionCurrent;
    LoadReadContext* ctx = nullptr;
    bool undefined = false;
    bool streamError = false;  // the data ends in a stream error (not at the end of the stream)
    // Inside a loader that does not check its reads (TSeerHut::load, TQuestGuard::load, the quests' loads): a short
    // read leaves the original's destination as the stack had it and the loader goes on with that garbage (a seer
    // hut's artifact quest made of it crashes in setDefaultText), so game::load refuses it (Undefined).
    int unchecked = 0;
    struct Unchecked {
        explicit Unchecked(Reader& r) : r_(r) { ++r_.unchecked; }
        ~Unchecked() { --r_.unchecked; }
        Unchecked(const Unchecked&) = delete;
        Unchecked& operator=(const Unchecked&) = delete;
        Reader& r_;
    };
    // A check of the parser only.
    void Strict(bool bad, const char* why) {
        if (bad && !load) Fail(why);
    }
    // Undefined behaviour of the original (the parser refuses the data).
    void Undefined(const std::string& why) {
        if (Ok() && load) undefined = true;
        Fail(why);
    }
    // A bool the loader normalizes (`!= 0`); the parser keeps the byte.
    uint8_t Bool(uint8_t b) const { return load ? uint8_t(b != 0) : b; }
    void Get(void* out, size_t n) {
        if (!Ok() || n > n_ - pos_) {
            // After a stream error gzread returns −1, which most of the original's checks let through (an unsigned
            // compare) with the destination left as it was: stack garbage.
            if (Ok() && streamError) Undefined("a read past a stream error");
            if (Ok() && unchecked > 0) Undefined("a short read the original does not check");
            Fail("the data ends");
            std::memset(out, 0, n);
            return;
        }
        std::memcpy(out, p_ + pos_, n);
        pos_ += n;
    }
    uint8_t U8() {
        uint8_t v;
        Get(&v, 1);
        return v;
    }
    uint16_t U16() {
        uint8_t b[2];
        Get(b, 2);
        return ::h3::io::GetLe<uint16_t>(b);
    }
    uint32_t U32() {
        uint8_t b[4];
        Get(b, 4);
        return ::h3::io::GetLe<uint32_t>(b);
    }
    // An integral array read as one block (n · sizeof(T) bytes) and decoded field by field; a short read leaves
    // zeros, as Get does.
    template <class T>
    void Ints(T* a, size_t n) {
        std::vector<uint8_t> b(n * sizeof(T));
        Get(b.data(), b.size());
        rec::DecodeInts(b.data(), a, n);
    }
    template <class T, size_t N>
    void Ints(T (&a)[N]) {
        Ints(a, N);
    }
    template <class T, size_t N>
    void Ints(std::array<T, N>& a) {
        Ints(a.data(), N);
    }
    // H3Artifact entries (8 bytes each) read as one block.
    void Artifacts(game::HeroArtifact* a, size_t n) {
        std::vector<uint8_t> b(n * rec::kArtifactSize);
        Get(b.data(), b.size());
        rec::DecodeArtifacts(b.data(), n, a);
    }
    int8_t I8() { return int8_t(U8()); }
    int16_t I16() { return int16_t(U16()); }
    int32_t I32() { return int32_t(U32()); }
    std::string Chars(size_t n) {
        std::string s(n, '\0');
        if (n) Get(&s[0], n);
        return s;
    }
    // WriteString16: a word, then the bytes for a positive word. game::loadString (GOG 0x4bb990) makes a C string
    // of them (cut at the first NUL) and returns the word, which most callers test for a negative value.
    int32_t Str16(std::string& out) {
        const int16_t n = I16();
        out = n > 0 ? Chars(size_t(n)) : std::string();
        if (load) out.resize(std::strlen(out.c_str()));
        return n;
    }
    std::string Str16() {
        std::string s;
        Str16(s);
        return s;
    }
    // A loadString whose result the caller checks: a negative word fails the load.
    std::string Str16Checked() {
        std::string s;
        if (Str16(s) < 0) Fail("a negative string length");
        return s;
    }
    // A dword length, then the bytes (the std::string writes of town::save, hero::save, the quests, ...).
    // readLengthPrefixedString: resize to the length, then the bytes (embedded NULs kept). A length
    // past the data: the load ends at a later checked read, unless the allocation itself fails (undefined here).
    std::string Str32() {
        const uint32_t n = U32();
        if (n > Remaining()) {
            if (load && (n > kHugeCount || streamError || unchecked > 0)) Undefined("a string of " + std::to_string(n) + " bytes");
            Fail("a string past the end");
            return std::string();
        }
        return Chars(n);
    }
    size_t Remaining() const { return n_ - pos_; }
    // A count the original resizes a vector to: negative (a resize to a huge size) or one too big to allocate is
    // undefined for game::load; the parser refuses counts above the limit.
    bool Count(int64_t n, int64_t limit = 0x100000) {
        if (n < 0) {
            if (load) Undefined("a negative count");
            Fail("a negative count");
        } else if (n > limit) {
            if (load && n > kHugeCount) Undefined("a count of " + std::to_string(n));
            Fail("a count of " + std::to_string(n));
        }
        return Ok();
    }
    static constexpr int64_t kHugeCount = 0x1000000;

private:
    const uint8_t* p_;
    size_t n_;
    size_t pos_ = 0;
    std::string error_;
};

void Put32(uint8_t* p, uint32_t v) { ::h3::io::PutLe(p, v); }
void Put16(uint8_t* p, uint16_t v) { ::h3::io::PutLe(p, v); }

// armyGroup::load GOG 0x44aa40: seven types, then seven counts.
void ReadArmy(Reader& r, int32_t (&types)[game::kArmySlotCount], int32_t (&counts)[game::kArmySlotCount]) {
    r.Ints(types);
    r.Ints(counts);
}
void ReadArmy(Reader& r, map::Army& a) { ReadArmy(r, a.types, a.counts); }

// generator::load (GOG 0x4b85a0) reads its creatures as a byte, 0xFF is −1, any other value unsigned.
int32_t ByteId(Reader& r) {
    const uint8_t b = r.U8();
    return b == 0xff ? -1 : int32_t(b);
}

// loadHeroId (GOG 0x4ba210), also in playerData::load, town::load, SGameSetupOptions::load and
// NewSMapHeader::load: ByteId, and below version 25 the heroes 0x80 and 0x81 become 0x92 and 0x9c.
int32_t HeroId(Reader& r) {
    const int32_t id = ByteId(r);
    if (r.version < 25 && id == kLegacyHeroCatherine) return kHeroCatherine;
    if (r.version < 25 && id == kLegacyHeroGeneralKendal) return kHeroGeneralKendal;
    return id;
}

uint64_t Bits(const uint8_t* b, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i)
        if ((b[i >> 3] >> (i & 7)) & 1) v |= uint64_t(1) << i;
    return v;
}

// type_obscuring_object: x, y, z (words), the valid byte, the packed position, the cell's object type, its entrance
// byte and its data, as they stand in the save (+0x00..+0x17 of a hero or a boat).
struct ObscuringRecord {
    uint16_t x = 0, y = 0, z = 0;
    uint8_t valid = 0;
    uint32_t position = 0;
    int32_t type = 0;
    uint8_t entrance = 0;
    uint32_t extra = 0;
};

// type_obscuring_object::load GOG 0x4d74f0: the fields in order (a short read fails the whole load: the reader's).
ObscuringRecord LoadObscuring(Reader& r) {
    ObscuringRecord o;
    o.x = r.U16();
    o.y = r.U16();
    o.z = r.U16();
    o.valid = r.U8();
    o.position = r.U32();
    o.type = r.I32();
    o.entrance = r.U8();
    o.extra = r.U32();
    return o;
}

// hero::load (GOG 0x4d7a20) with type_obscuring_object::load. Below version 25 the sex and the biography are
// not in the save (they keep their values); up to version 30 there are 18 equipped slots (the 19th becomes the
// default artifact −1, −1); below version 32 the blocked slots are not in the save.
void ReadHero(Reader& r, game::HeroState& h) {
    // Inlined here: armyGroup::load GOG 0x44aa40 (the army).
    const ObscuringRecord o = LoadObscuring(r);  // what the hero stands on
    h.x = int16_t(o.x);
    h.y = int16_t(o.y);
    h.z = int16_t(o.z);
    h.isVisible = o.valid;
    h.mixedPosition = o.position;
    h.objectTypeUnder = o.type;
    h.objectBelowFlag = o.entrance;
    h.objectBelowSetup = o.extra;
    if (r.version >= 25) {
        h.isFemale = r.load ? int32_t(r.I8()) : int32_t(r.U8());
        h.customBio = r.Bool(r.U8());
        h.biography = r.Str32();
    }
    h.owner = r.I8();
    h.patrolRadius = r.I8();
    h.moraleBonus = r.I8();
    h.luckBonus = r.I8();
    h.backpackCount = r.U8();
    h.disguisePower = r.I8();
    h.flyPower = r.I8();
    h.waterwalkPower = r.I8();
    h.dimDoorCastCount = r.I8();
    h.visionPower = r.I8();
    h.id = r.U8();  // hero::load: unsigned
    h.heroClass = r.I8();
    h.picture = r.U8();
    h.patrolX = r.U8();
    h.patrolY = r.U8();
    h.unk47 = r.U8();
    h.unk48 = r.U8();
    h.levelSeed = r.U8();
    h.unk90 = r.U8();
    h.destX = r.I32();
    h.destY = r.I32();
    h.destZ = r.I16();
    h.unk3f = r.I16();
    h.maxMovement = r.I32();
    h.movement = r.I32();
    h.experience = r.I32();
    h.secSkillCount = r.I32();
    h.spellPoints = r.I16();
    h.level = r.I16();
    h.unk41 = r.I16();
    for (uint32_t& v : h.visitedObjects) v = r.U32();
    for (uint32_t& v : h.unk7f) v = r.U32();
    h.flags = r.U32();
    ReadArmy(r, h.armyTypes, h.armyCounts);
    r.Get(h.name, 0xd);
    r.Get(h.secSkill, game::kSecondarySkillCount);
    r.Get(h.secSkillPosition, game::kSecondarySkillCount);
    r.Get(h.primarySkill, game::kPrimarySkillCount);
    r.Get(h.learnedSpells, game::kHeroSpellCount);
    r.Get(h.availableSpells, game::kHeroSpellCount);
    if (r.version <= 30) {
        r.Artifacts(h.bodyArtifacts, 18);
        h.bodyArtifacts[18] = {-1, -1};
    } else {
        r.Artifacts(h.bodyArtifacts, game::kArtifactSlotCount);
    }
    r.Artifacts(h.backpack, game::kBackpackSize);
    if (r.version >= 32) r.Get(h.blockedSlots, 0xf);
    h.isSleeping = r.Bool(r.U8());
    uint8_t towns[6];
    r.Get(towns, 6);
    const uint64_t v = Bits(towns, 48);
    h.visitedTowns[0] = uint32_t(v);
    h.visitedTowns[1] = uint32_t(v >> 32);
}

// town::load (GOG 0x5bcd60). Below version 25 the name is 13 bytes (copied through the text buffer
// [0x6973d8] as a C string); from 25 a word length, read into that 768-byte buffer.
void ReadTown(Reader& r, game::TownState& t) {
    // Inlined here: armyGroup::load GOG 0x44aa40 (the garrison).
    t.number = r.U8();
    t.owner = r.I8();
    t.builtThisTurn = r.U8();
    t.unk03 = r.U8();
    t.type = r.U8();
    t.x = r.U8();
    t.y = r.U8();
    t.z = r.U8();
    t.boatX = r.U8();
    t.boatY = r.U8();
    ReadArmy(r, t.garrisonTypes, t.garrisonCounts);
    t.garrisonHero = HeroId(r);
    t.visitingHero = HeroId(r);
    t.mageLevel = r.I8();
    t.unk32 = r.U8();
    if (r.version >= 25) {
        const uint16_t n = r.U16();
        if (r.load && n >= 768) r.Undefined("a town name past the text buffer");
        t.name = r.Chars(n);
    } else {
        t.name = r.Chars(13);
        // Without a NUL the copy runs on into what the text buffer held.
        if (std::strlen(t.name.c_str()) == 13) r.Undefined("a 13-byte town name without a NUL");
    }
    if (r.load) t.name.resize(std::strlen(t.name.c_str()));
    r.Ints(t.recruits);
    r.Ints(t.dwellingBonus);
    r.Get(t.guildSpells, game::kGuildLevelCount);
    r.Ints(&t.built, 1);
    r.Ints(&t.builtIncluded, 1);
    r.Ints(&t.buildable, 1);
    r.Ints(&t.spells[0][0], sizeof t.spells / sizeof t.spells[0][0]);
    uint8_t excluded[game::kHeroSpellCount];
    r.Get(excluded, game::kHeroSpellCount);
    // town::load takes the 70 bits from the first 9 bytes; the rest is ignored.
    for (int i = 9; i < game::kHeroSpellCount; ++i) r.Strict(excluded[i] != 0, "a non-zero byte after a town's spell bits");
    const uint64_t lo = Bits(excluded, 64);
    t.excludedSpells[0] = uint32_t(lo);
    t.excludedSpells[1] = uint32_t(lo >> 32);
    t.excludedSpells[2] = (excluded[8] & 0x3f);
    r.Strict((excluded[8] & 0xc0) != 0, "a town's spell bit past 70");
    const uint8_t pond = r.U8();
    t.manaVortex = pond & 1;
    t.mysticPondCount = int8_t((pond >> 1) & 7);
    t.mysticPondType = int8_t(pond) >> 4;  // town::load: the signed byte
    t.portalCreature = r.I32();
    t.portalCount = r.I16();
}

// playerData::load (GOG 0x4ba260): the combination bits (bitset<12>) are in the save from version 37.
void ReadPlayer(Reader& r, PlayerRecord& p) {
    uint8_t* q = p.raw.data();
    q[0x00] = r.U8();
    q[0x01] = r.U8();
    // The hero ids (+0x04, the 8 heroes, the 2 tavern heroes) are dwords.
    Put32(q + 0x04, uint32_t(HeroId(r)));
    for (int i = 0; i < map::kHeroListSize; ++i) Put32(q + 0x08 + 4 * i, uint32_t(HeroId(r)));
    Put32(q + 0x28, uint32_t(HeroId(r)));
    Put32(q + 0x2c, uint32_t(HeroId(r)));
    q[0x30] = r.U8();
    Put32(q + 0x34, r.U32());
    q[0x38] = r.U8();
    r.Get(q + 0x39, 4);
    q[0x3d] = r.U8();
    q[0x3e] = r.U8();
    q[0x3f] = r.U8();
    for (int i = 0; i < 0x48; ++i) q[0x40 + i] = r.U8();
    for (int i = 0; i < game::kResourceCount; ++i) Put32(q + 0x9c + 4 * i, r.U32());
    for (uint32_t off : {0xb8u, 0xbcu, 0xc0u, 0xc4u}) Put32(q + off, r.U32());
    q[0x88] = r.Bool(r.U8());
    if (r.version >= 37) {
        const uint16_t bits = r.U16();
        r.Strict((bits & 0xf000) != 0, "a player's bitset<12> with higher bits");
        Put32(q + 0xe8, r.load ? bits & 0xfffu : bits);
    }
}

// NewSMapHeader::loadVictoryCondition (GOG 0x4c3890): the bytes widen into the dwords of the condition.
void ReadVictory(Reader& r, map::MapHeader& h, uint8_t type) {
    h.SetU8(0x31, r.Bool(r.U8()));
    h.SetU8(0x32, r.Bool(r.U8()));
    if (!r.load) {
        // The parser keeps the bytes the writer writes.
        auto b = [&](size_t off) { h.SetU8(off, r.U8()); };
        switch (int8_t(type)) {
        case game::kVictoryArtifact: b(0x34); break;
        case game::kVictoryCreatures:
            b(0x38);
            h.SetI32(0x3c, r.I32());
            break;
        case game::kVictoryResources:
            b(0x40);
            h.SetI32(0x44, r.I32());
            break;
        case game::kVictoryUpgradeTown:
            b(0x48);
            b(0x4c);
            b(0x50);
            b(0x54);
            b(0x55);
            break;
        case game::kVictoryGrail:
        case game::kVictoryCaptureTown:
            b(0x48);
            b(0x4c);
            b(0x50);
            break;
        case game::kVictoryDefeatHero: b(0x64); break;
        case game::kVictoryDefeatMonster:
            b(0x68);
            b(0x6c);
            b(0x70);
            break;
        case game::kVictoryTransportArtifact:
            b(0x34);
            b(0x48);
            b(0x4c);
            b(0x50);
            break;
        case game::kVictorySurvive: h.SetI32(0x74, r.I32()); break;
        default: break;
        }
        return;
    }
    auto u8 = [&](size_t off) { h.SetI32(off, r.U8()); };
    auto xyz = [&](size_t off, bool ffIsMinus1) {
        for (size_t k = 0; k < 3; ++k) {
            const int32_t v = r.U8();
            h.SetI32(off + 4 * k, ffIsMinus1 && v == 0xff ? -1 : v);
        }
    };
    switch (int8_t(type)) {
    case game::kVictoryArtifact: u8(0x34); break;
    case game::kVictoryCreatures:
        u8(0x38);
        h.SetI32(0x3c, r.I32());
        break;
    case game::kVictoryResources:
        h.SetI32(0x40, r.I8());
        h.SetI32(0x44, r.I32());
        break;
    case game::kVictoryUpgradeTown:
        xyz(0x48, false);
        h.SetU8(0x54, r.U8());
        h.SetU8(0x55, r.U8());
        break;
    case game::kVictoryGrail: xyz(0x48, true); break;
    case game::kVictoryDefeatHero: h.SetI32(0x64, HeroId(r)); break;
    case game::kVictoryCaptureTown: xyz(0x48, false); break;
    case game::kVictoryDefeatMonster: xyz(0x68, false); break;
    case game::kVictoryTransportArtifact:
        u8(0x34);
        xyz(0x48, false);
        break;
    case game::kVictorySurvive: h.SetI32(0x74, r.I32()); break;
    default: break;
    }
}

// NewSMapHeader::loadLossCondition (GOG 0x4c3d90). Version 16 keeps the hero's position (three bytes)
// instead of its id; the id is a word (with the version-25 remap).
void ReadLoss(Reader& r, map::MapHeader& h, uint8_t type) {
    switch (int8_t(type)) {
    case game::kLossTown:
        if (r.load) {
            for (size_t k = 0; k < 3; ++k) h.SetI32(0x80 + 4 * k, r.U8());
        } else {
            h.SetU8(0x80, r.U8());
            h.SetU8(0x84, r.U8());
            h.SetU8(0x88, r.U8());
        }
        break;
    case game::kLossHero:
        if (r.version == 16) {
            for (size_t k = 0; k < 3; ++k) h.SetI32(0x8c + 4 * k, r.U8());
            // The id (+0x98, which game::save writes) stays what the header's stack copy held.
            if (r.load) r.Undefined("the loss hero's id of version 16 (stack garbage)");
        } else if (r.load) {
            int32_t id = r.I16();
            if (r.version < 25 && id == kLegacyHeroCatherine) id = kHeroCatherine;
            if (r.version < 25 && id == kLegacyHeroGeneralKendal) id = kHeroGeneralKendal;
            h.SetI32(0x98, id);
        } else {
            h.SetU16(0x98, r.U16());
        }
        break;
    case game::kLossTime: h.SetU16(0x9c, r.U16()); break;
    default: break;
    }
}

// NewSMapHeader::load (GOG 0x4c5630): the maximum hero level from version 27 (else 0), byte alignments below
// 28, the custom heroes from 30 (their players from 31, else all eight).
void ReadMapHeader(Reader& r, map::MapHeader& h) {
    // game::load reads into a SavedGameHeader on its stack (NewSMapHeader() then load) and assigns it to the game:
    // what the load does not write is the constructor's or the stack's, not the previous game's.
    if (r.load) h = map::MapHeader();
    r.Get(h.raw.data(), 4);
    h.SetU8(0x04, r.Bool(r.U8()));
    r.Get(h.raw.data() + 0x18, 4);
    h.SetU8(0x1c, r.Bool(r.U8()));
    h.name = r.Str16Checked();
    h.description = r.Str16Checked();
    h.SetU8(0x05, r.U8());
    h.SetU8(0x0b, r.version >= 27 ? r.U8() : 0);
    if (r.load) {
        h.SetU8(0x06, 0);
        h.SetU8(0x07, 0);
        h.SetU8(0x08, 0);
    }
    for (size_t i = 0; i < game::kPlayerCount; ++i) {
        const size_t s = map::kSlotOffset + map::kSlotSize * i;
        h.SetU8(s + 0x00, r.Bool(r.U8()));
        h.SetU8(s + 0x01, r.Bool(r.U8()));
        // The AI strategy: a char read into the int (sign-extended) by the load; the parser keeps the byte.
        if (r.load)
            h.SetI32(s + 0x04, int8_t(r.U8()));
        else
            h.SetU8(s + 0x04, r.U8());
        if (r.load) {
            const bool human = h.U8(s) != 0, computer = h.U8(s + 1) != 0;
            if (human && !computer) h.SetU8(0x07, uint8_t(h.U8(0x07) + 1));
            if (human) h.SetU8(0x08, uint8_t(h.U8(0x08) + 1));
            if (computer || human) h.SetU8(0x06, uint8_t(h.U8(0x06) + 1));
        }
        h.SetU16(s + 0x08, r.version < 28 ? r.U8() : r.U16());
        h.SetU8(s + 0x0a, r.Bool(r.U8()));
        h.SetU8(s + 0x0b, r.Bool(r.U8()));
        if (h.U8(s + 0x0b) != 0) {
            const uint8_t x = r.U8(), y = r.U8(), z = r.U8();
            if (r.load) {
                // The castle's position bit fields: x (10 bits) of the word +0x14, y (10 bits) and z (4 bits) of +0x16.
                h.SetU16(s + 0x14, uint16_t((h.U16(s + 0x14) & ~0x3ffu) | x));
                h.SetU16(s + 0x16, uint16_t((h.U16(s + 0x16) & ~0x3fffu) | y | (z & 0xf) << 10));
            } else {
                // The words keep only what is written: x and y in bits 0..7, z in bits 10..13 of the y word.
                h.SetU16(s + 0x14, x);
                h.SetU16(s + 0x16, uint16_t(y | (z & 0xf) << 10));
                if (uint8_t(int16_t(uint16_t(h.U16(s + 0x16) << 2)) >> 12) != z)
                    r.Fail("a main town level outside 4 signed bits");
            }
        }
        h.SetI32(s + 0x1c, HeroId(r));
        if (h.I32(s + 0x1c) != -1) {
            const int32_t portrait = HeroId(r);
            const std::string name = r.Str16();
            if (r.load) {
                // strcpy into the 0x10 bytes before the slot's hero vector (+0x34).
                h.SetI32(s + 0x20, portrait);
                if (name.size() >= 0x10) r.Undefined("a player slot's hero name past its buffer");
                std::memcpy(h.raw.data() + s + 0x24, name.c_str(), name.size() < 0x10 ? name.size() + 1 : 0x10);
            } else {
                h.SetU8(s + 0x20, uint8_t(portrait));
                if (name.size() >= 0x10 || std::strlen(name.c_str()) != name.size()) r.Fail("a player slot's hero name");
                std::memset(h.raw.data() + s + 0x24, 0, 0x10);
                std::memcpy(h.raw.data() + s + 0x24, name.data(), name.size() < 0x10 ? name.size() : 0xf);
            }
        } else if (r.load) {
            h.SetI32(s + 0x20, -1);
            h.SetU8(s + 0x24, 0);
        }
    }
    if (r.load && h.U8(0x07) == 0) h.SetU8(0x07, 1);
    h.SetU8(0x30, r.U8());
    if (r.load) {
        h.SetU8(0x78, 0);
        h.SetU8(0x79, 0xff);
    }
    if (h.U8(0x30) != uint8_t(game::kVictoryNone)) ReadVictory(r, h, h.U8(0x30));
    h.SetU8(0x7c, r.U8());
    if (r.load) {
        h.SetU8(0x9e, 0);
        h.SetU8(0x9f, 0xff);
    }
    if (h.U8(0x7c) != uint8_t(game::kLossNone)) ReadLoss(r, h, h.U8(0x7c));
    h.SetU8(0x0c, r.U8());
    if (h.U8(0x0c) != 0) {
        r.Get(h.raw.data() + 0x0d, 8);
    } else if (r.load) {
        for (uint8_t i = 0; i < game::kPlayerCount; ++i) h.SetU8(0x0d + i, i);
    }
    h.customHeroes.clear();
    if (r.version < 30) return;
    const uint8_t heroes = r.U8();
    for (int i = 0; i < heroes && r.Ok(); ++i) {
        const uint8_t key = r.U8();
        map::CustomHero c;
        const uint8_t portrait = r.U8();
        c.portrait = r.load ? (portrait == 0xff ? -1 : portrait) : int8_t(portrait);
        c.name = r.Str32();
        c.players = r.version >= 31 ? r.U8() : 0xff;
        // map::insert keeps the first of a repeated key.
        if (!h.customHeroes.emplace(int32_t(key), c).second) r.Strict(true, "a repeated custom hero");
    }
}

// SGameSetupOptions::load (GOG 0x4be260): the colors are read twice into the same 8 bytes (the second copy
// stays); below version 28 the map path becomes "maps".
void ReadSetupOptions(Reader& r, std::array<uint8_t, 0x1cc>& o) {
    uint8_t* q = o.data();
    r.Get(q, 8);
    uint8_t again[8];
    r.Get(again, 8);
    r.Strict(std::memcmp(q, again, 8) != 0, "different copies of the setup options' first 8 bytes");
    if (r.load) std::memcpy(q, again, 8);
    r.Get(q + 0x10, 0x20);
    r.Get(q + 0x30, 8);
    q[0x38] = r.U8();
    r.Get(q + 0x39, 0xfb);
    r.Get(q + 0x134, 0x64);
    if (r.version < 28) std::memcpy(q + 0x134, "maps", 5);
    r.Get(q + 0x198, 8);
    q[0x1a0] = r.U8();
    q[0x1a1] = r.Bool(r.U8());
    q[0x1a2] = r.U8();
    q[0x1a3] = r.U8();
    for (size_t i = 0; i < game::kPlayerCount; ++i) Put32(q + 0x1a4 + 4 * i, uint32_t(HeroId(r)));
    r.Get(q + 0x1c4, 8);
}

// SCampaign::load (GOG 0x48a310) from version 28 (the older fixed record is ReadLegacyCampaign). The secret
// flag is in the save from version 26; below 36 campaign 13 becomes 20 and 14 of the 21 completion flags are saved.
void ReadCampaign(Reader& r, CampaignInfo& c) {
    if (r.load) {
        c.scenarios.clear();
        c.crossover.clear();
    }
    c.artifactsPastHeroes.clear();  // m_carryoverArtifact.resize(count) below drops them
    c.cheater = r.Bool(r.U8());
    c.avgScoreAbove350 = r.version >= 26 ? r.Bool(r.U8()) : 0;
    c.mapIndex = r.U8();
    c.bigCampaignIndex = r.load ? int32_t(r.U8()) : int32_t(r.I8());
    if (r.version < 36 && c.bigCampaignIndex == 13) c.bigCampaignIndex = 20;
    c.i08 = r.I8();
    c.crossoverArrayIndex = r.U8();
    c.i10 = r.I8();
    c.text = r.Str32();
    if (r.version >= 36) {
        r.Get(c.b24.data(), 0x15);
    } else {
        r.Get(c.b24.data(), 14);
        std::fill(c.b24.begin() + 14, c.b24.end(), uint8_t(0));
    }
    c.scenarios.resize(r.U8());
    for (CampaignScenario& e : c.scenarios) {
        e.b00 = r.Bool(r.U8());
        e.i04 = r.I32();
        e.i08 = r.I32();
        e.b10 = r.U8();
        e.b0c = r.U8();
    }
    c.crossover.resize(r.U8());
    for (CrossoverGroup& g : c.crossover) {
        g.heroes.resize(r.U8());
        for (game::HeroState& h : g.heroes) ReadHero(r, h);
        g.artifacts.resize(r.U16());
        for (game::HeroArtifact& a : g.artifacts) {
            a.id = r.I16();
            a.extra = r.I16();
        }
    }
    c.i6c.resize(r.U8());
    for (int32_t& v : c.i6c) v = r.I16();
}

// The legacy campaign record of SCampaign::load (GOG 0x48a310) below version 28: one 0x66a9-byte read of the old
// fixed SCampaign (customcampaign_legacy.h): +0 the current map, +1 the campaign (signed), +2 the cheater byte, +5 the
// number of scenarios (int), +9 the file name (char[61]), +0x6e completed[8][32], +0x16e days[8][32] (i16),
// +0x36e scores[8][32] (i16), +0x56e the campaigns completed (8; 7 are kept), +0x576 the briefing choice (int),
// +0x207f the crossover heroes [2][8] in the old 0x462-byte layout, +0x669f their counts [2] (signed).
constexpr size_t kLegacyCampaignSize = 0x66a9, kLegacyHeroSize = 0x462;
// g_legacyCampaignScenarioIndices (GOG 0x63d8c8): int[7][4], read at [campaign * 4 + scenario].
constexpr int32_t kLegacyScenarioIndices[28] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                                                0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

int32_t LegacyI32(const uint8_t* p) { return ::h3::io::GetLe<int32_t>(p); }
int16_t LegacyI16(const uint8_t* p) { return ::h3::io::GetLe<int16_t>(p); }

// The old hero at `o` into a copy of the stack hero: id, owner, name (strcpy), class, portrait, the word at +0x3f,
// experience, level, level seed, the byte at +0x90, army, secondary skills and their count; then equipArtifact of the
// 19 slots read from +0x129 (the old record has 18: the 19th is the first backpack entry), addToBackpack of the 64
// entries at their index, addSpell of the spellbook's spells and the four primary skills stored as they are.
bool ConvertLegacyHero(Reader& r, const uint8_t* o, game::HeroState& h, const game::HeroWorld& w) {
    const game::HeroTables& t = *r.ctx->tables;
    h.id = LegacyI32(o + 0x1a);
    h.owner = int8_t(o[0x1e]);
    const void* end = std::memchr(o + 0x1f, 0, 13);
    if (!end) {
        r.Undefined("a legacy crossover hero's name without a NUL");
        return false;
    }
    std::memcpy(h.name, o + 0x1f, size_t(static_cast<const uint8_t*>(end) - (o + 0x1f)) + 1);
    h.heroClass = LegacyI32(o + 0x2c);
    h.picture = o[0x30];
    h.unk3f = LegacyI16(o + 0x3b);
    h.experience = LegacyI32(o + 0x4d);
    h.level = LegacyI16(o + 0x51);
    h.levelSeed = o[0x8b];
    h.unk90 = o[0x8c];
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        h.armyTypes[i] = LegacyI32(o + 0x8d + 4 * i);
        h.armyCounts[i] = LegacyI32(o + 0xa9 + 4 * i);
    }
    std::memcpy(h.secSkill, o + 0xc5, sizeof h.secSkill);
    std::memcpy(h.secSkillPosition, o + 0xe1, sizeof h.secSkillPosition);
    h.secSkillCount = LegacyI32(o + 0xfd);
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
        const game::HeroArtifact a{LegacyI32(o + 0x129 + 8 * slot), LegacyI32(o + 0x12d + 8 * slot)};
        if (a.id == -1) continue;
        if (a.id < 0 || a.id >= game::kArtifactCount ||
            (a.id == content::Raw(content::ArtifactId::SpellScroll) && (a.extra < 0 || a.extra >= game::kHeroSpellCount))) {
            r.Undefined("a legacy crossover hero's artifact past the tables");
            return false;
        }
        game::EquipArtifact(h, a, slot, t, w);
    }
    for (int k = 0; k < game::kBackpackSize; ++k) {
        const game::HeroArtifact a{LegacyI32(o + 0x1b9 + 8 * k), LegacyI32(o + 0x1bd + 8 * k)};
        if (a.id != -1 && game::AddToBackpack(h, a, k) < 0) {
            r.Undefined("a legacy crossover hero's backpack moved past its end");
            return false;
        }
    }
    for (int i = 0; i < game::kHeroSpellCount; ++i)
        if (o[0x3ba + size_t(i)]) game::AddSpell(h, i);
    for (int k = 0; k < game::kPrimarySkillCount; ++k) h.primarySkill[k] = int8_t(o[0x446 + size_t(k)]);
    return true;
}

// SCampaign::load GOG 0x48a310 below version 28 (the record described above).
void ReadLegacyCampaign(Reader& r, CampaignInfo& c, int32_t previousMapKind) {
    std::vector<uint8_t> rec(kLegacyCampaignSize);
    {
        // The original does not check this read (`infile->read(&saved, sizeof saved)`): data that ends inside the
        // record leaves the rest of its stack copy as it was, and the crossover heroes are converted from it
        // (equipArtifact of garbage ids: a fault or not by the stack's contents) before game::load fails later.
        const Reader::Unchecked unchecked(r);
        r.Get(rec.data(), rec.size());
    }
    if (!r.Ok()) return;
    const uint8_t* b = rec.data();
    c.mapIndex = b[0];
    c.cheater = b[2];
    c.i10 = LegacyI32(b + 0x576);
    c.i08 = -1;
    c.bigCampaignIndex = int8_t(b[1]);
    c.crossoverArrayIndex = 0;
    const void* end = std::memchr(b + 9, 0, kLegacyCampaignSize - 9);  // strlen reads on through the record
    if (!end) return r.Undefined("a legacy campaign file name without a NUL");
    c.text.assign(reinterpret_cast<const char*>(b + 9), size_t(static_cast<const uint8_t*>(end) - (b + 9)));
    c.avgScoreAbove350 = 0;
    c.b24.fill(0);
    std::memcpy(c.b24.data(), b + 0x56e, 7);
    const int32_t n = LegacyI32(b + 5);
    if (n < 0 || n > 0x10000) return r.Undefined("a legacy campaign of " + std::to_string(n) + " scenarios");
    c.scenarios.assign(size_t(n), CampaignScenario{0, 0, 0, 0xff, 0});  // CampaignScenarioInfo(): index -1
    const int32_t campaign = c.bigCampaignIndex;
    for (int32_t i = 0; i < n; ++i) {
        const int64_t at = int64_t(campaign) * 32 + i;  // [campaign][i] of the [8][32] arrays
        const int64_t table = int64_t(campaign) * 4 + i;
        if (at < -0x6e || 0x36e + 2 * at + 2 > int64_t(kLegacyCampaignSize) || table < 0 || table >= 28)
            return r.Undefined("a legacy campaign scenario outside its tables");
        CampaignScenario& e = c.scenarios[size_t(i)];
        e.i04 = LegacyI16(b + 0x16e + 2 * at);
        e.b0c = uint8_t(kLegacyScenarioIndices[table]);
        e.i08 = LegacyI16(b + 0x36e + 2 * at);
        e.b00 = b[0x6e + at];
    }
    c.crossover.assign(2, CrossoverGroup{});
    c.artifactsPastHeroes.clear();  // the legacy record resize(2)s both pool vectors
    const int8_t counts[2] = {int8_t(b[0x669f]), int8_t(b[0x66a0])};
    for (int pool = 0; pool < 2; ++pool) {
        if (counts[pool] < 0) return r.Undefined("a negative legacy crossover hero count");
        if (counts[pool] == 0) continue;
        if (pool * 8 + counts[pool] > 16) return r.Undefined("a legacy crossover pool read past the hero array");
        if (!r.ctx || !r.ctx->legacyCampaignHero || !r.ctx->tables)
            return r.Undefined("legacy crossover heroes (copies of a partly uninitialized stack hero)");
        game::HeroWorld w;
        w.mapKind = previousMapKind;  // game +0x1f698 is the previous game's until the header is applied
        w.rus = r.ctx->rus;
        c.crossover[size_t(pool)].heroes.assign(size_t(counts[pool]), *r.ctx->legacyCampaignHero);
        for (int k = 0; k < counts[pool]; ++k)
            if (!ConvertLegacyHero(r, b + 0x207f + kLegacyHeroSize * size_t(pool * 8 + k),
                                   c.crossover[size_t(pool)].heroes[size_t(k)], w))
                return;
    }
}

// SavedGameHeader::load (GOG 0x4bc750): the versions 16..18 and 25..42; the map kind (game version) is in the save from
// version 40, before that it follows the version (up to 18: RoE, up to 30: AB, then SoD). An AB game is refused while
// the resource mode is 2 (forced low Bink).
void ReadHeader(Reader& r, SaveGameState& s) {
    const int32_t previousMapKind = s.mapKind;
    uint8_t magic[8];
    r.Get(magic, 8);
    r.Strict(std::memcmp(magic, "H3SV", 4) != 0 || (magic[4] != 'G' && magic[4] != 'C') || magic[5] || magic[6] ||
                 magic[7],
             "not a saved game");
    const int32_t version = r.I32();
    if (!r.Ok()) return;
    r.version = version;
    if (r.ctx) r.ctx->version = version;
    r.Strict(version != kSaveVersionCurrent, "a header version other than 0x2a");
    if (version > kSaveVersionCurrent) return r.Fail("a version above 42");
    if (version >= 40) {
        s.mapKind = r.I32();
    } else {
        if (version < 25 && (version < 16 || version > 18)) return r.Fail("a version the game does not take");
        s.mapKind = version <= 18 ? kSaveMapKindRoe : version <= 30 ? kSaveMapKindAb : kSaveMapKindSod;
    }
    if (r.load && s.mapKind == kSaveMapKindAb && r.ctx && r.ctx->forcedBinkLow) return r.Fail("an AB game in the forced Bink mode");
    r.Get(s.headerStack.data(), 0x20);
    ReadMapHeader(r, s.mapInfo);
    ReadSetupOptions(r, s.setupOptions);
    const uint16_t campaign = r.U16();
    r.Strict(campaign > 0xff, "a campaign word above 0xff");
    s.campaign = r.load ? uint8_t(campaign != 0) : uint8_t(campaign);
    if (r.load) s.campaignInfo = CampaignInfo{};  // the stack header's SCampaign() is assigned even when not read
    r.Strict((magic[4] == 'C') != (s.campaign != 0), "the magic and the campaign flag differ");
    if (s.campaign) {
        if (r.version >= 28) {
            ReadCampaign(r, s.campaignInfo);
        } else if (r.load) {
            ReadLegacyCampaign(r, s.campaignInfo, previousMapKind);
            if (!r.Ok()) return;
        } else {
            return r.Fail("a legacy campaign record (the parser reads the current version)");
        }
    }
    r.Get(s.nameBuffer.data(), 0x15f);
    size_t n = 0;
    while (n < 0x15f && s.nameBuffer[n]) ++n;
    if (n == 0x15f) r.Undefined("a save name without a NUL");
    s.saveName.assign(reinterpret_cast<const char*>(s.nameBuffer.data()), n);
    s.f1f454 = r.I16();
    s.f1f635 = r.I8();
    r.Get(s.isDead.data(), game::kPlayerCount);
    for (size_t p = 0; p < game::kPlayerCount; ++p) {
        const uint32_t human = r.U32();
        r.Strict(human > 1, "a human flag other than 0 or 1");
        if (r.ctx) r.ctx->humanFlags[p] = human;
        s.players[p].raw[0xe2] = uint8_t(human);
    }
    s.currentPlayer = r.I32();
}

// upgradeCellExtraInfo (GOG 0x4fe6c0): below version 25 the data of seven object kinds had narrower fields;
// they move into the current layout (each field from the old dword; the bits no field covers keep their value).
uint32_t Field(uint32_t v, int pos, int width, bool sign) {
    const uint32_t f = (v >> pos) & ((1u << width) - 1);
    return sign && (f >> (width - 1)) ? f | ~((1u << width) - 1) : f;
}
void SetField(uint32_t& d, int pos, int width, uint32_t value) {
    const uint32_t mask = ((1u << width) - 1) << pos;
    d = (d & ~mask) | ((value << pos) & mask);
}
void UpgradeCell(map::MapCell& c) {
    const uint32_t old = c.setup;
    uint32_t& d = c.setup;
    using content::ObjectType;
    switch (c.objectType) {
    case content::Raw(ObjectType::Artifact):  // guard 8 → 9 bits, the quantity 15 → 14 bits
        SetField(d, 31, 1, Field(old, 31, 1, false));
        if (!Field(d, 31, 1, false)) {
            SetField(d, 4, 9, Field(old, 4, 8, true));
            SetField(d, 13, 4, Field(old, 12, 4, true));
            SetField(d, 17, 14, Field(old, 16, 15, false));
        }
        break;
    case content::Raw(ObjectType::Corpse):  // DEAD_GUY: the artifact 7 → 10 bits
        SetField(d, 6, 10, Field(old, 6, 7, false));
        SetField(d, 16, 1, Field(old, 13, 1, false));
        SetField(d, 0, 5, Field(old, 0, 5, false));
        break;
    case content::Raw(ObjectType::Monster):  // the index 12 → 8 bits, then 4 unused bits
        SetField(d, 0, 12, Field(old, 0, 12, false));
        SetField(d, 12, 5, Field(old, 12, 5, true));
        SetField(d, 17, 1, Field(old, 17, 1, false));
        SetField(d, 18, 1, Field(old, 18, 1, false));
        SetField(d, 19, 8, Field(old, 19, 12, false));
        SetField(d, 27, 4, 0);
        SetField(d, 31, 1, Field(old, 31, 1, false));
        break;
    case content::Raw(ObjectType::Pyramid):
        SetField(d, 0, 1, Field(old, 0, 1, false));
        SetField(d, 5, 8, Field(old, 4, 8, false));
        SetField(d, 13, 8, Field(old, 12, 8, true));
        break;
    case content::Raw(ObjectType::TreasureChest):  // the artifact 8 → 10 bits
        SetField(d, 0, 10, Field(old, 0, 8, true));
        SetField(d, 10, 1, Field(old, 8, 1, false));
        SetField(d, 11, 4, Field(old, 9, 4, false));
        break;
    case content::Raw(ObjectType::Wagon):  // the artifact 8 → 10 bits
        SetField(d, 15, 10, Field(old, 15, 8, true));
        SetField(d, 13, 1, Field(old, 13, 1, false));
        SetField(d, 14, 1, Field(old, 14, 1, false));
        SetField(d, 25, 4, Field(old, 23, 4, true));
        SetField(d, 0, 5, Field(old, 0, 5, false));
        SetField(d, 5, 8, Field(old, 5, 8, false));
        break;
    case content::Raw(ObjectType::WarriorsTomb):  // the artifact 8 → 10 bits
        SetField(d, 0, 1, Field(old, 0, 1, false));
        SetField(d, 5, 8, Field(old, 5, 8, false));
        SetField(d, 13, 10, Field(old, 13, 8, true));
        break;
    default: break;
    }
}

// NewfullMap::loadMapLayer GOG 0x4fe920 (file, size, layer, version): size² cells from cell (0, 0, layer) on, row by
// row: terrain, its sprite, river, its sprite, road, its sprite (bytes), flags, object type (words), subtype, drawn
// object (words), the data (dword), the drawing list (a dword count and 4 bytes each); below version 25 the data is
// converted (UpgradeCell).
void LoadMapLayer(Reader& r, map::MapBody& b, int32_t size, int32_t level) {
    const size_t base = size_t(b.size) * size_t(b.size) * size_t(level);
    for (size_t k = 0; k < size_t(size) * size_t(size) && r.Ok(); ++k) {
        map::MapCell& c = b.cells[base + k];
        c.terrain = r.U8();
        c.terrainSprite = r.U8();
        c.river = r.U8();
        c.riverSprite = r.U8();
        c.road = r.U8();
        c.roadSprite = r.U8();
        c.flags = r.U16();
        c.objectType = r.U16();
        c.objectSubtype = r.I16();
        c.drawnObject = r.U16();
        c.setup = r.U32();
        const int32_t n = r.I32();
        if (!r.Count(n)) return;
        c.draws.resize(size_t(n));
        for (map::ObjectDraw& d : c.draws) {
            d.object = r.U16();
            d.tile = r.U8();
            d.layer = r.U8();
        }
        if (r.version < 25) UpgradeCell(c);
    }
}

uint64_t Mask48(Reader& r) {
    uint8_t b[6];
    r.Get(b, 6);
    uint64_t v = 0;
    for (int i = 0; i < 6; ++i) v |= uint64_t(b[i]) << (8 * i);
    return v;
}

// type_quest::load GOG 0x56cd00 (the base part every class's load ends in): the seer hut flag, the text variant,
// the deadline and the proposal, progress and completion texts (dword length + bytes). homm3-decomp matches it only to
// 25%; the field order and widths here follow the asm and the load tests.
void LoadQuestBase(Reader& r, map::Quest& q) {
    // Inlined here: readLengthPrefixedString GOG 0x485d90 (Str32).
    q.seerHut = r.U8();
    q.textVariant = r.U8();
    q.deadline = r.I32();
    q.proposal = r.Str32();
    q.progress = r.Str32();
    q.completion = r.Str32();
}

// type_experience_quest::load GOG 0x56d5f0: the level (an unsigned word).
void LoadExperienceQuest(Reader& r, map::Quest& q) {
    q.value = r.U16();
    LoadQuestBase(r, q);
}

// type_skill_quest::load GOG 0x56de60: the four primary skills (bytes).
void LoadSkillQuest(Reader& r, map::Quest& q) {
    r.Get(q.primary.data(), game::kPrimarySkillCount);
    LoadQuestBase(r, q);
}

// type_defeat_hero_quest::load GOG 0x56e580: the hero (a signed word, +0x44); the players' byte (+0x48) only in
// version 30 and from 36, else 0.
void LoadDefeatHeroQuest(Reader& r, map::Quest& q, QuestTail& t) {
    t.f44 = r.load ? uint32_t(int32_t(r.I16())) : r.U16();
    t.f48 = r.version < 30 || (r.version > 30 && r.version < 36) ? 0 : r.U8();
    LoadQuestBase(r, q);
}

// type_monster_quest::load GOG 0x56ed90: the position (dword, +0x44), the monster (word, +0x48), the killer (byte,
// +0x4c).
void LoadMonsterQuest(Reader& r, map::Quest& q, QuestTail& t) {
    t.f44 = r.U32();
    t.f48 = r.U16();
    t.f4c = r.U8();
    LoadQuestBase(r, q);
}

// type_artifact_quest::load GOG 0x56fcb0: a count byte, then the artifacts (signed words).
void LoadArtifactQuest(Reader& r, map::Quest& q) {
    const uint8_t n = r.U8();
    for (int i = 0; i < n; ++i) q.artifacts.push_back(r.I16());
    LoadQuestBase(r, q);
}

// type_creature_quest::load GOG 0x570e60: a count byte, then each stack's type (an unsigned word) and count (dword).
void LoadCreatureQuest(Reader& r, map::Quest& q) {
    const uint8_t n = r.U8();
    for (int i = 0; i < n; ++i) {
        q.creatureTypes.push_back(r.U16());
        q.creatureCounts.push_back(r.I32());
    }
    LoadQuestBase(r, q);
}

// type_resource_quest::load GOG 0x571b80: the seven amounts (dwords).
void LoadResourceQuest(Reader& r, map::Quest& q) {
    r.Ints(q.resources);
    LoadQuestBase(r, q);
}

// type_be_hero_quest::load GOG 0x572200: the hero (a signed word).
void LoadBeHeroQuest(Reader& r, map::Quest& q) {
    q.value = r.load ? uint32_t(int32_t(r.I16())) : r.U16();
    LoadQuestBase(r, q);
}

// type_belong_to_player_quest::load GOG 0x572820: the player (a byte).
void LoadBelongToPlayerQuest(Reader& r, map::Quest& q) {
    q.value = r.U8();
    LoadQuestBase(r, q);
}

// The quest pointer of a hut or guard: createQuest (GOG 0x573240) of a type byte (1..9; anything else makes no
// quest), then the class's load (vtable +0x2c). type_quest's constructor calls rand() % 3 (overwritten by the load).
int32_t ReadQuestOf(Reader& r, map::MapObjects& s, SaveExtras& x, uint8_t seerHut) {
    const uint8_t type = r.U8();
    if (type == 0) return -1;
    if (type > quest_type::kLast) {
        r.Strict(true, "a quest type above 9");
        return -1;
    }
    if (r.ctx) ++r.ctx->questRandCalls;
    map::Quest q;
    q.type = type;
    q.seerHut = seerHut;
    QuestTail t = DefaultQuestTail(type);
    switch (type) {
    case quest_type::kExperience: LoadExperienceQuest(r, q); break;
    case quest_type::kPrimarySkills: LoadSkillQuest(r, q); break;
    case quest_type::kDefeatHero: LoadDefeatHeroQuest(r, q, t); break;
    case quest_type::kDefeatMonster: LoadMonsterQuest(r, q, t); break;
    case quest_type::kArtifacts: LoadArtifactQuest(r, q); break;
    case quest_type::kCreatures: LoadCreatureQuest(r, q); break;
    case quest_type::kResources: LoadResourceQuest(r, q); break;
    case quest_type::kBeHero: LoadBeHeroQuest(r, q); break;
    default: LoadBelongToPlayerQuest(r, q); break;
    }
    s.quests.push_back(q);
    x.questTails.push_back(t);
    return int32_t(s.quests.size() - 1);
}

// TSeerHut::load (GOG 0x574a90) below version 28: the artifact (−1: no quest), the reward, a "no quest" byte,
// the players' bytes, a reserved byte, the text row and the name. type_artifact_quest(artifact, row) bans the
// artifact (game+0x4e2b4) and calls setDefaultText.
void ReadLegacySeerHut(Reader& r, SaveGameState& s, map::SeerHut& h, uint8_t& byte12) {
    const int32_t artifact = r.I32();
    h.rewardType = r.I32();
    h.reward = r.I32();
    h.reward2 = r.I32();
    const bool noQuest = r.U8() != 0;
    byte12 = r.U8();
    h.visited = r.U8();
    r.U8();
    const uint8_t row = r.U8();
    h.name = r.U8();
    if (!r.Ok()) return;
    if (noQuest || artifact == -1) {
        h.quest = -1;
        return;
    }
    if (r.ctx) ++r.ctx->questRandCalls;
    map::Quest q;
    q.type = quest_type::kArtifacts;
    q.seerHut = 1;
    q.textVariant = row;
    q.artifacts.push_back(artifact);
    if (artifact < 0 || artifact >= int32_t(s.scenario.artifactBanned.size()))
        return r.Undefined("a legacy seer hut's artifact past the banned table");
    s.scenario.artifactBanned[size_t(artifact)] = 1;
    if (!r.ctx || !r.ctx->questTexts) return r.Undefined("no quest texts for a legacy seer hut");
    if (map::SetQuestDefaultText(q, *r.ctx->questTexts) != 0) return r.Undefined("a legacy seer hut's quest text");
    map::MapObjects& o = s.map.objects;
    o.quests.push_back(q);
    s.extras.questTails.push_back(DefaultQuestTail(quest_type::kArtifacts));
    h.quest = int32_t(o.quests.size() - 1);
}

// NewfullMap::loadObjectType GOG 0x503f00: the DEF name, width, height, the four 48-bit masks (drawn, passable,
// shadow, trigger cells), the type (word), the subtype (dword) and the flat flag.
void LoadObjectType(Reader& r, map::ObjectTemplate& t) {
    t.defName = r.Str16();
    t.width = r.U8();
    t.height = r.U8();
    t.colors = Mask48(r);
    t.passability = Mask48(r);
    t.shadow = Mask48(r);
    t.entrances = Mask48(r);
    t.type = r.U16();
    t.subtype = r.I32();
    t.flat = r.Bool(r.U8());
}

// NewfullMap::loadObject GOG 0x5036d0: x, y, z (bytes) and the template index (word).
void LoadObject(Reader& r, map::MapObject& e) {
    e.x = r.U8();
    e.y = r.U8();
    e.z = r.U8();
    e.templateIndex = r.U16();
}

// NewfullMap::loadBlackBox GOG 0x500430 (a Pandora's box or an event): the treasure (loadTreasureData inlined: the
// message and the optional guards), experience, mana, morale, luck, the resources, the primary skills, then the
// secondary skills, artifacts and spells behind signed count bytes, and the creatures: a signed stack count, the army
// initialized, then each stack's type (a byte below version 25, else a word) and count. False: the reading stops.
bool LoadBlackBox(Reader& r, map::BlackBox& b) {
    b.hasTreasure = r.Bool(r.U8());
    if (b.hasTreasure) {
        b.treasure.message = r.Str16();
        b.treasure.hasGuards = r.Bool(r.U8());
        // Inlined here: armyGroup::load GOG 0x44aa40 (the guards).
        if (b.treasure.hasGuards) ReadArmy(r, b.treasure.guards);
    }
    b.experience = r.I32();
    b.mana = r.I32();
    b.morale = r.I8();
    b.luck = r.I8();
    for (int32_t& v : b.resources) v = r.I32();
    for (uint8_t& v : b.primary) v = r.U8();
    int8_t c = r.load ? r.I8() : int8_t(r.U8());
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.skills.resize(size_t(uint8_t(c)));
    for (auto& e : b.skills) {
        e.first = r.I8();
        e.second = r.I8();
    }
    c = r.load ? r.I8() : int8_t(r.U8());
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.artifacts.resize(size_t(uint8_t(c)));
    for (int32_t& a : b.artifacts) a = r.U8();
    c = r.load ? r.I8() : int8_t(r.U8());
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.spells.resize(size_t(uint8_t(c)));
    for (int32_t& v : b.spells) v = r.I8();
    // Inlined here: armyGroup::initialize GOG 0x44ab00, then the stacks; a negative count reads none, more than 7 write
    // past the army.
    const int8_t stacks = r.I8();
    if (stacks > game::kArmySlotCount) {
        r.Strict(true, "more than 7 stacks");
        if (r.load) {
            r.Undefined("more than 7 stacks");
            return false;
        }
    }
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        b.creatures.types[i] = -1;
        b.creatures.counts[i] = 0;
    }
    for (int i = 0; i < stacks && i < game::kArmySlotCount; ++i) {
        b.creatures.types[i] = r.version < 25 ? r.I8() : r.I16();
        b.creatures.counts[i] = r.I16();
        r.Strict(b.creatures.types[i] == -1, "an empty stack among the first ones");
    }
    r.Strict(stacks < 0, "a negative stack count");
    return true;
}

// NewfullMap::loadBlackBoxList GOG 0x500200: a signed word count, the vector resized, each box loaded.
bool LoadBlackBoxList(Reader& r, map::MapObjects& o) {
    const int16_t k = r.load ? r.I16() : int16_t(r.U16());
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.blackBoxes.resize(size_t(uint16_t(k)));
    for (map::BlackBox& b : o.blackBoxes)
        if (!LoadBlackBox(r, b)) return false;
    return true;
}

// NewfullMap::loadTreasureList GOG 0x4fef60: a signed word count, then each treasure (loadTreasureData inlined: the
// message, the guards flag and the guards).
bool LoadTreasureList(Reader& r, map::MapObjects& o) {
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.treasures.resize(size_t(uint16_t(k)));
    for (map::Treasure& t : o.treasures) {
        t.message = r.Str16();
        t.hasGuards = r.Bool(r.U8());
        // Inlined here: armyGroup::load GOG 0x44aa40 (the guards).
        if (t.hasGuards) ReadArmy(r, t.guards);
    }
    return true;
}

// NewfullMap::loadMonsterList GOG 0x501790: a signed word count, then each monster's message, resources and artifact
// byte (loadMonsterData inlined; game::load widens 0xff to -1).
bool LoadMonsterList(Reader& r, map::MapObjects& o) {
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.monsterMessages.resize(size_t(uint16_t(k)));
    for (map::MonsterMessage& e : o.monsterMessages) {
        e.message = r.Str16();
        for (int32_t& v : e.resources) v = r.I32();
        const uint8_t a = r.U8();
        e.artifact = r.load ? (a == 0xff ? -1 : a) : int8_t(a);
    }
    return true;
}

// NewfullMap::loadSeerList (inlined in NewfullMap::load): a signed word count, then each hut (TSeerHut::load GOG
// 0x574a90: the legacy record below version 28, else the quest, the reward, byte +0x12, the visits and the name).
bool LoadSeerList(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.seerHuts.resize(size_t(uint16_t(k)));
    s.extras.seerHutByte12.assign(o.seerHuts.size(), 0);
    for (size_t i = 0; i < o.seerHuts.size() && r.Ok(); ++i) {
        map::SeerHut& h = o.seerHuts[i];
        const Reader::Unchecked unchecked(r);  // TSeerHut::load checks none of its reads
        if (r.version < 28) {
            ReadLegacySeerHut(r, s, h, s.extras.seerHutByte12[i]);
            continue;
        }
        h.quest = ReadQuestOf(r, o, s.extras, 1);
        h.rewardType = r.I32();
        h.reward = r.I32();
        h.reward2 = r.I32();
        s.extras.seerHutByte12[i] = r.U8();
        h.visited = r.U8();
        h.name = r.U8();
    }
    return r.Ok();
}

// TQuestGuard::load GOG 0x573480: the quest (createQuest of the type byte and the class's load), then the visits byte.
void LoadQuestGuard(Reader& r, map::MapObjects& o, SaveExtras& x, map::QuestGuard& g) {
    g.quest = ReadQuestOf(r, o, x, 0);
    g.visited = r.U8();
}

// NewfullMap::loadQuestGuardList GOG 0x4fd950 (from version 25): an unsigned word count, then each guard (its quest is
// registered in the map's object data list: the quests vector here).
bool LoadQuestGuardList(Reader& r, map::MapObjects& o, SaveExtras& x) {
    // Inlined here: TQuestGuard::TQuestGuard GOG 0x572b50 (the resize: map::QuestGuard's initializers).
    const Reader::Unchecked unchecked(r);  // neither the count nor TQuestGuard::load's reads are checked
    o.questGuards.resize(r.U16());
    for (map::QuestGuard& g : o.questGuards) {
        LoadQuestGuard(r, o, x, g);
        if (!r.Ok()) return false;
    }
    return true;
}

// TTimedEvent::Load (GOG 0x4fc6a0): the humans flag is in the save from version 42 (else 1).
template <class E>
void ReadTimedEvent(Reader& r, E& e, bool checked) {
    e.text = checked ? r.Str16Checked() : r.Str16();
    r.Ints(e.resources);
    e.players = r.U8();
    e.humans = r.version >= 42 ? r.Bool(r.U8()) : 1;
    e.computers = r.U8();
    e.firstDay = r.U16();
    e.period = r.U16();
}

// NewfullMap::loadTimedEventList GOG 0x4fc500: a dword count, then each event (TTimedEvent::Load).
bool LoadTimedEventList(Reader& r, map::FullMap& m) {
    const int32_t n = r.I32();
    if (!r.Count(n)) return false;
    m.events.resize(size_t(n));
    for (map::TimedEvent& e : m.events) ReadTimedEvent(r, e, true);
    return true;
}

// NewfullMap::loadTownEventList GOG 0x4fc870: a dword count, then each event (TTownEvent::load inlined: the timed
// event, the town byte, the buildings (8 bytes) and the creatures (7 words)).
bool LoadTownEventList(Reader& r, map::MapObjects& o) {
    const int32_t n = r.I32();
    if (!r.Count(n)) return false;
    o.townEvents.resize(size_t(n));
    for (map::TownEvent& e : o.townEvents) {
        ReadTimedEvent(r, e.event, false);
        e.town = r.U8();
        r.Ints(&e.buildings, 1);
        r.Ints(e.creatures);
    }
    return true;
}

// NewfullMap::load (GOG 0x4fdbc0): the layers (loadMapLayer, the underground one if any), loadMapObjects (inlined:
// the templates by loadObjectType and the objects by loadObject), loadBlackBoxList, loadTreasureList, loadMonsterList,
// loadSeerList, loadQuestGuardList (from version 25), loadTimedEventList, loadTownEventList.
void ReadFullMap(Reader& r, SaveGameState& s) {
    map::FullMap& m = s.map;
    const int32_t size = s.mapInfo.Size();
    const uint8_t underground = s.mapInfo.U8(0x1c);
    if (size < 0 || !map::InitMapBody(m.body, size, underground)) {
        if (r.load) return r.Undefined("a map size outside 0..1024");
        r.Fail("a map size outside 0..1024");
        return;
    }
    // not ported: incProgressBar GOG 0x4ed2a0 — the loading screen's progress bar (drawing only).
    LoadMapLayer(r, m.body, size, 0);
    if (underground != 0) LoadMapLayer(r, m.body, size, 1);
    if (!r.Ok()) return;
    map::MapObjects& o = m.objects;
    if (r.load) {
        // The lists NewfullMap::load clears (new elements are default-constructed), the map's and the game's.
        o.templates.clear();
        o.objects.clear();
        o.treasures.clear();
        o.monsterMessages.clear();
        o.blackBoxes.clear();
        o.seerHuts.clear();
        o.questGuards.clear();
        o.quests.clear();
        s.extras.questTails.clear();
        m.events.clear();
        o.townEvents.clear();
        s.towns.clear();
        o.signs.clear();
        o.mines.clear();
        o.dwellings.clear();
        o.garrisons.clear();
        o.boats.clear();
        s.universities.clear();
        s.creatureBanks.clear();
    }
    // Inlined here: NewfullMap::loadMapObjects (a dword count of templates, then a dword count of objects).
    int32_t n = r.I32();
    if (!r.Count(n)) return;
    o.templates.resize(size_t(n));
    for (map::ObjectTemplate& t : o.templates) LoadObjectType(r, t);
    n = r.I32();
    if (!r.Count(n, 0x1000000)) return;
    o.objects.resize(size_t(n));
    for (map::MapObject& e : o.objects) LoadObject(r, e);
    if (!LoadBlackBoxList(r, o)) return;
    if (!LoadTreasureList(r, o)) return;
    if (!LoadMonsterList(r, o)) return;
    if (!LoadSeerList(r, s)) return;
    if (r.version >= 25 && !LoadQuestGuardList(r, o, s.extras)) return;
    if (!LoadTimedEventList(r, m)) return;
    LoadTownEventList(r, o);
}

// The plain game's pool counts are bytes (the signs' one signed); SoD_SP's are dwords.
int32_t PoolCount(Reader& r, bool dword, bool sign = false) {
    if (dword) return r.I32();
    return sign && r.load ? int32_t(r.I8()) : int32_t(r.U8());
}

// loadVector: a word count (a negative one is a resize to a huge size), then the elements.
void ReadPoints(Reader& r, std::vector<uint32_t>& v) {
    const int16_t n = r.I16();
    if (n < 0) {
        if (r.load) return r.Undefined("a negative vector count");
        r.Fail("a negative vector count");
        return;
    }
    v.resize(size_t(n));
    if (n) r.Ints(v.data(), size_t(n));
}

// A record's pointer to a hero (getHero) or a boat (getBoat): the model keeps the identifier at the pointer. The id
// -1 is getHero's NULL (`null`): the original loads on with it (only the record's replay, undo or save dereferences
// it). Another id outside the heroes points outside the array: refused.
int32_t RecordHero(Reader& r, const SaveGameState& s, int32_t id, bool& null) {
    null = false;
    if (!r.load) return id;
    if (id == -1) {
        null = true;
        return -1;
    }
    if (id < 0 || size_t(id) >= s.heroes.size()) {
        r.Undefined("a record's hero outside the heroes");
        return id;
    }
    return s.heroes[size_t(id)].id;
}
uint8_t RecordBoat(Reader& r, const SaveGameState& s, int8_t id) {
    if (!r.load) return uint8_t(id);
    if (id < 0 || size_t(id) >= s.map.objects.boats.size()) {
        r.Undefined("a record's boat outside the boats");
        return uint8_t(id);
    }
    return s.map.objects.boats[size_t(id)].index;
}

// The records' load (vtable +0x10), one function per class. The model keeps each record's bytes at the offsets of the
// original's object (EventRecord::raw) and the identifiers of the hero and boat its pointers point at.

// type_event_record::load GOG 0x49a5e0: the player (+4, one byte).
void LoadRecordBase(Reader& r, EventRecord& e) { e.raw[0x04] = r.U8(); }

// type_record_move_hero::load GOG 0x49a690 (the teleport keeps it): the hero (getHero of the id), the direction
// (+0x11), the source (+0x0c) and the destination (+0x12, unaligned).
void LoadMoveHeroRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    e.hero = RecordHero(r, s, r.I32(), e.heroNull);
    q[0x11] = r.U8();
    r.Get(q + 0x0c, 4);
    r.Get(q + 0x12, 4);
}

// type_record_claim_mine::load GOG 0x49aa70 (the claimed town keeps it): the mine or town (+8), the old owner
// (+0x0d), the new owner (+0x0c).
void LoadClaimMineRecord(Reader& r, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    r.Get(q + 0x08, 4);
    q[0x0d] = r.U8();
    q[0x0c] = r.U8();
}

// type_record_hide_boat::load GOG 0x49ad00: the boat (getBoat of a signed byte); its occupation fields (the previous
// and new occupied flags, the previous and new hero as shorts) only in versions 18..27, 29, 30 and from 35, else
// (0, 1, -1, -1).
void LoadHideBoatRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    e.boat = RecordBoat(r, s, r.I8());
    const int32_t v = r.version;
    if (v >= 0x12 && v != 0x1c && (v <= 0x1e || v >= 0x23)) {
        q[0x0d] = r.Bool(r.U8());
        q[0x0c] = r.Bool(r.U8());
        if (r.load) {
            Put32(q + 0x14, uint32_t(int32_t(r.I16())));
            Put32(q + 0x10, uint32_t(int32_t(r.I16())));
        } else {
            Put16(q + 0x14, r.U16());
            Put16(q + 0x10, r.U16());
        }
    } else {
        q[0x0d] = 0;
        q[0x0c] = 1;
        Put32(q + 0x14, 0xffffffffu);
        Put32(q + 0x10, 0xffffffffu);
    }
}

// type_record_show_boat::load GOG 0x49af40: the hide boat's, then the location (+0x18) and the previous one (+0x1c).
void LoadShowBoatRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    LoadHideBoatRecord(r, s, e);
    r.Get(e.raw.data() + 0x18, 4);
    r.Get(e.raw.data() + 0x1c, 4);
}

// type_record_erase::load GOG 0x49b190: the location, the object, the cell's data and subtype (+8..+0x17).
void LoadEraseRecord(Reader& r, EventRecord& e) {
    LoadRecordBase(r, e);
    r.Get(e.raw.data() + 0x08, 0x10);
}

// type_record_hide_hero::load GOG 0x49b430: the hero, the new owner (+0x0c), the previous owner byte: bits 0..5 the
// owner (+0x0d), bit 6 the town garrison flag (+0x0e); a negative byte stays whole with the flag 0.
void LoadHideHeroRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    e.hero = RecordHero(r, s, r.I32(), e.heroNull);
    q[0x0c] = r.U8();
    const uint8_t b = r.U8();
    if (r.load && b < 0x80) {
        q[0x0d] = b & 0x3f;
        q[0x0e] = (b >> 6) & 1;
    } else {
        // (the parser keeps every byte so: the same byte back)
        q[0x0d] = b;
        q[0x0e] = 0;
    }
}

// type_record_show_hero::load GOG 0x49b6d0: the hide hero's, then the location (+0x10), the previous one (+0x14), the
// boat flags (+0x18 on a boat now, +0x19 before).
void LoadShowHeroRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadHideHeroRecord(r, s, e);
    r.Get(q + 0x10, 4);
    r.Get(q + 0x14, 4);
    q[0x18] = r.U8();
    q[0x19] = r.U8();
}

// type_record_player_death::load GOG 0x49ba40: the dead player (+8).
void LoadPlayerDeathRecord(Reader& r, EventRecord& e) {
    LoadRecordBase(r, e);
    e.raw[0x08] = r.U8();
}

// type_record_shroud::load GOG 0x49bc90: the player, a short count, then the changes. A negative count: reserve
// allocates nothing (max(n, 0)) with the capacity's end before the start, and the loop (the count's low word, down to
// 0) push_backs 8-byte changes past the empty buffer from the second one on: refused.
bool LoadShroudRecord(Reader& r, EventRecord& e) {
    e.shroud.player = r.U8();  // the base's byte (the shroud model keeps it)
    const int16_t k = r.I16();
    if (k < 0) {
        if (r.load) {
            r.Undefined("a negative shroud count (push_back past the empty buffer)");
            return false;
        }
        r.Fail("a negative shroud count");
    }
    e.shroud.entries.resize(k < 0 ? 0 : size_t(k));
    for (map::ShroudEntry& x : e.shroud.entries) {
        x.x = r.U16();
        x.yz = r.U16();
        x.before = r.U16();
        x.after = r.U16();
    }
    return true;
}

// One record of game::loadRecordedEvents: the class g_recordCreators makes for the type and its load. false where the
// load stops.
bool ReadRecord(Reader& r, SaveGameState& s, EventRecord& e, int8_t type) {
    e = CreateEventRecord(uint8_t(type));
    switch (type) {
    case kRecordMoveHero:
    case kRecordTeleport: LoadMoveHeroRecord(r, s, e); break;
    case kRecordClaimMine:
    case kRecordClaimTown: LoadClaimMineRecord(r, e); break;
    case kRecordHideBoat: LoadHideBoatRecord(r, s, e); break;
    case kRecordShowBoat: LoadShowBoatRecord(r, s, e); break;
    case kRecordErase: LoadEraseRecord(r, e); break;
    case kRecordHideHero: LoadHideHeroRecord(r, s, e); break;
    case kRecordShowHero: LoadShowHeroRecord(r, s, e); break;
    case kRecordPlayerDeath: LoadPlayerDeathRecord(r, e); break;
    case kRecordShroud:
        if (!LoadShroudRecord(r, e)) return false;
        break;
    }
    return r.Ok();
}

// game::loadRecordedEvents GOG 0x49dac0: the count, then each record's type, the class g_recordCreators (0x6776b0)
// creates for it and its load.
void ReadRecords(Reader& r, SaveGameState& s) {
    const int32_t n = r.I32();
    if (n < 0 && r.load && r.Ok()) {
        // A negative count (a hacked save): reserve(n) allocates nothing (VC6's _Allocate takes max(n, 0): the
        // smallest heap entry, 16 bytes with its size at both ends, 8 for data) and sets the capacity's end before the
        // start; insert's room check (_End - _Last < 1, unsigned) then never grows the buffer. The loop (count-- of a
        // 32-bit count) reads records until a read or a type fails, which fails the load; two pointers fit, the third
        // overwrites the entry's closing size word (a later free coalesces garbage: the image faulted so).
        for (size_t k = 0;; ++k) {
            const int8_t type = r.I8();
            if (!r.Ok()) return;
            if (type <= 0 || type > kRecordShroud) return r.Fail("a record type outside 1..11");
            if (k >= 2) return r.Undefined("a negative record count: push_back past the empty buffer");
            s.records.push_back(EventRecord{});
            if (!ReadRecord(r, s, s.records.back(), type)) return;
        }
    }
    if (!r.Count(n)) return;
    s.records.resize(size_t(n));
    for (EventRecord& e : s.records) {
        const int8_t type = r.I8();
        if (!r.Ok()) return;
        if (type <= 0 || type > kRecordShroud) {
            r.Fail("a record type outside 1..11");
            return;
        }
        if (!ReadRecord(r, s, e, type)) return;
    }
}

// game::loadRumours GOG 0x4bbe40: the current rumour (a string copied into its buffer with strcpy), the canned
// rumours' flags, the count and the map's rumours. false where game::load stops reading.
bool LoadRumours(Reader& r, SaveGameState& s) {
    // A text longer than the buffer runs on over the canned rumours' flags, which are read next.
    if (!map::StoreRumourText(s.rumour, r.Str16Checked())) r.Undefined("a current rumour longer than its buffer");
    r.Get(s.rumour.cannedUsed.data(), 0x100);
    int32_t n = r.I32();
    if (!r.Count(n)) return false;
    s.scenario.rumors.resize(size_t(n));
    for (map::Rumor& e : s.scenario.rumors) {
        e.text = r.Str16Checked();
        e.used = r.Bool(r.U8());
    }
    return true;
}

// game::loadSignPool GOG 0x4b9070: a signed byte count (a dword with SoD_SP), then each sign's text and flag.
bool LoadSignPool(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    const int32_t n = PoolCount(r, s.sodSpCounts, true);
    if (!r.Count(n)) return false;
    o.signs.resize(size_t(n));
    for (map::Sign& e : o.signs) {
        e.message = r.Str16Checked();
        e.hasMessage = r.Bool(r.U8());
    }
    return true;
}

// game::loadMinePool GOG 0x4b9340 (the version decides the guards' layout).
bool LoadMinePool(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    map::MapObjects& o = s.map.objects;
    const int32_t n = PoolCount(r, s.sodSpCounts);
    if (!r.Count(n)) return false;
    o.mines.resize(size_t(n));
    for (map::Mine& e : o.mines) {
        e.owner = r.U8();
        e.type = r.U8();
        e.abandoned = r.Bool(r.U8());
        if (v >= 25) {
            ReadArmy(r, e.guards);
        } else {
            // Inlined here: armyGroup::initialize GOG 0x44ab00, then armyGroup::add GOG 0x44ace0(type, amount, −1) of one signed byte pair.
            for (int i = 0; i < game::kArmySlotCount; ++i) {
                e.guards.types[i] = -1;
                e.guards.counts[i] = 0;
            }
            const int32_t type = r.I8(), amount = r.I8();
            if (type != -1 && amount > 0) {
                e.guards.types[0] = type;
                e.guards.counts[0] = amount;
            }
        }
        e.x = r.U8();
        e.y = r.U8();
        e.z = r.U8();
    }
    return true;
}

// game::loadGarrisonPool GOG 0x4b96f0 (the version decides the removable flag).
bool LoadGarrisonPool(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    map::MapObjects& o = s.map.objects;
    const int32_t n = PoolCount(r, s.sodSpCounts);
    if (!r.Count(n)) return false;
    o.garrisons.resize(size_t(n));
    for (map::Garrison& e : o.garrisons) {
        e.owner = r.U8();
        ReadArmy(r, e.army);
        e.x = r.U8();
        e.y = r.U8();
        e.z = r.U8();
        // Below version 28: removable unless the game is a campaign ([0x69779c], set from the header).
        e.removable = v >= 28 ? r.Bool(r.U8()) : uint8_t(s.campaign == 0);
    }
    return true;
}

// game::loadBoatPool GOG 0x4b9a00: a byte count, each boat's fields and its type_obscuring_object (boat::load).
void LoadBoatPool(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    // Inlined here: type_obscuring_object::type_obscuring_object GOG 0x4d7470 (the resize: map::Boat's initializers).
    o.boats.resize(r.U8());
    s.extras.boatPositionBits.assign(o.boats.size(), 0);
    for (size_t i = 0; i < o.boats.size(); ++i) {
        map::Boat& b = o.boats[i];
        b.active = r.Bool(r.U8());
        b.index = r.U8();
        b.subtype = r.U8();
        b.unknown1b = r.U8();
        b.owner = r.U8();
        b.hero = r.load ? int32_t(r.U16()) : int32_t(r.I16());
        b.unknown24 = r.Bool(r.U8());
        const ObscuringRecord ob = LoadObscuring(r);  // the fields from x on
        b.x = ob.x;
        b.y = ob.y;
        b.z = ob.z;
        b.obscuring = ob.valid;
        const uint32_t w = ob.position;
        b.px = uint16_t(w & 0x3ff);
        b.py = uint16_t((w >> 16) & 0x3ff);
        b.pz = uint8_t((w >> 26) & 0xf);
        s.extras.boatPositionBits[i] = w & ~(0x3ffu | 0x3ffu << 16 | 0xfu << 26);
        b.cellObjectType = ob.type;
        b.cellEntrance = ob.entrance;
        b.cellSetup = ob.extra;
    }
}

// loadObjectVector GOG 0x4d2870 (the creature banks): a signed word count, each bank's record and its artifact list.
bool LoadObjectVector(Reader& r, SaveGameState& s) {
    // Inlined here: the vector's resize GOG 0x54cdb0 and the element copy GOG 0x54d120 (std::vector<CreatureBank>).
    const int16_t banks = r.I16();
    if (banks < 0) {
        if (r.load) {
            r.Undefined("a negative creature bank count");
            return false;
        }
        r.Fail("a negative creature bank count");
    }
    s.creatureBanks.resize(banks < 0 ? 0 : size_t(banks));
    for (CreatureBank& b : s.creatureBanks) {
        r.Get(b.raw.data(), 0x59);
        std::vector<uint32_t> list;
        ReadPoints(r, list);
        b.list.assign(list.begin(), list.end());
        // game::load's loadObjectVector resizes the cleared list: each bank is a copy of a temporary, and VC6's vector
        // copy allocates a buffer even for no artifacts.
        if (r.load) b.hasBuffer = true;
    }
    return true;
}

// game::load from SavedGameHeader::load on (the parser: game::save's order).
void ReadGame(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    s.g69955c = v >= 41 ? r.U8() : 0xff;
    if (v >= 34) {
        r.Get(s.scenario.artifactBanned.data(), game::kArtifactCount);
        r.Get(s.randomArtifacts.data(), game::kArtifactCount);
    } else if (v >= 25) {
        r.Get(s.scenario.artifactBanned.data(), 0x81);
        r.Get(s.randomArtifacts.data(), 0x81);
    }
    if (v >= 29)
        r.Get(s.scenario.bannedSkills.data(), game::kSecondarySkillCount);
    else
        s.scenario.bannedSkills.fill(0);
    if (!LoadRumours(r, s)) return;
    if (r.load) s.blackMarkets.clear();
    const int8_t markets = r.I8();
    if (markets < 0) {
        if (r.load) return r.Undefined("a negative black market count");
        r.Fail("a negative black market count");
    }
    s.blackMarkets.resize(markets < 0 ? 0 : size_t(markets));
    for (auto& e : s.blackMarkets) r.Get(e.data(), 0x1c);
    if (!r.Ok()) return;
    ReadFullMap(r, s);
    if (!r.Ok()) return;
    map::MapObjects& o = s.map.objects;
    if (!LoadSignPool(r, s)) return;
    if (!LoadMinePool(r, s)) return;
    const int16_t dwellings = r.I16();
    if (dwellings < 0 && r.load) return r.Undefined("a negative dwelling count");
    o.dwellings.resize(dwellings < 0 ? 0 : size_t(dwellings));
    for (map::Dwelling& d : o.dwellings) {
        d.owner = r.U8();
        d.type = r.U8();
        d.subtype = r.U8();
        for (int32_t& c : d.creatures) c = ByteId(r);
        r.Ints(d.counts);
        d.x = r.U8();
        d.y = r.U8();
        d.z = r.U8();
        ReadArmy(r, d.guards);
        d.unknown58 = r.U8();
    }
    if (!LoadGarrisonPool(r, s)) return;
    LoadBoatPool(r, s);
    s.obeliskCount = r.U8();
    r.Get(s.obeliskVisited.data(), 0x30);
    for (PlayerRecord& p : s.players) ReadPlayer(r, p);
    s.towns.resize(r.U8());
    for (game::TownState& t : s.towns) ReadTown(r, t);
    if (!r.Ok()) return;
    // loadHeroPool: 128 heroes below version 25 (the rest keep their values).
    if (s.heroes.size() < size_t(game::kHeroCount)) s.heroes.resize(game::kHeroCount);
    const size_t heroes = v < 25 ? kLegacyHeroPoolSize : size_t(game::kHeroCount);
    for (size_t i = 0; i < heroes; ++i) ReadHero(r, s.heroes[i]);
    if (v < 31) {
        uint8_t legacy[8];
        r.Get(legacy, 8);
    }
    if (v >= 25) {
        r.Get(s.scenario.heroOwner.data(), game::kHeroCount);
    } else {
        r.Get(s.scenario.heroOwner.data(), kLegacyHeroPoolSize);
        std::fill(s.scenario.heroOwner.begin() + kLegacyHeroPoolSize, s.scenario.heroOwner.end(), uint8_t(0x40));
    }
    if (v >= 31)
        for (int32_t& e : s.scenario.heroMayBeHiredBy) e = r.U8();
    s.f1f4d4 = r.U8();
    s.f1f634 = r.U8();
    s.grail.x = r.I16();
    s.grail.y = r.I16();
    s.grail.z = r.U8();
    s.grail.radius = r.U8();
    s.grail.present = r.Bool(r.U8());
    const int8_t kind = r.I8();
    r.Strict(uint8_t(kind) != uint8_t(s.mapKind), "the map kind differs from the header's");
    if (v < 40) s.mapKind = kind;
    s.cheater = r.U8();
    s.date.day = r.U16();
    s.date.week = r.U16();
    s.date.month = r.U16();
    r.Get(s.f1f644.data(), 0x20);
    r.Ints(s.artifactMerchant);
    r.Get(s.visited.data(), 0x20);
    r.Get(s.keymasters.data(), 8);
    r.Get(s.cartographers.data(), 6);
    r.Get(s.f4e372.data(), 3);
    r.Strict(r.U32() != 0, "a non-zero dword after the cartographers");
    s.scenario.mapWidth = s.scenario.mapHeight = s.mapInfo.Size();
    const size_t vision = size_t(s.map.body.underground + 1) * size_t(s.scenario.mapWidth) *
                          size_t(s.scenario.mapHeight) * 2;
    s.map.body.tileVision.assign(vision, 0);
    if (vision) r.Get(s.map.body.tileVision.data(), vision);
    // The monolith pools: 3 of each kind below version 32 (the other 5 keep their values).
    const size_t pools = v >= 32 ? 8 : 3;
    for (size_t i = 0; i < pools; ++i) ReadPoints(r, s.monolithsTwoWay[i]);
    for (size_t i = 0; i < pools; ++i) ReadPoints(r, s.monolithsOneWay[i]);
    ReadPoints(r, s.whirlpools);
    ReadPoints(r, s.gates.positions);
    std::vector<uint32_t> exits;
    ReadPoints(r, exits);
    s.gates.exits.assign(exits.begin(), exits.end());
    const int16_t universities = r.I16();
    if (universities < 0) {
        if (r.load) return r.Undefined("a negative university count");
        r.Fail("a negative university count");
    }
    s.universities.resize(universities < 0 ? 0 : size_t(universities));
    for (auto& e : s.universities) r.Get(e.data(), 0x10);
    if (!LoadObjectVector(r, s)) return;
    if (!r.Ok()) return;
    ReadRecords(r, s);
}

}  // namespace

int ReadSavedGame(const uint8_t* data, size_t size, SaveDialect dialect, SaveGameState& s, size_t* consumed,
                  std::string* error) {
    Reader r(data, size);
    s.sodSpCounts = dialect == SaveDialect::HdSodSp;
    s.hdTail.clear();
    ReadHeader(r, s);
    if (r.Ok()) ReadGame(r, s);
    if (r.Ok() && dialect == SaveDialect::HdSodSp && r.Pos() < size) {  // HD+'s block after the records
        const size_t at = r.Pos();
        s.hdTail.assign(data + at, data + size);
        r.Chars(size - at);
    }
    if (consumed) *consumed = r.Pos();
    if (!r.Ok()) {
        if (error) *error = r.Error();
        return -1;
    }
    return 0;
}

int LoadSavedGameData(const uint8_t* data, size_t size, SaveGameState& s, LoadReadContext& c, std::string* error) {
    // Inlined in this reading: game::loadSignPool GOG 0x4b9070, loadMinePool GOG 0x4b9340, loadGarrisonPool GOG
    // 0x4b96f0, loadBoatPool GOG 0x4b9a00, loadRumours GOG 0x4bbe40, loadObjectVector GOG 0x4d2870.
    Reader r(data, size < c.streamErrorAt ? size : c.streamErrorAt);
    r.load = true;
    r.ctx = &c;
    r.streamError = c.streamErrorAt <= size;
    c.questRandCalls = 0;
    s.sodSpCounts = false;
    s.hdTail.clear();
    ReadHeader(r, s);
    if (r.Ok()) ReadGame(r, s);
    if (!r.Ok()) {
        if (error) *error = r.Error();
        return r.undefined ? kNotReproduced : -1;
    }
    return 0;
}

int LoadNetCombatRecords(const uint8_t* data, size_t size, size_t& pos, NetCombatRecords& out) {
    if (pos > size) return -1;
    LoadReadContext c;
    Reader r(data + pos, size - pos);
    r.load = true;
    r.ctx = &c;
    ReadArmy(r, out.leftArmy);
    ReadArmy(r, out.rightArmy);
    ReadTown(r, out.town);
    ReadHero(r, out.leftHero);
    ReadHero(r, out.rightHero);
    pos += r.Pos();
    if (!r.Ok()) return r.undefined ? kNotReproduced : -1;
    return 0;
}

int LoadMapHeaderAt(const uint8_t* data, size_t size, size_t& pos, map::MapHeader& h, int32_t version) {
    if (pos > size) return -1;
    Reader r(data + pos, size - pos);
    r.load = true;
    r.version = version;
    ReadMapHeader(r, h);
    pos += r.Pos();
    if (!r.Ok()) return r.undefined ? kNotReproduced : -1;
    return 0;
}

int LoadSavedGameHeaderAt(const uint8_t* data, size_t size, size_t& pos, SaveGameState& s, LoadReadContext& c) {
    if (pos > size) return -1;
    Reader r(data + pos, size - pos);
    r.load = true;
    r.ctx = &c;
    ReadHeader(r, s);
    pos += r.Pos();
    if (!r.Ok()) return r.undefined ? kNotReproduced : -1;
    return 0;
}

int LoadSavedGameHeader(const uint8_t* data, size_t size, SaveGameState& s, LoadReadContext& c, std::string* error) {
    Reader r(data, size < c.streamErrorAt ? size : c.streamErrorAt);
    r.load = true;
    r.ctx = &c;
    r.streamError = c.streamErrorAt <= size;
    ReadHeader(r, s);
    if (!r.Ok()) {
        if (error) *error = r.Error();
        return r.undefined ? kNotReproduced : -1;
    }
    return 0;
}

}  // namespace h3::save
