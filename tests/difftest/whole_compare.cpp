#include "difftest/whole_compare.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>

#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "difftest/save_stand.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_randomize.h"
#include "h3/mod/options.h"
#include "h3/play/game_state.h"

namespace wholecmp {

using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {

// ---- The layout table ----

// Regions given back by CompareGame after a comparison (Recycle): a new region takes one, so its key and vectors
// keep their storage instead of a fresh allocation per region and comparison (thousands of comparisons per test).
// Per thread; only the storage is reused, every field is set again (reason cleared: allocated on its first use).
std::vector<Region>& SparePool() {
    thread_local std::vector<Region>* const p = new std::vector<Region>;
    return *p;
}
// Only small regions are kept (a region takes any spare one, so a kept large buffer would sit in a small region
// and the next large region would allocate again: memory grows), at most kSpareBytes in all; the large ones go
// back to the heap (the test exe's large-block cache, redzone.cpp).
constexpr size_t kSpareMax = 4096, kSpareBytes = size_t(64) << 20;
size_t& SpareBytes() {
    thread_local size_t n = 0;
    return n;
}
size_t Footprint(const Region& r) {
    return r.key.capacity() + r.bytes.capacity() + r.ignore.capacity() + 2 * r.reason.capacity();
}
Region SpareRegion() {
    std::vector<Region>& pool = SparePool();
    if (pool.empty()) return Region();
    Region r = std::move(pool.back());
    pool.pop_back();
    SpareBytes() -= Footprint(r);
    r.reason.clear();
    return r;
}
void Recycle(Flat& f) {
    std::vector<Region>& pool = SparePool();
    for (Region& r : f.regions) {
        const size_t n = Footprint(r);
        if (r.bytes.capacity() > kSpareMax || r.reason.capacity() > kSpareMax || SpareBytes() + n > kSpareBytes) continue;
        SpareBytes() += n;
        pool.push_back(std::move(r));
    }
    f.regions.clear();
    f.index.clear();
}

class Flattener;
using CustomFn = void (*)(Flattener& f, size_t region, size_t at, const uint8_t* slot, const std::string& key);
using PostFn = void (*)(Flattener& f, size_t region, size_t base, const uint8_t* rec);

enum class Kind : uint8_t {
    kSkip,    // not compared (reason)
    kMask,    // a word (size <= 4) compared under `keep` only (reason for the rest)
    kString,  // VC6 std::string: its length here, its characters a region
    kVector,  // VC6 vector: its count here, its elements a region (sub's records or raw elemSize bytes)
    kObject,  // a pointer to one object of sub: "present" here, the object a region
    kArray,   // count records of sub inline
    kCustom,  // fn
    kName,    // a name for messages only (compared as bytes)
};

struct Field {
    Kind kind;
    uint32_t off, size;
    const char* name;
    const Layout* sub = nullptr;
    uint32_t count = 0;  // kArray; kVector: the element size when sub is null
    uint32_t keep = 0;
    const char* reason = nullptr;
    CustomFn fn = nullptr;
};

}  // namespace

struct Layout {
    const char* name;
    uint32_t size;
    std::vector<Field> fields;
    PostFn post = nullptr;  // conditional exceptions of a record (after its fields)
    // Field names for messages from a table of the model (HeroFields, TownFields).
    std::string (*nameOf)(uint32_t off) = nullptr;
};

namespace {

bool NeedsKeys(const Layout& l) {
    for (const Field& f : l.fields)
        if (f.kind != Kind::kSkip && f.kind != Kind::kMask && f.kind != Kind::kName) return true;
    return false;
}

Field Skip(uint32_t off, uint32_t size, const char* name, const char* reason) {
    return {Kind::kSkip, off, size, name, nullptr, 0, 0, reason};
}
Field Mask(uint32_t off, uint32_t size, uint32_t keep, const char* name, const char* reason) {
    return {Kind::kMask, off, size, name, nullptr, 0, keep, reason};
}
Field Str(uint32_t off, const char* name) { return {Kind::kString, off, 16, name}; }
Field Vec(uint32_t off, const char* name, const Layout* sub) { return {Kind::kVector, off, 16, name, sub}; }
Field RawVec(uint32_t off, const char* name, uint32_t elem) { return {Kind::kVector, off, 16, name, nullptr, elem}; }
Field Obj(uint32_t off, const char* name, const Layout* sub) { return {Kind::kObject, off, 4, name, sub}; }
Field Arr(uint32_t off, uint32_t count, const char* name, const Layout* sub) {
    return {Kind::kArray, off, count * sub->size, name, sub, count};
}
Field Custom(uint32_t off, uint32_t size, const char* name, CustomFn fn) {
    return {Kind::kCustom, off, size, name, nullptr, 0, 0, nullptr, fn};
}
Field Name(uint32_t off, uint32_t size, const char* name) { return {Kind::kName, off, size, name}; }

// The reasons (exceptions), registered by text.
std::vector<std::string>& ReasonList() {
    static std::vector<std::string> r{""};
    return r;
}
// Region::reason is allocated with its first ignored byte (most regions have none: zero-filling it was ~5% of the
// visit tests' time).
void SetReason(Region& r, size_t at, uint16_t id) {
    if (r.reason.empty()) r.reason.assign(r.bytes.size(), 0);
    r.reason[at] = id;
}

uint16_t ReasonId(const char* text) {
    // The reasons are literals: by address first, the last few in a small cache (Ignore runs per field of every
    // record; the map lookup alone was ~5% of the visit tests' time).
    static const char* lastText[8] = {};
    static uint16_t lastId[8] = {};
    const size_t slot = (uintptr_t(text) >> 3) & 7;
    if (lastText[slot] == text) return lastId[slot];
    static std::map<const char*, uint16_t> byPointer;
    auto p = byPointer.find(text);
    if (p != byPointer.end()) {
        lastText[slot] = text;
        lastId[slot] = p->second;
        return p->second;
    }
    if (p != byPointer.end()) return p->second;
    static std::map<std::string, uint16_t> ids;
    auto it = ids.find(text);
    if (it != ids.end()) return byPointer[text] = it->second;
    ReasonList().push_back(text);
    const uint16_t id = uint16_t(ReasonList().size() - 1);
    ids[text] = id;
    byPointer[text] = id;
    return id;
}

constexpr const char* kContainer =
    "a VC6 container's allocator byte and pointers (the count is compared here, the contents as a region of their own)";
constexpr const char* kPastReadable =
    "past the readable memory: the object ends before its layout does and the next page is not committed";
constexpr const char* kPastQuest =
    "past the quest object: its class (by the vtable) is smaller than the layout's 0x60 bytes, the heap's next bytes";
constexpr const char* kPointer = "a pointer's value (the object it points to is compared as a region of its own)";
constexpr const char* kUnheld =
    "a byte neither the shared model nor the saved game holds (the mapping ToSaveState + ImageGame + PutUnsaved "
    "leaves it unwritten: padding, or a byte the original's constructors and readers leave as the allocation had it; "
    "the list of such places is in re/notes/whole_compare.md)";
constexpr const char* kStackBits =
    "the stack bits of a packed point outside x:10, y:10, z:4 (the original copies its callers' type_point slots; "
    "the tests adopt them where the engine copies them on, see e2etest::AdoptGarbage)";

// The images' constants the objects point at.
constexpr ref::Addr kQuestVtables = {0x641798, 0x640770};   // type t at +0x3c·(t − 1)
constexpr ref::Addr kRecordVtables = {0x63de8c, 0x63ce6c};  // type t at +0x18·(t − 1)

// Copies n bytes from p (a pointer of the image may dangle or be garbage): false when the memory cannot be read or the
// size is not sane.
bool SafeCopy(uint8_t* to, const uint8_t* p, size_t n) {
    if (n > (size_t(1) << 28)) return false;
    __try {
        std::memcpy(to, p, n);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// A VC6 string whose buffer may be garbage ("<unreadable>" then).
std::string SafeStr(const uint8_t* s) {
    const char* p = reinterpret_cast<const char*>(Ptr(s + 4));
    const uint32_t n = U32At(s + 8);
    if (!p) return {};
    std::string v(n < (1u << 28) ? n : 0, '\0');
    if (n >= (1u << 28) || !SafeCopy(reinterpret_cast<uint8_t*>(&v[0]), reinterpret_cast<const uint8_t*>(p), n))
        return "<unreadable>";
    return v;
}

// A layout with fields whose regions are named after the record (strings, vectors, objects, nested arrays, customs).
bool NeedsKeys(const Layout& l);

// One side's flattening.
class Flattener {
public:
    // bytesOnly: the regions' bytes and keys only, no exceptions (FlattenOurs' second layout, read for its bytes).
    Flattener(Flat& out, const uint8_t* game, const uint8_t* objects, bool bytesOnly = false)
        : out_(out), game_(game), objects_(objects), bytesOnly_(bytesOnly) {}

    const uint8_t* Game() const { return game_; }
    const uint8_t* Objects() const { return objects_ ? objects_ : Ptr(game_ + 0x1fb70 + 0x10 + 4); }
    // The objects' vector's end on the image's side (null for a side laid out by the test: its pointers are valid).
    const uint8_t* ObjectsEnd() const { return objects_ ? nullptr : Ptr(game_ + 0x1fb70 + 0x10 + 8); }

    size_t NewRegion(const std::string& key, const Layout* l, uint32_t elem, const uint8_t* src, size_t n) {
        Region r = SpareRegion();
        r.key = key;
        r.layout = l;
        r.elemSize = elem;
        r.bytes.assign(n, 0);
        size_t readable = n;
        if (src && n && !SafeCopy(r.bytes.data(), src, n)) {
            // An object smaller than its layout at the end of the committed memory (a quest of 0x44 bytes read as
            // 0x60 in the last bytes of a heap page): its readable prefix, page by page, the rest ignored below. None
            // readable: a dangling or garbage pointer, a region that names it.
            readable = 0;
            while (readable < n) {
                const size_t page = 0x1000 - (uintptr_t(src + readable) & 0xfff);
                const size_t step = n - readable < page ? n - readable : page;
                if (!SafeCopy(r.bytes.data() + readable, src + readable, step)) break;
                readable += step;
            }
            if (!readable) {
                char t[160];
                MEMORY_BASIC_INFORMATION mi = {};
                VirtualQuery(src, &mi, sizeof mi);
                std::snprintf(t, sizeof t, "unreadable %zu bytes at %p: state %lx protect %lx", n,
                              static_cast<const void*>(src), mi.State, mi.Protect);
                return NewRegion(key + " (" + t + ")", nullptr, 0, nullptr, 0);
            }
        }
        if (!bytesOnly_) r.ignore.assign(n, 0);
        else r.ignore.clear();
        if (readable < n && !bytesOnly_) {
            const uint16_t id = ReasonId(kPastReadable);
            for (size_t k = readable; k < n; ++k) r.ignore[k] = 0xff, SetReason(r, k, id);
        }
        out_.index[key] = out_.regions.size();
        out_.regions.push_back(std::move(r));
        return out_.regions.size() - 1;
    }

    // count records of l (or raw elem-byte elements when l is null) as one region.
    // single: one object (its fields are named key.field, not key[0].field).
    void Records(const std::string& key, const Layout* l, uint32_t elem, const uint8_t* src, size_t count,
                 bool single = false) {
        const size_t size = l ? l->size : elem;
        const size_t r = NewRegion(key, l, single ? 0 : uint32_t(size), src, size * count);
        if (!l) return;
        const bool keyed = NeedsKeys(*l);
        static const std::string kNoKey;
        for (size_t i = 0; i < count; ++i)
            Apply(r, i * size, src + i * size, *l,
                  single ? key : keyed ? key + "[" + std::to_string(i) + "]" : kNoKey);
    }

    void Apply(size_t r, size_t base, const uint8_t* rec, const Layout& l, const std::string& key) {
        for (const Field& f : l.fields) {
            const size_t at = base + f.off;
            const uint8_t* slot = rec + f.off;
            // The field's key, built only where a region is named after it.
            auto sub = [&] { return key + "." + f.name; };
            switch (f.kind) {
            case Kind::kSkip: Ignore(r, at, f.size, 0xff, f.reason); break;
            case Kind::kMask:
                for (uint32_t k = 0; k < f.size; ++k) Ignore(r, at + k, 1, uint8_t(~(f.keep >> (8 * k))), f.reason);
                break;
            case Kind::kName: break;
            case Kind::kString: {
                const std::string s = SafeStr(slot);
                Container(r, at, uint32_t(s.size()));
                if (!s.empty()) NewRegion(sub(), nullptr, 0, reinterpret_cast<const uint8_t*>(s.data()), s.size());
                break;
            }
            case Kind::kVector: {
                const uint32_t elem = f.sub ? f.sub->size : f.count;
                const uint8_t* b = Ptr(slot + 4);
                const size_t n = b ? size_t(Ptr(slot + 8) - b) / elem : 0;
                Container(r, at, uint32_t(n));
                if (n) Records(sub(), f.sub, elem, b, n);
                break;
            }
            case Kind::kObject: {
                const uint8_t* p = Ptr(slot);
                Put32(r, at, p ? 1u : 0u);
                Ignore(r, at, 4, 0xfe, kPointer);
                if (p) Records(sub(), f.sub, 0, p, 1, true);
                break;
            }
            case Kind::kArray: {
                const std::string prefix = sub() + "[";
                for (uint32_t i = 0; i < f.count; ++i)
                    Apply(r, at + i * f.sub->size, slot + i * f.sub->size, *f.sub, prefix + std::to_string(i) + "]");
                break;
            }
            case Kind::kCustom: f.fn(*this, r, at, slot, sub()); break;
            }
        }
        if (l.post) l.post(*this, r, base, rec);
    }

    void Ignore(size_t r, size_t at, size_t n, uint8_t bits, const char* why) {
        if (!bits || bytesOnly_) return;
        Region& g = out_.regions[r];
        const size_t end = at + n < g.bytes.size() ? at + n : g.bytes.size();
        if (at >= end) return;
        const uint16_t id = ReasonId(why);
        SetReason(g, at, id);  // allocates the reasons with the first ignored byte
        for (size_t k = at; k < end; ++k) {
            g.ignore[k] |= bits;
            g.reason[k] = id;
        }
    }
    void Put32(size_t r, size_t at, uint32_t v) {
        Region& g = out_.regions[r];
        if (at + 4 <= g.bytes.size()) std::memcpy(g.bytes.data() + at, &v, 4);
    }
    void PutByte(size_t r, size_t at, uint8_t v) {
        Region& g = out_.regions[r];
        if (at < g.bytes.size()) g.bytes[at] = v;
    }
    // A container's 16 bytes: the count at +4 compared, the rest not.
    void Container(size_t r, size_t at, uint32_t count) {
        Put32(r, at + 4, count);
        Ignore(r, at, 4, 0xff, kContainer);
        Ignore(r, at + 8, 8, 0xff, kContainer);
    }

private:
    Flat& out_;
    const uint8_t* game_;
    const uint8_t* objects_;
    bool bytesOnly_;
};

// ---- Custom fields ----

// A CObject* into NewfullMap's object array: its index (the arrays differ between the sides).
void ObjectIndex(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string&) {
    const uint8_t* p = Ptr(slot);
    const uint8_t* b = f.Objects();
    f.Put32(r, at, p && b ? uint32_t(int32_t((p - b) / 0xc)) : 0xffffffffu);
}
// A random dwelling's or a placeholder's CObject*: read by newMap only (resolveRandomDwellings, the placeholders'
// heroes). Once the objects' vector grew past its capacity (a dug hole's object), the original's pointer is left into
// the freed block - never read again; its index here would be garbage (parity P2 finding F13, case 47).
void ResolvedObjectIndex(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string& key) {
    ObjectIndex(f, r, at, slot, key);
    const uint8_t* p = Ptr(slot);
    const uint8_t* b = f.Objects();
    const uint8_t* e = f.ObjectsEnd();
    if (p && b && e && (p < b || p >= e))
        f.Ignore(r, at, 4, 0xff, "a pointer into the objects' vector newMap read and its growth left dangling");
}

// NewfullMap's cells: (underground ? 2 : 1) · size² records.
const Layout& CellLayout();
const Layout& PointsLayout();
void Cells(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string& key) {
    const uint8_t* fm = slot - 0xd0;
    const size_t n = size_t(fm[0xd8] ? 2 : 1) * size_t(U32At(fm + 0xd4)) * size_t(U32At(fm + 0xd4));
    const uint8_t* cells = Ptr(slot);
    f.Put32(r, at, cells ? 1u : 0u);
    f.Ignore(r, at, 4, 0xfe, kPointer);
    if (!cells || !n) return;
    const size_t g = f.NewRegion(key, &CellLayout(), uint32_t(h3::map::kCellSize), cells, n * h3::map::kCellSize);
    std::vector<uint8_t> draws;
    for (size_t i = 0; i < n; ++i) {
        const size_t base = i * h3::map::kCellSize;
        f.Ignore(g, base + 0x0a, 2, 0xff, "a cell's bytes +0x0a..0x0b: not initialized by the original");
        const uint8_t* v = cells + base + 0x0e;
        const uint8_t* b = Ptr(v + 4);
        const uint32_t count = b ? uint32_t(size_t(Ptr(v + 8) - b) / 4) : 0;
        f.Container(g, base + 0x0e, count);
        if (!count) continue;
        const uint32_t head[2] = {uint32_t(i), count};
        const size_t at = draws.size();
        draws.resize(at + 8 + size_t(count) * 4);
        std::memcpy(&draws[at], head, 8);
        if (count > (1u << 24) || !SafeCopy(&draws[at + 8], b, size_t(count) * 4)) {
            draws.resize(at);
            f.NewRegion(key + "[" + std::to_string(i) + "].draws (unreadable)", nullptr, 0, nullptr, 0);
        }
    }
    // All cells' draw lists in one region: per cell with draws {index, count} and the entries.
    if (!draws.empty()) f.NewRegion(key + ".draws", nullptr, 0, draws.data(), draws.size());
}

// The custom heroes' tree of mapInfo (+0x2c0: allocator, head, count): its nodes in order, {id, portrait, players}
// and the names.
void HeroTree(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string& key) {
    f.Ignore(r, at, 12, 0xff, kContainer);  // the count (+0xc) is compared
    const uint8_t* head = Ptr(slot + 4);
    std::vector<const uint8_t*> nodes;
    if (head && Ptr(head) != head) {
        const uint8_t* nil = Ptr(Ptr(head));
        struct Walk {
            const uint8_t* nil;
            std::vector<const uint8_t*>& out;
            void Go(const uint8_t* n, int depth) {
                if (!n || n == nil || depth > 400) return;
                Go(Ptr(n), depth + 1);
                out.push_back(n);
                Go(Ptr(n + 8), depth + 1);
            }
        } w{nil, nodes};
        w.Go(Ptr(head + 4), 0);
    }
    std::vector<uint8_t> rows;
    for (size_t i = 0; i < nodes.size(); ++i) {
        uint8_t row[12];
        std::memcpy(row, nodes[i] + 0xc, 8);
        std::memcpy(row + 8, nodes[i] + 0x24, 4);
        rows.insert(rows.end(), row, row + 12);
        const std::string name = SafeStr(nodes[i] + 0x14);
        f.NewRegion(key + "[" + std::to_string(i) + "].name", nullptr, 0,
                    reinterpret_cast<const uint8_t*>(name.data()), name.size());
    }
    if (!rows.empty()) f.NewRegion(key, nullptr, 12, rows.data(), rows.size());
}

// A quest object's type (1..), from its vtable.
int32_t QuestType(const uint8_t* q) { return int32_t((U32At(q) - uint32_t(kQuestVtables)) / 0x3c + 1); }

// The size of a quest object by its type (homm3-decomp quest.h): experience, primary skills, be hero and belong to
// player 0x44, defeat hero 0x4c, defeat monster and artifacts 0x50, resources 0x5c, creatures 0x60.
uint32_t QuestSize(int32_t type) {
    switch (type) {
    case 3: return 0x4c;
    case 4: case 5: return 0x50;
    case 6: return 0x60;
    case 7: return 0x5c;
    case 1: case 2: case 8: case 9: return 0x44;
    default: return 0x60;
    }
}

// The type-dependent tail of a quest (+0x40): two vectors for type 6, one for 5, raw words otherwise; the bytes past
// the type's object are the heap's, ignored.
void QuestTail(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string& key) {
    const int32_t t = QuestType(slot - 0x40);
    const uint32_t size = QuestSize(t);
    if (size < 0x60) f.Ignore(r, at + (size - 0x40), 0x60 - size, 0xff, kPastQuest);
    if (t == 5 || t == 6) {
        auto vec = [&](uint32_t off, const char* name) {
            const uint8_t* b = Ptr(slot + off + 4);
            const size_t n = b ? size_t(Ptr(slot + off + 8) - b) / 4 : 0;
            f.Container(r, at + off, uint32_t(n));
            if (n) f.Records(key + name, nullptr, 4, b, n);
        };
        vec(0, ".counts");
        if (t == 6) vec(0x10, ".types");
    }
}

// An event record (game+0x4e7ac): 0x20 bytes, +0 its vtable (the type), +8 the type's pointer: the shroud's entries,
// the hero's id (+0x1a of the hero record) or the boat's index (+0x19 of the boat).
void Record(Flattener& f, size_t r, size_t at, const uint8_t* slot, const std::string& key) {
    const uint8_t* p = Ptr(slot);
    f.Put32(r, at, p ? 1u : 0u);
    f.Ignore(r, at, 4, 0xfe, kPointer);
    if (!p) return;
    const size_t g = f.NewRegion(key, nullptr, 0x20, p, 0x20);
    const int32_t type = int32_t((U32At(p) - uint32_t(kRecordVtables)) / 0x18 + 1);
    using namespace h3::save;
    // The record classes (homm3-decomp event_record.h): their sizes and alignment padding; the region reads 0x20 bytes.
    struct Shape {
        uint32_t size;
        uint32_t pad1, pad1n, pad2, pad2n;
    };
    static const Shape kShapes[12] = {
        {0x20, 0, 0, 0, 0},     // (no type 0)
        {0x18, 0x16, 2, 0, 0},  // move hero: +0x08 hero, +0x0c source, +0x10 restore flag, +0x11 direction, +0x12 dest
        {0x18, 0x16, 2, 0, 0},  // teleport (the same)
        {0x10, 0x0e, 2, 0, 0},  // claim mine: +0x08 id, +0x0c new owner, +0x0d old owner
        {0x10, 0x0e, 2, 0, 0},  // claim town (the same)
        {0x18, 0x0e, 2, 0, 0},  // hide boat: +0x08 boat, +0x0c/+0x0d occupancy, +0x10/+0x14 heroes
        {0x20, 0x0e, 2, 0, 0},  // show boat: + +0x18/+0x1c locations
        {0x18, 0, 0, 0, 0},     // erase: +0x08 location, +0x0c id, +0x10 extra, +0x14 index
        {0x10, 0x0f, 1, 0, 0},  // hide hero: +0x08 hero, +0x0c/+0x0d owners, +0x0e town garrison
        {0x1c, 0x0f, 1, 0x1a, 2},  // show hero: + +0x10/+0x14 locations, +0x18/+0x19 boat flags
        {0x0c, 0x09, 3, 0, 0},  // player death: +0x08 extra
        {0x18, 0, 0, 0, 0},     // shroud: +0x08 the changes' vector
    };
    if (type >= 1 && type <= 11) {
        const Shape& sh = kShapes[type];
        f.Ignore(g, 5, 3, 0xff, "an event record's padding after its player byte");
        if (sh.pad1n) f.Ignore(g, sh.pad1, sh.pad1n, 0xff, "an event record class's alignment padding");
        if (sh.pad2n) f.Ignore(g, sh.pad2, sh.pad2n, 0xff, "an event record class's alignment padding");
        if (sh.size < 0x20)
            f.Ignore(g, sh.size, 0x20 - sh.size, 0xff,
                     "past an event record's object (the region reads 0x20 bytes; the class is smaller)");
        // The packed points (type_point copies of the callers' stack slots).
        auto point = [&](uint32_t at) {
            for (uint32_t k = 0; k < 4; ++k)
                f.Ignore(g, at + k, 1, uint8_t(~(h3::map::kPointMask >> (8 * k))), kStackBits);
        };
        if (type == kRecordMoveHero || type == kRecordTeleport) point(0x0c), point(0x12);
        if (type == kRecordShowBoat) point(0x18), point(0x1c);
        if (type == kRecordErase) point(0x08);
        if (type == kRecordShowHero) point(0x10), point(0x14);
    }
    if (type == kRecordShroud) {
        const uint8_t* b = Ptr(p + 0xc);
        const size_t n = b ? size_t(Ptr(p + 0x10) - b) / 8 : 0;
        f.Container(g, 8, uint32_t(n));
        if (n) f.Records(key + ".entries", nullptr, 8, b, n);
    } else if (type == kRecordMoveHero || type == kRecordTeleport || type == kRecordHideHero || type == kRecordShowHero) {
        const uint8_t* h = Ptr(p + 8);
        f.Put32(g, 8, h ? U32At(h + 0x1a) : 0xffffffffu);
    } else if (type == kRecordHideBoat || type == kRecordShowBoat) {
        const uint8_t* b = Ptr(p + 8);
        f.Put32(g, 8, b ? b[0x19] : 0xffffffffu);
        // The record keeps a pointer into the boat vector (game+0x4e3b8): a later getNewBoatId that grows the vector
        // frees the old buffer, and the original's save then reads the index from freed memory (whatever the heap put
        // there since). Outside the live vector the byte is not the game's state.
        const uint8_t* at0 = Ptr(f.Game() + 0x4e3b8 + 4);
        const uint8_t* end = Ptr(f.Game() + 0x4e3b8 + 8);
        if (b && !(at0 && b >= at0 && b < end))
            f.Ignore(g, 8, 4, 0xff, "a boat record's index read through its pointer after the boat vector grew (freed memory)");
    }
}

// ---- Conditional exceptions ----

void PlaceholderPost(Flattener& f, size_t r, size_t base, const uint8_t* rec) {
    if (int32_t(U32At(rec + 8)) != -1)
        f.Ignore(r, base + 0xc, 1, 0xff, "a hero placeholder's power: read only for hero -1 (uninitialized otherwise)");
}
void RandomDwellingPost(Flattener& f, size_t r, size_t base, const uint8_t* rec) {
    if (U32At(rec) != 0)
        f.Ignore(r, base + 4, 2, 0xff, "a random dwelling's factions: read only when its town is 0 (uninitialized otherwise)");
}
void TownSetupPost(Flattener& f, size_t r, size_t base, const uint8_t* rec) {
    if (rec[5])
        f.Ignore(r, base + 0x18, 1, 0xff, "a town setup's fort byte: read only without custom buildings");
    else
        f.Ignore(r, base + 0x08, 0x10, 0xff, "a town setup's built/disabled masks: read only with custom buildings");
}

// ---- The layouts ----

std::string HeroFieldName(uint32_t off) {
    for (const h3::game::HeroField& f : h3::game::HeroFields())
        if (off >= f.offset && off < f.offset + f.size) return f.name;
    return {};
}
std::string TownFieldName(uint32_t off) {
    for (const h3::game::TownField& f : h3::game::TownFields())
        if (off >= f.offset && off < f.offset + f.size) return f.name;
    return {};
}

const Layout& HeroLayout() {
    static const Layout l{"hero", uint32_t(h3::game::kHeroStateSize),
                          {Mask(0x07, 4, h3::map::kPointMask, "mixedPosition", kStackBits),
                           Str(h3::game::kHeroBiographyOffset, "biography")},
                          nullptr, &HeroFieldName};
    return l;
}
const Layout& HeroVecLayout() {  // a vector<hero> (the campaign's crossover heroes)
    static const Layout l{"heroes", 16, {Vec(0, "heroes", &HeroLayout())}};
    return l;
}
const Layout& TownLayout() {
    static constexpr const char* kPad = "a town record's alignment padding (between TownFields' fields)";
    static const Layout l{"town",
                          uint32_t(h3::game::kTownStateSize),
                          {Skip(0x0a, 2, "pad0a", kPad), Skip(0x15, 1, "pad15", kPad), Skip(0x35, 3, "pad35", kPad),
                           Skip(0x42, 2, "pad42", kPad), Skip(0xc1, 3, "padc1", kPad),
                           Str(h3::game::kTownNameOffset, "name")},
                          nullptr, &TownFieldName};
    return l;
}
const Layout& PlayerLayout() {
    static const Layout l{"player",
                          0x168,
                          {Name(0x00, 1, "id"), Name(0x01, 1, "heroCount"), Name(0x04, 4, "currentHero"),
                           Name(0x08, 32, "heroes"), Name(0x28, 8, "tavernHeroes"), Name(0x34, 4, "aiType"),
                           Name(0x38, 1, "extraPieces"),
                           Mask(0x39, 4, h3::map::kPointMask, "puzzleGuess", kStackBits),
                           Name(0x3d, 1, "deathCountdown"),
                           Name(0x3e, 1, "townCount"), Name(0x3f, 1, "currentTown"), Name(0x40, 48, "towns"),
                           Vec(0x8c, "shipyards", &PointsLayout()), Name(0x9c, 28, "resources"), Name(0xcc, 21, "name"),
                           Name(0xe1, 1, "local"), Name(0xe2, 1, "human"), Name(0xe8, 4, "combinations"),
                           Name(0x108, 28, "income"), Name(0x128, 56, "aiResourceValue"),
                           Name(0x160, 4, "aiAverageResourceValue"), Name(0x164, 4, "aiTurnValueOfAvgArtifact")}};
    return l;
}
const Layout& HeroSetupLayout() {
    static const Layout l{"heroSetup", uint32_t(h3::map::kHeroSetupSize), {Str(h3::map::kBiographyOffset, "biography")}};
    return l;
}
const Layout& TownSetupLayout() {
    static constexpr const char* kTop =
        "the top two bytes of a town setup's bitset<48> (the reader fills six bytes; the rest as the stack had it)";
    static const Layout l{
        "townSetup", 0x88, {Skip(0x0e, 2, "builtTop", kTop), Skip(0x16, 2, "disabledTop", kTop), Str(0x58, "name")},
        &TownSetupPost};
    return l;
}
const Layout& CellLayout() {  // for names only: Cells() applies the cell's exceptions and gathers the draws itself
    static const Layout l{"cell", uint32_t(h3::map::kCellSize),
                          {Name(0x0a, 2, "pad"), Name(0x0e, 16, "draws"), Name(0x1e, 4, "objectType")}};
    return l;
}
const Layout& TemplateLayout() {
    static const Layout l{
        "template",
        0x44,
        {Str(0, "defName"),
         Skip(0x42, 2, "index",
              "a map template's index (+0x42): CObjectType's copy constructor leaves it as the stack had it; only the "
              "library's templates get one (rebuildObjectTypeIndex)")}};
    return l;
}
const Layout& TreasureLayout() {
    static const Layout l{"treasure", 0x4c, {Str(0, "message")}};
    return l;
}
const Layout& MonsterMessageLayout() {
    static const Layout l{"monsterMessage", 0x30, {Str(0, "message")}};
    return l;
}
const Layout& BlackBoxLayout() {
    static const Layout l{"blackBox",
                          0xe4,
                          {Str(0, "message"), RawVec(0x7c, "skills", 8), RawVec(0x8c, "artifacts", 4),
                           RawVec(0x9c, "spells", 4)}};
    return l;
}
const Layout& QuestLayout() {
    static const Layout l{"quest",
                          0x60,
                          {Str(0x08, "proposal"), Str(0x18, "progress"), Str(0x28, "completion"),
                           Custom(0x40, 0x20, "tail", &QuestTail)}};
    return l;
}
const Layout& QuestPtrLayout() {
    static const Layout l{"questPtr", 4, {Obj(0, "quest", &QuestLayout())}};
    return l;
}
const Layout& SeerHutLayout() {
    static const Layout l{"seerHut", 0x13, {Obj(0, "quest", &QuestLayout())}};
    return l;
}
const Layout& QuestGuardLayout() {
    static const Layout l{"questGuard", 5, {Obj(0, "quest", &QuestLayout())}};
    return l;
}
const Layout& EventLayout() {
    static const Layout l{"event", 0x34, {Str(0, "text")}};
    return l;
}
const Layout& TownEventLayout() {
    static const Layout l{"townEvent", 0x50, {Str(0, "text")}};
    return l;
}
const Layout& PlaceholderLayout() {
    static const Layout l{"placeholder", 0x10, {Custom(0, 4, "object", &ResolvedObjectIndex)}, &PlaceholderPost};
    return l;
}
const Layout& RandomDwellingLayout() {
    static const Layout l{"randomDwelling", 0x10, {Custom(0x0c, 4, "object", &ResolvedObjectIndex)},
                          &RandomDwellingPost};
    return l;
}
const Layout& FullMapLayout() {
    static const Layout l{
        "fullMap",
        0xf5c,
        {Vec(0x00, "templates", &TemplateLayout()), RawVec(0x10, "objects", 0xc),
         Skip(0x20, 16, "templateDefs",
              "the templates' DEF pointers (the resource cache's objects; Diff_NewMap compares them by name)"),
         Vec(0x30, "treasures", &TreasureLayout()), Vec(0x40, "monsterMessages", &MonsterMessageLayout()),
         Vec(0x50, "blackBoxes", &BlackBoxLayout()), Vec(0x60, "seerHuts", &SeerHutLayout()),
         Vec(0x70, "questGuards", &QuestGuardLayout()), Vec(0x80, "events", &EventLayout()),
         Vec(0x90, "townEvents", &TownEventLayout()), Vec(0xa0, "placeholders", &PlaceholderLayout()),
         Vec(0xb0, "quests", &QuestPtrLayout()), Vec(0xc0, "randomDwellings", &RandomDwellingLayout()),
         Custom(0xd0, 4, "cells", &Cells), Name(0xd4, 4, "size"), Name(0xd8, 1, "underground"),
         Skip(0xdc, 0xf5c - 0xdc, "library",
              "the object library (232 vectors of CObjectType): earlySetup's, not game state (Diff_EarlySetupFull, "
              "Diff_H3mLibrary)")}};
    return l;
}
const Layout& SlotHeroLayout() {
    static const Layout l{"slotHero", 0x14, {Str(4, "name")}};
    return l;
}
const Layout& SlotLayout() {
    static const Layout l{"slot", uint32_t(h3::map::kSlotSize), {Vec(0x34, "heroes", &SlotHeroLayout())}};
    return l;
}
const Layout& HeaderLayout() {
    static const Layout l{"mapInfo",
                          uint32_t(h3::map::kHeaderSize),
                          {RawVec(0x20, "placeholders", 4), Arr(uint32_t(h3::map::kSlotOffset), 8, "slots", &SlotLayout()),
                           Custom(0x2c0, 16, "customHeroes", &HeroTree), Str(0x2d0, "name"), Str(0x2e0, "description")}};
    return l;
}
const Layout& RawVecOf8() {
    static const Layout l{"artifacts", 16, {RawVec(0, "artifacts", 8)}};
    return l;
}
const Layout& CampaignLayout() {
    static const Layout l{"campaignInfo",
                          0x7c,
                          {Str(0x14, "text"), Vec(0x3c, "crossoverHeroes", &HeroVecLayout()),
                           Vec(0x4c, "crossoverArtifacts", &RawVecOf8()), RawVec(0x5c, "scenarios", 0x14),
                           RawVec(0x6c, "i6c", 4)}};
    return l;
}
const Layout& SignLayout() {
    static const Layout l{"sign", 0x14, {Str(4, "message")}};
    return l;
}
const Layout& BankLayout() {
    static const Layout l{"creatureBank", 0x6c, {RawVec(0x5c, "artifacts", 4)}};
    return l;
}
const Layout& RumorLayout() {
    static const Layout l{"rumor", 0x14, {Str(0, "text")}};
    return l;
}
const Layout& PointsLayout() {  // a vector of packed points
    static const Layout l{"points", 4, {Mask(0, 4, h3::map::kPointMask, "point", kStackBits)}};
    return l;
}
const Layout& PointVecLayout() {
    static const Layout l{"pointVec", 16, {Vec(0, "points", &PointsLayout())}};
    return l;
}
const Layout& MonsterIdLayout() {
    static const Layout l{"monsterId", 8, {Mask(4, 4, h3::map::kPointMask, "position", kStackBits)}};
    return l;
}
const Layout& RecordPtrLayout() {
    static const Layout l{"recordPtr", 4, {Custom(0, 4, "record", &Record)}};
    return l;
}

const Layout& GameLayout() {
    static const Layout l{
        "game",
        uint32_t(h3mtest::a::kGameSize),
        {Name(0x04, 70, "disabledShrines"), Name(0x4a, 70, "disabledSpells"), Name(0x90, 1, "flag90"),
         Vec(0x94, "townSetups", &TownSetupLayout()), Arr(0xa4, 156, "heroSetups", &HeroSetupLayout()),
         Arr(0x1f458, 1, "campaignInfo", &CampaignLayout()), Name(0x1f4d5, 0x15f, "saveName"),
         Name(0x1f634, 1, "playerCount"), Name(0x1f636, 8, "isDead"), Name(0x1f63e, 6, "date"),
         Name(0x1f664, 28, "merchant"), RawVec(0x1f680, "blackMarkets", 0x1c), Name(0x1f690, 8, "grail"),
         Name(0x1f698, 4, "mapKind"), Name(0x1f69c, 1, "cheater"), Name(0x1f69d, 1, "tutorial"),
         Name(0x1f6a0, 0x1cc, "setupOptions"), Arr(0x1f86c, 1, "mapInfo", &HeaderLayout()),
         Arr(0x1fb70, 1, "fullMap", &FullMapLayout()), Arr(0x20ad0, 8, "players", &PlayerLayout()),
         Vec(0x21610, "towns", &TownLayout()), Arr(0x21620, 156, "heroes", &HeroLayout()),
         Name(0x4df18, 156, "heroOwner"), Name(0x4dfb4, 156 * 4, "heroMayBeHiredBy"),
         Name(0x4e224, 144, "randomArtifacts"), Name(0x4e2b4, 144, "artifactBanned"), Name(0x4e344, 0x20, "visited"),
         Name(0x4e364, 8, "keymasters"), Name(0x4e36c, 6, "cartographers"), Name(0x4e372, 3, "f4e372"),
         Vec(0x4e378, "signs", &SignLayout()), RawVec(0x4e388, "mines", 0x40), RawVec(0x4e398, "dwellings", 0x5c),
         RawVec(0x4e3a8, "garrisons", 0x40), RawVec(0x4e3b8, "boats", 0x28), RawVec(0x4e3c8, "universities", 0x10),
         Vec(0x4e3d8, "creatureBanks", &BankLayout()), Name(0x4e3e8, 1, "obeliskCount"),
         Name(0x4e3e9, 0x30, "obeliskVisited"), Name(0x4e419, 0x12d, "rumourText"), Name(0x4e546, 0x100, "cannedUsed"),
         Vec(0x4e648, "rumors", &RumorLayout()), Name(0x4e658, 28, "bannedSkills"),
         Arr(0x4e67c, 8, "monolithsTwoWay", &PointVecLayout()), Arr(0x4e6fc, 8, "monolithsOneWay", &PointVecLayout()),
         Vec(0x4e77c, "whirlpools", &PointsLayout()), Vec(0x4e78c, "gatePositions", &PointsLayout()),
         RawVec(0x4e79c, "gateExits", 4), Vec(0x4e7ac, "records", &RecordPtrLayout()),
         Vec(0x4e7bc, "monsterIds", &MonsterIdLayout())}};
    return l;
}

// ---- The globals ----

struct Global {
    const char* name;
    ref::Addr addr;
    uint32_t size;
};
constexpr Global kGlobals[] = {
    {"currentPlayer", {0x69ccf4, 0x69bd18}, 4},
    {"g69955c", {0x69955c, 0x698584}, 1},
    {"campaign", {0x69779c, 0x6967bc}, 1},
    {"mapSize", {0x6783c8, 0x6773e8}, 8},
    {"weekType", {0x6977a0, 0x6967c0}, 4},
    {"weekCreature", {0x69844c, 0x69746c}, 4},
    {"monthType", {0x698884, 0x6978a4}, 4},
    {"monthCreature", {0x697798, 0x6967b8}, 4},
    {"lastSeed", {0x67fbe4, 0x67ebec}, 4},
    {"terrainStats", {0x6818b0, 0x6808b8}, 32},
    {"newMapFlag", {0x698450, 0x697470}, 4},
    {"lobbyHeroes", {0x69fb80, 0x69eb9c}, 32},
    {"lobbyBonus", {0x69fc54, 0x69ec70}, 32},
};
constexpr ref::Addr kTileVision = {0x698a48, 0x697a68};

const Layout& GlobalsLayout() {
    static const Layout l = [] {
        Layout g{"globals", 0, {}};
        for (const Global& x : kGlobals) {
            g.fields.push_back(Name(g.size, x.size, x.name));
            g.size += x.size;
        }
        return g;
    }();
    return l;
}

void ImageGlobals(Flat& out, const uint8_t* g) {
    std::vector<uint8_t> b;
    for (const Global& x : kGlobals) {
        const uint8_t* p = At<uint8_t>(x.addr);
        b.insert(b.end(), p, p + x.size);
    }
    Flattener f(out, g, nullptr);
    f.NewRegion("globals", &GlobalsLayout(), 0, b.data(), b.size());
    const uint8_t* fm = g + 0x1fb70;
    const size_t n = size_t(fm[0xd8] ? 2 : 1) * size_t(U32At(fm + 0xd4)) * size_t(U32At(fm + 0xd4));
    const uint8_t* v = Ptr(At<uint8_t>(kTileVision));
    if (v && n) f.NewRegion("globals.tileVision", nullptr, 2, v, 2 * n);
}

template <class T>
void Append(std::vector<uint8_t>& b, const T& v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    b.insert(b.end(), p, p + sizeof(T));
}

void OurGlobals(Flat& out, const h3::play::GameState& st, const uint8_t* g, bool bytesOnly) {
    const h3::map::NewMapGame& m = st.game;
    std::vector<uint8_t> b;
    Append(b, st.currentPlayer);
    Append(b, st.g69955c);
    Append(b, uint8_t(m.campaign ? 1 : 0));
    Append(b, m.map.scenario.mapWidth);
    Append(b, m.map.scenario.mapHeight);
    Append(b, m.weekType);
    Append(b, m.weekCreature);
    Append(b, m.monthType);
    Append(b, m.monthCreature);
    Append(b, m.lastSeed);
    Append(b, m.terrain.rough);
    Append(b, m.terrain.water);
    Append(b, int32_t(m.newMapFlag ? 1 : 0));
    Append(b, m.start.lobbyHeroes);
    Append(b, m.lobbyBonus);
    Flattener f(out, g, nullptr, bytesOnly);
    f.NewRegion("globals", &GlobalsLayout(), 0, b.data(), b.size());
    const std::vector<uint8_t>& v = m.map.map.body.tileVision;
    if (!v.empty()) f.NewRegion("globals.tileVision", nullptr, 2, v.data(), v.size());
}

// ---- Our side: the fields a saved game does not hold ----

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

void PutBits70(uint8_t* p, const std::bitset<70>& b) {
    uint32_t w[3] = {};
    for (size_t i = 0; i < 70; ++i)
        if (b[i]) w[i / 32] |= 1u << (i % 32);
    std::memcpy(p, w, 12);
}

void PutUnsaved(savetest::ImageGame& ig, const h3::play::GameState& st, const h3::save::SaveGameState& s) {
    using savetest::PutVcString;
    using savetest::PutVcVector;
    uint8_t* G = ig.Game();
    savetest::Arena& a = ig.Mem();
    const h3::map::NewMapGame& g = st.game;
    const h3::map::ScenarioState& sc = g.map.scenario;
    const h3::map::MapObjects& o = g.map.map.objects;
    std::memcpy(G + 0x04, sc.disabledShrines.data(), sc.disabledShrines.size());
    std::memcpy(G + 0x4a, sc.disabledSpells.data(), sc.disabledSpells.size());
    G[0x90] = g.flag90;
    uint8_t* ts = PutVcVector(a, G + 0x94, o.townSetups.size() * 0x88, false);
    for (size_t i = 0; i < o.townSetups.size(); ++i) {
        const h3::map::TownSetup& t = o.townSetups[i];
        uint8_t* e = ts + 0x88 * i;
        Put32(e, t.id);
        e[4] = t.owner;
        e[5] = t.customBuildings;
        std::memcpy(e + 0x08, &t.built, 8);
        std::memcpy(e + 0x10, &t.disabled, 8);
        e[0x18] = t.fort;
        e[0x19] = t.customGarrison;
        std::memcpy(e + 0x1c, t.garrison.types, 0x1c);
        std::memcpy(e + 0x38, t.garrison.counts, 0x1c);
        e[0x54] = t.customName;
        PutVcString(a, e + 0x58, t.name);
        Put32(e + 0x68, uint32_t(t.type));
        e[0x6c] = t.formation;
        PutBits70(e + 0x70, t.possibleSpells);
        PutBits70(e + 0x7c, t.forcedSpells);
    }
    std::memcpy(G + 0xa4, sc.heroSetups.data(), sc.heroSetups.size());
    for (size_t i = 0; i < sc.biographies.size(); ++i)
        PutVcString(a, G + 0xa4 + i * h3::map::kHeroSetupSize + h3::map::kBiographyOffset, sc.biographies[i]);
    G[0x1f69d] = g.tutorial ? 1 : 0;
    std::memcpy(G + 0x4e375, g.visits.padding4e375.data(), 3);  // written only by a keymaster colour 17..19
    std::memcpy(G + 0x4e379, g.visits.paddingSigns.data(), 3);   // 21..23 (the sign vector's header: excepted)
    // NewfullMap's lists the save does not write.
    uint8_t* F = G + 0x1fb70;
    const uint8_t* objects = Ptr(F + 0x10 + 4);
    auto object = [&](uint32_t index) { return uint32_t(uintptr_t(objects + 0xc * index)); };
    uint8_t* ph = PutVcVector(a, F + 0xa0, o.placeholders.size() * 0x10, false);
    for (size_t i = 0; i < o.placeholders.size(); ++i) {
        uint8_t* e = ph + 0x10 * i;
        Put32(e, object(o.placeholders[i].object));
        e[4] = o.placeholders[i].owner;
        Put32(e + 8, uint32_t(o.placeholders[i].hero));
        e[0xc] = o.placeholders[i].power;
    }
    uint8_t* qs = PutVcVector(a, F + 0xb0, o.quests.size() * 4, false);
    for (size_t i = 0; i < o.quests.size(); ++i)
        Put32(qs + 4 * i, uint32_t(uintptr_t(savetest::PutQuest(
                              a, o.quests[i], i < s.extras.questTails.size() ? s.extras.questTails[i]
                                                                             : h3::save::DefaultQuestTail(o.quests[i].type)))));
    uint8_t* rd = PutVcVector(a, F + 0xc0, o.randomDwellings.size() * 0x10, false);
    for (size_t i = 0; i < o.randomDwellings.size(); ++i) {
        const h3::map::RandomDwelling& d = o.randomDwellings[i];
        uint8_t* e = rd + 0x10 * i;
        Put32(e, uint32_t(d.town));
        std::memcpy(e + 4, &d.factions, 2);
        e[6] = d.owner;
        e[7] = d.minLevel;
        e[8] = d.maxLevel;
        Put32(e + 0xc, object(d.object));
    }
    uint8_t* mi = PutVcVector(a, G + 0x4e7bc, o.monsterIds.size() * 8, false);
    for (size_t i = 0; i < o.monsterIds.size(); ++i) {
        const h3::map::MonsterIdentifier& m = o.monsterIds[i];
        Put32(mi + 8 * i, m.id);
        Put32(mi + 8 * i + 4, uint32_t(m.x) | uint32_t(m.y) << 16 | uint32_t(m.z) << 26);
    }
    // playerData's shipyards (game::load rebuilds them; not saved).
    for (size_t p = 0; p < 8; ++p) {
        const std::vector<uint32_t>& v = g.players[p].shipyards;
        uint8_t* b = PutVcVector(a, G + 0x20ad0 + 0x168 * p + 0x8c, v.size() * 4, false);
        if (b && !v.empty()) std::memcpy(b, v.data(), v.size() * 4);
    }
}

Stats g_stats;

// Time spent per phase (printed with the counters).
double g_time[8] = {};
const char* const kPhases[8] = {"copy", "read image", "to save", "lay out", "lay out again", "flatten image",
                                "compare", "mask"};
struct Timer {
    int phase;
    LARGE_INTEGER t0;
    explicit Timer(int p) : phase(p) { QueryPerformanceCounter(&t0); }
    ~Timer() {
        LARGE_INTEGER t1, f;
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&f);
        g_time[phase] += double(t1.QuadPart - t0.QuadPart) / double(f.QuadPart);
    }
};

// H3_WHOLE_DUMP: every difference counted by its place with the indices left out (printed by PrintHistogram).
const bool g_histogram = std::getenv("H3_WHOLE_DUMP") != nullptr;
std::map<std::string, std::pair<size_t, std::string>> g_places;

void Note(std::vector<std::string>& out, const std::string& where, const std::string& what) {
    if (g_histogram) {
        std::string k;
        bool skip = false;
        for (char c : where) {
            if (c == '[') skip = true, k += "[]";
            if (!skip) k += c;
            if (c == ']') skip = false;
        }
        auto& e = g_places[k];
        if (!e.first++) e.second = where + what;
    }
    if (out.size() < 64) out.push_back(where + what);
}

// The places the mapping leaves unwritten (H3_WHOLE_DUMP), counted by place without indices.
std::map<std::string, size_t> g_unheld;
void NoteUnheld(const Region& r, size_t at) {
    static std::string last, place;
    if (r.key != last) {  // the region's key without indices, once per region
        last = r.key;
        place.clear();
        bool skip = false;
        for (char c : r.key) {
            if (c == '[') skip = true, place += "[]";
            if (!skip) place += c;
            if (c == ']') skip = false;
        }
    }
    char t[48];
    std::snprintf(t, sizeof t, "%s+0x%zx", r.elemSize ? "[]" : "", r.elemSize ? at % r.elemSize : at);
    ++g_unheld[place + t];
}

std::string Hex(const uint8_t* p, size_t n) {
    std::string s;
    char t[4];
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(t, sizeof t, "%02x", p[i]);
        s += t;
    }
    return s;
}

// The field at off of a record of l ("" when unnamed), with its offset inside the field.
std::string Describe(const Layout* l, uint32_t off) {
    if (!l) return {};
    for (const Field& f : l->fields) {
        if (off < f.off || off >= f.off + f.size) continue;
        if (f.kind == Kind::kArray) {
            const uint32_t i = (off - f.off) / f.sub->size, in = (off - f.off) % f.sub->size;
            const std::string d = Describe(f.sub, in);
            char t[32];
            std::snprintf(t, sizeof t, "[%u]", i);
            return std::string(f.name) + t + (d.empty() ? "" : "." + d);
        }
        char t[24];
        std::snprintf(t, sizeof t, "+%x", off - f.off);
        return std::string(f.name) + (off == f.off ? "" : t);
    }
    if (l->nameOf) return l->nameOf(off);
    return {};
}

std::string Where(const Region& r, size_t at) {
    char t[64];
    std::string s = r.key;
    if (r.elemSize) {
        std::snprintf(t, sizeof t, "[%zu]+0x%zx", at / r.elemSize, at % r.elemSize);
        s += t;
        const std::string d = Describe(r.layout, uint32_t(at % r.elemSize));
        if (!d.empty()) s += " " + d;
    } else {
        std::snprintf(t, sizeof t, "+0x%zx", at);
        s += t;
        const std::string d = Describe(r.layout, uint32_t(at));
        if (!d.empty()) s += " " + d;
    }
    return s;
}

bool Skipped(const std::string& key, const Options& o) {
    for (const auto& s : o.skip)
        if (key.compare(0, s.first.size(), s.first) == 0) return true;
    return false;
}

// 8 bytes at p (unaligned).
uint64_t Load8(const uint8_t* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

// Differences of one region pair (a, b: the same key) into out; contiguous bytes are one difference.
void DiffRegion(const Region& a, const Region& b, const Region* a0, const Region* b0, std::vector<std::string>& out,
                size_t& total) {
    if (a.bytes == b.bytes) return;  // the usual case
    const size_t n = a.bytes.size() < b.bytes.size() ? a.bytes.size() : b.bytes.size();
    if (a.bytes.size() != b.bytes.size() && !a0) {
        ++total;
        if (out.size() < 64)
            out.push_back(a.key + ": size " + std::to_string(a.bytes.size()) + " / " + std::to_string(b.bytes.size()));
    }
    for (size_t i = 0; i < n;) {
        // 8 bytes at a time while nothing compared differs (a region with ignored bytes that differ, the cells').
        while (i + 8 <= n && ((Load8(&a.bytes[i]) ^ Load8(&b.bytes[i])) & ~(Load8(&a.ignore[i]) | Load8(&b.ignore[i]))) == 0)
            i += 8;
        if (i >= n) break;
        const uint8_t keep = uint8_t(~(a.ignore[i] | b.ignore[i]));
        bool differs = ((a.bytes[i] ^ b.bytes[i]) & keep) != 0;
        if (differs && a0 && b0) {  // changes only: both unchanged is no difference
            const bool ca = i >= a0->bytes.size() || ((a0->bytes[i] ^ a.bytes[i]) & keep) != 0;
            const bool cb = i >= b0->bytes.size() || ((b0->bytes[i] ^ b.bytes[i]) & keep) != 0;
            differs = ca || cb;
        }
        if (!differs) {
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < n && j < i + 8 && ((a.bytes[j] ^ b.bytes[j]) & uint8_t(~(a.ignore[j] | b.ignore[j]))) != 0) ++j;
        ++total;
        if (out.size() < 64 || g_histogram)
            Note(out, Where(a, i), ": image " + Hex(&a.bytes[i], j - i) + " ours " + Hex(&b.bytes[i], j - i));
        i = j;
    }
}

std::string Join(const std::vector<std::string>& d, size_t total, size_t max) {
    if (d.empty()) return {};
    std::string s;
    for (size_t i = 0; i < d.size() && i < max; ++i) s += (i ? "; " : "") + d[i];
    if (total > max) s += "; ... (" + std::to_string(total) + " differences)";
    return s;
}

}  // namespace

const std::vector<std::string>& Reasons() { return ReasonList(); }

size_t Flat::Bytes() const {
    size_t n = 0;
    for (const Region& r : regions) n += r.bytes.size();
    return n;
}
size_t Flat::Ignored() const {
    size_t n = 0;
    for (const Region& r : regions) {
        const size_t m = r.ignore.size();
        size_t i = 0;
        for (; i + 8 <= m; i += 8)
            if (Load8(&r.ignore[i]))  // most bytes are compared (0): 8 at a time
                for (size_t k = i; k < i + 8; ++k) n += r.ignore[k] == 0xff;
        for (; i < m; ++i) n += r.ignore[i] == 0xff;
    }
    return n;
}

Flat FlattenImage(const uint8_t* g, const Options& o) {
    Flat out;
    Flattener f(out, g, o.imageObjects);
    f.Records("game", &GameLayout(), 0, g, 1, true);
    if (o.globals) ImageGlobals(out, g);
    return out;
}

Flat FlattenOurs(const h3::play::GameState& st, const Options& o, std::string* why) {
    Flat out;
    // One saved game per thread, assigned whole by ToSaveState (s = st.rest first): its map's cells keep their
    // storage from the last comparison instead of a fresh allocation per cell.
    thread_local h3::save::SaveGameState* const kSaved = new h3::save::SaveGameState;
    h3::save::SaveGameState& s = *kSaved;
    std::unique_ptr<Timer> tm = std::make_unique<Timer>(2);
    if (!h3::play::ToSaveState(st, s)) {
        if (why) *why = "our state does not convert (ToSaveState)";
        return out;
    }
    if (o.setupOptions) std::memcpy(s.setupOptions.data(), o.setupOptions, s.setupOptions.size());
    // With SoD_SP loaded the image's live events carry what its save hook appended and dropped (ours models it in
    // the session, outside the state).
    if (h3::mod::SodSpLoaded()) h3::save::SodSpApplyLiveEvents(s, h3::mod::SodSpSessionState());
    // Laid out twice, over memory holding 0x00 and 0xff: a byte that differs is one the mapping does not write.
    // The second layout is read for its bytes only (the mask below), so it is flattened without the exceptions.
    auto lay = [&](uint8_t fill, Flat& into) {
        savetest::ImageGame ig(s, fill);
        PutUnsaved(ig, st, s);
        const bool bytesOnly = &into != &out;
        Flattener f(into, ig.Game(), nullptr, bytesOnly);
        f.Records("game", &GameLayout(), 0, ig.Game(), 1, true);
        if (o.globals) OurGlobals(into, st, ig.Game(), bytesOnly);
    };
    tm.reset();
    Flat other;
    tm = std::make_unique<Timer>(3);
    lay(0, out);
    tm = std::make_unique<Timer>(4);
    lay(0xff, other);
    tm = std::make_unique<Timer>(7);
    const uint16_t id = ReasonId(kUnheld);
    for (Region& r : out.regions) {
        auto it = other.index.find(r.key);
        if (it == other.index.end()) continue;
        const Region& b = other.regions[it->second];
        if (r.bytes == b.bytes) continue;
        const size_t n = r.bytes.size() < b.bytes.size() ? r.bytes.size() : b.bytes.size();
        for (size_t i = 0; i < n; ++i) {
            while (i + 8 <= n && Load8(&r.bytes[i]) == Load8(&b.bytes[i])) i += 8;  // 8 equal bytes at a time
            if (i >= n) break;
            if (r.bytes[i] != b.bytes[i] && r.ignore[i] != 0xff) {
                if (g_histogram) NoteUnheld(r, i);
                r.ignore[i] = 0xff;
                SetReason(r, i, id);
            }
        }
    }
    Recycle(other);
    return out;
}

Flat FlattenOurs(const h3::map::NewMapGame& game, const uint8_t* g, int32_t currentPlayer, uint8_t g69955c,
                 const Options& o, std::string* why) {
    // One state per thread: `game` assigned whole (the cells' vectors keep their storage), the rest fresh as before.
    thread_local h3::play::GameState* const kState = new h3::play::GameState;
    h3::play::GameState* const st = kState;
    {
        Timer t(0);
        st->game = game;
    }
    st->rest = h3::save::SaveGameState();
    st->gameOver = 0;
    st->defeatedAllPlayers = 0;
    st->normalVictory = 0;
    {
        Timer t(1);
        savetest::ReadImageGame(g, st->rest);
    }
    for (size_t p = 0; p < 8; ++p)
        if (o.playerRecords[p]) st->rest.players[p].raw = *o.playerRecords[p];
    st->currentPlayer = currentPlayer;
    st->g69955c = g69955c;
    return FlattenOurs(*st, o, why);
}

std::string Compare(const Flat& image, const Flat& ours, const Options& o) {
    std::vector<std::string> d;
    size_t total = 0;
    ++g_stats.compares;
    for (const Region& a : image.regions) {
        if (Skipped(a.key, o)) continue;
        auto it = ours.index.find(a.key);
        if (it == ours.index.end()) {
            ++total;
            if (d.size() < 64) d.push_back(a.key + ": only in the image");
            continue;
        }
        const Region& b = ours.regions[it->second];
        g_stats.bytes += a.bytes.size();
        DiffRegion(a, b, nullptr, nullptr, d, total);
    }
    for (const Region& b : ours.regions)
        if (!Skipped(b.key, o) && !image.index.count(b.key)) {
            ++total;
            if (d.size() < 64) d.push_back(b.key + ": only in ours");
        }
    g_stats.ignored += image.Ignored();
    return Join(d, total, o.maxDiffs);
}

std::string CompareChanges(const Flat& imageBefore, const Flat& imageAfter, const Flat& oursBefore,
                           const Flat& oursAfter, const Options& o) {
    std::vector<std::string> d;
    size_t total = 0;
    ++g_stats.compares;
    static const Region kNone;
    for (const Region& a : imageAfter.regions) {
        if (Skipped(a.key, o)) continue;
        auto it = oursAfter.index.find(a.key);
        auto ia = imageBefore.index.find(a.key);
        const Region* a0 = ia == imageBefore.index.end() ? &kNone : &imageBefore.regions[ia->second];
        if (it == oursAfter.index.end()) {
            if (a0 != &kNone) continue;  // there before and after on the image's side, never on ours: unchanged
            ++total;
            if (d.size() < 64) d.push_back(a.key + ": only in the image (new)");
            continue;
        }
        const Region& b = oursAfter.regions[it->second];
        auto ib = oursBefore.index.find(b.key);
        const Region* b0 = ib == oursBefore.index.end() ? &kNone : &oursBefore.regions[ib->second];
        g_stats.bytes += a.bytes.size();
        if (a.bytes.size() != b.bytes.size() && (a0->bytes != a.bytes || b0->bytes != b.bytes)) {
            ++total;
            if (d.size() < 64)
                d.push_back(a.key + ": size " + std::to_string(a.bytes.size()) + " / " + std::to_string(b.bytes.size()));
            continue;
        }
        DiffRegion(a, b, a0, b0, d, total);
    }
    for (const Region& b : oursAfter.regions)
        if (!Skipped(b.key, o) && !imageAfter.index.count(b.key) && !oursBefore.index.count(b.key)) {
            ++total;
            if (d.size() < 64) d.push_back(b.key + ": only in ours (new)");
        }
    return Join(d, total, o.maxDiffs);
}

std::string CompareGame(const uint8_t* g, const h3::play::GameState& st, const Options& o) {
    std::string why;
    Flat ours = FlattenOurs(st, o, &why);
    if (!why.empty()) {
        Recycle(ours);
        return why;
    }
    Flat image = FlattenImage(g, o);
    std::string d = Compare(image, ours, o);
    Recycle(image);
    Recycle(ours);
    return d;
}

std::string CompareGame(const uint8_t* g, const h3::map::NewMapGame& game, int32_t currentPlayer, uint8_t g69955c,
                        const Options& o) {
    std::string why;
    Flat ours = FlattenOurs(game, g, currentPlayer, g69955c, o, &why);
    if (!why.empty()) {
        Recycle(ours);
        return why;
    }
    Flat image;
    {
        Timer t(5);
        image = FlattenImage(g, o);
    }
    Timer t(6);
    std::string d = Compare(image, ours, o);
    Recycle(image);
    Recycle(ours);
    return d;
}

Stats& Counters() { return g_stats; }

std::vector<std::pair<uint8_t*, size_t>> ImageGlobalSpans() {
    std::vector<std::pair<uint8_t*, size_t>> v;
    for (const Global& x : kGlobals) v.push_back({const_cast<uint8_t*>(At<uint8_t>(x.addr)), x.size});
    v.push_back({const_cast<uint8_t*>(At<uint8_t>(kTileVision)), 4});
    return v;
}

void PrintTimes() {
    for (int i = 0; i < 8; ++i) std::printf("[whole] %-14s %8.2f s\n", kPhases[i], g_time[i]);
}

void PrintHistogram() {
    if (!g_histogram) return;
    std::vector<std::pair<size_t, std::string>> v;
    for (const auto& e : g_places) v.push_back({e.second.first, e.first + "  e.g. " + e.second.second});
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& e : v) std::printf("[whole] %8zu %s\n", e.first, e.second.c_str());
    for (const auto& e : g_unheld) std::printf("[unheld] %8zu %s\n", e.second, e.first.c_str());
}

}  // namespace wholecmp
