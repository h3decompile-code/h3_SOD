// Our own DirectPlay service (host code): see transport.h.
#include "h3/net/transport.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>
#include <thread>

namespace h3::net::transport {

namespace {

// --- the wire ---

enum Op : uint8_t {
    kOpEnum = 1, kOpJoin, kOpCreatePlayer, kOpDestroyPlayer, kOpSend, kOpGetDesc, kOpSetDesc, kOpEnumPlayers,
    kOpGetName, kOpSetName, kOpGetData, kOpSetData, kOpCreateGroup, kOpDestroyGroup, kOpAddToGroup, kOpDelFromGroup,
    kOpEnumGroups, kOpGetAddress, kOpClose, kOpChat,
    kOpReply = 100, kOpDeliver = 101
};

// DirectPlay constants.
constexpr uint32_t kSessionMigrateHost = 0x4, kSessionNewPlayersDisabled = 0x1, kSessionJoinDisabled = 0x20,
                   kSessionPasswordRequired = 0x400;
constexpr uint32_t kOpenJoin = 1, kOpenCreate = 2;
constexpr uint32_t kEnumAvailable = 1, kEnumAll = 2, kEnumPasswordRequired = 0x40;
constexpr uint32_t kReceiveToPlayer = 2, kReceiveFromPlayer = 4, kReceivePeek = 8;
constexpr uint32_t kPlayerTypePlayer = 1, kPlayerTypeGroup = 0;
constexpr uint32_t kEnumPlayersLocal = 0x8, kEnumPlayersRemote = 0x2;
constexpr uint32_t kTimedOut = 1;  // DPESC_TIMEDOUT
constexpr uint32_t kMagic = 0x414e3348;  // "H3NA": our compound address

struct W {
    Bytes b;
    W& U8(uint8_t v) { return b.push_back(v), *this; }
    W& U32(uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
        return *this;
    }
    W& Raw(const void* p, size_t n) {
        const auto* q = static_cast<const uint8_t*>(p);
        b.insert(b.end(), q, q + n);
        return *this;
    }
    W& Blob(const void* p, size_t n) { return U32(uint32_t(n)), Raw(p, n); }
    W& Blob(const Bytes& v) { return Blob(v.data(), v.size()); }
    W& Str(const std::string& s) { return Blob(s.data(), s.size()); }
    W& Guid(const GUID& g) { return Raw(&g, sizeof g); }
};

struct R {
    const uint8_t* p;
    size_t n, i = 0;
    bool ok = true;
    R(const uint8_t* data, size_t size) : p(data), n(size) {}
    explicit R(const Bytes& v) : p(v.data()), n(v.size()) {}
    bool Has(size_t k) {
        if (n - i < k || i > n) ok = false;
        return ok;
    }
    uint8_t U8() { return Has(1) ? p[i++] : 0; }
    uint32_t U32() {
        if (!Has(4)) return 0;
        uint32_t v = uint32_t(p[i]) | uint32_t(p[i + 1]) << 8 | uint32_t(p[i + 2]) << 16 | uint32_t(p[i + 3]) << 24;
        i += 4;
        return v;
    }
    Bytes Blob() {
        const uint32_t k = U32();
        if (!Has(k)) return {};
        Bytes v(p + i, p + i + k);
        i += k;
        return v;
    }
    std::string Str() {
        Bytes v = Blob();
        return std::string(v.begin(), v.end());
    }
    GUID Guid() {
        GUID g{};
        if (Has(sizeof g)) std::memcpy(&g, p + i, sizeof g), i += sizeof g;
        return g;
    }
};

void PutInfo(W& w, const SessionInfo& s, bool withPassword) {
    w.U32(s.flags).Guid(s.instance).Guid(s.application).U32(s.maxPlayers).U32(s.currentPlayers).Str(s.name);
    w.Str(withPassword ? s.password : std::string());
    for (uint32_t u : s.user) w.U32(u);
}
SessionInfo GetInfo(R& r) {
    SessionInfo s;
    s.flags = r.U32();
    s.instance = r.Guid();
    s.application = r.Guid();
    s.maxPlayers = r.U32();
    s.currentPlayers = r.U32();
    s.name = r.Str();
    s.password = r.Str();
    for (uint32_t& u : s.user) u = r.U32();
    return s;
}

bool GuidNull(const GUID& g) { return std::memcmp(&g, &kGuidNull, sizeof g) == 0; }
bool GuidEq(const GUID& a, const GUID& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

GUID NewGuid() {
    static std::mutex mu;
    static std::mt19937_64 rng{uint64_t(std::random_device{}()) << 32 ^ uint64_t(GetTickCount())};
    std::lock_guard<std::mutex> lock(mu);
    GUID g;
    const uint64_t a = rng(), b = rng();
    std::memcpy(&g, &a, 8);
    std::memcpy(reinterpret_cast<uint8_t*>(&g) + 8, &b, 8);
    return g;
}

// --- in-process pipes ---

class LocalPipe : public Pipe {
public:
    std::weak_ptr<LocalPipe> peer;
    std::mutex mu;  // serializes this pipe's deliveries (frames stay in order)
    bool closed = false;
    bool Send(const Bytes& frame) override {
        std::shared_ptr<LocalPipe> p = peer.lock();
        if (!p || closed) return false;
        {
            std::lock_guard<std::mutex> lock(p->mu);
            if (p->closed) return false;
        }
        if (p->onFrame) p->onFrame(Bytes(frame));
        return true;
    }
    void Close() override {
        {
            std::lock_guard<std::mutex> lock(mu);
            if (closed) return;
            closed = true;
        }
        std::shared_ptr<LocalPipe> p = peer.lock();
        if (p) {
            bool tell = false;
            {
                std::lock_guard<std::mutex> lock(p->mu);
                tell = !p->closed;
                p->closed = true;
            }
            if (tell && p->onClose) p->onClose();
        }
    }
    std::string PeerAddress() const override { return "127.0.0.1"; }
};

// --- TCP pipes ---

bool WinsockUp() {
    static const bool ok = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    return ok;
}

class TcpPipe : public Pipe, public std::enable_shared_from_this<TcpPipe> {
public:
    TcpPipe(SOCKET s, std::string peer) : sock_(s), peer_(std::move(peer)) {
        const BOOL one = TRUE;
        setsockopt(sock_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
    }
    // The socket is freed only here: the reading thread holds the pipe, and a socket freed under it could be a new
    // connection's by its next recv, whose data it would take.
    ~TcpPipe() override {
        Close();
        ::closesocket(sock_);
    }
    void Start() override {
        std::shared_ptr<TcpPipe> self = shared_from_this();
        std::thread([self] { self->ReadLoop(); }).detach();
    }
    bool Send(const Bytes& frame) override {
        std::lock_guard<std::mutex> lock(sendMu_);
        if (closed_) return false;
        W w;
        w.U32(uint32_t(frame.size())).Raw(frame.data(), frame.size());
        size_t off = 0;
        while (off < w.b.size()) {
            const int k = ::send(sock_, reinterpret_cast<const char*>(w.b.data() + off), int(w.b.size() - off), 0);
            if (k <= 0) return false;
            off += size_t(k);
        }
        return true;
    }
    void Close() override {
        bool expected = false;
        if (!closing_.compare_exchange_strong(expected, true)) return;
        {
            std::lock_guard<std::mutex> lock(sendMu_);
            closed_ = true;
        }
        ::shutdown(sock_, SD_BOTH);  // both ends' reads return
    }
    std::string PeerAddress() const override { return peer_; }

private:
    bool ReadAll(uint8_t* p, size_t n) {
        while (n) {
            const int k = ::recv(sock_, reinterpret_cast<char*>(p), int(n), 0);
            if (k <= 0) return false;
            p += k;
            n -= size_t(k);
        }
        return true;
    }
    void ReadLoop() {
        for (;;) {
            uint8_t head[4];
            if (!ReadAll(head, 4)) break;
            const uint32_t size = uint32_t(head[0]) | uint32_t(head[1]) << 8 | uint32_t(head[2]) << 16 |
                                  uint32_t(head[3]) << 24;
            if (size > (64u << 20)) break;
            Bytes frame(size);
            if (size && !ReadAll(frame.data(), size)) break;
            if (onFrame) onFrame(std::move(frame));
        }
        const bool wasClosing = closing_.load();
        Close();
        if (onClose && !reported_.exchange(true)) {
            (void)wasClosing;
            onClose();
        }
    }
    SOCKET sock_;
    std::string peer_;
    std::mutex sendMu_;
    bool closed_ = false;
    std::atomic<bool> closing_{false}, reported_{false};
};

std::string PeerOf(const sockaddr_in& a) {
    char b[64] = {};
    inet_ntop(AF_INET, &a.sin_addr, b, sizeof b);
    return b;
}

std::string EnvOr(const char* name, const char* fallback) {
    char buf[256];
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof buf);
    return n && n < sizeof buf ? std::string(buf, n) : std::string(fallback);
}

}  // namespace

std::pair<std::shared_ptr<Pipe>, std::shared_ptr<Pipe>> MakeLocalPipePair() {
    auto a = std::make_shared<LocalPipe>(), b = std::make_shared<LocalPipe>();
    a->peer = b;
    b->peer = a;
    return {a, b};
}

// --- the session server ---

class SessionServer : public std::enable_shared_from_this<SessionServer> {
public:
    SessionServer(const SessionInfo& info, bool hostOwnsServer) : info_(info), hostOwnsServer_(hostOwnsServer) {
        (void)info;  // the ids are the same in every session (a session is one game; the tests compare two)
    }
    std::function<void()> onDead;

