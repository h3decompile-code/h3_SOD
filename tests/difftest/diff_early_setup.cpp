// Integration diff test of the earlySetup data chain (h3/game/database.h): 57 steps in the original's order and
// initializeCampaignMapTraitsTable on both sides; after each step, the result and the resource cache state for all
// involved files (whether the resource exists and its ref). Table contents are checked by Diff_Traits/Diff_Texts.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/game/database.h"
#include "test.h"

using namespace h3::res;
using h3::game::EarlySetupStep;

// The image's text tables (GOG 0x6a52d0..0x6a80a4: text.cpp's pointers into the cached text files, the help texts,
// g_mineEventText, ...) back to what a fresh image holds (the exe file's bytes; the .bss zero), after a test took the
// text files out of the image's cache: the pointers were left into freed memory, and a later Diff_TownMarket's
// doFreelancersGuild formatted a freed building name (g_specialBuildingNames) into g_text and ran over the globals
// after it (g_inCampaign, g_weekType, ...; freeze 2026-12-15, the process died in ComparePlacedCells).
namespace difftexts {
void RestoreImageTexts(const ExeImage& exe) {
    if (ref::CurrentBuild() != ref::Build::Gog) return;
    for (uint32_t va = 0x6a52d0; va < 0x6a80a4; va += 4) {
        const uint32_t v = exe.U32(va);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(va)), &v, 4);
    }
}
}  // namespace difftexts

using difftexts::RestoreImageTexts;

namespace {
bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
void* RefCached(const char* key) {
    for (const ref::RefCacheEntry& e : ref::RefCacheItems())
        if (_stricmp(e.key.c_str(), key) == 0) return e.item;
    return nullptr;
}
void RefPurge(const char* key) {
    for (int guard = 0; guard < 100; ++guard) {
        void* item = RefCached(key);
        if (!item) return;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
    }
}
int RefRefs(void* item) {
    int v;
    std::memcpy(&v, static_cast<uint8_t*>(item) + 0x18, 4);
    return v;
}

// Original functions for steps 1..57 (fastcall() -> u8; #25 is void).
const ref::Addr kStep[58] = {
    {0, 0},
    {0x5b9460, 0x5b9540}, {0x5b9480, 0x5b9560}, {0x56c6b0, 0x56c3e0}, {0x5b94c0, 0x5b95a0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x5b94f0, 0x5b95d0}, {0x5b9540, 0x5b9620},
    {0x5b9610, 0x5b96f0}, {0x5b9640, 0x5b9720}, {0x5b9680, 0x5b9760}, {0x5b96b0, 0x5b9790}, {0x5b96e0, 0x5b97c0},
    {0x5b9730, 0x5b9810}, {0x5b9760, 0x5b9840}, {0x47a460, 0x47aae0}, {0x405cb0, 0x405cd0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x47abc0, 0x47b240}, {0x41b6b0, 0x41b5c0},
    {0x44ca20, 0x44d2d0}, {0x59e390, 0x59e520}, {0x4e6850, 0x4e6530}, {0x4e69d0, 0x4e66b0}, {0x4d74b0, 0x4d71c0},
    {0x4e6bc0, 0x4e68a0}, {0x5c18c0, 0x5c1ca0}, {0x577dd0, 0x577a70}, {0x577e00, 0x577aa0}, {0x577e30, 0x577ad0},
    {0x405d10, 0x405d30}, {0x462570, 0x462b20}, {0x5b9c20, 0x5b9d00}, {0x50ca00, 0x50c6d0}, {0x5b97c0, 0x5b98a0},
    {0x5b9850, 0x5b9930}, {0x5b98e0, 0x5b99c0}, {0x5b9970, 0x5b9a50}, {0x4d7410, 0x4d7120}, {0x5b99f0, 0x5b9ad0},
    {0x5b9a30, 0x5b9b10}, {0x5b9a60, 0x5b9b40}, {0x5b9a90, 0x5b9b70}, {0x5b9ac0, 0x5b9ba0}, {0x5b9b00, 0x5b9be0},
    {0x5b9b30, 0x5b9c10}, {0x5b9b70, 0x5b9c50}, {0x5b9bb0, 0x5b9c90}, {0x5b9bf0, 0x5b9cd0}, {0x5fff20, 0x600150},
    {0x5ba030, 0x5ba110}, {0x45de30, 0x45e3e0}};
constexpr ref::Addr kMapTraits = {0x45dac0, 0x45e070};
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180}, kArtCombosCtor = {0x44c630, 0x44cee0};
constexpr ref::Addr kHighScoreMgr = {0x69941c, 0x698444};

