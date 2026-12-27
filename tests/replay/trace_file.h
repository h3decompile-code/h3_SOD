#pragma once
// The trace of one run (oracle/trace.h) as a file, and two of them compared event by event (re/notes/paragon-replay.md,
// "Inside a battle").
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "oracle/trace.h"

namespace replay {

// A part's bytes are written only when they differ from the last ones of its name.
class TraceWriter {
public:
    explicit TraceWriter(const std::string& path) : out_(path, std::ios::binary) {}
    // draws: how many draws and seedings the run had made before it.
    void Write(const oracle::TraceEvent& e, uint32_t draws);

private:
    std::ofstream out_;
    std::map<std::string, std::string> last_;
};

// The parts of a saved game's bytes: "player 0", "map hero 12", "town 3", "map row 1,17" (state_diff.cpp).
std::vector<oracle::TracePart> GameParts(const std::vector<uint8_t>& state);

// What differs in one part, by the field's name: "stack 0:2 count 14/13". Empty: nothing that counts.
std::vector<std::string> PartDifferences(const std::string& key, const std::string& a, const std::string& b);

struct TraceCounts {
    size_t battles = 0, actions = 0, blows = 0, steps = 0, visits = 0, levels = 0, battleDraws = 0, different = 0;
    std::string first;           // the first difference, in words
    size_t known = 0;            // the countdown to the defeat without a town (KnownDifference)
    std::set<std::string> left;  // fields that held in the original what the battle before had left, where ours starts with none
};
// Prints what differs, at most `most` lines for each battle and for the map; false: a side has no trace.
bool CompareTraces(const std::string& a, const std::string& b, size_t most, TraceCounts& counts);
// Every field that the compared parts hold is changed by itself in one side's last battle action and last visit: how many were
// changed, and those the comparison did not name.
bool TestTrace(const std::string& a, size_t& changed, std::vector<std::string>& unseen);

}  // namespace replay
