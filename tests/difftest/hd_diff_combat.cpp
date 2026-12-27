// Block B1 part 1: HD.TE's quick finish of a battle (HD.UI.Ext.CombatMgr bit 2) and AskQB on the HD stand, the logic
// half (re/notes/hd_mod.md "Block B1"). Method 1 of block B0 for logic: HD's own HiHook handlers of HD_SOD.dll are
// called with a stand-in hook whose GetDefaultFunc (vtable +0x2c) hands back a trap for the original, over the
// image's globals and stand-in game / combat manager / adventure manager buffers, with the image as the original
// around them (hd::OriginalWith); ours (h3/combat/hd_quick_finish.h, DoSpellAi) runs on the same state. Compared:
// HD's variables after the handler (the finish, the players' records, the heroes, the other human), the quick combat
// word before the original is called and after the handler, whether the original was called, the round counter, the
// questions asked (text and style), the bottom view and the prefs writes.
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/human.h"
#include "h3/core/random.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/hd_hover.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using namespace h3::combat;

// ENG addresses (the stand's image).
constexpr uint32_t kQuickCombat = 0x6987cc;  // g_config.m_quickCombat
constexpr uint32_t kAutoSpells = 0x6987e8;   // g_config's auto spells
constexpr uint32_t kGoSolo = 0x691259;       // g_goSolo (byte)
constexpr uint32_t kRemoteOn = 0x69959c;     // g_remoteOn
constexpr uint32_t kGame = 0x699538;         // g_game
constexpr uint32_t kAdvManager = 0x6992b8;   // g_advManager
constexpr uint32_t kWindowManager = 0x6992d0;  // heroWindowManager* (+0x38: the dialog's return)
constexpr uint32_t kGeneralText = 0x6a5dc4;  // GENRLTXT's table (+0x1c its vector: +0x20 begin, +0x24 end)
constexpr uint32_t kOldHexes = 0x696a08;     // updateMouseGrid's oldHexes (HD clears it after main returned 2)
constexpr uint32_t kNormalDialog = 0x4f6c00, kUpdBottomView = 0x415d40, kLocalPlayerPos = 0x4ce6e0;
constexpr uint32_t kWritePrefs = 0x50c370;
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kPlayerHuman = 0xe2, kPlayerQuick = 0xe4;
constexpr uint32_t kTutorial = 0x1f69d, kGameSize = 0x60000;
// combatManager fields.
constexpr uint32_t kCmNotAi = 0x54a4, kCmOwners = 0x54a8, kCmSpellsCast = 0x54b4, kCmStacks = 0x54cc;
constexpr uint32_t kCmSideStride = 0x6ee8, kCmStackStride = 0x548, kStackFlags = 0x84;
constexpr uint32_t kCmMonSide = 0x132b8, kCmMonIndex = 0x132bc, kCmSide = 0x132c0, kCmAutoCombat = 0x132c4;
constexpr uint32_t kCmTactics = 0x13d68, kCmRound = 0x13d6c, kCmNextAction = 0x3c, kCmSize = 0x14000;
// HD_SOD.dll (image base 0x01000000) relative addresses.
constexpr uint32_t kCheckWinRva = 0xb4f20, kSpellAiRva = 0xb3430, kDoCombatRva = 0xb3580, kMainRva = 0xb3e70;
constexpr uint32_t kFinishingRva = 0x119eb4, kMineRva = 0x119aa8, kOtherRva = 0x119ab0, kMineHeroRva = 0x119994;
constexpr uint32_t kOtherHeroRva = 0x119ccc, kOtherHumanRva = 0x119cd8, kReachStackRva = 0x119da4;
constexpr uint32_t kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }

int32_t* HdVar(const char* name) {
    uint8_t* m = HdSod();
    void* store = *reinterpret_cast<void**>(m + kVarStoreRva);
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + kVarGetRva)(store, name);
}

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
uint32_t& HdAt(uint32_t rva) { return *reinterpret_cast<uint32_t*>(HdSod() + rva); }
template <class T>
T& Field(uint8_t* base, uint32_t off) {
    return *reinterpret_cast<T*>(base + off);
}
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }

// Saves the image's globals and HD's variables the handlers touch; restores them at the end.
class Saved {
public:
    Saved() {
        for (uint32_t a : {kQuickCombat, kAutoSpells, kRemoteOn, kGame, kAdvManager, kWindowManager, kGeneralText})
            image_.push_back({a, At<uint32_t>(a)});
        goSolo_ = At<uint8_t>(kGoSolo);
        std::memcpy(oldHexes_, reinterpret_cast<void*>(uintptr_t(kOldHexes)), sizeof oldHexes_);
        for (uint32_t r : {kFinishingRva, kMineRva, kOtherRva, kMineHeroRva, kOtherHeroRva, kOtherHumanRva,
                           kReachStackRva})
            hd_.push_back({r, HdAt(r)});
        askQb_ = *HdVar("HD.Option.AskQB");
        options_ = h3::mod::Current();
    }
    ~Saved() {
        for (auto& v : image_) At<uint32_t>(v.first) = v.second;
        At<uint8_t>(kGoSolo) = goSolo_;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kOldHexes)), oldHexes_, sizeof oldHexes_);
        for (auto& v : hd_) HdAt(v.first) = v.second;
        *HdVar("HD.Option.AskQB") = askQb_;
        h3::mod::Current() = options_;
    }

private:
    std::vector<std::pair<uint32_t, uint32_t>> image_, hd_;
    uint8_t goSolo_ = 0;
    uint8_t oldHexes_[16] = {};
    int32_t askQb_ = 0;
    h3::mod::Options options_;
};

// A HiHook stand-in: its vtable's GetDefaultFunc (+0x2c, stdcall(hook)) returns `original`.
struct FakeHook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    FakeHook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return U(original); });
        vtable = slots.data();
    }
};

int ChangeCount(const char* what) {
    const auto it = h3::mod::Changes().find(what);
    return it == h3::mod::Changes().end() ? 0 : it->second;
}

}  // namespace

// checkWin's handler 0x010b4f20: a finish past round 30 stops, quick combat off, the round counter 1; then the
// original (always called).
TEST(HdCombat_QuickFinishCheckWin) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Saved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    std::vector<uint8_t> cm(kCmSize, 0);
    std::mt19937 r(4112);
    int bad = 0, stopped = 0, cases = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int origCalls = 0;
    int32_t quickAtCall = -1, roundAtCall = -1;
    void* orig = traps.Thunk(1, Conv::Callee, [&](const Call&) {
        ++origCalls;
        quickAtCall = At<int32_t>(kQuickCombat);
        roundAtCall = Field<int32_t>(cm.data(), kCmRound);
        return 0u;
    });
    FakeHook hook(traps, orig);
    using Handler = void(__stdcall*)(void*, void*, void*);
    const int32_t rounds[] = {-1, 0, 1, 29, 30, 31, 32, 100, INT32_MAX, INT32_MIN};
    for (int it = 0; it < 4000; ++it, ++cases) {
        const int32_t quick = int32_t(r() % 3 == 0 ? 0 : r() % 4 == 0 ? r() : 1);
        const uint32_t finishing = r() % 3 == 0 ? 0 : r() % 5 == 0 ? 2 : 1;
        const int32_t round = r() % 2 ? rounds[r() % 10] : int32_t(r() % 70);
        At<int32_t>(kQuickCombat) = quick;
        HdAt(kFinishingRva) = finishing;
        Field<int32_t>(cm.data(), kCmRound) = round;
        origCalls = 0;
        uint32_t msg[8] = {};
        reinterpret_cast<Handler>(HdSod() + kCheckWinRva)(&hook, cm.data(), msg);
        // Ours.
        HdQuickFinish q;
        q.ownQuickCombat = quick;
        q.finishing = finishing != 0;
        auto b = std::make_unique<Battle>();
        b->turnNumber = round;
        HdQuickFinishCheckWin(q, *b);
        std::string d;
        if (origCalls != 1) d += " original calls " + std::to_string(origCalls);
        if ((HdAt(kFinishingRva) != 0) != q.finishing) d += " finishing";
        if (At<int32_t>(kQuickCombat) != q.ownQuickCombat || quickAtCall != q.ownQuickCombat) d += " quick";
        if (Field<int32_t>(cm.data(), kCmRound) != b->turnNumber || roundAtCall != b->turnNumber) d += " round";
        stopped += round != b->turnNumber;
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__,
                       "quick " + std::to_string(quick) + " finishing " + std::to_string(finishing) + " round " +
                           std::to_string(round) + ":" + d);
    }
    std::printf("HdCombat_QuickFinishCheckWin: %d cases, %d stopped\n", cases, stopped);
    CHECK_EQ(bad, 0);
    CHECK(stopped > 0);
}

