// Diff test of loading a saved game (h3/save/load_game.*): the test saves, converted to the plain format the image
// reads (no HD/SoD_SP hooks run in the stand), are loaded by the image's own game::load into a game object made by
// game::game and by ours; the image's state is read back (ReadImageGame) and both states are written with SaveGame
// and compared byte for byte, together with what game::load rebuilds beyond the save. The older versions it takes
// are written from the same states (save_legacy.h) and loaded on both sides from the game the previous load left;
// the error paths (refused versions, early ends, gzip errors, bad records) are compared by their results.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/game/database.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"
#include "difftest/save_legacy.h"
#include "difftest/read_sites.h"
#include "difftest/save_stand.h"
#include "difftest/throw_catch.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/load_game.h"
#include "h3/save/save_game.h"
#include "h3/save/save_read.h"
#include "test.h"

using namespace h3::save;
using savetest::Recording;

namespace {
namespace lg {
constexpr ref::Addr kGameLoad = {0x4bca60, 0x4bcb60};       // thiscall game::load(TAbstractFile*) -> int
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};     // advManager*
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};  // i32
constexpr ref::Addr kActivePlayer = {0x69ccfc, 0x69bd20};   // playerData*
constexpr ref::Addr kCurrentMask = {0x69cd10, 0x69bd34};    // u8
constexpr ref::Addr kViewPlayer = {0x6977dc, 0x6967fc};     // i32
constexpr ref::Addr kViewMask = {0x69cd08, 0x69bd2c};       // u8
constexpr ref::Addr kLocalHuman = {0x698a10, 0x697a30};     // u32
constexpr ref::Addr kFollowView = {0x69959c, 0x6985c4};     // i32: 0 - the viewing player follows the current one
constexpr ref::Addr kCampaign = {0x69779c, 0x6967bc};       // u8
constexpr ref::Addr kMapWidth = {0x6783c8, 0x6773e8};       // i32 (the height follows)
constexpr ref::Addr kHumanFlags = {0x69fe00, 0x69ee1c};     // u32[8]
constexpr ref::Addr kG69955c = {0x69955c, 0x698584};        // i32
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};   // double[4]
constexpr ref::Addr kCampaignLoad = {0x489e50, 0x48a450};   // thiscall SCampaign::load(file, version)
constexpr ref::Addr kHeroCtor = {0x4d8860, 0x4d8570};       // thiscall hero::hero()
}  // namespace lg

// SCampaign::load's legacy branch constructs a stack hero (hero::hero leaves most fields as the stack had them) and
// copies it into the crossover pools: its CALL hero::hero goes here, which fills the object with the pattern first.
uint8_t g_heroPattern = 0;
void* __fastcall LegacyHeroThunk(void* self, void*) {
    std::memset(self, g_heroPattern, h3::game::kHeroStateSize);
    return ref::CallThis<void*>(lg::kHeroCtor, self);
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
    return test::Sample(out);  // every 8th save unless H3_FULL
}

// Image globals saved and restored around the test.
class SavedBytes {
public:
    SavedBytes(ref::Addr a, size_t n) : p_(h3mtest::At<uint8_t>(a)), v_(p_, p_ + n) {}
    ~SavedBytes() { std::memcpy(p_, v_.data(), v_.size()); }
    SavedBytes(const SavedBytes&) = delete;
    SavedBytes& operator=(const SavedBytes&) = delete;

private:
    uint8_t* p_;
    std::vector<uint8_t> v_;
};

// What game::load leaves outside the save state: "" or the first difference.
std::string CompareLoadGlobals(const uint8_t* g, const LoadContext& c, const SaveGameState& ours) {
    using h3mtest::At;
    if (*At<int32_t>(lg::kCurrentPlayer) != ours.currentPlayer) return "the current player";
    if (*At<uint32_t>(lg::kActivePlayer) != uint32_t(uintptr_t(g + 0x20ad0 + 0x168 * ours.currentPlayer)))
        return "the active player";
    if (*At<uint8_t>(lg::kCurrentMask) != c.currentPlayerMask) return "the current player's mask";
    if (*At<int32_t>(lg::kViewPlayer) != c.viewPlayer) return "the viewing player";
    if (*At<uint8_t>(lg::kViewMask) != c.viewPlayerMask) return "the viewing player's mask";
    if (uint8_t(*At<uint32_t>(lg::kLocalHuman)) != c.localHuman) return "isLocalHuman";
    if (At<int32_t>(lg::kMapWidth)[0] != c.mapWidth || At<int32_t>(lg::kMapWidth)[1] != c.mapHeight) return "the map size";
    for (size_t p = 0; p < 8; ++p)
        if (At<uint32_t>(lg::kHumanFlags)[p] != c.humanFlags[p]) return "the human flags";
    const double mine[4] = {c.terrain.rough[0], c.terrain.rough[1], c.terrain.rough[2], c.terrain.water};
    if (std::memcmp(At<void>(lg::kTerrainStats), mine, sizeof mine) != 0) return "aiExamineMap's statistics";
    for (size_t p = 0; p < 8; ++p) {
        const uint8_t* pd = g + 0x20ad0 + 0x168 * p;
        const uint32_t* b = reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(pd + 0x90)));
        const uint32_t* e = reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(pd + 0x94)));
        const size_t n = b ? size_t(e - b) : 0;
        if (n != c.shipyards[p].size()) return "player " + std::to_string(p) + "'s shipyard count";
        for (size_t i = 0; i < n; ++i)
            if ((b[i] & 0x3fff03ffu) != c.shipyards[p][i]) return "player " + std::to_string(p) + "'s shipyards";
    }
    return {};
}

