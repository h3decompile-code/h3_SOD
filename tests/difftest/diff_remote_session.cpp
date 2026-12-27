// Diff test of the network session (h3/net/remote.h) against the image's CDPlayHeroes (GOG only): the image's object
// (CDPlayLobby's constructor, CDPlayHeroes' vtable 0x640d04, an empty queue) and ours run over the fake DirectPlay of
// difftest/dplay_fake.h, which here receives game messages (pings, ping replies, destroy-player for this player or
// another, other subtypes, compressed ones) and system messages (host, session lost, a player or group destroyed).
// Steps: pollRemote, getRemoteData (removing or peeking; compressed messages uncompressed), transmitRemoteData /
// transmitRemoteDataDPID (to all, to a player with or without a DirectPlay id, compressed or not: the deflated bytes
// on the wire are compared), sendIt's retries (invalid player / parameter, the retry dialog accepted or refused),
// handlePlayerDrop, the system-message overrides, setNetMsgHandler / getNetMsgHandler, calcCrcLong. The game's side
// (genrltxt lines, the clock, the chat line through game::getPlayerName and CChatManager::addChat, normalDialog,
// normalDialogTimeOut, remoteCleanup, shutDown, GameTime::delay) is trapped. The logs, results, m_res, the host flag
// and the whole queue (each message's bytes) must agree.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <optional>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/net/remote.h"
#include "h3/net/transport.h"
#include "h3/res/deflate.h"
#include "test.h"

#include "difftest/dplay_fake.h"

using namespace h3::net;

