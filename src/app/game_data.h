#pragma once
// What h3_game loads before the main menu: earlySetup end to end (h3/game/startup.h: the preferences, the archives,
// the 57-step data chain, the object templates, the AI's teams and artifact effects, the command line, the video and
// sound directories, initVars), oldmain's palettes, and the constant tables the ported subsystems read from the exe's
// data sections (the exe is only read as a file, never run; h3/res/exe_image.h).
//
// The exe: the GOG reference (H3_GOG_EXE) when present - its tables are found through the ENG->GOG address map
// (h3/res/build_map.h) -, else the English exe HD Mod keeps in the game folder (_HD3_Data\Heroes3.exe, the ENG HD
// layout the tables are written in).
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "h3/adv/puzzle.h"
#include "h3/game/town_past.h"
#include "h3/combat/attack.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/startup.h"
#include "h3/game/town_state.h"
#include "h3/res/build_map.h"
#include "h3/res/exe_image.h"
#include "h3/res/loader.h"

namespace app {

// The registry and the desktop of earlySetup. The registry is ours (in memory, h3_game keeps its values in the
// [Preferences] section of h3_game.ini): the game never writes the installed game's registry key; the first run gets
// the defaults (setGameDefaults).
class StartupHost : public h3::game::EarlySetupHost {
public:
    explicit StartupHost(std::string gameDir) : gameDir_(std::move(gameDir)) {}
    long RegCreateKey(const char* subKey, uint32_t* key) override;
    long RegOpenKeyEx(const char* subKey, uint32_t options, uint32_t access, uint32_t* key) override;
    long RegQueryValueEx(uint32_t key, const char* name, uint32_t* type, void* data, uint32_t* size) override;
    long RegSetValueEx(uint32_t key, const char* name, uint32_t type, const void* data, uint32_t size) override;
    long RegCloseKey(uint32_t key) override;
    void GetCwd(char* buf, int size) override;
    uint32_t TimeMs() override;
    bool DesktopDeviceCaps(int32_t* bitsPerPixel, int32_t* width, int32_t* height) override;
    std::string FullPath(const char* path) override;
    void InitMainClasses() override {}
    // LoadMenuA(g_instance, id): `loadMenu` (h3_game: the exe's menu resource), else the id itself (a test's handle).
    uint32_t LoadMenu(int id) override { return loadMenu ? loadMenu(id) : uint32_t(id); }
    std::function<uint32_t(int id)> loadMenu;
    // The end-to-end test's machine: its clock and a fixed desktop instead of timeGetTime and the screen's caps.
    std::function<uint32_t()> clock;
    bool fixedDesktop = false;
    int32_t desktopBits = 32, desktopWidth = 1920, desktopHeight = 1080;
    // A value present in the registry before the start (the key then exists).
    void PresetValue(const char* name, uint32_t type, const std::vector<uint8_t>& data) {
        uint32_t key = 0;
        RegCreateKey("", &key);
        RegSetValueEx(key, name, type, data.data(), uint32_t(data.size()));
        changed_ = false;
    }
    // The numbers and the player's name as an ini's keys and values; the values taken from them.
    std::vector<std::pair<std::string, std::string>> IniValues() const;
    void PresetIniValues(const std::vector<std::pair<std::string, std::string>>& values);
    // After the key is closed with a value changed.
    std::function<void()> written;

private:
    struct Value {
        std::string name;
        uint32_t type = 0;
        std::vector<uint8_t> data;
    };
    std::string gameDir_;
    bool keyExists_ = false;
    bool changed_ = false;
    std::vector<Value> values_;
};

struct GameData {
    std::string gameDir;  // H3_ORIGINAL_DIR (read only)
    std::string exePath;
    bool gog = false;     // the exe is the GOG reference (tables through the address map)
    h3::res::ExeImage exe;
    // QR-F-5 / TH-Q1: the town tables' .data past their rows (a hacked town type 9..127) read from `exe`.
    std::unique_ptr<h3::game::ScopedTownPastTables> townPast;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext rc;
    // HD Mod's loose files of the game folder (_HD3_Data\Common; no such folder: empty), used while
    // Options::Hd::commonFiles is on (h3/res/overlay.h).
    h3::res::FileOverlay overlay;
    // Its folders Fix.Cosmetic (Options::Hd::cosmetic) and Rus.Fonts (a Russian game; set before Load).
    h3::res::FileOverlay cosmeticFiles, russianFonts;
    bool russian = false;
    // The HD packs in use (h3/mod/hd_packs.h ActiveHdPacks, the loading order; set before Load) and their loose files.
    std::vector<std::string> packFolders;
    h3::res::FileOverlay packFiles;
    // Those whose archives are opened (HdPackUse::archives).
    std::vector<std::string> packArchiveFolders;
    h3::game::EarlySetupState early;
    h3::Random rng;  // the CRT rand of earlySetup (the game's RNG takes over at newMap)

    h3::game::HeroConstants heroConstants;
    h3::game::HeroLevelConstants levelConstants;
    h3::game::TownConstants townConstants;
    h3::combat::CombatConstants combatConstants;
    h3::combat::AttackConstants attackConstants;
    h3::combat::BuildingMasks buildingMasks;
    h3::game::HeroTables heroTables;
    std::vector<uint8_t> creatureWindow;  // heroTables.creatureWindow
    std::vector<uint8_t> creatureWindowBelow;  // heroTables.creatureWindowBelow
    h3::adv::PuzzleTables puzzles;

    // oldmain: g_systemPalette (game.pal), g_playerPalette and g_playerPalette24 (Players.pal).
    h3::res::Palette16 systemPalette{};
    h3::res::Palette16 playerPalette{};
    h3::res::Palette888 playerPalette24{};

    std::vector<std::string> general;  // genrltxt.txt
    std::string error;

    // ENG HD addresses of a table struct for the exe in use (h3/res/build_map.h for GOG); false: an address unknown.
    template <class T>
    bool Layout(T& t) const {
        static_assert(std::is_trivially_copyable<T>::value && sizeof(T) % 4 == 0, "a struct of addresses");
        if (!gog) return true;
        uint32_t w[sizeof(T) / 4];
        std::memcpy(w, &t, sizeof w);
        for (uint32_t& v : w) {
            if (!v) continue;
            const std::optional<uint32_t> g = h3::res::GogFromEng(v);
            if (!g) return false;
            v = *g;
        }
        std::memcpy(&t, w, sizeof w);
        return true;
    }
    uint32_t Address(uint32_t eng) const;

    bool Load(const std::string& dir, const std::string& exe, const char* commandLine, StartupHost& host);
};

}  // namespace app
