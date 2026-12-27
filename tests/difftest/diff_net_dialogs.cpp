// The network game's dialogs (h3/ui/net_dialogs: homm3-decomp remote.cpp's CAnimatedDlg, the three waits,
// CGameTransferSmack and CGameTransferDlg) against the image's on the screens' stand (screen_stand.h):
//   Diff_NetDialogs_Animated - CAnimatedDlg of random texts, creatures and sequences: the window's size and the
//     animation's place (calcDimensions / calcSpriteDimensions), the widgets, the screen when opened (drawWindow:
//     the frame's colours, drawSprite), then animation ticks at random times (tickAnimation's frame, time and redraw);
//   Diff_NetDialogs_Waits - waitForReadyToPlayMsg (every seat ready: nothing; else the wait and the host's
//     CAllReadyToPlayMsg), CLevelPickWaitDlg::waitForLevels and CWaitForRemoteBattleDlg::wait run modally: the
//     random creature (sRand / sRandom), the screens and blits, the transmissions. Their message loops' network part
//     is Diff_NetGame's: here the image's handleMessage is replaced by the animation's tick and an exit after a random
//     number of messages, ours by the same through NetStep;
//   Diff_NetDialogs_Transfer - CGameTransferDlg's window (calcDimensions with the video's place) and
//     CGameTransferSmack's start, percentages, screen saves and restores, stop and destructor: the video calls
//     (recorded on both sides), the text over the frame, the screens and blits.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <vector>

#include "difftest/net_stub_host.h"
#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "difftest/rng_trace.h"
#include "h3/ui/net_dialogs.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::ui;
namespace res = h3::res;

namespace {
namespace nd {  // GOG addresses
constexpr uistand::GogAddr kAnimatedCtor = 0x554a50, kAnimatedSetup = 0x554b10, kTick = 0x554e10, kAnimatedHandle = 0x554d90;
constexpr uistand::GogAddr kWaitReady = 0x554f10, kReadyHandle = 0x555190;
constexpr uistand::GogAddr kLevelCtor = 0x556ab0, kWaitForLevels = 0x556ba0, kLevelHandle = 0x556c20;
constexpr uistand::GogAddr kBattleCtor = 0x556f20, kBattleWait = 0x557090, kBattleHandle = 0x5570f0;
constexpr uistand::GogAddr kExitDialog = 0x490b20, kTextDialogSetup = 0x490820;
constexpr uistand::GogAddr kSmackCtor = 0x557410, kSmackDtor = 0x557430, kSmackSetup = 0x557460, kSmackStart = 0x557480,
                   kSmackPct = 0x5574b0, kSmackStop = 0x5575e0, kSmackSave = 0x557600, kSmackRestore = 0x5576b0;
constexpr uistand::GogAddr kTransferCtor = 0x557720;
constexpr uistand::GogAddr kOpenSmacker = 0x598af0, kDrawSmacker = 0x598e80, kCloseSmacker = 0x599050, kGotoSmacker = 0x5990a0;
constexpr uistand::GogAddr kMemberTransmit = 0x553220;
constexpr uistand::GogAddr kTransmit = 0x5545f0, kDPlay = 0x69d808, kDPlayVtable = 0x640d04, kRandomSeed = 0x67fb94;
constexpr uistand::GogAddr kMediumFont = 0x698a0c, kGeneralTextPtr = 0x6a5d5c;
constexpr uistand::GogAddr kAddWindow = 0x6023b0, kRemoveWindow = 0x6024a0;
constexpr ref::Addr kSrand = {0x61841f, 0x6174af}, kRand = {0x61842c, 0x6174bc};  // ENG addresses (the CRT)
}  // namespace nd

template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// An image resource's release (vftable slot 1: the resource manager's dereference).
void RefRelease(void* res) {
    if (!res) return;
    const uint32_t vt = Rd<uint32_t>(static_cast<const uint8_t*>(res), 0);
    ref::CallThis<void>(Rd<uint32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(vt)), 4), res);
}

