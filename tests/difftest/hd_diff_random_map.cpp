// HD's random map setup (h3/ui/menu/hd_random_map.h, h3/rmg/hd_setup.h) against HD Mod's own functions on the HD stand:
//   HdRandomMap_Templates  the list of templates: folders, order, players, sizes, lines.
//   HdRandomMap_Sizes      a size's side and levels, a side's size, the sizes' names.
//   HdRandomMap_Setup      the teams' numbers put in order, the draw of a kind of roads.
//   HdRandomMap_Names      the file's name and title, and what a title says in the path of a day's save.
//   HdRandomMap_Seed       HD+'s seed.
// Whole maps: HdRandomMap_WholeMaps (diff_rmg_generate.cpp); the window: HdPicture_RandomMap_* here (run by themselves).
#include <windows.h>
#include <mmsystem.h>  // timeGetTime
#undef DialogBox

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "rng_trace.h"
#include "difftest/hd_options.h"
#include "difftest/hd_picture.h"
#include "difftest/hd_stand.h"
#include "difftest/lobby_folders.h"
#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/res/text.h"
#include "h3/rmg/hd_setup.h"
#include "h3/ui/menu/hd_random_map.h"
#include "test.h"

namespace {

using namespace h3::ui::menu;

// HD_SOD.dll's functions (offsets; all __stdcall) and globals.
constexpr uint32_t kFindTemplates = 0xc0660, kReadTemplate = 0xc2660, kSideOf = 0xc2230, kSizeOf = 0xc2420, kSizeName = 0xc2490,
                   kNormalizeTeams = 0xc1890, kDrawRoads = 0xba2b0, kNameMap = 0xbccf0, kTitleInPath = 0xbc190, kSeed = 0x991c0;
constexpr uint32_t kTemplates = 0x10bb24c, kTemplateCount = 0x10bb250, kTemplateLine = 0x10cd6a8, kChosen = 0x119dac,
                   kTicks = 0x11490c, kTeams = 0x11494c, kRoads = 0x114928, kPlayers = 0x119998, kFileName = 0x119db8, kTitle = 0x119fc8;
constexpr uint32_t kSaveFolder = 0x119ab8;
// The exe's (ENG HD).
constexpr uint32_t kSrand = 0x61841f, kWindow = 0x69fc44, kRemoteOn = 0x69959c, kNetProtocol = 0x698a40, kOwnName = 0x698867;
constexpr size_t kSeats = 0x1064, kSeatSize = 0x7c, kOwnNameSize = 21;

uint8_t* Hd(uint32_t rva) { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")) + rva; }
template <class T>
T& At(uint32_t rva) {
    return *reinterpret_cast<T*>(Hd(rva));
}
template <class T>
T& Image(uint32_t va) {
    return *reinterpret_cast<T*>(uintptr_t(va));
}
template <class... A>
void Call(uint32_t rva, A... a) {
    reinterpret_cast<void(__stdcall*)(A...)>(Hd(rva))(a...);
}

// A value of the image for a scope.
template <class T>
class Kept {
public:
    explicit Kept(uint32_t va) : at_(Image<T>(va)), value_(at_) {}
    ~Kept() { at_ = value_; }
    Kept(const Kept&) = delete;
    Kept& operator=(const Kept&) = delete;

private:
    T& at_;
    T value_;
};

std::string RandomName(std::mt19937& r, size_t most) {
    static const char kSome[] = "abcXYZ 019.-_\\/:*?\"<>|\xcf\xf0\xe8";
    std::string s;
    for (size_t n = 1 + r() % most; s.size() < n;) s += kSome[r() % (sizeof kSome - 1)];
    return s;
}

bool ToLocal(std::array<int, 5>& d) {
    SYSTEMTIME utc{}, here{};
    utc.wYear = WORD(d[0]), utc.wMonth = WORD(d[1]), utc.wDay = WORD(d[2]), utc.wHour = WORD(d[3]), utc.wMinute = WORD(d[4]);
    FILETIME file, local;
    if (!SystemTimeToFileTime(&utc, &file) || !FileTimeToLocalFileTime(&file, &local) || !FileTimeToSystemTime(&local, &here)) return false;
    d = {here.wYear, here.wMonth, here.wDay, here.wHour, here.wMinute};
    return true;
}

// The game directory of the windows' cases and HD's settings file turned to a copy of its own.
class SetupRun {
public:
    SetupRun() {
        namespace fs = std::filesystem;
        const std::string from = LobbyTestRoot();
        if (from.empty()) return;
        std::error_code ec;
        const fs::path root = fs::temp_directory_path(ec) / ("h3_hdstand_setup_" + std::to_string(GetCurrentProcessId()));
        fs::remove_all(root, ec);
        for (const char* folder : {"maps", "random_maps", "games", "_HD3_Data"}) fs::create_directories(root / folder, ec);
        Copy(fs::path(from) / "maps", root / "maps", 6);
        Copy(fs::path(from) / "random_maps", root / "random_maps", 3);
        for (const auto& e : fs::directory_iterator(root / "random_maps", ec)) {
            fs::copy_file(e.path(), root / "generated.h3m", ec);
            break;
        }
        run.root = game_ = root.string();
        run.templateRoot = hd::HdDir() + "\\_HD3_Data\\Templates\\";
        for (const auto& e : fs::directory_iterator(run.templateRoot, ec))
            if (fs::exists(e.path() / "rmg.txt")) run.templates.push_back(e.path().filename().string());
        directory_ = hdopt::HdVariable("HD.Dir.Game");
        savedDirectory_ = *directory_;
        tournamentSaver_ = hdopt::HdVariable("HD.Misc.TournamentSaver");
        savedSaver_ = *tournamentSaver_;
        *tournamentSaver_ = 1;
        *directory_ = int32_t(uintptr_t(game_.c_str()));
        // The settings: HD's ini object at 0x119ab4 (the file's name at +0xc, its folder at +0x110), read again.
        uint8_t* ini = At<uint8_t*>(kIni);
        std::memcpy(savedIni_, ini + kIniName, sizeof savedIni_);
        file_ = game_ + "\\settings.ini";
        CopyFileA((std::string(reinterpret_cast<char*>(ini + kIniFolder)) + "\\" + reinterpret_cast<char*>(ini + kIniName)).c_str(),
                  file_.c_str(), FALSE);
        std::strcpy(reinterpret_cast<char*>(ini + kIniName), "settings.ini");
        std::strcpy(reinterpret_cast<char*>(ini + kIniFolder), game_.c_str());
        Call(kLoadSettings);
        run.settings = Settings();
        run.fileName = [] { return std::string(reinterpret_cast<const char*>(Hd(kFileName))); };
        run.saveFolder = [this] {
            std::string path = reinterpret_cast<const char*>(Hd(kSaveFolder));  // <game>\\games\\<folder>\\, made before
            if (path.rfind(game_ + "\\games\\", 0) != 0 || !std::filesystem::is_directory(path)) return "? " + path;
            path = path.substr(game_.size() + 7);
            while (!path.empty() && path.back() == '\\') path.pop_back();
            return path;
        };
        run.folderOf = [](const std::string& title, const std::string& own) {
            return HdTitleInPath(HdFileName(title), true, own, [](std::array<int, 5>& d) { ToLocal(d); });
        };
        run.compare = [this](const HdScenarioSetup& ours) { return Compare(ours); };
        lobbysetup::active = &run;
    }
    ~SetupRun() {
        lobbysetup::active = nullptr;
        if (!directory_) return;
        *directory_ = savedDirectory_;
        *tournamentSaver_ = savedSaver_;
        std::memcpy(At<uint8_t*>(kIni) + kIniName, savedIni_, sizeof savedIni_);
        Call(kLoadSettings);
        std::error_code ec;
        std::filesystem::remove_all(run.root, ec);
    }
    lobbysetup::Run run;

private:
    static constexpr uint32_t kIni = 0x119ab4, kLoadSettings = 0xb1b90;
    static constexpr size_t kIniName = 0xc, kIniFolder = 0x110, kIniEnd = 0x214;
    static void Copy(const std::filesystem::path& from, const std::filesystem::path& to, size_t count) {
        std::error_code ec;
        std::vector<std::filesystem::path> files;
        for (const auto& e : std::filesystem::directory_iterator(from, ec))
            if (e.path().extension() == ".h3m") files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (size_t i = 0; i < files.size() && i < count; ++i) std::filesystem::copy_file(files[i], to / files[i].filename(), ec);
    }
    // The numbers after <UI.Ext.ScenarioMgr.Settings> in HD's file.
    std::vector<int32_t> Settings() const {
        std::ifstream in(file_);
        std::vector<int32_t> values;
        for (std::string line; std::getline(in, line);) {
            if (line.find("<UI.Ext.ScenarioMgr.Settings>") == std::string::npos) continue;
            for (const char* p = line.c_str() + line.find('>') + 1; *p;) {
                char* end = nullptr;
                const long v = std::strtol(p, &end, 10);
                if (end == p) ++p;
                else values.push_back(int32_t(v)), p = end;
            }
        }
        return values;
    }
    std::string Compare(const HdScenarioSetup& ours) const {
        if (ours.chosen != At<int>(kChosen)) return "template " + std::to_string(At<int>(kChosen)) + " vs " + std::to_string(ours.chosen);
        for (size_t i = 0; i < ours.roads.size(); ++i)
            if (ours.roads[i] != (At<std::array<uint8_t, 3>>(kTicks)[i] != 0)) return "the tick of road " + std::to_string(i);
        if (ours.teams != At<HdTeams>(kTeams)) return "the teams";
        const std::vector<int32_t> theirs = Settings();
        if (theirs == run.settings) return "";
        const auto text = [](const std::vector<int32_t>& v) {
            std::string t;
            for (int32_t x : v) t += " " + std::to_string(x);
            return t;
        };
        return "settings" + text(theirs) + " vs" + text(run.settings);
    }
    std::string game_, file_;
    int32_t *directory_ = nullptr, *tournamentSaver_ = nullptr;
    int32_t savedDirectory_ = 0, savedSaver_ = 0;
    uint8_t savedIni_[kIniEnd - kIniName] = {};
};

// HD+'s module wzx_HW in the window: the starting heroes of the computers, the same hero never twice.
const std::vector<uint32_t> kHeroHooks = {0x577f21, 0x581a85, 0x581a8a, 0x581df0, 0x583b90, 0x583bb5, 0x583de6, 0x586d81, 0x586da9,
                                          0x586e57, 0x586e7f, 0x58b22e, 0x58b2d2, 0x58bb8c, 0x58be90, 0x58d080, 0x58d385};

// Two handlers of wzx_HW that also keep the seats' choices: its parts for its own controls and its dialog of online rules
// jumped over (0x1002d026: the buttons' ids; 0x1001f6a9: to the call of the next handler).
class OnlineRulesOff {
public:
    OnlineRulesOff() {
        Put(0x2d026, {0x90, 0xe9});
        Put(0x1f6a9, {0xe9, 0x6e, 0x08, 0x00, 0x00});
    }
    ~OnlineRulesOff() {
        for (auto& p : saved_) Put(p.first, std::vector<uint8_t>(p.second));
    }

private:
    void Put(uint32_t rva, std::vector<uint8_t> bytes) {
        uint8_t* at = reinterpret_cast<uint8_t*>(GetModuleHandleA("HW_SOD.dll")) + rva;
        DWORD old = 0;
        VirtualProtect(at, bytes.size(), PAGE_EXECUTE_READWRITE, &old);
        if (!saved_.count(rva)) saved_[rva].assign(at, at + bytes.size());
        std::copy(bytes.begin(), bytes.end(), at);
        VirtualProtect(at, bytes.size(), old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, bytes.size());
    }
    std::map<uint32_t, std::vector<uint8_t>> saved_;
};

enum class Window { kRandomMap, kScenarios, kHotSeat };
void Windows(const char* name, hdpicture::Mods mods, uint32_t seed, bool heroes = false, Window window = Window::kRandomMap) {
    hdpicture::Stage::Setup setup;
    setup.scenario = true;
    std::unique_ptr<OnlineRulesOff> off;
    if (heroes) {
        setup.without = "wzx_HW";
        setup.also = kHeroHooks, setup.withoutAt = {0x579ce0, 0x587fd0, 0x586634, 0x588a70};  // its online window
        off = std::make_unique<OnlineRulesOff>();
    }
    hdpicture::Stage stage(name, mods, setup);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    if (heroes && !h3::mod::Current().hd.plus) SKIP("the heroes of the computer's seats are of wzx_HW: not loaded with <HD+> = 0");
    h3::mod::Current().hd.computerHeroes = heroes;
    h3::mod::Current().hd.dayStampSaves = true;  // SetupRun turns HD's on
    if (rngtrace::Install()) std::printf("  [rng] trace on\n");  // H3_RNG_TRACE=1
    SetupRun setupRun;
    if (setupRun.run.root.empty()) SKIP("no maps");
    scrstand::Screens s;
    if (!s.Ok()) SKIP("game data only");
    const int count = test::Full() ? 120 : 24;
    const bool random = window == Window::kRandomMap;
    LobbyCases(s, seed, count, random, false, window == Window::kHotSeat, 0, false, random ? kLobbyFocusSetup : 0);
    stage.Print();
    std::printf("  %d maps generated on both sides, template %d last\n", setupRun.run.generated, setupRun.run.ours.chosen);
    CHECK(stage.Compared() > 0);
    if (random) CHECK(setupRun.run.generated > 0);
}

}  // namespace

TEST(HdPicture_RandomMap_Hd) { Windows("RandomMap_Hd", hdpicture::Mods::kHd, 5301); }
TEST(HdPicture_RandomMapHeroes_Hd) { Windows("RandomMapHeroes_Hd", hdpicture::Mods::kHd, 5303, true); }
TEST(HdPicture_SetupNewGame_Hd) { Windows("SetupNewGame_Hd", hdpicture::Mods::kHd, 5304, false, Window::kScenarios); }
TEST(HdPicture_SetupNewGame_SodSp) { Windows("SetupNewGame_SodSp", hdpicture::Mods::kHdSodSp, 5305, false, Window::kScenarios); }
TEST(HdPicture_SetupHotSeat_Hd) { Windows("SetupHotSeat_Hd", hdpicture::Mods::kHd, 5306, false, Window::kHotSeat); }
TEST(HdPicture_RandomMap_SodSp) { Windows("RandomMap_SodSp", hdpicture::Mods::kHdSodSp, 5302); }

TEST(HdRandomMap_Templates) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    scrstand::Screens s;  // the game's file loader, which HD reads the templates with
    if (!s.Ok()) SKIP("game data only");
    const std::string folder = hd::HdDir() + "\\_HD3_Data\\Templates\\";
    Call(kFindTemplates);
    std::vector<std::string> names;
    WIN32_FIND_DATAA found;
    const HANDLE h = FindFirstFileA((folder + "*").c_str(), &found);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (found.cFileName[0] != '.' && GetFileAttributesA((folder + found.cFileName + "\\rmg.txt").c_str()) != INVALID_FILE_ATTRIBUTES)
            names.push_back(found.cFileName);
    } while (FindNextFileA(h, &found));
    FindClose(h);
    SortHdTemplates(names);
    const int count = At<int>(kTemplateCount);
    CHECK_EQ(count, int(names.size()) + 1);
    int bad = 0;
    for (int i = 1; i < count && i <= int(names.size()) && bad < 5; ++i) {
        const std::string& name = names[size_t(i) - 1];
        const std::string theirs = At<const char* const*>(kTemplates)[i];
        if (theirs != name && ++bad) test::Fail(__FILE__, __LINE__, "#" + std::to_string(i) + ": " + theirs + " vs " + name);
        std::ifstream in(folder + name + "\\rmg.txt", std::ios::binary);
        const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        h3::res::TextTable table;
        table.Parse(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
        for (bool islands : {false, true}) {
            int players = 0, least = 0, most = 0;
            Call(kReadTemplate, i, int(islands), &players, &least, &most);
            const std::string line = reinterpret_cast<const char*>(Hd(kTemplateLine));
            const HdTemplateInfo ours = ReadHdTemplate(table, islands);
            const std::string mine = HdTemplateLine(name, ours);
            if ((players != ours.players || least != ours.minSize || most != ours.maxSize || line != mine) && ++bad)
                test::Fail(__FILE__, __LINE__, name + (islands ? " (islands)" : "") + ": " + std::to_string(players) + " " +
                                                   std::to_string(least) + ".." + std::to_string(most) + " '" + line + "' vs '" + mine + "'");
        }
    }
    std::printf("  %d templates\n", count - 1);
    CHECK_EQ(bad, 0);
}

