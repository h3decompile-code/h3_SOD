#pragma once
// The network lobby (homm3-decomp singleselectionwindow.cpp, its g_remoteOn parts; GOG addresses): the messages the
// scenario selection window sends and receives in a network game, the header transfer to a joining player
// (CNewPlayerUpdateMan with CNewPlayerUpdateProc and t_map_list_update), the chat pane (CChatWidget, CChatSlider,
// CSingleSelectionChatEdit) and the outside world it calls (LobbyNetHost: the session, the clock, the save transfer). The window's handlers are LobbyWindow's (lobby_net.cpp).
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "h3/map/h3m_header.h"
#include "h3/rmg/hd_setup.h"
#include "h3/save/save_extension.h"

#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/menu/hd_random_map.h"
#include "h3/ui/net_dialogs.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::ui::menu {

class LobbyWindow;

// eRS_Messages of the lobby.
enum LobbyNetMsg : int32_t {
    kRsGameTransmitInit = 1000, kRsChatMsg = 1004, kRsPlayerDropped = 1014, kRsSetAsHost = 1015,
    kRsGameHeaderInfo = 1023, kRsGameHeaderInfoInit = 1024, kRsGameHeaderInfoEnd = 1025, kRsNewSetupInfo = 1026,
    kRsScroll = 1027, kRsNewMapHeaderInfo = 1028, kRsMapHeaderRequest = 1029, kRsMapFileName = 1030,
    kRsSortMaps = 1031, kRsSetFilter = 1032, kRsRequestHeroFace = 1035, kRsRequestHeroFaceReply = 1036,
    kRsSetAgr = 1037, kRsNewHost = 1038, kRsUpdatePlayerPos = 1039, kRsNewPlayer = 1040, kRsReqHeaderConfirm = 1041,
    kRsHeaderConfirm = 1042, kRsClick = 1043, kRsTownUpdate = 1044, kRsLaunchingGame = 1045, kRsBadVersion = 1046,
    kRsSetupPing = 1047, kRsSetupPingResponse = 1048, kRsSessionLost = 1076, kRsGameTransmitPending = 1082,
    kRsGameHeaderInfoInitEx = 1083, kRsHeadersRequest = 1084,
    kRsHdSetup = 0x8a3,     // HD Mod's (hd_lobby_net.cpp)
    kRsNetOptions = 0x9001  // ours: the host's options
};
constexpr uint32_t kNetBroadcastDpid = 0;  // NET_BROADCAST_DPID (DPID_ALLPLAYERS)

// A message as bytes: the CNetMsg header (from, dpidFrom, subType, size, uncompressedSize) and the payload.
struct LobbyMsg {
    std::vector<uint8_t> bytes;
    LobbyMsg() = default;
    // CNetMsg::CNetMsg GOG 0x4f2930 (from -1) over a zeroed payload of `size` bytes in all.
    LobbyMsg(int32_t subType, uint32_t size);
    int32_t I32(size_t at) const;
    uint32_t U32(size_t at) const { return uint32_t(I32(at)); }
    uint8_t U8(size_t at) const { return at < bytes.size() ? bytes[at] : 0; }
    void Put32(size_t at, int32_t v);
    void Put8(size_t at, uint8_t v) { if (at < bytes.size()) bytes[at] = v; }
    // strncpy(dst, src, n) into the payload.
    void PutStr(size_t at, const char* src, size_t n);
    const char* Str(size_t at) const { return at < bytes.size() ? reinterpret_cast<const char*>(bytes.data() + at) : ""; }
    int32_t From() const { return I32(0); }
    uint32_t DpidFrom() const { return U32(4); }
    int32_t SubType() const { return I32(8); }
    uint32_t Size() const { return U32(12); }
    bool Empty() const { return bytes.empty(); }
};

