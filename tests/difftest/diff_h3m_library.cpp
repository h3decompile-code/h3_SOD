// Diff test of the library object templates and the template index (h3/map/h3m_library.*, spec re/notes/h3m.md §4.1,
// §5.3): NewfullMap::loadObjectTypeTemplates from the installed objects.txt (all entries of the 232 lists), TObjectTypeTable::
// load on synthetic objects.txt texts (every TObjectType field), and NewfullMap::rebuildObjectTypeIndex with the
// templates of every user map and with synthetic lists.
#include <array>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_map.h"
#include "h3/res/gzip.h"
#include "test.h"
#include "difftest/leak_trace.h"

using namespace h3::map;
using namespace h3mtest;

namespace {
namespace lib {
constexpr ref::Addr kLoadTemplates = {0x5063f0, 0x5060e0};  // thiscall NewfullMap::loadObjectTypeTemplates()
constexpr ref::Addr kRebuildIndex = {0x504910, 0x504600};   // thiscall NewfullMap::rebuildObjectTypeIndex()
constexpr ref::Addr kTableLoad = {0x514f90, 0x514c10};      // thiscall TObjectTypeTable::load(const char* name)
constexpr ref::Addr kImageName = {0x514b70, 0x5147f0};      // thiscall TObjectType::getImageName() -> const string&
constexpr ref::Addr kAddItem = {0x55ddf0, 0x55db80};        // thiscall ResourceManager::AddItem(pair* out, value*)
constexpr ref::Addr kNew = {0x617492, 0x616532};            // cdecl operator new(size)
constexpr uint32_t kLists = 0xDC;                           // NewfullMap -> 232 x vector<CObjectType> (0x44)
constexpr ref::Addr kImageInfos = {0x6abaf0, 0x6aab30};     // vector<TObjectType::_TImageInfo> (0x18), by image index
}  // namespace lib

// Our side of the TObjectType image registry: process-wide in the original, so one for all tests of this file.
ObjectImageRegistry& Registry() {
    static ObjectImageRegistry r;
    return r;
}

// Our registry made the image's again (the image's names by index through TObjectType::getImageName, their .msk data
// from the _TImageInfo vector): other tests in the same process number names in the image's registry too (map loads),
// so a static copy of ours fell behind and every index after them differed (Diff_H3m_ObjectTypeTable "image index"
// after other tests; alone it passed).
void SyncRegistry() {
    ObjectImageRegistry& r = Registry();
    r = ObjectImageRegistry{};
    const uint8_t* v = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(lib::kImageInfos)));
    const uint8_t* b = Ptr(v + 4);
    const size_t n = b ? size_t(Ptr(v + 8) - b) / 0x18 : 0;
    for (size_t i = 0; i < n; ++i) {
        uint8_t rec[0x4C] = {};
        const uint32_t index = uint32_t(i);
        std::memcpy(rec, &index, 4);
        const std::string name = VcStr(ref::CallThis<const uint8_t*>(lib::kImageName, static_cast<const void*>(rec)));
        r.index.emplace(name, index);
        r.names.push_back(name);
        ObjectImageRegistry::Image im;
        std::memcpy(&im.width, b + i * 0x18, 4);
        std::memcpy(&im.height, b + i * 0x18 + 4, 4);
        std::memcpy(&im.colors, b + i * 0x18 + 8, 8);
        std::memcpy(&im.shadow, b + i * 0x18 + 0x10, 8);
        r.images.push_back(im);
    }
}

const uint8_t* ListBegin(const uint8_t* fm, size_t type) { return Ptr(fm + lib::kLists + 0x10 * type + 4); }
size_t ListCount(const uint8_t* fm, size_t type) {
    const uint8_t* b = ListBegin(fm, type);
    return b ? size_t(Ptr(fm + lib::kLists + 0x10 * type + 8) - b) / 0x44 : 0;
}

// A CObjectType of the image against ours; index: also +42.
std::string CompareEntry(const ObjectTemplate& o, const uint8_t* e, bool index) {
    if (VcStr(e) != o.defName) return "name";
    if (e[0x10] != o.width || e[0x11] != o.height) return "size";
    if (U64At(e + 0x14) != o.colors || U64At(e + 0x1C) != o.passability || U64At(e + 0x24) != o.shadow ||
        U64At(e + 0x2C) != o.entrances)
        return "masks";
    if (U32At(e + 0x34) != o.terrains) return "terrains";
    if (int32_t(U32At(e + 0x38)) != o.type || int32_t(U32At(e + 0x3C)) != o.subtype || e[0x40] != o.flat)
        return "type/subtype/flat";
    if (index && uint16_t(e[0x42] | e[0x43] << 8) != o.index) return "index";
    return {};
}