TEST(HdRandomMap_Sizes) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    int bad = 0;
    for (int size = 1; size <= 100 && bad < 5; ++size) {
        int side = 0, underground = 0;
        Call(kSideOf, size, &side, &underground);
        const HdMapSide ours = HdSideOf(size);
        const std::string name = reinterpret_cast<const char*(__stdcall*)(int)>(Hd(kSizeName))(size);
        if ((side != ours.side || underground != ours.underground || name != HdSizeName(size)) && ++bad)
            test::Fail(__FILE__, __LINE__, "size " + std::to_string(size) + ": " + std::to_string(side) + "+" + std::to_string(underground) +
                                               " '" + name + "' vs " + std::to_string(ours.side) + "+" + std::to_string(ours.underground) +
                                               " '" + HdSizeName(size) + "'");
    }
    for (int side = 1; side <= 256 && bad < 5; ++side)
        for (int levels = 0; levels < 2; ++levels) {
            const int theirs = reinterpret_cast<int(__stdcall*)(int, int)>(Hd(kSizeOf))(side, levels);
            if (theirs != HdSizeOf(side, levels != 0) && ++bad)
                test::Fail(__FILE__, __LINE__, "side " + std::to_string(side) + ": " + std::to_string(theirs) + " vs " +
                                                   std::to_string(HdSizeOf(side, levels != 0)));
        }
    CHECK_EQ(bad, 0);
}

