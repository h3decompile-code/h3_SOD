#pragma once
// The Necropolis' skeleton transformer window (type_skeleton_window, homm3-decomp sacrifice_window.cpp; GOG
// addresses): the constructor 0x5654f0 with createCreatureIcons 0x566760, the destructor 0x565f60, update 0x566030,
// creatureClick 0x566490 (type_transformer_slot::handleClick 0x5654c0), windowHandler 0x5666f0 (shared with the
// altar), handleWidgetHover 0x566720, exitDialog (0x5f1180, shared with the university window), allCreatures 0x5669f0,
// exitClick 0x566b30, sacrifice 0x566c20 (moveAllArmies and updateButtons inlined). The army moves are
// h3/town/transformer.h's (the logic proven by Diff_TownTransformer); townManager::doSkeletonTransformer 0x5d2f90
// opens it over the visitor's army, else town::getArmy (RunSkeletonTransformer).
// The death samples sacrifice loads (ResourceManager::GetSample("<prefix>kill.82M"), soundManager::memorySample) and the
// destructor stops and disposes go through the screen host (ScreenHost::GetSample and the rest).
#include <array>
#include <vector>

#include "h3/town/transformer.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class SkeletonWindow;

// type_transformer_slot: an army slot's portrait or selection frame (its group and slot).
class TransformerSlot : public IconWidget {
public:
    TransformerSlot(Ui& ui, int x, int y, int w, int h, int group, int slot, int id, const char* image);
    // type_transformer_slot::handleClick GOG 0x5654c0: a press is the window's creatureClick.
    bool HandleClick(bool down, bool right) override;
    int group, slot;
};

class SkeletonWindow : public AdvPopup {
public:
    // type_skeleton_window::type_skeleton_window(armyGroup*) GOG 0x5654f0.
    SkeletonWindow(ScreenWorld& world, const town::ArmyRef& army);
    int WindowHandler(Message& msg) override;
    void HandleWidgetHover(Widget* w) override;
    int ExitDialog(Message& msg) override;
    void CreatureClick(int side, int slot, bool rightClick);
    void Update(int group, int index);
    void UpdateButtons();

    town::Transformer t;  // m_armies[0] the army brought in, m_selectedCreatures, m_selectedGroup / m_selectedIndex
    TextWidget* rolloverText = nullptr;      // +0x60
    FuncButton* sacrificeButton = nullptr;   // +0x64
    FuncButton* allButton = nullptr;         // +0x68
    std::array<std::array<IconWidget*, game::kArmySlotCount>, 2> armyWidget{};    // +0xb4
    std::array<std::array<IconWidget*, game::kArmySlotCount>, 2> selectBorder{};  // +0xec
    std::array<std::array<TextWidget*, game::kArmySlotCount>, 2> armyLabel{};     // +0x124
    std::vector<void*> deathSamples;  // m_deathSamples: the samples sacrifice played (the host's)
    ~SkeletonWindow() override;

private:
    void CreateCreatureIcons(int iconX, int iconY, int columns, int rows, int group, int item, int& widgetId);
};

// townManager::doSkeletonTransformer GOG 0x5d2f90's window: the army through the window modally.
void RunSkeletonTransformer(ScreenWorld& world, const town::ArmyRef& army);

}  // namespace h3::ui::screens