const char* const kKeys[] = {
    "genrltxt.txt", "campbttn.txt", "seerhut.txt", "mineevnt.txt", "advevent.txt", "artevent.txt", "randsign.txt",
    "randtvrn.txt", "regions.txt", "CampHigh.txt", "terrname.txt", "objnames.txt", "restypes.txt", "minename.txt",
    "plcolors.txt", "priskill.txt", "skilllev.txt", "crbanks.txt", "crgen1.txt", "crgen4.txt", "crtraits.txt",
    "artraits.txt", "artslots.txt", "sptraits.txt", "hotraits.txt", "hctraits.txt", "ballist.txt", "movement.txt",
    "sstraits.txt", "building.txt", "vcdesc.txt", "lcdesc.txt", "turndur.txt", "xtrainfo.txt", "walls.txt", "Help.txt",
    "cranim.txt", "bldgneut.txt", "bldgspec.txt", "dwelling.txt", "townname.txt", "HeroSpec.txt", "HeroBios.txt",
    "CastInfo.txt", "TvrnInfo.txt", "HallInfo.txt", "TCommand.txt", "Overview.txt", "HeroScrn.txt", "CampDiag.txt",
    "Credits.txt", "TentColr.txt", "jktext.txt", "Arraytxt.txt", "CmpMusic.txt", "camptext.txt"};
}  // namespace

TEST(Diff_EarlySetupData) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no game data");
    ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 3;
    const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
    h3::game::GameDatabase db;

    for (const char* k : kKeys) RefPurge(k);
    // Before earlySetup the game has already run static constructors (_cinit) and initMainClasses (highScoreManager).
    ref::CallCdecl<void>(kArtMasksCtor);
    ref::CallCdecl<void>(kArtCombosCtor);
    std::vector<uint8_t> highScores(0x8d4, 0);
    const uint32_t mgr = uint32_t(uintptr_t(highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &mgr, 4);

    int bad = 0;
    auto compareCache = [&](const std::string& when) {
        for (const char* k : kKeys) {
            void* theirs = RefCached(k);
            const ResourceItem* ours = cache.Find(k);
            if ((theirs != nullptr) != (ours != nullptr) || (theirs && RefRefs(theirs) != ours->Refs())) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, when + ": " + k + " ref " + (theirs ? std::to_string(RefRefs(theirs)) : "-") +
                                                       " vs " + (ours ? std::to_string(ours->Refs()) : "-"));
                return;
            }
        }
    };
    for (int s = int(EarlySetupStep::GeneralText); s <= int(EarlySetupStep::Last); ++s) {
        bool theirs = true;
        if (s == int(EarlySetupStep::ObjectTypes)) ref::CallFast<void>(kStep[s]);
        else theirs = ref::CallFast<uint8_t>(kStep[s]) != 0;
        const bool ours = h3::game::RunEarlySetupStep(EarlySetupStep(s), ctx, exe, layout, db);
        if ((theirs != ours || !ours) && bad++ < 8) test::Fail(__FILE__, __LINE__, "step " + std::to_string(s) + ": result");
        compareCache("after step " + std::to_string(s));
    }
    const bool theirs = ref::CallFast<uint8_t>(kMapTraits) != 0;
    const bool ours = h3::game::RunTextInit(h3::game::TextInit::CampaignMapTraits, ctx, exe, layout.texts, db.texts);
    CHECK(theirs && ours);
    compareCache("after MapTraits");

    int held = 0;
    for (const char* k : kKeys) held += cache.Find(k) != nullptr;
    std::printf("  57 steps + MapTraits: %d files cached (walls %s, HeroSpec %s), creatures %zu, artifacts %zu, spells %zu\n",
                held, db.wallsTxt ? "held" : "no", db.heroSpecTxt ? "held" : "no", db.creatures.size(),
                db.artifacts.size(), db.spells.size());

    for (const char* k : kKeys) RefPurge(k);
    RestoreImageTexts(exe);
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &zero, 4);
    CHECK_EQ(bad, 0);
}

