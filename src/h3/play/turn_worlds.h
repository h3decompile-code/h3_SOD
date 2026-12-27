#pragma once
// The worlds of a player's turn (play::AiTurn's; also used by the turn's start and the human player's commands in
// h3/play: next_player.cpp, human_turn.cpp). Private to src/h3/play.
#include "h3/play/ai_turn.h"

namespace h3::play {

// Every world of the turn (the members point into each other: built in place, never moved).
struct AiTurn::Worlds {
    // aiGetValueOfArtifact's world (the luck and morale towns, the heroes, the AI's resource values).
    combat::LuckMoraleWorld towns;
    game::HeroWorld artifactHeroWorld;
    adv::AiArtifactWorld av;
    // The turn: the growth, the purchases, the creatures, the level world.
    adv::GrowthWorld gw;
    adv::AiTurnContext tc;
    game::HeroWorld levelHeroWorld;
    game::HeroLevelWorld lev;
    std::vector<adv::HeroUnder> under;
    adv::OwnershipContext oc;
    std::unique_ptr<game::HeroLook> look;  // the heroes' look on this turn's map
    adv::TownBuyContext buy;
    std::array<std::array<double, 7>, 8> values{};
    adv::AiCreatureWorld cw;
    // aiValueOfEvent's world and the search's valuations.
    adv::AiEventWorld ew;
    combat::AiCombatWorld ecw;
    adv::GrowthWorld egw;
    std::vector<adv::QuestState> questStates;
    adv::SearchAi searchAi;
    // The destinations' search world.
    game::HeroWorld hw;
    adv::SearchWorld sw;
    adv::DestinationWorld dw;
    // startTurn's and endTurn's checks (their own search world).
    game::HeroWorld checkHeroWorld;
    std::array<uint8_t, 8> keymasters{};
    adv::SearchWorld csw;
    adv::SearchArray checkSearch;
    adv::TownCheckWorld townChecks;
    adv::PuzzleWorld pw;
    std::bitset<48> removed;
    adv::StartTurnWorld stw;
    map::RandomObjectsContext objects;
    adv::HireWorld hire;
    adv::EndTurnWorld etw;
    adv::TurnVarsWorld vars;
    // The adventure manager's side of the moves.
    adv::AdvMoveHost host;
    adv::HeroContextWorld hc;
    adv::AdvStepWorld step;
    adv::AiEventVisitWorld events;
    adv::AdvSpellWorld spells;
    adv::MoveWorld mw;
    adv::TownVisitWorld townVisit;
    // The visits.
    game::EndGameState es;
    combat::AiCombatWorld acw;
    game::VictoryContext vc;
    adv::VisitWorld vw;
    const char* refused = nullptr;
    adv::AiTurnSteps steps;
};

}  // namespace h3::play
