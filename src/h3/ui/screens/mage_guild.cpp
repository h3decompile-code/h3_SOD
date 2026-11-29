#include "h3/ui/screens/mage_guild.h"

#include <cstring>

namespace h3::ui::screens {

const char* const kMageGuildPictures[9] = {"TPMageCs.pcx", "TPMageRm.pcx", "TPMageTw.pcx", "TPMageIn.pcx", "TPMageNc.pcx",
                                           "TPMageDn.pcx", "TPMageSt.pcx", "TPMageFr.pcx", "TPMageEl.pcx"};

namespace {
using namespace mage_guild_ids;  // kConflux, kTower, kLibrary, kGrail (mage_guild.h)
constexpr int kSlotEmpty = 1, kSlotAbsent = 999;
constexpr int kTextAllSpellsFormat = 715, kTextExit = 594;
// g_mageGuildBaseSpellCounts 0x6782a4.
constexpr int kBaseSpellCounts[5] = {5, 4, 3, 2, 1};

// The thirty slot positions in the constructor's order (frames, then the same positions for the scrolls).
struct Slot {
    int x, y, id;
};
constexpr Slot kSlots[] = {
    {222, 445, 10}, {312, 445, 11}, {402, 445, 12}, {520, 445, 13}, {610, 445, 14}, {700, 445, 15},
    {48, 53, 16},   {48, 147, 17},  {48, 241, 18},  {48, 335, 19},  {48, 429, 20},  {570, 82, 22},
    {672, 82, 23},  {570, 157, 24}, {672, 157, 25}, {183, 42, 28},  {183, 148, 29}, {183, 253, 30},
    {491, 325, 34}, {591, 325, 35}};

bool ConfluxGrail(const game::TownState& t) { return t.type == kConflux && game::IsBuildingBuilt(t, kGrail, true); }

// The slot of a frame (10..35) or scroll (40..65) id, else -1.
int SlotOf(int id) {
    int cell = -1;
    if (id >= 10 && id < 36) cell = id - 10;
    if (id >= 40 && id < 66) cell = id - 40;
    return cell;
}
}  // namespace

MageGuildWindow::MageGuildWindow(ScreenWorld& w) : AdvPopup(w, 0, 0, 800, 600, 0) {
    Ui& u = *w.ui;
    Own(std::make_unique<BitmapBorder16>(u, 0, 0, 800, 600, 0, "TPMage.pcx", 0x800));
    Own(std::make_unique<BitmapBorder>(u, 332, 76, 141, 217, 1, kMageGuildPictures[w.Town().type], 0x800));
    for (const Slot& s : kSlots)
        Own(std::make_unique<IconWidget>(u, s.x, s.y, 83, 61, s.id, "TPMageS.def", 0, 0, false, 0, 0x10));
    for (const Slot& s : kSlots)
        Own(std::make_unique<IconWidget>(u, s.x, s.y, 83, 61, s.id + 30, "spellscr.def", 0, 0, false, 0, 0x10));
    Own(std::make_unique<BitmapBorder>(u, 9, 556, 734, 18, kStatusBarId, "TStatBar.pcx", 0x800));
    Own(std::make_unique<TextWidget>(u, 8, 556, 736, 18, nullptr, "smalfont.fnt", 1, kStatusTextId, 1, 0, 8));
    Button* exit = Own(std::make_unique<Button>(u, 747, 556, 48, 40, kExitId, "TPMage1.def", 0, 1, true, 28, 2));
    exit->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void MageGuildWindow::SetRolloverText(int codeY) {
    std::string text;
    const int cell = SlotOf(codeY);
    if (cell != -1) {
        const game::TownState& t = world.Town();
        const int level = cell / 6, slot = cell % 6;
        if (ConfluxGrail(t))
            text = Format1(world.General(kTextAllSpellsFormat), BuildingName(world.db->texts, kConflux, kGrail));
        else if (slot < t.guildSpells[level])
            text = world.db->spells[size_t(t.spells[level][slot])].name;
    } else if (codeY == kExitId) {
        text = world.General(kTextExit);
    }
    world.G(text);
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusTextId;
    m.text = text.c_str();
    BroadcastMessage(m);
    DrawWindow(false, kStatusBarId, kStatusTextId);
    ui.wm->UpdateScreen(8, 0x22c, 0x2e0, 0x12);
}

int MageGuildWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    switch (msg.id) {
    case kMsgWidget:
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int type = (msg.qualifier & kModRight) ? 4 : 1;
            const int cell = SlotOf(msg.codeY);
            if (cell != -1) {
                const game::TownState& t = world.Town();
                const int level = cell / 6, column = cell % 6;
                NormalDialogArgs a;
                a.type = type;
                if (ConfluxGrail(t)) {
                    a.text = Format1(world.General(kTextAllSpellsFormat), BuildingName(world.db->texts, kConflux, kGrail));
                    world.host->NormalDialog(a);
                    return 1;
                }
                if (column >= t.guildSpells[level]) return 1;
                const int spell = t.spells[level][column];
                a.text = world.db->spells[size_t(spell)].description[0];
                a.res1 = 9;
                a.extra1 = spell;
                world.host->NormalDialog(a);
                return 1;
            }
        }
        break;
    case kMsgMouseMove:
        ui.wm->ConvertToHover(msg);
        if (msg.codeY == ui.wm->lastHover) return 1;
        ui.wm->lastHover = msg.codeY;
        SetRolloverText(msg.codeY);
        return 1;
    }
    return 1;
}

void SetupMage(const ScreenWorld& world, Window& window) {
    const game::TownState& t = world.Town();
    window.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    for (int level = 0; level < 5; ++level) {
        for (int slot = 0; slot < 6; ++slot) {
            int state = kBaseSpellCounts[level];
            if (t.type == kTower && game::IsBuildingBuilt(t, kLibrary, true)) ++state;
            if (slot < t.guildSpells[level])
                state = 0;
            else
                state = slot < state && game::IsLegalBuilding(t, level) ? kSlotEmpty : kSlotAbsent;
            window.BroadcastMessage(kMsgWidget, state == kSlotAbsent ? kCmdClearStatus : kCmdSetStatus,
                                    10 + level * 6 + slot, kStDrawn);
            if (state == kSlotEmpty) window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 10 + level * 6 + slot, state);
            if (state)
                window.BroadcastMessage(kMsgWidget, kCmdClearStatus, 40 + level * 6 + slot, kStDrawn);
            else
                window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 40 + level * 6 + slot,
                                        ConfluxGrail(t) ? 70 : t.spells[level][slot]);
        }
    }
}

void RunMageGuild(ScreenWorld& world) {
    MageGuildWindow window(world);
    SetupMage(world, window);
    ResourceDisplay bank(world, &window, true);
    bank.Update(true, false);
    window.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    world.ui->wm->UpdateScreen();
    window.DoModal(false);
}

}  // namespace h3::ui::screens
