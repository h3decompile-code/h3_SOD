// The network lobby: see lobby_net.h. The handlers port homm3-decomp singleselectionwindow.cpp's g_remoteOn parts
// (GOG addresses at each function).
#include "h3/ui/menu/lobby_net.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "h3/core/text.h"
#include "h3/game/creatures.h"
#include "h3/mod/hdplus.h"
#include "h3/save/save_read.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/normal_dialog.h"

namespace h3::ui::menu {

namespace {
// genrltxt.txt lines.
enum : int {
    kTextChatPingResult = 67, kTextChatPingCommand = 73, kTextRemoteSessionDestroyed = 329,
    kTextLocalPlayerIsHost = 471, kTextHostLaunchedWithoutPlayer = 525, kTextPlayerEntersGame = 526,
    kTextPlayerLeftGame = 527, kTextNewHost = 529, kTextHideChat = 532, kTextShowChat = 533,
    kTextHostPreparingGame = 534, kTextHostLeftGameCdRequired = 655, kTextNetworkVersionMismatch = 666,
    kTextRandomMapGenerating = 731
};
// The window's widgets the network parts touch.
enum : int {
    kWidgetDescriptionLabel = 105, kWidgetChatEditId = 180, kWidgetChatBack = 181, kWidgetChatSliderId = 336,
    kWidgetChatText = 179, kWidgetChatSliderBack = 389, kWidgetBegin = 186, kWidgetChatToggle = 131,
    kWidgetNameList = 182, kWidgetHandicapFirst = 207
};
constexpr size_t kPlayerRecordSize = 0x7c;  // CNetPlayerHandlerPlayer
constexpr int kWhite = 4;           // TColor WHITE
constexpr int kArrayHandicap = 17;  // Arraytxt.txt's HandiText block (g_handiText)

void Hide(Widget* w) {
    if (w) w->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
}
void Show(Widget* w) {
    if (w) w->SendMessage(kCmdSetStatus, kStActive | kStDrawn);
}
void Dialog(screens::ScreenWorld& sw, const char* text) {
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = 1;
    sw.host->NormalDialog(a);
}
void SendText(Widget* w, const char* text) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = w->id;
    m.text = text;
    m.window = w->parent;
    w->Main(m);
}

// CNetPlayerHandlerPlayer's bytes (a message's copy).
void PutPlayer(LobbyMsg& m, size_t at, const LobbyPlayer& p) {
    m.Put32(at + 0x00, int32_t(p.dpid));
    std::memcpy(m.bytes.data() + at + 0x04, p.name, sizeof p.name);
    m.Put32(at + 0x1c, p.version);
    m.Put32(at + 0x20, p.heroIndex);
    m.Put32(at + 0x24, p.townIndex);
    m.Put32(at + 0x28, p.availableHeroesCount);
    for (size_t k = 0; k < 16; ++k) m.Put32(at + 0x2c + 4 * k, p.availableHeroes[k]);
    m.Put32(at + 0x6c, p.startBonusIndex);
    m.Put32(at + 0x70, p.playerPos);
    m.Put32(at + 0x74, p.color);
    m.Put8(at + 0x78, uint8_t(p.handicap));
}
LobbyPlayer ReadPlayer(const LobbyMsg& m, size_t at) {
    LobbyPlayer p;
    p.dpid = m.U32(at);
    std::memcpy(p.name, m.bytes.data() + at + 4, sizeof p.name);
    p.version = m.I32(at + 0x1c);
    p.heroIndex = m.I32(at + 0x20);
    p.townIndex = m.I32(at + 0x24);
    p.availableHeroesCount = m.I32(at + 0x28);
    for (size_t k = 0; k < 16; ++k) p.availableHeroes[k] = m.I32(at + 0x2c + 4 * k);
    p.startBonusIndex = m.I32(at + 0x6c);
    p.playerPos = m.I32(at + 0x70);
    p.color = m.I32(at + 0x74);
    p.handicap = int8_t(m.U8(at + 0x78));
    return p;
}
}  // namespace

// --- messages ---

LobbyMsg::LobbyMsg(int32_t subType, uint32_t size) : bytes(size < 0x14 ? 0x14 : size, 0) {
    Put32(0, -1);
    Put32(8, subType);
    Put32(12, int32_t(size));
}
int32_t LobbyMsg::I32(size_t at) const {
    int32_t v = 0;
    if (at + 4 <= bytes.size()) std::memcpy(&v, bytes.data() + at, 4);
    return v;
}
void LobbyMsg::Put32(size_t at, int32_t v) {
    if (at + 4 <= bytes.size()) std::memcpy(bytes.data() + at, &v, 4);
}
void LobbyMsg::PutStr(size_t at, const char* src, size_t n) {
    if (at + n > bytes.size()) return;
    char* d = reinterpret_cast<char*>(bytes.data() + at);
    size_t i = 0;
    for (; i < n && src[i]; ++i) d[i] = src[i];
    for (; i < n; ++i) d[i] = 0;
}

// --- the serialized header messages ---

namespace {
// t_memory_file's writing side behind h3/save's writers: the message's bytes grow, the undefined ranges are kept as
// message offsets.
class MsgFile : public save::SaveFile {
public:
    MsgFile(LobbyMsg& m, std::vector<std::pair<uint32_t, uint32_t>>* undefined) : m_(m), undefined_(undefined) {}
    int32_t Write(const void* data, int32_t len) override {
        last_ = uint32_t(m_.bytes.size());
        const uint8_t* p = static_cast<const uint8_t*>(data);
        m_.bytes.insert(m_.bytes.end(), p, p + len);
        return len;
    }
    void Undefined(int32_t from, int32_t count) override { Mark(last_ + uint32_t(from), uint32_t(count)); }
    void Mark(uint32_t at, uint32_t count) {
        if (undefined_ && count) undefined_->push_back({at, count});
    }

private:
    LobbyMsg& m_;
    std::vector<std::pair<uint32_t, uint32_t>>* undefined_;
    uint32_t last_ = 0;
};
// send / sendToDPID's end: the wire message's size is the file's position.
void Close(LobbyMsg& m) { m.Put32(12, int32_t(m.bytes.size())); }

save::SaveGameState StateOf(const SavedRowHeader& h) {
    save::SaveGameState s;
    s.campaign = h.campaign, s.mapKind = h.mapKind, s.headerStack = h.headerStack, s.mapInfo = h.mapInfo;
    s.setupOptions = h.setupOptions, s.campaignInfo = h.campaignInfo, s.saveName = h.saveName;
    s.nameBuffer = h.nameBuffer, s.f1f454 = h.f1f454, s.f1f635 = h.f1f635, s.isDead = h.isDead;
    for (size_t p = 0; p < 8; ++p) s.players[p].raw[0xe2] = uint8_t(h.human[p] != 0);
    s.currentPlayer = h.currentPlayer;
    return s;
}
}  // namespace

// CNewMapHeaderInfoMsg::write GOG 0x577a30 inside t_complex_net_message::send GOG 0x512d40.
LobbyMsg BuildNewMapHeaderInfoMsg(const map::MapHeader& header, std::vector<std::pair<uint32_t, uint32_t>>* undefined,
                                  bool* refused) {
    LobbyMsg m(kRsNewMapHeaderInfo, 0x14);
    MsgFile f(m, undefined);
    if (save::SaveMapHeader(f, header) == save::kNotReproduced && refused) *refused = true;
    Close(m);
    return m;
}

// CGameHeaderInfoMsg::write GOG 0x577950 (with GameSelectionHeadersStruct::write expanded) inside sendToDPID.
LobbyMsg BuildGameHeaderInfoMsg(uint8_t flag, int32_t number, const SelectionHeader& row,
                                std::vector<std::pair<uint32_t, uint32_t>>* undefined, bool* refused) {
    LobbyMsg m(kRsGameHeaderInfo, 0x14);
    MsgFile f(m, undefined);
    f.Write(&flag, 1);
    f.Write(&number, 4);
    if (save::SaveMapHeader(f, row.header) == save::kNotReproduced && refused) *refused = true;
    f.Write(row.setup.data(), int32_t(row.setup.size()));
    f.Write(row.wasHuman.data(), 0x20);
    f.Undefined(0, 0x20);  // the row's constructor leaves m_wasHuman as the stack had it
    f.Write(row.heroAvailability.data(), int32_t(row.heroAvailability.size()));
    f.Write(row.title.data(), int32_t(row.title.size()));
    f.Write(row.description.data(), int32_t(row.description.size()));
    f.Write(&row.fileTime, 8);
    const uint32_t savedAt = uint32_t(m.bytes.size());
    save::SaveGameState s = row.saved ? StateOf(*row.saved) : save::NewSavedGameHeader();
    if (!row.saved) s.setupOptions = DefaultSetup();  // SGameSetupOptions::SGameSetupOptions GOG 0x45ac20
    if (save::SaveSavedGameHeader(f, s) == save::kNotReproduced && refused) *refused = true;
    // SavedGameHeader::SavedGameHeader GOG 0x4bc0e0 sets the magic and the version: the rest is the stack's.
    if (!row.saved) f.Mark(savedAt + 12, uint32_t(m.bytes.size()) - savedAt - 12);
    Close(m);
    return m;
}

