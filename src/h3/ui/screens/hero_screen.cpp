#include "h3/ui/screens/hero_screen.h"

#include "h3/map/player_record.h"
#include "h3/ui/screens/spellbook.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/adv/ai_artifact.h"
#include "h3/adv/new_day.h"
#include "h3/adv/pathfinder.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_event_hero.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/widgets.h"
#include "h3/game/database.h"
#include "h3/game/hero_artifacts.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/game/victory.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/overlaid_player.h"

namespace h3::ui::screens {

const WinSetupEntry kWinSetup[37] = {
    {0x06, 0x0067}, {0x06, 0x0068}, {0x06, 0x0069}, {0x06, 0x006a}, {0x06, 0x006b}, {0x06, 0x006c}, {0x06, 0x006d},
    {0x06, 0x006e}, {0x06, 0x006f}, {0x09, 0x0029}, {0x0c, 0x0001}, {0x0c, 0x0002}, {0x0e, 0x0320}, {0x0e, 0x0321},
    {0x0e, 0x0322}, {0x0e, 0x0323}, {0x0e, 0x0324}, {0x0e, 0x0325}, {0x0e, 0x0326}, {0x0e, 0x0327}, {0x0e, 0x025c},
    {0x0e, 0x025d}, {0x0e, 0x025e}, {0x0e, 0x025f}, {0x0e, 0x0260}, {0x0e, 0x0261}, {0x0e, 0x0262}, {0x0e, 0x0263},
    {0x0e, 0x0264}, {0x0e, 0x026c}, {0x0e, 0x026d}, {0x0e, 0x026e}, {0x16, 0x0001}, {0x16, 0x0003}, {0x18, 0x0001},
    {0x18, 0x0002}, {0x19, 0x0002}};

void SetWinText(const ScreenWorld& world, Window& w, int windowId) {
    for (int i = 0; i < 37; ++i) {
        if (kWinSetup[i].window != windowId) continue;
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = kWinSetup[i].widget;
        m.text = TextLine(world.db->texts, game::TextFileId::WinSetup, i);
        w.BroadcastMessage(m);
    }
}

namespace {
using game::HeroArtifact;
using game::HeroState;
using namespace hero_screen_ids;  // Art, the flags and counts (hero_screen.h)
constexpr int kNone = -1, kSpellbook = Raw(Art::Spellbook), kSpellScroll = Raw(Art::SpellScroll), kCatapult = Raw(Art::Catapult),
              kBallista = Raw(Art::Ballista), kAmmoCart = Raw(Art::AmmoCart), kFirstAidTent = Raw(Art::FirstAidTent);
constexpr int kSlotWarMachine4 = 16, kSlotSpellbook = 17;
constexpr int kBackpackShown = 5;  // the backpack widgets 0x28 .. 0x2c
constexpr int kTactics = Raw(content::SecondarySkill::Tactics);
constexpr int kTownObject = Raw(content::ObjectType::Town);
constexpr int kDialog = 1, kQuickDialog = 4;
constexpr int kAccept = 0x7805;
// genrltxt.txt lines.
constexpr int kTextExperienceDetails = 3, kTextHeroRollover = 16, kTextDismissPrompt = 23, kTextCreaturesPlural = 44,
              kTextBackpackFull = 153, kTextBackpackFormat = 154, kTextSpellPointsDetails = 206,
              kTextCatapultEquipped = 313, kTextLevelClass = 343, kTextAssemblyPrompt = 733,
              kTextDisassemblyPrompt = 734, kTextSorceressClass = 736;
// Help.txt's gAdventureWindowHelp (block 4) entry 4: the quest log button.
constexpr int kAdventureHelpBlock = 4, kQuestLogHelp = 4;

const char* HeroScreenText(const ScreenWorld& w, int line) {
    return TextLine(w.db->texts, game::TextFileId::HeroScreen, line);
}

// sprintf(g_text, text) with no arguments (setupHeroView's specialty, GOG 0x4e1cd6): "%%" gives '%'; any other
// conversion reads the stack past the call (nullopt).
std::optional<std::string> FormatWithoutArguments(const char* text) {
    std::string out;
    for (const char* c = text; *c; ++c) {
        if (*c != '%') {
            out += *c;
            continue;
        }
        if (c[1] != '%') return std::nullopt;
        out += '%';
        ++c;
    }
    return out;
}

std::string Sprintf(const char* format, ...) {
    char buf[768];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format ? format : "", a);
    va_end(a);
    return buf;
}

// The hero's position in the local player's heroes (playerData::findHero), -1 if absent. The list is read up to the
// count unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt); unknown memory is refused.
int FindHero(const ScreenWorld& w, int heroId) {
    const map::PlayerState& p = w.game->players[size_t(w.localPlayer)];
    for (int i = 0; i < p.heroCount; ++i) {
        const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, w.localPlayer, i);
        if (!id) {
            w.Refuse(__LINE__);
            return -1;
        }
        if (*id == heroId) return i;
    }
    return -1;
}

}  // namespace

// hero::getNthSS's -1 (a hacked hero whose m_skillCount is above the skills it places), uitest12. The original goes on
// with skill -1: record -1 of the skill traits table (the table pointer 0x67dcf0 holds 0x698cf0, records of 16 bytes:
// the name, then the three level descriptions) is 0x698ce0..0x698cef, the tail of InitializeSSkillTraits' static
// secondarySkillLevelNames[28][3] (0x698b9c): skill 27's three level descriptions and an unknown dword. Its level is
// the hero's byte +0xc8 (secSkill[-1]): the high byte of army slot 6's count.
int SkillMinus1Level(const HeroState& h) { return int8_t(uint32_t(h.armyCounts[6]) >> 24); }

// The dword of record -1 at field `field` (0 the name, 1..3 the descriptions), i.e. secondarySkillLevelNames' flat
// index 81 + field (a negative field reads the array further down); nullptr where that is outside the array.
const std::string* SkillMinus1Field(const ScreenWorld& w, int field) {
    const int flat = 81 + field;
    if (flat < 0 || flat >= 84 || w.db->secondarySkills.size() < 28) return nullptr;
    return &w.db->secondarySkills[size_t(flat / 3)].description[flat % 3];
}

// akSSkillTraits[skill].m_levelNames[level - 1] as the original reads it: the dword at +4 * level of the skill's
// 16-byte record (0 its name, 1..3 the descriptions), unchecked. A level byte of 0 or below (TH-A5: a hacked level)
// reads the record's own name or the record before it; before skill 0 lies record -1 (SkillMinus1Field), whose last
// dword is unknown. nullptr where that is outside what is known.
const std::string* SkillTraitsDword(const ScreenWorld& w, int skill, int level) {
    constexpr int kRecordDwords = 4;
    const int64_t flat = int64_t(skill) * kRecordDwords + level;
    if (flat < 0) return flat >= -kRecordDwords ? SkillMinus1Field(w, int(flat + kRecordDwords)) : nullptr;
    const size_t record = size_t(flat / kRecordDwords), field = size_t(flat % kRecordDwords);
    if (record >= w.db->secondarySkills.size()) return nullptr;
    const game::SecondarySkillText& t = w.db->secondarySkills[record];
    return field == 0 ? &t.name : &t.description[field - 1];
}

// g_secondarySkillLevels (GOG 0x6a7570, skilllev.txt lines 0..2) indexed by a level byte as the original does:
// [level] at 0x6a756c + 4 * level (SkillLevelNameCell, QR1-T2): below 1 Help.txt's Recruit pointers, 4 a zero dword,
// 5..100 g_systemOptionsHelp, 101 / 102 g_credits; elsewhere unknown memory (nullopt). `format`: the pointer goes to
// sprintf's %s, where the zero dword prints "(null)"; otherwise it is strcpy'd (setupHeroView) and faults (nullopt).
std::optional<std::string> SkillLevelNameAt(const ScreenWorld& w, int level, bool format) {
    const std::optional<const char*> cell = SkillLevelNameCell(w.db->texts, level);
    if (!cell) return std::nullopt;
    if (!*cell) return format ? std::optional<std::string>("(null)") : std::nullopt;
    return std::string(**cell ? *cell : "");
}

