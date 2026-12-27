#pragma once
// The chat line of the adventure (and combat) windows (homm3-decomp remote.cpp and adventuremapwindow.cpp; GOG
// addresses).
//   CChatManager (g_chatMan 0x69d7b0, 20 lines): addChat 0x553840, turnDurationMsg 0x553960, systemMsg 0x553aa0,
//   playerDropMsg 0x553b60, playerEnterMsg 0x553c30, updateWidget 0x553d00 (with updateNewChat inlined), hasOldChat
//   0x553db0, killOldChat 0x553df0, updateWidgetText 0x553ee0, pauseTimeOuts 0x554050, resumeTimeOuts 0x554060,
//   clearChat 0x5540b0, setMaxLines 0x5540d0, setPosition 0x554170; the sample choice (playChatSample) is inlined into
//   the five formatters.
//   CChatEdit (a textEntryWidget): constructor 0x5541a0, updateScreen 0x554200, onKeyPress 0x554240, onFunctionKey
//   0x554330, onEnter 0x554380, onEscape 0x5543c0, isOpen 0x5543e0, ignoreKey 0x5543f0; CGameChatEdit: onKeyPress
//   0x4021f0, onEscape 0x402240, sendChatCleanup 0x402280, activate 0x4022b0; the adventure window's
//   CAdventurMapChatEdit::sendChat 0x4022e0.
//   the cheat scanner checkAdvCheatCode 0x402450 is the host's hook (h3_game: play::HumanTurn::CheatCode, h3/adv/adv_cheat.h).
//   sendChat 0x5547c0 and receiveChat 0x554a20 (the network messages are the host's).
//
// The manager keeps the original's records byte for byte (text[128], killTime, isSystem, 3 padding bytes): a text of
// 127 characters or more is stored without its terminator (strncpy 127) and the reads (strcat, the font's line count)
// run on into the record's other bytes as the original's do. Where they would run past the array or past the widget
// buffer (maxLines * 127 bytes) the port stops and counts it in `undefined`.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/ui/widgets.h"

namespace h3::ui::advmap {

// The samples init 0x5537b0 loads (chat.wav, playexit.wav, sysmsg.wav, timeover.wav, playcome.wav); 0: none.
enum ChatSample : int { kChatNoSample = 0, kChatSample = 1, kChatDrop = 2, kChatSysMsg = 3, kChatTimeOver = 4, kChatEnter = 5 };

struct ChatHost {
    std::function<uint32_t()> time;  // GameTime::get
    // soundManager::getSampleInfo GOG 0x59a030 (handle, SAMPLE_INFO_PLAYING): whether the chat's sample still plays.
    std::function<bool(uint32_t handle)> samplePlaying;
    // soundManager::memorySample GOG 0x59a210 (sample) with m_playSounds forced on around it: the handle of the
    // playing sample.
    std::function<uint32_t(int sample)> memorySample;
    // turnDurationMsg's display test: g_turnDuration.isClose(59000) (inlined), and whether the adventure manager is suspended
    // or a network popup is up.
    std::function<bool(uint32_t howClose)> turnClose;
    std::function<bool()> displayBlocked;
    const char* turnPrefix = "";  // genrltxt line (GENERAL_TEXT_TURN_DURATION_PREFIX), the system lines' prefix
};

class ChatManager {
public:
    struct Line {  // CChatStr, 0x88 bytes
        char text[128];
        uint32_t killTime;
        uint8_t isSystem;
        uint8_t pad[3];
    };
    static_assert(sizeof(Line) == 0x88, "CChatStr");

    explicit ChatManager(int maxChatLines = 20);
    // init: the five samples loaded (here: their ids).
    void Init();
    // CChatManager::shutDown GOG 0x553800: when the first sample is loaded, the five samples disposed in order (the
    // samples are the host's resources: dispose(k, sample)).
    void ShutDown(const std::function<void(int k, uint32_t sample)>& dispose);

    // addChat(text) after its vsprintf (the formatters below format first). Texts of 1024 bytes and more overflow
    // the original's buffer: counted in `undefined` and not added.
    void AddChat(const std::string& text, const ChatHost& host);
    // The system lines: the format (with string arguments) is formatted, the prefix put before it, and the result
    // formatted again as addChat's format (a '%' left in the first result is read as a directive: the port counts
    // any directive other than %% in `undefined`).
    void TurnDurationMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host);
    void SystemMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host);
    void PlayerDropMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host);
    void PlayerEnterMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host);

    // updateWidget(widget, killOld, numLines): new lines get their kill times, old ones go (killOld), and when the
    // lines changed or another widget asks, the widget's text is rebuilt from the last numLines wrapped lines.
    void UpdateWidget(TextWidget* widget, bool killOld, int numLines, const ChatHost& host);
    bool HasOldChat(const ChatHost& host) const;
    void KillOldChat(const ChatHost& host);
    void UpdateWidgetText(int numLines, const TextWidget* widget);
    void PauseTimeOuts(const ChatHost& host) { pauseTime = host.time(); }
    void ResumeTimeOuts(const ChatHost& host);
    void ClearChat();
    void SetMaxLines(int maxChatLines);
    void SetPosition(int newPos);

    // The text of a record as a C string reads it (stopping at the array's end: undefined).
    std::string RawText(int msgNbr) const;
    // The widget buffer up to its terminator.
    std::string WidgetText() const;

    std::vector<Line> msgArray;   // +0x00
    int currMsg = 0;              // +0x04
    int msgCount = 0;             // +0x08
    std::vector<char> widgetText; // +0x0c: maxLines * 127 bytes
    uint32_t pauseTime = 0;       // +0x10
    uint8_t changed = 1;          // +0x14
    const TextWidget* lastWidget = nullptr;  // +0x18
    int maxLines = 20;            // +0x1c
    int position = -1;            // +0x20
    uint8_t chatKilled = 0;       // +0x24
    uint32_t chatMemSample = 0;   // +0x28: the playing sample's handle
    uint8_t isSysMsg = 0;         // +0x2c
    int samples[5] = {};          // +0x30..: chat, drop, sysmsg, timeover, enter (0: not loaded)
    mutable int undefined = 0;

