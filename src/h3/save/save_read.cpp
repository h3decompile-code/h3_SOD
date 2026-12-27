#include "h3/save/save_read.h"

#include <algorithm>
#include <cstring>
#include <optional>

#include "h3/game/hero_level.h"
#include "h3/game/spells.h"
#include "h3/game/victory.h"
#include "h3/map/map_ids.h"
#include "h3/map/player_record.h"
#include "h3/mod/options.h"
#include "h3/save/save_ids.h"
#include "h3/save/sodsp_save.h"
#include "h3/save/save_records.h"
#include "h3/res/exe_image.h"

namespace h3::save {

namespace {

// A bounded little-endian reader with a sticky failure: reads past the end return zeros. Two modes: the parser
// (ReadSavedGame: the current version, anything the writers cannot produce is refused) and game::load
// (LoadSavedGameData: any version the original takes, only its checks; Undefined marks undefined behaviour).
class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    bool Ok() const { return error_.empty(); }
    bool PastEnd() const { return pastEnd_; }  // something asked for more than the data holds
    size_t Pos() const { return pos_; }
    const std::string& Error() const { return error_; }
    void Fail(const std::string& why) {
        if (error_.empty()) error_ = why + " at " + std::to_string(pos_);
    }
    // game::load mode and the save's version.
    bool load = false;
    int32_t version = kSaveVersionCurrent;
    // SoD_SP loaded (SaveDialect::SodSp, or game::load with rules.sodsp loaded): the counts follow its hooks (PoolCount)
    // and sodSpEventVersion is its save version as the sign pool's hooks read it (NewfullMap::load decoded its event).
    bool sodsp = false;
    int32_t sodSpEventVersion = 0;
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
    // A failed load (the original's -1) whose partial state the original goes on with but holds what the port
    // cannot (heap garbage): game::load's failure becomes undefined behaviour (GF-IO-27).
    void FailedIntoGarbage(const std::string& why) {
        if (Ok() || !load || undefined) return;
        undefined = true;
        error_ = why + " (" + error_ + ")";
    }
    // GF-IO-28: the lists' zone (NewfullMap::load's lists, then game::load's pools up to the creature banks). The list
    // being read and how many of its elements were read whole; after a failure both stay the failing list's (Begin
    // and Element do nothing then). A list's elements past `zoneWhole` are the resize's temporaries (most of them
    // stack bytes) or a partial record.
    enum class ZoneList {
        kNone, kBlackBoxes, kTreasures, kMonsterMessages, kSeerHuts, kQuestGuards, kTimedEvents, kTownEvents,
        kSigns, kMines, kDwellings, kGarrisons, kBoats, kTowns, kUniversities, kCreatureBanks
    };
    ZoneList zoneList = ZoneList::kNone;
    size_t zoneWhole = 0;
    // A point pool (loadVector of type_point) grown past its previous size and not read whole: type_point() leaves
    // the new elements as the resize's stack temporary had them.
    bool zonePointsGarbage = false;
    void ZoneBegin(ZoneList l) {
        if (!Ok()) return;
        zoneList = l;
        zoneWhole = 0;
    }
    void ZoneElement() {
        if (Ok()) ++zoneWhole;
    }
    // A field read by game::load: the original checks the read (`if (count < size) return -1`) before it stores the
    // value, so after a failed read the field keeps what the game held (GF-IO-27: a failed load's partial state). The
    // parser stores always (its failure discards the state).
    template <class D, class V>
    void Set(D& dst, V value) {
        if (Ok() || !load) dst = static_cast<D>(value);
    }
    // A bool the loader normalizes (`!= 0`); the parser keeps the byte.
    uint8_t Bool(uint8_t b) const { return load ? uint8_t(b != 0) : b; }
    // The network's memory file (t_memory_file::read GOG 0x512b30, the lobby's serialized headers): a short read
    // copies the bytes left into its destination and the loader stops there (its `if (count < size) return -1`):
    // Get throws Stopped after the partial copy (an unchecked read: Undefined first), as does Stop.
    bool partial = false;
    bool garbageKept = true;  // with partial: the destination is kept (an unchecked short read is undefined)
    struct Stopped {};
    void Stop() {
        if (partial) throw Stopped{};
    }
    void Get(void* out, size_t n) {
        Ask(n);
        if (partial && Ok() && n > n_ - pos_) {
            const size_t k = n_ - pos_;
            if (k) std::memcpy(out, p_ + pos_, k);
            pos_ += k;
            if (unchecked > 0) Undefined("a short read the original does not check");
            Fail("the data ends");
            throw Stopped{};
        }
        if (!Ok() || n > n_ - pos_) {
            // After a stream error gzread returns −1, which most of the original's checks let through (an unsigned
            // compare) with the destination left as it was: stack garbage.
            if (Ok() && streamError) Undefined("a read past a stream error");
            if (Ok() && unchecked > 0) Undefined("a short read the original does not check");
            // gzread copies the bytes the data still holds; the rest of the destination stays (GF-IO-27: a failed
            // load's partial state).
            if (Ok() && n_ > pos_) {
                std::memcpy(out, p_ + pos_, n_ - pos_);
                pos_ = n_;
            }
            Fail("the data ends");
            return;
        }
        std::memcpy(out, p_ + pos_, n);
        pos_ += n;
    }
    // A read whose count the original ignores: the bytes the data still holds are copied (before a stream error
    // too: that read gives -1), the rest of `out` stays as it was. Returns the bytes copied.
    size_t Partial(void* out, size_t n) {
        if (!Ok()) return 0;
        Ask(n);
        const size_t k = n < n_ - pos_ ? n : n_ - pos_;
        std::memcpy(out, p_ + pos_, k);
        pos_ += k;
        return k;
    }
    // A read the original checks with `!= n` (signed): a stream error's -1 fails it like a short read, a plain
    // failure (Get's unsigned-check rule marks that Undefined).
    void GetExact(void* out, size_t n) {
        Ask(n);
        if (!Ok() || n > n_ - pos_) {
            if (Ok() && n_ > pos_) {  // the bytes left, the rest of the destination kept (as Get)
                std::memcpy(out, p_ + pos_, n_ - pos_);
                pos_ = n_;
            }
            Fail("the data ends");
            return;
        }
        std::memcpy(out, p_ + pos_, n);
        pos_ += n;
    }
    uint8_t U8() {
        uint8_t v = 0;
        Get(&v, 1);
        return v;
    }
    uint16_t U16() {
        uint8_t b[2] = {};
        Get(b, 2);
        return ::h3::io::GetLe<uint16_t>(b);
    }
    uint32_t U32() {
        uint8_t b[4] = {};
        Get(b, 4);
        return ::h3::io::GetLe<uint32_t>(b);
    }
    // An integral array read as one block (n · sizeof(T) bytes) and decoded field by field; a short read keeps the
    // bytes past the data, as Get does.
    template <class T>
    void Ints(T* a, size_t n) {
        std::vector<uint8_t> b = rec::EncodeInts(a, n);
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
        rec::EncodeArtifacts(a, n, b.data());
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
        // game::loadString GOG 0x4bb990: a failed read returns -1 with the string as it was; a word of 0 or below
        // erases it; the bytes go in only once read whole (GF-IO-27).
        if (load && !Ok()) return -1;
        std::string text = n > 0 ? Chars(size_t(n)) : std::string();
        if (load && !Ok()) return -1;
        out = std::move(text);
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
        Str16Checked(s);
        return s;
    }
    void Str16Checked(std::string& out) {
        if (Str16(out) < 0) {
            Fail("a negative string length");
            Stop();
        }
    }
    // A dword length, then the bytes (the std::string writes of town::save, hero::save, the quests, ...).
    // readLengthPrefixedString: resize to the length, then the bytes (embedded NULs kept). A length
    // past the data: the load ends at a later checked read, unless the allocation itself fails (undefined here).
    std::string Str32() {
        // Inlined here: readLengthPrefixedString GOG 0x485d90 (the dword length, then the bytes)
        const uint32_t n = U32();
        Ask(n);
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
    // GF-IO-22: the original has no fault site for counts 0x100001..0x1000000. vector::insert (GOG 0x507e20) allocates
    // n * sizeof (0x34 timed event, 0x50 town event, 0x44 template) with no overflow or NULL check, so only the
    // allocation can fail (host-dependent in its 2 GiB process: 52 MiB at 0x100001, up to 1.25 GiB at 0x1000000);
    // when it succeeds the records are read and nothing later differs (unsigned loops, an int count on save). The
    // port fails these counts as a read limit of its own (not an emulation): a save that really holds over 0x100000
    // such records (52 MiB or more) is not taken; for one that ends before them the original reads up to the end.
    // FULL-GAPS-15: imageElementSize is the size of the image's element the resize allocates, minRecord the fewest
    // bytes an element's load reads. A count whose elements take more than the 64 MB block the image's heap always
    // gave (map::HostAllocates, as the map reader's counts) is host-dependent where the load fails anyway - past the
    // port's limit, or more elements than the data can hold: the image either fails later or runs out of its 32-bit
    // heap and terminates (the full fuzz's rumour count) - so it is undefined for game::load. A count the data holds
    // is read as the original does (Diff_LoadGame_ManyTemplates: 0x100001 templates, 70 MB in the image).
    bool Count(int64_t n, int64_t limit = 0x100000, uint64_t imageElementSize = 0, int64_t minRecord = 1) {
        if (n > 0) Ask(uint64_t(n) * uint64_t(minRecord));
        if (n < 0) {
            if (load) Undefined("a negative count");
            Fail("a negative count");
        } else if (load && imageElementSize && !map::HostAllocates(uint64_t(n), imageElementSize) &&
                   (n > limit || n * minRecord > int64_t(Remaining()))) {
            Undefined("a count of " + std::to_string(n) + " past the host's heap block");
        } else if (n > limit) {
            if (load && n > kHugeCount) Undefined("a count of " + std::to_string(n));
            Fail("a count of " + std::to_string(n));
        }
        return Ok();
    }
    static constexpr int64_t kHugeCount = 0x1000000;

private:
    void Ask(uint64_t n) {
        if (n > n_ - pos_) pastEnd_ = true;
    }
    const uint8_t* p_;
    size_t n_;
    size_t pos_ = 0;
    std::string error_;
    bool pastEnd_ = false;
};

void Put32(uint8_t* p, uint32_t v) { ::h3::io::PutLe(p, v); }
void Put16(uint8_t* p, uint16_t v) { ::h3::io::PutLe(p, v); }

// armyGroup::load GOG 0x44aa40: seven types, then seven counts.
void ReadArmy(Reader& r, int32_t (&types)[game::kArmySlotCount], int32_t (&counts)[game::kArmySlotCount]) {
    r.Ints(types);
    r.Ints(counts);
}
void ReadArmy(Reader& r, map::Army& a) { ReadArmy(r, a.types, a.counts); }

// A creature or hero id saved as a byte (generator::load's creatures, loadHeroId): 0xFF is −1, any other value
// unsigned.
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
// Each read goes straight into the object's field (`infile->read(&m_x, 2)`): `o` holds the fields before the load, a
// short read copies the bytes left into its field and keeps the field's other bytes and the later fields (GF-IO-28).
ObscuringRecord LoadObscuring(Reader& r, ObscuringRecord o = {}) {
    r.Ints(&o.x, 1);
    r.Ints(&o.y, 1);
    r.Ints(&o.z, 1);
    r.Ints(&o.valid, 1);
    r.Ints(&o.position, 1);
    r.Ints(&o.type, 1);
    r.Ints(&o.entrance, 1);
    r.Ints(&o.extra, 1);
    return o;
}

// hero::load (GOG 0x4d7a20) with type_obscuring_object::load. Below version 25 the sex and the biography are
// not in the save (they keep their values); up to version 30 there are 18 equipped slots (the 19th becomes the
// default artifact −1, −1); below version 32 the blocked slots are not in the save.
void ReadHero(Reader& r, game::HeroState& h, bool heroPool = false) {
    // Inlined here: armyGroup::load GOG 0x44aa40 (the army).
    ObscuringRecord kept;
    kept.x = uint16_t(h.x);
    kept.y = uint16_t(h.y);
    kept.z = uint16_t(h.z);
    kept.valid = uint8_t(h.isVisible);
    kept.position = h.mixedPosition;
    kept.type = h.objectTypeUnder;
    kept.entrance = uint8_t(h.objectBelowFlag);
    kept.extra = h.objectBelowSetup;
    const ObscuringRecord o = LoadObscuring(r, kept);  // what the hero stands on
    h.x = int16_t(o.x);
    h.y = int16_t(o.y);
    h.z = int16_t(o.z);
    h.isVisible = o.valid;
    h.mixedPosition = o.position;
    h.objectTypeUnder = o.type;
    h.objectBelowFlag = o.entrance;
    h.objectBelowSetup = o.extra;
    // hero::load checks only type_obscuring_object::load (it returns -1 then); every later read is readValue<T> into
    // an uninitialized local, unchecked: a short read leaves stack bytes in the hero (GF-IO-28). heroPool: the game's
    // heroes (loadHeroPool), which game::load keeps after a failure; the header's crossover heroes are a stack
    // header's, dropped when SavedGameHeader::load fails.
    if (r.load && heroPool && !r.Ok()) return;
    std::optional<Reader::Unchecked> unchecked;
    if (r.load && heroPool) unchecked.emplace(r);
    if (r.version >= 25) {
        r.Set(h.isFemale, r.load ? int32_t(r.I8()) : int32_t(r.U8()));
        r.Set(h.customBio, r.Bool(r.U8()));
        h.biography = r.Str32();
    }
    r.Set(h.owner, r.I8());
    r.Set(h.patrolRadius, r.I8());
    r.Set(h.moraleBonus, r.I8());
    r.Set(h.luckBonus, r.I8());
    r.Set(h.backpackCount, r.U8());
    r.Set(h.disguisePower, r.I8());
    r.Set(h.flyPower, r.I8());
    r.Set(h.waterwalkPower, r.I8());
    r.Set(h.dimDoorCastCount, r.I8());
    r.Set(h.visionPower, r.I8());
    r.Set(h.id, r.U8());  // hero::load: unsigned
    r.Set(h.heroClass, r.I8());
    r.Set(h.picture, r.U8());
    r.Set(h.patrolX, r.U8());
    r.Set(h.patrolY, r.U8());
    r.Set(h.unk47, r.U8());
    r.Set(h.unk48, r.U8());
    r.Set(h.levelSeed, r.U8());
    r.Set(h.unk90, r.U8());
    r.Set(h.destX, r.I32());
    r.Set(h.destY, r.I32());
    r.Set(h.destZ, r.I16());
    r.Set(h.unk3f, r.I16());
    r.Set(h.maxMovement, r.I32());
    r.Set(h.movement, r.I32());
    r.Set(h.experience, r.I32());
    r.Set(h.secSkillCount, r.I32());
    r.Set(h.spellPoints, r.I16());
    r.Set(h.level, r.I16());
    r.Set(h.unk41, r.I16());
    for (uint32_t& v : h.visitedObjects) v = r.U32();
    for (uint32_t& v : h.unk7f) v = r.U32();
    r.Set(h.flags, r.U32());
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
    r.Set(h.isSleeping, r.Bool(r.U8()));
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
    r.Set(t.number, r.U8());
    r.Set(t.owner, r.I8());
    r.Set(t.builtThisTurn, r.U8());
    r.Set(t.unk03, r.U8());
    r.Set(t.type, r.U8());
    r.Set(t.x, r.U8());
    r.Set(t.y, r.U8());
    r.Set(t.z, r.U8());
    r.Set(t.boatX, r.U8());
    r.Set(t.boatY, r.U8());
    ReadArmy(r, t.garrisonTypes, t.garrisonCounts);
    r.Set(t.garrisonHero, HeroId(r));
    r.Set(t.visitingHero, HeroId(r));
    r.Set(t.mageLevel, r.I8());
    r.Set(t.unk32, r.U8());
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
    r.Set(t.portalCreature, r.I32());
    r.Set(t.portalCount, r.I16());
}

// playerData::load (GOG 0x4ba260): the combination bits (bitset<12>) are in the save from version 37.
void ReadPlayer(Reader& r, PlayerRecord& p) {
    uint8_t* q = p.raw.data();
    // A dword of the record, stored as Set does (GF-IO-28: after a failed read the record keeps the game's bytes).
    const auto put32 = [&](uint32_t off, uint32_t v) {
        if (r.Ok() || !r.load) Put32(q + off, v);
    };
    r.Set(q[0x00], r.U8());
    r.Set(q[0x01], r.U8());
    {
        // The hero ids (+0x04, the 8 heroes, the 2 tavern heroes) are dwords; loadHeroId's readValue is unchecked
        // (a short read leaves a stack byte).
        Reader::Unchecked unchecked(r);
        put32(0x04, uint32_t(HeroId(r)));
        for (int i = 0; i < map::kHeroListSize; ++i) put32(0x08 + 4 * i, uint32_t(HeroId(r)));
        put32(0x28, uint32_t(HeroId(r)));
        put32(0x2c, uint32_t(HeroId(r)));
    }
    r.Set(q[0x30], r.U8());
    put32(0x34, r.U32());
    r.Set(q[0x38], r.U8());
    r.Get(q + 0x39, 4);
    r.Set(q[0x3d], r.U8());
    r.Set(q[0x3e], r.U8());
    r.Set(q[0x3f], r.U8());
    for (int i = 0; i < 0x48; ++i) r.Set(q[0x40 + i], r.U8());
    for (int i = 0; i < game::kResourceCount; ++i) put32(0x9c + 4 * i, r.U32());
    for (uint32_t off : {0xb8u, 0xbcu, 0xc0u, 0xc4u}) put32(off, r.U32());
    r.Set(q[0x88], r.Bool(r.U8()));
    if (r.version >= 37) {
        Reader::Unchecked unchecked(r);  // readPackedBits<12>: an unchecked read into a stack buffer
        const uint16_t bits = r.U16();
        r.Strict((bits & 0xf000) != 0, "a player's bitset<12> with higher bits");
        put32(0xe8, r.load ? bits & 0xfffu : bits);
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
    r.Str16Checked(h.name);
    r.Str16Checked(h.description);
    h.SetU8(0x05, r.U8());
    // readValue<char>: not checked (the memory file's row keeps the garbage; a save's load fails at the next read).
    r.unchecked += r.partial && r.garbageKept;
    h.SetU8(0x0b, r.version >= 27 ? r.U8() : 0);
    r.unchecked -= r.partial && r.garbageKept;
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
        r.unchecked += r.partial && r.garbageKept;  // readValue / readLittleEndianValue: not checked (as the hero level above)
        h.SetU16(s + 0x08, r.version < 28 ? r.U8() : r.U16());
        r.unchecked -= r.partial && r.garbageKept;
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
        // loadHeroId GOG 0x4ba210 reads with readValue (not checked): in the memory file's load a cut there leaves the
        // id as the stack had it.
        r.unchecked += r.partial && r.garbageKept;
        h.SetI32(s + 0x1c, HeroId(r));
        r.unchecked -= r.partial && r.garbageKept;
        if (h.I32(s + 0x1c) != -1) {
            r.unchecked += r.partial && r.garbageKept;
            const int32_t portrait = HeroId(r);
            r.unchecked -= r.partial && r.garbageKept;
            if (r.load) {
                // GF-NET-14: the portrait is stored before the name's game::loadString GOG 0x4bb990, whose result is
                // not checked: a name cut short in the memory file leaves the string empty (strcpy of ""), and the
                // load fails at the next read.
                h.SetI32(s + 0x20, portrait);
                h.SetU8(s + 0x24, 0);
            }
            const std::string name = r.Str16();
            if (r.load) {
                // strcpy into the 0x10 bytes before the slot's hero vector (+0x34).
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
    // GF-NET-14: the custom heroes' reads are readValue / readLengthPrefixedString / readPackedBits, none checked
    // (NewSMapHeader::load GOG 0x4c5630): in the memory file's load a cut inside the list leaves the count, a key or a
    // portrait as the stack had it and the loop goes on inserting entries made of it - undefined, as the hero level
    // cap above.
    // Only the memory file's load: a save's load is unchanged.
    const int heroesUnchecked = r.partial && r.garbageKept ? 1 : 0;
    r.unchecked += heroesUnchecked;
    struct Restore {
        Reader& r;
        int n;
        ~Restore() { r.unchecked -= n; }  // also when Get throws Stopped
    } restore{r, heroesUnchecked};
    const uint8_t heroes = r.U8();
    for (int i = 0; i < heroes && r.Ok(); ++i) {
        const uint8_t key = r.U8();
        // Inlined here: type_map_hero_info::type_map_hero_info GOG 0x4c4cc0 (CustomHero's initializers)
        map::CustomHero c;
        const uint8_t portrait = r.U8();
        c.portrait = r.load ? (portrait == 0xff ? -1 : portrait) : int8_t(portrait);
        c.name = r.Str32();
        r.Set(c.players, r.version >= 31 ? r.U8() : 0xff);
        // map::insert keeps the first of a repeated key.
        if (!h.customHeroes.emplace(int32_t(key), c).second) r.Strict(true, "a repeated custom hero");
    }
}

// SGameSetupOptions::load (GOG 0x4be260): the colors are read twice into the same 8 bytes (the second copy
// stays); below version 28 the map path becomes "maps".
void ReadSetupOptions(Reader& r, std::array<uint8_t, 0x1cc>& o) {
    uint8_t* q = o.data();
    // SGameSetupOptions::load GOG 0x4be260 checks only the last read; in the memory file's load (partial) a short read
    // before it reaches a readValue's local the stack had: Undefined.
    const int u = r.partial ? 1 : 0;
    r.unchecked += u;
    r.Get(q, 8);
    uint8_t again[8];
    r.Get(again, 8);
    r.Strict(std::memcmp(q, again, 8) != 0, "different copies of the setup options' first 8 bytes");
    if (r.load) std::memcpy(q, again, 8);
    // The handicaps (+8..+0x10) are not in the save: game::load's local SavedGameHeader zeroes them
    // (SGameSetupOptions::SGameSetupOptions GOG 0x45ac20) and applySavedGameHeader copies the whole record (L2B-D01).
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (m_handicap[8] = 0; the rest is read).
    constexpr size_t kHandicaps = 8, kHandicapCount = game::kPlayerCount;  // SGameSetupOptions::m_handicap[8]
    if (r.load) std::memset(q + kHandicaps, 0, kHandicapCount);
    r.Get(q + 0x10, 0x20);
    r.Get(q + 0x30, 8);
    r.Set(q[0x38], r.U8());
    r.Get(q + 0x39, 0xfb);
    r.Get(q + 0x134, 0x64);
    if (r.version < 28) std::memcpy(q + 0x134, "maps", 5);
    r.Get(q + 0x198, 8);
    r.Set(q[0x1a0], r.U8());
    r.Set(q[0x1a1], r.Bool(r.U8()));
    r.Set(q[0x1a2], r.U8());
    r.Set(q[0x1a3], r.U8());
    for (size_t i = 0; i < game::kPlayerCount; ++i) Put32(q + 0x1a4 + 4 * i, uint32_t(HeroId(r)));
    r.unchecked -= u;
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
    r.Set(c.cheater, r.Bool(r.U8()));
    r.Set(c.avgScoreAbove350, r.version >= 26 ? r.Bool(r.U8()) : 0);
    r.Set(c.mapIndex, r.U8());
    r.Set(c.bigCampaignIndex, r.load ? int32_t(r.U8()) : int32_t(r.I8()));
    if (r.version < 36 && c.bigCampaignIndex == 13) c.bigCampaignIndex = 20;
    r.Set(c.i08, r.I8());
    r.Set(c.crossoverArrayIndex, r.U8());
    r.Set(c.i10, r.I8());
    c.text = r.Str32();
    if (r.version >= 36) {
        r.Get(c.b24.data(), 0x15);
    } else {
        r.Get(c.b24.data(), 14);
        std::fill(c.b24.begin() + 14, c.b24.end(), uint8_t(0));
    }
    c.scenarios.resize(r.U8());
    for (CampaignScenario& e : c.scenarios) {
        r.Set(e.b00, r.Bool(r.U8()));
        r.Set(e.i04, r.I32());
        r.Set(e.i08, r.I32());
        r.Set(e.b10, r.U8());
        r.Set(e.b0c, r.U8());
    }
    c.crossover.resize(r.U8());
    for (CrossoverGroup& g : c.crossover) {
        // Inlined here: hero::hero GOG 0x4d85f0 (the resize: HeroState's initializers, overwritten by the read)
        g.heroes.resize(r.U8());
        for (game::HeroState& h : g.heroes) ReadHero(r, h);
        g.artifacts.resize(r.U16());
        for (game::HeroArtifact& a : g.artifacts) {
            r.Set(a.id, r.I16());
            r.Set(a.extra, r.I16());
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
bool ConvertLegacyHero(Reader& r, const uint8_t* o, const uint8_t* recordEnd, game::HeroState& h,
                       const game::HeroWorld& w) {
    const game::HeroTables& t = *r.ctx->tables;
    game::HeroTables standAlone = t;  // the stack hero is in no record vector: its scroll writes stay in its record
    standAlone.records = nullptr;
    h.id = LegacyI32(o + 0x1a);
    h.owner = int8_t(o[0x1e]);
    // strcpy(hero.name, old + 0x1f) with no limit (DI-Q8-5 (4)): the source runs on through the record to its first
    // NUL, a name past 12 characters into the hero's next bytes (+0x30 the class, ...: HeroToBytes' layout; the fields
    // set below overwrite part of them). Refused: no NUL before the record ends (the stack after it), or a name that
    // reaches the biography's std::string (+0x3da: heap pointers).
    const void* end = std::memchr(o + 0x1f, 0, size_t(recordEnd - (o + 0x1f)));
    if (!end) {
        r.Undefined("a legacy crossover hero's name without a NUL in the record");
        return false;
    }
    const size_t copied = size_t(static_cast<const uint8_t*>(end) - (o + 0x1f)) + 1;
    if (copied <= sizeof h.name) {
        std::memcpy(h.name, o + 0x1f, copied);
    } else {
        if (game::kHeroNameOffset + copied > game::kHeroBiographyOffset) {
            r.Undefined("a legacy crossover hero's name over its biography");
            return false;
        }
        std::vector<uint8_t> bytes(game::kHeroStateSize);
        game::HeroToBytes(h, bytes.data());
        std::memcpy(bytes.data() + game::kHeroNameOffset, o + 0x1f, copied);
        game::HeroFromBytes(bytes.data(), h);
    }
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
        if (a.id < 0 || a.id >= game::kArtifactCount) {
            r.Undefined("a legacy crossover hero's artifact past the tables");
            return false;
        }
        // SP-24: a scroll's spell past 0..69 is equipped; updateSpellList writes m_availableSpells[spell] of the stack
        // hero unchecked: a byte of its own record is modelled, outside it (the stack frame) or its biography refused.
        if (a.id == content::Raw(content::ArtifactId::SpellScroll) && !game::ScrollSpellModelled(h, standAlone, a.extra)) {
            r.Undefined("a legacy crossover hero's scroll spell outside its record");
            return false;
        }
        game::EquipArtifact(h, a, slot, standAlone, w);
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

}  // namespace

bool LoadLegacyScenarioWords(const res::ExeImage& exe, uint32_t tableVa, LegacyScenarioWords& out) {
    out.lowBytes.assign(size_t(LegacyScenarioWords::kEnd - LegacyScenarioWords::kFirst), -1);
    if (!exe.AtConstant(tableVa, 28 * 4)) return false;
    for (int32_t i = LegacyScenarioWords::kFirst; i < LegacyScenarioWords::kEnd; ++i) {
        const int64_t va = int64_t(tableVa) + 4 * int64_t(i);
        if (va < 0 || va > 0xfffffffcLL) continue;
        if (const uint8_t* p = exe.AtConstant(uint32_t(va), 4)) out.lowBytes[size_t(i - LegacyScenarioWords::kFirst)] = p[0];
    }
    return true;
}

namespace {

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
        if (at < -0x6e || 0x36e + 2 * at + 2 > int64_t(kLegacyCampaignSize))
            return r.Undefined("a legacy campaign scenario outside its tables");
        // The index word unchecked (DI-Q8-5 (3)): past the 28 the exe's constant words around the table.
        int32_t index;
        if (table >= 0 && table < 28) {
            index = kLegacyScenarioIndices[table];
        } else {
            const LegacyScenarioWords* words = r.ctx ? r.ctx->legacyScenarioWords : nullptr;
            const int64_t k = table - LegacyScenarioWords::kFirst;
            if (!words || k < 0 || k >= int64_t(words->lowBytes.size()) || words->lowBytes[size_t(k)] < 0)
                return r.Undefined("a legacy campaign scenario index past the exe's constant words");
            index = words->lowBytes[size_t(k)];
        }
        CampaignScenario& e = c.scenarios[size_t(i)];
        e.i04 = LegacyI16(b + 0x16e + 2 * at);
        e.b0c = uint8_t(index);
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
            if (!ConvertLegacyHero(r, b + 0x207f + kLegacyHeroSize * size_t(pool * 8 + k), b + kLegacyCampaignSize,
                                   c.crossover[size_t(pool)].heroes[size_t(k)], w))
                return;
    }
}

// The tail of SavedGameHeader::load after SGameSetupOptions::load (GOG 0x4bc993..0x4bca9d): no read is checked and
// load returns 0, so a save that ends here (or in a stream error) is taken, with what the reads did not reach left as
// the original's slots had it (GF-IO-14):
// - The campaign word goes into the high word of [EBP+8] (load's argument slot, which holds the version below 40,
//   else the map kind's dword): a short read keeps that dword's high bytes. SCampaign::load (void) reads into its
//   locals unchecked: a short read there is the stack's bytes (undefined).
// - The name goes into a stack buffer that strlen then scans: no NUL among the bytes read is undefined.
// - 0x4bc9f2 puts this+0x560 (the name string's address, host-dependent) in the whole of [EBP+8]; the difficulty
//   word goes into [EBP+0xa] (MOVSX), the dead count into [EBP+0xb] (MOVSX: the difficulty's top byte when short),
//   the current player into [EBP+8]. The address's bytes a short read keeps are not modelled (0): the list does not
//   use these values (game::load fails before applying them; only a network row sends them).
// - The dead flags (this+0x578) and the human flags (this+0x580) keep the header's previous bytes.
// For the load window's list (c.headerOnly) a header without previous flags is undefined.
// game::load reads into a fresh header and fails at its next read: the values then go with the failed load (not
// modelled), so there only the campaign and name rules apply.
void ReadHeaderTailLoaded(Reader& r, SaveGameState& s, uint32_t slot, int32_t previousMapKind) {
    LoadReadContext* c = r.ctx;
    const bool list = c && c->headerOnly;
    // The stack slot [EBP+8]: its word at +2 ([EBP+0xa]) and its top byte ([EBP+0xb]).
    constexpr size_t kSlotWord = 2, kSlotTopByte = 3;
    uint8_t b[sizeof(uint32_t)];
    ::h3::io::PutLe<uint32_t>(b, slot);
    r.Partial(b + kSlotWord, sizeof(uint16_t));
    s.campaign = uint8_t(::h3::io::GetLe<uint16_t>(b + kSlotWord) != 0);
    s.campaignInfo = CampaignInfo{};  // the stack header's SCampaign() is assigned even when not read
    if (s.campaign) {
        Reader::Unchecked unchecked(r);
        if (r.version >= kSaveVersionCampaign) ReadCampaign(r, s.campaignInfo);
        else ReadLegacyCampaign(r, s.campaignInfo, previousMapKind);
        if (!r.Ok()) return;
    }
    s.nameBuffer.fill(0);  // past a short read: the stack's bytes (the NUL rule below keeps them out of the name)
    const size_t got = r.Partial(s.nameBuffer.data(), s.nameBuffer.size());
    size_t n = 0;
    while (n < got && s.nameBuffer[n]) ++n;
    if (n == got)
        return r.Undefined(got == s.nameBuffer.size() ? "a save name without a NUL" : "a save name cut before its NUL");
    s.saveName.assign(reinterpret_cast<const char*>(s.nameBuffer.data()), n);
    // GF-IO-27: game::load's header is a stack SavedGameHeader whose constructor sets only the magic and the version:
    // the difficulty, the dead count and flags, the human flags and the current player a cut tail leaves are the
    // stack's (and applySavedGameHeader copies them into the game). The load window's list keeps the previous row's.
    const auto tailRead = [&](void* out, size_t size) {
        const size_t got = r.Partial(out, size);
        if (got < size && !list && r.load) r.Undefined("a saved game header's tail cut short (game::load's stack header)");
        return got;
    };
    ::h3::io::PutLe<uint32_t>(b, 0);  // [EBP+8] = this+0x560 (0x4bc9f2)
    tailRead(b + kSlotWord, sizeof(uint16_t));
    s.f1f454 = int16_t(::h3::io::GetLe<uint16_t>(b + kSlotWord));
    tailRead(b + kSlotTopByte, 1);
    s.f1f635 = int8_t(b[kSlotTopByte]);
    std::array<uint8_t, game::kPlayerCount> dead{};
    if (list && c->previousDead) dead = *c->previousDead;
    if (tailRead(dead.data(), dead.size()) < dead.size() && list && !c->previousDead)
        return r.Undefined("dead flags cut short in a header without previous ones");
    s.isDead = dead;
    constexpr size_t kFlag = sizeof(uint32_t);
    uint8_t human[kFlag * game::kPlayerCount] = {};
    if (list && c->previousHuman)
        for (size_t p = 0; p < game::kPlayerCount; ++p)
            ::h3::io::PutLe<uint32_t>(human + kFlag * p, (*c->previousHuman)[p]);
    if (tailRead(human, sizeof human) < sizeof human && list && !c->previousHuman)
        return r.Undefined("human flags cut short in a header without previous ones");
    for (size_t p = 0; p < game::kPlayerCount; ++p) {
        const uint32_t flag = ::h3::io::GetLe<uint32_t>(human + kFlag * p);
        if (c) c->humanFlags[p] = flag;
        s.players[p].raw[map::kRecordIsHuman] = uint8_t(flag);
    }
    tailRead(b, sizeof b);
    s.currentPlayer = int32_t(::h3::io::GetLe<uint32_t>(b));
}

// SavedGameHeader::load (GOG 0x4bc750): the versions 16..18 and 25..42; the map kind (game version) is in the save from
// version 40, before that it follows the version (up to 18: RoE, up to 30: AB, then SoD). An AB game is refused while
// the resource mode is 2 (forced low Bink).
void ReadHeader(Reader& r, SaveGameState& s) {
    const int32_t previousMapKind = s.mapKind;
    // Inlined here: TGzFile::TGzFile GOG 0x4d6c50 (the no-file arm's games\<name>) is the caller's:
    // LobbyWindow::GetHeader's host ReadGz passes the bytes.
    uint8_t magic[8];
    r.Get(magic, 8);
    r.Strict(std::memcmp(magic, "H3SV", 4) != 0 || (magic[4] != 'G' && magic[4] != 'C') || magic[5] || magic[6] ||
                 magic[7],
             "not a saved game");
    // In the memory file's load (partial) a short read past the magic is not checked until the map header's first
    // read (readValue<int> leaves its local as the stack had it): Undefined.
    const int u = r.partial ? 1 : 0;
    r.unchecked += u;
    int32_t version = r.I32();
    r.unchecked -= u;
    if (!r.Ok()) return;
    // wzx_HW (0x4bc538, LoHook 0x4bc55a -> 0x10020850): its version 0x2d with a dword 1 or 2 behind it is the game's
    // 0x2a. (wzx_HW refuses every other version but 0x2a; the older ones stay readable here.)
    constexpr int32_t kHwVersion = 0x2d, kHwLastKind = 2;
    if (version == kHwVersion && mod::HdMapRules()) {
        const int32_t kind = r.I32();
        if (!r.Ok()) return;
        if (kind >= 1 && kind <= kHwLastKind) {
            version = kSaveVersionCurrent;
            mod::NoteChange("wzx_HW: a saved game of version 0x2d");
        }
    }
    r.version = version;
    if (r.ctx) r.ctx->version = version;
    r.Strict(version != kSaveVersionCurrent, "a header version other than 0x2a");
    if (version > kSaveVersionCurrent) return r.Fail("a version above 42");
    if (version >= kSaveVersionMapKind) {
        r.unchecked += u;
        r.Set(s.mapKind, r.I32());
        r.unchecked -= u;
    } else {
        if (version < 25 && (version < 16 || version > 18)) return r.Fail("a version the game does not take");
        s.mapKind = version <= 18 ? kSaveMapKindRoe : version <= 30 ? kSaveMapKindAb : kSaveMapKindSod;
    }
    if (r.load && s.mapKind == kSaveMapKindAb && r.ctx && r.ctx->forcedBinkLow) return r.Fail("an AB game in the forced Bink mode");
    r.Get(s.headerStack.data(), 0x20);
    ReadMapHeader(r, s.mapInfo);
    ReadSetupOptions(r, s.setupOptions);
    if (r.load) {
        if (!r.Ok()) return;
        return ReadHeaderTailLoaded(r, s, version >= kSaveVersionMapKind ? uint32_t(s.mapKind) : uint32_t(version),
                                    previousMapKind);
    }
    r.unchecked += u;  // SavedGameHeader::load GOG 0x4bc750 checks nothing after the setup's load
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
    r.Set(s.f1f454, r.I16());
    r.Set(s.f1f635, r.I8());
    r.Get(s.isDead.data(), game::kPlayerCount);
    for (size_t p = 0; p < game::kPlayerCount; ++p) {
        const uint32_t human = r.U32();
        r.Strict(human > 1, "a human flag other than 0 or 1");
        if (r.ctx) r.ctx->humanFlags[p] = human;
        s.players[p].raw[0xe2] = uint8_t(human);
    }
    r.Set(s.currentPlayer, r.I32());
    r.unchecked -= u;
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
        r.Set(c.terrain, r.U8());
        r.Set(c.terrainSprite, r.U8());
        r.Set(c.river, r.U8());
        r.Set(c.riverSprite, r.U8());
        r.Set(c.road, r.U8());
        r.Set(c.roadSprite, r.U8());
        r.Set(c.flags, r.U16());
        r.Set(c.objectType, r.U16());
        r.Set(c.objectSubtype, r.I16());
        r.Set(c.drawnObject, r.U16());
        r.Set(c.setup, r.U32());
        // GF-IO13-B3: NewfullMap::loadMapLayer (mapcell.cpp:1170-1180) resizes the cell's draw vector to the count
        // and reads count * 4 bytes - no limit of its own, so the count takes kHugeCount as the other lists do
        // (GF-IO-22: only the allocation can fail). A count above the old 0x100000 that the rest of the data cannot
        // hold ends at a checked read after the cells in the original (the load fails): ours fails it before the
        // resize (up to 0x100000 the draws are read as far as the data goes, as before).
        constexpr int64_t kDrawRecord = 4;  // the object's word, the tile byte, the layer byte
        constexpr int64_t kSmallDrawCount = 0x100000;
        const int32_t n = r.I32();
        if (!r.Count(n, Reader::kHugeCount, kDrawRecord)) return;
        if (n > kSmallDrawCount && int64_t(n) * kDrawRecord > int64_t(r.Remaining())) {
            r.Fail("draws past the end");
            return;
        }
        c.draws.resize(size_t(n));
        for (map::ObjectDraw& d : c.draws) {
            r.Set(d.object, r.U16());
            r.Set(d.tile, r.U8());
            r.Set(d.layer, r.U8());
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
    // The seer hut byte is stored as `byte != 0` (0x56cd2f: TEST DL,DL; SETNZ DL; MOV [EDI+4],DL): a hacked save's 2
    // or 0xff loads as 1 (ADV-F13).
    const uint8_t seerHut = r.U8();
    q.seerHut = r.load ? uint8_t(seerHut != 0) : seerHut;
    r.Set(q.textVariant, r.U8());
    r.Set(q.deadline, r.I32());
    q.proposal = r.Str32();
    q.progress = r.Str32();
    q.completion = r.Str32();
}

// type_experience_quest::load GOG 0x56d5f0: the level (an unsigned word).
void LoadExperienceQuest(Reader& r, map::Quest& q) {
    r.Set(q.value, r.U16());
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
    r.Set(t.f44, r.load ? uint32_t(int32_t(r.I16())) : r.U16());
    r.Set(t.f48, r.version < 30 || (r.version > 30 && r.version < 36) ? 0 : r.U8());
    LoadQuestBase(r, q);
}

// type_monster_quest::load GOG 0x56ed90: the position (dword, +0x44), the monster (word, +0x48), the killer (byte,
// +0x4c).
void LoadMonsterQuest(Reader& r, map::Quest& q, QuestTail& t) {
    r.Set(t.f44, r.U32());
    r.Set(t.f48, r.U16());
    r.Set(t.f4c, r.U8());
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
    r.Set(q.value, r.load ? uint32_t(int32_t(r.I16())) : r.U16());
    LoadQuestBase(r, q);
}

// type_belong_to_player_quest::load GOG 0x572820: the player (a byte).
void LoadBelongToPlayerQuest(Reader& r, map::Quest& q) {
    r.Set(q.value, r.U8());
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
    r.Set(h.rewardType, r.I32());
    r.Set(h.reward, r.I32());
    r.Set(h.reward2, r.I32());
    const bool noQuest = r.U8() != 0;
    r.Set(byte12, r.U8());
    r.Set(h.visited, r.U8());
    r.U8();
    const uint8_t row = r.U8();
    r.Set(h.name, r.U8());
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
    r.Str16(t.defName);
    r.Set(t.width, r.U8());
    r.Set(t.height, r.U8());
    t.colors = Mask48(r);
    t.passability = Mask48(r);
    t.shadow = Mask48(r);
    t.entrances = Mask48(r);
    r.Set(t.type, r.U16());
    r.Set(t.subtype, r.I32());
    r.Set(t.flat, r.Bool(r.U8()));
}

// NewfullMap::loadObject GOG 0x5036d0: x, y, z (bytes) and the template index (word).
void LoadObject(Reader& r, map::MapObject& e) {
    r.Set(e.x, r.U8());
    r.Set(e.y, r.U8());
    r.Set(e.z, r.U8());
    r.Set(e.templateIndex, r.U16());
}

// NewfullMap::loadBlackBox GOG 0x500430 (a Pandora's box or an event): the treasure (loadTreasureData inlined: the
// message and the optional guards), experience, mana, morale, luck, the resources, the primary skills, then the
// secondary skills, artifacts and spells behind signed count bytes, and the creatures: a signed stack count, the army
// initialized, then each stack's type (a byte below version 25, else a word) and count. False: the reading stops.
bool LoadBlackBox(Reader& r, map::BlackBox& b, bool last) {
    r.Set(b.hasTreasure, r.Bool(r.U8()));
    if (b.hasTreasure) {
        r.Str16(b.treasure.message);
        r.Set(b.treasure.hasGuards, r.Bool(r.U8()));
        // Inlined here: armyGroup::load GOG 0x44aa40 (the guards).
        if (b.treasure.hasGuards) ReadArmy(r, b.treasure.guards);
    }
    r.Set(b.experience, r.I32());
    r.Set(b.mana, r.I32());
    r.Set(b.morale, r.I8());
    r.Set(b.luck, r.I8());
    for (int32_t& v : b.resources) v = r.I32();
    for (uint8_t& v : b.primary) v = r.U8();
    int8_t c = r.load ? r.I8() : int8_t(r.U8());
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.skills.resize(size_t(uint8_t(c)));
    for (auto& e : b.skills) {
        r.Set(e.first, r.I8());
        r.Set(e.second, r.I8());
    }
    r.Set(c, r.load ? r.I8() : int8_t(r.U8()));
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.artifacts.resize(size_t(uint8_t(c)));
    for (int32_t& a : b.artifacts) a = r.U8();
    r.Set(c, r.load ? r.I8() : int8_t(r.U8()));
    if (!r.Count(r.load ? c : uint8_t(c))) return false;
    b.spells.resize(size_t(uint8_t(c)));
    for (int32_t& v : b.spells) v = r.I8();
    // Inlined here: armyGroup::initialize GOG 0x44ab00, then the stacks; a negative count reads none, more than 7 write
    // past the army (m_armies at box +0xac, m_numTroops at +0xc8, the record 0xe4 bytes). DI-Q7-11: an 8th stack
    // writes its type over m_numTroops[0] (m_armies[7]) and its count over the next box's first dword (its message's
    // allocator pad, read by nothing): deterministic when a box follows. In the last box the count lands past the
    // vector's block, and a 9th stack overwrites the next box's string pointer: refused.
    const int8_t stacks = r.I8();
    const bool eighthStack = r.load && stacks == game::kArmySlotCount + 1 && !last;
    if (stacks > game::kArmySlotCount && !eighthStack) {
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
    const bool byteTypes = r.version < 25;  // a stack type is a byte before version 25, then a word
    for (int i = 0; i < stacks && i < game::kArmySlotCount; ++i) {
        r.Set(b.creatures.types[i], byteTypes ? r.I8() : r.I16());
        r.Set(b.creatures.counts[i], r.I16());
        r.Strict(b.creatures.types[i] == -1, "an empty stack among the first ones");
    }
    if (eighthStack) {
        r.Set(b.creatures.counts[0], byteTypes ? r.I8() : r.I16());  // m_armies[7]
        r.I16();                                                    // the next box's allocator pad
    }
    r.Strict(stacks < 0, "a negative stack count");
    return true;
}

// NewfullMap::loadBlackBoxList GOG 0x500200: a signed word count, the vector resized, each box loaded.
bool LoadBlackBoxList(Reader& r, map::MapObjects& o) {
    r.ZoneBegin(Reader::ZoneList::kBlackBoxes);
    const int16_t k = r.load ? r.I16() : int16_t(r.U16());
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.blackBoxes.resize(size_t(uint16_t(k)));
    for (size_t i = 0; i < o.blackBoxes.size(); ++i)
        if (!LoadBlackBox(r, o.blackBoxes[i], i + 1 == o.blackBoxes.size())) return false;
        else r.ZoneElement();
    return true;
}

// NewfullMap::loadTreasureList GOG 0x4fef60: a signed word count, then each treasure (loadTreasureData inlined: the
// message, the guards flag and the guards).
bool LoadTreasureList(Reader& r, map::MapObjects& o) {
    r.ZoneBegin(Reader::ZoneList::kTreasures);
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.treasures.resize(size_t(uint16_t(k)));
    for (map::Treasure& t : o.treasures) {
        r.Str16(t.message);
        r.Set(t.hasGuards, r.Bool(r.U8()));
        // Inlined here: armyGroup::load GOG 0x44aa40 (the guards).
        if (t.hasGuards) ReadArmy(r, t.guards);
        r.ZoneElement();
    }
    return true;
}

// NewfullMap::loadMonsterList GOG 0x501790: a signed word count, then each monster's message, resources and artifact
// byte (loadMonsterData inlined; game::load widens 0xff to -1).
bool LoadMonsterList(Reader& r, map::MapObjects& o) {
    r.ZoneBegin(Reader::ZoneList::kMonsterMessages);
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.monsterMessages.resize(size_t(uint16_t(k)));
    for (map::MonsterMessage& e : o.monsterMessages) {
        r.Str16(e.message);
        for (int32_t& v : e.resources) v = r.I32();
        const uint8_t a = r.U8();
        e.artifact = r.load ? (a == 0xff ? -1 : a) : int8_t(a);
        r.ZoneElement();
    }
    return true;
}

// NewfullMap::loadSeerList (inlined in NewfullMap::load): a signed word count, then each hut (TSeerHut::load GOG
// 0x574a90: the legacy record below version 28, else the quest, the reward, byte +0x12, the visits and the name).
bool LoadSeerList(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    r.ZoneBegin(Reader::ZoneList::kSeerHuts);
    const int16_t k = r.I16();
    if (!r.Count(r.load ? k : uint16_t(k))) return false;
    o.seerHuts.resize(size_t(uint16_t(k)));
    s.extras.seerHutByte12.assign(o.seerHuts.size(), 0);
    for (size_t i = 0; i < o.seerHuts.size() && r.Ok(); ++i) {
        map::SeerHut& h = o.seerHuts[i];
        const Reader::Unchecked unchecked(r);  // TSeerHut::load checks none of its reads
        if (r.version < 28) {
            ReadLegacySeerHut(r, s, h, s.extras.seerHutByte12[i]);
            r.ZoneElement();
            continue;
        }
        h.quest = ReadQuestOf(r, o, s.extras, 1);
        r.Set(h.rewardType, r.I32());
        r.Set(h.reward, r.I32());
        r.Set(h.reward2, r.I32());
        r.Set(s.extras.seerHutByte12[i], r.U8());
        r.Set(h.visited, r.U8());
        r.Set(h.name, r.U8());
        r.ZoneElement();
    }
    return r.Ok();
}

// TQuestGuard::load GOG 0x573480: the quest (createQuest of the type byte and the class's load), then the visits byte.
void LoadQuestGuard(Reader& r, map::MapObjects& o, SaveExtras& x, map::QuestGuard& g) {
    g.quest = ReadQuestOf(r, o, x, 0);
    r.Set(g.visited, r.U8());
}

// NewfullMap::loadQuestGuardList GOG 0x4fd950 (from version 25): an unsigned word count, then each guard (its quest is
// registered in the map's object data list: the quests vector here).
bool LoadQuestGuardList(Reader& r, map::MapObjects& o, SaveExtras& x) {
    // Inlined here: TQuestGuard::TQuestGuard GOG 0x572b50 (the resize: map::QuestGuard's initializers).
    const Reader::Unchecked unchecked(r);  // neither the count nor TQuestGuard::load's reads are checked
    r.ZoneBegin(Reader::ZoneList::kQuestGuards);
    o.questGuards.resize(r.U16());
    for (map::QuestGuard& g : o.questGuards) {
        LoadQuestGuard(r, o, x, g);
        if (!r.Ok()) return false;
        r.ZoneElement();
    }
    return true;
}

// TTimedEvent::Load (GOG 0x4fc6a0): the humans flag is in the save from version 42 (else 1). It returns right after
// a negative message word; the timed events' caller fails the load then (checked), the town events' caller
// (TTownEvent::load) ignores the result: false there, the remaining fields not read.
template <class E>
bool ReadTimedEvent(Reader& r, E& e, bool checked) {
    if (checked) {
        r.Str16Checked(e.text);
    } else if (r.Str16(e.text) < 0 && r.load) {
        return false;
    }
    r.Ints(e.resources);
    r.Set(e.players, r.U8());
    r.Set(e.humans, r.version >= 42 ? r.Bool(r.U8()) : 1);
    r.Set(e.computers, r.U8());
    r.Set(e.firstDay, r.U16());
    r.Set(e.period, r.U16());
    return true;
}

// NewfullMap::loadTimedEventList GOG 0x4fc500: a dword count, then each event (TTimedEvent::Load).
bool LoadTimedEventList(Reader& r, map::FullMap& m) {
    r.ZoneBegin(Reader::ZoneList::kTimedEvents);
    const int32_t n = r.I32();
    constexpr uint64_t kImageTimedEventSize = 0x34;  // TTimedEvent
    constexpr int64_t kMinTimedEventRecord = 35;  // the message word, resources, players, computers, days
    if (!r.Count(n, 0x100000, kImageTimedEventSize, kMinTimedEventRecord)) return false;
    m.events.resize(size_t(n));
    for (map::TimedEvent& e : m.events) {
        ReadTimedEvent(r, e, true);
        r.ZoneElement();
    }
    return true;
}

// NewfullMap::loadTownEventList GOG 0x4fc870: a dword count, then each event (TTownEvent::load inlined: the timed
// event, the town byte, the buildings (8 bytes) and the creatures (7 words)).
bool LoadTownEventList(Reader& r, map::MapObjects& o) {
    r.ZoneBegin(Reader::ZoneList::kTownEvents);
    const int32_t n = r.I32();
    constexpr uint64_t kImageTownEventSize = 0x50;  // TTownEvent
    constexpr int64_t kMinTownEventRecord = 58;  // the timed event's 35, the town, buildings and creatures
    if (!r.Count(n, 0x100000, kImageTownEventSize, kMinTownEventRecord)) return false;
    o.townEvents.resize(size_t(n));
    for (map::TownEvent& e : o.townEvents) {
        // After a negative message word the event's resources .. period stay the resized element's: the resize
        // temporary (GOG 0x4fc8c4) sets only the string and the buildings, the rest is stack bytes (GF-IO-18).
        if (!ReadTimedEvent(r, e.event, false)) {
            r.Undefined("a town event with a negative message length (its fields stay stack bytes)");
            return false;
        }
        r.Set(e.town, r.U8());
        r.Ints(&e.buildings, 1);
        r.Ints(e.creatures);
        r.ZoneElement();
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
    const auto progress = [&r] {  // incProgressBar(1) GOG 0x4ed2a0
        if (r.ctx && r.ctx->progress && r.Ok()) r.ctx->progress();
    };
    LoadMapLayer(r, m.body, size, 0);
    if (underground != 0) LoadMapLayer(r, m.body, size, 1);
    // GF-IO-27: NewfullMap::init made the cells with new NewmapCell[] (only each cell's object list constructed) and
    // freed the template sprites; a read that fails in the layers leaves the cells after it as the heap had them, and
    // loadGame goes on to the adventure map with them.
    r.FailedIntoGarbage("a failed load inside the map layers: the cells after it are new[]'s heap bytes");
    if (!r.Ok()) return;
    progress();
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
    // Inlined here: NewfullMap::loadMapObjects GOG 0x504b70 (a dword count of templates, then a dword count of objects;
    // the templates' index and sprites are h3/play/game_state's, the objects' random(0, 255) draws src/app/new_game's).
    // GF-IO13-B7: the template count takes kHugeCount as the objects' does (the original resizes and reads them). A
    // template record is at least kMinTemplateRecord bytes: a count the rest of the data cannot hold ends at a checked
    // read in the original (-1), so ours fails it before the resize.
    // loadObjectType: name length 2, width and height 2, masks 4 x 6, type 2, subtype 4, flat 1.
    constexpr int64_t kMinTemplateRecord = 35;
    // GF-IO-27: the cells' object lists index m_objects, which NewfullMap::load cleared; a read that fails in
    // loadMapObjects leaves objects (and the template sprites the adventure map draws them with) the cells refer to
    // unread: the map's first draw reads past the vectors.
    const char* const objectsUnread = "a failed load inside loadMapObjects: the cells' objects past it are not loaded";
    int32_t n = r.I32();
    constexpr uint64_t kImageTemplateSize = 0x44, kImageObjectSize = 0xC;  // type_object_type, CObject
    if (!r.Count(n, Reader::kHugeCount, kImageTemplateSize, kMinTemplateRecord)) return r.FailedIntoGarbage(objectsUnread);
    if (int64_t(n) * kMinTemplateRecord > int64_t(r.Remaining())) {
        r.Fail("templates past the end");
        return r.FailedIntoGarbage(objectsUnread);
    }
    o.templates.resize(size_t(n));
    for (map::ObjectTemplate& t : o.templates) LoadObjectType(r, t);
    progress();
    n = r.I32();
    constexpr int64_t kMinObjectRecord = 5;  // x, y, z, the template word
    if (!r.Count(n, 0x1000000, kImageObjectSize, kMinObjectRecord)) return r.FailedIntoGarbage(objectsUnread);
    o.objects.resize(size_t(n));
    if (r.ctx) ++r.ctx->objectRandCalls;  // the resize's default CObject (GOG 0x504f31)
    for (map::MapObject& e : o.objects) {
        LoadObject(r, e);
        if (r.ctx && r.Ok()) ++r.ctx->objectRandCalls;  // GOG 0x504fda, after a loadObject that read
    }
    r.FailedIntoGarbage(objectsUnread);
    progress();
    if (!LoadBlackBoxList(r, o)) return;
    if (!LoadTreasureList(r, o)) return;
    if (!LoadMonsterList(r, o)) return;
    // Inlined here: TSeerHut::TSeerHut GOG 0x573580 (loadSeerList's resize): defaults TSeerHut::load overwrites; a
    // short read there is refused (Undefined)
    if (!LoadSeerList(r, s)) return;
    if (r.version >= 25 && !LoadQuestGuardList(r, o, s.extras)) return;
    if (!LoadTimedEventList(r, m)) return;
    if (LoadTownEventList(r, o)) progress();
}

// The plain game's pool counts are bytes (the signs' one signed); SoD_SP's are dwords (HdSodSp: always). With SoD_SP
// loaded (r.sodsp) its hooks decide: the extended game (header 0x1f, game::load's HiHook 0x4bcb59) reads dword mine /
// garrison counts with the top bit cleared (LoHooks 0x4b9013 / 0x4b93c3, 0x4b9063 / 0x4b93f3) and a dword sign count
// when its event's version is above 0x49c (0x4b8d93 / 0x4b8de1); otherwise the sign byte is read unsigned (its
// direct write 0x4b8dde, movsx -> movzx).
constexpr int32_t kSodSpDwordSignsAbove = 0x49c;
int32_t PoolCount(Reader& r, bool dword, bool sign = false) {
    if (r.sodsp) {
        if (sign) return dword && r.sodSpEventVersion > kSodSpDwordSignsAbove ? r.I32() : int32_t(r.U8());
        return dword ? int32_t(uint32_t(r.I32()) & 0x7fffffffu) : int32_t(r.U8());
    }
    if (dword) return r.I32();
    return sign && r.load ? int32_t(r.I8()) : int32_t(r.U8());
}

// loadVector: a word count (a negative one is a resize to a huge size), then the elements in one read. game::load
// ignores its result (GF-IO-28): a count that fails to read returns before the resize (the vector keeps its elements,
// and game::load goes on to the next loadVector); a short element read copies the bytes left. typePoints: a
// vector<type_point>, whose type_point() sets nothing, so the elements the resize adds hold its stack temporary's
// bytes where the read does not reach them (zonePointsGarbage).
void ReadPoints(Reader& r, std::vector<uint32_t>& v, bool typePoints = false) {
    const int16_t n = r.I16();
    if (r.load && !r.Ok()) return;
    if (n < 0) {
        if (r.load) return r.Undefined("a negative vector count");
        r.Fail("a negative vector count");
        return;
    }
    const size_t before = v.size();
    v.resize(size_t(n));
    if (n) r.Ints(v.data(), size_t(n));
    // The read ended short, so the last element is not read whole: past the previous size it is the temporary's.
    if (r.load && typePoints && !r.Ok() && size_t(n) > before) r.zonePointsGarbage = true;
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
    r.Set(e.hero, RecordHero(r, s, r.I32(), e.heroNull));
    r.Set(q[0x11], r.U8());
    r.Get(q + 0x0c, 4);
    r.Get(q + 0x12, 4);
}

// type_record_claim_mine::load GOG 0x49aa70 (the claimed town keeps it): the mine or town (+8), the old owner
// (+0x0d), the new owner (+0x0c).
void LoadClaimMineRecord(Reader& r, EventRecord& e) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    r.Get(q + 0x08, 4);
    r.Set(q[0x0d], r.U8());
    r.Set(q[0x0c], r.U8());
}

// type_record_hide_boat::load GOG 0x49ad00: the boat (getBoat of a signed byte); its occupation fields (the previous
// and new occupied flags, the previous and new hero as shorts) only in versions 18..27, 29, 30 and from 35, else
// (0, 1, -1, -1). showBoat: the show boat's load reads on (its location's checked read fails where the tail was
// short, and the record is not pushed).
void LoadHideBoatRecord(Reader& r, const SaveGameState& s, EventRecord& e, bool showBoat = false) {
    uint8_t* q = e.raw.data();
    LoadRecordBase(r, e);
    r.Set(e.boat, RecordBoat(r, s, r.I8()));
    if (r.load && !r.Ok()) return;  // the base's or the boat's read failed: load returns 0
    const int32_t v = r.version;
    if (v >= 0x12 && v != 0x1c && (v <= 0x1e || v >= 0x23) && r.load) {
        // readValue<char> / readValue<short> (unchecked, load returns 1 after them: a short tail still pushes the
        // record and game::load fails at the next record's type). 0x49ad5a..0x49adb2: every read goes into the
        // argument slot [EBP+8] (the file pointer): the two flags into its top byte [EBP+0xb], the two shorts into
        // its upper word [EBP+0xa] (MOVSX); a short read keeps what the slot held. The slot's two upper bytes start
        // as the TAbstractFile's address (host-dependent): a value made of them is not modelled (Undefined).
        constexpr int kAddr = -1;  // a slot byte still the file object's address
        int slot2 = kAddr, slot3 = kAddr;
        bool addressUsed = false;  // a value made of an address byte
        uint8_t b[2];
        const auto flag = [&] {
            if (r.Partial(b, 1) == 1) slot3 = b[0];
            addressUsed |= slot3 == kAddr;
            return slot3 > 0;
        };
        const auto word = [&] {
            const size_t got = r.Partial(b, 2);
            if (got >= 1) slot2 = b[0];
            if (got == 2) slot3 = b[1];
            addressUsed |= slot2 == kAddr || slot3 == kAddr;
            return int32_t(int16_t(uint16_t((slot2 & 0xff) | (slot3 & 0xff) << 8)));
        };
        const bool prevOccupied = flag(), occupied = flag();
        const int32_t prevHero = word(), hero = word();
        if (addressUsed && !showBoat)
            return r.Undefined("a boat record's occupation fields cut short (the file pointer's bytes on the stack)");
        r.Set(q[0x0d], uint8_t(prevOccupied));
        r.Set(q[0x0c], uint8_t(occupied));
        Put32(q + 0x14, uint32_t(prevHero));
        Put32(q + 0x10, uint32_t(hero));
    } else if (v >= 0x12 && v != 0x1c && (v <= 0x1e || v >= 0x23)) {  // the parser
        r.Set(q[0x0d], r.Bool(r.U8()));
        r.Set(q[0x0c], r.Bool(r.U8()));
        Put16(q + 0x14, r.U16());
        Put16(q + 0x10, r.U16());
    } else {
        q[0x0d] = 0;
        q[0x0c] = 1;
        Put32(q + 0x14, 0xffffffffu);
        Put32(q + 0x10, 0xffffffffu);
    }
}

// type_record_show_boat::load GOG 0x49af40: the hide boat's, then the location (+0x18) and the previous one (+0x1c).
void LoadShowBoatRecord(Reader& r, const SaveGameState& s, EventRecord& e) {
    LoadHideBoatRecord(r, s, e, true);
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
    r.Set(e.hero, RecordHero(r, s, r.I32(), e.heroNull));
    r.Set(q[0x0c], r.U8());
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
    r.Set(q[0x18], r.U8());
    r.Set(q[0x19], r.U8());
}

// type_record_player_death::load GOG 0x49ba40: the dead player (+8).
void LoadPlayerDeathRecord(Reader& r, EventRecord& e) {
    LoadRecordBase(r, e);
    r.Set(e.raw[0x08], r.U8());
}

// type_record_shroud::load GOG 0x49bc90: the player, a short count, then the changes. A negative count: reserve
// allocates nothing (max(n, 0)) with the capacity's end before the start, and the loop (the count's low word, down to
// 0) push_backs 8-byte changes past the empty buffer from the second one on: refused.
bool LoadShroudRecord(Reader& r, EventRecord& e) {
    r.Set(e.shroud.player, r.U8());  // the base's byte (the shroud model keeps it)
    const int16_t k = r.I16();
    if (r.sodsp) {
        // SoD_SP's direct write 0x49b970 (movsx -> movzx): the reserve takes the word unsigned; the loop reads the
        // same uint16 count of changes.
        e.shroud.entries.resize(uint16_t(k));
        for (map::ShroudEntry& x : e.shroud.entries) {
            r.Set(x.x, r.U16());
            r.Set(x.yz, r.U16());
            r.Set(x.before, r.U16());
            r.Set(x.after, r.U16());
        }
        return true;
    }
    if (k < 0 && r.load) {
        // type_record_shroud::load GOG 0x49bc90: reserve(count) of the record's own vector (8-byte changes; the word
        // count sign-extended, SAR 3 and JAE as in RecordStorage) allocates operator new(0) - one change's room - and
        // leaves the capacity before the block; while (count--) on the word then reads (uint16_t)count changes. A
        // read that ends fails the record (the load fails, the record is not pushed); the second change read is
        // pushed past the block (heap corruption, GF-IO-26).
        e.shroud.entries.clear();
        for (;;) {
            map::ShroudEntry x;
            r.Set(x.x, r.U16());
            r.Set(x.yz, r.U16());
            r.Set(x.before, r.U16());
            r.Set(x.after, r.U16());
            if (!r.Ok()) return false;
            if (!e.shroud.entries.empty()) {
                r.Undefined("a negative shroud count: the second change pushed past the record's empty block");
                return false;
            }
            e.shroud.entries.push_back(x);
        }
    }
    if (k < 0) r.Fail("a negative shroud count");
    e.shroud.entries.resize(k < 0 ? 0 : size_t(k));
    for (map::ShroudEntry& x : e.shroud.entries) {
        r.Set(x.x, r.U16());
        r.Set(x.yz, r.U16());
        r.Set(x.before, r.U16());
        r.Set(x.after, r.U16());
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

// game::loadRecordedEvents GOG 0x49dac0: the count (a failed read returns before anything else), clearEventRecords,
// reserve(count), then while (count--) each record's type, the class g_recordCreators (0x6776b0) creates for it, its
// load and push_back: the records read before a failure stay in the vector (a record whose load fails is not pushed).
void ReadRecords(Reader& r, SaveGameState& s) {
    const int32_t n = r.I32();
    if (!r.Ok()) return;
    if (r.load) {
        s.records.clear();
        // GF-IO-26: reserve on the game object's block (RecordStorage, kept from the previous load or game). A negative
        // count leaves its capacity before the block (the loop then runs until a read or a type fails: the load
        // fails); a later load's (or the game's) third record writes past the block.
        if (!ReserveRecords(s.recordStorage, n)) return r.Undefined("a record count past the host's heap block");
        for (uint32_t left = uint32_t(n); left != 0; --left) {
            const int8_t type = r.I8();
            if (!r.Ok()) return;
            if (type <= 0 || type > kRecordShroud) return r.Fail("a record type outside 1..11");
            EventRecord e;
            if (!ReadRecord(r, s, e, type)) return;
            if (!PushRecord(s.recordStorage, uint32_t(s.records.size())))
                return r.Undefined("a record pushed past m_eventRecords' heap block (a capacity left past it by an "
                                   "earlier load's negative count)");
            s.records.push_back(std::move(e));
        }
        return;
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
    // Inlined here: game::loadRumours GOG 0x4bbe40.
    const std::string current = r.Str16Checked();
    if (!r.Ok()) return false;  // loadString failed: the buffer keeps the game's text
    if (!map::StoreRumourText(s.rumour, current)) r.Undefined("a current rumour longer than its buffer");
    // m_rumourState: 0x100 bytes asked, the read checked `< sizeof(int)`: 4..0xff bytes go in and the load goes on
    // (to the count's checked read).
    constexpr size_t kRumourStateCheck = sizeof(int32_t);
    if (r.load && r.Ok() && !r.streamError && r.Remaining() < s.rumour.cannedUsed.size() &&
        r.Remaining() >= kRumourStateCheck) {
        r.Partial(s.rumour.cannedUsed.data(), s.rumour.cannedUsed.size());
    } else {
        r.Get(s.rumour.cannedUsed.data(), 0x100);
    }
    int32_t n = r.I32();
    // m_rumours.resize(count) allocates count * 0x14 bytes: past kHostBlockLimit (map_ids.h, the 64 MB block the
    // image's heap always gave) the allocation is host-dependent (the image runs out of its 32-bit heap and terminates
    // in the full fuzz) - refused as the map reader's rumour count is (GF-IO-04b).
    constexpr uint64_t kImageRumourSize = 0x14;
    // FULL-GAPS-15: loadRumours has no limit of its own: past the port's 0x100000 (up to the host block) the original
    // resizes and reads as far as the data goes, so the count takes kHugeCount (the host block decides first).
    // A rumour takes at least 3 bytes (the word length, the flag).
    constexpr int64_t kMinRumourRecord = 3;
    if (!r.Count(n, Reader::kHugeCount, kImageRumourSize, kMinRumourRecord)) return false;
    const size_t before = s.scenario.rumors.size();
    // A grown list the data cannot hold fails inside the loop, whose new rumours keep the stack byte below - decided
    // before the resize (no allocation of the count).
    if (r.load && size_t(n) > before && int64_t(n) * kMinRumourRecord > int64_t(r.Remaining())) {
        r.Fail("rumours past the end");
        r.FailedIntoGarbage("a failed load inside the rumours grown past their previous count: the new rumours' flag "
                            "is the resize's stack temporary's");
        return true;
    }
    s.scenario.rumors.resize(size_t(n));
    for (map::Rumor& e : s.scenario.rumors) {
        r.Str16Checked(e.text);
        r.Set(e.used, r.Bool(r.U8()));
    }
    // resize(count) copies a stack TRumour (0x4bbf57..0x4bbfca: the temporary at [EBP-0x3c]) whose string is
    // constructed and whose m_unavailable byte ([EBP-0x2c]) is not: a load that fails inside the loop leaves the
    // rumours past the previous count that it did not read whole with that stack byte (GF-IO-27's partial state).
    if (r.load && !r.Ok() && size_t(n) > before)
        r.FailedIntoGarbage("a failed load inside the rumours grown past their previous count: the new rumours' flag is "
                            "the resize's stack temporary's");
    return true;
}

// game::loadSignPool GOG 0x4b9070: a signed byte count (a dword with SoD_SP), then each sign's text and flag.
bool LoadSignPool(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    r.ZoneBegin(Reader::ZoneList::kSigns);
    const int32_t n = PoolCount(r, s.sodSpCounts, true);
    constexpr uint64_t kImageSignSize = 0x14;  // Sign: the VC6 string, the flag
    if (!r.Count(n, 0x100000, kImageSignSize, 3)) return false;  // the text word, the flag
    o.signs.resize(size_t(n));
    for (map::Sign& e : o.signs) {
        r.Str16Checked(e.message);
        r.Set(e.hasMessage, r.Bool(r.U8()));
        r.ZoneElement();
    }
    return true;
}

// game::loadMinePool GOG 0x4b9340 (the version decides the guards' layout).
bool LoadMinePool(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    map::MapObjects& o = s.map.objects;
    r.ZoneBegin(Reader::ZoneList::kMines);
    const int32_t n = PoolCount(r, s.sodSpCounts);
    constexpr uint64_t kImageMineSize = 0x40;  // mine
    if (!r.Count(n, 0x100000, kImageMineSize)) return false;
    o.mines.resize(size_t(n));
    for (map::Mine& e : o.mines) {
        r.Set(e.owner, r.U8());
        r.Set(e.type, r.U8());
        r.Set(e.abandoned, r.Bool(r.U8()));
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
        r.Set(e.x, r.U8());
        r.Set(e.y, r.U8());
        r.Set(e.z, r.U8());
        r.ZoneElement();
    }
    return true;
}

// game::loadGarrisonPool GOG 0x4b96f0 (the version decides the removable flag).
bool LoadGarrisonPool(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    map::MapObjects& o = s.map.objects;
    r.ZoneBegin(Reader::ZoneList::kGarrisons);
    const int32_t n = PoolCount(r, s.sodSpCounts);
    constexpr uint64_t kImageGarrisonSize = 0x40;  // garrison
    if (!r.Count(n, 0x100000, kImageGarrisonSize)) return false;
    o.garrisons.resize(size_t(n));
    for (map::Garrison& e : o.garrisons) {
        r.Set(e.owner, r.U8());
        ReadArmy(r, e.army);
        r.Set(e.x, r.U8());
        r.Set(e.y, r.U8());
        r.Set(e.z, r.U8());
        // Below version 28: removable unless the game is a campaign ([0x69779c], set from the header).
        r.Set(e.removable, v >= 28 ? r.Bool(r.U8()) : uint8_t(s.campaign == 0));
        r.ZoneElement();
    }
    return true;
}

// game::loadBoatPool GOG 0x4b9a00: a byte count, each boat's fields and its type_obscuring_object (boat::load).
void LoadBoatPool(Reader& r, SaveGameState& s) {
    map::MapObjects& o = s.map.objects;
    // Inlined here: type_obscuring_object::type_obscuring_object GOG 0x4d7470 (the resize: map::Boat's initializers).
    r.ZoneBegin(Reader::ZoneList::kBoats);
    o.boats.resize(r.U8());
    s.extras.boatPositionBits.assign(o.boats.size(), 0);
    for (size_t i = 0; i < o.boats.size(); ++i) {
        map::Boat& b = o.boats[i];
        r.Set(b.active, r.Bool(r.U8()));
        r.Set(b.index, r.U8());
        r.Set(b.subtype, r.U8());
        r.Set(b.unknown1b, r.U8());
        r.Set(b.owner, r.U8());
        r.Set(b.hero, r.load ? int32_t(r.U16()) : int32_t(r.I16()));
        r.Set(b.unknown24, r.Bool(r.U8()));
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
        r.ZoneElement();
    }
}

// loadObjectVector GOG 0x4d2870 (the creature banks): a signed word count, each bank's record and its artifact list.
bool LoadObjectVector(Reader& r, SaveGameState& s) {
    // Inlined here: the vector's resize GOG 0x54cdb0 and the element copy GOG 0x54d120 (std::vector<CreatureBank>).
    r.ZoneBegin(Reader::ZoneList::kCreatureBanks);
    if (r.ctx && r.Ok()) r.ctx->banksAt = r.Pos();
    const int16_t banks = r.I16();
    if (r.load && !r.Ok()) return false;  // loadObjectVector returns before the resize
    if (banks < 0) {
        if (r.load) {
            r.Undefined("a negative creature bank count");
            return false;
        }
        r.Fail("a negative creature bank count");
    }
    s.creatureBanks.resize(banks < 0 ? 0 : size_t(banks));
    for (CreatureBank& b : s.creatureBanks) {
        // type_creature_bank::load: four fixed reads (0x38, 0x1c, 4, 1 bytes), each checked with `CMP EAX,n; JNZ`
        // (GOG 0x4d29a6, 0x4d29bc, 0x4d29d2, 0x4d29e8): a short read or a stream error fails the load (GF-IO-20).
        constexpr size_t kRead1 = 0x38, kRead2 = 0x1c, kRead3 = sizeof(uint32_t), kRead4 = 1;
        r.GetExact(b.raw.data(), kRead1);
        r.GetExact(b.raw.data() + kRead1, kRead2);
        r.GetExact(b.raw.data() + kRead1 + kRead2, kRead3);
        r.GetExact(b.raw.data() + kRead1 + kRead2 + kRead3, kRead4);
        if (!r.Ok()) return false;
        std::vector<uint32_t> list;
        ReadPoints(r, list);
        b.list.assign(list.begin(), list.end());
        // game::load's loadObjectVector resizes the cleared list: each bank is a copy of a temporary, and VC6's vector
        // copy allocates a buffer even for no artifacts.
        if (r.load) b.hasBuffer = true;
        r.ZoneElement();
    }
    return true;
}

// game::load from the world map to the creature banks: NewfullMap::load (which clears the map's lists and the game's
// towns, signs, mines, dwellings, garrisons, boats, universities and creature banks) and the pools that fill them again.
void ReadGameLists(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    ReadFullMap(r, s);
    if (!r.Ok()) return;
    if (r.sodsp) {  // NewfullMap::load's HiHook (0x4fe541): SoD_SP's event decoded after the read
        s.sodSpEvent = SodSpDecodeEvent(s.map.events);
        // An event it does not recognise leaves its version as it was (game::loadGame's entry reset it to 0).
        r.sodSpEventVersion =
            s.sodSpEvent.valid ? s.sodSpEvent.version : (r.load ? mod::SodSpSessionState().saveVersion : 0);
    }
    map::MapObjects& o = s.map.objects;
    if (!LoadSignPool(r, s)) return;
    if (!LoadMinePool(r, s)) return;
    r.ZoneBegin(Reader::ZoneList::kDwellings);
    const int16_t dwellings = r.I16();
    if (r.load && !r.Ok()) return;  // loadObjectVector returns before the resize (game::load then fails)
    if (dwellings < 0 && r.load) return r.Undefined("a negative dwelling count");
    o.dwellings.resize(dwellings < 0 ? 0 : size_t(dwellings));
    for (map::Dwelling& d : o.dwellings) {
        // Inlined here: generator::load GOG 0x4b85a0 (one dwelling; its guards by armyGroup::load, ReadArmy).
        r.Set(d.owner, r.U8());
        r.Set(d.type, r.U8());
        r.Set(d.subtype, r.U8());
        for (int32_t& c : d.creatures) c = ByteId(r);
        r.Ints(d.counts);
        r.Set(d.x, r.U8());
        r.Set(d.y, r.U8());
        r.Set(d.z, r.U8());
        ReadArmy(r, d.guards);
        r.Set(d.unknown58, r.U8());
        r.ZoneElement();
    }
    if (!LoadGarrisonPool(r, s)) return;
    LoadBoatPool(r, s);
    r.Set(s.obeliskCount, r.U8());
    r.Get(s.obeliskVisited.data(), 0x30);
    for (PlayerRecord& p : s.players) ReadPlayer(r, p);
    r.ZoneBegin(Reader::ZoneList::kTowns);
    s.towns.resize(r.U8());
    for (game::TownState& t : s.towns) {
        ReadTown(r, t);
        r.ZoneElement();
    }
    if (!r.Ok()) return;
    // loadHeroPool: 128 heroes below version 25 (the rest keep their values).
    if (s.heroes.size() < size_t(game::kHeroCount)) s.heroes.resize(game::kHeroCount);
    const size_t heroes = v < 25 ? kLegacyHeroPoolSize : size_t(game::kHeroCount);
    if (r.ctx) r.ctx->heroPoolAt = r.Pos();
    for (size_t i = 0; i < heroes; ++i) ReadHero(r, s.heroes[i], true);
    if (v < 31) {
        uint8_t legacy[8];
        r.Get(legacy, 8);
    }
    if (v >= 25) {
        r.Get(s.scenario.heroOwner.data(), game::kHeroCount);
    } else {
        r.Get(s.scenario.heroOwner.data(), kLegacyHeroPoolSize);
        // game::load returns before the fill when the read fails (GF-IO-28).
        if (r.Ok() || !r.load)
            std::fill(s.scenario.heroOwner.begin() + kLegacyHeroPoolSize, s.scenario.heroOwner.end(), uint8_t(0x40));
    }
    if (v >= 31) {
        // readValue into a stack byte, unchecked (a short read leaves the stack's bits in the hero's pool map).
        Reader::Unchecked unchecked(r);
        for (int32_t& e : s.scenario.heroMayBeHiredBy) r.Set(e, r.U8());
    }
    r.Set(s.f1f4d4, r.U8());
    r.Set(s.f1f634, r.U8());
    r.Set(s.grail.x, r.I16());
    r.Set(s.grail.y, r.I16());
    r.Set(s.grail.z, r.U8());
    r.Set(s.grail.radius, r.U8());
    r.Set(s.grail.present, r.Bool(r.U8()));
    const int8_t kind = r.I8();
    r.Strict(uint8_t(kind) != uint8_t(s.mapKind), "the map kind differs from the header's");
    if (v < 40) r.Set(s.mapKind, kind);
    r.Set(s.cheater, r.U8());
    r.Set(s.date.day, r.U16());
    r.Set(s.date.week, r.U16());
    r.Set(s.date.month, r.U16());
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
    if (r.ctx && r.Ok()) r.ctx->visionAt = r.Pos();
    if (vision) r.Get(s.map.body.tileVision.data(), vision);
    // The monolith pools: 3 of each kind below version 32 (the other 5 keep their values).
    const size_t pools = v >= 32 ? 8 : 3;
    for (size_t i = 0; i < pools; ++i) ReadPoints(r, s.monolithsTwoWay[i], true);
    for (size_t i = 0; i < pools; ++i) ReadPoints(r, s.monolithsOneWay[i], true);
    ReadPoints(r, s.whirlpools, true);
    ReadPoints(r, s.gates.positions, true);
    // vector<long>: long() is 0, as the port's resize. A count that fails to read keeps the game's exits.
    std::vector<uint32_t> exits(s.gates.exits.begin(), s.gates.exits.end());
    ReadPoints(r, exits);
    s.gates.exits.assign(exits.begin(), exits.end());
    r.ZoneBegin(Reader::ZoneList::kUniversities);
    if (r.ctx && r.Ok()) r.ctx->universitiesAt = r.Pos();
    const int16_t universities = r.I16();
    // loadVector / loadObjectVector return before the resize when the count fails (game::load ignores their results).
    if (r.load && !r.Ok()) return;
    if (universities < 0) {
        if (r.load) return r.Undefined("a negative university count");
        r.Fail("a negative university count");
    }
    s.universities.resize(universities < 0 ? 0 : size_t(universities));
    for (auto& e : s.universities) {
        r.Get(e.data(), 0x10);
        r.ZoneElement();
    }
    if (!LoadObjectVector(r, s)) return;
}

// GF-IO-28: a load that failed in the lists' zone (ReadGameLists). NewfullMap::load cleared the map's lists and the
// game's towns, signs, mines, dwellings, garrisons, boats, universities and creature banks; the lists read before the
// failure are whole, the one it falls in holds the elements read whole, then a partial record and the resize's
// temporaries (town::town, boat::boat, type_creature_bank's copy and the others set only some fields: the rest is
// stack bytes), the ones after it stay empty. loadGame goes on to the adventure map with that, so the original reads
// memory the port does not hold as soon as it touches an element past those read whole: through a cell's data (the
// first draw's flags, boats and visiting heroes, the visits, the AI's values), through a player's town list, in the
// days' loops over every town, mine, dwelling, garrison, boat and (town) event, or in game::save (every list whole).
// Returns why such an element is reached, or "" when nothing past the elements read whole is (the original plays on
// deterministically: the failure fell between two lists or in the scalars, and no cell reaches the lists left empty).
std::string ListsZoneGarbage(const Reader& r, const SaveGameState& s) {
    using L = Reader::ZoneList;
    using content::ObjectType;
    using content::Raw;
    const map::MapObjects& o = s.map.objects;
    const auto whole = [&](L l, size_t size) { return r.zoneList == l ? std::min(r.zoneWhole, size) : size; };
    // The list the failure fell in: elements past those read whole are reached by game::save whatever the cells hold
    // (the next day's autosave writes every list whole), and the days run over every town, mine, dwelling,
    // garrison, boat and (town) event.
    const struct {
        L list;
        size_t size;
        const char* name;
    } lists[] = {
        {L::kBlackBoxes, o.blackBoxes.size(), "black boxes"},   {L::kTreasures, o.treasures.size(), "treasures"},
        {L::kMonsterMessages, o.monsterMessages.size(), "monster messages"},
        {L::kSeerHuts, o.seerHuts.size(), "seer huts"},         {L::kQuestGuards, o.questGuards.size(), "quest guards"},
        {L::kTimedEvents, s.map.events.size(), "timed events"}, {L::kTownEvents, o.townEvents.size(), "town events"},
        {L::kSigns, o.signs.size(), "signs"},                   {L::kMines, o.mines.size(), "mines"},
        {L::kDwellings, o.dwellings.size(), "dwellings"},       {L::kGarrisons, o.garrisons.size(), "garrisons"},
        {L::kBoats, o.boats.size(), "boats"},                   {L::kTowns, s.towns.size(), "towns"},
        {L::kUniversities, s.universities.size(), "universities"},
        {L::kCreatureBanks, s.creatureBanks.size(), "creature banks"},
    };
    for (const auto& e : lists)
        if (whole(e.list, e.size) < e.size)
            return std::string("a failed load inside the ") + e.name + " (" + std::to_string(whole(e.list, e.size)) +
                   " of " + std::to_string(e.size) + " read whole): the rest are a partial record and the resize's "
                   "temporaries, which the days and the autosave reach";
    if (r.zonePointsGarbage)
        return "a failed load inside a point pool grown past its previous size: type_point() leaves the new points "
               "as the resize's stack temporary had them";
    // A cell's (type, data) and the list element it reaches; "" when it reaches none past those read whole.
    const auto past = [&](const char* list, size_t index, size_t read) -> std::string {
        if (index < read) return std::string();
        return std::string("the ") + list + "' element " + std::to_string(index) + " (" + std::to_string(read) +
               " read whole)";
    };
    // A cell's (type, data, entrance bit). The flagged objects' cells all carry the list index (the radar's per-cell
    // flag colour reads each); the other kinds are read at their entrance cell only (the visits, the AI's values, the
    // hover texts): their other cells' data is not an index (a creature bank's holds 0xfff in bits 13..24).
    const auto reach = [&](int32_t type, uint32_t setup, bool entrance) -> std::string {
        switch (type) {
        case Raw(ObjectType::Town):
        case Raw(ObjectType::RandomTown): return past("towns", setup, whole(L::kTowns, s.towns.size()));
        case Raw(ObjectType::Mine):
        case Raw(ObjectType::Lighthouse):
        case Raw(ObjectType::AbandonedMine): return past("mines", setup, whole(L::kMines, o.mines.size()));
        case Raw(ObjectType::Garrison):
        case Raw(ObjectType::Garrison2): return past("garrisons", setup, whole(L::kGarrisons, o.garrisons.size()));
        case Raw(ObjectType::CreatureGenerator1):
        case Raw(ObjectType::CreatureGenerator4): return past("dwellings", setup, whole(L::kDwellings, o.dwellings.size()));
        case Raw(ObjectType::Boat): return past("boats", setup, whole(L::kBoats, o.boats.size()));
        default: break;
        }
        if (!entrance) return std::string();
        switch (type) {
        case Raw(ObjectType::Sign):
        case Raw(ObjectType::OceanBottle): return past("signs", setup, whole(L::kSigns, o.signs.size()));
        // ExtraInfoUnion::getUniversity / getCreatureBank: the data's bits 13..24.
        case Raw(ObjectType::University):
            return past("universities", (setup >> 13) & 0xfff, whole(L::kUniversities, s.universities.size()));
        case Raw(ObjectType::CreatureBank):
        case Raw(ObjectType::DerelictShip):
        case Raw(ObjectType::DragonUtopia):
        case Raw(ObjectType::Crypt):
        case Raw(ObjectType::Shipwreck):
            return past("creature banks", (setup >> 13) & 0xfff, whole(L::kCreatureBanks, s.creatureBanks.size()));
        case Raw(ObjectType::SeerHut): return past("seer huts", setup, whole(L::kSeerHuts, o.seerHuts.size()));
        case Raw(ObjectType::QuestGuard): return past("quest guards", setup, whole(L::kQuestGuards, o.questGuards.size()));
        case Raw(ObjectType::Event):
        case Raw(ObjectType::PandorasBox): return past("black boxes", setup & 0x3ff, whole(L::kBlackBoxes, o.blackBoxes.size()));
        // A customized pile, scroll or artifact (bit 31): its treasure record in bits 19..30.
        case Raw(ObjectType::Artifact):
        case Raw(ObjectType::Resource):
        case Raw(ObjectType::SpellScroll):
            if (!(setup >> 31)) return std::string();
            return past("treasures", (setup >> 19) & 0xfff, whole(L::kTreasures, o.treasures.size()));
        // A customized monster (bit 31): its message record in bits 19..26 (SoD_SP: 19..30 when below the count).
        case Raw(ObjectType::Monster):
            if (!(setup >> 31)) return std::string();
            return past("monster messages", mod::MonsterRecordIndex(setup, o.monsterMessages.size()),
                        whole(L::kMonsterMessages, o.monsterMessages.size()));
        // The paired gate (not a cleared list: the game's exits when the load failed before them).
        case Raw(ObjectType::SubterraneanGate): return past("gate exits", setup, s.gates.exits.size());
        default: return std::string();
        }
    };
    const map::MapBody& b = s.map.body;
    const size_t n = b.size > 0 ? size_t(b.size) : 0;
    for (size_t i = 0; i < b.cells.size(); ++i) {
        const map::MapCell& c = b.cells[i];
        std::string why = reach(c.objectType, c.setup, (c.flags & 0x1000) != 0);
        // A hero's or a boat's cell: what it stands on (the first draw's flags and the visits read it).
        if (why.empty() && c.objectType == Raw(ObjectType::Hero) && c.setup < s.heroes.size()) {
            const game::HeroState& h = s.heroes[c.setup];
            if (h.objectTypeUnder != Raw(ObjectType::Hero) && h.objectTypeUnder != Raw(ObjectType::Boat))
                why = reach(h.objectTypeUnder, h.objectBelowSetup, h.objectBelowFlag != 0);
        }
        if (why.empty() && c.objectType == Raw(ObjectType::Boat) && c.setup < o.boats.size()) {
            const map::Boat& boat = o.boats[c.setup];
            if (boat.obscuring && boat.cellObjectType != Raw(ObjectType::Hero) &&
                boat.cellObjectType != Raw(ObjectType::Boat))
                why = reach(boat.cellObjectType, boat.cellSetup, boat.cellEntrance != 0);
        }
        if (!why.empty()) {
            const size_t z = n ? i / (n * n) : 0, y = n ? i / n % n : 0, x = n ? i % n : 0;
            return "a failed load in the lists' zone: the cell (" + std::to_string(x) + ", " + std::to_string(y) +
                   ", " + std::to_string(z) + ") of type " + std::to_string(c.objectType) + " reaches " + why;
        }
    }
    // The players' town lists (playerData +0x3e numTowns, +0x3f the current town, +0x40 the ids).
    const size_t towns = whole(L::kTowns, s.towns.size());
    for (size_t p = 0; p < s.players.size(); ++p) {
        const uint8_t* q = s.players[p].raw.data();
        const int count = std::min<int>(int8_t(q[0x3e]), map::kTownListSize);
        std::string why;
        for (int i = 0; i < count && why.empty(); ++i)
            if (int8_t(q[0x40 + i]) >= 0) why = past("towns", size_t(int8_t(q[0x40 + i])), towns);
        if (why.empty() && int8_t(q[0x3f]) >= 0) why = past("towns", size_t(int8_t(q[0x3f])), towns);
        if (!why.empty())
            return "a failed load in the lists' zone: player " + std::to_string(p) + "'s town list reaches " + why;
    }
    return std::string();
}

// game::load from SavedGameHeader::load on (the parser: game::save's order).
void ReadGame(Reader& r, SaveGameState& s) {
    const int32_t v = r.version;
    {
        // g_grailOwner = readValue<char>: not checked (a short read leaves the stack's byte).
        Reader::Unchecked unchecked(r);
        r.Set(s.g69955c, v >= 41 ? r.U8() : 0xff);
    }
    // The artifact tables and the disabled skills are read into the game object unchecked: a short read copies what
    // the data holds and the load goes on (to loadRumours' checked reads). The parser checks them.
    const auto tables = [&](uint8_t* out, size_t n) {
        if (r.load && !r.streamError) r.Partial(out, n);
        else r.Get(out, n);
    };
    if (v >= 34) {
        tables(s.scenario.artifactBanned.data(), game::kArtifactCount);
        tables(s.randomArtifacts.data(), game::kArtifactCount);
    } else if (v >= 25) {
        tables(s.scenario.artifactBanned.data(), 0x81);
        tables(s.randomArtifacts.data(), 0x81);
    }
    if (v >= 29)
        tables(s.scenario.bannedSkills.data(), game::kSecondarySkillCount);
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
    ReadGameLists(r, s);
    // GF-IO-27/28: loadGame goes on after a failed load. In the lists' zone that is played on unless something reaches
    // an element past those read whole (ListsZoneGarbage: memory past the vectors or the resize's stack temporaries).
    if (!r.Ok() && r.load && !r.undefined) {
        const std::string why = ListsZoneGarbage(r, s);
        if (!why.empty()) r.FailedIntoGarbage(why);
    }
    if (!r.Ok()) return;
    ReadRecords(r, s);
}

}  // namespace

int ReadSavedGame(const uint8_t* data, size_t size, SaveDialect dialect, SaveGameState& s, size_t* consumed,
                  std::string* error) {
    Reader r(data, size);
    s.sodSpCounts = dialect == SaveDialect::HdSodSp;
    s.sodSpEvent = SodSpLoadedEvent{};
    s.hdTail.clear();
    r.sodsp = dialect == SaveDialect::SodSp;
    ReadHeader(r, s);
    if (r.sodsp) s.sodSpCounts = s.mapInfo.Version() == kSodSpHeaderVersion;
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
    c.objectRandCalls = 0;
    c.headerFailed = false;
    c.heroPoolAt = c.visionAt = c.universitiesAt = c.banksAt = c.consumed = 0;
    s.sodSpCounts = false;
    s.sodSpEvent = SodSpLoadedEvent{};
    s.hdTail.clear();
    r.sodsp = mod::SodSpLoaded();
    // GF-IO-27: game::load reads the header into a stack SavedGameHeader and applies it (applySavedGameHeader) only
    // when SavedGameHeader::load returned 0: a header that fails leaves the game object as it was.
    struct HeaderFields {
        int32_t mapKind;
        std::array<uint8_t, 0x20> headerStack;
        map::MapHeader mapInfo;
        decltype(s.setupOptions) setupOptions;
        uint8_t campaign;
        CampaignInfo campaignInfo;
        decltype(s.nameBuffer) nameBuffer;
        std::string saveName;
        int16_t f1f454;
        int8_t f1f635;
        std::array<uint8_t, game::kPlayerCount> isDead;
        int32_t currentPlayer;
    } kept{s.mapKind, s.headerStack, s.mapInfo, s.setupOptions, s.campaign, s.campaignInfo, s.nameBuffer,
           s.saveName, s.f1f454, s.f1f635, s.isDead, s.currentPlayer};
    ReadHeader(r, s);
    // SoD_SP's HiHook on game::load (0x4bcb59): header version 0x1f makes the game extended (its flag otherwise as the
    // session has it: reset when a game ends).
    if (r.sodsp && r.Ok())
        s.sodSpCounts = mod::SodSpSessionState().extended != 0 || s.mapInfo.Version() == kSodSpHeaderVersion;
    if (!r.Ok() && !r.undefined) {
        s.mapKind = kept.mapKind;
        s.headerStack = kept.headerStack;
        s.mapInfo = std::move(kept.mapInfo);
        s.setupOptions = kept.setupOptions;
        s.campaign = kept.campaign;
        s.campaignInfo = std::move(kept.campaignInfo);
        s.nameBuffer = kept.nameBuffer;
        s.saveName = std::move(kept.saveName);
        s.f1f454 = kept.f1f454;
        s.f1f635 = kept.f1f635;
        s.isDead = kept.isDead;
        s.currentPlayer = kept.currentPlayer;
        c.headerFailed = true;
    }
    // Inlined here: game::clearEventRecords GOG 0x49d630 (right after applySavedGameHeader; the block stays:
    // recordStorage), so a later read that fails leaves no records (GF-IO-27).
    if (r.Ok()) s.records.clear();
    if (r.Ok()) ReadGame(r, s);
    if (!r.Ok()) {
        if (error) *error = r.Error();
        return r.undefined ? kNotReproduced : -1;
    }
    c.consumed = r.Pos();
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

int LoadMapHeaderAt(const uint8_t* data, size_t size, size_t& pos, map::MapHeader& h, int32_t version,
                    bool kept) {
    if (pos > size) return -1;
    Reader r(data + pos, size - pos);
    r.load = true;
    r.partial = true;
    r.garbageKept = kept;
    r.version = version;
    try {
        ReadMapHeader(r, h);
    } catch (const Reader::Stopped&) {
    }
    pos += r.Pos();
    if (!r.Ok()) return r.undefined ? kNotReproduced : -1;
    return 0;
}

int LoadSavedGameHeaderAt(const uint8_t* data, size_t size, size_t& pos, SaveGameState& s, LoadReadContext& c) {
    if (pos > size) return -1;
    Reader r(data + pos, size - pos);
    r.load = true;
    r.partial = true;
    r.ctx = &c;
    try {
        ReadHeader(r, s);
    } catch (const Reader::Stopped&) {
    }
    pos += r.Pos();
    if (!r.Ok()) return r.undefined ? kNotReproduced : -1;
    return 0;
}

int LoadSavedGameHeader(const uint8_t* data, size_t size, SaveGameState& s, LoadReadContext& c, std::string* error) {
    Reader r(data, size < c.streamErrorAt ? size : c.streamErrorAt);
    r.load = true;
    c.headerOnly = true;
    r.ctx = &c;
    r.streamError = c.streamErrorAt <= size;
    ReadHeader(r, s);
    c.pastEnd = r.PastEnd();
    if (!r.Ok()) {
        if (error) *error = r.Error();
        return r.undefined ? kNotReproduced : -1;
    }
    return 0;
}

}  // namespace h3::save
