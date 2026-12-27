#pragma once
// Whole-structure comparison of the game state (re/notes/whole_compare.md): our model laid out as the image's game
// object and compared with the image's memory byte for byte, every byte of the game object and of what it points to,
// instead of fields a test chose.
//
// Our side goes through the mapping the save tests prove: play::ToSaveState, then savetest::ImageGame (the image's
// layout in our memory), then the fields a saved game does not hold (PutUnsaved in the .cpp: the hero and town
// setups, the disabled shrines and spells, the NewfullMap lists the save does not write, the shipyards, ...). Both
// game objects are then flattened by one layout table into pointer-free regions: a vector slot becomes its element
// count and its elements a region of their own, a string its length and its characters, a pointer to an object its
// "present" flag and the object a region. Every byte is compared unless the layout names it as an exception, with the
// reason (pointers' own values, the object library, the original's uninitialized bytes, ...). The globals the game uses
// (the current player, the map size, the week and month, the seed, ...) are a region too.
//
// Two ways to compare:
//  - CompareGame: the states must be equal (the newMap stand, the E2E tests, everything after newMap);
//  - Snapshot + CompareChanges: for stands that do not keep the image's game object equal to ours as a whole (the
//    lobby): a byte that changed on either side must end with the same value on both.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "h3/map/newmap.h"
#include "h3/save/save_game.h"

namespace h3::play {
struct GameState;
}

namespace wholecmp {

struct Layout;

// One flattened piece: a record or the elements of a vector (or a string's characters), with the bits not compared.
struct Region {
    std::string key;
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> ignore;   // per byte: the bits not compared (0: all compared)
    std::vector<uint16_t> reason;  // per byte with ignored bits: the index of its reason (Reasons()); empty: none
    const Layout* layout = nullptr;
    uint32_t elemSize = 0;  // records of `layout` (0: a string or raw bytes)
};

struct Flat {
    std::vector<Region> regions;
    std::unordered_map<std::string, size_t> index;
    size_t Bytes() const;
    size_t Ignored() const;  // bytes with every bit ignored
};

// The reasons of the exceptions, by index (Region::reason).
const std::vector<std::string>& Reasons();

struct Options {
    // The fields of the saved game the shared model does not own (play::GameState::rest: the setup options but the
    // modelled ones, the campaign record, playerData's bytes outside the model, the save name, ...) come from the
    // image (equal by construction) when no GameState is given. With a GameState its `rest` is compared.
    // The image's CObject array of newMap's time: the random dwellings' and hero placeholders' pointers into it (a
    // later append may have moved the array; null: the current array).
    const uint8_t* imageObjects = nullptr;
    // The globals region (the session's globals the game uses; see the .cpp).
    bool globals = true;
    // Region keys (prefixes) left out, each with its reason, for a stand that cannot set them up (named by the test).
    std::vector<std::pair<std::string, std::string>> skip;
    // With FlattenOurs(game, g, ...): playerData's records (the bytes the shared model does not hold) from the test
    // instead of the image (a stand whose engine code writes them, as the lobby's playerData::init).
    std::array<const std::array<uint8_t, 0x168>*, 8> playerRecords{};
    // The setup options (game+0x1f6a0, 0x1cc bytes) from the test: the lobby keeps them in LobbyGame::setup until the
    // game begins.
    const uint8_t* setupOptions = nullptr;
    size_t maxDiffs = 6;  // differences listed in the result
};

// The image's game object g (and the globals) flattened.
Flat FlattenImage(const uint8_t* g, const Options& o = {});
// Our state flattened: st (its rest compared), or the shared model with the unowned fields taken from the image's game
// object g (rest = savetest::ReadImageGame(g)). Empty with ok == false when ToSaveState refuses (the error in *why).
Flat FlattenOurs(const h3::play::GameState& st, const Options& o = {}, std::string* why = nullptr);
Flat FlattenOurs(const h3::map::NewMapGame& game, const uint8_t* g, int32_t currentPlayer, uint8_t g69955c,
                 const Options& o = {}, std::string* why = nullptr);

// "" when equal; otherwise the differences ("game.players[3]+0x8 heroes: image ff ours 00; ..."), at most maxDiffs.
std::string Compare(const Flat& image, const Flat& ours, const Options& o = {});
// Every byte that changed on either side (before -> after) must end equal on both. Regions that appear or vanish
// count as changed.
std::string CompareChanges(const Flat& imageBefore, const Flat& imageAfter, const Flat& oursBefore,
                           const Flat& oursAfter, const Options& o = {});

// The usual calls.
std::string CompareGame(const uint8_t* g, const h3::play::GameState& st, const Options& o = {});
std::string CompareGame(const uint8_t* g, const h3::map::NewMapGame& game, int32_t currentPlayer, uint8_t g69955c,
                        const Options& o = {});

// Counters for the tests' printouts.
struct Stats {
    size_t compares = 0, bytes = 0, ignored = 0;
};
Stats& Counters();
// H3_WHOLE_DUMP set: every place that differed, with its count and an example (the triage's list).
void PrintHistogram();
// The time spent per phase of the comparisons.
void PrintTimes();

// The image's game globals the comparison reads (the "globals" region, and the tile vision pointer): their addresses
// and sizes, for the harness that puts them back after every test (main.cpp).
std::vector<std::pair<uint8_t*, size_t>> ImageGlobalSpans();

}  // namespace wholecmp
