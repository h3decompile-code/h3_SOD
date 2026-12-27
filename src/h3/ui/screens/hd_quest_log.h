#pragma once
// HD Mod's quest log (HD_SOD 0x0100b070, on doQuestLog ENG 0x52e910 through 0x0100c240): a window in the place of
// TQuestLogWindow with a row per seer hut and quest guard the player has met - its picture, its name, the days left and
// what it asks for in pictures - and the way to its place on the map. SoD_SP's map maker can keep the original's log
// (feature 8: SoD_SP 0x10018020).
//   the list 0x010084e0, the window 0x0100b070, its handler 0x0100ab00, the rows 0x01009d00 (all hidden first:
//   0x010096f0), the frame's status line 0x01009b70, the scroll bar's function 0x0100b020.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/ui/screens/quest_log.h"

namespace h3::ui::screens {

// A quest of the log.
struct HdQuestEntry {
    int32_t quest = -1;      // MapObjects::quests
    std::string icon;        // the DEF of the hut or the guard
    std::string title;       // "Seer's Hut: <name>" / "Quest Guard"
    uint32_t origin = 0;     // the view's origin that has the object in the middle (a packed type_point)
};

// The map's objects in their order: a hut or a guard under the object's entrance cell, met by the local player, with a
// quest whose last day has not passed.
std::vector<HdQuestEntry> HdQuestEntries(ScreenWorld& world, const QuestLogWorld& log);

class HdQuestLogWindow : public AdvPopup {
public:
    // A row's widgets, from (row + 1) * kRowIds.
    enum : int {
        kRowIds = 1000, kIcon = 0, kTitle = 1, kDays = 2, kFrame = 3, kLevelBox = 101, kLevel = 102, kLevelPicture = 103,
        kSkillBox = 200, kSkill = 210, kSkillPicture = 220, kHero = 301, kHeroMark = 302, kMonster = 401, kMonsterMark = 402,
        kArtifactBox = 500, kArtifact = 510, kCreature = 600, kCreatureCount = 610, kResource = 700, kResourceCount = 710,
        kBeHero = 801, kPlayer = 901, kSlider = 10, kEnter = 1, kClose = 2, kStatus = 0x309
    };
    HdQuestLogWindow(ScreenWorld& world, const QuestLogWorld& log, std::vector<HdQuestEntry> entries);
    ~HdQuestLogWindow() override;
    int WindowHandler(Message& msg) override;
    void PlaceFrom(const ScreenLayout& was, int& x, int& y) const override;  // a lower screen has fewer rows
    void Scroll(int first);
    // Modal: the view's origin the player chose (a packed type_point), or none.
    std::optional<uint32_t> Run();

    std::vector<HdQuestEntry> entries;
    int rows = 0;
    int top = 0;  // the first row's entry

private:
    const map::Quest& QuestOf(int entry) const;
    void MakeRow(int row);
    void HideRows();
    void ShowRows();
    void ShowRow(int row);
    Widget* Shown(int id);  // the widget, drawn and active from now on; null: not there (refused)
    void ShowText(int id, const std::string& text);
    void ShowIcon(int id, int frame);
    void ShowPortrait(int id, int64_t hero);
    std::string StatusText(int mouseX, int mouseY) const;
    int Choose(Message& msg, std::optional<uint32_t> origin);

    const QuestLogWorld& log_;
    BitmapBackedTextWidget* status_ = nullptr;
    Slider* slider_ = nullptr;
    std::optional<uint32_t> chosen_;
};

// The log in force: HD's option on, its pictures there, and the map maker's switch not set.
bool HdQuestLogOn(const Ui& ui);
// doQuestLog in HD's place: the origin the player chose for the view, or none.
// frame, set: the pointer of the moment, put back when the window closes.
std::optional<uint32_t> DoHdQuestLog(ScreenWorld& world, const QuestLogWorld& log, int frame, int set);

}  // namespace h3::ui::screens
