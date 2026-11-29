# The adventure AI (philai.cpp / ai_player.cpp)

GOG addresses (the reference); ENG HD in parentheses where they differ. Code: `src/h3/adv/ai_event.*`,
`src/h3/adv/ai_creatures.*`; test `Diff_AiValueOfEvent` (`tests/difftest/diff_ai_event.cpp`).

## aiValueOfEvent 0x528040 (ENG 0x528520), two-argument form 0x52bd10 (ENG 0x52c1f0)

`fastcall (hero*, long& moveCost, type_point)`. `advManager::getCell` returns cell 0 for a point outside the map;
a cell without the entrance flag (+0x0d bit 0x10) is worth 0. The dispatch (jump tables 0x529600 / 0x5294f0) covers
71 object types; homm3-decomp's `philai.cpp` source matches the asm except where noted below.

- Every helper reads the hero's AI turn values: +0x109 `m_turnExperienceToRvRatio` (float), +0x47e power, +0x482
  duration, +0x486 knowledge, +0x48a spring, +0x48e well (`HeroState::aiExperienceEffectiveness`,
  `aiSpellPowerEffectiveness`, ... — the names in our record predate these), and playerData's AI block at +0xf0:
  +0x128 `m_resourceValue[7]` (double), +0x160 `m_averageResourceValue`, +0x164 `m_turnValueOfAvgArtifact` (float).
  `g_aiPlayers` 0x692950 (ENG 0x6929a0, 0x98 each) is a different array: +4 the magus hut value, +0x60 resource values
  read by `aiGetValueOfArtifact` and `getSkillValue`.
- Visited flags: hero +0x57.. (`visitedObjects[10]`: learning stone, Marletto, garden, mercenary camp, star axis, tree,
  library, arena, school of magic, school of war); +0x121 the towns' special buildings (bitset<48>, an index ≥ 48
  throws). Player +0xb8 gardens, +0xbc springs, +0xc0 dead guys, +0xc4 lean-tos. `playerKnowsCell`: bits 5..12 of the
  cell data, a player 0..7.
- `hero::luckIncreaseValue` 0x527d80: past +3 the *luck* becomes 3 − luck (not the change), 0 if the change ≤ 0.
  `moraleIncreaseValue` 0x527cf0 has no such clamp. Both weigh by (primary total + 40) · army value / 40 (wrapping).
- `getArtifactPurchasePrice` 0x524550: price / `g_artifactPurchaseEfficency`[markets] (0x678370), then the cheapest of
  2·price / `getMarketValue`(r) (word table 0x68c482) the current player can pay.
- Creature banks: the bank index is (data >> 13) & 0xfff, list game +0x4e3dc (0x6c each); empty: data bit 25.
  Treasure data of customized cells: (data >> 19) & 0xfff into NewfullMap +0x34 (0x4c each); black boxes data & 0x3ff
  into NewfullMap +0x54 (0xe4 each).
- The seer hut's `getRewardValue` 0x573a70: **the luck reward (4) has no break** — `luckIncreaseValue`'s result is
  dropped and the resource arm values +0x0d × resourceValue[luck], a field a luck reward does not set (our map reader
  leaves 0, the image shows the previous hut's bytes): refused. Unvisited huts are worth at least 20.
- `aiValueOfObservatory` 0x432220: cells within range + 0.5 (CRT sqrt) not in the player's `g_mapExtra` vision word
  count 1, entrances add `g_aiEventVisibilityValues` (0x6925ac, set at startup from the pairs at 0x6605d8; the stand
  does not run the static initializers, the test writes them).
- `valueOfEnemyTown` 0x529cb0 adds a week's growth when (moveCost − movement) / maxMovement + day ≥ 7; the town's
  combat uses `town::getArmy` and the town's fortifications. `valueOfTown` 0x52ab80 computes and *drops* an estimate
  against the visiting hero of an enemy town; `shouldGarrisonTown` only matters for the capture-town victory.
- `valueOfReinforcing` 0x52b090 reuses one purchaser: its army value increase accumulates over the swap and the
  purchase before the `moveCost ≥ 400` check.
- `valueOfSirens` 0x52a960: 70% kept (0x63e688), experience × `getExperienceBonusFactor`, the hero cost
  (`g_heroGoldCost`) in its own valueOfExperience.
- Undefined behaviour met on the test maps (refused): lighthouses whose cell data is −1 (no mine record at the
  entrance), heroes whose target (+0x35..) has a garbage level (wells, springs).

## The creature swapper and purchaser (0x42c040 .. 0x42d8e0)

`type_AI_creature_swapper` (0x20): army, adjacent army, Angelic Alliance (byte), morale (short), alignment count and
counts by town + 1, army value increase (+0x18), improvement (+0x1c, short). The purchaser adds the player, a funds
pointer, the subtract-cost flag and a vector of `type_creature_source` (type, short*, short number, isFree).

- With the Angelic Alliance a creature of no town (−1) makes `bitset<9>::test` throw (`_Xran`): refused.
- `doBestPurchase` subtracts the bought number from the source also for free sources (the source's else-branch in
  the decomp is not in the asm). Generator sources of level-0 creatures are free.
- `getSwapValue` can loop for ever: with huge map armies the wrapping values make two stacks trade places endlessly
  (seen on a user map); the port stops after 1000 rounds and refuses.

## A hero leaving the game, a town changing hands (`src/h3/adv/ownership.*`)

Tests `Diff_HeroLossAndTownClaim`, `Diff_AiQuickCombatAftermath` (`tests/difftest/diff_ownership.cpp`): the image's
functions run with their screen calls patched to no-op thunks (`nmtest::CallPatch`), checkEndGame to a counter.

- `hero::deallocate` 0x4d9ec0: the town whose garrison slot (+0x0c) holds the hero frees it (the hide-hero record's
  flag +0x0e); `getHeroBoat(id, true)` returns NULL without a matching boat (the original writes through it);
  restoreCell is inlined (sign-extended 10-bit x, y and 4-bit z of the packed position); a retreat (0x6985a3) or
  surrender (0x697744) puts the hero into the owner's tavern slot `Range(0, 1)` (the other one when the slot's hero is
  flagged 0x20000); the surrender also keeps the army and gives no new troops; full mana and movement unless flagged
  0x20000; the new troops are `setRandomHeroArmies(id, 0, oneUnit 1)` (RNG).
