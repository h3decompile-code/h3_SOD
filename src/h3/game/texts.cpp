#include "h3/game/texts.h"

#include <cstring>

#include "h3/core/crt.h"
#include "h3/game/game_ids.h"

namespace h3::game {

using res::TextFileResource;
using res::TextTableResource;

const char kEmptyText[] = "";

const TextBlock kArrayTextBlocks[24] = {
    {2, 4},     // gStatDesc
    {7, 7},     // gLuckText
    {15, 7},    // gMoraleText
    {23, 8},    // gOwnedByColor
    {32, 10},   // gMonthNames
    {43, 15},   // gWeekNames
    {59, 25},   // cLuckInfo
    {85, 42},   // cMoraleInfo
    {128, 8},   // cNewTurn
    {137, 4},   // cMapSize
    {142, 5},   // cDifficulty
    {148, 9},   // cDirections
    {158, 10},  // cRumourTerrainDescriptions
    {169, 4},   // cPersonality
    {174, 27},  // gArmySizeNames
    {202, 3},   // const_wise_tree_price_text
    {206, 3},   // HumanCPU
    {210, 3},   // HandiText
    {214, 3},   // AGRText
    {218, 10},  // gTownTypeNames
    {229, 3},   // NewLoadSave
    {233, 21},  // Army Speed Names
    {255, 4},   // Town Size Names
    {260, 9},   // Moat Names
};

const TextBlock kHelpBlocks[23] = {
    {3, 5},     {10, 5},   {17, 245}, {264, 25}, {291, 27}, {320, 48}, {370, 7},  {379, 11},
    {392, 39},  {433, 15}, {450, 11}, {463, 62}, {527, 24}, {553, 3},  {558, 8},  {568, 20},
    {590, 3},   {595, 6},  {603, 5},  {610, 5},  {617, 5},  {624, 5},  {631, 4},
};

const int kWinSetupLines[37] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  11, 13, 14, 16, 17, 18, 19, 20, 21, 22,
                                23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 37, 38, 40, 41, 43};

namespace {

// Common loader (T): res = GetText(name); global = res (even when NULL); lines first..first+count-1 in a row.
struct FileSpec {
    TextFileId id;
    const char* name;
    int first, count;
};

// Line counts that are content counts.
constexpr int kTownNamesPerType = 16;  // townname.txt: 16 names per faction
constexpr int kTownNameRows = kTownTypeCount * kTownNamesPerType;  // 144
constexpr int kArtifactRows = content::IdTraits<content::ArtifactId>::kOriginalCount;  // 144
constexpr int kObjectTypeRows = content::IdTraits<content::ObjectType>::kOriginalCount;  // 232
constexpr int kTerrainRows = content::IdTraits<content::Terrain>::kOriginalCount;  // 10

bool LoadLines(res::ResourceContext& ctx, GameTexts& t, const FileSpec& s) {
    TextFileSlot& slot = t.File(s.id);
    slot.res = res::LoadTextFileCached(ctx, s.name);
    if (!slot.res) return false;
    if (slot.res->text.Count() < size_t(s.first + s.count)) return false;  // the original reads past the vector
    slot.lines.resize(size_t(s.count));
    for (int k = 0; k < s.count; ++k) slot.lines[size_t(k)] = slot.res->text.Line(size_t(s.first + k));
    return true;
}

TextTableSlot* OpenTable(res::ResourceContext& ctx, GameTexts& t, TextTableId id, const char* name) {
    TextTableSlot& slot = t.Table(id);
    slot.res = res::LoadTextTable(ctx, name);
    return slot.res ? &slot : nullptr;
}

bool Has(const res::TextTable& tab, size_t row, size_t cells) { return row < tab.Rows() && tab.Columns(row) >= cells; }

// Simple tables: Cell(r, col) for r = first..first+count-1.
bool LoadCells(res::ResourceContext& ctx, GameTexts& t, TextTableId id, const char* name, int first, int count, int col) {
    TextTableSlot* s = OpenTable(ctx, t, id, name);
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    s->a.resize(size_t(count));
    for (int k = 0; k < count; ++k) {
        const size_t r = size_t(first + k);
        if (!Has(tab, r, size_t(col) + 1)) return false;
        s->a[size_t(k)] = tab.Cell(r, size_t(col));
    }
    return true;
}

void StrNCopy(char* dst, const char* src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i]; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = 0;
}