    void Attach(const std::shared_ptr<Pipe>& pipe, bool host) {
        int id;
        {
            std::lock_guard<std::recursive_mutex> lock(mu_);
            id = nextConn_++;
            Conn& c = conns_[id];
            c.pipe = pipe;
            c.address = pipe->PeerAddress();
            if (host) c.joined = c.host = true;
        }
        std::weak_ptr<SessionServer> self = shared_from_this();
        pipe->onFrame = [self, id](Bytes&& f) {
            if (auto s = self.lock()) s->OnFrame(id, std::move(f));
        };
        pipe->onClose = [self, id] {
            if (auto s = self.lock()) s->OnClose(id);
        };
        pipe->Start();
    }
    bool Alive() {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        return alive_;
    }
    void Shutdown() {
        std::vector<std::shared_ptr<Pipe>> pipes;
        std::function<void()> dead;
        {
            std::lock_guard<std::recursive_mutex> lock(mu_);
            if (!alive_) return;
            alive_ = false;
            for (auto& [id, c] : conns_) pipes.push_back(c.pipe);
            conns_.clear();
            players_.clear();
            dead = onDead;
        }
        for (auto& p : pipes) p->Close();
        if (dead) dead();
    }

private:
    struct Conn {
        std::shared_ptr<Pipe> pipe;
        std::string address;
        bool joined = false, host = false;
    };
    struct Entity {  // a player or a group
        uint32_t id = 0;
        int conn = 0;
        bool group = false;
        uint32_t parent = 0, flags = 0;
        std::string shortName, longName;
        Bytes data;
        std::vector<uint32_t> members;
    };

    uint32_t PlayerCount() const {
        uint32_t n = 0;
        for (auto& [id, e] : players_) n += e.group ? 0 : 1;
        return n;
    }
    void Push(int conn, const Bytes& frame) {
        auto it = conns_.find(conn);
        if (it != conns_.end()) it->second.pipe->Send(frame);
    }
    void Reply(int conn, uint32_t req, HResult hr, const Bytes& payload = {}) {
        W w;
        w.U8(kOpReply).U32(req).U32(uint32_t(hr)).Raw(payload.data(), payload.size());
        Push(conn, w.b);
    }
    // A system message to the players of the joined connections (except one connection), each addressed to its player.
    void System(uint32_t type, const Entity* e, int exceptConn, uint32_t onlyTo = 0) {
        for (auto& [pid, p] : players_) {
            if (p.group || p.conn == exceptConn) continue;
            if (onlyTo && pid != onlyTo) continue;
            W w;
            w.U8(kOpDeliver).U8(1).U32(0).U32(pid).U32(type);
            if (e) {
                w.U32(e->group ? kPlayerTypeGroup : kPlayerTypePlayer).U32(e->id).U32(PlayerCount()).U32(e->parent);
                w.U32(e->flags).Str(e->shortName).Str(e->longName).Blob(e->data);
            } else {
                w.U32(0).U32(0).U32(PlayerCount()).U32(0).U32(0).Str("").Str("").Blob(Bytes());
            }
            Push(p.conn, w.b);
        }
    }
    void DeliverData(uint32_t from, uint32_t to, const Bytes& data) {
        auto it = players_.find(to);
        if (it == players_.end()) return;
        W w;
        w.U8(kOpDeliver).U8(0).U32(from).U32(to).Blob(data);
        Push(it->second.conn, w.b);
    }
    std::vector<uint32_t> Recipients(uint32_t from, uint32_t to, HResult& hr) {
        std::vector<uint32_t> out;
        hr = kDpOk;
        if (to == 0) {
            for (auto& [pid, p] : players_)
                if (!p.group && pid != from) out.push_back(pid);
            return out;
        }
        auto it = players_.find(to);
        if (it == players_.end()) {
            hr = kErrInvalidPlayer;
            return out;
        }
        if (!it->second.group) return {to};
        for (uint32_t m : it->second.members)
            if (m != from) out.push_back(m);
        return out;
    }
    void RemoveEntity(uint32_t id, int exceptConn) {
        auto it = players_.find(id);
        if (it == players_.end()) return;
        Entity e = it->second;
        players_.erase(it);
        for (auto& [gid, g] : players_)
            g.members.erase(std::remove(g.members.begin(), g.members.end(), id), g.members.end());
        System(kDpSysDestroyPlayerOrGroup, &e, exceptConn);
    }

