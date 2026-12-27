#pragma once
// A way of a recording's file as a folder of text ("h3rec 2", re/notes/paragon-replay.md) and back: what repeat_game.py, the tests and a
// person read.
#include <string>
#include <vector>

#include "app/replay/recording.h"
#include "app/replay/store.h"

namespace app::replay {

// The bytes of a .GM1: packed as the game packs them, and unpacked. A saved game that is none gives nothing.
Bytes PackedGame(const Bytes& game, bool quickly = false);
Bytes UnpackedGame(const Bytes& file);

// The way to the block `after` as segments: a new one at every save with a state on the way and at every load. A state's file is named after
// its block (StateName) and is not written.
struct WaySegment {
    std::string name;  // seg_NNNN.txt
    std::vector<std::string> lines;
    std::vector<uint32_t> blocks;  // of each line: its block
};
struct WayText {
    std::vector<WaySegment> segments;
    std::vector<std::pair<std::string, uint32_t>> states;               // file name, the snapshot's block
    std::vector<std::pair<std::string, std::string>> options;           // file name, its text
    std::vector<uint32_t> automatic;  // the snapshots of the "saved" lines, one after another; 0: it has none
};
// Where a segment ends besides the loads and the player's saves: at every state (each then has all its settings at its head), or at those of
// a human's turn.
enum class Cut { kSaves, kStates, kTurns };
bool TextOf(const Store& s, uint32_t after, WayText& out, Cut cut = Cut::kSaves);
// The same read: what the viewer plays.
bool RecordingOf(const WayText& text, Recording& out, std::string* error);

bool UnpackFolder(const Store& s, uint32_t after, const std::string& folder, std::string* error, Cut cut = Cut::kSaves);
bool PackFolder(const std::string& folder, const std::string& file, std::string* error);

}  // namespace app::replay
