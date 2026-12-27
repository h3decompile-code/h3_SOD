#pragma once
// The adventure map's hover line: advManager::setRolloverText 0x40b150 (the status line's text for the cell under the
// pointer) with type_cell_adjuster (0x40afb0 getTriggerCell, its restore) and the help builders it calls -
// getArmyHelpText 0x40abe0, getCreatureBankHelpText 0x40d3f0, getMineHelpText 0x40d670, setShrineHelpText 0x40d8d0,
// setTreeHelpText 0x40db00, setWitchHutHelpText 0x40dcc0 and the inlined town, hero, pyramid, wagon, tomb, water
// wheel and windmill helps; armyGroup::getArmySizeName, getArmyName, hero::getClassName, NewmapCell::getSpecialTerrain,
// TQuestGuard::getRolloverText 0x573040 and TSeerHut::getRolloverText 0x5741b0 (homm3-decomp advmgr.cpp, seerhut.cpp;
// GOG addresses). drawRolloverText 0x40b0e0 (the status line's widget) is the host's.
//
// type_cell_adjuster lifts the hero or boat standing on the object's trigger off the map for the text and puts it back
// (and puts the current hero, when it is off the map as the cursor, on its cell); the port reads the cell as the
// adjuster leaves it without changing the map (HoverCell).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/adventure_data.h"
#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/game/texts.h"
#include "h3/map/quest_texts.h"
#include "h3/ui/advmap/adv_view.h"

