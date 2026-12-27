#include "h3/ui/screens/hero_meeting.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/adv/ai_artifact.h"
#include "h3/adv/new_day.h"
#include "h3/game/hero_artifacts.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/game/victory.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/overlaid_player.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
using game::HeroArtifact;
using game::HeroState;
using namespace hero_screen_ids;  // Art, the flags and counts (hero_screen.h)
constexpr int kNone = -1, kSpellbook = Raw(Art::Spellbook), kArmageddonsBlade = Raw(Art::ArmageddonsBlade);
constexpr int kSlotWarMachine4 = 16, kSlotSpellbook = 17;
constexpr int kBackpackShown = 5;  // the cells of each hero's backpack
constexpr int kDialog = 1, kQuickDialog = 4;
constexpr int kAccept = 0x7805;
constexpr int kExecutive = kMsgExecutiveId;
// genrltxt.txt lines.
constexpr int kTextExperienceDetails = 3, kTextHeroRollover = 16, kTextCreaturesPlural = 44,
              kTextBackpackFull = 153, kTextBackpackFormat = 154, kTextSpellPointsDetails = 206,
              kTextAssemblyPrompt = 733, kTextDisassemblyPrompt = 734, kTextCannotBeTraded = 22,
              kTextNameLevelClass = 139, kTextArmageddonsBladeGelu = 762;
// The widget ids (ESwapRolloverWidgetId and the buttons).
enum : int {
    kHeroLeft = 1, kLeftPrimary0 = 3, kRightPrimary0 = 8, kLeftArmy0 = 13, kRightArmy0 = 20, kLeftArtifact0 = 27,
    kRightArtifact0 = 46, kLeftCount0 = 65, kRightCount0 = 72, kLeftBackpack0 = 89, kRightBackpack0 = 94,
    kQuestLeft = 0x55, kQuestRight = 0x56, kBackpackLeftL = 0x63, kBackpackRightL = 0x64, kBackpackLeftR = 0x65,
    kBackpackRightR = 0x66, kReceiveFromAlly = 0x12e, kRefreshLeft = 0x67, kRefreshRight = 0x68, kText27Left = 105, kMoraleLeft = 107,
    kLuckLeft = 109, kText9Left = 111, kText22Left = 113, kStat115 = 115, kHighlight0 = 0x96, kSkill0 = 200,
    kNoRefresh = 300, kStatusBorder = 0x7a, kStatusText = 0x7b, kTradeDone = 0x7800
};

std::string Name(const HeroState& h) { return game::HeroNameText(h); }

std::string Sprintf(const char* format, ...) {
    char buf[768];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format ? format : "", a);
    va_end(a);
    return buf;
}

const char* HeroScreenText(const ScreenWorld& w, int line) { return TextLine(w.db->texts, game::TextFileId::HeroScreen, line); }
}  // namespace

// ---- CSwapManagerChatEdit ----

GameChatEdit::GameChatEdit(ScreenWorld& world, int x, int y, int w, int h, int textSize, const char* text,
                           const char* font, int color, uint32_t justification, const char* background,
                           int backgroundFrame, int id, int style, int readType, int insetX, int insetY)
    : advmap::ChatEdit(*world.ui, x, y, w, h, textSize, text, font, color, justification, background, backgroundFrame,
                       id, style, readType, insetX, insetY),
      world(world) {
    // CSwapManagerChatEdit::sendChat GOG 0x5ae370: ::sendChat(text, toWho), then sendChatCleanup.
    sendChat = [](advmap::ChatEdit& edit, const char* text, int toWho) {
        ScreenWorld& w = static_cast<GameChatEdit&>(edit).world;
        if (w.sendChat)
            w.sendChat(text, toWho);
        else
            w.Refuse(__LINE__);  // no host for ::sendChat
        edit.SendChatCleanup();
    };
}

// ---- TSwapWindow ----