namespace {
using namespace dpfake;

constexpr uint32_t kLobbyCtor = 0x498870, kHeroesVt = 0x640d04, kDelete = 0x60ab30, kNew = 0x616ed2;
constexpr uint32_t kRemoteOn = 0x69954c, kThisDpid = 0x69d608, kLocalGamePos = 0x699554, kGame = 0x6994e8,
                   kGeneralText = 0x6a5d5c, kWindowManager = 0x699280;
constexpr uint32_t kGameTime = 0x4f82e0, kDelay = 0x4f83c0, kGetPlayerName = 0x4ceb60, kAddChat = 0x553840,
                   kNormalDialog = 0x4f6570, kNormalDialogTimeOut = 0x4f6530, kRemoteCleanup = 0x5544b0,
                   kShutDown = 0x4f3690;

uint32_t g_clock = 5000;
bool g_accept = true;
std::vector<std::string> g_texts;
std::vector<const char*> g_textPtrs;

namespace img {
uint32_t __cdecl GameTime() { L("time"); return g->clock += 13; }
void __fastcall Delay(uint32_t ms) { L("delay " + N(ms)); }
const char* __fastcall GetPlayerName(void*, void*, int32_t pos) {
    static char name[32];
    std::snprintf(name, sizeof name, "P%d", pos);
    return name;
}
void __cdecl AddChat(void*, const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    L(std::string("chat ") + b);
}
void __fastcall NormalDialog(const char* text, int type, int, int, int, int, int, int, int, int, int, int) {
    L(std::string("dialog ") + text + " " + N(type));
}
void __fastcall NormalDialogTimeOut(const char* text, int type, int ms, int, int, int, int, int, int, int, int, int) {
    L(std::string("dialog_timeout ") + text + " " + N(type) + " " + N(ms) + " -> " + N(g_accept));
    At<uint32_t>(At<uint32_t>(kWindowManager) + 0x38) = g_accept ? 0x7805u : 0x7806u;
}
void __cdecl RemoteCleanup() { L("remote_cleanup"); }
void __fastcall ShutDown(const char* text) { L(std::string("shut_down ") + (text ? text : "null")); }
}  // namespace img

class Host : public RemoteHost {
public:
    const char* GeneralText(int id) override { return g_textPtrs[size_t(id)]; }
    uint32_t Time() override { L("time"); return g->clock += 13; }
    void ReceiveChat(const char* text, int32_t from) override { L("chat P" + N(from) + ": " + text); }
    // remoteCleanup is inlined in the image's handleLowLevelMsg (its local part is Diff_RemoteLocal's; g_dPlay is null
    // here): not logged.
    // Its effect on the session's globals (g_remoteOn, the player info) is mirrored.
    void RemoteCleanup() override {
        if (rg && rg->remoteOn) rg->remoteOn = 0, rg->thisDpid = 0;
    }
    RemoteSessionGame* rg = nullptr;
    void NormalDialog(const char* text) override { L(std::string("dialog ") + text + " 1"); }
    bool NormalDialogTimeOut(const char* text) override {
        L(std::string("dialog_timeout ") + text + " 2 15000 -> " + N(g_accept));
        return g_accept;
    }
    void ShutDown() override { L("shut_down null"); }
    void Delay(uint32_t ms) override { L("delay " + N(ms)); }
};
class OurCom : public ComHost {
public:
    void CoInitialize() override {}
    HResult CoCreateInstance(const GUID&, const GUID&, void**) override { return -1; }
    bool GetCurrentDirectory(char*, uint32_t) override { return false; }
    void* GlobalAllocLock(uint32_t) override { return nullptr; }
};

// The image's VC6 deque<CNetMsg*> (+0x68: allocator, _First {first, last, next, map}, _Last {...}, _Map, _Mapsize,
// _Size): its elements in order.
std::vector<uint32_t> ImageQueue(const uint8_t* obj) {
    std::vector<uint32_t> out;
    const uint32_t* d = reinterpret_cast<const uint32_t*>(obj + 0x68);
    uint32_t cur = d[3], end = d[2], node = d[4];
    const uint32_t blockBytes = d[2] - d[1];
    const uint32_t size = d[11];
    for (uint32_t i = 0; i < size; ++i) {
        if (cur == end) {
            node += 4;
            cur = At<uint32_t>(node);
            end = cur + blockBytes;
        }
        out.push_back(At<uint32_t>(cur));
        cur += 4;
    }
    return out;
}
std::string MsgBytes(const void* m) {
    if (!m) return "null";
    uint32_t size;
    std::memcpy(&size, static_cast<const uint8_t*>(m) + 12, 4);
    // The first 64 bytes and a checksum of the rest (an uncompressed message may be 64 KB).
    uint32_t sum = 0;
    for (uint32_t i = 0; i < size; ++i) sum = sum * 31 + static_cast<const uint8_t*>(m)[i];
    return Hex(m, size < 64 ? size : 64) + "/" + N(size) + "#" + N(sum);
}

// pollRemote's bursts (op 13): this many plain game messages arrive before the next "no messages" (set per side).
int g_pollBurst = -1;
bool g_burstDestroy = false;  // the burst's messages are another player's destroy-player (queued as drops)
// op 14: the next received message is a compressed one whose stream does not inflate.
bool g_corruptNext = false;

// A game message: the header and a payload (a ping time or a DirectPlay id), compressed now and then.
bool MakeNetMessage(Side& s, uint32_t& from, uint32_t& to, std::vector<uint8_t>& bytes) {
    if (g_corruptNext) {
        g_corruptNext = false;
        from = 302, to = 7;
        std::vector<uint8_t> body(24);
        for (size_t i = 0; i < body.size(); ++i) body[i] = uint8_t(0xf0 + i);  // not a zlib stream
        NetMsg h(1003, uint32_t(sizeof(NetMsg) + body.size()));
        h.from = 2;
        h.dpidFrom = from;
        h.uncompressedSize = 200;
        bytes.assign(reinterpret_cast<uint8_t*>(&h), reinterpret_cast<uint8_t*>(&h) + sizeof h);
        bytes.insert(bytes.end(), body.begin(), body.end());
        return true;
    }
    if (g_pollBurst >= 0) {
        if (g_pollBurst == 0) return false;
        --g_pollBurst;
        from = 301, to = 7;
        NetMsg h(g_burstDestroy ? kRsDestroyPlayer : 1003, uint32_t(sizeof(NetMsg) + 4));
        h.from = 1;
        h.dpidFrom = from;
        bytes.assign(reinterpret_cast<uint8_t*>(&h), reinterpret_cast<uint8_t*>(&h) + sizeof h);
        const uint32_t n = g_burstDestroy ? 300u + uint32_t(g_pollBurst % 3) : uint32_t(g_pollBurst);
        bytes.insert(bytes.end(), reinterpret_cast<const uint8_t*>(&n), reinterpret_cast<const uint8_t*>(&n) + 4);
        return true;
    }
    const int k = s.Draw(10);
    if (k == 0) return false;  // no messages
    to = 7;
    if (k == 1) {  // a system message
        from = 0;
        static const uint32_t types[] = {0x101, 0x31, 5, 3, 0x109};
        const uint32_t type = types[s.Draw(5)];
        bytes.assign(0x30, 0);
        std::memcpy(bytes.data(), &type, 4);
        const uint32_t ptype = uint32_t(s.Draw(2)), dpid = 300 + uint32_t(s.Draw(3));
        std::memcpy(bytes.data() + 4, &ptype, 4);
        std::memcpy(bytes.data() + 8, &dpid, 4);
        return true;
    }
    from = k == 2 ? 77u : 300 + uint32_t(s.Draw(3));  // 77: this player
    static const int32_t types[] = {kRsPing, kRsPingReply, kRsDestroyPlayer, kRsDestroyPlayer, 1003, 1020, 1071};
    NetMsg h(types[s.Draw(7)], 0x18);
    h.from = s.Draw(8);
    h.dpidFrom = from;
    uint32_t payload = h.subType == kRsDestroyPlayer ? (s.Draw(3) == 0 ? 77u : 300 + uint32_t(s.Draw(3))) : uint32_t(s.Draw(4000));
    // GF-NET-08: one message in four is large (up to 64 KB, repetitive: compressed below now and then).
    static const size_t large[] = {0x40, 0x100, 0x1000, 0x4000, 0xffe8};
    std::vector<uint8_t> body(s.Draw(4) == 0 ? large[s.Draw(5)] : 4 + size_t(s.Draw(3)) * 40, 0);
    std::memcpy(body.data(), &payload, 4);
    for (size_t i = 4; i < body.size(); ++i) body[i] = uint8_t(i % 7);
    h.size = uint32_t(sizeof(NetMsg) + body.size());
    if (body.size() > 40 && s.Draw(2)) {
        std::vector<uint8_t> z(body.size() * 2 + 64);  // (deflate's bound for any size)
        uint32_t zs = uint32_t(z.size());
        h3::res::zlib::Compress2(z.data(), &zs, body.data(), uint32_t(body.size()), 6);
        h.uncompressedSize = h.size;
        h.size = uint32_t(sizeof(NetMsg) + zs);
        body.assign(z.begin(), z.begin() + zs);
    }
    bytes.assign(reinterpret_cast<uint8_t*>(&h), reinterpret_cast<uint8_t*>(&h) + sizeof h);
    bytes.insert(bytes.end(), body.begin(), body.end());
    return true;
}

class IatSwap {
public:
    IatSwap(uint32_t at, const void* fn) : p_(reinterpret_cast<uint32_t*>(uintptr_t(at))) {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        saved_ = *p_;
        *p_ = uint32_t(uintptr_t(fn));
        VirtualProtect(p_, 4, old, &old);
    }
    ~IatSwap() {
        DWORD old;
        VirtualProtect(p_, 4, PAGE_READWRITE, &old);
        *p_ = saved_;
        VirtualProtect(p_, 4, old, &old);
    }

private:
    uint32_t* p_;
    uint32_t saved_;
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

TEST(Diff_RemoteSession) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    // calcCrcLong.
    {
        std::mt19937 rng(1);
        for (int i = 0; i < 50; ++i) {
            std::vector<uint8_t> b(size_t(rng() % 300));
            for (auto& x : b) x = uint8_t(rng());
            if (ref::CallFast<uint32_t>(0x5522d0, b.data(), uint32_t(b.size())) != CalcCrcLong(b.data(), uint32_t(b.size())))
                fail("calcCrcLong");
        }
    }
    // The genrltxt lines (a fake text resource: +0x20 the line pointers).
    g_texts.assign(400, std::string());
    for (size_t i = 0; i < g_texts.size(); ++i) g_texts[i] = "text" + N(int64_t(i));
    g_texts[67] = "Ping %d ms";
    g_textPtrs.clear();
    for (auto& t : g_texts) g_textPtrs.push_back(t.c_str());
    alignas(4) static uint8_t textRes[0x40];
    const uint32_t lines = uint32_t(uintptr_t(g_textPtrs.data()));
    std::memcpy(textRes + 0x20, &lines, 4);
    alignas(4) static uint8_t wm[0x100];
    static std::vector<uint8_t> game(0x20b98 + 0x168 * 8 + 0x100);
    Saved saved[] = {{kRemoteOn, 4}, {kThisDpid, 4}, {kLocalGamePos, 4}, {kGame, 4}, {kGeneralText, 4}, {kWindowManager, 4},
                     {0x69d7b0, 0x30}, {0x69d808, 4}, {0x69d804, 1}, {0x6989f0, 4}, {0x69923c, 4},
                     {0x69d608, 0x20}};
    static int32_t videoState = 0;
    At<uint32_t>(0x69923c) = uint32_t(uintptr_t(&videoState));
    (void)saved;
    alignas(4) static uint8_t chatLines[20 * 0x88];
    At<uint32_t>(0x69d7b0) = uint32_t(uintptr_t(chatLines));
    At<uint32_t>(0x69d808) = 0;
    At<uint32_t>(kGeneralText) = uint32_t(uintptr_t(textRes));
    At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(wm));
    At<uint32_t>(kGame) = uint32_t(uintptr_t(game.data()));
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) { patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn))); };
    jump(kGameTime, reinterpret_cast<const void*>(&img::GameTime));
    jump(kDelay, reinterpret_cast<const void*>(&img::Delay));
    jump(kGetPlayerName, reinterpret_cast<const void*>(&img::GetPlayerName));
    jump(kAddChat, reinterpret_cast<const void*>(&img::AddChat));
    jump(kNormalDialog, reinterpret_cast<const void*>(&img::NormalDialog));
    jump(kNormalDialogTimeOut, reinterpret_cast<const void*>(&img::NormalDialogTimeOut));
    jump(kRemoteCleanup, reinterpret_cast<const void*>(&img::RemoteCleanup));
    jump(kShutDown, reinterpret_cast<const void*>(&img::ShutDown));

    FakeDp fakeDp;
    FakeLobby fakeLobby;
    g_dp = &fakeDp;
    g_lobby = &fakeLobby;
    std::mt19937 rng(5522);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    std::map<std::string, int> opCount;
    int runs = 0, steps = 0, compressMatrix = 0;
    for (int run = 0; run < 150 && bad < 10; ++run) {
        ++runs;
        Side image, ours;
        const uint32_t seed = rng();
        image.rng.seed(seed), ours.rng.seed(seed);
        image.makeMessage = ours.makeMessage = MakeNetMessage;
        // Player dpids: some players without one.
        RemoteSessionGame rg;
        std::vector<uint32_t> dpids(8);
        for (int i = 0; i < 8; ++i) {
            dpids[size_t(i)] = r(3) ? 300 + uint32_t(i) : 0;
            std::memcpy(game.data() + 0x20b98 + 0x168 * i, &dpids[size_t(i)], 4);
        }
        rg.playerDpid = [&](int32_t i) { return dpids[size_t(i)]; };
        rg.remoteOn = r(8) ? 1 : 0;
        rg.thisDpid = 77;
        rg.localGamePos = r(8);
        At<int32_t>(kRemoteOn) = rg.remoteOn;
        At<uint32_t>(kThisDpid) = rg.thisDpid;
        At<int32_t>(kLocalGamePos) = rg.localGamePos;

        alignas(4) static uint8_t obj[0xf4];
        std::memset(obj, 0, sizeof obj);
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(obj));
        At<uint32_t>(uint32_t(uintptr_t(obj))) = kHeroesVt;
        const uint32_t self = uint32_t(uintptr_t(obj));
        At<uint32_t>(self + 0x2c) = uint32_t(uintptr_t(static_cast<IDirectPlay4A*>(&fakeDp)));
        At<uint32_t>(self + 0x58) = uint32_t(uintptr_t(static_cast<IDirectPlayLobby3A*>(&fakeLobby)));
        OurCom com;
        Host host;
        host.rg = &rg;
        std::optional<DPlayHeroes> holder;
        holder.emplace(com, rg, host);
        DPlayHeroes& mine = *holder;
        mine.dp_ = &fakeDp;
        mine.lobby_ = &fakeLobby;
        auto side = [&](bool isImage, auto&& fn) {
            g = isImage ? &image : &ours;
            fn();
            g = nullptr;
        };
        std::vector<uint32_t> imageOwned;  // messages getRemoteData handed out (the caller frees them)
        bool burst = run % 4 != 0;  // one burst of system messages in every fourth run (op 12)
        bool pollBurst = false;     // op 13 ran: the run ends with the destructors (the queue's blocks walked there)
        for (int step = 0; step < 40 && bad < 10; ++step) {
            ++steps;
            g_accept = r(3) != 0;
            int op = r(15);
            if (op == 12 && burst) op = 0;
            if (op == 13 && (!rg.remoteOn || r(3))) op = 0;
            std::string what, extraA, extraB;
            int64_t a = 0, b = 0;
            switch (op) {
            case 0:
            case 1:
            case 2:
                what = "pollRemote";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x552b60, static_cast<void*>(obj)); });
                side(false, [&] { b = mine.PollRemote(); });
                break;
            case 3:
            case 4: {
                const uint8_t remove = uint8_t(r(2));
                what = "getRemoteData";
                side(true, [&] {
                    uint8_t was = 9;
                    const uint32_t m = ref::CallThis<uint32_t>(0x553040, static_cast<void*>(obj), uint32_t(remove), &was);
                    a = m != 0;
                    extraA = MsgBytes(reinterpret_cast<void*>(uintptr_t(m))) + " " + N(was);
                    if (m && (remove || was == 1)) ref::CallCdecl<void>(kDelete, m);
                });
                side(false, [&] {
                    uint8_t was = 9;
                    NetMsg* m = mine.GetRemoteData(remove, &was);
                    b = m != nullptr;
                    extraB = MsgBytes(m) + " " + N(was);
                    if (m && (remove || was == 1)) DestroyMsg(m);
                });
                if (!remove) {
                    // A peeked compressed message comes back as a new block the caller owns: free both copies.
                }
                break;
            }
            case 5:
            case 6: {
                const bool dpidForm = r(2);
                const int32_t toWho = r(3) == 0 ? kNetToAll : r(8);
                const uint32_t dpidTo = uint32_t(r(400));
                const bool compress = r(2), guaranteed = r(2);
                what = dpidForm ? "transmitRemoteDataDPID" : "transmitRemoteData";
                // GF-NET-08: half the messages take a payload size of the compression matrix (the header alone, 1 byte,
                // 0x2c .. 0xffec: messages of 0x14 .. 0x10000 bytes) and a content kind (zeros, random bytes that do not
                // shrink - compressMsg's null, sent plain -, repeated text, the exe's .data as a structured binary).
                std::vector<uint8_t> body;
                if (r(2)) {
                    static const size_t payloads[] = {0, 1, 0x2c, 0xec, 0xfec, 0x3fec, 0xffec};
                    body.assign(sizeof(NetMsg) + payloads[r(7)], 0);
                    const int kind = r(4);
                    for (size_t i = sizeof(NetMsg); i < body.size(); ++i)
                        body[i] = kind == 0 ? 0
                                  : kind == 1 ? uint8_t(rng())
                                  : kind == 2 ? uint8_t("The quick brown fox jumps over the lazy dog. "[i % 45])
                                              : At<uint8_t>(0x65e000 + uint32_t(i % 0x30000));
                    ++compressMatrix;
                } else {
                    body.assign(sizeof(NetMsg) + size_t(r(4)) * 60, 0);
                    for (size_t i = sizeof(NetMsg); i < body.size(); ++i) body[i] = uint8_t(i % 5);
                }
                NetMsg h(1020, uint32_t(body.size()));
                std::memcpy(body.data(), &h, sizeof h);
                std::vector<uint8_t> copy = body;
                side(true, [&] {
                    a = dpidForm ? ref::CallThis<uint8_t>(0x553370, static_cast<void*>(obj), body.data(), dpidTo, uint32_t(compress), uint32_t(guaranteed))
                                 : ref::CallThis<uint8_t>(0x553220, static_cast<void*>(obj), body.data(), toWho, uint32_t(compress), uint32_t(guaranteed));
                    extraA = Hex(body.data(), 20);
                });
                side(false, [&] {
                    NetMsg* m = reinterpret_cast<NetMsg*>(copy.data());
                    b = dpidForm ? mine.TransmitRemoteDataDpid(m, dpidTo, compress, guaranteed) : mine.TransmitRemoteData(m, toWho, compress, guaranteed);
                    extraB = Hex(copy.data(), 20);
                });
                break;
            }
            case 7: {
                what = "handlePlayerDrop";
                const uint32_t dpid = uint32_t(r(500));
                side(true, [&] { ref::CallThis<void>(0x553580, static_cast<void*>(obj), dpid); });
                side(false, [&] { mine.HandlePlayerDrop(dpid); });
                break;
            }
            case 8: {
                const int k = r(4);
                what = "sysMsg " + N(k);
                uint8_t msg[0x30] = {};
                const uint32_t ptype = uint32_t(r(2)), dpid = uint32_t(300 + r(3));
                std::memcpy(msg + 4, &ptype, 4);
                std::memcpy(msg + 8, &dpid, 4);
                static const uint32_t addrs[] = {0x552530, 0x552740, 0x552920, 0x552b40};
                if (k == 0 && r(2)) obj[0x56] = 0, mine.isHost_ = 0;
                side(true, [&] { a = ref::CallThis<uint8_t>(addrs[k], static_cast<void*>(obj), msg, 7u); });
                side(false, [&] {
                    b = k == 0 ? mine.SysMsgHost(msg, 7) : k == 1 ? mine.SysMsgSessionLost(msg, 7) : k == 2 ? mine.SysMsgDestroyPlayerOrGroup(msg, 7) : mine.SysMsgCreatePlayerOrGroup(msg, 7);
                });
                break;
            }
            case 9: {
                what = "setNetMsgHandler";
                // Handlers: two fake CNetMsgHandler objects; replacing one by another copies the old one's state into
                // the new one (the inlined CNetMsgHandler::copy: the byte at +4 and the parked message the old one's
                // vtable slot +8 hands over); our side copies through the callback the same way.
                struct FakeHandler {
                    void** vt;
                    uint8_t flag, pad[3];
                    uint32_t parked, source;
                };
                struct Parked {
                    static uint32_t __fastcall Get(FakeHandler* self, void*) { return self->source; }
                };
                static void* handlerVt[4] = {nullptr, nullptr, reinterpret_cast<void*>(&Parked::Get), nullptr};
                static FakeHandler handlers[2];
                auto reset = [&] {
                    for (int i = 0; i < 2; ++i) handlers[i] = {handlerVt, uint8_t(0x41 + i), {}, 0, 0x1000u + uint32_t(i)};
                };
                auto dump = [&] { return Hex(handlers, sizeof handlers); };
                void* hp = r(3) ? static_cast<void*>(&handlers[r(2)]) : nullptr;
                reset();
                side(true, [&] {
                    ref::CallThis<void>(0x553770, static_cast<void*>(obj), hp);
                    a = ref::CallThis<uint32_t>(0x5537a0, static_cast<void*>(obj));
                    extraA = dump();
                });
                reset();
                side(false, [&] {
                    mine.SetNetMsgHandler(hp, [](void* to, void* from) {
                        auto* t = static_cast<FakeHandler*>(to);
                        const auto* f = static_cast<const FakeHandler*>(from);
                        t->flag = f->flag;
                        t->parked = f->source;
                    });
                    b = int64_t(uintptr_t(mine.GetNetMsgHandler()));
                    extraB = dump();
                });
                break;
            }
            case 12: {
                // A burst: the message queue (VC6 std::deque<CNetMsg*>: 1024 per block, the map grown past 8 blocks)
                // filled by sysMsgHost / sysMsgSessionLost / sysMsgDestroyPlayerOrGroup / handlePlayerDrop and drained in part by
                // getRemoteData: the queue's block and map growth and the freed blocks' reuse inside the inlined push
                // and pop.
                burst = true;
                const int k = r(4);  // 3: handlePlayerDrop's drop messages
                // Drained whole (the queue compared after every step stays short), now and then all but a few.
                const int n = r(4) ? 1025 + r(1500) : 8200 + r(1100), drain = r(4) ? n : n - r(8);  // past 8 blocks: the map grows
                what = "burst " + N(k) + (drain == n ? " drained" : "");
                static const uint32_t addrs[] = {0x552530, 0x552740, 0x552920};
                uint8_t msg[0x30] = {};
                const uint32_t ptype = 1, dpid = 301;
                std::memcpy(msg + 4, &ptype, 4);
                std::memcpy(msg + 8, &dpid, 4);
                const uint8_t savedHost = obj[0x56];
                const uint8_t ourHost = mine.isHost_;
                side(true, [&] {
                    for (int i = 0; i < n; ++i) {
                        if (k == 0) obj[0x56] = 0;  // sysMsgHost queues its message for a session it does not host yet
                        if (k == 3) ref::CallThis<void>(0x553580, static_cast<void*>(obj), dpid);
                        else ref::CallThis<uint8_t>(addrs[k], static_cast<void*>(obj), msg, 7u);
                    }
                    for (int i = 0; i < drain; ++i) {
                        uint8_t was = 9;
                        const uint32_t m = ref::CallThis<uint32_t>(0x553040, static_cast<void*>(obj), 1u, &was);
                        if (m) ref::CallCdecl<void>(kDelete, m);
                    }
                    if (k == 0) obj[0x56] = savedHost;
                });
                side(false, [&] {
                    for (int i = 0; i < n; ++i) {
                        if (k == 0) mine.isHost_ = 0;
                        if (k == 3) mine.HandlePlayerDrop(dpid);
                        else if (k == 0) mine.SysMsgHost(msg, 7);
                        else if (k == 1) mine.SysMsgSessionLost(msg, 7);
                        else mine.SysMsgDestroyPlayerOrGroup(msg, 7);
                    }
                    for (int i = 0; i < drain; ++i) {
                        uint8_t was = 9;
                        NetMsg* m = mine.GetRemoteData(1, &was);
                        if (m) DestroyMsg(m);
                    }
                    if (k == 0) mine.isHost_ = ourHost;
                });
                break;
            }
            case 14: {
                // A compressed message whose stream does not inflate, received and then taken off the queue with the
                // rest: getRemoteData frees it and its new block and answers null (a peek would leave the freed
                // message in the queue: not run).
                what = "corrupt compressed";
                pollBurst = true;
                side(true, [&] {
                    g_corruptNext = true;
                    ref::CallThis<uint8_t>(0x552b60, static_cast<void*>(obj));
                    g_corruptNext = false;
                    for (int i = 0; i < 40 && !ImageQueue(obj).empty(); ++i) {
                        uint8_t was = 9;
                        const uint32_t m = ref::CallThis<uint32_t>(0x553040, static_cast<void*>(obj), 1u, &was);
                        extraA += MsgBytes(reinterpret_cast<void*>(uintptr_t(m))) + " " + N(was) + ";";
                        if (m) ref::CallCdecl<void>(kDelete, m);
                    }
                });
                side(false, [&] {
                    g_corruptNext = true;
                    mine.PollRemote();
                    g_corruptNext = false;
                    for (int i = 0; i < 40 && !mine.msgQueue_.empty(); ++i) {
                        uint8_t was = 9;
                        NetMsg* m = mine.GetRemoteData(1, &was);
                        extraB += MsgBytes(m) + " " + N(was) + ";";
                        if (m) DestroyMsg(m);
                    }
                });
                break;
            }
            case 13: {
                // pollRemote's own burst: n plain messages received (the fake's receive errors end a poll early: polled
                // again until all came), queued by pollRemote's inlined push_back (a new block at each 1024, the map
                // grown past 8 blocks), then drained by getRemoteData, all of them or all but some (the destructor
                // frees the rest at the run's end).
                const int n = r(3) ? 1030 + r(1500) : 8200 + r(1200), drain = r(3) ? n : n - r(3000);
                what = std::string("pollRemote burst") + (drain == n ? " drained" : "");
                pollBurst = true;
                g_burstDestroy = r(2) != 0;  // handleLowLevelMsg's inlined handlePlayerDrop pushes the drops
                if (g_burstDestroy) what += " drops";
                auto pump = [&](auto&& poll) {
                    g_pollBurst = n;
                    for (int guard = 0; g_pollBurst > 0 && guard < 100000; ++guard) poll();
                    poll();  // the last "no messages"
                    g_pollBurst = -1;
                };
                side(true, [&] {
                    pump([&] { ref::CallThis<uint8_t>(0x552b60, static_cast<void*>(obj)); });
                    for (int i = 0; i < drain; ++i) {
                        uint8_t was = 9;
                        const uint32_t m = ref::CallThis<uint32_t>(0x553040, static_cast<void*>(obj), 1u, &was);
                        if (m) ref::CallCdecl<void>(kDelete, m);
                    }
                });
                side(false, [&] {
                    pump([&] { mine.PollRemote(); });
                    for (int i = 0; i < drain; ++i) {
                        uint8_t was = 9;
                        NetMsg* m = mine.GetRemoteData(1, &was);
                        if (m) DestroyMsg(m);
                    }
                });
                break;
            }
            default: {
                what = "sendIt";
                std::vector<uint8_t> body(sizeof(NetMsg) + 8, 1);
                NetMsg h(1003, uint32_t(body.size()));
                std::memcpy(body.data(), &h, sizeof h);
                const uint32_t dpidTo = uint32_t(300 + r(3)), gu = uint32_t(r(2));
                // Now and then six failures and more in a row: the retry question (accepted: six more tries).
                if (r(5) == 0) image.failStreak = ours.failStreak = 6 + r(9), what += " failing";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x5533d0, static_cast<void*>(obj), body.data(), dpidTo, gu); });
                side(false, [&] { b = mine.SendIt(reinterpret_cast<NetMsg*>(body.data()), dpidTo, gu != 0); });
                break;
            }
            }
            ++opCount[what];
            const std::string at = "run " + N(run) + " step " + N(step) + " " + what;
            if (image.log != ours.log) {
                size_t i = 0;
                while (i < image.log.size() && i < ours.log.size() && image.log[i] == ours.log[i]) ++i;
                fail(at + ": log differs at " + N(int64_t(i)) + ": image '" + (i < image.log.size() ? image.log[i] : "<end>") +
                     "', port '" + (i < ours.log.size() ? ours.log[i] : "<end>") + "'");
                break;
            }
            image.log.clear(), ours.log.clear();
            if (a != b || extraA != extraB) {
                fail(at + ": result " + N(a) + " '" + extraA.substr(0, 160) + "' vs " + N(b) + " '" + extraB.substr(0, 160) + "'");
                break;
            }
            // The queues, message by message.
            const std::vector<uint32_t> q = ImageQueue(obj);
            bool same = q.size() == mine.msgQueue_.size();
            for (size_t i = 0; same && i < q.size(); ++i) {
                const bool nullA = q[i] == 0, nullB = mine.msgQueue_[i] == nullptr;
                if (nullA != nullB || (!nullA && MsgBytes(reinterpret_cast<void*>(uintptr_t(q[i]))) != MsgBytes(mine.msgQueue_[i]))) same = false;
            }
            if (!same) {
                fail(at + ": queue (" + N(int64_t(q.size())) + " vs " + N(int64_t(mine.msgQueue_.size())) + ")");
                break;
            }
            if (At<int32_t>(self + 0x40) != mine.res_ || obj[0x56] != mine.isHost_ || At<int32_t>(kRemoteOn) != rg.remoteOn ||
                At<uint32_t>(kThisDpid) != rg.thisDpid) {
                fail(at + ": state");
                break;
            }
        }
        // One run in two ends with both destructors (CDPlayHeroes::~CDPlayHeroes GOG 0x552320: the queue's messages,
        // the message buffer and the queue's blocks freed, then CDPlayLobby's and CDPlay's releases, which the fakes
        // log); else the image's queue and message buffer are freed by hand (its destructor's queue part).
        if (bad < 10 && (r(2) || pollBurst)) {
            side(true, [&] { ref::CallThis<void>(0x552320, static_cast<void*>(obj)); });
            side(false, [&] { holder.reset(); });
            if (image.log != ours.log) {
                std::string d;
                for (const auto& l : image.log) d += " [" + l + "]";
                d += " vs";
                for (const auto& l : ours.log) d += " [" + l + "]";
                fail("run " + N(run) + " destructors:" + d);
            }
            image.log.clear(), ours.log.clear();
            ++opCount["destructors"];
            continue;
        }
        for (uint32_t m : ImageQueue(obj))
            if (m) ref::CallCdecl<void>(kDelete, m);
        if (At<uint32_t>(self + 0x60)) ref::CallCdecl<void>(kDelete, At<uint32_t>(self + 0x60));
        const uint32_t* d = reinterpret_cast<const uint32_t*>(obj + 0x68);
        if (d[9]) {
            for (uint32_t n = d[4]; n <= d[8]; n += 4) ref::CallCdecl<void>(kDelete, At<uint32_t>(n));
            ref::CallCdecl<void>(kDelete, d[9]);
        }
        for (NetMsg* m : mine.msgQueue_)
            if (m) DestroyMsg(m);
        mine.msgQueue_.clear();
        mine.dp_ = nullptr;
        mine.lobby_ = nullptr;
    }
    (void)kNew;
    std::string ops;
    for (const auto& [k, v] : opCount) ops += " " + k + "=" + N(v);
    std::printf("    Diff_RemoteSession: %d runs, %d steps (%d sends of the compression matrix);%s\n", runs, steps,
                compressMatrix, ops.c_str());
}

