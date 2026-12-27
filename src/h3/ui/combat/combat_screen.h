#pragma once
// The battlefield's picture: the combat manager's drawing state and resources, and the compositor that draws the
// background, the hex grid and its shading, the obstacles, the siege walls and towers, the heroes and their flags,
// the stacks with their count boxes and spell overlays. Reference: the original English GOG exe (GOG addresses;
// homm3-decomp drawing.cpp, army.cpp, cmbtmgr.cpp, read first, then the asm and Diff_CombatScreen):
//  - combatManager::resetLimitCreature 0x493710, updateCombatArea 0x493780 (and its rectangle overload inlined),
//    setupGridForArmy 0x4937d0, updateGrid 0x493930, drawBackground 0x493cf0, updateMouseGrid 0x493ea0 / 0x494390,
//    drawFrame 0x494440 (drawObstacleAt and drawDeadOccupants inlined), drawWallAt 0x494c20, drawOccupant 0x494f40,
//    drawArcher 0x495090, drawCreature 0x4951b0, drawCombatHero 0x4952b0, drawSpellEffect 0x4953b0,
//    drawSpriteObject 0x495500, drawCreatureAndHeroSubwindows 0x495650 (the window's part: CombatWindowHost),
//    drawObstacle 0x495730, drawWall 0x4957b0, drawObject 0x4958e0, drawMoatOverlay 0x495a10, computeMaxExtent
//    0x495bf0, computeExtent 0x495f50;
//  - combatManager::loadIcons 0x463370 and freeIcons 0x463500, open's bitmaps (0x462a20), initializeArchers' sprites
//    0x466c50, the obstacles' sprites (setupAndLoadObstacles 0x466290, castSpell's walls and mines);
//  - army::loadResources 0x43d9f0 (the sprites, the frame traits and the image height; the samples are the host's),
//    army::drawToBuffer 0x43e140 (computeKarma inlined), army::midX 0x446660 and its inline topY/midY/bottomY/frontX;
//  - TPalette16::AdjustSaturation 0x522a10 and Gray 0x522d50 (h3/res/hsv.h), Cycle 0x522950;
//  - the idle animations: combatManager::doAnimations 0x474040, cycleCombatScreen 0x4960d0 (markCreatureEffect and
//    army::isInAreaHighlight inlined);
//  - the animation primitives: army::setupAnimation 0x446830, army::playAnimation 0x446940,
//    combatManager::loadSpellEffect 0x5a92f0, spellEffect(effect, army, delay, wince) 0x496840 and spellEffect(effect,
//    hex, delay, leaveLastFrame) 0x496a10 (playImmEffect is the host's).
// The logic state (stacks, cells, obstacles, walls, heroes' frames, flags) is h3::combat::Battle; this holds what
// only the screen has: the loaded pictures, the three saved screens, the grid shades last drawn, the drawing extent.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/combat/siege.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"
#include "h3/game/database.h"
#include "h3/res/exe_image.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/window.h"

namespace h3::combat {
struct StartConstants;
}  // namespace h3::combat

