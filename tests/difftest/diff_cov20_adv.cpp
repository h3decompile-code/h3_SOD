// Branch coverage round 20, the adventure side: direct cases for test rows of re/audit/branch_gaps.csv that the larger
// stands do not reach (re/notes/cov20-adv.md). Each test names the rows it is for.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hero_stand.h"
#include "h3/map/quest_texts.h"
#include "h3/res/def.h"
#include "h3/res/resources.h"
#include "test.h"

using namespace herotest;

namespace {
namespace c20 {
constexpr ref::Addr kMonsterLocation = {0x4cebd0, 0};  // thiscall game::getMonsterLocationByIdentifier(point*, id)
                                                       // (GOG 0x4cef10)
constexpr ref::Addr kResourceCtor = {0x558970, 0};     // thiscall resource::resource(name, type) (GOG 0x558720)
constexpr ref::Addr kResourceDispose = {0x55d300, 0};  // thiscall resource::dispose() (GOG 0x55d0f0)
constexpr ref::Addr kSpriteCtor = {0x47b240, 0};       // thiscall CSprite::CSprite(name, type, w, h) (GOG 0x47b920)
constexpr ref::Addr kSpriteDispose = {0x55d3b0, 0};    // thiscall CSprite::dispose() (GOG 0x55d1a0)
constexpr uint32_t kMonsterIds = 0x4e7bc;              // game: VC6 vector of {identifier, packed point}
constexpr uint32_t kResourceRef = 0x18;                // resource: the reference count
}  // namespace c20
}  // namespace

// game::getMonsterLocationByIdentifier (a monster quest's target): the identifier list empty with the vector never
// allocated (begin NULL: GOG 0x4cef1d, a map whose monsters carry no identifiers), empty and allocated, and with
// entries (repeated identifiers: the last one wins). The returned point must be ours (MonsterLocationByIdentifier);
// the identifier's bits outside the point's survive in the "none" answer on both sides.
TEST(Diff_Cov20_MonsterLocation) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* vec = s.g + c20::kMonsterIds;
    uint8_t saved[16];
    std::memcpy(saved, vec, 16);
    std::mt19937 r(200200);
    int bad = 0, cases = 0, nullVectors = 0, found = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        const int kind = it % 4;  // 0: never allocated, 1: allocated and empty, else entries
        std::vector<h3::map::MonsterIdentifier> ids;
        if (kind >= 2)
            for (int k = int(1 + r() % 12); k > 0; --k) {
                h3::map::MonsterIdentifier m;
                m.id = r() % 3 == 0 ? uint32_t(r()) : uint32_t(r() % 8);
                m.x = uint8_t(r());
                m.y = uint8_t(r());
                m.z = uint8_t(r() % 2);
                ids.push_back(m);
            }
        std::vector<uint32_t> raw(ids.size() * 2 + 1, 0);
        for (size_t k = 0; k < ids.size(); ++k) {
            raw[2 * k] = ids[k].id;
            raw[2 * k + 1] = uint32_t(ids[k].x) | uint32_t(ids[k].y) << 16 | uint32_t(ids[k].z) << 26;
        }
        const uint32_t begin = kind == 0 ? 0 : uint32_t(uintptr_t(raw.data()));
        const uint32_t end = kind == 0 ? 0 : uint32_t(uintptr_t(raw.data() + ids.size() * 2));
        Put32(vec + 4, begin);
        Put32(vec + 8, end);
        Put32(vec + 12, end);
        const uint32_t id = r() % 2 ? uint32_t(r() % 8) : uint32_t(r());
        uint32_t theirs = 0xdeadbeef;
        ref::CallThis<void*>(c20::kMonsterLocation, static_cast<void*>(s.g), static_cast<void*>(&theirs), id);
        const uint32_t ours = h3::map::MonsterLocationByIdentifier(ids, id);
        ++cases;
        nullVectors += kind == 0;
        found += (ours & 0x3ff) != 0x3ff;
        if (theirs != ours && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + std::to_string(theirs) + " vs " +
                                               std::to_string(ours));
    }
    std::memcpy(vec, saved, 16);
    std::printf("  %d lookups (%d through a never-allocated list), %d found\n", cases, nullVectors, found);
    CHECK(nullVectors > 0 && found > 0);
    CHECK_EQ(bad, 0);
}

// resource::dispose and CSprite::dispose of a resource that is not in the cache (one its owner made directly): the
// reference count drops to 0, the cache lookup finds no node (GOG 0x55d15d, 0x55d284) and the resource is kept, as
// ResourceItem::Release / Def::Release do. A count above 1 only drops. The image's cache must keep its size.
TEST(Diff_Cov20_DisposeUncached) {
    HeroStand s;  // the image's resource manager and LODs
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    ref::InitRefResourceManager();
    const uint32_t* size = reinterpret_cast<const uint32_t*>(uint32_t(ref::addr::kResMgr) + 0xc);
    std::mt19937 r(200201);
    int bad = 0, cases = 0, kept = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    };
    for (int it = 0; it < test::Cases(200); ++it) {
        const bool sprite = it % 2 != 0;
        char name[16];
        std::snprintf(name, sizeof name, "c20_%05d.%s", it, sprite ? "def" : "pcx");
        const int refs = 1 + int(r() % 3);
        const uint32_t before = *size;
        std::vector<uint8_t> object(0x200, 0);
        h3::res::ResourceCache cache;
        std::unique_ptr<h3::res::ResourceItem> mine;
        if (sprite) {
            const uint32_t type = 0x40 + uint32_t(r() % 10);
            ref::CallThis<void*>(c20::kSpriteCtor, static_cast<void*>(object.data()), name, type, 32u, 32u);
            mine = std::make_unique<h3::res::Def>(name, type, 32u, 32u);
        } else {
            ref::CallThis<void*>(c20::kResourceCtor, static_cast<void*>(object.data()), name, 0x10);
            mine = std::make_unique<h3::res::ResourceItem>(name, 0x10);
        }
        // The constructors leave the count 0; the owner's references.
        int32_t count = int32_t(refs);
        std::memcpy(object.data() + c20::kResourceRef, &count, 4);
        for (int k = 0; k < refs; ++k) mine->AddRef();
        for (int k = 0; k < refs; ++k) {
            ref::CallThis<void>(sprite ? c20::kSpriteDispose : c20::kResourceDispose, static_cast<void*>(object.data()));
            cache.Release(mine.get());  // not in our cache either: kept
            std::memcpy(&count, object.data() + c20::kResourceRef, 4);
            ++cases;
            if (count != mine->Refs())
                fail(std::string(name) + ": the count " + std::to_string(count) + " vs " + std::to_string(mine->Refs()));
        }
        kept += count == 0;
        if (*size != before) fail(std::string(name) + ": the image's cache size changed");
        // The image's object is destroyed by its own destructor (slot 0, not freed: our memory).
        uint32_t vtable;
        std::memcpy(&vtable, object.data(), 4);
        ref::CallThis<void*>(reinterpret_cast<const uint32_t*>(vtable)[0], static_cast<void*>(object.data()), 0);
    }
    std::printf("  %d disposes, %d resources at 0 kept out of the cache\n", cases, kept);
    CHECK(kept > 0);
    CHECK_EQ(bad, 0);
}
