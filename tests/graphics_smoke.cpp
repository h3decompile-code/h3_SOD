// The graphics settings window in play (re/notes/gpu-output.md "The graphics window"): h3_game is started hidden with
// --control and an empty user folder and driven by clicks as a player's.
//   entries: every entry of the main menu and of its Options menu opens its window and comes back, by the mouse and by the
//          keys, at 800x600 and larger, 16 and 32 bits, over the running video, with the Russian MegaPack's menu; the menus
//          are then as before.
//   menu:  the window opens from the main menu; every row is changed and applied; the surface has the chosen size, the
//          store the chosen values; the question goes back by itself after its count-down; after each change the menu is,
//          pixel for pixel, the one of a game started anew with the same store (so the live change leaves nothing behind
//          and the store is used at the next start).
//   map:   the window opens from the system options of a running game; after a new size and after 32-bit colour the map
//          has no pixel that a game started with those settings does not show; a refusal brings the old size back; the
//          game's day and hero are the same.
//   start: the old rows of h3_mod.ini are carried over once; the command line goes over the store and does not change it;
//          a stored size that fits no monitor starts at one that does and stays stored.
//   filter: every filter of the list drawn by the output without an error; Ctrl with + and - of the numeric pad goes
//          through the list, stores the filter and writes its name over the picture for a moment.
//   cursor: the pointer as Windows' cursor (HD Mod's Graphics.SystemCursors): the cursor the window sets is the pointer
//          the game draws, pixel for pixel, at 16 and 32 bits; twice as large on a picture twice as large; none under a
//          quick view; none at all with the setting off.
//
//   h3_graphics_smoke <h3_game.exe> [entries|menu|map|start|sizes|filter|cursor|look]
//
// look (by hand, with H3_GRAPHICS_KEEP): pictures of the window, its lists, hints and question in both languages at two
// sizes, for the eye.
//
// H3_GRAPHICS_KEEP: a folder that keeps the pictures. Exit 0 passed, 1 failed, 77 skipped (no game data). The games run
// at Idle priority with H3_AV_MUTE=1, each killed by its own process handle when it runs out of time.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "smoke_widgets.h"
#include "test.h"

using app::control::Json;
namespace fs = std::filesystem;

