#include <algorithm>

#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_view.h"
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

// The owner's colour of an owned object's cell (its trigger's object), as the radar's switch arms read it.
bool OwnedColor(AdvMapView& v, const AdvMapWorld& w, const map::MapCell& cell, int32_t type, uint16_t& colour) {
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
    colour = (*w.systemPalette)[size_t(64 + owner)];
    return true;
}

}  // namespace

void ShowHeroesLogo(AdvMapView& v, const AdvMapWorld& w) {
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
    // The world's: playerData::isHuman GOG 0x4bada0 (currentPlayerHuman), playerData::isLocalHuman GOG 0x4bad80
    // (currentPlayerLocalHuman), game::getLocalPlayer GOG 0x4ce9b0 (localPlayer), heroWindowManager::updateScreen GOG
    // 0x602bd0 (updateScreen); NewmapCell::getMapExtraInfo GOG 0x4fcc30 is CellMapExtraInfo, CSprite::DrawInterface GOG
    // 0x47bf00 SpriteDrawInterface. The network popup's CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 is the world's
    // netPopupBlocks (network play is not modelled).
    const int rectX = w.radarRect.x, rectY = w.radarRect.y, rectWidth = w.radarRect.w, rectHeight = w.radarRect.h;
    if (w.remoteOn && !w.currentPlayerLocalHuman && w.netPopupBlocks && !w.inViewWorld && w.netPopupBlocks()) return;
    const int lastColumn = w.mapWidth - 1, lastRow = w.mapHeight - 1;
    if (!w.currentPlayerHuman && v.heroLogoShowing == 0 && (!w.remoteOn || w.goSolo)) ShowHeroesLogo(v, w);
    if (!w.remoteOn && !w.currentPlayerHuman && !w.goSolo) return;
    if (v.heroLogoShowing && !w.currentPlayerHuman) return;
    v.heroLogoShowing = 0;

    int heroX = -1, heroY = -1;
    const game::HeroState* hero = HeroById(w, w.localHero);
    if (hero && hero->z == origin.z) {
        heroX = hero->x;
        heroY = hero->y;
    }

    Bitmap16& screen = *w.screen;
    uint16_t* const base = screen.Map(0, 0);
    const size_t pixels = size_t(screen.Pitch() / 2) * size_t(screen.Height());
    int blockPhase = 0, rowPhase = 0;
    // The row pointer as a byte offset from the screen's map (the original advances it by the live pitch).
    int64_t row = int64_t(rectY) * screen.Pitch() + int64_t(rectX) * 2;
    const int pitch = screen.Pitch();
    auto put = [&](int64_t at, uint16_t c) {  // at: a pixel index from the screen's map
        if (at < 0 || size_t(at) >= pixels) return void(++v.undefined);
        base[at] = c;
    };
    const uint8_t vis = w.visibilityBit;
    for (int y = 0; y <= lastRow; ++y) {
        int64_t dest = row / 2;  // xOffset is 0: the radar always starts at column 0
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
            bool revealed = !w.completeDrawAllCells && (vis & MapExtra(w, x, y, z)) && x >= 0 && y >= 0 &&
                            x < w.mapWidth && y < w.mapHeight;
            if (viewMines && cell->objectType == kObjectMine) revealed = true;
            if (viewHeroes && cell->objectType == kObjectHero) revealed = true;
            uint16_t colour = 0;
            if ((viewTowns && cell->objectType == kObjectTown) || revealed) {
                const int set = int8_t(cell->terrain);
                if (set < 0 || set >= kTerrainCount || !w.sprites->ground[size_t(set)]) return void(++v.undefined);
                const res::Def& ground = *w.sprites->ground[size_t(set)];
                colour = ground.pal16[8];
                if (x == heroX && y == heroY) {
                    if (64 + hero->owner < 0 || 64 + hero->owner >= 256) return void(++v.undefined);
                    colour = (*w.systemPalette)[size_t(64 + hero->owner)];
                } else if (cell->objectType == kObjectHero && (cell->flags & kCellTrigger)) {
                    const auto& owners = w.game->map.scenario.heroOwner;
                    if (cell->setup >= owners.size()) return void(++v.undefined);
                    const int owner = int8_t(owners[cell->setup]);
                    if (64 + owner < 0) return void(++v.undefined);
                    colour = (*w.systemPalette)[size_t(64 + owner)];
                } else {
                    int32_t type = 0;
                    if (!CellMapObject(w, *cell, type)) return void(++v.undefined);
                    if (DarkDecoration(type)) {
                        if (!(cell->flags & kCellPassable)) colour = ground.pal16[9];
                    } else if (type == kObjectTown || type == kObjectLighthouse || type == kObjectMine ||
                               type == kObjectGenerator1 || type == kObjectGenerator4 || type == kObjectGarrison ||
                               type == kObjectShipyard) {
                        if (!OwnedColor(v, w, *cell, type, colour)) return;
                    }
                }
            }
            switch (w.mapHeight) {
            case kSmall:
                for (int r = 0; r < 4; ++r)
                    for (int k = 0; k < 4; ++k) put(dest + r * 0x320 + k, colour);
                dest += 4;
                break;
            case kMedium:
                put(dest, colour);
                put(dest + 1, colour);
                put(dest + 0x320, colour);
                put(dest + 0x321, colour);
                dest += 2;
                break;
            case kLarge:
                if (blockPhase) {
                    put(dest, colour);
                    if (!rowPhase) put(dest + 0x320, colour);
                    dest += 1;
                } else {
                    put(dest, colour);
                    put(dest + 1, colour);
                    if (!rowPhase) {
                        put(dest + 0x320, colour);
                        put(dest + 0x321, colour);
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

// advManager::updateRadar GOG 0x413790: at the radar origin.
void UpdateRadar(AdvMapView& v, const AdvMapWorld& w, bool updateFlag, bool partialUpdate, bool viewMines,
                 bool viewHeroes, bool viewTowns) {
    UpdateRadar(v, w, v.radarOrigin, updateFlag, partialUpdate, viewMines, viewHeroes, viewTowns);
}

void UpdateScreen(AdvMapView& v, const AdvMapWorld& w, uint32_t& timer, const TickHost& host) {
    if (w.updateScreen) w.updateScreen(0, 8, 608, 544);
    const uint32_t now = host.time ? host.time() : 0;
    if (int32_t(now - timer) >= 0 && !v.animCtrPaused) {
        ++v.animCtr;
        timer += std::max<uint32_t>(180, now - timer);
    }
    if (host.processMessage) host.processMessage();
}

}  // namespace h3::ui::advmap