std::string CompareLibrary(const ObjectLibrary& ours, const uint8_t* fm, bool index) {
    for (size_t t = 0; t < ours.size(); ++t) {
        if (ListCount(fm, t) != ours[t].size())
            return "type " + std::to_string(t) + ": count " + std::to_string(ListCount(fm, t)) + " vs " +
                   std::to_string(ours[t].size());
        for (size_t j = 0; j < ours[t].size(); ++j) {
            const std::string d = CompareEntry(ours[t][j], ListBegin(fm, t) + j * 0x44, index);
            if (!d.empty()) return "type " + std::to_string(t) + " entry " + std::to_string(j) + ": " + d;
        }
    }
    return {};
}

// A VC6 string {allocator, ptr, length, capacity} of the image pointing at our buffer (the image never frees it).
void SetVcString(uint8_t* s, const std::string& v) {
    const uint32_t p = v.empty() ? 0 : uint32_t(uintptr_t(v.c_str())), len = uint32_t(v.size());
    std::memcpy(s + 4, &p, 4);
    std::memcpy(s + 8, &len, 4);
    std::memcpy(s + 0xC, &len, 4);
}

// The image's NewfullMap template list (+0x00) with names and the fields rebuildObjectTypeIndex reads; +42 gets a
// marker that must stay.
void SetNamedTemplates(uint8_t* fm, const std::vector<ObjectTemplate>& templates) {
    const size_t nt = templates.size();
    uint8_t* templ = static_cast<uint8_t*>(ref::CallCdecl<void*>(lib::kNew, unsigned(nt * 0x44 + 4)));
    leaktrace::Track(templ);
    std::memset(templ, 0, nt * 0x44 + 4);
    for (size_t i = 0; i < nt; ++i) {
        uint8_t* e = templ + i * 0x44;
        const ObjectTemplate& tp = templates[i];
        SetVcString(e, tp.defName);
        std::memcpy(e + 0x38, &tp.type, 4);
        std::memcpy(e + 0x3C, &tp.subtype, 4);
        e[0x42] = 0xCD;
        e[0x43] = 0xAB;
    }
    const uint32_t tb = uint32_t(uintptr_t(templ)), te = uint32_t(uintptr_t(templ + nt * 0x44));
    std::memcpy(fm + 4, &tb, 4);
    std::memcpy(fm + 8, &te, 4);
    std::memcpy(fm + 12, &te, 4);
}

// Image map templates' +42 markers left alone.
bool MarkersIntact(const uint8_t* fm, size_t nt) {
    const uint8_t* b = Ptr(fm + 4);
    for (size_t i = 0; i < nt; ++i)
        if (b[i * 0x44 + 0x42] != 0xCD || b[i * 0x44 + 0x43] != 0xAB) return false;
    return true;
}

// One rebuild on both sides; the image's map templates are set from ours.
std::string RunRebuild(uint8_t* fm, const std::vector<ObjectTemplate>& templates, ObjectLibrary& ours, bool* run) {
    *run = RebuildObjectTypeIndex(templates, ours);
    if (!*run) return {};
    SetNamedTemplates(fm, templates);
    ref::CallThis<void>(lib::kRebuildIndex, static_cast<void*>(fm));
    if (!MarkersIntact(fm, templates.size())) return "map template index touched";
    return CompareLibrary(ours, fm, true);
}

// Our templates of a map (header and loadMap data, cells, templates); false — the map does not get that far.
bool MapTemplates(const std::vector<uint8_t>& bytes, const TemplateContext& tctx, std::vector<ObjectTemplate>& out) {
    MapHeader h;
    size_t body = 0;
    if (!BodyOffset(bytes, h, body)) return false;
    const size_t at = body + 7 * (h.U8(0x1C) ? 2 : 1) * size_t(h.Size()) * size_t(h.Size());
    if (h.Size() <= 0 || at + 4 > bytes.size()) return false;
    MemoryMapFile f(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(at), bytes.end()));
    uint32_t n = 0;
    f.Read(&n, 4);
    out.assign(n, ObjectTemplate{});
    for (ObjectTemplate& t : out) {
        const int r = ReadObjectTemplate(f, t, tctx);
        if (r != 1 && r != kTemplateNoMask) return false;
    }
    return true;
}

