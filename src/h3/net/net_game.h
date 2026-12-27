#pragma once
// The game side of a network game (homm3-decomp remote.cpp, advmgr.cpp, cursor.cpp, kb.cpp, game.cpp; GOG
// addresses): the players' network seats, the reactions to a dropped, dead, winning or losing player, the host
// hand-over, the turn hand-over to the local player, the message handlers (CNetMsgHandler, CAdvMgrNetMsgHandler,
// CNetMsgHandlerPause), the remote map changes and the network waits' message loops. The state is the image's: the
// game's player records (raw playerData, 0x168 bytes each, game +0x20ad0) and disabled flags, and the network
// globals. Everything outside this file is the host's (NetGameHost: chat, dialogs, the transport, loading, the adventure
// screen). Diff-tested by Diff_NetGame (the image's callees trapped, the same calls logged by both sides).
#include <array>
#include <cstdint>
#include <climits>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/net/remote.h"

namespace h3::net {

// eRS_Messages of the game side.
enum : int32_t {
    kRsGameTransmitMain = 1001, kRsGameTransmitReq = 1002, kRsGameTransmitEnd = 1003, kRsChat = 1004,
    kRsCombatInit = 1005, kRsHeroLevelUpdate = 1011, kRsReadyToPlay = 1012, kRsAllReadyToPlay = 1013,
    kRsTurnUpdate = 1016, kRsPlayerDropUpdate = 1017, kRsPlayerDead = 1018, kRsPlayerWon = 1019, kRsPlayerLost = 1020,
    kRsSetVisibility = 0x3fd, kRsResetVisibility = 0x3fe, kRsCombatType = 0x3f1, kRsMapChangeStart = 1049,
    kRsMoveHero = 0x41a, kRsTeleportHero = 0x41b, kRsClaimMine = 0x41c, kRsClaimTown = 0x41d,
    kRsClaimGenerator = 0x41e, kRsClaimGarrison = 0x41f, kRsClaimShipyard = 0x420, kRsBuildBoat = 0x421,
    kRsEraseObject = 0x422, kRsDeadHero = 0x423, kRsRecruitHero = 0x424, kRsDeadPlayer = 0x425, kRsHideHero = 0x426,
    kRsMapChangeEnd = 1063, kRsTradeRequest = 1064, kRsTradeRequestDone = 1065, kRsHeroUpdate = 1066,
    kRsGiveMeStuff = 1070, kRsGift = 1074, kRsGiftRequest = 1075, kRsNormalWin = 1078, kRsGameTransmitAck = 1080,
    kRsGameXferConfirmEnd = 1081
};

constexpr int kNumPlayers = 8;
constexpr int kPlayerRecordSize = 0x168;  // playerData
constexpr int kHeroRecordSize = 0x492;    // hero
constexpr int kNumHeroes = 156;

// playerData's network fields.
namespace player_field {
constexpr int kResources = 0x9c, kDpid = 0xc8, kName = 0xcc, kIsLocal = 0xe1, kIsHuman = 0xe2, kQuickCombat = 0xe4,
              kNumHeroes = 0x01, kHeroes = 0x08, kRecruits = 0x28, kNumTowns = 0x3e, kTownIds = 0x40;
}

// CNetPlayerInfo (0x20).
struct NetPlayerInfo {
    uint32_t dpid = 0;     // +0x00
    char name[24] = {};    // +0x04
    int32_t version = 0;   // +0x1c
};
static_assert(sizeof(NetPlayerInfo) == 0x20, "CNetPlayerInfo");

// The game and the globals these functions read and write.
struct NetGameState {
    std::array<std::array<uint8_t, kPlayerRecordSize>, kNumPlayers> players{};  // game +0x20ad0
    // game +0x1f634 m_numPlayers, +0x1f635 m_numDeadPlayers: the bytes a disabled-flag index of -2 / -1 writes.
    uint8_t numPlayers = 0, numDeadPlayers = 0;
    // Set when a dead player's position outside 0..7 wrote m_numPlayers / m_numDeadPlayers or the date (the host hands
    // those back to the game and clears it).
    bool disabledNeighbourWritten = false;
    std::array<int8_t, kNumPlayers> playerDisabled{};                           // game +0x1f636
    uint8_t isCheater = 0;                // game +0x1f69c (m_isCheater)
    uint16_t day = 1, week = 1, month = 1;  // game +0x1f63e m_day / m_week / m_month
    // game +0x1f879 m_mapHeader.m_teamInfo; a player past 7 reads the header's next bytes (+0x1f881..), kept here.
    std::array<int8_t, 16> teams{};

