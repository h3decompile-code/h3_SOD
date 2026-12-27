#include "h3/ui/net_dialogs.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "h3/mod/hdplus.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
// genrltxt.txt lines.
constexpr int kTextSendingGame = 99, kTextReceivingGame = 100, kTextWaitForReadyPlayers = 328,
              kTextWaitForLevelSelection = 472, kTextWaitForRemoteBattle = 473;
constexpr int kDevil = 0x36, kArchDevil = 0x37;
constexpr int kTransferVideo = 0x3f;

// Inlined here: sRand GOG 0x50c5f0 (g_randomSeed and srand); sRandom is Random::Range.
void SRand(NetDialogWorld& w, uint32_t seed) {
    if (w.randomSeed) *w.randomSeed = int32_t(seed);
    w.rng->Seed(seed);
}
// A random creature for the wait's animation: 0..111, never a devil or an arch devil.
int WaitCreature(NetDialogWorld& w, bool skipDevils) {
    // rng: GOG 0x55504b 0x556bbf 0x5570a3
    int creature = w.rng->Range(0, 111);
    // rng: GOG 0x55504b (the same CALL, looped)
    while (skipDevils && (creature == kArchDevil || creature == kDevil)) creature = w.rng->Range(0, 111);
    return creature;
}
const char* CreatureSprite(const NetDialogWorld& w, int creature) {
    return (*w.creatureSprites)[size_t(creature)].c_str();
}
// VC6's printf "%0.0f": the value rounded half away from zero (its decimal conversion rounds the digit string; the
// exact binary value decides here, which agrees for the transfer's 0..100).
std::string RoundedPercent(double v) {
    if (!(v == v)) return "-1.#IND";
    const bool negative = v < 0;
    double a = negative ? -v : v;
    double whole = std::floor(a);
    if (a - whole >= 0.5) whole += 1.0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s%.0f", negative && whole != 0 ? "-" : "", whole);
    return buf;
}
}  // namespace

// ---- CAnimatedDlg ----

// CAnimatedDlg::CAnimatedDlg GOG 0x554a50: CTextDialog(0x12) (CTextDialog::CTextDialog GOG 0x4907e0: TextDialog).
AnimatedDialog::AnimatedDialog(Ui& u, NetDialogWorld& w) : TextDialog(u, 0x12), world(w) {}

// CAnimatedDlg::~CAnimatedDlg GOG 0x554ab0: the sprite released; then the bases' (TDialogBox::~TDialogBox GOG 0x48fe90:
// DialogBox's destructor).
AnimatedDialog::~AnimatedDialog() {
    if (sprite) ui.Dispose(sprite);
}

// CAnimatedDlg::setup GOG 0x554b10.
bool AnimatedDialog::SetupAnimated(const char* text, res::Font* font, const char* name, int sequence) {
    spriteName = name ? name : "";
    seq = sequence;
    return TextDialog::Setup(text, font);
}

// CAnimatedDlg::calcSpriteDimensions GOG 0x554b30: the sequence's frames' union relative to the first frame.
void AnimatedDialog::CalcSpriteDimensions(const res::Def& s, int& maxWidth, int& maxHeight, int& minY) const {
    minY = 999;
    int minX = 999, w = 0, h = 0;
    const int frames = SpriteFrames(s, seq);
    const res::DefFrame* first = SpriteFrame(s, seq, 0);
    const int baseX = first->left, baseY = first->top;
    for (int i = 0; i < frames; ++i) {
        const res::DefFrame* f = SpriteFrame(s, seq, i);
        const int fx = f->left - baseX, fy = f->top - baseY;
        if (fx < minX) minX = fx;
        if (fy < minY) minY = fy;
        if (fx + f->frameW > w) w = fx + f->frameW;
        if (fy + f->frameH > h) h = fy + f->frameH;
    }
    maxWidth = w - minX;
    maxHeight = h - minY;
}

// CAnimatedDlg::calcDimensions GOG 0x554c30: the text's box, widened for the animation (+40) when it is wider, then
// 20 below the text, the animation, 20 more; centred on the screen.
void AnimatedDialog::CalcDims(const char* text, res::Font& font, int& wx, int& wy, int& ww, int& wh) {
    CalcDimensions(text, font, wx, wy, ww, wh);
    sprite = ui.GetSprite(spriteName.c_str());
    int spriteW = 0, spriteH = 0, minY = 0;
    CalcSpriteDimensions(*sprite, spriteW, spriteH, minY);
    if (spriteW > ww) {
        ww = spriteW + 40;
        wx = Layout().CentredX(ww);
    }
    wh += 20;
    spriteX = (ww - spriteW) / 2;
    spriteY = wh - minY;
    wh = spriteY + spriteH + 20;
    wx = Layout().CentredX(ww);
    wy = Layout().CentredY(wh);
}

