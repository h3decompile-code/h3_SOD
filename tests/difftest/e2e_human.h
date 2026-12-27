#pragma once
// The image's side of the human turn block (h3/play/next_player.h) for the end-to-end games with human players
// (Diff_E2E_HumanDays in diff_object_visit.cpp, which runs Diff_E2E_AiDays' game with some players human): the
// image's own game::setupFirstPlayer, doNewTurn and nextPlayer run on its game object with their screen calls patched
// at the entries (the rollover text, the pointer, the music, the computer screen, the input flush, the map's origin,
// the next-hero button, the adventure window's widgets), the autosave recorded; the globals they read through
// pointers (the sound manager, the adventure window) point at stand-ins while the stand lives.
#include <array>
#include <climits>
#include <cstdint>
#include <optional>
#include <random>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "h3/game/victory.h"
#include "h3/play/human_turn.h"
#include "h3/play/next_player.h"

namespace e2ehuman {

void AddPatches(aiturn::Patches& p);

// The image's globals for the run (restored after): the sound manager and the adventure window stand-ins, autosave and
// the blackout between human players off.
struct Globals {
    Globals();
    ~Globals();
    std::vector<uint8_t> sound = std::vector<uint8_t>(0x400, 0), window = std::vector<uint8_t>(0x800, 0);
    uint32_t savedSound = 0, savedWindow = 0, savedRoute = 0;
    std::vector<uint8_t> route = std::vector<uint8_t>(2 * 256 * 256 * 2, 0);
    int32_t savedShowRoute = 0, savedReminder = 0, savedLocal = 0;
    // g_playerPalette and g_playerPalette24 (a flag's colours when a dead player's mines are released): zero stand-ins,
    // with room before them for a player -1's read.
    std::vector<uint8_t> palette = std::vector<uint8_t>(0x1000, 0), palette24 = std::vector<uint8_t>(0x1000, 0);
    uint32_t savedPalette = 0, savedPalette24 = 0;
    int32_t savedAutosave = 0, savedBlackout = 0, savedHumans = 0;
    std::array<uint32_t, 11> savedSamples{};
};

// Some living players (with a hero or a town) human and local on both sides — each one in three, at least one —, the
// others computers. false when no player can be human.
bool ChooseHumans(h3::play::GameState& st, uint8_t* g, std::mt19937& r);

// The turn's data from the image: the protocol and local position, the words after g_eventBuildingIds.
void FillTurnData(h3::play::TurnData& d);

// The image's game::setupFirstPlayer, doNewTurn and nextPlayer on its game object g.
void ImageSetupFirstPlayer(uint8_t* g);
void ImageDoNewTurn(uint8_t* g);
void ImageNextPlayer(uint8_t* g);
int Autosaves();
// GF-VIC-02: g_config.m_autosave for the image (FillTurnData passes it to ours); the players' death countdowns
// (playerData +0x3d) the image's autosaves saw, taken (and the count reset).
void SetAutosave(bool on);
std::vector<std::array<int8_t, 8>> TakeAutosaveCountdowns();
// L1-04: the hero context each autosave saw. The image's saveGame stand-in runs saveGame GOG 0x4beea0's first step,
// advManager::demobilizeCurrHero(0, 1) (not a won campaign scenario's save), and records advManager::m_curHeroMobile
// and g_currentPlayer's m_currHeroId with that hero's isVisible, mixedPosition, objectTypeUnder and facing (+0x47);
// ours records the same from TurnHooks::autosave. id kUnknownHero: ours could not read the record's id (an overlaid
// record over unknown bytes); the hero's fields are then left out of the comparison.
struct AutosaveHero {
    int32_t mobile = 0, id = -1, visible = 0, position = 0, under = 0, facing = 0;
};
constexpr int32_t kUnknownHero = INT32_MIN;
std::vector<AutosaveHero> TakeAutosaveHeroes();
AutosaveHero OurAutosaveHero(h3::play::GameState& st, uint8_t curHeroMobile);
// Empty when alike, else what differs first.
std::string CompareAutosaveHeroes(const std::vector<AutosaveHero>& image, const std::vector<AutosaveHero>& ours);
// Our texts for the image's getBuildingName (showBuildingRewards).
void SetTexts(const h3::game::GameTexts* t);

// The human's commands in the image: ADV_COMMAND_SELECT_HERO (setHeroContext(hero, 0, 0, 1) and doAdvCommand's tail)
// and ADV_COMMAND_MOVE_HERO to the target (doAdvCommand with m_lastMapHover).
void ImageSelectHero(int32_t hero);
// The waiting player's context (the third argument 1: the local player's record): setTownContext(town, 1, 1) when
// town >= 0, then setHeroContext(hero, 0, 1, 1).
void ImageWaitingContext(int32_t hero, int32_t town);
// ADV_COMMAND_SELECT_TOWN (setTownContext(town, 0, 1) and the tail) and ADV_COMMAND_VIEW_TOWN (doAdvCommand).
void ImageSelectTown(int32_t town);
void ImageViewTown();
// doAdvCommand's SELECT_HERO (4) / SELECT_TOWN (5) / SHIPYARD (8) arms with the pointer on `point` (m_lastHoverX / Y
// made the point's offset from m_radarOrigin). False (nothing run): the point is on another level than the view.
bool ImageCellCommand(int32_t command, uint32_t point);
// The level of the image's view (m_radarOrigin's z).
int32_t ImageViewLevel();
void ImageMoveHero(uint32_t target);
// g_config's show-route and move-reminder options; the poll of the walk's input at which a key arrives (-1 none).
void SetConfig(const h3::play::HumanConfig& c);
void SetInterrupt(int poll);
// g_localGamePos (restored by Globals).
void SetLocalGamePos(int32_t p);
// processDeSelect's SLEEP_ID, MOVE_ID (WALK_ROUTE) and END_TURN_ID (true: the image asked for nextPlayer).
void ImageSleep();
// processDeSelect's CAST_SPELL_ID: advManager::checkCastSpell with the spellbook's choice, TDimensionDoorWindow's
// hover and m_dialogReturn (doorReturn), TTownGateWindow's choice (an index into the towns it was given, -1 cancel);
// viewWorld's window does demobilizeCurrHero(0, 1).
void ImageCastSpell(const h3::play::HumanTurn::SpellWindows& c, int32_t doorReturn);
// SP-07: townGate's movementCost[level] read (GOG 0x41d3d5) runs through a stub during ImageCastSpell: it counts the
// reads and keeps the last word read; GateWordArm(v) makes the next read past 0..3 take v instead of the image's frame
// word (ours asked SpellWindows::gate.word for one the engine cannot know: both sides then read v). GateFrame: the
// image's addresses (g_advManager, g_game, akSpellTraits) for SpellWindows::gate.
void GateWordArm(uint32_t value);
struct GateRead {
    int reads = 0;
    uint32_t word = 0;
};
GateRead ImageGateRead();
// Block A7 (the HD stand only): HD.SoD's Town Portal question (handler 0x01037b20 of HD_SOD.dll calls normalDialog)
// answered during ImageCastSpell from SpellWindows::portalAnswer; the questions' texts asked since the last call.
std::vector<std::string> ImagePortalQuestions();
// The calls of `callee` that HD_SOD.dll's code at rva .. rva + scan makes as `mov r32, callee; call r32`, redirected to
// `to` while the returned holders live (empty: HD_SOD.dll not loaded or no such call).
std::vector<std::shared_ptr<void>> RedirectHdCalls(uint32_t rva, uint32_t scan, uint32_t callee, const void* to);
void GateFrameOf(h3::play::HumanTurn::SpellWindows& c, uint8_t* g);
// The image's spell records' text addresses (+0x10, +0x14, +0x78..+0x84) into ours (SpellInfo::textVa).
// h3::game::SpellTextSource reading the image's live akSpellTraits (the heap pointers its own unchecked indexes read);
// nullopt before the image loads its texts. main installs it for every test.
std::optional<uint32_t> ImageSpellText(int32_t spell, int text);
// The magicTerrain the image's last checkCastSpell built its spellbook with (-2: none built).
int32_t ImageBookTerrain();
// processKeyPress's KEYCODE_D: advManager::processSearch(-1, -1, -1).
void ImageDig();
// advManager::processSearch(x, y, z): the computer's call.
void ImageDigAt(int32_t x, int32_t y, int32_t z);
void SetHotSeatWindow(bool on, int32_t humans);
void ImageWalkRoute();
// processDeSelect's KINGDOM_OVERVIEW_ID with game::overview's window left through the town's button (-1: closed).
void ImageKingdomOverview(int32_t town);
bool ImageEndTurn();
// The town screen's session ours ran (h3::play::HumanTurn's Town* calls), replayed by the image's town::view
// (patched: the visits record it) with the image's own functions: townManager::open's applySpecialBuildingEffect of the
// garrison hero and the visitor; getBuildCost's payment by g_currentPlayer and town::buildBuilding(b, 1, 1) (buyBuild
// and buildObj without their windows); doTavern (the stand's) with town::hire and the visitor's special buildings
// (doTownTavern); handleMageGuildClick over a stand-in townManager with town::giveSpells; doBlacksmith with
// TBlacksmithWindow's choice; the visitor of the current player the context (setHeroContext).
// Also: townManager::doCommand's strip commands and hero commands (the image's doCommand over a stand-in townManager
// and strips, TSplitWindow's choice), the shipyard (getBoatsBuilt, createBoat and buildBuilding(20) as the arm of
// townManager::main does), handleHallClick (doHall and buildObj's window parts stubbed), doPortalOfSummoning (its
// recruit dialog driven as Recruit's), doTownGate (TTownGateWindow's choice; changeTown's setupTown as Open's).
// Open: setupExtraStuff (the image's), updateShipyard and newStrips' giveSpells.
struct TownStep {
    enum Kind { Open, Build, Hire, Spellbook, Blacksmith, Recruit, Close, Strip, HeroCommand, Shipyard, Hall, Portal,
                Gate, Market, ViewArmy } kind;
    int32_t arg = 0;
    // Recruit: arg the dwelling; select the base creature of an upgraded dwelling; amount (-1: the maximum button);
    // accept (else the dialog is left). Portal: amount and accept. Strip: arg the command (2, 3, 5), the strips and
    // slots, the split window's amount and accept. HeroCommand: arg 7, 8 or 9. Shipyard: arg 1 bought. Gate: arg the
    // window's index (-1 cancel).
    bool select = false, accept = false;
    int32_t amount = 0;
    bool srcHero = false, destHero = false;
    int32_t srcIndex = 0, destIndex = 0;
    // Market: arg the entry (HumanTurn::TownMarketEntry); the window's messages in order, {HumanTurn::MarketClick,
    // value}, or {kMarketTab, the window} (the image's tab button of the window shown: doMarket opens that one).
    std::vector<std::array<int32_t, 2>> market;
};
constexpr int32_t kMarketTab = 100;
void SetTownQueue(std::vector<TownStep> steps);
// The image's replay of the queue for town (index); the messages of doBlacksmith are dropped from dialogs (ours does
// not record them: g_townCommand is a stand-in), and with them the answers they drew from `script` (the image's
// scripted stream, kept as it was before the call; null: not kept).
void ImageTownScreen(uint8_t* g, int32_t town, std::vector<h3::game::EndGameDialog>& dialogs,
                     std::mt19937* script = nullptr);
// g_curWatchPlayer.
int32_t ImageWatchPlayer();

// The hero screen's clicks ours made (h3::play::HumanTurn's Hero* calls), replayed by the image's heroView
// (ADV_COMMAND_VIEW_HERO through doAdvCommand) in its window's doModal with hero::removeArtifact,
// removeBackpackArtifact, equipArtifact, offerCombinationArtifactAssembly (SoD), addToBackpack, the dismissal's
// normalDialog, and the destructor's giveArtifact(dragged, 0, 0).
// Also the army strip (ArmyMove: arg the selected stack, arg2 the slot clicked, shift, the split window's amount and
// accept; decided as the window's handler does, with the image's armyGroup::splitArmy and swap), the creature's
// window (ArmyView: arg the slot, arg2 the button: game::viewArmy with TViewArmyWindow's choice), the formation buttons
// (arg the widget: the hero's +0x48 as the handler writes it), the backpack's arrows (arg 1: right; the image's
// rotateBackpackLeft / Right) and a right click on a worn artifact (RightClick: arg the slot, arg2 0 disassembly or
// 1 the assembly of combination arg3: the image's showDisassembleArtifactDialog / showAssembleArtifactDialog and
// disassembleCombinationArtifact / assembleCombinationArtifact).
struct HeroStep {
    enum Kind { TakeBody, TakeBackpack, PutBody, PutBackpack, Dismiss, ArmyMove, ArmyView, Formation, Rotate,
                RightClick } kind;
    int32_t arg = 0;
    int32_t arg2 = 0, arg3 = 0, amount = 0;
    bool shift = false, accept = false;
};
// Also: the town's creature window (TownStep ViewArmy) uses the same TViewArmyWindow stand-in.
void SetHeroQueue(std::vector<HeroStep> steps, int32_t mapKind, uint8_t* g);
void ImageViewHero();

// processMapSelect's click that shows a route: the current hero's destination and showRoute(1, 1, 1).
void ImageShowRouteTo(uint8_t* g, int32_t player, uint32_t target);

// Our recorded extendedDialog windows in the image's recording (ImgExtendedDialog): the text, '\x01', the rewards
// "resource:qualifier;", arguments −102, −1, −1, 0.
h3::game::EndGameDialog ImageRecord(const h3::play::RewardDialog& r);

}  // namespace e2ehuman
