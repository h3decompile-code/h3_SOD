#include "h3/ui/menu/hd_folders.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/save/save_read.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_ids.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {
namespace {

constexpr char kMark[] = "<HD3FMDir>\\";  // the description of a folder's row: this, then the name
constexpr size_t kMarkSize = sizeof kMark - 1;
constexpr int32_t kNoCondition = 0x81;  // the victory and loss types of a folder's row: below every real one in a sort
constexpr size_t kPlayerHuman = 0xe2;  // playerData +0xe2
constexpr int kRowStep = 25;
constexpr int kNameColour = 1, kSelectedColour = 7;
constexpr uint32_t kNameAlign = 5;  // the middle of the row

template <size_t N>
void Put(std::array<char, N>& to, const std::string& text) {
    std::strncpy(to.data(), text.c_str(), N - 1);
    to[N - 1] = 0;
}

// The mark, read as HD does (__strnicmp): in any case.
bool HasMark(const char* text) {
    for (size_t i = 0; i < kMarkSize; ++i)
        if (std::tolower(uint8_t(text[i])) != std::tolower(uint8_t(kMark[i]))) return false;
    return true;
}

}  // namespace

void HdFolders::Open(const std::string& name) {
    if (!name.empty() && name[0] == '.') {
        const size_t cut = current.rfind('\\');
        current = cut == std::string::npos ? std::string() : current.substr(0, cut);
    } else {
        current = current.empty() ? name : current + "\\" + name;
    }
}

int HdFolders::Row(const std::string& key, const std::vector<SelectionHeader>& list) const {
    const int count = int(list.size());
    if (!count) return -1;
    const auto kept = rows.find(key);
    if (kept != rows.end() && kept->second >= 0 && kept->second < count) return kept->second;
    int newest = 0;
    uint64_t time = 0;
    for (int i = 0; i < count; ++i)
        if (!FolderName(list[size_t(i)]) && list[size_t(i)].fileTime > time) time = list[size_t(i)].fileTime, newest = i;
    return newest;
}

void HdFolders::Keep(const std::string& key, int row, size_t count) {
    if (row == -1 || (row >= 0 && size_t(row) < count)) rows[key] = row;
}

const char* FolderName(const SelectionHeader& row) {
    if (row.header.Version() != 0 || !HasMark(row.description.data())) return nullptr;
    return row.description.data() + kMarkSize;
}

std::vector<uint8_t> FolderMapHeader() {
    std::vector<uint8_t> b;
    const auto put = [&b](std::initializer_list<int> v) {
        for (int x : v) b.push_back(uint8_t(x));
    };
    const auto fill = [&b](size_t n, int v) { b.insert(b.end(), n, uint8_t(v)); };
    put({map::kVersionSoD, 0, 0, 0, 1});  // the version, playable
    constexpr int kSize = 6, kNoHero = 0xff, kUsual = 0xff, kEveryHero = 0xff;
    put({kSize, 0, 0, 0, 0});             // the size, one level
    constexpr size_t kUnnamed = 2 * sizeof(uint32_t) + 2;
    fill(kUnnamed, 0);                    // no name, no description, the difficulty, the heroes' level limit
    // The first seat: a human or the computer, every town (a random one), no main town, no hero.
    constexpr int kTownsLow = 0xff, kTownsHigh = 3;  // the mask of the towns
    put({1, 1, 0, 0, kTownsLow, kTownsHigh, 1, 0, 0, kNoHero, 1, 0, 0, 0, 0});
    constexpr int kOtherSeats = 7;  // nobody's: a random town, no hero
    for (int i = 0; i < kOtherSeats; ++i) put({0, 0, 0, 0, 0, 0, 1, 0, 0, kNoHero, 0, 0, 0, 0, 0});
    put({kUsual, kUsual, 0});  // the usual victory and loss, no teams
    // The heroes of the standard towns.
    constexpr size_t kRest = 512;
    constexpr int kEveryHeroButLast = 0x7f;
    constexpr size_t kBefore = 8, kAfter = 9, kNone = 2;  // bytes of the mask
    fill(kBefore, kEveryHero), put({kEveryHeroButLast}), fill(kAfter, kEveryHero), fill(kNone, 0);
    fill(kRest, 0);  // no placeholders, no changed heroes, every artifact and spell, no rumours, the heroes' settings
    return b;
}

