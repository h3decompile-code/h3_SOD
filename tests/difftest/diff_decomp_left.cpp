// The decomp-left71 block (re/notes/decomp-left71.md): the last homm3-decomp functions the port lacked, against the
// image's bodies. GOG only (the addresses are the GOG exe's).
//   Diff_GameUnsaved         gameUnsaved GOG 0x4f4310 vs h3::game::GameUnsaved over the three managers' globals.
//   Diff_WinFile             winfile.obj's File GOG 0x5ffb20..0x5ffd90 vs app::File: the same random operations on
//                            twin temporary files (open modes, missing files, reads, writes, every seek, the length,
//                            close, delete), the results, the bytes read and the positions compared.
//   Diff_FileVersionInfo     TFileVersionInfo GOG 0x5eeda0 / 0x5eedf0 / 0x5eee00 vs app::FileVersionInfo: the GOG exe,
//                            system DLLs, the test's own exe and a missing file; several value names.
//   Diff_CsLock              TCSLock GOG 0x50d890 / 0x50cd80 vs app::CsLock: the section's owner and recursion.
//   Diff_ObjectSlotTraits    the slot traits' constructors, destructor and contains GOG 0x5141b0..0x514530 vs
//                            h3/map/object_slot_traits.h over random records.
//   Diff_ResourceGetSize     the nine resources' getSize (vtable slot 2) vs h3/res/resource_size.h.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "app/win_wrappers.h"
#include "difftest/advmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/game/game_unsaved.h"
#include "h3/map/object_slot_traits.h"
#include "h3/res/resource_size.h"
#include "test.h"

namespace {

std::string TempName(const char* tag) {
    char dir[MAX_PATH];
    GetTempPathA(MAX_PATH, dir);
    return std::string(dir) + "h3_decomp_left71_" + std::to_string(GetCurrentProcessId()) + "_" + tag + ".bin";
}

}  // namespace

// gameUnsaved GOG 0x4f4310: g_advManager 0x699268, g_combatManager 0x6993d0, g_townManager 0x6994fc each null or a
// manager whose m_status (+0x34) is 0, 1 (active), 2 (suspended) or another value.
TEST(Diff_GameUnsaved) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    static const uint32_t kGlobals[3] = {0x699268, 0x6993d0, 0x6994fc};
    advstand::SavedGlobal s0(kGlobals[0], 4), s1(kGlobals[1], 4), s2(kGlobals[2], 4);
    static const int32_t kStatuses[] = {-1, 0, 1, 2, 3, 0x101};  // -1: no manager
    const int n = int(sizeof kStatuses / sizeof kStatuses[0]);
    std::vector<uint8_t> managers[3];
    for (auto& m : managers) m.assign(0x40, 0);
    int bad = 0, cases = 0;
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b)
            for (int c = 0; c < n; ++c) {
                const int32_t st[3] = {kStatuses[a], kStatuses[b], kStatuses[c]};
                const int32_t* ptrs[3] = {};
                for (int i = 0; i < 3; ++i) {
                    if (st[i] < 0) {
                        uistand::At<uint32_t>(kGlobals[i]) = 0;
                    } else {
                        std::memcpy(&managers[i][0x34], &st[i], 4);
                        uistand::At<uint32_t>(kGlobals[i]) = uint32_t(uintptr_t(managers[i].data()));
                        ptrs[i] = &st[i];
                    }
                }
                const int32_t theirs = ref::CallCdecl<int32_t>(0x4f4310);
                const int32_t ours = h3::game::GameUnsaved(ptrs[0], ptrs[1], ptrs[2]);
                ++cases;
                if (theirs != ours && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "statuses " + std::to_string(st[0]) + " " + std::to_string(st[1]) +
                                                       " " + std::to_string(st[2]) + ": image " +
                                                       std::to_string(theirs) + ", port " + std::to_string(ours));
            }
    std::printf("  gameUnsaved: %d cases\n", cases);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uint32_t kFileCtor = 0x5ffb20, kFileDtor = 0x5ffb40, kFileIsOpen = 0x5ffb60, kFileClose = 0x5ffb70,
                   kFileDelete = 0x5ffb90, kFileOpen = 0x5ffbc0, kFileWrite = 0x5ffc50, kFileRead = 0x5ffc80,
                   kFileSeekEnd = 0x5ffcb0, kFileSeekBegin = 0x5ffcd0, kFileSeekCur = 0x5ffcf0, kFileSeek = 0x5ffd20,
                   kFilePosition = 0x5ffd70, kFileLength = 0x5ffd90;
