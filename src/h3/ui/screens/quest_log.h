#pragma once
// The quest log (homm3-decomp questlogwindow.cpp; GOG addresses): TQuestLogWindow (a CAdvPopup at 205, 32, 389 x 535,
// type 2): constructor 0x52d8c0, destructor 0x52e1e0, updateQuestLocator 0x52e270 (updateQuestLocators inlined),
// windowHandler 0x52e410 (trueFalseDialogHandler: the host's eventWindowHandler), questSliderCallback 0x52e170 over
// g_questLogWindow 0x69cd20; doQuestLog 0x52e430 (the seer huts' and quest guards' quests the player has met, then
// the window). The texts are TSeerHut::getSeerLogText / TQuestGuard::getQuestLogText (h3/ui/advmap/adv_hover.h).
#include <functional>
#include <string>
#include <vector>

#include "h3/map/quest_texts.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// What the log's texts read.
struct QuestLogWorld {
    const map::QuestTextContext* quests = nullptr;
    const std::vector<std::string>* seerNames = nullptr;  // TSeerHut::getName's names
    // HD's log (hd_quest_log.h): the adventure view's origin the player chose (a packed type_point) and the level's
    // picture on its button; the current hero is put down first.
    std::function<void(uint32_t origin)> moveView;
};

class QuestLogWindow : public AdvPopup {
public:
    enum : int { kSlider = 17, kExit = 0x7802 };
    QuestLogWindow(ScreenWorld& world, const QuestLogWorld& log);
    ~QuestLogWindow() override;
    int WindowHandler(Message& msg) override;
    void UpdateQuestLocator(int i);
    void UpdateQuestLocators();

    const QuestLogWorld& log;
    int firstVisibleQuest = 0;              // m_firstVisibleQuest
    std::vector<int> seerHutLogList;        // m_seerHutLogList: huts, then numberSeerHuts + the guard's index
};

// questActiveforPlayer of a seer hut or a quest guard (inlined): its quest's log format is not empty and the player
// met it. nullopt: not reproduced (the quest's texts).
std::optional<bool> QuestActiveForPlayer(const map::Quest& q, uint8_t visited, int player, const map::QuestTextContext& c);
// TAdventureMapWindow::updateQuestLogButton's test: any quest of the map active for the player.
bool AnyQuestActive(const ScreenWorld& world, const QuestLogWorld& log, int player);

// doQuestLog GOG 0x52e430.
void DoQuestLog(ScreenWorld& world, const QuestLogWorld& log, int player);

}  // namespace h3::ui::screens