// CAnimatedDlg::drawSprite GOG 0x554cf0.
void AnimatedDialog::DrawSprite() {
    const res::DefFrame* f = SpriteFrame(*sprite, seq, spriteFrame);
    const res::DefFrame* f0 = SpriteFrame(*sprite, seq, 0);
    const int dx = x + spriteX + f->left - f0->left;
    const int dy = y + spriteY + f->top - f0->top;
    SpriteDrawCreature(*sprite, ui.blend, seq, spriteFrame, f->left, f->top, f->frameW, f->frameH, ui.Screen(), dx, dy,
                       false, 0);
}

// CAnimatedDlg::handleMessage GOG 0x554d90: tickAnimation inlined. HD+ patches tickAnimation alone (0x55521b), not this
// copy of its test (0x55519b): the lobby's wait for the host (HostWaitDialog) keeps the comparison with a sign.
int AnimatedDialog::HandleMessage(Message& msg) {
    (void)msg;
    const uint32_t now = ui.Time();
    if (!(ui.ElapsedSince(lastTick) < kFrameMs)) NextFrame(now);
    return 0;
}

// CAnimatedDlg::tickAnimation GOG 0x554e10: every 200 ms the next frame, the window redrawn and shown.
void AnimatedDialog::TickAnimation() {
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time: the app's clock)
    const uint32_t now = ui.Time();
    if (!mod::WaitsStill(uint32_t(ui.ElapsedSince(lastTick)), kFrameMs)) NextFrame(now);
}
void AnimatedDialog::NextFrame(uint32_t now) {
    spriteFrame = (spriteFrame + 1) % SpriteFrames(*sprite, seq);
    lastTick = now;
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    ui.wm->UpdateScreen(x, y, width, height);
}

// CAnimatedDlg::drawWindow GOG 0x554e90: the frame pieces get the local player's colours once (game::getLocalPlayer is
// never null: getLocalPlayerGamePos falls back to 0); heroWindow::drawWindow twice, then the animation.
void AnimatedDialog::DrawWindow(bool update, int lowId, int highId) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (&m_players[pos], never null).
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, which the host fills from it).
    if (!palUpdated) {
        for (int id = beginId; id <= endId; ++id)
            BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, id, world.localPlayer);
        palUpdated = 1;
    }
    TextDialog::DrawWindow(update, lowId, highId);
    TextDialog::DrawWindow(update, lowId, highId);
    DrawSprite();
}

// ---- The waits ----

WaitForReadyPlayersDialog::WaitForReadyPlayersDialog(Ui& u, NetDialogWorld& w) : AnimatedDialog(u, w) {
    if (w.net) net::InitWaitForReadyPlayers(*w.net, state);
}

// CWaitForReadyPlayersDlg::wait (inlined into waitForReadyToPlayMsg): the animation of a random creature, modally;
// the host tells everyone that all are ready (CAllReadyToPlayMsg to all).
// not ported (the host's): CDPlayHeroes::transmitRemoteData GOG 0x553220 (the guarded wrapper inlined: the host's
// Transmit)
void WaitForReadyPlayersDialog::Wait() {
    state.startTime = ui.Time();
    // rng: GOG 0x55503f (CWaitForReadyPlayersDlg::wait inlined in waitForReadyToPlayMsg)
    SRand(world, state.startTime);
    const int creature = WaitCreature(world, true);
    SetupAnimated(world.general(kTextWaitForReadyPlayers), world.mediumFont, CreatureSprite(world, creature), 0);
    DoModal(false);
    if (world.netHost && world.netHost->IsHost()) {
        const net::NetMsg msg(net::kRsAllReadyToPlay, sizeof(net::NetMsg));
        world.netHost->Transmit(&msg, 127, false, true);
    }
}

int WaitForReadyPlayersDialog::NetStep() {
    return world.net ? net::WaitForReadyPlayersHandle(*world.net, *world.netHost, state) : 0;
}

