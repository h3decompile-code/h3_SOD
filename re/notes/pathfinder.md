# Adventure-map pathfinder (searchArray)

The game's searchArray object (`[0x6992d4]`, RUS `[0x6982fc]`; H3API `H3Pathfinder`, 0x70 bytes) serves the human
player's movement arrows, the AI and combat (the combat functions use the same object: not covered here). Port:
`src/h3/adv/pathfinder.*`; tests: `tests/difftest/diff_pathfinder.cpp`. Addresses are ENG (RUS in parentheses); the
code of both builds is identical.

## Object

| Offset | Field |
|---|---|
| +0x04 | u8: AI search (type ≥ 4) |
| +0x08 | movement points of the search (the danger map counts beyond them) |
| +0x0C, +0x10 | `hero::getMobility(false)`, `(true)`: the points of a new day on land, at sea |
| +0x14..+0x17 | type 4 only: can summon a boat, Dimension Door, Fly, Water Walk (enough mana + 20) |
| +0x18, +0x1C | water walking and flying level (hero powers, 3 with Boots of Levitation 0x5a / Angel Wings 0x48) |
| +0x20 | u8: a record was dropped for costing more than the limit |
| +0x24 | pathCell array: (underground + 1)·2·width·height records, index ((layer + 2z)·height + y)·width + x |
| +0x28..+0x34 | searched rectangle x0, y0, x1, y1 (`init`: 0, 0, width, height) |
| +0x38 | vector<pathCell>: the open list, sorted ascending by (value, then order descending); the next is the last |
| +0x48 | vector<pathCell*>: `buildPath`'s path (destination first) |
| +0x58 | vector<pathCell*>: cells first reached with "goes on" |
| +0x68 | combat hexes (0xbb bytes) |
| +0x6C | i32* danger per cell: set by the AI around its moves (`moveHero` 0x5266d0) |

pathCell (0x1E): +0 position, +4 flags, +8 parent position, +0xC guard (a monster's position, passed along), +0x10
value (AI), +0x14 danger, +0x18 u16 cost from the start, +0x1A u16 order (cost plus penalties: rock and Dimension
Door +100, boats and spells +500, start trigger +50, monolith exits +100·(n − 1), whirlpools +16·(n − 1)), +0x1C u16
points left today. Flags: 1 reached, 2 entrance (enter_trigger decides), 4 in a boat, 8 anti-magic ground, 0x10 flying,
0x20 water walking, 0x40 Town Portal, 0x80 Dimension Door, 0x100 via castle gate, 0x200 the start's trigger,
0x400 the way goes on (layer 0; cleared → layer 1), 0x800 the parent is in layer 0, bits 12..15 direction, 16..25 Dimension Door offset.
Positions are type_point (x bits 0..9, y 16..25, z 26..29, signed); the original builds them in stack slots, so bits
10..15 and 30..31 — and bits 26..31 of the start record's flags, which every record copies — are stack garbage.

## seedPosition 0x56b710 (0x56b440)

`(hero, start, dest, limit, inBoat, type, movement, resume)`. Callers: `MovementCalculationsMouse` 0x419400 (type 0,
dest = the mouse cell, limit 59999, resume when already calculated), `markDestinations` 0x42f570 (2 and a variable
type), `aiMarkDangerZones` 0x42de50 and `checkTowns` 0x4280e0 (3), `aiChooseDestination` 0x42e0b0.
1. The hero leaves its cell (`restoreCell`); it is put back (`obscureCell`) at the end if it was visible.
2. Fields, getMobility for both, the levels (type 4: the spell flags and expertise levels). `init` if no arrays.
3. Without resume: the adventure manager's +0x54 := 0, `clear` (lists emptied; layer 0 of every level, and layer 1
   when the hero has a flying or water-walking level), the start record (flags: boat, fly/water walk when not in a
   boat, 0x400 — cleared when the hero has such a power but `CanFlyOnTile` fails) pushed onto itself; type ≥ 3: a town
   at the start → `enterTown`, else a monolith/gate entrance at the start → `enter_trigger` on a copy (+50, 0x200); type
   4: Town Portal. Always: advManager +0x50 := 1.
