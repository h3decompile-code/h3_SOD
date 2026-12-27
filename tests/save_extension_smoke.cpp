// The mod version's data in the running game's saves (docs/save-extension.md). h3_game is started hidden with --control;
// every save is written by the game and read here with the codec:
//   off     both groups off, a turn ended: the autosave is the original's game data and nothing after it;
//   on      both groups on, SoD_SP's quick save (F9): the options in force are in it; then an option of SoD_SP is
//           switched in the Mods window of the running game and saved again: recorded with its day;
//   load    that save loaded with other settings: HD's option that is fixed for a game comes from the save (the log and
//           the next save say so), SoD_SP's options stay the settings, still changeable, h3_mod.ini is not changed by it;
//   kept    options of HD Mod changed in the running game, the player's own set put aside and replaced (the question
//           answered with yes) on the way: a new game after a restart has the same options;
//   damaged, newer   the same save with a broken chunk, with a later version's: the game loads; the later version's
//           chunk is in the next save as it was;
//   without   the save loaded with the groups off, a turn ended: the autosave has no chunk;
//   hd      a saved game of HD Mod: HD's own data after the game's is in the next save byte for byte.
//
//   h3_save_extension_smoke <h3_game.exe>
//
// H3_SAVE_EXTENSION_KEEP=<folder>: the saves the game wrote are copied there (H3_EXTENSION_SAVES of the diff tests).
// Exit 0 passed, 1 failed, 77 skipped (no game data). The games run at Idle priority with H3_AV_MUTE=1 and are killed by
// their own process handles when they run out of time.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "h3/io/le.h"
#include "h3/res/gzip.h"
#include "h3/res/inflate.h"
#include "h3/save/load_game.h"
#include "h3/save/save_extension.h"
#include "h3/save/save_read.h"
#include "smoke_widgets.h"
#include "test.h"

using app::control::Json;
using namespace h3::save;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
Bytes ReadBytes(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
std::string ReadText(const fs::path& path) {
    const Bytes b = ReadBytes(path);
    return std::string(b.begin(), b.end());
}
bool Has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }
void WriteBytes(const fs::path& path, const Bytes& b) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
Bytes Unpacked(const Bytes& file) {
    h3::res::GzReader gz;
    gz.OpenMemory(file.data(), file.size());
    return gz.Data();  // a file that is not gzip is read as it is, as the original's gzread does
}

struct Where {
    std::string gameExe, gameDir, exe;
    fs::path root;
};

struct Screen {
    bool ok = false, waiting = false;
    std::string screen, phase, top;  // the frontmost window's class, without its namespace
    int x = 0, y = 0;
};

