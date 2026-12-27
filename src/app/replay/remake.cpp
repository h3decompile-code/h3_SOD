#include "app/replay/remake.h"

#include <algorithm>
#include <cstdio>

namespace app::replay {

namespace {
constexpr char kStepLine = 'a', kTurnLine = 't';
constexpr const char* kState = " state ";
bool Starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }
char KindOf(const std::string& line) { return Starts(line, "at ") ? kStepLine : Starts(line, "turn ") ? kTurnLine : 0; }
}  // namespace

std::string WithSum(const std::string& line, uint64_t sum) {
    const size_t at = line.find(kState);
    if (at == std::string::npos) return line;
    const size_t from = at + std::char_traits<char>::length(kState);
    char hex[24];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(sum));
    return line.substr(0, from) + hex + line.substr(std::min(line.find(' ', from), line.size()));
}

// Where the steps and the turns of the way stand in the file.
void Remake::Places() {
    std::map<std::pair<uint32_t, char>, int> count;
    for (size_t s = 0; s < way_.segments.size(); ++s) {
        const WaySegment& seg = way_.segments[s];
        int step = 0, turn = 0;
        for (size_t i = 0; i < seg.lines.size(); ++i) {
            const char kind = KindOf(seg.lines[i]);
            if (!kind) continue;
            Line l{seg.blocks[i], count[{seg.blocks[i], kind}]++, seg.lines[i]};
            if (kind == kStepLine) steps_[{int(s), step++, 0}] = std::move(l), turn = 0;
            else turns_[{int(s), step, turn++}] = std::move(l);
        }
    }
}

void Remake::Tell(const Lines& of, const Place& at, uint64_t sum) {
    const auto l = of.find(at);
    if (l == of.end() || l->second.text.find(kState) == std::string::npos || !sum) return;
    ++told_;
    changed_ += WithSum(l->second.text, sum) != l->second.text;
    sums_[l->second.block][{KindOf(l->second.text), l->second.n}] = sum;
}

void Remake::State(const std::string& name, Bytes game) {
    if (game.empty()) return;
    for (const auto& [known, id] : way_.states)
        if (known == name) return void(games_[id] = std::move(game));
}

void Remake::AutomaticSave(size_t n, Bytes game) {
    if (n < way_.automatic.size() && way_.automatic[n] && !game.empty()) games_[way_.automatic[n]] = std::move(game);
}

const Bytes* Remake::Game(const std::string& name) const {
    for (const auto& [known, id] : way_.states)
        if (known == name)
            if (const auto g = games_.find(id); g != games_.end()) return &g->second;
    return nullptr;
}

std::string Remake::MadeNow() const { return made_ + (oldTownEnd_ ? std::string(" ") + kOldTownWord : ""); }

// Only what the way goes over is made anew: another way's pieces keep the build that made them.
void Remake::Mark(std::vector<std::string>& lines) const {
    const auto line = std::find_if(lines.begin(), lines.end(), [](const std::string& l) { return Starts(l, "made "); });
    if (line == lines.end()) lines.push_back(MadeNow());
    else *line = MadeNow();
}

bool Remake::Write(std::string* error) const {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    Store out;
    if (!out.Create(to_, from_.Game())) return fail(out.Error());
    for (const Block& b : from_.Blocks()) {
        uint32_t written = 0;
        if (b.type == BlockType::kSnapshot) {
            Snapshot s;
            if (!from_.ReadSnapshot(b.id, s)) return fail("a snapshot is broken");
            if (const auto g = games_.find(b.id); g != games_.end()) s.game = g->second, Mark(s.lines);
            written = out.AppendSnapshot(b.after, s, b.day, b.id);
        } else if (const auto sums = sums_.find(b.id); b.type == BlockType::kSteps && sums != sums_.end()) {
            std::vector<std::string> lines;
            if (!from_.Steps(b, lines)) return fail("a block is broken");
            std::map<char, int> count;
            for (std::string& l : lines)
                if (Starts(l, "made ")) l = MadeNow();
                else if (const char kind = KindOf(l))
                    if (const auto sum = sums->second.find({kind, count[kind]++}); sum != sums->second.end()) l = WithSum(l, sum->second);
            written = out.AppendSteps(b.after, lines, b.day, b.id);
        } else {
            Bytes c;
            if (!from_.Contents(b, c)) return fail("a block is broken");
            written = out.Append(b, c);
        }
        if (!written) return fail(out.Error());
    }
    return true;
}

}  // namespace app::replay