// CGameHeaderInfoMsg::read GOG 0x577880 inside t_complex_net_message::readMessage GOG 0x512e00. The memory file's
// read (t_memory_file::read GOG 0x512b30) copies what is left of a field cut short and advances past it, and nothing
// tests the fields' reads or the map header's result: a cut message leaves the fields after the cut as the row's
// constructor made them and the cut field partly read. A cut flag or number leaves the read's local as the stack had
// it (the row's list and index then the stack's): refused.
int ReadGameHeaderInfoMsg(const LobbyMsg& msg, uint8_t& flag, int32_t& number, SelectionHeader& row, size_t* savedAt) {
    const uint8_t* d = msg.bytes.data();
    const size_t size = msg.bytes.size();
    size_t pos = 0x14;
    auto get = [&](void* to, size_t n) {  // t_memory_file::read GOG 0x512b30: clamped to the bytes left
        const size_t k = pos >= size ? 0 : std::min(n, size - pos);
        if (k) std::memcpy(to, d + pos, k);
        pos += k;
        return k == n;
    };
    uint8_t f = 0;
    if (!get(&f, 1)) return save::kNotReproduced;
    flag = f != 0;
    if (!get(&number, 4)) return save::kNotReproduced;
    int r = save::LoadMapHeaderAt(d, size, pos, row.header, 42);
    row.loadedHeader = true;
    if (r == save::kNotReproduced) return r;
    // Every field is read in order, whatever the one before gave.
    bool whole = get(row.setup.data(), row.setup.size());
    whole = get(row.wasHuman.data(), 0x20) && whole;
    whole = get(row.heroAvailability.data(), row.heroAvailability.size()) && whole;
    whole = get(row.title.data(), row.title.size()) && whole;
    whole = get(row.description.data(), row.description.size()) && whole;
    whole = get(&row.fileTime, 8) && whole;
    // A cut before the saved header: its load reads nothing (SavedGameHeader::load fails at its first read) and the
    // row keeps the constructor's.
    if (r != 0 || !whole) return -1;
    if (savedAt) *savedAt = pos;
    save::SaveGameState s;
    save::LoadReadContext c;
    r = save::LoadSavedGameHeaderAt(d, size, pos, s, c);
    if (r == save::kNotReproduced) return r;
    auto saved = std::make_shared<SavedRowHeader>();
    saved->campaign = s.campaign, saved->mapKind = s.mapKind, saved->headerStack = s.headerStack;
    saved->mapInfo = s.mapInfo, saved->setupOptions = s.setupOptions, saved->campaignInfo = s.campaignInfo;
    saved->saveName = s.saveName, saved->nameBuffer = s.nameBuffer, saved->f1f454 = s.f1f454, saved->f1f635 = s.f1f635;
    saved->isDead = s.isDead, saved->human = c.humanFlags, saved->currentPlayer = s.currentPlayer;
    row.saved = saved;
    // The fields of the saved header the lobby reads (as getHeader's load leaves them).
    row.savedVersion = c.version;
    row.gameVersion = s.mapKind;
    row.campaignGame = s.campaign != 0;
    row.campaign = s.campaignInfo.bigCampaignIndex;
    row.deadPlayer = s.isDead;
    for (size_t i = 0; i < 8; ++i) row.humanPlayer[i] = int32_t(c.humanFlags[i]);
    return r;
}

// --- the header transfer ---

// CNewPlayerUpdateProc::go GOG 0x5789f0: CGameHeaderInfoInitMsgEx (0x30: the map count at +0x14, the load mode at
// +0x18, the version at +0x1c) to the joining player.
void NewPlayerUpdateProc::Go() {
    LobbyMsg m(kRsGameHeaderInfoInit, 0x30);
    m.Put32(0x14, int32_t(lobby.headersA.size()));
    m.Put8(0x18, uint8_t(lobby.loadMode));
    m.PutStr(0x1c, lobby.gameVersion, 19);
    lobby.Transmit(m, dpid, false, true);
}

// CNewPlayerUpdateProc::requestConfirmation (inlined): CReqHeaderConfirmMsg. not ported: CLogFile::log 0x404df0 (empty).
void NewPlayerUpdateProc::RequestConfirmation() {
    LobbyMsg m(kRsReqHeaderConfirm, 0x14);
    lobby.Transmit(m, dpid, false, true);
}

// CNewPlayerUpdateProc::handleRequests GOG 0x578010: each requested row as CGameHeaderInfoMsg, compressed and
// guaranteed.
void NewPlayerUpdateProc::HandleRequests() {
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20, SavedGameHeader::SavedGameHeader GOG 0x4bc0e0,
    // inlined: NewSMapHeader::NewSMapHeader GOG 0x45a7a0, GameSelectionHeadersStruct::operator= GOG 0x578440,
    // Inlined here: CGameHeaderInfoMsg GOG 0x579060, CGameHeaderInfoMsg::write GOG 0x577950 (BuildGameHeaderInfoMsg)
    // Inlined here: t_complex_net_message::t_complex_net_message GOG 0x512c50 (BuildGameHeaderInfoMsg's message)
    // Inlined here: t_complex_net_message::sendToDPID GOG 0x512c80 (SendRow's Transmit(m, dpid, compressed, guaranteed))
    if (requests.empty()) return;
    for (const HeaderRequest& q : requests) SendRow(q.flag, q.number);
    requests.clear();
}

// CGameHeaderInfoMsg(flag, number, row).sendToDPID(m_dpid, 1, 1). A number outside the list indexes past the
// vector in the original: refused.
void NewPlayerUpdateProc::SendRow(uint8_t flag, int number) {
    const std::vector<SelectionHeader>& rows = flag ? lobby.transferHeaders : lobby.headersA;
    if (number < 0 || size_t(number) >= rows.size()) return lobby.lw.Screens().Refuse(__LINE__);
    bool refused = false;
    LobbyMsg m = BuildGameHeaderInfoMsg(flag, number, rows[size_t(number)], nullptr, &refused);
    if (refused) return lobby.lw.Screens().Refuse(__LINE__);  // a save the original overruns
    lobby.Transmit(m, dpid, true, true);
}

// CNewPlayerUpdateProc::tick GOG 0x578a90: every 75 ms up to five rows (CMapFileNameMsg: the file name, the towns and
// the file's time; a saved game's row is the whole header, CGameHeaderInfoMsg), then the confirmation request.
void NewPlayerUpdateProc::Tick() {
    // host: Time — GameTime::get GOG 0x4f82e0 (LobbyNetHost::Time / ElapsedSince: the app's clock)
    // Inlined here: GameSelectionHeadersStruct GOG 0x578e00 / operator= GOG 0x578440 (SelectionHeader), CGameHeaderInfoMsg
    // Inlined here: CGameHeaderInfoMsg GOG 0x579060 (SendRow's BuildGameHeaderInfoMsg)
    // Inlined here: t_complex_net_message::t_complex_net_message GOG 0x512c50 (SendRow's BuildGameHeaderInfoMsg)
    // Inlined here: t_complex_net_message::sendToDPID GOG 0x512c80 (SendRow's Transmit(m, dpid, compressed, guaranteed))
    LobbyNetHost& n = *lobby.lw.net;
    if (mod::WaitsStill(uint32_t(n.ElapsedSince(lastSendTime)), 75)) return;
    if (size_t(nextHeader) < lobby.headersA.size()) {
        for (int i = 0; i < 5; ++i) {
            if (lobby.loadMode) {
                SendRow(0, nextHeader);
            } else {
                const SelectionHeader& h = lobby.headersA[size_t(nextHeader)];
                LobbyMsg m(kRsMapFileName, 0x84);
                m.Put8(0x14, 0);
                m.Put32(0x18, nextHeader);
                m.PutStr(0x1c, reinterpret_cast<const char*>(h.setup.data() + setup::kFilename), 0x3c);
                std::memcpy(m.bytes.data() + 0x7c, &h.fileTime, 8);
                std::memcpy(m.bytes.data() + 0x5c, h.setup.data() + setup::kAlignment, 0x20);
                lobby.Transmit(m, dpid, true, false);
            }
            ++nextHeader;
            if (!requests.empty()) HandleRequests();
            if (size_t(nextHeader) >= lobby.headersA.size()) {
                RequestConfirmation();
                break;
            }
        }
    } else if (!requests.empty()) {
        HandleRequests();
        RequestConfirmation();
    }
    lastSendTime = n.Time();
}

