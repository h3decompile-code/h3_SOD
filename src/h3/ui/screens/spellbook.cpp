#include "h3/ui/screens/spellbook.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "h3/adv/hero_magic.h"
#include "h3/combat/damage.h"
#include "h3/game/hero_skills.h"

namespace h3::ui::screens {

namespace {
constexpr uint32_t kSchoolAll = 15;
constexpr int kSchoolCount = 4;
constexpr uint32_t kCombatMask = 1, kAdventureMask = 2, kDamageSpell = 0x200;  // SpellInfo::flags
constexpr int kSpellCount = 70;  // hero::NUM_SPELLS
constexpr int kHelpBlockSpellbook = 10, kSpellPower = content::Raw(content::PrimarySkill::SpellPower);
// genrltxt.txt lines.
constexpr int kTextLevelOne = 173, kTextInsufficient = 207, kTextDamageFormat = 344, kTextSpellPoints = 388;
// g_levelSprites 0x641d94, g_schoolToTab 0x641da4, g_tabToSchool 0x641db8.
const char* const kLevelSprites[4] = {"SPLEVA.def", "SPLEVF.def", "SPLEVW.def", "SPLEVE.def"};
constexpr int kSchoolToTab[5] = {0, 2, 3, 1, 4};
constexpr int kTabToSchool[5] = {0, 3, 1, 2, 4};

int PositionFromSchool(uint32_t mask) {
    if (mask == kSchoolAll) return kSchoolCount;
    for (int p = 0; p < kSchoolCount; ++p)
        if (mask & (1u << p)) return p;
    return 0;
}
uint32_t SchoolFromPosition(int p) { return p < kSchoolCount ? 1u << p : kSchoolAll; }

// getLevelString: the spell's level label (genrltxt.txt 173..177).
const char* LevelString(const ScreenWorld& w, int spell) { return w.General(kTextLevelOne + w.db->spells[size_t(spell)].level - 1); }

int ConvertIdToHelp(int id) {
    switch (id) {
    case SpellbookWindow::kPreviousPage: return 0;
    case SpellbookWindow::kNextPage: return 1;
    case SpellbookWindow::kAdventureSpells: return 2;
    case SpellbookWindow::kCombatSpells: return 3;
    case SpellbookWindow::kAirSchool: return 4;
    case SpellbookWindow::kAirSchool + 1: return 5;
    case SpellbookWindow::kAirSchool + 2: return 6;
    case SpellbookWindow::kAirSchool + 3: return 7;
    case SpellbookWindow::kAllSchool: return 8;
    case SpellbookWindow::kSpellPoints: return 9;
    case SpellbookWindow::kCancel: return 10;
    }
    return -1;
}

struct Entry {
    int id;
    uint32_t school;
    int mastery;
};
}  // namespace

SpellbookWindow::SpellbookWindow(ScreenWorld& w, int h, const int32_t* enemy, int context, int terrain)
    : AdvPopup(w, 90, 2, 620, 595, 0x12), allowedContext(context), hero(h), enemyTypes(enemy), magicTerrain(terrain) {
    SpellbookMemory& mem = world.spellbook;
    const game::HeroState& hs = Hero();
    if (hs.id != mem.lastHeroId) {
        mem.lastPage = -1;
        mem.lastSchool = 0;
        mem.lastContext = kContextInvalid;
        mem.lastHeroId = hs.id;
    }
    Ui& u = *w.ui;
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 620, 595, kBackground, "Spelback.pcx", 0x800));
    background->SetPlayerColors(hs.owner >= 0 ? hs.owner : w.localPlayer);
    int id = kSpellLevel0, k = 0;
    for (int side = 0; side < 2; ++side)
        for (int row = 89; row < 377; row += 96)
            for (int column = side ? 333 : 117; column < (side ? 505 : 289); column += 86)
                levelIcons[size_t(k++)] = Own(std::make_unique<IconWidget>(u, column, row, 78, 65, id++, nullptr, 0, 0, false, 0, 0x10));
    id = kSpell0;
    k = 0;
    for (int side = 0; side < 2; ++side)
        for (int row = 89; row < 377; row += 96)
            for (int column = side ? 333 : 117; column < (side ? 505 : 289); column += 86)
                spellIcons[size_t(k++)] = Own(std::make_unique<IconWidget>(u, column, row, 78, 65, id++, "spells.def", 0, 0, false, 0, 0x10));
    id = kSpellName0;
    k = 0;
    for (int side = 0; side < 2; ++side)
        for (int row = 154; row < 442; row += 96)
            for (int column = side ? 329 : 113; column < (side ? 501 : 285); column += 86)
                names[size_t(k++)] = Own(std::make_unique<TextWidget>(u, column, row, 86, 36, nullptr, "tiny.fnt", 1, id++, 1, 0, 8));
    heading = Own(std::make_unique<IconWidget>(u, 117, 74, 160, 96, kSchoolHeading, "schools.def", 0, 0, false, 0, 0x10));
    tabs = Own(std::make_unique<IconWidget>(u, 524, 88, 83, 294, kSchoolTabs, "SpelTab.def", 0, 0, false, 0, 0x10));
    Own(std::make_unique<Border>(u, 523, 87, 83, 43, kAirSchool, 1));
    Own(std::make_unique<Border>(u, 523, 205, 83, 43, kAirSchool + 1, 1));
    Own(std::make_unique<Border>(u, 523, 268, 83, 43, kAirSchool + 2, 1));
    Own(std::make_unique<Border>(u, 523, 145, 83, 43, kAirSchool + 3, 1));
    Own(std::make_unique<Border>(u, 523, 329, 83, 43, kAllSchool, 1));
    previous = Own(std::make_unique<BitmapBorder>(u, 97, 77, 33, 39, kPreviousPage, "SpelTrnL.pcx", 0x800));
    next = Own(std::make_unique<BitmapBorder>(u, 487, 74, 29, 32, kNextPage, "SpelTrnR.pcx", 0x800));
    Own(std::make_unique<Border>(u, 219, 404, 37, 47, kCombatSpells, 1));
    Own(std::make_unique<Border>(u, 353, 405, 35, 41, kAdventureSpells, 1));
    const std::string mana = std::to_string(hs.spellPoints);
    Own(std::make_unique<TextWidget>(u, 417, 405, 36, 45, mana.c_str(), "smalfont.fnt", 7, kSpellPoints, 5, 0, 8));
    Own(std::make_unique<Border>(u, 478, 407, 35, 42, kCancel, 1));
    rollover = Own(std::make_unique<BitmapBackedTextWidget>(u, 8, 569, 605, 19, nullptr, "smalfont.fnt", "spelroll.pcx", 1,
                                                            kRollover, 1, 8));
    for (Widget* wd : widgets) AddWidget(wd, -1);

    if (context == kContextNeither) {
        if (mem.lastContext != kContextInvalid) {
            SetContext(mem.lastContext);
            SetSchool(mem.lastSchool);
            tabs->SetIconFrame(PositionFromSchool(mem.lastSchool));
            GotoPage(mem.lastPage);
        } else {
            SetContext(kContextAdventure);
            SetSchool(kSchoolAll);
            tabs->SetIconFrame(PositionFromSchool(kSchoolAll));
            GotoPage(0);
        }
    } else if (mem.lastContext == context) {
        SetContext(context);
        SetSchool(mem.lastSchool);
        tabs->SetIconFrame(PositionFromSchool(mem.lastSchool));
        GotoPage(mem.lastPage);
    } else {
        SetContext(context);
        SetSchool(kSchoolAll);
        tabs->SetIconFrame(PositionFromSchool(kSchoolAll));
        GotoPage(0);
    }
}