TEST(HdRandomMap_Setup) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    hd::OriginalWith image;  // the game's own rand
    std::mt19937 r(7);
    int bad = 0;
    const int savedPlayers = At<int>(kPlayers);
    for (int c = 0; c < test::Cases(2000) && bad < 5; ++c) {
        const int count = int(r() % 9);
        HdTeams mine, theirs;
        for (int8_t& t : mine) t = int8_t(r() % 8);
        theirs = mine;
        At<int>(kPlayers) = count;
        Call(kNormalizeTeams, theirs.data());
        NormalizeHdTeams(mine, count);
        if (theirs != mine && ++bad) test::Fail(__FILE__, __LINE__, "teams of case " + std::to_string(c));
    }
    At<int>(kPlayers) = savedPlayers;
    const std::array<uint8_t, 3> savedTicks = At<std::array<uint8_t, 3>>(kTicks);
    for (int c = 0; c < 800 && bad < 5; ++c) {
        h3::rmg::RoadTicks ticks;
        for (size_t i = 0; i < ticks.size(); ++i) At<std::array<uint8_t, 3>>(kTicks)[i] = ticks[i] = (c >> i) & 1;
        const uint32_t seed = r();
        ref::CallCdecl<void>(kSrand, seed);
        Call(kDrawRoads);
        h3::Random rng;
        rng.Seed(seed);
        const int32_t mine = h3::rmg::DrawRoadType(ticks, rng);
        const int32_t theirs = At<int32_t>(kRoads);
        if ((theirs != mine || hdopt::ImageRandState() != rng.State()) && ++bad)
            test::Fail(__FILE__, __LINE__, "roads " + std::to_string(c & 7) + ": " + std::to_string(theirs) + " vs " +
                                               std::to_string(mine));
    }
    At<std::array<uint8_t, 3>>(kTicks) = savedTicks;
    CHECK_EQ(bad, 0);
}

