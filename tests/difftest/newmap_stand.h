#pragma once
// game::newMap on both sides from the same state, for the tests of what runs after it (the new week, the new month):
// the stand and the per-map run of Diff_NewMap_UserMaps (diff_newmap.cpp) as reusable pieces. After MapRun::Run()
// returns kRan and Compare() is empty, the image's game object (pH3Main) and our NewMapGame hold the same game and the
// RNGs are equal; a step can then be run on both sides and compared with Compare() again.
//
// Each map starts from the same state on both sides: no template DEFs, the game lists emptied, fresh hero records,
// a fresh scenario, then game::setupOrigData on both sides, then what the lobby sets (town types, lobby heroes, human
// flags and names, difficulty, handicaps, bonuses, the chosen heroes, the header's "generate hero" bytes as the lobby
// read them, the map kind before newMap). Our side runs first; a map it does not reproduce is not run on the image.
// The image's processOnMapTowns is called through a thunk that fills the stack under it with a pattern first (the
// town prototype is a stack local: the fields town::town does not set come from there); ours gets the same pattern.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/game_memory.h"
#include "h3/map/game_setup.h"
#include "h3/map/newmap.h"
#include "h3/map/player_record.h"
#include "h3/res/exe_image.h"

namespace h3::play {
struct GameState;
}

namespace nmtest {

extern int g_movedBoatPointers;  // boat records' pointers into freed memory put right (newmap_stand.cpp)

namespace nm {
constexpr ref::Addr kNewMap = {0x4bfb30, 0x4bfc30};          // thiscall game::newMap(file, heroes, campaign, mapKind)
constexpr ref::Addr kTownProcess = {0x4ca730, 0x4ca830};     // thiscall game::processOnMapTowns()
constexpr ref::Addr kSetupOrigData = {0x4bee60, 0x4bef60};   // thiscall game::setupOrigData()
constexpr ref::Addr kCategoryStats = {0x5df270, 0x5df650};   // fastcall getCategoryStats(cat, i32* values, i8* order)
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};     // i32[8]
constexpr ref::Addr kLobbyBonus = {0x69fc54, 0x69ec70};      // i32[8]
constexpr ref::Addr kActivePlayer = {0x69ccfc, 0x69bd20};    // playerData*
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};   // i32
constexpr ref::Addr kReplaying = {0x696a54, 0x695a74};       // u8
constexpr ref::Addr kNetwork1 = {0x6977d8, 0x6967f8};        // sendMapChange sends when both are set
constexpr ref::Addr kNetwork2 = {0x69959c, 0x6985c4};
constexpr ref::Addr kCampaignFlag = {0x69779c, 0x6967bc};
constexpr ref::Addr kNewMapFlag = {0x698450, 0x697470};
constexpr ref::Addr kLastSeed = {0x67fbe4, 0x67ebec};        // sRand's seed
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};    // aiExamineMap: double[4]
constexpr ref::Addr kNamePools = {0x6971f0, 0x696210};       // H3IndexVector[9]
// Game object fields.
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kDate = 0x1f63e, kTowns = 0x21610, kDwellings = 0x4e398;
}  // namespace nm

bool Eng();
void Put32(uint8_t* p, uint32_t v);
uint8_t* PlayerAt(uint8_t* g, int p);
uint8_t* HeroAt(uint8_t* g, int i);

template <class T>
struct Saved {
    T* p;
    T v;
    explicit Saved(ref::Addr a) : p(h3mtest::At<T>(a)), v(*p) {}
    ~Saved() { *p = v; }
    Saved(const Saved&) = delete;
    Saved& operator=(const Saved&) = delete;
};

// A CALL rel32 inside an image function redirected to a thunk while the object lives: the first CALL to `target`
// within [from, to) of `func`.
class CallPatch {
public:
    CallPatch(ref::Addr func, ref::Addr target, uint32_t from, uint32_t to, const void* thunk);
    ~CallPatch();
    CallPatch(const CallPatch&) = delete;
    CallPatch& operator=(const CallPatch&) = delete;
    bool Ok() const { return off_ != 0; }

private:
    uint32_t func_ = 0, off_ = 0;
    uint8_t saved_[5] = {};
};

// The image and our tables, texts and the stand's game object (see the file comment).
struct Stand {
    h3mtest::MapStand st;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::HeroConstants heroConsts;
    h3::game::HeroLevelConstants levelConsts;
    std::vector<uint8_t> creatureWindow;  // tables.creatureWindow (game::LoadCreatureWindow)
    std::vector<uint8_t> creatureWindowBelow;  // tables.creatureWindowBelow (oor-close-hero: buySiegeEngine's row -1)
    h3::game::TownConstants townConsts;
    std::vector<const char*> townNames;
    std::unique_ptr<h3mtest::LoadMapStand> ls;
    std::vector<uint8_t> adv;
    uint32_t savedAdv = 0;
    h3::map::QuestTexts questTexts;
    std::vector<std::string> canned, general;
    std::array<std::string, 10> terrains;
    bool banks = false;
    bool ok = false;
    h3::game::HeroTables tables;

    Stand();
    ~Stand();
    Stand(const Stand&) = delete;
    Stand& operator=(const Stand&) = delete;
    // Our artifact and creature tables equal the image's for what the steps read ("" or the first difference).
    std::string CheckTables() const;
};

