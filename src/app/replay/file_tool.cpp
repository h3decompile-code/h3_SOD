// h3_replay_file: a recording's file seen and made from outside the game (re/notes/replay-format.md, "The tool").
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/replay/folder.h"
#include "app/replay/states.h"
#include "app/replay/tape.h"

using namespace app::replay;

namespace {

constexpr int kBadUse = 2;

int Usage() {
    std::puts(
        "h3_replay_file list FILE | print FILE [SAVE] | unpack FILE FOLDER [SAVE] [--cut states|turns] | pack FOLDER FILE\n"
        "               compare GAME GAME | keep FILE SAVE... | export FILE SAVE OUT | clean FILE | check FILE\n"
        "SAVE: a hash, a name or a number of \"list\"; without it the last one. \"tip\": all that was played last, saved or not.");
    return kBadUse;
}

std::string Hex(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

// The last save that is meant; id 0: none.
SaveMark Named(const Store& s, const std::string& what) {
    SaveMark found;
    if (what == "tip") {  // no save of the player's: good for print and unpack
        for (const Block& b : s.Blocks())
            if (b.type == BlockType::kSteps) found.id = found.after = b.id;
        return found;
    }
    for (const SaveMark& m : s.Saves())
        if (what.empty() || m.name == what || Hex(m.hash) == what || std::to_string(m.id) == what) found = m;
    if (!found.id) std::fprintf(stderr, "no such save: %s\n", what.c_str());
    return found;
}

int List(const Store& s) {
    size_t steps = 0;
    struct Sum {
        const char* name;
        size_t count = 0, bytes = 0;
    } sums[] = {{"game"}, {"game"}, {"steps"}, {"snapshots"}, {"saves"}, {"comments"}, {"rules"}, {"mod states"}, {"end"}, {"view"}};
    for (const Block& b : s.Blocks()) {
        steps += b.steps;
        if (size_t(b.type) < std::size(sums)) ++sums[size_t(b.type)].count, sums[size_t(b.type)].bytes += b.packed;
        if (b.type == BlockType::kGame || b.type == BlockType::kRules || b.type == BlockType::kEnd) {
            std::vector<std::string> lines;
            s.Text(b, lines);
            for (const std::string& l : lines) std::printf("%s\n", l.c_str());
        }
    }
    for (size_t i = 1; i < std::size(sums); ++i)
        if (sums[i].count) std::printf("%s: %zu, %zu bytes\n", sums[i].name, sums[i].count, sums[i].bytes);
    std::printf("whole: %llu bytes, %zu steps\n", static_cast<unsigned long long>(s.Size()), steps);
    for (const SaveMark& m : s.Saves()) {
        std::vector<uint32_t> way;
        const bool whole = s.Way(m.after, way);
        size_t to = 0;
        for (const uint32_t id : way) to += s.Find(id)->steps;
        std::printf("%u %s day %u after %u, %zu steps%s%s: %s\n", m.id, Hex(m.hash).c_str(), m.day, m.after, to, m.automatic ? ", automatic" : "",
                    whole ? "" : ", BROKEN", m.name.c_str());
    }
    return 0;
}

int Print(const Store& s, const SaveMark& save) {
    WayText text;
    if (!save.id || !TextOf(s, save.after, text)) return 1;
    for (const WaySegment& seg : text.segments) {
        std::printf("== %s\n", seg.name.c_str());
        for (const std::string& l : seg.lines) std::printf("%s\n", l.c_str());
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> a(argv + 1, argv + argc);
    Cut cut = Cut::kSaves;
    for (size_t i = 0; i + 1 < a.size(); ++i) {
        if (a[i] != "--cut") continue;
        if (a[i + 1] != "states" && a[i + 1] != "turns") return Usage();
        cut = a[i + 1] == "states" ? Cut::kStates : Cut::kTurns;
        a.erase(a.begin() + ptrdiff_t(i), a.begin() + ptrdiff_t(i) + 2);
        break;
    }
    if (a.size() < 2) return Usage();
    std::string error;
    const auto done = [&](bool ok) {
        if (!ok) std::fprintf(stderr, "%s\n", error.c_str());
        return ok ? 0 : 1;
    };
    if (a[0] == "pack") return a.size() == 3 ? done(PackFolder(a[1], a[2], &error)) : Usage();
    if (a[0] == "compare") {
        if (a.size() != 3) return Usage();
        const auto game = [](const std::string& path) {
            std::ifstream f(path, std::ios::binary);
            const Bytes b{std::istreambuf_iterator<char>(f), {}};
            return b.size() > 2 && b[0] == 0x1f && b[1] == 0x8b ? UnpackedGame(b) : b;
        };
        const std::string differs = StatesDiffer(game(a[1]), game(a[2]));
        std::printf("%s\n", differs.empty() ? "the same" : differs.c_str());
        return differs.empty() ? 0 : 1;
    }
    if (a[0] == "clean") return done(Clean(a[1], &error));
    Store s;
    if (!s.Open(a[1], false)) {
        error = s.Error();
        return done(false);
    }
    if (a[0] == "list") return List(s);
    if (a[0] == "check") return done(Check(s, &error));
    if (a[0] == "print") return Print(s, Named(s, a.size() > 2 ? a[2] : ""));
    if (a[0] == "unpack" && a.size() > 2) {
        const SaveMark save = Named(s, a.size() > 3 ? a[3] : "");
        return save.id ? done(UnpackFolder(s, save.after, a[2], &error, cut)) : 1;
    }
    if (a[0] == "export" && a.size() == 4) {
        const SaveMark save = Named(s, a[2]);
        return save.id ? done(CopyWays(s, {save.id}, a[3], &error)) : 1;
    }
    if (a[0] == "keep" && a.size() > 2) {
        std::vector<uint32_t> saves;
        for (size_t i = 2; i < a.size(); ++i) {
            saves.push_back(Named(s, a[i]).id);
            if (!saves.back()) return 1;
        }
        s.Close();
        return done(KeepWays(a[1], saves, &error));
    }
    return Usage();
}
