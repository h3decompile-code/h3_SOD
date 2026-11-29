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
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/game/remote_local.h"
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
