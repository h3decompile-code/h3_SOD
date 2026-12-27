// Diff test of loading a saved game (h3/save/load_game.*): the test saves, converted to the plain format the image
// reads (no HD/SoD_SP hooks run in the stand), are loaded by the image's own game::load into a game object made by
// game::game and by ours; the image's state is read back (ReadImageGame) and both states are written with SaveGame
// and compared byte for byte, together with what game::load rebuilds beyond the save. The older versions it takes
// are written from the same states (save_legacy.h) and loaded on both sides from the game the previous load left;
// the error paths (refused versions, early ends, gzip errors, bad records) are compared by their results.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "difftest/h3m_load_stand.h"
#ifdef H3_HD_STAND
#include "difftest/hd_marks.h"
#endif
#include "difftest/newmap_stand.h"
#include "h3/core/random.h"
#include "h3/game/database.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"
#include "difftest/save_legacy.h"
#include "difftest/read_sites.h"
#include "difftest/rng_trace.h"
#include "difftest/save_stand.h"
#include "difftest/throw_catch.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/hd_tail.h"
#include "h3/save/load_game.h"
#include "h3/save/save_extension.h"
#include "h3/save/save_game.h"
#include "h3/save/save_read.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3::save;
using savetest::Recording;

namespace {

// GF-IO-27: a failed load's partial image state may hold pointers into freed or never-written heap (a case ours must
// refuse); reading it back faults instead of crashing the stand. False on a fault (`s` is then left unspecified).
int ReadImageGameSeh(const uint8_t* g, SaveGameState* s) {
    __try {
        savetest::ReadImageGame(g, *s);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

}  // namespace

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

std::vector<std::filesystem::path> UserSaves(const std::string& game, bool all = false) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(game, ec)) {
        if (!e.is_regular_file()) continue;
        std::string ext = e.path().extension().string();
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".gm1") out.push_back(e.path());
    }
    std::sort(out.begin(), out.end());
    return all ? out : test::Sample(out);  // every 8th save unless H3_FULL (or `all`)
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

