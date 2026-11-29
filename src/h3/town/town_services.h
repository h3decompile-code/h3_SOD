#pragma once
// The town screen's services for the human player: the blacksmith, the mage guild's spellbook, the tavern, the
// shipyard, buying a building from the hall and the Grail offered at the hall. Reference is the original English GOG
// exe (GOG addresses, ENG HD in parentheses); ported from homm3-decomp's source (src/townmgr.cpp, town.cpp), checked
// against the instructions; the diff test Diff_TownServices (tests/difftest/diff_town_actions.cpp) runs the image's
// doBlacksmith and handleMageGuildClick with their windows patched:
//  - doBlacksmith 0x5d1d30 (0x5d2130) and the buy button of TBlacksmithWindow::TBlacksmithWindow 0x5d1360 (0x5d1760)
//    (g_blacksmithMachines 0x642e90, g_blacksmithArtifacts 0x6aa9f8);
//  - townManager::handleMageGuildClick 0x5ce560 (0x5ce960) with the town's giveSpells that townManager::main runs
//    after it;
//  - doTavern 0x5d8080's hire button and townManager::doTownTavern 0x5d82b0 (0x5d86b0): town::hire (h3/adv/ai_hire.h)
//    and the visitor's special building effects (h3/adv/town_buy.h);
//  - the shipyard arm of townManager::main 0x5d3240 with TShipWindow's buy button and game::getBoatsBuilt 0x4ccdd0:
//    game::createBoat (h3/adv/garrison.h), the boat building (20), 1000 gold and 10 wood of the local player;
//  - townManager::buyBuild 0x5d5f30 (0x5d6330) (the payment) and townManager::buildObj 0x5d6a80 (0x5d6e80) (the
//    building; the animation is the screen's);
//  - townManager::handleHallClick 0x5d30d0 (0x5d34d0): the Grail built from the hall, with
//    VictoryConditionStruct::checkForGrailBuildingWin.
// Not diff-tested on their own (their windows are modal; the state changes are the tested functions named): the
// tavern, the shipyard, buyBuild/buildObj and the hall's Grail.
#include <array>
#include <cstdint>
#include <optional>

#include "h3/adv/ai_hire.h"
#include "h3/adv/town_buy.h"
#include "h3/content/ids.h"
#include "h3/game/game_ids.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_tail.h"