namespace {

int failures = 0;
std::mutex printing;
void Check(bool ok, const std::string& what) {
    std::lock_guard<std::mutex> lock(printing);
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
std::string ReadFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    std::string Size() const { return std::to_string(w) + "x" + std::to_string(h); }
};
Picture ReadBmp(const fs::path& path) {
    const std::string s = ReadFile(path);
    Picture p;
    constexpr size_t kHeaders = 54;
    if (s.size() < kHeaders) return p;
    uint32_t bits = 0;
    int32_t w = 0, h = 0;
    std::memcpy(&bits, s.data() + 10, 4), std::memcpy(&w, s.data() + 18, 4), std::memcpy(&h, s.data() + 22, 4);
    const bool bottomUp = h > 0;
    h = std::abs(h);
    const size_t row = (size_t(w) * 3 + 3) & ~size_t(3);
    if (s.size() < bits + row * size_t(h)) return p;
    p.w = w, p.h = h;
    for (int y = 0; y < h; ++y) {
        const auto* c = reinterpret_cast<const uint8_t*>(s.data()) + bits + row * size_t(bottomUp ? h - 1 - y : y);
        for (int x = 0; x < w; ++x, c += 3) p.px.push_back(uint32_t(c[0] | c[1] << 8 | c[2] << 16));
    }
    return p;
}
std::string Difference(const Picture& a, const Picture& b) {
    if (a.px.empty() || a.px.size() != b.px.size()) return a.Size() + " and " + b.Size();
    size_t n = 0, first = 0;
    for (size_t i = a.px.size(); i-- > 0;)
        if (a.px[i] != b.px[i]) ++n, first = i;
    return n ? std::to_string(n) + " pixels, the first at " + std::to_string(first % size_t(a.w)) + "," +
                   std::to_string(first / size_t(a.w))
             : "";
}

struct Size {
    int w = 0, h = 0;
};

struct Setup {
    std::string gameExe, gameDir, exe, maps;
    fs::path root;
} setup;
constexpr const char* kMap = "All for One.h3m";

// The window's places (h3/ui/mods/graphics_window.cpp).
enum Row { kRenderer, kDisplay, kSize, kScale, kSmoothing, kColour, kPointer, kFades, kVsync, kFps };
constexpr int kControlX = 258 + 16, kRowsTop = 54, kRowH = 30, kFieldLast = 26, kListPad = 4, kListTexts = 500;  // the field's last line; its list
constexpr int RowY(int row) { return kRowsTop + row * kRowH; }
// The scale's slider: its arrows and knob are 16 wide, the knob runs over what is between them.
constexpr int kSliderX = 258, kSliderW = 238, kKnobW = 16, kScaleStep = 50;
// The main menu's Options and the entries behind it (h3/ui/menu/main_menu.cpp, the Russian pictures' places).
constexpr Size kOptionsAt = {637, 307}, kGraphicsAt = {626, 71}, kModsAt = {626, 218}, kCreditsAt = {626, 365}, kBackAt = {626, 511};
constexpr int kButtonsY = 478, kDefaultsX = 92, kApplyX = 288, kBackX = 484;

// The hint box of the window on an 800x600 screen, inside its frame.
constexpr int kWindowX = 112, kWindowY = 44, kHintLeft = kWindowX + 26, kHintRight = kWindowX + 550, kHintTop = kWindowY + 394,
              kHintBottom = kWindowY + 454;
template <class F>
int CountInHint(const Picture& p, F differs) {
    int n = 0;
    for (int y = kHintTop; y < kHintBottom; ++y)
        for (int x = kHintLeft; x < kHintRight; ++x) n += differs(size_t(y) * size_t(p.w) + size_t(x));
    return n;
}
int HintInk(const Picture& p) {
    if (p.Size() != "800x600") return 0;
    const auto ground = p.px[size_t(kHintTop) * size_t(p.w) + size_t(kHintLeft)];
    return CountInHint(p, [&](size_t i) { return p.px[i] != ground; });
}
bool SameHint(const Picture& a, const Picture& b) {
    return a.Size() == "800x600" && a.px.size() == b.px.size() &&
           CountInHint(a, [&](size_t i) { return a.px[i] != b.px[i]; }) == 0;
}

// The ink of the hint box where the window stands `dx`, `dy` further than on an 800x600 screen.
int CountInHintAt(const Picture& p, int dx, int dy) {
    int n = 0;
    const auto at = [&](int x, int y) { return p.px[size_t(y + dy) * size_t(p.w) + size_t(x + dx)]; };
    for (int y = kHintTop; y < kHintBottom; ++y)
        for (int x = kHintLeft; x < kHintRight; ++x) n += at(x, y) != at(kHintLeft, kHintTop);
    return n;
}

constexpr int kPatienceMs = 20000;
template <class F>
bool Within(F so) {
    for (const DWORD end = GetTickCount() + kPatienceMs;; Sleep(150)) {
        if (so()) return true;
        if (int32_t(end - GetTickCount()) <= 0) return false;
    }
}

class Game {
public:
    Game(const fs::path& user, const std::string& more, bool toMap) : user_(user) {
        std::error_code ec;
        fs::create_directories(user / "H3SOD_Data", ec);
        fs::create_directories(user / "Mods", ec);
        if (toMap) {  // new game, single scenario, begin: at 800x600 the clicks need no offset, larger ones are given it
            std::ofstream s(user / "script.txt");
            const std::string size = more.substr(0, more.find(' '));
            const int w = std::atoi(size.c_str()), h = std::atoi(size.c_str() + size.find('x') + 1);
            const auto click = [&](int x, int y) { s << "click " << x + (w - 800) / 2 << " " << y + (h - 600) / 2 << "\n"; };
            s << "wait 1500\n";
            click(620, 70);
            s << "wait 800\n";
            click(650, 70);
            s << "wait 2500\n";
            click(495, 553);
        }
        pipe_ = test::TempName("h3_graphics_smoke") + "_" + user.filename().string();
        const std::string args = Quote(setup.gameExe) + " --game " + Quote(setup.gameDir) + " --exe " + Quote(setup.exe) +
                                 " --user " + Quote(user.string()) + " --mods " + Quote((user / "Mods").string()) +
                                 " --maps " + Quote(setup.maps) + " --map " + Quote(kMap) +
                                 (toMap ? " --script " + Quote((user / "script.txt").string()) + " --resolution " : " ") + more +
                                 " --hidden " + (more.find("--sound") == std::string::npos ? "--nosound" : "--mute") + " --seed 1234 --log " + Quote((user / "game.log").string()) +
                                 " --time-limit 600000 --control " + pipe_;
        STARTUPINFOA si{};
        si.cb = sizeof si;
        std::vector<char> cl(args.begin(), args.end());
        cl.push_back(0);
        started_ = CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW,
                                  nullptr, nullptr, &si, &process_) != 0;
        std::string error;
        connected_ = started_ && client_.Connect(pipe_, 60000, &error);
    }
    ~Game() {
        if (!started_) return;
        if (connected_) Call("app.quit");
        if (WaitForSingleObject(process_.hProcess, 20000) != WAIT_OBJECT_0) {
            TerminateProcess(process_.hProcess, 1);
            WaitForSingleObject(process_.hProcess, 10000);
        }
        CloseHandle(process_.hProcess);
        CloseHandle(process_.hThread);
    }
    Json Call(const std::string& method, const Json& params = Json::Object()) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line, error;
        if (!connected_ || !client_.Call(request.Dump(), line, 30000, &error)) {
            connected_ = false;
            return Json();
        }
        const std::optional<Json> r = Json::Parse(line, &error);
        if (r && r->Find("error")) error_ = r->Find("error")->Dump();
        return r && r->Find("result") ? *r->Find("result") : Json();
    }
    bool Alive() const { return connected_; }
    void Key(const char* name) {
        Json k = Json::Object();
        k["key"] = name;
        Call("input.key", k);
        Sleep(300);
    }
    // press: the right button, "down" or "up"; nothing: a left click.
    void Mouse(const char* method, int x, int y, const char* press = nullptr) {
        Json p = Json::Object();
        p["x"] = x, p["y"] = y;
        if (press) p["button"] = "right", p["press"] = press;
        Call(method, p);
        Sleep(300);
    }
    std::string Top() {
        for (int tries = 0; tries < 200 && Alive(); ++tries, Sleep(100)) {
            const Json s = Call("ui.screen");
            if (s.IsNull() || !s.Find("waitingForInput")->AsBool() || s.Find("inputQueued")->AsInt() != 0) continue;
            const auto& windows = s.Find("windows")->Elements();
            if (windows.empty()) continue;
            const std::string c = windows.back().Find("class")->AsString();
            return c.substr(c.rfind(':') + 1);
        }
        return "";
    }
    // Waits for a top window of the class.
    bool WaitFor(const std::string& name, int ms = 20000) {
        for (const DWORD end = GetTickCount() + DWORD(ms); Alive() && int32_t(end - GetTickCount()) > 0; Sleep(150))
            if (Top() == name) return true;
        return false;
    }
    bool ReachMap() {
        for (int tries = 0; tries < 200 && Alive(); ++tries, Sleep(300)) {
            const Json s = Call("ui.screen");
            if (s.IsNull() || s.Find("screen")->AsString() != "adventure") continue;
            const std::string top = Top();
            if (top == "AdvWindow") return true;
            if (top == "DialogBox") Key("enter");
        }
        return false;
    }
    // Asked again while the game has no frame to give or the file cannot be read yet: said, since it should be rare.
    Picture Shot(const std::string& name) {
        const fs::path path = user_ / (name + ".bmp");
        Json p = Json::Object();
        p["path"] = path.string();
        Picture shot;
        Within([&] {
            const Json r = Call("ui.screenshot", p);
            shot = r.IsNull() ? Picture() : ReadBmp(path);
            if (shot.px.empty()) std::printf("  no picture %s (%s), once more\n", name.c_str(), r.IsNull() ? error_.c_str() : "the file");
            return !shot.px.empty() || !Alive();
        });
        return shot;
    }
    // What a change brings, waited for: a busy machine is late, and the store may be read while it is being written.
    bool Is(const std::string& key, const std::string& value) const {
        return Within([&] { return Stored(key) == value; });
    }
    bool ClientIs(const std::string& size) const {
        return Within([&] { return Client() == size; });
    }
    bool Sized(const std::string& name, const std::string& size) {
        return Within([&] { return Shot(name).Size() == size || !Alive(); }) && Alive();
    }
    // The screen with the pointer in a corner of the 800x600 that moves nothing.
    Picture Still(const std::string& name) {
        const Picture p = Shot(name);
        Mouse("input.move", rest_.w ? rest_.w : p.w - 96, p.h - 60);
        Top();
        return Shot(name);
    }
    void ClickInTop(int x, int y) {
        const Json s = Call("ui.screen");
        if (s.IsNull() || s.Find("windows")->Elements().empty()) return;
        const Picture p = Shot("click");
        const Json& top = s.Find("windows")->Elements().back();
        Mouse("input.click", (p.w - 800) / 2 + int(top.Find("x")->AsInt()) + x,
              (p.h - 600) / 2 + int(top.Find("y")->AsInt()) + y);
        Top();
    }
    // A point of the menus' 800x600.
    void ClickMenu(const char* method, Size at, const char* press = nullptr) {
        const Picture p = Shot("menu");
        Mouse(method, (p.w - 800) / 2 + at.w, (p.h - 600) / 2 + at.h, press);
    }
    // A button of the front window by its id: false when there is none.
    bool ClickWidget(int id) {
        const auto at = test::WidgetMiddle(Call("look.window"), id);
        if (at) ClickMenu("input.click", Size{at->first, at->second});
        else std::printf("  no widget %d in front\n", id);
        return at.has_value();
    }
    void OpenOptions() {
        if (Top() == "MainMenu") ClickMenu("input.click", kOptionsAt);
        Check(WaitFor("OptionsMenu"), "the main menu's Options open their menu");
    }
    void OpenFromMenu() {
        OpenOptions();
        ClickMenu("input.click", kGraphicsAt);
        Check(WaitFor("GraphicsWindow"), "its entry opens the window");
    }
    bool BackToMenu() {
        if (!WaitFor("OptionsMenu")) return false;
        Key("esc");
        return WaitFor("MainMenu");
    }
    void OpenFromGame() {
        Key("o");
        Check(WaitFor("SystemOptionsWindow"), "the system options open");
        ClickWidget(test::SystemOptionsId::kGraphics);
        Check(WaitFor("GraphicsWindow"), "their button opens the window");
    }
    // The system options with our row of buttons, found by their ids (the rows' order is not this check's): each answers
    // and the window is drawn again as it was after ours are closed.
    void CheckSystemOptions() {
        using Id = test::SystemOptionsId;
        Key("o");
        Check(WaitFor("SystemOptionsWindow"), "the system options open");
        const Picture before = Still("system");
        CheckBoxGaps(before);
        for (const auto& [id, name] : {std::pair<int, const char*>{Id::kGraphics, "GraphicsWindow"}, {Id::kMods, "ModsWindow"}}) {
            Check(ClickWidget(id), std::string("the plate of ") + name);
            Check(WaitFor(name), std::string("the plate opens ") + name);
            Key("esc");
            Check(WaitFor("SystemOptionsWindow"), "and it comes back");
            const std::string d = Difference(before, Still(std::string("system_") + name));
            Check(d.empty(), "drawn as before " + d);
        }
        for (const int id : {int(Id::kLoadGame), int(Id::kMainMenu), int(Id::kQuit)}) {
            ClickWidget(id);  // each asks first
            Check(WaitFor("DialogBox"), "the original's button asks");
            Key("esc");
            Check(WaitFor("SystemOptionsWindow"), "no: the options stay");
        }
        ClickWidget(Id::kReturn);
        Check(WaitFor("AdvWindow"), "the return button returns to the map");
    }
    void Toggle(Row row) { ClickInTop(kControlX, RowY(row) + kRowH / 2); }
    void Choose(Row row, int choice) {
        constexpr int kFieldTexts = 1002, kFieldStride = 4;  // GraphicsWindow's ids
        const auto field = test::WidgetMiddle(Call("look.window"), kFieldTexts + row * kFieldStride);
        Toggle(row);
        Check(WaitFor("ValueList"), "row " + std::to_string(row) + " opens its list");
        CheckListPlace(row);
        const auto value = test::WidgetMiddle(Call("look.window"), kListTexts);
        Check(field && value && std::abs(field->first - value->first) <= 1, "the value of row " + std::to_string(row) + " stands over its list's values");
        ClickWidget(kListTexts + choice);
    }
    // The list begins on the last line of its field (two lines were a double one, the long list covered its own field).
    void CheckListPlace(Row row) {
        const auto first = test::WidgetMiddle(Call("look.window"), kListTexts);
        const int in = first ? first->second - (kWindowY + RowY(row) + kFieldLast + kListPad) : -1;
        Check(in == 8 || in == 9 /* half of a row of 16 .. 19 */, "the list of row " + std::to_string(row) + " begins on its field's last line");
    }
    // Between two check boxes there is leather only: the background has the sockets of the original's boxes, and ours stood
    // beside them once, so that their lines were seen under the boxes.
    void CheckBoxGaps(const Picture& p) {
        constexpr int kBoxes[] = {235, 236, 237, 238, 241, 242, 252};  // the original's six, "Record the replay"
        constexpr int kHalfW = 16, kHalfH = 12, kLine = 90;            // a line's mean light; the leather has at most 76
        Json all = Json::Object();
        all["all"] = true;  // the pictures too
        const Json window = Call("look.window", all);
        std::vector<std::pair<int, int>> at;
        for (const int id : kBoxes)
            if (const auto m = test::WidgetMiddle(window, id)) at.push_back(*m);
        Check(at.size() == std::size(kBoxes), "the seven check boxes are there");
        for (size_t k = 0; k + 1 < at.size(); ++k)
            for (int y = at[k].second + kHalfH; y <= at[k + 1].second - kHalfH; ++y) {
                int light = 0;
                for (int x = at[k].first - kHalfW; x < at[k].first + kHalfW; ++x) {
                    const uint32_t c = p.px[size_t((p.h - 600) / 2 + y) * size_t(p.w) + size_t((p.w - 800) / 2 + x)];
                    light += int((c & 255) + (c >> 8 & 255) + (c >> 16 & 255)) / 3;
                }
                Check(light / (kHalfW * 2) < kLine, "a line between the check boxes " + std::to_string(k) + " and " + std::to_string(k + 1) + ", row " + std::to_string(y));
            }
    }
    void Apply() { ClickInTop(kApplyX, kButtonsY); }
    // The place in the window of the knob at a scale (in thousandths) of 1 .. `most`.
    static int KnobX(int scale, int most) {
        const int range = kSliderW - 3 * kKnobW, states = (most - 1000) / kScaleStep;
        return kSliderX + kKnobW + (scale - 1000) / kScaleStep * range / states + kKnobW / 2;
    }
    void SetScale(int scale, int most) { ClickInTop(KnobX(scale, most), RowY(kScale) + kRowH / 2); }
    // The knob taken at one scale and let go at another, by the window's own messages; `half`: told on the way.
    template <class F>
    void DragScale(int from, int to, int most, F half) {
        const auto at = [&](int scale) {
            RECT r{};
            GetClientRect(Window(), &r);
            const Picture p = Shot("drag");
            const int x = (p.w - 800) / 2 + kWindowX + KnobX(scale, most), y = (p.h - 600) / 2 + kWindowY + RowY(kScale) + kRowH / 2;
            return MAKELPARAM((x * 2 + 1) * r.right / (p.w * 2), (y * 2 + 1) * r.bottom / (p.h * 2));
        };
        const LPARAM first = at(from), middle = at((from + to) / 2 / kScaleStep * kScaleStep), last = at(to);
        PostMessageA(Window(), WM_MOUSEMOVE, 0, first), Sleep(300);
        PostMessageA(Window(), WM_LBUTTONDOWN, MK_LBUTTON, first), Sleep(300);
        PostMessageA(Window(), WM_MOUSEMOVE, MK_LBUTTON, middle), Sleep(500);
        half();
        PostMessageA(Window(), WM_MOUSEMOVE, MK_LBUTTON, last), Sleep(300);
        PostMessageA(Window(), WM_LBUTTONUP, 0, last), Sleep(300);
        Top();
    }
    // The player sizes the window by its edge: Windows tells when it begins and ends.
    void DragEdge(int w, int h) {
        SendMessageA(Window(), WM_ENTERSIZEMOVE, 0, 0);
        ClientSize(w, h);
        SendMessageA(Window(), WM_EXITSIZEMOVE, 0, 0);
        Sleep(1000);
        Top();
    }
    // The window stands over the new screen after a change that rebuilt it; then closed by "Back".
    bool WindowAgain(const std::string& name, const char* under) {
        const bool again = WaitFor("GraphicsWindow", 30000);
        Check(again, name + ": the window stays open after the change");
        Still("again_" + name);
        ClickInTop(kBackX, kButtonsY);
        return again && (std::string(under) == "MainMenu" ? BackToMenu() : WaitFor(under));
    }
    std::string Stored(const std::string& key) const {
        const std::string text = "\n" + ReadFile(user_ / "H3SOD_Data" / "h3_game.ini");
        const size_t at = text.find("\n" + key + "=");
        if (at == std::string::npos) return "";
        const size_t from = at + key.size() + 2;
        return text.substr(from, text.find_first_of("\r\n", from) - from);
    }
    // The hidden window itself: what Windows would send it.
    HWND Window() const {
        struct Search {
            DWORD id;
            HWND found;
        } search{process_.dwProcessId, nullptr};
        EnumWindows(
            [](HWND h, LPARAM p) -> BOOL {
                auto& s = *reinterpret_cast<Search*>(p);
                char name[64] = "";
                DWORD id = 0;
                GetWindowThreadProcessId(h, &id);
                GetClassNameA(h, name, sizeof name);
                if (id == s.id && std::strcmp(name, "IME") != 0 && std::strncmp(name, "MSCTF", 5) != 0) {
                    RECT r;
                    GetClientRect(h, &r);
                    if (r.right >= 640) s.found = h;
                }
                return TRUE;
            },
            LPARAM(&search));
        return search.found;
    }
    void AltEnter() {
        constexpr LPARAM kAltHeld = 1 << 29, kEnterScan = 0x1c << 16;
        PostMessageA(Window(), WM_SYSKEYDOWN, VK_RETURN, kAltHeld | kEnterScan | 1);
        Sleep(1000);
        Top();
    }
    // Ctrl with + or - of the numeric pad.
    void FilterKey(bool next) {
        constexpr LPARAM kPlusScan = 0x4e << 16, kMinusScan = 0x4a << 16;
        PostMessageA(Window(), WM_KEYDOWN, next ? VK_ADD : VK_SUBTRACT, (next ? kPlusScan : kMinusScan) | 1);
    }
    // A click at a point of the client area.
    void ClickWindow(int x, int y) {
        for (const UINT m : {WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP}) {
            PostMessageA(Window(), m, m == WM_LBUTTONDOWN ? MK_LBUTTON : 0, MAKELPARAM(x, y));
            Sleep(300);
        }
        Top();
    }
    // Enter with the hand still on the mouse: small moves about a point of the 800x600 picture while the screen is
    // made again.
    void PressEnterMoving(int x, int y) {
        constexpr LPARAM kEnterScan = 0x1c << 16;
        constexpr int kMoves = 60, kEvery = 30;
        RECT r{};
        GetClientRect(Window(), &r);
        PostMessageA(Window(), WM_KEYDOWN, VK_RETURN, kEnterScan | 1);
        PostMessageA(Window(), WM_KEYUP, VK_RETURN, kEnterScan | 1);
        for (int i = 0; i < kMoves; ++i, Sleep(kEvery))
            PostMessageA(Window(), WM_MOUSEMOVE, 0, MAKELPARAM((x + i % 5) * r.right / 800, y * r.bottom / 600));
        Top();
    }
    // The cursor the window sets when Windows asks for one, as a picture of `size` x `size`; empty: none.
    struct Cursor {
        int w = 0, h = 0, hotX = 0, hotY = 0;
        std::vector<uint32_t> px;  // 0xAARRGGBB
    };
    Cursor AskCursor() const {
        Cursor c;
        const HWND window = Window();
        const DWORD thread = GetWindowThreadProcessId(window, nullptr);
        DWORD_PTR answer = 0;
        constexpr UINT kPatience = 10000;
        if (!window) return c;
        // Attached first: the two threads have one cursor then, the one the game's thread sets.
        AttachThreadInput(GetCurrentThreadId(), thread, TRUE);
        const bool asked = SendMessageTimeoutA(window, WM_SETCURSOR, WPARAM(window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE), SMTO_NORMAL,
                                               kPatience, &answer) != 0;
        const HCURSOR shown = asked ? GetCursor() : nullptr;
        ICONINFO info{};
        if (shown && GetIconInfo(shown, &info)) {
            BITMAP b{};
            if (info.hbmColor && GetObjectA(info.hbmColor, sizeof b, &b)) {
                c.w = b.bmWidth, c.h = b.bmHeight, c.hotX = int(info.xHotspot), c.hotY = int(info.yHotspot);
                c.px.resize(size_t(c.w) * size_t(c.h));
                BITMAPINFO i{};
                i.bmiHeader = {sizeof i.bmiHeader, c.w, -c.h, 1, 32, BI_RGB};
                HDC dc = GetDC(nullptr);
                GetDIBits(dc, info.hbmColor, 0, UINT(c.h), c.px.data(), &i, DIB_RGB_COLORS);
                ReleaseDC(nullptr, dc);
            }
            if (info.hbmColor) DeleteObject(info.hbmColor);
            if (info.hbmMask) DeleteObject(info.hbmMask);
        }
        AttachThreadInput(GetCurrentThreadId(), thread, FALSE);
        return c;
    }
    bool WaitForCursor(bool wanted) const {
        for (const DWORD end = GetTickCount() + 20000; int32_t(end - GetTickCount()) > 0; Sleep(150))
            if (AskCursor().px.empty() != wanted) return true;
        return false;
    }
    void RightButton(bool down, int x, int y) {
        PostMessageA(Window(), down ? WM_RBUTTONDOWN : WM_RBUTTONUP, down ? MK_RBUTTON : 0, MAKELPARAM(x, y));
    }
    void ClientSize(int w, int h) {
        RECT all{}, client{};
        GetWindowRect(Window(), &all), GetClientRect(Window(), &client);
        SetWindowPos(Window(), nullptr, 0, 0, w + all.right - all.left - client.right, h + all.bottom - all.top - client.bottom,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Top();
    }
    std::string Client() const {
        RECT r{};
        GetClientRect(Window(), &r);
        return std::to_string(r.right) + "x" + std::to_string(r.bottom);
    }
    std::string Log() const { return ReadFile(user_ / "game.log"); }

private:
    fs::path user_;
    std::string pipe_;
    app::control::PipeClient client_;
    PROCESS_INFORMATION process_{};
    bool started_ = false, connected_ = false;
    int id_ = 0;
    std::string error_;  // the last refusal

public:
    Size rest_;  // Still: another place for the pointer
};

