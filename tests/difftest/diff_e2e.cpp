// The end-to-end tests of the integration (h3/play/game_state.h): the game as a whole, compared through the saved game.
//  - Diff_E2E_NewMapDays: on the test maps game::newMap runs on both sides (newmap_stand.h: the image's own newMap on
//    its game object, ours on the shared state); then day after day — game::perDay with perWeek and perMonth on both
//    sides (the image's perMonth's completeDraw is a no-op) — and after newMap and after every day both games are
//    saved: the image's game::save of its own game object against SaveFromState of ours, byte for byte (the stack
//    bytes the format leaves undefined masked). The first differing day and the first part of the save that differs
//    are reported. Our state's fields the shared model does not own come from the image's game object as it was
//    before newMap (both sides' input), so a field newMap or a day writes that the model misses shows up here.
//  - Diff_E2E_SaveDays: the test saves (every 8th unless H3_FULL; converted to the plain format, no HD hooks run)
//    loaded by the image's game::load into its game object and by ours into the shared state (LoadSaveData: game::load
//    then FromSaveState), from the same state before; then the days as above, saved and compared after the load and
//    after every day.
// Counters: maps / saves run, days saved alike, the first differing day per category.
#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "difftest/e2e_stand.h"
#include "difftest/whole_compare.h"
#include "difftest/newmap_stand.h"
#include "h3/adv/new_day.h"
#include "h3/adv/new_week.h"
#include "h3/play/game_calls.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip.h"
#include "h3/save/load_game.h"
#include "h3/save/save_read.h"
#include "test.h"

using namespace h3::map;
using h3mtest::At;

namespace {

namespace ee {
constexpr ref::Addr kPerDay = {0x4c7ca0, 0x4c7da0};          // thiscall game::perDay()
constexpr ref::Addr kPerMonth = {0x4c8c00, 0x4c8d00};        // thiscall game::perMonth()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0x40f8d0};    // thiscall advManager::completeDraw(bool)
constexpr ref::Addr kHoldWeekMonth = {0x697308, 0x696328};   // i32
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0}, kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4}, kMonthCreature = {0x697798, 0x6967b8};
constexpr ref::Addr kG69955c = {0x69955c, 0x698584};         // u8
constexpr ref::Addr kGameLoad = {0x4bca60, 0x4bcb60};        // thiscall game::load(TAbstractFile*) -> int
constexpr ref::Addr kCurrentMask = {0x69cd10, 0x69bd34};     // u8
constexpr ref::Addr kViewPlayer = {0x6977dc, 0x6967fc};      // i32
constexpr ref::Addr kViewMask = {0x69cd08, 0x69bd2c};        // u8
constexpr ref::Addr kLocalHuman = {0x698a10, 0x697a30};      // u32
constexpr ref::Addr kFollowView = {0x69959c, 0x6985c4};      // i32
constexpr ref::Addr kMapWidth = {0x6783c8, 0x6773e8};        // i32 (the height follows)
constexpr ref::Addr kHumanFlags = {0x69fe00, 0x69ee1c};      // u32[8]
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};    // double[4]
}  // namespace ee

int g_draws = 0;
void __fastcall NoDraw(void*, void*, int) { ++g_draws; }

// The image's perDay; false if it faulted.
int FaultFilter(EXCEPTION_POINTERS* e) {
    std::printf("  the image's perDay faulted: code %08lx at %p", e->ExceptionRecord->ExceptionCode,
                e->ExceptionRecord->ExceptionAddress);
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
        std::printf(" (%s %08lx)", e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
                    static_cast<unsigned long>(e->ExceptionRecord->ExceptionInformation[1]));
    std::printf("\n");
    return EXCEPTION_EXECUTE_HANDLER;
}

bool ImagePerDay(uint8_t* g) {
    __try {
        ref::CallThis<void>(ee::kPerDay, static_cast<void*>(g));
        return true;
    } __except (FaultFilter(GetExceptionInformation())) {
        return false;
    }
}

using e2etest::AdoptGarbage;
using e2etest::AdoptHeroBits;

int Days() {
    const char* e = std::getenv("H3_E2E_DAYS");
    if (e && *e) return std::atoi(e);
    return test::Full() ? 30 : 9;
}

