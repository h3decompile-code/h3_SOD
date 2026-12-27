// Diff tests of campaign files (h3/campaign/campaign_file): every .h3c in the bitmap LODs loaded by the image's
// CampaignHeaderStruct::load (the maps directory is not found, so it reads the LOD resource) and by ours, the whole
// header, scenario records and map header application compared; then ScenarioStruct::read on synthetic records
// (every bonus type, every start option, the version 5 artifact plane, short records), compared field by field.
#include <direct.h>

#include <filesystem>
#include <functional>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/res/gzip_writer.h"
#include "h3/adv/new_week.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/campaign/campaign_bonus.h"
#include "h3/campaign/campaign_place.h"
#include "h3/campaign/campaign_start.h"
#include "h3/campaign/campaign_file.h"
#include "h3/campaign/score.h"
#include "h3/core/crt.h"
#include "h3/play/game_state.h"
#include "h3/campaign/campaign_state.h"
#include "h3/res/exe_image.h"
#include "h3/res/inflate.h"
#include "h3/ui/menu/high_scores.h"
#include "test.h"
#include "difftest/leak_trace.h"

// After the game's headers: windows.h defines DialogBox.
#include <windows.h>

using namespace h3::campaign;
using h3mtest::MapStand;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {

namespace cp {
constexpr ref::Addr kNew = {0x617492, 0x616532};          // cdecl operator new(size)
constexpr ref::Addr kHeaderCtor = {0x488110, 0x488730};   // thiscall CampaignHeaderStruct(const char* name)
constexpr ref::Addr kLoad = {0x4883c0, 0x4889e0};         // thiscall CampaignHeaderStruct::load() -> bool
constexpr ref::Addr kFreeData = {0x488320, 0};            // thiscall CampaignHeaderStruct::freeData(): the stream
constexpr ref::Addr kHeaderDtor = {0x4881e0, 0};          // thiscall ~CampaignHeaderStruct(): the scenarios
constexpr ref::Addr kFree = {0x619bb0, 0x6195e0};         // cdecl free(p)
constexpr ref::Addr kScenarioCtor = {0x485a70, 0x4860c0}; // thiscall ScenarioStruct()
constexpr ref::Addr kScenarioRead = {0x487980, 0x487fa0}; // thiscall ScenarioStruct::read(file, n, version)
}  // namespace cp

// A stand block of the image's heap, given back after the test unless the image frees it (leak_trace.h).
uint8_t* ImageAlloc(size_t size) {
    uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(cp::kNew, unsigned(size)));
    std::memset(p, 0, size);
    leaktrace::Track(p);
    return p;
}

// The image's campaign headers the tests construct: after each test their data (the file stream and its bytes) and
// scenarios are freed and the header destroyed (each loaded campaign kept megabytes in the image's heap before).
std::vector<uint8_t*> g_headers;
void HeaderCtor(uint8_t* h, const char* name) {
    ref::CallThis<void>(cp::kHeaderCtor, h, name);
    g_headers.push_back(h);
}
void DestroyHeaders() {
    for (uint8_t* h : g_headers) {
        ref::CallThis<void>(cp::kFreeData, h);
        ref::CallThis<void>(cp::kHeaderDtor, h);
        ref::CallCdecl<void>(cp::kFree, h);
    }
    g_headers.clear();
}
// Registered before main() chains its own after-test checks: it runs first, before the stand blocks are given back.
const bool g_headersAfterTest = [] {
    auto before = test::AfterTest();
    test::AfterTest() = [before](const char* name) {
        if (before) before(name);
        DestroyHeaders();
    };
    return true;
}();

int32_t I32(const uint8_t* p) { return int32_t(U32At(p)); }
std::string S(long long v) { return std::to_string(v); }
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

// The image's bonus classes by vftable (learned from a record holding every type).
std::map<uint32_t, int32_t> g_bonusTypes;

// A VC6 vector's elements (+4 first, +8 last).
const uint8_t* VecFirst(const uint8_t* v) { return Ptr(v + 4); }
size_t VecBytes(const uint8_t* v) { return size_t(U32At(v + 8) - U32At(v + 4)); }

std::string CompareText(const uint8_t* t, const std::optional<MapText>& o, const char* what) {
    if (!t != !o) return std::string(what) + " presence ";
    if (!t) return "";
    if (I32(t) != o->video || I32(t + 4) != o->audio || VcStr(t + 8) != o->subtitles) return std::string(what) + " ";
    return "";
}

// ScenarioStruct: +0 name, +0x10 offset, +0x14 map data size, +0x18 prerequisites (vector<u8>), +0x28 region text,
// +0x38 colour, +0x39 difficulty, +0x3c / +0x40 prologue / epilogue, +0x44.. the five keep flags, +0x4c the crossover
// hero counts [8], +0x6c the placeholders (vector<int>), +0x7c bitset<145>, +0x90 bitset<144>, +0xa4 the start option.
std::string CompareScenario(const uint8_t* s, const Scenario& o, bool withMap) {
    std::string d;
    if (VcStr(s) != o.name) d += "name ";
    if (withMap && I32(s + 0x10) != o.offset) d += "offset " + S(I32(s + 0x10)) + "/" + S(o.offset) + " ";
    if (I32(s + 0x14) != o.mapDataSize) d += "size ";
    const size_t np = VecBytes(s + 0x18);
    if (np != o.prerequisites.size() ||
        (np && std::memcmp(VecFirst(s + 0x18), o.prerequisites.data(), np) != 0))
        d += "prerequisites ";
    if (VcStr(s + 0x28) != o.regionDesc) d += "region text ";
    if (int8_t(s[0x38]) != o.regionColor || int8_t(s[0x39]) != o.difficulty) d += "colour/difficulty ";
    d += CompareText(Ptr(s + 0x3c), o.prologue, "prologue");
    d += CompareText(Ptr(s + 0x40), o.epilogue, "epilogue");
    const bool keep[5] = {o.retainXp, o.retainPrimary, o.retainSecondary, o.retainSpellbook, o.retainArtifacts};
    for (int k = 0; k < 5; ++k)
        if ((s[0x44 + k] != 0) != keep[k]) d += "keep" + S(k) + " ";
    if (withMap) {
        for (int p = 0; p < 8; ++p)
            if (I32(s + 0x4c + 4 * p) != o.crossoverHeroCount[size_t(p)]) d += "crossover count" + S(p) + " ";
        const size_t nh = VecBytes(s + 0x6c) / 4;
        if (nh != o.placeholders.size() ||
            (nh && std::memcmp(VecFirst(s + 0x6c), o.placeholders.data(), nh * 4) != 0))
            d += "placeholders ";
    }
    for (int i = 0; i < kCrossoverCreatures; ++i)
        if (((U32At(s + 0x7c + 4 * (i / 32)) >> (i % 32)) & 1) != uint32_t(o.crossoverCreatures[size_t(i)])) {
            d += "creatures ";
            break;
        }
    for (int i = 0; i < kCrossoverArtifacts; ++i)
        if (((U32At(s + 0x90 + 4 * (i / 32)) >> (i % 32)) & 1) != uint32_t(o.crossoverArtifacts[size_t(i)])) {
            d += "artifacts ";
            break;
        }
    const uint8_t* opt = Ptr(s + 0xa4);
    if (!opt != (o.options.type == 0)) return d + "option presence ";
    if (!opt) return d;
    switch (o.options.type) {
    case 1: {  // +4 player, +8 vector<TCampaignBonus*>
        if (I32(opt + 4) != o.options.player) d += "player ";
        const size_t n = VecBytes(opt + 8) / 4;
        if (n != o.options.bonuses.size()) return d + "bonus count ";
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* b = Ptr(VecFirst(opt + 8) + 4 * i);
            const Bonus& ob = o.options.bonuses[i];
            const auto t = g_bonusTypes.find(U32At(b));
            if (t == g_bonusTypes.end() || t->second != ob.type) {
                d += "bonus type ";
                continue;
            }
            bool same = true;
            switch (ob.type) {
            case kBonusSpell: case kBonusSpellScroll: case kBonusArtifact:
                same = I32(b + 4) == ob.hero && I32(b + 8) == ob.value;
                break;
            case kBonusCreature:
                same = I32(b + 4) == ob.hero && I32(b + 8) == ob.value && I32(b + 0xc) == ob.amount;
                break;
            case kBonusBuilding:
                // m_town is left as the heap had it until setTown (the map header's application).
                same = (!withMap || I32(b + 4) == ob.town) && I32(b + 8) == ob.value;
                break;
            case kBonusPrimarySkill:
                same = I32(b + 4) == ob.hero && std::memcmp(b + 8, ob.skills.data(), 4) == 0;
                break;
            case kBonusSecondarySkill:
                same = I32(b + 4) == ob.hero && I32(b + 8) == ob.value && I32(b + 0xc) == ob.amount;
                break;
            case kBonusResource:
                same = I32(b + 4) == ob.value && I32(b + 8) == ob.amount;
                break;
            }
            if (!same) d += "bonus" + S((long long)i) + " ";
        }
        break;
    }
    case 2: {  // +4 vector<{i8 player, i8 scenario}>
        const size_t n = VecBytes(opt + 4) / 2;
        if (n != o.options.crossovers.size()) return d + "crossover count ";
        for (size_t i = 0; i < n; ++i)
            if (int8_t(VecFirst(opt + 4)[2 * i]) != o.options.crossovers[i].first ||
                int8_t(VecFirst(opt + 4)[2 * i + 1]) != o.options.crossovers[i].second)
                d += "crossover" + S((long long)i) + " ";
        break;
    }
    case 3: {  // +4 vector<{int player, int hero}>
        const size_t n = VecBytes(opt + 4) / 8;
        if (n != o.options.heroes.size()) return d + "hero count ";
        for (size_t i = 0; i < n; ++i)
            if (I32(VecFirst(opt + 4) + 8 * i) != o.options.heroes[i].first ||
                I32(VecFirst(opt + 4) + 8 * i + 4) != o.options.heroes[i].second)
                d += "hero" + S((long long)i) + " ";
        break;
    }
    }
    return d;
}

// A synthetic scenario record.
struct Writer {
    std::vector<uint8_t> b;
    void U8(int v) { b.push_back(uint8_t(v)); }
    void U16(int v) { U8(v & 0xff); U8((v >> 8) & 0xff); }
    void U32(uint32_t v) { for (int k = 0; k < 4; ++k) U8(int((v >> (8 * k)) & 0xff)); }
    void Str(const std::string& s) { U32(uint32_t(s.size())); b.insert(b.end(), s.begin(), s.end()); }
};

std::vector<uint8_t> RandomScenario(std::mt19937& r, int numScenarios, int version, bool everyBonus) {
    Writer w;
    w.Str(r() % 4 ? "Scenario " + S((long long)(r() % 100)) : std::string());
    w.U32(r() % 4 ? r() % 100000 : 0);
    for (int k = 0; k < (numScenarios + 7) / 8; ++k) w.U8(int(r() & 0xff));
    w.U8(int(r() % 256));
    w.U8(int(r() % 256));
    w.Str(std::string(r() % 700, char('a' + r() % 26)));  // past one 512-byte chunk now and then
    for (int t = 0; t < 2; ++t) {
        const bool present = r() % 2;
        w.U8(present ? int(1 + r() % 3) : 0);
        if (present) {
            w.U8(int(r() % 256));
            w.U8(int(r() % 256));
            w.Str(std::string(r() % 40, 'x'));
        }
    }
    w.U8(int(r() % 256));
    for (int k = 0; k < 19; ++k) w.U8(int(r() & 0xff));
    for (int k = 0; k < (version >= 6 ? 18 : 17); ++k) w.U8(int(r() & 0xff));
    const int type = everyBonus ? 1 : int(r() % 5);
    w.U8(type);
    if (type == 1) {
        w.U8(int(r() % 8));
        const int n = everyBonus ? 8 : int(r() % 5);
        w.U8(n);
        for (int i = 0; i < n; ++i) {
            const int bt = everyBonus ? i : int(r() % 8);
            w.U8(bt);
            switch (bt) {
            case 0: case 4: w.U16(int(r() % 200) - 3); w.U8(int(r() % 256)); break;
            case 1: w.U16(int(r() % 200) - 3); w.U16(int(r() % 200)); w.U16(int(r() % 65536)); break;
            case 2: w.U8(int(r() % 41)); break;
            case 3: w.U16(int(r() % 200) - 3); w.U16(int(r() % 200)); break;
            case 5: w.U16(int(r() % 200) - 3); for (int k = 0; k < 4; ++k) w.U8(int(r() % 256)); break;
            case 6: w.U16(int(r() % 200) - 3); w.U8(int(r() % 28)); w.U8(int(r() % 4)); break;
            case 7: w.U8(int(r() % 10) - 3); w.U32(r()); break;
            }
        }
    } else if (type == 2) {
        const int n = int(r() % 6);
        w.U8(n);
        for (int i = 0; i < n; ++i) { w.U8(int(r() % 256)); w.U8(int(r() % 256)); }
    } else if (type == 3) {
        const int n = int(r() % 6);
        w.U8(n);
        for (int i = 0; i < n; ++i) { w.U8(int(r() % 256)); w.U16(int(r() % 65536)); }
    }
    return w.b;
}

}  // namespace

// The bonus classes' vftables (g_bonusTypes): one record with every bonus type, read by the image.
static void InitBonusTypes() {
    if (g_bonusTypes.size() == 8) return;
    std::mt19937 r(5);
    const std::vector<uint8_t> bytes = RandomScenario(r, 3, 6, true);
    uint8_t* s = ImageAlloc(0x100);
    ref::CallThis<void>(cp::kScenarioCtor, s);
    h3::map::MemoryMapFile f(bytes);
    ref::CallThis<void>(cp::kScenarioRead, s, static_cast<h3::map::MapFile*>(&f), 3, 6);
    const uint8_t* opt = Ptr(s + 0xa4);
    for (size_t i = 0; opt && i < VecBytes(opt + 8) / 4 && i < 8; ++i)
        g_bonusTypes[U32At(Ptr(VecFirst(opt + 8) + 4 * i))] = int32_t(i);
}

TEST(Diff_Campaign_Files) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    h3::res::ExeImage exe;
    CampaignConstants k;
    if (!exe.Open(ref::ExePath()) || !LoadCampaignConstants(exe, ref::ExeFor<CampaignExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    CHECK(k.numRegions[1] == 3 && k.numRegions[13] == 8 && k.numRegions[19] == 12);
    // GF-CAMP-02: the counts past the table as the running image holds them (the region byte 21..255).
    {
        int past = 0;
        for (int i = h3::campaign::kCampaignMapCount; i < h3::campaign::kRegionByteCount; ++i) {
            const uint32_t at = ref::ExeFor<CampaignExeData>().mapTraits + uint32_t(i) * 0x10 + 8;
            int32_t live = 0;
            std::memcpy(&live, reinterpret_cast<const void*>(uintptr_t(at)), 4);
            if (live != k.numRegions[size_t(i)] && past++ < 4)
                test::Fail(__FILE__, __LINE__, "region byte " + S(i) + ": count " + S(live) + "/" + S(k.numRegions[size_t(i)]));
        }
        CHECK_EQ(past, 0);
    }

    // The bonus classes' vftables: one record with every bonus type, read by the image.
    InitBonusTypes();
    CHECK_EQ(int(g_bonusTypes.size()), 8);

    LoadContext ctx;
    ctx.constants = &k;
    ctx.header = st.ctx;
    if (st.gen && st.gen->text.Count() > 509) ctx.unnamedText = st.gen->text.Line(509);
    int files = 0, scenarios = 0, maps = 0, bonuses = 0, refused = 0, bad = 0, reloads = 0;
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> bytes;
            if (!lod.Read(int(e), bytes)) continue;
            ++files;
            // The image: the maps directory (relative to the current one) is missing, so load reads the LOD entry;
            // its chdir("..") moves the current directory, which is restored.
            uint8_t* h = ImageAlloc(0x60);
            HeaderCtor(h, name.c_str());
            bool loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
            _chdir(cwd);
            const std::optional<Campaign> ours = LoadCampaign(bytes, ctx);
            if (!ours) {
                ++refused;
                continue;
            }
            // Round 7: two passes - the fresh header, then the same file loaded again into the loaded header (the
            // scenarios it holds are deleted first); both must equal ours.
            for (int pass = 0; pass < 2; ++pass) {
            if (pass == 1) {
                loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
                _chdir(cwd);
                ++reloads;
            }
            // CampaignHeaderStruct: +0 error, +4 file name, +0x14 version, +0x18 region map, +0x1c name, +0x2c text,
            // +0x3c scenarios, +0x54 variable difficulty, +0x58 music.
            std::string d;
            if (loaded != (ours->fileError == kFileOk) || I32(h) != ours->fileError) d += "result ";
            if (I32(h + 0x14) != ours->version || I32(h + 0x18) != ours->regionMap) d += "version/region ";
            if (VcStr(h + 0x1c) != ours->name || VcStr(h + 0x2c) != ours->description) d += "texts ";
            if ((h[0x54] != 0) != ours->variableDifficulty || I32(h + 0x58) != ours->music) d += "difficulty/music ";
            const size_t n = VecBytes(h + 0x3c) / 4;
            if (n != ours->scenarios.size()) {
                d += "scenarios " + S((long long)n) + "/" + S((long long)ours->scenarios.size()) + " ";
            } else {
                for (size_t i = 0; i < n; ++i) {
                    const std::string sd = CompareScenario(Ptr(VecFirst(h + 0x3c) + 4 * i), ours->scenarios[i], true);
                    if (!sd.empty()) d += "scenario" + S((long long)i) + ": " + sd;
                    if (pass) continue;
                    ++scenarios;
                    maps += ours->scenarios[i].HasMap();
                    bonuses += int(ours->scenarios[i].options.bonuses.size());
                }
            }
            if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, name + (pass ? " (loaded again): " : ": ") + d);
            }
        }
    }
    // Round 21: a header named "" (VC6's assign of an empty name leaves the string unallocated: load's two c_str()
    // of the file name take their "" arms, GOG 0x488956 and 0x4889ad). No maps\ file and no LOD entry of that name:
    // the image fails with kFileOpenFailed, as ours does for a file it cannot find (TCampaignBrief: host
    // CampaignFile empty -> kFileOpenFailed).
    {
        uint8_t* h = ImageAlloc(0x60);
        HeaderCtor(h, "");
        const bool loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
        _chdir(cwd);
        if (loaded || I32(h) != kFileOpenFailed)
            test::Fail(__FILE__, __LINE__, "the empty name: loaded " + S(int(loaded)) + ", error " + S(I32(h)));
    }
    _chdir(cwd);
    std::printf("  campaign files %d (scenarios %d, with maps %d, bonuses %d), refused %d; %d loaded again over "
                "themselves\n", files, scenarios, maps, bonuses, refused, reloads);
    CHECK(files > 0);
    CHECK_EQ(bad, 0);

    // ScenarioStruct::read on synthetic records, some cut short.
    std::mt19937 r(31337);
    int records = 0, cut = 0, recRefused = 0, recBad = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        const int numScenarios = int(1 + r() % 12), version = int(4 + r() % 4);
        std::vector<uint8_t> bytes = RandomScenario(r, numScenarios, version, false);
        if (r() % 10 == 0) {
            bytes.resize(r() % bytes.size());
            ++cut;
        }
        h3::map::MemoryMapFile mine(bytes);
        Scenario o;
        if (!ReadScenario(mine, numScenarios, version, o)) {
            ++recRefused;
            continue;
        }
        uint8_t* s = ImageAlloc(0x100);
        ref::CallThis<void>(cp::kScenarioCtor, s);
        h3::map::MemoryMapFile theirs(bytes);
        ref::CallThis<void>(cp::kScenarioRead, s, static_cast<h3::map::MapFile*>(&theirs), numScenarios, version);
        ++records;
        const std::string d = CompareScenario(s, o, false);
        if (!d.empty() && recBad++ < 6) test::Fail(__FILE__, __LINE__, "record " + S(it) + ": " + d);
    }
    std::printf("  scenario records %d (cut short %d), refused %d\n", records, cut, recRefused);
    CHECK_EQ(recBad, 0);
}

