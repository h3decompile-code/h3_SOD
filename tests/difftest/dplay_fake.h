#pragma once
// Fake DirectPlay objects for the network diff tests (Diff_DPlay, Diff_RemoteSession): one IDirectPlay4A and one
// IDirectPlayLobby3A shared by the image and the port; each side (Side) has its own seeded script and call log.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "h3/net/dplay_com.h"

namespace dpfake {
using namespace h3::net;

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
inline std::string N(int64_t v) { return std::to_string(v); }

const GUID* const kGuids[] = {&kGuidNull, &kDpaidComPort, &kDpaidINet, &kDpaidModem, &kDpaidPhone,
                              &kDpaidServiceProvider, &kClsidDirectPlayLobby, &kIidIDirectPlayLobby3A,
                              &kDpspGuidModem, &kDpspGuidSerial, &kDpspGuidTcpip, &kDpspGuidIpx, &kClsidDirectPlay,
                              &kIidIDirectPlay4A};
inline std::string G(const GUID* g) {
    if (!g) return "null";
    for (size_t i = 0; i < sizeof kGuids / sizeof kGuids[0]; ++i)
        if (std::memcmp(g, kGuids[i], sizeof(GUID)) == 0) return "g" + N(int64_t(i));
    char b[40];
    std::snprintf(b, sizeof b, "{%08lx-%04x}", static_cast<unsigned long>(g->Data1), unsigned(g->Data2));
    return b;
}
inline std::string S(const char* s) { return s ? std::string("'") + s + "'" : "null"; }
inline std::string Hex(const void* p, uint32_t n) {
    std::string out;
    char b[4];
    for (uint32_t i = 0; i < n && i < 64; ++i) std::snprintf(b, sizeof b, "%02x", static_cast<const uint8_t*>(p)[i]), out += b;
    return out;
}

// One side's script and log.
struct Side {
    std::mt19937 rng;
    std::vector<std::string> log;
    std::vector<uint8_t> pending;  // the next received message (empty: none drawn yet)
    uint32_t pendingFrom = 0, pendingTo = 0;
    bool pendingDrawn = false;
    uint32_t clock = 5000;  // GameTime::get on this side
    // Optional: builds the next received message (from, to and bytes); else a random system or game message.
    std::function<bool(Side&, uint32_t& from, uint32_t& to, std::vector<uint8_t>& bytes)> makeMessage;
    int32_t Draw(int n) { return int32_t(rng() % uint32_t(n)); }
    int failStreak = 0;  // the next this many calls fail (E_FAIL) without a draw: sendIt's sixth failure
    HResult Hr() {
        if (failStreak > 0) {
            --failStreak;
            return HResult(0x80004005u);
        }
        const int k = Draw(10);
        return k < 7 ? 0 : k < 8 ? HResult(0x80004005u) : k < 9 ? DpErr(150) : DpErr(30);
    }
};
inline Side* g = nullptr;
inline bool g_echo = false;  // debugging: each log line printed as it is made
inline void L(const std::string& s) {
    if (g_echo) std::printf("    %s\n", s.c_str()), std::fflush(stdout);
    g->log.push_back(s);
}
inline std::string H(HResult r) { return N(r); }

class FakeDp;
class FakeLobby;
inline FakeDp* g_dp = nullptr;
inline bool g_forceSettings = false;  // connect reads the settings through null when there are none: always give them
inline FakeLobby* g_lobby = nullptr;

class FakeDp : public IDirectPlay4A {
public:
    HResult __stdcall QueryInterface(const GUID&, void**) override { return L("dp.QueryInterface"), E_NOINTERFACE; }
    uint32_t __stdcall AddRef() override { return L("dp.AddRef"), 1; }
    uint32_t __stdcall Release() override { return L("dp.Release"), 0; }
    HResult R(const std::string& what) {
        const HResult r = g->Hr();
        L("dp." + what + " -> " + H(r));
        return r;
    }
    HResult __stdcall AddPlayerToGroup(uint32_t a, uint32_t b) override { return R("AddPlayerToGroup " + N(a) + " " + N(b)); }
    HResult __stdcall Close() override { return R("Close"); }
    HResult __stdcall CreateGroup(uint32_t* id, DpName* n, void* d, uint32_t s, uint32_t f) override {
        *id = 2000 + uint32_t(g->Draw(100));
        return R("CreateGroup " + Name(n) + " " + Hex(d, s) + " " + N(s) + " " + N(f));
    }
    HResult __stdcall CreatePlayer(uint32_t* id, DpName* n, void* e, void* d, uint32_t s, uint32_t f) override {
        *id = 1000 + uint32_t(g->Draw(100));
        return R("CreatePlayer " + Name(n) + " " + N(uintptr_t(e)) + " " + Hex(d, s) + " " + N(f));
    }
    HResult __stdcall DeletePlayerFromGroup(uint32_t a, uint32_t b) override { return R("DeletePlayerFromGroup " + N(a) + " " + N(b)); }
    HResult __stdcall DestroyGroup(uint32_t a) override { return R("DestroyGroup " + N(a)); }
    HResult __stdcall DestroyPlayer(uint32_t a) override { return R("DestroyPlayer " + N(a)); }
    HResult __stdcall EnumGroupPlayers(uint32_t grp, GUID* inst, DpEnumPlayersCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumGroupPlayers " + N(grp) + " " + G(inst) + " " + N(f));
        return EnumNames(cb, ctx, 1);
    }
    HResult __stdcall EnumGroups(GUID* inst, DpEnumPlayersCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumGroups " + G(inst) + " " + N(f));
        return EnumNames(cb, ctx, 0);
    }
    HResult __stdcall EnumPlayers(GUID* inst, DpEnumPlayersCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumPlayers " + G(inst) + " " + N(f));
        return EnumNames(cb, ctx, 1);
    }
    HResult __stdcall EnumSessions(DpSessionDesc2* d, uint32_t timeout, DpEnumSessionsCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumSessions " + Hex(d, sizeof *d) + " " + N(timeout) + " " + N(f));
        const int n = g->Draw(5);
        for (int i = 0; i < n; ++i) {
            DpSessionDesc2 s;
            std::memset(&s, 0, sizeof s);
            s.size = sizeof s;
            s.flags = uint32_t(g->Draw(0x800));
            s.guidInstance.Data1 = uint32_t(g->Draw(1000));
            s.maxPlayers = uint32_t(g->Draw(9));
            s.currentPlayers = uint32_t(g->Draw(9));
            s.user1 = uint32_t(g->Draw(100));
            char name[32], pwd[16];
            std::snprintf(name, sizeof name, "Session %d", g->Draw(100));
            std::snprintf(pwd, sizeof pwd, "pw%d", g->Draw(10));
            s.sessionName = name;
            s.password = g->Draw(2) ? pwd : nullptr;
            const uint32_t flags = g->Draw(6) == 0 ? 1 : 0;
            uint32_t t = 0;
            L("dp.cb session -> " + N(cb(&s, &t, flags, ctx)));
        }
        uint32_t t = 0;
        L("dp.cb timeout -> " + N(cb(nullptr, &t, 1, ctx)));
        return R("EnumSessions end");
    }
    HResult __stdcall GetCaps(DpCaps* c, uint32_t f) override {
        const std::string in = Hex(c, sizeof *c);
        c->maxBufferSize = uint32_t(g->Draw(100000));
        c->maxPlayers = uint32_t(g->Draw(65));
        c->latency = uint32_t(g->Draw(500));
        return R("GetCaps " + in + " " + N(f));
    }
    template <class Fill>
    HResult SizeThenFill(const std::string& what, void* data, uint32_t* size, uint32_t need, Fill fill) {
        if (!data) {
            const int k = g->Draw(8);
            const HResult r = k < 6 ? kDpErrBufferTooSmall : k == 6 ? 0 : HResult(0x80004005u);
            *size = k == 7 ? 0 : need;
            L("dp." + what + " size -> " + H(r) + " " + N(*size));
            return r;
        }
        const HResult r = g->Hr() == 0 ? 0 : HResult(0x80004005u);
        if (r == 0) fill(data);
        L("dp." + what + " " + N(*size) + " -> " + H(r));
        return r;
    }
    HResult __stdcall GetGroupData(uint32_t id, void* d, uint32_t* s, uint32_t f) override {
        L("dp.GetGroupData in " + N(id) + " " + N(*s) + " " + N(f));
        return SizeThenFill("GetGroupData", d, s, 12, [](void* p) { std::memset(p, 0x5a, 12); });
    }
    HResult __stdcall GetGroupName(uint32_t id, void* d, uint32_t* s) override {
        L("dp.GetGroupName in " + N(id));
        return SizeThenFill("GetGroupName", d, s, 0x10 + 24, [&](void* p) { FillName(p); });
    }
    HResult __stdcall GetMessageCount(uint32_t, uint32_t*) override { return R("GetMessageCount"); }
    HResult __stdcall GetPlayerAddress(uint32_t id, void* d, uint32_t* s) override {
        L("dp.GetPlayerAddress in " + N(id) + " " + N(*s));
        return SizeThenFill("GetPlayerAddress", d, s, 20, [](void* p) { std::memset(p, 0x33, 20); });
    }
    HResult __stdcall GetPlayerCaps(uint32_t, DpCaps*, uint32_t) override { return R("GetPlayerCaps"); }
    HResult __stdcall GetPlayerData(uint32_t id, void* d, uint32_t* s, uint32_t f) override {
        L("dp.GetPlayerData in " + N(id) + " " + N(*s) + " " + N(f));
        return SizeThenFill("GetPlayerData", d, s, 9, [](void* p) { std::memset(p, 0x77, 9); });
    }
    HResult __stdcall GetPlayerName(uint32_t id, void* d, uint32_t* s) override {
        L("dp.GetPlayerName in " + N(id));
        return SizeThenFill("GetPlayerName", d, s, 0x10 + 24, [&](void* p) { FillName(p); });
    }
    HResult __stdcall GetSessionDesc(void* d, uint32_t* s) override {
        return SizeThenFill("GetSessionDesc", d, s, sizeof(DpSessionDesc2), [](void* p) {
            std::memset(p, 0, sizeof(DpSessionDesc2));
            static_cast<DpSessionDesc2*>(p)->maxPlayers = 8;
            static_cast<DpSessionDesc2*>(p)->flags = 0x44;
        });
    }
    HResult __stdcall Initialize(GUID*) override { return R("Initialize"); }
    HResult __stdcall Open(DpSessionDesc2* d, uint32_t f) override {
        return R("Open " + N(d->size) + " " + N(d->flags) + " " + G(&d->guidInstance) + " " + G(&d->guidApplication) +
                 " " + N(d->maxPlayers) + " " + S(d->sessionName) + " " + S(d->password) + " " + N(f));
    }
    HResult __stdcall Receive(uint32_t* from, uint32_t* to, uint32_t f, void* d, uint32_t* s) override {
        if (!g->pendingDrawn) {
            g->pendingDrawn = true;
            if (g->makeMessage) {
                if (!g->makeMessage(*g, g->pendingFrom, g->pendingTo, g->pending)) g->pending.clear();
                goto drawn;
            }
            const int k = g->Draw(4);
            if (k == 0) {
                g->pending.clear();
            } else {
                g->pendingFrom = k == 1 ? 0 : 100 + uint32_t(g->Draw(5));
                g->pendingTo = 200 + uint32_t(g->Draw(5));
                static const uint32_t types[] = {3, 5, 7, 0x21, 0x31, 0x101, 0x102, 0x103, 0x104, 0x105, 0x106,
                                                 0x107, 0x108, 0x109, 0x55};
                const uint32_t type = types[g->Draw(15)];
                g->pending.assign(8 + size_t(g->Draw(40)), 0);
                std::memcpy(g->pending.data(), &type, 4);
            }
        }
    drawn:
        L("dp.Receive " + N(f) + " " + N(*s) + " " + (d ? "buf" : "null"));
        if (g->pending.empty()) {
            g->pendingDrawn = false;
            L("dp.Receive -> nomessages");
            return kDpErrNoMessages;
        }
        if (*s < g->pending.size()) {
            *s = uint32_t(g->pending.size());
            L("dp.Receive -> toosmall " + N(*s));
            return kDpErrBufferTooSmall;
        }
        std::memcpy(d, g->pending.data(), g->pending.size());
        *s = uint32_t(g->pending.size());
        *from = g->pendingFrom;
        *to = g->pendingTo;
        g->pendingDrawn = false;
        const HResult r = g->Draw(8) == 0 ? HResult(0x80004005u) : 0;
        L("dp.Receive -> " + H(r) + " " + N(*from) + " " + N(*to));
        return r;
    }
    HResult __stdcall Send(uint32_t a, uint32_t b, uint32_t f, void* d, uint32_t s) override {
        return R("Send " + N(a) + " " + N(b) + " " + N(f) + " " + Hex(d, s));
    }
    HResult __stdcall SetGroupData(uint32_t id, void* d, uint32_t s, uint32_t f) override {
        return R("SetGroupData " + N(id) + " " + Hex(d, s) + " " + N(f));
    }
    HResult __stdcall SetGroupName(uint32_t id, DpName* n, uint32_t f) override { return R("SetGroupName " + N(id) + " " + Name(n) + " " + N(f)); }
    HResult __stdcall SetPlayerData(uint32_t id, void* d, uint32_t s, uint32_t f) override {
        return R("SetPlayerData " + N(id) + " " + Hex(d, s) + " " + N(f));
    }
    HResult __stdcall SetPlayerName(uint32_t id, DpName* n, uint32_t f) override { return R("SetPlayerName " + N(id) + " " + Name(n) + " " + N(f)); }
    HResult __stdcall SetSessionDesc(DpSessionDesc2* d, uint32_t f) override { return R("SetSessionDesc " + Hex(d, sizeof *d) + " " + N(f)); }
    HResult __stdcall AddGroupToGroup(uint32_t, uint32_t) override { return R("AddGroupToGroup"); }
    HResult __stdcall CreateGroupInGroup(uint32_t p, uint32_t* id, DpName* n, void* d, uint32_t s, uint32_t f) override {
        *id = 3000 + uint32_t(g->Draw(100));
        return R("CreateGroupInGroup " + N(p) + " " + Name(n) + " " + Hex(d, s) + " " + N(f));
    }
    HResult __stdcall DeleteGroupFromGroup(uint32_t a, uint32_t b) override { return R("DeleteGroupFromGroup " + N(a) + " " + N(b)); }
    HResult __stdcall EnumConnections(const GUID* app, DpEnumConnectionsCb cb, void* ctx, uint32_t f) override {
        L("dp.EnumConnections " + G(app) + " " + N(f));
        const int n = g->Draw(4);
        for (int i = 0; i < n; ++i) {
            uint8_t conn[24];
            for (auto& b : conn) b = uint8_t(g->Draw(256));
            char name[24];
            std::snprintf(name, sizeof name, "Conn %d", g->Draw(100));
            DpName dn;
            dn.size = sizeof dn;
            dn.shortName = name;
            const uint32_t sz = 4 + uint32_t(g->Draw(20));
            L("dp.cb connection -> " + N(cb(kGuids[8 + g->Draw(4)], conn, sz, &dn, 0, ctx)));
        }
        return R("EnumConnections end");
    }
    HResult __stdcall EnumGroupsInGroup(uint32_t grp, GUID* inst, DpEnumPlayersCb2 cb, void* ctx, uint32_t f) override {
        L("dp.EnumGroupsInGroup " + N(grp) + " " + G(inst) + " " + N(f));
        return EnumNames(cb, ctx, 0);
    }
    HResult __stdcall GetGroupConnectionSettings(uint32_t f, uint32_t grp, void* d, uint32_t* s) override {
        L("dp.GetGroupConnectionSettings in " + N(f) + " " + N(grp));
        return SizeThenFill("GetGroupConnectionSettings", d, s, sizeof(DpLConnection) + 8,
                            [](void* p) { std::memset(p, 0x11, sizeof(DpLConnection) + 8); });
    }
    HResult __stdcall InitializeConnection(void* c, uint32_t f) override { return R("InitializeConnection " + Hex(c, 8) + " " + N(f)); }
    HResult __stdcall SecureOpen(const DpSessionDesc2*, uint32_t, const void*, const void*) override { return R("SecureOpen"); }
    HResult __stdcall SendChatMessage(uint32_t a, uint32_t b, uint32_t f, void* c) override {
        const auto* chat = static_cast<const DpChat*>(c);
        return R("SendChatMessage " + N(a) + " " + N(b) + " " + N(f) + " " + N(chat->size) + " " + N(chat->flags) + " " + S(chat->message));
    }
    HResult __stdcall SetGroupConnectionSettings(uint32_t f, uint32_t grp, void* c) override {
        return R("SetGroupConnectionSettings " + N(f) + " " + N(grp) + " " + N(uintptr_t(c) != 0));
    }
    HResult __stdcall StartSession(uint32_t f, uint32_t grp) override { return R("StartSession " + N(f) + " " + N(grp)); }
    HResult __stdcall GetGroupFlags(uint32_t, uint32_t*) override { return R("GetGroupFlags"); }
    HResult __stdcall GetGroupParent(uint32_t, uint32_t*) override { return R("GetGroupParent"); }
    HResult __stdcall GetPlayerAccount(uint32_t, uint32_t, void*, uint32_t*) override { return R("GetPlayerAccount"); }
    HResult __stdcall GetPlayerFlags(uint32_t, uint32_t*) override { return R("GetPlayerFlags"); }
    HResult __stdcall GetGroupOwner(uint32_t, uint32_t*) override { return R("GetGroupOwner"); }
    HResult __stdcall SetGroupOwner(uint32_t, uint32_t) override { return R("SetGroupOwner"); }
    HResult __stdcall SendEx(uint32_t, uint32_t, uint32_t, void*, uint32_t, uint32_t, uint32_t, void*, uint32_t*) override { return R("SendEx"); }
    HResult __stdcall GetMessageQueue(uint32_t a, uint32_t b, uint32_t f, uint32_t* n, uint32_t* bytes) override {
        if (n) *n = uint32_t(g->Draw(50));
        if (bytes) *bytes = uint32_t(g->Draw(5000));
        return R("GetMessageQueue " + N(a) + " " + N(b) + " " + N(f) + " " + N(n != nullptr) + " " + N(bytes != nullptr));
    }

private:
    static std::string Name(const DpName* n) {
        return n ? N(n->size) + "/" + N(n->flags) + "/" + S(n->shortName) + "/" + S(n->longName) : "null";
    }
    void FillName(void* p) {
        auto* n = static_cast<DpName*>(p);
        char* names = static_cast<char*>(p) + 0x10;
        std::snprintf(names, 12, "short%d", g->Draw(100));
        std::snprintf(names + 12, 12, "long%d", g->Draw(100));
        n->size = sizeof(DpName);
        n->flags = 0;
        n->shortName = g->Draw(4) ? names : nullptr;
        n->longName = g->Draw(4) ? names + 12 : nullptr;
    }
    HResult EnumNames(DpEnumPlayersCb2 cb, void* ctx, uint32_t type) {
        const int n = g->Draw(5);
        for (int i = 0; i < n; ++i) {
            char name[24];
            std::snprintf(name, sizeof name, "Name %d", g->Draw(100));
            DpName dn;
            dn.size = sizeof dn;
            dn.shortName = name;
            L("dp.cb name -> " + N(cb(500 + uint32_t(g->Draw(100)), type, &dn, 0, ctx)));
        }
        return R("enum end");
    }
};

class FakeLobby : public IDirectPlayLobby3A {
public:
    HResult __stdcall QueryInterface(const GUID&, void**) override { return L("lobby.QueryInterface"), E_NOINTERFACE; }
    uint32_t __stdcall AddRef() override { return L("lobby.AddRef"), 1; }
    uint32_t __stdcall Release() override { return L("lobby.Release"), 0; }
    HResult R(const std::string& what) {
        const HResult r = g->Hr();
        L("lobby." + what + " -> " + H(r));
        return r;
    }
    HResult __stdcall Connect(uint32_t, void**, void*) override { return R("Connect"); }
    HResult __stdcall CreateAddress(const GUID&, const GUID&, const void*, uint32_t, void*, uint32_t*) override { return R("CreateAddress"); }
    HResult __stdcall EnumAddress(DpEnumAddressCb cb, const void* a, uint32_t s, void* ctx) override {
        L("lobby.EnumAddress " + Hex(a, s) + " " + N(s));
        const int n = g->Draw(4);
        for (int i = 0; i < n; ++i) {
            char ip[20];
            std::snprintf(ip, sizeof ip, "10.0.0.%d", g->Draw(255));
            const GUID* type = kGuids[g->Draw(3) == 0 ? 5 : 2 + g->Draw(3)];
            L("lobby.cb address -> " + N(cb(type, uint32_t(std::strlen(ip) + 1), ip, ctx)));
        }
        return R("EnumAddress end");
    }
    HResult __stdcall EnumAddressTypes(void*, const GUID&, void*, uint32_t) override { return R("EnumAddressTypes"); }
    HResult __stdcall EnumLocalApplications(void*, void*, uint32_t) override { return R("EnumLocalApplications"); }
    HResult __stdcall GetConnectionSettings(uint32_t app, void* d, uint32_t* s) override {
        if (!d) {
            const int k = g_forceSettings ? 0 : g->Draw(8);
            const HResult r = k < 6 ? kDpErrBufferTooSmall : k == 6 ? 0 : HResult(0x80004005u);
            *s = k == 7 ? 0 : sizeof(DpLConnection) + 16;
            L("lobby.GetConnectionSettings size " + N(app) + " -> " + H(r) + " " + N(*s));
            return r;
        }
        const HResult r = g_forceSettings || g->Draw(6) ? 0 : HResult(0x80004005u);
        if (r == 0) {
            std::memset(d, 0, *s);
            static_cast<DpLConnection*>(d)->flags = g->Draw(2) ? 2u : 1u;
        }
        L("lobby.GetConnectionSettings " + N(app) + " " + N(*s) + " -> " + H(r));
        return r;
    }
    HResult __stdcall ReceiveLobbyMessage(uint32_t, uint32_t, uint32_t*, void*, uint32_t*) override { return R("ReceiveLobbyMessage"); }
    HResult __stdcall RunApplication(uint32_t, uint32_t*, void*, void*) override { return R("RunApplication"); }
    HResult __stdcall SendLobbyMessage(uint32_t, uint32_t, void*, uint32_t) override { return R("SendLobbyMessage"); }
    HResult __stdcall SetConnectionSettings(uint32_t f, uint32_t app, void* c) override {
        return R("SetConnectionSettings " + N(f) + " " + N(app) + " " + N(uintptr_t(c) != 0));
    }
    HResult __stdcall SetLobbyMessageEvent(uint32_t, uint32_t, void*) override { return R("SetLobbyMessageEvent"); }
    HResult __stdcall CreateCompoundAddress(const void* e, uint32_t count, void* a, uint32_t* s) override {
        std::string els;
        const auto* el = static_cast<const DpCompoundAddressElement*>(e);
        uint32_t need = 0;
        for (uint32_t i = 0; i < count; ++i) {
            els += " [" + G(&el[i].guidDataType) + " " + N(el[i].dataSize) + " " +
                   (el[i].dataSize == 16 ? G(static_cast<const GUID*>(el[i].data)) : Hex(el[i].data, el[i].dataSize)) + "]";
            need += 16 + el[i].dataSize;
        }
        if (!a) {
            const int k = g->Draw(6);
            const HResult r = k < 5 ? kDpErrBufferTooSmall : 0;
            *s = need;
            L("lobby.CreateCompoundAddress size" + els + " -> " + H(r) + " " + N(*s));
            return r;
        }
        std::memset(a, 0x42, *s);
        return R("CreateCompoundAddress" + els + " " + N(*s));
    }
    HResult __stdcall ConnectEx(uint32_t f, const GUID& iid, void** dp, void* unk) override {
        *dp = g_dp;
        return R("ConnectEx " + N(f) + " " + G(&iid) + " " + N(uintptr_t(unk)));
    }
    HResult __stdcall RegisterApplication(uint32_t f, void* desc) override {
        const auto* d = static_cast<const DpApplicationDesc*>(desc);
        return R("RegisterApplication " + N(f) + " " + N(d->size) + " " + N(d->flags) + " " + S(d->applicationName) + " " +
                 G(&d->guidApplication) + " " + S(d->filename) + " " + S(d->commandLine) + " " + S(d->path) + " " +
                 S(d->currentDirectory) + " " + S(d->description) + " " + N(uintptr_t(d->descriptionW)) + " " + S(d->executable));
    }
    HResult __stdcall UnregisterApplication(uint32_t, const GUID&) override { return R("UnregisterApplication"); }
    HResult __stdcall WaitForConnectionSettings(uint32_t) override { return R("WaitForConnectionSettings"); }
};


}  // namespace dpfake