// GF-IO-15: the chain's loaders over an edited LOD - a table removed or cut short. Both sides read the tables from a
// temporary folder (the GOG/ENG "file from disk" branch, g_resourcePath's prefix) and from no archive: the image's
// h3bitmap.lod slot holds the empty h3pbitma.lod slot's object for the test (resource mode 2 walks only that slot), ours
// an empty LodSet. (a) Every file of the chain removed in turn, every step run: the step's result (0: earlySetup's
// shutDown "Initialization failed!"), a throw (objnames.txt: TRuntimeError, nothing catches it) or a fault, and the
// "could not find" reports. (b) The spreadsheet tables cut to every line count below their own: the step's result.
// At the end the image's tables are loaded again from the full files.
namespace {
namespace gfio15 {
constexpr ref::Addr kReportTyped = {0x559750, 0x5599e0};  // fastcall(caller, type, [name]): "could not find" box
constexpr ref::Addr kSetDataPrefix = {0x55a800, 0};       // fastcall(path): the "file from disk" prefix
using Miss = std::tuple<std::string, int, std::string>;
std::vector<Miss> g_miss;
void __fastcall RecordMiss(const char* func, int type, const char* name) {
    g_miss.emplace_back(func ? func : "", type, name ? name : "");
}
struct EntryJump {
    uint8_t* p;
    uint8_t saved[5];
    EntryJump(uint32_t from, const void* to) : p(reinterpret_cast<uint8_t*>(uintptr_t(from))) {
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    ~EntryJump() { std::memcpy(p, saved, 5); }
};
struct Outcome {
    bool ok = false, threw = false;
    uint32_t fault = 0;
    std::vector<Miss> miss;
    bool operator==(const Outcome& o) const { return ok == o.ok && threw == o.threw && miss == o.miss; }
};
std::string Describe(const Outcome& o) {
    std::string s = o.fault ? "fault" : o.threw ? "throw" : o.ok ? "ok" : "0";
    for (const Miss& m : o.miss) s += " [" + std::get<0>(m) + " " + std::get<2>(m) + "]";
    return s;
}
}  // namespace gfio15
}  // namespace

TEST(Diff_GfIo15_EditedTables) {
    using namespace gfio15;
    namespace fs = std::filesystem;
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no game data");
    if (set.Lod(4).IsOpen()) SKIP("an installation with h3pbitma.lod");
    ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    const int savedMode = ref::RefMode();
    const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
    ref::CallCdecl<void>(kArtMasksCtor);
    ref::CallCdecl<void>(kArtCombosCtor);
    std::vector<uint8_t> highScores(0x8d4, 0);
    const uint32_t mgr = uint32_t(uintptr_t(highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &mgr, 4);

    // The chain's files as h3bitmap.lod holds them.
    std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
    for (const char* k : kKeys) {
        const int i = set.Lod(0).FindIndex(k);
        std::vector<uint8_t> d;
        if (i >= 0 && set.Lod(0).Read(i, d)) files.push_back({k, d});
    }
    const fs::path dir = fs::temp_directory_path() / test::TempName("h3_difftest_gfio15");
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto write = [&](const std::string& name, const uint8_t* p, size_t n) {
        std::ofstream f(dir / name, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(p), std::streamsize(n));
    };
    for (const auto& [name, d] : files) write(name, d.data(), d.size());
    const std::string prefix = dir.string() + "\\";
    ref::CallFast<void>(kSetDataPrefix, prefix.c_str());

    uint8_t* const slots = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(ref::addr::kLodArray)));
    const size_t stride = ref::addr::kLodStride;
    const std::vector<uint8_t> slot0(slots, slots + stride), slot4(slots + 4 * stride, slots + 5 * stride);
    std::memcpy(slots, slot4.data(), stride);  // h3bitmap.lod's slot: an archive that holds nothing
    ref::SetRefMode(2);
    LodSet none;
    EntryJump report(uint32_t(kReportTyped), reinterpret_cast<const void*>(&RecordMiss));
    throwcatch::ThrowCatcher catcher;