std::vector<uint8_t> FileBytes(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// The first difference of two byte strings.
std::string FirstDiff(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    size_t k = 0;
    while (k < a.size() && k < b.size() && a[k] == b[k]) ++k;
    if (k == a.size() && k == b.size()) return {};
    if (std::getenv("H3_TRACE")) {
        int shown = 0;
        for (size_t i = k; i < a.size() && i < b.size() && shown < 24; ++i)
            if (a[i] != b[i]) {
                std::printf("    diff +%zu: image %02x ours %02x\n", i, a[i], b[i]);
                ++shown;
            }
    }
    return "first difference at " + std::to_string(k) + " (sizes " + std::to_string(a.size()) + "/" +
           std::to_string(b.size()) + ")";
}

// The plain data the image reads (no HD/SoD_SP hooks run in the stand) of a user save; false if our parser does not
// take it.
bool PlainSave(const std::filesystem::path& file, SaveGameState& s, std::vector<uint8_t>& plain) {
    const std::vector<uint8_t> bytes = FileBytes(file);
    h3::res::GzReader gz;
    gz.OpenMemory(bytes.data(), bytes.size());
    if (ReadSavedGame(gz.Data().data(), gz.Data().size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) return false;
    s.sodSpCounts = false;
    s.hdTail.clear();
    Recording r;
    savetest::OurFile f(r);
    if (SaveGame(s, f) != 0) return false;
    plain = std::move(r.data);
    return true;
}

// game::load on both sides: the image's game object made by game::game (a fake adventure manager whose map is the
// stand's NewfullMap) and ours, from the same state.
class LoadStand {
public:
    LoadStand() : ls_(st_) {
        ready_ = ls_.Ready();
        if (!ready_) return;
        adv_.assign(0x10000, 0);
        advSlot_ = h3mtest::At<uint32_t>(lg::kAdvManager);
        savedAdv_ = *advSlot_;
        *advSlot_ = uint32_t(uintptr_t(adv_.data()));
        const uint32_t fm = uint32_t(uintptr_t(ls_.fm));  // advManager+0x5c: the map (findAdjacentMonster)
        std::memcpy(adv_.data() + 0x5c, &fm, 4);
        // The image's object settings: exitTop (setupAdjacentMons).
        types_ = ls_.types;
        const uint8_t* settings = h3mtest::Ptr(h3mtest::At<const uint8_t>(h3mtest::t::kObjSettings));
        for (size_t i = 0; i < types_.size(); ++i) {
            types_[i].cannotEnter = settings[0x10 * i];
            types_[i].exitTop = settings[0x10 * i + 1];
        }
        for (auto [a, n] : {std::pair{lg::kCurrentPlayer, 4}, {lg::kActivePlayer, 4}, {lg::kCurrentMask, 1},
                            {lg::kViewPlayer, 4}, {lg::kViewMask, 1}, {lg::kLocalHuman, 4}, {lg::kFollowView, 4},
                            {lg::kCampaign, 1}, {lg::kMapWidth, 8}, {lg::kHumanFlags, 32}, {lg::kG69955c, 4},
                            {lg::kTerrainStats, 32}})
            saved_.push_back(std::make_unique<SavedBytes>(a, size_t(n)));
        questTexts_.seerHut = &ls_.texts.seerHut;
        // The tables the legacy crossover heroes' equipArtifact reads.
        if (!exe_.Open(ref::ExePath()) ||
            !h3::game::LoadEarlySetupData(st_.rc, exe_, ref::ExeFor<h3::game::ExeLayout>(), db_, false) ||
            !h3::game::LoadHeroConstants(exe_, ref::ExeFor<h3::game::HeroExeData>(), heroConsts_) || !heroPatch_.Ok()) {
            ready_ = false;
            return;
        }
        tables_.heroes = &db_.heroes;
        tables_.classes = &db_.heroClasses;
        tables_.specialties = &db_.heroSpecialties;
        tables_.creatures = &db_.creatures;
        tables_.artifacts = &db_.artifacts;
        tables_.artifactSlots = &db_.artifactSlots;
        tables_.spells = &db_.spells;
        tables_.movement = &db_.movement;
        tables_.constants = &heroConsts_;
    }
    ~LoadStand() {
        if (advSlot_) *advSlot_ = savedAdv_;
    }
    LoadStand(const LoadStand&) = delete;
    LoadStand& operator=(const LoadStand&) = delete;

    bool Ready() const { return ready_; }
    uint8_t* Game() { return ls_.g; }

    // The image's state now (what a load starts from).
    SaveGameState ImageState() const {
        SaveGameState s;
        savetest::ReadImageGame(ls_.g, s);
        return s;
    }

    enum class Result { Same, BothFailed, NotReproduced, Different };
    struct Run {
        Result result = Result::Same;
        int image = 0, ours = 0;
        int32_t version = 0;
        std::string what;
    };
    // Loads `data` on both sides from `before` (ours; the image holds its own state, which must be the same) and
    // compares. A stream error at `errorAt` (MemoryMapFile on the image's side).
    // `log` (optional) gets the image's reads (read_sites.h).
    Run Load(const std::vector<uint8_t>& data, const SaveGameState& before, size_t variant, size_t errorAt = SIZE_MAX,
             std::vector<readsites::ReadAt>* log = nullptr) {
        Run run;
        if (std::getenv("H3_TRACE")) {
            std::printf("    load %zu bytes, error at %zd\n", data.size(), errorAt == SIZE_MAX ? ptrdiff_t(-1) : ptrdiff_t(errorAt));
            std::fflush(stdout);
        }
        SaveGameState ours = before;
        LoadContext lc;
        for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = ls_.g[0x20ad0 + 0x168 * p + 0xe2];
        // Both kinds of the viewing player: following the current one (even variants) or fixed.
        *h3mtest::At<int32_t>(lg::kFollowView) = int32_t(variant % 2);
        *h3mtest::At<int32_t>(lg::kViewPlayer) = int32_t(variant % 8);
        lc.g69959c = int32_t(variant % 2);
        lc.viewPlayer = int32_t(variant % 8);
        lc.objectTypes = &types_;
        lc.forcedBinkLow = *reinterpret_cast<const int32_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))) == 2;
        lc.streamErrorAt = errorAt;
        // The legacy campaign record's stack hero: the pattern of this load under hero::hero, on both sides.
        g_heroPattern = uint8_t(0x11 * (variant % 15) + 5);
        std::vector<uint8_t> raw(h3::game::kHeroStateSize + 16);
        uint8_t* proto = raw.data() + (16 - uintptr_t(raw.data()) % 16) % 16;
        LegacyHeroThunk(proto, nullptr);
        h3::game::HeroState legacyHero;
        h3::game::HeroFromBytes(proto, legacyHero);
        lc.legacyCampaignHero = &legacyHero;
        lc.tables = &tables_;
        lc.rus = ref::CurrentBuild() == ref::Build::Rus;
        h3::map::QuestTextContext qc;
        qc.texts = &questTexts_;
        qc.heroes = &ours.heroes;
        qc.artifacts = &ls_.arts;
        lc.questTexts = &qc;
        run.ours = LoadGame(data.data(), data.size(), ours, lc);
        run.version = lc.version;

        // What we do not reproduce (the original's undefined behaviour, e.g. garbage left by a short read it does not
        // check) is not run on the image.
        if (run.ours == kNotReproduced) {
            run.result = Result::NotReproduced;
            run.what = lc.error;
            return run;
        }
        readsites::LogFile mf(data, log, errorAt);
        run.image = ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        if (run.image != 0 || run.ours != 0) {
            run.result = run.image != 0 && run.ours != 0 ? Result::BothFailed : Result::Different;
            run.what = run.image != 0 ? (run.ours != 0 ? "" : "the image's load failed, ours did not")
                                      : "ours failed: " + lc.error;
            return run;
        }
        SaveGameState theirs;
        savetest::ReadImageGame(ls_.g, theirs);
        // The save's undefined bytes (stack garbage the writer copies) are not game state: taken from ours.
        theirs.headerStack = ours.headerStack;
        theirs.nameBuffer = ours.nameBuffer;
        theirs.extras.boatPositionBits = ours.extras.boatPositionBits;  // the stack bits of the boats' packed positions
        // The heroes' packed positions hold stack bits outside x:10, y:10 (at 16), z:4 (at 26).
        for (size_t i = 0; i < theirs.heroes.size() && i < ours.heroes.size(); ++i) {
            const uint32_t mask = 0x3fff03ffu;
            theirs.heroes[i].mixedPosition = (theirs.heroes[i].mixedPosition & mask) | (ours.heroes[i].mixedPosition & ~mask);
        }
        Recording a, b;
        savetest::OurFile fa(a), fb(b);
        SaveGame(theirs, fa);
        SaveGame(ours, fb);
        std::string d = FirstDiff(a.data, b.data);
        if (d.empty()) d = CompareLoadGlobals(ls_.g, lc, ours);
        // A record with a NULL hero stops both saves there (the original's save dereferences it): the records'
        // pointers are compared here.
        for (size_t i = 0; d.empty() && i < theirs.records.size() && i < ours.records.size(); ++i)
            if (theirs.records[i].heroNull != ours.records[i].heroNull)
                d = "record " + std::to_string(i) + ": a NULL hero on one side only";
        if (!d.empty()) {
            run.result = Result::Different;
            run.what = d;
        }
        return run;
    }

    // The image's load alone (ours refuses the save as undefined: the comparison is only of that). Returns its result.
    int ImageLoad(const std::vector<uint8_t>& data) {
        readsites::LogFile mf(data, nullptr, SIZE_MAX);
        return ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
    }

    // A hacked save the original faults on (its loader dereferences NULL): ours must refuse it; the image's load runs
    // under throwcatch::CallGuarded. Returns the image's fault code, or 0xFFFFFFFF when ours did not refuse.
    uint32_t LoadFault(const std::vector<uint8_t>& data, const SaveGameState& before, size_t variant) {
        SaveGameState ours = before;
        LoadContext lc;
        for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = ls_.g[0x20ad0 + 0x168 * p + 0xe2];
        *h3mtest::At<int32_t>(lg::kFollowView) = int32_t(variant % 2);
        *h3mtest::At<int32_t>(lg::kViewPlayer) = int32_t(variant % 8);
        lc.g69959c = int32_t(variant % 2);
        lc.viewPlayer = int32_t(variant % 8);
        lc.objectTypes = &types_;
        lc.tables = &tables_;
        h3::map::QuestTextContext qc;
        qc.texts = &questTexts_;
        qc.heroes = &ours.heroes;
        qc.artifacts = &ls_.arts;
        lc.questTexts = &qc;
        if (LoadGame(data.data(), data.size(), ours, lc) != kNotReproduced) return 0xFFFFFFFFu;
        readsites::LogFile mf(data, nullptr, SIZE_MAX);
        return throwcatch::CallGuarded([&] {
            ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        });
    }

