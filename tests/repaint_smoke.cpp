// Block C1 part 2 in play: a window that closes leaves nothing of itself on a larger screen. h3_game is started hidden
// with --control and HD's options on, at 1024x768, 1707x1067 and 1920x1080, on two copies of a test map: one as it is,
// one with messages added to its first day: a word wider than the 800x600 windows, a word wider than 1024, a long text.
//   - After the messages the whole screen is the one of the game without them.
//   - The windows over the map include HD's menu (F5); its map grid switched on, scrolled and switched off leaves nothing.
//   - HD's Town Portal window, on a third map whose heroes know the spell (it is closed again without a town).
//   - After each window over the map (kingdom overview, View World, puzzle, hero, spell book, system options, town) and
//     each window over the town the whole screen is the one from before it; so it is after scrolling the map.
// The map and the town are animated, so a pixel counts as left over when it stays the same in every picture taken after
// the window and has a colour it had in none of the pictures taken before.
//
//   h3_repaint_smoke <h3_game.exe>
//
// H3_REPAINT_KEEP: a folder that keeps the pictures. H3_REPAINT_SIZE: one size only ("1024x768").
// H3_REPAINT_DEPTH: 16 or 32 bits a pixel. Exit 0 passed, 1 failed, 77 skipped (no game data). The games run at Idle priority with H3_AV_MUTE=1, two at a time, each killed by
// its own process handle when it runs out of time.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "h3/res/gzip.h"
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

// H3_REPAINT_DEPTH (16 or 32) as h3_game's option; "" leaves the shipped one.
std::string ColorDepth() {
    const char* depth = std::getenv("H3_REPAINT_DEPTH");
    return depth && *depth ? std::string(" --color-depth ") + depth : "";
}

// --- the map with messages -----------------------------------------------------------------------------------------

using Bytes = std::vector<uint8_t>;

uint32_t U32At(const Bytes& b, size_t at) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
void PutString(Bytes& b, const std::string& s) {
    const uint32_t n = uint32_t(s.size());
    b.insert(b.end(), reinterpret_cast<const uint8_t*>(&n), reinterpret_cast<const uint8_t*>(&n) + 4);
    b.insert(b.end(), s.begin(), s.end());
}

// Resources, players, human (from SoD on), computer, day, interval, unused.
constexpr uint8_t kSodMap = 0x1c;
constexpr size_t EventTail(const Bytes& b) { return 28 + (b[0] >= kSodMap ? 3 : 2) + 2 + 1 + 17; }
constexpr size_t kMapTail = 124;                    // the zeros after a map's last event

// Where the count of the map's timed events stands: the only place from which that many events end at the map's tail
// (a map without events: right before the tail).
size_t EventsAt(const Bytes& b) {
    if (b.size() < kMapTail + 4) return 0;
    const size_t end = b.size() - kMapTail, kEventTail = EventTail(b);
    for (size_t at = end - 4; at > 0; --at) {
        const uint32_t count = U32At(b, at);
        if (count == 0 || count > 500) continue;
        size_t p = at + 4;
        uint32_t n = 0;
        for (; n < count; ++n) {
            bool ok = true;
            for (int text = 0; text < 2 && ok; ++text) {
                ok = p + 4 <= end && U32At(b, p) <= end - p - 4;
                if (ok) p += 4 + U32At(b, p);
            }
            if (!ok || p + kEventTail > end) break;
            p += kEventTail;
        }
        if (n == count && p == end) return at;
    }
    return U32At(b, end - 4) == 0 ? end - 4 : 0;
}

bool WriteMap(const fs::path& from, const fs::path& to, const std::vector<std::string>& messages) {
    h3::res::GzReader gz;
    if (!gz.Open(from.string())) return false;
    Bytes b = gz.Data();
    const size_t at = EventsAt(b), kEventTail = EventTail(b);
    if (!at) return false;
    Bytes added;
    for (const std::string& m : messages) {
        PutString(added, "message");
        PutString(added, m);
        const size_t tail = added.size();
        added.resize(tail + kEventTail, 0);
        added[tail + 28] = 0xff;  // every player
        if (b[0] >= kSodMap) added[tail + 29] = 1;  // the human
    }
    const uint32_t count = U32At(b, at) + uint32_t(messages.size());
    std::memcpy(b.data() + at, &count, 4);
    b.insert(b.begin() + ptrdiff_t(at) + 4, added.begin(), added.end());
    std::ofstream f(to, std::ios::binary);  // a map need not be packed
    f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    return bool(f);
}