TEST(HdRandomMap_Names) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    scrstand::Screens s;  // the game's file loader, which HD reads the templates with
    if (!s.Ok()) SKIP("game data only");
    Call(kFindTemplates);
    const int count = At<int>(kTemplateCount);
    CHECK(count > 0);
    if (count <= 0) return;
    const Kept<uint32_t> window(kWindow), remote(kRemoteOn), protocol(kNetProtocol);
    using Name = std::array<char, kOwnNameSize>;
    const Kept<Name> ownName(kOwnName);
    std::vector<uint8_t> fake(0x2000, 0);
    Image<uint32_t>(kWindow) = uint32_t(uintptr_t(fake.data()));
    Image<uint32_t>(kRemoteOn) = 0;
    bool noDate = false;  // digits that are no date: HD shows what its stack holds
    const HdLocalDate toLocal = [&noDate](std::array<int, 5>& d) { noDate |= !ToLocal(d); };
    std::mt19937 r(11);
    int bad = 0, coded = 0, unread = 0;
    for (int c = 0; c < test::Cases(1500) && bad < 5; ++c) {
        const std::string own = RandomName(r, kOwnNameSize - 1);
        std::strcpy(Image<Name>(kOwnName).data(), own.c_str());
        const bool hotSeat = r() % 2 != 0;
        Image<uint32_t>(kNetProtocol) = hotSeat ? 3 : 0;
        std::vector<std::string> players;
        std::memset(fake.data(), 0, fake.size());
        for (size_t seat = 0; hotSeat && seat < 8; ++seat) {
            if (r() % 2) continue;
            const std::string name = r() % 4 ? RandomName(r, 20) : own;
            fake[kSeats + seat * kSeatSize] = 1;
            std::strcpy(reinterpret_cast<char*>(fake.data() + kSeats + seat * kSeatSize + 4), name.c_str());
            players.push_back(name);
        }
        if (!hotSeat) players = {own};
        const int chosen = int(r() % unsigned(count));
        At<int>(kChosen) = chosen;
        const std::string templateName = At<const char* const*>(kTemplates)[chosen];
        std::tm utc{};
        HdRandomMapNames mine;
        std::string file, title;
        for (int attempt = 0; attempt < 3; ++attempt) {  // (the minute may change between the two)
            Call(kNameMap);
            file = reinterpret_cast<const char*>(Hd(kFileName)), title = reinterpret_cast<const char*>(Hd(kTitle));
            const time_t now = time(nullptr);
            gmtime_s(&utc, &now);
            mine = NameHdRandomMap(players, utc, templateName);
            if (file == mine.file && title == mine.title) break;
        }
        if ((file != mine.file || title != mine.title) && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": '" + file + "' vs '" + mine.file + "'");
        // The path: this title, a cut or damaged one, and an ordinary one; HD cleans it for a file first.
        std::string text = r() % 4 ? HdFileName(title) : RandomName(r, 40);
        if (r() % 4 == 0) text.resize(r() % (text.size() + 1));
        if (r() % 6 == 0 && !text.empty()) text[r() % text.size()] = char("\x01\x02" "9x"[r() % 4]);
        coded += text.compare(0, 2, "\x12\x01") == 0;
        for (int folder = 0; folder < 2; ++folder) {
            char out[0x100] = {};
            Call(kTitleInPath, static_cast<char*>(out), text.c_str(), folder);
            noDate = false;
            const std::string ours = HdTitleInPath(text, folder != 0, own, toLocal);
            unread += noDate;
            if (ours != out && !noDate && ++bad)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " path of '" + text + "': '" + out + "' vs '" + ours + "'");
        }
    }
    std::printf("  %d coded titles read back, %d paths without a date\n", coded, unread);
    CHECK(coded > 0);
    CHECK_EQ(bad, 0);
}