void RefDestroy(void* obj) {
    const uint32_t vt = Rd<uint32_t>(static_cast<const uint8_t*>(obj), 0);
    ref::CallThis<void*>(Rd<uint32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(vt)), 0), obj, 0);
}

// The calls both sides make outside the dialogs.
std::vector<std::string> g_refCalls, g_myCalls;
void __fastcall RefOpenSmacker(int id, int x, int y, int w, int h, int loop, int a7, int a8) {
    g_refCalls.push_back("open " + std::to_string(id) + " " + std::to_string(x - uistand::CanvasX()) + "," +
                         std::to_string(y - uistand::CanvasY()) + " " +
                         std::to_string(w) + "x" + std::to_string(h) + " " + std::to_string(loop) + " " +
                         std::to_string(a7 & 0xff) + " " + std::to_string(a8 & 0xff));
}
void __fastcall RefGotoSmacker(uint32_t frame) { g_refCalls.push_back("goto " + std::to_string(frame)); }
void __cdecl RefDrawSmacker() { g_refCalls.push_back("draw"); }
void __cdecl RefCloseSmacker() { g_refCalls.push_back("close"); }
// transmitRemoteData GOG 0x5545f0: the message in ECX, toWho in EDX, the two flags on the stack (ret 8).
int __fastcall RefTransmit(const h3::net::NetMsg* msg, int toWho, int compress, int guaranteed) {
    g_refCalls.push_back("transmit " + std::to_string(msg->subType) + " to " + std::to_string(toWho) + " " +
                         std::to_string(compress & 0xff) + std::to_string(guaranteed & 0xff));
    return 1;
}
// CDPlayHeroes::transmitRemoteData GOG 0x553220 (thiscall: the message, toWho, the two flags): the free wrapper's
// g_remoteOn / g_dPlay guard is inlined into the waits, which call the member.
int __fastcall RefMemberTransmit(void*, void*, const h3::net::NetMsg* msg, int toWho, int compress, int guaranteed) {
    return RefTransmit(msg, toWho, compress, guaranteed);
}
class MyVideo : public TransferVideo {
public:
    void Open(int id, int x, int y, int w, int h, int loop, bool a7, bool a8) override {
        g_myCalls.push_back("open " + std::to_string(id) + " " + std::to_string(x) + "," + std::to_string(y) + " " +
                            std::to_string(w) + "x" + std::to_string(h) + " " + std::to_string(loop) + " " +
                            std::to_string(int(a7)) + " " + std::to_string(int(a8)));
    }
    void Goto(uint32_t frame) override { g_myCalls.push_back("goto " + std::to_string(frame)); }
    void DrawFrame() override { g_myCalls.push_back("draw"); }
    void Close() override { g_myCalls.push_back("close"); }
};
class MyHost : public nettest::StubNetGameHost {
public:
    bool host = false;
    bool remoteOn = false;
    bool IsHost() override { return host; }
    // transmitRemoteData: nothing outside a network game (g_remoteOn) or without a session.
    int32_t Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) override {
        if (!remoteOn) return 0;
        g_myCalls.push_back("transmit " + std::to_string(msg->subType) + " to " + std::to_string(toWho) + " " +
                            std::to_string(int(compress)) + std::to_string(int(guaranteed)));
        return 1;
    }
};

// The image's wait handlers: the animation's tick, then an exit after g_exitAfter messages.
int g_exitAfter = 1, g_refHandled = 0, g_myHandled = 0;
int __fastcall RefWaitHandle(void* self, void*, void* msg) {
    ref::CallThis<void>(nd::kTick, self);  // (their handlers call tickAnimation, not CAnimatedDlg's own)
    if (++g_refHandled >= g_exitAfter) return ref::CallThis<int>(nd::kExitDialog, self, msg);
    return 0;
}
template <class Base>
class TestWait : public Base {
public:
    using Base::Base;
    int NetStep() override { return ++g_myHandled >= g_exitAfter ? 1 : 0; }
};

