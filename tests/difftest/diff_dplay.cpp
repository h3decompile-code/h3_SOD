// Diff test of the DirectPlay wrapper (h3/net/dplay.h) against the image's CDPlay / CDPlayLobby (GOG only). One fake
// IDirectPlay4A and one fake IDirectPlayLobby3A (h3/net/dplay_com.h's ABI) serve both sides: the image's object (built
// by its CDPlayLobby constructor, its DirectPlay pointers set to the fakes) and ours call the same methods; each side
// has its own scripted results from the same seed (result codes, sizes, received messages, the sessions / players /
// groups / connections / address elements the enumerations call back with). ole32's CoCreateInstance and kernel32's
// GetCurrentDirectoryA / GlobalAlloc / GlobalLock are trapped for the image. Every step compares the call logs, the
// results, m_res, the host flag, the caps and the arrays' contents (sessions, players, groups, connections, address
// elements) and the buffers returned (session description, names, data, player address, connection settings).
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/net/dplay.h"
#include "test.h"

using namespace h3::net;

namespace {

constexpr uint32_t kLobbyCtor = 0x498870, kDelete = 0x60ab30, kMsgDtor = 0x497790, kCoInitialized = 0x6969d8;
constexpr uint32_t kVtAddr = 0x63de44;  // a CAutoArray vtable (the instantiations share every slot but the destructor)

}  // namespace

#include "difftest/dplay_fake.h"

namespace {
using namespace dpfake;

HResult CoCreate(const GUID& clsid, const GUID& iid, void** out) {
    const HResult r = g->Draw(5) ? 0 : HResult(0x80004005u);
    *out = r ? nullptr : std::memcmp(&clsid, &kClsidDirectPlay, sizeof(GUID)) == 0 ? static_cast<void*>(g_dp) : static_cast<void*>(g_lobby);
    L("CoCreateInstance " + G(&clsid) + " " + G(&iid) + " -> " + H(r));
    return r;
}
namespace img {
HRESULT __stdcall CoCreateInstance(const GUID* clsid, void* outer, DWORD ctx, const GUID* iid, void** out) {
    if (outer || ctx != 1) L("CoCreateInstance arguments");
    return CoCreate(*clsid, *iid, out);
}
DWORD __stdcall GetCurrentDirectoryA(DWORD n, char* b) {
    L("GetCurrentDirectory " + N(n));
    if (g->Draw(5) == 0) return 0;
    std::strcpy(b, "C:\\Games\\H3");
    return 11;
}
uint8_t g_global[256];
HGLOBAL __stdcall GlobalAlloc(UINT f, SIZE_T s) {
    L("GlobalAlloc " + N(f) + " " + N(int64_t(s)));
    return g->Draw(6) ? reinterpret_cast<HGLOBAL>(g_global) : nullptr;
}
LPVOID __stdcall GlobalLock(HGLOBAL h) { return h; }
}  // namespace img

class OurCom : public ComHost {
public:
    void CoInitialize() override {}
    HResult CoCreateInstance(const GUID& clsid, const GUID& iid, void** out) override { return CoCreate(clsid, iid, out); }
    bool GetCurrentDirectory(char* b, uint32_t n) override {
        L("GetCurrentDirectory " + N(n));
        if (g->Draw(5) == 0) return false;
        std::strcpy(b, "C:\\Games\\H3");
        return true;
    }
    void* GlobalAllocLock(uint32_t s) override {
        L("GlobalAlloc 66 " + N(s));
        return g->Draw(6) ? img::g_global : nullptr;
    }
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

// An image CAutoArray (0x14 bytes).
struct ImgArray {
    alignas(4) uint8_t b[0x14] = {};
    explicit ImgArray(uint32_t vt) {
        std::memcpy(b, &vt, 4);
        const uint32_t step = 25;
        std::memcpy(b + 4, &step, 4);
    }
    uint32_t Size() const { return *reinterpret_cast<const uint32_t*>(b + 0x10); }
    uint32_t Elem(uint32_t i) const { return reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(b + 8)))[i]; }
    void* P() { return b; }
};