    const int kMapTraitsStep = int(EarlySetupStep::Last) + 1;
    auto theirs = [&](int s) {
        for (const char* k : kKeys) RefPurge(k);
        Outcome o;
        g_miss.clear();
        bool returned = false;
        uint8_t r = 0;
        o.fault = throwcatch::CallGuarded([&] {
            if (s == int(EarlySetupStep::ObjectTypes)) {
                ref::CallFast<void>(kStep[s]);
                r = 1;
            } else {
                r = ref::CallFast<uint8_t>(s == kMapTraitsStep ? kMapTraits : kStep[s]);
            }
            returned = true;
        });
        o.threw = !returned && !o.fault;
        o.ok = returned && r != 0;
        o.miss = g_miss;
        return o;
    };
    auto ours = [&](int s) {
        ResourceCache cache;
        ResourceContext ctx;
        ctx.cache = &cache;
        ctx.lods = &none;
        ctx.mode = 2;
        ctx.diskPrefix = prefix;
        Outcome o;
        ctx.onMissing = [&](const char* f, int t, const char* n) { o.miss.emplace_back(f ? f : "", t, n ? n : ""); };
        auto db = std::make_unique<h3::game::GameDatabase>();
        if (s == kMapTraitsStep)
            o.ok = h3::game::RunTextInit(h3::game::TextInit::CampaignMapTraits, ctx, exe, layout.texts, db->texts);
        else
            o.ok = h3::game::RunEarlySetupStep(EarlySetupStep(s), ctx, exe, layout, *db, &o.threw);
        return o;
    };
    int bad = 0, compared = 0, failedSteps = 0, throws = 0, cuts = 0, cutFails = 0, pastCuts = 0;
    auto compare = [&](const std::string& what, int s, bool cut, bool past = false) {
        const Outcome t = theirs(s), m = ours(s);
        ++compared;
        if (!t.ok || past) (cut ? cutFails : failedSteps)++;  // past: counted alike in any test order
        throws += t.threw;
        // A fault of the image (a read the edited table leaves wild) needs a refusal of ours. past: the image's row
        // check passes and it reads rows past its line vector - heap memory whatever an earlier test left there (it
        // faulted alone and succeeded after other tests); ours refuses that whatever the image did.
        pastCuts += past;
        const bool same = past ? !m.ok : t.fault ? !m.ok : t == m;
        if (!same && bad++ < 12)
            test::Fail(__FILE__, __LINE__, what + ", step " + std::to_string(s) + ": image " + Describe(t) + ", ours " +
                                               Describe(m));
    };
    // The full files first: every step succeeds on both sides.
    for (int s = int(EarlySetupStep::GeneralText); s <= kMapTraitsStep; ++s) compare("full files", s, false);
    // (a) each file removed.
    for (const auto& [name, d] : files) {
        fs::remove(dir / name);
        for (int s = int(EarlySetupStep::GeneralText); s <= kMapTraitsStep; ++s) compare(name + " removed", s, false);
        write(name, d.data(), d.size());
    }
    // (b) the spreadsheets cut short: the first n lines kept, for every n below the file's own line count (a sample
    // of them in the default run, always the last eight).
    // pastFrom..pastTo: the line counts the original's row check lets through although the loader reads rows past
    // them (crtraits: at least 179 rows, rows up to 184 read; cranim: 179, up to 183; walls: 179, up to 180 -
    // 9 towns x (2 + 18 sections) after row 1; building: no row check at all, rows up to 266 read; crbanks:
    // initializeCreatureBankTraits GOG 0x47ab30 checks 13 rows and reads rows 2..45, 11 banks x 4 levels - a cut at 44
    // lines passed alone and failed after other tests, 2026-12-14).
    const struct {
        const char* name;
        EarlySetupStep step;
        size_t pastFrom = 0, pastTo = 0;
    } kSheets[] = {{"crbanks.txt", EarlySetupStep::CreatureBanks, 13, 45},   {"crtraits.txt", EarlySetupStep::Creatures, 179, 184},
                   {"artraits.txt", EarlySetupStep::Artifacts},      {"artslots.txt", EarlySetupStep::Artifacts},
                   {"sptraits.txt", EarlySetupStep::Spells},         {"hotraits.txt", EarlySetupStep::Heroes},
                   {"hctraits.txt", EarlySetupStep::HeroClasses},    {"ballist.txt", EarlySetupStep::Ballistics},
                   {"movement.txt", EarlySetupStep::Ballistics},     {"sstraits.txt", EarlySetupStep::SecondarySkills},
                   {"building.txt", EarlySetupStep::BuildingCosts, 0, 266},  {"walls.txt", EarlySetupStep::Walls, 179, 180},
                   {"cranim.txt", EarlySetupStep::CreatureAnimations, 179, 183}, {"HeroSpec.txt", EarlySetupStep::HeroSpecialties}};
    for (const auto& sheet : kSheets) {
        const std::vector<uint8_t>* d = nullptr;
        for (const auto& f : files)
            if (f.first == sheet.name) d = &f.second;
        if (!d) continue;
        std::vector<size_t> ends;  // the end of each line (after its '\n')
        for (size_t i = 0; i < d->size(); ++i)
            if ((*d)[i] == '\n') ends.push_back(i + 1);
        for (size_t n = 0; n < ends.size(); ++n) {
            if (!test::Full() && n + 8 < ends.size() && n % 5 != 0) continue;
            write(sheet.name, d->data(), n ? ends[n - 1] : 0);
            ++cuts;
            compare(std::string(sheet.name) + " cut to " + std::to_string(n) + " lines", int(sheet.step), true,
                    n >= sheet.pastFrom && n <= sheet.pastTo && sheet.pastTo != 0);
        }
        write(sheet.name, d->data(), d->size());
    }
    // The folder's files leave the image's cache, its archive, mode and prefix come back, and each step runs once more
    // from the installed archives. Each run purges the files first, so the tables of the earlier steps point into
    // freed entries afterwards: the files leave the cache again and the text tables are what a fresh image holds
    // (g_mineEventText: the stands after this one compare it with their own table; a fresh process leaves it empty).
    for (const char* k : kKeys) RefPurge(k);
    std::memcpy(slots, slot0.data(), stride);
    ref::SetRefMode(savedMode);
    ref::CallFast<void>(kSetDataPrefix, "");
    for (int s = int(EarlySetupStep::GeneralText); s <= kMapTraitsStep; ++s) {
        const Outcome o = theirs(s);
        if (!o.ok || o.fault) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "the image's step " + std::to_string(s) + " from the installed archives");
        }
    }
    for (const char* k : kKeys) RefPurge(k);
    RestoreImageTexts(exe);
    std::error_code ec;
    fs::remove_all(dir, ec);
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &zero, 4);
    std::printf("  %zu files: %d step runs compared, %d failed with a file removed (%d threw), %d cuts (%d failed, %d "
                "read past the lines: ours refused)\n",
                files.size(), compared, failedSteps, throws, cuts, cutFails, pastCuts);
    CHECK(throws >= 1);
    CHECK(cutFails >= 14);
    CHECK_EQ(bad, 0);
}
