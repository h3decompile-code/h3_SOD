// LOD subsystem diff tests: index search (0x4faa10) and zlib unpacking (uncompress 0x606240).
#include <algorithm>
#include <windows.h>

#include <cctype>
#include <filesystem>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/inflate.h"
#include "h3/res/lod.h"
#include "test.h"

using h3::res::LodArchive;
using h3::res::LodEntry;

namespace {

std::string DataPath(const char* name) { return test::OriginalDir() + "/Data/" + name; }

// Reference search: the H3Lod object is needed only as a holder of fields +0x180 (entry array) and +0x118 (result).
int RefFind(const std::vector<LodEntry>& entries, uint32_t lo, uint32_t hi, const char* name) {
    alignas(4) uint8_t lod[0x190] = {};
    const LodEntry* p = entries.data();
    std::memcpy(lod + 0x180, &p, 4);
    ref::CallThis<void>(ref::addr::kLodBsearch, static_cast<void*>(lod), lo, hi, name);
    int r;
    std::memcpy(&r, lod + 0x118, 4);
    return r;
}

std::vector<std::string> QueryNames(const std::vector<LodEntry>& es, std::mt19937& rng) {
    std::vector<std::string> q;
    for (const auto& e : es) {
        std::string n = e.name;
        q.push_back(n);
        std::string lo = n, up = n;
        for (char& c : lo) c = char(std::tolower(static_cast<unsigned char>(c)));
        for (char& c : up) c = char(std::toupper(static_cast<unsigned char>(c)));
        q.push_back(lo);
        q.push_back(up);
        if (!n.empty()) {
            std::string m = n;
            m.back() = char('A' + rng() % 26);  // a neighboring name, usually absent
            q.push_back(m);
            q.push_back(n.substr(0, n.size() - 1));
            q.push_back(n + "_");
        }
    }
    q.push_back("");
    q.push_back("\xff\xff");
    q.push_back("0");
    q.push_back("~");
    return q;
}

void DiffSearch(const char* file) {
    LodArchive lod;
    if (!lod.Open(DataPath(file))) SKIP(std::string("no ") + DataPath(file));
    const auto& es = lod.Entries();
    const uint32_t n = static_cast<uint32_t>(es.size());
    std::mt19937 rng(12345);
    auto names = QueryNames(es, rng);
    int mismatches = 0;
    auto cmp = [&](uint32_t lo, uint32_t hi, const std::string& name) {
        int mine = LodArchive::FindIndex(es.data(), lo, hi, name.c_str());
        int theirs = RefFind(es, lo, hi, name.c_str());
        if (mine != theirs && mismatches++ < 10)
            test::Fail(__FILE__, __LINE__, "[" + std::to_string(lo) + "," + std::to_string(hi) + ") '" + name + "': " +
                                               std::to_string(mine) + " vs ref " + std::to_string(theirs));
    };
    for (const auto& name : names) cmp(0, n, name);
    // Subranges: they trigger the linear scan branch (range < 5) and moving the lower bound to mid.
    for (int i = 0; i < test::Cases(200000); ++i) {
        uint32_t a = rng() % (n + 1), b = rng() % (n + 1);
        if (a > b) std::swap(a, b);
        if (rng() % 4 == 0) b = std::min(n, a + rng() % 8);
        cmp(a, b, names[rng() % names.size()]);
    }
    CHECK_EQ(mismatches, 0);
}

void DiffUncompress(const char* file, bool corrupt) {
    LodArchive lod;
    if (!lod.Open(DataPath(file))) SKIP(std::string("no ") + DataPath(file));
    std::mt19937 rng(777);
    std::vector<uint8_t> raw, a, b;
    int compared = 0, mismatches = 0;
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const LodEntry& e = lod.Entries()[i];
        if (!e.packedSize || !lod.ReadRaw(i, raw)) continue;
        // Corrupting bytes inside the deflate data is not compared: the game's zlib 1.1.3 may free memory twice on
        // such streams (CVE-2002-0059) and corrupts the heap, so the original's behavior is undefined. We compare
        // only safe errors: a truncated stream and a corrupted zlib header.
        int variants = corrupt ? 2 : 1;
        for (int v = 0; v < variants; ++v) {
            std::vector<uint8_t> in = raw;
            size_t inLen = in.size();
            if (corrupt) {
                if (v == 0) inLen = rng() % in.size();                 // truncation
                else in[rng() % 2] ^= uint8_t(1 << (rng() % 8));       // header corruption
            }
            size_t cap = e.size + (corrupt ? 16 : 0);
            a.assign(cap, 0xCD);
            b.assign(cap, 0xCD);
            size_t lenA = cap;
            unsigned long lenB = static_cast<unsigned long>(cap);
            int stA = int(h3::res::Uncompress(a.data(), &lenA, in.data(), inLen));
            int stB = ref::CallFast<int>(ref::addr::kUncompress, b.data(), &lenB, in.data(), static_cast<unsigned long>(inLen));
            ++compared;
            // On error zlib leaves destLen as it was and the contents partial: we compare only the code.
            bool same = stA == stB && (stA != 0 || (lenA == lenB && std::memcmp(a.data(), b.data(), lenA) == 0));
            if (!same && mismatches++ < 10)
                test::Fail(__FILE__, __LINE__, std::string(e.name) + " variant " + std::to_string(v) + ": code " +
                                                   std::to_string(stA) + " vs ref " + std::to_string(stB) + ", len " +
                                                   std::to_string(lenA) + " vs " + std::to_string(lenB));
        }
    }
    std::printf("  compared %d streams\n", compared);
    CHECK(compared > 0);
    CHECK_EQ(mismatches, 0);
}

}  // namespace

