#include "app/replay/tape.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <utility>

namespace app::replay {

namespace fs = std::filesystem;

namespace {
constexpr int kFullBlock = 256;  // steps
constexpr int kLongBlock = 1024;  // steps in a battle, where the last step on the map can be far back
bool Starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }
// A wait at the map with no window open: a place where the player can save.
bool AtMap(const std::string& line) { return Starts(line, "at M1 "); }
}  // namespace

bool Tape::Start(const std::string& path, const std::vector<std::string>& game, const Snapshot& state, uint32_t day, bool held) {
    Close();
    if (!(held ? store_.CreateHeld(path, NewGameId()) : store_.Create(path, NewGameId()))) return false;
    day_ = day;
    failed_ = !store_.AppendText(BlockType::kGame, 0, game) || !store_.AppendSnapshot(0, state, day);
    return !failed_;
}

bool Tape::GoOn(const std::string& path, const SaveMark& save, bool held) {
    Wait();
    const bool same = store_.IsOpen() && store_.Path() == path;
    if (same && (!store_.Holding() || store_.HeldBlock(save.id))) {  // the same file: what was not saved stays behind as a piece no save needs
        Flush(lines_.size());
    } else {
        Close();
        if (!store_.Open(path, true)) return false;
    }
    std::vector<uint32_t> way;
    if (!store_.Way(save.after, way)) {
        Close();
        return false;
    }
    after_ = save.after;
    day_ = save.day;
    if (held) store_.Hold();
    return true;
}

bool Tape::Commit() {
    if (!store_.Holding()) return true;
    Settle();
    failed_ = !store_.Commit() || failed_;
    return !failed_;
}

void Tape::Wait() const {
    if (job_.valid()) job_.get();
}

void Tape::Settle() {
    Wait();
    failed_ = jobFailed_.exchange(false) || failed_;
}

bool Tape::Fill(const std::string& from, const std::string& to) {
    for (size_t i = lines_.size(); i-- > 0;)
        if (const size_t at = lines_[i].find(from); at != std::string::npos) {
            lines_[i].replace(at, from.size(), to);
            return true;
        }
    return false;
}

void Tape::Close() {
    if (store_.IsOpen()) Flush(lines_.size());
    Settle();
    store_.Close();
    lines_.clear();
    after_ = day_ = 0;
    steps_ = 0;
    failed_ = false;
}

void Tape::Flush(size_t count) {
    if (beforeFlush) beforeFlush();
    Settle();
    if (!count || failed_) return;
    const std::vector<std::string> block(lines_.begin(), lines_.begin() + ptrdiff_t(count));
    const uint32_t id = store_.AppendSteps(after_, block, day_);
    if (!id) {
        failed_ = true;
        return;
    }
    after_ = id;
    lines_.erase(lines_.begin(), lines_.begin() + ptrdiff_t(count));
    steps_ = int(std::count_if(lines_.begin(), lines_.end(), [](const std::string& l) { return Starts(l, "in "); }));
}

void Tape::Line(const std::string& text) {
    if (!store_.IsOpen() || failed_) return;
    if ((AtMap(text) && steps_ >= kFullBlock) || (Starts(text, "at ") && steps_ >= kLongBlock)) {
        // The remarks before the step belong to it.
        size_t end = lines_.size();
        while (end > 0 && !Starts(lines_[end - 1], "in ")) --end;
        lines_.push_back(text);  // there already: what beforeFlush fills in can be of this very line
        return Flush(end);
    }
    steps_ += Starts(text, "in ");
    lines_.push_back(text);
}

void Tape::ChangeLastInput(const std::string& text) {
    for (size_t i = lines_.size(); i-- > 0;)
        if (Starts(lines_[i], "in ")) {
            lines_[i] = text;
            return;
        }
}

size_t Tape::LastMapStep() const {
    size_t i = lines_.size();
    while (i > 0 && !AtMap(lines_[i - 1])) --i;
    if (!i) return lines_.size() + 1;  // none
    --i;
    // What was said and set before it goes with it.
    while (i > 0 && (Starts(lines_[i - 1], "# ") || Starts(lines_[i - 1], "cheat "))) --i;
    return i;
}

