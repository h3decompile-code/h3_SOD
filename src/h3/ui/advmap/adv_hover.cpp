#include "h3/ui/advmap/adv_hover.h"

#include <array>
#include <cstring>

#include "h3/adv/adv_ids.h"
#include "h3/content/text.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/quest_texts.h"
#include "h3/mod/hd_sod.h"
#include "h3/mod/number_text.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/ui/combat/sodsp_hints.h"

namespace h3::ui::advmap {

namespace {

// Object types (TAdventureObjectType).
enum : int32_t {
    kNothing = 0, kAnchorPoint = 3, kArena = 4, kBorderGuard = 9, kBorderTent = 10, kBuoy = 11, kSwanPond = 14 /* the original's CloverField */,
    kCreatureBank = 16, kGenerator1 = 17, kGenerator4 = 20, kCursedGround = 21, kDeadGuy = 22, kDefenseTower = 23,
    kDerelictShip = 24, kDragonCity = 25, kEvent = 26, kFaerieRing = 28, kFountainOfFortune = 30,
    kFountainOfYouth = 31, kGardenOfRevelation = 32, kGarrison = 33, kHillFort = 35, kHolyGrail = 36,
    kIdolOfFortune = 38, kLeanTo = 39, kLibrary = 41, kLighthouse = 42, kMagicPlains = 46, kMagicSchool = 47,
    kMagicSpring = 48, kMagicWell = 49, kMercCamp = 51, kMermaid = 52, kMine = 53, kMonster = 54,
    kMysticalGarden = 55, kOasis = 56, kObelisk = 57, kPowerSchool = 61, kPyramid = 63, kRallyFlag = 64,
    kResource = 79, kSeer = 83, kSepulcher = 84, kShipwreck = 85, kShrine1 = 88, kShrine2 = 89, kShrine3 = 90,
    kSiren = 92, kStables = 94, kTemple = 96, kTrainingGrounds = 100, kTreeOfKnowledge = 102, kUniversity = 104,
    kWagon = 105, kWarSchool = 107, kWarriorTomb = 108, kWaterWheel = 109, kWateringHole = 110, kWindmill = 112,
    kWitchHut = 113, kBorderGate = 212, kQuestGuard = 215, kCloverField = 222, kEvilFog = 224,
    kFavorableWinds = 225, kFieryFields = 226, kHolyGround = 227, kLucidPools = 228, kMagicClouds = 229,
    kRocklands = 231, kObjectTypeCount = 232,
    kLyingArtifact = 5,
};

// GlobalInfoFlags.
enum : int {
    kInfoBuoy = 0, kInfoSwanPond, kInfoFaerieRing, kInfoFountainOfFortune, kInfoGardenOfRevelation,
    kInfoTrainingGrounds, kInfoLibrary, kInfoDefenseTower, kInfoMercCamp, kInfoMagicSchool, kInfoWarSchool,
    kInfoPowerSchool, kInfoWitchHut, kInfoFountainOfYouth, kInfoHillFort, kInfoMagicSpring, kInfoMermaid,
    kInfoRallyFlag, kInfoTreeOfKnowledge, kInfoShrine1, kInfoShrine2, kInfoShrine3, kInfoIdolOfFortune, kInfoTemple,
    kInfoUniversity, kInfoMagicWell, kInfoOasis, kInfoWateringHole, kInfoFlagCount,  // 28 rows of xtrainfo.txt
};

// genrltxt.txt lines.
enum : int {
    kTextHeroRollover = 16, kTextCreaturesPlural = 44, kTextArmyHelpPrefix = 203, kTextArmyEntrySeparator = 238,
    kTextSeerHutName = 348, kTextVisited = 353, kTextUnvisited = 354, kTextKnownShrineSpell = 355,
    kTextShrineSpell = 356, kTextWitchSkill = 357, kTextHeroKnowsSkill = 358, kTextSorceressClass = 736,
};

// The hero's visit dwords (+0x57..+0x7b): visitedObjects[i].
enum : int {
    kVisitTrainingGrounds = 0, kVisitDefenseTower = 1, kVisitGardenOfRevelation = 2, kVisitMercCamp = 3,
    kVisitPowerSchool = 4, kVisitTreeOfKnowledge = 5, kVisitLibrary = 6, kVisitArena = 7, kVisitMagicSchool = 8,
    kVisitWarSchool = 9,
};

// Quest types (EQuestType, homm3-decomp quest.h).
enum : int32_t {
    kQuestExperience = 1, kQuestPrimarySkills = 2, kQuestDefeatHero = 3, kQuestDefeatMonster = 4, kQuestArtifacts = 5,
    kQuestCreatures = 6, kQuestResources = 7, kQuestBeHero = 8, kQuestBelongToPlayer = 9,
};

// The m_advCommand values processHover chooses (EAdvCommand, homm3-decomp advmgr.h).
enum : int32_t {
    kCommandNone = -1, kCommandMoveHero = 1, kCommandViewHero = 2, kCommandViewTown = 3, kCommandSelectHero = 4,
    kCommandSelectTown = 5, kCommandShipyard = 8,
};

// The creature-bank name rows (creature_bank_types.h) of the banks that are objects of their own.
constexpr int kBankShipwreck = 7, kBankDerelictShip = 8, kBankSepulcher = 9, kBankDragonCity = 10;

// minename.txt: rows 0..6 by mine type, row 7 the abandoned mine.
constexpr int kAbandonedMineRow = 7;

// NewmapCell +0x08 extraInfo fields the texts read (homm3-decomp mapcell.h, ExtraInfoUnion's arms).
constexpr uint32_t kExtraIdMask = 0x1f;                 // bits 0..4: the object's id (getItemId)
constexpr int kExtraVisitedShift = 5;                   // bits 5..12: the players who know the cell (m_visited)
constexpr uint32_t kExtraVisitedMask = 0xff;
constexpr int kExtraSpringFullBit = 6;                  // type_magic_spring_info::m_full
constexpr int kExtraGardenFullBit = 10;                 // type_garden_info::m_full
constexpr int kExtraBankIndexShift = 13;                // type_creature_bank_info::m_index (12 bits)
constexpr uint32_t kExtraBankIndexMask = 0xfff;
constexpr uint32_t kExtraBankEmpty = 0x02000000;        // type_creature_bank_info::m_empty (bit 25)
constexpr uint32_t kExtraWitchHutNoSkill = 0x000fe000;  // WitchHutNoSkillMask: the skill bits 13..19 all set
constexpr int kExtraWindmillAmountShift = 13;           // type_windmill_info::m_amount (4 bits)
constexpr uint32_t kExtraWindmillAmountMask = 0xf;
constexpr uint32_t kExtraWaterWheelGoldMask = 0x1f;     // type_water_wheel_info::m_gold
constexpr uint32_t kExtraMonsterCountMask = 0xfff;      // MonsterInfo::m_qty

constexpr size_t kTextSize = 768;  // g_text
const char* const kSeparator = " ";
const char* const kVisitedFormat = " %s";

// With HD+ the texts below know what the watched player knows (0x40cba9, 0x40cd16, 0x40cd86, 0x40cf6c, 0x40d885,
// 0x40daa0, 0x40dc76, 0x40dd81, 0x4154e8, 0x415655, 0x4156c5, 0x4158b2), not the player in turn.
HoverWorld ShownWorld(const HoverWorld& h) {
    HoverWorld shown = h;
    shown.netLocalGamePos = mod::ShownPlayer(h.netLocalGamePos, h.curWatchPlayer);
    return shown;
}

struct Undefined {};  // the original reads past its arrays: the text is not reproduced

// The reading context of one setRolloverText.
struct Ctx {
    const AdvMapWorld& w;
    const HoverWorld& h;
    const HoverTexts& t;
    int thisPlayer = 0;
    int playerBit = 0;
    const game::HeroState* currHero = nullptr;
    // The visited and known lines' formats (the rollover's " %s"; quickInfo's two newlines and one before "%s").
    const char* visitFormat = kVisitedFormat;
    const char* knownFormat = kVisitedFormat;

