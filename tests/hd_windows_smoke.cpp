// Block C6 in play (re/notes/hd_mod.md "Block C6"): what HD's window extensions do to the running game, which the stand
// cannot show. h3_game is started hidden with --control on a standard map, the HD group as shipped:
//   menu, load, restart, key   a battle left through the options window's three buttons and through L: the question is
//                              answered with Enter, then the main menu, the load menu, or day 1 of a new game;
//   meeting                    a second hero is hired, the two meet, the armies are swapped, and the window's "select the
//                              right hero" makes that hero the current one;
//   army                       clicks on the hero's stacks in the town with Shift, Ctrl, Alt and their pairs (HD's quick army
//                              management) and with A (SoD_SP's upgrade, after the dwelling is built);
//   map                        Ctrl + right click on the hero: the biography; the same click without Ctrl: none;
//   options                    SoD_SP's own option windows: F12 and Ctrl + F12 on the map, the hero's screen, the main
//                              menu and in a battle; an option and a colour changed, saved into h3_mod.ini.
//   tavern                     HD.TE's invited hero (the option on): the arrows turn the portrait, a right click shows the
//                              hero, and the chosen one comes to the tavern in place of the hired one. H3_HD_WINDOWS_SIZE
//                              (800x600, 1024x768, 1707x1067): the screen's size, this part only;
//   battle                     Alt + right click on the hero: the hero's screen; on a stack: SoD_SP's window of its effects.
//   quick                      HD's shipped Quick Combat setting: the battle's results come first, without the field; their
//                              Cancel button begins the battle again, now on the field.
//   folders                    a map is begun from a folder of the scenario list, the game saved into a folder of the save
//                              list and loaded from it twice: the second time the load window opens in that folder.
//   wheel                      the mouse wheel, as the window's own message, turns the recruit window's slider;
//   advmenu                    the map's menu (F5): the hints of its buttons, a left click closes it, no shadow is left;
//   middle                     the middle button on a worn helmet lists the helmets of the backpack (the hero's screen);
//   suits                      HD's costumes put on by their keys on the map, SoD_SP on: the hero's movement follows the boots;
//   walk                       a hero walks with the smooth walk on (the module of HD's OpenGL output): it arrives as without;
//   random                     HD.TE's random map: a template chosen from its list, a road's tick, the teams' window; the map
//                              is generated, named by the player, the date and the template, and played;
//   gates                      the hero in a town's gates is the current one when the town is left (town::view's end): after
//                              it went into the garrison and out, and after the town was chosen instead of it;
//   exchange, exchangeplain,   our mod's exchange between the garrison's and the visiting hero (E in the town), with HD Mod on,
//   exchangeoff                off, and with our mod off (E does nothing): an artifact, a war machine and a stack change hands,
//                              a stack is moved on the hero's screen, the game is saved, and its recording is watched to the same
//                              state at the other two of 800x600, 1024x768, 1707x1067 (H3_HD_WINDOWS_SIZE: the recording's).
//                              The heroes' window is opened by the key, by the control API and by the town's button;
//   briefing                   a campaign's briefing opened during its scenario (I): one window, the map shown beside it.
//   objects                    SoD_SP's Advanced Dialogs: Alt + right click on one object of each kind of the revealed map, on
//                              towns, heroes and the tavern; and nothing of the mod's without Alt. H3_HD_WINDOWS_SIZE too;
//                              H3_HD_WINDOWS_MAP: another map of the game's folder.
//   rows                       every row of SoD_SP and HD Mod in the Mods window: hint, description, box, text, one option each.
//   effects                    the options with a picture of their own, switched in the Mods window during a game and back.
// army, map, battle, wheel, options, tavern, objects, rows and effects run with the SoD_SP group too. Each part is a game of its own: they can run side by side.
//
//   h3_hd_windows_smoke <h3_game.exe> [menu|load|restart|key|meeting|army|map|battle|quick|folders|options|tavern|wheel|focus|replay|advmenu|route|middle|suits|walk|leave|gates|exchange|exchangeplain|exchangeoff|briefing|random|objects|lobby|mods|rows|effects]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data or map). The games run at Idle priority with H3_AV_MUTE=1 and are
// killed by their own process handles when they run out of time.
#include <windows.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus {  // its headers use the min / max macros, which NOMINMAX takes away
using std::max;
using std::min;
}
#pragma warning(push)
#pragma warning(disable : 4458)
#include <gdiplus.h>
#pragma warning(pop)

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "h3/mod/builtin_options.h"
#include "smoke_widgets.h"
#include "test.h"

using app::control::Json;
namespace fs = std::filesystem;

namespace {

const char* const kMap = std::getenv("H3_HD_WINDOWS_MAP") ? std::getenv("H3_HD_WINDOWS_MAP") : "Hatchet Axe and Saw.h3m";
// The screen: H3_HD_WINDOWS_SIZE=WxH (the part `options`, for screenshots of other sizes), 1024x768 otherwise.
int SizeOr(int which, int otherwise) {
    int size[2] = {};
    const char* text = std::getenv("H3_HD_WINDOWS_SIZE");
    return text && std::sscanf(text, "%dx%d", &size[0], &size[1]) == 2 ? size[which] : otherwise;
}
// H3_HD_WINDOWS_DEPTH=32: 32 bits a pixel, 16 otherwise.
const std::string kDepth = std::getenv("H3_HD_WINDOWS_DEPTH") ? std::getenv("H3_HD_WINDOWS_DEPTH") : "16";
const int kWidth = SizeOr(0, 1024), kHeight = SizeOr(1, 768);
const int kCanvasX = (kWidth - 800) / 2, kCanvasY = (kHeight - 600) / 2;  // an 800x600 window's corner
// The map cell of the centred hero: the map's 32-pixel cells beside the panels (208 wide, 56 high).
const int kHeroX = 8 + (kWidth - 208) / 32 / 2 * 32 + 16, kHeroY = 8 + (kHeight - 56) / 32 / 2 * 32 + 16;
const int kHeroRowX = kWidth - 160, kHeroRowY = 212, kRowStep = 32, kTownRowX = kWidth - 30, kTownRowY = 215;

int ChangedPercent(const fs::path& before, const fs::path& after, int x, int y, int w, int h);
int RedPixels(const fs::path& picture, int x, int y, int w, int h);
int DifferentPixels(const fs::path& before, const fs::path& after, int x, int y, int w, int h);
class Player;
void QuickFirst(Player& p, const fs::path& work);
constexpr int kMostClicks = 8;  // for a double click: on a busy machine two clicks can come too far apart
int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
std::string ReadText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// Asked again until it is so: a busy machine is late.
bool Within(double seconds, const std::function<bool()>& so) {
    const auto t0 = std::chrono::steady_clock::now();
    do {
        if (so()) return true;
        Sleep(200);
    } while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds);
    return false;
}

class Game {
public:
    explicit Game(const std::string& pipe) : pipe_(pipe) {}
    bool Connect() {
        std::string error;
        const bool ok = client_.Connect(pipe_, 180000, &error);
        if (!ok) std::printf("  %s\n", error.c_str());
        return ok;
    }
    Json Call(const std::string& method, const Json& params = Json::Object()) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line, error;
        if (!client_.Call(request.Dump(), line, 30000, &error)) {
            std::printf("  %s: %s\n", method.c_str(), error.c_str());
            return Json();
        }
        const std::optional<Json> r = Json::Parse(line, &error);
        if (!r) return Json();
        if (const Json* e = r->Find("error")) {
            std::printf("  %s: error %s\n", method.c_str(), e->Dump().c_str());
            return Json();
        }
        return r->Find("result") ? *r->Find("result") : Json();
    }

private:
    std::string pipe_;
    app::control::PipeClient client_;
    int id_ = 0;
};

struct Screen {
    bool ok = false, waiting = false;
    std::string screen, phase, top;  // the frontmost window's class, without its namespace
    int x = 0, y = 0;
};

class Player {
public:
    explicit Player(const std::string& pipe) : game(pipe) {}
    Game game;

    Screen Read() {
        Screen s;
        const Json j = game.Call("ui.screen");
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
    // Until the wanted state comes; the last one read otherwise.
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
    Screen Top(const std::string& window) {
        return Until([&](const Screen& s) { return s.top == window; });
    }
    void Key(const char* key) {
        Json k = Json::Object();
        k["key"] = key;
        game.Call("input.key", k);
        Settle();
    }
    void Click(int x, int y) {
        Json c = Json::Object();
        c["x"] = x, c["y"] = y;
        game.Call("input.click", c);
        Settle();
    }
    // The screen to H3_HD_WINDOWS_KEEP (a folder), when it is set.
    void Shot(const std::string& name) {
        const char* folder = std::getenv("H3_HD_WINDOWS_KEEP");
        if (!folder) return;
        Json c = Json::Object();
        c["path"] = std::string(folder) + "/" + name + ".png";
        game.Call("ui.screenshot", c);
    }
    void Canvas(int x, int y) { Click(kCanvasX + x, kCanvasY + y); }
    // A click in the middle of the front window's widget with this id, `right` pixels to the right of it.
    bool ClickWidget(int id, int right = 0) {
        Json all = Json::Object();
        all["all"] = true;  // the pictures too: an empty slot has no hint
        const Json window = game.Call("look.window", all);
        const Json* widgets = window.Find("widgets");
        for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
            const Json *own = w.Find("id"), *rect = w.Find("rect");
            if (!own || !rect || own->AsInt() != id) continue;
            const auto& r = rect->Elements();
            Json at = Json::Object();
            at["x"] = r[0].AsInt() + r[2].AsInt() / 2 + right, at["y"] = r[1].AsInt() + r[3].AsInt() / 2;
            game.Call("play.click", at);
            Settle();
            return true;
        }
        std::printf("  no widget %d in %s\n", id, window.Dump().c_str());
        return false;
    }
    // A click on the front window's widget with this text, or with a hint "<text>: ..." (UTF-8), wherever it stands:
    // the rows' places depend on the fonts.
    bool ClickText(const std::string& text) {
        const auto t0 = std::chrono::steady_clock::now();
        std::string shown;
        do {
            const Json window = game.Call("look.window");
            shown = window.Dump();
            const Json* widgets = window.Find("widgets");
            for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
                const Json *t = w.Find("text"), *help = w.Find("help"), *rect = w.Find("rect");
                if (!rect || !((t && t->AsString() == text) || (help && help->AsString().rfind(text + ": ", 0) == 0))) continue;
                const auto& r = rect->Elements();  // x, y, width, height
                Canvas(int(r[0].AsInt() + r[2].AsInt() / 2), int(r[1].AsInt() + r[3].AsInt() / 2));
                return true;
            }
            Sleep(150);
        } while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 20);
        std::printf("  no text \"%s\" in %s\n", text.c_str(), shown.c_str());
        return false;
    }
    // A button of the front window by its id: false when there is none.
    bool ClickButton(int id) {
        const auto at = test::WidgetMiddle(game.Call("look.window"), id);
        if (at) Canvas(at->first, at->second);
        else std::printf("  no widget %d in front\n", id);
        return at.has_value();
    }
    // Keys kept down until the next call; none: released.
    void Hold(const std::vector<std::string>& keys = {}) {
        Json k = Json::Object();
        Json& list = k["keys"] = Json::Array();
        for (const std::string& key : keys) list.Push(key);
        game.Call("input.hold", k);
        Settle();
    }
    // The right button pressed over a point, the state read while it is down, then released.
    Screen Right(int x, int y, const std::string& wanted, const std::string& shot = "") {
        const auto button = [&](const char* press) {
            Json c = Json::Object();
            c["x"] = x, c["y"] = y;
            c["button"] = "right", c["press"] = press;
            game.Call("input.click", c);
        };
        Json at = Json::Object();
        at["x"] = x, at["y"] = y;
        game.Call("input.move", at);
        Settle();
        button("down");
        // A window opened by the press is there while the button is down or stays after it.
        Screen s;
        const auto t0 = std::chrono::steady_clock::now();
        do {
            Sleep(200);
            s = Read();
        } while (s.ok && s.top != wanted && std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 20);
        if (!shot.empty()) Shot(shot);
        button("up");
        Settle();
        return s;
    }
    // Two clicks on a cell of the map, counted from the centred hero.
    void Walk(int dx, int dy) {
        for (int i = 0; i < 2; ++i) Click(kHeroX + dx * 32, kHeroY + dy * 32);
    }
    // The walk into the halberdiers beside the town; clicked again while the hero stands where it was (a click can come
    // while the map is still being shown).
    Screen WalkToBattle() {
        Screen s;
        for (int i = 0; i < 3 && s.screen != "battle"; ++i) {
            Walk(2, -3);
            s = Until([](const Screen& r) { return r.screen == "battle" && r.top == "CombatWindow"; }, 25);
        }
        return s;
    }
    // From the main menu into the map given on the command line: each menu is clicked when it waits for input, and again
    // while it stays in front (a loaded machine shows the menus late).
    void ThroughMenus() {
        const auto t0 = std::chrono::steady_clock::now();
        while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 120) {
            const Screen s = Until([](const Screen&) { return true; });
            if (!s.ok || s.screen == "adventure") return;
            if (s.waiting && s.top == "MainMenu") Canvas(620, 70);             // New Game
            else if (s.waiting && s.top == "GameTypeWindow") Canvas(650, 70);  // Single Scenario
            else if (s.waiting && !s.top.empty()) Canvas(495, 553);            // Begin
            const std::string before = s.top;
            Until([&](const Screen& r) { return r.top != before || r.screen == "adventure"; }, 5);
        }
    }
    // The human's first turn; the map's messages are answered.
    bool Start() {
        ThroughMenus();
        for (int i = 0; i < 12; ++i) {
            const Screen s = Until([](const Screen& r) { return r.screen == "adventure"; }, 120);
            if (!s.ok || s.screen != "adventure") return false;
            if (s.top == "AdvWindow" && s.phase.compare(0, 6, "human ") == 0) return true;
            Key("enter");
        }
        return false;
    }
    Json Human() {
        const Json players = game.Call("game.players");
        if (const Json* list = players.Find("players"))
            for (const Json& p : list->Elements())
                if (p.Find("human")->AsBool()) return p;
        return Json();
    }
    int CurrentHero() {
        const Json p = Human();
        return p.IsNull() ? -1 : int(p.Find("currentHero")->AsInt());
    }
    Json Hero(int id) {
        Json p = Json::Object();
        p["id"] = id;
        return game.Call("game.hero", p);
    }

private:
    void Settle() {
        Sleep(400);
        Until([](const Screen&) { return true; }, 20);
    }
};

// ---- a battle left through HD's buttons ----

void LeaveBattle(Player& p, const std::string& how) {
    const Screen battle = p.WalkToBattle();
    Check(battle.screen == "battle", how + ": a battle begins");
    if (battle.screen != "battle") return;
    Sleep(1500);
    if (how == "key") {
        p.Key("l");
    } else {
        constexpr int kRowY = 0x1a2 + 14, kLoadX = 0x18 + 20, kRestartX = 0x87 + 20, kMenuX = 0xf6 + 20;
        p.Key("o");
        const Screen options = p.Top("CombatOptionsWindow");
        Check(options.top == "CombatOptionsWindow", how + ": the options window opens");
        const auto press = [&] {
            p.Canvas(options.x + (how == "load" ? kLoadX : how == "restart" ? kRestartX : kMenuX), options.y + kRowY);
        };
        press();
        p.Top("DialogBox");
        p.Key("escape");
        const Screen kept = p.Top("CombatOptionsWindow");
        Check(kept.top == "CombatOptionsWindow" && kept.screen == "battle", how + ": no keeps the battle");
        press();
    }
    Check(p.Top("DialogBox").top == "DialogBox", how + ": the question");
    p.Key("enter");
    if (how == "restart") {
        Check(p.Start(), "restart: the scenario begins again");
        const Json date = p.game.Call("game.date");
        Check(!date.IsNull() && date.Find("dayNumber")->AsInt() == 1, "restart: day 1");
        return;
    }
    const std::string window = how == "menu" ? "MainMenu" : "GameTypeWindow";
    Check(p.Top(window).top == window, how + ": " + window);
}

// ---- the meeting's "select the right hero" ----

void Meeting(Player& p) {
    const int first = p.CurrentHero();
    const auto town = [&] {
        for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
        return p.Top("TownScreenWindow").top == "TownScreenWindow";
    };
    constexpr int kPortraitX = 268, kGarrisonY = 418, kVisitorY = 515, kTavernX = 153, kTavernY = 261, kHireX = 310, kHireY = 383;
    Check(town(), "meeting: the town");
    p.Canvas(kPortraitX, kVisitorY), p.Canvas(kPortraitX, kGarrisonY);  // the hero into the garrison
    p.Canvas(kTavernX, kTavernY);
    const Screen tavern = p.Top("TavernWindow");
    p.Canvas(tavern.x + kHireX, tavern.y + kHireY);
    p.Top("TownScreenWindow");
    p.Key("escape");
    p.Top("AdvWindow");
    const int second = p.CurrentHero();  // the hired hero stands in the gates of the town left
    Check(second != -1 && second != first, "meeting: a second hero");
    p.Walk(1, 2);
    Sleep(1000);
    Check(town(), "meeting: the town again");
    p.Canvas(kPortraitX, kGarrisonY), p.Canvas(kPortraitX, kVisitorY);
    p.Key("escape");
    p.Top("AdvWindow");
    for (int row = 0; row < 2 && p.CurrentHero() != first; ++row) p.Click(kHeroRowX, kHeroRowY + row * kRowStep);
    Check(p.CurrentHero() == first, "meeting: the first hero selected");
    const std::string before = p.Hero(second).Find("army")->Dump();
    p.Walk(1, 2);
    const Screen w = p.Top("SwapWindow");
    Check(w.top == "SwapWindow", "meeting: the window opens");
    if (w.top != "SwapWindow") return;
    p.Shot("meeting");
    constexpr int kSwapX = 0x144 + 0x34 + 10, kSwapY = 0x84 + 8, kRightX = 0x29a + 20, kRightY = 0x251 + 12;
    p.Click(w.x + kSwapX, w.y + kSwapY);
    Check(p.Hero(first).Find("army")->Dump() == before, "meeting: the armies are swapped");
    p.Shot("meeting_swapped");
    const bool buttons = w.y + kRightY < kHeight;  // the row under the window: no room for it at 800x600
    if (buttons) p.Click(w.x + kRightX, w.y + kRightY);
    else p.Key("escape");
    Check(p.Top("AdvWindow").top == "AdvWindow", "meeting: the window closes");
    p.Shot("meeting_closed");
    Check(p.CurrentHero() == (buttons ? second : first), "meeting: the current hero");
}