// The image's own CDPlayHeroes and ours in one session over our DirectPlay transport (h3/net/transport, the
// in-process network): the image hosts (CDPlay::hostSession, createPlayer), ours enumerates, joins and creates its
// player; then game messages go both ways (transmitRemoteData to a seat or to all, compressed or not, of any size;
// pollRemote and getRemoteData on the receiving side) and each must arrive as the sender built it (stamped with the
// sender's seat and DirectPlay id, uncompressed). At the end one side's player leaves and the other's pollRemote must
// queue its drop message (RS_PLAYER_DROPPED).
TEST(Diff_NetLoopback) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    g_texts.assign(400, std::string());
    for (size_t i = 0; i < g_texts.size(); ++i) g_texts[i] = "text" + N(int64_t(i));
    g_textPtrs.clear();
    for (auto& t : g_texts) g_textPtrs.push_back(t.c_str());
    alignas(4) static uint8_t textRes[0x40];
    const uint32_t lines = uint32_t(uintptr_t(g_textPtrs.data()));
    std::memcpy(textRes + 0x20, &lines, 4);
    alignas(4) static uint8_t wm[0x100];
    static std::vector<uint8_t> game(0x20b98 + 0x168 * 8 + 0x100);
    Saved saved[] = {{kRemoteOn, 4}, {kThisDpid, 4}, {kLocalGamePos, 4}, {kGame, 4}, {kGeneralText, 4}, {kWindowManager, 4},
                     {0x69d7b0, 0x30}, {0x69d808, 4}, {0x69d804, 1}, {0x6989f0, 4}, {0x69923c, 4}, {0x69d608, 0x20}};
    (void)saved;
    static int32_t videoState = 0;
    At<uint32_t>(0x69923c) = uint32_t(uintptr_t(&videoState));
    alignas(4) static uint8_t chatLines[20 * 0x88];
    At<uint32_t>(0x69d7b0) = uint32_t(uintptr_t(chatLines));
    At<uint32_t>(0x69d808) = 0;
    At<uint32_t>(kGeneralText) = uint32_t(uintptr_t(textRes));
    At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(wm));
    At<uint32_t>(kGame) = uint32_t(uintptr_t(game.data()));
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* fn) {
        patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, fn)));
    };
    jump(kGameTime, reinterpret_cast<const void*>(&img::GameTime));
    jump(kDelay, reinterpret_cast<const void*>(&img::Delay));
    jump(kGetPlayerName, reinterpret_cast<const void*>(&img::GetPlayerName));
    jump(kAddChat, reinterpret_cast<const void*>(&img::AddChat));
    jump(kNormalDialog, reinterpret_cast<const void*>(&img::NormalDialog));
    jump(kNormalDialogTimeOut, reinterpret_cast<const void*>(&img::NormalDialogTimeOut));
    jump(kRemoteCleanup, reinterpret_cast<const void*>(&img::RemoteCleanup));
    jump(kShutDown, reinterpret_cast<const void*>(&img::ShutDown));

    Side log;
    g = &log;
    auto net = std::make_shared<h3::net::transport::LocalNetwork>();
    h3::net::transport::Service svc(net);
    std::mt19937 rng(9091);
    int sent = 0, received = 0, compressed = 0, drops = 0;
    for (int run = 0; run < 12 && bad < 10; ++run) {
        // The image's session object (CDPlayLobby's constructor, CDPlayHeroes' vtable) over our COM objects.
        alignas(4) static uint8_t obj[0xf4];
        std::memset(obj, 0, sizeof obj);
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(obj));
        const uint32_t self = uint32_t(uintptr_t(obj));
        At<uint32_t>(self) = kHeroesVt;
        IDirectPlay4A* imageDp = svc.NewDirectPlay();
        IDirectPlayLobby3A* imageLobby = svc.NewLobby();
        At<uint32_t>(self + 0x2c) = uint32_t(uintptr_t(imageDp));
        At<uint32_t>(self + 0x58) = uint32_t(uintptr_t(imageLobby));
        RemoteSessionGame rg;
        std::vector<uint32_t> dpids(8, 0);
        rg.playerDpid = [&](int32_t i) { return i >= 0 && i < 8 ? dpids[size_t(i)] : 0u; };
        OurCom com;
        Host host;
        host.rg = &rg;
        DPlayHeroes mine(com, rg, host);
        mine.dp_ = svc.NewDirectPlay();
        mine.lobby_ = svc.NewLobby();
        // The connection (an INet address: this machine), the image hosting, ours joining.
        const DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip},
                                               {kDpaidINet, 1, ""}};
        std::vector<uint8_t> address = h3::net::transport::PackAddress(e, 2);
        imageDp->InitializeConnection(address.data(), 0);
        mine.dp_->InitializeConnection(address.data(), 0);
        char sessionName[] = "Loop", imageName[] = "Image", ourName[] = "Ours";
        const uint8_t hosted =
            ref::CallThis<uint8_t>(0x496db0, static_cast<void*>(obj), sessionName, 4u, 8u, static_cast<char*>(nullptr));
        const uint32_t imageId = ref::CallThis<uint32_t>(0x496fc0, static_cast<void*>(obj), imageName,
                                                         static_cast<void*>(nullptr), 0u, static_cast<void*>(nullptr));
        AutoArray<DPlaySession> sessions;
        const bool joined = hosted && imageId && mine.EnumSessions(&sessions, 100, 0x42) && sessions.GetCount() == 1 &&
                            mine.JoinSession(&sessions.Get(0)->guidInstance, nullptr);
        const uint32_t ourId = joined ? mine.CreatePlayer(ourName, nullptr, 0, nullptr) : 0;
        if (!hosted || !imageId || !joined || !ourId) {
            fail("run " + N(run) + ": the session (hosted " + N(hosted) + ", joined " + N(joined) + ")");
            break;
        }
        const int32_t imagePos = int32_t(rng() % 8);
        int32_t ourPos = int32_t(rng() % 7);
        if (ourPos >= imagePos) ++ourPos;
        dpids[size_t(imagePos)] = imageId;
        dpids[size_t(ourPos)] = ourId;
        for (int i = 0; i < 8; ++i) std::memcpy(game.data() + 0x20b98 + 0x168 * i, &dpids[size_t(i)], 4);
        At<int32_t>(kRemoteOn) = 1;
        At<uint32_t>(kThisDpid) = imageId;
        At<int32_t>(kLocalGamePos) = imagePos;
        rg.remoteOn = 1;
        rg.thisDpid = ourId;
        rg.localGamePos = ourPos;
        // The image's pollRemote / getRemoteData until a message (or none after a few polls).
        auto imageTake = [&]() -> std::vector<uint8_t> {
            for (int k = 0; k < 4; ++k) {
                ref::CallThis<uint8_t>(0x552b60, static_cast<void*>(obj));
                uint8_t was = 0;
                const uint32_t m = ref::CallThis<uint32_t>(0x553040, static_cast<void*>(obj), 1u, &was);
                if (!m) continue;
                const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(m));
                uint32_t size;
                std::memcpy(&size, p + 12, 4);
                std::vector<uint8_t> v(p, p + size);
                ref::CallCdecl<void>(kDelete, m);
                return v;
            }
            return {};
        };
        auto ourTake = [&]() -> std::vector<uint8_t> {
            for (int k = 0; k < 4; ++k) {
                mine.PollRemote();
                NetMsg* m = mine.GetRemoteData(1, nullptr);
                if (!m) continue;
                std::vector<uint8_t> v(reinterpret_cast<uint8_t*>(m), reinterpret_cast<uint8_t*>(m) + m->size);
                DestroyMsg(m);
                return v;
            }
            return {};
        };
        static const int32_t kTypes[] = {1001, 1003, 1016, 1049, 1066, 1074, 1080};
        for (int step = 0; step < 30 && bad < 10; ++step) {
            const bool fromImage = rng() % 2 == 0;
            const bool compress = rng() % 2 == 0, toAll = rng() % 3 == 0;
            compressed += compress;
            std::vector<uint8_t> body(size_t(4 + rng() % (rng() % 4 == 0 ? 3000 : 60)));
            const int pattern = int(rng() % 3);
            for (size_t i = 0; i < body.size(); ++i) body[i] = uint8_t(pattern == 0 ? rng() : pattern == 1 ? i % 5 : 0);
            std::vector<uint8_t> msg(sizeof(NetMsg) + body.size());
            NetMsg h(kTypes[rng() % std::size(kTypes)], uint32_t(msg.size()));
            std::memcpy(msg.data(), &h, sizeof h);
            std::memcpy(msg.data() + sizeof h, body.data(), body.size());
            std::vector<uint8_t> expect = msg;
            const int32_t senderPos = fromImage ? imagePos : ourPos;
            const uint32_t senderId = fromImage ? imageId : ourId;
            std::memcpy(expect.data(), &senderPos, 4);
            std::memcpy(expect.data() + 4, &senderId, 4);
            std::vector<uint8_t> got;
            uint8_t ok;
            if (fromImage) {
                ok = ref::CallThis<uint8_t>(0x553220, static_cast<void*>(obj), msg.data(), toAll ? 0x7f : ourPos,
                                            uint32_t(compress), 1u);
                got = ourTake();
            } else {
                ok = mine.TransmitRemoteData(reinterpret_cast<NetMsg*>(msg.data()), toAll ? 0x7f : imagePos, compress,
                                             true);
                got = imageTake();
            }
            ++sent;
            received += !got.empty();
            // The uncompressed-size word as delivered (the receiver's uncompress keeps the sender's word).
            if (got.size() == expect.size()) std::memcpy(expect.data() + 16, got.data() + 16, 4);
            if (!ok || got != expect) {
                fail("run " + N(run) + " step " + N(step) + (fromImage ? " image->ours" : " ours->image") + ": sent " +
                     N(ok) + ", got " + MsgBytes(got.empty() ? nullptr : got.data()) + ", expected " +
                     MsgBytes(expect.data()));
                break;
            }
        }
        // A player leaves: the other side's pollRemote turns DPSYS_DESTROYPLAYERORGROUP into its drop message.
        const bool imageLeaves = run % 2 == 0;
        std::vector<uint8_t> dropped;
        if (imageLeaves) {
            ref::CallThis<uint8_t>(0x497040, static_cast<void*>(obj), imageId);
            dropped = ourTake();
        } else {
            mine.DestroyPlayer(ourId);
            dropped = imageTake();
        }
        drops += !dropped.empty();
        if (dropped.size() < sizeof(NetMsg)) {
            fail("run " + N(run) + ": no drop message");
        } else {
            NetMsg d;
            std::memcpy(&d, dropped.data(), sizeof d);
            if (d.subType != kRsPlayerDropped) fail("run " + N(run) + ": the drop message " + MsgBytes(dropped.data()));
        }
        // Both sessions closed; the image's queue blocks freed.
        imageDp->Close();
        mine.dp_->Close();
        for (uint32_t m : ImageQueue(obj))
            if (m) ref::CallCdecl<void>(kDelete, m);
        if (At<uint32_t>(self + 0x60)) ref::CallCdecl<void>(kDelete, At<uint32_t>(self + 0x60));
        // (the deque's blocks and map are left: the image's pops moved its nodes; a few bytes a run)
        for (NetMsg* m : mine.msgQueue_)
            if (m) DestroyMsg(m);
        mine.msgQueue_.clear();
        imageDp->Release();
        imageLobby->Release();
        mine.dp_->Release();
        mine.lobby_->Release();
        mine.dp_ = nullptr;
        mine.lobby_ = nullptr;
    }
    g = nullptr;
    std::printf("    Diff_NetLoopback: %d messages sent, %d received (%d asked compressed), %d drops; sessions left %d\n",
                sent, received, compressed, drops, int(net->SessionCount()));
    CHECK(sent > 100);
    CHECK_EQ(received, sent);
    CHECK_EQ(int(net->SessionCount()), 0);
    CHECK_EQ(bad, 0);
}
