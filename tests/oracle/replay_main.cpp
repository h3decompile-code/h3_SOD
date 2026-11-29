// h3_replay: the replay recorder and checker (re/notes/oracle-replay.md, docs/oracle-replay-design.md section 2).
//
//   h3_replay record <source.txt> <out.h3replay>   runs the source script (newgame / in steps, then auto days=N) on
//                                                 this build and writes every input given and every checkpoint's hash
//   h3_replay check <file or folder>...            replays each file in a child process and compares the hashes
//   h3_replay check-one <file>                     (the child) one replay
//
// Exit codes: 0 passed, 1 failed, 77 skipped (no game data, or no recorded map present). The children run at Idle
// priority, each under a time-out (H3_REPLAY_MINUTES, default 20), killed by their own handle.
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

namespace fs = std::filesystem;
using namespace oracle;

namespace {

// The map of a replay (its full path) and its exe checked against the game's; "" when they match, else the reason
// to skip.
std::string CheckInputs(const Replay& r, const DataPaths& d, std::string& mapPath) {
    if (r.map.empty()) return "no map in the replay";
    mapPath = FindMap(d, r.map, r.mapSha);
    if (mapPath.empty()) return "no map " + r.map + (r.mapSha.empty() ? "" : " with the recorded SHA-256");
    if (!r.exeSha.empty() && Sha256File(d.exePath) != r.exeSha) return "the tables' exe differs from the recorded one";
    return "";
}

EngineConfig Config(const DataPaths& d, const std::string& mapPath, const std::string& work) {
    EngineConfig c;
    c.gameDir = d.gameDir;
    c.exePath = d.exePath;
    c.userDir = work + "\\current";
    c.mapsDir = fs::path(mapPath).parent_path().string();
    c.mapFile = fs::path(mapPath).filename().string();
    c.logFile = work + "\\current.log";
    return c;
}

int Record(const std::string& source, const std::string& out) {
    DataPaths d;
    if (const std::string why = FindData(d); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    Replay src;
    std::string error;
    if (!ReadReplay(source, src, &error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    if (!src.checkpoints.empty()) {
        std::printf("FAIL: %s holds checkpoints: record reads a source script (newgame / in / auto)\n", source.c_str());
        return kFailed;
    }
    const std::string map = FindMap(d, src.map, "");
    if (map.empty()) {
        std::printf("SKIP: no map %s\n", src.map.c_str());
        return kSkipped;
    }
    src.mapSha = Sha256File(map);
    src.exeSha = Sha256File(d.exePath);
    const std::string work = MakeTempDir("h3_replay_record");
    RunOptions o;
    o.steps = src.steps;
    o.autoDays = src.autoDays;
    Runner run(MakeCurrentEngine(), Config(d, map, work), o);
    if (!run.Start(&error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    const auto t0 = std::chrono::steady_clock::now();
    Checkpoint c;
    int n = 0;
    while (run.Next(c)) ++n;
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    Replay header = src;
    if (!WriteReplay(out, header, run.Events(), run.End(), &error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    std::printf("recorded %s: %d checkpoints, %zu inputs, end \"%s\", %.1f s\n", out.c_str(), n,
                size_t(std::count_if(run.Events().begin(), run.Events().end(), [](const Event& e) { return !e.checkpoint; })),
                run.End().c_str(), s);
    std::error_code ec;
    fs::remove_all(work, ec);
    return kPassed;
}

int CheckOne(const std::string& file) {
    DataPaths d;
    if (const std::string why = FindData(d); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    Replay r;
    std::string error;
    if (!ReadReplay(file, r, &error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    std::string mapPath;
    if (const std::string why = CheckInputs(r, d, mapPath); !why.empty()) {
        std::printf("SKIP: %s\n", why.c_str());
        return kSkipped;
    }
    if (r.autoDays) {
        std::printf("FAIL: %s is a source script (auto): record it first\n", file.c_str());
        return kFailed;
    }
    const std::string work = MakeTempDir("h3_replay_check");
    RunOptions o;
    o.steps = r.steps;
    o.keepBytes = true;
    Runner run(MakeCurrentEngine(), Config(d, mapPath, work), o);
    if (!run.Start(&error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return kFailed;
    }
    const auto t0 = std::chrono::steady_clock::now();
    Checkpoint c;
    size_t i = 0;
    int result = kPassed;
    while (run.Next(c)) {
        if (i >= r.checkpoints.size()) {
            std::printf("FAIL: checkpoint #%zu \"%s\" was not recorded (the recording ended with %zu)\n", i,
                        c.label.c_str(), r.checkpoints.size());
            result = kFailed;
            break;
        }
        const Checkpoint& e = r.checkpoints[i];
        if (c.label != e.label || c.hash != e.hash) {
            const std::string dump = work + "\\mismatch_" + std::to_string(i) + ".bin";
            if (FILE* f = std::fopen(dump.c_str(), "wb")) {
                std::fwrite(run.LastBytes().data(), 1, run.LastBytes().size(), f);
                std::fclose(f);
            }
            std::printf("FAIL: checkpoint #%zu: recorded \"%s\" %s, now \"%s\" %s (state bytes: %s)\n", i,
                        e.label.c_str(), Hex64(e.hash).c_str(), c.label.c_str(), Hex64(c.hash).c_str(), dump.c_str());
            result = kFailed;
            break;
        }
        ++i;
    }
    if (result == kPassed && i < r.checkpoints.size()) {
        std::printf("FAIL: the run ended (%s) after %zu of %zu checkpoints\n", run.End().c_str(), i,
                    r.checkpoints.size());
        result = kFailed;
    }
    if (result == kPassed && run.StepsUsed() < r.steps.size()) {
        std::printf("FAIL: the run ended (%s) with %zu of %zu inputs given\n", run.End().c_str(), run.StepsUsed(),
                    r.steps.size());
        result = kFailed;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (result == kPassed) {
        std::printf("ok %s: %zu checkpoints, end \"%s\", %.1f s\n", file.c_str(), i, run.End().c_str(), s);
        std::error_code ec;
        fs::remove_all(work, ec);
    }
    return result;
}

int Check(const std::vector<std::string>& args) {
    std::vector<std::string> files;
    for (const std::string& a : args) {
        std::error_code ec;
        if (fs::is_directory(a, ec)) {
            for (const auto& e : fs::directory_iterator(a, ec))
                if (e.path().extension() == ".h3replay") files.push_back(e.path().string());
        } else {
            files.push_back(a);
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        std::printf("SKIP: no replays\n");
        return kSkipped;
    }
    int minutes = 20;
    if (const char* m = std::getenv("H3_REPLAY_MINUTES")) minutes = std::max(1, std::atoi(m));
    const std::string log = MakeTempDir("h3_replay") + "\\children.log";
    int passed = 0, failed = 0, skipped = 0;
    for (const std::string& f : files) {
        const auto t0 = std::chrono::steady_clock::now();
        const std::string childLog = log + "." + std::to_string(passed + failed + skipped);
        const int code = RunChild(Quote(ThisExe()) + " check-one " + Quote(f), minutes, childLog);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        // The child's own lines (ok / FAIL / SKIP) - its engine's log lines went to its log file too.
        std::string verdict;
        if (FILE* in = std::fopen(childLog.c_str(), "r")) {
            char line[1024];
            while (std::fgets(line, sizeof line, in))
                if (!std::strncmp(line, "ok ", 3) || !std::strncmp(line, "FAIL", 4) || !std::strncmp(line, "SKIP", 4))
                    verdict += line;
            std::fclose(in);
        }
        const char* what = code == kPassed ? "passed" : code == kSkipped ? "skipped" : "FAILED";
        std::printf("[%s] %s (%.1f s, exit %d)\n%s", what, fs::path(f).filename().string().c_str(), s, code,
                    verdict.c_str());
        if (code == kPassed) ++passed;
        else if (code == kSkipped) ++skipped;
        else {
            ++failed;
            if (code == -1) std::printf("  timed out after %d min (H3_REPLAY_MINUTES); log %s\n", minutes, childLog.c_str());
            else std::printf("  log %s\n", childLog.c_str());
        }
        std::fflush(stdout);
    }
    std::printf("%d passed, %d failed, %d skipped\n", passed, failed, skipped);
    if (failed) return kFailed;
    return passed ? kPassed : kSkipped;
}

}  // namespace

int main(int argc, char** argv) {
    HookMessageBox();
    if (!InitFibers()) return 2;
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "record" && argc == 4) return Record(argv[2], argv[3]);
    if (cmd == "check-one" && argc == 3) return CheckOne(argv[2]);
    if (cmd == "check" && argc >= 3) return Check(std::vector<std::string>(argv + 2, argv + argc));
    std::printf("usage: h3_replay record <source.txt> <out.h3replay> | check <file or folder>...\n");
    return 2;
}
