// Diff test of the combat results window (h3/ui/combat/combat_results) on the screens' stand: the image's
// TCombatResultsWindow and ours over a combat manager holding random stacks (casualties, the strongest stack of a side
// without a hero), random heroes or none, the retreat and surrender globals, every mySide / winningSide pairing, siege
// or not; the window is opened and run modally to its OK (the Escape hotkey) with combatResultsWindowHandler on both
// sides. The screens, the blits, the video calls, g_combatResult and the dialog's return must match.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>

#include <windows.h>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/screen_stand.h"
#include "h3/combat/battle.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/combat/combat_results.h"
#include "test.h"

using namespace h3::ui;
using h3::combat::Battle;
using h3::combat::BattleStack;

namespace combatreplay {
// The HD stand's run of the window with HD's replay of a battle: HD's part of the constructor after the original's, on the
// image's window. Null: the window alone.
void (*afterConstructor)(void* window) = nullptr;
std::string question;
}  // namespace combatreplay

namespace {

namespace crw {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x4702d0, kDtor = 0x471a70, kHandler = 0x471b90, kCombatResult = 0x695014;
constexpr uistand::GogAddr kVideoDrawCurrentFrame = 0x597740;
}  // namespace crw
constexpr uint32_t kEngCombatManager = 0x699420, kEngRetreated = 0x6985f3, kEngSurrendered = 0x697794,
                   kEngDialogDeadline = 0x6977d4;
constexpr uint32_t kCmSize = 0x140ec;
constexpr size_t kHeroBytes = 0x492;

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// H3_DEBUG_VEH set: each exception's code, address and the image return addresses on the stack go to stderr.
LONG CALLBACK ResultsVeh(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "exception %08lx at %p:", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    for (int k = 0; k < 96; ++k)
        if (sp[k] >= 0x401000 && sp[k] < 0x640000) std::fprintf(stderr, " [%d]%08x", k, sp[k]);
    std::fprintf(stderr, "\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

void PostOptionGestures(std::mt19937& r, scrstand::Screens& s, const h3::ui::Window& w, int gestures);

}  // namespace

TEST(Diff_CombatResultsWindow) {
    const bool tracing = std::getenv("H3_SCREEN_TRACE") != nullptr;
    auto trace = [&](const char* what, int n) {
        if (tracing) {
            std::fprintf(stderr, "  [trace] %s %d\n", what, n);
            std::fflush(stderr);
        }
    };
    static const bool veh = std::getenv("H3_DEBUG_VEH") && AddVectoredExceptionHandler(1, ResultsVeh);
    (void)veh;
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const uint8_t* ct =
        reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{0x6747b0, 0}))));
    std::vector<h3::combat::CreatureStats> stats(h3::game::kCreatureCount);
    for (int i = 0; i < h3::game::kCreatureCount; ++i)
        h3::combat::StatsFromBytes(ct + size_t(i) * h3::combat::kCreatureStatsSize, stats[size_t(i)]);
    cacheguard::Guard guard(s.st.cache);
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngCombatManager, 0}));
    uint8_t* retreatedG = reinterpret_cast<uint8_t*>(uintptr_t(ref::Addr{kEngRetreated, 0}));
    uint8_t* surrenderedG = reinterpret_cast<uint8_t*>(uintptr_t(ref::Addr{kEngSurrendered, 0}));
    uint32_t* deadlineG = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngDialogDeadline, 0}));
    int32_t* resultG = reinterpret_cast<int32_t*>(uintptr_t(crw::kCombatResult));
    const uint32_t savedCm = *cmSlot;
    const uint8_t savedRetreated = *retreatedG, savedSurrendered = *surrenderedG;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    s.UseHandlers(crw::kHandler, CombatResultsWindow::ResultsHandler);
    s.st.Patch(crw::kVideoDrawCurrentFrame, {0xC3});  // no video plays on the stand (the port's host draws nothing)
    std::mt19937 r(0x7e5017);
    int bad = 0, cases = 0, refused = 0, deadlines = 0;
    int results[6] = {};
    for (int c = 0; c < test::Cases(160) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        const int local = int(r() % 8);
        s.SetPlayers(local, local, local);
        Battle b;
        h3::combat::SetupAdjacency(b);
        b.field.cellSide.fill(-1);
        b.field.cellIndex.fill(-1);
        b.field.cellSecondHex.fill(-1);
        for (int side = 0; side < 2; ++side) {
            const int n = r() % 6 == 0 ? 0 : Between(r, 1, 20);
            b.stackCount[size_t(side)] = n;
            const int pool = r() % 3 == 0 ? 3 : 12;  // a few repeated types (merged casualties) or many
            int types[12];
            for (int& t : types) t = r() % 25 == 0 ? 149 : scrstand::RealCreature(s.port, int(r() % 145));
            for (int i = 0; i < 20; ++i) {
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                x.side = side;
                x.position = -1;
                if (i >= n || r() % 7 == 0) {
                    x.type = -1;
                    continue;
                }
                x.type = types[r() % uint32_t(pool)];
                x.info = stats[size_t(x.type)];
                if (r() % 8 == 0) x.info.aiValue = 0;
                x.startCount = Between(r, 1, 3000);
                const int k = int(r() % 4);
                x.count = k == 0 ? x.startCount : k == 1 ? 0 : Between(r, 0, x.startCount);
                if (r() % 20 == 0) x.count = x.startCount + Between(r, 1, 50);  // resurrected beyond the start
                // An arrow tower is never killed (cprsmall.def has no frame for it: the image would draw a garbage
                // frame); it only counts for the strongest stack's name.
                if (x.type == 149) x.count = x.startCount;
            }
        }
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));

        // The heroes: records holding the name and the portrait, or none.
        std::vector<uint8_t> refHeroes[2];
        h3::game::HeroState heroes[2];
        const h3::game::HeroState* hp[2] = {};
        for (int side = 0; side < 2; ++side) {
            if (r() % 4 == 0) continue;
            h3::game::HeroState& h = heroes[side];
            const h3::game::HeroState& from = s.game.heroes[r() % s.game.heroes.size()];
            std::memcpy(h.name, from.name, sizeof h.name);
            // A picture past akHeroTraits' 163 rows now and then (a hacked map or save's byte, QR1-T1).
            h.picture = uint8_t(r() % 5 == 0 ? Between(r, 156, 255) : int(r() % s.port.db.heroes.size()));
            refHeroes[side].assign(kHeroBytes, 0);
            std::memcpy(refHeroes[side].data() + 0x23, h.name, sizeof h.name);
            refHeroes[side][0x34] = h.picture;
            hp[side] = &h;
        }
        CombatResultsInputs in;
        in.attacker = hp[0];
        in.defender = hp[1];
        in.winningSide = Between(r, -1, 1);
        in.mySide = r() % 2 ? in.winningSide : (in.winningSide == -1 ? 2 : 1 - in.winningSide);
        if (r() % 6 == 0) in.mySide = Between(r, 0, 2);
        in.isSiege = r() % 3 == 0;
        in.experience = r() % 4 ? Between(r, 0, 20000) : 0;
        in.surrendered = r() % 4 == 0;
        in.retreated = r() % 4 == 0;
        in.localPlayer = local;
        in.battle = &b;
        in.db = &s.port.db;
        in.videoOpen = [&s](int32_t id) { s.host.VideoOpen(id, 272, 89, 0, 0, 1, 1, 1); };
        in.videoClose = [&s] { s.host.VideoClose(); };
        *retreatedG = uint8_t(in.retreated);
        *surrenderedG = uint8_t(in.surrendered);
        *deadlineG = 0;
        *resultG = -1;

        // A portrait past the table other than a 0 name (the original faults reading it, or draws default.pcx past
        // its buffer): ours refuses, the image is not built.
        bool portraitFault = false;
        for (const h3::game::HeroState* h : hp)
            if (h && h->picture >= s.port.db.heroPortraits.size() &&
                h3::game::HeroPortraitAt(s.port.db, h->picture, true).kind != h3::game::PortraitKind::Null)
                portraitFault = true;
        if (portraitFault) {
            ++refused;
            ++cases;
            continue;
        }
        std::vector<uint8_t> rw(0x100, 0);
        trace("refctor", c);
        ref::CallThis<void*>(crw::kCtor, rw.data(), hp[0] ? static_cast<void*>(refHeroes[0].data()) : nullptr,
                             hp[1] ? static_cast<void*>(refHeroes[1].data()) : nullptr, in.mySide, in.winningSide,
                             uint32_t(in.isSiege), in.experience);
        if (combatreplay::afterConstructor) {
            combatreplay::afterConstructor(rw.data());
            in.replayQuestion = combatreplay::question;
        }
        const int32_t refResult = *resultG;
        trace("myctor", c);
        auto mine = std::make_unique<CombatResultsWindow>(s.st.ui, in);
        trace("run", c);
        std::string d;
        if (mine->refused) {
            ++refused;
        } else {
            if (refResult != mine->combatResult)
                d = "g_combatResult " + std::to_string(refResult) + " vs " + std::to_string(mine->combatResult);
            // doModal: the window opened, drawn, run until OK - in half of the windows after hovers, clicks, right
            // clicks (combatResultsWindowHandler's help popups) and keys, from their own stream.
            std::mt19937 rg(uint32_t(c) * 2246822519u + 0x471b90u);
            if (rg() % 2) PostOptionGestures(rg, s, *mine, Between(rg, 1, 12));
            // g_dialogDeadline now and then (a network game's timed dialogs): passed or still ahead on the test clock.
            if (rg() % 3 == 0 && !combatreplay::afterConstructor) {  // (HD's part clears it)
                const uint32_t deadline = uistand::g_clock + uint32_t(Between(rg, 1, 400)) - 200u;
                *deadlineG = deadline;
                mine->dialogDeadline = deadline;
                ++deadlines;
            }
            s.escapeWhenDone = true;
            const uint32_t clock0 = uistand::g_clock;  // both dialogs from the same time (the deadline)
            const int refCalls = s.RunRef(rw.data(), 400);
            trace("runmine", refCalls);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 400);
            trace("done", myCalls);
            if (d.empty()) d = s.Compare();
            if (d.empty() && (refCalls >= 400) != (myCalls >= 400)) d = "the dialog's end";
            if (d.empty() && refResult >= 0 && refResult < 6) ++results[refResult];
        }
        mine.reset();
        ref::CallThis<void>(crw::kDtor, rw.data());
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(c) + " (pictures " + std::to_string(hp[0] ? hp[0]->picture : -1) +
                           "/" + std::to_string(hp[1] ? hp[1]->picture : -1) + ", my side " +
                           std::to_string(in.mySide) + ", winner " +
                           std::to_string(in.winningSide) + "): " + d);
    }
    s.UseHandlers(0, nullptr);
    s.escapeWhenDone = false;
    *cmSlot = savedCm;
    *retreatedG = savedRetreated;
    *surrenderedG = savedSurrendered;
    std::printf("  %d windows (%d not reproduced, %d with a dialog deadline); results %d %d %d %d %d %d\n", cases,
                refused, deadlines, results[0], results[1], results[2], results[3], results[4], results[5]);
    *deadlineG = 0;
    CHECK_EQ(bad, 0);
}