// 0x5b9540 + resetHighScores 0x4e9070.
bool HighScoreDefaults(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::HighScores, "CampHigh.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    s->a.assign(44, nullptr);
    s->b.assign(44, nullptr);
    for (int i = 0; i < 11; ++i) {
        if (!Has(tab, size_t(1 + i), 5) || !Has(tab, size_t(13 + i), 5)) return false;
        for (int c = 0; c < 4; ++c) {
            s->a[size_t(4 * i + c)] = tab.Cell(size_t(1 + i), size_t(1 + c));
            s->b[size_t(4 * i + c)] = tab.Cell(size_t(13 + i), size_t(1 + c));
        }
    }
    auto fill = [](HighScoreRecord& r, const char* const* cells) {
        r = HighScoreRecord{};
        StrNCopy(r.name, cells[0], sizeof(r.name));
        StrNCopy(r.place, cells[1], sizeof(r.place));
        r.days = Atoi(cells[2]);
        r.score = Atoi(cells[3]);
    };
    for (int i = 0; i < 11; ++i) {
        fill(t.highScores.scenario[size_t(i)], &s->a[size_t(4 * i)]);
        fill(t.highScores.campaign[size_t(i)], &s->b[size_t(4 * i)]);
    }
    return true;
}

// 0x56c6b0 + loadSeerHutTextColumn 0x56c3f0.
bool SeerHut(res::ResourceContext& ctx, GameTexts& t) {
    TextTableResource* res = res::LoadTextTable(ctx, "seerhut.txt");
    if (!res) return false;
    const res::TextTable& tab = res->table;
    if (tab.Rows() < 60) return false;  // the resource is not freed (a leak in the original, ref = 1)
    for (size_t r = 1; r <= 47; ++r)
        if (!Has(tab, r, 7)) return false;
    auto column = [&](SeerHutColumn& c, size_t col) {
        c[50] = tab.Cell(1, col);
        for (size_t r = 2; r <= 46; ++r) c[r + 3] = tab.Cell(r, col);
        c[51] = tab.Cell(47, col);
    };
    for (size_t k = 0; k < 3; ++k) {
        column(t.seerHut.seer[k], 1 + k);
        column(t.seerHut.guard[k], 4 + k);
    }
    for (size_t r = 50; r < tab.Rows(); ++r) {
        const char* s = tab.Cell(r, 0);
        if (s[0] != '\0' && s[0] != ' ') t.seerHut.names.emplace_back(s);
    }
    ctx.cache->Release(res);
    return true;
}

// initializePlayerColors GOG 0x5b9370: plcolors.txt lines 0..7, the first letter of each upper-cased in place (CRT
// toupper), g_colors.
bool PlayerColors(res::ResourceContext& ctx, GameTexts& t) {
    if (!LoadLines(ctx, t, {TextFileId::PlayerColors, "plcolors.txt", 0, kPlayerCount})) return false;
    TextFileSlot& slot = t.File(TextFileId::PlayerColors);
    for (size_t i = 0; i < kPlayerCount; ++i) {
        char* p = slot.res->text.MutableLine(i);
        if (*p >= 'a' && *p <= 'z') *p = char(*p - 'a' + 'A');  // CRT toupper in the C locale
        slot.lines[i] = p;
    }
    return true;
}

// initializeWinSetupText GOG 0x5ff960: jktext.txt's lines into g_winSetup (37 entries; the section headers are not read).
bool WinSetup(res::ResourceContext& ctx, GameTexts& t) {
    TextFileSlot& slot = t.File(TextFileId::WinSetup);
    slot.res = res::LoadTextFileCached(ctx, "jktext.txt");  // the original does not keep the resource pointer
    if (!slot.res) return false;
    if (slot.res->text.Count() < 44) return false;
    slot.lines.resize(37);
    for (size_t k = 0; k < 37; ++k) slot.lines[k] = slot.res->text.Line(size_t(kWinSetupLines[k]));
    return true;
}

