#include "app/replay/recording.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

namespace app::replay {

namespace fs = std::filesystem;

namespace {

constexpr const char* kHeaders[] = {"h3rec 1", "h3rec 2"};
constexpr int kHexBase = 16;

bool IsHeader(const std::string& line) { return line == kHeaders[0] || line == kHeaders[1]; }

std::string ReadText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

std::vector<std::string> Lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        out.push_back(line);
    }
    return out;
}

// "word rest": the word taken off.
std::string Word(std::string& rest) {
    const size_t end = rest.find(' ');
    const std::string word = rest.substr(0, end);
    rest = end == std::string::npos ? "" : rest.substr(end + 1);
    return word;
}

// "at M1 3 0 rng 7ab3f107 skip 4 state 08cf... view 10 12 0"
bool ParsePlace(std::string rest, Step& s) {
    std::string word = Word(rest);
    if (word.empty()) return false;
    s.kind = word[0];
    s.windows = std::atoi(word.c_str() + 1);
    s.place = word;
    int numbers = 0;
    while (!rest.empty()) {
        word = Word(rest);
        if (word == "rng") {
            s.rng = uint32_t(std::strtoul(Word(rest).c_str(), nullptr, kHexBase));
        } else if (word == "skip") {
            s.skip = uint32_t(std::strtoul(Word(rest).c_str(), nullptr, 0));
        } else if (word == "state") {
            const std::string sum = Word(rest);
            s.hasState = sum != "?";  // the builds of 26.12.2026 left one sum of each full block unwritten
            s.state = std::strtoull(sum.c_str(), nullptr, kHexBase);
        } else if (word == "view") {
            s.hasView = true;
            s.viewX = std::atoi(Word(rest).c_str());
            s.viewY = std::atoi(Word(rest).c_str());
            s.viewZ = std::atoi(Word(rest).c_str());
        } else if (!word.empty() && numbers < 3) {
            (numbers == 0 ? s.a : numbers == 1 ? s.b : s.c) = std::atoi(word.c_str());
            ++numbers;
            s.place += " " + word;
        }
    }
    return true;
}

bool ParseInput(std::string rest, Input& in) {
    const std::string what = Word(rest);
    std::istringstream numbers(rest);
    if (what == "key") {
        in.kind = Input::kKey;
        in.scan = int(std::strtol(Word(rest).c_str(), nullptr, 0));
        in.qualifiers = std::atoi(rest.c_str());
        if (const size_t at = rest.find("char "); at != std::string::npos) in.character = int(std::strtol(rest.c_str() + at + 5, nullptr, 0));
        return in.scan > 0;
    }
    if (what == "click")
        in.kind = Input::kClick;
    else if (what == "rclick")
        in.kind = Input::kRightClick;
    else if (what == "drag")
        in.kind = Input::kDrag;
    else
        return false;
    if (!(numbers >> in.x >> in.y)) return false;
    if (in.kind == Input::kDrag && !(numbers >> in.x2 >> in.y2)) return false;
    if (!(numbers >> in.qualifiers)) in.qualifiers = 0;  // the held keys; an older recording has none
    in.plain = rest.find(kPlainPlace) != std::string::npos;
    in.isDouble = rest.find(kDoubleClick) != std::string::npos;
    return true;
}

// "1 3 computer rng 7ab3f107 state 08cf... file turn_0001_3.GM1"
Turn ParseTurn(std::string rest) {
    Turn t;
    t.day = std::atoi(Word(rest).c_str());
    t.player = std::atoi(Word(rest).c_str());
    t.human = Word(rest) == "human";
    while (!rest.empty()) {
        const std::string word = Word(rest);
        if (word == "rng")
            t.rng = uint32_t(std::strtoul(Word(rest).c_str(), nullptr, kHexBase));
        else if (word == "state")
            t.hasState = true, t.state = std::strtoull(Word(rest).c_str(), nullptr, kHexBase);
        else if (word == "file")
            t.file = std::exchange(rest, "");
    }
    return t;
}