    void OnFrame(int conn, Bytes&& f) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        if (!alive_ || conns_.find(conn) == conns_.end()) return;
        R r(f);
        const uint8_t op = r.U8();
        const uint32_t req = r.U32();
        Conn& c = conns_[conn];
        if (op == kOpEnum) {
            W w;
            SessionInfo s = info_;
            s.currentPlayers = PlayerCount();
            if (!s.password.empty()) s.flags |= kSessionPasswordRequired;
            PutInfo(w, s, false);
            return Reply(conn, req, kDpOk, w.b);
        }
        if (op == kOpJoin) {
            const std::string password = r.Str();
            if (info_.flags & (kSessionJoinDisabled | kSessionNewPlayersDisabled)) return Reply(conn, req, kErrNoNewPlayers);
            if (info_.maxPlayers && PlayerCount() >= info_.maxPlayers) return Reply(conn, req, kErrNoNewPlayers);
            if (!info_.password.empty() && password != info_.password) return Reply(conn, req, kErrInvalidPassword);
            c.joined = true;
            return Reply(conn, req, kDpOk);
        }
        if (!c.joined) return Reply(conn, req, kErrNoConnection);
        switch (op) {
        case kOpCreatePlayer:
        case kOpCreateGroup: {
            Entity e;
            e.group = op == kOpCreateGroup;
            e.parent = r.U32();
            e.flags = r.U32();
            e.shortName = r.Str();
            e.longName = r.Str();
            e.data = r.Blob();
            if (!e.group && info_.maxPlayers && PlayerCount() >= info_.maxPlayers) return Reply(conn, req, kErrNoNewPlayers);
            e.id = nextId_;
            nextId_ += 0x13;
            e.conn = conn;
            players_[e.id] = e;
            Reply(conn, req, kDpOk, W().U32(e.id).b);
            return System(kDpSysCreatePlayerOrGroup, &players_[e.id], conn);
        }
        case kOpDestroyPlayer:
        case kOpDestroyGroup: {
            const uint32_t id = r.U32();
            auto it = players_.find(id);
            if (it == players_.end() || it->second.group != (op == kOpDestroyGroup))
                return Reply(conn, req, op == kOpDestroyGroup ? kErrInvalidGroup : kErrInvalidPlayer);
            Reply(conn, req, kDpOk);
            return RemoveEntity(id, conn);
        }
        case kOpSend: {
            const uint32_t from = r.U32(), to = r.U32();
            Bytes data = r.Blob();
            auto it = players_.find(from);
            if (it == players_.end() || it->second.conn != conn) return Reply(conn, req, kErrInvalidPlayer);
            HResult hr;
            std::vector<uint32_t> list = Recipients(from, to, hr);
            Reply(conn, req, hr);
            for (uint32_t t : list) DeliverData(from, t, data);
            return;
        }
        case kOpChat: {
            const uint32_t from = r.U32(), to = r.U32();
            const std::string text = r.Str();
            HResult hr;
            std::vector<uint32_t> list = Recipients(from, to, hr);
            Reply(conn, req, hr);
            for (uint32_t t : list) {
                auto it = players_.find(t);
                if (it == players_.end()) continue;
                W w;
                w.U8(kOpDeliver).U8(2).U32(0).U32(t).U32(from).U32(to).Str(text);
                Push(it->second.conn, w.b);
            }
            return;
        }
        case kOpGetDesc: {
            W w;
            SessionInfo s = info_;
            s.currentPlayers = PlayerCount();
            PutInfo(w, s, true);
            return Reply(conn, req, kDpOk, w.b);
        }
        case kOpSetDesc: {
            if (!c.host) return Reply(conn, req, DpErr(10));
            SessionInfo s = GetInfo(r);
            info_.flags = s.flags;
            info_.maxPlayers = s.maxPlayers;
            info_.name = s.name;
            info_.password = s.password;
            std::memcpy(info_.user, s.user, sizeof info_.user);
            return Reply(conn, req, kDpOk);
        }
        case kOpEnumPlayers:
        case kOpEnumGroups: {
            const uint32_t group = r.U32();
            std::vector<uint32_t> ids;
            if (op == kOpEnumPlayers && group) {
                auto it = players_.find(group);
                if (it == players_.end() || !it->second.group) return Reply(conn, req, kErrInvalidGroup);
                ids = it->second.members;
            } else {
                for (auto& [pid, p] : players_)
                    if (p.group == (op == kOpEnumGroups) && (op == kOpEnumPlayers || p.parent == group)) ids.push_back(pid);
            }
            W w;
            w.U32(uint32_t(ids.size()));
            for (uint32_t id : ids) {
                const Entity& e = players_[id];
                w.U32(e.id).U32(e.conn == conn ? 1 : 0).U32(e.flags).Str(e.shortName).Str(e.longName);
            }
            return Reply(conn, req, kDpOk, w.b);
        }
        case kOpGetName:
        case kOpGetData:
        case kOpGetAddress: {
            const uint32_t id = r.U32();
            auto it = players_.find(id);
            if (it == players_.end()) return Reply(conn, req, kErrInvalidPlayer);
            W w;
            if (op == kOpGetName) w.Str(it->second.shortName).Str(it->second.longName);
            else if (op == kOpGetData) w.Blob(it->second.data);
            else w.Str(conns_[it->second.conn].address);
            return Reply(conn, req, kDpOk, w.b);
        }
        case kOpSetName:
        case kOpSetData: {
            const uint32_t id = r.U32();
            auto it = players_.find(id);
            if (it == players_.end()) return Reply(conn, req, kErrInvalidPlayer);
            if (op == kOpSetName) {
                it->second.shortName = r.Str();
                it->second.longName = r.Str();
            } else {
                it->second.data = r.Blob();
            }
            return Reply(conn, req, kDpOk);
        }
        case kOpAddToGroup:
        case kOpDelFromGroup: {
            const uint32_t group = r.U32(), player = r.U32();
            auto g = players_.find(group);
            if (g == players_.end() || !g->second.group) return Reply(conn, req, kErrInvalidGroup);
            if (players_.find(player) == players_.end()) return Reply(conn, req, kErrInvalidPlayer);
            auto& m = g->second.members;
            m.erase(std::remove(m.begin(), m.end(), player), m.end());
            if (op == kOpAddToGroup) m.push_back(player);
            return Reply(conn, req, kDpOk);
        }
        case kOpClose:
            Reply(conn, req, kDpOk);
            return Drop(conn);
        default: return Reply(conn, req, kErrUnsupported);
        }
    }

    void OnClose(int conn) {
        std::lock_guard<std::recursive_mutex> lock(mu_);
        Drop(conn);
    }
    // A connection gone: its players destroyed for the others; a host's leave migrates the host or ends the session.
    void Drop(int conn) {
        if (!alive_) return;
        auto it = conns_.find(conn);
        if (it == conns_.end()) return;
        const bool wasHost = it->second.host, wasJoined = it->second.joined;
        std::shared_ptr<Pipe> pipe = it->second.pipe;
        conns_.erase(it);
        if (wasJoined) {
            std::vector<uint32_t> ids;
            for (auto& [pid, p] : players_)
                if (p.conn == conn) ids.push_back(pid);
            for (uint32_t id : ids) RemoveEntity(id, conn);
        }
        if (wasHost) {
            int next = 0;
            uint32_t lowest = 0xffffffffu;
            if ((info_.flags & kSessionMigrateHost) && !hostOwnsServer_)
                for (auto& [pid, p] : players_)
                    if (!p.group && pid < lowest) lowest = pid, next = p.conn;
            if (!next) return Shutdown();
            conns_[next].host = true;
            for (auto& [pid, p] : players_)
                if (!p.group && p.conn == next) System(kDpSysHost, nullptr, 0, pid);
        }
        bool anyJoined = false;
        for (auto& [id, c] : conns_) anyJoined |= c.joined;
        if (wasJoined && !anyJoined) Shutdown();
    }

    std::recursive_mutex mu_;
    SessionInfo info_;
    bool hostOwnsServer_;
    std::map<int, Conn> conns_;
    std::map<uint32_t, Entity> players_;
    uint32_t nextId_ = 0x1a01;
    int nextConn_ = 1;
    bool alive_ = true;
};

// --- the fabrics ---

LocalNetwork::LocalNetwork() = default;
LocalNetwork::~LocalNetwork() {
    std::vector<std::shared_ptr<SessionServer>> servers;
    {
        std::lock_guard<std::mutex> lock(mu_);
        servers.swap(servers_);
    }
    for (auto& s : servers) s->Shutdown();
}

std::vector<std::shared_ptr<Pipe>> LocalNetwork::Connect(const std::string&, uint32_t) {
    std::vector<std::shared_ptr<SessionServer>> live;
    {
        std::lock_guard<std::mutex> lock(mu_);
        servers_.erase(std::remove_if(servers_.begin(), servers_.end(), [](auto& s) { return !s->Alive(); }),
                       servers_.end());
        live = servers_;
    }
    std::vector<std::shared_ptr<Pipe>> out;
    for (auto& s : live) {
        auto [mine, theirs] = MakeLocalPipePair();
        s->Attach(theirs, false);
        out.push_back(mine);
    }
    return out;
}

std::shared_ptr<Pipe> LocalNetwork::Host(SessionInfo& info) {
    info.instance = NewGuid();
    auto server = std::make_shared<SessionServer>(info, false);
    auto [mine, theirs] = MakeLocalPipePair();
    server->Attach(theirs, true);
    std::lock_guard<std::mutex> lock(mu_);
    servers_.push_back(server);
    return mine;
}

size_t LocalNetwork::SessionCount() {
    std::lock_guard<std::mutex> lock(mu_);
    size_t n = 0;
    for (auto& s : servers_) n += s->Alive() ? 1 : 0;
    return n;
}

struct TcpNetwork::Listener {
    SOCKET sock = INVALID_SOCKET;
    std::shared_ptr<SessionServer> server;
    std::thread thread;
    std::atomic<bool> stop{false};
    void Stop() {
        if (stop.exchange(true)) return;
        ::closesocket(sock);
    }
    ~Listener() {
        Stop();
        if (thread.joinable()) thread.join();
        if (server) server->Shutdown();
    }
};

TcpNetwork::TcpNetwork(std::string bind, uint16_t port)
    : bind_(bind.empty() ? EnvOr("H3_NET_BIND", "127.0.0.1") : std::move(bind)),
      port_(port ? port : uint16_t(std::atoi(EnvOr("H3_NET_PORT", "47625").c_str()))) {}

TcpNetwork::~TcpNetwork() {
    std::vector<std::unique_ptr<Listener>> all;
    {
        std::lock_guard<std::mutex> lock(mu_);
        all.swap(listeners_);
    }
    all.clear();
}

std::shared_ptr<Pipe> TcpNetwork::Host(SessionInfo& info) {
    if (!WinsockUp()) return nullptr;
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return nullptr;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port_);
    if (inet_pton(AF_INET, bind_.c_str(), &a.sin_addr) != 1) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const BOOL exclusive = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(s, 8) != 0) {
        ::closesocket(s);
        return nullptr;
    }
    info.instance = NewGuid();
    auto listener = std::make_unique<Listener>();
    listener->sock = s;
    listener->server = std::make_shared<SessionServer>(info, true);
    Listener* l = listener.get();
    listener->server->onDead = [l] { l->Stop(); };
    auto [mine, theirs] = MakeLocalPipePair();
    listener->server->Attach(theirs, true);
    listener->thread = std::thread([l] {
        while (!l->stop) {
            sockaddr_in peer{};
            int len = sizeof peer;
            SOCKET c = ::accept(l->sock, reinterpret_cast<sockaddr*>(&peer), &len);
            if (c == INVALID_SOCKET) {
                if (l->stop) break;
                // A guest that gave up before it was taken, or the system short of buffers: the session goes on.
                constexpr DWORD kRetryMs = 10;
                ::Sleep(kRetryMs);
                continue;
            }
            if (!l->server->Alive()) {
                ::closesocket(c);
                break;
            }
            l->server->Attach(std::make_shared<TcpPipe>(c, PeerOf(peer)), false);
        }
    });
    std::lock_guard<std::mutex> lock(mu_);
    listeners_.push_back(std::move(listener));
    return mine;
}