namespace h3::ui {

// SLimitData (min x, min y, max x, max y; inclusive).
struct CombatLimits {
    int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;
    int32_t Width() const { return maxX - minX + 1; }
    int32_t Height() const { return maxY - minY + 1; }
    bool Intersects(const CombatLimits& o) const {
        return minX <= o.maxX && maxX >= o.minX && minY <= o.maxY && maxY >= o.minY;
    }
    bool Empty() const { return maxX < minX || maxY < minY; }
    void Clip(const CombatLimits& o);
    void Include(const CombatLimits& o);
    bool operator==(const CombatLimits& o) const {
        return minX == o.minX && minY == o.minY && maxX == o.maxX && maxY == o.maxY;
    }
};
// heroWindowManager::s_nullLimits (an empty rectangle every Include widens), combatManager::s_combatAreaLimits and
// s_gridAreaLimits (static initialisers in the original).
constexpr CombatLimits kNullLimits{799, 599, 0, 0};
constexpr CombatLimits kCombatAreaLimits{0, 0, 799, 555};
constexpr CombatLimits kGridAreaLimits{58, 86, 740, 557};

// The draw priorities of drawFrame's passes (army +0x08 holds a stack's).
enum CombatDrawPriority : int32_t {
    kDrawWall = 0, kDrawCorpse = 1, kDrawObstacle = 2, kDrawSinglePass = 7, kDrawAny = 8
};
// The wall sections (s_wallTraits' rows per town).
enum WallSection : int32_t {
    kWallDoor = 0, kWallDoorRope = 1, kWallMoat = 2, kWallMoatLip = 3, kWallBack = 4, kWallUpperTower = 5,
    kWallUpper = 6, kWallUpperButtress = 7, kWallMidUpper = 8, kWallGate = 9, kWallMidLower = 10,
    kWallLowerButtress = 11, kWallLower = 12, kWallLowerTower = 13, kWallMainBuilding = 14,
    kWallMainBuildingCover = 15, kWallLowerTowerCover = 16, kWallUpperTowerCover = 17, kWallSections = 18
};
// The obstacle shapes in one list: s_obstacleInfo[91], then s_quicksandInfo, s_landMineInfo and
// s_wallObstacleInfo[5] (force field 2 and 3 hexes, their advanced pictures, the fire wall).
constexpr int32_t kShapeQuicksand = 91, kShapeLandMine = 92, kShapeWalls = 93, kShapeCount = 98;
// The sizes of the screen's exe tables.
constexpr int32_t kCombatTowns = content::IdTraits<content::TownType>::kOriginalCount;  // 9: rows by town type
constexpr int32_t kArrowTowers = 3;          // the siege's arrow towers (Battle::towers, their archers)
constexpr int32_t kMagicBackgrounds = 10;    // one per special terrain (combat::kSpecialNone..kSpecialMagicClouds)
constexpr int32_t kTerrainBackgrounds = 30;  // by terrain * 3 + trees
constexpr int32_t kMagicAnimations = content::IdTraits<content::MagicAnimation>::kOriginalCount;  // 83
// SpellEffect::flags: bits 0..3 the placement over a stack (EffectPlacement), bit 8 drawn translucent.
constexpr uint32_t kEffectPlacementMask = 0xf;
// Over a stack: its bottom, middle, top or front; over a hex also kPlaceCell (the fire walls, the land mine).
enum EffectPlacement : uint32_t { kPlaceBottom = 0, kPlaceMiddle = 1, kPlaceTop = 2, kPlaceFront = 3, kPlaceCell = 4 };
// The heroes' animation sequences (Battle::heroFrameType): idle, fidget, the bad and the good reaction, the cast.
enum HeroSequence : int32_t { kHeroIdle = 0, kHeroFidget = 1, kHeroDoh = 2, kHeroYeah = 3, kHeroCast = 4 };
constexpr int32_t kHeroFidgetDelay = 4500;  // ms an idle hero waits before it fidgets
constexpr int32_t kPlayerColors = content::IdTraits<content::PlayerColor>::kOriginalCount;  // 8
// Battle::redraw's blocks after the creatures' [2][20]: the heroes [2], their flags [2], the arrow towers [3].
constexpr int32_t kRedrawHero = combat::kSides * combat::kSideStacks;  // 40
constexpr int32_t kRedrawFlag = kRedrawHero + combat::kSides;            // 42
constexpr int32_t kRedrawArcher = kRedrawFlag + combat::kSides;          // 44

// The exe tables the screen reads (ENG addresses; GOG through the map; Rus() not verified).
struct CombatScreenExeData {
    uint32_t heroSprites = 0x63bd40;     // g_combatHeroSprites[9][2] (0x10: def name, cast x, y, frame)
    uint32_t obstacles = 0x63c7c8;       // s_obstacleInfo[91] (0x14: masks, min row, width, count, underlay, cells, name)
    uint32_t quicksand = 0x63cee8;       // s_quicksandInfo, s_landMineInfo, s_wallObstacleInfo[5] (contiguous)
    uint32_t overlays = 0x63bec0;        // s_elevationOverlay[34] (0x44: +4 x, +8 y, +0x40 name)
    uint32_t moat = 0x63bce8;            // g_moatHexes[11], g_innerMoatHexes[11] at +0xc
    uint32_t spellEffects = 0x641e18;    // g_spellEffectTraits[83] (0xc: def name, name, flags)
    uint32_t speedMod = 0x63cf7c;        // s_combatSpeedMod[3]
    uint32_t archers = 0x63cf88;         // s_archerTraits[9] (0x20: creature, x/y three times, missile name)
    uint32_t siegeNames = 0x63d2a0;      // char*[9]: the siege backgrounds by town
    uint32_t magicNames = 0x63d2c8;      // char*[10]: by magic terrain
    uint32_t terrainNames = 0x63d2f0;    // char*[30]: by terrain * 3 + trees
    // UI round 22: g_monFrameInfo[150] (0x54 each, .bss: CRANIM.TXT's rows, GOG 0x6998e0) and the Victor library's
    // g_victorTiffIfdTemplate (.data, 0xea bytes no code writes; GOG 0x68d518), where g_monFrameInfo[-596] lies.
    // RUS: not located (0: such types refused).
    uint32_t monFrameInfo = 0x699930;
    uint32_t victorTiffIfd = 0x68d568;
    static CombatScreenExeData Rus();
};

struct CombatScreenTables {
    std::array<std::array<std::string, 2>, kCombatTowns> heroSprites;  // by town type, sex
    struct HeroCast {
        int32_t x = 0, y = 0, frame = 0;  // the cast point (m_castX, m_castY) and the cast sequence's spell frame
    };
    std::array<std::array<HeroCast, 2>, kCombatTowns> heroCast;
    struct Shape {
        uint8_t minRow = 0, underlay = 0;
        std::string sprite;
    };
    std::array<Shape, kShapeCount> shapes;
    struct Overlay {
        int32_t x = 0, y = 0;
        std::string name;
    };
    std::array<Overlay, 34> overlays;
    std::array<uint8_t, combat::kHexRows> moat{}, innerMoat{};
    struct SpellEffect {
        std::string sprite;
        std::string name;    // the Immersion (force feedback) effect
        uint32_t flags = 0;  // bits 0..3 the placement over a stack, bit 8 drawn translucent
    };
    std::array<SpellEffect, kMagicAnimations> spellEffects;
    std::array<float, 3> speedMod{};
    std::array<std::string, kCombatTowns> archerMissiles;
    std::array<int32_t, kCombatTowns> archerTypes{};
    std::array<std::string, kCombatTowns> siegeNames;
    std::array<std::string, kMagicBackgrounds> magicNames;
    std::array<std::string, kTerrainBackgrounds> terrainNames;
    // UI round 22: army::loadResources copies g_monFrameInfo[type] unchecked; the bytes a type outside 0..149 reads
    // where the exe holds data no code writes (the Victor TIFF IFD template: type -596). Empty: refused.
    uint32_t monFrameInfo = 0, victorTiffIfd = 0;
    std::vector<uint8_t> victorTiffIfdBytes;
};
constexpr uint32_t kVictorTiffIfdSize = 0xea, kMonFrameInfoSize = 0x54;
constexpr int32_t kMonFrameInfoRows = 150;  // g_monFrameInfo[150]
// g_monFrameInfo[type]'s 0x54 bytes for a type outside the table as the original reads them (the pointer
// arithmetic's 32-bit wrap): inside the Victor TIFF IFD template, else nullptr (unknown memory: refused). UI round 22.
const uint8_t* MonFrameInfoOutside(const CombatScreenTables& t, int32_t type);
// The exe address of an obstacle shape (the image's TObstacleInfo*).
uint32_t ShapeAddress(const CombatScreenExeData& d, int32_t shape);
bool LoadCombatScreenTables(const res::ExeImage& exe, const CombatScreenExeData& d, CombatScreenTables& out);

// The battle display preferences (configStruct +0x64 show grid, +0x68 show the mouse hex, +0x6c shade level, +0x70
// army info level, +0x94 combat speed).
struct CombatScreen;
struct CombatDisplayPrefs {
    int32_t showGrid = 0, showMouseHex = 0, shadeLevel = 0, armyInfoLevel = 0, speed = 0;
};

// s_combatSpeedMod[g_config.m_combatSpeed]: the factor of the battle's delays. With SoD_SP loaded its ten speeds (the
// 18 references to the table moved to SoD_SP.dll +0x5a02c). nullopt: outside the table (indexed unchecked).
std::optional<float> CombatSpeedFactor(const CombatScreen& s);
int32_t ShownCombatSpeed(const CombatScreen& s);  // the preference, or the watched replay's

// What the drawing calls outside the battlefield: the combat window's chat line and its six info panels.
class CombatWindowHost {
public:
    virtual ~CombatWindowHost() = default;
    virtual bool ChatChanged() { return false; }  // g_chatMan.chatChanged()
    virtual CombatLimits ChatRect() { return {}; }  // m_chatWidget's x, y, width, height (as min x, min y, w, h)
    virtual void DrawChatText() {}                // TCombatWindow::drawChatText(0)
    virtual void DrawSubwindows() {}              // drawCreatureAndHeroSubwindows
};

// The data the screen and the stacks' pictures need (game tables).
struct CombatScreenData {
    const CombatScreenTables* tables = nullptr;
    const game::GameDatabase* db = nullptr;  // creatures (def names, flags), animations, walls, heroes, classes, spells
    // UI round 22: the creature rows past the table (game::CreatureInfoAt: a hacked army's type outside 0..149 reads
    // the exe's row for its DEF and sample prefix). Unset: such stacks refused.
    const game::HeroTables* heroTables = nullptr;
    int32_t mapKind = 0;                     // g_game->m_gameVersion (0 RoE, 1 AB, 2 SoD)
    // oor-close-siege: the model of the rows past the class table (combat::HeroSpriteRead). Unset: a hero class
    // outside 0..17 is refused.
    const combat::StartConstants* start = nullptr;
};

// The screen part of the combat manager.
struct CombatScreen {
    Ui* ui = nullptr;
    CombatWindowHost* window = nullptr;
    CombatScreenData data;
    CombatDisplayPrefs prefs;

