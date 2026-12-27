#pragma once
// The university's window (homm3-decomp university_window.cpp; GOG addresses): type_university_skill_button
// handleClick 0x5ef490 (setSkill inlined), type_university_window constructor 0x5ef500, updateSkillButton 0x5f0790,
// doModal 0x5f0a20 (setSelectionMode inlined), skillClick 0x5f0ac0, handleWidgetHover 0x5f0dc0, cancelClick
// 0x5f0e00, exitClick 0x5f0ef0, purchaseClick 0x5f0f60, exitDialog 0x5f1180 (windowHandler inlined in the vtable's
// slot). The map's university (advManager::dispatchEvent) and the Conflux's (townManager::doUniversity) open it.
#include <array>
#include <vector>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class UniversityWindow;

class UniversitySkillButton : public IconWidget {
public:
    UniversitySkillButton(Ui& ui, int x, int y, int w, int h, int id, int skill, ScreenWorld& world);
    bool HandleClick(bool down, bool right) override;

    uint8_t click = 0;  // +0x48
    int skill = 0;      // +0x4c
    ScreenWorld& world;
};

class UniversityWindow : public AdvPopup {
public:
    static constexpr int kTuition = 2000;
    // The selection's and the purchase's skill (type_university_skill).
    struct Skill {
        UniversitySkillButton* button = nullptr;
        IconWidget* topBar = nullptr;
        IconWidget* bottomBar = nullptr;
        TextWidget* text = nullptr;
        int skill = -1;
    };
    UniversityWindow(ScreenWorld& world, int hero, const std::array<int32_t, 4>& skills, bool townUniversity);
    void DoModal(bool fade) override;
    int WindowHandler(Message& msg) override;
    void HandleWidgetHover(Widget* w) override;
    int ExitDialog(Message& msg) override;
    void SkillClick(int skill);
    void SetSelectionMode();
    void UpdateSkillButton(Skill& s);

    int hero;                            // +0x60
    FuncButton* purchaseButton = nullptr;  // +0x64
    TextWidget* purchaseText = nullptr;    // +0x6c
    TextWidget* rollover = nullptr;        // +0x70
    std::array<Skill, 4> skills;           // +0x74
    Skill selected;                        // +0xc4
    std::vector<Widget*> selectionWidgets, purchaseWidgets;  // +0xd8, +0xe8
};

// The window over the hero (the university's skills; townUniversity: the Conflux's picture), centred and run
// modally. The purchase is the window's (the hero's owner pays the tuition, hero::giveSS(skill, 1)).
void RunUniversity(ScreenWorld& world, int hero, const std::array<int32_t, 4>& skills, bool townUniversity);

// type_university::initializeMagicSkills GOG 0x5d2d80: the Conflux's Magic University offers the four schools
// (Fire, Air, Water, Earth, in that order).
constexpr size_t kUniversitySkillCount = 4;  // type_university::m_skills
std::array<int32_t, kUniversitySkillCount> TownUniversitySkills();

// townManager::doUniversity GOG 0x5d2da0's window part: type_university_window(hero, magic skills, 1).doModal(0).
void RunTownUniversity(ScreenWorld& world, int hero);

}  // namespace h3::ui::screens