// The inflated header member's first scenario with a map: {offset of its start option type byte, end of its options},
// or empty. The header's fields are skipped as ReadCampaignHeader reads them, each record read by ReadScenario.
static std::vector<size_t> StartOptionSpan(const std::vector<uint8_t>& header, const CampaignConstants& k) {
    h3::map::MemoryMapFile f(header);
    int32_t version = 0;
    uint8_t region = 0;
    if (f.Read(&version, 4) != 4 || f.Read(&region, 1) != 1) return {};
    for (int str = 0; str < 2; ++str) {
        uint32_t len = 0;
        if (f.Read(&len, 4) != 4 || len > header.size()) return {};
        f.Seek(f.Position() + len);
    }
    f.Seek(f.Position() + (version >= 5 ? 2 : 1));  // the variable difficulty and the music bytes
    const int32_t n = k.numRegions[region];
    for (int32_t i = 0; i < n; ++i) {
        Scenario s;
        if (!ReadScenario(f, n, version, s)) return {};
        if (!s.HasMap()) continue;
        // The option bytes after the type byte (TCampaignStart*Option::read): a bonus option's player and count and
        // per bonus its type byte and fields; a crossover's count and 2 bytes each; a hero option's count and 3 each.
        size_t optionBytes = 0;
        switch (s.options.type) {
        case kStartOptionBonus: {
            static const int kBonusBytes[8] = {3, 6, 1, 4, 3, 6, 4, 5};
            optionBytes = 2;
            for (const Bonus& b : s.options.bonuses) optionBytes += 1 + size_t(kBonusBytes[b.type & 7]);
            break;
        }
        case kStartOptionCrossover: optionBytes = 1 + 2 * s.options.crossovers.size(); break;
        case kStartOptionHero: optionBytes = 1 + 3 * s.options.heroes.size(); break;
        default: break;
        }
        const size_t end = f.Position();
        return {end - optionBytes - 1, end};
    }
    return {};
}

// The first gzip member's 10-byte header (flags 0) and where its deflate data ends (or nullopt).
static std::optional<size_t> FirstMemberEnd(const std::vector<uint8_t>& f, std::vector<uint8_t>* inflated) {
    if (f.size() < 18 || f[0] != 0x1f || f[1] != 0x8b || f[2] != 8 || f[3] != 0) return std::nullopt;
    std::vector<uint8_t> out(16u << 20);
    size_t len = out.size(), consumed = 0;
    if (h3::res::InflateRaw(out.data(), &len, f.data() + 10, f.size() - 10, &consumed) != h3::res::InflateStatus::Ok)
        return std::nullopt;
    if (inflated) inflated->assign(out.begin(), out.begin() + long(len));
    return 10 + consumed + 8;
}

// TGzInflateBuf (h3/campaign/gz_inflate_buf) through the whole campaign load: every .h3c of the LODs
//   as is - read from a file (a filebuf) instead of the LOD resource (a strstreambuf);
//   flags - the header member's gzip header with FEXTRA, FNAME, FCOMMENT and FHCRC (skipped by the constructor), which
//           also moves the deflate data against the 512-byte windows;
// put into a temporary "maps" folder (load opens maps\<name> before the LOD resource) and loaded by the image and by
// ours, the header, the scenarios and the map headers compared as in Diff_Campaign_Files. The inflater's raw mode (a
// source without the gzip magic) cannot run in the image here: its constructor finds it by a throw it catches itself,
// and the stand cannot run the image's catch handlers (throw_catch.h); Diff_GzInflateBuf_Malformed covers it.
// GF-CAMP-03: TCampaignBuildingBonus::setTown GOG 0x4847e0 with the main town type and the building byte outside the
// 9 x 41 table (g_eventBuildingIds[town][building], both unchecked: the flat index over the exe's words around it).
// The task's grid (town -1, 0, 8, 9, 255 x building 0, 40, 41, 100, 255) and every pair of town -1..9 x building
// 0..255: the image's setTown on a bare object (+4 m_town, +8 m_building) against ours. Ours refuses town 10 and up
// (the .data's live globals there); those are counted.
TEST(Diff_Campaign_BuildingBonusTown) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    h3::res::ExeImage exe;
    CampaignConstants k;
    if (!exe.Open(ref::ExePath()) || !LoadCampaignConstants(exe, ref::ExeFor<CampaignExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    // The image's words over the flat range as the exe file has them while the test runs (what it holds in a fresh
    // process; ours reads the file): an earlier test wrote words before the table (town -1 read 0x90003 there and
    // failed after it). What was there comes back after.
    struct FileWords {
        uint8_t* p = nullptr;
        std::vector<uint8_t> live;
        FileWords(const std::vector<int32_t>& file, uint32_t table) {  // CampaignConstants::eventBuildingsFlat
            const size_t n = file.size() * 4;
            p = reinterpret_cast<uint8_t*>(uintptr_t(table + uint32_t(kEventBuildingFlatFirst * 4)));
            live.assign(p, p + n);
            std::memcpy(p, file.data(), n);
        }
        ~FileWords() {
            if (p) std::memcpy(p, live.data(), live.size());
        }
    } fileWords(k.eventBuildingsFlat, ref::ExeFor<CampaignExeData>().eventBuildings);
    std::vector<std::pair<int32_t, int32_t>> cases;
    for (const int32_t t : {-1, 0, 8, 9, 255})
        for (const int32_t b : {0, 40, 41, 100, 255}) cases.push_back({t, b});
    for (int32_t t = -1; t <= 9; ++t)
        for (int32_t b = 0; b < 256; ++b) cases.push_back({t, b});
    int bad = 0, equal = 0, outside = 0, refused = 0;
    for (const auto& [town, building] : cases) {
        alignas(4) uint8_t obj[12] = {};
        std::memcpy(obj + 8, &building, 4);
        ref::CallThis<void>(0x4847e0u, static_cast<void*>(obj), town);
        int32_t theirTown = 0, theirBuilding = 0;
        std::memcpy(&theirTown, obj + 4, 4);
        std::memcpy(&theirBuilding, obj + 8, 4);
        Bonus b;
        b.type = kBonusBuilding;
        b.value = building;
        if (!SetBuildingBonusTown(b, town, k)) {
            ++refused;
            continue;
        }
        outside += town < 0 || town > 8 || building > 40;
        if (b.town == theirTown && b.value == theirBuilding) {
            ++equal;
        } else if (bad++ < 8) {
            test::Fail(__FILE__, __LINE__, "town " + std::to_string(town) + " building " + std::to_string(building) +
                                               ": image " + std::to_string(theirBuilding) + ", ours " +
                                               std::to_string(b.value));
        }
    }
    std::printf("  %zu cases: %d equal (%d outside the table), %d refused (town 10 and up)\n",
                cases.size(), equal, outside, refused);
    CHECK_EQ(bad, 0);
    CHECK(outside > 0);
}

TEST(Diff_Campaign_Inflater) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (freeData)");
    InitBonusTypes();
    h3::res::ExeImage exe;
    CampaignConstants k;
    if (!exe.Open(ref::ExePath()) || !LoadCampaignConstants(exe, ref::ExeFor<CampaignExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    LoadContext ctx;
    ctx.constants = &k;
    ctx.header = st.ctx;
    if (st.gen && st.gen->text.Count() > 509) ctx.unnamedText = st.gen->text.Line(509);
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::TempName("h3_difftest_campaigns");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "maps", ec);
    int files = 0, compared = 0, refused = 0, bad = 0, regionCases = 0, regionRefused = 0, optionCases = 0,
        optionFaults = 0;
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> orig;
            if (!lod.Read(int(e), orig)) continue;
            std::vector<uint8_t> header;
            const std::optional<size_t> end = FirstMemberEnd(orig, &header);
            if (!end) continue;
            ++files;
            // GF-CAMP-02: the region byte 21, 22, 40, 100, 255 with the versions 4, 5, 6 (the first file): the count
            // from the .data words past g_campaignMapTraits (120 or above 10^9) makes readScenario's prerequisite read
            // overrun its 4-byte int (the original smashes its stack: not run); ours reads the count and refuses there.
            if (regionCases == 0 && header.size() > 5) {
                for (const int rb : {21, 22, 40, 100, 255})
                    for (const int32_t version : {4, 5, 6}) {
                        std::vector<uint8_t> edited = header;
                        std::memcpy(edited.data(), &version, 4);
                        edited[4] = uint8_t(rb);
                        h3::res::GzWriter w;
                        if (!w.OpenMemory("wb") || w.Write(edited.data(), unsigned(edited.size())) != int(edited.size()) ||
                            w.Close() != 0)
                            continue;
                        std::vector<uint8_t> bytes = w.Data();
                        bytes.insert(bytes.end(), orig.begin() + long(*end), orig.end());
                        ++regionCases;
                        const int32_t n = k.numRegions[size_t(rb)];
                        if (n <= 32) {
                            test::Fail(__FILE__, __LINE__, "region byte " + S(rb) + ": count " + S(n) + " fits the int");
                            continue;
                        }
                        if (LoadCampaign(bytes, ctx)) test::Fail(__FILE__, __LINE__, "region byte " + S(rb) + " loaded");
                        else ++regionRefused;
                    }
            }
            // GF-CAMP-01: the first scenario with a map gets the start option type 0 and 4 (its option bytes dropped).
            // ScenarioStruct::read leaves m_options NULL for both; applyCampaignMapHeader's setTown is a virtual call
            // through it (GOG 0x488da0 mov ecx,[esi+0xa4]; 0x488da6 mov eax,[ecx]): the image faults there, ours
            // refuses the file.
            if (optionCases == 0) {
                const std::vector<size_t> at = StartOptionSpan(header, k);
                if (!at.empty()) {
                    for (const int type : {0, 4}) {
                        std::vector<uint8_t> edited(header.begin(), header.begin() + long(at[0]));
                        edited.push_back(uint8_t(type));
                        edited.insert(edited.end(), header.begin() + long(at[1]), header.end());
                        h3::res::GzWriter w;
                        if (!w.OpenMemory("wb") || w.Write(edited.data(), unsigned(edited.size())) != int(edited.size()) ||
                            w.Close() != 0)
                            continue;
                        std::vector<uint8_t> bytes = w.Data();
                        bytes.insert(bytes.end(), orig.begin() + long(*end), orig.end());
                        ++optionCases;
                        const std::string fileName = "o" + S(type) + "_" + name;
                        FILE* fp = std::fopen((dir / "maps" / fileName).string().c_str(), "wb");
                        if (!fp) continue;
                        std::fwrite(bytes.data(), 1, bytes.size(), fp);
                        std::fclose(fp);
                        const bool oursLoaded = LoadCampaign(bytes, ctx).has_value();
                        _chdir(dir.string().c_str());
                        uint8_t* h = ImageAlloc(0x60);
                        HeaderCtor(h, fileName.c_str());
                        const uint32_t fault =
                            throwcatch::CallGuarded([&] { ref::CallThis<uint8_t>(cp::kLoad, h); });
                        const uint32_t faultAt = throwcatch::g_faultAt;
                        _chdir(cwd);
                        const uint32_t expectAt = ref::CurrentBuild() == ref::Build::Gog ? 0x488da6u : 0u;
                        if (!oursLoaded && fault == EXCEPTION_ACCESS_VIOLATION && (!expectAt || faultAt == expectAt))
                            ++optionFaults;
                        else
                            test::Fail(__FILE__, __LINE__, "option type " + S(type) + ": ours loaded " + S(int(oursLoaded)) +
                                                               ", image fault " + S(int(fault)) + " at " + S(int(faultAt)));
                    }
                }
            }
            // Round 9: variants 2 and 3 - the header member written again (h3::res::GzWriter) with the version 3
            // (below 4: file error 2) and 4 (below 5: no music byte, music 0x25), the scenario members as they are.
            for (int variant = 0; variant < 4; ++variant) {
                std::vector<uint8_t> bytes;
                if (variant == 0) {
                    bytes.assign(orig.begin(), orig.begin() + long(*end));
                } else if (variant >= 2) {
                    if (header.size() < 4) continue;
                    std::vector<uint8_t> edited = header;
                    const int32_t version = variant == 2 ? 3 : 4;
                    int32_t original = 0;
                    std::memcpy(&original, edited.data(), 4);
                    std::memcpy(edited.data(), &version, 4);
                    if (variant == 3) {
                        // Below 5 the music byte is not in the file: dropped (after the version, the region byte,
                        // the name, the description and the variable difficulty byte). The scenario records read
                        // alike below 6, so only a version-5 file stays coherent.
                        if (original != 5) continue;
                        size_t at = 5;
                        for (int str = 0; str < 2 && at + 4 <= edited.size(); ++str) {
                            uint32_t len = 0;
                            std::memcpy(&len, edited.data() + at, 4);
                            at += 4 + len;
                        }
                        at += 1;
                        if (at >= edited.size()) continue;
                        edited.erase(edited.begin() + long(at));
                    }
                    h3::res::GzWriter w;
                    if (!w.OpenMemory("wb") || w.Write(edited.data(), unsigned(edited.size())) != int(edited.size()) ||
                        w.Close() != 0)
                        continue;
                    bytes = w.Data();
                } else {
                    const uint8_t gz[] = {0x1f, 0x8b, 8, 0x1e, 0, 0, 0, 0, 0, 0x0b, 3, 0, 'e', 'x', 't', 'n', 'a', 'm',
                                          'e', 0, 'c', 0, 0x12, 0x34};
                    bytes.assign(gz, gz + sizeof gz);
                    bytes.insert(bytes.end(), orig.begin() + 10, orig.begin() + long(*end));
                }
                bytes.insert(bytes.end(), orig.begin() + long(*end), orig.end());
                const std::string fileName = "v" + S(variant) + "_" + name;
                {
                    FILE* fp = std::fopen((dir / "maps" / fileName).string().c_str(), "wb");
                    if (!fp) continue;
                    std::fwrite(bytes.data(), 1, bytes.size(), fp);
                    std::fclose(fp);
                }
                const std::optional<Campaign> ours = LoadCampaign(bytes, ctx);
                if (!ours) {
                    ++refused;
                    continue;
                }
                _chdir(dir.string().c_str());
                uint8_t* h = ImageAlloc(0x60);
                HeaderCtor(h, fileName.c_str());
                const bool loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
                _chdir(cwd);
                ++compared;
                std::string d;
                if (loaded != (ours->fileError == kFileOk) || I32(h) != ours->fileError) d += "result ";
                if (I32(h + 0x14) != ours->version || I32(h + 0x18) != ours->regionMap) d += "version/region ";
                if (VcStr(h + 0x1c) != ours->name || VcStr(h + 0x2c) != ours->description) d += "texts ";
                const size_t n = VecBytes(h + 0x3c) / 4;
                if (n != ours->scenarios.size()) {
                    d += "scenarios " + S((long long)n) + "/" + S((long long)ours->scenarios.size()) + " ";
                } else {
                    for (size_t i = 0; i < n; ++i) {
                        const std::string sd = CompareScenario(Ptr(VecFirst(h + 0x3c) + 4 * i), ours->scenarios[i], true);
                        if (!sd.empty()) d += "scenario" + S((long long)i) + ": " + sd;
                    }
                }
                ref::CallThis<void>(cp::kFreeData, h);  // the file stream closed
                if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, fileName + ": " + d);
            }
        }
    }
    _chdir(cwd);
    std::filesystem::remove_all(dir, ec);
    std::printf("  campaign files %d, variants compared %d, refused %d; region bytes past the table %d (refused at the "
                "prerequisites' overrun %d); start option 0/4 with a map %d (image faults, ours refuses: %d)\n", files,
                compared, refused, regionCases, regionRefused, optionCases, optionFaults);
    CHECK(compared > 0);
    CHECK_EQ(regionCases, 15);
    CHECK_EQ(regionRefused, 15);
    CHECK_EQ(optionCases, 2);
    CHECK_EQ(optionFaults, 2);
    CHECK_EQ(bad, 0);
}

namespace {
namespace sc {
constexpr ref::Addr kLocalPos = {0x4ce6e0, 0x4ce7e0};    // thiscall game::getLocalPlayerGamePos() -> int
constexpr ref::Addr kBaseScore = {0x4f44c0, 0x4f41e0};   // thiscall game::getBaseMapScore() -> short
constexpr ref::Addr kMapScore = {0x4f4540, 0x4f4260};    // thiscall game::getMapScore() -> short
constexpr ref::Addr kMonType = {0x4e9910, 0x4e9620};     // fastcall highScoreManager::getMonType(score, type)
constexpr ref::Addr kCampScore = {0x48ad40, 0x48b340};   // thiscall SCampaign::getScore() -> int
constexpr ref::Addr kTotalTime = {0x48adc0, 0x48b3c0};   // thiscall SCampaign::getTotalTime() -> int
constexpr ref::Addr kProtocol = {0x698a40, 0x697a60};
constexpr ref::Addr kNetLocal = {0x69ccf4, 0x69bd18};
constexpr ref::Addr kLocal = {0x6995a4, 0x6985cc};
constexpr ref::Addr kGrailOwner = {0x69955c, 0x698584};
constexpr ref::Addr kNormalVictory = {0x69956c, 0x698594};
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168;
}  // namespace sc

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
}  // namespace