// initializeArrayText GOG 0x5b9cc0: Arraytxt.txt, the 24 arrays of kArrayTextBlocks (the line pointers in block order).
bool ArrayText(res::ResourceContext& ctx, GameTexts& t) {
    TextFileSlot& slot = t.File(TextFileId::ArrayText);
    slot.res = res::LoadTextFileCached(ctx, "Arraytxt.txt");
    if (!slot.res) return false;
    if (slot.res->text.Count() < 269) return false;
    slot.lines.clear();
    for (const TextBlock& b : kArrayTextBlocks)
        for (int k = 0; k < b.count; ++k) slot.lines.push_back(slot.res->text.Line(size_t(b.first + k)));
    return true;
}

// initializeHelpText GOG 0x5b98b0: Help.txt, the 23 windows of kHelpBlocks ({rollover, right click} cell pairs).
bool Help(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::Help, "Help.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    s->a.clear();
    s->b.clear();
    for (const TextBlock& b : kHelpBlocks)
        for (int k = 0; k < b.count; ++k) {
            const size_t r = size_t(b.first + k);
            if (!Has(tab, r, 2)) return false;
            s->a.push_back(tab.Cell(r, 0));
            s->b.push_back(tab.Cell(r, 1));
        }
    return true;
}

// initializeTownNameText GOG 0x5b9600: townname.txt rows 0..143 (9 factions x 16), cell 0 or the empty text when
// the row has no cell.
bool TownNames(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::TownNames, "townname.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    if (tab.Rows() < kTownNameRows) return false;
    s->a.resize(kTownNameRows);
    for (size_t r = 0; r < kTownNameRows; ++r) s->a[r] = tab.Columns(r) >= 1 ? tab.Cell(r, 0) : kEmptyText;
    return true;
}

// initializeNeutralBuildingText GOG 0x5b9450: bldgneut.txt, names rows 0..18 (cell 0) and descriptions rows 0..27
// (cell 1), the empty text for a row with fewer than two cells.
bool NeutralBuildings(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::NeutralBuildings, "bldgneut.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    if (tab.Rows() < 28) return false;
    s->a.resize(19);
    s->b.resize(28);
    for (size_t r = 0; r < 19; ++r) s->a[r] = tab.Columns(r) >= 2 ? tab.Cell(r, 0) : kEmptyText;
    for (size_t r = 0; r < 28; ++r) s->b[r] = tab.Columns(r) >= 2 ? tab.Cell(r, 1) : kEmptyText;
    return true;
}

// initializeSpecialBuildingText GOG 0x5b94e0: bldgspec.txt rows 0..109 (10 factions x 11), cells 0 and 1 or the
// empty text for both when the row has fewer than two cells.
bool SpecialBuildings(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::SpecialBuildings, "bldgspec.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    if (tab.Rows() < 110) return false;
    s->a.resize(110);
    s->b.resize(110);
    for (size_t r = 0; r < 110; ++r) {
        const bool two = tab.Columns(r) >= 2;
        s->a[r] = two ? tab.Cell(r, 0) : kEmptyText;
        s->b[r] = two ? tab.Cell(r, 1) : kEmptyText;
    }
    return true;
}

// initializeDwellingText GOG 0x5b9570: dwelling.txt rows 0..139 (10 factions x 14), cells 0 and 1.
bool Dwellings(res::ResourceContext& ctx, GameTexts& t) {
    TextTableSlot* s = OpenTable(ctx, t, TextTableId::Dwellings, "dwelling.txt");
    if (!s) return false;
    const res::TextTable& tab = s->res->table;
    if (tab.Rows() < 140) return false;
    s->a.resize(140);
    s->b.resize(140);
    for (size_t r = 0; r < 140; ++r) {
        // The original checks ">= 1 cell": a row without cells gets the empty text for both; with one cell, cell 1
        // is read past the row's cell vector (undefined: refused).
        const size_t cols = tab.Columns(r);
        if (cols == 0) {
            s->a[r] = s->b[r] = kEmptyText;
            continue;
        }
        if (cols < 2) return false;
        s->a[r] = tab.Cell(r, 0);
        s->b[r] = tab.Cell(r, 1);
    }
    return true;
}

// initializeCampaignMusicTable GOG 0x45e250 (campaignmusic.cpp): CmpMusic.txt's 49 lines become the campaign music
// cues' track names (g_campaignMusicTraits; the original packs them into one static buffer). Diff_Texts.
// A file with fewer than 49 lines: the original reads past its line vector (unknown memory); we return false.
bool CampaignMusic(res::ResourceContext& ctx, GameTexts& t) {
    TextFileResource* res = res::LoadTextFileCached(ctx, "CmpMusic.txt");
    if (!res) return false;
    if (res->text.Count() < 49) return false;
    for (size_t i = 0; i < 49; ++i) t.campaign.music[i] = res->text.Line(i);
    ctx.cache->Release(res);
    return true;
}

