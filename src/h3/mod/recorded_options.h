#pragma once
// The options a recording names ("<mod>=on", "<mod>=off", "<mod>.<option>=<value>": app/recorder.h), of whatever version of the game,
// as this version knows them.
#include <string>
#include <vector>

namespace h3::mod {

// Every option at a recording's place. One that moved to another group has its new id; what our own mod got since is off, as the
// recording was played without it.
std::vector<std::string> RecordedOptionsNow(std::vector<std::string> lines);
// Only what changed there; knowsOurMod: the recording is of a version with our own mod (KnowsOurMod of the options at its start).
std::vector<std::string> RecordedChangesNow(std::vector<std::string> lines, bool knowsOurMod);
bool KnowsOurMod(const std::vector<std::string>& lines);

}  // namespace h3::mod
