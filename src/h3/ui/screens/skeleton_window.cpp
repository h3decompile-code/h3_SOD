#include "h3/ui/screens/skeleton_window.h"
#include "h3/game/player_did.h"

#include <cstdio>
#include <memory>
#include <string>

#include "h3/game/town_state.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {

constexpr int kHelpTransformer = 16;  // Help.txt's "Skeleton Transformer" (g_transformerWindowHelp, 3 rows)
constexpr int kHelpAll = 0, kHelpSacrifice = 1, kHelpExit = 2;
// genrltxt.txt lines.
constexpr int kTextCreature = 482, kTextSourceTitle = 486, kTextDestinationTitle = 487, kTextSourceDescription = 488,
              kTextDestinationDescription = 489, kTextTransform = 490, kTextTransformedOne = 491,
              kTextTransformedMany = 492;

const char* Help(const ScreenWorld& w, int entry, bool rclick) {
    return HelpText(w.db->texts, kHelpTransformer, entry, rclick);
}

// widget::setVisible: SET_STATUS / CLEAR_STATUS of DRAWN.
void SetVisible(Widget* w, bool on) { w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kStDrawn); }

// formatString GOG 0x50c600 (512 bytes; a longer text writes past its buffer: refused).
std::string Format(ScreenWorld& w, const char* format, const char* a, const char* b = nullptr) {
    char buffer[4096];
    const int n = std::snprintf(buffer, sizeof buffer, format ? format : "", a, b);
    if (n < 0 || n >= 512) w.Refuse(__LINE__);
    return buffer;
}

SkeletonWindow& Of(const Message& msg) { return *static_cast<SkeletonWindow*>(msg.window); }
bool RightHelp(const Message& msg) { return msg.codeX == kEvRightSelect && (msg.qualifier & kModRight); }
bool LeftUp(const Message& msg) { return msg.codeX == kEvDeselect && !(msg.qualifier & kModRight); }

int ShowHelp(SkeletonWindow& win, int entry) {
    NormalDialogArgs a;
    a.text = Help(win.world, entry, true);
    a.type = 4;
    win.world.host->NormalDialog(a);
    return kConsume;
}

// g_deathCreature[type], read unchecked past its 145 entries (town::DeathCreatureAt: the exe's constant data there;
// unknown memory refused).
int Death(ScreenWorld& w, int type) {
    const std::optional<int32_t> d = town::DeathCreatureAt(w.heroTables, type);
    if (!d) {
        w.Refuse(__LINE__);
        return type;
    }
    return *d;
}

// type_skeleton_window::allCreatures GOG 0x5669f0.
int AllCreatures(Message& msg) {
    SkeletonWindow& win = Of(msg);
    if (RightHelp(msg)) return ShowHelp(win, kHelpAll);
    if (!LeftUp(msg)) return 0;
    town::TransformerAll(win.t);  // moveAllArmies(m_armies[0], m_armies[1])
    for (int i = 0; i < 7; ++i) {
        win.Update(0, i);
        win.Update(1, i);
    }
    win.UpdateButtons();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

// type_skeleton_window::exitClick GOG 0x566b30: everything back, the window ends (dialog return 0).
int ExitClick(Message& msg) {
    SkeletonWindow& win = Of(msg);
    if (RightHelp(msg)) return ShowHelp(win, kHelpExit);
    if (!LeftUp(msg)) return 0;
    town::TransformerExit(win.t);  // moveAllArmies(m_armies[1], m_armies[0])
    msg.id = kMsgWidget;
    win.ui.wm->dialogReturn = 0;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

// type_skeleton_window::sacrifice GOG 0x566c20: each stack of the transformer that is not its g_deathCreature becomes
// it, after its death sample ("%skill.82M" of the creature's sample prefix) is loaded, kept and played.
int Sacrifice(Message& msg) {
    SkeletonWindow& win = Of(msg);
    if (RightHelp(msg)) return ShowHelp(win, kHelpSacrifice);
    if (!LeftUp(msg)) return 0;
    for (int i = 0; i < 7; ++i) {
        const int type = win.t.types[size_t(i)];
        if (type == -1 || type == Death(win.world, type)) continue;
        const std::vector<game::CreatureInfo>* creatures = win.world.heroTables ? win.world.heroTables->creatures : nullptr;
        if (!creatures || type < 0 || size_t(type) >= creatures->size()) {  // akCreatureTypeTraits[type] past the table
            win.world.Refuse(__LINE__);
            return kConsume;
        }
        const std::string name = (*creatures)[size_t(type)].soundName + "kill.82M";  // sprintf(g_text, "%skill.82M")
        void* sample = win.world.host->GetSample(name.c_str());  // ResourceManager::GetSample GOG 0x55c720
        win.deathSamples.push_back(sample);
        win.world.host->MemorySample(sample);  // soundManager::memorySample GOG 0x59a210
        win.t.types[size_t(i)] = Death(win.world, type);
        win.Update(1, i);
    }
    win.UpdateButtons();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

}  // namespace

TransformerSlot::TransformerSlot(Ui& u, int x0, int y0, int w0, int h0, int g, int s, int id0, const char* image)
    : IconWidget(u, x0, y0, w0, h0, id0, image, 0, 0, false, 0, IconWidget::kPlain), group(g), slot(s) {}

// type_transformer_slot::handleClick GOG 0x5654c0.
bool TransformerSlot::HandleClick(bool down, bool right) {
    if (!down) return false;
    static_cast<SkeletonWindow*>(parent)->CreatureClick(group, slot, right);
    return true;
}

// type_skeleton_window::createCreatureIcons GOG 0x566760: per slot the count label, the portrait and the selection
// frame (frame 1, hidden); 83 pixels apart, rows 98 apart.
void SkeletonWindow::CreateCreatureIcons(int iconX, int iconY, int columns, int rows, int group, int item,
                                         int& widgetId) {
    int count = 0, textX = iconX - 5, textY = iconY + 68;
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const size_t k = size_t(item + count);
            armyLabel[size_t(group)][k] =
                Own(std::make_unique<TextWidget>(ui, textX, textY, 66, 16, "", "smalfont.fnt", 1, widgetId++, 1, 0, kTextKind));
            armyWidget[size_t(group)][k] = Own(std::make_unique<TransformerSlot>(ui, iconX, iconY, 58, 64, group,
                                                                                 item + count, widgetId++, "twcrport.def"));
            IconWidget* frame = Own(std::make_unique<TransformerSlot>(ui, iconX, iconY, 58, 64, group, item + count,
                                                                      widgetId++, "TwCrPort.def"));
            selectBorder[size_t(group)][k] = frame;
            frame->SetIconFrame(1);
            SetVisible(frame, false);
            ++count;
            textX += 83;
            iconX += 83;
        }
        textX -= columns * 83;
        iconX -= columns * 83;
        textY += 98;
        iconY += 98;
    }
}