// ---- hero helpers ----

int PrimarySkill(const HeroState& h, int skill) {
    if (h.primarySkill[skill] > 99) return 99;
    if (h.primarySkill[skill] > 0) return h.primarySkill[skill];
    return skill >= 2 ? 1 : 0;
}

std::string HeroClassName(const ScreenWorld& w, const HeroState& h) {
    if (h.id == 27 && w.game->campaign && w.game->bigCampaignIndex == 15) return w.General(kTextSorceressClass);
    return (*w.heroTables->classes)[size_t(h.heroClass)].name;
}

const char* SpecialtyShortText(const ScreenWorld& w, const HeroState& h) {
    const auto& specialties = *w.heroTables->specialties;
    if (size_t(h.id) >= specialties.size()) return nullptr;
    const game::HeroSpecialty& s = specialties[size_t(h.id)];
    // A row past the table (a save's hero id 156..255): the char* there (QR1-T8); a 0 or garbage faults.
    if (s.pastTable) return s.shortPast.kind == game::PortraitKind::Name ? s.shortPast.name.c_str() : nullptr;
    return s.shortName.c_str();
}

const char* SpecialtyDescriptionText(const ScreenWorld& w, const HeroState& h) {
    const auto& specialties = *w.heroTables->specialties;
    if (size_t(h.id) >= specialties.size()) return nullptr;
    const game::HeroSpecialty& s = specialties[size_t(h.id)];
    if (s.pastTable)
        return s.descriptionPast.kind == game::PortraitKind::Name ? s.descriptionPast.name.c_str() : nullptr;
    return s.description.c_str();
}

std::string SodSpHeroBiography(const ScreenWorld& w, const HeroState& h) {
    return h.customBio ? h.biography : std::string(TextLine(w.db->texts, game::TextFileId::HeroBios, h.id));
}

std::string SodSpBiographyBox(const ScreenWorld& w, const HeroState& h) {
    return "{" + game::HeroNameText(h) + "}\n\n" + SodSpHeroBiography(w, h);
}

std::string HeroBiography(const ScreenWorld& w, const HeroState& h, const HeroState& current) {
    if (h.customBio) return h.biography;
    const auto& bios = w.db->texts;
    if (w.game->campaign && w.game->bigCampaignIndex != kKendalBioCampaign && current.picture == kGeneralKendal)
        return TextLine(bios, game::TextFileId::HeroBios, kGeneralKendal);
    // strcmp(m_name, akHeroTraits[m_id].m_name): the record's name runs past its 13 bytes when it has no NUL.
    const std::string name = game::HeroNameText(h);
    if (std::strcmp(name.c_str(), (*w.heroTables->heroes)[size_t(h.id)].name.c_str()) == 0)
        return TextLine(bios, game::TextFileId::HeroBios, h.id);
    return name;
}

// type_artifact::getDescription GOG 0x4db3e0: the artifact's description, a scroll's with its spell's name.
std::string ArtifactDescription(const ScreenWorld& w, const HeroArtifact& a) {
    const auto& artifacts = *w.heroTables->artifacts;
    if (a.id < 0 || size_t(a.id) >= artifacts.size()) {
        // A hacked id past akArtifactTraits: ids 144 / 145 read the artifact slots' table that follows, whose dword
        // at +4 is a slot's m_type, a small number, as the description's pointer (the original's strcpy faults);
        // other ids read unknown memory. (H3_FULL: the altar's backpack right-click on 144 read past our vector.)
        w.Refuse(__LINE__);
        return std::string();
    }
    const std::string& d = artifacts[size_t(a.id)].description;
    if (a.id != kSpellScroll) return d;
    std::string result;
    size_t at = 0;
    while (at < d.size() && d[at] != '[') result += d[at++];
    if (at < d.size() && d[at] == '[') {
        // TH-C3: akSpellTraits[m_extra].m_name unchecked: past the 81 rows the exe's static data (SpellNameAt); a
        // NULL or non-string dword faults in the append (refused).
        const game::PortraitRef spell = game::SpellNameAt(*w.db, a.extra);
        if (spell.kind != game::PortraitKind::Name) {
            w.Refuse(__LINE__);
            return std::string();
        }
        result += spell.name;
        while (at < d.size() && d[at] != ']') ++at;
        if (at < d.size() && d[at] == ']') ++at;
    }
    result += d.substr(at);
    return result;
}

// type_artifact::getRolloverText GOG 0x4db350
std::string ArtifactRollover(const ScreenWorld& w, const HeroArtifact& a) {
    if (a.id == kNone) return HeroScreenText(w, 11);
    if (a.id == kSpellbook) return HeroScreenText(w, 14);
    const auto& artifacts = *w.heroTables->artifacts;
    if (a.id < 0 || size_t(a.id) >= artifacts.size()) {  // a hacked id past akArtifactTraits: not modelled here
        w.Refuse(__LINE__);
        return std::string();
    }
    return Sprintf(HeroScreenText(w, 15), artifacts[size_t(a.id)].name.c_str());
}

// getArmyName GOG 0x440100: "" outside 0..g_creatureTypeLast (150). The table has 150 rows, so type 150 (a hacked
// map's or save's army slot) reads the exe's record past it: not modelled here, refused (OOR-12; adv_hover's twin).
const char* ArmyName(const ScreenWorld& w, int type, int count) {
    const auto& c = *w.heroTables->creatures;
    constexpr int kCreatureTypeLastValue = 150;
    if (type == kCreatureTypeLastValue && c.size() == size_t(kCreatureTypeLastValue)) {
        w.Refuse(__LINE__);
        return "";
    }
    if (type < 0 || size_t(type) >= c.size()) return "";
    return count == 1 ? c[size_t(type)].nameSingular.c_str() : c[size_t(type)].namePlural.c_str();
}

// hero::addToBackpack(art, slot): true when added (a write past the backpack adds nothing here).
bool PutInBackpack(HeroState& h, const HeroArtifact& art, int slot) {
    return game::AddToBackpack(h, art, slot) == 1;
}

// ---- THeroScreenWindow ----

