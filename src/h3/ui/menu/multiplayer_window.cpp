// The multiplayer setup window (homm3-decomp multiplayerwindow.cpp; GOG addresses in multiplayer_window.h).
#include "h3/ui/menu/multiplayer_window.h"

#include <cstdio>
#include <cstring>

#include "h3/game/prefs.h"
#include "h3/game/texts.h"
#include "h3/mod/options.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {

// font::TColor.
constexpr int kPrimary = 1, kWhite = 4, kWhiteHighlight = 5;
constexpr int kReturnCancel = 0x7801, kReturnOk = 0x7802;  // DIALOG_RETURN_CANCEL / _OK
constexpr int32_t kDpErrUserCancel = int32_t(0x88770118u);   // DPERR_USERCANCEL
constexpr int32_t kDpErrInvalidPassword = int32_t(0x88770154u);  // DPERR_INVALIDPASSWORD
constexpr int kHelpMultiSelection = 3, kHelpMultiplayer = 14;  // Help.txt blocks (texts.h kHelpBlocks)

// genrltxt.txt lines (GENERAL_TEXT_*).
enum : int {
    kTextSessionName = 41, kTextUserName = 42, kTextHostAddressPrompt = 179, kTextHotSeatPrompt = 447,
    kTextModemInitError = 448, kTextModemSession = 449, kTextSerialInitError = 450, kTextSerialSession = 451,
    kTextSerialHostError = 452, kTextMyGame = 453, kTextPassword = 454, kTextNoSessionsFound = 455,
    kTextSessionConnectError = 456, kTextGameNotFound = 457, kTextInvalidPassword = 458, kTextTcpInitError = 459,
    kTextIpAddressFormat = 460, kTextIpxInitError = 461, kTextPasswordOptional = 462, kTextIpNotFound = 463
};

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }

const char* General(const MultiPlayerWorld& w, int line) { return w.menu->screens->General(line); }
const char* Help(const MultiPlayerWorld& w, int block, int entry, bool rclick) {
    return screens::HelpText(w.menu->screens->db->texts, block, entry, rclick);
}

// normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0).
void Dialog(const MultiPlayerWorld& w, const char* text) {
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = 1;
    w.menu->screens->host->NormalDialog(a);
}

void DrawString(Ui& ui, res::Font* f, const char* s, int x, int y, int w, int h, int color, uint32_t align) {
    if (!f) return;
    f->SetSignedIndex(ui.signedFontIndex);
    Bitmap16& screen = ui.Screen();
    const res::TextSurface surface = screen.Text();
    bool hung = false, notReproduced = false;
    f->DrawBoundedString(s, surface, x, y, w, h, color, align, -1, &hung, &notReproduced);
    if (hung || notReproduced) ++ui.textNotReproduced;
}

}  // namespace

MultiPlayerWindow* MultiPlayerWindow::current = nullptr;
const RegisterWindowGlobal kRegisterMultiPlayerWindow(&MultiPlayerWindow::current);

// CHeroSessions::getSessionInfo (inlined in update and onJoin): the name split at the 0xfa separator the host put
// between the session's and the player's names.
bool HeroSessions::GetSessionInfo(uint32_t index, char* sessName, char* userName, int& numPlayers, Status& status) {
    net::DPlaySession* session = Get(index);
    if (!session) return false;
    const char* name = session->sessionName;
    const char* split = std::strchr(name, '\xfa');
    size_t nameLength = std::strlen(name);
    if (split) nameLength = size_t(split - name);
    std::strncpy(sessName, name, nameLength);
    sessName[nameLength] = 0;
    if (split)
        std::strcpy(userName, &name[nameLength + 1]);
    else
        userName[0] = 0;
    numPlayers = int(session->playerCount);
    status = kOpen;
    if (session->IsJoinDisabled())
        status = kClosed;
    else if (session->IsPasswordProtected())
        status = kPassword;
    return true;
}

// ---- the edits ----

// CMPEdit::CMPEdit GOG 0x510760 (also CMPInputEdit GOG 0x511cd0 and CHotSeatEdit's, which only forward to it).
MpEdit::MpEdit(Ui& u, MultiPlayerHost& host, int x0, int y0, int w, int h, int textSize, const char* t, int id0)
    : TextEntry(u, x0, y0, w, h, textSize, t, "smalfont.fnt", kWhite, 0, nullptr, 0, id0, 0x100, 0, 7, 5),
      host_(host) {}

// CMPEdit::onKeyPress GOG 0x5107d0: Shift+Tab or keypad 8 to the previous edit, Tab, Enter or keypad 2 to the next.
int MpEdit::OnKeyPress(Message& msg) {
    if (!hasFocus) return 0;
    if ((host_.ShiftKeyState() < 0 && msg.codeX == kKeyTab) || msg.codeX == kKeyKp8) {
        OnPrevEdit();
        return 1;
    }
    if (msg.codeX == kKeyTab || (msg.codeX == kKeyEnter && EnterIsNextEdit()) || msg.codeX == kKeyKp2) {
        OnNextEdit();
        return 1;
    }
    return TextEntry::OnKeyPress(msg);
}

// CMPEdit::setFocus GOG 0x510890.
void MpEdit::SetFocus(bool state) { TextEntry::SetFocus(state); }

// CMPEdit::onNextEdit GOG 0x510850 / onPrevEdit GOG 0x510870: the linked edit takes the focus when it is active.
void MpEdit::OnNextEdit() {
    if (nextEdit && (nextEdit->status & kStActive)) parent->SetFocus(nextEdit->id);
}
void MpEdit::OnPrevEdit() {
    if (prevEdit && (prevEdit->status & kStActive)) parent->SetFocus(prevEdit->id);
}

// CMPInputEdit::onKeyPress GOG 0x50de50.
int MpInputEdit::OnKeyPress(Message& msg) {
    const int handled = MpEdit::OnKeyPress(msg);
    static_cast<MpInputDialog*>(parent)->UpdateOK();
    return handled;
}