// The data the image reads of a user save; false if our parser does not take it: the plain game's (byte counts; HD+'s
// block goes, its hooks are not kept). With SoD_SP loaded (an HD stand option run, its save hooks kept) the header's
// 0x1f becomes 0x1c, else SoD_SP's hook would read the byte counts as dwords; with sodspFormat the save as SoD_SP
// wrote it instead (header 0x1f, dword counts, its event).
bool PlainSave(const std::filesystem::path& file, SaveGameState& s, std::vector<uint8_t>& plain,
               bool sodspFormat = false) {
    const std::vector<uint8_t> bytes = FileBytes(file);
    h3::res::GzReader gz;
    gz.OpenMemory(bytes.data(), bytes.size());
    if (ReadSavedGame(gz.Data().data(), gz.Data().size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) return false;
    if (!sodspFormat || !h3::mod::SodSpLoaded()) {
        s.sodSpCounts = false;
        if (h3::mod::SodSpLoaded() && s.mapInfo.Version() == h3::save::kSodSpHeaderVersion) s.mapInfo.SetI32(0, 0x1c);
    }
    s.hdTail.clear();
    Recording r;
    savetest::OurFile f(r);
    if (SaveGameData(s, f) != 0) return false;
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
        // DI-Q8-5 (3): g_legacyCampaignScenarioIndices and the exe's constant words around it.
        constexpr ref::Addr kLegacyScenarioIndices = {0x63d8c8, 0x63c8a8};
        if (!h3::save::LoadLegacyScenarioWords(exe_, uint32_t(kLegacyScenarioIndices), legacyWords_)) ready_ = false;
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
        // GF-IO-26: the caller may keep our state after the load (whatever its result) for the next one.
        struct KeepOurs {
            SaveGameState* to;
            const SaveGameState& from;
            ~KeepOurs() {
                if (to) *to = from;
            }
        } keepOurs{keepOurs_, ours};
        // L2B-D01: on a third of the loads the game before it has handicaps (both sides); game::load leaves them 0.
        if (variant % 3 == 1)
            for (size_t p = 0; p < 8; ++p)
                ours.setupOptions[8 + p] = ls_.g[0x1f6a0 + 8 + p] = uint8_t(1 + (p + variant) % 2);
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
        lc.legacyScenarioWords = &legacyWords_;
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
        // loadMapObjects' rebuildObjectTypeIndex (GOG 0x5042c0) indexes m_objectTypeIndex by each template's type
        // unchecked: ours refuses a type outside the library where the game rebuilds it (play::AfterLoad); this stand
        // loads the save only, so it checks the loaded templates.
        for (const h3::map::ObjectTemplate& t : ours.map.objects.templates)
            if (t.type < 0 || t.type >= h3::game::kObjectTypeCount) {
                run.result = Result::NotReproduced;
                run.what = "a template type outside the library (play::AfterLoad refuses)";
                return run;
            }
        // loadMapObjects disposes of the previous load's template sprites (NewfullMap+0x20) through their vtables: a
        // template whose DEF was not found left NULL there (a hacked DEF name), and the image calls through it (GOG
        // 0x504eac). Ours refuses that load where it releases the old DEFs (play::LoadTemplateSprites); this stand
        // loads no sprites on our side, so it checks the image's list: the load is not run on the image and the NULL
        // entries are taken out of its list so the next load starts clean.
        {
            uint32_t begin = 0, end = 0;
            std::memcpy(&begin, ls_.fm + 0x24, 4);
            std::memcpy(&end, ls_.fm + 0x28, 4);
            // Only the NULL entries are dropped: the others stay for the next load to release (emptying the whole
            // list left their DEFs one reference too many, and every later newMap in the process differed).
            uint32_t kept = begin;
            for (uint32_t at = begin; begin && at < end; at += 4) {
                const uint32_t sprite = *reinterpret_cast<const uint32_t*>(uintptr_t(at));
                if (sprite) {
                    *reinterpret_cast<uint32_t*>(uintptr_t(kept)) = sprite;
                    kept += 4;
                }
            }
            if (kept != end) {
                std::memcpy(ls_.fm + 0x28, &kept, 4);
                run.result = Result::NotReproduced;
                run.what = "a NULL template sprite left by the previous load (play::LoadTemplateSprites refuses)";
                return run;
            }
        }
        // Results only (a huge save): our state is dropped before the image runs, so its allocations find room in
        // the 32-bit address space.
        if (resultsOnly_) ours = SaveGameState{};
        static const bool traceOurs = std::getenv("H3_TRACE_CASES") != nullptr;  // our result before the image runs
        if (traceOurs) {
            std::printf("    ours %d: %s\n", run.ours, lc.error.c_str());
            std::fflush(stdout);
        }
        readsites::LogFile mf(data, log, errorAt);
        // GF-IO-25: rand() from one seed on both sides; ours makes game::load's draws by LoadRandCalls (the app's
        // loadGame: on success and failure alike), compared after the load whatever its result.
        const uint32_t seed = uint32_t(variant * 2654435761u + data.size());
        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
        run.image = ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        // GF-IO-27: the records a poisoning load pushed stay in its partial state: compared before the reset.
        struct ResetAfter {
            LoadStand* stand;
            ~ResetAfter() { stand->ResetBrokenRecords(); }
        } resetAfter{this};
        {
            h3::Random rng;
            rng.Seed(seed);
            for (int32_t k = LoadRandCalls(lc.read); k > 0; --k) rng.Range(0, 255);
            if (!rngtrace::SameRng(h3mtest::o::kRand, rng)) {
                run.result = Result::Different;
                run.what = "the rand() state after the load (" + std::to_string(LoadRandCalls(lc.read)) + " draws: " +
                           std::to_string(lc.read.objectRandCalls) + " objects, " +
                           std::to_string(lc.read.questRandCalls) + " quests)";
                return run;
            }
        }
        if (resultsOnly_) {
            run.result = run.image == run.ours ? Result::Same : Result::Different;
            if (run.result == Result::Different) run.what = "results differ (compared alone)";
            return run;
        }
        if (run.image != 0 || run.ours != 0) {
            run.result = run.image != 0 && run.ours != 0 ? Result::BothFailed : Result::Different;
            run.what = run.image != 0 ? (run.ours != 0 ? "" : "the image's load failed, ours did not")
                                      : "ours failed: " + lc.error;
            // GF-IO-27: loadGame ignores load's result and the game goes on with what the read left in the game
            // object, so a failed load's partial state is compared as a whole load's (without the tail's globals:
            // game::load returns before them).
            if (run.result != Result::BothFailed) return run;
        }
        SaveGameState theirs;
        if (run.image == 0) {
            savetest::ReadImageGame(ls_.g, theirs);
        } else if (!ReadImageGameSeh(ls_.g, &theirs)) {
            run.result = Result::Different;
            run.what = "the failed load's partial state (" + lc.error + "): the image's state holds a pointer that faults "
                       "(heap garbage ours does not refuse)";
            return run;
        }
        // The save's undefined bytes (stack garbage the writer copies) are not game state: taken from ours.
        theirs.headerStack = ours.headerStack;
        theirs.nameBuffer = ours.nameBuffer;
        theirs.extras.boatPositionBits = ours.extras.boatPositionBits;  // the stack bits of the boats' packed positions
        // The pool counts' width is SoD_SP's session flag, not game memory (an extended save read with its hooks).
        theirs.sodSpCounts = ours.sodSpCounts;
        // The heroes' packed positions hold stack bits outside x:10, y:10 (at 16), z:4 (at 26).
        for (size_t i = 0; i < theirs.heroes.size() && i < ours.heroes.size(); ++i) {
            const uint32_t mask = 0x3fff03ffu;
            theirs.heroes[i].mixedPosition = (theirs.heroes[i].mixedPosition & mask) | (ours.heroes[i].mixedPosition & ~mask);
        }
        Recording a, b;
        savetest::OurFile fa(a), fb(b);
        SaveGameData(theirs, fa);
        SaveGameData(ours, fb);
        std::string d = FirstDiff(a.data, b.data);
        // The setup record whole: the save does not hold its handicaps (+8..+0x10), the load sets them (L2B-D01).
        for (size_t k = 0; k < ours.setupOptions.size() && d.empty(); ++k)
            if (theirs.setupOptions[k] != ours.setupOptions[k])
                d = "setup options +" + std::to_string(k) + ": " + std::to_string(theirs.setupOptions[k]) + " / " +
                    std::to_string(ours.setupOptions[k]);
        if (d.empty() && run.image == 0) d = CompareLoadGlobals(ls_.g, lc, ours);
        // A record with a NULL hero stops both saves there (the original's save dereferences it): the records'
        // pointers are compared here.
        for (size_t i = 0; d.empty() && i < theirs.records.size() && i < ours.records.size(); ++i)
            if (theirs.records[i].heroNull != ours.records[i].heroNull)
                d = "record " + std::to_string(i) + ": a NULL hero on one side only";
        if (!d.empty()) {
            run.result = Result::Different;
            run.what = (run.image != 0 ? "the failed load's partial state (" + lc.error + "): " : "") + d;
        }
        return run;
    }

    // Load() compares only the results, our state freed before the image's load (GF-IO13-B7's huge save).
    void ResultsOnly(bool on) { resultsOnly_ = on; }

    // The image's load alone (ours refuses the save as undefined: the comparison is only of that). Returns its result.
    int ImageLoad(const std::vector<uint8_t>& data, std::vector<readsites::ReadAt>* log = nullptr) {
        readsites::LogFile mf(data, log, SIZE_MAX);
        const int r = ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        ResetBrokenRecords();
        return r;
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
        const uint32_t code = throwcatch::CallGuarded([&] {
            ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        });
        ResetBrokenRecords();
        return code;
    }

    // GF-IO-26 (Diff_LoadGame_PoisonedRecords): loads in sequence on one game object, as the original's process makes
    // them. KeepRecords(true) leaves the image's m_eventRecords as each load left it (no ResetBrokenRecords); KeepOurs
    // gets our state after every Load (our side's game object for the next one).
    void KeepRecords(bool on) { keepRecords_ = on; }
    void KeepOurs(SaveGameState* to) { keepOurs_ = to; }
    // The image's m_eventRecords (game+0x4e7ac: _First, _Last, _End) and the size word of its heap entry (VC6's
    // small-block heap: the entry's size | 1 just before _First).
    struct ImageRecords {
        uint32_t first = 0, last = 0, end = 0, entry = 0;
    };
    ImageRecords Records() const {
        const uint32_t* v = reinterpret_cast<const uint32_t*>(ls_.g + 0x4e7ac + 4);
        ImageRecords r{v[0], v[1], v[2], 0};
        if (r.first) r.entry = *reinterpret_cast<const uint32_t*>(uintptr_t(r.first - 4));
        return r;
    }
    // Drops the image's vector (the records and the block leak) for a fresh sequence.
    void DropRecords() {
        uint32_t* v = reinterpret_cast<uint32_t*>(ls_.g + 0x4e7ac + 4);
        v[0] = v[1] = v[2] = 0;
    }
    // The image's load of `data` over a poisoned vector whose pushes would write past its heap block: the block is
    // swapped for a stand buffer first (the same capacity relative to it, so the image's checks decide as with the
    // block), the image loads (guarded), and the records it pushed are counted there. Then the vector is dropped (the
    // stand buffer is not the image's heap). `pushed` gets the vector's size after the load (-1: it faulted).
    int ImageOverrunLoad(const std::vector<uint8_t>& data, int32_t& pushed) {
        uint32_t* v = reinterpret_cast<uint32_t*>(ls_.g + 0x4e7ac + 4);
        std::vector<uint32_t> buf(0x10000, 0);
        const uint32_t base = uint32_t(uintptr_t(buf.data()));
        const uint32_t size = v[1] - v[0];
        if (size) std::memcpy(buf.data(), reinterpret_cast<const void*>(uintptr_t(v[0])), size);
        const uint32_t end = base + (v[2] - v[0]);
        v[0] = base;
        v[1] = base + size;
        v[2] = end;
        readsites::LogFile mf(data, nullptr, SIZE_MAX);
        int result = 0;
        const uint32_t code = throwcatch::CallGuarded([&] {
            result = ref::CallThis<int>(lg::kGameLoad, static_cast<void*>(ls_.g), static_cast<h3::map::MapFile*>(&mf));
        });
        pushed = code ? -1 : int32_t((v[1] - v[0]) / 4);
        // Every pointer the image wrote must lie in the stand buffer (its own block was not touched).
        if (!code && (v[0] != base || v[1] - base > buf.size() * 4)) pushed = -2;
        DropRecords();
        return code ? int(code) : result;
    }

private:
    bool keepRecords_ = false;
    SaveGameState* keepOurs_ = nullptr;
    // A load with a negative record count (loadRecordedEvents GOG 0x49dac0: reserve allocates max(n, 0) * 4 bytes
    // and sets the capacity's end to begin + n * 4, before the start) leaves the game's m_eventRecords (game+0x4e7ac)
    // with a negative capacity that the unsigned room checks take as huge: the next load's push_backs write past the
    // 8-byte block and break the image's heap (found under H3_FULL: a later clean load faulted in the small-block
    // heap or in the header's map destructor). The original's game object stays so poisoned; ours fails that load
    // (save_read.cpp ReadRecords) and has no such state, so the stand drops the vector (the block leaks) for the next
    // load to start clean.
    // GF-IO-23's probe: H3_KEEP_BROKEN_RECORDS=1 keeps the poisoned vector (the original's state) to show the fault
    // it causes later; H3_TRACE_RECORDS=1 prints each reset.
    void ResetBrokenRecords() {
        uint32_t* v = reinterpret_cast<uint32_t*>(ls_.g + 0x4e7ac + 4);  // begin, end, end of storage
        if (keepRecords_ || !v[0]) return;
        // Poisoned: the capacity before the block, or past the room of its heap entry (a count like 0x80000005: n * 4
        // wraps to a small positive capacity over operator new(0)'s two pointers; GF-IO-26).
        // Only operator new(0)'s entry (size word 0x11) can be so: other blocks' capacities are their own.
        const uint32_t entry = *reinterpret_cast<const uint32_t*>(uintptr_t(v[0] - 4));
        if (v[2] >= v[0] && !(entry == 0x11 && v[2] - v[0] > 8)) return;
        static const bool keep = std::getenv("H3_KEEP_BROKEN_RECORDS") != nullptr;
        static const bool trace = keep || std::getenv("H3_TRACE_RECORDS") != nullptr;
        if (trace) {
            std::printf("    [GF-IO-23] m_eventRecords left with a negative capacity (%d records)%s\n",
                        int32_t(v[2] - v[0]) / 4, keep ? ", kept" : ", reset");
            std::fflush(stdout);
        }
        if (!keep) v[0] = v[1] = v[2] = 0;
    }

    h3mtest::MapStand st_{test::OriginalDir()};
    h3mtest::LoadMapStand ls_;
    bool resultsOnly_ = false;
    bool ready_ = false;
    std::vector<uint8_t> adv_;
    uint32_t* advSlot_ = nullptr;
    uint32_t savedAdv_ = 0;
    std::vector<h3::game::ObjectTypeTraits> types_;
    std::vector<std::unique_ptr<SavedBytes>> saved_;
    h3::map::QuestTexts questTexts_;
    h3::res::ExeImage exe_;
    h3::save::LegacyScenarioWords legacyWords_;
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

namespace {
// wzx_HW's LoHook 0x4bc55a (HD+.MapRules) refuses every version but 0x2a and its own 0x2d. Ours keeps reading the older
// ones on purpose (the saves' compatibility), so the image runs the original instructions here.
struct AllSaveVersions {
#ifdef H3_HD_STAND
    std::unique_ptr<uistand::BytePatch> patch;
    AllSaveVersions() {
        if (h3::mod::HdMapRules())
            patch = std::make_unique<uistand::BytePatch>(0x4bc55a, std::vector<uint8_t>{0x83, 0xf8, 0x28, 0x7c, 0x15});
    }
#endif
};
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
        if (!PlainSave(files[fi], s, plain, true)) continue;  // with SoD_SP loaded: as it wrote them (task A2)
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
            if (SaveGameData(cut, of) == 0) {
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
    if (SaveGameData(s, f) != 0) return {};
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
    if (sizes == 3) {
        // GF-CAMP-08: the field extremes in turn (`variant` steps through them): scenario count {0, 1, 255}, hero pool
        // count {0, 2, 255}, heroes per pool {0, 1, 255} (one per pool when there are 255 pools), the first pool's
        // artifacts {0, 65535}, the assigned list {0, 255}, campaign byte {13, 20, 255}, map byte {0, 127, 128, 255},
        // the name's length {0, 1, 60, 70000}.
        const size_t v = variant;
        static const int kScenarios[] = {0, 1, 255}, kPools[] = {0, 2, 255}, kHeroes[] = {0, 1, 255};
        static const int kCampaigns[] = {13, 20, 255}, kMaps[] = {0, 127, 128, 255}, kNames[] = {0, 1, 60, 70000};
        c.scenarios.clear();
        // (each field on its own short cycle: every value of every field within the first five blocks)
        for (int i = 0; i < kScenarios[v % 3]; ++i)
            c.scenarios.push_back({uint8_t(i & 1), int32_t(i), int32_t(-i), uint8_t(i), uint8_t(i % 3)});
        const int pools = kPools[(v + 1) % 3];
        const int heroes = pools == 255 ? std::min(kHeroes[(v / 2 + 1) % 3], 1) : kHeroes[(v / 2 + 1) % 3];
        c.crossover.assign(size_t(pools), CrossoverGroup{});
        for (int g = 0; g < pools; ++g)
            for (int k = 0; k < heroes && !s.heroes.empty(); ++k)
                c.crossover[size_t(g)].heroes.push_back(s.heroes[size_t(g + k) % s.heroes.size()]);
        if (pools && v % 2)
            for (int k = 0; k < 65535; ++k) c.crossover[0].artifacts.push_back({int32_t(k % 144), int32_t(k % 7) - 1});
        c.i6c.assign((v + 1) % 2 ? 255 : 0, 3);
        c.bigCampaignIndex = kCampaigns[v % 3];
        c.mapIndex = uint8_t(kMaps[v % 4]);
        c.text = std::string(size_t(kNames[(v + 1) % 4]), char('a' + v % 26));
    }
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
    const AllSaveVersions allVersions;
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    const size_t perSave = test::Full() ? kOldVersionCount : 5;
    int bad = 0, compared = 0, failed = 0, notReproduced = 0, skipped = 0, campaigns = 0, legacyCampaigns = 0;
    size_t extremeStep = 0;
    std::array<int, 3> extremes{};  // GF-CAMP-08: alike, refused, failed on both sides
    int oneByteHeroes = 0;  // the old-version loads with the hero bytes 0x80 / 0x81 / 0xff
    std::array<std::array<int, 3>, 3> di5{};  // DI-Q8-5 (3) / (4), SP-24: alike, refused, other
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
            // GF-CAMP-08: from version 28 every fourth version of a campaign save carries the field extremes instead.
            const bool extremeCampaign = fi % 4 == 2 && version >= 28 && k % 4 == 3;
            if (extremeCampaign) MakeCampaign(legacy, extremeStep++, 3);
            else if (fi % 4 == 2 && k > 0) MakeCampaign(legacy, fi, int(k % 3));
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
            // DI-Q8-5 (3), (4): every other legacy campaign record (below version 28) with, in turn, a campaign byte
            // past the 7 x 4 scenario index table (the exe's constant words) and 5..12 scenarios, or the first
            // crossover hero's name run past its 13 bytes (strcpy into the hero's next fields; 0x3b7 reaches the
            // biography: refused).
            savetest::LegacyCampaignHack& hack = savetest::LegacyHack();
            hack = savetest::LegacyCampaignHack{};
            int hackKind = 0;
            if (legacy.campaign && version < 28 && k % 2 == 0) {
                hackKind = 1 + int((fi / 4 + k / 2) % 3);
                if (hackKind == 3) {
                    // SP-24: a scroll spell past 0..69: updateSpellList's byte in the stack hero's own record (70..97,
                    // -1..-70), its biography (-86: refused), past the record (98, 300, -2000: the stack, refused).
                    static const int32_t kSpells[] = {70, 71, 80, 97, -1, -40, -86, 98, 300, -2000};
                    hack.scrollSet = true;
                    hack.scrollSpell = kSpells[(fi / 4 + k) % 10];
                } else if (hackKind == 1) {
                    static const int8_t kCampaigns[] = {7, 9, 20, 64, 127, -1, -3, -128};
                    hack.rawCampaignSet = true;
                    hack.rawCampaign = kCampaigns[(fi / 4 + k) % 8];
                    hack.scenarios = int32_t(5 + (fi + k) % 8);
                } else {
                    static const int32_t kNames[] = {13, 14, 20, 40, 0x60, 0x3b7};
                    hack.longName = kNames[(fi / 4 + k) % 6];
                }
            }
            const std::vector<uint8_t> data = savetest::WriteLegacySave(legacy, version);
            hack = savetest::LegacyCampaignHack{};
            if (data.empty()) {
                ++skipped;
                continue;
            }
            const LoadStand::Run run = stand.Load(data, stand.ImageState(), fi + k);
            if (hackKind) ++di5[size_t(hackKind - 1)][run.result == LoadStand::Result::Same ? 0 : run.result == LoadStand::Result::NotReproduced ? 1 : 2];
            if (lossPosition16 && run.result == LoadStand::Result::NotReproduced) {
                const int image = stand.ImageLoad(data);
                ++lossPositions;
                if (image != 0 && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + " v16 (a lost hero's position): the image's load failed");
                continue;
            }
            if (extremeCampaign)
                ++extremes[run.result == LoadStand::Result::Same ? 0 : run.result == LoadStand::Result::NotReproduced ? 1 : 2];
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
    std::printf("  GF-CAMP-08: %zu campaign blocks with field extremes: %d alike, %d refused, %d failed or differ\n",
                extremeStep, extremes[0], extremes[1], extremes[2]);
    CHECK(extremeStep == 0 || extremes[0] > 0);
    std::printf("  DI-Q8-5: scenario indices past the table %d alike, %d refused, %d other; long crossover names %d "
                "alike, %d refused, %d other; SP-24 scroll spells %d alike, %d refused, %d other\n", di5[0][0],
                di5[0][1], di5[0][2], di5[1][0], di5[1][1], di5[1][2], di5[2][0], di5[2][1], di5[2][2]);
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
    const AllSaveVersions allVersions;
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
    int bad = 0, cases = 0, notReproduced = 0, faults = 0, longRumours = 0, negativeTownEvents = 0, bankErrors = 0;
    int eightStackBoxes = 0;  // DI-Q7-11
    int shipyardOwners = 0;   // GF-GAME-12
    int offMapLocations = 0, offMapBoats = 0, offMapCompared = 0;  // HD-A7b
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
        if (!test::InPart(fi)) continue;  // a split test (test::PartSpec): this part's saves only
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
        // DI-Q7-11: a black box of 8 stacks (a hacked save; the first box, or the last). Not last: the 8th stack's type
        // goes over the first count, its count over the next box's allocator pad (both load); last, or 9 stacks:
        // refused (the image is not run). The marked box has 7 stacks of types 100.. and counts 1001..; the 8th
        // (type 120, count 77) or 8th and 9th are put in after them.
        for (const bool lastBox : {false, true})
            for (const int extraStacks : {1, 2}) {
                if (lastBox && extraStacks == 2) continue;
                SaveGameState v = s;
                std::vector<h3::map::BlackBox>& boxes = v.map.objects.blackBoxes;
                while (boxes.size() < 2) boxes.push_back(boxes.empty() ? h3::map::BlackBox{} : boxes.back());
                h3::map::BlackBox& marked = lastBox ? boxes.back() : boxes.front();
                for (int k = 0; k < 7; ++k) {
                    marked.creatures.types[k] = 100 + k;
                    marked.creatures.counts[k] = 1001 + k;
                }
                std::vector<uint8_t> d = savetest::WriteLegacySave(v, 42);
                std::vector<uint8_t> mark = {7};
                for (int k = 0; k < 7; ++k)
                    for (const int w : {100 + k, 1001 + k}) {
                        mark.push_back(uint8_t(w));
                        mark.push_back(uint8_t(w >> 8));
                    }
                auto at = std::search(d.begin(), d.end(), mark.begin(), mark.end());
                if (lastBox)  // the last match: the last box
                    for (auto next = at; next != d.end();
                         next = std::search(next + 1, d.end(), mark.begin(), mark.end()))
                        at = next;
                if (at == d.end()) {
                    if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": the black box marker is not in the save");
                    continue;
                }
                *at = uint8_t(7 + extraStacks);
                const size_t after = size_t(at - d.begin()) + mark.size();
                const std::vector<uint8_t> extra = extraStacks == 1 ? std::vector<uint8_t>{120, 0, 77, 0}
                                                                    : std::vector<uint8_t>{120, 0, 77, 0, 121, 0, 0, 0};
                d.insert(d.begin() + std::ptrdiff_t(after), extra.begin(), extra.end());
                const std::string what = name + " black box with " + std::to_string(7 + extraStacks) + " stacks" +
                                         (lastBox ? " (the last)" : "");
                if (lastBox || extraStacks == 2) {
                    const LoadStand::Run run = stand.Load(d, base, fi);
                    stand.Load(plain, SaveGameState{}, fi);
                    ++cases;
                    if (run.result != LoadStand::Result::NotReproduced && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, what + ": not refused");
                    continue;
                }
                check(what, load(d), 0);
                ++eightStackBoxes;
            }
        // The magic is not checked.
        {
            std::vector<uint8_t> d = plain;
            std::memcpy(d.data(), "XYZ", 3);
            check(name + " magic", load(d), 0);
        }
        // AB (versions 19..30) in the forced low-Bink mode; RoE and SoD load.
        if (mode) {
            const AllSaveVersions allVersions;  // here alone: version 43 above is refused by the handler, not by the original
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
            // GF-IO-12: -2, -3 and INT_MIN as -1 (reserve's max(n, 0); while (count--) runs until the data ends).
            for (const int32_t negative : {-1, -2, -3, int32_t(0x80000000u)})
            for (size_t keep : {size_t(0), size_t(1), size_t(2), size_t(3)}) {
                if (negative != -1 && keep == 1) continue;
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
                std::memcpy(d.data() + countAt, &negative, 4);
                const LoadStand::Run run = stand.Load(d, base, fi);
                // The image's m_eventRecords (game +0x4e7ac) keeps the capacity's end before its start: the next
                // load's reserve would see room and push_back past the 8-byte buffer. Its end is taken as the
                // capacity (the records pushed fit in the entry; the next load deletes them and reallocates).
                uint8_t* g = stand.Game();
                std::memcpy(g + 0x4e7ac + 0xc, g + 0x4e7ac + 0x8, 4);
                stand.Load(plain, SaveGameState{}, fi);
                check(name + " record count " + std::to_string(negative) + " with " + std::to_string(keep) + " records",
                      run, -1);
            }
        }
        // GF-IO-12: current rumours of 300 .. 0x233 characters (game::loadRumours' strcpy into char[0x12d] runs on over
        // the canned flags, read again right after, then 2 padding bytes and the rumour vector's allocator word; 0x233
        // characters reach the vector's pointers: ours refuses, the image is not run). The text replaces a marker.
        {
            SaveGameState v = s;
            v.rumour.text = "Q7RUMOURMARK";
            const std::vector<uint8_t> marked = savetest::WriteLegacySave(v, 42);
            const uint8_t mark[] = {12, 0, 'Q', '7', 'R', 'U', 'M', 'O', 'U', 'R', 'M', 'A', 'R', 'K'};
            const auto at = std::search(marked.begin(), marked.end(), std::begin(mark), std::end(mark));
            if (at == marked.end()) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": the rumour marker is not in the save");
            } else {
                for (const uint16_t n : {uint16_t(300), uint16_t(301), uint16_t(0x22c), uint16_t(0x22d), uint16_t(0x232),
                                         uint16_t(0x233)}) {
                    std::vector<uint8_t> d(marked.begin(), at);
                    d.push_back(uint8_t(n));
                    d.push_back(uint8_t(n >> 8));
                    for (uint16_t k = 0; k < n; ++k) d.push_back(uint8_t('a' + (k + fi) % 26));
                    d.insert(d.end(), at + std::ptrdiff_t(sizeof mark), marked.end());
                    if (n == 0x233) {
                        const LoadStand::Run run = stand.Load(d, base, fi);
                        stand.Load(plain, SaveGameState{}, fi);
                        ++cases;
                        if (run.result != LoadStand::Result::NotReproduced && bad++ < 8)
                            test::Fail(__FILE__, __LINE__, name + ": a rumour of 0x233 characters not refused");
                        continue;
                    }
                    check(name + " current rumour of " + std::to_string(n) + " characters", load(d), 0);
                    ++longRumours;
                }
            }
        }
        // GF-IO-18: a town event (put first) whose message word is negative: TTimedEvent::Load returns at once, so the
        // event's resources .. period stay the resize temporary's stack bytes and the town byte, buildings and
        // creatures are read from the bytes after the word. Ours refuses (the image is not run). The word 0 (no
        // message) loads on both sides. The word replaces a marker message.
        {
            SaveGameState v = s;
            h3::map::TownEvent e;
            e.event.text = "Q7TOWNEVENTMARK";
            v.map.objects.townEvents.insert(v.map.objects.townEvents.begin(), e);
            const std::vector<uint8_t> marked = savetest::WriteLegacySave(v, 42);
            const uint8_t mark[] = {15, 0, 'Q', '7', 'T', 'O', 'W', 'N', 'E', 'V', 'E', 'N', 'T', 'M', 'A', 'R', 'K'};
            const auto at = std::search(marked.begin(), marked.end(), std::begin(mark), std::end(mark));
            if (at == marked.end()) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": the town event marker is not in the save");
            } else {
                for (const uint16_t word : {uint16_t(0), uint16_t(0x8000), uint16_t(0xffff)}) {
                    std::vector<uint8_t> d(marked.begin(), at);
                    d.push_back(uint8_t(word));
                    d.push_back(uint8_t(word >> 8));
                    d.insert(d.end(), at + std::ptrdiff_t(sizeof mark), marked.end());
                    if (word == 0) {
                        check(name + " town event without a message", load(d), 0);
                        continue;
                    }
                    const LoadStand::Run run = stand.Load(d, base, fi);
                    stand.Load(plain, SaveGameState{}, fi);
                    ++cases;
                    ++negativeTownEvents;
                    if (run.result != LoadStand::Result::NotReproduced && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + ": a town event message word " + std::to_string(word) +
                                                           " not refused (ours " + std::to_string(run.ours) + ")");
                }
            }
        }
        // GF-IO-20: a stream error inside a creature bank's four fixed reads (0x38, 0x1c, 4, 1 bytes, each checked
        // with `!= n`): the original's load fails there (-1). GF-IO-27: loadGame goes on with that partial game, whose
        // creature banks from the failed one on are the resize's stack temporaries (GF-IO-28: the next autosave writes
        // them and the bank cells reach them), so ours refuses it as the zone's case, not as the bank reads' own. The first bank's record starts with a marker (a
        // bank is put first when the save has none).
        {
            SaveGameState v = s;
            if (v.creatureBanks.empty()) v.creatureBanks.emplace_back();
            const uint8_t mark[] = {'Q', '7', 'B', 'A', 'N', 'K', 'M', 'A', 'R', 'K', '0', '1'};
            std::memcpy(v.creatureBanks[0].raw.data(), mark, sizeof mark);
            const std::vector<uint8_t> marked = savetest::WriteLegacySave(v, 42);
            const auto at = std::search(marked.begin(), marked.end(), std::begin(mark), std::end(mark));
            if (at == marked.end()) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": the bank marker is not in the save");
            } else {
                const size_t bank = size_t(at - marked.begin());
                for (const size_t inside : {size_t(0), size_t(0x10), size_t(0x38), size_t(0x40), size_t(0x54),
                                            size_t(0x56), size_t(0x58)}) {
                    const LoadStand::Run run = load(marked, bank + inside);
                    ++bankErrors;
                    if ((run.result != LoadStand::Result::NotReproduced ||
                         run.what.find("a failed load inside the creature banks") == std::string::npos) && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + ": a stream error at bank +" + std::to_string(inside) +
                                                           " not refused as the cleared lists' case: " + run.what);
                }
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
        // HD-A7b: setupShipyards over off-map locations (a hacked save). A hero on its cell whose saved location
        // (+7) is past the map's right edge, a boat on its cell likewise, a hero whose own x is past it (restored,
        // then obscured there). The original writes the cells those locations index (in the array: compared); on the
        // HD stand with HD.SoD's hook 0x4bc92b / guards 0x4d7950, 0x4d7840 kept, HD's handling (ours with
        // sodShipyardsOffMap / sodCellGuards).
        {
            const int32_t size = s.map.body.size;
            auto offMap = [&](const std::string& what, const LoadStand::Run& run) {
                offMapCompared += run.result != LoadStand::Result::NotReproduced;
                check(what, run, 0);
            };
            std::vector<size_t> heroCells, boatCells;
            for (size_t i = 0; i < s.map.body.cells.size(); ++i) {
                const h3::map::MapCell& c = s.map.body.cells[i];
                if (c.objectType == 34 && c.setup < s.heroes.size() && s.heroes[c.setup].isVisible) heroCells.push_back(i);
                if (c.objectType == 8 && c.setup < s.map.objects.boats.size() && s.map.objects.boats[c.setup].obscuring)
                    boatCells.push_back(i);
            }
            const int32_t row = size > 2 ? int32_t(fi % size_t(size - 2)) : 0;
            const int32_t past = size + int32_t(fi % 3);  // 0..2 past the edge: still inside the cell array
            if (!heroCells.empty() && past < 0x200) {
                SaveGameState v = s;
                h3::game::HeroState& h = v.heroes[v.map.body.cells[heroCells[fi % heroCells.size()]].setup];
                h.mixedPosition = (h.mixedPosition & ~(0x3ffu | 0x3ffu << 16 | 0xfu << 26)) | uint32_t(past) |
                                  uint32_t(row) << 16;
                offMap(name + " hero's saved location past the map", load(savetest::WriteLegacySave(v, 42)));
                ++offMapLocations;
            }
            if (!heroCells.empty()) {
                SaveGameState v = s;
                h3::game::HeroState& h = v.heroes[v.map.body.cells[heroCells[(fi + 1) % heroCells.size()]].setup];
                h.x = int16_t(past);
                h.y = int16_t(row);
                offMap(name + " hero's x past the map", load(savetest::WriteLegacySave(v, 42)));
                ++offMapLocations;
            }
            if (!boatCells.empty() && past < 0x200) {
                SaveGameState v = s;
                h3::map::Boat& b = v.map.objects.boats[v.map.body.cells[boatCells[fi % boatCells.size()]].setup];
                b.px = uint16_t(past);
                b.py = uint16_t(row);
                b.pz = 0;
                offMap(name + " boat's saved location past the map", load(savetest::WriteLegacySave(v, 42)));
                ++offMapLocations;
                ++offMapBoats;
            }
        }
        // GF-GAME-12: a shipyard trigger cell whose signed owner byte is 8..127 (a hacked save): setupShipyards
        // pushes into m_players[owner].m_shipyards past the eight players (the game object's following memory, read
        // as a vector): ours refuses (before, it indexed its own array of eight past the end). The image is not run.
        {
            SaveGameState v = s;
            constexpr uint8_t kShipyard = 87;
            constexpr uint16_t kTriggerBit = 0x1000;
            size_t at = SIZE_MAX;
            for (size_t i = 0; i < v.map.body.cells.size() && at == SIZE_MAX; ++i)
                if (v.map.body.cells[i].objectType == kShipyard && (v.map.body.cells[i].flags & kTriggerBit)) at = i;
            if (at == SIZE_MAX && !v.map.body.cells.empty()) {  // (no shipyard: the middle cell made one)
                at = v.map.body.cells.size() / 2;
                v.map.body.cells[at].objectType = kShipyard;
                v.map.body.cells[at].flags = uint16_t(v.map.body.cells[at].flags | kTriggerBit);
            }
            if (at != SIZE_MAX) {
                v.map.body.cells[at].setup = 8u + uint32_t(fi % 120);
                const LoadStand::Run run = stand.Load(savetest::WriteLegacySave(v, 42), base, fi);
                stand.Load(plain, SaveGameState{}, fi);
                ++cases;
                ++shipyardOwners;
                if (run.result != LoadStand::Result::NotReproduced && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + " shipyard owner " + std::to_string(8 + fi % 120) +
                                                       ": not refused (" + run.what + ")");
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
                "cases; %d long current rumours\n", files.size(), cases, results[0], results[1], results[2], notReproduced,
                faults, longRumours);
    std::printf("  DI-Q7-11: %d black boxes of 8 stacks loaded\n", eightStackBoxes);
    CHECK_EQ(bad, 0);
    NEED_AT_LEAST("long_rumours", longRumours, 1);
    NEED_AT_LEAST("eight_stack_boxes", eightStackBoxes, 1);
    NEED_AT_LEAST("shipyard_owners_past_8", shipyardOwners, 1);
    NEED_AT_LEAST("off_map_locations_compared", offMapCompared, 1);
    std::printf("  HD-A7b: %d off-map locations (%d boats), %d compared\n", offMapLocations, offMapBoats,
                offMapCompared);
    NEED_AT_LEAST("negative_town_events", negativeTownEvents, 1);
    NEED_AT_LEAST("bank_errors", bankErrors, 1);
}
TEST_PARTS(Diff_LoadGame_Errors);  // split by save across the suite runner's workers

// GF-IO13-B7: a save with 0x100001 templates (copies of the first; no object uses them) - the original resizes and
// reads them all (ours refused counts past 0x100000); the same save cut in the middle of the template list fails on
// both sides. The image needs ~70 MB in one block for the vector (plus its strings): after the other tests the 2 GB
// address space can be too fragmented (the image's operator new then aborts), so the case runs only with a free block
// of 512 MB (a filtered run gives it; the sample suite may skip it).
TEST(Diff_LoadGame_ManyTemplates) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    size_t largest = 0;
    MEMORY_BASIC_INFORMATION m{};
    for (uintptr_t a = 0x10000; a < 0x80000000u && VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m);
         a = uintptr_t(m.BaseAddress) + m.RegionSize) {
        if (m.State == MEM_FREE) largest = (std::max)(largest, size_t(m.RegionSize));
        if (m.RegionSize == 0) break;
    }
    if (largest < (size_t(512) << 20)) SKIP("the largest free block is under 512 MB");
    LoadStand stand;
    CHECK(stand.Ready());
    int ran = 0;
    for (size_t fi = 0; fi < files.size() && ran == 0; ++fi) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain) || s.map.objects.templates.empty()) continue;
        stand.Load(plain, SaveGameState{}, fi);
        const SaveGameState base = stand.ImageState();
        std::vector<uint8_t> d;
        {
            SaveGameState v = s;
            v.map.objects.templates.resize(0x100001, s.map.objects.templates[0]);
            d = savetest::WriteLegacySave(v, 42);
        }
        const std::string name = files[fi].filename().string();
        s = SaveGameState{};
        for (const bool cut : {false, true}) {
            if (cut) d.resize(d.size() / 2);
            stand.ResultsOnly(true);
            const LoadStand::Run r = stand.Load(d, base, fi);
            stand.ResultsOnly(false);
            stand.Load(plain, SaveGameState{}, fi);
            std::printf("  %s, 0x100001 templates%s: image %d, ours %d\n", name.c_str(), cut ? ", cut inside them" : "",
                        r.image, r.ours);
            // GF-IO-27: cut inside the templates the original fails in loadMapObjects and goes on with cells whose
            // objects are not loaded: ours refuses that as undefined (the image is not run).
            // FULL-GAPS-15: the cut data cannot hold the 0x100001 templates the 70 MB resize asks for: host-dependent.
            const bool refusedCut = cut && r.result == LoadStand::Result::NotReproduced &&
                                    (r.what.find("inside loadMapObjects") != std::string::npos ||
                                     r.what.find("host's heap block") != std::string::npos);
            if (!refusedCut && (r.result == LoadStand::Result::NotReproduced ||
                                r.result == LoadStand::Result::Different || r.ours != (cut ? -1 : 0)))
                test::Fail(__FILE__, __LINE__, name + (cut ? " cut" : "") + ": " + r.what);
        }
        ++ran;
    }
    CHECK_EQ(ran, 1);
}