// CNewPlayerUpdateProc::finish GOG 0x5795a0: the end of the list, the filter, the scroll, the setup, the open panel
// and the difficulty as clicks, the seats and the faces.
void NewPlayerUpdateProc::Finish() {
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20, CUpdatePlayerPosMsg GOG 0x579870 (LobbyMsg).
    LobbyMsg end(kRsGameHeaderInfoEnd, 0x14);
    lobby.Transmit(end, dpid, false, true);
    LobbyMsg filter(kRsSetFilter, 0x18);
    filter.Put32(0x14, lobby.mapSizeFilter);
    lobby.Transmit(filter, dpid, false, true);
    LobbyMsg scroll(kRsScroll, 0x1c);
    scroll.Put32(0x14, lobby.currentMap);
    scroll.Put32(0x18, lobby.currentIndex);
    lobby.Transmit(scroll, dpid, false, true);
    lobby.SendSetupInfo(dpid);
    auto click = [&](int widget) {
        LobbyMsg m(kRsClick, 0x18);
        m.Put32(0x14, widget);
        lobby.Transmit(m, dpid, false, true);
    };
    if (lobby.inAdvancedOptions)
        click(129);
    else if (lobby.inScenarioOptions)
        click(128);
    else if (lobby.inFilterOptions)
        click(130);
    click(int8_t(lobby.lobby.setup[setup::kDifficulty]) + 107);
    lobby.SendPlayerPositions(dpid);
    lobby.CheckFaces();
    lobby.SendPlayerFaces();
}

// t_map_list_update::go GOG 0x577d70: CTransferHeaderInfoInitMsg (the generated maps' count).
void MapListUpdate::Go() {
    LobbyMsg m(kRsGameHeaderInfoInitEx, 0x18);
    m.Put32(0x14, int32_t(lobby.transferHeaders.size()));
    lobby.Transmit(m, dpid, false, true);
}

// t_map_list_update::tick GOG 0x577de0.
void MapListUpdate::Tick() {
    // host: Time — GameTime::get GOG 0x4f82e0 (LobbyNetHost::Time / ElapsedSince: the app's clock)
    LobbyNetHost& n = *lobby.lw.net;
    if (n.ElapsedSince(lastSendTime) < 75) return;
    if (size_t(nextHeader) < lobby.transferHeaders.size()) {
        for (int k = 0; k < 5; ++k) {
            const SelectionHeader& h = lobby.transferHeaders[size_t(nextHeader)];
            LobbyMsg m(kRsMapFileName, 0x84);
            m.Put8(0x14, 1);
            m.Put32(0x18, nextHeader);
            m.PutStr(0x1c, reinterpret_cast<const char*>(h.setup.data() + setup::kFilename), 0x3c);
            std::memcpy(m.bytes.data() + 0x7c, &h.fileTime, 8);
            std::memcpy(m.bytes.data() + 0x5c, h.setup.data() + setup::kAlignment, 0x20);
            lobby.Transmit(m, dpid, true, false);
            ++nextHeader;
            if (!requests.empty()) HandleRequests();
            if (size_t(nextHeader) >= lobby.transferHeaders.size()) {
                RequestConfirmation();
                break;
            }
        }
    } else if (!requests.empty()) {
        HandleRequests();
        RequestConfirmation();
    }
    lastSendTime = n.Time();
}

// t_map_list_update::finish GOG 0x578930.
void MapListUpdate::Finish() {
    LobbyMsg end(kRsGameHeaderInfoEnd, 0x14);
    lobby.Transmit(end, dpid, false, true);
    LobbyMsg filter(kRsSetFilter, 0x18);
    filter.Put32(0x14, lobby.mapSizeFilter);
    lobby.Transmit(filter, dpid, false, true);
    LobbyMsg scroll(kRsScroll, 0x1c);
    scroll.Put32(0x14, lobby.currentMap);
    scroll.Put32(0x18, lobby.currentIndex);
    lobby.Transmit(scroll, dpid, false, true);
}

// CNewPlayerUpdateMan::tick (expanded into the window handler): each job ticked, the finished ones deleted.
void NewPlayerUpdateMan::Tick() {
    for (auto& p : procs)
        if (p) {
            p->Tick();
            if (p->IsFinished()) p.reset();
        }
}
bool NewPlayerUpdateMan::IsSendingHeaders() const {
    for (const auto& p : procs)
        if (p) return true;
    return false;
}
int NewPlayerUpdateMan::GetFirstAvailable() const {
    for (int i = 0; i < 8; ++i)
        if (!procs[size_t(i)]) return i;
    return -1;
}
NewPlayerUpdateProc* NewPlayerUpdateMan::GetProc(uint32_t dpid) {
    for (auto& p : procs)
        if (p && p->dpid == dpid) return p.get();
    return nullptr;
}
void NewPlayerUpdateMan::PlayerDropped(uint32_t dpid) {
    for (auto& p : procs)
        if (p && p->dpid == dpid) p.reset();
}
void NewPlayerUpdateMan::HeaderConfirmed(uint32_t dpid) {
    if (NewPlayerUpdateProc* p = GetProc(dpid)) p->HeaderConfirmed();
}
void NewPlayerUpdateMan::HeaderRequested(uint32_t dpid, uint8_t flag, int number) {
    if (NewPlayerUpdateProc* p = GetProc(dpid)) p->HeaderRequested(flag, number);
}
void NewPlayerUpdateMan::NewPlayer(uint32_t dpid) {
    const int i = GetFirstAvailable();
    if (i == -1) return;
    procs[size_t(i)] = std::make_unique<NewPlayerUpdateProc>(lobby, dpid);
    procs[size_t(i)]->Go();
}
void NewPlayerUpdateMan::RequestMapHeaders(uint32_t dpid) {
    const int i = GetFirstAvailable();
    if (i == -1) return;
    procs[size_t(i)] = std::make_unique<MapListUpdate>(lobby, dpid);
    procs[size_t(i)]->Go();
}

// --- the chat pane's widgets ---

void ChatSlider::SetResolution(int num) {
    numStates = num > 0 ? num : 1;
    if (numStates < currentState) {
        currentState = numStates;
        oldState = numStates;
    }
}

void ChatSlider::SetState(int state) {
    const int n = numStates;
    if (state >= n) state = n - 1;
    if (state < 0) state = 0;
    currentState = state;
    oldState = state;
    knobPos = n <= 1 ? 0x10 : knobRange * state / (n - 1) + 0x10;
}

ChatWidget::ChatWidget(Ui& ui, int x, int y, int w, int h, const char* text, const char* font, int color, int id,
                       uint32_t justify, int backColor, int style)
    : TextWidget(ui, x, y, w, h, text, font, color, id, justify, backColor, style), save(w, h) {}

// CChatWidget::draw GOG 0x57ca90: the background saved the first time, restored after; then the text.
void ChatWidget::Draw() const {
    // Inlined here: textWidget::draw GOG 0x5bc5f0 (TextWidget::Draw), Bitmap16Bit::Draw GOG 0x44e2b0 (the saved screen).
    if (!saved) {
        saved = true;
        save.Grab(ui.Screen(), x + parent->x, y + parent->y);
    } else {
        save.Draw(0, 0, width, height, ui.Screen(), x + parent->x, y + parent->y, false);
    }
    TextWidget::Draw();
}

LobbyChatEdit::LobbyChatEdit(Ui& ui, LobbyWindow& w)
    : advmap::ChatEdit(ui, 415, 259, 334, 16, 127, "", "smalfont.fnt", kWhite, 0, "ircentry.pcx", 0, kWidgetChatEditId,
                       0x100, 0, 7, 5),
      lobby(w) {
    // Inlined here: CChatEdit::CChatEdit GOG 0x5541a0 (the base initializer above; GOG inlines this class's
    // constructor into TSingleSelectionWindow's)
    // CSingleSelectionChatEdit::sendChat GOG 0x57cc00: to everyone through the window.
    sendChat = [](advmap::ChatEdit& e, const char* text, int) {
        static_cast<LobbyChatEdit&>(e).lobby.SendChat(kNetBroadcastDpid, text);
    };
}

// CChatEdit::onKeyPress GOG 0x554240: Enter sends to all, Escape clears, F1..F8 send to that player, the rest edits.
int LobbyChatEdit::OnKeyPress(Message& msg) {
    const int key = CharPressed(msg);
    if (key == kKeyEnter) return OnEnter(msg);
    if (key == kKeyEscape) return OnEscape(msg);
    if (key >= kKeyF1 && key <= kKeyF1 + 7) return OnFunctionKey(msg, key - kKeyF1);  // F1..F8
    const int result = TextEntry::OnKeyPress(msg);
    UpdateScreen();
    return result;
}

// CChatEdit::onEscape GOG 0x5543c0: the line cleared.
int LobbyChatEdit::OnEscape(const Message&) {
    SetupDisplayString("", 0);
    UpdateScreen();
    return 1;
}

// CSingleSelectionChatEdit::ignoreKey GOG 0x57cd00: Escape and the keypad's list keys go to the window.
bool LobbyChatEdit::IgnoreKey(const Message& msg) const {
    switch (msg.codeX) {
    case kKeyEscape:
    case kKeyKp8:
    case kKeyKp9:
    case kKeyKp2:
    case kKeyKp3: return true;
    default: return false;
    }
}

// --- the window's network parts ---

// transmitRemoteDataDPID GOG 0x554560: nothing goes out once the session is left (g_remoteOn and g_dPlay; a
// remoteCleanup inside a nested handler leaves the window running).
int LobbyWindow::Transmit(LobbyMsg& m, uint32_t dpid, bool compress, bool guaranteed) {
    if (!lw.net || !lobby.remoteOn || !lw.net->HasDPlay()) return 0;
    return lw.net->Transmit(m, dpid, compress, guaranteed);
}

