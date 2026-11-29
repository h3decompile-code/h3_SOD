#include "h3/map/h3m_resolve.h"

#include "h3/game/adventure_data.h"
#include "h3/game/town_data.h"
#include "h3/map/h3m_towns.h"
#include "h3/map/map_ids.h"

namespace h3::map {

namespace {
constexpr int32_t kGenerator1 = content::Raw(content::ObjectType::CreatureGenerator1);
constexpr int32_t kGenerator4 = content::Raw(content::ObjectType::CreatureGenerator4);
constexpr int32_t kGolemFactory = 1;  // CreatureGenerator4's subtype of the golem factory (homm3-decomp)
constexpr int32_t kStoneGolem = content::Raw(content::CreatureId::StoneGolem);
}  // namespace

int SetObjectType(MapObject& o, int32_t type, int32_t subtype, int32_t terrain, MapObjects& s, ObjectLibrary& library,
                  res::ResourceContext& rc) {
    if (type < 0 || type >= game::kObjectTypeCount) return kNotReproduced;
    std::vector<ObjectTemplate>& list = library[size_t(type)];
    size_t j = list.size();
    for (;;) {
        if (j == 0) return kNotReproduced;  // entry −1
        --j;
        if (list[j].subtype != subtype) continue;
        if (terrain == -1) break;
        if (uint32_t(terrain) >= uint32_t(content::IdTraits<content::Terrain>::kOriginalCount))
            return kNotReproduced;  // std::bitset<10>::test throws
        if ((list[j].terrains >> terrain) & 1) break;
    }
    ObjectTemplate& t = list[j];
    if (int16_t(t.index) < 0) {  // not used by the map yet
        t.index = uint16_t(s.templates.size());
        s.templates.push_back(t);
        s.templateDefs.push_back(res::LoadDef(rc, t.defName.c_str()));
    }
    o.templateIndex = t.index;
    return 0;
}

int ResolveRandomDwellings(MapObjects& s, ObjectLibrary& library, res::ResourceContext& rc, const ObjectReadContext& base) {
    ObjectReadContext ctx = base;
    ctx.templates = &s.templates;
    for (const RandomDwelling& rd : s.randomDwellings) {
        int32_t faction;
        if (rd.town != 0) {
            size_t k = s.townSetups.size();
            while (k != 0 && int32_t(s.townSetups[k - 1].id) != rd.town) --k;
            if (k == 0) return kNotReproduced;  // reads the setup before the list
            faction = s.townSetups[k - 1].type;
        } else {
            faction = PickAlignment(uint32_t(int32_t(int16_t(rd.factions))), false, *ctx.rng);
        }
        const int32_t level = ctx.rng->Range(int8_t(rd.minLevel), int8_t(rd.maxLevel));
        const int32_t cell = faction * game::kTownCreatureCount + level;  // flat, as the original indexes the table
        if (cell < 0 || cell >= game::kTownTypeCount * game::kTownCreatureCount) return kNotReproduced;
        const int32_t creature = game::kTownCreatures[cell / game::kTownCreatureCount][cell % game::kTownCreatureCount];
        MapObject& o = s.objects[rd.object];
        Dwelling d;
        if (creature == kStoneGolem) {
            if (SetObjectType(o, kGenerator4, kGolemFactory, -1, s, library, rc) != 0) return kNotReproduced;
            d.type = kGenerator4;
            d.subtype = kGolemFactory;
        } else {
            int32_t k = game::kDwellingSubtypeCount - 1;
            while (k >= 0 && game::kDwellingCreatures[k] != creature) --k;
            if (k < 0) continue;  // no dwelling of that creature: the object stays as it is
            if (SetObjectType(o, kGenerator1, k, -1, s, library, rc) != 0) return kNotReproduced;
            d.type = kGenerator1;
            d.subtype = uint8_t(k);
        }
        // Move right past the bottom-row cells (counted from the right) that are passable and not entrances.
        const ObjectTemplate& t = s.templates[o.templateIndex];
        int k = 0;
        for (; k < int8_t(t.width); ++k) {
            if (k >= kTemplateMaskCells) return kNotReproduced;  // std::bitset<48>::test throws
            const int bit = kTemplateMaskCells - 1 - k;
            if (!((t.passability >> bit) & 1) || ((t.entrances >> bit) & 1)) break;
        }
        o.x = uint8_t(o.x + k);
        int32_t x, y;
        if (!FindTrigger(o, t, ctx, x, y)) return kNotReproduced;
        d.x = uint8_t(x);
        d.y = uint8_t(y);
        d.z = o.z;
        if (InitDwelling(d, int8_t(rd.owner), ctx) == kNotReproduced) return kNotReproduced;
        s.dwellings.push_back(d);
        o.setup = uint32_t(s.dwellings.size() - 1);
    }
    return 0;
}

}  // namespace h3::map
