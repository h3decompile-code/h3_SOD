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
#include "difftest/reload_both.h"
#include "difftest/save_legacy.h"
#include "h3/adv/new_day.h"
#include "h3/adv/new_week.h"
#include "h3/play/game_calls.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip.h"
#include "h3/save/load_game.h"
#include "h3/save/save_read.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif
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

using e2etest::PutWeekGlobals;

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

// A user save in the plain format the image reads, as diff_load_game.cpp (with SoD_SP loaded: header 0x1c).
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
    if (h3::mod::SodSpLoaded() && s.mapInfo.Version() == h3::save::kSodSpHeaderVersion) s.mapInfo.SetI32(0, 0x1c);
    s.hdTail.clear();
    savetest::Recording r;
    savetest::OurFile out(r);
    if (h3::save::SaveGameData(s, out) != 0) return false;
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

// GF-IO-05: the game newMap started, saved by ours and loaded back by both sides (reload_both.h); both rand() seeded
// alike afterwards (the C runtime's state is not saved).
std::string ReloadBoth(nmtest::Stand& s, uint8_t* g, h3::play::GameState& st, size_t mi, std::string& skip) {
    return e2etest::ReloadBoth(s, g, st, uint32_t(mi * 7717 + 29), skip);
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
        monthType(ee::kMonthType), monthCreature(ee::kMonthCreature), viewPlayer(ee::kViewPlayer),
        follow(ee::kFollowView);  // (game::load of the reload step writes these, as in Diff_E2E_SaveDays)
    nmtest::Saved<uint8_t> currentMask(ee::kCurrentMask), viewMask(ee::kViewMask);
    nmtest::Saved<uint32_t> localHuman(ee::kLocalHuman);
    *hold.p = 0;
    uint8_t* g = s.ls->g;
    const int days = Days();

    h3::play::GameState st;
    int bad = 0, mapsRun = 0, reloaded = 0;
    Tally t;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        if (!test::InPart(mi)) continue;  // a split test (test::PartSpec): this part's maps only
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
        if (const std::string nd = run.Compare(true); !nd.empty()) {
            if (t.skipped["newMap differs (Diff_NewMap_UserMaps)"]++ == 0)
                std::printf("  %s: newMap differs: %.300s\n", name.c_str(), nd.c_str());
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
        // GF-IO-05: the started game saved and loaded back by both sides (every map; RunDays compares the save of
        // the started game first, then the days run from the reloaded game).
        {
            const e2etest::SaveDiff d0 = e2etest::CompareSaves(g, st);
            if (!d0.bytes.empty()) {
                if (bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": the started game's save: " + d0.field + " [" + d0.bytes + "]");
                continue;
            }
            std::string skip;
            const std::string rd = ReloadBoth(s, g, st, mi, skip);
            if (!rd.empty()) {
                if (bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + rd);
                continue;
            }
            if (!skip.empty()) {
                ++t.skipped[skip];
                std::printf("  %s: %s\n", name.c_str(), skip.c_str());
            } else {
                ++reloaded;
            }
        }
        const std::string where = RunDays(s, g, st, run.ctx, days, t, frame);
        if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    Print("maps after newMap", mapsRun, days, t);
    std::printf("  GF-IO-05: %d of %zu maps on disk started, saved alike and loaded back alike by both sides\n", reloaded,
                maps.size());
    NEED_AT_LEAST("maps_run", mapsRun, 1);
    NEED_AT_LEAST("maps_reloaded", reloaded, 1);
    CHECK_EQ(bad, 0);
}
TEST_PARTS(Diff_E2E_NewMapDays);  // split by map across the suite runner's workers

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
#ifdef H3_HD_STAND
        // Each save as loaded from the menu: SoD_SP's session from the run's start on both sides (an earlier save's
        // extended format would otherwise stay set: its load hook never clears it).
        hdopt::BeginSodSpCase();
#endif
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

// GF-IO-27: game::loadGame ignores game::load's result, so after a load that fails the game goes on with the partial
// game object. Each sampled save is loaded whole on both sides, then the same save again cut (or refused) at a point
// past which the original plays on (the records, the rumours: the lists the cells index are all there) or before
// anything applies (a header version the game does not take): the image's game::load fails (-1) into its game
// object, ours LoadSaveData (-1, the partial state) then play::GoOnAfterFailedLoad; then the days run on both sides
// and both games are saved and compared after the load and after every day, as Diff_E2E_SaveDays.
TEST(Diff_E2E_FailedLoadDays) {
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
    const int days = std::min(Days(), 3);
    const bool forcedBinkLow =
        *reinterpret_cast<const int32_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))) == 2;
    const auto context = [&](h3::save::LoadContext& lc) {
        for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = g[0x20ad0 + 0x168 * p + 0xe2];
        lc.g69959c = 0;
        lc.viewPlayer = *viewPlayer.p;
        lc.objectTypes = &s.db.objectTypes;
        lc.forcedBinkLow = forcedBinkLow;
        lc.tables = &s.tables;
        lc.rus = !nmtest::Eng();
    };
    h3::play::MapResources mr;
    mr.library = &s.ls->library;
    mr.sprites = &s.st.rc;

    int bad = 0, played = 0, refused = 0, skipped = 0, zonePlayed = 0, zoneRefused = 0;
    Tally t;
    const size_t step = test::Full() ? 1 : 3;
    for (size_t fi = 0; fi < files.size(); fi += step) {
        const std::string name = files[fi].filename().string();
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], plain)) continue;
        size_t headerEnd = 0;
        {
            h3::save::SaveGameState o;
            h3::save::LoadReadContext c;
            if (h3::save::LoadSavedGameHeaderAt(plain.data(), plain.size(), headerEnd, o, c) != 0) continue;
        }
        // The cuts: inside the last record or the record count (the data's last bytes), inside the current rumour's
        // word (version 42: the grail owner, the two artifact tables and the disabled skills come before it), and a
        // header version the game does not take (19).
        struct Cut {
            const char* what;
            std::vector<uint8_t> data;
        };
        std::vector<Cut> cuts;
        cuts.push_back({"records", std::vector<uint8_t>(plain.begin(), plain.end() - 2)});
        const size_t rumour = headerEnd + 1 + 2 * h3::game::kArtifactCount + h3::game::kSecondarySkillCount;
        if (rumour + 1 < plain.size()) cuts.push_back({"rumours", std::vector<uint8_t>(plain.begin(), plain.begin() + std::ptrdiff_t(rumour + 1))});
        {
            std::vector<uint8_t> v = plain;
            v[8] = 19;  // the header's version dword (after the 8-byte magic)
            cuts.push_back({"header version 19", std::move(v)});
        }
        // Another save cut inside its tables (its header, artifact tables and disabled skills applied over this
        // game; another map size is refused: the cells are this game's).
        {
            std::vector<uint8_t> other;
            size_t otherEnd = 0;
            h3::save::SaveGameState o;
            h3::save::LoadReadContext c;
            if (PlainSave(files[(fi + 1) % files.size()], other) &&
                h3::save::LoadSavedGameHeaderAt(other.data(), other.size(), otherEnd, o, c) == 0) {
                const size_t at = otherEnd + 1 + h3::game::kArtifactCount + 7;  // inside the random artifacts' table
                if (at < other.size()) cuts.push_back({"another save's tables", std::vector<uint8_t>(other.begin(), other.begin() + std::ptrdiff_t(at))});
            }
        }
        // GF-IO-28: cuts in the lists' zone past the towns (the lists before them read whole): inside hero 0's y (a
        // partial word of type_obscuring_object::load), inside the vision, inside the universities' and the creature
        // banks' counts. The lists after the cut stay cleared (the universities, the banks): the original plays on
        // unless something reaches them, ours refuses those (ListsZoneGarbage). The same cuts of the save with its
        // universities and creature banks taken out (their cells made empty: a hacked save both sides load alike),
        // where nothing reaches the lists left empty and both games play on.
        {
            h3::save::SaveGameState o;
            h3::save::LoadReadContext c;
            if (h3::save::LoadSavedGameData(plain.data(), plain.size(), o, c, nullptr) == 0) {
                const auto zone = [&](const std::vector<uint8_t>& data, const h3::save::LoadReadContext& at,
                                      const char* const (&what)[4]) {
                    const size_t pos[4] = {at.heroPoolAt ? at.heroPoolAt + 3 : 0, at.visionAt ? at.visionAt + 5 : 0,
                                           at.universitiesAt ? at.universitiesAt + 1 : 0,
                                           at.banksAt ? at.banksAt + 1 : 0};
                    for (size_t k = 0; k < 4; ++k)
                        if (pos[k] && pos[k] < data.size())
                            cuts.push_back({what[k], std::vector<uint8_t>(data.begin(), data.begin() + std::ptrdiff_t(pos[k]))});
                };
                static const char* const kWhole[4] = {"zone: hero pool", "zone: vision", "zone: universities",
                                                      "zone: creature banks"};
                zone(plain, c, kWhole);
                const auto bankOrUniversity = [](int32_t t) {
                    return t == 104 || t == 16 || t == 24 || t == 25 || t == 84 || t == 85;
                };
                h3::save::SaveGameState v = o;
                for (h3::map::MapCell& cell : v.map.body.cells)
                    if (bankOrUniversity(cell.objectType)) cell.objectType = 0, cell.setup = 0;
                for (h3::game::HeroState& h : v.heroes)
                    if (bankOrUniversity(h.objectTypeUnder)) h.objectTypeUnder = 0, h.objectBelowSetup = 0;
                v.universities.clear();
                v.creatureBanks.clear();
                const std::vector<uint8_t> stripped = savetest::WriteLegacySave(v, 42);
                h3::save::SaveGameState so;
                h3::save::LoadReadContext sc;
                static const char* const kStripped[4] = {"zone: hero pool (no banks)", "zone: vision (no banks)",
                                                         "zone: universities (no banks)", "zone: creature banks (no banks)"};
                if (h3::save::LoadSavedGameData(stripped.data(), stripped.size(), so, sc, nullptr) == 0)
                    zone(stripped, sc, kStripped);
            }
        }
        for (const Cut& cut : cuts) {
#ifdef H3_HD_STAND
            hdopt::BeginSodSpCase();  // each case as loaded from the menu (see Diff_E2E_SaveDays)
#endif
            const std::string what = name + " (" + cut.what + ")";
            // The save whole on both sides from the same state.
            h3::save::SaveGameState before;
            savetest::ReadImageGame(g, before);
            h3::play::GameState st;
            if (!h3::play::FromSaveState(before, nullptr, st)) {
                ++skipped;
                continue;
            }
            e2etest::AdoptUnsaved(g, st.game);
            h3::save::LoadContext lc;
            context(lc);
            int ours = h3::play::LoadSaveData(plain.data(), plain.size(), st, lc, mr);
            h3::map::MemoryMapFile whole(plain);
            int image = ref::CallThis<int>(ee::kGameLoad, static_cast<void*>(g), static_cast<h3::map::MapFile*>(&whole));
            if (ours != 0 || image != 0) {
                ++skipped;
                for (h3::res::Def* d : st.game.map.map.objects.templateDefs)
                    if (d) s.st.rc.cache->Release(d);
                continue;
            }
            {
                h3::save::SaveGameState img;
                savetest::ReadImageGame(g, img);
                AdoptHeroBits(img, st);
                st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
                e2etest::AdoptLoadGarbage(g, st.game);
            }
            // The failed load on both sides, ours going on with the partial state.
            h3::save::LoadContext fc;
            context(fc);
            h3::save::SaveGameState partial;
            ours = h3::play::LoadSaveData(cut.data.data(), cut.data.size(), st, fc, mr, &partial);
            h3::map::MemoryMapFile mf(cut.data);
            image = ref::CallThis<int>(ee::kGameLoad, static_cast<void*>(g), static_cast<h3::map::MapFile*>(&mf));
            if (ours == -1) ours = h3::play::GoOnAfterFailedLoad(partial, fc, st, mr);
            const auto release = [&] {
                for (h3::res::Def* d : st.game.map.map.objects.templateDefs)
                    if (d) s.st.rc.cache->Release(d);
            };
            const bool zoneCut = std::strncmp(cut.what, "zone: ", 6) == 0;
            if (ours == h3::save::kNotReproduced) {
                if (zoneCut) ++zoneRefused;
                if (refused++ < 3 || (zoneCut && zoneRefused <= 6))
                    std::printf("  %s: refused: %s\n", what.c_str(), fc.error.c_str());
                release();
                continue;
            }
            if (image != -1 || ours != 0) {
                if (bad++ < 10)
                    test::Fail(__FILE__, __LINE__, what + ": results " + std::to_string(image) + " / " + std::to_string(ours));
                release();
                continue;
            }
            {
                h3::save::SaveGameState img;
                savetest::ReadImageGame(g, img);
                AdoptHeroBits(img, st);
                st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
                // The header's stack bytes the applied header brought, the objects' draws (the image's rand() in
                // loadMapObjects; the app makes ours) and the quests' garbage words, as after a whole load.
                e2etest::AdoptLoadGarbage(g, st.game);
            }
            ++played;
            if (zoneCut) ++zonePlayed;
            PutWeekGlobals(st.game);
            const uint32_t seed = uint32_t(fi * 7717 + 31);
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            st.game.rng.Seed(seed);
            NewMapContext ctx;
            LoadedContext(s, ctx, st.currentPlayer);
            t.current = what;
            const std::string where = RunDays(s, g, st, ctx, days, t, frame);
            release();
            if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, what + ": " + where);
        }
    }
    Print("games after a failed load", played, days, t);
    std::printf("  %d refused as not reproduced, %d skipped (the whole load not alike)\n", refused, skipped);
    std::printf("  the lists' zone: %d played on, %d refused\n", zonePlayed, zoneRefused);
    CHECK(played > 0);
    CHECK_EQ(bad, 0);
}
