#include "h3/rmg/voronoi.h"

#include <cmath>
#include <utility>

namespace h3::rmg {

namespace {

// getRmgSquaredDistance GOG 0x5fdb10.
int32_t SquaredDistance(Point a, Point b) {
    const int32_t dy = a.y - b.y, dx = a.x - b.x;
    return dx * dx + dy * dy;
}

bool RightOf(Point point, const HalfEdge* edge) { return Orientation(edge->site, point, edge->twin->site) > 0; }

void Flip(HalfEdge* edge) {
    HalfEdge* previous = edge->previous;
    HalfEdge* twinPrevious = edge->twin->previous;
    edge->Detach();
    edge->zone = previous->twin->zone;
    edge->site = previous->twin->site;
    edge->twin->zone = twinPrevious->twin->zone;
    edge->twin->site = twinPrevious->twin->site;
    edge->Splice(previous->twin->previous);
    edge->twin->Splice(twinPrevious->twin->previous);
}

bool OnSegment(Point point, const HalfEdge* edge) {
    const Point opposite = edge->twin->site;
    const int32_t first = SquaredDistance(point, edge->site);
    const int32_t second = SquaredDistance(point, opposite);
    const int32_t length = SquaredDistance(edge->site, opposite);
    if (first > length || second > length) return false;
    const Point origin = edge->site;
    const int32_t dx = opposite.x - origin.x, dy = opposite.y - origin.y;
    const int32_t c = -(dy * origin.x - dx * origin.y);
    return dy * point.x - dx * point.y + c == 0;
}

// The squared norms are int32; the products and the sum are 64-bit.
bool InsideCircle(Point first, Point second, Point third, Point point) {
    const int32_t firstArea = Orientation(second, third, point);
    const int32_t secondArea = Orientation(first, third, point);
    const int32_t thirdArea = Orientation(first, second, point);
    const int32_t pointArea = Orientation(first, second, third);
    const int64_t d = int64_t(third.x * third.x + third.y * third.y) * thirdArea -
                      int64_t(second.x * second.x + second.y * second.y) * secondArea +
                      int64_t(first.x * first.x + first.y * first.y) * firstArea -
                      int64_t(point.x * point.x + point.y * point.y) * pointArea;
    return d > 0;
}

// computeRmgCircumcenter: origin + (axis + perpendicular * (secondSide . thirdSide) / (perpendicular . thirdSide)) / 2
// with integer vectors; the dot products take y first (the same value).
Point Circumcenter(Point third, Point origin, Point second) {
    // Inlined here: operator- GOG 0x5fdd40, TRmgVector::operator* GOG 0x5fdcd0, TRmgVector::operator/ GOG 0x5fdcf0,
    // Inlined here: TRmgVector::operator+ GOG 0x5fdcb0, operator+ GOG 0x5fdd20 (int components, signed division).
    const int32_t ax = second.x - origin.x, ay = second.y - origin.y;
    const int32_t px = -ay, py = ax;
    const int32_t sx = third.x - second.x, sy = third.y - second.y;
    const int32_t tx = origin.x - third.x, ty = origin.y - third.y;
    const int32_t scale = sy * ty + sx * tx;
    const int32_t divisor = py * ty + px * tx;
    const int32_t vx = (ax + (px * scale) / divisor) / 2;
    const int32_t vy = (ay + (py * scale) / divisor) / 2;
    return {origin.x + vx, origin.y + vy};
}

}  // namespace

// getRmgPointOrientation GOG 0x5fdae0: twice the signed area of the triangle.
int32_t Orientation(Point first, Point second, Point third) {
    return (second.x - first.x) * (third.y - first.y) - (second.y - first.y) * (third.x - first.x);
}

int32_t VectorLength(int32_t x, int32_t y) { return int32_t(std::sqrt(double(x * x + y * y))); }

void HalfEdge::Splice(HalfEdge* other) {
    std::swap(next->previous, other->next->previous);
    HalfEdge* n = next;
    next = other->next;
    other->next = n;
}

void HalfEdge::Detach() {
    HalfEdge* p = previous;
    HalfEdge* tp = twin->previous;
    Splice(p);
    twin->Splice(tp);
}

Voronoi::Voronoi() {
    // Inlined here: TRmgHalfEdge::TRmgHalfEdge GOG 0x5fcef0 (CreateEdge's make_unique<HalfEdge>: its initializers)
    const Point first{-200, -200}, second{400, -200}, third{400, 400}, fourth{-200, 400};
    HalfEdge* e1 = CreateEdge(first, nullptr, second, nullptr);
    HalfEdge* e2 = CreateEdge(second, nullptr, third, nullptr);
    HalfEdge* e3 = CreateEdge(third, nullptr, fourth, nullptr);
    HalfEdge* e4 = CreateEdge(fourth, nullptr, first, nullptr);
    e1->twin->Splice(e2);
    e2->twin->Splice(e3);
    e3->twin->Splice(e4);
    e4->twin->Splice(e1);
    ConnectEdges(e4, e3);
    startingEdge = e1;
}

// The edge is allocated first, then its twin (the twin is built inside the edge's constructor).
HalfEdge* Voronoi::CreateEdge(Point first, Zone* firstZone, Point second, Zone* secondZone) {
    auto edge = std::make_unique<HalfEdge>();
    auto twin = std::make_unique<HalfEdge>();
    edge->site = first;
    edge->zone = firstZone;
    edge->twin = twin.get();
    twin->site = second;
    twin->zone = secondZone;
    twin->twin = edge.get();
    for (HalfEdge* h : {edge.get(), twin.get()}) h->next = h->previous = h;
    HalfEdge* e = edge.get();
    edges.push_back(e);
    edges.push_back(twin.get());
    storage_.push_back(std::move(edge));
    storage_.push_back(std::move(twin));
    return e;
}

HalfEdge* Voronoi::ConnectEdges(HalfEdge* first, HalfEdge* second) {
    HalfEdge* edge = CreateEdge(first->twin->site, first->twin->zone, second->site, second->zone);
    edge->Splice(first->twin->previous);
    edge->twin->Splice(second);
    return edge;
}

void Voronoi::RemoveEdge(HalfEdge* edge) {
    // covers: TRmgHalfEdge::splice GOG 0x5fcf60 via HalfEdge::Detach -> HalfEdge::Splice
    edge->Detach();
    HalfEdge* twin = edge->twin;
    for (HalfEdge* h : {edge, twin}) {
        size_t i = 0;
        while (i < edges.size() && edges[i] != h) ++i;
        edges.erase(edges.begin() + ptrdiff_t(i));
    }
    for (HalfEdge* h : {edge, twin})
        for (auto it = storage_.begin(); it != storage_.end(); ++it)
            if (it->get() == h) {
                storage_.erase(it);
                break;
            }
}

HalfEdge* Voronoi::Locate(Point point) {
    HalfEdge* edge = startingEdge;
    for (;;) {
        if (point == edge->site) break;
        if (point == edge->twin->site) {
            edge = edge->twin;
            break;
        }
        if (RightOf(point, edge)) {
            edge = edge->twin;
        } else {
            HalfEdge* n = edge->next;
            if (!RightOf(point, n)) {
                edge = n;
                continue;
            }
            HalfEdge* p = edge->twin->previous->twin;
            if (RightOf(point, p)) break;
            edge = p;
        }
    }
    return edge;
}

void Voronoi::AddSite(Point point, Zone* zone) {
    HalfEdge* edge = Locate(point);
    if (point == edge->site || point == edge->twin->site) return;
    if (OnSegment(point, edge)) {
        edge = edge->previous;
        RemoveEdge(edge->next);
    }
    HalfEdge* base = CreateEdge(edge->site, edge->zone, point, zone);
    base->Splice(edge);
    startingEdge = base;
    do {
        base = ConnectEdges(edge, base->twin);
        edge = base->previous;
    } while (edge->twin->previous != startingEdge);
    for (;;) {
        HalfEdge* previous = edge->previous;
        if (RightOf(previous->twin->site, edge) &&
            InsideCircle(edge->site, previous->twin->site, edge->twin->site, point)) {
            Flip(edge);
            edge = edge->previous;
            continue;
        }
        if (edge->next == startingEdge) return;
        edge = edge->next->next->twin;
    }
}

void Voronoi::BuildVertices() {
    for (size_t i = 0; i < edges.size(); ++i) {
        HalfEdge* edge = edges[i];
        if (!edge->zone || edge->vertexComputed) continue;
        const Point position = Circumcenter(edge->next->twin->site, edge->site, edge->twin->site);
        for (int k = 0; k < 3; ++k) {
            edge->vertex = position;
            edge->vertexComputed = 1;
            edge = edge->next->twin;
        }
    }
}

}  // namespace h3::rmg
