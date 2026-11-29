#pragma once
// The network lobby's stand (Diff_LobbyNetwork*): the image's lobby and ours each in a session of our DirectPlay
// transport (h3/net/transport, in-process) with a scripted remote player (the peer: our CDPlayHeroes, passive - its
// messages are queued before the window opens). The image's session is its own CDPlayHeroes (CDPlayLobby's
// constructor, the vtable 0x640d04) as g_dPlay; ours is LobbyNetHost over our CDPlayHeroes. What the peer receives
// from each lobby is compared.
#include <windows.h>
#undef DialogBox

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "difftest/e2e_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/net/remote.h"
#include "h3/net/transport.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_net.h"

namespace lnetstand {
using namespace h3::net;

constexpr uint32_t kLobbyCtor = 0x498870, kHeroesVt = 0x640d04, kImageDelete = 0x60ab30;
constexpr uint32_t kRemoteOn = 0x69954c, kDPlay = 0x69d808, kThisNetPlayer = 0x69d608, kLocalGamePos = 0x699554;
inline int g_imagePasses = 0, g_ourPasses = 0;  // the getRemoteData passes (traces)
constexpr uint32_t kHostSession = 0x496db0, kJoinSession = 0x496e60, kCreatePlayer = 0x496fc0, kPollRemote = 0x552b60,
                   kGetRemoteData = 0x553040;

struct NullCom : ComHost {
    void CoInitialize() override {}
    HResult CoCreateInstance(const GUID&, const GUID&, void**) override { return -1; }
    bool GetCurrentDirectory(char*, uint32_t) override { return false; }
    void* GlobalAllocLock(uint32_t) override { return nullptr; }
};
struct QuietHost : RemoteHost {
    const char* GeneralText(int) override { return ""; }
    uint32_t Time() override { return uistand::g_clock; }
    void ReceiveChat(const char*, int32_t) override {}
    void RemoteCleanup() override {}
    void NormalDialog(const char*) override {}
    bool NormalDialogTimeOut(const char*) override { return false; }
    void ShutDown() override {}
    void Delay(uint32_t) override {}
};

inline std::vector<uint8_t> Address(const char* host) {
    const DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip},
                                           {kDpaidINet, uint32_t(std::strlen(host) + 1), host}};
    return transport::PackAddress(e, 2);
}

