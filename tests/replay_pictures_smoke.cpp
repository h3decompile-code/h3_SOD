// What the replay viewer shows is what the player saw. A game on a map of our own is played with HD Mod on, on a screen as large as the one
// the viewer leaves to the game beside its list, and recorded; a town is opened in it. The viewer jumps to the same place: around the town
// must stand HD's frame, its shadow and the darkened map, pixel for pixel as in the game. Then "show the whole map": the small map must
// change with the big one at once, both ways, and after a window that stood open over it.
//
//   h3_replay_pictures_smoke <h3_game.exe> [keep]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/replay/store.h"
#include "deeds_map.h"
#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;
using test::Pipe;
using test::Process;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
std::string ReadText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    uint32_t At(int x, int y) const { return x < w && y < h ? px[size_t(y) * size_t(w) + size_t(x)] : 0; }
    std::string Size() const { return std::to_string(w) + "x" + std::to_string(h); }
};
Picture ReadBmp(const fs::path& path) {
    const std::string s = ReadText(path);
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

struct Rect {
    int x, y, w, h;
    bool Has(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
// How many pixels of the two differ in `in` outside of `but`, and where the first is.
int Count(const Picture& a, const Picture& b, const Rect& in, const std::vector<Rect>& but, std::string* first = nullptr) {
    int n = 0;
    for (int y = in.y; y < in.y + in.h; ++y)
        for (int x = in.x; x < in.x + in.w; ++x)
            if (a.At(x, y) != b.At(x, y) && std::none_of(but.begin(), but.end(), [&](const Rect& r) { return r.Has(x, y); }) && !n++ && first)
                *first = std::to_string(x) + "," + std::to_string(y);
    return n;
}
std::string Differ(const Picture& a, const Picture& b, const Rect& in, const std::vector<Rect>& but = {}) {
    if (a.px.empty() || b.px.empty()) return "no picture";
    std::string first;
    const int n = Count(a, b, in, but, &first);
    return n ? std::to_string(n) + " pixels, the first at " + first : "";
}

// The viewer's list takes the rest of its window.
constexpr int kGameW = 1355, kGameH = 1067, kViewerW = 1707;
constexpr Rect kGame{0, 0, kGameW, kGameH}, kTown{(kGameW - 800) / 2, (kGameH - 600) / 2, 800, 600};
constexpr int kBorder = 4, kShadow = 8;
constexpr Rect kFramed{kTown.x - kBorder, kTown.y - kBorder, kTown.w + 2 * kBorder + kShadow, kTown.h + 2 * kBorder + kShadow};
constexpr Rect kMap{8, 8, kGameW - 200, kGameH - 56};
constexpr Rect kBoard{0, 0, 326, 100};  // the viewer's own buttons over the map
// The hero's power, which the town's guild has just raised: the game shows it when the town is left, a picture made anew at once.
constexpr Rect kPower{kGameW - 800 + 740, 515, 12, 14};
constexpr Rect kRadar{kGameW - 800 + 630, 26, 144, 144};

// The part of the small map that is black: not seen yet.
int Black(const Picture& p) {
    int n = 0;
    for (int y = kRadar.y; y < kRadar.y + kRadar.h; ++y)
        for (int x = kRadar.x; x < kRadar.x + kRadar.w; ++x) n += p.At(x, y) == 0;
    return n * 100 / (kRadar.w * kRadar.h);
}

int Run(const std::string& exe, bool keep) {
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n");
        return 77;
    }
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_pictures_smoke");
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n";
    const auto command = [&](const char* log, int width, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
               " --hidden --nosound --resolution " + std::to_string(width) + "x" + std::to_string(kGameH) + " --time-limit 600000 --log " + Quote((root / log).string()) + " " + more;
    };
    const auto shot = [&](const char* name) { return ReadBmp(root / (std::string(name) + ".bmp")); };

    const std::string pipe = "h3pictures_" + std::to_string(GetCurrentProcessId());
    {
        Process game;
        Pipe p(pipe);
        // The menu's places are of its 800x600 canvas, in the middle.
        const auto menu = [&](int x, int y, const char* next) { return p.Click(kTown.x + x, kTown.y + y, next); };
        Check(game.Start(command("game.log", kGameW, "--maps " + Quote((root / "Maps").string()) + " --map Deeds.h3m --seed 1 --control " + pipe + " --record " + Quote((root / "rec").string()))) &&
                  p.Connect() && p.Waits("menu", 60000) && menu(620, 70, "menu") && menu(650, 70, "menu") && menu(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game");
        std::string wrong;
        for (const char* order : {"go 5 6", "yes", "picture", "w 30720", "go 4 7", "end", "yes", "yes", "key s", "key enter", "yes", "yes"}) {
            if (std::string(order) == "picture") {
                test::Json q = test::Json::Object();
                q["path"] = (root / "town_game.bmp").string();
                p.Call("ui.screenshot", q);
            } else if (wrong = p.Order(order); !wrong.empty()) {
                wrong = std::string(order) + ": " + wrong + "\n    " + p.Window();
                break;
            }
        }
        Check(wrong.empty(), "a town is visited" + (wrong.empty() ? "" : ": " + wrong));
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends");
    }
    fs::path recording;
    for (const auto& e : fs::directory_iterator(root / "rec", ec))
        if (e.path().extension() == ".h3r") recording = e.path();
    // The step that waits in the town.
    const fs::path text = root / "text";
    (void)std::system(("\"" + Quote((fs::path(exe).parent_path() / "h3_replay_file.exe").string()) + " unpack " + Quote(recording.string()) + " " + Quote(text.string()) + "\"").c_str());
    std::vector<fs::path> segments;
    for (const auto& e : fs::directory_iterator(text, ec))
        if (e.path().filename().string().rfind("seg_", 0) == 0) segments.push_back(e.path());
    std::sort(segments.begin(), segments.end());
    int step = 1, inTown = 0;
    for (const fs::path& segment : segments) {
        std::ifstream f(segment);
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("at T", 0) == 0 && !inTown) inTown = step;
            if (line.rfind("in ", 0) == 0) ++step;
        }
    }
    Check(inTown > 1, "the recording has the town at step " + std::to_string(inTown));

    std::string orders = "speed 16\n";
    const auto say = [&](const std::string& c) { orders += c + "\n"; };
    const auto picture = [&](const char* name) { say("shot " + (root / (std::string(name) + ".bmp")).string()); };
    const std::string town = "jump " + std::to_string(inTown), back = "jump 1";
    for (const char* name : {"town_jump", "town_again"}) say(town), picture(name), say(back);
    say(town), say("compact 1"), say("wait 500"), say("compact 0"), say("wait 500"), picture("town_folded");
    // On the map, on a pause.
    say(back), say("wait 500"), picture("own"), say("reveal 1"), say("wait 500"), picture("whole"), say("reveal 0"), say("wait 500"), picture("own_again");
    // With the town over it, which is closed then.
    for (const auto& [reveal, name] : {std::pair{"reveal 1", "whole_after"}, std::pair{"reveal 0", "own_after"}})
        say(town), say("wait 500"), say(reveal), say("wait 300"), say("key 27"), say("wait 1500"), say("view after"), picture(name);
    std::ofstream(root / "orders.txt") << orders << "quit\n";
    {
        Process viewer;
        Check(viewer.Start(command("viewer.log", kViewerW, "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((root / "orders.txt").string()))) && viewer.Ended(620000),
              "the viewer ends");
    }
    const Picture game = shot("town_game");
    Check(game.w == kGameW && game.h == kGameH, "the game's picture is " + game.Size());
    for (const char* name : {"town_jump", "town_again", "town_folded"}) {
        const Picture seen = shot(name);
        Check(seen.w == kViewerW, std::string(name) + ": the viewer's picture is " + seen.Size());
        const std::string frame = Differ(game, seen, kFramed, {kTown});
        Check(frame.empty(), std::string(name) + ": the frame and the shadow as in the game: " + frame);
        const std::string around = Differ(game, seen, kGame, {kFramed, kMap, kPower});
        Check(around.empty(), std::string(name) + ": the darkened screen around it as in the game: " + around);
        const int moved = Count(game, seen, kMap, {kFramed, kBoard});
        Check(!seen.px.empty() && moved * 100 < kMap.w * kMap.h, std::string(name) + ": the darkened map as in the game, but for what moves on it: " + std::to_string(moved) + " pixels");
    }
    const Picture own = shot("own"), whole = shot("whole");
    const auto black = [&](const char* name) { return std::to_string(Black(shot(name))) + "% black"; };
    Check(Black(own) > 50, "the small map as the player sees it: " + black("own"));
    Check(Black(whole) < 5, "the whole small map at once: " + black("whole"));
    const std::string again = Differ(own, shot("own_again"), kRadar);
    Check(again.empty(), "and the player's again: " + again);
    Check(Black(shot("whole_after")) < 5, "the whole small map after a closed town: " + black("whole_after"));
    Check(Black(shot("own_after")) > 50, "the player's after a closed town: " + black("own_after"));
    if (failures || keep) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_replay_pictures_smoke <h3_game.exe> [keep]\n");
        return 1;
    }
    SetConsoleOutputCP(CP_UTF8);
    return Run(fs::absolute(argv[1]).make_preferred().string(), argc > 2);
}