// CHotSeatEdit::onKillFocus GOG 0x50dee0 (CHotSeatDlg::onKillFocus inlined).
void HotSeatEdit::OnKillFocus() {
    TextEntry::OnKillFocus();  // Inlined here: textEntryWidget::onKillFocus GOG 0x5bba60 (setFocus(false))
    static_cast<HotSeatDialog*>(parent)->OnEditKillFocus();
}

// HD.TE's patch 0x50e1aa: Enter is no longer the next edit here, it goes on to the dialog's okay.
bool HotSeatEdit::EnterIsNextEdit() const { return !mod::Current().hd.hotSeatNames; }

// CHotSeatEdit::onKeyPress GOG 0x50df60 (CHotSeatDlg::updateOK inlined).
int HotSeatEdit::OnKeyPress(Message& msg) {
    const int handled = MpEdit::OnKeyPress(msg);
    auto* dlg = static_cast<HotSeatDialog*>(parent);
    dlg->UpdateOK();
    dlg->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return handled;
}

MultiPlayerWindowEdit::MultiPlayerWindowEdit(Ui& u, MultiPlayerWindow& w, const char* t)
    : TextEntry(u, 19, 436, 334, 18, 21, t, "smalfont.fnt", kWhite, 0, nullptr, 0, MultiPlayerWindow::kPlayerName,
                0x100, 0, 7, 5),
      window(w) {}

// CMultiPlayerWindowEdit::onKeyPress GOG 0x50ed60: Enter does nothing; a handled key redraws the list (the enabled
// buttons follow the name).
int MultiPlayerWindowEdit::OnKeyPress(Message& msg) {
    if (CharPressed(msg) == kKeyEnter) return 0;
    const int result = TextEntry::OnKeyPress(msg);
    if (!result) return 0;
    MultiPlayerWindow::current->Update();
    return result;
}

// ---- CMPInputDlg ----

// CMPInputDlg::CMPInputDlg GOG 0x510060 (inlined in onHost, onJoin and onSearch).
MpInputDialog::MpInputDialog(MultiPlayerWorld& w, int maxChars1, int maxChars2)
    : WindowEx(w.UI(), 284, 194, 232, 212, 0x12) {
    Ui& u = ui;
    widgets.reserve(6);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, kBackground, "MuDialog.pcx", kPictureBorder));
    // Inlined here: CMPEdit::CMPEdit GOG 0x510760 (MpInputEdit's inherited constructor: MpEdit's)
    auto f1 = std::make_unique<MpInputEdit>(u, *w.host, 17, 66, 198, 23, maxChars1, "", kField1);
    auto f2 = std::make_unique<MpInputEdit>(u, *w.host, 17, 115, 198, 23, maxChars2, "", kField2);
    f1->nextEdit = f2.get();
    f2->nextEdit = f1.get();
    f1->prevEdit = f2.get();
    f2->prevEdit = f1.get();
    auto h1 = std::make_unique<TextWidget>(u, 17, 43, 198, 18, "", "smalfont.fnt", kWhite, -1, 1, 0, kTextKind);
    auto h2 = std::make_unique<TextWidget>(u, 17, 92, 198, 18, "", "smalfont.fnt", kWhite, -1, 1, 0, kTextKind);
    field1 = Own(std::move(f1));
    field2 = Own(std::move(f2));
    header1 = Own(std::move(h1));
    header2 = Own(std::move(h2));
    Own(std::make_unique<Button>(u, 26, 143, 64, 32, kOkay, "mubchck.def", 0, 1, false, 28, kButtonStyle));
    Own(std::make_unique<Button>(u, 142, 143, 64, 32, kBack, "mubcanc.def", 0, 1, false, 1, kButtonStyle));
    rollover = Own(std::make_unique<TextWidget>(u, 8, 186, 216, 18, nullptr, "smalfont.fnt", kPrimary, kRollover, 1, 32, kTextKind));
    AddWidgetsToMessageStream();
    SetFocus(field1->id);
    field1->SetAutoDraw(true);
    field2->SetAutoDraw(true);
    GetWidget(kOkay)->SetHelpText(Help(w, kHelpMultiplayer, 2, false), nullptr, false);
    GetWidget(kBack)->SetHelpText(Help(w, kHelpMultiplayer, 3, false), nullptr, false);
}

// CMPInputDlg::~CMPInputDlg GOG 0x5108a0.
MpInputDialog::~MpInputDialog() { DeleteWidgets(); }

// CMPInputDlg::disableOK (inlined in onSearch).
void MpInputDialog::DisableOK() { GetWidget(kOkay)->Enable(false); }

// CMPInputDlg::onWidgetDeselect GOG 0x5108f0 (onOK inlined: an active first field must not be empty).
int MpInputDialog::OnWidgetDeselect(int id, bool& exitFlag) {
    switch (id) {
    case kOkay:
        if (!(field1->status & kStActive) || !field1->text.empty()) {
            exitFlag = true;
            ui.wm->dialogReturn = kReturnOk;
            return 1;
        }
        break;
    case kBack:
        exitFlag = true;
        ui.wm->dialogReturn = kReturnCancel;
        return 1;
    }
    return 0;
}

