// Diff test of the network layer's local paths (h3/game/remote_local.h) and the hourglass (h3/ui/mouse_thread.h)
// against the image (GOG only): remoteCleanup without g_remoteOn (the game mode, the protocol - a hot seat's 3 among
// them - and the chat's inlined clearChat over a 20-line array), pollRemote / transmitRemoteData /
// transmitRemoteDataDPID without g_remoteOn or g_dPlay (no call made, 0 returned; their network parts are trapped and
// must not be reached), CNetMsgHandler's constructor and setAbortPopupMsg, CNetMsgHandlerPause's constructor and both
// destructors without g_dPlay, and CHourGlass with and without its thread (startMouseThread / stopMouseThread and
// mouseManager::setPointer trapped).
#include <windows.h>

#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <map>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/game/remote_local.h"
#include "h3/net/net_combat.h"
#include "h3/net/net_game.h"
#include "h3/net/remote.h"
#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/mouse_thread.h"
#include "test.h"

using namespace h3::game;

namespace {

constexpr uint32_t kRemoteCleanup = 0x5544b0, kPollRemote = 0x5546b0, kTransmit = 0x5545f0, kTransmitDpid = 0x554560,
                   kHandlerCtor = 0x5577f0, kSetAbort = 0x557910, kHandlerDtor = 0x5578d0, kPauseCtor = 0x557e30,
                   kPauseDtor = 0x557ee0, kHourGlassCtor = 0x557f80, kHourGlassDtor = 0x557fc0;
constexpr uint32_t kDPlayPoll = 0x552b60, kSendIt = 0x5533d0, kCompressMsg = 0x5532b0, kStartMouseThread = 0x577790,
                   kStopMouseThread = 0x577810, kSetPointer = 0x50cca0;
constexpr uint32_t kGameMode = 0x69d804, kProtocol = 0x6989f0, kRemoteOn = 0x69954c, kDPlay = 0x69d808,
                   kGameOver = 0x6972b8, kChat = 0x69d7b0, kMouseManager = 0x699260;

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }

std::vector<std::string> g_log;
void __cdecl Network() { g_log.push_back("network"); }
void __cdecl StartThread() { g_log.push_back("start_mouse_thread"); }
void __cdecl StopThread() { g_log.push_back("stop_mouse_thread"); }
void __fastcall SetPointer(void*, void*, int32_t frame, int32_t set) { g_log.push_back("set_pointer " + N(frame) + " " + N(set)); }

class OurMouse : public h3::ui::MouseThreadHost {
public:
    void SetThreadPointer(int frame, int set) override { g_log.push_back("set_pointer " + N(frame) + " " + N(set)); }
    bool CreateEndEvent() override { return true; }
    void ServiceSounds() override {}
    bool BeginThread() override { return true; }
    void SignalEnd() override {}
    void WaitThread() override {}
    void CloseThread() override {}
    void CloseEndEvent() override {}
};

class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() { std::memcpy(p_, bytes_.data(), bytes_.size()); }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

}  // namespace

