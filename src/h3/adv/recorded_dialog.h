#pragma once
// The dialogs the visits and the turn record (game::EndGameDialog: the text and normalDialog's eleven arguments) and
// what each stands for. The visits record windows other than normalDialog under negative "types"
// (object_visit_impl.h): the bottom view's message (bvResMsg), the shipyard (doShipyard), the rewards window
// (extendedDialog), the town screen (town::view) and dispatchEvent's screen calls (kScreen: the pointer, the redraws;
// shown by the host's VisitWorld::screen, nothing to show here). Whoever shows the records (the game's screen) dispatches on
// ClassifyRecordedDialog; a normalDialog type the original's box cannot be closed from is kUnclosable, never shown.
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace h3::adv {

enum class RecordedDialog { kNormal, kBottomViewMessage, kShipyard, kRewards, kTownScreen, kScreen, kUnclosable };
RecordedDialog ClassifyRecordedDialog(const std::array<int32_t, 11>& args);
// The rewards window's record: the message, then '\x01' and "resource:qualifier;" per reward. false: not one.
bool ParseRewardsRecord(const std::string& text, std::string& message, std::vector<std::pair<int32_t, int32_t>>& rewards);

}  // namespace h3::adv