// THeroScreenWindow::THeroScreenWindow GOG 0x4de710
HeroScreenWindow::HeroScreenWindow(ScreenWorld& w, HeroScreenState& s) : AdvPopup(w, 0x40, 7, 0x2a0, 0x24a, 0x12), state(s) {
    Ui& u = *w.ui;
    const bool sod = w.game->mapKind >= kMapKindSod;
    auto text = [&](int x, int y, int wd, int h, const char* font, int color, int id, int justify) {
        Own(std::make_unique<TextWidget>(u, x, y, wd, h, nullptr, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x, int y, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x, y, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto border = [&](int x, int y, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x, y, wd, h, id, pcx, kPictureBorder));
    };
    auto button = [&](int x, int y, int wd, int h, int id, const char* def, bool end, int hotkey) {
        return Own(std::make_unique<Button>(u, x, y, wd, h, id, def, 0, 1, end, hotkey, kButtonStyle));
    };
    border(0, 0, width, height, 0, sod ? "heroscr4.pcx" : "heroscr3.pcx");
    text(0x52, 0x1e, 0xdc, 0x28, "bigfont.fnt", 7, 0x1, 1);
    text(0x52, 0x39, 0xdc, 0x1e, "medfont.fnt", 1, 0x8c, 1);
    border(0x13, 0x13, 0x3a, 0x40, 0x2d, nullptr);
    text(0x14, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x67, 1);
    text(0x5a, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x68, 1);
    text(0xa0, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x69, 1);
    text(0xe6, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x6a, 1);
    const SpecialtyLines& sl = kSpecialtyLines[(hdWidgets_ = HdHeroScreen(u)) || mod::Current().superRus];
    text(0x44, sl.captionY, 0x5a, 0x12, "smalfont.fnt", 1, 0x6b, 0);
    text(0x44, 0xe8, 0x5a, 0x12, "smalfont.fnt", 1, 0x6c, 0);
    text(0xd3, 0xe8, 0x5a, 0x12, "smalfont.fnt", 1, 0x6d, 0);
    text(0x173, 0x1af, 0x42, 0x28, "smalfont.fnt", 1, 0x6e, 0);
    text(0x1ff, 0x1af, 0x42, 0x28, "smalfont.fnt", 1, 0x6f, 0);
    for (int i = 0; i < game::kPrimarySkillCount; ++i) text(0x1f + 0x46 * i, 0x9e, 0x2c, 0x12, "smalfont.fnt", 1, 0x2e + i, 1);
    for (int i = 0; i < 7; ++i) icon(0xf + 0x42 * i, 0x1e5, 0x3a, 0x40, 0x36 + i, "twcrport.def", 0);
    for (int i = 0; i < game::kArmySlotCount; ++i) text(0xf + 0x42 * i, 0x216, 0x3a, 0x12, "Verd10B.fnt", 1, 0x3d + i, 2);
    static const int kPrimaryFrames[4] = {0, 1, 2, 5};
    for (int i = 0; i < 4; ++i) icon(0x20 + 0x46 * i, 0x6f, 0x2a, 0x2a, 0x32 + i, "pskil42.def", kPrimaryFrames[i]);
    for (int i = 0; i < 7; ++i) icon(0xf + 0x42 * i, 0x1e5, 0x3a, 0x40, 0x44 + i, "twcrport.def", 1);
    for (int i = 0; i < 8; ++i) icon(i % 2 ? 0xa1 : 0x12, 0x114 + 0x30 * (i / 2), 0x2c, 0x2c, 0x4f + i, "secskill.def", 0);
    static const int kSkillNameY[4] = {0x12c, 0x15b, 0x18b, 0x1bb};
    static const int kSkillLevelY[4] = {0x118, 0x148, 0x178, 0x1a8};
    for (int i = 0; i < 8; ++i) text(i % 2 ? 0xd3 : 0x44, kSkillNameY[i / 2], 0x5a, 0x12, "smalfont.fnt", 1, 0x57 + i, 0);
    for (int i = 0; i < 8; ++i) text(i % 2 ? 0xd3 : 0x44, kSkillLevelY[i / 2], 0x5a, 0x12, "smalfont.fnt", 1, 0x5f + i, 0);
    // The equipped slots (in slot order), twice: the highlights (0x15..) and the artifacts (0x02..).
    static const int kSlotX[19] = {0x1bc, 0x1f7, 0x1bc, 0x13e, 0x1f1, 0x1bc, 0x16e, 0x221, 0x1c2, 0x13e,
                                   0x14e, 0x15e, 0x16e, 0x1f3, 0x221, 0x221, 0x221, 0x221, 0x13c};
    static const int kSlotY[19] = {0x16, 0xea, 0x48, 0x3d, 0xb0, 0x7b, 0x3d, 0xb0, 0x11f, 0x87,
                                   0xb9, 0xec, 0x11f, 0x16, 0x16, 0x44, 0x72, 0x12f, 0x11f};
    const int slots = sod ? 19 : 18;
    for (int i = 0; i < slots; ++i) icon(kSlotX[i], kSlotY[i], 0x2c, 0x2c, 0x15 + i, "artifact.def", 0);
    for (int i = 0; i < slots; ++i) icon(kSlotX[i], kSlotY[i], 0x2c, 0x2c, 0x2 + i, "artifact.def", 0);
    for (int i = 0; i < 5; ++i) icon(0x152 + 0x2e * i, 0x165, 0x2c, 0x2c, 0x28 + i, "artifact.def", 0);
    icon(0xb6, 0xb8, 0x2c, 0x2c, 0x74, "imrlb.def", 0);
    icon(0xf0, 0xb8, 0x2c, 0x2c, 0x75, "ilckb.def", 0);
    icon(0x12, 0xb4, 0x2c, 0x2c, 0x76, "un44.def", 0);
    icon(0x13, 0xe5, 0x2a, 0x2a, 0x77, "pskil42.def", 4);
    icon(0xa2, 0xe5, 0x2a, 0x2a, 0x78, "pskil42.def", 3);
    icon(0x25d, 0x7, 0x3a, 0x40, 0x8d, "crest58.def", 0);
    for (int i = 0; i < 8; ++i) border(0x263, 0x57 + 0x36 * i, 0x30, 0x20, 0x82 + i, nullptr);
    border(0x263, 0x57, 0x30, 0x20, 0x8a, "hpsyyy.pcx");
    border(0x8, 0x22f, 0x290, 0x13, 0x72, "HeroBar.pcx");
    text(0x8, 0x22f, 0x290, 0x13, "smalfont.fnt", 1, 0x73, 1);
    text(0x44, sl.y, sl.w, sl.h, "smalfont.fnt", 1, 0x8b, 0);
    text(0x44, 0xfc, 0x5a, 0x12, "smalfont.fnt", 1, 0x70, 0);
    text(0xd3, 0xfc, 0x5a, 0x12, "smalfont.fnt", 1, 0x71, 0);
    button(0x21b, 0x207, 0x36, 0x20, 0x7f, "hsbtns9.def", false, 0);
    button(0x13b, 0x1ae, 0x34, 0x24, 0x80, "hsbtns4.def", false, 0x10);
    button(0x1c6, 0x1ae, 0x34, 0x24, 0x81, "hsbtns2.def", false, 0x20);
    button(0x262, 0x204, 0x34, 0x24, 0x7800, "hsbtns.def", true, 0x1c)->SetHotkey(1);
    button(0x13a, 0x164, 0x16, 0x2e, 0x4d, "hsbtns3.def", false, 0x4b);
    button(0x237, 0x164, 0x16, 0x2e, 0x4e, "hsbtns5.def", false, 0x4d);
    button(0x1e1, 0x1e3, 0x36, 0x20, 0x7a, "hsbtns6.def", false, 0x26);
    button(0x1e1, 0x207, 0x36, 0x20, 0x7c, "hsbtns7.def", false, 0x14);
    button(0x21b, 0x1e3, 0x36, 0x20, 0x7e, "hsbtns8.def", false, 0x30);
    for (Widget* wd : widgets) AddWidget(wd, -1); if (hdWidgets_) HdMakeWidgets();
}

HeroScreenWindow::~HeroScreenWindow() {
    if (state.dragged.id != kNone) {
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
        if (map::GiveArtifactToHero(Hero(), state.dragged, false, false, c) != 0) world.Refuse(__LINE__);
        state.dragged.id = kNone;
        world.host->SetPointer(0, 0);
    }
    state.armySlot = -1;
}

HeroState& HeroScreenWindow::Hero() const { return world.game->heroes[size_t(state.currentHero)]; }

int HeroScreenWindow::ExitDialog(Message& msg) {
    ui.wm->dialogReturn = 0x7802;
    msg.id = kMsgWidget;
    msg.codeY = 10;
    msg.codeX = 10;
    return kForward;
}

void HeroScreenWindow::UpdateHeroLocator(int which) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer])
    const map::PlayerState& p = world.game->players[size_t(world.localPlayer)];
    if (which >= p.heroCount) {
        WidgetClearStatus(which + kLocator0, kStActive);
        return;
    }
    // The id read unchecked from the player's list (a hacked count reads the record's next fields: PlayerHeroAt).
    const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, world.localPlayer, topHero + which);
    if (!id || *id < 0 || size_t(*id) >= world.game->heroes.size()) {
        world.Refuse(__LINE__);
        return;
    }
    const HeroState& shown = world.game->heroes[size_t(*id)];
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetImage;
    m.codeY = which + 0x82;
    m.text = world.Portrait(shown.picture, false);
    BroadcastMessage(m);
    if (topHero + which == state.heroPosition) {
        WidgetSetStatus(kLocatorFrame, kStActive | kStDrawn);
        BroadcastMessage(kMsgWidget, kCmdSetY, kLocatorFrame, 0x57 + 54 * which);
    }
}

void HeroScreenWindow::UpdateHeroLocators() {
    WidgetClearStatus(kLocatorFrame, kStActive | kStDrawn);
    for (int i = 0; i < kHeroLocatorCount; ++i) UpdateHeroLocator(i);
}

