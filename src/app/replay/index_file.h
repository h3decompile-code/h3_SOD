#pragma once
// viewer\index.txt: a recording's list as it was told, one thing after another, with the place each was told at. So it can be cut at any
// step of the way and gone on from there: one index serves every save of the way, and grows with the recording. No game, no Windows.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "app/replay/entries.h"
#include "app/replay/recording.h"

namespace app::replay {

struct IndexLine {
    int at = 0;  // told while the game went to this step's place, or stood there
    enum Kind { kEntry, kPlace } kind = kEntry;
    Entry entry;
    // A place the list can go on from: before step `at`. `file`: the checkpoint there; empty: a state of the recording.
    // `memory`: what the watcher knew (Watcher::Memory); empty: it was in the middle of something.
    std::string file, memory;
};

struct IndexFile {
    std::string build, language;
    std::vector<uint32_t> way;  // WayHashes of the way it was made for
    std::vector<IndexLine> lines;
    bool done = false;    // to the end of that way
    std::string stopped;  // why it ends before it; empty: it does not

    // false: none, or of another version of the format. A last line that is still being written is left out.
    bool Read(const std::string& text);
    std::string Head() const;
    static std::string Line(const IndexLine& l);
    std::string Text() const;  // the whole
    static std::string End(const std::string& stopped);

    // How many of the first steps of `other` are the same as here.
    int Common(const std::vector<uint32_t>& other) const;
    // It was made up to the place of that step.
    bool Reached(int step) const;
    // What was told once the game stood at that step's place, as if the way ended there.
    void CutTo(int step);
};

// The list: a thing told again, with more in it, takes the place of what was told before.
void Tell(std::vector<Entry>& all, const Entry& e);

// Of each step: all that decides how the game goes, up to it. `options`: the text of a segment's settings.
std::vector<uint32_t> WayHashes(const std::vector<Segment>& line, const std::function<std::string(const Segment&)>& options);

}  // namespace app::replay