// The common stand of the three tests.
struct Stand {
    scrstand::Screens s;
    NetDialogWorld world;
    h3::Random rng;
    int32_t seed = 0;
    std::vector<std::string> sprites;
    res::Font* medium = nullptr;
    uint32_t savedFont = 0;
    Stand() {
        if (!s.Ok()) return;
        for (const auto& c : s.port.db.creatures) sprites.push_back(c.defName);
        medium = s.st.ui.GetFont("medfont.fnt");
        uint32_t& font = uistand::At<uint32_t>(nd::kMediumFont);
        savedFont = font;
        if (!font) {
            ownFont = uistand::Stand::RefGetFont("medfont.fnt");
            s.st.SetGlobal(nd::kMediumFont, uint32_t(uintptr_t(ownFont)));
        }
        world.general = [this](int line) { return s.world.General(line); };
        world.creatureSprites = &sprites;
        world.rng = &rng;
        world.randomSeed = &seed;
        world.mediumFont = medium;
    }
    ~Stand() {
        if (medium) s.st.ui.Dispose(medium);
        RefRelease(ownFont);  // the image's cache keeps no reference of ours (later tests count them)
    }
    void* ownFont = nullptr;
    // The seats (human or not) and the local player on both sides.
    void Players(std::mt19937& r) {
        int last = 0;
        for (int p = 0; p < 8; ++p) {
            const uint8_t human = r() % 3 == 0;
            s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0xe2] = human;
            s.game.players[size_t(p)].human = human;
            if (human) last = p;
        }
        (void)last;
        // game::getLocalPlayerGamePos outside the hot seat: g_localGamePos.
        const int local = int(r() % 8);
        uistand::At<int32_t>(scrstand::g::kLocalGamePos) = local;
        world.localPlayer = local;
    }
    // The image's rand and seed against ours.
    std::string Rng() {
        std::string d;
        if (uistand::At<int32_t>(nd::kRandomSeed) != seed) d += "g_randomSeed ";
        if (!rngtrace::SameRng(nd::kRand, rng)) d += "rand ";
        return d;
    }
    std::string Calls() {
        if (g_refCalls == g_myCalls) return "";
        std::string d = "calls:";
        for (const auto& c : g_refCalls) d += " [" + c + "]";
        d += " vs";
        for (const auto& c : g_myCalls) d += " [" + c + "]";
        return d;
    }
};

std::string RandomText(std::mt19937& r) {
    static const char* const kWords[] = {"Waiting", "for", "other", "players", "to", "be", "ready", "...", "{The}",
                                         "battle", "\xC7\xE0\xEC\xEE\xEA", "level", "up"};
    std::string text;
    const int words = Between(r, 1, 30);
    for (int k = 0; k < words; ++k) {
        if (k) text += r() % 9 == 0 ? "\n" : " ";
        text += kWords[r() % (sizeof kWords / sizeof kWords[0])];
    }
    return text;
}

}  // namespace

