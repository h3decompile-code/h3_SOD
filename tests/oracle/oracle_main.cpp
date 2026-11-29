// h3_oracle: the frozen-build oracle (re/notes/oracle-replay.md, docs/oracle-replay-design.md section 1). The frozen
// original (a pinned commit of original-freeze, built with its namespaces renamed: h3frz / appfrz) and the current
// engine run in one process, each headless on its own fiber, fed the same inputs; at every checkpoint (each player's
// turn, each visible battle round) both states are hashed and compared. The first difference stops the case and both
// states' bytes are written to a temp folder (the save's bytes: compare them with wholecmp or a hex diff).
//
//   h3_oracle [--days N] [--map NAME]... [--replays DIR] [--no-maps] [--self-test] [--minutes M]
//     new games on the installed maps (every 8th of Maps\*.h3m unless H3_FULL=1, or the --map ones) with the end-turn
//     policy for N days (default 8: a week change), then every replay of DIR; --self-test: one game whose current side
//     gets an injected behaviour change (player 0 +1 gold after its third checkpoint) - it passes when the oracle
//     reports the difference.
//   h3_oracle --one-map NAME DAYS | --one-replay FILE | --one-self-test NAME DAYS    (a child: one case)
//
// Exit codes: 0 passed, 1 failed, 77 skipped. Each case is a child process at Idle priority under a time-out
// (--minutes, default 20), killed by its own handle.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "oracle/common.h"
#include "oracle/driver.h"
#include "test.h"

namespace fs = std::filesystem;
using namespace oracle;

namespace {

EngineConfig Config(const DataPaths& d, const std::string& mapPath, const std::string& work, const char* side) {
    EngineConfig c;
    c.gameDir = d.gameDir;
    c.exePath = d.exePath;
    c.userDir = work + "\\" + side;
    c.mapsDir = fs::path(mapPath).parent_path().string();
    c.mapFile = fs::path(mapPath).filename().string();
    c.logFile = work + "\\" + side + ".log";
    return c;
}

void Dump(const std::string& path, const std::vector<uint8_t>& bytes) {
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
    }
}

