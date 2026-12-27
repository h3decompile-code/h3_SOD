#pragma once
// The save game's transfer between the players of a network game (homm3-decomp game.cpp; GOG addresses):
// game::transmitSaveGame GOG 0x4cafd0 (the save written, diffed against data\orig.dat when in a game, sent in 996-byte
// blocks with the init and end messages, then the receivers' resend requests, acknowledgements and confirmations with
// the 30-second timeout and its retry prompt) and game::receiveSaveGame GOG 0x4cbd40 (the blocks gathered, the
// missing ones requested, the confirmation; a diff applied to data\orig.dat; the save written as the rc file).
// The protocol is the original's 1:1 (h3/net's state, the messages' bytes); the files, the sounds, the adventure
// screen's calls, the transfer's video and dialog and the transport are the host's (SaveTransferHost: one call per
// callee of the original, named after it). Diff-tested by Diff_NetSaveTransfer.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/net/net_game.h"

namespace h3::net {

constexpr int32_t kTransmitPayload = 996;      // GAME_TRANSMIT_PAYLOAD_SIZE
constexpr int32_t kTransmitTimeout = 30000;    // GAME_TRANSMIT_TIMEOUT (ms)

class SaveTransferHost {
public:
    virtual ~SaveTransferHost() = default;
    // CNetMsgHandlerPause's constructor GOG 0x557e30 / destructor GOG 0x557ee0 (the session's handler parked).
    virtual void PauseBegin() = 0;
    virtual void PauseEnd() = 0;
    virtual void TrimLoopingSounds(int32_t max) = 0;          // advManager::trimLoopingSounds GOG 0x41a1e0
    virtual void SwitchAmbientMusic(int32_t id) = 0;          // soundManager::switchAmbientMusic GOG 0x59a1e0
    virtual int32_t AdvStatus() = 0;                          // g_advManager->m_status
    virtual void BvMessage(const char* text) = 0;             // advManager::bvMessage GOG 0x416210
    virtual void OverrideBottomView(int32_t view, int32_t time) = 0;  // GOG 0x415d60
    virtual void UpdBottomView(bool a, bool b, bool c) = 0;   // advManager::updBottomView GOG 0x415de0
    virtual void CompleteDraw(bool force) = 0;                // advManager::completeDraw GOG 0x40f870
    virtual void UpdateScreen(int32_t a, int32_t b) = 0;      // advManager::updateScreen GOG 0x40f270
    virtual bool SaveGame(const char* file, bool suffix, bool a, bool b, bool c) = 0;  // game::saveGame GOG 0x4beea0
    virtual void NextPlayer() = 0;                            // game::nextPlayer GOG 0x4c6fe0
    // File (GOG 0x5ffb20..): open(name, modeRead 0x80000000 / modeWrite 0x40000000) GOG 0x5ffbc0, getLength GOG 0x5ffd90, read GOG 0x5ffc80,
    // write GOG 0x5ffc50, close GOG 0x5ffb70, deleteFile GOG 0x5ffb90.
    virtual bool FileOpen(const char* name, int32_t mode) = 0;
    virtual uint32_t FileLength() = 0;
    virtual uint32_t FileRead(uint8_t* data, uint32_t n) = 0;
    virtual uint32_t FileWrite(const uint8_t* data, uint32_t n) = 0;
    virtual void FileClose() = 0;
    virtual void FileDelete(const char* name) = 0;
    // TGzFile (constructor GOG 0x4d6c50, write GOG 0x4d6da0, read GOG 0x4d6d80, destructor GOG 0x4d6d60): false when the
    // constructor throws TOpenFailure.
    virtual bool GzOpen(const char* name, const char* mode) = 0;
    virtual int32_t GzWrite(const uint8_t* data, int32_t n) = 0;
    virtual int32_t GzRead(uint8_t* data, int32_t n) = 0;
    virtual void GzClose() = 0;
    virtual int32_t FileSize(const char* name) = 0;           // fileSize GOG 0x50c5a0
    // The CRT's _open / _read / _write / _close of the image's runtime (a handle, -1 on failure).
    virtual int32_t CrtOpen(const char* name, int32_t flags, int32_t mode) = 0;
    virtual int32_t CrtRead(int32_t handle, uint8_t* data, int32_t n) = 0;
    virtual int32_t CrtWrite(int32_t handle, const uint8_t* data, int32_t n) = 0;
    virtual void CrtClose(int32_t handle) = 0;
    virtual void FileError(const char* name) = 0;             // fileError GOG 0x4f3a60
    // The transfer's view: CGameTransferSmack (which: 0 the stand-alone one, 1 CGameTransferDlg's member) and
    // CGameTransferDlg (h3/ui/net_dialogs).
    virtual void SmackCtor() = 0;                                              // GOG 0x557410
    virtual void DialogCtor(uint8_t sending) = 0;                              // GOG 0x557720
    virtual void SmackSetup(int which, int x, int y, uint8_t sending, uint8_t text) = 0;  // GOG 0x557460
    virtual void SmackSaveScreen(int which) = 0;                               // GOG 0x557600
    virtual void DialogSetup() = 0;    // CTextDialog::setup("", g_mediumFont) GOG 0x490820
    virtual void DialogOpen() = 0;     // heroWindow::open(0, 1) GOG 0x5feae0
    virtual void DialogClose() = 0;    // heroWindow::close(1) GOG 0x5fec60
    virtual void SmackStart(int which) = 0;                                    // GOG 0x557480
    virtual void SmackSetPercentage(int which, float pct) = 0;                 // GOG 0x5574b0
    virtual void SmackStop(int which) = 0;                                     // GOG 0x5575e0
    virtual void SmackRestoreScreen(int which) = 0;                            // GOG 0x5576b0
    // The destructors at the scope's end: CGameTransferDlg's (its smack's GOG 0x557430, then TDialogBox's GOG
    // 0x48fe90), the stand-alone smack's GOG 0x557430.
    virtual void DialogDtor() = 0;
    virtual void SmackDtor() = 0;
    virtual void PollSound() = 0;                    // pollSound GOG 0x4ed490
    virtual void CheckDoMain() = 0;                  // checkDoMain(0, 1) GOG 0x5242d0
    virtual void DestroyPlayer(uint32_t dpid) = 0;   // g_dPlay->destroyPlayer
    virtual void HandlePlayerDrop(uint32_t dpid) = 0;      // handlePlayerDrop GOG 0x556430
    virtual void DPlayHandlePlayerDrop(uint32_t dpid) = 0;  // CDPlayHeroes::handlePlayerDrop GOG 0x553580
    virtual void RemoteCleanup() = 0;                // remoteCleanup GOG 0x5544b0
    // A write of the original into the game object past its 8 player records: playerData::clearNetInfo on
    // m_players[127] (a broadcast's drop) writes game +0x2bd68.. (hero 36's backpack). n bytes at game + offset;
    // false: the host does not hold them (the transfer refuses).
    virtual bool WriteGameBytes(uint32_t offset, const uint8_t* bytes, size_t n) {
        (void)offset, (void)bytes, (void)n;
        return false;
    }
};

// The game's globals the transfer reads and writes besides NetGameState.
struct SaveTransferWorld {
    uint8_t lobbyLaunched = 0;  // g_lobbyLaunched
};

// game::transmitSaveGame GOG 0x4cafd0: 1 sent, 0 failed (a file, a dropped receiver). nullopt: refused (a save of no
// bytes divides by zero, a broadcast's drop clears player 127's record where the host does not hold the game's bytes
// (WriteGameBytes), the diff overruns its buffer, the gzip file that does not open leaves the written count
// undefined).
std::optional<int32_t> TransmitSaveGame(NetGameState& s, NetGameHost& h, SaveTransferHost& t,
                                        const SaveTransferWorld& w, int32_t toWho, int32_t thisPlayerDead, bool inGame,
                                        bool makeOrig);
// game::receiveSaveGame GOG 0x4cbd40: 1 received, 0 failed. nullopt: refused (a block number past the save, a diff
// that does not apply, the gzip file that does not open).
std::optional<int32_t> ReceiveSaveGame(NetGameState& s, NetGameHost& h, SaveTransferHost& t, int32_t fileSize,
                                       int32_t fullGameCrc, int32_t fromWho, uint8_t inGame, uint8_t isDiff);

// The corner video's place in a game (CGameTransferSmack::setup's x and y): the original's (622, 403); with
// HD.UI.HiRezCore (HD.SoD's patches ENG 0x4cb06d / 0x4cbb79 and, under its long lists, 0x4cb068 / 0x4cbb74) the x
// follows the screen's growth and the y is 0x1d3, 64 lower, under the long lists.
int SaveTransferVideoX();
int SaveTransferVideoY();

}  // namespace h3::net