// The menu of a game started anew with a copy of the store.
Picture RestartedMenu(const fs::path& user, const std::string& name) {
    const fs::path copy = setup.root / (user.filename().string() + "_" + name);
    std::error_code ec;
    fs::create_directories(copy, ec);
    fs::copy(user / "H3SOD_Data", copy / "H3SOD_Data", fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    Game game(copy, "", false);
    Check(game.WaitFor("MainMenu"), name + ": the restarted game's menu");
    return game.Still("menu");
}

std::string Monitor() {
    return std::to_string(GetSystemMetrics(SM_CXSCREEN)) + "x" + std::to_string(GetSystemMetrics(SM_CYSCREEN));
}

Size MonitorSize() {
    return {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}
std::string Text(Size s) { return std::to_string(s.w) + "x" + std::to_string(s.h); }
std::string Number(int scale) {
    char t[16];
    std::snprintf(t, sizeof t, "%g", scale / 1000.0);
    return t;
}
// The settings on this monitor, worked out apart from the game (app/gpu_layout.h): the largest scale (800x600 is left),
// the recommended one (the desktop's; unscaled 1, or 2 over 1600 lines) and the game's size at a scale.
int MostScale(Size s) { return std::max(1000, std::min(s.w * 1000 / 800, s.h * 1000 / 600) / kScaleStep * kScaleStep); }
Size GameAt(Size s, int scale) { return {int(double(s.w) * 1000 / scale + 0.5), int(double(s.h) * 1000 / scale + 0.5)}; }
int RecommendedScale() {
    const Size m = MonitorSize();
    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    const int wanted = dpi > 96 ? (dpi * 1000 / 96 + kScaleStep / 2) / kScaleStep * kScaleStep : m.h > 1600 ? 2000 : 1000;
    return std::min(wanted, MostScale(m));
}
std::string Recommended() { return Text(GameAt(MonitorSize(), RecommendedScale())); }

// How many sizes the list offers (WindowSizes, app/gpu_layout.h): the usual ones that fit the desktop's room, and `own`.
int OfferedSizes(Size own) {
    RECT work{}, frame{};
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    const int w = work.right - work.left - (frame.right - frame.left), h = work.bottom - work.top - (frame.bottom - frame.top);
    std::vector<std::string> all = {"800x600", Text(own)};
    constexpr int kUsual[][2] = {{1024, 768}, {1200, 900},  {1280, 720},  {1280, 800},  {1366, 768},  {1440, 900},
                                 {1600, 900}, {1600, 1200}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}};
    for (const auto& s : kUsual)
        if (s[0] <= w && s[1] <= h) all.push_back(Text({s[0], s[1]}));
    std::sort(all.begin(), all.end());
    return int(std::unique(all.begin(), all.end()) - all.begin());
}

// The frame counter: letters of the game's light text colour, each with a black line round it, equally far from the
// left and the upper edge.
bool CounterSeen(const Picture& p) {
    const auto at = [&](int x, int y) { return p.px[size_t(y * p.w + x)] & 0xf8f8f8; };
    constexpr int kGap = 16;
    int letters = 0, lined = 0, left = p.w, top = p.h;
    for (int y = kGap - 4; y < 36; ++y)
        for (int x = kGap - 4; x < 76; ++x) {
            const auto c = at(x, y);
            if ((c >> 16) < 0xf0 || ((c >> 8) & 0xff) < 0xe0 || (c & 0xff) < 0xc8) continue;
            ++letters, left = std::min(left, x), top = std::min(top, y);
            bool line = true;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) line = line && (at(x + dx, y + dy) == 0 || at(x + dx, y + dy) == c);
            lined += line;
        }
    return letters > 40 && lined == letters && left == kGap && top == kGap;
}