private:
    h3mtest::MapStand st_{test::OriginalDir()};
    h3mtest::LoadMapStand ls_;
    bool ready_ = false;
    std::vector<uint8_t> adv_;
    uint32_t* advSlot_ = nullptr;
    uint32_t savedAdv_ = 0;
    std::vector<h3::game::ObjectTypeTraits> types_;
    std::vector<std::unique_ptr<SavedBytes>> saved_;
    h3::map::QuestTexts questTexts_;
    h3::res::ExeImage exe_;
    h3::game::GameDatabase db_;
    h3::game::HeroConstants heroConsts_;
    h3::game::HeroTables tables_;
    nmtest::CallPatch heroPatch_{lg::kCampaignLoad, lg::kHeroCtor, 0, 0x400,
                                 reinterpret_cast<const void*>(&LegacyHeroThunk)};
};

// The versions game::load takes besides the current one (42).
constexpr int32_t kOldVersions[] = {16, 17, 18, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41};
constexpr size_t kOldVersionCount = sizeof kOldVersions / sizeof kOldVersions[0];

}  // namespace

TEST(Diff_LoadGame_UserSaves) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, compared = 0, imageFailed = 0, notReproduced = 0, freshLists = 0, cutSeers = 0;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        // UI round 13: a save with quest guards and at most one seer hut (and one save in four else) loads into a map
        // whose quest object list (NewfullMap +0xb0, m_mapObjectData) was never allocated - the first load after the
        // game's start: the guards' quests are pushed onto a list of at most one (loadQuestGuardList's growth arm
        // from size 0 or 1, GOG 0x4fda7b). The image's old buffer is left (a few bytes a case).
        // (a save with quest guards and more seer huts keeps only its first seer hut one time in two: the cells of the
        // others name huts past the list, which only a visit would read)
        if (!s.map.objects.questGuards.empty() && s.map.objects.seerHuts.size() > 1 && fi % 2 == 0) {
            SaveGameState cut = s;
            cut.map.objects.seerHuts.resize(1);
            Recording rec;
            savetest::OurFile of(rec);
            if (SaveGame(cut, of) == 0) {
                plain = std::move(rec.data);
                s = std::move(cut);
                ++cutSeers;
            }
        }
        if ((s.map.objects.seerHuts.size() <= 1 && !s.map.objects.questGuards.empty()) || fi % 4 == 2) {
            std::memset(stand.Game() + 0x1fb70 + 0xb4, 0, 12);
            ++freshLists;
        }
        const LoadStand::Run run = stand.Load(plain, SaveGameState{}, fi);
        switch (run.result) {
        case LoadStand::Result::Same: ++compared; break;
        case LoadStand::Result::BothFailed: ++imageFailed; break;
        case LoadStand::Result::NotReproduced:
            if (notReproduced++ < 3) std::printf("  %s: not reproduced: %s\n", name.c_str(), run.what.c_str());
            break;
        case LoadStand::Result::Different:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
            break;
        }
    }
    std::printf("  %zu saves: %d loaded alike, %d failed on both sides, %d not reproduced\n", files.size(), compared,
                imageFailed, notReproduced);
    std::printf("  %d loads into a quest object list never allocated (%d saves cut to one seer hut)\n", freshLists, cutSeers);
    CHECK_EQ(bad, 0);
}

namespace {

std::vector<uint8_t> PlainOf(const SaveGameState& s) {
    Recording r;
    savetest::OurFile f(r);
    if (SaveGame(s, f) != 0) return {};
    return r.data;
}

// A campaign block made up from the save's own heroes (the test saves hold none): crossover pools, scores, the
// assigned heroes; campaign 13 every other time (versions below 36 turn it into 20).
void MakeCampaign(SaveGameState& s, size_t variant, int sizes = 0) {
    s.campaign = 1;
    CampaignInfo& c = s.campaignInfo;
    c = CampaignInfo{};
    c.cheater = uint8_t(variant & 1);
    c.avgScoreAbove350 = uint8_t((variant >> 1) & 1);
    c.mapIndex = uint8_t(variant % 7);
    c.bigCampaignIndex = variant % 2 ? 13 : int32_t(variant % 21);
    c.i08 = int32_t(variant % 5) - 1;
    c.crossoverArrayIndex = uint8_t(variant % 3);
    c.i10 = int32_t(variant % 4) - 1;
    c.text = "campaign " + std::to_string(variant);
    for (size_t i = 0; i < c.b24.size(); ++i) c.b24[i] = uint8_t((i + variant) % 3 == 0);
    // `sizes` (round 7): 0 the sizes every campaign block had, 1 smaller lists, 2 longer ones; a load over the game
    // the previous load left then meets vectors longer or shorter than its own (SCampaign::load's resize arms).
    const int scenarios = sizes == 0 ? 3 : sizes == 1 ? 1 : 5;
    for (int i = 0; i < scenarios; ++i)
        c.scenarios.push_back({uint8_t(i & 1), int32_t(10 * i + 3), int32_t(100 * i + 7), uint8_t(i), uint8_t(2 - i % 3)});
    c.crossover.resize(2);
    for (size_t g = 0; g < 2; ++g) {
        const size_t heroes = sizes == 0 ? 2 + g : sizes == 1 ? g : 4 + g;
        for (size_t k = 0; k < heroes && 3 * g + k < s.heroes.size(); ++k) c.crossover[g].heroes.push_back(s.heroes[3 * g + k]);
        if (sizes != 1 || g == 0) c.crossover[g].artifacts.push_back({int32_t(7 + g), -1});
        if (sizes != 1) c.crossover[g].artifacts.push_back({1, int32_t(15 + g)});
        if (sizes == 2)
            for (int k = 0; k < 3; ++k) c.crossover[g].artifacts.push_back({int32_t(20 + k), -1});
    }
    c.i6c = {1, -1, 5};
}

// The cell kinds whose data below version 25 is converted (upgradeCellExtraInfo).
size_t UpgradedCells(const SaveGameState& s) {
    size_t n = 0;
    for (const h3::map::MapCell& c : s.map.body.cells)
        for (int t : {5, 22, 54, 63, 101, 105, 108}) n += c.objectType == t;
    return n;
}

}  // namespace

