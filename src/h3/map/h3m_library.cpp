#include "h3/map/h3m_library.h"

#include "h3/core/crt.h"
#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

constexpr uint64_t kMask48 = 0xFFFFFFFFFFFFull;

// The parts of a VC6 istrstream over one line (strstreambuf over a C string: the end is its '\0') that operator>>
// (istream&, TObjectType&) uses. State bits as ios_base: eofbit 1, failbit 2.
class LineStream {
public:
    explicit LineStream(const char* s) : p_(s) {}

    // operator>>(istream&, string&) 0x517b00 (0x5176a0): the string is cleared; characters up to white space or the
    // end; nothing read sets failbit.
    std::string Token() {
        std::string s;
        bool changed = false;
        if (Prefix())
            for (;;) {
                if (!*p_) {
                    state_ |= kEof;
                    break;
                }
                if (IsSpace(*p_)) break;
                s += *p_++;
                changed = true;
            }
        if (!changed) state_ |= kFail;
        return s;
    }

    // operator>>(istream&, bitset<N>&) 0x515750 (0x5153f0) for N = 48, 0x5159c0 (0x515660) for N = 9: up to N
    // characters '0'/'1' (the end is only noticed while fewer than N were taken); the last one is bit 0. The bitset is
    // assigned even when nothing was read (0, failbit).
    uint64_t Bits(int n) {
        std::string x;
        bool changed = false;
        if (Prefix())
            for (int m = n; m > 0; --m) {
                if (!*p_) {
                    state_ |= kEof;
                    break;
                }
                if (*p_ != '0' && *p_ != '1') break;
                x += *p_++;
                changed = true;
            }
        if (!changed) state_ |= kFail;
        uint64_t v = 0;
        for (size_t i = 0; i < x.size(); ++i)
            if (x[x.size() - 1 - i] == '1') v |= uint64_t(1) << i;
        return v;
    }

    // basic_istream::operator>>(int&) 0x515480 (0x515100) with num_get::do_get(long) 0x518c20 (0x5187c0): base 10 (the
    // stream's dec flag); an optional sign, then digits; leading zeros are dropped, and so are digits once the 32-byte
    // buffer holds 31 characters (they are still consumed); no thousands separator (the C locale has none); strtol.
    // false: failbit, v untouched (no digit, or overflow: ERANGE).
    bool Int(int32_t& v) {
        if (!Prefix()) return false;
        bool negative = false;
        size_t stored = 0;  // characters in the buffer
        if (*p_ == '+' || *p_ == '-') {
            negative = *p_ == '-';
            ++stored;
            ++p_;
        }
        bool digits = false, nonzero = false, overflow = false;
        int64_t value = 0;
        if (*p_ == '0') {
            digits = true;
            ++p_;
        }
        for (; *p_ >= '0' && *p_ <= '9'; ++p_) {
            if ((nonzero || *p_ != '0') && stored < 31) {
                ++stored;
                nonzero = true;
                value = value * 10 + (*p_ - '0');
                if (value > int64_t(0x80000000)) {
                    overflow = true;
                    value = int64_t(0x80000000);
                }
            }
            digits = true;
        }
        if (!*p_) state_ |= kEof;
        if (!negative && value > 0x7FFFFFFF) overflow = true;
        if (!digits || overflow) {  // strtol("") — no conversion — or ERANGE
            state_ |= kFail;
            return false;
        }
        v = int32_t(negative ? -value : value);
        return true;
    }

private:
    static constexpr int kEof = 1, kFail = 2;

    // ctype<char>::is(space, c) of the C locale (mask 0x48 of the table): \t \n \v \f \r and the space.
    static bool IsSpace(char c) { return (c >= 0x09 && c <= 0x0D) || c == 0x20; }

    // basic_istream::ipfx(false) 0x515e70 (0x515b10): only from a good state (otherwise failbit); skips white space
    // without setting eofbit.
    bool Prefix() {
        if (state_ != 0) {
            state_ |= kFail;
            return false;
        }
        while (*p_ && IsSpace(*p_)) ++p_;
        return true;
    }

    const char* p_;
    int state_ = 0;
};

uint64_t Bits48(const uint8_t* b) {  // bit i = byte i >> 3, bit i & 7
    uint64_t v = 0;
    for (int i = 0; i < kTemplateMaskHeight; ++i) v |= uint64_t(b[i]) << (8 * i);
    return v;
}

