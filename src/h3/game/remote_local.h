#pragma once
// The local (no network) paths of the network layer (homm3-decomp remote.cpp; GOG addresses) that single-player and
// hot-seat games run: the clean-up after a game or the lobby, the per-frame poll, the transmissions and the message
// handlers the managers construct. Each returns false (or nullopt) where the original would go on into DirectPlay
// (g_remoteOn with a CDPlayHeroes): multiplayer over the network is out of scope (re/audit/not_planned.csv).
// Diff-tested by Diff_RemoteLocal.
#include <cstdint>
#include <functional>
#include <optional>

namespace h3::ui::advmap {
class ChatManager;
}

namespace h3::game {

struct RemoteGlobals {
    uint8_t gameMode = 0;        // g_gameMode 0x69d804
    int32_t mpNetProtocol = 0;   // g_mpNetProtocol 0x6989f0 (3: hot seat)
    int32_t remoteOn = 0;        // g_remoteOn 0x69954c
    uint32_t dplay = 0;          // g_dPlay 0x69d808 (CDPlayHeroes*)
    int32_t gameOver = 0;        // g_gameOver 0x6972b8
};

// remoteCleanup GOG 0x5544b0: the game mode and the protocol back to single (a hot seat ends here too), the chat
// cleared (CChatManager::clearChat GOG 0x5540b0 inlined); false: g_remoteOn - the session closed and the player
// destroyed (network).
bool RemoteCleanup(RemoteGlobals& g, ui::advmap::ChatManager& chat);

// pollRemote GOG 0x5546b0: nothing when the game is over, without g_remoteOn or without g_dPlay; false otherwise
// (the "player active" message and CDPlayHeroes::pollRemote: network).
bool PollRemote(const RemoteGlobals& g);

// pollRemote GOG 0x5546b0 past its early return (GF-NET-01): a local human's turn keeps g_lastActiveUpdate GOG 0x69d818
// (0: the first poll takes GameTime::get) and every 10 minutes (g_playerActiveUpdateInterval 600000, elapsedSince's
// signed difference) sends a CPlayerActiveMsg (RS_PLAYER_ACTIVE 1071, 0x14 bytes) to everyone through
// transmitRemoteData(msg, ALL, no compression, not guaranteed); another player's turn (or none) clears it; then
// CDPlayHeroes::pollRemote. The host gives the clock (read as often as the original reads it), the transmission and
// the poll.
constexpr int32_t kPlayerActiveUpdateInterval = 600000;
constexpr int32_t kRsPlayerActiveMsg = 1071;
constexpr uint32_t kPlayerActiveMsgSize = 0x14;
struct PollRemoteWorld {
    bool hasCurrentPlayer = false;    // g_currentPlayer GOG 0x69ccb0 != null
    bool currentLocalHuman = false;   // g_currentPlayer->isLocalHuman() (isHuman and m_isLocal)
    std::function<uint32_t()> time;   // GameTime::get GOG 0x4f82e0
    std::function<void()> sendPlayerActive;  // transmitRemoteData(CPlayerActiveMsg, ALL, false, false)
    std::function<void()> dplayPoll;         // CDPlayHeroes::pollRemote GOG 0x552b60
};
void PollRemoteFull(const RemoteGlobals& g, uint32_t& lastActiveUpdate, PollRemoteWorld& w);

// transmitRemoteData GOG 0x5545f0 / transmitRemoteDataDPID GOG 0x554560: 0 without g_remoteOn or g_dPlay; nullopt
// otherwise (the message compressed and sent: network).
std::optional<int32_t> TransmitRemoteData(const RemoteGlobals& g);
std::optional<int32_t> TransmitRemoteDataDpid(const RemoteGlobals& g);

// CNetMsgHandler (vtable 0x640f14) / CNetMsgHandlerPause (0x640f04), the base the managers' handlers derive from.
struct NetMsgHandler {
    uint8_t inPopup = 0;          // +4
    uint32_t abortPopupMsg = 0;   // +8 (CNetMsg*)
    uint32_t savedHandler = 0;    // +0xc: CNetMsgHandlerPause's
};
// CNetMsgHandler::CNetMsgHandler GOG 0x5577f0.
void ConstructNetMsgHandler(NetMsgHandler& h);
// CNetMsgHandler::setAbortPopupMsg GOG 0x557910.
void SetAbortPopupMsg(NetMsgHandler& h, uint32_t netMsg);
// CNetMsgHandler::~CNetMsgHandler GOG 0x5578d0: nothing without g_dPlay; false otherwise (detached from it when it is
// the current handler: network).
bool DestroyNetMsgHandler(const RemoteGlobals& g);
// CNetMsgHandlerPause::CNetMsgHandlerPause GOG 0x557e30: the base's fields; with g_dPlay (false) the current handler
// saved, this one installed and the saved one's popup state copied.
bool ConstructNetMsgHandlerPause(const RemoteGlobals& g, NetMsgHandler& h);
// CNetMsgHandlerPause::~CNetMsgHandlerPause GOG 0x557ee0: with g_dPlay (false) the saved handler back.
bool DestroyNetMsgHandlerPause(const RemoteGlobals& g);

}  // namespace h3::game
