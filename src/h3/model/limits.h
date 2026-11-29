#pragma once
// The engine's counts as data (docs/architecture-plan.md 3.4, re/notes/compat-catalogue.md 3.2): the rules read them
// from the game's Limits instead of the literals 8 / 156 / 48 / 144 / 7 / 20. The classic values are the original's;
// a game whose limits all fit them uses the classic storage (the layout-true records) and the original formats, a game
// with larger limits (a structural mod, e.g. 12 players) the extended storage (h3/model/extended.h).
// Model pilot (re/notes/model-facade-pilot.md): only the economy reads them so far.
#include <cstdint>

namespace h3::model {

struct Limits {
    int32_t players = 8;            // m_players, the byte player masks
    int32_t heroes = 156;           // hero records (a save's byte id reaches 255: compat)
    int32_t townsPerPlayer = 48;    // playerData's town list
    int32_t heroesPerPlayer = 8;    // playerData's hero list (+0x08)
    int32_t maxMapSize = 144;
    int32_t armySlots = 7;
    int32_t stacksPerSide = 21;     // combatManager's records per side (much logic loops over 20)
    int32_t creatureTypes = 150, spells = 70, combatSpells = 81, artifacts = 144, secondarySkills = 28;
    int32_t heroClasses = 18, townTypes = 9, buildings = 44, objectTypes = 232, resources = 7;
    int32_t artifactSlots = 19, backpack = 64, keymasterColours = 8;

    // The original's numbers.
    static const Limits& Classic();
    // Every count at most the classic one: the game fits the classic storage and formats.
    bool FitsClassic() const;
};

}  // namespace h3::model