    // The pictures (combatManager: +0x13d54 CmNumWin.pcx, +0x13ff4 ccellgrd.pcx, +0x13ff8 ccellshd.pcx, +0x13df8
    // m_wallImages[18][5], +0x5404 the heroes' sprites, +0x540c their flags; the stacks' +0x164 / +0x168, the
    // obstacles' +0x00, the archers' +0x04 / +0x08).
    res::Pcx8Resource* numBox = nullptr;
    res::Pcx8Resource* cellGrid = nullptr;
    res::Pcx8Resource* cellShadow = nullptr;
    std::array<std::array<res::Pcx8Resource*, 5>, kWallSections> wallImages{};
    std::array<res::Def*, combat::kSides> heroSprites{}, flagSprites{};
    std::array<std::array<res::Def*, combat::kStacksPerSide>, combat::kSides> stackSprites{}, missileSprites{};
    std::vector<res::Def*> obstacleSprites;  // parallel to Battle::obstacles
    std::array<res::Def*, kArrowTowers> archerSprites{}, archerMissiles{};
    res::Def* powSprite = nullptr;            // +0x132e8: the spell effect playing over the marked stacks
    int32_t powSpellEffect = -1;              // +0x132ec
    int32_t powFrameIndex = 0;                // +0x132f0

    // The saved screens (+0x53ac the battlefield before the grid, 683 x 472 from (58, 86); +0x53b0 after it, the
    // whole screen; +0x53b4 the cells under the mouse shade, 19 cells of 45 x 52).
    std::unique_ptr<Bitmap16> preGrid, postGrid, mouseBackground;
    int32_t backgroundDrawn = 0;               // +0x53b8
    std::array<uint8_t, combat::kHexCount> lastDrawGridShade{};  // +0x4c (the current one: Battle::gridShade)
    int32_t combatShowIt = 0;                  // +0x13300
    // The drawing extent (+0x13d2c save the biggest extent, +0x13d30 limit to the extent, +0x13d34 compute only,
    // +0x13d38 the extent).
    uint8_t saveBiggestExtent = 0;
    int32_t limitToExtent = 0, computeExtentOnly = 0;
    CombatLimits extent = kNullLimits;
    CombatLimits vanishArea;  // makeCreaturesVanish's x, y, width, height (as min x, min y, width, height)
    std::array<CombatLimits, combat::kSides> heroLimits{}, flagLimits{};  // +0x541c, +0x543c