- `advManager::heroLoses` 0x4ac930: the fizzle draws `Range(1, 7)` only with g_completeDrawEnabled and sound 1;
  `LossConditionStruct::heroKilled` writes the loss condition (+0x7c type, +0x98 hero, +0x9e lost, +0x9f loser) — the
  campaign checks (`checkForDefeatedHeroLoss` 0x5f2a40) are ported too.
- `game::claimTown` 0x4c61e0: recordClaimTown (unless g_inSetup 0x698400) precedes the generator bonus loops; the
  builtThisTurn reset is `!isHumanTeam(old) && isHumanTeam(new)`; `town::deallocate` 0x5be2d0 compares the town ids
  as bytes and would shift through the current-town byte (+0x3f) if the town were not in the list (refused).
- The play records (hide hero, claim town, the shroud records of setVisibility) are kept in order in
  `NewMapGame::playRecords` after newMap's shroud and show-hero records.
- `type_AI_combat_data::doAftermath` 0x426ee0: a defeated hero retreats with `Range(0, 100) < 60` (experience without
  its 500, no artifact transfer); `transferArtifacts` runs on the DEFEATED hero with the winner as the source (the
  winner's artifacts go to the loser's backpack); the town is claimed before the armies are adjusted (claimTown clears
  the town's army, the defender's adjustArmy then writes into the cleared slots); a side with nothing left loses its
  hero (heroLoses with sound 0; the retreat/surrender globals are those of the last real battle); createSkeletons then
  reads the lost hero's new troops; Eagle Eye takes the first spell of the loser's of a level up to Eagle Eye + 1 with
  flag 1 and stops there if its level is within Wisdom + 2 (otherwise it goes on).

## The AI's turn values (`src/h3/adv/ai_turn.*`, `Diff_AiTurnVars`)

- `aiSetHeroBonuses` 0x527760: getValueOfIncrease is inlined six times; power = max(gain(+1 power, +1 duration), 10),
  duration = gain(+1 duration), knowledge = max(gain(+30 mana) / 3, 10), then with the current mana as a new base:
  well (+0x48e) up to the maximum, spring (+0x48a) up to twice the maximum.
- `philAI::getTurnAIVars` 0x527960: writes the average artifact value into g_currentPlayer's +0x164 (not
  whichPlayer's); the attack bonuses 0x6604f8 / 0x6604fc (0.5 / 0.5 at start) become 1 / -0.4 at difficulty 0, else
  0.75 - d/4 and (d + 1)/4 (`AiCombatWorld::attack*Bonus`).

## The AI player's bookkeeping (`src/h3/adv/ai_player.*`, `Diff_AiPlayerReserveDemand`)

type_AI_player (0x98, g_aiPlayers 0x692950): +0 team (short), +4 magus hut value, +8 reserved funds[7], +0x24
supply[7], +0x40 demand[7], +0x60 resource values (double[7]). playerData's AI block: +0x108 income (the turn's
production), +0x128 resource values, +0x160 average resource value, +0x164 average artifact value.

- `calculateReserve` 0x429ad0: per town the recruit stacks sorted ascending by count · AI value computed as a 16-bit
  product (IMUL AX, CX); the top two stacks only — the loop bound `k >= size - 2` is unsigned, so a town with a single
  stack reserves nothing.
- `calculateDemand` 0x428740: the 145-entry creature list sorted with VC6's sort (greater); on day 5+ the week's growth
  is added as a 16-bit sum; the marketplace count is `isLegalBuilding(14)` (legal, not built), clamped 1..10.
- `getBuildableMask` 0x5c0f20 (ENG 0x5c1320): built+included (+0x158) vs. g_hierarchyMask, & legal (+0x160), the
  shipyard needs a boat cell, the capitol none in the owner's towns (`hasCapitol` reads +0x150, built only).
- `getBuildCostArray` indexes the special costs flat: a Conflux's buildings 26..29 read past the table into
  `s_includedBuildings` (0x6a82dc + 81 · 0x1c = 0x6a8bb8); `game::BuildCost` emulates that with the town constants.
- `findMagusHutValue` 0x429910: levels, then x, then y; eye of the magi (27) entrances; exploreMode → 1000000.

## The start of the AI's turn (`src/h3/adv/ai_start_turn.*`, `town_buy.*`, the trades in `ai_player.*`)