// ---- our mod's exchange in a town ----

std::string Army(Player& p, int hero);

bool IsExchange(const std::string& how) { return how.rfind("exchange", 0) == 0; }

// The numbers of the creature, of the artifact in a slot.
int CountOf(const Json& hero, int creature) {
    int n = 0;
    if (const Json* army = hero.Find("army"))
        for (const Json& a : army->Elements()) n += a.Find("creature")->AsInt() == creature ? int(a.Find("count")->AsInt()) : 0;
    return n;
}
bool Wears(const Json& hero, int artifact) {
    if (const Json* worn = hero.Find("artifacts"))
        for (const Json& a : worn->Elements())
            if (a.Find("artifact")->AsInt() == artifact) return true;
    return false;
}

constexpr int kHelmUnicorn = 19, kAmmoCart = 5;

void SaveGame(Player& p, const std::string& how) {
    p.Key("s");
    p.Key("enter");
    for (int i = 0; i < 3 && p.Read().top != "AdvWindow"; ++i) p.Key("enter");
    Check(p.Top("AdvWindow").top == "AdvWindow", how + ": the game is saved");
}

// The cheat menu's artifacts are not in a recording: a game of its own takes them and saves, the recorded one goes on from there.
void PrepareExchange(Player& p, const std::string& how) {
    constexpr int kArtifactCheat = 0xafc8;
    for (const int artifact : {kHelmUnicorn, kAmmoCart}) {
        Json id = Json::Object();
        id["id"] = kArtifactCheat + artifact;
        p.game.Call("input.menu", id);
        p.Read();
    }
    SaveGame(p, how);
}

// From the main menu: the saved games' list, its first row, Load.
bool LoadFirst(Player& p) {
    constexpr int kLoadX = 660, kLoadY = 190, kSingleX = 640, kSingleY = 70, kRowX = 200, kRowY = 134, kBeginX = 510, kBeginY = 553;
    p.Top("MainMenu");
    p.Canvas(kLoadX, kLoadY);
    p.Top("GameTypeWindow");
    p.Canvas(kSingleX, kSingleY);
    p.Top("LobbyWindow");
    p.Canvas(kRowX, kRowY);
    Sleep(600);  // (no double click)
    p.Canvas(kBeginX, kBeginY);
    return p.Until([](const Screen& s) { return s.screen == "adventure" && s.top == "AdvWindow"; }, 120).top == "AdvWindow";
}

// A stack moved on the hero's screen and the system options closed by their button: clicks for the recording.
void HeroAndOptions(Player& p, const std::string& how) {
    constexpr int kArmyIcon0 = 0x36, kCellStep = 66, kEmptyCell = 5;
    const int hero = p.CurrentHero();
    const std::string before = Army(p, hero);
    for (int i = 0; i < 2 * kMostClicks && p.Read().top != "HeroScreenWindow"; ++i) p.Click(kHeroRowX, kHeroRowY + (i / 2 % 2) * kRowStep);
    Check(p.Top("HeroScreenWindow").top == "HeroScreenWindow", how + ": the hero's screen");
    const int shown = p.CurrentHero();
    const std::string was = Army(p, shown);
    p.ClickWidget(kArmyIcon0), p.ClickWidget(kArmyIcon0, kEmptyCell * kCellStep);
    const std::string now = Army(p, shown);
    Check(now != was && now.find(std::to_string(kEmptyCell) + ":") != std::string::npos, how + ": a stack moved on the hero's screen: " + now);
    p.Shot(how + "_hero");
    p.Key("escape");
    p.Top("AdvWindow");
    p.Key("o");
    Check(p.Top("SystemOptionsWindow").top == "SystemOptionsWindow", how + ": the system options");
    p.Shot(how + "_options");
    Check(p.ClickButton(test::SystemOptionsId::kReturn) && p.Top("AdvWindow").top == "AdvWindow", how + ": closed by their button");
}

constexpr int kExchangeButton = 7002;

std::optional<Json> ExchangeButtonOf(Player& p) {
    const Json window = p.game.Call("look.window");
    if (const Json* widgets = window.Find("widgets"))
        for (const Json& w : widgets->Elements())
            if (const Json* id = w.Find("id"); id && id->AsInt() == kExchangeButton) return w;
    return std::nullopt;
}
std::string ExchangeButtonState(Player& p) {
    const std::optional<Json> b = ExchangeButtonOf(p);
    return !b ? "none" : b->Find("disabled") ? "disabled" : "usable";
}
// The button's middle on the screen.
std::optional<std::pair<int, int>> ExchangeButtonPlace(Player& p) {
    const std::optional<Json> b = ExchangeButtonOf(p);
    if (!b) return std::nullopt;
    const auto& r = b->Find("rect")->Elements();
    return std::pair(kCanvasX + int(r[0].AsInt() + r[2].AsInt() / 2), kCanvasY + int(r[1].AsInt() + r[3].AsInt() / 2));
}
// The hint while the right button is held over it; the mouse stays there, so the status line has its text too.
void ExchangeHint(Player& p, const std::string& shot) {
    const auto at = ExchangeButtonPlace(p);
    if (!at) return Check(false, shot + ": no button");
    const Screen s = p.Right(at->first, at->second, "DialogBox", shot);
    Check(s.top == "DialogBox", shot + ": the right button shows " + s.top);
    p.Top("TownScreenWindow");
}
void Exchange(Player& p, const std::string& how) {
    constexpr int kGogs = 44;
    constexpr int kPortraitX = 268, kGarrisonY = 418, kVisitorY = 515, kTavernX = 153, kTavernY = 261, kHireX = 310, kHireY = 383;
    const int first = p.CurrentHero();
    Check(Wears(p.Hero(first), kHelmUnicorn) && Wears(p.Hero(first), kAmmoCart), how + ": the hero has a helmet and an ammo cart");
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", how + ": the town");
    p.Canvas(kPortraitX, kVisitorY), p.Canvas(kPortraitX, kGarrisonY);  // the hero into the garrison
    p.Shot(how + "_alone");
    p.Key("e");
    Check(p.Read().top == "TownScreenWindow", how + ": E with one hero does nothing");
    const bool off = how == "exchangeoff";
    Check(ExchangeButtonState(p) == (off ? "none" : "disabled"), how + ": the button with one hero: " + ExchangeButtonState(p));
    if (!off) {
        p.ClickWidget(kExchangeButton);
        Check(p.Read().top == "TownScreenWindow", how + ": the button with one hero does nothing");
        ExchangeHint(p, how + "_hint");
    }
    p.Canvas(kTavernX, kTavernY);
    const Screen tavern = p.Top("TavernWindow");
    p.Canvas(tavern.x + kHireX, tavern.y + kHireY);
    p.Top("TownScreenWindow");
    p.Canvas(kPortraitX, kGarrisonY);  // the hired one is seen, nothing is left selected
    p.Key("escape");
    p.Top("AdvWindow");
    const int second = p.CurrentHero();
    Check(second != -1 && second != first, how + ": a second hero");
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    p.Top("TownScreenWindow");
    p.Shot(how + "_town");
    Check(ExchangeButtonState(p) == (off ? "none" : "usable"), how + ": the button with two heroes: " + ExchangeButtonState(p));
    if (off) {
        p.Key("e");
        Check(p.Read().top == "TownScreenWindow", how + ": E does nothing");
        return;
    }
    if (const auto at = ExchangeButtonPlace(p)) {
        Json to = Json::Object();
        to["x"] = at->first, to["y"] = at->second;
        p.game.Call("input.move", to);
        Sleep(600);
        p.Shot(how + "_over");
    }
    // The three ways in: the key, the control API and the button; the exchange itself goes on after the last one.
    const std::pair<const char*, std::function<void()>> ways[] = {{"E", [&] { p.Key("e"); }},
                                                                  {"play.exchange", [&] { p.game.Call("play.exchange"); }},
                                                                  {"the button", [&] { p.ClickWidget(kExchangeButton); }}};
    for (const auto& [name, open] : ways) {
        if (p.Read().top == "SwapWindow") p.Key("escape"), p.Top("TownScreenWindow");
        open();
        Check(p.Top("SwapWindow").top == "SwapWindow", how + ": the heroes' window opens by " + name);
    }
    p.Shot(how + "_before");
    // The left hero is the garrison's. Icons: the armies, the worn artifacts (the left hero's, then the right one's).
    constexpr int kLeftArmy = 0x0d, kRightArmy = 0x14, kArtifacts = 0x1b, kHead = 0, kAmmo = 14, kLastCell = 6;
    constexpr int kArmyStep = 36, kArtifactsApart = 0x1b0;
    // The right hero's empty places have no widget drawn.
    const auto drag = [&](int from, int to, int right) { p.ClickWidget(from), p.ClickWidget(to, right); };
    const int gogs = CountOf(p.Hero(first), kGogs), others = CountOf(p.Hero(second), kGogs);
    drag(kLeftArmy + 1, kRightArmy, kLastCell * kArmyStep);
    for (const int slot : {kHead, kAmmo}) drag(kArtifacts + slot, kArtifacts + slot, kArtifactsApart);
    const Json left = p.Hero(first), right = p.Hero(second);
    Check(gogs > 0 && CountOf(left, kGogs) == 0 && CountOf(right, kGogs) == others + gogs, how + ": the stack changes hands");
    Check(!Wears(left, kHelmUnicorn) && Wears(right, kHelmUnicorn), how + ": the artifact changes hands");
    Check(!Wears(left, kAmmoCart) && Wears(right, kAmmoCart), how + ": the war machine changes hands");
    p.Shot(how + "_after");
    p.Key("escape");
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", how + ": back in the town");
    p.Shot(how + "_back");
    p.Key("escape");
    p.Top("AdvWindow");
    HeroAndOptions(p, how);
    SaveGame(p, how);
}

void WatchAt(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& watched, const fs::path& recording,
             const std::string& size, const std::string& how) {
    std::error_code ec;
    for (const char* d : {"H3SOD_Data", "Mods"}) fs::create_directories(watched / d, ec);
    // The watcher's own settings are others: the recording's are used.
    std::ofstream(watched / "H3SOD_Data" / "h3_mod.ini") << "[Mod.ours]\nEnabled=0\nPreset=ours\nValues=all\n";
    std::ofstream(watched / "commands.txt") << "speed 5\nplay\nsay end\nquit\n";
    std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " + Quote(watched.string()) + " --mods " +
                       Quote((watched / "Mods").string()) + " --hidden --nosound --log " + Quote((watched / "game.log").string()) +
                       " --resolution " + size + " --time-limit 240000 --replay " + Quote(recording.string()) + " --replay-commands " +
                       Quote((watched / "commands.txt").string());
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    if (!CreateProcessA(nullptr, args.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &gp)) {
        Check(false, how + " at " + size + ": the viewer starts");
        return;
    }
    constexpr DWORD kLimit = 270000;
    if (WaitForSingleObject(gp.hProcess, kLimit) != WAIT_OBJECT_0) TerminateProcess(gp.hProcess, 1);
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    const std::string log = ReadText(watched / "game.log");
    const size_t at = log.find("replay: end step ");
    const std::string end = at == std::string::npos ? std::string() : log.substr(at, log.find('\n', at) - at);
    Check(end.find(" trouble 0 went 0 others 0 ") != std::string::npos, how + " at " + size + ": watched to the end with the same states: " + end);
    if (end.empty()) std::printf("--- viewer log ---\n%s\n", log.c_str());
}

// The recording of the part, watched to its end by other runs of the game, on screens of the sizes it was not made on: each state it has is met there.
void WatchExchange(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& work, const std::string& how) {
    std::error_code ec;
    fs::path recording;
    for (const auto& e : fs::directory_iterator(work / "rec", ec))
        if (e.path().extension() == ".h3r") recording = e.path();
    Check(!recording.empty(), how + ": the game is recorded");
    if (recording.empty()) return;
    const std::string tool = (fs::path(gameExe).parent_path() / "h3_replay_file.exe").string();
    const fs::path text = work / "unpacked";
    std::system(("\"" + Quote(tool) + " unpack " + Quote(recording.string()) + " " + Quote(text.string()) + "\"").c_str());
    std::string all;
    for (const auto& e : fs::directory_iterator(text, ec))
        if (e.is_regular_file()) all += ReadText(e.path());
    Check(all.find("ours.exchangeHeroes=1") != std::string::npos, how + ": the recording names the option");
    std::vector<std::thread> watchers;
    for (const char* size : {"800x600", "1024x768", "1707x1067"})
        if (std::to_string(kWidth) + "x" + std::to_string(kHeight) != size)
            watchers.emplace_back([&, size] { WatchAt(gameExe, gameDir, exe, work / (std::string("watch") + size), recording, size, how); });
    for (std::thread& t : watchers) t.join();

    // Recordings made at 800x600 before the heroes' window said its places are the original's have no "plain" there: the same way without the word.
    if (kWidth != 800 || kHeight != 600 || how != "exchange") return;
    int older = 0;
    for (const auto& e : fs::directory_iterator(text, ec)) {
        if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
        std::istringstream in(ReadText(e.path()));
        std::string out, at;
        for (std::string line; std::getline(in, line); out += line + "\n") {
            const std::string word = " plain";
            if (line.rfind("at ", 0) == 0) at = line.substr(0, 5);
            const size_t p = line.find(word);
            if (line.rfind("in ", 0) == 0 && at == "at W3"  /* over the town; the system options are the map's: W2 */ && p != std::string::npos) line.erase(p, word.size()), ++older;
        }
        std::ofstream(e.path(), std::ios::binary) << out;
    }
    Check(older > 0, how + ": clicks as an older recording has them: " + std::to_string(older));
    for (const char* size : {"1024x768", "1707x1067"}) WatchAt(gameExe, gameDir, exe, work / (std::string("older") + size), text, size, how + ", an older recording");
}
// ---- the held keys ----

std::string Army(Player& p, int hero) {
    std::string s;
    const Json h = p.Hero(hero);
    if (const Json* army = h.Find("army"))
        for (const Json& a : army->Elements())
            s += (s.empty() ? "" : " ") + std::to_string(a.Find("slot")->AsInt()) + ":" + std::to_string(a.Find("creature")->AsInt()) + "x" +
                 std::to_string(a.Find("count")->AsInt());
    return s;
}

// The hero's army on this map: 18 imps, 5 gogs, 4 hell hounds.
void ArmyKeys(Player& p) {
    const int hero = p.CurrentHero();
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "army: the town");
    constexpr int kSlotX = 335, kSlotStep = 62, kVisitorY = 515;
    const auto click = [&](const std::vector<std::string>& keys, int slot, const std::string& wanted, const std::string& what) {
        p.Hold(keys);
        p.Canvas(kSlotX + slot * kSlotStep, kVisitorY);
        p.Hold();
        const std::string now = Army(p, hero);
        Check(now == wanted, "army: " + what + ": " + now + (now == wanted ? "" : ", wanted " + wanted));
    };
    std::string whole = "0:42x18 1:44x5 2:46x4";
    Check(Army(p, hero) == whole, "army: at first " + Army(p, hero));
    click({"shift"}, 0, "0:42x9 1:44x5 2:46x4 3:42x9", "Shift halves the stack");
    click({"ctrl"}, 0, "0:42x8 1:44x5 2:46x4 3:42x9 4:42x1", "Ctrl takes one off");
    click({"ctrl"}, 4, "0:42x9 1:44x5 2:46x4 3:42x9", "Ctrl puts the one back");
    click({"alt"}, 0, whole, "Alt gathers the creature");
    click({"ctrl", "shift"}, 0, "0:42x14 1:44x5 2:46x4 3:42x1 4:42x1 5:42x1 6:42x1", "Ctrl + Shift fills the places with ones");
    click({"alt"}, 0, whole, "Alt gathers them again");
    click({"a"}, 0, whole, "A without the upgraded dwelling leaves the stack");
    // The hall in the picture's left edge, the upgraded dwelling of the imps, its question.
    constexpr int kHallX = 20, kHallY = 200, kUpgradeX = 108, kUpgradeY = 386;
    if (p.Read().top != "TownScreenWindow") p.Key("escape");
    p.Canvas(kHallX, kHallY);
    Check(p.Top("HallWindow").top == "HallWindow", "army: the hall");
    p.Canvas(kUpgradeX, kUpgradeY);
    p.Key("enter");
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "army: the dwelling is built");
    whole = "0:43x18 1:44x5 2:46x4";
    click({"a"}, 0, whole, "A upgrades the stack at once");
    Check(p.Read().top == "TownScreenWindow", "army: without a window");
    click({"a"}, 1, whole, "A on a creature without its dwelling: nothing");
    if (p.Read().top != "TownScreenWindow") p.Key("escape");
    click({"alt", "shift"}, 2, whole, "Alt + Shift asks first");
    Check(p.Top("DialogBox").top == "DialogBox", "army: the question");
    p.Key("escape");
    Check(Army(p, hero) == whole, "army: no keeps the stack");
    click({"alt", "shift"}, 2, whole, "Alt + Shift again");
    p.Top("DialogBox");
    p.Key("enter");
    Check(Army(p, hero) == "0:43x18 1:44x5", "army: yes dismisses it: " + Army(p, hero));
}

HWND WindowOf(DWORD pid);

