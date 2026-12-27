#pragma once
// The adventure map view: advManager's drawing of the map window (homm3-decomp advmgr.cpp and cursor.cpp; GOG
// addresses). The per-cell passes of completeDraw 0x40f3f0 are drawGround 0x412900 (terrain and the border tiles),
// drawRiver 0x411b80, drawRoad 0x411d60, drawUnderlay 0x412470 (flat objects), drawAdvObjShadow 0x411590,
// drawArrowShadow 0x411f50, drawAdvObj 0x410c00 (the objects by layer, the flags, heroes and boats), drawArrow
// 0x4120b0 and drawShroud 0x412220 (the fog of war with getCloudLookup 0x40f8c0); the heroes and boats are drawn by
// scanForHeroOrBoat 0x40fb30, drawHeroPart 0x40fe30 / drawHeroPartShadow 0x4102c0, drawBoatPart 0x410760 /
// drawBoatPartShadow 0x4109b0; the moving hero by drawCursor 0x47f860, drawCursorShadow 0x47fb40 and drawCursorAlpha
// 0x47fc80; the flags' owners by hasFlag 0x40fca0 and getFlaggedObjectOwner 0x40fd20; the frame's corners by
// drawAdventureMapGems 0x40f2f0; the animation tick by updateScreen 0x40f270.
//
// The view's fields are advManager's (AdvMapView, the offsets in the comments); the map, the heroes, boats, towns,
// mines, garrisons and dwellings are the game's (map::NewMapGame); the globals are AdvMapWorld's. Everything a pass
// draws goes to the window manager's screen bitmap (AdvMapWorld::screen) through the ported DEF decoders.
//
// Where the original reads past an array or crashes (a template without its DEF, a frame index past a sequence, a
// zero frame count, a palette index past 256, a hero or boat id past the lists), the port draws nothing there and
// counts it in AdvMapView::undefined: a caller that needs the original's pixels refuses such a frame.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/av/poll_sound.h"
#include "h3/map/newmap.h"
#include "h3/res/def.h"
#include "h3/res/loader.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/layout.h"

namespace h3::ui {
class HdPictures;
}

