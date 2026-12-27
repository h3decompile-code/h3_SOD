#include "h3/ui/screens/screen.h"
#include "h3/map/overlaid_player.h"
#include "h3/ui/screens/morale_texts.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/sprite.h"
#include "h3/ui/widgets.h"

#include <cstdio>

namespace h3::ui::screens {

NormalDialogArgs NormalDialogFromCall(const std::string& text, const std::array<int32_t, 11>& args) {
    NormalDialogArgs a;
    a.text = text;
    a.type = args[0];
    a.x = args[1], a.y = args[2];
    a.res1 = args[3], a.extra1 = args[4], a.res2 = args[5], a.extra2 = args[6];
    a.special = args[7], a.timeout = args[8];
    a.res3 = args[9], a.extra3 = args[10];
    return a;
}

const char* TextLine(const game::GameTexts& t, game::TextFileId file, int line) {
    const game::TextFileSlot& s = t.File(file);
    if (line < 0) return "";
    if (!s.lines.empty()) return size_t(line) < s.lines.size() && s.lines[size_t(line)] ? s.lines[size_t(line)] : "";
    return s.res && size_t(line) < s.res->text.Count() ? s.res->text.Line(size_t(line)) : "";
}

const char* ArrayText(const game::GameTexts& t, int block, int line) {
    int at = 0;
    for (int b = 0; b < block; ++b) at += game::kArrayTextBlocks[b].count;
    return TextLine(t, game::TextFileId::ArrayText, at + line);
}

const char* HelpText(const game::GameTexts& t, int block, int entry, bool rclick) {
    int at = 0;
    for (int b = 0; b < block; ++b) at += game::kHelpBlocks[b].count;
    const auto& v = rclick ? t.Table(game::TextTableId::Help).b : t.Table(game::TextTableId::Help).a;
    return size_t(at + entry) < v.size() && v[size_t(at + entry)] ? v[size_t(at + entry)] : "";
}

std::optional<const char*> SkillLevelNameCell(const game::GameTexts& t, int32_t level) {
    constexpr int kHelpRecruit = 13, kHelpSystemOptions = 5;  // Help.txt's blocks (g_recruitHelp, g_systemOptionsHelp)
    constexpr int kZeroCell = 4, kSystemOptionsFirst = 5, kSystemOptionsCells = 2 * 48, kCreditsFirst = 101;
    if (level >= 1 && level <= 3) return TextLine(t, game::TextFileId::SkillLevelNames, level - 1);
    if (level >= -5 && level <= 0) {  // g_recruitHelp's three {text, right click} pairs end at 0x6a756c
        const int cell = level + 5;
        return HelpText(t, kHelpRecruit, cell / 2, (cell & 1) != 0);
    }
    if (level == kZeroCell) return nullptr;  // 0x6a757c: no global, zero (sprintf prints "(null)")
    if (level >= kSystemOptionsFirst && level < kSystemOptionsFirst + kSystemOptionsCells) {
        const int cell = level - kSystemOptionsFirst;  // g_systemOptionsHelp at 0x6a7580
        return HelpText(t, kHelpSystemOptions, cell / 2, (cell & 1) != 0);
    }
    if (level == kCreditsFirst || level == kCreditsFirst + 1)  // g_credits[0 / 1]
        return TextLine(t, game::TextFileId::Credits, level - kCreditsFirst);
    return std::nullopt;
}

std::optional<const char*> SkillNameCell(const game::GameDatabase& db, int32_t skill) {
    constexpr int kHeroNamesFirst = 28, kHeroNamesStride = 4;  // akSSkillTraits' 0x10-byte rows over heroStrings[156]
    if (skill >= 0 && size_t(skill) < db.secondarySkills.size()) return db.secondarySkills[size_t(skill)].name.c_str();
    const int64_t hero = (int64_t(skill) - kHeroNamesFirst) * kHeroNamesStride;
    if (skill >= kHeroNamesFirst && hero < int64_t(db.heroes.size())) return db.heroes[size_t(hero)].name.c_str();
    return std::nullopt;
}

std::optional<const char*> SkillTraitsCell(const game::GameDatabase& db, int32_t skill, int32_t field) {
    constexpr int kFields = 4, kLevels = 3, kLastSkill = game::kSecondarySkillCount - 1;
    constexpr int kHeroNamesFirst = game::kSecondarySkillCount, kClassNamesFirst = 67, kClassNamesEnd = 72;
    if (field < 0 || field >= kFields) return std::nullopt;
    const auto& skills = db.secondarySkills;
    if (skill == -1) {  // secondarySkillLevelNames' flat 81 + field: skill 27's descriptions, then unknown
        if (field >= kLevels || skills.size() <= size_t(kLastSkill)) return std::nullopt;
        return skills[size_t(kLastSkill)].description[field].c_str();
    }
    if (skill >= 0 && size_t(skill) < skills.size())
        return field == 0 ? skills[size_t(skill)].name.c_str() : skills[size_t(skill)].description[field - 1].c_str();
    if (skill >= kHeroNamesFirst && skill < kClassNamesFirst) {
        const size_t hero = size_t(skill - kHeroNamesFirst) * kFields + size_t(field);
        if (hero < db.heroes.size()) return db.heroes[hero].name.c_str();
        return std::nullopt;
    }
    if (skill >= kClassNamesFirst && skill < kClassNamesEnd) {
        const size_t heroClass = size_t(skill - kClassNamesFirst) * kFields + size_t(field);
        if (heroClass < db.heroClasses.size()) return db.heroClasses[heroClass].name.c_str();
    }
    return std::nullopt;
}

void CheckIconFrame(const ScreenWorld& w, Window& window, int id) {
    const auto* icon = dynamic_cast<const IconWidget*>(window.GetWidget(id));
    if (icon && icon->frame != -1 && (!icon->sprite || !SpriteFrame(*icon->sprite, icon->seqId, icon->frame)))
        w.Refuse(__LINE__);
}

int ScreenHost::EventWindowHandler(Ui& ui, Message& msg) {
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect) {
        switch (msg.codeY) {
        case 0x7800:  // g_dialogReturnClose
        case 0x7801:  // DIALOG_RETURN_CANCEL
        case 0x7802:  // DIALOG_RETURN_OK (not a choice box)
        case 0x7805:  // DIALOG_RETURN_ACCEPT
        case 0x7806:  // DIALOG_RETURN_DECLINE
            ui.wm->dialogReturn = msg.codeY;
            msg.codeY = 10;
            msg.codeX = 10;
            return kForward;
        default:
            break;
        }
    }
    return kConsume;
}