// The counters of a run.
struct Tally {
    int saved = 0, daysAlike = 0, allDays = 0, rumourFrames = 0;
    std::string current;  // the map or save running
    std::map<std::string, int> skipped, firstDiff;
};

// Both games saved and compared after the start and after each of `days` days (perDay on both sides). "" or where
// they first differ.
std::string RunDays(nmtest::Stand& s, uint8_t* g, h3::play::GameState& st, NewMapContext& ctx, int days, Tally& t,
                    e2etest::RumourFrame& frame) {
    ctx.categoryStat = h3::play::CategoryStatCall(st.game, s.tables);
    h3::adv::WeekContext wc;
    wc.game = &ctx;
    h3::adv::NewDayContext dc;
    dc.tables = &s.tables;
    dc.levelConstants = &s.levelConsts;
    dc.townConstants = &s.townConsts;
    dc.currentPlayer = ctx.currentPlayer;
    dc.activePlayer = ctx.activePlayer;
    dc.week = &wc;
    int ends = 0;
    dc.checkEndGame = [&ends] {
        ++ends;
        return 0;
    };
    for (int day = 0;; ++day) {
        const e2etest::SaveDiff d = e2etest::CompareSaves(g, st);
        ++t.saved;
        if (!d.bytes.empty()) {
            std::string key = d.field.empty() ? "?" : d.field.substr(0, d.field.find(" ("));
            while (!key.empty() && (std::isdigit(uint8_t(key.back())) || key.back() == ' ')) key.pop_back();
            ++t.firstDiff[key];
            return "day " + std::to_string(day) + ": " + (d.field.empty() ? "?" : d.field) + " [" + d.bytes + "]";
        }
        {  // the whole game object and the globals beyond what the save holds
            const std::string w = wholecmp::CompareGame(g, st);
            if (!w.empty()) {
                ++t.firstDiff["whole: " + w.substr(0, w.find(':'))];
                return "day " + std::to_string(day) + ": whole: " + w;
            }
        }
        if (day > 0) ++t.daysAlike;
        if (day == days) {
            ++t.allDays;
            return {};
        }
        // The image first: setSpecialRumour's uninitialized frame (if it is read) comes from its run.
        frame.Reset();
        const bool imageRan = ImagePerDay(g);
        ctx.uninitializedStats = [&t, &frame]() -> std::optional<std::array<int32_t, kPlayerCount>> {
            std::optional<std::array<int32_t, kPlayerCount>> v = frame.Values();
            if (v) ++t.rumourFrames;
            return v;
        };
        const int ours = h3::adv::PerDay(st.game, dc);
        ctx.uninitializedStats = nullptr;
        if (ours != 0) {
            const std::string why =
                std::string("perDay not reproduced") + (wc.failedStep ? std::string(" at ") + wc.failedStep : "") +
                (imageRan ? "" : " (the image's perDay faulted)");
            ++t.skipped[why];
            std::printf("  %s: day %d: %s\n", t.current.c_str(), day, why.c_str());
            return {};
        }
        if (!imageRan) {
            ++t.skipped["perDay faulted in the image"];
            std::printf("  %s: day %d: perDay faulted in the image\n", t.current.c_str(), day);
            return {};
        }
        {  // the heroes the week releases from the taverns get new stack bits in their position words, and so does a
           // boat the days append (seen at the end of a month on 30-day runs)
            h3::save::SaveGameState img;
            savetest::ReadImageGame(g, img);
            AdoptHeroBits(img, st);
            st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
        }
    }
}

void Print(const char* what, int runs, int days, const Tally& t) {
    std::printf("  %d %s, %d saves compared, %d days saved alike (%d each), %d alike every day, %d month draws\n", runs,
                what, t.saved, t.daysAlike, days, t.allDays, g_draws);
    std::printf("  %d special rumours sorted the image's uninitialized frame\n", t.rumourFrames);
    for (const auto& e : t.skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    for (const auto& e : t.firstDiff) std::printf("  first difference: %s: %d\n", e.first.c_str(), e.second);
}

// The week and month globals are not saved: both sides start from ours.
void PutWeekGlobals(const NewMapGame& g) {
    *At<int32_t>(ee::kWeekType) = g.weekType;
    *At<int32_t>(ee::kWeekCreature) = g.weekCreature;
    *At<int32_t>(ee::kMonthType) = g.monthType;
    *At<int32_t>(ee::kMonthCreature) = g.monthCreature;
}

std::vector<std::filesystem::path> UserSaves(const std::string& game) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(game, ec)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".gm1") out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return test::Sample(out);
}