// doSpellAI's handler 0x010b3430 against ours (DoSpellAi with the side's hero absent: the original then casts nothing
// either, so the handler's skip shows as its not calling the original, ours as its change count).
// replay: the same for the replay's handler 0x01089970 (the first fight of a battle that can be fought again, as a quick
// combat; the state 0x01119278).
void SpellAiSkipped(bool replay) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Saved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    std::vector<uint8_t> game(kGameSize, 0), cm(kCmSize, 0);
    At<uint32_t>(kGame) = U(game.data());
    std::mt19937 r(4113);
    int bad = 0, skipped = 0, cases = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int origCalls = 0;
    void* orig = traps.Thunk(0, Conv::Callee, [&](const Call&) {
        ++origCalls;
        return 0u;
    });
    FakeHook hook(traps, orig);
    using Handler = int(__stdcall*)(void*, void*);
    const char* kSkip = replay ? "HD+.ReplayableQB: doSpellAI skipped in the quick combat"
                               : "HD.UI.Ext.CombatMgr: doSpellAI skipped while finishing";
    constexpr uint32_t kReplaySpellAiRva = 0x89970, kReplayStateRva = 0x119278;
    for (int it = 0; it < 6000; ++it, ++cases) {
        std::fill(game.begin(), game.end(), uint8_t(0));
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        std::array<uint8_t, 8> human{};
        std::array<uint8_t, 8> netQuick{};
        for (int p = 0; p < 8; ++p) {
            human[size_t(p)] = uint8_t(r() % 2);
            netQuick[size_t(p)] = uint8_t(r() % 2);
            game[kPlayers + p * kPlayerSize + kPlayerHuman] = human[size_t(p)];
            std::memcpy(&game[kPlayers + p * kPlayerSize + kPlayerQuick], &netQuick[size_t(p)], 1);
        }
        const uint8_t tutorial = r() % 8 == 0;
        game[kTutorial] = tutorial;
        const int32_t side = int32_t(r() % 2);
        std::array<int32_t, 2> owners{int32_t(r() % 9) - 1, int32_t(r() % 9) - 1};
        std::array<uint8_t, 2> notAi{};
        for (int k = 0; k < 2; ++k)
            notAi[size_t(k)] = owners[size_t(k)] >= 0 ? human[size_t(owners[size_t(k)])] : uint8_t(r() % 2);
        const bool spellsCast = r() % 6 == 0, tactics = r() % 6 == 0, siege = r() % 6 == 0;
        const int32_t monIndex = int32_t(r() % 21);
        const int32_t autoCombat = r() % 3 == 0, autoSpells = r() % 2;
        const uint8_t goSolo = r() % 4 == 0;
        const int32_t remote = r() % 3 == 0, quick = r() % 2;
        const bool finishing = r() % 3 != 0;
        // The image.
        Field<int32_t>(cm.data(), kCmSide) = side;
        Field<int32_t>(cm.data(), kCmSpellsCast + 4 * side) = spellsCast;
        Field<uint8_t>(cm.data(), kCmTactics) = tactics;
        Field<int32_t>(cm.data(), kCmMonSide) = side;
        Field<int32_t>(cm.data(), kCmMonIndex) = monIndex;
        Field<uint32_t>(cm.data(), kCmStacks + side * kCmSideStride + monIndex * kCmStackStride + kStackFlags) =
            siege ? kSiegeWeapon : 0;
        for (int k = 0; k < 2; ++k) {
            Field<int32_t>(cm.data(), kCmOwners + 4 * k) = owners[size_t(k)];
            Field<uint8_t>(cm.data(), kCmNotAi + k) = notAi[size_t(k)];
        }
        Field<int32_t>(cm.data(), kCmAutoCombat) = autoCombat;
        Field<int32_t>(cm.data(), kCmNextAction) = 7;
        At<int32_t>(kAutoSpells) = autoSpells;
        At<uint8_t>(kGoSolo) = goSolo;
        At<int32_t>(kRemoteOn) = remote;
        At<int32_t>(kQuickCombat) = quick;
        const int32_t state = replay ? int32_t(r() % 5) : 0;
        HdAt(kFinishingRva) = finishing && !replay;
        HdAt(kReplayStateRva) = state;
        origCalls = 0;
        const int ret = reinterpret_cast<Handler>(HdSod() + (replay ? kReplaySpellAiRva : kSpellAiRva))(&hook, cm.data());
        const bool hdSkipped = origCalls == 0;
        // Ours.
        auto b = std::make_unique<Battle>();
        b->currentActiveSide = side;
        b->spellsCast[size_t(side)] = spellsCast;
        b->tacticsPhase = tactics;
        b->currentMonSide = side;
        b->currentMonIndex = monIndex;
        b->stacks[size_t(side)][size_t(monIndex)].info.flags = siege ? kSiegeWeapon : 0;
        b->playerIds = owners;
        b->notAi = notAi;
        b->autoCombat = autoCombat;
        b->options.autoSpells = autoSpells;
        b->options.goSolo = goSolo;
        HiddenBattleInput hb;
        hb.tutorial = tutorial;
        hb.network = remote;
        for (int k = 0; k < 2; ++k) {
            hb.notAi[k] = notAi[size_t(k)];
            hb.playerFlag[k] = owners[size_t(k)] >= 0 ? netQuick[size_t(owners[size_t(k)])] : 0;
        }
        hb.quickCombat = quick;
        b->field.hidden = IsHiddenBattle(hb);
        b->field.heroes = {nullptr, nullptr};
        HdQuickFinish& q = HdQuickFinishState();
        const HdQuickFinish keep = q;
        q = HdQuickFinish{};
        q.finishing = finishing && !replay;
        q.firstOfReplayable = state == 1;
        int32_t quickWord = quick;
        q.quickCombat = &quickWord;
        q.human = human;
        CombatSearch s;
        RetreatWorld w;
        PathConstants k;
        CombatContext c;
        h3::Random rng;
        const int before = ChangeCount(kSkip);
        const std::optional<bool> o = DoSpellAi(*b, s, w, k, c, rng);
        const bool oursSkipped = ChangeCount(kSkip) != before;
        q = keep;
        HdAt(kReplayStateRva) = 0;
        std::string d;
        if (!o) d += " ours refused";
        if (hdSkipped != oursSkipped) d += std::string(" skip HD ") + (hdSkipped ? "1" : "0") + " ours " + (oursSkipped ? "1" : "0");
        if (hdSkipped && (ret != 0 || Field<int32_t>(cm.data(), kCmNextAction) != 0)) d += " HD's return";
        skipped += hdSkipped;
        if (!d.empty() && ++bad <= 10) {
            const int32_t owner = owners[size_t(side)];
            char info[160];
            std::snprintf(info, sizeof info,
                          " (owner %d human %d notAi %d auto %d solo %d autoSpells %d hidden %d quick %d remote %d"
                          " tutorial %d)",
                          owner, human[size_t(owner >= 0 ? owner : 0)], notAi[size_t(side)], autoCombat, goSolo,
                          autoSpells, b->field.hidden ? 1 : 0, quick, remote, tutorial);
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ":" + d + info);
        }
    }
    std::printf("HdCombat_QuickFinishSpellAi: %d cases, %d skipped\n", cases, skipped);
    CHECK_EQ(bad, 0);
    CHECK(skipped > 0 && skipped < cases);
}

// doCombat's handler 0x010b3580: the state from the sides, AskQB's question and quick combat around the original.
TEST(HdCombat_QuickFinishSpellAi) { SpellAiSkipped(false); }
TEST(HdCombat_ReplaySpellAi) { SpellAiSkipped(true); }

