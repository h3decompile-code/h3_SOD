#include "h3/map/h3m_map.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {
constexpr int kFileCoastBit = 0x40;  // the .h3m cell's flags byte: bits 0..5 the mirror bits, 6 coast

// bitset<48> from 6 bytes into bits 0..47 of an 8-byte mask (bits 48..63 are left alone).
void SetBits48(uint64_t& mask, const uint8_t* b) {
    uint64_t v = 0;
    for (int i = 0; i < kTemplateMaskHeight; ++i) v |= uint64_t(b[i]) << (8 * i);
    mask = (mask & ~0xFFFFFFFFFFFFull) | v;
}
void StrRev(char* s) { std::reverse(s, s + std::strlen(s)); }  // _strrev
}  // namespace

bool InitMapBody(MapBody& m, int32_t size, uint8_t underground) {
    m.size = size;
    m.underground = underground;
    // NewfullMap::init GOG 0x4fd4f0 allocates (levels * size * size) cells of 38 bytes with no check (operator new's
    // NULL is then written through). A size of 512 or more never reaches the adventure screen in the original:
    // newMap's aiExamineMap (GOG 0x52b9c0) and game::load's setupShipyards (GOG 0x4bcb30) loop forever on type_point's
    // 10-bit counters and read cells before the array (refused there, GF-IO-22). GF-IO-16: past 1024 the body is
    // allocated as the image's is while its block stays within kHostBlockLimit (map_ids.h, the 64 MB block the
    // image's heap always gave: a one-level map up to 1328, a two-level one up to 939); past that the allocation is
    // the host's (refused). Sizes up to 1024 keep allocating whatever the levels (two-level 940..1024 maps).
    const uint64_t cells = uint64_t(underground ? 2 : 1) * uint64_t(int64_t(size) * size);
    if ((size < -1024 || size > 1024) && !HostAllocates(cells, kImageCellSize)) return false;
    const size_t n = size_t(cells);
    m.cells.assign(n, MapCell{});
    m.tileVision.assign(2 * n, 0);
    return true;
}

int ReadMapLayer(MapFile& f, MapBody& m, int32_t level) {
    const int32_t size = m.size;
    if (size <= 0) return size * size;
    MapCell* c = &m.cells[size_t(size) * size_t(size) * size_t(level)];
    uint8_t b = uint8_t(level);  // the low byte of the level argument's stack slot
    auto read = [&]() { return f.Read(&b, 1) != 0; };
    for (int32_t y = 0; y < size; ++y)
        for (int32_t x = 0; x < size; ++x, ++c) {
            if (!read()) return -1;
            c->terrain = b;
            if (!read()) return -1;
            c->terrainSprite = b;
            if (!read()) return -1;
            c->river = b;
            if (!read()) return -1;
            c->riverSprite = b;
            if (!read()) return -1;
            c->road = b;
            if (!read()) return -1;
            c->roadSprite = b;
            if (!read()) return -1;
            uint16_t flags = uint16_t((c->flags & (kCellFlagsAll & ~kCellMirrorBits)) | (b & kCellMirrorBits));
            if ((b & kFileCoastBit) && c->terrain != kTerrainWater) {
                c->objectType = kCoastObject;
                flags = uint16_t((flags & (kCellFlagsAll & ~kCellEntrance)) | kCellCoast);
            }
            flags = uint16_t((flags & (kCellFlagsAll & ~kCellBlocked)) | kCellCanDig);
            if (c->terrain == kTerrainRock) flags = uint16_t((flags & (kCellFlagsAll & ~kCellCanDig)) | kCellBlocked);
            if (c->terrain == kTerrainWater && int8_t(c->terrainSprite) < 20) flags |= kCellCoast;
            if (c->terrain == kTerrainWater || c->terrain == kTerrainLava || c->river != 0 || c->road != 0)
                flags |= kCellAnimated;
            c->flags = flags;
        }
    return size * size;
}

