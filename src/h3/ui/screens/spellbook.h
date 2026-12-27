#pragma once
// The spellbook window (homm3-decomp spellbookwindow.cpp; GOG addresses): TSpellbookWindow's constructor 0x59bdf0,
// destructor 0x59c8f0, open 0x59c970, gotoPage 0x59c9a0 (with the spell entries' ordering 0x59dbe0), windowHandler
// 0x59d040 (displayNewSchool and convertID2HelpID expanded), getSpellDescription 0x59baa0, reset 0x59ba80; the
// remembered page, school and context (s_lastPage 0x684b40, s_lastContext 0x684b44, s_lastSchool 0x6a34f4, the last
// hero 0x684b48, the hover latch 0x684b4c).
// The page-turn animations (videoPlay when "Animate SpellBook" is on) go to the host.
// ui only: heroWindow::open GOG 0x5feae0 - open's base call (the window's opening: the window manager's AddWindow)
#include <array>
#include <string>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

enum SpellContext : int { kContextInvalid = -1, kContextCombat = 0, kContextAdventure = 1, kContextNeither = 2 };

class SpellbookWindow : public AdvPopup {
public:
    enum : int {
        kBackground = 200, kSpellLevel0 = 201, kSpell0 = 213, kSchoolTabs = 225, kAirSchool = 226, kAllSchool = 230,
        kCombatSpells = 231, kAdventureSpells = 232, kSpellPoints = 233, kPreviousPage = 234, kNextPage = 235,
        kSchoolHeading = 236, kSpellName0 = 237, kRollover = 249, kCancel = 0x7801, kPerPage = 12,
        // HD.UI.Ext.SpellBook (mod::Options::Hd::spellBook): 24 slots per spread, the slots' widgets renumbered.
        kHdPerPage = 24, kHdSpellLevel0 = 0x5c9, kHdSpell0 = 0x1d5, kHdSpellName0 = 0x2ed, kMaxPerPage = kHdPerPage
    };
    // The hero is an index into the game's heroes; enemyTypes: the opposing army's creature types (null outside
    // combat); magicTerrain: the magic ground under the hero.
    SpellbookWindow(ScreenWorld& world, int hero, const int32_t* enemyTypes, int context, int magicTerrain);
    ~SpellbookWindow() override;
    int WindowHandler(Message& msg) override;
    void GotoPage(int page);
    std::string SpellDescription(int spell, bool rollover) const;

    int allowedContext;
    int hero;
    const int32_t* enemyTypes;
    int magicTerrain;
    uint32_t school = 0;
    uint32_t contextMask = 0;
    int page = 0;
    // The slots' spells (-1: empty). With HD's book the image keeps them as bytes (TSpellbookWindow +0x7c, 24 of
    // them), so an empty slot reads 255 there: kept as such here.
    std::array<int, kMaxPerPage> spellMap{};
    // The book's mode, fixed at construction: HD's 24-slot book (perPage 24) or the original's (12).
    bool hdBook = false;
    int perPage = kPerPage;
    int spell0 = kSpell0;  // the first slot's spell icon id

private:
    void SetSchool(uint32_t s);
    void SetContext(int c);
    void DisplayNewSchool(int position);
    int ManaCost(int spell) const;
    const game::HeroState& Hero() const { return world.game->heroes[size_t(hero)]; }
    void HdLayout();
    void QuickSpellKey(const Message& msg);  // SoD_SP's quick spells: a digit over a spell
    std::array<IconWidget*, kMaxPerPage> levelIcons{}, spellIcons{};
    std::array<TextWidget*, kMaxPerPage> names{};
    IconWidget* heading = nullptr;
    IconWidget* tabs = nullptr;
    BitmapBorder* previous = nullptr;
    BitmapBorder* next = nullptr;
    BitmapBackedTextWidget* rollover = nullptr;
};

// SoD_SP's Lang texts of SpellDetails (Lang\eng.json / rus.json, section "spells"; SoD_SP 0x10066908, 12 strings in
// this order), in the game's code page; the host sets the game's language (app.cpp), SoD_SP's English by default.
struct SodSpSpellTexts {
    std::string elementals = "\nSummons %d Elementals.", cure = "\nHeals %d Hit Points.",
                hypnotize = "\nControl up to %d Hit Points.", resurrection = "\nRestore %d Hit Points.",
                visions = "\nRange: %d tiles",
                flyWaterWalk = "\nDistance traveled may be up to %d%% of normal movement.",
                increase = "\nIncreased by: %d", reduce = "\nReduced by: %d",
                reduceByPercentage = "\nReduction of: %d%%", dimensionDoorTownPortal = "\nMovement points cost: %d",
                sacrifice = "\nAdds %d hit points to every sacrificed creature.",
                fireShield = "\nReturns %d%% of base damage.";
};
SodSpSpellTexts& SodSpSpellText();

// TSpellbookWindow::getSpellDescription GOG 0x59baa0 for a hero standing on magicTerrain (the window's +0x6c), with
// SoD_SP's SpellDetails when mod::Current().sodsp.spellDetails (the HD stand compares it: HdUi_SodSpSpellDetails).
std::string SpellDescriptionOf(ScreenWorld& world, const game::HeroState& hero, int spell, bool rollover,
                               int magicTerrain);

// The constructor's tables, the original's and HD.UI.Ext.SpellBook's (the HD stand compares HD's with the patched
// image: HdUi_SpellBook*). A grid: the 2 x (rows x columns) slots of one widget kind, page 0 then page 1, rows
// outer, columns inner; each page's ids from firstId[page].
struct SpellbookGrid {
    int firstId[2], column[2], columnEnd[2], row, rowEnd, step;
};
struct SpellbookLayout {
    SpellbookGrid levels, icons, names;  // the level icons, the spell icons (78 x 65), the names (step x 36)
    const char* picture;                 // the background (620 x 595 at construction)
    bool playerColors;                   // the background takes the owner's colours
    const char* statusBar;               // the rollover text's picture
    int statusRect[4];                   // x, y, w, h
};
const SpellbookLayout& SpellbookLayoutOf(bool hd);
// HD's constructor hook's moves, in its order (an id may come twice; the last place stays).
struct SpellbookMove {
    int id, x, y;
};
constexpr int kSpellbookHdMoveCount = 15;
const SpellbookMove* SpellbookHdMoves();

// The hero screen's spellbook: TSpellbookWindow(hero, NULL, neither, magic terrain) run modally.
void RunSpellbook(ScreenWorld& world, int hero, int magicTerrain);

// TSpellbookWindow::reset GOG 0x59ba80 (game::resetGame, a new game or the next scenario; not a loaded save): the
// school 0, the page, the context and the last hero -1; the hover latch is kept.
void ResetSpellbookMemory(SpellbookMemory& memory);

}  // namespace h3::ui::screens