const char* ScreenWorld::General(int line) const { return TextLine(db->texts, game::TextFileId::General, line); }

const char* ScreenWorld::Portrait(int picture, bool large) const {
    if (const char* p = game::HeroPortraitName(*db, picture, large)) return p;
    Refuse(__LINE__);
    return "";
}

game::HeroWorld ScreenWorld::HeroWorld() const { return map::HeroWorldOf(*game, false); }

namespace {
combat::LuckMoraleWorld TownsOf(const ScreenWorld& w) {
    combat::LuckMoraleWorld lw;
    for (const game::TownState& t : w.game->towns) {
        combat::TownBuildings b;
        b.type = t.type;
        b.built[0] = uint32_t(t.built);
        b.built[1] = uint32_t(t.built >> 32);
        b.built2[0] = uint32_t(t.builtIncluded);
        b.built2[1] = uint32_t(t.builtIncluded >> 32);
        lw.towns.push_back(b);
    }
    for (size_t p = 0; p < lw.players.size(); ++p) {
        lw.players[p].townsCount = w.game->players[p].townCount;
        for (size_t k = 0; k < 48; ++k) lw.players[p].towns[k] = w.game->playerTowns[p].towns[k];
    }
    lw.masks = w.buildingMasks;
    lw.mapKind = w.game->mapKind;
    map::NewMapGame* game = w.game;  // QR1-T12a: an owner 8..127's record over the hero records
    lw.overlaidByte = [game](int32_t player, uint32_t off) { return map::OverlaidPlayer(*game, player).I8(off); };
    return lw;
}

combat::CombatContext ContextOf(const ScreenWorld& w) {
    combat::CombatContext c;
    c.tables = w.heroTables;
    c.spells = &w.db->spells;
    c.constants = w.combatConstants;
    c.attack = w.attackConstants;
    c.mapKind = w.game->mapKind;
    return c;
}
}  // namespace