// The older versions: each user save written as a version-V save (save_legacy.h) and loaded on both sides from the
// state the previous load left (a different save), so what an older version leaves out keeps another game's values.
// Every 4th save is made a campaign (below version 28 the fixed legacy record, made from the campaign block). Version 16 keeps a lost hero's
// position instead of its id, which then is the stack header's garbage: its saves get the time limit instead.
// Without H3_FULL each save gets 5 of the 20 versions in turn.
TEST(Diff_LoadGame_OldVersions) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    const size_t perSave = test::Full() ? kOldVersionCount : 5;
    int bad = 0, compared = 0, failed = 0, notReproduced = 0, skipped = 0, campaigns = 0, legacyCampaigns = 0;
    int oneByteHeroes = 0;  // the old-version loads with the hero bytes 0x80 / 0x81 / 0xff
    int lossPositions = 0;  // version 16 with "lose a hero" (the image alone)
    size_t cells = 0, seerArtifacts = 0;
    std::array<int, kOldVersionCount> perVersion{};
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        if (fi % 4 == 2) {
            MakeCampaign(s, fi);
            plain = PlainOf(s);
            ++campaigns;
        }
        // The writer of the old versions writes version 42 as game::save does.
        {
            const std::string d = FirstDiff(savetest::WriteLegacySave(s, 42), plain);
            if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": WriteLegacySave(42) differs: " + d);
        }
        cells += UpgradedCells(s);
        for (const h3::map::SeerHut& h : s.map.objects.seerHuts)
            seerArtifacts += h.quest >= 0 && s.map.objects.quests[size_t(h.quest)].type == 5;
        if (fi == 0) stand.Load(plain, SaveGameState{}, fi);  // a state to start from
        for (size_t k = 0; k < perSave; ++k) {
            // The campaign saves (fi % 4 == 2) walk the versions from the first, so the sample also loads legacy
            // campaign records (below version 28; fi * 5 % 20 would always give 30..34 there).
            const size_t vi = ((fi % 4 == 2 ? fi / 4 : fi) * perSave + k) % kOldVersionCount;
            const int32_t version = kOldVersions[vi];
            SaveGameState legacy = s;
            // Round 7: a campaign save's versions carry campaign blocks of other sizes in turn (shorter, longer).
            if (fi % 4 == 2 && k > 0) MakeCampaign(legacy, fi, int(k % 3));
            // Coverage round 15: every eighth save keeps "lose a hero" in version 16 (loadLossCondition's position
            // arm, GOG 0x4c3de5..0x4c3e2d): ours refuses it (the id stays the stack header's garbage), the image loads
            // it alone; the comparison is only that the image takes it.
            bool lossPosition16 = false;
            if (version == 16 && (legacy.mapInfo.U8(0x7c) == 1 || fi % 8 == 0)) {
                if (fi % 8 == 0) {
                    legacy.mapInfo.SetU8(0x7c, 1);
                    legacy.mapInfo.SetI32(0x98, int32_t(0x000a0b0c + fi));
                    lossPosition16 = true;
                } else {
                    legacy.mapInfo.SetU8(0x7c, 2);
                    legacy.mapInfo.SetU16(0x9c, uint16_t(100 + fi));
                }
            }
            // Round 5: below version 25 the hero ids are bytes and loadHeroId turns 0x80 / 0x81 into the heroes 0x92 /
            // 0x9c (0xff is -1): every other old-version load gives the setup's starting heroes, the players' tavern
            // heroes and current hero, the first town's garrison and visiting heroes and a player slot's hero those
            // bytes (the readers of SGameSetupOptions, playerData, town and NewSMapHeader).
            if (version < 25 && k % 2 == 0) {
                static const int32_t kIds[3] = {0x80, 0x81, -1};
                for (size_t i = 0; i < 8; ++i)
                    std::memcpy(legacy.setupOptions.data() + 0x1a4 + 4 * i, &kIds[(i + k + fi) % 3], 4);
                for (size_t p = 0; p < 8; ++p) {
                    std::memcpy(legacy.players[p].raw.data() + 0x04, &kIds[(p + k + 2) % 3], 4);  // the current hero
                    std::memcpy(legacy.players[p].raw.data() + 0x28, &kIds[(p + k) % 3], 4);
                    std::memcpy(legacy.players[p].raw.data() + 0x2c, &kIds[(p + k + 1) % 3], 4);
                    // Coverage round 15: the last of the eight hero slots (+0x08, past m_numHeroes unless the
                    // player has eight) too: playerData::load's loop arms of loadHeroId (GOG 0x4ba334 / 0x4ba342).
                    std::memcpy(legacy.players[p].raw.data() + 0x08 + 4 * 7, &kIds[(p + k) % 2], 4);
                }
                if (!legacy.towns.empty()) {  // town::load's garrison and visiting heroes (loadHeroId)
                    legacy.towns[0].garrisonHero = kIds[k % 2];
                    legacy.towns[0].visitingHero = kIds[(k + 1) % 2];
                }
                for (size_t p = 0; p < 8; ++p) {
                    const size_t slot = h3::map::kSlotOffset + p * h3::map::kSlotSize;
                    if (legacy.mapInfo.I32(slot + 0x1c) == -1) continue;
                    legacy.mapInfo.SetI32(slot + 0x1c, kIds[(p + fi + k / 2) % 2]);
                    legacy.mapInfo.SetI32(slot + 0x20, kIds[(p + fi + 1) % 3]);
                    break;
                }
                // Round 7: the victory condition "defeat a hero" and the loss condition "lose a hero" with those
                // bytes (loadVictoryCondition's and loadLossCondition's loadHeroId arms; version 16 keeps a position
                // there instead).
                if ((fi + k / 2) % 2 == 0) {
                    legacy.mapInfo.SetU8(0x30, 5);
                    legacy.mapInfo.SetI32(0x64, kIds[(fi + k / 2) % 3]);
                }
                if (version != 16 && legacy.mapInfo.U8(0x7c) != 0) {
                    legacy.mapInfo.SetU8(0x7c, 1);
                    legacy.mapInfo.SetI32(0x98, kIds[(fi / 2 + k / 2) % 2]);
                }
                ++oneByteHeroes;
            } else if ((fi + k) % 3 == 0) {
                // Round 7: "build the grail" with a coordinate saved as 0xff (any town: -1 in the header), each of
                // the three in turn and all of them (loadVictoryCondition's three -1 arms).
                const size_t which = (fi + k) / 3 % 4;
                legacy.mapInfo.SetU8(0x30, 4);
                for (size_t c = 0; c < 3; ++c)
                    legacy.mapInfo.SetI32(0x48 + 4 * c, which == 3 || which == c ? -1 : int32_t(3 + c + fi % 30));
            }
            // Round 7: the player slots' rare bytes (NewSMapHeader::load): a slot for a human only and one nobody can
            // play (the header's counts), a main town with its position bytes, a slot without a hero (0xff), and a
            // header without teams (each player its own).
            if (k % 2 == 1) {
                const size_t a = h3::map::kSlotOffset + ((fi + k) % 8) * h3::map::kSlotSize;
                const size_t b = h3::map::kSlotOffset + ((fi + k + 3) % 8) * h3::map::kSlotSize;
                legacy.mapInfo.SetU8(a, uint8_t((fi + k / 2) % 2));  // can be human
                legacy.mapInfo.SetU8(a + 1, 0);                      // cannot be a computer
                legacy.mapInfo.SetU8(b + 0x0b, 1);                   // has a main town
                legacy.mapInfo.SetU16(b + 0x14, uint16_t(3 + fi % 60));
                legacy.mapInfo.SetU16(b + 0x16, uint16_t((7 + k) | ((fi % 2) << 10)));
                legacy.mapInfo.SetI32(b + 0x1c, -1);
                if ((fi + k / 2) % 3 == 0) legacy.mapInfo.SetU8(0x0c, 0);
            }
            const std::vector<uint8_t> data = savetest::WriteLegacySave(legacy, version);
            if (data.empty()) {
                ++skipped;
                continue;
            }
            const LoadStand::Run run = stand.Load(data, stand.ImageState(), fi + k);
            if (lossPosition16 && run.result == LoadStand::Result::NotReproduced) {
                const int image = stand.ImageLoad(data);
                ++lossPositions;
                if (image != 0 && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + " v16 (a lost hero's position): the image's load failed");
                continue;
            }
            switch (run.result) {
            case LoadStand::Result::Same:
                ++compared;
                ++perVersion[vi];
                legacyCampaigns += legacy.campaign && version < 28;
                break;
            case LoadStand::Result::BothFailed:
                if (failed++ < 3) std::printf("  %s v%d: both failed\n", name.c_str(), version);
                break;
            case LoadStand::Result::NotReproduced:
                if (notReproduced++ < 5)
                    std::printf("  %s v%d: not reproduced: %s\n", name.c_str(), version, run.what.c_str());
                break;
            case LoadStand::Result::Different:
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " v" + std::to_string(version) + ": " + run.what);
                break;
            }
        }
        // The current version last: the next save's old versions start from this game.
        const LoadStand::Run run = stand.Load(plain, stand.ImageState(), fi);
        if (run.result != LoadStand::Result::Same && bad++ < 8)
            test::Fail(__FILE__, __LINE__, name + " v42: " + run.what);
    }
    std::printf("  %zu saves (%d made campaigns; %zu cells of the converted kinds, %zu seer huts with an artifact "
                "quest): %d old-version loads alike (%d legacy campaign records), %d failed on both sides, %d not "
                "reproduced, %d skipped; per version:",
                files.size(), campaigns, cells, seerArtifacts, compared, legacyCampaigns, failed, notReproduced, skipped);
    for (size_t vi = 0; vi < kOldVersionCount; ++vi) std::printf(" %d:%d", kOldVersions[vi], perVersion[vi]);
    std::printf("; version 16 with a lost hero's position (the image alone): %d\n", lossPositions);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
}