// The arrays' contents as text.
std::string ImgSessions(ImgArray& a) {
    std::string s;
    for (uint32_t i = 0; i < a.Size(); ++i) s += "[" + Hex(reinterpret_cast<void*>(uintptr_t(a.Elem(i))), 0x2c) + "|" +
                                                     reinterpret_cast<const char*>(uintptr_t(a.Elem(i) + 0x2c)) + "|" +
                                                     reinterpret_cast<const char*>(uintptr_t(a.Elem(i) + 0xac)) + "|" +
                                                     Hex(reinterpret_cast<void*>(uintptr_t(a.Elem(i) + 0xfc)), 16) + "]";
    return s + " " + N(*reinterpret_cast<uint32_t*>(a.b + 0xc));
}
std::string OurSessions(AutoArray<DPlaySession>& a) {
    std::string s;
    for (uint32_t i = 0; i < a.GetCount(); ++i) {
        DPlaySession* e = a.Get(i);
        s += "[" + Hex(e, 0x2c) + "|" + e->sessionName + "|" + e->password + "|" + Hex(&e->user1, 16) + "]";
    }
    return s + " " + N(a.allocSize_);
}
std::string ImgNames(ImgArray& a) {
    std::string s;
    for (uint32_t i = 0; i < a.Size(); ++i)
        s += "[" + std::string(reinterpret_cast<const char*>(uintptr_t(a.Elem(i)))) + " " + N(At<uint32_t>(a.Elem(i) + 0x100)) + "]";
    return s;
}
template <class T>
std::string OurNames(AutoArray<T>& a) {
    std::string s;
    for (uint32_t i = 0; i < a.GetCount(); ++i) s += "[" + std::string(a.Get(i)->name) + " " + N(a.Get(i)->dpid) + "]";
    return s;
}
std::string ImgConnections(ImgArray& a) {
    std::string s;
    for (uint32_t i = 0; i < a.Size(); ++i) {
        const uint32_t e = a.Elem(i);
        s += "[" + G(reinterpret_cast<const GUID*>(uintptr_t(e))) + " " +
             Hex(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(e + 0x10))), At<uint32_t>(e + 0x94)) + " " +
             reinterpret_cast<const char*>(uintptr_t(e + 0x14)) + "]";
    }
    return s;
}
std::string OurConnections(AutoArray<DPlayConnection>& a) {
    std::string s;
    for (uint32_t i = 0; i < a.GetCount(); ++i) {
        DPlayConnection* e = a.Get(i);
        s += "[" + G(&e->guidSp) + " " + Hex(e->connection, e->size) + " " + e->name + "]";
    }
    return s;
}
std::string ImgAddresses(ImgArray& a) {
    std::string s;
    for (uint32_t i = 0; i < a.Size(); ++i) {
        const uint32_t e = a.Elem(i);
        s += "[" + G(reinterpret_cast<const GUID*>(uintptr_t(e))) + " " +
             Hex(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(e + 0x10))), At<uint32_t>(e + 0x14)) + "]";
    }
    return s;
}
std::string OurAddresses(AutoArray<DPlayAddressElement>& a) {
    std::string s;
    for (uint32_t i = 0; i < a.GetCount(); ++i) s += "[" + G(&a.Get(i)->guid) + " " + Hex(a.Get(i)->data, a.Get(i)->dataSize) + "]";
    return s;
}

}  // namespace

