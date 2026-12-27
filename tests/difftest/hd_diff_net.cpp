// HD Mod in a network game, against the running modules (h3/ui/menu/hd_lobby_net.cpp, h3/mod/hdplus.h):
//   HdNet_VersionCheck  HD+'s handler of the lobby's messages: which of them it takes as a player without HD+, and the
//                       refusal it sends.
//   HdNet_SetupMessages message 0x8a3: what HD's own sender makes, byte by byte; what the guest's handler takes.
//   HdNet_TurnBegin     the save at the start of a turn: the network game only, not the hot seat.
//   HdNet_WaitJumps     the four jumps of the network's waits.
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/lobby_net.h"
#include "test.h"

namespace {

using namespace h3::ui::menu;
using calltrap::Call;
using calltrap::Conv;

// HD_SOD.dll's functions and globals (offsets).
constexpr uint32_t kCheck = 0x97130, kSend = 0xcabd0, kSendTemplate = 0xb1790, kSetupHandler = 0xbfe80, kTurnBegin = 0x9a5c0,
                   kDialog = 0xd2c40;
constexpr uint32_t kTemplateLines = 0x10bb240, kChosen = 0x119dac, kTeams = 0x11494c, kSimultaneous = 0x10bb194;
// The exe's (ENG HD).
constexpr uint32_t kSendMapChange = 0x481cb0, kLocalGamePos = 0x4ce6e0, kDestroySession = 0x5548a0, kSaveGame = 0x4beb60;
constexpr uint32_t kRemoteOn = 0x69959c, kDPlay = 0x69d858, kProtocol = 0x698a40, kWindow = 0x69fc44;
constexpr size_t kIsHost = 0x90, kVersionAt = 0x1874, kWindowSize = 0x2000;

uint8_t* Hd(uint32_t rva) { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")) + rva; }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class T>
T& Image(uint32_t va) {
    return *reinterpret_cast<T*>(uintptr_t(va));
}
template <class T>
class Kept {
public:
    Kept(T& at, T value) : at_(at), before_(at) { at_ = value; }
    ~Kept() { at_ = before_; }
    Kept(const Kept&) = delete;
    Kept& operator=(const Kept&) = delete;

private:
    T& at_;
    T before_;
};
std::vector<uint8_t> Bytes(uint32_t msg) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(msg));
    int32_t size = 0;
    std::memcpy(&size, p + 0xc, 4);
    return {p, p + std::clamp(size, 0, 0x4000)};
}

// The lobby's window, DirectPlay's object and what HD sends.
struct Net {
    calltrap::Traps traps;
    std::vector<uint8_t> window = std::vector<uint8_t>(kWindowSize, 0);
    void* playVt[kIsHost / 4 + 1] = {};
    void* play[4] = {playVt};
    void* hookVt[16] = {};
    void* hook[4] = {hookVt};
    std::vector<std::vector<uint8_t>> sent;
    int host = 1, left = 0, dialogs = 0, passed = 0;
    Kept<uint32_t> keepWindow{Image<uint32_t>(kWindow), U(window.data())}, keepPlay{Image<uint32_t>(kDPlay), U(play)};
    Kept<int32_t> keepRemote{Image<int32_t>(kRemoteOn), 1};

    Net() {
        std::memcpy(window.data() + kVersionAt, "3.2 stand", 10);
        playVt[kIsHost / 4] = traps.Thunk(0, Conv::Callee, [this](const Call&) { return uint32_t(host); });
        void* original = traps.Thunk(3, Conv::Callee, [this](const Call&) { return ++passed, 0u; });
        hookVt[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return U(original); });
        // sendMapChange(msg): fastcall, the message in ecx.
        traps.Add(kSendMapChange, 0, Conv::Callee, [this](const Call& c) { return sent.push_back(Bytes(c.ecx)), 1u; });
        traps.Add(kLocalGamePos, 0, Conv::Callee, [](const Call&) { return 3u; });
        traps.Add(kDestroySession, 0, Conv::Callee, [this](const Call&) { return ++left, 0u; });
        DWORD old = 0;
        VirtualProtect(Hd(kDialog), 16, PAGE_EXECUTE_READWRITE, &old);
        traps.Add(U(Hd(kDialog)), 0, Conv::Cdecl, [this](const Call&) { return ++dialogs, 0u; });
    }
};

