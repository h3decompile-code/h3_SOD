// The game's network session (remote.h). homm3-decomp remote.cpp; GOG addresses.
#include "h3/net/remote.h"

#include <cstdio>
#include <cstring>
#include <new>

#include "h3/core/refusal.h"
#include "h3/res/deflate.h"
#include "h3/res/inflate.h"
#include "h3/res/zinflate.h"

namespace h3::net {

namespace {
constexpr int kTextPingResult = 67, kTextSendRetry = 82, kTextSessionDestroyed = 329;
constexpr HResult kSendInvalidPlayer = HResult(0x88770096u), kSendInvalidParameter = HResult(0x80070057u);

struct PingMsg {  // CPingMsg / CPingResponseMsg (0x18)
    NetMsg header;
    uint32_t pingTime;
};
struct DpidMsg {  // CPlayerDropMsg / CDestroyPlayerMsg (0x18)
    NetMsg header;
    uint32_t dpid;
};
}  // namespace

NetMsg* NewMsg(uint32_t size) { return reinterpret_cast<NetMsg*>(new char[size]); }

std::optional<uint32_t> UncompressBlockSize(uint32_t uncompressedSize) {
    constexpr uint64_t kNoBlock = 0x80000000u;  // no 32-bit heap gives a block this large
    const uint64_t size = uint64_t(uncompressedSize) + sizeof(NetMsg);
    if (size >= kNoBlock) return std::nullopt;
    return uint32_t(size);
}

// destroyMsg GOG 0x555910.
void DestroyMsg(NetMsg* msg) { delete[] reinterpret_cast<char*>(msg); }

// calcCrcLong GOG 0x5522d0 (crc32(crc32(0, 0, 0), buf, len)).
uint32_t CalcCrcLong(const uint8_t* buf, uint32_t len) { return res::Crc32(buf, len, 0); }

// CDPlayHeroes::CDPlayHeroes (inlined into createDPlayObject): the lobby wrapper, no handler, an empty queue.
DPlayHeroes::DPlayHeroes(ComHost& com, RemoteSessionGame& game, RemoteHost& host)
    : DPlayLobby(com), game_(game), host_(host) {}

// CDPlayHeroes::~CDPlayHeroes GOG 0x552320: the queued messages destroyed (destroyMsgQueue inlined); then the base's
// CDPlayLobby::~CDPlayLobby GOG 0x498930.
DPlayHeroes::~DPlayHeroes() {
    while (!msgQueue_.empty()) {
        DestroyMsg(msgQueue_.front());
        msgQueue_.pop_front();
    }
}

// CDPlayHeroes::sysMsgHost GOG 0x552530: becoming the host queues "set as host" (handleHostXFer inlined).
uint8_t DPlayHeroes::SysMsgHost(const uint8_t* msg, uint32_t toId) {
    const bool wasHost = IsHost();
    if (!DPlay::SysMsgHost(msg, toId)) return 0;
    if (!wasHost) HandleHostXfer();
    return 1;
}

void DPlayHeroes::HandleHostXfer() {
    const NetMsg m(kRsSetAsHost, sizeof(NetMsg));
    QueueMsg(&m);
}

// CDPlayHeroes::sysMsgSessionLost GOG 0x552740.
uint8_t DPlayHeroes::SysMsgSessionLost(const uint8_t*, uint32_t) {
    const NetMsg m(kRsSessionLost, sizeof(NetMsg));
    QueueMsg(&m);
    return 1;
}

// CDPlayHeroes::sysMsgDestroyPlayerOrGroup GOG 0x552920: a player (type 1, DPMSG_DESTROYPLAYERORGROUP +4) dropped;
// a group: the base's empty handler (folded with CDPlay::sysMsgCreatePlayerOrGroup GOG 0x4981e0).
// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
uint8_t DPlayHeroes::SysMsgDestroyPlayerOrGroup(const uint8_t* msg, uint32_t toId) {
    uint32_t type, dpid;
    std::memcpy(&type, msg + 4, 4);
    std::memcpy(&dpid, msg + 8, 4);
    if (type == 1) {
        HandlePlayerDrop(dpid);
        return 1;
    }
    return DPlay::SysMsgDestroyPlayerOrGroup(msg, toId);
}

// CDPlayHeroes::sysMsgCreatePlayerOrGroup GOG 0x552b40.
uint8_t DPlayHeroes::SysMsgCreatePlayerOrGroup(const uint8_t* msg, uint32_t toId) {
    return DPlay::SysMsgCreatePlayerOrGroup(msg, toId);
}

// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// CDPlayHeroes::pollRemote GOG 0x552b60: every waiting message received; ours and system ones skipped, the low-level
// ones handled, the rest queued. false: a receive error other than "no messages" (logged into the empty game.log).
bool DPlayHeroes::PollRemote() {
    uint32_t fromId = 0, toId = 0;
    while (Receive(&fromId, &toId, &dpMsg_, 1)) {
        if (fromId == game_.thisDpid) continue;
        if (!fromId) continue;
        auto* msg = reinterpret_cast<NetMsg*>(dpMsg_.data);
        if (HandleLowLevelMsg(msg)) continue;
        QueueMsg(msg);
    }
    if (res_ != kDpErrNoMessages) {
        char description[256];
        GetErrorDesc(res_, description);  // for g_logFile.log, which writes nothing
        return false;
    }
    return true;
}

// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// CDPlayHeroes::handleLowLevelMsg GOG 0x552db0: a ping answered with its time (sendIt inlined), a ping reply shown
// in the chat as the round trip (receiveChat inlined), a destroyed player dropped - or, when it is this player,
// the game cleaned up, told and shut down. 1: handled.
uint8_t DPlayHeroes::HandleLowLevelMsg(NetMsg* msg) {
    // host: ReceiveChat - game::getPlayerName GOG 0x4ceb60 (receiveChat's "%s: %s" line)
    // host: ShutDown - shutDown GOG 0x4f3690 (this player destroyed)
    switch (msg->subType) {
    case kRsPing: {
        PingMsg reply;
        reply.header = NetMsg(kRsPingReply, sizeof(PingMsg));
        reply.pingTime = reinterpret_cast<PingMsg*>(msg)->pingTime;
        TransmitRemoteDataDpid(&reply.header, msg->dpidFrom, false, false);
        break;
    }
    case kRsPingReply: {
        char text[256];
        std::snprintf(text, sizeof text, host_.GeneralText(kTextPingResult),
                      int32_t(host_.Time() - reinterpret_cast<PingMsg*>(msg)->pingTime));
        host_.ReceiveChat(text, msg->from);
        break;
    }
    case kRsDestroyPlayer: {
        const uint32_t dpid = reinterpret_cast<DpidMsg*>(msg)->dpid;
        if (dpid == game_.thisDpid) {
            host_.RemoteCleanup();
            host_.NormalDialog(host_.GeneralText(kTextSessionDestroyed));
            host_.ShutDown();
        } else {
            HandlePlayerDrop(dpid);
        }
        break;
    }
    default: return 0;
    }
    return 1;
}

// CDPlayHeroes::getRemoteData GOG 0x553040: the queue's first message (taken off on request), uncompressed into a new
// block when it was compressed (a failed uncompress destroys the message: null).
NetMsg* DPlayHeroes::GetRemoteData(uint8_t removeFromQueue, uint8_t* wasCompressed) {
    if (wasCompressed) *wasCompressed = 0;
    if (!game_.remoteOn) return nullptr;
    if (msgQueue_.empty()) return nullptr;
    NetMsg* msg = msgQueue_.front();
    if (msg) {
        if (removeFromQueue) msgQueue_.pop_front();
        if (msg->IsCompressed()) {
            NetMsg* plain = UncompressMsg(msg);
            if (!plain) {
                // The original destroys the message and leaves it queued unless it was taken off.
                DestroyMsg(msg);
                if (!removeFromQueue) msgQueue_.front() = nullptr;
                return nullptr;
            }
            if (removeFromQueue) DestroyMsg(msg);
            msg = plain;
            if (wasCompressed) *wasCompressed = 1;
        }
    }
    return msg;
}

// CDPlayHeroes::transmitRemoteData GOG 0x553220: to all, or to a player's DirectPlay id (none: done).
bool DPlayHeroes::TransmitRemoteData(NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) {
    uint32_t dpidTo = 0;
    if (toWho != kNetToAll) {
        dpidTo = game_.playerDpid(toWho);
        if (!dpidTo) return true;
    }
    return TransmitRemoteDataDpid(msg, dpidTo, compress, guaranteed);
}

// CDPlayHeroes::compressMsg GOG 0x5532b0: the payload deflated (level 6) behind a copy of the header; null when it
// does not fit (size * 1.2 + 12) or would not be smaller.
NetMsg* DPlayHeroes::CompressMsg(NetMsg* msg) {
    uint32_t compressedSize = uint32_t(double(msg->size) * 1.2) + 12;
    NetMsg* out = NewMsg(compressedSize);
    std::memcpy(out, msg, sizeof(NetMsg));
    compressedSize -= sizeof(NetMsg);
    if (res::zlib::Compress2(reinterpret_cast<uint8_t*>(out) + sizeof(NetMsg), &compressedSize,
                       reinterpret_cast<const uint8_t*>(msg) + sizeof(NetMsg), msg->size - sizeof(NetMsg), 6) != 0) {
        DestroyMsg(out);
        return nullptr;
    }
    out->size = compressedSize + sizeof(NetMsg);
    const uint32_t original = msg->size;
    out->uncompressedSize = original;
    if (out->size >= original) {
        DestroyMsg(out);
        return nullptr;
    }
    return out;
}

// CDPlayHeroes::uncompressMsg (inlined into getRemoteData).
NetMsg* DPlayHeroes::UncompressMsg(NetMsg* msg) {
    // A size the original faults or corrupts its heap on (UncompressBlockSize): not reproduced - a refusal is noted
    // and the message dropped like one that does not inflate.
    const std::optional<uint32_t> block = UncompressBlockSize(msg->uncompressedSize);
    NetMsg* out = block ? reinterpret_cast<NetMsg*>(new (std::nothrow) char[*block]) : nullptr;
    if (!out) {
        refusal::Note(__FILE__, __LINE__);
        return nullptr;
    }
    uint32_t destSize = *block;
    *out = *msg;
    destSize -= uint32_t(sizeof(NetMsg));
    if (res::zlib::Uncompress(reinterpret_cast<uint8_t*>(out) + sizeof(NetMsg), &destSize,
                              reinterpret_cast<const uint8_t*>(msg) + sizeof(NetMsg),
                              uint32_t(msg->size - sizeof(NetMsg))) != res::zlib::kOk) {
        DestroyMsg(out);
        return nullptr;
    }
    out->size = uint32_t(destSize + sizeof(NetMsg));
    return out;
}

// CDPlayHeroes::transmitRemoteDataDPID GOG 0x553370: stamped with this player's game position and DirectPlay id,
// compressed on request when it helps, sent.
bool DPlayHeroes::TransmitRemoteDataDpid(NetMsg* msg, uint32_t dpidTo, bool compress, bool guaranteed) {
    msg->from = game_.localGamePos;
    NetMsg* compressed = nullptr;
    msg->dpidFrom = game_.thisDpid;
    if (compress) {
        compressed = CompressMsg(msg);
        if (compressed) msg = compressed;
    }
    const bool result = SendIt(msg, dpidTo, guaranteed);
    if (compressed) DestroyMsg(compressed);
    return result;
}

// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// CDPlayHeroes::sendIt GOG 0x5533d0: up to six tries 200 ms apart; an invalid player (or parameter) is given up as
// sent (an invalid player destroyed and dropped); after the sixth failure the player is asked (15 s): retry from
// the start, or the game shuts down.
bool DPlayHeroes::SendIt(NetMsg* msg, uint32_t dpidTo, bool guaranteed) {
    // host: ShutDown - shutDown GOG 0x4f3690 (the retry refused)
    uint8_t sent = 0;
    int retries = 0;
    while (!sent && retries <= 5) {
        sent = Send(msg, msg->size, game_.thisDpid, dpidTo, guaranteed ? 1 : 0);
        if ((!sent && LastError() == kSendInvalidPlayer) || LastError() == kSendInvalidParameter) {
            char description[256];
            GetErrorDesc(LastError(), description);  // logged (nothing)
            if (LastError() == kSendInvalidPlayer) {
                DestroyPlayer(dpidTo);
                HandlePlayerDrop(dpidTo);
            }
            return true;
        }
        if (!sent) {
            char description[256];
            GetErrorDesc(LastError(), description);  // logged (nothing)
            host_.Delay(200);
        }
        if (sent) return true;
        if (retries >= 5) {
            if (host_.NormalDialogTimeOut(host_.GeneralText(kTextSendRetry))) {
                retries = -1;
            } else {
                host_.ShutDown();
                return false;
            }
        }
        ++retries;
    }
    return false;
}

// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// CDPlayHeroes::handlePlayerDrop GOG 0x553580: "player dropped" queued (the message's sender is the dropped id).
void DPlayHeroes::HandlePlayerDrop(uint32_t dpid) {
    DpidMsg m;
    m.header = NetMsg(kRsPlayerDropped, sizeof(DpidMsg));
    m.header.dpidFrom = dpid;
    m.dpid = dpid;
    QueueMsg(&m.header);
}

// CDPlayHeroes::queueMsg (inlined): a copy of the message at the queue's end.
void DPlayHeroes::QueueMsg(const NetMsg* msg) {
    NetMsg* copy = NewMsg(msg->size);
    std::memcpy(copy, msg, msg->size);
    msgQueue_.push_back(copy);
}

// CDPlayHeroes::setNetMsgHandler GOG 0x553770.
void DPlayHeroes::SetNetMsgHandler(void* handler, const std::function<void(void* to, void* from)>& copyHandler) {
    void* old = netMsgHandler_;
    netMsgHandler_ = handler;
    if (old && netMsgHandler_) copyHandler(netMsgHandler_, old);
}

}  // namespace h3::net