// The error paths: versions game::load refuses, an AB game in the forced low-Bink resource mode, a record type outside
// 1..11, data that ends early (cut at several places, also a gzip file cut inside its compressed data) and a gzip
// trailer cut off after the data (harmless), a wrong magic (not checked). Both sides must agree.
// A save loaded over a game that holds a bigger one: the test saves by plain size, each loaded fresh, then a smaller
// one loaded over it on both sides (ours from the image's state after the first load). game::load's readers then meet
// vectors longer than the save's (resize's shrink arms: rumours, the sign / mine / garrison / boat pools, the recorded
// events) and strings with longer buffers (loadString), and whatever a load does not overwrite would show.
TEST(Diff_LoadGame_OverLarger) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.size() < 2) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    std::vector<std::pair<std::vector<uint8_t>, std::string>> saves;
    for (const std::filesystem::path& f : files) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (PlainSave(f, s, plain)) saves.push_back({std::move(plain), f.filename().string()});
    }
    std::sort(saves.begin(), saves.end(),
              [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    int bad = 0, pairs = 0, skipped = 0, campaignPairs = 0;
    const size_t step = test::Full() ? 1 : 3;
    for (size_t i = 0; i + 1 < saves.size(); i += step) {
        const size_t j = saves.size() - 1 - (i / step) % (saves.size() / 2);  // a small one
        if (j <= i) continue;
        const LoadStand::Run first = stand.Load(saves[i].first, SaveGameState{}, i);
        if (first.result != LoadStand::Result::Same) {
            ++skipped;
            continue;
        }
        const SaveGameState before = stand.ImageState();
        const LoadStand::Run run = stand.Load(saves[j].first, before, i + 7);
        ++pairs;
        if (run.result == LoadStand::Result::Different && bad++ < 8)
            test::Fail(__FILE__, __LINE__, saves[j].second + " over " + saves[i].second + ": " + run.what);
        skipped += run.result != LoadStand::Result::Same;
        // The first save made bigger (extra pool entries no cell refers to, longer rumour and sign texts), loaded,
        // then the first save itself over it: every list of the save shorter than the game's.
        SaveGameState big = stand.ImageState();
        auto grow = [](auto& v) {
            if (v.empty()) v.resize(3);
            else v.resize(v.size() * 2 + 1, v.back());
        };
        grow(big.scenario.rumors);
        for (auto& r : big.scenario.rumors) r.text += " and a longer tail for the reload";
        grow(big.map.objects.signs);
        for (auto& g : big.map.objects.signs) g.message += " - with a longer tail for the reload";
        grow(big.map.objects.mines);
        grow(big.map.objects.garrisons);
        grow(big.map.objects.monsterIds);
        grow(big.blackMarkets);
        grow(big.whirlpools);
        grow(big.universities);
        grow(big.creatureBanks);
        // Round 5: the NewfullMap lists no cell refers to by position (their readers' shrink and copy-over arms), the
        // timed and town events and the event records (with longer texts).
        grow(big.map.objects.treasures);
        grow(big.map.objects.monsterMessages);
        for (auto& m : big.map.objects.monsterMessages) m.message += " - a longer tail";
        grow(big.map.objects.blackBoxes);
        grow(big.map.objects.townEvents);
        for (auto& e : big.map.objects.townEvents) e.event.text += " - a longer tail";
        grow(big.map.events);
        for (auto& e : big.map.events) e.text += " - a longer tail";
        if (!big.records.empty()) grow(big.records);
        const std::vector<uint8_t> bigPlain = PlainOf(big);
        if (bigPlain.empty()) continue;
        const SaveGameState fresh = stand.ImageState();
        const LoadStand::Run grown = stand.Load(bigPlain, fresh, i + 11);
        if (grown.result != LoadStand::Result::Same) {
            if (grown.result == LoadStand::Result::Different && bad++ < 8)
                test::Fail(__FILE__, __LINE__, saves[i].second + " made bigger: " + grown.what);
            if (skipped++ < 4)
                std::printf("  %s made bigger: not compared (%d): %s\n", saves[i].second.c_str(), int(grown.result),
                            grown.what.c_str());
            continue;
        }
        if (std::getenv("H3_TRACE")) {
            const uint8_t* g = stand.Game();
            for (uint32_t off : {0x4e378u, 0x4e388u, 0x4e3a8u, 0x4e3b8u, 0x4e648u}) {
                uint32_t b, e;
                std::memcpy(&b, g + off + 4, 4);
                std::memcpy(&e, g + off + 8, 4);
                std::printf("    +%x: %u bytes (ours %zu %zu %zu %zu %zu)\n", off, e - b, big.map.objects.signs.size(),
                            big.map.objects.mines.size(), big.map.objects.garrisons.size(), big.map.objects.boats.size(),
                            big.scenario.rumors.size());
            }
        }
        const LoadStand::Run shrunk = stand.Load(saves[i].first, stand.ImageState(), i + 13);
        ++pairs;
        if (shrunk.result == LoadStand::Result::Different && bad++ < 8)
            test::Fail(__FILE__, __LINE__, saves[i].second + " over its bigger self: " + shrunk.what);
        skipped += shrunk.result != LoadStand::Result::Same;
        // Then the grown save with every rumour text (and the current one) empty over it: loadString's erase() of a
        // string that holds text.
        SaveGameState emptied = big;
        for (auto& r : emptied.scenario.rumors) r.text.clear();
        emptied.rumour.text.clear();  // the current rumour: loadRumours' c_str() of a never-filled string
        const std::vector<uint8_t> emptiedPlain = PlainOf(emptied);
        if (!emptiedPlain.empty() && stand.Load(bigPlain, stand.ImageState(), i + 17).result == LoadStand::Result::Same) {
            const LoadStand::Run run2 = stand.Load(emptiedPlain, stand.ImageState(), i + 19);
            ++pairs;
            if (run2.result == LoadStand::Result::Different && bad++ < 8)
                test::Fail(__FILE__, __LINE__, saves[i].second + " with empty rumours: " + run2.what);
            skipped += run2.result != LoadStand::Result::Same;
        }
        // Round 5: the grown save with the NewfullMap lists empty over it: NewfullMap::load clears every list first, so
        // a reader's resize(0) of a list that was allocated before (cleared, its buffer kept) takes the count-0 arms.
        {
            SaveGameState none = big;
            none.map.objects.treasures.clear();
            none.map.objects.monsterMessages.clear();
            none.map.objects.blackBoxes.clear();
            none.map.objects.townEvents.clear();
            none.map.events.clear();
            none.map.objects.questGuards.clear();
            // Cov13: no creature bank either: loadObjectVector's resize(0) of the bank list NewfullMap::load cleared
            // (its buffer kept) takes the size >= n arms.
            none.creatureBanks.clear();
            const std::vector<uint8_t> nonePlain = PlainOf(none);
            if (!nonePlain.empty() && stand.Load(bigPlain, stand.ImageState(), i + 23).result == LoadStand::Result::Same) {
                const LoadStand::Run run3 = stand.Load(nonePlain, stand.ImageState(), i + 29);
                ++pairs;
                if (run3.result == LoadStand::Result::Different && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, saves[i].second + " with the map lists empty: " + run3.what);
                skipped += run3.result != LoadStand::Result::Same;
            }
        }
        skipped += shrunk.result != LoadStand::Result::Same;
        if (shrunk.result != LoadStand::Result::Same && skipped < 4)
            std::printf("  %s cut short: not compared (%d): %s\n", saves[i].second.c_str(), int(shrunk.result),
                        shrunk.what.c_str());
        // Round 8: SCampaign::load's shrink arms. The save made a campaign save (H3SVC) with long crossover pools
        // (heroes and artifacts per pool), scenario results and the assigned list, loaded; then the same with every
        // list shorter (one pool of one hero and one artifact, one scenario, one assigned) over it.
        {
            SaveGameState camp = stand.ImageState();
            if (camp.heroes.size() < 8) continue;
            camp.campaign = 1;
            camp.campaignInfo = CampaignInfo{};
            camp.campaignInfo.bigCampaignIndex = int32_t(i % 7);
            camp.campaignInfo.mapIndex = 0;
            for (int k = 0; k < 4; ++k) {
                CrossoverGroup grp;
                for (int h = 0; h < 2 + k; ++h) grp.heroes.push_back(camp.heroes[size_t((k * 3 + h) % 8)]);
                for (int a = 0; a < 3 + k; ++a) grp.artifacts.push_back({int32_t(7 + a + k), -1});
                camp.campaignInfo.crossover.push_back(grp);
            }
            for (int k = 0; k < 5; ++k) {
                CampaignScenario sc;
                sc.b00 = uint8_t(k % 2);
                sc.i04 = k;
                sc.i08 = 100 * k;
                camp.campaignInfo.scenarios.push_back(sc);
            }
            camp.campaignInfo.i6c = {3, 5, 7, 9, 11, 13};
            const std::vector<uint8_t> campPlain = PlainOf(camp);
            SaveGameState small = camp;
            small.campaignInfo.crossover.resize(1);
            small.campaignInfo.crossover[0].heroes.resize(1);
            small.campaignInfo.crossover[0].artifacts.resize(1);
            small.campaignInfo.scenarios.resize(1);
            small.campaignInfo.i6c.resize(1);
            const std::vector<uint8_t> smallPlain = PlainOf(small);
            if (campPlain.empty() || smallPlain.empty()) continue;
            const LoadStand::Run c1 = stand.Load(campPlain, stand.ImageState(), i + 31);
            if (c1.result == LoadStand::Result::Different && bad++ < 8)
                test::Fail(__FILE__, __LINE__, saves[i].second + " as a campaign save: " + c1.what);
            if (c1.result != LoadStand::Result::Same) {
                if (skipped++ < 4)
                    std::printf("  %s as a campaign save: not compared (%d): %s\n", saves[i].second.c_str(),
                                int(c1.result), c1.what.c_str());
                continue;
            }
            const LoadStand::Run c2 = stand.Load(smallPlain, stand.ImageState(), i + 37);
            ++pairs;
            ++campaignPairs;
            if (c2.result == LoadStand::Result::Different && bad++ < 8)
                test::Fail(__FILE__, __LINE__, saves[i].second + " campaign lists shortened: " + c2.what);
            skipped += c2.result != LoadStand::Result::Same;
            // Round 9: the same over the long lists again, then (a) the short save as an old version (27: the
            // legacy fixed record; SCampaign::load clears the scores and the hero pools but resize(2)s the artifact
            // pools over the four the game holds) and (b) the current version with no scenario results and no pools
            // (resize(0) of the cleared lists).
            // (c, cov13) the legacy record with no scenario at all (a hacked count 0): the legacy path's
            // m_mapScores.resize(0) of the fresh header's vector takes resize's size >= n arm. (SCampaign::load only
            // ever runs on a fresh SavedGameHeader - game::load's local, the lobby's per-message one - so the arms
            // for vectors that held elements before are unreachable; the loads over long lists stay as a check.)
            for (int variant = 0; variant < 3; ++variant) {
                SaveGameState over = small;
                std::vector<uint8_t> overPlain;
                if (variant == 0) {
                    overPlain = savetest::WriteLegacySave(over, 27);
                } else if (variant == 2) {
                    over.campaignInfo.scenarios.clear();
                    overPlain = savetest::WriteLegacySave(over, 27);
                } else {
                    over.campaignInfo.scenarios.clear();
                    over.campaignInfo.crossover.clear();
                    over.campaignInfo.i6c.clear();
                    overPlain = PlainOf(over);
                }
                if (overPlain.empty()) continue;
                const LoadStand::Run c3 = stand.Load(campPlain, stand.ImageState(), i + 41 + variant);
                if (c3.result != LoadStand::Result::Same) {
                    if (c3.result == LoadStand::Result::Different && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, saves[i].second + " as a campaign save again: " + c3.what);
                    ++skipped;
                    continue;
                }
                const LoadStand::Run c4 = stand.Load(overPlain, stand.ImageState(), i + 43 + variant);
                ++pairs;
                ++campaignPairs;
                if (c4.result == LoadStand::Result::Different && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, saves[i].second + (variant == 1 ? " campaign lists emptied: " :
                                                                      variant == 2 ? " campaign as version 27 without scenarios: " :
                                                                      " campaign as version 27 over long lists: ") +
                                                       c4.what);
                skipped += c4.result != LoadStand::Result::Same;
            }
        }
    }
    std::printf("  %d loads over a bigger game (%d not compared; %d campaign pairs)\n", pairs, skipped,
                campaignPairs);
    CHECK(pairs > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_LoadGame_Errors) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    files = test::Sample(files, 4);
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, cases = 0, notReproduced = 0, faults = 0;
    std::array<int, 3> results{};  // image 0 / −1 / other
    auto check = [&](const std::string& what, const LoadStand::Run& run, int expected) {
        ++cases;
        if (run.result == LoadStand::Result::NotReproduced) {
            if (notReproduced++ < 3) std::printf("  %s: not reproduced: %s\n", what.c_str(), run.what.c_str());
            return;
        }
        ++results[run.image == 0 ? 0 : run.image == -1 ? 1 : 2];
        if (run.result == LoadStand::Result::Different || run.ours != expected) {
            if (bad++ < 8)
                test::Fail(__FILE__, __LINE__,
                           what + ": image " + std::to_string(run.image) + ", ours " + std::to_string(run.ours) +
                               " (expected " + std::to_string(expected) + ") " + run.what);
        }
    };
    int32_t* mode = reinterpret_cast<int32_t*>(
        const_cast<uint8_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))));
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        stand.Load(plain, SaveGameState{}, fi);
        const SaveGameState base = stand.ImageState();
        // One case from the base game; the base is loaded again after it (a failed load leaves a partial game that
        // ReadImageGame cannot read: its sizes and buffers disagree).
        auto load = [&](const std::vector<uint8_t>& d, size_t errorAt = SIZE_MAX) {
            const LoadStand::Run r = stand.Load(d, base, fi, errorAt);
            stand.Load(plain, SaveGameState{}, fi);
            return r;
        };
        // Versions.
        for (int32_t version : {0, 15, 19, 24, 43, 0x7fffffff, -1}) {
            std::vector<uint8_t> d = plain;
            std::memcpy(d.data() + 8, &version, 4);
            check(name + " version " + std::to_string(version), load(d), -1);
        }
        // The magic is not checked.
        {
            std::vector<uint8_t> d = plain;
            std::memcpy(d.data(), "XYZ", 3);
            check(name + " magic", load(d), 0);
        }
        // AB (versions 19..30) in the forced low-Bink mode; RoE and SoD load.
        if (mode) {
            const int32_t saved = *mode;
            *mode = 2;
            for (int32_t version : {18, 26, 31}) {
                SaveGameState v = s;
                if (version == 18 && v.mapInfo.U8(0x7c) == 1) v.mapInfo.SetU8(0x7c, 0xff);
                const std::vector<uint8_t> d = savetest::WriteLegacySave(v, version);
                check(name + " forced Bink v" + std::to_string(version), load(d),
                      version == 26 ? -1 : 0);
            }
            *mode = saved;
        }
        // A record type outside 1..11.
        if (!s.records.empty()) {
            for (uint8_t type : {uint8_t(0), uint8_t(12), uint8_t(0x80)}) {
                SaveGameState v = s;
                v.records[fi % v.records.size()].type = type;
                check(name + " record type " + std::to_string(type),
                      load(savetest::WriteLegacySave(v, 42)), -1);
            }
        }
        // A negative record count (a hacked save; cov13): loadRecordedEvents' reserve(-1) allocates nothing, the loop
        // reads records until the data ends (the load fails); ours refuses from the third record on (written past
        // the empty buffer). The records are the save's last part: the count is where a save without them ends.
        {
            SaveGameState v = s;
            v.records.clear();
            const size_t countAt = savetest::WriteLegacySave(v, 42).size() - 4;
            for (size_t keep : {size_t(0), size_t(1), size_t(2), size_t(3)}) {
                v = s;
                while (v.records.size() < keep) {
                    EventRecord e;
                    e.type = kRecordPlayerDeath;
                    e.raw[0x04] = uint8_t((fi + v.records.size()) % 8);
                    e.raw[0x08] = uint8_t((fi + 3) % 8);
                    v.records.push_back(e);
                }
                v.records.resize(keep);
                std::vector<uint8_t> d = savetest::WriteLegacySave(v, 42);
                if (d.size() < countAt + 4) continue;
                const int32_t minusOne = -1;
                std::memcpy(d.data() + countAt, &minusOne, 4);
                const LoadStand::Run run = stand.Load(d, base, fi);
                // The image's m_eventRecords (game +0x4e7ac) keeps the capacity's end before its start: the next
                // load's reserve would see room and push_back past the 8-byte buffer. Its end is taken as the
                // capacity (the records pushed fit in the entry; the next load deletes them and reallocates).
                uint8_t* g = stand.Game();
                std::memcpy(g + 0x4e7ac + 0xc, g + 0x4e7ac + 0x8, 4);
                stand.Load(plain, SaveGameState{}, fi);
                check(name + " record count -1 with " + std::to_string(keep) + " records", run, -1);
            }
        }
        // A player's death record (type 10: no saved game of the stand has one), loaded and compared, also cut inside.
        {
            SaveGameState v = s;
            EventRecord e;
            e.type = kRecordPlayerDeath;
            e.raw[0x04] = uint8_t(fi % 8);
            e.raw[0x08] = uint8_t((fi + 3) % 8);
            v.records.insert(v.records.begin() + std::ptrdiff_t(v.records.size() / 2), e);
            const std::vector<uint8_t> d = savetest::WriteLegacySave(v, 42);
            check(name + " player death record", load(d), 0);
        }
        // A move / teleport / hide / show hero record whose hero id is -1 (a hacked save): getHero(-1) is NULL and
        // the original loads on (only the record's replay, undo or save dereferences it).
        for (uint8_t type : {kRecordMoveHero, kRecordTeleport, kRecordHideHero, kRecordShowHero}) {
            SaveGameState v = s;
            EventRecord e;
            e.type = type;
            e.raw[0x04] = uint8_t(fi % 8);
            e.raw[0x0c] = uint8_t((fi + type) % 8);
            e.raw[0x0d] = uint8_t(type * 3 % 8);
            e.raw[0x11] = uint8_t(type % 8);
            e.hero = -1;
            e.heroNull = true;
            v.records.insert(v.records.begin() + std::ptrdiff_t(v.records.size() / 3), e);
            check(name + " record type " + std::to_string(type) + " with hero -1", load(savetest::WriteLegacySave(v, 42)), 0);
        }
        // A hero cell (type 34) whose data is -1 (a hacked save): game::setupShipyards' getHero(-1) is NULL and its
        // restoreCell faults; ours refuses.
        {
            SaveGameState v = s;
            std::vector<size_t> heroCells;
            for (size_t i = 0; i < v.map.body.cells.size(); ++i)
                if (v.map.body.cells[i].objectType == 34) heroCells.push_back(i);
            if (!heroCells.empty()) {
                v.map.body.cells[heroCells[fi % heroCells.size()]].setup = 0xffffffffu;
                const uint32_t fault = stand.LoadFault(savetest::WriteLegacySave(v, 42), base, fi);
                stand.Load(plain, SaveGameState{}, fi);
                ++cases;
                ++faults;
                if (fault != EXCEPTION_ACCESS_VIOLATION && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + " hero cell -1: the image's fault " + std::to_string(fault) +
                                                       " (0xFFFFFFFF: ours did not refuse)");
            }
        }
        // The data ends early.
        for (size_t cut : {size_t(4), size_t(10), size_t(20), size_t(60), plain.size() / 7, plain.size() / 3,
                           plain.size() / 2, plain.size() - plain.size() / 5, plain.size() - 1}) {
            const std::vector<uint8_t> d(plain.begin(), plain.begin() + std::ptrdiff_t(cut));
            check(name + " cut at " + std::to_string(cut), load(d), -1);
        }
        // Through gzip: the trailer cut (an error after all the data) and the compressed data cut.
        {
            h3::res::GzWriter w;
            w.OpenMemory("wb6");
            w.Write(plain.data(), unsigned(plain.size()));
            w.Close();
            const std::vector<uint8_t>& gz = w.Data();
            for (size_t cut : {gz.size() - 4, gz.size() / 2}) {
                const std::vector<uint8_t> file(gz.begin(), gz.begin() + std::ptrdiff_t(cut));
                h3::res::GzReader r;
                r.OpenMemory(file.data(), file.size());
                const std::vector<uint8_t> data = r.Data();
                const size_t errorAt = r.HasError() ? data.size() : SIZE_MAX;
                check(name + " gzip cut at " + std::to_string(cut), load(data, errorAt),
                      cut == gz.size() - 4 ? 0 : -1);
            }
        }
    }
    std::printf("  %zu saves, %d cases: the image returned 0 x%d, -1 x%d, other x%d; %d not reproduced, %d crash "
                "cases\n", files.size(), cases, results[0], results[1], results[2], notReproduced, faults);
    CHECK_EQ(bad, 0);
}