constexpr uint32_t kFileVtable = 0x643d20;

uint32_t Position(void* h) { return h ? SetFilePointer(h, 0, nullptr, FILE_CURRENT) : 0xffffffffu; }
}  // namespace

// File (winfile.obj): the image's object (268 bytes: vtable, m_file +4, m_lastError, m_open +0x108) and app::File run
// the same random operations on two files with the same contents; every result, the bytes read, the handles'
// positions and whether a handle is open compared after each step. The destructor closes what is left open.
TEST(Diff_WinFile) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::string nameA = TempName("A"), nameB = TempName("B");
    std::mt19937 r(7101);
    int bad = 0, steps = 0;
    const int rounds = test::Cases(160);
    for (int round = 0; round < rounds && bad < 6; ++round) {
        DeleteFileA(nameA.c_str());
        DeleteFileA(nameB.c_str());
        if (r() % 4) {  // an existing file of random bytes
            std::vector<uint8_t> bytes(r() % 600);
            for (uint8_t& b : bytes) b = uint8_t(r());
            for (const std::string* n : {&nameA, &nameB}) {
                FILE* f = std::fopen(n->c_str(), "wb");
                if (!bytes.empty()) std::fwrite(bytes.data(), 1, bytes.size(), f);
                std::fclose(f);
            }
        }
        std::vector<uint8_t> image(0x10c, 0xcd);
        void* const self = image.data();
        void* const ret = ref::CallThis<void*>(kFileCtor, self);
        uint32_t vt, handle;
        std::memcpy(&vt, &image[0], 4);
        std::memcpy(&handle, &image[4], 4);
        if (ret != self || vt != kFileVtable || handle != 0 || image[0x108] != 0) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "File::File's fields");
        }
        app::File ours;
        const int nsteps = 1 + int(r() % 24);
        for (int s = 0; s < nsteps; ++s) {
            uint32_t a = 0, b = 0;
            std::vector<uint8_t> bufA, bufB;
            std::string what;
            switch (r() % 12) {
            case 0:
            case 1: {
                static const uint32_t kModes[] = {0x80000000u, 0x40000000u, 0xC0000000u};
                const uint32_t mode = kModes[r() % 3];
                what = "open " + std::to_string(mode >> 30);
                // Now and then a folder: it exists (access), CreateFileA fails on it (INVALID_HANDLE_VALUE).
                const bool folder = r() % 6 == 0;
                const std::string dir = nameA.substr(0, nameA.find_last_of('\\'));
                if (folder) what += " folder";
                a = ref::CallThis<uint8_t>(kFileOpen, self, folder ? dir.c_str() : nameA.c_str(), mode);
                b = ours.Open(folder ? dir.c_str() : nameB.c_str(), app::File::Mode(mode));
                break;
            }
            case 2: {
                const uint32_t n = r() % 300;
                bufA.assign(n + 4, 0x5a);
                bufB.assign(n + 4, 0x5a);
                what = "read " + std::to_string(n);
                a = ref::CallThis<uint32_t>(kFileRead, self, static_cast<void*>(bufA.data()), n);
                b = ours.Read(bufB.data(), n);
                break;
            }
            case 3: {
                const uint32_t n = r() % 200;
                std::vector<uint8_t> data(n + 1);
                for (uint8_t& c : data) c = uint8_t(r());
                what = "write " + std::to_string(n);
                a = ref::CallThis<uint32_t>(kFileWrite, self, static_cast<void*>(data.data()), n);
                b = ours.Write(data.data(), n);
                break;
            }
            case 4:
                what = "seekBegin";
                a = ref::CallThis<uint32_t>(kFileSeekBegin, self);
                b = ours.SeekBegin();
                break;
            case 5:
                what = "seekEnd";
                a = ref::CallThis<uint32_t>(kFileSeekEnd, self);
                b = ours.SeekEnd();
                break;
            case 6: {
                const int32_t d = int32_t(r() % 400) - 150;
                what = "seekCur " + std::to_string(d);
                a = ref::CallThis<uint32_t>(kFileSeekCur, self, d);
                b = ours.SeekCur(d);
                break;
            }
            case 7: {
                const uint32_t by = r() % 3 ? r() % 500 : uint32_t(-int32_t(r() % 100));
                const uint32_t from = r() % 2 ? 0 : r() % 500;
                what = "seek " + std::to_string(by) + " " + std::to_string(from);
                a = ref::CallThis<uint32_t>(kFileSeek, self, by, from);
                b = ours.Seek(by, from);
                break;
            }
            case 8:
                what = "getPosition";
                a = ref::CallThis<uint32_t>(kFilePosition, self);
                b = ours.GetPosition();
                break;
            case 9:
                what = "getLength";
                a = ref::CallThis<uint32_t>(kFileLength, self);
                b = ours.GetLength();
                break;
            case 10:
                what = "close";
                a = ref::CallThis<uint8_t>(kFileClose, self);
                b = ours.Close();
                break;
            case 11:
                if (r() % 4 == 0) {  // deleteFile: static, open handles make it fail
                    what = "delete";
                    a = ref::CallFast<uint8_t>(kFileDelete, nameA.c_str());  // fastcall (static)
                    b = app::File::Delete(nameB.c_str());
                } else {
                    what = "isOpen";
                    a = ref::CallThis<uint8_t>(kFileIsOpen, self);
                    b = ours.IsOpen();
                }
                break;
            }
            std::memcpy(&handle, &image[4], 4);
            void* const ha = reinterpret_cast<void*>(uintptr_t(handle));
            std::string d;
            if (a != b) d = "result " + std::to_string(a) + " vs " + std::to_string(b);
            else if (bufA != bufB) d = "the bytes read";
            else if ((ha != nullptr) != (ours.Handle() != nullptr)) d = "open state";
            else if (Position(ha) != Position(ours.Handle())) d = "position";
            ++steps;
            if (!d.empty()) {
                if (bad++ < 6)
                    test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + " step " + std::to_string(s) +
                                                       " (" + what + "): " + d);
                break;
            }
        }
        ref::CallThis<void>(kFileDtor, self);  // closes what is left open (ours: at the scope's end)
    }
    DeleteFileA(nameA.c_str());
    DeleteFileA(nameB.c_str());
    std::printf("  File: %d rounds, %d operations\n", rounds, steps);
    CHECK_EQ(bad, 0);
}

