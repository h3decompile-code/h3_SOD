// Block B1 part 2: SoD_SP's combat-screen options and loaded combat hooks on the HD stand (re/notes/hd_mod.md "Block
// B1 part 2"). SoD_SP.dll's handlers are called directly over the image's globals, on random battles written to the
// image's combat manager; ours (h3/ui/combat/sodsp_hints.h and the combat window's parts) runs on the same battle.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_options.h"
#include "difftest/hd_sodsp_combat.h"
#include "difftest/hd_stand.h"
#include "difftest/ui_stand.h"
#include "h3/combat/turn.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_hints.h"
#include "h3/ui/combat/spell_hints.h"
#include "test.h"

// The order of moves FUN_1000b380 (fastcall (int out[42], combatManager)) with its qsort over random battles.
TEST(HdCombat_SodSpMoveSequence) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(0xb380);
    Counter same;
    using Fn = void(__fastcall*)(int32_t*, void*);
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        int32_t theirs[42] = {};
        reinterpret_cast<Fn>(Dll() + kMoveOrderRva)(theirs, s.cm);
        const auto ours = h3::ui::SodSpMoveSequence(w.b);
        std::string diff;
        for (int i = 0; i < 42; ++i)
            if (theirs[i] != ours[size_t(i)])
                diff += " [" + Str(i) + "] " + Str(theirs[i]) + "/" + Str(ours[size_t(i)]);
        same.Check(diff.empty(), "it " + Str(it) + diff);
    }
    std::printf("HdCombat_SodSpMoveSequence: %d battles, %d differ\n", same.runs, same.bad);
    CHECK(same.runs > 500);
    CHECK_EQ(same.bad, 0);
}

// The hint line: the damage range (LoHook 0x493053's handler), then combatMessage's last call (HiHook 0x492e4f's).
TEST(HdCombat_SodSpHintLine) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    OptionState options;
    calltrap::Traps traps;
    std::string shown;
    int32_t args[2] = {};
    void* original = traps.Thunk(3, Conv::Callee, [&](const Call& c) {
        shown = reinterpret_cast<const char*>(uintptr_t(c.A(0)));
        args[0] = c.I(1), args[1] = c.I(2);
        return 0u;
    });
    FakeHook hook(traps, original);
    using Fn = void(__stdcall*)(void*, void*, const char*, int32_t, int32_t);
    std::mt19937 r(0xb5d0);
    Counter damage, line;
    int kills = 0, withStack = 0;
    static const char* const kLines[] = {"Attack Pikeman (5-9 damage)", "Shoot X (3 shots left, 5 damage)", "Move here",
                                         "", "a (b) c", ")", "View Ogres"};
    for (int it = 0; it < test::Cases(16000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        for (int index : {12, 13, 14, 15}) options.Set(index, r() % 2);
        options.SetMultiplayer(r() % 4 == 0);  // these two do not ask
        DllAt<int32_t>(kLowRva) = DllAt<int32_t>(kHighRva) = 0;
        h3::ui::SodSpDamage() = {};
        if (r() % 3) {
            const StackRef a = w.b.activeStack;
            int32_t low = r() % 8 ? int32_t(r() % (r() % 3 ? 200 : 40000)) : 0;
            int32_t high = low + int32_t(r() % 3 ? r() % 300 : 0);
            HookContext c;
            c.r[0] = uint32_t(high), c.r[6] = Addr32(s.Stack(a)), c.r[7] = uint32_t(low);
            const int run = CallLo(kCaptureRva, c);
            h3::ui::SodSpCaptureDamage(w.b, w.b.At(a), low, high);
            const h3::ui::SodSpDamageRange& d = h3::ui::SodSpDamage();
            damage.Check(run == 1 && int32_t(c.r[0]) == high && int32_t(c.r[7]) == low &&
                             DllAt<int32_t>(kLowRva) == d.low && DllAt<int32_t>(kHighRva) == d.high,
                         "it " + Str(it) + " range " + Str(int32_t(c.r[7])) + "-" + Str(int32_t(c.r[0])) + " / " +
                             Str(low) + "-" + Str(high));
        }
        const std::string text = kLines[r() % 7];
        shown = "<not called>";
        reinterpret_cast<Fn>(Dll() + kCombatHintRva)(&hook, nullptr, text.c_str(), 0, int32_t(it & 1));
        const std::string ours = h3::ui::SodSpCombatHint(text, w.b);
        line.Check(shown == ours && args[0] == 0 && args[1] == (it & 1) && DllAt<int32_t>(kLowRva) == 0 &&
                       h3::ui::SodSpDamage().low == 0 && h3::ui::SodSpDamage().high == 0,
                   "it " + Str(it) + " hex " + Str(w.b.lastCellIndex) + " \"" + shown + "\" / \"" + ours + "\"");
        kills += ours.find(h3::ui::SodSpTexts().kill) != std::string::npos;
        withStack += CellStack(w.b, w.b.lastCellIndex).Null() ? 0 : 1;
        if (it < 6) std::printf("  \"%s\"\n", ours.c_str());
    }
    std::printf("HdCombat_SodSpHintLine: %d ranges (%d differ), %d lines (%d differ), %d with kills, %d over a stack\n",
                damage.runs, damage.bad, line.runs, line.bad, kills, withStack);
    CHECK(kills > 100);
    CHECK_EQ(damage.bad, 0);
    CHECK_EQ(line.bad, 0);
}