int ScreenWorld::HeroLuck(const game::HeroState& h) const {
    const std::optional<int32_t> v = combat::HeroLuckBonus(h, nullptr, false, true, ContextOf(*this), TownsOf(*this));
    if (!v) Refuse(__LINE__);
    return v.value_or(0);
}

bool ScreenWorld::MoraleInfoDialog(const game::HeroState& h, NormalDialogArgs& a) const {
    const std::optional<InfoBox> box = MoraleInfoBox(h, MoraleTextsOf(*this), ContextOf(*this), TownsOf(*this));
    if (!box) return false;
    a.text = box->text;
    a.x = -1;
    a.y = InfoBoxY();
    a.res1 = box->icon;
    a.extra1 = 0;
    return true;
}

bool ScreenWorld::LuckInfoDialog(const game::HeroState& h, NormalDialogArgs& a) const {
    const std::optional<InfoBox> box = LuckInfoBox(h, MoraleTextsOf(*this), ContextOf(*this), TownsOf(*this));
    if (!box) return false;
    a.text = box->text;
    a.x = -1;
    a.y = InfoBoxY();
    a.res1 = box->icon;
    a.extra1 = 0;
    return true;
}

int ScreenWorld::HeroMorale(const game::HeroState& h) const {
    const std::optional<int32_t> v = combat::HeroMoraleBonus(h, nullptr, false, true, ContextOf(*this), TownsOf(*this));
    if (!v) Refuse(__LINE__);
    return v.value_or(0);
}

int ExecutiveDialog(ScreenWorld& world, Manager& manager, bool flush) {
    if (!manager.status && manager.Open()) return -1;
    Ui& ui = *world.ui;
    if (flush) ui.input->Flush();
    int dialogReturn = 0;
    bool done = false;
    while (!done) {
        ui.IdlePoll();
        // HD's window procedure (HD_SOD 0x0101b090) puts the wheel into the queue whatever loop runs: the town's list and
        // the sliders of the windows shown by an executive (the recruit window) take it from there.
        if (!manager.OwnWheel()) ui.wm->PostWheel();
        Message msg = ui.input->GetEvent();
        bool dispatch = true;
        for (int m = 0; m < 2 && dispatch && !done; ++m) {
            if (m == 0 && msg.id == kMsgMouseMove) continue;
            if (m == 1 && manager.status != 1) continue;
            const int r = m == 0 ? ui.wm->Main(msg) : manager.Main(msg);
            if (r == kConsume) {
                dispatch = false;
            } else if (r == kForward && (msg.id & kMsgExecutiveId)) {
                if (msg.codeX == kExecTerminate) done = true;
                if (msg.codeX == kExecReturnResult) dialogReturn = msg.extra, done = true;
                if (msg.codeX == kExecRemove) world.Refuse(__LINE__);
            }
        }
    }
    manager.Close();
    return dialogReturn;
}

