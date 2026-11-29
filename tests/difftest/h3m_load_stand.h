#pragma once
// game::loadMap on both sides from the same state (Diff_H3m_LoadMap), for the tests of what follows it in game::newMap:
// after a successful Load the image's game object and our LoadedMap hold the same map, the RNG states are equal, and
// a step can be run on both sides and compared.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/read_sites.h"
#include "h3/core/random.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_load.h"

namespace h3mtest {

struct LoadMapStand {
    // The image's trait tables, seer names (its list emptied first), object settings and names, the MessageBoxA hook,
    // the resource-error patch, a zeroed pathfinder, a game object made by game::game (pH3Main) and the objects.txt
    // library on both sides. Ready() tells whether all of it worked.
    explicit LoadMapStand(MapStand& st);
    // Releases both sides' template DEFs, removes the patches, points pH3Main back at the stand's object.
    ~LoadMapStand();
    LoadMapStand(const LoadMapStand&) = delete;
    LoadMapStand& operator=(const LoadMapStand&) = delete;

    bool Ready() const { return ready; }

    enum class Result {
        Same,           // both read the map (loadMap true on both) and every compared field is equal
        Failed,         // both returned false (the state is not compared)
        NotReproduced,  // ours did not reproduce the map; the image was not run (both DEF lists were released)
        Different,      // *diff says where (both DEF lists were released)
    };
    // One map on both sides from the same fresh state: a fresh scenario, the lobby (town types and lobby heroes varied
    // by `variant`, hero classes from the hero table), mapKind = variant % 3, no campaign, every list empty, the grail
    // cleared; the RNG of both sides seeded with `seed`. Compares the header, scenario, hero state, cells, templates,
    // DEFs, objects, library indices, the no-mask list, every list, the events, messages, resource errors, the file
    // position and the RNG.
    Result Load(const std::vector<uint8_t>& bytes, size_t variant, uint32_t seed, std::string* diff);

    MapStand& st;
    bool ready = false;
    // Load: every hero setup reset first (HeroExtra::reset, as setupOrigData leaves them before loadMap) instead of
    // zeroed.
    bool resetHeroSetups = false;
    // Load: the image's reads are logged here when set (read_sites.h).
    std::vector<readsites::ReadAt>* readLog = nullptr;
    std::unique_ptr<TraitTables> traits;  // made after the image's own loaders ran (it reads their tables)
    h3::game::GameTexts texts;
    std::vector<h3::game::CreatureInfo> creatures;
    std::vector<h3::game::ArtifactInfo> arts;
    std::vector<h3::game::ObjectTypeTraits> types;
    std::vector<std::string> objNames;
    uint8_t* g = nullptr;   // the image's game object
    uint8_t* fm = nullptr;  // its NewfullMap
    Lists lists{nullptr, nullptr};
    h3::map::ObjectImageRegistry registry;
    h3::map::ObjectLibrary library;

    // Ours after Load: the map, the lobby state the readers used, the RNG (equal to the image's rand state).
    h3::map::LoadedMap ours;
    h3::map::GameStart start;
    h3::Random rng;
    int32_t mapKind = 2;

private:
    void ResetDefs();
    uint8_t savedResError[5] = {};
    uint32_t savedPathfinder = 0;
    std::vector<uint8_t> pathfinder;
    std::vector<std::string> ourMessages, ourResErrors;
};

}  // namespace h3mtest