TEST(Diff_RemoteLocal) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    Saved saved[] = {{kGameMode, 1}, {kProtocol, 4}, {kRemoteOn, 4}, {kDPlay, 4}, {kGameOver, 4}, {kChat, 0x30}};
    (void)saved;
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    for (uint32_t a : {kDPlayPoll, kSendIt, kCompressMsg}) jump(a, reinterpret_cast<const void*>(&Network));
    jump(kStartMouseThread, reinterpret_cast<const void*>(&StartThread));
    jump(kStopMouseThread, reinterpret_cast<const void*>(&StopThread));
    jump(kSetPointer, reinterpret_cast<const void*>(&SetPointer));

    std::mt19937 rng(5544);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    alignas(4) static uint8_t chatLines[20 * 0x88];
    int cleanups = 0, polls = 0, sends = 0, handlers = 0, glasses = 0;
    for (int round = 0; round < 200 && bad < 10; ++round) {
        // remoteCleanup (g_remoteOn off).
        {
            RemoteGlobals g;
            g.gameMode = uint8_t(r(256));
            g.mpNetProtocol = r(5);
            h3::ui::advmap::ChatManager chat;
            chat.msgArray.assign(20, h3::ui::advmap::ChatManager::Line{});
            for (int i = 0; i < 20; ++i) chat.msgArray[size_t(i)].killTime = uint32_t(rng());
            chat.msgCount = r(21);
            chat.changed = 0;
            for (int i = 0; i < 20; ++i) std::memcpy(chatLines + 0x88 * i + 0x80, &chat.msgArray[size_t(i)].killTime, 4);
            At<uint32_t>(kChat) = uint32_t(uintptr_t(chatLines));
            At<int32_t>(kChat + 8) = chat.msgCount;
            At<uint8_t>(kChat + 0x14) = 0;
            At<uint8_t>(kGameMode) = g.gameMode;
            At<int32_t>(kProtocol) = g.mpNetProtocol;
            At<int32_t>(kRemoteOn) = 0;
            ref::CallCdecl<void>(kRemoteCleanup);
            if (!RemoteCleanup(g, chat)) fail("remoteCleanup refused without g_remoteOn");
            if (At<uint8_t>(kGameMode) != g.gameMode || At<int32_t>(kProtocol) != g.mpNetProtocol) fail("remoteCleanup: mode / protocol");
            if (At<int32_t>(kChat + 8) != chat.msgCount || At<uint8_t>(kChat + 0x14) != chat.changed) fail("remoteCleanup: chat counters");
            for (int i = 0; i < 20; ++i)
                if (std::memcmp(chatLines + 0x88 * i + 0x80, &chat.msgArray[size_t(i)].killTime, 4) != 0) fail("remoteCleanup: kill time " + N(i));
            ++cleanups;
        }
        // pollRemote and the transmissions: the local cases only (one of the three conditions off).
        {
            RemoteGlobals g;
            g.gameOver = r(2);
            g.remoteOn = r(2);
            g.dplay = r(2) ? 0x1234u : 0u;
            if (!g.gameOver && g.remoteOn && g.dplay) g.dplay = 0;
            At<int32_t>(kGameOver) = g.gameOver;
            At<int32_t>(kRemoteOn) = g.remoteOn;
            At<uint32_t>(kDPlay) = g.dplay;
            g_log.clear();
            ref::CallCdecl<void>(kPollRemote);
            if (!g_log.empty() || !PollRemote(g)) fail("pollRemote reached the network");
            ++polls;
            if (g.remoteOn && g.dplay) continue;
            const int32_t a = ref::CallFast<int32_t>(kTransmit, static_cast<void*>(nullptr), 0x7f, 0, 0);
            const int32_t b = ref::CallFast<int32_t>(kTransmitDpid, static_cast<void*>(nullptr), 0u, 0, 0);
            const auto c = TransmitRemoteData(g), d = TransmitRemoteDataDpid(g);
            if (!g_log.empty() || !c || !d || a != *c || b != *d) fail("transmitRemoteData(DPID)");
            ++sends;
        }
        // The handlers (no g_dPlay).
        {
            RemoteGlobals g;
            At<uint32_t>(kDPlay) = 0;
            alignas(4) uint8_t obj[0x10];
            std::memset(obj, 0xcd, sizeof obj);
            NetMsgHandler h;
            h.inPopup = 0xcd, h.abortPopupMsg = 0xcdcdcdcd;
            const bool pause = r(2);
            if (pause) {
                ref::CallThis<void*>(kPauseCtor, static_cast<void*>(obj));
                if (!ConstructNetMsgHandlerPause(g, h)) fail("pause constructor refused");
                if (*reinterpret_cast<uint32_t*>(obj) != 0x640f04) fail("pause vtable");
            } else {
                ref::CallThis<void*>(kHandlerCtor, static_cast<void*>(obj));
                ConstructNetMsgHandler(h);
                if (*reinterpret_cast<uint32_t*>(obj) != 0x640f14) fail("handler vtable");
            }
            if (obj[4] != h.inPopup || *reinterpret_cast<uint32_t*>(obj + 8) != h.abortPopupMsg) fail("handler fields");
            if (!pause && *reinterpret_cast<uint32_t*>(obj + 0xc) != 0xcdcdcdcd) fail("handler wrote past its fields");
            const uint32_t m = uint32_t(rng());
            ref::CallThis<void>(kSetAbort, static_cast<void*>(obj), m);
            SetAbortPopupMsg(h, m);
            if (*reinterpret_cast<uint32_t*>(obj + 8) != h.abortPopupMsg) fail("setAbortPopupMsg");
            g_log.clear();
            ref::CallThis<void>(pause ? kPauseDtor : kHandlerDtor, static_cast<void*>(obj));
            if (!(pause ? DestroyNetMsgHandlerPause(g) : DestroyNetMsgHandler(g)) || !g_log.empty()) fail("handler destructor");
            ++handlers;
        }
        // CHourGlass.
        {
            const bool thread = r(2);
            uint8_t obj[4] = {0xcd, 0xcd, 0xcd, 0xcd};
            alignas(4) static uint8_t mouse[0x100];
            Saved savedMouse(kMouseManager, 4);
            At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse));
            g_log.clear();
            ref::CallThis<void*>(kHourGlassCtor, static_cast<void*>(obj), uint32_t(thread));
            ref::CallThis<void>(kHourGlassDtor, static_cast<void*>(obj));
            const std::vector<std::string> theirs = g_log;
            g_log.clear();
            h3::ui::HourGlass h;
            h3::ui::MouseThreadState st;
            OurMouse host;
            h3::ui::StartHourGlass(h, thread, st, host);
            const bool started = st.thread;
            h3::ui::StopHourGlass(h, st, host);
            if (thread) {
                // The image's startMouseThread / stopMouseThread are trapped (their own calls are Diff_LobbyMouseThread's):
                // ours must have started and stopped the thread.
                if (!started || st.thread) fail("CHourGlass thread");
                g_log = {"start_mouse_thread", "stop_mouse_thread"};
            }
            if (theirs != g_log || obj[0] != uint8_t(h.thread)) fail("CHourGlass " + N(thread));
            ++glasses;
        }
    }
    std::printf("    Diff_RemoteLocal: %d clean-ups, %d polls, %d transmissions, %d handlers, %d hourglasses\n", cleanups,
                polls, sends, handlers, glasses);
}