    int32_t remoteOn = 0;                 // g_remoteOn 0x69954c
    uint8_t gameMode = 0;                 // g_gameMode 0x69d804
    uint8_t followPlayerMode = 0;         // g_followPlayerMode 0x682a38
    uint8_t weMoved = 0;                  // g_weMoved 0x69d80e
    NetPlayerInfo thisNetPlayerInfo;      // g_thisNetPlayerInfo 0x69d608
    char networkDefaultName[21] = {};     // g_config.m_networkDefaultName (g_config 0x698758 + 0xbf)
    char rcFile[13] = {};                 // g_config.m_rcFile (+0x98)
    char scFile[13] = {};                 // g_config.m_scFile (+0xb2)
    int32_t videoGameState = 0;           // g_videoGameState 0x69923c (CNetPlayerInfo's version)
    int32_t netLocalGamePos = 0;          // g_netLocalGamePos 0x69cca8
    int32_t playerTurn = 0;               // g_playerTurn 0x69d810
    // g_currentPlayer 0x69ccb0: an index into players (any value: -1 is the record before the array, as the
    // original's &players[-1]); kNullPlayer for a null pointer.
    static constexpr int32_t kNullPlayer = INT32_MIN;
    int32_t currentPlayer = kNullPlayer;
    uint8_t curPlayerBit = 0;             // g_curPlayerBit 0x69ccc4
    int32_t curWatchPlayer = 0;           // g_curWatchPlayer 0x69778c
    uint8_t mapVisibilityBit = 0;         // g_mapVisibilityBit 0x69ccbc
    uint8_t playerDrop = 0;               // g_playerDrop 0x69d80d
    int32_t defeatedAllPlayers = 0;       // g_defeatedAllPlayers 0x699510
    int32_t gameOver = 0;                 // g_gameOver 0x6972b8
    uint8_t normalVictory = 0;            // g_normalVictory 0x69951c
    uint8_t goSolo = 0;                   // g_goSolo 0x691209
    int32_t soloPos = 0;                  // g_soloPos 0x69120c
    int32_t thisNetGotAdventureControl = 0;  // g_thisNetGotAdventureControl 0x697788
    int32_t localGamePos = 0;             // g_localGamePos 0x699554
    int32_t mpNetProtocol = 0;            // g_mpNetProtocol 0x6989f0 (3: hot seat)
    int32_t numHumanPlayers = 0;          // g_numHumanPlayers 0x699274
    int32_t lastCheaterState = 0;         // g_lastCheaterState 0x691678
    int32_t lastDebugState = 0;           // g_lastDebugState 0x69167c
    int32_t debugLevel = 0;               // g_debugLevel 0x6989c8
    uint32_t forceSwitchMusic = 0;        // g_forceSwitchMusic 0x699544
    int32_t monthType = 0, monthTypeExtra = 0, weekType = 0, weekTypeExtra = 0;  // 0x698834 / 0x697748 / 0x697750 / 0x6983fc
    int32_t playSounds = 0;               // g_soundManager->m_playSounds (+0x84)
    int32_t currentTerrainMusic = -1;     // g_soundManager->m_currentTerrainMusic
    int32_t lastHoverX = 0;               // g_advManager->m_lastHoverX (+0xec)
    int32_t bottomViewType = 0;           // g_advManager->m_bottomViewType (+0x394)
    int32_t bottomViewOverride = 0;       // g_advManager->m_bottomViewOverride (+0x398)
    char text[512] = {};                  // g_text 0x6973d8 (the sprintf buffer)
    // The connection's globals.
    uint8_t mPlayer = 0;                  // g_mPlayer 0x699550 (launched by MPlayer)
    uint8_t mPlayerHost = 0;              // g_mPlayerHost 0x699551
    char tcpAddress[21] = {};             // g_tcpAddress 0x697758
    int32_t mpBaseType = 0;               // g_mpBaseType 0x6994e4
    uint8_t dpsdInside = 0;               // dpsd's g_inside 0x69d814
    uint8_t configAfterName = 0;          // g_config +0xd4: lobbyLaunchConnect's NUL at networkDefaultName[21]
    char mapName[256] = {};               // g_mapName 0x6993e0
    char setupFilename[251] = {};         // game +0x1f6d9 (m_setup.m_filename, setup +0x39)
    char setupPath[100] = {};             // game +0x1f7d4 (m_setup.m_path, setup +0x134)
    // The network battle's globals.
    uint8_t combatRetreated = 0;          // g_combatRetreated
    uint8_t combatSurrendered = 0;        // g_combatSurrendered
    std::array<int32_t, 2> combatControlNetPos{};  // g_combatControlNetPos: the seats controlling the two sides

    // A peer's player position outside 0..7 (GF-NET-OOR-1): the record the original lays over the game object at
    // game +0x20ad0 + p * 0x168 with no check. The host gives its bytes (map::OverlaidPlayer: the hero records for
    // p >= 8); nullopt (or no function) where they are unknown, and the step is refused.
    std::function<std::optional<uint8_t>(int32_t player, uint32_t off)> overlaidRecordByte;
    // Set by a handler that refuses a step (unknown memory, the out-of-range rule) before any of its effects; the host
    // reports it and clears it.
    std::string refused;

    // m_playerDisabled[i] as the original indexes it (game +0x1f636 + i, no check): the flags for 0..7 and the
    // neighbouring fields the session holds (-2 m_numPlayers, -1 m_numDeadPlayers, 8..13 m_day / m_week / m_month,
    // little-endian bytes); nullptr outside -2..13 (fields this state does not hold).
    uint8_t* DisabledByte(int32_t i);
    const uint8_t* DisabledByte(int32_t i) const { return const_cast<NetGameState*>(this)->DisabledByte(i); }
    // isHuman / the name (to its NUL, unbounded) of the record p, overlaid ones included; nullopt: an unknown byte.
    std::optional<bool> HumanAnyRecord(int32_t p) const;
    std::optional<std::string> NameAnyRecord(int32_t p) const;

