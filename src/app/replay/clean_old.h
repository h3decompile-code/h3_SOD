#pragma once
// The recording that is played cleans itself: an attempt whose saved games are all gone from the disk for a week goes out of the file
// (re/notes/replay-format.md, "Old attempts"). Only that one recording, at most once a day, and never while a game runs.
#include <atomic>
#include <cstdint>
#include <string>

namespace app::replay {

inline constexpr int64_t kCleanEvery = 24 * 60 * 60;       // seconds
inline constexpr int64_t kGoneFor = 7 * 24 * 60 * 60;

struct OldAttempts {
    std::string recordings;  // the folder of the .h3r
    std::string games;       // the saved games, in it and in every folder under it
    std::string notes;       // the file of what was found so far; lost: the week begins anew
    int64_t now = 0;         // seconds since 1970
    const std::atomic<bool>* stop = nullptr;  // asked between two files: true: nothing more is done
};

// This recording (a file of the folder) is the one played last.
void NotePlayed(const OldAttempts& a, const std::string& path);
// The recording played last. What was done, for the log; empty: nothing was to be done yet.
std::string CleanOldAttempts(const OldAttempts& a);

}  // namespace app::replay