// Data cut at every read site of the image's game::load (read_sites.h): the image's reads of a whole load are logged
// with their call sites, then the data is cut where the first read of each site starts (and where a site is reached
// from another caller), so every loader's short-read exit and its callers' checks of the failure run on both sides.
// Both must fail alike (-1). The saves: a few of the test saves, one made a campaign, each also written in old versions
// (the version-gated reads of RoE / AB / SoD).
TEST(Diff_LoadGame_CutAtReads) {
    const std::string game = test::OriginalDir();
    // GF-IO-07: H3_CUT_ALL takes every save on disk, not every 8th.
    std::vector<std::filesystem::path> files = UserSaves(game, readsites::CutAll());
    if (files.empty()) SKIP("no saved games");
    {  // the smallest saves (a load's time grows with the map): 3 in the sample, 10 with H3_FULL
        std::error_code ec;
        std::stable_sort(files.begin(), files.end(), [&](const auto& a, const auto& b) {
            return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
        });
        if (!readsites::CutAll()) files.resize(std::min(files.size(), size_t(test::Full() ? 10 : 3)));
    }
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, cases = 0, notReproduced = 0, loads = 0;
    size_t sites = 0;
    std::array<int, 3> results{};  // image 0 / -1 / other
    readsites::Seen seen;  // each read site once per caller chain (per load with H3_FULL)
    // GF-IO-07 (H3_CUT_ALL): each read site once per caller chain and save version over all the saves (one set per
    // version, never cleared): a site a later save reaches first is cut there. Clearing per load cut every save's
    // every site again (~200 s per save and version: 209 saves x 22 versions did not end in 150 min).
    std::map<std::string, readsites::Seen> seenAll;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        if (!test::InPart(fi)) continue;  // a split test (test::PartSpec): this part's saves only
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
            if (version == 42 || (!readsites::CutAll() && version == kVersions[1 + (fi % 4)]))
                variants.push_back({version, version == 42 ? plain : savetest::WriteLegacySave(s, version), ""});
        if (readsites::CutAll()) {  // GF-IO-07: every version the game takes (16..18, 25..41; 42 above)
            // The first two saves in every version, the others in one older version each by turns (the version-gated
            // reads are the same in every save; the versions' cut sites are each save's own only through its data).
            std::vector<int32_t> old;
            for (int32_t version = 16; version < 42; ++version)
                if (version <= 18 || version >= 25) old.push_back(version);
            for (size_t k = 0; k < old.size(); ++k)
                if (fi < 2 || k == fi % old.size())
                    variants.push_back({old[k], savetest::WriteLegacySave(s, old[k]), ""});
        }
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
            if (test::Full() && !readsites::CutAll()) seen.clear();
            readsites::Seen& sitesSeen = readsites::CutAll() ? seenAll[std::to_string(version) + variant.label] : seen;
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
            const int casesBefore = cases;
            for (size_t cut : readsites::CutPositions(log, data.size(), sitesSeen)) {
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
                    static const int shown = std::getenv("H3_MANY_FAILS") ? 1 << 30 : 8;
                    uint32_t site = 0;  // the image's read the cut falls in
                    for (const readsites::ReadAt& ra : log)
                        if (ra.pos <= cut && cut < ra.pos + size_t(ra.n > 0 ? ra.n : 1)) site = ra.site;
                    char siteText[16];
                    std::snprintf(siteText, sizeof siteText, " site %06x", site);
                    if (bad++ < shown)
                        test::Fail(__FILE__, __LINE__,
                                   name + " v" + std::to_string(version) + variant.label + " cut at " +
                                       std::to_string(cut) + siteText + ": image " +
                                       std::to_string(run.image) + ", ours " + std::to_string(run.ours) + " " + run.what);
                }
            }
            if (readsites::CutAll())  // a progress line per load (a long H3_CUT_ALL run shows where it is)
                std::printf("  %s v%d%s: %d cuts\n", name.c_str(), version, variant.label.c_str(), cases - casesBefore);
        }
    }
    std::printf("  %zu saves, %d whole loads logged (%zu read sites), %d cuts: the image returned 0 x%d, -1 x%d, other "
                "x%d; %d not reproduced\n",
                files.size(), loads, sites, cases, results[0], results[1], results[2], notReproduced);
    std::printf("  read sites: %d caller frames past the stack's top not read\n", readsites::g_outsideStack);
    CHECK_EQ(bad, 0);
    NEED_AT_LEAST("cuts", cases, 1);
}
TEST_PARTS(Diff_LoadGame_CutAtReads);  // split by save across the suite runner's workers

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

