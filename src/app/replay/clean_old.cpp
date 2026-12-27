#include "app/replay/clean_old.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "app/replay/store.h"

namespace app::replay {

namespace fs = std::filesystem;

namespace {

using Contents = std::pair<uint64_t, uint64_t>;  // a saved game's size and hash

struct Notes {
    std::string last;                        // the recording played last, its name
    std::map<std::string, int64_t> checked;  // when, by the recording's name
    std::map<Contents, int64_t> gone;        // since when no file has them
};

Notes ReadNotes(const std::string& file) {
    Notes n;
    std::ifstream in(fs::path(file), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        std::istringstream l(line);
        std::string what, name;
        int64_t time = 0;
        Contents c;
        l >> what;
        if (what == "last" && std::getline(l >> std::ws, name)) n.last = name;
        if (what == "checked" && l >> time && std::getline(l >> std::ws, name)) n.checked[name] = time;
        if (what == "gone" && l >> time >> c.first >> std::hex >> c.second) n.gone[c] = time;
    }
    return n;
}

void WriteNotes(const std::string& file, const Notes& n) {
    std::ofstream out(fs::path(file), std::ios::binary | std::ios::trunc);
    if (!n.last.empty()) out << "last " << n.last << "\n";
    for (const auto& [name, time] : n.checked) out << "checked " << time << " " << name << "\n";
    for (const auto& [c, since] : n.gone) out << "gone " << std::dec << since << " " << c.first << " " << std::hex << c.second << "\n";
}

// Takes out of `wanted` what some file has, by contents: moved and renamed saves are the same saves. false: something could not be read,
// or it was stopped: what is left tells nothing.
bool TakeOutLiving(const OldAttempts& a, std::set<Contents>& wanted) {
    std::error_code ec;
    if (!fs::is_directory(fs::path(a.games), ec)) return false;
    fs::recursive_directory_iterator it(fs::path(a.games), ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (a.stop && *a.stop) return false;
        const bool file = it->is_regular_file(ec);
        if (ec) return false;
        if (!file) continue;
        const uint64_t size = it->file_size(ec);
        if (ec) return false;
        const auto first = wanted.lower_bound({size, 0});
        if (first == wanted.end() || first->first != size) continue;  // only a file of such a size is read
        Bytes bytes(static_cast<size_t>(size));
        std::ifstream in(it->path(), std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size))) return false;
        wanted.erase({size, Fnv(bytes)});
    }
    return !ec;
}

// The saves of `all` that stay: a living one, one that is not gone for long enough, the newest, and one whose way has a comment that no
// other way keeps.
std::vector<uint32_t> Staying(const Store& s, const std::vector<SaveMark>& all, const std::set<Contents>& old, uint32_t tip) {
    std::vector<uint32_t> stay;
    std::set<uint32_t> steps;
    std::vector<uint32_t> way;
    if (s.Way(tip, way)) steps.insert(way.begin(), way.end());
    const auto keep = [&](const SaveMark& m) {
        stay.push_back(m.id);
        if (s.Way(m.after, way)) steps.insert(way.begin(), way.end());
    };
    for (const SaveMark& m : all)
        if (!old.count({m.size, m.hash}) || m.id == all.back().id) keep(m);
    for (const Comment& c : s.Comments()) {
        if (!c.block || steps.count(c.block)) continue;
        const auto first = std::find_if(all.begin(), all.end(), [&](const SaveMark& m) {
            return s.Way(m.after, way) && std::find(way.begin(), way.end(), c.block) != way.end();
        });
        if (first != all.end()) keep(*first);
    }
    std::sort(stay.begin(), stay.end());
    stay.erase(std::unique(stay.begin(), stay.end()), stay.end());
    return stay;
}

}  // namespace

void NotePlayed(const OldAttempts& a, const std::string& path) {
    Notes n = ReadNotes(a.notes);
    const std::string name = fs::path(path).filename().string();
    if (n.last == name) return;
    n.last = name;
    WriteNotes(a.notes, n);
}

std::string CleanOldAttempts(const OldAttempts& a) {
    Notes n = ReadNotes(a.notes);
    if (n.last.empty()) return "";
    const std::string path = (fs::path(a.recordings) / n.last).string();
    if (const auto was = n.checked.find(n.last); was != n.checked.end() && a.now >= was->second && a.now - was->second < kCleanEvery) return "";

    std::vector<uint32_t> stay;
    uint32_t tip = 0;
    uint64_t freed = 0, was = 0;
    std::set<Contents> old;
    {
        Store s;
        if (!s.Open(path, false)) return "";
        was = s.Size();
        const std::vector<SaveMark> all = s.Saves();
        const std::vector<Block>& blocks = s.Blocks();
        if (all.empty() || s.Damaged() || std::any_of(blocks.begin(), blocks.end(), [](const Block& b) { return b.type == BlockType::kEnd; })) return "";
        std::set<Contents> known, gone;
        for (const SaveMark& m : all) known.insert({m.size, m.hash});
        gone = known;
        if (!TakeOutLiving(a, gone)) return a.stop && *a.stop ? "" : "old attempts: the saved games cannot all be read, nothing is cleaned";
        for (const Contents& c : known) {
            if (!gone.count(c)) {
                n.gone.erase(c);
                continue;
            }
            int64_t& since = n.gone.try_emplace(c, a.now).first->second;
            since = std::min(since, a.now);  // the clock was put back
            if (a.now - since >= kGoneFor) old.insert(c);
        }
        for (const Block& b : blocks)
            if (b.type == BlockType::kSteps) tip = b.id;  // what was played last, saved or not
        stay = Staying(s, all, old, tip);
        std::vector<uint32_t> ids;
        for (const SaveMark& m : all) ids.push_back(m.id);
        freed = FreedBy(s, stay, tip) - FreedBy(s, ids, tip);
    }
    n.checked[n.last] = a.now;
    std::string told, error;
    if (freed) {
        if (a.stop && *a.stop) return "";
        if (!KeepWays(path, stay, &error, tip)) {  // somebody watches it: tried again the next time
            n.checked.erase(n.last);
            WriteNotes(a.notes, n);
            return "old attempts: " + n.last + " stays as it is: " + error;
        }
        for (const Contents& c : old) n.gone.erase(c);
        std::error_code ec;  // more than `freed`: the steps no save needs go too, and the states are packed anew
        told = "old attempts: " + n.last + ": " + std::to_string(was) + " bytes, now " + std::to_string(fs::file_size(fs::path(path), ec));
    }
    WriteNotes(a.notes, n);
    return told;
}

}  // namespace app::replay