TEST(Diff_Campaign_Scores) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    h3::res::ExeImage exe;
    ScoreConstants k;
    if (!exe.Open(ref::ExePath()) || !LoadScoreConstants(exe, ref::ExeFor<ScoreExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "score constants");
        return;
    }
    uint8_t* g = st.gameObj.data();
    int32_t* globals[4] = {h3mtest::At<int32_t>(sc::kProtocol), h3mtest::At<int32_t>(sc::kNetLocal),
                           h3mtest::At<int32_t>(sc::kLocal), h3mtest::At<int32_t>(sc::kGrailOwner)};
    uint8_t* normalVictory = h3mtest::At<uint8_t>(sc::kNormalVictory);
    int32_t saved[4];
    for (int i = 0; i < 4; ++i) saved[i] = *globals[i];
    const uint8_t savedVictory = *normalVictory;
    std::mt19937 r(2024);
    int positions = 0, bases = 0, scores = 0, refused = 0, bad = 0;
    for (int it = 0; it < test::Cases(20000); ++it) {
        ScoreGame o;
        o.day = uint16_t(r() % 3 ? 1 + r() % 7 : r());
        o.week = uint16_t(r() % 3 ? 1 + r() % 4 : r());
        o.month = uint16_t(r() % 3 ? 1 + r() % 30 : r());
        o.difficulty = int8_t(r() % 8 ? r() % 5 : r());
        for (int p = 0; p < 8; ++p) {
            o.human[size_t(p)] = uint8_t(r() % 3 == 0);
            o.towns[size_t(p)] = int8_t(r() % 6 ? r() % 48 : r());
        }
        o.netProtocol = int32_t(r() % 5);
        o.netLocalGamePos = int32_t(r() % 12) - 2;
        o.localGamePos = r() % 8 ? int32_t(r() % 8) : int32_t(r() % 12) - 2;
        o.grailOwner = int32_t(r() % 10) - 1;
        o.normalVictory = uint8_t(r() % 2);
        Put32(g + 0x1f63e, uint32_t(o.day) | uint32_t(o.week) << 16);
        std::memcpy(g + 0x1f642, &o.month, 2);
        g[0x1f6d8] = uint8_t(o.difficulty);
        for (int p = 0; p < 8; ++p) {
            g[sc::kPlayers + sc::kPlayerSize * p + 0x3e] = uint8_t(o.towns[size_t(p)]);
            g[sc::kPlayers + sc::kPlayerSize * p + 0xe2] = o.human[size_t(p)];
        }
        *globals[0] = o.netProtocol;
        *globals[1] = o.netLocalGamePos;
        *globals[2] = o.localGamePos;
        *globals[3] = o.grailOwner;
        *normalVictory = o.normalVictory;
        std::string d;
        const int32_t pos = ref::CallThis<int32_t>(sc::kLocalPos, g);
        ++positions;
        if (pos != LocalPlayerGamePos(o)) d += "position " + S(pos) + "/" + S(LocalPlayerGamePos(o)) + " ";
        const std::optional<int16_t> base = BaseMapScore(o);
        const std::optional<int16_t> score = MapScore(o, k);
        if (!base) {
            ++refused;
        } else {
            ++bases;
            const int16_t ib = int16_t(ref::CallThis<int32_t>(sc::kBaseScore, g));
            if (ib != *base) d += "base " + S(ib) + "/" + S(*base) + " ";
            if (!score) {
                ++refused;
            } else {
                ++scores;
                const int16_t is = int16_t(ref::CallThis<int32_t>(sc::kMapScore, g));
                if (is != *score) d += "score " + S(is) + "/" + S(*score) + " ";
            }
        }
        if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "case " + S(it) + ": " + d);
    }
    for (int i = 0; i < 4; ++i) *globals[i] = saved[i];
    *normalVictory = savedVictory;

    // DI-Q7-10: showCongrats' rating (inline there: _ftol(fld float factor[(signed char)difficulty]; fmul 100.0f)) for
    // every difficulty byte, against the factor dwords the image holds in its own memory around the table.
    int ratings = 0;
    {
        const uint32_t table = ref::ExeFor<ScoreExeData>().difficultyFactors;
        CHECK(k.hasDifficultyWindow);
        for (int d = -128; d < 128; ++d) {
            float f = 0;
            std::memcpy(&f, reinterpret_cast<const void*>(uintptr_t(table + 4 * d)), 4);
            const int32_t theirs = h3::Ftol(double(f) * double(100.0f));
            const std::optional<int32_t> ours = DifficultyRating(d, k);
            ++ratings;
            if ((!ours || *ours != theirs) && bad++ < 6)
                test::Fail(__FILE__, __LINE__, "rating of difficulty " + S(d) + ": image " + S(theirs) + ", ours " +
                                                   (ours ? S(*ours) : std::string("refused")));
        }
    }

    // The rating's creature for scenario and campaign scores.
    int types = 0, typeRefused = 0;
    for (int it = 0; it < test::Cases(20000); ++it) {
        const int32_t type = int32_t(r() % 3 == 0 ? r() : r() % 2);
        const int32_t score = it < 1000 ? it * 7 - 50 : int32_t(r() % 3 ? r() % 2000 : r() % 200000) - 100;
        const std::optional<int32_t> ours = MonType(score, type, k);
        if (!ours) {
            ++typeRefused;
            continue;
        }
        ++types;
        const int32_t theirs = ref::CallFast<int32_t>(sc::kMonType, score, type);
        if (theirs != *ours && bad++ < 6)
            test::Fail(__FILE__, __LINE__, "getMonType(" + S(score) + ", " + S(type) + ") " + S(theirs) + "/" + S(*ours));
    }

    // GF-VIC-04 (a): the table's last row is (32767, 13) and the loop compares the score with each row's word
    // sign-extended (movsx), so a score above 32767 (after the / 5 of type 0) runs on past the table through every word
    // of .data and .rsrc until it reads unmapped memory: a fault for every such score. Ours refuses exactly there.
    int typeFaults = 0;
    const int32_t edges[] = {-5, 0, 4, 5, 397, 398, 32767, 32768, 40000, 100000, 163839, 163840, 163844, 163845};
    for (const int32_t score : edges)
        for (int32_t type = 0; type < 2; ++type) {
            const std::optional<int32_t> ours = MonType(score, type, k);
            int32_t theirs = 0;
            const uint32_t fault =
                throwcatch::CallGuarded([&] { theirs = ref::CallFast<int32_t>(sc::kMonType, score, type); });
            if (!ours) {
                if (fault) ++typeFaults;
                else if (bad++ < 6)
                    test::Fail(__FILE__, __LINE__, "getMonType(" + S(score) + ", " + S(type) + ") ran, ours refused");
            } else if ((fault || theirs != *ours) && bad++ < 6) {
                test::Fail(__FILE__, __LINE__, "getMonType(" + S(score) + ", " + S(type) + ") " + S(theirs) + "/" +
                                                   S(*ours) + " fault " + S(fault));
            }
        }
    CHECK_EQ(typeFaults, 10);  // type 1: 32768 and up (7 values); type 0: 163840, 163844, 163845 (/ 5 above 32767)

    // SCampaign::getScore / getTotalTime on random scenario results (+0x5c the vector of 0x14-byte records).
    int campaigns = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        std::vector<ScenarioResult> res(r() % 13);
        for (ScenarioResult& x : res) {
            x.completed = r() % 3 != 0;
            x.days = int32_t(r() % 3 ? r() % 400 : r());
            x.score = int32_t(r() % 4 ? r() % 600 : r() % 2000) - 100;
            x.index = int32_t(r() % 5) - 1;
            x.completeOrder = int32_t(r() % 8);
        }
        uint8_t* c = ImageAlloc(0x7c);
        uint8_t* recs = ImageAlloc(res.size() * 0x14 + 4);
        for (size_t i = 0; i < res.size(); ++i) {
            uint8_t* e = recs + i * 0x14;
            e[0] = uint8_t(res[i].completed);
            Put32(e + 4, uint32_t(res[i].days));
            Put32(e + 8, uint32_t(res[i].score));
            Put32(e + 0xc, uint32_t(res[i].index));
            Put32(e + 0x10, uint32_t(res[i].completeOrder));
        }
        Put32(c + 0x5c + 4, uint32_t(uintptr_t(recs)));
        Put32(c + 0x5c + 8, uint32_t(uintptr_t(recs + res.size() * 0x14)));
        Put32(c + 0x5c + 0xc, uint32_t(uintptr_t(recs + res.size() * 0x14)));
        const int32_t is = ref::CallThis<int32_t>(sc::kCampScore, c), it2 = ref::CallThis<int32_t>(sc::kTotalTime, c);
        ++campaigns;
        if ((is != CampaignScore(res) || it2 != CampaignTotalTime(res)) && bad++ < 6)
            test::Fail(__FILE__, __LINE__, "campaign " + S(it) + ": score " + S(is) + "/" + S(CampaignScore(res)) +
                                               " time " + S(it2) + "/" + S(CampaignTotalTime(res)));
    }
    std::printf("  ratings of difficulty bytes %d (DI-Q7-10)\n", ratings);
    std::printf("  local player %d, base scores %d, map scores %d (refused %d), rating creatures %d (refused %d), "
                "campaign scores %d\n", positions, bases, scores, refused, types, typeRefused, campaigns);
    CHECK_EQ(bad, 0);
}

// GF-VIC-04 (b): HiScore.dat through highScoreManager::open 0x4e90a0 (::read of the file straight into m_highScores at
// manager +0x38: a short file leaves the rest as it was) and writeHighScores (the whole array, padding included: the
// image has no write of its own outside addScoreToHighScore and the Reset handler, so the image's array after open is
// what it writes). Fuzzed files of 14 sizes, random bytes everywhere (the padding +0x52, +0x53, +0x61..+0x63 too), over
// a random earlier table: ours (HighScoresFromBytes, then HighScoresToBytes) against the image's array.
TEST(Diff_Campaign_HighScoreFile) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("the GOG and ENG images");
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    constexpr ref::Addr kOpen = {0x4e9160, 0};  // thiscall highScoreManager::open(int newPriority)
    namespace hs = h3::ui::menu;
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "h3_difftest_hiscore";
    std::filesystem::create_directories(dir / "DATA", ec);
    if (ec) {
        test::Fail(__FILE__, __LINE__, "temp folder");
        return;
    }
    char cwd[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cwd);
    std::mt19937 r(4404);
    const size_t sizes[] = {0, 1, 0x52, 0x53, 0x63, 0x64, 0x65, 0x400, 0x44c, 0x897, 0x898, 0x899, 0x1000, 0x898};
    int bad = 0, cases = 0;
    for (int c = 0; c < test::Cases(56); ++c) {
        const size_t size = sizes[size_t(c) % std::size(sizes)];
        std::vector<uint8_t> file(size);
        for (uint8_t& b : file) b = uint8_t(r() % 4 ? r() : 0);
        hs::HighScoreState before;
        {
            std::array<uint8_t, hs::kHighScoreFileBytes> prior{};
            for (uint8_t& b : prior) b = uint8_t(r());
            hs::HighScoresFromBytes(prior.data(), prior.size(), before);
        }
        const auto priorBytes = hs::HighScoresToBytes(before);
        std::vector<uint8_t> manager(0x900, 0);
        std::memcpy(manager.data() + 0x38, priorBytes.data(), priorBytes.size());
        {
            FILE* f = std::fopen((dir / "DATA" / "HiScore.dat").string().c_str(), "wb");
            if (!f) {
                test::Fail(__FILE__, __LINE__, "write HiScore.dat");
                break;
            }
            if (!file.empty()) std::fwrite(file.data(), 1, file.size(), f);
            std::fclose(f);
        }
        SetCurrentDirectoryA(dir.string().c_str());
        ref::CallThis<int32_t>(kOpen, manager.data(), 0);
        SetCurrentDirectoryA(cwd);
        hs::HighScoreState ours = before;
        hs::HighScoresFromBytes(file.data(), file.size(), ours);
        const auto bytes = hs::HighScoresToBytes(ours);
        ++cases;
        if (std::memcmp(bytes.data(), manager.data() + 0x38, bytes.size()) != 0) {
            size_t at = 0;
            while (bytes[at] == manager[0x38 + at]) ++at;
            if (bad++ < 6)
                test::Fail(__FILE__, __LINE__, "file of " + std::to_string(size) + " bytes: first difference at byte " +
                                                   std::to_string(at));
        }
    }
    std::filesystem::remove_all(dir, ec);
    std::printf("  %d HiScore.dat files\n", cases);
    CHECK_EQ(bad, 0);
}

// GF-VIC-01: showCongrats' base score with the grail's finder from the game state (h3::play::GrailOwner over the
// state's byte, as App::ShowCongrats passes it) against getBaseMapScore with g_grailOwner set as the image sets it:
// the local player and -1 (setupOrigData's, a new game's default through ApplyOrigData) for each difficulty.
TEST(Diff_Campaign_GrailOwnerScore) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    uint8_t* g = st.gameObj.data();
    int32_t* globals[4] = {h3mtest::At<int32_t>(sc::kProtocol), h3mtest::At<int32_t>(sc::kNetLocal),
                           h3mtest::At<int32_t>(sc::kLocal), h3mtest::At<int32_t>(sc::kGrailOwner)};
    int32_t saved[4];
    for (int i = 0; i < 4; ++i) saved[i] = *globals[i];
    const uint8_t savedVictory = *h3mtest::At<uint8_t>(sc::kNormalVictory);
    h3::play::GameState fresh;
    h3::map::OrigData orig;
    orig.grailFinder = -1;  // map::SetupOrigData's (game::setupOrigData: g_grailOwner = -1)
    h3::play::ApplyOrigData(orig, fresh);  // a new game's state
    CHECK_EQ(h3::play::GrailOwner(fresh), -1);
    int cases = 0, bad = 0, withBonus = 0;
    for (int diff = 0; diff < 5; ++diff)
        for (const bool owner : {true, false}) {
            const int32_t local = 2;
            h3::play::GameState gs;
            gs.g69955c = owner ? uint8_t(local) : fresh.g69955c;
            ScoreGame o;
            o.day = 3;
            o.week = 2;
            o.month = 4;
            o.difficulty = int8_t(diff);
            o.human[size_t(local)] = 1;
            o.towns[size_t(local)] = 5;
            o.netProtocol = 0;
            o.netLocalGamePos = local;
            o.localGamePos = local;
            o.normalVictory = 1;
            o.grailOwner = h3::play::GrailOwner(gs);
            Put32(g + 0x1f63e, uint32_t(o.day) | uint32_t(o.week) << 16);
            std::memcpy(g + 0x1f642, &o.month, 2);
            g[0x1f6d8] = uint8_t(o.difficulty);
            for (int p = 0; p < 8; ++p) {
                g[sc::kPlayers + sc::kPlayerSize * p + 0x3e] = uint8_t(o.towns[size_t(p)]);
                g[sc::kPlayers + sc::kPlayerSize * p + 0xe2] = o.human[size_t(p)];
            }
            *globals[0] = 0;
            *globals[1] = local;
            *globals[2] = local;
            *globals[3] = owner ? local : -1;  // the image's int
            *h3mtest::At<uint8_t>(sc::kNormalVictory) = o.normalVictory;
            const std::optional<int16_t> base = BaseMapScore(o);
            const int16_t ib = int16_t(ref::CallThis<int32_t>(sc::kBaseScore, g));
            ++cases;
            if (!base || *base != ib) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "difficulty " + S(diff) + " owner " + S(owner) + ": " + S(ib) + "/" +
                                                   (base ? S(*base) : std::string("refused")));
            }
            if (owner) {
                o.grailOwner = -1;
                const std::optional<int16_t> without = BaseMapScore(o);
                if (base && without && *base - *without == 25) ++withBonus;
            }
        }
    for (int i = 0; i < 4; ++i) *globals[i] = saved[i];
    *h3mtest::At<uint8_t>(sc::kNormalVictory) = savedVictory;
    std::printf("  %d cases, %d with the 25-point grail bonus\n", cases, withBonus);
    CHECK_EQ(bad, 0);
    CHECK_EQ(withBonus, 5);
}

namespace {
namespace cs {
constexpr ref::Addr kComplete = {0x489360, 0x489980};  // thiscall SCampaign::completeCurrentMap(header)
constexpr ref::Addr kAvailable = {0x488a40, 0x489060}; // thiscall CampaignHeaderStruct::getAvailableScenarios(u8*)
constexpr uint32_t kCampaign = 0x1f458, kHeroes = 0x21620, kTowns = 0x21614;
}  // namespace cs

// A VC6 vector in image memory over a copy of the bytes.
void PutVector(uint8_t* v, const uint8_t* bytes, size_t size) {
    uint8_t* p = ImageAlloc(size ? size : 4);
    if (size) std::memcpy(p, bytes, size);
    Put32(v + 4, uint32_t(uintptr_t(p)));
    Put32(v + 8, uint32_t(uintptr_t(p + size)));
    Put32(v + 0xc, uint32_t(uintptr_t(p + size)));
}

// A hero's m_customName in the image (+0x3da, zeroed: an empty string) gets the model's biography.
void PutBio(uint8_t* e, const std::string& v) {
    std::memset(e + 0x3da, 0, 16);
    if (!v.empty())
        ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(e + 0x3da), v.c_str(), unsigned(v.size()));
}

// UI round 13: an empty hero pool list written as a vector never allocated (NULL begin, as SCampaign's constructor
// leaves it until the first pool is made) instead of an allocated empty one.
bool g_nullEmptyPools = false;

void WriteState(uint8_t* c, const CampaignState& s) {
    c[0] = s.isCheater;
    c[1] = s.secretActive;
    c[2] = uint8_t(s.currentMap);
    Put32(c + 4, uint32_t(s.currentCampaign));
    Put32(c + 8, uint32_t(s.numMapRegions));
    c[0xc] = uint8_t(s.crossoverIndex);
    Put32(c + 0x10, uint32_t(s.briefingChoice));
    std::memcpy(c + 0x24, s.completed.data(), 21);
    std::vector<uint8_t> outer(s.heroPools.size() * 16, 0);
    for (size_t i = 0; i < s.heroPools.size(); ++i) {
        std::vector<uint8_t> records(s.heroPools[i].size() * 0x492);
        for (size_t h = 0; h < s.heroPools[i].size(); ++h)
            std::memcpy(records.data() + h * 0x492, s.heroPools[i][h].data(), 0x492);
        PutVector(outer.data() + i * 16, records.data(), records.size());
    }
    for (size_t i = 0; i < s.heroPools.size(); ++i)
        for (size_t h = 0; h < s.heroPools[i].size(); ++h)
            PutBio(const_cast<uint8_t*>(VecFirst(outer.data() + i * 16)) + h * 0x492, s.heroPools[i][h].biography);
    PutVector(c + 0x3c, outer.data(), outer.size());
    if (g_nullEmptyPools && s.heroPools.empty()) std::memset(c + 0x40, 0, 12);
    std::vector<uint8_t> arts(s.artifactPools.size() * 16, 0);
    for (size_t i = 0; i < s.artifactPools.size(); ++i)
        PutVector(arts.data() + i * 16, reinterpret_cast<const uint8_t*>(s.artifactPools[i].data()),
                  s.artifactPools[i].size() * 8);
    PutVector(c + 0x4c, arts.data(), arts.size());
    std::vector<uint8_t> res(s.results.size() * 0x14, 0);
    for (size_t i = 0; i < s.results.size(); ++i) {
        uint8_t* e = res.data() + i * 0x14;
        e[0] = uint8_t(s.results[i].completed);
        Put32(e + 4, uint32_t(s.results[i].days));
        Put32(e + 8, uint32_t(s.results[i].score));
        Put32(e + 0xc, uint32_t(s.results[i].index));
        Put32(e + 0x10, uint32_t(s.results[i].completeOrder));
    }
    PutVector(c + 0x5c, res.data(), res.size());
    PutVector(c + 0x6c, reinterpret_cast<const uint8_t*>(s.assigned.data()), s.assigned.size() * 4);
}

std::string CompareState(const uint8_t* c, const CampaignState& s) {
    std::string d;
    if (c[0] != s.isCheater || c[1] != s.secretActive || int8_t(c[2]) != s.currentMap) d += "flags ";
    if (int8_t(c[0xc]) != s.crossoverIndex)
        d += "crossover index " + S(int8_t(c[0xc])) + "/" + S(s.crossoverIndex) + " ";
    if (std::memcmp(c + 0x24, s.completed.data(), 21) != 0) d += "completed ";
    const size_t pools = VecBytes(c + 0x3c) / 16;
    if (pools != s.heroPools.size())
        return d + "pools " + S((long long)pools) + "/" + S((long long)s.heroPools.size());
    for (size_t i = 0; i < pools; ++i) {
        const uint8_t* v = VecFirst(c + 0x3c) + i * 16;
        const size_t n = VecBytes(v) / 0x492;
        if (n != s.heroPools[i].size()) {
            d += "pool" + S((long long)i) + " size " + S((long long)n) + "/" + S((long long)s.heroPools[i].size()) +
                 " ";
            continue;
        }
        for (size_t h = 0; h < n; ++h)
            if (std::memcmp(VecFirst(v) + h * 0x492, s.heroPools[i][h].data(), 0x3da) != 0 ||
                std::memcmp(VecFirst(v) + h * 0x492 + 0x3ea, s.heroPools[i][h].data() + 0x3ea, 0x492 - 0x3ea) != 0 ||
                VcStr(VecFirst(v) + h * 0x492 + 0x3da) != s.heroPools[i][h].biography) {
                size_t at = 0;
                while (at < 0x492 && (at >= 0x3da && at < 0x3ea ? true
                                                                  : VecFirst(v)[h * 0x492 + at] == s.heroPools[i][h][at]))
                    ++at;
                d += "pool" + S((long long)i) + " hero" + S((long long)h) + " (+0x" + Hex(uint32_t(at)) + ") ";
                break;
            }
    }
    const size_t apools = VecBytes(c + 0x4c) / 16;
    if (apools != s.artifactPools.size()) return d + "artifact pools ";
    for (size_t i = 0; i < apools; ++i) {
        const uint8_t* v = VecFirst(c + 0x4c) + i * 16;
        if (VecBytes(v) != s.artifactPools[i].size() * 8 ||
            (VecBytes(v) && std::memcmp(VecFirst(v), s.artifactPools[i].data(), VecBytes(v)) != 0))
            d += "artifacts" + S((long long)i) + " ";
    }
    const size_t nr = VecBytes(c + 0x5c) / 0x14;
    if (nr != s.results.size()) return d + "results ";
    for (size_t i = 0; i < nr; ++i) {
        const uint8_t* e = VecFirst(c + 0x5c) + i * 0x14;
        const ScenarioResult& r = s.results[i];
        if ((e[0] != 0) != r.completed || I32(e + 4) != r.days || I32(e + 8) != r.score || I32(e + 0xc) != r.index ||
            I32(e + 0x10) != r.completeOrder)
            d += "result" + S((long long)i) + " ";
    }
    return d;
}

