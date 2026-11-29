# The adventure map view: drawing, radar, routes, scrolling

Port: `src/h3/ui/advmap/` (namespace `h3::ui::advmap`). Reference: the GOG exe; homm3-decomp's `advmgr.cpp` (completeDraw
and its passes, getCloudLookup, the hero/boat parts, updateRadar, showRoute/hideRoute, screenScroll, checkScreenScroll,
redrawAdvScreen), `cursor.cpp` (drawCursor, drawCursorShadow, drawCursorAlpha) and `game.cpp` (showHeroesLogo). Every
function below is 100% matched in homm3-decomp except updateRadar (the source's own note); the asm was read where a
calling convention or a table mattered.

| File | What |
|---|---|
| `adv_view.h` | AdvMapSprites (the DEF slots of advManager +0x60..+0x1ec), AdvMapView (the view's advManager fields), AdvMapWorld (the game, the screen, the globals), the passes, CompleteDraw, UpdateRadar, ShowHeroesLogo, UpdateScreen |
| `adv_draw.cpp` | drawGround (terrain with its flips; the border tiles edg.def), drawRiver, drawRoad, drawUnderlay (flat objects), drawAdvObjShadow, drawAdvObj (the objects by layer, flags in the owner's colour, the heroes' and boats' parts, the moving object), the arrow passes, drawShroud with getCloudLookup, the cursor (the moving hero), the frame's gems, completeDraw |
| `adv_cells.*` | the cell lookups (NewfullMap::cell, advManager::getCell with type_point's validity), getMapExtra, the heroes and boats, getFlaggedObjectOwner, getRouteArray, getMapObject / getMapExtraInfo / getTriggerCell, the CSprite calls of the passes |
| `adv_radar.cpp` | updateRadar (the mini-map), showHeroesLogo, advManager::updateScreen (the animation tick) |
| `adv_control.*` | showRoute / hideRoute (the route arrows of the selected hero), screenScroll, checkScreenScroll, mouseInScrollZone, redrawAdvScreen, setInitialMapOrigin |
| `adv_res.cpp` | the DEF names of advManager::open in its load order |
| `adv_hover.*` | the hover line (setRolloverText with type_cell_adjuster and every help builder), processHover / processWaitingHover (the pointer, the click command), getNormalCursor, inMapArea; HoverTextsFrom builds the text tables from the loaded texts |

## Drawing (completeDraw 0x40f3f0)

- The view is 21 x 19 cells from (origin - 1): x -1..19, y -1..17, each 32 pixels at (scrollX + 32·x, scrollY + 32·y),
  drawn 8 pixels lower, clipped to x 8..600 and y 0..544 (the frame's inside).
- The passes in order: ground; (not the puzzle map) rivers, roads (16 pixels lower; the map's last row 16 shorter),
  flat objects; object shadows (and the cursor's and the heroes'/boats' shadows); (route shown) arrow shadows; objects;
  (route shown) arrows; the moving hero at 50 % (drawCursorAlpha) when the cursor is drawn; (not the puzzle) the
  shroud; the gems; the chat line and the bottom view (the host's).
- Objects: for each layer 0..6 the cell's draw entries of that layer (cells of the template whose draw mask bit is set
  and that are not flat); after layer 1 the front parts (0..2) of the heroes and boats whose trigger is in the 3 x 2
  cells around, after layer 2 the back parts (3..5), and there the cursor's two rows (view cells 8..10 of rows 7 and
  8). A cell without objects draws all six parts, then the cursor. Flagged objects (dwellings 17/20, garrisons,
  lighthouses, mines, random towns, shipyards, towns) take the owner of their trigger cell's object (a hero's cell:
  the object under it) as format-3 colour 5: system palette [64 + owner].
- The frame of an object is (animCtr + the object's random byte) % frames of sequence 0; heroes, boats and their flags
  use animCtr % frames of sequence 0 drawn from the stand sequence of their facing (all stand sequences have one
  frame). The cursor draws its own sequence and frame count, the flags (animCtr + frame count) % 8.
- The shroud: a seen cell (vision word & g_mapVisibilityBit) is not covered; an unseen one takes tshre.def's edge
  frame g_cloudType[neighbour bits] (100 and above: mirrored; frames 1 and 5 alternate with x, 3 with y), or with no
  seen neighbour tshrc.def frame ((x·85 ^ y·85) / 64) & 3.
- The border tiles (edg.def): corners 16..19, top 20 + (x & 3), right 24 + (y & 3), bottom 28 + (x & 3), left
  32 + (y & 3), elsewhere (x + 16) % 4 + 4·((y + 16) % 4).

Behaviour worth knowing (ported as the original has it):
- drawGround's bottom border row compares x with the map's height (`srcX < g_mapHeight`); maps are square, so it never
  shows.
- updateRadar writes its pixel blocks with a hard-coded 800-pixel row stride but advances the rows by the live pitch.
- updateRadar draws the view rectangle's frame -1 when g_inViewWorld is set with a scale other than 16, 11.84 or 7.68
  (the original indexes the sprite at -1; the port counts it as undefined).
- The radar's large maps scale by 4/3 with a 3-phase pattern of 1 or 2 pixels in both directions; the rectangle's
  origin is truncated from the x87 product of the float scale (1.33f) and the origin.
- showRoute computes the native terrain of the hero's army and does not use it; hideRoute is also called from
  showRoute's no-path branch with updateScreen, and showRoute then redraws once more.
- getTerrainCost(hero, point, direction, moveLeft) is fastcall with the type_point on the stack: ECX the hero, EDX the
  direction.
- redrawAdvScreen changes AdvMap.pcx's cached palette entries 224..255 (the local player's colours) for good.

## The hover line and the pointer (setRolloverText 0x40b150, processHover 0x40e360)

- type_cell_adjuster lifts the hero or boat standing on the object's trigger (restoreCell) so the text describes the
  object under it, and puts the current hero, while it is the cursor (off the map), on its own cell when the pointer
  is on view cell (9, 8); the port reads the cell as the adjuster leaves it without changing the map. The round trip
  (restoreCell at the hero's mixedPosition, obscureCell at its x, y, z) leaves the map as it was only for a hero (or
  boat) that stands on the trigger: some user maps have a trigger naming a hero that stands elsewhere (a hero placed
  twice), and hovering the object then moves cells for good in the original - not reproduced (refused).
- A monster cell that is not its trigger leaves g_text as the last user of the buffer left it: refused.
- The texts per object type: the name (objnames.txt), for a trigger the info flag's name (xtrainfo.txt) when the local
  player has it and visited / not visited (genrltxt 353/354) by the current hero's flags (+0x105), its visit dwords
  (+0x57..), the player's object flags (+0xb8..+0xc4), the obelisks, the border tents, the cell's visited bits (bits
  5..12) - each arm as the original has it (some need a current hero, some do not); towns "name, type"; heroes by
  genrltxt 16 (name, class; hero 27 in campaign 15 is a Sorceress); monsters by the army size names; mines, creature
  banks (the guards' description), shrines, the tree of knowledge, witch huts, generators with their owners.
- Watch players differ per arm: g_curWatchPlayer for the creature banks, quest guards and the fountain of fortune,
  g_netLocalGamePos for the shrines, the tree, the witch hut, wagons, tombs, water wheels and windmills, the hero's own
  owner for the pyramid, the local player elsewhere.
- drawRolloverText is inlined into setRolloverText: m_advWindow->broadcastMessage(0x200, 3, 200, text), drawWindow,
  the rollover widget's rectangle to the screen.
- processHover only acts when the pointer moves to another cell; the turns of a path cell are (cost - points - 1) /
  maxPoints + 1, at most 3, added to the walk/sail pointer (6 frames a turn; the boat event pointer adds the turns
  themselves). inMapArea compares x with the map widget's y + width (the original's typo).
- A quest guard's or seer hut's text adds its quest's description (type_quest::getQuestDescription, QuestDescription:
  the text group's fourth format of the quest's variant with the quest's argument) once the player has met it.

## The adventure window frame (adv_chat.*, adv_window.*, mouse_manager.*, the vw passes in adv_draw.cpp)

- The chat manager keeps CChatStr's 0x88-byte records: strncpy(127) leaves a 127-character line without its
  terminator, and strcat / the font's line count run on into killTime and the next record as the original's do (the
  port stops at the array's end and at the widget buffer's maxLines * 127 bytes: counted as undefined). addChat drops
  the oldest line at 20 messages (not maxLines); setMaxLines ignores its argument; resumeTimeOuts walks 20 records.
- systemMsg / turnDurationMsg / playerDropMsg / playerEnterMsg vsprintf their format, put the prefix (genrltxt 54)
  before it and pass the result to addChat as its format: a '%' left in the line is read as a directive.
  CTurnDuration::isClose is inlined into turnDurationMsg. sendChat's ping reads the clock once for CPingMsg;
  transmitRemoteData is inlined (nothing without g_remoteOn). The whisper line takes the recipient's raw m_name.
- CChatEdit::onKeyPress switches on the pressed character (getCharPressed): 1 Escape, 0x1c Enter, 0x3b..0x42 the F
  keys, so the characters ';' .. 'B' of a key message send the line to players 0..7. CGameChatEdit takes keys only
  after Tab activated it.
- TAdventureMapWindow::processRightSelect asks townQuickView with m_townIds[topTown + slot] unchecked (-1 included);
  the hero arm checks topHero + slot against the hero count. The help popup is at (592 - width, (600 - height) / 2
  - 10). processHover's hero arm covers the portraits, movement and mana bars and the locators (39..43); ids
  1001..1015 keep the empty text.
- town::getArmy is the garrison hero's army when the town has one (the town bottom view).
- View world: every pass returns for a cell outside the map first, so vwDrawGround's border branch is dead code. The
  scaled copy (inlined, and vwClipScaleToScreenBuffer) reads row y from the scale line of row y - 1 (row 0 from row
  0): the source row moves at the end of each drawn row; skipped rows move neither row. The clipped copy is used when
  the cell reaches x < 8, x + scale >= 600, y < 8 or y + scale >= 552. With all cells shown the shroud row below the
  map reads the vision words past the level (counted as undefined when past the array).
- The mouse manager's hot spot is g_mouseHotSpots[set][frame] without checks (frame -1 of set 0 reads before the
  table: undefined); the spell set's animation divides by the frame count. ddBlit reads the clock once before its
  first Blt and does nothing for an empty source rectangle.

## Not ported / the host's

- The sound, the network popup checks: AdvMapWorld / AdvMapHost callbacks.
- The pathfinder and the terrain costs of showRoute are the host's (ported in `h3/adv/pathfinder.*` and
  `h3/adv/adv_step.cpp`); the walk sample switch of drawCursorAlpha.
- setInitialMapOrigin's callees (mobilizeCurrHero, the elevation button, the ambient music, the environment sounds)
  are the host's. g_terrainMusicIds has nine entries: rock terrain reads the byte after it.
- The view-world window (TViewWorldWindow's constructor, handler, radar drag, level buttons; advManager::viewWorld);
  checkAdvCheatCode; the quick views; the immersion mouse effect.

## Tests (GOG only; `tests/difftest/advmap_stand.*`, `diff_advmap.cpp`, `diff_advmap_control.cpp`)

The stand runs on the newMap stand (`nmtest::MapRun`: the test maps after newMap on both sides): the image's
advManager stand-in gets the DEFs (loaded by both sides in advManager::open's order), the view fields and a fake
adventure window (the radar widget at 630, 26, 144 x 144); g_windowManager is a stand-in whose screen bitmap is a
memory buffer; pollSound, the Windows pump, the chat line, the bottom view do nothing; heroWindowManager::updateScreen
records its rectangle; timeGetTime is the UI stand's test clock.

- `Diff_AdvMapDraw`: completeDraw and updateRadar at random origins (beyond the map's edges too), scroll offsets,
  animation ticks, routes, current heroes (the cursor's sequences), local players, vision bits, the puzzle and
  all-cells modes, the view-world scales and the View Air / Earth reveals, computer turns (the logo); the screens, the
  update rectangles and the view fields.
- `Diff_AdvMapControl`: showRoute, hideRoute, screenScroll, checkScreenScroll, redrawAdvScreen and setInitialMapOrigin; the pathfinder
  calls of the image are trapped (seedTo does nothing, buildPath returns the case's result over a stand-in search
  holding the case's directions, getTerrainCost is a cost function of the case), and so are the mouse,
  demobilizeCurrHero, the broadcasts and the window's widgets; compared: the route array and flag, the hero's
  destination, the calls, the origin, the scroll speed and time, the pointer, the screens, the update rectangles, the
  animation tick.
- `Diff_AdvMapHover`: setRolloverText of the image on every cell (a third of them in the sampled run) against the
  port's text, with random local players, current heroes, watch players, view cells and visit state on both sides;
  the text tables are checked against the image's first.
- `Diff_AdvMapPointer`: processHover / processWaitingHover at random pointer positions over the map, the frame and
  outside; the image's search is a stand-in holding the hovered cell's record (visited, cost), seedTo, the mouse and
  the window's hover are trapped; compared: the pointers, the click command, the hover cell, the seeds, clearPath, the
  window hover, the rollover text.
- `Diff_AdvChat`: random operation sequences on the image's chat manager and ours (a trial on a copy skips what the
  original does not define, so the image's memory stays sound); the records byte for byte, the fields, the widget
  text, the samples, the clock reads.
- `Diff_AdvWindow` (screens' stand): TAdventureMapWindow of both sides over random games, then random operations
  (locators, knobs, buttons, hovers, right clicks, keys into the chat edit, the bottom views with every override and
  their animations); the screens, update rectangles, pointers, quick views, popups, fields, bottom view state.
- `Diff_AdvViewWorld`: init and vwCompleteDraw on the test maps at the scales 7, 11 and 16 with the reveals.
- `Diff_MouseManager`: the mouse manager over stand-in DirectDraw surfaces and trapped USER32 calls; the surfaces'
  pixels, the blits and calls in order, the fields and statics.