Tests `Diff_AiGarrisonPurchase`, `Diff_AiTownCheckers` (`tests/difftest/diff_ai_start_turn.cpp`): the image's
functions with buildBuilding's checkEndGame / convertObject and applySpecialBuildingEffect's seven dialogs patched.

- `type_garrison_purchaser::markTown` 0x428580: a purchaser of the town's recruits (sources only for counts > 0, the
  pointers written back by doPurchase), subtract mode 0, `doPurchase(town::getArmy, morale 3, no adjacent army, the
  player's resources, allowTrade 1, Angelic Alliance)`. `doBestPurchase(true)` calls `tradeResources(cost, number)`
  before maxBuyable — the funds ARE the player's resources, so a trade changes what can be bought.
- `type_AI_player::tradeResources` 0x42a470: checkTradeSupply (quantities: number and resources/cost + 1 of each short
  resource, sorted, duplicates dropped; spare supply above max(reserve, 20), at most the AI's supply − demand),
  canTradeResources (marketplaces built or — while wood is spared and produced — buildable; the market value of the
  spare supply · efficiency against each quantity's shortfall), buildMarkets, doResourceTrade (getTradeRatio rounded:
  ≥ 1 up by +0.999, else 1/trunc(1/ratio); traded = trunc(0.99999 − supply·ratio) capped by
  trunc(trunc(spare/ratio)·ratio); calculateDemand at the end). Uses the AI's reserve/supply/demand as they are:
  startTurn's garrison purchase runs before calculateReserve/calculateDemand (last turn's values).
- **The original recurses for ever** (stack overflow; confirmed by running the image): buildMarkets checks `canBuy`
  0x461130, which compares the cost with the LOCAL player's resources (g_netLocalGamePos), then `town::buyBuilding` of a
  computer owner trades first (tradePlayerResources 0x526d20 → tradeResources → buildMarkets → buyBuilding ...): a
  local player who can pay for a marketplace and a computer player who cannot (with spare wood and wood income) never
  get out. The port refuses past a depth of 16 (~2% of the random cases).
- `town::buyBuilding` 0x5bf3c0 / `buildBuilding` 0x5bede0: hadFort/hadCapitol from +0x150; builtThisTurn 1 at
  difficulty 2+ or for a human ally, else 2 (not for 20); updateFullBuildingMask inlined (included 0x6a8bb8 by
  type·44 + b); setSpellsAvailable inlined for b 0..4 and the Tower's 22 (library counted from +0x158); giveSpells;
  convertObject 0x4c9990 for a new fort/capitol (NOT ported: kNotReproduced — loads the town's new DEF);
  checkForUpgradedTown 0x5f1d40 (victory 3: hall +0x54 → 11/12/13, fort +0x55 → 7/8/9, both from +0x158; won +0x78,
  winner +0x79) → checkEndGame; the Tower's 21 (visibility 20) and 26 (whole map, every level);
  applySpecialBuildingEffect 0x5bd8e0 on the garrison then the visitor: mana vortex (21 in +0x150, while +0x33: mana
  up to 2·getMaxMana), stables (Castle 21, flag 2), once per hero by the town's number (bitset<48>, signed byte —
  towns 128+ throw): Tower 23 +1 knowledge, Inferno 23 +1 power, Dungeon 23 experience trunc(factor·1000) with
  level-ups, Stronghold 23 +1 attack, Fortress 17 +1 defence (plain byte increments).
- `checkTowns` 0x4280e0: every player not on the team and alive, each of its heroes (-1: NULL): getMobility() + 800 as
  limit and movement, bounty (+0x11d) 0, a type-3 search from its position, markTowns 0x4282b0: a town of the player
  whose cell is reached **in layer 0** and that `canTakeTown` 0x428410 (hero at 1.25 with the town's fortifications
  vs town::getArmy at 0.75, the special terrain of the town's cell, attacker total > 0) sets the bounty to 5000000 /
  town count and markTown. The search puts a town's entrance in the layer of stopping moves, so markTowns seldom finds
  one (200 towns reached in 2333 full checks with heroes that cross the whole map).

## The grail guess (`src/h3/adv/puzzle.*`, `Diff_AiPuzzleGuess`)

`playerData::guessGrailLocation` 0x4bae50 → `aiAttemptPuzzleGuess` 0x52c9b0 into +0x39 (with the stack bits of its
type_point; compared masked). The image's piece bitmaps are stand-ins built from our PCX reader (GetBitmap816
patched in aiAttemptPuzzleGuess).

- `setupPuzzlePieces` 0x4baf00: visited = the player's obelisk bits (+0x4e3e9, 48 bytes); share p = visited / count
  (floats; 0/0 is never used), removed = trunc((48 − count) · (p + 1) · p / 2 + visited), 48 when all found, + the
  player's +0x38, ≤ 48, 0 without obelisks. The board: all off, or sRand(player · 424909 + 423869) and a Range(1, 5)
  walk below 47 (piece 47 only through the fallback Range(1, 47 − i)).
- The threshold (double[5] 0x6822c8: 1.1, 0.5, 0.25, 0, 0) against found / 48.0; the puzzle by setup townType
  (+0x1f6b0; −1 → 0); `getPuzzleOrigin` 0x4cea70: sRand(y · 81901 + x · 67843 + 79451), x += Range(−2, 2), then y.