// The portrait rows past akHeroTraits' 163 (QR1-T1): ours (ExtendPortraitsPastTable from the exe file and the loaded
// class table) against the running image's own dwords after its startup: a 0 is Null, a pointer it can read is Name
// with the same text, anything else Fault.
TEST(Diff_HeroPortraitsPastTable) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kHeroTraitsRef = 0x67dce8;  // GOG: akHeroTraits' reference cell
    const uint8_t* table = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(
        uintptr_t(kHeroTraitsRef))));
    CHECK_EQ(s.port.db.heroPortraitsPast.size(), size_t(h3::game::kHeroPortraitRowsWithPast - 163));
    int bad = 0, names = 0, nulls = 0, faults = 0, refusedKnown = 0;
    for (int picture = 163; picture < h3::game::kHeroPortraitRowsWithPast; ++picture) {
        for (int large = 0; large < 2; ++large) {
            uint32_t p;
            std::memcpy(&p, table + size_t(picture) * 0x5c + (large ? 0x34 : 0x30), 4);
            const h3::game::PortraitRef mine = h3::game::HeroPortraitAt(s.port.db, picture, large != 0);
            std::string want;
            h3::game::PortraitKind kind = h3::game::PortraitKind::Fault;
            const char* text = reinterpret_cast<const char*>(uintptr_t(p));
            // A pointer outside the image (0x400000..0x6b0000) is the game's heap or nothing: only a class name
            // (ours Name with the same text) is known there; this process's own mappings are not the game's.
            const bool inImage = p >= 0x400000 && p < 0x6b0000;
            if (p == 0) {
                kind = h3::game::PortraitKind::Null;
            } else if (!IsBadReadPtr(text, 1) && (inImage || mine.kind == h3::game::PortraitKind::Name)) {
                kind = h3::game::PortraitKind::Name;
                for (size_t k = 0; k < 256 && !IsBadReadPtr(text + k, 1) && text[k]; ++k) want += text[k];
            }
            names += kind == h3::game::PortraitKind::Name;
            nulls += kind == h3::game::PortraitKind::Null;
            faults += kind == h3::game::PortraitKind::Fault;
            // Ours Fault is a refusal: allowed for any dword (a .bss cell is run-time state ours does not model, e.g.
            // the 0 at picture 237's small name in the stand), counted.
            if (mine.kind == h3::game::PortraitKind::Fault && kind != h3::game::PortraitKind::Fault) {
                ++refusedKnown;
            } else if (mine.kind != kind || (kind == h3::game::PortraitKind::Name && mine.name != want)) {
                if (bad++ < 12)
                    test::Fail(__FILE__, __LINE__,
                               "picture " + std::to_string(picture) + (large ? " large" : " small") + ": image " +
                                   std::to_string(int(kind)) + " '" + want + "', ours " +
                                   std::to_string(int(mine.kind)) + " '" + mine.name + "'");
            }
        }
    }
    std::printf("  past rows: %d names, %d null, %d faults; %d refused by ours\n", names, nulls, faults, refusedKnown);
    CHECK_EQ(bad, 0);
}

