#pragma once
// SoD_SP's search on the adventure map (Ctrl + F in a single-player game, unless the map maker's feature 0 forbids it;
// SoD_SP.dll 1.19.3): the window (h3/ui/screens/sodsp_find_window.h) picks a kind of object, 0x10011ea0 finds them, the
// first is shown (0x10011d80) and the arrows go through the others until Esc (the key handler 0x10006250).
#include "h3/adv/adv_manager.h"
#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/mod/sodsp_state.h"

namespace h3::adv {

struct SodSpFindWorld {
    const map::NewMapGame* game = nullptr;
    int32_t mapSize = 0;       // g_mapWidth: the loops' bound both ways
    int32_t localPlayer = 0;   // g_netLocalGamePos: whose charted territory
    const std::vector<game::CreatureInfo>* creatures = nullptr;
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;
};
// 0x10011ea0: every object of find.type and find.subtype into find.found; the number found. nullopt: a record outside
// the game's lists (the original reads past them).
std::optional<int32_t> SodSpFindObjects(const SodSpFindWorld& w, mod::SodSpFind& find);

// Ctrl + F: the window, the search and its messages.
void SodSpFindOnMap(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host);
// A key without Shift, Ctrl or Alt while browsing. True: the key is done with.
bool SodSpBrowseKey(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int key);
// 0x10011d80: the map at the object `find.at`, its cell charted.
void SodSpShowFound(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host);

}  // namespace h3::adv