// What the network lobby calls outside the window (remote.cpp's session and the game's transfer).
class LobbyNetHost {
public:
    virtual ~LobbyNetHost() = default;
    virtual bool DPlayIsHost() = 0;   // g_dPlay->isHost() (CDPlay::isHost GOG 0x496cb0)
    virtual bool HasDPlay() = 0;      // g_dPlay != 0
    // not ported here (the host's): CDPlayHeroes::setNetMsgHandler GOG 0x553770 - the lobby's handler (true) or none.
    virtual void SetNetMsgHandler(bool lobby) = 0;
    // not ported here (the host's): transmitRemoteDataDPID GOG 0x554560 (the message stamped with this seat and id).
    virtual int Transmit(LobbyMsg& msg, uint32_t dpid, bool compress, bool guaranteed) = 0;
    // not ported here (the host's): getRemoteData(1, 0) GOG 0x554400 - the next message, taken off the queue (empty:
    // none); with peek, getRemoteData(0, &wasCompressed).
    virtual LobbyMsg GetRemoteData(bool remove, uint8_t* wasCompressed) = 0;
    // The session's players with player data (a version): CDPlay::enumPlayers + getPlayerData, names and ids.
    virtual std::vector<std::pair<uint32_t, std::string>> PlayersWithData() = 0;
    // onBeginGame's session flags: getCurrSession, m_flags |= 0x21, updateSessionDesc.
    virtual void CloseSessionToJoins() = 0;
    virtual uint32_t Time() = 0;  // not ported here (the host's): GameTime::get GOG 0x4f82e0
    // not ported here (the host's): game::receiveSaveGame GOG 0x4cbd40 / transmitSaveGame GOG 0x4ca8b0 (h3/net/save_transfer).
    virtual bool ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) = 0;
    virtual bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) = 0;
    // onGameTransmitInitMsg's load of the received game (game::loadGame(g_config.m_rcFile, 0, 1) and
    // saveGame("orig.dat", 0, 0, 0, 1)).
    virtual void LoadReceivedGame() = 0;
    // not ported here (the host's): transmitRemoteData GOG 0x5545f0 (to a seat's player; t_complex_net_message::send
    // GOG 0x512d40 ends in it): beginNewGame's CNewMapHeaderInfoMsg.
    virtual int TransmitToSeat(LobbyMsg& msg, int32_t toWho, bool compress, bool guaranteed) = 0;
    // not ported here (the host's): shutDown(0) GOG 0x4f3690.
    virtual void ShutDown() = 0;
    // not ported here (the host's): remoteCleanup GOG 0x5544b0.
    virtual void RemoteCleanup() = 0;
    virtual bool NoCdRom() { return false; }     // g_noCdRom
    virtual uint8_t PlayerDrop() { return 0; }   // g_playerDrop (beginNewGame's failed transfer)
    // getGameVersion: the exe's product version ("4.0" for the GOG exe).
    virtual const char* GameVersion() = 0;
    // Ours: the rules of the game that begins, the host's (h3/mod/net_rules.h).
    virtual void TakeNetRules(const std::vector<save::SavedRule>&) {}
    // GameTime::elapsedSince(t): now - t as a signed long.
    int32_t ElapsedSince(uint32_t t) { return int32_t(Time() - t); }
};