// CMPInputDlg::updateOK GOG 0x510980: okay follows an active first field's text.
void MpInputDialog::UpdateOK() {
    if (field1->status & kStActive) {
        GetWidget(kOkay)->Enable(!field1->text.empty());
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
}

// ---- CHotSeatDlg ----

// CHotSeatDlg::CHotSeatDlg GOG 0x511e20 (inlined in onHotSeat).
HotSeatDialog::HotSeatDialog(MultiPlayerWorld& w, const char* firstName)
    : WindowEx(w.UI(), 218, 96, 363, 407, 0x12), world(w) {
    Ui& u = ui;
    widgets.reserve(19);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, kBackground, "muhotsea.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 0, 30, width, 150, General(w, kTextHotSeatPrompt), "bigfont.fnt", kWhite, kHeader,
                                     1, 0, kTextKind));
    int sy = 178;
    for (int i = 0; i < 8; ++i) {
        edits[size_t(i)] = Own(std::make_unique<HotSeatEdit>(u, *w.host, 277 - x, sy - y, 281, 18, 21, "", kFirstEdit + i));
        edits[size_t(i)]->SetHelpText(Help(w, kHelpMultiplayer, 1, false), Help(w, kHelpMultiplayer, 1, true), false);
        sy += 30;
    }
    for (int j = 0; j < 7; ++j) edits[size_t(j)]->nextEdit = edits[size_t(j) + 1];
    for (int j = 1; j < 8; ++j) edits[size_t(j)]->prevEdit = edits[size_t(j) - 1];
    edits[0]->prevEdit = edits[7];
    edits[7]->nextEdit = edits[0];
    Own(std::make_unique<Button>(u, 95, 338, 64, 32, kOkay, "mubchck.def", 0, 1, false, 28, kButtonStyle));
    Own(std::make_unique<Button>(u, 205, 338, 64, 32, kBack, "mubcanc.def", 0, 1, false, 1, kButtonStyle));
    rollover = Own(std::make_unique<TextWidget>(u, 10, 382, width - 20, 18, nullptr, "smalfont.fnt", kPrimary, kRollover,
                                                1, 32, kTextKind));
    AddWidgetsToMessageStream();
    edits[0]->SetText(firstName);
    SetFocus(edits[0]->id);
    for (HotSeatEdit* e : edits) e->SetAutoDraw(true);
    Widget* okay = GetWidget(kOkay);
    okay->SetHelpText(Help(w, kHelpMultiplayer, 2, false), nullptr, false);
    okay->Enable(false);
    GetWidget(kBack)->SetHelpText(Help(w, kHelpMultiplayer, 3, false), nullptr, false);
    if (mod::Current().hd.hotSeatNames) {  // HD.TE's HiHook 0x512090 (HD_SOD 0x010ba460)
        edits[1]->SetText("Player2");
        okay->Enable(true);
        mod::NoteChange("HD.TE: the hot seat's second name");
    }
}

// CHotSeatDlg::~CHotSeatDlg GOG 0x5123d0.
HotSeatDialog::~HotSeatDialog() { DeleteWidgets(); }

// CHotSeatDlg::getPlayerCount (expanded): the edits with a name.
int HotSeatDialog::PlayerCount() const {
    int players = 0;
    for (const HotSeatEdit* e : edits)
        if (!e->text.empty()) ++players;
    return players;
}

// CHotSeatDlg::updateOK (expanded): okay needs two names.
void HotSeatDialog::UpdateOK() { GetWidget(kOkay)->Enable(PlayerCount() > 1); }