SkeletonWindow::SkeletonWindow(ScreenWorld& w, const town::ArmyRef& army) : AdvPopup(w, 100, 67, 600, 485, 18) {
    t.army = army;
    int widgetId = 100;
    BitmapBorder* background =
        Own(std::make_unique<BitmapBorder>(ui, 0, 0, 600, 485, widgetId++, "SkTrnBk.pcx", kPictureBorder));
    background->SetPlayerColors(w.localPlayer);
    Own(std::make_unique<TextWidget>(ui, 25, 21, 257, 18, w.General(kTextSourceTitle), "smalfont.fnt", 7, -1, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(ui, 320, 21, 257, 18, w.General(kTextDestinationTitle), "smalfont.fnt", 7, -1, 1, 0,
                                     kTextKind));
    Own(std::make_unique<TextWidget>(ui, 25, 55, 257, 42, w.General(kTextSourceDescription), "medfont.fnt", 7, -1, 1, 0,
                                     kTextKind));
    Own(std::make_unique<TextWidget>(ui, 320, 55, 257, 42, w.General(kTextDestinationDescription), "medfont.fnt", 7, -1,
                                     1, 0, kTextKind));
    CreateCreatureIcons(45, 109, 3, 2, 0, 0, widgetId);
    CreateCreatureIcons(128, 305, 1, 1, 0, 6, widgetId);
    CreateCreatureIcons(334, 109, 3, 2, 1, 0, widgetId);
    CreateCreatureIcons(417, 305, 1, 1, 1, 6, widgetId);
    allButton = Own(std::make_unique<FuncButton>(ui, 146, 416, 64, 32, widgetId++, "AltArmy.def", &AllCreatures, 0, 1));
    allButton->SetHelpText(Help(w, kHelpAll, false), nullptr, true);
    sacrificeButton = Own(std::make_unique<FuncButton>(ui, 269, 416, 64, 32, widgetId++, "AltSacr.def", &Sacrifice, 0, 1));
    sacrificeButton->SetHelpText(Help(w, kHelpSacrifice, false), nullptr, true);
    sacrificeButton->Enable(false);
    FuncButton* exit = Own(std::make_unique<FuncButton>(ui, 392, 416, 64, 32, widgetId++, "iCancel.def", &ExitClick, 0, 1));
    exit->SetHelpText(Help(w, kHelpExit, false), nullptr, true);
    rolloverText = Own(std::make_unique<TextWidget>(ui, 8, 459, 585, 19, "", "smalfont.fnt", 1, widgetId++, 1, 0, kTextKind));
    for (int i = 0; i < 7; ++i) Update(0, i);
    AddWidgetsToMessageStream();
}

// type_skeleton_window::update GOG 0x566030: the slot's portrait (frame type + 2) and count, and the help texts:
// "%s" (482) on the left; on the right the transformation (490), or already transformed (491 one, 492 many).
// type_skeleton_window::~type_skeleton_window GOG 0x565f60: each death sample stopped (soundManager::stopSample of its
// handle) and disposed, before the widgets go. A null sample (GetSample found none) is dereferenced unguarded: the
// original faults there.
SkeletonWindow::~SkeletonWindow() {
    for (void* sample : deathSamples) {
        if (!sample) {
            world.Crash(__LINE__);
            continue;
        }
        world.host->StopSample(sample);
        world.host->DisposeSample(sample);
    }
    DeleteWidgets();  // heroWindow::deleteWidgets GOG 0x5ff510, then CAdvPopup::~CAdvPopup
}

void SkeletonWindow::Update(int group, int index) {
    const town::ArmyRef a = t.Side(group);
    const int type = a.types[index];
    IconWidget* icon = armyWidget[size_t(group)][size_t(index)];
    TextWidget* label = armyLabel[size_t(group)][size_t(index)];
    IconWidget* frame = selectBorder[size_t(group)][size_t(index)];
    if (type == -1) {
        SetVisible(icon, false);
        SetVisible(label, false);
        frame->SetHelpText(nullptr, nullptr, true);
        icon->SetHelpText(nullptr, nullptr, true);
        label->SetHelpText(nullptr, nullptr, true);
        return;
    }
    const int count = a.counts[index];
    const char* name = ArmyName(world, type, count);
    icon->SetIconFrame(type + hero_screen_ids::kCreatureIconFrame0);
    std::string result = std::to_string(count);  // formatString("%d")
    label->SetText(result.c_str());
    SetVisible(icon, true);
    SetVisible(label, true);
    if (group == 0) {
        result = Format(world, world.General(kTextCreature), name);
    } else {
        const int transformed = Death(world, type);
        if (transformed != type)
            result = Format(world, world.General(kTextTransform), name, ArmyName(world, transformed, count));
        else
            result = Format(world, world.General(count == 1 ? kTextTransformedOne : kTextTransformedMany), name);
    }
    icon->SetHelpText(result.c_str(), nullptr, true);
    frame->SetHelpText(result.c_str(), nullptr, true);
    char buffer[4096];
    std::snprintf(buffer, sizeof buffer, "%d %s", count, name);  // formatString("%d %s")
    label->SetHelpText(buffer, nullptr, true);
}

// updateButtons (inlined): the sacrifice button while a stack of the transformer can still change, the all-creatures
// button while the army has a stack.
void SkeletonWindow::UpdateButtons() {
    int i = 0;
    for (; i < 7; ++i) {
        const int type = t.types[size_t(i)];
        if (type == -1) continue;
        if (type != Death(world, type)) break;
    }
    sacrificeButton->Enable(i < 7);
    bool any = false;  // armyGroup::hasCreatures
    for (int k = 0; k < game::kArmySlotCount; ++k) any = any || t.army.types[k] != -1;
    allButton->Enable(any);
}

// type_skeleton_window::creatureClick GOG 0x566490: a right click or the selected slot again opens the creature's
// window (centred); else the first click selects, the second joins the two stacks of one creature (armyGroup::add at
// that slot, the selected one dismissed) or exchanges them (as town::TransformerClick).
void SkeletonWindow::CreatureClick(int side, int slot, bool rightClick) {
    const int type = t.Side(side).types[slot];
    if (rightClick || (slot == t.selectedIndex && side == t.selectedGroup)) {
        if (type != -1) world.host->ViewCreatureCentered(type, 0x77, 0x20, !rightClick, rightClick);
    } else if (t.selectedGroup < 0) {
        t.selectedIndex = slot;
        t.selectedGroup = side;
        SetVisible(selectBorder[size_t(side)][size_t(slot)], true);
        selectBorder[size_t(side)][size_t(slot)]->Draw();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    } else {
        const int selGroup = t.selectedGroup, selIndex = t.selectedIndex;
        town::TransformerClick(t, side, slot, false);  // the join or the exchange; the selection ends
        SetVisible(selectBorder[size_t(selGroup)][size_t(selIndex)], false);
        Update(side, slot);
        Update(selGroup, selIndex);
        ui.lastHoverWidget = nullptr;  // widget::clearHoverWidget
        UpdateButtons();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
}

// type_skeleton_window::windowHandler GOG 0x5666f0.
int SkeletonWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgMouseMove) return ui.wm->ConvertToHover(msg);
    return 0;
}

// type_skeleton_window::handleWidgetHover GOG 0x566720.
void SkeletonWindow::HandleWidgetHover(Widget* w) {
    const char* help = w->HelpText();
    rolloverText->SetText(help ? help : "");
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// type_skeleton_window::exitDialog (GOG 0x5f1180, the university window's identical body): the window ends with
// dialog return 0; the transformer's stacks stay where they are.
int SkeletonWindow::ExitDialog(Message& msg) {
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = 0;
    msg.codeX = msg.codeY = kEvEndDialog;
    return kForward;
}

void RunSkeletonTransformer(ScreenWorld& world, const town::ArmyRef& army) {
    const game::Doing doing(game::Did::kTransform);
    SkeletonWindow window(world, army);
    window.DoModal(false);
}

}  // namespace h3::ui::screens
