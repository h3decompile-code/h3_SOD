#include "h3/ui/advmap/adv_chat.h"

#include <cstring>

namespace h3::ui::advmap {

namespace {
constexpr uint32_t kKillDelay = 20000;
constexpr int kTextBuffer = 1024;  // the formatters' char[1024]

// vsprintf of a format whose arguments are strings: %s takes the next one, %% is a percent sign. Any other directive
// (the system lines pass their text as the format) reads arguments the original never passed: false.
bool FormatStrings(const char* fmt, const std::vector<std::string>& args, std::string& out) {
    out.clear();
    size_t next = 0;
    for (const char* p = fmt; *p; ++p) {
        if (*p != '%') {
            out += *p;
            continue;
        }
        if (p[1] == '%') {
            out += '%';
            ++p;
        } else if (p[1] == 's' && next < args.size()) {
            out += args[next++];
            ++p;
        } else {
            return false;
        }
    }
    return true;
}
}  // namespace

ChatManager::ChatManager(int maxChatLines) : maxLines(maxChatLines) { SetMaxLines(maxChatLines); }

void ChatManager::Init() {
    for (int k = 0; k < 5; ++k) samples[k] = k + 1;
}

// CChatManager::shutDown GOG 0x553800.
void ChatManager::ShutDown(const std::function<void(int k, uint32_t sample)>& dispose) {
    // Only the first sample is tested; the ids stay as the original's pointers do.
    if (!samples[0]) return;
    for (int k = 0; k < 5; ++k) dispose(k, samples[k]);
}

void ChatManager::SetMaxLines(int) {
    // The parameter is not read: the arrays are sized by maxLines as it stands.
    widgetText.assign(size_t(maxLines > 0 ? maxLines : 0) * 127, 0);
    msgArray.assign(size_t(maxLines > 0 ? maxLines : 0), Line{});
    ClearChat();
}

void ChatManager::ClearChat() {
    msgCount = 0;
    changed = 1;
    for (int i = 0; i < 20; i++) {
        if (size_t(i) >= msgArray.size()) {
            ++undefined;
            break;
        }
        msgArray[size_t(i)].killTime = 0;
    }
}

void ChatManager::SetPosition(int newPos) {
    if (newPos < 0) newPos = msgCount - 1;
    if (newPos >= msgCount) newPos = msgCount - 1;
    position = newPos;
    changed = 1;
}

std::string ChatManager::RawText(int msgNbr) const {
    std::string s;
    if (msgNbr < 0 || size_t(msgNbr) >= msgArray.size()) {
        ++undefined;
        return s;
    }
    const char* p = reinterpret_cast<const char*>(msgArray.data()) + size_t(msgNbr) * sizeof(Line);
    const char* end = reinterpret_cast<const char*>(msgArray.data() + msgArray.size());
    while (p < end && *p) s += *p++;
    if (p == end) ++undefined;
    return s;
}

std::string ChatManager::WidgetText() const {
    std::string s;
    for (char c : widgetText) {
        if (!c) break;
        s += c;
    }
    return s;
}

void ChatManager::PlayChatSample(int preferred, const ChatHost& host) {
    if (chatMemSample && host.samplePlaying(chatMemSample)) return;
    if (!preferred) preferred = samples[kChatSample - 1];
    if (preferred) chatMemSample = host.memorySample(preferred);
}

void ChatManager::AddChat(const std::string& text, const ChatHost& host) {
    if (text.size() >= size_t(kTextBuffer) || msgArray.empty()) {
        ++undefined;
        return;
    }
    const bool atNewestMessage = position == msgCount - 1;
    if (msgCount >= 20) {
        if (size_t(currMsg) >= msgArray.size()) {
            ++undefined;
            return;
        }
        msgArray[size_t(currMsg)].killTime = 0;
        currMsg = (currMsg + 1) % maxLines;
        --msgCount;
    }
    const int msgNbr = (currMsg + msgCount) % maxLines;
    if (msgNbr < 0 || size_t(msgNbr) >= msgArray.size()) {
        ++undefined;
        return;
    }
    Line& l = msgArray[size_t(msgNbr)];
    std::strncpy(l.text, text.c_str(), 127);
    l.killTime = 0;
    l.isSystem = isSysMsg;
    ++msgCount;
    if (atNewestMessage) position = msgCount - 1;
    changed = 1;
    if (!isSysMsg) PlayChatSample(kChatNoSample, host);
}

bool ChatManager::Format(const char* format, const std::vector<std::string>& args, std::string& out) const {
    if (!FormatStrings(format, args, out) || out.size() >= size_t(kTextBuffer)) {
        ++undefined;
        return false;
    }
    return true;
}

void ChatManager::SystemLine(const char* format, const std::vector<std::string>& args, int sample, bool soundBeforeFlag,
                             const ChatHost& host) {
    // vsprintf(chatText, format, ...), sprintf(finalText, "%s%s", prefix, chatText), then addChat(finalText): the
    // line is formatted a second time as addChat's format.
    std::string chatText, line;
    const bool ok = Format(format, args, chatText);
    const std::string finalText = std::string(host.turnPrefix ? host.turnPrefix : "") + chatText;
    isSysMsg = 1;
    if (ok && finalText.size() < size_t(kTextBuffer) && Format(finalText.c_str(), {}, line))
        AddChat(line, host);
    else if (ok && finalText.size() >= size_t(kTextBuffer))
        ++undefined;
    if (soundBeforeFlag) {
        PlayChatSample(samples[sample - 1], host);
        isSysMsg = 0;
    } else {
        isSysMsg = 0;
        PlayChatSample(samples[sample - 1], host);
    }
}

void ChatManager::TurnDurationMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host) {
    std::string chatText, line;
    const bool ok = Format(format, args, chatText);
    const bool canDisplay = !host.displayBlocked();
    if (!host.turnClose(59000) || canDisplay) {
        const std::string finalText = std::string(host.turnPrefix ? host.turnPrefix : "") + chatText;
        isSysMsg = 1;
        if (ok && finalText.size() < size_t(kTextBuffer) && Format(finalText.c_str(), {}, line))
            AddChat(line, host);
        else if (ok && finalText.size() >= size_t(kTextBuffer))
            ++undefined;
        isSysMsg = 0;
    }
    PlayChatSample(samples[kChatTimeOver - 1], host);
}