// initializeCampaignMapTraitsTable GOG 0x45dee0 (campaignmap.cpp): camptext.txt, the campaign names and their
// scenario names counted by the campaign table; the resource is released.
bool CampaignMapTraits(res::ResourceContext& ctx, const res::ExeImage& exe, const TextExeData& data, GameTexts& t) {
    int32_t count[21];
    for (int c = 0; c < 21; ++c) {
        const uint8_t* p = exe.At(data.campaignTable + uint32_t(c) * 0x10 + 8, 4);
        if (!p) return false;
        std::memcpy(&count[c], p, 4);
    }
    TextFileResource* res = res::LoadTextFileCached(ctx, "camptext.txt");
    if (!res) return false;
    const res::TextFile& f = res->text;
    // Traversal as in the original (size counting and copying proceed the same way): first the campaign names, then
    // for each campaign the empty lines, the header and the scenario names. Running past the end is UB in the original.
    size_t i = 1;
    std::array<std::string, 21> names = t.campaign.names;
    std::array<std::vector<std::string>, 21> scen;
    for (int c = 0; c < 21; ++c)
        if (count[c] > 0) {
            if (i >= f.Count()) return false;
            names[size_t(c)] = f.Line(i++);
        }
    for (int c = 0; c < 21; ++c)
        if (count[c] > 0) {
            while (i < f.Count() && f.Line(i)[0] == '\0') ++i;
            ++i;  // block header
            if (i + size_t(count[c]) > f.Count()) return false;
            for (int k = 0; k < count[c]; ++k) scen[size_t(c)].push_back(f.Line(i++));
        }
    t.campaign.names = names;
    t.campaign.scenarios = scen;
    ctx.cache->Release(res);
    return true;
}

// initializeAdventureEventText GOG 0x49e0e0: advevent.txt held (g_adventureEventText); false when it is missing.
bool AdventureEventText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::AdventureEvent, "advevent.txt", 0, 0});
}

// initializeArtifactEventText GOG 0x49e100: artevent.txt held, the line pointers of artifacts 0..143
// (g_artifactEventText); false when it is missing.
bool ArtifactEventText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::ArtifactEvent, "artevent.txt", 0, kArtifactRows});
}

// initializeRandomSignText GOG 0x49e140: randsign.txt held, the line pointers of signs 0..24 (g_randomSignText);
// false when it is missing.
bool RandomSignText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::RandomSign, "randsign.txt", 0, 25});
}

// initializeRandomTavernText GOG 0x4b8410: randtvrn.txt (false when it is missing), lines 0..255 the canned rumours
// (g_cannedRumours).
bool RandomTavernText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::RandomTavern, "randtvrn.txt", 0, 256});
}

// initializeVCDescriptions GOG 0x577a50: vcdesc.txt held (g_victoryConditionText; false when it is missing), the
// line pointers of the 14 victory descriptions (g_victoryConditionDesc).
bool VCDescriptionsText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::VCDescriptions, "vcdesc.txt", 0, 14});
}

// initializeLCDescriptions GOG 0x577a80: lcdesc.txt held (g_lossConditionText; false when it is missing), the line
// pointers of the 4 loss descriptions (g_lossConditionDesc).
bool LCDescriptionsText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::LCDescriptions, "lcdesc.txt", 0, 4});
}

// initializeTurnDurationText GOG 0x577ab0: turndur.txt held (g_turnDurationTextResource; false when it is missing),
// the line pointers of the 11 turn durations (g_turnDurationText).
bool TurnDurationText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::TurnDuration, "turndur.txt", 0, 11});
}

// initializeGeneralText GOG 0x5b90f0: genrltxt.txt held (g_generalText), no lines taken; false when the file is missing.
bool InitializeGeneralText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::General, "genrltxt.txt", 0, 0}); }

// initializeCustomCampaignText GOG 0x5b9110: campbttn.txt lines 1..67 (g_customCampRclick); false when the file is missing.
bool InitializeCustomCampaignText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::CustomCampaign, "campbttn.txt", 1, 67}); }

