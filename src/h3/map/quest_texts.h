#pragma once
// The quests' default texts (ENG addresses, RUS in parentheses): game::newMap 0x4bfb30 (0x4bfc30) calls the virtual
// method +0x38 (setDefaultText) of every quest of NewfullMap+0xB0 after createTownHeroes. Each class fills its empty
// proposal (+0x08), progress (+0x18) and completion (+0x28) texts from the quest's text column (getTextColumn 0x52eb90
// (0x52e9e0): the seer columns [0x68325c] for a seer hut's quest, the guard columns [0x683260] otherwise, column
// textVariant; strings 5·type + 0, 1, 2 are the formats) through formatString 0x50c7f0 (0x50c4c0, vsprintf into a
// static buffer):
//   1 type_experience_quest::setDefaultText 0x56d900 (0x56d640)
//   2 type_skill_quest 0x56e2b0 (0x56e030) with skillRequirementText 0x56e180 (0x56df00)
//   3 type_defeat_hero_quest 0x56e920 (0x56e650)
//   4 type_monster_quest 0x56f070 (0x56ede0) with game::getMonsterLocationByIdentifier 0x4cebd0 (0x4cecd0)
//   5 type_artifact_quest 0x570320 (0x5700a0) with getRequirementText 0x56f740 (0x56f4b0)
//   6 type_creature_quest 0x571510 (0x5712a0) with getRequirementText 0x570630 (0x5703b0)
//   7 type_resource_quest 0x571de0 (0x571b80)
//   8 type_be_hero_quest 0x572430 (0x5722c0)
//   9 type_belong_to_player_quest 0x572bd0 (0x572990)
// and joinTextList 0x56cc30 (0x56c960). All checked against the instructions; the code of both builds is identical
// and no HD Mod or SoD_SP patch touches it (hd_sodsp_patches.csv).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/game/hero_state.h"
#include "h3/game/texts.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_quests.h"

namespace h3::map {

// One argument of FormatText: a number (%d, %i) or a string (%s).
struct FormatArg {
    FormatArg(int32_t v) : isText(false), number(v) {}
    FormatArg(const char* v) : isText(true), text(v ? v : "") {}
    FormatArg(const std::string& v) : isText(true), text(v.c_str()) {}
    bool isText;
    int32_t number = 0;
    const char* text = nullptr;
};

// vsprintf as the game's texts use it (formatString 0x50c7f0, sprintf 0x6179de (0x616a6e)): %s, %d, %i and %%. nullopt
// (not reproduced): any other conversion, flags or a width, a conversion of the wrong kind for its argument, or more
// conversions than arguments (the original reads further stack words).
std::optional<std::string> FormatText(const std::string& format, std::initializer_list<FormatArg> args);

// The texts setDefaultText uses besides the seer hut columns.
struct QuestTexts {
    const game::SeerHutTexts* seerHut = nullptr;  // the seer (0x69f148) and guard (0x69e788) columns
    std::vector<std::string> general;             // genrltxt.txt: line 142 is the "and" of joinTextList
    std::array<std::string, 4> primarySkills;     // priskill.txt, [0x6a53f8] (0x6a4410)
    std::array<std::string, 7> resources;         // restypes.txt, [0x6a5ecc] (0x6a4ee4)
    std::array<std::string, 9> directions;        // Arraytxt cDirections, [0x6a5cb0] (0x6a4cc8)
    std::array<std::string, 8> playerColors;      // plcolors.txt, [0x6a7e60] (0x6a6e78)
};

// The exe strings the functions use (the same in both builds; a diff test checks them).
constexpr const char* kTextCountName = "%d %s";        // 0x6778a4 (0x6768c4)
constexpr const char* kTextSkillValue = "%s %i";       // 0x683270 (0x682278)
constexpr const char* kTextListSeparator = ", ";       // 0x66032c (0x65f35c)
constexpr const char* kTextUnderground = " underground";  // 0x683278 (0x682280)

// What setDefaultText reads from the game.
struct QuestTextContext {
    const QuestTexts* texts = nullptr;
    const std::vector<game::HeroState>* heroes = nullptr;         // pH3Main->heroes (156): number (+0x1e), name (+0x23)
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;   // names
    const std::vector<game::CreatureInfo>* creatures = nullptr;   // names (150 entries)
    const std::vector<MonsterIdentifier>* monsterIds = nullptr;   // game+0x4e7bc
    const MapBody* body = nullptr;                                // the monster's cell (its subtype)
    int32_t mapWidth = 0, mapHeight = 0;                          // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)
};

// joinTextList: the items separated by ", ", the last one by genrltxt line 142 instead ("A, B and C").
std::string JoinTextList(const std::vector<std::string>& items, const std::string& lastSeparator);

// The quest's setDefaultText. The texts that are empty get their format (5·type + k of the column) filled with:
//   1: the level (+0x40) — proposal, progress, completion;
//   2: "%s %i" (skill name, value) of each primary skill above 0, joined — proposal, completion;
//   3: the target hero (+0x44) becomes the last hero (155 down to 0) whose number (+0x1e) is the quest's value, −1 if
//      none (then no text); its name — proposal, progress, completion;
//   4: the monster's packed position (+0x44) from the identifier list (the last match; none: identifier | 0x3fff03ff),
//      nothing more when x (10 bits, signed) < 0; otherwise the cell's subtype as the creature (+0x48), its plural name
//      (an empty string outside 0..150) and the map third it is in (x and y against size/3 and 2·size/3: one of the
//      nine directions, " underground" added on level 1+) — proposal, progress, completion;
//   5: the artifact names, joined — proposal, completion;
//   6: "%d %s" (count, singular name for 1, else plural; an empty string for a type outside 0..150) of each creature,
//      joined — the completion text only;
//   7: "%d %s" (amount, resource name) of each resource above 0, joined — proposal, completion;
//   8: the name of hero +0x40 — proposal, progress, completion;
//   9: the player's (+0x40) color with its ASCII letters lowered (tolower of the "C" locale) — proposal, progress,
//      completion.
// 0 or kNotReproduced (the quest may be partly changed): a text variant outside 0..2, a creature or hero index the
// original reads past its table with (150 for the creature tables of 150, a hero outside 0..155, the be-hero quest's −1
// is a NULL dereference), a player color index outside 0..7, a hero name without its terminator in the 13 bytes, a
// format FormatText does not reproduce, or a monster cell outside the cells.
// game::getMonsterLocationByIdentifier GOG 0x4cef10: the packed point of the last entry with the identifier, else
// identifier | 0x3fff03ff (the invalid point; the identifier's other bits stay). An empty list, allocated or not
// (begin NULL: 0x4cef1d), finds none.
uint32_t MonsterLocationByIdentifier(const std::vector<MonsterIdentifier>& ids, uint32_t identifier);

int SetQuestDefaultText(Quest& q, const QuestTextContext& c);

// The loop of game::newMap over NewfullMap+0xB0: SetQuestDefaultText for every quest in order. 0 or kNotReproduced.
int SetQuestDefaultTexts(std::vector<Quest>& quests, const QuestTextContext& c);

}  // namespace h3::map
