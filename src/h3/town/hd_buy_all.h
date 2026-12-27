#pragma once
// HD Mod's recruiting from the town screen's creature panel (HD.UI.Ext.TownMgr bit 1; HD_SOD.dll at 0x01000000,
// re/notes/hd_mod.md "Block C2"): one level's creatures at once, and the order of the window that recruits every
// level's (h3/ui/screens/hd_buy_all_window.h).
//   RecruitMax 0x0100c9c0, AddToArmy 0x010c8950; BuyAllOrder: the constructor 0x0100d090 and 0x0100d360, Max
//   0x0100d1e0, SetAmount 0x0100d8b0, Choose 0x0100da20, All (the window's button 3, in 0x0100dce0), Pay (the end of
//   0x0100e1c0), Resources (the totals' row, in 0x0100e1c0).
// The numbers wrap in 32 bits as HD's do.
#include <array>
#include <cstdint>
#include <vector>

#include "h3/game/creatures.h"
#include "h3/game/town_state.h"
#include "h3/town/recruit.h"

namespace h3::town::hdbuy {

constexpr int kLevels = game::kDwellingLevelCount, kResources = game::kResourceCount;

// Who recruits: the town, the best dwelling of each level (townManager +0x1cc), the player's resources, the army of
// the garrison's row.
struct Buyer {
    game::TownState* town = nullptr;
    std::array<uint8_t, kLevels> dwelling{};
    const std::vector<game::CreatureInfo>* creatures = nullptr;
    int32_t* resources = nullptr;
    ArmyRef army;
    // The town type, the dwellings and the creatures are inside their tables (HD reads past them).
    bool Valid() const;
    bool Has(int level) const { return (town->builtIncluded & game::BuildingBit(kFirstDwelling + dwelling[size_t(level)])) != 0; }
    uint16_t Stock(int level) const { return uint16_t(town->recruits[dwelling[size_t(level)]]); }
    int Creature(int level, bool upgraded) const;  // upgraded: the dwelling's own creature; else the level's first one
    const int32_t* Cost(int creature) const { return (*creatures)[size_t(creature)].cost; }

    static constexpr int kFirstDwelling = 30;
};

// Adds count creatures to the stack of the type, else to the first empty slot. False: no such slot, or count below 1.
bool AddToArmy(const ArmyRef& a, int32_t type, int32_t count);

// As many creatures of the level as the player can pay, straight into the army; below 0 nothing happened (the owner's
// checks are the caller's).
enum Refused : int32_t { kNotOwner = -1, kNoDwelling = -2, kNoStock = -3, kTooDear = -4, kNoSlot = -5 };
int32_t RecruitMax(const Buyer& b, int level, bool upgraded);

struct BuyAllOrder {
    explicit BuyAllOrder(const Buyer& b);

    int32_t Max(int level) const;          // how many the rest of the resources buys, the level's own amount included
    void SetAmount(int level, int32_t n);  // at most Max
    void Choose(int level, bool upgraded);
    void All();                            // the most of every level from the last one down; nothing when it is so already
    void Pay(const Buyer& b) const;        // each level that finds a slot
    // The resources of the totals' row. HD's loop steps to the next resource inside the levels' loop as well, so a
    // resource only a lower level needs may be missing; false: it stepped past the first one, where HD reads the
    // creature's text pointers as costs.
    bool Resources(std::vector<int>& list) const;
    int32_t Price(int level, int resource) const;  // of the level's amount
    const int32_t* UpgradedCost(int level) const { return cost_(upgraded[size_t(level)]); }

    std::array<bool, kLevels> has{};
    std::array<bool, kLevels> takesUpgraded{};
    std::array<int, kLevels> base{}, upgraded{}, chosen{};
    std::array<int32_t, kLevels> stock{}, amount{};
    std::array<int32_t, kResources> left{}, total{};

private:
    void Spend(int level, int32_t n);
    const int32_t* cost_(int creature) const { return (*creatures_)[size_t(creature)].cost; }
    const std::vector<game::CreatureInfo>* creatures_;
};

}  // namespace h3::town::hdbuy