bool HdFoldersOn() {
    const mod::Options::Hd& hd = mod::Current().hd;
    return hd.scenarioSetup && hd.mapFolders;
}

bool LobbyWindow::FoldersOn() const { return HdFoldersOn(); }

const char* LobbyWindow::FolderAt(int row) const {
    if (row < 0 || size_t(row) >= selectionHeaders.size()) return nullptr;
    return FolderName(selectionHeaders[size_t(row)]);
}

std::string LobbyWindow::FolderDir(const char* root) const {
    return FoldersOn() ? lobby.folders.Directory(root) : root;
}

// 0x010b6990 at getHeaders' chdir (0x582e7b): the open folder is left when it is gone from this list's root.
std::string LobbyWindow::OpenFolderDir(const char* root) {
    if (!FoldersOn()) return root;
    if (!lobby.folders.current.empty() && !lw.host->FolderExists(FolderDir(root))) lobby.folders.current.clear();
    return FolderDir(root);
}

// 0x010b57a0 with the LoHook 0x582fea (0x010b6e70): the rows of the folders, before the files'.
void LobbyWindow::AddFolderRows(const std::string& dir, SelectionHeader& temp, std::vector<SelectionHeader>& headers) {
    if (!FoldersOn()) return;
    HdFolders& f = lobby.folders;
    const bool saves = loadMode || saveMode;
    if (f.saveFile.empty()) MakeFolderSaveRow();
    if (randomMapMode) return;
    std::vector<std::string> names;
    if (!f.current.empty()) names.push_back("..");
    // A new game's setup holds the map's folder in 100 bytes: HD leaves out the folders whose path would not fit.
    for (const std::string& n : lw.host->FindFolders(dir))
        if (n[0] != '.' && (saves || dir.size() + n.size() < setup::kPathSize)) names.push_back(n);
    for (const std::string& n : names) {
        if (GetHeader(kFolderRowDir, saves ? kFolderRowSave : kFolderRowMap, temp) != 0) continue;
        temp.header.SetI32(hdr::kVersion, 0);
        temp.header.SetU8(hdr::kNumPlayers, 0);
        temp.header.SetU8(hdr::kMaxHumans, 0);
        temp.header.SetI32(hdr::kSize, 0);
        temp.header.SetU8(hdr::kVictory, kNoCondition);
        temp.header.SetU8(hdr::kLoss, kNoCondition);
        Put(temp.description, kMark + n);
        temp.setup[setup::kFilename] = 0;
        if (!saves) Put(temp.title, " ");
        temp.setup[setup::kFileInitialized] = 1;
        headers.push_back(temp);
    }
    if (!names.empty()) mod::NoteChange("HD.UI.Ext.ScenarioMgr.Folders");
}

// 0x010b6ce0: HD writes FM_Dir.s with the game's own save function, in the load window after it began a game on
// FM_Dir.m. Ours keeps the row in memory.
void LobbyWindow::MakeFolderSaveRow() {
    map::NewMapGame& g = lw.Game();
    if (loadMode) {
        map::MapHeader h;
        if (GetMapHeader(lw, kFolderRowDir, kFolderRowMap, 0, h) == 0) InitNewGame(lw, 1, 0, &h);
    }
    // Written and read back: a save leaves out part of the header and the handicaps.
    struct Memory final : save::SaveFile {
        std::vector<uint8_t> bytes;
        int32_t Write(const void* data, int32_t len) override {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), p, p + len);
            return len;
        }
    } file;
    save::SaveGameState s = save::NewSavedGameHeader();
    s.mapInfo = g.map.header;
    s.setupOptions = lobby.setup;
    s.isDead = lobby.playerDisabled;
    for (size_t i = 0; i < size_t(game::kPlayerCount); ++i) s.players[i].raw[kPlayerHuman] = g.players[i].human ? 1 : 0;
    if (save::SaveSavedGameHeader(file, s) != 0) return;
    lobby.folders.saveFile = std::move(file.bytes);
}