// spellTargetMessage's line (LoHook 0x5a8bf9: ebp +8 the spell, +0xc the hex; g_text rewritten) and the teleport's
// destination (LoHook 0x5a8ad5: the text's argument on the stack becomes g_text).
TEST(HdCombat_SodSpSpellHint) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    OptionState options;
    std::mt19937 r(0xbbe0);
    Counter line, teleport, whole;
    int sacrifice = 0;
    h3::ui::SpellHintTexts texts;
    texts.general = [](int) { return "On %s"; };
    texts.armyName = [](int, int) { return "them"; };
    std::array<int, 81> bySpell{};
    constexpr int32_t kSacrificeSpell = 40, kRemoveObstacleSpell = 64;
    char savedText[kGTextSize];
    char* gText = reinterpret_cast<char*>(uintptr_t(kGText));
    std::memcpy(savedText, gText, kGTextSize);
    static const int32_t kSpells[] = {15, 16, 17, 18, 57, 37, 38, 39, 37, 38, 39};
    for (int it = 0; it < test::Cases(16000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        if (!w.b.field.heroes[size_t(w.b.currentActiveSide)]) continue;  // SoD_SP reads null
        for (int index : {12, 13, 14, 15}) options.Set(index, r() % 2);
        *(Dll() + kOptionBytes + 22) = 0;  // the battle queue panel's mark (block B1p)
        options.SetMultiplayer(r() % 8 == 0);
        const int32_t spell = r() % 5 ? kSpells[r() % 11] : int32_t(10 + r() % 60);
        const int32_t hex = w.b.lastCellIndex;
        const CombatContext c = s.Context(w.b.field, 2);
        std::strcpy(gText, "Cast it on them");
        uint32_t frame[4] = {0, 0, uint32_t(spell), uint32_t(hex)};
        HookContext h;
        h.r[5] = Addr32(frame);
        h.r[7] = Addr32(s.cm) + 0x1c4 + uint32_t(hex) * 0x70;  // edi: the hexcell
        const int run = CallLo(kSpellHintRva, h);
        const std::string ours = h3::ui::SodSpSpellHint("Cast it on them", w.b, spell, hex, c);
        line.Check(run == 1 && ours == gText, "it " + Str(it) + " spell " + Str(spell) + " hex " + Str(hex) + " \"" +
                                                  gText + "\" / \"" + ours + "\"");
        if (ours.size() > 15) ++bySpell[size_t(spell)];
        if (it < 6) std::printf("  \"%s\"\n", ours.c_str());

        // The whole line, by which spells reach the hook: every one but Remove Obstacle (edi is not the cell there) and
        // the teleport's destination. Sacrifice's two arms jump to the common end (0x5a8be1).
        const int32_t called = r() % 6 ? spell : kSacrificeSpell;
        const bool first = r() % 2 != 0;
        h3::mod::Current().sodsp.loaded = false;
        const auto plain = h3::ui::SpellTargetMessage(w.b, called, hex, first, false, texts, c);
        h3::mod::Current().sodsp.loaded = true;
        if (plain && called != kRemoveObstacleSpell) {
            std::strcpy(gText, plain->c_str());
            frame[2] = uint32_t(called);
            HookContext m;
            m.r[5] = Addr32(frame);
            m.r[7] = h.r[7];
            CallLo(kSpellHintRva, m);
            const auto mine = h3::ui::SpellTargetMessage(w.b, called, hex, first, false, texts, c);
            whole.Check(mine && *mine == gText, "it " + Str(it) + " spell " + Str(called) + " hex " + Str(hex) + " \"" +
                                                    gText + "\" / \"" + mine.value_or("-") + "\"");
            sacrifice += called == kSacrificeSpell && *plain != gText;
        }

        // The teleport: [esp] the text combatMessage gets.
        const char* here = "Teleport here";
        uint32_t stack[8] = {Addr32(here), 0, 0, 0, uint32_t(hex), uint32_t(hex), 0, 0};
        HookContext t;
        t.r[0] = t.r[1] = t.r[2] = Addr32(here);
        t.r[4] = Addr32(stack), t.r[5] = Addr32(frame), t.r[3] = t.r[6] = t.r[7] = uint32_t(hex);
        CallLo(kTeleportHintRva, t);
        const std::string theirs = reinterpret_cast<const char*>(uintptr_t(t.r[1]));
        const std::string oursTeleport = h3::ui::SodSpTeleportHint(here, hex);
        teleport.Check(theirs == oursTeleport, "it " + Str(it) + " \"" + theirs + "\" / \"" + oursTeleport + "\"");
    }
    std::memcpy(gText, savedText, kGTextSize);
    std::printf("HdCombat_SodSpSpellHint: %d lines (%d differ), teleport %d (%d differ); by spell:", line.runs, line.bad,
                teleport.runs, teleport.bad);
    for (size_t i = 0; i < bySpell.size(); ++i)
        if (bySpell[i]) std::printf(" %d:%d", int(i), bySpell[i]);
    std::printf("\n");
    std::printf("  %d whole lines (%d differ), %d of Sacrifice changed by the mod\n", whole.runs, whole.bad, sacrifice);
    for (int spell : {15, 16, 17, 18, 57, 37}) CHECK(bySpell[size_t(spell)] > 0);
    CHECK(sacrifice > 0);
    CHECK_EQ(whole.bad, 0);
    CHECK_EQ(line.bad, 0);
    CHECK_EQ(teleport.bad, 0);
}

