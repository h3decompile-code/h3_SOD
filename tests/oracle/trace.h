#pragma once
// What happens inside a battle and between two checkpoints of the map, told alike by the original's engine and by ours
// (re/notes/paragon-replay.md, "Inside a battle"): an event with a name and the parts of the state at that moment. Plain
// types only (oracle_api.h).
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace oracle {

struct TracePart {
    std::string key;    // "battle", "stack 0:3", ...
    std::string bytes;  // lines "name=value", or for "stack ..." the stack's record of 0x548 bytes
};
struct TraceEvent {
    std::string label;
    std::vector<TracePart> parts;
    bool wholeState = false;  // the saved game's bytes belong to it
};

using TraceInts = std::vector<std::pair<std::string, int64_t>>;
inline TracePart IntsPart(std::string key, const TraceInts& values) {
    std::string t;
    for (const auto& [name, v] : values) t += name + "=" + std::to_string(v) + "\n";
    return {std::move(key), std::move(t)};
}
template <class T>
std::string TraceList(const T* p, size_t n) {
    std::string t;
    for (size_t i = 0; i < n; ++i) t += (i ? " " : "") + std::to_string(int64_t(p[i]));
    return t;
}
// processNextAction's order with what it reads: the others hold what an earlier action left.
inline std::string ActionText(int32_t action, int32_t extra, int32_t cell, int32_t cell2) {
    enum { kSpell = 1, kMove = 2, kSurrender = 5, kMoveAndAttack = 6, kShoot = 7, kWall = 9, kCreatureSpell = 10, kFirstAid = 11 };
    std::string t = " does " + std::to_string(action);
    if (action == kSpell || action == kSurrender || action == kMoveAndAttack) t += " extra " + std::to_string(extra);
    if (action == kSpell || action == kMove || action == kMoveAndAttack || action == kShoot || action == kWall || action == kCreatureSpell || action == kFirstAid)
        t += " cell " + std::to_string(cell);
    if (action == kSpell) t += " " + std::to_string(cell2);
    return t;
}
inline std::string Line(const std::string& name, const std::string& value) { return name + "=" + value + "\n"; }

}  // namespace oracle