// GF-IO-14: the tail of SavedGameHeader::load (after SGameSetupOptions::load: the campaign word, SCampaign::load, the
// name, the difficulty, the dead count, the dead and human flags, the current player) checks no read and returns 0,
// so a save cut (or broken by a stream error) there is taken with stale values. The image's load(file) runs over one
// header for all cuts of a save, as the load window's getHeaders row; before each cut its dead and human flags get
// random bytes, which ours gets as the previous row's. Cases ours refuses (undefined: a campaign record or a name cut
// short, a current player keeping the image's address bytes) do not run the image.
TEST(Diff_GfIo14_HeaderTail) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    if (!stand.Ready()) return;
    std::mt19937 rng(1414);
    int bad = 0, cuts = 0, takenShort = 0, refused = 0, failedAlike = 0, campaigns = 0;
    std::map<std::string, int> refusedWhy;
    const size_t step = test::Full() ? 1 : 6;
    for (size_t fi = 0; fi < files.size(); fi += step) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        if ((fi / step) % 2 == 1) {  // a campaign record in the tail (SCampaign::load, unchecked)
            MakeCampaign(s, fi);
            plain = PlainOf(s);
            if (plain.empty()) continue;
        }
        size_t headerEnd = 0;
        {
            SaveGameState o;
            LoadReadContext c;
            if (LoadSavedGameHeaderAt(plain.data(), plain.size(), headerEnd, o, c) != 0) continue;
            campaigns += o.campaign != 0;
        }
        std::vector<uint8_t> raw(0x5a4 + 64, 0);
        uint8_t* header = raw.data() + (16 - uintptr_t(raw.data()) % 16) % 16;
        ref::CallThis<void*>(hn::kHeaderCtor, static_cast<void*>(header));
        const size_t from = headerEnd > 0x600 + 48 ? headerEnd - 0x600 : 48;
        for (size_t cut = from; cut <= headerEnd; ++cut) {
            for (const bool streamError : {false, true}) {
                if (streamError && (cut == headerEnd || (cut - from) % 3 != 0)) continue;
                std::array<uint8_t, 8> prevDead;
                std::array<uint32_t, 8> prevHuman;
                for (uint8_t& d : prevDead) d = uint8_t(rng() % 3 == 0 ? rng() : rng() % 2);
                for (uint32_t& h : prevHuman) h = rng() % 4 == 0 ? uint32_t(rng()) : rng() % 2;
                std::memcpy(header + 0x578, prevDead.data(), 8);
                std::memcpy(header + 0x580, prevHuman.data(), 32);
                std::vector<uint8_t> data(plain.begin(), plain.begin() + std::ptrdiff_t(streamError ? headerEnd : cut));
                SaveGameState o;
                LoadReadContext c;
                c.previousDead = &prevDead;
                c.previousHuman = &prevHuman;
                if (streamError) c.streamErrorAt = cut;
                std::string why;
                const int ours = LoadSavedGameHeader(data.data(), data.size(), o, c, &why);
                ++cuts;
                if (ours == kNotReproduced) {
                    ++refused;
                    ++refusedWhy[why.substr(0, why.find(" at "))];
                    continue;
                }
                h3::map::MemoryMapFile f(data, streamError ? cut : SIZE_MAX);
                const int image = ref::CallThis<int>(hn::kHeaderLoad, static_cast<void*>(header), static_cast<h3::map::MapFile*>(&f));
                const std::string what = name + (streamError ? " stream error at " : " cut at ") + std::to_string(cut);
                if (image != ours) {
                    if (bad++ < 8)
                        test::Fail(__FILE__, __LINE__, what + ": image " + std::to_string(image) + ", ours " + std::to_string(ours));
                    continue;
                }
                if (image != 0) {
                    ++failedAlike;
                    continue;
                }
                takenShort += cut < headerEnd;
                auto i32 = [&](size_t off) { int32_t v; std::memcpy(&v, header + off, 4); return v; };
                const char* np = *reinterpret_cast<char* const*>(header + 0x560 + 4);
                const size_t nl = *reinterpret_cast<const uint32_t*>(header + 0x560 + 8);
                const std::string imageName = np ? std::string(np, nl) : std::string();
                std::string diff;
                if ((header[0x4e0] != 0) != (o.campaign != 0)) diff += " campaign";
                if (imageName != o.saveName) diff += " name";
                // The bytes a short read leaves in [EBP+8] are the name string's address (0x4bc9f2, host-dependent):
                // only the bytes read (or copied from a read byte) are compared. `missing`: the bytes past the cut;
                // the tail after the difficulty word is 45 bytes (dead count 1, flags 8 + 32, current player 4).
                const int64_t missing = int64_t(headerEnd) - int64_t(cut);
                const uint32_t slotKnown = (missing <= 3 ? 0x000000ffu : 0) | (missing <= 2 ? 0x0000ff00u : 0) |
                                           (missing <= 46 ? 0x00ff0000u : 0) | (missing <= 45 ? 0xff000000u : 0);
                auto differs = [&](uint32_t a, uint32_t b, uint32_t mask) { return ((a ^ b) & mask) != 0; };
                if (differs(uint32_t(i32(0x570)) << 16, uint32_t(uint16_t(o.f1f454)) << 16, slotKnown & 0xffff0000u))
                    diff += " difficulty " + std::to_string(i32(0x570)) + "/" + std::to_string(o.f1f454);
                if (differs(uint32_t(i32(0x574)) << 24, uint32_t(uint8_t(o.f1f635)) << 24, slotKnown & 0xff000000u))
                    diff += " dead count " + std::to_string(i32(0x574)) + "/" + std::to_string(o.f1f635);
                if (std::memcmp(header + 0x578, o.isDead.data(), 8) != 0) diff += " dead flags";
                if (std::memcmp(header + 0x580, c.humanFlags.data(), 32) != 0) diff += " human flags";
                if (differs(uint32_t(i32(0x5a0)), uint32_t(o.currentPlayer), slotKnown))
                    diff += " current player " + std::to_string(i32(0x5a0)) + "/" + std::to_string(o.currentPlayer);
                if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ":" + diff);
            }
        }
    }
    std::printf("  %d cuts (%d saves with a campaign): %d taken short alike, %d failed alike, %d refused as undefined\n",
                cuts, campaigns, takenShort, failedAlike, refused);
    for (const auto& [why, n] : refusedWhy) std::printf("    refused %d: %s\n", n, why.c_str());
    CHECK(takenShort > 0);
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