// "Resource War" with every hero an expert of the Town Portal: the map's records of predefined heroes, one after another
// behind its allowed spells and skills, are written anew. False: not that map.
bool WritePortalMap(const fs::path& from, const fs::path& to) {
    constexpr int kHeroes = 156;
    constexpr uint8_t kBeforeHeroes[] = {0x80, 0xff, 0xff, 0x83, 0x02};  // the last of the allowed spells
    constexpr uint8_t kAllowedSkills = 0x20;                             // the byte that ends them; then the rumours: none
    constexpr size_t kSkillsToHeroes = 8, kPlainHero = 8;
    // experience no; three skills: Earth Magic 2, Wisdom 3, Logistics 1; artifacts, biography no; sex default;
    // spells yes: Town Portal alone; primary skills no
    constexpr uint8_t kHero[] = {1, 0, 1, 3, 0, 0, 0, 17, 2, 7, 3, 2, 1, 0, 0, 0xff, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0};
    h3::res::GzReader gz;
    if (!gz.Open(from.string())) return false;
    Bytes b = gz.Data();
    auto at = std::search(b.begin(), b.end(), std::begin(kBeforeHeroes), std::end(kBeforeHeroes));
    if (at != b.end()) at = std::find(at + sizeof kBeforeHeroes, b.end(), kAllowedSkills);
    if (b.end() - at < ptrdiff_t(kSkillsToHeroes + kHeroes * kPlainHero)) return false;
    const auto first = at + kSkillsToHeroes;
    auto last = first;
    for (int i = 0; i < kHeroes; ++i) last += *last ? ptrdiff_t(kPlainHero) : 1;
    Bytes heroes;
    for (int i = 0; i < kHeroes; ++i) heroes.insert(heroes.end(), std::begin(kHero), std::end(kHero));
    Bytes out(b.begin(), first);
    out.insert(out.end(), heroes.begin(), heroes.end());
    out.insert(out.end(), last, b.end());
    // The towns of the map (the cell of their lower right corner) belong to the first player.
    constexpr struct {
        uint8_t x, y, z;
    } kTowns[] = {{50, 5, 0}, {68, 12, 0}, {5, 55, 0}, {21, 64, 0}, {40, 35, 0},
                  {52, 41, 0}, {63, 51, 0}, {30, 25, 0}, {44, 25, 1}};
    constexpr size_t kLevels = 2 * 72 * 72 * 7;  // the terrain's two levels lie before the objects
    // An object: its cell, its template's number, five zeros, the identifier, the owner, "has a name".
    constexpr size_t kTemplateHigh = 5, kIdentifier = 12, kOwner = 16, kObject = 18;
    int owned = 0;
    for (size_t i = size_t(first - b.begin()) + heroes.size() + kLevels; i + kObject <= out.size(); ++i) {
        const uint8_t* o = &out[i];
        if (std::none_of(std::begin(kTowns), std::end(kTowns),
                         [&](const auto& town) { return o[0] == town.x && o[1] == town.y && o[2] == town.z; }))
            continue;
        if (!std::all_of(o + kTemplateHigh, o + kIdentifier, [](uint8_t v) { return v == 0; })) continue;
        if ((o[kOwner] != 0xff && o[kOwner] > 7) || o[kOwner + 1] > 1) continue;
        out[i + kOwner] = 0, ++owned;
    }
    if (owned < int(std::size(kTowns))) return false;
    std::ofstream f(to, std::ios::binary);
    f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    return bool(f);
}

// --- the game --------------------------------------------------------------------------------------------------------

