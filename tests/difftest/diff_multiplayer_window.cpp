// Diff test of the multiplayer setup window (src/h3/ui/menu/multiplayer_window): the image's doMultiPlayerWindow and
// ours run over the screens' stand (screen_stand.h) with the same synthetic input - moves, clicks on the protocol,
// host, join, search, cancel and online buttons, the session rows and the slider, typing into the name and the
// dialogs' fields (Tab / Shift+Tab / Enter / keypad 2 and 8 between them), Escape at the end - and the same seeded
// outside world:
//   - DirectPlay: each side's CDPlayHeroes (the image's object, the port's net::DPlayHeroes) over the fake
//     IDirectPlay4A / IDirectPlayLobby3A of dplay_fake.h, here enumerating up to 17 sessions with and without the
//     player-name separator, closed, full and password-protected ones, and opening with success, a user cancel, a bad
//     password or other errors;
//   - remote.cpp's game side, which is not this module's (initRemote, initConnection, remoteCleanup): recorders with
//     the same effect on each side's globals (initConnection creates the session object and draws its result);
//   - the platform: ShowCursor, Sleep, DeleteFileA, GetKeyState(VK_SHIFT), CreateEventA (CHourGlass's mouse thread;
//     it fails: no thread), ShellExecuteA, _chdir, shutDown and Winsock 1.1 (WSOCK32's ordinals) as recorders that
//     both sides share.
// Compared: the screens, blits, pointers and message boxes (Screens::Compare), the DirectPlay and recorder logs, the
// dialog result and the globals (the protocol, the extended and base types, the remote-receive flag, the local
// player's info, the config's player name, the hot seat's roster).
#include <windows.h>
#include <stdlib.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/game/prefs.h"
#include "h3/net/remote.h"
#include "h3/ui/menu/multiplayer_window.h"
#include "test.h"

#include "difftest/dplay_fake.h"

using namespace h3::ui;
using namespace h3::ui::menu;
using namespace h3::net;

