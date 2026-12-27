#pragma once
// The combat window: the frame over the battlefield, the chat text and line, the bottom panel (the control bar or the
// tactics placement bar) with the combat log, and the hero and creature info panels. Reference: the original English
// GOG exe (GOG addresses; homm3-decomp combatwindow.cpp and combatcontrolsubwindow.cpp, then the asm and
// Diff_CombatWindow):
//  - TCombatWindow: constructor 0x4721d0, close 0x4728d0, destructor 0x472900, processRightSelect 0x472a50 (with
//    convertID2HelpID), handleWidgetHover 0x472b80 (with setRollover), clearCombatMessages 0x472bf0, showMessages
//    0x472c30, scrollRollover 0x472db0, scrollUp 0x472df0, scrollDown 0x472e40, combatMessage 0x472e90,
//    endPlacementPhase 0x4731f0, drawChatText 0x473290, drawWindow 0x4732f0 (with drawChatEdit), onChatActivate;
//    CCombatChatEdit: onKeyPress 0x472600, onEscape 0x4727f0, updateScreen 0x472850 (sendChat 0x4726b0 is the host's:
//    world.sendChat, see CombatChatEdit's constructor);
//  - type_combat_sub_window 0x46b610 / 0x46bbb0 / disableAllButtons 0x46bf90, TCombatControlSubWindow 0x46bc30 /
//    0x46bed0 / setRollover 0x46bf50, TCombatPlacementSubWindow 0x46c050 / 0x46c210 / disableAllButtons 0x46c290;
//  - TCombatHeroSubWindow 0x46c370 / 0x46cba0 and TCombatCreatureSubWindow 0x46ceb0 / 0x46dbc0 (their update, show
//    and unShow: the addresses sit on our functions, the two panels' methods share the names).
// The panels' values (a hero's skills, morale, luck and mana; a stack's adjusted attack and defense, morale, luck,
// count and spells) come from the battle's logic through HeroPanelValues / CreaturePanelValues.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/database.h"
#include "h3/game/texts.h"
#include "h3/ui/advmap/adv_chat.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

// The widget ids of the combat window.
enum CombatWidgetId : int {
    kCombatBackground = 0x7d0,
    kCombatSurrender = 0x7d1,
    kCombatRetreat = 0x7d2,
    kCombatOptions = 0x7d3,
    kCombatAuto = 0x7d4,
    kCombatRollover = 0x7d5,
    kCombatLogUp = 0x7d6,
    kCombatLogDown = 0x7d7,
    kCombatSpell = 0x7d8,
    kCombatWait = 0x7d9,
    kCombatDefend = 0x7da,
    kCombatPlacementWait = 0x8fc,
    kCombatPlacementDone = 0x7802,
};

// What the window reads outside itself.
struct CombatWindowWorld {
    const game::GameTexts* texts = nullptr;
    int32_t panelPlayer = 0;        // the bar's colours: m_playerIds[m_currentSide], or -1 for the local player
    int32_t localPlayer = 0;        // game::getLocalPlayerGamePos
    bool bothHuman = false;         // m_sideIsAi[0] && m_sideIsAi[1] (+0x54a4: both sides are human): auto is dimmed
    bool quickCombat = false;       // combatManager::isQuickCombat
    bool showIt = true;             // m_combatShowIt
    bool battleOver = false;        // m_battleOver
    advmap::ChatManager* chat = nullptr;  // g_chatMan (drawChatText); null: no chat drawn
    const advmap::ChatHost* chatHost = nullptr;
    advmap::SendChatFn sendChat;    // CCombatChatEdit::sendChat (the cheat codes, the network)
    // normalDialog(text, 4, x, y, ...) of a right click (processRightSelect): the text; the host centres the box by
    // getQuickviewSize GOG 0x4f62a0 (x and y are passed as -1).
    std::function<void(const char* text, int x, int y)> rightClickHelp;
    // g_config's combat information level (0: off). Unset: 0.
    std::function<int32_t()> infoLevel;
    // SoD_SP's panels beside the battle and its archive with their pictures (SoD_SP.lod).
    SodSpPanelSet panels;
    std::string sodSpArchive;

    // HD.UI.Battle.ShowAlwaysHeroInfo in force: unShow (HiHook 0x46c9c0, HD_SOD 0x01048e70) leaves the hero panels.
    bool HeroInfoStays() const;
};