void ParseConfig(std::string rest, std::vector<std::pair<int, int32_t>>& out) {
    while (!rest.empty()) {
        const std::string pair = Word(rest);
        const size_t eq = pair.find('=');
        if (eq != std::string::npos)
            out.push_back({std::atoi(pair.c_str()), int32_t(std::atol(pair.c_str() + eq + 1))});
    }
}

void ParseWorths(std::string rest, std::vector<std::pair<int, std::string>>& out) {
    while (!rest.empty()) {
        const std::string pair = Word(rest);
        if (const size_t eq = pair.find('='); eq != std::string::npos) out.push_back({std::atoi(pair.c_str()), pair.substr(eq + 1)});
    }
}

// One line of a segment; `pending`: the remarks kept for the next step.
bool TakeLine(const std::string& line, int number, Segment& s, Step& next, bool& placed) {
    std::string rest = line;
    const std::string word = Word(rest);
    if (line.empty() || IsHeader(line)) return true;
    if (word == "#")
        next.notes.push_back(rest);
    else if (word == "save")
        s.save = rest;
    else if (word == "do" || word == "why")
        next.notes.push_back(line);
    else if (word == "cheat")
        next.cheats.push_back(rest);
    else if (word == "state")
        next.stateFile = rest;
    else if (word == "options")
        s.options = rest;
    else if (word == "loaded")
        s.loaded = true;
    else if (word == "saved")
        s.saves.push_back({rest, int(s.steps.size()), int(next.turns.size())});
    else if (word == "turn")
        next.turns.push_back(ParseTurn(rest));
    else if (word == "end")
        s.end = rest;
    else if (word == "size") {
        s.width = std::atoi(rest.c_str());
        const size_t x = rest.find('x');
        s.height = x == std::string::npos ? 0 : std::atoi(rest.c_str() + x + 1);
    } else if (word == "made") {
        while (!rest.empty()) {
            const std::string what = Word(rest);
            if (what == "sums") s.sums = std::atoi(Word(rest).c_str());
            else if (what == "build") s.build = Word(rest);
            else if (what == kOldTownWord) s.oldTownEnd = true;
        }
    } else if (word == "heroes") {
        while (!rest.empty()) s.heroes.push_back(uint32_t(std::strtoul(Word(rest).c_str(), nullptr, kHexBase)));
    } else if (word == "worths") {
        ParseWorths(rest, s.worths);
    } else if (word == "config") {
        ParseConfig(rest, s.config);
    } else if (word == "set") {
        const std::string what = Word(rest);
        if (what == "config")
            ParseConfig(rest, next.config);
        else if (what == "worth")
            ParseWorths(rest, next.worths);
        else if (what == "option")
            next.options.push_back(rest);
        else if (what == "hero") {
            const size_t eq = rest.find('=');
            if (eq != std::string::npos)
                next.heroes.push_back(
                    {std::atoi(rest.c_str()), uint32_t(std::strtoul(rest.c_str() + eq + 1, nullptr, kHexBase))});
        }
    } else if (word == "at") {
        placed = ParsePlace(rest, next);
        next.line = number;
        return placed;
    } else if (word == "in") {
        if (!placed || !ParseInput(rest, next.input)) return false;
        s.steps.push_back(next);
        next = {};
        placed = false;
    }
    // Another word is a later version's or says what the steps show ("battle"): nothing to play.
    return true;
}

}  // namespace

int Recording::Steps() const {
    int n = 0;
    for (const Segment& s : segments) n += int(s.steps.size());
    return n;
}

int Recording::Number(int segment, int step) const {
    int n = step;
    for (int i = 0; i < segment && i < int(segments.size()); ++i) n += int(segments[size_t(i)].steps.size());
    return n;
}

std::pair<int, int> Recording::Of(int number) const {
    for (int i = 0; i < int(segments.size()); ++i) {
        const int n = int(segments[size_t(i)].steps.size());
        if (number < n) return {i, number};
        number -= n;
    }
    return {int(segments.size()), 0};
}

