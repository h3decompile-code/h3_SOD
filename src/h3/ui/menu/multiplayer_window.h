#pragma once
// The multiplayer setup window (homm3-decomp multiplayerwindow.cpp, kb.cpp doMultiPlayerWindow; GOG addresses):
//   TMultiPlayerWindow constructor 0x50e050 (deleteTempSaveGame and CHeroSessions' constructor inlined), destructor
//   0x50ee40, getRolloverWidget 0x50ed50, goSessionList 0x50eef0, goMainMenu 0x50efc0, update 0x50f0f0 (with
//   CHeroSessions::getSessionInfo inlined), onWidgetDeselect 0x50f4e0 (onIPX, onModem, onDirect inlined),
//   windowHandler 0x50f940 (checkSessions / refreshSessions inlined), joinSession 0x50fa10, hostSession 0x50fab0,
//   initRemote 0x50fbc0, onDirectHost 0x50fc50, onHost 0x50fda0 (onModemHost inlined), onModemJoin 0x510a10,
//   onDirectJoin 0x510cb0, onJoin 0x510f40, onTCP 0x5113f0, onSearch 0x511660, onHotSeat 0x511d40; sliderGames
//   0x50ee10, getIPAddress 0x5112e0; CMultiPlayerWindowEdit::onKeyPress 0x50ed60;
//   CMPEdit 0x510760 (onKeyPress 0x5107d0, onNextEdit 0x510850, onPrevEdit 0x510870, setFocus 0x510890),
//   CMPInputEdit 0x511cd0 (onKeyPress 0x50de50), CHotSeatEdit (onKillFocus 0x50dee0, onKeyPress 0x50df60);
//   CMPInputDlg 0x510060 (destructor 0x5108a0, onWidgetDeselect 0x5108f0 with onOK, getRolloverWidget 0x510970,
//   updateOK 0x510980); CHotSeatDlg 0x511e20 (destructor 0x5123d0, onWidgetDeselect 0x512420, onOK 0x512470 with
//   CHotSeatMan's constructor and addPlayer inlined, getRolloverWidget 0x512530); doMultiPlayerWindow 0x4f0590.
// The window chooses the protocol (hot seat, IPX, TCP/IP, modem, direct connection), lists the DirectPlay sessions
// found, hosts or joins one, or builds the hot seat's roster of player names. The DirectPlay calls go to the port's
// CDPlayHeroes (h3/net/remote.h); remote.cpp's game side (initRemote, initConnection, remoteCleanup) and the
// platform calls (the cursor, Sleep, DeleteFileA, Winsock, the "online" launcher) are MultiPlayerHost's.
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>

#include "h3/net/remote.h"
#include "h3/ui/menu/hot_seat.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/mouse_thread.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::game {
struct Config;
}

