# Victory and loss conditions, the end of the game

Port: `src/h3/game/victory.*` (namespace `h3::game`). Tests: `Diff_VictoryConditions`, `Diff_EndGameCallSites`
(`tests/difftest/diff_victory.cpp`). Reference: the GOG exe (GOG addresses first, ENG HD in parentheses).

## The structures (in mapInfo = game+0x1f86c)

VictoryConditionStruct at +0x30 (0x4c bytes):

| off | field | | off | field |
|---|---|---|---|---|
| +0x30 | type (i8, −1 none) | | +0x54 | hall level (i8: 0 town hall 11, 1 city hall 12, 2 capitol 13) |
| +0x31 | allowNormalVictory | | +0x55 | castle level (i8: 0 fort 7, 1 citadel 8, 2 castle 9) |
| +0x32 | appliesToComputer | | +0x58..+0x60 | hero x, y, z (i32; resolved by validateVictoryLossConditions) |
| +0x34 | artifact (i32) | | +0x64 | hero id |
| +0x38 | creature (i32) | | +0x68..+0x70 | monster x, y, z |
| +0x3c | creature count | | +0x74 | days (survival) |
| +0x40 | resource | | +0x78 | gameWon (u8) |
| +0x44 | amount | | +0x79 | winner (i8) |
| +0x48..+0x50 | town x, y, z | | | |

Types: 0 artifact, 1 creatures, 2 resources, 3 upgrade town, 4 grail, 5 defeat hero, 6 capture town, 7 defeat monster,
8 flag dwellings, 9 flag mines, 10 transport artifact, 11 defeat all monsters, 12 survive.

LossConditionStruct at +0x7c (0x24 bytes): type (0 town, 1 hero, 2 time), town x/y/z +0x80, hero x/y/z +0x8c,
hero id +0x98, days (i16) +0x9c, gameLost +0x9e, loser (i8) +0x9f.

## Findings

- Points compare as the packed type_point fields: x and y 10 bits, z 4 bits (condition words masked; town bytes
  +5..+7, z & 0xf). "Any town" for the grail is the point (−1, −1, −1), i.e. (0x3ff, 0x3ff, 0xf).
- Most checks start with `g_currentPlayer` set and the local player (`g_netLocalGamePos`) not dead; the "current
  player" record (heroes, towns, resources) is `g_currentPlayer`, the winner written is `g_netLocalGamePos` (or the town
  owner / hero owner where the source says so).
- isHumanAlly(local) is the team scan with `game::isHuman` (a player outside 0..7 reads player 0); a negative local
  player or team skips it to appliesToComputer.
- checkForArtifactWin: the campaign piece sets (campaign 7 map 1; 18 maps 8, 9) are checked on the campaign indices
  only (game+0x1f45c, +0x1f45a), not on g_inCampaign, and before the condition's type; `g_currentPlayer->isHuman()`
  is called without a NULL check. The pieces vector is shared by the heroes (pieces found on different heroes add up).
  Pieces: 7 → 0x0b, 0x11, 0x1d; 18/8 → 0x21, 0x20, 0x24; 18/9 → 0x23, 0x1f, 0x22.
- A combination counts when one hero carries all its parts (popcount of the bitset, loop until the last part);
  checkForArtifactTransportWin then names the local player as the winner, not the hero's owner.
- "Defeat all monsters" (11) and "survive" (12) set gameWon without a winner; displayVCWinLoss counts them as won
  for the local side. The survival day count is 16-bit ((month·4 + week − 5)·7 + day, truncated); the time limit's is
  32-bit against the i16 limit, and its loser is the local player at the time of the check.
- displayVCWinLoss "defeat hero" gives a result only when the winner is on the local player's team; otherwise the
  loss condition is displayed too (displayLCWinLoss runs whenever the victory display had no result).
- getArmyName in the creature message: "" outside 0..150 (the bound is the constant 150, one past the table:
  type 150 reads past it — refused).
- game::getPlayerName changes the player's name: a computer still named genrltxt 469 or a human named "" gets its
  colour's name (from the owner byte +0); the first letter is upper-cased. The defeat messages call it.
- checkEndGame (0x4f2ce0): guards g_thisNetGotAdventureControl, g_inSetup (= the newMap flag 0x698400), g_gameOver,
  the latch 0x69958c. checkPlayerLoss is inlined: players 0..7 (not g_gamePlayerCount); no heroes and no towns →
  playerDead (+ the defeat message, timed 5 s for another player); no towns: countdown −1 → 7 (a warning to the
  local human on its turn), countdown 0 → playerDead (banished message); with a town the countdown is −1.
  game::nextPlayer decrements the current player's countdown after its turn when it is positive. The enemy count uses
  getLocalPlayerGamePos (hot seat: the local player if human, else the last human; otherwise g_localGamePos) and only
  isDead. forceWin 1/2 return early (the solo seat is not restored; the game is over then anyway).
