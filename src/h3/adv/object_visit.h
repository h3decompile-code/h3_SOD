#pragma once
// The visits of the adventure map's objects: advManager::dispatchEvent 0x4a84f0 (ENG 0x4a8160) and the handlers of
// src/events.cpp it calls or inlines. Reference is the original English GOG exe (ENG HD addresses in parentheses);
// ported from homm3-decomp's source (src/events.cpp, hero.cpp, mapcell.cpp), checked against the instructions and the
// diff test Diff_ObjectVisits (tests/difftest/diff_object_visit.cpp: synthetic visits on the test maps, the image's
// dispatchEvent against ours with the whole game compared).
//
// A human player's dialogs become recorded choices: every normalDialog is appended to VisitWorld::dialogs and
// VisitWorld::answer gives what the window manager's m_dialogReturn holds after it (the AI path shows none).
//
// The arms ported so far (object type: handler, GOG address):
//  - the primary-skill visitors: Arena 4 (0x49e7d0), Marletto Tower 23 (0x4a2050), Garden of Revelation 32
//    (0x4a2710), Mercenary Camp 51 (0x4a38b0), Star Axis 61 (0x4a3dc0), Library 41 (0x4a3280), School of Magic 47
//    (0x4a33e0), School of War 107 (0x4a7a40);
//  - the luck, morale and movement boosts: Buoy 11, Swan Pond 14, Faerie Ring 28, Mermaid 52 (inlined),
//    Fountain of Fortune 30 (0x4a2480), Fountain of Youth 31 (0x4a25f0), Idol of Fortune 38 (0x4a12f0), Oasis 56
//    (0x4a3ca0), Rally Flag 64 (0x4a44c0), Temple 96 (0x4a6200), Watering Hole 110 (0x4a7ea0), Stables 94 (0x4a60a0),
//    Magic Spring 48 (0x4a3590), Magic Well 49 (0x4a3730);
//  - the resource sources: Lean-To 39 (0x4a31a0), Mystical Garden 55 (0x4a3bc0), Water Wheel 109 (0x4a7de0),
//    Windmill 112 (0x4a7fc0);
//  - the keymasters: Keymaster's Tent 10 (inlined), Border Gate 212 (inlined), the visitor of a Border Guard 9 that
//    may not pass;
//  - the objects that only speak to a human: Eye of the Magi 27, Sanctuary 80, Monolith exit 44, Sign 91 and the
//    others listed with DispatchEvent.
// The other object types are refused (kNotReproduced) until their handlers are ported.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/adv/adv_spells.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_town_visit.h"
#include "h3/adv/hero_context.h"
#include "h3/adv/puzzle.h"
#include "h3/adv/recorded_dialog.h"
#include "h3/adv/ownership.h"
#include "h3/combat/auto_combat.h"
#include "h3/content/ids.h"
#include "h3/combat/battle_end.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/victory.h"
#include "h3/map/newmap.h"

namespace h3::net {
class CombatInitMessage;  // net_combat.h
}