int ResourceHelpDialog(const ScreenWorld& w, int resource, int qualifier, NormalDialogArgs& a) {
    constexpr int kArtifact = 8, kSpell = 9, kGoodLuck = 11, kBadMorale = 16, kExperience = 17, kSecondarySkill = 20,
                  kAttack = 31, kKnowledge = 34, kMana = 35, kSmallGold = 36;
    constexpr int kTextSpellPointsHelp = 150, kTextExperienceHelp = 242, kTextResourcesHelp = 243;
    constexpr int kLuckInfoBlock = 6, kMoraleInfoBlock = 7, kStatDescBlock = 0;
    constexpr int kSpellScroll = 1;
    a = NormalDialogArgs{};
    a.type = kMbPopup;
    const game::GameTexts& t = w.db->texts;
    if (resource >= kGoodLuck && resource <= kBadMorale) {
        const int k = resource - kGoodLuck;  // good, neutral, bad luck, then morale
        a.text = ArrayText(t, k < 3 ? kLuckInfoBlock : kMoraleInfoBlock, k % 3);
    } else if (resource == kExperience) {
        a.text = w.General(kTextExperienceHelp);
    } else if (resource == kMana) {
        a.text = w.General(kTextSpellPointsHelp);
    } else if (resource == kArtifact) {
        // type_artifact(LOWORD(q)) with m_extra = HIWORD(q); getDescription.
        game::HeroArtifact art;
        art.id = int32_t(uint32_t(qualifier) & 0xffff);
        art.extra = int32_t(uint32_t(qualifier) >> 16);
        if (size_t(art.id) >= w.heroTables->artifacts->size()) return -1;
        // A scroll's spell (the high word, 0..0xffff) is read unchecked by getDescription: rows 81..255 past
        // akSpellTraits are the exe's static data (game::SpellNameAt); where that faults or leaves the modelled rows
        // ArtifactDescription refuses, and so does this popup.
        const bool refusedBefore = w.refused;
        w.refused = false;
        a.text = ArtifactDescription(w, art);  // type_artifact::getDescription GOG 0x4db3e0
        const bool refusedHere = w.refused;
        w.refused = refusedBefore || refusedHere;
        if (refusedHere) return -1;
        if (art.id == kSpellScroll) {
            a.res1 = kSpell;
            a.extra1 = art.extra;
        }
    } else if (resource == kSpell) {
        if (qualifier < 0 || size_t(qualifier) >= w.db->spells.size()) return -1;
        a.text = w.db->spells[size_t(qualifier)].description[0];
    } else if (resource == kSecondarySkill) {
        const int skill = qualifier / 3, level = qualifier % 3;
        if (skill - 1 < 0 || size_t(skill - 1) >= w.db->secondarySkills.size() || level < 0) return -1;
        a.text = w.db->secondarySkills[size_t(skill - 1)].description[level];
    } else if (resource >= kAttack && resource <= kKnowledge) {
        a.text = ArrayText(t, kStatDescBlock, resource - kAttack);
    } else if ((resource >= 0 && resource <= 6) || resource == kSmallGold) {
        a.text = w.General(kTextResourcesHelp);
    } else {
        return 0;
    }
    return 1;
}

const char* BuildingName(const game::GameTexts& t, int townType, int building) {
    auto cell = [](const std::vector<const char*>& v, int i) -> const char* {
        return i >= 0 && size_t(i) < v.size() && v[size_t(i)] ? v[size_t(i)] : "";
    };
    if (building < 17) {
        if (building == 15) return cell(t.Table(game::TextTableId::SpecialBuildings).a, townType * 11 + 10);
        return cell(t.Table(game::TextTableId::NeutralBuildings).a, building);
    }
    if (building < 30) return cell(t.Table(game::TextTableId::SpecialBuildings).a, townType * 11 + building - 17);
    return cell(t.Table(game::TextTableId::Dwellings).a, townType * 14 + building - 30);
}

std::string Format1(const char* format, const char* arg) {
    char buf[768];
    std::snprintf(buf, sizeof buf, format ? format : "", arg);
    return buf;
}

// normalDialogTimeOut GOG 0x4f6530.
NormalDialogArgs NormalDialogTimeOut(const std::string& text, int mbType, int timeOut, int x, int y, int res1,
                                     int extra1, int res2, int extra2, int special, int res3, int extra3) {
    // The caller runs normalDialog GOG 0x4f6570 with these arguments.
    NormalDialogArgs a;
    a.text = text;
    a.type = mbType;
    a.x = x;
    a.y = y;
    a.res1 = res1;
    a.extra1 = extra1;
    a.res2 = res2;
    a.extra2 = extra2;
    a.special = special;
    a.timeout = timeOut;
    a.res3 = res3;
    a.extra3 = extra3;
    return a;
}

// fileError GOG 0x4f3a60.
std::optional<NormalDialogArgs> FileErrorDialog(const char* format, const char* name) {
    // ui only: normalDialog GOG 0x4f6570 - the caller runs it with these arguments.
    char temp[4096];
    const int n = std::snprintf(temp, sizeof temp, format ? format : "", name ? name : "(null)");
    if (n < 0 || n >= 500) return std::nullopt;
    NormalDialogArgs a;
    a.text.assign(temp, size_t(n));
    return a;
}

// memError GOG 0x4f42c0.
std::string MemErrorMessage(const char* outOfMemory) {
    // not ported: shutDown GOG 0x4f3690 — the platform's teardown and exit(0); the host reports the message.
    return std::string("\n") + (outOfMemory ? outOfMemory : "(null)") + "\n\nHeroes III encountered an error\n\n";
}

}  // namespace h3::ui::screens