namespace h3::ui::menu {

// eNetGameType (g_mpNetProtocol).
enum NetGameType : int32_t { kMpSingle = 0, kMpIpx = 1, kMpTcp = 2, kMpHotSeat = 3, kMpSerial = 4, kMpModem = 5 };

// The globals the window reads and writes.
struct MultiPlayerState {
    int32_t mpNetProtocol = 0;          // g_mpNetProtocol 0x6989f0
    int32_t mpExtendedType = 0;         // g_mpExtendedType 0x69927c
    int32_t mpBaseType = 0;             // g_mpBaseType 0x6994e4
    int32_t waitForRemoteReceive = 0;   // g_waitForRemoteReceive 0x699288
    uint8_t sessionKeepAlive = 1;       // 0x681628 (never written)
    int32_t videoGameState = 3;         // *g_videoGameState
    NetPlayerInfo thisNetPlayerInfo;    // g_thisNetPlayerInfo 0x69d608
    std::unique_ptr<HotSeatMan> hotSeatMan;  // g_hotSeatMan 0x69ca50 (the lobby takes it)
    game::Config* config = nullptr;     // g_config GOG 0x698758: networkDefaultName, scFile
};

// What the window calls outside the window system.
class MultiPlayerHost {
public:
    virtual ~MultiPlayerHost() = default;
    // not ported here (remote.cpp's game side): initRemote GOG 0x554410 (the game mode, the name into the config and
    // the player info, writePrefs, g_remoteOn): its result.
    virtual bool InitRemote(int32_t netGameType, const char* userName) = 0;
    // not ported here (remote.cpp's game side): initConnection GOG 0x5556e0 (g_dPlay created and connected): its result.
    virtual bool InitConnection(const char* address, void* comportInfo) = 0;
    // not ported here (the host's): remoteCleanup GOG 0x5544b0 (h3/game/remote_local; with g_remoteOn g_dPlay deleted).
    virtual void RemoteCleanup() = 0;
    // g_dPlay 0x69d808 (null without a connection).
    virtual net::DPlayHeroes* DPlay() = 0;
    virtual void SetCursorShown(bool show) = 0;              // USER32 ShowCursor
    virtual void SleepMs(uint32_t ms) = 0;                 // KERNEL32 Sleep
    virtual void RemoveFile(const char* path) = 0;       // KERNEL32 DeleteFileA
    virtual int16_t ShiftKeyState() = 0;                 // USER32 GetKeyState(VK_SHIFT)
    virtual void PollSound() = 0;                        // not ported here (the host's): pollSound GOG 0x4ed490
    // The "online" button: _chdir("online"), ShellExecuteA(g_hwndApp, "open", "autorun.exe", 0, 0, SW_SHOWNORMAL),
    // then shutDown(0). not ported: shutDown GOG 0x4f3690 - platform (not planned; the host decides what quitting means).
    virtual void ChDir(const char* dir) = 0;
    virtual void ShellOpen(const char* verb, const char* file) = 0;
    virtual void ShutDown() = 0;
    // Winsock 1.1 (WSOCK32), as getIPAddress calls it. Results as the API's (0 success, -1 SOCKET_ERROR / INVALID).
    virtual int WsaStartup(uint16_t version) = 0;
    virtual int Socket(int af, int type, int protocol) = 0;
    virtual int Bind(int s, const uint8_t* address, int size) = 0;  // the 16-byte sockaddr_in
    virtual int IoctlSocketNonBlocking(int s) = 0;                  // ioctlsocket(s, FIONBIO, &1)
    virtual int GetHostName(char* name, int size) = 0;
    // gethostbyname(name)->h_addr_list[0] (the original does not check a null host: false refuses).
    virtual bool HostAddress(const char* name, uint8_t address[4]) = 0;
    virtual const char* InetNtoa(const uint8_t address[4]) = 0;
    virtual int CloseSocket(int s) = 0;
    // CHourGlass's mouse thread (h3/ui/mouse_thread).
    virtual MouseThreadState& MouseThread() = 0;
    virtual MouseThreadHost& MouseThreadPrimitives() = 0;
};

struct MultiPlayerWorld {
    MenuWorld* menu = nullptr;
    MultiPlayerHost* host = nullptr;
    MultiPlayerState* state = nullptr;
    Ui& UI() const { return menu->UI(); }
};

class MultiPlayerWindow;

// CHeroSessions: CAutoArray<CDPlaySession> with getSessionInfo (inlined in update and onJoin).
class HeroSessions : public net::AutoArray<net::DPlaySession> {
public:
    enum Status { kClosed = 0, kOpen = 1, kPassword = 2 };
    // The session name before the 0xfa separator, the player name after it (empty without one), the players, the state.
    bool GetSessionInfo(uint32_t index, char* sessName, char* userName, int& numPlayers, Status& status);
};

// CMPEdit (0x78): an edit box linked to the next and previous ones (Tab / Shift+Tab, Enter, keypad 2 / 8).
class MpEdit : public TextEntry {
public:
    MpEdit(Ui& ui, MultiPlayerHost& host, int x, int y, int w, int h, int textSize, const char* text, int id);
    int OnKeyPress(Message& msg) override;
    void SetFocus(bool state) override;
    virtual void OnNextEdit();
    virtual void OnPrevEdit();
    virtual bool EnterIsNextEdit() const { return true; }
    MpEdit* nextEdit = nullptr;  // +0x70
    MpEdit* prevEdit = nullptr;  // +0x74

protected:
    MultiPlayerHost& host_;
};

class MpInputDialog;
class HotSeatDialog;

// CMPInputEdit: a key updates the dialog's okay button.
class MpInputEdit : public MpEdit {
public:
    using MpEdit::MpEdit;
    int OnKeyPress(Message& msg) override;
};

// CHotSeatEdit: a key or a lost focus updates the okay button and redraws the dialog.
class HotSeatEdit : public MpEdit {
public:
    using MpEdit::MpEdit;
    bool EnterIsNextEdit() const override;
    int OnKeyPress(Message& msg) override;
    void OnKillFocus() override;
};

// CMultiPlayerWindowEdit: the player name; Enter is ignored, a key redraws the window's list.
class MultiPlayerWindowEdit : public TextEntry {
public:
    MultiPlayerWindowEdit(Ui& ui, MultiPlayerWindow& window, const char* text);
    int OnKeyPress(Message& msg) override;
    MultiPlayerWindow& window;
};

// CMPInputDlg (0x64): two fields (the session name or the host's address, the password), okay and back.
class MpInputDialog : public WindowEx {
public:
    enum : int { kBackground = 500, kField1, kField2, kHeader1, kHeader2, kOkay, kBack, kRollover };
    MpInputDialog(MultiPlayerWorld& world, int maxChars1, int maxChars2);
    ~MpInputDialog() override;
    virtual void UpdateOK();
    void DisableOK();
    MpInputEdit* field1 = nullptr;
    MpInputEdit* field2 = nullptr;
    TextWidget* header1 = nullptr;
    TextWidget* header2 = nullptr;
    TextWidget* rollover = nullptr;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;
    TextWidget* GetRolloverWidget() override { return rollover; }
};

// CHotSeatDlg (0x114): eight player names; okay needs two.
class HotSeatDialog : public WindowEx {
public:
    enum : int { kBackground = 500, kFirstEdit = 509, kHeader = 517, kRollover = 518, kOkay = 519, kBack = 520 };
    HotSeatDialog(MultiPlayerWorld& world, const char* firstName);
    ~HotSeatDialog() override;
    // getPlayerCount / updateOK / onKillFocus (expanded into CHotSeatEdit's overrides).
    int PlayerCount() const;
    void UpdateOK();
    void OnEditKillFocus();
    std::array<HotSeatEdit*, 8> edits{};
    TextWidget* rollover = nullptr;
    MultiPlayerWorld& world;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;
    TextWidget* GetRolloverWidget() override { return rollover; }
    bool OnOK();
};

class MultiPlayerWindow : public WindowEx {
public:
    enum : int {
        kOnline = 101, kHotSeat, kIpx, kTcp, kModem, kDirect, kHost, kJoin, kSearch, kFirstSession, kLastSession = 121,
        kGameSlider, kRollover, kCancel, kPlayerName, kIpAddress
    };
    explicit MultiPlayerWindow(MultiPlayerWorld& world);
    ~MultiPlayerWindow() override;
    int WindowHandler(Message& msg) override;
    void Update();
    void GoSessionList();
    void GoMainMenu();
    bool InitRemote(int32_t netGameType, const char* extra, void* comportInfo);
    bool JoinSession(net::DPlaySession* session, const char* password);
    bool HostSession(const char* sessName, const char* password);
    bool OnHost();
    bool OnJoin();
    bool OnTcp();
    bool OnSearch();
    bool OnHotSeat();
    bool OnModemJoin();
    bool OnDirectJoin();
    bool OnDirectHost();