- mark_puzzle 0x52c8b0: 32-pixel blocks from (−16 − dest) & 31, clipped to 608 × 544; a block whose first pixel is
  not 0 hides its tile. The tiles (0x10): object type (10 bits) of the cell's top drawn object (+0x24) and its offset
  (two nibbles), terrain (5 bits), river, road, diggable, grail, visible; the default tile's grail bit is stack garbage
  (never read).
- matchPuzzle 0x52cf10: the window of the first visible tile clipped (the bottom by the map WIDTH, as in the source);
  every level and position counts the visible tiles matching cells the player sees (getMapExtra & 1 << player), 0 at
  the first mismatch; `count >= best && 2·count >= best` adds a tie, more than double resets them; more than two ties:
  no guess. Then ±2 around it: a diggable puzzle tile with the grail, else the nearest diggable cell outside the
  puzzle's tiles (Manhattan, first wins).

## startTurn (`AiStartTurn`, `Diff_AiStartTurn`)

`type_AI_player::startTurn` 0x4297c0: the player's heroes and its towns' garrison heroes get +0x43 and +0x11c
(asleep) cleared (a hero or town -1 is NULL); `game::calculateProduction`; the magus hut value
(findMagusHutValue(team, difficulty > 0 && towns > 0)); the garrison purchaser's checkTowns (vtable 0x63b67c) then the
threat checker's (0x63b670); calculateReserve; calculateDemand; `guessGrailLocation`. The test compares every
player's income too (the dead players' incomes are not recomputed: both sides start equal).

## The building purchases and endTurn (`src/h3/adv/ai_end_turn.*`)

Tests `Diff_AiPurchaseBuildings` (the image's fillProhibitedArray and purchaseBuilding loop — purchaseBuildings is
inlined in endTurn), `Diff_AiEndTurn` (the image's endTurn with hireHeroes patched to a counter on both sides).

- `fillProhibitedArray` 0x429d50 (fastcall playerData*, bool[145]): 145 creatures (no war machines); the week's
  income 7 · +0x108 minus the towns' growth costs; a cost in the first six resources with no income left prohibits;
  difficulty 0 without a human local team: level 6, and growth · AI value + the local player's dwelling strength above
  the strongest human's.
- `purchaseBuilding` 0x42ae00: the buildable mask is taken before the town's builtThisTurn test; valueOfBuilding's
  jump table: 8, 9 castle upgrade (victory 3 at the town without its fort level +0x55 → 5000000; day ≥ 5 every
  growing dwelling's creature cost ×1 and AI value), 10..13 halls (threatened: −1; victory at the town with
  b ≥ hall level +0x54 + 11 → 5000000; gold value · 3500/3500/7000/14000), 15 silo (7 · aiResourceCost(player, silo
  income)), 18/24 hordes and 19/25 their upgrades (town::getHordeEffect slot k of {18, 19, 24, 25}: entry k >> 1,
  upgraded when odd; the upgrade −1 while b − 1 is built), 30..36 dwellings (day ≥ 5: castle bonus + 2 · growth), 37..43
  upgrades ((up − base) · (recruits + growth on day ≥ 5)); the growth ones −1 when threatened (+0x03); faction
  specials: Rampart 22 on day 7 (gold · gold value / 10), 17 (2 · average value), Tower 21 (100), Necropolis 21 (1000
  per Necromancer-class hero), 17 (10), Stronghold 17 threatened with a garrison hero (5000), Fortress 21/22 threatened
  (getArmy's AI value / 20). getRequirements starts at b, restarts at 0 after each hit, 0 if a link is not legal;
  getTotalValue −1 when a short resource without income cannot be traded, else basic · 1000 / the AI's value of the
  chain cost (each step truncated). The buy: tradeResources(cost, 1); halls/marketplace band 10..15 need canBuy (the
  LOCAL player), the rest reserve + cost ≤ resources.
- `makeGift` 0x429110: surplus = supply − demand > 0, ≤ (stock − recipient's) / 2, ≤ stock − 10000 gold / − 20,
  − reserve, 0 below 1000 gold / 5 and below 5 · the recipient's stock; a computer recipient recalculates its demand
  and gets min(surplus, its demand − supply).
- `endTurn` 0x428dd0: calculateProduction; reserve −= income (≥ 0); the two checkers; purchaseBuildings; hireHeroes;
  calculateDemand; with any town's marketplace (+0x158) the gifts to living allies, computers first; a dialog for
  negative resources.

## The destinations and hiring heroes (`src/h3/adv/ai_hire.*`)

Tests `Diff_AiFindAllDestinations`, `Diff_AiHireHeroes` (`tests/difftest/diff_ai_hire.cpp`) and `Diff_AiEndTurn`
(hireHeroes now runs on both sides). The shared stand is `tests/difftest/ai_turn_stand.h` (Round, EventStand — the
AiEventWorld and SearchAi of a round —, RefreshCopies, StepOutOfTowns, the window patches). The image's
animateBottomView (0x402b90 through advManager +0x44) and checkDoMain (0x5242d0) calls in findAllDestinations and
markDestinations go to no-op thunks (a CallPatch takes the FIRST call in its range: markDestinations has two).

- `findAllDestinations` 0x42edd0 fastcall(hero, searchArray; destinations, maxDistance, hiringHero, allowSpells,
  exploreMode): friendlyDistances = levels · W · H words of 0xffff; markDestinations with type 4 (allowSpells) or 5;
  the town under the hero (getTownId): +0x03 > 0 protects it, > 1 returns at once; the search's fresh list backwards:
  without spells cost < order is skipped; a cell without the entrance flag is skipped when the current player sees it
  (getMapExtra & [0x69ccc4]) or has no towns; isInPatrolRadius; protecting: only enemy-team hero cells within the
  movement points, critical; the hero's own cell skipped; g_oneUseEvents[type] with cost > friendlyDistances skipped;
  moveCost = order (10000 when hiring); unseen with towns: 100 (100000 exploring), else aiValueOfEvent(hero, point,
  &moveCost) (≤ 0 dropped unless 0 with a negative danger); then the inlined checkHolyGrail (the owner's +0x39 guess
  reached in layer 0, not another hero's cell, in the patrol radius, no friend closer; victory 4 → 5000000, else
  aiGetValueOfArtifact(grail, owner); moveCost ≥ getMobility() + movement).
- **g_oneUseEvents** (0x693718, ENG 0x693768): the startup marks the INDICES 0..36 (one per entry of its list of
  one-use types), not the types: every object type up to 36 counts as one-use — hero cells (34) among them, so a
  friend's own cell (friendly distance 0) is never a destination. The stand writes it (no static initializers).
- `markDestinations` 0x42f570: the danger under the hero; seedPosition(hero, position, none, maxDistance, boat, type,
  movement); each OTHER hero of g_currentPlayer whose cell the search reached (layer 0): from its path target (extra =
  +0x41 − movement as a 16-bit value when +0x41 is not above the movement, else 0 — the subtraction wraps) or its
  position, a type-2 search (a local searchArray) with its maximum movement, in a boat on water; every reached cell in
  the FRIEND's patrol radius keeps the lowest 16-bit cost + extra.
- `hireHeroes` 0x431360: fewer than 8 heroes, the hero's price, below g_heroLimits[difficulty] (2..6) and, with heroes,
  the computer players' heroes below g_globalLimits (8..20); totalArtifactValue inlined (the player form of
  aiGetValueOfArtifact for 64 + 19 slots). **An empty second tavern slot leaves secondValue uninitialized**: the stack
  slot holds the address of the player's record, compared as a signed value with the first hero's value — the first
  hero is then (practically) never considered (HireWorld::playerAddress).
- `considerHiring` 0x431800: the candidate's artifacts + its army's cost at the AI's resource values (x87 doubles,
  _ftol per resource) against heroes · gold value · price (none if the gold is short too); towns without a visitor; a
  tavern to buy must be buildable and payable by the LOCAL player (canBuy) and costs its aiResourceCost; the best town
  above buys the tavern (buyBuilding) and hires (town::hire).
- `valueOfHiring` 0x431bd0: the candidate's AI experience value 0 and owner set; the gold paid; the inlined doSwap
  (morale getMorale(0, 0, 1), improvement = primary total, consolidate, dumpExtraCreature, doBestSwap, aiArrangeArmy
  0x42d8e0) with the town's army copy; doPurchase of the recruits (subtracting their cost, no trades); the candidate
  placed on the town square — **its position is not restored**; findAllDestinations(0x7fff, hiring); an own hero's cell
  takes its destination's value into the record (+0x10), a destination behind a monster (record value < 0, guard x <
  255 as a signed 10-bit field) pools its value on the guard's record (first visit clears the guard's reached bit),
  positive pools count; the best of the player's heroes on the level reached (its record value + a negative guard's);
  (best + total) / (1 + heroes reached).
