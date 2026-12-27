#pragma once
// Texts that earlySetup 0x4edce0 (0x4ed9e0) loads via GetText (H3TextFile) and GetSpreadsheet (H3TextTable).
// Reference is ENG SoD 3.2 HD (RUS in parentheses), spec is re/notes/texts.md. As in the original: the resource stays
// in the cache (ref = 1; 2 for the functions the chain calls twice), the arrays hold pointers to lines and cells of its
// buffer. Copies (std::string) exist only for the seer hut and two campaign tables: their resources are freed.
// The original almost never checks sizes (UB when lines/cells are missing); here such cases give false.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/res/exe_image.h"
#include "h3/res/loader.h"

namespace h3::game {

// Loaders in earlySetup chain order (no trait tables). ENG (RUS) addresses are in texts.cpp and texts.md §1–§7.
enum class TextInit : int {
    General, CustomCampaign, SeerHut, MineEvent, AdventureEvent, ArtifactEvent, RandomSign, RandomTavern,
    CampaignRegionNames, HighScoreDefaults, TerrainNames, AdvObjNames, ResourceNames, MineNames, PlayerColors,
    PrimaryStatNames, SecondarySkillLevelNames, CreatureGeneratorNames, VCDescriptions, LCDescriptions, TurnDuration,
    ExtraInfo, Help, NeutralBuildings, SpecialBuildings, Dwellings, TownNames, HeroBios, Castle, Tavern, Hall, Town,
    Overview, Hero, CampaignDialog, Credits, TentColors, WinSetup, ArrayText, CampaignMusic, CampaignMapTraits, Count
};

// H3TextFile files (T): the resource and pointers to lines.
enum class TextFileId : int {
    General, CustomCampaign, MineEvent, AdventureEvent, ArtifactEvent, RandomSign, RandomTavern, TerrainNames,
    AdvObjNames, ResourceNames, MineNames, PlayerColors, PrimaryStatNames, SkillLevelNames, CrGen1, CrGen4,
    VCDescriptions, LCDescriptions, TurnDuration, ExtraInfo, HeroBios, CastleInfo, TavernInfo, HallInfo, TownCommand,
    Overview, HeroScreen, Credits, TentColors, WinSetup, ArrayText, Count
};
// H3TextTable tables (S): the resource and pointers to cells (a is the first column/array, b the second).
enum class TextTableId : int {
    Regions, CampaignDialog, TownNames, NeutralBuildings, SpecialBuildings, Dwellings, Help, HighScores, Count
};

struct TextFileSlot {
    res::TextFileResource* res = nullptr;
    std::vector<const char*> lines;
};
struct TextTableSlot {
    res::TextTableResource* res = nullptr;
    std::vector<const char*> a, b;
};

// A block of consecutive lines: {first line, count}.
struct TextBlock {
    int first, count;
};
// Arraytxt.txt: 24 arrays (gStatDesc, gLuckText, …, Moat Names), the lines go into `lines` in block order.
extern const TextBlock kArrayTextBlocks[24];
// Help.txt: 23 windows, {hint, right click} pairs go into a/b in block order.
extern const TextBlock kHelpBlocks[23];
// jktext.txt: 37 entries of the window table 0x68c760 (+4) — line numbers.
extern const int kWinSetupLines[37];

// High scores (highScoreManager, object 0x8d4): resetHighScores 0x4e9070 (0x4e8d50) from CampHigh.txt. Entry of
// 0x64 bytes: +0 name[0x29], +0x29 place[0x29] (strncpy, no terminator when length >= 41), +0x54 score =
// atoi(cell 4), +0x58 days = atoi(cell 3); the other bytes are 0.
struct HighScoreRecord {
    char name[0x29] = {};
    char place[0x29] = {};
    int32_t score = 0;
    int32_t days = 0;
};
struct HighScores {
    std::array<HighScoreRecord, 11> campaign;  // +0x38: rows 13..23 (CampHigh, "Campaign")
    std::array<HighScoreRecord, 11> scenario;  // +0x484: rows 1..11 ("Land")
};

// TSeerHutTextColumn: 52 strings; #50 is row 1 of seerhut, #5..49 are rows 2..46, #51 is row 47, #0..4 are empty.
using SeerHutColumn = std::array<std::string, 52>;
struct SeerHutTexts {
    std::array<SeerHutColumn, 3> seer;   // columns 1..3 (0x69f148 + 0x340k)
    std::array<SeerHutColumn, 3> guard;  // columns 4..6 (0x69e788 + 0x340k)
    std::vector<std::string> names;      // rows 50.., cell 0 non-empty and not starting with ' '; not cleared on repeat

    // type_quest::getTextColumn GOG 0x52e6b0 (and its inlined copies): g_questTextA[textVariant] (0x68320c ->
    // g_seerHutTextB, the seer columns) for a seer hut's quest (m_seerHut non-zero), else g_questTextB[textVariant]
    // (0x683210 -> g_seerHutTextA, the guard columns), unchecked. The two arrays of three 0x340-byte columns lie back
    // to back (A at GOG 0x69e728, B at 0x69f0e8 = A + 3 columns), so a textVariant outside 0..2 (a hacked save or
    // map) reads the other array: the guard's 3..5 are the seer's 0..2, the seer's -3..-1 the guard's 0..2. Past both
    // (g_seerHutNames' vector at 0x69faa8, or before A): nullptr, not reproduced.
    const SeerHutColumn* Column(bool seerHut, int32_t textVariant) const {
        const int64_t flat = (seerHut ? 3 : 0) + int64_t(textVariant);
        if (flat < 0 || flat > 5) return nullptr;
        return flat < 3 ? &guard[size_t(flat)] : &seer[size_t(flat - 3)];
    }
};

struct CampaignTexts {
    std::array<std::string, 49> music;                 // CmpMusic.txt, lines 0..48
    std::array<std::string, 21> names;                 // camptext.txt (campaign 0 has none, stays empty)
    std::array<std::vector<std::string>, 21> scenarios;
};

struct TextExeData {
    uint32_t campaignTable = 0x663538;  // 21 x 0x10, +8 is the scenario count (RUS 0x662558)
};

struct GameTexts {
    std::array<TextFileSlot, size_t(TextFileId::Count)> files;
    std::array<TextTableSlot, size_t(TextTableId::Count)> tables;
    HighScores highScores;
    SeerHutTexts seerHut;
    CampaignTexts campaign;

    TextFileSlot& File(TextFileId id) { return files[size_t(id)]; }
    const TextFileSlot& File(TextFileId id) const { return files[size_t(id)]; }
    TextTableSlot& Table(TextTableId id) { return tables[size_t(id)]; }
    const TextTableSlot& Table(TextTableId id) const { return tables[size_t(id)]; }
};

// One loader (result as in the original; false also when lines/cells are missing).
bool RunTextInit(TextInit f, res::ResourceContext& ctx, const res::ExeImage& exe, const TextExeData& data, GameTexts& t);

// The empty string the building loaders substitute for a cell (in the original, global 0x691260 (0x690280)).
extern const char kEmptyText[];

}  // namespace h3::game