void HeroScreenWindow::UpdateArtifactSlot(int id, int artifact) {
    if (artifact == kNone) {
        BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStDrawn);
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, id, artifact);
        BroadcastMessage(kMsgWidget, kCmdSetStatus, id, kStDrawn);
    }
}

// HD.UI.Ext.SpellScroll (mod::Options::Hd::spellScroll): the icon widget `id` shows def.SpScrArt's picture of the spell
// (null: the widget's own DEF again). HD writes the widget's sprite and frame fields directly.
void HeroScreenWindow::HdScrollPicture(int id, const HeroArtifact* scroll) {
    auto* icon = dynamic_cast<IconWidget*>(GetWidget(id));
    if (!icon) return;  // itemById's null: HD skips the widget
    if (!scroll) {
        HdHideSpellScroll(icon);
        return;
    }
    HdShowSpellScroll(icon, scroll->extra);
}

void HeroScreenWindow::UpdateSlot(int slot) {
    // HD_SOD 0x01039d00 (HiHook 0x4db200) before the original: both of the slot's widgets get artifact.def back
    const bool hdScroll = mod::Current().hd.spellScroll;
    if (hdScroll) HdScrollPicture(slot + kArtifactHighlight0, nullptr), HdScrollPicture(slot + kArtifactSlot0, nullptr);
    UpdateSlotOriginal(slot);
    // ... and after it a spell scroll in the slot shows its spell where the artifact shows: the highlight widget when
    // the dragged artifact fits the slot (hero::canReplaceArtifactInSlot asked again), else the slot's own
    const HeroArtifact& a = Hero().bodyArtifacts[slot];
    if (!hdScroll || a.id != kSpellScroll) return;
    bool fits = false;
    if (state.dragged.id != kNone) {
        const game::HeroWorld hw = world.HeroWorld();
        const std::optional<bool> ok = adv::CanReplaceArtifactInSlot(Hero(), state.dragged.id, slot, *world.heroTables, hw);
        if (!ok) world.Refuse(__LINE__);
        fits = ok.value_or(false);
    }
    HdScrollPicture(slot + (fits ? kArtifactHighlight0 : kArtifactSlot0), &a);
}

void HeroScreenWindow::UpdateSlotOriginal(int slot) {
    const HeroState& h = Hero();
    int artifact = h.bodyArtifacts[slot].id;
    if (artifact == kNone) {
        const int type = (*world.heroTables->artifactSlots)[size_t(slot)].position;
        unsigned remaining = h.blockedSlots[type];
        if (remaining > 0) {
            for (int i = game::kArtifactSlotCount;;) {
                --i;
                // TH-C4: a hacked count above the empty slots of the type runs i to -1, and bitset<19>::test(-1)
                // throws out_of_range (0x4daff8 _Xran): the game ends there.
                if (i < 0) {
                    world.Crash(__LINE__);
                    return;
                }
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
        const std::optional<bool> ok = adv::CanReplaceArtifactInSlot(Hero(), state.dragged.id, slot, *world.heroTables, hw);
        if (!ok) world.Refuse(__LINE__);
        highlight = ok.value_or(false);
    }
    if (highlight) {
        UpdateArtifactSlot(slot + kArtifactHighlight0, artifact);
        UpdateArtifactSlot(slot + kArtifactSlot0, kArtifactFrameHighlight);
    } else {
        UpdateArtifactSlot(slot + kArtifactHighlight0, kNone);
        UpdateArtifactSlot(slot + kArtifactSlot0, artifact);
    }
}

void HeroScreenWindow::UpdateAllSlots() {
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) UpdateSlot(slot);
}

void HeroScreenWindow::UpdateBackpack() {
    const HeroState& h = Hero();
    // HD_SOD 0x01039c20 (HiHook 0x4db460): the five widgets get artifact.def back, then a spell scroll shows its spell
    const bool hdScroll = mod::Current().hd.spellScroll;
    if (hdScroll)
        for (int i = 0; i < kBackpackShown; ++i) HdScrollPicture(i + kBackpack0, nullptr);
    UpdateBackpackOriginal();
    if (hdScroll)
        for (int i = 0; i < kBackpackShown; ++i)
            if (h.backpack[i].id == kSpellScroll) HdScrollPicture(i + kBackpack0, &h.backpack[i]);
}

void HeroScreenWindow::UpdateBackpackOriginal() {
    const HeroState& h = Hero();
    for (int i = 0; i < 5; ++i) UpdateArtifactSlot(i + 0x28, h.backpack[i].id);
    const bool more = game::LastBackpackIndex(h) + 1 > 5;
    BroadcastMessage(kMsgWidget, more ? kCmdClearStatus : kCmdSetStatus, kBackpackLeft, kStDimmedNoDraw);
    BroadcastMessage(kMsgWidget, more ? kCmdClearStatus : kCmdSetStatus, kBackpackRight, kStDimmedNoDraw);
    BroadcastMessage(kMsgWidget, more ? kCmdSetStatus : kCmdClearStatus, kBackpackLeft, kStActive);
    BroadcastMessage(kMsgWidget, more ? kCmdSetStatus : kCmdClearStatus, kBackpackRight, kStActive);
}

void HeroScreenWindow::UpdateStats() {
    const HeroState& h = Hero();
    for (int i = 0; i < 4; ++i) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = i + 0x2e;
        const std::string t = std::to_string(PrimarySkill(h, i));
        m.text = t.c_str();
        BroadcastMessage(m);
    }
    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kLuck, world.HeroLuck(h) + 3);
    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kMorale, world.HeroMorale(h) + 3);
}

void HeroScreenWindow::UpdateArmies() {
    const HeroState& h = Hero();
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
        if (h.armyTypes[slot] == -1) {
            BroadcastMessage(kMsgWidget, kCmdClearStatus, slot + kArmyIcon0, kStDrawn);
            BroadcastMessage(kMsgWidget, kCmdClearStatus, slot + kArmyCount0, kStDrawn);
            BroadcastMessage(kMsgWidget, state.armyStripLive ? kCmdSetStatus : kCmdClearStatus, slot + kArmySlot0, kStDrawn);
            continue;
        }
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, slot + kArmyIcon0, h.armyTypes[slot] + 2);
        BroadcastMessage(kMsgWidget, kCmdSetStatus, slot + kArmyIcon0, kStDrawn);
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = slot + kArmyCount0;
        const std::string t = std::to_string(h.armyCounts[slot]);
        m.text = t.c_str();
        BroadcastMessage(m);
        BroadcastMessage(kMsgWidget, kCmdSetStatus, slot + kArmyCount0, kStDrawn);
        const int id = slot + kArmySlot0;
        if (state.armySlot == slot) {
            if (state.armyStripLive)
                WidgetClearStatus(id, kStDrawn);
            else
                WidgetSetStatus(id, kStDrawn);
        } else if (state.armyStripLive && state.armySlot >= 0 && h.armyTypes[slot] == h.armyTypes[state.armySlot]) {
            WidgetSetStatus(id, kStDrawn);
        } else {
            WidgetClearStatus(id, kStDrawn);
        }
    }
}