HeroBytes RandomHero(std::mt19937& r, int32_t id) {
    HeroBytes h;
    for (uint8_t& b : h) b = uint8_t(r());
    std::memset(h.data() + 0x3da, 0, 16);  // m_customName: written by PutBio (the copies deep-copy it)
    if (r() % 3 == 0) h.biography = "Bio " + std::to_string(r() % 1000);
    Put32(h.data() + 0x1a, uint32_t(id));
    h[0x22] = uint8_t(int8_t(int(r() % 10) - 1));
    for (int i = 0; i < 4; ++i) h[0x476 + size_t(i)] = uint8_t(r() % 4 ? r() % 20 : r());
    for (int i = 0; i < 28; ++i) h[0xc9 + size_t(i)] = uint8_t(r() % 3 ? 0 : 1 + r() % 3);
    Put32(h.data() + 0x51, r() % 4 ? r() % 50000 : r() % 100);
    for (size_t slot = 0; slot < 19 + 64; ++slot) {
        const size_t off = slot < 19 ? 0x12d + slot * 8 : 0x1d4 + (slot - 19) * 8;
        Put32(h.data() + off, r() % 3 ? 0xffffffffu : uint32_t(r() % 144));
        Put32(h.data() + off + 4, r() % 2 ? 0xffffffffu : uint32_t(r() % 70));
    }
    return h;
}
}  // namespace

// SCampaign::completeCurrentMap (with pruneCrossoverHeroes) and getAvailableScenarios on the campaigns loaded by both
// sides, random campaign progress (results, pools, assigned heroes, the scripted campaigns 7 and 18) and a random game
// (heroes, players, towns' garrisons, the score inputs); the whole SCampaign compared.


TEST(Diff_Campaign_CompleteMap) {
    const std::string game = test::OriginalDir();
    MapStand st(game);
    if (!st.Ready()) SKIP("no game data");
    h3::res::ExeImage exe;
    CampaignConstants k;
    ScoreConstants sk;
    if (!exe.Open(ref::ExePath()) || !LoadCampaignConstants(exe, ref::ExeFor<CampaignExeData>(), k) ||
        !LoadScoreConstants(exe, ref::ExeFor<ScoreExeData>(), sk)) {
        test::Fail(__FILE__, __LINE__, "constants");
        return;
    }
    LoadContext ctx;
    ctx.constants = &k;
    ctx.header = st.ctx;
    struct Loaded {
        uint8_t* image;
        Campaign ours;
    };
    std::vector<Loaded> campaigns;
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> bytes;
            if (!lod.Read(int(e), bytes)) continue;
            uint8_t* h = ImageAlloc(0x60);
            HeaderCtor(h, name.c_str());
            const bool loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
            _chdir(cwd);
            std::optional<Campaign> ours = LoadCampaign(bytes, ctx);
            if (loaded && ours) campaigns.push_back({h, std::move(*ours)});
        }
    }
    _chdir(cwd);
    if (campaigns.empty()) SKIP("no campaigns");

    uint8_t* g = st.gameObj.data();
    int32_t* globals[4] = {h3mtest::At<int32_t>(sc::kProtocol), h3mtest::At<int32_t>(sc::kNetLocal),
                           h3mtest::At<int32_t>(sc::kLocal), h3mtest::At<int32_t>(sc::kGrailOwner)};
    uint8_t* normalVictory = h3mtest::At<uint8_t>(sc::kNormalVictory);
    int32_t saved[4];
    for (int i = 0; i < 4; ++i) saved[i] = *globals[i];
    const uint8_t savedVictory = *normalVictory;
    const std::vector<uint8_t> savedGame(g, g + st.gameObj.size());
    std::mt19937 r(777);
    int runs = 0, refused = 0, bad = 0, secret = 0, kept = 0, artifacts = 0, available = 0, crashes = 0;
    int nullPoolCases = 0, emptiedOptionCases = 0, hackedIndexCases = 0;
    int oddArtifactCases = 0, tieCases = 0;  // GF-CAMP-07
    std::vector<HeroBytes> heroes(156);
    int oddPlaceholders = 0, oddPlaceholderRuns = 0;
    for (int it = 0; it < test::Cases(2000); ++it) {
        Loaded& L = campaigns[r() % campaigns.size()];
        const size_t ns = L.ours.scenarios.size();
        // DI-Q8-5 (2): every fifth case one scenario's first hero placeholder 156..171 on both sides
        // (markCrossoverHeroes' wanted[id] on pruneCrossoverHeroes' temporaries: no effect); restored after the case.
        // The image's scenarios: the header's pointer vector at +0x40, each scenario's placeholder ints at +0x70.
        struct PlaceholderSwap {
            int32_t* image = nullptr;
            int32_t* ours = nullptr;
            int32_t was = 0;
            ~PlaceholderSwap() {
                if (image) *image = *ours = was;
            }
        } swap;
        if (it % 5 == 4) {
            const size_t m = size_t(it / 5) % ns;
            uint8_t* const* scen = *reinterpret_cast<uint8_t* const* const*>(L.image + 0x40);
            int32_t* first = *reinterpret_cast<int32_t**>(scen[m] + 0x70);
            int32_t* last = *reinterpret_cast<int32_t**>(scen[m] + 0x74);
            std::vector<int32_t>& ph = L.ours.scenarios[m].placeholders;
            if (first && last > first && !ph.empty() && *first == ph[0]) {
                swap.image = first;
                swap.ours = &ph[0];
                swap.was = ph[0];
                *first = ph[0] = 156 + (it / 5) % 16;
                ++oddPlaceholders;
            }
        }
        CampaignState s;
        s.isCheater = uint8_t(r() % 6 == 0);
        s.secretActive = uint8_t(r() % 5 == 0);
        s.currentCampaign = r() % 3 == 0 ? (r() % 2 ? 7 : 18) : int32_t(r() % 21);
        s.currentMap = int8_t(r() % ns);
        if (r() % 4 == 0) s.currentMap = int8_t(s.currentCampaign == 7 ? 6 : 7);
        s.numMapRegions = int32_t(ns);
        s.crossoverIndex = int8_t(int(r() % 4) - 1);
        s.briefingChoice = int32_t(r() % 3) - 1;
        for (uint8_t& b : s.completed) b = uint8_t(r() % 4 == 0);
        const size_t pools = r() % 4;
        s.heroPools.resize(pools);
        s.artifactPools.resize(pools);
        for (size_t p = 0; p < pools; ++p) {
            for (size_t n = r() % 6; n--;) s.heroPools[p].push_back(RandomHero(r, int32_t(r() % 156)));
            for (size_t n = r() % 4; n--;) s.artifactPools[p].push_back({int32_t(r() % 144), int32_t(r() % 70)});
        }
        s.results.resize(std::max<size_t>(ns, size_t(s.currentMap) + 1));
        for (ScenarioResult& x : s.results) {
            x.completed = r() % 2 == 0;
            x.days = int32_t(r() % 300);
            x.score = int32_t(r() % 500);
            x.index = pools ? int32_t(r() % (pools + 1)) - 1 : -1;
            x.completeOrder = int32_t(r() % 5);
        }
        if (r() % 3) s.results[size_t(s.currentMap)].completed = false;
        for (size_t n = r() % 4; n--;) s.assigned.push_back(int32_t(r() % 156));
        CampaignGame cg;
        ScoreGame& o = cg.score;
        o.day = uint16_t(1 + r() % 7);
        o.week = uint16_t(1 + r() % 4);
        o.month = uint16_t(1 + r() % 12);
        o.difficulty = int8_t(r() % 5);
        o.netProtocol = int32_t(r() % 4);
        o.netLocalGamePos = int32_t(r() % 8);
        o.localGamePos = int32_t(r() % 8);
        o.grailOwner = int32_t(r() % 9) - 1;
        o.normalVictory = uint8_t(r() % 2);
        for (int i = 0; i < 156; ++i) heroes[size_t(i)] = RandomHero(r, i);
        cg.heroes = &heroes;
        cg.townGarrisons.resize(48);
        for (int32_t& t : cg.townGarrisons) t = r() % 3 ? -1 : int32_t(r() % 156);
        for (int p = 0; p < 8; ++p) {
            o.human[size_t(p)] = uint8_t(r() % 3 == 0);
            CampaignGame::Player& pl = cg.players[size_t(p)];
            pl.numHeroes = int8_t(r() % 9);
            for (int32_t& h : pl.heroes) h = int32_t(r() % 156);
            pl.numTowns = int8_t(r() % 6);
            for (int8_t& t : pl.towns) t = int8_t(r() % 48);
            o.towns[size_t(p)] = pl.numTowns;
        }
        // One case in eight: a hacked save's -1 in the first human player's hero list or (all heroes real) town list,
        // within the counts: the original copies *getHero(-1) / reads getTown(-1)'s garrison through NULL (a fault);
        // ours refuses.
        const bool crash = r() % 8 == 0;
        if (crash) {
            const int hp = int(r() % 8);
            for (int p = 0; p < hp; ++p) o.human[size_t(p)] = 0;
            o.human[size_t(hp)] = 1;
            CampaignGame::Player& pl = cg.players[size_t(hp)];
            s.results[size_t(s.currentMap)].completed = false;
            if (r() % 2) {
                if (pl.numHeroes < 1) pl.numHeroes = 1;
                pl.heroes[r() % size_t(pl.numHeroes)] = -1;
            } else {
                if (pl.numTowns < 1) pl.numTowns = 1;
                o.towns[size_t(hp)] = pl.numTowns;
                pl.towns[r() % size_t(pl.numTowns)] = -1;
            }
        }
        // UI round 13 (a stream of its own, the case's draws unchanged): one case in two without pools writes the pool
        // list never allocated (completeCurrentMap's and pruneCrossoverHeroes' NULL-begin sizes, GOG 0x4899eb /
        // 0x489eab); one case in three empties the bonus list of some of the campaign's bonus options (a crafted .h3c:
        // a bonus option with no bonuses, as uitest12's crafted campaigns): pruneCrossoverHeroes asks the option with
        // -1 (canUseCrossoverPool's count-0 arm 0x48504e / 0x485058, getMaxCrossoverHeroes' 0x489fff / 0x48a006).
        // The image's option lists are put back after the case.
        std::mt19937 rc(uint32_t(it) * 2654435761u + 3u);
        g_nullEmptyPools = pools == 0 && rc() % 2 == 0;
        nullPoolCases += g_nullEmptyPools;
        // ... and half of those are a hacked save's campaign: the current scenario keeps a pool index (0) while only
        // the artifact pools were made, a hero was assigned, and the human has no heroes or towns to carry - the
        // original goes through the hero list's NULL-begin loops and on to the end (completeCurrentMap's 0x4899eb,
        // pruneCrossoverHeroes' 0x489eab); ours refused it before this round.
        if (g_nullEmptyPools && !crash && rc() % 2 == 0) {
            s.artifactPools.resize(1 + rc() % 2);
            ScenarioResult& cur = s.results[size_t(s.currentMap)];
            cur.completed = false;
            cur.index = 0;
            for (size_t n = 1 + rc() % 2; n--;) s.assigned.push_back(int32_t(rc() % 156));
            if (s.currentCampaign == 7 || s.currentCampaign == 18) s.currentCampaign = 3;
            int hp = 0;
            while (hp < 8 && !o.human[size_t(hp)]) ++hp;
            if (hp == 8) o.human[size_t(hp = 0)] = 1;
            cg.players[size_t(hp)].numHeroes = 0;
            cg.players[size_t(hp)].numTowns = 0;
            o.towns[size_t(hp)] = 0;
            ++hackedIndexCases;
        }
        Campaign craftedCampaign;
        const Campaign* campaign = &L.ours;
        struct RestoreOptions {
            std::vector<std::pair<uint8_t*, uint32_t>> v;
            ~RestoreOptions() {
                for (auto& e : v) Put32(e.first, e.second);
            }
        } restoreOptions;
        if (rc() % 3 == 0) {
            craftedCampaign = L.ours;
            for (size_t i = 0; i < ns; ++i) {
                StartOption& opt0 = craftedCampaign.scenarios[i].options;
                if (opt0.type != 1 || opt0.bonuses.empty() || rc() % 2) continue;
                const uint8_t* scen = Ptr(VecFirst(L.image + 0x3c) + 4 * i);
                uint8_t* opt = scen ? const_cast<uint8_t*>(Ptr(scen + 0xa4)) : nullptr;
                if (!opt) continue;
                restoreOptions.v.push_back({opt + 0x10, uint32_t(I32(opt + 0x10))});
                Put32(opt + 0x10, uint32_t(I32(opt + 0xc)));
                opt0.bonuses.clear();
                campaign = &craftedCampaign;
            }
            emptiedOptionCases += campaign == &craftedCampaign;
        }
        // GF-CAMP-07 (a stream of its own, the case's draws unchanged): one case in five puts artifact ids past the
        // table (144..65535, and negative) into a pool (collectCrossoverArtifacts and the pools only copy them); one in
        // five gives a pool a copy of one of its heroes (two heroes of the same power: the sort's tie order).
        {
            std::mt19937 rf(uint32_t(it) * 40503u + 17u);
            if (!crash && rf() % 5 == 0 && !s.artifactPools.empty()) {
                auto& pool = s.artifactPools[rf() % s.artifactPools.size()];
                for (size_t n = 1 + rf() % 3; n--;)
                    pool.push_back({rf() % 4 ? int32_t(144 + rf() % 65392) : -int32_t(2 + rf() % 100), int32_t(rf() % 70)});
                ++oddArtifactCases;
            }
            if (!crash && rf() % 5 == 0)
                for (auto& pool : s.heroPools)
                    if (!pool.empty()) {
                        pool.insert(pool.begin() + ptrdiff_t(rf() % (pool.size() + 1)), pool[rf() % pool.size()]);
                        ++tieCases;
                        break;
                    }
        }
        std::memcpy(g, savedGame.data(), savedGame.size());
        Put32(g + 0x1f63e, uint32_t(o.day) | uint32_t(o.week) << 16);
        std::memcpy(g + 0x1f642, &o.month, 2);
        g[0x1f6d8] = uint8_t(o.difficulty);
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = g + sc::kPlayers + sc::kPlayerSize * p;
            const CampaignGame::Player& pl = cg.players[size_t(p)];
            pe[1] = uint8_t(pl.numHeroes);
            for (int i = 0; i < 8; ++i) Put32(pe + 8 + 4 * i, uint32_t(pl.heroes[size_t(i)]));
            pe[0x3e] = uint8_t(pl.numTowns);
            std::memcpy(pe + 0x40, pl.towns.data(), 48);
            pe[0xe2] = o.human[size_t(p)];
        }
        for (int i = 0; i < 156; ++i)
        {
            std::memcpy(g + cs::kHeroes + size_t(i) * 0x492, heroes[size_t(i)].data(), 0x492);
            PutBio(g + cs::kHeroes + size_t(i) * 0x492, heroes[size_t(i)].biography);
        }
        uint8_t* imageTowns = ImageAlloc(48 * 0x168);
        for (int t = 0; t < 48; ++t) Put32(imageTowns + t * 0x168 + 0xc, uint32_t(cg.townGarrisons[size_t(t)]));
        Put32(g + cs::kTowns, uint32_t(uintptr_t(imageTowns)));
        Put32(g + cs::kTowns + 4, uint32_t(uintptr_t(imageTowns + 48 * 0x168)));
        *globals[0] = o.netProtocol;
        *globals[1] = o.netLocalGamePos;
        *globals[2] = o.localGamePos;
        *globals[3] = o.grailOwner;
        *normalVictory = o.normalVictory;
        WriteState(g + cs::kCampaign, s);
        if (r() % 4 == 0) {  // getAvailableScenarios first (it marks the scenarios without a map completed)
            CampaignState a = s;
            const std::optional<std::vector<uint8_t>> ours = AvailableScenarios(*campaign, a);
            if (ours) {
                std::vector<uint8_t> theirs(ns + 8, 0xcc);
                ref::CallThis<void>(cs::kAvailable, L.image, theirs.data());
                ++available;
                std::string d;
                if (std::memcmp(theirs.data(), ours->data(), ns) != 0) d += "available ";
                d += CompareState(g + cs::kCampaign, a);
                if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "available " + S(it) + ": " + d);
                s = a;
                WriteState(g + cs::kCampaign, s);
            }
        }
        CampaignState ours = s;
        if (crash) {
            const bool ran = CompleteCurrentMap(ours, *campaign, cg, sk);
            const uint32_t fault =
                throwcatch::CallGuarded([&] { ref::CallThis<void>(cs::kComplete, g + cs::kCampaign, L.image); });
            ++crashes;
            if ((ran || fault != EXCEPTION_ACCESS_VIOLATION) && bad++ < 6)
                test::Fail(__FILE__, __LINE__, "case " + S(it) + " (a -1 in the human's lists): ours " +
                                                   (ran ? "ran" : "refused") + ", the image's fault " + S(int(fault)));
            continue;
        }
        if (!CompleteCurrentMap(ours, *campaign, cg, sk)) {
            ++refused;
            continue;
        }
        ref::CallThis<void>(cs::kComplete, g + cs::kCampaign, L.image);
        ++runs;
        oddPlaceholderRuns += swap.image != nullptr;
        secret += ours.secretActive && !s.secretActive;
        for (const auto& p : ours.heroPools) kept += int(p.size());
        for (const auto& p : ours.artifactPools) artifacts += int(p.size());
        const std::string d = CompareState(g + cs::kCampaign, ours);
        if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "case " + S(it) + ": " + d);
    }
    std::memcpy(g, savedGame.data(), savedGame.size());
    for (int i = 0; i < 4; ++i) *globals[i] = saved[i];
    *normalVictory = savedVictory;
    std::printf("  completeCurrentMap %d (heroes kept %d, artifacts pooled %d, secret campaigns %d), refused %d; "
                "getAvailableScenarios %d; %d crash cases (the image faulted, ours refused)\n", runs, kept, artifacts,
                secret, refused, available, crashes);
    std::printf("  %d cases with the pool list never allocated (%d with a pool index past it), %d with emptied bonus "
                "options\n", nullPoolCases, hackedIndexCases, emptiedOptionCases);
    g_nullEmptyPools = false;
    std::printf("  DI-Q8-5: %d cases with a placeholder 156..171, %d of them completed alike\n", oddPlaceholders,
                oddPlaceholderRuns);
    NEED_AT_LEAST("placeholders_on_temporaries", oddPlaceholderRuns, 5);
    std::printf("  GF-CAMP-07: %d cases with artifact ids past the table in a pool, %d with a same-power hero pair\n",
                oddArtifactCases, tieCases);
    CHECK(oddArtifactCases > 0 && tieCases > 0);
    CHECK_EQ(bad, 0);
}

