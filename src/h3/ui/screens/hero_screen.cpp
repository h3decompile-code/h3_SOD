#include "h3/ui/screens/hero_screen.h"

#include "h3/map/player_record.h"
#include "h3/ui/screens/spellbook.h"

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
constexpr int kTactics = Raw(content::SecondarySkill::Tactics);
constexpr int kTownObject = Raw(content::ObjectType::Town);
constexpr int kDialog = 1, kQuickDialog = 4, kStatDialogY = 28;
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

// g_secondarySkillLevels (GOG 0x6a7570, skilllev.txt lines 0..2) indexed by a level byte as the original does:
// [level] at 0x6a756c + 4 * level. Below 1 it reads the pointers before the array, Help.txt's Recruit window block (13,
// three {rollover, right click} pairs ending at 0x6a756c); above 3 globals of unknown content (nullopt).
std::optional<std::string> SkillLevelNameAt(const ScreenWorld& w, int level) {
    if (level >= 1 && level <= 3) return std::string(TextLine(w.db->texts, game::TextFileId::SkillLevelNames, level - 1));
    if (level <= 0 && level >= -5) {
        const int cell = level + 5;  // 0..5: pair cell / 2, the right click on odd cells
        return std::string(HelpText(w.db->texts, 13, cell / 2, (cell & 1) != 0));
    }
    return std::nullopt;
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
    // A row past the table (a save's hero id 156..255): the original reads a char* from the bytes there.
    if (size_t(h.id) >= specialties.size() || specialties[size_t(h.id)].pastTable) return nullptr;
    return specialties[size_t(h.id)].shortName.c_str();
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

std::string ArtifactDescription(const ScreenWorld& w, const HeroArtifact& a) {
    const std::string& d = (*w.heroTables->artifacts)[size_t(a.id)].description;
    if (a.id != kSpellScroll) return d;
    std::string result;
    size_t at = 0;
    while (at < d.size() && d[at] != '[') result += d[at++];
    if (at < d.size() && d[at] == '[') {
        result += w.db->spells[size_t(a.extra)].name;
        while (at < d.size() && d[at] != ']') ++at;
        if (at < d.size() && d[at] == ']') ++at;
    }
    result += d.substr(at);
    return result;
}

std::string ArtifactRollover(const ScreenWorld& w, const HeroArtifact& a) {
    if (a.id == kNone) return HeroScreenText(w, 11);
    if (a.id == kSpellbook) return HeroScreenText(w, 14);
    return Sprintf(HeroScreenText(w, 15), (*w.heroTables->artifacts)[size_t(a.id)].name.c_str());
}

const char* ArmyName(const ScreenWorld& w, int type, int count) {
    const auto& c = *w.heroTables->creatures;
    if (type < 0 || size_t(type) >= c.size()) return "";
    return count == 1 ? c[size_t(type)].nameSingular.c_str() : c[size_t(type)].namePlural.c_str();
}

// hero::addToBackpack(art, slot): true when added (a write past the backpack adds nothing here).
bool PutInBackpack(HeroState& h, const HeroArtifact& art, int slot) {
    return game::AddToBackpack(h, art, slot) == 1;
}

// ---- THeroScreenWindow ----

HeroScreenWindow::HeroScreenWindow(ScreenWorld& w, HeroScreenState& s) : AdvPopup(w, 0x40, 7, 0x2a0, 0x24a, 0x12), state(s) {
    Ui& u = *w.ui;
    const bool sod = w.game->mapKind >= kMapKindSod;
    auto text = [&](int x, int y, int wd, int h, const char* font, int color, int id, int justify) {
        Own(std::make_unique<TextWidget>(u, x, y, wd, h, nullptr, font, color, id, justify, 0, 8));
    };
    auto icon = [&](int x, int y, int wd, int h, int id, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x, y, wd, h, id, def, frame, 0, false, 0, 0x10));
    };
    auto border = [&](int x, int y, int wd, int h, int id, const char* pcx) {
        Own(std::make_unique<BitmapBorder>(u, x, y, wd, h, id, pcx, 0x800));
    };
    auto button = [&](int x, int y, int wd, int h, int id, const char* def, bool end, int hotkey) {
        return Own(std::make_unique<Button>(u, x, y, wd, h, id, def, 0, 1, end, hotkey, 2));
    };
    border(0, 0, width, height, 0, sod ? "heroscr4.pcx" : "heroscr3.pcx");
    text(0x52, 0x1e, 0xdc, 0x28, "bigfont.fnt", 7, 0x1, 1);
    text(0x52, 0x39, 0xdc, 0x1e, "medfont.fnt", 1, 0x8c, 1);
    border(0x13, 0x13, 0x3a, 0x40, 0x2d, nullptr);
    text(0x14, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x67, 1);
    text(0x5a, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x68, 1);
    text(0xa0, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x69, 1);
    text(0xe6, 0x5b, 0x42, 0x12, "smalfont.fnt", 7, 0x6a, 1);
    text(0x44, 0xb8, 0x5a, 0x12, "smalfont.fnt", 1, 0x6b, 0);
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
    text(0x44, 0xcc, 0x5a, 0x12, "smalfont.fnt", 1, 0x8b, 0);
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
    for (Widget* wd : widgets) AddWidget(wd, -1);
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
    const map::PlayerState& p = world.game->players[size_t(world.localPlayer)];
    if (which >= p.heroCount) {
        WidgetClearStatus(which + kLocator0, kStActive);
        return;
    }
    const HeroState& shown = world.game->heroes[size_t(p.heroes[size_t(topHero + which)])];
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

