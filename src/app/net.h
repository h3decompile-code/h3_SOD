#pragma once
// h3_game's network session: g_dPlay (the ported CDPlayHeroes, h3/net/remote) over our own DirectPlay transport
// (h3/net/transport: TCP by default, in-process with H3_NET=local), the network globals of remote.cpp
// (h3::net::NetGameState) and the hosts the ported network code calls outside itself (ComHost, RemoteHost,
// NetGameHost). The adventure screen, the lobby and the battles set the hooks they serve while they run; a call no
// one serves is a recorded stub.
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/net/net_combat.h"
#include "h3/net/net_game.h"
#include "h3/net/remote.h"
#include "h3/net/transport.h"

namespace app {

class App;
class AppNetLobby;

class NetSession : public h3::net::ComHost, public h3::net::RemoteHost, public h3::net::NetGameHost {
public:
    explicit NetSession(App& app);
    ~NetSession() override;

    App& app;
    std::shared_ptr<h3::net::transport::Network> network;
    std::unique_ptr<h3::net::transport::Service> service;
    h3::net::NetGameState st;               // remote.cpp's globals and the game's player records (mirrored)
    h3::net::RemoteSessionGame session;     // what CDPlayHeroes reads of the game
    std::unique_ptr<h3::net::DPlayHeroes> dplay;  // g_dPlay
    h3::net::AutoArray<h3::net::DPlaySession> sessions;  // handleMPlayerLaunch's enumeration
    std::vector<std::pair<std::string, int32_t>> chat;   // the chat lines received (text, from)
    // The lobby's and the save transfer's host (app/net_lobby.h), made with the session.
    std::unique_ptr<AppNetLobby> lobbyNet;
    // The lobby world's network part (LobbyWorld::net, chat, chatHost) set for a network game, cleared otherwise.
    void AttachLobby();

    // The transport: "tcp" (default) or "local" (one process); H3_NET picks it at the first use.
    void UseNetwork(std::shared_ptr<h3::net::transport::Network> n);
    bool RemoteOn() const { return st.remoteOn != 0; }
    uint32_t lastActiveUpdate = 0;  // g_lastActiveUpdate GOG 0x69d818 (pollRemote's "player active" clock)
    // One pass of a wait without control: the platform pumped as an idle loop, the input dropped.
    // wait: a wait without control (the input dropped, a short sleep with a real window); otherwise a pass inside a
    // transfer's loop (checkDoMain).
    void Idle(bool wait = true);
    // The game file a transfer left (g_config.m_rcFile in the DATA folder, under the per-user folder).
    std::string ReceivedGamePath();
    // A game file of this machine's DATA folder (game::loadGame's path for the session's sc / rc files).
    std::string DataGamePath(const char* file);

    // --- ComHost ---
    void CoInitialize() override {}
    h3::net::HResult CoCreateInstance(const GUID& clsid, const GUID& iid, void** out) override;
    bool GetCurrentDirectory(char* buffer, uint32_t size) override;
    void* GlobalAllocLock(uint32_t size) override;

    // --- RemoteHost (CDPlayHeroes) and NetGameHost (remote.cpp's game side) ---
    const char* GeneralText(int id) override;
    uint32_t Time() override;
    void ReceiveChat(const char* text, int32_t from) override;
    void RemoteCleanup() override;
    void NormalDialog(const char* text) override;
    bool NormalDialogTimeOut(const char* text) override;
    void ShutDown() override;
    void Delay(uint32_t ms) override;