// The serialized header messages (t_complex_net_message: the 20-byte CNetMsg, then the payload written through
// t_memory_file GOG 0x512b00.., the size set to the file's position - send GOG 0x512d40 / sendToDPID GOG 0x512c80;
// readMessage GOG 0x512e00 reads them back).
//  - CNewMapHeaderInfoMsg (RS_NEW_MAP_HEADER_INFO): write GOG 0x577a30 = NewSMapHeader::save GOG 0x4c4f10;
//    read GOG 0x577a10 = NewSMapHeader::load(file, 42) GOG 0x4c5630.
//  - CGameHeaderInfoMsg (RS_GAME_HEADER_INFO; constructor GOG 0x579060): write GOG 0x577950 / read GOG 0x577880 - the
//    list flag (a byte), the row's number, then GameSelectionHeadersStruct::write / read: the map header, the raw
//    setup (0x1cc), m_wasHuman (0x20), the heroes' availability (156), the title (0x3d), the description (0x12d), the
//    file time (8) and SavedGameHeader::save GOG 0x4bc5d0 / load GOG 0x4bc750.
// `undefined`: the byte ranges (offset, count) the original leaves as its stack or heap had them. `refused`: a save
// the original's code overruns (kNotReproduced).
// A new game's row (no saved game behind it) carries the SavedGameHeader its constructor left (GOG 0x4bc0e0): past
// the magic and the version it is the stack's - the map header's scalars and conditions, whose garbage also decides
// how many bytes the save writes. Ours writes the constructors' defaults there; the receiver does not read them.
struct SelectionHeader;
LobbyMsg BuildNewMapHeaderInfoMsg(const map::MapHeader& header, std::vector<std::pair<uint32_t, uint32_t>>* undefined,
                                  bool* refused);
LobbyMsg BuildGameHeaderInfoMsg(uint8_t flag, int32_t number, const SelectionHeader& row,
                                std::vector<std::pair<uint32_t, uint32_t>>* undefined, bool* refused);
// 0: read whole; -1: the data ended or a load failed (the row keeps what was read); save::kNotReproduced.
// savedAt: the offset of the row's SavedGameHeader in the message (set once the fields before it were read).
int ReadGameHeaderInfoMsg(const LobbyMsg& msg, uint8_t& flag, int32_t& number, SelectionHeader& row,
                          size_t* savedAt = nullptr);

// SHeaderRequest (8 bytes).
struct HeaderRequest {
    uint8_t flag = 0;
    int32_t number = 0;
};

// CNewPlayerUpdateProc (vtable 0x641d44): the header stream to one joining player.
class NewPlayerUpdateProc {
public:
    NewPlayerUpdateProc(LobbyWindow& w, uint32_t dpid) : lobby(w), dpid(dpid) {}
    virtual ~NewPlayerUpdateProc() = default;
    bool IsFinished() const { return finished; }
    void HeaderRequested(uint8_t flag, int number) { requests.push_back({flag, number}); }
    void HeaderConfirmed() {
        finished = true;
        Finish();
    }
    virtual void Go();      // GOG 0x5789f0
    virtual void Tick();    // GOG 0x578a90
    virtual void Finish();  // GOG 0x5795a0
    void RequestConfirmation();
    void HandleRequests();  // GOG 0x578010
    void SendRow(uint8_t flag, int number);

    LobbyWindow& lobby;
    uint32_t dpid;                       // +0x04
    int nextHeader = 0;                  // +0x08
    std::vector<HeaderRequest> requests; // +0x0c
    uint32_t lastSendTime = 0;           // +0x1c
    bool finished = false;               // +0x20
};

// t_map_list_update (vtable 0x641d38): the random maps' list (RS_HEADERS_REQUEST).
class MapListUpdate : public NewPlayerUpdateProc {
public:
    using NewPlayerUpdateProc::NewPlayerUpdateProc;
    void Go() override;      // GOG 0x577d70
    void Tick() override;    // GOG 0x577de0
    void Finish() override;  // GOG 0x578930
};

// CNewPlayerUpdateMan: eight transfer slots, ticked from the window handler.
class NewPlayerUpdateMan {
public:
    // CNewPlayerUpdateMan::CNewPlayerUpdateMan GOG 0x57c9b0: the eight slots empty (rep stos of 8 zero words).
    explicit NewPlayerUpdateMan(LobbyWindow& w) : lobby(w) {}
    void Tick();
    bool IsSendingHeaders() const;
    int GetFirstAvailable() const;
    NewPlayerUpdateProc* GetProc(uint32_t dpid);
    void PlayerDropped(uint32_t dpid);                                // GOG 0x589480
    void HeaderConfirmed(uint32_t dpid);                              // GOG 0x589270
    void HeaderRequested(uint32_t dpid, uint8_t flag, int number);    // GOG 0x5892b0
    void NewPlayer(uint32_t dpid);                                    // GOG 0x58a280
    void RequestMapHeaders(uint32_t dpid);
    LobbyWindow& lobby;
    std::array<std::unique_ptr<NewPlayerUpdateProc>, 8> procs;
};

