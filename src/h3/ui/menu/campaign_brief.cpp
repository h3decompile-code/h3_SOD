#include "h3/ui/menu/campaign_brief.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/campaign/campaign_start.h"
#include "h3/campaign/gz_inflate_buf.h"
#include "h3/game/texts.h"
#include "h3/map/game_setup.h"
#include "h3/map/h3m_random.h"
#include "h3/mod/options.h"
#include "h3/ui/layout.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
// genrltxt.txt lines.
constexpr int kTextFileOpenError = 11, kTextCampaignDescription = 39, kTextChooseBonus = 72, kTextAllies = 391,
              kTextEnemies = 392, kTextDifficultyLevel = 441, kTextScenarioDescription = 497, kTextUnnamed = 509,
              kTextOldMapFormat = 431, kTextStartWithItem = 716, kTextStartWithScroll = 717,
              kTextStartWithQuantity = 718, kTextStartWithSkill = 719, kTextStartWithMapHeroes = 720,
              kTextStartWithRandomHero = 721, kTextWoodAndOre = 722, kTextRareResources = 723,
              kTextCampaignParseError = 724, kTextListAnd = 142;
// Help.txt blocks: g_singleSelectionHelp (2), g_campaignBriefHelp (11).
constexpr int kHelpSingleSelection = 2, kHelpCampaignBrief = 11;
constexpr int kColorPrimaryHighlight = 2, kColorWhite = 4, kColorHeading = 8;
constexpr uint32_t kZWidth = 800, kZHeight = 600;

CampaignBrief* g_campaignBrief = nullptr;
const RegisterWindowGlobal kRegister_g_campaignBrief(&g_campaignBrief);

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
// widget::setVisible: the drawn flag alone.
void SetVisible(Widget* w, bool on) { w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kStDrawn); }

std::string Format(const char* format, const char* a) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, format ? format : "", a ? a : "");
    return buf;
}
std::string FormatCount(const char* format, int n, const char* a) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, format ? format : "", n, a ? a : "");
    return buf;
}
std::string FormatTwo(const char* format, const char* a, const char* b) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, format ? format : "", a ? a : "", b ? b : "");
    return buf;
}

// formatString GOG 0x50c600: vsprintf into its static 512-byte buffer. nullopt: a text past the buffer (the original
// writes over the data after it). A null %s prints "(null)" as VC6's does.
std::optional<std::string> FormatString(const char* format, ...) {
    char buffer[4096];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(buffer, sizeof buffer, format ? format : "", args);
    va_end(args);
    if (n < 0 || n >= 512) return std::nullopt;
    return std::string(buffer, size_t(n));
}

const char* TextLine(const game::GameTexts& t, game::TextFileId id, int line) {
    const auto& v = t.File(id).lines;
    return line >= 0 && size_t(line) < v.size() && v[size_t(line)] ? v[size_t(line)] : "";
}

// bitmapBorder::zBufferDraw over Bitmap816::zBufferDraw: the picture's non-zero pixels write the widget's id.
void ZBufferDraw(const BitmapBorder& b, std::vector<uint16_t>& z, int id) {
    if (!b.image) return;
    const res::Pcx8& p = b.image->pcx;
    int sx = 0, sy = 0, sw = b.width, sh = b.height;
    int dx = b.x + b.parent->x, dy = b.y + b.parent->y;
    if (dx < 0) sx -= dx, sw += dx, dx = 0;
    if (dy < 0) sy -= dy, sh += dy, dy = 0;
    if (dx + sw > int(kZWidth)) sw = int(kZWidth) - dx;
    if (dy + sh > int(kZHeight)) sh = int(kZHeight) - dy;
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            const int px = sx + x, py = sy + y;
            if (px < 0 || py < 0 || px >= p.width || py >= p.height) continue;  // past the picture: refused below
            if (p.pixels[size_t(py) * size_t(p.width) + size_t(px)]) z[size_t(dy + y) * kZWidth + size_t(dx + x)] = uint16_t(id);
        }
}
}  // namespace

std::optional<const char*> RegionPicture(const std::vector<CampaignRegionTraits>& regions, size_t region, int64_t index) {
    constexpr int64_t kNameDword = 0, kColours = 8, kRecordDwords = kRegionConqueredDword + kColours;  // 0x6c bytes
    // The records lie one after another: a dword past this one is the next record's (floor division for negatives).
    const int64_t shift = index >= 0 ? index / kRecordDwords : -((-index + kRecordDwords - 1) / kRecordDwords);
    const int64_t at = int64_t(region) + shift;
    if (at < 0 || at >= int64_t(regions.size())) return std::nullopt;  // past the campaign map's table
    const CampaignRegionTraits& r = regions[size_t(at)];
    index -= shift * kRecordDwords;
    if (index == kNameDword) return r.name ? r.name->c_str() : nullptr;
    if (index < kRegionEnabledDword) return std::nullopt;  // the record's x and y: no string (the original faults)
    if (index < kRegionSelectedDword) return r.enabled[size_t(index - kRegionEnabledDword)].c_str();
    if (index < kRegionConqueredDword) return r.selected[size_t(index - kRegionSelectedDword)].c_str();
    return r.conquered[size_t(index - kRegionConqueredDword)].c_str();
}

void SetCampaignRegionNames(CampaignBriefTables& t, const std::array<std::vector<std::string>, kCampaignMapCount>& names) {
    for (size_t m = 0; m < t.maps.size(); ++m)
        for (size_t r = 0; r < t.maps[m].regions.size() && r < names[m].size(); ++r) t.maps[m].regions[r].name = names[m][r];
}

bool LoadCampaignBriefTables(const res::ExeImage& exe, const CampaignBriefExeData& d, CampaignBriefTables& out) {
    for (uint32_t m = 0; m < 21; ++m) {
        const uint32_t base = d.mapTraits + m * 0x10;
        if (!exe.At(base, 0x10)) return false;
        CampaignMapTraits& t = out.maps[m];
        const uint32_t image = exe.U32(base + 4);
        t.image = image ? exe.CString(image) : std::string();
        const int32_t n = int32_t(exe.U32(base + 8));
        const uint32_t regions = exe.U32(base + 0xc);
        t.regions.clear();
        for (int32_t r = 0; r < n && regions; ++r) {
            const uint32_t rv = regions + uint32_t(r) * 0x6c;
            if (!exe.At(rv, 0x6c)) return false;
            CampaignRegionTraits rt;
            const uint32_t nameAt = exe.U32(rv);
            if (nameAt) rt.name = exe.CString(nameAt);
            rt.x = int32_t(exe.U32(rv + 4));
            rt.y = int32_t(exe.U32(rv + 8));
            for (uint32_t c = 0; c < 8; ++c) {
                const auto name = [&](uint32_t off) {
                    const uint32_t s = exe.U32(rv + off + 4 * c);
                    return s ? exe.CString(s) : std::string();
                };
                rt.enabled[c] = name(0xc);
                rt.selected[c] = name(0x2c);
                rt.conquered[c] = name(0x4c);
            }
            t.regions.push_back(rt);
        }
    }
    for (uint32_t town = 0; town < game::kTownTypeCount; ++town)
        for (uint32_t b = 0; b < 44; ++b) {
            const uint32_t s = exe.U32(d.buildingIcons + (town * 44 + b) * 4);
            out.buildingIcons[town][b] = s ? exe.CString(s) : std::string();
        }
    for (uint32_t h = 0; h < 163; ++h) {
        const uint32_t rec = d.heroTraits + h * 0x5c;
        if (!exe.At(rec, 0x5c)) return false;
        const uint32_t portrait = exe.U32(rec + 0x34), name = exe.U32(rec + 0x40);
        out.heroLargePortraits[h] = portrait ? exe.CString(portrait) : std::string();
        out.heroNames[h] = name ? exe.CString(name) : std::string();
        out.heroNameSet[h] = name != 0;
    }
    return true;
}

// getCampaignName GOG 0x45bc10: the campaign file (SCampaign::getCampaignFileName GOG 0x45a3e0) loaded, its name
// (CampaignHeaderStruct::getCampaignName GOG 0x45a520).
std::optional<std::string> CampaignName(CampaignBriefHost& host, const campaign::CampaignConstants& constants,
                                        const std::string& file, const char* unnamedText, const char* oldFormatText) {
    const std::vector<uint8_t> bytes = host.CampaignFile(file);
    if (bytes.empty()) return std::nullopt;
    campaign::LoadContext ctx;
    ctx.constants = &constants;
    ctx.unnamedText = unnamedText ? unnamedText : "";
    ctx.header.oldFormatText = oldFormatText ? oldFormatText : "";
    // The map headers are read into a local: the read header keeps the file's byte. not ported: the original then
    // validates g_game's header (GF-IO-15); this caller holds no game.
    ctx.header.readsGameHeader = false;
    // covers: TCampaignBrief::CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0 via LoadCampaign -> Campaign
    const std::optional<campaign::Campaign> c = campaign::LoadCampaign(bytes, ctx);
    if (!c || c->fileError != campaign::kFileOk) return std::nullopt;
    return c->name;
}

