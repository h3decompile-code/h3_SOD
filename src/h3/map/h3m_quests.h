#pragma once
// .h3m seer huts (object type 83) and quest guards (215): the readObject cases, TSeerHut::read 0x5749e0 (0x574660),
// TQuestGuard::read 0x5738b0 (0x573530), createQuest 0x573610 (0x573290) with the type_quest constructor ENG 0x56ce50
// (0x56cb80), the quests' loadFromMap (vtable +0x30) with the common type_quest::loadFromMap ENG 0x56d120 (0x56ce50), and
// type_artifact_quest::setDefaultText 0x570320 (0x5700a0) for the RoE seer hut. All checked against the instructions
// (ENG and RUS match after address masking); spec — re/notes/h3m.md §6.9.
//
// None of these reads is checked. The unchecked reads go into the bytes of the readers' own file-pointer argument
// (ObjectReadContext::filePointer), into fields the constructors cleared, or into uninitialized locals (the counts and
// elements of artifact and creature quests: a short read there is not reproduced).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/map/h3m_io.h"

namespace h3::map {

// type_quest (0x40) and the nine classes createQuest makes (H3API H3Quest). The class's own data starts at +0x40.
// Constructor values the readers leave as they are (not stored here): type 3 — +0x44 target hero −1, +0x48 players
// that succeeded 0; type 4 — +0x44 packed position with bits 0..9 set (the other bits are heap garbage), +0x48
// creature type −1, +0x4C player −1.
struct Quest {
    int32_t type = 0;         // 1..9: the class (vtable 0x641798 + 0x3C·(type − 1), RUS 0x640770 + …; getType +0x20)
    uint8_t seerHut = 0;      // +0x04: createQuest's flag (1: a seer hut's quest, which has a reward)
    std::string proposal;     // +0x08
    std::string progress;     // +0x18
    std::string completion;   // +0x28
    int32_t textVariant = 0;  // +0x38: rand() % 3 of the constructor (RoE seer hut: an earlier rand() % 3)
    int32_t deadline = -1;    // +0x3C: the last day
    // +0x40, by type: 1 experience level, 3 hero identifier, 4 monster identifier (u32); 8 hero, 9 player (u8). The
    // constructor sets −1 for type 8, 0 for 1, 3, 9 (4: uninitialized); loadFromMap always overwrites it.
    uint32_t value = 0;
    std::array<uint8_t, 4> primary{};    // 2: attack, defense, spell power, knowledge
    std::vector<int32_t> artifacts;      // 5: vector +0x40 (i16 identifiers, sign-extended)
    std::vector<int32_t> creatureCounts; // 6: vector +0x40 (u16)
    std::vector<int32_t> creatureTypes;  // 6: vector +0x50 (u16)
    std::array<int32_t, 7> resources{};  // 7
    // Written by setDefaultText (game::newMap; h3/map/quest_texts.h): type 3 — +0x44, the index of the hero to defeat
    // (−1: none); type 4 — +0x44, the monster's packed position, and +0x48, its creature type.
    uint32_t target = 0xFFFFFFFFu;
    int32_t monster = -1;
    // The run time's fields (the constructor's values): type 3 +0x48, the players that defeated the hero (a bit each:
    // notifyHeroDefeated); type 4 +0x4C, the player that killed the monster (notifyMonsterDefeated).
    uint32_t defeatedBy = 0;
    int32_t killer = -1;

    Quest() = default;
    // type_quest::~type_quest GOG 0x56cc10: the three texts freed (the members' destructors do it here).
    ~Quest();
    Quest(const Quest&) = default;
    Quest(Quest&&) = default;
    Quest& operator=(const Quest&) = default;
    Quest& operator=(Quest&&) = default;
};

// The quest's questType (getType, vtable +0x20): its class number — type_defeat_hero_quest::questType GOG 0x56e3d0
// (3), type_monster_quest::questType GOG 0x56ebc0 (4), type_be_hero_quest::questType GOG 0x5721f0 (8),
// type_belong_to_player_quest::questType GOG 0x572810 (9) and the other classes' getters.
int32_t QuestType(const Quest& q);

// TSeerHut (0x13, packed; H3API H3SeerHut), NewfullMap+0x60. readObject builds it on its stack: the constructor
// 0x573950 (0x5735d0) clears +0x00..+0x08, +0x11 and +0x12, so +0x09..+0x10 start as stack garbage (0 here). Reward
// types 3 and 4 write only the low byte of +0x09, type 6 only the low byte of +0x0D, type 10 only the low word of
// +0x0D; types 0 and 11..255 write neither.
struct SeerHut {
    int32_t quest = -1;      // +0x00: type_quest* — here an index into MapObjects::quests (−1: none)
    uint8_t visited = 0;     // +0x04: players that visited
    int32_t rewardType = 0;  // +0x05: the file byte (0..255)
    int32_t reward = 0;      // +0x09
    int32_t reward2 = 0;     // +0x0D
    uint8_t name = 0;        // +0x11: index into the seer names
                             // +0x12: 0
};

// TQuestGuard (5, packed; H3API H3QuestGuard), NewfullMap+0x70; constructor 0x572de0 (0x572ba0).
struct QuestGuard {
    int32_t quest = -1;   // +0x00: type_quest* — an index into MapObjects::quests (−1: none)
    uint8_t visited = 0;  // +0x04
};

struct MapObject;
struct MapObjects;
struct ObjectReadContext;

// readObject, type 83: a TSeerHut is read and appended to NewfullMap+0x60, setup := its index, and its quest (if any)
// is appended to NewfullMap+0xB0. 0 or kNotReproduced (a quest artifact whose unchecked artifactBanned write lands
// outside the game fields GameTailByte gives - below the hero owners (game+0x4df18) or past the sign vector's padding
// (+0x4e37b), GF-IO13-B2 - a short read
// into an uninitialized count or element, a string length std::string throws on, or the seer name choice when there
// are as many huts as names — rand() % 0 — or more).
int ReadSeerHutObject(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx);

// readObject, type 215: a TQuestGuard is read and appended to NewfullMap+0x70, setup := its index, its quest (if any)
// goes to NewfullMap+0xB0. 0 or kNotReproduced.
int ReadQuestGuardObject(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx);

}  // namespace h3::map