struct Size {
    const char* name;
    int w, h;
    int heroX, heroY;  // the test map's first hero with its flag on the first screen
    int CX() const { return (w - 800) / 2; }
    int CY() const { return (h - 600) / 2; }
};

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
};

// The transparent colour of the game's pictures (0, 255, 255), as either format shows it: seen where nothing covered it.
bool IsColourKey(uint32_t c) { return (c & 0xf8f8f8) == 0x00f8f8; }

Picture ReadBmp(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Picture p;
    constexpr size_t kHeaders = 54;
    if (s.size() < kHeaders) return p;
    int32_t w = 0, h = 0;
    uint32_t bits = 0;
    std::memcpy(&bits, s.data() + 10, 4);
    std::memcpy(&w, s.data() + 18, 4);
    std::memcpy(&h, s.data() + 22, 4);
    const bool bottomUp = h > 0;
    h = std::abs(h);
    const size_t row = (size_t(w) * 3 + 3) & ~size_t(3);
    if (s.size() < bits + row * size_t(h)) return p;
    p.w = w, p.h = h;
    p.px.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) {
        const auto* line = reinterpret_cast<const uint8_t*>(s.data()) + bits + row * size_t(bottomUp ? h - 1 - y : y);
        for (int x = 0; x < w; ++x) {
            const uint8_t* c = line + size_t(x) * 3;
            p.px[size_t(y) * size_t(w) + size_t(x)] = uint32_t(c[0] | c[1] << 8 | c[2] << 16);
        }
    }
    return p;
}