// CampaignHeaderStruct::loadScenario GOG 0x488810 (the file is loaded already) -> ScenarioStruct::loadMapHeader
// GOG 0x487d30 (which): an inflater at the scenario's offset, NewSMapHeader::read(file, which). loadMapHeader and the
// read give no result and every caller goes on (GF-CAMP-11): a header that fails to read stays as far as it was read
// (the name and description cleared first; the rest the caller's header held). false only where the original does
// not return normally (the inflater's TDataError - a seek past the file's end throws it, GOG 0x4d61db - or endless
// loop, the header's unsafe reads): not reproduced.
bool CampaignBrief::ReadScenarioHeader(int which, map::MapHeader& h) const {
    // Inlined here: CampaignHeaderStruct::load GOG 0x488880 - the stream is set (the brief's constructor loaded the
    // file into `file`; a failed load leaves the brief), so load() returns true at once.
    const campaign::Scenario& s = campaign->scenarios[size_t(which)];
    if (s.offset < 0 || size_t(s.offset) > file.size()) return false;  // a seek past the end: TDataError
    campaign::GzInflateBuf m(file.data() + s.offset, file.size() - size_t(s.offset));
    // Inlined here: TGzInflateBuf::~TGzInflateBuf GOG 0x4d6820 (m's scope end)
    LobbyWorld& lw = *world.lobby;
    map::NewMapGame& g = lw.Game();
    map::HeaderReadContext hc;
    hc.campaignMapArg = which;
    hc.campaign = g.campaign;
    hc.bigCampaignIndex = g.bigCampaignIndex;
    hc.campaignMapIndex = g.campaignMapIndex;
    hc.isDead = g.isDead;
    hc.contextFeatures = uint8_t(lw.lobby->videoGameState == 0 ? 1 : lw.lobby->videoGameState == 1 ? 3
                                 : lw.lobby->videoGameState == 2 ? 5 : 15);
    hc.oldFormatText = lw.Screens().General(kTextOldMapFormat);
    hc.readsGameHeader = &h == &g.map.header;
    hc.gameHeader = &g.map.header;
    const int r = map::ReadMapHeader(m, h, hc);
    return r != map::kHeaderRefused && r != map::kHeaderRefusedUnsafe && !m.Refused();
}

namespace {

// --- The bonuses' icons (TCampaign*Bonus::usesBitmapIcon / getIconResourceName / getIconIndex) ---------------------

// TCampaignResourceBonus::usesBitmapIcon GOG 0x484d50: false. /OPT:ICF folds every bonus's `return false` onto this
// body (all but the building bonus).
bool BonusUsesBitmapIconFalse() { return false; }
// TCampaignBuildingBonus::usesBitmapIcon GOG 0x484620: true (a PCX).
bool BuildingBonusUsesBitmapIcon() { return true; }

// TCampaignSpellBonus::getIconResourceName GOG 0x484090 (the scroll's class derives from the spell's: the same icon);
// the frame is the spell.
const char* SpellBonusIconName() { return "SpellBon.def"; }
// TCampaignCreatureBonus::getIconResourceName GOG 0x484550.
const char* CreatureBonusIconName() { return "twcrport.def"; }
// TCampaignCreatureBonus::getIconIndex GOG 0x484560: creature + 2.
int CreatureBonusIconIndex(const campaign::Bonus& b) { return b.value + 2; }
// TCampaignBuildingBonus::getIconResourceName GOG 0x484630: g_campaignBuildingIconNames[town][building]. nullptr:
// past the 9 x 44 table (not reproduced).
constexpr int kCampaignBuildings = 44;
const char* BuildingBonusIconName(const campaign::Bonus& b, const CampaignBriefTables& t) {
    if (b.town < 0 || b.town >= game::kTownTypeCount || b.value < 0 || b.value >= kCampaignBuildings) return nullptr;
    // SoD_SP loaded (its writes into the table 0x6755b8 at start-up): the Rampart's dwarf dwelling's upgrade horde and
    // the Tower's building whose pictures the original misses, and the Castle's archers' two dwellings.
    if (mod::SodSpLoaded()) {
        // The entries' places in the table, in bytes.
        constexpr int kRampartDwarves = 0x108, kTowerCastle = 0x1b4, kCastleArchers = 0x7c, kCastleArchersUp = 0x98;
        switch ((b.town * kCampaignBuildings + b.value) * int(sizeof(uint32_t))) {
        case kRampartDwarves: return "BoRDwf1T.pcx";
        case kTowerCastle: return "BoTCastW.pcx";
        case kCastleArchers: return "BoCsCrs1.pcx";
        case kCastleArchersUp: return "BoCsCrs2.pcx";
        default: break;
        }
    }
    return t.buildingIcons[size_t(b.town)][size_t(b.value)].c_str();
}
// TCampaignArtifactBonus::getIconResourceName GOG 0x484810 (the frame is the artifact).
const char* ArtifactBonusIconName() { return "ArtifBon.def"; }
// TCampaignPrimarySkillBonus::getIconResourceName GOG 0x4848e0.
const char* PrimarySkillBonusIconName() { return "PSkilBon.def"; }
// TCampaignPrimarySkillBonus::getIconIndex GOG 0x4848f0: the largest delta (the first of equals; none above 0: 0).
int PrimarySkillBonusIconIndex(const campaign::Bonus& b) {
    int best = 0, bestValue = 0;
    for (int k = 0; k < 4; ++k)
        if (b.skills[size_t(k)] > bestValue) bestValue = b.skills[size_t(k)], best = k;
    return best;
}
// TCampaignSecondarySkillBonus::getIconResourceName GOG 0x484c30.
const char* SecondarySkillBonusIconName() { return "SSkilBon.def"; }
// TCampaignSecondarySkillBonus::getIconIndex GOG 0x484c40: skill * 3 + level - 1.
int SecondarySkillBonusIconIndex(const campaign::Bonus& b) { return b.value * 3 + b.amount - 1; }
// TCampaignResourceBonus::getIconResourceName GOG 0x484d60.
const char* ResourceBonusIconName() { return "BoRes.def"; }
// TCampaignResourceBonus::getIconIndex GOG 0x484d70: a negative resource is 7 for wood and ore (-3), else 8.
int ResourceBonusIconIndex(const campaign::Bonus& b) { return b.value < 0 ? (b.value != -3) + 7 : b.value; }

// One bonus's icon: TCampaignStartBonusOption::getIconIndex GOG 0x485410 (and getIconResourceName / usesBitmapIcon)
// call the bonus's.
std::optional<StartChoiceIcon> BonusIcon(const campaign::Bonus& b, const CampaignBriefTables& t) {
    StartChoiceIcon icon;
    icon.bitmap = b.type == campaign::kBonusBuilding ? BuildingBonusUsesBitmapIcon() : BonusUsesBitmapIconFalse();
    switch (b.type) {
    case campaign::kBonusSpell:
    case campaign::kBonusSpellScroll:
        icon.name = SpellBonusIconName();
        icon.frame = b.value;
        break;
    case campaign::kBonusCreature:
        icon.name = CreatureBonusIconName();
        icon.frame = CreatureBonusIconIndex(b);
        break;
    case campaign::kBonusBuilding: {
        const char* name = BuildingBonusIconName(b, t);
        if (!name) return std::nullopt;
        icon.name = name;
        break;
    }
    case campaign::kBonusArtifact:
        icon.name = ArtifactBonusIconName();
        icon.frame = b.value;
        break;
    case campaign::kBonusPrimarySkill:
        icon.name = PrimarySkillBonusIconName();
        icon.frame = PrimarySkillBonusIconIndex(b);
        break;
    case campaign::kBonusSecondarySkill:
        icon.name = SecondarySkillBonusIconName();
        icon.frame = SecondarySkillBonusIconIndex(b);
        break;
    case campaign::kBonusResource:
        icon.name = ResourceBonusIconName();
        icon.frame = ResourceBonusIconIndex(b);
        break;
    default: return std::nullopt;
    }
    return icon;
}

// TCampaignStartCrossoverOption::usesBitmapIcon GOG 0x485a30 (/OPT:ICF folds the starting-hero option's onto it): true.
bool CrossoverOptionUsesBitmapIcon() { return true; }

// TCampaignStartCrossoverOption::getIconResourceName GOG 0x4854c0: the large portrait of the first hero in the
// choice's crossover pool, "hpl000kn.pcx" for an empty pool. nullopt: a choice, scenario, pool or portrait outside
// its array.
std::optional<std::string> CrossoverOptionIconName(const campaign::StartOption& o, int which,
                                                   const campaign::CampaignState& cs, const CampaignBriefTables& t) {
    if (which < 0 || size_t(which) >= o.crossovers.size()) return std::nullopt;
    const int scen = o.crossovers[size_t(which)].second;
    if (scen < 0 || size_t(scen) >= cs.results.size()) return std::nullopt;
    const int pool = cs.results[size_t(scen)].index;
    if (pool < 0 || size_t(pool) >= cs.heroPools.size()) return std::nullopt;  // getCrossoverHeroes past the pools
    const auto& heroes = cs.heroPools[size_t(pool)];
    if (heroes.empty()) return std::string("hpl000kn.pcx");
    const int portrait = heroes[0][0x34];
    if (portrait >= 163) return std::nullopt;
    return t.heroLargePortraits[size_t(portrait)];
}

// TCampaignStartHeroOption::getIconResourceName GOG 0x485a60: "CBONN1A3.pcx" for a random hero (-1), else the hero's
// large portrait. nullopt: a choice or hero outside its array.
std::optional<std::string> HeroOptionIconName(const campaign::StartOption& o, int which, const CampaignBriefTables& t) {
    if (which < 0 || size_t(which) >= o.heroes.size()) return std::nullopt;
    const int hero = o.heroes[size_t(which)].second;
    if (hero == -1) return std::string("CBONN1A3.pcx");
    if (hero < 0 || hero >= 163) return std::nullopt;
    return t.heroLargePortraits[size_t(hero)];
}

// --- The bonuses' texts (TCampaign*Bonus::getText) ------------------------------------------------------------------

}  // namespace