// CHotSeatDlg::onKillFocus (expanded in CHotSeatEdit::onKillFocus).
void HotSeatDialog::OnEditKillFocus() {
    UpdateOK();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// CHotSeatDlg::onWidgetDeselect GOG 0x512420.
int HotSeatDialog::OnWidgetDeselect(int id, bool& exitFlag) {
    switch (id) {
    case kOkay:
        if (OnOK()) {
            exitFlag = true;
            ui.wm->dialogReturn = kReturnOk;
        }
        break;
    case kBack:
        exitFlag = true;
        ui.wm->dialogReturn = kReturnCancel;
        return 1;
    }
    return 0;
}

// CHotSeatDlg::onOK GOG 0x512470: a new CHotSeatMan (the old one is not freed) with the names in edit order.
bool HotSeatDialog::OnOK() {
    world.state->hotSeatMan = std::make_unique<HotSeatMan>();
    for (const HotSeatEdit* e : edits)
        if (!e->text.empty()) world.state->hotSeatMan->AddPlayer(e->text.c_str());
    return true;
}

// ---- TMultiPlayerWindow ----

void DeleteTempSaveGame(MultiPlayerHost& host, const char* filename) {
    if (!_strnicmp(filename, "RMT", 3)) {
        char buffer[450];
        std::snprintf(buffer, sizeof buffer, "%s%s", ".\\DATA\\", filename);
        host.RemoveFile(buffer);
    }
}

// TMultiPlayerWindow::TMultiPlayerWindow GOG 0x50e050.
MultiPlayerWindow::MultiPlayerWindow(MultiPlayerWorld& w) : WindowEx(w.UI(), 0, 0, 800, 600, 0), world(w) {
    x = 173;
    y = 55;
    width = 454;
    height = 490;
    type = 16;
    current = this;
    hostJoinScreen = 0;
    Ui& u = ui;
    const bool noCd = w.menu->state->noCdRom;
    widgets.reserve(77);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, 454, 490, 100, "mupopup.pcx", kPictureBorder));
    std::unique_ptr<Button> hot, hst;
    if (!noCd) hot = std::make_unique<Button>(u, 373, 78, 64, 48, kHotSeat, "muBhot.def", 0, 1, false, 0, kButtonStyle);
    auto b_ipx = std::make_unique<Button>(u, 373, 135, 64, 48, kIpx, "muBipx.def", 0, 1, false, 0, kButtonStyle);
    auto b_tcp = std::make_unique<Button>(u, 373, 192, 64, 48, kTcp, "muBtcp.def", 0, 1, false, 0, kButtonStyle);
    auto b_modem = std::make_unique<Button>(u, 373, 249, 64, 48, kModem, "muBmodm.def", 0, 1, false, 0, kButtonStyle);
    auto b_direct = std::make_unique<Button>(u, 373, 306, 64, 48, kDirect, "muBdrct.def", 0, 1, false, 0, kButtonStyle);
    auto b_online = std::make_unique<Button>(u, 373, 363, 64, 48, kOnline, "mubonl.def", 0, 1, false, 0, kButtonStyle);
    if (!noCd) hst = std::make_unique<Button>(u, 373, 78, 64, 48, kHost, "muBhost.def", 0, 1, false, 0, kButtonStyle);
    auto b_join = std::make_unique<Button>(u, 373, 135, 64, 48, kJoin, "muBjoin.def", 0, 1, false, 0, kButtonStyle);
    auto b_search = std::make_unique<Button>(u, 373, 192, 64, 48, kSearch, "muBsrch.def", 0, 1, false, 0, kButtonStyle);
    auto b_cancel = std::make_unique<Button>(u, 373, 424, 64, 48, kCancel, "muBcanc.def", 0, 1, false, 1, kButtonStyle);
    auto sessHeader = std::make_unique<TextWidget>(u, 216 - x, 146 - y, 127, 18, General(w, kTextSessionName),
                                                   "smalfont.fnt", kPrimary, 127, 1, 0, kTextKind);
    auto userHeader = std::make_unique<TextWidget>(u, 346 - x, 146 - y, 127, 18, General(w, kTextUserName),
                                                   "smalfont.fnt", kPrimary, 128, 1, 0, kTextKind);
    auto name = std::make_unique<MultiPlayerWindowEdit>(u, *this, w.state->config->networkDefaultName);
    if (hot) hotSeat = Own(std::move(hot));
    ipx = Own(std::move(b_ipx));
    tcp = Own(std::move(b_tcp));
    modem = Own(std::move(b_modem));
    direct = Own(std::move(b_direct));
    online = Own(std::move(b_online));
    if (hst) host = Own(std::move(hst));
    join = Own(std::move(b_join));
    search = Own(std::move(b_search));
    cancel = Own(std::move(b_cancel));
    playerName = Own(std::move(name));
    sessNameHeader = Own(std::move(sessHeader));
    userNameHeader = Own(std::move(userHeader));
    rolloverWidget = Own(std::make_unique<TextWidget>(u, 8, 465, 438, 18, nullptr, "smalfont.fnt", kPrimary, kRollover, 1,
                                                      32, kTextKind));
    gameSlider = Own(std::make_unique<Slider>(u, 337, 81, 16, 330, kGameSlider, 10, SliderGames, Slider::kBlue, 0, false));
    for (int i = 0; i < 12; ++i)
        Own(std::make_unique<TextWidget>(u, 18, 112 + i * 25, 317, 22, nullptr, "smalfont.fnt", kPrimary,
                                         kFirstSession + i, 1, 0, kTextKind));
    splash = Own(std::make_unique<BitmapBorder>(u, 16, 77, 338, 335, 129, "mumap.pcx", kPictureBorder));
    AddWidgetsToMessageStream();
    SetFocus(playerName->id);
    gameSlider->SetResolution(0);
    sessions = std::make_unique<HeroSessions>();
    sessTimer = 0;
    localIpAddress[0] = 0;
    sessionRefreshTimeout = 0;
    gameState = u.GetSprite("muGstat.def");
    inSessionList = 0;
    currentIndex = 0;
    currentGame = 0;
    for (int i = 0; i < 25; ++i)
        multiSelectionHelp_[size_t(i)] = {Help(w, kHelpMultiSelection, i, false), Help(w, kHelpMultiSelection, i, true)};
    SetHelpText(&multiSelectionHelp_[1], kOnline, kFirstSession, false);
    gameSlider->SetHelpText(multiSelectionHelp_[22].text, multiSelectionHelp_[22].rclick, false);
    cancel->SetHelpText(multiSelectionHelp_[24].text, multiSelectionHelp_[24].rclick, false);
    DeleteTempSaveGame(*w.host, w.state->config->scFile);
    smallFont_ = u.GetFont("smalfont.fnt");
    GoMainMenu();
}

// TMultiPlayerWindow::~TMultiPlayerWindow GOG 0x50ee40.
MultiPlayerWindow::~MultiPlayerWindow() {
    current = nullptr;
    ui.Dispose(gameState);
    DeleteWidgets();
    sessions->Destroy(1);
    sessions.reset();
    ui.Dispose(smallFont_);
}

// sliderGames GOG 0x50ee10.
void SliderGames(int state, Window* parent) {
    (void)parent;
    MultiPlayerWindow* w = MultiPlayerWindow::current;
    w->currentIndex = state;
    w->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    w->Update();
}

// TMultiPlayerWindow::goSessionList GOG 0x50eef0: the protocol buttons give way to host and join.
void MultiPlayerWindow::GoSessionList() {
    inSessionList = 1;
    showSplash = 0;
    Hide(splash);
    if (hotSeat) Hide(hotSeat);
    Hide(ipx);
    Hide(tcp);
    Hide(modem);
    Hide(direct);
    if (host) Show(host);
    Show(join);
    Hide(search);
    Hide(online);
    Show(userNameHeader);
    Show(sessNameHeader);
}

// TMultiPlayerWindow::goMainMenu GOG 0x50efc0: the protocol buttons and the splash back, the sessions dropped.
void MultiPlayerWindow::GoMainMenu() {
    inSessionList = 0;
    showSplash = 1;
    sessTimer = 0;
    hostJoinScreen = 0;
    Show(splash);
    if (hotSeat) Show(hotSeat);
    Show(ipx);
    Show(tcp);
    Show(modem);
    Show(direct);
    if (host) Hide(host);
    Hide(join);
    Hide(search);
    Show(online);
    Hide(userNameHeader);
    Hide(sessNameHeader);
    if (Widget* ip = GetWidget(kIpAddress)) Hide(ip);
    sessions->Destroy(1);
}