void Same(const char* what, const std::vector<uint8_t>& hd, const std::vector<uint8_t>& ours) {
    if (hd == ours) return;
    size_t at = 0;
    while (at < hd.size() && at < ours.size() && hd[at] == ours[at]) ++at;
    test::Fail(__FILE__, __LINE__, std::string(what) + ": " + std::to_string(hd.size()) + " and " + std::to_string(ours.size()) +
                                       " bytes, the first difference at " + std::to_string(at));
}

}  // namespace

TEST(HdNet_VersionCheck) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    Net n;
    std::mt19937 r(0x97130);
    int bad = 0, refused = 0;
    bool shown[2] = {};
    for (int c = 0; c < 600 && bad < 5; ++c) {
        const bool joining = c % 2 == 0;
        LobbyMsg m(joining ? kRsNewPlayer : kRsUpdatePlayerPos, joining ? 0x48 : 0x7d4);
        for (int tags = int(r() % 3); tags > 0; --tags) {
            const bool right = r() % 3 == 0;
            if (right) {
                PutHdPlusTag(m);
            } else {
                const size_t at = m.bytes.size();
                m.bytes.resize(at + 0xc);
                m.Put32(at, r() % 2 ? 4 : int(r() % 9));
                m.Put32(at + 4, int(0x14 + r() % 3));
                m.Put32(0xc, int32_t(m.bytes.size()));
            }
        }
        n.sent.clear();
        n.left = n.dialogs = 0;
        const int taken = reinterpret_cast<int(__stdcall*)(void*)>(Hd(kCheck))(m.bytes.data());
        const bool ours = LacksHdPlusTag(m);
        if ((taken != 0) != ours && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": HD " + std::to_string(taken) + ", ours " + std::to_string(ours));
        if (!taken) continue;
        ++refused;
        CHECK_EQ(n.dialogs, 1);
        CHECK_EQ(n.left, joining ? 0 : 1);  // a guest leaves, the host stays
        CHECK_EQ(n.sent.size(), size_t(1));
        if (n.sent.size() != 1) continue;
        const std::string text = reinterpret_cast<const char*>(n.sent[0].data() + 0x28);
        if (!shown[joining]) std::printf("  the refusal: %s\n", text.c_str());
        shown[joining] = true;
        Same("the refusal", n.sent[0], RefusalMsg("3.2 stand", text).bytes);
    }
    std::printf("  %d refused\n", refused);
    CHECK(refused > 50 && refused < 550);
}

TEST(HdNet_SetupMessages) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    Net n;
    const auto one = [&](const char* what, const LobbyMsg& ours) {
        CHECK_EQ(n.sent.size(), size_t(1));
        if (n.sent.size() == 1) Same(what, n.sent[0], ours.bytes);
        n.sent.clear();
    };
    using Send = uint32_t(__cdecl*)(int type, int count, ...);
    const Send send = reinterpret_cast<Send>(Hd(kSend));
    HdTeams teams = {0, 1, 1, 0, 2, 3, 2, 7};
    int32_t halves[2];
    std::memcpy(halves, teams.data(), sizeof halves);
    send(0x8a3, 3, 2, halves[0], halves[1]);
    one("teams", HdTeamsMsg(3, teams));
    for (int k = 0; k < 8; ++k) {
        send(0x8a3, 4, 6, k & 1, k >> 1 & 1, k >> 2);
        one("roads", HdRoadsMsg(3, {(k & 1) != 0, (k & 2) != 0, (k & 4) != 0}));
    }
    send(0x8a3, 1, 8);
    one("a new list", HdNewListMsg(3));
    for (const std::string& line : {std::string("Jebus Cross  2-4"), std::string(), std::string(90, 'x')}) {
        const char* lines[1] = {line.c_str()};
        const Kept<uint32_t> list(*reinterpret_cast<uint32_t*>(Hd(kTemplateLines)), U(lines));
        const Kept<int32_t> chosen(*reinterpret_cast<int32_t*>(Hd(kChosen)), 0);
        reinterpret_cast<void (*)()>(Hd(kSendTemplate))();
        one("a template", HdTemplateMsg(3, line));
    }
    // The guest's side: the teams are taken, the host's own are not touched; other messages go to the original.
    using Handler = void(__stdcall*)(void* hook, void* window, void* msg, int);
    const Handler handle = reinterpret_cast<Handler>(Hd(kSetupHandler));
    HdTeams& kept = *reinterpret_cast<HdTeams*>(Hd(kTeams));
    const HdTeams before = kept;
    calltrap::Traps free;
    free.Add(0x60b0f0, 1, Conv::Cdecl, [](const Call&) { return 0u; });  // operator delete: the message is ours
    for (const int host : {1, 0}) {
        kept = {};
        n.host = host;
        LobbyMsg m = HdTeamsMsg(0, teams);
        handle(n.hook, n.window.data(), m.bytes.data(), 0);
        CHECK(kept == (host ? HdTeams{} : teams));
        CHECK_EQ(n.passed, 0);
    }
    kept = before;
    LobbyMsg other(kRsChatMsg, 0x18);
    handle(n.hook, n.window.data(), other.bytes.data(), 0);
    CHECK_EQ(n.passed, 1);
}

