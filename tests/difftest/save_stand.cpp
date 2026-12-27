#include "difftest/save_stand.h"

#include "difftest/read_sites.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>

#include "difftest/h3m_stand.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif

namespace savetest {

using namespace h3::save;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {

// game object offsets (H3API H3Main; see save_game.h).
namespace g {
constexpr uint32_t kCampaignInfo = 0x1f458, kF1f454 = 0x1f454, kF1f4d4 = 0x1f4d4, kName = 0x1f4d5, kF1f634 = 0x1f634,
                   kF1f635 = 0x1f635, kIsDead = 0x1f636, kDate = 0x1f63e, kF1f644 = 0x1f644, kMerchant = 0x1f664,
                   kBlackMarkets = 0x1f680, kGrail = 0x1f690, kMapKind = 0x1f698, kCheater = 0x1f69c, kSetup = 0x1f6a0,
                   kMapInfo = 0x1f86c, kFullMap = 0x1fb70, kPlayers = 0x20ad0, kTowns = 0x21610, kHeroes = 0x21620,
                   kHeroOwner = 0x4df18, kHiredBy = 0x4dfb4, kRandomArtifacts = 0x4e224, kArtifactBanned = 0x4e2b4,
                   kVisited = 0x4e344, kKeymasters = 0x4e364, kCartographers = 0x4e36c, kF4e372 = 0x4e372,
                   kSigns = 0x4e378, kMines = 0x4e388, kDwellings = 0x4e398, kGarrisons = 0x4e3a8, kBoats = 0x4e3b8,
                   kUniversities = 0x4e3c8, kBanks = 0x4e3d8, kObeliskCount = 0x4e3e8, kObeliskVisited = 0x4e3e9,
                   kRumorText = 0x4e419, kF4e546 = 0x4e546, kRumors = 0x4e648, kBannedSkills = 0x4e658,
                   kTwoWay = 0x4e67c, kOneWay = 0x4e6fc, kWhirlpools = 0x4e77c, kGatePositions = 0x4e78c,
                   kGateExits = 0x4e79c, kRecords = 0x4e7ac, kSize = 0x4e7d0;
}  // namespace g
// NewfullMap offsets.
namespace fm {
constexpr uint32_t kTemplates = 0x00, kObjects = 0x10, kTreasures = 0x30, kMonsters = 0x40, kBlackBoxes = 0x50,
                   kSeerHuts = 0x60, kGuards = 0x70, kEvents = 0x80, kTownEvents = 0x90, kCells = 0xd0, kSize = 0xd4,
                   kUnder = 0xd8;
}  // namespace fm

void P8(uint8_t* p, uint8_t v) { *p = v; }
void P16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
void P32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void PPtr(uint8_t* p, const void* v) { P32(p, uint32_t(uintptr_t(v))); }
uint16_t U16At(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

// A VC6 vector of the image: begin, the element count, whether an empty one has a buffer.
struct Vec {
    const uint8_t* begin = nullptr;
    size_t count = 0;
    bool buffer = false;
};
Vec ReadVec(const uint8_t* v, size_t elem) {
    Vec r;
    r.begin = Ptr(v + 4);
    r.buffer = r.begin != nullptr;
    r.count = r.begin ? size_t(Ptr(v + 8) - r.begin) / elem : 0;
    return r;
}

struct FakeFile {
    const void* const* vptr;
    Recording* rec;
};
// Built with a frame pointer: the slot below the return address holds the image's EBP (the call site's callers).
#pragma optimize("y", off)
__declspec(noinline) int __fastcall FakeWrite(FakeFile* self, int /*edx*/, const void* p, int32_t len) {
    const uint32_t* ret = static_cast<const uint32_t*>(_AddressOfReturnAddress());
    const int32_t r = self->rec->Record(p, len);
    Call& c = self->rec->calls.back();
    c.site = uint32_t(uintptr_t(_ReturnAddress()));
    c.callers = readsites::CallerHash(ret[-1], uintptr_t(ret));
    return r;
}
#pragma optimize("", on)
const void* const g_fakeVtable[4] = {nullptr, nullptr, reinterpret_cast<const void*>(&FakeWrite), nullptr};

void PutArmy(uint8_t* p, const int32_t types[7], const int32_t counts[7]) {
    std::memcpy(p, types, 0x1c);
    std::memcpy(p + 0x1c, counts, 0x1c);
}
void ReadArmy(const uint8_t* p, int32_t types[7], int32_t counts[7]) {
    std::memcpy(types, p, 0x1c);
    std::memcpy(counts, p + 0x1c, 0x1c);
}

}  // namespace

namespace {
// Given-back buffers (Recording's comment); a few of each, none past 64 MB.
struct BufferPool {
    std::vector<std::vector<uint8_t>> bytes;
    std::vector<std::vector<Call>> calls;
};
BufferPool& Pool() {  // per thread, never freed (a static Recording may end after the thread's objects)
    thread_local BufferPool* p = new BufferPool;
    return *p;
}
template <class T>
void Take(std::vector<std::vector<T>>& pool, std::vector<T>& v) {
    if (pool.empty()) return;
    v.swap(pool.back());
    pool.pop_back();
    v.clear();
}
template <class T>
void GiveBack(std::vector<std::vector<T>>& pool, std::vector<T>& v) {
    if (v.capacity() == 0 || v.capacity() * sizeof(T) > (64u << 20) || pool.size() >= 8) return;
    v.clear();
    pool.push_back(std::move(v));
}
}  // namespace

Recording::Recording() {
    Take(Pool().bytes, data);
    Take(Pool().bytes, undefined);
    Take(Pool().calls, calls);
}

Recording::~Recording() {
    GiveBack(Pool().bytes, data);
    GiveBack(Pool().bytes, undefined);
    GiveBack(Pool().calls, calls);
}

int32_t Recording::Record(const void* p, int32_t len) {
    Call c;
    c.offset = data.size();
    c.len = len;
    c.null = p == nullptr;
    if (p && len > 0 && len < (1 << 28)) {
        // Most calls write 1..4 bytes: grow by doubling, then a plain resize + memcpy (vector::insert's range path
        // was ~17% of an e2e test's time).
        // Small ones byte by byte (push_back's inline path; memcpy/memset calls for 1..4 bytes cost more).
        const size_t n = data.size(), m = size_t(len);
        if (data.capacity() - n < m) data.reserve(std::max(data.capacity() * 2, n + m));
        if (m <= 16) {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            for (size_t k = 0; k < m; ++k) data.push_back(b[k]);
        } else {
            data.resize(n + m);
            std::memcpy(data.data() + n, p, m);
        }
    }
    const int64_t index = int64_t(calls.size());
    calls.push_back(c);
    return index == failAt ? failResult : len;
}

void Recording::MarkUndefined(int32_t from, int32_t count) {
    if (calls.empty()) return;
    const Call& c = calls.back();
    // Grown here only: the bytes past its end are defined (CompareRecordings reads it so).
    if (undefined.size() < data.size()) undefined.resize(data.size(), 0);
    for (int32_t i = from; i < from + count && i < c.len; ++i)
        if (i >= 0 && c.offset + size_t(i) < undefined.size()) undefined[c.offset + size_t(i)] = 1;
}

int ImageSave(uint8_t* game, Recording& r) {
    FakeFile f{g_fakeVtable, &r};
#ifdef H3_HD_STAND
    hdopt::SyncSodSpSaveRand();  // SoD_SP's game::save hook draws its rand: seeded as ours (mod::SodSpBeginSave)
#endif
    const int result = ref::CallThis<int>(s::kGameSave, static_cast<void*>(game), static_cast<void*>(&f));
#ifdef H3_HD_STAND
    // SoD_SP's HiHook handler returns the original's result as a byte (al; the rest of eax is its own): the game
    // ignores game::save's result (game::saveGame), so only the byte is compared.
    if (hdopt::SaveLinkState().code && h3::mod::SodSpLoaded()) return int8_t(result);
#endif
    return result;
}

std::string CompareRecordings(const Recording& image, const Recording& ours) {
    const size_t n = image.calls.size() < ours.calls.size() ? image.calls.size() : ours.calls.size();
    // The usual case: the same calls and all bytes equal. With every length and NULL flag alike the calls lie at the
    // same offsets, so one memcmp of the whole data stands for the per-call ones (same result, no per-call memcmp).
    if (image.calls.size() == ours.calls.size() && image.data.size() == ours.data.size() &&
        std::memcmp(image.data.data(), ours.data.data(), image.data.size()) == 0) {
        size_t i = 0;
        while (i < n && image.calls[i].len == ours.calls[i].len && image.calls[i].null == ours.calls[i].null) ++i;
        if (i == n) return {};
    }
    for (size_t i = 0; i < n; ++i) {
        const Call &a = image.calls[i], &b = ours.calls[i];
        if (a.len != b.len || a.null != b.null)
            return "call " + std::to_string(i) + " (at " + std::to_string(b.offset) + "): length " +
                   std::to_string(a.len) + (a.null ? " NULL" : "") + " / " + std::to_string(b.len) + (b.null ? " NULL" : "");
        if (a.len <= 0 || a.len >= (1 << 28) || a.null) continue;
        // Equal bytes cannot differ whatever ours marks undefined: the byte loop only for a call that differs.
        if (a.offset + size_t(a.len) <= image.data.size() && b.offset + size_t(b.len) <= ours.data.size() &&
            std::memcmp(image.data.data() + a.offset, ours.data.data() + b.offset, size_t(a.len)) == 0)
            continue;
        for (int32_t k = 0; k < a.len; ++k) {
            const size_t ia = a.offset + size_t(k), ib = b.offset + size_t(k);
            if (ib < ours.undefined.size() && ours.undefined[ib]) continue;
            if (ia >= image.data.size() || ib >= ours.data.size()) return "call " + std::to_string(i) + ": bytes missing";
            if (image.data[ia] != ours.data[ib]) {
                char tmp[160];
                std::snprintf(tmp, sizeof tmp, "call %zu (at %zu, %d bytes) byte %d: image %02x ours %02x", i, b.offset,
                              a.len, k, image.data[ia], ours.data[ib]);
                return tmp;
            }
        }
    }
    if (image.calls.size() != ours.calls.size()) {
        std::string tail;
        for (size_t i = n; i < image.calls.size() && i < n + 24; ++i) {
            tail += " " + std::to_string(image.calls[i].len);
            if (image.calls[i].len > 0 && image.calls[i].len <= 8)
                for (int32_t k = 0; k < image.calls[i].len; ++k) {
                    char h[4];
                    std::snprintf(h, sizeof h, "%02x", image.data[image.calls[i].offset + size_t(k)]);
                    tail += k ? h : std::string(":") + h;
                }
        }
        return "call count " + std::to_string(image.calls.size()) + " / " + std::to_string(ours.calls.size()) +
               " (the longer's next calls:" + tail + ")";
    }
    return {};
}

uint8_t* Arena::Alloc(size_t n) {
    const size_t need = (n + 16 + 15) & ~size_t(15);  // 16 spare bytes after each allocation, 16-byte aligned
    constexpr size_t kChunk = 1 << 20;
    if (need > kChunk / 4) {
        blocks_.emplace_back(new uint8_t[need]);
        std::memset(blocks_.back().get(), fill_, need);
        return blocks_.back().get();
    }
    if (need > left_) {
        blocks_.emplace_back(new uint8_t[kChunk]);
        free_ = blocks_.back().get();
        left_ = kChunk;
        std::memset(free_, fill_, kChunk);
    }
    uint8_t* p = free_;
    free_ += need;
    left_ -= need;
    return p;
}

void PutVcString(Arena& a, uint8_t* at, const std::string& v) {
    std::memset(at, 0, 16);
    if (v.empty()) return;
    uint8_t* buf = a.Alloc(v.size() + 2);  // [refcount 0][chars][NUL]
    std::memcpy(buf + 1, v.data(), v.size());
    PPtr(at + 4, buf + 1);
    P32(at + 8, uint32_t(v.size()));
    P32(at + 12, uint32_t(v.size()));
}

uint8_t* PutVcVector(Arena& a, uint8_t* at, size_t bytes, bool hasBuffer) {
    std::memset(at, 0, 16);
    if (bytes == 0 && !hasBuffer) return nullptr;
    uint8_t* buf = a.Alloc(bytes ? bytes : 4);
    PPtr(at + 4, buf);
    PPtr(at + 8, buf + bytes);
    PPtr(at + 12, buf + bytes);
    return buf;
}

namespace {

void PutHero(Arena& a, uint8_t* e, const h3::game::HeroState& h) {
    std::memset(e, 0, h3::game::kHeroStateSize);
    h3::game::HeroToBytes(h, e);
    PutVcString(a, e + h3::game::kHeroBiographyOffset, h.biography);
}

void PutTown(Arena& a, uint8_t* e, const h3::game::TownState& t) {
    std::memset(e, 0, h3::game::kTownStateSize);
    h3::game::TownToBytes(t, e);
    PutVcString(a, e + h3::game::kTownNameOffset, t.name);
}

template <class E>
void PutTimedEvent(Arena& a, uint8_t* e, const E& v) {
    PutVcString(a, e, v.text);
    std::memcpy(e + 0x10, v.resources, 0x1c);
    e[0x2c] = v.players;
    e[0x2d] = v.humans;
    e[0x2e] = v.computers;
    P16(e + 0x30, v.firstDay);
    P16(e + 0x32, v.period);
}

uint32_t Nil() {
    uint32_t nil = *At<uint32_t>(s::kNil);
    if (!nil) {  // the first tree constructor makes it
        static std::vector<uint8_t> header(0x400);
        ref::CallThis<void*>(s::kHeaderCtor, static_cast<void*>(header.data()));
        nil = *At<uint32_t>(s::kNil);
    }
    return nil;
}

// mapInfo: the byte image, then the containers (placeholders +0x20, slot heroes +0x34 of each slot, the custom heroes'
// tree +0x2c0, name +0x2d0, description +0x2e0).
void PutHeader(Arena& a, uint8_t* h, const h3::map::MapHeader& m) {
    std::memcpy(h, m.raw.data(), h3::map::kHeaderSize);
    uint8_t* b = PutVcVector(a, h + 0x20, m.placeholders.size() * 4, false);
    if (b) std::memcpy(b, m.placeholders.data(), m.placeholders.size() * 4);
    for (size_t i = 0; i < 8; ++i) {
        const auto& v = m.slotHeroes[i];
        uint8_t* e = PutVcVector(a, h + h3::map::kSlotOffset + h3::map::kSlotSize * i + 0x34, v.size() * 0x14, false);
        for (size_t k = 0; k < v.size(); ++k) {
            P32(e + 0x14 * k, uint32_t(v[k].id));
            PutVcString(a, e + 0x14 * k + 4, v[k].name);
        }
    }
    std::memset(h + 0x2c0, 0, 0x10);
    const uint32_t nil = Nil();
    uint8_t* head = a.Alloc(0x30);
    std::vector<uint8_t*> nodes;
    for (const auto& kv : m.customHeroes) {
        uint8_t* n = a.Alloc(0x30);
        P32(n + 0x0c, uint32_t(kv.first));
        P32(n + 0x10, uint32_t(kv.second.portrait));
        PutVcString(a, n + 0x14, kv.second.name);
        P32(n + 0x24, kv.second.players);
        n[0x28] = 1;  // black
        nodes.push_back(n);
    }
    // A chain to the right: a valid search tree (the copy and the traversal do not rebalance).
    for (size_t i = 0; i < nodes.size(); ++i) {
        P32(nodes[i] + 0, nil);
        PPtr(nodes[i] + 4, i ? nodes[i - 1] : head);
        if (i + 1 < nodes.size()) PPtr(nodes[i] + 8, nodes[i + 1]);
        else P32(nodes[i] + 8, nil);
    }
    if (nodes.empty()) {
        PPtr(head + 0, head);
        P32(head + 4, nil);
        PPtr(head + 8, head);
    } else {
        PPtr(head + 0, nodes.front());
        PPtr(head + 4, nodes.front());
        PPtr(head + 8, nodes.back());
    }
    head[0x28] = 0;  // red (the head)
    PPtr(h + 0x2c4, head);
    P32(h + 0x2cc, uint32_t(nodes.size()));
    PutVcString(a, h + 0x2d0, m.name);
    PutVcString(a, h + 0x2e0, m.description);
}

void PutCampaign(Arena& a, uint8_t* c, const CampaignInfo& v) {
    c[0x00] = v.cheater;
    c[0x01] = v.avgScoreAbove350;
    c[0x02] = v.mapIndex;
    P32(c + 0x04, uint32_t(v.bigCampaignIndex));
    P32(c + 0x08, uint32_t(v.i08));
    c[0x0c] = v.crossoverArrayIndex;
    P32(c + 0x10, uint32_t(v.i10));
    PutVcString(a, c + 0x14, v.text);
    std::memcpy(c + 0x24, v.b24.data(), 0x15);
    uint8_t* heroes = PutVcVector(a, c + 0x3c, v.crossover.size() * 16, false);
    uint8_t* arts = PutVcVector(a, c + 0x4c, (v.crossover.size() + v.artifactsPastHeroes.size()) * 16, false);
    for (size_t i = 0; i < v.artifactsPastHeroes.size(); ++i) {
        const auto& past = v.artifactsPastHeroes[i];
        uint8_t* ab = PutVcVector(a, arts + 16 * (v.crossover.size() + i), past.size() * 8, false);
        if (ab) std::memcpy(ab, past.data(), past.size() * 8);
    }
    for (size_t i = 0; i < v.crossover.size(); ++i) {
        const CrossoverGroup& gr = v.crossover[i];
        uint8_t* hb = PutVcVector(a, heroes + 16 * i, gr.heroes.size() * h3::game::kHeroStateSize, false);
        for (size_t k = 0; k < gr.heroes.size(); ++k) PutHero(a, hb + k * h3::game::kHeroStateSize, gr.heroes[k]);
        uint8_t* ab = PutVcVector(a, arts + 16 * i, gr.artifacts.size() * 8, false);
        if (ab) std::memcpy(ab, gr.artifacts.data(), gr.artifacts.size() * 8);
    }
    uint8_t* sc = PutVcVector(a, c + 0x5c, v.scenarios.size() * 0x14, false);
    for (size_t i = 0; i < v.scenarios.size(); ++i) {
        uint8_t* e = sc + 0x14 * i;
        e[0x00] = v.scenarios[i].b00;
        P32(e + 0x04, uint32_t(v.scenarios[i].i04));
        P32(e + 0x08, uint32_t(v.scenarios[i].i08));
        e[0x0c] = v.scenarios[i].b0c;
        e[0x10] = v.scenarios[i].b10;
    }
    uint8_t* x = PutVcVector(a, c + 0x6c, v.i6c.size() * 4, false);
    if (x) std::memcpy(x, v.i6c.data(), v.i6c.size() * 4);
}

void PutFullMap(Arena& a, uint8_t* f, const SaveGameState& st) {
    const h3::map::FullMap& m = st.map;
    const h3::map::MapObjects& o = m.objects;
    // Cells.
    uint8_t* cells = a.Alloc(m.body.cells.size() * h3::map::kCellSize);
    for (size_t i = 0; i < m.body.cells.size(); ++i) {
        const h3::map::MapCell& c = m.body.cells[i];
        uint8_t* e = cells + i * h3::map::kCellSize;
        P32(e, c.setup);
        e[4] = c.terrain;
        e[5] = c.terrainSprite;
        e[6] = c.river;
        e[7] = c.riverSprite;
        e[8] = c.road;
        e[9] = c.roadSprite;
        P16(e + 0x0c, c.flags);
        uint8_t* d = PutVcVector(a, e + 0x0e, c.draws.size() * 4, false);
        for (size_t k = 0; k < c.draws.size(); ++k) {
            P16(d + 4 * k, c.draws[k].object);
            d[4 * k + 2] = c.draws[k].tile;
            d[4 * k + 3] = c.draws[k].layer;
        }
        P32(e + 0x1e, uint32_t(c.objectType));
        P16(e + 0x22, uint16_t(c.objectSubtype));
        P16(e + 0x24, c.drawnObject);
    }
    PPtr(f + fm::kCells, cells);
    P32(f + fm::kSize, uint32_t(m.body.size));
    f[fm::kUnder] = m.body.underground;
    // Templates and objects.
    uint8_t* t = PutVcVector(a, f + fm::kTemplates, o.templates.size() * 0x44, false);
    for (size_t i = 0; i < o.templates.size(); ++i) {
        const h3::map::ObjectTemplate& v = o.templates[i];
        uint8_t* e = t + 0x44 * i;
        PutVcString(a, e, v.defName);
        e[0x10] = v.width;
        e[0x11] = v.height;
        std::memcpy(e + 0x14, &v.colors, 8);
        std::memcpy(e + 0x1c, &v.passability, 8);
        std::memcpy(e + 0x24, &v.shadow, 8);
        std::memcpy(e + 0x2c, &v.entrances, 8);
        P32(e + 0x34, v.terrains);
        P32(e + 0x38, uint32_t(v.type));
        P32(e + 0x3c, uint32_t(v.subtype));
        e[0x40] = v.flat;
        P16(e + 0x42, v.index);
    }
    uint8_t* ob = PutVcVector(a, f + fm::kObjects, o.objects.size() * 0xc, false);
    for (size_t i = 0; i < o.objects.size(); ++i) {
        uint8_t* e = ob + 0xc * i;
        P32(e, o.objects[i].setup);
        e[4] = o.objects[i].x;
        e[5] = o.objects[i].y;
        e[6] = o.objects[i].z;
        P16(e + 8, o.objects[i].templateIndex);
        e[0xa] = o.objects[i].random;
    }
    uint8_t* tr = PutVcVector(a, f + fm::kTreasures, o.treasures.size() * 0x4c, false);
    for (size_t i = 0; i < o.treasures.size(); ++i) {
        uint8_t* e = tr + 0x4c * i;
        PutVcString(a, e, o.treasures[i].message);
        e[0x10] = o.treasures[i].hasGuards;
        PutArmy(e + 0x14, o.treasures[i].guards.types, o.treasures[i].guards.counts);
    }
    uint8_t* mo = PutVcVector(a, f + fm::kMonsters, o.monsterMessages.size() * 0x30, false);
    for (size_t i = 0; i < o.monsterMessages.size(); ++i) {
        uint8_t* e = mo + 0x30 * i;
        PutVcString(a, e, o.monsterMessages[i].message);
        std::memcpy(e + 0x10, o.monsterMessages[i].resources, 0x1c);
        P32(e + 0x2c, uint32_t(o.monsterMessages[i].artifact));
    }
    uint8_t* bb = PutVcVector(a, f + fm::kBlackBoxes, o.blackBoxes.size() * 0xe4, false);
    for (size_t i = 0; i < o.blackBoxes.size(); ++i) {
        const h3::map::BlackBox& v = o.blackBoxes[i];
        uint8_t* e = bb + 0xe4 * i;
        PutVcString(a, e, v.treasure.message);
        e[0x10] = v.treasure.hasGuards;
        PutArmy(e + 0x14, v.treasure.guards.types, v.treasure.guards.counts);
        e[0x4c] = v.hasTreasure;
        P32(e + 0x50, uint32_t(v.experience));
        P32(e + 0x54, uint32_t(v.mana));
        e[0x58] = uint8_t(v.morale);
        e[0x59] = uint8_t(v.luck);
        std::memcpy(e + 0x5c, v.resources, 0x1c);
        std::memcpy(e + 0x78, v.primary, 4);
        uint8_t* sk = PutVcVector(a, e + 0x7c, v.skills.size() * 8, false);
        for (size_t k = 0; k < v.skills.size(); ++k) {
            P32(sk + 8 * k, uint32_t(v.skills[k].first));
            P32(sk + 8 * k + 4, uint32_t(v.skills[k].second));
        }
        uint8_t* ar = PutVcVector(a, e + 0x8c, v.artifacts.size() * 4, false);
        if (ar) std::memcpy(ar, v.artifacts.data(), v.artifacts.size() * 4);
        uint8_t* sp = PutVcVector(a, e + 0x9c, v.spells.size() * 4, false);
        if (sp) std::memcpy(sp, v.spells.data(), v.spells.size() * 4);
        PutArmy(e + 0xac, v.creatures.types, v.creatures.counts);
    }
    // Quests (one object per quest, shared by index), seer huts and guards.
    std::vector<uint8_t*> quests;
    for (size_t i = 0; i < o.quests.size(); ++i)
        quests.push_back(PutQuest(a, o.quests[i], i < st.extras.questTails.size() ? st.extras.questTails[i]
                                                                                  : DefaultQuestTail(o.quests[i].type)));
    auto questPtr = [&](int32_t q) -> const void* { return q >= 0 && size_t(q) < quests.size() ? quests[size_t(q)] : nullptr; };
    uint8_t* sh = PutVcVector(a, f + fm::kSeerHuts, o.seerHuts.size() * 0x13, false);
    for (size_t i = 0; i < o.seerHuts.size(); ++i) {
        const h3::map::SeerHut& v = o.seerHuts[i];
        uint8_t* e = sh + 0x13 * i;
        PPtr(e, questPtr(v.quest));
        e[4] = v.visited;
        P32(e + 5, uint32_t(v.rewardType));
        P32(e + 9, uint32_t(v.reward));
        P32(e + 0xd, uint32_t(v.reward2));
        e[0x11] = v.name;
        e[0x12] = i < st.extras.seerHutByte12.size() ? st.extras.seerHutByte12[i] : 0;
    }
    uint8_t* gu = PutVcVector(a, f + fm::kGuards, o.questGuards.size() * 5, false);
    for (size_t i = 0; i < o.questGuards.size(); ++i) {
        PPtr(gu + 5 * i, questPtr(o.questGuards[i].quest));
        gu[5 * i + 4] = o.questGuards[i].visited;
    }
    uint8_t* ev = PutVcVector(a, f + fm::kEvents, m.events.size() * 0x34, false);
    for (size_t i = 0; i < m.events.size(); ++i) PutTimedEvent(a, ev + 0x34 * i, m.events[i]);
    // With SoD_SP's game::save link (an HD stand option run, task A2) its handler drops its event (the string's
    // destructor) and appends one (the vector grows, the old block freed): the list and its strings live in the
    // image's heap then (malloc ENG 0x617492; ENG only: the stand).
    if (h3::mod::SodSpLoaded() && !m.events.empty()) {
        auto exeAlloc = [](size_t n) { return static_cast<uint8_t*>(reinterpret_cast<void*(__cdecl*)(size_t)>(uintptr_t(0x617492))(n)); };
        uint8_t* block = exeAlloc(m.events.size() * 0x34);
        std::memcpy(block, ev, m.events.size() * 0x34);
        PPtr(f + fm::kEvents + 4, block);
        PPtr(f + fm::kEvents + 8, block + m.events.size() * 0x34);
        PPtr(f + fm::kEvents + 12, block + m.events.size() * 0x34);
        for (size_t i = 0; i < m.events.size(); ++i) {
            const std::string& text = m.events[i].text;
            if (text.empty()) continue;
            uint8_t* buf = exeAlloc(text.size() + 2);  // [refcount 0][chars][NUL]
            buf[0] = 0;
            std::memcpy(buf + 1, text.data(), text.size());
            buf[text.size() + 1] = 0;
            PPtr(block + 0x34 * i + 4, buf + 1);
        }
    }
    uint8_t* te = PutVcVector(a, f + fm::kTownEvents, o.townEvents.size() * 0x50, false);
    for (size_t i = 0; i < o.townEvents.size(); ++i) {
        uint8_t* e = te + 0x50 * i;
        PutTimedEvent(a, e, o.townEvents[i].event);
        e[0x34] = o.townEvents[i].town;
        std::memcpy(e + 0x38, &o.townEvents[i].buildings, 8);
        std::memcpy(e + 0x40, o.townEvents[i].creatures, 0xe);
    }
}

void PutPoints(Arena& a, uint8_t* at, const std::vector<uint32_t>& v, bool buffer) {
    uint8_t* b = PutVcVector(a, at, v.size() * 4, buffer);
    if (b && !v.empty()) std::memcpy(b, v.data(), v.size() * 4);
}

}  // namespace

uint8_t* PutQuest(Arena& a, const h3::map::Quest& q, const QuestTail& t) {
    uint8_t* e = a.Alloc(0x60);
    P32(e, uint32_t(s::kQuestVtables) + 0x3c * uint32_t(q.type - 1));
    e[4] = q.seerHut;
    PutVcString(a, e + 0x08, q.proposal);
    PutVcString(a, e + 0x18, q.progress);
    PutVcString(a, e + 0x28, q.completion);
    P32(e + 0x38, uint32_t(q.textVariant));
    P32(e + 0x3c, uint32_t(q.deadline));
    switch (q.type) {
    case 2: std::memcpy(e + 0x40, q.primary.data(), 4); break;
    case 3:
        P32(e + 0x40, q.value);
        P32(e + 0x44, t.f44);
        P32(e + 0x48, t.f48);
        break;
    case 4:
        P32(e + 0x40, q.value);
        P32(e + 0x44, t.f44);
        P16(e + 0x48, t.f48);
        e[0x4c] = t.f4c;
        break;
    case 5: {
        uint8_t* b = PutVcVector(a, e + 0x40, q.artifacts.size() * 4, false);
        if (b) std::memcpy(b, q.artifacts.data(), q.artifacts.size() * 4);
        break;
    }
    case 6: {
        uint8_t* c = PutVcVector(a, e + 0x40, q.creatureCounts.size() * 4, false);
        if (c) std::memcpy(c, q.creatureCounts.data(), q.creatureCounts.size() * 4);
        uint8_t* t6 = PutVcVector(a, e + 0x50, q.creatureTypes.size() * 4, false);
        if (t6) std::memcpy(t6, q.creatureTypes.data(), q.creatureTypes.size() * 4);
        break;
    }
    case 7: std::memcpy(e + 0x40, q.resources.data(), 0x1c); break;
    default: P32(e + 0x40, q.value); break;
    }
    return e;
}

ImageGame::ImageGame(const SaveGameState& st, uint8_t fill) : a_(fill), s_(st) {
    Arena& a = a_;
    g_ = a.Alloc(g::kSize);
    uint8_t* G = g_;
    PutCampaign(a, G + g::kCampaignInfo, st.campaignInfo);
    P16(G + g::kF1f454, uint16_t(st.f1f454));
    G[g::kF1f4d4] = st.f1f4d4;
    std::memcpy(G + g::kName, st.saveName.c_str(), st.saveName.size() < 0x15f ? st.saveName.size() + 1 : 0x15f);
    G[g::kF1f634] = st.f1f634;
    G[g::kF1f635] = uint8_t(st.f1f635);
    std::memcpy(G + g::kIsDead, st.isDead.data(), 8);
    std::memcpy(G + g::kDate, &st.date, 6);
    std::memcpy(G + g::kF1f644, st.f1f644.data(), 0x20);
    std::memcpy(G + g::kMerchant, st.artifactMerchant.data(), 0x1c);
    uint8_t* bm = PutVcVector(a, G + g::kBlackMarkets, st.blackMarkets.size() * 0x1c, st.extras.blackMarketsBuffer);
    for (size_t i = 0; i < st.blackMarkets.size(); ++i) std::memcpy(bm + 0x1c * i, st.blackMarkets[i].data(), 0x1c);
    P16(G + g::kGrail, uint16_t(st.grail.x));
    P16(G + g::kGrail + 2, uint16_t(st.grail.y));
    G[g::kGrail + 4] = st.grail.z;
    G[g::kGrail + 5] = st.grail.radius;
    G[g::kGrail + 6] = st.grail.present;
    P32(G + g::kMapKind, uint32_t(st.mapKind));
    G[g::kCheater] = st.cheater;
    std::memcpy(G + g::kSetup, st.setupOptions.data(), 0x1cc);
    PutHeader(a, G + g::kMapInfo, st.mapInfo);
    PutFullMap(a, G + g::kFullMap, st);
    for (size_t p = 0; p < 8; ++p) std::memcpy(G + g::kPlayers + 0x168 * p, st.players[p].raw.data(), 0x168);
    uint8_t* tw = PutVcVector(a, G + g::kTowns, st.towns.size() * h3::game::kTownStateSize, false);
    for (size_t i = 0; i < st.towns.size(); ++i) PutTown(a, tw + i * h3::game::kTownStateSize, st.towns[i]);
    for (size_t i = 0; i < st.heroes.size() && i < size_t(h3::game::kHeroCount); ++i)
        PutHero(a, G + g::kHeroes + i * h3::game::kHeroStateSize, st.heroes[i]);
    std::memcpy(G + g::kHeroOwner, st.scenario.heroOwner.data(), 0x9c);
    std::memcpy(G + g::kHiredBy, st.scenario.heroMayBeHiredBy.data(), 0x9c * 4);
    std::memcpy(G + g::kRandomArtifacts, st.randomArtifacts.data(), 0x90);
    std::memcpy(G + g::kArtifactBanned, st.scenario.artifactBanned.data(), 0x90);
    std::memcpy(G + g::kVisited, st.visited.data(), 0x20);
    std::memcpy(G + g::kKeymasters, st.keymasters.data(), 8);
    std::memcpy(G + g::kCartographers, st.cartographers.data(), 6);
    std::memcpy(G + g::kF4e372, st.f4e372.data(), 3);
    const h3::map::MapObjects& o = st.map.objects;
    uint8_t* si = PutVcVector(a, G + g::kSigns, o.signs.size() * 0x14, false);
    for (size_t i = 0; i < o.signs.size(); ++i) {
        si[0x14 * i] = o.signs[i].hasMessage;
        PutVcString(a, si + 0x14 * i + 4, o.signs[i].message);
    }
    uint8_t* mi = PutVcVector(a, G + g::kMines, o.mines.size() * 0x40, false);
    for (size_t i = 0; i < o.mines.size(); ++i) {
        uint8_t* e = mi + 0x40 * i;
        e[0] = o.mines[i].owner;
        e[1] = o.mines[i].type;
        e[2] = o.mines[i].abandoned;
        PutArmy(e + 4, o.mines[i].guards.types, o.mines[i].guards.counts);
        e[0x3c] = o.mines[i].x;
        e[0x3d] = o.mines[i].y;
        e[0x3e] = o.mines[i].z;
    }
    uint8_t* dw = PutVcVector(a, G + g::kDwellings, o.dwellings.size() * 0x5c, false);
    for (size_t i = 0; i < o.dwellings.size(); ++i) {
        const h3::map::Dwelling& v = o.dwellings[i];
        uint8_t* e = dw + 0x5c * i;
        e[0] = v.type;
        e[1] = v.subtype;
        std::memcpy(e + 4, v.creatures, 0x10);
        std::memcpy(e + 0x14, v.counts, 8);
        PutArmy(e + 0x1c, v.guards.types, v.guards.counts);
        e[0x54] = v.x;
        e[0x55] = v.y;
        e[0x56] = v.z;
        e[0x57] = v.owner;
        e[0x58] = v.unknown58;
    }
    uint8_t* ga = PutVcVector(a, G + g::kGarrisons, o.garrisons.size() * 0x40, false);
    for (size_t i = 0; i < o.garrisons.size(); ++i) {
        uint8_t* e = ga + 0x40 * i;
        e[0] = o.garrisons[i].owner;
        PutArmy(e + 4, o.garrisons[i].army.types, o.garrisons[i].army.counts);
        e[0x3c] = o.garrisons[i].removable;
        e[0x3d] = o.garrisons[i].x;
        e[0x3e] = o.garrisons[i].y;
        e[0x3f] = o.garrisons[i].z;
    }
    uint8_t* bo = PutVcVector(a, G + g::kBoats, o.boats.size() * 0x28, false);
    for (size_t i = 0; i < o.boats.size(); ++i) {
        const h3::map::Boat& v = o.boats[i];
        uint8_t* e = bo + 0x28 * i;
        P16(e, v.x);
        P16(e + 2, v.y);
        P16(e + 4, v.z);
        e[6] = v.obscuring;
        const uint32_t w = (uint32_t(v.px) & 0x3ff) | (uint32_t(v.py) & 0x3ff) << 16 | (uint32_t(v.pz) & 0xf) << 26 |
                           (i < st.extras.boatPositionBits.size() ? st.extras.boatPositionBits[i] : 0);
        P32(e + 7, w);
        P32(e + 0xc, uint32_t(v.cellObjectType));
        e[0x10] = v.cellEntrance;
        P32(e + 0x14, v.cellSetup);
        e[0x18] = v.active;
        e[0x19] = v.index;
        e[0x1a] = v.subtype;
        e[0x1b] = v.unknown1b;
        e[0x1c] = v.owner;
        P32(e + 0x20, uint32_t(v.hero));
        e[0x24] = v.unknown24;
    }
    uint8_t* un = PutVcVector(a, G + g::kUniversities, st.universities.size() * 0x10, st.extras.universitiesBuffer);
    for (size_t i = 0; i < st.universities.size(); ++i) std::memcpy(un + 0x10 * i, st.universities[i].data(), 0x10);
    uint8_t* bk = PutVcVector(a, G + g::kBanks, st.creatureBanks.size() * 0x6c, false);
    for (size_t i = 0; i < st.creatureBanks.size(); ++i) {
        uint8_t* e = bk + 0x6c * i;
        std::memcpy(e, st.creatureBanks[i].raw.data(), 0x59);
        uint8_t* l = PutVcVector(a, e + 0x5c, st.creatureBanks[i].list.size() * 4, st.creatureBanks[i].hasBuffer);
        if (l && !st.creatureBanks[i].list.empty())
            std::memcpy(l, st.creatureBanks[i].list.data(), st.creatureBanks[i].list.size() * 4);
    }
    G[g::kObeliskCount] = st.obeliskCount;
    std::memcpy(G + g::kObeliskVisited, st.obeliskVisited.data(), 0x30);
    std::memcpy(G + g::kRumorText, st.rumour.text.c_str(),
                st.rumour.text.size() < h3::map::kRumourTextSize ? st.rumour.text.size() : h3::map::kRumourTextSize);
    std::memcpy(G + g::kF4e546, st.rumour.cannedUsed.data(), 0x100);
    uint8_t* ru = PutVcVector(a, G + g::kRumors, st.scenario.rumors.size() * 0x14, false);
    for (size_t i = 0; i < st.scenario.rumors.size(); ++i) {
        PutVcString(a, ru + 0x14 * i, st.scenario.rumors[i].text);
        ru[0x14 * i + 0x10] = st.scenario.rumors[i].used;
    }
    std::memcpy(G + g::kBannedSkills, st.scenario.bannedSkills.data(), 0x1c);
    for (size_t i = 0; i < 8; ++i) {
        PutPoints(a, G + g::kTwoWay + 0x10 * i, st.monolithsTwoWay[i], st.extras.monolithsTwoWayBuffer[i]);
        PutPoints(a, G + g::kOneWay + 0x10 * i, st.monolithsOneWay[i], st.extras.monolithsOneWayBuffer[i]);
    }
    PutPoints(a, G + g::kWhirlpools, st.whirlpools, st.extras.whirlpoolsBuffer);
    PutPoints(a, G + g::kGatePositions, st.gates.positions, st.extras.gatePositionsBuffer);
    PutPoints(a, G + g::kGateExits, std::vector<uint32_t>(st.gates.exits.begin(), st.gates.exits.end()),
              st.extras.gateExitsBuffer);
    uint8_t* rec = PutVcVector(a, G + g::kRecords, st.records.size() * 4, false);
    for (size_t i = 0; i < st.records.size(); ++i) {
        const EventRecord& e = st.records[i];
        uint8_t* r = a.Alloc(0x20);
        std::memcpy(r, e.raw.data(), 0x20);
        P32(r, uint32_t(s::kRecordVtables) + 0x18 * uint32_t(e.type - 1));
        if (e.type == kRecordShroud) {
            r[4] = e.shroud.player;
            uint8_t* b = PutVcVector(a, r + 8, e.shroud.entries.size() * 8, false);
            for (size_t k = 0; k < e.shroud.entries.size(); ++k) {
                const h3::map::ShroudEntry& x = e.shroud.entries[k];
                P16(b + 8 * k, x.x);
                P16(b + 8 * k + 2, x.yz);
                P16(b + 8 * k + 4, x.before);
                P16(b + 8 * k + 6, x.after);
            }
        } else if (e.type == kRecordMoveHero || e.type == kRecordTeleport || e.type == kRecordHideHero ||
                   e.type == kRecordShowHero) {
            if (!e.heroNull) {
                uint8_t* h = a.Alloc(0x20);
                P32(h + 0x1a, uint32_t(e.hero));
                PPtr(r + 8, h);
            }
        } else if (e.type == kRecordHideBoat || e.type == kRecordShowBoat) {
            uint8_t* b = a.Alloc(0x28);
            b[0x19] = e.boat;
            PPtr(r + 8, b);
        }
        PPtr(rec + 4 * i, r);
    }
    // pH3TileVision.
    vision_ = a.Alloc(st.map.body.tileVision.size());
    if (!st.map.body.tileVision.empty())
        std::memcpy(vision_, st.map.body.tileVision.data(), st.map.body.tileVision.size());
}

ImageGame::~ImageGame() { Restore(); }

void ImageGame::Use() {
    if (used_) return;
    used_ = true;
    saved_[0] = *At<uint32_t>(s::kMain);
    saved_[1] = *At<uint32_t>(s::kTileVision);
    saved_[2] = *At<uint32_t>(s::kMapWidth);
    saved_[3] = *At<uint32_t>(uint32_t(s::kMapWidth) + 4);
    saved_[4] = *At<uint8_t>(s::kCampaign);
    saved_[5] = *At<uint32_t>(s::kCurrentPlayer);
    saved_[6] = *At<uint8_t>(s::kG69955c);
    *At<uint32_t>(s::kMain) = uint32_t(uintptr_t(g_));
    *At<uint32_t>(s::kTileVision) = uint32_t(uintptr_t(vision_));
    *At<int32_t>(s::kMapWidth) = s_.scenario.mapWidth;
    *At<int32_t>(uint32_t(s::kMapWidth) + 4) = s_.scenario.mapHeight;
    *At<uint8_t>(s::kCampaign) = s_.campaign;
    *At<int32_t>(s::kCurrentPlayer) = s_.currentPlayer;
    *At<uint8_t>(s::kG69955c) = s_.g69955c;
}

void ImageGame::Restore() {
    if (!used_) return;
    used_ = false;
    *At<uint32_t>(s::kMain) = saved_[0];
    *At<uint32_t>(s::kTileVision) = saved_[1];
    *At<uint32_t>(s::kMapWidth) = saved_[2];
    *At<uint32_t>(uint32_t(s::kMapWidth) + 4) = saved_[3];
    *At<uint8_t>(s::kCampaign) = uint8_t(saved_[4]);
    *At<uint32_t>(s::kCurrentPlayer) = saved_[5];
    *At<uint8_t>(s::kG69955c) = uint8_t(saved_[6]);
}

// ---- The image's game object into a SaveGameState ----

namespace {

h3::game::HeroState ImageHero(const uint8_t* e) {
    h3::game::HeroState h;
    h3::game::HeroFromBytes(e, h);
    h.biography = VcStr(e + h3::game::kHeroBiographyOffset);
    return h;
}

template <class E>
void ImageTimedEvent(const uint8_t* e, E& v) {
    v.text = VcStr(e);
    std::memcpy(v.resources, e + 0x10, 0x1c);
    v.players = e[0x2c];
    v.humans = e[0x2d];
    v.computers = e[0x2e];
    v.firstDay = U16At(e + 0x30);
    v.period = U16At(e + 0x32);
}

std::vector<uint32_t> ImagePoints(const uint8_t* v, bool& buffer) {
    const Vec p = ReadVec(v, 4);
    buffer = p.buffer;
    std::vector<uint32_t> out(p.count);
    if (p.count) std::memcpy(out.data(), p.begin, p.count * 4);
    return out;
}

void ImageHeader(const uint8_t* h, h3::map::MapHeader& m) {
    std::memcpy(m.raw.data(), h, h3::map::kHeaderSize);
    const Vec pl = ReadVec(h + 0x20, 4);
    m.placeholders.assign(pl.count, 0);
    if (pl.count) std::memcpy(m.placeholders.data(), pl.begin, pl.count * 4);
    for (size_t i = 0; i < 8; ++i) {
        const Vec v = ReadVec(h + h3::map::kSlotOffset + h3::map::kSlotSize * i + 0x34, 0x14);
        m.slotHeroes[i].clear();
        for (size_t k = 0; k < v.count; ++k)
            m.slotHeroes[i].push_back({int32_t(U32At(v.begin + 0x14 * k)), VcStr(v.begin + 0x14 * k + 4)});
    }
    m.customHeroes.clear();
    const uint8_t* head = Ptr(h + 0x2c4);
    if (head && Ptr(head) != head) {
        const uint8_t* nil = Ptr(Ptr(head));
        struct Walk {
            const uint8_t* nil;
            h3::map::MapHeader& m;
            void Go(const uint8_t* n, int depth) {
                if (!n || n == nil || depth > 400) return;
                Go(Ptr(n), depth + 1);
                h3::map::CustomHero c;
                c.portrait = int32_t(U32At(n + 0x10));
                c.name = VcStr(n + 0x14);
                c.players = n[0x24];
                m.customHeroes[int32_t(U32At(n + 0xc))] = c;
                Go(Ptr(n + 8), depth + 1);
            }
        } w{nil, m};
        w.Go(Ptr(head + 4), 0);
    }
    m.name = VcStr(h + 0x2d0);
    m.description = VcStr(h + 0x2e0);
}

}  // namespace

void ReadImageGame(const uint8_t* G, SaveGameState& st) {
    st.campaign = *At<uint8_t>(s::kCampaign);
    st.mapKind = int32_t(U32At(G + g::kMapKind));
    ImageHeader(G + g::kMapInfo, st.mapInfo);
    std::memcpy(st.setupOptions.data(), G + g::kSetup, 0x1cc);
    {
        const uint8_t* c = G + g::kCampaignInfo;
        CampaignInfo& v = st.campaignInfo;
        v.cheater = c[0];
        v.avgScoreAbove350 = c[1];
        v.mapIndex = c[2];
        v.bigCampaignIndex = int32_t(U32At(c + 4));
        v.i08 = int32_t(U32At(c + 8));
        v.crossoverArrayIndex = c[0xc];
        v.i10 = int32_t(U32At(c + 0x10));
        v.text = VcStr(c + 0x14);
        std::memcpy(v.b24.data(), c + 0x24, 0x15);
        const Vec heroes = ReadVec(c + 0x3c, 16), arts = ReadVec(c + 0x4c, 16);
        v.crossover.assign(heroes.count, CrossoverGroup{});
        for (size_t i = 0; i < heroes.count; ++i) {
            const Vec hv = ReadVec(heroes.begin + 16 * i, h3::game::kHeroStateSize);
            for (size_t k = 0; k < hv.count; ++k)
                v.crossover[i].heroes.push_back(ImageHero(hv.begin + k * h3::game::kHeroStateSize));
            if (i < arts.count) {
                const Vec av = ReadVec(arts.begin + 16 * i, 8);
                v.crossover[i].artifacts.resize(av.count);
                if (av.count) std::memcpy(v.crossover[i].artifacts.data(), av.begin, av.count * 8);
            }
        }
        v.artifactsPastHeroes.clear();
        for (size_t i = heroes.count; i < arts.count; ++i) {
            const Vec av = ReadVec(arts.begin + 16 * i, 8);
            v.artifactsPastHeroes.emplace_back(av.count);
            if (av.count) std::memcpy(v.artifactsPastHeroes.back().data(), av.begin, av.count * 8);
        }
        const Vec sc = ReadVec(c + 0x5c, 0x14);
        v.scenarios.resize(sc.count);
        for (size_t i = 0; i < sc.count; ++i) {
            const uint8_t* e = sc.begin + 0x14 * i;
            v.scenarios[i] = {e[0], int32_t(U32At(e + 4)), int32_t(U32At(e + 8)), e[0xc], e[0x10]};
        }
        const Vec x = ReadVec(c + 0x6c, 4);
        v.i6c.resize(x.count);
        if (x.count) std::memcpy(v.i6c.data(), x.begin, x.count * 4);
    }
    st.saveName = reinterpret_cast<const char*>(G + g::kName);
    st.f1f454 = int16_t(U16At(G + g::kF1f454));
    st.f1f635 = int8_t(G[g::kF1f635]);
    std::memcpy(st.isDead.data(), G + g::kIsDead, 8);
    st.currentPlayer = *At<int32_t>(s::kCurrentPlayer);
    st.g69955c = *At<uint8_t>(s::kG69955c);
    std::memcpy(st.scenario.artifactBanned.data(), G + g::kArtifactBanned, 0x90);
    std::memcpy(st.randomArtifacts.data(), G + g::kRandomArtifacts, 0x90);
    std::memcpy(st.scenario.bannedSkills.data(), G + g::kBannedSkills, 0x1c);
    {
        size_t n = 0;
        while (n < h3::map::kRumourTextSize && G[g::kRumorText + n]) ++n;
        st.rumour.text.assign(reinterpret_cast<const char*>(G + g::kRumorText), n);
    }
    std::memcpy(st.rumour.cannedUsed.data(), G + g::kF4e546, 0x100);
    const Vec ru = ReadVec(G + g::kRumors, 0x14);
    st.scenario.rumors.resize(ru.count);
    for (size_t i = 0; i < ru.count; ++i) {
        st.scenario.rumors[i].text = VcStr(ru.begin + 0x14 * i);
        st.scenario.rumors[i].used = ru.begin[0x14 * i + 0x10];
    }
    const Vec bm = ReadVec(G + g::kBlackMarkets, 0x1c);
    st.extras.blackMarketsBuffer = bm.buffer;
    st.blackMarkets.resize(bm.count);
    for (size_t i = 0; i < bm.count; ++i) std::memcpy(st.blackMarkets[i].data(), bm.begin + 0x1c * i, 0x1c);
    // NewfullMap.
    const uint8_t* F = G + g::kFullMap;
    h3::map::FullMap& m = st.map;
    m.body.size = int32_t(U32At(F + fm::kSize));
    m.body.underground = F[fm::kUnder];
    const size_t ncells = size_t(m.body.underground ? 2 : 1) * size_t(m.body.size) * size_t(m.body.size);
    m.body.cells.assign(ncells, h3::map::MapCell{});
    const uint8_t* cells = Ptr(F + fm::kCells);
    for (size_t i = 0; cells && i < ncells; ++i) {
        const uint8_t* e = cells + i * h3::map::kCellSize;
        h3::map::MapCell& c = m.body.cells[i];
        c.setup = U32At(e);
        c.terrain = e[4];
        c.terrainSprite = e[5];
        c.river = e[6];
        c.riverSprite = e[7];
        c.road = e[8];
        c.roadSprite = e[9];
        c.flags = U16At(e + 0xc);
        const Vec d = ReadVec(e + 0xe, 4);
        c.draws.resize(d.count);
        for (size_t k = 0; k < d.count; ++k)
            c.draws[k] = {U16At(d.begin + 4 * k), d.begin[4 * k + 2], d.begin[4 * k + 3]};
        c.objectType = int32_t(U32At(e + 0x1e));
        c.objectSubtype = int16_t(U16At(e + 0x22));
        c.drawnObject = U16At(e + 0x24);
    }
    st.scenario.mapWidth = *At<int32_t>(s::kMapWidth);
    st.scenario.mapHeight = *At<int32_t>(uint32_t(s::kMapWidth) + 4);
    {
        const size_t n = size_t(m.body.underground + 1) * size_t(st.scenario.mapWidth) * size_t(st.scenario.mapHeight) * 2;
        const uint8_t* v = Ptr(At<uint8_t>(s::kTileVision));
        m.body.tileVision.assign(n, 0);
        // At most what NewfullMap::init allocated for the full map (((twoLayers != 0) + 1) * size * size shorts): the
        // image's state before a newMap is what earlier tests left, and its map width globals can name another map
        // than the full map's buffer (cov26: the read ran past the block and faulted at a block ending a committed
        // region, depending on the heap layout).
        const size_t allocated = ncells * 2;
        if (v && n) std::memcpy(m.body.tileVision.data(), v, std::min(n, allocated));
    }
    h3::map::MapObjects& o = m.objects;
    const Vec t = ReadVec(F + fm::kTemplates, 0x44);
    o.templates.resize(t.count);
    for (size_t i = 0; i < t.count; ++i) {
        const uint8_t* e = t.begin + 0x44 * i;
        h3::map::ObjectTemplate& v = o.templates[i];
        v.defName = VcStr(e);
        v.width = e[0x10];
        v.height = e[0x11];
        std::memcpy(&v.colors, e + 0x14, 8);
        std::memcpy(&v.passability, e + 0x1c, 8);
        std::memcpy(&v.shadow, e + 0x24, 8);
        std::memcpy(&v.entrances, e + 0x2c, 8);
        v.terrains = U32At(e + 0x34);
        v.type = int32_t(U32At(e + 0x38));
        v.subtype = int32_t(U32At(e + 0x3c));
        v.flat = e[0x40];
        v.index = U16At(e + 0x42);
    }
    const Vec ob = ReadVec(F + fm::kObjects, 0xc);
    o.objects.resize(ob.count);
    for (size_t i = 0; i < ob.count; ++i) {
        const uint8_t* e = ob.begin + 0xc * i;
        o.objects[i].setup = U32At(e);
        o.objects[i].x = e[4];
        o.objects[i].y = e[5];
        o.objects[i].z = e[6];
        o.objects[i].templateIndex = U16At(e + 8);
        o.objects[i].random = e[0xa];
    }
    const Vec tr = ReadVec(F + fm::kTreasures, 0x4c);
    o.treasures.resize(tr.count);
    for (size_t i = 0; i < tr.count; ++i) {
        const uint8_t* e = tr.begin + 0x4c * i;
        o.treasures[i].message = VcStr(e);
        o.treasures[i].hasGuards = e[0x10];
        ReadArmy(e + 0x14, o.treasures[i].guards.types, o.treasures[i].guards.counts);
    }
    const Vec mo = ReadVec(F + fm::kMonsters, 0x30);
    o.monsterMessages.resize(mo.count);
    for (size_t i = 0; i < mo.count; ++i) {
        const uint8_t* e = mo.begin + 0x30 * i;
        o.monsterMessages[i].message = VcStr(e);
        std::memcpy(o.monsterMessages[i].resources, e + 0x10, 0x1c);
        o.monsterMessages[i].artifact = int32_t(U32At(e + 0x2c));
    }
    const Vec bb = ReadVec(F + fm::kBlackBoxes, 0xe4);
    o.blackBoxes.resize(bb.count);
    for (size_t i = 0; i < bb.count; ++i) {
        const uint8_t* e = bb.begin + 0xe4 * i;
        h3::map::BlackBox& v = o.blackBoxes[i];
        v.treasure.message = VcStr(e);
        v.treasure.hasGuards = e[0x10];
        ReadArmy(e + 0x14, v.treasure.guards.types, v.treasure.guards.counts);
        v.hasTreasure = e[0x4c];
        v.experience = int32_t(U32At(e + 0x50));
        v.mana = int32_t(U32At(e + 0x54));
        v.morale = int8_t(e[0x58]);
        v.luck = int8_t(e[0x59]);
        std::memcpy(v.resources, e + 0x5c, 0x1c);
        std::memcpy(v.primary, e + 0x78, 4);
        const Vec sk = ReadVec(e + 0x7c, 8);
        v.skills.clear();
        for (size_t k = 0; k < sk.count; ++k)
            v.skills.push_back({int32_t(U32At(sk.begin + 8 * k)), int32_t(U32At(sk.begin + 8 * k + 4))});
        const Vec ar = ReadVec(e + 0x8c, 4), sp = ReadVec(e + 0x9c, 4);
        v.artifacts.resize(ar.count);
        if (ar.count) std::memcpy(v.artifacts.data(), ar.begin, ar.count * 4);
        v.spells.resize(sp.count);
        if (sp.count) std::memcpy(v.spells.data(), sp.begin, sp.count * 4);
        ReadArmy(e + 0xac, v.creatures.types, v.creatures.counts);
    }
    // Quests: one model quest per distinct object, in the order of the huts and guards.
    o.quests.clear();
    st.extras.questTails.clear();
    std::map<const uint8_t*, int32_t> questIndex;
    auto quest = [&](const uint8_t* q) -> int32_t {
        if (!q) return -1;
        auto it = questIndex.find(q);
        if (it != questIndex.end()) return it->second;
        h3::map::Quest v;
        v.type = int32_t((U32At(q) - uint32_t(s::kQuestVtables)) / 0x3c + 1);
        v.seerHut = q[4];
        v.proposal = VcStr(q + 0x08);
        v.progress = VcStr(q + 0x18);
        v.completion = VcStr(q + 0x28);
        v.textVariant = int32_t(U32At(q + 0x38));
        v.deadline = int32_t(U32At(q + 0x3c));
        QuestTail tail = DefaultQuestTail(v.type);
        switch (v.type) {
        case 2: std::memcpy(v.primary.data(), q + 0x40, 4); break;
        case 3:
            v.value = U32At(q + 0x40);
            tail.f44 = U32At(q + 0x44);
            tail.f48 = q[0x48];
            break;
        case 4:
            v.value = U32At(q + 0x40);
            tail.f44 = U32At(q + 0x44);
            tail.f48 = U16At(q + 0x48);
            tail.f4c = q[0x4c];
            break;
        case 5: {
            const Vec a = ReadVec(q + 0x40, 4);
            v.artifacts.resize(a.count);
            if (a.count) std::memcpy(v.artifacts.data(), a.begin, a.count * 4);
            break;
        }
        case 6: {
            const Vec c = ReadVec(q + 0x40, 4), ty = ReadVec(q + 0x50, 4);
            v.creatureCounts.resize(c.count);
            if (c.count) std::memcpy(v.creatureCounts.data(), c.begin, c.count * 4);
            v.creatureTypes.resize(ty.count);
            if (ty.count) std::memcpy(v.creatureTypes.data(), ty.begin, ty.count * 4);
            break;
        }
        case 7: std::memcpy(v.resources.data(), q + 0x40, 0x1c); break;
        default: v.value = U32At(q + 0x40); break;
        }
        o.quests.push_back(v);
        st.extras.questTails.push_back(tail);
        return questIndex[q] = int32_t(o.quests.size() - 1);
    };
    const Vec sh = ReadVec(F + fm::kSeerHuts, 0x13);
    o.seerHuts.resize(sh.count);
    st.extras.seerHutByte12.assign(sh.count, 0);
    for (size_t i = 0; i < sh.count; ++i) {
        const uint8_t* e = sh.begin + 0x13 * i;
        h3::map::SeerHut& v = o.seerHuts[i];
        v.quest = quest(Ptr(e));
        v.visited = e[4];
        v.rewardType = int32_t(U32At(e + 5));
        v.reward = int32_t(U32At(e + 9));
        v.reward2 = int32_t(U32At(e + 0xd));
        v.name = e[0x11];
        st.extras.seerHutByte12[i] = e[0x12];
    }
    const Vec gu = ReadVec(F + fm::kGuards, 5);
    o.questGuards.resize(gu.count);
    for (size_t i = 0; i < gu.count; ++i) {
        o.questGuards[i].quest = quest(Ptr(gu.begin + 5 * i));
        o.questGuards[i].visited = gu.begin[5 * i + 4];
    }
    const Vec ev = ReadVec(F + fm::kEvents, 0x34);
    m.events.resize(ev.count);
    for (size_t i = 0; i < ev.count; ++i) ImageTimedEvent(ev.begin + 0x34 * i, m.events[i]);
    const Vec te = ReadVec(F + fm::kTownEvents, 0x50);
    o.townEvents.resize(te.count);
    for (size_t i = 0; i < te.count; ++i) {
        const uint8_t* e = te.begin + 0x50 * i;
        ImageTimedEvent(e, o.townEvents[i].event);
        o.townEvents[i].town = e[0x34];
        std::memcpy(&o.townEvents[i].buildings, e + 0x38, 8);
        std::memcpy(o.townEvents[i].creatures, e + 0x40, 0xe);
    }
    // The game lists.
    const Vec si = ReadVec(G + g::kSigns, 0x14);
    o.signs.resize(si.count);
    for (size_t i = 0; i < si.count; ++i) {
        o.signs[i].hasMessage = si.begin[0x14 * i];
        o.signs[i].message = VcStr(si.begin + 0x14 * i + 4);
    }
    const Vec mi = ReadVec(G + g::kMines, 0x40);
    o.mines.resize(mi.count);
    for (size_t i = 0; i < mi.count; ++i) {
        const uint8_t* e = mi.begin + 0x40 * i;
        o.mines[i].owner = e[0];
        o.mines[i].type = e[1];
        o.mines[i].abandoned = e[2];
        ReadArmy(e + 4, o.mines[i].guards.types, o.mines[i].guards.counts);
        o.mines[i].x = e[0x3c];
        o.mines[i].y = e[0x3d];
        o.mines[i].z = e[0x3e];
    }
    const Vec dw = ReadVec(G + g::kDwellings, 0x5c);
    o.dwellings.resize(dw.count);
    for (size_t i = 0; i < dw.count; ++i) {
        const uint8_t* e = dw.begin + 0x5c * i;
        h3::map::Dwelling& v = o.dwellings[i];
        v.type = e[0];
        v.subtype = e[1];
        std::memcpy(v.creatures, e + 4, 0x10);
        std::memcpy(v.counts, e + 0x14, 8);
        ReadArmy(e + 0x1c, v.guards.types, v.guards.counts);
        v.x = e[0x54];
        v.y = e[0x55];
        v.z = e[0x56];
        v.owner = e[0x57];
        v.unknown58 = e[0x58];
    }
    const Vec ga = ReadVec(G + g::kGarrisons, 0x40);
    o.garrisons.resize(ga.count);
    for (size_t i = 0; i < ga.count; ++i) {
        const uint8_t* e = ga.begin + 0x40 * i;
        o.garrisons[i].owner = e[0];
        ReadArmy(e + 4, o.garrisons[i].army.types, o.garrisons[i].army.counts);
        o.garrisons[i].removable = e[0x3c];
        o.garrisons[i].x = e[0x3d];
        o.garrisons[i].y = e[0x3e];
        o.garrisons[i].z = e[0x3f];
    }
    const Vec bo = ReadVec(G + g::kBoats, 0x28);
    o.boats.resize(bo.count);
    st.extras.boatPositionBits.assign(bo.count, 0);
    for (size_t i = 0; i < bo.count; ++i) {
        const uint8_t* e = bo.begin + 0x28 * i;
        h3::map::Boat& v = o.boats[i];
        v.x = U16At(e);
        v.y = U16At(e + 2);
        v.z = U16At(e + 4);
        v.obscuring = e[6];
        const uint32_t w = U32At(e + 7);
        v.px = uint16_t(w & 0x3ff);
        v.py = uint16_t((w >> 16) & 0x3ff);
        v.pz = uint8_t((w >> 26) & 0xf);
        st.extras.boatPositionBits[i] = w & ~(0x3ffu | 0x3ffu << 16 | 0xfu << 26);
        v.cellObjectType = int32_t(U32At(e + 0xc));
        v.cellEntrance = e[0x10];
        v.cellSetup = U32At(e + 0x14);
        v.active = e[0x18];
        v.index = e[0x19];
        v.subtype = e[0x1a];
        v.unknown1b = e[0x1b];
        v.owner = e[0x1c];
        v.hero = int32_t(U32At(e + 0x20));
        v.unknown24 = e[0x24];
    }
    st.obeliskCount = G[g::kObeliskCount];
    std::memcpy(st.obeliskVisited.data(), G + g::kObeliskVisited, 0x30);
    for (size_t p = 0; p < 8; ++p) std::memcpy(st.players[p].raw.data(), G + g::kPlayers + 0x168 * p, 0x168);
    const Vec tw = ReadVec(G + g::kTowns, h3::game::kTownStateSize);
    st.towns.resize(tw.count);
    for (size_t i = 0; i < tw.count; ++i) {
        const uint8_t* e = tw.begin + i * h3::game::kTownStateSize;
        h3::game::TownFromBytes(e, st.towns[i]);
        st.towns[i].name = VcStr(e + h3::game::kTownNameOffset);
    }
    st.heroes.resize(h3::game::kHeroCount);
    for (size_t i = 0; i < st.heroes.size(); ++i) st.heroes[i] = ImageHero(G + g::kHeroes + i * h3::game::kHeroStateSize);
    std::memcpy(st.scenario.heroOwner.data(), G + g::kHeroOwner, 0x9c);
    std::memcpy(st.scenario.heroMayBeHiredBy.data(), G + g::kHiredBy, 0x9c * 4);
    st.f1f4d4 = G[g::kF1f4d4];
    st.f1f634 = G[g::kF1f634];
    st.grail.x = int16_t(U16At(G + g::kGrail));
    st.grail.y = int16_t(U16At(G + g::kGrail + 2));
    st.grail.z = G[g::kGrail + 4];
    st.grail.radius = G[g::kGrail + 5];
    st.grail.present = G[g::kGrail + 6];
    st.cheater = G[g::kCheater];
    std::memcpy(&st.date, G + g::kDate, 6);
    std::memcpy(st.f1f644.data(), G + g::kF1f644, 0x20);
    std::memcpy(st.artifactMerchant.data(), G + g::kMerchant, 0x1c);
    std::memcpy(st.visited.data(), G + g::kVisited, 0x20);
    std::memcpy(st.keymasters.data(), G + g::kKeymasters, 8);
    std::memcpy(st.cartographers.data(), G + g::kCartographers, 6);
    std::memcpy(st.f4e372.data(), G + g::kF4e372, 3);
    for (size_t i = 0; i < 8; ++i) {
        st.monolithsTwoWay[i] = ImagePoints(G + g::kTwoWay + 0x10 * i, st.extras.monolithsTwoWayBuffer[i]);
        st.monolithsOneWay[i] = ImagePoints(G + g::kOneWay + 0x10 * i, st.extras.monolithsOneWayBuffer[i]);
    }
    st.whirlpools = ImagePoints(G + g::kWhirlpools, st.extras.whirlpoolsBuffer);
    st.gates.positions = ImagePoints(G + g::kGatePositions, st.extras.gatePositionsBuffer);
    const std::vector<uint32_t> exits = ImagePoints(G + g::kGateExits, st.extras.gateExitsBuffer);
    st.gates.exits.assign(exits.begin(), exits.end());
    const Vec un = ReadVec(G + g::kUniversities, 0x10);
    st.extras.universitiesBuffer = un.buffer;
    st.universities.resize(un.count);
    for (size_t i = 0; i < un.count; ++i) std::memcpy(st.universities[i].data(), un.begin + 0x10 * i, 0x10);
    const Vec bk = ReadVec(G + g::kBanks, 0x6c);
    st.creatureBanks.resize(bk.count);
    for (size_t i = 0; i < bk.count; ++i) {
        const uint8_t* e = bk.begin + 0x6c * i;
        std::memcpy(st.creatureBanks[i].raw.data(), e, 0x59);
        bool buffer = false;
        const std::vector<uint32_t> list = ImagePoints(e + 0x5c, buffer);
        st.creatureBanks[i].list.assign(list.begin(), list.end());
        st.creatureBanks[i].hasBuffer = buffer;
    }
    const Vec rec = ReadVec(G + g::kRecords, 4);
    st.records.resize(rec.count);
    for (size_t i = 0; i < rec.count; ++i) {
        const uint8_t* r = Ptr(rec.begin + 4 * i);
        EventRecord& e = st.records[i];
        if (!r) continue;
        e.type = uint8_t((U32At(r) - uint32_t(s::kRecordVtables)) / 0x18 + 1);
        std::memcpy(e.raw.data(), r, 0x20);
        if (e.type == kRecordShroud) {
            e.shroud.player = r[4];
            const Vec v = ReadVec(r + 8, 8);
            e.shroud.entries.resize(v.count);
            for (size_t k = 0; k < v.count; ++k)
                e.shroud.entries[k] = {U16At(v.begin + 8 * k), U16At(v.begin + 8 * k + 2), U16At(v.begin + 8 * k + 4),
                                       U16At(v.begin + 8 * k + 6)};
        } else if (e.type == kRecordMoveHero || e.type == kRecordTeleport || e.type == kRecordHideHero ||
                   e.type == kRecordShowHero) {
            const uint8_t* aux = Ptr(r + 8);
            e.heroNull = !aux;
            e.hero = aux ? int32_t(U32At(aux + 0x1a)) : -1;
        } else if (const uint8_t* aux = Ptr(r + 8); aux && (e.type == kRecordHideBoat || e.type == kRecordShowBoat)) {
            e.boat = aux[0x19];
        }
    }
}

}  // namespace savetest