void ChatManager::SystemMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host) {
    SystemLine(format, args, kChatSysMsg, false, host);
}
void ChatManager::PlayerDropMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host) {
    SystemLine(format, args, kChatDrop, true, host);
}
void ChatManager::PlayerEnterMsg(const char* format, const std::vector<std::string>& args, const ChatHost& host) {
    SystemLine(format, args, kChatEnter, true, host);
}

void ChatManager::UpdateWidget(TextWidget* widget, bool killOld, int numLines, const ChatHost& host) {
    if (pauseTime == 0) {
        // updateNewChat
        int msgNbr = currMsg;
        for (int i = 0; i < msgCount; ++i) {
            if (size_t(msgNbr) >= msgArray.size()) {
                ++undefined;
                break;
            }
            if (msgArray[size_t(msgNbr)].killTime == 0) msgArray[size_t(msgNbr)].killTime = host.time();
            msgNbr = (msgNbr + 1) % maxLines;
        }
        if (killOld) KillOldChat(host);
    }
    if (changed || widget != lastWidget) {
        lastWidget = widget;
        UpdateWidgetText(numLines, widget);
        widget->SetText(WidgetText().c_str());
        changed = 0;
    }
}

bool ChatManager::HasOldChat(const ChatHost& host) const {
    if (msgCount == 0) return false;
    if (size_t(currMsg) >= msgArray.size()) {
        ++undefined;
        return false;
    }
    const uint32_t killTime = msgArray[size_t(currMsg)].killTime;
    return static_cast<long>(host.time() - killTime) > long(kKillDelay);
}

