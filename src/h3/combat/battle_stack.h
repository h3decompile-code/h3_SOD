#pragma once
// The battle stack (homm3-decomp `army`, H3API H3CombatCreature, 0x548 bytes; the combat manager holds 2 x 21 of them
// at combatManager+0x54cc) and how a stack is set up from an army slot and its hero. Reference is ENG SoD 3.2 HD (RUS in
// parentheses); everything is ported from the instructions of both builds (identical code):
//  - army::army 0x43cf70 (0x43d7f0): the members the constructor sets (ConstructStack);
//  - army::initClean 0x43d2e0 (0x43db60) + army::initialize 0x43d450 (0x43dcd0) -> hero::applyCreatureStatBonuses
//    0x4e6390 (0x4e6070): InitializeStack;
//  - army::init 0x43d5d0 (0x43de50): the grid cells, retaliations (InitStack; army::addAura is not ported);
//  - army::setLuck 0x43dc40 (0x43e4c0), army::setMorale 0x43dd20 (0x43e5a0) with the armyGroup value as an input.
// The combat manager parts these read are an explicit BattleField; the image's tables an explicit CombatContext.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/combat/combat_ids.h"
#include "h3/game/creatures.h"
#include "h3/game/hero_state.h"
#include "h3/game/spells.h"
#include "h3/res/exe_image.h"