// CWaitForReadyPlayersDlg::handleMessage GOG 0x555190: the tick, pollSound, the network part (h3/net), exitDialog.
int WaitForReadyPlayersDialog::HandleMessage(Message& msg) {
    TickAnimation();
    if (world.pollSound) world.pollSound();
    return NetStep() ? ExitDialog(msg) : 0;
}

void WaitForReadyToPlayMsg(WaitForReadyPlayersDialog& dialog) {
    if (dialog.world.net && net::AllPlayersReady(*dialog.world.net, dialog.state)) return;
    dialog.Wait();
}

// waitForReadyToPlayMsg GOG 0x554f10 (the dialog's destructor, CAnimatedDlg::~CAnimatedDlg GOG 0x554ab0, at the end).
// not ported (the session's): the dialog's CNetMsgHandlerPause member (CNetMsgHandler::CNetMsgHandler GOG 0x5577f0,
// ~CNetMsgHandler GOG 0x5578d0) that parks the session's handler while the dialog runs: the dialogs call h3/net's
// loops directly
// not ported (the session's): CNetMsgHandler::copy GOG 0x555150 - the same pause handler's copy of m_inPopup and
// m_abortPopupMsg in and back
void WaitForReadyToPlayMsg(Ui& ui, NetDialogWorld& world) {
    // Inlined here: CTextDialog::CTextDialog GOG 0x4907e0 (the dialog's base: AnimatedDialog's TextDialog)
    WaitForReadyPlayersDialog dialog(ui, world);
    WaitForReadyToPlayMsg(dialog);
}

// CLevelPickWaitDlg::CLevelPickWaitDlg GOG 0x556ab0 (CTextDialog::CTextDialog GOG 0x4907e0 through AnimatedDialog;
// not ported (the session's): the pause handler member, see waitForReadyToPlayMsg).
LevelPickWaitDialog::LevelPickWaitDialog(Ui& u, NetDialogWorld& w) : AnimatedDialog(u, w) {
    state.fromWho = -1;
    state.playerDropped = 0;
}

// CLevelPickWaitDlg::waitForLevels GOG 0x556ba0.
void LevelPickWaitDialog::WaitForLevels(int fromWho) {
    // host: Time - GameTime::get GOG 0x4f82e0 (the sRand seed)
    state.fromWho = fromWho;
    SRand(world, ui.Time());
    const int creature = WaitCreature(world, true);
    SetupAnimated(world.general(kTextWaitForLevelSelection), world.mediumFont, CreatureSprite(world, creature), 0);
    DoModal(false);
}

int LevelPickWaitDialog::NetStep() {
    return world.net ? net::LevelPickWaitHandle(*world.net, *world.netHost, state) : 0;
}

int LevelPickWaitDialog::HandleMessage(Message& msg) {
    TickAnimation();
    if (world.pollSound) world.pollSound();
    return NetStep() ? ExitDialog(msg) : 0;
}

// CWaitForRemoteBattleDlg::CWaitForRemoteBattleDlg GOG 0x556f20 (CTextDialog::CTextDialog GOG 0x4907e0 through
// AnimatedDialog). not ported (the session's): the CCombatInitMsg member's constructor (t_complex_net_message GOG
// 0x512c50, its hero::hero GOG 0x4d85f0 and town::town GOG 0x5bde80: h3/net's combat init message is read through the
// host) and the pause handler member.
RemoteBattleWaitDialog::RemoteBattleWaitDialog(Ui& u, NetDialogWorld& w) : AnimatedDialog(u, w) {
    state.playerPos = 0;
    state.combatInitMsgReceived = 0;
}

// CWaitForRemoteBattleDlg::wait GOG 0x557090: no sRand here; the stand-by sequence 12.
void RemoteBattleWaitDialog::Wait(int playerPos) {
    state.playerPos = playerPos;
    const int creature = WaitCreature(world, false);
    SetupAnimated(world.general(kTextWaitForRemoteBattle), world.mediumFont, CreatureSprite(world, creature), 12);
    DoModal(false);
}

int RemoteBattleWaitDialog::NetStep() {
    return world.net ? net::RemoteBattleWaitHandle(*world.net, *world.netHost, state) : 0;
}

int RemoteBattleWaitDialog::HandleMessage(Message& msg) {
    TickAnimation();
    if (world.pollSound) world.pollSound();
    return NetStep() ? ExitDialog(msg) : 0;
}

