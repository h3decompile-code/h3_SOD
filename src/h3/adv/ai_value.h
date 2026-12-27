#pragma once
// The AI valuations the adventure-map search uses in its own searches (types 4 and 5). Checked against the
// instructions (identical code in both builds; ENG addresses, RUS in parentheses):
//  - aiResourceCost 0x527150 (0x526fa0) (playerData*) and 0x5271a0 (0x526ff0) (player number);
//  - the quests of quest guards: type_quest::hasExpired 0x56cf80 (0x56ccb0); isSatisfied (vtable +8) of
//    type_experience_quest 0x56d760 (0x56d4a0), type_skill_quest 0x56dc50 (0x56d9d0), type_defeat_hero_quest 0x56e5e0
//    (0x56e340), type_monster_quest 0x56ed50 (0x56ea90), type_artifact_quest 0x56f950 (0x56f6d0) with hero::hasArtifact
//    0x4d9420 (0x4d9130), type_creature_quest 0x5708b0 (0x570640), type_resource_quest 0x5718d0 (0x571670),
//    type_be_hero_quest 0x572020 (0x571e60), type_belong_to_player_quest 0x572750 (0x572540); getAIPaymentValue
//    (vtable +4) of type_artifact_quest 0x56f6f0 (0x56f460), type_creature_quest 0x5705d0 (0x570350),
//    type_resource_quest 0x571680 (0x571410), the others 0x50ce90 (returns 0).
// aiValueOfEvent (0x52c1f0 (0x52c040) -> 0x528520 (0x528370); the RUS body is 5 bytes longer) is not ported yet and
// aiGetValueOfArtifact 0x433aa0 (0x433970) is ported in ai_artifact.h (AiValueOfArtifactForPlayer): the search takes
// both as inputs (SearchAi), which the adventure state fills.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/game/creatures.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_quests.h"

namespace h3::adv {

// The parts of a playerData (game+0x20ad0 + p·0x168) the AI's valuations read.
struct AiPlayer {
    std::array<int32_t, 7> resources{};     // +0x9c: wood, mercury, ore, sulfur, crystal, gems, gold
    std::array<double, 7> resourceValue{};  // +0x128: what the AI thinks one unit of each resource is worth
    std::vector<uint32_t> shipyards;        // +0x8c: vector<type_point>, shipyard cells the AI may buy boats at
};

// aiResourceCost(player, cost): total = _ftol(cost[i] · resourceValue[i] + total) over the seven resources (x87 at
// 53-bit precision: double products and sums).
int32_t AiResourceCost(const AiPlayer& p, const int32_t* cost);

// OORR-Q7-10: g_aiPlayers[player].m_resourceValue (GOG 0x692950 + 0x98 * player + 0x60) read unchecked for a player
// outside 0..7 (an ownerless hero of a hacked save: aiResourceCost(hero->m_owner, ...), the purchaser's cost weights).
// Players -1..-6 put the seven doubles on the tail of g_aiEventVisibilityValues (GOG 0x6925ac, 232 dwords set once
// at startup) and the four .bss bytes between it and g_aiPlayers (0x69294c, never written: 0); the others on run-time
// exe globals (nullopt: not reproduced).
std::optional<std::array<double, 7>> AiOverlaidResourceValues(int32_t player);

// The game date (game+0x1f63e day, +0x1f640 week, +0x1f642 month), as type_quest::hasExpired reads it.
struct GameDate {
    uint16_t day = 1, week = 1, month = 1;
};

// What a quest's class keeps at run time and our map::Quest does not.
struct QuestState {
    uint32_t defeatedBy = 0;  // type 3 (+0x48): the players that defeated the hero (bit per player)
    int32_t killer = -1;      // type 4 (+0x4c): the player that killed the monster
};

// type_quest::hasExpired GOG 0x56ccb0: a deadline (+0x3c) of 0 or more below the day number (int16)((month·4 + week −
// 5)·7 + day).
bool QuestHasExpired(const map::Quest& q, const GameDate& d);

// The quest's isSatisfied(hero): 1 level (+0x40) ≤ the hero's level; 2 each primary skill (attack and defense at least
// 0, power and knowledge at least 1, at most 99) ≥ the required one (signed bytes); 3 the owner (0..7) is in
// defeatedBy; 4 the owner (0..) is the killer; 5 every artifact (none: false) in a body slot or the backpack; 6 every
// creature type (none: false) in the army at least its count; 7 the owner's (0..) resources each at least the quest's;
// 8 the hero's identifier is the value; 9 the owner is the value. ownerResources: the owner's resources (only type 7,
// with an owner of 0 or more). nullopt: a quest type outside 1..9, more creature types than counts, or type 7 without
// the owner's resources (the original reads past the arrays or calls through another vtable).
std::optional<bool> QuestIsSatisfied(const map::Quest& q, const QuestState& s, const game::HeroState& h,
                                     const std::array<int32_t, 7>* ownerResources);

// The quest's getAIPaymentValue(player): 5 the sum of artifactValue(artifact, player) (aiGetValueOfArtifact({a, −1},
// player)); 6 the sum of the creatures' AI value times their counts (wrapping); 7 aiResourceCost of the player
// number's resource values (player: the AI player); the others 0. nullopt: a quest type outside 1..9, a creature past the
// table, more creature types than counts, type 7 without a player, or what artifactValue does not reproduce.
using ArtifactValue = std::function<std::optional<int32_t>(int32_t artifact, int32_t player)>;
std::optional<int32_t> QuestAiPaymentValue(const map::Quest& q, int32_t player, const std::vector<game::CreatureInfo>& creatures,
                                           const AiPlayer* playerData, const ArtifactValue& artifactValue);

// hero::hasArtifact(id): in one of the 19 body slots or the 64 backpack entries.
bool HasArtifact(const game::HeroState& h, int32_t artifact);

// Which of an artifact quest's required artifacts the hero lacks (true: missing). The original tests each one against
// the hero. With SoD_SP's Development (HiHooks on type_artifact_quest's isSatisfied and doProgressDialog vtable slots
// 0x641890 / 0x641898, handlers 0x10010630 / 0x100107e0) a copy of the hero (0x406410) is tested and each artifact it
// has is removed from the copy (hero::removeArtifact(id): not a spell scroll; the backpack first, else a body slot),
// so two required copies need two owned ones.
std::vector<bool> QuestArtifactsMissing(const map::Quest& q, const game::HeroState& h);

}  // namespace h3::adv