    // playerData accessors.
    uint8_t* Player(int i) { return players[size_t(i)].data(); }
    const uint8_t* Player(int i) const { return players[size_t(i)].data(); }
    uint32_t Dpid(int i) const { uint32_t v; std::memcpy(&v, Player(i) + player_field::kDpid, 4); return v; }
    void SetDpid(int i, uint32_t v) { std::memcpy(Player(i) + player_field::kDpid, &v, 4); }
    char* Name(int i) { return reinterpret_cast<char*>(Player(i) + player_field::kName); }
    // playerData::isHuman GOG 0x4bada0.
    bool IsHumanRecord(int i) const { return Player(i)[player_field::kIsHuman] != 0; }
    // playerData::isLocalHuman GOG 0x4bad80: human and local.
    bool IsLocalHumanRecord(int i) const { return IsHumanRecord(i) && Player(i)[player_field::kIsLocal] != 0; }
    // game::isHuman GOG 0x4ce940: a position outside 0..7 asks player 0.
    bool IsHuman(int pos) const { return IsHumanRecord(pos >= kNumPlayers || pos < 0 ? 0 : pos); }
};

// The outside world.
// A connection the host created (the original's CDPlayConnection*), opaque to the game code; 0 for none.
// Pointer-sized: the host keeps a heap pointer in it.
using NetConnection = uintptr_t;

class NetGameHost {
public:
    virtual ~NetGameHost() = default;
    virtual const char* GeneralText(int id) = 0;  // g_generalText (genrltxt.txt)
    // not ported (the host's): CChatManager::systemMsg GOG 0x553aa0 / playerDropMsg GOG 0x553b60 (their formatted text), receiveChat GOG
    // not ported (the host's): 0x554a20 (a chat line from a player).
    virtual void ChatSystemMsg(const std::string& text) = 0;
    virtual void ChatPlayerDropMsg(const std::string& text) = 0;
    virtual void ReceiveChat(const char* text, int32_t from) = 0;
    // not ported (the host's): normalDialog GOG 0x4f6570 / normalDialogTimeOut GOG 0x4f6530 (all twelve arguments; the dialog's answer is
    // DialogReturn: g_windowManager->m_dialogReturn).
    virtual void NormalDialog(const char* text, const std::array<int32_t, 11>& args) = 0;
    virtual void NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& args) = 0;
    virtual int32_t DialogReturn() = 0;
    virtual void ShutDown() = 0;                                        // not ported (the host's): shutDown(0) GOG 0x4f3690
    // not ported (the host's): remoteCleanup's callees: CChatManager::clearChat GOG 0x5540b0 (inlined: the chat lines' kill times and the
    // count cleared) and g_dPlay's destroyPlayer / closeSession / scalar deleting destructor (null after it).
    virtual void ClearChat() = 0;
    virtual bool HasDPlay() = 0;
    // &g_dPlay->m_netMsgHandler (+0xf0): the session's current handler, for SetSessionNetMsgHandler; null: no g_dPlay
    // (or a host without a session object).
    virtual void** SessionHandlerSlot() { return nullptr; }
    virtual void DestroyPlayer(uint32_t dpid) = 0;
    virtual void CloseSession() = 0;
    virtual void DeleteDPlay() = 0;
    virtual void WritePrefs() = 0;                                      // not ported (the host's): writePrefs GOG 0x50c1b0
    // not ported (the host's): The transport: transmitRemoteData GOG 0x5545f0 / transmitRemoteDataDPID GOG 0x554560, getRemoteData GOG
    // not ported (the host's): 0x554400 (an owned message or null), g_dPlay's isHost / enumPlayers / destroyPlayer.
    virtual int32_t Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) = 0;
    virtual int32_t TransmitDpid(const NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed) = 0;
    virtual NetMsg* GetRemoteData() = 0;
    virtual bool IsHost() = 0;
    virtual std::vector<uint32_t> EnumPlayers() = 0;  // CDPlay::enumPlayers: the session's player ids
    virtual std::string PlayerName(int32_t pos) = 0;  // not ported (the host's): game::getPlayerName GOG 0x4ceb60
    // not ported (the host's): displayVCWinLoss GOG 0x4f15e0 / displayLCWinLoss GOG 0x4f2960 over the message's condition (its bytes are
    // stored into the game's map header first for a win), the network flag set.
    virtual void DisplayVcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) = 0;
    virtual void DisplayLcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) = 0;
    virtual void StoreVictoryCondition(const uint8_t* condition) = 0;  // game.m_mapHeader.m_victoryCondition = ...
    // onPlayerDropUpdateMsg's reload: the pointer, the "reloading" text dialog, the hourglass, the loads.
    virtual void SetPointer(int32_t frame, int32_t set) = 0;           // not ported (the host's): mouseManager::setPointer GOG 0x50cca0
    virtual void TextDialogOpen(const char* text) = 0;                 // CTextDialog(0x12) setup + open(0, 1)
    virtual void TextDialogClose() = 0;                                // CTextDialog::close(1) and its destructor
    virtual void HourGlassStart() = 0;                                 // not ported (the host's): CHourGlass::CHourGlass(1) GOG 0x557f80
    virtual void HourGlassStop() = 0;                                  // CHourGlass::stop / its destructor
    virtual bool LoadGame(const char* file, int32_t isOrigData, int32_t isQuickLoad) = 0;  // not ported (the host's): game::loadGame GOG 0x4bf330
    virtual void SaveGame(const char* file) = 0;                       // not ported (the host's): game::saveGame(file, 0, 0, 0, 1) GOG 0x4beea0
    virtual void NextPlayer() = 0;                                     // not ported (the host's): game::nextPlayer GOG 0x4c6fe0
    // onPlayerDropUpdateMsg's loadGame where the host reloads later (its screen closes first: the game it shows is the
    // one replaced): true - the handler stops after the load and the host calls OnPlayerDropUpdateResume(dpid) on the
    // reloaded game. The default reloads in place (false).
    virtual bool DeferDropReload(uint32_t dpid) {
        (void)dpid;
        return false;
    }
    virtual void SaveTurnBegin() {}  // HD+ (0x0109a5c0): saveGame("TURN_BEGIN", 1, 1, 1, 0), its save of every turn
    virtual void StartLocalPlayerTurnHook() {}                         // (ours: advManager::startLocalPlayerTurn)
    // startLocalPlayerTurn's adventure calls.
    virtual void ComputeAdvNetControl() = 0;   // not ported (the host's): computeAdvNetControl GOG 0x41a660
    virtual void CancelComputerScreen() = 0;   // not ported (the host's): game::cancelComputerScreen GOG 0x4ca530
    virtual void TurnDurationStart() = 0;      // not ported (the host's): CTurnDuration::start GOG 0x557d90
    virtual void TurnDurationClear() = 0;      // not ported (the host's): CTurnDuration::clear GOG 0x557d60
    virtual bool TurnDurationExpired() = 0;    // not ported (the host's): CTurnDuration::isExpired GOG 0x557aa0
    virtual void StartAiTheme() = 0;           // not ported (the host's): startAITheme GOG 0x4c6f40
    virtual uint32_t Time() = 0;               // not ported (the host's): GameTime::get GOG 0x4f82e0
    virtual void DoNewTurn() = 0;              // not ported (the host's): game::doNewTurn GOG 0x4cc7d0
    virtual void UpdateHeroLocators() = 0;     // not ported (the host's): TAdventureMapWindow::updateHeroLocators(-1, 1, 1) GOG 0x4032e0
    virtual void UpdateTownLocators() = 0;     // not ported (the host's): TAdventureMapWindow::updateTownLocators(-1, 1, 1) GOG 0x403420
    virtual void UpdateResourceDisplay(bool draw, bool update) = 0;  // not ported (the host's): GOG 0x403f00
    virtual void MouseCoords(int32_t& x, int32_t& y) = 0;  // not ported (the host's): mouseManager::mouseCoords GOG 0x50d500
    virtual void ProcessHover(int32_t x, int32_t y) = 0;   // not ported (the host's): advManager::processHover GOG 0x40e360
    // popupPlayerTurnInfo's window calls on g_hwndApp (USER32 IsIconic / ShowWindow(SW_RESTORE) /
    // SetForegroundWindow, KERNEL32 Sleep), the sound.
    virtual bool IsIconic() = 0;
    virtual void ShowWindowRestore() = 0;
    virtual void SetForegroundWindow() = 0;
    virtual void Sleep(uint32_t ms) = 0;
    virtual void StopMp3() = 0;                // not ported (the host's): soundManager::stopMP3 GOG 0x59b010
    virtual uint32_t LoadPlaySample(const char* name) = 0;  // not ported (the host's): loadPlaySample GOG 0x59a470
    virtual void ClearMemSample(uint32_t sample) = 0;       // not ported (the host's): clearMemSample GOG 0x59a410
    virtual void OverrideBottomView(int32_t view, int32_t time) = 0;  // not ported (the host's): advManager::overrideBottomView GOG 0x415d60
    // The adventure handler's calls.
    virtual void UpdBottomView(bool forceUpdate, bool drawWindow, bool update) = 0;  // not ported (the host's): GOG 0x415de0
    virtual void SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range) = 0;  // not ported (the host's): GOG 0x49d160
    // not ported (the host's): updateRadar(1, 1, 0, 0, 0) GOG 0x413790, completeDraw(0) GOG 0x40f870 and updateScreen(0, 0) GOG 0x40f270, all
    // three inlined into the handler's visibility arms in retail.
    virtual void RedrawAfterVisibility() = 0;
    virtual void ExtendedDialog(const std::string& text, int32_t resource, int32_t qualifier) = 0;  // not ported (the host's): GOG 0x4f7690
    virtual void HeroSwap(int32_t left, int32_t right) = 0;  // not ported (the host's): advManager::heroSwap GOG 0x4aadf0
    virtual bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) = 0;  // the host calls h3/net/save_transfer ReceiveSaveGame
    virtual bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) = 0;  // the host calls h3/net/save_transfer TransmitSaveGame
    virtual void DoNetCombat(NetMsg* msg) = 0;  // the host calls h3/net/net_combat DoNetCombat
    virtual const char* ColorName(int32_t player) = 0;     // g_colors (the colour names)
    virtual const char* ResourceName(int32_t resource) = 0;  // g_resourceNames
    virtual int32_t HeroMobility(int32_t hero) = 0;  // not ported (the host's): hero::getMobility() GOG 0x4e4d90
    // processMapChangeNew's callees (its on* arms are inlined into it in retail and ported here).
    virtual void TeleportTo(int32_t hero, uint32_t point, int32_t a, int32_t b, int32_t c, int32_t d) = 0;  // not ported (the host's): GOG 0x41d930
    virtual void ClaimMine(int32_t mine, int32_t player, int32_t action) = 0;        // not ported (the host's): game::claimMine GOG 0x4c66e0
    virtual void ClaimTown(int32_t town, int32_t player, bool a, bool b) = 0;         // not ported (the host's): game::claimTown GOG 0x4c61e0
    virtual void CreateBoat(int32_t x, int32_t y, int32_t z, int32_t owner, bool a, bool b) = 0;  // not ported (the host's): GOG 0x4bb250
    // not ported (the host's): advManager::getCell GOG 0x412bd0 + advManager::eraseObj(cell, point, 0) GOG 0x4aabb0.
    virtual void EraseObject(uint32_t point) = 0;
    virtual void HeroDeallocate(int32_t hero, bool gameLoaded, bool remoteMove) = 0;  // not ported (the host's): hero::deallocate GOG 0x4d9ec0
    virtual void HeroObscureCell(int32_t hero) = 0;  // not ported (the host's): type_obscuring_object::obscureCell(HERO, id) GOG 0x4d75d0
    virtual void ClaimGenerator(int32_t id, int32_t player) = 0;   // not ported (the host's): game::claimGenerator GOG 0x4c67b0
    virtual void ClaimGarrison(int32_t id, int32_t player) = 0;    // not ported (the host's): game::claimGarrison GOG 0x4c6960
    virtual void ClaimShipyard(uint32_t point, int32_t player) = 0;  // not ported (the host's): game::claimShipyard GOG 0x4c6a30
    virtual void CompleteDraw(bool force) = 0;                      // not ported (the host's): advManager::completeDraw(bool) GOG 0x40f870
    virtual void UpdateScreen(int32_t a, int32_t b) = 0;            // not ported (the host's): advManager::updateScreen GOG 0x40f270
    // onMoveHero's / onHideHero's calls.
    // A type_point is 4 bytes: x in bits 0..9 of the first word, y in bits 0..9 and z in bits 10..13 of the second
    // (signed bit fields).
    virtual bool HeroAt(int32_t hero, const uint8_t point[4]) = 0;  // not ported (the host's): hero::getLocation GOG 0x42ec70 == point
    virtual void SetHeroContext(int32_t hero, int32_t inMove, bool waiting, bool draw) = 0;  // not ported (the host's): GOG 0x417b20
    virtual void SetTownContext(int32_t town, bool waiting, bool update) = 0;  // not ported (the host's): GOG 0x417830
    // not ported (the host's): advManager::moveHero GOG 0x4805e0 (its event cell's type, or -1 without one) and doAIEvent GOG 0x4acca0.
    virtual int32_t MoveHero(int32_t dir, bool standEnd, uint8_t triggerPoint[4]) = 0;
    virtual void DoAiEvent(int32_t hero, const uint8_t triggerPoint[4]) = 0;
    virtual bool HeroExists(int32_t hero) = 0;  // not ported (the host's): game::getHero GOG 0x4317d0 != 0
    virtual void HeroRestoreCell(int32_t hero) = 0;  // not ported (the host's): type_obscuring_object::restoreCell GOG 0x4d76e0
    virtual uint8_t* HeroRecord(int32_t hero) = 0;   // game.m_heroes[hero] (0x492 bytes)
    // not ported (the host's): hero::operator= GOG 0x406480 (memberwise: the hero's std::string members are copied, not their bytes) of a
    // record carried in a message into game.m_heroes[hero].
    virtual void CopyHero(int32_t hero, const uint8_t* record) = 0;
    virtual uint8_t* TownRecord(int32_t town) = 0;   // not ported (the host's): game.m_towns (game::getTown GOG 0x42ba30)
    // handleRemoteDeadPlayerExit's writes on game.m_heroes[hero]: m_maxMovePoints = m_movePoints = getMobility() (GOG
    // 0x4e4d90), then m_isSleeping = 0 with wake (a town's garrison hero). The default goes through HeroRecord /
    // HeroMobility; a host whose heroes are not records writes its own.
    virtual void ResetHeroMobility(int32_t hero, bool wake);
    // onRecruitHero's writes on game.m_heroes[hero]: m_x / m_y / m_z, m_flags 0, m_facing kFacingE (2), m_owner, then
    // obscureCell. The default writes HeroRecord and calls HeroObscureCell.
    virtual void PlaceRemoteRecruit(int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner);
    // game::getTown(town)->m_garrisonHeroId (GOG 0x42ba30). The default reads TownRecord.
    virtual int32_t TownGarrisonHero(int32_t town);
    // The session (g_dPlay, a CDPlayHeroes) and the lobby.
    // not ported (the host's): new CDPlayHeroes: CDPlayLobby::CDPlayLobby GOG 0x498870 and the inlined constructor
    virtual void NewDPlay() = 0;
    virtual bool DPlayInit() = 0;           // not ported (the host's): CDPlayLobby::init GOG 0x498a60 (slot 1)
    virtual void DPlaySetGuid() = 0;        // not ported (the host's): CDPlay::setGuid GOG 0x496c70 (guidHeroes3)
    // not ported (the host's): CDPlay::getErrorDesc GOG 0x497c50 of getLastError (m_res): the description into out
    virtual void DPlayErrorDesc(char* out) = 0;
    virtual void MessageBeep() = 0;         // USER32 MessageBeep(0)
    // not ported (the host's): CDPlayLobby::createTCPIPConnection GOG 0x498d80, createIPXConnection GOG 0x499150
    // not ported (the host's): createModemConnection GOG 0x4994b0, createSerialConnection GOG 0x499700
    // (each a connection handle, 0 for none). comPortInfo: the serial settings' pointer, passed through.
    virtual NetConnection CreateTcpipConnection(const char* address, const char* name) = 0;
    virtual NetConnection CreateIpxConnection(const char* name) = 0;
    virtual NetConnection CreateModemConnection(const char* name, const char* phone) = 0;
    virtual NetConnection CreateSerialConnection(const char* name, uintptr_t comPortInfo) = 0;
    virtual bool DPlayInitConnection(NetConnection connection) = 0;  // not ported (the host's): CDPlay::initConnection GOG 0x496d70
    virtual void DeleteConnection(NetConnection connection) = 0;     // delete CDPlayConnection (its buffer)
    // ADVAPI32 RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ) == ERROR_SUCCESS, RegCloseKey.
    virtual bool RegOpenKey(const char* key) = 0;
    virtual void RegCloseKey() = 0;
    virtual bool TestLobbied() = 0;  // not ported (the host's): CDPlayLobby::testLobbied GOG 0x498b70
    // not ported (the host's): CDPlayLobby::registerApp GOG 0x4989a0 (with guidHeroes3)
    virtual void RegisterApp(const char* app, const char* file, const char* commandLine, const char* exe) = 0;
    // not ported (the host's): CDPlay::hostSession GOG 0x496db0, joinSession GOG 0x496e60, enumSessions GOG 0x497440
    virtual bool HostSession(const char* name, uint32_t flags, uint32_t maxPlayers) = 0;
    virtual bool EnumSessions(uint32_t timeout, uint32_t flags, uint32_t& count) = 0;  // into a CAutoArray
    virtual bool JoinFirstSession() = 0;   // joinSession(&sessions.get(0)->m_guidInstance, 0)
    virtual void DestroySessions() = 0;    // CAutoArray<CDPlaySession>::destroy(1) GOG 0x512570
    virtual uint32_t CreatePlayer(const char* name, int32_t version) = 0;  // not ported (the host's): CDPlay::createPlayer GOG 0x496fc0
    // not ported (the host's): NewSMapHeader::get GOG 0x4c5e00 (the game's map header from the setup's map)
    virtual void MapHeaderGet(const char* path, const char* file) = 0;
    // The lobby's connection settings: CDPlayLobby::getConnectionSettings GOG 0x498ae0 (false: none), the flags the
    // caller reads and changes, setConnectionSettings GOG 0x498be0, connect GOG 0x498cd0, the record deleted.
    struct LobbySettings {
        uint32_t flags = 0, sessionFlags = 0, maxPlayers = 0, currentPlayers = 0;
        std::string playerName;
    };
    virtual bool GetConnectionSettings(LobbySettings& out) = 0;  // not ported (the host's): GOG 0x498ae0
    virtual bool SetConnectionSettings(const LobbySettings& in) = 0;  // not ported (the host's): GOG 0x498be0
    virtual bool LobbyConnect() = 0;  // not ported (the host's): CDPlayLobby::connect GOG 0x498cd0
    virtual void DeleteConnectionSettings() = 0;

    // not ported (the host's): CWaitForRemoteBattleDlg's m_combatInitMsg.readMessage(msg): t_complex_net_message::readMessage GOG 0x512e00
    // not ported (the host's): (CCombatInitMsg::read GOG 0x4ad1f0).
    virtual void ReadCombatInit(const NetMsg* msg) = 0;
};