// The library lists of the image as ours: writes ours into the image's NewfullMap (entries in the image heap; names
// point at our strings). Used for synthetic libraries.
void SetImageLibrary(uint8_t* fm, const ObjectLibrary& ours) {
    for (size_t t = 0; t < ours.size(); ++t) {
        const size_t n = ours[t].size();
        uint32_t b = 0, e = 0;
        if (n) {
            uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(lib::kNew, unsigned(n * 0x44)));
            std::memset(p, 0, n * 0x44);
            for (size_t j = 0; j < n; ++j) {
                const ObjectTemplate& o = ours[t][j];
                uint8_t* x = p + j * 0x44;
                SetVcString(x, o.defName);
                std::memcpy(x + 0x38, &o.type, 4);
                std::memcpy(x + 0x3C, &o.subtype, 4);
                x[0x42] = uint8_t(o.index);
                x[0x43] = uint8_t(o.index >> 8);
            }
            b = uint32_t(uintptr_t(p));
            e = uint32_t(uintptr_t(p + n * 0x44));
        }
        uint8_t* v = fm + lib::kLists + 0x10 * t;
        std::memcpy(v + 4, &b, 4);
        std::memcpy(v + 8, &e, 4);
        std::memcpy(v + 12, &e, 4);
    }
}

// Puts an H3TextFile made from data into the image's resource manager under name (ref 0): GetText finds it, and the
// release at the end of TObjectTypeTable::load destroys it.
void InjectImageText(const char* name, const std::string& data) {
    void* obj = ref::CallCdecl<void*>(lib::kNew, 0x30u);
    std::memset(obj, 0, 0x30);
    ref::CallThis<void*>(ref::addr::kTextFileCtor, obj, name, uint32_t(data.size()), static_cast<const void*>(data.data()));
    struct Value {  // node value of the manager's set: {char key[13]; item*}
        char key[13];
        uint8_t pad[3];
        void* item;
    } v = {};
    std::strncpy(v.key, name, 12);
    v.item = obj;
    uint8_t out[8] = {};
    ref::CallThis<void>(lib::kAddItem, At<void>(ref::addr::kResMgr), static_cast<void*>(out), static_cast<void*>(&v));
}

// A TObjectType of the image (0x4C) against ours.
std::string CompareRecord(const ObjectTypeRecord& o, const uint8_t* e) {
    if (U32At(e) != o.image) return "image index";
    const uint8_t* name = ref::CallThis<const uint8_t*>(lib::kImageName, static_cast<const void*>(e));  // VC6 string
    if (VcStr(name) != ObjectImageName(Registry(), o.image)) return "image name";
    if (U64At(e + 4) != o.passability) return "passability";
    if (U64At(e + 0xC) != o.entrances || e[0x29] != o.hasEntrance) return "entrances";
    if (int32_t(U32At(e + 0x2C)) != o.entranceX || int32_t(U32At(e + 0x30)) != o.entranceY) return "entrance offset";
    if (U32At(e + 0x14) != o.terrains || U32At(e + 0x18) != o.editorTerrains) return "terrains";
    const int32_t ints[3] = {o.type, o.subtype, o.group};  // the undefined ones are not compared
    for (int k = 0; k < 3; ++k)
        if (o.definedInts > k && int32_t(U32At(e + 0x1C + 4 * k)) != ints[k]) return "integers";
    if (o.definedInts > 3 && e[0x28] != o.flat) return "flat";
    if (int32_t(U32At(e + 0x34)) != o.width || int32_t(U32At(e + 0x38)) != o.height) return "size";
    if (U64At(e + 0x3C) != o.colors || U64At(e + 0x44) != o.shadow) return "msk masks";
    return {};
}
}  // namespace