// One game: its folder root/<name>, h3_mod.ini as given, `load` put into games\.
class Player {
public:
    Player(const Where& w, const std::string& name, const std::string& ini, const Bytes* load) : work_(w.root / name) {
        std::error_code ec;
        for (const char* d : {"H3SOD_Data", "Mods", "games"}) fs::create_directories(work_ / d, ec);
        if (!ini.empty()) std::ofstream(Ini()) << ini;
        if (load) WriteBytes(work_ / "games" / kLoaded, *load);
        load_ = load != nullptr;
        const std::string pipe = test::TempName("h3_save_extension_smoke") + "_" + name;
        const std::string args = Quote(w.gameExe) + " --game " + Quote(w.gameDir) + " --exe " + Quote(w.exe) + " --user " +
                                 Quote(work_.string()) + " --mods " + Quote((work_ / "Mods").string()) +
                                 " --map \"A Hard Journey.h3m\" --hidden --nosound --seed 1234 --log " +
                                 Quote((work_ / "game.log").string()) + " --time-limit 900000 --control " + pipe;
        STARTUPINFOA si{};
        si.cb = sizeof si;
        std::vector<char> cl(args.begin(), args.end());
        cl.push_back(0);
        started_ = CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW,
                                  nullptr, nullptr, &si, &process_) != FALSE;
        std::string error;
        if (started_ && !client_.Connect(pipe, 180000, &error)) std::printf("  %s\n", error.c_str());
    }
    ~Player() { Quit(); }
    void Quit() {
        if (!started_) return;
        started_ = false;
        Call("app.quit");
        client_.Close();
        if (WaitForSingleObject(process_.hProcess, 30000) != WAIT_OBJECT_0) {
            TerminateProcess(process_.hProcess, 1);
            WaitForSingleObject(process_.hProcess, 10000);
        }
        CloseHandle(process_.hProcess);
        CloseHandle(process_.hThread);
        const std::string log = Log();
        Check(!Has(log, "crash:"), work_.filename().string() + ": no crash");
        if (failures) std::printf("--- %s: game log ---\n%s\n", work_.filename().string().c_str(), log.c_str());
    }
    fs::path Ini() const { return work_ / "H3SOD_Data" / "h3_mod.ini"; }
    std::string Log() const { return ReadText(work_ / "game.log"); }

    // Through the menus (each clicked when it waits, again while it stays in front) to the human's turn; the map's
    // messages are answered.
    bool Start() {
        const auto t0 = std::chrono::steady_clock::now();
        const auto late = [&] { return std::chrono::steady_clock::now() - t0 > std::chrono::seconds(240); };
        while (!late()) {
            const Screen s = Until([](const Screen&) { return true; });
            if (!s.ok) return false;
            if (s.screen == "adventure") break;
            if (s.waiting && s.top == "MainMenu") Click(630, load_ ? 180 : 70);
            else if (s.waiting && s.top == "GameTypeWindow") Click(650, 70);  // Single Scenario
            else if (s.waiting && !s.top.empty()) Click(495, 553);            // Begin or Load
            Until([&](const Screen& r) { return r.top != s.top || r.screen == "adventure"; }, 5);
        }
        while (!late()) {
            const Screen s = Until([](const Screen& r) { return r.screen == "adventure"; }, 120);
            if (!s.ok || s.screen != "adventure") return false;
            if (OnMap(s)) return true;
            Key("enter");
        }
        return false;
    }
    // SoD_SP's quick save; the new file's data unpacked.
    Bytes QuickSave() {
        const std::vector<fs::path> before = Saves();
        Key("f9");
        for (int i = 0; i < 100; ++i) {
            for (const fs::path& p : Saves())
                if (std::find(before.begin(), before.end(), p) == before.end() && Has(Log(), "saved the game to")) {
                    Sleep(300);
                    Keep(p);
                    return Unpacked(ReadBytes(p));
                }
            Sleep(200);
        }
        return {};
    }
    // A turn ended; the autosave of the next one.
    Bytes EndTurn() {
        const std::vector<fs::path> before = Saves();
        const std::string date = Call("game.date").Dump();
        Key("e");
        const auto t0 = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(300)) {
            const Screen s = Read();
            if (!s.ok) return {};
            if (s.waiting && s.top == "DialogBox") Key("enter");
            else if (s.waiting && OnMap(s) && Call("game.date").Dump() != date) break;
            Sleep(300);
        }
        for (const fs::path& p : Saves())
            if (std::find(before.begin(), before.end(), p) == before.end()) {
                Keep(p);
                return Unpacked(ReadBytes(p));
            }
        return {};
    }
    // HD Mod's page in the running game: an option changed (the player's own set), the shipped set, another option
    // changed (the own set is replaced: asked, yes).
    void ReplaceHdSet() {
        const Screen mods = OpenMods();
        constexpr int kHdX = 64, kHdY = 126, kBoxX = 238, kRightBoxX = 493, kFirstOptionY = 146, kSetX = 501, kSetY = 76;
        const auto step = [&](const char* name, int x, int y, const char* asked) {
            const std::string before = ReadText(Ini());
            Click(mods.x + x, mods.y + y);
            if (asked) {
                Check(Until([&](const Screen& s) { return s.top == asked; }).top == asked, std::string(name) + ": asked first");
                Check(ReadText(Ini()) == before, std::string(name) + ": nothing changed before the answer");
                Key("enter");
            }
            Until([](const Screen& s) { return s.top == "ModsWindow"; });
            return ReadText(Ini()) != before;
        };
        step("HD Mod's page", kHdX, kHdY, nullptr);
        Check(step("own", kBoxX, kFirstOptionY, nullptr), "kept: an option of HD Mod changed");
        Check(step("shipped", kSetX, kSetY, nullptr) && Has(ReadText(Ini()), "Own."), "kept: the shipped set, the own one put aside");
        Check(step("replaced", kRightBoxX, kFirstOptionY, "DialogBox"), "kept: another option changed, the own set replaced");
        CloseMods();
    }
    // The first option of SoD_SP's page switched in the running game: O, Mods, the first box under the first heading.
    void SwitchFirstSodSpOption() {
        const Screen mods = OpenMods();
        const std::string before = ReadText(Ini());
        constexpr int kBoxX = 238, kFirstOptionY = 146;  // under the first heading
        Click(mods.x + kBoxX, mods.y + kFirstOptionY);
        Check(ReadText(Ini()) != before, "an option switched there");
        CloseMods();
    }