// CNetPlayerInfo::CNetPlayerInfo GOG 0x57f720: no player, an empty name, the game's version.
NetPlayerInfo MakeNetPlayerInfo(const NetGameState& s);
// playerData::assignNetInfo GOG 0x4ba130 (playerData::setName inlined: strncpy of 20).
void AssignNetInfo(NetGameState& s, int player, const NetPlayerInfo& info);
// playerData::clearNetInfo GOG 0x4ba170.
void ClearNetInfo(NetGameState& s, NetGameHost& h, int player);
// game::onSameTeam GOG 0x5296d0.
bool OnSameTeam(const NetGameState& s, int32_t a, int32_t b);
// game::getGamePosFromDPID GOG 0x4cec20.
int32_t GetGamePosFromDpid(const NetGameState& s, uint32_t dpid);
// game::getLocalPlayerGamePos GOG 0x4cea20 (getLastHuman: 7 down to 0, else 0).
int32_t GetLocalPlayerGamePos(const NetGameState& s);
// computeAdvNetControl GOG 0x41a660: g_thisNetGotAdventureControl - 1 without a network game; else this machine has
// the adventure's control when the turn is a local human's: for a disabled current player the first living human after
// it (wrapping), else the last living human of the scan from two seats after it round to it (the original's loop
// steps before it tests: the seat after the current one is skipped); isLocalHuman of none (-1) is false. false: refused
// (g_netLocalGamePos outside 0..7: the original indexes the disabled flags with it).
bool ComputeAdvNetControl(NetGameState& s);
// getNextHumanPlayer GOG 0x4f4ba0: the next human, not disabled player after `start`; -1 when none.
int32_t GetNextHumanPlayer(const NetGameState& s, int32_t start);