// HD's main handler of the same setting (HD_SOD 0x01048ec0), before the original main on every message but a key: a
// panel is updated and shown when it is not, or when the hero's mana has changed since the last message.
struct HdHeroInfo {
    uint32_t mana[2] = {};  // 0x020cbba4, 0x020cbba8
    static constexpr int kWiderThan = 0x3bb;  // HD installs both hooks on a screen wider than this
    static constexpr int kKeyI = 0x17;
    // shown: the panel's flag, cleared here when the mana changed. True: update and show it.
    bool Refresh(int side, uint16_t manaNow, bool& shown, bool stays);
};

class CombatWindow;

// The bar's picture and places: the original's; HD.Fix.Cosmetic's (its 22 patches of the bars' constructors); the
// pictures of HD's taller bar (HD.UI.Ext.CombatMgr bit 1), 66 lines high.
struct CombatBarLook {
    const char* control;
    const char* placement;
    int buttonY;
    int surrenderX, retreatX, optionsX, autoX, spellX, waitX, defendX;
    int logX, logY;
    int scrollX, scrollUpY, scrollDownY;
    bool tall;

    static CombatBarLook Of(const Ui& ui);
};

// type_combat_sub_window: the bottom bar (0, 556, 800 x 44) with its background and the seven command buttons.
class CombatBarSubWindow : public SubWindow {
public:
    CombatBarSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look, const char* background);
    virtual ~CombatBarSubWindow();
    virtual void SetRollover(const char* text) { (void)text; }
    virtual void DisableAllButtons();
    BitmapBackedTextWidget* rollover = nullptr;  // +0x34 (the control bar's)

protected:
    template <class T>
    T* Add(std::unique_ptr<T> w) {
        T* p = w.get();
        widgets_.push_back(std::move(w));
        return p;
    }
    void AddAll(size_t from);
    Ui& ui_;
    CombatWindow& window_;
    std::vector<std::unique_ptr<Widget>> widgets_;
};

// TCombatControlSubWindow: the bar with the rollover line (the combat log) and its two scroll buttons.
class CombatControlSubWindow : public CombatBarSubWindow {
public:
    CombatControlSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look);
    void SetRollover(const char* text) override;
    FuncButton* logUp = nullptr;
    FuncButton* logDown = nullptr;
};

// TCombatPlacementSubWindow: the tactics phase's bar (wait, end of the placement).
class CombatPlacementSubWindow : public CombatBarSubWindow {
public:
    CombatPlacementSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look);
    void DisableAllButtons() override;
};

// The values a hero panel shows (TCombatHeroSubWindow::update's reads).
struct HeroPanelValues {
    int32_t owner = 0;
    std::string portrait;  // akHeroTraits[portrait].m_large_portrait_name
    int32_t attack = 0, defense = 0, power = 0, knowledge = 0;
    int32_t morale = 0, luck = 0;  // clamped -3..3
    int32_t mana = 0, maxMana = 0;
};
// The values a creature panel shows (TCombatCreatureSubWindow::update's reads).
struct CreaturePanelValues {
    int32_t owner = 0;  // the owner hero's player, or the local player without one
    int32_t type = 0;
    int32_t baseAttack = 0, attack = 0, baseDefense = 0, defense = 0;
    int32_t damageLow = 0, damageHigh = 0, hitPoints = 0;
    int32_t morale = 0, luck = 0;  // clamped
    int32_t count = 0;              // the count override, else the count
    std::vector<int32_t> spells;    // the active spells in casting order (the deque)
    std::vector<int32_t> durations;  // theirs in rounds (SoD_SP loaded)
};

// TCombatCreatureSubWindow::update's reads of a stack: canShoot(0), getAdjustedAttack(0, canShoot) (a shooter shows the
// better of its shooting and melee attack), getAdjustedDefense(0, 1), the creature table's attack and defense, the
// stack's damage and hit points, morale and luck clamped, the shown count, the spell deque. ownerPlayer: the owner
// hero's player (-1: none, the local player's colours). nullopt: what the logic refuses.
std::optional<CreaturePanelValues> CreaturePanelValuesOf(const combat::Battle& b, combat::StackRef r, int32_t ownerPlayer,
                                                         int32_t localPlayer, const combat::CombatContext& c);