TEST(HdCombat_DoCombatAskQb) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Saved saved;
    std::vector<uint8_t> game(kGameSize, 0), adv(0x400, 0), wm(0x100, 0), table(0x40, 0);
    uint8_t heroes[2][0x40] = {};
    uint8_t town[0x10] = {};
    At<uint32_t>(kGame) = U(game.data());
    At<uint32_t>(kAdvManager) = U(adv.data());
    At<uint32_t>(kWindowManager) = U(wm.data());
    At<uint32_t>(kGeneralText) = U(table.data());
    std::mt19937 r(4114);
    int bad = 0, cases = 0, asked = 0, declined = 0, mine = 0, otherHuman = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int32_t localPlayer = 0, answer = 0, quickAtCall = -1, origCalls = 0, bottomCalls = 0;
    std::vector<std::string> dialogs;
    traps.Add(kLocalPlayerPos, 0, Conv::Callee, [&](const Call&) { return uint32_t(localPlayer); });
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call& c) {
        dialogs.push_back(std::string(reinterpret_cast<const char*>(uintptr_t(c.ecx))) + " / " + std::to_string(c.edx));
        Field<int32_t>(wm.data(), 0x38) = answer;
        return 0u;
    });
    traps.Add(kUpdBottomView, 3, Conv::Callee, [&](const Call& c) {
        if (c.I(0) == 0 && c.I(1) == 1 && c.I(2) == 1) ++bottomCalls;
        return 0u;
    });
    void* orig = traps.Thunk(10, Conv::Callee, [&](const Call&) {
        ++origCalls;
        quickAtCall = At<int32_t>(kQuickCombat);
        return 0u;
    });
    FakeHook hook(traps, orig);
    using Handler = int(__stdcall*)(void*, void*, uint32_t, void*, void*, int32_t, void*, void*, void*, int32_t,
                                    int32_t, int32_t);
    std::vector<std::string> lines;
    std::vector<const char*> linePtrs;
    for (int i = 0; i < 600; ++i) lines.push_back("line " + std::to_string(i));
    for (const std::string& s : lines) linePtrs.push_back(s.c_str());
    for (int it = 0; it < 5000; ++it, ++cases) {
        std::fill(game.begin(), game.end(), uint8_t(0));
        HdDoCombatInput in;
        for (int p = 0; p < 8; ++p) {
            in.human[size_t(p)] = uint8_t(r() % 2);
            game[kPlayers + p * kPlayerSize + kPlayerHuman] = in.human[size_t(p)];
        }
        in.leftHero = r() % 8 != 0;
        in.rightHero = r() % 2 != 0;
        in.leftOwner = int8_t(r() % 12 == 0 ? -1 : int(r() % 8));
        in.rightOwner = int8_t(r() % 12 == 0 ? -1 : int(r() % 8));
        in.rightPlayer = r() % 3 == 0 ? -1 : int32_t(r() % 8);
        in.rightTown = r() % 3 == 0;
        in.rightTownOwner = int8_t(int(r() % 11) - 1);
        in.localPlayer = int32_t(r() % 8);
        heroes[0][0x22] = uint8_t(in.leftOwner);
        heroes[1][0x22] = uint8_t(in.rightOwner);
        town[1] = uint8_t(in.rightTownOwner);
        localPlayer = in.localPlayer;
        const int32_t remote = r() % 2, quick = r() % 3 != 0 ? 1 : 0;
        const int32_t askQb = r() % 4 != 0;
        answer = r() % 2 ? kHdDialogYes : int32_t(0x7806 - (r() % 3));
        const size_t nLines = r() % 2 ? 600 : 10;
        Field<uint32_t>(table.data(), 0x20) = U(linePtrs.data());
        Field<uint32_t>(table.data(), 0x24) = U(linePtrs.data() + nLines);
        At<int32_t>(kRemoteOn) = remote;
        At<int32_t>(kQuickCombat) = quick;
        *HdVar("HD.Option.AskQB") = askQb;
        HdAt(kFinishingRva) = 1;
        Field<int32_t>(adv.data(), 0x398) = 0;
        dialogs.clear();
        origCalls = bottomCalls = 0;
        reinterpret_cast<Handler>(HdSod() + kDoCombatRva)(
            &hook, adv.data(), 0x01020304, in.leftHero ? heroes[0] : nullptr, nullptr, in.rightPlayer,
            in.rightTown ? town : nullptr, in.rightHero ? heroes[1] : nullptr, nullptr, 5, 1, 0);
        const int32_t hdQuickAfter = At<int32_t>(kQuickCombat);
        auto playerOf = [&](uint32_t rec) -> int32_t {
            return rec == 0 ? -100 : int32_t((int64_t(rec) - int64_t(U(game.data()) + kPlayers)) / int64_t(kPlayerSize));
        };
        auto heroOf = [&](uint32_t h) { return h == 0 ? 0 : h == U(heroes[0]) ? 1 : h == U(heroes[1]) ? 2 : -1; };
        // Ours.
        h3::mod::Current().hd.extCombatMgr = true;
        h3::mod::Current().hd.askQuickBattle = askQb != 0;
        HdQuickFinish q;
        q.finishing = true;
        q.ownQuickCombat = quick;
        HdDoCombatEntry(in, q);
        std::vector<std::string> ours;
        int32_t oursQuickAtCall = q.ownQuickCombat, oursQuickAfter = q.ownQuickCombat;
        if (HdAsksQuickBattle(q, remote != 0)) {
            ours.push_back(HdAskQuickBattleText(lines[HdAskQuickBattleLine(nLines)]) + " / 2");
            if (answer != kHdDialogYes) {
                oursQuickAtCall = 0;
                oursQuickAfter = 1;
            }
        }
        std::string d;
        if (origCalls != 1) d += " original calls " + std::to_string(origCalls);
        if ((HdAt(kFinishingRva) != 0) != q.finishing) d += " finishing";
        if (playerOf(HdAt(kMineRva)) != (q.mine ? q.minePlayer : -100)) d += " mine player";
        if (playerOf(HdAt(kOtherRva)) != (q.other ? q.otherPlayer : -100)) d += " other player";
        if (heroOf(HdAt(kMineHeroRva)) != q.mineHero) d += " mine hero";
        if (heroOf(HdAt(kOtherHeroRva)) != q.otherHero) d += " other hero";
        if ((HdAt(kOtherHumanRva) != 0) != q.otherHuman) d += " other human";
        if ((bottomCalls == 1 && Field<int32_t>(adv.data(), 0x398) == 3) != q.bottomViewHero) d += " bottom view";
        if (dialogs != ours) d += " dialogs HD [" + (dialogs.empty() ? "" : dialogs[0]) + "] ours [" +
                                  (ours.empty() ? "" : ours[0]) + "]";
        if (quickAtCall != oursQuickAtCall || hdQuickAfter != oursQuickAfter) d += " quick";
        asked += !dialogs.empty();
        declined += quickAtCall == 0 && quick != 0;
        mine += q.mine;
        otherHuman += q.otherHuman;
        if (!d.empty() && ++bad <= 10) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ":" + d);
    }
    std::printf("HdCombat_DoCombatAskQb: %d cases, asked %d, declined %d, a local human %d, the other human %d\n", cases,
                asked, declined, mine, otherHuman);
    CHECK_EQ(bad, 0);
    CHECK(asked > 0 && declined > 0 && mine > 0 && otherHuman > 0);
}

