// RMG Voronoi diff test (h3/rmg/voronoi.h): the image's TRmgVoronoi and the port get the same random zone sites
// (duplicates, collinear rows and points on existing edges included), then buildVertices. Compared: the edge vector in
// order — site, zone, twin/next/previous as indices, the vertex flag and vertex — and the starting edge.
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/rmg/voronoi.h"
#include "test.h"

namespace {
namespace a {
constexpr ref::Addr kCtor = {0x5fd3c0, 0x5fd7d0};      // thiscall(this)
constexpr ref::Addr kDtor = {0x5fd6e0, 0x5fdaf0};      // thiscall(this)
constexpr ref::Addr kAddSite = {0x5fdb40, 0x5fdf50};   // thiscall(this, x, y, zone)
constexpr ref::Addr kBuild = {0x5fdef0, 0x5fe300};     // thiscall(this)
}  // namespace a

template <class T>
T Get(uint32_t base, uint32_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(base + off)), sizeof v);
    return v;
}

struct Edge {
    int x, y, zone, twin, next, previous, computed, vx, vy;
    bool operator==(const Edge& o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
};

std::vector<Edge> Theirs(const uint8_t* v, int& start, const std::map<uint32_t, int>& zoneIds) {
    const uint32_t first = Get<uint32_t>(uint32_t(uintptr_t(v)), 8), last = Get<uint32_t>(uint32_t(uintptr_t(v)), 12);
    std::map<uint32_t, int> index;
    for (uint32_t p = first; p < last; p += 4) index[Get<uint32_t>(p, 0)] = int((p - first) / 4);
    auto idx = [&](uint32_t e) { auto it = index.find(e); return it == index.end() ? -2 : it->second; };
    std::vector<Edge> out;
    for (uint32_t p = first; p < last; p += 4) {
        const uint32_t e = Get<uint32_t>(p, 0);
        const uint32_t zone = Get<uint32_t>(e, 8);
        out.push_back({Get<int>(e, 0), Get<int>(e, 4), zone ? zoneIds.at(zone) : -1, idx(Get<uint32_t>(e, 0xc)),
                       idx(Get<uint32_t>(e, 0x10)), idx(Get<uint32_t>(e, 0x14)), Get<uint8_t>(e, 0x18),
                       Get<int>(e, 0x1c), Get<int>(e, 0x20)});
    }
    start = idx(Get<uint32_t>(uint32_t(uintptr_t(v)), 0));
    return out;
}

std::vector<Edge> Ours(const h3::rmg::Voronoi& v, int& start, const std::map<const h3::rmg::Zone*, int>& zoneIds) {
    std::map<const h3::rmg::HalfEdge*, int> index;
    for (size_t i = 0; i < v.edges.size(); ++i) index[v.edges[i]] = int(i);
    auto idx = [&](const h3::rmg::HalfEdge* e) { auto it = index.find(e); return it == index.end() ? -2 : it->second; };
    std::vector<Edge> out;
    for (const h3::rmg::HalfEdge* e : v.edges)
        out.push_back({e->site.x, e->site.y, e->zone ? zoneIds.at(e->zone) : -1, idx(e->twin), idx(e->next),
                       idx(e->previous), e->vertexComputed, e->vertex.x, e->vertex.y});
    start = idx(v.startingEdge);
    return out;
}

}  // namespace

TEST(Diff_RmgVoronoi) {
    std::mt19937 rng(77);
    const int cases = test::Cases(4000);
    int bad = 0;
    size_t sites = 0, edges = 0;
    // Zone identities: the image gets addresses inside this buffer, the port the same offsets as Zone pointers.
    static uint8_t zoneBlock[64];
    for (int n = 0; n < cases && bad < 5; ++n) {
        uint8_t image[0x14] = {};
        ref::CallThis<void>(a::kCtor, image);
        h3::rmg::Voronoi ours;
        std::map<uint32_t, int> theirZones;
        std::map<const h3::rmg::Zone*, int> ourZones;
        const int count = 1 + int(rng() % 24);
        const int span = rng() % 4 == 0 ? 8 : 200;  // small spans: many duplicates and collinear sites
        for (int i = 0; i < count; ++i) {
            int x, y;
            if (rng() % 6 == 0 && i) {  // a row of collinear sites
                x = int(rng() % span);
                y = 50;
            } else {
                x = int(rng() % span);
                y = int(rng() % span);
            }
            uint8_t* zone = zoneBlock + i;
            theirZones[uint32_t(uintptr_t(zone))] = i;
            ourZones[reinterpret_cast<const h3::rmg::Zone*>(zone)] = i;
            ref::CallThis<void>(a::kAddSite, image, x, y, uint32_t(uintptr_t(zone)));
            ours.AddSite({x, y}, reinterpret_cast<h3::rmg::Zone*>(zone));
        }
        ref::CallThis<void>(a::kBuild, image);
        ours.BuildVertices();
        int theirStart = 0, ourStart = 0;
        const std::vector<Edge> t = Theirs(image, theirStart, theirZones), o = Ours(ours, ourStart, ourZones);
        sites += size_t(count);
        edges += o.size();
        if ((t != o || theirStart != ourStart) && bad++ < 5) {
            std::string what = "case " + std::to_string(n) + ": " + std::to_string(t.size()) + " vs " +
                               std::to_string(o.size()) + " edges, start " + std::to_string(theirStart) + " vs " +
                               std::to_string(ourStart);
            for (size_t i = 0; i < t.size() && i < o.size(); ++i)
                if (!(t[i] == o[i])) {
                    const Edge& x = t[i];
                    const Edge& y = o[i];
                    what += "; edge " + std::to_string(i) + ": (" + std::to_string(x.x) + "," + std::to_string(x.y) +
                            ") z" + std::to_string(x.zone) + " t" + std::to_string(x.twin) + " n" + std::to_string(x.next) +
                            " p" + std::to_string(x.previous) + " v" + std::to_string(x.computed) + "(" +
                            std::to_string(x.vx) + "," + std::to_string(x.vy) + ") vs (" + std::to_string(y.x) + "," +
                            std::to_string(y.y) + ") z" + std::to_string(y.zone) + " t" + std::to_string(y.twin) + " n" +
                            std::to_string(y.next) + " p" + std::to_string(y.previous) + " v" + std::to_string(y.computed) +
                            "(" + std::to_string(y.vx) + "," + std::to_string(y.vy) + ")";
                    break;
                }
            test::Fail(__FILE__, __LINE__, what);
        }
        ref::CallThis<void>(a::kDtor, image);
    }
    std::printf("  %d diagrams, %zu sites, %zu edges\n", cases, sites, edges);
    CHECK_EQ(bad, 0);
}