// The campaign start bonuses (h3/campaign/campaign_bonus) on the games newMap leaves on both sides for the sampled user
// maps: random bonuses of every type for random players (the strongest / first / a given hero, the creature bonus's
// town scenarios and the building bonus's every-town scenario among them), each applied by the image's bonus object
// (TCampaign*Bonus::apply through its vftable) and by ours, the whole game compared after each.
TEST(Diff_Campaign_Bonuses) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    // The bonus classes' vftables (a record with every type read by the image).
    std::map<int32_t, uint32_t> vtables;
    {
        std::mt19937 r(5);
        const std::vector<uint8_t> bytes = RandomScenario(r, 3, 6, true);
        uint8_t* sc = ImageAlloc(0x100);
        ref::CallThis<void>(cp::kScenarioCtor, sc);
        h3::map::MemoryMapFile f(bytes);
        ref::CallThis<void>(cp::kScenarioRead, sc, static_cast<h3::map::MapFile*>(&f), 3, 6);
        const uint8_t* opt = Ptr(sc + 0xa4);
        for (size_t i = 0; opt && i < VecBytes(opt + 8) / 4 && i < 8; ++i)
            vtables[int32_t(i)] = U32At(Ptr(VecFirst(opt + 8) + 4 * i));
    }
    CHECK_EQ(int(vtables.size()), 8);
    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    int bad = 0, ran = 0, applied = 0, refused = 0, changed = 0, odd = 0, oddCreatures = 0, oddCreaturesRan = 0;
    int comboBonuses = 0, partSequences = 0;  // QR-Q8-6
    std::map<std::string, int> skipped;
    std::array<int, 8> byType{};
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) {
            ++skipped["newMap"];
            continue;
        }
        ++ran;
        std::mt19937 r(uint32_t(mi * 131 + 7));
        // The building bonus's town::buildBuilding(b, 0, 0).
        h3::adv::OwnershipContext oc;
        oc.tables = &s.tables;
        oc.townConstants = &s.townConsts;
        oc.localPlayer = *h3mtest::At<int32_t>(nmtest::nm::kCurrentPlayer);  // the image's session globals
        oc.activePlayer = *h3mtest::At<uint32_t>(nmtest::nm::kActivePlayer) != 0;
        oc.replaying = *h3mtest::At<uint8_t>(nmtest::nm::kReplaying) != 0;
        oc.rus = ref::CurrentBuild() == ref::Build::Rus;
        oc.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &oc;
        buy.costs = &s.db.buildingCosts;
        BonusContext bc;
        bc.tables = &s.tables;
        bc.rus = ref::CurrentBuild() == ref::Build::Rus;
        bc.buildBuilding = [&](int32_t town, int32_t b) { return h3::adv::BuildBuilding(game, town, b, false, false, buy); };
        std::string where;
        for (int round = 0; round < 16 && where.empty(); ++round) {
            // The campaign the bonus scenarios test (SCampaign +4 / +2 = game +0x1f45c / +0x1f45a).
            const int scenario = int(r() % 4);
            bc.currentCampaign = scenario == 0 ? 1 : scenario == 1 ? 3 : int32_t(r() % 22);
            bc.currentMap = int8_t(scenario == 0 ? (r() % 2 ? 0 : 3) : scenario == 1 ? 1 : int(r() % 8));
            nmtest::Put32(g + 0x1f45c, uint32_t(bc.currentCampaign));
            g[0x1f45a] = uint8_t(bc.currentMap);
            game.bigCampaignIndex = bc.currentCampaign;
            game.campaignMapIndex = bc.currentMap;
            const int32_t player = int32_t(r() % 8);
            const h3::map::PlayerState& ps = game.players[size_t(player)];
            Bonus b;
            b.type = int32_t(r() % 8);
            const int sel = int(r() % 6);
            b.hero = sel == 0 ? -3 : sel == 1 ? -2 : sel == 2 ? -1
                     : (sel == 3 && ps.heroCount > 0) ? ps.heroes[r() % size_t(std::min<int>(ps.heroCount, 8))]
                                                     : int32_t(r() % 156);
            switch (b.type) {
            case kBonusSpell: case kBonusSpellScroll: b.value = int32_t(r() % 72); break;
            case kBonusCreature: b.value = int32_t(r() % 150); b.amount = int32_t(1 + r() % 200); break;
            case kBonusBuilding: b.value = r() % 3 ? int32_t(r() % 44) : 0; break;
            case kBonusArtifact: b.value = int32_t(r() % 144); break;
            case kBonusPrimarySkill: for (int8_t& v : b.skills) v = int8_t(int(r() % 12) - 2); break;
            case kBonusSecondarySkill: b.value = int32_t(r() % 28); b.amount = int32_t(r() % 4); break;
            case kBonusResource: b.value = int32_t(r() % 10) - 3; b.amount = int32_t(r() % 5000); break;
            }
            // GF-CAMP-04: one spell or secondary skill bonus in three with the byte outside the hero's arrays (the
            // record's next fields, the next heroes' records), from its own stream.
            {
                std::mt19937 r2(uint32_t(mi * 7919 + size_t(round) * 104729 + 1));
                static const int32_t kSpells[] = {69, 70, 71, 97, 98, 128, 200, 255};
                static const int32_t kSkills[] = {27, 28, 29, 31, 56, 59, 100, 255};
                static const int32_t kLevels[] = {0, 1, 3, 4, 255};
                if (r2() % 3 == 0 && b.type == kBonusSpell) {
                    b.value = kSpells[r2() % 8];
                    ++odd;
                } else if (r2() % 3 == 0 && b.type == kBonusSecondarySkill) {
                    b.value = kSkills[r2() % 8];
                    b.amount = kLevels[r2() % 5];
                    ++odd;
                } else if (r2() % 2 == 0 && b.type == kBonusCreature) {
                    // The creature (a signed short) outside the table: the town scenarios' getAlignment reads the
                    // exe's row there; the armies take the type as it is.
                    static const int32_t kCreatures[] = {-1, -2, 150, 151, 155, 200, 500, 32767, -32768};
                    b.value = kCreatures[r2() % 9];
                    ++oddCreatures;
                } else if (r2() % 3 == 0 && b.type == kBonusArtifact) {
                    // An artifact outside the table: refused (giveArtifact past g_artifactTraits not modelled).
                    static const int32_t kArtifacts[] = {-1, 144, 1000, 32767};
                    b.value = kArtifacts[r2() % 4];
                }
            }
            // QR-Q8-6: one artifact bonus in two (a stream of its own) is a combination's parts given in turn to the
            // same hero (the last part completes the set on an SoD map: the player's combination bit) or, one in
            // three of those, the combination artifact itself (its own bit).
            std::vector<Bonus> seq{b};
            {
                std::mt19937 r3(uint32_t(mi * 6151 + size_t(round) * 389 + 3));
                if (b.type == kBonusArtifact && r3() % 2 == 0) {
                    const h3::game::CombinationArtifact& combo =
                        s.tables.combinations[r3() % size_t(h3::game::kCombinationArtifactCount)];
                    if (r3() % 3 == 0) {
                        seq[0].value = combo.id;
                        ++comboBonuses;
                    } else {
                        seq.clear();
                        for (int32_t a = 0; a < h3::game::kArtifactCount; ++a)
                            if ((combo.parts[a >> 5] >> (a & 31)) & 1) {
                                Bonus part = b;
                                part.value = a;
                                seq.push_back(part);
                            }
                        if (seq.empty()) seq.push_back(b);
                        else ++partSequences;
                    }
                }
            }
            const h3::map::NewMapGame before = game;
            bool oursRefused = false;
            for (const Bonus& x : seq)
                if (ApplyBonus(game, x, player, bc) != 0) {
                    oursRefused = true;
                    break;
                }
            if (oursRefused) {
                ++refused;
                game = before;  // the state is partly changed: the image is not run
                continue;
            }
            for (const Bonus& x : seq) {
                uint8_t* obj = ImageAlloc(0x20);
                nmtest::Put32(obj, vtables[x.type]);
                switch (x.type) {
                case kBonusBuilding:
                    nmtest::Put32(obj + 4, 0);
                    nmtest::Put32(obj + 8, uint32_t(x.value));
                    break;
                case kBonusResource:
                    nmtest::Put32(obj + 4, uint32_t(x.value));
                    nmtest::Put32(obj + 8, uint32_t(x.amount));
                    break;
                case kBonusPrimarySkill:
                    nmtest::Put32(obj + 4, uint32_t(x.hero));
                    std::memcpy(obj + 8, x.skills.data(), 4);
                    break;
                default:
                    nmtest::Put32(obj + 4, uint32_t(x.hero));
                    nmtest::Put32(obj + 8, uint32_t(x.value));
                    nmtest::Put32(obj + 0xc, uint32_t(x.amount));
                    break;
            }
            const uint32_t apply = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtables[x.type] + 5 * 4)));
            ref::CallThis<void>(apply, obj, player);
            ++applied;
            ++byType[size_t(x.type)];
            if (x.type == kBonusCreature && (x.value < 0 || x.value >= 150)) ++oddCreaturesRan;
            }
            const std::string d = run.Compare(false);
            if (!d.empty()) where = "round " + S(round) + " type " + S(b.type) + " hero " + S(b.hero) + " value " +
                                    S(b.value) + " player " + S(player) + ": " + d;
        }
        if (!where.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    std::printf("  maps %d, bonuses applied %d (by type", ran, applied);
    for (int t = 0; t < 8; ++t) std::printf(" %d", byType[size_t(t)]);
    std::printf("), refused %d; %d spell / secondary skill bonuses outside the arrays, %d creatures outside the table "
                "(%d applied) (GF-CAMP-04)\n", refused, odd, oddCreatures, oddCreaturesRan);
    std::printf("  QR-Q8-6: %d combination artifacts and %d combinations' parts in turn as artifact bonuses\n",
                comboBonuses, partSequences);
    for (const auto& [k, v] : skipped) std::printf("  skipped (%s): %d\n", k.c_str(), v);
    (void)changed;
    CHECK(applied > 0);
    CHECK_EQ(bad, 0);
    NEED_AT_LEAST("combination_part_sequences", partSequences, 1);
}

// A hacked save's -1 inside the bonus player's hero list (playerData +8, within the count at +1) or town list (+0x40,
// within the count at +0x3e) when a campaign start bonus is applied: the original's inlined getHero / getTown(-1)
// gives NULL and the next read faults (an access violation); ours refuses. On the games newMap leaves for the first
// sampled user maps: the strongest hero's search (getCampaignBonusHero -3 through the spell bonus), the creature
// bonus's town scenario, its hero list after a chosen hero with a full army and its town list after full heroes, the
// building bonus's every-town scenario and its first town without a main town. The image's bonus object runs under
// throwcatch::CallGuarded and must fault; ours must refuse.
TEST(Diff_Campaign_BonusNullIds) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    std::map<int32_t, uint32_t> vtables;
    {
        std::mt19937 r(5);
        const std::vector<uint8_t> bytes = RandomScenario(r, 3, 6, true);
        uint8_t* sc = ImageAlloc(0x100);
        ref::CallThis<void>(cp::kScenarioCtor, sc);
        h3::map::MemoryMapFile f(bytes);
        ref::CallThis<void>(cp::kScenarioRead, sc, static_cast<h3::map::MapFile*>(&f), 3, 6);
        const uint8_t* opt = Ptr(sc + 0xa4);
        for (size_t i = 0; opt && i < VecBytes(opt + 8) / 4 && i < 8; ++i)
            vtables[int32_t(i)] = U32At(Ptr(VecFirst(opt + 8) + 4 * i));
    }
    CHECK_EQ(int(vtables.size()), 8);
    uint8_t* g = s.ls->g;
    uint8_t* hdr = g + h3mtest::a::kMapInfo;
    h3::map::NewMapGame game;
    int bad = 0, ran = 0, faults = 0;
    std::map<std::string, int> cases;
    const int mapLimit = test::Full() ? 30 : 8;
    for (size_t mi = 0; mi < maps.size() && ran < mapLimit && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        ++ran;
        std::mt19937 r(uint32_t(mi * 977 + 1));
        h3::adv::OwnershipContext oc;
        oc.tables = &s.tables;
        oc.townConstants = &s.townConsts;
        oc.localPlayer = *h3mtest::At<int32_t>(nmtest::nm::kCurrentPlayer);
        oc.activePlayer = *h3mtest::At<uint32_t>(nmtest::nm::kActivePlayer) != 0;
        oc.replaying = *h3mtest::At<uint8_t>(nmtest::nm::kReplaying) != 0;
        oc.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &oc;
        buy.costs = &s.db.buildingCosts;
        // The map's objects for game::convertObject: a fort or a capitol the bonus builds changes the town's picture
        // (without them that build was refused; an H3_FULL map hit it).
        const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
        buy.objects = &objects;
        BonusContext bc;
        bc.tables = &s.tables;
        std::string buildTrace;  // the buildBuilding calls of the case and their results (a refusal's place)
        bc.buildBuilding = [&](int32_t town, int32_t b) {
            const int r = h3::adv::BuildBuilding(game, town, b, false, false, buy);
            buildTrace += " build(" + S(town) + "," + S(b) + ")=" + S(r);
            return r;
        };
        // A hero of the game whose army is full of creatures other than the bonus's (7 types from 0x80 on).
        std::vector<int32_t> free;
        for (int i = 0; i < h3::game::kHeroCount; ++i) free.push_back(i);
        auto writePlayer = [&](int32_t p) {
            uint8_t* e = nmtest::PlayerAt(g, p);
            const h3::map::PlayerState& ps = game.players[size_t(p)];
            const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
            e[1] = uint8_t(ps.heroCount);
            for (int k = 0; k < 8; ++k) nmtest::Put32(e + 8 + 4 * k, uint32_t(ps.heroes[size_t(k)]));
            e[0x3e] = uint8_t(pt.count);
            for (size_t k = 0; k < pt.towns.size(); ++k) e[0x40 + k] = uint8_t(pt.towns[k]);
        };
        static const char* kNames[] = {"bonus hero -3", "creature town scenario", "creature hero list",
                                       "creature town list", "building every town", "building first town",
                                       "bonus hero -3, -1 first", "creature, full heroes and first town",
                                       "building, main town not at its place"};
        // (UI round 13: kinds 7 and 8 run on both sides and compare, after the others: their draws unchanged)
        for (const int kind : {6, 0, 1, 2, 3, 4, 5, 7, 8}) {  // the case that compares first, then the faults
            const h3::map::NewMapGame before = game;
            const int32_t player = int32_t(r() % 8);
            h3::map::PlayerState& ps = game.players[size_t(player)];
            h3::map::PlayerTowns& pt = game.playerTowns[size_t(player)];
            Bonus b;
            bc.currentCampaign = int32_t(r() % 22);
            bc.currentMap = int8_t(4 + r() % 4);
            std::vector<int32_t> fullHeroes;
            auto fullArmy = [&](int32_t id) {
                h3::game::HeroState& h = game.heroes[size_t(id)];
                for (int k = 0; k < 7; ++k) {
                    h.armyTypes[k] = 0x80 + k;
                    h.armyCounts[k] = 1 + k;
                }
                nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                fullHeroes.push_back(id);
            };
            switch (kind) {
            case 0:
            case 6:  // the -1 after a hero (a fault), or before any (passed over: both run)
                b.type = kBonusSpell;
                b.hero = -3;
                b.value = int32_t(r() % 70);
                ps.heroCount = int8_t(2 + r() % 7);
                for (int k = 0; k < 8; ++k) ps.heroes[size_t(k)] = int32_t(r() % 156);
                if (kind == 0) {
                    ps.heroes[1 + r() % size_t(ps.heroCount - 1)] = -1;
                } else {
                    for (int k = 0, n = int(1 + r() % 2); k < n; ++k) ps.heroes[size_t(k)] = -1;
                    if (r() % 4 == 0) ps.heroCount = 1;  // only the -1: no hero
                }
                break;
            case 1:
                b.type = kBonusCreature;
                b.hero = -1;
                b.value = int32_t(r() % 112);
                b.amount = int32_t(1 + r() % 50);
                bc.currentCampaign = r() % 2 ? 1 : 3;
                bc.currentMap = int8_t(bc.currentCampaign == 1 ? 0 : 1);
                pt.count = 1;
                pt.towns[0] = -1;
                break;
            case 2:
            case 3: {
                b.type = kBonusCreature;
                b.hero = -2;
                b.value = int32_t(r() % 112);
                b.amount = int32_t(1 + r() % 50);
                const int32_t first = int32_t(r() % 156);
                ps.heroes.fill(-1);
                ps.heroes[0] = first;
                fullArmy(first);
                if (kind == 2) {
                    ps.heroCount = 2;
                    ps.heroes[1] = -1;
                } else {
                    ps.heroCount = 1;
                    pt.count = 1;
                    pt.towns[0] = -1;
                }
                break;
            }
            case 4:
                b.type = kBonusBuilding;
                b.value = 0;
                bc.currentCampaign = 1;
                bc.currentMap = 3;
                pt.count = int8_t(1 + r() % 3);
                for (int k = 0; k < pt.count; ++k) pt.towns[size_t(k)] = -1;
                break;
            case 7: {
                // UI round 13: a creature bonus whose chosen hero and every hero of the player have full armies of
                // other creatures, and so has the first town's garrison: TCampaignCreatureBonus::apply's last loop
                // goes on to the next town (GOG 0x4844d3).
                if (game.towns.size() < 2) continue;
                b.type = kBonusCreature;
                b.hero = -2;
                b.value = int32_t(r() % 112);
                b.amount = int32_t(1 + r() % 50);
                ps.heroCount = int8_t(1 + r() % 3);
                ps.heroes.fill(-1);
                for (int k = 0; k < ps.heroCount; ++k) {
                    ps.heroes[size_t(k)] = int32_t((r() % 52) * 3 + k);
                    fullArmy(ps.heroes[size_t(k)]);
                }
                pt.count = 2;
                pt.towns[0] = 0;
                pt.towns[1] = 1;
                h3::game::TownState& t0 = game.towns[0];
                for (int k = 0; k < 7; ++k) {
                    t0.garrisonTypes[k] = 0x80 + k;
                    t0.garrisonCounts[k] = 1 + k;
                }
                nmtest::WriteTown(g, 0, t0);
                break;
            }
            case 8: {
                // UI round 13: a building bonus for a player whose slot names a main town at a place no town stands
                // on (a hacked header: (0, 0, 0)): getTownId's -1, the first town instead (GOG 0x484747).
                if (game.towns.empty()) continue;
                b.type = kBonusBuilding;
                b.value = int32_t(1 + r() % 43);
                const size_t slot = h3::map::kSlotOffset + h3::map::kSlotSize * size_t(player);
                bool townAtOrigin = false;
                for (const h3::game::TownState& t : game.towns) townAtOrigin |= t.x == 0 && t.y == 0 && t.z == 0;
                if (townAtOrigin) continue;
                game.map.header.raw[slot + 0x0c] = hdr[slot + 0x0c] = 1;
                for (int k = 0; k < 4; ++k) game.map.header.raw[slot + 0x14 + size_t(k)] = hdr[slot + 0x14 + size_t(k)] = 0;
                pt.count = int8_t(1 + r() % 2);
                for (int k = 0; k < pt.count; ++k) pt.towns[size_t(k)] = int8_t(r() % game.towns.size());
                break;
            }
            default: {
                b.type = kBonusBuilding;
                b.value = int32_t(1 + r() % 43);
                const size_t slot = h3::map::kSlotOffset + h3::map::kSlotSize * size_t(player);
                game.map.header.raw[slot + 0x0c] = 0;
                hdr[slot + 0x0c] = 0;
                pt.count = int8_t(1 + r() % 3);
                pt.towns[0] = -1;
                break;
            }
            }
            ps.townCount = pt.count;
            writePlayer(player);
            if (kind >= 7) {  // the faulting cases before left the image's RNG elsewhere: both seeded alike
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
            }
            nmtest::Put32(g + 0x1f45c, uint32_t(bc.currentCampaign));
            g[0x1f45a] = uint8_t(bc.currentMap);
            game.bigCampaignIndex = bc.currentCampaign;
            game.campaignMapIndex = bc.currentMap;
            buildTrace.clear();
            const int ours = ApplyBonus(game, b, player, bc);
            uint8_t* obj = ImageAlloc(0x20);
            nmtest::Put32(obj, vtables[b.type]);
            if (b.type == kBonusBuilding) {
                nmtest::Put32(obj + 4, 0);
                nmtest::Put32(obj + 8, uint32_t(b.value));
            } else {
                nmtest::Put32(obj + 4, uint32_t(b.hero));
                nmtest::Put32(obj + 8, uint32_t(b.value));
                nmtest::Put32(obj + 0xc, uint32_t(b.amount));
            }
            const uint32_t apply = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtables[b.type] + 5 * 4)));
            const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(apply, obj, player); });
            ++cases[kNames[kind]];
            faults += fault != 0;
            if (kind == 6 || kind >= 7) {  // both run: the whole game compared
                std::string d = ours != 0 || fault != 0 ? "ours " + S(ours) + ", the image's fault " + S(int(fault)) + buildTrace
                                                        : run.Compare(false);
                if (!d.empty() && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + ": " + kNames[kind] + " player " + S(player) + ": " + d);
            } else if ((ours == 0 || fault != EXCEPTION_ACCESS_VIOLATION) && bad++ < 8) {
                test::Fail(__FILE__, __LINE__, name + ": " + kNames[kind] + " player " + S(player) + ": ours " + S(ours) +
                                                   ", the image's fault " + S(int(fault)));
            }
            // Back on both sides: the player's lists, the header slot, the heroes made full.
            game = before;
            writePlayer(player);
            if (kind == 5 || kind == 8) {
                const size_t slot = h3::map::kSlotOffset + h3::map::kSlotSize * size_t(player);
                std::memcpy(hdr + slot + 0x0c, game.map.header.raw.data() + slot + 0x0c, 0x0c);
            }
            if (kind >= 7)  // the towns the bonus or the case changed
                for (size_t t = 0; t < game.towns.size(); ++t) nmtest::WriteTown(g, t, game.towns[t]);
            for (const int32_t id : fullHeroes) nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
            if (kind == 6)  // the spell the best hero learned
                for (int id = 0; id < h3::game::kHeroCount; ++id)
                    nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
        }
    }
    for (const auto& [k, v] : cases) std::printf("  %-24s %3d cases\n", k.c_str(), v);
    std::printf("  maps %d; the image faulted %d times\n", ran, faults);
    CHECK(ran > 0);
    CHECK_EQ(bad, 0);
}