// main's handler 0x010b3e70, its quick finish part: Q's question, Yes, main's return 2 (the prefs written, the finish
// ended). Key downs only (not Ctrl / Shift: the reach display is the screen's part).
TEST(HdCombat_QuickFinishKey) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Saved saved;
    std::vector<uint8_t> wm(0x100, 0), cm(kCmSize, 0);
    At<uint32_t>(kWindowManager) = U(wm.data());
    std::mt19937 r(4115);
    int bad = 0, cases = 0, asked = 0, started = 0, ended = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int32_t answer = 0, mainReturn = 1, prefsWrites = 0, origCalls = 0;
    std::vector<std::string> dialogs;
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call& c) {
        dialogs.push_back(std::to_string(c.edx));
        Field<int32_t>(wm.data(), 0x38) = answer;
        return 0u;
    });
    traps.Add(kWritePrefs, 0, Conv::Callee, [&](const Call&) {
        ++prefsWrites;
        return 0u;
    });
    void* orig = traps.Thunk(1, Conv::Callee, [&](const Call&) {
        ++origCalls;
        return uint32_t(mainReturn);
    });
    FakeHook hook(traps, orig);
    using Handler = int(__stdcall*)(void*, void*, void*);
    for (int it = 0; it < 5000; ++it, ++cases) {
        int32_t code = r() % 3 == 0 ? kHdQuickFinishKey : int32_t(r() % 0x60);
        if (code == 0x1d || code == 0x2a) code = 0x11;  // Ctrl / Shift: the reach display (not this test's)
        const bool mineSet = r() % 4 != 0, otherHumanSet = r() % 5 == 0;
        const int32_t quick = r() % 3 == 0 ? 1 : 0;
        const bool finishing = r() % 4 == 0;
        answer = r() % 2 ? kHdDialogYes : 0x7806;
        mainReturn = r() % 3 == 0 ? kHdMainForward : 1;
        std::memset(reinterpret_cast<void*>(uintptr_t(kOldHexes)), 0, 16);
        HdAt(kMineRva) = mineSet ? 0x1234 : 0;
        HdAt(kOtherHumanRva) = otherHumanSet;
        HdAt(kFinishingRva) = finishing;
        HdAt(kReachStackRva) = 0;
        At<int32_t>(kQuickCombat) = quick;
        dialogs.clear();
        prefsWrites = origCalls = 0;
        uint32_t msg[8] = {uint32_t(kHdMsgKeyDown), uint32_t(code)};
        const int ret = reinterpret_cast<Handler>(HdSod() + kMainRva)(&hook, cm.data(), msg);
        // Ours.
        h3::mod::Current().hd.extCombatMgr = true;
        HdQuickFinish q;
        q.mine = mineSet;
        q.otherHuman = otherHumanSet;
        q.finishing = finishing;
        q.ownQuickCombat = quick;
        auto b = std::make_unique<Battle>();
        std::vector<std::string> ours;
        HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, code, [&](const char*) {
            ours.push_back("2");
            return answer;
        });
        const bool oursStarted = q.finishing && !finishing;
        const int writes = HdQuickFinishAfterMain(q, b.get(), mainReturn);
        std::string d;
        if (origCalls != 1 || ret != mainReturn) d += " original";
        if (dialogs != ours) d += " dialogs " + std::to_string(dialogs.size()) + " / " + std::to_string(ours.size());
        if ((HdAt(kFinishingRva) != 0) != q.finishing) d += " finishing";
        if (At<int32_t>(kQuickCombat) != q.ownQuickCombat) d += " quick";
        if (prefsWrites != writes) d += " prefs " + std::to_string(prefsWrites) + " / " + std::to_string(writes);
        asked += !dialogs.empty();
        started += oursStarted;
        ended += writes == 2;
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " code " + std::to_string(code) + ":" + d);
    }
    std::printf("HdCombat_QuickFinishKey: %d cases, asked %d, started %d, ended at main's 2 %d\n", cases, asked,
                started, ended);
    CHECK_EQ(bad, 0);
    CHECK(asked > 0 && started > 0 && ended > 0);
}

// HD.UI.CombatMgr.CursorShadowAlwaysOn's three byte patches in combatManager::open (0x46262e, 0x462636, 0x462be5):
// the bytes HD wrote (the stand after LoadHd) against the file's, printed (the port's spec).
TEST(HdCombat_CursorShadowBytes) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    struct Site {
        uint32_t at;
        int size;
    };
    // + HD.Fix.Cosmetic's combat patches (the sub-windows' layout).
    const Site sites[] = {{0x46262e, 6}, {0x462636, 9}, {0x462be5, 5},
                          {0x46b2c8, 12}, {0x46b34d, 12}, {0x46b3d2, 12}, {0x46b457, 12}, {0x46b4df, 12},
                          {0x46b567, 12}, {0x46b5ef, 12}, {0x46b79e, 12}, {0x46b800, 12}, {0x46b877, 12},
                          {0x46b910, 12}, {0x46bbbe, 12}};
    for (const Site& s : sites) {
        std::string hd;
        char b[4];
        for (int i = 0; i < s.size; ++i) {
            std::snprintf(b, sizeof b, "%02x ", At<uint8_t>(s.at + uint32_t(i)));
            hd += b;
        }
        std::printf("HdCombat_CursorShadowBytes: 0x%x HD %s\n", s.at, hd.c_str());
    }
    // HD.UI.CombatMgr.CursorShadowAlwaysOn as ported (battle_start.cpp OpenBattle): open's save, clear and restore
    // of g_config.showCombatMouseHex are all NOPs, so the option is never touched.
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < sites[k].size; ++i) CHECK_EQ(int(At<uint8_t>(sites[k].at + uint32_t(i))), 0x90);
}

// ---------------------------------------------------------------------------------------------------------------
// Block B1 part 1b: the hover parts (h3/ui/combat/hd_hover.h). HD's handlers called directly on a stand-in combat
// manager buffer (g_combatManager pointed at it, so the image's hexcell::getArmy reads its armies), the image's
// updateMouseGrid(hex, hexes, force) / setupGridForArmy / isComputerAction / the redraw callees trapped; ours on a
// Battle filled alike. Compared: the calls (hex, the hexes in order, force), HD's statics, the reach stack, the
// messages sent to the original main, and for the reach display every pixel of the saved battlefield.

namespace {

constexpr uint32_t kCombatManager = 0x699420;   // g_combatManager
constexpr uint32_t kShadeMoves = 0x698814;      // g_config: "Show Movement Shadow" (the mouse hex is 0x698810)
constexpr uint32_t kProcessing = 0x698a3c;      // g_processingCombatAction
constexpr uint32_t kLastMouseGrid = 0x6772d8;   // updateMouseGrid's lastMouseGridIndex
constexpr uint32_t kRedMask = 0x694db8, kGreenMask = 0x694db0, kBlueMask = 0x694db4;
constexpr uint32_t kUpdateMouseGridFull = 0x493a20, kSetupGridForArmy = 0x493350, kIsQuickCombat = 0x46a080;
constexpr uint32_t kIsComputerArmy = 0x474520, kResetLimitCreature = 0x493290, kDrawFrame = 0x493fc0;
constexpr uint32_t kMouseCoords = 0x50d700, kSetCursor = 0x50cea0, kRedraw = 0x603190, kIsLocalHumanRec = 0x4baa40;
constexpr uint32_t kCmCells = 0x1c4, kCellStride = 0x70, kCellRect = 0x4, kCellBits = 0x10, kCellSide = 0x18;
constexpr uint32_t kCellIndex = 0x19, kCellAvailable = 0x4a, kCmShade = 0x107, kCmPostGrid = 0x53b0;
constexpr uint32_t kCmBackgroundDrawn = 0x53b8, kCmWindow = 0x132fc, kCmCursor = 0x1342c, kStackType = 0x34;
constexpr uint32_t kStackSide = 0xf4, kStackIndex = 0xf8;
constexpr uint32_t kMouseGridRva = 0xb4570, kDirectionRva = 0xb4a40, kDrawBackgroundRva = 0xb3a00;
constexpr uint32_t kLastCursorRva = 0x114914, kLastHexRva = 0x11491c, kReachAllowedRva = 0x114944;
constexpr uint32_t kKeyDownRva = 0x119db0, kCtrlRva = 0x119aac, kShadowPcxRva = 0x119d5c;

// The globals and HD's variables the hover handlers touch, put back at the end.
class HoverSaved {
public:
    HoverSaved() {
        for (uint32_t a : {kCombatManager, kShadeMoves, kProcessing, kLastMouseGrid, kQuickCombat, kGame, kRedMask,
                           kGreenMask, kBlueMask, kWindowManager})
            image_.push_back({a, At<uint32_t>(a)});
        std::memcpy(oldHexes_, reinterpret_cast<void*>(uintptr_t(kOldHexes)), sizeof oldHexes_);
        for (uint32_t r : {kLastCursorRva, kLastHexRva, kReachAllowedRva, kKeyDownRva, kCtrlRva, kShadowPcxRva,
                           kReachStackRva})
            hd_.push_back({r, HdAt(r)});
        options_ = h3::mod::Current();
        hover_ = HdCombatHoverState();
        masks_ = h3::ui::Bitmap16::masks;
    }
    ~HoverSaved() {
        for (auto& v : image_) At<uint32_t>(v.first) = v.second;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kOldHexes)), oldHexes_, sizeof oldHexes_);
        for (auto& v : hd_) HdAt(v.first) = v.second;
        h3::mod::Current() = options_;
        HdCombatHoverState() = hover_;
        h3::ui::Bitmap16::masks = masks_;
    }

private:
    std::vector<std::pair<uint32_t, uint32_t>> image_, hd_;
    uint8_t oldHexes_[16] = {};
    h3::mod::Options options_;
    HdCombatHover hover_;
    h3::ui::ChannelMasks masks_;
};

