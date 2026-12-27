// What HD+, HD.TE and wzx_HW change in a battle and in the system options without an option of their own
// (h3/mod/hdplus.h HdPlus; re/notes/hd_mod.md "Block C7"): the handlers whose site takes part in no whole diff test,
// called alone against ours. The rest (the artifacts, the faerie dragon, removeObstacle, the hidden flight) runs in the
// whole tests with H3_HD_OPTIONS=HdPlus=1.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/pointer_view.h"
#include "difftest/screen_stand.h"
#include "h3/adv/hero_magic.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/spell_effects.h"
#include "h3/content/ids.h"
#include "h3/mod/hdplus.h"
#include "h3/ui/screens/system_options.h"
#include "test.h"

using namespace combat_stand;

namespace {
using calltrap::Call;
using calltrap::Conv;

constexpr uint32_t kIsQuickCombat = 0x46a080, kStopAllSamples = 0x59a090, kQuickCombatWord = 0x6987cc;
constexpr uint32_t kCombatManager = 0x699420, kTurnNumber = 0x13d6c;
constexpr int32_t kElementalFirst = 0x42, kElementalLast = 0x45;
constexpr int32_t kRemoveObstacleSpell = Raw(h3::content::SpellId::RemoveObstacle);

template <class T>
T& Mem(uint32_t at) { return *reinterpret_cast<T*>(uintptr_t(at)); }
uint32_t Addr(const void* p) { return uint32_t(uintptr_t(p)); }
uint8_t* Hd() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
uint8_t* Hw() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HW_SOD.dll")); }
template <class F>
F HdAt(uint32_t rva) { return reinterpret_cast<F>(Hd() + rva); }
template <class F>
F HwAt(uint32_t rva) { return reinterpret_cast<F>(Hw() + rva); }

// A word of the image or of HD's module; put back at the end.
struct SavedWord {
    uint32_t& at;
    uint32_t was;
    explicit SavedWord(uint32_t a) : at(Mem<uint32_t>(a)), was(at) {}
    ~SavedWord() { at = was; }
};
// The options of a case; put back at the end.
struct Plus {
    h3::mod::Options saved = h3::mod::Current();
    explicit Plus(bool on) { h3::mod::Current().hd.plus = on; }
    ~Plus() { h3::mod::Current() = saved; }
};
// A HiHook stand-in: slot 0x2c gives the default function.
struct Hook {
    std::vector<void*> slots = std::vector<void*>(16, nullptr);
    void** vtable = nullptr;
    Hook(calltrap::Traps& traps, void* original) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return Addr(original); });
        vtable = slots.data();
    }
    Hook(const Hook&) = delete;
};
// A module's code page made writable for a trap in it.
struct Writable {
    void* at;
    DWORD old = 0;
    explicit Writable(void* p) : at(p) { VirtualProtect(at, 16, PAGE_EXECUTE_READWRITE, &old); }
    ~Writable() {
        DWORD unused;
        VirtualProtect(at, 16, old, &unused);
    }
};
// Records the stops of the sounds, the effects at hexes and the first sound.
class EffectView : public PointerView {
public:
    std::vector<std::string> log;
    void StopAllSamples() override { log.push_back("stop"); }
    int32_t PlaySound(const std::string& name) override { return log.push_back(name), -1; }
    bool SpellEffectAtHex(int32_t effect, int32_t hex, int32_t, bool) override {
        log.push_back("effect " + std::to_string(effect) + " at " + std::to_string(hex));
        return true;
    }
    std::string GeneralText(int32_t line) override { return "text " + std::to_string(line); }
    void Message(const std::string& text, bool, bool) override { log.push_back(text); }
    int Stops() const { return int(std::count(log.begin(), log.end(), "stop")); }
};
}  // namespace

