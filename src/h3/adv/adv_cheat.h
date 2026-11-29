#pragma once
// The adventure map's cheat codes: checkAdvCheatCode GOG 0x402450 (the chat line of a single-player game,
// CAdventurMapChatEdit::sendChat), with TCheatCode::encode GOG 0x402a30 (combat::EncodeCheatCode) and
// markGameAsCheated (inlined). The screen calls are the caller's (hooks).
#include <cstdint>
#include <functional>
#include <string>

#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/town_setup.h"

namespace h3::adv {

// What checkAdvCheatCode reads and writes besides the game.
struct AdvCheatWorld {
    map::NewMapGame* game = nullptr;
    int32_t currentPlayer = -1;   // g_currentPlayer [0x69ccb0] (-1: NULL; the original reads through it: refused)
    int32_t localPlayer = 0;      // g_netLocalGamePos [0x69cca8]: whatisthematrix's player
    const game::HeroTables* tables = nullptr;
    const game::HeroWorld* heroWorld = nullptr;           // getMobility
    game::HeroLevelWorld* level = nullptr;                // nwcneo: giveExperience's checkLevel, isLocalHuman
    const game::HeroLevelConstants* levelConstants = nullptr;  // getExperience, resetAllPlayerVisibility
    map::OwnedArtifactContext* artifacts = nullptr;       // giveArtifact (the caller fills it for the current hero)
    map::TownWorld* towns = nullptr;                      // setVisibility / resetVisibility
    const std::vector<std::string>* general = nullptr;    // genrltxt: 2 (the experience limit), 261 (the cheater)
    uint8_t* cheater = nullptr;           // game+0x1f69c (m_isCheater)
    uint8_t* campaignCheater = nullptr;   // game+0x1f458's m_isCheater when g_inCampaign [0x69774c] (else null)
    uint8_t* buildAllBuildings = nullptr;  // g_buildAllBuildings [0x6aaa5c] (nwczion toggles it)
    uint8_t* saturated = nullptr;          // ResourceManager::SaturatedGraphicsEasterEgg [0x69e5b0]
    // advManager::updBottomView(1, 1, 1) GOG 0x415de0, redrawAdvScreen(1, 0) GOG 0x417420,
    // m_advWindow->updateResourceDisplay(1, 1) (TResourceDisplay::update GOG 0x558f20): the screen.
    std::function<void()> updateBottomView, redrawAdvScreen, updateResourceDisplay;
    // advManager::reseed(0, 0) GOG 0x40ec80 (the current hero's search array recomputed).
    std::function<void()> reseed;
    // advManager::viewPuzzle GOG 0x41a7f0: 0 or kNotReproduced. Unset: refused.
    std::function<int()> viewPuzzle;
    // checkEndGame(forceWin) GOG 0x4f2ce0: 0 or kNotReproduced (the caller says whether the game ended). Unset: refused.
    std::function<int(int32_t forceWin)> checkEndGame;
    // ResourceManager::RemapGraphics GOG 0x559e30 (on false) / SaturateGraphics GOG 0x55a020 (on true).
    std::function<void(bool saturated)> graphics;
    // The experience limit's normalDialog(text, 1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0) for a local human (nwcneo).
    std::function<void(const std::string& text)> limitDialog;
};

// checkAdvCheatCode GOG 0x402450: the line encoded and compared with the sixteen codes (_strcmpi). With a current hero
// (g_currentPlayer's m_currHeroId): nwctrinity / nwcagents fill the empty army slots with 5 archangels / 10 black
// knights (armyGroup::add, updBottomView); nwclotsofguns gives the ammo cart, ballista and first aid tent the hero has
// nowhere (hasArtifact: body or backpack; giveArtifact(art, 0, 0)); nwcneo the experience to the next level
// (getExperienceIncrement, giveExperience(inc, 1, 1): the limit's window for a local human); nwcfollowthewhiterabbit
// and nwcmorpheus set flag bits 22 and 23 (luck, morale; updBottomView); nwcnebuchadnezzar bit 24 and the movement and
// its maximum to getMobility; nwcthereisnospoon 999 mana, a spellbook when not wielding one (giveArtifact(book, 1, 1))
// and all 70 spells (updBottomView). Without a hero: nwcoracle (the current player's extra puzzle pieces 0x30,
// viewPuzzle); nwcwhatisthematrix (setVisibility(0, 0, level, local, 200, 0) on every level, reseed with a hero,
// redrawAdvScreen); nwcignoranceisbliss (resetVisibility(0, 0, level, -1, 200) on every level,
// resetAllPlayerVisibility, reseed with a hero, redraw); nwctheconstruct (+100000 gold, +100 of the rest,
// updateResourceDisplay); nwcbluepill / nwcredpill (checkEndGame(2) / (1)); nwczion (g_buildAllBuildings toggled);
// nwcphisherprice (the saturated palette toggled, the graphics remapped or saturated, redraw; no cheat mark). A hero
// code without a hero falls through to the codes after it. A code used makes the line genrltxt 261 and marks the game
// (m_isCheater, the campaign's too). 0 or kNotReproduced (refused names the step).
int CheckAdvCheatCode(std::string& line, AdvCheatWorld& w, const char** refused = nullptr);

}  // namespace h3::adv
