#include "h3/save/load_game.h"

#include <optional>

#include "h3/adv/adv_ids.h"
#include "h3/map/newmap_tail.h"
#include "h3/res/gzip.h"
#include "h3/mod/hd_sod.h"
#include "h3/mod/options.h"
#include "h3/save/save_read.h"
#include "h3/save/sodsp_save.h"

namespace h3::save {

namespace {

constexpr int32_t kHeroCell = content::Raw(content::ObjectType::Hero);
constexpr int32_t kBoatCell = content::Raw(content::ObjectType::Boat);
constexpr int32_t kTownCell = content::Raw(content::ObjectType::Town);
constexpr int32_t kShipyardCell = content::Raw(content::ObjectType::Shipyard);
constexpr uint32_t kPointBits = 0x3ffu | 0x3ffu << 16 | 0xfu << 26;  // x:10, y:10 (bit 16), z:4 (bit 26)

uint32_t MakePoint(int32_t x, int32_t y, int32_t z) {
    return (uint32_t(x) & 0x3ff) | (uint32_t(y) & 0x3ff) << 16 | (uint32_t(z) & 0xf) << 26;
}
int32_t PointX(uint32_t p) { return int32_t(p << 22) >> 22; }
int32_t PointY(uint32_t p) { return int32_t(p << 6) >> 22; }
int32_t PointZ(uint32_t p) { return int32_t(p << 2) >> 28; }

// type_obscuring_object (+0x00 x, y, z words, +0x06 obscuring, +0x07 the packed position, +0x0C the cell's object
// type, +0x10 its entrance bit, +0x14 its data) of a hero or a boat.
// The boat keeps its packed position in three fields (px, py, pz) and the other bits in SaveExtras.
struct Obscuring {
    int32_t x, y, z;
    uint8_t* active;
    uint32_t* heroPosition;  // the hero's +0x07, or
    map::Boat* boat;         // the boat's
    int32_t* type;
    uint8_t* entrance;
    uint32_t* setup;

    uint32_t Position() const {
        if (heroPosition) return *heroPosition;
        return uint32_t(boat->px) | uint32_t(boat->py) << 16 | uint32_t(boat->pz) << 26;
    }
    void SetPosition(uint32_t p) {
        if (heroPosition) {
            *heroPosition = (*heroPosition & ~kPointBits) | p;  // the stack bits are not modelled
            return;
        }
        boat->px = uint16_t(p & 0x3ff);
        boat->py = uint16_t((p >> 16) & 0x3ff);
        boat->pz = uint8_t((p >> 26) & 0xf);
    }
};

class Shipyards {
public:
    Shipyards(SaveGameState& s, LoadContext& c) : s_(s), c_(c), m_(s.map.body) {}