private:
    void PlayChatSample(int preferred, const ChatHost& host);
    void SystemLine(const char* format, const std::vector<std::string>& args, int sample, bool soundBeforeFlag,
                    const ChatHost& host);
    bool Format(const char* format, const std::vector<std::string>& args, std::string& out) const;
    void StrCat(const char* s);
    void StrCatRecord(int msgNbr);
    int LineLength(int msgNbr, const TextWidget* widget) const;
};

// What the chat edit calls outside the widget: sendChat (the derived editor's, slot 24).
class ChatEdit;
using SendChatFn = std::function<void(ChatEdit& edit, const char* text, int toWho)>;

// CChatEdit / CGameChatEdit (the adventure and combat windows' editor): Tab activates it, Enter sends the line to all
// (toWho 0x7f: NET_MESSAGE_RECIPIENT_ALL), F1..F8 to that player, Escape clears it and gives the focus back.
class ChatEdit : public TextEntry {
public:
    static constexpr int kToAll = 0x7f;
    // CChatEdit::CChatEdit GOG 0x5541a0: the text entry with nothing activated.
    ChatEdit(Ui& ui, int x, int y, int w, int h, int textSize, const char* text, const char* font, int color,
             uint32_t justification, const char* backgroundIcon, int backgroundFrame, int id, int style, int readType,
             int insetX, int insetY)
        : TextEntry(ui, x, y, w, h, textSize, text, font, color, justification, backgroundIcon, backgroundFrame, id,
                    style, readType, insetX, insetY) {}
    int OnKeyPress(Message& msg) override;  // CGameChatEdit's, over CChatEdit's
    // CChatEdit::ignoreKey GOG 0x5543f0: no key is ignored.
    bool IgnoreKey(const Message& msg) const override { (void)msg; return false; }
    virtual void UpdateScreen();
    virtual int OnEnter(const Message& msg);
    virtual int OnEscape(const Message& msg);  // CGameChatEdit's, over CChatEdit's
    virtual int OnFunctionKey(const Message& msg, int toWho);
    // CChatEdit::isOpen GOG 0x5543e0: a line is being typed.
    bool IsOpen() const { return !text.empty(); }
    void SendChatCleanup();
    void Activate();

    SendChatFn sendChat;
    uint8_t activated = 0;  // +0x70
};

// The players' names and the texts the free chat functions use.
struct ChatWorld {
    ChatManager* chat = nullptr;
    const ChatHost* host = nullptr;
    std::function<std::string(int player)> playerName;  // game::getPlayerName
    std::function<bool(int player)> playerHuman;        // playerData::isHuman
    std::function<std::string(int player)> recordName;  // playerData::m_name (+0xcc) as it stands
    int localPlayer = 0;                                 // game::getLocalPlayerGamePos
    // genrltxt lines: the ping command, ping-all and ping-player texts, the whisper tags (line and wire).
    const char* pingCommand = "";
    const char* pingAll = "";
    const char* pingPlayer = "";
    const char* whisperLine = "";
    const char* whisperWire = "";
    // transmitRemoteData of a CChatMsg (the text sent) or a CPingMsg (ping: the time).
    std::function<void(const std::string& text, int toWho)> transmitChat;
    std::function<void(uint32_t time, int toWho)> transmitPing;
};
void SendChat(const ChatWorld& w, const char* chatString, int toWho);

// The messages sendChat hands to transmitRemoteData (GF-NET-02), as their bytes (the header's from / dpidFrom stay -1 / 0:
// the transmission stamps them). CChatMsg(text) (RS_CHAT_MSG 1004, 0x94 bytes): strncpy(m_text, text, 127), m_size =
// strlen(m_text) + 0x15 - a text of 127 bytes or more leaves m_text[127] the stack's (ours 0: the wire then holds 127
// bytes of it). CPingMsg(time, RS_PING 1072): 0x18 bytes, the time at +0x14.
constexpr int32_t kRsChatMsg = 1004, kRsPingMsg = 1072;
constexpr uint32_t kChatMsgTextSize = 128, kPingMsgSize = 0x18;
std::vector<uint8_t> ChatMsgBytes(const std::string& text);
std::vector<uint8_t> PingMsgBytes(uint32_t time);
void ReceiveChat(const ChatWorld& w, const char* chatString, int fromPlayer);

}  // namespace h3::ui::advmap