private:
    Screen OpenMods() {
        Key("o");
        const Screen options = Until([](const Screen& s) { return s.top == "SystemOptionsWindow"; });
        Check(options.top == "SystemOptionsWindow", "the options window (" + options.top + ")");
        const auto button = test::WidgetMiddle(Call("look.window"), test::SystemOptionsId::kMods);
        Check(button.has_value(), "the options window has the button of the mods");
        if (button) Click(button->first, button->second);
        const Screen mods = Until([](const Screen& s) { return s.top == "ModsWindow"; });
        Check(mods.top == "ModsWindow", "the Mods window in the running game (" + mods.top + ")");
        return mods;
    }
    void CloseMods() {
        Key("escape");
        Until([](const Screen& s) { return s.top != "ModsWindow"; });
        for (int i = 0; i < 3 && !OnMap(Read()); ++i) Key("escape");
        Check(OnMap(Until([this](const Screen& s) { return OnMap(s); })), "back on the map");
    }

    static constexpr const char* kLoaded = "Loaded.GM1";

    static bool OnMap(const Screen& s) {
        return s.screen == "adventure" && s.top == "AdvWindow" && s.phase.compare(0, 6, "human ") == 0;
    }
    std::vector<fs::path> Saves() const {
        std::vector<fs::path> out;
        std::error_code ec;
        for (const fs::directory_entry& e : fs::directory_iterator(work_ / "games", ec))
            if (e.is_regular_file(ec)) out.push_back(e.path());
        return out;
    }
    void Keep(const fs::path& p) const {
        const char* folder = std::getenv("H3_SAVE_EXTENSION_KEEP");
        if (!folder || !*folder) return;
        static int count = 0;
        std::error_code ec;
        fs::create_directories(folder, ec);
        fs::copy_file(p, fs::path(folder) / (std::to_string(++count) + "_" + work_.filename().string() + ".GM1"),
                      fs::copy_options::overwrite_existing, ec);
    }
    Json Call(const std::string& method, const Json& params = Json::Object()) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line, error;
        if (!client_.Call(request.Dump(), line, 60000, &error)) return Json();
        const std::optional<Json> r = Json::Parse(line, &error);
        return r && r->Find("result") ? *r->Find("result") : Json();
    }
    Screen Read() {
        Screen s;
        const Json j = Call("ui.screen");
        if (j.IsNull()) return s;
        s.ok = true;
        s.screen = j.Find("screen")->AsString();
        s.phase = j.Find("phase")->AsString();
        s.waiting = j.Find("waitingForInput")->AsBool() && j.Find("inputQueued")->AsInt() == 0;
        for (const Json& w : j.Find("windows")->Elements()) {
            s.top = w.Find("class")->AsString();
            s.top = s.top.substr(s.top.rfind(':') + 1);
            s.x = int(w.Find("x")->AsInt()), s.y = int(w.Find("y")->AsInt());
        }
        return s;
    }
    Screen Until(const std::function<bool(const Screen&)>& wanted, double seconds = 40) {
        const auto t0 = std::chrono::steady_clock::now();
        Screen s;
        do {
            s = Read();
            if (!s.ok || (s.waiting && wanted(s))) return s;
            Sleep(150);
        } while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds);
        return s;
    }
    void Settle() {
        Sleep(400);
        Until([](const Screen&) { return true; }, 20);
    }
    void Key(const char* key) {
        Json k = Json::Object();
        k["key"] = key;
        Call("input.key", k);
        Settle();
    }
    void Click(int x, int y) {
        Json c = Json::Object();
        c["x"] = x, c["y"] = y;
        Call("input.click", c);
        Settle();
    }

    fs::path work_;
    bool load_ = false, started_ = false;
    PROCESS_INFORMATION process_{};
    app::control::PipeClient client_;
    int id_ = 0;
};