    const char* General(int line) const {
        if (!t.general || line < 0 || size_t(line) >= t.general->Count()) throw Undefined();
        return t.general->Line(size_t(line));
    }
    template <size_t N>
    static const char* Entry(const char* const* table, int i) {
        if (!table || i < 0 || size_t(i) >= N || !table[i]) throw Undefined();
        return table[i];
    }
    const char* ObjectName(int type) const { return Entry<kObjectTypeCount>(t.objectNames, type); }
    const char* InfoName(int flag) const { return Entry<kInfoFlagCount>(t.infoNames, flag); }
    const char* OwnedBy(int owner) const { return Entry<kPlayerCount>(t.ownedBy, owner); }
    bool InfoFlag(int flag, int player) const {
        if (player < 0 || player >= kPlayerCount) return false;
        return (w.game->visits.infoFlags[size_t(flag)] & (1 << player)) != 0;
    }
    const map::MapObjects& Objects() const { return w.game->map.map.objects; }
};

std::string VisitedText(const Ctx& c, bool visited) {
    const std::optional<std::string> s =
        map::FormatText(c.visitFormat, {c.General(visited ? kTextVisited : kTextUnvisited)});
    if (!s || s->size() >= 500) throw Undefined();
    return *s;
}

std::string InfoText(const Ctx& c, int flag) {
    const std::optional<std::string> s = map::FormatText(c.knownFormat, {c.InfoName(flag)});
    if (!s || s->size() >= 500) throw Undefined();
    return *s;
}

// ExtraInfoUnion::playerKnowsCell: the visited-player bits 5..12.
bool PlayerKnowsCell(uint32_t extra, int player) {
    if (int16_t(player) < 0 || int16_t(player) >= kPlayerCount) return false;
    return ((extra >> kExtraVisitedShift) & kExtraVisitedMask & (1u << int16_t(player))) != 0;
}

int ItemId(uint32_t extra) { return int(extra & kExtraIdMask); }

uint32_t HeroVisits(const game::HeroState& hero, int which) { return hero.visitedObjects[which]; }

bool OnSameTeam(const AdvMapWorld& w, int a, int b) {
    if (a < 0 || b < 0) return false;
    if (a >= kPlayerCount || b >= kPlayerCount) throw Undefined();
    return w.game->map.header.U8(0x0d + size_t(a)) == w.game->map.header.U8(0x0d + size_t(b));
}

// The name, then for a trigger: the info flag's name if the local player has it, then (with a current hero) whether
// that hero visited.
std::string InfoAndHero(const Ctx& c, const HoverCell& cell, int type, int info, std::optional<bool> heroVisited) {
    std::string s = c.ObjectName(type);
    if (!cell.trigger) return s;
    if (c.InfoFlag(info, c.thisPlayer)) s += InfoText(c, info);
    if (c.currHero && heroVisited) s += VisitedText(c, *heroVisited);
    return s;
}

// HD+ (LoHooks 0x40cb24 setRolloverText, 0x415478 quickInfo; the text 0x01099050): a university the player has been to
// shows its four skills in place of the info flag's text, after genrltxt.txt's name of it (line 604; the first line in
// a file too short for it).
std::string UniversityText(const Ctx& c, const HoverCell& cell) {
    constexpr int kUniversityName = 603;
    if (mod::HdMapRules() && cell.trigger && c.InfoFlag(kInfoUniversity, c.thisPlayer)) {
        const size_t index = (cell.extra >> 13) & 0xfff;
        const std::vector<uint8_t>& marks = c.w.game->visits.universities;
        const std::vector<map::University>& all = c.w.game->lists.universities;
        if (index < marks.size() && (marks[index] & (1u << c.thisPlayer))) {
            if (index >= all.size() || !c.t.skills) throw Undefined();
            std::array<std::string, 4> names;
            for (size_t i = 0; i < names.size(); ++i) {
                const int32_t skill = all[index].skills[i];
                if (skill < 0 || size_t(skill) >= c.t.skills->size()) throw Undefined();
                names[i] = (*c.t.skills)[size_t(skill)].name;
            }
            const bool named = c.t.general && c.t.general->Count() > size_t(kUniversityName);
            return std::string(c.General(named ? kUniversityName : 0)) + " (" + names[0] + ", " + names[1] + ", " + names[2] +
                   ", " + names[3] + ")";
        }
    }
    return InfoAndHero(c, cell, kUniversity, kInfoUniversity, std::nullopt);
}

std::string ArmyNameOf(const HoverTexts& t, int type, int count) { return ArmyName(t, type, count); }

// getCreatureBankHelpText(buffer, cell, type, player, separator, showFullList) GOG 0x40d3f0.
std::string CreatureBankText(const Ctx& c, const HoverCell& cell, int type, int player, bool showFullList,
                             const char* separator = kSeparator) {
    if (!c.t.bankNames || type < 0 || size_t(type) >= c.t.bankNames->size()) throw Undefined();
    std::string s = (*c.t.bankNames)[size_t(type)];
    s += separator;
    if (!PlayerKnowsCell(cell.extra, player)) {
        s += c.General(kTextUnvisited);
        return s;
    }
    const std::vector<map::CreatureBank>& banks = c.w.game->lists.creatureBanks;
    const size_t index = (cell.extra >> kExtraBankIndexShift) & kExtraBankIndexMask;
    if (index >= banks.size()) throw Undefined();
    const map::Army& guards = banks[index].guards;
    // Inlined here: armyGroup::hasCreatures GOG 0x4496a0 (any slot's type set).
    bool has = false;
    for (int32_t g : guards.types) has = has || g != -1;
    if ((cell.extra & kExtraBankEmpty) || !has) {
        s += c.General(kTextVisited);
    } else if (showFullList) {
        s += ArmyHelpText(c.t, guards, true);
    } else {
        s += "(";
        s += ArmyHelpText(c.t, guards, false);
        s += ")";
    }
    return s;
}

// getMineHelpText(buffer, cell, player, separator, showFullList) GOG 0x40d670.
std::string MineText(const Ctx& c, const HoverCell& cell, int player, bool showFullList,
                     const char* separator = kSeparator) {
    const std::vector<map::Mine>& mines = c.Objects().mines;
    if (cell.extra >= mines.size()) throw Undefined();
    const map::Mine& m = mines[cell.extra];
    const int owner = int8_t(m.owner), type = int8_t(m.type);
    std::string s = Ctx::Entry<8>(c.t.mines, m.abandoned ? kAbandonedMineRow : type);
    if (owner != -1) {
        s += separator;
        s += c.OwnedBy(owner);
    }
    if (OnSameTeam(c.w, owner, player)) {
        s += separator;
        s += "(";
        s += Ctx::Entry<8>(c.t.resources, type);
        s += ")";
    }
    // Inlined here: armyGroup::hasCreatures GOG 0x4496a0 (any slot's type set).
    bool has = false;
    for (int32_t g : m.guards.types) has = has || g != -1;
    if (has) {
        s += separator;
        s += ArmyHelpText(c.t, m.guards, showFullList);
    }
    return s;
}

// setShrineHelpText GOG 0x40d8d0 (buffer, hero, cell, info, separator1, separator2).
std::string ShrineText(const Ctx& c, const HoverCell& cell, int info, const char* separator1 = kSeparator,
                         const char* separator2 = kSeparator) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (its result unused; the reads take h.netLocalGamePos).
    std::string s = c.ObjectName(cell.type);
    if (!cell.trigger) return s;
    const bool knowsType = c.InfoFlag(info, c.h.netLocalGamePos);
    if (PlayerKnowsCell(cell.extra, c.h.netLocalGamePos)) {
        const int spell = int32_t(cell.extra << 9) >> 22;  // signed bits 13..22
        if (!c.t.spells || spell < 0 || size_t(spell) >= c.t.spells->size()) throw Undefined();
        s += separator1;
        const std::optional<std::string> f = map::FormatText(c.General(kTextShrineSpell), {(*c.t.spells)[size_t(spell)].name});
        if (!f || f->size() >= 500) throw Undefined();
        s += *f;
        if (c.currHero) {
            if (size_t(spell) >= sizeof(c.currHero->availableSpells)) throw Undefined();
            if (c.currHero->availableSpells[spell]) {  // hero::spellIsAvailable
                s += separator2;
                s += c.General(kTextKnownShrineSpell);
            }
        }
    } else if (knowsType) {
        s += separator1;
        s += c.InfoName(info);
    }
    return s;
}

// setTreeHelpText(buffer, hero, cell, separator1, separator2) GOG 0x40db00.
std::string TreeText(const Ctx& c, const HoverCell& cell, const char* separator1 = kSeparator,
                         const char* separator2 = kSeparator) {
    std::string s = c.ObjectName(kTreeOfKnowledge);
    if (!cell.trigger) return s;
    const bool infolevel = c.InfoFlag(kInfoTreeOfKnowledge, c.h.netLocalGamePos);
    if (PlayerKnowsCell(cell.extra, c.h.netLocalGamePos)) {
        s += separator1;
        const int price = int32_t(cell.extra << 16) >> 29;  // signed bits 13..15
        s += Ctx::Entry<3>(c.t.treePrices, price);
    } else if (infolevel) {
        s += separator1;
        s += c.InfoName(kInfoTreeOfKnowledge);
    }
    if (c.currHero) {
        const bool visited = (HeroVisits(*c.currHero, kVisitTreeOfKnowledge) & (1u << (uint8_t(cell.extra) & 0x1f))) != 0;
        s += separator2;
        s += c.General(visited ? kTextVisited : kTextUnvisited);
    }
    return s;
}

// setWitchHutHelpText(buffer, hero, cell, separator1, separator2) GOG 0x40dcc0.
std::string WitchHutText(const Ctx& c, const HoverCell& cell, const char* separator1 = kSeparator,
                         const char* separator2 = kSeparator) {
    std::string s = c.ObjectName(kWitchHut);
    if (!cell.trigger) return s;
    if ((cell.extra & kExtraWitchHutNoSkill) == kExtraWitchHutNoSkill) return s;
    if (PlayerKnowsCell(cell.extra, c.h.netLocalGamePos)) {
        const int skill = int32_t(cell.extra << 12) >> 25;  // signed bits 13..19
        if (!c.t.skills || skill < 0 || size_t(skill) >= c.t.skills->size()) throw Undefined();
        s += separator1;
        const std::optional<std::string> f = map::FormatText(c.General(kTextWitchSkill), {(*c.t.skills)[size_t(skill)].name});
        if (!f || f->size() >= 50) throw Undefined();  // tempText[50]
        s += *f;
        if (c.currHero) {
            if (size_t(skill) >= sizeof(c.currHero->secSkill)) throw Undefined();
            if (c.currHero->secSkill[skill] != 0) {  // hero::getSecondarySkill
                s += separator2;
                s += c.General(kTextHeroKnowsSkill);
            }
        }
    } else if (c.InfoFlag(kInfoWitchHut, c.h.netLocalGamePos)) {
        s += separator1;
        s += c.InfoName(kInfoWitchHut);
    }
    return s;
}

// The four inlined "known cell" helps.
std::string KnownCellText(const Ctx& c, const HoverCell& cell, int type, const char* separator = kSeparator) {
    std::string s = c.ObjectName(type);
    if (!cell.trigger) return s;
    switch (type) {
    case kWagon:
    case kWarriorTomb:
        s += separator;
        s += c.General(PlayerKnowsCell(cell.extra, c.h.netLocalGamePos) ? kTextVisited : kTextUnvisited);
        break;
    case kWaterWheel:
        if (PlayerKnowsCell(cell.extra, c.h.netLocalGamePos)) {
            s += separator;
            const int16_t gold = int16_t((cell.extra & kExtraWaterWheelGoldMask) * 500);
            s += c.General(gold == 0 ? kTextVisited : kTextUnvisited);
        }
        break;
    case kWindmill:
        if (PlayerKnowsCell(cell.extra, c.h.netLocalGamePos)) {
            s += separator;
            s += c.General(((cell.extra >> kExtraWindmillAmountShift) & kExtraWindmillAmountMask) == 0 ? kTextVisited : kTextUnvisited);
        }
        break;
    }
    return s;
}

// hero::getClassName GOG 0x4d8f70: the Sorceress class text for hero 27 in campaign 15, else the class's name.
const char* ClassName(const Ctx& c, const game::HeroState& hero) {
    if (hero.id == 27 && c.h.inCampaign && c.h.currentCampaign == 15) return c.General(kTextSorceressClass);
    if (!c.t.classes || hero.heroClass < 0 || size_t(hero.heroClass) >= c.t.classes->size()) throw Undefined();
    return (*c.t.classes)[size_t(hero.heroClass)].name.c_str();
}

// NewmapCell::getSpecialTerrain: a garrison's trigger (or a hero on one), else the last magic ground among the cell's
// objects.
int SpecialTerrain(const Ctx& c, const HoverCell& cell) {
    // Inlined here: NewmapCell::getSpecialTerrain GOG 0x4fce20 (the whole body).
    const map::MapCell& m = *cell.cell;
    if (cell.type == kObjectHero && cell.trigger) {
        const game::HeroState* hero = HeroById(c.w, int32_t(cell.extra));
        if (!hero) throw Undefined();
        if (hero->isVisible && hero->objectTypeUnder == kGarrison && hero->objectBelowFlag && m.objectSubtype == 1)
            return kGarrison;
    }
    if (cell.type == kGarrison && cell.trigger && m.objectSubtype == 1) return cell.type;
    const map::MapObjects& o = c.Objects();
    for (size_t i = m.draws.size(); i-- > 0;) {
        const size_t obj = m.draws[i].object;
        if (obj >= o.objects.size() || o.objects[obj].templateIndex >= o.templates.size()) throw Undefined();
        const int32_t t = o.templates[o.objects[obj].templateIndex].type;
        switch (t) {
        case kCursedGround: case kMagicPlains: case kHolyGround: case kEvilFog: case kCloverField:
        case kFavorableWinds: case kLucidPools: case kFieryFields: case kRocklands: case kMagicClouds:
            return t;
        }
    }
    return kNothing;
}

std::string QuestText(const Ctx& c, int32_t quest) {
    if (quest < 0) return {};
    const std::vector<map::Quest>& quests = c.Objects().quests;
    if (size_t(quest) >= quests.size() || !c.t.questDescription) throw Undefined();
    const std::optional<std::string> d = c.t.questDescription(quests[size_t(quest)]);
    if (!d) throw Undefined();
    return *d;
}

bool HasInfo(uint8_t visited, int player) { return (visited & (1u << (uint8_t(player) & 31))) != 0; }

std::string Text(const Ctx& c, const HoverCell& cell) {
    const game::HeroState* hero = c.currHero;
    const auto& vis = c.w.game->visits;
    switch (cell.type) {
    case kNothing:
    case kAnchorPoint:
    case kEvent:
    case kHolyGrail: {
        const int special = SpecialTerrain(c, cell);
        return special != kNothing ? c.ObjectName(special) : "";
    }
    case kArena: {
        std::string s = c.ObjectName(kArena);
        if (cell.trigger && hero) s += VisitedText(c, (HeroVisits(*hero, kVisitArena) & (1u << ItemId(cell.extra))) != 0);
        return s;
    }
    case kBorderGate:
    case kBorderGuard:
    case kBorderTent: {
        const int color = cell.cell->objectSubtype;
        std::string s = Ctx::Entry<kPlayerCount>(c.t.tentColors, color);
        s += " ";
        s += c.ObjectName(cell.type == kBorderTent ? kBorderTent : cell.type);
        if (cell.type == kBorderTent && cell.trigger)
            s += VisitedText(c, (vis.keymasters[size_t(color)] & c.playerBit) != 0);
        return s;
    }
    case kBuoy:
        return InfoAndHero(c, cell, kBuoy, kInfoBuoy, hero ? std::optional<bool>((hero->flags & adv::hero_flag::kBuoy) != 0) : std::nullopt);
    case kSwanPond:
        return InfoAndHero(c, cell, kSwanPond, kInfoSwanPond,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kSwanPond) != 0) : std::nullopt);
    case kCreatureBank:
        return CreatureBankText(c, cell, cell.cell->objectSubtype, c.h.curWatchPlayer, false);
    case kGenerator1:
    case kGenerator4: {
        const std::vector<map::Dwelling>& d = c.Objects().dwellings;
        if (cell.extra >= d.size()) throw Undefined();
        const int owner = int8_t(d[cell.extra].owner);
        const int genType = d[cell.extra].subtype;
        const char* name = cell.type == kGenerator1 ? Ctx::Entry<80>(c.t.generators1, genType)
                                                    : Ctx::Entry<2>(c.t.generators4, genType);
        if (owner != -1) return std::string(name) + " - " + c.OwnedBy(owner);
        return name;
    }
    case kDeadGuy: {
        std::string s = c.ObjectName(kDeadGuy);
        if (cell.trigger && hero)
            s += VisitedText(c, (vis.players[size_t(c.thisPlayer)].corpses & (1u << ItemId(cell.extra))) != 0);
        return s;
    }
    case kDefenseTower:
        return InfoAndHero(c, cell, kDefenseTower, kInfoDefenseTower,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitDefenseTower) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kDerelictShip:
        return CreatureBankText(c, cell, kBankDerelictShip, c.h.curWatchPlayer, false);  // CREATURE_BANK_DERELICT
    case kSepulcher:
        return CreatureBankText(c, cell, kBankSepulcher, c.h.curWatchPlayer, false);  // CREATURE_BANK_SEPULCHER
    case kShipwreck:
        return CreatureBankText(c, cell, kBankShipwreck, c.h.curWatchPlayer, false);  // CREATURE_BANK_SHIPWRECK
    case kDragonCity:
        return CreatureBankText(c, cell, kBankDragonCity, c.h.curWatchPlayer, false);  // CREATURE_BANK_DRAGON
    case kQuestGuard: {  // Inlined here: TQuestGuard::getRolloverText GOG 0x573040
        const std::vector<map::QuestGuard>& guards = c.Objects().questGuards;
        if (cell.extra >= guards.size()) throw Undefined();
        const map::QuestGuard& g = guards[cell.extra];
        std::string s = c.ObjectName(kQuestGuard);
        if (HasInfo(g.visited, c.h.curWatchPlayer) && g.quest >= 0) {
            s += " ";
            s += QuestText(c, g.quest);
        }
        return s;
    }
    case kFaerieRing:
        return InfoAndHero(c, cell, kFaerieRing, kInfoFaerieRing,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kFaerieRing) != 0) : std::nullopt);
    case kFountainOfFortune: {
        std::string s = c.ObjectName(kFountainOfFortune);
        if (!cell.trigger) return s;
        if (PlayerKnowsCell(cell.extra, c.h.curWatchPlayer)) s += InfoText(c, kInfoFountainOfFortune);
        if (hero) s += VisitedText(c, (hero->flags & (adv::hero_flag::kFountainLuckMinus1 | adv::hero_flag::kFountainLuck1 |
                                          adv::hero_flag::kFountainLuck2 | adv::hero_flag::kFountainLuck3)) != 0);
        return s;
    }
    case kFountainOfYouth:
        return InfoAndHero(c, cell, kFountainOfYouth, kInfoFountainOfYouth,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kFountainOfYouth) != 0) : std::nullopt);
    case kGardenOfRevelation:
        return InfoAndHero(
            c, cell, kGardenOfRevelation, kInfoGardenOfRevelation,
            hero ? std::optional<bool>((HeroVisits(*hero, kVisitGardenOfRevelation) & (1u << ItemId(cell.extra))) != 0)
                 : std::nullopt);
    case kHillFort:
        return InfoAndHero(c, cell, kHillFort, kInfoHillFort, std::nullopt);
    case kObjectHero: {
        const game::HeroState* mapHero = HeroById(c.w, int32_t(cell.extra));
        if (!mapHero) throw Undefined();
        const std::optional<std::string> heroName = game::HeroNameAsRead(*mapHero);  // sprintf's %%s: strlen to the NUL
        if (!heroName) throw Undefined();
        const std::optional<std::string> s = map::FormatText(c.General(kTextHeroRollover), {*heroName, ClassName(c, *mapHero)});
        if (!s) throw Undefined();
        return *s;
    }
    case kIdolOfFortune:
        return InfoAndHero(c, cell, kIdolOfFortune, kInfoIdolOfFortune,
                           hero ? std::optional<bool>((hero->flags & (adv::hero_flag::kIdolLuck | adv::hero_flag::kIdolMorale)) != 0) : std::nullopt);
    case kLeanTo: {
        std::string s = c.ObjectName(kLeanTo);
        if (cell.trigger && hero)
            s += VisitedText(c, (vis.players[size_t(c.thisPlayer)].leanTos & (1u << ItemId(cell.extra))) != 0);
        return s;
    }
    case kLibrary:
        return InfoAndHero(c, cell, kLibrary, kInfoLibrary,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitLibrary) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kLighthouse: {
        std::string s = c.ObjectName(kLighthouse);
        if (cell.trigger) {
            const std::vector<map::Mine>& mines = c.Objects().mines;
            if (cell.extra >= mines.size()) throw Undefined();
            const int owner = int8_t(mines[cell.extra].owner);
            if (owner != -1) s += std::string(" - ") + c.OwnedBy(owner);
        }
        return s;
    }
    case kMagicSchool:
        return InfoAndHero(c, cell, kMagicSchool, kInfoMagicSchool,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitMagicSchool) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kMagicSpring: {
        std::string s = c.ObjectName(kMagicSpring);
        if (!cell.trigger) return s;
        if (c.InfoFlag(kInfoMagicSpring, c.thisPlayer)) s += InfoText(c, kInfoMagicSpring);
        if (hero) {
            const bool visited = (vis.players[size_t(c.thisPlayer)].springs & (1u << ItemId(cell.extra))) != 0;
            s += VisitedText(c, visited && !((cell.extra >> kExtraSpringFullBit) & 1));
        }
        return s;
    }
    case kMagicWell:
        return InfoAndHero(c, cell, kMagicWell, kInfoMagicWell,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kWell) != 0) : std::nullopt);
    case kMercCamp:
        return InfoAndHero(c, cell, kMercCamp, kInfoMercCamp,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitMercCamp) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kMermaid:
        return InfoAndHero(c, cell, kMermaid, kInfoMermaid,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kMermaid) != 0) : std::nullopt);
    case kMine:
        return MineText(c, cell, c.thisPlayer, false);
    case kMonster: {
        if (!cell.trigger) {
            if (mod::SodSpLoaded()) return "";  // SoD_SP's LoHook 0x40b0e2 empties g_text first
            throw Undefined();                  // the original leaves g_text as the last user of the buffer left it
        }
        return std::string(ArmySizeName(c.t, int(cell.extra & kExtraMonsterCountMask), 1)) + " " +
               ArmyNameOf(c.t, cell.cell->objectSubtype, 2);
    }
    case kMysticalGarden: {
        std::string s = c.ObjectName(kMysticalGarden);
        if (cell.trigger) {
            const bool visited = (vis.players[size_t(c.thisPlayer)].gardens & (1u << ItemId(cell.extra))) != 0;
            s += VisitedText(c, visited && !((cell.extra >> kExtraGardenFullBit) & 1));
        }
        return s;
    }
    case kOasis:
        return InfoAndHero(c, cell, kOasis, kInfoOasis, hero ? std::optional<bool>((hero->flags & adv::hero_flag::kOasis) != 0) : std::nullopt);
    case kObelisk: {
        std::string s = c.ObjectName(kObelisk);
        if (cell.trigger) {
            if (cell.extra >= vis.obelisks.size()) throw Undefined();
            s += VisitedText(c, (int32_t(int8_t(vis.obelisks[cell.extra])) & c.playerBit) != 0);
        }
        return s;
    }
    case kPowerSchool:
        return InfoAndHero(c, cell, kPowerSchool, kInfoPowerSchool,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitPowerSchool) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kPyramid: {
        std::string s = c.ObjectName(kPyramid);
        if (cell.trigger && hero) {
            s += kSeparator;
            s += c.General(PlayerKnowsCell(cell.extra, hero->owner) ? kTextVisited : kTextUnvisited);
        }
        return s;
    }
    case kRallyFlag:
        return InfoAndHero(c, cell, kRallyFlag, kInfoRallyFlag,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kRallyFlag) != 0) : std::nullopt);
    case kResource:
        return Ctx::Entry<8>(c.t.resources, cell.cell->objectSubtype);
    case kSeer: {  // Inlined here: TSeerHut::getRolloverText GOG 0x5741b0
        const std::vector<map::SeerHut>& huts = c.Objects().seerHuts;
        if (cell.extra >= huts.size()) throw Undefined();
        const map::SeerHut& hut = huts[cell.extra];
        if (!HasInfo(hut.visited, c.thisPlayer)) return c.ObjectName(kSeer);
        if (!c.t.seerName) throw Undefined();
        const std::optional<std::string> name = c.t.seerName(hut);
        if (!name) throw Undefined();
        const std::optional<std::string> s = map::FormatText(c.General(kTextSeerHutName), {*name});
        if (!s) throw Undefined();
        std::string text = *s;
        if (hut.quest >= 0) {
            text += " ";
            text += QuestText(c, hut.quest);
        }
        return text;
    }
    case kShrine1:
        return ShrineText(c, cell, kInfoShrine1);
    case kShrine2:
        return ShrineText(c, cell, kInfoShrine2);
    case kShrine3:
        return ShrineText(c, cell, kInfoShrine3);
    case kSiren: {
        std::string s = c.ObjectName(kSiren);
        if (cell.trigger && hero) s += VisitedText(c, (hero->flags & adv::hero_flag::kSirens) != 0);
        return s;
    }
    case kStables: {
        std::string s = c.ObjectName(kStables);
        if (cell.trigger && hero) s += VisitedText(c, (hero->flags & adv::hero_flag::kStables) != 0);
        return s;
    }
    case kTemple:
        return InfoAndHero(c, cell, kTemple, kInfoTemple,
                           hero ? std::optional<bool>((hero->flags & (adv::hero_flag::kTempleDay7 | adv::hero_flag::kTemple)) != 0) : std::nullopt);
    case kObjectTown: {
        if (cell.extra >= c.w.game->towns.size()) throw Undefined();
        const char* typeName = Ctx::Entry<10>(c.t.townTypes, cell.cell->objectSubtype + 1);
        return c.w.game->towns[cell.extra].name + ", " + typeName;
    }
    case kTrainingGrounds:
        return InfoAndHero(
            c, cell, kTrainingGrounds, kInfoTrainingGrounds,
            hero ? std::optional<bool>((HeroVisits(*hero, kVisitTrainingGrounds) & (1u << ItemId(cell.extra))) != 0)
                 : std::nullopt);
    case kTreeOfKnowledge:
        return TreeText(c, cell);
    case kUniversity: return UniversityText(c, cell);
    case kWagon:
    case kWarriorTomb:
    case kWaterWheel:
    case kWindmill:
        return KnownCellText(c, cell, cell.type);
    case kWarSchool:
        return InfoAndHero(c, cell, kWarSchool, kInfoWarSchool,
                           hero ? std::optional<bool>((HeroVisits(*hero, kVisitWarSchool) & (1u << ItemId(cell.extra))) != 0)
                                : std::nullopt);
    case kWateringHole:
        return InfoAndHero(c, cell, kWateringHole, kInfoWateringHole,
                           hero ? std::optional<bool>((hero->flags & adv::hero_flag::kWateringHole) != 0) : std::nullopt);
    case kWitchHut:
        return WitchHutText(c, cell);
    default:
        if (cell.type >= kNothing && cell.type < kObjectTypeCount) return c.ObjectName(cell.type);
        return "";
    }
}

