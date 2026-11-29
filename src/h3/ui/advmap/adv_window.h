#pragma once
// The adventure window's frame (homm3-decomp adventuremapwindow.cpp, bottomviewsubwindow.cpp and advmgr.cpp; GOG
// addresses).
//   TAdventureMapWindow (0xa0 bytes): constructor 0x401510, destructor 0x402b10, open 0x401400 / close 0x4014d0 /
//   onSleepChange 0x4040b0 (the immersion mouse effect: the host's), animateBottomView 0x402b90, drawBottomView
//   0x402bc0, setBottomView 0x402c10, convertID2HelpID 0x402c50, processRightSelect 0x402e70, processHover 0x403010
//   (the hover latch g_lastAdventureHover 0x65f228), doHeroKnob 0x403220, doTownKnob 0x403280, updateHeroLocators
//   0x4032e0, updateTownLocators 0x403420, updateHeroLocator 0x403560, updateTownLocator 0x4037a0, highlightLocators
//   0x4038c0, updateQuestLogButton 0x4039b0, updateSleepButton 0x403ba0, updateSpellButton 0x403bf0,
//   setElevationToggleImage 0x403c40 (its last level 0x65f234), setSleepImage 0x403cc0 (its last image 0x65f240),
//   clearBottomView 0x403ee0, updateResourceDisplay 0x403f00, drawChatText 0x403f20, updateButtons 0x403f60 (with
//   setAdvWinButtonPalette inlined).
//   The bottom views (type_bottom_view_window, a TSubWindow at 614, 400, 176 x 166): the base destructor 0x450d50,
//   TBottomViewNewTurn 0x450dd0 (animate 0x4511a0), TBottomViewResourceMessage 0x451220, TBottomViewMessage 0x451820,
//   TBottomViewHero 0x451ab0, TBottomViewTown 0x4521f0, TBottomViewKingdom 0x452b80, TBottomViewEnemyTurn 0x453250
//   (animate 0x4536f0, sumMobility inlined); the derived destructors 0x451120, 0x4517a0, 0x451a30, 0x452170,
//   0x452b00, 0x4531d0, 0x453670 are the base's.
//   advManager's bottom view state: overrideBottomView 0x415d60, updBottomView 0x415de0, updBottomViewEnemyTurn
//   0x415f20, updBottomViewNewTurn 0x415fb0, bvResMsg 0x416060, updBottomViewResMsg 0x416160, bvMessage 0x416210,
//   updBottomViewMessage 0x4162f0, updBottomViewKingdom 0x4163a0, updBottomViewHero 0x416450, updBottomViewTown
//   0x4164f0.
//
// The window draws the game it is given (screens::ScreenWorld: the game, the tables, the session's players); the
// quick views (advManager::heroQuickView 0x416590 / townQuickView 0x4167a0), the quest log's quest test (the seer
// huts' and quest guards' questActiveforPlayer), the sounds and the cheat scanner are the host's.
#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::ui::advmap {

enum AdvWidgetId : int {
    kMapId = 0, kRadarId = 1, kSelectionWindowId = 2, kKingdomOverviewId = 3, kElevationToggleId = 4, kQuestLogId = 5,
    kSleepId = 6, kMoveId = 7, kCastSpellId = 8, kAdventureOptionsId = 9, kSystemOptionsId = 10, kNextHeroId = 11,
    kEndTurnId = 12, kHeroUpId = 13, kHeroDownId = 14, kHero0Id = 15, kHeroMovement0Id = 20, kHeroMana0Id = 25,
    kTownUpId = 30, kTownDownId = 31, kTown0Id = 32, kChatTextId = 37, kChatEditId = 38, kHeroLocator0Id = 39,
    kRolloverTextId = 200, kHelpWidget1001Id = 1001, kHelpWidget1015Id = 1015
};
constexpr int kHeroButtons = 5, kTownButtons = 5;