namespace {

namespace cow {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x46e3b0, kDtor = 0x46f700, kHandler = 0x46f7b0, kConfig = 0x698758;
constexpr uistand::GogAddr kSoundManager = 0x6993c4, kAdjustSound = 0x59a0c0, kAdjustMusic = 0x59a1b0;
constexpr uistand::GogAddr kDoModal = 0x46f780, kWritePrefs = 0x50c1b0;  // writePrefs: the registry (recorded, not written)
}  // namespace cow
int g_refWritePrefs = 0;
void __cdecl RecWritePrefs() { ++g_refWritePrefs; }
// uitest12: button::s_clickSample (0x694da4) and soundManager::memorySample(sample*) 0x59a210 (thiscall, ret 4): the
// switches' click (combatOptionsWindowHandler 0x46fde7: the sample's volume, channel and loop fields written, then
// played) and the buttons' own, counted on both sides.
constexpr uistand::GogAddr kClickSample = 0x694da4, kMemorySample = 0x59a210;
int g_refClicks = 0;
void __fastcall RecMemorySample(void*, void*, void*) { ++g_refClicks; }
constexpr uint32_t kSoundManagerSize = 0x200, kSoundDs = 0x3c;

// Random gestures over the window: hovers, left and right clicks (mostly on the widgets), keys; ends with Escape.
void PostOptionGestures(std::mt19937& r, scrstand::Screens& s, const h3::ui::Window& w, int gestures) {
    h3::ui::Message lost;  // the dialog loop's flush takes it
    lost.id = h3::ui::kMsgMouseMove;
    s.Post(lost);
    // SoD_SP's options window faults on a click on Default: the original's code asks for the three speed buttons SoD_SP
    // took away (0x5fed86 reads a null widget). Ours sets the default speed; the button is only passed over here.
    const h3::ui::Widget* faulty = nullptr;
    if (h3::mod::SodSpLoaded())
        for (const h3::ui::Widget* t : w.widgets)
            if (t->id == h3::ui::CombatOptionsWindow::kDefault) faulty = t;
    const auto onDefault = [&](int x, int y) {
        return faulty && x >= w.x + faulty->x && x < w.x + faulty->x + faulty->width && y >= w.y + faulty->y &&
               y < w.y + faulty->y + faulty->height;
    };
    for (int i = 0; i < gestures; ++i) {
        h3::ui::Message m;
        int px = Between(r, 0, 799), py = Between(r, 0, 599);
        if (r() % 6 != 0 && !w.widgets.empty()) {
            const h3::ui::Widget* t = w.widgets[r() % w.widgets.size()];
            px = w.x + t->x + Between(r, 0, t->width > 0 ? t->width - 1 : 0);
            py = w.y + t->y + Between(r, 0, t->height > 0 ? t->height - 1 : 0);
        }
        m.codeX = m.mouseX = px;
        m.codeY = m.mouseY = py;
        int kind = int(r() % 8);
        if (onDefault(px, py) && kind <= 4) kind = 6;
        if (kind <= 4) {
            m.id = h3::ui::kMsgMouseMove;
            s.Post(m);
            m.id = h3::ui::kMsgLeftDown;
            s.Post(m);
            m.id = h3::ui::kMsgLeftUp;
            s.Post(m);
        } else if (kind == 5) {
            m.id = h3::ui::kMsgRightDown;
            s.Post(m);
            m.id = h3::ui::kMsgRightUp;
            s.Post(m);
        } else if (kind == 6) {
            m.id = h3::ui::kMsgMouseMove;
            s.Post(m);
        } else {
            m.id = h3::ui::kMsgKeyDown;
            m.codeX = r() % 2 ? 28 : int(r() % 0x40);
            if (m.codeX == 1 || (m.codeX == 0 && faulty)) m.codeX = 2;  // (key 0 presses Default, a button without a key)
            s.Post(m);
            m.id = h3::ui::kMsgKeyUp;
            s.Post(m);
        }
    }
}

}  // namespace