// createDPlayObject GOG 0x5555b0, dpsd (remote.cpp, inlined into initConnection), initConnection GOG 0x5556e0,
// testIfLobbyLaunched GOG 0x555920, handleMPlayerLaunch GOG 0x555aa0, lobbyLaunchConnect GOG 0x555ef0.
uint8_t CreateDPlayObject(NetGameState& s, NetGameHost& h);
void Dpsd(NetGameState& s, NetGameHost& h, int line);
uint8_t InitConnection(NetGameState& s, NetGameHost& h, const char* addressOrPhone, uintptr_t comPortInfo);
bool TestIfLobbyLaunched(NetGameState& s, NetGameHost& h);
uint8_t HandleMPlayerLaunch(NetGameState& s, NetGameHost& h);
uint8_t LobbyLaunchConnect(NetGameState& s, NetGameHost& h);

// The game's messages (header + payload).
struct MsgPlayerPos { NetMsg h; int32_t pos; };          // CTurnUpdateMsg, CPlayerDeadMsg, CNormalWinMsg, CPlayerDroppedMsg
struct MsgDpid { NetMsg h; uint32_t dpid; };             // CPlayerDropUpdateMsg, CDestroyPlayerMsg
// CMCClaimGarrison::CMCClaimGarrison GOG 0x4c23e0.
struct MsgClaimGarrison { NetMsg h; int32_t garrison; int32_t player; };
MsgClaimGarrison MakeClaimGarrison(int32_t id, int32_t player);