class AdvWindowHost {
public:
    virtual ~AdvWindowHost() = default;
    // advManager::heroQuickView(hero, x, y, shadow) / townQuickView(town, x, y, shadow): the quick windows.
    virtual void HeroQuickView(int hero, int x, int y, bool shadow) = 0;
    virtual void TownQuickView(int town, int x, int y, bool shadow) = 0;
    // The quest log button's test: a seer hut or a quest guard whose quest is active for the player.
    virtual bool QuestActive(int player) = 0;
    // launchSample(name, time, channel): the new day's sound.
    virtual void LaunchSample(const char* name, int time, int channel) = 0;
    // checkAdvCheatCode 0x402450 (single player only; may replace the line with the cheater's text) and the global
    // sendChat (h3/ui/advmap/adv_chat.h, with the game's names): the adventure editor's sendChat.
    virtual void CheckCheatCode(std::string& line) = 0;
    virtual void SendChat(const char* text, int toWho) = 0;
};

// The adventure window's globals besides the screens' world.
struct AdvWindowWorld {
    screens::ScreenWorld* sw = nullptr;
    AdvWindowHost* host = nullptr;
    int32_t completeDrawAllCells = 0;  // g_completeDrawAllCells 0x699538
    int32_t lastHover = -1;            // g_lastAdventureHover 0x65f228
    int32_t elevationLevel = -1;       // setElevationToggleImage's previousLevel 0x65f234
    int32_t sleepImage = -1;           // setSleepImage's previousImage 0x65f240
    // The game's fields the bottom views read: the dead players (game+0x1f636) and the teams (map header +0x0d).
    std::array<uint8_t, 8> isDead{};
    std::array<int8_t, 8> teams{};
    // The adventure editor's sendChat: g_game->isMultiplayer, g_remoteOn; "gosolo" writes these (and g_config's
    // combat and walk settings, returned in goSoloConfig).
    bool multiplayer = false;
    int32_t remoteOn = 0;
    uint8_t* mapVisibilityBit = nullptr;  // g_mapVisibilityBit
    uint8_t goSolo = 0;                   // g_goSolo
    int32_t soloPos = 0;                  // g_soloPos
    bool goSoloConfig = false;            // the preferences were set
};

class AdvWindow;

// type_bottom_view_window: the frame's lower right panel.
class BottomView : public SubWindow {
public:
    BottomView(AdvWindowWorld& w, AdvWindow* parent);
    virtual ~BottomView();
    virtual void Animate() {}
    // Adds the view's widgets to the window in their order (each constructor's tail).
    void AddAll();
    template <class T>
    T* Push(std::unique_ptr<T> w) {
        T* p = w.get();
        owned.push_back(std::move(w));
        return p;
    }
    AdvWindowWorld& world;
    std::vector<std::unique_ptr<Widget>> owned;  // m_widgets
    // Set when the view met what the port does not reproduce (a current hero or town past the lists).
    bool refused = false;
};

class BottomViewNewTurn : public BottomView {
public:
    explicit BottomViewNewTurn(AdvWindowWorld& w, AdvWindow* parent);
    void Animate() override;
    IconWidget* icon = nullptr;
    TextWidget* text = nullptr;  // m_backdrop
    int frame = 0;
    int frameDelay = 100;
    uint32_t lastStepTime = 0;
};

class BottomViewResourceMessage : public BottomView {
public:
    BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity, const std::string& message);
};

class BottomViewMessage : public BottomView {
public:
    BottomViewMessage(AdvWindowWorld& w, AdvWindow* parent, const std::string& message);
};

class BottomViewHero : public BottomView {
public:
    explicit BottomViewHero(AdvWindowWorld& w, AdvWindow* parent);
};

class BottomViewTown : public BottomView {
public:
    explicit BottomViewTown(AdvWindowWorld& w, AdvWindow* parent);
};

class BottomViewKingdom : public BottomView {
public:
    explicit BottomViewKingdom(AdvWindowWorld& w, AdvWindow* parent);
};

class BottomViewEnemyTurn : public BottomView {
public:
    explicit BottomViewEnemyTurn(AdvWindowWorld& w, AdvWindow* parent);
    void Animate() override;
    IconWidget* crest = nullptr;
    IconWidget* sand = nullptr;
    IconWidget* hourGlass = nullptr;
    int frame = 0;
    int frameDelay = 50;
    int step = 0;
    int lastPlayerPos = 0;
    std::array<int, 8> mobility{};
    uint32_t lastStepTime = 0;

private:
    int SumMobility(int player);
};

// CAdventurMapChatEdit: the chat edit of the window, whose sendChat runs the cheat scanner and "gosolo".
class AdvChatEdit : public ChatEdit {
public:
    AdvChatEdit(AdvWindowWorld& w, Ui& ui);
    AdvWindowWorld& world;
};

