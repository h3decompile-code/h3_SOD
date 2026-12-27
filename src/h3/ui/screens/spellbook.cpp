#include "h3/ui/screens/spellbook.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "h3/adv/hero_magic.h"
#include "h3/content/ids.h"
#include "h3/combat/damage.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/ui/combat/sodsp_quick.h"

namespace h3::ui::screens {

namespace {
constexpr uint32_t kSchoolAll = 15;
constexpr int kSchoolCount = 4;
constexpr uint32_t kCombatMask = 1, kAdventureMask = 2, kDamageSpell = 0x200;  // SpellInfo::flags
constexpr int kSpellCount = 70;  // hero::NUM_SPELLS
constexpr int kSpellLandMine = 11, kSpellFireWall = 13, kSpellMagicArrow = 15;
constexpr int32_t kSpecialtySpell = 3;  // HeroSpecialty::type
// SoD_SP's detail line (SoD_SP+0xaa10): Dimension Door's / Town Portal's movement cost above advanced mastery and up to
// it, the 100 a reduction's percentage is taken from, its formatting buffer
constexpr int32_t kAdvancedMastery = 2, kDoorCostExpert = 200, kDoorCostBelowExpert = 300;
constexpr uint32_t kHundredPercent = 100u;
constexpr size_t kDetailBufferSize = 768;
// SoD_SP+0xace0: a past hero's specialty row is skipped for a spell specialty with this bit of `unknown`; Fire Wall's
// damage factor and Magic Arrow's divisor of the added part
constexpr uint32_t kPastSpellSpecialtyGone = 2u;
constexpr uint32_t kFireWallFactor = 2u;
constexpr int32_t kMagicArrowDivisor = 2;
constexpr int Spell(content::SpellId s) { return int(s); }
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

// TSpellbookWindow::TSpellbookWindow GOG 0x59bdf0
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
    // HD.UI.Ext.SpellBook: the constructor's table patches (ENG 0x59c21e .. 0x59c5af, 0x59ca0d .. 0x59ca25; values in
    // re/notes/hd_mod.md "Block B2"): the picture SpelBk2.pcx without the player colours (the call nopped at
    // 0x59c260), each page a 3 x 4 grid of 96-pixel cells instead of 2 x 3 of 86, the slots' widgets renumbered (level
    // icons from 0x5c9, spell icons from 0x1d5, names from 0x2ed, each page 12 ids), the names 96 wide, the status bar
    // HD_TStat.pcx at (4, 578), 792 wide.
    // Ours, not HD's: without HD's two pictures the original's book opens (HD draws the "not found" placeholder under its
    // layout; the decision of 2026-12-22).
    hdBook = mod::Current().hd.spellBook && res::HasPcx8(*u.res, SpellbookLayoutOf(true).picture) &&
             res::HasPcx8(*u.res, SpellbookLayoutOf(true).statusBar);
    perPage = hdBook ? kHdPerPage : kPerPage;
    spell0 = hdBook ? kHdSpell0 : kSpell0;
    const SpellbookLayout& lay = SpellbookLayoutOf(hdBook);
    const SpellbookGrid& levels = lay.levels;
    const SpellbookGrid& icons = lay.icons;
    SpellbookGrid texts = lay.names;
    // The Russian exe's names (RUS 0x59c654 .. 0x59c736): wider and higher, still two a row. HD's book has its own.
    const bool rus = mod::Current().russianPlaces && !hdBook;
    constexpr int kNameH = 36, kRusNameH = 45, kRusNameStep = 105;
    constexpr int kRusLeftX = 93, kRusRightX = 306, kRusLeftEnd = 303, kRusRightEnd = 516;
    if (rus)
        texts = {{texts.firstId[0], texts.firstId[1]}, {kRusLeftX, kRusRightX}, {kRusLeftEnd, kRusRightEnd},
                 texts.row, texts.rowEnd, kRusNameStep};
    BitmapBorder* background =
        Own(std::make_unique<BitmapBorder>(u, 0, 0, 620, 595, kBackground, lay.picture, kPictureBorder));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied).
    if (lay.playerColors) background->SetPlayerColors(hs.owner >= 0 ? hs.owner : w.localPlayer);
    int k = 0;
    for (int side = 0; side < 2; ++side) {
        int id = levels.firstId[side];
        for (int row = levels.row; row < levels.rowEnd; row += 96)
            for (int column = levels.column[side]; column < levels.columnEnd[side]; column += levels.step)
                levelIcons[size_t(k++)] = Own(std::make_unique<IconWidget>(u, column, row, 78, 65, id++, nullptr, 0, 0, false, 0, 0x10));
    }
    k = 0;
    for (int side = 0; side < 2; ++side) {
        int id = icons.firstId[side];
        for (int row = icons.row; row < icons.rowEnd; row += 96)
            for (int column = icons.column[side]; column < icons.columnEnd[side]; column += icons.step)
                spellIcons[size_t(k++)] = Own(std::make_unique<IconWidget>(u, column, row, 78, 65, id++, "spells.def", 0, 0, false, 0, 0x10));
    }
    k = 0;
    for (int side = 0; side < 2; ++side) {
        int id = texts.firstId[side];
        for (int row = texts.row; row < texts.rowEnd; row += 96)
            for (int column = texts.column[side]; column < texts.columnEnd[side]; column += texts.step)
                names[size_t(k++)] =
                    Own(std::make_unique<TextWidget>(u, column, row, texts.step, rus ? kRusNameH : kNameH, nullptr, "tiny.fnt", 1, id++, 1, 0, kTextKind));
    }
    heading = Own(std::make_unique<IconWidget>(u, 117, 74, 160, 96, kSchoolHeading, "schools.def", 0, 0, false, 0, 0x10));
    tabs = Own(std::make_unique<IconWidget>(u, 524, 88, 83, 294, kSchoolTabs, "SpelTab.def", 0, 0, false, 0, 0x10));
    Own(std::make_unique<Border>(u, 523, 87, 83, 43, kAirSchool, 1));
    Own(std::make_unique<Border>(u, 523, 205, 83, 43, kAirSchool + 1, 1));
    Own(std::make_unique<Border>(u, 523, 268, 83, 43, kAirSchool + 2, 1));
    Own(std::make_unique<Border>(u, 523, 145, 83, 43, kAirSchool + 3, 1));
    Own(std::make_unique<Border>(u, 523, 329, 83, 43, kAllSchool, 1));
    previous = Own(std::make_unique<BitmapBorder>(u, 97, 77, 33, 39, kPreviousPage, "SpelTrnL.pcx", kPictureBorder));
    next = Own(std::make_unique<BitmapBorder>(u, 487, 74, 29, 32, kNextPage, "SpelTrnR.pcx", kPictureBorder));
    Own(std::make_unique<Border>(u, 219, 404, 37, 47, kCombatSpells, 1));
    Own(std::make_unique<Border>(u, 353, 405, 35, 41, kAdventureSpells, 1));
    const std::string mana = std::to_string(hs.spellPoints);
    Own(std::make_unique<TextWidget>(u, 417, 405, 36, 45, mana.c_str(), "smalfont.fnt", 7, kSpellPoints, 5, 0, kTextKind));
    Own(std::make_unique<Border>(u, 478, 407, 35, 42, kCancel, 1));
    rollover = Own(std::make_unique<BitmapBackedTextWidget>(u, lay.statusRect[0], lay.statusRect[1], lay.statusRect[2],
                                                            lay.statusRect[3], nullptr, "smalfont.fnt", lay.statusBar, 1,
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
    if (hdBook) HdLayout();
}

// HD.UI.Ext.SpellBook's HiHook on the constructor (ENG 0x59c0f0, HD_SOD 0x01013c10), after the original's whole body:
// the window 800x600 at HD's centring offsets (0 at 800x600), its type 2 (0x1e when the screen is at least 817x617:
// not at our 800x600), the picture's widget 800x600, then the widgets moved by id in the handler's order (the
// previous / next page corners are moved twice; the second place stays).
void SpellbookWindow::HdLayout() {
    const int screenW = kScreenWidth, screenH = kScreenHeight;
    type = (screenW < 0x331 || screenH < 0x269) ? 2u : 0x1eu;
    x = (screenW - 800) / 2;
    y = (screenH - 600) / 2;
    width = 800;
    height = 600;
    hdLook = kHdPopup;  // the rest of 0x1e, drawn around the 800x600 canvas
    if (Widget* bg = GetWidget(kBackground)) {
        bg->width = int16_t(800);
        bg->height = int16_t(600);
    }
    const SpellbookMove* moves = SpellbookHdMoves();
    for (int i = 0; i < kSpellbookHdMoveCount; ++i)
        if (Widget* wd = GetWidget(moves[i].id)) {
            wd->x = int16_t(moves[i].x);
            wd->y = int16_t(moves[i].y);
        }
}

const SpellbookLayout& SpellbookLayoutOf(bool hd) {
    static const SpellbookLayout original = {
        {{SpellbookWindow::kSpellLevel0, SpellbookWindow::kSpellLevel0 + 6}, {117, 333}, {289, 505}, 89, 377, 86},
        {{SpellbookWindow::kSpell0, SpellbookWindow::kSpell0 + 6}, {117, 333}, {289, 505}, 89, 377, 86},
        {{SpellbookWindow::kSpellName0, SpellbookWindow::kSpellName0 + 6}, {113, 329}, {285, 501}, 154, 442, 86},
        "Spelback.pcx", true, "spelroll.pcx", {8, 569, 605, 19}};
    static const SpellbookLayout extended = {
        {{SpellbookWindow::kHdSpellLevel0, SpellbookWindow::kHdSpellLevel0 + 12}, {107, 421}, {395, 709}, 52, 436, 96},
        {{SpellbookWindow::kHdSpell0, SpellbookWindow::kHdSpell0 + 12}, {107, 421}, {395, 709}, 52, 436, 96},
        {{SpellbookWindow::kHdSpellName0, SpellbookWindow::kHdSpellName0 + 12}, {99, 413}, {387, 701}, 117, 501, 96},
        "SpelBk2.pcx", false, "HD_TStat.pcx", {4, 578, 792, 19}};
    return hd ? extended : original;
}

const SpellbookMove* SpellbookHdMoves() {
    static constexpr SpellbookMove kMoves[kSpellbookHdMoveCount] = {
        {SpellbookWindow::kSchoolTabs, 0x2c9, 0x58},       {SpellbookWindow::kAirSchool, 0x2c8, 0x57},
        {SpellbookWindow::kAirSchool + 1, 0x2c8, 0xcd},    {SpellbookWindow::kAirSchool + 2, 0x2c8, 0x10c},
        {SpellbookWindow::kAirSchool + 3, 0x2c8, 0x91},    {SpellbookWindow::kAllSchool, 0x2c8, 0x149},
        {SpellbookWindow::kPreviousPage, 0x61, 0x4d},      {SpellbookWindow::kNextPage, 0x1e7, 0x4b},
        {SpellbookWindow::kCombatSpells, 0x137, 0x1cf},    {SpellbookWindow::kAdventureSpells, 0x1bc, 0x1d0},
        {SpellbookWindow::kSpellPoints, 0x21c, 0x1d0},     {SpellbookWindow::kCancel, 0x27a, 0x1d2},
        {SpellbookWindow::kPreviousPage, 0x57, 0x28},      {SpellbookWindow::kNextPage, 0x2ab, 0x24},
        {SpellbookWindow::kSchoolHeading, 0x71, 0x22}};
    return kMoves;
}

SpellbookWindow::~SpellbookWindow() = default;

void ResetSpellbookMemory(SpellbookMemory& memory) {
    memory.lastSchool = 0;
    memory.lastPage = -1;
    memory.lastContext = kContextInvalid;
    memory.lastHeroId = -1;
}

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
    return SpellDescriptionOf(world, Hero(), spell, roll, magicTerrain);
}

// SoD_SP+0xaa10's switch on the spell (after the Land Mine / Fire Wall jump): the text of SoD_SP's Lang "spells"
// section with one number. value = power factor * the hero's spell power (getPrimarySkill: 1..99) + the effect at the
// mastery, in 32-bit wrapping arithmetic. Stone Skin's and Disrupting Ray's specialty bonuses (+3 / +2) go to the
// hook's saved EAX, which the replaced instructions then overwrite: never shown, so the specialty is not read here.
static std::string SodSpSpellDetail(ScreenWorld& world, const game::HeroState& hero, int spell, int mastery) {
    const game::SpellInfo& traits = world.db->spells[size_t(spell)];
    const SodSpSpellTexts& t = SodSpSpellText();
    const int8_t raw = hero.primarySkill[kSpellPower];
    const int32_t power = raw > 99 ? 99 : (raw > 0 ? raw : 1);
    const int32_t value =
        int32_t(uint32_t(traits.power) * uint32_t(power) + uint32_t(traits.effect[size_t(mastery)]));
    const std::string* text = nullptr;
    int32_t arg = value;
    switch (spell) {
    case Spell(content::SpellId::Visions): text = &t.visions, arg = int32_t(uint32_t(power) * uint32_t(value)); break;  // Visions
    case Spell(content::SpellId::Fly): case Spell(content::SpellId::WaterWalk): text = &t.flyWaterWalk; break;
    case Spell(content::SpellId::DimensionDoor):
    case Spell(content::SpellId::TownPortal):
        text = &t.dimensionDoorTownPortal;
        arg = uint32_t(mastery) > uint32_t(kAdvancedMastery) ? kDoorCostExpert : kDoorCostBelowExpert;
        break;
    case Spell(content::SpellId::Shield): case Spell(content::SpellId::AirShield):
    case Spell(content::SpellId::ProtectionFromAir): case Spell(content::SpellId::ProtectionFromFire):
    case Spell(content::SpellId::ProtectionFromWater): case Spell(content::SpellId::ProtectionFromEarth):
    case Spell(content::SpellId::Slow):
        text = &t.reduceByPercentage, arg = int32_t(kHundredPercent - uint32_t(value));
        break;
    case Spell(content::SpellId::FireShield): {  // Fire Shield: hero::modifySpellDamage(0x1d, value, NULL) ENG 0x4e59d0
        combat::CombatContext c;
        c.tables = world.heroTables;
        c.spells = &world.db->spells;
        c.constants = world.combatConstants;
        c.attack = world.attackConstants;
        c.mapKind = world.game->mapKind;
        const std::optional<int32_t> d = combat::SorceryDamage(hero, spell, value, nullptr, c);
        if (!d) world.Refuse(__LINE__);
        text = &t.fireShield, arg = d.value_or(0);
        break;
    }
    case Spell(content::SpellId::Cure): text = &t.cure; break;
    case Spell(content::SpellId::Resurrection): case Spell(content::SpellId::AnimateDead): text = &t.resurrection; break;
    case Spell(content::SpellId::Sacrifice): text = &t.sacrifice; break;
    case Spell(content::SpellId::Bloodlust): case Spell(content::SpellId::Precision): case Spell(content::SpellId::StoneSkin):
    case Spell(content::SpellId::Prayer): case Spell(content::SpellId::Mirth): case Spell(content::SpellId::Fortune):
    case Spell(content::SpellId::Haste): case Spell(content::SpellId::Slayer):
        text = &t.increase;
        break;
    case Spell(content::SpellId::Weakness): case Spell(content::SpellId::DisruptingRay): case Spell(content::SpellId::Sorrow): case Spell(content::SpellId::Misfortune):
        text = &t.reduce;
        break;
    case Spell(content::SpellId::Hypnotize): text = &t.hypnotize; break;
    case Spell(content::SpellId::FireElemental): case Spell(content::SpellId::EarthElemental):
    case Spell(content::SpellId::WaterElemental): case Spell(content::SpellId::AirElemental):
        text = &t.elementals, arg = int32_t(uint32_t(power) * uint32_t(value));
        break;
    default: return std::string();
    }
    char buf[kDetailBufferSize];
    std::snprintf(buf, sizeof buf, text->c_str(), arg);
    return buf;
}

// SoD_SP+0xace0 (LoHook 0x59c002, after modifySpellDamage): with the hero's spell specialty in Fire Wall the shown
// damage doubles, in Magic Arrow it grows by half (signed division). The hero's id indexes the specialty table as a
// dword (0x679c80 + id * 0x28).
static int32_t SodSpDamageSpecialty(ScreenWorld& world, const game::HeroState& hero, int spell, int32_t damage) {
    if (spell != kSpellFireWall && spell != kSpellMagicArrow) return damage;
    const int32_t id = hero.id;
    const game::HeroSpecialty* row = nullptr;
    const auto& in = *world.heroTables->specialties;
    if (id >= 0 && size_t(id) < in.size()) {
        row = &in[size_t(id)];
    } else if (const auto* past = world.heroTables->specialtiesPast;
               past && id >= int32_t(in.size()) && size_t(id) - in.size() < past->size()) {
        row = &(*past)[size_t(id) - in.size()];
        if (row->unknown & 1u) row = nullptr;  // +0x00 unknown: the original reads a heap pointer's bytes
        else if (row->type == kSpecialtySpell && (row->unknown & kPastSpellSpecialtyGone)) row = nullptr;
    }
    if (!row) {
        world.Refuse(__LINE__);
        return damage;
    }
    if (row->type != kSpecialtySpell || int8_t(row->bonusId) != spell) return damage;
    if (spell == kSpellFireWall) return int32_t(uint32_t(damage) * kFireWallFactor);
    return int32_t(uint32_t(damage) + uint32_t(damage / kMagicArrowDivisor));
}

// TSpellbookWindow::getSpellDescription GOG 0x59baa0
std::string SpellDescriptionOf(ScreenWorld& world, const game::HeroState& hero, int spell, bool roll, int magicTerrain) {
    const game::SpellInfo& traits = world.db->spells[size_t(spell)];
    const std::optional<int32_t> level = adv::SpellExpertise(hero, spell, magicTerrain, *world.heroTables);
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
        return result;
    }
    // SoD_SP SpellDetails (LoHook 0x59bfbe, handler SoD_SP+0xaa10): a spell without the damage flag gets one line of
    // details, Land Mine and Fire Wall the damage line.
    bool damageLine = (traits.flags & kDamageSpell) != 0;
    const bool details = mod::Current().sodsp.spellDetails;
    if (!damageLine && details) {
        if (spell == kSpellFireWall || spell == kSpellLandMine)
            damageLine = true;
        else
            result += SodSpSpellDetail(world, hero, spell, mastery);
    }
    if (damageLine) {
        combat::CombatContext c;
        c.tables = world.heroTables;
        c.spells = &world.db->spells;
        c.constants = world.combatConstants;
        c.attack = world.attackConstants;
        c.mapKind = world.game->mapKind;
        const int power = hero.primarySkill[kSpellPower] > 99 ? 99 : (hero.primarySkill[kSpellPower] > 0 ? hero.primarySkill[kSpellPower] : 1);
        const std::optional<int32_t> damage =
            combat::SorceryDamage(hero, spell, traits.power * power + traits.effect[mastery], nullptr, c);
        if (!damage) world.Refuse(__LINE__);
        int32_t shown = damage.value_or(0);
        if (details) shown = SodSpDamageSpecialty(world, hero, spell, shown);
        char buf[kDetailBufferSize];
        std::snprintf(buf, sizeof buf, world.General(kTextDamageFormat), shown);
        result += buf;
    }
    return result;
}