// Until the counter is there (or gone); `move`: the pointer goes between two rows meanwhile, for frames to count.
bool WaitCounter(Game& game, const std::string& name, bool wanted, bool move = false) {
    constexpr DWORD kPatience = 30000;
    int i = 0;
    for (const DWORD end = GetTickCount() + kPatience; game.Alive() && int32_t(end - GetTickCount()) > 0; ++i, Sleep(60)) {
        if (move) {
            Json to = Json::Object();
            to["x"] = kWindowX + kControlX, to["y"] = kWindowY + RowY(i % 2 ? kColour : kPointer) + kRowH / 2;
            game.Call("input.move", to);
        }
        if (CounterSeen(game.Shot(name)) == wanted) return true;
    }
    return false;
}

void Menu() {
    const fs::path user = setup.root / "menu";
    Game game(user, "", false);
    if (!game.WaitFor("MainMenu", 60000)) return Check(false, "the main menu opens");
    const Picture first = game.Still("first");
    Check(first.Size() == "800x600", "the first start is " + first.Size());
    Check(game.Stored("WindowSize").empty() && game.Stored("FullScale").empty(), "nothing is stored yet");

    game.OpenFromMenu();
    Check(game.Sized("window_800", "800x600"), "the window's picture");
    // An option clicked (changed, then changed back): the hint under the pointer stays (the box went empty until the
    // mouse moved, seen by the player).
    game.Mouse("input.move", kWindowX + kControlX, kWindowY + RowY(kColour) + kRowH / 2);
    game.Top();
    const Picture hovered = game.Shot("hint_hover");
    Check(HintInk(hovered) > 0, "an option under the pointer has a hint");
    for (const char* name : {"hint_changed", "hint_back"}) {
        game.Toggle(kColour);
        Check(SameHint(hovered, game.Shot(name)), std::string("the hint stays after a click: ") + name);
    }
    game.Choose(kSize, 1);
    game.ClickInTop(kBackX, kButtonsY);
    Check(game.BackToMenu() && Difference(first, game.Still("back")).empty(), "Back drops the choice and leaves nothing");

    // 1024x768: a window of that size, the game's size too.
    game.OpenFromMenu();
    game.Choose(kSize, 1);
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "a new size asks whether to keep it");
    Check(game.Sized("keep", "1024x768"), "the surface is " + game.Shot("keep").Size());
    Check(game.ClientIs("1024x768"), "the window's inside is " + game.Client());
    Check(game.Stored("WindowSize").empty(), "not stored before the answer");
    game.Key("enter");
    Check(game.WindowAgain(std::to_string(__LINE__), "MainMenu") && game.Is("WindowSize", "1024x768"), "kept and stored: " + game.Stored("WindowSize"));
    Picture now = game.Still("menu_1024");
    std::string d = Difference(RestartedMenu(user, "restart_1024"), now);
    Check(d.empty(), "the menu at 1024x768 is the restarted one's " + d);

    game.OpenFromMenu();
    game.Toggle(kColour);
    game.Apply();
    Check(game.WindowAgain(std::to_string(__LINE__), "MainMenu") && game.Is("ColorDepth", "32"), "32-bit colour is stored without a question");
    now = game.Still("menu_1024_32");
    d = Difference(RestartedMenu(user, "restart_32"), now);
    Check(d.empty(), "the 32-bit menu is the restarted one's " + d);

    // The window at a scale, set by dragging the knob: 1200x900 at 1.5 is the original's 800x600.
    game.OpenFromMenu();
    game.Choose(kSize, 2);
    game.Mouse("input.move", 112 + kWindowX + Game::KnobX(1000, 1500), 84 + kWindowY + RowY(kScale) + kRowH / 2);
    game.Top();
    const Picture before = game.Shot("slider_hover");
    game.DragScale(1000, 1500, 1500, [&] {
        const Picture half = game.Shot("slider_half");
        Check(CountInHintAt(half, 112, 84) > 0 && !Difference(before, half).empty(), "the hint is there while the knob is held");
    });
    game.Shot("slider_let_go");
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the scale asks");
    Check(game.Sized("keep_scale", "800x600") && game.ClientIs("1200x900"),
          "1200x900 at 1.5: the game is " + game.Shot("keep_scale").Size() + ", the window " + game.Client());
    game.Key("enter");
    Check(game.WindowAgain("scale", "MainMenu") && game.Is("WindowSize", "1200x900") && game.Is("WindowScale", "1.5"),
          "the scale is stored: " + game.Stored("WindowScale"));
    game.OpenOptions();
    game.ClickWindow(kGraphicsAt.w * 3 / 2, kGraphicsAt.h * 3 / 2);
    Check(game.WaitFor("GraphicsWindow"), "a click at 1.5 reaches the button under it");
    // The counter and the smoothing at once, without a question or a restart.
    Check(!CounterSeen(game.Shot("no_counter")), "no frame counter yet");
    game.Choose(kSmoothing, 2);
    game.Toggle(kFps);
    game.Apply();
    Check(game.WaitFor("GraphicsWindow"), "they leave the window open");
    Check(game.Is("Filter", "linear") && game.Is("Fps", "1"), "smoothing and counter are stored");
    // counted over a second of a changing picture: the hint's
    Check(WaitCounter(game, "counter", true, true), "the frame counter is seen");
    game.Toggle(kFps);
    game.Apply();
    Check(WaitCounter(game, "counter_gone", false) && game.Is("Fps", "0"), "and gone again");
    game.ClickInTop(kBackX, kButtonsY);
    // Sized by its edge: at first the old picture, then the game's of the new size at the same scale.
    game.DragEdge(1500, 1050);
    Check(game.WaitFor("OptionsMenu") && game.Sized("edge", "1000x700") && game.ClientIs("1500x1050"),
          "the window sized by its edge: the game is " + game.Shot("edge").Size() + " in " + game.Client());
    Check(game.Is("WindowSize", "1500x1050"), "and is stored: " + game.Stored("WindowSize"));

    // The full screen: the monitor's size at a scale of its own.
    const Size monitor = MonitorSize();
    const int most = MostScale(monitor), scale = std::min(1500, most);
    game.OpenFromMenu();
    game.Choose(kDisplay, 1);
    game.Still("full_chosen");
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the full screen asks");
    Check(game.Sized("keep_full", Monitor()) && game.ClientIs(Monitor()), "at 1 the surface is " + game.Shot("keep_full").Size());
    const DWORD asked = GetTickCount();
    Check(game.WaitFor("GraphicsWindow", 30000), "no answer closes the question");
    const DWORD took = GetTickCount() - asked;
    game.ClickInTop(kBackX, kButtonsY);
    Check(took > 10000 && took < 20000, "after its count-down (" + std::to_string(took) + " ms)");
    Check(game.Is("Display", "window") && game.ClientIs("1500x1050"), "the refused mode is not stored: " + game.Client());
    game.OpenFromMenu();
    game.Choose(kDisplay, 1);
    game.SetScale(scale, most);
    game.Shot("full_scale_chosen");
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the full screen at a scale asks");
    game.Key("enter");
    const Size large = GameAt(monitor, scale);
    Check(game.WindowAgain("full_scale", "MainMenu") && game.Sized("full_scale", Text(large)),
          "the full screen at " + Number(scale) + " draws " + game.Shot("full_scale").Size());
    Check(game.Is("Display", "full") && game.Is("FullScale", Number(scale)) && game.Is("WindowScale", "1.5"),
          "its scale is stored apart from the window's");
    Check(game.ClientIs(Monitor()), "the window covers the monitor: " + game.Client());
    game.OpenOptions();
    game.ClickWindow(((large.w - 800) / 2 + kGraphicsAt.w) * monitor.w / large.w, ((large.h - 600) / 2 + kGraphicsAt.h) * monitor.h / large.h);
    Check(game.WaitFor("GraphicsWindow"), "a click on the scaled picture reaches the button");
    game.ClickInTop(kBackX, kButtonsY);
    game.AltEnter();
    Check(game.WaitFor("OptionsMenu") && game.Is("Display", "window") && game.ClientIs("1500x1050") && game.Sized("alt_window", "1000x700"),
          "Alt+Enter: a window of " + game.Client() + ", the game " + game.Shot("alt_window").Size());
    game.AltEnter();
    Check(game.WaitFor("OptionsMenu") && game.Is("Display", "full") && game.ClientIs(Monitor()) && game.Sized("alt_full", Text(large)),
          "Alt+Enter again: the full screen, the game " + game.Shot("alt_full").Size());
    // Alt+Enter over the graphics window is taken over by its rows: another row applied leaves the new mode alone.
    game.OpenFromMenu();
    game.AltEnter();
    game.Toggle(kFps);
    game.Apply();
    Check(game.WaitFor("GraphicsWindow", 5000) && game.Is("Display", "window") && game.ClientIs("1500x1050") && game.Is("Fps", "1"),
          "Alt+Enter over the graphics window, then another row applied: still " + game.Stored("Display") + ", " + game.Client());
    game.AltEnter();
    game.Toggle(kFps);
    game.Apply();
    Check(game.WaitFor("GraphicsWindow", 5000) && game.Is("Display", "full") && game.ClientIs(Monitor()) && game.Is("Fps", "0"),
          "and back: " + game.Stored("Display") + ", " + game.Client());
    game.ClickInTop(kBackX, kButtonsY);
    Check(game.WaitFor("OptionsMenu"), "the menu is under it");
    // Direct3D 11, where the computer has it, and back to GDI.
    game.OpenFromMenu();
    game.Choose(kRenderer, 1);
    game.Toggle(kVsync);
    game.Apply();
    const std::string mode = game.Stored("Mode");
    Check(mode == "d3d11" || game.Log().find("Direct3D") != std::string::npos, "the output is " + mode);
    if (mode == "d3d11") Check(game.Is("VSync", "0"), "vsync is stored");
    game.ClickInTop(kBackX, kButtonsY);
    game.OpenFromMenu();
    game.Choose(kDisplay, 0);
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the window asks");
    game.Key("enter");
    game.WindowAgain("window", "MainMenu");
    game.OpenFromMenu();
    game.ClickInTop(kDefaultsX, kButtonsY);
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the defaults change the picture");
    game.Key("enter");
    Check(game.WindowAgain(std::to_string(__LINE__), "MainMenu") && game.Is("Mode", mode) && game.Is("FullScale", Number(RecommendedScale())) &&
              game.Is("ColorDepth", "32") && game.Is("Display", "full"),
          "the defaults are stored: the recommended " + game.Stored("FullScale"));
    const Picture defaults = game.Still("defaults");
    Check(defaults.Size() == Recommended(), "the defaults' surface is " + defaults.Size());
    // A first start as the player's: the same picture, nothing stored.
    {
        const fs::path fresh = setup.root / "menu_recommended";
        Game started(fresh, "--recommended-output", false);
        Check(started.WaitFor("MainMenu", 60000), "the recommended first start opens the menu");
        d = Difference(defaults, started.Still("menu"));
        Check(d.empty(), "the first start's menu is the defaults' one " + d);
        Check(started.Client() == Monitor(), "its window covers the monitor: " + started.Client());
        Check(started.Stored("FullScale").empty(), "the first start stores nothing");
    }
    // The player's first start has HD Mod and SoD_SP on; the menu is HD's.
    {
        const fs::path fresh = setup.root / "menu_first_start";
        Game started(fresh, "--recommended-output --first-start", false);
        Check(started.WaitFor("MainMenu", 60000), "the player's first start opens the menu");
        std::ifstream in(fresh / "H3SOD_Data" / "h3_mod.ini");
        std::map<std::string, std::string> on;
        std::string section;
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line[0] == '[') section = line;
            if (line.rfind("Enabled=", 0) == 0) on[section] = line.substr(8);
        }
        Check(on["[Mod.hd]"] == "1" && on["[Mod.sodsp]"] == "1", "the first start has HD Mod and SoD_SP on");
        Check(!Difference(defaults, started.Still("menu_first")).empty(), "the first start's menu is HD's");
    }
    // A size typed by hand: one out of the limits is refused, then 1111x777.
    game.OpenFromMenu();
    game.Choose(kDisplay, 0);
    const std::string stored = game.Stored("WindowSize");
    game.Choose(kSize, OfferedSizes({std::atoi(stored.c_str()), std::atoi(stored.c_str() + stored.find('x') + 1)}));
    Check(game.WaitFor("EntryWindow"), "the list's last line opens the entry");
    const auto type = [&](const char* keys) {
        for (; *keys; ++keys) game.Key(std::string(1, *keys).c_str()), game.Top();  // each key taken
    };
    type("700");
    game.Key("space");
    type("500");
    game.Still("entry_typed");
    game.Key("enter");
    Check(game.WaitFor("EntryWindow"), "700x500 is refused");
    game.Still("entry_refused");
    for (int i = 0; i < 7; ++i) game.Key("backspace"), game.Top();
    type("1111x777");
    game.Key("enter");
    Check(game.WaitFor("GraphicsWindow"), "1111x777 is taken");
    game.SetScale(1000, MostScale({1111, 777}));
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the typed size asks");
    game.Key("enter");
    Check(game.WindowAgain("typed", "MainMenu") && game.Is("WindowSize", "1111x777") && game.Sized("typed", "1111x777"),
          "the typed size is in force and stored: " + game.Stored("WindowSize"));
    // Back to the original's screen.
    game.OpenFromMenu();
    game.Choose(kSize, 0);
    game.Toggle(kColour);
    if (mode == "d3d11") game.Choose(kRenderer, 0);
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the original's screen asks");
    game.Key("enter");
    Check(game.WindowAgain(std::to_string(__LINE__), "MainMenu") && game.Is("Mode", "gdi") && game.Is("WindowSize", "800x600") &&
              game.Is("WindowScale", "1") && game.Is("ColorDepth", "16") && game.Is("Display", "window"),
          "the original's screen is stored");
    d = Difference(first, game.Still("original"));
    Check(d.empty(), "the menu is the first one " + d);
    Check(game.Alive(), "the game still runs");
}