// Both engines on the same inputs; kPassed when every checkpoint is equal and both end alike. expectMismatch: the
// self test (kPassed when a difference is found).
int Lockstep(const std::string& name, const std::string& map, RunOptions o, bool expectMismatch) {  // map: full path
    DataPaths d;
    if (const std::string why = FindData(d); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    if (map.empty() || !fs::exists(map)) {
        std::printf("SKIP: no map %s\n", name.c_str());
        return kSkipped;
    }
    const std::string work = MakeTempDir("h3_oracle");
    o.keepBytes = true;
    RunOptions current = o;
    if (expectMismatch) current.perturbAt = 2;
    Runner frozen(MakeFrozenEngine(), Config(d, map, work, "frozen"), o);
    Runner ours(MakeCurrentEngine(), Config(d, map, work, "current"), current);
    std::string error;
    if (!frozen.Start(&error) || !ours.Start(&error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    const auto t0 = std::chrono::steady_clock::now();
    int n = 0;
    std::string diff;
    for (;;) {
        Checkpoint a, b;
        const bool ha = frozen.Next(a);
        const bool hb = ours.Next(b);
        if (!ha && !hb) {
            if (frozen.End() != ours.End())
                diff = "the runs ended differently: frozen \"" + frozen.End() + "\", current \"" + ours.End() + "\"";
            break;
        }
        if (ha != hb) {
            diff = "checkpoint #" + std::to_string(n) + ": " +
                   (ha ? "frozen \"" + a.label + "\", current ended (" + ours.End() + ")"
                       : "current \"" + b.label + "\", frozen ended (" + frozen.End() + ")");
            break;
        }
        if (a.label != b.label || a.hash != b.hash) {
            const std::vector<uint8_t>& x = frozen.LastBytes();
            const std::vector<uint8_t>& y = ours.LastBytes();
            size_t at = 0;
            while (at < x.size() && at < y.size() && x[at] == y[at]) ++at;
            Dump(work + "\\frozen.bin", x);
            Dump(work + "\\current.bin", y);
            char b2[160];
            std::snprintf(b2, sizeof b2, " (state bytes %zu / %zu, first difference at 0x%zx; %s\\{frozen,current}.bin)",
                          x.size(), y.size(), at, work.c_str());
            diff = "checkpoint #" + std::to_string(n) + ": frozen \"" + a.label + "\" " + Hex64(a.hash) +
                   ", current \"" + b.label + "\" " + Hex64(b.hash) + b2;
            break;
        }
        ++n;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (expectMismatch) {
        if (diff.empty()) {
            std::printf("FAIL: the self test's injected change was not detected (%d checkpoints)\n", n);
            return kFailed;
        }
        std::printf("ok %s: the injected change was detected: %s, %.1f s\n", name.c_str(), diff.c_str(), s);
        return kPassed;
    }
    if (!diff.empty()) {
        std::printf("FAIL: %s\n", diff.c_str());
        return kFailed;
    }
    std::printf("ok %s: %d checkpoints equal, end \"%s\", %llu / %llu polls, %.1f s\n", name.c_str(), n,
                ours.End().c_str(), static_cast<unsigned long long>(frozen.Polls()),
                static_cast<unsigned long long>(ours.Polls()), s);
    std::error_code ec;
    fs::remove_all(work, ec);
    return kPassed;
}

int OneMap(const std::string& map, int days, bool selfTest) {
    RunOptions o;
    o.steps = NewGameSteps();
    o.autoDays = days;
    return Lockstep(fs::path(map).filename().string(), map, o, selfTest);
}

int OneReplay(const std::string& file) {
    Replay r;
    std::string error;
    if (!ReadReplay(file, r, &error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    DataPaths d;
    if (const std::string why = FindData(d); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    RunOptions o;
    o.steps = r.steps;
    o.autoDays = r.autoDays;
    return Lockstep(fs::path(file).filename().string(), FindMap(d, r.map, r.mapSha), o, false);
}

// The smallest map (the self test's: quickest).
std::string SmallestMap(const DataPaths& d) {
    std::string best;
    uintmax_t size = UINTMAX_MAX;
    std::error_code ec;
    for (const std::string& m : AllMaps(d))
        if (const uintmax_t n = fs::file_size(m, ec); !ec && n < size) {
            size = n;
            best = m;
        }
    return best;
}

}  // namespace

int main(int argc, char** argv) {
    HookMessageBox();
    if (!InitFibers()) return 2;
    std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() == 3 && a[0] == "--one-map") return OneMap(a[1], std::atoi(a[2].c_str()), false);
    if (a.size() == 3 && a[0] == "--one-self-test") return OneMap(a[1], std::atoi(a[2].c_str()), true);
    if (a.size() == 2 && a[0] == "--one-replay") return OneReplay(a[1]);

    int days = 8, minutes = 20;
    bool selfTest = false, noMaps = false;
    std::vector<std::string> maps;
    std::string replays;
    for (size_t i = 0; i < a.size(); ++i) {
        const bool more = i + 1 < a.size();
        if (a[i] == "--days" && more) days = std::atoi(a[++i].c_str());
        else if (a[i] == "--map" && more) maps.push_back(a[++i]);
        else if (a[i] == "--replays" && more) replays = a[++i];
        else if (a[i] == "--minutes" && more) minutes = std::max(1, std::atoi(a[++i].c_str()));
        else if (a[i] == "--self-test") selfTest = true;
        else if (a[i] == "--no-maps") noMaps = true;
        else {
            std::printf("unknown argument %s\n", a[i].c_str());
            return 2;
        }
    }
    DataPaths d;
    if (const std::string why = FindData(d); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    struct Case {
        std::string name, args;
    };
    std::vector<Case> cases;
    const std::string ds = std::to_string(days);
    if (selfTest) {
        const std::string m = SmallestMap(d);
        cases.push_back({"self test on " + fs::path(m).filename().string(), "--one-self-test " + Quote(m) + " " + ds});
    } else {
        if (!noMaps) {
            if (maps.empty()) {
                maps = test::Sample(AllMaps(d));
            } else {
                for (std::string& m : maps)
                    if (!fs::exists(m)) m = FindMap(d, m, "");
            }
            for (const std::string& m : maps)
                cases.push_back({fs::path(m).filename().string(), "--one-map " + Quote(m) + " " + ds});
        }
        if (!replays.empty()) {
            std::vector<std::string> files;
            std::error_code ec;
            for (const auto& e : fs::directory_iterator(replays, ec))
                if (e.path().extension() == ".h3replay") files.push_back(e.path().string());
            std::sort(files.begin(), files.end());
            for (const std::string& f : files)
                cases.push_back({fs::path(f).filename().string(), "--one-replay " + Quote(f)});
        }
    }
    const std::string log = MakeTempDir("h3_oracle_runs");
    int passed = 0, failed = 0, skipped = 0, index = 0;
    for (const Case& c : cases) {
        const auto t0 = std::chrono::steady_clock::now();
        const std::string childLog = log + "\\case" + std::to_string(index++) + ".log";
        const int code = RunChild(Quote(ThisExe()) + " " + c.args, minutes, childLog);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::string verdict;
        if (FILE* in = std::fopen(childLog.c_str(), "r")) {
            char line[2048];
            while (std::fgets(line, sizeof line, in))
                if (!std::strncmp(line, "ok ", 3) || !std::strncmp(line, "FAIL", 4) || !std::strncmp(line, "SKIP", 4))
                    verdict += "  " + std::string(line);
            std::fclose(in);
        }
        const char* what = code == kPassed ? "passed" : code == kSkipped ? "skipped" : "FAILED";
        std::printf("[%s] %s (%.1f s, exit %d)\n%s", what, c.name.c_str(), s, code, verdict.c_str());
        if (code == kPassed) ++passed;
        else if (code == kSkipped) ++skipped;
        else {
            ++failed;
            std::printf("  %s; log %s\n", code == -1 ? "timed out" : "failed", childLog.c_str());
        }
        std::fflush(stdout);
    }
    std::printf("%d passed, %d failed, %d skipped\n", passed, failed, skipped);
    if (failed) return kFailed;
    return passed ? kPassed : kSkipped;
}
