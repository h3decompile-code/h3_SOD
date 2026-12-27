// HD's folders in the lists of the scenario, load and save windows (HD.UI.Ext.ScenarioMgr.Folders; h3/ui/menu/hd_folders.h)
// against HD Mod's own code on the HD stand (re/notes/hd_mod.md "Folders").
//   HdFolders_Names      the open folder's path, a row's folder, the row selected in a list: HD's functions against ours.
//   HdFolders_SaveAndLoad  where a game is saved from the save window and loaded from; HdFolders_HotSeatDay: the name the
//                        save window offers in a hot seat game (HW_SOD).
//   HdFolders_Header     HD's FM_Dir.m against the header ours reads its folders' rows from.
//   HdFolders_OwnFolder  the folder a window opens in: the last one, or that of the running map for the save window.
//   HdPicture_Folders*   the three windows over a game directory with folders of its own: random clicks and keys, every
//                        picture, the chosen file and folder, what the next window opens with (run by themselves).
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "rng_trace.h"
#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_picture.h"
#include "difftest/hd_stand.h"
#include "difftest/lobby_folders.h"
#include "difftest/screen_stand.h"
#include "h3/map/h3m_io.h"
#include "h3/ui/menu/hd_random_map.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

namespace {

namespace fs = std::filesystem;
using h3::ui::menu::HdFolders;
using h3::ui::menu::SelectionHeader;

// HD_SOD.dll's functions and globals (offsets from its base).
constexpr uint32_t kOpen = 0xb5e80, kRowFolder = 0xb5e30, kKeep = 0xb6400, kRowToSelect = 0xb64d0;
constexpr uint32_t kCurrent = 0x119bc8, kNewGame = 0x1199a0, kSaves = 0x119ec0, kDirectory = 0x119890, kRowSaveMade = 0x119bc4;
constexpr uint32_t kWindowEng = 0x69fc44;  // g_singleSelectionWindow
constexpr size_t kRowSize = 0xca4, kRowDescription = 0x5c9, kRowTime = 0x6f8, kLoadMode = 0x64, kRandomMaps = 0x66,
                 kRowsBegin = 0x1054, kRowsEnd = 0x1058;

uint8_t* Hd(uint32_t rva) { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")) + rva; }
char* Text(uint32_t rva) { return reinterpret_cast<char*>(Hd(rva)); }
void KeepRow(const char* key, int row) { reinterpret_cast<void(__stdcall*)(const char*, int)>(Hd(kKeep))(key, row); }

// A window of the image that holds a list and its modes only, as HD's functions read it.
class FakeWindow {
public:
    FakeWindow() : saved_(At()) { At() = uint32_t(uintptr_t(window)); }
    ~FakeWindow() { At() = saved_; }
    void Rows(std::vector<uint8_t>& rows) {
        const uint32_t begin = uint32_t(uintptr_t(rows.data())), end = begin + uint32_t(rows.size());
        std::memcpy(window + kRowsBegin, &begin, 4);
        std::memcpy(window + kRowsEnd, &end, 4);
    }
    uint8_t window[0x2000] = {};

private:
    static uint32_t& At() { return *reinterpret_cast<uint32_t*>(uintptr_t(kWindowEng)); }
    uint32_t saved_;
};

// Folders with Cyrillic and spaces (in the ANSI code page), an empty one, one in another, a hidden one HD leaves out.
const char* const kNames[] = {"Second folder", "\xca\xe0\xf0\xf2\xfb \xe4\xf0\xf3\xe3\xe0", "Empty one", ".hidden"};
const char* const kInside = "\xc5\xf9\xb8 \xe3\xeb\xf3\xe1\xe6\xe5";

// The game directory of the windows' tests, and HD's variables turned to it.
class GameDirectory {
public:
    explicit GameDirectory(int rootFiles) {
        const std::string from = LobbyTestRoot();
        if (from.empty()) return;
        std::error_code ec;
        const fs::path root = fs::temp_directory_path(ec) / ("h3_hdstand_folders_" + std::to_string(GetCurrentProcessId()));
        fs::remove_all(root, ec);
        fs::create_directories(root / "random_maps", ec);
        Fill(fs::path(from) / "maps", root / "maps", ".h3m", rootFiles);
        Fill(fs::path(from) / "games", root / "games", "", rootFiles);
        // The folders' template files: HD reads them below its game directory and writes one of them.
        const fs::path hd = fs::path(hd::HdDir()) / "_HD3_Data";
        fs::create_directories(root / "_HD3_Data", ec);
        for (const char* name : {"FM_Dir.m", "FM_Dir.s"}) fs::copy_file(hd / name, root / "_HD3_Data" / name, ec);
        run.root = game_ = root.string();
        data_ = (root / "_HD3_Data").string();
        for (const auto& [name, value] : {std::pair{"HD.Dir.Game", game_.c_str()}, std::pair{"HD.Dir", data_.c_str()}}) {
            int32_t* at = hdopt::HdVariable(name);
            saved_.push_back({at, *at});
            *at = int32_t(uintptr_t(value));
        }
        // The scenario window's settings between runs (UI.Ext.ScenarioMgr.Settings): HD's ini object turned to a copy of
        // its file without that row, read again before each case, so every window opens as in a first run, as ours does here.
        uint8_t* ini = Ini();
        std::memcpy(savedIni_, ini + kIniName, sizeof savedIni_);
        std::ifstream settings(std::string(reinterpret_cast<char*>(ini + kIniFolder)) + "\\" + reinterpret_cast<char*>(ini + kIniName), std::ios::binary);
        for (std::string line; std::getline(settings, line);)
            if (line.find("<UI.Ext.ScenarioMgr.Settings>") == std::string::npos) settings_ += line + "\n";
        std::strcpy(reinterpret_cast<char*>(ini + kIniName), "settings.ini");
        std::strcpy(reinterpret_cast<char*>(ini + kIniFolder), game_.c_str());
        iniTurned_ = true;
        run.begin = [this] {
            std::ofstream(game_ + "\\settings.ini", std::ios::binary) << settings_;
            reinterpret_cast<void(__stdcall*)()>(Hd(kLoadSettings))();
            Text(kCurrent)[0] = Text(kNewGame)[0] = 0;
            std::strcpy(Text(kSaves), savesIn.c_str());
            run.ours.saves = savesIn;
            *reinterpret_cast<int32_t*>(Hd(kRowSaveMade)) = 0;
            FakeWindow window;  // (HD asks the open window for its rows even here)
            // No row kept (-1) in any list: the map itself has no function to clear it.
            for (const char* key : {".<save root>:", ".<generated root>:", ".<scenario root>:"}) KeepRow(key, -1);
            for (const char* name : kNames) {
                KeepRow(name, -1);
                KeepRow((std::string(name) + "\\" + kInside).c_str(), -1);
            }
        };
        run.directory = [] { return std::string(Text(kDirectory)); };
        run.compare = [this](const HdFolders& ours) {
            for (const auto& [name, rva, mine] : {std::tuple{"open folder", kCurrent, ours.current}, std::tuple{"new game's folder", kNewGame, ours.newGame},
                                                  std::tuple{"saves' folder", kSaves, ours.saves}})
                if (mine != Text(rva)) return std::string(name) + " '" + Text(rva) + "' vs '" + mine + "'";
            run.opened += !ours.current.empty();
            return std::string();
        };
        lobbyfolders::active = &run;
    }
    ~GameDirectory() {
        lobbyfolders::active = nullptr;
        for (const auto& [at, value] : saved_) *at = value;
        if (iniTurned_) {
            std::memcpy(Ini() + kIniName, savedIni_, sizeof savedIni_);
            reinterpret_cast<void(__stdcall*)()>(Hd(kLoadSettings))();
        }
        std::error_code ec;
        if (!run.root.empty()) fs::remove_all(run.root, ec);
    }
    lobbyfolders::Run run;
    std::string savesIn;  // where the first window for saves opens

private:
    // HD's ini object: the file's name and its folder (hd_diff_random_map.cpp).
    static constexpr uint32_t kIni = 0x119ab4, kLoadSettings = 0xb1b90;
    static constexpr size_t kIniName = 0xc, kIniFolder = 0x110, kIniEnd = 0x214;
    static uint8_t* Ini() { return *reinterpret_cast<uint8_t**>(Hd(kIni)); }
    uint8_t savedIni_[kIniEnd - kIniName] = {};
    bool iniTurned_ = false;
    std::string settings_;
    // rootFiles files in the root, four in two folders, three in one inside a folder, one folder empty.
    static void Fill(const fs::path& from, const fs::path& to, const char* extension, int rootFiles) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(from, ec))
            if (e.is_regular_file() && (!*extension || e.path().extension() == extension)) files.push_back(e.path());
        std::sort(files.begin(), files.end());
        size_t at = 0;
        const auto put = [&](const fs::path& dir, int count) {
            fs::create_directories(dir, ec);
            for (; count > 0 && at < files.size(); --count, ++at) fs::copy_file(files[at], dir / files[at].filename(), ec);
        };
        put(to, rootFiles);
        for (const char* name : {kNames[0], kNames[1]}) put(to / name, 4);
        put(to / kNames[1] / kInside, 3);
        put(to / kNames[2], 0);
        put(to / kNames[3], 1);
    }
    std::string game_, data_;
    std::vector<std::pair<int32_t*, int32_t>> saved_;
};