namespace {
// The image's std::string (VC6 Dinkumware): the allocator byte, _Ptr, _Len, _Res.
struct Vc6String {
    uint32_t alloc = 0;
    const char* ptr = nullptr;
    uint32_t len = 0, res = 0;
};
}  // namespace

// TFileVersionInfo: the image's object (m_data) built on a file, getVersionInfo(name, &string) for several names
// against app::FileVersionInfo; the found flag and the bytes (the length VerQueryValueA gives) compared.
TEST(Diff_FileVersionInfo) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    char self[MAX_PATH] = {}, sys[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    GetSystemDirectoryA(sys, MAX_PATH);
    const char* gog = std::getenv("H3_GOG_EXE");
    std::vector<std::string> files = {self, std::string(sys) + "\\kernel32.dll", std::string(sys) + "\\user32.dll",
                                      std::string(sys) + "\\version.dll", TempName("missing"),
                                      std::string(sys) + "\\drivers\\etc\\hosts"};
    if (gog) files.push_back(gog);
    static const char* const kNames[] = {"ProductVersion", "FileVersion", "CompanyName", "ProductName",
                                         "FileDescription", "LegalCopyright", "OriginalFilename", "Comments",
                                         "NoSuchValue", ""};
    int bad = 0, cases = 0, found = 0;
    for (const std::string& f : files) {
        uint32_t image[1] = {0xcccccccc};
        ref::CallThis<void*>(0x5eeda0, static_cast<void*>(image), f.c_str());
        app::FileVersionInfo ours(f.c_str());
        if ((image[0] != 0) != ours.HasData()) {
            ++bad;
            test::Fail(__FILE__, __LINE__, f + ": the version block");
        }
        for (const char* name : kNames) {
            Vc6String s;
            const bool a = ref::CallThis<bool>(0x5eee00, static_cast<void*>(image), name, static_cast<void*>(&s));
            std::string mine = "untouched";
            const bool b = ours.GetVersionInfo(name, &mine);
            const std::string theirs = a ? std::string(s.ptr ? s.ptr : "", s.len) : "untouched";
            ++cases;
            found += a;
            if (a != b || theirs != mine) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, f + " " + name + ": image " + std::to_string(a) + " '" + theirs +
                                                       "', port " + std::to_string(b) + " '" + mine + "'");
            }
        }
        ref::CallThis<void>(0x5eedf0, static_cast<void*>(image));
    }
    std::printf("  TFileVersionInfo: %d queries, %d found\n", cases, found);
    CHECK(found > 0);
    CHECK_EQ(bad, 0);
}