// remoteCleanup GOG 0x5544b0 (with its network part; h3/game/remote_local has the local one for a game without the
// session): the mode and protocol back to single, the chat cleared, this machine's player destroyed and the session
// closed and deleted, g_remoteOn off and this machine's record reset.
void RemoteCleanupNet(NetGameState& s, NetGameHost& h);
// initRemote GOG 0x554410: the game mode, the follow mode and "we moved" cleared, this machine's player record reset
// (CNetPlayerInfo inlined: its name bytes after the first are the temporary's stack garbage in the original - ours
// zero) and named after the player, the preferences written, g_remoteOn on.
uint8_t InitRemote(NetGameState& s, NetGameHost& h, int32_t mpType, const char* userName);
// updateCurrentPlayers GOG 0x5562e0 (isValidHuman inlined): every seat whose id left the session loses it.
void UpdateCurrentPlayers(NetGameState& s, NetGameHost& h);
// handlePlayerDrop GOG 0x556430 (getPlayerPos / getPriorPlayer inlined).
void HandlePlayerDrop(NetGameState& s, NetGameHost& h, uint32_t dpid);
// handleNewHost (inlined into CLevelPickWaitDlg::handleMessage and CNetMsgHandler::handleNetMsg).
void HandleNewHost(NetGameState& s, NetGameHost& h);
// onPlayerDropUpdateMsg GOG 0x5565e0: the last save reloaded (sc, else rc file), the dropped seat cleared, the turn
// back to this machine.
void OnPlayerDropUpdateMsg(NetGameState& s, NetGameHost& h, uint32_t dpid);
// The rest of onPlayerDropUpdateMsg after its loadGame (a host that deferred the reload calls it on the reloaded game):
// the current players, the dropped seat cleared, the positions, then nextPlayer (g_weMoved: g_playerDrop set) or
// startLocalPlayerTurn.
void OnPlayerDropUpdateResume(NetGameState& s, NetGameHost& h, uint32_t dpid);
// handlePlayerDead GOG 0x556780 (getNextHumanPlayer inlined).
void HandlePlayerDead(NetGameState& s, NetGameHost& h, int32_t deadGuy, uint8_t showMsg);
// handlePlayerWon GOG 0x556940 / handlePlayerLost GOG 0x5569a0 / handleNormalWinMsg GOG 0x5569f0.
void HandlePlayerWon(NetGameState& s, NetGameHost& h, const NetMsg* msg);
void HandlePlayerLost(NetGameState& s, NetGameHost& h, const NetMsg* msg);
void HandleNormalWinMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg);
// handleRemoteDeadPlayerExit GOG 0x4f4c00.
void HandleRemoteDeadPlayerExit(NetGameState& s, NetGameHost& h, int32_t dpGamePos, uint8_t showMsg);
// sendMapChange GOG 0x482390.
void SendMapChange(const NetGameState& s, NetGameHost& h, const NetMsg* change);