TEST(Diff_LodSearch_H3bitmap) { DiffSearch("H3bitmap.lod"); }
TEST(Diff_LodSearch_H3sprite) { DiffSearch("H3sprite.lod"); }
TEST(Diff_Uncompress_H3bitmap) { DiffUncompress("H3bitmap.lod", false); }
TEST(Diff_Uncompress_H3sprite) { DiffUncompress("H3sprite.lod", false); }
TEST(Diff_UncompressCorrupt_H3sprite) { DiffUncompress("H3sprite.lod", true); }

// LODFile over malformed archives (GOG only; GOG addresses): the image's constructor 0x4fa780, open 0x4fa8a0 (read
// mode), getItemIndex 0x4fa610, read 0x4fab20 on a closed archive, clear 0x4fa590 and the destructor 0x4fa800 on an
// object of ours, next to LodArchive over the same file: a missing file, a directory, an empty file, a header cut at
// every length, a count with fewer entries than it says, random small archives, and a reopen of an open object (the
// header of the earlier open stays where the new file is short). Compared: open's result, the entry count and every
// entry's bytes, getItemIndex of present, absent and case-changed names.
TEST(Diff_LodFile_Open) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    namespace fs = std::filesystem;
    constexpr uint32_t kCtor = 0x4fa780, kOpen = 0x4fa8a0, kGetItem = 0x4fa610, kRead = 0x4fab20, kClear = 0x4fa590,
                       kDtor = 0x4fa800;
    const fs::path dir = fs::temp_directory_path() / ("h3_lodfile_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::create_directories(dir / "subdir", ec);
    std::mt19937 rng(9091);
    int compared = 0, bad = 0;
    auto write = [&](const std::string& name, const std::vector<uint8_t>& b) {
        const fs::path p = dir / name;
        FILE* f = std::fopen(p.string().c_str(), "wb");
        if (f) {
            if (!b.empty()) std::fwrite(b.data(), 1, b.size(), f);
            std::fclose(f);
        }
        return p.string();
    };
    auto archive = [&](uint32_t count, uint32_t entries, bool sorted) {
        std::vector<uint8_t> b(0x5c, 0);
        std::memcpy(b.data(), "LOD", 4);
        const uint32_t type = 200;
        std::memcpy(b.data() + 4, &type, 4);
        std::memcpy(b.data() + 8, &count, 4);
        std::vector<std::string> names;
        for (uint32_t i = 0; i < entries; ++i) {
            std::string n;
            for (int k = 0, l = 1 + int(rng() % 12); k < l; ++k) n += char('a' + rng() % 26);
            names.push_back(n + ".txt");
        }
        if (sorted) std::sort(names.begin(), names.end());
        for (const std::string& n : names) {
            uint8_t e[0x20] = {};
            std::memcpy(e, n.c_str(), std::min<size_t>(n.size(), 15));
            for (int k = 16; k < 0x20; ++k) e[k] = uint8_t(rng());
            b.insert(b.end(), e, e + 0x20);
        }
        return std::make_pair(b, names);
    };
    // One object of each side kept across a case and its reopen.
    alignas(4) static uint8_t obj[0x18c];
    // avail: the entry bytes the file holds. Entries past them are, in the original, copies of resize's T()
    // temporary - VC6 leaves a POD's T() uninitialized, so they hold stack garbage (zeros here): not compared, and
    // no lookups then.
    auto check = [&](LodArchive& ours, bool ourOk, int theirs, const std::vector<std::string>& names,
                     const std::string& what, size_t avail) {
        ++compared;
        std::string d;
        int opened;
        std::memcpy(&opened, obj + 0x104, 4);
        if ((theirs == 0) != ourOk || (opened != 0) != ourOk) d += "result " + std::to_string(theirs) + " ";
        if (ourOk && d.empty()) {
            int32_t n;
            uint8_t* first;
            uint8_t* last;
            std::memcpy(&n, obj + 0x178, 4);
            std::memcpy(&first, obj + 0x180, 4);
            std::memcpy(&last, obj + 0x184, 4);
            if (uint32_t(n) != ours.Header().count || size_t(last - first) != ours.Entries().size() * 0x20)
                d += "count " + std::to_string(n) + "/" + std::to_string(ours.Header().count) + " ";
            else if (!ours.Entries().empty() &&
                     std::memcmp(first, ours.Entries().data(), std::min(avail, size_t(last - first))) != 0)
                d += "entries ";
            if (avail < size_t(last - first)) {
                if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": " + d);
                return;
            }
            std::vector<std::string> q = names;
            q.push_back("absent.txt");
            q.push_back("");
            for (const std::string& n : names) {
                std::string u = n;
                for (char& c : u) c = char(std::toupper(static_cast<unsigned char>(c)));
                q.push_back(u);
            }
            for (const std::string& name : q) {
                const uint8_t* e = ref::CallThis<const uint8_t*>(kGetItem, static_cast<void*>(obj), name.c_str());
                const int mine = ours.FindIndex(name.c_str());
                const int their = e ? int((e - first) / 0x20) : -1;
                if (mine != their) {
                    d += "getItemIndex " + name + " " + std::to_string(their) + "/" + std::to_string(mine) + " ";
                    break;
                }
            }
        }
        if (!d.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": " + d);
    };
    auto avail = [](const std::string& path) {
        std::error_code e;
        const uintmax_t n = fs::is_regular_file(path, e) ? fs::file_size(path, e) : 0;
        return n > 0x5c ? size_t(n - 0x5c) : size_t(0);
    };
    auto run = [&](const std::string& path, const std::vector<std::string>& names, const std::string& what,
                   const std::string& reopen = std::string(), const std::vector<std::string>& names2 = {}) {
        std::memset(obj, 0xCD, sizeof obj);
        ref::CallThis<void>(kCtor, static_cast<void*>(obj));
        char buf[8];
        if (ref::CallThis<int>(kRead, static_cast<void*>(obj), static_cast<void*>(buf), 4) != -1)
            test::Fail(__FILE__, __LINE__, "read on a closed LODFile");
        LodArchive ours;
        int theirs = ref::CallThis<int>(kOpen, static_cast<void*>(obj), path.c_str(), 1);
        bool ok = ours.Open(path);
        check(ours, ok, theirs, names, what, avail(path));
        if (!reopen.empty()) {
            theirs = ref::CallThis<int>(kOpen, static_cast<void*>(obj), reopen.c_str(), 1);
            ok = ours.Open(reopen);
            check(ours, ok, theirs, names2, what + ", reopened", avail(reopen));
        }
        if (rng() % 2) ref::CallThis<void>(kClear, static_cast<void*>(obj));
        ref::CallThis<void>(kDtor, static_cast<void*>(obj));
    };
    run((dir / "missing.lod").string(), {}, "missing file");
    run((dir / "subdir").string(), {}, "a directory");
    run(write("empty.lod", {}), {}, "empty file");
    const auto full = archive(40, 40, true);
    for (size_t k = 1; k < 0x5c + 0x20 * 3; k += (k < 0x60 ? 1 : 7)) {
        std::vector<uint8_t> cut(full.first.begin(), full.first.begin() + long(std::min(k, full.first.size())));
        run(write("cut.lod", cut), {}, "cut at " + std::to_string(k));
    }
    for (int it = 0; it < test::Cases(400); ++it) {
        const uint32_t entries = rng() % 3 == 0 ? rng() % 6 : rng() % 300;
        const uint32_t count = rng() % 4 == 0 ? entries + 1 + rng() % 20 : entries;  // a count past the file
        const auto a = archive(count, entries, rng() % 5 != 0);
        std::vector<uint8_t> bytes = a.first;
        if (rng() % 4 == 0 && bytes.size() > 0x5c) bytes.resize(0x5c + rng() % (bytes.size() - 0x5c));  // cut entries
        const std::string p = write("a" + std::to_string(it % 2) + ".lod", bytes);
        if (rng() % 3 == 0) {
            const auto b = archive(rng() % 50, rng() % 50, true);
            std::vector<uint8_t> second = b.first;
            if (rng() % 2) second.resize(rng() % 0x5c);  // a short header: the first open's count stays
            run(p, a.second, "case " + std::to_string(it), write("b.lod", second), b.second);
        } else {
            run(p, a.second, "case " + std::to_string(it));
        }
    }
    fs::remove_all(dir, ec);
    std::printf("  archives compared %d\n", compared);
    CHECK_EQ(bad, 0);
}
