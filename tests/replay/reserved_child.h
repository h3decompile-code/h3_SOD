#pragma once
// The process of a run of the original (original_host.h): restarted with the exe's address range reserved and on a
// desktop of its own, at Idle priority; ends with its parent.
#include "oracle/oracle_api.h"
#include "replay/original_host.h"

namespace replay {

// In the parent: starts the child, waits for it (H3_REPLAY_MINUTES, default 30: it is then ended by its handle) and
// returns true with its exit code. In the child: false.
bool RunInHiddenChild(int& exitCode);

// A driver's input (oracle_api.h) as the window's message.
Message FromInput(const oracle::Input& i);

}  // namespace replay