// Inlined here: ResourceManager::PointToSpriteResource GOG 0x55cf50 (ctx.lods->Find) and ReadFromBitmapResource GOG
// 0x55d0d0 (ReadStream of the mask's 14 bytes)
int ReadObjectTemplate(MapFile& f, ObjectTemplate& t, const TemplateContext& ctx) {
    // Locals of the original; a read result of -1 passes the checks and leaves them as they were.
    char name[100] = {};  // [EBP-0x7c], zeroed
    uint32_t dword = 0;   // [EBP-8]: name length, then type and subtype
    uint8_t six[6] = {};  // [EBP-0x10]: mask bytes
    uint16_t word = 0;    // [EBP-0x12]
    uint8_t byte = 0;     // [EBP-1]
    auto failed = [](int r, uint32_t n) { return uint32_t(r) < n; };

    const int r = f.Read(&dword, 4);
    if (failed(r, 4)) return -1;
    if (r < 0 || dword >= 100) return kNotReproduced;
    f.Read(name, int(dword));  // not checked
    t.defName = name;
    // The mask name: strrev, "ksm" over the first three characters, strrev — the last three become "msk". With a name
    // shorter than 3 the bytes after its '\0' join in, as in the original.
    char msk[100];
    std::memcpy(msk, name, sizeof msk);
    StrRev(msk);
    msk[0] = 'k';
    msk[1] = 's';
    msk[2] = 'm';
    StrRev(msk);
    bool noMask = false;
    int entry = -1;
    int lod = ctx.lods->Find(ctx.mode, res::LodList::Sprites, msk, &entry);
    if (lod < 0) {
        noMask = true;
        lod = ctx.lods->Find(ctx.mode, res::LodList::Sprites, "default.msk", &entry);
        if (lod < 0) return -1;
    }
    // ReadFromBitmapResource 1, 1, 6, 6 bytes: a short uncompressed entry runs on into the archive's next bytes
    // (GF-IO13-B5); a short compressed one or the file's end is refused.
    std::vector<uint8_t> m;
    if (!ctx.lods->Lod(lod).ReadStream(entry, kMaskBytes, m)) return kNotReproduced;
    t.width = m[0];
    t.height = byte = m[1];
    std::memcpy(six, &m[2], 6);
    SetBits48(t.colors, six);
    if (failed(f.Read(six, 6), 6)) return -1;
    SetBits48(t.passability, six);
    std::memcpy(six, &m[8], 6);
    SetBits48(t.shadow, six);
    if (failed(f.Read(six, 6), 6)) return -1;
    SetBits48(t.entrances, six);
    if (failed(f.Read(&word, 2), 2)) return -1;  // allowed terrains: dropped
    if (failed(f.Read(&word, 2), 2)) return -1;  // editor terrain group: dropped
    if (failed(f.Read(&dword, 4), 4)) return -1;
    if (dword >= uint32_t(game::kObjectTypeCount) || !ctx.types || ctx.types->size() < size_t(game::kObjectTypeCount))
        return kNotReproduced;  // GlobalObjectSettings and objnames are indexed without a check
    if (noMask && ctx.messages) {
        const char* typeName = ctx.objectNames && dword < ctx.objectNames->size() ? (*ctx.objectNames)[dword].c_str() : "";
        char text[512];
        std::snprintf(text, sizeof text, "Could not load mask file for %s! - Type: %s", t.defName.c_str(), typeName);
        ctx.messages->push_back(text);
    }
    t.type = (*ctx.types)[dword].id;
    if (failed(f.Read(&dword, 4), 4)) return -1;
    t.subtype = int32_t(dword);
    if (failed(f.Read(&byte, 1), 1)) return -1;  // object group: dropped
    if (failed(f.Read(&byte, 1), 1)) return -1;
    t.flat = byte != 0;
    uint8_t pad[16];
    if (failed(f.Read(pad, 16), 16)) return -1;
    return noMask ? kTemplateNoMask : 1;
}

}  // namespace h3::map
