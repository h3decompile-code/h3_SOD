#include "h3/adv/adv_spells.h"

#include <cstdio>
#include <vector>

#include "h3/adv/garrison.h"
#include "h3/adv/hero_magic.h"
#include "h3/game/hero_level.h"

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
    return SpecialSpellTerrain(h, g.map.map.body, g.map.map.objects, HeroesUnder(g));
}

}  // namespace

int UseSpell(HeroState& h, int32_t spell, const AdvSpellWorld& w) {
    const std::optional<int32_t> terrain = HeroTerrain(h, *w.context->game);
    if (!terrain) return kNotReproduced;
    const std::optional<int32_t> cost = SpellCost(h, spell, nullptr, *terrain, *w.own->tables);
    if (!cost) return kNotReproduced;
    const int32_t left = h.spellPoints - *cost;
    h.spellPoints = int16_t(left < 0 ? 0 : left);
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
    const bool localHuman = IsLocalHuman(c, h.owner);
    auto cellAt = [&](int32_t x, int32_t y, int32_t z) -> map::MapCell* {
        size_t i = 0;  // advManager::getCell: cell 0 for an invalid point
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
            if (!map::RestoreCell(b, body)) return kNotReproduced;
            b.x = uint16_t(x);
            b.y = uint16_t(y);
            b.z = uint16_t(h.z);
            if (!map::ObscureCell(b, kBoatObject, b.index, body)) return kNotReproduced;
        } else {
            int32_t id = -1;
            if (level >= 2 && CreateBoat(g, x, y, h.z, h.owner, false, 0, *w.own, id) != 0) return kNotReproduced;
            if (level < 2 || id < 0) return localHuman ? Message(w, kNoneAvailable) : 0;
        }
        c.adv->seeding.calculated = 0;  // reseed
    } else if (localHuman) {
        if (Message(w, kSummonFailed, &h) != 0) return kNotReproduced;
    }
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

int TeleportTo(AdvSpellWorld& w, int32_t hero, uint32_t point, bool isRemoteMove, bool drawChanges, bool isReplay) {
    HeroContextWorld& c = *w.context;
    map::NewMapGame& g = *c.game;
    AdvContext& a = *c.adv;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    HeroState& h = g.heroes[size_t(hero)];
    const int32_t oldShowIt = a.completeDrawEnabled;
    if (!drawChanges) a.completeDrawEnabled = 0;
    if (!isRemoteMove && !isReplay)  // game::recordTeleport
        g.playRecords.push_back(TeleportRecord(h, hero, uint8_t(w.own->localPlayer), point));
    const int32_t x = PointX(point), y = PointY(point), z = PointZ(point);
    const map::MapBody& body = g.map.map.body;
    size_t newCell = 0;  // advManager::getCell
    if (x >= 0 && x < c.sw->mapWidth && y >= 0 && y < c.sw->mapHeight && z >= 0 && z <= body.underground)
        newCell = size_t((int64_t(z) * body.size + y) * body.size + x);
    if (newCell >= body.cells.size()) return kNotReproduced;
    const uint8_t wasMobilized = a.curHeroMobile;
    if (SetHeroContext(c, hero, 0, false, drawChanges) != 0) return kNotReproduced;
    const bool localHuman = IsLocalHuman(c, c.currentPlayer);
    if (drawChanges || localHuman) {
        if (drawChanges && !localHuman) {
            std::optional<bool> seen = false;
            if (!a.blackoutComputer) seen = SeenAround(c, h.x, h.y, h.z);
            if (!seen) return kNotReproduced;
            if (!*seen) seen = SeenAround(c, x, y, z);
            if (!seen) return kNotReproduced;
            a.completeDrawEnabled = *seen ? 1 : 0;
        }
    }
    if (a.completeDrawEnabled && HideRoute(c, true, true, true) != 0) return kNotReproduced;
    if (!isRemoteMove) {
        if (a.completeDrawEnabled || localHuman) a.radarOrigin = MakePoint(x - 9, y - 8, z);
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
    if (!((a.completeDrawEnabled || localHuman) && !isRemoteMove)) {
        a.drawCursor = 0;
        if (isRemoteMove && ObscureCell(h, *c.sw) != 0) return kNotReproduced;
    }
    if (!wasMobilized && DemobilizeCurrHero(c, false, drawChanges) != 0) return kNotReproduced;
    const int32_t terrain = int8_t(body.cells[newCell].terrain);
    if (terrain != a.lastTerrain && a.completeDrawEnabled) a.lastTerrain = terrain;
    a.seeding.calculated = 0;  // reseed
    a.completeDrawEnabled = oldShowIt;
    return 0;
}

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
    case kSpellVisions:
        h->visionPower = *level;  // +0x129
        if (IsLocalHuman(c, h->owner) && Message(w, kVisionsCast) != 0) return kNotReproduced;
        return UseSpell(*h, spell, w);
    case kSpellDisguise:
        h->disguisePower = *level;  // +0x10e
        return UseSpell(*h, spell, w);
    case kSpellFly:
        if (!(h->flags & kBoatFlag)) {
            if (h->flyPower != -1 || game::WearsArtifact(*h, kAngelWings, t)) return 0;
            h->flyPower = *level;  // hero::fly: the flight level and the mana
            if (UseSpell(*h, spell, w) != 0) return kNotReproduced;
            c.adv->seeding.calculated = 0;
            return 0;
        }
        return Message(w, kNotWhileOnBoat);  // for any player
    case kSpellWaterWalk:
        if (!(h->flags & kBoatFlag) && (h->waterwalkPower != -1 || game::WearsArtifact(*h, kBootsOfLevitation, t)))
            return 0;
        h->waterwalkPower = *level;  // hero::walkOnWater
        c.adv->seeding.calculated = 0;
        return UseSpell(*h, spell, w);
    default:
        return kNotReproduced;  // Scuttle Boat, the View spells, Dimension Door, Town Portal: their windows
    }
}

}  // namespace h3::adv