// ADV-F13: type_quest::load stores the seer hut byte as `byte != 0` (0x56cd2f SETNZ). Saves whose quests' first byte is
// 2, 0x7f, 0x80 or 0xff (hacked): loaded on both sides, the state saved again byte for byte (the image writes 1).
// Without H3_FULL every 4th save.
TEST(Diff_QuestSeerHutByte_SaveLoad) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    static const uint8_t kBytes[] = {2, 0x7f, 0x80, 0xff};
    int bad = 0, compared = 0, imageFailed = 0, hacked = 0;
    const size_t step = test::Full() ? 1 : 4;
    for (size_t fi = 0; fi < files.size(); fi += step) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        std::vector<h3::map::Quest>& quests = s.map.objects.quests;
        if (quests.empty()) continue;
        for (size_t k = 0; k < quests.size(); ++k) quests[k].seerHut = kBytes[(fi / step + k) % std::size(kBytes)];
        hacked += int(quests.size());
        plain = PlainOf(s);
        if (plain.empty()) continue;
        const LoadStand::Run run = stand.Load(plain, SaveGameState{}, fi);
        switch (run.result) {
        case LoadStand::Result::Same: ++compared; break;
        case LoadStand::Result::BothFailed: ++imageFailed; break;
        case LoadStand::Result::NotReproduced:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": not reproduced: " + run.what);
            break;
        case LoadStand::Result::Different:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
            break;
        }
    }
    std::printf("  %d saves (%d quests with a hacked seer hut byte) loaded alike, %d failed on both sides\n", compared,
                hacked, imageFailed);
    CHECK(compared > 0);
    CHECK_EQ(bad, 0);
}

// OORR-Q7-15 / OORR-Q7-16: game::loadMinePool GOG 0x4b9340 and loadGarrisonPool 0x4b96f0 test `cmp size,count; jnc`
// on the pool NewfullMap::load cleared, so a count of 0 takes the shrink-test blocks (0x4b93e0 / 0x4b93e5, 0x4b976f /
// 0x4b9774; the erase after them stays dead). Saves with an empty mine pool, an empty garrison pool or both (the
// pools cleared and the state saved again; the cells keep their indices, which a load does not follow), plus every
// save whose map has none to begin with. Without H3_FULL every 4th save.
TEST(Diff_EmptyPools_SaveLoad) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, compared = 0, imageFailed = 0, noMines = 0, noGarrisons = 0;
    const size_t step = test::Full() ? 1 : 4;
    for (size_t fi = 0; fi < files.size(); fi += step) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        const size_t kind = (fi / step) % 3;
        if (kind != 1) s.map.objects.mines.clear();
        if (kind != 0) s.map.objects.garrisons.clear();
        noMines += s.map.objects.mines.empty();
        noGarrisons += s.map.objects.garrisons.empty();
        plain = PlainOf(s);
        if (plain.empty()) continue;
        const LoadStand::Run run = stand.Load(plain, SaveGameState{}, fi);
        switch (run.result) {
        case LoadStand::Result::Same: ++compared; break;
        case LoadStand::Result::BothFailed: ++imageFailed; break;
        case LoadStand::Result::NotReproduced:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": not reproduced: " + run.what);
            break;
        case LoadStand::Result::Different:
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
            break;
        }
    }
    std::printf("  %d saves loaded alike (%d with no mines, %d with no garrisons), %d failed on both sides\n", compared,
                noMines, noGarrisons, imageFailed);
    CHECK(compared > 0 && noMines > 0 && noGarrisons > 0);
    CHECK_EQ(bad, 0);
}

// GF-IO13-B3: NewfullMap::loadMapLayer resizes a cell's draw vector to the save's count and reads count * 4 bytes, with
// no limit of its own: a save holding 0x100001 or more draws on one cell (4 MiB of draws) loads in the original. The
// first cell of a few saves given 0x100000, 0x100001 and 0x180000 draws (copies of its own draws, or of object 0),
// saved again by ours and loaded on both sides: the same state (the draw lists included) or the same failure.
TEST(Diff_GfIo13B3_ManyDraws) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    static const size_t kCounts[] = {0x100000, 0x100001, 0x180000};
    int bad = 0, compared = 0, imageFailed = 0, big = 0;
    const size_t saves = test::Full() ? 6 : 2;
    for (size_t fi = 0, done = 0; fi < files.size() && done < saves; ++fi) {
        const std::string name = files[fi].filename().string();
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        if (s.map.body.cells.empty()) continue;
        ++done;
        for (size_t k = 0; k < std::size(kCounts); ++k) {
            SaveGameState hacked = s;
            std::vector<h3::map::ObjectDraw>& draws = hacked.map.body.cells[(fi * 7 + k) % hacked.map.body.cells.size()].draws;
            const std::vector<h3::map::ObjectDraw> own = draws;
            draws.resize(kCounts[k]);
            for (size_t i = own.size(); i < draws.size(); ++i)
                draws[i] = own.empty() ? h3::map::ObjectDraw{} : own[i % own.size()];
            big += kCounts[k] > 0x100000;
            const std::vector<uint8_t> bytes = PlainOf(hacked);
            if (bytes.empty()) continue;
            const LoadStand::Run run = stand.Load(bytes, SaveGameState{}, fi);
            switch (run.result) {
            case LoadStand::Result::Same: ++compared; break;
            case LoadStand::Result::BothFailed: ++imageFailed; break;
            case LoadStand::Result::NotReproduced:
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": not reproduced: " + run.what);
                break;
            case LoadStand::Result::Different:
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
                break;
            }
        }
    }
    std::printf("  %d saves with a cell of many draws loaded alike (%d above 0x100000), %d failed on both sides\n",
                compared, big, imageFailed);
    CHECK(compared > 0);
    CHECK_EQ(bad, 0);
}

// ADV-F20: a hacked save whose object-template count and / or object count is 0: NewfullMap::loadMapObjects' resize(0)
// takes the "the list is at least n long" arm (GOG 0x504c2e / 0x504c35 for the templates, 0x504f6b / 0x504f72 for the
// objects) and does nothing; ours resizes to 0. Each variant loads on both sides from the state a load of the stock
// save left (the lists not empty before: the vector's buffer stays, size 0), the results and the whole state compared.
// Cells that still draw objects then index the emptied lists: the original reads the previous load's records left in
// the buffer (aiExamineMap's getSpecialTerrain), which ours does not model (it refuses: counted apart). So half of the
// variants also empty every cell's drawn-object list: a consistent save without objects, compared whole.
TEST(Diff_LoadGame_ZeroObjects) {
    const std::string game = test::OriginalDir();
    std::vector<std::filesystem::path> files = UserSaves(game);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    int bad = 0, same = 0, bothFailed = 0, ran = 0, stale = 0;
    const size_t step = test::Full() ? 1 : 8;
    for (size_t fi = 0; fi < files.size() && bad < 8; fi += step) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain) || s.map.objects.templates.empty()) continue;
        const std::string name = files[fi].filename().string();
        for (int kind = 0; kind < 6; ++kind) {  // templates 0, objects 0, both; then the same without drawn objects
            stand.Load(plain, SaveGameState{}, fi);
            const SaveGameState base = stand.ImageState();
            SaveGameState v = s;
            if (kind % 3 != 1) v.map.objects.templates.clear();
            if (kind % 3 != 0) v.map.objects.objects.clear();
            const bool noDraws = kind >= 3;
            if (noDraws)
                for (h3::map::MapCell& c : v.map.body.cells) c.draws.clear();
            const std::vector<uint8_t> d = savetest::WriteLegacySave(v, 42);
            const LoadStand::Run r = stand.Load(d, base, fi * 6 + size_t(kind));
            ++ran;
            static const char* const kKinds[] = {"no templates", "no objects", "no templates and no objects"};
            switch (r.result) {
            case LoadStand::Result::Same: ++same; break;
            case LoadStand::Result::BothFailed: ++bothFailed; break;
            case LoadStand::Result::NotReproduced:
                if (!noDraws) {  // the cells' drawn objects index the emptied lists (the stale buffer's records)
                    ++stale;
                    break;
                }
                [[fallthrough]];
            default:
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, name + " (" + kKinds[kind % 3] + (noDraws ? ", no drawn objects" : "") +
                                                       "): " + r.what);
                break;
            }
        }
    }
    std::printf("  %d loads with zero counts: %d alike, %d failed on both sides, %d refused (stale drawn objects)\n", ran,
                same, bothFailed, stale);
    CHECK(same > 0);
    CHECK_EQ(bad, 0);
}