// The serialized header messages' undefined bytes cleared: the message is read by our reader and built again, which
// gives the ranges the original leaves as its stack had them (the layout follows the content; the bytes outside the
// ranges are compared as they are). newGameRows: the rows are a new game's (their saved header is the constructor's).
inline bool g_newGameRows = true;
inline void MaskSerialized(std::vector<uint8_t>& v, int32_t type) {
    using namespace h3::ui::menu;
    LobbyMsg in;
    in.bytes = v;
    std::vector<std::pair<uint32_t, uint32_t>> undefined;
    LobbyMsg again;
    if (type == kRsNewMapHeaderInfo) {
        h3::map::MapHeader header;
        size_t pos = 0x14;
        if (h3::save::LoadMapHeaderAt(v.data(), v.size(), pos, header, 42) != 0) return;
        again = BuildNewMapHeaderInfoMsg(header, &undefined, nullptr);
        // The header's bytes no header read writes (the conditions' fields of other types, the slots' padding): the
        // game's header keeps what an earlier read left there on each side (the port's reader clears them). Their
        // positions in the message: where a copy with those bytes changed serializes differently.
        // (each byte alone: a byte the serialization reads as a count or a flag changes the layout; such bytes are
        // left as they are)
        if (again.bytes.size() == v.size())
            for (size_t off = 0; off < header.raw.size() && off < 0x2d0; ++off) {
                if (!e2etest::UndefinedHeaderByte(off)) continue;
                h3::map::MapHeader changed = header;
                changed.raw[off] ^= 0x5a;
                const LobbyMsg other = BuildNewMapHeaderInfoMsg(changed, nullptr, nullptr);
                if (other.bytes.size() != again.bytes.size()) continue;
                for (size_t i = 0; i < v.size(); ++i)
                    if (other.bytes[i] != again.bytes[i]) v[i] = 0;
            }
    } else {
        uint8_t flag = 0;
        int32_t number = 0;
        SelectionHeader row;
        size_t savedAt = 0;
        const int read = ReadGameHeaderInfoMsg(in, flag, number, row, &savedAt);
        if (std::getenv("H3_TRACE")) std::fprintf(stderr, "  row message: read %d, saved at %zu of %zu\n", read, savedAt, v.size());
        if (g_newGameRows) {
            // The map header's field the map file's read does not write but the serialization does: the loss
            // condition's m_heroId (+0x98, a word for the lose-hero condition; LossConditionStruct's constructor and
            // readLossCondition leave it: getHeader's row on the stack keeps what was there - a generated map's row
            // asked for by a peer). Cleared where a copy with it changed serializes differently (the header starts at
            // +0x19 here, at +0x14 in BuildNewMapHeaderInfoMsg's message).
            {
                h3::map::MapHeader header;
                size_t pos = 0x19;
                if (h3::save::LoadMapHeaderAt(v.data(), v.size(), pos, header, 42) == 0) {
                    const LobbyMsg base = BuildNewMapHeaderInfoMsg(header, nullptr, nullptr);
                    for (size_t off : {size_t(0x98), size_t(0x99)}) {
                        h3::map::MapHeader changed = header;
                        changed.raw[off] ^= 0x5a;
                        const LobbyMsg other = BuildNewMapHeaderInfoMsg(changed, nullptr, nullptr);
                        if (other.bytes.size() != base.bytes.size()) continue;
                        for (size_t i = 0x14; i < base.bytes.size() && i + 5 < v.size(); ++i)
                            if (other.bytes[i] != base.bytes[i]) v[i + 5] = 0;
                    }
                }
            }
            // A new game's row: its SavedGameHeader is the constructor's (the stack's content, and with it the
            // length): the message is compared up to the saved header's magic and version, without m_wasHuman.
            if (!savedAt || savedAt + 12 > v.size()) return;
            v.resize(savedAt + 12);
            std::memset(v.data() + 12, 0, 8);  // the size and its copy at +0x10
            std::memset(v.data() + savedAt - 8 - 0x12d - 0x3d - 156 - 0x20, 0, 0x20);
            return;
        }
        if (read != 0) return;
        again = BuildGameHeaderInfoMsg(flag, number, row, &undefined, nullptr);
    }
    if (again.bytes.size() != v.size()) return;
    for (const auto& u : undefined)
        for (uint32_t i = 0; i < u.second && u.first + i < v.size(); ++i) v[u.first + i] = 0;
}

// A message's bytes as a log line; the bytes the image leaves as its stack had them are cleared (the padding of
// CGameHeaderInfoInitMsg after its load flag).
inline std::string Line(const uint8_t* src, uint32_t size, uint32_t to) {
    std::vector<uint8_t> v(src, src + size);
    int32_t type = 0;
    if (size >= 12) std::memcpy(&type, src + 8, 4);
    if (type == 1023 || type == 1028) MaskSerialized(v, type);
    if (type == 1024 && size >= 0x1c) v[0x19] = v[0x1a] = v[0x1b] = 0;
    // CMapFileNameMsg: the padding after its flag and the name's last four bytes (strncpy of 0x3c into 0x40).
    if (type == 1029 && size >= 0x18) v[0x15] = v[0x16] = v[0x17] = 0;  // CMapHeaderRequestMsg's padding
    if (type == 1026 && size >= 0x1e4) v[0x1e1] = v[0x1e2] = v[0x1e3] = 0;  // CNewSetupInfoMsg's padding after the flag
    if (type == 1030 && size >= 0x5c) v[0x15] = v[0x16] = v[0x17] = v[0x58] = v[0x59] = v[0x5a] = v[0x5b] = 0;
    const uint8_t* m = v.data();
    std::string out = "to " + std::to_string(to) + ":";
    char b[4];
    for (size_t i = 0; i < v.size(); ++i) std::snprintf(b, sizeof b, "%02x", m[i]), out += b;
    return out;
}

