#include "h3/adv/sodsp_find.h"

#include "h3/adv/adv_ids.h"
#include "h3/adv/pathfinder.h"
#include "h3/content/ids.h"
#include "h3/content/text.h"
#include "h3/ui/layout.h"
#include "h3/ui/message.h"

namespace h3::adv {

namespace {
using content::ObjectType;
using content::Raw;
constexpr int32_t kRelicPicture = 4;            // the artifacts' kinds: treasure, minor, major, then relics
constexpr int32_t kTreasureClass = 2, kRelicClass = 8;
constexpr int kKeyEscape = 0x01, kKeyUp = 0x48, kKeyRight = 0x4d, kKeyLeft = 0x4b, kKeyDown = 0x50;
constexpr int kBoxPlain = 1;
constexpr int kPlayerBits = 0x1f;
constexpr size_t kVisionBytes = 2;  // a cell of the vision map: one bit for each player in the first

size_t CellIndex(const map::MapBody& b, int32_t x, int32_t y, int32_t z) {
    return (size_t(z) * size_t(b.size) + size_t(y)) * size_t(b.size) + size_t(x);
}
bool Charted(const map::MapBody& b, size_t cell, int32_t player) {
    return cell * kVisionBytes < b.tileVision.size() && (b.tileVision[cell * kVisionBytes] & uint8_t(1u << (player & kPlayerBits)));
}

class Search {
public:
    Search(const SodSpFindWorld& world, mod::SodSpFind& search) : w(world), find(search) {}