void Tavern(Player& p, DWORD pid) {
    const auto offered = [&](int slot) {
        const Json j = p.game.Call("game.players");
        const int me = int(j.Find("currentPlayer")->AsInt());
        return int(j.Find("players")->Elements()[size_t(me)].Find("tavern")->Elements()[size_t(slot)].AsInt());
    };
    constexpr int kPortraitX = 268, kGarrisonY = 418, kVisitorY = 515, kTavernX = 153, kTavernY = 261, kHireX = 310, kHireY = 383;
    constexpr int kRightX = 269, kInvitedX = 238, kInviteY = 443;
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "tavern: the town");
    p.Canvas(kPortraitX, kVisitorY), p.Canvas(kPortraitX, kGarrisonY);  // the hero into the garrison
    p.Canvas(kTavernX, kTavernY);
    Screen t = p.Top("TavernWindow");
    Check(t.top == "TavernWindow", "tavern: it opens");
    if (t.top != "TavernWindow") return;
    p.Shot("tavern_nobody");
    const int hired = offered(0), other = offered(1);
    for (int i = 0; i < 3; ++i) p.Canvas(t.x + kRightX, t.y + kInviteY);
    // One back by the wheel: the message has to reach the window's handler.
    PostMessageA(WindowOf(pid), WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(-WHEEL_DELTA)), 0);
    Sleep(400);
    p.Read();
    p.Shot("tavern_chosen");
    const Screen view = p.Right(kCanvasX + t.x + kInvitedX, kCanvasY + t.y + kInviteY, "HeroScreenWindow");
    Check(view.top == "HeroScreenWindow", "tavern: a right click shows the hero (" + view.top + ")");
    if (p.Read().top != "TavernWindow") p.Key("escape");
    Check(p.Top("TavernWindow").top == "TavernWindow", "tavern: the hero's screen closes");
    p.Shot("tavern_after_view");
    p.Canvas(t.x + kHireX, t.y + kHireY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "tavern: hired");
    // The list is of the free heroes by number, without the class of the other offered one: the second of it was chosen.
    const int classOfOther = int(p.Hero(other).Find("class")->AsInt());
    std::vector<int> free;
    constexpr int kHeroes = 156;
    const int came = offered(0);
    for (int id = 0; id < kHeroes && free.size() < 2; ++id) {
        const Json h = p.Hero(id);
        if (h.IsNull() || id == hired) continue;
        if ((h.Find("owner")->AsInt() == -1 || id == came) && id != other && h.Find("class")->AsInt() != classOfOther) free.push_back(id);
    }
    Check(free.size() == 2 && came == free[1], "tavern: the chosen hero came: " + std::to_string(came) + " of " +
                                                  (free.size() == 2 ? std::to_string(free[0]) + ", " + std::to_string(free[1]) : "none"));
    p.Canvas(kTavernX, kTavernY);
    p.Top("TavernWindow");
    p.Shot("tavern_next");
    p.Key("escape");
}

void MapKeys(Player& p) {
    const Screen without = p.Right(kHeroX, kHeroY, "DialogBox");
    Check(without.top != "DialogBox" && p.Top("AdvWindow").top == "AdvWindow", "map: the right click alone: no box (" + without.top + ")");
    p.Hold({"ctrl"});
    const Screen s = p.Right(kHeroX, kHeroY, "DialogBox");
    p.Hold();
    Check(s.top == "DialogBox", "map: Ctrl + right click: the biography (" + s.top + ")");
    p.Key("enter");
    Check(p.Top("AdvWindow").top == "AdvWindow", "map: the box closes");
}

// The picture's pixels as light as the panel's white text in a rectangle; -1: no picture.
int LightPixels(const fs::path& file, int x, int y, int w, int h) {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return -1;
    int n = -1;
    {
        Gdiplus::Bitmap picture(file.wstring().c_str());
        if (picture.GetLastStatus() == Gdiplus::Ok) {
            n = 0;
            for (int j = y; j < y + h; ++j)
                for (int i = x; i < x + w; ++i) {
                    Gdiplus::Color c;
                    picture.GetPixel(i, j, &c);
                    constexpr int kLight = 200;
                    n += c.GetR() > kLight && c.GetG() > kLight && c.GetB() > kLight;
                }
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return n;
}

int Gold(Player& p) {
    const Json h = p.Human();
    return h.IsNull() ? -1 : int(h.Find("resources")->Find("gold")->AsInt());
}

HWND WindowOf(DWORD pid) {
    struct Find { DWORD pid; HWND window; } found{pid, nullptr};
    EnumWindows([](HWND h, LPARAM a) -> BOOL {
        auto& f = *reinterpret_cast<Find*>(a);
        DWORD owner = 0;
        GetWindowThreadProcessId(h, &owner);
        RECT r{};
        if (owner == f.pid && GetClientRect(h, &r) && r.right > 100) f.window = h;
        return f.window == nullptr;
    }, reinterpret_cast<LPARAM>(&found));
    return found.window;
}

int Count(const std::string& text, const std::string& what) {
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
    return n;
}

// The music and the samples stop while another program is in front, as in the original's window procedure; a track that
// the game begins meanwhile (here the town's) waits for the return (g_foregroundApp).
void Focus(Player& p, DWORD pid, const std::string& log) {
    const HWND window = WindowOf(pid);
    Check(window != nullptr, "focus: the game's window");
    Sleep(2000);
    // The message is handled when the game reads it, and a thread of its own stops the music after that.
    int handled = 0;
    const auto activate = [&](WPARAM active) {
        PostMessageA(window, WM_ACTIVATEAPP, active, 0);
        ++handled;
        for (int i = 0; i < 100 && Count(ReadText(log), active ? "the sound resumes" : "the sound stops") * 2 < handled; ++i) Sleep(200);
        Sleep(8000);  // two fades of a second each, several times longer on a loaded machine
    };
    for (const WPARAM active : {FALSE, TRUE}) activate(active);
    const std::string text = ReadText(log);
    Check(text.find("another program is in front: the sound stops (the music played)") != std::string::npos, "focus: the music plays until then");
    Check(text.find("the game is in front again: the sound resumes (no music played)") != std::string::npos, "focus: it has stopped");
    activate(FALSE);
    const std::string again = ReadText(log);
    Check(again.find("(the music played)", text.size()) != std::string::npos, "focus: it played again after the return");
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "focus: the town opens behind the other program");
    Sleep(3000);
    const size_t behind = ReadText(log).size();
    activate(TRUE);
    Check(ReadText(log).find("the sound resumes (no music played)", behind) != std::string::npos, "focus: the town's music waits");
    const size_t front = ReadText(log).size();
    activate(FALSE);
    Check(ReadText(log).find("(the music played)", front) != std::string::npos, "focus: it plays after the return");
    activate(TRUE);
}

// A route of the day before is still the hero's after the computers' turns: M walks it.
void Route(Player& p) {
    const auto place = [&] {
        const Json h = p.Human();
        return h.IsNull() ? std::string() : p.Hero(int(h.Find("currentHero")->AsInt())).Find("position")->Dump();
    };
    p.Key("h");
    const std::string start = place();
    p.Click(kHeroX + 2 * 32, kHeroY + 2 * 32);
    p.Key("e");
    for (int i = 0; i < 10; ++i) {
        const Screen s = p.Until([](const Screen& r) { return r.phase.compare(0, 6, "human ") == 0; }, 60);
        if (i > 0 && s.top == "AdvWindow") break;
        p.Key("enter");
    }
    Check(!start.empty() && place() == start, "route: the hero stands at the start of the next day");
    p.Key("m");
    p.Top("AdvWindow");
    Check(place() != start, "route: M goes on along the route of the day before");
}

// A battle won with the exe's menu command (its handler runs inside the walk that led to the battle), then a walk: the
// hero leaves the battle's cell and stands on its new one, one hero on the map.
void Leave(Player& p) {
    const auto heroes = [&](int x, int y) {
        Json a = Json::Object();
        a["x"] = x, a["y"] = y, a["z"] = 0, a["w"] = 1, a["h"] = 1;
        const Json r = p.game.Call("map.cells", a);
        const Json* cell = r.Find("rows");
        const Json& c = cell->Elements()[0].Elements()[0];
        const Json* id = c.Find("hero");
        return id ? int(id->AsInt()) : -1;
    };
    const auto place = [&] { return p.Hero(p.CurrentHero()).Find("position")->Dump(); };
    constexpr int kMonsterDx = 2, kMonsterDy = -3, kBattleX = 6, kBattleY = 3, kKillOpposing = 0xb799;
    for (int i = 0; i < 2; ++i) p.Click(kHeroX + kMonsterDx * 32, kHeroY + kMonsterDy * 32);
    if (p.Until([](const Screen& s) { return s.top != "AdvWindow"; }, 30).top == "DialogBox") p.Key("enter");
    Check(p.Top("CombatWindow").top == "CombatWindow", "leave: the battle");
    const std::string battle = place();
    Json id = Json::Object();
    id["id"] = kKillOpposing;
    p.game.Call("input.menu", id);
    Check(p.Top("CombatResultsWindow").top == "CombatResultsWindow", "leave: won");
    p.Key("enter");
    p.Top("AdvWindow");
    Check(heroes(kBattleX, kBattleY) == -1, "leave: the hero after the battle is off its cell again");
    for (int i = 0; i < 2; ++i) p.Click(kHeroX + 32, kHeroY + 2 * 32);
    p.Until([&](const Screen&) { return place() != battle; }, 20);
    Check(place() != battle, "leave: the hero walks on");
    Check(heroes(kBattleX, kBattleY) == -1, "leave: no second hero on the battle's cell");
}

// The end of town::view: whoever was selected before, the hero in the gates of the town left is the current one.
void Gates(Player& p) {
    p.Until([&](const Screen&) { return p.CurrentHero() != -1; }, 20);
    const int hero = p.CurrentHero();
    const auto town = [&] {
        for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
        return p.Top("TownScreenWindow").top == "TownScreenWindow";
    };
    constexpr int kPortraitX = 268, kGarrisonY = 418, kVisitorY = 515;
    Check(hero != -1, "gates: a hero is the current one: " + std::to_string(hero));
    Check(town(), "gates: the town, by its row");
    p.Key("escape");
    Check(p.Top("AdvWindow").top == "AdvWindow" && p.CurrentHero() == hero, "gates: the hero is chosen, not the town");
    town();
    p.Canvas(kPortraitX, kVisitorY), p.Canvas(kPortraitX, kGarrisonY);
    Check(p.CurrentHero() == -1, "gates: in the garrison no hero is the current one");
    p.Canvas(kPortraitX, kGarrisonY), p.Canvas(kPortraitX, kVisitorY);
    p.Key("escape");
    p.Top("AdvWindow");
    p.Shot("gates");
    Check(p.CurrentHero() == hero, "gates: the hero back in the gates is the current one");
}

// The adventure map's menu (F5): the button under the pointer is explained in the status line, a left click beside the
// box closes it, and no frame keeps the shadow of a box that is gone. F5 without a pointer's place opens it in the corner.
void AdvMenu(Player& p, const fs::path& work) {
    constexpr int kBoxW = 0x68, kButtonX = 0x34, kButtonY = 0x24, kButtonStep = 0x22, kShadow = 8, kLineX = 200, kLineH = 18;
    constexpr DWORD kPatience = 20000;
    const int lineY = 556 + kHeight - 600;
    const fs::path frames = work / "menu frames";
    std::error_code ec;
    fs::create_directories(frames, ec);
    const auto call = [&](const char* method, const char* key, const std::string& value) {
        Json c = Json::Object();
        c[key] = value;
        p.game.Call(method, c);
    };
    const auto move = [&](int x, int y) {
        Json c = Json::Object();
        c["x"] = x, c["y"] = y;
        p.game.Call("input.move", c);
        Sleep(400);
    };
    const auto shot = [&](const char* name) {
        const fs::path file = work / (std::string(name) + ".png");
        call("ui.screenshot", "path", file.string());
        return file;
    };
    // Bright ground under the corner: the view as far up and left as the map goes shows its frame there at least.
    move(kWidth / 2, kHeight / 2);
    const fs::path before = shot("menu-before");
    call("ui.record", "folder", frames.string());
    p.Key("f5");
    Check(p.Top("HdAdvMenu").top == "HdAdvMenu", "advmenu: F5 opens it");
    move(kWidth / 2, kHeight / 2);
    fs::path last = shot("menu-open");
    for (int i = 0; i < 3; ++i) {
        move(kButtonX, kButtonY + kButtonStep * i);
        fs::path now;
        bool said = false;
        for (const DWORD end = GetTickCount() + kPatience; !said && int32_t(end - GetTickCount()) > 0; Sleep(150)) {
            now = shot(("menu-hint" + std::to_string(i)).c_str());
            said = ChangedPercent(last, now, kLineX, lineY, kWidth - 2 * 208, kLineH) > 0;
        }
        Check(said, "advmenu: the status line explains button " + std::to_string(i));
        last = now;
    }
    p.Click(kWidth / 2, kHeight / 2);
    Check(p.Top("AdvWindow").top == "AdvWindow", "advmenu: a left click beside the box closes it");
    call("ui.record", "folder", "");
    int gone = 0, shadows = 0;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(frames, ec)) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
        if (ChangedPercent(before, file, 0, 0, kBoxW, kBoxW) > 10) continue;  // the box is there
        ++gone;
        shadows += ChangedPercent(before, file, kBoxW, kShadow, kShadow, kBoxW) > 10;
    }
    p.Key("f5");
    p.Top("HdAdvMenu");
    p.Key("escape");
    Check(p.Top("AdvWindow").top == "AdvWindow", "advmenu: Escape closes it");
    // The quick combat button is the switch the battles take: the game begins with it off, and after the click the battle
    // begins with its results.
    p.Key("f5");
    p.Top("HdAdvMenu");
    p.Click(kButtonX, kButtonY + kButtonStep * 2);
    p.Top("AdvWindow");
    Check(gone > 0 && shadows == 0, "advmenu: the shadow goes with the box (" + std::to_string(gone) + " frames without the box, " +
                                        std::to_string(shadows) + " with its shadow)");
    QuickFirst(p, work);
}

// The replay of the computers' moves stops on Esc (HD's replay; on any key or click the original's).
void Replay(Player& p, const std::string& log) {
    for (int day = 0; day < 2; ++day) {
        p.Key("e");
        for (int i = 0; i < 10; ++i) {
            const Screen s = p.Until([](const Screen& r) { return r.phase.compare(0, 6, "human ") == 0; }, 60);
            if (i > 0 && s.top == "AdvWindow") break;
            p.Key("enter");
        }
    }
    const auto replay = [&](bool stop) {
        p.Key("a");
        Check(p.Top("AdventureOptionsWindow").top == "AdventureOptionsWindow", "replay: the adventure options");
        const auto send = [&](const char* key) {
            Json k = Json::Object();
            k["key"] = key;
            p.game.Call("input.key", k);
        };
        send("r");
        if (stop) send("escape");
        p.Until([](const Screen& r) { return r.top == "AdvWindow"; }, 60);
    };
    replay(false);
    const size_t before = ReadText(log).size();
    Check(ReadText(log).find("replay of the moves: to its end") != std::string::npos, "replay: runs to its end");
    replay(true);
    Check(ReadText(log).find("replay of the moves: stopped by the player", before) != std::string::npos, "replay: Esc stops it");
}