// GF-NET-01: pollRemote past its early return - g_lastActiveUpdate and the "player active" message - against
// PollRemoteFull: gameOver x remoteOn x g_dPlay x the current player (none, a computer, a remote human, a local human)
// x g_lastActiveUpdate (0, now, now - 599999, now - 600000, now - 600001, now + 1) x the clock between its two reads
// (still, +1, a jump past the interval). GameTime::get, transmitRemoteData and CDPlayHeroes::pollRemote are the
// stand's (the clock scripted, the message's bytes and arguments recorded).
namespace pa {
constexpr uint32_t kGameTime = 0x4f82e0, kCurrentPlayer = 0x69ccb0, kLastActive = 0x69d818;
std::vector<uint32_t> g_clock;
size_t g_clockAt = 0;
uint32_t NextTime() { return g_clockAt < g_clock.size() ? g_clock[g_clockAt++] : g_clock.back(); }
uint32_t __cdecl ImgTime() { return NextTime(); }
// CDPlayHeroes::sendIt(msg, dpidTo, guaranteed) GOG 0x5533d0 (thiscall): pollRemote inlines transmitRemoteData and
// its member chain (the header's from / dpidFrom stamped from g_localGamePos and g_thisNetPlayerInfo, ours' host's
// NetSession::Transmit): the subtype, the sizes, the recipient's dpid and the flag recorded.
uint8_t __fastcall ImgSendIt(void*, void*, const uint8_t* msg, uint32_t dpidTo, int32_t guaranteed) {
    std::string b;
    for (int i = 8; i < 0x14; ++i) b += N(msg[i]) + ",";
    g_log.push_back("send " + b + " to " + N(dpidTo) + " " + N(guaranteed & 0xff));
    return 1;
}
void __cdecl ImgPoll() { g_log.push_back("poll"); }
}  // namespace pa