class Game {
public:
    Game(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& work,
         const fs::path& maps, const std::string& map, const Size& size)
        : size_(size), work_(work) {
        std::error_code ec;
        fs::create_directories(work / "H3SOD_Data", ec);
        fs::create_directories(work / "Mods", ec);
        std::ofstream(work / "H3SOD_Data" / "h3_mod.ini")
            << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\n";
        const std::string script = (work / "script.txt").string();
        {
            std::ofstream s(script);
            auto click = [&](int x, int y) { s << "click " << x + size.CX() << " " << y + size.CY() << "\n"; };
            s << "wait 1500\n";
            click(620, 70);
            s << "wait 800\n";
            click(650, 70);
            s << "wait 2500\n";
            click(495, 553);
        }
        pipe_ = test::TempName("h3_repaint_smoke") + "_" + work.filename().string();
        const std::string args =
            Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " + Quote(work.string()) +
            " --mods " + Quote((work / "Mods").string()) + " --maps " + Quote(maps.string()) + " --map " + Quote(map) +
            " --script " + Quote(script) + " --hidden --nosound --seed 1234 --log " +
            Quote((work / "game.log").string()) + " --resolution " + std::to_string(size.w) + "x" +
            std::to_string(size.h) + ColorDepth() + " --time-limit 400000 --control " + pipe_;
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
        return r && r->Find("result") ? *r->Find("result") : Json();
    }
    bool Alive() const { return connected_; }
    void Key(const char* name) {
        Json k = Json::Object();
        k["key"] = name;
        Call("input.key", k);
        Sleep(400);
    }
    void Mouse(const char* method, int x, int y, const char* button = nullptr) {
        Json p = Json::Object();
        p["x"] = x, p["y"] = y;
        if (button) p["button"] = button;
        Call(method, p);
        Sleep(400);
    }
    // The top window's class without its namespaces, once the game waits for input ("" when it does not).
    std::string Top() {
        for (int tries = 0; tries < 100 && Alive(); ++tries, Sleep(150)) {
            const Json s = Call("ui.screen");
            if (s.IsNull() || !s.Find("waitingForInput")->AsBool() || s.Find("inputQueued")->AsInt() != 0) continue;
            const auto& windows = s.Find("windows")->Elements();
            if (windows.empty()) continue;
            const std::string c = windows.back().Find("class")->AsString();
            return c.substr(c.rfind(':') + 1);
        }
        return "";
    }
    // A click at (x, y) of the top window, one that stands in the centred 800x600.
    void ClickInTop(int x, int y) {
        const Json s = Call("ui.screen");
        if (s.IsNull() || s.Find("windows")->Elements().empty()) return;
        const Json& top = s.Find("windows")->Elements().back();
        Mouse("input.click", size_.CX() + int(top.Find("x")->AsInt()) + x,
              size_.CY() + int(top.Find("y")->AsInt()) + y);
    }
    // The adventure screen of the first turn, the start's messages closed.
    bool ReachMap(int* messages = nullptr) {
        for (int tries = 0; tries < 200 && Alive(); ++tries, Sleep(300)) {
            const Json s = Call("ui.screen");
            if (s.IsNull() || s.Find("screen")->AsString() != "adventure") continue;
            const std::string top = Top();
            if (top == "AdvWindow") return true;
            if (top != "DialogBox") continue;
            if (messages) {
                ++*messages;
                const Picture p = Shot("message_" + std::to_string(*messages));
                const auto bare = std::count_if(p.px.begin(), p.px.end(), IsColourKey);
                Check(bare == 0, std::string(size_.name) + ": message " + std::to_string(*messages) + " is drawn whole" +
                                     (bare ? ": " + std::to_string(bare) + " bare pixels" : ""));
            }
            Key("enter");
        }
        return false;
    }
    // Closes what is over `window`.
    bool BackTo(const char* window) {
        for (int i = 0; i < 10 && Alive(); ++i) {
            const std::string top = Top();
            if (top == window) return true;
            if (top == "HdAdvMenu") {  // HD's menu goes with the right button's release, not with a key
                Mouse("input.click", size_.w - kPointerFromRight, size_.h - kPointerFromBottom, "right");
                continue;
            }
            Key(i % 2 ? "enter" : "esc");
        }
        return Top() == window;
    }
    Picture Shot(const std::string& name) {
        const fs::path path = work_ / (name + ".bmp");
        Json p = Json::Object();
        p["path"] = path.string();
        Call("ui.screenshot", p);
        return ReadBmp(path);
    }
    static constexpr int kPointerFromRight = 96, kPointerFromBottom = 60;
    // The pointer stands on the empty leather under the hero's panel: no window is there, nothing changes under it, and
    // it is away from the edges, where it would scroll the map.
    std::vector<Picture> Shots(const std::string& name, int count) {
        // Beside the town the mouse changes nothing, as in HD: its corner first, which empties the status line.
        if (Top() == "TownScreenWindow") Mouse("input.move", size_.CX() + 799, size_.CY() + 599);
        Mouse("input.move", size_.w - kPointerFromRight, size_.h - kPointerFromBottom);
        Top();
        std::vector<Picture> r;
        for (int i = 0; i < count; ++i, Sleep(230)) r.push_back(Shot(name + "_" + std::to_string(i)));
        return r;
    }

private:
    Size size_;
    fs::path work_;
    std::string pipe_;
    app::control::PipeClient client_;
    PROCESS_INFORMATION process_{};
    bool started_ = false, connected_ = false;
    int id_ = 0;
};