// The share of a rectangle's pixels that differ between two pictures, in percent; -1: no picture.
int DifferentPixels(const fs::path& before, const fs::path& after, int x, int y, int w, int h) {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return -1;
    int different = -1;
    {
        Gdiplus::Bitmap a(before.wstring().c_str()), b(after.wstring().c_str());
        if (a.GetLastStatus() == Gdiplus::Ok && b.GetLastStatus() == Gdiplus::Ok) {
            int n = 0;
            for (int j = y; j < y + h; ++j)
                for (int i = x; i < x + w; ++i) {
                    Gdiplus::Color ca, cb;
                    a.GetPixel(i, j, &ca), b.GetPixel(i, j, &cb);
                    n += ca.GetValue() != cb.GetValue();
                }
            different = n;
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return different;
}
int ChangedPercent(const fs::path& before, const fs::path& after, int x, int y, int w, int h) {
    const int n = DifferentPixels(before, after, x, y, w, h);
    return n < 0 ? n : 100 * n / (w * h);
}

// The pixels of a text in red: a palette index that means another colour. -1: no picture.
int RedPixels(const fs::path& picture, int x, int y, int w, int h) {
    constexpr int kBright = 160, kDark = 80;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return -1;
    int red = -1;
    {
        Gdiplus::Bitmap a(picture.wstring().c_str());
        if (a.GetLastStatus() == Gdiplus::Ok) {
            red = 0;
            for (int j = y; j < y + h; ++j)
                for (int i = x; i < x + w; ++i) {
                    Gdiplus::Color c;
                    a.GetPixel(i, j, &c);
                    red += c.GetR() > kBright && c.GetG() < kDark && c.GetB() < kDark;
                }
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return red;
}

// The first scenario of the first Shadow of Death campaign, then its briefing from the game. HD moves the window up and
// left of the original's 800x600, whose right edge must keep the map (the constructor draws there on a bitmap of its own).
void Briefing(Player& p, const fs::path& work) {
    LeaveBattle(p, "menu");
    p.Canvas(620, 70);  // New Game
    p.Top("GameTypeWindow");
    p.Canvas(645, 310);  // Campaign
    p.Top("CampaignSetWindow");
    p.Canvas(640, 85);  // The Shadow of Death
    p.Top("CampaignWindow");
    p.Canvas(200, 130);
    const Screen brief = p.Top("CampaignBrief");
    Check(brief.top == "CampaignBrief", "briefing: the campaign's first window");
    if (brief.top != "CampaignBrief") return;
    Sleep(1500);  // the window's opening empties the input queue
    p.Canvas(473, 461);  // the first bonus
    p.Canvas(517, 532);  // Begin
    Check(p.Start(), "briefing: the scenario begins");
    p.Shot("briefing-map");
    const auto shot = [&](const char* name) {
        const fs::path file = work / name;
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        return file;
    };
    const fs::path map = shot("map.png");
    p.Key("i");
    const Screen again = p.Top("CampaignBrief");
    Check(again.top == "CampaignBrief", "briefing: I opens it");
    const fs::path open = shot("open.png");
    constexpr int kStripX = 780, kStripY = 40, kStripW = 18, kStripH = 520;
    constexpr int kAnimated = 10;  // the map's own animation may change a few pixels
    const int changed = ChangedPercent(map, open, kCanvasX + kStripX, kCanvasY + kStripY, kStripW, kStripH);
    Check(changed >= 0 && changed <= kAnimated, "briefing: the map beside it is kept (" + std::to_string(changed) + "% changed)");
    p.Shot("briefing");
    Sleep(1500);
    p.Key("escape");
    const Screen back = p.Top("AdvWindow");
    p.Shot("briefing-back");
    Check(back.top == "AdvWindow", "briefing: back to the map (" + back.top + ")");

    // The save window, whose constructor draws before the window is open: what it draws at a wrong
    // place is left above the window, for only the window's own rectangle is drawn over it.
    Sleep(1500);
    const fs::path before = shot("save-map.png");
    p.Key("s");
    Check(p.Top("LobbyWindow").top == "LobbyWindow", "briefing: S opens the save window");
    const fs::path save = shot("save-open.png");
    constexpr int kAboveX = 320, kAboveY = 1, kAboveW = 330, kAboveH = 5;
    const int above = ChangedPercent(before, save, kCanvasX + kAboveX, kCanvasY + kAboveY, kAboveW, kAboveH);
    Check(above >= 0 && above <= kAnimated, "briefing: the map above the save window is kept (" + std::to_string(above) + "% changed)");
    p.Shot("save");
    Sleep(1500);
    p.Key("escape");
    const Screen closed = p.Top("AdvWindow");
    Check(closed.top == "AdvWindow", "briefing: the save window closes (" + closed.top + ")");
}

// HD's window procedure puts the wheel into the queue whatever loop runs; the recruit window's loop is an executive's.
void Wheel(Player& p, DWORD pid) {
    const HWND window = WindowOf(pid);
    Check(window != nullptr, "wheel: the game's window");
    for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
    Check(p.Top("TownScreenWindow").top == "TownScreenWindow", "wheel: the town");
    const int gold = Gold(p);
    constexpr int kDwellingX = 38, kDwellingY = 475, kImpCost = 50, kNotches = 3;
    p.Canvas(kDwellingX, kDwellingY);
    Check(p.Top("RecruitWindow").top == "RecruitWindow", "wheel: the recruit window");
    // HD moves a lying slider while the pointer is within its width: the middle of the window.
    Json at = Json::Object();
    at["x"] = kWidth / 2, at["y"] = kHeight / 2;
    p.game.Call("input.move", at);
    p.Shot("wheel0");
    for (int i = 0; i < kNotches; ++i) {
        PostMessageA(window, WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(-WHEEL_DELTA)), 0);
        Sleep(400);
        p.Read();
    }
    p.Shot("wheel");
    p.Key("enter");
    p.Top("TownScreenWindow");
    const int spent = gold - Gold(p);
    Check(spent == (1 + kNotches) * kImpCost, "wheel: three notches from the one the window opens with, four imps: spent " + std::to_string(spent));
}

// The message of the middle button carries the place on the 800x600 canvas, not on the larger surface.
void Middle(Player& p, DWORD pid) {
    const HWND window = WindowOf(pid);
    Check(window != nullptr, "middle: the game's window");
    constexpr int kArtifactCheat = 0xafc8, kHelmUnicorn = 19, kSkullHelmet = 20, kHeadX = 528, kHeadY = 50;
    for (int artifact : {kHelmUnicorn, kSkullHelmet}) {
        Json id = Json::Object();
        id["id"] = kArtifactCheat + artifact;
        p.game.Call("input.menu", id);
        p.Read();
    }
    for (int i = 0; i < 2 && p.Read().top != "HeroScreenWindow"; ++i) p.Click(kHeroRowX, kHeroRowY);
    Check(p.Top("HeroScreenWindow").top == "HeroScreenWindow", "middle: the hero's screen");
    Json at = Json::Object();
    at["x"] = kCanvasX + kHeadX, at["y"] = kCanvasY + kHeadY;
    p.game.Call("input.move", at);
    p.Read();
    PostMessageA(window, WM_MBUTTONUP, 0, 0);
    Check(p.Top("HdSlotArtifacts").top == "HdSlotArtifacts", "middle: the list of the head's artifacts");
    p.Shot("middle");
}

// HD's costumes on the map with SoD_SP: SoD_SP counts the hero's movement of a day after the costume is on.
void Suits(Player& p) {
    constexpr int kArtifactCheat = 0xafc8, kBootsOfSpeed = 98, kBootsMovement = 600;
    const auto screen = [&](const char* suit) {
        for (int i = 0; i < 2 && p.Read().top != "HeroScreenWindow"; ++i) p.Click(kHeroRowX, kHeroRowY);
        Check(p.Top("HeroScreenWindow").top == "HeroScreenWindow", "suits: the hero's screen");
        p.Hold({"ctrl"});
        p.Key(suit);
        p.Hold();
        p.Key("escape");
        p.Top("AdvWindow");
    };
    screen("1");
    Json id = Json::Object();
    id["id"] = kArtifactCheat + kBootsOfSpeed;
    p.game.Call("input.menu", id);
    p.Read();
    screen("2");
    const auto movement = [&](const char* suit) {
        p.Key(suit);
        return int(p.Hero(p.CurrentHero()).Find("maxMovement")->AsInt());
    };
    const int booted = movement("2"), plain = movement("1"), again = movement("2");
    Check(booted - plain == kBootsMovement && again == booted,
          "suits: the movement follows the boots: " + std::to_string(booted) + ", " + std::to_string(plain) + ", " + std::to_string(again));
}

// The steps themselves are test_smooth_walk.cpp's.
void Walk(Player& p) {
    const auto place = [&] { return p.Hero(p.CurrentHero()).Find("position")->Dump(); };
    const std::string start = place();
    for (int i = 0; i < 2; ++i) p.Click(kHeroX + 32, kHeroY + 2 * 32);
    p.Until([&](const Screen&) { return place() != start; }, 20);
    Check(place() != start, "walk: the hero walks smoothly to the cell: " + start + " to " + place());
    p.Shot("walk");
    Check(p.Top("AdvWindow").top == "AdvWindow", "walk: the map takes input again");
}

void BattleKeys(Player& p, const fs::path& work) {
    const Screen battle = p.WalkToBattle();
    Check(battle.top == "CombatWindow", "battle: it begins");
    Sleep(1500);
    constexpr int kFieldHeroX = 40, kFieldHeroY = 60, kGogX = 80, kGogY = 312, kBookX = 669, kBookY = 567;
    const auto look = [&](int x, int y, const std::string& window, const std::string& what) {
        p.Hold({"alt"});
        const Screen s = p.Right(kCanvasX + x, kCanvasY + y, window);
        p.Hold();
        Check(s.top == window, "battle: Alt + right click on " + what + ": " + s.top);
        if (p.Read().top != "CombatWindow") p.Key("escape");
        Check(p.Top("CombatWindow").top == "CombatWindow", "battle: " + what + " closed");
    };
    p.Shot("battle");
    {
        // The third line of "spell points" in Russian, which the English exe's box cuts off (kPanelPlacesRus).
        const fs::path file = work / "panel.png";
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        // The panel stands beside the field; a screen without that room shows none of it before the pointer is on the hero.
        constexpr int kNumberX = -74, kNumberY = 171, kNumberW = 62, kNumberH = 9, kFewest = 20;
        if (kCanvasX + kNumberX >= 0) {
            const int light = LightPixels(file, kCanvasX + kNumberX, kCanvasY + kNumberY, kNumberW, kNumberH);
            Check(light >= kFewest, "battle: the hero panel shows the number of spell points: " + std::to_string(light) + " light pixels");
        }
    }
    look(kFieldHeroX, kFieldHeroY, "HeroScreenWindow", "the hero");
    look(kGogX, kGogY, "StackEffectsWindow", "a stack");
    // The quick spells' list: SoD_SP keeps their keys with the panel off (this part's ini).
    // It stays after the button's release, unlike the button's own hint.
    p.Hold({"alt"});
    p.Right(kCanvasX + kBookX, kCanvasY + kBookY, "DialogBox");
    p.Hold();
    Check(p.Read().top == "DialogBox", "battle: Alt + right click on the spell book lists the quick spells, their panel off");
    p.Key("enter");
}

// ---- SoD_SP's Advanced Dialogs ----

void Objects(Player& p) {
    constexpr int kMenuReveal = 0x9ccd, kEntrance = 0x1000;
    constexpr int kRadarSide = 144, kRadarY = 26;  // the small map in the right panel
    const int radarX = kWidth - 170;
    // Every kind the mod has a window for, by the window it opens. 34 is another player's hero (the current one is not
    // asked for here): it opens too, SoD_SP's look goes past HD+'s heroView hook (HdPlus_HeroViewChain).
    struct Kind { int type; const char* window; };
    const std::string kPicture = "SodSpPictureWindow";
    const std::vector<Kind> kinds = {
        {5, ""}, {6, ""}, {7, ""}, {12, ""}, {16, ""}, {17, ""}, {20, ""}, {22, ""}, {24, ""}, {25, ""}, {29, ""}, {34, "HeroScreenWindow"},
        {39, ""}, {53, ""}, {54, ""}, {55, ""}, {59, "DialogBox"}, {62, "HeroScreenWindow"}, {63, ""}, {78, ""}, {79, ""}, {81, ""}, {82, ""}, {83, ""},
        {84, ""}, {85, ""}, {86, ""}, {88, ""}, {89, ""}, {90, ""}, {91, "DialogBox"}, {93, ""}, {95, "TavernWindow"}, {98, ""}, {101, ""},
        {102, ""}, {104, ""}, {105, ""}, {108, ""}, {109, ""}, {112, ""}, {113, ""}, {215, ""}};
    Json menu = Json::Object();
    menu["id"] = kMenuReveal;
    p.game.Call("input.menu", menu);
    Sleep(1500);
    const Json info = p.game.Call("map.info");
    const int size = int(info.Find("size")->AsInt());
    std::vector<Json> rows;  // the ground level, a few rows in each answer
    for (int y = 0; y < size; y += 16) {
        Json rect = Json::Object();
        rect["x"] = 0, rect["y"] = y, rect["w"] = size, rect["h"] = 16;
        const Json part = p.game.Call("map.cells", rect);
        for (const Json& row : part.Find("rows")->Elements()) rows.push_back(row);
    }
    int opened = 0;
    for (const Kind& kind : kinds) {
        const std::string wanted = *kind.window ? kind.window : kPicture;
        bool found = false;
        for (int from = 0; from < size && !found; ++from)
            for (int x = 0; x < size && !found; ++x) {
                const int y = (from + size / 4) % size;  // the upper edge last
                const Json& cell = rows[size_t(y)].Elements()[size_t(x)];
                const Json* type = cell.Find("objectType");
                if (!type || type->AsInt() != kind.type || !(cell.Find("flags")->AsInt() & kEntrance)) continue;
                p.Click(radarX + (2 * x + 1) * kRadarSide / (2 * size), kRadarY + (2 * y + 1) * kRadarSide / (2 * size));
                // Another cell first: the game notices the pointer's cell of the screen, not that the map under it has moved.
                Json at = Json::Object();
                at["x"] = kHeroX + 64, at["y"] = kHeroY + 64;
                p.game.Call("input.move", at);
                Sleep(400);  // both moves in one frame would leave the hover on the cell before
                Json one = Json::Object();
                one["x"] = x, one["y"] = y, one["w"] = 1, one["h"] = 1;
                const Json now = p.game.Call("map.cells", one);
                const Json* there = now.Find("rows")->Elements()[0].Elements()[0].Find("objectType");
                if (!there || there->AsInt() != kind.type) continue;  // the current hero stands there
                found = true;
                p.Hold({"alt"});
                const std::string name = "object_" + std::to_string(kind.type);
                const Screen s = p.Right(kHeroX, kHeroY, wanted, name);
                p.Hold();
                const bool ok = s.top == wanted;
                opened += ok;
                std::printf("  object %d at %d, %d: %s\n", kind.type, x, y, s.top.c_str());
                if (!ok && kind.type != 53) Check(false, "objects: the window of type " + std::to_string(kind.type) + " is " + wanted);
                for (int i = 0; i < 3 && p.Read().top != "AdvWindow"; ++i) p.Key("escape");
                if (kind.type != 98) continue;
                const Screen plain = p.Right(kHeroX, kHeroY, "QuickTownWindow", "object_without_alt");
                Check(plain.top != kPicture, "objects: without Alt the game's own view (" + plain.top + ")");
            }
    }
    // The player's own hero, two cells left of the view's middle (in the middle itself the game answers before the mod).
    Json mine = Json::Object();
    mine["player"] = 0;
    const Json list = p.game.Call("game.heroes", mine);
    const auto& own = list.Find("heroes")->Elements();
    Check(!own.empty(), "objects: a hero of the player's own");
    if (!own.empty()) {
        const auto& at = own[0].Find("position")->Elements();
        const int x = int(at[0].AsInt()), y = int(at[1].AsInt());
        p.Click(radarX + (2 * (x + 2) + 1) * kRadarSide / (2 * size), kRadarY + (2 * y + 1) * kRadarSide / (2 * size));
        Json away = Json::Object();
        away["x"] = kHeroX + 64, away["y"] = kHeroY + 64;
        p.game.Call("input.move", away);
        Sleep(400);
        p.Hold({"alt"});
        const Screen s = p.Right(kHeroX - 2 * 32, kHeroY, "HeroScreenWindow", "object_own_hero");
        p.Hold();
        Check(s.top == "HeroScreenWindow", "objects: Alt + right click on the player's own hero: " + s.top);
        for (int i = 0; i < 3 && p.Read().top != "AdvWindow"; ++i) p.Key("escape");
    }
    Check(p.Top("AdvWindow").top == "AdvWindow", "objects: all closed");
    Check(opened >= 5, "objects: " + std::to_string(opened) + " kinds opened");
}

// ---- HD's shipped "every battle a quick combat first" ----

void QuickFirst(Player& p, const fs::path& work) {
    Screen s;
    for (int i = 0; i < 3 && s.top != "CombatResultsWindow" && s.top != "CombatWindow"; ++i) {
        p.Walk(2, -3);
        s = p.Until([](const Screen& r) { return r.top == "CombatResultsWindow" || r.top == "CombatWindow"; }, 25);
    }
    Check(s.top == "CombatResultsWindow", "quick: the results come first: " + s.top);
    p.Shot("quick-results");
    if (s.top != "CombatResultsWindow") return;
    p.Key("escape");
    const Screen field = p.Top("CombatWindow");
    Check(field.top == "CombatWindow" && field.screen == "battle", "quick: Cancel begins the battle on the field: " + field.top);

    // No fade hides a battle's closing at this size: no frame may show what lay under its window (the first results).
    const fs::path frames = work / "frames";
    std::error_code ec;
    const auto record = [&](bool on) {
        if (on) fs::remove_all(frames, ec), fs::create_directories(frames, ec);
        Json c = Json::Object();
        c["folder"] = on ? frames.string() : "";
        p.game.Call("ui.record", c);
    };
    const auto shown = [&] {
        std::vector<fs::path> all;
        for (const auto& e : fs::directory_iterator(frames, ec)) all.push_back(e.path());
        std::sort(all.begin(), all.end());
        return all;
    };
    const auto results = [&] {  // Q, its question
        p.Until([](const Screen& r) { return r.phase.compare(0, 6, "human ") == 0; });
        p.Key("q");
        if (p.Read().top == "DialogBox") p.Key("enter");
        return p.Top("CombatResultsWindow").top == "CombatResultsWindow";
    };
    // The map's panel beside the battle: darkened while the battle is there. The results window's middle.
    const int panelX = kWidth - 40, panelY = 100, panelW = 30, panelH = 500, middleX = kWidth / 2 - 100, middleW = 200;
    Check(results(), "quick: Q finishes it");
    record(true);
    p.Key("escape");
    Check(p.Top("CombatWindow").top == "CombatWindow", "quick: Cancel again");
    record(false);
    std::vector<fs::path> seen = shown();
    int bright = 0;
    for (const fs::path& f : seen) bright += ChangedPercent(seen.front(), f, panelX, panelY, panelW, panelH) != 0;
    Check(seen.size() > 1 && bright == 0, "quick: no picture of the map between the two battles: " + std::to_string(bright));
    Check(results(), "quick: Q again");
    record(true);
    p.Key("enter");
    Check(p.Top("AdvWindow").top == "AdvWindow", "quick: the result is kept");
    record(false);
    seen = shown();
    constexpr int kSamePercent = 10;  // the map's animations
    int stale = 0;
    for (const fs::path& f : seen)
        stale += ChangedPercent(seen.front(), f, panelX, panelY, panelW, panelH) != 0 &&
                 ChangedPercent(seen.back(), f, middleX, panelY, middleW, panelH) > kSamePercent;
    Check(seen.size() > 1 && stale == 0, "quick: the map comes back without the old results: " + std::to_string(stale));
}

// ---- the folders of the scenario, load and save lists ----

const wchar_t* const kFolder = L"\u041a\u0430\u0440\u0442\u044b \u0434\u0440\u0443\u0433\u0430";  // two words in Cyrillic

// Places in the list's window, from its corner.
constexpr int kListX = 414 + 100, kListY = 81 + 10, kRowX = 57 + 100, kFirstRowY = 122 + 12, kFileRowStep = 25;
constexpr int kBeginX = 414 + 80, kBeginY = 535 + 20;

// The game begun on the map that is only in the folder.
bool BeginInFolder(Player& p) {
    p.Top("MainMenu");
    p.Canvas(620, 70);
    p.Top("GameTypeWindow");
    p.Canvas(650, 70);
    const Screen list = p.Top("LobbyWindow");
    Check(list.top == "LobbyWindow", "folders: the scenario list");
    p.Canvas(list.x + kListX, list.y + kListY);
    p.Shot("folders_root");
    p.Canvas(list.x + kRowX, list.y + kFirstRowY);  // the folder: the only row
    p.Shot("folders_inside");
    Sleep(600);                                    // (no double click)
    p.Canvas(list.x + kBeginX, list.y + kBeginY);   // ".." or the file, whichever HD selects: the newest file
    return p.Start();
}

// The game begun on a random map of a template.
// The scenario list: a click on a map redraws the flags only. In the Russian game the strip kept under them lay over the
// end of "Allies:" and cut it off (the Russian exe does it too: 0x585433 against the label's place 0x57a6c1).
void LobbyLabels(Player& p, const fs::path& work) {
    constexpr int kSingleX = 620, kScenarioX = 650, kMenuY = 70, kListX = 514, kListY = 90;
    constexpr int kRowX = 210, kRowY = 134, kLabelX = 414, kLabelY = 403, kLabelW = 66, kLabelH = 23, kAwayX = 580;
    p.Top("MainMenu");
    p.Canvas(kSingleX, kMenuY);
    p.Top("GameTypeWindow");
    p.Canvas(kScenarioX, kMenuY);
    const Screen list = p.Top("LobbyWindow");
    Check(list.top == "LobbyWindow", "lobby: the window opens");
    const auto shot = [&](const std::string& name) {
        Json at = Json::Object();
        at["x"] = kCanvasX + list.x + kAwayX, at["y"] = 2;
        p.game.Call("input.move", at);
        Sleep(500);
        const fs::path file = work / (name + ".png");
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        p.Shot(name);
        return file;
    };
    p.Canvas(list.x + kListX, list.y + kListY);
    Sleep(600);
    const fs::path before = shot("lobby-open");
    p.Canvas(list.x + kRowX, list.y + kRowY);
    const fs::path after = shot("lobby-row");
    const int changed = ChangedPercent(before, after, kCanvasX + list.x + kLabelX, kCanvasY + list.y + kLabelY, kLabelW, kLabelH);
    Check(changed == 0, "lobby: the allies' label stays whole after a click in the list (" + std::to_string(changed) + "% changed)");
    p.Key("escape");
}

bool BeginRandomMap(Player& p) {
    p.Top("MainMenu");
    p.Canvas(620, 70);
    p.Top("GameTypeWindow");
    p.Canvas(650, 70);
    const Screen list = p.Top("LobbyWindow");
    const auto at = [&](int x, int y) { p.Canvas(list.x + x, list.y + y); };
    at(414 + 100, 105 + 10);  // "show the random map's options"
    Sleep(600);
    p.Shot("random_page");
    at(0xa1 + 100, 0x38 + 10);  // the template's name
    Sleep(600);
    p.Shot("random_templates");
    at(0xa1 + 60, 0x38 + 25 * 2 + 12);  // the third row
    Sleep(600);
    p.Shot("random_chosen");
    at(72 + 10, 354 + 10);  // the first road
    at(75 + 20, 291 + 8);   // the teams
    Sleep(600);
    p.Shot("random_teams");
    p.Key("escape");
    p.Shot("random_ready");
    at(kBeginX, kBeginY);
    return p.Start();
}

void RandomMap(Player& p, const fs::path& work, const std::string& log) {
    p.Shot("random_map");
    std::error_code ec;
    std::vector<std::wstring> made;
    for (const auto& e : fs::directory_iterator(work / "random_maps", ec)) made.push_back(e.path().stem().wstring());
    Check(made.size() == 1, "random: one map is made (" + std::to_string(made.size()) + ")");
    // "<player> 2026.12.25 10;30 <template>"
    const auto digit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
    bool dated = false;
    for (size_t i = 0; made.size() == 1 && i + 17 < made[0].size(); ++i) {
        const wchar_t* t = made[0].c_str() + i;
        dated |= t[0] == L' ' && digit(t[1]) && t[5] == L'.' && t[8] == L'.' && t[11] == L' ' && t[14] == L';' && digit(t[16]);
    }
    Check(dated, "random: the file is named by the date and the template");
    if (made.size() == 1) std::printf("  the map's file: %s\n", fs::path(made[0]).u8string().c_str());
    const std::string text = ReadText(log);
    Check(Count(text, "TRandomMapRequest::generate ") == 1 && Count(text, "newMap: ") == 1, "random: generated once and begun");
    // HdScenarioSetup's numbers: the template (7th) is the second line of the list, dirt roads (11th) are unticked.
    const std::string ini = ReadText(work / "H3SOD_Data" / "h3_game.ini");
    const size_t kept = ini.find("RandomMapSettings=");
    std::vector<int> numbers;
    for (size_t i = kept == std::string::npos ? ini.size() : kept + 18; i < ini.size() && ini[i] != '\r' && ini[i] != '\n'; ++i) {
        if (ini[i] == '-' || (ini[i] >= '0' && ini[i] <= '9')) {
            size_t used = 0;
            numbers.push_back(std::stoi(ini.substr(i), &used));
            i += used - 1;
        }
    }
    Check(numbers.size() == 14 && numbers[7] == 1 && numbers[11] == 0 && numbers[12] == 1, "random: the settings are kept");
}

// The folder's icon in every frame shown while a file of the list is clicked (found in a playtest, 2026-12-25: the row
// was empty for a frame, as in HD Mod). ui.record writes the frames that differ as 24-bit BMP files.
void FolderRowSteady(Player& p, const Screen& list, const fs::path& work) {
    constexpr int kIconX = 34, kIconW = 18, kIconH = 14;
    const fs::path frames = work / "frames";
    std::error_code ec;
    fs::create_directories(frames, ec);
    const auto record = [&](const std::string& folder) {
        Json c = Json::Object();
        c["folder"] = folder;
        p.game.Call("ui.record", c);
    };
    const auto icon = [&](const fs::path& file) {
        std::ifstream f(file, std::ios::binary);
        const std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        std::string out;
        constexpr size_t kHeaders = 54;
        if (b.size() < kHeaders) return out;
        int32_t w = 0, h = 0;
        std::memcpy(&w, &b[18], sizeof w), std::memcpy(&h, &b[22], sizeof h);
        const size_t line = (size_t(w) * 3 + 3) & ~size_t(3);
        for (int y = 0; y < kIconH; ++y) {
            const int row = kCanvasY + list.y + kFirstRowY - kIconH / 2 + y;
            const size_t at = kHeaders + size_t(h > 0 ? h - 1 - row : row) * line + size_t(kCanvasX + list.x + kIconX) * 3;
            if (at + kIconW * 3 <= b.size()) out.append(&b[at], size_t(kIconW) * 3);
        }
        return out;
    };
    record(frames.string());
    for (int i = 0; i < 2; ++i) {
        p.Canvas(list.x + kRowX, list.y + kFirstRowY + kFileRowStep);
        Sleep(700);  // (no double click)
    }
    record("");
    int count = 0, other = 0;
    std::string first;
    for (const auto& e : fs::directory_iterator(frames, ec)) {
        const std::string now = icon(e.path());
        if (!count++) first = now;
        other += now != first;
    }
    const bool drawn = first.find_first_not_of(first.empty() ? ' ' : first[0]) != std::string::npos;
    Check(count > 0 && drawn && other == 0, "folders: the folder's row stays drawn at a click on a file (" + std::to_string(count) +
                                                " frames, " + std::to_string(other) + " without it)");
}

void Folders(Player& p, const fs::path& work, const std::string& log) {
    Check(Count(ReadText(log), "newMap: ") == 1, "folders: the map of the folder is begun");
    p.Key("s");
    const Screen save = p.Top("LobbyWindow");
    Check(save.top == "LobbyWindow", "folders: the save list");
    p.Canvas(save.x + kRowX, save.y + kFirstRowY);
    for (const char* key : {"m", "i", "n", "e"}) p.Key(key);
    p.Shot("folders_save");
    p.Key("enter");
    for (int i = 0; i < 4 && p.Read().top != "AdvWindow"; ++i) p.Key("enter");  // "the game is saved"
    int here = 0, root = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(work / "games" / kFolder, ec)) here += e.is_regular_file();
    for (const auto& e : fs::directory_iterator(work / "games", ec))
        root += e.is_regular_file() && e.path().filename().string().find("mine") != std::string::npos;
    Check(here == 1 && root == 0, "folders: the save is in the folder (" + std::to_string(here) + " there, " + std::to_string(root) + " beside it)");
    for (int time = 1; time <= 2; ++time) {
        const std::string name = "folders, load " + std::to_string(time);
        p.Key("l");
        for (int i = 0; i < 4 && p.Read().top == "DialogBox"; ++i) p.Key("enter");
        if (p.Until([](const Screen& s) { return s.top != "AdvWindow"; }).top == "GameTypeWindow") p.Canvas(650, 70);
        const Screen load = p.Top("LobbyWindow");
        Check(load.top == "LobbyWindow", name + ": the load list");
        if (time == 1) p.Canvas(load.x + kRowX, load.y + kFirstRowY);  // later the window opens in the folder itself
        Sleep(600);
        p.Shot("folders_load" + std::to_string(time));
        if (time == 2) FolderRowSteady(p, load, work);
        p.Canvas(load.x + kBeginX, load.y + kBeginY);
        const Screen s = p.Until([](const Screen& r) { return r.screen == "adventure" && r.top == "AdvWindow"; }, 60);
        Check(s.top == "AdvWindow" && Count(ReadText(log), "loadGame: ") == time, name + ": the game is loaded");
    }
    // The load menu's tutorial (it has no saves here) left again: "Single" has the player's saves as before.
    constexpr int kTypeX = 650, kSingleY = 70, kTutorialY = 430;
    p.Key("l");
    for (int i = 0; i < 4 && p.Read().top == "DialogBox"; ++i) p.Key("enter");
    p.Top("GameTypeWindow");
    const auto list = [&](const std::string& name) {
        p.Until([](const Screen& r) { return r.top == "LobbyWindow" || r.top == "DialogBox"; });
        Sleep(1000);
        const fs::path file = work / (name + ".png");
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        p.Shot(name);
        if (p.Read().top == "DialogBox") p.Key("enter");
        return file;
    };
    constexpr int kListW = 200, kRowH = 25;
    p.Canvas(kTypeX, kTutorialY);
    const fs::path none = list("folders_tutorial");
    const Screen lobby = p.Top("LobbyWindow");
    p.Key("escape");
    p.Top("GameTypeWindow");
    p.Canvas(kTypeX, kSingleY);
    const int changed = ChangedPercent(none, list("folders_after_tutorial"), kCanvasX + lobby.x + kRowX, kCanvasY + lobby.y + kFirstRowY - kRowH / 2, kListW, 2 * kRowH);
    Check(changed > 1, "folders: the player's saves are listed after the tutorial's empty list (" + std::to_string(changed) + "% changed)");
}

// The system options show HD's own state in two boxes, "Quick Combat" and "Show object messages"; the Mods window opened from
// them has the same options: its change is seen in the boxes at once.
void SystemBoxesFollowMods(Player& p, const fs::path& work, const fs::path& ini) {
    constexpr int kBoxX = 246, kBoxY = 215, kBoxW = 32, kBoxH = 24;  // the window's
    constexpr int kAwayX = 400, kAwayY = 70;  // the canvas's
    constexpr double kPatience = 20;
    const auto shot = [&](const std::string& name) {
        Json at = Json::Object();
        at["x"] = kCanvasX + kAwayX, at["y"] = kCanvasY + kAwayY;  // (not the edge: the map would scroll)
        p.game.Call("input.move", at);
        Sleep(500);
        const fs::path file = work / (name + ".png");
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        p.Shot(name);
        return file;
    };
    p.Key("o");
    const Screen s = p.Top("SystemOptionsWindow");
    const auto changed = [&](const fs::path& a, const fs::path& b) {
        return ChangedPercent(a, b, kCanvasX + s.x + kBoxX, kCanvasY + s.y + kBoxY, kBoxW, kBoxH);
    };
    const fs::path before = shot("system-before");
    p.ClickButton(test::SystemOptionsId::kMods);
    p.Top("ModsWindow");
    Check(p.ClickText("HD Mod"), "options: HD Mod in the Mods window's list");
    Check(p.ClickText("Сообщения объектов в строке состояния") || p.ClickText("Object messages in the status bar"),
          "options: the messages' option is on its page");
    const bool turned = Within(kPatience, [&] { return ReadText(ini).find("skipMapMessages=0") != std::string::npos; });
    p.Shot("system-mods");
    Check(turned, "options: the messages' option is turned in the Mods window");
    p.Key("escape");
    p.Top("SystemOptionsWindow");
    Check(Within(kPatience, [&] { return changed(before, shot("system-after")) > 1; }), "options: the system options show it at once");
    p.Key("escape");
    p.Top("AdvWindow");
    // SoD_SP's way to write the resources: the map's bar takes it when the windows close, and the old way comes back. With
    // a town chosen: the hero's context draws the bar anew by itself, the town's did not.
    p.Key("t");
    p.Top("AdvWindow");
    constexpr int kResourceBarH = 22;
    const auto bar = [&](const fs::path& a, const fs::path& b) { return DifferentPixels(a, b, 0, kHeight - kResourceBarH, kWidth, kResourceBarH); };
    const auto turn = [&] {
        p.Key("o");
        p.Top("SystemOptionsWindow");
        p.ClickButton(test::SystemOptionsId::kMods);
        p.Top("ModsWindow");
        p.ClickText("SoD_SP");
        Check(p.ClickText("Формат ресурсов") || p.ClickText("Resources Format"), "options: the resources' option is on its page");
        p.Key("escape");
        p.Top("SystemOptionsWindow");
        p.Key("escape");
        p.Top("AdvWindow");
    };
    const fs::path commas = shot("resources-before");
    turn();
    const fs::path plain = shot("resources-turned");
    Check(bar(commas, plain) > 0, "options: the resource bar changes with its option at once");
    turn();
    Check(bar(commas, shot("resources-again")) == 0, "options: the resource bar is as before again");
    p.Key("h");
    p.Top("AdvWindow");
}

// SoD_SP's two option windows. `ini`: where SAVE writes.
void OptionWindows(Player& p, const fs::path& ini) {
    constexpr const char *kOptions = "SodSpOptionsWindow", *kColours = "SodSpColoursWindow", *kPicker = "SodSpColourPicker";
    constexpr int kCheckX = 0x2d + 8, kFirstRow = 0x50 + 8, kPickerKnobRight = 0x1e + 0xf0 - 8, kPickerScrollY = 0x92 + 8;
    const auto open = [&](bool colours, const std::string& where) {
        if (colours) p.Hold({"ctrl"});
        p.Key("f12");
        if (colours) p.Hold();
        const Screen s = p.Top(colours ? kColours : kOptions);
        Check(s.top == (colours ? kColours : kOptions), "options: the key opens the window " + where + " (" + s.top + ")");
        return s;
    };
    const auto close = [&](const std::string& back, const std::string& where) {
        p.Key("enter");
        Check(p.Top(back).top == back, "options: closed " + where);
    };
    const auto save = [&](const std::string& window) {
        p.Key("s");
        Check(p.Top("DialogBox").top == "DialogBox", "options: SAVE asks");
        p.Key("enter");
        Sleep(500);
        Check(p.Top("DialogBox").top == "DialogBox", "options: SAVE answers");
        p.Key("enter");
        Check(p.Top(window).top == window, "options: back in the window");
    };
    // The map: DisablePlague (the first option, on as shipped) turned off and saved; Ctrl + F12: another colour.
    p.Shot("map_before");
    Screen s = open(false, "on the map");
    p.Shot("options_map");
    p.Click(s.x + kCheckX, s.y + kFirstRow);
    p.Shot("options_map_off");
    Check(ReadText(ini).find("disablePlague") == std::string::npos, "options: nothing written before SAVE");
    save(kOptions);
    Check(ReadText(ini).find("disablePlague=0") != std::string::npos, "options: disablePlague=0 in h3_mod.ini");
    close("AdvWindow", "on the map");
    // The Mods window (O, Mods) has the same change: its box of the option switches it on again.
    p.Key("o");
    s = p.Top("SystemOptionsWindow");
    p.ClickButton(test::SystemOptionsId::kMods);
    s = p.Top("ModsWindow");
    Check(s.top == "ModsWindow", "options: the Mods window (" + s.top + ")");
    p.Shot("options_mods");
    p.Key("escape");
    for (int i = 0; i < 3 && p.Until([](const Screen&) { return true; }).top != "AdvWindow"; ++i) p.Key("escape");
    SystemBoxesFollowMods(p, ini.parent_path().parent_path(), ini);
    s = open(true, "on the map, colours");
    p.Shot("colours_map");
    p.Click(s.x + kCheckX, s.y + kFirstRow);
    s = p.Top(kPicker);
    Check(s.top == kPicker, "options: the colour's window");
    p.Shot("colours_pick");
    p.Click(s.x + kPickerKnobRight, s.y + kPickerScrollY);
    p.Shot("colours_picked");
    p.Key("enter");
    Check(p.Top("DialogBox").top == "DialogBox", "options: the colour is set");
    p.Shot("colours_set");
    p.Key("enter");
    p.Top(kColours);
    save(kColours);
    Check(ReadText(ini).find("colorAdventureCoord=") != std::string::npos, "options: the colour in h3_mod.ini");
    close("AdvWindow", "on the map, colours");
    // The coordinates in the status line, in the new colour.
    Json at = Json::Object();
    at["x"] = kHeroX + 64, at["y"] = kHeroY + 32;
    p.game.Call("input.move", at);
    Sleep(500);
    p.Shot("map_after");
    // The hero's screen.
    p.Key("enter");
    Check(p.Top("HeroScreenWindow").top == "HeroScreenWindow", "options: the hero's screen");
    open(false, "on the hero's screen");
    p.Shot("options_hero");
    close("HeroScreenWindow", "on the hero's screen");
    p.Key("escape");
    p.Top("AdvWindow");
    // A battle; then the main menu.
    if (p.WalkToBattle().screen != "battle") {
        Check(false, "options: a battle begins");
        return;
    }
    Sleep(1500);
    open(false, "in a battle");
    p.Shot("options_battle");
    close("CombatWindow", "in a battle");
    open(true, "in a battle, colours");
    close("CombatWindow", "in a battle, colours");
    p.Key("o");
    s = p.Top("CombatOptionsWindow");
    p.Canvas(s.x + 0xf6 + 20, s.y + 0x1a2 + 14);
    p.Top("DialogBox");
    p.Key("enter");
    p.Top("MainMenu");
    open(false, "in the main menu");
    p.Shot("options_menu");
    close("MainMenu", "in the main menu");
    // The other menus, by their buttons' keys.
    const auto menu = [&](const char* key, const std::string& window) {
        p.Key(key);
        Check(p.Top(window).top == window, "options: " + window);
        open(false, "in " + window);
        close(window, "in " + window);
        open(true, "in " + window + ", colours");
        p.Shot("colours_" + window);
        close(window, "in " + window + ", colours");
    };
    menu("h", "HighScoreWindow");
    p.Key("escape");
    p.Top("MainMenu");
    menu("n", "GameTypeWindow");
    p.Key("m");
    Check(p.Top("DialogBox").top == "DialogBox", "options: Multiplayer answers with a message");
    p.Shot("multiplayer");
    p.Key("enter");
    Check(p.Top("GameTypeWindow").top == "GameTypeWindow", "options: and nothing opens");
    menu("c", "CampaignSetWindow");
    menu("s", "CampaignWindow");
    p.Canvas(658 + 66, 480 + 53);  // its button back
    for (int i = 0; i < 3 && p.Until([](const Screen&) { return true; }).top != "GameTypeWindow"; ++i) p.Key("escape");
    menu("s", "LobbyWindow");
}

// ---- the Mods window ----

constexpr int kSmokeMods = 18, kSmokeOptions = 45, kSmokeAdvanced = 5;

// Mods of our own, so that the panel has more mods than it shows: each one's list is longer than a page, with a
// sub-page and advanced options.
void WriteSmokeMods(const fs::path& mods) {
    std::error_code ec;
    for (int m = 0; m < kSmokeMods; ++m) {
        const std::string id = "zz_smoke_" + std::to_string(m);
        fs::create_directories(mods / id / "lang", ec);
        std::string options, items, texts = "\"mod.name\": \"Zz smoke " + std::to_string(m) + "\", \"mod.description\": \"A mod of the smoke test\"";
        const auto option = [&](const std::string& key, bool advanced) {
            options += std::string(options.empty() ? "" : ", ") + "{\"key\": \"" + key + "\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": false" +
                       (advanced ? ", \"visibility\": \"advanced\"}" : "}");
            texts += ", \"option." + key + ".label\": \"Option " + key + "\", \"option." + key + ".hint\": \"The hint of " + key + "\"";
        };
        for (int k = 0; k < kSmokeOptions; ++k) {
            option("plain" + std::to_string(k), false);
            items += (k ? ", \"plain" : "\"plain") + std::to_string(k) + "\"";
        }
        for (int k = 0; k < kSmokeAdvanced; ++k) {
            option("more" + std::to_string(k), true);
            items += ", \"more" + std::to_string(k) + "\"";
        }
        option("inside", false);
        options += ", {\"key\": \"level\", \"type\": \"int\", \"control\": \"slider\", \"scope\": \"ui\", \"default\": 0, \"min\": 0, \"max\": 20}"
                   ", {\"key\": \"tint\", \"type\": \"color\", \"scope\": \"ui\", \"default\": \"#000000\"}";
        for (const char* key : {"level", "tint"})
            texts += std::string(", \"option.") + key + ".label\": \"Option " + key + "\", \"option." + key + ".hint\": \"The hint of " + key + "\"";
        items += ", {\"page\": \"sub\", \"items\": [\"inside\", \"level\", \"tint\"]}";
        texts += ", \"page.sub\": \"The page\"";
        std::ofstream(mods / id / "mod.json") << "{\"schema\": 1, \"id\": \"" << id << "\", \"version\": \"1.0.0\", \"defaultLanguage\": \"en\", "
            << "\"settings\": {\"version\": 1, \"options\": [" << options << "], \"layout\": [" << items << "]}}";
        std::ofstream(mods / id / "lang" / "en.json") << "{" << texts << "}";
    }
}

// From the main menu (h3/ui/mods/mods_window.h): the panel of the mods at the left, the chosen one's header, its options in
// two columns. Some steps failed once: the list kept its place when it became shorter, a page left did not come back to the
// list's place, and the frame changed its colour under the first hint.
void ModsScreen(Player& p, const fs::path& work, DWORD pid) {
    constexpr int kOptionsX = 637, kOptionsY = 307, kModsX = 626, kModsY = 218, kWinX = 16, kWinY = 12;
    // the panel: its switch, its entries (one line each), its scroll bar's arrows
    constexpr int kGlobalX = 36, kGlobalY = 60, kEntryX = 64, kEntryTop = 86, kEntryH = 27, kEntriesShown = 15;
    constexpr int kPanelLeft = 22, kPanelTop = 84, kPanelW = 148, kPanelH = 428, kPanelBarX = 161, kPanelDownY = 502;
    // the header: the switch, the set's arrow, the reset
    constexpr int kSwitchX = 728, kSwitchY = 30, kSetRightX = 501, kSetY = 76, kResetX = 680;
    // the options: two columns, a box with its text at the right
    constexpr int kListLeft = 216, kListTop = 100, kListW = 508, kListH = 396, kRowH = 28, kLeftBox = 238, kLeftText = 292, kRightText = 552,
                  kRightBox = 493;
    constexpr int kHeaderTop = 20, kBarX = 736, kTrackLow = 440;  // the lists' tracks under their knobs
    // a smoke mod's sub-page: a slider and a colour; the colour's window: the red channel's slider
    constexpr int kLevelLeft = 502, kLevelW = 150, kTintX = 649, kRedX = 382, kRedY = 339, kMiddle = 127, kNear = 12, kLevelMiddle = 10;
    constexpr int kHintX = 216, kHintY = 502, kHintW = 528, kHintH = 52;
    constexpr int kFrameX = 300, kFrameY = 2, kFrameW = 400, kFrameH = 12;
    // a smoke mod's list from its end: the advanced box is the last line, its heading over it, the page over that
    constexpr int kEndLines = kListH / kRowH, kLastRow = kEndLines - 1, kPageRow = kEndLines - 3;
    const auto click = [&](int x, int y) { p.Canvas(kWinX + x, kWinY + y); };
    const auto row = [&](int k, int x) { click(x, kListTop + k * kRowH + kRowH / 2); };
    const auto entry = [&](int k) { click(kEntryX, kEntryTop + k * kEntryH + kEntryH / 2); };
    const auto picture = [&](const std::string& name) {
        Sleep(300);
        const fs::path file = work / (name + ".png");
        Json c = Json::Object();
        c["path"] = file.string();
        p.game.Call("ui.screenshot", c);
        p.Shot(name);
        return file;
    };
    const auto shot = [&](const std::string& name) {
        Json at = Json::Object();
        at["x"] = 2, at["y"] = 2;
        p.game.Call("input.move", at);  // the pointer is in the picture
        return picture(name);
    };
    const auto changed = [&](const fs::path& a, const fs::path& b, int x, int y, int w, int h) {
        return ChangedPercent(a, b, kCanvasX + kWinX + x, kCanvasY + kWinY + y, w, h);
    };
    const auto list = [&](const fs::path& a, const fs::path& b) { return changed(a, b, kListLeft, kListTop, kListW, kListH); };
    const auto red = [&](const fs::path& at, int x, int y, int w, int h) { return RedPixels(at, kCanvasX + kWinX + x, kCanvasY + kWinY + y, w, h); };
    const auto panel = [&](const fs::path& a, const fs::path& b) { return changed(a, b, kPanelLeft, kPanelTop, kPanelW, kPanelH); };
    p.Canvas(kOptionsX, kOptionsY);
    p.Top("OptionsMenu");
    Sleep(500);
    const fs::path unlit = shot("mods-entry-before");
    p.Canvas(kModsX, kModsY);
    Check(p.Top("ModsWindow").top == "ModsWindow", "mods: the window opens");
    const fs::path first = shot("mods-first");
    // the shadow of the window, as all the game's dialogs have: a strip at its right is darker than the menu was
    constexpr int kWindowW = 768, kShadowW = 6, kShadowTop = 100, kShadowH = 400;
    Check(changed(unlit, first, kWindowW + 1, kShadowTop, kShadowW, kShadowH) > 50, "mods: the window has a shadow");
    // The switch of all mods takes the built-in ones too (switched off, and SoD_SP and HD Mod stayed on).
    const fs::path ini = work / "H3SOD_Data" / "h3_mod.ini";
    entry(1);  // HD Mod, switched on here
    const fs::path hd = shot("mods-hd");
    Check(panel(first, hd) > 1, "mods: the chosen one is marked");
    // a group folded and open again: its name keeps its place beside the mark, the picture is as before
    constexpr int kGroupMark = 212, kGroupName = 228, kGroupNameW = 120;
    const auto pixels = [&](const fs::path& a, const fs::path& b, int x, int w) {
        return DifferentPixels(a, b, kCanvasX + kWinX + x, kCanvasY + kWinY + kListTop, w, kRowH);
    };
    row(0, kGroupName + 4);
    const fs::path closed = shot("mods-group-closed");
    Check(pixels(hd, closed, kGroupMark, kGroupName - kGroupMark) > 0 && list(hd, closed) > 2, "mods: the group is folded");
    Check(pixels(hd, closed, kGroupName, kGroupNameW) == 0, "mods: the folded group's name stands where it stood");
    row(0, kGroupName + 4);
    Check(list(hd, shot("mods-group-open")) == 0, "mods: open again, as it was");
    click(kGlobalX, kGlobalY);
    const fs::path off = shot("mods-all-off");
    Check(list(hd, off) > 2, "mods: all off, HD Mod's options are gone");
    // HD Mod's switch changes the palette of the texts: the grey of a mod switched off was red without it
    for (const fs::path& at : {hd, off})
        Check(red(at, kPanelLeft, kPanelTop, kPanelW, kPanelH) == 0 && red(at, kListLeft, kHeaderTop, kListW, kListTop + kListH - kHeaderTop) == 0,
              "mods: no text is red");
    Check(ReadText(ini).find("[Mods]\r\nEnabled=0") != std::string::npos, "mods: all off is stored");
    click(kGlobalX, kGlobalY);
    Check(list(hd, shot("mods-all-on")) == 0, "mods: all on again, as they were");
    // the keys go through the mods
    p.Key("left");
    const fs::path left = shot("mods-key-left");
    Check(list(first, left) == 0 && panel(first, left) == 0, "mods: Left is the mod before");
    p.Key("right");
    Check(list(hd, shot("mods-key-right")) == 0, "mods: Right is the mod after");
    // the descriptions
    Check(p.Right(kCanvasX + kWinX + kEntryX, kCanvasY + kWinY + kEntryTop + kEntryH / 2, "DialogBox").top == "DialogBox", "mods: a mod's description");
    Check(p.Right(kCanvasX + kWinX + kLeftText, kCanvasY + kWinY + kListTop + kRowH + kRowH / 2, "DialogBox").top == "DialogBox",
          "mods: an option's description");
    p.Top("ModsWindow");
    // an option by its box and by its text, in both columns; its hint stays after the click
    fs::path before = shot("mods-options");
    Check(changed(first, before, kFrameX, kFrameY, kFrameW, kFrameH) == 0, "mods: the frame keeps its colour under a hint");
    for (const int x : {kLeftBox, kLeftText, kRightBox, kRightText}) {
        const std::string name = "mods-column-" + std::to_string(x);
        const std::string was = ReadText(ini);
        row(1, x);
        const fs::path now = picture(name);
        Check(ReadText(ini) != was, "mods: a click at " + std::to_string(x) + " switches the option");
        Check(changed(first, now, kHintX, kHintY, kHintW, kHintH) > 0, "mods: the hint is there after the click at " + std::to_string(x));
        row(1, x);
        Check(ReadText(ini) == was, "mods: and once more switches it back");
    }
    // a press on a box or its text let go on another option switches nothing
    const HWND window = WindowOf(pid);
    const auto mouse = [&](UINT message, int x, int y) {
        PostMessageA(window, message, message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(kCanvasX + kWinX + x, kCanvasY + kWinY + y));
        Sleep(200);
    };
    for (const int x : {kLeftBox, kLeftText}) {
        const std::string was = ReadText(ini);
        const int from = kListTop + kRowH + kRowH / 2, to = from + 2 * kRowH;
        mouse(WM_MOUSEMOVE, x, from);
        mouse(WM_LBUTTONDOWN, x, from);
        mouse(WM_MOUSEMOVE, x, to);
        mouse(WM_LBUTTONUP, x, to);
        Sleep(300);
        Check(ReadText(ini) == was, "mods: a press at " + std::to_string(x) + " let go beside switches nothing");
    }
    // the set of settings: a change makes it the player's own, the reset brings the shipped one, the arrow the player's again
    click(kResetX, kSetY);
    const std::string shipped = ReadText(ini);
    const fs::path reset = shot("mods-reset");
    // the set put aside is not replaced without a word: No leaves the option and the set, Yes makes the change
    row(1, kLeftBox);
    Check(p.Top("DialogBox").top == "DialogBox", "mods: the question before the player's set is replaced");
    p.Shot("mods-replace-question");
    p.Key("escape");
    Check(p.Top("ModsWindow").top == "ModsWindow" && ReadText(ini) == shipped && list(reset, shot("mods-replace-no")) == 0,
          "mods: No leaves the option as it was");
    row(1, kLeftBox);
    p.Top("DialogBox");
    p.Key("enter");
    p.Top("ModsWindow");
    const std::string own = ReadText(ini);
    Check(own != shipped && own.find("Own.") == std::string::npos, "mods: Yes makes the change, the former set is gone");
    row(2, kLeftBox);
    Check(p.Read().top == "ModsWindow", "mods: the next change asks nothing");
    row(2, kLeftBox);
    const fs::path ownShot = shot("mods-own");
    click(kResetX, kSetY);
    Check(list(reset, shot("mods-reset-again")) == 0, "mods: the reset brings the mod's set back");
    click(kSetRightX, kSetY);
    Check(list(ownShot, shot("mods-own-again")) == 0, "mods: the arrow brings the player's set back");
    Check(own != shipped, "mods: the change is stored");
    click(kResetX, kSetY);
    // the track of a list's scroll bar: by a page, as the keys
    p.Key("home");
    const fs::path listTop = shot("mods-list-top");
    p.Key("pagedown");
    const fs::path pageDown = shot("mods-page-down");
    p.Key("home");
    click(kBarX, kTrackLow);
    const fs::path track = shot("mods-track");
    Check(list(listTop, pageDown) > 2 && list(pageDown, track) == 0, "mods: a click on the track moves the options by a page");
    p.Key("home");
    // the box of the advanced options stays in sight when they come
    p.Key("end");
    const std::string plain = ReadText(ini);
    row(kEndLines - 1, kLeftText);
    Check(ReadText(ini) != plain, "mods: HD Mod's advanced options are shown");
    row(kEndLines - 1, kLeftText);
    Check(ReadText(ini) == plain, "mods: their box is still under the pointer");
    p.Key("home");
    // a heading folds its section
    before = shot("mods-unfolded");
    row(0, kLeftText);
    Check(list(before, shot("mods-folded")) > 2, "mods: a heading folds its section");
    row(0, kLeftText);
    Check(list(before, shot("mods-unfolded-again")) == 0, "mods: and unfolds it");
    // the mod's own switch
    click(kSwitchX, kSwitchY);
    Check(list(before, shot("mods-switch-off")) > 2, "mods: switched off, its options are gone");
    click(kSwitchX, kSwitchY);
    Check(list(before, shot("mods-switch-on")) == 0, "mods: switched on, they are back");
    // the panel's own scroll bar and the wheel over it
    const fs::path top = shot("mods-panel-top");
    click(kPanelBarX, kPanelDownY);
    const fs::path moved = shot("mods-panel-moved");
    Check(panel(top, moved) > 2 && list(top, moved) == 0, "mods: the panel's arrow moves the mods, not the options");
    click(kPanelBarX, kTrackLow);
    const fs::path panelEnd = shot("mods-panel-track");
    for (int k = 0; k < kSmokeMods; ++k) click(kPanelBarX, kPanelDownY);
    Check(panel(moved, panelEnd) > 2 && panel(panelEnd, shot("mods-panel-end")) == 0, "mods: a click on the track moves the mods by a page");
    click(kPanelBarX, kPanelTop + kEntryH);  // a page up again, and the arrow
    click(kPanelBarX, kPanelDownY);
    // the wheel scrolls what the pointer is over
    const auto wheel = [&](int x, int delta) {
        Json at = Json::Object();
        at["x"] = kCanvasX + kWinX + x, at["y"] = kCanvasY + kWinY + kListTop + kListH / 2;
        p.game.Call("input.move", at);
        PostMessageA(WindowOf(pid), WM_MOUSEWHEEL, MAKEWPARAM(0, WORD(delta)), 0);
        Sleep(400);
        p.Read();
    };
    wheel(kEntryX, WHEEL_DELTA);
    const fs::path wheelPanel = shot("mods-wheel-panel");
    Check(panel(top, wheelPanel) == 0 && list(top, wheelPanel) == 0, "mods: the wheel over the mods scrolls them");
    wheel(kLeftText, -WHEEL_DELTA);
    const fs::path wheelList = shot("mods-wheel-list");
    Check(panel(top, wheelList) == 0 && list(top, wheelList) > 2, "mods: the wheel over the options scrolls these");
    for (int k = 0; k < kSmokeMods; ++k) click(kPanelBarX, kPanelDownY);
    entry(kEntriesShown - 1);  // the last mod
    p.Key("end");
    const fs::path end = shot("mods-end");
    row(kLastRow, kLeftBox);  // the advanced options shown: the box stays under the pointer
    const fs::path advanced = shot("mods-advanced");
    Check(list(end, advanced) > 0, "mods: the advanced options show");
    row(kLastRow, kLeftBox);
    Check(list(end, shot("mods-shorter")) == 0, "mods: the list ends at its end when it becomes shorter");
    row(kPageRow, kLeftText);
    const fs::path page = shot("mods-page");
    Check(list(end, page) > 2, "mods: the page opens");
    // a click on a slider's track brings the knob there
    const auto stored = [&](const std::string& key) {
        std::string all = ReadText(ini);
        all.erase(0, all.find("[Mod.zz_smoke_9]"));  // the last one in the list
        const size_t at = all.find("\n" + key + "=");
        return at == std::string::npos ? std::string() : all.substr(at + key.size() + 2, all.find('\r', at + 1) - at - key.size() - 2);
    };
    row(1, kLevelLeft + kLevelW / 2);
    const std::string level = stored("level");
    Check(!level.empty() && std::abs(std::atoi(level.c_str()) - kLevelMiddle) <= 1, "mods: a click in a slider's middle sets the middle, not " + level);
    row(2, kTintX);
    p.Top("ColorPopup");
    p.Canvas(kRedX, kRedY);
    p.Shot("mods-colour");
    p.Key("enter");
    p.Top("ModsWindow");
    const std::string tint = stored("tint");
    Check(tint.size() == 7 && std::abs(int(std::strtol(tint.substr(1, 2).c_str(), nullptr, 16)) - kMiddle) < kNear,
          "mods: a click in a colour slider's middle sets the middle, not " + tint);
    shot("mods-page-sliders");
    p.Key("escape");
    Check(list(end, shot("mods-back")) == 0, "mods: the list is where it was left");
    p.Key("escape");
    Check(p.Top("OptionsMenu").top == "OptionsMenu", "mods: the window closes");
    // the pointer went away while the window was open: the entry it had pressed is lit no longer
    Sleep(500);
    constexpr int kEntryHalfW = 60, kEntryHalfH = 25;
    const int lit = ChangedPercent(unlit, picture("mods-entry-after"), kCanvasX + kModsX - kEntryHalfW, kCanvasY + kModsY - kEntryHalfH,
                                   2 * kEntryHalfW, 2 * kEntryHalfH);
    Check(lit == 0, "mods: the entry of the Options menu is not lit without the pointer (" + std::to_string(lit) + "% changed)");
}

// Every option of SoD_SP and HD Mod in the Mods window, as a player goes down the lists: a row has a hint and answers the
// right button; its box and both ends of its text switch one option of the file, no other row's, and switch it back.
void ModsRows(Player& p, const fs::path& work) {
    constexpr int kOptionsX = 637, kOptionsY = 307, kModsX = 626, kModsY = 218;
    constexpr int kFirstRow = 2000, kRowParts = 16, kLabel = 0, kBox = 1, kListBottom = 508, kEdge = 3, kPagesAtMost = 20;
    const fs::path ini = work / "H3SOD_Data" / "h3_mod.ini";
    struct Row {
        std::string text, help;
        int label[4] = {}, box[4] = {};
        bool hasLabel = false, hasBox = false;
    };
    const auto rows = [&] {
        std::map<int, Row> out;
        const Json window = p.game.Call("look.window");
        const Json* widgets = window.Find("widgets");
        for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
            const Json *id = w.Find("id"), *rect = w.Find("rect"), *text = w.Find("text"), *help = w.Find("help");
            if (!id || !rect || id->AsInt() < kFirstRow) continue;
            const int part = int(id->AsInt() - kFirstRow) % kRowParts;
            if (part != kLabel && part != kBox) continue;
            Row& r = out[int(id->AsInt() - kFirstRow) / kRowParts];
            for (int i = 0; i < 4; ++i) (part == kLabel ? r.label : r.box)[i] = int(rect->Elements()[size_t(i)].AsInt());
            (part == kLabel ? r.hasLabel : r.hasBox) = true;
            if (part == kLabel && text) r.text = text->AsString();
            if (help) r.help = help->AsString();
        }
        return out;
    };
    // The lines of the file that are not the same in both, by their keys.
    const auto differing = [](const std::string& a, const std::string& b) {
        std::map<std::string, std::string> values[2];
        for (int k = 0; k < 2; ++k) {
            std::istringstream lines(k ? b : a);
            std::string section;
            for (std::string line; std::getline(lines, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty() && line[0] == '[') section = line;
                if (const size_t eq = line.find('='); eq != std::string::npos) values[k][section + line.substr(0, eq)] = line.substr(eq + 1);
            }
        }
        std::vector<std::string> out;
        for (int k = 0; k < 2; ++k)
            for (const auto& [key, value] : values[k])
                if (const auto it = values[1 - k].find(key); it == values[1 - k].end() ? true : k == 0 && it->second != value)
                    if (key.find("]Custom") == std::string::npos && key.find("]Own.") == std::string::npos) out.push_back(key);
        return out;
    };
    p.Canvas(kOptionsX, kOptionsY);
    p.Top("OptionsMenu");
    p.Canvas(kModsX, kModsY);
    Check(p.Top("ModsWindow").top == "ModsWindow", "rows: the window opens");
    std::map<std::string, std::string> rowOf;  // the option's key -> its text
    int switched = 0;
    for (const char* mod : {"SoD_SP", "HD Mod", "Extended Logic"}) {
        Check(p.ClickText(mod), std::string("rows: ") + mod + " is in the list");
        // the heading over the box of the advanced options names it
        p.Key("end");
        std::string heading;
        int advancedRow = -1;
        const auto isAdvanced = [](const Row& r) {
            return r.hasBox && (r.text == "Показывать дополнительные настройки" || r.text == "Show advanced options");
        };
        for (const auto& [i, r] : rows())
            if (isAdvanced(r)) advancedRow = i;
            else if (!r.hasBox && advancedRow < 0) heading = r.text;
        const auto& all = h3::mod::BuiltinRows();
        const std::string group = mod == std::string("SoD_SP") ? "sodsp" : mod == std::string("HD Mod") ? "hd" : "ours";
        const bool advanced = std::any_of(all.begin(), all.end(), [&](const auto& r) { return group == r.group && r.advanced; });
        Check((advancedRow >= 0) == advanced, std::string("rows: ") + mod + (advanced ? " has" : " needs no") + " box of the advanced options");
        Check(!advanced || heading.find("Дополнительно") != std::string::npos || heading.find("Advanced") != std::string::npos,
              std::string("rows: ") + mod + ": the box of the advanced options stands under \"" + heading + "\"");
        p.Shot(std::string("rows-end-") + mod);
        if (const auto all = rows(); all.count(advancedRow)) {
            const Row r = all.at(advancedRow);
            p.Canvas(r.box[0] + r.box[2] / 2, r.box[1] + r.box[3] / 2);
        }
        p.Key("home");
        const std::string plain = ReadText(ini);  // (the first change writes every value)
        std::set<int> done;
        for (int page = 0; page < kPagesAtMost; ++page) {
            const std::map<int, Row> shown = rows();
            bool any = false;
            for (const auto& [i, r] : shown) {
                if (!done.insert(i).second) continue;
                any = true;
                const std::string name = std::string("rows: ") + mod + ", \"" + r.text + "\"";
                const bool fixedHeading = r.hasLabel && !r.hasBox && r.text.rfind("-  ", 0) != 0 && r.text.rfind("+  ", 0) != 0;
                Check(!r.text.empty() && (fixedHeading || !r.help.empty()), name + ": a text and a hint");
                if (!r.hasLabel || isAdvanced(r)) continue;
                if (!r.hasBox) continue;  // a heading
                const int middle = r.label[1] + r.label[3] / 2;
                Check(middle < kListBottom, name + ": stands in the list");
                Check(p.Right(kCanvasX + r.label[0] + kEdge, kCanvasY + middle, "DialogBox").top == "DialogBox", name + ": the right button describes it");
                p.Top("ModsWindow");
                const int at[][2] = {{r.box[0] + kEdge, r.box[1] + kEdge}, {r.box[0] + r.box[2] - kEdge, r.box[1] + r.box[3] - kEdge},
                                     {r.label[0] + kEdge, middle}, {r.label[0] + r.label[2] - kEdge, middle}};
                std::string option;
                for (const auto& a : at) {
                    const std::string was = ReadText(ini);
                    p.Canvas(a[0], a[1]);
                    if (const std::string top = p.Read().top; top != "ModsWindow") {
                        Check(top == "ColorPopup", name + ": opens " + top);
                        p.Key("escape");
                        p.Top("ModsWindow");
                        continue;
                    }
                    const std::string now = ReadText(ini);
                    if (now == was && r.box[2] > 40) continue;  // a colour's text
                    const std::vector<std::string> keys = differing(was, now);
                    Check(keys.size() == 1, name + ": one option changes, not " + std::to_string(keys.size()) + ", at " + std::to_string(a[0]) + "," + std::to_string(a[1]));
                    if (keys.size() != 1) continue;
                    Check(option.empty() || option == keys[0], name + ": the same option everywhere, " + keys[0]);
                    option = keys[0];
                }
                if (option.empty()) continue;
                ++switched;
                const std::string other = rowOf.count(option) ? rowOf[option] : "";
                Check(other.empty(), name + ": no other row has " + option + " (\"" + other + "\")");
                rowOf[option] = r.text;
            }
            if (!any && page) break;
            p.Key("pagedown");
        }
        Check(differing(plain, ReadText(ini)).size() <= 1, std::string("rows: ") + mod + ": the values are as they were");
        for (const std::string& key : differing(plain, ReadText(ini))) std::printf("  left changed: %s\n", key.c_str());
    }
    std::printf("  rows: %d options switched\n", switched);
    for (const auto& [key, text] : rowOf) std::printf("  %s: %s\n", key.c_str(), text.c_str());
    p.Key("escape");
    Check(p.Top("OptionsMenu").top == "OptionsMenu", "rows: the window closes");
}

// The options with a picture of their own, switched in the Mods window during a game: the place where each shows is another
// picture after it, and the same one as before when it is switched back.
// `how`: "effects" with both mods, "effectshd" and "effectssod" with one.
bool IsEffects(const std::string& how) { return how.rfind("effects", 0) == 0; }
void Effects(Player& p, const fs::path& work, const std::string& how) {
    constexpr int kPagesAtMost = 20, kPanelW = 200, kBarsH = 48;
    constexpr int kTownPanelTop = 374;
    const auto toggle = [&](const std::string& mod, const std::string& option) {
        p.Key("o");
        p.Top("SystemOptionsWindow");
        p.ClickButton(test::SystemOptionsId::kMods);
        p.Top("ModsWindow");
        p.ClickText(mod);
        p.Key("home");
        bool found = false;
        for (int page = 0; page < kPagesAtMost && !found; ++page) {
            const Json window = p.game.Call("look.window");
            const Json* widgets = window.Find("widgets");
            for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
                const Json *text = w.Find("text"), *rect = w.Find("rect");
                if (!text || !rect || text->AsString() != option) continue;
                const auto& r = rect->Elements();
                p.Canvas(int(r[0].AsInt() + r[2].AsInt() / 2), int(r[1].AsInt() + r[3].AsInt() / 2));
                found = true;
                break;
            }
            if (!found) p.Key("pagedown");
        }
        Check(found, "effects: \"" + option + "\" is in the Mods window");
        if (p.Read().top == "DialogBox") p.Key("enter");
        for (int i = 0; i < 3 && p.Until([](const Screen&) { return true; }).top != "AdvWindow"; ++i) p.Key("escape");
        p.Top("AdvWindow");
    };
    struct Rect {
        int x, y, w, h;
    };
    struct Case {
        const char *mod, *option;
        std::function<void()> open;
        Rect where;
    };
    const auto move = [&](int x, int y) {
        Json at = Json::Object();
        at["x"] = x, at["y"] = y;
        p.game.Call("input.move", at);
        Sleep(700);
    };
    // Away from every window's text; at the screen's edges the map would scroll.
    const int kAsideX = kWidth - 100, kAsideY = kHeight - 60;
    const auto key = [&](const char* k, const char* window) {
        return [&, k, window] {
            // The first Enter on the map only makes the hero ready to move when a window has been open (the original's).
            std::string top;
            for (int i = 0; i < 3 && top != window; ++i) p.Key(k), top = p.Top(window).top;
            Check(top == window, std::string("effects: ") + window + " opens (" + top + ")");
            move(kAsideX, kAsideY);
        };
    };
    const auto town = [&] {
        for (int i = 0; i < kMostClicks && p.Read().top != "TownScreenWindow"; ++i) p.Click(kTownRowX, kTownRowY);
        p.Top("TownScreenWindow");
        move(kCanvasX + 400, kCanvasY + 590);
    };
    // HD's menu opens at the pointer: over the ground beside this map, where nothing moves.
    constexpr int kMenuX = 60, kMenuY = 60;
    const auto hdMenu = [&] {
        move(kMenuX, kMenuY);
        p.Key("f5");
        p.Until([](const Screen&) { return true; }, 10);
        move(kAsideX, kAsideY);
    };
    const Rect menu{40, 40, 60, 140}, options{kCanvasX + 159, kCanvasY + 56, 481, 543};
    const Rect bars{0, kHeight - kBarsH, kWidth - kPanelW, kBarsH},
        canvas{kCanvasX, kCanvasY, 800, 500},  // above the pointer: the map's arrow and the windows' differ a little
        townPanel{kCanvasX, kCanvasY + kTownPanelTop, 800, 600 - kTownPanelTop},
        tavernWindow{kCanvasX + 200, kCanvasY + 50, 400, 500};  // the town behind it moves
    const char *const kSod = "SoD_SP", *const kHd = "HD Mod";
    const auto tavern = [&] {
        constexpr int kTavernX = 153, kTavernY = 261;
        town();
        p.Canvas(kTavernX, kTavernY);
        const std::string top = p.Top("TavernWindow").top;
        Check(top == "TavernWindow", "effects: TavernWindow opens (" + top + ")");
        move(kCanvasX + 400, kCanvasY + 590);
    };
    // The two heroes of Meeting() stand side by side: the current one meets the other.
    int first = -1;
    const auto meeting = [&] {
        const Json state = p.game.Call("look.state");
        const Json* heroes = state.Find("heroes");
        int dx = 0, dy = 0;
        for (const Json& h : heroes ? heroes->Elements() : std::vector<Json>()) {
            const int sign = h.Find("id")->AsInt() == first ? -1 : 1;
            const Json* at = h.Find("at");
            dx += sign * int(at->Elements()[0].AsInt()), dy += sign * int(at->Elements()[1].AsInt());
        }
        p.Walk(dx, dy);
        const std::string top = p.Top("SwapWindow").top;
        Check(top == "SwapWindow", "effects: SwapWindow opens (" + top + ")");
        move(kAsideX, kAsideY);
    };
    const Case cases[] = {
        {kSod, "Координаты карты", [&] { move(kHeroX + 64, kHeroY + 32); }, bars},
        {kSod, "Формат ресурсов", [&] { move(kHeroX + 64, kHeroY + 32); }, bars},
        {kHd, "Единицы перемещения и артефакты", [&] { move(kAsideX, kAsideY), move(kHeroRowX, kHeroRowY); }, bars},
        {kHd, "Действия на панели карты приключений", hdMenu, menu},
        {kHd, "Кнопка сетки карты", hdMenu, menu},
        {kHd, "Расширенный экран героя", key("enter", "HeroScreenWindow"), canvas},
        {kHd, "Расширенная книга заклинаний", key("c", "SpellbookWindow"), canvas},
        {kHd, "Сообщения объектов в строке состояния", key("o", "SystemOptionsWindow"), options},
        {kHd, "Сначала быстрый бой", key("o", "SystemOptionsWindow"), options},
        {kHd, "Доступные существа на панели города", town, townPanel},
        {kHd, "Быстрое управление армией в городе", town, townPanel},
        {kHd, "Приглашение героя в таверне", tavern, tavernWindow},
        {kHd, "Расширенная встреча героев", meeting, canvas},
    };
    int n = 0;
    for (const Case& c : cases) {
        if ((how == "effectshd" && c.mod != kHd) || (how == "effectssod" && c.mod != kSod)) continue;
        const std::string name = how + ": \"" + c.option + "\"";
        if (c.mod == kHd && std::string(c.option) == "Расширенная встреча героев") {
            Meeting(p);
            first = p.CurrentHero();
        }
        fs::path shots[3];
        const auto differ = [&](int a, int b) { return DifferentPixels(shots[a], shots[b], c.where.x, c.where.y, c.where.w, c.where.h); };
        for (int k = 0; k < 3; ++k) {
            if (k) toggle(c.mod, c.option);
            c.open();
            shots[k] = work / ("effect-" + std::to_string(n) + "-" + std::to_string(k) + ".png");
            Json file = Json::Object();
            file["path"] = shots[k].string();
            p.game.Call("ui.screenshot", file);
            // On a busy machine the pointer's last move can still be on its way: a late picture is taken again.
            constexpr int kRetakes = 5, kRetakeMs = 1000;
            for (int again = 0; k == 2 && again < kRetakes && differ(0, 2) != 0; ++again) {
                Sleep(kRetakeMs);
                p.game.Call("ui.screenshot", file);
                std::printf("  the picture taken again (%d): %d pixels\n", again + 1, differ(0, 2));
            }
            p.Shot("effect-" + std::to_string(n) + "-" + std::to_string(k));
            for (int i = 0; i < 4; ++i) {
                const std::string top = p.Until([](const Screen&) { return true; }).top;
                if (top == "AdvWindow") break;
                p.Key(top == "SwapWindow" ? "enter" : "escape");  // Esc closes the meeting with HD's part on only
            }
        }
        const int other = differ(0, 1), back = differ(0, 2);
        Check(other > 0, name + " changes the picture (" + std::to_string(other) + " pixels)");
        Check(back == 0, name + " switched back: the first picture again (" + std::to_string(back) + " pixels)");
        ++n;
    }
}