void HeroScreenWindow::HeroScreenUpdate() {
    UpdateArmies();
    // g_windowManager->broadcastMessage: the manager passes it to its windows.
    ui.wm->BroadcastMessage(kMsgWidget, state.armySlot == -1 ? kCmdSetStatus : kCmdClearStatus, kMixedArmy,
                            kStUpdate | kStDimmed);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void HeroScreenWindow::SetupHeroView() {
    HeroState& h = Hero();
    int noDismiss = state.noDismiss;
    if (h.isVisible && h.objectBelowFlag && h.objectTypeUnder == kTownObject) noDismiss = 1;
    if (game::CheckForDefeatedHeroLoss(*world.game, h, *world.heroTables)) noDismiss = 1;
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer]).
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied: the colours below).
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];

    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    auto setText = [&](int id, const std::string& t) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = id;
        m.text = t.c_str();
        BroadcastMessage(m);
    };
    setText(0x1, game::HeroNameText(h));
    setText(kLevelClass, Sprintf(world.General(kTextLevelClass), int(h.level), HeroClassName(world, h).c_str()));
    if (world.castleOpen)
        WidgetClearStatus(kLocatorFrame, kStDrawn);
    else
        UpdateHeroLocators();
    for (int i = 0; i < game::kArmySlotCount; ++i) BroadcastMessage(kMsgWidget, kCmdClearStatus, i + kArmySlot0, kStDrawn);
    if (!noDismiss && !world.castleOpen && (local.townCount || local.heroCount != 1)) {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kDismiss, kStActive | kStDrawn);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kDismiss, kStDimmedNoDraw);
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kDismiss, kStDimmedNoDraw);
    }
    {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetImage;
        m.codeY = kPortrait;
        m.text = world.Portrait(h.picture, true);
        BroadcastMessage(m);
    }
    UpdateStats();
    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kSpecialtyIcon, h.id);
    CheckIconFrame(world, *this, kSpecialtyIcon);  // QR-Q8-7: un44.def has 156 frames, a save's hero id 156..255
    const char* specialty = SpecialtyShortText(world, h);
    const std::optional<std::string> specialtyText = specialty ? FormatWithoutArguments(specialty) : std::nullopt;
    if (specialtyText)
        setText(kSpecialtyText, *specialtyText);
    else
        world.Refuse(__LINE__);  // the text past g_heroSpecificAbilities, or a '%' conversion without an argument
    setText(0x70, std::to_string(h.experience));
    if (h.unk48 & kTightFormation) {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kTight, kStHighlighted);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kLoose, kStHighlighted);
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kLoose, kStHighlighted);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kTight, kStHighlighted);
    }
    // hasSecondarySkill(Tactics): the position byte (+0xf8, unsigned), GOG 0x4e1daa; not the level (TH-A5).
    if (uint8_t(h.secSkillPosition[kTactics]) > 0) {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kFormation, kStActive | kStDrawn);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kFormation, kStDimmedNoDraw);
        BroadcastMessage(kMsgWidget, (h.unk48 & kTacticsFormation) ? kCmdSetStatus : kCmdClearStatus, kFormation, kStHighlighted);
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kFormation, kStDimmedNoDraw);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kFormation, kStHighlighted);
    }
    const std::optional<int32_t> maxMana = adv::MaxSpellPoints(h, *world.heroTables);
    if (!maxMana) world.Refuse(__LINE__);
    setText(0x71, Sprintf("%d/%d", int(h.spellPoints), maxMana.value_or(0)));
    BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kCrest, h.owner == -1 ? 8 : h.owner);
    UpdateArmies();
    for (int i = 0; i < 8; ++i) {
        if (i < h.secSkillCount) {
            const int skill = game::NthSecondarySkill(h, i);
            if (skill < 0) {  // more skills counted than placed: record -1 of the skill table (SkillMinus1Field)
                const int level = SkillMinus1Level(h);
                const std::optional<std::string> levelName = SkillLevelNameAt(world, level, false);
                const std::string* name = SkillMinus1Field(world, 0);
                // The icon's frame 3 * -1 + level + 2: below 0 the draw indexes the frame vector before its start.
                if (level - 1 < 0 || !levelName || !name) {
                    world.Refuse(__LINE__);
                    continue;
                }
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, i + kSkillIcon0, level - 1);
                setText(i + kSkillName0, *name);
                setText(i + kSkillLevel0, *levelName);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillIcon0, kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillName0, kStDrawn);
                BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillLevel0, kStDrawn);
                continue;
            }
            // g_secondarySkillLevels[level - 1] unchecked: a placed skill of level <= 0 or > 3 (SkillLevelNameAt).
            const std::optional<std::string> levelName = SkillLevelNameAt(world, h.secSkill[skill], false);
            const int frame = skill * 3 + h.secSkill[skill] + 2;  // the icon: 3 frames a skill (basic..expert) after 3 leading frames
            if (!levelName || frame < 0) {
                world.Refuse(__LINE__);
                continue;
            }
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, i + kSkillIcon0, frame);
            CheckIconFrame(world, *this, i + kSkillIcon0);  // a level byte past expert: frames past secskill.def's 87
            setText(i + kSkillName0, world.db->secondarySkills[size_t(skill)].name);
            setText(i + kSkillLevel0, *levelName);
            BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillIcon0, kStDrawn);
            BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillName0, kStDrawn);
            BroadcastMessage(kMsgWidget, kCmdSetStatus, i + kSkillLevel0, kStDrawn);
        } else {
            BroadcastMessage(kMsgWidget, kCmdClearStatus, i + kSkillIcon0, kStDrawn);
            BroadcastMessage(kMsgWidget, kCmdClearStatus, i + kSkillName0, kStDrawn);
            BroadcastMessage(kMsgWidget, kCmdClearStatus, i + kSkillLevel0, kStDrawn);
        }
    }
    UpdateAllSlots();
    UpdateBackpack();
    BroadcastMessage(kMsgWidget, kCmdSetStatus, kMixedArmy, kStDimmedNoDraw);
    if (!MayChange()) {
        for (int id : {0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x7f, 0x81, 0x7a, 0x7c, 0x7e}) GetWidget(id)->Enable(false);
        GetWidget(kExit)->Enable(true);
    }
}

void HeroScreenWindow::MessageUpdate(const std::string& text) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusBar;
    m.text = text.c_str();
    BroadcastMessage(m);
    DrawWindow(true, kStatusBorder, kStatusBar);
}

