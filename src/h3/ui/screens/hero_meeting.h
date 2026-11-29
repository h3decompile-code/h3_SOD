#pragma once
// The hero meeting window (homm3-decomp swapmgr.cpp, exec.cpp, remote.h; GOG addresses): TSwapWindow's constructor
// 0x5aaa80 and destructor 0x5ae3c0; swapManager's constructor 0x5ae500, reset 0x5ae5b0, open 0x5ae750, close
// 0x5aed20, drawSelector 0x5aedc0, updateSlot 0x5aef00, updateBackpack 0x5af150, handleMonster 0x5af2b0,
// handleArtifactClick 0x5af590, handleBackpackClick 0x5af990, main 0x5afdf0, setRolloverText 0x5b08b0, swapMons
// 0x5b0da0, update 0x5b0ef0, onWidgetDeselect 0x5b10d0 (and their inlined helpers: updateAllSlots,
// updateBackpackItem, drawSwapWin, viewMon, canModHero, isLeftHero); the chat line CGameChatEdit (0x4021f0 ..
// 0x4022b0) over CChatEdit 0x5541a0; executive::doDialog 0x4b0a10 with mainLoop 0x4b0e40 (the meeting's loop:
// the window manager, then the swap manager); the window part of advManager::heroSwap 0x4aadf0.
// The network trade between two human players (g_remoteOn, world.net / netHost): TSwapWindow::updateArrows 0x5ae430,
// CSwapMgrNetMsgHandler::handleNetMsg 0x5aeb00 (with handleHeroUpdateMsg, onGiveMeStuffMsg, onReceiveFromAlly
// inlined), swapManager::sendHeroUpdate 0x5afbf0 (CHeroUpdateMsg: its implicit destructor 0x5afd70 is the message's
// lifetime), CSwapManagerChatEdit::sendChat 0x5ae370 (the chat's sending is the host's).
// Not modelled: the chat manager's lines, hot-seat games' team rule in canModHero (refused).
// not ported: executive::addManager GOG 0x4b0b20 — the platform's manager list (the meeting's loop runs its own).
// not ported: executive::removeManager GOG 0x4b0bf0 — the platform's manager list (the meeting's loop runs its own).
#include <memory>

#include "h3/net/net_game.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

// CGameChatEdit: a text entry that only reacts (inactive) to the key whose character is KEYCODE_TAB's value, which
// activates it; the active line (chat typing, sending) is not reproduced.
class GameChatEdit : public TextEntry {
public:
    GameChatEdit(ScreenWorld& world, int x, int y, int w, int h, int textSize, const char* text, const char* font,
                 int color, uint32_t justification, const char* background, int backgroundFrame, int id, int style,
                 int readType, int insetX, int insetY)
        : TextEntry(*world.ui, x, y, w, h, textSize, text, font, color, justification, background, backgroundFrame, id,
                    style, readType, insetX, insetY),
          world(world) {}
    int OnKeyPress(Message& msg) override;
    bool IgnoreKey(const Message&) const override { return false; }  // CChatEdit::ignoreKey 0x5543f0
    ScreenWorld& world;
    bool activated = false;
};

class SwapManager;

class SwapWindow : public Window {
public:
    // humanTrade: g_swapManager->m_humanPlayerTrade in a network game (the two arrows and the receive button).
    SwapWindow(ScreenWorld& world, const int heroes[2], SwapManager* trade = nullptr);
    // TSwapWindow::updateArrows GOG 0x5ae430: the arrow toward the side that gives (the local hero's when giving to
    // the ally), the receive button enabled while giving.
    void UpdateArrows(SwapManager& m);
    TextWidget* chatText = nullptr;
    GameChatEdit* chatEdit = nullptr;
    BitmapBorder* leftArrow = nullptr;   // +0x40
    BitmapBorder* rightArrow = nullptr;  // +0x44
    Button* receiveButton = nullptr;     // +0x48
};

// CSwapMgrNetMsgHandler (0x10): the meeting's network messages while it is open.
class SwapNetMsgHandler : public net::NetMsgHandlerBase {
public:
    explicit SwapNetMsgHandler(SwapManager& m) : manager(m) {}
    // CSwapMgrNetMsgHandler::handleNetMsg GOG 0x5aeb00.
    net::NetMsg* HandleNetMsg(net::NetGameState& s, net::NetGameHost& h, net::NetMsg* msg) override;
    SwapManager& manager;
    uint8_t exitRequested = 0;  // +0x0c (m_field0c)
};

class SwapManager : public Manager {
public:
    // left, right: hero indices. state: the hero screen's globals (the dragged artifact is shared).
    SwapManager(ScreenWorld& world, HeroScreenState& state, int left, int right);
    ~SwapManager() override;
    int Open() override;
    void Close() override;
    int Main(Message& msg) override;

    void Reset();
    void Update();
    // swapManager::sendHeroUpdate GOG 0x5afbf0.
    void SendHeroUpdate();
    void HandleHeroUpdateMsg(const net::NetMsg* msg);
    void OnGiveMeStuffMsg();
    void OnReceiveFromAlly();
    bool IsLeftHero() const { return H(0).owner == world.localPlayer; }
    int OtherOwner() const { return H(IsLeftHero() ? 1 : 0).owner; }  // getOtherHero()->m_owner
    void UpdateSlot(int hero, int slot);
    void UpdateAllSlots();
    void UpdateBackpack(int hero);
    void DrawSelector();
    void SetRolloverText(int codeY);

    ScreenWorld& world;
    HeroScreenState& state;
    int heroes[2];
    std::unique_ptr<SwapWindow> parent;
    res::Pcx8Resource* border = nullptr;
    int sourceHero = -1, destinationHero = -1, sourceSlot = -1, destinationSlot = -1, selectionPending = -1;
    bool givingToAlly = true;
    bool humanPlayerTrade = false;  // +0x5c: a network game between two human players
    std::unique_ptr<SwapNetMsgHandler> netHandler;
    int splitArmyMode = 0;  // g_splitArmyMode 0x6a3d08

private:
    game::HeroState& H(int side) const { return world.game->heroes[size_t(heroes[side])]; }
    void DrawSwapWin();
    bool CanModHero(int side) const;
    bool IsRightHero() const { return H(1).owner == world.localPlayer; }
    void UpdateArtifactWidget(int id, int artifact);
    void HandleMonster(int side, int slot, bool rightMouse, bool shift);
    void HandleArtifactClick(int side, int slot, bool rightClick);
    void HandleBackpackClick(int side, int index, bool rightClick);
    void SwapMons();
    void OnWidgetDeselect(Message& msg, int& exitFlag);
    void Dialog(const std::string& text, int type, int res1 = -1, int extra1 = 0, int y = -1);
    // g_text (ScreenWorld::G): a skill's rollover past the hero's skills shows it unchanged.
    const std::string& G(std::string text) { return world.G(std::move(text)); }
    void Other() { world.Unknown(); }
};

// advManager::heroSwap's dialog: the manager, executive::doDialog (the window manager and the manager in one loop;
// the manager opens and closes with it), the manager deleted. g_splitArmyMode lives on in `splitArmyMode`.
void RunHeroSwap(ScreenWorld& world, HeroScreenState& state, int leftHero, int rightHero, int& splitArmyMode);

}  // namespace h3::ui::screens