void Windows(const char* name, hdpicture::Mods mods, uint32_t seed, bool load, bool save, int rootFiles = 8, const char* savesIn = "") {
    hdpicture::Stage::Setup setup;
    // As HD ships: the folders are part of the scenario window (HD.UI.Ext.ScenarioMgr), alone they are off.
    setup.folders = setup.scenario = true;
    setup.without = "wzx_HW";
    hdpicture::Stage stage(name, mods, setup);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    if (rngtrace::Install()) std::printf("  [rng] trace on\n");  // H3_RNG_TRACE=1
    GameDirectory game(rootFiles);
    if (game.run.root.empty()) SKIP("no maps");
    game.savesIn = savesIn;
    scrstand::Screens s;
    if (!s.Ok()) SKIP("game data only");
    LobbyCases(s, seed, test::Full() ? 120 : 24, false, load, false, 0, save, kLobbyFocusFolders);
    stage.Print();
    std::printf("  %d windows ended in a folder\n", game.run.opened);
    CHECK(stage.Compared() > 0);
    CHECK(game.run.opened > 0);
}

}  // namespace

TEST(HdFolders_Names) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("HD_SOD.dll not loaded");
    std::mt19937 r(5101);
    int bad = 0;
    char* const current = Text(kCurrent);
    HdFolders f;
    current[0] = 0;
    for (int i = 0; i < 4000 && bad < 5; ++i) {
        const char* name = r() % 2 || f.current.size() > 150 ? ".." : r() % 4 ? kNames[r() % 3] : kInside;
        reinterpret_cast<void(__stdcall*)(const char*)>(Hd(kOpen))(name);
        f.Open(name);
        if (f.current != current) std::printf("  open %s: HD '%s', ours '%s'\n", name, current, f.current.c_str()), ++bad;
    }
    current[0] = 0;

    FakeWindow w;
    int folders = 0;
    for (int c = 0; c < 400 && bad < 5; ++c) {
        const int n = int(r() % 12);
        std::vector<uint8_t> image(size_t(n) * kRowSize);
        std::vector<SelectionHeader> ours(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            uint8_t* row = image.data() + size_t(i) * kRowSize;
            const int32_t version = r() % 3 ? 0 : 0x1c;
            static const char* const kTexts[] = {"<HD3FMDir>\\..", "<hd3fmdir>\\A b", "<HD3FMDir>", "", "A map"};
            const char* text = kTexts[r() % 5];
            const uint64_t time = r() % 4 ? uint64_t(r()) << (r() % 33) : 0;
            std::memcpy(row, &version, 4);
            std::strcpy(reinterpret_cast<char*>(row + kRowDescription), text);
            std::memcpy(row + kRowTime, &time, 8);
            SelectionHeader& o = ours[size_t(i)];
            o.header.SetI32(0, version);
            std::strcpy(o.description.data(), text);
            o.fileTime = time;
            const char* hd = reinterpret_cast<const char*(__stdcall*)(const uint8_t*)>(Hd(kRowFolder))(row);
            const char* mine = h3::ui::menu::FolderName(o);
            folders += hd != nullptr;
            if (!hd != !mine || (hd && std::strcmp(hd, mine) != 0)) std::printf("  row '%s': HD %s, ours %s\n", text, hd ? hd : "-", mine ? mine : "-"), ++bad;
        }
        w.Rows(image);
        std::memset(w.window + kLoadMode, 0, 3);
        const int mode = int(r() % 3);
        if (mode) w.window[mode == 1 ? kLoadMode + r() % 2 : kRandomMaps] = 1;
        const std::string root = mode == 0 ? ".<scenario root>:" : mode == 1 ? ".<save root>:" : ".<generated root>:";
        const std::string folder = r() % 2 ? "" : kNames[r() % 3];
        const std::string key = folder.empty() ? root : folder;
        if (r() % 2) {
            const int row = int(r() % 16) - 3;
            KeepRow(folder.c_str(), row);
            f.Keep(key, row, ours.size());
        }
        const int hd = reinterpret_cast<int(__stdcall*)(const char*)>(Hd(kRowToSelect))(folder.c_str());
        const int mine = f.Row(key, ours);
        if (hd != mine) std::printf("  '%s', %d rows: HD row %d, ours %d\n", key.c_str(), n, hd, mine), ++bad;
    }
    std::printf("  %d folder rows\n", folders);
    CHECK(folders > 100);
    CHECK_EQ(bad, 0);
}