    int Run() {
        // The loop counters are type_point's signed 10-bit x and y (GOG 0x4bcbc2..0x4bcbfb: shl 6 / movsx / sar 6):
        // at a map size of 512 or more 511 + 1 wraps to -512, the loop never ends and reads cells before the array
        // (getCell(-512, 0, 0) first; a garbage HERO/BOAT cell then writes through restoreCell). GF-IO-22.
        constexpr int32_t kPointCoordWrap = 512;  // type_point's 10-bit signed coordinate: 511 + 1 wraps
        if (c_.mapWidth >= kPointCoordWrap || c_.mapHeight >= kPointCoordWrap) return kNotReproduced;
        for (auto& v : c_.shipyards) v.clear();
        for (int32_t z = 0; z < m_.underground + 1; ++z)
            for (int32_t y = 0; y < c_.mapWidth; ++y)
                for (int32_t x = 0; x < c_.mapHeight; ++x) {
                    map::MapCell* cell = Cell(MakePoint(x, y, z));
                    if (!cell) return kNotReproduced;
                    std::optional<Obscuring> hero, boat;
                    int32_t heroId = -1;
                    if (cell->objectType == kHeroCell) {
                        // A hero cell with data −1 calls restoreCell(NULL).
                        if (int32_t(cell->setup) < 0 || cell->setup >= s_.heroes.size()) return kNotReproduced;
                        game::HeroState& h = s_.heroes[cell->setup];
                        heroId = h.id;
                        hero = Obscuring{h.x, h.y, h.z, &h.isVisible, &h.mixedPosition, nullptr, &h.objectTypeUnder,
                                         &h.objectBelowFlag, &h.objectBelowSetup};
                        const int offMap = RestoreHeroOffMap(*hero, *cell);
                        if (offMap == kNotReproduced) return kNotReproduced;
                        if (offMap != 0 && Restore(*hero) != 0) return kNotReproduced;
                    }
                    if (cell->objectType == kBoatCell) {
                        if (cell->setup >= s_.map.objects.boats.size()) return kNotReproduced;
                        map::Boat& b = s_.map.objects.boats[cell->setup];
                        boat = Obscuring{int16_t(b.x), int16_t(b.y), int16_t(b.z), &b.obscuring, nullptr, &b,
                                         &b.cellObjectType, &b.cellEntrance, &b.cellSetup};
                        if (Restore(*boat) != 0) return kNotReproduced;
                    }
                    if (cell->objectType == kShipyardCell && (cell->flags & adv::cell_flag::kTrigger) && int8_t(cell->setup) >= 0) {
                        // m_players[owner].m_shipyards.push_back unchecked (GOG 0x4bcb30): an owner byte 8..127 (a
                        // hacked save) pushes into the game object past the eight players (GF-GAME-12).
                        if (size_t(int8_t(cell->setup)) >= c_.shipyards.size()) return kNotReproduced;
                        c_.shipyards[size_t(int8_t(cell->setup))].push_back(MakePoint(x, y, z));
                    }
                    // Put back in this order, by the objects taken off (the hero's id, the boat's index).
                    if (hero && Obscure(*hero, kHeroCell, heroId) != 0) return kNotReproduced;
                    if (boat && Obscure(*boat, kBoatCell, boat->boat->index) != 0) return kNotReproduced;
                }
        return 0;
    }

private:
    map::MapCell* Cell(uint32_t p) {
        const int32_t n = m_.size;
        const int64_t i = (int64_t(PointZ(p)) * n + PointY(p)) * n + PointX(p);
        if (i < 0 || i >= int64_t(m_.cells.size())) return nullptr;
        return &m_.cells[size_t(i)];
    }
    // The town under the object (type 98 with the entrance bit) gets `hero` as its visitor; data −1 writes to 0x10.
    int Visit(const Obscuring& o, int32_t hero) {
        if (*o.type != kTownCell || !*o.entrance) return 0;
        if (int32_t(*o.setup) < 0 || *o.setup >= s_.towns.size()) return kNotReproduced;
        s_.towns[*o.setup].visitingHero = hero;
        return 0;
    }
    // HD.SoD's LoHook 0x4bc92b on the hero's restoreCell call (handler 0x01048370, sodShipyardsOffMap): a hero whose
    // saved location is outside the map is taken off without touching that location - m_valid = 0 (whatever it was)
    // and this loop's cell gets the saved object, entrance bit and data; a town (98) under it with data != -1 loses
    // its visitor whatever the entrance bit. 1: not in force or inside the map (the call runs), 0: done instead.
    int RestoreHeroOffMap(Obscuring& o, map::MapCell& cell) {
        if (!mod::Current().hd.sodShipyardsOffMap) return 1;
        const uint32_t p = o.Position();
        const int32_t x = PointX(p), y = PointY(p), z = PointZ(p);
        if (x >= 0 && x < m_.size && y >= 0 && y < m_.size && z >= 0 && z <= int8_t(m_.underground)) return 1;
        mod::NoteChange("HD.SoD: setupShipyards' hero outside the map");
        *o.active = 0;
        cell.objectType = *o.type;
        cell.flags = uint16_t((cell.flags & ~adv::cell_flag::kTrigger) | (*o.entrance & 1) << adv::cell_flag::kTriggerShift);
        cell.setup = *o.setup;
        if (*o.type == kTownCell && int32_t(*o.setup) != -1) {
            // towns[data].visitingHero = -1 unchecked: an index past the towns writes the heap.
            if (*o.setup >= s_.towns.size()) return kNotReproduced;
            s_.towns[*o.setup].visitingHero = -1;
        }
        return 0;
    }
    // type_obscuring_object::restoreCell: the cell at the packed position gets back what the object saved.
    int Restore(Obscuring& o) {
        // Inlined here: type_obscuring_object::restoreCell GOG 0x4d76e0.
        if (!*o.active) return 0;
        // HD.SoD's guard 0x4d7950: nothing at a location outside the map.
        if (mod::HdCellOutside(PointX(o.Position()), PointY(o.Position()), PointZ(o.Position()), m_)) return 0;
        *o.active = 0;
        map::MapCell* c = Cell(o.Position());
        if (!c) return kNotReproduced;
        c->objectType = *o.type;
        c->flags = uint16_t((c->flags & ~adv::cell_flag::kTrigger) | (*o.entrance & 1) << adv::cell_flag::kTriggerShift);
        c->setup = *o.setup;
        return Visit(o, -1);
    }
    // type_obscuring_object::obscureCell(type, id): the object covers the cell at (x, y, z) again.
    int Obscure(Obscuring& o, int32_t type, int32_t id) {
        // Inlined here: type_obscuring_object::obscureCell GOG 0x4d75d0.
        if (*o.active) return 0;
        if (mod::HdCellOutside(o.x, o.y, o.z, m_)) return 0;  // HD.SoD's guard 0x4d7840
        o.SetPosition(MakePoint(o.x, o.y, o.z));
        *o.active = 1;
        map::MapCell* c = Cell(o.Position());
        if (!c) return kNotReproduced;
        *o.type = c->objectType;
        *o.entrance = uint8_t((c->flags >> adv::cell_flag::kTriggerShift) & 1);
        *o.setup = c->setup;
        c->flags |= adv::cell_flag::kTrigger;
        c->objectType = type;
        c->setup = uint32_t(id);
        return Visit(o, id);
    }