namespace h3::town {

// The blacksmith's war machines: the artifact and the creature.
constexpr int32_t kSmithBallista = content::Raw(content::ArtifactId::Ballista);
constexpr int32_t kSmithFirstAidTent = content::Raw(content::ArtifactId::FirstAidTent);
constexpr int32_t kSmithAmmoCart = content::Raw(content::ArtifactId::AmmoCart);
constexpr int32_t kSmithBallistaCreature = content::Raw(content::CreatureId::Ballista);
constexpr int32_t kSmithFirstAidTentCreature = content::Raw(content::CreatureId::FirstAidTent);
constexpr int32_t kSmithAmmoCartCreature = content::Raw(content::CreatureId::AmmoCart);

struct ServicesWorld {
    map::NewMapGame* game = nullptr;
    adv::TownBuyContext* buy = nullptr;         // buildBuilding and the special building effects (buy->own: the tables)
    map::OwnedArtifactContext* artifacts = nullptr;  // hero::giveArtifact
    adv::HireWorld* hire = nullptr;             // town::hire
    int32_t currentPlayer = 0;                  // g_currentPlayer
    bool currentLocalHuman = true;              // g_currentPlayer->isLocalHuman()
    int32_t localPlayer = 0;                    // game::getLocalPlayerGamePos
    bool inCampaign = false;                    // [0x69774c]
    // g_blacksmithArtifacts 0x6aa9f8 (a CRT initializer's records) and g_blacksmithMachines 0x642e90.
    // Per town type: Castle, Rampart, Tower, Inferno, Necropolis, Dungeon, Stronghold, Fortress, Conflux.
    std::array<int32_t, game::kTownTypeCount> blacksmithArtifacts{
        kSmithBallista, kSmithFirstAidTent, kSmithAmmoCart, kSmithAmmoCart, kSmithFirstAidTent,
        kSmithBallista, kSmithAmmoCart, kSmithFirstAidTent, kSmithBallista};
    std::array<int32_t, game::kTownTypeCount> blacksmithMachines{
        kSmithBallistaCreature, kSmithFirstAidTentCreature, kSmithAmmoCartCreature, kSmithAmmoCartCreature,
        kSmithFirstAidTentCreature, kSmithBallistaCreature, kSmithAmmoCartCreature, kSmithFirstAidTentCreature,
        kSmithBallistaCreature};
};

// TBlacksmithWindow's buy button: the current player is the local human, the local player has the machine's gold, and
// the visitor of the viewed town (townManager's) does not have the artifact. nullopt: no visitor when the gold is
// there (the original reads through NULL), a town type outside 0..8.
std::optional<bool> BlacksmithCanBuy(const ServicesWorld& w, const game::TownState& viewed, int32_t townType);
// doBlacksmith GOG 0x5d1d30 (hero, townType) after the window: without a hero only a message; bought (dialogReturn
// 0x7802) by the local human: the hero gets the machine (giveArtifact(art, 1, 1)) and the current player's GOLD loses
// every resource of the machine's cost (the original subtracts all seven from gold). 0 or kNotReproduced.
int Blacksmith(const ServicesWorld& w, int32_t hero, int32_t townType, bool bought);

// handleMageGuildClick: the visitor (else the garrison hero) without a spellbook, for the local human: in campaign 14
// hero 45 is refused; under 500 gold a message; else the prompt (accept: the spellbook, 500 gold of the current
// player). A declined prompt leaves without the guild's window. Then townManager::main's giveSpells(none).
enum class SpellbookOffer { None, Refused, CannotAfford, Declined, Bought };
std::optional<SpellbookOffer> MageGuild(const ServicesWorld& w, int32_t town, bool accept);

// The tavern: doTavern's hero (the first slot's, else the second's; -1 none) and its hire button (the local player's
// gold, a hero, fewer than 8 heroes, and in a town no visitor); townManager::doTownTavern: town::hire for the local
// player, then the town's special building effects on the new visitor. 0 or kNotReproduced.
int32_t TavernHero(const ServicesWorld& w);
bool TavernCanHire(const ServicesWorld& w, const game::TownState& t, int32_t hero, int32_t heroGoldCost);
int TavernHire(const ServicesWorld& w, int32_t town, int32_t hero);

// The shipyard: game::getBoatsBuilt (the allocated boats) below 64 opens the window; its buy button needs the local
// human, 1000 gold and 10 wood of the local player; buying: createBoat at the town's boat cell for the local player
// (type 1), and when it got an id the boat building (buildObj(20)) and the local player pays.
int32_t BoatsBuilt(const map::NewMapGame& g);
bool ShipyardCanBuy(const ServicesWorld& w);
int BuyBoat(const ServicesWorld& w, int32_t town);

// townManager::buyBuild's payment (the cost's listed resources from the current player) and buildObj (nothing when the
// building is built or included; else buildBuilding(b, true, true)). 0 or kNotReproduced.
int BuyBuild(const ServicesWorld& w, int32_t town, int32_t b);
int BuildObj(const ServicesWorld& w, int32_t town, int32_t b);

// townManager::handleHallClick's Grail: the visitor (else the garrison hero) carries the Grail (2), the town has no
// grail building built, the current player is the local human: a legal grail building is built when the player
// accepts (the Grail taken, buildObj(26), the grail-building victory with checkEndGame); otherwise the "lacks faith"
// message once (game+0x90). Returns whether the hall opens afterwards. nullopt: not reproduced.
std::optional<bool> HallClick(const ServicesWorld& w, int32_t town, bool accept);

// VictoryConditionStruct::checkForGrailBuildingWin: the build-grail victory with an active player whose local player is
// alive: a town of the local player's team at the condition's position (any: x -1) with the grail building (built or
// included) wins for its owner (the header's winner fields set). nullopt: a local player or a town outside the lists.
std::optional<bool> GrailBuildingWin(const ServicesWorld& w);

}  // namespace h3::town