SpellbookWindow::~SpellbookWindow() = default;

void SpellbookWindow::SetSchool(uint32_t s) {
    school = s;
    world.spellbook.lastSchool = s;
}

void SpellbookWindow::SetContext(int c) {
    contextMask = c == kContextAdventure ? kAdventureMask : kCombatMask;
    world.spellbook.lastContext = c;
}

int SpellbookWindow::ManaCost(int spell) const {
    const std::optional<int32_t> cost = adv::SpellCost(Hero(), spell, enemyTypes, magicTerrain, *world.heroTables);
    if (!cost) world.Refuse(__LINE__);
    return cost.value_or(0);
}

std::string SpellbookWindow::SpellDescription(int spell, bool roll) const {
    const game::SpellInfo& traits = world.db->spells[size_t(spell)];
    const std::optional<int32_t> level = adv::SpellExpertise(Hero(), spell, magicTerrain, *world.heroTables);
    if (!level) world.Refuse(__LINE__);
    const int mastery = level.value_or(0);
    if (mastery < 0 || mastery > 3) {
        // A hacked school level past expert: the original reads m_description[mastery] past the four texts (the next
        // record's fields as a char*). Not reproduced.
        world.Refuse(__LINE__);
        return std::string();
    }
    std::string result = traits.description[mastery];
    if (roll) {
        const size_t nl = result.find('\n');
        if (nl != std::string::npos) result = result.substr(0, nl);
        result += " (";
        result += LevelString(world, spell);
        result += ")";
    } else if (traits.flags & kDamageSpell) {
        combat::CombatContext c;
        c.tables = world.heroTables;
        c.spells = &world.db->spells;
        c.constants = world.combatConstants;
        c.attack = world.attackConstants;
        c.mapKind = world.game->mapKind;
        const int power = Hero().primarySkill[kSpellPower] > 99 ? 99 : (Hero().primarySkill[kSpellPower] > 0 ? Hero().primarySkill[kSpellPower] : 1);
        const std::optional<int32_t> damage =
            combat::SorceryDamage(Hero(), spell, traits.power * power + traits.effect[mastery], nullptr, c);
        if (!damage) world.Refuse(__LINE__);
        char buf[768];
        std::snprintf(buf, sizeof buf, world.General(kTextDamageFormat), damage.value_or(0));
        result += buf;
    }
    return result;
}