void ChatManager::KillOldChat(const ChatHost& host) {
    chatKilled = 0;
    if (msgCount == 0) return;
    host.time();
    if (size_t(currMsg) >= msgArray.size()) {
        ++undefined;
        return;
    }
    const uint32_t killTime = msgArray[size_t(currMsg)].killTime;
    if (host.time() - killTime > kKillDelay) {
        msgArray[size_t(currMsg)].killTime = 0;
        currMsg = (currMsg + 1) % maxLines;
        --msgCount;
        changed = 1;
        chatKilled = 1;
        int msgNbr = currMsg;
        int i = 0;
        while (i < msgCount - 1) {
            if (size_t(msgNbr) >= msgArray.size()) {
                ++undefined;
                break;
            }
            const uint32_t nextKillTime = msgArray[size_t(msgNbr)].killTime;
            const long elapsed = static_cast<long>(host.time() - nextKillTime);
            if (elapsed <= long(kKillDelay)) break;
            if (!msgArray[size_t(msgNbr)].isSystem) msgArray[size_t(msgNbr)].killTime += 10000;
            msgNbr = (msgNbr + 1) % maxLines;
            i++;
        }
    }
    position = msgCount - 1;
}

void ChatManager::StrCat(const char* s) {
    size_t at = 0;
    while (at < widgetText.size() && widgetText[at]) ++at;
    const size_t n = std::strlen(s);
    if (at + n + 1 > widgetText.size()) {
        ++undefined;
        return;
    }
    std::memcpy(widgetText.data() + at, s, n + 1);
}

void ChatManager::StrCatRecord(int msgNbr) { StrCat(RawText(msgNbr).c_str()); }

int ChatManager::LineLength(int msgNbr, const TextWidget* widget) const {
    if (!widget->font) {
        ++undefined;
        return 0;
    }
    bool hung = false;
    const int n = widget->font->LineCount(RawText(msgNbr).c_str(), widget->width, &hung);
    if (hung) ++undefined;
    return n;
}

void ChatManager::UpdateWidgetText(int numLines, const TextWidget* widget) {
    int lineCounts[20] = {};
    if (widgetText.empty()) {
        ++undefined;
        return;
    }
    widgetText[0] = 0;
    if (msgCount == 0) return;
    if (position == -1) position = msgCount - 1;

    const int lastMsg = position;
    int firstMsg = position - numLines + 1;
    if (firstMsg < 0) firstMsg = 0;

    int msgNbr = (firstMsg + currMsg) % maxLines;
    int totalLines = 0;
    int lineNbr = 0;
    int i;
    for (i = firstMsg; i <= lastMsg; i++) {
        if (lineNbr >= 20) {
            ++undefined;
            return;
        }
        lineCounts[lineNbr] = LineLength(msgNbr, widget);
        msgNbr = (msgNbr + 1) % maxLines;
        totalLines += lineCounts[lineNbr];
        lineNbr++;
    }
    const int filled = lineNbr;

    lineNbr = 0;
    while (totalLines > numLines) {
        if (lineNbr >= filled) {  // the counts past the filled ones are the stack's
            ++undefined;
            return;
        }
        totalLines -= lineCounts[lineNbr];
        firstMsg++;
        lineNbr++;
    }

    msgNbr = (firstMsg + currMsg) % maxLines;
    for (i = firstMsg; i <= lastMsg;) {
        StrCatRecord(msgNbr);
        if (i < lastMsg) StrCat("\n");
        i++;
        msgNbr = (msgNbr + 1) % maxLines;
        if (msgNbr == currMsg) break;
    }
}

void ChatManager::ResumeTimeOuts(const ChatHost& host) {
    for (int i = 0; i < 20; i++) {
        if (size_t(i) >= msgArray.size()) {
            ++undefined;
            break;
        }
        if (msgArray[size_t(i)].killTime > 0) msgArray[size_t(i)].killTime += host.time() - pauseTime;
    }
    pauseTime = 0;
}

// ---- the editor ----

// CChatEdit::onKeyPress GOG 0x554240.
int ChatEdit::OnKeyPress(Message& msg) {
    if (!activated) {
        if (CharPressed(msg) == kKeyTab) {
            Activate();
            return 1;
        }
        return 0;
    }
    // CChatEdit::onKeyPress: the switch reads the pressed character (signed).
    const int key = CharPressed(msg);
    if (key == kKeyEnter) return OnEnter(msg);
    if (key == kKeyEscape) return OnEscape(msg);
    if (key >= kKeyF1 && key <= kKeyF1 + 7) return OnFunctionKey(msg, key - kKeyF1);  // F1..F8
    const int result = TextEntry::OnKeyPress(msg);
    UpdateScreen();
    return result;
}

