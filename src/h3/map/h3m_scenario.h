#pragma once
// .h3m data before the map body: game::loadMap 0x4c2110 (0x4c2210) up to the call of NewfullMap::read, with
// game::applyMapHeaderAvailability 0x4c4af0 (0x4c4bf0) and game::readMapHeroSetups 0x4c29a0 (0x4c2aa0). All checked
// against the instructions; spec — re/notes/h3m.md §2.8, §3.
//
// ScenarioState holds the parts of the game object (H3API H3Main) that these functions write. The hero setups are kept
// as the byte image of the 156 H3SetupHero entries (0x334 each): the original writes skill and backpack lists without
// bounds, and an overlong list lands on the following fields and heroes. The biography strings (+0x308, VC6
// std::string) are kept aside; a write that would hit one of them, or go past the 156 entries, is not reproduced.
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "h3/adv/visit_state.h"
#include "h3/game/artifacts.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"

namespace h3::map {

constexpr size_t kHeroSetupSize = 0x334;    // H3SetupHero
constexpr size_t kBiographyOffset = 0x308;  // VC6 std::string (16 bytes) inside a hero setup

struct Rumor {  // game::TRumour (0x14)
    std::string text;
    uint8_t used = 0;  // +0x10
};

constexpr size_t kHeroSetupArtifacts = 0x68, kHeroSetupArtifactsEnd = 0x300;  // type_artifact[19 + 64]

struct ScenarioState {
    // game::game's member construction (HeroExtra's constructor GOG 0x4ce4b0, compiler-generated): every
    // type_artifact of the worn slots and the backpack is constructed {-1, -1}; the rest of a setup is the allocation's
    // (zero in a fresh game object).
    ScenarioState() : heroSetups(size_t(game::kHeroCount) * kHeroSetupSize, 0) {
        for (size_t h = 0; h < size_t(game::kHeroCount); ++h)
            std::memset(&heroSetups[h * kHeroSetupSize + kHeroSetupArtifacts], 0xff,
                        kHeroSetupArtifactsEnd - kHeroSetupArtifacts);
    }

    std::array<uint8_t, game::kHeroSpellCount> disabledShrines{};         // +0x04
    std::array<uint8_t, game::kHeroSpellCount> disabledSpells{};          // +0x4a
    std::vector<uint8_t> heroSetups;                                      // +0xa4: 156 x H3SetupHero
    std::array<std::string, game::kHeroCount> biographies;                // +0x308 of each setup
    std::array<uint8_t, game::kHeroCount> heroOwner{};                    // +0x4df18 (0x40: unavailable)
    std::array<int32_t, game::kHeroCount> heroMayBeHiredBy{};             // +0x4dfb4 (bitset<8> of players)
    std::array<uint8_t, game::kArtifactCount> artifactBanned{};           // +0x4e2b4 (1: never generated randomly)
    std::vector<Rumor> rumors;                                            // +0x4e648
    std::array<uint8_t, game::kSecondarySkillCount> bannedSkills{};       // +0x4e658
    int32_t mapWidth = 0, mapHeight = 0;  // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)

    uint8_t* Setup(int hero) { return &heroSetups[size_t(hero) * kHeroSetupSize]; }
    const uint8_t* Setup(int hero) const { return &heroSetups[size_t(hero) * kHeroSetupSize]; }
};

// The game object's fields after m_heroPoolMap that ScenarioState does not hold, for applyMapHeaderAvailability's
// unchecked writes (a custom hero key 156..241, a victory artifact id past 0..143): m_artifactUsed (game+0x4e224) and
// the visit flags (game+0x4e344..+0x4e37b). nullptr: such a write is refused.
struct ScenarioTail {
    std::array<uint8_t, game::kArtifactCount>* randomArtifacts = nullptr;  // game+0x4e224
    adv::VisitState* visits = nullptr;                                      // game+0x4e344..+0x4e37b
};

struct ScenarioReadContext {
    HeaderReadContext header;  // loadMap passes header.campaignMapIndex as the header's map argument
    ScenarioTail tail;         // the game's fields past the scenario's
    int32_t mapKind = 2;       // game+0x1f698: 0 RoE, 1 AB, 2 SoD (set by game::newMap)
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;  // at least 144 entries
    const std::vector<game::SpellInfo>* spells = nullptr;        // at least 70 entries
};

enum class ScenarioResult {
    Ok,           // the original goes on to NewfullMap::read
    Failed,       // the original returns false
    Unsupported,  // the original writes outside the modelled fields or throws (corrupt data); state is partial
};

// game::loadMap up to the map body. Not modelled here: searchArray::close of the pathfinder (frees its buffers) and
// the cleared vectors of §3.6 (monoliths, monster identifiers) — they belong to the map body.
ScenarioResult ReadScenario(MapFile& f, MapHeader& h, ScenarioState& s, const ScenarioReadContext& ctx);

// game::applyMapHeaderAvailability GOG 0x4c4e30. The custom heroes' players (a dword at game+0x4dfb4 + 4*key) and the
// victory artifact's byte 1 (game+0x4e2b4 + id) are written unchecked: past the arrays they land on the game's next
// or previous fields (GameTailByte). false (refused): a write that reaches the heroes, the vectors' heap pointers or
// a field `tail` does not give.
bool ApplyMapHeaderAvailability(const MapHeader& h, ScenarioState& s, const ScenarioTail& tail = {});

// The byte at game+offset for offsets m_heroAvailability (0x4df18) .. the sign vector's padding (0x4e37b), as the port
// holds it: heroOwner, heroMayBeHiredBy's dwords, tail.randomArtifacts, artifactBanned, tail.visits (infoFlags, then
// KeymasterBytePtr's bytes). nullptr outside, for a field tail lacks, and for the sign vector's allocator byte
// (game+0x4e378, which no code reads: *discard is set there instead).
uint8_t* GameTailByte(ScenarioState& s, const ScenarioTail& tail, int64_t offset, bool* discard = nullptr);

// game::readMapHeroSetups (no read is checked). filePointer: the initial bytes of the stack slot that receives the
// "has setup" byte (the file argument). false: a list overflows into a biography string or past the 156 setups.
bool ReadMapHeroSetups(MapFile& f, ScenarioState& s, uint32_t filePointer);

}  // namespace h3::map
