#include "h3/adv/adv_spells.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "h3/adv/garrison.h"
#include "h3/av/game_sound.h"
#include "h3/adv/hero_magic.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/ui/layout.h"

namespace h3::adv {

namespace {

using game::HeroState;
using map::kNotReproduced;

constexpr uint32_t kBoatFlag = 0x40000;
constexpr int32_t kAngelWings = 0x48, kBootsOfLevitation = 0x5a, kWaterTerrain = 8, kBoatObject = 8;
constexpr int32_t kSpellVisions = 2, kSpellDisguise = 4;

HeroState* CurrentHero(HeroContextWorld& c) {
    if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return nullptr;
    const int32_t id = c.game->players[size_t(c.currentPlayer)].currentHero;
    return id >= 0 && size_t(id) < c.game->heroes.size() ? &c.game->heroes[size_t(id)] : nullptr;
}

bool IsLocalHuman(const HeroContextWorld& c, int32_t p) {
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (0..7, else false) with playerData::isLocalHuman GOG 0x4bad80.
    return p >= 0 && p < map::kPlayerCount && c.game->players[size_t(p)].human && c.isLocal[size_t(p)];
}

// genrltxt's rows of the spells.
constexpr size_t kVisionsCast = 66, kNotWhileOnBoat = 193, kAlreadyAtSea = 334, kNoWater = 335, kNoneAvailable = 336,
                 kSummonFailed = 337;

// The spell's message (normalDialog type 1): row of genrltxt, sprintf'd with the hero's name when it is a format.
int Message(const AdvSpellWorld& w, size_t row, const HeroState* name = nullptr) {
    if (!w.message || !w.general) return kNotReproduced;
    std::string text = row < w.general->size() ? (*w.general)[row] : std::string();
    if (name) {
        char buf[512];
        std::snprintf(buf, sizeof buf, text.c_str(), game::HeroNameText(*name).c_str());
        text = buf;
    }
    // host: message — normalDialog GOG 0x4f6570 (type 1: the host's box)
    w.message(text);
    return 0;
}

std::vector<HeroUnder> HeroesUnder(const map::NewMapGame& g) {
    std::vector<HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    return under;
}

// hero::getSpecialTerrain: the magic ground under the hero (-1 off the map).
std::optional<int32_t> HeroTerrain(const HeroState& h, const map::NewMapGame& g) {
    // Inlined here: type_point::type_point GOG 0x4192b0 and game::getCell GOG 0x42ed80 (hero::fly's inlined
    // getManaCost: the cell at the hero's point; the invalid point 0x3ff/0x3ff/0xf gives -1).
    return SpecialSpellTerrain(h, g.map.map.body, g.map.map.objects, HeroesUnder(g));
}

}  // namespace

// akSpellTraits[spell].m_sample: the spell's sound (null: a spell past the table).
const char* SpellSample(const AdvSpellWorld& w, int32_t spell) {
    const auto& spells = *w.own->tables->spells;
    return spell >= 0 && size_t(spell) < spells.size() ? spells[size_t(spell)].soundName.c_str() : nullptr;
}

void BoatFizzle(HeroContextWorld& c, int32_t x, int32_t y, bool updateScreen) {
    const uint32_t origin = c.adv->radarOrigin;
    // SLimitData(minX, minY, maxX, maxY).clip(g_advMapViewLimits (8, 8, 615, 551)); saveFizzleSourceX(limits) takes
    // (minX, minY, width(), height()), width() = maxX - minX + 1.
    int32_t minX = 32 * (x - PointX(origin)) - 32, minY = 32 * (y - PointY(origin)) - 32;
    int32_t maxX = 32 * (x - PointX(origin) + 3), maxY = 32 * (y - PointY(origin) + 2);
    if (minX < 8) minX = 8;
    if (minY < 8) minY = 8;
    if (maxX > 615 + ui::Layout().dx) maxX = 615 + ui::Layout().dx;
    if (maxY > 551 + ui::Layout().dy) maxY = 551 + ui::Layout().dy;
    HeroContextWorld::FizzleArea f;
    f.x = minX;
    f.y = minY;
    f.width = maxX - minX + 1;
    f.height = maxY - minY + 1;
    f.updateScreen = updateScreen;
    // host: areaFizzle - heroWindowManager::saveFizzleSourceX GOG 0x602cc0, advManager::completeDraw GOG 0x40f870,
    // host: areaFizzle - heroWindowManager::fizzleForwardX GOG 0x602dc0 and advManager::updateScreen GOG 0x40f270
    if (c.areaFizzle) c.areaFizzle(f);
}

void UseSpellCost(HeroState& h, int32_t cost, HeroContextWorld& c) {
    const int32_t left = h.spellPoints - cost;
    h.spellPoints = int16_t(left < 0 ? 0 : left);
    // m_status == STATUS_ACTIVE && g_currentPlayer->isLocalHuman(): updateHeroLocator(-1, 1, 1) (the host's).
    // host: heroLocatorRedraw - TAdventureMapWindow::updateHeroLocator GOG 0x403560 (-1, 1, 1)
    if (c.advActive && IsLocalHuman(c, c.currentPlayer)) {
        ++c.heroLocatorRedraws;
        if (c.heroLocatorRedraw) c.heroLocatorRedraw();
    }
}

std::optional<int32_t> HeroSpellCost(const HeroState& h, int32_t spell, const AdvSpellWorld& w) {
    const std::optional<int32_t> terrain = HeroTerrain(h, *w.context->game);
    if (!terrain) return std::nullopt;
    return SpellCost(h, spell, nullptr, *terrain, *w.own->tables);
}

int UseSpell(HeroState& h, int32_t spell, const AdvSpellWorld& w) {
    const std::optional<int32_t> cost = HeroSpellCost(h, spell, w);
    if (!cost) return kNotReproduced;
    UseSpellCost(h, *cost, *w.context);
    return 0;
}

std::optional<int32_t> HeroSpellLevel(const HeroState& h, int32_t spell, const AdvSpellWorld& w) {
    const std::optional<int32_t> terrain = HeroTerrain(h, *w.context->game);
    if (!terrain) return std::nullopt;
    return SpellExpertise(h, spell, *terrain, *w.own->tables);
}

namespace {

int SummonBoat(AdvSpellWorld& w, HeroState& h, int32_t level) {
    HeroContextWorld& c = *w.context;
    map::NewMapGame& g = *c.game;
    map::MapBody& body = g.map.map.body;
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (IsLocalHuman)
    const bool localHuman = IsLocalHuman(c, h.owner);
    auto cellAt = [&](int32_t x, int32_t y, int32_t z) -> map::MapCell* {
        // Inlined here: advManager::getCell GOG 0x412bd0 (cell 0 for an invalid point)
        size_t i = 0;
        if (x >= 0 && x < c.sw->mapWidth && y >= 0 && y < c.sw->mapHeight && z >= 0 && z <= body.underground)
            i = size_t((int64_t(z) * body.size + y) * body.size + x);
        return i < body.cells.size() ? &body.cells[i] : nullptr;
    };
    const map::MapCell* here = cellAt(h.x, h.y, h.z);
    if (!here) return kNotReproduced;
    if (here->terrain == kWaterTerrain) return localHuman ? Message(w, kAlreadyAtSea, &h) : 0;
    int32_t x = 0, y = 0;
    bool found = false;
    for (const Direction& d : kDirections) {
        x = h.x + d.dx;
        y = h.y + d.dy;
        if (x < 0 || x >= c.sw->mapWidth || y < 0 || y >= c.sw->mapHeight) continue;
        const map::MapCell* cell = cellAt(x, y, h.z);
        if (!cell) return kNotReproduced;
        if (cell->objectType == 0 && cell->terrain == kWaterTerrain) {
            found = true;
            break;
        }
    }
    if (!found) return localHuman ? Message(w, kNoWater) : 0;
    // effect[level] unchecked: a level past expert reads the record on (game::SpellEffectAt).
    const std::optional<int32_t> chance = game::SpellEffectAt(*w.own->tables->spells, kSpellSummonBoat, level);
    if (!chance) return kNotReproduced;
    if (g.rng.Range(1, 100) <= *chance) {
        std::vector<map::Boat>& boats = g.map.map.objects.boats;
        const int32_t boatIndex = FindSummonableBoat(h, boats, c.localPlayer);
        if (boatIndex != -1) {
            map::Boat& b = boats[size_t(boatIndex)];
            if (!map::RestoreCell(b, body, &g.towns)) return kNotReproduced;
            // The old cell's fizzle only while the boat is in the view's 19 x 17 cells from the radar origin.
            // m_x / m_y / m_z are shorts.
            const uint32_t o = c.adv->radarOrigin;
            const int32_t bx = int16_t(b.x), by = int16_t(b.y), bz = int16_t(b.z);
            if (bz == PointZ(o) && bx >= PointX(o) && bx < PointX(o) + ui::Layout().viewW && by >= PointY(o) &&
                by < PointY(o) + ui::Layout().viewH)
                BoatFizzle(c, bx, by, false);
            b.x = uint16_t(x);
            b.y = uint16_t(y);
            b.z = uint16_t(h.z);
            if (!map::ObscureCell(b, kBoatObject, b.index, body, &g.towns)) return kNotReproduced;
        } else {
            int32_t id = -1;
            if (level >= 2 && CreateBoat(g, x, y, h.z, h.owner, false, 0, *w.own, id) != 0) return kNotReproduced;
            if (level < 2 || id < 0) return localHuman ? Message(w, kNoneAvailable) : 0;
        }
        // loadPlaySample(traits.m_sample) before the fizzle, waitEndSample after the reseed.
        const int32_t sample = av::LoadPlaySample(SpellSample(w, kSpellSummonBoat));
        BoatFizzle(c, x, y, true);  // the new boat's cell, then updateScreen(0, 0)
        c.adv->seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80
        av::WaitEndSample(sample, av::kNoTimeLimit);
    } else if (localHuman) {
        if (Message(w, kSummonFailed, &h) != 0) return kNotReproduced;
    }
    // covers: hero::getManaCost GOG 0x4e5240 via UseSpell -> HeroSpellCost -> SpellCost
    // covers: hero::getSpecialTerrain GOG 0x4e4fa0 via UseSpell -> HeroSpellCost -> HeroTerrain -> SpecialSpellTerrain
    return UseSpell(h, kSpellSummonBoat, w);
}

}  // namespace

int HideRoute(HeroContextWorld& w, bool /*updateScreen*/, bool removeTarget, bool /*changeButton*/) {
    if (!IsLocalHuman(w, w.currentPlayer) && (!w.adv->debugLevel || !w.aiHeroMoveActive || !*w.aiHeroMoveActive))
        return 0;
    if (removeTarget && w.currentPlayer >= 0 && w.currentPlayer < map::kPlayerCount &&
        w.game->players[size_t(w.currentPlayer)].currentHero != -1) {
        HeroState* h = CurrentHero(w);
        if (!h) return kNotReproduced;
        h->destX = -1;
        h->destY = -1;
    }
    if (!w.adv->routeShown) return 0;
    w.adv->routeShown = 0;
    return 0;
}

map::PlayRecord TeleportRecord(const HeroState& h, int32_t hero, uint8_t player, uint32_t point) {
    map::PlayRecord r;
    r.kind = map::PlayRecord::kTeleport;
    r.player = player;
    r.move.hero = hero;
    r.move.source = MakePoint(h.x, h.y, h.z);
    r.move.restoreFacing = h.unk47;
    r.move.direction = h.unk47;
    r.move.destination = point;
    return r;
}

int TeleportTo(AdvSpellWorld& w, int32_t hero, uint32_t point, bool isRemoteMove, bool drawChanges, bool isReplay,
               const char* sample) {
    HeroContextWorld& c = *w.context;
    map::NewMapGame& g = *c.game;
    AdvContext& a = *c.adv;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    HeroState& h = g.heroes[size_t(hero)];
    const int32_t oldShowIt = a.completeDrawEnabled;
    if (!drawChanges) a.completeDrawEnabled = 0;
    if (!isRemoteMove && !isReplay) {
        // CMCTeleportHero (RS_TELEPORT_HERO 0x41b, 0x1c bytes: the hero id at +0x14, the point at +0x18) through
        // sendMapChange GOG 0x482390, then game::recordTeleport.
        if (w.own->sendMapChange) {
            constexpr int32_t kRsTeleportHero = 0x41b, kTeleportHeroSize = 0x1c;
            constexpr size_t kTeleportHeroAt = 0x14, kTeleportPointAt = 0x18;
            std::vector<uint8_t> m(kTeleportHeroSize, 0);
            const int32_t header[5] = {-1, 0, kRsTeleportHero, kTeleportHeroSize, 0};
            std::memcpy(m.data(), header, sizeof header);
            std::memcpy(m.data() + kTeleportHeroAt, &hero, sizeof hero);
            std::memcpy(m.data() + kTeleportPointAt, &point, sizeof point);
            w.own->sendMapChange(m);
        }
        g.playRecords.push_back(TeleportRecord(h, hero, uint8_t(w.own->localPlayer), point));
    }
    const int32_t x = PointX(point), y = PointY(point), z = PointZ(point);
    const map::MapBody& body = g.map.map.body;
    // Inlined here: advManager::getCell GOG 0x412bd0 (the destination's cell; cell 0 for an invalid point)
    size_t newCell = 0;
    if (x >= 0 && x < c.sw->mapWidth && y >= 0 && y < c.sw->mapHeight && z >= 0 && z <= body.underground)
        newCell = size_t((int64_t(z) * body.size + y) * body.size + x);
    if (newCell >= body.cells.size()) return kNotReproduced;
    const uint8_t wasMobilized = a.curHeroMobile;
    if (SetHeroContext(c, hero, 0, false, drawChanges) != 0) return kNotReproduced;
    const bool localHuman = IsLocalHuman(c, c.currentPlayer);
    int32_t teleportSample = -1;
    if (drawChanges || localHuman) {
        teleportSample = av::LoadPlaySample(sample);
        // host: teleportStart - advManager::completeDraw GOG 0x40f870 (0)
        if (c.teleportStart) c.teleportStart();
        if (drawChanges && !localHuman) {
            std::optional<bool> seen = false;
            if (!a.blackoutComputer) seen = SeenAround(c, h.x, h.y, h.z);
            if (!seen) return kNotReproduced;
            // SoD_SP loaded (its write [0x41dbe9] = 0x5c): with the computer's moves not shown its teleports are not
            // shown either; the original still jumps to the place a hero arrives at.
            const bool hidden = a.blackoutComputer && mod::SodSpLoaded();
            if (!*seen && !hidden) seen = SeenAround(c, x, y, z);
            if (!seen) return kNotReproduced;
            a.completeDrawEnabled = *seen ? 1 : 0;
        }
    }
    if (a.completeDrawEnabled && HideRoute(c, true, true, true) != 0) return kNotReproduced;
    if (!isRemoteMove) {
        if (a.completeDrawEnabled || localHuman) {
            a.radarOrigin = MakePoint(x - ui::Layout().viewCX, y - ui::Layout().viewCY, z);
            // setElevationToggleImage(m_radarOrigin.m_z) (no redraw; ADV-F43: a computer's gate seen in the hot seat)
            if (c.elevationImage) c.elevationImage(z, false);
        }
    } else if (RestoreCell(h, *c.sw) != 0) {
        return kNotReproduced;
    }
    h.x = int16_t(x);
    h.y = int16_t(y);
    h.z = int16_t(z);
    {
        const std::optional<int32_t> radius = game::ScoutingRadius(h, *w.own->tables, *w.levels);
        if (!radius) return kNotReproduced;
        map::TownWorld tw = PlayTownWorld(g, *w.own);
        if (!map::SetVisibility(x, y, z, w.own->localPlayer, *radius, isRemoteMove, tw)) return kNotReproduced;
    }
    if ((a.completeDrawEnabled || localHuman) && !isRemoteMove) {
        if (a.completeDrawEnabled) {
            // host: areaFizzle - saveFizzleSourceX GOG 0x602cc0 (8, 8, 0x250, 0x220), redrawAdvScreen GOG 0x417420
            // host: areaFizzle - (0, 0), fizzleForwardX GOG 0x602dc0 (.., -1)
            HeroContextWorld::FizzleArea f;
            f.x = 8;
            f.y = 8;
            f.width = 0x250 + ui::Layout().dx;
            f.height = 0x220 + ui::Layout().dy;
            f.redraw = true;
            if (c.areaFizzle) c.areaFizzle(f);
            av::WaitEndSample(teleportSample, av::kNoTimeLimit);
        }
    } else {
        a.drawCursor = 0;
        if (isRemoteMove && ObscureCell(h, *c.sw) != 0) return kNotReproduced;
    }
    if (!wasMobilized && DemobilizeCurrHero(c, false, drawChanges) != 0) return kNotReproduced;
    // setEnvironmentOrigin(getMapCenter(), 1) GOG 0x4183d0: the environment's sounds around the new view.
    if (a.completeDrawEnabled && c.environmentOrigin) c.environmentOrigin(MapCenterOf(a), 1);
    const int32_t terrain = int8_t(body.cells[newCell].terrain);
    if (terrain != a.lastTerrain && a.completeDrawEnabled) {
        a.lastTerrain = terrain;
        if (c.terrainMusic) c.terrainMusic(terrain);  // soundManager::switchAmbientMusic GOG 0x59a1e0
    }
    a.seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80
    // host: teleportShown - updateRadar GOG 0x413790, completeDraw GOG 0x40f870 and forceNewHover GOG 0x419570.
    if (a.completeDrawEnabled && c.teleportShown) c.teleportShown();
    a.completeDrawEnabled = oldShowIt;
    return 0;
}

// not ported: launchSample GOG 0x59a590 - the cast's sample (the x64-av block requests the adventure spells' samples
// through the logic's sound sink; parity P2 finding F3).
int CastSpell(AdvSpellWorld& w, int32_t spell) {
    HeroContextWorld& c = *w.context;
    HeroState* h = CurrentHero(c);
    if (!h) {
        if (c.currentPlayer < 0 || c.currentPlayer >= map::kPlayerCount) return kNotReproduced;
        return c.game->players[size_t(c.currentPlayer)].currentHero == -1 ? 0 : kNotReproduced;
    }
    const std::optional<int32_t> terrain = HeroTerrain(*h, *c.game);
    if (!terrain) return kNotReproduced;
    const std::optional<int32_t> level = SpellExpertise(*h, spell, *terrain, *w.own->tables);
    if (!level) return kNotReproduced;
    const game::HeroTables& t = *w.own->tables;
    switch (spell) {
    case kSpellSummonBoat:
        return SummonBoat(w, *h, *level);
    case kSpellVisions: {  // advManager::identify: the sample across the message and the mana
        const int32_t sample = av::LoadPlaySample(SpellSample(w, spell));
        h->visionPower = *level;  // +0x129
        if (IsLocalHuman(c, h->owner) && Message(w, kVisionsCast) != 0) return kNotReproduced;
        const int r = UseSpell(*h, spell, w);
        av::WaitEndSample(sample, av::kNoTimeLimit);
        return r;
    }
    case kSpellDisguise: {
        const int32_t sample = av::LoadPlaySample(SpellSample(w, spell));
        h->disguisePower = *level;  // +0x10e
        const int r = UseSpell(*h, spell, w);
        av::WaitEndSample(sample, av::kNoTimeLimit);
        return r;
    }
    case kSpellFly:
        if (!(h->flags & kBoatFlag)) {
            if (h->flyPower != -1 || game::WearsArtifact(*h, kAngelWings, t)) return 0;
            const int32_t sample = av::LoadPlaySample(SpellSample(w, spell));
            h->flyPower = *level;  // Inlined here: hero::fly GOG 0x4e59a0 (the flight level and the mana)
            if (UseSpell(*h, spell, w) != 0) return kNotReproduced;
            c.adv->seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80 (flight's)
            av::WaitEndSample(sample, av::kNoTimeLimit);
            return 0;
        }
        return Message(w, kNotWhileOnBoat);  // for any player
    case kSpellWaterWalk: {
        if (!(h->flags & kBoatFlag) && (h->waterwalkPower != -1 || game::WearsArtifact(*h, kBootsOfLevitation, t)))
            return 0;
        const int32_t sample = av::LoadPlaySample(SpellSample(w, spell));
        h->waterwalkPower = *level;  // Inlined here: hero::walkOnWater GOG 0x4e5dd0
        c.adv->seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80 (waterWalk's)
        const int r = UseSpell(*h, spell, w);
        av::WaitEndSample(sample, av::kNoTimeLimit);
        return r;
    }
    default:
        // not called: advManager::viewWorld GOG 0x5fbf90 - View Earth / View Air are cast by HumanTurn::Cast (its
        // viewWorld window, then useSpell); this port refuses them.
        return kNotReproduced;  // Scuttle Boat, the View spells, Dimension Door, Town Portal: their windows
    }
}

}  // namespace h3::adv
