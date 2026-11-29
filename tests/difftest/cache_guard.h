#pragma once
// The resources a test leaves in the caches (references the original itself never releases, the fonts it takes for
// the image's globals) are released when the guard ends, on both sides: every key the image's resource manager did
// not hold when the guard began, and the same keys in the port's cache. Later tests compare the caches.
#include <set>
#include <string>

#include "difftest/h3m_stand.h"
#include "h3/res/resources.h"

namespace cacheguard {

class Guard {
public:
    explicit Guard(h3::res::ResourceCache& mine) : mine_(mine) {
        for (const ref::RefCacheEntry& e : ref::RefCacheItems()) before_.insert(Lower(e.key));
    }
    ~Guard() {
        std::set<std::string> added;
        for (const ref::RefCacheEntry& e : ref::RefCacheItems())
            if (!before_.count(Lower(e.key))) added.insert(e.key);
        for (const std::string& key : added) {
            h3mtest::PurgeRefCache(key.c_str());
            for (int guard = 0; guard < 100; ++guard) {
                h3::res::ResourceItem* item = mine_.Find(key.c_str());
                if (!item) break;
                mine_.Release(item);
            }
        }
    }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

private:
    static std::string Lower(std::string s) {
        for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return s;
    }
    h3::res::ResourceCache& mine_;
    std::set<std::string> before_;
};

}  // namespace cacheguard