// TSwapWindow::TSwapWindow GOG 0x5aaa80
SwapWindow::SwapWindow(ScreenWorld& w, const int heroes[2], SwapManager* trade) : Window(*w.ui, 0, 0, 800, 600, 1) { if (HdHeroMeeting(*w.ui)) { HdMakeWidgets(w, heroes, trade); return; }
    Ui& u = *w.ui;
    const bool sod = w.game->mapKind == 2;
    hdLook = kHdPopup;  // type 0x1e (ENG 0x5aadaf)
    const char* status = u.HdPictureAnySize("TStatBar.pcx", "hd_tstat.pcx");
    auto icon = [&](int x, int y, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x, y, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto text = [&](int x, int y, int wd, int h, const char* font, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x, y, wd, h, nullptr, font, 1, id, justify, 0, kTextKind));
    };
    auto button = [&](int x, int y, int wd, int h, int id, const char* def, bool end, int hotkey) {
        Own(std::make_unique<Button>(u, x, y, wd, h, id, def, 0, 1, end, hotkey, kButtonStyle));
    };
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, sod ? "trade2.pcx" : "trade.pcx", kPictureBorder));
    auto chat = std::make_unique<TextWidget>(u, 0x145, 0xfa, 0x94, 0x132, nullptr, "smalfont.fnt", 13, 0x12d, 8, 0, kTextKind);
    auto edit = std::make_unique<GameChatEdit>(w, HdStatusLine::kX, HdStatusLine::kY, HdStatusLine::kMeetingW, HdStatusLine::kH, 0x7f, "", "smalfont.fnt", 4, 0, status,
                                               0, 0x12c, 0x100, 0, 7, 5);
    std::unique_ptr<Button> receive;
    if (w.remoteOn && trade && trade->humanPlayerTrade) {
        leftArrow = Own(std::make_unique<BitmapBorder>(u, 0x16e, 0xfa, 0x43, 0x10f, 0, "trarrowl.pcx", kPictureBorder));
        rightArrow = Own(std::make_unique<BitmapBorder>(u, 0x16e, 0xfa, 0x43, 0x10f, 0, "trarrowr.pcx", kPictureBorder));
        receive = std::make_unique<Button>(u, 0x15f, 0xbd, 0x62, 0x30, kReceiveFromAlly, "trrecb.def", 0, 1, false, 0, kButtonStyle);
        receiveButton = receive.get();
        UpdateArrows(*trade);
    } else if (w.game->heroes[size_t(heroes[1])].owner != w.localPlayer) {
        Own(std::make_unique<BitmapBorder>(u, 0x16e, 0xfa, 0x43, 0x10f, 0, "trarrowr.pcx", kPictureBorder));
    }
    chatText = Own(std::move(chat));
    for (int i = 0; i < 4; ++i) icon(0x180, 0x11 + 0x24 * i, 0x20, 0x20, 0x73 + i, "pskil32.def", i);
    icon(0x43, 0x2d, 0x20, 0x20, 0x69, "un32.def", 0);
    icon(0x67, 0x2d, 0x20, 0x20, 0x6f, "pskil32.def", 4);
    icon(0x8b, 0x2d, 0x20, 0x20, 0x71, "pskil32.def", 5);
    icon(0xb0, 0x2d, 0x1e, 0x14, 0x6b, "imrl30.def", 0);
    icon(0xd4, 0x2d, 0x1e, 0x14, 0x6d, "ilck30.def", 0);
    for (int i = 0; i < game::kPrimarySkillCount; ++i) text(0x14a, 0x1b + 0x24 * i, 0x2e, 0x14, "smalfont.fnt", 3 + i, 1);
    text(0x2c, 0x11, 0xc8, 0x14, "smalfont.fnt", 0x57, 2);
    text(0x67, 0x3f, 0x20, 0x14, "smalfont.fnt", 0x51, 1);
    text(0x8b, 0x3f, 0x20, 0x14, "smalfont.fnt", 0x53, 1);
    button(0x0a, 0x2c, 0x34, 0x24, kQuestLeft, "hsbtns4.def", false, 0);
    button(0x0a, 0x84, 0x30, 0x1e, kRefreshLeft, "tsbtns.def", false, 0);
    button(0x2e, 0x203, 0x16, 0x2e, kBackpackLeftL, "hsbtns3.def", false, 0);
    button(0x12b, 0x203, 0x16, 0x2e, kBackpackLeftR, "hsbtns5.def", false, 0);
    icon(0x22e, 0x2d, 0x20, 0x20, 0x6a, "un32.def", 0);
    icon(0x251, 0x2d, 0x20, 0x20, 0x70, "pskil32.def", 4);
    icon(0x275, 0x2d, 0x20, 0x20, 0x72, "pskil32.def", 5);
    icon(0x29a, 0x2d, 0x1e, 0x14, 0x6c, "imrl30.def", 0);
    icon(0x2be, 0x2d, 0x1e, 0x14, 0x6e, "ilck30.def", 0);
    for (int i = 0; i < game::kPrimarySkillCount; ++i) text(0x1a8, 0x1a + 0x24 * i, 0x2e, 0x14, "smalfont.fnt", 8 + i, 1);
    text(0x22b, 0x11, 0xc8, 0x14, "smalfont.fnt", 0x58, 0);
    text(0x251, 0x3f, 0x20, 0x14, "smalfont.fnt", 0x52, 1);
    text(0x275, 0x3f, 0x20, 0x14, "smalfont.fnt", 0x54, 1);
    button(0x2e4, 0x2c, 0x34, 0x24, kQuestRight, "hsbtns4.def", false, 0);
    button(0x2e4, 0x84, 0x30, 0x1e, kRefreshRight, "tsbtns.def", false, 0);
    button(0x1dd, 0x203, 0x16, 0x2e, kBackpackRightL, "hsbtns3.def", false, 0);
    button(0x2da, 0x203, 0x16, 0x2e, kBackpackRightR, "hsbtns5.def", false, 0);
    Own(std::make_unique<BitmapBorder>(u, 0x101, 0x0d, 0x3a, 0x40, 1, nullptr, kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 0x1e5, 0x0d, 0x3a, 0x40, 2, nullptr, kPictureBorder));
    for (int i = 0; i < 7; ++i) icon(0x45 + 0x24 * i, 0x83, 0x20, 0x20, 0x0d + i, "cprsmall.def", 0);
    for (int i = 0; i < game::kArmySlotCount; ++i) text(0x46 + 0x24 * i, 0x99, 0x1d, 0x14, "tiny.fnt", 0x41 + i, 2);
    for (int i = 0; i < 7; ++i) icon(0x1e7 + 0x24 * i, 0x83, 0x20, 0x20, 0x14 + i, "cprsmall.def", 0);
    for (int i = 0; i < game::kArmySlotCount; ++i) text(0x1e8 + 0x24 * i, 0x99, 0x1d, 0x14, "tiny.fnt", 0x48 + i, 2);
    // The equipped slots in slot order (left, then right with x + 0x1b0), the highlights first.
    static const int kSlotX[19] = {0xae, 0xe9, 0xae, 0x30, 0xe3, 0xae, 0x60, 0x113, 0xb4, 0x30,
                                   0x40, 0x50, 0x60, 0xe5, 0x113, 0x113, 0x113, 0x113, 0x2e};
    static const int kSlotY[19] = {0xb4, 0x188, 0xe6, 0xdb, 0x14e, 0x119, 0xdb, 0x14e, 0x1bd, 0x125,
                                   0x157, 0x18a, 0x1bd, 0xb4, 0xb4, 0xe2, 0x110, 0x1cd, 0x1bd};
    const int slots = sod ? 19 : 18;
    for (int pass = 0; pass < 2; ++pass)
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < slots; ++i)
                icon(kSlotX[i] + 0x1b0 * side, kSlotY[i], 0x2c, 0x2c, (pass ? kLeftArtifact0 : kHighlight0) + game::kArtifactSlotCount * side + i,
                     "artifact.def", 0);
    for (int i = 0; i < 10; ++i)
        icon((i < 5 ? 0x44 : 0x1f4) + 0x2e * (i % 5), 0x203, 0x2c, 0x2c, kLeftBackpack0 + i, "artifact.def", 0);
    for (int i = 0; i < 16; ++i) icon((i < 8 ? 0x1e : 0x1e4) + 0x24 * (i % 8), 0x57, 0x20, 0x20, kSkill0 + i, "secsk32.def", 0);
    Own(std::make_unique<BitmapBorder>(u, HdStatusLine::kX, HdStatusLine::kY, HdStatusLine::kMeetingW, HdStatusLine::kH, kStatusBorder, status, kPictureBorder));
    text(4, 0x242, 0x2d4, 0x12, "smalfont.fnt", kStatusText, 1);
    button(0x2dc, 0x237, 0x40, 0x1e, kTradeDone, "iOkay.def", true, 0x1c);
    chatEdit = Own(std::move(edit));
    if (receive) receiveButton = Own(std::move(receive));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TSwapWindow::updateArrows GOG 0x5ae430 (widget::show / hide: SET_STATUS / CLEAR_STATUS of active and drawn). Inlined
// here: swapManager::isLeftHero (game::getLocalPlayerGamePos GOG 0x4cea20: world.localPlayer).
void SwapWindow::UpdateArrows(SwapManager& m) {
    const bool left = m.IsLeftHero();
    if (hd) HdEnableGiving(0, left), HdEnableGiving(1, !left);  // 0x010302a0: also in a meeting without the arrows
    if (!leftArrow || !rightArrow) return;
    BitmapBorder* shown = m.givingToAlly ? (left ? rightArrow : leftArrow) : (left ? leftArrow : rightArrow);
    BitmapBorder* hidden = shown == leftArrow ? rightArrow : leftArrow;
    hidden->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
    shown->SendMessage(kCmdSetStatus, kStActive | kStDrawn);
    receiveButton->Enable(m.givingToAlly);
}

// ---- swapManager ----

// swapManager::swapManager GOG 0x5ae500: a network game between two human players' heroes is a trade (giving when
// this machine owns the left hero). baseManager::baseManager GOG 0x44d530 is Manager's constructor;
// game::getLocalPlayerGamePos GOG 0x4cea20 is world.localPlayer.
SwapManager::SwapManager(ScreenWorld& w, HeroScreenState& s, int left, int right) : world(w), state(s), heroes{left, right} {
    givingToAlly = true;
    humanPlayerTrade = false;
    // Inlined here: game::isHuman GOG 0x4ce940 (a position outside 0..7 asks player 0).
    const auto human = [&](int owner) {
        return world.game->players[size_t(owner < 0 || owner >= 8 ? 0 : owner)].human != 0;
    };
    if (world.remoteOn && H(0).owner != H(1).owner && human(H(0).owner) && human(H(1).owner)) {
        humanPlayerTrade = true;
        givingToAlly = IsLeftHero();
    }
}

SwapManager::~SwapManager() = default;

void SwapManager::Dialog(const std::string& text, int type, int res1, int extra1, int y) {
    NormalDialogArgs a;
    a.text = text;
    a.type = type;
    a.y = y;
    a.res1 = res1;
    a.extra1 = extra1;
    world.host->NormalDialog(a);
}

bool SwapManager::CanModHero(int side) const {
    // Hot seat (g_mpNetProtocol == MP_HOTSEAT): the hero's owner on the local seat's team (game::onSameTeam GOG
    // 0x5296d0: the map header's teams; false for a negative player).
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    if (world.hotseat) return game::OnSameTeam(*world.game, H(side).owner, world.localPlayer);
    if (humanPlayerTrade && !givingToAlly) return false;
    return H(side).owner == world.localPlayer;
}