// quickInfo's separators and formats (the exe's 0x6603b0 "\n\n", 0x6603bc "\n", 0x6603c4 "\n\n%s", 0x6603c0 "\n%s",
// the lean-to's 0x66034c " %s" and the owned dwelling's 0x6603b4 "%s\n\n%s").
const char* const kQuickSeparator = "\n\n";
const char* const kQuickNewLine = "\n";
const char* const kQuickVisitFormat = "\n\n%s";
const char* const kQuickKnownFormat = "\n%s";
const char* const kQuickLeanToFormat = " %s";
constexpr int kTextQuickShrouded = 62, kTextMapBorder = 111, kTextDiggable = 331;

// advManager::quickInfo's switch over the adjusted cell (the right click's text).
std::string QuickText(const Ctx& c, const HoverCell& cell) {
    const game::HeroState* hero = c.currHero;
    const auto& vis = c.w.game->visits;
    const auto heroVisit = [&](uint32_t flags) {
        return hero ? std::optional<bool>((hero->flags & flags) != 0) : std::nullopt;
    };
    const auto heroItemVisit = [&](int which) {
        return hero ? std::optional<bool>((HeroVisits(*hero, which) & (1u << ItemId(cell.extra))) != 0) : std::nullopt;
    };
    // g_currentPlayer's visit words (the acting player: the local human whose right click this is).
    // HD+ (0x413f35, 0x414699, 0x4149ef, 0x414cd4): the watched player's.
    const int current = mod::ShownPlayer(c.w.currentPlayer, c.h.curWatchPlayer);
    if (current < 0 || current >= kPlayerCount) throw Undefined();
    const auto& curVis = vis.players[size_t(current)];
    switch (cell.type) {
    case kNothing:
    case kAnchorPoint:
    case kEvent:
    case kHolyGrail: {
        const int special = SpecialTerrain(c, cell);
        std::string s = special == kNothing ? Ctx::Entry<kTerrainCount>(c.t.terrainNames, cell.cell->terrain) : c.ObjectName(special);
        map::DigContext dc;
        dc.objects = &c.Objects();
        dc.heroes = &c.w.game->heroes;
        const int dig = map::IsDiggable(*cell.cell, dc);  // NewmapCell::isDiggable 0x4fd340
        if (dig == map::kNotReproduced) throw Undefined();
        if (dig) {
            s += '\n';
            s += c.General(kTextDiggable);
        }
        return s;
    }
    case kArena: {
        std::string s = c.ObjectName(kArena);
        if (cell.trigger && hero) s += VisitedText(c, (HeroVisits(*hero, kVisitArena) & (1u << ItemId(cell.extra))) != 0);
        return s;
    }
    case kBorderGate:
    case kBorderGuard:
    case kBorderTent: {
        const int color = cell.cell->objectSubtype;
        std::string s = Ctx::Entry<kPlayerCount>(c.t.tentColors, color);
        s += " ";
        s += c.ObjectName(cell.type);
        if (cell.type == kBorderTent && cell.trigger)
            s += VisitedText(c, (vis.keymasters[size_t(color)] & c.playerBit) != 0);
        return s;
    }
    case kBuoy: return InfoAndHero(c, cell, kBuoy, kInfoBuoy, heroVisit(adv::hero_flag::kBuoy));
    case kSwanPond: return InfoAndHero(c, cell, kSwanPond, kInfoSwanPond, heroVisit(adv::hero_flag::kSwanPond));
    case kCreatureBank:  // getCreatureBankHelpText GOG 0x40d3f0
        return CreatureBankText(c, cell, cell.cell->objectSubtype, c.h.curWatchPlayer, true, kQuickNewLine);
    case kGenerator1:
    case kGenerator4: {
        const std::vector<map::Dwelling>& d = c.Objects().dwellings;
        if (cell.extra >= d.size()) throw Undefined();
        const int owner = int8_t(d[cell.extra].owner);
        const int genType = d[cell.extra].subtype;
        const char* name = cell.type == kGenerator1 ? Ctx::Entry<80>(c.t.generators1, genType)
                                                    : Ctx::Entry<2>(c.t.generators4, genType);
        if (owner != -1) return std::string(name) + "\n\n" + c.OwnedBy(owner);
        return name;
    }
    case kDeadGuy: {
        std::string s = c.ObjectName(kDeadGuy);
        if (cell.trigger && hero) s += VisitedText(c, (curVis.corpses & (1u << ItemId(cell.extra))) != 0);
        return s;
    }
    case kDefenseTower: return InfoAndHero(c, cell, kDefenseTower, kInfoDefenseTower, heroItemVisit(kVisitDefenseTower));
    case kDerelictShip: return CreatureBankText(c, cell, kBankDerelictShip, c.h.curWatchPlayer, true, kQuickSeparator);
    case kSepulcher: return CreatureBankText(c, cell, kBankSepulcher, c.h.curWatchPlayer, true, kQuickSeparator);
    case kShipwreck: return CreatureBankText(c, cell, kBankShipwreck, c.h.curWatchPlayer, true, kQuickSeparator);
    case kDragonCity: return CreatureBankText(c, cell, kBankDragonCity, c.h.curWatchPlayer, true, kQuickSeparator);
    case kQuestGuard: {  // TQuestGuard::getQuickInfoText GOG 0x572e40
        const std::vector<map::QuestGuard>& guards = c.Objects().questGuards;
        if (cell.extra >= guards.size()) throw Undefined();
        const map::QuestGuard& g = guards[cell.extra];
        std::string s = c.ObjectName(kQuestGuard);
        if (HasInfo(g.visited, c.h.curWatchPlayer) && g.quest >= 0) {
            s += kQuickSeparator;
            s += QuestText(c, g.quest);
        }
        return s;
    }
    case kFaerieRing: return InfoAndHero(c, cell, kFaerieRing, kInfoFaerieRing, heroVisit(adv::hero_flag::kFaerieRing));
    case kFountainOfFortune: {
        std::string s = c.ObjectName(kFountainOfFortune);
        if (!cell.trigger) return s;
        if (PlayerKnowsCell(cell.extra, c.h.curWatchPlayer)) s += InfoText(c, kInfoFountainOfFortune);
        if (hero) s += VisitedText(c, (hero->flags & (adv::hero_flag::kFountainLuckMinus1 | adv::hero_flag::kFountainLuck1 |
                                          adv::hero_flag::kFountainLuck2 | adv::hero_flag::kFountainLuck3)) != 0);
        return s;
    }
    case kFountainOfYouth: return InfoAndHero(c, cell, kFountainOfYouth, kInfoFountainOfYouth, heroVisit(adv::hero_flag::kFountainOfYouth));
    case kGardenOfRevelation:
        return InfoAndHero(c, cell, kGardenOfRevelation, kInfoGardenOfRevelation, heroItemVisit(kVisitGardenOfRevelation));
    case kHillFort: return InfoAndHero(c, cell, kHillFort, kInfoHillFort, std::nullopt);
    case kObjectHero: {  // setHeroHelp (inlined)
        const game::HeroState* mapHero = HeroById(c.w, int32_t(cell.extra));
        if (!mapHero) throw Undefined();
        const std::optional<std::string> heroName = game::HeroNameAsRead(*mapHero);  // sprintf's %%s: strlen to the NUL
        if (!heroName) throw Undefined();
        const std::optional<std::string> s = map::FormatText(c.General(kTextHeroRollover), {*heroName, ClassName(c, *mapHero)});
        if (!s) throw Undefined();
        return *s;
    }
    case kIdolOfFortune: return InfoAndHero(c, cell, kIdolOfFortune, kInfoIdolOfFortune, heroVisit(adv::hero_flag::kIdolLuck | adv::hero_flag::kIdolMorale));
    case kLeanTo: {
        std::string s = c.ObjectName(kLeanTo);
        if (cell.trigger && hero) {
            const bool visited = (curVis.leanTos & (1u << ItemId(cell.extra))) != 0;
            const std::optional<std::string> f =
                map::FormatText(kQuickLeanToFormat, {c.General(visited ? kTextVisited : kTextUnvisited)});
            if (!f || f->size() >= 500) throw Undefined();
            s += *f;
        }
        return s;
    }
    case kLibrary: return InfoAndHero(c, cell, kLibrary, kInfoLibrary, heroItemVisit(kVisitLibrary));
    case kLighthouse: {
        std::string s = c.ObjectName(kLighthouse);
        if (cell.trigger) {
            const std::vector<map::Mine>& mines = c.Objects().mines;
            if (cell.extra >= mines.size()) throw Undefined();
            const int owner = int8_t(mines[cell.extra].owner);
            if (owner != -1) {
                const std::optional<std::string> f = map::FormatText(kQuickVisitFormat, {c.OwnedBy(owner)});
                if (!f || f->size() >= 500) throw Undefined();
                s += *f;
            }
        }
        return s;
    }
    case kMagicSchool: return InfoAndHero(c, cell, kMagicSchool, kInfoMagicSchool, heroItemVisit(kVisitMagicSchool));
    case kMagicSpring: {
        std::string s = c.ObjectName(kMagicSpring);
        if (!cell.trigger) return s;
        if (c.InfoFlag(kInfoMagicSpring, c.thisPlayer)) s += InfoText(c, kInfoMagicSpring);
        if (hero) {
            const bool visited = (curVis.springs & (1u << ItemId(cell.extra))) != 0;
            s += VisitedText(c, visited && !((cell.extra >> kExtraSpringFullBit) & 1));  // NewmapCell::magicSpringIsFull
        }
        return s;
    }
    case kMagicWell: return InfoAndHero(c, cell, kMagicWell, kInfoMagicWell, heroVisit(adv::hero_flag::kWell));
    case kMercCamp: return InfoAndHero(c, cell, kMercCamp, kInfoMercCamp, heroItemVisit(kVisitMercCamp));
    case kMermaid: return InfoAndHero(c, cell, kMermaid, kInfoMermaid, heroVisit(adv::hero_flag::kMermaid));
    case kMine: return MineText(c, cell, c.thisPlayer, true, kQuickNewLine);  // getMineHelpText GOG 0x40d670
    case kMysticalGarden: {
        std::string s = c.ObjectName(kMysticalGarden);
        if (cell.trigger) {
            const bool visited = (curVis.gardens & (1u << ItemId(cell.extra))) != 0;
            s += VisitedText(c, visited && !((cell.extra >> kExtraGardenFullBit) & 1));  // NewmapCell::gardenIsFull
        }
        return s;
    }
    case kOasis: return InfoAndHero(c, cell, kOasis, kInfoOasis, heroVisit(adv::hero_flag::kOasis));
    case kObelisk: {
        std::string s = c.ObjectName(kObelisk);
        if (cell.trigger) {
            if (cell.extra >= vis.obelisks.size()) throw Undefined();
            s += VisitedText(c, (int32_t(int8_t(vis.obelisks[cell.extra])) & c.playerBit) != 0);
        }
        return s;
    }
    case kPowerSchool: return InfoAndHero(c, cell, kPowerSchool, kInfoPowerSchool, heroItemVisit(kVisitPowerSchool));
    case kPyramid: {  // setPyramidHelp (inlined)
        std::string s = c.ObjectName(kPyramid);
        if (cell.trigger && hero) {
            s += kQuickSeparator;
            s += c.General(PlayerKnowsCell(cell.extra, hero->owner) ? kTextVisited : kTextUnvisited);
        }
        return s;
    }
    case kRallyFlag: return InfoAndHero(c, cell, kRallyFlag, kInfoRallyFlag, heroVisit(adv::hero_flag::kRallyFlag));
    case kResource: return Ctx::Entry<8>(c.t.resources, cell.cell->objectSubtype);
    case kSeer: {  // TSeerHut::getQuickInfoText GOG 0x5743e0
        const std::vector<map::SeerHut>& huts = c.Objects().seerHuts;
        if (cell.extra >= huts.size()) throw Undefined();
        const map::SeerHut& hut = huts[cell.extra];
        if (!HasInfo(hut.visited, uint8_t(c.thisPlayer))) return c.ObjectName(kSeer);
        if (!c.t.seerName) throw Undefined();
        const std::optional<std::string> name = c.t.seerName(hut);
        if (!name) throw Undefined();
        const std::optional<std::string> f = map::FormatText(c.General(kTextSeerHutName), {*name});
        if (!f) throw Undefined();
        std::string text = *f;
        if (hut.quest >= 0) {
            text += kQuickSeparator;
            text += QuestText(c, hut.quest);
        }
        return text;
    }
    case kShrine1: return ShrineText(c, cell, kInfoShrine1, kQuickNewLine, kQuickSeparator);  // setShrineHelpText 0x40d8d0
    case kShrine2: return ShrineText(c, cell, kInfoShrine2, kQuickNewLine, kQuickSeparator);
    case kShrine3: return ShrineText(c, cell, kInfoShrine3, kQuickNewLine, kQuickSeparator);
    case kSiren: {
        std::string s = c.ObjectName(kSiren);
        if (cell.trigger && hero) s += VisitedText(c, (hero->flags & adv::hero_flag::kSirens) != 0);
        return s;
    }
    case kStables: {
        std::string s = c.ObjectName(kStables);
        if (cell.trigger && hero) s += VisitedText(c, (hero->flags & adv::hero_flag::kStables) != 0);
        return s;
    }
    case kTemple: return InfoAndHero(c, cell, kTemple, kInfoTemple, heroVisit(adv::hero_flag::kTempleDay7 | adv::hero_flag::kTemple));
    case kTrainingGrounds:
        return InfoAndHero(c, cell, kTrainingGrounds, kInfoTrainingGrounds, heroItemVisit(kVisitTrainingGrounds));
    case kTreeOfKnowledge: return TreeText(c, cell, kQuickNewLine, kQuickSeparator);  // setTreeHelpText 0x40db00
    case kUniversity: return UniversityText(c, cell);
    case kWagon:        // setWagonHelpText (inlined)
    case kWarriorTomb:  // setTombHelpText (inlined)
    case kWaterWheel:   // setWaterWheelHelpText (inlined)
    case kWindmill:     // setWindmillHelpText (inlined)
        return KnownCellText(c, cell, cell.type, kQuickSeparator);
    case kWarSchool: return InfoAndHero(c, cell, kWarSchool, kInfoWarSchool, heroItemVisit(kVisitWarSchool));
    case kWateringHole: return InfoAndHero(c, cell, kWateringHole, kInfoWateringHole, heroVisit(adv::hero_flag::kWateringHole));
    case kWitchHut: return WitchHutText(c, cell, kQuickNewLine, kQuickSeparator);  // setWitchHutHelpText 0x40dcc0
    default: return c.ObjectName(cell.type);
    }
}

}  // namespace