// initializeMineEventText GOG 0x5b9150: mineevnt.txt lines 0..7; false when the file is missing.
bool InitializeMineEventText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::MineEvent, "mineevnt.txt", 0, 8}); }

// initializeCampaignRegionNames GOG 0x5b9180: regions.txt cell 0 of rows 1..23; false when the file is missing.
bool InitializeCampaignRegionNames(res::ResourceContext& ctx, GameTexts& t) { return LoadCells(ctx, t, TextTableId::Regions, "regions.txt", 1, 23, 0); }

// initializeTerrainNames GOG 0x5b92a0: terrname.txt lines 0..9; false when the file is missing.
bool InitializeTerrainNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::TerrainNames, "terrname.txt", 0, kTerrainRows}); }

// initializeAdvObjNames GOG 0x5b92d0: objnames.txt lines 0..231 (g_quickViewText); false when the file is missing.
bool InitializeAdvObjNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::AdvObjNames, "objnames.txt", 0, kObjectTypeRows}); }

// initializeResourceNames GOG 0x5b9310: restypes.txt lines 0..7; false when the file is missing.
bool InitializeResourceNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::ResourceNames, "restypes.txt", 0, 8}); }

// initializeMineNames GOG 0x5b9340: minename.txt lines 0..7; false when the file is missing.
bool InitializeMineNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::MineNames, "minename.txt", 0, 8}); }

// initializePrimaryStatNames GOG 0x5b93c0: priskill.txt lines 0..3; false when the file is missing.
bool InitializePrimaryStatNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::PrimaryStatNames, "priskill.txt", 0, kPrimarySkillCount}); }

// initializeSecondarySkillLevelNames GOG 0x5b93f0: skilllev.txt lines 0..2 (levels) and 3..5 (abbreviations); false when the file is missing.
bool InitializeSecondarySkillLevelNames(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::SkillLevelNames, "skilllev.txt", 0, 6}); }

// initializeHeroBioText GOG 0x5b9680: HeroBios.txt lines 0..162; false when the file is missing.
bool InitializeHeroBioText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::HeroBios, "HeroBios.txt", 0, 163}); }

// initializeCastleText GOG 0x5b96c0: CastInfo.txt lines 0..6; false when the file is missing.
bool InitializeCastleText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::CastleInfo, "CastInfo.txt", 0, 7}); }

// initializeTavernText GOG 0x5b96f0: TvrnInfo.txt lines 0..7; false when the file is missing.
bool InitializeTavernText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::TavernInfo, "TvrnInfo.txt", 0, 8}); }

// initializeHallText GOG 0x5b9720: HallInfo.txt lines 0..9; false when the file is missing.
bool InitializeHallText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::HallInfo, "HallInfo.txt", 0, 10}); }

// initializeTownText GOG 0x5b9750: TCommand.txt lines 0..34; false when the file is missing.
bool InitializeTownText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::TownCommand, "TCommand.txt", 0, 35}); }

// initializeOverviewText GOG 0x5b9790: Overview.txt lines 0..15; false when the file is missing.
bool InitializeOverviewText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::Overview, "Overview.txt", 0, 16}); }

// initializeHeroText GOG 0x5b97c0: HeroScrn.txt lines 0..32; false when the file is missing.
bool InitializeHeroText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::HeroScreen, "HeroScrn.txt", 0, 33}); }

// initializeCampaignDialogText GOG 0x5b9800: CampDiag.txt cell 1 of rows 0..23 (GetRow(i)[1]); false when the file is missing.
bool InitializeCampaignDialogText(res::ResourceContext& ctx, GameTexts& t) { return LoadCells(ctx, t, TextTableId::CampaignDialog, "CampDiag.txt", 0, 24, 1); }

// initializeCreditsText GOG 0x5b9840: Credits.txt lines 1 (staff) and 2 (legal); false when the file is missing.
bool InitializeCreditsText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::Credits, "Credits.txt", 1, 2}); }

// initializeTentColorText GOG 0x5b9880: TentColr.txt lines 0..7 (g_borderColorNames); false when the file is missing.
bool InitializeTentColorText(res::ResourceContext& ctx, GameTexts& t) { return LoadLines(ctx, t, {TextFileId::TentColors, "TentColr.txt", 0, kPlayerCount}); }

