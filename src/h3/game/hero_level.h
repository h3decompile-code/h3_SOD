#pragma once
// Hero experience and level-ups as game::newMap runs them, the scouting radius and the artifact helpers of
// hero::initialize(HeroExtra). Reference is ENG SoD 3.2 HD (RUS in parentheses); everything is ported from the
// instructions, which are the same in both builds (RemoveArtifact differs only in the form of an always-true bitset
// range check):
//  - hero::getExperience 0x4da610 (0x4da320), hero::giveExperience 0x4e3620 (0x4e3300), hero::checkLevel 0x4da990
//    (0x4da6a0) with sRand 0x50c7b0 (0x50c4b0), getSkillAward 0x4daf70 (0x4dac80), aiChooseSecondarySkill 0x52c0b0
//    (0x52bf00), getSkillValue 0x524b70 (0x5249c0) and wantsSkill 0x5252b0 (0x525100);
//  - [H3Hero::GetScoutingRadius] 0x4e42e0 (0x4e3fc0);
//  - [H3Hero::RemoveArtifact] 0x4e2e40 (0x4e2b40), hero::addToBackpack [GiveBackpackArtifact] 0x4e3200 (0x4e2f00) with
//    index -1, hero::addSpell 0x4d95a0 (0x4d92b0).
// checkLevel: in game::newMap ([0x698450] (0x697470) set) the AI chooses between the two offered skills without its
// army (getSkillValue's third argument 0), afterwards an owned hero's choice weighs its army (HeroLevelWorld::inSetup
// 0), and a local human's level-up opens TLevelUpWindow (HeroLevelWorld::levelUpWindow). Not modelled: the texts it
// formats into the global buffer 0x697428 (0x696448), the level-up sound, and the 15-second dialog deadline
// ([0x697784] GOG) a multiplayer game with an expired turn timer sets. HD Mod / SoD_SP hook checkLevel
// (0x4dab67, 0x4dac20), RemoveArtifact (0x4e2f67) and giveExperience (0x4e3620, 0x4e37b5); the hooks are not ported.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"