// ---- every option's value in the windows that show it ----

using Values = std::map<std::string, bool>;  // "<mod>.<key>" -> on

const h3::mod::BuiltinRow* RowOfLabel(const std::string& mod, const std::string& label) {
    for (const h3::mod::BuiltinRow& r : h3::mod::BuiltinRows())
        if (mod == r.group && !r.color && (label == r.labelRu || label == r.labelEn)) return &r;
    return nullptr;
}
Values Shipped() {
    Values v;
    for (const h3::mod::BuiltinRow& r : h3::mod::BuiltinRows())
        if (!r.color && !r.inDevelopment) v[std::string(r.group) + "." + r.key] = r.shipped;
    return v;
}
// As h3_mod.ini has them.
Values Written(const fs::path& ini) {
    Values v;
    std::istringstream lines(ReadText(ini));
    std::string group;
    const Values known = Shipped();
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("[Mod.", 0) == 0) group = line.substr(5, line.find_first_of(".]", 5) - 5);
        const size_t eq = line.find('=');
        if (eq != std::string::npos && known.count(group + "." + line.substr(0, eq))) v[group + "." + line.substr(0, eq)] = line.substr(eq + 1) == "1";
    }
    return v;
}
void Same(const Values& shown, const Values& wanted, const std::string& what) {
    int other = 0;
    for (const auto& [key, on] : shown) {
        const auto it = wanted.find(key);
        if (it != wanted.end() && it->second == on) continue;
        ++other;
        std::printf("  %s: shown %d\n", key.c_str(), int(on));
    }
    Check(!shown.empty() && !other, "values: " + what + " (" + std::to_string(shown.size()) + " options, " + std::to_string(other) + " others)");
}

