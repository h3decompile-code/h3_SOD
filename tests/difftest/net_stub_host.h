#pragma once
// A NetGameHost that does nothing (every call returns 0, false, null or an empty text): the base of the tests' hosts
// that override only what they use. Generated from h3/net/net_game.h's NetGameHost.
#include <array>
#include <string>
#include <vector>

#include "h3/net/net_game.h"

#pragma warning(push)
#pragma warning(disable : 4100)  // unreferenced parameters

namespace nettest {

class StubNetGameHost : public h3::net::NetGameHost {
public:
    using NetMsg = h3::net::NetMsg;
    const char* GeneralText(int id) override { return ""; }
    void ChatSystemMsg(const std::string& text) override {}
    void ChatPlayerDropMsg(const std::string& text) override {}
    void ReceiveChat(const char* text, int32_t from) override {}
    void NormalDialog(const char* text, const std::array<int32_t, 11>& args) override {}
    void NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& args) override {}
    int32_t DialogReturn() override { return 0; }
    void ShutDown() override {}
    void ClearChat() override {}
    bool HasDPlay() override { return false; }
    void DestroyPlayer(uint32_t dpid) override {}
    void CloseSession() override {}
    void DeleteDPlay() override {}
    void WritePrefs() override {}
    int32_t Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) override { return 0; }
    int32_t TransmitDpid(const NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed) override { return 0; }
    NetMsg* GetRemoteData() override { return nullptr; }
    bool IsHost() override { return false; }
    std::vector<uint32_t> EnumPlayers() override { return {}; }
    std::string PlayerName(int32_t pos) override { return {}; }
    void DisplayVcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) override {}
    void DisplayLcWinLoss(const uint8_t* condition, int32_t& won, int32_t& lost) override {}
    void StoreVictoryCondition(const uint8_t* condition) override {}
    void SetPointer(int32_t frame, int32_t set) override {}
    void TextDialogOpen(const char* text) override {}
    void TextDialogClose() override {}
    void HourGlassStart() override {}
    void HourGlassStop() override {}
    bool LoadGame(const char* file, int32_t isOrigData, int32_t isQuickLoad) override { return false; }
    void SaveGame(const char* file) override {}
    void NextPlayer() override {}
    void StartLocalPlayerTurnHook() {} virtual void ComputeAdvNetControl() override {}
    void CancelComputerScreen() override {}
    void TurnDurationStart() override {}
    void TurnDurationClear() override {}
    bool TurnDurationExpired() override { return false; }
    void StartAiTheme() override {}
    uint32_t Time() override { return 0; }
    void DoNewTurn() override {}
    void UpdateHeroLocators() override {}
    void UpdateTownLocators() override {}
    void UpdateResourceDisplay(bool draw, bool update) override {}
    void MouseCoords(int32_t& x, int32_t& y) override {}
    void ProcessHover(int32_t x, int32_t y) override {}
    bool IsIconic() override { return false; }
    void ShowWindowRestore() override {}
    void SetForegroundWindow() override {}
    void Sleep(uint32_t ms) override {}
    void StopMp3() override {}
    uint32_t LoadPlaySample(const char* name) override { return 0; }
    void ClearMemSample(uint32_t sample) override {}
    void OverrideBottomView(int32_t view, int32_t time) override {}
    void UpdBottomView(bool forceUpdate, bool drawWindow, bool update) override {}
    void SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range) override {}
    void RedrawAfterVisibility() override {}
    void ExtendedDialog(const std::string& text, int32_t resource, int32_t qualifier) override {}
    void HeroSwap(int32_t left, int32_t right) override {}
    bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) override { return false; }
    bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) override { return false; }
    void DoNetCombat(NetMsg* msg) override {}
    const char* ColorName(int32_t player) override { return ""; }
    const char* ResourceName(int32_t resource) override { return ""; }
    int32_t HeroMobility(int32_t hero) override { return 0; }
    void TeleportTo(int32_t hero, uint32_t point, int32_t a, int32_t b, int32_t c, int32_t d) override {}
    void ClaimMine(int32_t mine, int32_t player, int32_t action) override {}
    void ClaimTown(int32_t town, int32_t player, bool a, bool b) override {}
    void CreateBoat(int32_t x, int32_t y, int32_t z, int32_t owner, bool a, bool b) override {}
    void EraseObject(uint32_t point) override {}
    void HeroDeallocate(int32_t hero, bool gameLoaded, bool remoteMove) override {}
    void HeroObscureCell(int32_t hero) override {}
    void ClaimGenerator(int32_t id, int32_t player) override {}
    void ClaimGarrison(int32_t id, int32_t player) override {}
    void ClaimShipyard(uint32_t point, int32_t player) override {}
    void CompleteDraw(bool force) override {}
    void UpdateScreen(int32_t a, int32_t b) override {}
    bool HeroAt(int32_t hero, const uint8_t point[4]) override { return false; }
    void SetHeroContext(int32_t hero, int32_t inMove, bool waiting, bool draw) override {}
    void SetTownContext(int32_t town, bool waiting, bool update) override {}
    int32_t MoveHero(int32_t dir, bool standEnd, uint8_t triggerPoint[4]) override { return 0; }
    void DoAiEvent(int32_t hero, const uint8_t triggerPoint[4]) override {}
    bool HeroExists(int32_t hero) override { return false; }
    void HeroRestoreCell(int32_t hero) override {}
    uint8_t* HeroRecord(int32_t hero) override { return nullptr; }
    void CopyHero(int32_t hero, const uint8_t* record) override {}
    uint8_t* TownRecord(int32_t town) override { return nullptr; }
    void NewDPlay() override {}
    bool DPlayInit() override { return false; }
    void DPlaySetGuid() override {}
    void DPlayErrorDesc(char* out) override {}
    void MessageBeep() override {}
    h3::net::NetConnection CreateTcpipConnection(const char* address, const char* name) override { return 0; }
    h3::net::NetConnection CreateIpxConnection(const char* name) override { return 0; }
    h3::net::NetConnection CreateModemConnection(const char* name, const char* phone) override { return 0; }
    h3::net::NetConnection CreateSerialConnection(const char* name, uintptr_t comPortInfo) override { return 0; }
    bool DPlayInitConnection(h3::net::NetConnection connection) override { return false; }
    void DeleteConnection(h3::net::NetConnection connection) override {}
    bool RegOpenKey(const char* key) override { return false; }
    void RegCloseKey() override {}
    bool TestLobbied() override { return false; }
    void RegisterApp(const char* app, const char* file, const char* commandLine, const char* exe) override {}
    bool HostSession(const char* name, uint32_t flags, uint32_t maxPlayers) override { return false; }
    bool EnumSessions(uint32_t timeout, uint32_t flags, uint32_t& count) override { return false; }
    bool JoinFirstSession() override { return false; }
    void DestroySessions() override {}
    uint32_t CreatePlayer(const char* name, int32_t version) override { return 0; }
    void MapHeaderGet(const char* path, const char* file) override {}
    bool GetConnectionSettings(LobbySettings& out) override { return false; }
    bool SetConnectionSettings(const LobbySettings& in) override { return false; }
    bool LobbyConnect() override { return false; }
    void DeleteConnectionSettings() override {}
    void ReadCombatInit(const NetMsg* msg) override {}
};

}  // namespace nettest

#pragma warning(pop)