namespace {

// The `n` smallest test saves (a load's time grows with the map).
std::vector<std::filesystem::path> SmallestSaves(const std::string& game, size_t n) {
    std::vector<std::filesystem::path> files = UserSaves(game, true);
    std::error_code ec;
    std::stable_sort(files.begin(), files.end(), [&](const auto& a, const auto& b) {
        return std::filesystem::file_size(a, ec) < std::filesystem::file_size(b, ec);
    });
    if (files.size() > n) files.resize(n);
    return files;
}

// The tallies of a generator over changed saves: each change loaded on both sides from the same state (then the
// plain save again: a failed load leaves a partial game), the results and (both 0) the whole loaded state compared.
struct SaveFuzz {
    LoadStand& stand;
    int bad = 0, cases = 0, same = 0, bothFailed = 0, notReproduced = 0;
    std::map<std::string, int> notReproducedWhy;
    void Run(const std::string& what, const std::vector<uint8_t>& d, const SaveGameState& base,
             const std::vector<uint8_t>& plain, size_t variant) {
        // H3_TRACE_CASES=1: each case's name before it runs (to find the one that breaks the image).
        // H3_FUZZ_FROM=N: the cases before N are skipped (counted only).
        static const bool trace = std::getenv("H3_TRACE_CASES") != nullptr;
        static const int from = std::getenv("H3_FUZZ_FROM") ? std::atoi(std::getenv("H3_FUZZ_FROM")) : 0;
        if (cases < from) {
            ++cases;
            return;
        }
        if (trace) {
            std::printf("  case %d: %s\n", cases, what.c_str());
            std::fflush(stdout);
        }
        const LoadStand::Run r = stand.Load(d, base, variant);
        stand.Load(plain, SaveGameState{}, variant);
        ++cases;
        switch (r.result) {
        case LoadStand::Result::Same: ++same; break;
        case LoadStand::Result::BothFailed: ++bothFailed; break;
        case LoadStand::Result::NotReproduced: ++notReproduced; ++notReproducedWhy[r.what.substr(0, 60)]; break;
        case LoadStand::Result::Different:
            if (bad++ < 8)
                test::Fail(__FILE__, __LINE__, what + ": image " + std::to_string(r.image) + ", ours " +
                                                   std::to_string(r.ours) + " " + r.what);
            break;
        }
    }
    void Print(const char* title) const {
        std::printf("  %s: %d loads: %d alike, %d failed on both sides, %d not reproduced\n", title, cases, same,
                    bothFailed, notReproduced);
        for (const auto& [why, n] : notReproducedWhy) std::printf("    not reproduced: %s: %d\n", why.c_str(), n);
    }
};

}  // namespace

// FULL-GAPS-15: a dword pool count of a large element type past the 64 MB block the image's heap always gave
// (map::HostAllocates) where the data cannot hold that many elements: the image's resize asks count * sizeof bytes
// of its 32-bit heap and may run out of it and terminate (the full fuzz's rumour count 0x1000000 asked 320 MB) or
// fail later, so ours refuses it as host-dependent and the image is not run (a count the data holds loads as the
// original: Diff_LoadGame_ManyTemplates). Each dword pool of the GOG save (the timed events 0x34, the town events 0x50, the object templates 0x44,
// the objects 0xC, the rumours 0x14) is found as the first byte where the save with that list emptied and with one
// element differ; the count there is set to one past the block, to 0x1000000 and to 0x7fff0000 (refused), and to the
// largest count the block holds (not refused for the host: run on both sides when the address space has a free
// block of 256 MB for the image's 64 MB vector, as Diff_LoadGame_ManyTemplates).
TEST(Diff_LoadGame_PoolCountsPastHostBlock) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> files = SmallestSaves(game, test::Full() ? 3 : 1);
    if (files.empty()) SKIP("no saved games");
    size_t largest = 0;
    MEMORY_BASIC_INFORMATION m{};
    for (uintptr_t a = 0x10000; a < 0x80000000u && VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m);
         a = uintptr_t(m.BaseAddress) + m.RegionSize) {
        if (m.State == MEM_FREE) largest = (std::max)(largest, size_t(m.RegionSize));
        if (m.RegionSize == 0) break;
    }
    const bool boundaryOnImage = largest >= (size_t(256) << 20);
    LoadStand stand;
    CHECK(stand.Ready());
    constexpr uint64_t kBlock = 0x4000000;  // map::kHostBlockLimit
    struct Pool {
        const char* name;
        uint64_t size;  // the image's element
        std::function<void(SaveGameState&, bool one)> set;
    };
    const Pool pools[] = {
        {"timed events", 0x34, [](SaveGameState& v, bool one) { v.map.events.assign(one ? 1 : 0, h3::map::TimedEvent{}); }},
        {"town events", 0x50,
         [](SaveGameState& v, bool one) { v.map.objects.townEvents.assign(one ? 1 : 0, h3::map::TownEvent{}); }},
        {"templates", 0x44,
         [](SaveGameState& v, bool one) {
             if (one) v.map.objects.templates.resize(1);
             else v.map.objects.templates.clear();
         }},
        {"objects", 0xC,
         [](SaveGameState& v, bool one) {
             if (one) v.map.objects.objects.resize(1);
             else v.map.objects.objects.clear();
         }},
        {"rumours", 0x14, [](SaveGameState& v, bool one) { v.scenario.rumors.assign(one ? 1 : 0, h3::map::Rumor{}); }},
    };
    int bad = 0, refused = 0, boundary = 0, boundarySkipped = 0, located = 0;
    std::map<std::string, int> boundaryResults;
    for (size_t fi = 0; fi < files.size() && bad < 8; ++fi) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        const std::string name = files[fi].filename().string();
        stand.Load(plain, SaveGameState{}, fi);
        const SaveGameState base = stand.ImageState();
        for (const Pool& p : pools) {
            SaveGameState a = s, b = s;
            p.set(a, false);
            p.set(b, true);
            std::vector<uint8_t> da = savetest::WriteLegacySave(a, 42);
            const std::vector<uint8_t> db = savetest::WriteLegacySave(b, 42);
            size_t at = 0;
            while (at < da.size() && at < db.size() && da[at] == db[at]) ++at;
            uint32_t ca = 0, cb = 0;
            if (at + 4 <= da.size()) std::memcpy(&ca, da.data() + at, 4);
            if (at + 4 <= db.size()) std::memcpy(&cb, db.data() + at, 4);
            if (ca != 0 || cb != 1) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " " + p.name + ": the count not found");
                continue;
            }
            ++located;
            const uint32_t fits = uint32_t(kBlock / p.size);
            for (const uint32_t count : {fits + 1, 0x1000000u, 0x7fff0000u, fits}) {
                const bool past = uint64_t(count) * p.size > kBlock;
                if (!past && !boundaryOnImage) {
                    ++boundarySkipped;
                    continue;
                }
                std::vector<uint8_t> d = da;
                std::memcpy(d.data() + at, &count, 4);
                const LoadStand::Run r = stand.Load(d, base, fi);
                stand.Load(plain, SaveGameState{}, fi);
                const bool host = r.result == LoadStand::Result::NotReproduced &&
                                  r.what.find("host's heap block") != std::string::npos;
                const std::string what = name + " " + p.name + " count " + std::to_string(count);
                if (past) {
                    ++refused;
                    if (!host && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": not refused for the host: " + r.what);
                    continue;
                }
                ++boundary;
                static const char* const kResults[] = {"alike", "failed alike", "not reproduced", "different"};
                ++boundaryResults[std::string(p.name) + ": " + kResults[int(r.result)] + " " + r.what.substr(0, 70)];
                if ((host || r.result == LoadStand::Result::Different) && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, what + ": " + r.what);
            }
        }
    }
    std::printf("  %d pool counts located: %d past the host block refused, %d at the block's largest count compared "
                "(%d skipped: no free block of 256 MB)\n", located, refused, boundary, boundarySkipped);
    for (const auto& [k, n] : boundaryResults) std::printf("    %s: %d\n", k.c_str(), n);
    CHECK(located >= 5);
    CHECK_EQ(bad, 0);
}

// GF-IO-09 (a): the saved game's header ladder - the version {0, 15..19, 24, 25, 30, 31, 39..43, 0x7fffffff, -1} (the
// versions the game takes written by the legacy writer, the others patched into a current save) x the magic (as
// written, 'C', 'X', a non-zero byte 5 or 7: SavedGameHeader::load does not check it) x the map kind dword of
// versions 40..42 (as written, 0, 1, 2, 3, 99) x the forced low-Bink resource mode x a campaign or a single scenario,
// on the smallest test save. Every 4th combination in the sample, all with H3_FULL.
TEST(Diff_LoadGame_HeaderLadder) {
    const std::vector<std::filesystem::path> files = SmallestSaves(test::OriginalDir(), 1);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    SaveFuzz fz{stand};
    int32_t* mode = reinterpret_cast<int32_t*>(
        const_cast<uint8_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))));
    if (!mode) SKIP("no resource mode");
    const int32_t savedMode = *mode;
    SaveGameState s0;
    std::vector<uint8_t> plain;
    if (!PlainSave(files[0], s0, plain)) SKIP("the save is not read");
    stand.Load(plain, SaveGameState{}, 0);
    const SaveGameState base = stand.ImageState();
    static const int32_t kVersions[] = {0, 15, 16, 17, 18, 19, 24, 25, 30, 31, 39, 40, 41, 42, 43, 45, 0x7fffffff, -1};
    constexpr int32_t kHwVersion = 45;  // wzx_HW's saves: one more dword (1 or 2) behind the version
    size_t combo = 0;
    const size_t every = test::Full() ? 1 : 4;
    for (int campaign = 0; campaign < 2; ++campaign) {
        SaveGameState s = s0;
        if (campaign) MakeCampaign(s, 3);
        for (int32_t version : kVersions) {
            // wzx_HW (HD+.MapRules) refuses every other version but 42; ours goes on reading the original's older ones.
            if (h3::mod::HdMapRules() && version < 42) continue;
            const bool written = (version >= 16 && version <= 18) || (version >= 25 && version <= 42);
            std::vector<uint8_t> d = written ? savetest::WriteLegacySave(s, version) : PlainOf(s);
            if (d.size() < 16) continue;
            if (!written) std::memcpy(d.data() + 8, &version, 4);
            if (version == kHwVersion) d.insert(d.begin() + 12, 4, uint8_t(0));
            for (int magic = 0; magic < 5; ++magic) {
                std::vector<uint8_t> dm = d;
                if (magic == 1) dm[4] = 'C';
                if (magic == 2) dm[4] = 'X';
                if (magic == 3) dm[5] = 1;
                if (magic == 4) dm[7] = 0xff;
                static const int32_t kKinds[] = {-2, 0, 1, 2, 3, 99};  // -2: as written
                for (int32_t kind : kKinds) {
                    if (kind != -2 && !(version >= 40 && version <= 42) && version != kHwVersion) continue;
                    std::vector<uint8_t> dk = dm;
                    if (kind != -2) std::memcpy(dk.data() + 12, &kind, 4);
                    for (int bink = 0; bink < 2; ++bink) {
                        if (combo++ % every != 0) continue;
                        *mode = bink ? 2 : savedMode == 2 ? 3 : savedMode;
                        const std::string what = files[0].filename().string() + (campaign ? " campaign" : "") + " v" +
                                                 std::to_string(version) + " magic " + std::to_string(magic) +
                                                 " kind " + std::to_string(kind) + (bink ? " forced Bink" : "");
                        fz.Run(what, dk, base, plain, combo);
                        *mode = savedMode;
                    }
                }
            }
        }
    }
    *mode = savedMode;
    fz.Print("header ladder");
    CHECK_EQ(fz.bad, 0);
    NEED_AT_LEAST("cases", fz.cases, 1);
}

namespace {
enum class SaveFuzzKind { Values, Strings };

// GF-IO-09 (b) / GF-IO-08 (saves): the smallest saves' whole loads logged (read_sites.h), then each read site's
// field changed - the value ladder of its width (Values), or each string field's length ladder (Strings: the save's
// strings are game::loadString's word length or the std::string dword length, the body resized) - and loaded on both
// sides. One site chain once over the saves. The sample takes every `sampleEvery`-th change; H3_FULL all of them,
// split by change across the runner's parts.
void RunSaveFuzz(SaveFuzzKind kind, size_t saves, size_t sampleEvery) {
    const std::vector<std::filesystem::path> files = SmallestSaves(test::OriginalDir(), saves);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    SaveFuzz fz{stand};
    readsites::Seen seen, seen2;
    const size_t every = test::Full() ? 1 : sampleEvery;
    size_t item = 0;
    for (size_t fi = 0; fi < files.size(); ++fi) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[fi], s, plain)) continue;
        stand.Load(plain, SaveGameState{}, fi);
        const SaveGameState base = stand.ImageState();
        std::vector<readsites::ReadAt> log;
        const LoadStand::Run whole = stand.Load(plain, base, fi, SIZE_MAX, &log);
        stand.Load(plain, SaveGameState{}, fi);
        if (whole.result != LoadStand::Result::Same) continue;
        const size_t phase = fi % every;
        auto keep = [&](size_t i) { return i % every == phase; };
        std::vector<readsites::Mutation> muts;
        if (kind == SaveFuzzKind::Values) {
            muts = readsites::ValueMutations(log, plain, seen, keep);
        } else {
            muts = readsites::StringMutations(log, plain, 2, seen, keep);
            std::vector<readsites::Mutation> m4 = readsites::StringMutations(log, plain, 4, seen2, keep);
            muts.insert(muts.end(), m4.begin(), m4.end());
        }
        for (const readsites::Mutation& m : muts) {
            if (!test::InPart(item++)) continue;  // a split test: this part's changes only
            fz.Run(files[fi].filename().string() + " " + m.what, m.Apply(plain), base, plain, fi + m.pos);
        }
    }
    std::printf("  %zu saves, %zu site chains\n", files.size(), seen.size() + seen2.size());
    fz.Print(kind == SaveFuzzKind::Values ? "field values" : "string lengths");
    CHECK_EQ(fz.bad, 0);
    NEED_AT_LEAST("cases", fz.cases, 1);
}
}  // namespace

