#pragma once
// Named constants shared by the map module's .cpp files (phase 2, named constants). Included only by src/h3/map/*.cpp;
// the public map headers keep their own names. Each constant keeps the type of the literal it replaced (a plain `int`
// for a decimal / small hex literal, `uint32_t` for a `u` one), so the expressions compute exactly as before.

#include <cstddef>
#include <cstdint>

#include "h3/content/ids.h"
#include "h3/game/game_ids.h"

namespace h3::map {

// The bytes readObjectType / SetImageName take from an object's .msk: width, height, 6 colour bytes, 6 shadow bytes.
constexpr size_t kMaskBytes = 14;

// The block the 32-bit image's heap always gave a map reader's vector resize (VC6 operator new: NULL, no throw, on a
// failure; n * size wraps in 32 bits): 64 MB, as kPlaceholderGrowthLimit measured (h3m_header.h). A count whose
// elements take more is refused as host-dependent; the counts below it run as the original (GF-IO-04b, GF-IO13-B6).
constexpr uint64_t kHostBlockLimit = 0x4000000;
constexpr bool HostAllocates(uint64_t count, uint64_t elementSize) { return count * elementSize <= kHostBlockLimit; }
// NewmapCell's size in the image (NewfullMap::init GOG 0x4fd4f0 allocates levels * size * size of them; GF-IO-16).
constexpr uint64_t kImageCellSize = 0x26;
// TTimedEvent's size in the image (NewfullMap::readTimedEventList GOG 0x4fc000 resizes the list to the file's count).
constexpr uint64_t kImageTimedEventSize = 0x34;

// The artifact class mask of H3Main::GetRandomArtifactOfLevel (RandomArtifactOfLevel, h3m_random.h) and of the artifact
// table's class field (H3API eArtifactType: SPECIAL 1, TREASURE 2, MINOR 4, MAJOR 8, RELIC 16).
constexpr int kArtClassSpecial = 0x01;
constexpr int kArtClassTreasure = 0x02;
constexpr int kArtClassMinor = 0x04;
constexpr int kArtClassMajor = 0x08;
constexpr int kArtClassRelic = 0x10;
constexpr int kArtClassAnyButRelic = kArtClassTreasure | kArtClassMinor | kArtClassMajor;  // 0x0E
constexpr int kArtClassAll = kArtClassAnyButRelic | kArtClassRelic;                       // 0x1E (H3API ALL)

// The packed point of a cell (PackPoint, h3m_randomize.h): x in bits 0..9, y in bits 16..25, z in bits 26..29, each a
// signed field.
constexpr int kPointCoordMask = 0x3FF;
constexpr int kPointCoordBits = 10;
constexpr int kPointYShift = 16;
constexpr int kPointZShift = 26;
constexpr int kPointZMask = 0xF;
constexpr int kPointZBits = 4;
constexpr uint32_t kPointZField = uint32_t(kPointZMask) << kPointZShift;  // 0x3C000000
constexpr uint32_t kPointAllBits =
    uint32_t(kPointCoordMask) | uint32_t(kPointCoordMask) << kPointYShift | kPointZField;  // 0x3FFF03FF: (-1, -1, -1)

// MapCell::flags (NewmapCell +0x0c; the same bits as adv::cell_flag of h3/adv/adv_ids.h, which the map module does
// not include): bits 0..5 the mirror bits of terrain, river and road, then "can dig" (passable), animated, blocked,
// coast (beach border) and the object's entrance (trigger) cell. `int`, as the literals they replace.
constexpr int kCellMirrorBits = 0x3F;
constexpr int kCellCanDig = 0x40;
constexpr int kCellAnimated = 0x80;
constexpr int kCellBlocked = 0x100;
constexpr int kCellCoast = 0x200;
constexpr int kCellEntrance = 0x1000;
constexpr int kCellFlagsAll = 0xFFFF;  // the 16-bit field (an AND mask "all but X" is kCellFlagsAll & ~X)

// The terrains the map code tests (MapCell::terrain).
constexpr int kTerrainLava = content::Raw(content::Terrain::Lava);
constexpr int kTerrainWater = content::Raw(content::Terrain::Water);
constexpr int kTerrainRock = content::Raw(content::Terrain::Rock);
// A cell's object type for a coast without an object (ObjectType 3, H3API ANCHOR_POINT).
constexpr int32_t kCoastObject = content::Raw(content::ObjectType::AnchorPoint);

// An object template's masks (passability, entrances): 8 columns by 6 rows, bitset<48> (6 bytes in the file).
constexpr int kTemplateMaskWidth = 8;
constexpr int kTemplateMaskHeight = 6;
constexpr int kTemplateMaskCells = kTemplateMaskWidth * kTemplateMaskHeight;  // 48

// The creature banks' rows (crbanks.txt order; the CreatureBankSetup table): the banks with an object type of their own.
constexpr int32_t kBankShipwreck = 7;
constexpr int32_t kBankDerelictShip = 8;
constexpr int32_t kBankCrypt = 9;
constexpr int32_t kBankDragonUtopia = 10;

// The victory condition's type (MapHeader +0x30; H3API eVictory; game::VictoryType of h3/game/victory.h, which the map
// module does not include) and the loss condition's type (+0x7C; H3API eLoss). 0xFF in the file: none.
constexpr int kVictoryArtifact = 0;
constexpr int kVictoryCreatures = 1;
constexpr int kVictoryResources = 2;
constexpr int kVictoryUpgradeTown = 3;
constexpr int kVictoryGrail = 4;
constexpr int kVictoryDefeatHero = 5;
constexpr int kVictoryCaptureTown = 6;
constexpr int kVictoryDefeatMonster = 7;
constexpr int kVictoryFlagDwellings = 8;
constexpr int kVictoryFlagMines = 9;
constexpr int kVictoryTransportArtifact = 10;
constexpr int kVictoryAllMonsters = 11;
constexpr int kVictorySurvive = 12;
constexpr int kLossTown = 0;
constexpr int kLossHero = 1;
constexpr int kLossTime = 2;

// The allowed-heroes bitset of the header (+0x2F0): RoE stores heroes 0..127, AB and SoD all 156.
constexpr int kAllowedHeroBits = content::IdTraits<content::HeroId>::kOriginalCount;  // 156
constexpr int kRoeHeroBits = 128;
constexpr int kLastConfluxHero = content::Raw(content::HeroId::Grindan);  // 143: heroes 128..143 came with AB

// RoE maps' hero bytes 128 and 129 (readHeroId): the campaign heroes Catherine and General Kendal (156: past the table).
constexpr int kRoeByteCatherine = 0x80;
constexpr int kRoeByteGeneralKendal = 0x81;
constexpr int32_t kHeroCatherine = content::Raw(content::HeroId::Catherine);          // 146
constexpr int32_t kHeroGeneralKendal = content::Raw(content::HeroId::GeneralKendal);  // 156

// ScenarioState::heroOwner (game +0x4df18) besides a player 0..7: free (hirable), unavailable (banned by the map, or
// taken into a tavern), a prison's hero (newmap_heroes.h's kPrisonOwner, the same value).
constexpr int kHeroOwnerNone = 0xFF;
constexpr int kHeroOwnerUnavailable = 0x40;
constexpr int kHeroOwnerPrison = 0x41;

// The bytes of a 32-bit stack slot the readers reuse as a scratch buffer: the bottom byte, the high word, the top byte.
constexpr int kBottomByte = 0, kHighWord = 2, kTopByte = 3;

// type_quest::getType (Quest::type; H3API H3Quest; adv's object_visit_impl.h has the same list).
constexpr int kQuestExperience = 1;
constexpr int kQuestPrimarySkills = 2;
constexpr int kQuestDefeatHero = 3;
constexpr int kQuestDefeatMonster = 4;
constexpr int kQuestArtifacts = 5;
constexpr int kQuestCreatures = 6;
constexpr int kQuestResources = 7;
constexpr int kQuestBeHero = 8;
constexpr int kQuestBePlayer = 9;
// TSeerReward's type (SeerHut::rewardType).
constexpr int kRewardExperience = 1;
constexpr int kRewardSpellPoints = 2;
constexpr int kRewardMorale = 3;
constexpr int kRewardLuck = 4;
constexpr int kRewardResource = 5;
constexpr int kRewardPrimarySkill = 6;
constexpr int kRewardSecondarySkill = 7;
constexpr int kRewardArtifact = 8;
constexpr int kRewardSpell = 9;
constexpr int kRewardCreature = 10;
// The seer hut / quest guard text columns: three variants, five formats per quest type (5 * type + k) of which k 0 is
// the proposal, 1 the progress and 2 the completion text.
constexpr int kQuestTextVariants = 3;
constexpr int kQuestTextsPerType = 5;
constexpr int kQuestTextProposal = 0, kQuestTextProgress = 1, kQuestTextCompletion = 2;

}  // namespace h3::map