std::vector<SavedRule> RulesOf(const SaveTail& t) {
    std::vector<SavedRule> rules;
    if (const ExtensionEntry* e = FindEntry(t.entries, kRulesEntry)) ReadRules(*e, rules);
    return rules;
}
const SavedRule* RuleOf(const std::vector<SavedRule>& rules, const std::string& id) {
    for (const SavedRule& r : rules)
        if (r.id == id) return &r;
    return nullptr;
}
// The original's reader takes the file to its last byte: the game's data and nothing after it.
bool OnlyGameData(const Bytes& data) {
    LoadReadContext c;
    SaveGameState s;
    return !data.empty() && LoadSavedGameData(data.data(), data.size(), s, c, nullptr) == 0 && c.consumed == data.size();
}
bool EndsWith(const Bytes& a, const Bytes& end) {
    return a.size() >= end.size() && std::equal(end.begin(), end.end(), a.end() - ptrdiff_t(end.size()));
}

constexpr const char* kFixedRule = "hd.fixRandHeroRandCreatures";  // the HD option that is fixed for a game

std::string BothGroups(const std::string& hdRules) {
    return "[Mod.sodsp]\nSettingsVersion=1\nPreset=sodsp\nEnabled=1\nValues=all\n[Mod.sodsp.Rules]\nSettingsVersion=1\n"
           "Preset=sodsp\nValues=all\n[Mod.hd]\nSettingsVersion=1\nPreset=hd\nEnabled=1\nValues=all\n[Mod.hd.Rules]\n"
           "SettingsVersion=1\nPreset=hd\nValues=all\n" + hdRules;
}

int Run(Where w) {
    if (w.gameDir.empty() || !fs::exists(fs::path(w.gameDir) / "Data" / "H3bitmap.lod")) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR)\n");
        return 77;
    }
    if (const char* e = std::getenv("H3_GOG_EXE")) w.exe = e;
#ifdef H3_GOG_EXE
    if (w.exe.empty()) w.exe = H3_GOG_EXE;
