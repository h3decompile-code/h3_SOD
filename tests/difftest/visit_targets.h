#pragma once
// Targeted object-visit generators (q7-adv-gen, re/tasks/adventure.md ADV-G*): the visit stand of
// diff_object_visit.cpp (Diff_ObjectVisits_Crafted's loop: newMap on the sampled maps, rounds of a player, the image's
// dispatchEvent next to ours, dialogs / samples / visit flags / host effects / the whole game state compared) runs with
// a Target set: every visit goes to one of the target's object types (an entrance cell of another simple object is
// retyped for the visit when the map has none, put back after unless the visit erased it), and the target's Craft sets
// the case (the cell's data, the visitor, the player, the date) right before the visit. The stand then writes the
// hero, the cell, the date and the visit flags to the image, so a Craft changes our side only (plus what it writes
// itself to image memory the stand does not sync: records, player resources). The targets are in
// diff_visit_targeted.cpp.
#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/adv/object_visit.h"
#include "h3/map/newmap.h"

namespace vt {

struct Case {
    h3::map::NewMapGame& game;
    uint8_t* g;                 // the image's game
    h3::map::MapCell& cell;     // the visited cell (ours; the stand writes setup, flags, type, subtype to the image)
    uint8_t* imageCell;         // the image's cell (0x26 bytes)
    size_t ci;
    int32_t heroId;
    h3::game::HeroState& hero;  // the visitor (written to the image after Craft)
    bool human;
    int32_t player, local;      // the visitor's player (g_currentPlayer), the local player (-1: none)
    std::mt19937& r;            // the target's own stream (the stand's stream stays as it is)
    const h3::game::HeroTables& tables;  // the game's tables (spells, artifacts, creatures)
    std::function<void()> undo;  // run after the visit (the stand's other undos after it)
    bool skip = false;          // the case is not wanted: the visit is skipped
    // ADV-G15: checkEndGame returns at once on both sides (g_thisNetGotAdventureControl 0) and the AI's valuations
    // take the header's victory condition (call after setting it); put back after the visit.
    std::function<void()> quietEndGame;
    // RNG-G5: the complete draw on / off for the visit on both sides (the pickups' fizzle draws); put back after.
    std::function<void(bool)> completeDraw;
};

struct Target {
    const char* name = "";
    std::vector<int32_t> types;                       // the object types visited
    std::vector<int32_t> retypeTo;                    // the types a host cell may become (empty: all of types)
    bool retype = true;                               // false: only the map's own objects of the types
    std::function<int16_t(int32_t type, std::mt19937&)> subtype;  // a retyped cell's subtype (default 0)
    std::function<void(Case&)> craft;
    std::map<std::string, int> arms;                  // what the cases reached (Tally), printed and checked
    std::vector<std::string> required;                // arms every run must reach at least once
    // More rounds per map / visits per round than the stand's (5 / 16 sampled, 6 / 24 full): a target whose own
    // cases are few by its nature (the agreed floor for the sampled run: re-seeding per test must not cost
    // cases; never tune the seed instead).
    int moreRounds = 0, moreVisits = 0;
    bool net = false;        // Diff_ObjectVisits_Net's mode (g_remoteOn, the network records; ADV-G11, G17)
    bool acceptAll = false;  // every dialog accepted and a human's battle won (the stand's g_acceptAll, g_forceWin)
    // ADV-G12 (direct calls): when set, ours / image replace the dispatch on each side (DispatchEvent and the image's
    // dispatchEvent) and check, run after both, names a difference of what the calls returned ("": equal).
    std::function<int(h3::adv::VisitWorld&, int32_t hero, h3::map::MapCell*, uint32_t point, bool human)> ours;
    std::function<bool(void* adv, void* hero, void* cell, uint32_t point, bool human)> image;  // false: it faulted
    std::function<std::string()> check;
    int cases = 0, retyped = 0;
    uint32_t seed = 0;
    void Tally(const std::string& arm) { ++arms[arm]; }
};

inline Target* g_target = nullptr;
// Set by a Craft whose case writes past a player's lists (ADV-F10): the stand compares the eight whole records after
// the visit (not only the model's fields), then clears it.
inline bool g_compareRecords = false;
inline void Tally(const std::string& arm) { g_target->Tally(arm); }

}  // namespace vt