TEST(Diff_RemotePlayerActive) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    Saved saved[] = {{kRemoteOn, 4}, {kDPlay, 4}, {kGameOver, 4}, {pa::kCurrentPlayer, 4}, {pa::kLastActive, 4}};
    (void)saved;
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    jump(kDPlayPoll, reinterpret_cast<const void*>(&pa::ImgPoll));
    jump(kSendIt, reinterpret_cast<const void*>(&pa::ImgSendIt));
    jump(pa::kGameTime, reinterpret_cast<const void*>(&pa::ImgTime));
    alignas(4) static uint8_t record[0x168];
    alignas(4) static uint8_t fakeDPlay[0x400];
    int cases = 0, sent = 0, polled = 0, kept = 0;
    std::map<std::string, int> outcomes;
    const uint32_t nows[2] = {0x00123456u, 0xfffff000u};  // the second wraps past 2^32
    for (int gameOver = 0; gameOver < 2; ++gameOver)
        for (int remoteOn = 0; remoteOn < 2; ++remoteOn)
            for (int dplay = 0; dplay < 2; ++dplay)
                for (int who = 0; who < 4; ++who)
                    for (int last = 0; last < 6; ++last)
                        for (int jumpKind = 0; jumpKind < 3; ++jumpKind)
                            for (const uint32_t now : nows) {
                                static const int64_t kLast[6] = {-1, 0, -599999, -600000, -600001, 1};
                                const uint32_t lastValue = kLast[last] == -1 ? 0u : uint32_t(int64_t(now) + kLast[last]);
                                const uint32_t second = jumpKind == 0 ? now : jumpKind == 1 ? now + 1 : now + 700000;
                                RemoteGlobals g;
                                g.gameOver = gameOver;
                                g.remoteOn = remoteOn;
                                g.dplay = dplay ? uint32_t(uintptr_t(fakeDPlay)) : 0u;
                                std::memset(record, 0, sizeof record);
                                record[0xe2] = who >= 2;      // a human
                                record[0xe1] = who == 3 || who == 1;  // local (a local computer too)
                                At<int32_t>(kGameOver) = g.gameOver;
                                At<int32_t>(kRemoteOn) = g.remoteOn;
                                At<uint32_t>(kDPlay) = g.dplay;
                                At<uint32_t>(pa::kCurrentPlayer) = who == 0 ? 0u : uint32_t(uintptr_t(record));
                                At<uint32_t>(pa::kLastActive) = lastValue;
                                pa::g_clock = {now, second, second + 5};
                                pa::g_clockAt = 0;
                                g_log.clear();
                                ref::CallCdecl<void>(kPollRemote);
                                const std::vector<std::string> image = g_log;
                                const uint32_t imageLast = At<uint32_t>(pa::kLastActive);
                                const size_t imageReads = pa::g_clockAt;
                                pa::g_clockAt = 0;
                                g_log.clear();
                                uint32_t ourLast = lastValue;
                                PollRemoteWorld w;
                                w.hasCurrentPlayer = who != 0;
                                w.currentLocalHuman = who == 3;
                                w.time = [] { return pa::NextTime(); };
                                w.sendPlayerActive = [] {
                                    h3::net::NetMsg m(kRsPlayerActiveMsg, kPlayerActiveMsgSize);
                                    pa::ImgSendIt(nullptr, nullptr, reinterpret_cast<const uint8_t*>(&m), 0, 0);  // ALL: dpid 0
                                };
                                w.dplayPoll = [] { g_log.push_back("poll"); };
                                PollRemoteFull(g, ourLast, w);
                                ++cases;
                                std::string d;
                                if (image != g_log) d += "calls ";
                                if (imageLast != ourLast) d += "g_lastActiveUpdate " + N(imageLast) + "/" + N(ourLast) + " ";
                                if (imageReads != pa::g_clockAt) d += "clock reads ";
                                if (!d.empty() && bad++ < 8)
                                    test::Fail(__FILE__, __LINE__, "case " + N(cases) + " (over " + N(gameOver) + " on " + N(remoteOn) +
                                                                       " dplay " + N(dplay) + " who " + N(who) + " last " + N(last) +
                                                                       " jump " + N(jumpKind) + "): " + d);
                                for (const std::string& e : image) {
                                    sent += e.rfind("send", 0) == 0;
                                    polled += e == "poll";
                                }
                                kept += imageLast == lastValue;
                                ++outcomes[image.empty() ? "early return" : image.size() == 2 ? "sent and polled" : "polled"];
                            }
    std::printf("  %d cases: %d messages, %d polls, %d kept the clock\n", cases, sent, polled, kept);
    for (const auto& [k, n] : outcomes) std::printf("    %s: %d\n", k.c_str(), n);
    CHECK_EQ(bad, 0);
    CHECK(sent > 0 && polled > sent);
}