struct OptionBox {
    std::string key;
    bool on = false, disabled = false;
    int x = 0, y = 0;
};
constexpr const char* kThreeMods[][2] = {{"sodsp", "SoD_SP"}, {"hd", "HD Mod"}, {"ours", "Extended Logic"}};

// The boxes on the page of the Mods window.
std::vector<OptionBox> ModBoxes(Player& p, const std::string& mod) {
    constexpr int kFirstRow = 2000, kRowParts = 16, kLabel = 0, kBox = 1;
    std::map<int, OptionBox> rows;
    const Json window = p.game.Call("look.window");
    const Json* widgets = window.Find("widgets");
    for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
        const Json *id = w.Find("id"), *text = w.Find("text"), *on = w.Find("on");
        if (!id || id->AsInt() < kFirstRow) continue;
        const int part = int(id->AsInt() - kFirstRow) % kRowParts;
        OptionBox& r = rows[int(id->AsInt() - kFirstRow) / kRowParts];
        if (part == kLabel && text)
            if (const auto* row = RowOfLabel(mod, text->AsString())) r.key = mod + "." + row->key;
        if (part != kBox || !on) continue;
        r.on = on->AsBool(), r.disabled = w.Find("disabled") != nullptr;
        const auto at = test::WidgetMiddle(window, int(id->AsInt()));
        r.x = at->first, r.y = at->second;
    }
    std::vector<OptionBox> out;
    for (const auto& [i, r] : rows)
        if (!r.key.empty() && r.x) out.push_back(r);
    return out;
}
// Every page of a mod; `flip`: which options to turn on the way.
Values ModValues(Player& p, const char* const (&mod)[2], const std::function<bool(const std::string&)>& flip = {}) {
    constexpr int kPagesAtMost = 20;
    Values v;
    Check(p.ClickText(mod[1]), std::string("values: ") + mod[1] + " is in the list");
    p.Key("home");
    for (int page = 0; page < kPagesAtMost; ++page) {
        const size_t before = v.size();
        for (const OptionBox& b : ModBoxes(p, mod[0])) {
            if (!v.emplace(b.key, b.on).second || !flip || !flip(b.key)) continue;
            p.Canvas(b.x, b.y);
            if (p.Read().top == "DialogBox") p.Key("enter"), p.Top("ModsWindow");  // the own set put aside is replaced
            for (const OptionBox& now : ModBoxes(p, mod[0]))
                if (now.key == b.key && now.on == b.on) Check(false, "values: " + b.key + " turns");
            v[b.key] = !b.on;
        }
        if (page && v.size() == before) break;
        p.Key("pagedown");
    }
    return v;
}
Values AllModValues(Player& p) {
    Values v;
    for (const auto& mod : kThreeMods) v.merge(ModValues(p, mod));
    return v;
}
// SoD_SP's own window, in front already: all its rows by its scroll bar.
Values F12Values(Player& p, bool flip = false) {
    constexpr int kFirstOption = 300, kScroll = 0x4d2, kSteps = 11;
    std::map<int, std::string> keys;
    for (const h3::mod::BuiltinRow& r : h3::mod::BuiltinRows())
        if (const int i = h3::mod::BuiltinSodSpIndex(r); i >= 0) keys[i] = std::string("sodsp.") + r.key;
    Values v;
    for (int step = 0; step < kSteps; ++step) {
        const Json window = p.game.Call("look.window");
        const Json* widgets = window.Find("widgets");
        int down[2] = {};  // the scroll bar's lower arrow
        for (const Json& w : widgets ? widgets->Elements() : std::vector<Json>()) {
            const Json *id = w.Find("id"), *on = w.Find("on");
            if (const Json* rect = w.Find("rect"); id && id->AsInt() == kScroll) {
                const auto& r = rect->Elements();
                down[0] = int(r[0].AsInt() + r[2].AsInt() / 2), down[1] = int(r[1].AsInt() + r[3].AsInt()) - 6;
            }
            if (!id || !on || !keys.count(int(id->AsInt()) - kFirstOption)) continue;
            const std::string& key = keys[int(id->AsInt()) - kFirstOption];
            if (!v.emplace(key, on->AsBool()).second || !flip) continue;
            const auto at = test::WidgetMiddle(window, int(id->AsInt()));
            p.Click(at->first, at->second);  // (this window's place is on the whole screen)
            v[key] = !on->AsBool();
        }
        if (!down[0]) break;
        p.Click(down[0], down[1]);
    }
    return v;
}
bool OpenModsOnMap(Player& p) {
    p.Key("o");
    p.Top("SystemOptionsWindow");
    p.ClickButton(test::SystemOptionsId::kMods);
    return p.Top("ModsWindow").top == "ModsWindow";
}
void ToMap(Player& p) {
    for (int i = 0; i < 4 && p.Until([](const Screen&) { return true; }).top != "AdvWindow"; ++i) p.Key("escape");
    p.Top("AdvWindow");
}
Values OnlySodSp(const Values& all) {
    Values v;
    for (const auto& [k, on] : all)
        if (k.rfind("sodsp.", 0) == 0 && k != "sodsp.development" && k != "sodsp.combatAnimation") v[k] = on;
    return v;
}