// TCSLock: the image's constructor enters the section (owner: this thread, recursion 1, the pointer stored), its
// destructor leaves it; app::CsLock the same, nested in both orders.
TEST(Diff_CsLock) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    CRITICAL_SECTION cs;
    InitializeCriticalSection(&cs);
    const HANDLE me = reinterpret_cast<HANDLE>(uintptr_t(GetCurrentThreadId()));
    uint32_t lock[1] = {0};
    void* const r = ref::CallThis<void*>(0x50d890, static_cast<void*>(lock), &cs);
    CHECK(r == static_cast<void*>(lock));
    CHECK(lock[0] == uint32_t(uintptr_t(&cs)));
    CHECK(cs.RecursionCount == 1 && cs.OwningThread == me);
    {
        app::CsLock ours(reinterpret_cast<RTL_CRITICAL_SECTION*>(&cs));
        CHECK(cs.RecursionCount == 2 && cs.OwningThread == me);
    }
    CHECK(cs.RecursionCount == 1);
    ref::CallThis<void>(0x50cd80, static_cast<void*>(lock));
    CHECK(cs.RecursionCount == 0 && cs.OwningThread == nullptr);
    {
        app::CsLock ours(reinterpret_cast<RTL_CRITICAL_SECTION*>(&cs));
        CHECK(cs.RecursionCount == 1 && cs.OwningThread == me);
        ref::CallThis<void*>(0x50d890, static_cast<void*>(lock), &cs);
        CHECK(cs.RecursionCount == 2);
        ref::CallThis<void>(0x50cd80, static_cast<void*>(lock));
        CHECK(cs.RecursionCount == 1);
    }
    CHECK(cs.RecursionCount == 0);
    DeleteCriticalSection(&cs);
}

// getAvailableDiskSpace GOG 0x50c7a0 against app::GetAvailableDiskSpace: the image's GetDiskFreeSpaceA import and our
// seam both answer from one fake drive - random cluster and sector sizes and free clusters (large ones wrap the
// 32-bit product), one case in eight a failure (0, whatever the outputs hold) - and the root asked (null in both).
namespace {
struct FakeDrive {
    BOOL ok = TRUE;
    DWORD sectors = 0, bytes = 0, freeClusters = 0, total = 0;
    int calls = 0;
    bool nullRoot = true;
} g_drive;
BOOL WINAPI FakeGetDiskFreeSpace(LPCSTR root, LPDWORD sectors, LPDWORD bytes, LPDWORD freeClusters, LPDWORD total) {
    ++g_drive.calls;
    g_drive.nullRoot = g_drive.nullRoot && root == nullptr;
    *sectors = g_drive.sectors;
    *bytes = g_drive.bytes;
    *freeClusters = g_drive.freeClusters;
    *total = g_drive.total;
    return g_drive.ok;
}
}  // namespace