namespace {

// The two sides' screens and blits after a step; empty when equal.
std::string CompareScreens(const uistand::Stand& st) {
    if (st.refBlits != st.host.blits)
        return "blits " + Str(int(st.refBlits.size())) + "/" + Str(int(st.host.blits.size()));
    for (size_t i = 0; i < st.refScreen.size() && i < st.myScreen.size(); ++i)
        if (st.refScreen[i] != st.myScreen[i])
            return "pixel " + Str(int(i % 800)) + "," + Str(int(i / 800)) + " " + Str(st.refScreen[i]) + "/" +
                   Str(st.myScreen[i]);
    if (st.refHelp != st.host.help) return "help texts";
    return {};
}
void ImageDraw(void* window) {  // heroWindow::DrawWindow, the vtable's +0x14
    const uint32_t* vtable = *reinterpret_cast<uint32_t**>(window);
    ref::CallThis<void>(ref::Addr{vtable[5], 0}, window, 1u, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
}
constexpr uint32_t kCombatManagerPtr = 0x699420, kConfigEng = 0x6987a8, kOptionsWindowPtr = 0x694fe0;

}  // namespace

// The options window with SoD_SP's ten speed marks: the image's constructor with SoD_SP's writes and its LoHook's
// handler 0x10001c10 after it, then clicks and right clicks on the marks through its handler 0x10001de0 over the
// image's; the screens, the speed and the help texts must match.
TEST(HdCombat_SodSpOptionsWindow) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({0x46e1f0, 0x46f07a});
    uistand::Session session;
    uistand::Stand& st = session.st;
    AttackStand s;
    if (!s.ok || !st.Ok()) SKIP("no game data");
    OptionState options;
    ref::CallCdecl<uint8_t>(ref::Addr{0x5b9c20, 0});  // initializeHelpText
    calltrap::Traps traps;
    FakeHook hook(traps, reinterpret_cast<void*>(uintptr_t(0x46f300)));
    using Handler = int(__stdcall*)(void*, h3::ui::Message*);
    std::mt19937 r(0x1de0);
    Counter same;
    int clicks = 0, helps = 0;
    h3::game::Config* imageConfig = &Mem<h3::game::Config>(kConfigEng);
    const h3::game::Config savedConfig = *imageConfig;
    for (int it = 0; it < test::Cases(160); ++it) {
        st.Reset(uint32_t(r()));
        World w;
        RandomWorld(r, s, w);
        w.b.playerIds = {int32_t(r() % 8), int32_t(r() % 8)};
        w.b.currentActiveSide = int32_t(r() % 2);
        WriteWorld(s, w);
        Put32(s.cm + 0x132c0, uint32_t(w.b.currentActiveSide));
        h3::game::Config cfg = savedConfig;
        cfg.musicVolume = int32_t(r() % 10), cfg.soundVolume = int32_t(r() % 10);
        cfg.combatSpeed = int32_t(r() % 10);
        cfg.combatArmyInfoLevel = int32_t(r() % 3);
        cfg.showCombatGrid = int32_t(r() % 2), cfg.combatShadeLevel = int32_t(r() % 2);
        *imageConfig = cfg;
        alignas(4) uint8_t window[0x100] = {};
        ref::CallThis<void*>(ref::Addr{0x46df00, 0}, static_cast<void*>(window));
        HookContext c;
        c.r[1] = Addr32(window);
        const int run = CallLo(0x1c10, c);
        Mem<uint32_t>(kOptionsWindowPtr) = Addr32(window);
        ImageDraw(window);
        h3::ui::CombatOptionsInputs in;
        in.config = &cfg;
        in.texts = &s.db.texts;
        in.panelPlayer = w.b.playerIds[size_t(w.b.currentActiveSide)];
        in.directSound = false;
        h3::ui::CombatOptionsWindow ours(st.ui, in);
        ours.DrawWindow(true, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
        std::string d = run == 1 ? CompareScreens(st) : "the handler's result";
        for (int step = 0; d.empty() && step < 6; ++step) {
            h3::ui::Message m;
            m.id = h3::ui::kMsgWidget;
            m.codeX = r() % 3 ? h3::ui::kEvDeselect : h3::ui::kEvRightSelect;
            m.codeY = 240 + int32_t(r() % 10);
            // The first mark's right click asks for the text of id 230 + 0x55555555: the original indexes past its table.
            if (m.codeX == h3::ui::kEvRightSelect && m.codeY == 240) continue;
            clicks += m.codeX == h3::ui::kEvDeselect;
            helps += m.codeX != h3::ui::kEvDeselect;
            h3::ui::Message mine = m;
            const int theirs = reinterpret_cast<Handler>(Dll() + 0x1de0)(&hook, &m);
            mine.window = &ours;
            const int result = h3::ui::CombatOptionsWindow::OptionsHandler(mine);
            d = CompareScreens(st);
            if (d.empty() && theirs != result) d = "result " + Str(theirs) + "/" + Str(result);
            if (d.empty() && imageConfig->combatSpeed != cfg.combatSpeed)
                d = "speed " + Str(imageConfig->combatSpeed) + "/" + Str(cfg.combatSpeed);
        }
        same.Check(d.empty(), "it " + Str(it) + " " + d);
        ref::CallThis<void>(ref::Addr{0x46f250, 0}, static_cast<void*>(window));
    }
    *imageConfig = savedConfig;
    std::printf("HdCombat_SodSpOptionsWindow: %d windows, %d clicks, %d helps, %d differ\n", same.runs, clicks, helps,
                same.bad);
    CHECK(clicks > 20);
    CHECK_EQ(same.bad, 0);
}

// The creature panels with the spells' rounds (LoHooks 0x46d12b, 0x46d4cb, 0x46d9f0): the image's combat window with
// the three hooks kept, the panels updated over random stacks, single player and hot seat.
TEST(HdCombat_SodSpDurations) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({0x46d12b, 0x46d4cb, 0x46d9f0});
    uistand::Session session;
    uistand::Stand& st = session.st;
    AttackStand s;
    if (!s.ok || !st.Ok()) SKIP("no game data");
    OptionState options;
    void* const smallFont = uistand::Stand::RefGetFont("smalfont.fnt");
    st.SetGlobal(0x698a58, Addr32(smallFont));  // g_smallFont
    std::mt19937 r(0x2490);
    Counter same;
    int shown = 0, texts = 0;
    char* gText = reinterpret_cast<char*>(uintptr_t(kGText));
    for (int it = 0; it < test::Cases(160); ++it) {
        st.Reset(uint32_t(r()));
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        const bool multiplayer = r() % 4 == 0;
        options.SetMultiplayer(multiplayer);
        Battle& b = w.b;
        b.playerIds = {int32_t(r() % 8), int32_t(r() % 8)};
        for (int side = 0; side < 2; ++side) {
            BattleStack& x = b.stacks[size_t(side)][0];
            x.morale = int32_t(r() % 7) - 3, x.luck = int32_t(r() % 7) - 3;
            x.spellQueue.clear();
            static const int32_t kTimed[] = {27, 29, 41, 43, 44, 46, 47, 53, 54, 56, 58, 62, 72, 74};
            for (int k = int(r() % 5); k > 0; --k) {
                x.spellQueue.push_back(kTimed[r() % 14]);
                x.spellDuration[x.spellQueue.back()] = int32_t(r() % 3 ? 1 + r() % 12 : r() % 200);
            }
        }
        WriteWorld(s, w);
        for (int side = 0; side < 2; ++side) {
            uint8_t* e = static_cast<uint8_t*>(static_cast<void*>(s.Stack(side, 0)));
            std::memset(e + kSpellQueueOffset, 0, kSpellQueueSize);
            for (int32_t id : b.stacks[size_t(side)][0].spellQueue)
                ref::CallThis<void>(ref::Addr{0x43c810, 0}, static_cast<void*>(e + kSpellQueueOffset), &id);
        }
        h3::ui::CombatWindowWorld world;
        world.texts = &s.db.texts;
        world.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
        world.localPlayer = Mem<int32_t>(0x6995a4);
        world.bothHuman = b.notAi[0] && b.notAi[1];
        alignas(4) uint8_t window[0x100] = {};
        ref::CallThis<void*>(ref::Addr{0x471d20, 0}, static_cast<void*>(window), 0u);
        h3::ui::CombatWindow ours(st.ui, world, false);
        std::string d;
        for (int panel = 0; d.empty() && panel < 4; ++panel) {
            const int side = int(r() % 2);
            const auto v = h3::ui::CreaturePanelValuesOf(b, StackRef{int8_t(side), 0}, -1, world.localPlayer,
                                                         s.Context(b.field, 2));
            if (!v) continue;
            uint8_t* image = Mem<uint8_t*>(Addr32(window) + 0x7c + 4 * uint32_t(panel));
            ref::CallThis<void>(ref::Addr{0x46d780, 0}, static_cast<void*>(image), static_cast<void*>(s.Stack(side, 0)),
                                static_cast<void*>(nullptr));
            const std::string left = gText;
            ref::CallThis<void>(ref::Addr{0x46da50, 0}, static_cast<void*>(image));
            ours.creaturePanels[panel]->Update(*v);
            ours.creaturePanels[panel]->Show();
            ++shown;
            texts += !ours.creaturePanels[panel]->durationText.empty();
            d = CompareScreens(st);
            if (d.empty() && !multiplayer && left != ours.creaturePanels[panel]->durationText)
                d = "g_text \"" + left + "\" / \"" + ours.creaturePanels[panel]->durationText + "\"";
            if (!d.empty()) d = "panel " + Str(panel) + " " + d;
        }
        same.Check(d.empty(), "it " + Str(it) + (multiplayer ? " mp " : " ") + d);
        ref::CallThis<void>(ref::Addr{0x472440, 0}, static_cast<void*>(window));
    }
    // Released (vtable slot 1), or the image keeps this font for the later tests that read HD's own smalfont.fnt.
    ref::CallThis<void>((*static_cast<uint32_t**>(smallFont))[1], smallFont);
    std::printf("HdCombat_SodSpDurations: %d windows, %d panels, %d with a last duration, %d differ\n", same.runs, shown,
                texts, same.bad);
    CHECK(texts > 10);
    CHECK_EQ(same.bad, 0);
}

