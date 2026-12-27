#include "h3/campaign/campaign_file.h"

#include <algorithm>
#include <cstring>

#include "h3/campaign/gz_inflate_buf.h"
#include "h3/res/exe_image.h"
#include "h3/res/inflate.h"

namespace h3::campaign {

namespace {

// The campaign file versions: 4 Restoration of Erathia, 5 Armageddon's Blade (the music byte), 6 Shadow of Death (the
// crossover artifacts as 144 bits; older files hold 129).
constexpr int32_t kVersionRoe = 4, kVersionAb = 5, kVersionSod = 6;
constexpr size_t kLegacyCrossoverArtifacts = 129;
// ScenarioStruct's keep byte: what the crossover heroes carry over.
constexpr int kRetainXp = 1 << 0, kRetainPrimary = 1 << 1, kRetainSecondary = 1 << 2, kRetainSpellbook = 1 << 3,
              kRetainArtifacts = 1 << 4;
constexpr int32_t kLastPlayer = game::kPlayerCount - 1;

// Reads exactly n bytes (false: a short read or an error: the original's local keeps stack garbage).
bool Get(map::MapFile& f, void* p, int n) { return f.Read(p, n) == n; }
template <class T>
bool GetValue(map::MapFile& f, T& v) {
    return Get(f, &v, int(sizeof v));
}

bool GetString(map::MapFile& f, std::string& s) {
    // readLengthPrefixedString does not check its reads: a short read is refused here.
    struct Counting : map::MapFile {
        map::MapFile& in;
        bool shortRead = false;
        explicit Counting(map::MapFile& f) : in(f) {}
        int Read(void* buf, int n) override {
            const int r = in.Read(buf, n);
            if (r != n) shortRead = true;
            return r;
        }
    } c(f);
    return map::ReadLengthPrefixedString(c, s) && !c.shortRead;
}

bool ReadMapText(map::MapFile& f, std::optional<MapText>& out) {
    uint8_t present = 0;
    if (!GetValue(f, present)) return false;
    if (!present) {
        out.reset();
        return true;
    }
    MapText t;
    uint8_t video = 0, audio = 0;
    if (!GetValue(f, video) || !GetValue(f, audio)) return false;
    t.video = video;
    t.audio = audio;
    if (!GetString(f, t.subtitles)) return false;
    out = std::move(t);
    return true;
}

// readPackedBits<N>: (N + 7) / 8 bytes, bit i in byte i / 8 at bit i % 8.
template <size_t N>
bool GetBits(map::MapFile& f, std::bitset<N>& out) {
    uint8_t packed[(N + 7) / 8];
    if (!Get(f, packed, int(sizeof packed))) return false;
    for (size_t i = 0; i < N; ++i) out[i] = (packed[i >> 3] >> (i & 7)) & 1;
    return true;
}

// The bonus readers (TCampaign*Bonus::read, vtable slot of each class). The original does not check its reads (a short
// read keeps a stack local's garbage): every reader here refuses one instead.

// TCampaignSpellBonus::read GOG 0x484050 (the spell scroll bonus derives from it and shares it): the hero selector
// (signed word), the spell (unsigned byte).
bool ReadSpellBonus(map::MapFile& f, Bonus& b) {
    int16_t hero = 0;
    uint8_t spell = 0;
    if (!GetValue(f, hero) || !GetValue(f, spell)) return false;
    b.hero = hero;
    b.value = spell;
    return true;
}

// TCampaignCreatureBonus::read GOG 0x4844f0: hero (signed word), creature (signed word), count (unsigned word).
bool ReadCreatureBonus(map::MapFile& f, Bonus& b) {
    int16_t hero = 0, creature = 0;
    uint16_t count = 0;
    if (!GetValue(f, hero) || !GetValue(f, creature) || !GetValue(f, count)) return false;
    b.hero = hero;
    b.value = creature;
    b.amount = count;
    return true;
}

// TCampaignBuildingBonus::read GOG 0x4845f0: the .h3m building number (unsigned byte); m_town stays as the heap had
// it until setTown.
bool ReadBuildingBonus(map::MapFile& f, Bonus& b) {
    uint8_t building = 0;
    if (!GetValue(f, building)) return false;
    b.value = building;
    return true;
}

// TCampaignArtifactBonus::read GOG 0x4848a0: hero, artifact (signed words).
bool ReadArtifactBonus(map::MapFile& f, Bonus& b) {
    int16_t hero = 0, artifact = 0;
    if (!GetValue(f, hero) || !GetValue(f, artifact)) return false;
    b.hero = hero;
    b.value = artifact;
    return true;
}

// TCampaignPrimarySkillBonus::read GOG 0x484bf0: hero (signed word), the four deltas (signed bytes).
bool ReadPrimarySkillBonus(map::MapFile& f, Bonus& b) {
    int16_t hero = 0;
    if (!GetValue(f, hero) || !Get(f, b.skills.data(), 4)) return false;
    b.hero = hero;
    return true;
}

// TCampaignSecondarySkillBonus::read GOG 0x484cf0: hero (signed word), skill and level (unsigned bytes).
bool ReadSecondarySkillBonus(map::MapFile& f, Bonus& b) {
    int16_t hero = 0;
    uint8_t skill = 0, level = 0;
    if (!GetValue(f, hero) || !GetValue(f, skill) || !GetValue(f, level)) return false;
    b.hero = hero;
    b.value = skill;
    b.amount = level;
    return true;
}

// TCampaignResourceBonus::read GOG 0x484f00: the resource (signed byte: -3 wood and ore, -2 the rare ones), the
// amount (int).
bool ReadResourceBonus(map::MapFile& f, Bonus& b) {
    int8_t resource = 0;
    int32_t amount = 0;
    if (!GetValue(f, resource) || !GetValue(f, amount)) return false;
    b.value = resource;
    b.amount = amount;
    return true;
}

// The bonus object TCampaignStartBonusOption::read creates by its type, then its read (a virtual call).
bool ReadBonus(map::MapFile& f, Bonus& b) {
    switch (b.type) {
    case kBonusSpell:
    case kBonusSpellScroll: return ReadSpellBonus(f, b);
    case kBonusCreature: return ReadCreatureBonus(f, b);
    case kBonusBuilding: return ReadBuildingBonus(f, b);
    case kBonusArtifact: return ReadArtifactBonus(f, b);
    case kBonusPrimarySkill: return ReadPrimarySkillBonus(f, b);
    case kBonusSecondarySkill: return ReadSecondarySkillBonus(f, b);
    case kBonusResource: return ReadResourceBonus(f, b);
    default: return false;  // the bonus pointer is left uninitialized and called
    }
}

// TCampaignStartBonusOption::read GOG 0x485190 (with the other options' reads): the option's data by its type.
bool ReadStartOption(map::MapFile& f, StartOption& o) {
    switch (o.type) {
    case kStartOptionBonus: {  // TCampaignStartBonusOption::read
        uint8_t player = 0, count = 0;
        if (!GetValue(f, player) || !GetValue(f, count)) return false;
        o.player = player;
        for (int i = 0; i < count; ++i) {
            uint8_t type = 0;
            if (!GetValue(f, type)) return false;
            Bonus b;
            b.type = type;
            if (!ReadBonus(f, b)) return false;
            o.bonuses.push_back(b);
        }
        return true;
    }
    case kStartOptionCrossover: {  // TCampaignStartCrossoverOption::read
        uint8_t count = 0;
        if (!GetValue(f, count)) return false;
        for (int i = 0; i < count; ++i) {
            int8_t player = 0, scenario = 0;
            if (!GetValue(f, player) || !GetValue(f, scenario)) return false;
            o.crossovers.emplace_back(player, scenario);
        }
        return true;
    }
    case kStartOptionHero: {  // TCampaignStartHeroOption::read: a signed count
        int8_t count = 0;
        if (!GetValue(f, count)) return false;
        if (count < 0) return false;  // while (count--) from a negative count
        o.heroes.clear();
        for (int i = 0; i < count; ++i) {
            int8_t player = 0;
            int16_t hero = 0;
            if (!GetValue(f, player) || !GetValue(f, hero)) return false;
            o.heroes.emplace_back(player, hero);
        }
        return true;
    }
    default:
        return true;  // no option object
    }
}

// TStreamBufFile (vftable 0x63dacc, 8 bytes): the TAbstractFile view of a streambuf; loadMapHeader and startScenario
// read a scenario's map through it. The inflater (TGzInflateBuf over the file) stands for the streambuf. Its write
// slot (0x483f30, sputn) is never used on these read-only inflaters (re/audit/not_planned.csv).
class StreamBufFile : public map::MapFile {
public:
    explicit StreamBufFile(map::MapFile& buffer) : buffer_(buffer) {}
    int Read(void* data, int size) override;

private:
    map::MapFile& buffer_;
};

// TStreamBufFile::read GOG 0x483f10: m_buffer->sgetn(data, size).
int StreamBufFile::Read(void* data, int size) { return buffer_.Read(data, size); }

// TCampaignBonus::setTown GOG 0x485d80: the base's slot, kept by every bonus but the building one: nothing.
bool SetBonusTownBase(Bonus&, int32_t) { return true; }

}  // namespace

// TCampaignBuildingBonus::setTown GOG 0x4847e0: m_town = town, m_building = g_eventBuildingIds[town][m_building],
// both indexes unchecked (GF-CAMP-03): the flat index over the exe's words around the table. false: a word outside
// the exe's initialized data (the .bss, or past the main town types a byte gives; not reproduced).
bool SetBuildingBonusTown(Bonus& b, int32_t town, const CampaignConstants& k) {
    int32_t building = 0;
    if (town >= 0 && town < kTownTypeCount && b.value >= 0 && b.value < kEventBuildingCount) {
        building = k.eventBuildings[size_t(town)][size_t(b.value)];
    } else {
        const int64_t flat = int64_t(town) * kEventBuildingCount + b.value - kEventBuildingFlatFirst;
        if (flat < 0 || uint64_t(flat) >= k.eventBuildingsFlat.size()) return false;
        building = k.eventBuildingsFlat[size_t(flat)];
    }
    b.town = town;
    b.value = building;
    return true;
}

namespace {

// TCampaignStartBonusOption::setTown GOG 0x4853c0: every bonus's setTown (virtual) with the main town type of the
// option's player slot in the map header. false: not reproduced (a player past the 8 slots, the building table).
bool SetStartOptionTown(StartOption& o, const map::MapHeader& h, const CampaignConstants& k) {
    // The slot array read past 8 (the header's containers, the game object after it): the value only matters to a
    // building bonus (the others' setTown does nothing), so only an option with one is refused (GF-CAMP-10).
    const bool building = std::any_of(o.bonuses.begin(), o.bonuses.end(), [](const Bonus& b) { return b.type == kBonusBuilding; });
    if (o.player < 0 || o.player > kLastPlayer) return !building;
    const int32_t town = h.I32(map::kSlotOffset + map::kSlotSize * size_t(o.player) + 0x10);
    for (Bonus& b : o.bonuses) {
        const bool ok = b.type == kBonusBuilding ? SetBuildingBonusTown(b, town, k) : SetBonusTownBase(b, town);
        if (!ok) return false;
    }
    return true;
}

// The header block's reads in CampaignHeaderStruct::load GOG 0x488880 (version, region map, name, description,
// variable difficulty, music, the scenario records). false: not reproduced; a version below 4 sets the file error.
// by design: ResourceManager::PointToBitmapResource GOG 0x55cfe0, GetBitmapResourceSize GOG 0x55d070 and
// ReadFromBitmapResource GOG 0x55d0d0 (load's LOD source when maps\ has no file) are App::CampaignFile's, which hands
// the bytes in (LoadCampaign's `file`).
bool ReadCampaignHeader(map::MapFile& f, const LoadContext& ctx, Campaign& c) {
    if (!GetValue(f, c.version)) return false;
    if (c.version < kVersionRoe) {
        // Inlined here: freeData GOG 0x4887e0 (memory only: the stream and the bytes are the caller's vector)
        c.fileError = kFileVersionUnsupported;
        return true;
    }
    uint8_t region = 0;
    if (!GetValue(f, region)) return false;
    c.regionMap = region;
    if (!GetString(f, c.name)) return false;
    if (c.name.empty()) c.name = ctx.unnamedText;
    if (!GetString(f, c.description)) return false;
    int8_t variable = 0;
    if (!GetValue(f, variable)) return false;
    c.variableDifficulty = variable != 0;
    if (c.version < kVersionAb) {
        c.music = 0x25;
    } else {
        int8_t music = 0;
        if (!GetValue(f, music)) return false;
        c.music = music;
    }
    // g_campaignMapTraits[byte].m_numRegions, unchecked: a byte of 21..255 reads the .data words after the table (in
    // 3.2 file names: counts of 120 or above 10^9), and readScenario's prerequisite read of (n + 7) / 8 bytes into a
    // 4-byte int then overruns the stack (ReadScenario's refusal) - GF-CAMP-02.
    const int32_t n = ctx.constants->numRegions[size_t(c.regionMap)];
    for (int32_t i = 0; i < n; ++i) {
        Scenario s;
        if (!ReadScenario(f, n, c.version, s)) return false;
        c.scenarios.push_back(std::move(s));
    }
    return true;
}

}  // namespace

CampaignExeData CampaignExeData::Rus() {
    CampaignExeData d;
    d.mapTraits = 0x662558;
    d.eventBuildings = 0x687930;
    return d;
}

// TCampaignBonus::~TCampaignBonus GOG 0x485370: the abstract bonus's destructor, nothing to free (each derived class
// keeps it).
Bonus::~Bonus() {}

// TCampaignStartHeroOption::TCampaignStartHeroOption GOG 0x4883d0: the base and an empty choice list (the bonus and
// crossover options' constructors are expanded into ScenarioStruct::read).
StartOption::StartOption() {}

// TCampaignStartBonusOption::~TCampaignStartBonusOption GOG 0x4850a0 (every bonus deleted through its virtual
// destructor, then the vector) and TCampaignStartOption::~TCampaignStartOption GOG 0x484f40 (the base: nothing). The
// lists own their elements here.
StartOption::~StartOption() {}

// ScenarioStruct::ScenarioStruct GOG 0x485f50: no prologue, epilogue or start option, the crossover hero counts 0
// (the strings, vectors and bitsets constructed empty).
Scenario::Scenario() {}

// ScenarioStruct::~ScenarioStruct GOG 0x485fe0: the prologue, the epilogue and the start option deleted (owned by
// value here), then the members.
Scenario::~Scenario() {}

// CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0 (file name): no data or stream, the file error OK. The
// file's bytes are the caller's (LoadCampaign takes them).
Campaign::Campaign() {}

// CampaignHeaderStruct::~CampaignHeaderStruct GOG 0x4886a0: clearScenarios (every ScenarioStruct deleted), then the
// members.
// not ported: freeData GOG 0x4887e0 — memory only (the file's bytes are the caller's vector).
// Inlined here: FUN_0054cdb0 GOG 0x54cdb0 (the scenario vector's teardown: std::vector).
Campaign::~Campaign() {
    // Inlined here: clearScenarios' ScenarioStruct::~ScenarioStruct GOG 0x485fe0 for each (Scenario::~Scenario, run by
    // the vector's clear).
    scenarios.clear();
}

int32_t NumMaps(const Campaign& c) {
    int32_t numMaps = 0;
    for (const Scenario& s : c.scenarios)
        if (s.HasMap()) ++numMaps;
    return numMaps;
}

bool LoadCampaignConstants(const res::ExeImage& exe, const CampaignExeData& d, CampaignConstants& out) {
    for (int i = 0; i < kRegionByteCount; ++i) {
        const uint8_t* p = exe.At(d.mapTraits + uint32_t(i) * 0x10 + 8, 4);
        if (!p) return false;
        std::memcpy(&out.numRegions[size_t(i)], p, 4);
    }
    const uint8_t* e = exe.At(d.eventBuildings, sizeof out.eventBuildings);
    if (!e) return false;
    std::memcpy(out.eventBuildings.data(), e, sizeof out.eventBuildings);
    out.eventBuildingsFlat.clear();
    for (int32_t i = kEventBuildingFlatFirst; i <= kEventBuildingFlatLast; ++i) {
        constexpr int32_t kWord = int32_t(sizeof(int32_t));
        const uint8_t* w = exe.At(d.eventBuildings + uint32_t(i * kWord), kWord);
        if (!w) break;
        int32_t v = 0;
        std::memcpy(&v, w, kWord);
        out.eventBuildingsFlat.push_back(v);
    }
    return true;
}

// TCampaignBrief::ScenarioStruct::read GOG 0x487e40: one scenario record (false: a short read or an overrun).
bool ReadScenario(map::MapFile& f, int32_t numScenarios, int32_t version, Scenario& s) {
    if (!GetString(f, s.name)) return false;
    if (!GetValue(f, s.mapDataSize)) return false;
    // The prerequisites: (n + 7) / 8 bytes into a zeroed int (more than 4 bytes overrun the stack).
    const int bytes = (numScenarios + 7) / 8;
    if (bytes > 4) return false;
    uint32_t bits = 0;
    if (bytes > 0 && !Get(f, &bits, bytes)) return false;
    for (int i = 0; i < numScenarios; ++i) s.prerequisites.push_back(uint8_t((bits & (1u << i)) != 0));
    uint8_t color = 0, difficulty = 0;
    if (!GetValue(f, color) || !GetValue(f, difficulty)) return false;
    s.regionColor = int8_t(color);
    s.difficulty = int8_t(difficulty);
    if (!GetString(f, s.regionDesc)) return false;
    if (!ReadMapText(f, s.prologue) || !ReadMapText(f, s.epilogue)) return false;
    uint8_t keep = 0;
    if (!GetValue(f, keep)) return false;
    s.retainXp = keep & kRetainXp;
    s.retainPrimary = (keep & kRetainPrimary) != 0;
    s.retainSecondary = (keep & kRetainSecondary) != 0;
    s.retainSpellbook = (keep & kRetainSpellbook) != 0;
    s.retainArtifacts = (keep & kRetainArtifacts) != 0;
    if (!GetBits(f, s.crossoverCreatures)) return false;
    if (version >= kVersionSod) {
        if (!GetBits(f, s.crossoverArtifacts)) return false;
    } else {
        std::bitset<kLegacyCrossoverArtifacts> legacy;
        if (!GetBits(f, legacy)) return false;
        for (size_t i = 0; i < legacy.size(); ++i) s.crossoverArtifacts[i] = legacy[i];
    }
    uint8_t type = 0;
    if (!GetValue(f, type)) return false;
    // Inlined here: TCampaignStartHeroOption::TCampaignStartHeroOption GOG 0x4883d0 (StartOption's initializers)
    s.options = StartOption{};
    s.options.type = type >= kStartOptionBonus && type <= kStartOptionHero ? type : 0;
    return ReadStartOption(f, s.options);
}

std::optional<Campaign> LoadCampaign(const std::vector<uint8_t>& file, const LoadContext& ctx) {
    if (!ctx.constants) return std::nullopt;
    Campaign c;
    // The header block through TGzInflateBuf over the file stream (gzip, or the raw bytes when it is not) and the
    // TStreamBufFile view of it; the inflater's destructor leaves the stream where the maps start.
    std::optional<size_t> memberEnd;
    {
        GzInflateBuf inflater(file.data(), file.size());
        StreamBufFile f(inflater);
        if (!ReadCampaignHeader(f, ctx, c)) return std::nullopt;
        if (c.fileError != kFileOk) return c;
        if (inflater.Refused()) return std::nullopt;
        memberEnd = inflater.SourcePosition();
    }
    if (!memberEnd) return std::nullopt;
    const int32_t n = int32_t(c.scenarios.size());
    int64_t mapOffset = int64_t(*memberEnd);
    map::MapHeader mapHeader;  // one header for every scenario, as the original's local (not the game's: GF-IO-15)
    for (int32_t i = 0; i < n; ++i) {
        Scenario& s = c.scenarios[size_t(i)];
        s.offset = int32_t(mapOffset);
        if (!s.HasMap()) continue;
        mapOffset += s.mapDataSize;
        // loadMapHeader GOG 0x487d30: the stream sought to the offset, a new inflater there (gzip or raw bytes),
        // NewSMapHeader::read(file, which). Its result is ignored (0x488d7b, DI-Q8-5): a header that fails to read
        // (cut short, a version the reader rejects) stays as far as it was read, the earlier scenario's fields past
        // that point. Refused only where the read does not return normally: the inflater's TDataError (a seek past
        // the file's end throws it from GOG 0x4d61db, uncaught: the game ends), the header's unsafe reads.
        if (s.offset < 0 || size_t(s.offset) > file.size()) return std::nullopt;
        GzInflateBuf inflater(file.data() + s.offset, file.size() - size_t(s.offset));
        StreamBufFile m(inflater);
        map::HeaderReadContext hc = ctx.header;
        hc.campaignMapArg = i;
        const int read = map::ReadMapHeader(m, mapHeader, hc);
        if (read == map::kHeaderRefused || read == map::kHeaderRefusedUnsafe || inflater.Refused()) return std::nullopt;
        // applyCampaignMapHeader: the options' towns, the placeholders, the crossover hero counts.
        // getStartOptions()->setTown(&mapHeader) is a virtual call on m_options, NULL for an option type 0 or above 3
        // (ScenarioStruct::read's default arm): the original faults there (GF-CAMP-01).
        if (s.options.type == kStartOptionNone) return std::nullopt;
        if (s.options.type == kStartOptionBonus && !SetStartOptionTown(s.options, mapHeader, *ctx.constants)) return std::nullopt;
        s.placeholders = mapHeader.placeholders;
        for (size_t p = 0; p < game::kPlayerCount; ++p)
            s.crossoverHeroCount[p] = mapHeader.I32(map::kSlotOffset + map::kSlotSize * p + 0x30);
    }
    return c;
}

}  // namespace h3::campaign