    void ChatSystemMsg(const std::string& text) override;
    void ChatPlayerDropMsg(const std::string& text) override;
    void NormalDialog(const char* text, const std::array<int32_t, 11>& args) override;
    void NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& args) override;
    int32_t DialogReturn() override;
    void ClearChat() override { chat.clear(); }
    bool HasDPlay() override { return dplay != nullptr; }
    void** SessionHandlerSlot() override { return dplay ? &dplay->netMsgHandler_ : nullptr; }
    void DestroyPlayer(uint32_t dpid) override;
    void CloseSession() override;
    void DeleteDPlay() override;
    void WritePrefs() override;
    int32_t Transmit(const h3::net::NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) override;
    int32_t TransmitDpid(const h3::net::NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed) override;
    h3::net::NetMsg* GetRemoteData() override;
    bool IsHost() override { return dplay && dplay->IsHost(); }
    std::vector<uint32_t> EnumPlayers() override;
    std::string PlayerName(int32_t pos) override;
    void DisplayVcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) override;
    void DisplayLcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) override;
    void StoreVictoryCondition(const uint8_t* condition) override;
    void SetPointer(int32_t frame, int32_t set) override;
    void TextDialogOpen(const char* text) override;
    void TextDialogClose() override;
    void HourGlassStart() override;
    void HourGlassStop() override;
    bool LoadGame(const char* file, int32_t isOrigData, int32_t isQuickLoad) override;
    void SaveGame(const char* file) override;
    void NextPlayer() override;
    bool DeferDropReload(uint32_t dpid) override;
    void SaveTurnBegin() override;
    void StartLocalPlayerTurnHook() override;
    void ComputeAdvNetControl() override;
    void CancelComputerScreen() override;
    void TurnDurationStart() override;
    void TurnDurationClear() override;
    bool TurnDurationExpired() override;
    void StartAiTheme() override;
    void DoNewTurn() override;
    void UpdateHeroLocators() override;
    void UpdateTownLocators() override;
    void UpdateResourceDisplay(bool draw, bool update) override;
    void MouseCoords(int32_t& x, int32_t& y) override;
    void ProcessHover(int32_t x, int32_t y) override;
    bool IsIconic() override;
    void ShowWindowRestore() override;
    void SetForegroundWindow() override;
    void Sleep(uint32_t ms) override;
    void StopMp3() override;
    uint32_t LoadPlaySample(const char* name) override;
    void ClearMemSample(uint32_t sample) override;
    void OverrideBottomView(int32_t view, int32_t time) override;
    void UpdBottomView(bool forceUpdate, bool drawWindow, bool update) override;
    void SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range) override;
    void RedrawAfterVisibility() override;
    void ExtendedDialog(const std::string& text, int32_t resource, int32_t qualifier) override;
    void HeroSwap(int32_t left, int32_t right) override;
    bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) override;
    bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) override;
    void DoNetCombat(h3::net::NetMsg* msg) override;
    const char* ColorName(int32_t player) override;
    const char* ResourceName(int32_t resource) override;
    int32_t HeroMobility(int32_t hero) override;
    void TeleportTo(int32_t hero, uint32_t point, int32_t a, int32_t b, int32_t c, int32_t d) override;
    void ClaimMine(int32_t mine, int32_t player, int32_t action) override;
    void ClaimTown(int32_t town, int32_t player, bool a, bool b) override;
    void CreateBoat(int32_t x, int32_t y, int32_t z, int32_t owner, bool a, bool b) override;
    void EraseObject(uint32_t point) override;
    void HeroDeallocate(int32_t hero, bool gameLoaded, bool remoteMove) override;
    void HeroObscureCell(int32_t hero) override;
    void ClaimGenerator(int32_t id, int32_t player) override;
    void ClaimGarrison(int32_t id, int32_t player) override;
    void ClaimShipyard(uint32_t point, int32_t player) override;
    void CompleteDraw(bool force) override;
    void UpdateScreen(int32_t a, int32_t b) override;
    bool HeroAt(int32_t hero, const uint8_t point[4]) override;
    void SetHeroContext(int32_t hero, int32_t inMove, bool waiting, bool draw) override;
    void SetTownContext(int32_t town, bool waiting, bool update) override;
    int32_t MoveHero(int32_t dir, bool standEnd, uint8_t triggerPoint[4]) override;
    void DoAiEvent(int32_t hero, const uint8_t triggerPoint[4]) override;
    bool HeroExists(int32_t hero) override;
    void HeroRestoreCell(int32_t hero) override;
    uint8_t* HeroRecord(int32_t hero) override;
    void CopyHero(int32_t hero, const uint8_t* record) override;
    uint8_t* TownRecord(int32_t town) override;
    void ResetHeroMobility(int32_t hero, bool wake) override;
    int32_t TownGarrisonHero(int32_t town) override;
    void PlaceRemoteRecruit(int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner) override;
    void NewDPlay() override;
    bool DPlayInit() override;
    void DPlaySetGuid() override;
    void DPlayErrorDesc(char* out) override;
    void MessageBeep() override;
    h3::net::NetConnection CreateTcpipConnection(const char* address, const char* name) override;
    h3::net::NetConnection CreateIpxConnection(const char* name) override;
    h3::net::NetConnection CreateModemConnection(const char* name, const char* phone) override;
    h3::net::NetConnection CreateSerialConnection(const char* name, uintptr_t comPortInfo) override;
    bool DPlayInitConnection(h3::net::NetConnection connection) override;
    void DeleteConnection(h3::net::NetConnection connection) override;
    bool RegOpenKey(const char* key) override;
    void RegCloseKey() override {}
    bool TestLobbied() override;
    void RegisterApp(const char* app, const char* file, const char* commandLine, const char* exe) override;
    bool HostSession(const char* name, uint32_t flags, uint32_t maxPlayers) override;
    bool EnumSessions(uint32_t timeout, uint32_t flags, uint32_t& count) override;
    bool JoinFirstSession() override;
    void DestroySessions() override { sessions.Destroy(1); }
    uint32_t CreatePlayer(const char* name, int32_t version) override;
    void MapHeaderGet(const char* path, const char* file) override;
    bool GetConnectionSettings(LobbySettings& out) override;
    bool SetConnectionSettings(const LobbySettings& in) override;
    bool LobbyConnect() override;
    void DeleteConnectionSettings() override {}
    void ReadCombatInit(const h3::net::NetMsg* msg) override;
    // CWaitForRemoteBattleDlg's m_combatInitMsg: the last RS_COMBAT_INIT its wait read.
    h3::net::CombatInitMessage combatInit;

    // The adventure game's part (set while a network game's adventure runs; unset: a recorded stub).
    struct Adventure {
        std::function<bool(const char* file, int32_t isOrigData, int32_t isQuickLoad)> loadGame;
        std::function<void(const char* file)> saveGame;
        std::function<void()> saveTurnBegin;  // HD+'s save at the start of a turn
        // The game's current player set for transmitSaveGame's save (the old one returned).
        std::function<int32_t(int32_t player)> swapCurrentPlayer;
        std::function<void()> nextPlayer, doNewTurn, redraw, computeControl;
        std::function<void(bool force)> completeDraw;  // advManager::completeDraw(force) (else redraw)
        std::function<void()> updateScreen;            // advManager::updateScreen(0, 0)
        std::function<void()> startAiTheme;  // startAITheme GOG 0x4c6f40 on the game (its random draw)
        // handlePlayerWon's m_mapHeader.m_victoryCondition = the message's (GF-NETSTUB-9), and displayVCWinLoss /
        // displayLCWinLoss (condition, won, lost, remoteCheck 1) of handlePlayerWon / handlePlayerLost.
        std::function<void(const uint8_t* condition)> storeVictory;
        std::function<void(bool victory, const uint8_t* condition, int32_t& won, int32_t& lost)> winLoss;
        std::function<uint8_t*(int32_t hero)> heroRecord;
        // hero::operator= GOG 0x406480 of a record carried in CTradeRequestMsg into game.m_heroes[hero]
        // (handleTradeRequestMsg; GF-NETSTUB-10). Unset: the record goes to heroRecord (a recorded stub).
        std::function<void(int32_t hero, const uint8_t* record)> copyHero;
        // advManager::heroSwap GOG 0x4aadf0 (left, right) after the two copies: the receiving side's swap window.
        std::function<void(int32_t left, int32_t right)> heroSwap;
        // onPlayerDropUpdateMsg's reload (GF-NETSTUB-11): DeferDropReload asks it; true - the screen ends, the file
        // loadGame named is loaded, and the screen opens again to run OnPlayerDropUpdateResume.
        std::function<bool(uint32_t dpid)> deferDropReload;
        std::function<uint8_t*(int32_t town)> townRecord;
        // handleRemoteDeadPlayerExit's writes on the game's heroes (hero::getMobility GOG 0x4e4d90 into the move
        // points, m_isSleeping 0 with wake) and getTown(town)->m_garrisonHeroId (BT-Q8-10). Unset: a recorded stub.
        std::function<int32_t(int32_t hero)> heroMobility;
        std::function<void(int32_t hero, bool wake)> resetHeroMobility;
        std::function<int32_t(int32_t town)> townGarrisonHero;
        std::function<void(h3::net::NetMsg* msg)> doNetCombat;
        // The adventure screen's chat (g_chatMan) while the network game's adventure runs (its battles show it too).
        // Unset: the line is only logged.
        // CChatManager::systemMsg GOG 0x553aa0 (the formatted line)
        std::function<void(const std::string& text)> chatSystemMsg;
        // CChatManager::playerDropMsg GOG 0x553b60 (the formatted line)
        std::function<void(const std::string& text)> chatPlayerDropMsg;
        // receiveChat GOG 0x554a20 (text, the sender's game position)
        std::function<void(const char* text, int32_t from)> receiveChat;
        // processMapChangeNew GOG 0x482010's game calls on the waiting machine: the remote-turn world of the mover
        // (Game::RemoteTurn sets them while it runs; GF-NETSTUB-1). The arguments are the ported functions' (h3/play/
        // remote_turn.h); a refusal is the adventure game's to report.
        std::function<void(int32_t mine, int32_t owner, int32_t actionType)> claimMine;
        std::function<void(int32_t town, int32_t owner, bool isRemoteMove, bool checkEndGame)> claimTown;
        std::function<void(int32_t x, int32_t y, int32_t z, int32_t owner, bool isRemoteMove, int8_t type)> createBoat;
        std::function<void(uint32_t point)> eraseObject;
        std::function<void(int32_t dwelling, int32_t owner)> claimGenerator;
        std::function<void(int32_t garrison, int32_t owner)> claimGarrison;
        std::function<void(uint32_t point, int32_t owner)> claimShipyard;
        // onDeadHero's guard and hero::deallocate (GF-NETSTUB-15). Unset heroAt: false (the arm does nothing).
        std::function<bool(int32_t hero, uint32_t point)> heroAt;
        std::function<void(int32_t hero, bool gameLoaded, bool remoteMove)> heroDeallocate;
        // advManager::setHeroContext with its network arm (GF-NETSTUB-16). Unset: nothing.
        std::function<void(int32_t hero, int32_t inMove, bool waiting, bool draw)> setHeroContext;
        // advManager::teleportTo for CMCTeleportHero (GF-NETSTUB-18).
        std::function<void(int32_t hero, uint32_t point, bool isRemoteMove, bool draw, bool replay)> teleportTo;
        // advManager::moveHero(dir, standEnd, trigger, ..., 1, ..., 1) for CMCMoveHero (GF-NETSTUB-17): the event
        // cell's type or -1, the trigger point; doAIEvent with the step's event cell (unreachable in network play).
        std::function<int32_t(int32_t dir, bool standEnd, uint32_t& trigger)> moveHero;
        std::function<void(int32_t hero, uint32_t trigger)> doAiEvent;
        // CAdvMgrNetMsgHandler's RS_SET_VISIBILITY / RS_RESET_VISIBILITY: game::setVisibility(x, y, z, player, range, 0)
        // and updateRadar(1, 1, 0, 0, 0) (GF-NETSTUB-19).
        std::function<void(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range)> setVisibility;
        std::function<void()> updateRadar;
        // onRecruitHero (the hero's place, flags, facing and owner, then obscureCell) and onHideHero's restoreCell on the
        // remote-turn world (GF-NETSTUB-20).
        std::function<void(int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner)> placeRecruit;
        std::function<void(int32_t hero)> heroRestoreCell;
    } adventure;

private:
    void Unserved(const char* what);
    std::string text_;  // the last general text handed out
    std::string turnPrefix_;
    bool trace_ = false;
};

// The App's session (created at the first use); ReleaseNet drops it (the App's destructor).
NetSession& Net(App& app);
void ReleaseNet(App& app);
// The App's session when one was made, else nullptr (nothing is created).
NetSession* FindNet(App& app);

}  // namespace app
