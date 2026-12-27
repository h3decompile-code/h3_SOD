#include "h3/res/resources.h"

#include <cstring>

#include "h3/core/text.h"

namespace h3::res {

// resource::resource GOG 0x558720.
ResourceItem::ResourceItem(const char* name, int type) {
    std::memset(name_, 0, sizeof(name_));
    if (name) {
        std::strncpy(name_, name, 12);  // like strncpy(this->name, name, 0xc) + zeroing the next byte
        type_ = type;
        ref_ = 0;
    } else {
        type_ = 0;
        ref_ = -1;
    }
}

bool ResourceCache::KeyLess::operator()(const std::string& a, const std::string& b) const {
    return StrCmpI(a.c_str(), b.c_str()) < 0;
}

// TCacheMapKey::TCacheMapKey GOG 0x55ac20: the first 12 characters.
std::string ResourceCache::Key(const char* name) {
    char key[13] = {};
    std::strncpy(key, name, 12);
    return key;
}

// ResourceManager::Close GOG 0x55a550's inlined Expunge: every cached resource deleted.
ResourceCache::~ResourceCache() {
    // not called here: Close's LODFile::clear GOG 0x4fa590 per archive is LodArchive::Close, run by LodSet's
    // destructor.
    for (auto& kv : items_) delete kv.second;
}

ResourceItem* ResourceCache::Find(const char* name) const {
    auto it = items_.find(Key(name));
    return it == items_.end() ? nullptr : it->second;
}

bool ResourceCache::Add(ResourceItem* item) {
    return items_.emplace(Key(item->name_), item).second;
}

// resource::dispose GOG 0x55d0f0.
void ResourceItem::Release(ResourceCache& cache) {
    DropRef();
    if (ref_ == 0) cache.Erase(this);
}

void ResourceCache::Release(ResourceItem* item) {
    if (item) item->Release(*this);
}

bool ResourceCache::Erase(ResourceItem* item) {
    auto it = items_.find(Key(item->name_));
    if (it == items_.end()) return false;
    items_.erase(it);  // the node with the same key, even if it holds another resource
    delete item;       // the released resource is destroyed (vDestroy(this, 1))
    return true;
}

}  // namespace h3::res
