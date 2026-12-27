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
// not ported: FUN_004014b0 GOG 0x4014b0 - open's catch (...) funclet inside 0x401400..0x4014c5: runs only when the
// immersion effect's construction or start throws (the host's force-feedback mouse).
// not ported: open's TImmMouseEffect::TImmMouseEffect GOG 0x4b6dc0 and TImmMouseEffect::start GOG 0x4b6f30, close's
// not ported: TImmMouseEffect::~TImmMouseEffect GOG 0x4b6e40, onSleepChange's start GOG 0x4b6f30 / stop GOG 0x4b6f50 -
// not ported: the immersion mouse is the platform's pointer, like WinMain's initImmMouse GOG 0x4b6890 (h3_game sets up
// no device; h3/av ForceFeedback has the calls, Diff_ForceFeedback; without the hardware every effect is a no-op).
// ui only: heroWindow::open GOG 0x5feae0 and heroWindow::onSleepChange GOG 0x5ff5f0 - open's and onSleepChange's base
// ui only: calls around the immersion effect (the window's opening and the sleep state are the host's window manager's).
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::adv {
struct HdStatusMessage;
}
namespace h3::ui {
class DialogTextSource;
}

namespace h3::ui::advmap {

enum AdvWidgetId : int {
    kMapId = 0, kRadarId = 1, kSelectionWindowId = 2, kKingdomOverviewId = 3, kElevationToggleId = 4, kQuestLogId = 5,
    kSleepId = 6, kMoveId = 7, kCastSpellId = 8, kAdventureOptionsId = 9, kSystemOptionsId = 10, kNextHeroId = 11,
    kEndTurnId = 12, kHeroUpId = 13, kHeroDownId = 14, kTownUpId = 30, kTownDownId = 31, kChatTextId = 37, kChatEditId = 38,
    // The lists' rows: Lists().portrait0 (15..), movement0, mana0, town0, locator0 (h3/ui/layout.h).
    // HD's own buttons beside the long lists (h3/ui/layout.h AdvLists): the adventure options' five actions.
    kViewWorldId = 0x3f, kReplayId = 0x40, kPuzzleId = 0x41, kDigId = 0x42, kScenarioInfoId = 0x43,
    kRolloverTextId = 200, kHelpWidget1001Id = 1001, kHelpWidget1015Id = 1015
};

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

// Block B0 part 3: HD.TE's two type_dialog_icon records (HD_SOD 0x01119d54, 0x01119d4c) as the bottom view's
// constructor hook reads them: +0 the type (-1: no icon), the sprite's name (+8, a String: null when never assigned),
// the caption (+0x18, a String) and the frame (+0x28).
struct HdStatusIconRecord {
    int type = -1;
    bool defNull = true;  // the name String's pointer is null (FUN_010b1520's reset, no set)
    std::string def;
    bool captionNull = true;
    std::string caption;
    int frame = -1;
};

// One widget of HD's layout: its rectangle after the hook and what the hook changed.
struct HdStatusWidget {
    int16_t x = 0, y = 0, width = 0, height = 0;
    uint16_t cleared = 0;  // widget::sendMessage(WIDGET_CLEAR_STATUS, flags): the flags cleared
    bool fontSet = false;  // the font disposed and replaced
    std::string font;
    bool justifySet = false;  // textWidget +0x4c
    uint32_t justify = 0;
    bool textSet = false;  // textWidget's setText (vtable +0x34)
    std::string text;
    bool spriteSet = false;  // iconWidget's sprite disposed and replaced, the frame (+0x34) written
    std::string sprite;
    int frame = 0;
};

// HdStatusLayout's input: the view's rectangle, the type, HD's records and the original constructor's three widgets
// after its res = 0 run (absolute rectangles: TSubWindow::addWidget has moved them).
struct HdStatusInput {
    int x = 0, y = 0, width = 0, height = 0;  // TSubWindow +4..+0x10
    int type = -1;
    HdStatusIconRecord icons[2];
    HdStatusWidget text, icon, quantity;  // 0x834 (the message), 0x837 (resour82.def), 0x836 (the amount)
    std::string quantityFont = "smalfont.fnt";  // the amount's font, whose name the second caption is made with
    // ResourceManager::GetSprite(name)'s width (+0x30) and height (+0x34); false: no sprite (HD reads through null).
    std::function<bool(const std::string& name, int& width, int& height)> spriteSize;
};

struct HdStatusLayoutResult {
    bool hd = false;            // the type is outside 0..6: HD's layout (else the original constructor's)
    bool refused = false;       // HD reads through a null pointer (a missing sprite, a null name)
    bool fillCaption = false;   // icon 0's caption was null: " " assigned to the record
    HdStatusWidget text, icon, quantity;
    bool second = false;        // the second icon's two widgets were made
    // new iconWidget(0, 0, 0, 0, 0x839, name, frame, 0, 0, 0, 0x10) and its final state
    std::string secondSprite;
    int secondFrame = 0;
    HdStatusWidget secondIcon;
    // new textWidget(0, 0, 1, 1, caption, the amount's font, 1, 0x838, 1, 0, 0) and its final state
    bool secondCaptionNull = true;
    std::string secondCaption, secondFont;
    HdStatusWidget secondText;
};

// TBottomViewResourceMessage's HiHook 0x450ef0 -> HD_SOD 0x010b20a0 (HD.TE, always installed: Options::Hd::loaded).
// Types 0..6: the original constructor. Else the original constructor with res = 0, quantity = 0, then HD's layout:
// type -1 the message alone in tiny.fnt (colour 5), the icons hidden; otherwise icon 0 (and icon 1 beside it) under
// the message with the captions under them, type 0x3f0 icon 0's caption as the message, 0x7d9 the caption across the
// view and the icon hidden.
HdStatusLayoutResult HdStatusLayout(const HdStatusInput& in);
constexpr int kHdStatusSecondIconId = 0x839, kHdStatusSecondTextId = 0x838;
constexpr int kHdStatusTypeCaptionAsText = 0x3f0, kHdStatusTypeCaptionAcross = 0x7d9;

class BottomViewResourceMessage : public BottomView {
public:
    BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity, const std::string& message);
    // HD.TE's hook (Options::Hd::loaded): with a type outside 0..6, HD's layout over the records (icon 0's caption
    // may be filled with " ").
    BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity, const std::string& message,
                              HdStatusIconRecord* hdIcons);