    // Globals: g_combatGridPosted 0x6969d4, g_processingCombatAction 0x6989ec, g_walkingYMod 0x693858, and
    // updateMouseGrid's statics (lastMouseGridIndex 0x6772d8, oldHexes 0x6969b8).
    int32_t gridPosted = 0;
    int32_t processingAction = 0;
    int32_t walkingYMod = 0;
    int32_t lastMouseGridIndex = -1;
    std::vector<int32_t> oldMouseHexes;
    res::Font* tinyFont = nullptr;  // g_tinyFont 0x698a04 (tiny.fnt, loaded at startup)
    res::Palette16* systemPalette = nullptr;     // g_systemPalette, cycled by the animations (the Ui's, writable)
    std::array<uint8_t, kPlayerColors> localHumanPlayers{};  // game::isLocalHuman(player) for the heroes' reactions
    int32_t remoteOn = 0;                        // g_remoteOn: safeRandom's network branch (the clock)
    std::function<void()> pollSound;             // pollSound (the host's)
    std::function<void(const char*)> immersion;  // playImmEffect(name, 1) (force feedback; the host's)
    // army::playSample GOG 0x43d540 (id) (the host's)
    std::function<void(combat::StackRef, int32_t)> playSample;
    // loadPlaySample GOG 0x59a470 (name) (the host's; a handle)
    std::function<int32_t(const char*)> playSound;
    // waitEndSample GOG 0x59a4c0 (handle, -1)
    std::function<void(int32_t)> waitSound;
    // launchSample GOG 0x59a590 (name, -1, 3) (the host's; HD.Option.AsyncSounds' attackWall hit sample)
    std::function<void(const char*)> launchSound;
    // Block B1 part 1b (HD.UI.Ext.CombatMgr bit 2, ui/combat/hd_hover.h): HD's reach shadow CCNSShd.pcx (HD_SOD
    // 0x01119d5c, loaded at the first use; HD keeps it for the process, ours per battle) and setupGridForArmy on the
    // battle's own search for the reach display (the combat manager's).
    res::Pcx8Resource* hdReachShadow = nullptr;
    std::function<std::optional<bool>(combat::StackRef)> hdSetupGrid;
    // What the port does not reproduce (reads outside the original's arrays, null pictures it would dereference):
    // counted, the drawing step skipped.
    int32_t refused = 0;
    int32_t refusedAt = 0;  // the source line of the first
    const char* refusedFile = nullptr;  // ... and its file (h3_game logs both when the battle stops)
};

// The town whose combat hero picture g_combatHeroSprites[town][sex] the side's hero gets (loadIcons, castSpell's cast
// point): akHeroClassTraits[class].m_townType - the database's for the 18 classes, the model's (StartConstants) for a
// class outside them whose row names a town 0..8 (the same picture the original reads). nullopt: a hero id or sex
// outside the table, or a class whose picture lies past the 9 x 2 records (its name a string of the exe's data, or a
// read of run-time memory or a fault: not reproduced on the screen).
std::optional<int32_t> CombatHeroTown(const CombatScreen& s, const game::HeroState& h);
// The picture's record by name (QR1-T11a): a town 0..8's from the tables, and for a class whose town lies past the
// 9 x 2 records the record the original reads there (combat::HeroSpriteRecordRead: a fixed string of the exe - another
// hero's picture, a spell animation, an obstacle - and its cast words when fixed too). nullopt: no such record (the
// hero id or sex outside the table, a read of run-time memory or a fault).
struct CombatHeroSprite {
    std::string name;
    std::optional<CombatScreenTables::HeroCast> cast;
};
std::optional<CombatHeroSprite> CombatHeroSpriteOf(const CombatScreen& s, const game::HeroState& h);
// open's bitmaps, then loadIcons (the grid pictures, a siege's walls, the heroes and their flags in the players'
// colours), the archers' sprites and every stack's (army::loadResources) and obstacle's. A visible battle only.
void OpenCombatScreen(CombatScreen& s, combat::Battle& b);
// freeIcons and the stacks', obstacles' and archers' sprites.
void CloseCombatScreen(CombatScreen& s, combat::Battle& b);
// army::loadResources: the creature's frame traits (+0x110) and walk time (+0x68), its sprite and missile, the image
// height (+0x16c). Nothing in a quick combat.
void LoadStackResources(CombatScreen& s, combat::Battle& b, combat::StackRef r);
// initializeArchers' sprites (the archer records themselves: h3::combat::InitializeArchers).
void LoadArcherSprites(CombatScreen& s, const combat::Battle& b);
// An obstacle's sprite (the obstacle's shape names it).
void LoadObstacleSprite(CombatScreen& s, const combat::Battle& b, size_t obstacle);

void ResetLimitCreature(CombatScreen& s, combat::Battle& b);
void UpdateCombatArea(CombatScreen& s, const combat::Battle& b);
void UpdateCombatArea(CombatScreen& s, const combat::Battle& b, const CombatLimits& l);
// setupGridForArmy: the shades of the cells the stack can reach (3) or attack (1) and its own; nullopt: the search's.
std::optional<bool> SetupGridForArmy(CombatScreen& s, combat::Battle& b, combat::StackRef r,
                                     combat::CombatSearch& search, const combat::PathConstants& pk,
                                     const combat::CombatContext& c);
// updateGrid(postGridIsClean, setupGrid): the shaded and outlined cells drawn into the saved battlefield; whether
// anything changed. isComputerAction: the combat's isComputerAction() for the current stack.
std::optional<int32_t> UpdateGrid(CombatScreen& s, combat::Battle& b, bool postGridIsClean, bool setupGrid,
                                  bool isComputerAction, combat::CombatSearch& search,
                                  const combat::PathConstants& pk, const combat::CombatContext& c);
void DrawBackground(CombatScreen& s, combat::Battle& b);
void UpdateMouseGrid(CombatScreen& s, combat::Battle& b, int32_t newIndex, const std::vector<int32_t>& hexes,
                     bool forceUpdate);
void UpdateMouseGrid(CombatScreen& s, combat::Battle& b, int32_t newIndex, bool allowDuringAction);
// markAreaHighlights GOG 0x59f8a0 (spell, mastery, hex): an area spell's hover over the hex - markAreaEffect's stacks
// (Frost Ring, Fireball, Inferno, Meteor Shower, Berserk) marked; every stack that is not immobilized and on which the
// spell works for the acting side (validSpellTargetArmy) gets its area highlight (army::setInsideAreaEffect: +0x4f1,
// the redraw mark and, when set, the fidget or wait sequence); with Show Combat Mouse Hex the area's cells (Berserk
// markBerserkAreaEffect's radius by mastery; Inferno radius 2; Frost Ring without the centre) less those whose stack is
// not highlighted go to updateMouseGrid; clearEffects; drawFrame(1, 1, 0, 0, 1, 0) when anything changed. nullopt:
// not reproduced (a stack index past the effected table, the area's refusals).
std::optional<bool> MarkAreaHighlights(CombatScreen& s, combat::Battle& b, int32_t spell, int32_t mastery, int32_t hex,
                                       const combat::CombatContext& c);
void DrawFrame(CombatScreen& s, combat::Battle& b, bool update, bool limitCreatureEffect, bool limitDraw,
               int32_t delay, bool refreshBackground, bool doDelayTil);
void ComputeMaxExtent(CombatScreen& s, combat::Battle& b);
// H3.CombatAnimation's times of the stacks' last steps (side * 21 + slot; process-wide, never cleared).
std::array<uint32_t, combat::kSides * combat::kStacksPerSide>& WaitingStackTimes();

// combatManager::cycleCombatScreen 0x4960d0: one frame of the idle animations - the flags wave, stacks start or go on
// fidgeting (the game's RNG: random(0, 100) per frame of a fidgeting stack, a random delay before the next), the
// heroes fidget or react, the obstacles animate, the palette's colours 96..103 and 112..119 cycle - drawn limited to
// the marked creatures' extent. doAnimations 0x474040: the sound poll and the two frame timers (g_timers[0], [8]).
// false: not reproduced (a sprite without frames).
bool CycleCombatScreen(CombatScreen& s, combat::Battle& b, Random& rng);
bool DoAnimations(CombatScreen& s, combat::Battle& b, Random& rng);
// army::setupAnimation 0x446830: the battlefield without the stack saved (the stack's extent first), the screen
// becomes the saved battlefield (backgroundDrawn 0).
void SetupAnimation(CombatScreen& s, combat::Battle& b, combat::StackRef r);
// army::playAnimation(sequence, frames, start) 0x446940: the frames drawn one by one over the stack's growing extent
// (17 pixels wider each side), paced by g_timers[0] (the walk cycle time over the walk frames, else 100 ms, times
// the speed). frames -1: to the sequence's end. false: not reproduced.
bool PlayAnimation(CombatScreen& s, combat::Battle& b, combat::StackRef r, int32_t sequence, int32_t frames,
                   int32_t startFrame);
// combatManager::loadSpellEffect 0x5a92f0: the effect's sprite (-1 releases it).
res::Def* LoadSpellEffect(CombatScreen& s, int32_t effect);
// combatManager::spellEffect(effect, army, delay, wince) 0x496840: the effect over the stack (wincing first) and
// spellEffect(effect, hex, delay, leaveLastFrame) 0x496a10: the effect at a hex. false: not reproduced.
bool SpellEffectOnStack(CombatScreen& s, combat::Battle& b, int32_t effect, combat::StackRef target, int32_t delay,
                        bool wince);
bool SpellEffectOnHex(CombatScreen& s, combat::Battle& b, int32_t effect, int32_t hex, int32_t delay,
                      bool leaveLastFrame);
// army::drawToBuffer(x, y, numBoxOnly).
void DrawStack(CombatScreen& s, combat::Battle& b, combat::StackRef r, int32_t x, int32_t y, bool numBoxOnly);

// The visible sequences inside the battle's logic (combat_sequences, called through the combat view):
//  - combatManager::powEffect 0x468990: PowFrames, its frames before the post-pow spells (each stack hit or attacking
//    gets its next sequence: the attack frame type, death, defend or wince; the range sequences run out; the effect
//    over the stacks showing it; drawn limited to the marked creatures), PowSettle, the sequences run to their end
//    after them;
//  - army::fly 0x4b4a40: FlyFrames, the flap loop between two cells;
//  - combatManager::lowerDoor 0x4671c0 and raiseDoor (inlined in testRaiseDoor 0x4672e0): DoorFrames;
//  - combatManager::resurrect 0x5a7560: ResurrectFrames, the effect with the death sequence backwards.
// false: not reproduced (a null sprite the original reads).
bool PowFrames(CombatScreen& s, combat::Battle& b, int32_t effect, bool resetLimit);
bool PowSettle(CombatScreen& s, combat::Battle& b, bool resetLimit);
bool FlyFrames(CombatScreen& s, combat::Battle& b, combat::StackRef r, int32_t dest);
void DoorFrames(CombatScreen& s, combat::Battle& b, bool lower, int32_t* siegeKind);
bool ResurrectFrames(CombatScreen& s, combat::Battle& b, combat::StackRef r, int32_t effect);
// A shot (combat_missiles.cpp): combatManager::getMissileStartingPosition 0x469880 (info: the shooter's SMonFrameInfo),
// then ShootMissile, ShootAnimatedMissile and AnimateMissile (each claims its original at its definition; the rays'
// doBolt is DoBolt, combat_bolts.cpp).
void MissileStart(const uint8_t* info, int32_t x, int32_t y, int32_t facing, int32_t destX, int32_t destY,
                  const res::Def* missile, int32_t* startX, int32_t* startY, int32_t* armyDir, int32_t* missileFrame);
bool ShootMissile(CombatScreen& s, combat::Battle& b, int32_t startX, int32_t startY, int32_t destX, int32_t destY,
                  const float* angles, const res::Def& missile);
bool ShootAnimatedMissile(CombatScreen& s, combat::Battle& b, int32_t startX, int32_t startY, int32_t destX,
                          int32_t destY, int32_t count, const float* angles, const char* const* names);
bool AnimateMissile(CombatScreen& s, combat::Battle& b, combat::StackRef self, combat::StackRef target, Random& rng);
// combatManager::keepAttack GOG 0x465ad0's frames (BattleView::TowerShotStart / TowerShotEnd): info is
// g_monFrameInfo[the archer's creature] (0x54 bytes); armyDir and delay carry from the start to the end.
bool TowerShotStart(CombatScreen& s, combat::Battle& b, int32_t archer, combat::StackRef target, const uint8_t* info,
                    int32_t& armyDir, int32_t& delay);
bool TowerShotEnd(CombatScreen& s, combat::Battle& b, int32_t archer, int32_t armyDir, int32_t delay);
// army::castSpell GOG 0x448260's frames (BattleView::CreatureCastFrames).
bool CreatureCastFrames(CombatScreen& s, combat::Battle& b, combat::StackRef self, int32_t dx, int32_t dy);
// combatManager::shootBallisticMissile GOG 0x467a00: the catapult's stone (army::attackWall's visible path) on an arc
// half the horizontal span high, (distance + 10) / 20 steps paced by the combat speed (x 100 ms); each step the missile
// drawn over the saved pixels, the union with the last step's rectangle shown (clipped to the combat area), then the
// pixels restored. Nothing in a hidden battle.
void ShootBallisticMissile(CombatScreen& s, const combat::Battle& b, int32_t startX, int32_t startY, int32_t destX,
                           int32_t destY, const res::Def& missile);
// army::attackWall(wall, levelsDestroyed) GOG 0x445fd0's visible path: the shooting pose and attack cycle, the stone's
// arc, the rock (levels 0) or the explosion over the section's impact point; damage() at the explosion's frame 5 when
// levels is not 0; shootWaited: the wait for the stack's shoot sample (before the hit sample's). false: not reproduced.
bool WallShotFrames(CombatScreen& s, combat::Battle& b, combat::StackRef self, int32_t wall, int32_t levels,
                    const std::function<void()>& damage, const std::function<void()>& shootWaited);
// combatManager::doBolt GOG 0x5a5c20 (combat_bolts.cpp): the bolt with its forks drawn into the screen segment by
// segment (the game's RNG wanders and forks it), paced by delay times the combat speed; handleResets: the pointer
// hidden around it and the acting stack's attack sequence run out after it. false: not reproduced.
// combatManager::resetBoltAngle GOG 0x5a5260's distorted angle (SBolt +0x3c): the angle plus the wobble
// (2.5 - progress) / 2.0 * ((distortMin + distortMax) / 200), the wobble rounded to a float first.
float DistortedBoltAngle(float angle, float progress, int32_t distortMin, int32_t distortMax);
bool DoBolt(CombatScreen& s, combat::Battle& b, Random& rng, bool handleResets, int32_t sourceX, int32_t sourceY,
            int32_t destX, int32_t destY, int32_t splitFrequency, int32_t maxSplitLength, int32_t startThickness,
            int32_t endThickness, int32_t color, int32_t distortMin, int32_t distortMax, int32_t segmentLength,
            int32_t distortAlways, int32_t delay);

// castSpell's visible parts (combat_spells.cpp; spells.cpp GOG addresses): the hero's cast frames before the spell
// (HeroCastStart, the cast point too) and after it (HeroCastEnd), showMassSpell 0x5a67c0's frames, Stone's and
// Bloodlust's tints, armageddon 0x5a4bc0's frames, the spells' missiles (combat::SpellMissileKind). false: not
// reproduced.
bool HeroCastStart(CombatScreen& s, combat::Battle& b, int32_t side, int32_t& castX, int32_t& castY);
bool HeroCastEnd(CombatScreen& s, combat::Battle& b, int32_t side);
bool MassSpellFrames(CombatScreen& s, combat::Battle& b, int32_t effect, bool wince);
bool TintFrames(CombatScreen& s, combat::Battle& b, const std::vector<combat::StackRef>& targets, bool red);
bool ArmageddonFrames(CombatScreen& s, combat::Battle& b, int32_t effect);
// combatManager::earthquake's visible parts (h3/combat/cast_spell's Earthquake calls them): EarthquakeShake (the pointer hidden, the screen grabbed into
// the saved battlefield and drawn back shifted by g_earthquakeShakeOffsets 0x642284, 3 x 15 steps of speed * 15 ms,
// then the battlefield saved anew and a frame) and EarthquakeBlast (SGEXPL.DEF over each wall hit, its frames paced
// by speed * 15 ms, the walls damaged at frame 5 through damage(i), a last frame).
bool EarthquakeShake(CombatScreen& s, combat::Battle& b);
bool EarthquakeBlast(CombatScreen& s, combat::Battle& b, const std::array<int32_t, combat::kWallTargetCount>& counts,
                     const std::function<void(int32_t)>& damage);
// army::rangeAttack GOG 0x43f620's clouds: GetSprite of the effect, its frames centred on the target's middle, each
// drawn by drawSpellEffect over a frame paced by delay, the combat area shown; a last frame; the sprite released.
bool CloudFrames(CombatScreen& s, combat::Battle& b, int32_t effect, combat::StackRef target, int32_t delay);
// combatManager::drawSpellEffect(sprite, frame, x, y, flipped, alpha) GOG 0x4953b0 (into the screen, within the extent).
int DrawEffectFrame(CombatScreen& s, const res::Def& sprite, int frame, int x, int y, bool flipped, bool alpha);
bool SpellMissile(CombatScreen& s, combat::Battle& b, int32_t kind, int32_t x, int32_t y, combat::StackRef target);
// Remove Obstacle's fizzle (castSpell): the extent of the obstacle drawn at the hex computed only (into the extent),
// the area saved as the fizzle's source; then (ObstacleFizzleEnd) a frame without it and the fizzle over the extent.
void ObstacleFizzleStart(CombatScreen& s, combat::Battle& b, int32_t hex);
// combatManager::drawObstacle GOG 0x495730 (m_cells[hex]): the obstacle through drawSpriteObject GOG 0x495500 under the
// screen's extent flags (the tests; ObstacleFizzleStart and the drawing call it inside).
int DrawObstacleOf(CombatScreen& s, const combat::Battle& b, int32_t hex);
void ObstacleFizzleEnd(CombatScreen& s, combat::Battle& b, int32_t effect);
// combatManager::makeCreaturesVanish GOG 0x466e00, the visible part around the cells' clearing: VanishStart marks the
// vanishing stacks (resetLimitCreature, markCreatureEffect) and keeps their extent; VanishEnd saves it as the fizzle's
// source, draws a frame limited to it and fizzles forward over speed * 150 ms.
void VanishStart(CombatScreen& s, combat::Battle& b);
void VanishEnd(CombatScreen& s, combat::Battle& b);
// combatManager::addArmy GOG 0x47a100's fizzle: the new stack marked, the extent saved, a frame, fizzleForwardX(75).
bool FizzleIn(CombatScreen& s, combat::Battle& b, combat::StackRef r);

// army::midX / topY / midY / bottomY / frontX.
int32_t StackMidX(const combat::Battle& b, const combat::BattleStack& st);
int32_t StackTopY(const combat::Battle& b, const combat::BattleStack& st);
int32_t StackMidY(const combat::Battle& b, const combat::BattleStack& st);
int32_t StackBottomY(const combat::Battle& b, const combat::BattleStack& st);
int32_t StackFrontX(const CombatScreen& s, const combat::Battle& b, const combat::BattleStack& st);

// The army record's drawing fields (homm3-decomp names; our BattleStack keeps the record's bytes).
namespace stackfield {
inline int32_t& DrawPriority(combat::BattleStack& st) { return st.state; }               // +0x08
inline uint8_t& ShowPowEffect(combat::BattleStack& st) { return st.fireShieldAnimation; } // +0x20
inline uint8_t& IsMoving(combat::BattleStack& st) { return st.skipCountDraw; }            // +0x30
inline uint8_t& NotHere(combat::BattleStack& st) { return st.unk31; }                     // +0x31
inline int32_t& FrameType(combat::BattleStack& st) { return st.animation; }               // +0x3c
inline int32_t& FrameIndex(combat::BattleStack& st) { return st.animationFrame; }         // +0x40
inline int32_t& WalkDirection(combat::BattleStack& st) { return st.unk48; }               // +0x48
inline int32_t& CountOverride(combat::BattleStack& st) { return st.previousCount; }       // +0x50
inline int32_t& YSpecialMod(combat::BattleStack& st) { return st.yOffset; }               // +0x100
inline int32_t& XSpecialMod(combat::BattleStack& st) { return st.xOffset; }               // +0x104
inline uint32_t& ImageHeight(combat::BattleStack& st) { return st.resources[2]; }         // +0x16c
inline uint8_t& AreaEffectTarget(combat::BattleStack& st) { return st.highlightContour; }  // +0x4f1
inline uint8_t& ShowAttackFrames(combat::BattleStack& st) { return st.attackedAlready; }      // +0x00
inline uint8_t& ShowRangeFrames(combat::BattleStack& st) { return st.unk01[0]; }              // +0x01
inline int8_t& AttackFrameType(combat::BattleStack& st) { return reinterpret_cast<int8_t&>(st.unk01[1]); }  // +0x02
inline int8_t& NextFrameType(combat::BattleStack& st) { return reinterpret_cast<int8_t&>(st.unk01[2]); }    // +0x03
int8_t RemainingFrames(const combat::BattleStack& st);                                    // +0x04 (a byte)
void SetRemainingFrames(combat::BattleStack& st, int8_t v);
int32_t PowSequenceComplete(const combat::BattleStack& st);                               // +0x108
void SetPowSequenceComplete(combat::BattleStack& st, int32_t v);
int32_t FrameInfo(const combat::BattleStack& st, uint32_t offset);  // army +0x110 (SMonFrameInfo) + offset
float PaletteEffect(const combat::BattleStack& st);                                       // +0x450
void SetPaletteEffect(combat::BattleStack& st, float v);
int32_t ExtraCountX(const combat::BattleStack& st);                                       // +0x110 +0x3c
}  // namespace stackfield

}  // namespace h3::ui