TEST(Diff_H3m_Library) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    SyncRegistry();
    ref::CallFast<void>(t::kInitObjTypes);
    CHECK_EQ(int(ref::CallFast<uint8_t>(t::kInitAdvObjNames)), 1);
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    std::vector<uint8_t> fm(a::kFullMapSize, 0);  // loadObjectTypeTemplates and rebuildObjectTypeIndex use +00 and +DC

    // Startup: the library from objects.txt on both sides.
    ObjectLibrary ours;
    CHECK_EQ(LoadObjectTypeTemplates(st.rc, Registry(), ours), 0);
    ref::CallThis<void>(lib::kLoadTemplates, static_cast<void*>(fm.data()));
    std::string diff = CompareLibrary(ours, fm.data(), false);
    if (!diff.empty()) test::Fail(__FILE__, __LINE__, "objects.txt: " + diff);
    size_t entries = 0, types = 0, names = Registry().names.size();
    for (const auto& l : ours) {
        entries += l.size();
        types += !l.empty();
    }
    CHECK(st.cache.Find("objects.txt") == nullptr);  // released

    // The template index with every user map's templates (in a row on the same library, as in the game).
    int bad = 0, maps_ = 0, skipped = 0;
    size_t matched = 0, mapTemplates = 0;
    {
        std::vector<h3::game::ObjectTypeTraits> objTypes(h3::game::kObjectTypeCount);
        const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
        for (int i = 0; i < h3::game::kObjectTypeCount; ++i) objTypes[size_t(i)].id = int32_t(U32At(settings + 0x10 * i + 8));
        TemplateContext tctx;
        tctx.lods = &st.set;
        tctx.types = &objTypes;
        for (const std::filesystem::path& path : MapFiles(game)) {
            h3::res::GzReader gz;
            if (!gz.Open(path.string())) continue;
            std::vector<ObjectTemplate> templates;
            if (!MapTemplates(gz.Data(), tctx, templates)) {
                ++skipped;
                continue;
            }
            ++maps_;
            mapTemplates += templates.size();
            bool run = false;
            const std::string d = RunRebuild(fm.data(), templates, ours, &run);
            if (!run) {
                ++skipped;
                continue;
            }
            if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, path.filename().string() + ": " + d);
            for (const auto& l : ours)
                for (const ObjectTemplate& e : l) matched += e.index != 0xFFFF;
        }
    }

    // A second load appends to the lists (the registry now knows every name) — and the index again on the doubled lists.
    CHECK_EQ(LoadObjectTypeTemplates(st.rc, Registry(), ours), 0);
    ref::CallThis<void>(lib::kLoadTemplates, static_cast<void*>(fm.data()));
    diff = CompareLibrary(ours, fm.data(), false);
    if (!diff.empty()) test::Fail(__FILE__, __LINE__, "second load: " + diff);
    {
        std::vector<ObjectTemplate> templates;  // one of each library entry, in reverse
        for (size_t t = 0; t < ours.size(); ++t)
            for (size_t j = ours[t].size() / 2; j-- > 0;) templates.push_back(ours[t][j]);
        bool run = false;
        const std::string d = RunRebuild(fm.data(), templates, ours, &run);
        if (!d.empty()) test::Fail(__FILE__, __LINE__, "doubled lists: " + d);
    }
    PurgeRefCache("objnames.txt");
    std::printf("  objects.txt: %zu entries in %zu types, %zu image names; %d maps (%zu templates) indexed, %zu library "
                "entries matched in all, %d maps skipped\n", entries, types, names, maps_, mapTemplates, matched, skipped);
    CHECK_EQ(bad, 0);
}

// rebuildObjectTypeIndex on synthetic libraries and template lists: few names and subtypes (so that many match),
// duplicates in both, prefixes, empty names, types spread over all 232 lists.
TEST(Diff_H3m_LibraryIndexSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    std::mt19937 rng(57);
    const std::vector<std::string> pool = {"a.def", "A.def", "a.de", "a.deff", "", "b.def", "avwmon01.def", "x"};
    std::vector<uint8_t> fm(a::kFullMapSize, 0);
    int bad = 0, runs = 0, skipped = 0;
    size_t matched = 0;
    for (int iter = 0; iter < test::Cases(3000); ++iter) {
        const int32_t typeSpread = rng() % 2 ? 4 : h3::game::kObjectTypeCount;
        ObjectLibrary ours;
        const int libSize = int(rng() % 60);
        for (int k = 0; k < libSize; ++k) {
            ObjectTemplate t;
            t.type = int32_t(rng() % uint32_t(typeSpread));
            t.subtype = int32_t(rng() % 3) - (rng() % 10 == 0 ? 2 : 0);
            t.defName = pool[rng() % pool.size()];
            t.index = uint16_t(rng());  // garbage before the rebuild
            ours[size_t(t.type)].push_back(t);
        }
        SetImageLibrary(fm.data(), ours);
        std::vector<ObjectTemplate> templates(rng() % 50);
        for (ObjectTemplate& t : templates) {
            t.type = int32_t(rng() % uint32_t(typeSpread));
            if (rng() % 300 == 0) t.type = rng() % 2 ? h3::game::kObjectTypeCount + int32_t(rng() % 5) : -1;  // not run
            t.subtype = int32_t(rng() % 3) - (rng() % 10 == 0 ? 2 : 0);
            t.defName = pool[rng() % pool.size()];
        }
        bool run = false;
        const std::string d = RunRebuild(fm.data(), templates, ours, &run);
        if (!run) {
            ++skipped;
            continue;
        }
        ++runs;
        for (const auto& l : ours)
            for (const ObjectTemplate& e : l) matched += e.index != 0xFFFF;
        if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + ": " + d);
    }
    std::printf("  %d synthetic rebuilds (%zu library entries matched), %d not run (type outside 0..231)\n", runs, matched,
                skipped);
    CHECK_EQ(bad, 0);
}