// GF-NET-06: the session's handler slot with g_dPlay set - CDPlayHeroes::setNetMsgHandler GOG 0x553770 (the copy
// GOG 0x555150), ~CNetMsgHandler GOG 0x5578d0, CNetMsgHandlerPause's constructor GOG 0x557e30 and destructor GOG
// 0x557ee0 - against h3::net's SetSessionNetMsgHandler / DestroySessionNetMsgHandler / ConstructSessionPause /
// DestroySessionPause. Random sequences over plain handlers (the image's CNetMsgHandler constructor) and pauses:
// a handler installed or cleared, a handler's inPopup / abortPopupMsg changed, pauses made (nested), destroyed in or
// out of order, a handler destroyed while installed or not; a fifth of the rounds without g_dPlay. After each step:
// the slot (+0xf0) as an object index, each object's inPopup (+4), abortPopupMsg (+8) and a pause's saved handler
// (+0xc). Destroyed objects keep their storage on both sides (a pause may restore a destroyed handler).
TEST(Diff_NetHandlerPause) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using h3::net::NetMsgHandlerBase;
    using h3::net::NetMsgHandlerPause;
    constexpr uint32_t kSetNetMsgHandler = 0x553770;
    Saved saved(kDPlay, 4);
    alignas(16) static uint8_t dplay[0x100];
    constexpr int kMax = 16;
    alignas(16) static uint8_t img[kMax][0x20];
    int bad = 0, steps = 0, rounds = 0, nested = 0, restoredDead = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    std::mt19937 rng(6006);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    const int total = test::Cases(400);
    for (int round = 0; round < total && bad < 10; ++round, ++rounds) {
        const bool hasDPlay = round % 5 != 4;
        std::memset(dplay, 0, sizeof dplay);
        std::memset(img, 0xCD, sizeof img);
        At<uint32_t>(kDPlay) = hasDPlay ? uint32_t(uintptr_t(dplay)) : 0u;
        void* ourSlot = nullptr;
        void** slot = hasDPlay ? &ourSlot : nullptr;
        struct Obj {
            bool pause = false, alive = false;
            std::unique_ptr<NetMsgHandlerBase> ours;
        };
        std::vector<Obj> objs;
        auto make = [&](bool pause) {
            Obj o;
            o.pause = pause;
            o.alive = true;
            uint8_t* im = img[objs.size()];
            if (pause) {
                auto p = std::make_unique<NetMsgHandlerPause>();
                ref::CallThis<void*>(kPauseCtor, static_cast<void*>(im));
                h3::net::ConstructSessionPause(slot, *p);
                o.ours = std::move(p);
            } else {
                o.ours = std::make_unique<NetMsgHandlerBase>();
                ref::CallThis<void*>(kHandlerCtor, static_cast<void*>(im));
            }
            objs.push_back(std::move(o));
        };
        auto indexOfImage = [&](uint32_t p) -> int {
            if (p == 0) return -1;
            for (size_t i = 0; i < objs.size(); ++i)
                if (p == uint32_t(uintptr_t(img[i]))) return int(i);
            return -2;
        };
        auto indexOfOurs = [&](const void* p) -> int {
            if (!p) return -1;
            for (size_t i = 0; i < objs.size(); ++i)
                if (p == objs[i].ours.get()) return int(i);
            return -2;
        };
        std::vector<int> pauseStack;
        for (int step = 0; step < 14 && bad < 10; ++step, ++steps) {
            std::string op;
            const int kind = objs.empty() ? 5 : r(7);
            if (kind == 0) {  // install a handler (or clear the slot)
                const int i = r(int(objs.size()) + 1) - 1;
                op = "set " + N(i);
                if (hasDPlay) {
                    ref::CallThis<void>(kSetNetMsgHandler, static_cast<void*>(dplay),
                                        static_cast<void*>(i < 0 ? nullptr : img[i]));
                    h3::net::SetSessionNetMsgHandler(slot, i < 0 ? nullptr : objs[size_t(i)].ours.get());
                }
            } else if (kind == 1) {  // a handler's popup state changes
                const size_t i = size_t(r(int(objs.size())));
                const uint8_t pop = uint8_t(r(3) == 0 ? r(256) : r(2));
                const uint32_t abort = r(2) ? 0u : 0x1000u + uint32_t(r(64));
                op = "fields " + N(int(i));
                img[i][4] = pop;
                std::memcpy(img[i] + 8, &abort, 4);
                objs[i].ours->inPopup = pop;
                objs[i].ours->abortPopupMsg = reinterpret_cast<h3::net::NetMsg*>(uintptr_t(abort));
            } else if (kind == 2 || kind == 5) {  // a pause (or a plain handler) made
                if (objs.size() >= size_t(kMax)) continue;
                const bool pause = kind == 2 || r(2);
                op = pause ? "pause" : "handler";
                if (pause) {
                    if (!pauseStack.empty()) ++nested;
                    pauseStack.push_back(int(objs.size()));
                }
                make(pause);
            } else if (kind == 3 || kind == 4) {  // a pause destroyed: the last one, or any
                std::vector<int> live;
                for (size_t i = 0; i < objs.size(); ++i)
                    if (objs[i].alive && objs[i].pause) live.push_back(int(i));
                if (live.empty()) continue;
                int i = live.back();
                if (kind == 4) i = live[size_t(r(int(live.size())))];
                op = "~pause " + N(i);
                auto* p = static_cast<NetMsgHandlerPause*>(objs[size_t(i)].ours.get());
                if (hasDPlay && indexOfOurs(p->save) >= 0 && !objs[size_t(indexOfOurs(p->save))].alive) ++restoredDead;
                ref::CallThis<void>(kPauseDtor, static_cast<void*>(img[i]));
                h3::net::DestroySessionPause(slot, *p);
                objs[size_t(i)].alive = false;
            } else {  // a plain handler destroyed (installed or not)
                std::vector<int> live;
                for (size_t i = 0; i < objs.size(); ++i)
                    if (objs[i].alive && !objs[i].pause) live.push_back(int(i));
                if (live.empty()) continue;
                const int i = live[size_t(r(int(live.size())))];
                op = "~handler " + N(i);
                ref::CallThis<void>(kHandlerDtor, static_cast<void*>(img[i]));
                h3::net::DestroySessionNetMsgHandler(slot, *objs[size_t(i)].ours);
                objs[size_t(i)].alive = false;
            }
            std::string d;
            uint32_t imgSlot;
            std::memcpy(&imgSlot, dplay + 0xf0, 4);
            if (indexOfImage(imgSlot) != indexOfOurs(ourSlot))
                d += " slot " + N(indexOfImage(imgSlot)) + "/" + N(indexOfOurs(ourSlot));
            for (size_t i = 0; i < objs.size(); ++i) {
                uint32_t abort, save;
                std::memcpy(&abort, img[i] + 8, 4);
                std::memcpy(&save, img[i] + 0xc, 4);
                const NetMsgHandlerBase& o = *objs[i].ours;
                if (img[i][4] != o.inPopup) d += " obj " + N(int(i)) + " inPopup " + N(img[i][4]) + "/" + N(o.inPopup);
                if (abort != uint32_t(uintptr_t(o.abortPopupMsg)))
                    d += " obj " + N(int(i)) + " abort " + N(abort) + "/" + N(int64_t(uintptr_t(o.abortPopupMsg)));
                if (objs[i].pause && hasDPlay) {
                    const auto& p = static_cast<const NetMsgHandlerPause&>(o);
                    if (indexOfImage(save) != indexOfOurs(p.save))
                        d += " obj " + N(int(i)) + " save " + N(indexOfImage(save)) + "/" + N(indexOfOurs(p.save));
                }
            }
            if (!d.empty()) fail("round " + N(round) + " step " + N(step) + " (" + op + "):" + d);
        }
    }
    std::printf("    Diff_NetHandlerPause: %d rounds, %d steps, %d nested pauses, %d restores of a destroyed handler\n",
                rounds, steps, nested, restoredDead);
    CHECK(steps > 1000);
    CHECK_EQ(bad, 0);
}