// CHostWaitDlg (0x80, vtable 0x641cf8; handleMessage GOG 0x5891b0): handleNetMsg's wait for the host (the launch,
// the random map's generation) - the animated dialog until a message from `forWho`, kept in `received`.
class HostWaitDialog : public AnimatedDialog {
public:
    HostWaitDialog(Ui& ui, NetDialogWorld& world, LobbyNetHost& n) : AnimatedDialog(ui, world), net(n) {}
    void Wait(uint32_t forWho, const char* text);
    int HandleMessage(Message& msg) override;
    LobbyNetHost& net;
    LobbyMsg received;     // m_msg (+0x78)
    uint32_t forWho = 0;   // m_forWho (+0x7c)
};

// CSingleSelectionNetMsgHandler (the lobby's message handler while its popups are up): checkHandleNet GOG 0x58e310
// peeks and handles the popup-safe messages (LobbyWindow::CheckHandleNetInPopup); no message aborts a popup.
class LobbyPopupPump : public screens::NetPopupPump {
public:
    explicit LobbyPopupPump(LobbyWindow& w) : lobby(w) {}
    uint8_t& InPopup() override { return inPopup; }
    void CheckHandleNet(uint8_t inPopupNow, uint8_t* msgReceived) override;
    bool AbortPopupMsg() override { return false; }
    LobbyWindow& lobby;
    uint8_t inPopup = 0;
};

// CChatSlider (setResolution GOG 0x57c9d0, setState GOG 0x57ca00).
class ChatSlider : public Slider {
public:
    using Slider::Slider;
    void SetResolution(int num) override;
    void SetState(int state) override;
};

// CChatWidget (draw GOG 0x57ca90, destructor GOG 0x57cba0): a text widget that saves the screen under it the first
// time and restores it before each draw. Inlined here: textWidget::~textWidget GOG 0x5bc3b0 and widget::~widget
// GOG 0x5fe430 (the bases' destructors).
class ChatWidget : public TextWidget {
public:
    ChatWidget(Ui& ui, int x, int y, int w, int h, const char* text, const char* font, int color, int id,
               uint32_t justify, int backColor, int style);
    void Draw() const override;
    mutable Bitmap16 save;  // CChatSave
    mutable bool saved = false;
};

// HD Mod's messages (hd_lobby_net.cpp): HD+'s tag after the two messages of a player's joining, the refusal, message
// 0x8a3 of the random map's page. pos: the sender's seat.
void PutHdPlusTag(LobbyMsg& m);
bool LacksHdPlusTag(const LobbyMsg& m);  // a new player's or a host's message without it
LobbyMsg RefusalMsg(const std::string& version, const std::string& text);
LobbyMsg HdTemplateMsg(int32_t pos, const std::string& line);
LobbyMsg HdTeamsMsg(int32_t pos, const HdTeams& teams);
LobbyMsg HdRoadsMsg(int32_t pos, const rmg::RoadTicks& roads);
LobbyMsg HdNewListMsg(int32_t pos);

// CSingleSelectionChatEdit (sendChat GOG 0x57cc00, ignoreKey GOG 0x57cd00).
class LobbyChatEdit : public advmap::ChatEdit {
public:
    LobbyChatEdit(Ui& ui, LobbyWindow& lobby);
    bool IgnoreKey(const Message& msg) const override;
    // CChatEdit's own (the lobby's line has no Tab activation, unlike CGameChatEdit): onKeyPress GOG 0x554240 and
    // onEscape GOG 0x5543c0.
    int OnKeyPress(Message& msg) override;
    int OnEscape(const Message& msg) override;
    LobbyWindow& lobby;
};

}  // namespace h3::ui::menu
