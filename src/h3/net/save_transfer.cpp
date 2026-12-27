// The save game's transfer (save_transfer.h). homm3-decomp game.cpp; GOG addresses.
#include "h3/net/save_transfer.h"

#include <cstring>

#include "h3/net/save_diff.h"
#include "h3/ui/layout.h"

namespace h3::net {

namespace {

constexpr int kTextSendingGame = 99, kTextReceivingGame = 100, kTextSendRetry = 82, kTextReceiveRetry = 15,
              kTextSessionDestroyed = 329, kTextPlayerLeft = 432, kTextLocalPlayerIsHost = 471,
              kTextDefaultPlayerName = 469;
constexpr int64_t kGamePlayerRecords = 0x20ad0;  // game::m_players
constexpr int32_t kStatusActive = 1, kDialogAccept = 0x7805, kMpTcp = 2, kBottomViewDefault = 0;
constexpr int32_t kOBinary = 0x8000, kOCreate = 0x100, kOTrunc = 0x200, kOWrite = 1, kSWrite = 0x80;
constexpr uint32_t kBroadcastDpid = 0;
constexpr int32_t kModeRead = int32_t(0x80000000u), kModeWrite = 0x40000000;  // File's FileMode (winfile.h)  // NET_BROADCAST_DPID (DirectPlay's DPID_ALLPLAYERS)

const std::array<int32_t, 11> kPlain = {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
const std::array<int32_t, 11> kYesNo = {2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
const char* const kOrigFile = "data\\orig.dat";
const char* const kDiffFile = "data\\diff.dat";

template <class T>
T At(const NetMsg* m, size_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const uint8_t*>(m) + off, sizeof v);
    return v;
}

// The small fixed messages (their constructors inlined): the header and the dwords after it.
std::vector<uint8_t> Message(int32_t type, uint32_t size, std::initializer_list<uint32_t> words = {}) {
    std::vector<uint8_t> m(size, 0);
    const NetMsg h(type, size);
    std::memcpy(m.data(), &h, sizeof h);
    size_t at = sizeof h;
    for (uint32_t w : words) {
        std::memcpy(m.data() + at, &w, 4);
        at += 4;
    }
    return m;
}
const NetMsg* Msg(const std::vector<uint8_t>& m) { return reinterpret_cast<const NetMsg*>(m.data()); }

// CGameTransmitEndMsg (0x28): the month's and week's types and the diff's size.
std::vector<uint8_t> EndMessage(const NetGameState& s, uint32_t diffSize) {
    return Message(kRsGameTransmitEnd, 0x28, {uint32_t(s.monthType), uint32_t(s.monthTypeExtra), uint32_t(s.weekType),
                                              uint32_t(s.weekTypeExtra), diffSize});
}

// The destructors of the transfer's locals at the end of the scope (reverse order of construction).
void Unwind(SaveTransferHost& t) {
    t.DialogDtor();
    t.SmackDtor();
    t.PauseEnd();
}

// The original's shutDown never returns (exit(0)); the host's ShutDown does, so the transfer stops there: the scope's locals
// torn down (built: after the transfer's window and animation were constructed; before them only the pause).
int32_t ShutDownStop(NetGameHost& h, SaveTransferHost& t, bool built) {
    h.ShutDown();
    if (built) Unwind(t);
    else t.PauseEnd();
    return 0;
}
// A refusal (a hostile or corrupt message, an overflow the original runs into): the scope's locals torn down too.
std::optional<int32_t> Refused(SaveTransferHost& t, bool built) {
    if (built) Unwind(t);
    else t.PauseEnd();
    return std::nullopt;
}

// playerData::clearNetInfo GOG 0x4ba170 on m_players[who]: the default name (strcpy), dpid 0, isHuman 0, isLocal 0, in
// that order. A record past the 8 (toWho 127 of a broadcast) is the game object's bytes at game +0x20ad0 + who * 0x168
// (127: +0x2bd68, hero 36's backpack slots 54..57; GF-IO-17), written through the host. false: not held.
bool ClearNetInfoOf(NetGameState& s, NetGameHost& h, SaveTransferHost& t, int32_t who) {
    if (who >= 0 && who < kNumPlayers) {
        ClearNetInfo(s, h, who);
        return true;
    }
    const int64_t base = kGamePlayerRecords + int64_t(who) * kPlayerRecordSize;
    if (base < 0 || base > int64_t(UINT32_MAX) - kPlayerRecordSize) return false;
    const char* name = h.GeneralText(kTextDefaultPlayerName);
    const uint8_t zero[sizeof(uint32_t)] = {};
    const uint32_t at = uint32_t(base);
    return t.WriteGameBytes(at + player_field::kName, reinterpret_cast<const uint8_t*>(name), std::strlen(name) + 1) &&
           t.WriteGameBytes(at + player_field::kDpid, zero, sizeof zero) && t.WriteGameBytes(at + player_field::kIsHuman, zero, 1) &&
           t.WriteGameBytes(at + player_field::kIsLocal, zero, 1);
}

}  // namespace

int SaveTransferVideoX() {
    constexpr int kX = 622;
    return kX + ui::Layout().dx;
}
int SaveTransferVideoY() {
    constexpr int kY = 403, kLongListsY = 0x1d3;
    return ui::Lists().Long() ? kLongListsY : kY;
}

// game::transmitSaveGame GOG 0x4cafd0.
// Inlined here: CGameTransmitMainMsg::createMsg / update, the messages' constructors, CMessageKill's destructor
// (destroyMsg GOG 0x555910 at each loop's end), GameTime::elapsedSince, game::getGamePosFromDPID GOG 0x4cec20,
// game::getLocalPlayerGamePos GOG 0x4cea20; CDiffMaker GOG 0x491030 / makeDiff GOG 0x491140 (h3/net/save_diff),
// calcCrcLong GOG 0x5522d0, playerData::clearNetInfo GOG 0x4ba170.
// not ported (the host's): transmitRemoteData GOG 0x5545f0, transmitRemoteDataDPID GOG 0x554560, getRemoteData
// not ported (the host's): GOG 0x554400, normalDialog GOG 0x4f6570, shutDown GOG 0x4f3690, receiveChat GOG 0x554a20
// not ported (the host's): CNetMsgHandlerPause GOG 0x557e30 / ~ GOG 0x557ee0, File::File GOG 0x5ffb20, File::open
// not ported (the host's): GOG 0x5ffbc0, File::getLength GOG 0x5ffd90, File::read GOG 0x5ffc80, File::write GOG
// not ported (the host's): 0x5ffc50, File::close GOG 0x5ffb70, File::deleteFile GOG 0x5ffb90, TGzFile::TGzFile GOG
// not ported (the host's): 0x4d6c50, TGzFile::~TGzFile GOG 0x4d6d60, fileError GOG 0x4f3a60, checkDoMain GOG 0x5242d0
// not ported (the host's): CGameTransferSmack (GOG 0x557410, ~ GOG 0x557430, setPercentage GOG 0x5574b0,
// not ported (the host's): saveScreen GOG 0x557600), CGameTransferDlg GOG 0x557720, TDialogBox::~TDialogBox GOG
// not ported (the host's): 0x48fe90 (h3/ui/net_dialogs through SaveTransferHost)
// not ported: the TOpenFailure catch funclets FUN_004cb206 GOG 0x4cb206 / FUN_004cc580 GOG 0x4cc580 (refused: the
// not ported: count is undefined after them); the log file's lines FUN_00404df0 GOG 0x404df0 (empty in retail)
std::optional<int32_t> TransmitSaveGame(NetGameState& s, NetGameHost& h, SaveTransferHost& t,
                                        const SaveTransferWorld& w, int32_t toWho, int32_t thisPlayerDead, bool inGame,
                                        bool makeOrig) {
    t.PauseBegin();
    t.TrimLoopingSounds(4);
    std::vector<uint8_t> mainMsg(0x1c + kTransmitPayload, 0);  // createMsg: zeroed, the type set
    const int32_t mainType = kRsGameTransmitMain;
    std::memcpy(mainMsg.data() + 8, &mainType, 4);
    bool isDiff = false;
    uint32_t diffSize = 0;
    const int32_t changeSounds = s.playSounds;
    s.playSounds = 1;
    t.SwitchAmbientMusic(-1);
    s.playSounds = changeSounds;
    // host: BvMessage - advManager::bvMessage GOG 0x416210
    if (t.AdvStatus() == kStatusActive) t.BvMessage(h.GeneralText(kTextSendingGame));
    t.SaveGame(s.scFile, false, false, !inGame, true);
    std::string fileName = std::string(".\\DATA\\") + s.scFile;
    if (inGame && t.FileOpen(kOrigFile, kModeRead)) {
        const uint32_t oldSize = t.FileLength();
        std::vector<uint8_t> old(oldSize);
        t.FileRead(old.data(), oldSize);
        t.FileClose();
        t.FileOpen(fileName.c_str(), kModeRead);
        const uint32_t newSize = t.FileLength();
        std::vector<uint8_t> fresh(newSize);
        t.FileRead(fresh.data(), newSize);
        t.FileClose();
        const DiffMaker maker(old.data(), int32_t(oldSize), fresh.data(), int32_t(newSize));
        const std::optional<std::vector<uint8_t>> diff = maker.MakeDiff();
        if (!diff) return Refused(t, false);  // the original overruns its buffer
        diffSize = uint32_t(diff->size());
        t.FileDelete(kDiffFile);
        if (!t.GzOpen(kDiffFile, "wb6")) {  // TOpenFailure's catch (game.cpp:8647): fileError, shutDown
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, false);
        }
        const int32_t written = t.GzWrite(diff->data(), int32_t(diffSize));
        t.GzClose();
        if (written != int32_t(diffSize)) {
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, false);
        }
        fileName = kDiffFile;
        isDiff = true;
    }
    if (makeOrig) t.SaveGame("orig.dat", false, false, false, true);
    const int32_t fileSize = t.FileSize(fileName.c_str());
    const int32_t handle = t.CrtOpen(fileName.c_str(), kOBinary, 0);
    if (handle == -1) {
        t.FileError(fileName.c_str());
        t.PauseEnd();
        return 0;
    }
    if (fileSize < 0) return Refused(t, false);  // new[] of a negative size
    std::vector<uint8_t> data(static_cast<size_t>(fileSize));
    t.CrtRead(handle, data.data(), fileSize);
    t.CrtClose(handle);
    const uint32_t crc = CalcCrcLong(data.data(), uint32_t(fileSize));
    {
        // CGameTransmitInitMsg (0x24): the size, the CRC, the dead flag, isDiff, makeOrig (two padding bytes).
        std::vector<uint8_t> init = Message(kRsGameTransmitInit, 0x24, {uint32_t(fileSize), crc, uint32_t(thisPlayerDead)});
        init[0x20] = isDiff;
        init[0x21] = makeOrig;
        if (!h.Transmit(Msg(init), toWho, false, true)) return ShutDownStop(h, t, false);
    }
    if (fileSize == 0) return Refused(t, false);  // totalBlocks % fileSize: a division by zero
    int32_t totalBlocks = fileSize / kTransmitPayload;
    if (totalBlocks % fileSize) ++totalBlocks;  // the original's test (not fileSize % payload)
    s.playerDrop = 0;
    t.SmackCtor();
    t.DialogCtor(1);
    const int which = inGame ? 0 : 1;
    if (inGame) {
        t.SmackSetup(0, SaveTransferVideoX(), SaveTransferVideoY(), 1, 1);
        t.SmackSaveScreen(0);
    } else {
        t.DialogSetup();
        t.DialogOpen();
    }
    const bool useGuaranteed = w.lobbyLaunched || s.mpNetProtocol == kMpTcp;
    t.SmackStart(which);
    auto send = [&](int32_t blockNbr, const uint8_t* current, int32_t blockSize, bool guaranteed) {
        std::memcpy(mainMsg.data() + 0x14, &blockNbr, 4);
        std::memcpy(mainMsg.data() + 0x18, &blockSize, 4);
        std::memcpy(mainMsg.data() + 0x1c, current, size_t(uint32_t(blockSize)));
        const uint32_t size = uint32_t(blockSize) + 0x1c;
        std::memcpy(mainMsg.data() + 0xc, &size, 4);
        h.Transmit(Msg(mainMsg), toWho, false, guaranteed);
    };
    {
        int32_t bytesLeft = fileSize, curBlock = 0;
        const uint8_t* current = data.data();
        while (bytesLeft > 0) {
            t.PollSound();
            t.CheckDoMain();
            const int32_t blockSize = bytesLeft >= kTransmitPayload ? kTransmitPayload : bytesLeft;
            t.SmackSetPercentage(which, float(curBlock) / float(totalBlocks));
            send(curBlock, current, blockSize, useGuaranteed);
            current += blockSize;
            bytesLeft -= blockSize;
            ++curBlock;
        }
        const std::vector<uint8_t> end = EndMessage(s, diffSize);
        h.Transmit(Msg(end), toWho, false, true);
    }
    std::array<uint8_t, kNumPlayers> playerDone{};
    uint32_t timeOutStart = h.Time();
    int retryCount = 0;
    const auto waiting = [&](int i) {
        return s.IsHumanRecord(i) && !playerDone[size_t(i)] && i != GetLocalPlayerGamePos(s);
    };
    for (bool done = false; !done;) {
        t.PollSound();
        t.CheckDoMain();
        NetMsg* confirm = h.GetRemoteData();
        if (!confirm && int32_t(h.Time() - timeOutStart) > kTransmitTimeout) {
            ++retryCount;
            if (retryCount > 1) {
                h.NormalDialog(h.GeneralText(kTextSendRetry), kYesNo);
                if (h.DialogReturn() != kDialogAccept) {
                    if (inGame && toWho != 0x7f) {
                        if (toWho < 0 || toWho >= kNumPlayers) return Refused(t, true);  // another record
                        const uint32_t killDpid = s.Dpid(toWho);
                        t.DestroyPlayer(s.Dpid(toWho));
                        t.HandlePlayerDrop(s.Dpid(toWho));
                        ClearNetInfo(s, h, toWho);
                        s.playerDrop = 1;
                        const std::vector<uint8_t> destroy = Message(kRsDestroyPlayer, 0x18, {killDpid});
                        h.TransmitDpid(Msg(destroy), kBroadcastDpid, false, true);
                        Unwind(t);
                        return 0;
                    }
                    for (int i = 0; i < kNumPlayers; ++i) {
                        if (!waiting(i)) continue;
                        const uint32_t killDpid = s.Dpid(i);
                        t.DestroyPlayer(s.Dpid(i));
                        t.HandlePlayerDrop(s.Dpid(i));
                        // The original clears m_players[toWho]: toWho is 127 here (or a player when not in a game).
                        if (!ClearNetInfoOf(s, h, t, toWho)) return Refused(t, true);
                        const std::vector<uint8_t> destroy = Message(kRsDestroyPlayer, 0x18, {killDpid});
                        h.TransmitDpid(Msg(destroy), kBroadcastDpid, false, true);
                    }
                    s.playerDrop = 1;
                    Unwind(t);
                    return 0;
                }
            }
            timeOutStart = h.Time();
            for (int i = 0; i < kNumPlayers; ++i) {
                if (!waiting(i)) continue;
                const std::vector<uint8_t> end = EndMessage(s, diffSize);
                h.Transmit(Msg(end), i, false, true);
            }
        } else if (confirm) {
            timeOutStart = h.Time();
            bool returnZero = false;
            switch (confirm->subType) {
            case kRsGameTransmitReq: {
                const int32_t blockNbr = At<int32_t>(confirm, 0x14);
                const int64_t offset = int64_t(blockNbr) * kTransmitPayload;
                if (offset < 0 || offset > fileSize) {  // a pointer outside the save
                    DestroyMsg(confirm);
                    return Refused(t, true);
                }
                const int32_t bytesLeft = fileSize - int32_t(offset);
                const int32_t blockSize = bytesLeft >= kTransmitPayload ? kTransmitPayload : bytesLeft;
                send(blockNbr, data.data() + offset, blockSize, true);
                break;
            }
            case kRsGameTransmitAck:
                timeOutStart = h.Time();
                break;
            case kRsPlayerDropped:
                if (GetGamePosFromDpid(s, confirm->dpidFrom) == toWho) {
                    t.HandlePlayerDrop(confirm->dpidFrom);
                    s.playerDrop = 1;
                    returnZero = true;
                    break;
                }
                t.HandlePlayerDrop(confirm->dpidFrom);
                [[fallthrough]];  // a dropped peer owes no confirmation
            case kRsGameXferConfirmEnd:
                t.SmackSetPercentage(which, 1.0f);
                done = true;
                if (toWho == 0x7f) {
                    if (confirm->from < 0 || confirm->from >= kNumPlayers) {  // playerDone[m_from]: outside the array
                        DestroyMsg(confirm);
                        return Refused(t, true);
                    }
                    playerDone[size_t(confirm->from)] = 1;
                    for (int i = 0; i < kNumPlayers; ++i)
                        if (waiting(i)) {
                            done = false;
                            break;
                        }
                }
                break;
            case kRsChat:
                h.ReceiveChat(reinterpret_cast<const char*>(confirm) + 0x14, confirm->from);
                if (inGame) {
                    t.CompleteDraw(false);
                    t.UpdateScreen(0, 0);
                }
                break;
            default:
                break;
            }
            DestroyMsg(confirm);
            if (returnZero) {
                Unwind(t);
                return 0;
            }
            continue;
        }
        if (confirm) DestroyMsg(confirm);
    }
    t.SmackStop(which);
    if (inGame)
        t.SmackRestoreScreen(which);
    else
        t.DialogClose();
    Unwind(t);
    return 1;
}

