// The load window's second face, the mod version's own: two tabs over the list, "Saves" and "Replays". Both show the
// same saves in the same folders and order; with "Replays" the choice plays the recording up to that save.
#include <algorithm>
#include <type_traits>

#include "h3/content/text.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_ids.h"
#include "h3/ui/mods/button_art.h"
#include "h3/ui/mods/mods_widgets.h"

namespace h3::ui::menu {

using content::CoreGameText;

namespace {

enum : int { kSavesTab = 600, kReplaysTab, kWatch };
// The tabs are the two halves of the framed field of the list's heading, frame included; the line between them is both's.
constexpr int kTabsX = 24, kTabsY = 22, kTabW = 184, kTabStep = kTabW - 1, kTabH = 25;
constexpr int kWatchX = 414, kWatchY = 535;
constexpr int kHeading = 361;
// The list's columns: the name; the day where the other tab has the condition of the loss.
constexpr int kNameX = 125, kNameW = 184, kDayX = 342, kDayW = 32, kHeadY = 92, kHeadH = 28, kRowH = 25;
constexpr int kKeyEnterScan = 28;
constexpr uint32_t kTabEdge = 0xE8CC70;
constexpr int kFrontText = 7;  // the game's gold

// In the middle of its place.
void WriteIn(Ui& ui, res::Font* f, const std::string& text, int x, int y, int w, int h, int color) {
    if (!f) return;
    constexpr uint32_t kMiddleOfBoth = 5;
    f->SetSignedIndex(ui.signedFontIndex);
    f->DrawBoundedString(text.c_str(), ui.Screen().Text(), x, y, w, h, color, kMiddleOfBoth, -1);
}

void ShowIt(Widget* w, bool on) {
    if (w) w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kStActive | kStDrawn);
}

}  // namespace

bool LobbyWindow::HasReplayTabs() const {
    return loadMode && !lobby.remoteOn && lw.menu->state && lw.menu->state->optionsEntry && lw.host->ReplaysListed();
}

bool LobbyWindow::ReplaysShown() const { return HasReplayTabs() && lobby.replaysTab; }

void LobbyWindow::CreateReplayTabs() {
    if (!HasReplayTabs()) return;
    if (Widget* heading = GetWidget(kHeading)) static_cast<TextWidget*>(heading)->SetText("");
    const auto tab = [&](int id, int x0, const char* key) {
        const std::string text = CoreGameText(key);
        Widget* w = AddOwned(std::make_unique<mods::HotArea>(ui, x0, kTabsY, kTabW, kTabH, id, [this, id, text](Bitmap16& to, int sx, int sy, const mods::HotArea& self) {
            const bool front = (id == kReplaysTab) == lobby.replaysTab;
            // The window's own field: bare in a gold frame for the tab in front, in shadow within its own frame for the other.
            if (front) {
                const auto line = [&](int x0, int y0, int w0, int h0) { to.FillColour(sx + x0, sy + y0, w0, h0, mods::Pack(kTabEdge)); };
                line(0, 0, self.width, 1), line(0, self.height - 1, self.width, 1);
                line(0, 0, 1, self.height), line(self.width - 1, 0, 1, self.height);
            } else {
                to.Darken(sx + 1, sy + 1, self.width - 2, self.height - 2);
            }
            if (!mediumFont) return;
            constexpr uint32_t kMiddleOfBoth = 5;
            mediumFont->SetSignedIndex(ui.signedFontIndex);
            mediumFont->DrawBoundedString(text.c_str(), to.Text(), sx, sy, self.width, self.height, front ? kFrontText : mods::GreyTextColor(ui), kMiddleOfBoth, -1);
        }));
        w->SetHelpText(CoreGameText(std::string(key) + ".hint").c_str(), CoreGameText(std::string(key) + ".hint").c_str(), true);
    };
    tab(kSavesTab, kTabsX, "load.saves");
    tab(kReplaysTab, kTabsX + kTabStep, "load.replays");
    AddOwned(std::make_unique<mods::PlateButton>(
        ui, kWatchX, kWatchY, kWatch, content::CoreText("load.watch"),
        [host = lw.menu->host](const std::string& text, int size, int spacing, LetterMask& out) { return host->Letters(text, size, spacing, out); },
        mods::PlateButton::Kind::kWide, kKeyEnterScan));
    PlaceReplayTabs();
}

Widget* LobbyWindow::AddOwned(std::unique_ptr<Widget> w) {
    Widget* const p = w.get();
    Own(std::move(w));
    AddWidget(p, -1);
    return p;
}

// What belongs to the tab in front is shown, the rest is not.
void LobbyWindow::PlaceReplayTabs() {
    if (!GetWidget(kSavesTab)) return;
    const bool front = lobby.replaysTab;
    for (const int id : {int(kSavesTab), int(kReplaysTab)}) ShowIt(GetWidget(id), inScenarioOptions);
    ShowIt(GetWidget(kWatch), front);
    ShowIt(GetWidget(kLobbyBegin), !front);
    ShowIt(GetWidget(kLobbySortLoss), inScenarioOptions && !front);
    ReplayRowSelected();
}