// The runs with SoD_SP: its ten speed marks replace the three buttons right after the constructor, by a
// hook in the caller (combatManager::combatSystemOptions, ENG 0x4682b9), which this test does not run: called here.
void SodSpSpeedMarks(uint8_t* window) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m || !h3::mod::SodSpLoaded()) return;
    uint8_t hook[64] = {};
    uint32_t registers[9] = {};
    registers[1] = uint32_t(uintptr_t(window));  // ecx
    using Handler = int(__stdcall*)(void* hook, uint32_t* registers);
    reinterpret_cast<Handler>(reinterpret_cast<uint8_t*>(m) + 0x1c10)(hook, registers);
}

// The combat options window: built over random options (the volumes, the speed, the auto combat flags, the info
// level, the grid and shadows, the spellbook animation) and a random current side's colours, then random clicks on
// its widgets (Default, the volume marks with and without DirectSound, the checks, the speeds), right clicks (the help
// popups), keys; ends with Escape. The screens, the blits, the dialogs, the options and the changed flag must match.
TEST(Diff_CombatOptionsWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    cacheguard::Guard guard(s.st.cache);
    std::vector<uint8_t> cm(kCmSize, 0);
    uint32_t* cmSlot = reinterpret_cast<uint32_t*>(uintptr_t(ref::Addr{kEngCombatManager, 0}));
    const uint32_t savedCm = *cmSlot;
    *cmSlot = uint32_t(uintptr_t(cm.data()));
    h3::game::Config* refConfig = reinterpret_cast<h3::game::Config*>(uintptr_t(cow::kConfig));
    const h3::game::Config savedConfig = *refConfig;
    std::vector<uint8_t> soundManager(kSoundManagerSize, 0);
    s.st.SetGlobal(cow::kSoundManager, uint32_t(uintptr_t(soundManager.data())));
    s.st.Patch(cow::kAdjustSound, {0xC3});
    s.st.Patch(cow::kAdjustMusic, {0xC3});
    s.st.Patch(cow::kWritePrefs, uistand::Jump(cow::kWritePrefs, reinterpret_cast<const void*>(&RecWritePrefs)));
    s.UseHandlers(cow::kHandler, CombatOptionsWindow::OptionsHandler);
    const uint32_t savedClick = uistand::At<uint32_t>(kClickSample);
    s.st.Patch(kMemorySample, uistand::Jump(kMemorySample, reinterpret_cast<const void*>(&RecMemorySample)));
    alignas(4) static uint8_t clickSample[0x40];
    int modal = 0, clicks = 0;
    std::mt19937 r(0xc0b0b7);
    int bad = 0, cases = 0, refused = 0, changed = 0;
    for (int c = 0; c < test::Cases(320) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        Battle b;
        h3::combat::SetupAdjacency(b);
        b.playerIds = {int32_t(r() % 9) - 1, int32_t(r() % 9) - 1};
        b.currentActiveSide = int32_t(r() % 2);
        if (b.playerIds[size_t(b.currentActiveSide)] < 0) b.playerIds[size_t(b.currentActiveSide)] = int32_t(r() % 8);
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        combat_stand::SerializeBattle(b, cm.data(), uint32_t(uintptr_t(cm.data())));
        h3::game::Config cfg = savedConfig;
        cfg.musicVolume = r() % 4 == 0 ? 0 : Between(r, 0, 9);
        cfg.soundVolume = r() % 4 == 0 ? 0 : Between(r, 0, 9);
        cfg.lastSoundVolume = Between(r, 0, 9);
        cfg.combatSpeed = Between(r, 0, h3::mod::LastCombatSpeed());
        cfg.combatAutoCreatures = int32_t(r() % 2);
        cfg.combatAutoSpells = int32_t(r() % 2);
        cfg.combatCatapult = int32_t(r() % 2);
        cfg.combatBallista = int32_t(r() % 2);
        cfg.combatFirstAidTent = int32_t(r() % 2);
        cfg.combatArmyInfoLevel = Between(r, 0, 2);
        cfg.showCombatGrid = int32_t(r() % 2);
        cfg.combatShadeLevel = int32_t(r() % 2);
        cfg.showCombatMouseHex = int32_t(r() % 2);
        cfg.animateSpellBook = int32_t(r() % 2);
        *refConfig = cfg;
        const h3::game::Config in0 = cfg;
        const bool ds = r() % 2 != 0;
        scrstand::Put32(soundManager.data() + kSoundDs, ds ? 1u : 0u);

        {  // the click sample loaded on half of the cases (a stream of its own)
            std::mt19937 rc(uint32_t(c) * 2246822519u + 0x694da4u);
            const bool clickLoaded = rc() % 2 == 0;
            std::memset(clickSample, 0, sizeof clickSample);
            uistand::At<uint32_t>(kClickSample) = clickLoaded ? uint32_t(uintptr_t(clickSample)) : 0u;
            s.st.ui.clickSample = clickLoaded;
            s.st.host.clickSounds = 0;
            g_refClicks = 0;
        }
        CombatOptionsInputs in;
        in.config = &cfg;
        in.texts = &s.port.db.texts;
        in.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
        in.directSound = ds;
        in.message = [&s](const char* text) {
            h3::ui::screens::NormalDialogArgs a;
            a.text = text;
            a.type = 1;
            s.host.NormalDialog(a);
        };
        in.question = [&s](const char* text) {  // HD's buttons (load, restart, main menu): the question is refused
            h3::ui::screens::NormalDialogArgs a;
            a.text = text;
            a.type = 2;
            s.host.NormalDialog(a);
            return false;
        };
        int myWritePrefs = 0;
        in.writePrefs = [&myWritePrefs] { ++myWritePrefs; };
        std::vector<uint8_t> rw(0x100, 0);
        ref::CallThis<void*>(cow::kCtor, rw.data());
        SodSpSpeedMarks(rw.data());
        auto mine = std::make_unique<CombatOptionsWindow>(s.st.ui, in);
        s.escapeWhenDone = true;
        PostOptionGestures(r, s, *mine, Between(r, 4, 30));
        // Half of the windows through TCombatOptionsWindow::doModal and RunModal (the dialog to its end, then
        // writePrefs when an option changed: recorded on both sides), from their own stream.
        std::mt19937 rm(uint32_t(c) * 2654435761u + 0x46f780u);
        g_refWritePrefs = 0;
        const bool viaModal = rm() % 2 != 0;
        if (viaModal) {
            ref::CallThis<void>(cow::kDoModal, rw.data());
            mine->RunModal();
            ++modal;
        } else {
            s.RunRef(rw.data(), 600);
            s.RunMine(*mine, 600);
        }
        std::string d = s.Compare();
        if (d.empty() && g_refWritePrefs != myWritePrefs)
            d = "writePrefs " + std::to_string(g_refWritePrefs) + "/" + std::to_string(myWritePrefs);
        if (d.empty() && std::memcmp(refConfig, &cfg, sizeof cfg) != 0) d = "the options";
        if (d.empty() && (rw[0x4c] != 0) != mine->prefsChanged) d = "prefsChanged";
        if (d.empty() && g_refClicks != s.st.host.clickSounds)
            d = "click samples " + std::to_string(g_refClicks) + " vs " + std::to_string(s.st.host.clickSounds);
        clicks += s.st.host.clickSounds;
        changed += mine->prefsChanged;
        mine.reset();
        ref::CallThis<void>(cow::kDtor, rw.data());
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(c) + " (player " + std::to_string(in.panelPlayer) + ", music " +
                           std::to_string(in0.musicVolume) + ", sound " + std::to_string(in0.soundVolume) + ", speed " +
                           std::to_string(in0.combatSpeed) + ", info " + std::to_string(in0.combatArmyInfoLevel) +
                           ", ds " + std::to_string(ds) + "): " + d);
    }
    s.UseHandlers(0, nullptr);
    s.escapeWhenDone = false;
    *refConfig = savedConfig;
    *cmSlot = savedCm;
    uistand::At<uint32_t>(kClickSample) = savedClick;
    s.st.ui.clickSample = false;
    std::printf("  %d windows (%d changed the options, %d through doModal, %d not reproduced, %d click samples)\n",
                cases, changed, modal, refused, clicks);
    CHECK_EQ(bad, 0);
}
