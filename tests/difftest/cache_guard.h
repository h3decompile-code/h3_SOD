#pragma once
// The resources a test leaves in the caches (references the original itself never releases, the fonts it takes for
// the image's globals) are released when the guard ends, on both sides: every key the image's resource manager did
// not hold when the guard began, and the same keys in the port's cache. Later tests compare the caches.
// With prefixes, only the keys that begin with one of them: a test whose other leftovers the image still uses.
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "difftest/h3m_stand.h"
#include "h3/res/resources.h"

namespace cacheguard {

class Guard {
public:
    explicit Guard(h3::res::ResourceCache& mine, std::vector<std::string> prefixes = {})
        : mine_(mine), prefixes_(std::move(prefixes)) {
        for (const ref::RefCacheEntry& e : ref::RefCacheItems()) before_.insert(Lower(e.key));
    }
    ~Guard() {
        std::set<std::string> added;
        for (const ref::RefCacheEntry& e : ref::RefCacheItems())
            if (!before_.count(Lower(e.key)) && Selected(e.key)) added.insert(e.key);
        // The DEFs first: in resource mode 3 a DEF's frames are cache items of their own (cprsmall.def holds
        // CPrS*.pcx), and the set's order (capitals first) released such frames before the DEF that still used them
        // (a crash in the DEF's dispose after Diff_TownScreen).
        std::vector<std::string> order;
        for (const std::string& key : added)
            if (IsDef(key)) order.push_back(key);
        for (const std::string& key : added)
            if (!IsDef(key)) order.push_back(key);
        for (const std::string& key : order) {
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
    bool Selected(const std::string& key) const {
        if (prefixes_.empty()) return true;
        const std::string l = Lower(key);
        for (const std::string& p : prefixes_)
            if (l.compare(0, p.size(), p) == 0) return true;
        return false;
    }
    static bool IsDef(const std::string& key) {
        const std::string l = Lower(key);
        return l.size() > 4 && l.compare(l.size() - 4, 4, ".def") == 0;
    }
    static std::string Lower(std::string s) {
        for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        return s;
    }
    h3::res::ResourceCache& mine_;
    std::vector<std::string> prefixes_;
    std::set<std::string> before_;
};

}  // namespace cacheguard