// wzx_HW's round line (HW_SOD.dll 0x10004de0 on resetRound's combatMessage): the text of every length and round.
TEST(HdPlusBattle_RoundLine) {
    if (!Hw()) SKIP("HW_SOD.dll not loaded");
    std::vector<uint8_t> cm(kTurnNumber + 4, 0);
    SavedWord savedCm(kCombatManager);
    Mem<uint32_t>(kCombatManager) = Addr(cm.data());
    calltrap::Traps traps;
    std::string shown;
    uint32_t keep = 0, priority = 0, self = 0;
    Hook hook(traps, traps.Thunk(3, Conv::Callee, [&](const Call& c) {
        shown = reinterpret_cast<const char*>(uintptr_t(c.A(0)));
        self = c.ecx, keep = c.A(1), priority = c.A(2);
        return 0u;
    }));
    std::mt19937 r(0x475b19);
    int bad = 0, overrun = 0;
    const std::string english = "The next round of combat begins.";
    const int rounds[] = {0, 1, 8, 9, 10, 98, 99, 100, 998, 999, 12344, -1, -2, 0x7fffffff};
    const auto check = [&](const std::string& text, int32_t turn) {
        Mem<uint32_t>(kCombatManager) = Addr(cm.data());  // AttackStand below sets its own
        std::memcpy(cm.data() + kTurnNumber, &turn, 4);
        HwAt<void(__stdcall*)(void*, uint32_t, const char*, uint32_t, uint32_t)>(0x4de0)(&hook.vtable, 0x1234, text.c_str(), 1, 0);
        const std::string ours = h3::mod::RoundLine(text, turn);
        overrun += text.size() >= 29;
        if ((ours != shown || keep != 1 || priority != 0) && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "'" + text + "' round " + std::to_string(turn) + ": '" + shown + "' vs '" + ours + "'");
        return shown;
    };
    for (int turn : rounds) check(english, turn);
    std::printf("  HD shows: %s | %s | %s\n", check(english, 1).c_str(), check(english, 10).c_str(), check("Next round", 1).c_str());
    for (int k = 0; k < test::Cases(20000); ++k) {
        std::string text(r() % 60, ' ');
        for (char& ch : text) ch = char(1 + r() % 255);
        const int32_t turn = r() % 4 ? int32_t(r() % 130) : rounds[r() % std::size(rounds)];
        check(text, turn);
    }
    CHECK_EQ(bad, 0);
    CHECK(overrun > 100);
    // Ours in resetRound: the plain line without HD+, the numbered one with it.
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    int lines = 0;
    h3::Random rng;
    for (int it = 0; it < 200; ++it) {
        World w;
        RandomWorld(r, s, w);
        const bool plus = it % 2 != 0;
        Plus on(plus);
        EffectView view;
        w.b.view = &view;
        w.b.field.hidden = false;
        w.b.tacticsPhase = 0;
        const CombatContext c = s.Context(w.b.field, 0);
        if (!ResetBattleRound(w.b, c, rng)) continue;
        const std::string want = plus ? check("text 413", w.b.turnNumber) : std::string("text 413");
        CHECK(!view.log.empty() && view.log.back() == want);
        ++lines;
    }
    CHECK(lines > 50);
}