const char* ArmySizeName(const HoverTexts& t, int count, int form) {
    // Inlined here: armyGroup::getArmySizeName GOG 0x44ade0 (the nine size rows).
    static const int kLimits[8] = {5, 10, 20, 50, 100, 250, 500, 1000};
    int row = 8;
    for (int i = 0; i < 8; ++i)
        if (count < kLimits[i]) {
            row = i;
            break;
        }
    if (!t.armySizes || form < 0 || form > 2 || !t.armySizes[row * 3 + form]) throw Undefined();
    return t.armySizes[row * 3 + form];
}

const char* ArmyName(const HoverTexts& t, int type, int count) {
    // getArmyName GOG 0x440100: "" for a type outside 0..g_creatureTypeLast (150); the table has 150 rows, so type 150
    // reads the record past it (exe data: Diff_VisitGen_BoxOor saw the image fault in formatString): Undefined
    // (SP-F61).
    constexpr int kCreatureTypeLastValue = 150;
    if (t.creatures && type == kCreatureTypeLastValue && t.creatures->size() == size_t(kCreatureTypeLastValue))
        throw Undefined();
    if (!t.creatures || type < 0 || size_t(type) >= t.creatures->size()) return "";
    const game::CreatureInfo& c = (*t.creatures)[size_t(type)];
    return count == 1 ? c.nameSingular.c_str() : c.namePlural.c_str();
}

