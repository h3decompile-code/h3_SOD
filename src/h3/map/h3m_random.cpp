#include "h3/map/h3m_random.h"

#include <algorithm>

#include <bitset>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/map/h3m_place.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"

namespace h3::map {

namespace {

using O = content::ObjectType;
using content::Raw;

constexpr int32_t kArtifact = Raw(O::Artifact), kBoat = Raw(O::Boat), kHero = Raw(O::Hero), kMonster = Raw(O::Monster),
                  kRandomMonster = Raw(O::RandomMonster), kRandomTown = Raw(O::RandomTown),
                  kResource = Raw(O::Resource), kTown = Raw(O::Town);
// getRandomMonster's exclusions: RoE has no creature from the Pixie (118) on; AB / SoD exclude the four dragons and
// the two neutrals 132..137 (Azure Dragon .. Sharpshooter).
constexpr int32_t kFirstConfluxCreature = Raw(content::CreatureId::Pixie);
constexpr int32_t kFirstExcludedNeutral = Raw(content::CreatureId::AzureDragon);
constexpr int32_t kLastExcludedNeutral = Raw(content::CreatureId::Sharpshooter);
constexpr uint16_t kEntrance = 0x1000;

// The DEF name tables of RefreshMapItemAppearance (char* arrays in .data; ENG addresses, the strings are the same in
// RUS): resources 0x677958, towns without a fort 0x677a0c, with a fort, citadel or castle 0x677a30, with a capitol
// 0x677a54 (game::TownMapArt picks 0, 1, 2); the artifact format is [0x677974].
constexpr const char* kResourceDefs[game::kResourceCount] = {"avtwood0.def", "avtmerc0.def", "avtore0.def", "avtsulf0.def",
                                          "avtcrys0.def", "avtgems0.def", "avtgold0.def"};
constexpr const char* kTownDefs[game::kTownTypeCount] = {"AVCcast0.def", "AVCramp0.def", "AVCtowr0.def", "AVCinft0.def", "AVCnecr0.def",
                                      "AVCdung0.def", "AVCstro0.def", "AVCftrt0.def", "AVChfor0.def"};
constexpr const char* kFortDefs[game::kTownTypeCount] = {"AVCcasx0.def", "AVCramx0.def", "AVCtowx0.def", "AVCinfx0.def", "AVCnecx0.def",
                                      "AVCdunx0.def", "AVCstrx0.def", "AVCftrx0.def", "AVChforx.def"};
constexpr const char* kCapitolDefs[game::kTownTypeCount] = {"AVCcasz0.def", "AVCramz0.def", "AVCtowz0.def", "AVCinfz0.def", "AVCnecz0.def",
                                         "AVCdunz0.def", "AVCstrz0.def", "AVCforz0.def", "AVChforz.def"};

constexpr int32_t kRandomPool = 145;  // getRandomMonster's bitset<145>: creatures 0..144

MapCell* CellAt(MapBody& m, int64_t index) {
    return index >= 0 && index < int64_t(m.cells.size()) ? &m.cells[size_t(index)] : nullptr;
}

int64_t CellIndex(const MapBody& m, int32_t x, int32_t y, int32_t z) {
    return (int64_t(z) * m.size + y) * m.size + x;
}

// An enabled artifact of a class in the mask.
bool OfLevel(const game::ArtifactInfo& a, int32_t level) { return a.disabled == 0 && (a.artClass & level) != 0; }

}  // namespace

void ResetPlayers(std::array<PlayerState, kPlayerCount>& players) {
    for (int p = 0; p < kPlayerCount; ++p) {
        PlayerState& pl = players[size_t(p)];
        pl.owner = int8_t(p);
        pl.townCount = 0;
        pl.currentTown = -1;
        pl.heroCount = 0;
        pl.currentHero = -1;
    }
}

void InitPlayerData(PlayerState& p, PlayerTowns& towns, const char* defaultName, adv::VisitState::Player* visits,
                    std::array<uint8_t, 0x168>* record) {
    if (visits) {
        visits->puzzleGuess |= 0x3fff03ffu;
        visits->gardens = visits->springs = visits->corpses = visits->leanTos = 0;
        visits->extraPieces = 0;
    }
    if (record) {
        std::array<uint8_t, 0x168>& r = *record;
        r[0x30] = 0;
        r[0x3d] = 0xff;
        std::fill(r.begin() + 0x70, r.begin() + 0x88, uint8_t(0xff));  // the town row past the model's 48 slots
        r[0x88] = 1;
        r[0xe1] = 0;
        std::fill(r.begin() + 0xe4, r.begin() + 0xe8, uint8_t(0));
        std::fill(r.begin() + 0xf0, r.end(), uint8_t(0));  // the AI block (its bytes outside the model too)
    }
    p.heroCount = 0;
    p.currentHero = -1;
    p.currentTown = 0;
    p.shipyards.clear();
    p.tavernHeroes = {-1, -1};
    p.aiType = 0;
    p.income = {};  // the AI block (+0xf0..+0x167) is zeroed whole: its production row, values, average
    p.aiResourceValue = {};
    p.aiAverageResourceValue = 0;
    p.aiTurnValueOfAvgArtifact = 0;
    p.heroes.fill(-1);
    towns.count = 0;
    p.townCount = 0;
    towns.towns.fill(-1);
    p.human = 0;
    p.combinations = 0;
    // clearNetInfo: strcpy of the default name (the bytes after its terminator keep their values), the DirectPlay id 0.
    if (defaultName)
        for (size_t i = 0; i < p.name.size(); ++i) {
            p.name[i] = defaultName[i];
            if (!defaultName[i]) break;
        }
    if (record) std::fill(record->begin() + 0xc8, record->begin() + 0xcc, uint8_t(0));
}

// playerData::playerData GOG 0x4b9df0: the members' constructors (the shipyard vector); playerData::init sets the
// fields.
PlayerState::PlayerState() {}

void ClearEventRecords(std::vector<ShroudRecord>& records) { records.clear(); }

bool InitRandomArtifacts(const RandomObjectsContext& ctx) {
    ArtifactFlags& used = *ctx.randomArtifacts;
    used = *ctx.artifactBanned;
    MapBody& m = *ctx.body;
    for (int32_t z = 0; z < int32_t(m.underground) + 1; ++z)
        for (int32_t x = 0; x < ctx.mapWidth; ++x)
            for (int32_t y = 0; y < ctx.mapHeight; ++y) {
                const MapCell* c = CellAt(m, CellIndex(m, x, y, z));
                if (!c) return false;
                if (c->objectType != kArtifact || !(c->flags & kEntrance)) continue;
                const int32_t artifact = c->objectSubtype;  // MOVSX: game+0x4e224 + subtype
                if (artifact < 0 || artifact >= game::kArtifactCount) {
                    constexpr int64_t kGameArtifactUsed = 0x4e224;
                    if (!ctx.scenario) return false;
                    bool discard = false;
                    uint8_t* b = GameTailByte(*ctx.scenario, ctx.tail, kGameArtifactUsed + artifact, &discard);
                    if (discard) continue;  // the sign vector's allocator byte: read by nothing
                    if (!b) return false;
                    *b = 1;
                    continue;
                }
                used[size_t(artifact)] = 1;
            }
    return true;
}

std::optional<int32_t> RandomArtifactOfLevel(int32_t level, const RandomObjectsContext& ctx) {
    const std::vector<game::ArtifactInfo>& arts = *ctx.artifacts;
    if (arts.size() < size_t(game::kArtifactCount)) return std::nullopt;
    ArtifactFlags& used = *ctx.randomArtifacts;
    const ArtifactFlags& banned = *ctx.artifactBanned;
    int32_t count = 0;
    for (;;) {
        count = 0;
        for (size_t i = 0; i < size_t(game::kArtifactCount); ++i)
            if (OfLevel(arts[i], level) && !used[i]) ++count;
        if (count != 0) break;
        // All of them used: they become available again, except the banned ones.
        int32_t freed = 0;
        for (size_t i = 0; i < size_t(game::kArtifactCount); ++i) {
            if (!OfLevel(arts[i], level)) continue;
            used[i] = banned[i];
            if (!banned[i]) ++freed;
        }
        if (freed < 1) {
            if (level == kArtClassAll) return std::nullopt;  // the original loops forever
            level = kArtClassAll;
        }
    }
    const int32_t pick = ctx.rng->Range(0, count - 1);
    int32_t seen = 0;
    size_t i = 0;
    for (; i < size_t(game::kArtifactCount); ++i) {
        if (!OfLevel(arts[i], level) || used[i]) continue;
        if (seen == pick) break;
        ++seen;
    }
    used[i] = 1;  // i < 144: pick < count
    return int32_t(i);
}

std::optional<int32_t> RandomMonster(int32_t minLevel, int32_t maxLevel, const RandomObjectsContext& ctx) {
    const std::vector<game::CreatureInfo>& creatures = *ctx.creatures;
    if (creatures.size() < size_t(kRandomPool)) return std::nullopt;
    std::bitset<kRandomPool> pool;
    pool.set();
    if (ctx.mapKind == 0) {
        for (int32_t i = kFirstConfluxCreature; i < kRandomPool; ++i) pool.reset(size_t(i));  // RoE: no Conflux, no neutral upgrades
    } else {
        for (int32_t i = kFirstExcludedNeutral; i <= kLastExcludedNeutral; ++i) pool.reset(size_t(i));
        if (ctx.campaign && ctx.bigCampaignIndex >= 13)
            for (int32_t i : {118, 119, 120, 121, 123, 125, 127, 129, 130, 131}) pool.reset(size_t(i));
    }
    for (int32_t i = 0; i < kRandomPool; ++i) {
        const int32_t level = creatures[size_t(i)].level;
        if (level < minLevel || level > maxLevel) pool.reset(size_t(i));
    }
    int32_t pick = ctx.rng->Range(0, int32_t(pool.count()) - 1);
    for (int32_t i = 0; i < kRandomPool; ++i) {
        if (!pool.test(size_t(i))) continue;
        if (pick == 0) return i;
        --pick;
    }
    return std::nullopt;  // bitset<145>::test(145) throws std::out_of_range
}

namespace {
// ADV-F11a: n bytes (little-endian) at +off of hero record `id` past the 156 records, over the game's tail.
std::optional<uint32_t> PastHeroField(ScenarioState* scenario, const ScenarioTail& tail, uint32_t id, uint32_t off,
                                      int n) {
    if (!scenario) return std::nullopt;
    constexpr int64_t kGameHeroes = 0x21620;
    const int64_t at = kGameHeroes + int64_t(id) * int64_t(game::kHeroStateSize) + int64_t(off);
    uint32_t v = 0;
    for (int k = 0; k < n; ++k) {
        const uint8_t* b = GameTailByte(*scenario, tail, at + k);
        if (!b) return std::nullopt;
        v |= uint32_t(*b) << (8 * k);
    }
    return v;
}
}  // namespace

std::optional<int32_t> CellObjectType(const MapCell& c, const MapObjects& s,
                                      const std::vector<game::HeroState>* heroes, ScenarioState* scenario,
                                      const ScenarioTail& tail) {
    if (c.objectType == kHero) {
        if (heroes && c.setup >= heroes->size() && scenario) {  // isVisible +0x06, objectTypeUnder +0x0c
            const std::optional<uint32_t> visible = PastHeroField(scenario, tail, c.setup, 0x06, 1);
            if (!visible) return std::nullopt;
            if (!*visible) return 0;
            const std::optional<uint32_t> under = PastHeroField(scenario, tail, c.setup, 0x0c, 4);
            if (!under) return std::nullopt;
            return int32_t(*under);
        }
        if (!heroes || c.setup >= heroes->size()) return std::nullopt;
        const game::HeroState& h = (*heroes)[c.setup];
        return h.isVisible ? h.objectTypeUnder : 0;
    }
    if (c.objectType == kBoat) {
        if (c.setup >= s.boats.size()) return std::nullopt;
        const Boat& b = s.boats[c.setup];
        return b.obscuring ? b.cellObjectType : 0;
    }
    return c.objectType;
}

std::optional<uint32_t> CellObjectData(const MapCell& c, const MapObjects& s,
                                       const std::vector<game::HeroState>* heroes, ScenarioState* scenario,
                                       const ScenarioTail& tail) {
    if (c.objectType == kHero) {
        if (heroes && c.setup >= heroes->size() && scenario)  // objectBelowSetup +0x14
            return PastHeroField(scenario, tail, c.setup, 0x14, 4);
        if (!heroes || c.setup >= heroes->size()) return std::nullopt;
        return (*heroes)[c.setup].objectBelowSetup;
    }
    if (c.objectType == kBoat) {
        if (c.setup >= s.boats.size()) return std::nullopt;
        return s.boats[c.setup].cellSetup;
    }
    return c.setup;
}

// NewfullMap::findObjectType GOG 0x505ea0 (type, extra): the last template of the type's library list whose subtype is
// `extra`. nullptr where the original's search runs out: it then returns entry −1 (the 0x40 bytes before the list).
const ObjectTemplate* FindObjectType(const ObjectLibrary& library, int32_t type, int32_t extra) {
    const std::vector<ObjectTemplate>& list = library[size_t(type)];
    size_t i = list.size();
    while (i-- > 0)
        if (list[i].subtype == extra) return &list[i];
    return nullptr;
}

int RefreshMapItemAppearance(MapCell& c, MapObjects& s, const RandomObjectsContext& ctx) {
    // MOVSX; SoD_SP's direct write 0x4c9662 makes it MOVZX.
    const int32_t index = mod::SodSpLoaded() ? int32_t(uint16_t(c.drawnObject)) : int32_t(int16_t(c.drawnObject));
    if (index < 0 || size_t(index) >= s.objects.size()) return kNotReproduced;
    MapObject& o = s.objects[size_t(index)];
    if (o.templateIndex >= s.templates.size()) return kNotReproduced;
    {
        const ObjectTemplate copy = s.templates[o.templateIndex];  // AddObjectAttribute(end, 1, &template)
        s.templates.push_back(copy);
    }
    if (!(c.flags & kEntrance)) return kNotReproduced;  // the name is copied from an uninitialized buffer
    const std::optional<int32_t> type = CellObjectType(c, s, ctx.heroes, ctx.scenario, ctx.tail);
    if (!type) return kNotReproduced;
    int32_t newType = *type;
    const int32_t subtype = c.objectSubtype;  // MOVSX
    std::string name;
    switch (*type) {
    case kArtifact: {
        char buf[100];
        int32_t number = subtype;
        if (mod::SodSpLoaded() && mod::SodSpRelicFlag()) {
            // SoD_SP's LoHook 0x4c9700 (handler 0x100100b0) after a relic roll above 127: the flag cleared, the id
            // + 1, and from that id's "ava%04d.msk" (PointToSpriteResource, no default.msk) 2 bytes skipped, then 6
            // into the new template's colors (+0x14) and 6 into its shadow (+0x24), their low 48 bits.
            mod::SodSpRelicFlag() = false;
            ++number;
            if (!ctx.resources || !ctx.resources->lods) return kNotReproduced;
            char msk[32];
            std::snprintf(msk, sizeof msk, "ava%04d.msk", number);
            int entry = -1;
            const int lod = ctx.resources->lods->Find(ctx.resources->mode, res::LodList::Sprites, msk, &entry);
            if (lod >= 0) {
                std::vector<uint8_t> m;
                if (!ctx.resources->lods->Lod(lod).ReadStream(entry, kMaskBytes, m)) return kNotReproduced;
                ObjectTemplate& nt = s.templates.back();
                std::memcpy(&nt.colors, &m[2], 6);
                std::memcpy(&nt.shadow, &m[8], 6);
            }
        }
        std::snprintf(buf, sizeof buf, "ava%04d.def", number);
        name = buf;
        break;
    }
    case kMonster:
    case kRandomMonster: {
        if (!ctx.library) return kNotReproduced;
        const ObjectTemplate* found = FindObjectType(*ctx.library, kMonster, subtype);
        if (!found) return kNotReproduced;  // entry −1
        name = found->defName.c_str();  // strcpy into the 100-byte buffer
        if (name.size() >= 100) return kNotReproduced;
        newType = kMonster;
        c.objectType = kMonster;
        break;
    }
    case kRandomTown:
    case kTown: {
        const std::optional<uint32_t> town = CellObjectData(c, s, ctx.heroes, ctx.scenario, ctx.tail);
        // −1: a NULL town; another index outside the vector reads past it.
        if (!town || !ctx.towns || int32_t(*town) < 0 || size_t(int32_t(*town)) >= ctx.towns->size())
            return kNotReproduced;
        if (subtype < 0 || subtype >= game::kTownTypeCount) return kNotReproduced;  // read past the table
        static constexpr const char* const* kTables[3] = {kTownDefs, kFortDefs, kCapitolDefs};
        name = kTables[game::TownMapArt((*ctx.towns)[size_t(int32_t(*town))])][subtype];
        break;
    }
    case kResource:
        if (subtype < 0 || subtype >= game::kResourceCount) return kNotReproduced;
        name = kResourceDefs[subtype];
        break;
    default:
        return kNotReproduced;
    }
    ObjectTemplate& t = s.templates.back();
    const int32_t oldType = t.type;
    t.defName = name;
    t.type = newType;
    t.subtype = subtype;
    s.templateDefs.push_back(res::LoadDef(*ctx.resources, t.defName.c_str()));

    // The template's cells (rows from the bottom, columns from the right) inside the map.
    MapBody& m = *ctx.body;
    PlaceContext pctx;
    pctx.body = &m;
    pctx.mapWidth = ctx.mapWidth;
    pctx.mapHeight = ctx.mapHeight;
    pctx.heroes = ctx.heroes;
    pctx.heroCell = ctx.heroCell;
    const uint16_t last = uint16_t(s.templates.size() - 1);
    for (int32_t dy = 0; dy < int8_t(t.height); ++dy) {
        if (o.y - dy < 0 || o.y - dy >= ctx.mapHeight) continue;
        for (int32_t dx = 0; dx < int8_t(t.width); ++dx) {
            if (o.x - dx < 0 || o.x - dx >= ctx.mapWidth) continue;
            MapCell* cell = CellAt(m, CellIndex(m, o.x - dx, o.y - dy, o.z));
            if (!cell) return kNotReproduced;
            for (const ObjectDraw& d : cell->draws) {
                if (d.object != uint16_t(index)) continue;
                o.templateIndex = last;
                if (cell->objectType == oldType && !(cell->flags & kEntrance)) cell->objectType = newType;
            }
            if (CalculateCellExtra(*cell, 0, s, pctx) != 0) return kNotReproduced;
        }
    }
    return 0;
}

int ProcessRandomObjects(MapObjects& s, const RandomObjectsContext& ctx) {
    MapBody& m = *ctx.body;
    for (int32_t z = 0; z < int32_t(m.underground) + 1; ++z)
        for (int32_t y = 0; y < ctx.mapHeight; ++y)
            for (int32_t x = 0; x < ctx.mapWidth; ++x) {
                MapCell* c = CellAt(m, CellIndex(m, x, y, z));
                if (!c) return kNotReproduced;
                if (!(c->flags & kEntrance)) continue;
                std::optional<int32_t> subtype;
                auto artifact = [&](int32_t level) {
                    c->objectType = kArtifact;
                    subtype = RandomArtifactOfLevel(level, ctx);
                };
                auto monster = [&](int32_t minLevel, int32_t maxLevel) {
                    c->objectType = kMonster;
                    subtype = RandomMonster(minLevel, maxLevel, ctx);
                };
                switch (c->objectType) {
                case Raw(O::RandomArt): artifact(kArtClassAnyButRelic); break;
                case Raw(O::RandomTreasureArt): artifact(kArtClassTreasure); break;
                case Raw(O::RandomMinorArt): artifact(kArtClassMinor); break;
                case Raw(O::RandomMajorArt): artifact(kArtClassMajor); break;
                case Raw(O::RandomRelicArt):
                    artifact(kArtClassRelic);
                    // SoD_SP's HiHook 0x4c9c07 on this getRandomArtifactId(0x10) call.
                    if (mod::SodSpLoaded() && subtype && *subtype > 0x7f) mod::SodSpRelicFlag() = true;
                    break;
                case Raw(O::RandomMonster): monster(0, 6); break;  // creature levels 0..6
                case Raw(O::RandomMonsterL1): monster(0, 0); break;
                case Raw(O::RandomMonsterL2): monster(1, 1); break;
                case Raw(O::RandomMonsterL3): monster(2, 2); break;
                case Raw(O::RandomMonsterL4): monster(3, 3); break;
                case Raw(O::RandomMonsterL5): monster(4, 4); break;
                case Raw(O::RandomMonsterL6): monster(5, 5); break;
                case Raw(O::RandomMonsterL7): monster(6, 6); break;
                case Raw(O::RandomResource):
                    c->objectType = kResource;
                    subtype = ctx.rng->Range(0, game::kResourceCount - 1);
                    break;
                default:
                    continue;
                }
                if (!subtype) return kNotReproduced;
                c->objectSubtype = int16_t(*subtype);
                if (RefreshMapItemAppearance(*c, s, ctx) != 0) return kNotReproduced;
            }
    return 0;
}

}  // namespace h3::map