// TCombatHeroSubWindow::update GOG 0x46cc10's reads of the side's hero: the owner's colours, the large portrait,
// hero::getPrimarySkill of the four skills (at most 99; at least 0 for attack and defense, 1 for the others),
// getMorale / getLuck(the other hero, on cursed ground, clamped), the mana and getMaxMana. nullopt: no hero, or what
// the logic refuses.
std::optional<HeroPanelValues> HeroPanelValuesOf(const combat::Battle& b, int32_t side, const combat::CombatContext& c,
                                                 const combat::LuckMoraleWorld& w, const game::GameDatabase& db);

// The side panels' texts, morale and luck icons and the hero's spell points: the original's places, the Russian
// MegaPack's (SUPER_RUS.DLL, 0x46c079..0x46d040): wider lines for its longer words.
struct PanelPlaces {
    int textX, textW, iconX, manaY, manaH;
};
inline constexpr PanelPlaces kPanelPlaces[2] = {{9, 60, 47, 165, 30}, {7, 65, 51, 162, 36}};
// The Russian exe's (RUS 0x46cb61, 0x46cb65): the "spell points" label takes two lines, the number is the third. With
// the English height the number is cut off.
inline constexpr PanelPlaces kPanelPlacesRus = {9, 60, 47, 162, 35};

class CombatHeroSubWindow : public SubWindow {
public:
    CombatHeroSubWindow(Ui& ui, const CombatWindowWorld& w, int x, int y, int width, int height, Window* parent);
    ~CombatHeroSubWindow();
    void Update(const HeroPanelValues& v);
    void Show();
    void UnShow();
    void TakeOut();  // of the open window, before it goes
    bool shown = false;
    bool owed = false;  // CombatWindow::ShowOwedPanels
    HeroPanelValues values;

private:
    Ui& ui_;
    const CombatWindowWorld* world_ = nullptr;
    std::vector<std::unique_ptr<Widget>> widgets_;
    BitmapBorder* background_ = nullptr;
    BitmapBorder* portrait_ = nullptr;
    TextWidget *attack_ = nullptr, *defense_ = nullptr, *power_ = nullptr, *knowledge_ = nullptr, *mana_ = nullptr;
    IconWidget *morale_ = nullptr, *luck_ = nullptr;
};

class CombatCreatureSubWindow : public SubWindow {
public:
    CombatCreatureSubWindow(Ui& ui, const CombatWindowWorld& w, int x, int y, int width, int height, Window* parent,
                            int viewLevel);
    ~CombatCreatureSubWindow();
    void Update(const CreaturePanelValues& v);
    void Show();
    void UnShow();
    void TakeOut();
    bool owed = false;
    CreaturePanelValues values;
    // The portrait (m_creatureIcon; the full-stat panel only, else null).
    IconWidget* Portrait() const { return icon_; }
    bool shown = false;
    int viewLevel = 1;
    std::string durationText;  // what SoD_SP's hook left in g_text: the last icon's duration

private:
    Ui& ui_;
    const CombatWindowWorld& world_;
    std::vector<std::unique_ptr<Widget>> widgets_;
    BitmapBorder* background_ = nullptr;
    IconWidget* icon_ = nullptr;
    TextWidget *attack_ = nullptr, *defense_ = nullptr, *damage_ = nullptr, *health_ = nullptr, *count_ = nullptr;
    IconWidget *morale_ = nullptr, *luck_ = nullptr;
    static constexpr int kShownSpells = 3;  // the last spells cast on the stack
    IconWidget* spells_[kShownSpells] = {};
    TextWidget* durations_[kShownSpells] = {};  // SoD_SP loaded: "x<rounds>" over each
    TextWidget* spellText_ = nullptr;
};

// CCombatChatEdit: the chat line under the bar.
class CombatChatEdit : public advmap::ChatEdit {
public:
    CombatChatEdit(Ui& ui, CombatWindow& window);
    int OnKeyPress(Message& msg) override;
    int OnEscape(const Message& msg) override;
    void UpdateScreen() override;
    CombatWindow& window;
};