// getArmyHelpText GOG 0x40abe0
std::string ArmyHelpText(const HoverTexts& t, const map::Army& source, bool showFullList) {
    map::Army army;  // armyGroup::initialize: no creatures, no troops
    for (int32_t& n : army.counts) n = 0;
    // Inlined here: armyGroup::add GOG 0x44ace0 (type, count, -1): the slot of the same type, else the first empty.
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        if (source.types[i] == -1) continue;
        int slot = -1;
        for (int k = 0; k < game::kArmySlotCount && slot < 0; ++k)
            if (army.types[k] == source.types[i]) slot = k;
        for (int k = 0; k < game::kArmySlotCount && slot < 0; ++k)
            if (army.types[k] == -1) slot = k;
        if (slot < 0) continue;
        army.types[slot] = source.types[i];
        if (army.counts[slot] < 0) army.counts[slot] = 0;
        army.counts[slot] += source.counts[i];
    }
    if (!t.general || t.general->Count() <= kTextArmyEntrySeparator) throw Undefined();
    std::string result = t.general->Line(kTextArmyHelpPrefix);
    result += " ";
    if (showFullList) {
        for (int i = 0; i < 7; ++i) {
            if (army.types[i] == -1) break;
            if (i > 0) {
                result += ", ";
                result += t.general->Line(kTextArmyEntrySeparator);
            }
            result += ArmySizeName(t, army.counts[i], 2);
            result += " ";
            result += ArmyName(t, army.types[i], 2);
        }
    } else {
        // Inlined here: armyGroup::getCreatureTotal GOG 0x44ada0 (the troops of the set slots).
        int amount = 0;
        for (int i = 0; i < 7; ++i)
            if (army.types[i] != -1) amount += army.counts[i];
        const char* name = army.types[1] == -1 ? ArmyName(t, army.types[0], 2) : t.general->Line(kTextCreaturesPlural);
        result += ArmySizeName(t, amount, 2);
        result += " ";
        result += name;
    }
    return result;
}

std::optional<HoverCell> AdjustedCell(const AdvMapWorld& w, const map::MapCell& cell, int x, int y) {
    // not called: type_obscuring_object::obscureCell GOG 0x4d75d0 and restoreCell GOG 0x4d76e0 - the cell is read as
    // the adjuster leaves it (the hero or boat lifted off), the map itself is not changed.
    HoverCell out;
    out.cell = &cell;
    out.type = cell.objectType;
    out.extra = cell.setup;
    out.trigger = (cell.flags & kCellTrigger) != 0;
    if (x == w.layout.viewCX && y == w.layout.viewCY && w.currentHero != -1) {
        const game::HeroState* hero = HeroById(w, w.currentHero);
        if (!hero) return std::nullopt;
        if (!hero->isVisible) {
            // HD.SoD's guard 0x4d7840: a hero whose x, y, z are off the map is not put there, and the adjuster's
            // restoreCell then finds it invisible: nothing changes, the pointer's cell is read as it is.
            if (w.game && mod::HdCellOutside(hero->x, hero->y, hero->z, w.game->map.map.body)) return out;
            // obscureCell(HERO, id) on the hero's own cell: the cell under the pointer is taken as it is (the hero is
            // put on its own cell, which the pointer's cell is when the view is centred on it).
            const map::MapCell* own = CellOfPoint(w, Point::Make(hero->x, hero->y, hero->z));
            if (own == &cell) {
                out.type = kObjectHero;
                out.extra = uint32_t(hero->id);
                out.trigger = true;
            } else if (!own) {
                return std::nullopt;
            }
            // What obscureCell(HERO, id) and the adjuster's restoreCell leave behind (uitest8): the hero keeps its own
            // cell's object (type, entrance flag, data) and position as the lifted object, stays off the map, and a
            // town entrance under it ends with no visiting hero (obscureCell set it, restoreCell cleared it). The
            // map's cell is as before. A town id past the towns: the original writes through getTown's pointer. The
            // position's bits 10..15 and 30..31 are the stack's in the original (getLocation's temporary type_point);
            // ours are 0.
            if (w.game && size_t(w.currentHero) < w.game->heroes.size()) {
                game::HeroState& lifted = w.game->heroes[size_t(w.currentHero)];
                const bool town = own->objectType == kObjectTown && (own->flags & kCellTrigger) != 0;
                if (town && size_t(own->setup) >= w.game->towns.size()) return std::nullopt;
                lifted.mixedPosition = (uint32_t(lifted.x) & 0x3ff) | (uint32_t(lifted.y) & 0x3ff) << 16 |
                                       (uint32_t(lifted.z) & 0xf) << 26;
                lifted.objectTypeUnder = own->objectType;
                lifted.objectBelowFlag = (own->flags & kCellTrigger) != 0;
                lifted.objectBelowSetup = own->setup;
                if (town) w.game->towns[size_t(own->setup)].visitingHero = -1;
            }
            return out;
        }
    }
    const map::MapCell* trigger = TriggerCell(w, cell);
    if (!trigger || trigger == &cell) return out;
    out.cell = trigger;
    out.type = trigger->objectType;
    out.extra = trigger->setup;
    out.trigger = (trigger->flags & kCellTrigger) != 0;
    if (trigger->objectType != cell.objectType) {
        if (trigger->objectType == kObjectHero) {
            const game::HeroState* hero = HeroById(w, int32_t(trigger->setup));
            // restoreCell gives back the object under the hero at the hero's own cell (mixedPosition) and obscureCell
            // covers its x, y, z again: only a hero standing on this trigger leaves the map as it was. Otherwise (a
            // hero not on the map, or a cell naming a hero standing elsewhere) the original changes the map.
            if (!hero || !hero->isVisible) return std::nullopt;
            const uint32_t m = hero->mixedPosition;
            // HD.SoD's guard 0x4d7950: a hero whose packed location is off the map is not lifted (and obscureCell
            // then finds it visible): the trigger is read with the hero on it.
            if (w.game && mod::HdCellOutside(int32_t(m << 22) >> 22, int32_t(m << 6) >> 22, int32_t(m << 2) >> 28,
                                             w.game->map.map.body))
                return out;
            const Point at = Point::Make(int(m & 0x3ff), int((m >> 16) & 0x3ff), int((m >> 26) & 0xf));
            if (CellOf(w, at.x, at.y, at.z) != trigger || CellOf(w, hero->x, hero->y, hero->z) != trigger)
                return std::nullopt;
            out.type = hero->objectTypeUnder;
            out.extra = hero->objectBelowSetup;
            out.trigger = hero->objectBelowFlag != 0;
        } else if (trigger->objectType == kObjectBoat) {
            const map::Boat* boat = BoatById(w, int32_t(trigger->setup));
            if (!boat || !boat->obscuring) return std::nullopt;
            // HD.SoD's guard 0x4d7950 on the boat's packed location, as for a hero above.
            int32_t bx = 0, by = 0, bz = 0;
            map::ObscuredXyz(*boat, bx, by, bz);
            if (w.game && mod::HdCellOutside(bx, by, bz, w.game->map.map.body)) return out;
            const Point at = Point::Make(int(boat->px), int(boat->py), int(boat->pz));
            if (CellOf(w, at.x, at.y, at.z) != trigger || CellOf(w, int16_t(boat->x), int16_t(boat->y), int16_t(boat->z)) != trigger)
                return std::nullopt;
            out.type = boat->cellObjectType;
            out.extra = boat->cellSetup;
            out.trigger = boat->cellEntrance != 0;
        }
    }
    return out;
}

std::optional<std::string> RolloverText(const AdvMapWorld& w, const HoverWorld& h, const map::MapCell& cell, int rx,
                                        int ry) {
    if (!h.texts) return std::nullopt;
    const int thisPlayer = w.localPlayer;
    if (thisPlayer < 0 || thisPlayer >= kPlayerCount) return std::nullopt;
    const HoverWorld shown = ShownWorld(h);
    Ctx c{w, shown, *h.texts};
    c.thisPlayer = thisPlayer;
    c.playerBit = 1 << thisPlayer;
    c.currHero = w.localHero == -1 ? nullptr : HeroById(w, w.localHero);
    if (w.localHero != -1 && !c.currHero) return std::nullopt;
    const std::optional<HoverCell> adjusted = AdjustedCell(w, cell, rx, ry);
    if (!adjusted) return std::nullopt;
    // HD.TE's LoHook 0x40b158 (0x010b5280), after the cell is adjusted: an artifact is named, "%s (%s)".
    if (mod::Current().hd.advMovementHints && adjusted->type == kLyingArtifact && h.artifacts &&
        size_t(uint16_t(adjusted->cell->objectSubtype)) < h.artifacts->size())
        return std::string(c.ObjectName(kLyingArtifact)) + " (" +
               (*h.artifacts)[size_t(uint16_t(adjusted->cell->objectSubtype))].name + ")";
    try {
        std::string s = Text(c, *adjusted);
        if (s.size() >= kTextSize) return std::nullopt;
        return s;
    } catch (const Undefined&) {
        return std::nullopt;
    }
}