// TObjectTypeTable::load on synthetic objects.txt texts: names with and without a .msk, without an extension, with
// several dots, empty; masks of every length with stray characters; integers with signs, leading zeros, overflow, ',' and
// letters; missing and extra fields, odd white space; count lines with garbage, fewer records than lines.
TEST(Diff_H3m_ObjectTypeTable) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    SyncRegistry();
    std::mt19937 rng(321);
    const std::vector<std::string> names = {"AVWmon01.def", "avwmon01.DEF", "AVA0001.def", "AHplace.def", "nosuch.def",
                                            "noext", "a.b.c", "AVWmon01.def.x", "", "x.", ".msk", "default", "Avg2ele.def",
                                            "AVWmon01", "\xC0\xE1.def"};
    const std::vector<std::string> ints = {"0", "1", "5", "54", "231", "-1", "+7", "007", "-0", "2147483647", "2147483648",
                                           "-2147483648", "-2147483649", "99999999999", "+", "-", "abc", "12,3", "0x10", "1e3",
                                           "000000000000000000000000000000000000012", "4294967296"};
    const std::vector<std::string> spaces = {" ", " ", " ", "\t", "  ", "\v", "\f", "\n", " \t "};
    auto bits = [&](int n) {
        std::string s;
        const int len = rng() % 4 ? n : int(rng() % uint32_t(n + 4));
        for (int k = 0; k < len; ++k) s += char('0' + rng() % 2);
        if (len && rng() % 12 == 0) s[rng() % uint32_t(len)] = "2x "[rng() % 3];  // a stray character
        return s;
    };
    int bad = 0, files = 0, records = 0, partial = 0, notRun = 0;
    for (int iter = 0; iter < 400; ++iter) {
        const int lines = int(rng() % 8);
        std::string text;
        const uint32_t countKind = rng() % 12;
        if (countKind == 0) text += std::to_string(lines + 1);  // past the lines: not run
        else if (countKind == 1) text += "-1";
        else if (countKind == 2) text += " \t" + std::to_string(lines) + "xyz";
        else if (countKind == 3) text += "abc";
        else text += std::to_string(rng() % 4 == 0 && lines ? lines - 1 : lines);
        text += "\r\n";
        for (int l = 0; l < lines; ++l) {
            std::string line;
            if (rng() % 10 == 0) line += spaces[rng() % spaces.size()];
            line += names[rng() % names.size()];
            const int fields = rng() % 6 ? 8 : int(rng() % 9);
            for (int f = 0; f < fields; ++f) {
                line += spaces[rng() % spaces.size()];
                if (f < 2) line += bits(48);
                else if (f < 4) line += bits(9);
                else line += rng() % 8 ? std::to_string(rng() % 240) : ints[rng() % ints.size()];
            }
            if (rng() % 8 == 0) line += spaces[rng() % spaces.size()] + "extra";
            text += line + "\r\n";
        }
        const std::vector<uint8_t> data(text.begin(), text.end());
        h3::res::TextFile tf;
        tf.Parse(data.data(), data.size());
        std::vector<ObjectTypeRecord> mine;
        const int r = ParseObjectTypeTable(tf, mine, Registry(), st.set, 3);
        if (r != 0) {
            ++notRun;
            continue;
        }
        char name[16];
        std::snprintf(name, sizeof name, "ot%05d.txt", iter);
        InjectImageText(name, text);
        uint8_t vec[16] = {};  // VC6 vector<TObjectType>
        ref::CallThis<void>(lib::kTableLoad, static_cast<void*>(vec), static_cast<const char*>(name));
        ++files;
        const uint8_t* b = Ptr(vec + 4);
        const size_t n = b ? size_t(Ptr(vec + 8) - b) / 0x4C : 0;
        std::string diff;
        if (n != mine.size()) diff = "count " + std::to_string(n) + " vs " + std::to_string(mine.size());
        for (size_t i = 0; diff.empty() && i < n; ++i) {
            ++records;
            partial += mine[i].definedInts < 4;
            diff = CompareRecord(mine[i], b + i * 0x4C);
            if (!diff.empty()) diff = "record " + std::to_string(i) + ": " + diff;
        }
        if (!diff.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "file " + std::to_string(iter) + ": " + diff);
        PurgeRefCache(name);  // released by the original already; nothing to do unless it was not
    }
    std::printf("  %d synthetic objects.txt: %d records compared (%d with integers missing), %d not run; registry %zu names\n",
                files, records, partial, notRun, Registry().names.size());
    CHECK_EQ(bad, 0);
}