// 0x010b63b0
std::string LobbyWindow::FolderKey() const {
    if (!lobby.folders.current.empty()) return lobby.folders.current;
    return loadMode || saveMode ? ".<save root>:" : randomMapMode ? ".<generated root>:" : ".<scenario root>:";
}

int LobbyWindow::FolderRow() const { return lobby.folders.Row(FolderKey(), selectionHeaders); }
void LobbyWindow::KeepFolderRow(int row) { lobby.folders.Keep(FolderKey(), row, selectionHeaders.size()); }

// 0x010b6880 in place of highlightFile (0x58d6b0): not the last file's name but the folder's row; it ends up the last
// one in view.
bool LobbyWindow::HighlightFolderRow() {
    currentMap = FolderRow();
    if (currentMap == -1) return false;
    currentIndex = std::max(0, currentMap - lobby.visibleRows + 1);
    fileSlider->SetState(currentIndex);
    return true;
}

// 0x010b66e0 after setCurrentMap (0x5857d0): the Begin / Load / Save button is off on a folder.
void LobbyWindow::FolderRowSelected() {
    if (randomMapMode) return;
    if (currentMap >= 0 && currentMap < int(selectionHeaders.size()) && (!lobby.remoteOn || IsHost()))
        if (Widget* begin = GetWidget(kLobbyBegin)) {
            begin->Enable(!FolderAt(currentMap));
            begin->Draw();
            ui.wm->UpdateScreen(x + begin->x, y + begin->y, begin->width, begin->height);  // 0x010cb6b0
        }
    KeepFolderRow(currentMap);
}

// 0x010b6010 after update (0x584820; ours before its UpdateScreen, see Update): the folders' rows, each over a strip of the list's background.
void LobbyWindow::DrawFolderRows() {
    if (!receivedMaps || !inScenarioOptions) return;
    const int rows = std::min(lobby.visibleRows, int(selectionHeaders.size()));
    bool any = false;
    for (int i = 0; i < rows; ++i) any |= FolderAt(currentIndex + i) != nullptr;
    if (!any) return;
    // HD's own pictures, from its Common folder.
    const auto picture = [&](const char* name) {
        return ui.res && res::HasPcx8(*ui.res, name) ? ui.GetBitmap816(name) : nullptr;
    };
    res::Pcx8Resource* const ground = picture("FM_DirBk.pcx");
    res::Pcx8Resource* const icon = picture("FM_Dir.pcx");
    constexpr int kGroundWidth = 0x160;
    const int width = ground ? ground->pcx.width : kGroundWidth;
    for (int i = 0; i < rows; ++i) {
        const char* const name = FolderAt(currentIndex + i);
        if (!name) continue;
        const int at = y + i * kRowStep;
        constexpr int last = 17;
        constexpr int kGroundX = 23, kIconX = 33, kIconY = 128, kNameX = 57, kFirstY = 121, kRowY = 122, kTallRow = kRowStep + 1;
        if (ground) {
            const int top = i == 0 ? 0 : (i - 1) * kRowStep + kTallRow;
            DrawPcx8(ground->pcx, 0, top, width, i == 0 || i == last ? kTallRow : kRowStep, ui.Screen(), x + kGroundX,
                     at + (i == 0 ? kFirstY : kRowY), true);
        }
        if (icon) DrawPcx8(icon->pcx, 0, 0, icon->pcx.width, icon->pcx.height, ui.Screen(), x + kIconX, at + kIconY, true);
        // As HD: the row in view, not the row of the list, is compared with the selected one.
        if (!smallFont) continue;
        smallFont->SetSignedIndex(ui.signedFontIndex);
        bool hung = false, notReproduced = false;
        smallFont->DrawBoundedString(name, ui.Screen().Text(), x + kNameX, at + kRowY, width - kIconX, kTallRow,
                                     i == currentMap ? kSelectedColour : kNameColour, kNameAlign, -1, &hung, &notReproduced);
        if (hung || notReproduced) ++ui.textNotReproduced;
    }
    ui.Dispose(ground);
    ui.Dispose(icon);
}