namespace {
using namespace dpfake;

// GOG addresses.
constexpr uistand::GogAddr kDoMultiPlayerWindow = 0x4f0590, kInitRemote = 0x554410, kInitConnection = 0x5556e0,
                   kRemoteCleanup = 0x5544b0, kChDir = 0x6194d0, kShutDown = 0x4f3690, kLobbyCtor = 0x498870,
                   kHeroesVt = 0x640d04, kDelete = 0x60ab30;
constexpr uistand::GogAddr kConfig = 0x698758, kNoCdRom = 0x698a2c, kVideoGameState = 0x69923c, kMpNetProtocol = 0x6989f0,
                   kMpExtendedType = 0x69927c, kMpBaseType = 0x6994e4, kWaitForRemote = 0x699288,
                   kThisNetPlayer = 0x69d608, kHotSeatMan = 0x69ca50, kDPlay = 0x69d808, kGameMode = 0x69d804,
                   kMpWindow = 0x69ca28, kMouseThread = 0x69fdcc;
// IAT slots.
constexpr uistand::GogAddr kIatSleep = 0x63a0a8, kIatCreateEvent = 0x63a0cc, kIatDeleteFile = 0x63a198,
                   kIatGetKeyState = 0x63a294, kIatShowCursor = 0x63a314, kIatShellExecute = 0x63a250;
constexpr uistand::GogAddr kIatCloseSocket = 0x63a360, kIatInetNtoa = 0x63a364, kIatGetHostName = 0x63a368,
                   kIatIoctl = 0x63a36c, kIatBind = 0x63a370, kIatHtonl = 0x63a374, kIatWsaStartup = 0x63a378,
                   kIatGetHostByName = 0x63a37c, kIatHtons = 0x63a380, kIatSocket = 0x63a384;
constexpr int kReturnCancel = 0x7801;

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// The fake DirectPlay with this window's sessions and open results.
class MpFakeDp : public FakeDp {
public:
    HResult __stdcall EnumSessions(DpSessionDesc2* d, uint32_t timeout, DpEnumSessionsCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumSessions " + Hex(d, sizeof *d) + " " + N(timeout) + " " + N(f));
        const int n = g->Draw(3) == 0 ? 0 : g->Draw(18);
        for (int i = 0; i < n; ++i) {
            DpSessionDesc2 s;
            std::memset(&s, 0, sizeof s);
            s.size = sizeof s;
            static const uint32_t flags[] = {0, 0, 0x400, 0x20, 1, 0x404};
            s.flags = flags[g->Draw(6)];
            s.guidInstance.Data1 = uint32_t(100 + i);
            s.maxPlayers = uint32_t(2 + g->Draw(7));
            s.currentPlayers = uint32_t(g->Draw(9));
            char name[64];
            if (g->Draw(3))
                std::snprintf(name, sizeof name, "Game %d\xfaPlayer %d", g->Draw(100), g->Draw(100));
            else
                std::snprintf(name, sizeof name, "Lone %d", g->Draw(100));
            s.sessionName = name;
            uint32_t t = 0;
            L("dp.cb session -> " + N(cb(&s, &t, 0, ctx)));
        }
        uint32_t t = 0;
        L("dp.cb timeout -> " + N(cb(nullptr, &t, 1, ctx)));
        const int k = g->Draw(8);
        const HResult r = k < 6 ? 0 : k == 6 ? DpErr(0x118) : HResult(0x80004005u);
        L("dp.EnumSessions end -> " + H(r));
        return r;
    }
    HResult __stdcall Open(DpSessionDesc2* d, uint32_t f) override {
        const int k = g->Draw(10);
        const HResult r = k < 6 ? 0 : k == 6 ? DpErr(0x118) : k == 7 ? DpErr(0x154) : k == 8 ? HResult(0x80004005u) : DpErr(150);
        L("dp.Open " + N(d->flags) + " " + G(&d->guidInstance) + " " + N(d->maxPlayers) + " " + S(d->sessionName) + " " +
          S(d->password) + " " + N(f) + " -> " + H(r));
        return r;
    }
};

// ---- the recorders both sides share ----
bool g_imageSide = false;
int16_t ShiftState() {
    const int16_t v = g->Draw(4) == 0 ? int16_t(-32768) : int16_t(0);
    L("shift " + N(v));
    return v;
}
namespace rec {
void __stdcall SleepRec(DWORD ms) {
    if (!g) return ::Sleep(ms);
    L("sleep " + N(ms));
}
int __stdcall ShowCursorRec(BOOL show) {
    if (!g) return ::ShowCursor(show);
    L("showCursor " + N(show));
    return 0;
}
BOOL __stdcall DeleteFileRec(LPCSTR path) {
    if (!g) return ::DeleteFileA(path);
    L(std::string("deleteFile ") + path);
    return TRUE;
}
SHORT __stdcall GetKeyStateRec(int vk) {
    if (!g || vk != VK_SHIFT) return ::GetKeyState(vk);
    return ShiftState();
}
HANDLE __stdcall CreateEventRec(LPSECURITY_ATTRIBUTES a, BOOL manual, BOOL initial, LPCSTR name) {
    if (!g) return ::CreateEventA(a, manual, initial, name);
    L("createEvent " + N(manual) + " " + N(initial));
    return nullptr;
}
HINSTANCE __stdcall ShellExecuteRec(HWND, LPCSTR verb, LPCSTR file, LPCSTR params, LPCSTR dir, INT show) {
    L(std::string("shellExecute ") + S(verb) + " " + S(file) + " " + S(params) + " " + S(dir) + " " + N(show));
    return reinterpret_cast<HINSTANCE>(42);
}
int __cdecl ChDirRec(const char* dir) {
    L(std::string("chdir ") + S(dir));
    return 0;
}
void __fastcall ShutDownRec(const char* text) { L(std::string("shutDown ") + S(text)); }
int __stdcall WsaStartup(WORD v, void*) {
    const int r = g->Draw(8) == 0 ? 10091 : 0;
    L("WSAStartup " + N(v) + " -> " + N(r));
    return r;
}
int __stdcall SocketRec(int af, int type, int proto) {
    const int r = g->Draw(8) == 0 ? -1 : 77;
    L("socket " + N(af) + " " + N(type) + " " + N(proto) + " -> " + N(r));
    return r;
}
int __stdcall BindRec(int s, const void* a, int len) {
    const int r = g->Draw(10) == 0 ? -1 : 0;
    // sockaddr_in's family, port and address (its sin_zero is the image's uninitialized stack).
    L("bind " + N(s) + " " + Hex(a, 8) + " " + N(len) + " -> " + N(r));
    return r;
}
int __stdcall IoctlRec(int s, long cmd, unsigned long* arg) {
    const int r = g->Draw(10) == 0 ? -1 : 0;
    L("ioctlsocket " + N(s) + " " + N(uint32_t(cmd)) + " " + N(*arg) + " -> " + N(r));
    return r;
}
int __stdcall GetHostNameRec(char* name, int len) {
    const int r = g->Draw(10) == 0 ? -1 : 0;
    if (!r) std::snprintf(name, size_t(len), "host%d", g->Draw(10));
    L("gethostname " + N(len) + " -> " + N(r));
    return r;
}
// Winsock's hostent.
struct HostEnt {
    char* name;
    char** aliases;
    int16_t addrType, length;
    char** addrList;
};
uint32_t g_addr;
char* g_addrList[2] = {reinterpret_cast<char*>(&g_addr), nullptr};
HostEnt g_host;
HostEnt* __stdcall GetHostByNameRec(const char* name) {
    g_addr = uint32_t(10 | (g->Draw(3) << 8) | (g->Draw(256) << 24));
    L(std::string("gethostbyname ") + S(name));
    g_host.addrList = g_addrList;
    return &g_host;
}
char g_ntoa[32];
char* __stdcall InetNtoaRec(uint32_t a) {
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&a);
    std::snprintf(g_ntoa, sizeof g_ntoa, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]);
    L(std::string("inet_ntoa ") + g_ntoa);
    return g_ntoa;
}
int __stdcall CloseSocketRec(int s) {
    L("closesocket " + N(s));
    return 0;
}
unsigned long __stdcall HtonlRec(unsigned long v) { return _byteswap_ulong(v); }
unsigned short __stdcall HtonsRec(unsigned short v) { return _byteswap_ushort(v); }
}  // namespace rec