namespace {

struct BonusTextContext {
    const game::GameDatabase& db;
    const game::GameTexts& texts;
    screens::ScreenWorld& sw;
    const char* General(int line) const { return sw.General(line); }
};

// TCampaignSpellBonus::getText GOG 0x484230: "start with" (716) and the spell's name. The h3c's u8 spell is not
// checked: past the 81 rows the name pointer is the exe's static data (QR1-T2, game::SpellNameAt): a 0 prints
// "(null)", a static string its text. nullopt: any other dword (the original faults).
std::optional<std::string> SpellBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    const game::PortraitRef name = game::SpellNameAt(c.db, b.value);
    if (name.kind == game::PortraitKind::Fault) return std::nullopt;
    return FormatString(c.General(kTextStartWithItem),
                        name.kind == game::PortraitKind::Null ? nullptr : name.name.c_str());
}

// TCampaignSpellScrollBonus::getText GOG 0x484280: the scroll's line (717) and the spell's name.
std::optional<std::string> SpellScrollBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    if (b.value < 0 || size_t(b.value) >= c.db.spells.size()) return std::nullopt;
    return FormatString(c.General(kTextStartWithScroll), c.db.spells[size_t(b.value)].name.c_str());
}

// TCampaignCreatureBonus::getText GOG 0x484570: the count (718) with the singular name for one, the plural else; an
// empty name for a creature outside 0..150 (g_creatureTypeLast). nullopt: creature 150, the record past the 150
// creatures' table (its name pointer is whatever follows: unknown memory).
std::optional<std::string> CreatureBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    if (b.value == 150) return std::nullopt;
    const char* name = "";
    if (b.value >= 0 && size_t(b.value) < c.db.creatures.size())
        name = b.amount == 1 ? c.db.creatures[size_t(b.value)].nameSingular.c_str()
                             : c.db.creatures[size_t(b.value)].namePlural.c_str();
    return FormatString(c.General(kTextStartWithQuantity), b.amount, name);
}

// TCampaignBuildingBonus::getText GOG 0x4847a0: "start with" and getBuildingName(town, building).
std::optional<std::string> BuildingBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    return FormatString(c.General(kTextStartWithItem), screens::BuildingName(c.texts, b.town, b.value));
}

// TCampaignArtifactBonus::getText GOG 0x484820: "start with" and the artifact's name.
std::optional<std::string> ArtifactBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    if (b.value < 0 || size_t(b.value) >= c.db.artifacts.size()) return std::nullopt;
    return FormatString(c.General(kTextStartWithItem), c.db.artifacts[size_t(b.value)].name.c_str());
}

// TCampaignPrimarySkillBonus::getText GOG 0x484910: "+N name" for each positive delta, joined by ", " and " and "
// (142) before the last, inside "start with".
std::optional<std::string> PrimarySkillBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    std::string list;
    int remaining = 0;
    for (int k = 0; k < 4; ++k) remaining += b.skills[size_t(k)] > 0;
    for (int k = 0; k < 4; ++k) {
        if (b.skills[size_t(k)] <= 0) continue;
        const std::optional<std::string> item =
            FormatString("+%d %s", int(b.skills[size_t(k)]), TextLine(c.texts, game::TextFileId::PrimaryStatNames, k));
        if (!item) return std::nullopt;
        list += *item;
        --remaining;
        if (remaining == 1)
            list += c.General(kTextListAnd);
        else if (remaining > 0)
            list += ", ";
    }
    return FormatString(c.General(kTextStartWithItem), list.c_str());
}

// TCampaignSecondarySkillBonus::getText GOG 0x484c50: the level's name (g_secondarySkillLevels[level - 1], 0x6a7570:
// skilllev.txt's first three lines) and the skill's (719). The h3c's u8 level and skill are not checked (QR1-T2):
// both reach neighbouring .bss pointers set once at the start (SkillLevelNameCell, SkillNameCell). nullopt: a cell
// of unknown content.
std::optional<std::string> SecondarySkillBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    const std::optional<const char*> level = SkillLevelNameCell(c.texts, b.amount);
    const std::optional<const char*> skill = SkillNameCell(c.db, b.value);
    if (!level || !skill) return std::nullopt;
    return FormatString(c.General(kTextStartWithSkill), *level, *skill);
}

// TCampaignResourceBonus::getText GOG 0x484d90: the amount (718) of a resource, of wood and ore (722) or of the rare
// ones (723); -1 leaves the name null. nullopt: another value.
std::optional<std::string> ResourceBonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    const char* name = nullptr;
    if (b.value >= 0 && b.value <= 6)
        name = TextLine(c.texts, game::TextFileId::ResourceNames, b.value);
    else if (b.value == -3)
        name = c.General(kTextWoodAndOre);
    else if (b.value == -2)
        name = c.General(kTextRareResources);
    else if (b.value != -1)
        return std::nullopt;  // the switch has no case: the name stays null
    return FormatString(c.General(kTextStartWithQuantity), b.amount, name);
}

// The bonus's getText (a virtual call of TCampaignStartBonusOption::getText).
std::optional<std::string> BonusText(const campaign::Bonus& b, const BonusTextContext& c) {
    switch (b.type) {
    case campaign::kBonusSpell: return SpellBonusText(b, c);
    case campaign::kBonusSpellScroll: return SpellScrollBonusText(b, c);
    case campaign::kBonusCreature: return CreatureBonusText(b, c);
    case campaign::kBonusBuilding: return BuildingBonusText(b, c);
    case campaign::kBonusArtifact: return ArtifactBonusText(b, c);
    case campaign::kBonusPrimarySkill: return PrimarySkillBonusText(b, c);
    case campaign::kBonusSecondarySkill: return SecondarySkillBonusText(b, c);
    case campaign::kBonusResource: return ResourceBonusText(b, c);
    default: return std::nullopt;
    }
}

}  // namespace

