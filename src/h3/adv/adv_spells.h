#pragma once
// The adventure manager's spells and teleports. Reference is the original English GOG exe (ENG HD addresses in
// parentheses); ported from homm3-decomp's source (src/advspells.cpp, advmgr.cpp, hero.cpp, event_record.cpp),
// checked against the instructions and the diff tests of the AI's moves (tests/difftest/diff_ai_move.cpp):
//  - advManager::teleportTo 0x41d930 (0x41dab0) with game::recordTeleport 0x49cf50 (0x49d0d0), game::setVisibility
//    and hero::getVisibility (h3/game/hero_level.h: ScoutingRadius), advManager::hideRoute 0x419300 (0x419260);
//  - advManager::castSpell 0x41c490 (0x41c610) with the inlined flight, waterWalk, identify (Visions) and disguise,
//    hero::fly 0x4e59a0, hero::walkOnWater 0x4e5dd0, hero::useSpell 0x4d92d0, hero::getManaCost 0x4e5240,
//    advManager::summonBoat 0x41c8a0 (0x41ca20) with hero::findSummonableBoat and game::createBoat
//    (h3/adv/garrison.h).
// Not modelled: the screen (the fizzles, the radar, the redraws, the samples and their waits, the elevation image, the
// view's origin), network play. The messages of a local human go to AdvSpellWorld::message (unset: refused when one
// would open). The windows of Scuttle Boat, the View spells, Dimension Door and Town Portal (the human's choices) are
// refused here; h3/play/human_turn.h casts the last three for a human.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/adv/hero_context.h"
#include "h3/adv/ownership.h"

namespace h3::adv {

// What the spells and teleports read besides the hero context.
struct AdvSpellWorld {
    HeroContextWorld* context = nullptr;   // the game, the current player, the advManager fields
    OwnershipContext* own = nullptr;       // tables, the local player (records, setVisibility), replaying
    const game::HeroLevelConstants* levels = nullptr;  // hero::getVisibility's scouting radii
    // genrltxt's rows (the spells' messages).
    const std::vector<std::string>* general = nullptr;
    // normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0) GOG 0x4f6570 of the spells; unset: refused.
    std::function<void(const std::string& text)> message;
};

// advManager::hideRoute(updateScreen, removeTarget, changeButton): nothing unless the current player is a local human
// or g_debugLevel and g_aiHeroMoveActive are set; removeTarget clears the current hero's destination (x, y -1); the
// route shown (+0x4c) is cleared. 0 or kNotReproduced (a current hero past the heroes).
int HideRoute(HeroContextWorld& w, bool updateScreen, bool removeTarget, bool changeButton);

// advManager::teleportTo(hero, point, sample, isRemoteMove, drawChanges, isReplay): without drawChanges
// completeDrawEnabled is 0 for the call (restored at the end); a teleport record unless remote or replay;
// setHeroContext(hero, 0, 0, drawChanges) (wasMobilized kept); with drawChanges or a local human current player the
// draw flag from the hero's and the destination's vision (drawChanges for a computer player); hideRoute(1, 1, 1) when
// drawing; a remote hero leaves its cell; the position; setVisibility(point, g_netLocalGamePos, the hero's scouting
// radius, isRemoteMove); unless drawing for an own move the cursor is not drawn (a remote hero back on its cell);
// demobilizeCurrHero(0, drawChanges) when the hero was not mobile; the ambient terrain when drawing; reseed. 0 or
// kNotReproduced.
// The sample (null: none: the computer's moves, the gates, the whirlpools) is loadPlaySample'd when drawing or for a
// local human player, and waited for after the fizzle (drawn only).
int TeleportTo(AdvSpellWorld& w, int32_t hero, uint32_t point, bool isRemoteMove, bool drawChanges, bool isReplay,
               const char* sample = nullptr);
// game::recordTeleport GOG 0x49cf50 (hero, point): the type_record_teleport TeleportTo pushes (player: the byte of
// g_netLocalGamePos; the source's bits outside x / y / z are the original's stack garbage, 0 here).
map::PlayRecord TeleportRecord(const game::HeroState& h, int32_t hero, uint8_t player, uint32_t point);

// summonBoat's / skuttleBoat's fizzle of a boat at (x, y) of the view: SLimitData(32·(x - origin.x) - 32, 32·(y -
// origin.y) - 32, 32·(x - origin.x + 3), 32·(y - origin.y + 2)) clipped to g_advMapViewLimits (8, 8, 615, 551), then
// saveFizzleSourceX, completeDraw(0), fizzleForwardX(.., -1) and, with updateScreen, updateScreen(0, 0)
// (HeroContextWorld::areaFizzle).
void BoatFizzle(HeroContextWorld& c, int32_t x, int32_t y, bool updateScreen);

// hero::useSpell GOG 0x4d92d0 (cost): the mana less the cost, at least 0; with the adventure manager active and
// g_currentPlayer a local human, m_advWindow->updateHeroLocator(-1, 1, 1) (HeroContextWorld::heroLocatorRedraw).
void UseSpellCost(game::HeroState& h, int32_t cost, HeroContextWorld& c);

// akSpellTraits[spell].m_sample, the spell's sound for loadPlaySample / launchSample (null: past the table).
const char* SpellSample(const AdvSpellWorld& w, int32_t spell);
// hero::useSpell(getManaCost(spell, NULL, the hero's magic ground)) 0x4d92d0: the mana less the cost, not below 0.
// 0 or kNotReproduced.
int UseSpell(game::HeroState& h, int32_t spell, const AdvSpellWorld& w);
// hero::getManaCost(spell, 0, getSpecialTerrain()) of UseSpell without the charge. nullopt: not reproduced.
std::optional<int32_t> HeroSpellCost(const game::HeroState& h, int32_t spell, const AdvSpellWorld& w);
// hero::getSpellLevel(spell, the hero's magic ground). nullopt: not reproduced.
std::optional<int32_t> HeroSpellLevel(const game::HeroState& h, int32_t spell, const AdvSpellWorld& w);

// advManager::castSpell(spell) for the current hero (none: nothing) at its mastery on its magic ground: Summon Boat
// (0: a free water neighbour in g_normalDirTable's order, sRandom(1, 100) against the mastery's bonus, the
// summonable boat moved there or at advanced mastery a new one; the mana), Fly (6, not in a boat; the flight level and
// the mana; nothing when flying already or with Angel Wings; in a boat a message for any player), Water Walk (7: in a
// boat, or not walking on water and without the Boots of Levitation), Visions (2; a local human's message), Disguise
// (4). Summon Boat's refusals ("already at sea", "no water", "none available", "failed") are a local human's messages.
// 0 or kNotReproduced (the other spells' windows, a message without AdvSpellWorld::message).
int CastSpell(AdvSpellWorld& w, int32_t spell);

}  // namespace h3::adv