// initializeCreatureGeneratorNames GOG 0x405d20: crgen1.txt (false when it is missing), lines 0..79 the dwellings'
// rollover names (g_creatureGenerator1RolloverNames), then crgen4.txt (false when missing), lines 0..1.
bool CreatureGeneratorNames(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::CrGen1, "crgen1.txt", 0, 80}) &&
           LoadLines(ctx, t, {TextFileId::CrGen4, "crgen4.txt", 0, 2});
}

// initializeExtraInfoText GOG 0x405d80: xtrainfo.txt (false when it is missing), lines 0..27 the global info flags'
// names (g_globalInfoFlagNames).
bool ExtraInfoText(res::ResourceContext& ctx, GameTexts& t) {
    return LoadLines(ctx, t, {TextFileId::ExtraInfo, "xtrainfo.txt", 0, 28});
}

}  // namespace

bool RunTextInit(TextInit f, res::ResourceContext& ctx, const res::ExeImage& exe, const TextExeData& data, GameTexts& t) {
    using F = TextFileId;
    switch (f) {
    case TextInit::General: return InitializeGeneralText(ctx, t);
    case TextInit::CustomCampaign: return InitializeCustomCampaignText(ctx, t);
    case TextInit::SeerHut: return SeerHut(ctx, t);
    case TextInit::MineEvent: return InitializeMineEventText(ctx, t);
    case TextInit::AdventureEvent: return AdventureEventText(ctx, t);
    case TextInit::ArtifactEvent: return ArtifactEventText(ctx, t);
    case TextInit::RandomSign: return RandomSignText(ctx, t);
    case TextInit::RandomTavern: return RandomTavernText(ctx, t);
    case TextInit::CampaignRegionNames: return InitializeCampaignRegionNames(ctx, t);
    case TextInit::HighScoreDefaults: return HighScoreDefaults(ctx, t);
    case TextInit::TerrainNames: return InitializeTerrainNames(ctx, t);
    case TextInit::AdvObjNames: return InitializeAdvObjNames(ctx, t);
    case TextInit::ResourceNames: return InitializeResourceNames(ctx, t);
    case TextInit::MineNames: return InitializeMineNames(ctx, t);
    case TextInit::PlayerColors: return PlayerColors(ctx, t);
    case TextInit::PrimaryStatNames: return InitializePrimaryStatNames(ctx, t);
    case TextInit::SecondarySkillLevelNames: return InitializeSecondarySkillLevelNames(ctx, t);
    case TextInit::CreatureGeneratorNames: return CreatureGeneratorNames(ctx, t);
    case TextInit::VCDescriptions: return VCDescriptionsText(ctx, t);
    case TextInit::LCDescriptions: return LCDescriptionsText(ctx, t);
    case TextInit::TurnDuration: return TurnDurationText(ctx, t);
    case TextInit::ExtraInfo: return ExtraInfoText(ctx, t);
    case TextInit::Help: return Help(ctx, t);
    case TextInit::NeutralBuildings: return NeutralBuildings(ctx, t);
    case TextInit::SpecialBuildings: return SpecialBuildings(ctx, t);
    case TextInit::Dwellings: return Dwellings(ctx, t);
    case TextInit::TownNames: return TownNames(ctx, t);
    case TextInit::HeroBios: return InitializeHeroBioText(ctx, t);
    case TextInit::Castle: return InitializeCastleText(ctx, t);
    case TextInit::Tavern: return InitializeTavernText(ctx, t);
    case TextInit::Hall: return InitializeHallText(ctx, t);
    case TextInit::Town: return InitializeTownText(ctx, t);
    case TextInit::Overview: return InitializeOverviewText(ctx, t);
    case TextInit::Hero: return InitializeHeroText(ctx, t);
    case TextInit::CampaignDialog: return InitializeCampaignDialogText(ctx, t);
    case TextInit::Credits: return InitializeCreditsText(ctx, t);
    case TextInit::TentColors: return InitializeTentColorText(ctx, t);
    case TextInit::WinSetup: return WinSetup(ctx, t);
    case TextInit::ArrayText: return ArrayText(ctx, t);
    case TextInit::CampaignMusic: return CampaignMusic(ctx, t);
    case TextInit::CampaignMapTraits: return CampaignMapTraits(ctx, exe, data, t);
    case TextInit::Count: break;
    }
    return false;
}

}  // namespace h3::game