// THeroScreenWindow::updateHeroScreenStatusBar GOG 0x4db660
void HeroScreenWindow::UpdateStatusBar(const Message& msg) {
    if (state.dragged.id != kNone) return;
    const HeroState& h = Hero();
    const int id = msg.codeY;
    std::string t;
    if (id >= kPrimary0 && id < kPrimary0 + game::kPrimarySkillCount) {
        t = Sprintf(HeroScreenText(world, 1), TextLine(world.db->texts, game::TextFileId::PrimaryStatNames, id - kPrimary0));
    } else if (id == kPortrait) {
        t = Sprintf(world.General(kTextHeroRollover), game::HeroNameText(h).c_str(),
                    HeroClassName(world, h).c_str());
    } else if (id == kMorale) {
        const int m = world.HeroMorale(h);
        t = HeroScreenText(world, m > 0 ? 3 : m == 0 ? 4 : 5);
    } else if (id == kLuck) {
        const int l = world.HeroLuck(h);
        t = HeroScreenText(world, l > 0 ? 6 : l == 0 ? 7 : 8);
    } else if (id >= kArmySlot0 && id < kArmySlot0 + game::kArmySlotCount) {
        const int slot = id - kArmySlot0;
        const int sel = state.armySlot;
        if (sel == -1) {
            t = h.armyTypes[slot] != -1 ? Sprintf(HeroScreenText(world, 10), ArmyName(world, h.armyTypes[slot], 1))
                                         : std::string(HeroScreenText(world, 11));
        } else if (sel == slot) {
            t = Sprintf(HeroScreenText(world, 10), ArmyName(world, h.armyTypes[slot], 1));
        } else if (world.castleOpen) {
            t = h.armyTypes[slot] != -1 ? Sprintf(HeroScreenText(world, 10), ArmyName(world, h.armyTypes[slot], 1))
                                         : std::string(HeroScreenText(world, 11));
        } else if (h.armyTypes[slot] == -1) {
            t = Sprintf(HeroScreenText(world, state.armyStripLive ? 20 : 12), ArmyName(world, h.armyTypes[sel], 2));
        } else if (h.armyTypes[slot] == h.armyTypes[sel]) {
            t = Sprintf(HeroScreenText(world, 19), ArmyName(world, h.armyTypes[slot], 2));
        } else {
            t = Sprintf(HeroScreenText(world, 13), ArmyName(world, h.armyTypes[sel], 1), ArmyName(world, h.armyTypes[slot], 1));
        }
    } else if (id >= kArtifactSlot0 && id < kArtifactSlot0 + game::kArtifactSlotCount) {
        t = ArtifactRollover(world, h.bodyArtifacts[id - kArtifactSlot0]);
    } else if (id >= kBackpack0 && id < kBackpack0 + kVisibleBackpackSlots) {
        t = ArtifactRollover(world, h.backpack[id - kBackpack0]);
    } else if (id == 0x6b || id == 0x76 || id == 0x8b) {
        t = HeroScreenText(world, 27);
    } else if (id == 0x6c || id == 0x70 || id == 0x77) {
        t = HeroScreenText(world, 9);
    } else if (id == 0x6d || id == 0x71 || id == 0x78) {
        t = HeroScreenText(world, 22);
    } else if (id == kLoose) {
        t = HeroScreenText(world, 23);
    } else if (id == kTight) {
        t = HeroScreenText(world, 24);
    } else if (id == kFormation) {
        t = HeroScreenText(world, (h.unk48 & kTacticsFormation) ? 25 : 26);
    } else if (id == kMixedArmy) {
        t = Sprintf(HeroScreenText(world, 20), world.General(kTextCreaturesPlural));
    } else if (id == kQuestLog) {
        t = HeroScreenText(world, 0);
    } else if (id == kDismiss) {
        t = Sprintf(HeroScreenText(world, 16), game::HeroNameText(h).c_str(),
                    HeroClassName(world, h).c_str());
    } else if (id == kExit) {
        t = HeroScreenText(world, 17);
    } else {
        int nth = -1;
        if (id >= kSkillIcon0 && id <= kSkillIcon0 + 7)
            nth = id - kSkillIcon0;
        else if (id >= kSkillName0 && id <= kSkillName0 + 7)
            nth = id - kSkillName0;
        else if (id >= kSkillLevel0 && id <= kSkillLevel0 + 7)
            nth = id - kSkillLevel0;
        if (nth >= 0 && nth < h.secSkillCount) {
            const int skill = game::NthSecondarySkill(h, nth);
            // getNthSS's -1 (more skills counted than placed, 0x4dbc0a): record -1 of the skill table (its name: skill
            // 27's basic description) with g_secondarySkillLevels[level byte] (SkillLevelNameAt).
            if (skill < 0) {
                const std::optional<std::string> levelName = SkillLevelNameAt(world, SkillMinus1Level(h), true);
                const std::string* name = SkillMinus1Field(world, 0);
                if (!levelName || !name) {
                    world.Refuse(__LINE__);
                    return;
                }
                MessageUpdate(Sprintf(HeroScreenText(world, 21), levelName->c_str(), name->c_str()));
                return;
            }
            const std::optional<std::string> levelName = SkillLevelNameAt(world, h.secSkill[skill], true);
            if (!levelName) {  // g_secondarySkillLevels[level - 1] past the known pointers (TH-A5)
                world.Refuse(__LINE__);
                return;
            }
            t = Sprintf(HeroScreenText(world, 21), levelName->c_str(), world.db->secondarySkills[size_t(skill)].name.c_str());
        }
    }
    MessageUpdate(t);
}

void HeroScreenWindow::ViewStat(int stat, bool quick) {
    NormalDialogArgs a;
    a.text = ArrayText(world.db->texts, 0, stat);
    a.type = quick ? kQuickDialog : kDialog;
    a.y = world.InfoBoxY();
    a.res1 = stat + 31;
    a.extra1 = int(uint16_t(PrimarySkill(Hero(), stat))) | 0x10000;
    world.host->NormalDialog(a);
}

void HeroScreenWindow::ViewArtifact(const HeroArtifact& art, bool quick) { screens::ViewArtifact(world, art, quick); }

void ViewArtifact(const ScreenWorld& world, const HeroArtifact& art, bool quick) {
    NormalDialogArgs a;
    a.text = ArtifactDescription(world, art);
    a.type = quick ? kQuickDialog : kDialog;
    a.y = world.InfoBoxY();
    if (art.id == kSpellScroll) {
        a.res1 = 9;
        a.extra1 = art.extra;
    }
    world.host->NormalDialog(a);
}