namespace h3::ui::advmap {

// The text tables the hover line reads (the game's globals, filled by earlySetup's text loaders).
struct HoverTexts {
    const res::TextFile* general = nullptr;     // genrltxt.txt (g_generalText->GetText: line i)
    const char* const* objectNames = nullptr;   // g_quickViewText 0x6a79ec: objnames.txt, 232
    const char* const* ownedBy = nullptr;       // g_ownedByColor 0x6a5898: Arraytxt gOwnedByColor, 8
    const char* const* tentColors = nullptr;    // g_borderColorNames 0x6a7520: TentColr.txt, 8
    const char* const* infoNames = nullptr;     // g_globalInfoFlagNames 0x69127c: xtrainfo.txt, 28
    const char* const* generators1 = nullptr;   // g_creatureGenerator1RolloverNames 0x6914fc: crgen1.txt, 80
    const char* const* generators4 = nullptr;   // g_creatureGenerator4RolloverNames 0x691354: crgen4.txt, 2
    const char* const* mines = nullptr;         // g_mineDescriptions 0x6a74d0: minename.txt, 8
    const char* const* resources = nullptr;     // g_resourceNames: restypes.txt, 8
    const char* const* treePrices = nullptr;    // g_constWiseTreePriceText 0x6a64d8: Arraytxt, 3
    const char* const* armySizes = nullptr;     // g_armySizeNames 0x6a5bb8: Arraytxt, [9][3]
    const char* const* townTypes = nullptr;     // g_townTypeNames 0x6a74f0: Arraytxt, 10 (town type + 1)
    const char* const* terrainNames = nullptr;  // g_terrainNames: terrname.txt, 10 (quickInfo)
    const std::vector<game::CreatureInfo>* creatures = nullptr;     // names (getArmyName)
    const std::vector<game::HeroClassInfo>* classes = nullptr;      // hero::getClassName
    const std::vector<game::SpellInfo>* spells = nullptr;           // the shrines' spells
    const std::vector<game::SecondarySkillText>* skills = nullptr;  // the witch huts' skills
    const std::vector<std::string>* bankNames = nullptr;            // g_constCreatureBankTraits[type].m_name
    // The quest texts of a quest guard's or seer hut's quest (type_quest::getQuestDescription); nullopt: not
    // reproduced. Unset: a quest with info is not reproduced.
    std::function<std::optional<std::string>(const map::Quest& q)> questDescription;
    // TSeerHut::getName (the hut's seer name).
    std::function<std::optional<std::string>(const map::SeerHut& hut)> seerName;
};

// The tables from the loaded texts (h3/game/texts.h: General, AdvObjNames, ResourceNames, MineNames, TentColors,
// ExtraInfo, CreatureGeneratorNames, ArrayText); the trait tables and the quest texts are the caller's. false: a file
// or block that is not loaded or too short.
bool HoverTextsFrom(const game::GameTexts& texts, HoverTexts& out);

// What setRolloverText reads besides the drawing's world.
struct HoverWorld {
    const HoverTexts* texts = nullptr;
    int32_t netLocalGamePos = 0;   // g_netLocalGamePos 0x69cca8
    int32_t curWatchPlayer = 0;    // g_curWatchPlayer 0x69778c
    bool chatHasFocus = false;     // m_advWindow->m_chatEdit->m_hasFocus: no text at all
    bool inCampaign = false;       // g_inCampaign and the current campaign (hero::getClassName's override for
    int32_t currentCampaign = -1;  // hero 27 in campaign 15)
    std::function<void(const std::string& text)> drawRolloverText;
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;  // akArtifactTraits: HD.TE names a lying artifact
    // SoD_SP's AdventureCoordinates: Alt was held at the last key (its 0x10066670), and the way to a point as
    // advManager::seedTo finds it for the current hero (the search cell's cost; nullopt: no way).
    bool altHeld = false;
    std::function<std::optional<int32_t>(Point at)> movementCost;
};

// The cell as type_cell_adjuster leaves it (the object's trigger cell, the hero or boat on it lifted off).
struct HoverCell {
    const map::MapCell* cell = nullptr;  // the cell the other fields come from
    int32_t type = 0;
    uint32_t extra = 0;
    bool trigger = false;
};
// type_cell_adjuster::getTriggerCell GOG 0x40afb0 (cell, x, y): (x, y) is the view cell (9, 8 the hero's own while it
// is the cursor). nullopt: what the original does past its arrays. The adjuster's destructor ~type_cell_adjuster GOG
// 0x40af60 (restoreCell inlined: the lifted hero or boat obscures its cell again, the mobile hero restores it) undoes
// what getTriggerCell changed on the map; the port reads the map as the adjuster leaves it without changing it, so
// there is nothing to undo here - except what obscureCell / restoreCell leave in a lifted current hero at the view cell
// (9, 8): its lifted-object fields from its own cell and the visiting hero -1 of a town entrance under it, written
// through w.game.
std::optional<HoverCell> AdjustedCell(const AdvMapWorld& w, const map::MapCell& cell, int x, int y);

// The hover text of a cell; nullopt: not reproduced (the original reads past its arrays, overflows g_text, or a quest
// text the host does not give).
std::optional<std::string> RolloverText(const AdvMapWorld& w, const HoverWorld& h, const map::MapCell& cell, int rx,
                                        int ry);
// advManager::quickInfo GOG 0x4137c0 (the right click on a map cell that is not a hero, town, garrison or monster):
// the text of the view cell (cellX, cellY) at level z over the view's origin - the map border, the shroud, or the
// adjusted cell's text with the help builders at the popup's separators (getCreatureBankHelpText, getMineHelpText,
// setShrineHelpText, setTreeHelpText, setWitchHutHelpText; TQuestGuard::getQuickInfoText 0x572e40, TSeerHut::
// getQuickInfoText 0x5743e0; setHeroHelp, setPyramidHelp, the wagon, tomb, water wheel and windmill helps inlined).
// The debug coordinates (g_debugLevel > 0) are not added (no debug level). nullopt: not reproduced. The caller sizes
// the text (getQuickviewSize), places it (QuickInfoPosition) and shows normalDialog(text, 4, x, y).
std::optional<std::string> QuickInfoText(const AdvMapWorld& w, const HoverWorld& h, Point origin, int cellX, int cellY,
                                         int z);
// quickInfo's popup position: at the cell (32 pixels a cell), at least 8 from the left and top, inside 600 x 552.
void QuickInfoPosition(int cellX, int cellY, int width, int height, int& x, int& y);
// setRolloverText: the text into the status line (nothing while the chat line has the focus). false: not reproduced.
// `at`: the cell's point (advManager's m_lastMapHover).
bool SetRolloverText(const AdvMapWorld& w, const HoverWorld& h, const map::MapCell& cell, int rx, int ry, Point at);
// SoD_SP's AdventureCoordinates (LoHook 0x40d0db, handler 0x1000a3d0): the text with the point's coordinates after it;
// with Alt held "Movement Cost: {n}" in its place where the current hero has a way there. `text` without the option
// and in a multiplayer game.
std::string SodSpRolloverText(const std::string& text, const AdvMapWorld& w, const HoverWorld& h,
                              const map::MapCell& cell, Point at);

// The pointer's hover over the adventure screen: advManager::processHover 0x40e360 (the local human's turn: the
// rollover text, the pointer - arrow, walk/sail with 0..3 more turns, sword, exchange, event, anchor, the hero, town and
// shipyard selections - and what a click will do), processWaitingHover 0x40deb0 (another player's turn: the text, the
// own heroes and towns), getNormalCursor 0x40e280, the inlined getGarrisonCursor, inMapArea 0x407ac0 and
// mouseInScrollZone. The pathfinder (seedTo, the search's cell), the mouse and the window's own hover are the host's.
struct PathCellInfo {
    bool visited = false;  // pathCell bit 0 (m_visited)
    int32_t cost = 0;      // pathCell m_cost
};
struct HoverHost {
    std::function<void(int frame)> setPointer;       // mouseManager::setPointer GOG 0x50cca0 (frame, ADVENTURE_SET)
    std::function<int()> pointerFrame;               // mouseManager::getFrame
    std::function<void(int& x, int& y)> mouseCoords;  // mouseManager::mouseCoords GOG 0x50d500
    std::function<void(Point target)> seedTo;        // advManager::seedTo
    std::function<std::optional<PathCellInfo>(Point p)> pathCell;  // g_searchArray->getCell(p, 0); nullopt: none
    std::function<void()> clearPath;                 // g_searchArray->clearPath
    std::function<void(int x, int y)> windowHover;   // TAdventureMapWindow::processHover GOG 0x403010
};
struct HoverControl {
    AdvMapWorld::Rect mapRect;                        // m_advWindow->m_mapWidget
    uint8_t curPlayerBit = 0;                         // g_curPlayerBit 0x69ccc4: the acting player's vision bit
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;  // akAdvObjectTypeTraits: blocksLanding
    std::array<bool, 8> localHuman{};                 // playerData::isLocalHuman of each player (+0xe1, +0xe2)
};
// inMapArea(x, y): x against the map widget's y + width (the original's typo), y against its y + height.
bool InMapArea(const HoverControl& c, int x, int y);
// getNormalCursor(cell): over a monster's zone (the vision word's bit 0x100) the sword unless the trigger blocks
// landing; sailing: the boat (the boat event pointer for a trigger on water); a trigger: the event pointer (on water
// only a shipwreck's); else the walk pointer. nullopt: not reproduced.
std::optional<int> NormalCursor(const AdvMapView& v, const AdvMapWorld& w, const HoverControl& c,
                                const map::MapCell& cell);
// town::hasGarrison GOG 0x5bdfe0: a visiting hero, or creatures in town::getArmy() GOG 0x5c1460 (the garrison hero's
// army when the town has one, else the town's own slots). nullopt: a garrison hero id past the heroes (the original
// reads past its table).
std::optional<bool> TownHasGarrison(const AdvMapWorld& w, const game::TownState& t);
// processHover(mouseX, mouseY) / processWaitingHover: 1, or nullopt when not reproduced (the view may then be partly
// changed).
std::optional<int> ProcessHover(AdvMapView& v, const AdvMapWorld& w, const HoverWorld& h, const HoverControl& c,
                                const HoverHost& host, int mouseX, int mouseY);
std::optional<int> ProcessWaitingHover(AdvMapView& v, const AdvMapWorld& w, const HoverWorld& h, const HoverControl& c,
                                       const HoverHost& host, int mouseX, int mouseY);

// type_quest::getQuestDescription (the nine quest types' 0x56d410 .. 0x572670): the text group's fourth format (5·type
// + 3 of the seer or guard column of the quest's variant) with the level, the skills, the defeated hero's name (the
// hero setDefaultText found), the monster's plural name, the artifacts, the creatures, the resources, the hero to be or
// the player's colour in lower case. nullopt: what the original does past its tables (a variant outside 0..2, no
// defeated hero, a hero or player outside the lists) or a format FormatText does not reproduce.
std::optional<std::string> QuestDescription(const map::Quest& q, const map::QuestTextContext& c);
// The quest's getRequirementText (the nine classes' virtual: 0x56d3e0, 0x56d960, 0x56e240, 0x56ea30, 0x56f5f0,
// 0x5704e0, 0x571580, 0x572060, 0x572650) and its log text: TSeerHut::getSeerLogText 0x574070 (the log format with the
// requirement and the seer's name) or TQuestGuard::getQuestLogText 0x572d60 (seerName null: the requirement only). The quest log shows them.
// questActiveforPlayer (inlined): a quest whose log format is not empty and whose hut or guard the player met.
std::optional<std::string> QuestRequirementText(const map::Quest& q, const map::QuestTextContext& c);
std::optional<std::string> QuestLogFormat(const map::Quest& q, const map::QuestTextContext& c);
std::optional<std::string> QuestLogText(const map::Quest& q, const map::QuestTextContext& c, const std::string* seerName);
// TSeerHut::getName: the seer names' entry of the hut's signed name byte; nullopt outside the names.
std::optional<std::string> SeerName(const map::SeerHut& hut, const std::vector<std::string>& names);

// armyGroup::getArmySizeName(count, form) and getArmyName(type, count).
const char* ArmySizeName(const HoverTexts& t, int count, int form);
const char* ArmyName(const HoverTexts& t, int type, int count);
// getArmyHelpText(army, showFullList): the guards' description ("Guarded by Several Imps").
std::string ArmyHelpText(const HoverTexts& t, const map::Army& army, bool showFullList);

}  // namespace h3::ui::advmap