// GF-IO-09 (b): the save field fuzzer driven by the read-site log (the 2 smallest saves; every 64th change sampled).
TEST(Diff_LoadGame_FieldFuzz) { RunSaveFuzz(SaveFuzzKind::Values, 2, 64); }
TEST_PARTS(Diff_LoadGame_FieldFuzz);

// GF-IO-08 (saves): the string length ladder over every string field of the 2 smallest saves (every 8th sampled).
TEST(Diff_LoadGame_StringLadder) { RunSaveFuzz(SaveFuzzKind::Strings, 2, 8); }
TEST_PARTS(Diff_LoadGame_StringLadder);

namespace {
// GF-IO-26: our model of m_eventRecords' block against the image's vector: "" or the difference.
std::string CompareRecordStorage(const LoadStand::ImageRecords& im, const RecordStorage& b, size_t size) {
    if ((im.first != 0) != b.block) return "the block (image " + std::to_string(im.first != 0) + ")";
    if (!im.first) return {};
    const int32_t capacity = int32_t(im.end - im.first) >> 2;
    if (capacity != b.capacity)
        return "the capacity: image " + std::to_string(capacity) + ", ours " + std::to_string(b.capacity);
    if ((im.last - im.first) / 4 != size)
        return "the size: image " + std::to_string((im.last - im.first) / 4) + ", ours " + std::to_string(size);
    // A poisoned block's room from the heap entry's size word (size | 1, the two size words take 8 bytes).
    if (b.Poisoned()) {
        const int32_t room = int32_t(((im.entry & ~1u) - 8) / 4);
        if (!(im.entry & 1) || room != b.room)
            return "the poisoned block's room: image entry " + std::to_string(im.entry) + ", ours " +
                   std::to_string(b.room);
    }
    return {};
}
}  // namespace

// GF-IO-26 (GF-IO-23's cause): a save whose record count makes loadRecordedEvents' reserve wrap (GOG 0x49dac0: a
// negative count, operator new(0), _End = _First + n * 4) leaves the game object's m_eventRecords with a capacity past
// its two-pointer block; the load itself fails at the data's end. The game object keeps that vector: a later load of a
// clean save pushes its third record past the block (the image's heap breaks there and faults later - GF-IO-23 - while
// its load returns 0); ours refuses that load at that push. Each sequence loads on one game object without the stand's
// reset: (1) the poisoning save with k1 records and the data's end, (2) a clean save with k2 records, (3) one with
// three; after each load our block model is compared with the image's vector (capacity, size, the heap entry's room);
// where ours refuses, the image loads over a stand buffer swapped in for its block and must push past the room as ours
// says. Also type_record_shroud's negative change count (its own block, one change of room).
TEST(Diff_LoadGame_PoisonedRecords) {
    const std::vector<std::filesystem::path> files = SmallestSaves(test::OriginalDir(), 1);
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    SaveGameState s0;
    std::vector<uint8_t> plain;
    if (!PlainSave(files[0], s0, plain)) SKIP("the save is not read");
    stand.KeepRecords(true);
    SaveGameState ours;
    stand.KeepOurs(&ours);
    // The save with k player-death records (type 10: the base's player byte and the dead player).
    auto withRecords = [&](int k) {
        SaveGameState s = s0;
        s.records.clear();
        for (int i = 0; i < k; ++i) {
            EventRecord e = CreateEventRecord(kRecordPlayerDeath);
            e.raw[4] = uint8_t(i % 8);
            e.raw[8] = uint8_t((i + 3) % 8);
            s.records.push_back(e);
        }
        return PlainOf(s);
    };
    const std::vector<uint8_t> none = withRecords(0);
    CHECK(none.size() >= 4);
    const size_t countAt = none.size() - 4;  // the records are the plain save's last block
    // The save with the count n and the record bytes of withRecords(k) (then the data ends).
    auto withCount = [&](int32_t n, int k) {
        std::vector<uint8_t> d = withRecords(k);
        std::memcpy(d.data() + countAt, &n, 4);
        return d;
    };
    const SaveGameState fresh = SaveGameState{};
    int bad = 0, sequences = 0, compared = 0, overruns = 0, failedBoth = 0, selfOverruns = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 20) std::printf("  DIFF %s\n", what.c_str());
    };
    // One load of the sequence: compared as LoadStand::Load does, then the block models. 1: loaded alike, 0: failed
    // alike, -1: ours refused at the overrun (the image checked), -2: a difference.
    auto step = [&](const std::string& what, const std::vector<uint8_t>& data) -> int {
        const SaveGameState before = ours;
        const LoadStand::Run run = stand.Load(data, before, 0);
        if (run.result == LoadStand::Result::NotReproduced) {
            if (run.what.find("pushed past m_eventRecords") == std::string::npos) {
                fail(what + ": ours refused: " + run.what);
                return -2;
            }
            // The poisoning load itself pushing its third record: the image's reserve makes the block in its own heap
            // there, so the image is not run (its heap would break; GF-IO-23's fault).
            if (!before.recordStorage.Poisoned()) {
                ++selfOverruns;
                return -1;
            }
            // The image over the swapped buffer: it must push past the room (ours stopped at index room).
            int32_t pushed = 0;
            const int image = stand.ImageOverrunLoad(data, pushed);
            ++overruns;
            if (pushed <= before.recordStorage.room) {
                fail(what + ": ours refused at push " + std::to_string(before.recordStorage.room) +
                     ", the image pushed " + std::to_string(pushed) + " (result " + std::to_string(image) + ")");
                return -2;
            }
            return -1;
        }
        if (run.result == LoadStand::Result::Different) {
            fail(what + ": " + run.what);
            return -2;
        }
        const std::string d = CompareRecordStorage(stand.Records(), ours.recordStorage, ours.records.size());
        if (!d.empty()) {
            fail(what + ": m_eventRecords: " + d);
            return -2;
        }
        ++compared;
        if (run.result == LoadStand::Result::BothFailed) {
            ++failedBoth;
            return 0;
        }
        return 1;
    };
    static const int32_t kCounts[] = {-1, -2, -3, INT32_MIN, int32_t(0x80000005u), int32_t(0xa0000000u),
                                      int32_t(0xc0000001u), 0x40000000, 0x40000001, 3};
    const size_t every = test::Full() ? 1 : 3;
    size_t combo = 0;
    for (int32_t n : kCounts)
        for (int k1 = 0; k1 <= 3; ++k1)
            for (int k2 : {0, 1, 2, 3, 6}) {
                if (combo++ % every != 0) continue;
                ++sequences;
                // A clean game object on both sides first.
                stand.DropRecords();
                stand.Load(plain, fresh, 0);  // ours: that load's state (a fresh block, as the image's)
                const std::string name = "count " + std::to_string(n) + " with " + std::to_string(k1) + " records";
                if (step(name, withCount(n, k1)) < 0) continue;
                const int r2 = step(name + ", then " + std::to_string(k2) + " records", withRecords(k2));
                if (r2 < 0) continue;
                step(name + ", then " + std::to_string(k2) + ", then 3 records", withRecords(3));
            }
    // type_record_shroud with a negative change count and c changes, then the data's end: c = 0, 1 fail alike (the
    // record is not pushed; its block is its own); the second change goes past the record's block (ours refuses; the
    // image's heap would break: not run). With SoD_SP loaded (its direct write 0x49b970: the count read unsigned) all
    // three fail alike.
    for (int c = 0; c <= 2; ++c)
        for (int16_t k : {int16_t(-1), int16_t(-32768)}) {
            std::vector<uint8_t> d(none.begin(), none.end());
            const int32_t one = 1;
            std::memcpy(d.data() + countAt, &one, 4);
            d.push_back(uint8_t(kRecordShroud));
            d.push_back(2);  // the player
            d.push_back(uint8_t(k));
            d.push_back(uint8_t(uint16_t(k) >> 8));
            for (int i = 0; i < c * 8; ++i) d.push_back(uint8_t(i));
            stand.DropRecords();
            stand.Load(plain, fresh, 0);
            const std::string name = "a shroud record of " + std::to_string(k) + " changes with " + std::to_string(c);
            if (c < 2 || h3::mod::SodSpLoaded()) {
                if (step(name, d) != 0) fail(name + ": not failed alike");
            } else {
                SaveGameState o = ours;
                LoadContext lc;
                lc.objectTypes = nullptr;
                const int r = LoadGame(d.data(), d.size(), o, lc);
                if (r != kNotReproduced) fail(name + ": ours did not refuse (" + std::to_string(r) + ")");
            }
        }
    stand.DropRecords();
    stand.KeepOurs(nullptr);
    std::printf("  %d sequences, %d loads compared (%d failed alike), %d overruns checked on the image, %d refused in the "
                "poisoning load (not run)\n",
                sequences, compared, failedBoth, overruns, selfOverruns);
    CHECK_EQ(bad, 0);
    NEED_AT_LEAST("overruns", overruns, 1);
}