void Tape::State(const Snapshot& s) {
    Flush(lines_.size());
    if (store_.IsOpen() && !failed_) failed_ = !store_.AppendSnapshot(after_, s, day_);
}

void Tape::StateLater(Make make) {
    Flush(lines_.size());
    Background(std::move(make));
}

void Tape::Background(Make make) {
    if (!store_.IsOpen() || failed_) return;
    job_ = std::async(std::launch::async, [this, make = std::move(make), after = after_, day = day_] {
        const Snapshot s = make();
        if (s.game.empty() || !store_.AppendSnapshot(after, s, day)) jobFailed_ = !s.game.empty();
    });
}

void Tape::StateBeforeLastMapStep(Make make) {
    const size_t at = LastMapStep();
    if (at > lines_.size()) return;
    Flush(at);
    Background(std::move(make));
}

void Tape::CutToMap() {
    const size_t at = LastMapStep();
    if (at > lines_.size()) return;
    lines_.resize(at);
    steps_ = int(std::count_if(lines_.begin(), lines_.end(), [](const std::string& l) { return Starts(l, "in "); }));
}

void Tape::Saved(SaveMark save) {
    if (!store_.IsOpen()) return;
    Flush(lines_.size());
    if (failed_) return;
    save.after = after_;
    save.day = day_;
    failed_ = !store_.AppendSave(save);
}

SaveMark Tape::SaveHere() const {
    Wait();
    SaveMark found;
    for (SaveMark& s : store_.Saves())
        if (s.after == after_) found = std::move(s);
    return found;
}

bool Tape::AddOnce(const std::string& text) {
    for (size_t i = lines_.size(); i > 0 && !Starts(lines_[i - 1], "in "); --i)
        if (lines_[i - 1] == text) return false;
    Line(text);
    return true;
}

bool Tape::Keep(const std::vector<uint32_t>& saves, std::string* error) {
    if (!Commit()) return false;
    Settle();
    const uint32_t tip = Tip();
    const std::string path = store_.Path();
    if (!store_.IsOpen() || failed_) return false;
    store_.Close();
    const bool done = KeepWays(path, saves, error, tip);
    failed_ = !store_.Open(path, true);
    return done && !failed_;
}

void Tape::Rules(const std::vector<std::string>& lines) {
    if (!store_.IsOpen() || failed_) return;
    Flush(lines_.size());
    failed_ = failed_ || !store_.AppendText(BlockType::kRules, after_, lines);
}

void Tape::End(const std::vector<std::string>& lines) {
    if (!store_.IsOpen()) return;
    Flush(lines_.size());
    if (!failed_) failed_ = !store_.AppendText(BlockType::kEnd, after_, lines);
}

// --- all the recordings ---

std::vector<std::string> RecordingFiles(const std::string& folder) {
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::path(folder), ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".h3r") files.push_back(e.path().string());
    std::sort(files.rbegin(), files.rend());  // named by their time: the latest first
    return files;
}

Found FindSave(const std::string& folder, uint64_t hash, uint64_t size, const std::string& name) {
    struct Known {
        uint64_t size = 0;
        std::vector<SaveMark> saves;
    };
    static std::map<std::string, Known> known;  // files only grow, or change their size at a cleaning
    Found found;
    for (const std::string& path : RecordingFiles(folder)) {
        std::error_code ec;
        const uint64_t now = fs::file_size(fs::path(path), ec);
        Known& k = known[path];
        if (k.size != now) {
            Store s;
            k = {now, s.Open(path, false) ? s.Saves() : std::vector<SaveMark>{}};
        }
        for (const SaveMark& s : k.saves) {
            if (s.hash != hash || s.size != size) continue;
            const bool named = s.name == name, foundNamed = found.save.name == name;
            if (found.path.empty() || named > foundNamed || (named == foundNamed && s.time >= found.save.time)) found = {path, s};
        }
    }
    return found;
}

}  // namespace app::replay