// CNetMsgHandler (vtable 0x640f14): the popup latch and the parked message.
class NetMsgHandlerBase {
public:
    virtual ~NetMsgHandlerBase() = default;
    // CNetMsgHandler::checkHandleNet GOG 0x557860.
    virtual NetMsg* CheckHandleNet(NetGameState& s, NetGameHost& h, uint8_t inPopup, uint8_t* msgReceived);
    // CNetMsgHandler::getAbortPopupMsg GOG 0x557900.
    virtual NetMsg* GetAbortPopupMsg();
    // CNetMsgHandler::copy GOG 0x555150.
    void Copy(NetMsgHandlerBase& other) {
        inPopup = other.inPopup;
        abortPopupMsg = other.GetAbortPopupMsg();
    }
    // CNetMsgHandler::handleNetMsg GOG 0x557920 (pure in the class, called by the derived ones): a new host handled
    // (or parked in a popup), a lost session shut down; the message destroyed.
    virtual NetMsg* HandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg);
    NetMsg* BaseHandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg);

    uint8_t inPopup = 0;              // +4
    NetMsg* abortPopupMsg = nullptr;  // +8
};
// CNetMsgHandlerPause (vtable 0x640f04): swallows everything (checkHandleNet GOG 0x555170, handleNetMsg GOG 0x555180).
class NetMsgHandlerPause : public NetMsgHandlerBase {
public:
    // CNetMsgHandlerPause::checkHandleNet GOG 0x555170: nothing.
    NetMsg* CheckHandleNet(NetGameState& s, NetGameHost& h, uint8_t inPopup, uint8_t* msgReceived) override;
    // CNetMsgHandlerPause::handleNetMsg GOG 0x555180: nothing (the message is not destroyed).
    NetMsg* HandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg) override;

    NetMsgHandlerBase* save = nullptr;  // +0xc m_netMsgHandlerSave (set only with g_dPlay)
};