// The same text from the mod and from ours.
void Same(int line, const std::string& theirs, const std::string& ours) {
    if (theirs != ours) test::Fail(__FILE__, line, "'" + theirs + "' vs '" + ours + "'");
}

// A hook object as the patcher gives it to a handler: the functions of its table the handlers call.
struct FakeHook {
    void** vtable;
    std::array<void*, 16> table{};
    FakeHook() : vtable(table.data()) {}
    static constexpr size_t kAddress = 0, kNext = 0x2c / 4, kReturnAddress = 0x34 / 4;
};

TEST(HdFolders_SaveAndLoad) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kChdir = 0xb6990, kSaveFromWindow = 0xb7200, kSites = 0xb6e70, kFullPath = 0x119ab8;
    constexpr uint32_t kSaveSite = 0x4bece1, kLoadSite = 0x4bf05d;  // game::saveGame's and game::loadGame's directory
    GameDirectory game(4);
    if (game.run.root.empty()) SKIP("no maps");
    // The game loads from the same string: HD's patch over loadGame's operand.
    CHECK_EQ(*reinterpret_cast<const uint32_t*>(uintptr_t(kLoadSite)), uint32_t(uintptr_t(Hd(kFullPath))));

    calltrap::Traps traps;
    using calltrap::Call;
    using calltrap::Conv;
    FakeWindow window;
    // The hook at saveGame's push of its directory, asked while the save runs and after it.
    FakeHook site;
    site.table[FakeHook::kAddress] = traps.Thunk(1, Conv::Callee, [](const Call&) { return kSaveSite; });
    const auto directory = [&site]() -> std::string {
        std::array<uint32_t, 16> stack{}, context{};
        constexpr size_t kEsp = 0x10 / 4, kTop = 8;
        const uint32_t top = uint32_t(uintptr_t(&stack[kTop]));
        context[kEsp] = top;
        reinterpret_cast<int(__stdcall*)(void*, void*)>(Hd(kSites))(&site, context.data());
        return context[kEsp] == top - 4 ? reinterpret_cast<const char*>(uintptr_t(stack[kTop - 1])) : "(the game's own)";
    };
    std::string during;
    FakeHook save;
    void* const saveGame = traps.Thunk(5, Conv::Callee, [&](const Call&) { return during = directory(), 1u; });
    save.table[FakeHook::kNext] = traps.Thunk(1, Conv::Callee, [saveGame](const Call&) { return uint32_t(uintptr_t(saveGame)); });
    // getHeaders' chdir, where HD makes the paths of the folder.
    constexpr uint32_t kHeadersChdir = 0x582e7b;
    FakeHook chdir;
    void* const entered = traps.Thunk(1, Conv::Cdecl, [](const Call&) { return 0u; });
    chdir.table[FakeHook::kNext] = traps.Thunk(1, Conv::Callee, [entered](const Call&) { return uint32_t(uintptr_t(entered)); });
    chdir.table[FakeHook::kReturnAddress] = traps.Thunk(1, Conv::Callee, [](const Call&) { return kHeadersChdir; });

    HdFolders ours;
    int below = 0;
    for (const std::string& folder : {std::string(), std::string(kNames[0]), std::string(kNames[1]) + "\\" + kInside, std::string(kNames[2]),
                                      std::string("gone")}) {
        std::strcpy(Text(kCurrent), folder.c_str());
        window.window[kLoadMode] = 1;
        reinterpret_cast<int(__cdecl*)(void*, const char*)>(Hd(kChdir))(&chdir, "games");
        ours.current = folder == "gone" ? "" : folder;  // LobbyWindow::OpenFolderDir leaves a folder that is not there
        Same(__LINE__, Text(kCurrent), ours.current);
        during.clear();
        reinterpret_cast<int(__stdcall*)(void*, void*, const char*, int, int, int, int)>(Hd(kSaveFromWindow))(&save, nullptr, "a.GM1", 1, 0, 1, 0);
        const std::string mine = game.run.root + "\\" + ours.Directory("games") + "\\";
        std::printf("  '%s'\n", ours.Directory("games").c_str());
        Same(__LINE__, during, mine);
        Same(__LINE__, Text(kFullPath), mine);
        Same(__LINE__, directory(), "(the game's own)");  // any other save: "games"
        below += !ours.current.empty();
    }
    Text(kCurrent)[0] = 0;
    CHECK_EQ(below, 3);
}