// TObjectType::setImageName: the name's index (a new name gets the next one, and its .msk goes into the registry);
// then +34..+4B from the registry entry.
// Inlined here: ResourceManager::PointToSpriteResource GOG 0x55cf50 (lods.Find) and ReadFromBitmapResource GOG 0x55d0d0
// (ReadStream of the mask's 14 bytes)
int SetImageName(ObjectTypeRecord& rec, const std::string& name, ObjectImageRegistry& images, const res::LodSet& lods,
                 int mode) {
    const uint32_t before = uint32_t(images.names.size());
    auto it = images.index.find(name);
    if (it == images.index.end()) {
        it = images.index.emplace(name, before).first;
        images.names.push_back(name);
    }
    rec.image = it->second;
    if (rec.image == before) {  // a new name: a zeroed entry, filled from the .msk if one is found
        images.images.emplace_back();
        ObjectImageRegistry::Image& im = images.images.back();
        std::string msk = name;
        const size_t dot = msk.rfind('.');
        if (dot == std::string::npos) msk += ".msk";
        else msk.replace(dot, std::string::npos, ".msk");
        int entry = -1;
        // Inlined here: LODFile::pointAt GOG 0x4faa70 (the lookup: Find's FindIndex; the seek: ReadStream below)
        int lod = lods.Find(mode, res::LodList::Sprites, msk.c_str(), &entry);
        if (lod < 0) lod = lods.Find(mode, res::LodList::Sprites, "default.msk", &entry);
        if (lod >= 0) {  // ReadFromBitmapResource: 1, 1, 6, 6 bytes
            std::vector<uint8_t> m;  // a short uncompressed entry: the archive's next bytes (GF-IO13-B5)
            if (!lods.Lod(lod).ReadStream(entry, kMaskBytes, m)) return kNotReproduced;
            im.width = int8_t(m[0]);  // MOVSX
            im.height = int8_t(m[1]);
            im.colors = Bits48(&m[2]);
            im.shadow = Bits48(&m[8]);
        }
    }
    const ObjectImageRegistry::Image& im = images.images[rec.image];
    rec.width = im.width;
    rec.height = im.height;
    rec.colors = im.colors;
    rec.shadow = im.shadow;
    return 0;
}

}  // namespace

int ParseObjectType(const char* line, ObjectTypeRecord& rec, ObjectImageRegistry& images, const res::LodSet& lods,
                    int mode) {
    // The extractions are chained: after a failure every later one fails at once (bitsets then read as 0).
    LineStream s(line);
    const std::string name = s.Token();
    const uint64_t passability = s.Bits(48), entrances = s.Bits(48);
    const uint32_t terrains = uint32_t(s.Bits(9)), editorTerrains = uint32_t(s.Bits(9));
    int32_t ints[4] = {rec.type, rec.subtype, rec.group, rec.flat};  // uninitialized locals in the original
    int defined = 0;
    for (int32_t& v : ints) defined += s.Int(v);
    if (SetImageName(rec, name, images, lods, mode) != 0) return kNotReproduced;
    // passability := the line's mask | ~colors (bitset<48>::flip keeps bits 0..47).
    rec.passability = passability | (~rec.colors & kMask48);
    // Inlined here: TObjectType::_setTriggerMask GOG 0x514a60.
    // _setTriggerMask: entrances := the line's mask & ~passability; the first one scanning rows from the bottom,
    // columns from the right.
    rec.entrances = entrances & ~rec.passability & kMask48;
    rec.hasEntrance = rec.entrances != 0;
    rec.entranceX = kTemplateMaskWidth;  // [0x640288], [0x64028c]
    rec.entranceY = kTemplateMaskHeight;
    if (rec.hasEntrance)
        for (int row = 0, found = 0; !found; ++row)
            for (int col = 0; col < kTemplateMaskWidth; ++col)
                if ((rec.entrances >> (kTemplateMaskCells - 1 - kTemplateMaskWidth * row - col)) & 1) {
                    rec.entranceX = col;
                    rec.entranceY = row;
                    found = 1;
                    break;
                }
    rec.terrains = terrains;  // bitset<9> → bitset<10>: bits 0..8
    rec.editorTerrains = editorTerrains;
    rec.type = ints[0];
    rec.subtype = ints[1];
    rec.group = ints[2];
    rec.flat = ints[3] != 0;
    rec.definedInts = defined;
    return 0;
}