// quickCombat stays off, the battle is to be seen.
constexpr const char* kKept = "hd.quickCombat";
// What the first game turns: not the rows that are fixed in a running game.
bool Turned(const std::string& id) {
    for (const h3::mod::BuiltinRow& r : h3::mod::BuiltinRows())
        if (id == std::string(r.group) + "." + r.key) return r.midGame && id != kKept;
    return false;
}
constexpr int kSetLeft = 115, kSetRight = 117, kReset = 105;

// The first game: the shipped values; every one turned, SoD_SP's in F12's window, the others in the Mods window; the sets
// to and fro; a battle; saved.
void ValuesInAGame(Player& p, const fs::path& ini) {
    Values shipped = Shipped();
    shipped[kKept] = false;
    Check(OpenModsOnMap(p), "values: the Mods window opens");
    const Values first = AllModValues(p);
    Same(first, shipped, "the Mods window shows the shipped values");
    Check(first.size() == shipped.size(), "values: all " + std::to_string(shipped.size()) + " options have a box, " + std::to_string(first.size()));
    ToMap(p);
    p.Key("f12");
    p.Top("SodSpOptionsWindow");
    Same(F12Values(p), shipped, "F12 shows the shipped values");
    p.Key("enter");
    ToMap(p);
    p.Key("f12");
    p.Top("SodSpOptionsWindow");
    const Values turned = F12Values(p, true);
    Check(turned.size() == 40, "values: F12 has all its options, " + std::to_string(turned.size()));
    p.Key("s");
    p.Top("DialogBox");
    p.Key("enter");
    Sleep(500);
    p.Top("DialogBox");
    p.Key("enter");
    p.Top("SodSpOptionsWindow");
    p.Key("enter");
    ToMap(p);
    Values want = shipped;
    for (const auto& [k, on] : turned) want[k] = on, Check(on != shipped[k], "values: F12 turns " + k);
    Check(OpenModsOnMap(p), "values: the Mods window again");
    Same(AllModValues(p), want, "the Mods window shows what F12 turned, HD Mod's and ours unchanged");
    Same(Written(ini), want, "h3_mod.ini has the same");
    for (const auto& mod : kThreeMods) {
        const bool all = std::string(mod[0]) != "sodsp";
        const Values now = ModValues(p, mod, [&](const std::string& k) { return Turned(k) && (all || !turned.count(k)); });
        for (const auto& [k, on] : now) want[k] = on, Check(!Turned(k) || on != shipped[k], "values: turned " + k);
    }
    Same(AllModValues(p), want, "every option turned, shown so");
    Same(Written(ini), want, "every option turned, written so");
    for (const auto& mod : kThreeMods) {
        Values set = want;
        const Values whole = Shipped();
        for (auto& [k, on] : set)
            if (k.rfind(std::string(mod[0]) + ".", 0) == 0) on = whole.at(k);
        p.ClickText(mod[1]);
        p.ClickButton(kSetRight);
        Same(AllModValues(p), set, std::string("the shipped set of ") + mod[1] + ", the other mods' own");
        Same(Written(ini), set, std::string("the shipped set of ") + mod[1] + " written");
        p.ClickText(mod[1]);
        p.ClickButton(kSetLeft);
        Same(AllModValues(p), want, std::string("the own set of ") + mod[1] + " again");
        Same(Written(ini), want, std::string("the own set of ") + mod[1] + " written");
    }
    ToMap(p);
    p.Key("f12");
    p.Top("SodSpOptionsWindow");
    Same(F12Values(p), want, "F12 shows what the Mods window has");
    p.Key("enter");
    ToMap(p);
    SaveGame(p, "values");
    if (p.WalkToBattle().screen != "battle") return Check(false, "values: a battle begins");
    Sleep(1500);
    p.Key("f12");
    p.Top("SodSpOptionsWindow");
    p.Shot("values-battle");
    Same(F12Values(p), want, "F12 in a battle");
}
// The second one, a new start: the values as left; the reset; the first game loaded has its own again.
void ValuesAfterRestart(Player& p, const fs::path& ini) {
    constexpr int kOptionsX = 637, kOptionsY = 307, kModsX = 626, kModsY = 218;
    Values want = Shipped();
    for (auto& [k, on] : want) on = k == kKept ? false : Turned(k) ? !on : on;
    p.Canvas(kOptionsX, kOptionsY);
    p.Top("OptionsMenu");
    p.Canvas(kModsX, kModsY);
    p.Top("ModsWindow");
    Same(AllModValues(p), want, "after a restart, in the main menu");
    for (const auto& mod : kThreeMods) p.ClickText(mod[1]), p.ClickButton(kReset);
    Same(AllModValues(p), Shipped(), "the reset gives the shipped values");
    Same(Written(ini), Shipped(), "the reset written");
    // A load changes nothing of the player's; only the rows fixed for a game come from the save (docs/save-extension.md).
    Values menu = Shipped();
    const auto fixed = [&](const std::string& k) { return k != kKept && !Turned(k); };
    int turned = 0;
    for (const auto& mod : kThreeMods)
        for (const auto& [k, on] : ModValues(p, mod, fixed)) turned += on != menu.at(k), menu[k] = on;
    Check(turned > 0, "values: rows fixed for a game turned in the main menu, " + std::to_string(turned));
    menu[kKept] = false;
    ModValues(p, kThreeMods[1], [](const std::string& k) { return k == kKept; });
    Values inGame = Shipped();
    inGame[kKept] = false;
    for (int i = 0; i < 3 && p.Until([](const Screen&) { return true; }).top != "MainMenu"; ++i) p.Key("escape");
    if (!LoadFirst(p)) return Check(false, "values: the saved game loads");
    p.Key("f12");
    p.Top("SodSpOptionsWindow");
    Same(F12Values(p), inGame, "F12 in the loaded game: the player's values");
    p.Key("enter");
    ToMap(p);
    Check(OpenModsOnMap(p), "values: the Mods window in the loaded game");
    Same(AllModValues(p), inGame, "the loaded game: the player's values, the save's own for the fixed rows");
    Same(Written(ini), menu, "h3_mod.ini is not changed by the load");
}