// Each side's remote.cpp state as the recorders keep it.
struct RemoteSide {
    int32_t remoteOn = 0;
};
RemoteSide g_imageRemote, g_myRemote;
int32_t g_videoState = 3;

// ---- the image side ----
template <class T>
T& Img(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
alignas(4) uint8_t g_imageObj[0xf4];
MpFakeDp* g_fakeDp = nullptr;
FakeLobby* g_fakeLobby = nullptr;

void ResetImagePlayerInfo() {
    std::memset(&Img<uint8_t>(kThisNetPlayer), 0, 0x20);
    Img<int32_t>(kThisNetPlayer + 0x1c) = g_videoState;
}
namespace img {
uint8_t __fastcall InitRemote(int type, const char* name) {
    L("initRemote " + N(type) + " " + S(name));
    Img<uint8_t>(kGameMode) = uint8_t(type);
    ResetImagePlayerInfo();
    std::strcpy(&Img<char>(kConfig + 0xbf), name);
    std::strcpy(&Img<char>(kThisNetPlayer + 4), &Img<char>(kConfig + 0xbf));
    g_imageRemote.remoteOn = 1;
    return 1;
}
uint8_t __fastcall InitConnection(const char* address, void* comport) {
    if (!Img<uint32_t>(kDPlay)) {
        std::memset(g_imageObj, 0, sizeof g_imageObj);
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(g_imageObj));
        const uint32_t self = uint32_t(uintptr_t(g_imageObj));
        Img<uint32_t>(self) = kHeroesVt;
        Img<uint32_t>(self + 0x2c) = uint32_t(uintptr_t(static_cast<IDirectPlay4A*>(g_fakeDp)));
        Img<uint32_t>(self + 0x58) = uint32_t(uintptr_t(static_cast<IDirectPlayLobby3A*>(g_fakeLobby)));
        Img<uint32_t>(kDPlay) = self;
        L("dplay created");
    }
    const bool ok = g->Draw(6) != 0;
    L("initConnection " + S(address) + " " + N(comport != nullptr) + " -> " + N(ok));
    return ok ? 1 : 0;
}
void __cdecl RemoteCleanup() {
    L("remoteCleanup");
    Img<uint8_t>(kGameMode) = 0;
    Img<int32_t>(kMpNetProtocol) = 0;
    if (g_imageRemote.remoteOn) {
        Img<uint32_t>(kDPlay) = 0;
        g_imageRemote.remoteOn = 0;
        ResetImagePlayerInfo();
    }
}
}  // namespace img

// ---- our side ----
class NoCom : public ComHost {
public:
    void CoInitialize() override {}
    HResult CoCreateInstance(const GUID&, const GUID&, void**) override { return -1; }
    bool GetCurrentDirectory(char*, uint32_t) override { return false; }
    void* GlobalAllocLock(uint32_t) override { return nullptr; }
};
class NoRemote : public RemoteHost {
public:
    const char* GeneralText(int) override { return ""; }
    uint32_t Time() override { return 0; }
    void ReceiveChat(const char*, int32_t) override {}
    void RemoteCleanup() override {}
    void NormalDialog(const char*) override {}
    bool NormalDialogTimeOut(const char*) override { return false; }
    void ShutDown() override {}
    void Delay(uint32_t) override {}
};

class TestMpHost : public MultiPlayerHost, public MouseThreadHost {
public:
    explicit TestMpHost(scrstand::Screens& s) : s_(s) {}
    MultiPlayerState* st = nullptr;
    std::unique_ptr<DPlayHeroes> dplay;
    NoCom com;
    NoRemote remoteHost;
    RemoteSessionGame rg;
    MouseThreadState mouse;