// Our CDPlayHeroes in a session (the peer, or our lobby's).
struct OurDPlay {
    NullCom com;
    QuietHost host;
    RemoteSessionGame rg;
    std::unique_ptr<DPlayHeroes> dp;
    uint32_t id = 0;
    explicit OurDPlay(transport::Service& svc) {
        rg.playerDpid = [](int32_t) { return 0u; };
        dp = std::make_unique<DPlayHeroes>(com, rg, host);
        dp->dp_ = svc.NewDirectPlay();
        dp->lobby_ = svc.NewLobby();
        std::vector<uint8_t> a = Address("");
        dp->dp_->InitializeConnection(a.data(), 0);
    }
    ~OurDPlay() {
        for (NetMsg* m : dp->msgQueue_)
            if (m) DestroyMsg(m);
        dp->msgQueue_.clear();
        if (dp->dp_) dp->dp_->Close();
    }
    bool Host(const char* name, int32_t version) {
        char session[] = "Lobby";
        if (!dp->HostSession(session, 4, 8, nullptr)) return false;
        return Create(name, version);
    }
    bool Join(const char* name, int32_t version) {
        AutoArray<DPlaySession> sessions;
        if (!dp->EnumSessions(&sessions, 100, 0x42) || sessions.GetCount() == 0) return false;
        if (!dp->JoinSession(&sessions.Get(0)->guidInstance, nullptr)) return false;
        return Create(name, version);
    }
    // UI round 13: joined as a player made without player data.
    bool JoinWithoutData(const char* name) {
        AutoArray<DPlaySession> sessions;
        if (!dp->EnumSessions(&sessions, 100, 0x42) || sessions.GetCount() == 0) return false;
        if (!dp->JoinSession(&sessions.Get(0)->guidInstance, nullptr)) return false;
        char n[32];
        std::strncpy(n, name, sizeof n - 1);
        n[sizeof n - 1] = 0;
        id = dp->CreatePlayer(n, nullptr, 0, nullptr);
        rg.thisDpid = id;
        rg.remoteOn = 1;
        return id != 0;
    }
    bool Create(const char* name, int32_t version) {
        char n[32];
        std::strncpy(n, name, sizeof n - 1);
        n[sizeof n - 1] = 0;
        id = dp->CreatePlayer(n, &version, sizeof version, nullptr);
        rg.thisDpid = id;
        rg.remoteOn = 1;
        return id != 0;
    }
    // A raw message to the lobby's player (or to all: 0), stamped as a seat's. (UI round 14: a sender already written
    // into the message's dpidFrom is kept - a player's drop stamped as the lobby's own.)
    void Send(const std::vector<uint8_t>& bytes, uint32_t to, int32_t fromSeat) {
        std::vector<uint8_t> m = bytes;
        std::memcpy(m.data(), &fromSeat, 4);
        uint32_t preset = 0;
        if (m.size() >= 8) std::memcpy(&preset, m.data() + 4, 4);
        if (!preset) std::memcpy(m.data() + 4, &id, 4);
        dp->Send(m.data(), uint32_t(m.size()), id, to, 1);
    }
    // Everything received (the system messages skipped), uncompressed, as log lines.
    std::vector<std::string> Received() {
        std::vector<std::string> out;
        dp->PollRemote();
        while (NetMsg* m = dp->GetRemoteData(1, nullptr)) {
            out.push_back(Line(reinterpret_cast<const uint8_t*>(m), m->size, 0));
            DestroyMsg(m);
        }
        return out;
    }
};