std::vector<std::shared_ptr<Pipe>> TcpNetwork::Connect(const std::string& address, uint32_t timeoutMs) {
    std::vector<std::shared_ptr<Pipe>> out;
    if (!WinsockUp()) return out;
    std::string host = address.empty() ? std::string("127.0.0.1") : address;
    uint16_t port = port_;
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        port = uint16_t(std::atoi(host.c_str() + colon + 1));
        host.resize(colon);
    }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return out;
    sockaddr_in a = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
    freeaddrinfo(res);
    a.sin_port = htons(port);
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return out;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    ::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a);
    fd_set w, e;
    FD_ZERO(&w);
    FD_ZERO(&e);
    FD_SET(s, &w);
    FD_SET(s, &e);
    const uint32_t ms = std::min<uint32_t>(std::max<uint32_t>(timeoutMs, 300), 3000);
    timeval tv{long(ms / 1000), long(ms % 1000) * 1000};
    if (::select(0, nullptr, &w, &e, &tv) != 1 || FD_ISSET(s, &e)) {
        ::closesocket(s);
        return out;
    }
    nb = 0;
    ioctlsocket(s, FIONBIO, &nb);
    out.push_back(std::make_shared<TcpPipe>(s, PeerOf(a)));
    return out;
}

// --- compound addresses ---

Bytes PackAddress(const DpCompoundAddressElement* elements, uint32_t count) {
    W body;
    for (uint32_t i = 0; i < count; ++i) body.Guid(elements[i].guidDataType).Blob(elements[i].data, elements[i].dataSize);
    W w;
    w.U32(kMagic).U32(uint32_t(body.b.size() + 12)).U32(count).Raw(body.b.data(), body.b.size());
    return w.b;
}

namespace {
template <class F>
bool ForEachElement(const void* blob, uint32_t size, F f) {
    if (!blob) return false;
    const auto* p = static_cast<const uint8_t*>(blob);
    R head(p, 12);
    if (head.U32() != kMagic) return false;
    const uint32_t total = head.U32(), count = head.U32();
    if (size && size < total) return false;
    R r(p, total);
    r.i = 12;
    for (uint32_t i = 0; i < count && r.ok; ++i) {
        const GUID g = r.Guid();
        const uint32_t n = r.U32();
        if (!r.Has(n)) break;
        if (!f(g, p + r.i, n)) return true;
        r.i += n;
    }
    return r.ok;
}
uint32_t BlobSize(const void* blob) {
    if (!blob) return 0;
    R r(static_cast<const uint8_t*>(blob), 12);
    return r.U32() == kMagic ? r.U32() : 0;
}
// Whether the compound address names the service provider sp.
bool ServiceProviderIs(const void* blob, const GUID& sp) {
    bool is = false;
    ForEachElement(blob, BlobSize(blob), [&](const GUID& g, const uint8_t* d, uint32_t n) {
        if (!GuidEq(g, kDpaidServiceProvider)) return true;
        GUID got{};
        if (n == sizeof got) std::memcpy(&got, d, sizeof got);
        is = n == sizeof got && GuidEq(got, sp);
        return false;
    });
    return is;
}
}  // namespace

std::string AddressHost(const void* blob, uint32_t size) {
    std::string out;
    ForEachElement(blob, size, [&](const GUID& g, const uint8_t* d, uint32_t n) {
        if (!GuidEq(g, kDpaidINet)) return true;
        out.assign(reinterpret_cast<const char*>(d), n);
        while (!out.empty() && out.back() == 0) out.pop_back();
        return false;
    });
    return out;
}

// --- the DirectPlay object ---

namespace {

struct Message {
    int kind = 0;  // 0 data, 1 system, 2 chat
    uint32_t from = 0, to = 0;
    Bytes data;
    uint32_t type = 0, playerType = 0, dpid = 0, current = 0, parent = 0, flags = 0, chatFrom = 0, chatTo = 0;
    std::string shortName, longName;
};

// The endpoint's state the pipes' threads write into.
struct Core {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Message> inbox;
    std::map<uint32_t, std::pair<HResult, Bytes>> replies;
    std::set<const Pipe*> closed;
    const Pipe* session = nullptr;
    bool lost = false, becameHost = false;
    std::vector<uint32_t> localPlayers;

    void OnFrame(const Pipe* from, Bytes&& f) {
        R r(f);
        const uint8_t op = r.U8();
        std::lock_guard<std::mutex> lock(mu);
        if (op == kOpReply) {
            const uint32_t req = r.U32();
            const HResult hr = HResult(r.U32());
            replies[req] = {hr, Bytes(f.begin() + std::ptrdiff_t(std::min(r.i, f.size())), f.end())};
        } else if (op == kOpDeliver && from == session) {
            Message m;
            m.kind = r.U8();
            m.from = r.U32();
            m.to = r.U32();
            if (m.kind == 0) {
                m.data = r.Blob();
            } else if (m.kind == 1) {
                m.type = r.U32();
                m.playerType = r.U32();
                m.dpid = r.U32();
                m.current = r.U32();
                m.parent = r.U32();
                m.flags = r.U32();
                m.shortName = r.Str();
                m.longName = r.Str();
                m.data = r.Blob();
                if (m.type == kDpSysHost) becameHost = true;
            } else {
                m.type = kDpSysChat;
                m.chatFrom = r.U32();
                m.chatTo = r.U32();
                m.shortName = r.Str();
            }
            inbox.push_back(std::move(m));
        }
        cv.notify_all();
    }
    void OnClose(const Pipe* p) {
        std::lock_guard<std::mutex> lock(mu);
        closed.insert(p);
        if (p == session && !lost) {
            lost = true;
            Message m;
            m.kind = 1;
            m.type = kDpSysSessionLost;
            m.to = localPlayers.empty() ? 0 : localPlayers.front();
            inbox.push_back(std::move(m));
        }
        cv.notify_all();
    }
};

void PutU32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
// A pointer field of a DirectPlay structure, pointer-sized (4 bytes on x86, 8 on x64).
void PutPtr(uint8_t* p, const void* v) { std::memcpy(p, &v, sizeof v); }

class Endpoint : public IDirectPlay4A {
public:
    explicit Endpoint(Network& net) : net_(net), core_(std::make_shared<Core>()) {}
    ~Endpoint() { CloseAll(); }

    HResult __stdcall QueryInterface(const GUID& riid, void** ppv) override {
        if (!ppv) return kErrInvalidParams;
        if (GuidEq(riid, kIidIDirectPlay4A)) {
            AddRef();
            *ppv = this;
            return kDpOk;
        }
        *ppv = nullptr;
        return kErrNoInterface;
    }
    uint32_t __stdcall AddRef() override { return uint32_t(++refs_); }
    uint32_t __stdcall Release() override {
        const long n = --refs_;
        if (n == 0) delete this;
        return uint32_t(n);
    }