// Data cut at every read site of the image's game::load (read_sites.h): the image's reads of a whole load are logged
// with their call sites, then the data is cut where the first read of each site starts (and where a site is reached
// from another caller), so every loader's short-read exit and its callers' checks of the failure run on both sides.
// Both must fail alike (-1). The saves: a few of the test saves, one made a campaign, each also written in old versions
// (the version-gated reads of RoE / AB / SoD).
TEST(Diff_LoadGame_CutAtReads) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    {  // the smallest saves (a load's time grows with the map): 3 in the sample, 10 with H3_FULL
        std::error_code ec;
        std::stable_sort(files.begin(), files.end(), [&](const auto& a, const auto& b) {
            return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
        });
        files.resize(std::min(files.size(), size_t(test::Full() ? 10 : 3)));
    }
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, cases = 0, notReproduced = 0, loads = 0;
    size_t sites = 0;
    std::array<int, 3> results{};  // image 0 / -1 / other
    readsites::Seen seen;  // each read site once per caller chain (per load with H3_FULL)
    for (size_t fi = 0; fi < files.size(); ++fi) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        if (fi % 2 == 1) {
            MakeCampaign(s, fi);
            EventRecord e;  // and a player's death record (no saved game of the stand has one)
            e.type = kRecordPlayerDeath;
            e.raw[0x04] = uint8_t(fi % 8);
            e.raw[0x08] = uint8_t((fi + 5) % 8);
            s.records.insert(s.records.begin() + std::ptrdiff_t(s.records.size() / 2), e);
            plain = PlainOf(s);
        }
        stand.Load(plain, SaveGameState{}, fi);
        const SaveGameState base = stand.ImageState();
        static constexpr int32_t kVersions[] = {42, 16, 26, 31, 37};
        // The loads to cut: the save in version 42 and one older version; the first save also with every victory and
        // loss condition type (hex-edited ones too: 0x80, 0xfe, 0xff), whose readers take their own reads.
        struct Variant {
            int32_t version;
            std::vector<uint8_t> data;
            std::string label;
        };
        std::vector<Variant> variants;
        for (int32_t version : kVersions)
            if (version == 42 || version == kVersions[1 + (fi % 4)])
                variants.push_back({version, version == 42 ? plain : savetest::WriteLegacySave(s, version), ""});
        if (fi == 0) {
            static const uint8_t kVictory[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x80, 0xfe, 0xff};
            static const uint8_t kLoss[] = {0, 1, 2, 3, 0x80, 0xff};
            for (size_t i = 0; i < sizeof kVictory; ++i) {
                SaveGameState v = s;
                v.mapInfo.SetU8(0x30, kVictory[i]);
                v.mapInfo.SetU8(0x7c, kLoss[i % sizeof kLoss]);
                variants.push_back({42, PlainOf(v), " victory " + std::to_string(kVictory[i]) + " loss " +
                                                        std::to_string(kLoss[i % sizeof kLoss])});
            }
        }
        for (const Variant& variant : variants) {
            const int32_t version = variant.version;
            const std::vector<uint8_t>& data = variant.data;
            if (data.empty()) continue;
            std::vector<readsites::ReadAt> log;
            if (test::Full()) seen.clear();
            const LoadStand::Run whole = stand.Load(data, base, fi, SIZE_MAX, &log);
            stand.Load(plain, SaveGameState{}, fi);
            ++loads;
            if (whole.result != LoadStand::Result::Same) {
                std::printf("  %s v%d: the whole load is not alike (%s), skipped\n", name.c_str(), version, whole.what.c_str());
                continue;
            }
            sites += readsites::SiteCount(log);
            if (std::getenv("H3_TRACE")) {
                std::set<std::pair<uint32_t, uint32_t>> chains;
                size_t zero = 0;
                for (const readsites::ReadAt& r : log) {
                    chains.insert({r.site, r.callers});
                    zero += r.callers == 0;
                }
                std::printf("    %zu reads, %zu site chains, %zu reads without callers\n", log.size(), chains.size(), zero);
            }
            for (size_t cut : readsites::CutPositions(log, data.size(), seen)) {
                const std::vector<uint8_t> d(data.begin(), data.begin() + std::ptrdiff_t(cut));
                const LoadStand::Run run = stand.Load(d, base, fi + cut);
                stand.Load(plain, SaveGameState{}, fi);
                ++cases;
                if (run.result == LoadStand::Result::NotReproduced) {
                    if (notReproduced++ < 3)
                        std::printf("  %s v%d cut at %zu: not reproduced: %s\n", name.c_str(), version, cut, run.what.c_str());
                    continue;
                }
                ++results[run.image == 0 ? 0 : run.image == -1 ? 1 : 2];
                if (run.result == LoadStand::Result::Different || run.ours != run.image) {
                    if (bad++ < 8)
                        test::Fail(__FILE__, __LINE__,
                                   name + " v" + std::to_string(version) + variant.label + " cut at " +
                                       std::to_string(cut) + ": image " +
                                       std::to_string(run.image) + ", ours " + std::to_string(run.ours) + " " + run.what);
                }
            }
        }
    }
    std::printf("  %zu saves, %d whole loads logged (%zu read sites), %d cuts: the image returned 0 x%d, -1 x%d, other "
                "x%d; %d not reproduced\n",
                files.size(), loads, sites, cases, results[0], results[1], results[2], notReproduced);
    std::printf("  read sites: %d caller frames past the stack's top not read\n", readsites::g_outsideStack);
    CHECK_EQ(bad, 0);
    CHECK(cases > 0);
}