void ChatEdit::UpdateScreen() {
    const WindowManager::CanvasScope canvas(ui.wm, parent->fullScreen);
    Draw();
    // covers: heroWindowManager::updateScreen GOG 0x602bd0 via WindowManager::UpdateScreen
    ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
}

int ChatEdit::OnFunctionKey(const Message&, int toWho) {
    if (!text.empty() && sendChat) {
        const std::string line = text;
        sendChat(*this, line.c_str(), toWho);
    }
    SetupDisplayString("", 0);
    UpdateScreen();
    return 1;
}

int ChatEdit::OnEnter(const Message& msg) { return OnFunctionKey(msg, kToAll); }

int ChatEdit::OnEscape(const Message&) {
    activated = 0;
    parent->SetFocus(-1);
    SetFocus(false);
    SetupDisplayString("", 0);
    UpdateScreen();
    return 1;
}

void ChatEdit::SendChatCleanup() {
    parent->SetFocus(-1);
    SetFocus(false);
    activated = 0;
    const WindowManager::CanvasScope canvas(ui.wm, parent->fullScreen);
    Draw();
}

void ChatEdit::Activate() {
    activated = 1;
    SetFocus(true);
    parent->SetFocus(id);
    const WindowManager::CanvasScope canvas(ui.wm, parent->fullScreen);
    Draw();
    UpdateScreen();
}

// ---- the free functions ----

void SendChat(const ChatWorld& w, const char* chatString, int toWho) {
    ChatManager& c = *w.chat;
    const ChatHost& h = *w.host;
    if (_stricmp(chatString, w.pingCommand) == 0) {
        if (toWho == ChatEdit::kToAll)
            c.SystemMsg(w.pingAll, {}, h);
        else
            c.SystemMsg(w.pingPlayer, {w.playerName(toWho)}, h);
        const uint32_t now = h.time();
        if (w.transmitPing) w.transmitPing(now, toWho);
        return;
    }
    std::string outgoing = chatString;
    if (toWho != ChatEdit::kToAll) {
        const std::string recipient = w.playerHuman(toWho) ? w.recordName(toWho) : std::string("???");
        c.AddChat(w.playerName(w.localPlayer) + ": (" + w.whisperLine + ":" + recipient + ") " + chatString, h);
        outgoing = std::string("(") + w.whisperWire + ") " + chatString;
        if (outgoing.size() >= 256) ++c.undefined;
    } else {
        c.AddChat(w.playerName(w.localPlayer) + ": " + chatString, h);
    }
    if (w.transmitChat) w.transmitChat(outgoing, toWho);
}

namespace {
// CNetMsg's 0x14 bytes: from (-1 until stamped), dpidFrom, the subtype, the size, the uncompressed size.
struct WireHeader {
    int32_t from = -1;
    uint32_t dpidFrom = 0;
    int32_t subType = 0;
    uint32_t size = 0;
    uint32_t uncompressedSize = 0;
};
std::vector<uint8_t> Message(int32_t type, size_t bytes, uint32_t size, const void* payload, size_t payloadBytes) {
    std::vector<uint8_t> m(bytes, 0);
    WireHeader h;
    h.subType = type;
    h.size = size;
    std::memcpy(m.data(), &h, sizeof h);
    std::memcpy(m.data() + sizeof h, payload, payloadBytes);
    return m;
}
}  // namespace

std::vector<uint8_t> ChatMsgBytes(const std::string& text) {
    const size_t n = strnlen(text.c_str(), kChatMsgTextSize - 1);  // strncpy(m_text, text, 127)
    return Message(kRsChatMsg, sizeof(WireHeader) + kChatMsgTextSize, uint32_t(sizeof(WireHeader) + n + 1), text.data(), n);
}

std::vector<uint8_t> PingMsgBytes(uint32_t time) {
    return Message(kRsPingMsg, kPingMsgSize, kPingMsgSize, &time, sizeof time);
}

void ReceiveChat(const ChatWorld& w, const char* chatString, int fromPlayer) {
    // host: playerName - game::getPlayerName GOG 0x4ceb60 (the host's game::GetPlayerName).
    w.chat->AddChat(w.playerName(fromPlayer) + ": " + chatString, *w.host);
}

}  // namespace h3::ui::advmap