    bool Matches(const map::MapCell& c) {
        const int32_t type = int16_t(c.objectType);
        if (type == find.type && ((c.flags & cell_flag::kTrigger) || find.type == Raw(ObjectType::Event))) {
            if (find.type == Raw(ObjectType::CreatureGenerator1)) return DwellingOf(c.setup);
            if (find.type == Raw(ObjectType::Artifact)) return ArtifactClass(c.objectSubtype);
            return c.objectSubtype == find.subtype || find.subtype == -1;
        }
        // A hero stands on it. Its own subtype is compared, as the DLL does.
        if (type != Raw(ObjectType::Hero) || find.type == Raw(ObjectType::Hero)) return false;
        const int32_t id = int32_t(c.setup);
        if (id == -1) return false;  // game::getHero's null
        if (id < 0 || size_t(id) >= w.game->heroes.size()) return failed = true, false;
        const game::HeroState& h = w.game->heroes[size_t(id)];
        if (h.objectTypeUnder != find.type) return false;
        if (find.type == Raw(ObjectType::CreatureGenerator1)) return DwellingOf(h.objectBelowSetup);
        return c.objectSubtype == find.subtype || find.subtype == -1;
    }
    bool failed = false;

private:
    // A dwelling of the level `subtype` (0 the first), by its first creature.
    bool DwellingOf(uint32_t index) {
        const auto& dwellings = w.game->map.map.objects.dwellings;
        if (index >= dwellings.size()) return failed = true, false;
        const int32_t creature = dwellings[index].creatures[0];
        if (creature < 0 || size_t(creature) >= w.creatures->size()) return failed = true, false;
        return (*w.creatures)[size_t(creature)].level == find.subtype;
    }
    bool ArtifactClass(int32_t artifact) {
        if (artifact < 0 || size_t(artifact) >= w.artifacts->size()) return failed = true, false;
        const int32_t artClass = (*w.artifacts)[size_t(artifact)].artClass;
        return find.subtype < kRelicPicture ? artClass == kTreasureClass << (find.subtype & kPlayerBits) : artClass >= kRelicClass;
    }
    const SodSpFindWorld& w;
    mod::SodSpFind& find;
};
}  // namespace

std::optional<int32_t> SodSpFindObjects(const SodSpFindWorld& w, mod::SodSpFind& find) {
    const map::NewMapGame& g = *w.game;
    const map::MapBody& b = g.map.map.body;
    if (find.type == Raw(ObjectType::Grail)) {
        // The buried grail's place: with an uncharted cell only when the search is everywhere.
        if (!g.grail.present) return 0;
        const int32_t x = uint16_t(g.grail.x), y = uint16_t(g.grail.y), z = g.grail.z;
        if (!find.everywhere && !Charted(b, CellIndex(b, x, y, z), w.localPlayer)) return 0;
        find.found.push_back(MakePoint(x, y, z & 1));
        return 1;
    }
    Search search(w, find);
    int32_t n = 0;
    for (int32_t z = 0; z <= int32_t(b.underground); ++z)
        for (int32_t y = 0; y < w.mapSize; ++y)
            for (int32_t x = 0; x < w.mapSize; ++x) {
                const size_t at = CellIndex(b, x, y, z);
                if (at >= b.cells.size()) return std::nullopt;
                if (!find.everywhere && !Charted(b, at, w.localPlayer)) continue;
                const bool match = search.Matches(b.cells[at]);
                if (search.failed) return std::nullopt;
                if (!match) continue;
                find.found.push_back(MakePoint(x, y, z));
                ++n;
            }
    return n;
}

void SodSpShowFound(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host) {
    const mod::SodSpFind& find = mod::SodSpSessionState().find;
    if (find.at < 0 || size_t(find.at) >= find.found.size()) return;
    const uint32_t point = find.found[size_t(find.at)];
    const int x = int(point & kPointXMask), y = int(point >> kPointYShift & kPointCoordBits), z = int(point >> 26 & 1);
    map::MapBody& b = w.game->map.map.body;
    const size_t cell = CellIndex(b, x, y, z);
    if (cell * kVisionBytes < b.tileVision.size()) b.tileVision[cell * kVisionBytes] |= uint8_t(1u << (w.localPlayer & kPlayerBits));
    if (x >= w.mapWidth || y >= w.mapWidth) return;
    const int cx = ui::Layout().viewCX, cy = ui::Layout().viewCY;
    const uint32_t was = s.radarOrigin;
    host.DemobilizeCurrHero(false, false);
    s.radarOrigin = MakePoint(x - cx, y - cy, z);
    host.RedrawAdvScreen(1, 0);
    // The cell under the pointer moves with the map.
    const uint32_t hover = s.lastMapHover;
    s.lastMapHover = MakePoint(int(hover - was) - cx + x, int(hover >> kPointYShift) - int(was >> kPointYShift & kPointCoordBits) - cy + y, z);
}

void SodSpFindOnMap(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host) {
    if (mod::SodSpFeature(mod::kFeatureNoFindMe)) return;
    mod::SodSpFind& find = mod::SodSpSessionState().find;
    if (find.tellNone == -1) find.tellNone = 1;
    find.End();
    std::string name;  // what is looked for, in the messages
    const std::optional<int32_t> n = host.SodSpFind(find, name);
    if (!n) return;
    find.count = *n;
    const auto say = [&](const std::string& text) { host.NormalDialog(text.c_str(), kBoxPlain); };
    const auto fill = [](std::string text, const std::string& mark, const std::string& value) {
        const size_t at = text.find(mark);
        return at == std::string::npos ? text : text.replace(at, mark.size(), value);
    };
    if (find.count == 0) {
        if (find.tellNone) say(fill(content::CoreGameText("sodsp.find.none"), "%s", name));
        return;
    }
    say(fill(fill(content::CoreGameText("sodsp.find.found"), "%d", std::to_string(find.count)), "%s", name));
    find.browsing = true;
    SodSpShowFound(s, w, host);
    if (find.count == 1) {
        say(content::CoreGameText("sodsp.find.stop"));
        find.End();
    }
}

bool SodSpBrowseKey(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int key) {
    mod::SodSpFind& find = mod::SodSpSessionState().find;
    if (!find.browsing) return false;
    switch (key) {
    case kKeyEscape:
        host.NormalDialog(content::CoreGameText("sodsp.find.stop").c_str(), kBoxPlain);
        find.End();
        return true;
    case kKeyUp:
    case kKeyRight:
        if (++find.at >= find.count) find.at = 0;
        break;
    case kKeyLeft:
    case kKeyDown:
        if (--find.at < 0) find.at = find.count - 1;
        break;
    default: return false;
    }
    SodSpShowFound(s, w, host);
    return true;
}

}  // namespace h3::adv