// TMultiPlayerWindow::update GOG 0x50f0f0: the buttons enabled by the player's name, the session list drawn (up to
// twelve rows from currentIndex; the selected one highlighted), the window's rectangle updated. A row past the
// sessions (currentIndex past the end) ends the drawing without the update, as in the original.
void MultiPlayerWindow::Update() {
    char userBuf[256], nameBuf[256], countBuf[100];
    const int wx = x, wy = y;
    int numPlayers = 0;
    HeroSessions::Status sessStatus = HeroSessions::kOpen;
    uint32_t count = sessions->GetCount();
    int shown = 0;
    const bool haveName = !playerName->text.empty();
    bool anySelected = false;
    if (!showSplash) {
        if (count > 0) {
            DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
            if (count >= 12) count = 12;
            for (int row = 0; row < int(count); ++row) {
                if (!sessions->GetSessionInfo(uint32_t(row + currentIndex), nameBuf, userBuf, numPlayers, sessStatus)) return;
                const bool isSelected = currentGame == row + currentIndex;
                if (sessStatus != HeroSessions::kClosed) {
                    if (isSelected) anySelected = true;
                    ++shown;
                }
                const int rowY = wy + 0x70 + row * 0x19;
                if (gameState)
                    SpriteDraw(*gameState, ui.blend, 0, int(sessStatus), 0, 0, int(gameState->width), int(gameState->height),
                               ui.Screen(), wx + 0x12, rowY, false, true);
                const int color = isSelected ? kWhiteHighlight : kPrimary;
                DrawString(ui, smallFont_, nameBuf, wx + 0x2b, rowY, 0x80, 0x16, color, 5);
                DrawString(ui, smallFont_, userBuf, wx + 0xad, rowY, 0x80, 0x16, color, 5);
                std::snprintf(countBuf, sizeof countBuf, "%d", numPlayers);
                DrawString(ui, smallFont_, countBuf, wx + 0x130, rowY, 0x1e, 0x16, color, 5);
            }
            join->Enable(shown > 0 && haveName && anySelected);
            if (host) {
                host->Enable(haveName);
                host->Draw();
            }
            join->Draw();
        } else {
            join->Enable(hostJoinScreen ? haveName : false);
            if (host) host->Enable(haveName);
            DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        }
    } else {
        if (hostJoinScreen) {
            if (host) host->Enable(haveName);
            join->Enable(haveName);
        } else {
            if (hotSeat) hotSeat->Enable(haveName);
            ipx->Enable(haveName);
            tcp->Enable(haveName);
            modem->Enable(haveName);
            direct->Enable(haveName);
        }
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    }
    ui.wm->UpdateScreen(x, y, width, height);
}

// TMultiPlayerWindow::refreshSessions (inlined in onTCP's tail and the window handler): the sessions enumerated again
// (DPENUMSESSIONS_AVAILABLE | ASYNC | PASSWORDREQUIRED: 0x52), the slider's range and the list.
void MultiPlayerWindow::RefreshSessions() {
    sessions->Destroy(1);
    net::DPlayHeroes* dp = host_().DPlay();
    if (!dp) {
        world.menu->screens->Refuse(__LINE__);  // the original calls through the null g_dPlay
        return;
    }
    dp->EnumSessions(sessions.get(), sessionRefreshTimeout, 0x52);
    sessTimer = ui.Time();
    gameSlider->UpdateResolution(int(sessions->GetCount()) - 12);
    Update();
}

// TMultiPlayerWindow::windowHandler GOG 0x50f940: the sound poll, the timed session refresh (checkSessions; the
// elapsed time compared unsigned), then CHeroWindowEx's handler.
int MultiPlayerWindow::WindowHandler(Message& msg) {
    host_().PollSound();
    // host: Time - GameTime::get GOG 0x4f82e0 (ui.Time: the session timer's elapsed time and restart)
    if (sessTimer && uint32_t(ui.ElapsedSince(sessTimer)) > sessionRefreshTimeout) {
        RefreshSessions();
        sessTimer = ui.Time();
    }
    return WindowEx::WindowHandler(msg);
}

// TMultiPlayerWindow::joinSession GOG 0x50fa10: the session joined, this player created (its data: the game's edition).
bool MultiPlayerWindow::JoinSession(net::DPlaySession* session, const char* password) {
    net::DPlayHeroes* dp = host_().DPlay();
    if (!dp->JoinSession(&session->guidInstance, const_cast<char*>(password))) return false;
    int32_t version = st_().videoGameState;
    char* name = st_().config->networkDefaultName;
    st_().thisNetPlayerInfo.dpid = dp->CreatePlayer(name, &version, sizeof version, nullptr);
    std::strcpy(st_().thisNetPlayerInfo.name, name);
    st_().thisNetPlayerInfo.version = version;
    if (dp->LastError()) return false;
    sessTimer = 0;
    return true;
}

// TMultiPlayerWindow::hostSession GOG 0x50fab0: "<session>\xfa<player>", migrate host (4) with keep alive (0x40),
// except TCP/IP also 0x2000 (DPSESSION_DIRECTPLAYPROTOCOL), eight players; this player created; on TCP/IP the local
// address read back.
bool MultiPlayerWindow::HostSession(const char* sessName, const char* password) {
    char fullName[256];
    std::snprintf(fullName, sizeof fullName, "%s%c%s", sessName, 0xfa, st_().config->networkDefaultName);
    uint32_t flags = 4;
    if (st_().sessionKeepAlive) flags |= 0x40;
    if (st_().mpNetProtocol != kMpTcp) flags |= 0x2000;
    net::DPlayHeroes* dp = host_().DPlay();
    if (!dp->HostSession(fullName, flags, 8, const_cast<char*>(password))) return false;
    int32_t version = st_().videoGameState;
    char* name = st_().config->networkDefaultName;
    st_().thisNetPlayerInfo.dpid = dp->CreatePlayer(name, &version, sizeof version, nullptr);
    if (!st_().thisNetPlayerInfo.dpid) return false;
    std::strcpy(st_().thisNetPlayerInfo.name, name);
    st_().thisNetPlayerInfo.version = version;
    if (st_().mpNetProtocol == kMpTcp) dp->GetIpAddress(st_().thisNetPlayerInfo.dpid, localIpAddress);
    return true;
}