// ---- CGameTransferSmack ----

GameTransferSmack::GameTransferSmack(Ui& u, NetDialogWorld& w, TransferVideo& v) : ui(u), world(w), video(v) {}

GameTransferSmack::~GameTransferSmack() {
    // host: Close — closeSmacker GOG 0x599050 (Stop's, inlined by GOG: the host's player)
    if (started) Stop();
}

void GameTransferSmack::Setup(int px, int py, uint8_t isSending, uint8_t text) {
    x = px;
    y = py;
    sending = isSending;
    drawText = text;
}

void GameTransferSmack::Start() {
    started = 1;
    video.Open(kTransferVideo, x, y, 160, 160, 0, false, false);
}

// CGameTransferSmack::setPercentage GOG 0x5574b0 (the video's calls through TransferVideo: gotoSmackerFrame GOG
// 0x5990a0, SmackManager::drawSmackerFrame GOG 0x598e80): the video's frame pct * 20 drawn, "Sending game" / "Receiving
// game" with "\n<pct>%" over it, the square shown.
void GameTransferSmack::SetPercentage(float pct) {
    // The float products are exact in the x87's double precision; the truncation is _ftol's.
    lastFrame = int(double(pct) * 20.0);
    video.Goto(uint32_t(lastFrame));
    video.DrawFrame();  // drawCurrentFrame (inlined)
    char text[256], percentage[256];
    std::strcpy(text, world.general(sending ? kTextSendingGame : kTextReceivingGame));
    std::snprintf(percentage, sizeof percentage, "\n%s%%", RoundedPercent(double(pct) * 100.0).c_str());
    std::strcat(text, percentage);
    if (drawText) {
        Bitmap16& screen = ui.Screen();
        const res::TextSurface surface = screen.Text();
        bool hung = false, notReproduced = false;
        world.mediumFont->DrawBoundedString(text, surface, x, y, 160, 160, 1, 5, -1, &hung, &notReproduced);
        if (hung || notReproduced) ++ui.textNotReproduced;
    }
    ui.wm->UpdateScreen(x, y, 160, 160);
}

void GameTransferSmack::Stop() {
    if (started) {
        // host: Close — closeSmacker GOG 0x599050 (the host's player: VideoPlayer::CloseSmacker)
        video.Close();
        started = 0;
    }
}

// CGameTransferSmack::saveScreen GOG 0x557600 (CSaveScreen::save GOG 0x557350 inlined).
void GameTransferSmack::SaveScreen() {
    // Inlined here: Bitmap16Bit::Bitmap16Bit GOG 0x44df70 (Saved's bitmap member)
    if (!saveScreen) saveScreen = std::make_unique<Saved>();
    saveScreen->x = x;
    saveScreen->y = y;
    saveScreen->saved = true;
    saveScreen->bitmap.Grab(ui.Screen(), x, y);
}

// CGameTransferSmack::restoreScreen GOG 0x5576b0 (CSaveScreen::restore(1) GOG 0x557390 inlined).
void GameTransferSmack::RestoreScreen() {
    if (!saveScreen || !saveScreen->saved) return;
    Bitmap16& b = saveScreen->bitmap;
    b.Draw(0, 0, b.Width(), b.Height(), ui.Screen(), saveScreen->x, saveScreen->y, false);
    ui.wm->UpdateScreen(saveScreen->x, saveScreen->y, b.Width(), b.Height());
}

// ---- CGameTransferDlg ----

// CGameTransferDlg::CGameTransferDlg GOG 0x557720 (CTextDialog::CTextDialog GOG 0x4907e0: TextDialog).
GameTransferDialog::GameTransferDialog(Ui& u, NetDialogWorld& w, TransferVideo& v, uint8_t isSending)
    : TextDialog(u, 0x12), smack(u, w, v), sending(isSending) {}

// CGameTransferDlg::calcDimensions GOG 0x557790: a 160 x 160 window at x 320, centred vertically; the video 15 inside.
void GameTransferDialog::CalcDims(const char*, res::Font&, int& wx, int& wy, int& ww, int& wh) {
    wh = 160;
    ww = 160;
    wx = 320;
    wy = Layout().CentredY(wh);
    smack.Setup(wx + 15, wy + 15, sending, 1);
}

}  // namespace h3::ui
