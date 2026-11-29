# In-game towns: `game::processOnMapTowns` and `town::initialize` (specification)

Date: 2026-10-17. Reference: ENG SoD 3.2 HD; addresses **ENG (RUS)**, names from homm3-decomp (H3API in brackets).
Everything below is checked against the instructions **[asm]**; the code of both builds is identical (RUS
`initializeSpells` tests one always-true range check with `JL` instead of `JC`). Port: `src/h3/game/town_state.*`,
`src/h3/map/town_setup.*`; tests: `tests/difftest/diff_town_state.cpp`.

## 1. `H3Town` (0x168), the vector `game+0x21610`

The copy constructor `std::_Construct` `0x4d3650` (`0x4d3360`) and `town::operator=` `0x4d3e10` (`0x4d3b20`) copy
member by member; the bytes they skip are padding (`+0x0a`, `+0x0b`, `+0x15`, `+0x35..+0x37`, `+0x42`, `+0x43`,
`+0xc1..+0xc3`).

| Offset | Size | Field | Notes |
|---|---|---|---|
| +0x00 | 1 | number | index in the vector (byte); claimTown takes it `MOVSX` |
| +0x01 | 1 | owner | −1 none |
| +0x02 | 1 | builtThisTurn | claimTown may clear it on a capture (not modelled) |
| +0x03 | 1 | unk03 | copied, never written by these functions |
| +0x04 | 1 | type | 0..8, used `MOVSX` |
| +0x05..+0x07 | 3 | x, y, z | the entrance cell |
| +0x08, +0x09 | 2 | boatX, boatY | the shipyard's boat cell, 0xff none |
| +0x0c | 4 | garrisonHero | −1 |
| +0x10 | 4 | visitingHero | −1 |
| +0x14 | 1 | mageLevel | highest guild level built |
| +0x16 | 28 | recruits[14] | int16; levels 0..6, then upgraded |
| +0x32 | 1 | unk32 | cleared by claimTown when the owner changes |
| +0x33 | 1 | manaVortex | 1 |
| +0x34 | 1 | mysticPondCount | |
| +0x38 | 4 | mysticPondType | −1 |
| +0x3c, +0x40 | 4, 2 | portal creature, count | H3API `H3CreatureSlot16` |
| +0x44 | 120 | spells[5][6] | the guild's spells, −1 none |
| +0xbc | 5 | guildSpells[5] | spells offered per level (H3API `magicGuild`) |
| +0xc4 | 16 | name | VC6 `std::string` |
| +0xd4 | 12 | excludedSpells | `bitset<70>`: never offered (H3API `spellsRelated`) |
| +0xe0 | 56 | garrison | `H3Army` |
| +0x118 | 56 | dwellingBonus[14] | int32 per town creature: dwellings owned outside (H3API `guards0`, an army — wrong) |
| +0x150 | 8 | built | `bitset<64>`, building ids 0..43 |
| +0x158 | 8 | builtIncluded | built + the buildings they include (H3API `built2` "for the remaining buildings" — wrong) |
| +0x160 | 8 | buildable | |

`town::town` `0x5be280` (`0x5be690`): number, x, y, z, type, builtThisTurn, mageLevel 0; owner −1; garrisonHero,
visitingHero, mysticPondType, portal creature −1; manaVortex 1; mysticPondCount 0; empty name and excludedSpells; an
empty army; `built = builtIncluded = [0x66cde8]` (the village hall, building 10). The string's allocator byte gets a
stack byte. Not written: unk03, the boat cell, recruits, unk32, the portal count, spells, guildSpells, dwellingBonus,
buildable.

## 2. Tables