struct Box {
    int x, y, w, h;
    bool Has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// The two places that change by the game's rules, not by a window's remains; everything else is compared exactly.
//   - The hero: the kingdom overview and others demobilize the current hero (demobilizeCurrHero), the spell book
//     mobilizes it, and a mobile hero is drawn once more at half strength (drawCursorAlpha GOG 0x47fc80).
//   - The pointer: the recruit window sets the default set's arrow, the map and the town the adventure set's.
std::vector<Box> Changing(const Size& size) {
    constexpr int kPointerSize = 32, kHeroWidth = 56, kHeroHeight = 66;
    return {{size.w - Game::kPointerFromRight, size.h - Game::kPointerFromBottom, kPointerSize, kPointerSize},
            {size.heroX, size.heroY, kHeroWidth, kHeroHeight}};
}

// "" or how many pixels are left over and where.
std::string LeftOver(const Size& size, const std::vector<Picture>& before, const std::vector<Picture>& after) {
    if (before.empty() || after.empty() || after[0].px.empty()) return "no picture";
    int count = 0, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    const int w = after[0].w;
    const std::vector<Box> changing = Changing(size);
    for (size_t i = 0; i < after[0].px.size(); ++i) {
        const uint32_t v = after[0].px[i];
        auto same = [&](const Picture& p) { return p.px.size() == after[0].px.size() && p.px[i] == v; };
        if (std::any_of(before.begin(), before.end(), same) || !std::all_of(after.begin(), after.end(), same)) continue;
        const int x = int(i) % w, y = int(i) / w;
        if (std::any_of(changing.begin(), changing.end(), [&](const Box& b) { return b.Has(x, y); })) continue;
        ++count;
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    if (!count) return "";
    return std::to_string(count) + " pixels in " + std::to_string(x0) + "," + std::to_string(y0) + " .. " +
           std::to_string(x1) + "," + std::to_string(y1);
}

constexpr int kBefore = 12, kAfter = 5, kAgain = 25;

// What the window called `name` leaves; the pictures after it join the ones to compare the next window with.
void CheckAfter(Game& game, const Size& size, const std::string& name, std::vector<Picture>& before) {
    std::vector<Picture> after = game.Shots("after_" + name, kAfter);
    std::string left = LeftOver(size, before, after);
    // What a window leaves stays; an animation's phase the earlier pictures missed (a slow machine) goes on in a few seconds.
    if (!left.empty()) {
        for (Picture& p : game.Shots("again_" + name, kAgain)) after.push_back(std::move(p));
        left = LeftOver(size, before, after);
    }
    Check(left.empty(), std::string(size.name) + ": after " + name + (left.empty() ? "" : ": " + left));
    for (Picture& p : after) before.push_back(std::move(p));
}

constexpr int kHeroFromRight = 160, kHeroY = 212, kTownFromRight = 30, kTownY = 230;  // the lists' first rows
constexpr int kMostClicks = 8;  // for a double click
constexpr const char* kNextHero = "h";  // shows the next hero: the map's only one

void PlayWindows(Game& game, const Size& size, std::vector<Picture>& map) {
    static const struct {
        const char *name, *key;
    } kOverMap[] = {{"OverviewWindow", "k"}, {"ViewWorldWindow", "v"}, {"PuzzleWindow", "p"},
                    {"HeroScreenWindow", nullptr}, {"SpellbookWindow", "c"}, {"SystemOptionsWindow", "o"}, {"HdAdvMenu", "f5"}};
    auto clickHero = [&] { game.Mouse("input.click", size.w - kHeroFromRight, kHeroY); };
    for (const auto& w : kOverMap) {
        if (w.key) {
            game.Key(w.key);
        } else {  // the selected hero's portrait
            // A double click: two clicks can come too far apart on a busy machine, so more until it opens.
            for (int i = 0; i < kMostClicks && game.Top() == "AdvWindow"; ++i) clickHero();
        }
        const std::string top = game.Top();
        Check(top == w.name, std::string(size.name) + ": " + top + " opens");
        if (top == "AdvWindow") continue;
        game.Shot("window_" + top);
        if (!game.BackTo("AdvWindow")) return Check(false, std::string(size.name) + ": " + top + " does not close");
        CheckAfter(game, size, top, map);
    }
    // HD's map grid from its menu's button: on, over a scrolled map, and off again.
    auto grid = [&] {
        constexpr int kButtonX = 0x14 + 32, kButtonY = 0x14 + 16, kStep = 0x22, kGridButton = 4;
        game.Key("f5");
        const Json s = game.Call("ui.screen");
        if (s.IsNull() || s.Find("windows")->Elements().empty()) return;
        const Json& menu = s.Find("windows")->Elements().back();
        game.Mouse("input.click", int(menu.Find("x")->AsInt()) + kButtonX,
                   int(menu.Find("y")->AsInt()) + kButtonY + kGridButton * kStep);
        game.BackTo("AdvWindow");
    };
    grid();
    const std::string lines = LeftOver(size, map, game.Shots("grid", kAfter));
    Check(!lines.empty(), std::string(size.name) + ": the map grid is drawn: " + lines);
    game.Mouse("input.move", size.w - 1, size.h - 1);
    Sleep(1000);
    game.Shots("grid_scrolled", 1);
    grid();
    game.Mouse("input.click", size.w - kTownFromRight, kTownY);  // the town, then the hero: the first view again
    game.Key(kNextHero);
    CheckAfter(game, size, "the map grid", map);
    // The map scrolled by the pointer at the screen's corner: the radar's frame leaves no trace. The same view is drawn
    // anew after View World.
    game.Mouse("input.move", size.w - 1, size.h - 1);
    Sleep(1500);
    const std::vector<Picture> scrolled = game.Shots("scrolled", kAfter);
    game.Key("v");
    game.BackTo("AdvWindow");
    const std::string trace = LeftOver(size, game.Shots("scrolled_anew", kBefore), scrolled);
    Check(trace.empty(), std::string(size.name) + ": after scrolling" + (trace.empty() ? "" : ": " + trace));
    game.Mouse("input.click", size.w - kTownFromRight, kTownY);  // the town, then the hero: the first view again
    game.Key(kNextHero);
    CheckAfter(game, size, "a town and a hero", map);
    // The town: the first of the list, by two clicks.
    for (int i = 0; i < kMostClicks && game.Top() != "TownScreenWindow"; ++i)
        game.Mouse("input.click", size.w - kTownFromRight, kTownY);
    if (game.Top() != "TownScreenWindow") return Check(false, std::string(size.name) + ": the town does not open");
    std::vector<Picture> town = game.Shots("town", kBefore);
    std::set<std::string> seen;
    auto overTown = [&] {
        const std::string top = game.Top();
        if (top.empty() || top == "TownScreenWindow") return;
        const bool fresh = seen.insert(top).second;
        if (fresh) game.Shot("window_" + top);
        if (fresh && top == "TavernWindow") {  // its thieves' guild button
            constexpr int kButtonX = 22 + 32, kButtonY = 428 + 15;
            game.ClickInTop(kButtonX, kButtonY);
            const std::string guild = game.Top();
            Check(guild == "ThievesGuildWindow", std::string(size.name) + ": the tavern's button opens " + guild);
        }
        if (!game.BackTo("TownScreenWindow")) return Check(false, std::string(size.name) + ": " + top + " does not close");
        if (fresh) CheckAfter(game, size, top, town);
    };
    game.Key("g");  // HD's key of the thieves' guild
    overTown();
    constexpr size_t kLeastOverTown = 4;
    constexpr int kStepX = 60, kStepY = 45;  // the buildings: wherever a click on the town's picture opens something
    for (int y = 140; y < 370 && game.Alive(); y += kStepY)
        for (int x = 30; x < 800 && game.Alive(); x += kStepX) {
            game.Mouse("input.click", size.CX() + x, size.CY() + y);
            overTown();
        }
    Check(seen.size() >= kLeastOverTown, std::string(size.name) + ": " + std::to_string(seen.size()) + " windows over the town");
    game.BackTo("AdvWindow");
    game.Key(kNextHero);  // the town is selected now: the hero again, as before it
    CheckAfter(game, size, "TownScreenWindow", map);
}

// HD's Town Portal window over the third map: the spell book's first spell; closed, it leaves nothing.
void PlayPortal(Game& game, const Size& size) {
    const std::string at = std::string(size.name) + ": ";
    if (!game.ReachMap()) return Check(false, at + "the map with the Town Portal does not start");
    game.Key(kNextHero);
    std::vector<Picture> before = game.Shots("portal_map", kBefore);
    game.Key("c");
    if (game.Top() != "SpellbookWindow") return Check(false, at + "the spell book does not open");
    constexpr int kFirstSpellX = 150, kFirstSpellY = 90;
    game.Mouse("input.click", size.CX() + kFirstSpellX, size.CY() + kFirstSpellY);
    const std::string top = game.Top();
    Check(top == "HdTownPortalWindow", at + "the spell opens " + top);
    if (top != "HdTownPortalWindow") return;
    constexpr int kRowX = 150, kRowY = 0xa3 + 16;
    game.ClickInTop(kRowX, kRowY);
    game.Shot("window_" + top);
    game.Key("esc");
    if (!game.BackTo("AdvWindow")) return Check(false, at + top + " does not close");
    CheckAfter(game, size, top, before);
}

int Run(const std::string& gameExe) {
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
    // One of the original's maps, wherever it lies under Maps: a hero, and a town with a tavern, a fort and a dwelling.
    const std::string map = "All for One.h3m";
    std::error_code ec;
    const std::string portalMap = "Resource War.h3m";
    fs::path source, portalSource;
    for (const fs::directory_entry& e : fs::recursive_directory_iterator(fs::path(gameDir) / "Maps", ec))
        if (_wcsicmp(e.path().filename().c_str(), fs::path(map).c_str()) == 0) source = e.path();
        else if (_wcsicmp(e.path().filename().c_str(), fs::path(portalMap).c_str()) == 0) portalSource = e.path();
    if (exe.empty() || !fs::exists(exe) || source.empty()) {
        std::printf("SKIP: no reference exe (H3_GOG_EXE) or no test map %s\n", map.c_str());
        return 77;
    }
    const char* keep = std::getenv("H3_REPAINT_KEEP");
    const char* only = std::getenv("H3_REPAINT_SIZE");
    const fs::path root = keep && *keep ? fs::path(keep) : fs::temp_directory_path(ec) / test::TempName("h3_repaint_smoke");
    std::string text;
    for (int i = 0; i < 60; ++i) text += "A line of a long message, number " + std::to_string(i) + ".\n";
    const std::vector<std::string> messages = {std::string(80, 'W'), std::string(140, 'W'), text};
    fs::create_directories(root / "plain", ec);
    fs::create_directories(root / "messages", ec);
    if (!WriteMap(source, root / "plain" / map, {}) || !WriteMap(source, root / "messages" / map, messages)) {
        Check(false, "the test map's events were not found");
        return 1;
    }
    fs::create_directories(root / "portal", ec);
    const bool portal = !portalSource.empty() && WritePortalMap(portalSource, root / "portal" / portalMap);
    if (!portal) std::printf("  the Town Portal window is left out: no map %s\n", portalMap.c_str());
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    for (const Size& size : {Size{"1024x768", 1024, 768, 374, 329}, Size{"1707x1067", 1707, 1067, 726, 457}, Size{"1920x1080", 1920, 1080, 822, 457}}) {
        if (only && *only && std::string(only) != size.name) continue;
        std::vector<Picture> clean;
        int plainMessages = 0, shown = 0;
        bool reached = false;
        const std::string name = size.name;
        std::thread plain([&] {
            Game game(gameExe, gameDir, exe, root / (name + "_plain"), root / "plain", map, size);
            if (game.ReachMap(&plainMessages)) clean = game.Shots("map", 2 * kBefore);
        });
        {
            Game game(gameExe, gameDir, exe, root / (name + "_messages"), root / "messages", map, size);
            reached = game.ReachMap(&shown);
            plain.join();
            std::thread portalGame([&] {
                if (!portal) return;
                Game other(gameExe, gameDir, exe, root / (name + "_portal"), root / "portal", portalMap, size);
                PlayPortal(other, size);
            });
            Check(reached && shown == plainMessages + int(messages.size()), name + ": " + std::to_string(shown) + " messages at the start");
            if (reached) {
                CheckAfter(game, size, "messages", clean);
                PlayWindows(game, size, clean);
            }
            Check(game.Alive(), name + ": the game still runs");
            portalGame.join();
        }
    }
    if (!failures && !keep) fs::remove_all(root, ec);
    if (failures) std::printf("the pictures: %s\n", root.string().c_str());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_repaint_smoke <h3_game.exe>\n");
        return 2;
    }
    const int r = Run(fs::absolute(argv[1]).make_preferred().string());
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