// The scenario start's campaign steps (h3/campaign/campaign_start) on the games newMap leaves for the sampled user
// maps, with random crossover pools in the campaign: SCampaign::doPreLoadCustomization (the pool heroes to the tavern
// pool, their placed setups moved to free heroes of their class), ScenarioStruct::giveCrossoverArtifacts on the real
// campaigns' scenarios with random briefing choices (the pool's artifacts offered to the option player's heroes, then
// the chosen bonus) and SCampaign::applyBriefingChoice. The whole game and the SCampaign compared after each.
TEST(Diff_Campaign_Start) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    const ref::Addr kPreLoad = {0x485f60, 0x4865b0};     // thiscall SCampaign::doPreLoadCustomization()
    const ref::Addr kGiveArtifacts = {0x487420, 0x487a70};  // thiscall ScenarioStruct::giveCrossoverArtifacts()
    const ref::Addr kBriefing = {0x48ae20, 0x48b420};    // thiscall SCampaign::applyBriefingChoice(option)
    // The campaigns, loaded by both sides (their scenarios for giveCrossoverArtifacts).
    CampaignConstants k;
    if (!LoadCampaignConstants(s.exe, ref::ExeFor<CampaignExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    LoadContext lc;
    lc.constants = &k;
    lc.header = s.st.ctx;
    struct Option {
        const uint8_t* image;
        const Scenario* ours;
    };
    std::vector<Campaign> loaded;
    std::vector<std::pair<uint8_t*, size_t>> imageHeaders;
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = s.st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> bytes;
            if (!lod.Read(int(e), bytes)) continue;
            uint8_t* h = ImageAlloc(0x60);
            HeaderCtor(h, name.c_str());
            const bool ok = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
            _chdir(cwd);
            std::optional<Campaign> ours = LoadCampaign(bytes, lc);
            if (ok && ours) {
                loaded.push_back(std::move(*ours));
                imageHeaders.push_back({h, 0});
            }
        }
    }
    _chdir(cwd);
    std::vector<Option> options;
    for (size_t c = 0; c < loaded.size(); ++c)
        for (size_t i = 0; i < loaded[c].scenarios.size(); ++i)
            if (loaded[c].scenarios[i].HasMap() && loaded[c].scenarios[i].options.type != 0)
                options.push_back({Ptr(VecFirst(imageHeaders[c].first + 0x3c) + 4 * i), &loaded[c].scenarios[i]});
    if (options.empty()) SKIP("no campaigns");

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    int bad = 0, ran = 0, preloads = 0, gives = 0, briefings = 0, refused = 0, rehomed = 0, hackedRan = 0,
        hackedFaults = 0;
    std::map<std::string, int> skipped;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) {
            ++skipped["newMap"];
            continue;
        }
        ++ran;
        std::mt19937 r(uint32_t(mi * 313 + 11));
        h3::adv::OwnershipContext oc;
        oc.tables = &s.tables;
        oc.townConstants = &s.townConsts;
        oc.localPlayer = *h3mtest::At<int32_t>(nmtest::nm::kCurrentPlayer);
        oc.activePlayer = *h3mtest::At<uint32_t>(nmtest::nm::kActivePlayer) != 0;
        oc.replaying = *h3mtest::At<uint8_t>(nmtest::nm::kReplaying) != 0;
        oc.rus = ref::CurrentBuild() == ref::Build::Rus;
        oc.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &oc;
        buy.costs = &s.db.buildingCosts;
        BonusContext bc;
        bc.tables = &s.tables;
        bc.rus = oc.rus;
        bc.buildBuilding = [&](int32_t town, int32_t b) { return h3::adv::BuildBuilding(game, town, b, false, false, buy); };
        StartContext sc;
        sc.tables = &s.tables;
        sc.rus = oc.rus;
        sc.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
        std::string where;
        for (int round = 0; round < 6 && where.empty(); ++round) {
            // A campaign with random pools of the game's heroes (their records with an empty custom name).
            CampaignState st;
            st.currentCampaign = int32_t(r() % 21);
            st.currentMap = int8_t(r() % 8);
            if (r() % 4 == 0) {
                st.currentCampaign = r() % 2 ? 0 : 4;
                st.currentMap = 2;
            }
            st.crossoverIndex = int8_t(int(r() % 4) - 1);
            st.briefingChoice = int32_t(r() % 4) - 1;
            const size_t pools = r() % 4;
            st.heroPools.resize(pools);
            st.artifactPools.resize(pools);
            for (size_t p = 0; p < pools; ++p) {
                for (size_t n = r() % 5; n--;) {
                    HeroBytes h;
                    std::memcpy(h.data(), nmtest::HeroAt(g, int(r() % 156)), h.size());
                    std::memset(h.data() + 0x3da, 0, 16);
                    for (size_t slot = 0; slot < 19 + 64; ++slot) {
                        if (r() % 3) continue;
                        const size_t off = slot < 19 ? 0x12d + slot * 8 : 0x1d4 + (slot - 19) * 8;
                        Put32(h.data() + off, uint32_t(r() % 144));
                        Put32(h.data() + off + 4, 0xffffffffu);
                    }
                    st.heroPools[p].push_back(h);
                }
                for (size_t n = r() % 4; n--;) st.artifactPools[p].push_back({int32_t(r() % 144), -1});
            }
            st.results.resize(12);
            for (ScenarioResult& x : st.results) {
                x.completed = r() % 2 == 0;
                x.index = pools ? int32_t(r() % (pools + 1)) - 1 : -1;
            }
            game.bigCampaignIndex = st.currentCampaign;
            game.campaignMapIndex = st.currentMap;
            WriteState(g + cs::kCampaign, st);
            const h3::map::NewMapGame before = game;
            const int op = int(r() % 3);
            int result = 0;
            if (op == 0) {
                result = DoPreLoadCustomization(game, st, sc);
            } else if (op == 1) {
                const Option& o = options[r() % options.size()];
                // One round in four: a hacked save's -1 appended to every player's hero list (the offer of the pool's
                // artifacts, the bonus's hero): where the original reads through getHero(-1)'s NULL, ours refuses
                // and the image must fault (under CallGuarded); else both run and compare.
                const bool hacked = r() % 4 == 0;
                const bool front = r() % 2 == 0;  // the -1 first (the offer's first hero) or last
                if (hacked) {  // artifacts the scenario takes in every pool: the offer runs
                    std::vector<int32_t> allowed;
                    for (int32_t a = 0; a < int32_t(o.ours->crossoverArtifacts.size()); ++a)
                        if (o.ours->crossoverArtifacts[size_t(a)]) allowed.push_back(a);
                    for (auto& pool : st.artifactPools)
                        for (size_t n = allowed.empty() ? 0 : 1 + r() % 3; n--;)
                            pool.push_back({allowed[r() % allowed.size()], -1});
                    WriteState(g + cs::kCampaign, st);
                }
                if (hacked)
                    for (int p = 0; p < 8; ++p) {
                        h3::map::PlayerState& ps = game.players[size_t(p)];
                        if (ps.heroCount < 0 || ps.heroCount > 7) continue;
                        if (front) {
                            for (int k = ps.heroCount; k > 0; --k) ps.heroes[size_t(k)] = ps.heroes[size_t(k - 1)];
                            ps.heroes[0] = -1;
                        } else {
                            ps.heroes[size_t(ps.heroCount)] = -1;
                        }
                        ++ps.heroCount;
                        uint8_t* e = nmtest::PlayerAt(g, p);
                        e[1] = uint8_t(ps.heroCount);
                        for (int k = 0; k < ps.heroCount; ++k)
                            nmtest::Put32(e + 8 + 4 * size_t(k), uint32_t(ps.heroes[size_t(k)]));
                    }
                result = GiveCrossoverArtifacts(game, *o.ours, st, bc);
                if (result == 0) {
                    const uint32_t fault = throwcatch::CallGuarded(
                        [&] { ref::CallThis<void>(kGiveArtifacts, const_cast<uint8_t*>(o.image)); });
                    if (fault != 0) {
                        where = "round " + S(round) + " giveCrossoverArtifacts: ours ran, the image faulted (" +
                                S(int(fault)) + ")";
                        break;
                    }
                    ++gives;
                    hackedRan += hacked;
                } else if (hacked) {
                    // Refused at the -1 only when the same call without it runs (else another refusal: the lists
                    // are put back on the image's side and the round counts as refused below).
                    h3::map::NewMapGame clean = before;
                    if (GiveCrossoverArtifacts(clean, *o.ours, st, bc) == 0) {
                        const uint32_t fault = throwcatch::CallGuarded(
                            [&] { ref::CallThis<void>(kGiveArtifacts, const_cast<uint8_t*>(o.image)); });
                        ++hackedFaults;
                        if (fault != EXCEPTION_ACCESS_VIOLATION)
                            where = "round " + S(round) + " giveCrossoverArtifacts with -1 in the hero lists: ours " +
                                    "refused, the image's fault " + S(int(fault));
                        break;  // the image's game is changed up to the fault: the next map starts over
                    }
                    for (int p = 0; p < 8; ++p) {
                        uint8_t* e = nmtest::PlayerAt(g, p);
                        e[1] = uint8_t(before.players[size_t(p)].heroCount);
                        for (int k = 0; k < 8; ++k) nmtest::Put32(e + 8 + 4 * size_t(k), uint32_t(before.players[size_t(p)].heroes[size_t(k)]));
                    }
                }
            } else {
                const int32_t option = int32_t(r() % 3) - 1;
                ApplyBriefingChoice(st, option, game.start.townType);
                ref::CallThis<void>(kBriefing, g + cs::kCampaign, option);
                ++briefings;
                const std::string d = CompareState(g + cs::kCampaign, st);
                if (!d.empty()) where = "round " + S(round) + " briefing: " + d;
            }
            if (op == 0) {
                if (result == 0) {
                    ref::CallThis<void>(kPreLoad, g + cs::kCampaign);
                    ++preloads;
                    for (int i = 0; i < 156; ++i)
                        rehomed += game.map.scenario.heroOwner[size_t(i)] != before.map.scenario.heroOwner[size_t(i)];
                }
            }
            if (result != 0) {
                ++refused;
                game = before;
                continue;
            }
            if (where.empty()) {
                const std::string d = run.Compare(false);
                if (!d.empty()) where = "round " + S(round) + " op " + S(op) + ": " + d;
            }
        }
        if (!where.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    std::printf("  maps %d: doPreLoadCustomization %d (availability changes %d), giveCrossoverArtifacts %d, "
                "applyBriefingChoice %d, refused %d; with -1 in the hero lists: %d alike, %d faults of the image\n",
                ran, preloads, rehomed, gives, briefings, refused, hackedRan, hackedFaults);
    for (const auto& [kk, v] : skipped) std::printf("  skipped (%s): %d\n", kk.c_str(), v);
    CHECK(preloads > 0 && gives > 0 && briefings > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace sp {
constexpr ref::Addr kPlace = {0x486db0, 0x487400};  // thiscall ScenarioStruct::placeCrossoverHeroes()
constexpr uint32_t kPlaceholders = 0x1fc14;         // game: the map's vector<HeroPlaceholderData> (+0 first, +4 last)
}  // namespace sp

uint8_t* g_placeGame = nullptr;
// UI round 13: the case's crafted state around the image's placeCrossoverHeroes (set by the case, null otherwise):
// called with true right before the call and with false right after it.
std::function<void(bool)> g_placeCraft;

// newMap's CALL placeCrossoverHeroes goes here: a named placeholder's power byte is the reader's uninitialized stack
// byte in the original; it is set to the model's 0 first.
void __fastcall PlaceThunk(void* scenario, void*) {
    uint8_t* b = const_cast<uint8_t*>(Ptr(g_placeGame + sp::kPlaceholders));
    const uint8_t* e = Ptr(g_placeGame + sp::kPlaceholders + 4);
    for (; b && b < e; b += 0x10)
        if (I32(b + 8) != -1) b[0xc] = 0;
    if (g_placeCraft) g_placeCraft(true);
    ref::CallThis<void>(sp::kPlace, scenario);
    if (g_placeCraft) g_placeCraft(false);
}

// UI round 13: what a crafted campaign map holds at placeCrossoverHeroes, made on both sides from the case's plan:
// - the carried heroes' own records (the map's customized heroes) with primary skills of 100..127 (a hex-edited
//   map's bytes): initializeCrossoverHero's clamps of the game hero's attack and defence (the bonus hero of campaign 8,
//   GOG 0x48684f / 0x486873) and of its knowledge for the mana (0x486c66), which the retained skills never reach (the
//   copy clamps them at 99);
// - the carried heroes' records wearing the pool hero's own artifact in a slot (a customized hero's equipment): the
//   displaced artifact removed before a crossover artifact goes on (0x486aef);
// - the cell west of every hero placeholder's trigger a town's entrance (the map's first town built just west of the
//   placeholder; its type, entrance flag and town index), put back after the call: the hero placed one step further west (initializeCrossoverHero 0x486d53 / 0x486d59,
//   placeStartingHero 0x4871a3 / 0x4871a9).
struct PlaceCraftPlan {
    struct Skills {
        int32_t hero;
        std::array<int8_t, 4> v;  // 0: kept
    };
    std::vector<Skills> skills;
    struct Art {
        int32_t hero, slot, id, extra;
    };
    std::vector<Art> arts;
    bool townWest = false;
};
constexpr int32_t kTownType = 98;
constexpr uint16_t kTriggerFlag = 0x1000;  // NewmapCell +0x0d bit 0x10

PlaceCraftPlan MakePlaceCraft(std::mt19937& rx, const std::vector<std::vector<HeroBytes>>& pools) {
    PlaceCraftPlan p;
    static const int8_t kHigh[] = {100, 113, 127};
    for (const auto& pool : pools)
        for (const HeroBytes& h : pool) {
            const int32_t id = I32(h.data() + 0x1a);
            if (id < 0 || id >= 156) continue;
            if (rx() % 3 != 0) {  // the knowledge always, attack, defence and power one time in two
                PlaceCraftPlan::Skills s{id, {}};
                for (int k = 0; k < 4; ++k) s.v[size_t(k)] = k == 3 || rx() % 2 ? kHigh[rx() % 3] : 0;
                p.skills.push_back(s);
            }
            if (rx() % 3 == 0)
                for (int slot = 0; slot < 19; ++slot) {
                    const int32_t art = I32(h.data() + 0x12d + 8 * slot);
                    if (art != -1 && rx() % 2) p.arts.push_back({id, slot, art, I32(h.data() + 0x131 + 8 * slot)});
                }
        }
    p.townWest = rx() % 2 == 0;
    return p;
}

// The image's side (its game g). saved: the west cells' bytes (type +0x1e, flags +0x0c) to put back.
void ApplyPlaceCraftImage(const PlaceCraftPlan& p, uint8_t* g, std::vector<std::pair<uint8_t*, std::array<uint8_t, 10>>>& saved) {
    for (const auto& s : p.skills)
        for (int k = 0; k < 4; ++k)
            if (s.v[size_t(k)]) nmtest::HeroAt(g, s.hero)[0x476 + k] = uint8_t(s.v[size_t(k)]);
    for (const auto& a : p.arts) {
        uint8_t* e = nmtest::HeroAt(g, a.hero) + 0x12d + 8 * a.slot;
        Put32(e, uint32_t(a.id));
        Put32(e + 4, uint32_t(a.extra));
    }
    if (!p.townWest) return;
    uint8_t* cells = const_cast<uint8_t*>(Ptr(g + 0x1fc40));
    const int32_t size = I32(g + 0x1fc44);
    if (!cells || size <= 0) return;
    const int32_t count = size * size * (g[0x1fc48] ? 2 : 1);
    // Each placeholder's trigger (CObject::findTrigger GOG 0x4fec30 of its object; the level the object's byte +6).
    const uint8_t* ph = Ptr(g + sp::kPlaceholders);
    const uint8_t* end = Ptr(g + sp::kPlaceholders + 4);
    for (; ph && ph < end; ph += 0x10) {
        void* object = const_cast<uint8_t*>(Ptr(ph));
        if (!object) continue;
        int32_t x = -1, y = -1;
        ref::CallThis<void>(uint32_t(0x4fec30), object, &x, &y);  // GOG address (the stand runs GOG only)
        const int32_t z = static_cast<const uint8_t*>(object)[6];
        const int32_t at = (z * size + y) * size + x - 1;
        if (x < 1 || y < 0 || at < 0 || at >= count) continue;
        uint8_t* w = cells + size_t(at) * 0x26;
        std::array<uint8_t, 10> b;
        std::memcpy(b.data(), w + 0xc, 2);
        std::memcpy(b.data() + 2, w + 0x1e, 4);
        std::memcpy(b.data() + 6, w, 4);
        saved.push_back({w, b});
        w[0xd] |= 0x10;
        Put32(w + 0x1e, uint32_t(kTownType));
        if (Ptr(g + 0x21610 + 4) != Ptr(g + 0x21610 + 8)) Put32(w, 0);  // the entrance of the map's first town
    }
}
void UndoPlaceCraftImage(std::vector<std::pair<uint8_t*, std::array<uint8_t, 10>>>& saved) {
    for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
        std::memcpy(it->first + 0xc, it->second.data(), 2);
        std::memcpy(it->first + 0x1e, it->second.data() + 2, 4);
        std::memcpy(it->first, it->second.data() + 6, 4);
    }
    saved.clear();
}
// Ours (the model's game). saved: the west cells' index, flags and type.
struct SavedCell {
    size_t at;
    uint16_t flags;
    int32_t type;
    uint32_t setup;
};
void ApplyPlaceCraftOurs(const PlaceCraftPlan& p, h3::map::NewMapGame& game, std::vector<SavedCell>& saved) {
    for (const auto& s : p.skills)
        for (int k = 0; k < 4; ++k)
            if (s.v[size_t(k)] && size_t(s.hero) < game.heroes.size()) game.heroes[size_t(s.hero)].primarySkill[k] = s.v[size_t(k)];
    for (const auto& a : p.arts)
        if (size_t(a.hero) < game.heroes.size()) game.heroes[size_t(a.hero)].bodyArtifacts[a.slot] = {a.id, a.extra};
    if (!p.townWest) return;
    h3::map::MapBody& m = game.map.map.body;
    const int32_t size = m.size;
    if (size <= 0) return;
    const h3::map::MapObjects& mo = game.map.map.objects;
    h3::map::ObjectReadContext oc;
    oc.mapWidth = game.map.scenario.mapWidth;
    oc.mapHeight = game.map.scenario.mapHeight;
    for (const h3::map::HeroPlaceholder& ph : mo.placeholders) {
        if (ph.object >= mo.objects.size()) continue;
        const h3::map::MapObject& o = mo.objects[ph.object];
        if (o.templateIndex >= mo.templates.size()) continue;
        int32_t x = -1, y = -1;
        if (!h3::map::FindTrigger(o, mo.templates[o.templateIndex], oc, x, y)) continue;
        const int64_t at = (int64_t(o.z) * size + y) * size + x - 1;
        if (x < 1 || y < 0 || at < 0 || uint64_t(at) >= m.cells.size()) continue;
        h3::map::MapCell& w = m.cells[size_t(at)];
        saved.push_back({size_t(at), w.flags, w.objectType, w.setup});
        w.flags = uint16_t(w.flags | kTriggerFlag);
        w.objectType = kTownType;
        if (!game.towns.empty()) w.setup = 0;
    }
}
void UndoPlaceCraftOurs(h3::map::NewMapGame& game, std::vector<SavedCell>& saved) {
    for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
        game.map.map.body.cells[it->at].flags = it->flags;
        game.map.map.body.cells[it->at].objectType = it->type;
        game.map.map.body.cells[it->at].setup = it->setup;
    }
    saved.clear();
}

