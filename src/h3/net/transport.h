#pragma once
// Our own DirectPlay service (host code, not a port of the original): IDirectPlay4A and IDirectPlayLobby3A over a
// session server of our own, so the ported network layer (h3/net/dplay, h3/net/remote, net_game) and the image's own
// CDPlayHeroes run unchanged over it - in h3_game, between two h3_game processes, or between two instances (or the
// image and the port) in one process.
//
// Two fabrics:
//  - in-process (LocalNetwork): the hosted sessions live in a registry shared by the endpoints of one process;
//  - TCP (TcpNetwork): the host's session server listens on a TCP port (default 127.0.0.1:47625; H3_NET_BIND and
//    H3_NET_PORT change it - the default never opens a port beyond this machine), a joiner connects to the address
//    the player typed (empty: 127.0.0.1).
//
// What is kept from DirectPlay as the game uses it: InitializeConnection with a compound address (its INet element is
// the host's address), EnumSessions (the sessions, then the time-out call), Open (create / join, the password and the
// player limit), players with ids, guaranteed in-order sends to a player, a group or every other player (id 0), the
// system messages from id 0 in DirectPlay's layouts (create / destroy player, host, session lost), the session
// description, player names and data, the receive queue (peek, to / from filters, buffer too small), host migration
// when the host leaves an in-process session created with DPSESSION_MIGRATEHOST (a TCP host's server goes with it: the
// others get DPSYS_SESSIONLOST). Groups are kept as id lists. A lobby launch is never there (DPERR_NOTLOBBIED).
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "h3/net/dplay_com.h"

namespace h3::net::transport {

using Bytes = std::vector<uint8_t>;

// DirectPlay results used here.
constexpr HResult kErrGeneric = HResult(0x80004005u), kErrUnsupported = HResult(0x80004001u),
                  kErrNoInterface = HResult(0x80004002u), kErrInvalidParams = HResult(0x80070057u);
constexpr HResult kErrAlreadyInitialized = DpErr(5), kErrInvalidFlags = DpErr(120), kErrInvalidPlayer = DpErr(150),
                  kErrInvalidGroup = DpErr(155), kErrNoConnection = DpErr(170), kErrNoSessions = DpErr(220),
                  kErrTimeout = DpErr(240), kErrSessionLost = DpErr(310), kErrUninitialized = DpErr(320),
                  kErrNoNewPlayers = DpErr(330), kErrInvalidPassword = DpErr(340), kErrNotLobbied = DpErr(1070),
                  kErrUnavailable = DpErr(190);

// A framed two-way channel (in-process pair or a TCP connection). onFrame may run on any thread; onClose once.
class Pipe {
public:
    virtual ~Pipe() = default;
    virtual void Start() {}                     // frames flow to onFrame from now on (set the callbacks first)
    virtual bool Send(const Bytes& frame) = 0;  // false: closed
    virtual void Close() = 0;
    virtual std::string PeerAddress() const = 0;  // the other side's IP ("127.0.0.1" in-process)
    std::function<void(Bytes&&)> onFrame;
    std::function<void()> onClose;
};

// Two connected in-process pipes: a frame sent on one is handed to the other's onFrame on the sender's thread.
std::pair<std::shared_ptr<Pipe>, std::shared_ptr<Pipe>> MakeLocalPipePair();

// A session description as the server keeps it.
struct SessionInfo {
    uint32_t flags = 0;
    GUID instance{}, application{};
    uint32_t maxPlayers = 0, currentPlayers = 0;
    std::string name, password;
    uint32_t user[4] = {};
};

class SessionServer;

// Where sessions are hosted and found.
class Network {
public:
    virtual ~Network() = default;
    // Pipes to the session servers reachable at the address (an INet string, "host" or "host:port"; empty: this
    // machine), not started. The endpoint asks each for its session and keeps one for Open(join).
    virtual std::vector<std::shared_ptr<Pipe>> Connect(const std::string& address, uint32_t timeoutMs) = 0;
    // A new session hosted here (its instance GUID filled in); the host endpoint's pipe to it (not started), or null.
    virtual std::shared_ptr<Pipe> Host(SessionInfo& info) = 0;
};

// The in-process fabric: every endpoint of one LocalNetwork sees every session hosted on it (the address is ignored).
class LocalNetwork : public Network {
public:
    LocalNetwork();
    ~LocalNetwork() override;
    std::vector<std::shared_ptr<Pipe>> Connect(const std::string& address, uint32_t timeoutMs) override;
    std::shared_ptr<Pipe> Host(SessionInfo& info) override;
    size_t SessionCount();  // the live sessions (tests)

private:
    std::mutex mu_;
    std::vector<std::shared_ptr<SessionServer>> servers_;
};

// The TCP fabric: Host listens on bind:port, Enumerate connects to address:port.
class TcpNetwork : public Network {
public:
    // bind / port: H3_NET_BIND (default 127.0.0.1) and H3_NET_PORT (default 47625) when empty / 0.
    explicit TcpNetwork(std::string bind = {}, uint16_t port = 0);
    ~TcpNetwork() override;
    std::vector<std::shared_ptr<Pipe>> Connect(const std::string& address, uint32_t timeoutMs) override;
    std::shared_ptr<Pipe> Host(SessionInfo& info) override;
    uint16_t Port() const { return port_; }

private:
    struct Listener;
    std::string bind_;
    uint16_t port_;
    std::mutex mu_;
    std::vector<std::unique_ptr<Listener>> listeners_;
};

// The objects CoCreateInstance hands out for CLSID_DirectPlay / CLSID_DirectPlayLobby.
class Service {
public:
    explicit Service(std::shared_ptr<Network> network) : network_(std::move(network)) {}
    // CoCreateInstance(clsid, iid): an IDirectPlay4A or IDirectPlayLobby3A (refcount 1), else E_NOINTERFACE.
    HResult Create(const GUID& clsid, const GUID& iid, void** out);
    IDirectPlay4A* NewDirectPlay();
    IDirectPlayLobby3A* NewLobby();
    Network& Net() { return *network_; }

private:
    std::shared_ptr<Network> network_;
};

// The compound address format of our lobby object (CreateCompoundAddress / EnumAddress / InitializeConnection):
// count, then each element's GUID, size and bytes.
Bytes PackAddress(const DpCompoundAddressElement* elements, uint32_t count);
// The INet element's string ("" when there is none or the blob is not ours).
std::string AddressHost(const void* blob, uint32_t size);

}  // namespace h3::net::transport