    SaveGameState& s_;
    LoadContext& c_;
    map::MapBody& m_;
};

int Stop(LoadContext& c, const char* step) {
    c.error = step;
    return kNotReproduced;
}

}  // namespace

int LoadGame(const uint8_t* data, size_t size, SaveGameState& s, LoadContext& ctx) {
    ctx.error.clear();
    ctx.read.questTexts = ctx.questTexts;
    ctx.read.forcedBinkLow = ctx.forcedBinkLow;
    ctx.read.legacyCampaignHero = ctx.legacyCampaignHero;
    ctx.read.legacyScenarioWords = ctx.legacyScenarioWords;
    ctx.read.tables = ctx.tables;
    ctx.read.rus = ctx.rus;
    ctx.read.streamErrorAt = ctx.streamErrorAt;
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (m_handicap zeroed: ReadSetupOptions).
    // Inlined here: generator::generator GOG 0x4b8550 (loadObjectVector's resize): defaults that
    // generator::load overwrites field by field; a short read fails the whole load.
    // Inlined here: town::town GOG 0x5bde80 (the towns' resize: defaults ReadTown overwrites)
    // Inlined here: SCampaign::SCampaign GOG 0x489500 (the stack header's campaign: CampaignInfo{} in the header read)
    const int rr = LoadSavedGameData(data, size, s, ctx.read, &ctx.error);
    ctx.version = ctx.read.version;
    ctx.headerApplied = rr != kNotReproduced && !ctx.read.headerFailed;
    // SoD_SP's hooks inside game::load (the header's 0x1f, its event): in force once their reads ran.
    if (mod::SodSpLoaded() && ctx.headerApplied) SodSpAfterLoad(s);
    // The loaded events are the live game's list now: the events SoD_SP's save hook changed in the earlier game are
    // gone with it (mod::SodSpSession::liveEvents models them for the state ours saves from).
    if (mod::SodSpLoaded()) mod::SodSpNewLiveGame(mod::SodSpSessionState());
    // The header's human flags go to [0x69fe00] (applySavedGameHeader: also before a later read fails, GF-IO-27);
    // playersInfo +0xE2 keeps its value (the header's read put them there, loadPlayerData does not write it).
    for (size_t p = 0; p < game::kPlayerCount; ++p) {
        if (ctx.headerApplied) ctx.humanFlags[p] = ctx.read.humanFlags[p];
        s.players[p].raw[0xe2] = ctx.previousHuman[p];
    }
    if (rr != 0) return rr;
    ctx.mapWidth = ctx.mapHeight = s.mapInfo.Size();

    // After the records: the player globals, setupShipyards, isLocalHuman, setupAdjacentMons, aiExamineMap.
    // game::clearEventRecords GOG 0x49d630 runs in LoadSavedGameData right after the header (GF-IO-27).
    // Inlined here: game::setupShipyards GOG 0x4bcb30 (the Shipyards pass below).
    const int32_t cur = s.currentPlayer;
    ctx.currentPlayerMask = uint8_t(1u << (cur & 0x1f));
    if (ctx.g69959c == 0) ctx.viewPlayer = cur;
    if (Shipyards(s, ctx).Run() != 0) return Stop(ctx, "setupShipyards");
    ctx.viewPlayerMask = uint8_t(1u << (ctx.viewPlayer & 0x1f));
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (the bounds test, then playerData::isLocalHuman's two flags)
    ctx.localHuman = cur >= 0 && cur < game::kPlayerCount && s.players[size_t(cur)].raw[0xe2] != 0 && s.players[size_t(cur)].raw[0xe1] != 0;

    map::AdjacentMonsterContext ac;
    ac.body = &s.map.body;
    ac.mapWidth = ctx.mapWidth;
    ac.mapHeight = ctx.mapHeight;
    ac.heroes = &s.heroes;
    ac.boats = &s.map.objects.boats;
    ac.types = ctx.objectTypes;
    if (!ctx.objectTypes || map::SetupAdjacentMonsters(ac) != 0) return Stop(ctx, "setupAdjacentMons");

    std::vector<adv::HeroUnder> under(s.heroes.size());
    for (size_t i = 0; i < s.heroes.size(); ++i)
        under[i] = {s.heroes[i].isVisible, s.heroes[i].objectTypeUnder, s.heroes[i].objectBelowFlag};
    const std::optional<adv::AiTerrainStats> stats =
        adv::AiExamineMap(s.map.body, ctx.mapWidth, ctx.mapHeight, s.map.objects, under);
    if (!stats) return Stop(ctx, "aiExamineMap");
    ctx.terrain = *stats;
    return 0;
}

int LoadGameFile(const uint8_t* file, size_t size, SaveGameState& s, LoadContext& ctx) {
    res::GzReader gz;
    gz.OpenMemory(file, size);
    const std::vector<uint8_t>& data = gz.Data();
    ctx.streamErrorAt = gz.HasError() ? data.size() : SIZE_MAX;
    return LoadGame(data.data(), data.size(), s, ctx);
}

}  // namespace h3::save