- `town::hire` 0x5c12e0: the tavern slot of the hero, the price, hero::placeInMap (a show-hero record during play),
  town::giveSpells(NULL), game::replaceRecruit 0x4c86a0 (getNewHeroId(player, other slot's class or 18, 0, 18),
  heroOwner 0x40, full mana, setRandomHeroArmies(id, 0, oneUnit 1)).
- The valuation worlds (AiEventWorld, SearchAi, AiArtifactWorld, LuckMoraleWorld, the purchaser's resource values) are
  copies: HireWorld::playersChanged refreshes them when hireHeroes starts and around valueOfHiring's changes.

## The moves and doAI (`src/h3/adv/ai_move.*`)

GOG addresses; philAI's functions are at ENG + 0x4e0 (moveHero 0x5261f0 = ENG 0x5266d0, the inner one 0x5267b0 = ENG
0x526c90, determineHeroToMove 0x526a90 = ENG 0x526f70, doAI 0x525e80 = ENG 0x526360); 0x42f.. 0x431.. are the same.
Tests `Diff_AiMoveHero`, `Diff_AiMoveSpells` (`tests/difftest/diff_ai_move.cpp`), `Diff_AiDoAi`
(`tests/difftest/diff_ai_start_turn.cpp`). The adventure manager's calls go through `AdvMoveHost`; in the tests both
sides run the model of `tests/difftest/ai_move_stand.h` (equal random streams, a compared call log; the step costs
100/150/200, an entrance cell is the step's event, teleportTo moves the hero).

- `aiChooseDestination`'s nearby flag of a candidate: the record's parent is the hero's cell AND the destination's own
  cell (`[EBX]`, the record's point) is an entrance — homm3-decomp's source reads the parent's cell (always the hero's
  entrance), which made every neighbour nearby; found by `Diff_AiDoAi` (a hired hero in its town).
- philAI's `moveHero(hero, danger, isLast, &explore)` 0x5261f0: aiEnterTown when on a town (getTownId ≥ 0); a patrol
  of radius 0 stays (movement 0); g_gameOver returns before the garrison part; g_aiHeroMoveActive 0x69ccd4 = 0; with
  movement: the current hero (player +4 == hero) keeps the danger map of the last move and isLastHero 0, another one:
  demobilize(0, 1), setHeroContext(hero +0x1a, 1, 0, 1), the map cleared (levels · W · H longs) and aiMarkDangerZones
  above difficulty 0 or for a human ally of g_netLocalGamePos; markShipyards (10 wood and 1000 gold: each town's boat
  cell (x 0xff skipped) flag 0x800 = shipyard built (+0x158) or canBuild with its cost + 10 wood + 1000 gold payable;
  the shipyards' boat cells (cell data bytes 1, 2 unless 0xff) set); the search's danger map; the inner moveHero;
  clearShipyards (towns with boat x and y below 0xff, the shipyards). Then an owned hero without movement or asleep in
  a town: demobilize; its own town: addGarrisonHero into an empty garrison (the player's record of the owner at the
  start), else swapHeroes when the garrison hero can move (movement > 0, awake) or guards (creatures > 0) less AI value.
- The inner `moveHero(hero, isLast, &explore)` 0x5267b0: no target → not critical; the HeroDestination is x 0x3ff with
  the rest stack garbage (never read before it is chosen — but with no destination its z goes into the hero's +0x3d
  through aiChooseDestination; the tests take that z from ours); maxDistance 1000, or max(movement + u16 +0x41 + 200,
  1000) with a target; 32000 for the last hero; a patrol: maximum 200 · (|dy| + |dx| + radius) (radius signed). Up to
  five aiChooseDestination(spells) calls while (none or a negative non-critical value) and the search hit its limit
  and the distance is below the maximum (doubled, capped). Full movement: incrementHourGlass (+1; one hero +2 more;
  two heroes +1 unless it reached 1; three heroes +1 at 3 and 6; at most 9). None: asleep, target x and y -1 (z
  kept). In a town on day 7 with a value below 75: asleep. Else g_aiHeroMoveActive 1, aiAttemptMove; a destination
  unseen before and seen after in exploring mode: g_aiPlayers[g_netLocalGamePos].resetMagusHutValue (findMagusHutValue
  (team, 0)), exploring off, every hero of g_currentPlayer awake (a -1 entry: NULL).
- `aiAttemptMove` 0x42fee0: on the current player's grail guess at its own target: processSearch with full movement,
  else movement 0; buildPath (none: movement 0); a first record of the start's own entrance (0x200): mobilizeCurrHero
  (0, 0, 1) and doAIEvent on the hero's cell; maxDistance = max(min(cost of step min(size − 1, 7), movement), 350);
  each step: a castle gate (0x100: both towns' gate 22 bought when not in +0x158, movement − 100 ≥ 0, teleportTo(hero,
  point, 0, 0, 1, 0), done), a town portal at step 0 (0x40: teleportTo, then the mana at the new place's magic terrain,
  200 points at expert else 300), attemptTeleport, Fly (0x10; active: not in a boat and fly power or wings), Water Walk
  (0x20; active: flying or levitating), standEnd at the last step or when the next step's cost less the total is beyond
  the movement (sticky), attemptStep; after a step the destination's moveCost less the step (≥ 0); a stopping step
  (0x400) with 100 points and no critical target re-chooses (no spells) and rebuilds the path when the point changed.
- `attemptStep` 0x42fc50: considerHidingMouse inlined (mouse +0x68); a boat record off a boat cell while not in a boat:
  stopCursor(1), canSummonBoat → castSpell(0) on the first step and fail, else aiBuildShip at a 0x800 cell; a flown
  stopping entrance becomes the target for the step; advManager::moveHero(dir, standEnd, &trigger, &noMove, 1,
  &fought, 0); a hero not of g_netLocalGamePos fails; no event: noMove ends the movement, else goes on without a
  battle; an event: doAIEvent(cell, hero, trigger), no current hero → fail, a hut of magi entrance (getMapObject 0x25 and
  cellIsTrigger, through heroes and boats) clears the owner's magus hut value, aiSetHeroBonuses.
- `buildPath` 0x430610: searchArray::buildPath(hero, 99999); no steps: movement 0; the steps backwards; a flown record
  whose parent is not a neighbour on the level ends it: the parent goes into the destination's point (x, y, z bits) and
  the hero's target.
- `checkMoveSpell` 0x4309a0: the first stopping record from `step`; none or too dear: fail (movement 0 at step 0);
  unless active stopCursor(1) and castSpell. `attemptTeleport` 0x430ab0: the record's parent flag 0x800, Dimension Door
  available (+0x438), no cursed ground (hero::getSpecialTerrainObjectType 0x4e4ec0: 0 off the map), mana ≥ cost + 20;
  casts this day (+0x10d) at the mastery's limit (spell 8 +0x34[mastery]): a door record ends the move (movement 0 at
  step 0); casts = (mana − 20) / cost ≤ 6, threshold g_constThresholds 0x660500 [casts − 1] · max movement / 100 (200
  at a well 0x31 or spring 0x30 target with 2+ casts); the candidates within 9 × 8 of the start on its level, not
  entrances, same boat state, a door before or the step before the last at a mana source with savings, or savings ≥
  threshold; later start points along the way give up when they save more (the original's logic); teleportTo, the
  mana (hero::useSpell: ≥ 0), one more cast.
- `aiBuildShip` 0x430f80: a human hero (unless g_goSolo) nothing; an owned town whose boat cell it is (its shipyard
  bought when not built; a failed purchase ends it) or a shipyard of the level whose cell data names x, y; 10 wood and
  1000 gold; game::createBoat(x, y, z, owner, 0, 1) ≠ −1 pays them.
- `determineHeroToMove` 0x526a90 (and its copy inlined in doAI's second round): the heroes with movement > 0 awake, the
  lowest primary total (getPrimarySkill: ≤ 99, attack and defence ≥ 0, power and knowledge ≥ 1), patrollers last;
  isLastHero 0 once a second one is found; none: demobilize, no current hero, and below 8 heroes the first town with a
  garrison hero (as a short) and no visitor whose army has creatures, movement ≠ 0, awake: removeGarrisonHero.
- `philAI::doAI` 0x525e80: g_gameOver, g_limitPlayer 0x6994f0; new long[levels · W · H] (not cleared: a current hero
  moving first reads it uninitialized — refused); startTurn, getTurnAIVars (it clears g_curHourGlassPhase 0x691684
  and g_sandAnim), incrementHourGlass, moveAllHeroes (exploring above difficulty 0 with towns), demobilize, endTurn,
  moveAllHeroes, demobilize; checkHeroConsistency is empty.
- The valuation worlds are copies: the test refreshes them (resources, magus hut values, the search world's players
  and hero owners, the hero world's towns) after startTurn, endTurn and each purchase of a move (MoveWorld::
  playersChanged).

## The adventure manager's side of the moves (2026-10-24)

GOG addresses (ENG in parentheses where they differ). The move tests now run the image's real functions for all of
these (their screen calls patched at the entries, `tests/difftest/ai_move_stand.h`); the advManager fields of the hero
context are compared after every round.

- Garrison and boats (`src/h3/adv/garrison.*`, test `Diff_AdvGarrisonAndBoats`): `playerData::addGarrisonHero`
  0x4b9fc0 with `armyGroup::merge` 0x44b620 (the town's army into the hero's; a merge that fails leaves both and
  returns 0), the hide-hero record (the hero's own owner as the new owner), the hero off its cell and out of the list;
  `town::swapHeroes` 0x5be450 takes the visitor out of **g_currentPlayer's** list (not its owner's) and places the old
  garrison hero for the town's owner; `town::removeGarrisonHero` 0x5be390; `game::createBoat` 0x4bb250 records a
  show-boat record (vftable 0x63df04, 0x20 bytes) **before** the boat is reset: its previous location, occupied byte
  and hero are the old record's (for a boat getNewBoatId appended they are the caller's stack bytes).
- Artifacts (`ai_equip.*`, `Diff_AiEquipArtifacts`): `getFullValue` 0x433c60 — per stack (aiValueOfMorale(0, m) +
  1)·(aiValueOfLuck(0, l) + 1)·AI value·count summed as doubles; the sum is stored as a **float** before the
  multiplication by `hero::getCombatValueModifier` (a float); `getArmyMorale` with mode -1 (no magic ground):
  no-morale creatures 0, minotaurs at least 1, the Spirit of Oppression caps at 0, clamped; `getArmyLuck`: halflings
  at least 1. `removeNegativeArtifacts`, `addArtifact` (slots 0..16 only, stopping after the first empty one),
  `aiEquipArtifacts`, `aiSwapArtifacts` (a refused artifact is put back anywhere: equipArtifact(-1)).
- The town visit (`ai_town_visit.*`, `Diff_AiEnterTown`): `aiEnterTown` 0x5253d0 with the Grail building (and
  `checkForGrailBuildingWin`: the team's towns at the target or anywhere when the target is (-1, -1, -1)),
  `considerGarrisoning` 0x525200 (only for the capture-town victory's town, by a hero other than the local player's
  best; doSwap and then mergeArmies 0x44b820 into the hero, the town's army cleared), `buyCreatures` 0x42ba60 (the
  inlined doSwap, setSubtractMode(0) for every later purchase, the dwellings 30..36 by getPurchaseValue with the funds
  left after the dwelling's cost), `buyMageGuild` 0x42beb0 (tradeResources for the cost even when it does not buy;
  canBuy with the **local** player's resources), the spellbook (500 gold of the hero's owner), `upgradeCreatures`
  (g_currentPlayer's resources), `buySpecialBuilding` (Tower 23 vs the knowledge value +0x486, Inferno 23 vs power
  +0x47e, Dungeon 23 vs `ratio·1000.0f` as floats, Stronghold 23 and Fortress 17 vs a level's experience · ratio,
  Conflux 21 by the university's value), `buyArtifacts` 0x5259e0 (Tower and Dungeon; the artifact merchant 17 bought
  when the merchant's artifacts are worth its cost to the **local** player) and 0x524400 (the local player's
  aiGetValueOfArtifact less the price at g_currentPlayer's resource value), `buySiegeEngine` 0x525ca0 (blacksmith 16;
  Stronghold's 22 with the ballista), `aiVisitUniversity` 0x524ed0. g_blacksmithArtifacts 0x6aa9f8 (ENG 0x6aaa60) is
  filled by the CRT initializer 0x5c2e20 (ballista, first aid tent, ammo cart, ammo cart, first aid tent, ballista,
  ammo cart, first aid tent, ballista); the stand does not run it, the tests write it.
- `_ftol` is `fistp qword` and returns the low dword: out of range (or inf) gives 0, not 0x80000000 — the artifact
  price over zero marketplaces is 0 and the artifact is bought for nothing. The price `cost / efficiency` is divided
  in x87 double precision (1000 / 0.2f = 4999.9999 → 4999, not the float 5000).
- The hero context (`hero_context.*`): `demobilizeCurrHero` 0x417680, `setHeroContext` 0x417b20, `mobilizeCurrHero`
  0x4175e0 (nextHero with `hero::isMobile` / minimumTerrainCost, nextTown by g_currentPlayer's current town),
  `setTownContext` 0x417830, `stopCursor` 0x47f7d0. advManager fields: +0x20c mobile, +0x1ec draw cursor, +0x1f0
  cursor type (34, a boat 8), +0x1f4 cursor direction (the hero's facing +0x47 while mobile; demobilize writes it
  back), +0x200 frame count, +0x204 turning, +0x4c route shown (hideRoute), +0x50/+0x54 m_seedingValid/m_fullySeeded
  (`searchArray::seedPosition` writes them: SearchWorld::advFlags), +0x58 ambient terrain, +0x34 status, +0xec hover x,
  +0x390 hero moving. g_debugLevel [0x6989c8] with g_aiHeroMoveActive makes hideRoute act for a computer player.
  philAI's moveHero sets g_completeDrawEnabled (no blackout and the hero seen by the local team, g_mapVisibilityBit).
- `teleportTo` 0x41d930 (`adv_spells.*`): the teleport record (vftable 0x63dea4: hero, source, facing twice,
  destination at +0x12), setHeroContext(hero, 0, 0, draw), the visibility for **g_netLocalGamePos** (not the hero's
  owner), demobilize when the hero was not mobile; `castSpell` 0x41c490 with summonBoat 0x41c8a0 (Range(1, 100)
  against the mastery's effect; no mana spent when there is no water or no boat), hero::fly (the flight level and the
  mana in one), walkOnWater (the level only; the mana after), Visions and Disguise; the windows of the other spells are
  refused.
- `doAIEvent` 0x4acca0 (`adv_events.*`): the target cleared, movement − 1, dispatchEvent (a callback), checkLevel of an
  owned hero, the total-creatures and total-resources victories.

- The step (`adv_step.*`): `advManager::moveHero` 0x4805e0 (ENG 0x47ff00) with getMoveShowIt (g_completeDrawEnabled),
  `getTerrainCost` 0x4b18c0 / minimumTerrainCost, the boat's boarding and landing (recordHideHero, recordShowBoat,
  recordHideBoat 0x49c560: vftable 0x63deec, 0x18 bytes), `validMoveWithEvent` 0x481ad0 and `validMove` 0x481be0
  (which checks y against the map's **width**: kept), `recordMove` (vftable 0x63de8c: hero +8, source +0xc, restore
  facing +0x10, direction +0x11, destination +0x12), setVisibility, the ambient terrain +0x58 from the cell at the
  radar origin +0xe4 plus (9, 8), `endMoveHero` 0x480090 with `checkAdjacentMon` 0x481900 (findAdjacentMonster) and
  `handleStopOnTrigger` 0x480240. A step without the movement for the cell sets noMove, zeroes the movement and goes
  straight to endMoveHero (the hero did not move, so no adjacent-monster check). doEventWanderingMonster and
  handleMapEvent are callbacks (`AdvStepWorld`); the stand logs both sides' calls. The stand's advManager needs
  stand-in heroSamples (+0x360, ten entries) and a radar origin on an existing level: a z past the map makes the image
  read the terrain outside the cells and index heroSamples with it.
- The AI's copies of the players (`AiEventWorld::players`, refreshed through `MoveWorld::playersChanged`) must follow
  every change to a hero list: addGarrisonHero, swapHeroes and removeGarrisonHero at the end of philAI's moveHero did
  not refresh them, so a later hero still saw 8 heroes and valued every prison at 0 (aiValueOfEvent), choosing another
  destination than the image (found with a rand mirror: rand/srand entry-patched to a readable state, the draws traced
  per step and per netValueOfLocation).

- An endless loop of the original: hero::canSummonBoat checks the mana and a boat but not free water beside the hero;
  summonBoat then finds no water cell without an object and spends nothing, so moveAllHeroes picks the same hero and
  the same step forever (LKnight.h3m with the stand's random heroes). The port refuses the same hero in the same state
  1000 times running. The stand must also write every AI entry's team: resetMagusHutValue reads the local player's.

Test infrastructure found on the way: `Diff_NewMapHeroes_Maps` hung (hero::checkLevel formats the primary skill's name
through the image's char*[4] at ENG 0x6a53f8, which points into texts the Def_Load tests' new resource manager frees;
later allocations made it kilobytes long) — the test now points the table at stable names. `tests/difftest/main.cpp`
has `H3_WATCHDOG=<s>` (prints the main thread's EIP and the stack's code addresses) and `WatchWrite` (a hardware write
breakpoint, `H3_WATCH_WRITE`) for such hunts.

## Not ported yet (next block)

Callbacks of the ported moves:

- advManager::dispatchEvent 0x4a84f0 (every object's visit; 0x2542 bytes) — doAIEvent's and the step's.
- advManager::doEventWanderingMonster (checkAdjacentMon's battle) and handleMapEvent (an event object's message and
  rewards) — the step's.
- advManager::processSearch 0x40ec90 (the grail dig).
