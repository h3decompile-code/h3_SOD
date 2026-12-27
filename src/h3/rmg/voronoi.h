#pragma once
// The random map generator's Voronoi subdivision of zone sites: a quad-edge Delaunay triangulation (Guibas-Stolfi,
// Graphics Gems IV) with integer arithmetic. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg_voronoi.cpp); ENG HD
// (RUS) in parentheses: TRmgVoronoi() 0x5fd010 (0x5fd3c0, 0x5fd7d0), ~TRmgVoronoi 0x5fd330 (0x5fd6e0), createEdge
// 0x5fd390, removeEdge 0x5fd5b0, locate 0x5fd6b0 (0x5fda60), addSite 0x5fd790 (0x5fdb40), buildVertices 0x5fdb40
// (0x5fdef0); TRmgHalfEdge 0x5fcef0/splice 0x5fcf60/detach 0x5fcfa0; getRmgPointOrientation 0x5fdae0;
// TRmgVector::length 0x5fceb0.
// TRmgHalfEdge is 0x24 bytes: site +0, zone +8, twin +0xc, next +0x10, previous +0x14, vertexComputed +0x18,
// vertex +0x1c. TRmgVoronoi: startingEdge +0, vector<TRmgHalfEdge*> edges +4 (allocation order matters: later
// passes walk it).
#include <cstdint>
#include <memory>
#include <vector>

namespace h3::rmg {

struct Zone;

struct Point {
    int32_t x = 0, y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Point& o) const { return !(*this == o); }
};

// The cross product of (second - first) and (third - first), int32 arithmetic.
int32_t Orientation(Point first, Point second, Point third);
// TRmgVector::length GOG 0x5fceb0: (int)sqrt((double)(x*x + y*y)).
int32_t VectorLength(int32_t x, int32_t y);

struct HalfEdge {
    Point site;
    Zone* zone = nullptr;
    HalfEdge* twin = nullptr;
    HalfEdge* next = nullptr;
    HalfEdge* previous = nullptr;
    uint8_t vertexComputed = 0;
    Point vertex{-1, -1};

    void Splice(HalfEdge* other);
    void Detach();
};

class Voronoi {
public:
    // TRmgVoronoi::TRmgVoronoi GOG 0x5fd010: the bounding square (-200,-200)..(400,400) split by a diagonal.
    Voronoi();
    HalfEdge* CreateEdge(Point first, Zone* firstZone, Point second, Zone* secondZone);
    HalfEdge* ConnectEdges(HalfEdge* first, HalfEdge* second);
    void RemoveEdge(HalfEdge* edge);
    HalfEdge* Locate(Point point);
    void AddSite(Point point, Zone* zone);
    void BuildVertices();

    HalfEdge* startingEdge = nullptr;
    std::vector<HalfEdge*> edges;  // owned (storage_ keeps them alive)

private:
    std::vector<std::unique_ptr<HalfEdge>> storage_;
};

}  // namespace h3::rmg