constexpr int kReference = 24, kAfter = 12;
std::vector<Picture> Shots(Game& game, const std::string& name, int count) {
    game.Still(name);
    std::vector<Picture> r;
    for (int i = 0; i < count; ++i, Sleep(230)) r.push_back(game.Shot(name + "_" + std::to_string(i)));
    return r;
}
// The pixels that stay in every picture of `after` with a colour none of `reference` has; the pointer's place excepted.
std::vector<size_t> StrangePixels(const std::vector<Picture>& reference, const std::vector<Picture>& after) {
    const Picture& a = after[0];
    std::vector<size_t> strange;
    for (size_t i = 0; i < a.px.size(); ++i) {
        const int x = int(i) % a.w, y = int(i) / a.w;
        if (x >= a.w - 96 && x < a.w - 64 && y >= a.h - 60 && y < a.h - 28) continue;
        const auto same = [&](const Picture& p) { return p.px[i] == a.px[i]; };
        if (std::any_of(reference.begin(), reference.end(), same) || !std::all_of(after.begin(), after.end(), same)) continue;
        strange.push_back(i);
    }
    return strange;
}
// The strange pixels as text, "" for none. A colour the reference has not shown is looked for in a longer look at
// another started game (`more`: its size and colours): an object of the map may hold one phase of its animation for
// longer than the pictures took. What a change left on the screen by mistake is in no picture of a started game.
std::string Strange(const std::vector<Picture>& reference, const std::vector<Picture>& after, const std::string& name, const std::string& more) {
    const Picture& a = after[0];
    if (a.px.empty() || reference.empty()) return "no pictures";
    for (const std::vector<Picture>* all : {&reference, &after})
        for (const Picture& p : *all)
            if (p.Size() != a.Size()) return "other sizes";
    std::vector<size_t> strange = StrangePixels(reference, after);
    if (strange.empty()) return "";
    const auto text = [&] {
        return std::to_string(strange.size()) + " pixels, the first at " + std::to_string(strange[0] % size_t(a.w)) + "," +
               std::to_string(strange[0] / size_t(a.w));
    };
    constexpr int kMore = 240, kEvery = 100;
    std::printf("  %s: %s: looked for in a started game\n", name.c_str(), text().c_str());
    Game game(setup.root / (name + "_more"), more, true);
    if (!game.ReachMap()) return text() + ", no second look";
    game.Still("map");
    for (int k = 1; k <= kMore; ++k, Sleep(kEvery)) {
        const Picture p = game.Shot("map_more");
        if (p.Size() != a.Size()) return text() + ", the second look is " + p.Size();
        strange.erase(std::remove_if(strange.begin(), strange.end(), [&](size_t i) { return p.px[i] == a.px[i]; }), strange.end());
        if (strange.empty()) return std::printf("  %s: all found by its picture %d\n", name.c_str(), k), "";
    }
    return text();
}