namespace h3::adv {

// An observer of every battle on the adventure map (doCombat), at its start and its end. Not part of the game: h3_game
// sets it while a recording is watched (app/replay/watcher.cpp); a computer's battles are told nowhere else.
struct BattleSeen {
    int32_t leftHero = -1, rightPlayer = -1, rightHero = -1, rightTown = -1;
    const combat::AiArmy* rightArmy = nullptr;
    bool over = false;
    int32_t winner = 0;  // over: 0 the left side
};
using BattleObserver = void (*)(const BattleSeen& b);
extern BattleObserver g_battleObserver;

// The same of every visit (dispatchEvent), at its start, once the hero has walked to it.
struct VisitSeen {
    int32_t hero = -1, type = 0, subtype = 0;
    uint32_t point = 0;
    std::string name;  // the object's, as the visit's own texts call it
};
using VisitObserver = void (*)(const VisitSeen& v);
extern VisitObserver g_visitObserver;

struct AiArtifactWorld;  // ai_artifact.h

// The adventure map's object types (NewmapCell +0x1e) the dispatch distinguishes (content::ObjectType as raw ints).
namespace object {
using content::ObjectType;
using content::Raw;
enum : int32_t {
    kAltarOfSacrifice = Raw(ObjectType::AltarOfSacrifice), kAnchorPoint = Raw(ObjectType::AnchorPoint),
    kArena = Raw(ObjectType::Arena), kArtifact = Raw(ObjectType::Artifact),
    kPandorasBox = Raw(ObjectType::PandorasBox), kBlackMarket = Raw(ObjectType::BlackMarket),
    kBoat = Raw(ObjectType::Boat), kBorderGuard = Raw(ObjectType::BorderGuard),
    kKeymaster = Raw(ObjectType::Keymaster), kBuoy = Raw(ObjectType::Buoy), kCampfire = Raw(ObjectType::Campfire),
    kCartographer = Raw(ObjectType::Cartographer), kSwanPond = Raw(ObjectType::SwanPond),
    kCoverOfDarkness = Raw(ObjectType::CoverOfDarkness), kCreatureBank = Raw(ObjectType::CreatureBank),
    kDwelling = Raw(ObjectType::CreatureGenerator1), kCreatureGenerator2 = Raw(ObjectType::CreatureGenerator2),
    kCreatureGenerator3 = Raw(ObjectType::CreatureGenerator3), kDwellingMulti = Raw(ObjectType::CreatureGenerator4),
    kCursedGround = Raw(ObjectType::CursedGround), kCorpse = Raw(ObjectType::Corpse),
    kMarlettoTower = Raw(ObjectType::MarlettoTower), kDerelictShip = Raw(ObjectType::DerelictShip),
    kDragonUtopia = Raw(ObjectType::DragonUtopia), kEvent = Raw(ObjectType::Event),
    kEyeOfMagi = Raw(ObjectType::EyeOfMagi), kFaerieRing = Raw(ObjectType::FaerieRing),
    kFlotsam = Raw(ObjectType::Flotsam), kFountainOfFortune = Raw(ObjectType::FountainOfFortune),
    kFountainOfYouth = Raw(ObjectType::FountainOfYouth), kGardenOfRevelation = Raw(ObjectType::GardenOfRevelation),
    kGarrison = Raw(ObjectType::Garrison), kHero = Raw(ObjectType::Hero), kHillFort = Raw(ObjectType::HillFort),
    kGrail = Raw(ObjectType::Grail), kHutOfMagi = Raw(ObjectType::HutOfMagi),
    kIdolOfFortune = Raw(ObjectType::IdolOfFortune), kLeanTo = Raw(ObjectType::LeanTo),
    kDecorative = Raw(ObjectType::Decorative), kLibrary = Raw(ObjectType::LibraryOfEnlightenment),
    kLighthouse = Raw(ObjectType::Lighthouse), kMonolithEntrance = Raw(ObjectType::MonolithOneWayEntrance),
    kMonolithExit = Raw(ObjectType::MonolithOneWayExit), kMonolithTwoWay = Raw(ObjectType::MonolithTwoWay),
    kMagicPlains = Raw(ObjectType::MagicPlains1), kSchoolOfMagic = Raw(ObjectType::SchoolOfMagic),
    kMagicSpring = Raw(ObjectType::MagicSpring), kMagicWell = Raw(ObjectType::MagicWell),
    kMarketOfTime = Raw(ObjectType::MarketOfTime), kMercenaryCamp = Raw(ObjectType::MercenaryCamp),
    kMermaid = Raw(ObjectType::Mermaid), kMine = Raw(ObjectType::Mine), kMonster = Raw(ObjectType::Monster),
    kMysticalGarden = Raw(ObjectType::MysticalGarden), kOasis = Raw(ObjectType::Oasis),
    kObelisk = Raw(ObjectType::Obelisk), kObservatory = Raw(ObjectType::RedwoodObservatory),
    kOceanBottle = Raw(ObjectType::OceanBottle), kPillarOfFire = Raw(ObjectType::PillarOfFire),
    kStarAxis = Raw(ObjectType::StarAxis), kPrison = Raw(ObjectType::Prison), kPyramid = Raw(ObjectType::Pyramid),
    kRallyFlag = Raw(ObjectType::RallyFlag), kRandomArtifact = Raw(ObjectType::RandomArt),
    kRandomTown = Raw(ObjectType::RandomTown), kRefugeeCamp = Raw(ObjectType::RefugeeCamp),
    kResource = Raw(ObjectType::Resource), kSanctuary = Raw(ObjectType::Sanctuary),
    kScholar = Raw(ObjectType::Scholar), kSeaChest = Raw(ObjectType::SeaChest), kSeerHut = Raw(ObjectType::SeerHut),
    kCrypt = Raw(ObjectType::Crypt), kShipwreck = Raw(ObjectType::Shipwreck),
    kShipwreckSurvivor = Raw(ObjectType::ShipwreckSurvivor), kShipyard = Raw(ObjectType::Shipyard),
    kShrine1 = Raw(ObjectType::ShrineOfMagicIncantation), kShrine2 = Raw(ObjectType::ShrineOfMagicGesture),
    kShrine3 = Raw(ObjectType::ShrineOfMagicThought), kSign = Raw(ObjectType::Sign),
    kSirens = Raw(ObjectType::Sirens), kSpellScroll = Raw(ObjectType::SpellScroll),
    kStables = Raw(ObjectType::Stables), kTavern = Raw(ObjectType::Tavern), kTemple = Raw(ObjectType::Temple),
    kDenOfThieves = Raw(ObjectType::DenOfThieves), kTown = Raw(ObjectType::Town),
    kTradingPost = Raw(ObjectType::TradingPost), kLearningStone = Raw(ObjectType::LearningStone),
    kTreasureChest = Raw(ObjectType::TreasureChest), kTreeOfKnowledge = Raw(ObjectType::TreeOfKnowledge),
    kSubterraneanGate = Raw(ObjectType::SubterraneanGate), kUniversity = Raw(ObjectType::University),
    kWagon = Raw(ObjectType::Wagon), kWarMachineFactory = Raw(ObjectType::WarMachineFactory),
    kSchoolOfWar = Raw(ObjectType::SchoolOfWar), kWarriorsTomb = Raw(ObjectType::WarriorsTomb),
    kWaterWheel = Raw(ObjectType::WaterWheel), kWateringHole = Raw(ObjectType::WateringHole),
    kWhirlpool = Raw(ObjectType::Whirlpool), kWindmill = Raw(ObjectType::Windmill),
    kWitchHut = Raw(ObjectType::WitchHut), kBorderGate = Raw(ObjectType::BorderGate),
    kFreelancersGuild = Raw(ObjectType::FreelancersGuild), kQuestGuard = Raw(ObjectType::QuestGuard),
};
}  // namespace object

// game::setInfoFlag's kinds (game+0x4e344 + kind: the players that visited such an object).
enum InfoFlag : int32_t {
    kInfoBuoy = 0, kInfoSwanPond, kInfoFaerieRing, kInfoFountainOfFortune, kInfoGardenOfRevelation,
    kInfoLearningStone, kInfoLibrary, kInfoMarlettoTower, kInfoMercenaryCamp, kInfoSchoolOfMagic, kInfoSchoolOfWar,
    kInfoStarAxis, kInfoWitchHut, kInfoFountainOfYouth, kInfoHillFort, kInfoMagicSpring, kInfoMermaid, kInfoRallyFlag,
    kInfoTreeOfKnowledge, kInfoShrine1, kInfoShrine2, kInfoShrine3, kInfoIdolOfFortune, kInfoTemple, kInfoUniversity,
    kInfoMagicWell, kInfoOasis, kInfoWateringHole, kInfoSacrifice,
};

// window manager +0x38 (m_dialogReturn) after normalDialog.
enum DialogReturn : int32_t {
    kDialogCancel = 0x7801, kDialogOk = 0x7802, kDialogAccept = 0x7805, kDialogDecline = 0x7806,
    kDialogChoice1 = 0x7809, kDialogChoice2 = 0x780a,
};

// The texts the visits show (the game's text resources; the dialogs record the formatted text).
struct VisitTexts {
    std::vector<std::string> adventureEvents;  // advevent.txt (g_adventureEventText [0x696a18] (ENG 0x696a68))
    std::vector<std::string> artifactEvents;   // artevent.txt (g_artifactEventText [0x696a2c])
    std::vector<std::string> randomSigns;      // randsign.txt (25)
    std::vector<std::string> general;          // genrltxt.txt
    std::array<std::string, 7> resources;      // g_resourceNames
    std::vector<std::string> secondarySkills;  // akSSkillTraits' names (28)
    std::vector<std::string> mineEvents;       // minevnt.txt (g_mineEventText [0x6a5e20]): by mine type (8)
    std::vector<std::string> creatureBanks;    // g_constCreatureBankTraits' names (crbanks.txt), by the subtype
    std::vector<std::string> dwellingNames;    // crgen1.txt (g_creatureGenerator1RolloverNames [0x6914fc]), by subtype
    std::vector<std::string> dwellingNames4;   // crgen4.txt (g_creatureGenerator4RolloverNames [0x691354]), by subtype
    std::vector<std::string> objectNames;      // objnames.txt (g_quickViewText [0x6a79ec]), by object type
    // Arraytxt's gArmySizeNames (g_armySizeNames [0x6a5bb8] (ENG 0x6a5c20)): 9 sizes x 3 forms, the guards' prompts.
    std::vector<std::string> armySizes;
};

// recruitUnit's dialog a visit opens (g_executive->doDialog): over the hero's army (the armyGroup constructor
// recruitUnit(&hero->army, 0, ...) 0x551350 (ENG 0x551750): a dwelling's generatorEvent, the refugee camp) or over
// the hero (recruitUnit(hero, ...) 0x551460 (ENG 0x551860): the war machine factory); up to four creatures, each with
// its stock (a short in the game or the caller's), which the purchases lower.
struct RecruitRequest {
    int32_t hero = -1;
    bool overHero = false;  // the hero constructor (thisHero set, no army group)
    std::array<int32_t, 4> types{-1, -1, -1, -1};
    std::array<int16_t*, 4> stocks{};
    bool viewOnly = false;  // +0x4c: a dwelling another player owns
};

// The windows a human player's visits open. The game runs the real ones (h3/ui/screens/visit_windows.h over the
// screens and the window manager); the diff tests of the visits record them. Each returns 0 or kNotReproduced.
class VisitWindows {
public:
    virtual ~VisitWindows() = default;
    virtual int Recruit(const RecruitRequest& r) = 0;
    // doTavern 0x5d7ec0 (ENG 0x5d82c0) with g_mapTavern 0x6aaa48 set (doMapTavern): hired is the hero the window
    // showed last (g_tavernHero) when the hire was chosen, else -1.
    virtual int MapTavern(int32_t& hired) = 0;
    // The map's markets, doMarket 0x5ea130 (ENG 0x5ea530) opened by doTradingPost 0x5ea0c0 (ENG 0x5ea4c0),
    // doFreelancersGuild(hero) 0x5e9e60 (ENG 0x5ea260) or doBlackMarket(hero, the market's artifacts) 0x5ea100
    // (ENG 0x5ea500). blackMarket: the index into the game's black markets.
    enum class MarketKind { TradingPost, FreelancersGuild, BlackMarket };
    virtual int Market(MarketKind kind, int32_t hero, int32_t blackMarket) = 0;
    // advManager::heroSwap(left, right) 0x4aadf0 (ENG 0x4aaa60): the meeting's window (swapManager through
    // executive::doDialog), then redrawAdvScreen. The network trade request before it is TradeRequest's (the visit's).
    virtual int HeroSwap(int32_t left, int32_t right) = 0;
    // TThievesGuildWindow(numGuilds) 0x5c8190 run modally and deleted (the Den of Thieves: 99), then
    // redrawAdvScreen.
    virtual int ThievesGuild(int32_t numGuilds) = 0;
    // doEventGarrison(hero, garrison) 0x5d1130 (ENG 0x5d1530): TGarrisonWindow over the garrison (its owner's crest
    // when the troops are removable) and the hero; the player moves creatures between the two armies.
    virtual int Garrison(int32_t hero, int32_t garrison) { (void)hero, (void)garrison; return -1; }
    // doMonsterJoinDialog(hero, army, flags) 0x5d12b0 (ENG 0x5d16b0): type_monster_join_window over the caller's
    // creatures (a Pandora's box's that did not fit, a mine's guards with leaveGuards).
    virtual int MonsterJoin(int32_t hero, map::Army& army, bool leaveGuards) {
        (void)hero, (void)army, (void)leaveGuards;
        return -1;
    }
    // doMonsterJoinDialog(hero, type, amount) 0x5d11d0 (ENG 0x5d15d0): the same over one stack of a new army (the
    // joining monsters, a bank's or a seer's reward); what is not taken is lost.
    virtual int MonsterJoinStack(int32_t hero, int32_t type, int32_t amount) {
        (void)hero, (void)type, (void)amount;
        return -1;
    }
    // THillFortWindow 0x4e75f0 (ENG 0x4e76b0) centred and run modally (doModal 0x4e7e90): the upgrades of hero's
    // army (getCurrHero) paid by g_currentPlayer.
    // The window's widgets are built by the UI layer's override (ui::screens::HillFortWindow):
    // ui only: bitmapBorder GOG 0x4502d0, textWidget GOG 0x5bc280, bitmapBackedTextWidget GOG 0x5bc760
    // ui only: button GOG 0x455ef0, iconWidget GOG 0x4ea720 (this interface has no window of its own)
    // ui only: game::getLocalPlayerGamePos GOG 0x4cea20 (setPlayerPaletteColors' player)
    virtual int HillFort(int32_t hero) { (void)hero; return -1; }
    // type_university_window(hero, university, 0) 0x5ef500 (ENG 0x5ef8d0) centred and run modally (doModal
    // 0x5f0a20): the skills of the game's university `university`, bought by the hero's owner.
    // The window is built by the UI layer's override (ui::screens::UniversityWindow):
    // ui only: CAdvPopup GOG 0x41b040, bitmapBorder GOG 0x4502d0, setPlayerPaletteColors GOG 0x450520
    // ui only: type_func_button GOG 0x456d30, iconWidget GOG 0x4ea720, setIconFrame GOG 0x4eaff0
    // ui only: textWidget GOG 0x5bc280
    // ui only: game::getLocalPlayerGamePos GOG 0x4cea20 (setPlayerPaletteColors' player)
    virtual int University(int32_t hero, int32_t university) {
        // not reproduced: memError GOG 0x4f42c0 (only when operator new returns NULL; an allocation failure throws).
        (void)hero, (void)university;
        return -1;
    }
    // viewPuzzle's window: TPuzzleWindow(puzzle) 0x52c1e0 (ENG 0x52c6c0), then `opened` (viewPuzzle's
    // loadPlaySample), updatePuzzle(1), with obelisks on the map `board` (game::getPuzzleOrigin: its random draws and
    // the packed origin of the board drawn under the pieces) and updatePuzzle(0), then doModal; removed:
    // g_puzzlePiecesRemoved as setupPuzzlePieces left it. Each callback runs once, in that order.
    // The window is built by the UI layer's override (ui::screens::PuzzleWindow):
    // ui only: CAdvPopup GOG 0x41b040, bitmapBorder GOG 0x4502d0, setPlayerPaletteColors GOG 0x450520
    // ui only: button GOG 0x455ef0, TResourceDisplay GOG 0x558ba0, textWidget GOG 0x5bc280
    // ui only: game::getLocalPlayerGamePos GOG 0x4cea20 (setPlayerPaletteColors' player)
    virtual int Puzzle(int32_t puzzle, uint64_t removed, bool obelisks, const std::function<void()>& opened,
                       const std::function<uint32_t()>& board) {
        (void)puzzle, (void)removed, (void)obelisks, (void)opened, (void)board;
        return -1;
    }
    // type_sacrifice_window(hero, player) 0x55fdd0 (ENG 0x560060) centred and run modally (doModal 0x5653b0): the
    // hero's artifacts and creatures sacrificed for experience; giveExperience is the sacrifice's
    // hero::giveExperience(amount, 1, 1) of the hero (false: not reproduced).
    // The window is built by the UI layer's override (ui::screens::SacrificeWindow):
    // ui only: CAdvPopup GOG 0x41b040, type_func_button GOG 0x456d30, textWidget GOG 0x5bc280
    virtual int Sacrifice(int32_t hero, int32_t player, const std::function<bool(int32_t amount)>& giveExperience) {
        // not reproduced: memError GOG 0x4f42c0 (only when operator new returns NULL; an allocation failure throws).
        (void)hero, (void)player, (void)giveExperience;
        return -1;
    }