void HeroScreenWindow::UpdateSlot(int slot) {
    const HeroState& h = Hero();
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
    if (const char* specialty = SpecialtyShortText(world, h))
        setText(kSpecialtyText, specialty);
    else
        world.Refuse(__LINE__);  // g_heroSpecificAbilities[id]'s text past the table
    setText(0x70, std::to_string(h.experience));
    if (h.unk48 & kTightFormation) {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kTight, kStHighlighted);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kLoose, kStHighlighted);
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetStatus, kLoose, kStHighlighted);
        BroadcastMessage(kMsgWidget, kCmdClearStatus, kTight, kStHighlighted);
    }
    if (h.secSkill[kTactics] > 0) {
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
                const std::optional<std::string> levelName = SkillLevelNameAt(world, level);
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
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, i + kSkillIcon0, skill * 3 + h.secSkill[skill] + 2);
            setText(i + kSkillName0, world.db->secondarySkills[size_t(skill)].name);
            setText(i + kSkillLevel0, TextLine(world.db->texts, game::TextFileId::SkillLevelNames, h.secSkill[skill] - 1));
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
    if (!world.LocalHuman(world.currentPlayer)) {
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
                const std::optional<std::string> levelName = SkillLevelNameAt(world, SkillMinus1Level(h));
                const std::string* name = SkillMinus1Field(world, 0);
                if (!levelName || !name) {
                    world.Refuse(__LINE__);
                    return;
                }
                MessageUpdate(Sprintf(HeroScreenText(world, 21), levelName->c_str(), name->c_str()));
                return;
            }
            t = Sprintf(HeroScreenText(world, 21), TextLine(world.db->texts, game::TextFileId::SkillLevelNames, h.secSkill[skill] - 1),
                        world.db->secondarySkills[size_t(skill)].name.c_str());
        }
    }
    MessageUpdate(t);
}

void HeroScreenWindow::ViewStat(int stat, bool quick) {
    NormalDialogArgs a;
    a.text = ArrayText(world.db->texts, 0, stat);
    a.type = quick ? kQuickDialog : kDialog;
    a.y = kStatDialogY;
    a.res1 = stat + 31;
    a.extra1 = int(uint16_t(PrimarySkill(Hero(), stat))) | 0x10000;
    world.host->NormalDialog(a);
}

void HeroScreenWindow::ViewArtifact(const HeroArtifact& art, bool quick) { screens::ViewArtifact(world, art, quick); }

void ViewArtifact(const ScreenWorld& world, const HeroArtifact& art, bool quick) {
    NormalDialogArgs a;
    a.text = ArtifactDescription(world, art);
    a.type = quick ? kQuickDialog : kDialog;
    a.y = kStatDialogY;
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
            if (world.game->mapKind >= kMapKindSod) {
                const game::ArtifactInfo& info = (*t.artifacts)[size_t(old.id)];
                if (info.comboIndex != -1) {
                    NormalDialogArgs a;
                    a.text = ArtifactDescription(world, HeroArtifact{old.id, -1}) + "\n\n" + world.General(kTextDisassemblyPrompt);
                    a.type = 2;
                    a.y = kStatDialogY;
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
                        a.y = kStatDialogY;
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
            RunSpellbook(world, state.currentHero, world.host->HeroMagicTerrain(state.currentHero));
        } else if (slot == kSlotWarMachine4) {
            NormalDialogArgs a;
            a.text = world.General(kTextCatapultEquipped);
            a.res1 = 8;
            a.extra1 = 3;
            world.host->NormalDialog(a);
        } else if (world.LocalHuman(world.currentPlayer)) {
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
        uint32_t& bits = world.game->players[size_t(h.owner)].combinations;
        const int r = game::OfferCombinationAssembly(
            h, slot, bits,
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

int HeroScreenWindow::WindowHandler(Message& msg) {
    int exitFlag = 0;
    const int result = AdvPopup::WindowHandler(msg);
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
                if (!SpecialtyShortText(world, h))
                    world.Refuse(__LINE__);  // g_heroSpecificAbilities[id]'s text past the table
                else
                    dialog((*world.heroTables->specialties)[size_t(h.id)].description, type);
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
                int armies = 0;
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
            HandleArtifactClick(id, rightMouse);
        } else if (id >= kBackpack0 && id < kBackpack0 + kVisibleBackpackSlots) {
            HandleBackpackClick(id, rightMouse);
        } else if (id >= kLocator0 && id < kLocator0 + kHeroLocatorCount) {
            if (rightMouse) {
                world.host->QuickHero(local.heroes[size_t(topHero + id - kLocator0)]);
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
        } else if (!dragging) {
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
            NormalDialogArgs a;
            a.text = world.db->secondarySkills[size_t(skill)].description[h.secSkill[skill] - 1];
            a.type = type;
            a.res1 = 0x14;
            a.extra1 = 3 * skill + h.secSkill[skill] + 2;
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
    window.SetupHeroView();
    if (quickView)
        world.ui->wm->DoQuickView(&window);
    else
        window.DoModal(false);
}

}  // namespace h3::ui::screens