// TMultiPlayerWindow::initRemote GOG 0x50fbc0: the protocol, remote.cpp's initRemote with the player's name and the
// connection; the refresh time from the caps' timeout (TCP/IP: one second).
bool MultiPlayerWindow::InitRemote(int32_t netGameType, const char* extra, void* comportInfo) {
    st_().mpNetProtocol = netGameType;
    // The host's (remote.cpp's game side): initRemote GOG 0x554410, initConnection GOG 0x5556e0.
    if (!host_().InitRemote(netGameType, playerName->text.c_str())) return false;
    if (!host_().InitConnection(extra, comportInfo)) return false;
    net::DpCaps caps;
    host_().DPlay()->GetCaps(&caps, 1);
    sessionRefreshTimeout = caps.timeout + 100;
    if (st_().mpNetProtocol == kMpTcp) sessionRefreshTimeout = 1000;
    return true;
}

// TMultiPlayerWindow::onDirectHost GOG 0x50fc50.
bool MultiPlayerWindow::OnDirectHost() {
    if (!InitRemote(kMpSerial, nullptr, nullptr)) {
        Dialog(world, General(world, kTextSerialInitError));
        return false;
    }
    st_().mpExtendedType = 1;
    st_().mpBaseType = 1;
    host_().SetCursorShown(true);
    if (!HostSession(General(world, kTextSerialSession), nullptr)) {
        host_().SetCursorShown(false);
        if (host_().DPlay()->LastError() != kDpErrUserCancel) Dialog(world, General(world, kTextSerialHostError));
        ui.wm->dialogReturn = kReturnCancel;
        host_().RemoteCleanup();
        return false;
    }
    host_().SetCursorShown(false);
    return true;
}

// TMultiPlayerWindow::onHost GOG 0x50fda0 (onModemHost inlined): modem and serial host at once; IPX and TCP/IP ask
// for the session's name and password first.
bool MultiPlayerWindow::OnHost() {
    if (st_().mpNetProtocol == kMpModem) {
        // Inlined here: TMultiPlayerWindow::onModemHost (DC 0x100ed0).
        if (!InitRemote(st_().mpNetProtocol, nullptr, nullptr)) {
            Dialog(world, General(world, kTextModemInitError));
            return false;
        }
        st_().mpExtendedType = 1;
        st_().mpBaseType = 1;
        host_().SetCursorShown(true);
        if (!HostSession(General(world, kTextModemSession), nullptr)) {
            host_().SetCursorShown(false);
            ui.wm->dialogReturn = kReturnCancel;
            host_().RemoteCleanup();
            return false;
        }
        host_().SetCursorShown(false);
        return true;
    }
    if (st_().mpNetProtocol == kMpSerial) return OnDirectHost();
    st_().mpExtendedType = 1;
    st_().mpBaseType = 1;
    std::strcpy(st_().config->networkDefaultName, playerName->text.c_str());
    MpInputDialog dlg(world, 20, 20);
    dlg.field1->SetText(General(world, kTextMyGame));
    dlg.header1->SetText(Help(world, kHelpMultiplayer, 6, false));
    dlg.header2->SetText(General(world, kTextPassword));
    dlg.field1->SetHelpText(Help(world, kHelpMultiplayer, 4, false), nullptr, false);
    dlg.field2->SetHelpText(Help(world, kHelpMultiplayer, 5, false), nullptr, false);
    dlg.DoModal(false);
    if (ui.wm->dialogReturn == kReturnCancel) return false;
    const char* password = dlg.field2->text.c_str();
    if (!std::strlen(password)) password = nullptr;
    return HostSession(dlg.field1->text.c_str(), password);
}

// TMultiPlayerWindow::onModemJoin GOG 0x510a10: up to three enumerations (the first one followed by a screen update),
// the first session joined after a second.
bool MultiPlayerWindow::OnModemJoin() {
    if (!InitRemote(kMpModem, nullptr, nullptr)) {
        if (host_().DPlay() && host_().DPlay()->LastError() != kDpErrUserCancel)
            Dialog(world, General(world, kTextModemInitError));
        else if (!host_().DPlay())
            world.menu->screens->Refuse(__LINE__);  // the original reads the null g_dPlay's error
        return false;
    }
    net::DPlayHeroes* dp = host_().DPlay();
    host_().SetCursorShown(true);
    sessions->Destroy(1);
    for (int retry = 0; retry < 3; ++retry) {
        dp->EnumSessions(sessions.get(), 0, 0x42);
        if (dp->LastError() == kDpErrUserCancel) break;
        if (!retry) ui.wm->UpdateScreen(0, 0, 800, 600);
        if (sessions->GetCount() > 0) break;
    }
    if (!sessions->GetCount()) {
        host_().SetCursorShown(false);
        if (dp->LastError() != kDpErrUserCancel) Dialog(world, General(world, kTextNoSessionsFound));
        return false;
    }
    host_().SetCursorShown(false);
    net::DPlaySession* session = sessions->Get(0);
    host_().SleepMs(1000);
    if (!JoinSession(session, nullptr)) {
        if (dp->LastError() != kDpErrUserCancel) Dialog(world, General(world, kTextSessionConnectError));
        return false;
    }
    return true;
}

// TMultiPlayerWindow::onDirectJoin GOG 0x510cb0: two enumerations half a second apart; without a session the serial
// connection is dropped (the protocol kept).
bool MultiPlayerWindow::OnDirectJoin() {
    if (!InitRemote(kMpSerial, nullptr, nullptr)) {
        Dialog(world, General(world, kTextSerialInitError));
        return false;
    }
    net::DPlayHeroes* dp = host_().DPlay();
    sessions->Destroy(1);
    host_().SetCursorShown(true);
    for (int retry = 0; retry < 2; ++retry) {
        const bool enumFailed = !dp->EnumSessions(sessions.get(), sessionRefreshTimeout, 0x42);
        if (dp->LastError() == kDpErrUserCancel) break;
        if (enumFailed) break;
        if (!retry) ui.wm->UpdateScreen(0, 0, 800, 600);
        if (sessions->GetCount() > 0) break;
        if (!retry) host_().SleepMs(500);
    }
    if (!sessions->GetCount()) {
        host_().SetCursorShown(false);
        Dialog(world, General(world, kTextGameNotFound));
        host_().RemoteCleanup();
        st_().mpNetProtocol = kMpSerial;
        return false;
    }
    host_().SetCursorShown(false);
    if (!JoinSession(sessions->Get(0), nullptr)) {
        Dialog(world, General(world, kTextSessionConnectError));
        return false;
    }
    return true;
}

