#pragma once
// The original with its real mods (original_host.h) as an engine of the oracle's driver (tests/oracle/driver.h): the
// same input steps, policy and checkpoints as ours (MakeCurrentEngine).
#include <memory>
#include <string>

#include "oracle/oracle_api.h"

namespace replay {

// folder: the game folder made by tools/scripts/replay_stand.py (EngineConfig's paths are not used). msPerPoll: the
// step of its clock at every empty poll ("frame rate").
std::unique_ptr<oracle::Engine> MakeOriginalEngine(const std::string& folder, uint32_t msPerPoll, bool trace);

}  // namespace replay