// ---- the network trade ----

namespace {
// The small trade messages (0x14 bytes, the header only).
void Transmit(ScreenWorld& w, int32_t subType, int32_t toWho) {
    const net::NetMsg m(subType, sizeof(net::NetMsg));
    w.netHost->Transmit(&m, toWho, false, true);
}
constexpr size_t kHeroUpdateSize = 0x938;  // CHeroUpdateMsg: the header and the two heroes
constexpr size_t kBiography = 0x3da;       // the hero's std::string (16 bytes: allocator, _Ptr, _Len, _Res)
}  // namespace

// swapManager::sendHeroUpdate GOG 0x5afbf0: the two heroes (CHeroUpdateMsg's constructor copies them: the records'
// bytes, the biography's std::string object as it is - its pointer means nothing on the other machine) to the other
// player, unless a message waits to abort the popups. CHeroUpdateMsg's members (hero::hero GOG 0x4d85f0, then the
// copies): HeroToBytes; transmitRemoteData GOG 0x5545f0 is the host's Transmit; game::getLocalPlayerGamePos GOG
// 0x4cea20 (getOtherHero, isLeftHero) is world.localPlayer.
void SwapManager::SendHeroUpdate() {
    if (!(world.remoteOn && humanPlayerTrade && givingToAlly)) return;
    const int32_t other = OtherOwner();
    if (!netHandler) {
        world.Refuse(__LINE__);  // m_netMsgHandler is null without a session: a null read
        return;
    }
    if (netHandler->GetAbortPopupMsg()) return;
    std::vector<uint8_t> m(kHeroUpdateSize, 0);
    const net::NetMsg header(net::kRsHeroUpdate, uint32_t(kHeroUpdateSize));
    std::memcpy(m.data(), &header, sizeof header);
    for (int side = 0; side < 2; ++side) {
        uint8_t* e = m.data() + sizeof(net::NetMsg) + side * game::kHeroStateSize;
        game::HeroToBytes(H(side), e);
        const uint32_t len = uint32_t(H(side).biography.size());
        std::memcpy(e + kBiography + 8, &len, 4);  // _Len; the allocator byte, _Ptr and _Res are the sender's
    }
    world.netHost->Transmit(reinterpret_cast<const net::NetMsg*>(m.data()), other, true, true);
}

// swapManager::handleHeroUpdateMsg (inlined into the handler): the two heroes of the message into the game by their
// ids (hero::operator=; no range check), the window refreshed unless a popup is up. A biography that is not empty
// arrives as the sender's pointer: undefined (refused).
void SwapManager::HandleHeroUpdateMsg(const net::NetMsg* msg) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(msg);
    for (int side = 0; side < 2; ++side) {
        const uint8_t* e = p + sizeof(net::NetMsg) + side * game::kHeroStateSize;
        game::HeroState h;
        game::HeroFromBytes(e, h);
        uint32_t ptr = 0;
        std::memcpy(&ptr, e + kBiography + 4, 4);
        if (ptr != 0 || h.id < 0 || size_t(h.id) >= world.game->heroes.size()) {
            world.Refuse(__LINE__);
            return;
        }
        h.biography.clear();
        world.game->heroes[size_t(h.id)] = h;
    }
    if (!netHandler->inPopup) {
        UpdateBackpack(0);
        UpdateBackpack(1);
        Update();
        DrawSwapWin();
    }
}

// swapManager::onGiveMeStuffMsg (inlined): the ally asks: this side gives.
void SwapManager::OnGiveMeStuffMsg() {
    givingToAlly = true;
    parent->UpdateArrows(*this);
    DrawSwapWin();
}

// swapManager::onReceiveFromAlly: this side receives; the ally is asked to give (CGiveMeStuffMsg).
void SwapManager::OnReceiveFromAlly() {
    givingToAlly = false;
    parent->UpdateArrows(*this);
    DrawSwapWin();
    Transmit(world, net::kRsGiveMeStuff, OtherOwner());
}

// CSwapMgrNetMsgHandler::handleNetMsg GOG 0x5aeb00. Inlined here: game::getGamePosFromDPID GOG 0x4cec20; the other
// messages go to CNetMsgHandler::handleNetMsg GOG 0x557920 (BaseHandleNetMsg), which destroys the message, and this
// handler destroys it again (a double free in the original: refused). not ported (the host's): receiveChat GOG
// 0x554a20 (ReceiveChat).
net::NetMsg* SwapNetMsgHandler::HandleNetMsg(net::NetGameState& s, net::NetGameHost& h, net::NetMsg* msg) {
    switch (msg->subType) {
    case net::kRsPlayerDropped: {
        if (inPopup) {
            abortPopupMsg = msg;
            return nullptr;
        }
        const int32_t other = manager.OtherOwner();
        if (net::GetGamePosFromDpid(s, msg->dpidFrom) == other) exitRequested = 1;
        net::HandlePlayerDrop(s, h, msg->dpidFrom);
        break;
    }
    case net::kRsHeroUpdate:
        manager.HandleHeroUpdateMsg(msg);
        break;
    case net::kRsTradeRequestDone:
        if (inPopup) {
            abortPopupMsg = msg;
            return nullptr;
        }
        exitRequested = 1;
        break;
    case net::kRsChat:
        h.ReceiveChat(reinterpret_cast<const char*>(msg) + sizeof(net::NetMsg), msg->from);
        break;
    case net::kRsGiveMeStuff:
        manager.OnGiveMeStuffMsg();
        break;
    default:
        manager.world.Refuse(__LINE__);  // the base destroys the message, then this handler again
        BaseHandleNetMsg(s, h, msg);
        return nullptr;
    }
    if (msg) net::DestroyMsg(msg);
    return nullptr;
}

void SwapManager::Reset() {
    sourceHero = destinationHero = selectionPending = sourceSlot = destinationSlot = -1;
    splitArmyMode = 0;
    parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, kRefreshLeft, kStDimmedNoDraw);
    parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, kRefreshRight, kStDimmedNoDraw);
    parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 107, world.HeroMorale(H(0)) + 3);
    parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 108, world.HeroMorale(H(1)) + 3);
    parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 109, world.HeroLuck(H(0)) + 3);
    parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, 110, world.HeroLuck(H(1)) + 3);
}

void SwapManager::DrawSwapWin() {
    parent->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    world.ui->wm->UpdateScreen();
}