class AdvWindow : public Window {
public:
    explicit AdvWindow(AdvWindowWorld& w);
    ~AdvWindow() override;

    void AnimateBottomView(bool inBackground);
    void DrawBottomView(bool update);
    void SetBottomView(std::unique_ptr<BottomView> view);
    void ClearBottomView() { bottomView.reset(); }
    static int ConvertId2HelpId(int id);
    // processRightSelect(msg): the quick views of the heroes and towns, else the widget's help popup.
    bool ProcessRightSelect(int id);
    bool ProcessHover(int hx, int hy);
    void DoHeroKnob(bool up);
    void DoTownKnob(bool up);
    void UpdateHeroLocators(int top, bool drawWin, bool update);
    void UpdateTownLocators(int top, bool drawWin, bool update);
    void UpdateHeroLocator(int which, bool drawWinSect, bool update);
    void UpdateTownLocator(int which, bool drawWinSect, bool update);
    void HighlightLocators(bool update);
    void UpdateQuestLogButton(bool update);
    // thisHero: the hero (any non-null hero in the original) or -1.
    void UpdateSleepButton(int thisHero);
    void UpdateSpellButton(int thisHero);
    bool SetElevationToggleImage(int level);
    void SetSleepImage(int image);
    void UpdateResourceDisplay(bool draw, bool update);
    void DrawChatText(bool update);
    void UpdateButtons(bool draw, bool update);
    // The rollover line set, drawn and updated (processHover's drawRolloverText; h3_game's).
    void SetRolloverLine(const char* text);

    AdvWindowWorld& world;
    Widget* radarWidget = nullptr;           // +0x4c
    Widget* mapWidget = nullptr;             // +0x50
    TextWidget* chatTextWidget = nullptr;    // +0x54
    AdvChatEdit* chatEdit = nullptr;         // +0x58
    std::unique_ptr<screens::ResourceDisplay> resourceDisplay;  // +0x5c
    BitmapBackedTextWidget* rolloverTextWidget = nullptr;       // +0x60
    int topHero = 0;                         // +0x64
    int topTown = 0;                         // +0x68
    uint8_t animateInBackground = 0;         // +0x6c
    std::array<BitmapBorder*, kHeroButtons> heroPortraits{};  // +0x70
    std::array<BitmapBorder*, kHeroButtons> heroLocators{};   // +0x84
    std::unique_ptr<BottomView> bottomView;  // +0x98

private:
    map::PlayerState& LocalPlayer() const;
    int PlayerHero(int index) const;  // playerData::m_heroes[index] (past the array the record's next fields; -1: refused)
    int PlayerTown(int index) const;  // playerData::m_townIds[index]
    void SetText(int id, const char* text);
};

// The window's help texts: Help.txt's adventure block (g_adventureWindowHelp 0x6a56e0, 27 rows).
const char* AdvHelpText(const screens::ScreenWorld& w, int helpId, bool rclick);

// advManager's bottom view state (+0x394..+0x3a8) and its updates.
struct BottomViewState {
    enum Type { kDefault = 0, kNewTurn = 1, kKingdom = 2, kHero = 3, kTown = 4, kEnemyTurn = 5, kResMsg = 6, kMessage = 7, kOff = 8 };
    int type = kDefault;       // +0x394
    int override_ = kDefault;  // +0x398
    uint32_t deadline = 0;     // +0x39c
    int resourceType = 0;      // +0x3a0
    int resourceQuantity = 0;  // +0x3a4
    std::string message;       // +0x3a8
};
void OverrideBottomView(BottomViewState& s, AdvWindowWorld& w, int view, int time);
void UpdBottomView(BottomViewState& s, AdvWindow& win, bool forceUpdate, bool drawWindow, bool update);
bool UpdBottomViewEnemyTurn(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewNewTurn(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewResMsg(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewMessage(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewKingdom(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewHero(BottomViewState& s, AdvWindow& win, bool forceUpdate);
bool UpdBottomViewTown(BottomViewState& s, AdvWindow& win, bool forceUpdate);
void BvResMsg(BottomViewState& s, AdvWindow& win, const char* msg, int resType, int resQty);
void BvMessage(BottomViewState& s, AdvWindow& win, const char* msg);

}  // namespace h3::ui::advmap