    // The session object dropped without its COM releases (the image's recorder does not delete its object either).
    void DropDPlay() {
        if (!dplay) return;
        dplay->dp_ = nullptr;
        dplay->lobby_ = nullptr;
        dplay.reset();
    }
    ~TestMpHost() override { DropDPlay(); }
    void ResetPlayerInfo() {
        st->thisNetPlayerInfo = NetPlayerInfo();
        st->thisNetPlayerInfo.version = st->videoGameState;
    }
    bool InitRemote(int32_t type, const char* name) override {
        L("initRemote " + N(type) + " " + S(name));
        gameMode = uint8_t(type);
        ResetPlayerInfo();
        std::strcpy(st->config->networkDefaultName, name);
        std::strcpy(st->thisNetPlayerInfo.name, st->config->networkDefaultName);
        g_myRemote.remoteOn = 1;
        return true;
    }
    bool InitConnection(const char* address, void* comport) override {
        if (!dplay) {
            dplay = std::make_unique<DPlayHeroes>(com, rg, remoteHost);
            dplay->dp_ = g_fakeDp;
            dplay->lobby_ = g_fakeLobby;
            L("dplay created");
        }
        const bool ok = g->Draw(6) != 0;
        L("initConnection " + S(address) + " " + N(comport != nullptr) + " -> " + N(ok));
        return ok;
    }
    void RemoteCleanup() override {
        L("remoteCleanup");
        gameMode = 0;
        st->mpNetProtocol = 0;
        if (g_myRemote.remoteOn) {
            DropDPlay();
            g_myRemote.remoteOn = 0;
            ResetPlayerInfo();
        }
    }
    DPlayHeroes* DPlay() override { return dplay.get(); }
    void SetCursorShown(bool show) override { rec::ShowCursorRec(show); }
    void SleepMs(uint32_t ms) override { rec::SleepRec(ms); }
    void RemoveFile(const char* path) override { rec::DeleteFileRec(path); }
    int16_t ShiftKeyState() override { return ShiftState(); }
    void PollSound() override {}
    void ChDir(const char* dir) override { rec::ChDirRec(dir); }
    void ShellOpen(const char* verb, const char* file) override {
        rec::ShellExecuteRec(nullptr, verb, file, nullptr, nullptr, SW_SHOWNORMAL);
    }
    void ShutDown() override { rec::ShutDownRec(nullptr); }
    int WsaStartup(uint16_t v) override { return rec::WsaStartup(v, nullptr); }
    int Socket(int af, int type, int proto) override { return rec::SocketRec(af, type, proto); }
    int Bind(int sock, const uint8_t* a, int size) override { return rec::BindRec(sock, a, size); }
    int IoctlSocketNonBlocking(int sock) override {
        unsigned long one = 1;
        return rec::IoctlRec(sock, long(0x8004667eu), &one);  // FIONBIO
    }
    int GetHostName(char* name, int size) override { return rec::GetHostNameRec(name, size); }
    bool HostAddress(const char* name, uint8_t a[4]) override {
        rec::HostEnt* h = rec::GetHostByNameRec(name);
        if (!h) return false;
        std::memcpy(a, h->addrList[0], 4);
        return true;
    }
    const char* InetNtoa(const uint8_t a[4]) override {
        uint32_t in;
        std::memcpy(&in, a, 4);
        return rec::InetNtoaRec(in);
    }
    int CloseSocket(int sock) override { return rec::CloseSocketRec(sock); }
    MouseThreadState& MouseThread() override { return mouse; }
    MouseThreadHost& MouseThreadPrimitives() override { return *this; }
    // The mouse thread's primitives (CreateEventA fails, as the image's hook makes it).
    void SetThreadPointer(int frame, int set) override { s_.host.SetPointer(frame, set); }
    bool CreateEndEvent() override { return rec::CreateEventRec(nullptr, TRUE, FALSE, nullptr) != nullptr; }
    void ServiceSounds() override {}
    bool BeginThread() override { return false; }
    void SignalEnd() override {}
    void WaitThread() override {}
    void CloseThread() override {}
    void CloseEndEvent() override {}
    uint8_t gameMode = 0;

private:
    scrstand::Screens& s_;
};

class NoMenuHost : public MenuHost {
public:
    uint32_t AvailableDiskSpace() override { return 0x40000000u; }
};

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
    IatSwap(const IatSwap&) = delete;
    IatSwap& operator=(const IatSwap&) = delete;

private:
    uint32_t* p_;
    uint32_t saved_;
};