int SwapManager::Open() {
    // not ported: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (the network handler swap; the trade messages reach SwapManager's handlers directly)
    // not ported: CNetMsgHandler::CNetMsgHandler GOG 0x5577f0 - the swapped-in handler's base (the same swap)
    state.dragged.id = kNone;
    parent = std::make_unique<SwapWindow>(world, heroes, this);
    parent->state = &state;
    Reset();
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    parent->BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, kRefreshLeft, kStDimmedNoDraw);
    parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, kRefreshRight, kStDimmedNoDraw);
    for (int side = 0; side < 2; ++side) {
        const HeroState& h = H(side);
        Message image;
        image.id = kMsgWidget;
        image.codeX = kCmdSetImage;
        image.codeY = side + 1;
        image.text = world.Portrait(h.picture, true);
        parent->BroadcastMessage(image);
        auto setText = [&](int id, const std::string& t) {
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetText;
            m.codeY = id;
            m.text = t.c_str();
            parent->BroadcastMessage(m);
        };
        setText(side + 87, G(Sprintf(world.General(kTextNameLevelClass), Name(h).c_str(), int(h.level), HeroClassName(world, h).c_str())));
        setText(side + 81, G(h.experience < 10000 ? Sprintf("%d", h.experience) : Sprintf("%dk", h.experience / 1000)));
        setText(side + 83, G(Sprintf("%d", int(h.spellPoints))));
        const int specialtyIcon = side + kText27Left;  // the specialty's icon (its rollover is hero screen text 27)
        parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, specialtyIcon, h.id);
        CheckIconFrame(world, *parent, specialtyIcon);  // QR-Q8-7: un32.def has 156 frames, a save's hero id 156..255
        for (int k = 0; k < 8; ++k) {
            if (k < h.secSkillCount) {
                const int skill = game::NthSecondarySkill(h, k);
                // getNthSS's -1 (a hacked skill count): getSecondarySkill(-1) is byte +0xc8 (SkillMinus1Level).
                const int level = skill < 0 ? SkillMinus1Level(h) : h.secSkill[skill];
                const int frame = level + 3 * skill + 2;
                parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, side * 8 + k + kSkill0, frame);
                // A frame below 0 indexes the frame vector before its start (as setupHeroView's); past 86 past its end.
                if (frame < 0) world.Refuse(__LINE__);
                CheckIconFrame(world, *parent, side * 8 + k + kSkill0);
            } else {
                parent->BroadcastMessage(kMsgWidget, kCmdClearStatus, side * 8 + k + kSkill0, kStDrawn);
            }
        }
    }
    UpdateBackpack(0);
    UpdateBackpack(1);
    // host: AdvButtons - advManager::disableButtons GOG 0x41a2e0
    world.host->AdvButtons(false);
    Update();
    world.ui->wm->AddWindow(parent.get(), -1, true);
    // kbChangeMenu(g_dfltMenu) GOG 0x4f8180 (the window's menu bar).
    {
        const MenuBarState* menus = world.ui->host->MenuBar();
        world.ui->host->KbChangeMenu(menus ? menus->defaultMenu : 0);
    }
    border = world.ui->GetBitmap816("TradeSel.pcx");
    world.ui->wm->UpdateScreen();
    world.host->SetPointer(0, 0);
    status = 1;
    // The meeting's own message handler while it is open: m_previousNetMsgHandler = getNetMsgHandler GOG 0x5537a0,
    // then CDPlayHeroes::setNetMsgHandler GOG 0x553770 installs the new one, which copies the old one's popup latch
    // and parked abort (CNetMsgHandler::copy GOG 0x555150, when both exist). The popups and boxes opened inside the
    // meeting reach it through world.netPump, which asks the session's current handler.
    if (world.netHost && world.netHost->HasDPlay()) {
        netHandler = std::make_unique<SwapNetMsgHandler>(*this);
        if (void** slot = world.netHost->SessionHandlerSlot()) {
            previousNetMsgHandler = static_cast<net::NetMsgHandlerBase*>(*slot);
            net::SetSessionNetMsgHandler(slot, netHandler.get());
        }
    }
    return 0;
}

void SwapManager::Close() {
    if (state.dragged.id != -1) {
        const game::HeroWorld hw = world.HeroWorld();
        map::OwnedArtifactContext c;
        c.tables = world.heroTables;
        c.world = &hw;
        c.players = &world.game->players;
        c.header = &world.game->map.header;
        c.isDead = &world.game->isDead;
        c.currentPlayer = world.currentPlayer;
        c.bigCampaignIndex = world.game->bigCampaignIndex;
        c.campaignMapIndex = world.game->campaignMapIndex;
        c.localPlayer = world.localPlayer;
        if (map::GiveArtifactToHero(H(0), state.dragged, false, false, c) != 0) world.Refuse(__LINE__);
        state.dragged.id = kNone;
    }
    if (border) world.ui->Dispose(border);
    border = nullptr;
    world.ui->wm->RemoveWindow(parent.get());
    parent.reset();
    status = 0;
    // swapManager::close: setNetMsgHandler(m_previousNetMsgHandler) copies the swap handler's latch and parked abort
    // back into the previous handler, then the swap handler is deleted.
    if (netHandler) {
        if (void** slot = world.netHost->SessionHandlerSlot()) net::SetSessionNetMsgHandler(slot, previousNetMsgHandler);
        previousNetMsgHandler = nullptr;
    }
    // delete m_netMsgHandler: ~CNetMsgHandler GOG 0x5578d0 detaches it only when it is still the session's.
    if (netHandler && world.netHost)
        net::DestroySessionNetMsgHandler(world.netHost->SessionHandlerSlot(), *netHandler);
    netHandler.reset();
    world.host->AdvButtons(true);
}

void SwapManager::DrawSelector() { if (parent->hd) return HdDrawSelector();
    if (sourceHero == -1 || sourceSlot == -1) return;
    Bitmap16& screen = world.ui->Screen();
    auto draw = [&](int dx, int dy) {
        DrawPcx8(border->pcx, 0, 0, 0x24, 0x24, screen, dx, dy, true);
        world.ui->wm->UpdateScreen(dx, dy, 0x24, 0x24);
    };
    if (splitArmyMode) {
        const int selected = H(sourceHero).armyTypes[sourceSlot];
        int x = 0x43;
        for (int side = 0; side < 2; ++side) {
            for (int slot = 0; slot < game::kArmySlotCount; ++slot, x += 0x24) {
                if (side == sourceHero && slot == sourceSlot) continue;
                const int creature = H(side).armyTypes[slot];
                if (creature == -1 || creature == selected) draw(x - 2, 0x81);
            }
            x = 0x1e5;
        }
        return;
    }
    int x = 0, y = 0;
    if (sourceHero == 0 && selectionPending == 0) {
        x = sourceSlot * 36 + 0x41;
        y = 0x81;
    } else if (sourceHero == 1 && selectionPending == 0) {
        x = sourceSlot * 36 + 0x1e3;
        y = 0x81;
    }
    draw(x, y);
}

void SwapManager::UpdateArtifactWidget(int id, int artifact) {
    if (artifact == kNone) {
        parent->BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDrawn);
    } else {
        parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, id, artifact);
        parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStDrawn);
    }
}

// HD.UI.Ext.SpellScroll: the icon widget `id` shows the scroll's spell (null: artifact.def again).
void SwapManager::HdScrollPicture(int id, const HeroArtifact* scroll) {
    auto* icon = dynamic_cast<IconWidget*>(parent->GetWidget(id));
    if (!icon) return;  // no fifth miscellaneous slot on an older map: HD skips the widget
    if (scroll) HdShowSpellScroll(icon, scroll->extra);
    else HdHideSpellScroll(icon);
}

void SwapManager::UpdateSlot(int side, int slot) {
    if (!mod::Current().hd.spellScroll) return UpdateSlotOriginal(side, slot);
    // HD_SOD 0x0103a1d0 (HiHook 0x5af290): both of the slot's widgets get artifact.def back before the original; after
    // it a scroll shows its spell where the artifact shows: the highlight widget when the held artifact fits the slot.
    const int own = side * game::kArtifactSlotCount + slot + kLeftArtifact0;
    const int highlight = side * game::kArtifactSlotCount + slot + kHighlight0;
    HdScrollPicture(highlight, nullptr), HdScrollPicture(own, nullptr);
    UpdateSlotOriginal(side, slot);
    const HeroArtifact& a = H(side).bodyArtifacts[slot];
    if (a.id != kHdSpellScroll) return;
    bool fits = false;
    if (state.dragged.id != kNone) {
        const std::optional<bool> ok =
            adv::CanReplaceArtifactInSlot(H(side), state.dragged.id, slot, *world.heroTables, world.HeroWorld());
        if (!ok) world.Refuse(__LINE__);
        fits = ok.value_or(false);
    }
    HdScrollPicture(fits ? highlight : own, &a);
}