void Map() {
    std::vector<Picture> large, deep;
    std::string state;
    // The full screen at a scale: 1707x1067 on a monitor of 2560x1600 at 1.5.
    const Size monitor = MonitorSize();
    const int most = MostScale(monitor), scale = std::min(1500, most);
    const std::string big = Text(GameAt(monitor, scale));
    const auto reference = [](const char* name, const std::string& more, std::vector<Picture>& out) {
        Game game(setup.root / name, more, true);
        if (game.ReachMap()) out = Shots(game, "map", kReference);
    };
    std::thread other([&] {
        reference("map_large", big + " --color-depth 16", large);
        reference("map_large_32", big + " --color-depth 32", deep);
    });
    {
        Game game(setup.root / "map", "800x600", true);
        const bool reached = game.ReachMap();
        Check(reached, "the map opens");
        const std::vector<Picture> small = reached ? Shots(game, "small", kReference) : std::vector<Picture>();
        std::string strange;
        const auto full = [&](bool on) {
            game.OpenFromGame();
            game.Choose(kDisplay, on);
            if (on) game.SetScale(scale, most);
            game.Still("window_in_game");
            game.Apply();
            Check(game.WaitFor("KeepWindow"), "the question over the map");
        };
        if (reached) {
            game.Shot("before");
            game.CheckSystemOptions();
            full(true);
            Check(game.Sized("keep", big), "the surface is " + game.Shot("keep").Size());
            game.Key("enter");
            Check(game.WindowAgain("map", "AdvWindow"), "the map again");
            const std::vector<Picture> after = Shots(game, "large", kAfter);
            game.OpenFromGame();
            game.Toggle(kColour);
            game.Apply();
            Check(game.WindowAgain("map32", "AdvWindow"), "32-bit colour returns to the map");
            const std::vector<Picture> after32 = Shots(game, "large32", kAfter);
            game.OpenFromGame();  // back to 16 bits and refuse a size
            game.Still("window_large_32");
            game.Toggle(kColour);
            game.Apply();
            game.WindowAgain("map16", "AdvWindow");
            other.join();
            strange = Strange(large, after, "large", big + " --color-depth 16");
            Check(strange.empty(), "the map at " + big + " is a started game's " + strange);
            strange = Strange(deep, after32, "large32", big + " --color-depth 32");
            Check(strange.empty(), "the 32-bit map is a started game's " + strange);
            full(false);
            Check(game.Sized("keep_small", "800x600"), "the small surface");
            const std::vector<Picture> back = [&] {
                game.Key("enter");
                game.WindowAgain("map_small", "AdvWindow");
                return Shots(game, "small_again", kAfter);
            }();
            strange = Strange(small, back, "small", "800x600");
            Check(strange.empty(), "the map at 800x600 is the first one " + strange);
            full(true);
            game.Key("esc");
            Check(game.WindowAgain("refused", "AdvWindow") && game.Sized("refused", "800x600"), "a refusal brings the old size back");
            Check(game.Is("Display", "window"), "and stores nothing: " + game.Stored("Display"));
            // the counter over the map, and out of the game's own buffer when it goes
            game.OpenFromGame();
            game.Toggle(kFps);
            game.Apply();
            game.ClickInTop(kBackX, kButtonsY);
            game.Key("esc");
            Check(game.WaitFor("AdvWindow"), "back on the map with the counter");
            Check(WaitCounter(game, "map_counter", true), "the frame counter over the map");
            game.OpenFromGame();
            game.Toggle(kFps);
            game.Apply();
            game.ClickInTop(kBackX, kButtonsY);
            game.Key("esc");
            Check(game.WaitFor("AdvWindow") && WaitCounter(game, "map_no_counter", false), "goes with its row");
            // every screen of the game after the changes
            game.Key("k");
            Check(game.WaitFor("OverviewWindow"), "the overview opens");
            game.Key("enter");
            Check(game.WaitFor("AdvWindow"), "and closes");
        }
        Check(game.Alive(), "the game still runs");
    }
    if (other.joinable()) other.join();
}

void Start() {
    const auto store = [](const fs::path& user, const char* file, const char* text) {
        std::error_code ec;
        fs::create_directories(user / "H3SOD_Data", ec);
        std::ofstream(user / "H3SOD_Data" / file, std::ios::binary) << text;
    };
    {
        const fs::path user = setup.root / "carried";
        store(user, "h3_mod.ini", "[Mod.hd]\nEnabled=1\nPreset=hd\nCustom=1\nValues=all\nresolution=r1024x768\ntrueColour=1\n");
        store(user, "h3_game.ini", "; mine\r\n[Output]\r\nFilter=nearest\r\n");
        Game game(user, "", false);
        Check(game.WaitFor("MainMenu", 60000) && game.Sized("menu", "1024x768"), "the old rows' size is in force");
        Check(game.Is("Resolution", "1024x768") && game.Is("ColorDepth", "32") && game.Is("Filter", "nearest"),
              "and carried over to the new store");
        Check(ReadFile(user / "H3SOD_Data" / "h3_game.ini").find("; mine\r\n") == 0, "whose other lines stay");
        // HD's folders beside Common: the corrected pictures and the Russian fonts (the game's data is Russian)
        const std::string log = game.Log();
        Check(log.find(" in Fix.Cosmetic") != std::string::npos && log.find(" 0 in Fix.Cosmetic") == std::string::npos &&
                  log.find(" 0 in Rus.Fonts") == std::string::npos,
              "HD's corrected pictures and Russian fonts are in use");
    }
    {
        const fs::path user = setup.root / "override";
        const char* text = "[Output]\r\nResolution=1280x720\r\nColorDepth=32\r\nDisplay=window\r\n";
        store(user, "h3_game.ini", text);
        Game game(user, "--resolution 1024x768 --color-depth 16", false);
        Check(game.WaitFor("MainMenu", 60000) && game.Sized("menu", "1024x768"), "the command line's size");
        // (the original's preferences go into a section of their own after it)
        const std::string now = ReadFile(user / "H3SOD_Data" / "h3_game.ini"), before = text;
        Check(now.compare(0, before.size(), before) == 0 && (now.size() == before.size() || now.compare(before.size(), 1, "[") == 0),
              "the store stays as it was");
        game.OpenFromMenu();
        game.Choose(kSmoothing, 0);
        game.Apply();
        // the old size as the new keys have it: the window enlarged by the desktop's scale, and no line of the old key
        const bool stored = game.Is("Filter", "nearest");
        const std::string size = game.Stored("WindowSize"), scale = game.Stored("WindowScale");
        const int w = std::atoi(size.c_str());
        Check(stored && int(w / std::atof(scale.c_str()) + 0.5) == 1280 && game.Is("ColorDepth", "32"),
              "only what the player changed is stored, the size of before is " + size + " at " + scale);
        Check(game.Stored("Resolution").empty(), "the old key is gone");
    }
    {
        const fs::path user = setup.root / "toolarge";
        store(user, "h3_game.ini", "[Output]\r\nResolution=4000x3900\r\n");
        Game game(user, "", false);
        const bool menu = game.WaitFor("MainMenu", 60000);
        const std::string size = game.Shot("menu").Size();
        Check(menu && size != "4000x3900" && size != "0x0", "a size too large for the monitor starts at " + size);
        Check(game.Is("Resolution", "4000x3900"), "and stays stored");
    }
    {
        // A file of the version before the scale: the same picture, and Alt+Enter goes between the two it knew.
        const fs::path user = setup.root / "toggled";
        store(user, "h3_game.ini", "[Output]\r\nResolution=1024x768\r\nDisplay=native\r\n");
        Game game(user, "", false);
        Check(game.WaitFor("MainMenu", 60000), "a native start opens the menu");
        const Picture before = game.Still("native");
        Check(before.Size() == Monitor() && game.ClientIs(Monitor()), "the native mode's surface is " + before.Size());
        game.AltEnter();
        Check(game.WaitFor("MainMenu") && game.Is("Display", "window") && game.Client() != Monitor() && game.Sized("toggled", "1024x768"),
              "Alt+Enter: a window of " + game.Client() + " with the game of " + game.Still("toggled").Size());
        game.AltEnter();
        Check(game.WaitFor("MainMenu") && game.Is("Display", "full") && game.ClientIs(Monitor()), "and back over the monitor");
        Check(Difference(before, game.Still("toggled_back")).empty(), "the picture is the same");
    }
}

// The cursor over grey as a file, for the eye.
void SaveCursor(const Game::Cursor& c, const fs::path& path) {
    BITMAPFILEHEADER f{};
    BITMAPINFOHEADER i{sizeof i, c.w, -c.h, 1, 32, BI_RGB};
    f.bfType = 'B' | 'M' << 8, f.bfOffBits = sizeof f + sizeof i, f.bfSize = f.bfOffBits + uint32_t(c.px.size() * 4);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&f), sizeof f).write(reinterpret_cast<const char*>(&i), sizeof i);
    for (const uint32_t p : c.px) {
        constexpr uint32_t kGrey = 0x80;
        uint32_t o = 0;
        for (int k = 0; k < 24; k += 8) o |= ((p >> k & 0xff) * (p >> 24) + kGrey * (0xff - (p >> 24))) / 0xff << k;
        out.write(reinterpret_cast<const char*>(&o), sizeof o);
    }
}

// The cursor's seen pixels against the picture with the pointer at (x, y); "" - alike.
std::string CursorOver(const Game::Cursor& c, const Picture& p, int x, int y) {
    int seen = 0, other = 0;
    for (int cy = 0; cy < c.h; ++cy)
        for (int cx = 0; cx < c.w; ++cx) {
            const uint32_t pixel = c.px[size_t(cy * c.w + cx)];
            const int px = x - c.hotX + cx, py = y - c.hotY + cy;
            if (!(pixel >> 24) || px < 0 || py < 0 || px >= p.w || py >= p.h) continue;
            constexpr uint32_t kFive = 0xf8f8f8;  // 565 pixels are widened in two ways
            ++seen, other += ((pixel ^ p.px[size_t(py * p.w + px)]) & kFive) != 0;
        }
    return !seen ? "nothing is seen" : other ? std::to_string(other) + " of " + std::to_string(seen) + " pixels" : "";
}