struct Rect {
    int x, y, w, h;
};
Message At(const Rect& t, int px, int py, int id, int qualifier = 0) {
    Message m;
    m.codeX = m.mouseX = t.x + px;
    m.codeY = m.mouseY = t.y + py;
    m.id = id;
    m.qualifier = qualifier;
    return m;
}
void Click(scrstand::Screens& s, std::mt19937& r, const Rect& t, bool right = false) {
    const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
    s.Post(At(t, px, py, kMsgMouseMove));
    if (right) {
        s.Post(At(t, px, py, kMsgRightDown, kModRight));
        s.Post(At(t, px, py, kMsgRightUp, kModRight));
    } else {
        s.Post(At(t, px, py, kMsgLeftDown));
        s.Post(At(t, px, py, kMsgLeftUp));
    }
}
void Key(scrstand::Screens& s, int code) {
    Message m;
    m.id = kMsgKeyDown;
    m.codeX = code;
    s.Post(m);
    m.id = kMsgKeyUp;
    s.Post(m);
}
void Type(scrstand::Screens& s, std::mt19937& r, int count) {
    for (int k = 0; k < count; ++k) {
        switch (r() % 12) {
        case 0: Key(s, 0x0e); break;  // backspace
        case 1: Key(s, kKeyTab); break;
        case 2: Key(s, r() % 2 ? kKeyKp8 : kKeyKp2); break;
        case 3: Key(s, kKeyEnter); break;
        case 4: Key(s, r() % 2 ? kKeyKp1 : kKeyKp4); break;
        default: {
            static const int letters[3][2] = {{0x10, 10}, {0x1e, 9}, {0x2c, 7}};
            const int row = int(r() % 3);
            Key(s, letters[row][0] + int(r() % uint32_t(letters[row][1])));
            break;
        }
        }
    }
}

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}
template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

std::string Bytes(const void* p, size_t n) { return Hex(p, uint32_t(n)); }

}  // namespace