    MultiPlayerWorld& world;
    res::Def* gameState = nullptr;         // +0x50 muGstat.def
    uint8_t inSessionList = 0;             // +0x54
    uint8_t showSplash = 0;                // +0x55 (set by goSessionList / goMainMenu before any read)
    int currentGame = 0;                   // +0x58
    int currentIndex = 0;                  // +0x5c
    std::unique_ptr<HeroSessions> sessions;  // +0x60
    uint32_t sessTimer = 0;                // +0x64
    uint32_t sessionRefreshTimeout = 0;    // +0x68
    char localIpAddress[80] = {};          // +0x6c
    MultiPlayerWindowEdit* playerName = nullptr;  // +0xbc
    uint8_t hostJoinScreen = 0;            // +0xc0
    BitmapBorder* splash = nullptr;        // +0xc4
    Button* hotSeat = nullptr;             // +0xc8 (null without the CD)
    Button* ipx = nullptr;
    Button* tcp = nullptr;
    Button* modem = nullptr;
    Button* direct = nullptr;
    Button* online = nullptr;
    Button* host = nullptr;                // +0xe0 (null without the CD)
    Button* join = nullptr;
    Button* search = nullptr;
    Button* cancel = nullptr;
    Slider* gameSlider = nullptr;          // +0xf0
    TextWidget* sessNameHeader = nullptr;
    TextWidget* userNameHeader = nullptr;
    TextWidget* rolloverWidget = nullptr;  // +0xfc

    static MultiPlayerWindow* current;     // g_multiPlayerWindow 0x69ca28

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;
    TextWidget* GetRolloverWidget() override { return rolloverWidget; }

private:
    void RefreshSessions();
    MultiPlayerHost& host_() const { return *world.host; }
    MultiPlayerState& st_() const { return *world.state; }
    std::array<HelpText, 25> multiSelectionHelp_{};
    res::Font* smallFont_ = nullptr;  // g_smallFont
};

// sliderGames GOG 0x50ee10: the list's first row, the window redrawn and its list drawn.
void SliderGames(int state, Window* parent);

// getIPAddress GOG 0x5112e0: the local host's IPv4 address through Winsock (a UDP socket bound to port 2000, made
// non-blocking, gethostname, gethostbyname); false on the first failing call (the socket is not closed then).
// nullopt: gethostbyname failed (the original reads through the null host).
std::optional<bool> GetIpAddress(MultiPlayerHost& host, char* ipAddress);

// deleteTempSaveGame (inlined in the constructor): ".\DATA\<name>" deleted when the name starts with "RMT" (any case).
void DeleteTempSaveGame(MultiPlayerHost& host, const char* filename);

// doMultiPlayerWindow GOG 0x4f0590: the window run modally; true unless it was cancelled.
bool DoMultiPlayerWindow(MultiPlayerWorld& world);

}  // namespace h3::ui::menu
