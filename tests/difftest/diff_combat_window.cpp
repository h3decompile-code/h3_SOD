// Diff tests of the combat window (h3/ui/combat/combat_window) on the screens' stand: the image's TCombatWindow and
// ours over a combat manager holding the window's inputs (the players, the current side, the sides' human flags, a
// stack for the creature panels).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_picture.h"
#include "difftest/screen_stand.h"
#include "difftest/superrus_rows.h"
#include "h3/combat/battle.h"
#include "h3/combat/damage.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "test.h"

using namespace h3::ui;
using h3::combat::Battle;
using h3::combat::BattleStack;
using h3::combat::StackRef;

namespace {

namespace cw {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x4721d0, kDtor = 0x472900, kDrawWindow = 0x4732f0, kCombatMessage = 0x472e90;
constexpr uistand::GogAddr kScroll = 0x472db0, kClearMessages = 0x472bf0, kHover = 0x472b80, kEndPlacement = 0x4731f0;
constexpr uistand::GogAddr kGetWidget = 0x5feff0, kUpdateScreen = 0x602bd0;
constexpr uistand::GogAddr kBarDisable = 0x46bf90, kPlacementDisable = 0x46c290;
constexpr uistand::GogAddr kCreatureUpdate = 0x46dc30, kCreatureShow = 0x46df00, kCreatureUnShow = 0x46df80;
}  // namespace cw

constexpr uint32_t kCmSize = 0x140ec;

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// The texts the log shows: genrltxt lines, some joined by '\n' (two lines or one that wraps).
std::string LogText(std::mt19937& r, const scrstand::Screens& s) {
    const char* a = s.world.General(Between(r, 1, 600));
    if (r() % 3) return a;
    std::string t = a;
    t += '\n';
    t += s.world.General(Between(r, 1, 600));
    return t;
}

// handleWidgetHover; in the whole-picture runs as the window's table has it (0x63d538 ENG): HD's hint line stands there.
uint32_t HoverEntry() {
    constexpr uint32_t kSlot = 0x63d538;
    return uistand::g_surface.picture ? *reinterpret_cast<const uint32_t*>(uintptr_t(kSlot)) : uint32_t(cw::kHover);
}

}  // namespace

