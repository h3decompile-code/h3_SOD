#include "h3/map/h3m_load.h"

#include "h3/map/h3m_place.h"
#include "h3/map/h3m_resolve.h"

namespace h3::map {

FullMap::FullMap() = default;
FullMap::~FullMap() = default;

int ReadFullMap(MapFile& f, int32_t size, uint8_t underground, int32_t version, FullMap& m, FullMapReadContext& ctx) {
    // init: the quests of +B0 are deleted, then fresh cells.
    m.objects.quests.clear();
    if (!InitMapBody(m.body, size, underground)) return kNotReproduced;
    if (ReadMapLayer(f, m.body, 0) < 0) return -1;
    if (underground && ReadMapLayer(f, m.body, 1) < 0) return -1;
    if (ctx.progress) ctx.progress();

    // The lists of the previous map (+20, the template DEFs, is rebuilt by readMapObjects).
    MapObjects& s = m.objects;
    s.templates.clear();
    s.objects.clear();
    s.randomDwellings.clear();
    s.treasures.clear();
    s.monsterMessages.clear();
    s.blackBoxes.clear();
    s.seerHuts.clear();
    s.questGuards.clear();
    m.events.clear();
    s.townEvents.clear();
    s.placeholders.clear();
    s.townSetups.clear();
    s.signs.clear();
    s.mines.clear();
    s.dwellings.clear();
    s.garrisons.clear();
    s.boats.clear();

    ObjectReadContext& octx = ctx.objects.objects;
    octx.version = version;
    octx.body = &m.body;
    if (ctx.library) ctx.objects.rebuildIndex = [&] { return RebuildObjectTypeIndex(s.templates, *ctx.library); };
    int r = ReadMapObjects(f, s, ctx.objects);
    if (r == kNotReproduced || r == kObjectNotPorted) return kNotReproduced;
    if (r < 0) return -1;
    r = ReadTimedEvents(f, m.events, version, octx.filePointer);
    if (r == kNotReproduced) return r;
    if (r < 0) return -1;

    if (!ctx.library) return kNotReproduced;  // setObjectType needs the library
    octx.templates = &s.templates;
    if (ResolveRandomDwellings(s, *ctx.library, *ctx.objects.resources, octx) == kNotReproduced) return kNotReproduced;
    PlaceContext pctx;
    pctx.body = &m.body;
    pctx.mapWidth = octx.mapWidth;
    pctx.mapHeight = octx.mapHeight;
    if (PlaceObjects(s, pctx) == kNotReproduced) return kNotReproduced;
    return 0;
}

int LoadMap(MapFile& f, LoadedMap& m, LoadMapContext& ctx) {
    const ScenarioResult sr = ReadScenario(f, m.header, m.scenario, ctx.scenario);
    if (sr == ScenarioResult::Unsupported) return kNotReproduced;
    if (sr == ScenarioResult::Failed) return -1;
    m.map.objects.monsterIds.clear();  // §3.6 (with the monoliths)

    ObjectReadContext& octx = ctx.map.objects.objects;
    octx.mapWidth = octx.mapHeight = m.header.Size();  // globals 0x6783c8, 0x6783cc
    octx.scenario = &m.scenario;
    octx.header = &m.header;
    octx.writableHeader = &m.header;
    octx.artifactBanned = &m.scenario.artifactBanned;
    octx.tail = ctx.scenario.tail;
    return ReadFullMap(f, m.header.Size(), m.header.U8(0x1C), m.header.Version(), m.map, ctx.map);
}

}  // namespace h3::map