// TMultiPlayerWindow::onJoin GOG 0x510f40: modem and serial join at once; otherwise the selected session, its
// password asked when it has one.
bool MultiPlayerWindow::OnJoin() {
    if (st_().mpNetProtocol == kMpModem) return OnModemJoin();
    if (st_().mpNetProtocol == kMpSerial) return OnDirectJoin();
    ui.wm->dialogReturn = kReturnOk;
    st_().mpExtendedType = 2;
    st_().mpBaseType = 1;
    st_().waitForRemoteReceive = 1;
    std::strcpy(st_().config->networkDefaultName, playerName->text.c_str());
    char userName[256], sessName[256];
    int numPlayers;
    HeroSessions::Status sessStatus;
    if (!sessions->GetSessionInfo(uint32_t(currentGame), sessName, userName, numPlayers, sessStatus)) return false;
    net::DPlaySession* session = sessions->Get(uint32_t(currentGame));
    if (!session) return false;
    const char* password = nullptr;
    MpInputDialog dlg(world, 20, 20);
    if (session->IsPasswordProtected()) {
        dlg.header1->SetText(Help(world, kHelpMultiplayer, 6, false));
        dlg.header2->SetText(General(world, kTextPassword));
        dlg.field1->Enable(false);
        dlg.field1->SetText(sessName);
        dlg.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        dlg.SetFocus(dlg.field2->id);
        dlg.field1->SetHelpText(Help(world, kHelpMultiplayer, 6, false), nullptr, false);
        dlg.field2->SetHelpText(Help(world, kHelpMultiplayer, 5, false), nullptr, false);
        dlg.DoModal(false);
        if (ui.wm->dialogReturn == kReturnCancel) return false;
        password = dlg.field2->text.c_str();
    }
    if (JoinSession(session, password)) return true;
    const char* errorText = General(world, kTextSessionConnectError);
    if (host_().DPlay()->LastError() == kDpErrInvalidPassword) errorText = General(world, kTextInvalidPassword);
    Dialog(world, errorText);
    return false;
}

// getIPAddress GOG 0x5112e0. Each Winsock call is the host's (WSOCK32 by ordinal):
// not ported here (the host's): WSAStartup GOG 0x60353e, socket GOG 0x603538, bind GOG 0x603526
// not ported here (the host's): ioctlsocket GOG 0x603520, gethostname GOG 0x60351a, gethostbyname GOG 0x603514
// not ported here (the host's): inet_ntoa GOG 0x60350e, closesocket GOG 0x603508
// Inlined here (constants): htons GOG 0x603532 (port 2000), htonl GOG 0x60352c (INADDR_ANY)
std::optional<bool> GetIpAddress(MultiPlayerHost& host, char* ipAddress) {
    if (host.WsaStartup(0x101)) return false;
    const int s = host.Socket(2, 2, 0);  // AF_INET, SOCK_DGRAM
    if (s == -1) return false;
    uint8_t address[16] = {};
    address[0] = 2;     // sin_family AF_INET
    address[2] = 0x07;  // sin_port htons(2000)
    address[3] = 0xd0;
    if (host.Bind(s, address, 16) == -1) return false;
    if (host.IoctlSocketNonBlocking(s) == -1) return false;
    char hostName[256];
    if (host.GetHostName(hostName, 255) == -1) return false;
    uint8_t in[4];
    if (!host.HostAddress(hostName, in)) return std::nullopt;
    std::strcpy(ipAddress, host.InetNtoa(in));
    host.CloseSocket(s);
    return true;
}

// TMultiPlayerWindow::onTCP GOG 0x5113f0: the connection, host / join / search shown, the local address in a big
// header (once), the sessions listed.
bool MultiPlayerWindow::OnTcp() {
    if (!InitRemote(kMpTcp, nullptr, nullptr)) {
        Dialog(world, General(world, kTextTcpInitError));
        return false;
    }
    if (host) Show(host);
    Show(join);
    Show(search);
    search->Enable(true);
    join->Enable(false);
    char ipAddress[80];
    const std::optional<bool> got = GetIpAddress(host_(), ipAddress);
    if (!got) {
        world.menu->screens->Refuse(__LINE__);
        return true;
    }
    if (*got && !GetWidget(kIpAddress)) {
        TextWidget* ip = Own(std::make_unique<TextWidget>(ui, 0, 16, width, 50, nullptr, "bigfont.fnt", kPrimary,
                                                          kIpAddress, 1, 0, kTextKind));
        AddWidget(ip, -1);
        char addressText[256];
        std::snprintf(addressText, sizeof addressText, General(world, kTextIpAddressFormat), ipAddress);
        ip->SetText(addressText);
    }
    // Inlined here: TMultiPlayerWindow::refreshSessions (DC 0x100c44).
    // host: Time - GameTime::get GOG 0x4f82e0 (ui.Time: the session timer)
    sessions->Destroy(1);
    host_().DPlay()->EnumSessions(sessions.get(), sessionRefreshTimeout, 0x52);
    sessTimer = ui.Time();
    gameSlider->UpdateResolution(int(sessions->GetCount()) - 12);
    Update();
    return true;
}