std::optional<std::string> QuickInfoText(const AdvMapWorld& w, const HoverWorld& h, Point origin, int cellX, int cellY,
                                         int z) {
    if (!h.texts) return std::nullopt;
    const int playerId = w.localPlayer;
    if (playerId < 0 || playerId >= kPlayerCount) return std::nullopt;
    const HoverWorld shown = ShownWorld(h);
    Ctx c{w, shown, *h.texts};
    c.thisPlayer = playerId;
    c.playerBit = 1 << playerId;
    c.currHero = w.localHero == -1 ? nullptr : HeroById(w, w.localHero);
    if (w.localHero != -1 && !c.currHero) return std::nullopt;
    c.visitFormat = kQuickVisitFormat;
    c.knownFormat = kQuickKnownFormat;
    // game::getLocalPlayer 0x4ce9b0 / getLocalPlayerGamePos 0x4cea20 are the world's; NewfullMap::zCell 0x408770 is
    // CellOf, type_point::isValid 0x4b1330 the bounds test, getMapExtra 0x4f79b0 the vision word read below; type_cell_adjuster::getTriggerCell 0x40afb0 is
    // AdjustedCell (the map is read as the adjuster leaves it, its net writes done there):
    // Inlined here (AdjustedCell): type_obscuring_object::obscureCell GOG 0x4d75d0 / restoreCell GOG 0x4d76e0.
    // NewmapCell::getSpecialTerrain 0x4fce20 is SpecialTerrain, hero::getClassName 0x4d8f70
    // ClassName. The caller sizes and shows the text (getQuickviewSize 0x4f62a0, normalDialog 0x4f6570).

    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (the world's localPlayer / localHero).
    // Inlined here: NewfullMap::zCell GOG 0x408770 (CellOf's cell index).
    // Inlined here: type_point::isValid GOG 0x4b1330 (the bounds test below; z is not checked).
    // Inlined here: getMapExtra GOG 0x4f79b0 (the vision word read below).
    // Inlined here: NewmapCell::getSpecialTerrain GOG 0x4fce20 (SpecialTerrain, through QuickText).
    // not called: type_obscuring_object::obscureCell GOG 0x4d75d0 - type_cell_adjuster's lift and restore leave the map
    // as it was; AdjustedCell reads the cell as the adjuster sees it and refuses where they would change the map.
    // getLocalPlayerGamePos 0x4cea20 is the world's; type_cell_adjuster::getTriggerCell 0x40afb0 is AdjustedCell;
    // hero::getClassName 0x4d8f70 is ClassName. The caller (Game::QuickInfo) sizes and shows the text
    // (getQuickviewSize 0x4f62a0, normalDialog 0x4f6570).
    const int x = origin.x + cellX, y = origin.y + cellY;
    try {
        std::string s;
        if (!(x >= 0 && x < w.mapWidth && y >= 0 && y < w.mapHeight)) {  // type_point::isValid (z is not checked)
            s = c.General(kTextMapBorder);
        } else {
            const map::MapCell* cell = CellOf(w, x, y, z);
            const std::vector<uint8_t>& tv = w.game->map.map.body.tileVision;
            const size_t at = (size_t(z) * size_t(w.mapHeight) + size_t(y)) * size_t(w.mapWidth) + size_t(x);
            if (!cell || z < 0 || at * 2 + 1 >= tv.size()) return std::nullopt;
            const uint16_t extra = uint16_t(tv[at * 2] | tv[at * 2 + 1] << 8);  // getMapExtra
            if (!(extra & c.playerBit)) {
                s = c.General(kTextQuickShrouded);
            } else {
                const std::optional<HoverCell> adjusted = AdjustedCell(w, *cell, cellX, cellY);
                if (!adjusted) return std::nullopt;
                s = QuickText(c, *adjusted);
            }
        }
        if (s.size() >= kTextSize) return std::nullopt;
        return s;
    } catch (const Undefined&) {
        return std::nullopt;
    }
}

void QuickInfoPosition(int cellX, int cellY, int width, int height, int& x, int& y) {
    x = cellX * 32;
    y = cellY * 32;
    if (x < 8) x = 8;
    if (y < 8) y = 8;
    const int right = 600 + Layout().dx, bottom = 552 + Layout().dy;
    if (x + width > right) x = right - width;
    if (y + height > bottom) y = bottom - height;
}

namespace {

// The cells whose way SoD_SP prices (the handler 0x1000a3d0): on land the ground, and on water only a boat, a hero or a
// shipwreck to step on; from a boat the water and an anchor point.
bool SodSpPricedCell(const map::MapCell& cell, bool inBoat) {
    const bool water = cell.terrain == 8;
    if (inBoat) return water || cell.objectType == kAnchorPoint;
    return !water || ((cell.flags & kCellTrigger) != 0 &&
                      (cell.objectType == kObjectBoat || cell.objectType == kObjectHero || cell.objectType == kShipwreck));
}

}  // namespace

std::string SodSpRolloverText(const std::string& text, const AdvMapWorld& w, const HoverWorld& h,
                              const map::MapCell& cell, Point at) {
    if (!mod::SodSp(&mod::Options::SodSp::adventureCoordinates) || mod::Multiplayer()) return text;
    if (at.x < 0 || at.y < 0 || at.x >= w.mapWidth || at.y >= w.mapWidth) return text;
    std::string out = text;
    const game::HeroState* hero = w.currentHero == -1 ? nullptr : HeroById(w, w.currentHero);
    if (h.altHeld && !(cell.flags & kCellBlocked) && hero && (hero->x != at.x || hero->y != at.y) && hero->z == at.z &&
        SodSpPricedCell(cell, (hero->flags & kHeroInBoat) != 0) && h.movementCost) {
        if (const std::optional<int32_t> cost = h.movementCost(at))
            out = content::CoreGameText("sodsp.movementCost", {{"cost", std::to_string(*cost)}});
    }
    mod::NoteChange("adventureCoordinates");
    return out + " " + SodSpColorTag(mod::Current().sodsp.colorAdventureCoord) + "(" + std::to_string(at.x) + ", " +
           std::to_string(at.y) + ", " + std::to_string(at.z) + ")}";
}

bool SetRolloverText(const AdvMapWorld& w, const HoverWorld& h, const map::MapCell& cell, int rx, int ry, Point at) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (RolloverText: the world's localPlayer / localHero).
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (RolloverText: the world's localPlayer, host-supplied).
    // Inlined here: armyGroup::getArmySizeName GOG 0x44ade0 (ArmySizeName, through RolloverText's Text).
    // Inlined here: NewmapCell::getSpecialTerrain GOG 0x4fce20 (SpecialTerrain, through RolloverText's Text).
    // not called: type_obscuring_object::obscureCell GOG 0x4d75d0 - type_cell_adjuster's lift and restore leave the map
    // as it was; AdjustedCell reads the cell as the adjuster sees it and refuses where they would change the map.
    if (h.chatHasFocus) return true;
    // The adjuster's net writes are RolloverText's AdjustedCell:
    // Inlined here: type_obscuring_object::restoreCell GOG 0x4d76e0 and obscureCell GOG 0x4d75d0.
    const std::optional<std::string> s = RolloverText(w, h, cell, rx, ry);
    if (!s) return false;
    // drawRolloverText GOG 0x40b0e0, inlined in GOG (AdvWindow::SetRolloverLine through the callback):
    // host: drawRolloverText - heroWindow::broadcastMessage GOG 0x5fee40 (the status line's text)
    // host: drawRolloverText - heroWindowManager::updateScreen GOG 0x602bd0 (the status line's rectangle)
    // SoD_SP's LoHook 0x40d0db stands right before that broadcast.
    if (h.drawRolloverText) h.drawRolloverText(SodSpRolloverText(*s, w, h, cell, at));
    return true;
}

}  // namespace h3::ui::advmap

namespace h3::ui::advmap {

bool HoverTextsFrom(const game::GameTexts& texts, HoverTexts& out) {
    using game::TextFileId;
    auto lines = [&](TextFileId id, size_t first, size_t count) -> const char* const* {
        const std::vector<const char*>& l = texts.File(id).lines;
        if (!texts.File(id).res || l.size() < first + count) return nullptr;
        return l.data() + first;
    };
    // Arraytxt.txt keeps its blocks' lines one after another.
    auto block = [&](int b) -> const char* const* {
        size_t from = 0;
        for (int i = 0; i < b; ++i) from += size_t(game::kArrayTextBlocks[i].count);
        return lines(TextFileId::ArrayText, from, size_t(game::kArrayTextBlocks[b].count));
    };
    out.general = texts.File(TextFileId::General).res ? &texts.File(TextFileId::General).res->text : nullptr;
    out.objectNames = lines(TextFileId::AdvObjNames, 0, kObjectTypeCount);
    out.resources = lines(TextFileId::ResourceNames, 0, 8);
    out.mines = lines(TextFileId::MineNames, 0, 8);
    out.terrainNames = lines(TextFileId::TerrainNames, 0, kTerrainCount);
    out.tentColors = lines(TextFileId::TentColors, 0, kPlayerCount);
    out.infoNames = lines(TextFileId::ExtraInfo, 0, kInfoFlagCount);
    out.generators1 = lines(TextFileId::CrGen1, 0, 80);
    out.generators4 = lines(TextFileId::CrGen4, 0, 2);
    out.ownedBy = block(3);       // gOwnedByColor
    out.armySizes = block(14);    // gArmySizeNames
    out.treePrices = block(15);   // const_wise_tree_price_text
    out.townTypes = block(19);    // gTownTypeNames
    return out.general && out.objectNames && out.resources && out.mines && out.tentColors && out.infoNames &&
           out.generators1 && out.generators4 && out.ownedBy && out.armySizes && out.treePrices && out.townTypes &&
           out.terrainNames;
}

}  // namespace h3::ui::advmap

namespace h3::ui::advmap {

namespace {

enum : int {
    kPointerArrow = 0, kPointerHero = 2, kPointerTown = 3, kPointerWalk = 4, kPointerSword = 5, kPointerBoat = 6,
    kPointerAnchor = 7, kPointerExchange = 8, kPointerEvent = 9, kPointerBoatEvent = 28, kPointerScrollFirst = 32,
    kPointerScrollLast = 39,
};
constexpr int32_t kShipyard = 87, kCursorBoat = 8, kWater = 8;

void SetPointer(const HoverHost& host, int frame) {
    if (host.setPointer) host.setPointer(frame);
}

int PointerFrame(const HoverHost& host) { return host.pointerFrame ? host.pointerFrame() : 0; }

// mouseInScrollZone: the pointer on the screen within 16 pixels of its edges.
bool InScrollZone(const HoverHost& host) {
    int x = 0, y = 0;
    if (host.mouseCoords) host.mouseCoords(x, y);
    const int w = Layout().w, h = Layout().h;
    if (x < 0 || x >= w || y < 0 || y >= h) return false;
    return !(x >= 16 && x <= w - 16 && y >= 16 && y <= h - 16);
}

const game::TownState& TownAt(const AdvMapWorld& w, uint32_t i) {
    if (i >= w.game->towns.size()) throw Undefined();
    return w.game->towns[i];
}

const game::HeroState& HeroAt(const AdvMapWorld& w, int32_t id) {
    const game::HeroState* h = HeroById(w, id);
    if (!h) throw Undefined();
    return *h;
}

// getTriggerCell()->getMapExtraInfo() of a cell (the original dereferences a missing trigger).
uint32_t TriggerExtra(const AdvMapWorld& w, const map::MapCell& cell) {
    const map::MapCell* t = TriggerCell(w, cell);
    uint32_t extra = 0;
    if (!t || !CellMapExtraInfo(w, *t, extra)) throw Undefined();
    return extra;
}

// getMapExtra GOG 0x4f79b0 of the hovered point: past the vision array the original reads unknown memory.
uint16_t HoverExtra(const AdvMapWorld& w, Point p) {
    const std::optional<uint16_t> e = MapExtraAt(w, p.x, p.y, p.z);
    if (!e) throw Undefined();
    return *e;
}

bool Valid(const AdvMapWorld& w, Point p) { return p.x >= 0 && p.x < w.mapWidth && p.y >= 0 && p.y < w.mapHeight; }

// advManager::getNormalCursor GOG 0x40e280
int NormalCursorOf(const AdvMapView& v, const AdvMapWorld& w, const HoverControl& c, const map::MapCell& cell) {
    const bool trigger = (cell.flags & kCellTrigger) != 0;
    // Inlined here: getMapExtra GOG 0x4f79b0 (MapExtra: the vision word of the hovered cell).
    if (HoverExtra(w, v.lastMapHover) & 0x100) {
        if (!trigger) return kPointerSword;
        if (!c.objectTypes || cell.objectType < 0 || size_t(cell.objectType) >= c.objectTypes->size()) throw Undefined();
        if (!mod::BlocksLanding(cell.objectType, (*c.objectTypes)[size_t(cell.objectType)].cannotEnter)) return kPointerSword;
    }
    if (v.cursorType == kCursorBoat) return trigger && cell.terrain == kWater ? kPointerBoatEvent : kPointerBoat;
    if (trigger) {
        if (cell.terrain != kWater) return kPointerEvent;
        if (cell.objectType == kShipwreck) return kPointerEvent;
    }
    return kPointerWalk;
}

}  // namespace

std::optional<bool> TownHasGarrison(const AdvMapWorld& w, const game::TownState& t) {
    if (t.visitingHero >= 0) return true;
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the town's slots).
    const int32_t* types = t.garrisonTypes;
    if (t.garrisonHero >= 0) {
        const game::HeroState* h = HeroById(w, t.garrisonHero);
        if (!h) return std::nullopt;
        types = h->armyTypes;
    }
    // Inlined here: armyGroup::hasCreatures GOG 0x4496a0 (any slot's type other than -1).
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (types[k] != -1) return true;
    return false;
}

bool InMapArea(const HoverControl& c, int x, int y) {
    const AdvMapWorld::Rect& m = c.mapRect;
    return x >= m.x && x < m.y + m.w && y >= m.y && y < m.y + m.h;
}

std::optional<int> NormalCursor(const AdvMapView& v, const AdvMapWorld& w, const HoverControl& c,
                                const map::MapCell& cell) {
    try {
        return NormalCursorOf(v, w, c, cell);
    } catch (const Undefined&) {
        return std::nullopt;
    }
}

std::optional<int> ProcessWaitingHover(AdvMapView& v, const AdvMapWorld& w, const HoverWorld& h, const HoverControl& c,
                                       const HoverHost& host, int mouseX, int mouseY) {
    try {
        if (InMapArea(c, mouseX, mouseY)) {
            const int rx = mouseX / 32, ry = mouseY / 32;
            v.advCommand = kCommandNone;
            v.lastHoverX = rx;
            v.lastHoverY = ry;
            v.lastMapHover = Point::Make(v.radarOrigin.x + rx, v.radarOrigin.y + ry, v.radarOrigin.z);
            // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[w.localPlayer]).
            // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied: the player bit).
            // Inlined here: type_point::isValid GOG 0x4b1330 (Valid) and getMapExtra GOG 0x4f79b0 (MapExtra).
            // Inlined here: NewfullMap::zCell GOG 0x408770 (CellOfPoint's cell index).
            // Inlined here: game::isLocalHuman GOG 0x4ce970 (the owner's range test and c.localHuman).
            const int local = w.localPlayer;
            if (local < 0 || local >= kPlayerCount) throw Undefined();
            const int bit = 1 << local;
            const map::PlayerState& player = w.game->players[size_t(local)];
            if (Valid(w, v.lastMapHover) && (HoverExtra(w, v.lastMapHover) & bit) &&
                (w.localHero == -1 || HeroAt(w, w.localHero).z == v.radarOrigin.z)) {
                const Point at = Point::Make(v.radarOrigin.x + v.lastHoverX, v.radarOrigin.y + v.lastHoverY,
                                             v.radarOrigin.z);
                const map::MapCell* cell = CellOfPoint(w, at);
                if (!cell) throw Undefined();
                if (!SetRolloverText(w, h, *cell, rx, ry, v.lastMapHover)) throw Undefined();
                if (cell->objectType == kObjectTown) {
                    const game::TownState& t = TownAt(w, cell->setup);
                    if (t.owner >= 0 && t.owner < kPlayerCount && c.localHuman[size_t(t.owner)]) {
                        v.advCommand = player.currentTown == -1 ? kCommandSelectTown : kCommandViewTown;
                        SetPointer(host, kPointerTown);
                        return 1;
                    }
                } else if (cell->objectType == kObjectHero) {
                    const game::HeroState& hero = HeroAt(w, int32_t(cell->setup));
                    if (hero.owner >= 0 && hero.owner < kPlayerCount && c.localHuman[size_t(hero.owner)] &&
                        hero.owner == h.netLocalGamePos) {
                        SetPointer(host, kPointerHero);
                        v.advCommand = w.localHero == -1 ? kCommandSelectHero : kCommandViewHero;
                        return 1;
                    }
                }
            } else {
                SetPointer(host, kPointerArrow);
                return 1;
            }
            SetPointer(host, kPointerArrow);
            return 1;
        }
        const int frame = PointerFrame(host);
        if (frame < kPointerScrollFirst || frame > kPointerScrollLast || !InScrollZone(host))
            SetPointer(host, kPointerArrow);
        if (host.windowHover) host.windowHover(mouseX, mouseY);
        return 1;
    } catch (const Undefined&) {
        return std::nullopt;
    }
}

std::optional<int> ProcessHover(AdvMapView& v, const AdvMapWorld& w, const HoverWorld& h, const HoverControl& c,
                                const HoverHost& host, int mouseX, int mouseY) {
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (w.currentPlayerLocalHuman, g_currentPlayer's).
    if (!w.currentPlayerLocalHuman) return ProcessWaitingHover(v, w, h, c, host, mouseX, mouseY);
    // Inlined here: type_point::isValid GOG 0x4b1330 (Valid) and getMapExtra GOG 0x4f79b0 (MapExtra).
    // Inlined here: NewfullMap::zCell GOG 0x408770 (CellOfPoint's cell index).
    // Inlined here: NewmapCell::getMapExtraInfo GOG 0x4fcc30 (TriggerExtra's CellMapExtraInfo).
    try {
        if (!InMapArea(c, mouseX, mouseY)) {
            const int frame = PointerFrame(host);
            if (frame < kPointerScrollFirst || frame > kPointerScrollLast || !InScrollZone(host))
                SetPointer(host, kPointerArrow);
            if (host.windowHover) host.windowHover(mouseX, mouseY);
            return 1;
        }
        const int rx = mouseX / 32, ry = mouseY / 32;
        if (v.lastHoverX == rx && v.lastHoverY == ry) return 1;
        v.advCommand = kCommandNone;
        v.lastHoverX = rx;
        v.lastHoverY = ry;
        v.lastMapHover = Point::Make(v.radarOrigin.x + rx, v.radarOrigin.y + ry, v.radarOrigin.z);
        if (!Valid(w, v.lastMapHover) || !(HoverExtra(w, v.lastMapHover) & c.curPlayerBit)) {
            SetPointer(host, kPointerArrow);
            return 1;
        }
        const map::MapCell* cellp = CellOfPoint(w, v.lastMapHover);
        if (!cellp) throw Undefined();
        const map::MapCell& cell = *cellp;
        if (!SetRolloverText(w, h, cell, rx, ry, v.lastMapHover)) throw Undefined();
        const int32_t current = w.currentHero;
        if (current != -1 && HeroAt(w, current).z != v.lastMapHover.z) {
            SetPointer(host, kPointerArrow);
            return 1;
        }
        const int local = h.netLocalGamePos;
        const bool trigger = (cell.flags & kCellTrigger) != 0;
        if (current == -1) {
            if (cell.objectType == kObjectTown) {
                const game::TownState& t = TownAt(w, TriggerExtra(w, cell));
                if (OnSameTeam(w, t.owner, local) || v.debugViewAll) {
                    SetPointer(host, kPointerTown);
                    v.advCommand = kCommandViewTown;
                    return 1;
                }
            }
            if (cell.objectType == kObjectHero && HeroAt(w, int32_t(cell.setup)).owner == local) {
                SetPointer(host, kPointerHero);
                v.advCommand = kCommandViewHero;
                return 1;
            }
            if (cell.objectType == kShipyard && OnSameTeam(w, int8_t(uint8_t(TriggerExtra(w, cell))), local)) {
                SetPointer(host, kPointerBoat);
                v.advCommand = kCommandShipyard;
                return 1;
            }
            SetPointer(host, kPointerArrow);
            return 1;
        }
        const game::HeroState& hero = HeroAt(w, current);
        const Point at = Point::Make(hero.x, hero.y, hero.z);
        if (at.x == v.lastMapHover.x && at.y == v.lastMapHover.y && at.z == v.lastMapHover.z) {
            SetPointer(host, kPointerHero);
            v.advCommand = kCommandViewHero;
            return 1;
        }
        auto clear = [&] {
            if (host.clearPath) host.clearPath();
            SetPointer(host, kPointerArrow);
            return 1;
        };
        if (cell.flags & kCellBlocked) {
            if (cell.objectType == kObjectTown) {
                const game::TownState& t = TownAt(w, TriggerExtra(w, cell));
                if (OnSameTeam(w, t.owner, local) || v.debugViewAll) {
                    SetPointer(host, kPointerTown);
                    v.advCommand = kCommandSelectTown;
                    return 1;
                }
            } else if (cell.objectType == kShipyard) {
                if (OnSameTeam(w, int8_t(uint8_t(TriggerExtra(w, cell))), local)) {
                    SetPointer(host, kPointerBoat);
                    v.advCommand = kCommandShipyard;
                    return 1;
                }
            }
            return clear();
        }
        const bool inBoat = (hero.flags & kHeroInBoat) != 0;
        if (!inBoat && cell.terrain == kWater && (cell.objectType != kObjectHero || !trigger) &&
            (cell.objectType != kObjectBoat || !trigger) && (cell.objectType != kShipwreck || !trigger))
            return clear();
        if (inBoat && cell.terrain != kWater && cell.objectType != kAnchorPoint) return clear();
        // host: seedTo - advManager::seedTo GOG 0x4194a0 (the pathfinder's seeding is the host's).
        if (host.seedTo) host.seedTo(v.lastMapHover);
        const std::optional<PathCellInfo> pc = host.pathCell ? host.pathCell(v.lastMapHover) : std::nullopt;
        if (!pc) throw Undefined();
        int turns = 0, mouseOffset = 0, cursor = kPointerArrow;
        if (pc->visited) {
            if (pc->cost <= hero.movement) {
                turns = 0;
            } else {
                if (hero.maxMovement == 0) throw Undefined();
                turns = (pc->cost - hero.movement - 1) / hero.maxMovement + 1;
                if (turns > 3) turns = 3;
            }
            v.advCommand = kCommandMoveHero;
            mouseOffset = turns * 6;
            switch (cell.objectType) {
            case kObjectBoat:
                if (v.cursorType != kCursorBoat) {
                    cursor = kPointerBoat;
                    v.advCommand = kCommandMoveHero;
                } else {
                    cursor = kPointerArrow;
                    v.advCommand = kCommandNone;
                }
                break;
            case kAnchorPoint:
                cursor = v.cursorType == kCursorBoat ? kPointerAnchor : NormalCursorOf(v, w, c, cell);
                break;
            case kMonster:
                cursor = kPointerSword;
                break;
            case kObjectHero:
                if (!OnSameTeam(w, HeroAt(w, int32_t(cell.setup)).owner, local)) {
                    cursor = kPointerSword;
                } else {
                    cursor = kPointerExchange;
                    v.advCommand = kCommandMoveHero;
                }
                break;
            case kGarrison:
                cursor = -1;
                if (trigger) {
                    const std::vector<map::Garrison>& g = w.game->map.map.objects.garrisons;
                    if (cell.setup >= g.size()) throw Undefined();
                    // Inlined here: armyGroup::hasCreatures GOG 0x4496a0 (getGarrisonCursor's guards test).
                    bool has = false;
                    for (int32_t t : g[cell.setup].army.types) has = has || t != -1;
                    if (!OnSameTeam(w, int8_t(g[cell.setup].owner), local) && has) cursor = kPointerSword;
                }
                if (cursor == -1) cursor = NormalCursorOf(v, w, c, cell);
                break;
            case kObjectTown: {
                // GOG 0x40eaf8..0x40eb0f: the town's address is formed (NULL for -1) but m_isTrigger is tested first;
                // a non-trigger cell takes getNormalCursor without reading the town.
                bool sword = false;
                if (trigger) {
                    const game::TownState& t = TownAt(w, cell.setup);
                    const std::optional<bool> garrison = TownHasGarrison(w, t);
                    if (!garrison) throw Undefined();
                    sword = !OnSameTeam(w, t.owner, local) && *garrison;
                }
                cursor = sword ? kPointerSword : NormalCursorOf(v, w, c, cell);
                break;
            }
            default:
                cursor = NormalCursorOf(v, w, c, cell);
                break;
            }
        }
        SetPointer(host, cursor + (v.cursorType == kCursorBoat && cursor == kPointerBoatEvent ? turns : mouseOffset));
        return 1;
    } catch (const Undefined&) {
        return std::nullopt;
    }
}

}  // namespace h3::ui::advmap

namespace h3::ui::advmap {

namespace {

constexpr int kAndLine = 142;             // genrltxt.txt: joinTextList's last separator
constexpr int kCreatureTypeLast = 150;    // g_creatureTypeLast: getArmyName gives "" past it

std::optional<std::string> HeroNameOf(const game::HeroState& h) {
    return game::HeroNameAsRead(h);  // strlen to the NUL, past the 13 bytes when there is none
}

std::optional<std::string> CreatureNameOf(const map::QuestTextContext& c, int32_t type, bool singular) {
    if (type < 0 || type > kCreatureTypeLast) return std::string();
    if (!c.creatures || size_t(type) >= c.creatures->size()) return std::nullopt;
    const game::CreatureInfo& info = (*c.creatures)[size_t(type)];
    return singular ? info.nameSingular : info.namePlural;
}

// type_resource_quest::getRequirementText's "%d %s" of a resource; the quest's description takes it from there too.
std::optional<std::string> ResourceRequirement(int32_t amount, const std::string& name) {
    // SoD_SP's ResourcesFormat (LoHook 0x571709, handler 0x1000a880): commas, a space and the name.
    if (amount > mod::kSodSpPlainNumber && mod::SodSpNumbers()) {
        mod::NoteChange("resourcesFormat");
        return mod::SodSpCommas(amount) + " " + name;
    }
    return map::FormatText(map::kTextCountName, {amount, name});
}

}  // namespace

// The quests' getRequirementText (the nine classes' virtual; type_experience_quest's "%d" of the level,
// skillRequirementText, the defeated or required hero's name, getArmyName(monster, 2), joinTextList of the artifacts,
// of "%d %s" of the creatures and of the resources, nothing for the player's colour).
std::optional<std::string> QuestRequirementText(const map::Quest& q, const map::QuestTextContext& c) {
    if (!c.texts || q.type < kQuestExperience || q.type > kQuestBelongToPlayer) return std::nullopt;
    const map::QuestTexts& t = *c.texts;
    if (t.general.size() <= size_t(kAndLine)) return std::nullopt;
    const std::string& andWord = t.general[kAndLine];
    switch (q.type) {
    case kQuestExperience: return map::FormatText("%d", {int32_t(q.value)});
    case kQuestPrimarySkills: {  // type_skill_quest::skillRequirementText 0x56dfa0 (inlined)
        std::vector<std::string> items;
        for (int k = 0; k < game::kPrimarySkillCount; ++k) {
            const int8_t v = int8_t(q.primary[size_t(k)]);
            if (v <= 0) continue;
            const std::optional<std::string> s = map::FormatText(map::kTextSkillValue, {t.primarySkills[size_t(k)], int32_t(v)});
            if (!s) return std::nullopt;
            items.push_back(*s);
        }
        return map::JoinTextList(items, andWord);
    }
    case kQuestDefeatHero:
    case kQuestBeHero: {
        const int32_t i = int32_t(q.type == kQuestDefeatHero ? q.target : q.value);
        if (!c.heroes || i < 0 || size_t(i) >= c.heroes->size()) return std::nullopt;
        return HeroNameOf((*c.heroes)[size_t(i)]);
    }
    case kQuestDefeatMonster: return CreatureNameOf(c, q.monster, false);
    case kQuestArtifacts: {
        std::vector<std::string> items;
        for (int32_t a : q.artifacts) {
            if (!c.artifacts || a < 0 || size_t(a) >= c.artifacts->size()) return std::nullopt;
            items.push_back((*c.artifacts)[size_t(a)].name);
        }
        return map::JoinTextList(items, andWord);
    }
    case kQuestCreatures: {
        std::vector<std::string> items;
        for (size_t k = 0; k < q.creatureTypes.size(); ++k) {
            if (k >= q.creatureCounts.size()) return std::nullopt;
            const int32_t count = q.creatureCounts[k];
            const std::optional<std::string> name = CreatureNameOf(c, q.creatureTypes[k], count == 1);
            if (!name) return std::nullopt;
            const std::optional<std::string> s = map::FormatText(map::kTextCountName, {count, *name});
            if (!s) return std::nullopt;
            items.push_back(*s);
        }
        return map::JoinTextList(items, andWord);
    }
    case kQuestResources: {
        std::vector<std::string> items;
        for (int k = 0; k < game::kResourceCount; ++k) {
            const int32_t v = q.resources[size_t(k)];
            if (v <= 0) continue;
            const std::optional<std::string> s = ResourceRequirement(v, t.resources[size_t(k)]);
            if (!s) return std::nullopt;
            items.push_back(*s);
        }
        return map::JoinTextList(items, andWord);
    }
    default: return std::string();
    }
}

// The quest's log format (the column's fifth string, 5·type + 4).
std::optional<std::string> QuestLogFormat(const map::Quest& q, const map::QuestTextContext& c) {
    if (!c.texts || !c.texts->seerHut || q.type < kQuestExperience || q.type > kQuestBelongToPlayer) return std::nullopt;
    const game::SeerHutColumn* column = c.texts->seerHut->Column(q.seerHut != 0, q.textVariant);  // outside 0..2: unchecked
    if (!column) return std::nullopt;
    return (*column)[size_t(5 * q.type + 4)];
}

std::optional<std::string> QuestLogText(const map::Quest& q, const map::QuestTextContext& c, const std::string* seerName) {
    const std::optional<std::string> format = QuestLogFormat(q, c);
    const std::optional<std::string> requirement = QuestRequirementText(q, c);
    if (!format || !requirement) return std::nullopt;
    if (seerName) return map::FormatText(*format, {*requirement, *seerName});
    return map::FormatText(*format, {*requirement});
}

namespace {

using OptText = std::optional<std::string>;

// The quests' getQuestDescription: the format is the text group's fourth (5·type + 3 of the quest's column), `andWord`
// genrltxt's line before the last list item (joinTextList).

// type_experience_quest::getQuestDescription GOG 0x56d410: the level.
OptText ExperienceQuestDescription(const map::Quest& q, const std::string& format) {
    return map::FormatText(format, {int32_t(q.value)});
}

// type_skill_quest::getQuestDescription GOG 0x56d990: "%s %i" of each primary skill above 0, joined.
OptText SkillQuestDescription(const map::Quest& q, const map::QuestTexts& t, const std::string& format,
                              const std::string& andWord) {
    // Inlined here: type_skill_quest::skillRequirementText GOG 0x56dfa0.
    std::vector<std::string> items;
    for (int k = 0; k < game::kPrimarySkillCount; ++k) {
        const int8_t v = int8_t(q.primary[size_t(k)]);
        if (v <= 0) continue;
        const OptText s = map::FormatText(map::kTextSkillValue, {t.primarySkills[size_t(k)], int32_t(v)});
        if (!s) return std::nullopt;
        items.push_back(*s);
    }
    return map::FormatText(format, {map::JoinTextList(items, andWord)});
}

// type_defeat_hero_quest::getQuestDescription GOG 0x56e340: the defeated hero setDefaultText found (-1: NULL).
OptText DefeatHeroQuestDescription(const map::Quest& q, const map::QuestTextContext& c, const std::string& format) {
    const int32_t i = int32_t(q.target);
    if (!c.heroes || i < 0 || size_t(i) >= c.heroes->size()) return std::nullopt;
    const OptText name = HeroNameOf((*c.heroes)[size_t(i)]);
    if (!name) return std::nullopt;
    return map::FormatText(format, {*name});
}

// type_monster_quest::getQuestDescription GOG 0x56eb30: getArmyName(monster, 2).
OptText MonsterQuestDescription(const map::Quest& q, const map::QuestTextContext& c, const std::string& format) {
    const OptText name = CreatureNameOf(c, q.monster, false);
    if (!name) return std::nullopt;
    return map::FormatText(format, {*name});
}

// type_artifact_quest::getQuestDescription GOG 0x56f730: the artifacts' names, joined.
OptText ArtifactQuestDescription(const map::Quest& q, const map::QuestTextContext& c, const std::string& format,
                                 const std::string& andWord) {
    std::vector<std::string> items;
    for (int32_t a : q.artifacts) {
        if (!c.artifacts || a < 0 || size_t(a) >= c.artifacts->size()) return std::nullopt;
        items.push_back((*c.artifacts)[size_t(a)].name);
    }
    return map::FormatText(format, {map::JoinTextList(items, andWord)});
}

// type_creature_quest::getQuestDescription GOG 0x570690: "%d %s" of each stack (the singular name for 1), joined.
OptText CreatureQuestDescription(const map::Quest& q, const map::QuestTextContext& c, const std::string& format,
                                 const std::string& andWord) {
    std::vector<std::string> items;
    for (size_t k = 0; k < q.creatureTypes.size(); ++k) {
        if (k >= q.creatureCounts.size()) return std::nullopt;
        const int32_t count = q.creatureCounts[k];
        const OptText name = CreatureNameOf(c, q.creatureTypes[k], count == 1);
        if (!name) return std::nullopt;
        const OptText s = map::FormatText(map::kTextCountName, {count, *name});
        if (!s) return std::nullopt;
        items.push_back(*s);
    }
    return map::FormatText(format, {map::JoinTextList(items, andWord)});
}

// type_resource_quest::getQuestDescription GOG 0x5716e0: "%d %s" of each resource above 0, joined.
OptText ResourceQuestDescription(const map::Quest& q, const map::QuestTexts& t, const std::string& format,
                                 const std::string& andWord) {
    std::vector<std::string> items;
    for (int k = 0; k < game::kResourceCount; ++k) {
        const int32_t v = q.resources[size_t(k)];
        if (v <= 0) continue;
        const OptText s = ResourceRequirement(v, t.resources[size_t(k)]);
        if (!s) return std::nullopt;
        items.push_back(*s);
    }
    return map::FormatText(format, {map::JoinTextList(items, andWord)});
}

// type_be_hero_quest::getQuestDescription GOG 0x572160: the hero to be.
OptText BeHeroQuestDescription(const map::Quest& q, const map::QuestTextContext& c, const std::string& format) {
    const int32_t i = int32_t(q.value);
    if (!c.heroes || i < 0 || size_t(i) >= c.heroes->size()) return std::nullopt;
    const OptText name = HeroNameOf((*c.heroes)[size_t(i)]);
    if (!name) return std::nullopt;
    return map::FormatText(format, {*name});
}

// type_belong_to_player_quest::getQuestDescription GOG 0x572670: the player's colour, tolower of every byte ("C"
// locale).
OptText BelongToPlayerQuestDescription(const map::Quest& q, const map::QuestTexts& t, const std::string& format) {
    const int32_t p = int32_t(q.value);
    if (p < 0 || p >= kPlayerCount) return std::nullopt;
    std::string color = t.playerColors[size_t(p)];
    for (char& ch : color)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch + 0x20);
    return map::FormatText(format, {color});
}

}  // namespace

std::optional<std::string> QuestDescription(const map::Quest& q, const map::QuestTextContext& c) {
    if (!c.texts || !c.texts->seerHut || q.type < kQuestExperience || q.type > kQuestBelongToPlayer) return std::nullopt;
    const map::QuestTexts& t = *c.texts;
    const game::SeerHutColumn* col = t.seerHut->Column(q.seerHut != 0, q.textVariant);  // outside 0..2: unchecked
    if (!col) return std::nullopt;
    const game::SeerHutColumn& column = *col;
    const std::string& format = column[size_t(5 * q.type + 3)];
    if (t.general.size() <= size_t(kAndLine)) return std::nullopt;
    const std::string& andWord = t.general[kAndLine];
    switch (q.type) {
    case kQuestExperience: return ExperienceQuestDescription(q, format);
    case kQuestPrimarySkills: return SkillQuestDescription(q, t, format, andWord);
    case kQuestDefeatHero: return DefeatHeroQuestDescription(q, c, format);
    case kQuestDefeatMonster: return MonsterQuestDescription(q, c, format);
    case kQuestArtifacts: return ArtifactQuestDescription(q, c, format, andWord);
    case kQuestCreatures: return CreatureQuestDescription(q, c, format, andWord);
    case kQuestResources: return ResourceQuestDescription(q, t, format, andWord);
    case kQuestBeHero: return BeHeroQuestDescription(q, c, format);
    case kQuestBelongToPlayer: return BelongToPlayerQuestDescription(q, t, format);
    }
    return std::nullopt;
}

std::optional<std::string> SeerName(const map::SeerHut& hut, const std::vector<std::string>& names) {
    const int i = int8_t(hut.name);
    if (i < 0 || size_t(i) >= names.size()) return std::nullopt;
    return names[size_t(i)];
}

}  // namespace h3::ui::advmap