LobbyPlayer* LobbyWindow::GetPlayer(uint32_t dpid) {
    for (LobbyPlayer& p : humanPlayers)
        if (p.dpid == dpid) return &p;
    return nullptr;
}

// CHostWaitDlg (0x80, vtable 0x641cf8): a CAnimatedDlg until a message from `forWho` comes.
// CHostWaitDlg::wait (inlined into handleNetMsg): see there.
void HostWaitDialog::Wait(uint32_t from, const char* text) {
    forWho = from;
    const uint32_t now = ui.Time();
    if (world.randomSeed) *world.randomSeed = int32_t(now);  // sRand GOG 0x50c5f0
    world.rng->Seed(now);
    int creature;
    do {
        creature = world.rng->Range(0, content::Raw(content::CreatureId::ChaosHydra));  // the eight towns' creatures
    } while (creature == content::Raw(content::CreatureId::ArchDevil) || creature == content::Raw(content::CreatureId::Devil));
    SetupAnimated(text, world.mediumFont, (*world.creatureSprites)[size_t(creature)].c_str(), 0);
    DoModal(false);
}

// CHostWaitDlg::handleMessage GOG 0x5891b0: CAnimatedDlg::handleMessage GOG 0x554d90 (the animation's tick), then
// the next message (getRemoteData(1, 0)); one from `forWho` ends the dialog. A message from another player is dropped
// (the original keeps only the last one).
int HostWaitDialog::HandleMessage(Message& msg) {
    const int ret = AnimatedDialog::HandleMessage(msg);
    received = net.GetRemoteData(true, nullptr);
    if (!received.Empty() && received.DpidFrom() == forWho) return ExitDialog(msg);
    return ret;
}

