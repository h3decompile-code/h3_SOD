#include "h3/mod/sodsp_adventure.h"

#include "h3/mod/options.h"

namespace h3::mod {

namespace {
constexpr int32_t kHeroObject = 0x22;
constexpr int32_t kWhirlpoolObject = 0x6f;
constexpr uint32_t kEntrance = 0x1000;  // +0x0c: the object's entrance (m_isTrigger)
}  // namespace

int WogLithExits(const map::MapBody& body, const std::vector<game::HeroState>* heroes, int64_t source,
                 int32_t cellType, bool whirlpoolsToo, std::vector<uint32_t>& exits) {
    exits.clear();
    if (!SodSpLoaded() || Multiplayer() || (!whirlpoolsToo && cellType == kWhirlpoolObject)) return 0;
    if (source < 0 || source >= int64_t(body.cells.size())) return kWogLithBad;
    const map::MapCell& from = body.cells[size_t(source)];
    const int16_t subtype = from.objectSubtype;
    if (subtype <= 7) return 0;
    // FUN_10014dc0: the cells walked in index order from the first, the point built from the counters.
    const int32_t size = body.size;
    size_t i = 0;
    for (int32_t z = 0; z <= int32_t(body.underground); ++z)
        for (int32_t y = 0; y < size; ++y)
            for (int32_t x = 0; x < size; ++x, ++i) {
                if (i >= body.cells.size()) return kWogLithBad;
                const map::MapCell& c = body.cells[i];
                if (i == size_t(source) || !(c.flags & kEntrance)) continue;
                bool take = int16_t(c.objectType) == int16_t(cellType) && c.objectSubtype == subtype;
                if (!take && int16_t(c.objectType) == kHeroObject && c.setup != 0xffffffffu) {
                    // H3Main::GetHero 0x4317d0: -1 gives NULL, any other id is read unchecked (before the subtype).
                    if (!heroes || c.setup >= heroes->size()) return kWogLithBad;
                    take = (*heroes)[c.setup].objectTypeUnder == cellType && c.objectSubtype == subtype;
                }
                if (take)
                    exits.push_back(((uint32_t(z & 1) << 10 | (uint32_t(y) & 0x3ff)) << 16) | (uint32_t(x) & 0x3ff));
            }
    NoteChange("SoD_SP: WoG monolith exits");
    return 1;
}

}  // namespace h3::mod