// The session's handler: g_dPlay's m_netMsgHandler (+0xf0, DPlayHeroes::netMsgHandler_); `slot` is its address, or
// nullptr when g_dPlay is null. The handler objects stay in their storage after the destructors below (a pause
// restores a saved handler that may have been destroyed: the original then reads the stale object, as ours does).
// CDPlayHeroes::setNetMsgHandler GOG 0x553770: the new handler takes the old one's state (CNetMsgHandler::copy GOG
// 0x555150) when both are set.
void SetSessionNetMsgHandler(void** slot, NetMsgHandlerBase* h);
// CNetMsgHandler::~CNetMsgHandler GOG 0x5578d0: the session's handler cleared when it is this one.
void DestroySessionNetMsgHandler(void** slot, NetMsgHandlerBase& h);
// CNetMsgHandlerPause::CNetMsgHandlerPause GOG 0x557e30 (the base's constructor inlined): with g_dPlay the session's
// handler is saved and the pause installed in its place (taking its state).
void ConstructSessionPause(void** slot, NetMsgHandlerPause& p);
// CNetMsgHandlerPause::~CNetMsgHandlerPause GOG 0x557ee0 (the base's destructor inlined after it): with g_dPlay the
// saved handler is installed again (taking the pause's state), then the base detaches the pause if still installed.
void DestroySessionPause(void** slot, NetMsgHandlerPause& p);
// advManager::doAdvCommand's ADV_COMMAND_VIEW_HERO arm after heroView (GOG 0x407b80): with g_remoteOn and g_dPlay the
// session's handler (CDPlayHeroes::getNetMsgHandler GOG 0x5537a0), when one is set, leaves its popup
// (CNetMsgHandler::setInPopup(0), inline): the messages it parked are handled again (L2B-B05). No handler: nothing.
void ViewHeroLeavePopup(int32_t remoteOn, void** slot);
// A pause for a scope (game::transmitSaveGame / receiveSaveGame's local CNetMsgHandlerPause).
class ScopedSessionPause {
public:
    explicit ScopedSessionPause(void** slot) : slot_(slot) { ConstructSessionPause(slot_, pause_); }
    ~ScopedSessionPause() { DestroySessionPause(slot_, pause_); }
    NetMsgHandlerPause& Handler() { return pause_; }
    ScopedSessionPause(const ScopedSessionPause&) = delete;
    ScopedSessionPause& operator=(const ScopedSessionPause&) = delete;

private:
    void** slot_;
    NetMsgHandlerPause pause_;
};
// CAdvMgrNetMsgHandler (vtable 0x63a684).
class AdvMgrNetMsgHandler : public NetMsgHandlerBase {
public:
    // CAdvMgrNetMsgHandler::handleNetMsg GOG 0x405e30.
    NetMsg* HandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg) override;
    // handleGiftRequestMsg GOG 0x406a20 / handleGiftMsg GOG 0x406bf0.
    void HandleGiftRequestMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg);
    virtual void HandleGiftMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg);
};

// advManager::processMapChangeNew GOG 0x482010, onMoveHero GOG 0x481ed0, onHideHero GOG 0x481fd0.
void ProcessMapChangeNew(NetGameState& s, NetGameHost& h, const NetMsg* change);
void OnMoveHero(NetGameState& s, NetGameHost& h, const NetMsg* change);
void OnHideHero(NetGameState& s, NetGameHost& h, const NetMsg* change);

// popupPlayerTurnInfo GOG 0x419c80, advManager::startLocalPlayerTurn GOG 0x419e00, advManager::loadRemote GOG 0x41a100.
void PopupPlayerTurnInfo(NetGameState& s, NetGameHost& h);
void StartLocalPlayerTurn(NetGameState& s, NetGameHost& h);
void LoadRemote(NetGameState& s, NetGameHost& h, uint8_t makeOrig);

// The network waits' state (CAnimatedDlg's derived dialogs) and their message loops: each returns 1 when the
// dialog exits (exitDialog), 0 to go on.
struct WaitForReadyPlayers {
    uint32_t startTime = 0;            // +0x78
    uint32_t lastMsg = 0;              // +0x7c
    std::array<uint8_t, 8> playerReady{};  // +0x90
    // GF-NET-12: a CReadyToPlayMsg's m_from outside 0..7 writes m_playerReady[from] = 1 unchecked. -0x18..-0x11 land
    // in m_startTime / m_lastMsg (modelled above); any other value lands in the dialog's CNetMsgHandlerPause (+0x80)
    // or past the 0x98-byte object in waitForReadyToPlayMsg's stack frame: not modelled, the value kept here.
    int32_t strayReadyFrom = INT32_MIN;
};
// CWaitForReadyPlayersDlg's constructor and allPlayersReady (both inlined into the original's waits; waitForReadyToPlayMsg
// itself is the dialog's and not ported here).
void InitWaitForReadyPlayers(const NetGameState& s, WaitForReadyPlayers& w);
bool AllPlayersReady(const NetGameState& s, const WaitForReadyPlayers& w);
// CWaitForReadyPlayersDlg::handleMessage GOG 0x555190 (the animation tick and pollSound are the dialog's).
int32_t WaitForReadyPlayersHandle(NetGameState& s, NetGameHost& h, WaitForReadyPlayers& w);
struct LevelPickWait {
    int32_t fromWho = -1;       // +0x78
    uint8_t playerDropped = 0;  // +0x8c
};
// CLevelPickWaitDlg::handleMessage GOG 0x556c20 (onHeroLevelUpdate / onPlayerDrop inlined).
int32_t LevelPickWaitHandle(NetGameState& s, NetGameHost& h, LevelPickWait& w);
struct RemoteBattleWait {
    int32_t playerPos = 0;               // +0x78
    uint8_t combatInitMsgReceived = 0;
};
// CWaitForRemoteBattleDlg::handleMessage GOG 0x5570f0.
int32_t RemoteBattleWaitHandle(NetGameState& s, NetGameHost& h, RemoteBattleWait& w);

}  // namespace h3::net
