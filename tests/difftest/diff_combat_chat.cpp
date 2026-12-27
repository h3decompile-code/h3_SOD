// The combat window's chat line (h3/ui/combat/combat_window: CCombatChatEdit, TCombatWindow::onChatActivate /
// drawWindow's drawChatEdit / setRollover with the line focused) on the screens' stand: the image's TCombatWindow and
// ours get the same keys through heroWindow::broadcastMessage - Tab activates the line (the rollover hidden), letters,
// digits, Backspace and the arrows edit it, Enter and F1..F8 send it (::sendChat recorded on both sides; the cheat
// scanner checkCombatCheatCode is the logic's, tested by the combat cheat tests, and returns here), Escape clears it and
// gives the focus back (the bar redrawn) - mixed with log lines, hovers and full redraws. After every step the screens,
// the blits, the line's text, its activated flag and the calls must match.
// Registered after the map-run tests (tests/CMakeLists.txt next to diff_combat_window.cpp): the screens' stand leaves the
// image's game globals (g_inCampaign, the week type, the month creature) as its initializeGameData set them, and
// Diff_TownMarket's whole compare, run after it, saw them (2026-11-14).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_picture.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "h3/combat/battle.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "test.h"

using namespace h3::ui;
using h3::combat::Battle;

namespace {

namespace cc {  // GOG addresses
constexpr uistand::GogAddr kDtor = 0x472900, kDrawWindow = 0x4732f0, kCombatMessage = 0x472e90;
constexpr uistand::GogAddr kHover = 0x472b80, kGetWidget = 0x5feff0, kUpdateScreen = 0x602bd0, kBroadcast = 0x5fede0;
constexpr uistand::GogAddr kSendChat = 0x5547c0;   // ::sendChat (fastcall text, toWho)
constexpr uistand::GogAddr kCheatCode = 0x472010;  // checkCombatCheatCode (ECX the string)
constexpr uint32_t kCombatManager = 0x699420, kQuickCombat = 0x6987cc;  // ENG
constexpr uistand::GogAddr kSmallFont = 0x698a08;
}  // namespace cc

constexpr uint32_t kCmSize = 0x140ec;

std::vector<std::string>* g_refCalls = nullptr;
void __fastcall RecSendChat(const char* text, int toWho) {
    if (g_refCalls) g_refCalls->push_back("chat " + std::string(text ? text : "") + " " + std::to_string(toWho));
}

// handleWidgetHover; in the whole-picture runs as the window's table has it (0x63d538 ENG): HD's hint line stands there.
uint32_t HoverEntry() {
    constexpr uint32_t kSlotEng = 0x63d538;
    return uistand::g_surface.picture ? *reinterpret_cast<const uint32_t*>(uintptr_t(kSlotEng)) : uint32_t(cc::kHover);
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// A key of the chat line's: letters and digits as the window gets them (codeX the character), the editing keys, the
// line's Tab / Enter / Escape / F1..F8.
int RandomKey(std::mt19937& r) {
    switch (r() % 12) {
    case 0: return kKeyTab;
    case 1: return kKeyEnter;
    case 2: return kKeyEscape;
    case 3: return kKeyF1 + int(r() % 8);
    case 4: return kKeyAsciiBackspace;
    case 5: {
        static const int kEdit[] = {kKeyKp4, kKeyKp6, kKeyKp7, kKeyKp1, kKeyKpDecimal, 0x0e, 0x53, 0x4b, 0x4d, 0x47, 0x4f};
        return kEdit[r() % (sizeof kEdit / sizeof kEdit[0])];
    }
    case 6: return '0' + int(r() % 10);
    case 7: return " .,!?-"[r() % 6];
    default: return 'a' + int(r() % 26);
    }
}

}  // namespace

TEST(Diff_CombatChat) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    cacheguard::Guard guard(s.st.cache);
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    s.st.SetGlobal(cc::kSmallFont, uint32_t(uintptr_t(refSmall)));
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{cc::kCombatManager, 0}));
    uint32_t* quickSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{cc::kQuickCombat, 0}));
    const uint32_t savedCm = *cmSlot, savedQuick = *quickSlot;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    *quickSlot = 0;
    std::vector<std::string> refCalls, myCalls;
    g_refCalls = &refCalls;
    s.st.Patch(cc::kSendChat, uistand::Jump(cc::kSendChat, reinterpret_cast<const void*>(&RecSendChat)));
    s.st.Patch(cc::kCheatCode, {0xc3});
    std::mt19937 r(0xc4a7);
    int bad = 0, cases = 0, keys = 0, sent = 0, activations = 0, refused = 0;
    for (int c = 0; c < test::Cases(640) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        Battle b;
        b.playerIds = {int32_t(r() % 8), int32_t(r() % 8)};
        b.currentActiveSide = int32_t(r() % 2);
        b.notAi = {uint8_t(r() % 2), uint8_t(r() % 2)};
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));
        combat_stand::Put32(cm.data() + 0x13300, 1);  // shown
        const bool placement = r() % 3 == 0;
        CombatWindowWorld world;
        world.texts = &s.port.db.texts;
        world.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
        world.localPlayer = *reinterpret_cast<int32_t*>(uintptr_t(scrstand::g::kLocalGamePos));
        world.bothHuman = b.notAi[0] && b.notAi[1];
        world.sendChat = [&](advmap::ChatEdit&, const char* text, int toWho) {
            myCalls.push_back("chat " + std::string(text ? text : "") + " " + std::to_string(toWho));
        };
        refCalls.clear();
        myCalls.clear();
        std::vector<uint8_t> rw(0x100, 0);
        if (uistand::g_surface.picture && h3::mod::Current().sodsp.loaded) {  // SoD_SP's panels, as in Diff_CombatWindow
            static const bool sprites = hdpicture::LoadSodSpBattleSprites();
            CHECK(sprites);
            hdpicture::ForgetSodSpBattlePanels();
            world.panels = h3::ui::SodSpPanelSet::Of(s.st.ui, b);
            world.panels.cells = false;
            world.sodSpArchive = hdpicture::SodSpArchive();
        }
        uistand::MakeImageBattleWindow(s.st.refScreen, rw.data(), uint32_t(placement));
        ref::CallThis<void>(cc::kDrawWindow, rw.data(), 1u, kAllWidgetsLow, kAllWidgetsHigh);
        ref::CallThis<void>(cc::kUpdateScreen, static_cast<void*>(s.st.refWm), 0, 0, uistand::g_surface.w, uistand::g_surface.h);
        const std::vector<uint16_t> screenBefore = s.st.myScreen;
        std::optional<WindowManager::BattleScope> battleScope;  // HD's bar goes below the 600th line
        if (uistand::g_surface.picture) battleScope.emplace(*s.st.wm);
        auto mine = std::make_unique<CombatWindow>(s.st.ui, world, placement);
        if (uistand::g_surface.Large()) s.st.myScreen = screenBefore;  // as the image's (MakeImageBattleWindow)
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        if (uistand::g_surface.picture)
            s.st.wm->UpdateFull(0, 0, uistand::g_surface.w, uistand::g_surface.h);
        else
            s.st.wm->UpdateScreen();
        std::string d = s.Compare();
        std::string what = placement ? "placement" : "control";
        std::vector<std::string> keepTexts;
        for (int step = 0; d.empty() && step < 40; ++step) {
            const int op = int(r() % 10);
            const uint32_t clock0 = uistand::g_clock + uint32_t(r() % 5000);
            uistand::g_clock = clock0;
            if (op <= 6) {
                Message m;
                m.id = kMsgKeyDown;
                m.codeX = RandomKey(r);
                if (r() % 8 == 0) m.qualifier = 1;  // shift
                uistand::RefMessage rm = uistand::ToRef(m, uint32_t(uintptr_t(rw.data())));
                const int ra = ref::CallThis<int>(cc::kBroadcast, rw.data(), static_cast<void*>(&rm));
                const uint32_t refEnd = uistand::g_clock;
                uistand::g_clock = clock0;
                const int ma = mine->BroadcastMessage(m);
                if (ra != ma) d = "key result " + std::to_string(ra) + " vs " + std::to_string(ma);
                if (d.empty() && refEnd != uistand::g_clock) d = "clock reads (keys)";
                what += " key" + std::to_string(m.codeX);
                ++keys;
                activations += m.codeX == kKeyTab;
            } else if (op == 7) {
                keepTexts.push_back(s.world.General(Between(r, 1, 600)));
                // uitest14, a stream of its own: an empty line now and then (kept: the log's line shown alone is
                // empty - showMessages' c_str of the null buffer, 0x472d39).
                static std::mt19937 emptyLine(0x472d39u);
                if (emptyLine() % 5 == 0) keepTexts.back().clear();
                const char* t = keepTexts.back().c_str();
                const bool keep = r() % 2 != 0, priority = r() % 3 == 0;
                ref::CallThis<void>(cc::kCombatMessage, rw.data(), t, uint32_t(keep), uint32_t(priority));
                uistand::g_clock = clock0;
                mine->CombatMessage(t, keep, priority);
                what += " log";
            } else if (op == 8) {
                static const int kIds[] = {kCombatSurrender, kCombatRetreat, kCombatOptions, kCombatAuto, kCombatRollover,
                                           kCombatLogUp, kCombatLogDown, kCombatSpell, kCombatWait, kCombatDefend,
                                           kCombatPlacementWait, kCombatPlacementDone, 0, 1, 2};
                const int id = kIds[r() % (sizeof kIds / sizeof kIds[0])];
                void* rwid = ref::CallThis<void*>(cc::kGetWidget, rw.data(), id);
                Widget* mw = mine->GetWidget(id);
                if (!rwid || !mw) {
                    if ((rwid != nullptr) != (mw != nullptr)) d = "widget " + std::to_string(id) + " presence";
                    continue;
                }
                ref::CallThis<void>(HoverEntry(), rw.data(), rwid);
                uistand::g_clock = clock0;
                mine->HandleWidgetHover(mw);
                what += " hover" + std::to_string(id);
            } else {
                const uint32_t update = r() % 2;
                ref::CallThis<void>(cc::kDrawWindow, rw.data(), update, kAllWidgetsLow, kAllWidgetsHigh);
                uistand::g_clock = clock0;
                mine->DrawWindow(update != 0, kAllWidgetsLow, kAllWidgetsHigh);
                what += " draw";
            }
            if (d.empty()) d = s.Compare();
            const uint8_t* edit = h3mtest::Ptr(rw.data() + 0x4c);
            if (d.empty() && edit &&
                (herotest::VcStr(edit + 0x30) != mine->chatEdit->text || edit[0x70] != mine->chatEdit->activated))
                d = "chat edit '" + herotest::VcStr(edit + 0x30) + "'/" + std::to_string(edit[0x70]) + " vs '" +
                    mine->chatEdit->text + "'/" + std::to_string(mine->chatEdit->activated);
            if (d.empty() && refCalls != myCalls)
                d = "chat calls " + std::to_string(refCalls.size()) + " vs " + std::to_string(myCalls.size()) +
                    (refCalls.empty() ? "" : " last " + refCalls.back());
        }
        sent += int(refCalls.size());
        {  // the line given back before the windows go (an active edit leaves the input's focus on a dead widget)
            Message m;
            m.id = kMsgKeyDown;
            m.codeX = kKeyEscape;
            const uint8_t* edit = h3mtest::Ptr(rw.data() + 0x4c);
            if (edit && edit[0x70]) {
                uistand::RefMessage rm = uistand::ToRef(m, uint32_t(uintptr_t(rw.data())));
                ref::CallThis<int>(cc::kBroadcast, rw.data(), static_cast<void*>(&rm));
            }
            if (mine->chatEdit->activated) mine->BroadcastMessage(m);
        }
        mine.reset();
        ref::CallThis<void>(cc::kDtor, rw.data());
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d + " after " + what);
    }
    {  // the font reference taken for g_smallFont
        const uint32_t vtable = h3mtest::U32At(static_cast<const uint8_t*>(refSmall));
        ref::CallThis<void>(h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4), refSmall);
    }
    g_refCalls = nullptr;
    *cmSlot = savedCm;
    *quickSlot = savedQuick;
    std::printf("  %d windows, %d keys (%d Tabs), %d lines sent (%d not reproduced)\n", cases, keys, activations, sent,
                refused);
    CHECK_EQ(bad, 0);
}