// The results window with RealKills (LoHook 0x4708f7) and the counts past 9999 (0x470d82): the image's constructor with
// both hooks kept, over stacks with clones and summoned ones, in both states, single player and hot seat.
TEST(HdCombat_SodSpResults) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({0x4708f7, 0x470d82});
    uistand::Session session;
    uistand::Stand& st = session.st;
    AttackStand s;
    if (!s.ok || !st.Ok()) SKIP("no game data");
    OptionState options;
    // The window's video is the host's: videoOpen (ENG 0x597870, fastcall, six arguments on the stack) and videoClose.
    st.Patch(0x597870, {0xc2, 0x18, 0x00});
    st.Patch(uistand::ImageAddress(0x5975f0), {0xc3});
    std::mt19937 r(0xafa0);
    Counter same;
    int skipped = 0, thousands = 0;
    for (int it = 0; it < test::Cases(200); ++it) {
        st.Reset(uint32_t(r()));
        const bool realKills = r() % 3 != 0, multiplayer = r() % 4 == 0;
        options.Set(hdopt::kRealKills, realKills);
        options.SetMultiplayer(multiplayer);
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        for (int side = 0; side < 2; ++side) {
            const int n = 1 + int(r() % 20);
            b.stackCount[size_t(side)] = n;
            for (int i = 0; i < 20; ++i) {
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                x.side = side;
                x.type = i < n ? int32_t(r() % 9) * 14 + int32_t(r() % 3) : -1;
                x.startCount = int32_t(r() % (r() % 4 ? 300 : 30000)) + 1;
                x.count = r() % 3 ? 0 : int32_t(r() % uint32_t(x.startCount));
                if (x.type >= 0) x.info = s.stats[size_t(x.type)];
                x.info.flags &= ~0xc00000u;
                if (r() % 4 == 0) x.info.flags |= r() % 2 ? 0x800000u : 0x400000u;
                if (x.type < 0) continue;
                skipped += realKills && !multiplayer && (x.info.flags & 0xc00000u) && x.startCount > x.count;
                thousands += x.startCount - x.count > 9999;
            }
        }
        WriteWorld(s, w);
        h3::ui::CombatResultsInputs in;
        in.winningSide = int32_t(r() % 2);
        in.mySide = in.winningSide;
        in.experience = int32_t(r() % 20000);
        in.localPlayer = Mem<int32_t>(0x6995a4);
        in.battle = &b;
        in.db = &s.db;
        in.tables = &s.tables;
        h3::ui::CombatResultsWindow ours(st.ui, in);
        if (ours.refused) continue;
        alignas(4) uint8_t window[0x100] = {};
        ref::CallThis<void*>(ref::Addr{0x46fe20, 0}, static_cast<void*>(window), static_cast<void*>(nullptr),
                             static_cast<void*>(nullptr), in.mySide, in.winningSide, 0u, in.experience);
        ImageDraw(window);
        ours.DrawWindow(true, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
        const std::string d = CompareScreens(st);
        same.Check(d.empty(), "it " + Str(it) + (realKills ? " RealKills" : "") + (multiplayer ? " mp " : " ") + d);
        ref::CallThis<void>(ref::Addr{0x4715c0, 0}, static_cast<void*>(window));
    }
    std::printf("HdCombat_SodSpResults: %d windows (%d losses left out, %d past 9999), %d differ\n", same.runs, skipped,
                thousands, same.bad);
    CHECK(skipped > 20);
    CHECK_EQ(same.bad, 0);
}