int ParseObjectTypeTable(const res::TextFile& text, std::vector<ObjectTypeRecord>& out, ObjectImageRegistry& images,
                         const res::LodSet& lods, int mode) {
    // Inlined here: ResourceManager::GetText GOG 0x55bdd0 is the caller's (LoadTextFileCached hands the text in).
    // Inlined here: philAI::philAI GOG 0x524360 (a folded empty constructor: returns this, no effect).
    if (text.Count() == 0) return kNotReproduced;  // line 0 of an empty line vector
    const int32_t count = Atoi(text.Line(0));
    if (count < 0) return kNotReproduced;                      // unsigned: about 4e9 records
    if (size_t(count) >= text.Count()) return kNotReproduced;  // lines past the vector
    // Resized with a prototype: passability all ones, the entrance offsets (8, 6); operator>> overwrites everything.
    ObjectTypeRecord proto;
    proto.passability = kMask48;
    out.resize(size_t(count), proto);
    for (int32_t i = 0; i < count; ++i)  // CMP ESI,EBX; JGE: signed
        if (ParseObjectType(text.Line(size_t(i) + 1), out[size_t(i)], images, lods, mode) != 0) return kNotReproduced;
    return 0;
}

const std::string& ObjectImageName(const ObjectImageRegistry& images, uint32_t image) {
    static const std::string empty;  // the static emptyImageName
    return image < images.names.size() ? images.names[image] : empty;
}

// CObjectType::CObjectType GOG 0x506080 (TObjectType): the library's template from the table's record.
ObjectTemplate MakeLibraryTemplate(const ObjectTypeRecord& rec, const ObjectImageRegistry& images) {
    ObjectTemplate t;
    t.defName = ObjectImageName(images, rec.image);
    t.width = uint8_t(rec.width);
    t.height = uint8_t(rec.height);
    t.colors = rec.colors & kMask48;  // bit by bit through bitset<48>::test/set: bits 0..47 of zeroed bitsets
    t.passability = rec.passability & kMask48;
    t.shadow = rec.shadow & kMask48;
    t.entrances = rec.entrances & kMask48;
    t.terrains = rec.editorTerrains & ((1 << content::IdTraits<content::Terrain>::kOriginalCount) - 1);  // bitset<10>
    t.type = rec.type;
    t.subtype = rec.subtype;
    t.flat = rec.flat;
    return t;
}

int LoadObjectTypeTemplates(res::ResourceContext& rc, ObjectImageRegistry& images, ObjectLibrary& library) {
    res::TextFileResource* text = res::LoadTextFileCached(rc, "objects.txt");
    if (!text) return -1;
    std::vector<ObjectTypeRecord> records;
    const int r = ParseObjectTypeTable(text->text, records, images, *rc.lods, rc.mode);
    rc.cache->Release(text);  // vtable slot 1 at the end of TObjectTypeTable::load
    if (r != 0) return r;
    for (const ObjectTypeRecord& rec : records) {
        if (rec.definedInts < 4) return kNotReproduced;
        if (rec.type < 0 || rec.type >= game::kObjectTypeCount) return kNotReproduced;  // not checked
        library[size_t(rec.type)].push_back(MakeLibraryTemplate(rec, images));  // vector::insert(end, 1, value)
    }
    return 0;
}

bool RebuildObjectTypeIndex(const std::vector<ObjectTemplate>& templates, ObjectLibrary& library) {
    for (auto& list : library)
        for (ObjectTemplate& t : list) t.index = 0xFFFF;
    for (size_t i = 0; i < templates.size(); ++i) {
        const ObjectTemplate& t = templates[i];
        if (t.type < 0 || t.type >= game::kObjectTypeCount) return false;  // not checked
        std::vector<ObjectTemplate>& list = library[size_t(t.type)];
        for (size_t j = list.size(); j-- > 0;)
            if (list[j].subtype == t.subtype && list[j].defName == t.defName) {  // memcmp of min length, then lengths
                list[j].index = uint16_t(i);
                break;
            }
    }
    return true;
}

}  // namespace h3::map
