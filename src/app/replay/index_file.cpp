#include "app/replay/index_file.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace app::replay {

namespace {

constexpr std::string_view kHeader = "h3rep 21 ", kLanguage = "language ", kWay = "way ", kDone = "done", kStopped = "stopped", kPlace = "checkpoint";
constexpr size_t kEntryFields = 17;  // EntryLine's; the place it was told at comes after them

struct Hash {
    static constexpr uint32_t kOffset = 2166136261u;  // FNV-1a, 32 bits
    uint32_t h = kOffset;
    void Bytes(const void* p, size_t n) {
        constexpr uint32_t kPrime = 16777619u;
        for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * kPrime;
    }
    void Add(int64_t v) { Bytes(&v, sizeof v); }
    void Add(const std::string& s) { Add(int64_t(s.size())), Bytes(s.data(), s.size()); }
    template <class A, class B>
    void Add(const std::vector<std::pair<A, B>>& all) {
        Add(int64_t(all.size()));
        for (const auto& [a, b] : all) Add(a), Add(b);
    }
    void Add(const std::vector<std::string>& all) {
        Add(int64_t(all.size()));
        for (const std::string& s : all) Add(s);
    }
};

}  // namespace

std::string IndexFile::Head() const {
    std::string s = std::string(kHeader) + build + "\n" + std::string(kLanguage) + language + "\n" + std::string(kWay);
    for (const uint32_t h : way) {
        char hex[16];
        std::snprintf(hex, sizeof hex, "%08x", unsigned(h));
        s += hex;
    }
    return s + "\n";
}

std::string IndexFile::Line(const IndexLine& l) {
    if (l.kind == IndexLine::kPlace) return std::string(kPlace) + "\t" + std::to_string(l.at) + "\t" + l.file + "\t" + l.memory + "\n";
    return EntryLine(l.entry) + "\t" + std::to_string(l.at) + "\n";
}

std::string IndexFile::End(const std::string& stopped) {
    return stopped.empty() ? std::string(kDone) + "\n" : std::string(kStopped) + "\t" + stopped + "\n";
}

std::string IndexFile::Text() const {
    std::string s = Head();
    for (const IndexLine& l : lines) s += Line(l);
    return s;
}

bool IndexFile::Read(const std::string& text) {
    *this = {};
    size_t next = 0;
    std::string line;
    const auto getLine = [&] {
        const size_t end = text.find('\n', next);
        if (end == std::string::npos) return false;
        line.assign(text, next, end - next);
        next = end + 1;
        return true;
    };
    const auto after = [&](std::string_view word, std::string& rest) {
        if (!getLine() || line.compare(0, word.size(), word) != 0) return false;
        rest = line.substr(word.size());
        return true;
    };
    std::string hashes;
    constexpr size_t kHex = 8;
    if (!after(kHeader, build) || !after(kLanguage, language) || !after(kWay, hashes)) return false;
    for (size_t i = 0; i + kHex <= hashes.size(); i += kHex) way.push_back(uint32_t(std::strtoul(hashes.substr(i, kHex).c_str(), nullptr, 16)));
    std::vector<std::string> f;
    while (getLine()) {
        size_t count = 0;
        for (size_t from = 0;; ++count) {
            const size_t tab = line.find('\t', from);
            if (f.size() <= count) f.emplace_back();
            f[count].assign(line, from, tab == std::string::npos ? tab : tab - from);
            if (tab == std::string::npos) break;
            from = tab + 1;
        }
        f.resize(count + 1);
        IndexLine l;
        if (line == kDone) {
            done = true;
        } else if (f[0] == kStopped) {
            stopped = f.size() > 1 && !f[1].empty() ? f[1] : "?";
        } else if (f[0] == kPlace && f.size() >= 4) {
            l.kind = IndexLine::kPlace;
            l.at = std::atoi(f[1].c_str()), l.file = f[2];
            l.memory = line.substr(f[0].size() + f[1].size() + f[2].size() + 3);  // it has tabs of its own
            lines.push_back(std::move(l));
        } else if (f.size() > kEntryFields && ReadEntry(f, l.entry)) {
            l.at = std::atoi(f[kEntryFields].c_str());
            lines.push_back(std::move(l));
        }
    }
    return true;
}

int IndexFile::Common(const std::vector<uint32_t>& other) const {
    // Each hash holds those before it: the last that is the same is found by halves.
    size_t from = 0, to = std::min(way.size(), other.size());
    while (from < to) {
        const size_t middle = (from + to + 1) / 2;
        if (way[middle - 1] == other[middle - 1]) from = middle;
        else to = middle - 1;
    }
    return int(from);
}

bool IndexFile::Reached(int step) const {
    return (done && step <= int(way.size())) || (!lines.empty() && lines.back().at > step);
}

void IndexFile::CutTo(int step) {
    const bool whole = done && step >= int(way.size());
    // What only that step brings: the remarks and the settings that came before it.
    const auto its = [step](const IndexLine& l) {
        const Entry& e = l.entry;
        return l.kind == IndexLine::kEntry && l.at == step && e.step == step && !e.turn &&
               (e.kind == Entry::kPlan || e.what == Entry::kLost || e.what == Entry::kOption);
    };
    if (whole) return;
    std::erase_if(lines, [&](const IndexLine& l) { return l.at > step || its(l); });
    done = false, stopped.clear();
}

void Tell(std::vector<Entry>& all, const Entry& e) {
    const auto [first, after] = std::equal_range(all.begin(), all.end(), e, [](const Entry& a, const Entry& b) { return a.Order() < b.Order(); });
    for (auto known = after; known != first;)
        if ((--known)->Same(e)) return void(*known = e);
    all.insert(after, e);
}

std::vector<uint32_t> WayHashes(const std::vector<Segment>& line, const std::function<std::string(const Segment&)>& options) {
    std::vector<uint32_t> all;
    Hash h;
    for (const Segment& s : line) {
        for (const int64_t v : {int64_t(s.loaded), int64_t(s.sums), int64_t(s.oldTownEnd), int64_t(s.width), int64_t(s.height)}) h.Add(v);
        h.Add(s.build), h.Add(options(s)), h.Add(s.config), h.Add(s.worths);
        for (const uint32_t v : s.heroes) h.Add(v);
        for (const Step& t : s.steps) {
            h.Add(t.place), h.Add(t.config), h.Add(t.options), h.Add(t.heroes), h.Add(t.worths), h.Add(t.notes);
            const Input& i = t.input;
            for (const int64_t v : {int64_t(t.rng), int64_t(t.skip), int64_t(t.hasState), int64_t(t.state), int64_t(t.hasView), int64_t(t.viewX), int64_t(t.viewY),
                                    int64_t(t.viewZ), int64_t(i.kind), int64_t(i.x), int64_t(i.y), int64_t(i.x2), int64_t(i.y2), int64_t(i.scan),
                                    int64_t(i.qualifiers), int64_t(i.plain), int64_t(i.character)})
                h.Add(v);
            for (const Turn& u : t.turns)
                for (const int64_t v : {int64_t(u.day), int64_t(u.player), int64_t(u.human), int64_t(u.rng), int64_t(u.hasState), int64_t(u.state)}) h.Add(v);
            all.push_back(h.h);
        }
    }
    return all;
}

}  // namespace app::replay