// The globals the runs change, saved and restored, and the processOnMapTowns patch.
class Session {
public:
    explicit Session(Stand& s);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    bool Ok() const { return townsPatch_.Ok(); }
    Saved<int32_t> flag, current;
    Saved<uint32_t> active, net1, net2, seedGlobal;
    Saved<uint8_t> replaying, campaignFlag;

private:
    Stand& s_;
    CallPatch townsPatch_;
    std::array<int32_t, 8> savedBonus_{};
    double savedStats_[4] = {};
};

// The templates' DEFs are compared by name only, not by their reference counts (the HD stand: HD's code holds
// references of its own in the image's resource cache).
extern bool g_ignoreDefRefs;

// One user map through newMap on both sides.
class MapRun {
public:
    enum Status { kNotLoaded, kNotReproduced, kFaulted, kRan };
    // The state of both sides before newMap (steps 1 and 2 of the file comment). mi varies the lobby.
    MapRun(Stand& s, Session& session, h3::map::NewMapGame& game, size_t mi, std::string name,
           const std::vector<uint8_t>& bytes);
    // Releases both sides' template DEFs and gives both libraries their state before the map back.
    ~MapRun();
    MapRun(const MapRun&) = delete;
    MapRun& operator=(const MapRun&) = delete;

    // Ours, then the image's newMap (only when ours reproduced the map). kNotReproduced: ctx.failedStep names the step.
    Status Run();
    // After Run() gave kNotReproduced at a step where the original faults (a hacked map's crash case): the image's
    // newMap under throwcatch::CallGuarded. The fault's exception code, 0 when it ran through.
    uint32_t RunImageFaulting();
    // Every category of the game state ("" when equal; the first difference of each category otherwise) and the RNG
    // (one rand() on both sides). messages: also the message boxes and resource errors of newMap. When the categories
    // are equal, the whole game object and the globals (wholecmp::CompareGame; H3_WHOLE=0 turns it off). The first
    // call after Run() gives our model the stack and heap garbage newMap leaves in the image's game
    // (e2etest::AdoptGarbage): the original reads it as it is.
    std::string Compare(bool messages);

    Stand& s;
    h3::map::NewMapGame& game;
    size_t mi;
    std::string name;
    h3::map::NewMapContext ctx;
    std::mt19937 r;
    bool withChosen = false, tutorialMap = false;
    // newMap's ScenarioStruct* on the image's side (a campaign scenario; null: none). The caller sets ctx's campaign
    // callbacks and both sides' campaign state.
    void* imageScenario = nullptr;
    // The shared state of a test that keeps one (the E2E tests): the whole-structure comparison (wholecmp) then
    // compares its `rest` too; without it the fields the shared model does not own (and the current player, which a
    // GameState holds) come from the image.
    const h3::play::GameState* state = nullptr;
    // ADV-F10a: ours' records during newMap (the image's bytes before its newMap with our model's fields over them, the
    // record source and sink of Run()) and how many record writes went past a list (a 49th town, a ninth hero of one
    // colour). After such writes Compare also compares the eight records' bytes +0x00..+0x8b.
    std::array<h3::map::PlayerRecordBytes, h3::map::kPlayerCount> records{};
    int recordWrites = 0;
    // The lobby's chosen heroes for both sides' newMap (before Run; AI-19 gives a player a hero of a class).
    void SetChosen(const std::array<int32_t, h3::map::kPlayerCount>& chosen) {
        chosen_ = chosen;
        withChosen = true;
    }
    const std::array<int32_t, h3::map::kPlayerCount>& Chosen() const { return chosen_; }

private:
    const std::vector<uint8_t>& bytes_;
    h3::map::MapHeader lobbyHeader_;
    bool loaded_ = false, imageRan_ = false, adopted_ = false;
    const uint8_t* cobjBase_ = nullptr;  // the image's CObject array after newMap (the first Compare)
    std::array<int32_t, h3::map::kPlayerCount> chosen_{};
    int32_t mapKindArg_ = -1;
    std::unique_ptr<h3::map::MemoryMapFile> theirsFile_, oursFile_;
    std::vector<std::string> ourMessages_, boxMessages_, ourResErrors_;
    h3::map::ObjectLibrary savedLibrary_;
    struct KeepLibrary;
    std::unique_ptr<KeepLibrary> keepLibrary_;
    // The library GameMemory reads (an unowned hero's playerData lands on it): the stand's, the image's twin.
    std::unique_ptr<h3::map::ScopedGameObjectLibrary> libraryScope_;
};

// --- writing our state into the image, and the comparisons (used by Compare and by the step tests) ---

// A hero record into the image (the biography through the image's string assign).
void WriteHero(uint8_t* e, const h3::game::HeroState& h);
// A town record into the image's town i (the name is left alone).
void WriteTown(uint8_t* g, size_t i, const h3::game::TownState& t);
// The players' fields into the image: the modelled ones, the town lists and an empty shipyard list.
void WritePlayers(uint8_t* g, const h3::map::NewMapGame& game);
std::string ComparePlayers(uint8_t* g, const h3::map::NewMapGame& game);
std::string CompareHeroes(uint8_t* g, const std::vector<h3::game::HeroState>& heroes);
std::string CompareTowns(const uint8_t* g, const std::vector<h3::game::TownState>& ours);
std::string CompareScalars(uint8_t* g, const h3::map::NewMapGame& game);

}  // namespace nmtest