// TMultiPlayerWindow::onSearch GOG 0x511660: the host's address and an optional password asked, the connection made
// again to that address, one five-second enumeration and its first session joined; a failure reconnects to the
// broadcast address. (The password the dialog asks for is never used.)
bool MultiPlayerWindow::OnSearch() {
    // Inlined here: heroWindow::deleteWidgets GOG 0x5ff510 (one exit's inlined ~CMPInputDlg, GOG 0x511b1f: MpInputDialog's destructor)
    // Inlined here: CMPInputEdit::CMPInputEdit GOG 0x511cd0 (the edits: MpInputEdit's inherited MpEdit constructor)
    // Inlined here: CMPInputDlg::~CMPInputDlg GOG 0x5108a0 (dlg's destructor at the scope's end)
    MpInputDialog dlg(world, 20, 20);
    dlg.header1->SetText(General(world, kTextHostAddressPrompt));
    dlg.header2->SetText(General(world, kTextPasswordOptional));
    dlg.field1->SetHelpText(Help(world, kHelpMultiplayer, 7, false), nullptr, false);
    dlg.field2->SetHelpText(Help(world, kHelpMultiplayer, 5, false), nullptr, false);
    dlg.DisableOK();
    dlg.DoModal(false);
    if (ui.wm->dialogReturn == kReturnCancel) return false;
    host_().RemoteCleanup();
    if (!InitRemote(kMpTcp, dlg.field1->text.c_str(), nullptr)) {
        Dialog(world, General(world, kTextTcpInitError));
        return false;
    }
    HourGlass hourGlass;
    StartHourGlass(hourGlass, true, host_().MouseThread(), host_().MouseThreadPrimitives());
    bool result = true;
    net::DPlayHeroes* dp = host_().DPlay();
    sessions->Destroy(1);
    dp->EnumSessions(sessions.get(), 5000, 0x42);
    if (!sessions->GetCount()) {
        Dialog(world, General(world, kTextIpNotFound));
        host_().RemoteCleanup();
        InitRemote(kMpTcp, nullptr, nullptr);
        result = false;
    } else if (!JoinSession(sessions->Get(0), nullptr)) {
        char errorText[256];
        const int32_t lastError = host_().DPlay()->LastError();
        Dialog(world, General(world, kTextSessionConnectError));
        host_().DPlay()->GetErrorDesc(lastError, errorText);
        Dialog(world, errorText);
        host_().RemoteCleanup();
        InitRemote(kMpTcp, nullptr, nullptr);
        result = false;
    }
    StopHourGlass(hourGlass, host_().MouseThread(), host_().MouseThreadPrimitives());
    return result;
}

// TMultiPlayerWindow::onHotSeat GOG 0x511d40: the hot seat's names; okay makes the protocol the hot seat.
bool MultiPlayerWindow::OnHotSeat() {
    {
        HotSeatDialog dlg(world, playerName->text.c_str());
        dlg.DoModal(false);
    }
    if (ui.wm->dialogReturn == kReturnCancel) return false;
    st_().mpNetProtocol = kMpHotSeat;
    return true;
}

// TMultiPlayerWindow::onWidgetDeselect GOG 0x50f4e0 (onIPX, onModem and onDirect inlined).
int MultiPlayerWindow::OnWidgetDeselect(int id, bool& exitFlag) {
    auto cancelDialog = [&] {
        exitFlag = true;
        ui.wm->dialogReturn = kReturnCancel;
    };
    auto backToMenu = [&] {
        host_().RemoteCleanup();
        GoMainMenu();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    };
    switch (id) {
    case kCancel:
        if (inSessionList) {
            backToMenu();
        } else {
            cancelDialog();
            host_().RemoteCleanup();
        }
        break;
    case kIpx: {
        GoSessionList();
        // Inlined here: TMultiPlayerWindow::onIPX (DC 0x1018ec).
        st_().mpNetProtocol = kMpIpx;
        // The host's (remote.cpp's game side): initRemote GOG 0x554410, initConnection GOG 0x5556e0.
        bool ok = host_().InitRemote(kMpIpx, playerName->text.c_str()) && host_().InitConnection(nullptr, nullptr);
        if (ok) {
            net::DpCaps caps;
            host_().DPlay()->GetCaps(&caps, 1);
            sessionRefreshTimeout = caps.timeout + 100;
            if (st_().mpNetProtocol == kMpTcp) sessionRefreshTimeout = 1000;
            if (host) Show(host);
            Show(join);
            join->Enable(false);
            // host: Time - GameTime::get GOG 0x4f82e0 (RefreshSessions' ui.Time: the session timer)
            RefreshSessions();
        } else {
            Dialog(world, General(world, kTextIpxInitError));
            cancelDialog();
            host_().RemoteCleanup();
        }
        break;
    }
    case kTcp:
        GoSessionList();
        if (!OnTcp()) {
            host_().RemoteCleanup();
            cancelDialog();
        }
        break;
    case kModem:
    case kDirect:
        GoSessionList();
        // Inlined here: TMultiPlayerWindow::onModem (DC 0x101c4c) / onDirect (DC 0x101ca4); both always succeed.
        st_().mpNetProtocol = id == kModem ? kMpModem : kMpSerial;
        hostJoinScreen = 1;
        Show(splash);
        if (host) Show(host);
        Show(join);
        join->Enable(true);
        Update();
        break;
    case kOnline:
        host_().ChDir("online");
        host_().ShellOpen("open", "autorun.exe");
        host_().ShutDown();
        break;
    case kHost:
        if (!OnHost()) {
            if (ui.wm->dialogReturn != kReturnCancel) {
                ui.wm->dialogReturn = kReturnCancel;
                host_().RemoteCleanup();
                exitFlag = true;
            } else if (hostJoinScreen) {
                backToMenu();
            }
        } else {
            exitFlag = true;
        }
        break;
    case kJoin:
        if (OnJoin())
            exitFlag = true;
        else if (hostJoinScreen)
            backToMenu();
        break;
    case kSearch:
        if (OnSearch()) exitFlag = true;
        break;
    case kHotSeat:
        if (OnHotSeat()) exitFlag = true;
        break;
    default:
        if (id >= kFirstSession && id <= kLastSession) {
            const int game = currentIndex + id - kFirstSession;
            if (uint32_t(game) < sessions->GetCount()) {
                currentGame = game;
                Update();
            }
        }
        break;
    }
    return 1;
}

bool DoMultiPlayerWindow(MultiPlayerWorld& world) {
    {
        MultiPlayerWindow window(world);
        window.DoModal(false);
    }
    return world.UI().wm->dialogReturn != kReturnCancel;
}

}  // namespace h3::ui::menu
