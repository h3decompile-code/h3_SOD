#pragma once
// h3_game's side of the network lobby and the save transfer (app/net.h's session):
//  - LobbyNetHost (h3/ui/menu/lobby_net.h): the lobby's calls into g_dPlay, the clock, the save transfer, the load of
//    the received game, the host's waits;
//  - SaveTransferHost (h3/net/save_transfer.h): game::transmitSaveGame / receiveSaveGame's files (relative names are
//    under the per-user folder: ".\DATA\RMT...SC.BIN", "data\orig.dat", "data\diff.dat"), gzip (h3/res), the CRT handles,
//    the session's drops. The transfer's view (CGameTransferSmack's video, CGameTransferDlg) and the sounds are recorded
//    stubs; the adventure screen's parts (its status, bottom view, redraw) go to the adventure while it runs.
#include <cstdio>
#include <memory>
#include <string>

#include "h3/net/save_transfer.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/menu/lobby_net.h"

namespace app {

class NetSession;

class AppNetLobby : public h3::ui::menu::LobbyNetHost, public h3::net::SaveTransferHost {
public:
    explicit AppNetLobby(NetSession& n);
    ~AppNetLobby() override;

    // g_chatMan with its host (the lobby's chat pane).
    h3::ui::advmap::ChatManager chat{20};
    h3::ui::advmap::ChatHost chatHost;

    // --- LobbyNetHost ---
    bool DPlayIsHost() override;
    bool HasDPlay() override;
    void SetNetMsgHandler(bool) override {}  // the lobby pumps the queue itself (NetPump)
    int Transmit(h3::ui::menu::LobbyMsg& msg, uint32_t dpid, bool compress, bool guaranteed) override;
    h3::ui::menu::LobbyMsg GetRemoteData(bool remove, uint8_t* wasCompressed) override;
    std::vector<std::pair<uint32_t, std::string>> PlayersWithData() override;
    void CloseSessionToJoins() override;
    uint32_t Time() override;
    bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) override;
    bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) override;
    void LoadReceivedGame() override;
    int TransmitToSeat(h3::ui::menu::LobbyMsg& msg, int32_t toWho, bool compress, bool guaranteed) override;
    void ShutDown() override;
    void RemoteCleanup() override;
    // getGameVersion (inlined into the single-player lobby window's constructor): the ProductVersion of the exe
    // (app::FileVersionInfo, TFileVersionInfo GOG 0x5eeda0 / 0x5eee00, its destructor GOG 0x5eedf0 at the local's
    // scope end), "" when it has none. The exe whose version the peers compare is the original's (App::opt.exePath,
    // "4.0" for the GOG exe), not h3_game.exe.
    const char* GameVersion() override;
    void TakeNetRules(const std::vector<h3::save::SavedRule>& rules) override;

    // --- SaveTransferHost ---
    bool WriteGameBytes(uint32_t offset, const uint8_t* bytes, size_t n) override;
    void PauseBegin() override {}
    void PauseEnd() override {}
    void TrimLoopingSounds(int32_t) override {}
    void SwitchAmbientMusic(int32_t) override {}
    int32_t AdvStatus() override;
    void BvMessage(const char* text) override;
    void OverrideBottomView(int32_t, int32_t) override {}
    void UpdBottomView(bool, bool, bool) override {}
    void CompleteDraw(bool force) override;
    void UpdateScreen(int32_t, int32_t) override {}
    bool SaveGame(const char* file, bool suffix, bool a, bool b, bool c) override;
    void NextPlayer() override;
    bool FileOpen(const char* name, int32_t mode) override;
    uint32_t FileLength() override;
    uint32_t FileRead(uint8_t* data, uint32_t n) override;
    uint32_t FileWrite(const uint8_t* data, uint32_t n) override;
    void FileClose() override;
    void FileDelete(const char* name) override;
    bool GzOpen(const char* name, const char* mode) override;
    int32_t GzWrite(const uint8_t* data, int32_t n) override;
    int32_t GzRead(uint8_t* data, int32_t n) override;
    void GzClose() override;
    int32_t FileSize(const char* name) override;
    int32_t CrtOpen(const char* name, int32_t flags, int32_t mode) override;
    int32_t CrtRead(int32_t handle, uint8_t* data, int32_t n) override;
    int32_t CrtWrite(int32_t handle, const uint8_t* data, int32_t n) override;
    void CrtClose(int32_t handle) override;
    void FileError(const char* name) override;
    void SmackCtor() override {}
    void DialogCtor(uint8_t) override {}
    void SmackSetup(int, int, int, uint8_t, uint8_t) override {}
    void SmackSaveScreen(int) override {}
    void DialogSetup() override {}
    void DialogOpen() override {}
    void DialogClose() override {}
    void SmackStart(int) override {}
    void SmackSetPercentage(int, float) override {}
    void SmackStop(int) override {}
    void SmackRestoreScreen(int) override {}
    void DialogDtor() override {}
    void SmackDtor() override {}
    void PollSound() override {}
    void CheckDoMain() override;
    void DestroyPlayer(uint32_t dpid) override;
    void HandlePlayerDrop(uint32_t dpid) override;
    void DPlayHandlePlayerDrop(uint32_t dpid) override;

    // A name of the original's (relative to its current directory, the game folder) under the per-user folder.
    std::string Path(const char* name) const;

private:
    NetSession& n_;
    std::FILE* file_ = nullptr;  // the File object's handle
    std::unique_ptr<h3::res::GzReader> gzIn_;
    std::unique_ptr<h3::res::GzWriter> gzOut_;
};

}  // namespace app