// The image's CDPlayHeroes over the transport, as g_dPlay.
struct ImageDPlay {
    alignas(4) static inline uint8_t obj[0xf4];
    IDirectPlay4A* dp = nullptr;
    IDirectPlayLobby3A* lobby = nullptr;
    explicit ImageDPlay(transport::Service& svc) {
        std::memset(obj, 0, sizeof obj);
        ref::CallThis<void*>(kLobbyCtor, static_cast<void*>(obj));
        uistand::At<uint32_t>(uint32_t(uintptr_t(obj))) = kHeroesVt;
        dp = svc.NewDirectPlay();
        lobby = svc.NewLobby();
        uistand::At<uint32_t>(uint32_t(uintptr_t(obj)) + 0x2c) = uint32_t(uintptr_t(dp));
        uistand::At<uint32_t>(uint32_t(uintptr_t(obj)) + 0x58) = uint32_t(uintptr_t(lobby));
        std::vector<uint8_t> a = Address("");
        dp->InitializeConnection(a.data(), 0);
    }
    ~ImageDPlay() {
        // The queue's messages freed (the deque's blocks are left: a few bytes a case).
        const uint32_t* d = reinterpret_cast<const uint32_t*>(obj + 0x68);
        uint32_t cur = d[3], end = d[2], node = d[4];
        const uint32_t blockBytes = d[2] - d[1];
        for (uint32_t i = 0; i < d[11]; ++i) {
            if (cur == end) {
                node += 4;
                cur = uistand::At<uint32_t>(node);
                end = cur + blockBytes;
            }
            if (const uint32_t m = uistand::At<uint32_t>(cur)) ref::CallCdecl<void>(kImageDelete, m);
            cur += 4;
        }
        if (const uint32_t buf = uistand::At<uint32_t>(uint32_t(uintptr_t(obj)) + 0x60)) ref::CallCdecl<void>(kImageDelete, buf);
        dp->Close();
        dp->Release();
        lobby->Release();
    }
    bool Host(const char* name, int32_t version) {
        char session[] = "Lobby";
        if (!ref::CallThis<uint8_t>(kHostSession, static_cast<void*>(obj), session, 4u, 8u, static_cast<char*>(nullptr)))
            return false;
        return Create(name, version);
    }
    bool Join(const char* name, int32_t version) {
        // The session found through the transport (the image's enumSessions needs its CAutoArray): ours enumerates.
        struct Found {
            GUID guid{};
            int n = 0;
        } f;
        auto cb = [](const DpSessionDesc2* desc, uint32_t*, uint32_t flags, void* ctx) -> int {
            if (flags & 1) return 0;
            auto* p = static_cast<Found*>(ctx);
            p->guid = desc->guidInstance;
            ++p->n;
            return 1;
        };
        dp->EnumSessions(nullptr, 100, cb, &f, 0x42);
        if (f.n == 0) return false;
        if (!ref::CallThis<uint8_t>(kJoinSession, static_cast<void*>(obj), &f.guid, static_cast<char*>(nullptr))) return false;
        return Create(name, version);
    }
    uint32_t id = 0;
    bool Create(const char* name, int32_t version) {
        static int32_t data;
        data = version;
        char n[32];
        std::strncpy(n, name, sizeof n - 1);
        n[sizeof n - 1] = 0;
        id = ref::CallThis<uint32_t>(kCreatePlayer, static_cast<void*>(obj), n, static_cast<void*>(&data), 4u,
                                     static_cast<void*>(nullptr));
        return id != 0;
    }
    void Poll() { ref::CallThis<uint8_t>(kPollRemote, static_cast<void*>(obj)); }
};