private:
    void Build(int res, int quantity, const std::string& message);
    void ApplyHd(int type, HdStatusIconRecord* hdIcons);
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
    void Draw() const override;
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
    bool ShowHdMovement(int id);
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
    // The mouse wheel over the towns' list (HD's HD.UI.Ext.AdvMgr): one step, up for a positive delta. False: not there.
    bool Wheel(int mx, int my, int delta);
    // The rollover line set, drawn and updated (processHover's drawRolloverText; h3_game's).
    void SetRolloverLine(const char* text);
    // The same while a window over the map keeps this one's widgets asleep (they take no message then).
    void SetRolloverLineAsleep(const char* text);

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
    std::vector<BitmapBorder*> heroPortraits;  // +0x70 (5; HD's 8)
    std::vector<BitmapBorder*> heroLocators;   // +0x84
    std::unique_ptr<BottomView> bottomView;  // +0x98

private:
    void AddTownArrows();
    void AddLists();        // the heroes' four rows, the towns' row and their arrows
    void PlaceLongLists();  // HD's 8 heroes and 7 towns
    void PlaceForLayout();  // the widgets' places on a screen larger than 800x600
    map::PlayerState& LocalPlayer() const;
    int PlayerHero(int index) const;  // playerData::m_heroes[index] (past the array the record's next fields; -1: refused)
    int RowHero(int row) const;       // the hero of the list's row (HD's eight rows do not scroll)
    void ShowCurrentHeroFrame();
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
    // Block B0 part 3 (Options::Hd::loaded): HD.TE's two icon records, which the resource message's constructor hook
    // reads for a type outside 0..6 (HD's statics: they keep the last status line's icons).
    HdStatusIconRecord hdIcons[2];
};
// Block B0 part 3: HD.TE's status(text, type, value, ms) FUN_010b1fe0 - +0x398 = BOTTOM_VIEW_RESMSG, +0x39c = now +
// ms, +0x3a0 = type, +0x3a4 = value, +0x3a8 = text, updBottomView(1, 1, 1) - with the records already set in s.hdIcons.
void HdStatus(BottomViewState& s, AdvWindow& win, const std::string& text, int type, int value, int ms);
// HD's records as 0x010b2870 / 0x010b3080 leave them for a status line: FUN_010b1520's reset, type_dialog_icon::set
// (DialogIcon::Set) where the line set the icon, then the handler's own writes (sprite, frame, caption). False: Set
// reads past a name table (the caller refuses).
bool MakeHdStatusRecords(Ui& ui, const adv::HdStatusMessage& m, const res::Font& smallFont, DialogTextSource* texts,
                         HdStatusIconRecord out[2]);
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