// A crossover hero for a pool: hero::initialize, then random experience, skills, army (creatures 0..144), spells,
// artifacts given through giveArtifact (no combination parts), gender; an empty custom biography string.
HeroBytes PoolHero(std::mt19937& r, int32_t id, const nmtest::Stand& s, const h3::game::HeroWorld& w) {
    using namespace h3::game;
    HeroState h;
    h3::Random rng;
    rng.Seed(r());
    InitializeHero(h, int16_t(id), s.tables, rng);
    h.experience = int32_t(r() % 40000);
    h.level = int16_t(1 + r() % 20);
    for (int8_t& v : h.primarySkill) v = int8_t(r() % 8 ? r() % 20 : r());
    for (int k = int(r() % 4); k > 0; --k) LearnSecondarySkill(h, int(r() % 28), int(1 + r() % 3));
    for (int i = 0; i < 7; ++i) {
        h.armyTypes[i] = r() % 3 ? int32_t(r() % 145) : -1;
        h.armyCounts[i] = h.armyTypes[i] == -1 ? 0 : int32_t(1 + r() % 100);
    }
    for (int i = 0; i < kHeroSpellCount; ++i) h.learnedSpells[i] = h.availableSpells[i] = uint8_t(r() % 6 == 0);
    for (int k = int(r() % 10); k > 0; --k) {
        const HeroArtifact a{int32_t(7 + r() % 122), -1};  // 7..128: no war machines, scrolls or combinations
        GiveArtifact(h, a, s.tables, w);
    }
    if (r() % 2) h.bodyArtifacts[17] = HeroArtifact{0, -1};
    h.isFemale = int32_t(r() % 2);
    h.customBio = uint8_t(r() % 4 == 0);
    HeroBytes b{};
    HeroToBytes(h, b.data());
    std::memset(b.data() + 0x3da, 0, 16);
    if (r() % 2) b.biography = "Crossover biography " + std::to_string(id);
    return b;
}

// GF-CAMP-06's source heroes: kind 0 plain (hero::initialize only), 1 every body slot and the 64 backpack entries
// given through giveArtifact (a Spell Scroll and a combination artifact among them), 2 a spellbook and nothing else,
// 3 seven stacks with type -1 gaps, 4 a custom biography, 5 female with random skills.
HeroBytes CarryHero(std::mt19937& r, int32_t id, int kind, const nmtest::Stand& s, const h3::game::HeroWorld& w) {
    using namespace h3::game;
    HeroState h;
    h3::Random rng;
    rng.Seed(r());
    InitializeHero(h, int16_t(id), s.tables, rng);
    for (HeroArtifact& a : h.bodyArtifacts) a = HeroArtifact{-1, -1};
    for (int i = 0; i < 7; ++i) {
        h.armyTypes[i] = -1;
        h.armyCounts[i] = 0;
    }
    if (kind != 0) {
        h.experience = int32_t(r() % 60000);
        h.level = int16_t(1 + r() % 25);
        for (int8_t& v : h.primarySkill) v = int8_t(r() % 20);
        for (int k = int(r() % 5); k > 0; --k) LearnSecondarySkill(h, int(r() % 28), int(1 + r() % 3));
        for (int i = 0; i < kHeroSpellCount; ++i) h.learnedSpells[i] = h.availableSpells[i] = uint8_t(r() % 5 == 0);
    }
    switch (kind) {
    case 1:
        GiveArtifact(h, HeroArtifact{1, int32_t(r() % 70)}, s.tables, w);  // a Spell Scroll
        GiveArtifact(h, HeroArtifact{int32_t(129 + r() % 15), -1}, s.tables, w);
        for (int k = 0; k < 19 + 64; ++k) GiveArtifact(h, HeroArtifact{int32_t(7 + r() % 122), -1}, s.tables, w);
        h.bodyArtifacts[17] = HeroArtifact{0, -1};
        for (int i = 0; i < 7; ++i) {
            h.armyTypes[i] = int32_t(r() % 145);
            h.armyCounts[i] = int32_t(1 + r() % 500);
        }
        break;
    case 2: h.bodyArtifacts[17] = HeroArtifact{0, -1}; break;
    case 3:
        for (int i = 0; i < 7; ++i) {
            h.armyTypes[i] = i % 3 == 1 ? -1 : int32_t(r() % 145);
            h.armyCounts[i] = h.armyTypes[i] == -1 ? 0 : int32_t(1 + r() % 100);
        }
        break;
    case 4: h.customBio = 1; break;
    case 5: h.isFemale = 1; break;
    default: break;
    }
    HeroBytes b{};
    HeroToBytes(h, b.data());
    std::memset(b.data() + 0x3da, 0, 16);
    if (kind == 4) b.biography = "Carried biography " + std::to_string(id);
    return b;
}

std::array<uint8_t, 20> CreatureBits(const Scenario& sc) {
    std::array<uint8_t, 20> v{};
    for (size_t i = 0; i < size_t(kCrossoverCreatures); ++i)
        if (sc.crossoverCreatures[i]) v[i / 8] |= uint8_t(1u << (i % 8));
    return v;
}
}  // namespace

// game::newMap on the campaigns' own maps with the scenario on both sides (the image's ScenarioStruct from its own
// CampaignHeaderStruct::load, ours from LoadCampaign) and our three campaign callbacks wired by WireNewMapCampaign
// (doPreLoadCustomization, placeCrossoverHeroes with initializeCrossoverHero and placeStartingHero,
// giveCrossoverArtifacts); the whole game, the SCampaign with the assigned heroes and the scenario's creature plane
// compared. Two passes: random campaign progress per scenario (pools of crossover heroes with the maps' named
// placeholders' heroes among them, results, the crossover index, briefing choices of the option, the scripted
// campaigns 7, 8 and 9); and whole campaigns played in order, each won scenario closed by completeCurrentMap on both
// sides (the game newMap left: heroes with their biographies, players, garrisons, the date) and its SCampaign carried
// into the next scenario's start.
TEST(Diff_Campaign_ScenarioStart) {
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    g_placeGame = s.ls->g;
    nmtest::CallPatch placePatch(nmtest::nm::kNewMap, sp::kPlace, 0, 0x2000,
                                 reinterpret_cast<const void*>(&PlaceThunk));
    CHECK(placePatch.Ok());
    if (!placePatch.Ok()) return;
    CampaignConstants k;
    ScoreConstants sk;
    if (!LoadCampaignConstants(s.exe, ref::ExeFor<CampaignExeData>(), k) ||
        !LoadScoreConstants(s.exe, ref::ExeFor<ScoreExeData>(), sk)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    LoadContext lc;
    lc.constants = &k;
    lc.header = s.st.ctx;
    struct Loaded {
        std::string name;
        std::vector<uint8_t> bytes;
        Campaign ours;
        uint8_t* image;
    };
    std::vector<Loaded> loaded;
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = s.st.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> bytes;
            if (!lod.Read(int(e), bytes)) continue;
            uint8_t* h = ImageAlloc(0x60);
            HeaderCtor(h, name.c_str());
            const bool ok = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
            _chdir(cwd);
            std::optional<Campaign> ours = LoadCampaign(bytes, lc);
            if (ok && ours) loaded.push_back({name, std::move(bytes), std::move(*ours), h});
        }
    }
    _chdir(cwd);
    if (loaded.empty()) SKIP("no campaigns");

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    int bad = 0, ran = 0, refused = 0, placed = 0, crossover = 0, completed = 0, chained = 0, placeCrafts = 0, warMachinePools = 0;
    std::map<std::string, int> skipped;
    size_t mi = 0;
    enum Outcome { kRanAlike, kRefused, kDiffers };
    int retainOverride = -1;  // >= 0: the scenario's retention flags for the next start (bits 0..4)
    constexpr int kNoChoice = -1000;
    int forcedChoice = kNoChoice;  // GF-CAMP-05: the briefing choice of the next start (-1 .. count)
    int creatureMask = -1, artifactMask = -1;  // GF-CAMP-06: the crossover planes (0 none, 1 all, 2 odd ids)
    // One scenario start on both sides from st (written into the image first). st is updated by ours.
    auto start = [&](Loaded& c, size_t i, CampaignState& st, std::mt19937& r, const std::string& name) -> Outcome {
        const Scenario& base = c.ours.scenarios[i];
        h3::res::GzReader gz;
        gz.OpenMemory(c.bytes.data() + base.offset, size_t(base.mapDataSize));
        const std::vector<uint8_t> mapBytes = gz.Data();
        uint8_t* imageScenario = const_cast<uint8_t*>(Ptr(VecFirst(c.image + 0x3c) + 4 * i));
        nmtest::MapRun run(s, session, game, mi++ * 5 + 3, name, mapBytes);  // mi % 5 != 1: no tutorial
        Scenario sc = base;
        std::array<uint8_t, 20> savedPlane;
        std::memcpy(savedPlane.data(), imageScenario + 0x7c, 20);
        // The five crossover retention flags (ScenarioStruct +0x44..+0x48: experience, primary skills, secondary
        // skills, spells, artifacts) replaced on both sides when the pass asks for it (retainOverride bits 0..4).
        std::array<uint8_t, 5> savedRetain;
        std::memcpy(savedRetain.data(), imageScenario + 0x44, 5);
        if (retainOverride >= 0) {
            bool* flags[5] = {&sc.retainXp, &sc.retainPrimary, &sc.retainSecondary, &sc.retainSpellbook,
                              &sc.retainArtifacts};
            for (int b = 0; b < 5; ++b) {
                *flags[b] = (retainOverride >> b) & 1;
                imageScenario[0x44 + b] = uint8_t(*flags[b]);
            }
        }
        struct RestoreRetain {
            uint8_t* at;
            const std::array<uint8_t, 5>& v;
            ~RestoreRetain() { std::memcpy(at, v.data(), 5); }
        } restoreRetain{imageScenario + 0x44, savedRetain};
        // Round 7: with the retention override, every other start draws the scenario's crossover creature plane too
        // (the kinds a carried hero's army keeps), on both sides; the image's plane is put back after the start.
        if (retainOverride >= 0 && r() % 2) {
            for (size_t i = 0; i < size_t(kCrossoverCreatures); ++i) sc.crossoverCreatures[i] = r() % 3 == 0;
            const std::array<uint8_t, 20> plane = CreatureBits(sc);
            std::memcpy(imageScenario + 0x7c, plane.data(), 19);
        }
        // GF-CAMP-06: the crossover planes set on both sides (put back after the start with the other planes).
        if (creatureMask >= 0) {
            for (size_t i = 0; i < size_t(kCrossoverCreatures); ++i)
                sc.crossoverCreatures[i] = creatureMask == 1 || (creatureMask == 2 && i % 2 == 1);
            const std::array<uint8_t, 20> plane = CreatureBits(sc);
            std::memcpy(imageScenario + 0x7c, plane.data(), 19);
        }
        // UI round 13: one start in four (a stream of its own) puts war machines into the artifact pools and the
        // scenario's crossover artifacts (a crafted campaign's plane): giveCrossoverArtifacts offers one to a hero
        // that already has it - the slot taken and the backpack refuses war machines, the next hero is asked
        // (offerArtifactToPlayerHeroes' loop, GOG 0x487b4a). The image's plane is put back after the start.
        struct RestoreArts {
            uint8_t* at;
            std::array<uint8_t, 20> v;
            ~RestoreArts() { std::memcpy(at, v.data(), 20); }
        } restoreArts{imageScenario + 0x90, {}};
        std::memcpy(restoreArts.v.data(), imageScenario + 0x90, 20);
        {
            std::mt19937 rw(uint32_t(mi * 389 + 11));
            if (rw() % 4 == 0 && !st.artifactPools.empty()) {
                for (auto& pool : st.artifactPools)
                    for (int n = int(1 + rw() % 3); n > 0; --n) pool.push_back({int32_t(4 + rw() % 3), -1});
                for (int id = 4; id <= 6; ++id) {
                    sc.crossoverArtifacts[size_t(id)] = true;
                    imageScenario[0x90 + id / 8] |= uint8_t(1u << (id % 8));
                }
                ++warMachinePools;
            }
        }
        if (artifactMask >= 0) {
            for (size_t i = 0; i < size_t(kCrossoverArtifacts); ++i) {
                const bool on = artifactMask == 1 || (artifactMask == 2 && i % 2 == 1);
                sc.crossoverArtifacts[i] = on;
                if (on) imageScenario[0x90 + i / 8] |= uint8_t(1u << (i % 8));
                else imageScenario[0x90 + i / 8] &= uint8_t(~(1u << (i % 8)));
            }
        }
        const int32_t count = OptionCount(sc.options);
        if (forcedChoice != kNoChoice) st.briefingChoice = forcedChoice;
        else st.briefingChoice = count > 0 && (r() % 5 || sc.options.type == 3) ? int32_t(r() % uint32_t(count)) : -1;
        WriteState(g + cs::kCampaign, st);
        game.campaign = true;
        game.bigCampaignIndex = st.currentCampaign;
        game.campaignMapIndex = st.currentMap;
        *session.campaignFlag.p = 1;
        h3::adv::OwnershipContext oc;
        oc.tables = &s.tables;
        oc.townConstants = &s.townConsts;
        oc.localPlayer = run.ctx.currentPlayer;
        oc.activePlayer = run.ctx.activePlayer;
        oc.replaying = false;
        oc.rus = !nmtest::Eng();
        oc.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &oc;
        buy.costs = &s.db.buildingCosts;
        BonusContext bc;
        bc.tables = &s.tables;
        bc.rus = oc.rus;
        bc.buildBuilding = [&](int32_t town, int32_t b) {
            return h3::adv::BuildBuilding(game, town, b, false, false, buy);
        };
        StartContext stc;
        stc.tables = &s.tables;
        stc.rus = oc.rus;
        stc.resourceMode = 3;
        WireNewMapCampaign(run.ctx, game, sc, st, stc, bc);
        // UI round 13: one start in three with a crafted map's state at placeCrossoverHeroes (MakePlaceCraft), from a
        // stream of its own (the case's draws unchanged).
        std::mt19937 rx(uint32_t(mi * 131 + 7));
        PlaceCraftPlan craft;
        if (rx() % 3 == 0) {
            craft = MakePlaceCraft(rx, st.heroPools);
            ++placeCrafts;
            // (one craft in two without the retained primary skills: the copy would clamp the crafted ones; the
            // scenario's flag is put back by restoreRetain)
            if (rx() % 2) {
                sc.retainPrimary = false;
                imageScenario[0x45] = 0;
            }
        }
        std::vector<std::pair<uint8_t*, std::array<uint8_t, 10>>> imageCells;
        std::vector<SavedCell> ourCells;
        g_placeCraft = [&](bool before) {
            if (before) ApplyPlaceCraftImage(craft, g, imageCells);
            else UndoPlaceCraftImage(imageCells);
        };
        {
            auto inner = run.ctx.placeCrossoverHeroes;
            run.ctx.placeCrossoverHeroes = [&, inner](h3::map::HeroPlacement& hp) {
                ApplyPlaceCraftOurs(craft, game, ourCells);
                const int result = inner(hp);
                UndoPlaceCraftOurs(game, ourCells);
                return result;
            };
        }
        struct ClearCraft {
            ~ClearCraft() { g_placeCraft = nullptr; }
        } clearCraft;
        run.imageScenario = imageScenario;
        const nmtest::MapRun::Status status = run.Run();
        if (status != nmtest::MapRun::kRan) {
            if (status == nmtest::MapRun::kNotReproduced) {
                ++refused;
                ++skipped[run.ctx.failedStep ? run.ctx.failedStep : "?"];
                if (std::getenv("H3_TRACE"))
                    std::printf("  refused: %s at %s (crafted: %zu skills, %zu artifacts, town west %d)\n", name.c_str(),
                                run.ctx.failedStep ? run.ctx.failedStep : "?", craft.skills.size(), craft.arts.size(),
                                int(craft.townWest));
            } else {
                ++skipped[status == nmtest::MapRun::kFaulted ? "faulted" : "not loaded"];
            }
            std::memcpy(imageScenario + 0x7c, savedPlane.data(), 20);
            return kRefused;
        }
        ++ran;
        placed += int(st.assigned.size());
        crossover += !st.assigned.empty();
        std::string d = run.Compare(true);
        const std::string cd = CompareState(g + cs::kCampaign, st);
        if (!cd.empty()) d += "; campaign: " + cd;
        // Round 7: SCampaign::campaignComplete GOG 0x4897d0 over the drawn results (every scenario completed).
        if ((ref::CallThis<uint8_t>(ref::Addr{0x489310, 0}, g + cs::kCampaign) != 0) != CampaignComplete(st))
            d += "; campaignComplete";
        const uint8_t* av = g + cs::kCampaign + 0x6c;
        if (VecBytes(av) != st.assigned.size() * 4 ||
            (VecBytes(av) && std::memcmp(VecFirst(av), st.assigned.data(), VecBytes(av)) != 0))
            d += "; assigned heroes";
        if (std::memcmp(imageScenario + 0x7c, CreatureBits(sc).data(), 19) != 0) d += "; creature plane";
        std::memcpy(imageScenario + 0x7c, savedPlane.data(), 20);
        if (!d.empty()) {
            if (bad++ < 6) test::Fail(__FILE__, __LINE__, name + ": " + d);
            return kDiffers;
        }
        return kRanAlike;
    };

    // 1. Random progress per scenario.
    const int variants = test::Full() ? 8 : 2;
    for (Loaded& c : loaded)
        for (size_t i = 0; i < c.ours.scenarios.size(); ++i) {
            if (!c.ours.scenarios[i].HasMap()) continue;
            for (int v = 0; v < variants; ++v) {
                std::mt19937 r(uint32_t(mi * 977 + 5));
                CampaignState st;
                st.currentCampaign = int32_t(r() % 21);
                st.currentMap = int8_t(i);
                uint32_t scriptedPick = r() % 6;
                // Round 12: a scenario whose map names the scripted hero's placeholder (151, 155) takes that
                // campaign's identity every other variant (placeCrossoverHeroes finds the pool hero by the name).
                {
                    const std::vector<int32_t>& named = c.ours.scenarios[i].placeholders;
                    if (v % 2 == 0 && std::find(named.begin(), named.end(), 151) != named.end()) scriptedPick = 0;
                    if (v % 2 == 0 && std::find(named.begin(), named.end(), 155) != named.end()) scriptedPick = 1;
                }
                switch (scriptedPick) {
                case 0: st.currentCampaign = 8; st.currentMap = 3; break;
                case 1: st.currentCampaign = 7; st.currentMap = int8_t(6 + r() % 2); break;
                case 2: st.currentCampaign = 9; st.currentMap = int8_t(r() % 2); break;
                default: break;
                }
                const size_t pools = 1 + r() % 3;
                st.crossoverIndex = int8_t(int(r() % (pools + 1)) - 1);
                const h3::game::HeroWorld hw = h3::map::HeroWorldOf(game, !nmtest::Eng());
                st.heroPools.resize(pools);
                st.artifactPools.resize(pools);
                const std::vector<int32_t>& ids = c.ours.scenarios[i].placeholders;
                for (size_t p = 0; p < pools; ++p) {
                    for (size_t n = r() % 6; n--;) {
                        const int32_t id = !ids.empty() && r() % 2 ? ids[r() % ids.size()] : int32_t(r() % 156);
                        if (id < 0 || id >= 156) continue;
                        st.heroPools[p].push_back(PoolHero(r, id, s, hw));
                    }
                    for (size_t n = r() % 3; n--;) st.artifactPools[p].push_back({int32_t(7 + r() % 122), -1});
                    // Round 7: the scripted campaigns' own heroes in the pools (initializeCrossoverHero's arms: hero
                    // 151 in campaign 8's scenario 3 gets a portrait and +4 attack and defence, hero 155 in campaign
                    // 7's scenarios 6 and 7 a patrol radius), one in four with hex-edited primary skills (the
                    // retained skills' clamps at 99 and at 0).
                    // Round 12: half the time at the pool's front (placeCrossoverHeroes gives the generic placeholders
                    // the pool's heroes from the front: the scripted hero is then the one placed).
                    for (const int32_t scripted : {151, 155}) {
                        if (!(scripted == 151 ? st.currentCampaign == 8 && st.currentMap == 3
                                              : st.currentCampaign == 7 && st.currentMap >= 6))
                            continue;
                        std::vector<HeroBytes>& pool = st.heroPools[p];
                        if (r() % 2) pool.insert(pool.begin(), PoolHero(r, scripted, s, hw));
                        else pool.push_back(PoolHero(r, scripted, s, hw));
                    }
                    if (!st.heroPools[p].empty() && r() % 4 == 0) {
                        static const int8_t kSkills[] = {99, 100, 127, -128, -1, 0, 96, 95};
                        for (int k = 0; k < 4; ++k) st.heroPools[p].back()[size_t(0x476 + k)] = uint8_t(kSkills[r() % 8]);
                    }
                }
                st.results.resize(std::max<size_t>(c.ours.scenarios.size(), size_t(st.currentMap) + 1));
                for (ScenarioResult& x : st.results) {
                    x.completed = r() % 2 == 0;
                    x.index = int32_t(r() % (pools + 1)) - 1;
                }
                // Every other variant: random retention flags (a campaign's own scenarios keep most of them off).
                retainOverride = v % 2 ? int(r() % 32) : -1;
                start(c, i, st, r, c.name + " #" + S((long long)i) + " v" + S(v));
                retainOverride = -1;
            }
        }

    // 2. Whole campaigns in order: start, win (completeCurrentMap), the next scenario.
    const int plays = test::Full() ? 3 : 1;
    for (size_t ci = 0; ci < loaded.size(); ++ci) {
        Loaded& c = loaded[ci];
        for (int play = 0; play < plays; ++play) {
            std::mt19937 r(uint32_t(ci * 7919 + size_t(play) * 31 + 1));
            CampaignState st;
            st.currentCampaign = int32_t(ci % 21);
            st.numMapRegions = int32_t(c.ours.scenarios.size());
            st.results.resize(c.ours.scenarios.size());
            for (size_t i = 0; i < c.ours.scenarios.size(); ++i) {
                if (!c.ours.scenarios[i].HasMap()) continue;
                st.currentMap = int8_t(i);
                st.assigned.clear();
                const std::string name = c.name + " play " + S(play) + " #" + S((long long)i);
                if (start(c, i, st, r, name) != kRanAlike) break;
                // The scenario won: completeCurrentMap on the game newMap left.
                CampaignGame cg;
                ScoreGame& o = cg.score;
                o.day = game.date.day;
                o.week = game.date.week;
                o.month = game.date.month;
                o.difficulty = game.difficulty;
                o.netProtocol = *h3mtest::At<int32_t>(sc::kProtocol);
                o.netLocalGamePos = *h3mtest::At<int32_t>(sc::kNetLocal);
                o.localGamePos = *h3mtest::At<int32_t>(sc::kLocal);
                o.grailOwner = *h3mtest::At<int32_t>(sc::kGrailOwner);
                o.normalVictory = *h3mtest::At<uint8_t>(sc::kNormalVictory);
                std::vector<HeroBytes> heroes(game.heroes.size());
                for (size_t h = 0; h < heroes.size(); ++h) {
                    std::memcpy(heroes[h].data(), nmtest::HeroAt(g, int(h)), 0x492);  // the string bytes as they are
                    h3::game::HeroToBytes(game.heroes[h], heroes[h].data());
                    // The packed position's unused bits are the image's (the run compared the position bits).
                    std::memcpy(heroes[h].data() + 0x07, nmtest::HeroAt(g, int(h)) + 0x07, 4);
                    heroes[h].biography = game.heroes[h].biography;
                }
                cg.heroes = &heroes;
                for (const h3::game::TownState& t : game.towns) cg.townGarrisons.push_back(t.garrisonHero);
                for (int p = 0; p < 8; ++p) {
                    const h3::map::PlayerState& ps = game.players[size_t(p)];
                    CampaignGame::Player& pl = cg.players[size_t(p)];
                    pl.numHeroes = ps.heroCount;
                    for (int h = 0; h < 8; ++h) pl.heroes[size_t(h)] = ps.heroes[size_t(h)];
                    pl.numTowns = ps.townCount;
                    for (int t = 0; t < 48; ++t) pl.towns[size_t(t)] = game.playerTowns[size_t(p)].towns[size_t(t)];
                    o.human[size_t(p)] = ps.human;
                    o.towns[size_t(p)] = ps.townCount;
                }
                if (!CompleteCurrentMap(st, c.ours, cg, sk)) {
                    ++refused;
                    ++skipped["completeCurrentMap"];
                    break;
                }
                ref::CallThis<void>(cs::kComplete, g + cs::kCampaign, c.image);
                ++completed;
                std::string d = CompareState(g + cs::kCampaign, st);
                if ((ref::CallThis<uint8_t>(ref::Addr{0x489310, 0}, g + cs::kCampaign) != 0) != CampaignComplete(st))
                    d += "; campaignComplete";
                if (!d.empty()) {
                    if (bad++ < 6) test::Fail(__FILE__, __LINE__, name + " completeCurrentMap: " + d);
                    break;
                }
                chained += i > 0;
            }
        }
    }
    // 3. GF-CAMP-05: every briefing choice of the scenario's option (-1, 0 .. count-1 and count, one past), each with
    // no crossover pool and with a pool of three carried heroes (its artifacts too). Every 4th scenario sampled.
    int choiceStarts = 0, choiceAlike = 0, choiceRefused = 0, pastChoiceRefused = 0;
    {
        size_t scen = 0;
        for (size_t ci = 0; ci < loaded.size(); ++ci) {
            Loaded& c = loaded[ci];
            for (size_t i = 0; i < c.ours.scenarios.size(); ++i) {
                if (!c.ours.scenarios[i].HasMap()) continue;
                if (scen++ % (test::Full() ? 1 : 4) != 0) continue;
                const int32_t count = OptionCount(c.ours.scenarios[i].options);
                for (int32_t choice = -1; choice <= count; ++choice)
                    for (int pool = 0; pool < 2; ++pool) {
                        std::mt19937 r(uint32_t(ci * 100003 + i * 1009 + size_t(choice + 1) * 7 + size_t(pool)));
                        CampaignState st;
                        st.currentCampaign = int32_t(ci % 21);
                        st.currentMap = int8_t(i);
                        st.numMapRegions = int32_t(c.ours.scenarios.size());
                        st.results.resize(c.ours.scenarios.size());
                        st.crossoverIndex = -1;
                        if (pool) {
                            const h3::game::HeroWorld hw = h3::map::HeroWorldOf(game, !nmtest::Eng());
                            st.heroPools.resize(1);
                            st.artifactPools.resize(1);
                            const std::vector<int32_t>& ids = c.ours.scenarios[i].placeholders;
                            for (int n = 0; n < 3; ++n) {
                                const int32_t id = !ids.empty() && n < int(ids.size()) && ids[size_t(n)] >= 0 &&
                                                           ids[size_t(n)] < 156
                                                       ? ids[size_t(n)]
                                                       : int32_t(r() % 156);
                                st.heroPools[0].push_back(CarryHero(r, id, 1, s, hw));
                            }
                            for (int n = 0; n < 3; ++n) st.artifactPools[0].push_back({int32_t(7 + r() % 122), -1});
                            st.crossoverIndex = 0;
                            for (ScenarioResult& x : st.results) x.index = 0;
                        }
                        forcedChoice = choice;
                        const Outcome o = start(c, i, st, r,
                                                c.name + " #" + S((long long)i) + " choice " + S(choice) +
                                                    (pool ? " pool" : ""));
                        forcedChoice = kNoChoice;
                        ++choiceStarts;
                        choiceAlike += o == kRanAlike;
                        choiceRefused += o == kRefused;
                        pastChoiceRefused += o == kRefused && choice == count;
                    }
            }
        }
    }
    // 4. GF-CAMP-06: the carry-over matrix: retention flags 0..31 x the crossover creature plane {none, all, odd ids}
    // x the artifact plane {none, all, odd ids} x the source hero (CarryHero's six kinds), on the scenarios with hero
    // placeholders in turn (1728 starts, every 8th sampled). The scripted heroes 151 / 155 and campaign 9 are pass 1's.
    int carryStarts = 0, carryAlike = 0, carryPlaced = 0;
    {
        std::vector<std::pair<size_t, size_t>> withPlaceholders;
        for (size_t ci = 0; ci < loaded.size(); ++ci)
            for (size_t i = 0; i < loaded[ci].ours.scenarios.size(); ++i)
                if (loaded[ci].ours.scenarios[i].HasMap() && !loaded[ci].ours.scenarios[i].placeholders.empty())
                    withPlaceholders.push_back({ci, i});
        for (int k = 0; k < 32 * 3 * 3 * 6 && !withPlaceholders.empty(); ++k) {
            if (!test::Full() && k % 8 != 0) continue;
            const auto [ci, i] = withPlaceholders[size_t(k / 8) % withPlaceholders.size()];
            Loaded& c = loaded[ci];
            std::mt19937 r(uint32_t(k * 6151 + 3));
            CampaignState st;
            st.currentCampaign = int32_t(ci % 21);
            st.currentMap = int8_t(i);
            st.numMapRegions = int32_t(c.ours.scenarios.size());
            st.results.resize(c.ours.scenarios.size());
            for (ScenarioResult& x : st.results) x.index = 0;
            st.crossoverIndex = 0;
            const h3::game::HeroWorld hw = h3::map::HeroWorldOf(game, !nmtest::Eng());
            st.heroPools.resize(1);
            st.artifactPools.resize(1);
            for (const int32_t id : c.ours.scenarios[i].placeholders)
                if (id >= 0 && id < 156 && st.heroPools[0].size() < 4)
                    st.heroPools[0].push_back(CarryHero(r, id, k / 288, s, hw));
            for (int n = 0; n < 4; ++n) st.heroPools[0].push_back(CarryHero(r, int32_t(r() % 156), k / 288, s, hw));
            for (int n = 0; n < 4; ++n) st.artifactPools[0].push_back({int32_t(7 + r() % 137), -1});
            retainOverride = k % 32;
            creatureMask = (k / 32) % 3;
            artifactMask = (k / 96) % 3;
            const Outcome o = start(c, i, st, r, c.name + " #" + S((long long)i) + " carry " + S(k));
            retainOverride = creatureMask = artifactMask = -1;
            ++carryStarts;
            carryAlike += o == kRanAlike;
            carryPlaced += o == kRanAlike && !st.assigned.empty();
        }
    }
    std::printf("  briefing choices: %d starts, %d alike, %d refused (%d of them one past the options)\n", choiceStarts,
                choiceAlike, choiceRefused, pastChoiceRefused);
    std::printf("  carry-over matrix: %d starts, %d alike (%d with heroes placed)\n", carryStarts, carryAlike,
                carryPlaced);
    CHECK(choiceAlike > 0 && carryAlike > 0);
    std::printf("  scenario starts %d (with crossover heroes %d, heroes assigned %d), scenarios won %d (%d after an "
                "earlier one), refused %d\n", ran, crossover, placed, completed, chained, refused);
    std::printf("  %d starts with a crafted map state at placeCrossoverHeroes, %d with war machines in the pools\n",
                placeCrafts, warMachinePools);
    for (const auto& [kk, v] : skipped) std::printf("  skipped (%s): %d\n", kk.c_str(), v);
    CHECK(ran > 0 && crossover > 0 && completed > 0);
    CHECK_EQ(bad, 0);
}