// The combat window: built with the control bar or the tactics placement bar (the panel colours of the current side's
// player or the local player, the auto combat button dimmed when both sides are human), drawn, then random steps —
// log lines (kept, passing, urgent, split in two), scrolling, clearing after three seconds, hovering over the widgets,
// the creature panels updated over random stacks, shown and hidden, the bar's buttons disabled, the end of the
// placement; the screens, the blits and the log's state must match after every step.
TEST(Diff_CombatWindow) {
    const bool tracing = std::getenv("H3_SCREEN_TRACE") != nullptr;
    auto trace = [&](const char* what, int n) {
        if (tracing) {
            std::fprintf(stderr, "  [trace] %s %d\n", what, n);
            std::fflush(stderr);
        }
    };
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // The image's creature table for our stacks' stats.
    const uint8_t* ct = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{0x6747b0, 0}))));
    std::vector<h3::combat::CreatureStats> stats(h3::game::kCreatureCount);
    for (int i = 0; i < h3::game::kCreatureCount; ++i)
        h3::combat::StatsFromBytes(ct + size_t(i) * h3::combat::kCreatureStatsSize, stats[size_t(i)]);
    cacheguard::Guard guard(s.st.cache);
    // g_smallFont (combatMessage measures a split line with it; set at startup in the game).
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    s.st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(refSmall)));
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{0x699420, 0}));
    uint32_t* quickSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{0x6987cc, 0}));
    const uint32_t savedCm = *cmSlot, savedQuick = *quickSlot;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    *quickSlot = 0;
    std::mt19937 r(0xb47713);
    int bad = 0, cases = 0, steps = 0, refused = 0;
    for (int c = 0; c < test::Cases(120) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        // The combat manager's inputs.
        Battle b;
        h3::combat::SetupAdjacency(b);
        b.field.cellSide.fill(-1);
        b.field.cellIndex.fill(-1);
        b.field.cellSecondHex.fill(-1);
        b.field.hidden = false;
        b.playerIds = {int32_t(r() % 9) - 1, int32_t(r() % 9) - 1};
        b.currentActiveSide = int32_t(r() % 2);
        b.notAi = {uint8_t(r() % 3 == 0), uint8_t(r() % 3 == 0)};
        b.stackCount = {1, 1};
        for (int side = 0; side < 2; ++side) {
            BattleStack& x = b.stacks[size_t(side)][0];
            x.type = scrstand::RealCreature(s.port, int(r() % 145));
            x.info = stats[size_t(x.type)];
            x.count = Between(r, 1, 3000);
            x.side = side;
            x.position = -1;
            x.morale = Between(r, -5, 5);
            x.luck = Between(r, -5, 5);
            x.previousCount = r() % 4 ? -1 : Between(r, 0, 99);
            x.info.shots = int32_t(r() % 3);
            if (r() % 3) x.bloodlust = Between(r, 0, 6), x.spellDuration[43] = 1;
            if (r() % 4) x.precision = Between(r, 0, 6), x.spellDuration[44] = 1;
            for (int k = int(r() % 5); k > 0; --k) x.spellQueue.push_back(int32_t(r() % 81));
        }
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));
        for (int side = 0; side < 2; ++side) {  // the stacks' spell deques
            uint8_t* e = cm.data() + h3::combat::kStacksOffset + size_t(side) * 21 * h3::combat::kBattleStackSize;
            std::memset(e + h3::combat::kSpellQueueOffset, 0, h3::combat::kSpellQueueSize);
            for (int32_t id : b.stacks[size_t(side)][0].spellQueue)
                ref::CallThis<void>(ref::Addr{0x43c810, 0}, static_cast<void*>(e + h3::combat::kSpellQueueOffset), &id);
        }
        combat_stand::Put32(cm.data() + 0x13300, 1);  // shown
        const bool placement = r() % 3 == 0;

        CombatWindowWorld world;
        world.texts = &s.port.db.texts;
        world.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
        world.localPlayer = *reinterpret_cast<int32_t*>(uintptr_t(scrstand::g::kLocalGamePos));
        world.bothHuman = b.notAi[0] && b.notAi[1];
        if (uistand::g_surface.picture && h3::mod::Current().sodsp.loaded) {
            // SoD_SP's panels beside the field as they are before a battle opens: the backgrounds. No battle runs here, so
            // there is no order of moves; HdPicture_Combat and HdPicture_CombatInput compare the filled ones.
            static const bool sprites = hdpicture::LoadSodSpBattleSprites();
            CHECK(sprites);
            hdpicture::ForgetSodSpBattlePanels();
            world.panels = h3::ui::SodSpPanelSet::Of(s.st.ui, b);
            world.panels.cells = false;
            world.sodSpArchive = hdpicture::SodSpArchive();
        }

        std::vector<uint8_t> rw(0x100, 0);
        trace("refctor", c);
        uistand::MakeImageBattleWindow(s.st.refScreen, rw.data(), uint32_t(placement));
        ref::CallThis<void>(cw::kDrawWindow, rw.data(), 1u, kAllWidgetsLow, kAllWidgetsHigh);
        trace("refdraw", c);
        ref::CallThis<void>(cw::kUpdateScreen, static_cast<void*>(s.st.refWm), 0, 0, uistand::g_surface.w, uistand::g_surface.h);
        const std::vector<uint16_t> screenBefore = s.st.myScreen;
        // HD's bar goes below the 600th line; the surface of a battle has the lines for it.
        std::optional<WindowManager::BattleScope> battleScope;
        if (uistand::g_surface.picture) battleScope.emplace(*s.st.wm);
        auto mine = std::make_unique<CombatWindow>(s.st.ui, world, placement);
        if (uistand::g_surface.Large()) s.st.myScreen = screenBefore;  // as the image's (MakeImageBattleWindow)
        trace("myctor", c);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        trace("mydraw", c);
        if (uistand::g_surface.picture)
            s.st.wm->UpdateFull(0, 0, uistand::g_surface.w, uistand::g_surface.h);
        else
            s.st.wm->UpdateScreen();
        std::string d = s.Compare();
        std::string what = placement ? "placement" : "control";
        bool placed = placement;
        std::vector<std::string> keepTexts;  // alive while the image's log holds copies (it copies them)
        for (int step = 0; d.empty() && step < 14; ++step) {
            const int op = int(r() % 8);
            trace("op", op);
            const uint32_t clock0 = uistand::g_clock + uint32_t(r() % 5000);
            uint32_t clockRef = 0;
            auto both = [&](auto ref, auto my) {
                uistand::g_clock = clock0;
                ref();
                clockRef = uistand::g_clock;
                uistand::g_clock = clock0;
                my();
                if (clockRef != uistand::g_clock) d = "clock reads differ";
            };
            if (op <= 1) {
                keepTexts.push_back(LogText(r, s));
                const char* t = keepTexts.back().c_str();
                const bool keep = r() % 3 != 0, priority = r() % 3 == 0;
                if (tracing) std::fprintf(stderr, "    message keep %d priority %d len %d\n", keep, priority, int(std::strlen(t)));
                both([&] { ref::CallThis<void>(cw::kCombatMessage, rw.data(), t, uint32_t(keep), uint32_t(priority)); },
                     [&] {
                         trace("mine", 0);
                         mine->CombatMessage(t, keep, priority);
                     });
                what += keep ? " log" : " hint";
            } else if (op == 2) {
                const int32_t delta = r() % 2 ? 1 : -1;
                both([&] { ref::CallThis<void>(cw::kScroll, rw.data(), delta); }, [&] { mine->ScrollRollover(delta); });
                what += " scroll";
            } else if (op == 3) {
                both([&] { ref::CallThis<void>(cw::kClearMessages, rw.data()); }, [&] { mine->ClearCombatMessages(); });
                what += " clear";
            } else if (op == 4) {
                static const int kIds[] = {kCombatSurrender, kCombatRetreat, kCombatOptions, kCombatAuto, kCombatRollover,
                                           kCombatLogUp, kCombatLogDown, kCombatSpell, kCombatWait, kCombatDefend,
                                           kCombatPlacementWait, kCombatPlacementDone, 0, 1, 2};
                const int id = kIds[r() % (sizeof kIds / sizeof kIds[0])];
                void* rwid = ref::CallThis<void*>(cw::kGetWidget, rw.data(), id);
                Widget* mw = mine->GetWidget(id);
                if (!rwid || !mw) {
                    if ((rwid != nullptr) != (mw != nullptr)) d = "widget " + std::to_string(id) + " presence";
                    continue;
                }
                both([&] { ref::CallThis<void>(HoverEntry(), rw.data(), rwid); }, [&] { mine->HandleWidgetHover(mw); });
                what += " hover" + std::to_string(id);
            } else if (op == 5) {
                const int panel = int(r() % 4);
                const int side = int(r() % 2);
                uint8_t* refPanel = reinterpret_cast<uint8_t*>(uintptr_t(U32At(rw.data() + 0x7c + 4 * panel)));
                const uint8_t* refStack = cm.data() + h3::combat::kStacksOffset + size_t(side) * 21 * h3::combat::kBattleStackSize;
                if (r() % 4 == 0) {
                    both([&] { ref::CallThis<void>(cw::kCreatureUnShow, refPanel); },
                         [&] { mine->creaturePanels[panel]->UnShow(); });
                    what += " unshow";
                    continue;
                }
                // Our values from the battle's logic.
                h3::combat::CombatContext ctx;
                ctx.field = &b.field;
                ctx.tables = &s.port.heroTables;
                ctx.creatures = &stats;
                ctx.spells = &s.port.db.spells;
                ctx.constants = &s.port.combatConstants;
                ctx.attack = &s.port.attackConstants;
                ctx.mapKind = 2;
                const std::optional<CreaturePanelValues> v =
                    CreaturePanelValuesOf(b, StackRef{int8_t(side), 0}, -1, world.localPlayer, ctx);
                if (!v) {
                    ++refused;
                    d = "refused";
                    break;
                }
                both(
                    [&] {
                        ref::CallThis<void>(cw::kCreatureUpdate, refPanel, refStack, nullptr);
                        ref::CallThis<void>(cw::kCreatureShow, refPanel);
                    },
                    [&] {
                        mine->creaturePanels[panel]->Update(*v);
                        mine->creaturePanels[panel]->Show();
                    });
                what += " panel" + std::to_string(panel);
            } else if (op == 6) {
                if (placed) {
                    both([&] { ref::CallThis<void>(cw::kEndPlacement, rw.data()); }, [&] { mine->EndPlacementPhase(); });
                    placed = false;
                    what += " endPlacement";
                }
            } else {
                if (r() % 3) continue;
                void* bar = reinterpret_cast<void*>(uintptr_t(U32At(rw.data() + 0x70)));
                both([&] { ref::CallThis<void>(placed ? cw::kPlacementDisable : cw::kBarDisable, bar); },
                     [&] { mine->bar->DisableAllButtons(); });
                what += " disable";
            }
            ++steps;
            if (d.empty()) d = s.Compare();
            if (d.empty()) {
                const int32_t count = int32_t(U32At(rw.data() + 0x64)), start = int32_t(U32At(rw.data() + 0x68));
                const uint32_t first = U32At(rw.data() + 0x58), last = U32At(rw.data() + 0x5c);
                const size_t n = (last - first) / 4;
                if (count != mine->messageCount || start != mine->messageStart || n != mine->messages.size() ||
                    U32At(rw.data() + 0x6c) != mine->messageTime)
                    d = "log state " + std::to_string(count) + "/" + std::to_string(start) + "/" + std::to_string(n) +
                        " vs " + std::to_string(mine->messageCount) + "/" + std::to_string(mine->messageStart) + "/" +
                        std::to_string(mine->messages.size());
            }
        }
        mine.reset();
        trace("reset", c);
        ref::CallThis<void>(cw::kDtor, rw.data());
        ++cases;
        if (s.Refused() || d == "refused") {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d + " after " + what);
    }
    {  // the font reference taken for g_smallFont
        const uint32_t vtable = U32At(static_cast<const uint8_t*>(refSmall));
        ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4), refSmall);
    }
    *cmSlot = savedCm;
    *quickSlot = savedQuick;
    std::printf("  %d windows, %d steps (%d not reproduced)\n", cases, steps, refused);
    CHECK_EQ(bad, 0);
}

// The same with the numbers of the Russian MegaPack's SUPER_RUS.DLL in the image: the side panels of the battle.
TEST(Diff_MegaPackCombatWindow) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    superrus::SuperRusScope pack;
    CHECK(pack.Ok());
    test_fn_Diff_CombatWindow();
}