TEST(Diff_NetDialogs_Animated) {
    Stand t;
    if (!t.s.Ok()) SKIP("GOG with game data only");
    scrstand::Screens& s = t.s;
    std::mt19937 r(554);
    int bad = 0, cases = 0, ticks = 0, frames = 0;
    for (int c = 0; c < test::Cases(120) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        t.Players(r);
        const int creature = scrstand::RealCreature(s.port, Between(r, 0, 140));
        const std::string name = t.sprites[size_t(creature)];
        res::Def* def = s.st.ui.GetSprite(name.c_str());
        if (!def) continue;
        std::vector<int> seqs;
        for (int q = 0; q < 24; ++q)
            if (SpriteFrames(*def, q) > 0) seqs.push_back(q);
        s.st.ui.Dispose(def);
        if (seqs.empty()) continue;
        const int seq = seqs[r() % seqs.size()];
        std::string text = RandomText(r);
        // UI round 11: one case in four with the text's first word only (no draw: the case number) - a box narrower
        // than the creature's frames (calcDimensions' widening arm, GOG 0x554c7f).
        if (c % 4 == 1) text = text.substr(0, text.find_first_of(" \n"));
        void* refFont = uistand::Stand::RefGetFont("medfont.fnt");
        std::vector<uint8_t> refWin(0x80, 0);
        ref::CallThis<void*>(nd::kAnimatedCtor, static_cast<void*>(refWin.data()));
        ref::CallThis<int>(nd::kAnimatedSetup, static_cast<void*>(refWin.data()), text.c_str(), refFont, name.c_str(), seq);
        AnimatedDialog mine(s.st.ui, t.world);
        mine.SetupAnimated(text.c_str(), t.medium, name.c_str(), seq);
        std::string d;
        const uint8_t* rw = refWin.data();
        if (Rd<int32_t>(rw, 0x18) - uistand::CanvasX() != mine.x || Rd<int32_t>(rw, 0x1c) - uistand::CanvasY() != mine.y || Rd<int32_t>(rw, 0x20) != mine.width ||
            Rd<int32_t>(rw, 0x24) != mine.height)
            d += "window " + std::to_string(Rd<int32_t>(rw, 0x18)) + "," + std::to_string(Rd<int32_t>(rw, 0x1c)) + " " +
                 std::to_string(Rd<int32_t>(rw, 0x20)) + "x" + std::to_string(Rd<int32_t>(rw, 0x24)) + " vs " +
                 std::to_string(mine.x) + "," + std::to_string(mine.y) + " " + std::to_string(mine.width) + "x" +
                 std::to_string(mine.height) + " ";
        if (Rd<int32_t>(rw, 0x5c) != mine.spriteX || Rd<int32_t>(rw, 0x60) != mine.spriteY) d += "sprite place ";
        const bool inside = mine.x >= 0 && mine.y >= 0 && mine.x + mine.width <= 790 && mine.y + mine.height <= 590;
        if (d.empty() && inside) {
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            ref::CallThis<void>(nd::kAddWindow, static_cast<void*>(s.st.refWm), static_cast<void*>(refWin.data()), -1, 1);
            uistand::g_clock = clock0;
            s.st.wm->AddWindow(&mine, -1, true);
            d += s.Compare();
            for (int k = Between(r, 1, 12); k > 0 && d.empty(); --k) {
                uistand::g_clock += uint32_t(Between(r, 0, 400));
                // Now and then more than 25 days after the last frame: HD+ compares without a sign in tickAnimation
                // alone, not in the copy of it inside CAnimatedDlg::handleMessage.
                const bool byMessage = (k + c) % 2 != 0;
                if ((k + c) % 5 == 0) uistand::g_clock += 0x90000000u;
                const uint32_t c0 = uistand::g_clock;
                Message message;
                uint8_t refMessage[0x20] = {};
                if (byMessage) ref::CallThis<int>(nd::kAnimatedHandle, static_cast<void*>(refWin.data()), static_cast<void*>(refMessage));
                else ref::CallThis<void>(nd::kTick, static_cast<void*>(refWin.data()));
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                if (byMessage) mine.HandleMessage(message);
                else mine.TickAnimation();
                ++ticks;
                if (c1 != uistand::g_clock) d += "clock ";
                if (Rd<int32_t>(rw, 0x64) != mine.spriteFrame || Rd<uint32_t>(rw, 0x58) != mine.lastTick)
                    d += "frame " + std::to_string(Rd<int32_t>(rw, 0x64)) + " vs " + std::to_string(mine.spriteFrame) + " ";
                frames += mine.spriteFrame != 0;
                d += s.Compare();
            }
            ref::CallThis<void>(nd::kRemoveWindow, static_cast<void*>(s.st.refWm), static_cast<void*>(refWin.data()));
            s.st.wm->RemoveWindow(&mine);
            if (d.empty()) d += s.Compare();
        }
        RefDestroy(refWin.data());
        RefRelease(refFont);
        ++cases;
        if (s.Refused()) continue;
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (" + name + " seq " + std::to_string(seq) + "): " + d);
    }
    std::printf("  %d animated dialogs, %d ticks (%d past the first frame)\n", cases, ticks, frames);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_NetDialogs_Waits) {
    Stand t;
    if (!t.s.Ok()) SKIP("GOG with game data only");
    scrstand::Screens& s = t.s;
    s.st.Patch(nd::kTransmit, uistand::Jump(nd::kTransmit, reinterpret_cast<const void*>(&RefTransmit)));
    s.st.Patch(nd::kMemberTransmit, uistand::Jump(nd::kMemberTransmit, reinterpret_cast<const void*>(&RefMemberTransmit)));
    for (uint32_t h : {nd::kReadyHandle, nd::kLevelHandle, nd::kBattleHandle})
        s.st.Patch(h, uistand::Jump(h, reinterpret_cast<const void*>(&RefWaitHandle)));
    alignas(4) static uint8_t refDPlay[0x100];
    std::memset(refDPlay, 0, sizeof refDPlay);
    scrstand::Put32(refDPlay, nd::kDPlayVtable);
    s.st.SetGlobal(nd::kDPlay, uint32_t(uintptr_t(refDPlay)));
    h3::net::NetGameState net;
    MyHost host;
    std::mt19937 r(1612);
    int bad = 0, cases = 0, ready = 0, transmits = 0;
    int kinds[3] = {};
    for (int c = 0; c < test::Cases(90) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        t.Players(r);
        g_refCalls.clear();
        g_myCalls.clear();
        g_exitAfter = Between(r, 1, 6);
        g_refHandled = g_myHandled = 0;
        host.host = r() % 2 != 0;
        refDPlay[0x56] = host.host;
        host.remoteOn = r() % 3 != 0;
        uistand::At<int32_t>(scrstand::g::kRemoteOn) = host.remoteOn ? 1 : 0;
        const int kind = int(r() % 3);
        if (std::getenv("H3_TRACE")) std::fprintf(stderr, "case %d kind %d exit after %d\n", c, kind, g_exitAfter);
        ++kinds[kind];
        const uint32_t clock0 = uint32_t(r());
        const uint32_t rand0 = uint32_t(r());
        ref::CallCdecl<void>(nd::kSrand, rand0);
        t.rng.Seed(rand0);
        const int32_t seed0 = int32_t(r());
        uistand::At<int32_t>(nd::kRandomSeed) = seed0;
        t.seed = seed0;
        s.escapeWhenDone = true;
        std::string d;
        // Every ready wait and one level-up wait in three: a handler is already installed in g_dPlay (+0xf0; a CNetMsgHandlerPause with a latch
        // and a parked message, net-leftovers): the waits park it, install their own and give it back through
        // CNetMsgHandler::copy (0x555150; CLevelPickWaitDlg's constructor at 0x556b2e..). Its swap is not seen
        // outside: g_dPlay's handler must be the parked one again. Its own stream.
        alignas(4) static uint8_t parked[0x10];
        alignas(4) static uint8_t token[4];
        const bool withParked = kind == 0 || (kind == 1 && (uint32_t(c) * 2654435761u >> 9) % 3 == 0);
        {
            const uint32_t fields[4] = {uistand::GogAddr(0x640f04), uint32_t(c & 1), uint32_t(uintptr_t(token)), 0};
            std::memcpy(parked, fields, sizeof fields);
            scrstand::Put32(refDPlay + 0xf0, withParked ? uint32_t(uintptr_t(parked)) : 0u);
        }
        if (kind == 0) {
            const int local = int(r() % 8);
            uistand::At<int32_t>(scrstand::g::kLocalGamePos) = local;
            net.localGamePos = local;
            t.world.localPlayer = local;
            // UI round 11: every third case (no draw) the local player the only human: everyone is ready at once and
            // the wait gives the parked handler back at once (CNetMsgHandler::copy, GOG 0x555018).
            if (c % 3 == 1)
                for (int p = 0; p < 8; ++p)
                    if (p != local) {
                        s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0xe2] = 0;
                        s.game.players[size_t(p)].human = 0;
                    }
            for (int p = 0; p < 8; ++p)
                net.players[size_t(p)][h3::net::player_field::kIsHuman] =
                    s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0xe2];
            t.world.net = &net;
            t.world.netHost = &host;
            uistand::g_clock = clock0;
            ref::CallCdecl<void>(nd::kWaitReady);
            uistand::g_clock = clock0;
            TestWait<WaitForReadyPlayersDialog> dialog(s.st.ui, t.world);
            WaitForReadyToPlayMsg(dialog);
            if (g_refHandled == 0 && g_myHandled == 0) ++ready;
            t.world.net = nullptr;
            t.world.netHost = nullptr;
        } else if (kind == 1) {
            const int fromWho = Between(r, -1, 7);
            std::vector<uint8_t> refWin(0x98, 0);
            uistand::g_clock = clock0;
            ref::CallThis<void*>(nd::kLevelCtor, static_cast<void*>(refWin.data()));
            ref::CallThis<void>(nd::kWaitForLevels, static_cast<void*>(refWin.data()), fromWho);
            const int32_t refFrom = Rd<int32_t>(refWin.data(), 0x78);
            const uint8_t refDropped = refWin[0x8c];
            RefDestroy(refWin.data());
            uistand::g_clock = clock0;
            TestWait<LevelPickWaitDialog> dialog(s.st.ui, t.world);
            dialog.WaitForLevels(fromWho);
            if (refFrom != dialog.state.fromWho || refDropped != dialog.state.playerDropped) d += "the wait's fields ";
        } else {
            const int pos = Between(r, 0, 7);
            std::vector<uint8_t> refWin(0xbe0, 0);
            uistand::g_clock = clock0;
            ref::CallThis<void*>(nd::kBattleCtor, static_cast<void*>(refWin.data()));
            ref::CallThis<void>(nd::kBattleWait, static_cast<void*>(refWin.data()), pos);
            const int32_t refPos = Rd<int32_t>(refWin.data(), 0x78);
            const uint8_t refReceived = refWin[0xbd0];
            RefDestroy(refWin.data());
            uistand::g_clock = clock0;
            TestWait<RemoteBattleWaitDialog> dialog(s.st.ui, t.world);
            dialog.Wait(pos);
            if (refPos != dialog.state.playerPos || refReceived != dialog.state.combatInitMsgReceived)
                d += "the wait's fields ";
        }
        if (withParked) {
            if (Rd<uint32_t>(refDPlay, 0xf0) != uint32_t(uintptr_t(parked)) || Rd<uint32_t>(parked, 0) != uistand::GogAddr(0x640f04))
                d += "the parked handler ";
        }
        scrstand::Put32(refDPlay + 0xf0, 0);
        s.escapeWhenDone = false;
        uistand::At<int32_t>(scrstand::g::kRemoteOn) = 0;
        if (g_refHandled != g_myHandled)
            d += "messages handled " + std::to_string(g_refHandled) + " vs " + std::to_string(g_myHandled) + " ";
        d += s.Compare();
        d += t.Rng();
        d += t.Calls();
        transmits += !g_refCalls.empty();
        ++cases;
        if (s.Refused()) continue;
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " kind " + std::to_string(kind) + ": " + d);
    }
    std::printf("  %d waits (ready players %d, all ready at once %d, level picks %d, battles %d; transmissions %d)\n",
                cases, kinds[0], ready, kinds[1], kinds[2], transmits);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_NetDialogs_Transfer) {
    Stand t;
    if (!t.s.Ok()) SKIP("GOG with game data only");
    scrstand::Screens& s = t.s;
    s.st.Patch(nd::kOpenSmacker, uistand::Jump(nd::kOpenSmacker, reinterpret_cast<const void*>(&RefOpenSmacker)));
    s.st.Patch(nd::kGotoSmacker, uistand::Jump(nd::kGotoSmacker, reinterpret_cast<const void*>(&RefGotoSmacker)));
    s.st.Patch(nd::kDrawSmacker, uistand::Jump(nd::kDrawSmacker, reinterpret_cast<const void*>(&RefDrawSmacker)));
    s.st.Patch(nd::kCloseSmacker, uistand::Jump(nd::kCloseSmacker, reinterpret_cast<const void*>(&RefCloseSmacker)));
    MyVideo video;
    std::mt19937 r(2506);
    int bad = 0, cases = 0, percentages = 0;
    for (int c = 0; c < test::Cases(160) && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        g_refCalls.clear();
        g_myCalls.clear();
        const uint8_t sending = uint8_t(r() % 2);
        std::string d;
        // CGameTransferDlg: the window and the video's place.
        std::vector<uint8_t> refDlg(0x78, 0);
        void* refFont = uistand::Stand::RefGetFont("medfont.fnt");
        ref::CallThis<void*>(nd::kTransferCtor, static_cast<void*>(refDlg.data()), uint32_t(sending));
        const std::string text = RandomText(r);
        ref::CallThis<int>(nd::kTextDialogSetup, static_cast<void*>(refDlg.data()), text.c_str(), refFont);
        GameTransferDialog dlg(s.st.ui, t.world, video, sending);
        dlg.Setup(text.c_str(), t.medium);
        const uint8_t* rd = refDlg.data();
        const int cx = uistand::CanvasX(), cy = uistand::CanvasY();
        if (Rd<int32_t>(rd, 0x18) - cx != dlg.x || Rd<int32_t>(rd, 0x1c) - cy != dlg.y || Rd<int32_t>(rd, 0x20) != dlg.width ||
            Rd<int32_t>(rd, 0x24) != dlg.height)
            d += "transfer window ";
        if (Rd<int32_t>(rd, 0x58) - cx != dlg.smack.x || Rd<int32_t>(rd, 0x5c) - cy != dlg.smack.y || rd[0x65] != dlg.smack.sending ||
            rd[0x66] != dlg.smack.drawText || rd[0x6c] != dlg.sending)
            d += "transfer video's place ";
        RefDestroy(refDlg.data());
        RefRelease(refFont);
        // CGameTransferSmack: a sequence of the operations.
        alignas(4) uint8_t refSmack[0x14] = {};
        ref::CallThis<void*>(nd::kSmackCtor, static_cast<void*>(refSmack));
        {
            GameTransferSmack mine(s.st.ui, t.world, video);
            const int x = Between(r, 0, 630), y = Between(r, 0, 430);
            const uint8_t drawText = uint8_t(r() % 4 != 0);
            ref::CallThis<void>(nd::kSmackSetup, static_cast<void*>(refSmack), x + uistand::CanvasX(), y + uistand::CanvasY(), uint32_t(sending), uint32_t(drawText));
            mine.Setup(x, y, sending, drawText);
            for (int k = Between(r, 1, 10); k > 0 && d.empty(); --k) {
                const int op = int(r() % 5);
                if (op == 0) {
                    ref::CallThis<void>(nd::kSmackStart, static_cast<void*>(refSmack));
                    mine.Start();
                } else if (op == 1) {
                    const float pct = r() % 5 == 0 ? float(Between(r, 0, 20)) / 20.0f
                                                   : float(r() % 100001) / 100000.0f;
                    ref::CallThis<void>(nd::kSmackPct, static_cast<void*>(refSmack), pct);
                    mine.SetPercentage(pct);
                    ++percentages;
                } else if (op == 2) {
                    ref::CallThis<void>(nd::kSmackSave, static_cast<void*>(refSmack));
                    mine.SaveScreen();
                } else if (op == 3) {
                    ref::CallThis<void>(nd::kSmackRestore, static_cast<void*>(refSmack));
                    mine.RestoreScreen();
                } else {
                    ref::CallThis<void>(nd::kSmackStop, static_cast<void*>(refSmack));
                    mine.Stop();
                }
                if (Rd<int32_t>(refSmack, 8) != mine.lastFrame || refSmack[0xc] != mine.started) d += "smack fields ";
                d += s.Compare();
            }
            ref::CallThis<void>(nd::kSmackDtor, static_cast<void*>(refSmack));
        }
        d += s.Compare();
        d += t.Calls();
        ++cases;
        if (s.Refused()) continue;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d transfers (%d percentages drawn)\n", cases, percentages);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}
