#pragma once
// What the player does outside the battles, said by the code that does it: the replay's list names its rows by it.
// Nothing here changes the game, and with no observer nothing is done at all.
#include <cstdint>

namespace h3::game {

enum class Did : uint8_t {
    kDismissStack,
    kUpgrade,        // in a town or a hill fort
    kRecruit,        // `town` -1: outside one
    kBuyMachine,
    kBuyBoat,
    kBuySpellbook,
    kTrade,          // resources for resources
    kGive,           // resources to another player: `sub`
    kBuyArtifact,
    kSellArtifact,
    kSellTroops,
    kSacrifice,
    kLearnSkill,     // at a university
    kTransform,      // the skeleton transformer
    kHireHero,
    kDismissHero,
    kCast,           // on the map: `sub`, the spell
    kDig,
    kSleep,          // sent to sleep or woken
    kAssemble,       // a combination artifact
    kDisassemble,
    kLevelUp,
    kCastleGate,
    kGarrison,       // a town's hero into the garrison, out of it, or both changed
    kTownGift,       // what a town's own building does for the hero that comes: a skill, spell points, movement
    kGuildSpells,    // the mage guild teaches its visitor
    kMonstersJoin,   // `sub`: the creature
    kMapEvent,       // an event object under a hero
    kDayEvent,       // the map's event of a day: `sub`, whose turn it is
    kTownEvent,      // the same
    kNewDay,         // the production of all players
    kCount
};

struct PlayerDid {
    Did what = Did::kCount;
    int32_t hero = -1, town = -1, sub = -1;
    const char* words = nullptr;  // an event's message; only while it is told
};

// Called before the thing is done and, `done`, after it.
using DidObserver = void (*)(const PlayerDid& d, bool done);
inline DidObserver g_didObserver = nullptr;

// Stands in the function that does it, for as long as it is being done.
class Doing {
public:
    explicit Doing(Did what, int32_t hero = -1, int32_t town = -1, int32_t sub = -1, const char* words = nullptr)
        : did_{what, hero, town, sub, words} {
        if (g_didObserver) g_didObserver(did_, false);
    }
    ~Doing() {
        if (g_didObserver) g_didObserver(did_, true);
    }
    Doing(const Doing&) = delete;
    Doing& operator=(const Doing&) = delete;

private:
    PlayerDid did_;
};

}  // namespace h3::game