// A random battlefield on both sides: the acting stack (its width), the cells' stacks, obstacle bits and shades.
struct HoverField {
    std::vector<uint8_t> cm = std::vector<uint8_t>(kCmSize, 0);
    std::unique_ptr<Battle> b = std::make_unique<Battle>();

    uint8_t* Cell(int hex) { return cm.data() + kCmCells + uint32_t(hex) * kCellStride; }
    uint8_t* Stack(int side, int index) {
        return cm.data() + kCmStacks + uint32_t(side) * kCmSideStride + uint32_t(index) * kCmStackStride;
    }
    void SetCell(int hex, int8_t side, int8_t index, uint8_t bits, uint8_t shade) {
        Field<int8_t>(Cell(hex), kCellSide) = side;
        Field<int8_t>(Cell(hex), kCellIndex) = index;
        Field<uint32_t>(Cell(hex), kCellBits) = bits;
        cm[kCmShade + uint32_t(hex)] = shade;
        b->field.cellSide[size_t(hex)] = side;
        b->field.cellIndex[size_t(hex)] = index;
        b->field.obstacleBits[size_t(hex)] = bits;
        b->gridShade[size_t(hex)] = shade;
    }
    void SetCurrent(int side, int index, bool wide) {
        Field<int32_t>(cm.data(), kCmMonSide) = side;
        Field<int32_t>(cm.data(), kCmMonIndex) = index;
        b->currentMonSide = side;
        b->currentMonIndex = index;
        Field<uint32_t>(Stack(side, index), kStackFlags) = wide ? 1u : 0u;
        b->stacks[size_t(side)][size_t(index)].info.flags = wide ? kDoubleWide : 0u;
    }
    void SetStack(int side, int index, int32_t type, int32_t sSide, int32_t sIndex) {
        Field<int32_t>(Stack(side, index), kStackType) = type;
        Field<int32_t>(Stack(side, index), kStackSide) = sSide;
        Field<int32_t>(Stack(side, index), kStackIndex) = sIndex;
        BattleStack& st = b->stacks[size_t(side)][size_t(index)];
        st.type = type;
        st.side = sSide;
        st.sideIndex = sIndex;
    }
    void Randomize(std::mt19937& r, int stackShare, int shadeShare) {
        for (int hex = 0; hex < kHexCount; ++hex) {
            int8_t side = -1, index = 0;
            if (int(r() % 100) < stackShare) {
                side = int8_t(r() % 2);
                index = int8_t(r() % 20 == 0 ? 20 : r() % 7);  // a few stacks so the acting one turns up
            } else if (r() % 25 == 0) {
                side = int8_t(-1 - int(r() % 3));
            }
            SetCell(hex, side, index, uint8_t(r() % 9 == 0 ? (r() % 2 ? 2 : 6) : r() % 7 == 0 ? 4 : 0),
                    uint8_t(int(r() % 100) < shadeShare ? 1 + r() % 3 : 0));
        }
    }
};

std::string Hexes(const std::vector<int32_t>& v) {
    std::string s;
    for (int32_t h : v) s += " " + std::to_string(h);
    return s;
}

// The image's updateMouseGrid(hex, hexes, force) calls (the vector's begin +4, end +8).
struct GridCalls {
    std::vector<h3::ui::HdMouseGridCall> calls;
    void Trap(calltrap::Traps& traps) {
        traps.Add(kUpdateMouseGridFull, 3, Conv::Callee, [this](const Call& c) {
            h3::ui::HdMouseGridCall m;
            m.call = true;
            m.hex = c.I(0);
            const uint32_t* v = reinterpret_cast<const uint32_t*>(uintptr_t(c.A(1)));
            for (const int32_t* p = reinterpret_cast<const int32_t*>(uintptr_t(v[1]));
                 p != reinterpret_cast<const int32_t*>(uintptr_t(v[2])); ++p)
                m.hexes.push_back(*p);
            m.force = c.I(2) != 0;
            calls.push_back(m);
            return 0u;
        });
    }
};

std::string CompareCall(const std::vector<h3::ui::HdMouseGridCall>& hd, const h3::ui::HdMouseGridCall& ours) {
    if (hd.size() != (ours.call ? 1u : 0u))
        return " calls HD " + std::to_string(hd.size()) + " ours " + std::to_string(ours.call);
    if (hd.empty()) return "";
    const auto& h = hd[0];
    if (h.hex != ours.hex || h.hexes != ours.hexes || h.force != ours.force)
        return " HD (" + std::to_string(h.hex) + ":" + Hexes(h.hexes) + " f" + std::to_string(h.force) + ") ours (" +
               std::to_string(ours.hex) + ":" + Hexes(ours.hexes) + " f" + std::to_string(ours.force) + ")";
    return "";
}

struct NoWindow : h3::ui::CombatWindowHost {};

}  // namespace

// updateMouseGrid(hex, allow)'s handler 0x010b4570 against HdMouseGridHexes: the hexes of one- and two-hex acting
// stacks on both sides over random fields, the edge columns, other stacks, blocked and unshaded cells, the action
// flag and the attack shadow's statics.
TEST(HdCombat_HoverMouseGrid) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    HoverSaved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    std::mt19937 r(4121);
    int bad = 0, cases = 0, pairs = 0, cleared = 0, none = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    GridCalls grid;
    grid.Trap(traps);
    using Handler = void(__stdcall*)(void*, void*, int32_t, int32_t);
    for (int it = 0; it < 20000; ++it, ++cases) {
        HoverField f;
        f.Randomize(r, int(r() % 40), int(r() % 100));
        const int side = int(r() % 2), index = int(r() % 7);
        f.SetCurrent(side, index, r() % 2 != 0);
        At<uint32_t>(kCombatManager) = U(f.cm.data());
        int32_t hex = r() % 10 == 0 ? int32_t(r() % 200) - 5 : int32_t(r() % kHexCount);
        if (r() % 3 == 0) {  // on the acting stack's cell, or next to it
            hex = int32_t(r() % kHexCount);
            f.SetCell(hex, int8_t(side), int8_t(index), 0, 1);
            hex += int32_t(r() % 3) - 1;
        }
        const int32_t allow = r() % 2, processing = r() % 4 == 0, show = r() % 5 != 0;
        const int32_t lastCursor = r() % 3 == 0 ? -1 : int32_t(r() % 12) + 4;
        const int32_t lastHex = r() % 2 ? -1 : int32_t(r() % kHexCount);
        At<int32_t>(kProcessing) = processing;
        At<int32_t>(kShadeMoves) = show;
        HdAt(kLastCursorRva) = uint32_t(lastCursor);
        HdAt(kLastHexRva) = uint32_t(lastHex);
        grid.calls.clear();
        reinterpret_cast<Handler>(HdSod() + kMouseGridRva)(nullptr, f.cm.data(), hex, allow);
        // Ours.
        HdCombatHover h;
        h.lastCursor = lastCursor;
        h.lastHex = lastHex;
        const auto c = h3::ui::HdMouseGridHexes(h, *f.b, hex, allow != 0, processing != 0, show != 0);
        std::string d;
        if (!c)
            d = " ours refused";
        else
            d = CompareCall(grid.calls, *c);
        if (int32_t(HdAt(kLastCursorRva)) != h.lastCursor || int32_t(HdAt(kLastHexRva)) != h.lastHex) d += " statics";
        pairs += c && c->hexes.size() == 2;
        cleared += c && c->call && c->force;
        none += c && !c->call;
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " hex " + std::to_string(hex) + ":" + d);
    }
    std::printf("HdCombat_HoverMouseGrid: %d cases, %d two-hex shadows, %d forced clears, %d without a call\n", cases,
                pairs, cleared, none);
    CHECK_EQ(bad, 0);
    CHECK(pairs > 0 && cleared > 0 && none > 0);
}