TEST(Diff_DPlay) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    // The GUID constants.
    for (size_t i = 0; i < sizeof kGuids / sizeof kGuids[0]; ++i)
        if (std::memcmp(reinterpret_cast<const void*>(uintptr_t(0x643d58 + 16 * i)), kGuids[i], 16) != 0) fail("GUID " + N(int64_t(i)));
    // The error texts.
    {
        alignas(4) uint8_t obj[0x60] = {};
        At<uint8_t>(kCoInitialized) = 1;
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(obj));
        OurCom com;
        DPlay mine(com);
        static const uint32_t codes[] = {0, 0x88770005u, 0x8877001eu, 0x80004005u, 0x80070057u, 0x8007000eu, 0x8000000au,
                                         0x80004001u, 0x80004002u, 0x887700beu, 0x887707d0u, 0x88770820u, 0x12345678u};
        for (uint32_t code : codes)
            for (uint32_t k = 0; k < 2; ++k) {
                const uint32_t c = k ? 0x88770000u + (code & 0xfff) : code;
                char a[64] = {}, b[64] = {};
                ref::CallThis<void>(0x497c50, static_cast<void*>(obj), c, a);
                mine.GetErrorDesc(int32_t(c), b);
                if (std::strcmp(a, b) != 0) fail("getErrorDesc " + N(c) + ": " + a + " vs " + b);
            }
        for (uint32_t c = 0x88770000u; c < 0x88770900u; ++c) {
            char a[64] = {}, b[64] = {};
            ref::CallThis<void>(0x497c50, static_cast<void*>(obj), c, a);
            mine.GetErrorDesc(int32_t(c), b);
            if (std::strcmp(a, b) != 0) fail("getErrorDesc " + N(c));
        }
    }

    const std::pair<uint32_t, const void*> slots[] = {
        {0x63a444, reinterpret_cast<const void*>(&img::CoCreateInstance)},
        {0x63a1a4, reinterpret_cast<const void*>(&img::GetCurrentDirectoryA)},
        {0x63a0b8, reinterpret_cast<const void*>(&img::GlobalAlloc)},
        {0x63a0b4, reinterpret_cast<const void*>(&img::GlobalLock)},
    };
    std::vector<std::unique_ptr<IatSwap>> iat;
    for (const auto& s : slots) iat.push_back(std::make_unique<IatSwap>(s.first, s.second));
    const uint8_t savedCo = At<uint8_t>(kCoInitialized);
    At<uint8_t>(kCoInitialized) = 1;

    FakeDp fakeDp;
    FakeLobby fakeLobby;
    g_dp = &fakeDp;
    g_lobby = &fakeLobby;
    std::mt19937 rng(4970);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    std::map<std::string, int> opCount;
    int runs = 0, steps = 0;
    for (int run = 0; run < 120 && bad < 10; ++run) {
        ++runs;
        Side image, ours;
        const uint32_t seed = rng();
        image.rng.seed(seed);
        ours.rng.seed(seed);
        alignas(4) uint8_t obj[0x60] = {};
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(obj));
        OurCom com;
        std::optional<DPlayLobby> holder;
        holder.emplace(com);
        DPlayLobby& mine = *holder;
        // Both start connected to the fakes (init is a step of its own).
        At<uint32_t>(uint32_t(uintptr_t(obj)) + 0x2c) = uint32_t(uintptr_t(static_cast<IDirectPlay4A*>(&fakeDp)));
        At<uint32_t>(uint32_t(uintptr_t(obj)) + 0x58) = uint32_t(uintptr_t(static_cast<IDirectPlayLobby3A*>(&fakeLobby)));
        mine.dp_ = &fakeDp;
        mine.lobby_ = &fakeLobby;
        if (r(3) == 0) {
            const GUID app = {0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};
            std::memcpy(obj + 0x30, &app, 16);
            mine.guid_ = app;
        }
        const uint32_t self = uint32_t(uintptr_t(obj));
        auto side = [&](bool isImage, auto&& fn) {
            g = isImage ? &image : &ours;
            fn();
            g = nullptr;
        };
        for (int step = 0; step < 40 && bad < 10; ++step) {
            ++steps;
            if (r(30) == 0) {  // a null DirectPlay object
                At<uint32_t>(self + 0x2c) = 0;
                mine.dp_ = nullptr;
            } else if (!mine.dp_ && r(2)) {
                At<uint32_t>(self + 0x2c) = uint32_t(uintptr_t(static_cast<IDirectPlay4A*>(&fakeDp)));
                mine.dp_ = &fakeDp;
            }
            const bool dpNull = mine.dp_ == nullptr;
            const int op = r(40);
            std::string what;
            int64_t a = 0, b = 0;
            std::string extraA, extraB;
            char name[] = "Hero";
            char pwd[] = "secret";
            char lng[] = "Long name";
            uint8_t blob[7] = {1, 2, 3, 4, 5, 6, 7};
            switch (op) {
            case 0:
                what = "init";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x498a60, static_cast<void*>(obj)); });
                side(false, [&] { b = mine.Init(); });
                break;
            case 1: {
                what = "hostSession";
                const uint32_t flags = uint32_t(r(0x100)), maxp = uint32_t(r(9));
                const bool pw = r(2);
                side(true, [&] { a = ref::CallThis<uint8_t>(0x496db0, static_cast<void*>(obj), name, flags, maxp, pw ? pwd : nullptr); });
                side(false, [&] { b = mine.HostSession(name, flags, maxp, pw ? pwd : nullptr); });
                break;
            }
            case 2: {
                what = "joinSession";
                GUID inst = {uint32_t(r(100)), 0, 0, {}};
                const bool withGuid = r(2);
                side(true, [&] { a = ref::CallThis<uint8_t>(0x496e60, static_cast<void*>(obj), withGuid ? &inst : nullptr, pwd); });
                side(false, [&] { b = mine.JoinSession(withGuid ? &inst : nullptr, pwd); });
                break;
            }
            case 3: {
                what = "getCurrSession";
                side(true, [&] {
                    const uint32_t p = ref::CallThis<uint32_t>(0x496f20, static_cast<void*>(obj));
                    a = p != 0;
                    if (p) extraA = Hex(reinterpret_cast<void*>(uintptr_t(p)), sizeof(DpSessionDesc2)), ref::CallCdecl<void>(kDelete, p);
                });
                side(false, [&] {
                    DpSessionDesc2* p = mine.GetCurrSession();
                    b = p != nullptr;
                    if (p) extraB = Hex(p, sizeof *p), ::operator delete(p);
                });
                break;
            }
            case 4: {
                if (dpNull) continue;
                what = "updateSessionDesc";
                DpSessionDesc2 d;
                std::memset(&d, 0, sizeof d);
                d.flags = uint32_t(r(100));
                side(true, [&] { a = ref::CallThis<uint8_t>(0x496f90, static_cast<void*>(obj), &d); });
                side(false, [&] { b = mine.UpdateSessionDesc(&d); });
                break;
            }
            case 5: {
                what = "createPlayer";
                const uint32_t ev = uint32_t(r(3));
                side(true, [&] { a = ref::CallThis<uint32_t>(0x496fc0, static_cast<void*>(obj), name, blob, 7u, reinterpret_cast<void*>(uintptr_t(ev))); });
                side(false, [&] { b = mine.CreatePlayer(name, blob, 7, reinterpret_cast<void*>(uintptr_t(ev))); });
                break;
            }
            case 6: {
                what = "destroyPlayer/Group";
                const uint32_t id = uint32_t(r(2000));
                const bool group = r(2);
                side(true, [&] { a = ref::CallThis<uint8_t>(group ? 0x497150 : 0x497040, static_cast<void*>(obj), id); });
                side(false, [&] { b = group ? mine.DestroyGroup(id) : mine.DestroyPlayer(id); });
                break;
            }
            case 7: {
                what = "createGroup";
                const uint32_t stage = uint32_t(r(2));
                side(true, [&] { a = ref::CallThis<uint32_t>(0x497070, static_cast<void*>(obj), name, blob, 3u, stage); });
                side(false, [&] { b = mine.CreateGroup(name, blob, 3, uint8_t(stage)); });
                break;
            }
            case 8: {
                if (dpNull) continue;
                what = "createGroupInGroup";
                const uint32_t stage = uint32_t(r(2)), parent = uint32_t(r(100));
                side(true, [&] { a = ref::CallThis<uint32_t>(0x4970e0, static_cast<void*>(obj), parent, name, blob, 5u, stage); });
                side(false, [&] { b = mine.CreateGroupInGroup(parent, name, blob, 5, uint8_t(stage)); });
                break;
            }
            case 9: {
                if (dpNull) continue;
                what = "group/player membership";
                const int k = r(3);
                const uint32_t x = uint32_t(r(100)), y = uint32_t(r(100));
                const uint32_t addr = k == 0 ? 0x497180 : k == 1 ? 0x4981f0 : 0x498220;
                side(true, [&] { a = ref::CallThis<uint8_t>(addr, static_cast<void*>(obj), x, y); });
                side(false, [&] { b = k == 0 ? mine.DeleteGroupFromGroup(x, y) : k == 1 ? mine.AddPlayerToGroup(x, y) : mine.DeletePlayerFromGroup(x, y); });
                break;
            }
            case 10: {
                what = "enumConnections";
                ImgArray ia(0x6400d8);
                AutoArray<DPlayConnection> oa;
                const bool lobby = r(2);
                // Twice into the same array one time in two: the second call empties the filled array first.
                const int times = 1 + int(r(2));
                side(true, [&] { for (int t = 0; t < times; ++t) a = ref::CallThis<uint8_t>(lobby ? 0x499900 : 0x4971b0, static_cast<void*>(obj), ia.P()); extraA = ImgConnections(ia); ref::CallThis<void>(0x512670, ia.P(), 0u); });
                side(false, [&] { for (int t = 0; t < times; ++t) b = lobby ? mine.EnumLobbyConnections(&oa) : mine.EnumConnections(&oa); extraB = OurConnections(oa); });
                break;
            }
            case 11: {
                what = "start/close session";
                const bool start = r(2);
                const uint32_t grp = uint32_t(r(10));
                side(true, [&] { a = start ? ref::CallThis<uint8_t>(0x497250, static_cast<void*>(obj), grp) : ref::CallThis<uint8_t>(0x497290, static_cast<void*>(obj)); });
                side(false, [&] { b = start ? mine.StartSession(grp) : mine.CloseSession(); });
                break;
            }
            case 12:
            case 13: {
                if (dpNull) continue;
                const int k = r(6);
                what = "enum players/groups " + N(k);
                ImgArray ia(0x640f24);
                AutoArray<DPlayPlayer> op;
                AutoArray<DPlayGroup> og;
                GUID inst = {7, 0, 0, {}};
                const uint32_t flags = uint32_t(r(4)), grp = uint32_t(r(9));
                const bool withGuid = r(2);
                GUID* gp = withGuid ? &inst : nullptr;
                const int times = 1 + int(r(2));  // twice into the same array: the filled array emptied first
                side(true, [&] {
                    for (int t = 0; t < times; ++t)
                    switch (k) {
                    case 0: a = ref::CallThis<uint8_t>(0x4972c0, static_cast<void*>(obj), ia.P(), gp, flags); break;
                    case 1: a = ref::CallThis<uint8_t>(0x497340, static_cast<void*>(obj), ia.P(), gp, flags); break;
                    case 2: a = ref::CallThis<uint8_t>(0x4973c0, static_cast<void*>(obj), ia.P(), grp, gp, flags); break;
                    case 3: a = ref::CallThis<uint8_t>(0x4999a0, static_cast<void*>(obj), ia.P(), grp, flags); break;
                    case 5: a = ref::CallThis<uint8_t>(0x499a20, static_cast<void*>(obj), ia.P(), grp, flags); break;
                    default: a = ref::CallThis<uint8_t>(0x499aa0, static_cast<void*>(obj), ia.P(), grp, gp, flags); break;
                    }
                    extraA = ImgNames(ia);
                    ref::CallThis<void>(0x558490, ia.P(), 0u);
                });
                side(false, [&] {
                    for (int t = 0; t < times; ++t)
                    switch (k) {
                    case 0: b = mine.EnumGroups(&og, gp, flags), extraB = OurNames(og); break;
                    case 1: b = mine.EnumPlayers(&op, gp, flags), extraB = OurNames(op); break;
                    case 2: b = mine.EnumGroupPlayers(&op, grp, gp, flags), extraB = OurNames(op); break;
                    case 3: b = mine.EnumGroupsInGroup(&og, grp, flags), extraB = OurNames(og); break;
                    case 5: b = mine.EnumGroupPlayersLocal(&op, grp, flags), extraB = OurNames(op); break;
                    default: b = mine.EnumGroupPlayersRemote(&op, grp, gp, flags), extraB = OurNames(op); break;
                    }
                });
                break;
            }
            case 14:
            case 15: {
                what = "enumSessions";
                ImgArray ia(0x640038);
                AutoArray<DPlaySession> oa;
                const uint32_t timeout = uint32_t(r(3000)), flags = uint32_t(r(8));
                const int times = 1 + int(r(2));  // twice into the same array: the filled array emptied first
                side(true, [&] { for (int t = 0; t < times; ++t) a = ref::CallThis<uint8_t>(0x497440, static_cast<void*>(obj), ia.P(), timeout, flags); extraA = ImgSessions(ia); ref::CallThis<void>(0x50ede0, ia.P(), 0u); });
                side(false, [&] { for (int t = 0; t < times; ++t) b = mine.EnumSessions(&oa, timeout, flags); extraB = OurSessions(oa); });
                break;
            }
            case 16: {
                what = "sendChat";
                const uint32_t from = uint32_t(r(9)), to = uint32_t(r(9));
                side(true, [&] { a = ref::CallThis<uint8_t>(0x497500, static_cast<void*>(obj), lng, from, to); });
                side(false, [&] { b = mine.SendChat(lng, from, to); });
                break;
            }
            case 17: {
                what = "send";
                const uint32_t from = uint32_t(r(9)), to = uint32_t(r(9)), gu = uint32_t(r(2));
                side(true, [&] { a = ref::CallThis<uint8_t>(0x497560, static_cast<void*>(obj), blob, 7u, from, to, gu); });
                side(false, [&] { b = mine.Send(blob, 7, from, to, uint8_t(gu)); });
                break;
            }
            case 18:
            case 19:
            case 20: {
                what = "receive";
                const uint32_t flags = uint32_t(r(3)), start = uint32_t(r(3)) * 8;
                side(true, [&] {
                    uint32_t msg[2] = {0, 0};
                    if (start) msg[0] = ref::CallCdecl<uint32_t>(0x616ed2, start), msg[1] = start;  // the image's operator new
                    uint32_t from = 0, to = 0;
                    a = ref::CallThis<uint8_t>(0x4975b0, static_cast<void*>(obj), &from, &to, msg, flags);
                    extraA = N(from) + " " + N(to) + " " + N(msg[1]) + " " + N(obj[0x56]);
                    ref::CallThis<void>(kMsgDtor, static_cast<void*>(msg));
                });
                side(false, [&] {
                    DPlayMsg msg;
                    if (start) msg.AllocSize(start);
                    uint32_t from = 0, to = 0;
                    b = mine.Receive(&from, &to, &msg, flags);
                    extraB = N(from) + " " + N(to) + " " + N(msg.dataSize) + " " + N(mine.isHost_);
                });
                break;
            }
            case 21: {
                if (dpNull) continue;
                what = "flushReceiveQueue";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x4976b0, static_cast<void*>(obj)); });
                side(false, [&] { b = mine.FlushReceiveQueue(); });
                break;
            }
            case 22: {
                if (dpNull) continue;
                const bool group = r(2), longToo = r(2);
                what = group ? "setGroupName" : "setPlayerName";
                const uint32_t id = uint32_t(r(99)), flags = uint32_t(r(3));
                side(true, [&] { a = ref::CallThis<uint8_t>(group ? 0x4984b0 : 0x498250, static_cast<void*>(obj), id, name, longToo ? lng : nullptr, flags); });
                side(false, [&] { b = group ? mine.SetGroupName(id, name, longToo ? lng : nullptr, flags) : mine.SetPlayerName(id, name, longToo ? lng : nullptr, flags); });
                break;
            }
            case 23: {
                if (dpNull) continue;
                const bool group = r(2);
                what = group ? "getGroupName" : "getPlayerName";
                const uint32_t id = uint32_t(r(99));
                const int maxS = 3 + r(10), maxL = 3 + r(10);
                const bool sNull = r(5) == 0, lNull = r(5) == 0;
                side(true, [&] {
                    char s[32] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", l[32] = "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy";
                    a = ref::CallThis<uint8_t>(group ? 0x498500 : 0x4982a0, static_cast<void*>(obj), id, sNull ? nullptr : s, maxS, lNull ? nullptr : l, maxL);
                    extraA = Hex(s, 32) + Hex(l, 32);
                });
                side(false, [&] {
                    char s[32] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", l[32] = "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy";
                    b = group ? mine.GetGroupName(id, sNull ? nullptr : s, maxS, lNull ? nullptr : l, maxL)
                              : mine.GetPlayerName(id, sNull ? nullptr : s, maxS, lNull ? nullptr : l, maxL);
                    extraB = Hex(s, 32) + Hex(l, 32);
                });
                break;
            }
            case 24: {
                if (dpNull) continue;
                const bool group = r(2);
                what = group ? "setGroupData" : "setPlayerData";
                const uint32_t id = uint32_t(r(99)), flags = uint32_t(r(3));
                side(true, [&] { a = ref::CallThis<uint8_t>(group ? 0x4983c0 : 0x498620, static_cast<void*>(obj), id, blob, 6u, flags); });
                side(false, [&] { b = group ? mine.SetGroupData(id, blob, 6, flags) : mine.SetPlayerData(id, blob, 6, flags); });
                break;
            }
            case 25: {
                if (dpNull) continue;
                const bool group = r(2), sizeNull = r(4) == 0;
                what = group ? "getGroupData" : "getPlayerData";
                const uint32_t id = uint32_t(r(99)), flags = uint32_t(r(3)), start = uint32_t(r(3));
                side(true, [&] {
                    uint32_t size = start;
                    const uint32_t p = ref::CallThis<uint32_t>(group ? 0x4983f0 : 0x498650, static_cast<void*>(obj), id, sizeNull ? nullptr : &size, flags);
                    a = p != 0;
                    extraA = N(size) + (p ? " " + Hex(reinterpret_cast<void*>(uintptr_t(p)), size) : std::string());
                    if (p) ref::CallCdecl<void>(kDelete, p);
                });
                side(false, [&] {
                    uint32_t size = start;
                    void* p = group ? mine.GetGroupData(id, sizeNull ? nullptr : &size, flags) : mine.GetPlayerData(id, sizeNull ? nullptr : &size, flags);
                    b = p != nullptr;
                    extraB = N(size) + (p ? " " + Hex(p, size) : std::string());
                    ::operator delete(p);
                });
                break;
            }
            case 26: {
                what = "getPlayerAddress";
                const uint32_t id = uint32_t(r(99));
                side(true, [&] {
                    uint32_t size = 77;
                    const uint32_t p = ref::CallThis<uint32_t>(0x498710, static_cast<void*>(obj), id, &size);
                    a = p != 0;
                    extraA = N(size);
                    if (p) ref::CallCdecl<void>(kDelete, p);
                });
                side(false, [&] {
                    uint32_t size = 77;
                    uint8_t* p = mine.GetPlayerAddress(id, &size);
                    b = p != nullptr;
                    extraB = N(size);
                    ::operator delete(p);
                });
                break;
            }
            case 27: {
                if (dpNull) continue;
                const int k = r(3);
                what = k == 0 ? "getCaps" : k == 1 ? "getSendQueueSize" : "getReceiveQueueSize";
                const uint32_t x = uint32_t(r(9)), y = uint32_t(r(9));
                side(true, [&] {
                    uint8_t caps[0x28];
                    std::memset(caps, 0xcc, sizeof caps);
                    uint32_t n = 0, bytes = 0;
                    a = k == 0 ? ref::CallThis<uint8_t>(0x4987a0, static_cast<void*>(obj), caps, x & 1)
                               : ref::CallThis<uint8_t>(k == 1 ? 0x4987f0 : 0x498830, static_cast<void*>(obj), x, y, &n, &bytes);
                    extraA = (k == 0 ? Hex(caps, sizeof caps) : N(n) + " " + N(bytes));
                });
                side(false, [&] {
                    DpCaps caps;
                    std::memset(&caps, 0xcc, sizeof caps);
                    uint32_t n = 0, bytes = 0;
                    b = k == 0 ? mine.GetCaps(&caps, uint8_t(x & 1)) : k == 1 ? mine.GetSendQueueSize(x, y, &n, &bytes) : mine.GetReceiveQueueSize(x, y, &n, &bytes);
                    extraB = (k == 0 ? Hex(&caps, sizeof caps) : N(n) + " " + N(bytes));
                });
                break;
            }
            case 28: {
                what = "initConnection";
                uint8_t conn[0x98] = {};
                uint8_t bytes[8] = {9, 8, 7, 6, 5, 4, 3, 2};
                const uint32_t p = uint32_t(uintptr_t(bytes));
                std::memcpy(conn + 0x10, &p, 4);
                DPlayConnection oc(&kDpspGuidTcpip, 8, bytes, "x");
                side(true, [&] { a = ref::CallThis<uint8_t>(0x496d70, static_cast<void*>(obj), conn); });
                side(false, [&] { b = mine.InitConnection(&oc); });
                break;
            }
            case 29: {
                what = "registerApp";
                char app[] = "Heroes3", file[] = "h3.exe", cmd[] = "/x", exe[] = "Heroes3.exe";
                const GUID appGuid = {0xabc, 1, 2, {3, 4, 5, 6, 7, 8, 9, 10}};
                if (r(5) == 0) At<uint32_t>(self + 0x58) = 0, mine.lobby_ = nullptr;
                side(true, [&] { a = ref::CallThis<uint8_t>(0x4989a0, static_cast<void*>(obj), app, file, cmd, appGuid, exe); });
                side(false, [&] { b = mine.RegisterApp(app, file, cmd, appGuid, exe); });
                At<uint32_t>(self + 0x58) = uint32_t(uintptr_t(static_cast<IDirectPlayLobby3A*>(&fakeLobby)));
                mine.lobby_ = &fakeLobby;
                break;
            }
            case 30: {
                what = "getConnectionSettings";
                const uint32_t app = uint32_t(r(3));
                side(true, [&] {
                    uint32_t size = 5;
                    const uint32_t p = ref::CallThis<uint32_t>(0x498ae0, static_cast<void*>(obj), app, &size);
                    a = p != 0;
                    extraA = N(size) + (p ? " " + Hex(reinterpret_cast<void*>(uintptr_t(p)), 8) : std::string());
                    if (p) ref::CallCdecl<void>(kDelete, p);
                });
                side(false, [&] {
                    uint32_t size = 5;
                    DpLConnection* p = mine.GetConnectionSettings(app, &size);
                    b = p != nullptr;
                    extraB = N(size) + (p ? " " + Hex(p, 8) : std::string());
                    ::operator delete(p);
                });
                break;
            }
            case 31: {
                what = "testLobbied";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x498b70, static_cast<void*>(obj)); });
                side(false, [&] { b = mine.TestLobbied(); });
                break;
            }
            case 32: {
                if (dpNull) continue;
                const int k = r(3);
                what = k == 0 ? "setConnectionSettings" : k == 1 ? "setGroupConnectionSettings" : "getGroupConnectionSettings";
                DpLConnection c{};
                const uint32_t id = uint32_t(r(9));
                side(true, [&] {
                    if (k == 2) {
                        const uint32_t p = ref::CallThis<uint32_t>(0x498c50, static_cast<void*>(obj), id);
                        a = p != 0;
                        if (p) ref::CallCdecl<void>(kDelete, p);
                    } else {
                        a = ref::CallThis<uint8_t>(k == 0 ? 0x498be0 : 0x498c20, static_cast<void*>(obj), id, &c);
                    }
                });
                side(false, [&] {
                    if (k == 2) {
                        DpLConnection* p = mine.GetGroupConnectionSettings(id);
                        b = p != nullptr;
                        ::operator delete(p);
                    } else {
                        b = k == 0 ? mine.SetConnectionSettings(id, &c) : mine.SetGroupConnectionSettings(id, &c);
                    }
                });
                break;
            }
            case 33: {
                what = "connect";
                // A missing settings block is read through null by the original: give it one.
                g_forceSettings = true;
                side(true, [&] { a = ref::CallThis<uint8_t>(0x498cd0, static_cast<void*>(obj)); });
                side(false, [&] { b = mine.Connect(); });
                g_forceSettings = false;
                break;
            }
            case 34:
            case 35: {
                const int k = r(4);
                what = "create connection " + N(k);
                char ip[] = "192.168.0.7", phone[] = "555-1234", modem[] = "Hayes";
                uint8_t com[0x14] = {1, 2, 3};
                const bool withAppend = r(2), opt1 = r(2), opt2 = r(2);
                uint8_t appendBytes[12] = {0xa, 0xb, 0xc};
                uint8_t conn[0x98] = {};
                const uint32_t p = uint32_t(uintptr_t(appendBytes));
                std::memcpy(conn + 0x10, &p, 4);
                const uint32_t sz = 12;
                std::memcpy(conn + 0x94, &sz, 4);
                DPlayConnection oc(&kDpspGuidTcpip, 12, appendBytes, "x");
                side(true, [&] {
                    uint32_t c = 0;
                    switch (k) {
                    case 0: c = ref::CallThis<uint32_t>(0x498d80, static_cast<void*>(obj), opt1 ? ip : nullptr, name, withAppend ? conn : nullptr); break;
                    case 1: c = ref::CallThis<uint32_t>(0x499150, static_cast<void*>(obj), name, withAppend ? conn : nullptr); break;
                    case 2: c = ref::CallThis<uint32_t>(0x4994b0, static_cast<void*>(obj), name, opt1 ? phone : nullptr, opt2 ? modem : nullptr); break;
                    default: c = ref::CallThis<uint32_t>(0x499700, static_cast<void*>(obj), name, opt1 ? com : nullptr); break;
                    }
                    a = c != 0;
                    if (c) {
                        extraA = G(reinterpret_cast<const GUID*>(uintptr_t(c))) + " " + Hex(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(c + 0x10))), At<uint32_t>(c + 0x94)) + " " + reinterpret_cast<const char*>(uintptr_t(c + 0x14));
                        ref::CallCdecl<void>(kDelete, At<uint32_t>(c + 0x10));
                        ref::CallCdecl<void>(kDelete, c);
                    }
                });
                side(false, [&] {
                    DPlayConnection* c = nullptr;
                    switch (k) {
                    case 0: c = mine.CreateTcpipConnection(opt1 ? ip : nullptr, name, withAppend ? &oc : nullptr); break;
                    case 1: c = mine.CreateIpxConnection(name, withAppend ? &oc : nullptr); break;
                    case 2: c = mine.CreateModemConnection(name, opt1 ? phone : nullptr, opt2 ? modem : nullptr); break;
                    default: c = mine.CreateSerialConnection(name, opt1 ? com : nullptr); break;
                    }
                    b = c != nullptr;
                    if (c) extraB = G(&c->guidSp) + " " + Hex(c->connection, c->size) + " " + c->name, delete c;
                });
                break;
            }
            case 36: {
                what = "enumAddress";
                ImgArray ia(kVtAddr);
                AutoArray<DPlayAddressElement> oa;
                uint8_t bytes[6] = {1, 2, 3, 4, 5, 6};
                const int times = 1 + int(r(2));  // twice into the same array: the filled array emptied first
                side(true, [&] { for (int t = 0; t < times; ++t) a = ref::CallThis<uint8_t>(0x499b20, static_cast<void*>(obj), bytes, 6u, ia.P()); extraA = ImgAddresses(ia); if (times == 2) ref::CallThis<void>(0x499f00, ia.P()); else ref::CallThis<void>(0x499f60, ia.P(), 1u); });
                side(false, [&] { for (int t = 0; t < times; ++t) b = mine.EnumAddress(bytes, 6, &oa); extraB = OurAddresses(oa); });
                break;
            }
            case 37: {
                what = "getIPAddress";
                const uint32_t id = uint32_t(r(99));
                side(true, [&] { char ip[64] = "zz"; a = ref::CallThis<uint8_t>(0x499c60, static_cast<void*>(obj), id, ip); extraA = ip; });
                side(false, [&] { char ip[64] = "zz"; b = mine.GetIpAddress(id, ip); extraB = ip; });
                break;
            }
            case 38: {
                what = "AutoArray<CDPlaySession> insert/deleteElement/get";
                // The image's array members over a session array (no elements owned: the pointers are tags).
                ImgArray ia(0x640038);
                AutoArray<DPlaySession> oa;
                std::vector<DPlaySession*> tags;
                for (int i = 0; i < 6; ++i) tags.push_back(reinterpret_cast<DPlaySession*>(uintptr_t(0x100 + i)));
                std::string la, lb;
                for (int i = 0; i < 12; ++i) {
                    const int kind = r(4);
                    const uint32_t at = uint32_t(r(8));
                    DPlaySession* t = tags[size_t(r(6))];
                    int64_t ra = 0, rb = 0;
                    switch (kind) {
                    case 0: ra = ref::CallThis<uint8_t>(0x558410, ia.P(), t), rb = oa.Add(t); break;
                    case 1: ra = ref::CallThis<uint8_t>(0x512610, ia.P(), at, t), rb = oa.Insert(at, t); break;
                    case 2: ra = ref::CallThis<uint8_t>(0x5125d0, ia.P(), at), rb = oa.DeleteElement(at); break;
                    default: ra = ref::CallThis<uint32_t>(0x499fc0, ia.P(), at), rb = int64_t(uintptr_t(oa.Get(at))); break;
                    }
                    la += N(ra) + ",";
                    lb += N(rb) + ",";
                }
                for (uint32_t i = 0; i < ia.Size(); ++i) la += " " + N(ia.Elem(i));
                for (uint32_t i = 0; i < oa.GetCount(); ++i) lb += " " + N(int64_t(uintptr_t(oa.Get(i))));
                la += " " + N(ref::CallThis<uint32_t>(0x49a010, ia.P()));
                lb += " " + N(oa.GetCount());
                extraA = la, extraB = lb;
                ref::CallThis<void>(0x512570, ia.P(), 0u);
                oa.Destroy(0);
                break;
            }
            default: {
                what = "isHost/getGuid";
                side(true, [&] { a = ref::CallThis<uint8_t>(0x496cb0, static_cast<void*>(obj)); extraA = G(reinterpret_cast<GUID*>(uintptr_t(ref::CallThis<uint32_t>(0x496ca0, static_cast<void*>(obj))))); });
                side(false, [&] { b = mine.IsHost(); extraB = G(mine.GetGuid()); });
                break;
            }
            }
            ++opCount[what];
            const std::string at = "run " + N(run) + " step " + N(step) + " " + what;
            // A failed init leaves no lobby: the lobby's unchecked methods would read through null; reconnect both.
            const bool lobbyLost = mine.lobby_ == nullptr && At<uint32_t>(self + 0x58) == 0;
            if (image.log != ours.log) {
                size_t i = 0;
                while (i < image.log.size() && i < ours.log.size() && image.log[i] == ours.log[i]) ++i;
                fail(at + ": log differs at " + N(int64_t(i)) + ": image '" + (i < image.log.size() ? image.log[i] : "<end>") +
                     "', port '" + (i < ours.log.size() ? ours.log[i] : "<end>") + "'");
                break;
            }
            image.log.clear(), ours.log.clear();
            if (a != b || extraA != extraB) {
                fail(at + ": result " + N(a) + " '" + extraA.substr(0, 120) + "' vs " + N(b) + " '" + extraB.substr(0, 120) + "'");
                break;
            }
            if (lobbyLost) {
                At<uint32_t>(self + 0x58) = uint32_t(uintptr_t(static_cast<IDirectPlayLobby3A*>(&fakeLobby)));
                mine.lobby_ = &fakeLobby;
            }
            if (At<int32_t>(self + 0x40) != mine.res_ || obj[0x56] != mine.isHost_ ||
                At<uint32_t>(self + 0x2c) != uint32_t(uintptr_t(mine.dp_)) || std::memcmp(obj + 4, mine.caps_, 0x28) != 0) {
                fail(at + ": state (res " + N(At<int32_t>(self + 0x40)) + " vs " + N(mine.res_) + ")");
                break;
            }
        }
        // One run in two ends with both destructors (CDPlayLobby::~CDPlayLobby GOG 0x498930 and CDPlay's 0x496d10:
        // the releases, logged by the fakes, which are not COM-counted); else the image's object is dropped.
        if (bad < 10 && r(2)) {
            side(true, [&] { ref::CallThis<void>(0x498930, static_cast<void*>(obj)); });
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
        } else {
            mine.dp_ = nullptr;
            mine.lobby_ = nullptr;
        }
    }
    At<uint8_t>(kCoInitialized) = savedCo;
    std::string ops;
    for (const auto& [k, v] : opCount) ops += " " + k + "=" + N(v);
    std::printf("    Diff_DPlay: %d runs, %d steps;%s\n", runs, steps, ops.c_str());
}