#endif
    if (w.exe.empty() || !fs::exists(w.exe) || !fs::exists(fs::path(w.gameDir) / "Maps" / "A Hard Journey.h3m")) {
        std::printf("SKIP: no reference exe (H3_GOG_EXE) or no test map\n");
        return 77;
    }
    std::error_code ec;
    w.root = fs::temp_directory_path(ec) / test::TempName("h3_save_extension_smoke");
    fs::remove_all(w.root, ec);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");

    {
        Player p(w, "off", "", nullptr);
        Check(p.Start(), "off: the game started");
        const Bytes save = p.EndTurn();
        Check(OnlyGameData(save), "off: the autosave is the game's data only (" + std::to_string(save.size()) + " bytes)");
    }
    Bytes saved;  // a save with the chunk, an option changed in the game
    std::string switched;
    {
        Player p(w, "on", BothGroups(""), nullptr);
        Check(p.Start(), "on: the game started");
        const Bytes first = p.QuickSave();
        const SaveTail t = ReadSaveTail(first.data(), first.size());
        const std::vector<SavedRule> rules = RulesOf(t);
        Check(t.state == ExtensionState::kRead && FindEntry(t.entries, kModVersionEntry) && rules.size() > 50,
              "on: the save has the options, " + std::to_string(rules.size()));
        const SavedRule* fixed = RuleOf(rules, kFixedRule);
        Check(fixed && fixed->number == 1, "on: the option fixed for the game is in force");
        Check(std::all_of(rules.begin(), rules.end(), [](const SavedRule& r) { return r.changedDay == 0; }),
              "on: no option changed yet");
        p.SwitchFirstSodSpOption();
        saved = p.QuickSave();
        for (const SavedRule& r : RulesOf(ReadSaveTail(saved.data(), saved.size())))
            if (r.changedDay != 0) switched += r.id;
        Check(switched.compare(0, 6, "sodsp.") == 0 && switched.find("sodsp.", 1) == std::string::npos,
              "on: the switched option is recorded with its day: " + switched);
    }
    if (saved.empty() || switched.empty()) return 1;
    const std::string otherSettings = BothGroups("fixRandHeroRandCreatures=0\n");
    {
        Player p(w, "load", otherSettings, &saved);
        Check(p.Start(), "load: the save loaded");
        Check(Has(p.Log(), std::string("save: the game's own options: ") + kFixedRule), "load: the log names the restored option");
        // The loading bar's last picture is full: 4 segments of the window, 7 of the save's map, 9 of advManager::open.
        Check(Has(p.Log(), "advManager::open: the loading bar at 20"), "load: the loading bar is full when the adventure opens");
        const Bytes again = p.QuickSave();
        const std::vector<SavedRule> old = RulesOf(ReadSaveTail(saved.data(), saved.size())),
                                     now = RulesOf(ReadSaveTail(again.data(), again.size()));
        const SavedRule* fixed = RuleOf(now, kFixedRule);
        Check(fixed && fixed->number == 1, "load: the save's value is in force, not the setting's");
        const SavedRule *was = RuleOf(old, switched), *is = RuleOf(now, switched);
        Check(was && is && was->number != is->number, "load: SoD_SP's option stays the player's setting");
        Check(Has(ReadText(p.Ini()), "fixRandHeroRandCreatures=0"), "load: h3_mod.ini is not changed");
        p.SwitchFirstSodSpOption();
        const Bytes third = p.QuickSave();
        const std::vector<SavedRule> last = RulesOf(ReadSaveTail(third.data(), third.size()));
        const SavedRule* changed = RuleOf(last, switched);
        Check(changed && is && changed->number != is->number, "load: SoD_SP's option is still changeable");
        Check(Has(ReadText(p.Ini()), "fixRandHeroRandCreatures=0"), "load: the setting stays after a change in the game");
    }
    {
        std::string settings;
        std::vector<SavedRule> then, after;
        {
            Player p(w, "kept", BothGroups(""), nullptr);
            Check(p.Start(), "kept: the game started");
            p.ReplaceHdSet();
            const Bytes save = p.QuickSave();
            then = RulesOf(ReadSaveTail(save.data(), save.size()));
            settings = ReadText(p.Ini());
        }
        {
            Player p(w, "kept_again", settings, nullptr);
            Check(p.Start(), "kept: a new game after a restart");
            const Bytes save = p.QuickSave();
            after = RulesOf(ReadSaveTail(save.data(), save.size()));
        }
        int changed = 0, lost = 0;
        for (const SavedRule& r : then) {
            const SavedRule* now = RuleOf(after, r.id);
            changed += r.changedDay != 0;
            lost += !now || now->number != r.number || now->text != r.text;
        }
        Check(!then.empty() && changed > 0 && lost == 0,
              "kept: every option as it was left, " + std::to_string(changed) + " changed in the game, " + std::to_string(lost) + " lost");
        Check(Has(settings, "Custom=1") && !Has(settings, "Own."), "kept: the new set is the player's own");
    }
    const SaveTail tail = ReadSaveTail(saved.data(), saved.size());
    {
        Bytes damaged = saved;
        damaged[tail.foreign.size() + (saved.size() - tail.foreign.size()) / 2] ^= 0x10;
        Player p(w, "damaged", otherSettings, &damaged);
        Check(p.Start(), "damaged: the save loaded");
        Check(Has(p.Log(), "the mod version's data is damaged"), "damaged: the log says so");
        const Bytes again = p.QuickSave();
        const SavedRule* fixed = nullptr;
        const std::vector<SavedRule> rules = RulesOf(ReadSaveTail(again.data(), again.size()));
        fixed = RuleOf(rules, kFixedRule);
        Check(fixed && fixed->number == 0, "damaged: the settings are in force and the next save is sound");
    }
    {
        Bytes newer = saved;
        constexpr size_t kOldestReaderAt = 18;
        uint8_t* chunk = newer.data() + tail.foreign.size();
        const size_t size = newer.size() - tail.foreign.size();
        h3::io::PutLe(chunk + kOldestReaderAt, uint16_t(kExtensionFormat + 1));
        h3::io::PutLe(chunk + size - 4, h3::res::Crc32(chunk, size - 4));
        Player p(w, "newer", otherSettings, &newer);
        Check(p.Start(), "newer: the save loaded");
        Check(Has(p.Log(), "needs a newer version"), "newer: the log says so");
        Check(EndsWith(p.QuickSave(), Bytes(chunk, chunk + size)), "newer: its chunk is in the next save as it was");
    }
    {
        Player p(w, "without", "", &saved);
        Check(p.Start(), "without: the save loaded with the groups off");
        Check(OnlyGameData(p.EndTurn()), "without: the autosave is the game's data only");
    }
    fs::path user;  // the smallest save of HD Mod
    uintmax_t least = UINTMAX_MAX;
    for (const fs::directory_entry& e : fs::recursive_directory_iterator(fs::path(w.gameDir) / "games", ec)) {
        const std::string ext = e.path().extension().string();
        if (!e.is_regular_file(ec) || (ext != ".GM1" && ext != ".gm1") || e.file_size(ec) >= least) continue;
        least = e.file_size(ec);
        user = e.path();
    }
    if (user.empty()) {
        std::printf("  hd: no saved games\n");
    } else {
        const Bytes file = ReadBytes(user), data = Unpacked(file);
        SaveGameState s;
        const int read = ReadSavedGame(data.data(), data.size(), SaveDialect::HdSodSp, s, nullptr, nullptr);
        Check(read == 0 && !s.hdTail.empty(),
              "hd: a save with HD's data, " + std::to_string(s.hdTail.size()) + " bytes");
        Player p(w, "hd", BothGroups(""), &file);
        Check(p.Start(), "hd: the save loaded");
        const Bytes again = p.QuickSave();
        const SaveTail t = ReadSaveTail(again.data(), again.size());
        Check(t.state == ExtensionState::kRead && EndsWith(t.foreign, s.hdTail),
              "hd: the next save has HD's data as it was, then ours");
    }
    if (!failures) fs::remove_all(w.root, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_save_extension_smoke <h3_game.exe>\n");
        return 2;
    }
    const int r = Run({fs::absolute(argv[1]).make_preferred().string(), test::OriginalDir(), "", {}});
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
