#pragma once
// The in-game hero (H3API H3Hero, 0x492 bytes; the game object holds 156 of them at game+0x21620 + i*0x492) and the
// functions that set heroes up for a new game. Reference is ENG SoD 3.2 HD (RUS in parentheses); everything is ported
// from the instructions of both builds (original names from homm3-decomp, H3API names in brackets):
//  - hero::hero 0x4d8860 (0x4d8570) — the default member values; hero::initialize(short) 0x4d8990 (0x4d86a0);
//  - hero::giveSS [H3Hero::LearnSecondarySkill] 0x4e2540 (0x4e2250);
//  - artifacts: hero::giveArtifact 0x4e32e0 (0x4e2fe0) -> hero::equipArtifact 0x4e2c70 (0x4e2970) with
//    hero::canEquipArtifactInEmptySlot [CanPlaceArtifact] 0x4e27c0 (0x4e24d0), hero::addToBackpack 0x4e3200
//    (0x4e2f00), hero::updateSpellList 0x4d9840 (0x4d9550), hero::isWieldingArtifact 0x4d9460 (0x4d9170);
//  - movement: hero::getMobility(void) [CalcMaxMovement] 0x4e5000 (0x4e4ce0) -> hero::getMobility(bool)
//    0x4e4c00 (0x4e48e0) with upgradedCreatureType 0x47aad0 (0x47b150), game::mineTypesOwned 0x4bab30 (0x4bac40),
//    game::isHuman 0x4ce600 (0x4ce700);
//  - game::setRandomHeroArmies 0x4c93f0 (0x4c94f0).
// HD Mod and SoD_SP hook some of these (hd_sodsp_patches.csv: setRandomHeroArmies 0x4c9497/0x4c9519, giveSS
// 0x4e259b, equipArtifact 0x4e2c70/0x4e2ccb/0x4e2d73/0x4e2dfe, getMobility 0x4e4d40); the hooks are not ported.
#include <array>
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/artifacts.h"
#include "h3/game/combat_data.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/res/exe_image.h"

namespace h3::res {
class ExeImage;
}  // namespace h3::res