// The folder a window opens in: HD's hook on the scenario window's constructor (0x579ce0), read when it calls the
// original's constructor and left there by an exception: the rest makes widgets in a window the test does not have.
TEST(HdFolders_OwnFolder) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kConstructor = 0xbda90, kGamePtr = 0x699538;
    constexpr size_t kGameSize = 0x4e800, kTitle = 0x1fb40;
    enum : int { kNew, kLoad, kSave, kModes };
    GameDirectory directory(1);
    if (directory.run.root.empty()) SKIP("no maps");
    char before[MAX_PATH];
    GetCurrentDirectoryA(sizeof before, before);
    SetCurrentDirectoryA(directory.run.root.c_str());
    int32_t &folders = *hdopt::HdVariable("HD.UI.Ext.ScenarioMgr.Folders"), &saver = *hdopt::HdVariable("HD.Misc.TournamentSaver");
    uint32_t& gamePtr = *reinterpret_cast<uint32_t*>(uintptr_t(kGamePtr));
    const int32_t keptFolders = folders, keptSaver = saver;
    const uint32_t keptGame = gamePtr;
    std::vector<uint8_t> game(kGameSize, 0);
    gamePtr = uint32_t(uintptr_t(game.data()));
    folders = 1;
    int own = 0;
    {
        struct Reached {};
        calltrap::Traps traps;
        FakeHook hook;
        void* const original = traps.Thunk(1, calltrap::Conv::Callee, [](const calltrap::Call&) -> uint32_t { throw Reached(); });
        hook.table[FakeHook::kNext] =
            traps.Thunk(1, calltrap::Conv::Callee, [original](const calltrap::Call&) { return uint32_t(uintptr_t(original)); });
        FakeWindow window;
        std::strcpy(Text(kNewGame), kNames[0]);
        std::strcpy(Text(kSaves), kNames[1]);
        for (const char* title : {"", "Hatchet Axe and Saw", "A/B: \"C\"?", "\xcc\xee\xff \xea\xe0\xf0\xf2\xe0"})
            for (const int on : {0, 1})
                for (int mode = kNew; mode < kModes; ++mode) {
                    const uint32_t text = *title ? uint32_t(uintptr_t(title)) : 0;  // an empty string of the original has no text
                    std::memcpy(&game[kTitle], &text, sizeof text);
                    saver = on;
                    try {
                        reinterpret_cast<int(__stdcall*)(void*, void*, int)>(Hd(kConstructor))(&hook, window.window, mode);
                    } catch (const Reached&) {
                    }
                    std::string mine = mode == kNew ? kNames[0] : kNames[1];
                    if (mode == kSave && on && *title) mine = h3::ui::menu::HdTitleInPath(title, true, "", {}), ++own;
                    Same(__LINE__, Text(kCurrent), mine);
                    CHECK(mode != kSave || !on || fs::is_directory(fs::path(directory.run.root) / "games" / Text(kCurrent)));
                }
    }
    CHECK_EQ(own, 3);
    Text(kCurrent)[0] = Text(kNewGame)[0] = Text(kSaves)[0] = 0;
    folders = keptFolders, saver = keptSaver, gamePtr = keptGame;
    SetCurrentDirectoryA(before);
}

