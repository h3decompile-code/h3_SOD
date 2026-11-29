#pragma once
// The spellbook window (homm3-decomp spellbookwindow.cpp; GOG addresses): TSpellbookWindow's constructor 0x59bdf0,
// destructor 0x59c8f0, open 0x59c970, gotoPage 0x59c9a0 (with the spell entries' ordering 0x59dbe0), windowHandler
// 0x59d040 (displayNewSchool and convertID2HelpID expanded), getSpellDescription 0x59baa0, reset 0x59ba80; the
// remembered page, school and context (s_lastPage 0x684b40, s_lastContext 0x684b44, s_lastSchool 0x6a34f4, the last
// hero 0x684b48, the hover latch 0x684b4c).
// The page-turn animations (videoPlay when "Animate SpellBook" is on) go to the host.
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
        kSchoolHeading = 236, kSpellName0 = 237, kRollover = 249, kCancel = 0x7801, kPerPage = 12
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
    std::array<int, kPerPage> spellMap{};

private:
    void SetSchool(uint32_t s);
    void SetContext(int c);
    void DisplayNewSchool(int position);
    int ManaCost(int spell) const;
    const game::HeroState& Hero() const { return world.game->heroes[size_t(hero)]; }
    std::array<IconWidget*, kPerPage> levelIcons{}, spellIcons{};
    std::array<TextWidget*, kPerPage> names{};
    IconWidget* heading = nullptr;
    IconWidget* tabs = nullptr;
    BitmapBorder* previous = nullptr;
    BitmapBorder* next = nullptr;
    BitmapBackedTextWidget* rollover = nullptr;
};

// The hero screen's spellbook: TSpellbookWindow(hero, NULL, neither, magic terrain) run modally.
void RunSpellbook(ScreenWorld& world, int hero, int magicTerrain);

}  // namespace h3::ui::screens