namespace h3::ui::advmap {

constexpr int kTerrainCount = 10;
constexpr int kHeroClassCount = 18;
constexpr int kPlayerCount = 8;

// The DEFs advManager::open loads (names in the exe's tables; advmap_res.cpp).
struct AdvMapSprites {
    std::array<const res::Def*, kTerrainCount> ground{};  // +0x60: dirttl ... rocktl
    std::array<const res::Def*, 5> river{};               // +0x88: [1..4] clrrvr, icyrvr, mudrvr, lavrvr
    std::array<const res::Def*, 4> road{};                // +0x9c: [1..3] dirtrd, gravrd, cobbrd
    const res::Def* border = nullptr;                     // +0xac: edg.def
    const res::Def* arrow = nullptr;                      // +0xb0: adag.def
    std::array<const res::Def*, 4> gems{};                // +0xb4: agemul, agemur, agemll, agemlr
    const res::Def* star = nullptr;                       // +0xc4: tshrc.def (the shroud)
    const res::Def* radar = nullptr;                      // +0xc8: radar.def (the mini-map's view rectangle)
    const res::Def* cloud = nullptr;                      // +0xcc: tshre.def (the shroud's edges)
    const res::Def* movingObject = nullptr;               // +0xe0: avwattak.def
    std::array<const res::Def*, kHeroClassCount> heroes{};  // +0x10c: ah00_ ... ah17_
    std::array<const res::Def*, 3> boats{};               // +0x154: ab01_ ... ab03_
    std::array<const res::Def*, 3> froth{};               // +0x160: abm01_ ... abm03_
    std::array<const res::Def*, kPlayerCount> flags{};    // +0x16c: af00 ... af07
    std::array<std::array<const res::Def*, kPlayerCount>, 3> boatFlags{};  // +0x18c: abf01l ... (boat type, player)
    // m_cachedGraphics: the 38 resources of g_advCachedGraphicNames GOG 0x65f4c4 (diboxbck.pcx ... HALLFORT.def), kept
    // in the cache while the adventure screen is open. Nothing draws through these references; holding them matters
    // because the cache shares DEF frames by their frame names: a DEF loaded later takes the cached one's pixels for a
    // frame of the same name (imrl42.def gets imrlb.def's, ilck42.def ilckb.def's) under its own palette.
    std::vector<res::ResourceItem*> cachedGraphics;
};

// The DEF names of advManager::open 0x406fd0's loads in its order (the exe's tables 0x65f55c..0x65f67c and its
// literals), each with the slot it fills; LoadAdvMapSprites loads them all through ResourceManager::GetSprite
// (LoadDef), ReleaseAdvMapSprites releases them (advManager::close). false: a DEF that did not load (the rest are
// still loaded).
struct AdvMapSpriteName {
    const char* name;
    const res::Def** slot;
};
std::vector<AdvMapSpriteName> AdvMapSpriteNames(AdvMapSprites& s);
// progress: open's incProgressBar(1) calls between them, nine segments of the loading bar.
bool LoadAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s, const std::function<void()>& progress = {});
// pollSound GOG 0x4ed490's colour-cycling arm (g_timers[7], h3::av::PollSound): the tileset it names - the water
// (ground 8) and lava (7) tilesets and the clear, mud and lava rivers (river 1, 3, 4) - or null when it is not loaded
// (g_advManager +0x80, +0x7c, +0x8c, +0x94, +0x98). CycleAdvMapSprite steps one range of it one up
// (CSprite::ColorCycle GOG 0x47bcd0 with -1). The DEFs are the cache's: their palettes change for every user, as in the
// original.
const res::Def* AdvMapCycleSprite(const AdvMapSprites& s, av::CycleSprite which);
void CycleAdvMapSprite(const AdvMapSprites& s, av::CycleSprite which, int32_t first, int32_t last);
void ReleaseAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s);
// advManager::close GOG 0x4077e0's sprites: with g_adventureGraphicsPreserveMode 0x699548 at most 0 the radar, the
// shroud's edges, the heroes, the moving object, the boats, their froth and flags and the players' flags; always the
// rivers, roads, border, arrows, gems and grounds. The star tileset (tshrc.def) is never released by the original (it
// stays cached). Not ported (sound only or the host's): clearBottomView, switchAmbientMusic(-1) / stopAllSamples, the
// looped and walk samples' dispose (h3/adv/env_sounds.h keeps the cache's state), the window's removal, the route array,
// m_status 0, the network handler.
void CloseAdvMapSprites(res::ResourceContext& ctx, AdvMapSprites& s, int32_t preserveMode);

// type_point: x:10, y:10 (from bit 16) and z:4 (from bit 26), all signed.
struct Point {
    int16_t x = 0, y = 0, z = 0;
    static Point Make(int x, int y, int z);  // the bitfield truncation
};

// advManager's view fields.
struct AdvMapView;
// advManager::advManager GOG 0x406df0 (the view's part, Diff_AdvManagerCtor): no radar origin, scrolling, animation,
// cursor or route; the command -1; no moving object (index and sequence -1); every sprite slot empty (the rivers'
// and roads' entry 0 and the moving object's sprite +0xe0 are not touched: open loads the latter; AdvMapSprites keeps them
// empty); g_completeDrawEnabled 1 (completeDrawEnabled). The
// game's map (m_fullMap) is the world's; the sample slots are h3/adv/env_sounds.h's (none loaded).
void ConstructAdvMapView(struct AdvMapView& v, AdvMapSprites& s, int32_t& completeDrawEnabled);