namespace {
// A jump at an image function's entry for the test's duration (the bytes saved and put back).
class EntryJump {
public:
    EntryJump(uint32_t gog, const void* thunk) : p_(reinterpret_cast<uint8_t*>(uintptr_t(gog))) {
        std::memcpy(saved_, p_, 5);
        p_[0] = 0xe9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(gog) + 5));
        std::memcpy(p_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~EntryJump() {
        std::memcpy(p_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    EntryJump(const EntryJump&) = delete;
    EntryJump& operator=(const EntryJump&) = delete;

private:
    uint8_t* p_;
    uint8_t saved_[5];
};

namespace st {
constexpr uint32_t kPlay = 0x488fb0;           // thiscall MapTextStruct::play()
constexpr uint32_t kStopAllSamples = 0x599d90;  // thiscall soundManager::stopAllSamples(int)
constexpr uint32_t kPrologue = 0x48a270, kEpilogue = 0x48a2a0;  // thiscall SCampaign::play*(header)
std::vector<uintptr_t> g_events;  // 0: stopAllSamples, else the MapTextStruct played
void __fastcall Play(void* text, void*) { g_events.push_back(reinterpret_cast<uintptr_t>(text)); }
void __fastcall Stop(void*, void*, int) { g_events.push_back(0); }
}  // namespace st

struct TextRecorder : ScenarioTextHost {
    std::vector<std::string> events;
    void StopAllSamples() override { events.push_back("stop"); }
    void PlayMapText(int32_t scenario, bool epilogue, const MapText&) override {
        events.push_back(std::to_string(scenario) + (epilogue ? " epilogue" : " prologue"));
    }
};
}  // namespace

// SCampaign::playScenarioPrologue / playScenarioEpilogue over every LOD campaign loaded by the image and by ours: a
// random current map (sometimes one past the scenarios: refused), campaign 2 often (its third scenario's prologue after
// the epilogue when the first two are won and the third not), random completed scenarios (sometimes fewer results than
// three). The image's MapTextStruct::play and stopAllSamples record what they were called with; the calls compared.
TEST(Diff_Campaign_ScenarioTexts) {
    const std::string game = test::OriginalDir();
    MapStand ms(game);
    if (!ms.Ready()) SKIP("no game data");
    h3::res::ExeImage exe;
    CampaignConstants k;
    if (!exe.Open(ref::ExePath()) || !LoadCampaignConstants(exe, ref::ExeFor<CampaignExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "campaign constants");
        return;
    }
    LoadContext ctx;
    ctx.constants = &k;
    ctx.header = ms.ctx;
    EntryJump play(st::kPlay, reinterpret_cast<const void*>(&st::Play));
    EntryJump stop(st::kStopAllSamples, reinterpret_cast<const void*>(&st::Stop));
    std::mt19937 r(808);
    int cases = 0, refused = 0, bad = 0, texts = 0;
    char cwd[512];
    _getcwd(cwd, sizeof cwd);
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = ms.set.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string name(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (name.size() < 4 || _stricmp(name.c_str() + name.size() - 4, ".h3c") != 0) continue;
            std::vector<uint8_t> bytes;
            if (!lod.Read(int(e), bytes)) continue;
            uint8_t* h = ImageAlloc(0x60);
            HeaderCtor(h, name.c_str());
            const bool loaded = ref::CallThis<uint8_t>(cp::kLoad, h) != 0;
            _chdir(cwd);
            const std::optional<Campaign> ours = LoadCampaign(bytes, ctx);
            if (!loaded || !ours) continue;
            const size_t n = ours->scenarios.size();
            const uint8_t* scen = VecFirst(h + 0x3c);
            for (int c = 0; c < test::Cases(24) && bad < 6; ++c) {
                CampaignState s;
                s.currentMap = int8_t(r() % (n + 1));
                s.currentCampaign = r() % 2 ? 2 : int32_t(r() % 22);
                s.results.resize(r() % 4 == 0 ? r() % 3 : n);
                for (ScenarioResult& res : s.results) res.completed = r() % 2 != 0;
                if (r() % 2 && s.results.size() >= 3) s.results[0].completed = s.results[1].completed = true;
                TextRecorder rec;
                const bool epilogue = r() % 2 != 0;
                const bool ok = epilogue ? PlayScenarioEpilogue(s, *ours, rec) : PlayScenarioPrologue(s, *ours, rec);
                ++cases;
                if (!ok) {
                    ++refused;
                    continue;
                }
                // The image's SCampaign: +2 the current map, +4 the campaign, +0x5c the scores (0x14 each, +0 done).
                std::vector<uint8_t> camp(0x80, 0);
                std::vector<uint8_t> scores(0x14 * (s.results.size() + 1), 0);
                for (size_t i = 0; i < s.results.size(); ++i) scores[i * 0x14] = s.results[i].completed;
                camp[2] = uint8_t(s.currentMap);
                std::memcpy(camp.data() + 4, &s.currentCampaign, 4);
                const uint32_t first = uint32_t(uintptr_t(scores.data())),
                               last = first + uint32_t(0x14 * s.results.size());
                std::memcpy(camp.data() + 0x60, &first, 4);
                std::memcpy(camp.data() + 0x64, &last, 4);
                std::memcpy(camp.data() + 0x68, &last, 4);
                st::g_events.clear();
                ref::CallThis<void>(epilogue ? st::kEpilogue : st::kPrologue, static_cast<void*>(camp.data()), h);
                std::vector<std::string> image;
                for (uintptr_t ev : st::g_events) {
                    if (!ev) {
                        image.push_back("stop");
                        continue;
                    }
                    std::string what = "unknown text";
                    for (size_t i = 0; i < n; ++i) {
                        const uint8_t* sp = Ptr(scen + 4 * i);
                        if (uintptr_t(Ptr(sp + 0x3c)) == ev) what = std::to_string(i) + " prologue";
                        if (uintptr_t(Ptr(sp + 0x40)) == ev) what = std::to_string(i) + " epilogue";
                    }
                    image.push_back(what);
                }
                texts += int(rec.events.size());
                if (image != rec.events && bad++ < 6) {
                    std::string d;
                    for (const std::string& x : image) d += x + "; ";
                    d += "vs ";
                    for (const std::string& x : rec.events) d += x + "; ";
                    test::Fail(__FILE__, __LINE__, name + " map " + std::to_string(s.currentMap) + " campaign " +
                                                       std::to_string(s.currentCampaign) + ": " + d);
                }
            }
        }
    }
    _chdir(cwd);
    std::printf("  %d cases (%d refused: the map or a score outside its vector), %d calls\n", cases, refused, texts);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

// OOR-12: SCampaign::getCurrentScenario GOG 0x57c780 (&m_mapScores[m_currentMap], the signed byte unchecked) over
// every current map byte (-128..127) and random score counts 0..40 (random completed flags). The image's pointer is
// first + index * 0x14 for every byte; inside the scores ours answers the score's completed flag, outside them ours
// refuses (the read leaves the vector: heap not modelled).
TEST(Diff_Campaign_CurrentScenario) {
    constexpr ref::Addr kGetCurrentScenario = {0x57cb00, 0};  // thiscall SCampaign::getCurrentScenario()
    std::mt19937 r(1212);
    int cases = 0, inside = 0, refused = 0, bad = 0;
    for (int c = 0; c < test::Cases(4000) && bad < 6; ++c) {
        CampaignState s;
        s.currentMap = int8_t(c < 256 ? c - 128 : int(r() % 256) - 128);
        s.results.resize(r() % 41);
        for (ScenarioResult& res : s.results) res.completed = r() % 2 != 0;
        std::vector<uint8_t> camp(0x80, 0);
        std::vector<uint8_t> scores(0x14 * (s.results.size() + 1), 0);
        for (size_t i = 0; i < s.results.size(); ++i) scores[i * 0x14] = s.results[i].completed;
        camp[2] = uint8_t(s.currentMap);
        const uint32_t first = uint32_t(uintptr_t(scores.data())), last = first + uint32_t(0x14 * s.results.size());
        std::memcpy(camp.data() + 0x60, &first, 4);
        std::memcpy(camp.data() + 0x64, &last, 4);
        std::memcpy(camp.data() + 0x68, &last, 4);
        const uint32_t got = uint32_t(uintptr_t(ref::CallThis<const uint8_t*>(kGetCurrentScenario, camp.data())));
        const std::optional<bool> ours = CurrentScenarioCompleted(s);
        ++cases;
        std::string why;
        if (got != first + uint32_t(int32_t(s.currentMap) * 0x14)) why = "the image's pointer is not first + map * 0x14";
        const bool imageInside = got >= first && got < last;
        if (imageInside != ours.has_value()) why = "inside the scores differs";
        else if (ours && (*reinterpret_cast<const uint8_t*>(uintptr_t(got)) != 0) != *ours) why = "completed differs";
        if (ours) ++inside;
        else ++refused;
        if (!why.empty() && bad++ < 6)
            test::Fail(__FILE__, __LINE__, "map " + std::to_string(int(s.currentMap)) + " of " +
                                               std::to_string(s.results.size()) + ": " + why);
    }
    std::printf("  %d cases (%d inside the scores, %d refused: outside them)\n", cases, inside, refused);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}