// combatManager's m_netMsgHandlerPause (h3::net::CombatNetPause): made at open's end over the adventure's handler,
// a dropped player's message parked in it by main (setAbortPopupMsg), deleted by close: the adventure's handler gets
// the parked message (and the pause's popup state) back. The image's constructor, setAbortPopupMsg and destructor on
// one handler pair against ours.
TEST(Diff_NetCombatPause) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using h3::net::NetMsgHandlerBase;
    constexpr uint32_t kSetNetMsgHandler = 0x553770;
    Saved saved(kDPlay, 4);
    alignas(16) static uint8_t dplay[0x100];
    alignas(16) static uint8_t adv[0x20], pause[0x20];
    int bad = 0, parked = 0, handed = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    std::mt19937 rng(0x557910);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    const int total = test::Cases(400);
    for (int round = 0; round < total && bad < 10; ++round) {
        const bool hasDPlay = round % 4 != 3, park = r(2) != 0;
        std::memset(dplay, 0, sizeof dplay);
        std::memset(adv, 0xCD, sizeof adv), std::memset(pause, 0xCD, sizeof pause);
        At<uint32_t>(kDPlay) = hasDPlay ? uint32_t(uintptr_t(dplay)) : 0u;
        void* ourSlot = nullptr;
        void** slot = hasDPlay ? &ourSlot : nullptr;
        // The adventure's handler installed, its popup state as a battle may find it.
        NetMsgHandlerBase ourAdv;
        ref::CallThis<void*>(kHandlerCtor, static_cast<void*>(adv));
        const uint8_t pop = uint8_t(r(3) == 0 ? r(256) : r(2));
        const uint32_t before = r(3) ? 0u : 0x1000u + uint32_t(r(64));
        adv[4] = pop, std::memcpy(adv + 8, &before, 4);
        ourAdv.inPopup = pop, ourAdv.abortPopupMsg = reinterpret_cast<h3::net::NetMsg*>(uintptr_t(before));
        if (hasDPlay) {
            ref::CallThis<void>(kSetNetMsgHandler, static_cast<void*>(dplay), static_cast<void*>(adv));
            h3::net::SetSessionNetMsgHandler(slot, &ourAdv);
        }
        // The battle: open's pause, main's park, close's delete.
        const uint32_t imgMsg = 0x2000u + uint32_t(round);
        std::vector<uint8_t> bytes(0x18, 0);
        bytes[8] = 0x11, bytes[0x14] = uint8_t(round);  // RS_PLAYER_DROPPED's subtype byte, a dpid
        h3::net::NetMsg* ourMsg = nullptr;
        {
            h3::net::CombatNetPause cp(slot);
            ref::CallThis<void*>(kPauseCtor, static_cast<void*>(pause));
            uint32_t imgSlot;
            std::memcpy(&imgSlot, dplay + 0xf0, 4);
            if (hasDPlay && (imgSlot != uint32_t(uintptr_t(pause)) || ourSlot != &cp.Handler()))
                fail("round " + N(round) + ": the pause not installed");
            if (park) {
                ref::CallThis<void>(kSetAbort, static_cast<void*>(pause), imgMsg);
                cp.ParkDroppedMsg(bytes);
                ourMsg = cp.Handler().abortPopupMsg;
                ++parked;
            }
            ref::CallThis<void>(kPauseDtor, static_cast<void*>(pause));
        }
        uint32_t imgSlot, imgAbort;
        std::memcpy(&imgSlot, dplay + 0xf0, 4);
        std::memcpy(&imgAbort, adv + 8, 4);
        std::string d;
        if (hasDPlay && (imgSlot != uint32_t(uintptr_t(adv))) != (ourSlot != &ourAdv)) d += " slot";
        if (adv[4] != ourAdv.inPopup) d += " inPopup " + N(adv[4]) + "/" + N(ourAdv.inPopup);
        // The abort message: the image's stand-in pointer for the parked one, ours its copy.
        const bool imgParked = park && imgAbort == imgMsg;
        const bool ourParked = park && ourAdv.abortPopupMsg == ourMsg;
        if (imgParked != ourParked) d += " parked " + N(int(imgParked)) + "/" + N(int(ourParked));
        if (!imgParked && imgAbort != uint32_t(uintptr_t(ourAdv.abortPopupMsg)))
            d += " abort " + N(imgAbort) + "/" + N(int64_t(uintptr_t(ourAdv.abortPopupMsg)));
        if (ourParked) {
            ++handed;
            if (std::memcmp(ourMsg, bytes.data(), bytes.size()) != 0) d += " the parked message's bytes";
        }
        if (!d.empty()) fail("round " + N(round) + (hasDPlay ? "" : " (no g_dPlay)") + (park ? " (parked)" : "") + ":" + d);
        if (ourMsg) h3::net::DestroyMsg(ourMsg);
        if (hasDPlay) h3::net::SetSessionNetMsgHandler(slot, nullptr);
    }
    std::printf("    Diff_NetCombatPause: %d rounds, %d drops parked, %d handed back to the adventure's handler\n", total,
                parked, handed);
    CHECK(handed > 0);
    CHECK_EQ(bad, 0);
}