// checkSetMouseDirection's handler 0x010b4a40 against HdAttackHexes: every cursor (the original's result scripted)
// for one- and two-hex stacks on even and odd rows, the statics' repeat test, lastMouseGridIndex and the return.
TEST(HdCombat_HoverAttackHexes) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    HoverSaved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    std::mt19937 r(4122);
    int bad = 0, cases = 0, calls = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    GridCalls grid;
    grid.Trap(traps);
    HoverField f;
    int32_t cursor = 0, origRet = 0, origCalls = 0;
    void* orig = traps.Thunk(3, Conv::Callee, [&](const Call&) {
        ++origCalls;
        Field<int32_t>(f.cm.data(), kCmCursor) = cursor;
        return uint32_t(origRet);
    });
    FakeHook hook(traps, orig);
    using Handler = int32_t(__stdcall*)(void*, void*, int32_t, int32_t, int32_t);
    HdCombatHover h;
    for (int it = 0; it < 20000; ++it, ++cases) {
        f.SetCurrent(int(r() % 2), int(r() % 21), r() % 2 != 0);
        At<uint32_t>(kCombatManager) = U(f.cm.data());
        const int32_t hex = r() % 4 == 0 && h.lastHex >= 0 ? h.lastHex : 18 + int32_t(r() % (kHexCount - 36));
        cursor = r() % 4 == 0 ? h.lastCursor : int32_t(r() % 16);
        origRet = int32_t(r() % 3);
        At<int32_t>(kLastMouseGrid) = 77;
        HdAt(kLastCursorRva) = uint32_t(h.lastCursor);
        HdAt(kLastHexRva) = uint32_t(h.lastHex);
        grid.calls.clear();
        origCalls = 0;
        const int32_t ret =
            reinterpret_cast<Handler>(HdSod() + kDirectionRva)(&hook, f.cm.data(), int32_t(r() % 800), 300, hex);
        f.b->lastAttackCursor = cursor;
        const auto c = h3::ui::HdAttackHexes(h, *f.b, hex);
        std::string d;
        if (!c)
            d = " ours refused";
        else
            d = CompareCall(grid.calls, *c);
        if (int32_t(HdAt(kLastCursorRva)) != h.lastCursor || int32_t(HdAt(kLastHexRva)) != h.lastHex) d += " statics";
        if (At<int32_t>(kLastMouseGrid) != -1) d += " lastMouseGridIndex";
        if (origCalls != 1 || ret != origRet) d += " original";
        calls += !grid.calls.empty();
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(it) + " hex " + std::to_string(hex) + " cursor " +
                           std::to_string(cursor) + ":" + d);
    }
    std::printf("HdCombat_HoverAttackHexes: %d cases, %d calls\n", cases, calls);
    CHECK_EQ(bad, 0);
    CHECK(calls > 0 && calls < cases);
}

// drawBackground's updateGrid handler 0x010b3a00 against HdDrawReach: the reach (setupGridForArmy scripted on both
// sides: the same shade pattern written, its inputs recorded - the stack, the tactics flag, Ctrl's emptied cells)
// darkened through a random mask into a random 800x556 battlefield, every pixel; the state put back (the shade, the
// cells' stacks and search marks, the stack, the tactics flag); the gates (the shaded moves option, a hidden battle, no
// window, no reach stack, processNextAction's flag) and the return.
TEST(HdCombat_HoverReach) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    HoverSaved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    At<uint32_t>(kRedMask) = 0xf800, At<uint32_t>(kGreenMask) = 0x07e0, At<uint32_t>(kBlueMask) = 0x001f;
    h3::ui::Bitmap16::masks = {0xf800, 0x07e0, 0x001f};
    constexpr int kW = 800, kH = 556;
    std::mt19937 r(4123);
    int bad = 0, cases = 0, drawn = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    HoverField* cur = nullptr;
    int32_t hidden = 0, origRet = 0;
    std::array<uint8_t, kHexCount> pattern{};
    std::string hdSetup;
    traps.Add(kIsQuickCombat, 0, Conv::Callee, [&](const Call&) { return uint32_t(hidden); });
    traps.Add(kSetupGridForArmy, 1, Conv::Callee, [&](const Call& c) {
        bool allEmpty = true;
        for (int hex = 0; hex < kHexCount; ++hex) allEmpty &= Field<int8_t>(cur->Cell(hex), kCellSide) == -1;
        uint8_t* army = reinterpret_cast<uint8_t*>(uintptr_t(c.A(0)));
        const int32_t off = int32_t(army - cur->Stack(0, 0));
        hdSetup = std::to_string(off / int32_t(kCmSideStride)) + "/" +
                  std::to_string((off % int32_t(kCmSideStride)) / int32_t(kCmStackStride)) + " empty " +
                  std::to_string(allEmpty) + " tactics " + std::to_string(cur->cm[kCmTactics]);
        for (int hex = 0; hex < kHexCount; ++hex) {
            cur->cm[kCmShade + uint32_t(hex)] = pattern[size_t(hex)];
            cur->Cell(hex)[kCellAvailable] = 0x5a;  // the search's marks, put back by HD
        }
        Field<uint32_t>(army, 0x4c) = 0xdeadbeef;  // the stack too
        return 0u;
    });
    void* orig = traps.Thunk(2, Conv::Callee, [&](const Call&) { return uint32_t(origRet); });
    FakeHook hook(traps, orig);
    using Handler = int32_t(__stdcall*)(void*, void*, int32_t, int32_t);
    for (int it = 0; it < 600; ++it, ++cases) {
        HoverField f;
        cur = &f;
        f.Randomize(r, 30, 30);
        for (int hex = 0; hex < kHexCount; ++hex) {
            const int16_t x = int16_t(r() % (kW - 45)), y = int16_t(r() % (kH - 52));
            Field<int16_t>(f.Cell(hex), kCellRect) = x;
            Field<int16_t>(f.Cell(hex), kCellRect + 2) = y;
            f.b->squareRect[size_t(hex)][0] = x;
            f.b->squareRect[size_t(hex)][1] = y;
            pattern[size_t(hex)] = uint8_t(r() % 3 == 0 ? 1 + r() % 3 : 0);
        }
        const int rs = int(r() % 2), ri = int(r() % 21);
        const bool haveReach = r() % 8 != 0, show = r() % 8 != 0, window = r() % 10 != 0;
        const int32_t allowed = r() % 8 == 0 ? 0 : 1, ctrl = r() % 2, tactics = r() % 3 == 0;
        hidden = r() % 10 == 0;
        origRet = int32_t(r() % 3);
        f.cm[kCmTactics] = uint8_t(tactics);
        f.b->tacticsPhase = uint8_t(tactics);
        uint8_t windowBuf[0x40] = {};
        Field<uint32_t>(f.cm.data(), kCmWindow) = window ? U(windowBuf) : 0u;
        At<uint32_t>(kCombatManager) = U(f.cm.data());
        At<int32_t>(kShadeMoves) = show;
        HdAt(kReachStackRva) = haveReach ? U(f.Stack(rs, ri)) : 0u;
        HdAt(kReachAllowedRva) = uint32_t(allowed);
        HdAt(kCtrlRva) = uint32_t(ctrl);
        // The screens and the mask.
        std::vector<uint16_t> image(size_t(kW) * kH), mine;
        for (uint16_t& p : image) p = uint16_t(r());
        mine = image;
        alignas(4) uint8_t post[0x40] = {};
        {
            const int32_t w = kW, hh = kH, pitch = kW * 2;
            void* map = image.data();
            std::memcpy(post + 0x24, &w, 4);
            std::memcpy(post + 0x28, &hh, 4);
            std::memcpy(post + 0x2c, &pitch, 4);
            std::memcpy(post + 0x30, &map, 4);
        }
        Field<uint32_t>(f.cm.data(), kCmPostGrid) = U(post);
        h3::res::Pcx8Resource maskRes("CCNSShd.pcx");
        h3::res::Pcx8& mask = maskRes.pcx;
        mask.width = mask.scanline = 48;
        mask.height = 52;
        mask.pixels.resize(48 * 52);
        for (auto& m : mask.pixels) m = r() % 3 == 0 ? 0 : uint8_t(r());
        alignas(4) uint8_t maskRef[0x40] = {};
        {
            const int32_t w = 48, hh = 52, pitch = 48;
            void* map = mask.pixels.data();
            std::memcpy(maskRef + 0x24, &w, 4);
            std::memcpy(maskRef + 0x28, &hh, 4);
            std::memcpy(maskRef + 0x2c, &pitch, 4);
            std::memcpy(maskRef + 0x30, &map, 4);
        }
        HdAt(kShadowPcxRva) = U(maskRef);
        const std::vector<uint8_t> cmBefore = f.cm;
        hdSetup.clear();
        const int32_t ret = reinterpret_cast<Handler>(HdSod() + kDrawBackgroundRva)(&hook, f.cm.data(), 1, 0);
        // Ours.
        HdCombatHover& h = HdCombatHoverState();
        h = HdCombatHover{};
        h.reach = haveReach ? StackRef{int8_t(rs), int8_t(ri)} : StackRef{};
        h.reachAllowed = allowed;
        h.ctrl = ctrl != 0;
        Battle& b = *f.b;
        b.field.hidden = hidden != 0;
        h3::ui::CombatScreen s;
        s.prefs.shadeLevel = show;
        NoWindow host;
        s.window = window ? &host : nullptr;
        s.postGrid = std::make_unique<h3::ui::Bitmap16>();
        s.postGrid->Reference(kW, kH, kW * 2, mine.data());
        s.hdReachShadow = &maskRes;
        const std::array<uint8_t, kHexCount> shadeBefore = b.gridShade, availableBefore = b.availableLeft;
        const std::array<int8_t, kHexCount> sideBefore = b.field.cellSide;
        const int32_t countBefore = haveReach ? b.At(h.reach).count : 0;
        std::string ourSetup;
        const bool ok = h3::ui::HdDrawReach(s, b, [&](StackRef st) -> std::optional<bool> {
            bool allEmpty = true;
            for (int hex = 0; hex < kHexCount; ++hex) allEmpty &= b.field.cellSide[size_t(hex)] == -1;
            ourSetup = std::to_string(st.side) + "/" + std::to_string(st.index) + " empty " +
                       std::to_string(allEmpty) + " tactics " + std::to_string(b.tacticsPhase);
            b.gridShade = pattern;
            b.availableLeft.fill(0x5a);
            b.At(st).count = 12345;
            return true;
        });
        s.hdReachShadow = nullptr;  // not the screen's to free
        std::string d;
        const int32_t oursRet = hidden && show ? 1 : origRet;
        if (ret != oursRet) d += " return " + std::to_string(ret);
        if (!ok) d += " ours refused";
        if (hdSetup != ourSetup) d += " setup HD [" + hdSetup + "] ours [" + ourSetup + "]";
        if (f.cm != cmBefore) d += " HD's state not put back";
        if (b.gridShade != shadeBefore || b.availableLeft != availableBefore || b.field.cellSide != sideBefore ||
            b.tacticsPhase != uint8_t(tactics) || (haveReach && b.At(h.reach).count != countBefore))
            d += " ours' state not put back";
        for (size_t i = 0; i < image.size(); ++i)
            if (image[i] != mine[i]) {
                d += " pixel (" + std::to_string(i % kW) + ", " + std::to_string(i / kW) + ")";
                break;
            }
        drawn += !hdSetup.empty();
        if (!d.empty() && ++bad <= 10) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ":" + d);
    }
    HdCombatHoverState() = HdCombatHover{};
    std::printf("HdCombat_HoverReach: %d cases, %d drawn\n", cases, drawn);
    CHECK_EQ(bad, 0);
    CHECK(drawn > 0 && drawn < cases);
}