- Building bits `0x66cd98` (`0x66bdb8`): `1 << k` for k = 0..63 (`0x66cd90` is 0).
- `initializeGameData` `0x4eb810` (`0x4eb4f0`), run at startup: per town type a requirement list
  (`0x63ec80`.. (`0x63dc60`..): `{b, r1, r2, …, −1} …` until a negative head) gives `allowed[t]` `0x697740`
  (`0x696760`) = the heads, and `requirements[t][b]` `0x6977e8` (`0x696808`); the included lists (common `0x63fbc4`
  (`0x63eba4`), then the town's own `0x63fca0`.. (`0x63ec80`..)) give `included[t·44 + b]` `0x6a8c20` (`0x6a7c60`):
  `mask[head] |= bit(item) | mask[item]` in list order. It ends with `town::initializeHordes` `0x5be360`
  (`0x5be770`): the horde table `0x6887f0` (`0x687810`, 9 × 2 × 0x10: creature, bonus, level, upgraded creature,
  bonus, level + 7) gets the level of each horde creature found among the town's first 8 creatures; entries with
  creature −1 keep level 0 and upgraded level 0.
- `.h3m` building bit → building `0x688910` (`0x687930`), 9 × 41; 44 means "none". `included[t·44 + 44]` is read for
  it: for Conflux that is the word after the table, `BuildingCosts::dwelling[0][0]` (wood, mercury).
- Neutral garrison `0x688ed4` (`0x687ef4`): chances 33/33/20/13, low 8/5/3/1, high 15/7/5/3 (levels 1..4).
- Guild spells per level `0x6782a3` (`0x6772c3`) + 1..5: 5, 4, 3, 2, 1. Horde buildings `0x642e30` (`0x641e08`): 18,
  19, 24, 25 (the next word is code). Vision margin `0x63ac70` (`0x639c50`): 0.5.
- Name pools `0x6971f0` (`0x696210`): 9 `H3IndexVector(0, 15)` made by the C++ initializer `0x4ca6a0` (an eh vector
  constructor, atexit destructor). Names `0x6a60b0` (`0x6a50c8`): `initializeTownNameText` `0x5b9970` (`0x5b9a50`),
  `townname.txt` rows 0..143 cell 0 (16 per town type; "" for an empty row) — `TextInit::TownNames`.

## 3. `game::processOnMapTowns` `0x4ca730` (`0x4ca830`)

Called by `game::newMap` after `randomizeHolyGrail`, with `[0x698450]` = 1 and every player's town count 0.
1. Every name pool: all entries unused again, `available` = size.
2. A stack `town` prototype; the vector resized to the setups' count: `insert(end, n − size, proto)` or
   `erase(begin + n, end)`; the kept towns are untouched. The prototype's unwritten fields are stack garbage.
3. For z < (mapInfo underground ? 2 : 1), y < `[0x6783cc]`, x < `[0x6783c8]`: a cell of type 98 or 77 with the
   entrance flag (`+0x0d & 0x10`): `index` = the cell's data (no check); the town gets x, y, z, number = index; a 77
   becomes 98 with subtype `(short)setup.type` and `RefreshMapItemAppearrance(cell)`; the name: the custom one
   (`assign`), or `ChooseRandom(pool[setup.type])` (rand() % available; none for one), while −1:
   `Range(0, 8)` and that pool (no exit if every pool is empty); `town::initialize(setup)`;
   `RefreshMapItemAppearrance(cell)`.

## 4. `town::initialize(setup)` `0x5c0a70` (`0x5c0e50`)

type := setup.type (byte), owner := −1, dwellingBonus := 0, `claimTown(number, setup.owner, false, false)`. Garrison:
custom — counts from the setup, type −1 for a count < 1, a type ≤ −2 is level `(−2 − t) / 2` (+7 for odd t) of the
town's creatures; otherwise empty, and for a neutral town per level 1..4 `Range(1,100) ≤ chance` →
`AddStack(creature, Range(low, high), −1)`. Every army access goes through `town::getArmy` (the garrison hero's army
if `garrisonHero ≥ 0`). Then `initializeBuildings`, `builtIncluded` = built | included of each, `excludedSpells` :=
setup `+0x70`, `initializeSpells(setup)`. `town::giveSpells` `0x5be430` is not called (it differs between the builds:
ENG's Conflux-grail branch gives only spells of level < Wisdom + 3 and never spell 57; RUS gives every spell not
excluded).

`initializeBuildings` `0x5c0cc0` (`0x5c10a0`): recruits, built, builtIncluded := 0; createBuilding(10); forbidden: the
grail 26 if the victory is "build the grail" (type 4) and `isGrailTarget` fails (`0x5f2500`: the victory x/y (10 bits,
words `+0x48`/`+0x4c` of mapInfo) and z (4 bits, `+0x50`) equal the town's, or are all ones); the shipyard 6 unless
the type allows it and `checkShipyardSquare` (water, not blocked `0x100`, no entrance `0x1000` but a boat's (type 8),
inside the map on the town's level) accepts (x − 1, y + 2) or (x + 1, y + 2) — that cell becomes the boat cell (after
boatX/Y := 0xff). Custom buildings: the disabled `.h3m` bits forbid their buildings (18 → also 19, 24 → also 25),
buildable := allowed & ~forbidden; the built bits (0..40) give `bit(b) | included[t·44 + b]`, the unbuildable ones are
dropped, `createBuilding` for each in id order. Otherwise buildable := allowed & ~forbidden, the fort 7 if
setup.fort; an owned town gets the tavern 5 and, with a fort, the first dwelling 30 and with `Range(1,100) ≤ 30` the
second 31; a neutral town 30 and 31.

`town::createBuilding(b)` `0x5bed30` (`0x5bf110`): built |= bit b, built &= ~included[t·44 + b]; for the horde
buildings H = 18, 19, 24, 25 with levels L = (horde 0, +7, horde 1, +7): `b == H` clears dwelling 30 + L and, for
L < 7 with the upgraded dwelling 37 + L built, turns H into the next H (dropping 37 + L); a built H with `b == 37 + L`
does the same; dwellings 30..36 set their level's recruits to the creature's growth (low 16 bits), 37..43 move them
to the upgraded level; in Rampart, Necropolis and Conflux the halls 10..13 also create 23, 27, 28, 29.

`town::initializeSpells` `0x5bea00` (`0x5bede0`): excluded = town `+0xd4` or `disabledSpells` (game `+0x4a`); per guild
level L, `guild[L] + 1` slots: the first free forced spell (setup `+0x7c`) of level L, else a free spell of level L
by `Range(1, Σ chance[type])`, or −1; then mageLevel (buildings 4..0) and guildSpells[L] = guild[L] (+1 for a Tower
with the library 22 in builtIncluded) minus trailing −1.

## 5. `game::claimTown(number, owner, false, false)` `0x4c5ea0` (`0x4c5fa0`)

Nothing if the owner does not change. Else (`[0x698450]` = 0: `recordClaimTown`) unk32 := 0; the owner's dwellings
(game `+0x4e398`, owner `+0x57`, first creature `+4`; RoE skips the elementals 112..115) take −1 from
`changeGeneratorBonus` of the owner's towns of the creature's faction; (an old owner: team checks, `town::deallocate`
— not reached from `initialize`); owner set; `armyGroup::initialize` of `getArmy`; the town appended to the owner's
list (playersInfo `+0x3e`/`+0x40`); `setVisibility(x, y, z, owner, 5)`; a Tower with the lookout 21 in built: radius
20, with the grail 26: `(w/2, h/2, 0..1, owner, w)`; then +1 for every dwelling as above. At that point built is the
prototype's (the village hall) or a kept town's old one.

`game::setVisibility(x, y, z, player, radius, drop)` `0x49cdd0` (`0x49cf00`): player 0..7; mask = the players with
the player's team (mapInfo `+0x0d`); the square clipped to the map, `sqrt(dx² + dy²) ≤ radius + 0.5` (x87 compare);
`pH3TileVision[(h·z + y)·w + x] |= mask` (the globals w, h); every changed cell goes into a `type_record_shroud`
(`{x:10, y:10 | z:4 << 10, old, new}`, the upper bits are those of the `(double)radius` stored there first: 0),
which is appended to game `+0x4e7ac` unless `drop`, empty, or `[0x696a54]` (replaying).

## 6. What `RefreshMapItemAppearrance` (`0x4c9650`) needs from a town

Its town branch (cell type 77 or 98 with the entrance flag) takes the town of the cell's data (`getMapExtraInfo`;
−1 → NULL, a crash) and picks the DEF by `town.built`: the capitol 13 → `0x677a54` ("AVCcasz0"…), else the fort 7,
the citadel 8 or the castle 9 (`H3Town::IsBuildingBuilt(9, 0)` `0x4305a0`) → `0x677a30` ("AVCcasx0"…), else
`0x677a0c` ("AVCcast0"…), indexed by the cell's subtype. `TownMapArt` gives 2/1/0. For a random town the first call
comes **before** `town::initialize`: it sees the prototype's built (the village hall) or a kept town's old built.
