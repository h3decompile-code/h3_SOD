#pragma once
// Reference-counted resources and a cache by name. Reference in Heroes3.exe (RUS):
//   H3ResourceItem - resource base (vftable 0x63ffec: vDestroy, vEraseFromResourceManager 0x55d0e0, vGetSize),
//     InitiateResource 0x558b80: strncpy(name, 12) + zero 13th byte, type, ref = 0; no name - "", type 0, ref -1;
//   H3ResourceManager (0x69d590) - VC6 std::set of nodes {name[12], 0, item*}, comparison _strcmpi (case-insensitive),
//     lookup 0x55e2f0 (lower_bound + check), AddItem 0x55db80 (unique keys), RemoveItem 0x55dcb0.
// Quirks ported literally:
//   - the key is the first 12 characters of the name: long names with a common prefix map to one key;
//   - on loading (e.g. H3TextTable::Load 0x55c190) a found resource gets ref++; a new resource is added to the cache,
//     but if the key is already taken there is no insertion, and the new resource is returned anyway (ref = 1, not in
//     the cache);
//   - Release (vEraseFromResourceManager): ref-- if ref > 0; at ref == 0 the node WITH THE SAME KEY is removed from the
//     cache (it may be another resource) and the released resource itself is destroyed; if the key is not in the
//     cache, the resource is not deleted.
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace h3::res {

class ResourceCache;

class ResourceItem {
public:
    ResourceItem(const char* name, int type);
    virtual ~ResourceItem() = default;
    ResourceItem(const ResourceItem&) = delete;
    ResourceItem& operator=(const ResourceItem&) = delete;

    const char* Name() const { return name_; }
    int Type() const { return type_; }
    int Refs() const { return ref_; }
    void AddRef() { ++ref_; }

    // vEraseFromResourceManager (slot 1, 0x55d0e0): ref-- (if > 0); at ref == 0 - cache.Erase(this).
    // Overridden by resources that hold other resources (H3LoadedDef - 0x55d190).
    virtual void Release(ResourceCache& cache);
    // ref-- (if > 0) without removal from the cache.
    void DropRef() { if (ref_ > 0) --ref_; }

private:
    friend class ResourceCache;
    char name_[13];
    int type_;
    int ref_;
};

class ResourceCache {
public:
    ~ResourceCache();  // like resource unloading 0x55acf0: destroys everything in the cache

    // The resource with the same key (12 characters, case-insensitive) or nullptr. The counter does not change.
    ResourceItem* Find(const char* name) const;
    // Adds the resource under its name; false - the key is already taken (not added, ownership stays with the caller).
    bool Add(ResourceItem* item);
    // vEraseFromResourceManager: item->Release(*this).
    void Release(ResourceItem* item);
    // Removes from the cache the node with the key of item's name (it may be another resource) and destroys item.
    // false - no such key, item untouched.
    bool Erase(ResourceItem* item);
    size_t Size() const { return items_.size(); }
    // Not the original's: a sprite nobody holds stays for the next who asks (a watched recording opens the map and the battles again and again).
    bool keepSprites = false;
    // The resources in key order (the map's walk), for a change of each.
    std::vector<ResourceItem*> MutableItems() {
        std::vector<ResourceItem*> v;
        for (auto& kv : items_) v.push_back(kv.second);
        return v;
    }
    // Contents in key order (like a walk of the game manager's tree): {key, resource}.
    std::vector<std::pair<std::string, const ResourceItem*>> Items() const {
        std::vector<std::pair<std::string, const ResourceItem*>> v;
        for (const auto& kv : items_) v.emplace_back(kv.first, kv.second);
        return v;
    }

    // Cached loader scheme: a found resource - AddRef; otherwise load(name) -> Add -> AddRef. nullptr - not loaded.
    template <class Load>
    ResourceItem* Acquire(const char* name, Load&& load) {
        if (ResourceItem* it = Find(name)) { it->AddRef(); return it; }
        ResourceItem* it = load(name);
        if (it) { Add(it); it->AddRef(); }
        return it;
    }

private:
    struct KeyLess {
        bool operator()(const std::string& a, const std::string& b) const;
    };
    static std::string Key(const char* name);
    std::map<std::string, ResourceItem*, KeyLess> items_;
};

}  // namespace h3::res