namespace {
namespace hn {
constexpr ref::Addr kHeaderCtor = {0x4bbda0, 0};  // thiscall SavedGameHeader::SavedGameHeader() (GOG 0x4bc0e0)
constexpr ref::Addr kHeaderLoad = {0x4bc410, 0};  // thiscall SavedGameHeader::load(TAbstractFile*) -> int (GOG 0x4bc750)
constexpr size_t kHeaderSize = 0x5a4;
constexpr size_t kSetupFilename = 0x1f6a0 + 0x39;  // g_game->m_setup.m_filename[251]
}  // namespace hn
}  // namespace

// Coverage round 15: SavedGameHeader::load GOG 0x4bc750 with no file given - the load window's list reads every save's
// header by the name in g_game->m_setup.m_filename (chdir("games"), its own TGzFile, deleted on every exit). Rows:
// the empty name (c_str()'s NULL arm, 0x4bc7f7: the open throws, -1), an AB save (version 29) refused while the
// resource mode is 2 - forced low Bink - (0x4bc904), and a file cut inside the setup options after a whole map header
// (SGameSetupOptions::load fails, 0x4bc960). Ours: LoadSavedGameHeader on the file's bytes (no file: -1), the same
// result. The image chdirs into games\ and back (and not back when the open fails), so it runs in a temporary folder.
TEST(Diff_LoadGame_HeaderByName) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    if (!stand.Ready()) return;
    SaveGameState s;
    std::vector<uint8_t> plain;
    size_t fi = 0;
    while (fi < files.size() && !PlainSave(files[fi], s, plain)) ++fi;
    if (fi == files.size()) SKIP("no save our parser takes");
    const std::filesystem::path oldDir = std::filesystem::current_path();
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::TempName("h3_cov15_header_by_name");
    std::filesystem::create_directories(dir / "games");
    auto put = [&](const char* name, const std::vector<uint8_t>& bytes) {
        std::ofstream f(dir / "games" / name, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    };
    struct Case {
        std::string name;
        std::vector<uint8_t> data;  // empty with no file: the name is ""
        bool forcedBinkLow;
    };
    std::vector<Case> cases;
    cases.push_back({"", {}, false});
    const std::vector<uint8_t> ab = savetest::WriteLegacySave(s, 29);
    if (!ab.empty()) {
        cases.push_back({"cov15_ab.GM1", ab, true});
        cases.push_back({"cov15_ab2.GM1", ab, false});
    }
    // The map header's end: magic 8, version 4, map kind 4, 0x20 bytes, then NewSMapHeader.
    {
        size_t pos = 48;
        h3::map::MapHeader h;
        if (LoadMapHeaderAt(plain.data(), plain.size(), pos, h, 42) == 0) {
            for (size_t extra : {size_t(0), size_t(4), size_t(20), size_t(0x40)}) {
                cases.push_back({"cov15_cut" + std::to_string(extra) + ".GM1",
                                 std::vector<uint8_t>(plain.begin(), plain.begin() + std::ptrdiff_t(pos + extra)), false});
            }
        }
    }
    int32_t* mode = reinterpret_cast<int32_t*>(const_cast<uint8_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))));
    const int32_t savedMode = *mode;
    char* filename = reinterpret_cast<char*>(stand.Game() + hn::kSetupFilename);
    char savedName[251];
    std::memcpy(savedName, filename, sizeof savedName);
    int bad = 0, ran = 0, failed = 0, threw = 0;
    for (const Case& c : cases) {
        if (!c.data.empty()) put(c.name.c_str(), c.data);
        std::memset(filename, 0, 251);
        std::strncpy(filename, c.name.c_str(), 250);
        *mode = c.forcedBinkLow ? 2 : 0;
        std::vector<uint8_t> raw(hn::kHeaderSize + 64, 0);
        void* header = raw.data() + (16 - uintptr_t(raw.data()) % 16) % 16;
        ref::CallThis<void*>(hn::kHeaderCtor, header);
        std::filesystem::current_path(dir);
        throwcatch::g_thrown = 0;
        // The failed open throws TGzFile::TOpenFailure, which load's own catch turns into -1: the image's throw is
        // caught by the stand (ThrowCatcher) and counted as that -1.
        uint32_t result;
        {
            throwcatch::ThrowCatcher catcher;
            result = throwcatch::CallCatching(uint32_t(hn::kHeaderLoad), uint32_t(uintptr_t(header)), 0, 0);
        }
        const int image = result == 0xFFFFFFFFu ? -1 : int(result);
        threw += result == 0xFFFFFFFFu && throwcatch::g_thrown != 0xFFFFFFFFu;
        std::filesystem::current_path(oldDir);
        int ours = -1;
        if (!c.data.empty()) {
            SaveGameState o;
            LoadReadContext ctx;
            ctx.forcedBinkLow = c.forcedBinkLow;
            ours = LoadSavedGameHeader(c.data.data(), c.data.size(), o, ctx, nullptr);
        }
        ++ran;
        failed += image != 0;
        if (image != ours && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "\"" + c.name + "\": image " + std::to_string(image) + ", ours " +
                                               std::to_string(ours));
    }
    *mode = savedMode;
    std::memcpy(filename, savedName, sizeof savedName);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::printf("  %d headers read by name, %d refused alike\n", ran, failed);
    CHECK_EQ(bad, 0);
}

