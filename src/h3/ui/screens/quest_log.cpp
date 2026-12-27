#include "h3/ui/screens/quest_log.h"

#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_hover.h"

namespace h3::ui::screens {

namespace {
QuestLogWindow* g_questLogWindow = nullptr;  // g_questLogWindow 0x69cd20
const RegisterWindowGlobal kRegister_g_questLogWindow(&g_questLogWindow);

// questSliderCallback GOG 0x52e170.
void QuestSliderCallback(int state, Window*) {
    g_questLogWindow->firstVisibleQuest = state;
    g_questLogWindow->UpdateQuestLocators();
    g_questLogWindow->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

bool HasInfo(uint8_t visited, int player) { return (visited & (1u << (uint8_t(player) & 31))) != 0; }
}  // namespace

// TQuestLogWindow::TQuestLogWindow GOG 0x52d8c0.
QuestLogWindow::QuestLogWindow(ScreenWorld& w, const QuestLogWorld& l) : AdvPopup(w, 205, 32, 389, 535, 2), log(l) {
    // CAdvPopup 0x41b040, bitmapBorder 0x4502d0, textWidget 0x5bc280 (ResourceManager::GetFont 0x55bb00), slider::slider
    // 0x5960d0 and button 0x455ef0 are ours, the vector's 0x404140 / 0x48d940 / 0x54d120 too; memError 0x4f42c0 cannot
    // happen.
    Ui& u = *w.ui;
    widgets.reserve(20);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, "QuestLog.pcx", kPictureBorder));
    for (int i = 0; i < 16; ++i)
        Own(std::make_unique<TextWidget>(u, 45, 122 + 20 * i, 285, 20, "", "smalfont.fnt", kColorPrimary, i + 1, 1, 0, kTextKind));
    Own(std::make_unique<Slider>(u, 335, 112, 16, 343, kSlider, 10, &QuestSliderCallback, Slider::kBrown, 16, false));
    Button* exit = Own(std::make_unique<Button>(u, 324, 470, 32, 32, kExit, "QLexit.def", 0, 1, true, 28, kButtonStyle));
    // wzx_HW's HiHook on this constructor (0x10004d80): Esc closes the window too.
    constexpr int kEscape = 1;
    if (mod::Current().hd.plus) exit->SetHotkey(kEscape);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TQuestLogWindow::~TQuestLogWindow GOG 0x52e1e0.
QuestLogWindow::~QuestLogWindow() {
    DeleteWidgets();  // then CAdvPopup::~CAdvPopup 0x41b120
}

// TQuestLogWindow::updateQuestLocator GOG 0x52e270: the line's text (a guard's log after the huts'), g_text.
void QuestLogWindow::UpdateQuestLocator(int i) {
    if (size_t(firstVisibleQuest + i) >= seerHutLogList.size()) return;
    const int quest = seerHutLogList[size_t(firstVisibleQuest + i)];
    const map::MapObjects& o = world.game->map.map.objects;
    const std::vector<map::Quest>& quests = o.quests;
    std::optional<std::string> text;
    if (size_t(quest) >= o.seerHuts.size()) {
        const map::QuestGuard& g = o.questGuards[size_t(quest) - o.seerHuts.size()];
        if (g.quest >= 0 && size_t(g.quest) < quests.size())
            text = advmap::QuestLogText(quests[size_t(g.quest)], *log.quests, nullptr);  // TQuestGuard::getQuestLogText
    } else {
        const map::SeerHut& h = o.seerHuts[size_t(quest)];
        const std::optional<std::string> name = log.seerNames ? advmap::SeerName(h, *log.seerNames) : std::nullopt;
        if (name && h.quest >= 0 && size_t(h.quest) < quests.size())
            text = advmap::QuestLogText(quests[size_t(h.quest)], *log.quests, &*name);  // TSeerHut::getSeerLogText
    }
    if (!text) {
        world.Refuse(__LINE__);
        return;
    }
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = i + 1;
    m.text = world.G(*text).c_str();
    BroadcastMessage(m);
}

// updateQuestLocators (inlined).
void QuestLogWindow::UpdateQuestLocators() {
    for (int i = 0; i < 16; ++i) UpdateQuestLocator(i);
}

// TQuestLogWindow::windowHandler GOG 0x52e410 (trueFalseDialogHandler 0x4f1190: eventWindowHandler 0x4f0c30, the
// host's).
int QuestLogWindow::WindowHandler(Message& msg) {
    int result = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
    if (!result) result = world.host->EventWindowHandler(ui, msg);
    return result;
}

std::optional<bool> QuestActiveForPlayer(const map::Quest& q, uint8_t visited, int player, const map::QuestTextContext& c) {
    const std::optional<std::string> format = advmap::QuestLogFormat(q, c);
    if (!format) return std::nullopt;
    return !format->empty() && HasInfo(visited, player);
}

// TAdventureMapWindow::updateQuestLogButton 0x4039b0's scan (the window asks its host).
bool AnyQuestActive(const ScreenWorld& w, const QuestLogWorld& log, int player) {
    const map::MapObjects& o = w.game->map.map.objects;
    for (const map::SeerHut& h : o.seerHuts)
        if (h.quest >= 0 && size_t(h.quest) < o.quests.size() &&
            QuestActiveForPlayer(o.quests[size_t(h.quest)], h.visited, player, *log.quests).value_or(false))
            return true;
    for (const map::QuestGuard& g : o.questGuards)
        if (g.quest >= 0 && size_t(g.quest) < o.quests.size() &&
            QuestActiveForPlayer(o.quests[size_t(g.quest)], g.visited, player, *log.quests).value_or(false))
            return true;
    return false;
}

// doQuestLog GOG 0x52e430.
void DoQuestLog(ScreenWorld& w, const QuestLogWorld& log, int player) {
    // mouseManager::setPointer 0x50cca0 through the host; TQuestLogWindow 0x52d8c0; type_quest::getTextColumn 0x52e6b0 is
    // QuestLogFormat's column; memError 0x4f42c0 (shutDown 0x4f3690) cannot happen.
    w.host->SetPointer(0, 0);
    QuestLogWindow window(w, log);
    g_questLogWindow = &window;
    const map::MapObjects& o = w.game->map.map.objects;
    const int numberSeerHuts = int(o.seerHuts.size());
    for (int i = 0; i < numberSeerHuts; ++i) {
        const map::SeerHut& h = o.seerHuts[size_t(i)];
        if (h.quest < 0 || size_t(h.quest) >= o.quests.size()) continue;  // no quest: m_quest NULL
        const std::optional<bool> active = QuestActiveForPlayer(o.quests[size_t(h.quest)], h.visited, player, *log.quests);
        if (!active) w.Refuse(__LINE__);
        if (active.value_or(false)) window.seerHutLogList.push_back(i);
    }
    for (int i = 0; i < int(o.questGuards.size()); ++i) {
        const map::QuestGuard& g = o.questGuards[size_t(i)];
        if (g.quest < 0 || size_t(g.quest) >= o.quests.size()) continue;
        const std::optional<bool> active = QuestActiveForPlayer(o.quests[size_t(g.quest)], g.visited, player, *log.quests);
        if (!active) w.Refuse(__LINE__);
        if (active.value_or(false)) window.seerHutLogList.push_back(numberSeerHuts + i);
    }
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetSliderResolution;
    m.codeY = QuestLogWindow::kSlider;
    m.extra = int(window.seerHutLogList.size()) - 15;
    window.BroadcastMessage(m);
    window.UpdateQuestLocators();
    window.DoModal(false);
    g_questLogWindow = nullptr;
}

}  // namespace h3::ui::screens