// Our lobby's session (LobbyNetHost over our CDPlayHeroes); the game's calls recorded into `calls`.
class OurLobbyNet : public h3::ui::menu::LobbyNetHost {
public:
    OurLobbyNet(OurDPlay& d, std::vector<std::string>& calls) : d_(d), calls_(calls) {}
    bool DPlayIsHost() override { return d_.dp->IsHost(); }
    bool HasDPlay() override { return true; }
    void SetNetMsgHandler(bool) override {}
    int Transmit(h3::ui::menu::LobbyMsg& msg, uint32_t dpid, bool compress, bool guaranteed) override {
        if (localGamePos) d_.rg.localGamePos = *localGamePos;  // the sender's seat (g_localGamePos) stamped on it
        return d_.dp->TransmitRemoteDataDpid(reinterpret_cast<NetMsg*>(msg.bytes.data()), dpid, compress, guaranteed) ? 1 : 0;
    }
    h3::ui::menu::LobbyMsg GetRemoteData(bool remove, uint8_t* wasCompressed) override {
        h3::ui::menu::LobbyMsg out;
        NetMsg* m = d_.dp->GetRemoteData(remove ? 1 : 0, wasCompressed);
        if (remove) ++g_ourPasses;
        if (m && std::getenv("H3_TRACE")) std::fprintf(stderr, "  our pass %d remove %d: %d\n", g_ourPasses, int(remove), m->subType);
        if (!m) return out;
        out.bytes.assign(reinterpret_cast<uint8_t*>(m), reinterpret_cast<uint8_t*>(m) + m->size);
        if (remove || (wasCompressed && *wasCompressed)) DestroyMsg(m);
        return out;
    }
    std::vector<std::pair<uint32_t, std::string>> PlayersWithData() override {
        std::vector<std::pair<uint32_t, std::string>> out;
        AutoArray<DPlayPlayer> players;
        d_.dp->EnumPlayers(&players, nullptr, 0);
        for (uint32_t i = 0; i < players.GetCount(); ++i) {
            DPlayPlayer* p = players.Get(i);
            uint32_t size = 0;
            void* data = d_.dp->GetPlayerData(p->dpid, &size, 0);
            if (!data) continue;
            ::operator delete(data);
            out.push_back({p->dpid, p->name});
        }
        return out;
    }
    void CloseSessionToJoins() override {
        if (DpSessionDesc2* d = d_.dp->GetCurrSession()) {
            d->flags |= 0x21;
            d_.dp->UpdateSessionDesc(d);
            ::operator delete(d);
        }
    }
    uint32_t Time() override { return uistand::ClockTime(); }  // the image's GameTime::get reads the stand's clock
    bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) override {
        calls_.push_back("receiveSaveGame " + std::to_string(fileSize) + " " + std::to_string(crc) + " " +
                         std::to_string(from) + " " + std::to_string(inGame) + " " + std::to_string(isDiff));
        return receiveResult;
    }
    bool TransmitSaveGame(int32_t toWho, int32_t dead, bool inGame, bool makeOrig) override {
        calls_.push_back("transmitSaveGame " + std::to_string(toWho) + " " + std::to_string(dead) + " " +
                         std::to_string(inGame) + " " + std::to_string(makeOrig));
        return transmitResult;
    }
    bool transmitResult = true;  // UI round 11: the game's transfer failing (beginNewGame / beginSavedGame's false)
    // game::loadGame(g_config.m_rcFile, 0, 1) and saveGame("orig.dat") as the image's recorders write them.
    void LoadReceivedGame() override {
        calls_.push_back(std::string("loadGame ") + reinterpret_cast<const char*>(uintptr_t(0x698758 + 0x98)));
        calls_.push_back("saveGame orig.dat");
    }
    // t_complex_net_message::send's message as written (before transmitRemoteData stamps the sender).
    int TransmitToSeat(h3::ui::menu::LobbyMsg& msg, int32_t toWho, bool compress, bool guaranteed) override {
        std::vector<uint8_t> v = msg.bytes;
        std::memset(v.data(), 0, 8);
        calls_.push_back("complexSend " + std::to_string(toWho) + " " + std::to_string(compress) + " " +
                         std::to_string(guaranteed) + " " + Line(v.data(), uint32_t(v.size()), 0));
        return 1;
    }
    void ShutDown() override { calls_.push_back("shutDown"); }
    void RemoteCleanup() override { calls_.push_back("remoteCleanup"); }
    // getGameVersion reads the running exe's product version: the test exe has none, so the image's is empty unless
    // the case writes one into the image's window after its constructor (m_gameVersion +0x1874) and here.
    const char* GameVersion() override { return gameVersion.c_str(); }
    std::string gameVersion;
    bool receiveResult = false;
    bool NoCdRom() override { return noCdRom; }  // g_noCdRom as the case sets the image's
    bool noCdRom = false;
    const int32_t* localGamePos = nullptr;

