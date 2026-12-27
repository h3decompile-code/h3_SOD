#pragma once
// What a hero or a garrison holds, and what of it another order, or an exchange between two of them, changed in the end: from the first
// look at them to the last one, not step by step.
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "app/replay/entries.h"

namespace app::replay {

struct Holding {
    std::vector<std::pair<int32_t, int32_t>> slots;  // of the army: the creature (-1: none), how many
    std::vector<int32_t> worn;                       // by place; -1: none
    std::map<int32_t, int> artifacts;                // worn and carried
    std::vector<int> spells;                         // learned, by number
    int formation = 0;
};
// The artifacts put together of others, each with its parts.
using ArtifactSets = std::map<int32_t, std::vector<int32_t>>;

struct Order {
    std::vector<std::pair<int32_t, std::vector<int32_t>>> stacks;  // the creatures that were touched: how many in each stack now
    std::vector<int32_t> assembled, takenApart, putOn, takenOff;
    int formation = 0;  // the bits that changed
    bool operator==(const Order&) const = default;
};
Order OrderOf(const Holding& was, const Holding& is, const ArtifactSets& sets);

// What went over between two: got by the one (more than 0) and given to the other (less than 0); a spell learned by the other: -1.
std::vector<Entry::Got> PassedOver(const Holding& oneWas, const Holding& oneIs, const Holding& otherWas, const Holding& otherIs, const ArtifactSets& sets);

// As a line of numbers and back.
std::string HoldingLine(const Holding& h);
bool ReadHolding(const std::string& line, Holding& h);

}  // namespace app::replay