// The save for every day (game::nextPlayer's link 0x4c6dce, 0x010bc9d0): run in a folder of its own, where it copies the
// autosave; the file it leaves is the one HdDayCopyPath names.
TEST(HdRandomMap_DayCopy) {
    namespace fs = std::filesystem;
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    constexpr uint32_t kDayCopy = 0xbc9d0, kGamePtr = 0x699538, kInCampaign = 0x69779c, kHumans = 0x6992c4;
    constexpr size_t kGameSize = 0x4e800, kDay = 0x1f63e, kWeek = 0x1f640, kMonth = 0x1f642, kTutorial = 0x1f69d, kMapTitle = 0x1fb40;
    int32_t* folders = hdopt::HdVariable("HD.UI.Ext.ScenarioMgr.Folders");
    CHECK(folders != nullptr);
    if (!folders) return;
    using Name = std::array<char, kOwnNameSize>;
    const Kept<uint32_t> gamePtr(kGamePtr), protocol(kNetProtocol), campaign(kInCampaign), humans(kHumans);
    const Kept<Name> ownName(kOwnName);
    const int32_t keptFolders = *folders;
    // The link's hook object: its virtual function +0x2c gives the function the chain goes on to (saveGame).
    static int saves = 0;
    struct Next {
        static void __fastcall Save(void*, void*, const char*, int, int, int, int) { ++saves; }
        static void* __stdcall Get(void*) { return reinterpret_cast<void*>(&Save); }
    };
    std::array<void*, 16> table{};
    table[0x2c / 4] = reinterpret_cast<void*>(&Next::Get);
    void** hook[1] = {table.data()};
    std::error_code ec;
    const fs::path before = fs::current_path(ec), all = fs::temp_directory_path(ec) / ("h3_hdstand_day_" + std::to_string(GetCurrentProcessId()));
    std::vector<uint8_t> game(kGameSize, 0);
    Image<uint32_t>(kGamePtr) = uint32_t(uintptr_t(game.data()));
    std::mt19937 r(12);
    int bad = 0, inFolders = 0, untitled = 0, none = 0;
    for (int c = 0; c < test::Cases(400) && bad < 5; ++c) {
        const fs::path root = all / std::to_string(c);
        fs::create_directories(root / "games", ec);
        fs::current_path(root, ec);
        const std::string own = "Player", save = "AUTOSAVE";
        std::strcpy(Image<Name>(kOwnName).data(), own.c_str());
        const HdDay date{int(1 + r() % 14), int(1 + r() % 4), int(1 + r() % 7)};
        const auto put = [&game](size_t at, int v) { *reinterpret_cast<uint16_t*>(game.data() + at) = uint16_t(v); };
        put(kMonth, date.month), put(kWeek, date.week), put(kDay, date.day);
        const std::string title = r() % 8 ? RandomName(r, 40) : "";
        untitled += title.empty();
        *reinterpret_cast<const char**>(game.data() + kMapTitle) = title.empty() ? nullptr : title.c_str();
        const bool hotSeat = r() % 2 != 0, tutorial = r() % 4 == 0, inCampaign = r() % 4 == 0;
        const int players = int(1 + r() % 8);
        *folders = int32_t(r() % 2);
        inFolders += *folders;
        game[kTutorial] = uint8_t(tutorial);
        Image<uint32_t>(kInCampaign) = inCampaign;
        Image<uint32_t>(kNetProtocol) = hotSeat ? 3 : 0;
        Image<uint32_t>(kHumans) = uint32_t(players);
        const std::string suffix = inCampaign ? ".CGM" : tutorial ? ".TGM" : ".GM" + std::to_string(players);
        std::ofstream(root / "games" / (save + suffix)) << "a save";
        saves = 0;
        Call(kDayCopy, static_cast<void*>(hook), static_cast<void*>(game.data()), save.c_str(), 1, 0, 1, 0);
        CHECK_EQ(saves, 1);
        std::string left;
        for (const auto& e : fs::recursive_directory_iterator(root / "games", ec))
            if (e.is_regular_file(ec) && e.path() != root / "games" / (save + suffix)) left = fs::relative(e.path(), root / "games", ec).string();
        // The same name by our function, as the disk takes it (Windows drops a folder's last dots and spaces).
        const std::string mine = HdDayCopyPath(title, *folders != 0, hotSeat, own, date, suffix, [](HdDate& d) { ToLocal(d); });
        const fs::path asked = root / "games" / mine;
        none += left.empty();
        const bool same = left.empty() ? !fs::exists(asked, ec) : fs::equivalent(asked, root / "games" / left, ec);
        if (!same && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": '" + left + "' vs '" + mine + "'");
    }
    fs::current_path(before, ec);
    fs::remove_all(all, ec);
    *folders = keptFolders;
    std::printf("  %d in folders, %d maps without a title, %d not copied by either\n", inFolders, untitled, none);
    CHECK_EQ(bad, 0);
    CHECK(none < 40);
}

TEST(HdRandomMap_Seed) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    int compared = 0, bad = 0;
    for (int attempt = 0; attempt < 2000 && compared < 20 && bad < 5; ++attempt) {
        const DWORD ticks = timeGetTime();
        const time_t now = time(nullptr);
        uint32_t theirs = 0;
        Call(kSeed, static_cast<void*>(nullptr), &theirs);
        if (timeGetTime() != ticks || time(nullptr) != now) continue;  // the clocks moved during the call
        std::tm utc{};
        gmtime_s(&utc, &now);
        h3::Random own;
        const int32_t mine = h3::rmg::HdPlusMapSeed(utc, ticks, own);
        ++compared;
        if (int32_t(theirs) != mine && ++bad)
            test::Fail(__FILE__, __LINE__, "ticks " + std::to_string(ticks) + ": " + std::to_string(theirs) + " vs " + std::to_string(mine));
        Sleep(3);
    }
    std::printf("  %d seeds\n", compared);
    CHECK(compared > 0);
    CHECK_EQ(bad, 0);
}