- playerDead claims the dead player's mines with claimMine(i, −1, 1): a claim-mine record (vtable 0x63debc) and,
  because the action type is not 0, the flag-mines check and a nested checkEndGame (a no-op under the latch when
  playerDead runs inside checkEndGame, a real one otherwise).
- claimGenerator in play moves the dwelling bonus of the dwelling's first creature between the owners' towns of the
  creature's town type (generator::updateBonus 0x4b87a0); RoE elementals are skipped.
- The result for the caller: g_gameOver with g_defeatedAllPlayers (1 won, 0 lost), g_normalVictory (the standard
  victory, +25 in game::getBaseMapScore). getBaseMapScore = (g_grailOwner is the local player ? 25 : 0) −
  (turn + 10) / (towns + 5) + (normal ? 25 : 0) + 200; getMapScore multiplies by 0.8/1/1.3/1.6/2 (difficulty) and
  truncates.

## genrltxt lines

6 player defeated (%s), 7 last-town warning, 8 banished (you), 9 banished (%s), 96 you are defeated, 250/251 capture
town, 252 lose town, 253 defeat hero, 254 lose hero, 255 time limit, 277/278 creatures, 279/280 resources,
281/282 artifact, 283/284 upgrade, 285/286 grail, 287/288 monster, 289/290 dwellings, 291/292 mines, 293/294 transport,
469 the computer's default name, 660 the standard victory, 671 an ally lost its hero, 714/764/738 the campaign pieces.

## Call sites

Ported here: game::nextPlayer's sweep at the end of a turn (artifact, creatures, resources, upgraded town, grail,
checkEndGame, the countdown) and doNewTurn's checks for a local human (time limit, resources, survival, checkEndGame).
Already ported elsewhere with a `checkEndGame` callback (bind it to `h3::game::CheckEndGame`): advManager::heroLoses
and game::claimTown (`h3/adv/ownership`; `Diff_EndGameCallSites` runs them with the real end of the game),
game::perDay's resources (`h3/adv/new_day`), town::buildBuilding's upgraded town (`h3/adv/town_buy`), the event
rewards' creatures and resources (`h3/adv/adv_events`), aiEnterTown's grail (`h3/adv/ai_town_visit`). These modules
keep their own inline copies of the checks; they can call victory.h instead.
The sequences inside the adventure manager (homm3-decomp src/events.cpp; each check is a victory.h function, each
checkEndGame is `CheckEndGame(g, 0, c)`):
- advManager::townEvent 0x4aafd0: a town of the local team: when owned by the local player and
  checkForArtifactTransportWin(hero, point) → checkEndGame, return. An unguarded enemy town: the garrison hero
  heroLoses(−1), claimTown(local, 0, 1), destroyExtraCapitol, checkForDefeatedTownLoss(oldOwner) (result ignored),
  checkEndGame, return on g_gameOver; then the transport check again (→ checkEndGame, return). A guarded town: after
  a won doCombat claimTown, destroyExtraCapitol, checkForDefeatedTownLoss → checkEndGame, return on g_gameOver; with a
  visiting and a garrison hero: doCombat, checkLevel, checkEndGame, return. At the end: giveSpells, checkLevel,
  checkForTotalCreatures, checkForTotalResources (results ignored), checkEndGame.
- advManager::doCombat 0x4ad470: the computers' quick battle: checkForHeroDefeatWin(winner's player, loser hero) →
  checkEndGame. A shown battle: winner −1 checks both sides (either → checkEndGame), otherwise one check without
  checkEndGame; raised skeletons → checkForTotalCreatures; checkEndGame at the very end.
- The monster events: after a won fight (monstersFight / combatMonsterEvent), after the monsters flee or join:
  checkForDefeatedMonsterWin(hero, point) → checkEndGame.
- advManager::DoEvent's tails (the black-box rewards, the step 0x4acaa0..): checkForTotalCreatures → checkEndGame,
  checkForTotalResources → checkEndGame. advManager::heroLoses: heroKilled → loser := owner, checkEndGame (ported).
- advManager::townGate 0x41d360 (advspells.cpp): checkForArtifactTransportWin → checkEndGame.

Not ported yet (adventure manager / UI): advManager::DoEvent's creature and resource checks after other events,
the monster fights (checkForDefeatedMonsterWin after a won fight or a join), the town visit (transport artifact,
checkForDefeatedTownLoss, the garrison battle's checkEndGame), advManager::doCombat (checkForHeroDefeatWin after
a quick or a shown battle, checkEndGame at its end), townGate (transport), hero::giveArtifact with checkEnd
(the artifact win), townManager's grail, the cheat codes (checkEndGame(1/2)), and the main menu loop's handling of
the result (lostGame, the campaign's next map, showCongrats with the score).
