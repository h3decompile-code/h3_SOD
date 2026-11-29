#pragma once
// What h3_replay and h3_oracle share (re/notes/oracle-replay.md): the game data's paths, the replay file, the
// standard new-game steps, the child processes (one game per process: an engine's globals are its game's).
#include <cstdint>
#include <string>
#include <vector>

#include "oracle/driver.h"

namespace oracle {

// Exit codes of a case (a child process): passed, failed, skipped (no game data / map).
constexpr int kPassed = 0, kFailed = 1, kSkipped = 77;

struct DataPaths {
    std::string gameDir;  // H3_ORIGINAL_DIR (or the build's)
    std::string exePath;  // H3_GOG_EXE (or the build's)
    std::string Maps() const { return gameDir + "\\Maps"; }
};
// The game folder and the GOG exe, or a reason to skip ("" when both are present).
std::string FindData(DataPaths& d);

// Every map (*.h3m) under the game's Maps, recursively (the standard maps are in a subfolder), sorted: full paths.
std::vector<std::string> AllMaps(const DataPaths& d);
// The map a replay names: a file of that name under Maps (recursively) whose SHA-256 is `sha` (any, when sha is
// empty); "" when there is none.
std::string FindMap(const DataPaths& d, const std::string& name, const std::string& sha);

// The hex SHA-256 of a file ("" when it cannot be read).
std::string Sha256File(const std::string& path);

// A fresh folder in %TEMP% for one run: "<base>_<pid>" (removed first).
std::string MakeTempDir(const std::string& base);

// A replay (`*.h3replay`, text, one record per line; also the source script `h3_replay record` reads):
//   h3replay 1
//   map <file name> sha256=<hex>      a map under the game's Maps (any subfolder) the lobby selects (`--map`); none
//                                     with that name and hash: skipped
//   exe sha256=<hex>                  the tables' exe it was recorded with (another exe: skipped)
//   newgame                           (source only) New Game, Single Scenario, Begin: three in lines
//   auto days=<N>                     (source only) the end-turn policy up to day N (driver.h)
//   in <step>                         an input step (click / rclick / rdown / rup / move / key)
//   hash <label> <16 hex digits>      a checkpoint (turn d=D p=P, battle n=N r=R)
//   end <why>                         how the recorded run ended
// Lines starting with # are comments. Inputs and checkpoints are in the order they happened.
struct Replay {
    std::string map, mapSha, exeSha;
    int32_t autoDays = 0;
    std::vector<Step> steps;
    std::vector<Checkpoint> checkpoints;
    std::string end;
    std::vector<std::string> comments;
};
bool ReadReplay(const std::string& path, Replay& r, std::string* error);
bool WriteReplay(const std::string& path, const Replay& header, const std::vector<Event>& events,
                 const std::string& end, std::string* error);

// The main menu's New Game, Single Scenario, then Begin with the lobby's defaults on the selected map
// (tests/control_smoke.cpp's start).
std::vector<Step> NewGameSteps();

// Runs `commandLine` at Idle priority without a window, waits at most `minutes`, kills only that process (by its
// handle) on time-out. Its stdout/stderr go to `logFile` (appended). Returns the exit code, -1 on a time-out, -2 when
// it could not start.
int RunChild(const std::string& commandLine, int minutes, const std::string& logFile);

std::string ThisExe();
std::string Quote(const std::string& s);
std::string Hex64(uint64_t v);

}  // namespace oracle