void SpellbookWindow::GotoPage(int p) {
    if (p < 0) return;
    const game::HeroState& h = Hero();
    const auto& spells = world.db->spells;
    std::vector<Entry> available;
    for (int spell = 0; spell < kSpellCount; ++spell) {
        if (h.availableSpells[spell] && (school & spells[size_t(spell)].school) &&
            (contextMask & spells[size_t(spell)].flags)) {
            const std::optional<uint32_t> highest = game::HighestSchool(h, spells[size_t(spell)].school);
            if (!highest) world.Refuse(__LINE__);
            const uint32_t s = school == kSchoolAll ? highest.value_or(0) : school;
            const std::optional<int32_t> mastery = adv::SpellExpertise(h, spell, magicTerrain, *world.heroTables);
            if (!mastery) world.Refuse(__LINE__);
            available.push_back({spell, s, mastery.value_or(0)});
        }
    }
    std::sort(available.begin(), available.end(), [&](const Entry& a, const Entry& b) {
        const game::SpellInfo& x = spells[size_t(a.id)];
        const game::SpellInfo& y = spells[size_t(b.id)];
        if (x.level != y.level) return x.level < y.level;
        if (a.school != b.school) return a.school < b.school;
        return _stricmp(x.name.c_str(), y.name.c_str()) < 0;
    });
    unsigned index = unsigned(p * kPerPage);
    if (p > 0 && school != kSchoolAll) index -= 2;
    int widget = 0;
    if (p == 0 && school != kSchoolAll) {
        heading->status |= kStActive | kStDrawn;
        heading->SetIconFrame(PositionFromSchool(school));
        for (int k = 0; k < 2; ++k) {
            levelIcons[size_t(k)]->status &= ~(kStActive | kStDrawn);
            spellIcons[size_t(k)]->status &= ~(kStActive | kStDrawn);
            names[size_t(k)]->SetText("");
            spellMap[size_t(k)] = -1;
        }
        widget = 2;
    } else {
        heading->status &= ~(kStActive | kStDrawn);
    }
    for (; widget < kPerPage && index < available.size(); ++widget, ++index) {
        const Entry& e = available[index];
        // The "all" mask as the entry's school (getHighestSchool with every level of a spell of all four schools
        // below 0, a hacked hero): the original's name table 0x641d94 has NULL at index 4 and iconWidget::setSprite
        // -> ResourceManager::GetSprite strncpy's it: a fault.
        if (PositionFromSchool(e.school) >= kSchoolCount) {
            world.Crash(__LINE__);
            return;
        }
        levelIcons[size_t(widget)]->status |= kStActive | kStDrawn;
        levelIcons[size_t(widget)]->SetSprite(kLevelSprites[PositionFromSchool(e.school)]);
        levelIcons[size_t(widget)]->SetIconFrame(e.mastery);
        spellIcons[size_t(widget)]->status |= kStActive | kStDrawn;
        spellIcons[size_t(widget)]->SetIconFrame(e.id);
        char buf[768];
        const int cost = ManaCost(e.id);
        if (e.mastery > 0)
            std::snprintf(buf, sizeof buf, "{%s}\n%s/%s\n%s: %d", spells[size_t(e.id)].name.c_str(), LevelString(world, e.id),
                          TextLine(world.db->texts, game::TextFileId::SkillLevelNames, e.mastery - 1 + 3),
                          world.General(kTextSpellPoints), cost);
        else
            std::snprintf(buf, sizeof buf, "{%s}\n%s\n%s: %d", spells[size_t(e.id)].name.c_str(), LevelString(world, e.id),
                          world.General(kTextSpellPoints), cost);
        names[size_t(widget)]->SetText(buf);
        if (ManaCost(e.id) <= h.spellPoints)
            names[size_t(widget)]->status &= ~kStDimmed;
        else
            names[size_t(widget)]->status |= kStDimmed;
        spellMap[size_t(widget)] = e.id;
    }
    for (; widget < kPerPage; ++widget) {
        levelIcons[size_t(widget)]->status &= ~(kStActive | kStDrawn);
        spellIcons[size_t(widget)]->status &= ~(kStActive | kStDrawn);
        names[size_t(widget)]->SetText("");
        spellMap[size_t(widget)] = -1;
    }
    page = p;
    world.spellbook.lastPage = p;
    if (p > 0)
        previous->status |= kStActive | kStDrawn;
    else
        previous->status &= ~(kStActive | kStDrawn);
    if (index < available.size())
        next->status |= kStActive | kStDrawn;
    else
        next->status &= ~(kStActive | kStDrawn);
}