// The cheat nwczion, which no saved game has: as the recording's part begins with it, and every time it was typed since.
bool BuildsAll(const std::vector<Segment>& line, int segment, int step) {
    bool on = false;
    for (int k = 0; k <= segment; ++k) {
        const Segment& s = line[size_t(k)];
        for (const auto& [index, value] : s.config)  // an older recording does not say it
            if (index == kBuildAllWord) on = value != 0;
        // A step has the codes used before it.
        const size_t end = k == segment ? std::min(s.steps.size(), size_t(step) + 1) : s.steps.size();
        for (size_t i = 0; i < end; ++i)
            for (const std::string& code : s.steps[i].cheats) on = on != (_stricmp(code.c_str(), "nwczion") == 0);
    }
    return on;
}

bool ParseSegment(const std::string& text, const std::string& file, Segment& out, std::string* error) {
    out = {};
    out.file = file;
    Step next;
    bool placed = false;
    int number = 0;
    for (const std::string& line : Lines(text)) {
        ++number;
        if (TakeLine(line, number, out, next, placed)) continue;
        if (error) *error = file + ", line " + std::to_string(number) + ": " + line;
        return false;
    }
    out.notes = next.notes;
    out.turns = next.turns;
    return true;
}

// "== seg_0003.txt, dropped by the load of 0005_DAY3.GM1", then the dropped lines.
std::vector<Attempt> ParseAttempts(const std::string& text, const std::vector<Segment>& line) {
    std::vector<Attempt> out;
    constexpr const char* kStart = "== ";
    constexpr const char* kLoadOf = "the load of ";
    Step next;
    bool placed = false;
    int number = 0;
    for (const std::string& l : Lines(text)) {
        ++number;
        if (l.rfind(kStart, 0) == 0) {
            Attempt a;
            a.why = l.substr(std::char_traits<char>::length(kStart));
            const size_t save = a.why.find(kLoadOf);
            if (save != std::string::npos)
                a.segment.save = a.why.substr(save + std::char_traits<char>::length(kLoadOf));
            a.segment.file = "attempts.txt";
            out.push_back(a);
            next = {}, placed = false;
        } else if (!out.empty()) {
            TakeLine(l, number, out.back().segment, next, placed);
        }
    }
    std::vector<Attempt> kept;
    for (Attempt& a : out) {
        if (a.segment.steps.empty()) continue;  // only the head of a segment
        if (!a.segment.width)
            for (const Segment& s : line)  // the settings of the line it was dropped from
                if (!a.segment.width || s.save == a.segment.save)
                    a.segment.width = s.width, a.segment.height = s.height, a.segment.config = s.config,
                    a.segment.options = s.options;
        kept.push_back(std::move(a));
    }
    return kept;
}

bool LoadRecording(const std::string& folder, Recording& out, std::string* error) {
    out = {};
    out.folder = folder;
    const std::vector<std::string> index = Lines(ReadText(fs::path(folder) / "line.txt"));
    if (index.empty() || !IsHeader(index[0])) {
        if (error) *error = "line.txt";
        return false;
    }
    for (size_t i = 1; i < index.size(); ++i) {
        if (index[i].empty()) continue;
        Segment s;
        if (!ParseSegment(ReadText(fs::path(folder) / index[i]), index[i], s, error)) return false;
        out.segments.push_back(std::move(s));
    }
    out.attempts = ParseAttempts(ReadText(fs::path(folder) / "attempts.txt"), out.segments);
    return true;
}

bool IsRecording(const std::string& folder) {
    std::error_code ec;
    return fs::exists(fs::path(folder) / "line.txt", ec);
}

std::pair<NoteKind, std::string> SplitNote(const std::string& note) {
    std::string rest = note;
    const std::string word = Word(rest);
    if (word == "do") return {NoteKind::kOrder, rest};
    if (word == "why") return {NoteKind::kReason, rest};
    if (word == "plan") return {NoteKind::kPlan, rest};
    return {NoteKind::kRemark, note};
}

}  // namespace app::replay
