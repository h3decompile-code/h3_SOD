// The local paths of remote.cpp (remote_local.h). GOG addresses.
#include "h3/game/remote_local.h"

#include "h3/ui/advmap/adv_chat.h"

namespace h3::game {

// remoteCleanup GOG 0x5544b0 (CChatManager::clearChat GOG 0x5540b0 inlined).
bool RemoteCleanup(RemoteGlobals& g, ui::advmap::ChatManager& chat) {
    g.gameMode = 0;
    g.mpNetProtocol = 0;
    chat.ClearChat();
    return !g.remoteOn;
}

// pollRemote GOG 0x5546b0.
// not ported (network, past the early return): playerData::isLocalHuman 0x4bad80, GameTime::get 0x4f82e0.
// not ported (network): the "player active" message's CDPlayHeroes::sendIt 0x5533d0, CDPlayHeroes::pollRemote 0x552b60.
bool PollRemote(const RemoteGlobals& g) { return g.gameOver || !g.remoteOn || !g.dplay; }

void PollRemoteFull(const RemoteGlobals& g, uint32_t& lastActiveUpdate, PollRemoteWorld& w) {
    if (PollRemote(g)) return;
    if (w.hasCurrentPlayer && w.currentLocalHuman) {
        if (lastActiveUpdate == 0) {
            lastActiveUpdate = w.time();
        } else if (int32_t(w.time() - lastActiveUpdate) > kPlayerActiveUpdateInterval) {  // elapsedSince: long
            lastActiveUpdate = w.time();
            if (w.sendPlayerActive) w.sendPlayerActive();
        }
    } else {
        lastActiveUpdate = 0;
    }
    if (w.dplayPoll) w.dplayPoll();
}

// transmitRemoteData GOG 0x5545f0.
// not ported (network): CDPlayHeroes::compressMsg 0x5532b0, CDPlayHeroes::sendIt 0x5533d0.
std::optional<int32_t> TransmitRemoteData(const RemoteGlobals& g) {
    if (g.remoteOn && g.dplay) return std::nullopt;
    return 0;
}

// transmitRemoteDataDPID GOG 0x554560.
// not ported (network): CDPlayHeroes::compressMsg 0x5532b0, CDPlayHeroes::sendIt 0x5533d0.
std::optional<int32_t> TransmitRemoteDataDpid(const RemoteGlobals& g) {
    if (g.remoteOn && g.dplay) return std::nullopt;
    return 0;
}

// CNetMsgHandler::CNetMsgHandler GOG 0x5577f0.
void ConstructNetMsgHandler(NetMsgHandler& h) {
    h.inPopup = 0;
    h.abortPopupMsg = 0;
}

// CNetMsgHandler::setAbortPopupMsg GOG 0x557910.
void SetAbortPopupMsg(NetMsgHandler& h, uint32_t netMsg) { h.abortPopupMsg = netMsg; }

// CNetMsgHandler::~CNetMsgHandler GOG 0x5578d0.
bool DestroyNetMsgHandler(const RemoteGlobals& g) { return !g.dplay; }

// CNetMsgHandlerPause::CNetMsgHandlerPause GOG 0x557e30 (the base's constructor inlined).
bool ConstructNetMsgHandlerPause(const RemoteGlobals& g, NetMsgHandler& h) {
    ConstructNetMsgHandler(h);
    return !g.dplay;
}

// CNetMsgHandlerPause::~CNetMsgHandlerPause GOG 0x557ee0.
bool DestroyNetMsgHandlerPause(const RemoteGlobals& g) { return !g.dplay; }

}  // namespace h3::game
