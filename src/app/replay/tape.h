#pragma once
// The writing end of a recording: the recorder tells what happens line by line, the tape makes blocks of it and knows where on the tree of
// saves the play stands (re/notes/replay-format.md). A block is written when it is full or something ends; the last step stays in hand till
// then, for the way to the save window is no play and is taken back (CutToMap).
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <string>
#include <vector>

#include "app/replay/store.h"

namespace app::replay {

class Tape {
public:
    // A game that no file knows: a file of its own, `game` its description (BlockType::kGame), `state` where it starts.
    // `held`: kept aside until Commit (Store::Hold); closed before it, what was told since then is gone, a new file with it.
    bool Start(const std::string& path, const std::vector<std::string>& game, const Snapshot& state, uint32_t day, bool held = false);
    // On from a save of a file. false: in use by another copy of the game, or broken.
    bool GoOn(const std::string& path, const SaveMark& save, bool held = false);
    bool Held() const { return store_.Holding(); }
    bool Commit();
    void Close();
    bool Running() const { return store_.IsOpen(); }
    const Store& File() const { Wait(); return store_; }
    // The disk is full or gone: nothing was lost of what is in the file, nothing more goes in.
    bool Failed() const { return failed_; }
    // Asked before lines go to the file: what of them is still being computed is to be filled in (Fill).
    std::function<void()> beforeFlush;
    bool Fill(const std::string& from, const std::string& to);  // in the last line that has it; false: none has

    void Line(const std::string& text);
    // "in ..." of the step told last: it became a drag.
    void ChangeLastInput(const std::string& text);
    void SetDay(uint32_t day) { day_ = day; }
    // The state here, before what is told next.
    void State(const Snapshot& s);
    // The same with the packing and the writing in the background; `make` runs there.
    using Make = std::function<Snapshot()>;
    void StateLater(Make make);
    // The state before the last step on the map: a battle begins with that step.
    void StateBeforeLastMapStep(Make make);
    void Wait() const;  // until the background is done with the file
    // What came after the last wait at the map is taken back, with that step: the window of saving, a switch.
    void CutToMap();
    // A saved game was written here.
    void Saved(SaveMark save);
    // Only the ways to those saves stay, and what is being played. The lines not written yet stay in memory: the way to a window among them
    // can still be cut.
    bool Keep(const std::vector<uint32_t>& saves, std::string* error);
    int StepsInHand() const { return steps_; }  // told since the last block
    SaveMark SaveHere() const;  // the save written last with nothing done after it; id 0: none
    uint32_t Tip() const { return after_; }  // the last block written of what is being played
    bool AddOnce(const std::string& text);  // false: it stands after the last input already
    void Rules(const std::vector<std::string>& lines);
    void End(const std::vector<std::string>& lines);  // the game is over

private:
    void Flush(size_t lines);  // the first so many lines as a block
    void Background(Make make);
    void Settle();             // nothing runs in the background any more, and its failure is known
    size_t LastMapStep() const;

    Store store_;
    mutable std::future<void> job_;
    std::atomic<bool> jobFailed_ = false;
    std::vector<std::string> lines_;
    uint32_t after_ = 0, day_ = 0;
    int steps_ = 0;
    bool failed_ = false;
};

// The recordings of a folder and the saves they know, by contents. What was read of a file is kept until the file changes.
struct Found {
    std::string path;  // empty: no recording has it
    SaveMark save;
};
// Two saves can hold the same bytes (the autosave of a turn that ended with nothing done after a save): the one named `name` comes first,
// then the latest.
Found FindSave(const std::string& folder, uint64_t hash, uint64_t size, const std::string& name = {});
std::vector<std::string> RecordingFiles(const std::string& folder);

}  // namespace app::replay