TEST(HdFolders_HotSeatDay) {
    using namespace h3::ui::menu;
    uint8_t* const plus = reinterpret_cast<uint8_t*>(GetModuleHandleA("HW_SOD.dll"));
    if (!plus) SKIP("HW_SOD.dll not loaded");
    constexpr uint32_t kWindowMade = 0x5610, kSaveValid = 0x5690, kSaved = 0x477d7;
    constexpr uint32_t kGetWidget = 0x5ff5b0, kGamePtr = 0x699538, kNetProtocol = 0x698a40, kHotSeat = 3;
    constexpr size_t kGameSize = 0x4e800, kDay = 0x1f63e, kWeek = 0x1f640, kMonth = 0x1f642, kSetText = 13;
    uint8_t& flag = plus[kSaved];
    uint32_t &gamePtr = *reinterpret_cast<uint32_t*>(uintptr_t(kGamePtr)), &protocol = *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol));
    const uint8_t keptFlag = flag;
    const uint32_t keptGame = gamePtr, keptProtocol = protocol;
    std::vector<uint8_t> game(kGameSize, 0);
    gamePtr = uint32_t(uintptr_t(game.data()));
    {
        calltrap::Traps traps;
        using calltrap::Call;
        using calltrap::Conv;
        std::string offered;
        std::array<void*, 16> widgetTable{};
        widgetTable[kSetText] = traps.Thunk(1, Conv::Callee, [&](const Call& c) { return offered = reinterpret_cast<const char*>(uintptr_t(c.args[0])), 0u; });
        void** widget[1] = {widgetTable.data()};
        uint32_t asked = 0;
        traps.Add(kGetWidget, 1, Conv::Callee, [&](const Call& c) { return asked = c.args[0], uint32_t(uintptr_t(widget)); });
        uint32_t valid = 0;
        FakeHook made, check;
        void* const constructor = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
        void* const saveValid = traps.Thunk(0, Conv::Callee, [&](const Call&) { return valid; });
        made.table[FakeHook::kNext] = traps.Thunk(1, Conv::Callee, [=](const Call&) { return uint32_t(uintptr_t(constructor)); });
        check.table[FakeHook::kNext] = traps.Thunk(1, Conv::Callee, [=](const Call&) { return uint32_t(uintptr_t(saveValid)); });
        std::mt19937 r(77);
        int offers = 0;
        for (int c = 0; c < 600; ++c) {
            const HdDay date{int(1 + r() % 14), int(1 + r() % 4), int(1 + r() % 7)};
            const auto put = [&game](size_t at, int v) { *reinterpret_cast<uint16_t*>(game.data() + at) = uint16_t(v); };
            put(kMonth, date.month), put(kWeek, date.week), put(kDay, date.day);
            protocol = r() % 5;
            flag = uint8_t(r() % 2);
            const int mode = int(r() % 3);
            offered.clear(), asked = 0;
            reinterpret_cast<int(__stdcall*)(void*, void*, int)>(plus + kWindowMade)(&made, game.data(), mode);
            const bool ours = HdOffersDay(mode, protocol == kHotSeat, flag != 0);
            Same(__LINE__, offered, ours ? HdDayName(date) : std::string());
            CHECK_EQ(asked, ours ? 160u : 0u);
            offers += ours;
            // The player's name ends it: saveValid's answer and the file's name.
            const char* const name = std::array{"NEWGAME.gm1", "newgame.gm1", "NEWGAME", "", "1234 M", "NEWGAME.gm12"}[r() % 6];
            valid = r() % 2;
            const bool saved = flag || (valid && HdNamedByPlayer(name));
            const uint8_t answer = reinterpret_cast<uint8_t(__stdcall*)(void*, const char*)>(plus + kSaveValid)(&check, name);
            CHECK_EQ(int(answer), int(valid));
            CHECK_EQ(int(flag), int(saved));
        }
        std::printf("  600 windows, %d offers\n", offers);
        CHECK(offers > 5);
    }
    flag = keptFlag, gamePtr = keptGame, protocol = keptProtocol;
}