4. Loop: pop the last record, take its cell's record from the array; skip it when the next open record is the same
   cell and layer; entrance records go through `enter_trigger`; boat records on land are skipped; zone of control
   (not flying, type < 4, vision bit 0x100, not the start, `findAdjacentMonster`) → only the monster's cell follows;
   `testPossibleDirections`; stop when dest is inside the map and its layer-0 record is reached. Empty list → +0x54 := 1.

## pushPoint 0x4b17d0 (0x4b18a0)

Total = from.cost + step; order = to.order − to.cost + total. Outside the map or rectangle → nothing. Parent, 0x800
from the parent's 0x400; Dimension Door offsets (|dx| ≤ 9, |dy| ≤ 8). Danger (only with a map). The cell's record:
an existing one wins with a higher value (value + danger beyond the movement), or an equal value and order ≤ the new
order; a higher new value replaces it regardless of the limit; otherwise total > limit > 0 drops it (+0x20). Open list:
at 500 records the **last** (best) is dropped first; binary insertion keeps records of equal keys in FIFO order.

## testPossibleDirections 0x4b2060 (0x4b2130)

Eight directions (0x678150: up, then clockwise). Cost = `calcTerrainCost(from cell, direction, avail, Pathfinding,
road of the target, fly, water walk, native terrain, Nomads)` (in a boat: no road, no spells, no native terrain). If it
is above the points left: only from a 0x400 record, the next day (left := max points, fly/water walk dropped). Stops
(the record is not pushed unless Dimension Door): rock, a boat's entrance at sea, a diagonal sea step past a coast,
landing (except on a coast cell, type 3), Dimension Door from water. Blocked (unless flying or Dimension Door): flag
0x100, an unexplored cell (vision & player bit; types ≠ 3; human players always, AI with towns when the start cell is
unexplored too), a sanctuary for type 3, a hero of another player in a sanctuary, leaving a trigger upwards without
exitTop, an entrance at sea other than hero/boat/0x55. Entering a trigger downwards without exitTop: never. Water from
land without a boat entrance: a bought boat (flag 0x800, AI only) or spells. The record is pushed with the cell's
entrance flag unless the parent stops and the target cannot be entered (or is a town); flying/Dimension Door into an
entrance pushes a second, stopping record.

## Entrances