// HD.TE's three stops of the sounds: castSpell 0x01099e10, mirrorImage 0x01099db0, demonicResurrection 0x01099d50.
TEST(HdPlusBattle_SoundsStop) {
    if (!Hd()) SKIP("HD_SOD.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    hd::OriginalWith original({});
    int stops = 0, hiddenNow = 0;
    std::vector<uint32_t> args;
    // The image: how often the handler stops the sounds before the original (which gets every argument).
    const auto image = [&](uint32_t rva, uint32_t hookPointer, int count, int32_t spell, bool hidden) {
        calltrap::Traps traps;
        stops = 0, hiddenNow = hidden, args.clear();
        traps.Add(kIsQuickCombat, 0, Conv::Callee, [&](const Call&) { return uint32_t(hiddenNow); });
        traps.Add(kStopAllSamples, 1, Conv::Callee, [&](const Call& c) {
            if (c.A(0) == 0 && args.empty()) ++stops;
            return 0u;
        });
        Hook hook(traps, traps.Thunk(count, Conv::Callee, [&](const Call& c) {
            for (int k = 0; k < count; ++k) args.push_back(c.A(k));
            return 1u;
        }));
        SavedWord own(Addr(HdAt<uint8_t*>(hookPointer)));
        *HdAt<uint32_t*>(hookPointer) = Addr(&hook.vtable);
        if (count == 6)
            HdAt<void(__stdcall*)(void*, uint32_t, int32_t, int, int, int, int, int)>(rva)(&hook.vtable, 1, spell, 2, 3, 4, 5, 6);
        else
            HdAt<void(__stdcall*)(void*, uint32_t, int32_t, int)>(rva)(&hook.vtable, 1, spell, 2);
        CHECK_EQ(int(args.size()), count);
        return stops;
    };
    constexpr uint32_t kCastHook = 0x10ccfb4, kMirrorHook = 0x10ccf48, kDemonHook = 0x10ccfc4;
    std::mt19937 r(0x59a090);
    h3::Random rng;
    World w;
    RandomWorld(r, s, w);
    int elementals = 0, clones = 0;
    for (int plus = 0; plus < 2; ++plus)
        for (int hidden = 0; hidden < 2; ++hidden) {
            Plus on(plus != 0);
            for (int32_t spell = 0; spell < 81; ++spell) {
                const int want = plus ? image(0x99e10, kCastHook, 6, spell, hidden != 0) : 0;
                World ours = w;
                EffectView view;
                ours.b.view = &view;
                ours.b.field.hidden = hidden != 0;
                ours.b.currentActiveSide = 0;
                const CombatContext c = s.Context(ours.b.field, 0);
                CastSpell(ours.b, spell, 90, Caster::Creature, -1, 3, 3, {nullptr, nullptr}, c, rng);
                if (spell != kSpellClone) CHECK_EQ(view.Stops(), want);  // the clone's own stop: below
                elementals += want != 0 && spell >= kElementalFirst && spell <= kElementalLast;
            }
            for (int it = 0; it < 200; ++it) {  // mirrorImage: a clone was made, so it was entered
                World ours;
                RandomWorld(r, s, ours);
                const int32_t side = ours.b.currentActiveSide = int32_t(r() % 2);
                const StackRef target = PickStack(r, ours.b, side);
                if (target.Null()) continue;
                EffectView view;
                ours.b.view = &view;
                ours.b.field.hidden = hidden != 0;
                const int32_t before = ours.b.stackCount[size_t(side)];
                const CombatContext c = s.Context(ours.b.field, 0);
                for (int32_t k = ours.b.stackCount[size_t(side)]; k < kStacksPerSide; ++k)
                    ours.b.stacks[size_t(side)][size_t(k)].type = -1;  // free slots for the clone
                CastSpell(ours.b, kSpellClone, ours.b.At(target).position, Caster::Creature, -1, 3, 3,
                          {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr}, c, rng);
                if (ours.b.stackCount[size_t(side)] == before) continue;
                ++clones;
                CHECK_EQ(view.Stops(), plus ? image(0x99db0, kMirrorHook, 2, 0, hidden != 0) : 0);
            }
        }
    CHECK_EQ(elementals, 4);
    std::printf("  %d clones\n", clones);
    CHECK(clones > 20);

    // The pit lord's: the stop goes before Resurect.wav.
    int raised = 0;
    for (int it = 0; it < 400; ++it) {
        World ours;
        RandomWorld(r, s, ours);
        Battle& b = ours.b;
        const bool plus = r() % 2 != 0, hidden = r() % 4 == 0;
        Plus on(plus);
        const int32_t side = int32_t(r() % 2);
        const StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        BattleStack& pit = b.At(cur);
        pit.type = 0x33;
        pit.info = s.stats[0x33];
        pit.info.spellCharges = 1;
        pit.count = 20;
        const int32_t ctrl = ControllingSide(pit);
        const int32_t hex = 17 * (1 + int32_t(r() % 9)) + 1 + int32_t(r() % 15);
        const int32_t j = b.stackCount[size_t(ctrl)] > 0 ? int32_t(r() % uint32_t(b.stackCount[size_t(ctrl)])) : -1;
        if (j < 0 || (ctrl == cur.side && j == cur.index) || b.field.cellSide[size_t(hex)] >= 0) continue;
        DeadList& dl = b.dead[size_t(hex)];
        dl.count = 1;
        dl.side[0] = int8_t(ctrl);
        dl.index[0] = int8_t(j);
        dl.second[0] = -1;
        BattleStack& corpse = b.stacks[size_t(ctrl)][size_t(j)];
        for (int32_t q = 0; q < kHexCount; ++q)
            if (b.field.cellSide[size_t(q)] == ctrl && b.field.cellIndex[size_t(q)] == j)
                b.field.cellSide[size_t(q)] = b.field.cellIndex[size_t(q)] = b.field.cellSecondHex[size_t(q)] = -1;
        corpse.info.flags = (corpse.info.flags | kAlive | kStackGone) & ~uint32_t(kDoubleWide);
        corpse.position = hex;
        corpse.count = 0;
        corpse.info.hitPoints = 40;
        corpse.startCount = 20;
        b.links[size_t(ctrl)][size_t(j)] = StackLinks{};
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        b.currentActiveSide = ctrl;
        EffectView view;
        b.view = &view;
        b.field.hidden = hidden;
        const CombatContext c = s.Context(b.field, 0);
        LoopInputs in;
        in.heroes = {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        CreatureCastSpell(b, cur, hex, in, c, rng);
        const auto wav = std::find(view.log.begin(), view.log.end(), "Resurect.wav");
        if (!hidden && wav == view.log.end()) continue;  // no corpse taken
        const int want = plus ? image(0x99d50, kDemonHook, 2, 0, hidden) : 0;
        if (hidden) {
            CHECK_EQ(view.Stops(), want);
            continue;
        }
        ++raised;
        CHECK_EQ(int(std::count(view.log.begin(), wav, "stop")), want);
        CHECK_EQ(view.Stops(), want);
    }
    std::printf("  %d visible resurrections\n", raised);
    CHECK(raised > 5);
}

// HD+'s hooks in castSpell's Remove Obstacle (0x01098780 keeps the obstacle's cell, 0x010987b0 gives it to spellEffect).
TEST(HdPlusBattle_RemovedObstacleEffect) {
    if (!Hd()) SKIP("HD_SOD.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(0x5a2021);
    h3::Random rng;
    int moved = 0, runs = 0;
    for (int it = 0; it < test::Cases(2000); ++it) {
        World ours;
        RandomWorld(r, s, ours);
        Battle& b = ours.b;
        const bool plus = r() % 2 != 0;
        Plus on(plus);
        b.obstacles.assign(1 + r() % 4, {});
        std::vector<uint8_t> records(b.obstacles.size() * 0x18, 0);
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            Battle::Obstacle& o = b.obstacles[k];
            o.present = true;
            o.anchor = uint8_t(17 + r() % 150);
            o.dispelEffect = int32_t(1 + r() % 60);
            o.duration = 2;
            records[k * 0x18 + 8] = o.anchor;
        }
        const int32_t hex = int32_t(18 + r() % 14), index = int32_t(r() % b.obstacles.size());
        b.obstacleIndex.fill(-1);
        b.obstacleIndex[size_t(hex)] = index;
        const int32_t replacement = b.obstacles[size_t(index)].dispelEffect;
        // The image: the first hook at the obstacle's record, the second on the call spellEffect(effect, hex, 100, 0).
        int32_t want = hex;
        if (plus) {
            calltrap::Traps traps;
            uint32_t context[10] = {};
            context[1] = Addr(records.data());
            context[6] = uint32_t(index);
            const int goesOn = HdAt<int(__stdcall*)(void*, uint32_t*)>(0x98780)(nullptr, context);
            CHECK_EQ(goesOn, 1);
            int32_t effect = 0;
            Hook hook(traps, traps.Thunk(4, Conv::Callee, [&](const Call& c) {
                effect = c.I(0), want = c.I(1);
                CHECK_EQ(c.I(2), 100);
                CHECK_EQ(c.I(3), 0);
                return 0u;
            }));
            HdAt<void(__stdcall*)(void*, uint32_t, int32_t, int32_t, int32_t, int32_t)>(0x987b0)(&hook.vtable, 1, replacement,
                                                                                                hex, 100, 0);
            CHECK_EQ(effect, replacement);
        }
        EffectView view;
        b.view = &view;
        b.field.hidden = false;
        b.currentActiveSide = 0;
        const CombatContext c = s.Context(b.field, 0);
        CastSpell(b, kRemoveObstacleSpell, hex, Caster::Creature, -1, 3, 3, {nullptr, nullptr}, c, rng);
        const std::string line = "effect " + std::to_string(replacement) + " at " + std::to_string(want);
        if (b.obstacles[size_t(index)].present) continue;  // the cast did not come to it
        ++runs;
        moved += want != hex;
        if (view.log.empty() || view.log.back() != line)
            test::Fail(__FILE__, __LINE__, "want " + line + ", ours " + (view.log.empty() ? std::string("none") : view.log.back()));
        CHECK_EQ(b.obstacles[size_t(index)].duration, plus ? -1 : 2);
    }
    std::printf("  %d casts, %d with the effect elsewhere\n", runs, moved);
    CHECK(moved > 50);
}

// hero::getSpellLevel 0x4e52f0 on no hero, HD+'s hook (0x01089d70) kept: 2 for every spell and ground.
TEST(HdPlusBattle_SpellLevelWithoutHero) {
    if (!Hd()) SKIP("HD_SOD.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    hd::OriginalWith original({0x4e52f0});
    if (Mem<uint8_t>(0x4e52f0) != 0xe9) {
        test::Fail(__FILE__, __LINE__, "HD+'s hook is not at 0x4e52f0");  // the original would read a NULL hero
        return;
    }
    for (int32_t spell = 0; spell < int32_t(s.tables.spells->size()) && spell < 70; ++spell)
        for (int32_t terrain = -1; terrain < 12; ++terrain) {
            const int32_t image = ref::CallThis<int32_t>(0x4e52f0u, static_cast<void*>(nullptr), spell, terrain);
            Plus on(true);
            const std::optional<int32_t> ours = h3::adv::SpellExpertiseWithoutHero(spell, terrain, s.tables);
            CHECK(ours.has_value());
            if (ours) CHECK_EQ(*ours, image);
        }
    Plus off(false);
    CHECK(!h3::adv::SpellExpertiseWithoutHero(kSpellHaste, -1, s.tables).has_value());
}

// HD+'s LoHook 0x473e97 (0x01099aa0): after RS_COMBAT_END_PLACEMENT main returns 1 at once (0x473e37 with eax 1).
TEST(HdPlusBattle_EndOfPlacementEndsMain) {
    if (!Hd()) SKIP("HD_SOD.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uint32_t context[10] = {};
    CHECK_EQ(HdAt<int(__stdcall*)(void*, uint32_t*)>(0x99aa0)(nullptr, context), 0);
    CHECK_EQ(context[0], 1u);
    CHECK_EQ(context[8], 0x473e37u);
    std::mt19937 r(0x473e97);
    h3::Random rng;
    int ended[2] = {}, wentOn[2] = {};
    for (int it = 0; it < 300; ++it)
        for (int plus = 0; plus < 2; ++plus) {
            std::mt19937 same(uint32_t(it) * 77 + 5);
            World ours;
            RandomWorld(same, s, ours);
            Battle& b = ours.b;
            Plus on(plus != 0);
            const StackRef cur = PickStack(same, b);
            if (cur.Null()) continue;
            EffectView view;
            b.view = &view;
            b.field.hidden = false;
            b.tacticsPhase = 1;
            b.nextAction = 0;
            b.thisNetHasControl = false;
            b.currentMonSide = cur.side, b.currentMonIndex = cur.index;
            LoopInputs in;
            LoopNet net;
            int placements = 0, asked = 0;
            net.getRemoteData = [] { return EndPlacementPhaseMsg(); };
            net.endPlacement = [&] { return ++placements, true; };
            in.net = &net;
            in.human = [&]() -> std::optional<bool> { return ++asked, true; };
            const CombatContext c = s.Context(b.field, 0);
            const std::optional<LoopStep> step = CombatMain(b, in, c, rng, nullptr);
            if (!placements) continue;
            CHECK(step == LoopStep::Continue);
            ++(asked ? wentOn : ended)[plus];
        }
    std::printf("  main ends %d / %d, goes on %d / %d (without / with HD+)\n", ended[0], ended[1], wentOn[0], wentOn[1]);
    CHECK_EQ(ended[0], 0);
    CHECK_EQ(wentOn[1], 0);
    CHECK(wentOn[0] > 20);
    CHECK_EQ(ended[1], wentOn[0]);
}

// HD.TE's Quick Combat box (constructor 0x01099ff0, windowHandler 0x0109a050) with the callees and the ini trapped,
// against our window; wzx_HW's game::load hook (0x10004b50) and HD+'s doCombat start are its other two users.
TEST(HdPlusBattle_QuickCombatBox) {
    if (!Hd() || !Hw()) SKIP("HD_SOD.dll or HW_SOD.dll not loaded");
    using namespace h3::ui;
    using namespace h3::ui::screens;
    constexpr uint32_t kGetItem = 0x5ff5b0, kSend = 0x5fed80;
    int32_t* setting = hdopt::HdVariable("HD.QuickCombat");
    if (!setting) {
        test::Fail(__FILE__, __LINE__, "HD.QuickCombat");
        return;
    }
    CHECK_EQ(*setting, 1);  // as the stand's HD started: no ini holds the key
    const int32_t saved = *setting;
    SavedWord word(kQuickCombatWord);
    Writable begin(Hd() + 0x6f90), set(Hd() + 0x7c20), end(Hd() + 0x7130), reset(Hw() + 0x16f0);
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    const h3::mod::Options savedOptions = h3::mod::Current();
    for (int plus = 0; plus < 2; ++plus)
        for (int on = 0; on < 2; ++on)
            for (int tutorial = 0; tutorial < 2; ++tutorial) {
                std::vector<std::string> log;
                int originals = 0;
                int32_t clickReturn = 0;
                {
                    calltrap::Traps traps;
                    static uint8_t box[0x50], window[0x60];
                    static void* windowVt[16];
                    windowVt[5] = traps.Thunk(3, Conv::Callee, [&](const Call& c) {
                        char b[64];
                        std::snprintf(b, sizeof b, "draw %x %x %x", c.A(0), c.A(1), c.A(2));
                        return log.push_back(b), 0u;
                    });
                    *reinterpret_cast<void**>(window) = windowVt;
                    traps.Add(kGetItem, 1, Conv::Callee, [&](const Call& c) {
                        CHECK_EQ(c.I(0), int(SystemOptionsWindow::kQuickCombat));
                        return Addr(box);
                    });
                    traps.Add(kSend, 2, Conv::Callee, [&](const Call& c) {
                        return log.push_back("send " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1))), 1u;
                    });
                    for (uint32_t rva : {0x6f90u, 0x7130u}) traps.Add(Addr(Hd() + rva), 2, Conv::Callee, [](const Call&) { return 0u; });
                    traps.Add(Addr(Hd() + 0x7c20), 3, Conv::Callee, [&](const Call& c) {
                        return log.push_back(std::string("ini ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))) + " " +
                                             std::to_string(c.I(2))), 0u;
                    });
                    Hook ctor(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++originals, 0u; }));
                    Hook handler(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 77u; }));
                    *setting = on;
                    Mem<uint32_t>(kQuickCombatWord) = uint32_t(on ^ 1);
                    HdAt<void*(__stdcall*)(void*, void*)>(0x99ff0)(&ctor.vtable, window);
                    CHECK_EQ(originals, 1);
                    using F = int32_t(__stdcall*)(void*, void*, int32_t*);
                    int32_t msg[8] = {0x200, 13, SystemOptionsWindow::kQuickCombat};
                    clickReturn = HdAt<F>(0x9a050)(&handler.vtable, window, msg);
                    CHECK_EQ(originals, 1);
                    CHECK_EQ(*setting, on ^ 1);
                    CHECK_EQ(Mem<uint32_t>(kQuickCombatWord), uint32_t(on ^ 1));  // not the game's word
                    for (const auto& o : {std::array<int32_t, 3>{0x200, 14, SystemOptionsWindow::kQuickCombat}, {0x200, 13, 236}, {0x100, 13, 237}}) {
                        originals = 0;
                        int32_t m[8] = {o[0], o[1], o[2]};
                        CHECK_EQ(HdAt<F>(0x9a050)(&handler.vtable, window, m), 77);
                        CHECK_EQ(originals, 1);
                    }
                    // game::load: the word is 1 when the original runs, whatever it was.
                    traps.Add(Addr(Hw() + 0x16f0), 0, Conv::Callee, [](const Call&) { return 0u; });
                    uint32_t atLoad = 7;
                    Hook load(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return atLoad = Mem<uint32_t>(kQuickCombatWord), 0u; }));
                    Mem<uint32_t>(kQuickCombatWord) = 0;
                    HwAt<void(__stdcall*)(void*, uint32_t, uint32_t)>(0x4b50)(&load.vtable, 1, 2);
                    CHECK_EQ(atLoad, 1u);
                }
                *setting = saved;
                // Ours.
                h3::mod::Current() = {};
                h3::mod::Current().hd.plus = plus != 0;
                h3::mod::Current().hd.quickCombat = on != 0;
                s.Reset(uint32_t(91 + plus * 4 + on * 2 + tutorial));
                h3::game::Config config;
                std::memcpy(&config, &uistand::At<uint8_t>(kQuickCombatWord - offsetof(h3::game::Config, quickCombat)), sizeof config);
                config.quickCombat = on ^ 1;
                config.musicVolume = config.soundVolume = 5;
                config.walkSpeed[0] = config.walkSpeed[1] = 1;
                config.windowScrollSpeed = 1, config.binkVideo = 0;
                SystemOptionsWorld o;
                o.config = &config;
                o.tutorial = tutorial != 0;
                std::vector<std::string> mine;
                o.setQuickCombat = [&](bool v) {
                    h3::mod::Current().hd.quickCombat = v;
                    mine.push_back("ini HD.QuickCombat " + std::to_string(int(v)));
                };
                SystemOptionsWindow w(s.world, o);
                const auto frame = [&] {
                    return dynamic_cast<const IconWidget*>(w.GetWidget(SystemOptionsWindow::kQuickCombat))->frame;
                };
                CHECK_EQ(int(frame()), tutorial ? 0 : plus ? on : on ^ 1);  // the tutorial's box is inactive: it takes no frame
                if (!plus || tutorial) continue;  // an inactive box sends no click
                mine.insert(mine.begin(), "send 4 " + std::to_string(int(frame())));
                Message click;
                click.id = kMsgWidget, click.codeX = kEvDeselect, click.codeY = SystemOptionsWindow::kQuickCombat;
                CHECK_EQ(w.WindowHandler(click), clickReturn);
                mine.push_back("send 4 " + std::to_string(int(frame())));
                mine.push_back("draw 1 ffff0001 ffff");
                CHECK_EQ(config.quickCombat, on ^ 1);
                CHECK(!w.prefsChanged);
                std::string a, b;
                for (const std::string& l : log) a += l + "; ";
                for (const std::string& l : mine) b += l + "; ";
                if (a != b) test::Fail(__FILE__, __LINE__, "HD: " + a + " ours: " + b);
            }
    h3::mod::Current() = savedOptions;
    *setting = saved;
}