namespace h3::combat {

constexpr size_t kBattleStackSize = 0x548;
constexpr int kSpellSlots = 81;       // spells 0..80 (creature abilities included)
constexpr int kHexCount = 187;        // 17 x 11 battlefield cells
constexpr int kHexColumns = 17;
constexpr int kStacksPerSide = 21;
constexpr int kStackResources = 11;     // army +0x164: def, shooting def, +0x16c, then the 8 sounds
constexpr int kFirstSoundResource = 3;  // resources[3..10] are the sounds
// army::init / resetRound: the retaliations per round of griffins and royal griffins (others 1).
constexpr int32_t kGriffinRetaliations = 2, kRoyalGriffinRetaliations = 5000;
constexpr uint32_t kCombatManagerSize = 0x140ec;
constexpr uint32_t kStacksOffset = 0x54cc;  // combatManager -> army[2][21]

// Creature flags (H3CreatureInformation +0x10).
enum CreatureFlag : uint32_t {
    kDoubleWide = 1u << 0,
    kShooter = 1u << 2,
    kAlive = 1u << 4,
    kSiegeWeapon = 1u << 6,
    kKing1 = 1u << 7,
    kKing2 = 1u << 8,
    kKing3 = 1u << 9,
    kMindImmunity = 1u << 10,
    kNoMeleePenalty = 1u << 12,
    kFireImmunity = 1u << 14,
    kDoubleAttack = 1u << 15,
    kNoRetaliation = 1u << 16,
    kNoMorale = 1u << 17,
    kClone = 1u << 23,  // dies of any hit
    kDragon = 1u << 31,
};

// Spells whose duration (army +0x198 + 4 * spell) the damage code tests: indices into spellDuration / spellLevel.
constexpr int32_t kSpellShield = Raw(SpellId::Shield);  // 27
constexpr int32_t kSpellAirShield = Raw(SpellId::AirShield);  // 28
constexpr int32_t kSpellFireShield = Raw(SpellId::FireShield);  // 29
constexpr int32_t kSpellProtectAir = Raw(SpellId::ProtectionFromAir);  // 30
constexpr int32_t kSpellProtectFire = Raw(SpellId::ProtectionFromFire);  // 31
constexpr int32_t kSpellProtectWater = Raw(SpellId::ProtectionFromWater);  // 32
constexpr int32_t kSpellProtectEarth = Raw(SpellId::ProtectionFromEarth);  // 33
constexpr int32_t kSpellBless = Raw(SpellId::Bless);  // 41
constexpr int32_t kSpellCurse = Raw(SpellId::Curse);  // 42
constexpr int32_t kSpellBloodlust = Raw(SpellId::Bloodlust);  // 43
constexpr int32_t kSpellPrecision = Raw(SpellId::Precision);  // 44
constexpr int32_t kSpellMirth = Raw(SpellId::Mirth);  // 49
constexpr int32_t kSpellSorrow = Raw(SpellId::Sorrow);  // 50
constexpr int32_t kSpellFortune = Raw(SpellId::Fortune);  // 51
constexpr int32_t kSpellMisfortune = Raw(SpellId::Misfortune);  // 52
constexpr int32_t kSpellSlayer = Raw(SpellId::Slayer);  // 55
constexpr int32_t kSpellFrenzy = Raw(SpellId::Frenzy);  // 56
constexpr int32_t kSpellCounterstrike = Raw(SpellId::Counterstrike);  // 58
constexpr int32_t kSpellBerserk = Raw(SpellId::Berserk);  // 59
constexpr int32_t kSpellHypnotize = Raw(SpellId::Hypnotize);  // 60
constexpr int32_t kSpellForgetfulness = Raw(SpellId::Forgetfulness);  // 61
constexpr int32_t kSpellBlind = Raw(SpellId::Blind);  // 62
constexpr int32_t kSpellStoneGaze = Raw(SpellId::Stone);  // 70
constexpr int32_t kSpellParalyze = Raw(SpellId::Paralyze);  // 74

// H3CreatureInformation (0x74) in the image's layout: army::initialize copies the trait table entry verbatim into the
// stack (army +0x74). The text fields are pointers in the original; here they are opaque handles that are copied only.
struct CreatureStats {
    int32_t town = 0, level = 0;           // +0x00, +0x04
    uint32_t soundName = 0, defName = 0;   // +0x08, +0x0c (handles)
    uint32_t flags = 0;                    // +0x10
    uint32_t nameSingular = 0, namePlural = 0, description = 0;  // +0x14..+0x1c (handles)
    int32_t cost[7] = {};                  // +0x20
    int32_t fightValue = 0, aiValue = 0, grow = 0, hordeGrow = 0;  // +0x3c..+0x48
    int32_t hitPoints = 0, speed = 0, attack = 0, defence = 0;     // +0x4c..+0x58
    int32_t damageLow = 0, damageHigh = 0, shots = 0, spellCharges = 0;  // +0x5c..+0x68
    int32_t advMapLow = 0, advMapHigh = 0;  // +0x6c, +0x70
};
constexpr size_t kCreatureStatsSize = 0x74;
void StatsToBytes(const CreatureStats& s, uint8_t* out);
void StatsFromBytes(const uint8_t* in, CreatureStats& s);
// The numeric part of our creature table (handles 0).
CreatureStats StatsFromInfo(const game::CreatureInfo& c);

// army (0x548). Offsets and sizes are checked against the instructions of the functions ported here and of
// army::army; names follow H3API where it has one. Not in the record: the resource handles +0x164..+0x18f are kept as
// opaque words; the VC6 deque<int> of active spells (+0x420..+0x44f) is spellQueue; the four vector<army*> (aura and
// binding links, +0x4f4..+0x533) are not modelled.
struct BattleStack {
    uint8_t attackedAlready = 0;     // +0x00
    uint8_t unk01[3] = {};
    int32_t unk04 = 0;               // +0x04
    int32_t state = 0;               // +0x08: army::initialize 4, army::doAttack 6
    uint8_t unk0c = 1;               // +0x0c: m_showTroopCount, army::army 1
    uint8_t unk0d[3] = {};
    int32_t targetSide = -1, targetIndex = -1;  // +0x10, +0x14 (rangeAttack's target)
    int32_t unk18 = 0;               // +0x18
    int32_t destination = 0;         // +0x1c
    uint8_t fireShieldAnimation = 0, movementRelated = 0;  // +0x20, +0x21
    uint8_t unk22[2] = {};
    int32_t unk24 = 0;               // +0x24
    int32_t cloneId = 0;             // +0x28
    int32_t cloneDuration = 0;       // +0x2c
    uint8_t skipCountDraw = 0, unk31 = 0;  // +0x30, +0x31
    uint8_t unk32[2] = {};
    int32_t type = 0;                // +0x34
    int32_t position = 0;            // +0x38: hex 0..186
    int32_t animation = 0;           // +0x3c
    int32_t animationFrame = 0;      // +0x40
    int32_t orientation = 0;         // +0x44: 1 - side; a double-wide stack's second hex is position + (orientation ? 1 : -1)
    int32_t unk48 = 0;               // +0x48
    int32_t count = 0;               // +0x4c
    int32_t previousCount = 0;       // +0x50
    int32_t foreverDead = 0;         // +0x54
    int32_t healthLost = 0;          // +0x58: of the top creature
    int32_t slotIndex = 0;           // +0x5c
    int32_t startCount = 0;          // +0x60
    int32_t startSpeed = 0;          // +0x64
    int32_t unk68 = 0;               // +0x68
    int32_t baseHitPoints = 0;       // +0x6c
    int32_t isLucky = 0;             // +0x70
    CreatureStats info;              // +0x74: the creature with the hero's and terrain bonuses
    uint8_t applyFireShield = 0;     // +0xe8
    uint8_t hasLosses = 0;           // +0xe9
    uint8_t isDead = 0;              // +0xea: the count dropped to 0
    uint8_t unkEb = 0;
    int32_t spellToApply = 0;        // +0xec
    uint8_t hitThisAttack = 0;       // +0xf0
    uint8_t unkF1[3] = {};
    int32_t side = 0;                // +0xf4: 0 attacker, 1 defender
    int32_t sideIndex = 0;           // +0xf8
    uint32_t lastAnimationTime = 0;  // +0xfc: GameTime::get (timeGetTime) at army::initClean
    int32_t yOffset = 0, xOffset = 0;  // +0x100, +0x104
    uint8_t unk108[4] = {};          // +0x108
    int32_t unk10c = 0;              // +0x10c
    uint8_t creatureAnimation[0x54] = {};  // +0x110 (H3MonsterAnimation)
    uint32_t resources[kStackResources] = {};  // +0x164: def, shooting def, +0x16c, 8 sounds (opaque handles)
    int32_t expectedMoveOrder = 0;   // +0x190: the AI's turn order (findMoveOrder: count - rank)
    int32_t activeSpellCount = 0;    // +0x194
    int32_t spellDuration[kSpellSlots] = {};  // +0x198
    int32_t spellLevel[kSpellSlots] = {};     // +0x2dc
    uint32_t unk450 = 0;             // +0x450
    int32_t retaliations = 1;        // +0x454: army::army 1
    int32_t blessDamage = 0, curseDamage = 0, antiMagic = 0;    // +0x458..
    int32_t bloodlust = 0, precision = 0, weakness = 0, stoneSkin = 0;  // +0x464..
    int32_t unk474 = 0;              // +0x474
    int32_t prayer = 0, mirth = 0, sorrow = 0, fortune = 0, misfortune = 0;  // +0x478..
    int32_t slayerType = 0;          // +0x48c: 0..3 (KING_1/2/3)
    int32_t hexesTraveled = 0;       // +0x490 (jousting)
    int32_t counterstrike = 0;       // +0x494
    float frenzyMultiplier = 0, blindEffect = 0, fireShieldEffect = 0;  // +0x498..
    float hitPointsFactor = 0;       // +0x4a4: army::initialize 1.0
    float protectAir = 0, protectFire = 0, protectWater = 0, protectEarth = 0;  // +0x4a8..
    float shieldEffect = 0, airShieldEffect = 0;  // +0x4b8, +0x4bc
    uint8_t blinded = 0, paralyzed = 0;  // +0x4c0, +0x4c1: set while the stack retaliates
    uint8_t unk4c2[2] = {};
    int32_t forgetfulnessLevel = 0;  // +0x4c4
    float slowEffect = 0;            // +0x4c8
    int32_t hasteEffect = 0;         // +0x4cc
    int32_t diseaseAttack = 0, diseaseDefense = 0;  // +0x4d0, +0x4d4
    uint8_t onNativeTerrain = 0;     // +0x4d8
    uint8_t unk4d9[3] = {};
    uint32_t unk4dc = 0;             // +0x4dc
    int32_t faerieDragonSpell = 0;   // +0x4e0
    int32_t magicMirror = 0;         // +0x4e4
    int32_t morale = 0, luck = 0;    // +0x4e8, +0x4ec
    uint8_t isDone = 0, highlightContour = 0;  // +0x4f0, +0x4f1
    uint8_t unk4f2[2] = {};
    int32_t aiExpectedDamage = 0;    // +0x534: the damage the AI expects the stack to take
    uint32_t aiTarget = 0;           // +0x538: army* the AI aims at (the image's pointer; 0: none)
    int32_t aiTargetValue = 0;       // +0x53c
    int32_t aiTargetTime = 0;        // +0x540: the distance to the target
    uint32_t aiPossibleTargets = 0;  // +0x544: bit per enemy slot reachable this round
    std::vector<int32_t> spellQueue;  // +0x420: deque<int> of the active spells, front first
};

// The stack's creature type is the content id (type keeps the record's raw int; any value, out of range included).
inline bool IsCreature(const BattleStack& s, CreatureId id) { return s.type == Raw(id); }

struct StackField {
    const char* name;
    uint32_t offset, size;
};
// Every field of the 0x548-byte record but the deque (+0x420, 0x30 bytes) and the four vectors (+0x4f4, 0x40 bytes).
const std::vector<StackField>& StackFields();
constexpr uint32_t kSpellQueueOffset = 0x420, kSpellQueueSize = 0x30;
constexpr uint32_t kStackVectorsOffset = 0x4f4, kStackVectorsSize = 0x40;
void StackToBytes(const BattleStack& s, uint8_t* out);    // the deque and vector bytes are left alone
void StackFromBytes(const uint8_t* in, BattleStack& s);   // spellQueue is left alone
// army::army: the members the constructor sets (the rest keeps what the memory held); the containers become empty.
void ConstructStack(BattleStack& s);

// _ftol 0x617f94 (0x617034): truncation through a 64-bit FISTP, the low 32 bits (0 for NaN and values past 2^63).
int32_t Ftol(double v);

// The combat manager parts the stack and damage functions read.
struct BattleField {
    std::array<const game::HeroState*, kSides> heroes{};  // +0x53cc
    int32_t landType = 0;        // +0x5394: the battlefield terrain
    int32_t siegeKind = 0;       // +0x53a4: compared with 3 only (hexes 94..96 then count as moat / block sight)
    uint8_t hasMoat = 0;         // +0x53a8 (read as a byte)
    int32_t specialTerrain = 0;  // +0x53c0
    bool hasTown = false;        // +0x53c8 != null
    uint8_t townType = 0;        // town +4; read only with a moat (a moat without a town is a null read)
    int32_t siege = 0;           // +0x132f4: line of sight is checked only during a siege (the fortification level)
    uint64_t townBuilt = 0, townLegal = 0;  // the defending town's built (+0x150) and legal (+0x160) buildings
    uint64_t townBuilt2 = 0;     // the town's second built mask (+0x158; town::hasBuilding(b, true))
    // Not in the combat manager: the magic ground under each hero on the adventure map (hero::getSpecialTerrain; -1
    // off the map), which hero::getSpellLevel(spell) reads.
    std::array<int32_t, kSides> heroMapTerrain{-1, -1};
    std::array<uint8_t, kHexCount> obstacleBits{};  // squares[i] +0x10 (bit 2: wall or obstacle)
    // The grid cells army::init writes: squares[i] +0x18 side, +0x19 index, +0x1a second-hex flag.
    std::array<int8_t, kHexCount> cellSide{}, cellIndex{}, cellSecondHex{};
    bool hidden = true;          // combatManager::isQuickCombat (H3API IsHiddenBattle): no hints, sounds or animations
};

// combatManager::isQuickCombat 0x46a080 (0x46a630) [H3API H3CombatManager::IsHiddenBattle]: not in a tutorial game;
// a network game with both sides human: true only if both players' +0xe4 words are set; otherwise the quick combat
// option [0x6987cc] (0x6977ec).
struct HiddenBattleInput {
    uint8_t tutorial = 0;        // game +0x1f69d
    int32_t network = 0;         // [0x69959c] (0x6985c4)
    uint8_t notAi[kSides] = {};       // combatManager +0x54a4
    int32_t playerFlag[kSides] = {};  // game players[heroOwner[k]] +0xe4 (heroOwner: combatManager +0x54a8)
    int32_t quickCombat = 0;     // [0x6987cc] (0x6977ec)
};
bool IsHiddenBattle(const HiddenBattleInput& in);

// Exe tables the functions index directly (not through table pointers). ENG addresses; Rus() for RUS. The skill
// tables are indexed by a signed char level without a range check: they are read as 256-entry windows (index
// level + 128), so every level reads what the exe has there.
struct CombatExeData {
    uint32_t archery = 0x63e9e8;      // float[4] by Archery level
    uint32_t offense = 0x63e9f8;      // float[4] by Offense level
    uint32_t armorer = 0x63ea08;      // float[4] by Armorer level
    uint32_t diplomacy = 0x63ea38;    // float[4] by Diplomacy level: hero::getSurrenderCostFactor
    uint32_t eagleEye = 0x63ea28;     // float[4] by Eagle Eye level: hero::getEagleEyeChance
    uint32_t sorcery = 0x63ea78;      // float[4] by Sorcery level
    uint32_t firstAid = 0x63ea98;     // float[4] by First Aid level: hero::getFirstAidFactor
    uint32_t necromancy = 0x63e9b8;   // float[4] by Necromancy level: hero::getNecromancyFactor
    uint32_t learning = 0x63ea58;     // float[4] by Learning level: hero::getExperienceBonusFactor
    uint32_t artillery = 0x63b810;    // int32[4]: the ballista's double-damage chance by Artillery level
    uint32_t artilleryValue = 0x63b7f0;  // double[4]: getUnitCombatValue's ballista factor by Artillery level
    uint32_t spellBonusA = 0x63eaa8;  // int32[7] by creature level: hero::getHeroSpellBonus, spells 43..46, 48, 53
    uint32_t spellBonusB = 0x63eac4;  // int32[7] by creature level: slayer (55)
    uint32_t nativeTerrain = 0x6436a8;  // int32[9] by town; town -1 reads the word before (-1)
    uint32_t wallColumns = 0x63bd00;  // u8[11]: per row, the hex of the wall
    uint32_t moatA = 0x63bce8;        // u8[11]: moat hexes
    uint32_t moatB = 0x63bcf4;        // u8[11]: the second moat row (Fortress)
    uint32_t wallTargets = 0x63be60;  // combatManager::s_wallTargets (0xc each; +2 the blocked row)
    uint32_t gateTargets = 0x63abe0;  // int32[5]: g_castleWallGateTargets
    // The spell tables indexed by the caster's mastery (int32[4], no range check): a mastery past expert reads on.
    uint32_t berserkRadius = 0x642274;   // {0, 0, 1, 2}: markAreaEffect's Berserk radius (GOG 0x642264)
    uint32_t chainStrikes = 0x642284;    // {4, 4, 5, 5}: chainLightning's strikes (GOG 0x642274)
    uint32_t quicksandCount = 0x642224;  // {4, 4, 6, 8}: CastSpell's Quicksand cells (GOG 0x642214)
    uint32_t landMineCount = 0x642234;   // {4, 4, 6, 8}: CastSpell's Land Mine cells (GOG 0x642224)
    uint32_t hypnotizeTurns = 0x660858;  // {1, 1, 2, 3}: the combat AI's g_hypnotizeTurns
    uint32_t aiChainTargets = 0x63b7c8;  // {4, 4, 5, 5}: the combat AI's g_chainLightningTargets
    // akCreatureTypeTraits (0x74 per creature, the same address in GOG): an empty slot (type -1) with a count reads
    // the record before the table (static .data: index tables, then "crbanks.txt").
    uint32_t creatureTable = 0x6703b8;
    static CombatExeData Rus();
};
struct CombatConstants {
    float archery[256] = {}, offense[256] = {}, armorer[256] = {}, sorcery[256] = {}, diplomacy[256] = {};
    float firstAid[256] = {}, necromancy[256] = {}, learning[256] = {}, eagleEye[256] = {};
    int32_t artillery[256] = {};
    double artilleryValue[256] = {};
    int32_t spellBonusA[7] = {}, spellBonusB[7] = {};
    int32_t nativeTerrain[10] = {};  // towns -1..8
    // town::getNativeTerrain GOG 0x5c1440 by the town's signed char m_type, [type + 128]: a hacked town type outside
    // 0..8 reads the .rdata words around the table (oor-close-siege).
    int32_t townNativeTerrain[256] = {};
    uint8_t wallColumns[kHexRows] = {}, moatA[kHexRows] = {}, moatB[kHexRows] = {};
    // shouldStayInCastle's walls: g_castleWallGateTargets (6, 8, 9, 10, 12) index the 8-row s_wallTargets past its
    // end; each gives a blocked row (-1: none) and the wall column table read at that row (past its 11 entries too).
    std::array<int32_t, 5> gateTargets{}, gateBlockedHex{};
    // The mastery tables as 256-entry windows [mastery + 128] (MasteryAt).
    int32_t berserkRadius[256] = {}, chainStrikes[256] = {}, quicksandCount[256] = {}, landMineCount[256] = {};
    int32_t hypnotizeTurns[256] = {}, aiChainTargets[256] = {};
    // hitPoints (+0x4c) of the records -8..-1 before the creature table ([-1]: -1).
    int32_t hitPointsBefore[8] = {};
    // The exe the tables came from (kept open by the loader's owner) and the two spell bonus tables' addresses:
    // getHeroSpellBonus indexes them by a creature level unchecked (SpellBonusAt).
    const res::ExeImage* exe = nullptr;
    uint32_t spellBonusAVa = 0, spellBonusBVa = 0;
};
// hero::getHeroSpellBonus GOG 0x4e5ff0's `mov eax,[level*4+table]` (spellBonusA / spellBonusB, no range check): levels
// 0..6 from the table; another level reads the exe's word at that address when it lies in a section the program never
// writes (.text, .rdata: the words after the tables, QR-Q8-5); elsewhere (writable .data, outside the image: a fault
// or memory the file does not hold) nullopt.
std::optional<int32_t> SpellBonusAt(const CombatConstants& k, bool slayer, int32_t level);
// t[mastery] as the original's unchecked int32 index reads it: masteries -128..127 read the exe window; further out
// the original reads memory the window does not hold (nullopt). A hero's school level is 0..127.
inline std::optional<int32_t> MasteryAt(const int32_t (&t)[256], int32_t mastery) {
    if (mastery < INT8_MIN || mastery > INT8_MAX) return std::nullopt;
    return t[mastery + kSignedByteBias];
}
bool LoadCombatConstants(const res::ExeImage& exe, const CombatExeData& data, CombatConstants& out);

// Build-independent .rdata constants (a diff test checks them against the image). ENG addresses (RUS).
constexpr double kAttackStep = 0.05;          // 0x63ac58 (0x639c38): per attack point above defense; also jousting
constexpr double kAttackCap = 3.0;            // 0x63ac28 (0x639c08)
constexpr double kOneD = 1.0;                 // 0x63ac50 (0x639c30)
constexpr double kDefenseStep = 0.025;        // 0x63b8c0 (0x63a8a0)
constexpr double kDefenseFloor = 0.3;         // 0x63b8b8 (0x63a898)
constexpr double kHalf = 0.5;                 // 0x63ac70 (0x639c50)
constexpr double kHundred = 100.0;            // 0x63a698 (0x639678)
constexpr double kTwo = 2.0;                  // 0x63ac40 (0x639c20)
constexpr double kSpellBonusStep = 0.03;      // 0x63ac08 (0x639be8)
constexpr float kLevelStep = 0.05f;           // 0x63eae4 (0x63dac4): specialty per hero level; Bow of Elven Cherrywood
constexpr float kOneF = 1.0f;                 // 0x63b6e0 (0x63a6c0)
constexpr float kBowstring = 0.1f;            // 0x63b8d0 (0x63a8b0)
constexpr float kAngelFeather = 0.15f;        // 0x63eb28 (0x63db08)
constexpr float kOrbFactor = 1.5f;            // 0x63eb30 (0x63db10)
constexpr float kBehemothFactor = 0.4f;       // 0x63b8b0 (0x63a890)
constexpr float kAncientBehemothFactor = 0.8f;  // 0x63b8ac (0x63a88c)
constexpr float kSultanFireShield = 0.2f;     // 0x63b8b4 (0x63a894)
constexpr float kZeroF = 0.0f;                // 0x63ac64 (0x639c44)
constexpr float kSightSteps = 17.0f;          // 0x63d3f4 (0x63c3d4)

struct AttackConstants;  // battle.h

// The tables the functions read through the game's table pointers.
struct CombatContext {
    const BattleField* field = nullptr;
    const game::HeroTables* tables = nullptr;           // specialties, artifacts (WearsArtifact), creatures+constants (upgrades)
    const std::vector<CreatureStats>* creatures = nullptr;  // [0x6747b0] (0x6737d0) in the image's layout
    const std::vector<game::SpellInfo>* spells = nullptr;   // [0x687fa8] (0x686fc8)
    const CombatConstants* constants = nullptr;
    const AttackConstants* attack = nullptr;  // the attack procedures' exe tables (battle.h)
    int32_t mapKind = 2;  // game +0x1f698: 0 RoE
    uint32_t now = 0;     // GameTime::get (timeGetTime) for the stacks the battle creates (army::initClean +0xfc)
};

// pH3Spell[spell].m_effect[mastery] / m_aiValue[mastery], unchecked: a mastery past expert reads the record's next
// fields (game::SpellEffectAt / SpellAiValueAt). nullopt: a read the original makes into a heap pointer.
inline std::optional<int32_t> MasteryEffect(const CombatContext& c, int32_t spell, int32_t mastery) {
    return game::SpellEffectAt(*c.spells, spell, mastery);
}
inline std::optional<int32_t> MasteryAiValue(const CombatContext& c, int32_t spell, int32_t mastery) {
    return game::SpellAiValueAt(*c.spells, spell, mastery);
}

// army::getControllingSide GOG 0x440140 [H3API GetSide]: the side, flipped while hypnotized (spell 60).
int32_t ControllingSide(const BattleStack& s);
// army::getController GOG 0x442690 (H3CombatCreature::GetOwner): the controlling side's hero.
const game::HeroState* Controller(const BattleStack& s, const BattleField& f);
// army::getOwner GOG 0x4426d0: the real (owning) side's hero.
const game::HeroState* Owner(const BattleStack& s, const BattleField& f);
// army::getSecondGridIndex GOG 0x4466a0: position + (orientation ? 1 : -1) for a double-wide stack, else position.
int32_t SecondHex(const BattleStack& s);

// hero::getCombatSpeedBonus GOG 0x4e5aa0: the Necklace of Swiftness (97) and the Ring of the Wayfarer (69) +1 each,
// the Cape of Velocity (99) +2, the speed specialty (type 5) +2. nullopt: a hero id past the specialty table (the
// original reads the exe data after it).
std::optional<int32_t> CombatSpeedBonus(const game::HeroState& h, const CombatContext& c);
// hero::getHitPointBonus GOG 0x4e5b80 (creature): the Ring of Vitality (94) 1, the Ring of Life (95) +1, the Vial of
// Lifeblood (96) +2, the Elixir of Life (131) a quarter of a living creature's hit points. nullopt: a creature past the
// table.
std::optional<int32_t> HitPointBonus(const game::HeroState& h, int32_t creature, const CombatContext& c);
// hero::applyCreatureStatBonuses(creature, info): primary attack/defense (clamped 0..99), the Vial of Dragon Blood
// (+5 to dragons), the creature specialties (by level: ceil(base * 0.05 * (level / (creature level + 1))) for attack
// and defense, +1 speed; static: attack/defense/damage, Xeron +1 speed), the dragon specialty, speed artifacts and
// specialty, hit point artifacts and the Elixir of Life. nullopt (not reproduced): a creature-level specialty for a
// creature of level -1 (division by zero).
std::optional<bool> ApplyCreatureStatBonuses(const game::HeroState& h, int32_t creature, CreatureStats& info,
                                             const CombatContext& c);

// akCreatureTypeTraits[type] as the original reads it unchecked (UI round 22): the table's record for 0..size-1, else
// the exe's row (game::CreatureRowAt: the windows around the table, the constant data, the static blocks; the string
// fields are the exe's pointers, as the image's copy holds them). nullopt: unknown memory (refused).
std::optional<CreatureStats> CreatureStatsAt(const CombatContext& c, int32_t type);

// army::initClean: the resource handles, spells, deque and clone links reset, the time stamp (now: GameTime::get).
// The aura vectors it empties are the caller's (StackLinks).
void InitCleanStack(BattleStack& s, uint32_t now);
// army::initialize(type, count, hero, side, sideIndex, position) after army::initClean (now: GameTime::get).
// nullopt (not reproduced): ApplyCreatureStatBonuses refused, or a creature town outside -1..8 (the native terrain
// table is read past its end), or a type whose row is unknown memory (CreatureStatsAt). A type outside the table copies
// the exe's row (UI round 22).
std::optional<bool> InitializeStack(BattleStack& s, int32_t type, int32_t count, const game::HeroState* hero,
                                    int32_t side, int32_t sideIndex, int32_t position, uint32_t now,
                                    const CombatContext& c);
// army::init(..., slotIndex): InitializeStack, then the grid cells for a position 0..186 (army::addAura is not ported:
// the caller runs the unicorn aura step), the slot and the retaliations (griffins 2, royal griffins 5000, plus
// counterstrike; siege weapons 0). field: the grid cells are written into it.
std::optional<bool> InitStack(BattleStack& s, int32_t type, int32_t count, const game::HeroState* hero, int32_t side,
                              int32_t sideIndex, int32_t position, int32_t slotIndex, uint32_t now, BattleField& field,
                              const CombatContext& c);

// army::setLuck(hero, group, town, enemyHero, enemyGroup, specialTerrain): 0 if either hero wears the Hourglass of the
// Evil Hour (85) or specialTerrain is 2; otherwise armyGroup::getLuck (groupLuck, nullopt without a group) plus
// Fortune minus Misfortune, +2 for Stronghold/Fortress/Conflux creatures on clover fields (5); Halflings (138) at
// least 1.
void SetLuck(BattleStack& s, const game::HeroState* hero, std::optional<int32_t> groupLuck,
             const game::HeroState* enemyHero, int32_t specialTerrain, const CombatContext& c);
// army::setMorale(..., specialTerrain, _): 0 with specialTerrain 2 or for creatures without morale; otherwise
// armyGroup::getMorale (groupMorale) plus Mirth minus Sorrow, holy ground (3) / evil fog (4) +-1 by alignment,
// Minotaurs (78, 79) at least 1, and the Spirit of Oppression (84) on either hero caps it at 0.
void SetMorale(BattleStack& s, const game::HeroState* hero, std::optional<int32_t> groupMorale,
               const game::HeroState* enemyHero, int32_t specialTerrain, const CombatContext& c);

}  // namespace h3::combat