private:
    OurDPlay& d_;
    std::vector<std::string>& calls_;
};

// --- the image's game calls during a network lobby (recorded into g_refCalls) ---

inline std::vector<std::string>* g_refCalls = nullptr;
inline void RefCall(const std::string& c) {
    if (g_refCalls) g_refCalls->push_back(c);
}
constexpr uint32_t kGamePollRemote = 0x5546b0, kTransmitSaveGame = 0x4cafd0, kReceiveSaveGame = 0x4cbd40,
                   kSaveGame = 0x4beea0, kLoadGame = 0x4bf330, kComplexSend = 0x512d40, kShutDown = 0x4f3690, kChatMan = 0x69d7b0,
                   kSetMaxLines = 0x5540d0, kMemorySample = 0x59a210, kGetSampleInfo = 0x59a030;
inline void __cdecl NoPoll() {}
// getRemoteData(remove, wasCompressed) (fastcall): g_dPlay's, counted for the traces.
inline uint32_t __fastcall TraceGetRemoteData(uint32_t remove, uint8_t* wasCompressed) {
    const uint32_t dp = uistand::At<uint32_t>(kDPlay);
    if (!dp) return 0;
    const uint32_t m = ref::CallThis<uint32_t>(kGetRemoteData, reinterpret_cast<void*>(uintptr_t(dp)), remove & 0xff, wasCompressed);
    if (remove & 0xff) ++g_imagePasses;
    if (m && std::getenv("H3_TRACE")) {
        int32_t t;
        std::memcpy(&t, reinterpret_cast<const uint8_t*>(uintptr_t(m)) + 8, 4);
        std::fprintf(stderr, "  image pass %d remove %d: %d\n", g_imagePasses, int(remove & 0xff), t);
    }
    return m;
}
// UI round 11: the transfer's result (0: failed - beginNewGame / beginSavedGame return false).
inline int g_transmitResult = 1;
inline int __fastcall RecTransmitSave(void*, void*, int toWho, int dead, int inGame, int makeOrig) {
    RefCall("transmitSaveGame " + std::to_string(toWho) + " " + std::to_string(dead) + " " + std::to_string(inGame & 0xff) +
            " " + std::to_string(makeOrig & 0xff));
    return g_transmitResult;
}
inline int g_receiveResult = 0;
inline int __fastcall RecReceiveSave(void*, void*, int fileSize, int crc, int from, int inGame, int isDiff) {
    RefCall("receiveSaveGame " + std::to_string(fileSize) + " " + std::to_string(crc) + " " + std::to_string(from) + " " +
            std::to_string(inGame & 0xff) + " " + std::to_string(isDiff & 0xff));
    return g_receiveResult;
}
// game::loadGame GOG 0x4bf330 (thiscall: the file, isOrigData, isQuickLoad): the received game is not loaded here.
inline int __fastcall RecLoadGame(void*, void*, const char* file, int, int) {
    RefCall(std::string("loadGame ") + (file ? file : ""));
    return 1;
}
inline int __fastcall RecSaveGame(void*, void*, const char* name, int, int, int, int) {
    RefCall(std::string("saveGame ") + (name ? name : ""));
    return 1;
}
// A TAbstractFile of ours for the image's writers (vtable: the destructor, read, write).
struct CaptureFile {
    virtual void* Destroy(unsigned) { return this; }
    virtual int Read(void*, int) { return -1; }
    virtual int Write(const void* data, int size) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), p, p + size);
        return size;
    }
    std::vector<uint8_t> bytes;
};
// t_complex_net_message::send(toWho, compress, guaranteed) (thiscall): beginNewGame's CNewMapHeaderInfoMsg. The
// message as send writes it (the CNetMsg, then the object's own write - vtable slot 1 - and the size).
inline int __fastcall RecComplexSend(void* self, void*, int toWho, int compress, int guaranteed) {
    CaptureFile f;
    f.Write(static_cast<uint8_t*>(self) + 4, 0x14);
    uint32_t vt, write;
    std::memcpy(&vt, self, 4);
    std::memcpy(&write, reinterpret_cast<const void*>(uintptr_t(vt + 4)), 4);
    ref::CallThis<uint8_t>(write, self, static_cast<void*>(&f));
    const uint32_t size = uint32_t(f.bytes.size());
    std::memcpy(f.bytes.data() + 12, &size, 4);
    std::memset(f.bytes.data(), 0, 8);
    RefCall("complexSend " + std::to_string(toWho) + " " + std::to_string(compress & 0xff) + " " +
            std::to_string(guaranteed & 0xff) + " " + Line(f.bytes.data(), size, 0));
    return 1;
}
inline void __fastcall RecShutDown(const char*) { RefCall("shutDown"); }
inline uint32_t __fastcall NoSample(void*, void*, int) { return 0; }
inline int __fastcall NoSampleInfo(void*, void*, int, int) { return 0; }