void Cursor(const char* depth) {
    const std::string name = std::string("cursor_") + depth, more = std::string("800x600 --system-cursor 1 --color-depth ") + depth;
    Game game(setup.root / name, more, true);
    if (!game.ReachMap()) return Check(false, name + ": the map opens");
    game.ClientSize(800, 600);  // the picture's own size, whatever the desktop's scale
    Check(game.ClientIs("800x600"), name + ": the client area is " + game.Client());
    constexpr int kPlaces[][2] = {{704, 540}, {300, 200}, {120, 330}, {650, 100}};
    for (const auto& at : kPlaces) {
        game.Mouse("input.move", at[0], at[1]);
        game.Top();
        const Picture p = game.Shot("at_" + std::to_string(at[0]));
        const Game::Cursor c = game.AskCursor();
        const std::string d = CursorOver(c, p, at[0], at[1]);
        Check(d.empty(), name + " (" + std::to_string(c.w) + "x" + std::to_string(c.h) + ")" + ": the cursor at " + std::to_string(at[0]) + "," + std::to_string(at[1]) + " is the game's pointer " + d);
    }
    // The hero in the middle of the view: a quick view while the right button is held.
    constexpr int kHeroX = 304, kHeroY = 288;
    game.Mouse("input.move", kHeroX, kHeroY);
    game.Top();
    game.RightButton(true, kHeroX, kHeroY);
    Check(game.WaitForCursor(false), name + ": no cursor under a quick view");
    game.RightButton(false, kHeroX, kHeroY);
    Check(game.WaitForCursor(true), name + ": and again after it");
    game.Top();
    const Game::Cursor once = game.AskCursor();
    // Full screen at a scale: the picture's scale is the cursor's.
    const Size monitor = MonitorSize();
    const int most = MostScale(monitor), scale = std::min(2000, most);
    game.OpenFromGame();
    const Game::Cursor arrow = game.AskCursor();
    game.Choose(kDisplay, 1);
    game.SetScale(scale, most);
    game.Apply();
    Check(game.WaitFor("KeepWindow"), name + ": the scaled full screen asks");
    const Game::Cursor large = game.AskCursor();
    SaveCursor(large, setup.root / (name + "_large.bmp"));
    const int side = std::min(once.w * scale / 1000, 128);
    Check(std::abs(large.w - side) <= 1 && large.w > once.w, name + ": the cursor of the scaled picture is " + std::to_string(large.w) + " wide, " + std::to_string(side) + " expected");
    game.Key("esc");
    game.WaitFor("GraphicsWindow", 30000);
    // Beside the hero the map's pointer is a horse: the window that comes back over the map has the arrow.
    constexpr int kCell = 32;
    const auto shape = [](const Game::Cursor& c) {  // the colours differ a little between the depths
        std::string seen;
        for (const uint32_t p : c.px) seen += p >> 24 ? '#' : '.';
        return seen;
    };
    game.ClickInTop(kBackX, kButtonsY);
    game.WaitFor("AdvWindow");
    int x = kHeroX, y = kHeroY;
    for (int k = 0; k < 9; ++k) {
        if (k == 4) continue;  // the hero himself
        x = kHeroX + (k % 3 - 1) * kCell, y = kHeroY + (k / 3 - 1) * kCell;
        game.Mouse("input.move", x, y);
        game.Top();
        if (shape(game.AskCursor()) != shape(arrow)) break;
    }
    Check(shape(game.AskCursor()) != shape(arrow), name + ": the map has another pointer at " + std::to_string(x) + "," + std::to_string(y));
    game.OpenFromGame();
    game.Toggle(kColour);
    game.PressEnterMoving(x, y);
    Check(game.WaitFor("GraphicsWindow", 30000) && Within([&] { const std::string now = game.Stored("ColorDepth"); return !now.empty() && now != depth; }), name + ": the other colour depth");
    game.Mouse("input.move", kHeroX, kHeroY);
    const Game::Cursor again = game.AskCursor();
    Check(shape(again) == shape(arrow), name + ": the window that is back has the arrow, not the map's pointer");
    // Off: the game draws its own again.
    game.Toggle(kPointer);
    game.Apply();
    Check(game.Is("SystemCursor", "0"), name + ": the setting is stored");
    Check(game.AskCursor().px.empty(), name + ": no cursor with the setting off");
    Check(game.Alive(), name + ": the game still runs");
}

void Filters() {
    const fs::path user = setup.root / "filter";
    Game game(user, "--resolution 800x600 --output d3d11 --filter sharp --display window", false);
    if (!game.WaitFor("MainMenu", 60000)) return Check(false, "the menu opens");
    game.ClientSize(1200, 900);
    const Picture plain = game.Still("plain");
    Json ctrl = Json::Object();
    ctrl["keys"] = Json::Array();
    ctrl["keys"].Push(Json("ctrl"));
    game.Call("input.hold", ctrl);
    game.Top();
    const std::vector<std::string> names = {"linear", "bilinear-2xsharper", "xbrz", "nearest"};
    for (const std::string& name : names) {
        game.FilterKey(true);
        DWORD took = GetTickCount();
        while (game.Stored("Filter") != name && GetTickCount() - took < 20000) Sleep(20);
        took = GetTickCount() - took;
        Check(game.Is("Filter", name), "Ctrl and + : " + name + " after " + std::to_string(took) + " ms");
        Check(!Difference(plain, game.Shot("note_" + name)).empty(), "its name is shown");
    }
    game.FilterKey(false);
    Sleep(1000);
    Check(game.Is("Filter", "xbrz"), "Ctrl and - : back from the list's beginning to its end");
    Sleep(2000);
    Check(Difference(plain, game.Shot("after")).empty(), "the name goes by itself " + Difference(plain, game.Shot("after")));
    game.Call("input.hold", [] {
        Json none = Json::Object();
        none["keys"] = Json::Array();
        return none;
    }());
    game.OpenFromMenu();
    game.Toggle(kSmoothing);
    game.Shot("list");
    game.Key("esc");
    game.Choose(kSmoothing, 4);
    game.ClickInTop(kBackX, kButtonsY);
    Check(game.Log().find("HD's filter") == std::string::npos, "the output drew every filter");
    Check(game.Log().find("output: d3d11") != std::string::npos, "through Direct3D 11");
}

// Every entry of the main menu and of the Options menu opens its window and the way back leads to the same menu, by the
// mouse and by the keys; the menu then looks as before.
void Entries(const std::string& name, const std::string& more, const std::string& mods, bool megaPack) {
    const fs::path user = setup.root / ("entries_" + name);
    std::error_code ec;
    fs::create_directories(user / "H3SOD_Data", ec);
    if (!mods.empty()) std::ofstream(user / "H3SOD_Data" / "h3_mod.ini") << mods;
    Game game(user, more, false);
    const auto check = [&](bool ok, const std::string& what) { Check(ok, name + ": " + what); };
    const bool video = more.find("--sound") != std::string::npos;
    game.rest_ = {60, 0};  // the usual place is on the MegaPack's Quit
    if (video) Sleep(4000), game.Key("esc");  // the intro
    if (!game.WaitFor("MainMenu", 60000)) return check(false, "the menu opens");
    const Picture menu = game.Still("menu");
    struct Entry {
        const char *what, *key;
        Size at;
        const char* window;
    };
    const auto walk = [&](const Entry& e, const char* under, bool keys) {
        const std::string by = std::string(e.what) + (keys ? " by its key" : " by the mouse");
        if (keys) {
            game.Key(e.key);
        } else {
            game.ClickMenu("input.move", e.at);
            game.Top();
            game.Shot(std::string("lit_") + e.what);
            game.ClickMenu("input.click", e.at);
        }
        check(game.WaitFor(e.window), by + " opens " + e.window);
        game.Key("esc");
        check(game.WaitFor(under), by + ": back in " + under);
        Sleep(500);
        check(game.Top() == under, by + ": and stays there, " + game.Top());
    };
    // SUPER_RUS.DLL's places (kPlaces' MegaPack) and the Russian pictures'.
    const Entry first[] = {{"new", "n", megaPack ? Size{660, 68} : Size{634, 71}, "GameTypeWindow"},
                           {"load", "l", megaPack ? Size{663, 191} : Size{632, 191}, "GameTypeWindow"},
                           {"options", "o", megaPack ? Size{662, 312} : kOptionsAt, "OptionsMenu"},
                           {"scores", "h", megaPack ? Size{661, 424} : Size{637, 417}, "HighScoreWindow"},
                           {"quit", "esc", megaPack ? Size{662, 541} : Size{631, 516}, "DialogBox"}};
    const Entry second[] = {{"graphics", "g", megaPack ? Size{662, 68} : kGraphicsAt, "GraphicsWindow"},
                            {"mods", "m", megaPack ? Size{662, 225} : kModsAt, "ModsWindow"}};
    const Size credits = megaPack ? Size{662, 382} : kCreditsAt, back = megaPack ? Size{662, 541} : kBackAt;
    for (const bool keys : {false, true})
        for (const Entry& e : first) walk(e, "MainMenu", keys);
    std::string d = Difference(menu, game.Still("menu_again"));
    if (!video) check(d.empty(), "the main menu is as before " + d);
    // The two small buttons are gone from their places.
    for (const Size at : {Size{518, 518}, Size{748, 518}}) game.ClickMenu("input.click", at);
    check(game.WaitFor("MainMenu"), "nothing beside the Quit entry");
    game.ClickMenu("input.click", first[2].at, "down");
    Sleep(500);
    check(!Difference(menu, game.Shot("help")).empty(), "the right button held on Options explains it");
    game.ClickMenu("input.click", first[2].at, "up");
    check(game.WaitFor("MainMenu"), "until it is let go");
    game.ClickMenu("input.click", first[2].at);
    check(game.WaitFor("OptionsMenu"), "the Options menu");
    const Picture options = game.Still("options");
    check(!Difference(menu, options).empty(), "is another picture than the main menu's");
    for (const bool keys : {false, true}) {
        for (const Entry& e : second) walk(e, "OptionsMenu", keys);
        if (keys) game.Key("c");
        else game.ClickMenu("input.click", credits);
        Sleep(3000);
        check(!Difference(game.Shot(keys ? "credits_key" : "credits"), options).empty(), "the credits run");
        game.Key("esc");
        check(game.WaitFor("OptionsMenu"), "after the credits: the Options menu");
        Sleep(500);
        check(game.WaitFor("OptionsMenu"), "and it stays");
    }
    d = Difference(options, game.Still("options_again"));
    if (!video) check(d.empty(), "the Options menu is as before " + d);
    game.ClickMenu("input.move", back);
    game.Top();
    game.Shot("lit_back");
    game.ClickMenu("input.click", back);
    check(game.WaitFor("MainMenu"), "Back leads to the main menu");
    d = Difference(menu, game.Still("menu_last"));
    if (!video) check(d.empty(), "which is as before " + d);
}

