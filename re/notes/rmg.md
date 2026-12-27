# Random map generator (RMG)

Reference: GOG `HEROES3.EXE`, homm3-decomp `src/rmg.cpp` (~200 functions), `rmg_terrain.cpp`, `rmg_voronoi.cpp`,
`rmg_support.cpp`, `rmg_road.cpp`, `rmg_river.cpp`; headers `include/rmg.h`, `rmg_terrain.h`, `rmg_request.h`. GOG
addresses first, ENG HD in parentheses. Port: `src/h3/rmg/`.

## Entry and flow

`TRandomMapRequest::generate(fileName, progress)` 0x54c090 opens a `TGzFile` ("wb6") and calls `generateToFile`
0x54bf60: clamps the monster strength (+3, 1..5), forces 1+1 players when fewer than two, constructs
`type_random_map_generator` 0x537b10 (loads the templates, the object prototypes, the object generators), marks the
human seats and town choices, `generate()` 0x549930, then `writeMap` 0x54abf0 (an .h3m into the gz file).

`generate()`: `rand() % templates.size()` picks the template; player slots are mapped; `initializeZones`, the zone
boundaries per level (Voronoi), `paintZoneTerrain`, towns, connections, mines, treasures, monsters, roads, rivers,
decoration. Every random choice is the CRT `rand()` (the image's per-thread state), so the image and the port can be
compared step by step from the same `srand` seed.

## Done (diff-tested)

| Piece | Port | Test |
|---|---|---|
| `loadTemplates` 0x537ff0 (0x5384e0), `readRmgTemplateZones` 0x538480, the inlined connection reader, `findZone`, `hasPlayerSlots` | `rmg_template.*` | `Diff_RmgTemplates`: every size × levels × water × version × player count (3456 requests) |
| `TRmgVoronoi` (0x5fd010..0x5fdb40): quad-edge Delaunay, `addSite`, `buildVertices` | `voronoi.*` | `Diff_RmgVoronoi`: 4000 random site sets, the edge vector in order |
| `TTerrainPlacementOp` / `TRmgTerrainPainter` (0x5b3780..0x5b76f0) with the ten terrain rules | `terrain_painter.*` | `Diff_RmgTerrainTables` (the rule tables against the exe), `Diff_RmgTerrainPainter` (random maps and strokes) |
| Roads and rivers: `TRmgLinePatternTable`, `selectRmgLinePattern`, `refreshRmgLinePoint`, `clearRmgLineRectangle`, `TRmgLineWalker` (0x4f9be0..0x4fa3c0), `TRoadOp`/`TRiverOp` and their placement ops (0x55ed70..0x55f460) | `line_painter.*` | `Diff_RmgLines`: 4000 random polylines over maps with water/rock and existing lines |
| Zone layout: `TRmgZone` 0x5329e0, `chooseTerrain`, `chooseCreatureTownType`, `canConnect`, `canPlaceZone`, `appendZonePositions`, `filterZonePositions`, `positionZone`, `initializeZones` 0x53bcb0 | `zones.*` | `Diff_RmgZones`: every accepted template of random requests (2736 layouts) |
| Zone terrain: `paintZoneTerrain` 0x53e6a0 with `calculateZoneBounds`, `recenterZone`, `insetIslandZone`, `drawIslandBoundary`, `fillIslandInterior` (the islands' inset coasts) | `boundaries.cpp` | `Diff_RmgZoneTerrain` (with the boundaries) |
| Zone boundaries: `buildZoneBoundaries` 0x53e050, `traceZoneBoundary`, `clipRmgBoundaryPoint`, `drawIrregularZoneBoundary`, `drawStraightZoneBoundary`, `fillZoneArea`, `joinExtraZones`, `propagateZoneDistances`, `initializeDistances` | `boundaries.cpp` | `Diff_RmgZoneTerrain`: loadTemplates + initializeZones + every level + paintZoneTerrain; zones, connections and every map cell's zone, flag and terrain tile (197 layouts) |
| The rest of the generator: the constructor 0x537b10 with `loadObjectPrototypes` 0x536200, `readObjectPlacementRules` 0x536560, `initializeObjectGenerators` 0x538b10 (the treasure definitions 0x534160..0x534fd0), `TRmgObjectPropertiesRef` (outline 0x532c80, overlap priorities 0x532e40), `type_random_map`'s placement queries (0x531170..0x531ea0, 0x543c70), `scoreObjectPlacement` 0x536bc0, `decorateMap`/`decorateMapCell` 0x537970/0x5373a0, the generator's `addObject` 0x5402a0 (object-distance flood), towns (0x544a50, 0x544ae0, 0x544d90, 0x545250), mines (0x545580..0x545f60), `selectObjectPrototype` 0x546040, treasure groups (0x535040..0x535ee0, 0x546190..0x547360), prisons/seer huts/keymaster tents (0x54b100..0x54bc50), connections (0x53e9e0..0x544920: carved paths, zone borders, water islands, cost floods, ground crossings, guards 0x540b20, border guards, shipyards, gates, monoliths, junctions), `decorateUnderground` 0x5439e0, roads 0x547880..0x548290, rivers 0x548500..0x549870, `generate` 0x549930, `writeMap` 0x54abf0 with `writeMapHeader` 0x549cb0, the object writers 0x533170..0x5340c0, `writeRmgObjectPrototype` 0x54ae30, `assignRmgTeams` 0x54ab40, `generateToFile` 0x54bf60, `TRandomMapRequest::generate` 0x54c090 | `generator.*`, `objects.cpp`, `connections.cpp`, `placement.cpp`, `roads_rivers.cpp` | `Diff_RmgGenerate`: random lobby requests, the image's generateToFile against GenerateToFile with the same seed; the state after every call of generate's body and after the treasure passes' calls (cells, objects, zones, prototypes, counters, RNG), then the .h3m stream byte for byte. `Diff_RmgGenerateFile`: the .rmg (gzip "wb6") files byte for byte. `Diff_RmgLoadGenerated`: game::loadMap on generated maps, the image's against ours |

## Findings

- rmg.txt rows have 85 cells (16 have 183); the original reads cell 2 of a 2-cell row and cell 3 of a 3-cell row past
  the row's vector (the homm3-decomp hotfix guards it); rmg.txt has no such rows.
- `TRmgTemplate::hasPlayerSlots` counts the computer zones on top of the human ones.
- Voronoi `InsideCircle`: int32 squared norms times int32 areas in 64 bits; the circumcentre uses integer division.
- **The terrain painter divides by zero** (`rand() % frameCount` with an empty range) when a transition shape has no
  frames in the terrain's table — e.g. water or dirt neighbourhoods that need shape 24 or a blend shape. In the
  random-stroke test about one map in five faults; the port faults at the same step (the test checks both).
- The terrain rules, `g_tileDirections` and the transition pattern table are C++ globals: the stand does not construct
  them, the test runs their constructors (arguments as in the static initializers).
- **The original reads uninitialized memory**: `buildZoneBoundaries`' stack test zone and the `new`'d water template
  zones never set their allowed towns, so `TRmgZone`'s constructor may take a `rand()` depending on whatever was
  there (the homm3-decomp hotfix clears them). The same seed can therefore give different maps in the game. The port
  takes such memory as zero; the tests zero what the image's `operator new` returns (0x616ed2 patched) and the stack
  below the call.
- `chooseCreatureTownType` is always called with `expanded` (version >= 0): all four entries of the terrain's town
  row count, so a -1 entry can be chosen.
- `filterZonePositions` keeps all candidates when only the first one is on a free level (`candidate > 0`).
- `drawStraightZoneBoundary` and the boundary tracing have no bounds checks: coordinates off the map alias other
  cells or land outside the map array (the port aliases the same way and counts writes outside; none in the tests).
- More C++ globals of the generator the stand does not construct: `g_rmgDirections` 0x69cdc0 (east first, clockwise);
  the generator's own `m_map` needs the `type_random_map` vtable 0x6409cc in a stand-in object.
- The generator's constructor seeds the CRT RNG with `time()`; `generate()` picks the template with `rand()`.
- A fault inside the image cannot be caught by `__except` (the image's SEH frames are refused): `throw_catch.h`'s
  `CallGuarded` uses a vectored handler that returns to the caller's saved stack.

- **The image's own end-to-end test conventions** (Diff_RmgGenerate): time() of the base constructor 0x536070 (the
  CRT function 0x6198e0) returns the seed; operator new zeroes its memory and 0x100 bytes after it; the stack is
  zeroed before generateToFile and before every buildZoneBoundaries (its stack test zone); the CRT RNG state is
  `_getptd()->_holdrand` (+0x14). Snapshots come from thunks that the calls of generate's body (and the treasure
  passes' calls) are redirected through.
- `TRmgTreasureGroup`'s constructor runs reset 0x535040: the 16x16 scratch map starts as dirt with frame 0, not as
  cleared (water) cells. Seer-hut and keymaster-tent groups are never reset otherwise.
- **markRiverCoastTarget 0x548a40 checks `x > width`** instead of `>=`: on the last row of the last level it reads
  (and may mark as a river outlet) the cell right after the map array, heap memory in the game. The port takes the
  few cells right after an array as zeroed memory that keeps what is written (`CellGrid::kPhantomCells`).
- `m_nextKeyTentColor` (+0xf5c) is never initialized: generateToFile's stack (0 in the tests and in the port).
- A zone without an alignment can get its first town from placeAdditionalTowns (a random type): its alignment stays
  -1, and generate's count `++m_primaryTownZoneCountsByAlignment[-1]` increments m_primaryTownZoneCount (+0xf60) a
  second time; writeMapHeader's `1 << -1` sets bit 31 of the player's allowed towns (only the low 16 bits are
  written).
- `createGuard` 0x540b20 on RoE maps keeps creature 117's prototype index without evaluating it (the exclusion stops at
  118, the evaluation starts at 116): it can be chosen with a count from its own value.
- `tryPlaceMine` uses the trigger and width of the last scanned mine prototype, not the chosen one.
- `createRiverToJoin`/`createRiverToOutlet` test the last inspected cell, not the reached target; the outlet search
  marks that cell an outlet and paints from it.
- The description is a 500-byte buffer: with many human seats and town choices sprintf/strcat overflow it into the
  following locals; the town choice text names the town of the player's index (`g_rmgTownNames[player]`), not the
  chosen town. The frame (RMG-04a, from the asm): description at `[ebp-0x324]`, then mainTowns `[ebp-0x130]` (96
  bytes, cleared after the write), the hero flags' bytes `[ebp-0xd0]` (31 bytes, cleared before use), legalAlignments
  `[ebp-0xb0]` (cleared after), a bit vector `[ebp-0x90]` (constructed later), `[ebp-0x88..-0x78]` (zeroed before
  use), mapName's std::string `[ebp-0x74]` (allocator byte, `_Ptr` at `-0x70`, `_Len`, `_Res`; live until the inlined
  destructor at 0x54aa9a reads `_Ptr` and decrements `_Ptr[-1]`), then the strcat loop's counters (`-0x2c`, `-0x24`
  this, `-0x10`), the SEH record and the return address. So a description of up to 691 characters is harmless; from
  692 on (a template name of roughly 160 to 520 characters, by the seats and town choices: rmg.txt does not limit it)
  the NUL or the text lands in `_Ptr` and the destructor writes through it - ours refuses
  (`Generator::WriteMapHeader`), and Diff_RmgCustomTemplates covers 501, 600, 690 and 691 against the image and the
  refusal at 692 and 800.