// TCampaignStartBonusOption::usesBitmapIcon GOG 0x485430 / getIconResourceName GOG 0x485450: the chosen bonus's
// (m_bonuses[which]); the crossover and hero options' own; for one choice.
std::optional<StartChoiceIcon> CampaignBrief::ChoiceIcon(int which) const {
    const campaign::Scenario& sc = campaign->scenarios[size_t(selectedScenario)];
    const campaign::StartOption& o = sc.options;
    const CampaignBriefTables& t = *world.tables;
    switch (o.type) {
    case 1:
        if (which < 0 || size_t(which) >= o.bonuses.size()) return std::nullopt;
        return BonusIcon(o.bonuses[size_t(which)], t);
    case 2: {
        const std::optional<std::string> name = CrossoverOptionIconName(o, which, *world.campaign, t);
        if (!name) return std::nullopt;
        StartChoiceIcon icon;
        icon.bitmap = CrossoverOptionUsesBitmapIcon();
        icon.name = *name;
        return icon;
    }
    case 3: {
        const std::optional<std::string> name = HeroOptionIconName(o, which, t);
        if (!name) return std::nullopt;
        StartChoiceIcon icon;
        icon.bitmap = CrossoverOptionUsesBitmapIcon();  // the hero option's slot is the folded body
        icon.name = *name;
        return icon;
    }
    default: return std::nullopt;
    }
}

// CampaignHeaderStruct::startMusic GOG 0x488ee0: the campaign's music, looped (not ported: soundManager::startMP3
// GOG 0x59acb0 of g_campaignMusicTraits[music] - sound is not cloned, the host plays it).
void StartCampaignMusic(CampaignBriefHost& host, const campaign::Campaign& c) { host.StartCampaignMusic(c.music); }

std::optional<StartChoiceIcon> CampaignBonusIcon(const campaign::Bonus& b, const CampaignBriefTables& t) {
    return BonusIcon(b, t);
}

std::optional<std::string> CampaignBonusText(const campaign::Bonus& b, screens::ScreenWorld& sw) {
    return BonusText(b, BonusTextContext{*sw.db, sw.db->texts, sw});
}

std::optional<std::string> CampaignHeroOptionIcon(const campaign::StartOption& o, int which,
                                                  const CampaignBriefTables& t) {
    return HeroOptionIconName(o, which, t);
}

// TCampaignStartHeroOption::getText GOG 0x485a90: a random hero (-1): 721, else "start with" and the hero's name.
std::optional<std::string> CampaignHeroOptionText(const campaign::StartOption& o, int which, screens::ScreenWorld& sw,
                                                  const CampaignBriefTables& t) {
    if (which < 0 || size_t(which) >= o.heroes.size()) return std::nullopt;
    const int hero = o.heroes[size_t(which)].second;
    if (hero == -1) return std::string(sw.General(kTextStartWithRandomHero));  // the text copied
    if (hero < 0 || hero >= 163) return std::nullopt;
    // akHeroTraits[hero].m_defaultName: hotraits.txt's name for the 156 heroes (set at start-up), the exe's own
    // pointer for the campaign heroes past them (null: sprintf prints "(null)").
    const char* name = size_t(hero) < sw.db->heroes.size()
                           ? sw.db->heroes[size_t(hero)].name.c_str()
                           : t.heroNameSet[size_t(hero)] ? t.heroNames[size_t(hero)].c_str() : nullptr;
    return FormatString(sw.General(kTextStartWithItem), name);
}

// TCampaignStartCrossoverOption::getText GOG 0x485530: "start with the heroes of" (720) and the name of the map the
// pool comes from: the last completed scenario sharing the choice's crossover slot
// (SCampaign::findLatestCrossoverScenario), its header read again from the campaign file (loadScenario). nullopt: a
// choice or scenario outside its array, no such scenario (scenarios[-1]) or a header that does not read.
std::optional<std::string> CampaignBrief::CrossoverOptionText(int which) const {
    const campaign::StartOption& o = campaign->scenarios[size_t(selectedScenario)].options;
    if (which < 0 || size_t(which) >= o.crossovers.size()) return std::nullopt;
    const int scen = o.crossovers[size_t(which)].second;
    const campaign::CampaignState& cs = *world.campaign;
    if (scen < 0 || size_t(scen) >= cs.results.size()) return std::nullopt;
    const int slot = cs.results[size_t(scen)].index;
    // SCampaign::findLatestCrossoverScenario(slot).
    int source = -1;
    for (size_t k = 0; k < cs.results.size(); ++k)
        if (cs.results[k].completed && cs.results[k].index == slot &&
            (source < 0 || cs.results[k].completeOrder >= cs.results[size_t(source)].completeOrder))
            source = int(k);
    if (source < 0 || size_t(source) >= campaign->scenarios.size()) return std::nullopt;  // scenarios[-1]
    map::MapHeader h;  // Inlined here: CMapHeaderData::CMapHeaderData GOG 0x45a990 (the header's members)
    // loadScenario reads the file again; Inlined here: CampaignHeaderStruct::load GOG 0x488880 (the briefing's loaded
    // campaign and its bytes stand for it), then the scenario's map header.
    if (!ReadScenarioHeader(source, h)) return std::nullopt;
    return FormatString(world.lobby->Screens().General(kTextStartWithMapHeroes), h.name.c_str());
}

// The start option's getText (ScenarioStruct::getBonusText GOG 0x458fe0): TCampaignStartBonusOption::getText GOG 0x485470 (the
// chosen bonus's getText), the crossover option's and the hero option's.
std::optional<std::string> CampaignBrief::ChoiceText(int which) const {
    const campaign::Scenario& sc = campaign->scenarios[size_t(selectedScenario)];
    const campaign::StartOption& o = sc.options;
    screens::ScreenWorld& sw = world.lobby->Screens();
    const BonusTextContext c{*sw.db, sw.db->texts, sw};
    switch (o.type) {
    case 1:
        if (which < 0 || size_t(which) >= o.bonuses.size()) return std::nullopt;
        return BonusText(o.bonuses[size_t(which)], c);
    case 2: return CrossoverOptionText(which);
    case 3: return CampaignHeroOptionText(o, which, sw, *world.tables);
    default: return std::nullopt;
    }
}

