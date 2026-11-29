// Our DirectPlay transport (h3/net/transport): the COM objects over the in-process fabric, host migration, and the
// ported wrapper (h3/net/dplay) over TCP on the loopback address.
#include <windows.h>

#include <chrono>
#include <cstddef>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "h3/net/dplay.h"
#include "h3/net/transport.h"
#include "test.h"

using namespace h3::net;
using namespace h3::net::transport;

namespace {

const GUID kApp = {0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};

std::vector<uint8_t> Address(IDirectPlayLobby3A* lobby, const char* ip) {
    DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip},
                                     {kDpaidINet, uint32_t(std::strlen(ip) + 1), ip}};
    uint32_t size = 0;
    CHECK(lobby->CreateCompoundAddress(e, 2, nullptr, &size) == kDpErrBufferTooSmall);
    std::vector<uint8_t> blob(size);
    CHECK(lobby->CreateCompoundAddress(e, 2, blob.data(), &size) == kDpOk);
    return blob;
}

struct Found {
    std::vector<DpSessionDesc2> sessions;
    std::vector<std::string> names;
    int timeouts = 0;
};
int __stdcall OnSession(const DpSessionDesc2* d, uint32_t*, uint32_t flags, void* ctx) {
    auto* f = static_cast<Found*>(ctx);
    if (flags & 1) return ++f->timeouts, 0;
    f->sessions.push_back(*d);
    f->names.push_back(d->sessionName ? d->sessionName : "");
    return 1;
}