// game::receiveSaveGame GOG 0x4cbd40.
// Inlined here: the messages' constructors, game::getGamePosFromDPID GOG 0x4cec20, GameTime::elapsedSince,
// CDiffFile::apply GOG 0x490f60 (h3/net/save_diff), destroyMsg GOG 0x555910. CChatManager::systemMsg GOG 0x553aa0
// is the host's ChatSystemMsg.
// not ported (the host's): transmitRemoteData GOG 0x5545f0, transmitRemoteDataDPID GOG 0x554560, getRemoteData
// not ported (the host's): GOG 0x554400, normalDialog GOG 0x4f6570, shutDown GOG 0x4f3690, receiveChat GOG 0x554a20
// not ported (the host's): CNetMsgHandlerPause GOG 0x557e30 / ~ GOG 0x557ee0, File::File GOG 0x5ffb20, File::open
// not ported (the host's): GOG 0x5ffbc0, File::getLength GOG 0x5ffd90, File::read GOG 0x5ffc80, File::write GOG
// not ported (the host's): 0x5ffc50, File::close GOG 0x5ffb70, File::deleteFile GOG 0x5ffb90, TGzFile::TGzFile GOG
// not ported (the host's): 0x4d6c50, TGzFile::~TGzFile GOG 0x4d6d60, fileError GOG 0x4f3a60, checkDoMain GOG 0x5242d0
// not ported (the host's): CGameTransferSmack (GOG 0x557410, ~ GOG 0x557430, setPercentage GOG 0x5574b0,
// not ported (the host's): saveScreen GOG 0x557600), CGameTransferDlg GOG 0x557720, TDialogBox::~TDialogBox GOG
// not ported (the host's): 0x48fe90 (h3/ui/net_dialogs through SaveTransferHost)
// not ported: the TOpenFailure catch funclets FUN_004cb206 GOG 0x4cb206 / FUN_004cc580 GOG 0x4cc580 (refused: the
// not ported: count is undefined after them); the log file's lines FUN_00404df0 GOG 0x404df0 (empty in retail)
// not ported (the host's): CGameTransferSmack::stop GOG 0x5575e0
// host: DialogSetup - CTextDialog::setup GOG 0x490820 (the transfer dialog's text)
std::optional<int32_t> ReceiveSaveGame(NetGameState& s, NetGameHost& h, SaveTransferHost& t, int32_t fileSize,
                                       int32_t fullGameCrc, int32_t fromWho, uint8_t inGame, uint8_t isDiff) {
    (void)fullGameCrc;  // not checked by the original
    t.PauseBegin();
    t.TrimLoopingSounds(4);
    // host: BvMessage - advManager::bvMessage GOG 0x416210
    if (t.AdvStatus() == kStatusActive) t.BvMessage(h.GeneralText(kTextReceivingGame));
    uint32_t lastReceive = h.Time();
    const int32_t changeSounds = s.currentTerrainMusic;
    const int8_t soundWasEnabled = int8_t(s.playSounds);  // a char local in the original
    s.playSounds = 1;
    t.SwitchAmbientMusic(-1);
    s.playSounds = soundWasEnabled;
    if (fileSize < 0) return Refused(t, false);  // new[] of a negative size
    std::vector<uint8_t> data(static_cast<size_t>(fileSize));
    int32_t totalBlocks = fileSize / kTransmitPayload;
    if (fileSize % kTransmitPayload) ++totalBlocks;
    bool waitingForRetransmit = false;
    std::vector<uint8_t> blockReceived(size_t(totalBlocks), 0);
    t.SmackCtor();
    t.DialogCtor(0);
    uint32_t diffSize = 0;
    if (fromWho >= kNumPlayers || fromWho < 0) fromWho = 0;
    const uint32_t fromDpid = s.Dpid(fromWho);
    const int which = inGame ? 0 : 1;
    if (inGame) {
        // host: SmackSetup — CGameTransferSmack::setup GOG 0x557460 (the corner video's place)
        t.SmackSetup(0, SaveTransferVideoX(), SaveTransferVideoY(), 0, 1);
        t.SmackSaveScreen(0);
    } else {
        t.DialogSetup();
        t.DialogOpen();
    }
    // host: SmackStart — CGameTransferSmack::start GOG 0x557480 (the video opened)
    t.SmackStart(which);
    const auto requestMissing = [&](uint32_t dpid) {
        for (int32_t i = 0; i < totalBlocks; ++i) {
            if (blockReceived[size_t(i)]) continue;
            const std::vector<uint8_t> req = Message(kRsGameTransmitReq, 0x18, {uint32_t(i)});
            h.TransmitDpid(Msg(req), dpid, false, true);
            waitingForRetransmit = true;
        }
    };
    for (bool done = false; !done;) {
        t.PollSound();
        t.CheckDoMain();
        if (int32_t(h.Time() - lastReceive) > kTransmitTimeout) {
            h.NormalDialog(h.GeneralText(kTextReceiveRetry), kYesNo);
            if (h.DialogReturn() == kDialogAccept) {
                lastReceive = h.Time();
                requestMissing(fromDpid);
            } else {
                if (inGame) {
                    t.RemoteCleanup();
                    h.NormalDialog(h.GeneralText(kTextSessionDestroyed), kPlain);
                    h.ShutDown();
                } else {
                    const uint32_t killDpid = s.Dpid(fromWho);
                    t.DestroyPlayer(s.Dpid(fromWho));
                    t.DPlayHandlePlayerDrop(s.Dpid(fromWho));
                    const std::vector<uint8_t> destroy = Message(kRsDestroyPlayer, 0x18, {killDpid});
                    h.TransmitDpid(Msg(destroy), kBroadcastDpid, false, true);
                }
                Unwind(t);
                return 0;
            }
        }
        NetMsg* msg = h.GetRemoteData();
        if (!msg) continue;
        lastReceive = h.Time();
        switch (msg->subType) {
        case kRsGameTransmitMain: {
            const int32_t blockNbr = At<int32_t>(msg, 0x14);
            const uint32_t blockSize = At<uint32_t>(msg, 0x18);
            const int64_t offset = int64_t(blockNbr) * kTransmitPayload;
            if (offset < 0 || offset + int64_t(blockSize) > fileSize || blockNbr >= totalBlocks ||
                blockSize + 0x1c > msg->size) {  // a write or read outside the buffers
                DestroyMsg(msg);
                return Refused(t, true);
            }
            std::memcpy(data.data() + offset, reinterpret_cast<const uint8_t*>(msg) + 0x1c, blockSize);
            if (!waitingForRetransmit) {
                t.SmackSetPercentage(which, float(blockNbr) / float(totalBlocks));
                if (!(blockNbr % 30)) {
                    const std::vector<uint8_t> ack = Message(kRsGameTransmitAck, 0x14);
                    h.TransmitDpid(Msg(ack), msg->dpidFrom, false, false);
                }
            }
            blockReceived[size_t(blockNbr)] = 1;
            if (waitingForRetransmit) {
                done = true;
                for (int32_t i = 0; i < totalBlocks; ++i)
                    if (!blockReceived[size_t(i)]) {
                        done = false;
                        break;
                    }
                if (done) {
                    waitingForRetransmit = false;
                    const std::vector<uint8_t> confirm = Message(kRsGameXferConfirmEnd, 0x14);
                    h.TransmitDpid(Msg(confirm), msg->dpidFrom, false, true);
                }
            }
            break;
        }
        case kRsGameTransmitEnd:
            t.SmackSetPercentage(which, 1.0f);
            requestMissing(msg->dpidFrom);
            s.monthType = At<int32_t>(msg, 0x14);
            s.monthTypeExtra = At<int32_t>(msg, 0x18);
            s.weekType = At<int32_t>(msg, 0x1c);
            s.weekTypeExtra = At<int32_t>(msg, 0x20);
            diffSize = At<uint32_t>(msg, 0x24);
            if (!waitingForRetransmit) {
                done = true;
                const std::vector<uint8_t> confirm = Message(kRsGameXferConfirmEnd, 0x14);
                h.TransmitDpid(Msg(confirm), msg->dpidFrom, false, true);
            }
            break;
        case kRsPlayerDropped:
            if (GetGamePosFromDpid(s, msg->dpidFrom) == fromWho) {
                t.RemoteCleanup();
                h.NormalDialog(h.GeneralText(kTextPlayerLeft), kPlain);
                // The original returns without destroying the message (a leak).
                Unwind(t);
                return 0;
            }
            t.HandlePlayerDrop(msg->dpidFrom);
            break;
        case kRsSetAsHost:
            h.ChatSystemMsg(h.GeneralText(kTextLocalPlayerIsHost));
            break;
        case kRsChat:
            h.ReceiveChat(reinterpret_cast<const char*>(msg) + 0x14, msg->from);
            if (inGame) {
                t.CompleteDraw(false);
                t.UpdateScreen(0, 0);
            }
            break;
        default:
            break;
        }
        DestroyMsg(msg);
    }
    t.SmackStop(which);
    if (!inGame) t.DialogClose();
    if (isDiff) {
        t.FileDelete(kDiffFile);
        if (!t.FileOpen(kDiffFile, kModeWrite)) {
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, true);
        }
        if (!t.FileWrite(data.data(), uint32_t(fileSize))) {
            t.FileClose();
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, true);
        }
        t.FileClose();
        std::vector<uint8_t> newSave(diffSize);
        if (!t.GzOpen(kDiffFile, "rb")) {  // TOpenFailure's catch (game.cpp:9171): fileError, shutDown
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, true);
        }
        const int32_t bytesRead = t.GzRead(newSave.data(), int32_t(diffSize));
        t.GzClose();
        if (uint32_t(bytesRead) != diffSize) {
            t.FileError(kDiffFile);
            return ShutDownStop(h, t, true);
        }
        if (!t.FileOpen(kOrigFile, kModeRead)) {
            t.FileError(kOrigFile);
            return ShutDownStop(h, t, true);
        }
        const uint32_t size = t.FileLength();
        if (!size) {
            t.FileError(kOrigFile);
            return ShutDownStop(h, t, true);
        }
        std::vector<uint8_t> orig(size);
        if (!t.FileRead(orig.data(), size)) {
            t.FileClose();
            t.FileError(kOrigFile);
            return ShutDownStop(h, t, true);
        }
        t.FileClose();
        const std::optional<std::vector<uint8_t>> rebuilt = ApplyDiff(newSave.data(), newSave.size(), orig.data(), size);
        if (!rebuilt || newSave.size() < 4) return Refused(t, true);  // a desync or corrupt data: the original overreads
        std::memcpy(&fileSize, newSave.data(), 4);  // CDiffFile::m_numBytes
        data = *rebuilt;
    }
    const std::string fileName = std::string(".\\DATA\\") + s.rcFile;
    const int32_t handle = t.CrtOpen(fileName.c_str(), kOBinary | kOCreate | kOTrunc | kOWrite, kSWrite);
    if (handle == -1) t.FileError(fileName.c_str());
    t.CrtWrite(handle, data.data(), fileSize);
    t.CrtClose(handle);
    if (t.AdvStatus() == kStatusActive) {
        t.OverrideBottomView(kBottomViewDefault, -1);
        t.UpdBottomView(true, true, true);
    }
    if (changeSounds != -1) {
        const int8_t restore = int8_t(s.playSounds);
        s.playSounds = 1;
        t.SwitchAmbientMusic(changeSounds);
        s.playSounds = restore;
    }
    if (inGame && s.netLocalGamePos >= 0 && s.netLocalGamePos < kNumPlayers &&
        s.playerDisabled[size_t(s.netLocalGamePos)])
        t.NextPlayer();
    Unwind(t);
    return 1;
}

}  // namespace h3::net
