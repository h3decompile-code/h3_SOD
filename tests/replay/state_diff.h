#pragma once
// Two checkpoints' states compared (re/notes/paragon-replay.md): the saved game's bytes read back and every part that
// differs named, or the battle's records. The original's side is another process, so what it leaves as stack or heap
// garbage is masked on both.
#include <cstdint>
#include <string>
#include <vector>

namespace replay {

// a: the original's bytes, b: ours. At most `most` lines; empty: the same.
std::vector<std::string> GameDifferences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t most,
                                         bool anyCurrentPlayer = false);
// The replay's records of a state (game::m_eventRecords): each run of one player's records.
std::vector<std::string> EventRecordRuns(const std::vector<uint8_t>& state);
std::vector<std::string> BattleDifferences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t most);

// The night on both sides against the player's own next save, a computer after another. `evening`: the state before the turn
// was passed (the original's); the mornings of the original and of ours; `next`: the next day's save. For information: the
// save was played from another seed. "" in *why when the four belong together.
std::vector<std::string> NightAgainstSave(const std::vector<uint8_t>& evening, const std::vector<uint8_t>& original,
                                          const std::vector<uint8_t>& ours, const std::vector<uint8_t>& next, size_t most, std::string* why);

}  // namespace replay
