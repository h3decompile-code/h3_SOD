// UI round 7 (game screens): direct cases for branch rows the screen tests do not reach (re/notes/uitest7-game.md).
// Diff_ShowScenInfo: game::showScenInfo GOG 0x513740 (h3/ui/screens/scenario_info.h's ShowScenInfo) - the campaign
// briefing or the scenario information window, and the briefing's restart that ends the game - with the image's
// windows replaced at their call sites by recorders.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ui_stand.h"
#include "h3/ui/screens/scenario_info.h"
#include "test.h"

namespace {

// A `call target` at a call site of the image (5 bytes).
std::vector<uint8_t> CallAt(uint32_t at, const void* target) {
    const int32_t rel = int32_t(uint32_t(uintptr_t(target)) - (at + 5));
    std::vector<uint8_t> b(5, 0xe8);
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}

namespace ssi {  // GOG addresses
constexpr uint32_t kShowScenInfo = 0x513740;  // thiscall game::showScenInfo()
constexpr uint32_t kInCampaign = 0x69774c, kGameCommand = 0x6976d8, kWindowManager = 0x699280;
// The call sites: TCampaignBrief(0, 1), its doModal and destructor; CScenarioInfoDlg(), heroWindow::doModal(0) and
// ~CScenarioInfoDlg.
constexpr uint32_t kBriefCtor = 0x513771, kBriefModal = 0x513783, kBriefDtor = 0x5137aa;
constexpr uint32_t kInfoCtor = 0x5137c3, kInfoModal = 0x5137d7, kInfoDtor = 0x5137e9;
}  // namespace ssi

std::vector<std::string> g_calls;
int32_t g_return = 0;
alignas(4) uint8_t g_wm[0x100] = {};

void* __fastcall BriefCtor(void* self, void*, int a, int b) {
    g_calls.push_back("brief(" + std::to_string(a) + "," + std::to_string(b) + ")");
    return self;
}
void __fastcall BriefModal(void*, void*) {
    g_calls.push_back("brief modal");
    std::memcpy(g_wm + 0x38, &g_return, 4);
}
void __fastcall BriefDtor(void*, void*) { g_calls.push_back("~brief"); }
void* __fastcall InfoCtor(void* self, void*) {
    g_calls.push_back("info");
    return self;
}
void __fastcall InfoModal(void*, void*, int a) {
    g_calls.push_back("info modal(" + std::to_string(a) + ")");
    std::memcpy(g_wm + 0x38, &g_return, 4);
}
void __fastcall InfoDtor(void*, void*) { g_calls.push_back("~info"); }

}  // namespace

TEST(Diff_ShowScenInfo) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto call = [&](uint32_t at, const void* to) { patches.push_back(std::make_unique<uistand::BytePatch>(at, CallAt(at, to))); };
    call(ssi::kBriefCtor, reinterpret_cast<const void*>(&BriefCtor));
    call(ssi::kBriefModal, reinterpret_cast<const void*>(&BriefModal));
    call(ssi::kBriefDtor, reinterpret_cast<const void*>(&BriefDtor));
    call(ssi::kInfoCtor, reinterpret_cast<const void*>(&InfoCtor));
    call(ssi::kInfoModal, reinterpret_cast<const void*>(&InfoModal));
    call(ssi::kInfoDtor, reinterpret_cast<const void*>(&InfoDtor));
    const uint8_t savedCampaign = uistand::At<uint8_t>(ssi::kInCampaign);
    const int32_t savedCommand = uistand::At<int32_t>(ssi::kGameCommand);
    const uint32_t savedWm = uistand::At<uint32_t>(ssi::kWindowManager);
    uistand::At<uint32_t>(ssi::kWindowManager) = uint32_t(uintptr_t(g_wm));
    int cases = 0, bad = 0;
    for (int campaign = 0; campaign < 2; ++campaign)
        for (int32_t ret : {111, 110, 112, 0x7801, 0, -1})
            for (int32_t command : {-1, 0, 107, 5}) {
                ++cases;
                const std::string where = "campaign " + std::to_string(campaign) + " return " + std::to_string(ret) +
                                          " command " + std::to_string(command);
                // The image's.
                g_calls.clear();
                g_return = ret;
                uistand::At<uint8_t>(ssi::kInCampaign) = uint8_t(campaign);
                uistand::At<int32_t>(ssi::kGameCommand) = command;
                std::memset(g_wm, 0, sizeof g_wm);
                ref::CallThis<void>(ssi::kShowScenInfo, static_cast<void*>(nullptr));
                const std::vector<std::string> theirs = g_calls;
                const int32_t theirCommand = uistand::At<int32_t>(ssi::kGameCommand);
                int32_t theirReturn = 0;
                std::memcpy(&theirReturn, g_wm + 0x38, 4);
                // Ours (the windows' halves record as the image's stand-ins do).
                std::vector<std::string> mine;
                int32_t myCommand = command;
                const int32_t myReturn = h3::ui::screens::ShowScenInfo(
                    campaign != 0, myCommand,
                    [&] {
                        mine = {"brief(0,1)", "brief modal"};
                        const int32_t r = ret;
                        mine.push_back("~brief");
                        return r;
                    },
                    [&] {
                        mine = {"info", "info modal(0)", "~info"};
                        return ret;
                    });
                if (theirs != mine || theirCommand != myCommand || theirReturn != myReturn) {
                    if (bad++ < 8) {
                        std::string a, b;
                        for (const std::string& c : theirs) a += c + "; ";
                        for (const std::string& c : mine) b += c + "; ";
                        test::Fail(__FILE__, __LINE__,
                                   where + ": image [" + a + "] command " + std::to_string(theirCommand) + ", ours [" + b +
                                       "] command " + std::to_string(myCommand) + " return " + std::to_string(myReturn));
                    }
                }
            }
    uistand::At<uint8_t>(ssi::kInCampaign) = savedCampaign;
    uistand::At<int32_t>(ssi::kGameCommand) = savedCommand;
    uistand::At<uint32_t>(ssi::kWindowManager) = savedWm;
    std::printf("  Diff_ShowScenInfo: %d cases, %d differ\n", cases, bad);
}