    HResult __stdcall AddPlayerToGroup(uint32_t g, uint32_t p) override { return Simple(kOpAddToGroup, W().U32(g).U32(p)); }
    HResult __stdcall Close() override {
        if (!session_) return kErrUninitialized;
        Bytes out;
        Call(session_, kOpClose, W(), &out, 2000);
        CloseAll();
        return kDpOk;
    }
    HResult __stdcall CreateGroup(uint32_t* id, DpName* name, void* data, uint32_t size, uint32_t flags) override {
        return Create(kOpCreateGroup, 0, id, name, data, size, flags);
    }
    HResult __stdcall CreatePlayer(uint32_t* id, DpName* name, void*, void* data, uint32_t size, uint32_t flags) override {
        const HResult hr = Create(kOpCreatePlayer, 0, id, name, data, size, flags);
        if (hr == kDpOk) {
            std::lock_guard<std::mutex> lock(core_->mu);
            core_->localPlayers.push_back(*id);
        }
        return hr;
    }
    HResult __stdcall DeletePlayerFromGroup(uint32_t g, uint32_t p) override {
        return Simple(kOpDelFromGroup, W().U32(g).U32(p));
    }
    HResult __stdcall DestroyGroup(uint32_t g) override { return Simple(kOpDestroyGroup, W().U32(g)); }
    HResult __stdcall DestroyPlayer(uint32_t p) override {
        const HResult hr = Simple(kOpDestroyPlayer, W().U32(p));
        if (hr == kDpOk) {
            std::lock_guard<std::mutex> lock(core_->mu);
            auto& v = core_->localPlayers;
            v.erase(std::remove(v.begin(), v.end(), p), v.end());
        }
        return hr;
    }
    HResult __stdcall EnumGroupPlayers(uint32_t g, GUID* instance, DpEnumPlayersCb2 cb, void* ctx, uint32_t flags) override {
        if (instance) return kErrUnsupported;
        return Enum(kOpEnumPlayers, g, kPlayerTypePlayer, cb, ctx, flags);
    }
    HResult __stdcall EnumGroups(GUID* instance, DpEnumPlayersCb2 cb, void* ctx, uint32_t flags) override {
        if (instance) return kErrUnsupported;
        return Enum(kOpEnumGroups, 0, kPlayerTypeGroup, cb, ctx, flags);
    }
    HResult __stdcall EnumPlayers(GUID* instance, DpEnumPlayersCb2 cb, void* ctx, uint32_t flags) override {
        if (instance) return kErrUnsupported;
        return Enum(kOpEnumPlayers, 0, kPlayerTypePlayer, cb, ctx, flags);
    }
    HResult __stdcall EnumSessions(DpSessionDesc2* desc, uint32_t timeout, DpEnumSessionsCb2 cb, void* ctx,
                                   uint32_t flags) override {
        if (!connected_) return kErrUninitialized;
        if (session_) return kErrAlreadyInitialized;
        if (!cb) return kErrInvalidParams;
        DropFound();
        std::vector<std::shared_ptr<Pipe>> pipes = net_.Connect(address_, timeout ? timeout : 1000);
        std::vector<std::pair<SessionInfo, std::shared_ptr<Pipe>>> sessions;
        for (auto& p : pipes) {
            Wire(p);
            found_ = {{SessionInfo(), p}};  // Call finds the pipe here
            Bytes out;
            const HResult hr = Call(p.get(), kOpEnum, W(), &out, 3000);
            found_.clear();
            if (hr != kDpOk) {
                p->Close();
                continue;
            }
            R r(out);
            SessionInfo s = GetInfo(r);
            if (desc && !GuidNull(desc->guidApplication) && !GuidEq(desc->guidApplication, s.application)) {
                p->Close();
                continue;
            }
            const bool full = s.maxPlayers && s.currentPlayers >= s.maxPlayers;
            const bool closed = (s.flags & (kSessionJoinDisabled | kSessionNewPlayersDisabled)) != 0;
            if (!(flags & kEnumAll) && (full || closed)) {
                p->Close();
                continue;
            }
            if ((s.flags & kSessionPasswordRequired) && !(flags & kEnumPasswordRequired)) {
                p->Close();
                continue;
            }
            sessions.push_back({s, p});
        }
        found_ = sessions;
        uint32_t t = timeout;
        for (auto& [s, p] : sessions) {
            DpSessionDesc2 d{};
            d.size = sizeof d;
            d.flags = s.flags;
            d.guidInstance = s.instance;
            d.guidApplication = s.application;
            d.maxPlayers = s.maxPlayers;
            d.currentPlayers = s.currentPlayers;
            std::string name = s.name;
            d.sessionName = name.data();
            d.user1 = s.user[0], d.user2 = s.user[1], d.user3 = s.user[2], d.user4 = s.user[3];
            if (!cb(&d, &t, 0, ctx)) return kDpOk;
        }
        cb(nullptr, &t, kTimedOut, ctx);
        return kDpOk;
    }
    HResult __stdcall GetCaps(DpCaps* caps, uint32_t) override {
        if (!caps) return kErrInvalidParams;
        Caps(*caps);
        return kDpOk;
    }
    HResult __stdcall GetGroupData(uint32_t g, void* data, uint32_t* size, uint32_t) override {
        return GetBlob(kOpGetData, g, data, size);
    }
    HResult __stdcall GetGroupName(uint32_t g, void* data, uint32_t* size) override { return GetName(g, data, size); }
    HResult __stdcall GetMessageCount(uint32_t id, uint32_t* count) override {
        if (!count) return kErrInvalidParams;
        std::lock_guard<std::mutex> lock(core_->mu);
        uint32_t n = 0;
        for (auto& m : core_->inbox) n += (!id || m.to == id) ? 1 : 0;
        *count = n;
        return kDpOk;
    }
    HResult __stdcall GetPlayerAddress(uint32_t p, void* data, uint32_t* size) override {
        if (!size) return kErrInvalidParams;
        Bytes out;
        const HResult hr = Call(session_, kOpGetAddress, W().U32(p), &out);
        if (hr != kDpOk) return hr;
        R r(out);
        std::string ip = r.Str();
        DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip},
                                         {kDpaidINet, uint32_t(ip.size() + 1), ip.c_str()}};
        Bytes blob = PackAddress(e, 2);
        return Out(blob, data, size);
    }
    HResult __stdcall GetPlayerCaps(uint32_t, DpCaps* caps, uint32_t) override { return GetCaps(caps, 0); }
    HResult __stdcall GetPlayerData(uint32_t p, void* data, uint32_t* size, uint32_t) override {
        return GetBlob(kOpGetData, p, data, size);
    }
    HResult __stdcall GetPlayerName(uint32_t p, void* data, uint32_t* size) override { return GetName(p, data, size); }
    HResult __stdcall GetSessionDesc(void* data, uint32_t* size) override {
        if (!size) return kErrInvalidParams;
        Bytes out;
        const HResult hr = Call(session_, kOpGetDesc, W(), &out);
        if (hr != kDpOk) return hr;
        R r(out);
        SessionInfo s = GetInfo(r);
        const uint32_t need = uint32_t(sizeof(DpSessionDesc2) + s.name.size() + 1 + s.password.size() + 1);
        if (!data || *size < need) {
            *size = need;
            return kDpErrBufferTooSmall;
        }
        auto* d = static_cast<DpSessionDesc2*>(data);
        std::memset(d, 0, need);
        d->size = sizeof *d;
        d->flags = s.flags;
        d->guidInstance = s.instance;
        d->guidApplication = s.application;
        d->maxPlayers = s.maxPlayers;
        d->currentPlayers = s.currentPlayers;
        char* name = reinterpret_cast<char*>(d + 1);
        std::memcpy(name, s.name.c_str(), s.name.size() + 1);
        char* password = name + s.name.size() + 1;
        std::memcpy(password, s.password.c_str(), s.password.size() + 1);
        d->sessionName = name;
        d->password = password;
        d->user1 = s.user[0], d->user2 = s.user[1], d->user3 = s.user[2], d->user4 = s.user[3];
        *size = need;
        return kDpOk;
    }
    HResult __stdcall Initialize(GUID*) override { return kErrAlreadyInitialized; }
    HResult __stdcall Open(DpSessionDesc2* desc, uint32_t flags) override { return OpenSession(desc, flags, nullptr); }
    HResult __stdcall Receive(uint32_t* idFrom, uint32_t* idTo, uint32_t flags, void* data, uint32_t* size) override {
        if (!idFrom || !idTo || !size) return kErrInvalidParams;
        std::lock_guard<std::mutex> lock(core_->mu);
        auto& q = core_->inbox;
        auto it = q.begin();
        for (; it != q.end(); ++it) {
            if ((flags & kReceiveToPlayer) && it->to != *idTo) continue;
            if ((flags & kReceiveFromPlayer) && it->from != *idFrom) continue;
            break;
        }
        if (it == q.end()) return kDpErrNoMessages;
        const uint32_t need = Layout(*it, nullptr);
        if (!data || *size < need) {
            *size = need;
            return kDpErrBufferTooSmall;
        }
        Layout(*it, static_cast<uint8_t*>(data));
        *size = need;
        *idFrom = it->from;
        *idTo = it->to;
        if (!(flags & kReceivePeek)) q.erase(it);
        return kDpOk;
    }
    HResult __stdcall Send(uint32_t from, uint32_t to, uint32_t, void* data, uint32_t size) override {
        if (!data && size) return kErrInvalidParams;
        Bytes payload(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        return Simple(kOpSend, W().U32(from).U32(to).Blob(payload));
    }
    HResult __stdcall SetGroupData(uint32_t g, void* data, uint32_t size, uint32_t) override {
        return Simple(kOpSetData, W().U32(g).Blob(data, size));
    }
    HResult __stdcall SetGroupName(uint32_t g, DpName* name, uint32_t) override { return SetName(g, name); }
    HResult __stdcall SetPlayerData(uint32_t p, void* data, uint32_t size, uint32_t) override {
        return Simple(kOpSetData, W().U32(p).Blob(data, size));
    }
    HResult __stdcall SetPlayerName(uint32_t p, DpName* name, uint32_t) override { return SetName(p, name); }
    HResult __stdcall SetSessionDesc(DpSessionDesc2* desc, uint32_t) override {
        if (!desc) return kErrInvalidParams;
        SessionInfo s;
        s.flags = desc->flags;
        s.maxPlayers = desc->maxPlayers;
        s.name = desc->sessionName ? desc->sessionName : "";
        s.password = desc->password ? desc->password : "";
        s.user[0] = desc->user1, s.user[1] = desc->user2, s.user[2] = desc->user3, s.user[3] = desc->user4;
        W w;
        PutInfo(w, s, true);
        return Simple(kOpSetDesc, w);
    }
    HResult __stdcall AddGroupToGroup(uint32_t, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall CreateGroupInGroup(uint32_t parent, uint32_t* id, DpName* name, void* data, uint32_t size,
                                         uint32_t flags) override {
        return Create(kOpCreateGroup, parent, id, name, data, size, flags);
    }
    HResult __stdcall DeleteGroupFromGroup(uint32_t, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall EnumConnections(const GUID*, DpEnumConnectionsCb cb, void* ctx, uint32_t) override {
        if (!cb) return kErrInvalidParams;
        DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip},
                                         {kDpaidINet, 1, ""}};
        Bytes blob = PackAddress(e, 2);
        char shortName[] = "Internet TCP/IP Connection For DirectPlay";
        DpName name;
        name.size = sizeof name;
        name.shortName = shortName;
        name.longName = shortName;
        cb(&kDpspGuidTcpip, blob.data(), uint32_t(blob.size()), &name, 0, ctx);
        return kDpOk;
    }
    HResult __stdcall EnumGroupsInGroup(uint32_t g, GUID* instance, DpEnumPlayersCb2 cb, void* ctx, uint32_t flags) override {
        if (instance) return kErrUnsupported;
        return Enum(kOpEnumGroups, g, kPlayerTypeGroup, cb, ctx, flags);
    }
    HResult __stdcall GetGroupConnectionSettings(uint32_t, uint32_t, void*, uint32_t*) override { return kErrNotLobbied; }
    HResult __stdcall InitializeConnection(void* connection, uint32_t) override {
        if (connected_) return kErrAlreadyInitialized;
        // The modem and serial service providers are not part of this transport (nor of a current Windows):
        // DPERR_UNAVAILABLE, the answer DirectPlay gives without them (initConnection then returns 0).
        if (ServiceProviderIs(connection, kDpspGuidModem) || ServiceProviderIs(connection, kDpspGuidSerial))
            return kErrUnavailable;
        address_ = AddressHost(connection, BlobSize(connection));
        connected_ = true;
        return kDpOk;
    }
    HResult __stdcall SecureOpen(const DpSessionDesc2* desc, uint32_t flags, const void*, const void*) override {
        return OpenSession(const_cast<DpSessionDesc2*>(desc), flags, nullptr);
    }
    HResult __stdcall SendChatMessage(uint32_t from, uint32_t to, uint32_t, void* chat) override {
        if (!chat) return kErrInvalidParams;
        const auto* c = static_cast<const DpChat*>(chat);
        return Simple(kOpChat, W().U32(from).U32(to).Str(c->message ? c->message : ""));
    }
    HResult __stdcall SetGroupConnectionSettings(uint32_t, uint32_t, void*) override { return kErrNotLobbied; }
    HResult __stdcall StartSession(uint32_t, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall GetGroupFlags(uint32_t, uint32_t* flags) override { return flags ? (*flags = 0, kDpOk) : kErrInvalidParams; }
    HResult __stdcall GetGroupParent(uint32_t, uint32_t* parent) override { return parent ? (*parent = 0, kDpOk) : kErrInvalidParams; }
    HResult __stdcall GetPlayerAccount(uint32_t, uint32_t, void*, uint32_t*) override { return kErrUnsupported; }
    HResult __stdcall GetPlayerFlags(uint32_t p, uint32_t* flags) override {
        if (!flags) return kErrInvalidParams;
        std::lock_guard<std::mutex> lock(core_->mu);
        const auto& v = core_->localPlayers;
        *flags = std::find(v.begin(), v.end(), p) != v.end() ? 0x8 : 0;  // DPPLAYER_LOCAL
        return kDpOk;
    }
    HResult __stdcall GetGroupOwner(uint32_t, uint32_t*) override { return kErrUnsupported; }
    HResult __stdcall SetGroupOwner(uint32_t, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall SendEx(uint32_t from, uint32_t to, uint32_t flags, void* data, uint32_t size, uint32_t, uint32_t,
                             void*, uint32_t* msgId) override {
        if (msgId) *msgId = 0;
        return Send(from, to, flags, data, size);
    }
    HResult __stdcall GetMessageQueue(uint32_t, uint32_t to, uint32_t flags, uint32_t* numMsgs, uint32_t* numBytes) override {
        uint32_t n = 0, bytes = 0;
        if (flags & 2) {  // DPMESSAGEQUEUE_RECEIVE (the send queue is always empty: sends are delivered at once)
            std::lock_guard<std::mutex> lock(core_->mu);
            for (auto& m : core_->inbox)
                if (!to || m.to == to) ++n, bytes += Layout(m, nullptr);
        }
        if (numMsgs) *numMsgs = n;
        if (numBytes) *numBytes = bytes;
        return kDpOk;
    }

private:
    void Wire(const std::shared_ptr<Pipe>& p) {
        std::weak_ptr<Core> core = core_;
        const Pipe* raw = p.get();
        {
            // A closed connection stays in `closed` by its address, which this new one may have got.
            std::lock_guard<std::mutex> lock(core_->mu);
            core_->closed.erase(raw);
        }
        p->onFrame = [core, raw](Bytes&& f) {
            if (auto c = core.lock()) c->OnFrame(raw, std::move(f));
        };
        p->onClose = [core, raw] {
            if (auto c = core.lock()) c->OnClose(raw);
        };
        p->Start();
    }
    void DropFound() {
        for (auto& [s, p] : found_)
            if (p.get() != session_) p->Close();
        found_.clear();
    }
    void CloseAll() {
        DropFound();
        if (sessionPipe_) sessionPipe_->Close();
        sessionPipe_.reset();
        session_ = nullptr;
        std::lock_guard<std::mutex> lock(core_->mu);
        core_->session = nullptr;
        core_->inbox.clear();
        core_->localPlayers.clear();
        core_->lost = false;
        isHost_ = false;
    }
    void Caps(DpCaps& c) {
        std::memset(&c, 0, sizeof c);
        c.size = sizeof c;
        bool host = isHost_;
        {
            std::lock_guard<std::mutex> lock(core_->mu);
            host |= core_->becameHost;
        }
        c.flags = (host ? 0x2u : 0u) | 0x40u | 0x80u;  // ISHOST, GUARANTEEDOPTIMIZED, GUARANTEEDSUPPORTED
        c.maxBufferSize = 0xffffu;
        c.maxPlayers = 0xffffu;
        c.hundredBaud = 1000000;
        c.latency = 50;
        c.maxLocalPlayers = 0xffffu;
        c.timeout = 500;
    }
    HResult Call(const Pipe* pipe, uint8_t op, const W& args, Bytes* out, uint32_t timeoutMs = 15000) {
        std::shared_ptr<Pipe> holder;
        if (pipe == session_) holder = sessionPipe_;
        else
            for (auto& [s, p] : found_)
                if (p.get() == pipe) holder = p;
        if (!holder) return session_ ? kErrSessionLost : kErrUninitialized;
        uint32_t req;
        {
            std::lock_guard<std::mutex> lock(core_->mu);
            if (core_->closed.count(pipe)) return kErrSessionLost;
            req = nextReq_++;
        }
        W frame;
        frame.U8(op).U32(req).Raw(args.b.data(), args.b.size());
        if (!holder->Send(frame.b)) return kErrSessionLost;
        std::unique_lock<std::mutex> lock(core_->mu);
        const bool got = core_->cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
            return core_->replies.count(req) || core_->closed.count(pipe);
        });
        auto it = core_->replies.find(req);
        if (it == core_->replies.end()) return got ? kErrSessionLost : kErrTimeout;
        const HResult hr = it->second.first;
        if (out) *out = std::move(it->second.second);
        core_->replies.erase(it);
        return hr;
    }
    HResult Simple(uint8_t op, const W& args) {
        if (!session_) return kErrUninitialized;
        return Call(session_, op, args, nullptr);
    }
    HResult Create(uint8_t op, uint32_t parent, uint32_t* id, DpName* name, void* data, uint32_t size, uint32_t flags) {
        if (!id) return kErrInvalidParams;
        if (!session_) return kErrUninitialized;
        W w;
        w.U32(parent).U32(flags).Str(name && name->shortName ? name->shortName : "");
        w.Str(name && name->longName ? name->longName : "").Blob(data, data ? size : 0);
        Bytes out;
        const HResult hr = Call(session_, op, w, &out);
        if (hr != kDpOk) return hr;
        R r(out);
        *id = r.U32();
        return kDpOk;
    }
    HResult Enum(uint8_t op, uint32_t group, uint32_t type, DpEnumPlayersCb2 cb, void* ctx, uint32_t flags) {
        if (!cb) return kErrInvalidParams;
        if (!session_) return kErrUninitialized;
        Bytes out;
        const HResult hr = Call(session_, op, W().U32(group), &out);
        if (hr != kDpOk) return hr;
        R r(out);
        const uint32_t n = r.U32();
        for (uint32_t i = 0; i < n && r.ok; ++i) {
            const uint32_t id = r.U32(), local = r.U32(), entityFlags = r.U32();
            std::string shortName = r.Str(), longName = r.Str();
            if ((flags & kEnumPlayersLocal) && !local) continue;
            if ((flags & kEnumPlayersRemote) && local) continue;
            DpName name;
            name.size = sizeof name;
            name.shortName = shortName.data();
            name.longName = longName.data();
            if (!cb(id, type, &name, entityFlags | (local ? 0x8u : 0u), ctx)) break;
        }
        return kDpOk;
    }
    static HResult Out(const Bytes& blob, void* data, uint32_t* size) {
        if (!data || *size < blob.size()) {
            *size = uint32_t(blob.size());
            return kDpErrBufferTooSmall;
        }
        std::memcpy(data, blob.data(), blob.size());
        *size = uint32_t(blob.size());
        return kDpOk;
    }
    HResult GetBlob(uint8_t op, uint32_t id, void* data, uint32_t* size) {
        if (!size) return kErrInvalidParams;
        if (!session_) return kErrUninitialized;
        Bytes out;
        const HResult hr = Call(session_, op, W().U32(id), &out);
        if (hr != kDpOk) return hr;
        R r(out);
        return Out(r.Blob(), data, size);
    }
    HResult GetName(uint32_t id, void* data, uint32_t* size) {
        if (!size) return kErrInvalidParams;
        if (!session_) return kErrUninitialized;
        Bytes out;
        const HResult hr = Call(session_, kOpGetName, W().U32(id), &out);
        if (hr != kDpOk) return hr;
        R r(out);
        const std::string s = r.Str(), l = r.Str();
        const uint32_t need = uint32_t(sizeof(DpName) + s.size() + 1 + l.size() + 1);
        if (!data || *size < need) {
            *size = need;
            return kDpErrBufferTooSmall;
        }
        auto* n = static_cast<DpName*>(data);
        char* sp = reinterpret_cast<char*>(n + 1);
        std::memcpy(sp, s.c_str(), s.size() + 1);
        char* lp = sp + s.size() + 1;
        std::memcpy(lp, l.c_str(), l.size() + 1);
        n->size = sizeof(DpName);
        n->flags = 0;
        n->shortName = sp;
        n->longName = lp;
        *size = need;
        return kDpOk;
    }
    HResult SetName(uint32_t id, DpName* name) {
        return Simple(kOpSetName, W().U32(id).Str(name && name->shortName ? name->shortName : "")
                                      .Str(name && name->longName ? name->longName : ""));
    }
    HResult OpenSession(DpSessionDesc2* desc, uint32_t flags, const char*) {
        if (!desc) return kErrInvalidParams;
        if (!connected_) return kErrUninitialized;
        if (session_) return kErrAlreadyInitialized;
        if (flags & kOpenCreate) {
            SessionInfo s;
            s.flags = desc->flags;
            s.application = desc->guidApplication;
            s.maxPlayers = desc->maxPlayers;
            s.name = desc->sessionName ? desc->sessionName : "";
            s.password = desc->password ? desc->password : "";
            s.user[0] = desc->user1, s.user[1] = desc->user2, s.user[2] = desc->user3, s.user[3] = desc->user4;
            std::shared_ptr<Pipe> pipe = net_.Host(s);
            if (!pipe) return DpErr(70);  // DPERR_CANTCREATESESSION
            DropFound();
            {
                std::lock_guard<std::mutex> lock(core_->mu);
                core_->session = pipe.get();
                core_->lost = core_->becameHost = false;
            }
            sessionPipe_ = pipe;
            session_ = pipe.get();
            Wire(pipe);
            desc->guidInstance = s.instance;
            isHost_ = true;
            return kDpOk;
        }
        if (!(flags & kOpenJoin)) return kErrInvalidFlags;
        std::shared_ptr<Pipe> pipe;
        for (auto& [s, p] : found_)
            if (GuidEq(s.instance, desc->guidInstance)) pipe = p;
        if (!pipe) return kErrNoSessions;
        Bytes out;
        const HResult hr = Call(pipe.get(), kOpJoin, W().Str(desc->password ? desc->password : ""), &out, 5000);
        if (hr != kDpOk) return hr;
        {
            std::lock_guard<std::mutex> lock(core_->mu);
            core_->session = pipe.get();
            core_->lost = core_->becameHost = false;
        }
        sessionPipe_ = pipe;
        session_ = pipe.get();
        DropFound();
        isHost_ = false;
        return kDpOk;
    }
    // A message as DirectPlay hands it out (the system messages' structures, their pointers into the buffer); the
    // size needed when out is null.
    static uint32_t Layout(const Message& m, uint8_t* out) {
        if (m.kind == 0) {
            if (out && !m.data.empty()) std::memcpy(out, m.data.data(), m.data.size());
            return uint32_t(m.data.size());
        }
        if (m.kind == 2) {  // DPMSG_CHAT + DPCHAT + the text
            using M = DpMsgChat;
            const uint32_t need = uint32_t(sizeof(M) + sizeof(DpChat) + m.shortName.size() + 1);
            if (out) {
                std::memset(out, 0, sizeof(M) + sizeof(DpChat));
                uint8_t* chat = out + sizeof(M);
                char* text = reinterpret_cast<char*>(chat + sizeof(DpChat));
                PutU32(out + offsetof(M, type), kDpSysChat);
                PutU32(out + offsetof(M, flags), 0);
                PutU32(out + offsetof(M, fromPlayer), m.chatFrom);
                PutU32(out + offsetof(M, toPlayer), m.chatTo);
                PutPtr(out + offsetof(M, chat), chat);
                PutU32(chat + offsetof(DpChat, size), uint32_t(sizeof(DpChat)));
                PutU32(chat + offsetof(DpChat, flags), 0);
                PutPtr(chat + offsetof(DpChat, message), text);
                std::memcpy(text, m.shortName.c_str(), m.shortName.size() + 1);
            }
            return need;
        }
        if (m.type == kDpSysHost || m.type == kDpSysSessionLost) {
            if (out) PutU32(out, m.type);
            return 4;
        }
        using C = DpMsgCreatePlayerOrGroup;
        using D = DpMsgDestroyPlayerOrGroup;
        const bool create = m.type == kDpSysCreatePlayerOrGroup;
        const uint32_t head = uint32_t(create ? sizeof(C) : sizeof(D));
        const uint32_t need = head + uint32_t(m.data.size() + m.shortName.size() + 1 + m.longName.size() + 1);
        if (!out) return need;
        std::memset(out, 0, need);
        uint8_t* data = out + head;
        char* shortName = reinterpret_cast<char*>(data + m.data.size());
        char* longName = shortName + m.shortName.size() + 1;
        if (!m.data.empty()) std::memcpy(data, m.data.data(), m.data.size());
        std::memcpy(shortName, m.shortName.c_str(), m.shortName.size() + 1);
        std::memcpy(longName, m.longName.c_str(), m.longName.size() + 1);
        static_assert(offsetof(C, type) == offsetof(D, type) && offsetof(C, playerType) == offsetof(D, playerType) &&
                          offsetof(C, dpid) == offsetof(D, dpid),
                      "the common head");
        PutU32(out + offsetof(C, type), m.type);
        PutU32(out + offsetof(C, playerType), m.playerType);
        PutU32(out + offsetof(C, dpid), m.dpid);
        uint8_t* name;
        uint8_t* tail;  // dpIdParent, dwFlags
        if (create) {
            PutU32(out + offsetof(C, currentPlayers), m.current);
            PutPtr(out + offsetof(C, data), m.data.empty() ? nullptr : data);
            PutU32(out + offsetof(C, dataSize), uint32_t(m.data.size()));
            name = out + offsetof(C, name);
            tail = out + offsetof(C, parent);
        } else {  // lpLocalData, dwLocalDataSize stay 0; lpRemoteData, dwRemoteDataSize
            PutPtr(out + offsetof(D, remoteData), m.data.empty() ? nullptr : data);
            PutU32(out + offsetof(D, remoteDataSize), uint32_t(m.data.size()));
            name = out + offsetof(D, name);
            tail = out + offsetof(D, parent);
        }
        PutU32(name + offsetof(DpName, size), uint32_t(sizeof(DpName)));
        PutPtr(name + offsetof(DpName, shortName), shortName);
        PutPtr(name + offsetof(DpName, longName), longName);
        PutU32(tail, m.parent);
        PutU32(tail + 4, m.flags);
        return need;
    }

    std::atomic<long> refs_{1};
    Network& net_;
    std::shared_ptr<Core> core_;
    bool connected_ = false, isHost_ = false;
    std::string address_;
    std::vector<std::pair<SessionInfo, std::shared_ptr<Pipe>>> found_;
    std::shared_ptr<Pipe> sessionPipe_;
    const Pipe* session_ = nullptr;
    uint32_t nextReq_ = 1;
};