struct AdvMapView {
    int32_t showRoute = 0;                 // +0x4c: both arrow passes
    uint16_t* routeArray = nullptr;        // +0x48: the arrow frame + 1 of each cell ((z·H + y)·W + x), 0 none
    size_t routeCount = 0;                 // (not the original's) the cells of routeArray
    Point radarOrigin;                     // +0xe4: the view's top left cell
    int32_t scrollX = 0, scrollY = 0;      // +0xf4, +0xf8: the pixel offset of the cells (scrolling)
    int32_t animCtr = 0;                   // +0x100: the animation tick
    uint8_t animCtrPaused = 0;             // +0x104
    uint8_t debugShowFps = 0;              // +0x3c
    uint8_t drawCursor = 0;                // +0x1ec: the moving hero is drawn as the cursor
    int32_t cursorSequence = 0;            // +0x1fc
    int32_t cursorFrameCount = 0;          // +0x200
    int32_t cursorDrawn = 0;               // +0x208: cleared by completeDraw
    int32_t movingObjectIndex = -1;        // +0x218: the object drawn with avwattak.def
    int32_t movingObjectSequence = 0;      // +0x21c
    int32_t movingObjectFrame = 0;         // +0x220
    int32_t heroLogoShowing = 0;           // +0x38c: the computer's turn logo covers the radar
    uint8_t heroMoving = 0;                // +0x390
    // The pointer over the map (processHover).
    uint8_t debugViewAll = 0;              // +0x3d: the towns of every player can be selected
    int32_t advCommand = -1;               // +0x40: what a click does (1 move, 2/4 the hero, 3/5 the town, 8 shipyard)
    Point lastMapHover;                    // +0xe8: the map cell under the pointer
    int32_t lastHoverX = 0, lastHoverY = 0;  // +0xec, +0xf0: its view cell
    int32_t cursorType = 0;                // +0x1f0: 34 a hero walks, 8 a hero sails
    // Not the original's: the frames the original draws from outside the arrays (see the file comment).
    int32_t undefined = 0;
};

// What the drawing reads besides the view.
struct AdvMapWorld {
    map::NewMapGame* game = nullptr;
    const AdvMapSprites* sprites = nullptr;
    Bitmap16* screen = nullptr;              // g_windowManager->m_screenBitmap
    const res::Pcx8* eventPicture = nullptr;  // SoD_SP's FMEvent.pcx (null: the hidden events are not shown)
    // The view's size, centre and clipping: the screen's layout, or the original's where the view is drawn on the
    // centred 800x600 canvas (View World); docs/hires-layout.md.
    ScreenLayout layout;
    res::BlendMasks blend;
    const res::Palette16* systemPalette = nullptr;  // g_systemPalette: [64 + owner] is a player's colour
    const uint8_t* cloudType = nullptr;      // g_cloudType 0x65f694: 256 shroud edge frames (+100: mirrored)
    int32_t mapWidth = 0, mapHeight = 0;     // g_mapWidth / g_mapHeight
    std::function<bool()> hidden;  // not the original's: nobody sees the view now, only what a draw leaves behind is done
    bool wholeMap = false;  // not the original's: drawn as if every cell were seen (a watched recording)
    uint8_t visibilityBit = 0;               // g_mapVisibilityBit 0x69ccbc: the local team's bits
    int32_t currentHero = -1;                // g_currentPlayer->m_currHeroId (game::getCurrHeroId)
    int32_t localPlayer = 0;                 // game::getLocalPlayerGamePos
    int32_t completeDrawEnabled = 1;         // g_completeDrawEnabled 0x6989c0
    int32_t completeDrawAllCells = 0;        // g_completeDrawAllCells 0x699538: everything, no shroud
    int32_t drawingPuzzle = 0;               // g_drawingPuzzle 0x6989f4: the puzzle map's terrain only
    int32_t specialHideCursor = 0;           // g_specialHideCursor 0x6983f8
    int32_t remoteOn = 0;                    // g_remoteOn 0x69954c
    // The radar (updateRadar).
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
    } radarRect;                             // m_advWindow->m_radarWidget's position and size
    int32_t localHero = -1;                  // game::getLocalPlayer()->m_currHeroId
    int32_t currentPlayer = 0;               // the index of g_currentPlayer's record
    bool currentPlayerHuman = true;          // g_currentPlayer->isHuman()
    bool currentPlayerLocalHuman = true;     // g_currentPlayer->isLocalHuman()
    bool goSolo = false;                     // g_goSolo 0x691209
    int32_t inViewWorld = 0;                 // g_inViewWorld 0x6aac3c
    float viewWorldScale = 11.84f;           // g_viewWorldScaleFloat 0x68c6b8: 16, 11.84 or 7.68 pixels a cell
    // HD's pictures of a large screen (Ui::hd): with radar_h / radar_v the radar's view frame is HD's (HdRadarFrame).
    const HdPictures* hd = nullptr;
    res::ResourceContext* res = nullptr;     // showHeroesLogo's aishield.pcx
    std::function<void(int x, int y, int w, int h)> updateScreen;  // heroWindowManager::updateScreen GOG 0x602bd0
    const uint8_t* messageBypass = nullptr;  // g_completeDrawMessageBypass 0x696a04 (null: 0)
    // The outside world: the sound poll; with g_remoteOn, whether the session's handler is in a popup
    // (g_dPlay && g_dPlay->getNetMsgHandler() && ->isInPopup(); each caller adds its own terms); completeDraw's
    // tail - the chat line (g_chatMan.updateWidget, drawChatText), the bottom view (updBottomView(0, 1, 1)) and the
    // FPS line of debugShowFps.
    std::function<void()> pollSound;
    std::function<bool()> netPopupBlocks;
    // CChatManager::updateWidget GOG 0x553d00 (the chat widget, 1, 20), then TAdventureMapWindow::drawChatText GOG
    // 0x403f20.
    std::function<void()> drawChat;
    std::function<void()> updateBottomView;
    std::function<void()> showFps;
};

