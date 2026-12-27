#pragma once
// HD Mod's folders in the lists of the scenario, load and save windows (HD.UI.Ext.ScenarioMgr.Folders, module HD.TE;
// HD_SOD 0x010b57a0..0x010b7240, 0x010bda90, 0x010c3110, 0x010c4110, 0x010c4440). The rows of the current folder's
// sub-folders come before its files, ".." first below the root; a click or Enter opens one. Only with
// HdFoldersOn(); the original lists the root's files alone.
//
// The code is LobbyWindow's Folder* members (hd_folders.cpp); this is what lives longer than the window.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace h3::ui::menu {

struct SelectionHeader;

// Options::Hd::mapFolders with scenarioSetup: HD.TE installs the folders inside its HD.UI.Ext.ScenarioMgr branch
// (0x010ba530), so its setting .Folders alone does nothing. The day's copy of a save (0x010bc9d0) reads .Folders alone.
bool HdFoldersOn();

struct HdFolders {
    std::string current;  // 0x01119bc8: the open folder below Maps or games, "" the root, "a\b" deeper
    // Where the windows open next: kept when a game began or was loaded, for this run of the program only.
    std::string newGame;   // 0x011199a0
    std::string saves;     // 0x01119ec0
    std::map<std::string, int> rows;  // 0x020bb208: the row selected last, by folder (the roots have names of their own)
    // 0x01119bc4 and HD's file FM_Dir.s: what a folder's row holds in the load and save lists besides its name. Made once
    // a run, at the first list of any window, from the game's header and setup of that moment.
    // Ours keeps the header of that saved game, all the lists read.
    std::vector<uint8_t> saveFile;

    // 0x010b5e80: the folder after opening `name` in the current one; a name with a dot in front goes one up.
    void Open(const std::string& name);
    // 0x01119890: the open folder's path below the game's directory; root: "Maps", "games". A game goes into it from the
    // save window (0x010b7200, 0x010b6e70 at 0x4bece1) and is loaded from it (0x4bf05d).
    std::string Directory(const std::string& root) const { return current.empty() ? root : root + "\\" + current; }
    // 0x010b64d0: the row to select in a list: the one kept under the key, else the newest file, else the first row; -1
    // in an empty list.
    int Row(const std::string& key, const std::vector<SelectionHeader>& list) const;
    // 0x010b6400: a row of the list, or -1 (none selected).
    void Keep(const std::string& key, int row, size_t count);
};

// The folder of a row (0x010b5e30): its name, null for a file's row.
const char* FolderName(const SelectionHeader& row);
// The bytes of HD's FM_Dir.m, the map header its folder rows are read from: SoD, one player, nothing else set.
std::vector<uint8_t> FolderMapHeader();
// The "directory" and the file name HD reads it by; LobbyWindow::GetHeader leaves both in the setup, as HD does.
constexpr const char* kFolderRowDir = "_HD3_Data";
constexpr const char* kFolderRowMap = "FM_Dir.m";
constexpr const char* kFolderRowSave = "FM_Dir.s";

}  // namespace h3::ui::menu