// One run of `count` cases (a quarter in the sample). focused (UI round 9): every case takes a connection's protocol
// and then joins, hosts or searches over it two to four times - a list of sessions left by the previous attempt is
// destroyed first (onModemJoin / onDirectJoin / onTCP's session list arms), a failed join or host is tried again.
static void MpWindowCases(uint32_t seed0, int count, bool focused) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // The globals the window and the recorders write, restored by the stand's Disarm.
    auto keep = [&](uint32_t at, size_t n) {
        s.st.Patch(at, std::vector<uint8_t>(&Img<uint8_t>(at), &Img<uint8_t>(at) + n));
    };
    keep(kConfig, sizeof(h3::game::Config) + 10);
    for (uint32_t a : {kNoCdRom, kVideoGameState, kMpNetProtocol, kMpExtendedType, kMpBaseType, kWaitForRemote, kHotSeatMan,
                       kDPlay, kMpWindow, kMouseThread})
        keep(a, 4);
    keep(kGameMode, 1);
    keep(kThisNetPlayer, 0x20);
    s.st.SetGlobal(kVideoGameState, uint32_t(uintptr_t(&g_videoState)));
    s.st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(uistand::Stand::RefGetFont("smalfont.fnt"))));  // g_smallFont
    s.st.Patch(kInitRemote, uistand::Jump(kInitRemote, reinterpret_cast<const void*>(&img::InitRemote)));
    s.st.Patch(kInitConnection, uistand::Jump(kInitConnection, reinterpret_cast<const void*>(&img::InitConnection)));
    s.st.Patch(kRemoteCleanup, uistand::Jump(kRemoteCleanup, reinterpret_cast<const void*>(&img::RemoteCleanup)));
    s.st.Patch(kChDir, uistand::Jump(kChDir, reinterpret_cast<const void*>(&rec::ChDirRec)));
    s.st.Patch(kShutDown, uistand::Jump(kShutDown, reinterpret_cast<const void*>(&rec::ShutDownRec)));
    IatSwap iat[] = {{kIatSleep, reinterpret_cast<const void*>(&rec::SleepRec)},
                     {kIatCreateEvent, reinterpret_cast<const void*>(&rec::CreateEventRec)},
                     {kIatDeleteFile, reinterpret_cast<const void*>(&rec::DeleteFileRec)},
                     {kIatGetKeyState, reinterpret_cast<const void*>(&rec::GetKeyStateRec)},
                     {kIatShowCursor, reinterpret_cast<const void*>(&rec::ShowCursorRec)},
                     {kIatShellExecute, reinterpret_cast<const void*>(&rec::ShellExecuteRec)},
                     {kIatCloseSocket, reinterpret_cast<const void*>(&rec::CloseSocketRec)},
                     {kIatInetNtoa, reinterpret_cast<const void*>(&rec::InetNtoaRec)},
                     {kIatGetHostName, reinterpret_cast<const void*>(&rec::GetHostNameRec)},
                     {kIatIoctl, reinterpret_cast<const void*>(&rec::IoctlRec)},
                     {kIatBind, reinterpret_cast<const void*>(&rec::BindRec)},
                     {kIatHtonl, reinterpret_cast<const void*>(&rec::HtonlRec)},
                     {kIatWsaStartup, reinterpret_cast<const void*>(&rec::WsaStartup)},
                     {kIatGetHostByName, reinterpret_cast<const void*>(&rec::GetHostByNameRec)},
                     {kIatHtons, reinterpret_cast<const void*>(&rec::HtonsRec)},
                     {kIatSocket, reinterpret_cast<const void*>(&rec::SocketRec)}};
    (void)iat;
    MpFakeDp fakeDp;
    FakeLobby fakeLobby;
    g_fakeDp = &fakeDp;
    g_fakeLobby = &fakeLobby;
    g_dp = &fakeDp;
    g_lobby = &fakeLobby;
    NoMenuHost menuHost;
    g_echo = std::getenv("H3_MPTRACE") != nullptr;

    // The window's controls on the screen (the window at 173, 55).
    const Rect protocols[] = {{546, 133, 64, 48}, {546, 190, 64, 48}, {546, 247, 64, 48}, {546, 304, 64, 48},
                              {546, 361, 64, 48}};  // hot seat / host, IPX / join, TCP / search, modem, direct
    const Rect cancel{546, 479, 64, 48}, online{546, 418, 64, 48}, name{192, 491, 334, 18}, slider{510, 136, 16, 330};
    const Rect inputOk{310, 337, 64, 32}, inputBack{426, 337, 64, 32}, field1{301, 260, 198, 23}, field2{301, 309, 198, 23};
    const Rect hotOk{313, 434, 64, 32}, hotBack{423, 434, 64, 32};

    std::mt19937 r(seed0);
    int bad = 0, cases = 0, refused = 0, hotSeats = 0, joined = 0, hosted = 0, cancelled = 0, dialogs = 0;
    const int n = test::Cases(count);
    for (int c = 0; c < n && bad < 6; ++c) {
        s.Reset(uint32_t(r()));
        const uint32_t seed = uint32_t(r());
        Side imageSide, mySide;
        imageSide.rng.seed(seed), mySide.rng.seed(seed);

        // The state.
        MenuState menu;
        menu.noCdRom = r() % 5 == 0;
        g_videoState = int(r() % 4);
        h3::game::Config config{};
        const int nameLen = r() % 5 == 0 ? 0 : Between(r, 1, 20);
        for (int k = 0; k < nameLen; ++k) config.networkDefaultName[k] = char('A' + r() % 26);
        static const char* const scFiles[] = {"RMTPSC.BIN", "rmtxSC.BIN", "Rmt", "RM", "SAVE.BIN", ""};
        std::strcpy(config.scFile, scFiles[r() % 6]);
        MultiPlayerState st;
        st.config = &config;
        st.videoGameState = g_videoState;
        st.mpNetProtocol = 0;
        Img<uint32_t>(kNoCdRom) = menu.noCdRom ? 1u : 0u;
        std::memcpy(&Img<char>(kConfig + 0xb2), config.scFile, 13);
        std::memcpy(&Img<char>(kConfig + 0xbf), config.networkDefaultName, 21);
        for (uint32_t a : {kMpNetProtocol, kMpExtendedType, kMpBaseType, kWaitForRemote, kHotSeatMan, kDPlay, kMpWindow,
                           kMouseThread})
            Img<uint32_t>(a) = 0;
        Img<uint8_t>(kGameMode) = 0;
        std::memset(&Img<uint8_t>(kThisNetPlayer), 0, 0x20);
        g_imageRemote = {};
        g_myRemote = {};

        // The input: a plan (the hot seat, IPX, TCP/IP, modem, direct or random clicks), its follow-ups (the rows,
        // the slider, host / join / search with their dialogs), then Escape until the window ends.
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (r() % 4 == 0) {  // the player's name edited first (an empty name disables the buttons)
            Click(s, r, name);
            for (int k = Between(r, 0, 22); k > 0; --k) Key(s, 0x0e);
            Type(s, r, Between(r, 0, 4));
        }
        const int plan = focused ? 7 : int(r() % 7);
        auto inputDialog = [&] {
            for (int k = Between(r, 0, 3); k > 0; --k) {
                Click(s, r, r() % 2 ? field1 : field2);
                for (int b = Between(r, 0, 3); b > 0; --b) Key(s, 0x0e);
                Type(s, r, Between(r, 0, 7));
            }
            if (r() % 5) Click(s, r, r() % 5 ? inputOk : inputBack);
        };
        if (plan == 0) {
            Click(s, r, protocols[0]);
            for (int k = Between(r, 0, 9); k > 0; --k) {
                if (r() % 3) Click(s, r, Rect{277, 178 + 30 * int(r() % 8), 281, 18});
                for (int b = r() % 4 ? 0 : Between(r, 1, 21); b > 0; --b) Key(s, 0x0e);
                Type(s, r, Between(r, 0, 6));
            }
            Click(s, r, r() % 5 ? hotOk : hotBack);
            if (r() % 3 == 0) Click(s, r, hotOk);
        } else if (plan <= 4) {
            Click(s, r, protocols[plan]);  // IPX, TCP/IP, modem, direct
            for (int k = Between(r, 0, 5); k > 0; --k) {
                switch (r() % 8) {
                case 0:
                case 1: Click(s, r, Rect{191, 167 + 25 * int(r() % 12), 317, 22}); break;
                case 2: Click(s, r, slider); break;
                case 3:
                    Click(s, r, protocols[0]);  // host
                    inputDialog();
                    break;
                case 4:
                    Click(s, r, protocols[1]);  // join
                    inputDialog();
                    break;
                case 5:
                    Click(s, r, protocols[2]);  // search
                    inputDialog();
                    break;
                case 6: Click(s, r, cancel); break;
                default: Click(s, r, Rect{0, 0, 800, 600}); break;
                }
            }
        } else if (plan == 5) {
            for (int step = Between(r, 1, 10); step > 0; --step) {
                switch (r() % 8) {
                case 0:
                case 1: Click(s, r, protocols[r() % 5], r() % 8 == 0); break;
                case 2: Click(s, r, Rect{191, 167 + 25 * int(r() % 12), 317, 22}); break;
                case 3: inputDialog(); break;
                case 4: Click(s, r, cancel); break;
                case 5:
                    if (r() % 3 == 0) Click(s, r, online);
                    break;
                case 6: Type(s, r, Between(r, 1, 5)); break;
                default: Click(s, r, Rect{0, 0, 800, 600}, r() % 2 == 0); break;
                }
            }
        } else if (plan == 7) {
            Click(s, r, protocols[1 + r() % 4]);  // IPX, TCP/IP, modem, direct
            for (int k = Between(r, 2, 4); k > 0; --k) {
                switch (r() % 6) {
                case 0:
                case 1:
                case 2: Click(s, r, protocols[1]); break;  // join
                case 3: Click(s, r, protocols[0]); break;  // host
                case 4: Click(s, r, protocols[2]); break;  // search
                default: Click(s, r, protocols[1 + r() % 4]); break;  // a protocol again
                }
                if (r() % 2) inputDialog();
                if (r() % 4 == 0) Click(s, r, Rect{191, 167 + 25 * int(r() % 12), 317, 22});
            }
        } else {
            Click(s, r, cancel);
        }
        s.escapeWhenDone = true;
        for (int i = 0; i < 16; ++i) s.Answer(0x7805);

        // The image.
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        int refResult = 0;
        g = &imageSide;
        if (std::getenv("H3_MPTRACE")) std::printf("case %d image\n", c), std::fflush(stdout);
        const bool ok = Guarded([&] { refResult = ref::CallCdecl<int>(kDoMultiPlayerWindow); });
        if (std::getenv("H3_MPTRACE")) std::printf("case %d ours\n", c), std::fflush(stdout);
        g = nullptr;
        if (!ok) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        const int refReturn = Img<int>(uint32_t(uintptr_t(s.st.refWm)) + 0x38);
        HotSeatMan refHotSeat;
        bool refHasHotSeat = false;
        if (const uint32_t p = Img<uint32_t>(kHotSeatMan)) {
            std::memcpy(&refHotSeat, reinterpret_cast<void*>(uintptr_t(p)), sizeof refHotSeat);
            refHasHotSeat = true;
            ref::CallCdecl<void>(kDelete, p);
            Img<uint32_t>(kHotSeatMan) = 0;
        }

        // Ours.
        uistand::g_clock = clock0;
        TestMpHost host(s);
        host.st = &st;
        MenuWorld mw{&s.world, &menuHost, &menu};
        MultiPlayerWorld world{&mw, &host, &st};
        bool myResult = false;
        g = &mySide;
        myResult = DoMultiPlayerWindow(world);
        g = nullptr;
        const int myReturn = s.st.wm->dialogReturn;

        std::string d = s.Compare();
        // Debugging (H3_BLIT_SHOTS + H3_MP_DUMP=dir): both screens at the first blit that differs.
        if (const char* dir = std::getenv("H3_MP_DUMP"); dir && !d.empty()) {
            for (size_t i = 0; i < s.st.refShots.size() && i < s.st.myShots.size(); ++i)
                if (s.st.refShots[i] != s.st.myShots[i]) {
                    for (int side = 0; side < 2; ++side) {
                        const std::string path = std::string(dir) + "/mp" + std::to_string(c) + (side ? "_mine" : "_image") + ".ppm";
                        if (FILE* f = std::fopen(path.c_str(), "wb")) {
                            std::fprintf(f, "P6 800 600 255\n");
                            for (uint16_t px : side ? s.st.myShots[i] : s.st.refShots[i]) {
                                const uint8_t rgb[3] = {uint8_t((px >> 11) << 3), uint8_t(((px >> 5) & 63) << 2), uint8_t((px & 31) << 3)};
                                std::fwrite(rgb, 1, 3, f);
                            }
                            std::fclose(f);
                        }
                    }
                    break;
                }
        }
        if (d.empty() && imageSide.log != mySide.log) {
            size_t i = 0;
            while (i < imageSide.log.size() && i < mySide.log.size() && imageSide.log[i] == mySide.log[i]) ++i;
            d = "log line " + std::to_string(i) + ": " + (i < imageSide.log.size() ? imageSide.log[i] : "(end)") + " | " +
                (i < mySide.log.size() ? mySide.log[i] : "(end)");
        }
        if (d.empty() && (refResult != 0) != myResult) d = "result " + std::to_string(refResult) + " vs " + std::to_string(myResult);
        if (d.empty() && refReturn != myReturn) d = "dialogReturn " + std::to_string(refReturn) + " vs " + std::to_string(myReturn);
        auto glob = [&](const char* what, int32_t a, int32_t b) {
            if (d.empty() && a != b) d = std::string(what) + " " + std::to_string(a) + " vs " + std::to_string(b);
        };
        glob("protocol", Img<int32_t>(kMpNetProtocol), st.mpNetProtocol);
        glob("extendedType", Img<int32_t>(kMpExtendedType), st.mpExtendedType);
        glob("baseType", Img<int32_t>(kMpBaseType), st.mpBaseType);
        glob("waitForRemoteReceive", Img<int32_t>(kWaitForRemote), st.waitForRemoteReceive);
        glob("gameMode", Img<uint8_t>(kGameMode), host.gameMode);
        if (d.empty() && std::memcmp(&Img<uint8_t>(kThisNetPlayer), &st.thisNetPlayerInfo, 0x20) != 0)
            d = "thisNetPlayerInfo " + Bytes(&Img<uint8_t>(kThisNetPlayer), 0x20) + " vs " + Bytes(&st.thisNetPlayerInfo, 0x20);
        if (d.empty() && std::memcmp(&Img<char>(kConfig + 0xbf), config.networkDefaultName, 21) != 0)
            d = std::string("config name '") + &Img<char>(kConfig + 0xbf) + "' vs '" + config.networkDefaultName + "'";
        if (d.empty() && refHasHotSeat != (st.hotSeatMan != nullptr)) d = "hot seat roster made " + std::to_string(refHasHotSeat);
        // The roster's names (the image's new CHotSeatMan leaves the bytes after each name as the heap had them).
        if (d.empty() && refHasHotSeat) {
            bool same = refHotSeat.playerCount == st.hotSeatMan->playerCount;
            for (int i = 0; same && i < refHotSeat.playerCount && i < 8; ++i)
                same = std::strcmp(refHotSeat.names[i], st.hotSeatMan->names[i]) == 0;
            if (!same) d = "hot seat roster " + Bytes(&refHotSeat, sizeof refHotSeat) + " vs " + Bytes(st.hotSeatMan.get(), sizeof refHotSeat);
        }
        ++cases;
        dialogs += int(s.host.dialogs.size());
        hotSeats += refHasHotSeat;
        if (refReturn == kReturnCancel) ++cancelled;
        if (Img<int32_t>(kMpExtendedType) == 2 && refResult) ++joined;
        if (Img<int32_t>(kMpExtendedType) == 1 && refResult) ++hosted;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    g_dp = nullptr;
    g_lobby = nullptr;
    std::printf("  %d windows (%d not reproduced), %d message boxes, hot seat %d, hosted %d, joined %d, cancelled %d\n",
                cases, refused, dialogs, hotSeats, hosted, joined, cancelled);
    CHECK_EQ(bad, 0);
}

TEST(Diff_MultiPlayerWindow) {
    MpWindowCases(5013, 1920, false);  // (the sample: 480 - the protocols' rarer arms need them)
}

// UI round 9: the connections' attempts repeated (see MpWindowCases).
TEST(Diff_Uitest9_MultiPlayerWindow) {
    MpWindowCases(9301, 1600, true);
}