// The per-cell passes: (srcX, srcY, z) the map cell, (destX, destY) the cell of the view, -1..19 x -1..17
// (-1..layout.viewW x -1..layout.viewH).
void DrawGround(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawRiver(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawRoad(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawUnderlay(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawArrowShadow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawAdvObj(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawArrow(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);
void DrawShroud(AdvMapView& v, const AdvMapWorld& w, int srcX, int srcY, int z, int destX, int destY);

// getCloudLookup: the shroud edge frame of an unseen cell from its eight neighbours' visibility (the map's edges
// count as unseen).
int CloudLookup(const AdvMapWorld& w, int srcX, int srcY, int z);

// The moving hero (the current hero while it is the cursor): its two rows of three cells at the view's centre.
void DrawCursor(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY);
void DrawCursorShadow(AdvMapView& v, const AdvMapWorld& w, int cellX, int cellY);
void DrawCursorAlpha(AdvMapView& v, const AdvMapWorld& w);

// hasFlag: dwellings (17, 20), garrisons (33), lighthouses (42), mines (53), random towns (77), shipyards (87), towns
// (98).
bool HasFlag(int objType);

void DrawAdventureMapGems(const AdvMapWorld& w);
// HD.UI.MapGrid's grid (HD_SOD 0x01037ce0): drawn only while mod::HdDrawMapGrid() is set; dx / dy: HD's view growth
// past 800x600 (0 here).
void DrawMapGrid(Bitmap16& screen, int dx, int dy);
// HD's frame of the cells Dimension Door reaches on a screen larger than 800x600 (mod::HdDimDoorRect()), drawn after
// completeDraw(..., forceDraw, ...) whether it drew or not; then ShowRect cleared as HD does.
void DrawDimDoorRect(const AdvMapWorld& w, bool forceDraw);

// completeDraw(startX, startY, z, forceDraw, updateBottomView): the passes over the view's 21 x 19 cells from
// (startX - 1, startY - 1). Nothing without forceDraw while drawing is disabled (and no network game).
void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, int startX, int startY, int z, bool forceDraw,
                  bool updateBottomView);
// completeDraw(forceDraw): from the radar origin, with the bottom view.
void CompleteDraw(AdvMapView& v, const AdvMapWorld& w, bool forceDraw);
// advManager::puzzleDraw (inlined in viewPuzzle GOG 0x41a92e..0x41a9b6): completeDraw(startX, startY, z, 0, 0) with
// g_drawingPuzzle set (the terrain and the puzzle's objects only), then the arrow tileset's frame 0 (the grail's mark)
// by CSprite::DrawTile GOG 0x47bf50 at ((ultX - startX) * 32 + (32 - width) / 2, (ultY - startY) * 32 + (32 - height) / 2).
// On HD's larger view the start moves by that view's centre and the whole view is drawn (HD's patches of the origin,
// 0x4ce744 and 0x4ce762).
void PuzzleDraw(AdvMapView& v, AdvMapWorld& w, int startX, int startY, int z, int ultX, int ultY);

// game::showHeroesLogo 0x4ca780: once (heroLogoShowing), aishield.pcx over the radar and that rectangle to the screen
// (nothing while a network popup is up).
void ShowHeroesLogo(AdvMapView& v, const AdvMapWorld& w);
// SoD_SP's AIMinimap in single player: the computer's turn leaves the radar drawn (ShowHeroesLogo, UpdateRadar).
bool RadarInComputerTurn();

// advManager::updateRadar GOG 0x412c40 (origin, updateFlag, partialUpdate, viewMines, viewHeroes, viewTowns; Diff_AdvMap's
// updateRadar cases against the image): the mini-map - every seen cell
// in its terrain's colour 8 (an impassable decoration: colour 9; the current hero, a hero, an owned town, mine,
// lighthouse, dwelling, garrison or shipyard: the owner's colour), unseen black, scaled to the 144-pixel square (small
// maps 4 pixels a cell, medium 2, large 4/3, extra large 1) - then radar.def's view rectangle at the origin.
// viewMines / viewHeroes / viewTowns reveal those objects (the View Earth / Air spells). Nothing for a computer turn
// (the logo covers it). partialUpdate is not read.
void UpdateRadar(AdvMapView& v, const AdvMapWorld& w, Point origin, bool updateFlag, bool partialUpdate, bool viewMines,
                 bool viewHeroes, bool viewTowns);
// advManager::updateRadar GOG 0x413790 (updateFlag, partialUpdate, viewMines, viewHeroes, viewTowns): the same at the
// radar origin (m_radarOrigin).
void UpdateRadar(AdvMapView& v, const AdvMapWorld& w, bool updateFlag, bool partialUpdate, bool viewMines,
                 bool viewHeroes, bool viewTowns);

// HD.SoD's view frame on the radar (updateRadar's HiHook 0x412ba0 -> HD_SOD 0x01016790, its tail 0x0101790c /
// 0x01018bf4): a dashed rectangle as large as the view really is, (W - 192) x (H - 40) pixels of the screen in cells
// of 32 (View World: of its scale, truncated), times 144 / the map's size, rounded; none when both sides reach 0x120.
// The rectangle is built (HD_SOD 0x0100c2c0) at the full size and then cut by the radar's right and lower edges and
// by an origin off the map's left or upper edge; in View World it is built at the cut size, so it stays closed.
struct HdRadarFrame {
    bool shown = false;
    int frameW = 0, frameH = 0;  // the rectangle built
    int srcX = 0, srcY = 0;      // the part of it drawn
    int w = 0, h = 0;
    int x = 0, y = 0;            // where, on the screen
};
HdRadarFrame HdRadarFrameAt(int screenW, int screenH, int mapW, int mapH, int originX, int originY, bool inViewWorld,
                            float viewWorldScale, int rectX, int rectY);

// ---- The view-world screen (homm3-decomp viewwrld.cpp; GOG addresses) ----
// The passes vwDrawGround 0x5fa1e0, vwDrawRiver 0x5f9220, vwDrawRoad 0x5f95b0, vwDrawUnderlay 0x5f9ed0,
// vwDrawAdvObjShadow 0x5f8be0, vwDrawAdvObj 0x5f82e0 (with vwDrawHeroPart 0x5f7500, vwDrawBoatPart 0x5f7d00,
// vwDrawHeroPartShadow 0x5f7900, vwDrawBoatPartShadow 0x5f7ef0), vwDrawShroud 0x5f9940 and vwDrawSymbols 0x5f80e0 (with
// vwDrawSprite 0x5f73b0) each draw a cell at 32 x 32 into a 64 x 64 scratch bitmap and copy it scaled to scale x scale
// pixels onto the screen (vwScaleToScreenBuffer, inlined, and vwClipScaleToScreenBuffer 0x5f9d90; colour 0 is
// transparent); vwCompleteDraw 0x5fc4c0 runs them over the view. TViewWorldWindow::init 0x5fc240 lays the view out.
struct ViewWorldState {  // viewwrld.obj's globals
    int32_t scale = 11;                // g_viewWorldScale 0x68c6bc: 7, 11 or 16 pixels a cell
    float scaleFloat = 11.84f;         // g_viewWorldScaleFloat 0x68c6b8
    bool viewMines = false;            // 0x6aab68
    bool terrains = false;             // g_vwTerrains 0x6aab78: everything drawn, no shroud
    bool viewResources = false;        // 0x6aab79
    bool viewArtifacts = false;        // 0x6aac08
    bool viewTowns = false;            // 0x6aac14
    bool viewHeroes = false;           // 0x6aac30
    int32_t halfHeight = 0;            // 0x6aab7c
    int32_t halfWidth = 0;             // 0x6aab80
    std::array<int32_t, 32> scaleLine{};  // g_scaleLine 0x6aab84
    int32_t centerOffsetW = 0;         // 0x6aac18
    int32_t centerOffsetH = 0;         // 0x6aac1c
    const res::Def* icons = nullptr;   // g_csVwIcons 0x6aac20: VWsymbol.def
    Bitmap16* memoryBuffer = nullptr;  // g_memoryBuffer 0x6aac28: 64 x 64
    // akAdvObjectTypeTraits' decoration flags (by object type).
    const std::vector<uint8_t>* decorations = nullptr;
};

// advManager::viewWorld's reveal switch: the View Earth spell (whatToDraw 3) shows resources, mines from advanced
// and everything from expert; View Air (5) artifacts, heroes from advanced and towns from expert; anything else (the
// adventure options' 0) nothing. level: 0 none .. 3 expert.
void ViewWorldReveal(ViewWorldState& s, int whatToDraw, int level);

// TViewWorldWindow::init's layout: the scale table, the viewable cells (608 / scale x 544 / scale, at most the map),
// the half extents, the origin around the centre (clamped; a map that fits keeps 0), the centring offsets.
struct ViewWorldLayout {
    int32_t viewableWidth = 0, viewableHeight = 0;
    Point origin;
};
void ViewWorldInit(ViewWorldState& s, const AdvMapWorld& w, Point center, ViewWorldLayout& out);

void VwDrawGround(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX, int destY);
void VwDrawRiver(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX, int destY);
void VwDrawRoad(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX, int destY);
void VwDrawUnderlay(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                    int destY);
void VwDrawAdvObjShadow(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z,
                        int destX, int destY);
void VwDrawAdvObj(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY);
void VwDrawShroud(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                  int destY);
void VwDrawSymbols(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int srcX, int srcY, int z, int destX,
                   int destY);
// vwCompleteDraw(startX, startY, z, drawwidth, drawheight): the frame's inside cleared black, the passes over
// (-1 .. drawwidth) x (-1 .. drawheight), the shroud only without g_vwTerrains, the gems.
void VwCompleteDraw(AdvMapView& v, const AdvMapWorld& w, const ViewWorldState& s, int startX, int startY, int z,
                    int drawwidth, int drawheight);

// updateScreen(allowIntermediateMouse, forceDraw): the view's rectangle to the screen, the animation tick once its
// timer has run out (the timer then moves on by at least 180 ms), the Windows message pump. timer: g_timers[0].
struct TickHost {
    std::function<uint32_t()> time;         // GameTime::get
    std::function<void()> processMessage;   // process1WindowsMessage GOG 0x4f7fb0
};
void UpdateScreen(AdvMapView& v, const AdvMapWorld& w, uint32_t& timer, const TickHost& host);

}  // namespace h3::ui::advmap