namespace h3::game {

constexpr uint32_t kGameHeroes = 0x21620;  // game -> hero[156]
constexpr size_t kHeroStateSize = 0x492;
constexpr int kBackpackSize = 64;
constexpr int kHeroNameSize = 13;       // HeroState::name: char[13] (12 characters and the NUL)
constexpr int kMaxSecondarySkills = 8;  // giveSS: CMP [this+0x101], 8
constexpr int kSignedByteWindow = 256;  // a table indexed by a signed char without a check: index + 128
constexpr int kSignedByteWindowZero = kSignedByteWindow / 2;  // the window's index of a signed char's 0
// HeroState::flags bits (+0x105).
constexpr uint32_t kHeroFlagStables = 1u << 1;      // visited the stables this week
constexpr int kHeroInBoatBit = 18;                  // in a boat
constexpr uint32_t kHeroFlagSpeedCheat = 1u << 24;  // the movement cheat

struct HeroArtifact {  // H3Artifact
    int32_t id = -1;
    int32_t extra = -1;  // the spell of a spell scroll (artifact 1)
};

// H3Hero. Offsets and sizes are checked against the instructions (hero::operator= 0x406410 copies member by member,
// which gives the size of every field); where H3API differs, the comment says so.
struct HeroState {
    int16_t x = 0, y = 0, z = -1;            // +0x00 (hero::hero sets -1, then x and y to 0)
    uint8_t isVisible = 0;                   // +0x06
    uint32_t mixedPosition = 0;              // +0x07
    uint8_t objectBelow = 0;                 // +0x0b
    int32_t objectTypeUnder = 0;             // +0x0c
    uint8_t objectBelowFlag = 0;             // +0x10 (H3API: UINT32 _flag; every access is a byte)
    uint8_t unk11[3] = {};                   // +0x11
    uint32_t objectBelowSetup = 0;           // +0x14
    int16_t spellPoints = 0;                 // +0x18
    int32_t id = -1;                         // +0x1a
    uint32_t number = 0;                     // +0x1e
    int8_t owner = -1;                       // +0x22
    char name[kHeroNameSize] = {};           // +0x23
    int32_t heroClass = 0;                   // +0x30
    uint8_t picture = 0;                     // +0x34
    int32_t destX = 0, destY = 0;            // +0x35, +0x39
    int16_t destZ = 0;                       // +0x3d (H3API: INT32; the word at +0x3f is a field of its own)
    int16_t unk3f = 0;                       // +0x3f, cleared by game::newMap
    int16_t unk41 = 0;                       // +0x41
    uint8_t unk43 = 0;                       // +0x43
    uint8_t patrolX = 0, patrolY = 0;        // +0x44, +0x45
    int8_t patrolRadius = 0;                 // +0x46
    uint8_t unk47 = 0, unk48 = 0;            // +0x47, +0x48 (hero::initialize sets both to 2)
    int32_t maxMovement = 0;                 // +0x49
    int32_t movement = 0;                    // +0x4d
    int32_t experience = 0;                  // +0x51
    int16_t level = 0;                       // +0x55
    uint32_t visitedObjects[10] = {};        // +0x57: learning stones, Marletto tower, garden of revelation, mercenary
                                             // camp, star axis, tree of knowledge, library, arena, schools of magic/war
    uint32_t unk7f[4] = {};                  // +0x7f
    uint8_t levelSeed = 0;                   // +0x8f
    uint8_t unk90 = 0;                       // +0x90, cleared by game::newMap
    int32_t armyTypes[kArmySlotCount] = {-1, -1, -1, -1, -1, -1, -1};  // +0x91
    int32_t armyCounts[kArmySlotCount] = {};  // +0xad
    int8_t secSkill[kSecondarySkillCount] = {};          // +0xc9: level of each skill
    int8_t secSkillPosition[kSecondarySkillCount] = {};  // +0xe5: display order 1, 2, ...
    int32_t secSkillCount = 0;               // +0x101
    uint32_t flags = 0;                      // +0x105: bit 1 stables, bit 18 in a boat, bit 24 the speed cheat, ...
    float aiExperienceEffectiveness = 0;     // +0x109
    int8_t dimDoorCastCount = 0;             // +0x10d
    int32_t disguisePower = 0;               // +0x10e
    int32_t flyPower = 0;                    // +0x112
    int32_t waterwalkPower = 0;              // +0x116
    int8_t moraleBonus = 0, luckBonus = 0;   // +0x11a, +0x11b
    uint8_t isSleeping = 0;                  // +0x11c
    uint32_t unk11d = 0;                     // +0x11d
    uint32_t visitedTowns[2] = {};           // +0x121 (bitset<48>)
    int32_t visionPower = 0;                 // +0x129
    HeroArtifact bodyArtifacts[kArtifactSlotCount];  // +0x12d: 13..16 war machines, 17 spellbook, 18 misc 5
    uint8_t blockedSlots[kArtifactPositionCount] = {};  // +0x1c5: slots taken by combination artifacts, per artifact
                                             // position (H3API: freeAddSlots + blockedArtifacts[14])
    HeroArtifact backpack[kBackpackSize];    // +0x1d4
    uint8_t backpackCount = 0;               // +0x3d4 (H3API's comment says +0x3d1; its layout gives +0x3d4)
    int32_t isFemale = 0;                    // +0x3d5
    uint8_t customBio = 0;                   // +0x3d9
    std::string biography;                   // +0x3da: VC6 std::string (16 bytes)
    uint8_t learnedSpells[kHeroSpellCount] = {};    // +0x3ea
    uint8_t availableSpells[kHeroSpellCount] = {};  // +0x430: learned plus granted by artifacts
    int8_t primarySkill[kPrimarySkillCount] = {};  // +0x476: attack, defense, power, knowledge
    float aiAggressiveness = 0;              // +0x47a (H3API: UINT; stored and read as a float)
    uint32_t aiSpellPowerEffectiveness = 0;  // +0x47e
    uint32_t aiSpellLengthEffectiveness = 0;     // +0x482
    uint32_t aiKnowledgeEffectiveness = 0;       // +0x486
    uint32_t aiDoubleSpellPointsEffectiveness = 0;  // +0x48a
    uint32_t aiExtraSpellPointsEffectiveness = 0;   // +0x48e
};

// Field table of the 0x492-byte record (for comparing with and writing into the original's memory). The biography
// (+0x3da, 16 bytes) is not in it: it is a VC6 std::string, compared by content.
struct HeroField {
    const char* name;
    uint32_t offset, size;
};
const std::vector<HeroField>& HeroFields();
constexpr uint32_t kHeroBiographyOffset = 0x3da;
constexpr uint32_t kHeroBiographySize = 0x10;  // the biography's VC6 std::string
// Every field but the biography to/from the original's layout (the 16 biography bytes are left alone / ignored).
void HeroToBytes(const HeroState& h, uint8_t* out);
void HeroFromBytes(const uint8_t* in, HeroState& h);

// A byte of the original's hero records read or written at `off` from hero h's start, as an unchecked index into one of
// its arrays does (a skill, spell or primary skill id past its array): the record's other fields in the exe's layout
// (HeroToBytes) and, past 0x492 or before 0, the neighbouring records (game::m_heroes is contiguous). h must be an
// element of `heroes`. nullopt outside the records or in a biography (a VC6 std::string: heap memory).
std::optional<uint8_t> HeroRecordByte(const std::vector<HeroState>& heroes, const HeroState& h, int64_t off);
bool SetHeroRecordByte(std::vector<HeroState>& heroes, const HeroState& h, int64_t off, uint8_t v);
// hero::giveSS GOG 0x4e22d0 on the record's bytes, for a skill past 0..27: a level above 0 gets the levels added (byte
// arithmetic); else with m_skillCount (+0x101, int) below 8 the level is set, m_skillOrder[skill] (+0xe5) becomes the
// count's low byte + 1 and the count grows; then a level above 3 is set to 3. Each read and write in the asm's order
// (the arrays may overlap the count). false: a byte outside the records.
bool GiveSecondarySkillRaw(std::vector<HeroState>& heroes, const HeroState& h, int32_t skill, int32_t levels);

// The hero's name as the original reads it. hero::name is char[13] at +0x23; every reader (sprintf "%s", strcpy,
// strlen) runs to the first NUL without a bound. A name with no NUL in its 13 bytes (a hacked map or save) runs on into
// the record's next fields in the exe's layout (HeroToBytes): +0x30 heroClass, +0x34 picture, +0x35 destX, ... It can
// leave the name's fields only through the biography's VC6 std::string at +0x3da, whose allocator byte and heap
// pointer are unknown memory: a name that reaches +0x3da gives std::nullopt (the caller refuses). The next hero record
// (game+0x21620 + (i+1)*0x492) is therefore never reached with known bytes (re/notes/oor-hero-names.md).
constexpr uint32_t kHeroNameOffset = 0x23;
std::optional<std::string> HeroNameAsRead(const HeroState& h);
// The same for the readers that cannot refuse: on the unknown case the known bytes up to the biography (+0x3da).
std::string HeroNameText(const HeroState& h);

// Static exe data the hero functions read directly (not through table pointers). ENG addresses; Rus() for RUS.
struct HeroExeData {
    uint32_t intelligence = 0x63ea88;       // float[4] by Intelligence level
    uint32_t logistics = 0x63ea68;          // float[4] by Logistics level
    uint32_t artifactPrimary = 0x63e758;    // int8[144][4]: primary skills an artifact gives
    uint32_t creatureUpgrades = 0x6747b4;   // int32[9 * 14]: per town the creatures of levels 0..6, then their upgrades
    uint32_t terrainCost = 0x63e510;        // int32[13][4]: calcTerrainCost's g_terrainCost (g_roadCostRow after it)
    uint32_t masteryMoveCost = 0x6778ac;    // int32[4]: the flying / water-walking cost by mastery (.data)
    static HeroExeData Rus();
};
constexpr int kCreatureUpgradeCount = kTownTypeCount * kTownCreatureCount;
// The level-indexed float tables are read as 256-entry windows (index level + 128) of .rdata: the original indexes them
// with a signed char without a range check, so any level reads what the exe has there.
struct HeroConstants {
    float intelligence[kSignedByteWindow] = {};
    float logistics[kSignedByteWindow] = {};
    int8_t artifactPrimary[kArtifactCount][kPrimarySkillCount] = {};
    int32_t creatureUpgrades[kCreatureUpgradeCount] = {};
    // calcTerrainCost's tables as the original indexes them: g_terrainCost flat at [level + 4 * row] (a Pathfinding level
    // or terrain past the table, a road row g_roadCostRow[road] reads for a road type past 0..3 — that table is entry
    // 52) with kTerrainCostWindow entries before and after; g_masteryTerrainCost at [mastery + 128] (a Fly or Water
    // Walk mastery past expert; its .data neighbours are constants: a type descriptor, then strings).
    static constexpr int kTerrainCostWindow = 512;
    int32_t terrainCost[kTerrainCostWindow + 13 * 4 + kTerrainCostWindow] = {};
    int32_t masteryMoveCost[kSignedByteWindow] = {};
};
// false: an address is outside the exe's data.
bool LoadHeroConstants(const res::ExeImage& exe, const HeroExeData& data, HeroConstants& out);

// Constants the functions use as immediates or .rdata/.data values that do not depend on the build (a diff test
// checks them against the image).
constexpr float kOne = 1.0f;                       // 0x63b6e0 (0x63a6c0)
constexpr float kIntelligenceSpecialty = 1.05f;    // 0x63eae0 (0x63dac0)
constexpr float kLogisticsPerLevel = 0.05f;        // 0x63eae4 (0x63dac4)
constexpr uint32_t kLighthouseMask[2] = {0x20000u, 0u};  // 0x66ce20 (0x66be40): Castle building 17 (bitset<64>)

// The tables the functions read through the game's table pointers (only the ones a function needs must be set).
struct HeroTables {
    const std::vector<HeroInfo>* heroes = nullptr;            // [0x67dce8] (0x67cd08)
    const std::vector<HeroClassInfo>* classes = nullptr;      // [0x67dcec] (0x67cd0c)
    const std::vector<HeroSpecialty>* specialties = nullptr;  // [0x679c80] (0x678ca0)
    const std::vector<HeroSpecialty>* specialtiesPast = nullptr;  // the exe's rows 156..255 (Database)
    const std::vector<CreatureInfo>* creatures = nullptr;     // [0x6747b0] (0x6737d0)
    const std::vector<ArtifactInfo>* artifacts = nullptr;     // [0x660b68] (0x65fb98)
    const std::vector<ArtifactSlot>* artifactSlots = nullptr; // [0x660b64] (0x65fb94)
    const CombinationArtifact* combinations = kCombinationArtifacts;  // [0x660b6c] (0x65fb9c)
    const std::vector<SpellInfo>* spells = nullptr;           // markArtifactSpells (spells 0..69)
    const MovementTable* movement = nullptr;                  // movement.txt globals 0x698ae4.. (0x697b04..)
    const HeroConstants* constants = nullptr;
    // The exe's bytes after akCreatureTypeTraits' rows (creature types from creatures->size() on, 0x74 bytes each:
    // g_dwellingType and the DEF names' strings follow the table): what the original reads for a creature type past the
    // table (game::LoadCreatureWindow). Unset or past it: such a read is refused.
    const std::vector<uint8_t>* creatureWindow = nullptr;
    // The rows of types -8..-1 before the table (game::LoadCreatureWindowBelow, UI round 16). Unset: refused.
    const std::vector<uint8_t>* creatureWindowBelow = nullptr;
    // The exe file and akCreatureTypeTraits' address in it: a type whose row lies in the exe's constant data (.rdata,
    // .rsrc: neither writable nor code) reads the file's bytes there (game::CreatureRowAt). Unset: refused.
    const res::ExeImage* exe = nullptr;
    uint32_t creatureTraits = 0;
    // UI round 21: g_pointerSetSprites' address (CreatureWindowExeData::pointerSprites): the rows inside the static
    // block around it are read from `exe` too (game::CreatureRowAt). 0: refused.
    uint32_t creatureStatic = 0;
    // UI round 22: advmgr.obj's DEF name tables (CreatureWindowExeData::advNameTables, kAdvNameTablesSize): the rows
    // inside (-596) are read from `exe` too (game::CreatureRowAt). 0: refused.
    uint32_t creatureAdvNames = 0;
    // QR-F-2: akHeroClassTraits' address (CreatureWindowExeData::heroClassTraits): the static rows past the table are
    // read from `exe` (game::HeroClassTownAt). 0: refused.
    uint32_t heroClassTraits = 0;
    // QR-F-10: g_difficultyRatingPercent's address (CreatureWindowExeData::difficultyRating): the static words past
    // its five entries are read from `exe` (the scenario info's rating). 0: refused.
    uint32_t difficultyRating = 0;
    // g_deathCreature's address (GOG 0x6412fc, .rdata: 145 int32 entries the skeleton transformer indexes unchecked):
    // a type past them reads the exe's constant data there (town::DeathCreatureAt). 0: refused.
    uint32_t deathCreature = 0;
    // g_creatureGenerator1Types' address (GOG 0x63d570, .rdata: 80 int32 creatures by first-dwelling subtype). A subtype
    // past them (generator::initialize's signed byte, getSoundId's signed word) reads the exe's code / constant data
    // there: every index of an int16 stays inside .text / .rdata (game::Generator1CreatureAt). 0: refused.
    uint32_t generator1Types = 0;
    // ADV-F09: the game's hero records (game::m_heroes, contiguous in the original) for the unchecked writes into them:
    // hero::updateSpellList's m_availableSpells[scroll spell] past 0..69 writes the record's later fields or another
    // hero's record (game::SetHeroRecordByte). Unset, or a hero not in it: only a byte of its own record is written,
    // the rest refused.
    std::vector<HeroState>* records = nullptr;
    // With `records` (the game's 156 records): a byte the write puts outside them - past hero 155's record the game's
    // tail from m_heroAvailability (game+0x4df18: heroOwner, ...), before hero 0's the fields before (the player
    // records) - goes to the game object's byte at that offset (map::GameMemory, set by the caller); false: not held.
    // Unset: dropped.
    std::function<bool(int64_t gameOffset, uint8_t v)> gameByte;
};

// The rest of the game state the functions read (the game object, globals).
struct HeroWorld {
    int32_t mapKind = 2;     // game+0x1f698: 0 RoE, 1 AB, 2 SoD
    bool rus = false;        // the RUS build: CanPlaceArtifact has no RoE/AB check of slot 18, GiveArtifact no SoD check
    int8_t difficulty = 0;   // game+0x1f6d8
    struct Player {
        uint8_t isHuman = 0;  // game+0x20ad0 + p*0x168 + 0xe2
        int32_t aiType = 0;   // ... + 0x34
    };
    std::array<Player, kPlayerCount> players{};
    struct Mine {  // game+0x4e38c: vector of H3Mine (0x40)
        int8_t owner = -1;  // +0
        int8_t type = 0;    // +1: 100 is a lighthouse
    };
    std::vector<Mine> mines;
    struct Town {  // game+0x21614: vector of H3Town (0x168)
        int8_t owner = -1;         // +1 (the mod's MovementBugs)
        uint8_t type = 0;          // +4
        uint32_t built[2] = {};    // +0x150 (bitset<64>)
    };
    std::vector<Town> towns;
    bool campaign = false;            // u8 [0x69779c] (0x6967bc)
    int32_t bigCampaignIndex = 0;     // game+0x1f45c (campaignInfo+4)
    int8_t campaignMapIndex = 0;      // game+0x1f45a (campaignInfo+2)
};

// hero::giveSS GOG 0x4e22d0 (skill, increase): a skill the hero has (level > 0) gets level += increase (byte
// arithmetic); otherwise, if fewer than 8 skills are known, level = increase, position = count + 1, count++. The level
// is capped at 3 (signed: a negative level stays). Returns the new level minus the old one. skill: 0..27.
int LearnSecondarySkill(HeroState& h, int skill, int increase);

// hero::initialize GOG 0x4d8720 (short id): the hero record from H3HeroInfo[id] and its class. Uses the RNG twice
// (Range(75, 100), Range(100, 125)) for the AI aggressiveness at +0x47a. Reads heroes, classes, specialties and
// constants. id: 0..155; the hero table's skills 0..27 (or -1), starting spell -1..69, class 0..17.
void InitializeHero(HeroState& h, int16_t id, const HeroTables& t, Random& rng);

// hero::creatureTypeCount GOG 0x4e2340 (type): the army's slots of the type with a count above 0.
int32_t CreatureTypeCount(const HeroState& h, int32_t type);
// hero::upgradeCreatures GOG 0x4e2370 (from, to): every slot of type `from` (any count) becomes `to`.
void UpgradeCreatures(HeroState& h, int32_t from, int32_t to);

// hero::isWieldingArtifact GOG 0x4d91f0: in a body slot (artifact 0, the spellbook, only in slot 17) or, for a part of
// a combination, the combination artifact worn.
bool WearsArtifact(const HeroState& h, int artifact, const HeroTables& t);
// The same over a hero's body slots (the model facade's Hero::Body(); slot 17 the spellbook).
bool WearsArtifact(const HeroArtifact* body, size_t slots, int artifact, const HeroTables& t);

// hero::canEquipArtifactInEmptySlot GOG 0x4e2550 (artifact, slot): the slot is empty and allowed by the artifact's
// position, the slot's position is not blocked by worn combinations, and for a combination artifact every part but one
// of its own position still finds a free unblocked slot. slot -1 tries all 19; ENG refuses slot 18 itself on RoE/AB
// maps.
bool CanPlaceArtifact(const HeroState& h, int artifact, int slot, const HeroTables& t, const HeroWorld& w);

// hero::updateSpellList GOG 0x4d95d0: availableSpells = learnedSpells, then for every body artifact: a spell scroll
// sets its spell; an artifact with grantsSpells ORs in its spells (normalizing the bytes to 0/1), and so do the parts
// with grantsSpells of a combination artifact. A scroll's spell: 0..69.
void UpdateAvailableSpells(HeroState& h, const HeroTables& t);
// Whether UpdateAvailableSpells models a body scroll of `spell` on `h` (SP-24): 0..69, or the byte at
// +0x430 + spell it writes unchecked (another field of the record or, with t.records, of another record; not a
// biography's std::string). The loaders refuse only a scroll this is false for.
bool ScrollSpellModelled(const HeroState& h, const HeroTables& t, int32_t spell);

// hero::giveArtifact(art, false, false) (as setRandomHeroArmies calls it): the first body slot that takes it
// (hero::equipArtifact: Titan's Thunder also brings a spellbook, a combination artifact blocks its parts' slots and adds
// their primary skills, then the artifact's own primary skills and spells), else the first free backpack entry
// (hero::addToBackpack: not war machines 3..6, at most 64). NotModelled (the hero is already changed): the owner's
// branches, which run only for owners 0..7 (the player's combination bits for a combination artifact; in SoD (ENG) or
// always (RUS) the assembly check with a message for a part of one), or a backpack with fewer than 64 artifacts but no
// free entry (the original writes over the following fields).
enum class GiveArtifactResult { None, Body, Backpack, NotModelled };
GiveArtifactResult GiveArtifact(HeroState& h, const HeroArtifact& art, const HeroTables& t, const HeroWorld& w);

// wzx_HW's fog at once (LoHooks 0x4d7c4b, 0x4a3d9a, 0x4e259b, HiHook 0x4e2c70; its 0x10006910): a hero placed on the map
// or freed, one whose Scouting grew, one that put on the Speculum or the Spyglass sees around it straight away, not at
// its next step (mod::HdMapRules). The functions have no map: whoever runs them gives the look for its lifetime (the
// newest one is asked). HeroLooks does nothing without a look, with the rule off or for a hero that is not on the map.
class HeroLook {
public:
    explicit HeroLook(std::function<void(const HeroState&)> look);
    ~HeroLook();
    HeroLook(const HeroLook&) = delete;
    HeroLook& operator=(const HeroLook&) = delete;
};
void HeroLooks(const HeroState& h);
// The look of a hero that has just put `artifact` on: only the Speculum and the Spyglass give one.
void LookThrough(const HeroState& h, int32_t artifact);

// hero::equipArtifact 0x4e2c70 (0x4e2970)(art, slot): slot −1 takes the first body slot CanPlaceArtifact allows
// (none: false); Titan's Thunder also brings a spellbook, a combination artifact blocks its parts' slots and adds their
// primary skills, then the artifact's own primary skills and spells.
bool EquipArtifact(HeroState& h, const HeroArtifact& art, int slot, const HeroTables& t, const HeroWorld& w);

// hero::removeBackpackArtifact(index): nothing for an empty entry; otherwise the entries after it up to the last used
// one move down, the last moved entry's id becomes −1 (its subtype stays) and the count is decremented. index: 0..63.
void RemoveBackpackArtifact(HeroState& h, int16_t index);

// hero::getIntelligencePower: 1 + the Intelligence factor (the exe's float table by the signed skill level; with the
// Intelligence specialty × (1 + 0.05·level), rounded to a float), as the double the x87 returns. nullopt: a hero id
// past the specialties (only read with Intelligence above 0).
constexpr int kIntelligenceSkill = content::Raw(content::SecondarySkill::Intelligence);
std::optional<double> IntelligencePower(const HeroState& h, const HeroTables& t);

// upgradedCreatureType GOG 0x47b1a0: the upgraded creature of a base creature (by the exe's table: entry town*14 +
// level holds the base creature, +7 its upgrade), else -1 (town -1, upgraded creatures, a level outside 0..6). The
// original indexes the table without checks: towns 0..8 with levels 0..6, and 1..8 with level -1, stay inside it (the
// exe has town 8, level -1 for 122..128); creature: 0..149.
int32_t CreatureUpgrade(int32_t creature, const HeroTables& t);

// g_moveConstants.m_sea[navigation] as getNavigationFactor indexes it, unchecked (a signed byte): the movement.txt
// structure 0x698ae8 (0x697b08) around it gives land[21] before the table and the stables bonus (0x698ae4) before
// that, then the equestrian's gloves, boots of speed, ocean guidance, sea captain's hat and lighthouse bonuses after
// it. Further out lie UI state and heap pointers (g_currentHero): nullopt for a level outside -22..8.
std::optional<int32_t> SeaMovement(const MovementTable& mv, int32_t navigation);

// hero::getMobility(bool) GOG 0x4e4990 [H3Hero::CalcMaxMovement], as hero::getMobility() GOG 0x4e4d90 calls it (in a boat =
// flags bit 18). The speed
// cheat (bit 24) gives 1000000. Land: movement.txt land[slowest speed] (20 without creatures; a creature specialty
// gives +1 to its creature and its upgrade — not for the ballista specialty, nor for elementals in RoE) times 1 +
// Logistics (with the Logistics specialty: * (1 + 0.05 * level)), plus boots of speed, equestrian's gloves and stables.
// Sea: sea[Navigation] (+ level * sea[0] / 20 with the Navigation specialty), plus the owner's lighthouses, the sea
// captain's hat, every Castle with a lighthouse (any owner) and the necklace of ocean guidance. Then AI players 0..5 at
// difficulty above 2 get +75 (+50 more for AI type 2). nullopt (not reproduced): a creature speed below 0 or a
// Navigation level outside 0..3 (the original reads neighbouring globals).
std::optional<int32_t> CalcMaxMovement(const HeroState& h, const HeroTables& t, const HeroWorld& w);

// game::setRandomHeroArmies(hero, _, oneUnit): the starting troops from H3HeroInfo[hero] (in campaign 14, maps other
// than the first, hero 45 takes hero 96's entry): troop 1 always (count Range(low, high); oneUnit: 1 after the Range),
// troop 2 with Range(1, 100) <= 88 (types 146/147 give the ballista/first aid tent artifact instead), troop 3 with
// Range(1, 100) <= 25 into the next slot. false: GiveArtifact was NotModelled.
bool SetRandomHeroArmies(HeroState& h, int hero, bool oneUnit, const HeroTables& t, const HeroWorld& w, Random& rng);

// game::giveArmy(army, type, count, slot) over an armyGroup's bytes (types[7] at +0, counts[7] at +0x1c) inside a
// window of `size` bytes that starts at it (the record that holds the army: what follows it is that record's fields).
// A slot >= 0 is overwritten unchecked: slots 7.. write types[slot] into the counts and past the army, counts[slot]
// past the army, as the original does. Else the count is added to the first slot of the type, else put into the first
// empty slot (type < 0), else nothing. The debug menu's "give army" (its caller handleAppSpecificMenuCommands GOG
// 0x4f4350 is not ported: no menu bar). false: a write outside the window (memory the record does not hold).
bool GiveArmy(uint8_t* army, size_t size, int32_t type, int32_t count, int32_t slot);

}  // namespace h3::game
