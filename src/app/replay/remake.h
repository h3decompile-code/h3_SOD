#pragma once
// The states of a recording made anew: the game goes the way once more by its steps (Player, --replay-remake) and what it comes to stands in
// a new file instead of what the file had - the check sums and the snapshots. The steps, the saves' marks, the comments and the other ways
// stay as they are (re/notes/replay-format.md, "Old files").
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/replay/folder.h"
#include "app/replay/store.h"

namespace app::replay {

class Remake {
public:
    // made: this build's line "made sums N build ID".
    Remake(const Store& from, const WayText& way, std::string to, std::string made) : from_(from), way_(way), to_(std::move(to)), made_(std::move(made)) { Places(); }

    // The sum at a segment's step, at the beginning of one of the turns before it (from 0).
    void Step(int segment, int step, uint64_t sum) { Tell(steps_, {segment, step, 0}, sum); }
    void Turn(int segment, int step, int turn, uint64_t sum) { Tell(turns_, {segment, step, turn}, sum); }
    // The snapshot that has this name in the way's text; the one of the way's n-th automatic save.
    void State(const std::string& name, Bytes game);
    void AutomaticSave(size_t n, Bytes game);
    // Made already; nullptr: not.
    const Bytes* Game(const std::string& name) const;
    // The way is only gone with the behaviour of the builds before 2026-12-26 (App::Viewer::townEndOnce): the new file says so.
    void OldTownEnd() { oldTownEnd_ = true; }

    bool Write(std::string* error) const;  // the new file, never over another one
    int Changed() const { return changed_; }  // sums that were others
    int Told() const { return told_; }

private:
    struct Place {
        int segment = 0, step = 0, turn = 0;
        bool operator<(const Place& o) const { return std::tie(segment, step, turn) < std::tie(o.segment, o.step, o.turn); }
    };
    struct Line {  // the n-th of its kind in a block of steps
        uint32_t block = 0;
        int n = 0;
        std::string text;
    };
    using Lines = std::map<Place, Line>;
    void Places();
    void Tell(const Lines& of, const Place& at, uint64_t sum);

    const Store& from_;
    const WayText& way_;
    std::string to_, made_;
    std::string MadeNow() const;
    void Mark(std::vector<std::string>& lines) const;
    Lines steps_, turns_;
    std::map<uint32_t, std::map<std::pair<char, int>, uint64_t>> sums_;  // block -> 'a' or 't' and the number -> the sum
    std::map<uint32_t, Bytes> games_;                                    // snapshot -> its new game
    bool oldTownEnd_ = false;
    int changed_ = 0, told_ = 0;
};

// The line of BlockType::kRules for it in the files made anew before the "made" line.
inline constexpr const char* kOldTownEnd = "old town end";

// "... state HEX ..." with another sum; a line without one stays.
std::string WithSum(const std::string& line, uint64_t sum);

}  // namespace app::replay