`enter_trigger` 0x56ae10 (0x56ab40), by the cell's type: type 0 only garrisons (same team) and border gates (keymaster
visited by the current player); 8 boats, 9 border guards, 0xd7 quest guards, 0x36 monsters, enemy heroes: type ≥ 4 (3
for heroes); 0x2b/0x2d/0x6f → `enterLith` (records at every exit of the list: one-way exits by subtype
`game+0x4e6fc`, two-way `game+0x4e67c`, whirlpools `game+0x4e77c`; exits held by a hero of another team count),
0x67 → `enterGate` (the paired gate of `game+0x4e79c` if a gate or a hero stands there), 0x62 → `enterTown` (Infernos
with the castle gate to the player's other Infernos without a visitor), all for type ≥ 3; otherwise `!cannotEnter`.
`check_adjacent_monster` (type 3: a monster next to a zone cell blocks the gate, town or lith).

## buildPath 0x56a3a0 (0x56a0d0)

From the hero's destination back to its position (not included) along the parents (layer from 0x800); the path holds
the cells whose cost ≤ maxCost. An unreached cell, an invalid position, a foreign record, a self parent or an order
above the previous one empties it. Returns the length.

## Types 4 and above: the AI's own search

Callers: `findAllDestinations` 0x42edd0 (0x42eca0) → `markDestinations` 0x42f570 with type 5 − (flag != 0):
`aiChooseDestination` 0x42e0b0 passes its own flag (type 4 with spells, else 5; its second search is type 1, limit 500),
`valueOfHiring` 0x431bd0 type 5 (a hero to hire, placed at the town). No caller uses 6+, which behave as 5.
Everything above 3 sets +0x04 (aiSearch); only type 4 sets the spell flags.

- **Setup (type 4)**: Dimension Door when spell 8 is available and `CalculateSpellCost(8, NULL,
  GetSpecialSpellTerrain) + 20 ≤ mana`; Summon Boat when `hero::canSummonBoat` (spell 0 and its plain cost, then a
  summonable boat of the hero / the player [0x69ccf4] / nobody, nearest; or at advanced level a new boat id —
  `getNewBoatId` *appends a boat* when none is free and there are fewer than 64) and no boat entrance in the 8
  neighbours; Fly/Water Walk: Angel Wings / Boots of Levitation, else spell 6/7 with cost + 20, and the level becomes
  `GetSpellExpertise(6/7)` (0..3 even without the spell), capped by the hero's fly/water-walk power. Layer 1 is cleared
  for every type ≠ 0 with a level or one of DD, Fly, WW. After the start's town/trigger: `checkTownPortal`.
- **checkTownPortal** 0x56b320: spell 9 with cost + 20, not in a boat; advanced/expert: every town of the player
  without a visitor, else the nearest (squared distance, first of equal) on the start's level if it has none; records
  with flag 0x40, value 0, step 200 (expert) / 300, order += (|dz|·(W + H)/2 + |dx| + |dy| + 4)·50.
- **testPossibleDirections, type ≥ 4**: landing on a coast cell (type 3) with the way going on costs what is left today
  (or a new day's water points plus that), clears boat/fly/ww, left := land points. A hostile hero/garrison/monster
  entrance goes through `enterHostileTrigger` (value ≤ −500000000 → blocked; a negative value is added and the cell
  becomes the guard; skipped when it is the guard already). Not blocked/stopped: `check_adjacent_monster` (same rule
  with the adjacent monster; blocked → the way stops, only a spell can go on). Stopped: Dimension Door (order +500,
  step 200/300, flag 0x80) if from a going-on record without anti-magic (flag 8). Blocked: DD, else Fly (not in a
  boat; order +500, cost with the fly level, left := land points − cost). Needs a boat: from a going-on record onto a
  non-entrance cell, a summoned (DD flag not needed; not from anti-magic) or bought (cell flag 0x800) boat record
  (0x404, order +500, cost: the step's plain cost — for the AI all that is left today or a new day's land points plus it
  — value += `aiGetShipCost` unless summoned, left := sea points); then DD, else Fly or Water Walk by the *levels*
  (fly ≤ ww → water walk), +500 unless the artifact gives it.
- **enter_trigger, type ≥ 4**: boats are boarded (cost += left, left := sea points, fly/ww cleared, flag 4 also in the
  cell's record); border guards like gates; hostile garrisons, heroes and monsters pass (their value was taken on
  the way in); quest guards: no quest or expired → no; not visited by the hero's player → yes; else the quest's
  `isSatisfied(hero)` (vtable +8) and value −= `getAIPaymentValue(owner)` (vtable +4: artifacts via
  `aiGetValueOfArtifact`, creatures' AI value × count, `aiResourceCost` by player number 0x5271a0, others 0).
  `enterLith` (not two-way monoliths): the lowest value of the monsters next to the exits is added to all exits (one
  at ≤ −500000000 → no exit at all) and each exit's adjacent monster becomes its record's guard. `enterTown`: type 4
  counts gates the player can pay (min over resources of have/price, at most 2); an unbuilt castle gate needs
  `town::canBuild(22)` and a count: −aiResourceCost(price) on the start town (count −1) and on each target.
- **aiGetShipCost** 0x431160: a town of the player whose boat cell is the point (its shipyard's cost unless built) or
  a cell of the AI's shipyard list (player +0x8c) whose data bytes 1, 2 name the point; +10 wood, +1000 gold,
  −aiResourceCost; else −200000. **aiResourceCost**: _ftol(cost·value + total) per resource (values: player +0x128).
- **Valuation**: `aiValueOfEvent` 0x52c1f0 → 0x528520 (RUS 0x52c040 → 0x528370, 5 bytes longer) with 0 movement
  points; the search asks it only for monsters (0x36: `valueOfMonsters` → `aiValueOfCombat`), heroes (0x22: swap
  value or combat with `valueOfEnemyTown`) and garrisons (0x21). Ported in `h3/adv/ai_event.*` (see ai_adventure.md);
  the search still takes it as an input (`SearchAi::valueOfEvent`), and its tests call the image's function.

## Not ported

`aiValueOfEvent` and `aiGetValueOfArtifact` 0x433aa0 are ported elsewhere but remain inputs of the search. Combat: `seedCombatPosition`, `findCombatPath`,
`pushCombatPoint`, `markTeleport`, `setMoat`, `getHex`, `getTravelTime`.
