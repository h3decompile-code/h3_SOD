#include <string>

#include "h3/res/resources.h"
#include "test.h"

using h3::res::ResourceCache;
using h3::res::ResourceItem;

namespace {
struct Probe : ResourceItem {
    Probe(const char* n, int* alive) : ResourceItem(n, 2), alive_(alive) { ++*alive_; }
    ~Probe() override { --*alive_; }
    int* alive_;
};
}  // namespace

TEST(Resource_InitiateName) {
    ResourceItem a("VERYLONGNAME_TAIL.PCX", 2);
    CHECK(std::string(a.Name()) == "VERYLONGNAME");  // 12 characters
    CHECK_EQ(a.Refs(), 0);
    CHECK_EQ(a.Type(), 2);
    ResourceItem b(nullptr, 7);
    CHECK(std::string(b.Name()).empty());
    CHECK_EQ(b.Refs(), -1);
    CHECK_EQ(b.Type(), 0);
}

TEST(ResourceCache_AcquireRelease) {
    int alive = 0;
    {
        ResourceCache cache;
        int loads = 0;
        auto load = [&](const char* n) -> ResourceItem* { ++loads; return new Probe(n, &alive); };
        ResourceItem* a = cache.Acquire("ARTRAITS.TXT", load);
        ResourceItem* b = cache.Acquire("artraits.txt", load);  // the same key, case-insensitive
        CHECK(a == b);
        CHECK_EQ(loads, 1);
        CHECK_EQ(a->Refs(), 2);
        cache.Release(a);
        CHECK_EQ(alive, 1);
        cache.Release(a);  // ref 0 -> removed from the cache and destroyed
        CHECK_EQ(alive, 0);
        CHECK_EQ(cache.Size(), size_t(0));
    }
    CHECK_EQ(alive, 0);
}

TEST(ResourceCache_KeyCollisionQuirk) {
    int alive = 0;
    ResourceCache cache;
    // Names differ only after the 12th character, one key: the second resource is not cached but is returned.
    ResourceItem* a = cache.Acquire("ABCDEFGHIJKL_1", [&](const char* n) -> ResourceItem* { return new Probe(n, &alive); });
    ResourceItem* b = cache.Acquire("ABCDEFGHIJKL_2", [&](const char* n) -> ResourceItem* { return new Probe(n, &alive); });
    CHECK(a == b);  // found by key: the second one is not loaded at all
    CHECK_EQ(alive, 1);
    // A resource made bypassing the cache, same key: Release unlinks the first one's cache node but destroys itself.
    ResourceItem* c = new Probe("ABCDEFGHIJKL", &alive);
    c->AddRef();
    cache.Release(c);
    CHECK_EQ(alive, 1);                 // c is destroyed, a is alive
    CHECK(cache.Find("ABCDEFGHIJKL") == nullptr);  // but a has dropped out of the cache
    delete a;
}