SodSpSpellTexts& SodSpSpellText() {
    static SodSpSpellTexts t;
    return t;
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
    // Inlined here: TSpellbookWindow::TSpellbookEntry::operator< GOG 0x59dbe0 (the lambda)
    std::sort(available.begin(), available.end(), [&](const Entry& a, const Entry& b) {
        const game::SpellInfo& x = spells[size_t(a.id)];
        const game::SpellInfo& y = spells[size_t(b.id)];
        if (x.level != y.level) return x.level < y.level;
        if (a.school != b.school) return a.school < b.school;
        return _stricmp(x.name.c_str(), y.name.c_str()) < 0;
    });
    // HD.UI.Ext.SpellBook: 24 slots (0x59ce9a: page * 24), the slot's spell stored as its low byte (0x59d24b) and an
    // empty slot as 0xff bytes (the dword stores at 0x59cf36 / 0x59cf63 / 0x59d2a9 advance one byte): read back as 255.
    const int empty = hdBook ? 0xff : -1;
    unsigned index = unsigned(p * perPage);
    if (p > 0 && school != kSchoolAll) index -= 2;
    int widget = 0;
    if (p == 0 && school != kSchoolAll) {
        heading->status |= kStActive | kStDrawn;
        heading->SetIconFrame(PositionFromSchool(school));
        for (int k = 0; k < 2; ++k) {
            levelIcons[size_t(k)]->status &= ~(kStActive | kStDrawn);
            spellIcons[size_t(k)]->status &= ~(kStActive | kStDrawn);
            names[size_t(k)]->SetText("");
            spellMap[size_t(k)] = empty;
        }
        widget = 2;
    } else {
        heading->status &= ~(kStActive | kStDrawn);
    }
    for (; widget < perPage && index < available.size(); ++widget, ++index) {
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
        // SPLEV?.def has the four frames of the school levels 0..3: a hacked level outside them draws a frame past the
        // table (heap memory) before any rollover or right click (QR-F-9).
        constexpr int kLevelFrames = 4;
        if (e.mastery < 0 || e.mastery >= kLevelFrames) world.Refuse(__LINE__);
        levelIcons[size_t(widget)]->SetIconFrame(e.mastery);
        spellIcons[size_t(widget)]->status |= kStActive | kStDrawn;
        spellIcons[size_t(widget)]->SetIconFrame(e.id);
        char buf[kDetailBufferSize];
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
        spellMap[size_t(widget)] = hdBook ? (e.id & 0xff) : e.id;
    }
    for (; widget < perPage; ++widget) {
        levelIcons[size_t(widget)]->status &= ~(kStActive | kStDrawn);
        spellIcons[size_t(widget)]->status &= ~(kStActive | kStDrawn);
        names[size_t(widget)]->SetText("");
        spellMap[size_t(widget)] = empty;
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
    // HD.UI.Ext.SpellBook: the ten reads of the "Animate SpellBook" setting in windowHandler become 0 (0x59d4e0 ..
    // 0x59d99a: mov eax, 0): no page-turn video.
    if (world.animateSpellBook && !hdBook) world.host->VideoPlay(0x25, x + 13, y + 14);
    SetSchool(SchoolFromPosition(position));
    GotoPage(0);
    tabs->SetIconFrame(position);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// SoD_SP's HiHook 0x59d340 (0x10006970): in a battle a digit puts the spell under the pointer into a quick slot and
// asks whether the slot keeps its target.
void SpellbookWindow::QuickSpellKey(const Message& msg) {
    constexpr int32_t kKey1 = 2;
    constexpr int kQuestion = 2, kYes = 0x7805;
    if (!mod::SodSpLoaded() || mod::Multiplayer() || allowedContext != kContextCombat ||
        msg.id != kMsgKeyUp)  // the digit's release
        return;
    const std::optional<std::string> question = SodSpBookDigit(msg.codeX - kKey1, world.db->spells);
    if (!question) return;
    mod::NoteChange("QuickSpellPanel");
    NormalDialogArgs a;
    a.type = kQuestion;
    a.text = *question;
    if (world.host->NormalDialog(a) != kYes) ForgetQuickTarget(msg.codeX - kKey1);
}

int SpellbookWindow::WindowHandler(Message& msg) {
    int exitFlag = 0;
    QuickSpellKey(msg);
    const int handled = AdvPopup::WindowHandler(msg);
    if (handled) return handled;
    ui.host->PollSound();
    auto turn = [&](int video, auto&& step) {
        if (world.animateSpellBook && !hdBook) world.host->VideoPlay(video, x + 13, y + 14);
        step();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    };
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int id = msg.codeY;
            NormalDialogArgs a;
            a.type = 4;
            if (id >= spell0 && id < spell0 + perPage) {
                const int spell = spellMap[size_t(id - spell0)];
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
            if (id >= spell0 && id < spell0 + perPage) {
                const int spell = spellMap[size_t(id - spell0)];
                if ((allowedContext == kContextCombat && contextMask == kCombatMask) ||
                    (allowedContext == kContextAdventure && contextMask == kAdventureMask)) {
                    const int cost = ManaCost(spell);
                    if (cost <= Hero().spellPoints) {
                        exitFlag = 1;
                        msg.codeY = spellMap[size_t(id - spell0)];
                    } else {
                        char buf[kDetailBufferSize];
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
                if (id >= spell0 && id < spell0 + perPage) {
                    const int spell = spellMap[size_t(id - spell0)];
                    text = SpellDescription(spell, true);
                    if (!mod::Multiplayer()) SodSpArmSpell(spell, world.db->spells);  // SoD_SP's LoHook 0x59da3b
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