    // town::view(0) 0x5be210 (ENG 0x5be610) of a human's own town after its record (kTownScreen): the town screen's
    // session (h3/play/human_turn.h). Default: the human does nothing there.
    virtual int TownScreen(int32_t town) { (void)town; return 0; }
};

// What the visits read and write besides the game.
// getLikeModifier(hero, creature) 0x4a75c0: 0 without the creature's kin in the army, 2 when twice the kin's troops
// are above the army's, else 1 (the wandering monsters' and the monster quick view's disposition).
int32_t LikeModifier(const game::HeroState& h, int32_t creature, const game::HeroTables& t, int32_t mapKind);
// advManager::getForceModifier GOG 0x4a76c0 (the strength ratio of the hero's army to the monsters): 11 from 7 on,
// _ftol(ratio·2 − 2) from 1 on, −1 above 0.5, −2 above 0.333, else −3 (NaN: −3).
int32_t ForceModifier(float ratio);
// The stacks combatMonsterEvent would put a cell's guards in (SoD_SP's windows, FUN_1003a0a0): `number` of `type`, with
// `groups2` stacks of `number2` of `type2` (-1: none), against the hero's army (nullptr: no strength). The game's
// generator is not moved. nullopt: not reproduced (a creature past the table, more than seven stacks).
std::optional<map::Army> PredictedMonsters(const map::NewMapGame& g, const game::HeroTables& tables, const game::HeroState* hero,
                                           int32_t x, int32_t y, int32_t z, int32_t type, int32_t number, int32_t type2 = -1,
                                           int32_t number2 = 0, int32_t groups2 = 0);

// Block B0 part 2: HD.UI.AdvMgr.SkipMapMsgs (Options::Hd::skipMapMessages; re/notes/hd_mod.md "Block B0"). HD.TE's
// status line that replaces a visit's message box: FUN_010b1fe0(text, type, value, 7000) - advManager +0x398 = 6
// (BOTTOM_VIEW_RESMSG), +0x39c = now + 7000 ms, +0x3a0 = type, +0x3a4 = value, +0x3a8 = text, updBottomView(1, 1, 1) -
// with HD's two type_dialog_icon records (HD_SOD 0x01119d54, 0x01119d4c) the bottom view's constructor hook draws
// (types outside 0..6; ui/advmap/adv_window.cpp HdStatusLayout).
struct HdStatusIcon {
    // The record after FUN_010b1520's reset (resource, qualifier, frame -1, empty strings) and type_dialog_icon::set
    // (resource, qualifier) when set is true; the HD handler's direct writes on top (frame, sprite, caption) when their
    // flags are set.
    bool set = false;
    int32_t resource = -1, qualifier = -1;
    bool frameSet = false, spriteSet = false, captionSet = false;
    int32_t frame = -1;
    std::string sprite, caption;
};
struct HdStatusMessage {
    std::string text;
    int32_t type = -1, value = 0;
    HdStatusIcon icons[2];  // 0x01119d54 (the first icon of the box), 0x01119d4c (the second)
};
// The recorded HD status line (VisitWorld::dialogs): args {kHdStatusRecord, type, value, icon 0 resource, qualifier,
// icon 1 resource, qualifier, icon 0's frame written by HD (kHdNoFrame: none)}; text: the line, '\x01', icon 0's
// sprite written by HD, '\x01', its caption written by HD.
constexpr int32_t kHdStatusRecord = -140, kHdNoFrame = -1000;
game::EndGameDialog HdStatusRecord(const HdStatusMessage& m);

struct VisitWorld {
    map::NewMapGame* game = nullptr;
    HeroContextWorld* context = nullptr;  // mobilizeCurrHero, demobilizeCurrHero (the advManager fields)
    OwnershipContext* own = nullptr;      // tables, the local player, replaying, checkEndGame
    game::VictoryContext* victory = nullptr;  // the claims (claimMine, ...) and checkEndGame
    // checkLevel, giveExperience; its lastSeed is sRand's seed ([0x67fbe4]) during the visit: every sRand of the visit
    // writes it there (the caller keeps the game's lastSeed in step).
    game::HeroLevelWorld* level = nullptr;
    const VisitTexts* texts = nullptr;
    int32_t localPlayer = 0;      // g_netLocalGamePos [0x69cca8] (ENG 0x69ccf4)
    int32_t currentPlayer = 0;    // g_currentPlayer [0x69ccb0] (ENG 0x69ccfc): players[currentPlayer] (-1: NULL)
    uint8_t curPlayerBit = 0;     // g_curPlayerBit [0x69ccc4] (ENG 0x69cd10)
    int32_t stablesBonus = 0;     // [0x698a94] (ENG 0x698ae4): movement.txt's stables bonus
    // The dialogs shown (normalDialog's text and arguments, in order) and the window manager's m_dialogReturn after
    // each (unset: kNotReproduced when a dialog opens).
    std::vector<game::EndGameDialog>* dialogs = nullptr;
    std::function<int32_t(const game::EndGameDialog&)> answer;
    // advManager::bvResMsg(text, resource, amount) 0x416060 shown on the screen (h3_game); the visits record it in
    // `dialogs` either way.
    std::function<void(const std::string& text, int32_t resource, int32_t amount)> bottomViewMessage;
    // Options::Hd::skipMapMessages: HD's status line instead of a message box (h3_game; the visits record it in
    // `dialogs` either way). The host also calls mouseManager::showPointer(1) as HD's handler does.
    std::function<void(const HdStatusMessage&)> hdStatus;
    // A human's visit before its question: advManager::overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) 0x415d60 and
    // updBottomView(0, 1, 1) 0x415de0 - the bottom view back to the hero (h3_game; the screen is not modelled here).
    std::function<void()> bottomViewDefault;
    // h3_game while the combat screen is not ported: a battle with a human side is fought as the computers' quick
    // combat (aiQuickCombat for both sides) instead of being refused, and the result is reported (not the original's
    // behaviour; unset: refused as before).
    std::function<void(int32_t hero, bool won)> humanQuickCombat;
    // A battle with a human side on the combat screen: advManager::doCombat's visible branch from setupCombat to the
    // combat manager's close (the host's: h3_game's combat screen). It fights the battle, writes the armies back (the
    // visiting hero's, *rightArmy and a defending hero's) and returns the winner (0 the visiting hero's side, 1 the
    // other, -1 none) with the creatures necromancy raised for the winner; nullopt: not reproduced. Unset: refused (or
    // humanQuickCombat stands in).
    // The army on the map *rightArmy copies (an object's guards, a town's garrison). The original's battle holds that
    // army itself (combatManager::m_armyGroups[1]): doVictory's updateArmyGroup changes it before the results window.
    struct ArmyPlace {
        int32_t* types = nullptr;  // game::kArmySlotCount of each; null: none (a hero's army, monsters met on the map)
        int32_t* counts = nullptr;
        void Put(const combat::AiArmy& a) const {
            for (int k = 0; types && k < game::kArmySlotCount; ++k) types[k] = a.types[size_t(k)], counts[k] = a.counts[size_t(k)];
        }
    };
    struct HumanBattle {
        int32_t leftHero = -1, rightPlayer = -1, rightTown = -1, rightHero = -1;
        ArmyPlace rightPlace;
        combat::AiArmy* rightArmy = nullptr;
        uint32_t point = 0;
        int32_t seed = 0;
        bool townArmy = false;  // *rightArmy is the town's army
        bool alternateLayout = false;  // setupCombat's last argument: the creature banks' layout (creatureBankEvent)
        game::HeroLevelWorld* level = nullptr;  // giveExperience's level-ups (the visit's)
        // The turn's artifact valuation (aiCheckRetreat's aiGetValueOfArtifact; its towns and hero world serve the
        // luck, morale and loot of the battle).
        AiArtifactWorld* artifacts = nullptr;
    };
    struct HumanBattleResult {
        int32_t winner = -1;
        int32_t raisedCount = 0, raisedType = -1;  // combatManager +0x13d4c, +0x13d50
        // g_combatRetreated / g_combatSurrendered as the battle left them (heroLoses reads them for the loser; doCombat
        // clears both after it).
        bool retreated = false, surrendered = false;
    };
    std::function<std::optional<HumanBattleResult>(const HumanBattle&)> humanCombat;
    // doCombat's mouse before a battle with a human side (GOG 0x4ad470: setPointer(2, DEFAULT_SET), showPointer(1)),
    // the host's (null: none).
    std::function<void()> combatPointer;
    // doCombat's setPointer(0, ADVENTURE_SET) and showPointer(1) right after the battle's callManager (not for a
    // remote battle's result), the host's (null: none; ADV-F44).
    std::function<void()> combatAdventurePointer;
    // doCombat's end of a battle with a human side, the host's (null: none). combatEnd before its mobilizeCurrHero:
    // a computer's turn shows the computer screen outside a network game (game::showComputerScreen GOG 0x4ca5b0) and
    // setNoDialogMenus(0), a human's setNoDialogMenus(1) (turnOnAIMusic's draw is the visit's). combatShowPointer:
    // mouseManager::showPointer(1) before its checkEndGame.
    std::function<void(bool computerTurn, bool remoteOn)> combatEnd;
    std::function<void()> combatShowPointer;
    // CTurnDurationPause (inlined at doCombat's entry and its two returns): g_turnDuration.pause() GOG 0x557dd0 before
    // anything else, resume() GOG 0x557df0 at the returns: the real-time turn timer stops for every battle (L2B-A01).
    // The host's timer (null: none).
    std::function<void()> turnPause, turnResume;
    // dispatchEvent's screen calls (ADV-T08), the host's (null: none); the visit records each call in `dialogs` either
    // way (object_visit_impl.h, kScreen*). kAdventurePointer: setPointer(0, ADVENTURE_SET) and showPointer(1) before
    // the Altar's, the Hill Fort's, the Tavern's, the Den of Thieves', the University's window and at the start of the
    // Garrison, the Shipyard and the Town (computers too for those three), and at doEventHero's (the visitor or the other
    // hero a human's). kRedraw: completeDraw(0) and
    // updateScreen(0, 0) after a human's Cartographer purchase, Observatory, Pillar of Fire and Hut of the Magi
    // (also doEventBoat's for a local human, doEventCoverOfDarkness' and, unrecorded, checkAdjacentMon's: ADV-F44).
    // kHeroLocators: m_advWindow->updateHeroLocators(-1, 1, 1) (the Tavern's after its window, a human's Stables and
    // Watering Hole). kEyeView: the Hut of the Magi's view of one eye (m_radarOrigin already moved there):
    // completeDraw(0), updateRadar(1, 1, 0, 0, 0), updateScreen(0, 0), GameTime::delayTil(now + 2000).
    // kMonsterRedraw: doEventWanderingMonster's completeDraw(0) and updateScreen(0, 0) with the attack pose set (the
    // step's own draw of that pose came just before: adv_step's completeDraw). kHeroLocatorsQuiet:
    // updateHeroLocators(-1, 0, 0) and kBottomView: advManager::updBottomView(1, 1, 1) GOG 0x415de0, both the Rally
    // Flag's for every player (L1-02). kHeroLocator: m_advWindow->updateHeroLocator(-1, 1, 1) GOG 0x403560 (the
    // current hero's move bar; doEventBoat's and doEventAnchor's after the boat movement, any player).
    enum class ScreenCall { kAdventurePointer, kRedraw, kHeroLocators, kEyeView, kMonsterRedraw, kHeroLocatorsQuiet,
                            kBottomView, kHeroLocator };
    std::function<void(ScreenCall)> screen;
    // A network game (g_remoteOn): doCombat's arms over the session (the host's; null: no network game).
    struct NetBattle {
        // g_combatControlNetPos GOG 0x69773c (the two seats in control of the battle): doCombat sets it to
        // {getLocalPlayerGamePos(), rightPlayer} before the send, receiveHeroTownData to {the sender, this machine's}.
        std::array<int32_t, 2>* controlNetPos = nullptr;
        // A human defender at another machine: advManager::sendHeroTownData GOG 0x4aeb50 (the sides and the seed to
        // rightPlayer; winner 0, no retreat or surrender). false: refused.
        std::function<bool(const HumanBattle&)> sendHeroTownData;
        // A computer's attack on that defender: CWaitForRemoteBattleDlg's constructor GOG 0x556f20 and wait GOG
        // 0x557090 (rightPlayer): 1 with the CCombatInitMsg the defender's machine sent back (m_combatInitMsg read
        // from RS_COMBAT_INIT), 0 when the wait ended without it (the player dropped), -1 refused. doCombat then runs
        // receiveHeroTownData GOG 0x4aeee0 itself and copies the records back.
        std::function<int(const HumanBattle&, net::CombatInitMessage& out)> remoteBattle;
        // The right hero won a battle of two humans: its level-ups are its player's. At that player's machine, after
        // checkLevel, CHeroLevelUpdateMsg (net::HeroLevelUpdateMessage) goes to toWho (g_netLocalGamePos:
        // VisitWorld::localPlayer); at the other, CLevelPickWaitDlg::waitForLevels GOG 0x556ba0 (the owner) - true
        // when the player dropped (checkLevel then runs here).
        std::function<void(const std::array<uint8_t, 0x3c>& msg, int32_t toWho)> sendLevelUpdate;
        std::function<bool(int32_t owner)> waitForLevels;
        // The visits' CSetVisibilityMsg (RS_SET_VISIBILITY 0x3fd: the point, g_netLocalGamePos and the range after
        // CNetMsg's header, 0x20 bytes) by transmitRemoteData GOG 0x5545f0 (msg, 0x7f, 0, 1), before the visit's own
        // setVisibility: the Observatory and the Pillar of Fire (range 20; dispatchEvent GOG 0x4a99c5 / 0x4a9a45), a
        // hero at a subterranean gate's (GOG 0x4aa41a) or a monolith's exit (doEventLithOneWay GOG 0x4a82b8,
        // doEventLithTwoWay GOG 0x4a841b; range 1).
        std::function<void(uint32_t point, int32_t player, int32_t range)> sendVisibility;
        // The Cover of Darkness' CResetVisibilityMsg (RS_RESET_VISIBILITY 0x3fe, the same 0x20-byte layout) by
        // transmitRemoteData (msg, 0x7f, 0, 1) with g_remoteOn (doEventCoverOfDarkness GOG 0x4a1538), after the
        // human's message and before the visit's resetVisibility (range 20).
        std::function<void(uint32_t point, int32_t player, int32_t range)> sendResetVisibility;
        // heroSwap's CTradeRequestMsg (TradeRequest's message) by transmitRemoteData(msg, toWho, 1, 1).
        std::function<void(const std::vector<uint8_t>& msg, int32_t toWho)> sendTradeRequest;
        // The Hut of the Magi (dispatchEvent GOG 0x4a926d): with g_dPlay, when g_netLocalGamePos is
        // getLocalPlayerGamePos(), its message handler (CDPlay::getNetMsgHandler GOG 0x5537a0) leaves the popup mode
        // (m_inPopup = 0). Unset: no g_dPlay.
        std::function<void()> clearPopup;
    };
    const NetBattle* netBattle = nullptr;
    // The playerData bytes the shared model does not hold (play::GameState::rest's record, 0x168 bytes) of player p
    // 0..7: payForArtifact's resource read below m_resources (the town row's tail +0x70..+0x87, placement help +0x88).
    // Unset or null: not modelled (refused).
    std::function<uint8_t*(int32_t p)> playerRecord;
    // game::waitForPlayer GOG 0x4ca840's gate before a computer's attack on a local human (doCombat): with
    // g_blackoutPlayer [0x6993dc], more than one human player (g_numHumanPlayers [0x699274]) and no network game it
    // shows normalDialog(text, 1, -1, -1, 10, player, ...) (the screen around it is the host's).
    bool blackoutPlayer = false;
    int32_t numHumanPlayers = 1;
    // Set: game::waitForPlayer's screen and message box (h3/ui/advmap/computer_screen.h, h3_game's) instead of the
    // recorded message box.
    std::function<void(const std::string& text, int32_t player)> waitForPlayer;
    AiArtifactWorld* artifacts = nullptr;  // HumanBattle::artifacts
    // aiValueOfEvent(hero, point) (h3/adv/ai_event.h) for the AI's decisions; unset or nullopt: kNotReproduced.
    std::function<std::optional<int32_t>(int32_t hero, uint32_t point)> aiValue;
    // aiEquipArtifacts(hero) 0x433b40 (h3/adv/ai_equip.h) after a computer hero takes an artifact; unset:
    // kNotReproduced.
    std::function<int(int32_t hero)> aiEquip;
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;  // setupAdjacentMons (eraseObj): exitTop
    const combat::CombatContext* combat = nullptr;  // hero::getExperienceBonusFactor
    AdvSpellWorld* spells = nullptr;      // teleportTo (monoliths, whirlpools, gates)
    // advManager::doEventWanderingMonster GOG 0x4a79c0 (cell, hero, point, interactive): checkAdjacentMon's fight
    // (after the anchor). 0 or kNotReproduced; unset: kNotReproduced when called.
    std::function<int(map::MapCell* cell, int32_t hero, uint32_t point, bool interactive)> wanderingMonster;
    uint8_t goSolo = 0;                   // g_goSolo [0x691209] (ENG 0x691259)
    TownVisitWorld* townVisit = nullptr;  // aiVisitUniversity, aiVisitBlackMarket (h3/adv/ai_town_visit.h)
    // valueOfWarFactory(hero, engine, 0) 0x525120 (ENG 0x525600): the AI's value of buying the war machine
    // (h3/adv/ai_event.h). Unset or nullopt: kNotReproduced.
    std::function<std::optional<int32_t>(int32_t hero, int32_t engine)> aiWarFactoryValue;
    const PuzzleTables* puzzles = nullptr;  // computeUALoc (the obelisk's AI)
    // TSeerHut::getValue(hero) 0x5735a0 (ENG 0x573970) of the seer hut at the point (AiSeerHutValue,
    // h3/adv/ai_event.h): whether a computer takes the reward. Unset or nullopt: kNotReproduced.
    std::function<std::optional<int32_t>(int32_t hero, uint32_t point)> seerHutValue;
    // aiEnterTown(hero, town) of townEvent for a computer; unset: AiEnterTown with townVisit. 0 or kNotReproduced.
    std::function<int(int32_t hero, int32_t town)> enterTown;
    // The game's newMap context: town::destroyExtraCapitol's map item (PlayObjectsContext, h3/adv/new_week.h).
    const map::NewMapContext* newMap = nullptr;
    // A human player's windows (markets, taverns, dwellings, ...). Unset: a visit that opens one refuses.
    VisitWindows* windows = nullptr;
    HireWorld* hire = nullptr;  // the map tavern's hero::hire (replaceRecruit); unset: a hire refuses
    // doCombat's computer battles (aiQuickCombat): the world's constants (heroGoldCost, the level and luck worlds,
    // the attack bonuses); the game's fields are filled from the game for each battle.
    const combat::AiCombatWorld* aiCombat = nullptr;
    uint8_t goSoloTest = 0;               // g_goSoloTest [0x691208] (ENG 0x691258): doCombat replays the battle
    int battles = 0;  // doCombat's computer battles fought (counted)
    // Diagnostics: the arm that refused.
    const char* refused = nullptr;
};

// advManager::dispatchEvent(hero, cell, point, humanPlayer): mobilizeCurrHero(1, 0, 0), then the visit of the cell's
// object type. 0 or kNotReproduced (an arm not ported yet, a hero, player or index past the game's arrays, or the
// refusals of what it calls; w.refused names the arm). hero -1 is getCurrHero's NULL (doEvent after a walk whose
// event's guards killed the hero): mobilizeCurrHero still runs, and a map event's cell (type 26, no case in the
// switch) is visited by nothing; any other type would be read through the NULL hero and is refused.
int DispatchEvent(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human);
// advManager::doEventShipyard alone (doAdvCommand's SHIPYARD arm), `human`: g_currentPlayer->isLocalHuman().
int DoEventShipyard(VisitWorld& w, map::MapCell* cell, uint32_t point, bool human);
// advManager::doEventBoat alone (moveHero's network remote move after boarding: cursor.cpp:617).
int DoEventBoat(VisitWorld& w, int32_t hero, map::MapCell* cell);
// advManager::combatMonsterEvent GOG 0x4ac580 called by itself (hero, type, &number, cell, point, type2, number2, groups2,
// type3, number3, groups3): its callers are the visits (monsters, guards, pyramids); this entry is ADV-G12's generator's
// (the image's function is called the same way). winner: what doCombat gave.
int CombatMonsterEventDirect(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human, int32_t type,
                             int32_t& number, int32_t type2, int32_t number2, int32_t groups2, int32_t type3,
                             int32_t number3, int32_t groups3, int& winner);

// advManager::eraseObj GOG 0x4aabb0 (cell, point, record) (object_visit_pickups.cpp): the cell's drawn object leaves
// the map (every cell of its template inside the map), the cell's data −1, setupAdjacentMons; with record an erase
// record (player localPlayer); the CMCEraseObject map change through own->sendMapChange (own may be null).
// 0 or kNotReproduced (failed names what refused).
namespace visit {
int EraseObj(map::NewMapGame& g, map::MapCell& c, uint32_t at, bool record, int32_t localPlayer,
             const std::vector<game::ObjectTypeTraits>* objectTypes, const char** failed,
             const OwnershipContext* own = nullptr);
}  // namespace visit

// advManager::heroSwap's network step (before the swap window; the function itself is VisitWindows::HeroSwap's): with g_remoteOn (remoteOn), a local human
// current player (currentLocalHuman: g_currentPlayer->isLocalHuman()), game::isHuman of the right hero's owner (an
// owner outside 0..7 reads player 0) and the two owners different, CTradeRequestMsg (RS_TRADE_REQUEST 0x428, 0x938
// bytes: the left and the right hero's records at +0x14 and +0x4a6, hero::operator= copies; of the biographies' VC6
// strings only the length) goes to the right hero's owner. true with msg and toWho set when it is sent.
bool TradeRequest(const map::NewMapGame& g, int32_t left, int32_t right, bool remoteOn, bool currentLocalHuman,
                  std::vector<uint8_t>& msg, int32_t& toWho);

// advManager::handleMapEvent(hero, cell, point, humanPlayer) 0x4a0ed0 (ENG 0x4a0b40): an event object stepped on
// (object_visit_boxes.cpp). 0 or kNotReproduced (w.refused names what refused).
int MapEvent(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human);

// advManager::doEventWanderingMonster(cell, hero, point, humanPlayer) 0x4a79c0 (ENG 0x4a7630): the monster's join,
// bribe, flight or battle (object_visit_monsters.cpp); also the fight of a monster next to the hero's step
// (checkAdjacentMon). 0 or kNotReproduced (w.refused names what refused).
int WanderingMonster(VisitWorld& w, map::MapCell* cell, int32_t hero, uint32_t point, bool human);

// NewfullMap::notifyMonsterDefeated(point, player) GOG 0x505d60 (ENG 0x5063b0): every monster quest (type 4) without
// a killer whose monster stands at the point gets the player as its killer.
void NotifyMonsterDefeated(map::NewMapGame& g, uint32_t point, int32_t player);

// NewfullMap::notifyHeroDefeated(heroId, player) GOG 0x505d20 (ENG 0x506370) with type_defeat_hero_quest::
// notifyHeroDefeated GOG 0x56e550: every hero quest (type 3) whose hero is heroId gets the player's bit (for a player
// of 0 or more; the shift count is taken mod 32, as SHL does) in its mask of the players that defeated the hero.
void NotifyHeroDefeated(map::NewMapGame& g, int32_t heroId, int32_t player);

// Whether DispatchEvent ports the visit of the object type for a human (or computer) player; false: it refuses.
bool DispatchEventPorted(int32_t type, bool human);

// aiChooseResourceOrExperience(hero, resource, cost, experience) 0x527fe0 (ENG 0x5284c0): the AI keeps the
// resource when _ftol(cost · the owner's AI value of the resource (playerData +0x128, double)) is above
// _ftol((float)experience · the hero's experience ratio (+0x109)). nullopt: an owner outside 0..7 or a resource
// outside 0..6.
std::optional<bool> AiChooseResourceOrExperience(const map::NewMapGame& g, const game::HeroState& h, int32_t resource,
                                                 int32_t cost, int32_t experience);

// game::setInfoFlag(kind, player): every player of the player's team (mapInfo's team bytes) marks the kind; nothing
// for a player outside 0..7.
void SetInfoFlag(map::NewMapGame& g, int32_t kind, int32_t player);

// ExtraInfoUnion::setCellVisited(player) 0x4fbf90 (ENG 0x4fc620): bits 5..12 of the cell data get the player's team
// (nothing for a player outside 0..7).
void SetCellVisited(const map::NewMapGame& g, uint32_t& data, int32_t player);
// game::makeTerrainVisible(player, mask): the cells of the mask's terrains seen by the player's team (the Cartographer).
enum class MakeTerrainResult { Done, CellPastMap, TilePastVision };
MakeTerrainResult MakeTerrainVisible(map::NewMapGame& g, int32_t player, uint16_t visMask);

// hero::giveResource(resource, amount) 0x4e3600 (ENG 0x4e3870): game::GiveResource on the owner's resources (with the
// mod's FixResourcesOverflow; game::isMultiplayer is mod::Multiplayer()). false: an owner outside 0..7 (the original
// indexes the players with it).
bool GiveResource(map::NewMapGame& g, const game::HeroState& h, int32_t resource, int32_t amount);

// advManager::doNetCombat GOG 0x4acd70's doCombat at the defender's machine (finishHeroes 0): the attacking hero
// `leftHero` against the right side at `point`; the copies the message carried stand in the game's records for the
// battle. result: the winner with g_combatRetreated / g_combatSurrendered as the battle left them (doNetCombat sends
// them back for a computer's attack, then clears both). 0 or kNotReproduced (w.refused).
int NetDefenderCombat(map::NewMapGame& g, VisitWorld& w, int32_t leftHero, uint32_t point, int32_t rightPlayer,
                      int32_t rightTown, int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed, int& winner,
                      VisitWorld::HumanBattleResult* result);

}  // namespace h3::adv
