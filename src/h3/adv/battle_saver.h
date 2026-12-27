// HD Mod's save before each battle (HD.Misc.BattleSaver, the launcher's "Save before each battle"; HD_SOD.dll): the game
// is written to games\BATTLE as it was before the step that leads into the battle.
//
//  - 0x01088c60 (LoHook 0x407dd6, doAdvCommand before the walk's hidePointer): a new walk; a flying hero's whole way is
//    looked at and saved before the walk (over the way there may be no place to land);
//  - 0x010881e0 (HiHook 0x47ff00 moveHero): the hero's movement is remembered; the next cell under a monster's guard, an
//    event with an army or another's garrison with an army: saved, once in a walk;
//  - 0x01088980 (HiHook 0x4aa710 doEvent): the hero entered an object other than a garrison: a battle in it is a new one;
//  - 0x01088af0 (LoHook 0x41d3f7, dimensionDoor before teleportTo): a guarded target: saved to the disk at once;
//  - 0x010887e0 (HiHook 0x4ad160 doCombat): the battle begins: what was saved goes to the disk; nothing saved yet: saved
//    now (to the disk), with the movement the hero had before the step.
//
// The first three save into memory (HD's TGzFile hooks 0x4d6eb0, 0x4d6fc0), so that a walk without a battle writes no file.
// The second name, "BATTLE_non_continuable", belongs to HD+'s network game (postponed).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "h3/map/newmap.h"

namespace h3::adv {

struct BattleSaverWorld {
    map::NewMapGame* game = nullptr;
    int32_t currentPlayer = -1, localPlayer = -1;
    int32_t mapWidth = 0, mapHeight = 0;
    // game::saveGame("BATTLE", 1, 1, 1, 0) to the disk and into memory, and the memory's copy written to the disk.
    std::function<void()> saveToDisk;
    std::function<void()> saveToMemory;
    std::function<void()> writeToDisk;
};

class BattleSaver {
public:
    // The walk's way as searchArray keeps it: [0] the destination; packed points. flying: the destination's record.
    void WalkStarts(const BattleSaverWorld& w, const std::vector<uint32_t>& way, bool flying);
    void Step(const BattleSaverWorld& w, int32_t direction);
    void Event(const BattleSaverWorld& w);
    void DimensionDoor(const BattleSaverWorld& w, uint32_t target);
    void Combat(const BattleSaverWorld& w);

    bool saved = false;   // 0x011189b8: this walk's or event's save is made
    bool inMemory = false;  // 0x011189bc: it waits in memory for the battle
    std::map<int32_t, int32_t> movement;  // 0x020bb134: by hero, the movement before the step

private:
    void Save(const BattleSaverWorld& w);
};

}  // namespace h3::adv