// main's handler 0x010b3e70 (its hover arms) with the helper 0x010b3cb0 against HdHoverMainArms + HdSetReach: Ctrl /
// Shift downs and ups, mouse moves (the reach following the pointer), tactics clicks (the Wait sent until the stack
// acts) and tactics moves (the arrow), over random fields, quick combat, the computer's turn, the window, the tactics
// phase and its local human. Compared: main's return, the messages the original main got (with lastMouseGridIndex at
// each), HD's reach stack / key / Ctrl, the redraws (old hexes emptied, the background flag, resetLimitCreature,
// drawFrame's arguments), the screen updates and the pointer.
TEST(HdCombat_HoverMainArms) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    HoverSaved saved;
    h3::mod::Current().hd.extCombatMgr = true;
    std::mt19937 r(4124);
    int bad = 0, cases = 0, picks = 0, arrows = 0, reaches = 0;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    HoverField* cur = nullptr;
    int32_t mouseX = 0, mouseY = 0, computer = 0, localHuman = 0, mainRet = 1;
    std::vector<std::string> log;
    std::vector<uint8_t> game(kGameSize, 0), wm(0x100, 0);
    At<uint32_t>(kGame) = U(game.data());
    At<uint32_t>(kWindowManager) = U(wm.data());
    traps.Add(kMouseCoords, 2, Conv::Callee, [&](const Call& c) {
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(0))) = mouseX;
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(1))) = mouseY;
        return 0u;
    });
    traps.Add(kIsQuickCombat, 0, Conv::Callee, [&](const Call&) { return 0u; });
    traps.Add(kIsComputerArmy, 1, Conv::Callee, [&](const Call&) { return uint32_t(computer); });
    traps.Add(kIsLocalHumanRec, 0, Conv::Callee, [&](const Call&) { return uint32_t(localHuman); });
    traps.Add(kResetLimitCreature, 0, Conv::Callee, [&](const Call&) {
        log.push_back("redraw old " + std::to_string(At<uint32_t>(kOldHexes + 4)) + " bg " +
                      std::to_string(Field<int32_t>(cur->cm.data(), kCmBackgroundDrawn)));
        return 0u;
    });
    traps.Add(kDrawFrame, 6, Conv::Callee, [&](const Call& c) {
        log.push_back("frame " + std::to_string(c.I(0)) + std::to_string(c.I(1)) + std::to_string(c.I(2)) +
                      std::to_string(c.I(3)) + std::to_string(c.I(4)) + std::to_string(c.I(5)));
        return 0u;
    });
    traps.Add(kRedraw, 4, Conv::Callee, [&](const Call& c) {
        log.push_back("update " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1)));
        return 0u;
    });
    traps.Add(kSetCursor, 2, Conv::Callee, [&](const Call& c) {
        log.push_back("pointer " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1)));
        return 0u;
    });
    traps.Add(kWritePrefs, 0, Conv::Callee, [&](const Call&) { return 0u; });
    // HD's off-screen swap 0x010ca1e0 (not trappable: Traps patch the image only) works on the window manager's
    // screen bitmap (+0x40): a small stand-in (HD keeps a copy of it for the process).
    std::vector<uint16_t> screenPixels(16 * 16, 0);
    alignas(4) uint8_t screenBitmap[0x40] = {};
    {
        const int32_t w = 16, hh = 16, pitch = 32;
        void* map = screenPixels.data();
        std::memcpy(screenBitmap + 0x24, &w, 4);
        std::memcpy(screenBitmap + 0x28, &hh, 4);
        std::memcpy(screenBitmap + 0x2c, &pitch, 4);
        std::memcpy(screenBitmap + 0x30, &map, 4);
    }
    Field<uint32_t>(wm.data(), 0x40) = U(screenBitmap);
    auto msgText = [](const uint32_t* m) {
        return "main " + std::to_string(m[0]) + " " + std::to_string(int32_t(m[1])) + " " +
               std::to_string(int32_t(m[2])) + " " + std::to_string(int32_t(m[4])) + " " + std::to_string(int32_t(m[5]));
    };
    void* orig = traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        const uint32_t* m = reinterpret_cast<const uint32_t*>(uintptr_t(c.A(0)));
        log.push_back(msgText(m) + " grid " + std::to_string(At<int32_t>(kLastMouseGrid)));
        // The placement's Wait: the next stack of the side acts.
        if (m[0] == 0x200 && m[1] == 0xd && m[2] == 0x8fc) {
            const int32_t next = (Field<int32_t>(cur->cm.data(), kCmMonIndex) + 1) % 7;
            Field<int32_t>(cur->cm.data(), kCmMonIndex) = next;
        }
        return uint32_t(mainRet);
    });
    FakeHook hook(traps, orig);
    using Handler = int32_t(__stdcall*)(void*, void*, void*);
    HdCombatHover h;
    uint8_t windowBuf[0x40] = {};
    for (int it = 0; it < 12000; ++it, ++cases) {
        HoverField f;
        cur = &f;
        f.Randomize(r, 45, 0);
        const int side = int(r() % 2);
        f.SetCurrent(side, int(r() % 7), false);
        for (int s = 0; s < 2; ++s)
            for (int i = 0; i < 21; ++i) {
                const int32_t type = r() % 10 == 0 ? int32_t(0x91 + r() % 6) : int32_t(r() % 140);
                // The stacks' own index fields stay in 0..6, which the scripted Wait cycles through.
                f.SetStack(s, i, type, r() % 12 == 0 ? 1 - s : s, r() % 12 == 0 ? int32_t(r() % 7) : i % 7);
            }
        const int32_t activeSide = r() % 6 == 0 ? 1 - side : side;
        Field<int32_t>(f.cm.data(), kCmSide) = activeSide;
        f.b->currentActiveSide = activeSide;
        const int32_t tactics = r() % 2, quick = r() % 6 == 0;
        f.cm[kCmTactics] = uint8_t(tactics);
        f.b->tacticsPhase = uint8_t(tactics);
        localHuman = r() % 4 != 0;
        f.b->localHuman[size_t(activeSide)] = uint8_t(localHuman);
        Field<int32_t>(f.cm.data(), kCmOwners + uint32_t(activeSide) * 4) = int32_t(r() % 8);
        computer = r() % 6 == 0;
        // No window only where the tactics arms do not run (HD reads the window's position there unchecked).
        const bool tacticsArms = quick == 0 && tactics && localHuman;
        const bool show = r() % 6 != 0, window = tacticsArms || r() % 10 != 0;
        Field<uint32_t>(f.cm.data(), kCmWindow) = window ? U(windowBuf) : 0u;
        Field<int32_t>(f.cm.data(), kCmBackgroundDrawn) = 1;
        At<uint32_t>(kCombatManager) = U(f.cm.data());
        At<int32_t>(kShadeMoves) = show;
        At<int32_t>(kQuickCombat) = quick;
        At<int32_t>(kLastMouseGrid) = 55;
        // The cell under the pointer: often an own stack.
        // Not over the heroes, the keep or the upper tower: the image's rectangles for them (getGridIndex's
        // s_leftHeroLimits .. s_upperTowerLimits, built by the exe's static initializers) are empty on the stand,
        // whose image never ran its CRT start-up, so there the image gives the cell under them.
        int32_t pointerHex = 0;
        do {
            mouseX = int32_t(r() % 800), mouseY = int32_t(r() % 600);
            pointerHex = h3::combat::GridIndex(mouseX, mouseY);
        } while (pointerHex >= h3::combat::kHexAttackerHero);
        if (pointerHex >= 1 && pointerHex <= 0xb9 && r() % 2)
            f.SetCell(pointerHex, int8_t(activeSide), int8_t(r() % 7), 0, 0);
        // HD's state carried over (a key may be down from an earlier case).
        HdAt(kReachStackRva) = h.reach.Null() ? 0u : U(f.Stack(h.reach.side, h.reach.index));
        HdAt(kKeyDownRva) = h.keyDown;
        HdAt(kCtrlRva) = h.ctrl;
        uint32_t msg[8] = {};
        const int kind = int(r() % 6);
        const int32_t keys[] = {0x1d, 0x2a, 0x1d, 0x2a, 0x11};
        if (kind <= 1) {
            msg[0] = kind == 0 ? 1u : 2u;
            msg[1] = uint32_t(keys[r() % 5]);
        } else if (kind <= 3) {
            msg[0] = 4;
        } else {
            msg[0] = 0x200;
            msg[1] = r() % 4 == 0 ? 0xd : 0xc;
            msg[2] = r() % 3;
        }
        msg[4] = uint32_t(mouseX), msg[5] = uint32_t(mouseY);
        mainRet = int32_t(r() % 2);  // not 2: the end-of-battle part is the quick finish test's
        log.clear();
        std::memset(reinterpret_cast<void*>(uintptr_t(kOldHexes)), 0, 16);
        const int32_t ret = reinterpret_cast<Handler>(HdSod() + kMainRva)(&hook, f.cm.data(), msg);
        const std::vector<std::string> hdLog = log;
        const int32_t hdLastGrid = At<int32_t>(kLastMouseGrid);
        const uint32_t hdReach = HdAt(kReachStackRva);
        // Ours: the same arms; the original main follows when nothing returned (the Q part does nothing here).
        log.clear();
        int32_t ourLastGrid = 55;
        Battle& b = *f.b;
        b.field.hidden = false;
        h3::ui::HdHoverMainHost host;
        host.mouseCoords = [&](int32_t& x, int32_t& y) { x = mouseX, y = mouseY; };
        host.setReach = [&](int32_t x, int32_t y) -> std::optional<bool> {
            const auto changed = h3::ui::HdSetReach(h, b, x, y, show, window,
                                                    [&]() -> std::optional<bool> { return computer != 0; });
            if (changed && *changed) {
                log.push_back("redraw old 0 bg 0");
                log.push_back("frame 100010");
            }
            return changed;
        };
        host.resetMouseGridIndex = [&] { ourLastGrid = -1; };
        host.original = [&](h3::ui::Message& m) {
            const uint32_t mm[8] = {uint32_t(m.id), uint32_t(m.codeX), uint32_t(m.codeY), uint32_t(m.qualifier),
                                    uint32_t(m.mouseX), uint32_t(m.mouseY), 0, 0};
            log.push_back(msgText(mm) + " grid " + std::to_string(ourLastGrid));
            if (m.id == 0x200 && m.codeX == 0xd && m.codeY == 0x8fc) b.currentMonIndex = (b.currentMonIndex + 1) % 7;
            return int(mainRet);
        };
        host.updateScreen = [&] { log.push_back("update 0 0"); };
        host.setPointer = [&](int32_t frame, int32_t set) {
            log.push_back("pointer " + std::to_string(frame) + " " + std::to_string(set));
        };
        h3::ui::Message m;
        m.id = int32_t(msg[0]), m.codeX = int32_t(msg[1]), m.codeY = int32_t(msg[2]);
        m.mouseX = mouseX, m.mouseY = mouseY;
        const h3::ui::HdHoverResult res = h3::ui::HdHoverMainArms(h, b, quick, m, host);
        int32_t ourRet = res.ret;
        if (res.step == h3::ui::HdHoverStep::Continue) {
            h3::ui::Message again = m;
            ourRet = host.original(again);
        }
        std::string d;
        if (res.step == h3::ui::HdHoverStep::Refused) d += std::string(" ours refused: ") + res.what;
        if (ret != ourRet) d += " return HD " + std::to_string(ret) + " ours " + std::to_string(ourRet);
        if (hdLog != log) {
            d += " log HD [";
            for (auto& s : hdLog) d += s + "; ";
            d += "] ours [";
            for (auto& s : log) d += s + "; ";
            d += "]";
        }
        const uint32_t ourReach = h.reach.Null() ? 0u : U(f.Stack(h.reach.side, h.reach.index));
        if (hdReach != ourReach) d += " reach";
        if ((HdAt(kKeyDownRva) != 0) != h.keyDown || (HdAt(kCtrlRva) != 0) != h.ctrl) d += " key";
        if (hdLastGrid != ourLastGrid) d += " lastMouseGridIndex";
        bool picked = false, arrow = false;
        for (const std::string& s : log) {
            picked |= s.find(" 2300 ") != std::string::npos;
            arrow |= s == "pointer 0 0";
        }
        picks += picked;
        arrows += arrow;
        reaches += !h.reach.Null();
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(it) + " msg " + std::to_string(msg[0]) + "/" + std::to_string(msg[1]) +
                           ":" + d);
        // HD's state is the next case's start: keep ours in step with it if they differ.
        h.keyDown = HdAt(kKeyDownRva) != 0;
        h.ctrl = HdAt(kCtrlRva) != 0;
    }
    std::printf("HdCombat_HoverMainArms: %d cases, %d tactics picks, %d arrows, %d with a reach\n", cases, picks,
                arrows, reaches);
    CHECK_EQ(bad, 0);
    CHECK(picks > 0 && arrows > 0 && reaches > 0);
}

// processNextAction's guard (0x010b3c20's effect): the reach flag cleared inside a shown battle's action with the
// option on and put back after; untouched otherwise.
TEST(HdCombat_HoverActionGuard) {
    HdCombatHover saved = HdCombatHoverState();
    const h3::mod::Options options = h3::mod::Current();
    auto b = std::make_unique<Battle>();
    for (int on = 0; on <= 1; ++on)
        for (int hidden = 0; hidden <= 1; ++hidden)
            for (int start = 0; start <= 2; ++start) {
                h3::mod::Current().hd.extCombatMgr = on != 0;
                b->field.hidden = hidden != 0;
                HdCombatHoverState().reachAllowed = start;
                {
                    const HdActionGuard g(*b);
                    CHECK_EQ(HdCombatHoverState().reachAllowed, on && !hidden ? 0 : start);
                }
                CHECK_EQ(HdCombatHoverState().reachAllowed, start);
            }
    HdCombatHoverState() = saved;
    h3::mod::Current() = options;
}