void AllEntries() {
    const std::string pack = "MegaPack_Rus 1.2";
    uint32_t hash = 2166136261u;  // the package's id: h3/mod/hd_packs.cpp PackId
    for (const char c : pack) hash = (hash ^ uint8_t(c)) * 16777619u;
    char id[64];
    std::snprintf(id, sizeof id, "pack_megapack_rus_1_2_%08x", unsigned(hash));
    std::error_code ec;
    const std::string hd = "[Mod.hd]\nEnabled=1\n";
    Entries("800", "--resolution 800x600 --color-depth 16", "", false);
    Entries("800_video", "--resolution 800x600 --color-depth 16 --sound", "", false);
    Entries("1707", "--resolution 1707x1067 --color-depth 32", hd, false);
    Entries("1920", "--resolution 1920x1080 --color-depth 16", hd, false);
    if (fs::exists(fs::path(setup.gameDir) / "_HD3_Data" / "Packs" / pack, ec))
        for (const char* more : {"--resolution 800x600 --color-depth 32", "--resolution 1920x1080 --color-depth 16"})
            Entries(std::string("megapack_") + (std::strstr(more, "800x") ? "800" : "1920"), more, hd + "[Mod." + id + "]\nEnabled=1\n", true);
    else
        std::printf("no MegaPack_Rus in the game's folder: its menu is not checked\n");
}

void Look(const std::string& language, const std::string& size, const std::string& depth) {
    const fs::path user = setup.root / ("look_" + language + "_" + size + "_" + depth);
    std::error_code ec;
    fs::create_directories(user / "H3SOD_Data", ec);
    std::ofstream(user / "H3SOD_Data" / "h3_game.ini") << "[Interface]\nLanguage=" << language << "\n";
    Game game(user, "--resolution " + size + " --color-depth " + depth, false);
    if (!game.WaitFor("MainMenu", 60000)) return Check(false, "the menu opens");
    game.OpenFromMenu();
    game.Still("window");
    const Picture p = game.Shot("window");
    constexpr int kWinX = 112, kWinY = 44, kLabelX = 60;
    const int x = (p.w - 800) / 2 + kWinX, y = (p.h - 600) / 2 + kWinY;
    for (int display = 1; display >= 0; --display) {
        game.Choose(kDisplay, display);
        if (display) game.SetScale(1500, MostScale(MonitorSize()));
        for (int row = kRenderer; row <= kFps; ++row) {
            game.Mouse("input.move", x + kLabelX, y + RowY(row) + kRowH / 2);
            game.Top();  // the move taken
            game.Shot("hint_" + std::to_string(display) + "_" + std::to_string(row));
        }
    }
    game.Choose(kSize, 2);  // 1200x900: room for a scale, so the smoothing can be chosen
    game.SetScale(1500, 1500);
    game.Still("scaled");
    for (const Row row : {kRenderer, kDisplay, kSize, kSmoothing}) {
        game.Toggle(row);
        Check(game.WaitFor("ValueList"), "the list opens");
        game.CheckListPlace(row);
        constexpr int kInFirst = 12;
        game.Mouse("input.move", x + kControlX, y + RowY(row) + kFieldLast + kInFirst);
        game.Shot("list_" + std::to_string(row));
        game.Key("esc");
    }
    game.Choose(kSize, 1);  // 1024x768 at 1.25
    game.Still("changed");
    game.Apply();
    Check(game.WaitFor("KeepWindow"), "the question");
    Sleep(2000);
    game.Shot("question");
    game.Key("esc");
}

// The size's list with sizes typed by hand in it: it still begins on its field, whole over the hint box, and a typed size
// is found in it.
void OwnSizes() {
    const fs::path user = setup.root / "own";
    std::error_code ec;
    fs::create_directories(user / "H3SOD_Data", ec);
    std::ofstream(user / "H3SOD_Data" / "h3_game.ini")
        << "[Interface]\nLanguage=ru\n[Output]\nMode=gdi\nDisplay=window\nColorDepth=32\nWindowSize=1024x768\nWindowScale=1\n";
    Game game(user, "", false);
    if (!game.WaitFor("MainMenu", 60000)) return Check(false, "the menu opens");
    game.OpenFromMenu();
    game.Still("window");
    int offered = OfferedSizes({1024, 768});
    for (const char* size : {"1000x700", "1111x777", "1234x800", "1300x750", "1350x820", "1500x880"}) {
        game.Toggle(kSize);
        Check(game.WaitFor("ValueList"), "the list opens");
        game.CheckListPlace(kSize);
        game.Shot(std::string("list_before_") + size);
        game.ClickWidget(kListTexts + offered++);
        Check(game.WaitFor("EntryWindow"), "its last line opens the entry");
        game.Still("entry");
        for (const char* c = size; *c; ++c) game.Key(std::string(1, *c).c_str()), game.Top();
        game.Still("typed");
        game.Key("enter");
        Check(game.WaitFor("GraphicsWindow"), std::string(size) + " is taken");
        game.Still(std::string("chosen_") + size);
    }
    game.Toggle(kSize);
    game.WaitFor("ValueList");
    game.CheckListPlace(kSize);
    game.Shot("list_last");
    for (const int value : {0, offered - 1, offered}) Check(test::WidgetMiddle(game.Call("look.window"), kListTexts + value).has_value(), "value " + std::to_string(value) + " is in the list");
    game.Key("esc");
}

int Run(const std::string& gameExe, const std::string& only) {
    setup.gameExe = gameExe;
    setup.gameDir = test::OriginalDir();
    if (setup.gameDir.empty() || !fs::exists(fs::path(setup.gameDir) / "Data" / "H3bitmap.lod")) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR)\n");
        return 77;
    }
    if (const char* e = std::getenv("H3_GOG_EXE")) setup.exe = e;
#ifdef H3_GOG_EXE
    if (setup.exe.empty()) setup.exe = H3_GOG_EXE;
#endif
    std::error_code ec;
    fs::path source;
    for (const fs::directory_entry& e : fs::recursive_directory_iterator(fs::path(setup.gameDir) / "Maps", ec))
        if (_wcsicmp(e.path().filename().c_str(), fs::path(kMap).c_str()) == 0) source = e.path();
    if (setup.exe.empty() || !fs::exists(setup.exe) || source.empty()) {
        std::printf("SKIP: no reference exe (H3_GOG_EXE) or no test map %s\n", kMap);
        return 77;
    }
    const char* keep = std::getenv("H3_GRAPHICS_KEEP");
    setup.root = keep && *keep ? fs::path(keep) / (only.empty() ? "all" : only) : fs::temp_directory_path(ec) / test::TempName("h3_graphics_smoke");
    fs::remove_all(setup.root, ec);  // a kept run's settings would be this one's start
    setup.maps = (setup.root / "maps").string();
    fs::create_directories(setup.maps, ec);
    fs::copy_file(source, fs::path(setup.maps) / kMap, fs::copy_options::overwrite_existing, ec);
    SetProcessDPIAware();  // else Windows gives sizes, places and cursors in the desktop's scale
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    if (only.empty() || only == "start") Start();
    if (only.empty() || only == "entries") AllEntries();
    if (only.empty() || only == "menu") Menu();
    if (only.empty() || only == "map") Map();
    if (only.empty() || only == "sizes") OwnSizes();
    if (only.empty() || only == "filter") Filters();
    if (only.empty() || only == "cursor") {
        std::thread other(Cursor, "32");
        Cursor("16");
        other.join();
    }
    if (only == "look") {
        std::vector<std::thread> games;
        for (const char* language : {"en", "ru"}) {
            games.emplace_back(Look, language, "800x600", "16");
            games.emplace_back(Look, language, "1600x900", "32");
        }
        for (std::thread& t : games) t.join();
    }
    if (!failures && !keep) fs::remove_all(setup.root, ec);
    if (failures) std::printf("the pictures: %s\n", setup.root.string().c_str());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_graphics_smoke <h3_game.exe> [entries|menu|map|start|sizes|filter|cursor|look]\n");
        return 2;
    }
    const int r = Run(fs::absolute(argv[1]).make_preferred().string(), argc > 2 ? argv[2] : "");
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