// The image's patches of a network lobby case (undone by the stand) and its chat manager cleared to an empty
// 20-line one (setMaxLines on a cleared object, as the constructor leaves it).
template <class Stand>
void ArmImage(Stand& st) {
    st.Patch(kGamePollRemote, uistand::Jump(kGamePollRemote, reinterpret_cast<const void*>(&NoPoll)));
    st.Patch(0x554400, uistand::Jump(0x554400, reinterpret_cast<const void*>(&TraceGetRemoteData)));
    st.Patch(kTransmitSaveGame, uistand::Jump(kTransmitSaveGame, reinterpret_cast<const void*>(&RecTransmitSave)));
    st.Patch(kReceiveSaveGame, uistand::Jump(kReceiveSaveGame, reinterpret_cast<const void*>(&RecReceiveSave)));
    st.Patch(kSaveGame, uistand::Jump(kSaveGame, reinterpret_cast<const void*>(&RecSaveGame)));
    st.Patch(kLoadGame, uistand::Jump(kLoadGame, reinterpret_cast<const void*>(&RecLoadGame)));
    st.Patch(kComplexSend, uistand::Jump(kComplexSend, reinterpret_cast<const void*>(&RecComplexSend)));
    st.Patch(kShutDown, uistand::Jump(kShutDown, reinterpret_cast<const void*>(&RecShutDown)));
    st.Patch(kMemorySample, uistand::Jump(kMemorySample, reinterpret_cast<const void*>(&NoSample)));
    st.Patch(kGetSampleInfo, uistand::Jump(kGetSampleInfo, reinterpret_cast<const void*>(&NoSampleInfo)));
}
inline void ClearImageChat() {
    alignas(4) static uint8_t mgr[0x48];
    std::memset(mgr, 0, sizeof mgr);
    const int lines = 20, minus1 = -1;
    std::memcpy(mgr + 0x1c, &lines, 4);
    std::memcpy(mgr + 0x20, &minus1, 4);
    mgr[0x14] = 1;
    ref::CallThis<void>(kSetMaxLines, static_cast<void*>(mgr), lines);
    void* a;
    std::memcpy(&a, mgr, 4);
    std::memset(a, 0, 20 * 0x88);
    std::memcpy(&a, mgr + 0xc, 4);
    std::memset(a, 0, 20 * 127);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kChatMan)), mgr, sizeof mgr);
}

}  // namespace lnetstand