class CombatWindow : public Window {
public:
    CombatWindow(Ui& ui, CombatWindowWorld& world, bool placement);
    ~CombatWindow() override;
    void Close(bool update) override;
    void HandleWidgetHover(Widget* w) override;
    void DrawWindow(bool update, int lowId, int highId) override;
    bool ProcessRightSelect(const Message& msg);
    void SetRollover(const char* text);
    void ClearCombatMessages();
    void ShowMessages(int32_t start);
    void ScrollRollover(int32_t delta);
    static int ScrollUp(Message& msg);
    static int ScrollDown(Message& msg);
    // combatMessage(text, keep, priority): a passing hint (not kept: shown unless two kept lines are younger than three
    // seconds and it is not urgent) or a line of the log (a '\n' splits it in two when the joined line would wrap).
    void CombatMessage(const char* text, bool keep, bool priority);
    void EndPlacementPhase();
    // The surface has another size (not the original's): the panels beside the field where they stand on it, with world.panels as they are to be
    // now. After the field and the window were drawn: those that were shown are shown again.
    void Resized();
    std::vector<Part> PartsBeside() const override;
    void ShowOwedPanels();
    void DrawChatText(bool update);
    void DrawChatEdit(bool update);
    void OnChatActivate(bool active);

    // HD's hint line under the taller bar (HD_SOD's 0x116b00): the passing hints go there and the log keeps its two
    // lines. Null: the original's bar.
    static constexpr int kCreaturePanels = 4;
    static constexpr int kHintId = 7000;
    BitmapBackedTextWidget* hint = nullptr;
    void SetHint(const char* text);
    // The log's lines as a button that opens the log's window (HD_SOD 0x010cd170..0x010cda60). x, y: a click in the
    // window's coordinates. PressLog: the click is on it (drawn pressed); ReleaseLog: let go on it.
    bool PressLog(int mouseX, int mouseY);
    bool ReleaseLog(int mouseX, int mouseY);

    const CombatBarLook look;
    CombatWindowWorld& world;
    CombatChatEdit* chatEdit = nullptr;   // +0x4c
    TextWidget* chatWidget = nullptr;     // +0x50
    std::vector<std::string> messages;    // +0x54
    int32_t messageCount = 0;             // +0x64: the kept lines shown (at most 2)
    int32_t messageStart = 0;             // +0x68
    uint32_t messageTime = 0;             // +0x6c
    std::unique_ptr<CombatBarSubWindow> bar;  // +0x70
    std::unique_ptr<CombatHeroSubWindow> heroPanels[combat::kSides];
    std::unique_ptr<CombatCreatureSubWindow> creaturePanels[kCreaturePanels];
    std::unique_ptr<SodSpPanels> panels;  // null: neither of them

private:
    void MakePanels();
    bool OverLog(int mouseX, int mouseY);
    std::unique_ptr<Bitmap16> underLog_;  // the log's lines on the screen while they are pressed
};

// HD's window with the whole battle log (HD_SOD 0x010211d0): scrolled to its end, closed by its button, Enter or Esc.
class CombatLogWindow : public Window {
public:
    CombatLogWindow(Ui& ui, const std::vector<std::string>& lines, int localPlayer);
    int HandleMessage(Message& msg) override;
    static bool Closes(Message& msg);  // the message that ends the window, turned into the dialog's end
    TextScroller* text = nullptr;

private:
    bool scrolled_ = false;
};

// combatManager::getControl GOG 0x4782d0's buttons (with the window and its bar): for the computer's turn in auto
// combat (or the solo seat) all dimmed, the auto button lit for a computer side's own auto (m_sideIsAi); for a local
// human's side the bar in its player's colours with surrender (both heroes, not the town's defender), retreat (a hero;
// the defender only from a Stronghold with its escape tunnel, town::hasBuilding(17, second)), options, auto (dimmed when
// both sides are human), and in the placement its two buttons, else the log's scroll, the spell book (no spell this
// round unless the debug flag, a hero wielding the book), wait (not in the second phase) and defend; the window drawn and
// the bar's rectangle updated. Another side: all dimmed. localHuman: game::isLocalHuman of the side's player.
void CombatControlButtons(CombatWindow& w, const combat::Battle& b, bool localHuman,
                          const combat::TownBuildings* defendingTown, const combat::BuildingMasks& masks,
                          const game::HeroTables& tables);

// The combat screen's calls into the window (CombatScreen::window, set while the window lives): drawFrame's chat
// test (CChatManager::chatChanged: changed or killed) and the chat line's rectangle, TCombatWindow::drawChatText(0),
// and drawCreatureAndHeroSubwindows GOG 0x495650 (each shown hero and creature panel drawn without an update).
class CombatWindowLink : public CombatWindowHost {
public:
    explicit CombatWindowLink(CombatWindow& w) : window(w) {}
    bool ChatChanged() override;
    CombatLimits ChatRect() override;
    void DrawChatText() override { window.DrawChatText(false); }
    void DrawSubwindows() override;
    CombatWindow& window;
};

}  // namespace h3::ui