// A user save in the plain format the image reads (no HD/SoD_SP hooks run in the stand), as diff_load_game.cpp.
bool PlainSave(const std::filesystem::path& file, std::vector<uint8_t>& plain) {
    std::ifstream f(file, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    h3::res::GzReader gz;
    gz.OpenMemory(bytes.data(), bytes.size());
    h3::save::SaveGameState s;
    if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::HdSodSp, s, nullptr,
                                nullptr) != 0)
        return false;
    s.sodSpCounts = false;
    s.hdTail.clear();
    savetest::Recording r;
    savetest::OurFile out(r);
    if (h3::save::SaveGame(s, out) != 0) return false;
    plain = std::move(r.data);
    return true;
}

// The context of the steps after a load: as MapRun's for newMap (the tables, texts, the library and resources).
void LoadedContext(nmtest::Stand& s, NewMapContext& ctx, int32_t currentPlayer) {
    h3mtest::LoadMapStand& ls = *s.ls;
    ctx.tables = &s.tables;
    ctx.levelConstants = &s.levelConsts;
    ctx.townConstants = &s.townConsts;
    ctx.banks = &s.db.creatureBanks;
    ctx.objectTypes = &s.db.objectTypes;
    ctx.townNames = &s.townNames;
    ctx.load.scenario.header = s.st.ctx;
    MapObjectsReadContext& mo = ctx.load.map.objects;
    mo.templates.lods = &s.st.set;
    mo.templates.types = &ls.types;
    mo.templates.objectNames = &ls.objNames;
    mo.resources = &s.st.rc;
    mo.objects.resourceMode = 3;
    mo.objects.seerHut = &ls.texts.seerHut;
    ctx.load.map.library = &ls.library;
    ctx.questTexts = &s.questTexts;
    ctx.cannedRumours = &s.canned;
    ctx.general = &s.general;
    ctx.terrainTexts = s.terrains;
    ctx.humanPlayerName = nmtest::Eng() ? kHumanPlayerNameEng : kHumanPlayerNameRus;
    ctx.rus = !nmtest::Eng();
    ctx.currentPlayer = currentPlayer;
    ctx.activePlayer = true;
    ctx.replaying = false;
}

}  // namespace

