#pragma once
// HD's folders in the lists of maps and saves (h3/ui/menu/hd_folders.h) under the lobby's cases (diff_main_menu.cpp,
// LobbyCases): what a run over a game directory with folders of its own needs. Set by hd_diff_folders.cpp for a scope.
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "h3/ui/menu/hd_folders.h"
#include "h3/ui/menu/hd_random_map.h"

namespace scrstand {
class Screens;
}

namespace lobbyfolders {

struct Run {
    std::string root;  // the game directory: maps, games, random_maps
    h3::ui::menu::HdFolders ours;  // kept from one window to the next, as the program does
    std::function<void()> begin;   // before the first window: the image's side forgets everything
    std::function<std::string()> directory;                              // the image's open folder: "games\\a"
    std::function<std::string(const h3::ui::menu::HdFolders&)> compare;  // after both windows, "" when equal
    // What the cases did, so that a run that never opened a folder fails.
    int opened = 0, begun = 0;
};
inline Run* active = nullptr;

}  // namespace lobbyfolders

// HD's part of the random map's page (h3/ui/menu/hd_random_map.h) under the same cases. Set by hd_diff_random_map.cpp.
namespace lobbysetup {

struct Run {
    std::string root;                      // the game directory
    h3::ui::menu::HdScenarioSetup ours;    // kept from one window to the next, as the program does
    std::vector<std::string> templates;    // the folders of _HD3_Data\\Templates
    std::string templateRoot;              // that folder
    std::vector<int32_t> settings;         // our settings file
    std::function<std::string(const h3::ui::menu::HdScenarioSetup&)> compare;  // after both windows, "" when equal
    // The recorded generator writes a map after all: a copy of the first one, under the name it was given. Taken away
    // when the side's window is closed.
    void Generate(const std::string& path) {
        const std::string name = path.substr(path.find_last_of('\\') + 1);
        made.push_back(root + "\\random_maps\\" + name);
        CopyFileA((root + "\\generated.h3m").c_str(), made.back().c_str(), FALSE);
        ++generated;
    }
    void EndSide() {
        for (const std::string& f : made) DeleteFileA(f.c_str());
        made.clear();
    }
    std::function<std::string()> fileName;  // the name HD gave to the map
    std::function<std::string()> saveFolder;  // under games, where HD puts "GAME_BEGIN"
    std::function<std::string(const std::string& title, const std::string& own)> folderOf;  // ours
    time_t when = 0;
    std::vector<std::string> made;
    int generated = 0;
};
inline Run* active = nullptr;
inline h3::ui::menu::HdSeatChoices seats;  // of the process, as wzx_HW keeps them

}  // namespace lobbysetup

// diff_main_menu.cpp; the focus bits of the folders' script and of the random map's page.
constexpr int kLobbyFocusFolders = 1 << 27, kLobbyFocusSetup = 1 << 28;
std::string LobbyTestRoot();  // the lobby cases' own game directory ("" without the game's maps)
void LobbyCases(scrstand::Screens& s, uint32_t seedBase, int count, bool randomMap, bool loadMode, bool hotSeat, int netMode,
                bool saveMode, int focus);