// Hacked player list counts in a save (re/notes/oor-player-lists.md): numHeroes (+0x01) and numTowns (+0x3e) of a
// player record set to values past the lists (9..127, 49..127) or negative. game::load takes the record as it is (no
// loop over the lists runs while loading); ours keeps the count in the model and the bytes past the lists in the
// saved record, so the state written back must be the image's byte for byte. Without H3_FULL every 4th save.
TEST(Diff_OorPlayerLists_SaveLoad) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    static const int kHeroCounts[] = {9, 10, 13, 26, 33, 34, 64, 127, -1, -8, -128};
    static const int kTownCounts[] = {49, 50, 72, 76, 77, 100, 127, -1, -48, -128};
    int bad = 0, compared = 0, imageFailed = 0, notReproduced = 0;
    const size_t step = test::Full() ? 1 : 4;
    for (size_t fi = 0; fi < files.size(); fi += step) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        const size_t p = fi % 8, q = (fi + 3) % 8;
        s.players[p].raw[0x01] = uint8_t(kHeroCounts[(fi / step) % std::size(kHeroCounts)]);
        s.players[q].raw[0x3e] = uint8_t(kTownCounts[(fi / step) % std::size(kTownCounts)]);
        plain = PlainOf(s);
        if (plain.empty()) continue;
        const LoadStand::Run run = stand.Load(plain, SaveGameState{}, fi);
        switch (run.result) {
        case LoadStand::Result::Same: ++compared; break;
        case LoadStand::Result::BothFailed: ++imageFailed; break;
        case LoadStand::Result::NotReproduced:
            ++notReproduced;
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": not reproduced: " + run.what);
            break;
        case LoadStand::Result::Different:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
            break;
        }
    }
    std::printf("  %d saves with hacked counts loaded alike, %d failed on both sides, %d not reproduced\n", compared,
                imageFailed, notReproduced);
    CHECK(compared > 0);
    CHECK_EQ(bad, 0);
}