TEST(Diff_E2E_NewMapDays) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(ee::kPerMonth, ee::kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    e2etest::RumourFrame frame;
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> hold(ee::kHoldWeekMonth), weekType(ee::kWeekType), weekCreature(ee::kWeekCreature),
        monthType(ee::kMonthType), monthCreature(ee::kMonthCreature);
    *hold.p = 0;
    uint8_t* g = s.ls->g;
    const int days = Days();

    h3::play::GameState st;
    int bad = 0, mapsRun = 0;
    Tally t;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, st.game, mi, name, gz.Data());
        // The input state of both sides: what the shared model does not own comes from the image's game object now.
        h3::save::SaveGameState before;
        savetest::ReadImageGame(g, before);
        e2etest::AdoptVisits(before, st.game);
        const nmtest::MapRun::Status rs = run.Run();
        if (rs != nmtest::MapRun::kRan) {
            // kNotLoaded: the header reader refuses the file as the original's does (another format, e.g. 0x33).
            const std::string why = rs == nmtest::MapRun::kNotLoaded ? "header refused (as the original)"
                                    : rs == nmtest::MapRun::kFaulted ? "newMap faulted in the image"
                                                                     : std::string("newMap not reproduced at ") +
                                                                           (run.ctx.failedStep ? run.ctx.failedStep : "?");
            ++t.skipped[why];
            std::printf("  %s: %s\n", name.c_str(), why.c_str());
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++t.skipped["newMap differs (Diff_NewMap_UserMaps)"];
            continue;
        }
        ++mapsRun;
        st.rest = before;
        h3::play::ResetObjectExtras(st);
        AdoptGarbage(g, st);
        st.currentPlayer = *At<int32_t>(nmtest::nm::kCurrentPlayer);
        st.g69955c = *At<uint8_t>(ee::kG69955c);
        PutWeekGlobals(st.game);
        t.current = name;
        const std::string where = RunDays(s, g, st, run.ctx, days, t, frame);
        if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    Print("maps after newMap", mapsRun, days, t);
    CHECK(mapsRun > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_E2E_SaveDays) {
    const std::vector<std::filesystem::path> files = UserSaves(test::OriginalDir());
    if (files.empty()) SKIP("no saved games");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(ee::kPerMonth, ee::kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    e2etest::RumourFrame frame;
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> hold(ee::kHoldWeekMonth), weekType(ee::kWeekType), weekCreature(ee::kWeekCreature),
        monthType(ee::kMonthType), monthCreature(ee::kMonthCreature), viewPlayer(ee::kViewPlayer),
        follow(ee::kFollowView);
    nmtest::Saved<uint8_t> currentMask(ee::kCurrentMask), viewMask(ee::kViewMask);
    nmtest::Saved<uint32_t> localHuman(ee::kLocalHuman);
    *hold.p = 0;
    *follow.p = 0;
    uint8_t* g = s.ls->g;
    const int days = Days();
    const bool forcedBinkLow =
        *reinterpret_cast<const int32_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))) == 2;

    int bad = 0, loaded = 0, notReproduced = 0, imageFailed = 0;
    Tally t;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], plain)) {
            ++t.skipped["not read"];
            continue;
        }
        // Both sides from the same state: ours is the image's game object as it is now.
        h3::save::SaveGameState before;
        savetest::ReadImageGame(g, before);
        h3::play::GameState st;
        if (!h3::play::FromSaveState(before, nullptr, st)) {
            ++t.skipped["the state before does not convert"];
            continue;
        }
        e2etest::AdoptUnsaved(g, st.game);
        h3::save::LoadContext lc;
        for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = g[0x20ad0 + 0x168 * p + 0xe2];
        lc.g69959c = 0;
        lc.viewPlayer = *viewPlayer.p;
        lc.objectTypes = &s.db.objectTypes;
        lc.forcedBinkLow = forcedBinkLow;
        lc.tables = &s.tables;
        lc.rus = !nmtest::Eng();
        h3::play::MapResources mr;
        mr.library = &s.ls->library;
        mr.sprites = &s.st.rc;
        const int ours = h3::play::LoadSaveData(plain.data(), plain.size(), st, lc, mr);
        h3::map::MemoryMapFile mf(plain);
        const int image =
            ref::CallThis<int>(ee::kGameLoad, static_cast<void*>(g), static_cast<h3::map::MapFile*>(&mf));
        if (ours == h3::save::kNotReproduced) {
            if (notReproduced++ < 3) std::printf("  %s: not reproduced: %s\n", name.c_str(), lc.error.c_str());
            continue;
        }
        if (image != 0 || ours != 0) {
            if (image != 0 && ours != 0)
                ++imageFailed;
            else if (bad++ < 10)
                test::Fail(__FILE__, __LINE__,
                           name + ": load results " + std::to_string(image) + " / " + std::to_string(ours));
            continue;
        }
        ++loaded;
        {  // game::load gives the heroes' and boats' position words new stack bits (as Diff_LoadGame_UserSaves masks)
            h3::save::SaveGameState img;
            savetest::ReadImageGame(g, img);
            AdoptHeroBits(img, st);
            st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
            e2etest::AdoptLoadGarbage(g, st.game);
        }
        PutWeekGlobals(st.game);
        // The C runtime's rand() is not saved: both sides from the same seed.
        const uint32_t seed = uint32_t(fi * 7717 + 13);
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        st.game.rng.Seed(seed);
        NewMapContext ctx;
        LoadedContext(s, ctx, st.currentPlayer);
        t.current = name;
        const std::string where = RunDays(s, g, st, ctx, days, t, frame);
        for (h3::res::Def* d : st.game.map.map.objects.templateDefs)
            if (d) s.st.rc.cache->Release(d);
        if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    Print("saves loaded", loaded, days, t);
    std::printf("  %d not reproduced by our load, %d failed on both sides\n", notReproduced, imageFailed);
    CHECK(loaded > 0);
    CHECK_EQ(bad, 0);
}