// --- the lobby object ---

class Lobby : public IDirectPlayLobby3A {
public:
    HResult __stdcall QueryInterface(const GUID& riid, void** ppv) override {
        if (!ppv) return kErrInvalidParams;
        if (GuidEq(riid, kIidIDirectPlayLobby3A)) {
            AddRef();
            *ppv = this;
            return kDpOk;
        }
        *ppv = nullptr;
        return kErrNoInterface;
    }
    uint32_t __stdcall AddRef() override { return uint32_t(++refs_); }
    uint32_t __stdcall Release() override {
        const long n = --refs_;
        if (n == 0) delete this;
        return uint32_t(n);
    }
    HResult __stdcall Connect(uint32_t, void**, void*) override { return kErrNotLobbied; }
    HResult __stdcall CreateAddress(const GUID& sp, const GUID& type, const void* data, uint32_t dataSize, void* address,
                                    uint32_t* addressSize) override {
        if (!addressSize) return kErrInvalidParams;
        DpCompoundAddressElement e[2] = {{kDpaidServiceProvider, sizeof(GUID), &sp}, {type, dataSize, data}};
        return Put(PackAddress(e, 2), address, addressSize);
    }
    HResult __stdcall EnumAddress(DpEnumAddressCb cb, const void* address, uint32_t size, void* context) override {
        if (!cb) return kErrInvalidParams;
        const bool ok = ForEachElement(address, size, [&](const GUID& g, const uint8_t* d, uint32_t n) {
            return cb(&g, n, d, context) != 0;
        });
        return ok ? kDpOk : kErrInvalidParams;
    }
    HResult __stdcall EnumAddressTypes(void*, const GUID&, void*, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall EnumLocalApplications(void*, void*, uint32_t) override { return kErrUnsupported; }
    HResult __stdcall GetConnectionSettings(uint32_t, void*, uint32_t*) override { return kErrNotLobbied; }
    HResult __stdcall ReceiveLobbyMessage(uint32_t, uint32_t, uint32_t*, void*, uint32_t*) override { return kErrNotLobbied; }
    HResult __stdcall RunApplication(uint32_t, uint32_t*, void*, void*) override { return kErrUnsupported; }
    HResult __stdcall SendLobbyMessage(uint32_t, uint32_t, void*, uint32_t) override { return kErrNotLobbied; }
    HResult __stdcall SetConnectionSettings(uint32_t, uint32_t, void*) override { return kErrNotLobbied; }
    HResult __stdcall SetLobbyMessageEvent(uint32_t, uint32_t, void*) override { return kErrNotLobbied; }
    HResult __stdcall CreateCompoundAddress(const void* elements, uint32_t count, void* address, uint32_t* size) override {
        if (!size || (!elements && count)) return kErrInvalidParams;
        return Put(PackAddress(static_cast<const DpCompoundAddressElement*>(elements), count), address, size);
    }
    HResult __stdcall ConnectEx(uint32_t, const GUID&, void** dp, void*) override {
        if (dp) *dp = nullptr;
        return kErrNotLobbied;
    }
    HResult __stdcall RegisterApplication(uint32_t, void*) override { return kDpOk; }
    HResult __stdcall UnregisterApplication(uint32_t, const GUID&) override { return kDpOk; }
    HResult __stdcall WaitForConnectionSettings(uint32_t) override { return kErrNotLobbied; }

private:
    static HResult Put(const Bytes& blob, void* address, uint32_t* size) {
        if (!address || *size < blob.size()) {
            *size = uint32_t(blob.size());
            return kDpErrBufferTooSmall;
        }
        std::memcpy(address, blob.data(), blob.size());
        *size = uint32_t(blob.size());
        return kDpOk;
    }
    std::atomic<long> refs_{1};
};

}  // namespace

IDirectPlay4A* Service::NewDirectPlay() { return new Endpoint(*network_); }
IDirectPlayLobby3A* Service::NewLobby() { return new Lobby(); }

HResult Service::Create(const GUID& clsid, const GUID& iid, void** out) {
    if (!out) return kErrInvalidParams;
    *out = nullptr;
    if (GuidEq(clsid, kClsidDirectPlay) && GuidEq(iid, kIidIDirectPlay4A)) {
        *out = NewDirectPlay();
        return kDpOk;
    }
    if (GuidEq(clsid, kClsidDirectPlayLobby) && GuidEq(iid, kIidIDirectPlayLobby3A)) {
        *out = NewLobby();
        return kDpOk;
    }
    return kErrNoInterface;
}

}  // namespace h3::net::transport