// 0x010c4110
void LobbyWindow::OpenFolder(const std::string& name) {
    if (newPlayerUpdateMan && newPlayerUpdateMan->IsSendingHeaders()) return;  // 0x010c40a0
    SendHdNewList();
    lobby.folders.Open(name);
    GetHeaders(headersA);
    scenarioOptionsStarted = true;
    HighlightFolderRow();
    const std::string mapName = lobby.mapFileName, saveName = lobby.newGameFileName;
    SetCurrentMap(FolderRow(), false);
    lobby.mapFileName = mapName, lobby.newGameFileName = saveName;
    if (lobby.remoteOn && !saveMode && newPlayerUpdateMan)
        for (const LobbyPlayer& p : humanPlayers)
            if (p.dpid && p.dpid != lobby.thisDpid) newPlayerUpdateMan->NewPlayer(p.dpid);  // the new list to everyone
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
}

// The other window's part of 0x010c3110, folders or not: Begin with no file selected (an emptied list) or with a folder
// only goes grey; the original says that there are no maps.
bool LobbyWindow::BeginWithoutFile(const Message& msg) {
    if (lobby.remoteOn && !IsHost() && !saveMode) return false;
    const bool selected = currentMap >= 0 && currentMap < int(selectionHeaders.size());
    // (HD looks at the code alone, whatever the message.)
    if (msg.codeX == kEvDeselect && msg.codeY == kLobbyBegin && (selected ? FolderAt(currentMap) != nullptr : !saveMode)) {
        if (Widget* begin = GetWidget(kLobbyBegin)) {
            begin->Enable(false);
            begin->Draw();
            ui.wm->UpdateScreen(0, 0, kScreenWidth, kScreenHeight);
        }
        return true;
    }
    return false;
}

// The folders' part of 0x010c3110, before windowHandler (0x587fd0). true: the message is done with.
bool LobbyWindow::FolderMessage(const Message& msg) {
    if (lobby.remoteOn && !IsHost() && !saveMode) return false;
    const int count = int(selectionHeaders.size());
    const bool selected = currentMap >= 0 && currentMap < count;
    if (msg.id == kMsgKeyDown && msg.codeX == kKeyEnter && selected)
        if (const char* folder = FolderAt(currentMap)) {
            OpenFolder(std::string(folder));
            return true;
        }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY >= kLobbyFileRowFirst && msg.codeY <= kLobbyFileRowLast &&
        msg.codeY - kLobbyFileRowFirst < std::min(lobby.visibleRows, count))
        if (const char* folder = FolderAt(currentIndex + msg.codeY - kLobbyFileRowFirst)) {
            KeepFolderRow(currentMap);
            OpenFolder(std::string(folder));
            return true;
        }
    return false;
}

// The other window's part of 0x010c3110, folders or not: the right button on a file's row shows its whole name.
bool LobbyWindow::FileNameMessage(const Message& msg) {
    if (msg.id != kMsgWidget || msg.codeX != kEvRightSelect || msg.codeY < kLobbyFileRowFirst || msg.codeY > kLobbyFileRowLast)
        return false;
    const int inView = msg.codeY - kLobbyFileRowFirst;
    if (inView >= std::min(lobby.visibleRows, int(selectionHeaders.size()))) return true;
    const int row = currentIndex + inView;
    if (row < 0 || size_t(row) >= selectionHeaders.size() || FolderAt(row)) return true;
    screens::NormalDialogArgs a;
    a.text = GetMapName(row);
    if (!loadMode && !saveMode) {
        const char* file = reinterpret_cast<const char*>(selectionHeaders[size_t(row)].setup.data() + setup::kFilename);
        a.text += std::string("\r\n\r\n{") + file + "}";
    }
    constexpr int kPopup = 4;
    a.type = kPopup;
    lw.Screens().host->NormalDialog(a);
    mod::NoteChange("HD.UI.Ext.ScenarioMgr: a file's name");
    return true;
}

// 0x010c4440 after onBeginGame (0x58bfb0). A save does not come this way: HD keeps no folder for it.
void LobbyWindow::RememberFolder() {
    HdFolders& f = lobby.folders;
    if (!FoldersOn()) return;
    if (loadMode) f.saves = f.current;
    else if (!randomMapSelected && !randomMapMode) f.newGame = f.current;
}

}  // namespace h3::ui::menu