// One game in a folder of its own; `prepare`: the one before an exchange part's.
void Play(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& map, const fs::path& work,
          const std::string& how, bool prepare = false) {
    std::error_code ec;
    for (const char* d : {"H3SOD_Data", "Mods", "maps"}) fs::create_directories(work / d, ec);
    const bool folders = how == "folders";
    if (folders) fs::create_directories(work / "maps" / kFolder, ec), fs::create_directories(work / "games" / kFolder, ec);
    fs::copy_file(map, (folders ? work / "maps" / kFolder : work / "maps") / kMap, ec);
    if (how != "values" || prepare) std::ofstream(work / "H3SOD_Data" / "h3_mod.ini") << (how == "exchangeoff" ? "[Mod.ours]\nEnabled=0\nPreset=ours\nValues=all\n" : "")
        << (how == "exchangeplain" || how == "effectssod" ? "[Mod.hd]\nEnabled=0\n" : "[Mod.hd]\nEnabled=1\n") << (how == "values" ? "ShowAdvanced=1\n" : "") << "Preset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\n"
        // The battles are to be seen: HD's shipped setting begins each as a quick combat (the part "quick").
        << (how == "quick" ? "" : how == "tavern" ? "Custom=1\nquickCombat=0\ninviteHero=1\n" : how == "walk" ? "Custom=1\nquickCombat=0\nsmoothWalk=1\n" : "Custom=1\nquickCombat=0\n") << (how == "army" || how == "map" || how == "tavern" || how == "battle" || how == "options" || how == "wheel" || how == "objects" || how == "suits" || how == "rows" || how == "effects" || how == "effectssod" || how == "values"
                ? "[Mod.sodsp]\nEnabled=1\nShowAdvanced=" + std::string(how == "values" ? "1" : "0") + "\nPreset=sodsp\nValues=all\n[Mod.sodsp.Rules]\nPreset=sodsp\nValues=all\n" : "")
        << (how == "battle" ? "Custom=1\nquickSpellPanel=0\n" : "");
    if (how == "mods") WriteSmokeMods(work / "Mods");
    const std::string log = (work / "game.log").string();
    const std::string pipe = test::TempName("h3_hd_windows_smoke") + "_" + how + (prepare ? "0" : "");
    std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " + Quote(work.string()) +
                       " --mods " + Quote((work / "Mods").string()) + " --maps " + Quote((work / "maps").string()) + " --map " +
                       Quote(kMap) + " --hidden " + (how == "focus" ? "--sound --mute" : "--nosound") + " --seed 1234 --log " + Quote(log) +
                       " --resolution " + std::to_string(kWidth) + "x" + std::to_string(kHeight) + " --color-depth " + kDepth + " --time-limit " + (how == "rows" || IsEffects(how) || how == "values" ? "1500000" : "540000") + " --control " + pipe +
                       (IsExchange(how) ? " --record " + Quote((work / (prepare ? "rec0" : "rec")).string()) : "");
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    SetEnvironmentVariableA("H3_RECORD_STATE_EVERY", IsExchange(how) ? "2" : nullptr);  // states in the middle of a turn too
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    if (!CreateProcessA(nullptr, args.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &gp)) {
        Check(false, how + ": cannot start " + gameExe);
        return;
    }
    const int before = failures;
    Player p(pipe);
    const bool started = p.game.Connect() && (folders ? BeginInFolder(p) : how == "random" ? BeginRandomMap(p) : IsExchange(how) && !prepare ? LoadFirst(p) : (how == "values" && !prepare) || how == "mods" || how == "rows" || how == "lobby" ? p.Top("MainMenu").top == "MainMenu" : p.Start());
    Check(started, how + (how == "mods" || how == "rows" || how == "lobby" ? ": the main menu" : ": the human's turn"));
    if (started) {
        if (how == "meeting") Meeting(p);
        else if (how == "army") ArmyKeys(p);
        else if (how == "map") MapKeys(p);
        else if (how == "tavern") Tavern(p, gp.dwProcessId);
        else if (how == "battle") BattleKeys(p, work);
        else if (how == "quick") QuickFirst(p, work);
        else if (folders) Folders(p, work, log);
        else if (how == "options") OptionWindows(p, work / "H3SOD_Data" / "h3_mod.ini");
        else if (how == "wheel") Wheel(p, gp.dwProcessId);
        else if (how == "focus") Focus(p, gp.dwProcessId, log);
        else if (how == "replay") Replay(p, log);
        else if (how == "route") Route(p);
        else if (how == "advmenu") AdvMenu(p, work);
        else if (how == "leave") Leave(p);
        else if (how == "gates") Gates(p);
        else if (how == "values" && prepare) ValuesInAGame(p, work / "H3SOD_Data" / "h3_mod.ini");
        else if (how == "values") ValuesAfterRestart(p, work / "H3SOD_Data" / "h3_mod.ini");
        else if (prepare) PrepareExchange(p, how);
        else if (IsExchange(how)) Exchange(p, how);
        else if (how == "middle") Middle(p, gp.dwProcessId);
        else if (how == "suits") Suits(p);
        else if (how == "walk") Walk(p);
        else if (how == "briefing") Briefing(p, work);
        else if (how == "random") RandomMap(p, work, log);
        else if (how == "lobby") LobbyLabels(p, work);
        else if (how == "objects") Objects(p);
        else if (how == "rows") ModsRows(p, work);
        else if (IsEffects(how)) Effects(p, work, how);
        else if (how == "mods") ModsScreen(p, work, gp.dwProcessId);
        else LeaveBattle(p, how);
    }
    p.game.Call("app.quit");
    if (WaitForSingleObject(gp.hProcess, 30000) != WAIT_OBJECT_0) {
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    if (started && !prepare && IsExchange(how) && how != "exchangeoff") WatchExchange(gameExe, gameDir, exe, work, how);
    const std::string text = ReadText(log);
    Check(text.find("crash:") == std::string::npos, how + ": no crash in the log");
    if (failures != before) std::printf("--- game log ---\n%s\n", text.c_str());
}

int Run(const std::string& gameExe, const std::string& only) {
    const std::string gameDir = test::OriginalDir();
    if (gameDir.empty() || !fs::exists(fs::path(gameDir) / "Data" / "H3bitmap.lod")) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR)\n");
        return 77;
    }
    std::string exe;
    if (const char* e = std::getenv("H3_GOG_EXE")) exe = e;
#ifdef H3_GOG_EXE
    if (exe.empty()) exe = H3_GOG_EXE;
#endif
    if (exe.empty() || !fs::exists(exe)) {
        std::printf("SKIP: no reference exe (H3_GOG_EXE)\n");
        return 77;
    }
    std::error_code ec;
    fs::path map;
    for (fs::recursive_directory_iterator it(fs::path(gameDir) / "Maps", ec), end; it != end; it.increment(ec))
        if (it->path().filename() == kMap) map = it->path();
    if (map.empty()) {
        std::printf("SKIP: no map %s\n", kMap);
        return 77;
    }
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_hd_windows_smoke");
    fs::remove_all(root, ec);
    for (const char* how : {"menu", "load", "restart", "key", "meeting", "army", "map", "battle", "quick", "folders", "options", "tavern", "wheel", "focus", "replay", "advmenu", "route", "middle", "suits", "walk", "leave", "gates", "exchange", "exchangeplain", "exchangeoff", "briefing", "random", "objects", "lobby", "mods", "rows", "effects", "effectshd", "effectssod", "values"})
        if (only.empty() || only == how) {
            if (IsExchange(how) || std::string(how) == "values") Play(gameExe, gameDir, exe, map, root / how, how, true);
            Play(gameExe, gameDir, exe, map, root / how, how);
        }
    if (!failures) fs::remove_all(root, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_hd_windows_smoke <h3_game.exe> [menu|load|restart|key|meeting|army|map|battle|quick|folders|options|tavern|wheel|focus|replay|advmenu|route|middle|suits|walk|leave|gates|exchange|exchangeplain|exchangeoff|briefing|random|objects|lobby|mods|rows|effects]\n");
        return 2;
    }
    const int r = Run(argv[1], argc > 2 ? argv[2] : "");
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
