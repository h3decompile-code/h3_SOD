// h3_origplay: the original with its real mods, driven by a list of input steps (re/notes/paragon-replay.md).
//   h3_origplay <folder> [--script file] [--ms N] [--shots folder] [--trace]
// The process restarts itself with 0x400000 reserved, on a desktop of its own: nothing it opens is ever visible.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "oracle/driver.h"
#include "replay/original_host.h"
#include "replay/reserved_child.h"

namespace {

struct ScriptDriver : replay::Driver {
    std::vector<oracle::Step> steps;
    size_t at = 0;
    uint64_t idles = 0;
    uint64_t draws = 0;
    std::string shots;
    int waits = 0;
    void OnDraw(const replay::Draw&) override { ++draws; }
    void OnWait() override {
        if (idles) {
            --idles;
            return;
        }
        char b[64];
        std::snprintf(b, sizeof b, "%03d", int(at));
        if (!shots.empty()) replay::SaveScreen(shots + "\\" + b + ".bmp");
        std::printf("wait %d site %x clock %u polls %llu draws %llu rand %08x", waits++, replay::PollSite(), replay::Clock(),
                    replay::Polls(), draws, replay::RandState());
        if (at >= steps.size()) {
            std::printf("\n");
            replay::EndRun("script done");
        }
        const oracle::Step& s = steps[at++];
        std::printf(" -> %s\n", s.text.c_str());
        std::fflush(stdout);
        if (s.idles) {
            idles = s.idles - 1;
            return;
        }
        replay::AdvanceClock(500);
        for (const oracle::Input& i : s.inputs) replay::Feed(replay::FromInput(i));
    }
};

}  // namespace

int main(int argc, char** argv) {
    int code = 0;
    if (replay::RunInHiddenChild(code)) return code;
    replay::Config c;
    ScriptDriver d;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--script" && i + 1 < argc) {
            std::ifstream f(argv[++i]);
            for (std::string line; std::getline(f, line);) {
                oracle::Step s;
                if (oracle::ParseStep(line, s)) d.steps.push_back(s);
            }
        } else if (a == "--ms" && i + 1 < argc) {
            c.msPerPoll = uint32_t(std::atoi(argv[++i]));
        } else if (a == "--shots" && i + 1 < argc) {
            d.shots = argv[++i];
        } else if (a == "--trace") {
            c.trace = true;
        } else {
            c.dir = a;
        }
    }
    replay::onExit = [](const std::string& why) {
        std::printf("end: %s\n", why.c_str());
        return 0;
    };
    std::string err;
    replay::RunOriginal(c, d, err);
    std::fprintf(stderr, "[orig] %s\n", err.c_str());
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), 2);
    return 2;
}
