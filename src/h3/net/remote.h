#pragma once
// The game's network session (homm3-decomp remote.cpp and netmsg.h; GOG addresses): CDPlayHeroes over the DirectPlay
// wrapper - the received messages' queue, compression, the sends with their retries, the low-level messages (ping,
// ping reply, destroy player) and the system messages (host, session lost, player gone) turned into game messages -
// and the network message header (CNetMsg) with the messages these build. The game's reactions (chat line, dialogs,
// shut-down) are RemoteHost's. Diff-tested by Diff_RemoteSession.
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>

#include "h3/net/dplay.h"

namespace h3::net {

// eRS_Messages (the subtypes this layer builds or reads).
enum : int32_t {
    kRsGameTransmitInit = 1000, kRsPlayerDropped = 1014, kRsSetAsHost = 1015, kRsPlayerActive = 1071,
    kRsPing = 1072, kRsPingReply = 1073, kRsSessionLost = 1076, kRsDestroyPlayer = 1079
};
constexpr int kNetToAll = 0x7f;  // NET_MESSAGE_RECIPIENT_ALL

// CNetMsg (0x14 bytes, the header of every message; the payload follows).
struct NetMsg {
    int32_t from = -1;
    uint32_t dpidFrom = 0;
    int32_t subType = 0;
    uint32_t size = 0;
    uint32_t uncompressedSize = 0;
    // CNetMsg::CNetMsg GOG 0x4f2930.
    NetMsg() = default;
    NetMsg(int32_t type, uint32_t msgSize) : subType(type), size(msgSize) {}
    bool IsCompressed() const { return uncompressedSize && uncompressedSize != size; }
};
static_assert(sizeof(NetMsg) == 0x14, "CNetMsg");

// The game around the session.
struct RemoteSessionGame {
    int32_t remoteOn = 0;          // g_remoteOn 0x69954c
    uint32_t thisDpid = 0;         // g_thisNetPlayerInfo.m_dpid 0x69d608
    int32_t localGamePos = 0;      // g_localGamePos 0x699554
    std::function<uint32_t(int32_t)> playerDpid;  // g_game->m_players[i].m_dpid (+0x20b98 + 0x168 i)
};

class RemoteHost {
public:
    virtual ~RemoteHost() = default;
    virtual const char* GeneralText(int id) = 0;            // g_generalText (genrltxt.txt)
    virtual uint32_t Time() = 0;                            // not ported here (the host's): GameTime::get GOG 0x4f82e0
    virtual void ReceiveChat(const char* text, int32_t from) = 0;  // not ported here (the host's): receiveChat GOG 0x554a20
    virtual void RemoteCleanup() = 0;                       // not ported here (the host's): remoteCleanup GOG 0x5544b0 (h3/game/remote_local)
    virtual void NormalDialog(const char* text) = 0;        // not ported here (the host's): normalDialog(text, 1, ...) GOG 0x4f6570
    // not ported here (the host's): normalDialogTimeOut(text, 2, 15000, ...) GOG 0x4f6530: true when the player accepts (retry).
    virtual bool NormalDialogTimeOut(const char* text) = 0;
    virtual void ShutDown() = 0;                            // not ported here (the host's): shutDown(0) GOG 0x4f3690
    virtual void Delay(uint32_t ms) = 0;                    // not ported here (the host's): GameTime::delay GOG 0x4f83c0
};

// destroyMsg GOG 0x555910: a message's storage freed (also CMessageKill::~CMessageKill GOG 0x474680, the guard that
// destroys a handled message: callers free theirs with this).
void DestroyMsg(NetMsg* msg);
// calcCrcLong GOG 0x5522d0: zlib's crc32 of the buffer.
uint32_t CalcCrcLong(const uint8_t* buf, uint32_t len);

// CDPlayHeroes (0xf4).
class DPlayHeroes : public DPlayLobby {
public:
    DPlayHeroes(ComHost& com, RemoteSessionGame& game, RemoteHost& host);
    // CDPlayHeroes::~CDPlayHeroes GOG 0x552320 (std::deque<CNetMsg*>::~deque GOG 0x557fe0 is msgQueue_'s own).
    ~DPlayHeroes() override;

    uint8_t SysMsgHost(const uint8_t* msg, uint32_t toId) override;                  // GOG 0x552530
    uint8_t SysMsgSessionLost(const uint8_t* msg, uint32_t toId) override;           // GOG 0x552740
    uint8_t SysMsgDestroyPlayerOrGroup(const uint8_t* msg, uint32_t toId) override;  // GOG 0x552920
    uint8_t SysMsgCreatePlayerOrGroup(const uint8_t* msg, uint32_t toId) override;   // GOG 0x552b40
    bool PollRemote();                                                               // GOG 0x552b60
    uint8_t HandleLowLevelMsg(NetMsg* msg);                                          // GOG 0x552db0
    NetMsg* GetRemoteData(uint8_t removeFromQueue, uint8_t* wasCompressed);          // GOG 0x553040
    bool TransmitRemoteData(NetMsg* msg, int32_t toWho, bool compress, bool guaranteed);       // GOG 0x553220
    NetMsg* CompressMsg(NetMsg* msg);                                                // GOG 0x5532b0
    NetMsg* UncompressMsg(NetMsg* msg);
    bool TransmitRemoteDataDpid(NetMsg* msg, uint32_t dpidTo, bool compress, bool guaranteed);  // GOG 0x553370
    bool SendIt(NetMsg* msg, uint32_t dpidTo, bool guaranteed);                      // GOG 0x5533d0
    void HandlePlayerDrop(uint32_t dpid);                                            // GOG 0x553580
    void HandleHostXfer();
    void QueueMsg(const NetMsg* msg);
    // setNetMsgHandler GOG 0x553770 (the new handler copies the old one's popup state: copyHandler) and
    // getNetMsgHandler GOG 0x5537a0.
    void SetNetMsgHandler(void* handler, const std::function<void(void* to, void* from)>& copyHandler);
    void* GetNetMsgHandler() const { return netMsgHandler_; }

    DPlayMsg dpMsg_;                 // +0x60
    std::deque<NetMsg*> msgQueue_;   // +0x68: owned message blocks
    char localIpAddress_[80] = {};   // +0x98
    uint32_t confirmId_ = 0;         // +0xe8
    uint32_t currMessageId_ = 0;     // +0xec
    void* netMsgHandler_ = nullptr;  // +0xf0

private:
    RemoteSessionGame& game_;
    RemoteHost& host_;
};

// A message block of `size` bytes (new char[size] in the original).
NetMsg* NewMsg(uint32_t size);
// The block uncompressMsg (inlined in getRemoteData, GOG 0x553166) news for a compressed message: the peer's
// uncompressed size + the header, unchecked (BT3-T1). The original copies the header into it with no null check
// (0x55317d), so nullopt where it faults or corrupts its heap: a sum that wraps past 4 GB (a block smaller than the
// header, which the copy and zlib overrun) or of 2 GB or more (VC6's new returns null: the copy writes through it).
std::optional<uint32_t> UncompressBlockSize(uint32_t uncompressedSize);

// getRemoteData GOG 0x554400: g_dPlay's queue (no check: callers ask only with g_remoteOn).
inline NetMsg* GetRemoteData(DPlayHeroes& dplay, uint8_t removeFromQueue) {
    return dplay.GetRemoteData(removeFromQueue, nullptr);
}

}  // namespace h3::net