struct Got {
    uint32_t from = 0, to = 0;
    std::vector<uint8_t> data;
};
bool Take(IDirectPlay4A* dp, Got& g, int waitMs = 2000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    for (;;) {
        uint32_t size = 0;
        HResult hr = dp->Receive(&g.from, &g.to, 1, nullptr, &size);
        if (hr == kDpErrBufferTooSmall) {
            g.data.assign(size, 0);
            hr = dp->Receive(&g.from, &g.to, 1, g.data.data(), &size);
            return hr == kDpOk;
        }
        if (std::chrono::steady_clock::now() > end) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
uint32_t U32(const std::vector<uint8_t>& v, size_t at) {
    uint32_t x = 0;
    if (v.size() >= at + 4) std::memcpy(&x, v.data() + at, 4);
    return x;
}

// A pointer field (pointer-sized: 4 bytes on x86, 8 on x64).
const char* Ptr(const std::vector<uint8_t>& v, size_t at) {
    const char* x = nullptr;
    if (v.size() >= at + sizeof x) std::memcpy(&x, v.data() + at, sizeof x);
    return x;
}

uint32_t NewPlayer(IDirectPlay4A* dp, const char* name) {
    char buf[32];
    std::strcpy(buf, name);
    DpName n;
    n.size = sizeof n;
    n.shortName = buf;
    n.longName = buf;
    uint32_t id = 0;
    CHECK(dp->CreatePlayer(&id, &n, nullptr, nullptr, 0, 0) == kDpOk);
    return id;
}

}  // namespace

TEST(Transport_LocalSession) {
    Service svc(std::make_shared<LocalNetwork>());
    IDirectPlayLobby3A* lobby = svc.NewLobby();
    IDirectPlay4A* host = svc.NewDirectPlay();
    IDirectPlay4A* guest = svc.NewDirectPlay();
    std::vector<uint8_t> address = Address(lobby, "");
    CHECK(host->InitializeConnection(address.data(), 0) == kDpOk);
    CHECK(guest->InitializeConnection(address.data(), 0) == kDpOk);
    CHECK(guest->InitializeConnection(address.data(), 0) == kErrAlreadyInitialized);

    char name[] = "Session";
    DpSessionDesc2 d{};
    d.size = sizeof d;
    d.flags = 4;
    d.maxPlayers = 8;
    d.sessionName = name;
    d.guidApplication = kApp;
    CHECK(host->Open(&d, 2) == kDpOk);
    const uint32_t hp = NewPlayer(host, "Host");
    CHECK(hp != 0);

    Found f;
    DpSessionDesc2 q{};
    q.size = sizeof q;
    q.guidApplication = kApp;
    CHECK(guest->EnumSessions(&q, 500, OnSession, &f, 0x42) == kDpOk);
    CHECK_EQ(f.sessions.size(), size_t(1));
    CHECK_EQ(f.timeouts, 1);
    if (f.sessions.size() != 1) return;
    CHECK(f.names[0] == "Session");
    CHECK_EQ(f.sessions[0].currentPlayers, 1u);

    DpSessionDesc2 j{};
    j.size = sizeof j;
    j.guidInstance = f.sessions[0].guidInstance;
    CHECK(guest->Open(&j, 1) == kDpOk);
    const uint32_t gp = NewPlayer(guest, "Guest");
    CHECK(gp != 0 && gp != hp);

    Got g;
    CHECK(Take(host, g));  // DPSYS_CREATEPLAYERORGROUP from 0
    CHECK_EQ(g.from, 0u);
    CHECK_EQ(g.to, hp);
    CHECK_EQ(U32(g.data, 0), uint32_t(kDpSysCreatePlayerOrGroup));
    CHECK_EQ(U32(g.data, 8), gp);
    const char* guestName =
        Ptr(g.data, offsetof(DpMsgCreatePlayerOrGroup, name) + offsetof(DpName, shortName));  // DPNAME's lpszShortNameA
    CHECK(guestName && std::string(guestName) == "Guest");

    char hello[] = "hello";
    CHECK(guest->Send(gp, hp, 1, hello, 5) == kDpOk);
    CHECK(Take(host, g));
    CHECK_EQ(g.from, gp);
    CHECK(std::string(g.data.begin(), g.data.end()) == "hello");
    CHECK(host->Send(hp, 0, 1, hello, 3) == kDpOk);  // to every other player
    CHECK(Take(guest, g));
    CHECK_EQ(g.to, gp);
    CHECK(std::string(g.data.begin(), g.data.end()) == "hel");
    CHECK(host->Send(hp, 0x7777, 1, hello, 3) == kErrInvalidPlayer);

    uint32_t size = 0;
    CHECK(guest->GetSessionDesc(nullptr, &size) == kDpErrBufferTooSmall);
    std::vector<uint8_t> desc(size);
    CHECK(guest->GetSessionDesc(desc.data(), &size) == kDpOk);
    const auto* sd = reinterpret_cast<const DpSessionDesc2*>(desc.data());
    CHECK_EQ(sd->currentPlayers, 2u);
    CHECK(std::string(sd->sessionName) == "Session");

    DpCaps caps;
    CHECK(host->GetCaps(&caps, 1) == kDpOk);
    CHECK((caps.flags & 2) != 0);
    CHECK(guest->GetCaps(&caps, 1) == kDpOk);
    CHECK((caps.flags & 2) == 0);

    CHECK(guest->Close() == kDpOk);
    CHECK(Take(host, g));  // DPSYS_DESTROYPLAYERORGROUP
    CHECK_EQ(U32(g.data, 0), uint32_t(kDpSysDestroyPlayerOrGroup));
    CHECK_EQ(U32(g.data, 8), gp);
    guest->Release();
    host->Release();
    lobby->Release();
}

TEST(Transport_HostMigration) {
    auto net = std::make_shared<LocalNetwork>();
    Service svc(net);
    IDirectPlayLobby3A* lobby = svc.NewLobby();
    std::vector<uint8_t> address = Address(lobby, "");
    IDirectPlay4A* dp[3];
    for (auto*& p : dp) {
        p = svc.NewDirectPlay();
        CHECK(p->InitializeConnection(address.data(), 0) == kDpOk);
    }
    char name[] = "M";
    DpSessionDesc2 d{};
    d.size = sizeof d;
    d.flags = 4;  // DPSESSION_MIGRATEHOST
    d.maxPlayers = 8;
    d.sessionName = name;
    CHECK(dp[0]->Open(&d, 2) == kDpOk);
    NewPlayer(dp[0], "A");
    uint32_t ids[3] = {};
    for (int i = 1; i < 3; ++i) {
        Found f;
        CHECK(dp[i]->EnumSessions(nullptr, 100, OnSession, &f, 0x42) == kDpOk);
        CHECK_EQ(f.sessions.size(), size_t(1));
        if (f.sessions.empty()) return;
        DpSessionDesc2 j{};
        j.size = sizeof j;
        j.guidInstance = f.sessions[0].guidInstance;
        CHECK(dp[i]->Open(&j, 1) == kDpOk);
        ids[i] = NewPlayer(dp[i], i == 1 ? "B" : "C");
    }
    dp[0]->Release();  // the host leaves
    Got g;
    bool host = false;
    while (Take(dp[1], g, 200))
        if (U32(g.data, 0) == uint32_t(kDpSysHost) && g.data.size() == 4) host = true;
    CHECK(host);
    DpCaps caps;
    CHECK(dp[1]->GetCaps(&caps, 1) == kDpOk);
    CHECK((caps.flags & 2) != 0);
    CHECK_EQ(net->SessionCount(), size_t(1));
    dp[1]->Release();
    dp[2]->Release();
    CHECK_EQ(net->SessionCount(), size_t(0));
    lobby->Release();
}

namespace {
class TestCom : public ComHost {
public:
    explicit TestCom(Service& s) : svc(s) {}
    void CoInitialize() override {}
    HResult CoCreateInstance(const GUID& clsid, const GUID& iid, void** out) override { return svc.Create(clsid, iid, out); }
    bool GetCurrentDirectory(char* buffer, uint32_t size) override { return ::GetCurrentDirectoryA(size, buffer) != 0; }
    void* GlobalAllocLock(uint32_t size) override { return ::GlobalLock(::GlobalAlloc(GHND, size)); }
    Service& svc;
};

class Peer : public DPlayLobby {
public:
    using DPlayLobby::DPlayLobby;
    std::vector<std::string> got;
    uint8_t ReceiveMsg(uint32_t, uint32_t, DPlayMsg* msg) override {
        got.emplace_back(reinterpret_cast<char*>(msg->data));
        return 1;
    }
    int sysCreates = 0, sysLost = 0;
    uint8_t SysMsgCreatePlayerOrGroup(const uint8_t*, uint32_t) override { return ++sysCreates, 1; }
    uint8_t SysMsgSessionLost(const uint8_t*, uint32_t) override { return ++sysLost, 1; }
};

void Pump(Peer& p, int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        uint32_t from = 0, to = 0;
        DPlayMsg msg;
        while (p.Receive(&from, &to, &msg, 1)) {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
}  // namespace

// The ported wrapper (CDPlayLobby's calls 1:1) over TCP on 127.0.0.1: host, enumerate, join, send both ways.
TEST(Transport_TcpWrapper) {
    const uint16_t port = uint16_t(47700 + GetCurrentProcessId() % 200);
    Service hostSvc(std::make_shared<TcpNetwork>("127.0.0.1", port));
    Service guestSvc(std::make_shared<TcpNetwork>("127.0.0.1", port));
    TestCom hostCom(hostSvc), guestCom(guestSvc);
    {
        Peer host(hostCom), guest(guestCom);
        CHECK(host.Init());
        CHECK(guest.Init());
        char hostName[] = "TCP/IP", empty[] = "", ip[] = "127.0.0.1";
        DPlayConnection* hc = host.CreateTcpipConnection(empty, hostName, nullptr);
        DPlayConnection* gc = guest.CreateTcpipConnection(ip, hostName, nullptr);
        CHECK(hc && gc);
        if (!hc || !gc) return;
        CHECK(host.InitConnection(hc));
        CHECK(guest.InitConnection(gc));
        delete hc;
        delete gc;
        char sessionName[] = "Duel";
        CHECK(host.HostSession(sessionName, 4, 8, nullptr));
        char a[] = "A", b[] = "B";
        const uint32_t ha = host.CreatePlayer(a, nullptr, 0, nullptr);
        CHECK(ha != 0);
        AutoArray<DPlaySession> sessions;
        CHECK(guest.EnumSessions(&sessions, 1000, 0x42));
        CHECK_EQ(sessions.GetCount(), 1u);
        if (sessions.GetCount() != 1) return;
        CHECK(std::string(sessions.Get(0)->sessionName) == "Duel");
        CHECK(guest.JoinSession(&sessions.Get(0)->guidInstance, nullptr));
        const uint32_t gb = guest.CreatePlayer(b, nullptr, 0, nullptr);
        CHECK(gb != 0);
        char ping[] = "ping", pong[] = "pong";
        CHECK(guest.Send(ping, 5, gb, ha, 1));
        CHECK(host.Send(pong, 5, ha, gb, 1));
        Pump(host, 300);
        Pump(guest, 300);
        CHECK_EQ(host.sysCreates, 1);
        CHECK(host.got.size() == 1 && host.got[0] == "ping");
        CHECK(guest.got.size() == 1 && guest.got[0] == "pong");
        CHECK(host.CloseSession());  // the TCP host's server goes: the guest's session is lost
        Pump(guest, 500);
        CHECK_EQ(guest.sysLost, 1);
    }
}