void HeroScreenWindow::HandleArtifactClick(int code, bool rightMouse) {
    HeroState& h = Hero();
    const int slot = code - kArtifactSlot0;
    const HeroArtifact old = h.bodyArtifacts[slot];
    const game::HeroTables& t = *world.heroTables;
    const game::HeroWorld hw = world.HeroWorld();
    auto refresh = [&] {
        UpdateStats();
        UpdateAllSlots();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    };
    if (state.dragged.id == kNone) {
        if (old.id == kNone) return;
        if (rightMouse) {
            // Inlined here: hero::showDisassembleArtifactDialog GOG 0x4d9b30 (the combination's question and split)
            // Inlined here: hero::showAssembleArtifactDialog GOG 0x4d9cc0 (a part's question and assembly)
            if (world.game->mapKind >= kMapKindSod && !state.viewOnly) {
                const game::ArtifactInfo& info = (*t.artifacts)[size_t(old.id)];
                if (info.comboIndex != -1) {
                    NormalDialogArgs a;
                    a.text = ArtifactDescription(world, HeroArtifact{old.id, -1}) + "\n\n" + world.General(kTextDisassemblyPrompt);
                    a.type = 2;
                    a.y = world.InfoBoxY();
                    if (world.host->NormalDialog(a) == kAccept) {
                        if (!game::DisassembleCombination(h, slot, t, hw)) world.Refuse(__LINE__);
                        refresh();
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
                            refresh();
                        }
                        return;
                    }
                }
            }
            ViewArtifact(old, rightMouse);
        } else if (slot == kSlotSpellbook) {
            // host: HeroMagicTerrain - hero::getSpecialTerrain GOG 0x4e4fa0 (the hero's magic ground)
            RunSpellbook(world, state.currentHero, world.host->HeroMagicTerrain(state.currentHero));
        } else if (slot == kSlotWarMachine4 && !state.viewOnly) {
            NormalDialogArgs a;
            a.text = world.General(kTextCatapultEquipped);
            a.res1 = 8;
            a.extra1 = 3;
            world.host->NormalDialog(a);
        } else if (MayChange()) {
            state.dragged = old;
            if (!game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
            refresh();
            world.host->SetPointer(state.dragged.id, 4);
        }
        return;
    }
    if (rightMouse) return;
    const std::optional<bool> fits = adv::CanReplaceArtifactInSlot(h, state.dragged.id, slot, t, hw);
    if (!fits) world.Refuse(__LINE__);
    if (!fits.value_or(false)) return;
    auto offer = [&] {
        if (world.game->mapKind < kMapKindSod) return;
        // hero::offerCombinationArtifactAssembly indexes m_players by the hero's owner byte unchecked (a hacked
        // owner: the overlaid record's bits, map::OfferOwnerCombinationAssembly).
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
        UpdateStats();
        state.dragged.id = kNone;
        UpdateAllSlots();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        world.host->SetPointer(0, 0);
    } else {
        if (!game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
        game::EquipArtifact(h, state.dragged, slot, t, hw);
        offer();
        UpdateStats();
        state.dragged = old;
        UpdateAllSlots();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        world.host->SetPointer(state.dragged.id, 4);
    }
}

void HeroScreenWindow::HandleBackpackClick(int code, bool rightMouse) {
    if (state.viewOnly) return;  // the right click too, as SoD_SP does
    HeroState& h = Hero();
    const int index = code - kBackpack0;
    const HeroArtifact old = h.backpack[index];
    if (state.dragged.id == kNone) {
        if (old.id == kNone) return;
        if (rightMouse) {
            ViewArtifact(old, rightMouse);
            return;
        }
        if (!(world.LocalHuman(world.currentPlayer))) return;
        state.dragged = old;
        game::RemoveBackpackArtifact(h, int16_t(index));
        UpdateBackpack();
        UpdateAllSlots();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        world.host->SetPointer(state.dragged.id, 4);
        return;
    }
    if (rightMouse) return;
    if (!PutInBackpack(h, state.dragged, index)) {
        NormalDialogArgs a;
        // Inlined here: hero::getBackpackError GOG 0x4e2ed0 (the full backpack's line, else the artifact's format)
        a.text = int8_t(h.backpackCount) >= game::kBackpackSize
                     ? std::string(world.General(kTextBackpackFull))
                     : Format1(world.General(kTextBackpackFormat), (*world.heroTables->artifacts)[size_t(state.dragged.id)].name.c_str());
        world.host->NormalDialog(a);
        return;
    }
    UpdateBackpack();
    state.dragged.id = kNone;
    UpdateAllSlots();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    world.host->SetPointer(0, 0);
}

bool HeroScreenWindow::MayChange() const { return !state.viewOnly && world.LocalHuman(world.currentPlayer); }

bool SodSpEatsHeroClick(const Message& msg, const HeroState& h) {
    if (!mod::SodSpLoaded() || msg.id != kMsgWidget || msg.codeX != kEvSelect ||
        !(msg.qualifier & (kModShift | kModControl)))
        return false;
    const int slot = msg.codeY - HeroScreenWindow::kArmySlot0;
    if (slot < 0 || slot >= game::kArmySlotCount) return false;
    return h.armyTypes[slot] != -1 && h.armyCounts[slot] < 1;
}

int HeroScreenWindow::WindowHandlerOriginal(Message& msg) {
    int exitFlag = 0;
    // SoD_SP's look (single player only) moves g_currentPlayer: the timer's isExpired finds no local human there and the
    // window stays open.
    const int result = state.viewOnly ? WindowEx::WindowHandler(msg) : AdvPopup::WindowHandler(msg);
    if (result) return result;
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    const bool rightMouse = (msg.qualifier & kModRight) != 0;
    if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (ui.wm->lastHover == msg.codeY) return kConsume;
        ui.wm->lastHover = msg.codeY;
        UpdateStatusBar(msg);
        return kConsume;
    }
    constexpr int kLeftShift = 0x2a, kRightShift = 0x36;
    if (msg.id == kMsgKeyUp && (msg.codeX == kLeftShift || msg.codeX == kRightShift)) {
        ui.wm->lastHover = -1;
        ui.input->ForceMouseMove();
    }
    if (msg.id == kMsgKeyDown && (msg.codeX == kLeftShift || msg.codeX == kRightShift)) {
        ui.wm->lastHover = -1;
        ui.input->ForceMouseMove();
    }
    if (msg.id != kMsgWidget) return kConsume;
    ui.wm->lastHover = -1;
    HeroState& h = Hero();
    const bool dragging = state.dragged.id != kNone;
    const int type = rightMouse ? kQuickDialog : kDialog;
    auto dialog = [&](const std::string& text, int t) {
        NormalDialogArgs a;
        a.text = text;
        a.type = t;
        world.host->NormalDialog(a);
    };
    switch (msg.codeX) {
    case kEvDeselect:
        if (rightMouse) break;
        switch (msg.codeY) {
        case kDismiss: {
            NormalDialogArgs a;
            a.text = world.General(kTextDismissPrompt);
            a.type = 2;
            if (world.host->NormalDialog(a) == kAccept) exitFlag = 1;
            break;
        }
        case kBackpackLeft:
            game::RotateBackpackLeft(h);
            // covers: hero::getLastBackpackIndex GOG 0x4dbd90 via UpdateBackpack -> LastBackpackIndex
            UpdateBackpack();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kBackpackRight:
            game::RotateBackpackRight(h);
            UpdateBackpack();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kMixedArmy:
            state.armyStripLive = 1;
            UpdateArmies();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kLoose:
            h.unk48 &= ~kTightFormation;
            SetupHeroView();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kTight:
            h.unk48 |= kTightFormation;
            SetupHeroView();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kFormation:
            h.unk48 ^= kTacticsFormation;
            SetupHeroView();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            break;
        case kQuestLog:
            world.host->QuestLog(h.owner);
            break;
        }
        break;
    case kEvSelect:
    case kEvRightSelect: {
        const int id = msg.codeY;
        if (id >= kPrimary0 && id < kPrimary0 + game::kPrimarySkillCount) {
            if (!dragging) ViewStat(id - kPrimary0, rightMouse);
        } else if (id == kPortrait) {
            if (!dragging) dialog(HeroBiography(world, h, h), type);
        } else if (id == kMorale) {
            if (!dragging) world.host->MoraleInfo(state.currentHero, type);
        } else if (id == kLuck) {
            if (!dragging) world.host->LuckInfo(state.currentHero, type);
        } else if (id == 0x6b || id == 0x76 || id == 0x8b) {
            if (!dragging) {
                // windowHandler reads only the description (QR1-T8).
                if (const char* text = SpecialtyDescriptionText(world, h))
                    dialog(text, type);
                else
                    world.Refuse(__LINE__);  // g_heroSpecificAbilities[id]'s description past the table
            }
        } else if (id == 0x6d || id == 0x71 || id == 0x78) {
            if (!dragging) {
                const std::optional<int32_t> maxMana = adv::MaxSpellPoints(h, *world.heroTables);
                if (!maxMana) world.Refuse(__LINE__);
                dialog(Sprintf(world.General(kTextSpellPointsDetails), game::HeroNameText(h).c_str(),
                               int(h.spellPoints), maxMana.value_or(0)),
                       type);
            }
        } else if (id == 0x6c || id == 0x70 || id == 0x77) {
            if (!dragging) {
                const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *world.levelConstants);
                if (!next) world.Refuse(__LINE__);
                dialog(Sprintf(world.General(kTextExperienceDetails), int(h.level), next.value_or(0), h.experience), type);
            }
        } else if (id >= kArmySlot0 && id < kArmySlot0 + game::kArmySlotCount) {
            const int slot = id - kArmySlot0;
            if (!rightMouse && state.armySlot == -1) {
                if (h.armyTypes[slot] != -1) {
                    state.armySlot = slot;
                    HeroScreenUpdate();
                }
            } else if ((rightMouse && h.armyTypes[slot] != -1) || (!rightMouse && state.armySlot == slot)) {
                state.armyStripLive = 0;
                int armies = 0;  // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
                for (int k = 0; k < game::kArmySlotCount; ++k) armies += h.armyTypes[k] != -1;
                world.host->ViewArmyOf({h.armyTypes, h.armyCounts}, slot, state.currentHero, -1, 0x77, 0x14,
                                       !world.castleOpen && armies > 1, rightMouse);
                if (!rightMouse) state.armySlot = -1;
                SetupHeroView();
                DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            } else if (!rightMouse && world.castleOpen) {
                if (h.armyTypes[slot] != -1) {
                    state.armySlot = slot;
                    HeroScreenUpdate();
                }
            } else if (!rightMouse) {
                const int sel = state.armySlot;
                if ((state.armyStripLive || (msg.qualifier & kModShiftKeys)) &&
                    (h.armyTypes[slot] == -1 || h.armyTypes[slot] == h.armyTypes[sel])) {
                    state.armyStripLive = 0;
                    world.host->SplitArmy(state.currentHero, sel, slot);
                } else if (h.armyTypes[slot] == h.armyTypes[sel]) {
                    h.armyCounts[slot] += h.armyCounts[sel];
                    h.armyCounts[sel] = 0;
                    h.armyTypes[sel] = -1;
                } else {
                    game::ArmyGroupSwap(h.armyTypes, h.armyCounts, slot, h.armyTypes, h.armyCounts, sel);
                }
                state.armySlot = -1;
                HeroScreenUpdate();
            }
            if (!rightMouse) {
                ui.wm->lastHover = -1;
                UpdateStatusBar(msg);
            }
        } else if (id >= kArtifactSlot0 && id < kArtifactSlot0 + game::kArtifactSlotCount) {
            // covers: THeroScreenWindow::updateSlot GOG 0x4daf90 via HandleArtifactClick -> UpdateAllSlots -> UpdateSlot (retail
            // inlines updateAllSlots' loop at some of the inlined handleArtifactClick's sites)
            HandleArtifactClick(id, rightMouse);
        } else if (id >= kBackpack0 && id < kBackpack0 + kVisibleBackpackSlots) {
            HandleBackpackClick(id, rightMouse);
        } else if (id >= kLocator0 && id < kLocator0 + kHeroLocatorCount) {
            if (rightMouse) {
                // BT-Q8-5: a locator over hero -1 (a hacked hero list) makes TQuickHeroWindow on getHero(-1)'s NULL
                // (block 0x4de2f8; the window faults at 0x52ebe5); an id past the heroes reads past m_heroes.
                const int32_t hero = local.heroes[size_t(topHero + id - kLocator0)];
                if (hero < 0 || size_t(hero) >= world.game->heroes.size()) {
                    world.Crash(__LINE__);
                    break;
                }
                // host: QuickHero - TQuickHeroWindow::TQuickHeroWindow GOG 0x52ead0 (App::QuickHero, at 0x1a4 / 0x140)
                // host: QuickHero - TQuickTownWindow::quickWindowWait GOG 0x530d30 (the window's quick view)
                // host: QuickHero - TQuickHeroWindow::~TQuickHeroWindow GOG 0x52f3d0
                world.host->QuickHero(hero);
                break;
            }
            if (state.armySlot != -1 || dragging) break;
            // With the castle open setupHeroView leaves the locators alone: one past the player's heroes still takes
            // clicks and selects hero -1 (the original reads the record before the hero array). Not reproduced.
            if (local.heroes[size_t(topHero + id - kLocator0)] < 0 ||
                local.heroes[size_t(topHero + id - kLocator0)] >= int32_t(world.game->heroes.size())) {
                world.Refuse(__LINE__);
                break;
            }
            state.heroPosition = topHero + id - kLocator0;
            state.currentHero = local.heroes[size_t(state.heroPosition)];
            SetupHeroView();
            DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        } else if (id == kQuestLog) {
            if (rightMouse) dialog(HelpText(world.db->texts, kAdventureHelpBlock, kQuestLogHelp, true), 4);
        } else if (id == kDismiss) {
            if (rightMouse) dialog(HeroScreenText(world, 28), 4);
        } else if (id == kLoose) {
            if (rightMouse) dialog(HeroScreenText(world, 29), 4);
        } else if (id == kTight) {
            if (rightMouse) dialog(HeroScreenText(world, 30), 4);
        } else if (id == kFormation) {
            if (rightMouse) dialog(HeroScreenText(world, 31), 4);
        } else if (id == kMixedArmy) {
            if (rightMouse) dialog(HeroScreenText(world, 32), 4);
        } else if (!dragging && !state.viewOnly) {
            int nth;
            if (id >= kSkillIcon0 && id <= kSkillIcon0 + 7)
                nth = id - kSkillIcon0;
            else if (id >= kSkillName0 && id <= kSkillName0 + 7)
                nth = id - kSkillName0;
            else if (id < kSkillLevel0 || id > kSkillLevel0 + 7)
                break;
            else
                nth = id - kSkillLevel0;
            if (nth >= h.secSkillCount) break;
            const int skill = game::NthSecondarySkill(h, nth);
            if (skill < 0) {  // the skill table's record -1 (0x4de566): the dword at +4 * level of it
                const int level = SkillMinus1Level(h);
                const std::string* text = SkillMinus1Field(world, level);
                if (!text || level - 1 < 0) {  // (a frame below 0 for the dialog's picture)
                    world.Refuse(__LINE__);
                    break;
                }
                NormalDialogArgs a;
                a.text = *text;
                a.type = type;
                a.res1 = 0x14;
                a.extra1 = level - 1;
                world.host->NormalDialog(a);
                break;
            }
            // A hacked level byte (TH-A5) reads another dword of the table; the picture's frame follows the byte.
            const std::string* text = SkillTraitsDword(world, skill, h.secSkill[skill]);
            const int frame = 3 * skill + h.secSkill[skill] + 2;
            if (!text || frame < 0) {  // an unknown dword (a string read through it) or a frame below 0
                world.Refuse(__LINE__);
                break;
            }
            NormalDialogArgs a;
            a.text = *text;
            a.type = type;
            a.res1 = 0x14;
            a.extra1 = frame;
            world.host->NormalDialog(a);
        }
        break;
    }
    }
    if (exitFlag) {
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = 10;
        msg.codeX = 10;
        return kForward;
    }
    return kConsume;
}