TEST(Diff_AvailableDiskSpace) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    CHECK(ref::HookImport("KERNEL32.dll", "GetDiskFreeSpaceA", reinterpret_cast<const void*>(&FakeGetDiskFreeSpace)));
    std::mt19937 r(0x50c7a0);
    int bad = 0, wrapped = 0, low = 0, failed = 0;
    const int kCases = 4000;
    for (int c = 0; c < kCases; ++c) {
        g_drive.ok = r() % 8 ? TRUE : FALSE;
        g_drive.sectors = c < 4 ? uint32_t(c) : (r() % 4 ? (1u << (r() % 8)) : r());
        g_drive.bytes = r() % 4 ? (512u << (r() % 4)) : r() % 0x10000;
        g_drive.freeClusters = r() % 3 == 0 ? r() % 0x400 : (r() % 2 ? r() : r() % 0x1000000);
        g_drive.total = r();
        g_drive.calls = 0;
        const uint32_t ref = ref::CallCdecl<uint32_t>(0x50c7a0);
        const int refCalls = g_drive.calls;
        g_drive.calls = 0;
        const uint32_t ours = app::GetAvailableDiskSpace(
            reinterpret_cast<app::GetDiskFreeSpaceFn>(&FakeGetDiskFreeSpace));
        if (ref != ours || refCalls != 1 || g_drive.calls != 1) {
            if (++bad <= 5)
                std::printf("  case %d: ok %d %u*%u*%u: ref 0x%x ours 0x%x\n", c, int(g_drive.ok), g_drive.freeClusters,
                            g_drive.bytes, g_drive.sectors, ref, ours);
        }
        if (!g_drive.ok) ++failed;
        else if (uint64_t(g_drive.freeClusters) * g_drive.bytes * g_drive.sectors > 0xffffffffull) ++wrapped;
        if (ref < 0x500000) ++low;
    }
    ref::HookImport("KERNEL32.dll", "GetDiskFreeSpaceA",
                    reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleA("KERNEL32.dll"), "GetDiskFreeSpaceA")));
    std::printf("  getAvailableDiskSpace: %d cases, %d failed, %d wrapped, %d under 5 MB\n", kCases, failed, wrapped,
                low);
    CHECK(g_drive.nullRoot);
    CHECK(failed > 0 && wrapped > 0 && low > 0);
    CHECK_EQ(bad, 0);
}

// The object slot traits: the image's constructors (vtable 0x6402c4 terrain, 0x6402d4 all terrains, 0x6402dc
// category; the field at +4) and destructor (the base's 0x6402cc), and contains over records (TObjectType 0x4c: the
// recommended terrain mask +0x18, the slot category +0x24) with random masks (whole words too: count reads them all)
// and categories. A terrain past 9 throws std::_Xran in the image: only ours is asked (refused).
TEST(Diff_ObjectSlotTraits) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using h3::map::ObjectSlotTraits;
    std::mt19937 r(7102);
    int bad = 0, cases = 0, hits = 0;
    const auto kindOf = [](uint32_t vt) {
        return vt == 0x6402c4 ? ObjectSlotTraits::Kind::kTerrain
               : vt == 0x6402d4 ? ObjectSlotTraits::Kind::kAllTerrain
               : vt == 0x6402dc ? ObjectSlotTraits::Kind::kCategory
               : vt == 0x6402cc ? ObjectSlotTraits::Kind::kDestroyed
                                : ObjectSlotTraits::Kind(-1);
    };
    const int n = test::Cases(40000);
    for (int c = 0; c < n && bad < 8; ++c) {
        uint32_t image[2] = {0xcccccccc, 0xcccccccc};
        const int which = int(r() % 3);
        const int32_t value = r() % 8 ? int32_t(r() % 12) - 1 : int32_t(r());
        ObjectSlotTraits ours;
        if (which == 0) {
            ref::CallThis<void*>(0x5142a0, static_cast<void*>(image), value);
            ours = h3::map::MakeTerrainSlotTraits(value);
        } else if (which == 1) {
            ref::CallThis<void*>(0x5144b0, static_cast<void*>(image));
            ours = h3::map::MakeAllTerrainSlotTraits();
        } else {
            ref::CallThis<void*>(0x514510, static_cast<void*>(image), value);
            ours = h3::map::MakeCategorySlotTraits(value);
        }
        if (kindOf(image[0]) != ours.kind || (which != 1 && int32_t(image[1]) != ours.value)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the constructed traits");
            continue;
        }
        std::vector<uint8_t> rec(0x4c, 0);
        h3::map::ObjectTypeRecord ot;
        ot.editorTerrains = r() % 4 ? (r() & r() & 0x3ff) : uint32_t(r());
        ot.group = r() % 3 ? int32_t(r() % 7) - 1 : r() % 2 ? 0 : int32_t(r());
        std::memcpy(&rec[0x18], &ot.editorTerrains, 4);
        std::memcpy(&rec[0x24], &ot.group, 4);
        const std::optional<bool> mine = h3::map::SlotContains(ours, ot);
        ++cases;
        if (which == 0 && uint32_t(value) >= 10 && ot.group == 0) {
            if (mine.has_value() && bad++ < 8) test::Fail(__FILE__, __LINE__, "terrain past 9 not refused");
            continue;
        }
        static const uint32_t kContains[3] = {0x5141b0, 0x514220, 0x514260};
        const bool theirs = ref::CallThis<bool>(kContains[which], static_cast<void*>(image), static_cast<void*>(rec.data()));
        hits += theirs;
        if (!mine || *mine != theirs) {
            if (bad++ < 8)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " kind " + std::to_string(which) +
                                                   " value " + std::to_string(value) + " mask " +
                                                   std::to_string(ot.editorTerrains) + " group " +
                                                   std::to_string(ot.group) + ": image " + std::to_string(theirs));
        }
        ref::CallThis<void>(0x514530, static_cast<void*>(image));
        h3::map::DestroySlotTraits(ours);
        if (kindOf(image[0]) != ours.kind && bad++ < 8) test::Fail(__FILE__, __LINE__, "the destructor's vtable");
    }
    std::printf("  slot traits: %d cases, %d contained\n", cases, hits);
    CHECK(hits > 0);
    CHECK_EQ(bad, 0);
}