void SwapManager::UpdateSlotOriginal(int side, int slot) {
    HeroState& h = H(side);
    int artifact = h.bodyArtifacts[slot].id;
    if (artifact == kNone) {
        const int type = (*world.heroTables->artifactSlots)[size_t(slot)].position;
        unsigned remaining = h.blockedSlots[type];
        if (remaining > 0) {
            for (int i = game::kArtifactSlotCount;;) {
                --i;
                if (!(game::kArtifactSlotMasks[type] >> i & 1)) continue;
                if (i == slot) {
                    artifact = kArtifactFrameLocked;
                    break;
                }
                if (h.bodyArtifacts[i].id == kNone && --remaining == 0) break;
            }
        }
    }
    bool highlight = false;
    if (state.dragged.id != kNone) {
        const game::HeroWorld hw = world.HeroWorld();
        const std::optional<bool> ok = adv::CanReplaceArtifactInSlot(h, state.dragged.id, slot, *world.heroTables, hw);
        if (!ok) world.Refuse(__LINE__);
        highlight = ok.value_or(false);
    }
    if (highlight) {
        UpdateArtifactWidget(side * game::kArtifactSlotCount + slot + kHighlight0, artifact);
        UpdateArtifactWidget(side * game::kArtifactSlotCount + slot + kLeftArtifact0, kArtifactFrameHighlight);
    } else {
        UpdateArtifactWidget(side * game::kArtifactSlotCount + slot + kHighlight0, kNone);
        UpdateArtifactWidget(side * game::kArtifactSlotCount + slot + kLeftArtifact0, artifact);
    }
}

void SwapManager::UpdateAllSlots() {
    for (int side = 0; side < 2; ++side)
        for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) UpdateSlot(side, slot);
}

void SwapManager::UpdateBackpack(int side) {
    // HD_SOD 0x0103a0d0 (HiHook 0x5af4e0): the five widgets get artifact.def back, then a scroll shows its spell.
    const bool scrolls = mod::Current().hd.spellScroll;
    const int first = kBackpackShown * side + kLeftBackpack0;
    if (scrolls)
        for (int i = 0; i < kBackpackShown; ++i) HdScrollPicture(first + i, nullptr);
    UpdateBackpackOriginal(side);
    if (!scrolls) return;
    const HeroState& h = H(side);
    for (int i = 0; i < kBackpackShown; ++i)
        if (h.backpack[i].id == kHdSpellScroll) HdScrollPicture(first + i, &h.backpack[i]);
}

void SwapManager::UpdateBackpackOriginal(int side) {
    const HeroState& h = H(side);
    for (int i = 0; i < 5; ++i) UpdateArtifactWidget(5 * side + i + kLeftBackpack0, h.backpack[i].id);
    const bool more = game::LastBackpackIndex(h) + 1 > 5;
    parent->BroadcastMessage(kMsgWidget, more ? kCmdClearStatus : kCmdSetStatus, side + kBackpackLeftL, kStDimmedNoDraw);
    parent->BroadcastMessage(kMsgWidget, more ? kCmdClearStatus : kCmdSetStatus, side + kBackpackLeftR, kStDimmedNoDraw);
    parent->BroadcastMessage(kMsgWidget, more ? kCmdSetStatus : kCmdClearStatus, side + kBackpackLeftL, kStActive);
    parent->BroadcastMessage(kMsgWidget, more ? kCmdSetStatus : kCmdClearStatus, side + kBackpackLeftR, kStActive);
}

void SwapManager::Update() {
    for (int side = 0; side < 2; ++side) {
        const HeroState& h = H(side);
        for (int i = 0; i < 4; ++i) {
            const std::string t = G(Sprintf("%d", PrimarySkill(h, i)));
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetText;
            m.codeY = kLeftPrimary0 + side * (kRightPrimary0 - kLeftPrimary0) + i;
            m.text = t.c_str();
            parent->BroadcastMessage(m);
        }
        for (int i = 0; i < 7; ++i) {
            const int id = 0xd + side * 7 + i;
            if (h.armyTypes[i] == -1) {
                parent->BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDrawn);
            } else {
                parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStDrawn);
                parent->BroadcastMessage(kMsgWidget, kCmdSetIconFrame, id, h.armyTypes[i] + 2);
            }
        }
        for (int i = 0; i < 7; ++i) {
            const int id = 0x41 + side * 7 + i;
            if (h.armyTypes[i] == -1) {
                parent->BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDrawn);
            } else {
                parent->BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStDrawn);
                const std::string t = G(Sprintf("%d", h.armyCounts[i]));
                Message m;
                m.id = kMsgWidget;
                m.codeX = kCmdSetText;
                m.codeY = id;
                m.text = t.c_str();
                parent->BroadcastMessage(m);
            }
        }
    }
    UpdateAllSlots();
}

void SwapManager::HandleMonster(int side, int slot, bool rightMouse, bool shift) {
    if (rightMouse) {
        if (H(side).armyTypes[slot] != -1) {
            world.host->ViewArmyOf({H(side).armyTypes, H(side).armyCounts}, slot, heroes[side], -1, 0x77, 0x14, false,
                                   true);
            Other();
        }
        return;
    }
    if (selectionPending) {
        if (H(side).armyTypes[slot] != -1 && CanModHero(side)) {
            sourceHero = side;
            destinationHero = -1;
            selectionPending = 0;
            sourceSlot = slot;
            destinationSlot = -1;
            if (H(sourceHero).owner == world.NetLocalPlayer()) {  // g_netLocalGamePos (asm GOG 0x5af3c0)
                world.ui->wm->BroadcastMessage(kMsgWidget, kCmdClearStatus, kRefreshLeft, kStUpdate | kStDimmed);
                world.ui->wm->BroadcastMessage(kMsgWidget, kCmdClearStatus, kRefreshRight, kStUpdate | kStDimmed);
            }
        } else {
            Reset();
        }
        return;
    }
    destinationHero = side;
    destinationSlot = slot;
    if (sourceHero == side && sourceSlot == slot) {
        // viewMon
        int armies = 0;
        for (int k = 0; k < game::kArmySlotCount; ++k) armies += H(sourceHero).armyTypes[k] != -1;
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
        world.host->ViewArmyOf({H(sourceHero).armyTypes, H(sourceHero).armyCounts}, destinationSlot, heroes[sourceHero],
                               -1, 0x77, 0x14, armies > 1, false);
        Other();
    } else if (H(sourceHero).owner == world.NetLocalPlayer()) {  // g_netLocalGamePos (asm GOG 0x5af470)
        const int dest = H(destinationHero).armyTypes[destinationSlot];
        if ((splitArmyMode || shift) && (dest == -1 || dest == H(sourceHero).armyTypes[sourceSlot])) {
            splitArmyMode = 0;
            if (CanModHero(destinationHero)) {
                world.host->SplitArmyBetween(heroes[sourceHero], sourceSlot, heroes[destinationHero], destinationSlot);
                Other();
            }
        } else {
            SwapMons();
        }
    }
    Reset();
}