void RunHeroView(ScreenWorld& world, HeroScreenState& state, int heroId, int noDismiss, bool quickView) {
    state.noDismiss = noDismiss;
    state.heroId = heroId;
    state.dragged.id = -1;
    state.armyStripLive = 0;
    state.currentHero = heroId;
    HeroScreenWindow window(world, state);
    SetWinText(world, window, 6);
    state.heroPosition = FindHero(world, world.game->heroes[size_t(heroId)].id);
    window.SetupHeroView(); const HdMouseScope mouse(world.ui->input, HdHeroScreen(*world.ui));
    if (quickView)
        world.ui->wm->DoQuickView(&window);
    else
        window.DoModal(false);
}

int HeroViewFramed(HeroViewFrame& f, int hero, int alreadyFaded, bool quickView) {
    map::NewMapGame& g = *f.game;
    mod::SodSpEventHero(g, f.currentPlayer);
    // HD+ (HiHook on heroView, 0x01099a20): no hero, or another player's hero: no screen. SoD_SP's link lies outside of it
    // and calls the original itself (GetOriginalFunc, 0x10023825), so with SoD_SP loaded HD+'s never runs.
    if (mod::Current().hd.plus && !mod::SodSpLoaded() && f.localPlayer >= 0) {
        if (hero == -1) return 0;
        if (hero >= 0 && size_t(hero) < g.heroes.size()) {
            const int owner = int8_t(g.heroes[size_t(hero)].owner);
            if (owner != -1 && owner != f.localPlayer) return 0;
        }
    }
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return -1;
    constexpr int kTrimLoopingSounds = 4;  // trimLoopingSounds(4): the looping samples kept
    if (f.trimLoopingSounds) f.trimLoopingSounds(kTrimLoopingSounds);
    game::HeroState& h = g.heroes[size_t(hero)];
    // g_currentPlayer->isLocalHuman() && its m_currHeroId == the hero's id: off a hero entrance cell the current hero
    // is demobilized.
    const int32_t cp = f.currentPlayer;
    // (SoD_SP's look at a hero moves g_currentPlayer by a byte while the screen is open, so the test never holds.)
    if (!f.viewOnly && cp >= 0 && cp < map::kPlayerCount && f.localHuman[size_t(cp)] && g.players[size_t(cp)].currentHero == h.id) {
        const map::MapBody& body = g.map.map.body;
        // advManager::getCell(curr->getLocation()) GOG 0x412bd0: the position packed into a type_point (10-bit x and
        // y, 4-bit z), cell (0, 0, 0) for a point type_point::isValid refuses (x or y outside the map; z not tested).
        // A level past the cells is unknown memory: refused.
        const int64_t at = adv::AdvCellIndex(adv::MakePoint(h.x, h.y, h.z), g.map.scenario.mapWidth,
                                             g.map.scenario.mapHeight, body.size);
        if (at < 0 || at >= int64_t(body.cells.size())) return -1;
        const map::MapCell& cell = body.cells[size_t(at)];
        constexpr int32_t kHeroObject = content::Raw(content::ObjectType::Hero);
        constexpr uint16_t kEntrance = 0x1000;  // MapCell::flags: the trigger (entrance) bit
        if (cell.objectType != kHeroObject || !(cell.flags & kEntrance)) {
            if (!f.demobilizeCurrHero || f.demobilizeCurrHero() != 0) return -1;
        }
    }
    const int ret = f.window ? f.window() : 0;
    if (!quickView && f.reseed) f.reseed();
    if (ret == kHeroViewDismissReturn) {
        if (!f.dismissed || f.dismissed(hero, alreadyFaded != 0) != 0) return -1;
        return 1;
    }
    const game::HeroWorld hw = map::HeroWorldOf(g, f.rus);
    const std::optional<int32_t> m = game::CalcMaxMovement(h, *f.tables, hw);  // hero::getMobility GOG 0x4e4990
    if (!m) return -1;
    h.maxMovement = *m;
    return 0;
}

}  // namespace h3::ui::screens