TEST(HdFolders_Header) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("HD_SOD.dll not loaded");
    h3::map::GzMapFile file;
    CHECK(file.Open(hd::HdDir() + "\\_HD3_Data\\FM_Dir.m"));
    h3::map::MemoryMapFile mine(h3::ui::menu::FolderMapHeader());
    h3::map::MapHeader a, b;
    CHECK(h3::map::ReadMapHeader(file, a, h3::map::HeaderReadContext()) == 0);
    CHECK(h3::map::ReadMapHeader(mine, b, h3::map::HeaderReadContext()) == 0);
    CHECK(a.raw == b.raw);
    CHECK(a.name == b.name && a.description == b.description);
}

TEST(HdPicture_FoldersNewGame_Hd) { Windows("FoldersNewGame_Hd", hdpicture::Mods::kHd, 5201, false, false); }
TEST(HdPicture_FoldersLoadGame_Hd) { Windows("FoldersLoadGame_Hd", hdpicture::Mods::kHd, 5202, true, false); }
// The window in a folder without a save, as for the first save of a map (App::OwnSaveFolder).
TEST(HdPicture_FoldersSaveEmpty_Hd) { Windows("FoldersSaveEmpty_Hd", hdpicture::Mods::kHd, 5209, false, true, 8, kNames[2]); }
TEST(HdPicture_FoldersSaveGame_Hd) { Windows("FoldersSaveGame_Hd", hdpicture::Mods::kHd, 5203, false, true); }
// The roots hold folders alone: a folder is selected when the window opens.
TEST(HdPicture_FoldersOnlyNewGame_Hd) { Windows("FoldersOnlyNewGame_Hd", hdpicture::Mods::kHd, 5207, false, false, 0); }
TEST(HdPicture_FoldersOnlyLoadGame_Hd) { Windows("FoldersOnlyLoadGame_Hd", hdpicture::Mods::kHd, 5208, true, false, 0); }
TEST(HdPicture_FoldersOnlySaveGame_Hd) { Windows("FoldersOnlySaveGame_Hd", hdpicture::Mods::kHd, 5209, false, true, 0); }
TEST(HdPicture_FoldersNewGame_SodSp) { Windows("FoldersNewGame_SodSp", hdpicture::Mods::kHdSodSp, 5204, false, false); }
TEST(HdPicture_FoldersLoadGame_SodSp) { Windows("FoldersLoadGame_SodSp", hdpicture::Mods::kHdSodSp, 5205, true, false); }
TEST(HdPicture_FoldersSaveGame_SodSp) { Windows("FoldersSaveGame_SodSp", hdpicture::Mods::kHdSodSp, 5206, false, true); }