const SaveReplay& LobbyWindow::ReplayOfRow(int row) {
    static const SaveReplay kNone;
    if (row < 0 || size_t(row) >= selectionHeaders.size() || FolderAt(row)) return kNone;
    const std::string name = CStrOf(row), dir = FolderDir("games"), key = dir + "\\" + name;
    const auto known = replays.find(key);
    return known != replays.end() ? known->second : replays.emplace(key, lw.host->ReplayOf(dir, name)).first->second;
}

std::string LobbyWindow::CStrOf(int row) const {
    const char* file = reinterpret_cast<const char*>(selectionHeaders[size_t(row)].setup.data() + setup::kFilename);
    return std::string(file, strnlen(file, setup::kFilenameSize));
}

void LobbyWindow::DrawReplayHeading() {
    constexpr uint32_t kGround = 0x14245C;  // the window's own picture has the column's sign here
    ui.Screen().FillColour(x + kDayX, kHeadY, kDayW, kHeadH, mods::Pack(kGround));
    WriteIn(ui, smallFont, CoreGameText("load.replay.dayHead"), x + kDayX, kHeadY, kDayW, kHeadH, kFrontText);
}

void LobbyWindow::DrawReplayRow(int row, int top, int color) {
    constexpr int kRoom = kNameW - 4;
    if (const int day = ReplayOfRow(row).day)
        WriteIn(ui, smallFont, std::to_string(day), x + kDayX, top, kDayW, kRowH, color);
    std::string first = CStrOf(row), second;
    if (!smallFont || !tinyFont || smallFont->StringWidth(first.c_str()) <= kRoom)
        return WriteIn(ui, smallFont, first, x + kNameX, top, kNameW, kRowH, color);
    // A long name: two lines of the smallest font, broken after a space or a "_" where there is one.
    size_t most = first.size();
    while (most > 1 && tinyFont->StringWidth(first.substr(0, most).c_str()) > kRoom) --most;
    if (most < first.size()) {
        const size_t mark = first.find_last_of(" _-", most - 1);
        const size_t at = mark != std::string::npos && mark > most / 2 ? mark + 1 : most;
        second = first.substr(at), first.resize(at);
        if (tinyFont->StringWidth(second.c_str()) > kRoom) {  // its end tells the saves apart
            while (second.size() > 1 && tinyFont->StringWidth(("..." + second).c_str()) > kRoom) second.erase(0, 1);
            second = "..." + second;
        }
    }
    const int half = second.empty() ? kRowH : kRowH / 2;
    WriteIn(ui, tinyFont, first, x + kNameX, top + (second.empty() ? 0 : 1), kNameW, half, color);
    if (!second.empty()) WriteIn(ui, tinyFont, second, x + kNameX, top + half, kNameW, half, color);
}

// The field of the map's description tells of the way to the chosen save, or why there is none.
void LobbyWindow::ReplayRowSelected() {
    if (!ReplaysShown() || !GetWidget(kWatch)) return;
    const SaveReplay& r = ReplayOfRow(currentMap);
    GetWidget(kWatch)->Enable(r.there);
    descriptionWidget->SetText(r.about.c_str());
}

// The viewer's "play from here" leaves a new save and a new recording: the list is read again; its order, its place and the
// chosen save stay.
void LobbyWindow::ReadSavesAgain() {
    const std::string chosen = CStrOf(currentMap);
    const int which = sortWhich, top = currentIndex;
    const uint8_t direction = sortDirection;
    replays.clear();
    GetHeaders(headersA);
    if (which != sortWhich || direction != sortDirection) {
        sortWhich = which, sortDirection = direction;
        SortMaps(which, false, false);
    }
    const int rows = int(selectionHeaders.size());
    if (!rows) return;
    int row = 0;
    for (int i = 0; i < rows; ++i)
        if (!FolderAt(i) && CStrOf(i) == chosen) row = i;
    currentIndex = std::clamp(top, 0, std::max(0, rows - lobby.visibleRows));
    fileSlider->SetState(currentIndex);
    SetCurrentMap(row, false);
}

bool LobbyWindow::WatchRow() {
    if (!ReplayOfRow(currentMap).there) return false;
    const auto watched = lw.host->WatchReplay(FolderDir("games"), CStrOf(currentMap));
    using Watched = std::remove_const_t<decltype(watched)>;
    if (watched == Watched::kClosed) return true;
    if (watched == Watched::kToLoad) lobby.replaysTab = false;
    ReadSavesAgain();
    PlaceReplayTabs();
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
    return false;
}

int LobbyWindow::ReplayMessage(Message& msg) {
    if (msg.id != kMsgWidget || msg.codeX != kEvDeselect || msg.codeY < kSavesTab || msg.codeY > kWatch) return 0;
    switch (msg.codeY) {
    case kSavesTab:
    case kReplaysTab:
        if (lobby.replaysTab == (msg.codeY == kReplaysTab)) return 1;
        lobby.replaysTab = msg.codeY == kReplaysTab;
        PlaceReplayTabs();
        SetCurrentMap(currentMap, false);  // the map's own description back
        break;
    default:
        if (!WatchRow()) return 1;
        msg.codeY = kReturnCancel;  // as "back", and from there to the main menu
        return ExitDialog(msg);
    }
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
    return 1;
}

}  // namespace h3::ui::menu