void SwapManager::SwapMons() { if (parent->hd && HdSwapMons()) return;
    HeroState& src = H(sourceHero);
    HeroState& dst = H(destinationHero);
    auto armies = [](const HeroState& h) {
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (the source's stack count)
        int n = 0;
        for (int k = 0; k < 7; ++k) n += h.armyTypes[k] != -1;
        return n;
    };
    if (dst.armyTypes[destinationSlot] == src.armyTypes[sourceSlot]) {
        if (armies(src) == 1) return;
        dst.armyCounts[destinationSlot] += src.armyCounts[sourceSlot];
        src.armyTypes[sourceSlot] = -1;
        src.armyCounts[sourceSlot] = 0;
        return;
    }
    if (&src != &dst) {
        if (armies(src) == 1 && dst.armyTypes[destinationSlot] == -1) return;
        if (!CanModHero(destinationHero) && dst.armyTypes[destinationSlot] != -1) return;
    }
    game::ArmyGroupSwap(src.armyTypes, src.armyCounts, sourceSlot, dst.armyTypes, dst.armyCounts, destinationSlot);
}

void SwapManager::HandleArtifactClick(int side, int slot, bool rightClick) {
    HeroState& h = H(side);
    const HeroArtifact old = h.bodyArtifacts[slot];
    const game::HeroTables& t = *world.heroTables;
    const game::HeroWorld hw = world.HeroWorld();
    if (state.dragged.id == kNone) {
        if (old.id == kNone) return;
        if (rightClick) {
            if (old.id == kSpellbook) {
                Dialog(world.General(kTextCannotBeTraded), 4, -1, 0, world.InfoBoxY());
                return;
            }
            // Inlined here: hero::showDisassembleArtifactDialog GOG 0x4d9b30 (the combination's question and split)
            // Inlined here: hero::showAssembleArtifactDialog GOG 0x4d9cc0 (a part's question and assembly)
            if (world.game->mapKind >= kMapKindSod) {
                const game::ArtifactInfo& info = (*t.artifacts)[size_t(old.id)];
                if (info.comboIndex != -1) {
                    NormalDialogArgs a;
                    a.text = ArtifactDescription(world, HeroArtifact{old.id, -1}) + "\n\n" + world.General(kTextDisassemblyPrompt);
                    a.type = 2;
                    a.y = world.InfoBoxY();
                    if (world.host->NormalDialog(a) == kAccept) {
                        if (!game::DisassembleCombination(h, slot, t, hw)) world.Refuse(__LINE__);
                        Update();
                        DrawSwapWin();
                    }
                    return;
                }
                if (info.partOfCombo != -1) {
                    const std::optional<bool> has = game::HasCombinationParts(h, info.partOfCombo, t);
                    if (!has) world.Refuse(__LINE__);
                    if (has.value_or(false)) {
                        const int assembled = t.combinations[info.partOfCombo].id;
                        NormalDialogArgs a;
                        a.text = ArtifactDescription(world, HeroArtifact{old.id, -1}) + "\n\n" +
                                 Format1(world.General(kTextAssemblyPrompt), (*t.artifacts)[size_t(assembled)].name.c_str());
                        a.type = 2;
                        a.y = world.InfoBoxY();
                        a.res1 = 8;
                        a.extra1 = assembled;
                        if (world.host->NormalDialog(a) == kAccept) {
                            if (!game::AssembleCombination(h, info.partOfCombo, slot, t, hw)) world.Refuse(__LINE__);
                            Update();
                            DrawSwapWin();
                        }
                        return;
                    }
                }
            }
            NormalDialogArgs a;
            a.text = ArtifactDescription(world, old);
            a.type = kQuickDialog;
            a.y = world.InfoBoxY();
            if (old.id == 1) {
                a.res1 = 9;
                a.extra1 = old.extra;
            }
            world.host->NormalDialog(a);
            return;
        }
        if (slot == kSlotSpellbook || slot == kSlotWarMachine4) {
            Dialog(world.General(kTextCannotBeTraded), 1);
            return;
        }
        if (CanModHero(side)) {
            state.dragged = old;
            if (!game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
            Update();
            world.host->SetPointer(state.dragged.id, 4);
            Reset();
        }
        return;
    }
    if (rightClick) return;
    const std::optional<bool> fits = adv::CanReplaceArtifactInSlot(h, state.dragged.id, slot, t, hw);
    if (!fits) world.Refuse(__LINE__);
    if (!fits.value_or(false)) return;
    // The campaign's Armageddon's Blade rule (0x5af7f0..0x5af85d): with g_inCampaign and the Blade in the slot,
    // campaign::isCurrentScenario(7, 7) (game+0x1f45c 7, +0x1f45a 7) and a hero other than 148 (Gelu) get genrltxt
    // 762 and nothing changes; otherwise the swap goes on (the Blade taken in exchange).
    if (world.game->campaign && old.id == kArmageddonsBlade && world.game->bigCampaignIndex == 7 &&
        world.game->campaignMapIndex == 7 && h.id != 148) {
        Dialog(world.General(kTextArmageddonsBladeGelu), kDialog);
        return;
    }
    auto offer = [&] {
        if (world.game->mapKind < kMapKindSod) return;
        // The owner byte unchecked, as in the hero screen (map::OfferOwnerCombinationAssembly).
        const int r = map::OfferOwnerCombinationAssembly(
            *world.game, h, slot,
            [&](int32_t assembled) {
                NormalDialogArgs a;
                a.text = Format1(world.General(kTextAssemblyPrompt), (*t.artifacts)[size_t(assembled)].name.c_str());
                a.type = 2;
                a.res1 = 8;
                a.extra1 = assembled;
                return world.host->NormalDialog(a) == kAccept;
            },
            t, hw);
        if (r == game::kOfferNotReproduced) world.Refuse(__LINE__);
    };
    if (old.id == kNone) {
        game::EquipArtifact(h, state.dragged, slot, t, hw);
        offer();
        state.dragged.id = kNone;
        Update();
        world.host->SetPointer(0, 0);
        Reset();
    } else if (CanModHero(side)) {
        if (!game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
        game::EquipArtifact(h, state.dragged, slot, t, hw);
        offer();
        state.dragged = old;
        Update();
        world.host->SetPointer(state.dragged.id, 4);
        Reset();
    }
}

void SwapManager::HandleBackpackClick(int side, int index, bool rightClick) {
    HeroState& h = H(side);
    const HeroArtifact old = h.backpack[index];
    if (state.dragged.id == kNone) {
        if (old.id != kNone && CanModHero(side)) {
            if (rightClick) {
                NormalDialogArgs a;
                a.text = ArtifactDescription(world, old);
                a.type = kQuickDialog;
                a.y = world.InfoBoxY();
                if (old.id == 1) {
                    a.res1 = 9;
                    a.extra1 = old.extra;
                }
                world.host->NormalDialog(a);
                return;
            }
            state.dragged = old;
            game::RemoveBackpackArtifact(h, int16_t(index));
            UpdateBackpack(side);
            UpdateAllSlots();
            world.host->SetPointer(state.dragged.id, 4);
        }
    } else if (!rightClick) {
        if (!PutInBackpack(h, state.dragged, index)) {
            // Inlined here: hero::getBackpackError GOG 0x4e2ed0 (the full backpack's line, else the artifact's format)
            Dialog(int8_t(h.backpackCount) >= game::kBackpackSize
                       ? std::string(world.General(kTextBackpackFull))
                       : Format1(world.General(kTextBackpackFormat), (*world.heroTables->artifacts)[size_t(state.dragged.id)].name.c_str()),
                   1);
            return;
        }
        state.dragged.id = kNone;
        UpdateBackpack(side);
        UpdateAllSlots();
        world.host->SetPointer(0, 0);
    }
}

void SwapManager::OnWidgetDeselect(Message& msg, int& exitFlag) {
    // Inlined here: swapManager::isLeftHero GOG 0x5b1380 (IsLeftHero)
    switch (msg.codeY) {
    case kBackpackLeftL:
        game::RotateBackpackLeft(H(0));
        UpdateBackpack(0);
        DrawSwapWin();
        SendHeroUpdate();
        break;
    case kBackpackRightL:
        game::RotateBackpackLeft(H(1));
        UpdateBackpack(1);
        DrawSwapWin();
        SendHeroUpdate();
        break;
    case kBackpackLeftR:
        game::RotateBackpackRight(H(0));
        UpdateBackpack(0);
        DrawSwapWin();
        SendHeroUpdate();
        break;
    case kBackpackRightR:
        game::RotateBackpackRight(H(1));
        UpdateBackpack(1);
        DrawSwapWin();
        SendHeroUpdate();
        break;
    case kQuestLeft:
        if (IsLeftHero()) world.host->QuestLog(world.NetLocalPlayer()), Other();  // doQuestLog(g_netLocalGamePos)
        break;
    case kQuestRight:
        if (IsRightHero()) world.host->QuestLog(world.NetLocalPlayer()), Other();
        break;
    case kRefreshLeft:
    case kRefreshRight:
        splitArmyMode = 1;
        Update();
        DrawSwapWin();
        DrawSelector();
        break;
    case kReceiveFromAlly:
        OnReceiveFromAlly();
        break;
    case kTradeDone:
        if (world.remoteOn && world.LocalHuman(world.currentPlayer) && humanPlayerTrade)
            Transmit(world, net::kRsTradeRequestDone, OtherOwner());
        exitFlag = 1;
        break;
    }
}

void SwapManager::SetRolloverText(int codeY) {
    if (parent->chatEdit->hasFocus) return;
    std::string text;
    auto primary = [&](int stat) {
        return Sprintf(HeroScreenText(world, 1), TextLine(world.db->texts, game::TextFileId::PrimaryStatNames, stat));
    };
    auto skill = [&](int side, int nth) {
        const HeroState& h = H(side);
        if (nth >= h.secSkillCount) return std::string();
        const int s = game::NthSecondarySkill(h, nth);
        // TH-C1: g_secondarySkillLevels[level - 1] with the signed level byte, unchecked (SkillLevelNameAt), and
        // getNthSS's -1 for a hacked skill count: record -1 of the skill table (byte +0xc8, SkillMinus1Field).
        const std::optional<std::string> level = SkillLevelNameAt(world, s < 0 ? SkillMinus1Level(h) : h.secSkill[s], true);
        const std::string* name = s < 0 ? SkillMinus1Field(world, 0) : &world.db->secondarySkills[size_t(s)].name;
        if (!level || !name) {
            world.Refuse(__LINE__);
            return std::string();
        }
        return Sprintf(HeroScreenText(world, 21), level->c_str(), name->c_str());
    };
    if (codeY >= kStat115 && codeY < kStat115 + 4) {
        text = primary(codeY - kStat115);
    } else if (codeY >= kLeftPrimary0 && codeY < kLeftPrimary0 + 4) {
        text = primary(codeY - kLeftPrimary0);
    } else if (codeY >= kRightPrimary0 && codeY < kRightPrimary0 + 4) {
        text = primary(codeY - kRightPrimary0);
    } else if (codeY == kHeroLeft || codeY == kHeroLeft + 1) {
        const HeroState& h = H(codeY - kHeroLeft);
        text = Sprintf(world.General(kTextHeroRollover), Name(h).c_str(), HeroClassName(world, h).c_str());
    } else if (codeY == kMoraleLeft || codeY == kMoraleLeft + 1) {
        const int m = world.HeroMorale(H(codeY - kMoraleLeft));
        text = HeroScreenText(world, m > 0 ? 3 : m == 0 ? 4 : 5);
    } else if (codeY == kLuckLeft || codeY == kLuckLeft + 1) {
        const int l = world.HeroLuck(H(codeY - kLuckLeft));
        text = HeroScreenText(world, l > 0 ? 6 : l == 0 ? 7 : 8);
    } else if (codeY == kText27Left || codeY == kText27Left + 1) {
        text = HeroScreenText(world, 27);
    } else if (codeY == kText9Left || codeY == kText9Left + 1) {
        text = HeroScreenText(world, 9);
    } else if (codeY == kText22Left || codeY == kText22Left + 1) {
        text = HeroScreenText(world, 22);
    } else if (codeY == 103 || codeY == 104) {
        text = Sprintf(HeroScreenText(world, 20), world.General(kTextCreaturesPlural));
    } else if (codeY == 85 || codeY == 86) {
        text = HeroScreenText(world, 0);
    } else if (codeY >= kLeftArmy0 && codeY < kLeftArmy0 + 14) {
        const int side = codeY >= kRightArmy0, slot = codeY - (side ? kRightArmy0 : kLeftArmy0);
        if (H(side).armyTypes[slot] != -1) text = Sprintf(HeroScreenText(world, 1), ArmyName(world, H(side).armyTypes[slot], 2));
    } else if (codeY >= kSkill0 && codeY < kSkill0 + 16) {
        text = skill(codeY >= kSkill0 + 8, (codeY - kSkill0) % 8);
    } else if (codeY >= kLeftArtifact0 && codeY < kLeftArtifact0 + 2 * game::kArtifactSlotCount) {
        const int side = codeY >= kRightArtifact0;
        text = ArtifactRollover(world, H(side).bodyArtifacts[codeY - (side ? kRightArtifact0 : kLeftArtifact0)]);
    } else if (codeY >= kLeftBackpack0 && codeY < kLeftBackpack0 + 10) {
        const int side = codeY >= kRightBackpack0;
        text = ArtifactRollover(world, H(side).backpack[codeY - (side ? kRightBackpack0 : kLeftBackpack0)]);
    }
    // A skill slot past the hero's skills leaves g_text as it was.
    if (codeY >= kSkill0 && codeY < kSkill0 + 16 && (codeY - kSkill0) % 8 >= H(codeY >= kSkill0 + 8).secSkillCount) {
        if (!world.gTextKnown) world.Refuse(__LINE__);
        text = world.gText;
    }
    G(text);
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusText;
    m.text = text.c_str();
    parent->BroadcastMessage(m);
    parent->DrawWindow(false, kStatusBorder, kStatusText);
    if (parent->hd) parent->HdShow(kStatusBorder); else world.ui->wm->UpdateScreen(4, 0x242, 0x2d4, 0x12);
}

bool SodSpEatsSwapClick(const Message& msg, const game::HeroState* left, const game::HeroState* right) {
    if (!mod::SodSpLoaded() || msg.id != kMsgWidget || (msg.codeX != kEvSelect && msg.codeX != kEvDeselect)) return false;
    constexpr int kLeftMarks = 0x1ae, kRightMarks = 0x1b8;
    const auto empty = [&](const game::HeroState* hero, int first) {
        const int slot = msg.codeY - first;
        return slot >= 0 && slot < game::kArmySlotCount && hero && hero->armyCounts[slot] < 1;
    };
    if (empty(left, kLeftMarks) || empty(right, kRightMarks)) return true;
    return msg.qualifier == (kModShift | kModControl) && (empty(left, kLeftArmy0) || empty(right, kRightArmy0));
}

int SwapManager::MainOriginal(Message& msg) {
    int exitFlag = 0;
    const bool rightMouse = (msg.qualifier & kModRight) != 0;
    const bool shift = (msg.qualifier & kModShiftKeys) != 0;
    if (world.host->TurnExpired()) {
        if (world.remoteOn) Transmit(world, net::kRsTradeRequestDone, OtherOwner());
        msg.id = kExecutive;
        msg.codeX = kExecReturnResult;
        return kForward;
    }
    if (world.remoteOn) {
        if (!netHandler || !world.net) {
            world.Refuse(__LINE__);  // m_netMsgHandler is null without a session: a null read
        } else {
            // m_netMsgHandler->checkHandleNet(0, 0): with a popup pump (the game's) through it - the session's
            // current handler, this one while the meeting is open, over the session's synchronised mirror (GF-F09);
            // without one (the stands) directly.
            if (world.netPump)
                world.netPump->CheckHandleNet(0, nullptr);
            else
                netHandler->CheckHandleNet(*world.net, *world.netHost, 0, nullptr);
            if (netHandler->exitRequested) {
                if (IsLeftHero()) Transmit(world, net::kRsTradeRequestDone, OtherOwner());
                exitFlag = 1;
            }
        }
    }
    const bool dragging = state.dragged.id != kNone;
    auto quick = [&] { return rightMouse ? kQuickDialog : kDialog; };
    switch (exitFlag ? -1 : msg.id) {
    case kMsgRightDown:
        if (!rightMouse) {
            Reset();
            Update();
            DrawSwapWin();
        }
        break;
    case kMsgWidget:
        switch (msg.codeX) {
        case kEvDeselect:
            if (!rightMouse) OnWidgetDeselect(msg, exitFlag);
            break;
        case kEvEndDialog:
            if (world.remoteOn && humanPlayerTrade) Transmit(world, net::kRsTradeRequestDone, OtherOwner());
            exitFlag = 1;
            break;
        case kEvSelect:
        case kEvRightSelect: {
            const int id = msg.codeY;
            if (id >= kSkill0 && id < kSkill0 + 16) {
                if (!dragging) {
                    const int side = id >= kSkill0 + 8, nth = (id - kSkill0) % 8;
                    const HeroState& h = H(side);
                    if (nth < h.secSkillCount) {
                        const int s = game::NthSecondarySkill(h, nth);
                        Dialog(G(world.db->secondarySkills[size_t(s)].description[h.secSkill[s] - 1]), quick(), 20,
                               h.secSkill[s] + 3 * s + 2);
                    }
                }
            } else if (id == kHeroLeft || id == kHeroLeft + 1) {
                const int side = id - kHeroLeft;
                if (!dragging && (side ? IsRightHero() : IsLeftHero()) && givingToAlly) {
                    world.host->HeroView(heroes[side], 1, 0, false);
                    Other();
                    DrawSwapWin();
                    Reset();
                    SendHeroUpdate();
                }
            } else if (id >= kLeftArtifact0 && id < kLeftArtifact0 + 2 * game::kArtifactSlotCount) {
                const int side = id >= kRightArtifact0;
                HandleArtifactClick(side, id - (side ? kRightArtifact0 : kLeftArtifact0), rightMouse);
                SendHeroUpdate();
            } else if (id >= kLeftBackpack0 && id < kLeftBackpack0 + 2 * kVisibleBackpackSlots) {
                const int side = id >= kRightBackpack0;
                HandleBackpackClick(side, id - (side ? kRightBackpack0 : kLeftBackpack0), rightMouse);
                SendHeroUpdate();
            } else if (id >= kLeftArmy0 && id < kLeftArmy0 + 2 * game::kArmySlotCount) {
                const int side = id >= kRightArmy0;
                if (!dragging) {
                    HandleMonster(side, id - (side ? kRightArmy0 : kLeftArmy0), rightMouse, shift);
                    SendHeroUpdate();
                }
            } else if (id >= kLeftCount0 && id < kLeftCount0 + 14) {
                const int side = id >= kRightCount0;
                if (!dragging) {
                    HandleMonster(side, id - (side ? kRightCount0 : kLeftCount0), rightMouse, shift);
                    SendHeroUpdate();
                }
            } else if (id == kMoraleLeft || id == kMoraleLeft + 1) {
                if (!dragging) world.host->MoraleInfo(heroes[id - kMoraleLeft], quick()), Other();
            } else if (id == kLuckLeft || id == kLuckLeft + 1) {
                if (!dragging) world.host->LuckInfo(heroes[id - kLuckLeft], quick()), Other();
            } else if (id == kText9Left || id == kText9Left + 1) {
                if (!dragging) {
                    const HeroState& h = H(id - kText9Left);
                    const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *world.levelConstants);
                    if (!next) world.Refuse(__LINE__);
                    Dialog(G(Sprintf(world.General(kTextExperienceDetails), int(h.level), next.value_or(0), h.experience)), quick());
                }
            } else if (id == kText22Left || id == kText22Left + 1) {
                if (!dragging) {
                    const HeroState& h = H(id - kText22Left);
                    const std::optional<int32_t> maxMana = adv::MaxSpellPoints(h, *world.heroTables);
                    if (!maxMana) world.Refuse(__LINE__);
                    Dialog(G(Sprintf(world.General(kTextSpellPointsDetails), Name(h).c_str(), int(h.spellPoints), maxMana.value_or(0))),
                           quick());
                }
            } else if (id == kText27Left || id == kText27Left + 1) {
                if (!dragging) {
                    // swapManager::main reads only the description (QR1-T8).
                    if (const char* text = SpecialtyDescriptionText(world, H(id - kText27Left)))
                        Dialog(G(text), quick());
                    else
                        world.Refuse(__LINE__);  // g_heroSpecificAbilities[id]'s description past the table
                }
            } else if ((id >= kLeftPrimary0 && id < kLeftPrimary0 + game::kPrimarySkillCount) || (id >= kRightPrimary0 && id < kRightPrimary0 + game::kPrimarySkillCount) ||
                       (id >= kStat115 && id < kStat115 + game::kPrimarySkillCount)) {
                if (!dragging) {
                    const int side = id >= kRightPrimary0 ? 1 : 0;
                    const int stat = id >= kStat115 ? id - kStat115 : id >= kRightPrimary0 ? id - kRightPrimary0 : id - kLeftPrimary0;
                    // Inlined here: hero::viewStat GOG 0x4d9990 (the stat's box: its gStatDesc line, icon and value)
                    NormalDialogArgs a;
                    a.text = ArrayText(world.db->texts, 0, stat);
                    a.type = quick();
                    a.y = world.InfoBoxY();
                    a.res1 = stat + 31;
                    a.extra1 = int(uint16_t(PrimarySkill(H(side), stat))) | 0x10000;
                    world.host->NormalDialog(a);
                }
            } else if (id == kRefreshLeft || id == kRefreshRight) {
                if (rightMouse) Dialog(HeroScreenText(world, 32), 4);
            }
            if (!rightMouse && msg.codeY != kNoRefresh) {
                Update();
                DrawSwapWin();
                DrawSelector();
            }
            break;
        }
        }
        break;
    case kMsgMouseMove:
        world.ui->wm->ConvertToHover(msg);
        if (msg.codeY == world.ui->wm->lastHover) return kConsume;
        world.ui->wm->lastHover = msg.codeY;
        SetRolloverText(msg.codeY);
        break;
    }
    // g_chatMan.chatChanged() (changed || chatKilled) or hasOldChat(): the lines into the window's chat text (the
    // old ones killed, 20 lines), then onChatUpdate (inlined): drawSwapWin and update.
    if (advmap::ChatManager* chat = world.chat; chat && world.chatHost &&
        (chat->changed || chat->chatKilled || chat->HasOldChat(*world.chatHost))) {
        chat->UpdateWidget(parent->chatText, true, 20, *world.chatHost);
        DrawSwapWin();
        Update();
    }
    if (exitFlag == 1) {
        msg.id = kExecutive;
        msg.codeX = kExecReturnResult;
        return kForward;
    }
    return kConsume;
}

void RunHeroSwap(ScreenWorld& world, HeroScreenState& state, int leftHero, int rightHero, int& splitArmyMode) {
    SwapManager manager(world, state, leftHero, rightHero);
    manager.splitArmyMode = splitArmyMode; const HdMouseScope mouse(world.ui->input, HdHeroMeeting(*world.ui));
    ExecutiveDialog(world, manager);
    splitArmyMode = manager.splitArmyMode;
}

}  // namespace h3::ui::screens