namespace h3::game {

// Static exe data (ENG addresses; Rus() for RUS).
struct HeroLevelExeData {
    uint32_t experience = 0x679c88;          // i16[12]: the experience of levels 1..12 (0, 1000, .., 20600)
    uint32_t experienceGrowth = 0x63ac20;    // double 1.2: each threshold past level 12 grows by it
    uint32_t scouting = 0x63e9d8;            // i32 by Scouting level: the scouting radius
    uint32_t mysticism = 0x63e9c8;           // i32 by Mysticism level: the spell points restored (1, 2, 3, 4)
    uint32_t estates = 0x63ea18;             // i32 by Estates level: the gold per day (0, 125, 250, 500)
    uint32_t archeryValue = 0x640390;        // i32 by level: getSkillValue of Archery
    uint32_t firstAidValue = 0x64039c;       // i32 by level: getSkillValue of First Aid
    uint32_t pathfindingDivisor = 0x640580;  // double 4.0
    uint32_t navigationDivisor = 0x63ac40;   // double 2.0
    uint32_t schools = 0x679cbc;             // i32[4]: the magic school skills getSkillAward offers first (14..17)
    uint32_t campaignBanned = 0x679ca0;      // u8[28]: the banned skills of campaign 14's hero 45
    static HeroLevelExeData Rus();
};

constexpr int kMagicSchoolCount = 4;  // fire, air, water, earth (HeroLevelConstants::schools)
// The skill-level tables are read as 256-entry windows: the original indexes them with a signed char, so any level
// reads what the exe has there.
struct HeroLevelConstants {
    int16_t experience[12] = {};      // [L - 1]
    // The 64 words before the table (0x679c48..0x679c87: the specialty table's pointers 0x679c80, 0x679c84 and the
    // globals before them): what experience[L - 1] reads for a level 0..-63 (a hero of level 0 on a custom map).
    int16_t experienceBefore[64] = {};
    double experienceGrowth = 0;
    int32_t scouting[kSignedByteWindow] = {};       // [level + 128]
    int32_t archeryValue[kSignedByteWindow] = {};   // [level + 128]
    int32_t firstAidValue[kSignedByteWindow] = {};  // [level + 128]
    int32_t mysticism[kSignedByteWindow] = {};      // [level + 128]
    int32_t estates[kSignedByteWindow] = {};        // [level + 128]
    double pathfindingDivisor = 0, navigationDivisor = 0;
    int32_t schools[kMagicSchoolCount] = {};
    uint8_t campaignBanned[kSecondarySkillCount] = {};
};
// false: an address is outside the exe's data.
bool LoadHeroLevelConstants(const res::ExeImage& exe, const HeroLevelExeData& data, HeroLevelConstants& out);

// What the level functions read and write besides the hero.
struct HeroLevelWorld {
    const HeroTables* tables = nullptr;  // classes (primary/secondary chances), specialties
    const HeroLevelConstants* constants = nullptr;
    const HeroWorld* world = nullptr;    // the campaign (campaign 14: hero 45; campaign 8, map 3)
    const uint8_t* bannedSkills = nullptr;  // game+0x4e658 (28 bytes)
    uint8_t maxHeroLevel = 0;            // mapInfo+0x0b (game+0x1f877): 0 — no limit
    // aiExamineMap's statistics, globals 0x6818b0..0x6818c8 (0x6808b8..): the share of slow land cells at Pathfinding
    // 0..2, then the share of water cells (getSkillValue of Pathfinding and Navigation).
    double terrain[4] = {};
    Random* rng = nullptr;
    uint32_t lastSeed = 0;               // [0x67fbe4] (0x67ebec): sRand keeps its seed there (written)
    // g_inSetup [0x698450] (0x697470): set while game::newMap runs. Outside it an owned hero's level-up weighs its
    // army (aiChooseSecondarySkill's complexChoice) and a local human's opens the level-up window (not reproduced).
    uint8_t inSetup = 1;
    std::array<uint8_t, kPlayerCount> localHuman{};  // game::isLocalHuman by player
    std::array<double, kPlayerCount> goldValue{};    // type_AI_player::getResourceValue(GOLD) by player (Estates)
    // getSchoolValue(hero, school): the change of the hero's best spell value (type_spellvalue::getBestSpellValue of
    // every class) when the school skill goes up one level (from none: expert). The combat AI provides it
    // (SchoolValue in ai_spell_value.h).
    std::function<std::optional<int32_t>(const HeroState&, int)> schoolValue;
    // TLevelUpWindow(hero, primary skill, icon 1, icon 2) shown with doModal for a local human outside game::newMap
    // (icons: skill · 3 + 3 + its level, -1 for none); returns the window manager's dialog return (+0x38): 2010 the
    // first skill, 2011 the second, 9999 a timeout (the AI's choice, weighing the army). Unset: CheckLevel refuses.
    std::function<int32_t(const HeroState&, int32_t primary, int32_t icon1, int32_t icon2)> levelUpWindow;
};
constexpr int32_t kLevelUpFirstSkill = 2010, kLevelUpSecondSkill = 2011, kDialogTimeout = 9999;

// hero::getExperience GOG 0x4da3a0 (level): the experience a level needs. Levels 1..12 read the exe's word table, past
// 12 the step from level 11 to 12 grows by 1.2 per level (each step truncated by _ftol). A level 0..-63 reads the words
// before the table as the original does without a check (experienceBefore: the specialty table's pointers and the
// globals before them). nullopt: a level below -63 or past 100 012.
std::optional<int32_t> ExperienceForLevel(int32_t level, const HeroLevelConstants& c);

// The level of an experience as giveExperience and checkLevel compute it: 1 + the number of thresholds (levels 2..12
// from the table, then the growing ones) at or below it; 0 below the first. nullopt: past 100000 levels of growth
// (the original's thresholds wrap; a hero cannot have such experience).
std::optional<int32_t> LevelForExperience(int32_t experience, const HeroLevelConstants& c);

// getSkillValue GOG 0x524690 (hero, skill, complex): the AI's value of a secondary skill (0 at expert, or a new skill
// with 8 known); complex weighs the hero's army (1000 + the AI values of its stacks, the shooters' on top of 500), its
// values of power and knowledge (+0x47e, +0x486), the owner's value of gold, the magic schools' spell values, and
// whether it has a ballista or first aid tent. nullopt: Pathfinding at a level outside 0..2 (the original reads past
// aiExamineMap's statistics), an army type past the creatures, an owner past the players, no school valuation.
std::optional<int32_t> SkillValue(const HeroState& h, int skill, const HeroLevelWorld& w, bool complex = false);

// wantsSkill(hero, skill, complex): the unknown skills of the hero's class (and `skill`) sorted by value; true if `skill`
// comes before the free skill slots (8 - count) are used up. nullopt as SkillValue or a class outside 0..17.
std::optional<bool> WantsSkill(const HeroState& h, int skill, const HeroLevelWorld& w, bool complex = false);

// aiChooseSecondarySkill GOG 0x52bbd0 (hero, first, second, complex): both known or both new — the higher SkillValue
// (first on a tie); otherwise the new one if wanted (WantsSkill), else the known one. nullopt as WantsSkill.
std::optional<int32_t> ChooseSecondarySkill(const HeroState& h, int first, int second, const HeroLevelWorld& w,
                                            bool complex = false);

// getSkillAward GOG 0x4dad00 (hero, minLevel, maxLevel, exclude): a skill to offer at a level-up, of a level in
// [minLevel, maxLevel) (minLevel 1 with 8 skills known), never `exclude`: Wisdom when due (every 3 levels for the might
// classes 1, 3, .., 15, else 6, counted from +0x90), a magic school when due (3 or 4 levels from +0x3f) by the class
// chances (1 for a known skill) with one Range draw, else any allowed skill by the same weights with one Range draw; -1
// if none. The banned skills are game+0x4e658 (campaign 14's hero 45: the exe's list). nullopt: a class outside 0..17.
std::optional<int32_t> SkillAward(const HeroState& h, int minLevel, int maxLevel, int exclude, HeroLevelWorld& w);

// hero::checkLevel in game::newMap: the level of the hero's experience; a lower level is just stored, a higher one is
// reached level by level: the RNG is reseeded with level·214013 + 154079 + levelSeed·156823 (sRand), a primary skill
// by the class chances of levels 2..9 / 10+ (Range(1, 100); campaign 14's hero 45: class 12's chances and
// Range(1, attack + defense) after that), two skills offered (SkillAward), Wisdom/school counters updated, and the
// AI's choice learned (giveSS); a local human (game::isLocalHuman: owners 0..7) outside newMap chooses in the
// level-up window (no skill offered: the window only; one: it is learned after the window). false (not reproduced): a class outside 0..17, a primary skill past the four, a level
// past 32767, or what the called functions do not reproduce (the hero is partly updated).
bool CheckLevel(HeroState& h, HeroLevelWorld& w);

// hero::giveExperience(amount, check, false): with a level limit, experience beyond its threshold is capped (checkLevel
// if it rose to the cap) and 0 is returned; otherwise experience += amount and the level change is returned, after
// checkLevel when `check`. nullopt: as CheckLevel or LevelForExperience.
std::optional<int32_t> GiveExperience(HeroState& h, int32_t amount, bool check, HeroLevelWorld& w);

// [H3Hero::GetScoutingRadius]: the exe's radius for the Scouting level (the Scouting specialty: × (1 + 0.05 · level),
// truncated), +1 for the Speculum (52) and +1 for the Spyglass (53) worn (or their combination). nullopt: a hero id
// outside the specialties for a positive Scouting level.
std::optional<int32_t> ScoutingRadius(const HeroState& h, const HeroTables& t, const HeroLevelConstants& c);

// [H3Hero::RemoveArtifact](slot): the artifact's (and a combination's parts') primary skills taken back, the parts'
// blocked slots released, the slot emptied, the spells updated if any part or the artifact grants spells. false: an
// artifact id outside 0..143 in the slot.
bool RemoveArtifact(HeroState& h, int slot, const HeroTables& t);

// hero::addToBackpack GOG 0x4e2f90 (art, slot): nothing for a full backpack (signed count >= 64) or a war machine
// (3..6); slot -1 takes the first free entry; an occupied slot moves the entries from it up to the last used one up by
// one. The entry gets the artifact and the count + 1. 1 added, 0 not, -1 not reproduced (no free entry below a count
// of 64, or the last entry moved past the backpack: the original writes the record's next fields).
int AddToBackpack(HeroState& h, const HeroArtifact& art, int slot = -1);

// akCreatureTypeTraits' storage (150 rows of 0x74) in the exe: the window after it (HeroTables::creatureWindow).
struct CreatureWindowExeData {
    // ENG addresses (ref::ExeFor / the game's layout translate them for GOG); Rus() for RUS.
    uint32_t traits = 0x6703b8;         // g_creatureTypeTraitsStorage (GOG 0x6703b8)
    uint32_t deathCreature = 0x64130c;  // g_deathCreature (ENG 0x64130c, GOG 0x6412fc, RUS 0x6402e4)
    // g_pointerSetSprites (GOG 0x67ff38): the mouse manager's static block (UI round 21, kCreatureStaticBefore /
    // kCreatureStaticAfter). RUS 0x67ef90 (oor-battle: "cranim.txt" at 0x67ef80, the five cursor names, the hot spots
    // and the tail byte for byte as GOG's).
    uint32_t pointerSprites = 0x67ff88;
    // UI round 22: g_groundTilesetNames (GOG 0x65f55c), the first of advmgr.obj's DEF name tables (kAdvNameTablesSize).
    // RUS 0x65e58c (oor-battle: the same 75 names, 0xfd0 below GOG's while akCreatureTypeTraits is 0xfe0 below): RUS
    // row -596 (0x65e5c8) is inside too, four words earlier in the tables - town the river table's terminator, sample
    // prefix "gravrd.def", DEF "cobbrd.def", flags the "ah00_.def" pointer. Not diff-tested (ctest runs GOG only).
    uint32_t advNameTables = 0x65f55c;
    static CreatureWindowExeData Rus() { return CreatureWindowExeData{0x66f3d8, 0x6402e4, 0x67ef90, 0x65e58c}; }
};
// UI round 22: advmgr.obj's static DEF name pointer tables in .data, read only (advManager's loaders pass them to
// ResourceManager::GetSprite; no code writes there): g_groundTilesetNames[10], g_riverTilesetNames[5],
// g_roadTilesetNames[4], g_cursorIconNames[18] (the heroes' adventure DEFs ah00_..ah17_), g_flagIconNames[8],
// g_boatFlagIconNames[3][8], g_boatIconNames[3], g_boatFrothIconNames[3] (GOG 0x65f55c..0x65f688). Row -596 of
// akCreatureTypeTraits (GOG 0x65f5a8) is the one row inside: town "ah00_.def", sample prefix "ah02_.def", DEF
// "ah03_.def", flags 0x65ff58 (siege weapon, fire immunity), defense 6684288. CreatureRowAt serves it from the file
// (HeroTables::creatureAdvNames; the image's memory there is checked equal by Diff_Uitest22_BattleTypes).
constexpr uint32_t kAdvNameTablesSize = 0x12c;
// UI round 21: the .data block around g_pointerSetSprites that no code writes: monframeinfo.obj's "cranim.txt" literal
// and padding (0x10 bytes before), the five cursor DEF name pointers, g_mouseHotSpots[5][144] and the five names
// (0x16e0 bytes from the pointers; GOG 0x67ff28..0x681618). Rows 555..603 of akCreatureTypeTraits lie in it; row 555
// (GOG 0x67ff34) is the only row outside 0..150 in the whole image with a town in -1..8 and a DEF in the LODs
// (town 0, crcombat.DEF; gold cost 0, the war-machine bit set). CreatureRowAt serves these rows from the file
// (HeroTables::creatureStatic; the image's memory there is checked equal by Diff_Uitest21_PortalTypes).
constexpr uint32_t kCreatureStaticBefore = 0x10, kCreatureStaticAfter = 0x16e0;
constexpr int32_t kCreatureWindowFirst = 150, kCreatureWindowRows = 32, kCreatureRecordSize = 0x74;
// The kCreatureWindowRows records of types 150.. as the exe file holds them (constant data: the dwelling table and the
// creatures' DEF and sound names' strings; the image's memory there is checked equal by the visit tests). false: past the
// file.
bool LoadCreatureWindow(const res::ExeImage& exe, const CreatureWindowExeData& data, std::vector<uint8_t>& out);
// UI round 16: the kCreatureWindowBelowRows records of types -kCreatureWindowBelowRows..-1 (the .data before the table:
// string constants and a static table no code writes; the image's memory there is checked equal by the altar's test).
constexpr int32_t kCreatureWindowBelowRows = 8;
bool LoadCreatureWindowBelow(const res::ExeImage& exe, const CreatureWindowExeData& data, std::vector<uint8_t>& out);
// akCreatureTypeTraits[type]'s 0x74 bytes for a type past the table (or below 0) as the original reads them: the window
// after the table (HeroTables::creatureWindow) or before it (creatureWindowBelow), else the exe's constant data (HeroTables::exe, read-only sections);
// nullptr: unknown memory (a writable or unmapped address: refused by the callers), and for the table's own types.
const uint8_t* CreatureRowAt(const HeroTables& t, int32_t type);
// akCreatureTypeTraits[type].level (+4) as the original reads it: the table's for 0..size-1, else CreatureRowAt's;
// nullopt for unknown memory.
std::optional<int32_t> CreatureLevelAt(const HeroTables& t, int32_t type);
// The row's int32 at `offset` for a type past the table (CreatureRowAt); nullopt for unknown memory.
std::optional<int32_t> CreatureRowI32(const HeroTables& t, int32_t type, size_t offset);
// akCreatureTypeTraits[type] as a CreatureInfo, as the original reads it unchecked: the table's record for 0..size-1,
// else CreatureRowAt's bytes with the string pointers (sample prefix, DEF, names, ability) read from the exe file
// (empty for a pointer outside its data). nullopt: unknown memory. UI round 21.
std::optional<CreatureInfo> CreatureInfoAt(const HeroTables& t, int32_t type);

// hero::addSpell(spell): learned and available. spell: 0..69.
inline void AddSpell(HeroState& h, int spell) {
    h.learnedSpells[spell] = 1;
    h.availableSpells[spell] = 1;
}

}  // namespace h3::game