// CombatRMBTextbox (HiHook 0x476445, stdcall (hook, combatManager, army, quick)): the quick flag the original gets.
TEST(HdCombat_SodSpRmbTextbox) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    OptionState options;
    calltrap::Traps traps;
    uint32_t quick = 99;
    void* original = traps.Thunk(2, Conv::Callee, [&](const Call& c) {
        quick = c.A(1);
        return 0u;
    });
    FakeHook hook(traps, original);
    using Fn = void(__stdcall*)(void*, void*, void*, uint32_t);
    std::mt19937 r(0xa980);
    Counter same;
    int open = 0;
    for (int it = 0; it < test::Cases(2000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        const bool on = r() % 4 != 0;
        options.Set(hdopt::kCombatRmbTextbox, on);
        options.SetMultiplayer(r() % 4 == 0);
        w.b.localHuman = {uint8_t(r() % 2), uint8_t(r() % 2)};
        s.cm[0x54a6] = w.b.localHuman[0], s.cm[0x54a7] = w.b.localHuman[1];
        const StackRef t = PickStack(r, w.b);
        if (t.Null()) continue;
        quick = 99;
        reinterpret_cast<Fn>(Dll() + 0xa980)(&hook, s.cm, s.Stack(t), 1);
        const bool ours = h3::ui::SodSpQuickView(w.b, t);
        same.Check(quick == uint32_t(ours), "it " + Str(it) + " " + Str(int(quick)) + "/" + Str(int(ours)));
        open += !ours;
    }
    std::printf("HdCombat_SodSpRmbTextbox: %d right clicks (%d stay open), %d differ\n", same.runs, open, same.bad);
    CHECK(open > 100);
    CHECK_EQ(same.bad, 0);
}