namespace {

// The chunk of a game with every kind of entry (docs/save-extension.md).
std::vector<uint8_t> SampleExtension() {
    const std::string version = "test";
    return WriteExtension({{kModVersionEntry, 1, {version.begin(), version.end()}},
                           WriteRules({{"hd.fixTavernRumours", false, 1, "", 3}, {"sodsp.colorHitPoints", true, 0, "H3Red", 0}}),
                           {"entity.test", 1, std::vector<uint8_t>(5000, 0xff)}});
}

std::vector<uint8_t> Joined(std::vector<uint8_t> a, const std::vector<uint8_t>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// H3_EXTENSION_SAVES=<folder>: saves h3_game wrote (h3_save_extension_smoke --keep), added to the tests below.
std::vector<std::filesystem::path> GameMadeSaves() {
    const char* folder = std::getenv("H3_EXTENSION_SAVES");
    return folder ? UserSaves(folder, true) : std::vector<std::filesystem::path>{};
}

}  // namespace

// A save with the mod version's chunk in the original: the image loads it as the same save without it, and reads
// nothing past the game's data. Ours finds the end of that data at the same place.
TEST(Diff_LoadGame_Extension) {
    const std::vector<std::filesystem::path> files = UserSaves(test::OriginalDir());
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    const std::vector<uint8_t> chunk = SampleExtension();
    const std::vector<uint8_t> cut(chunk.begin(), chunk.begin() + ptrdiff_t(chunk.size() / 2));
    int loaded = 0;
    const auto check = [&](const std::string& name, const std::vector<uint8_t>& plain, const std::vector<uint8_t>& after,
                           size_t variant) {
        std::vector<readsites::ReadAt> reads;
        const LoadStand::Run run = stand.Load(Joined(plain, after), SaveGameState{}, variant, SIZE_MAX, &reads);
        if (run.result != LoadStand::Result::Same) test::Fail(__FILE__, __LINE__, name + ": " + run.what);
        size_t end = 0;
        for (const readsites::ReadAt& r : reads) end = std::max(end, r.pos + size_t(std::max(r.n, 0)));
        if (end != plain.size())
            test::Fail(__FILE__, __LINE__, name + ": the image read to " + std::to_string(end) + " of " +
                                               std::to_string(plain.size()) + " bytes of the game's data");
        LoadReadContext c;
        SaveGameState s;
        CHECK_EQ(LoadSavedGameData(plain.data(), plain.size(), s, c, nullptr), 0);
        CHECK_EQ(c.consumed, plain.size());
        ++loaded;
    };
    const size_t count = std::min<size_t>(files.size(), 6);
    for (size_t i = 0; i < count; ++i) {
        SaveGameState s;
        std::vector<uint8_t> plain;
        if (!PlainSave(files[i], s, plain, true)) continue;
        SaveGameState whole;  // for HD's real tail
        const std::vector<uint8_t> bytes = FileBytes(files[i]);
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        CHECK_EQ(ReadSavedGame(gz.Data().data(), gz.Data().size(), SaveDialect::HdSodSp, whole, nullptr, nullptr), 0);
        const std::string name = files[i].filename().string();
        check(name + " + chunk", plain, chunk, i);
        check(name + " + HD's tail + chunk", plain, Joined(whole.hdTail, chunk), i);
        check(name + " + a cut chunk", plain, cut, i);
    }
    int made = 0;
    for (const std::filesystem::path& p : GameMadeSaves()) {
        const std::vector<uint8_t> bytes = FileBytes(p);
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        const std::vector<uint8_t>& data = gz.Data();
        LoadReadContext c;
        SaveGameState s;
        if (LoadSavedGameData(data.data(), data.size(), s, c, nullptr) != 0) {
            // a game SoD_SP had already saved in its own format stays in it: no original reads that, with or without ours
            SaveGameState extended;
            CHECK_EQ(ReadSavedGame(data.data(), data.size(), SaveDialect::HdSodSp, extended, nullptr, nullptr), 0);
            std::printf("  %s: SoD_SP's extended format, not the original's\n", p.filename().string().c_str());
            continue;
        }
        const std::vector<uint8_t> plain(data.begin(), data.begin() + ptrdiff_t(c.consumed));
        const std::vector<uint8_t> after(data.begin() + ptrdiff_t(c.consumed), data.end());
        std::printf("  %s: %zu bytes of the game, %zu after it\n", p.filename().string().c_str(), plain.size(), after.size());
        check(p.filename().string(), plain, after, size_t(made++));
    }
    std::printf("  %d saves loaded alike with something after the game's data (%d made by h3_game)\n", loaded, made);
    CHECK(loaded > 0);
}

#ifdef H3_HD_STAND
namespace {

// What HD's loaders of the two tails set (re/notes/hd-plus-handlers.md, hd-te-wzx-handlers.md).
struct HdRange {
    const char* module;
    uint32_t rva;
    size_t size;
};
constexpr HdRange kHdTailState[] = {
    {"HD_SOD.dll", 0x11893a, 1},     // the timer's type
    {"HD_SOD.dll", 0x118940, 12},    // its three times
    {"HD_SOD.dll", 0x11894c, 32},    // the players' clocks
    {"HW_SOD.dll", 0x48050, 16},     {"HW_SOD.dll", 0x48090, 3840}, {"HW_SOD.dll", 0x48f90, 36},
    {"HW_SOD.dll", 0x48fb4, 4},      {"HW_SOD.dll", 0x48fbc, 4},    {"HW_SOD.dll", 0x48fd5, 4},
};
uint8_t* HdAddress(const char* module, uint32_t rva) { return reinterpret_cast<uint8_t*>(GetModuleHandleA(module)) + rva; }
// The visited bitmask: its bytes and their number.
std::pair<uint8_t*, size_t> HdVisited() {
    uint32_t v[2];
    std::memcpy(v, HdAddress("HD_SOD.dll", 0x10bb0ec), sizeof v);
    return {reinterpret_cast<uint8_t*>(uintptr_t(v[0])), v[0] && int32_t(v[1]) > 0 ? size_t(v[1]) : 0};
}
std::vector<uint8_t> HdTailState() {
    std::vector<uint8_t> out;
    for (const HdRange& r : kHdTailState) {
        const uint8_t* p = HdAddress(r.module, r.rva);
        out.insert(out.end(), p, p + r.size);
    }
    const auto [mask, n] = HdVisited();
    out.push_back(uint8_t(n)), out.push_back(uint8_t(n >> 8)), out.push_back(uint8_t(n >> 16));
    out.insert(out.end(), mask, mask + n);
    return out;
}
// Before a load: what an earlier load left must not pass for this one's; and SoD_SP's reset at game::loadGame's entry
// (0x4beff0, FUN_1000e020), which a call of game::load does not reach: without it a classic save after an extended one
// is read with dword counts.
void PrepareHdLoad() {
    constexpr uint32_t kExtended = 0x6666e, kEventVersion = 0x66684;
    *HdAddress("SoD_SP.dll", kExtended) = 0;
    std::memset(HdAddress("SoD_SP.dll", kEventVersion), 0, sizeof(uint32_t));
    constexpr uint8_t kPattern = 0xa5;
    for (const HdRange& r : kHdTailState) std::memset(HdAddress(r.module, r.rva), kPattern, r.size);
    const auto [mask, n] = HdVisited();
    if (n) std::memset(mask, kPattern, n);
}

}  // namespace

// The same with the whole HD Mod (every hook of HD, HD+, wzx_HW and SoD_SP in force): a save with the chunk loads as
// the one without it, the game and what HD keeps from its own tails; with HD's tails before the chunk HD reads them.
TEST(HdStand_SaveExtension) {
    if (std::getenv("H3_HD_OPTIONS")) SKIP("the whole HD only");
    if (!GetModuleHandleA("HD_SOD.dll") || !GetModuleHandleA("HW_SOD.dll") || !GetModuleHandleA("SoD_SP.dll"))
        SKIP("HD_SOD.dll, HW_SOD.dll or SoD_SP.dll not loaded");
    const std::vector<std::filesystem::path> files = UserSaves(test::OriginalDir());
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    const std::vector<uint8_t> chunk = SampleExtension();
    struct Loaded {
        int result = 0;
        std::vector<uint8_t> game, hd;
        size_t end = 0;
    };
    const auto load = [&](const std::vector<uint8_t>& data) {
        Loaded l;
        std::vector<readsites::ReadAt> reads;
        PrepareHdLoad();
        l.result = stand.ImageLoad(data, &reads);
        for (const readsites::ReadAt& r : reads) l.end = std::max(l.end, r.pos + size_t(std::max(r.n, 0)));
        SaveGameState s = stand.ImageState();
        s.headerStack = {};  // stack garbage
        s.nameBuffer = {};
        s.extras.boatPositionBits = {};
        for (h3::game::HeroState& h : s.heroes) h.mixedPosition &= 0x3fff03ffu;
        Recording r;
        savetest::OurFile f(r);
        SaveGameData(s, f);
        l.game = std::move(r.data);
        l.hd = HdTailState();
        return l;
    };
    int compared = 0, tails = 0, wholeSaves = 0;
    // gameSize: the game's data at the start of both; HD must have read all of it (two failures are alike too).
    const auto compare = [&](const std::string& name, const std::vector<uint8_t>& without, const std::vector<uint8_t>& with,
                             size_t gameSize) {
        std::printf("  %s: the save alone\n", name.c_str());
        std::fflush(stdout);
        const Loaded a = load(without);
        std::printf("  %s: with the chunk\n", name.c_str());
        std::fflush(stdout);
        const Loaded b = load(with);
        // wzx_HW's hook at the success exit leaves its own EAX; loadGame (GOG 0x4beff0) does not look at the result
        CHECK_EQ(a.result, b.result);
        CHECK(a.result != -1);
        if (a.end < gameSize || b.end < gameSize)
            test::Fail(__FILE__, __LINE__, name + ": read to " + std::to_string(a.end) + " / " + std::to_string(b.end) + " of " +
                                               std::to_string(gameSize) + " bytes of the game's data");
        if (const std::string d = FirstDiff(a.game, b.game); !d.empty()) test::Fail(__FILE__, __LINE__, name + ", the game: " + d);
        if (const std::string d = FirstDiff(a.hd, b.hd); !d.empty()) test::Fail(__FILE__, __LINE__, name + ", HD's own data: " + d);
        std::printf("  %s: read to %zu of %zu, with the chunk to %zu of %zu\n", name.c_str(), a.end, without.size(), b.end,
                    with.size());
        ++compared;
        return a;
    };
    const size_t count = std::min<size_t>(files.size(), 6);
    for (size_t i = 0; i < count; ++i) {
        const std::vector<uint8_t> bytes = FileBytes(files[i]);
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        const std::vector<uint8_t>& whole = gz.Data();
        SaveGameState s;
        if (ReadSavedGame(whole.data(), whole.size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) continue;
        const std::vector<uint8_t> game(whole.begin(), whole.end() - ptrdiff_t(s.hdTail.size()));
        const std::string name = files[i].filename().string();
        const Loaded own = compare(name + " with HD's tails", whole, Joined(whole, chunk), game.size());
        const Loaded bare = compare(name + " without them", game, Joined(game, chunk), game.size());
        SaveGameState classic;
        std::vector<uint8_t> plain;
        if (PlainSave(files[i], classic, plain, true)) {
            // the original's format, as h3_game writes it (App::LoadGame): byte counts need the original's header version,
            // SoD_SP takes 0x1f for its dword counts
            constexpr int32_t kSodHeaderVersion = 0x1c;
            classic.mapInfo.SetI32(0, kSodHeaderVersion);
            classic.sodSpCounts = false;
            Recording r;
            savetest::OurFile f(r);
            CHECK_EQ(SaveGameData(classic, f), 0);
            plain = std::move(r.data);
            compare(name + " in the original's format", plain, Joined(plain, chunk), plain.size());
            compare(name + " in the original's format with HD's tails", Joined(plain, s.hdTail),
                    Joined(Joined(plain, s.hdTail), chunk), plain.size());
        }
        tails += own.hd != bare.hd;
        ++wholeSaves;
        CHECK_EQ(own.end, whole.size());  // HD took its tails to the last byte
    }
    int made = 0;
    for (const std::filesystem::path& p : GameMadeSaves()) {
        const std::vector<uint8_t> bytes = FileBytes(p);
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        const std::vector<uint8_t>& data = gz.Data();
        const SaveTail tail = ReadSaveTail(data.data(), data.size());  // "foreign": the game's data and HD's tails
        SaveGameState s;
        LoadReadContext c;
        size_t gameSize = 0;
        if (LoadSavedGameData(data.data(), data.size(), s, c, nullptr) == 0) {
            gameSize = c.consumed;
        } else {
            SaveGameState extended;
            CHECK_EQ(ReadSavedGame(tail.foreign.data(), tail.foreign.size(), SaveDialect::HdSodSp, extended, nullptr, nullptr), 0);
            gameSize = tail.foreign.size() - extended.hdTail.size();
        }
        compare(p.filename().string(), tail.foreign, data, gameSize);
        ++made;
    }
    std::printf("  %d pairs alike (%d made by h3_game); HD took something from its own tails in %d of %d saves\n", compared, made, tails, wholeSaves);
    CHECK(compared > 0);
    CHECK(tails > 0);
    CHECK_EQ(tails, wholeSaves);
}

// HD+'s marks of the visited universities in a whole save, the whole HD Mod in force: ours loaded by it (game::load
// 0x4bca60 with wzx_HW's chunk first, 0x4bd880) and its own (game::save 0x4be0b0, the chunk 0x4beb40) read by us.
TEST(HdStand_MarksInSave) {
    if (std::getenv("H3_HD_OPTIONS")) SKIP("the whole HD only");
    if (!hdmarks::Hd() || !GetModuleHandleA("HW_SOD.dll") || !GetModuleHandleA("SoD_SP.dll"))
        SKIP("HD_SOD.dll, HW_SOD.dll or SoD_SP.dll not loaded");
    const std::vector<std::filesystem::path> files = UserSaves(test::OriginalDir());
    if (files.empty()) SKIP("no saved games");
    LoadStand stand;
    CHECK(stand.Ready());
    std::mt19937 r(0x4bca60);
    int loaded = 0;
    for (size_t i = 0; i < files.size() && loaded < 5; ++i) {
        const std::vector<uint8_t> bytes = FileBytes(files[i]);
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        const std::vector<uint8_t>& whole = gz.Data();
        SaveGameState s;
        if (ReadSavedGame(whole.data(), whole.size(), SaveDialect::HdSodSp, s, nullptr, nullptr) != 0) continue;
        const std::string name = files[i].filename().string();
        const std::vector<uint8_t> game(whole.begin(), whole.end() - ptrdiff_t(s.hdTail.size()));
        std::vector<uint8_t> marks(1 + r() % 12);
        for (uint8_t& b : marks) b = uint8_t(1 + r() % 255);
        // A new tail, and the save's own with other marks.
        for (const std::vector<uint8_t>& tail : {std::vector<uint8_t>(), s.hdTail}) {
            PrepareHdLoad();
            std::vector<readsites::ReadAt> reads;
            CHECK(stand.ImageLoad(Joined(game, h3::save::WriteHdMarks(tail, marks, 0)), &reads) != -1);
            std::vector<uint8_t> theirs = hdmarks::Marks();
            CHECK(theirs.size() >= marks.size());
            theirs.resize(marks.size());
            if (theirs != marks) test::Fail(__FILE__, __LINE__, name + ": HD has other marks than our save");
        }
        const std::vector<uint8_t> inForce = hdmarks::Marks();
        Recording image;
        savetest::ImageSave(stand.Game(), image);
        SaveGameState back;
        CHECK_EQ(ReadSavedGame(image.data.data(), image.data.size(), SaveDialect::HdSodSp, back, nullptr, nullptr), 0);
        CHECK(back.hdTail.size() > 4);
        // (the chunk of wzx_HW comes first)
        CHECK(back.hdTail.size() > 4 && std::memcmp(back.hdTail.data(), "HD3", 4) != 0);
        if (h3::save::ReadHdMarks(back.hdTail) != inForce)
            test::Fail(__FILE__, __LINE__, name + ": we read other marks than HD saved");
        ++loaded;
    }
    std::printf("  %d saves each way\n", loaded);
    CHECK(loaded > 0);
}
#endif
