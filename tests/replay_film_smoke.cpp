// The film of a battle's results stays in its frame when the screen is made anew under it: a jump to the end of a battle that is being played, the viewer's
// list folded and unfolded there, the window resized by hand, "play on from here".
//
//   h3_replay_film_smoke <h3_game.exe> <recording.h3r> [<a step in a battle> [<width>x<height>]]
//
// Checked: of pictures taken a while apart, nothing but the film's own rectangle changes, and it does; the run comes to its end. Exit 0 passed,
// 1 failed, 77 skipped (no game data). Idle priority, muted, ended by its own handle.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;

namespace {

struct Picture {
    int w = 0, h = 0, pitch = 0;
    std::vector<uint8_t> rows;  // 24 bits, from the top
};

Picture ReadBmp(const fs::path& path) {
    Picture p;
    std::ifstream f(path, std::ios::binary);
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    f.read(reinterpret_cast<char*>(&file), sizeof file).read(reinterpret_cast<char*>(&info), sizeof info);
    if (!f || info.biBitCount != 24 || info.biHeight <= 0) return p;
    p.w = info.biWidth, p.h = info.biHeight, p.pitch = (p.w * 3 + 3) / 4 * 4;
    p.rows.resize(size_t(p.pitch) * size_t(p.h));
    f.seekg(file.bfOffBits);
    for (int y = p.h - 1; y >= 0; --y) f.read(reinterpret_cast<char*>(&p.rows[size_t(y) * size_t(p.pitch)]), p.pitch);
    return p;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: h3_replay_film_smoke <h3_game.exe> <recording.h3r> [<step> [<width>x<height>]]\n"), 1;
    const char* const exe = std::getenv("H3_GOG_EXE");
    const std::string original = test::OriginalDir();
    if (original.empty() || !exe || !fs::exists(exe)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    const std::string step = argc > 3 ? argv[3] : "52", size = argc > 4 ? argv[4] : "1707x1067";
    const int w = std::atoi(size.c_str()), h = std::atoi(size.c_str() + size.find('x') + 1);
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_film_smoke");
    fs::create_directories(root, ec);
    const auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        std::fflush(stdout);
        failures += !ok;
    };

    constexpr int kShots = 4;
    std::vector<std::string> looks;
    std::ostringstream c;
    const auto look = [&](const std::string& name) {
        looks.push_back(name);
        for (int i = 0; i < kShots; ++i) c << "wait 350\nshot " << (root / (name + std::to_string(i) + ".bmp")).string() << "\n";
    };
    constexpr int kFromRight = 175, kFromBottom = 21, kTimes = 3;  // the wide button under the list: to the end of the battle
    c << "index\n";
    for (int i = 0; i < kTimes; ++i) {
        c << "jump " << step << "\nwait 300\nalong stay\nwait " << 700 + 400 * i << "\npress " << w - kFromRight << " " << h - kFromBottom << "\nwait 1500\n";
        look("end" + std::to_string(i) + "_");
    }
    c << "pause\n";
    c << "compact 1\nwait 700\n", look("folded");
    c << "compact 0\nwait 700\n", look("unfolded");
    c << "window size 1500 900\nwait 700\n", look("resized");
    c << "playon\nwait 700\n", look("playon");
    c << "quit\n";
    const fs::path list = root / "commands.txt", log = root / "game.log";
    std::ofstream(list) << c.str();
    {
        constexpr DWORD kLimit = 300000;  // ms
        test::Process game;
        const bool ended = game.Start(quote(fs::absolute(argv[1]).string()) + " --game " + quote(original) + " --exe " + quote(exe) + " --user " + quote(root.string()) +
                                      " --hidden --sound --fps 0 --color-depth 32 --resolution " + size + " --output gdi --time-limit " + std::to_string(kLimit) + " --log " +
                                      quote(log.string()) + " --replay " + quote(argv[2]) + " --replay-commands " + quote(list.string())) &&
                           game.Ended(kLimit);
        check(ended, "the game runs to its end");
    }
    for (const std::string& name : looks) {
        Picture last;
        int moving = 0, outside = 0;
        bool read = true;
        for (int i = 0; i < kShots; ++i) {
            Picture p = ReadBmp(root / (name + std::to_string(i) + ".bmp"));
            read = read && p.w && (!i || (p.w == last.w && p.h == last.h));
            if (!read) break;
            if (i) {
                // The results' film: its place on the original's screen, which lies in the middle of the game's part of the picture.
                constexpr int kFilmY = 89, kFilmW = 256, kFilmH = 160;
                int left = p.w, right = -1, top = p.h, bottom = -1;
                for (int y = 0; y < p.h; ++y)
                    for (int x = 0; x < p.w; ++x)
                        if (std::memcmp(&p.rows[size_t(y) * size_t(p.pitch) + size_t(x) * 3], &last.rows[size_t(y) * size_t(p.pitch) + size_t(x) * 3], 3) != 0)
                            left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y), ++moving;
                if (right >= 0) {
                    const int filmTop = (p.h - 600) / 2 + kFilmY;
                    const bool in = right - left < kFilmW && top >= filmTop && bottom < filmTop + kFilmH;
                    if (!in) ++outside, std::printf("      %s%d: changed %d..%d, %d..%d of %dx%d\n", name.c_str(), i, left, right, top, bottom, p.w, p.h);
                }
            }
            last = std::move(p);
        }
        check(read, name + ": its pictures are there");
        constexpr int kMoves = 500;  // pixels in all
        check(moving > kMoves && !outside, name + ": the film moves in its own frame alone (" + std::to_string(moving) + " pixels, elsewhere " + std::to_string(outside) + " times)");
    }
    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