// TSingleSelectionWindow::handleNetMsg GOG 0x5887a0. 1: the window ends (cancel: with the cancel return).
bool LobbyWindow::HandleNetMsg(LobbyMsg& msg, bool& cancel) {
    // Inlined here: message::message GOG 0x589190, t_map_list_update GOG 0x589240 and t_complex_net_message GOG 0x512c20
    // (LobbyMsg, MapListUpdate).
    // Inlined here: sRand GOG 0x50c5f0, CAnimatedDlg GOG 0x554a50 / ~CAnimatedDlg GOG 0x554ab0 (HostWaitDialog).
    // not needed: destroyMsg GOG 0x555910 — only frees the message's memory; LobbyMsg's vector owns the bytes.
    // Inlined here: t_complex_net_message::readMessage GOG 0x512e00 (onNewMapHeaderInfo's, expanded here:
    // OnNewMapHeaderInfo's read).

    // Inlined here: FUN_00404df0 GOG 0x404df0 (CLogFile::log: empty in retail, nothing to do).
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time: CHostWaitDlg::wait's seed, HostWaitDialog::Wait).
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (the resized rows: SelectionHeader's MapHeader).
    // host: ShutDown - shutDown GOG 0x4f3690 (a lost session: LobbyNetHost::ShutDown).
    screens::ScreenWorld& sw = lw.Screens();
    LobbyNetHost& n = *lw.net;
    switch (HandleHdNetMsg(msg)) {
    case HdNet::kPass: break;
    case HdNet::kTaken: return false;
    case HdNet::kLeave: cancel = true; return true;
    }
    if (!receivedMaps) {
        switch (msg.SubType()) {
        case kRsGameTransmitInit:
        case kRsChatMsg:
        case kRsPlayerDropped:
        case kRsSetAsHost:
        case kRsGameHeaderInfo:
        case kRsGameHeaderInfoInit:
        case kRsGameHeaderInfoEnd:
        case kRsMapFileName:
        case kRsUpdatePlayerPos:
        case kRsReqHeaderConfirm:
        case kRsLaunchingGame:
        case kRsBadVersion:
        case kRsSetupPing:
        case kRsSetupPingResponse:
        case kRsSessionLost:
        case kRsGameTransmitPending:
        case kRsGameHeaderInfoInitEx:
        case kRsHeadersRequest: break;
        default: return false;  // destroyMsg
        }
    }
    switch (msg.SubType()) {
    case kRsUpdatePlayerPos: OnUpdatePlayerPosMsg(msg); break;
    case kRsNewSetupInfo: OnNewSetupInfoMsg(msg); break;
    case kRsNewPlayer: OnNewPlayerMsg(msg); break;
    case kRsHeadersRequest:
        if (IsHost()) newPlayerUpdateMan->RequestMapHeaders(msg.DpidFrom());
        break;
    case kRsGameTransmitInit: {
        receivedMaps = true;
        if (GetThisPlayer() && GetThisPlayer()->playerPos == -1) {
            n.RemoteCleanup();  // remoteCleanup GOG 0x5544b0: also the single protocol
            lobby.remoteOn = false;
            lobby.netProtocol = 0;
            cancel = true;
            Dialog(sw, sw.General(kTextHostLaunchedWithoutPlayer));
            return true;
        }
        if (OnGameTransmitInitMsg(msg)) return true;
        Dialog(sw, sw.General(kTextRemoteSessionDestroyed));  // the failed transfer: as a lost session
        n.ShutDown();
        break;
    }
    case kRsSessionLost:
        Dialog(sw, sw.General(kTextRemoteSessionDestroyed));
        n.ShutDown();
        break;
    case kRsPlayerDropped:
        OnPlayerDroppedMsg(msg);
        if (HdSetupOn() && IsHost()) AfterHdPlayerDropped();
        break;
    case kRsSetAsHost:
        if (n.NoCdRom()) {
            n.RemoteCleanup();  // remoteCleanup GOG 0x5544b0: also the single protocol
            lobby.remoteOn = false;
            lobby.netProtocol = 0;
            Dialog(sw, sw.General(kTextHostLeftGameCdRequired));
            cancel = true;
            return true;
        }
        OnSetAsHostMsg();
        break;
    case kRsNewMapHeaderInfo: OnNewMapHeaderInfo(msg); break;
    case kRsGameHeaderInfo: OnGameHeaderInfoMsg(msg); break;
    case kRsGameHeaderInfoEnd: OnGameHeaderInfoEndMsg(); break;
    case kRsScroll:
        // onScrollMsg.
        currentIndex = msg.I32(0x18);
        fileSlider->SetState(currentIndex);
        SetCurrentMap(msg.I32(0x14), true);
        break;
    case kRsGameHeaderInfoInit:
        if (!OnGameHeaderInfoInitMsg(msg)) {
            cancel = true;
            return true;
        }
        break;
    case kRsGameHeaderInfoInitEx: {  // Inlined here: TSingleSelectionWindow::onGameHeaderInfoInitMsgEx GOG 0x58a780
        receivedMaps = false;
        receivingMaps = true;
        const int count = msg.I32(0x14);
        // Both vectors resized to the count as unsigned: a negative count is a huge allocation that fails in the
        // original (MC-Q8-6): refused, not clamped.
        if (count < 0) {
            sw.Refuse(__LINE__);
            break;
        }
        transferHeaders.assign(size_t(count), SelectionHeader());
        selectionHeaders.assign(size_t(count), SelectionHeader());
        for (SelectionHeader& h : transferHeaders) h.setup[setup::kFileInitialized] = 0;
        break;
    }
    case kRsSortMaps:
        sortDirection = msg.I32(0x18) != 0;
        SortMaps(msg.I32(0x14), true, true);
        break;
    case kRsSetFilter: SetFilter(msg.I32(0x14)); break;
    case kRsRequestHeroFace: OnRequestHeroFaceMsg(msg, false); break;
    case kRsRequestHeroFaceReply: OnRequestHeroFaceReplyMsg(msg.I32(0x14), msg.I32(0x18), false); break;
    case kRsSetAgr: OnSetAgrMsg(msg.I32(0x14), msg.I32(0x18), false); break;
    case kRsNewHost: OnNewHostMsg(msg.U32(0x14)); break;
    case kRsChatMsg: ReceiveChat(msg.DpidFrom(), msg.Str(0x14), false); break;
    case kRsMapFileName: OnMapFileNameMsg(msg); break;
    case kRsHeaderConfirm: newPlayerUpdateMan->HeaderConfirmed(msg.DpidFrom()); break;
    case kRsReqHeaderConfirm:
        // onReqHeaderConfirmMsg: CHeaderConfirmMsg when no row is missing.
        if (!CheckMissingHeaders(msg.DpidFrom())) {
            LobbyMsg m(kRsHeaderConfirm, 0x14);
            Transmit(m, msg.DpidFrom(), false, true);
        }
        break;
    case kRsMapHeaderRequest: newPlayerUpdateMan->HeaderRequested(msg.DpidFrom(), msg.U8(0x14), msg.I32(0x18)); break;
    case kRsClick: {  // onClickMsg: the host's click on a widget, replayed here
        Message click;
        click.id = kMsgWidget;
        click.codeX = kEvDeselect;
        click.codeY = msg.I32(0x14);
        bool exitFlag = false;
        OnWidgetDeselect(click, exitFlag, true);
        break;
    }
    case kRsTownUpdate: UpdateTown(msg.I32(0x14), msg.I32(0x18), false); break;
    case kRsGameTransmitPending:
    case kRsLaunchingGame: {
        // CHostWaitDlg's constructor (CAnimatedDlg GOG 0x554a50) and wait (inlined): sRand(GameTime::get()), the
        // animation's creature (random 0..111, never a devil or an arch devil), setup(text, g_mediumFont, its sprite, 0)
        // and doModal; then the host's message that ended the wait, handled here (CAnimatedDlg::~CAnimatedDlg GOG
        // 0x554ab0 after it).
        map::NewMapGame& g = lw.Game();
        std::vector<std::string> sprites;
        for (const game::CreatureInfo& c : *lw.heroTables->creatures) sprites.push_back(c.defName);
        int32_t seed = int32_t(g.lastSeed);
        NetDialogWorld nw;
        nw.general = [&sw](int line) { return sw.General(line); };
        nw.creatureSprites = &sprites;
        nw.rng = &g.rng;
        nw.randomSeed = &seed;
        // CAnimatedDlg::drawWindow's colours: game::getLocalPlayerGamePos GOG 0x4cea20 - outside the hot seat
        // g_localGamePos, this machine's seat as the lobby set it (not the screens' local player). Without a seat (-1)
        // the original takes the 32 colours before g_playerPalette's table (unknown memory): refused.
        if (lobby.localGamePos < 0 || lobby.localGamePos > game::kPlayerCount - 1) sw.Refuse(__LINE__);
        nw.localPlayer = lobby.localGamePos < 0 || lobby.localGamePos > game::kPlayerCount - 1 ? 0 : lobby.localGamePos;
        nw.mediumFont = ui.GetFont("medfont.fnt");
        HostWaitDialog dlg(ui, nw, n);
        dlg.Wait(msg.DpidFrom(), sw.General(msg.SubType() == kRsLaunchingGame ? kTextHostPreparingGame
                                                                                : kTextRandomMapGenerating));
        g.lastSeed = uint32_t(seed);
        LobbyMsg next = std::move(dlg.received);
        HandleNetMsg(next, cancel);  // (its return is dropped: this message's 0 - the cancel flag stays as it set it)
        break;
    }
    case kRsBadVersion:
        OnBadVersionMsg(msg);
        cancel = true;
        return true;
    case kRsSetupPing: {  // Inlined here: TSingleSelectionWindow::onPingMsg GOG 0x5894d0: CPingResponseMsg with the request's time
        LobbyMsg m(kRsSetupPingResponse, 0x18);
        m.Put32(0x14, msg.I32(0x14));
        Transmit(m, msg.DpidFrom(), false, true);
        break;
    }
    case kRsSetupPingResponse: OnPingResponseMsg(msg, false); break;
    default: break;
    }
    return false;
}

// onPingResponseMsg GOG 0x589510: the round trip into the chat.
void LobbyWindow::OnPingResponseMsg(const LobbyMsg& msg, bool inPopup) {
    // Inlined here: GameTime::get GOG 0x4f82e0 (LobbyNetHost::Time).
    char text[0x100];
    std::snprintf(text, sizeof text, lw.Screens().General(kTextChatPingResult),
                  int32_t(lw.net->ElapsedSince(msg.U32(0x14))));
    ReceiveChat(msg.DpidFrom(), text, inPopup);
}

// checkMissingHeaders GOG 0x5895c0: a row not received yet is asked for (CMapHeaderRequestMsg).
// not ported: CLogFile::log 0x404df0 (empty in retail).
bool LobbyWindow::CheckMissingHeaders(uint32_t dpidHost) {
    bool missing = false;
    for (size_t i = 0; i < headersA.size(); ++i)
        if (headersA[i].setup[setup::kFileInitialized] == 0) {
            LobbyMsg m(kRsMapHeaderRequest, 0x1c);
            m.Put8(0x14, 0);
            m.Put32(0x18, int32_t(i));
            Transmit(m, dpidHost, false, true);
            missing = true;
        }
    for (size_t i = 0; i < transferHeaders.size(); ++i)
        if (transferHeaders[i].setup[setup::kFileInitialized] == 0) {
            LobbyMsg m(kRsMapHeaderRequest, 0x1c);
            m.Put8(0x14, 1);
            m.Put32(0x18, int32_t(i));
            Transmit(m, dpidHost, false, true);
            missing = true;
        }
    return missing;
}

// onMapFileNameMsg GOG 0x589710: the row's file read here when it exists with the same time (the host's towns put
// into its setup), else asked for.
void LobbyWindow::OnMapFileNameMsg(const LobbyMsg& msg) {
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20, SavedGameHeader::SavedGameHeader GOG 0x4bc0e0,
    // GameSelectionHeadersStruct::operator= GOG 0x578440 (SelectionHeader).
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (the temporary SelectionHeader's MapHeader constructor).
    if (headersA.empty() && transferHeaders.empty()) return;
    if (headersA.empty()) return;  // m_headersA.size() == 0
    if (!receivingMaps) return;
    const uint8_t flag = msg.U8(0x14);
    const int number = msg.I32(0x18);
    // GF-F01: access() (0x5897a5) and getHeader (0x58984d) take msg+0x1c as a C string: a name with no NUL in its 64
    // bytes runs on into the town types (+0x5c) and the file time (+0x7c) up to the first zero byte. With no zero up
    // to the message's end the original reads past the received buffer: refused.
    constexpr size_t kNameAt = 0x1c;
    if (msg.bytes.size() <= kNameAt) return lw.Screens().Refuse(__LINE__);
    const auto nameEnd = std::find(msg.bytes.begin() + std::ptrdiff_t(kNameAt), msg.bytes.end(), uint8_t(0));
    if (nameEnd == msg.bytes.end()) return lw.Screens().Refuse(__LINE__);
    const std::string fileName(msg.bytes.begin() + std::ptrdiff_t(kNameAt), nameEnd);
    const std::string dir = randomMapMode ? "random_maps" : (loadMode || saveMode) ? "games" : "maps";
    auto request = [&] {
        LobbyMsg m(kRsMapHeaderRequest, 0x1c);
        m.Put8(0x14, flag);
        m.Put32(0x18, number);
        Transmit(m, msg.DpidFrom(), false, true);
    };
    uint64_t time = 0;
    if (!lw.host->FileTime(dir, fileName.c_str(), time)) return request();
    SelectionHeader temp;
    GetHeader(dir, fileName.c_str(), temp);
    uint64_t wire;
    std::memcpy(&wire, msg.bytes.data() + 0x7c, 8);
    if (temp.fileTime != wire) return request();
    std::memcpy(temp.setup.data() + setup::kAlignment, msg.bytes.data() + 0x5c, 0x20);
    if (flag) {
        if (number < 0 || size_t(number) >= transferHeaders.size()) return lw.Screens().Refuse(__LINE__);
        transferHeaders[size_t(number)] = temp;
    } else {
        if (number < 0 || size_t(number) >= headersA.size()) return lw.Screens().Refuse(__LINE__);
        headersA[size_t(number)] = temp;
    }
    if (number < 0 || size_t(number) >= selectionHeaders.size()) return lw.Screens().Refuse(__LINE__);
    selectionHeaders[size_t(number)] = temp;
}

// onPlayerDroppedMsg (expanded into handleNetMsg): the seat cleared, the edition recomputed, the transfer dropped,
// the chat told, the window redrawn.
void LobbyWindow::OnPlayerDroppedMsg(const LobbyMsg& msg) {
    LobbyPlayer* player = GetPlayer(msg.DpidFrom());
    std::string name = player ? HandlerName(*player) : std::string();
    if (player) {  // Inlined here: CNetPlayerHandler::deletePlayer GOG 0x577c90 (clear)
        player->dpid = 0;
        player->playerPos = player->townIndex = player->heroIndex = -1;
    }
    commonGameVersion = GetCommonGameVersion();
    newPlayerUpdateMan->PlayerDropped(msg.DpidFrom());
    if (player && lw.chat) lw.chat->PlayerDropMsg(lw.Screens().General(kTextPlayerLeftGame), {name}, *lw.chatHost);
    UpdateNameLists();
    DisplayChat();
    DrawWindow(false, int(0xffff0001), 0xffff);
    Update();
}

// sendPlayerPositions: CUpdatePlayerPosMsg (0x7d4: the eight human seats and the eight computer ones).
bool LobbyWindow::SendPlayerPositions(uint32_t dpidTo) {
    // GOG inlines sendPlayerPositions into its callers (onPlayerPosClick, rebuildRandomMapPlayerSetup): the message's
    // sixteen records are constructed, then the seats copied over them (rep movsd).
    // Inlined here: CNetPlayerHandlerPlayer::CNetPlayerHandlerPlayer GOG 0x57c790 (each record; PutPlayer's bytes)
    // Inlined here: CNetPlayerInfo::CNetPlayerInfo GOG 0x57f720 (each record's base; PutPlayer's bytes)
    LobbyMsg m(kRsUpdatePlayerPos, 0x7d4);
    for (size_t i = 0; i < 8; ++i) PutPlayer(m, 0x14 + kPlayerRecordSize * i, humanPlayers[i]);
    for (size_t i = 0; i < 8; ++i) PutPlayer(m, 0x3f4 + kPlayerRecordSize * i, computerPlayers[i]);
    PutNetTags(m);
    Transmit(m, dpidTo, true, true);
    return true;
}

// sendSetupInfo: CNewSetupInfoMsg (0x204: the setup, the random map flag at +0x1e0, its eight options at +0x1e4).
bool LobbyWindow::SendSetupInfo(uint32_t dpid) {
    LobbyMsg m(kRsNewSetupInfo, 0x204);
    std::memcpy(m.bytes.data() + 0x14, lobby.setup.data(), kSetupSize);
    m.Put8(0x1e0, uint8_t(randomMapSelected));
    for (size_t k = 0; k < 8; ++k) m.Put32(0x1e4 + 4 * k, randomMapOptions[k]);
    Transmit(m, dpid, false, true);
    return true;
}

// onGameHeaderInfoMsg GOG 0x58aa40: a serialized row into the list it belongs to (the generated maps' or the
// host's) and into the shown list. The read's result is not tested: a row cut short keeps what was read.
// not ported: CLogFile::log 0x404df0 (empty in retail).
bool LobbyWindow::OnGameHeaderInfoMsg(const LobbyMsg& msg) {
    // Inlined here: t_complex_net_message GOG 0x512c20 and readMessage GOG 0x512e00, CGameHeaderInfoMsg::read GOG
    // 0x577880 (ReadGameHeaderInfoMsg), ~CGameHeaderInfoMsg GOG 0x578760.
    // Inlined here: GameSelectionHeadersStruct::GameSelectionHeadersStruct GOG 0x578e00 (SelectionHeader row)
    uint8_t flag = 0;
    int32_t number = 0;
    SelectionHeader row;
    if (ReadGameHeaderInfoMsg(msg, flag, number, row) == save::kNotReproduced) return lw.Screens().Refuse(__LINE__), false;
    if (flag) {
        if (uint32_t(number) >= transferHeaders.size()) return false;
        transferHeaders[size_t(number)] = row;
    } else {
        if (uint32_t(number) >= headersA.size()) return false;
        headersA[size_t(number)] = row;
    }
    if (uint32_t(number) < selectionHeaders.size()) selectionHeaders[size_t(number)] = row;
    return true;
}

// onNewMapHeaderInfo (expanded into handleNetMsg): the begun game's header is read into a local message and
// dropped; game::setupOrigData GOG 0x4bf1a0 follows.
void LobbyWindow::OnNewMapHeaderInfo(const LobbyMsg& msg) {
    // Inlined here: t_complex_net_message GOG 0x512c20 and readMessage GOG 0x512e00, CNewMapHeaderInfoMsg::read GOG
    // 0x577a10 (save::LoadMapHeaderAt).
    screens::ScreenWorld& sw = lw.Screens();
    map::MapHeader header;
    size_t pos = 0x14;
    if (save::LoadMapHeaderAt(msg.bytes.data(), msg.bytes.size(), pos, header, 42, false) == save::kNotReproduced)
        return sw.Refuse(__LINE__);
    map::NewMapGame& g = lw.Game();
    map::OrigData d;
    map::SetupOrigData(g.map.scenario, g.heroes, d, sw.General(12), *lw.heroTables, g.rng);
    map::ApplyOrigData(d, g);
    lobby.origData = d;
    lobby.playerDisabled.fill(0);  // setupOrigData's memset(m_playerDisabled)
}

// onGameHeaderInfoEndMsg: the list received.
void LobbyWindow::OnGameHeaderInfoEndMsg() {
    receivedMaps = true;
    currentMap = currentIndex = 0;
    receivingMaps = false;
    if (chatShowing) Show(GetWidget(kWidgetChatText));
    fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
    if (!selectionHeaders.empty()) UpdateGameVars();
    DrawWindow(false, int(0xffff0001), 0xffff);
    Update();
}

// onGameTransmitInitMsg GOG 0x589b20: the host's game received and loaded (the month and week types kept), this
// seat's view, the turn timer.
bool LobbyWindow::OnGameTransmitInitMsg(const LobbyMsg& msg) {
    LobbyNetHost& n = *lw.net;
    lw.host->ProgressBar(true);
    lobby.netLocalGamePos = msg.From();
    lobby.currentPlayer = lobby.netLocalGamePos;
    UpdatePlayerPositions(false);
    if (!n.ReceiveSaveGame(msg.I32(0x14), msg.I32(0x18), msg.From(), 0, msg.U8(0x20))) {
        lw.host->UnloadProgressBar();
        DrawWindow(true, int(0xffff0001), 0xffff);
        Update();
        return false;
    }
    n.LoadReceivedGame();  // the month / week types are kept by the host around the load
    lobby.curWatchPlayer = lobby.localGamePos;
    lobby.mapVisibilityBit = 1 << lobby.localGamePos;
    lobby.playerTurn = lobby.netLocalGamePos;
    UpdateTurnDurationFromSetup();
    return true;
}

// The turn timer from the setup (updateTurnDuration, expanded): g_turnDurationMinutes[duration] minutes.
void LobbyWindow::UpdateTurnDurationFromSetup() {
    static const int kMinutes[11] = {1, 2, 4, 6, 8, 10, 15, 20, 25, 30, 0};
    const int duration = SetupI8(lobby.setup, setup::kTurnDuration);
    if (duration < 0 || duration > 10) return lw.Screens().Refuse(__LINE__);  // past the minutes table
    // Inlined here: CTurnDuration::setDuration GOG 0x557d70: m_currDuration is lobby.turnDurationMs; Game::Setup
    // (src/app/adventure.cpp) applies it with the start time cleared.
    lobby.turnDurationMs = uint32_t(kMinutes[duration] * 60000);
}

// onNewSetupInfoMsg GOG 0x589c60: the host's setup and random map options.
void LobbyWindow::OnNewSetupInfoMsg(const LobbyMsg& msg) {
    std::memcpy(lobby.setup.data(), msg.bytes.data() + 0x14, kSetupSize);
    randomMapSelected = msg.U8(0x1e0) != 0;
    for (size_t k = 0; k < 8; ++k) randomMapOptions[k] = msg.I32(0x1e4 + 4 * k);
    durationIndex = SetupI8(lobby.setup, setup::kTurnDuration);
    durationSlider->SetState(durationIndex);
    DrawWindow(false, int(0xffff0001), 0xffff);
    Update();
}

// isVersionCompatible GOG 0x589d30 (the window's m_gameVersion against a peer's version string).
bool VersionCompatible(const char* mine, const char* other) {
    if (StrCmpI(mine, "1.0") < 0) return true;
    if (StrCmpI(mine, other) == 0) return true;
    auto is = [](const char* a, const char* b) { return std::strcmp(a, b) == 0; };
    if (is(mine, "1.4") || is(mine, "3.2") || is(mine, "4.0"))
        if (is(other, "1.4") || is(other, "3.2") || is(other, "4.0")) return true;
    if (is(mine, "1.3") || is(mine, "3.1"))
        if (is(other, "1.3") || is(other, "3.1")) return true;
    return false;
}
bool LobbyWindow::IsVersionCompatible(const char* other) { return VersionCompatible(gameVersion, other); }

// onNewPlayerMsg GOG 0x589fa0: the host checks the version (CBadVersionMsg), the player is seated, the host starts
// the header transfer and places the player, the chat says who came in. not ported: CLogFile::log 0x404df0 (empty).
void LobbyWindow::OnNewPlayerMsg(const LobbyMsg& msg) {
    // Inlined here: CNetPlayerHandlerPlayer::CNetPlayerHandlerPlayer GOG 0x57c790 (the record's bytes).
    const uint32_t dpid = msg.U32(0x14);
    char name[25] = {};
    std::memcpy(name, msg.bytes.data() + 0x18, 24);
    const int32_t version = msg.I32(0x30);
    char otherVersion[21] = {};
    std::memcpy(otherVersion, msg.bytes.data() + 0x34, 20);
    if (IsHost() && !IsVersionCompatible(otherVersion)) {
        LobbyMsg reply(kRsBadVersion, 0x78);
        reply.PutStr(0x14, gameVersion, 20);
        reply.PutStr(0x28, lw.Screens().General(kTextNetworkVersionMismatch), 80);
        Transmit(reply, msg.DpidFrom(), false, true);
        return;
    }
    if (!GetPlayer(dpid)) SetNewPlayerSlot(name, dpid, version);
    if (chatShowing) TurnChatOn(true);
    if (IsHost()) {
        newPlayerUpdateMan->NewPlayer(msg.DpidFrom());
        if (inAdvancedOptions) {
            // Inlined here (Windows; Mac keeps it as assignPlayerToOpenHumanSlot): the joining player takes the first
            // seat no player holds that a human may take (in the load mode, one the save's player did not lose).
            if (LobbyPlayer* p = GetPlayer(msg.DpidFrom())) {
                const map::MapHeader& h = lw.Game().map.header;
                for (int pos = 0; pos < 8; ++pos) {
                    if (GetPlayerInPos(pos)) continue;
                    if (!h.U8(hdr::kSlots + hdr::kSlotSize * size_t(pos) + hdr::kCanBeHuman)) continue;
                    if (loadMode && lobby.playerDisabled[size_t(pos)]) continue;
                    p->playerPos = pos;
                    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                    Update();
                    break;
                }
            }
        } else {
            SetHumanSlot();
        }
        SendPlayerPositions(0);
        SendNetOptions(msg.DpidFrom(), false);
    }
    if (lw.chat) lw.chat->PlayerEnterMsg(lw.Screens().General(kTextPlayerEntersGame), {name}, *lw.chatHost);
    DisplayChat();
}

// onGameHeaderInfoInitMsg GOG 0x58a440: the host's version checked, the lists made empty for the rows to come.
bool LobbyWindow::OnGameHeaderInfoInitMsg(const LobbyMsg& msg) {
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20, SavedGameHeader::SavedGameHeader GOG 0x4bc0e0.
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (the resized rows: SelectionHeader's MapHeader).
    const char* hostVersion = "1.0";
    char version[21] = {};
    if (msg.Size() == 0x30) {
        std::memcpy(version, msg.bytes.data() + 0x1c, 20);
        hostVersion = version;
    }
    if (!IsVersionCompatible(hostVersion)) {
        LobbyMsg bad(kRsBadVersion, 0x78);
        bad.PutStr(0x14, hostVersion, 20);
        bad.PutStr(0x28, lw.Screens().General(kTextNetworkVersionMismatch), 80);
        OnBadVersionMsg(bad);
        return false;
    }
    receivedMaps = false;
    receivingMaps = true;
    const int count = msg.I32(0x14);
    loadMode = msg.U8(0x18) != 0;
    headersA.assign(size_t(count < 0 ? 0 : count), SelectionHeader());
    selectionHeaders.assign(size_t(count < 0 ? 0 : count), SelectionHeader());
    for (SelectionHeader& h : headersA) h.setup[setup::kFileInitialized] = 0;
    return true;
}

// sendChat (inlined into CSingleSelectionChatEdit::sendChat): the ping command, else the line into the chat and
// CChatMsg to everyone.
void LobbyWindow::SendChat(uint32_t dpid, const char* chat) {
    if (StrCmpI(chat, lw.Screens().General(kTextChatPingCommand)) == 0) {
        LobbyMsg m(kRsSetupPing, 0x18);
        // host: Time - GameTime::get GOG 0x4f82e0 (the ping's send time)
        m.Put32(0x14, int32_t(lw.net->Time()));
        Transmit(m, dpid, false, false);
        return;
    }
    if (lw.chat) lw.chat->AddChat(std::string(lobby.thisName) + ": " + chat, *lw.chatHost);
    DisplayChat();
    // CChatMsg: the text (127 at most) after the header, the size up to its NUL.
    LobbyMsg m(kRsChatMsg, 0x14 + 128);
    m.PutStr(0x14, chat, 127);
    const uint32_t size = uint32_t(strnlen(chat, 127) + 0x14 + 1);
    m.Put32(12, int32_t(size));
    m.bytes.resize(size);
    Transmit(m, dpid, false, true);
}

// receiveChat GOG 0x58ae10: a known player's line.
void LobbyWindow::ReceiveChat(uint32_t dpid, const char* chat, bool inPopup) {
    LobbyPlayer* player = GetPlayer(dpid);
    if (!player) return;
    if (lw.chat) lw.chat->AddChat(HandlerName(*player) + ": " + chat,
                                  *lw.chatHost);
    if (!inPopup) DisplayChat();
}

// displayChat GOG 0x58ae80.
void LobbyWindow::DisplayChat() {
    if (!lobby.remoteOn || !lw.chat || !chatWidget) return;
    lw.chat->UpdateWidget(chatWidget, false, 8, *lw.chatHost);
    chatSlider->SetResolution(lw.chat->msgCount);
    chatSlider->SetState(lw.chat->position);
    if (chatShowing) {
        chatWidget->Draw();
        chatSlider->Draw();
        DrawWindow(true, chatWidget->id, chatWidget->id);
        DrawWindow(true, chatSlider->id, chatSlider->id);
    }
}

// onRequestHeroFaceMsg (inlined): the host picks the seat's next free face and tells everyone.
void LobbyWindow::OnRequestHeroFaceMsg(const LobbyMsg& msg, bool inPopup) {
    if (!IsHost()) return;
    LobbyPlayer* player = GetPlayer(msg.DpidFrom());
    if (!player || player->playerPos == -1) return;
    GetHeroFace(msg.I32(0x14), *player);
    LobbyMsg reply(kRsRequestHeroFaceReply, 0x1c);
    reply.Put32(0x14, player->playerPos);
    reply.Put32(0x18, player->heroIndex);
    Transmit(reply, kNetBroadcastDpid, false, true);
    OnRequestHeroFaceReplyMsg(player->playerPos, player->heroIndex, inPopup);
}

// onRequestHeroFaceReplyMsg GOG 0x58b0b0.
void LobbyWindow::OnRequestHeroFaceReplyMsg(int pos, int face, bool inPopup) {
    LobbyPlayer* p = GetPlayerInPos(pos);
    // wzx_HW (0x10025550 at 0x588fae): a computer's seat too, where the host chooses its hero.
    if (!p && mod::Current().hd.computerHeroes && pos >= 0 && pos < game::kPlayerCount) p = &computerPlayers[size_t(pos)];
    if (!p) return;
    p->heroIndex = face;
    if (!inPopup) {
        DrawWindow(false, int(0xffff0001), 0xffff);
        Update();
    }
}

// onSetAGRMsg (inlined): a seat's starting bonus.
void LobbyWindow::OnSetAgrMsg(int gamePos, int agr, bool inPopup) {
    LobbyPlayer* player = GetPlayerInPos(gamePos);
    if (!player) {
        if (gamePos < 0 || gamePos > 7) return lw.Screens().Refuse(__LINE__);  // &m_computerPlayers[pos] past the array
        player = &computerPlayers[size_t(gamePos)];
    }
    player->startBonusIndex = agr;
    if (!inPopup) DrawHeroAdvancedOption(gamePos, true, -1);
}

// onSetAsHostMsg GOG 0x58b120: this machine became the host - told, announced (CNewHostMsg), the list shown again and
// sent to every other player.
void LobbyWindow::OnSetAsHostMsg() {
    if (lw.chat) lw.chat->SystemMsg(lw.Screens().General(kTextLocalPlayerIsHost), {}, *lw.chatHost);
    DisplayChat();
    LobbyMsg m(kRsNewHost, 0x18);
    m.Put32(0x14, int32_t(lobby.thisDpid));
    Transmit(m, kNetBroadcastDpid, false, true);
    SendNetOptions(kNetBroadcastDpid, false);
    scenarioOptionsStarted = false;
    inScenarioOptions = false;
    lobby.notifyNoSaved = false;
    SetupScenarioOptions(false);
    currentIndex = 0;
    durationIndex = SetupI8(lobby.setup, setup::kTurnDuration);
    SetCurrentMap(0, false);
    fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
    for (const LobbyPlayer& p : humanPlayers)
        if (p.dpid && p.dpid != lobby.thisDpid) newPlayerUpdateMan->NewPlayer(p.dpid);
    UpdateMainWindow();
    DrawWindow(true, int(0xffff0001), 0xffff);
    Update();
}

// onNewHostMsg GOG 0x58b510: another player is the host now - the lists come again from it.
void LobbyWindow::OnNewHostMsg(uint32_t dpidNewHost) {
    receivedMaps = false;
    receivingMaps = true;
    if (chatShowing)
        if (Widget* w = GetWidget(kWidgetChatText)) Hide(w);
    currentIndex = 0;
    currentMap = 0;
    sortDirection = 1;
    sortWhich = 0;
    TurnOffScenarioOptions();
    TurnOffAdvancedOptions();
    TurnChatOn(true);
    char text[0x100];
    LobbyPlayer* p = GetPlayer(dpidNewHost);
    std::snprintf(text, sizeof text, lw.Screens().General(kTextNewHost), p ? p->name : "????????????");
    if (lw.chat) lw.chat->SystemMsg(text, {}, *lw.chatHost);
    DrawWindow(false, int(0xffff0001), 0xffff);
    Update();
}

// onUpdatePlayerPosMsg GOG 0x58ba40: the host's seats (new players added), the handicaps' texts, the window.
void LobbyWindow::OnUpdatePlayerPosMsg(const LobbyMsg& msg) {
    UpdateNameLists();
    for (LobbyPlayer& p : humanPlayers) p.playerPos = -1;
    for (size_t i = 0; i < 8; ++i) {
        const LobbyPlayer rec = ReadPlayer(msg, 0x14 + kPlayerRecordSize * i);
        if (!rec.dpid) continue;
        LobbyPlayer* p = GetPlayer(rec.dpid);
        if (!p) {
            // GF-F02: a record's name with no NUL in its 24 bytes runs on into the record's version and later fields
            // (addNewPlayer's strcpy, refused there from 24 characters).
            if (!std::memchr(rec.name, 0, sizeof rec.name)) {
                lw.Screens().Refuse(__LINE__);
                return;
            }
            SetNewPlayerSlot(rec.name, rec.dpid, rec.version);
            UpdateNameLists();
            p = GetPlayer(rec.dpid);
        }
        if (p) *p = rec;
    }
    for (size_t i = 0; i < game::kPlayerCount; ++i) computerPlayers[i] = ReadPlayer(msg, 0x3f4 + kPlayerRecordSize * i);
    for (int i = 0; i < game::kPlayerCount; ++i) {
        LobbyPlayer* p = GetPlayerInPos(i);
        if (!p) p = &computerPlayers[size_t(i)];
        if (p->handicap < 0 || p->handicap > 2) {
            lw.Screens().Refuse(__LINE__);  // g_handiText[] past 2
            continue;
        }
        if (p->playerPos < 0 || p->playerPos > game::kPlayerCount - 1) {
            if (p == &computerPlayers[size_t(i)]) {
                lw.Screens().Refuse(__LINE__);  // getWidget(playerPos + 207) of a computer seat without a position
                continue;
            }
        }
        if (Widget* w = GetWidget(p->playerPos + kWidgetHandicapFirst))
            SendText(w, screens::ArrayText(lw.Screens().db->texts, kArrayHandicap, p->handicap));
    }
    if (!receivingMaps) {
        MakeHeroFilter();
        UpdateAllyEnemyFlags(false);
        DrawWindow(false, int(0xffff0001), 0xffff);
        Update();
    }
}

// sendPlayerFaces GOG 0x58bc70: every seated human's face but the first's to everyone.
void LobbyWindow::SendPlayerFaces() {
    for (size_t i = 1; i < 8; ++i) {
        const LobbyPlayer& p = humanPlayers[i];
        if (p.dpid && p.playerPos != -1) {
            LobbyMsg m(kRsRequestHeroFaceReply, 0x1c);
            m.Put32(0x14, p.playerPos);
            m.Put32(0x18, p.heroIndex);
            Transmit(m, kNetBroadcastDpid, false, true);
        }
    }
}

// updateNameLists GOG 0x58c960: the players' names in two columns of four.
void LobbyWindow::UpdateNameLists() {
    if (!nameList1 || !nameList2) return;
    std::string a, b;
    for (int i = 0; i < 4; ++i)
        if (humanPlayers[size_t(i)].dpid) a += HandlerName(humanPlayers[size_t(i)]) + "\n";
    nameList1->SetText(a.c_str());
    for (int i = 4; i < 8; ++i)
        if (humanPlayers[size_t(i)].dpid) b += HandlerName(humanPlayers[size_t(i)]) + "\n";
    nameList2->SetText(b.c_str());
}

// turnChatOn GOG 0x58ca80.
void LobbyWindow::TurnChatOn(bool update) {
    chatToggle->text = lw.Screens().General(kTextHideChat);  // textButton::setText
    Hide(GetWidget(kWidgetDescriptionLabel));
    Hide(descriptionWidget);
    Show(GetWidget(kWidgetChatBack));
    Show(GetWidget(kWidgetChatEditId));
    Show(GetWidget(kWidgetChatSliderId));
    Show(GetWidget(kWidgetChatText));
    Show(GetWidget(kWidgetChatSliderBack));
    UpdateNameLists();
    Show(nameList1);
    Show(nameList2);
    chatShowing = true;
    SetFocus(chatEdit->id);
    if (update) {
        DrawWindow(false, int(0xffff0001), 0xffff);
        Update();
    }
}

// turnChatOff GOG 0x58cbf0.
void LobbyWindow::TurnChatOff(bool update) {
    chatToggle->text = lw.Screens().General(kTextShowChat);  // textButton::setText
    Show(GetWidget(kWidgetDescriptionLabel));
    Show(descriptionWidget);
    Hide(GetWidget(kWidgetChatBack));
    Hide(GetWidget(kWidgetChatEditId));
    Hide(GetWidget(kWidgetChatSliderId));
    Hide(GetWidget(kWidgetChatText));
    Hide(GetWidget(kWidgetChatSliderBack));
    Hide(nameList1);
    Hide(nameList2);
    SetFocus(-1);
    chatShowing = false;
    if (update) {
        DrawWindow(false, int(0xffff0001), 0xffff);
        Update();
    }
}

// onBadVersionMsg GOG 0x58df50: the session left, the host's message shown (20 s).
void LobbyWindow::OnBadVersionMsg(const LobbyMsg& msg) {
    lw.net->RemoteCleanup();  // remoteCleanup GOG 0x5544b0: also the single protocol
    lobby.remoteOn = false;
    lobby.netProtocol = 0;
    // sprintf's format is the message's text (80 bytes at +0x28, strncpy'd: no NUL when the text fills them) and its
    // second argument the version (20 bytes at +0x14, the same): a version that fills its field runs on into the text;
    // a text that fills its field runs past the message's 0x78 bytes, where the original reads what follows the
    // message - onGameHeaderInfoInitMsg's local CBadVersionMsg: the window pointer that function keeps at [ebp-0x10]
    // (UI round 9: the image's '`' after the Russian genrltxt line 666, which is longer than 80 bytes); a received
    // message: the heap after its block. Unknown memory: refused. (HD+ sends a longer text in a longer message.)
    constexpr size_t kTextAt = 0x28, kMostText = 1024;
    if (msg.bytes.size() <= kTextAt || !std::memchr(msg.bytes.data() + kTextAt, 0, msg.bytes.size() - kTextAt))
        return lw.Screens().Refuse(__LINE__);
    char text[kMostText];
    std::snprintf(text, sizeof text, msg.Str(kTextAt), gameVersion, msg.Str(0x14));  // (the version: up to the text's NUL)
    screens::NormalDialogArgs a;
    a.text = text;
    a.type = 1;
    a.x = 20000;
    lw.Screens().host->NormalDialog(a);
}

// CSingleSelectionNetMsgHandler::checkHandleNet GOG 0x58e310 / handleNetMsg GOG 0x58e340: inside a popup the next
// message is peeked; the faces, towns, bonuses, chat lines and pings are handled (and taken off), the rest waits.
void LobbyWindow::CheckHandleNetInPopup() {
    // Inlined here: CRequestHeroFaceReplyMsg GOG 0x58e6c0 (LobbyMsg).
    // GOG inlines onPingResponseMsg with its receiveChat here (the ping's line into the chat):
    // covers: CChatManager::addChat GOG 0x553840 via OnPingResponseMsg -> ReceiveChat -> AddChat
    LobbyNetHost& n = *lw.net;
    LobbyMsg msg = n.GetRemoteData(false, &netWasCompressed);
    if (msg.Empty()) return;
    auto take = [&] { n.GetRemoteData(true, nullptr); };
    switch (msg.SubType()) {
    case kRsRequestHeroFace: OnRequestHeroFaceMsg(msg, true); take(); break;
    case kRsTownUpdate: UpdateTown(msg.I32(0x14), msg.I32(0x18), true); take(); break;
    case kRsSetAgr: OnSetAgrMsg(msg.I32(0x14), msg.I32(0x18), true); take(); break;
    case kRsRequestHeroFaceReply: OnRequestHeroFaceReplyMsg(msg.I32(0x14), msg.I32(0x18), true); take(); break;
    case kRsChatMsg: ReceiveChat(msg.DpidFrom(), msg.Str(0x14), true); take(); break;
    case kRsSetupPing: {
        LobbyMsg m(kRsSetupPingResponse, 0x18);
        m.Put32(0x14, msg.I32(0x14));
        Transmit(m, msg.DpidFrom(), false, true);
        take();
        break;
    }
    case kRsSetupPingResponse: OnPingResponseMsg(msg, true); take(); break;
    default: break;
    }
}

void LobbyPopupPump::CheckHandleNet(uint8_t, uint8_t*) { lobby.CheckHandleNetInPopup(); }

// The window handler's network part (CNewPlayerUpdateMan::tick, then getRemoteData(1, 0) and handleNetMsg).
bool LobbyWindow::NetPump(Message& msg) {
    if (!lw.net) return false;
    if (newPlayerUpdateMan) newPlayerUpdateMan->Tick();
    LobbyMsg m = lw.net->GetRemoteData(true, nullptr);
    if (m.Empty()) return false;
    bool cancel = false;
    const bool redraw = HandleNetMsg(m, cancel);
    if (redraw && cancel) msg.codeY = kReturnCancel;
    return redraw;
}

}  // namespace h3::ui::menu

namespace h3::ui::menu {
// sliderChatWindow GOG 0x57c7d0 (onChatWindowSlider inlined).
void LobbyWindow::ChatSliderMoved(int state, Window* parent) {
    LobbyWindow* w = static_cast<LobbyWindow*>(parent);
    if (w->lw.chat) w->lw.chat->SetPosition(state);
    w->DisplayChat();
}
}  // namespace h3::ui::menu