// The resources' getSize (vtable slot 2): each image body over an object whose data-size field (or line vector) is
// random, against h3/res/resource_size.h.
TEST(Diff_ResourceGetSize) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(7103);
    int bad = 0;
    std::vector<uint8_t> obj(0x60, 0);
    const auto set = [&](size_t at, uint32_t v) { std::memcpy(&obj[at], &v, 4); };
    const auto call = [&](uint32_t fn) { return ref::CallThis<uint32_t>(fn, static_cast<void*>(obj.data())); };
    const auto expect = [&](const char* what, uint32_t theirs, uint32_t ours) {
        if (theirs != ours && bad++ < 8)
            test::Fail(__FILE__, __LINE__, std::string(what) + ": image " + std::to_string(theirs) + ", port " +
                                               std::to_string(ours));
    };
    for (int c = 0; c < 2000; ++c) {
        const uint32_t v = c < 8 ? uint32_t(c) - 4 : uint32_t(r());
        std::fill(obj.begin(), obj.end(), uint8_t(r()));
        set(0x1c, v);
        expect("Bitmap24Bit", call(0x44f180), h3::res::Bitmap24Size(v));
        expect("Bitmap816", call(0x44fe30), h3::res::Bitmap816Size(v));
        expect("CSpriteFrame", call(0x47c560), h3::res::SpriteFrameSize(v));
        expect("CSprite", call(0x47bd50), h3::res::SpriteSize());
        expect("TPalette16", call(0x522b40), h3::res::Palette16Size());
        expect("TPalette24", call(0x522f70), h3::res::Palette24Size());
        set(0x24, v);
        expect("sample", call(0x566e90), h3::res::SampleSize(v));
        set(0x30, v);
        expect("TSpreadsheetResource", call(0x5bc160), h3::res::SpreadsheetResourceSize(v));
        const uint32_t begin = r() % 5 ? uint32_t(r()) : 0, end = r() % 2 ? begin + 4 * (r() % 1000) : uint32_t(r());
        set(0x20, begin);
        set(0x24, end);
        expect("TTextResource", call(0x5bbe20), h3::res::TextResourceSize(begin, end));
    }
    CHECK_EQ(bad, 0);
}