TEST(HdNet_TurnBegin) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    calltrap::Traps traps;
    std::vector<std::string> saves;
    int popups = 0;
    traps.Add(kSaveGame, 5, Conv::Callee, [&](const Call& c) {
        saves.push_back(std::string(reinterpret_cast<const char*>(uintptr_t(c.A(0)))) + " " + std::to_string(c.I(1)) +
                        std::to_string(c.I(2)) + std::to_string(c.I(3)) + std::to_string(c.I(4)));
        return 1u;
    });
    void* popup = traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++popups, 0u; });
    void* vt[16] = {};
    vt[0x2c / 4] = traps.Thunk(1, Conv::Callee, [popup](const Call&) { return U(popup); });
    void* hook[4] = {vt};
    const Kept<int32_t> simultaneous(*reinterpret_cast<int32_t*>(Hd(kSimultaneous)), 0);
    constexpr int kHotSeat = 3;
    for (const int remote : {0, 1})
        for (int protocol = 0; protocol < 5; ++protocol) {
            const Kept<int32_t> on(Image<int32_t>(kRemoteOn), remote), type(Image<int32_t>(kProtocol), protocol);
            saves.clear();
            reinterpret_cast<void(__stdcall*)(void*)>(Hd(kTurnBegin))(hook);
            // ours: StartLocalPlayerTurn (net_game.cpp) with NetSession::SaveTurnBegin
            const bool ours = remote && protocol != kHotSeat;
            CHECK_EQ(saves.size(), size_t(ours));
            if (!saves.empty()) CHECK(saves[0] == "TURN_BEGIN 1110");
        }
    CHECK_EQ(popups, 10);
}

TEST(HdNet_WaitJumps) {
    if (!GetModuleHandleA("HD_SOD.dll")) SKIP("no HD_SOD.dll");
    // CAnimatedDlg::tickAnimation, CWaitForReadyPlayersDlg::handleMessage (two), CNewPlayerUpdateProc::tick: the
    // limits of the comparisons, and which side of the limit goes on.
    struct Site {
        uint32_t at;
        int32_t limit;
        bool above;  // goes on above the limit (jle / jbe skips), else from it on (jl / jb skips)
    };
    constexpr Site kSites[] = {{0x55521b, 200, false}, {0x5555b9, 1000, true}, {0x555626, 3000, false}, {0x578e43, 75, false}};
    const h3::mod::Options before = h3::mod::Current();
    for (const Site& s : kSites) {
        const uint8_t* code = reinterpret_cast<const uint8_t*>(uintptr_t(s.at));
        const uint8_t jump = code[0] == 0x0f ? uint8_t(code[1] - 0x10) : code[0];
        if (jump != (s.above ? 0x76 : 0x72))  // jbe, jb
            test::Fail(__FILE__, __LINE__, "the jump at " + std::to_string(s.at) + " is " + std::to_string(int(jump)));
        for (const bool on : {false, true})
            for (const uint32_t waited : {0u, uint32_t(s.limit) - 1, uint32_t(s.limit), uint32_t(s.limit) + 1, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
                h3::mod::Current().hd.plus = on;
                const int64_t ours = h3::mod::NetWaited(waited + 77, 77);
                const bool goes = s.above ? ours > s.limit : ours >= s.limit;
                const bool theirs = on ? (s.above ? waited > uint32_t(s.limit) : waited >= uint32_t(s.limit))
                                       : (s.above ? int32_t(waited) > s.limit : int32_t(waited) >= s.limit);
                CHECK_EQ(int(goes), int(theirs));
            }
    }
    h3::mod::Current() = before;
}