- writeMap writes the prototypes in use (reference count > 0) after `objectPrototypes[71][0]` (random monster) and
  `[124][0]` (hole), then the decoration objects, then the rest; a prototype's reference count drops when an object is
  deleted (the port keeps deleted objects and releases their counts).
- **generate's player map writes outside its arrays.** Its frame is players[8] at ebp-0x34, humanSlots[8] at
  ebp-0x14, allSlots[8] at ebp-0xc, the selected template index at ebp-4. A human or computer zone without a player
  index (rmg.txt column 13 empty: -1; island templates have them) writes humanSlots[-1] (players[7]'s top byte,
  rewritten) and allSlots[-1] = humanSlots[7], which makes slot 7 a human slot; a slot search that runs off the
  eight slots clears allSlots[8], the template index's low byte, so initializeZones can use another template than
  the name in the description; playerIndexMap[9..] land in m_opaque0f04. MapPlayers emulates the frame.
- generate 0x54c090 opens the gzip file before generateToFile, whose generator then lies over gzopen's stack
  residue: in the game the first keymaster colour (m_nextKeyTentColor) comes from it. The tests zero the stack
  before that call too.

## Next

The generator is complete: `GenerateRandomMap` writes the same .rmg file as `TRandomMapRequest::generate`, and the
game starts it through game::newMap like any scenario (loadMap is the ported reader). Left outside the block: the lobby
dialog (TSingleSelectionWindow::GenerateRandomMap: request values, the progress dialog, the error messages) and the
network's transfer of the generated file.