void SpellbookWindow::DisplayNewSchool(int position) {
    if (school == SchoolFromPosition(position)) return;
    if (world.animateSpellBook) world.host->VideoPlay(0x25, x + 13, y + 14);
    SetSchool(SchoolFromPosition(position));
    GotoPage(0);
    tabs->SetIconFrame(position);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int SpellbookWindow::WindowHandler(Message& msg) {
    int exitFlag = 0;
    const int handled = AdvPopup::WindowHandler(msg);
    if (handled) return handled;
    ui.host->PollSound();
    auto turn = [&](int video, auto&& step) {
        if (world.animateSpellBook) world.host->VideoPlay(video, x + 13, y + 14);
        step();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    };
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int id = msg.codeY;
            NormalDialogArgs a;
            a.type = 4;
            if (id >= kSpell0 && id < kSpell0 + kPerPage) {
                const int spell = spellMap[size_t(id - kSpell0)];
                a.text = SpellDescription(spell, false);
                a.res1 = 9;
                a.extra1 = spell;
                world.host->NormalDialog(a);
            } else {
                const int help = ConvertIdToHelp(id);
                if (help >= 0) {
                    a.text = HelpText(world.db->texts, kHelpBlockSpellbook, help, true);
                    world.host->NormalDialog(a);
                }
            }
        }
    } else if (msg.id == kMsgKeyDown) {
        switch (msg.codeX) {
        case kKeyKp4:
            if (previous->status & kStActive) turn(0x24, [&] { GotoPage(page - 1); });
            break;
        case kKeyKp6:
            if (next->status & kStActive) turn(0x25, [&] { GotoPage(page + 1); });
            break;
        case kKeyKp8: {
            int tab = kSchoolToTab[PositionFromSchool(school)] - 1;
            if (tab < 0) tab = 4;
            DisplayNewSchool(kTabToSchool[tab]);
            break;
        }
        case kKeyKp2: {
            int tab = kSchoolToTab[PositionFromSchool(school)] + 1;
            if (tab >= 5) tab = 0;
            DisplayNewSchool(kTabToSchool[tab]);
            break;
        }
        case 0x1e:  // A: the adventure spells
            if (contextMask != kAdventureMask) turn(0x25, [&] {
                SetContext(kContextAdventure);
                GotoPage(0);
            });
            break;
        case 0x2e:  // C: the combat spells
            if (contextMask != kCombatMask) turn(0x24, [&] {
                SetContext(kContextCombat);
                GotoPage(0);
            });
            break;
        case kKeyEscape:
        case kKeyEnter:
            msg.codeY = kCancel;
            exitFlag = 1;
            break;
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect) {
            const int id = msg.codeY;
            if (id >= kSpell0 && id < kSpell0 + kPerPage) {
                const int spell = spellMap[size_t(id - kSpell0)];
                if ((allowedContext == kContextCombat && contextMask == kCombatMask) ||
                    (allowedContext == kContextAdventure && contextMask == kAdventureMask)) {
                    const int cost = ManaCost(spell);
                    if (cost <= Hero().spellPoints) {
                        exitFlag = 1;
                        msg.codeY = spellMap[size_t(id - kSpell0)];
                    } else {
                        char buf[768];
                        std::snprintf(buf, sizeof buf, world.General(kTextInsufficient), cost, int(Hero().spellPoints));
                        NormalDialogArgs a;
                        a.text = buf;
                        world.host->NormalDialog(a);
                    }
                } else {
                    NormalDialogArgs a;
                    a.text = SpellDescription(spell, false);
                    a.res1 = 9;
                    a.extra1 = spell;
                    world.host->NormalDialog(a);
                }
            } else if (id >= kAirSchool && id <= kAllSchool) {
                DisplayNewSchool(id - kAirSchool);
            } else if (id == kCombatSpells) {
                if (contextMask != kCombatMask) turn(0x24, [&] {
                    SetContext(kContextCombat);
                    GotoPage(0);
                });
            } else if (id == kAdventureSpells) {
                if (contextMask != kAdventureMask) turn(0x25, [&] {
                    SetContext(kContextAdventure);
                    GotoPage(0);
                });
            } else if (id == kPreviousPage) {
                turn(0x24, [&] { GotoPage(page - 1); });
            } else if (id == kNextPage) {
                turn(0x25, [&] { GotoPage(page + 1); });
            } else if (id == kCancel) {
                exitFlag = 1;
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        const int id = FindWidget(msg.mouseX, msg.mouseY);
        if (id != world.spellbook.lastHoverId) {
            std::string text;
            world.spellbook.lastHoverId = id;
            if (id != -1) {
                world.host->SetPointer(1, 0);
                if (id >= kSpell0 && id < kSpell0 + kPerPage) {
                    text = SpellDescription(spellMap[size_t(id - kSpell0)], true);
                } else {
                    const int help = ConvertIdToHelp(id);
                    if (help >= 0) text = HelpText(world.db->texts, kHelpBlockSpellbook, help, false);
                }
            } else {
                world.host->SetPointer(0, 0);
            }
            rollover->SetText(text.c_str());
            DrawWindow(false, kRollover, kRollover);
            ui.wm->UpdateScreen(x + rollover->x, y + rollover->y, rollover->width, rollover->height);
        }
    }
    if (exitFlag) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = 10;
        msg.codeX = 10;
        return kForward;
    }
    return kConsume;
}

void RunSpellbook(ScreenWorld& world, int hero, int magicTerrain) {
    SpellbookWindow window(world, hero, nullptr, kContextNeither, magicTerrain);
    window.DoModal(false);
}

}  // namespace h3::ui::screens
