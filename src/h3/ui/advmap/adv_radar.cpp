#include <algorithm>
#include <vector>

#include "h3/mod/options.h"
#include "h3/res/pixel.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/sprite.h"

namespace h3::ui::advmap {

namespace {

using content::ObjectType;

constexpr int kSmall = 36, kMedium = 72, kLarge = 108, kExtraLarge = 144;

// The impassable decorations drawn in the terrain's colour 9.
bool DarkDecoration(int32_t type) {
    switch (type) {
    case Raw(ObjectType::Cactus): case Raw(ObjectType::Crater): case Raw(ObjectType::DeadVegetation):
    case Raw(ObjectType::FrozenLake): case Raw(ObjectType::Hill): case Raw(ObjectType::Lake):
    case Raw(ObjectType::LavaLake): case Raw(ObjectType::Mandrake): case Raw(ObjectType::Mound):
    case Raw(ObjectType::Mountain): case Raw(ObjectType::OakTrees): case Raw(ObjectType::PineTrees):
    case Raw(ObjectType::SandDune): case Raw(ObjectType::SandPit): case Raw(ObjectType::Stalagmite):
    case Raw(ObjectType::Stump): case Raw(ObjectType::TarPit): case Raw(ObjectType::Trees):
    case Raw(ObjectType::Volcano): case Raw(ObjectType::WillowTrees): case Raw(ObjectType::YuccaTrees):
        return true;
    default:
        return false;
    }
}

// The ones HD's handler adds (its table at HD_SOD 0x01018fe8).
bool HdDarkDecoration(int32_t type) {
    switch (type) {
    case Raw(ObjectType::Rock): case Raw(ObjectType::Reef): case Raw(ObjectType::Rock2): case Raw(ObjectType::Reef2):
        return true;
    default:
        return DarkDecoration(type);
    }
}

// The owner's colour of an owned object's cell (its trigger's object), as the radar's switch arms read it.
bool OwnedColor(AdvMapView& v, const AdvMapWorld& w, const map::MapCell& cell, int32_t type, res::PaletteColor& colour,
                bool& owned) {
    if ((cell.flags & kCellPassable) && !(cell.flags & kCellTrigger)) return true;
    const map::MapCell* trigger = TriggerCell(w, cell);
    if (!trigger) return true;
    uint32_t extra = 0;
    if (!CellMapExtraInfo(w, *trigger, extra)) return ++v.undefined, false;
    const map::MapObjects& o = w.game->map.map.objects;
    const int32_t i = int32_t(extra);
    int owner = -1;
    switch (type) {
    case kObjectTown:
        if (i < 0 || size_t(i) >= w.game->towns.size()) return ++v.undefined, false;
        owner = w.game->towns[size_t(i)].owner;
        break;
    case kObjectLighthouse:
    case kObjectMine:
        if (i < 0 || size_t(i) >= o.mines.size()) return ++v.undefined, false;
        owner = int8_t(o.mines[size_t(i)].owner);
        break;
    case kObjectGenerator1:
    case kObjectGenerator4:
        if (i < 0 || size_t(i) >= o.dwellings.size()) return ++v.undefined, false;
        owner = int8_t(o.dwellings[size_t(i)].owner);
        break;
    case kObjectGarrison:
        if (i < 0 || size_t(i) >= o.garrisons.size()) return ++v.undefined, false;
        owner = int8_t(o.garrisons[size_t(i)].owner);
        break;
    case kObjectShipyard:
        owner = int8_t(uint8_t(extra));  // the shipyard's packed owner byte
        break;
    }
    if (64 + owner < 0 || 64 + owner >= 256) return ++v.undefined, false;
    colour = w.systemPalette->At(size_t(64 + owner));
    owned = true;
    return true;
}

// The radar's cells as HD's handler holds them: a 565 colour a cell, and the owned places of a map larger than the radar.
struct HdRadarCells {
    struct Mark {
        int x, y;
        uint16_t colour;
    };
    int w = 0, h = 0;
    std::vector<uint16_t> cells;
    std::vector<Mark> marks;
    uint16_t At(int x, int y) const { return cells[size_t(y) * size_t(w) + size_t(x)]; }
};

// HD_SOD 0x010d6380: the nearest cell (a map up to the radar's size).
template <class P>
void HdRadarNearest(const HdRadarCells& c, Bitmap16& screen, const AdvMapWorld::Rect& to) {
    for (int y = 0; y < to.h; ++y) {
        P* out = screen.Row<P>(to.x, to.y + y);
        for (int x = 0; x < to.w; ++x) out[x] = res::FromColor565<P>(c.At(x * c.w / to.w, y * c.h / to.h));
    }
}

// HD_SOD 0x010d5a30: the four cells up and to the left of the point, mixed (a larger map). Its two depths differ: past the
// map's edge the 16-bit one repeats the edge, the 32-bit one takes black, and the 32-bit one swaps the shares of the left
// and the upper cell.
template <class P>
void HdRadarSmooth(const HdRadarCells& c, Bitmap16& screen, const AdvMapWorld::Rect& to) {
    constexpr bool kDeep = res::kDeepPixel<P>;
    auto cell = [&](int x, int y) {
        if constexpr (kDeep)
            if (x < 0 || y < 0) return uint32_t(0);
        return res::Widen565(c.At(std::max(x, 0), std::max(y, 0)));
    };
    for (int y = 0; y < to.h; ++y) {
        P* out = screen.Row<P>(to.x, to.y + y);
        const float sourceY = float(double(y * c.h) / to.h);
        const int cy = int(sourceY);
        const float fy = float(double(sourceY) - cy);
        for (int x = 0; x < to.w; ++x) {
            const float sourceX = float(double(x * c.w) / to.w);
            const int cx = int(sourceX);
            const float fx = float(double(sourceX) - cx);
            const float here = float(double(fx) * fy), upperLeft = float((1.0 - fx) * (1.0 - fy));
            float left = float((1.0 - fx) * fy), upper = float(double(fx) * (1.0 - fy));
            if constexpr (kDeep) std::swap(left, upper);
            const uint32_t from[4] = {cell(cx, cy), cell(cx - 1, cy), cell(cx, cy - 1), cell(cx - 1, cy - 1)};
            const float share[4] = {here, left, upper, upperLeft};
            uint32_t mixed = res::kOpaque;
            for (int shift = 0; shift <= res::kDeepRedShift; shift += res::kDeepGreenShift) {
                double sum = 0;
                for (int k = 0; k < 4; ++k) sum += double((from[k] >> shift) & 0xff) * share[k];
                mixed |= uint32_t(uint8_t(int(sum))) << shift;
            }
            if constexpr (kDeep) out[x] = mixed;
            else out[x] = res::Narrow565(mixed);
        }
    }
}

template <class P>
void HdRadarDraw(const HdRadarCells& c, Bitmap16& screen, const AdvMapWorld::Rect& to) {
    if (c.w <= to.w) return HdRadarNearest<P>(c, screen, to);
    HdRadarSmooth<P>(c, screen, to);
    for (const HdRadarCells::Mark& m : c.marks)
        screen.Row<P>(to.x, to.y + m.y * to.h / c.h)[m.x * to.w / c.w] = res::FromColor565<P>(m.colour);
}

}  // namespace

// SoD_SP's AIMinimap (its handlers 0x10017770, 0x100177e0): in single player a computer's turn neither covers the radar
// nor stops its drawing.
bool RadarInComputerTurn() {
    return mod::SodSp(&mod::Options::SodSp::aiMinimap) && !mod::Multiplayer();
}

void ShowHeroesLogo(AdvMapView& v, const AdvMapWorld& w) {
    if (RadarInComputerTurn()) return mod::NoteChange("aiMinimap");
    // game::showHeroesLogo: the plain popup test (no bypass or view-world term).
    if (w.remoteOn && w.netPopupBlocks && w.netPopupBlocks()) return;
    if (v.heroLogoShowing) return;
    v.heroLogoShowing = 1;
    res::Pcx8Resource* logo = w.res ? res::LoadPcx8(*w.res, "aishield.pcx") : nullptr;
    if (!logo) return void(++v.undefined);
    const int x = w.radarRect.x, y = w.radarRect.y, cw = w.radarRect.w, ch = w.radarRect.h;
    DrawPcx8(logo->pcx, 0, 0, cw, ch, *w.screen, x, y, false);
    if (w.updateScreen) w.updateScreen(x, y, cw, ch);  // heroWindowManager::updateScreen GOG 0x602bd0 (the host's)
    w.res->cache->Release(logo);
}

// advManager::updateRadar GOG 0x412c40 (adv_view.h).
void UpdateRadar(AdvMapView& v, const AdvMapWorld& w, Point origin, bool updateFlag, bool, bool viewMines,
                 bool viewHeroes, bool viewTowns) {
    // Inlined here: playerData::isHuman GOG 0x4bada0 (the world's currentPlayerHuman).
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (the world's currentPlayerLocalHuman).
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (the world's localPlayer / localHero).
    // Inlined here: getMapExtra GOG 0x4f79b0 (MapExtra) and NewmapCell::getMapObject GOG 0x4fcbd0 (CellMapObject).
    // Inlined here: NewmapCell::getMapExtraInfo GOG 0x4fcc30 (CellMapExtraInfo, in OwnedColor).
    // host: netPopupBlocks - CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (its isInPopup; with g_completeDrawMessageBypass
    // and g_inViewWorld as the other terms).
    // The world's heroWindowManager::updateScreen GOG 0x602bd0 (updateScreen); CSprite::DrawInterface GOG 0x47bf00 is
    // SpriteDrawInterface.
    const int rectX = w.radarRect.x, rectY = w.radarRect.y, rectWidth = w.radarRect.w, rectHeight = w.radarRect.h;
    // HD's handler (HD_SOD 0x01016790) shows the radar's place even when it draws nothing (its tail 0x01017c60).
    const bool hdHandler = w.hd && w.hd->HasRadarFrame();
    auto notDrawn = [&] {
        if (hdHandler && updateFlag && w.updateScreen) w.updateScreen(rectX, rectY, rectWidth, rectHeight);
    };
    if (w.remoteOn && !w.currentPlayerLocalHuman && w.netPopupBlocks && w.netPopupBlocks() &&
        !(w.messageBypass && *w.messageBypass) && !w.inViewWorld)
        return notDrawn();
    const int lastColumn = w.mapWidth - 1, lastRow = w.mapHeight - 1;
    const bool human = w.currentPlayerHuman || RadarInComputerTurn();
    if (!human && v.heroLogoShowing == 0 && (!w.remoteOn || w.goSolo)) ShowHeroesLogo(v, w);
    if (!w.remoteOn && !human && !w.goSolo) return notDrawn();
    // SoD_SP's hook does not reach this test (HD_SOD 0x01016d90): a logo already up stays when the option is switched on
    // in a computer's turn.
    if (v.heroLogoShowing && !w.currentPlayerHuman) return notDrawn();
    v.heroLogoShowing = 0;

    int heroX = -1, heroY = -1;
    const game::HeroState* hero = HeroById(w, w.localHero);
    if (hero && hero->z == origin.z) {
        heroX = hero->x;
        heroY = hero->y;
    }

    Bitmap16& screen = *w.screen;
    const int pixelBytes = screen.PixelBytes();
    // The original steps 0x320 pixels to the block's next row; the surface may be wider.
    const int rowStep = screen.Pitch() / pixelBytes;
    const size_t pixels = size_t(rowStep) * size_t(screen.Height());
    int blockPhase = 0, rowPhase = 0;
    // The row pointer as a byte offset from the screen's map (the original advances it by the live pitch).
    int64_t row = int64_t(rectY) * screen.Pitch() + int64_t(rectX) * pixelBytes;
    const int pitch = screen.Pitch();
    HdRadarCells hdCells;
    hdCells.w = w.mapWidth, hdCells.h = w.mapHeight;
    if (hdHandler) hdCells.cells.reserve(size_t(w.mapWidth) * size_t(w.mapHeight));
    auto put = [&](int64_t at, const res::PaletteColor& c) {  // at: a pixel index from the screen's map
        if (at < 0 || size_t(at) >= pixels) return void(++v.undefined);
        screen.WithPixels([&](auto type) { screen.Row<decltype(type)>(0, 0)[at] = c.As<decltype(type)>(); });
    };
    const uint8_t vis = w.visibilityBit;
    for (int y = 0; y <= lastRow; ++y) {
        int64_t dest = row / pixelBytes;  // xOffset is 0: the radar always starts at column 0
        switch (w.mapHeight) {
        case kSmall:
            row += 4 * pitch;
            break;
        case kMedium:
            row += 2 * pitch;
            break;
        case kLarge:
            row += pitch;
            if (++rowPhase > 2) rowPhase = 0;
            if (rowPhase == 0) row += pitch;
            break;
        case kExtraLarge:
            row += pitch;
            break;
        }
        const int z = origin.z;
        for (int x = 0; x <= lastColumn; ++x) {
            const map::MapCell* cell = CellOf(w, x, y, z);
            if (!cell) return void(++v.undefined);
            bool revealed = !w.completeDrawAllCells && ((vis & MapExtra(v, w, x, y, z)) || w.wholeMap) && x >= 0 &&
                            y >= 0 && x < w.mapWidth && y < w.mapHeight;
            if (viewMines && cell->objectType == kObjectMine) revealed = true;
            if (viewHeroes && cell->objectType == kObjectHero) revealed = true;
            res::PaletteColor colour{0, res::kOpaque};
            bool owned = false;
            uint16_t ground16 = 0;
            if ((viewTowns && cell->objectType == kObjectTown) || revealed) {
                const int set = int8_t(cell->terrain);
                if (set < 0 || set >= kTerrainCount || !w.sprites->ground[size_t(set)]) return void(++v.undefined);
                const res::Def& ground = *w.sprites->ground[size_t(set)];
                colour = ground.pal16.At(8);
                ground16 = colour.color;
                if (x == heroX && y == heroY) {
                    const int owner = hdHandler ? w.localPlayer : hero->owner;
                    if (64 + owner < 0 || 64 + owner >= 256) return void(++v.undefined);
                    colour = w.systemPalette->At(size_t(64 + owner));
                    owned = true;
                } else if (cell->objectType == kObjectHero && (cell->flags & kCellTrigger)) {
                    const auto& owners = w.game->map.scenario.heroOwner;
                    if (cell->setup >= owners.size()) return void(++v.undefined);
                    // HD reads the owner from the hero's own record.
                    const game::HeroState* at = hdHandler ? HeroById(w, cell->setup) : nullptr;
                    if (hdHandler && !at) return void(++v.undefined);
                    const int owner = at ? at->owner : int8_t(owners[cell->setup]);
                    if (64 + owner < 0) return void(++v.undefined);
                    colour = w.systemPalette->At(size_t(64 + owner));
                    owned = true;
                } else {
                    int32_t type = 0;
                    if (!CellMapObject(w, *cell, type)) return void(++v.undefined);
                    if (hdHandler ? HdDarkDecoration(type) : DarkDecoration(type)) {
                        if (!(cell->flags & kCellPassable)) colour = ground.pal16.At(9);
                    } else if (type == kObjectTown || type == kObjectLighthouse || type == kObjectMine ||
                               type == kObjectGenerator1 || type == kObjectGenerator4 || type == kObjectGarrison ||
                               type == kObjectShipyard) {
                        if (!OwnedColor(v, w, *cell, type, colour, owned)) return;
                    }
                }
            }
            if (hdHandler) {
                const bool apart = owned && w.mapWidth > rectWidth;  // drawn over the mixed cells
                hdCells.cells.push_back(apart ? ground16 : colour.color);
                if (apart) hdCells.marks.push_back({x, y, colour.color});
                continue;
            }
            switch (w.mapHeight) {
            case kSmall:
                for (int r = 0; r < 4; ++r)
                    for (int k = 0; k < 4; ++k) put(dest + r * rowStep + k, colour);
                dest += 4;
                break;
            case kMedium:
                put(dest, colour);
                put(dest + 1, colour);
                put(dest + rowStep, colour);
                put(dest + rowStep + 1, colour);
                dest += 2;
                break;
            case kLarge:
                if (blockPhase) {
                    put(dest, colour);
                    if (!rowPhase) put(dest + rowStep, colour);
                    dest += 1;
                } else {
                    put(dest, colour);
                    put(dest + 1, colour);
                    if (!rowPhase) {
                        put(dest + rowStep, colour);
                        put(dest + rowStep + 1, colour);
                    }
                    dest += 2;
                }
                if (++blockPhase > 2) blockPhase = 0;
                break;
            case kExtraLarge:
                put(dest, colour);
                dest += 1;
                break;
            }
        }
    }

    if (hdHandler)
        screen.WithPixels([&](auto type) { HdRadarDraw<decltype(type)>(hdCells, screen, {rectX, rectY, rectWidth, rectHeight}); });

    int radarFrame = -1;
    bool suppressIcon = false;
    float scale = 1.0f;
    if (w.inViewWorld) {
        const float s = w.viewWorldScale;
        switch (w.mapHeight) {
        case kSmall:
            scale = 4.0f;
            if (s == 16.0f)
                radarFrame = 13;
            else
                suppressIcon = true;
            break;
        case kMedium:
            scale = 2.0f;
            if (s == 16.0f)
                radarFrame = 11;
            else if (s == 11.84f)
                radarFrame = 12;
            else if (s == 7.68f)
                suppressIcon = true;
            break;
        case kLarge:
            scale = 1.33f;
            if (s == 16.0f)
                radarFrame = 10;
            else if (s == 11.84f)
                radarFrame = 9;
            else if (s == 7.68f)
                radarFrame = 10;
            break;
        default:
            scale = 1.0f;
            if (s == 16.0f)
                radarFrame = 5;
            else if (s == 11.84f)
                radarFrame = 6;
            else if (s == 7.68f)
                radarFrame = 7;
            break;
        }
    } else {
        switch (w.mapHeight) {
        case kSmall:
            radarFrame = 4;
            scale = 4.0f;
            break;
        case kMedium:
            radarFrame = 3;
            scale = 2.0f;
            break;
        case kLarge:
            radarFrame = 2;
            scale = 1.33f;
            break;
        default:
            radarFrame = 1;
            scale = 1.0f;
            break;
        }
    }
    if (hdHandler) {
        // HD.SoD replaces the frame (and radar.def is not drawn).
        const HdRadarFrame f = HdRadarFrameAt(Layout().w, Layout().h, w.mapWidth, w.mapHeight, origin.x, origin.y,
                                              w.inViewWorld != 0, w.viewWorldScale, rectX, rectY);
        if (f.shown) w.hd->DrawRadarFrame(screen, f.frameW, f.frameH, f.srcX, f.srcY, f.w, f.h, f.x, f.y);
        mod::NoteChange("HD.SoD: the radar's view frame");
        if (updateFlag && w.updateScreen) w.updateScreen(rectX, rectY, rectWidth, rectHeight);
        return;
    }
    // The x87 products and their truncation (the float scale times the integer origin, then rectX added).
    const int srcX = origin.x < 0 ? int(-double(scale) * origin.x) : 0;
    const int srcY = origin.y < 0 ? int(-double(scale) * origin.y) : 0;
    const res::Def* icons = w.sprites->radar;
    if (!icons) return void(++v.undefined);
    const int iw = int(icons->width), ih = int(icons->height);
    int drawWidth = iw - srcX, drawHeight = ih - srcY;
    const int destX = origin.x < 0 ? rectX : int(rectX + double(origin.x) * double(scale));
    const int destY = origin.y < 0 ? rectY : int(rectY + double(origin.y) * double(scale));
    if (iw + destX > rectX + rectWidth) drawWidth += rectWidth - iw - destX + rectX;
    if (ih + destY > rectY + rectHeight) drawHeight += rectHeight - ih - destY + rectY;
    drawWidth = std::max(drawWidth, 0);
    drawHeight = std::max(drawHeight, 0);
    if (!suppressIcon) {
        if (!SpriteFrame(*icons, 0, radarFrame)) return void(++v.undefined);
        SpriteDrawInterface(*icons, w.blend, radarFrame, srcX, srcY, drawWidth, drawHeight, screen, destX, destY, false);
    }
    if (updateFlag && w.updateScreen) w.updateScreen(rectX, rectY, rectWidth, rectHeight);
}

// HD_SOD 0x0101790c..0x01017c5e (the 16-bit branch; the 32-bit one at 0x01018bf4 is the same).
HdRadarFrame HdRadarFrameAt(int screenW, int screenH, int mapW, int mapH, int originX, int originY, bool inViewWorld,
                            float viewWorldScale, int rectX, int rectY) {
    constexpr int kRadar = 0x90, kLimit = 0x120;  // the radar's side; the frame bitmap's (HD_SOD 0x0101dbd2)
    constexpr int kRightPanel = 0xc0, kBars = 0x28;
    HdRadarFrame f;
    if (mapW <= 0 || mapH <= 0) return f;
    // fld scale; call _ftol (0x010f3460, truncation); fidiv: the view in cells, stored as floats.
    const int cell = int(inViewWorld ? viewWorldScale : 32.0f);
    if (cell == 0) return f;
    const float cellsW = float(double(screenW - kRightPanel) / double(cell));
    const float cellsH = float(double(screenH - kBars) / double(cell));
    // fmul 144.0, fdivp by the map's size loaded as an unsigned qword, fadd 0.5, _ftol.
    int fw = int(double(cellsW) * 144.0 / double(uint32_t(mapW)) + 0.5);
    int fh = int(double(cellsH) * 144.0 / double(uint32_t(mapH)) + 0.5);
    if (fw >= kLimit && fh >= kLimit) return f;
    fw = std::min(fw, kLimit);
    fh = std::min(fh, kLimit);
    f.frameW = fw, f.frameH = fh;
    // The origin's cells to pixels, divided unsigned.
    int destX = 0, destY = 0;
    if (originX >= 0) {
        destX = int(uint32_t(originX * kRadar) / uint32_t(mapW));
    } else {
        f.srcX = int(uint32_t(-originX * kRadar) / uint32_t(mapW));
        fw -= f.srcX;
    }
    if (originY >= 0) {
        destY = int(uint32_t(originY * kRadar) / uint32_t(mapH));
    } else {
        f.srcY = int(uint32_t(-originY * kRadar) / uint32_t(mapH));
        fh -= f.srcY;
    }
    fw = std::min(fw, kRadar - destX);
    fh = std::min(fh, kRadar - destY);
    if (inViewWorld) {
        fw = std::min(fw, kRadar);
        fh = std::min(fh, kRadar);
        f.frameW = fw, f.frameH = fh;
    }
    f.w = fw, f.h = fh;
    f.x = destX + rectX, f.y = destY + rectY;
    f.shown = true;
    return f;
}

// advManager::updateRadar GOG 0x413790: at the radar origin.
void UpdateRadar(AdvMapView& v, const AdvMapWorld& w, bool updateFlag, bool partialUpdate, bool viewMines,
                 bool viewHeroes, bool viewTowns) {
    UpdateRadar(v, w, v.radarOrigin, updateFlag, partialUpdate, viewMines, viewHeroes, viewTowns);
}

// advManager::updateScreen GOG 0x40f270.
void UpdateScreen(AdvMapView& v, const AdvMapWorld& w, uint32_t& timer, const TickHost& host) {
    if (w.updateScreen) w.updateScreen(0, 8, 608 + w.layout.dx, 544 + w.layout.dy);
    const uint32_t now = host.time ? host.time() : 0;
    if (int32_t(now - timer) >= 0 && !v.animCtrPaused) {
        ++v.animCtr;
        timer += std::max<uint32_t>(180, now - timer);
    }
    if (host.processMessage) host.processMessage();
}

}  // namespace h3::ui::advmap