// TCampaignBrief::TCampaignBrief GOG 0x4590c0 (newCampaign, viewFromGame). Inlined here: the by-value accessors
// SCampaign::getCampaignFileName GOG 0x45a3e0 (the campaign's file), CampaignHeaderStruct::getCampaignName GOG
// 0x45a520 and getCampaignDescription GOG 0x45a660 (the loaded campaign's name and description).
CampaignBrief::CampaignBrief(CampaignBriefWorld& w, bool newCampaign, bool fromGame)
    : Window(*w.lobby->menu->screens->ui, 0, 0, 800, 600, 0), world(w), viewFromGame(fromGame) {
    (void)newCampaign;
    g_campaignBrief = this;
    hdLook = kHdMenu;
    // HD's handler draws the original constructor's picture into a bitmap of its own (HD_SOD 0x010ca1e0): the screen
    // keeps what was there until the window opens at its new place.
    const bool hdPlace = ui.HdPictureAnySize("campbrf.pcx", kHdSide.name) == std::string(kHdSide.name);
    // Over the adventure map the canvas is the whole screen: the drawing below would choose the centred one and point the
    // replaced bitmap at the real screen again. It is chosen before the swap and left after it.
    std::optional<WindowManager::CanvasScope> ownCanvas;
    std::unique_ptr<Bitmap16> shown;
    if (hdPlace) {
        ownCanvas.emplace(ui.wm, OwnCanvas());
        shown = std::move(ui.wm->screen);
        ui.wm->screen = std::make_unique<Bitmap16>(width, height);
    }
    LobbyWorld& lw = *w.lobby;
    screens::ScreenWorld& sw = lw.Screens();
    map::NewMapGame& g = lw.Game();
    LobbyGame& l = *lw.lobby;
    campaign::CampaignState& cs = *w.campaign;
    const auto general = [&](int line) { return sw.General(line); };
    w.host->FlushSprites();
    if (viewFromGame) {
        // g_saveHeader = new game; backupGameHeaders(g_saveHeader, g_game) (g_saveCurPlayer = g_netLocalGamePos).
        // Inlined here: game::game GOG 0x4cdf20 (g_saveHeader: GameBackup, holding only what backupGameHeaders copies).
        gameBackup = std::make_unique<GameBackup>();
        // Inlined here: backupGameHeaders GOG 0x577530 (g_saveHeader, g_game)
        gameBackup->header = g.map.header;
        gameBackup->setup = l.setup;
        gameBackup->players = g.players;
        gameBackup->playerDisabled = l.playerDisabled;
        gameBackup->netLocalGamePos = l.netLocalGamePos;
        selectedScenario = cs.currentMap;
    } else {
        // playerData::init for each player (map::InitPlayerData, as the lobby's: every hero and town slot -1, the
        // death countdown -1, ...; clearNetInfo's default name; the local flag cleared).
        for (int i = 0; i < 8; ++i) {
            map::InitPlayerData(g.players[size_t(i)], g.playerTowns[size_t(i)], general(469), &g.visits.players[size_t(i)],
                                lw.playerRecords[size_t(i)]);
            sw.playerIsLocal[size_t(i)] = 0;
        }
        cs.briefingChoice = -1;
    }
    zBuffer.assign(size_t(width) * size_t(height), 0);
    widgets.reserve(80);

    const std::string fileName = cs.fileName;
    file = w.host->CampaignFile(fileName);
    campaign::LoadContext ctx;
    ctx.constants = w.constants;
    ctx.unnamedText = general(kTextUnnamed);
    ctx.header.oldFormatText = general(kTextOldMapFormat);
    {
        // The campaign's map headers are read into a local; the game's header is validated with the game's state.
        ctx.header.campaign = g.campaign;
        ctx.header.bigCampaignIndex = g.bigCampaignIndex;
        ctx.header.campaignMapIndex = g.campaignMapIndex;
        ctx.header.isDead = g.isDead;
        ctx.header.readsGameHeader = false;
        ctx.header.gameHeader = &g.map.header;
    }
    std::optional<campaign::Campaign> loaded;
    if (!file.empty()) {
        // covers: TCampaignBrief::CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0 via LoadCampaign -> Campaign
        loaded = campaign::LoadCampaign(file, ctx);
        if (!loaded) {
            sw.Refuse(__LINE__);  // the campaign's file is not reproduced
            return;
        }
    }
    const int error = file.empty() ? campaign::kFileOpenFailed : loaded->fileError;
    if (error != campaign::kFileOk) {
        screens::NormalDialogArgs a;
        char text[1024];
        // Inlined here: formatString GOG 0x50c600 (snprintf of the open or parse error format with the file name).
        std::snprintf(text, sizeof text, general(error == campaign::kFileOpenFailed ? kTextFileOpenError : kTextCampaignParseError),
                      fileName.c_str());
        a.text = text;
        a.type = 1;
        sw.host->NormalDialog(a);
        return;
    }
    campaign = std::move(loaded);

    // The previews: each scenario with a map read and set up as initNewGame would (setupOrigData first); in the
    // in-game view every scenario shows the game's own header and setup.
    map::MapHeader mapHeader;
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (each preview's setup member, then assigned).
    for (int i = 0; viewFromGame && i < ScenarioCount(); ++i) {
        CampaignScenarioPreview preview;
        preview.header = g.map.header;
        preview.setup = l.setup;
        scenarios.push_back(std::move(preview));
    }
    for (int i = 0; !viewFromGame && i < ScenarioCount(); ++i) {
        CampaignScenarioPreview preview;
        const campaign::Scenario& s = campaign->scenarios[size_t(i)];
        l.setup[setup::kFileInitialized] = 0;
        if (s.HasMap()) {
            if (!ReadScenarioHeader(i, mapHeader)) {
                sw.Refuse(__LINE__);
                return;
            }
            map::OrigData d;
            map::SetupOrigData(g.map.scenario, g.heroes, d, general(12), *lw.heroTables, g.rng);
            map::ApplyOrigData(d, g);
            l.origData = d;
            if (!InitNewGame(lw, s.difficulty, i, &mapHeader)) return;
        }
        preview.header = g.map.header;
        preview.setup = l.setup;
        scenarios.push_back(std::move(preview));
    }
    const std::optional<std::vector<uint8_t>> available = campaign::AvailableScenarios(*campaign, cs);
    if (!available) {
        sw.Refuse(__LINE__);
        return;
    }
    for (size_t i = 0; i < scenarios.size() && i < available->size(); ++i) scenarios[i].available = (*available)[i] != 0;

    if (campaign->regionMap < 0 || campaign->regionMap >= 21) {
        sw.Refuse(__LINE__);
        return;
    }
    const CampaignMapTraits& traits = w.tables->maps[size_t(campaign->regionMap)];
    Own(std::make_unique<BitmapBorder16>(ui, 0, 0, 800, 600, kBackground, traits.image.c_str(), kPictureBorder));
    for (size_t r = 0; r < traits.regions.size(); ++r) {
        const CampaignRegionTraits& region = traits.regions[r];
        const campaign::Scenario& s = campaign->scenarios[r];
        if (!s.HasMap()) {
            scenarios[r].available = false;
            continue;
        }
        // The colour (ScenarioStruct +0x38, signed) indexes the record's picture arrays unchecked, and only where a
        // widget is made (asm 0x459840..0x459950): 8..15 read the next arrays of the same record, a conquered one the
        // next record's dwords (CV-F01).
        const int64_t color = s.regionColor;
        auto picture = [&](int64_t base) { return RegionPicture(traits.regions, r, base + color); };
        if (r < cs.results.size() && cs.results[r].completed) {
            const std::optional<const char*> conquered = picture(kRegionConqueredDword);
            if (!conquered) {
                sw.Refuse(__LINE__);  // a dword outside the record or one of its offsets
                return;
            }
            Own(std::make_unique<BitmapBorder>(ui, region.x, region.y, 20, 20, kConquered1 + int(r), *conquered, kPictureBorder));
            scenarios[r].available = false;
        } else if (r >= cs.results.size()) {
            sw.Refuse(__LINE__);  // m_mapScores read past the campaign's scores
            return;
        }
        if (scenarios[r].available) {
            const std::optional<const char*> enabled = picture(kRegionEnabledDword), selected = picture(kRegionSelectedDword);
            if (!enabled || !selected) {
                sw.Refuse(__LINE__);  // a dword outside the record or one of its offsets
                return;
            }
            Own(std::make_unique<BitmapBorder>(ui, region.x, region.y, 20, 20, kEnabled1 + int(r), *enabled, kPictureBorder));
            Own(std::make_unique<BitmapBorder>(ui, region.x, region.y, 20, 20, kSelected1 + int(r), *selected, kPictureBorder));
        }
    }
    constexpr int kSideX = 456, kSideY = 6, kSideW = 330, kSideH = 585;
    border = Own(std::make_unique<BitmapBorder>(ui, kSideX, kSideY, kSideW, kSideH, kBackground, "campbrf.pcx", kPictureBorder));
    if (viewFromGame) {
        Own(std::make_unique<Button>(ui, 476, 536, 146, 40, kRestart, "CBRESTB.DEF", 0, 1, false, 19, kButtonStyle));
        Own(std::make_unique<Button>(ui, 705, 214, 64, 30, kVideo, "CBVIDEB.DEF", 0, 1, false, 47, kButtonStyle));
    } else {
        Own(std::make_unique<Button>(ui, 476, 536, 146, 40, kBegin, "CBBEGIB.DEF", 0, 1, false, 28, kButtonStyle))->Enable(false);
    }
    Own(std::make_unique<Button>(ui, 624, 536, 146, 40, kCancel, "CBCANCB.DEF", 0, 1, false, 1, kButtonStyle));
    if (!campaign->name.empty())
        Own(std::make_unique<TextWidget>(ui, 481, 22, 246, 32, campaign->name.c_str(), "bigfont.fnt", kColorHeading, kCampaignName, 4, 0, kTextKind));
    Own(std::make_unique<TextWidget>(ui, 481, 63, 270, 108, general(kTextCampaignDescription), "smalfont.fnt",
                                     kColorPrimaryHighlight, kCampaignDescription, 0, 0, kTextKind));
    if (!campaign->description.empty())
        Own(std::make_unique<TextWidget>(ui, 481, 86, 277, 120, campaign->description.c_str(), "smalfont.fnt", kColorWhite,
                                         kCampaignDescription, 0, 0, kTextKind));
    // setupCurrentTerritory: the game's current map in the in-game view, else the first available scenario with its
    // setup into the game.
    for (int i = 0; !viewFromGame && i < ScenarioCount(); ++i)
        if (scenarios[size_t(i)].available) {
            selectedScenario = i;
            l.setup = scenarios[size_t(i)].setup;
            w.host->GameSetupChanged();
            break;
        }
    if (scenarios.empty() || selectedScenario < 0 || size_t(selectedScenario) >= scenarios.size()) {
        sw.Refuse(__LINE__);  // (the in-game view: the current map outside the campaign's scenarios)
        return;
    }
    const CampaignScenarioPreview& current = scenarios[size_t(selectedScenario)];
    Own(std::make_unique<TextWidget>(ui, 481, 213, viewFromGame ? 217 : 281, 32, current.header.name.c_str(), "bigfont.fnt",
                                     kColorHeading, kMapName, 4, 0, kTextKind));
    Own(std::make_unique<TextWidget>(ui, 481, 253, 270, 108, general(kTextScenarioDescription), "smalfont.fnt",
                                     kColorPrimaryHighlight, kCampaignDescription, 0, 0, kTextKind));
    scroller = Own(std::make_unique<TextScroller>(ui, current.header.description.c_str(), 481, 278, 277, 108, "smalfont.fnt",
                                                  kColorWhite, Slider::kBlue));
    Own(std::make_unique<IconWidget>(ui, 735, 26, 29, 23, kWhichMap, "scnrmpsz.def", 0, 0, false, 0, IconWidget::kPlain));
    char text[256];
    std::snprintf(text, sizeof text, "%s:", general(kTextAllies));
    const bool rus = mod::Current().russianPlaces;  // RUS 0x45a158, 0x45a236
    constexpr int kAlliesY = 404, kAlliesH = 23, kAlliesW = 44, kRusAlliesW = 60, kAlliesId = 100;
    constexpr uint32_t kAlliesAlign = 6;  // the right side, the middle of the height
    constexpr int kAllyFlagX = 526, kRusAllyFlagX = 543, kFlagY = 406, kFlagW = 15, kFlagH = 20;
    Own(std::make_unique<TextWidget>(ui, 480, kAlliesY, rus ? kRusAlliesW : kAlliesW, kAlliesH, text, "smalfont.fnt",
                                     kColorWhite, kAlliesId, kAlliesAlign, 0, kTextKind));
    std::snprintf(text, sizeof text, "%s:", general(kTextEnemies));
    Own(std::make_unique<TextWidget>(ui, 612, kAlliesY, 58, kAlliesH, text, "smalfont.fnt", kColorWhite, kAlliesId, kAlliesAlign, 0,
                                     kTextKind));
    for (int f = 0; f < 8; ++f) {
        Hide(Own(std::make_unique<IconWidget>(ui, (rus ? kRusAllyFlagX : kAllyFlagX) + f * kFlagW, kFlagY, kFlagW, kFlagH, kAllyFlag1 + f, "itgflags.def", 0, 0, false, 0,
                                              IconWidget::kPlain)));
        Hide(Own(std::make_unique<IconWidget>(ui, 673 + f * kFlagW, kFlagY, kFlagW, kFlagH, kEnemyFlag1 + f, "itgflags.def", 0, 0, false, 0,
                                              IconWidget::kPlain)));
    }
    AddBonusIcons();
    for (Widget* wd : widgets) AddWidget(wd, -1);

    oldVolume = w.host->MusicVolume();
    if (viewFromGame) w.host->SetMusicVolume(oldVolume / 2);
    StartCampaignMusic(*w.host, *campaign);
    if (viewFromGame)
        for (int i = 0; i < 3; ++i) SetVisible(bonusBorders[size_t(i)], i == cs.briefingChoice);
    for (int i = 0; i < ScenarioCount(); ++i) {
        if (!campaign->scenarios[size_t(i)].HasMap()) continue;
        if (cs.results[size_t(i)].completed) {
            auto* b = static_cast<BitmapBorder*>(GetWidget(kConquered1 + i));
            b->width = int16_t(b->RealWidth());
            b->height = int16_t(b->RealHeight());
            ZBufferDraw(*b, zBuffer, kConquered1 + i);
        }
        if (scenarios[size_t(i)].available) {
            Widget* sel = GetWidget(kSelected1 + i);
            sel->width = int16_t(sel->RealWidth());
            sel->height = int16_t(sel->RealHeight());
            Hide(sel);
            auto* b = static_cast<BitmapBorder*>(GetWidget(kEnabled1 + i));
            b->width = int16_t(b->RealWidth());
            b->height = int16_t(b->RealHeight());
            ZBufferDraw(*b, zBuffer, kEnabled1 + i);
        }
    }
    Select(selectedScenario);
    sw.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
    if (hdPlace) {
        ui.wm->screen = std::move(shown);
        ownCanvas.reset();
        TakeHdPlace();
    }
    ready = true;
    built = true;
    w.host->CampaignChanged();
}

// HD.UI.HiRezCore: the constructor's HiHook 0x458da0 (HD_SOD 0x01015820), after the original's: the window at
// HD.CampInfo, narrower, with a shadow and without the menus' frame (type 0x94); the campaign's map cut at the text's
// side; the border in four pictures.
void CampaignBrief::TakeHdPlace() {
    mod::NoteChange("HD.UI.HiRezCore: the campaign briefing");
    fullScreen = true;
    x = Layout().GuildX(), y = Layout().GuildY();
    width = kHdWidth, height = kHdHeight;
    hdLook = kHdShadow | kHdNoSave;
    widgets.front()->width = kHdMapWidth;
    border->SetImage(kHdSide.name);
    border->y = int16_t(kHdSide.y), border->width = int16_t(kHdSide.w), border->height = int16_t(kHdSide.h);
    for (const HdBand& b : kHdBands)
        AddWidget(Own(std::make_unique<BitmapBorder>(ui, b.x, b.y, b.w, b.h, kBackground, b.name, kPictureBorder)), -1);
}

// TCampaignBrief::~TCampaignBrief GOG 0x45afb0
CampaignBrief::~CampaignBrief() {
    if (gameBackup) {
        // The in-game view's end: the volume back, the terrain's music, the game's headers restored
        // (backupGameHeaders(g_game, g_saveHeader): g_netLocalGamePos = g_saveCurPlayer), the adventure screen redrawn.
        LobbyWorld& lw = *world.lobby;
        world.host->SetMusicVolume(oldVolume);
        // host: SwitchAmbientMusic — soundManager::switchAmbientMusic GOG 0x59a1e0 (the last terrain's music)
        world.host->SwitchAmbientMusic();
        // Inlined here: backupGameHeaders GOG 0x577530 (g_game, g_saveHeader)
        lw.Game().map.header = gameBackup->header;
        lw.lobby->setup = gameBackup->setup;
        lw.Game().players = gameBackup->players;
        lw.lobby->playerDisabled = gameBackup->playerDisabled;
        lw.lobby->netLocalGamePos = gameBackup->netLocalGamePos;
        gameBackup.reset();
        world.host->RedrawAdvScreen();
    }
    DeleteWidgets();
    g_campaignBrief = nullptr;
}

void CampaignBrief::DoModal(bool) {
    // A constructor that refused part-way (the window without its buttons) is not run: the caller sees the refusal.
    if (!campaign || !built) {
        ui.wm->dialogReturn = kCancel;
        return;
    }
    ui.wm->DoDialog(this, &CampaignBrief::BriefHandler, 0);
}

void CampaignBrief::Select(int which) {
    if (!scenarios[size_t(which)].available) return;
    LobbyWorld& lw = *world.lobby;
    map::NewMapGame& g = lw.Game();
    for (int i = 0; i < ScenarioCount(); ++i)
        if (scenarios[size_t(i)].available) Hide(GetWidget(kSelected1 + i));
    Show(GetWidget(kSelected1 + which));
    selectedScenario = which;
    const CampaignScenarioPreview& p = scenarios[size_t(which)];
    {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = kMapName;
        m.text = p.header.name.c_str();
        BroadcastMessage(m);
    }
    scroller->SetText(p.header.description.c_str());
    if (!viewFromGame) {
        lw.lobby->setup = p.setup;
        g.map.header = p.header;
        world.host->GameSetupChanged();
    }
    Message m;
    m.id = kMsgWidget;
    m.codeY = kWhichMap;
    m.codeX = kCmdSetIconFrame;
    const int32_t size = p.header.Size();
    m.extra = size == 36 ? 0 : size == 72 ? 1 : size == 108 ? 2 : size == 144 ? 3 : 4;
    BroadcastMessage(m);
    if (!campaign::OptionCount(campaign->scenarios[size_t(which)].options))
        if (Widget* ok = GetWidget(kBegin)) ok->Enable(true);
    UpdateBonusIcons();
    UpdateDifficultyButtons();
    UpdateAllyEnemyFlags();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void CampaignBrief::UpdateAllyEnemyFlags() {
    const campaign::CampaignState& cs = *world.campaign;
    const std::optional<int32_t> player = campaign::OptionPlayer(campaign->scenarios[size_t(selectedScenario)].options, cs.briefingChoice);
    if (!player) {
        world.lobby->Screens().Refuse(__LINE__);  // getPlayer of a choice outside the option's list
        return;
    }
    world.playerSlot = *player;
    const map::MapHeader& h = world.lobby->Game().map.header;
    // game::onSameTeam (inlined): a negative player is on no team; otherwise m_teamInfo[p] is read unchecked (no
    // numTeams test: the reader writes teamInfo[i] = i for a map without teams). A bonus option's player byte (0..255)
    // past the 8 entries reads the header's later bytes; ours has them in `raw` except the C++ containers' regions
    // (the placeholder vector +0x20, each slot's hero vector +0x34), whose heap pointers we do not keep (GF-CAMP-10).
    const auto teamByte = [&](int p) -> std::optional<uint8_t> {
        const size_t off = hdr::kTeams + size_t(p);
        const bool container = (off >= 0x20 && off < 0x30) ||
                               (off >= map::kSlotOffset && off < map::kSlotOffset + 8 * map::kSlotSize &&
                                (off - map::kSlotOffset) % map::kSlotSize >= 0x34) ||
                               off >= 0x2c0;
        if (container) return std::nullopt;
        return h.U8(off);
    };
    const auto sameTeam = [&](int a, int b) {
        if (a < 0 || b < 0) return false;
        const std::optional<uint8_t> ta = teamByte(a), tb = teamByte(b);
        if (!ta || !tb) {
            world.lobby->Screens().Refuse(__LINE__);
            return a == b;
        }
        return *ta == *tb;
    };
    int enemy = 0, ally = 0;
    const SetupOptions& s = world.lobby->lobby->setup;
    for (int i = 0; i < 8; ++i) {
        Hide(GetWidget(i + kEnemyFlag1));
        Hide(GetWidget(i + kAllyFlag1));
        if (int8_t(s[setup::kPlayerPos + size_t(i)]) < 0) continue;
        if (sameTeam(i, world.playerSlot)) {
            Show(GetWidget(kAllyFlag1 + ally));
            GetWidget(kAllyFlag1 + ally)->SendMessage(kCmdSetIconFrame, i);
            ++ally;
        } else {
            Show(GetWidget(kEnemyFlag1 + enemy));
            GetWidget(kEnemyFlag1 + enemy)->SendMessage(kCmdSetIconFrame, i);
            ++enemy;
        }
    }
}

namespace {
// decreaseCampaignDifficulty GOG 0x457f70: the game's difficulty one lower (the buttons keep it in range).
int DecreaseHandler(Message& msg) {
    if (msg.codeX != kEvDeselect || (msg.qualifier & kModRight)) return 0;
    CampaignBrief* b = g_campaignBrief;
    SetupOptions& s = b->world.lobby->lobby->setup;
    s[setup::kDifficulty] = uint8_t(s[setup::kDifficulty] - 1);
    b->world.host->GameSetupChanged();
    b->UpdateDifficultyButtons();
    b->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}
// increaseCampaignDifficulty GOG 0x457fc0: one higher.
int IncreaseHandler(Message& msg) {
    if (msg.codeX != kEvDeselect || (msg.qualifier & kModRight)) return 0;
    CampaignBrief* b = g_campaignBrief;
    SetupOptions& s = b->world.lobby->lobby->setup;
    s[setup::kDifficulty] = uint8_t(s[setup::kDifficulty] + 1);
    b->world.host->GameSetupChanged();
    b->UpdateDifficultyButtons();
    b->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}
}  // namespace

void CampaignBrief::AddBonusIcons() {
    screens::ScreenWorld& sw = world.lobby->Screens();
    Own(std::make_unique<TextWidget>(ui, 476, 425, 194, 30, sw.General(kTextChooseBonus), "medfont.fnt", kColorWhite, kChooseBonus, 5, 0, kTextKind));
    const int frame = (*ui.systemPalette)[45];
    const int bx[3] = {475, 543, 611};
    for (int i = 0; i < 3; ++i)
        bonusBorders[size_t(i)] = new ColoredBorderFrame(ui, bx[i], 454, 60, 66, kChoiceBorder1 + i, frame, 0x400);
    std::array<std::unique_ptr<ColoredBorderFrame>, 3> borders;
    std::array<std::unique_ptr<BitmapBorder>, 3> bitmaps;
    std::array<std::unique_ptr<IconWidget>, 3> sprites;
    for (int i = 0; i < 3; ++i) {
        borders[size_t(i)].reset(bonusBorders[size_t(i)]);
        bitmaps[size_t(i)] = std::make_unique<BitmapBorder>(ui, bx[i] + 1, 455, 58, 64, kChoice1 + i, nullptr, kPictureBorder);
        sprites[size_t(i)] = std::make_unique<IconWidget>(ui, bx[i] + 1, 455, 58, 64, kChoiceHighlight1 + i, nullptr, 0, 0, false, 0,
                                                          IconWidget::kPlain);
    }
    for (int i = 0; i < 3; ++i) {
        SetVisible(borders[size_t(i)].get(), false);
        Own(std::move(borders[size_t(i)]));
        bonusBitmaps[size_t(i)] = bitmaps[size_t(i)].get();
        SetVisible(bitmaps[size_t(i)].get(), false);
        Own(std::move(bitmaps[size_t(i)]));
        bonusSprites[size_t(i)] = sprites[size_t(i)].get();
        SetVisible(sprites[size_t(i)].get(), false);
        Own(std::move(sprites[size_t(i)]));
    }
    static const char* const kDifficultyButtons[5] = {"gspbut3.def", "gspbut4.def", "gspbut5.def", "gspbut6.def", "gspbut7.def"};
    for (int i = 0; i < 5; ++i)
        difficultyButtons[size_t(i)] = new Button(ui, 710, 455, 30, 46, kDifficulty1 + i, kDifficultyButtons[i], 0, 1, false, 0, 2);
    for (int i = 0; i < 5; ++i) {
        Button* b = difficultyButtons[size_t(i)];
        b->SetHelpText(screens::HelpText(sw.db->texts, kHelpSingleSelection, i + 7, false),
                       screens::HelpText(sw.db->texts, kHelpSingleSelection, i + 7, true), false);
        Hide(b);
        Own(std::unique_ptr<Button>(b));
    }
    Own(std::make_unique<TextWidget>(ui, 680, 425, 90, 30, sw.General(kTextDifficultyLevel), "medfont.fnt", kColorWhite, -1, 5, 0, kTextKind));
    if (viewFromGame) return;
    decrease = new FuncButton(ui, 704, 506, 16, 16, kDecrease, "SlideBuH.def", &DecreaseHandler, 0, 1);
    increase = new FuncButton(ui, 730, 506, 16, 16, kIncrease, "SlideBuH.def", &IncreaseHandler, 2, 3);
    Own(std::unique_ptr<FuncButton>(decrease));
    Own(std::unique_ptr<FuncButton>(increase));
}

void CampaignBrief::UpdateBonusIcons() {
    const campaign::Scenario& sc = campaign->scenarios[size_t(selectedScenario)];
    const int count = campaign::OptionCount(sc.options);
    if (count == 2) {
        bonusBorders[0]->x = 509;
        bonusBorders[1]->x = 577;
    } else {
        bonusBorders[0]->x = 475;
        bonusBorders[1]->x = 543;
    }
    for (int i = 0; i < 2; ++i) {
        bonusBitmaps[size_t(i)]->x = int16_t(bonusBorders[size_t(i)]->x + 1);
        bonusSprites[size_t(i)]->x = int16_t(bonusBorders[size_t(i)]->x + 1);
    }
    bonusTexts.assign(3, std::string());
    int i = 0;
    for (; i < count; ++i) {
        if (i >= 3) {
            world.lobby->Screens().Refuse(__LINE__);  // the three widgets' arrays read past their end
            return;
        }
        Show(bonusBorders[size_t(i)]);
        SetVisible(bonusBorders[size_t(i)], i == world.campaign->briefingChoice);
        const std::optional<StartChoiceIcon> icon = ChoiceIcon(i);
        if (!icon) {
            world.lobby->Screens().Refuse(__LINE__);
            return;
        }
        if (icon->bitmap) {
            Show(bonusBitmaps[size_t(i)]);
            bonusBitmaps[size_t(i)]->SetImage(icon->name.c_str());
            Hide(bonusSprites[size_t(i)]);
        } else {
            Show(bonusSprites[size_t(i)]);
            bonusSprites[size_t(i)]->SetSprite(icon->name.c_str());
            bonusSprites[size_t(i)]->SetIconFrame(icon->frame);
            Hide(bonusBitmaps[size_t(i)]);
        }
        const std::optional<std::string> text = ChoiceText(i);
        if (!text) {
            world.lobby->Screens().Refuse(__LINE__);
            return;
        }
        bonusTexts[size_t(i)] = *text;
        bonusBitmaps[size_t(i)]->SetHelpText("", text->c_str(), true);
        bonusSprites[size_t(i)]->SetHelpText("", text->c_str(), true);
    }
    for (; i < 3; ++i) {
        Hide(bonusBorders[size_t(i)]);
        Hide(bonusBitmaps[size_t(i)]);
        Hide(bonusSprites[size_t(i)]);
    }
}

void CampaignBrief::UpdateDifficultyButtons() {
    const int difficulty = int8_t(world.lobby->lobby->setup[setup::kDifficulty]);
    for (int i = 0; i < 5; ++i) {
        if (i == difficulty)
            Show(difficultyButtons[size_t(i)]);
        else
            Hide(difficultyButtons[size_t(i)]);
    }
    if (!viewFromGame && decrease) {
        if (difficulty > 0 && campaign->variableDifficulty)
            Show(decrease);
        else
            Hide(decrease);
        if (difficulty < 4 && campaign->variableDifficulty)
            Show(increase);
        else
            Hide(increase);
    }
}

int CampaignBrief::BriefHandler(Message& msg) {
    CampaignBrief* b = g_campaignBrief;
    CampaignBriefWorld& w = b->world;
    LobbyWorld& lw = *w.lobby;
    screens::ScreenWorld& sw = lw.Screens();
    Ui& ui = b->ui;
    bool exitFlag = false;
    if (b->ready) {
        b->flashLeft = 6;
        b->ready = false;
        constexpr long kFlashStepMs = 125;
        const uint32_t now = ui.Time();  // GameTime::nextFrameTime(now, 125): the clock read twice
        b->flashTime = now + uint32_t(std::max(kFlashStepMs, long(ui.Time() - now)));
    }
    if (b->flashLeft) {
        if (long(ui.Time() - b->flashTime) >= 0) {  // GameTime::isPast
            // GameTime::nextFrameTime(flashTime, 125): the time plus the interval or the lag, whichever is longer (a late
            // frame does not catch up).
            const long lag = long(ui.Time() - b->flashTime);
            b->flashTime += uint32_t(lag > 125 ? lag : 125);
            --b->flashLeft;
            for (int i = 0; i < b->ScenarioCount(); ++i) {
                if (!b->scenarios[size_t(i)].available) continue;
                if (b->flashLeft & 1) {
                    Hide(b->GetWidget(kSelected1 + i));
                    Hide(b->GetWidget(kEnabled1 + i));
                } else {
                    Show(b->GetWidget(kSelected1 + i));
                    Show(b->GetWidget(kEnabled1 + i));
                }
            }
            if (!b->flashLeft)
                b->Select(b->selectedScenario);
            else
                b->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        }
        return 0;
    }
    const auto dialog = [&](const char* text) {
        screens::NormalDialogArgs a;
        a.text = text ? text : "";
        a.type = 4;
        sw.host->NormalDialog(a);
    };
    if (msg.qualifier & kModRight) {
        int id = msg.codeY;
        if ((id >= kChoice1 && id < kChoice1 + 6) || (id >= kDifficulty1 && id <= kDifficulty1 + 4)) {
            if (Widget* wd = b->GetWidget(id)) dialog(wd->RclickText());
        } else {
            // HD's LoHook 0x45b0c6 (HD_SOD 0x01015ab0) takes the window's place off the mouse; its click beside the
            // window reads another row's cell or, before and past the map, the memory there (nothing here).
            const int64_t cell = ZCell(msg.mouseX, msg.mouseY, b->x, b->y);
            const bool outside = cell < 0 || cell >= int64_t(b->zBuffer.size());
            if (outside && !b->fullScreen) {
                sw.Refuse(__LINE__);  // the z-buffer read outside the window
                return kConsume;
            }
            id = outside ? 0 : b->zBuffer[size_t(cell)];
            if (id && id > kBackground && id < 243) {
                // convertID2HelpID.
                int help = id - kBackground;
                if (id >= kConquered1 && id < kConquered1 + 32)
                    help = id - kConquered1;
                else if (id >= kEnabled1 && id < kEnabled1 + 32)
                    help = id - kEnabled1;
                else if (id >= kSelected1 && id < kSelected1 + 32)
                    help = id - kSelected1;
                if (help < 100) {
                    if (size_t(help) >= b->campaign->scenarios.size()) {
                        sw.Refuse(__LINE__);
                        return kConsume;
                    }
                    dialog(b->campaign->scenarios[size_t(help)].regionDesc.c_str());
                } else {
                    dialog(screens::HelpText(sw.db->texts, kHelpCampaignBrief, help, true));
                }
            }
        }
        return kConsume;
    }
    if (msg.id != kMsgWidget || msg.codeX != kEvDeselect) return kConsume;
    const int id = msg.codeY;
    if (id >= kEnabled1 && id < kEnabled1 + 32) {
        if (!b->viewFromGame) b->Select(id - kEnabled1);
    } else if (id >= kSelected1 && id < kSelected1 + 32) {
        if (!b->viewFromGame) b->Select(id - kSelected1);
    } else if (id >= kChoice1 && id < kChoice1 + 6) {
        if (!b->viewFromGame) {
            const int choice = id < kChoiceHighlight1 ? id - kChoice1 : id - kChoiceHighlight1;
            w.campaign->briefingChoice = choice;
            w.host->CampaignChanged();
            for (int i = 0; i < 3; ++i) SetVisible(b->bonusBorders[size_t(i)], i == choice);
            if (Widget* ok = b->GetWidget(kBegin)) ok->Enable(true);
            b->UpdateAllyEnemyFlags();
            b->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        }
    } else if (id == kRestart || id == kCancel) {
        exitFlag = true;
    } else if (id == kVideo) {
        // The in-game view's video: the current scenario's prologue (SCampaign::playScenarioPrologue).
        w.host->StopAllSamples();
        w.host->PlayPrologue(w.campaign->currentMap);
        b->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        w.host->StopAllSamples();
    } else if (id == kBegin) {
        campaign::CampaignState& cs = *w.campaign;
        LobbyGame& l = *lw.lobby;
        const int selected = b->selectedScenario;
        const int choice = cs.briefingChoice;
        const int difficulty = int8_t(l.setup[setup::kDifficulty]);
        cs.currentMap = int8_t(selected);
        w.host->FlushSprites();
        if (cs.currentCampaign != 2 || selected != 2) w.host->PlayPrologue(selected);
        lw.host->ProgressBar(true);
        lw.host->ProgressBar(false);
        map::MapHeader header;
        // Inlined here: LossConditionStruct::LossConditionStruct GOG 0x45bac0 (the local header's MapHeader constructor)
        if (!b->ReadScenarioHeader(selected, header) || !w.host->ResetGame(difficulty, selected, header)) {
            sw.Refuse(__LINE__);
            return kConsume;
        }
        {
            // The town types it may change are the setup's alignments (game +0x1f6b0).
            std::array<int32_t, game::kPlayerCount> towns;
            for (size_t k = 0; k < game::kPlayerCount; ++k) towns[k] = SetupI32(l.setup, setup::kAlignment + 4 * k);
            campaign::ApplyBriefingChoice(cs, choice, towns);
            for (size_t k = 0; k < game::kPlayerCount; ++k) SetSetupI32(l.setup, setup::kAlignment + 4 * k, towns[k]);
        }
        l.newMapStartingBonus.fill(0x03030303);  // memset(g_newMapStartingBonus, 3, ...)
        lw.host->ProgressBar(false);
        const std::optional<int32_t> pos = campaign::OptionPlayer(b->campaign->scenarios[size_t(selected)].options, choice);
        if (!pos || *pos < 0 || *pos > 7) {
            sw.Refuse(__LINE__);
            return kConsume;
        }
        map::PlayerState& p = lw.Game().players[size_t(*pos)];
        // strcpy: the bytes after the terminator keep the old name's.
        std::memcpy(p.name.data(), l.networkDefaultName.c_str(), std::min(l.networkDefaultName.size() + 1, p.name.size()));
        l.localGamePos = *pos;
        w.host->StartScenario(*b->campaign, b->file, selected, choice);
        lw.host->ProgressBar(false);
        w.host->StopMusic();
        lw.host->ProgressBar(false);
        exitFlag = true;
    }
    if (exitFlag) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

}  // namespace h3::ui::menu
