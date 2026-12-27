// Block D3: the Russian MegaPack's module SUPER_RUS.DLL (HD.Pack.SuperRus) and the menu places HD itself writes for a
// Russian game (re/notes/hd_mod.md "Block D3"). Stand copies of their own:
//   game_rus, game_rus_1024x768  MegaPack_Rus on, with an "eng+rus fonts" pack before and after it in the order.
//     HdRus_Numbers   every row of the module in hd_sodsp_patches.csv: HD's image against ours, the exe on disk against
//                     the original's numbers.
//     HdRus_Handlers  its two handlers (TCampaignSetWindow's constructor, the campaign file) and the packs it renames.
//   game_sodru                   Compability\#sod_en\Pack.ini with the numbers of #sod_ru's: the folder HD picks for
//     the Russian exe, which the stand's exe is not.
//     HdRus_PackIni   the 57 rows _HD3_.dll 0x10072080 writes from it.
// The windows' pixels with the same numbers: the GOG tests Diff_MegaPack* and Diff_MainMenuRussianLayout,
// Diff_MainMenuCampaignSetRussian.
#include <windows.h>
#undef DialogBox

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/superrus_rows.h"
#include "h3/mod/hd_packs.h"
#include "h3/res/overlay.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using h3::ui::menu::MenuLayout;
using h3::ui::menu::MenuPlaces;
using superrus::Row;

constexpr uint32_t kSetPlacesRva = 0x12df, kOpenCampaignRva = 0x136d, kStoredFolderRva = 0x11b60;  // SUPER_RUS.DLL
constexpr uint32_t kPackIniPlacesRva = 0x71f90, kIndexFindRva = 0x6a910;                            // _HD3_.dll
constexpr uint32_t kGetWidget = 0x5ff5b0;
constexpr int kOpenMode = 0x21;

uint8_t* Module(const char* name) { return reinterpret_cast<uint8_t*>(GetModuleHandleA(name)); }
uint8_t* SuperRus() { return Module("SUPER_RUS.DLL"); }

bool Same(const std::string& what, long long hd, long long ours) {
    if (hd == ours) return true;
    std::printf("  %s: HD %lld, ours %lld\n", what.c_str(), hd, ours);
    return false;
}
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}
const uint8_t* Image(uint32_t at) { return reinterpret_cast<const uint8_t*>(uintptr_t(at)); }

// The exe on disk, before HD's patches.
class DiskExe {
public:
    DiskExe() {
        std::ifstream f(hd::HdDir() + "\\_HD3_Data\\Heroes3.exe", std::ios::binary);
        data_.assign(std::istreambuf_iterator<char>(f), {});
    }
    bool Ok() const { return data_.size() > 0x1000; }
    const uint8_t* At(uint32_t va) const {
        const uint8_t* d = reinterpret_cast<const uint8_t*>(data_.data());
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(d + reinterpret_cast<const IMAGE_DOS_HEADER*>(d)->e_lfanew);
        const auto* s = IMAGE_FIRST_SECTION(nt);
        const uint32_t rva = va - 0x400000;
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
            if (rva >= s[i].VirtualAddress && rva < s[i].VirtualAddress + s[i].SizeOfRawData)
                return d + s[i].PointerToRawData + (rva - s[i].VirtualAddress);
        return d;
    }

private:
    std::string data_;
};

// The addresses of a module's rows in the reference patch list: {address, size}, one entry per row.
std::vector<std::pair<uint32_t, int>> RowsOf(const std::string& module, int firstId, int lastId) {
    std::vector<std::pair<uint32_t, int>> out;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_sodsp_patches.csv");
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        unsigned at = 0;
        int size = 0, id = 0;
        char kind[32] = {};
        if (std::sscanf(line.c_str(), "0x%x,%d,%31[^,],%d,", &at, &size, kind, &id) != 4) continue;
        if (line.substr(line.rfind(',') + 1) == module && id >= firstId && id <= lastId) out.push_back({at, size});
    }
    return out;
}

// HD's image holds our number at every row of `ours`; `listed` has no row that `ours` and `hooks` leave out.
bool CompareRows(const std::vector<Row>& ours, const std::vector<std::pair<uint32_t, int>>& listed, const std::set<uint32_t>& hooks) {
    bool ok = true;
    std::map<uint32_t, const Row*> byAddress;
    for (const Row& r : ours) {
        byAddress[r.address] = &r;
        ok &= Same(Hex(r.address), superrus::ReadAt(Image(r.address), r.size), r.pack);
    }
    std::set<uint32_t> seen;
    for (const auto& [at, size] : listed) {
        seen.insert(at);
        if (hooks.count(at)) continue;
        const auto it = byAddress.find(at);
        ok &= Same(Hex(at) + " covered", it != byAddress.end(), 1);
        if (it != byAddress.end()) ok &= Same(Hex(at) + " size", size, it->second->size);
    }
    ok &= Same("our numbers that HD does not write", 0, (long long)(byAddress.size() + hooks.size()) - (long long)seen.size());
    std::printf("  %zu rows, %zu addresses, %zu numbers\n", listed.size(), seen.size(), ours.size());
    return ok;
}

// A HiHook's object: its getDefault (vtable +0x2c) gives `original`.
struct FakeHook {
    void* vtable[0x20] = {};
    void* object[4] = {vtable};
    FakeHook(calltrap::Traps& traps, void* original) {
        void* get = traps.Thunk(1, Conv::Callee, [original](const Call&) { return uint32_t(uintptr_t(original)); });
        for (void*& v : vtable) v = get;
    }
    operator void*() { return object; }
};

// A handler of 0x456ba0 on a window whose widgets 100 and 101 are ours; `missing`: an id the window has not.
bool ComparePlates(uint8_t* handler, const MenuPlaces& p, const char* name) {
    bool ok = true;
    for (int missing : {0, 100, 101}) {
        std::vector<std::string> calls;
        alignas(4) uint8_t window[0x80] = {}, widgets[2][0x40];
        std::memset(widgets, 0x55, sizeof widgets);
        {
            calltrap::Traps traps;
            void* original = traps.Thunk(0, Conv::Callee, [&](const Call& c) {
                calls.push_back(c.ecx == uint32_t(uintptr_t(window)) ? "constructor" : "constructor of another");
                return c.ecx;
            });
            traps.Add(kGetWidget, 1, Conv::Callee, [&](const Call& c) {
                calls.push_back(std::to_string(c.I(0)));
                return c.I(0) == missing ? 0u : uint32_t(uintptr_t(widgets[c.I(0) == 101]));
            });
            FakeHook hook(traps, original);
            using Handler = void*(__stdcall*)(void*, void*);
            void* r = reinterpret_cast<Handler>(handler)(hook, window);
            ok &= Same(std::string(name) + ": returns the window", r == window, 1);
        }
        ok &= Same(std::string(name) + ": the constructor first", calls.size() == 3 && calls[0] == "constructor", 1);
        for (int i = 0; i < 2; ++i) {
            const h3::ui::menu::MenuRect& r = i ? p.setAb : p.setSod;
            uint8_t want[0x40];
            std::memset(want, 0x55, sizeof want);
            if (missing != 100 + i) {
                const int16_t place[4] = {int16_t(r.x), int16_t(r.y), int16_t(r.w), int16_t(r.h)};
                std::memcpy(want + 0x18, place, sizeof place);
            }
            ok &= Same(std::string(name) + ": the widget " + std::to_string(100 + i), std::memcmp(widgets[i], want, sizeof want), 0);
        }
    }
    return ok;
}

// HD's index of the loose files ("HD.Files"): the path of a name, "" when it has none.
std::string IndexFind(const char* name) {
    uint8_t* index = *reinterpret_cast<uint8_t**>(hdopt::HdVariable("HD.Files"));
    using Find = const char*(__thiscall*)(void*, const char*);
    const char* p = reinterpret_cast<Find>(uintptr_t(Module("_HD3_.dll") + kIndexFindRva))(index, name);
    return p ? p : "";
}
bool SamePath(std::string a, std::string b) {
    char full[2][MAX_PATH] = {};
    GetFullPathNameA(a.c_str(), MAX_PATH, full[0], nullptr);
    GetFullPathNameA(b.c_str(), MAX_PATH, full[1], nullptr);
    return _stricmp(full[0], full[1]) == 0;
}

std::string PacksFolder() { return hd::HdDir() + "\\_HD3_Data\\Packs\\"; }

}  // namespace

TEST(HdRus_Numbers) {
    if (!SuperRus()) SKIP("a stand copy with MegaPack_Rus on only (game_rus)");
    const DiskExe disk;
    CHECK(disk.Ok());
    if (!disk.Ok()) return;
    const std::vector<Row> rows = superrus::Rows();
    const auto listed = RowsOf("HD.Pack.SuperRus", 0, 1 << 30);
    CHECK_EQ(listed.size(), size_t(179));
    bool ok = CompareRows(rows, listed, {superrus::kCampaignSetCtor, superrus::kCampaignOpenCall, superrus::kLobbyBackground});
    // The original's numbers: the exe on disk is the ENG one, whose menu tables differ from the GOG exe's (the
    // reference of our MenuLayout::Reference); the rest is the same in both.
    for (const Row& r : rows)
        if (r.size != 2) ok &= Same(Hex(r.address) + " on disk", superrus::ReadAt(disk.At(r.address), r.size), r.original);
    ok &= Same("0x57a283", uint32_t(superrus::ReadAt(Image(superrus::kLobbyBackground), 4)), superrus::kLobbyBackgroundCode);
    ok &= Same("0x57a283's jump", superrus::kLobbyBackground + 4 + *Image(superrus::kLobbyBackground + 3), superrus::kLobbyBackgroundLands);
    ok &= Same("0x456ba0 hooked", *Image(superrus::kCampaignSetCtor), 0xe9);
    ok &= Same("0x4884a5 hooked", *Image(superrus::kCampaignOpenCall) == 0xe8 &&
                                      std::memcmp(Image(superrus::kCampaignOpenCall), disk.At(superrus::kCampaignOpenCall), 5) != 0, 1);
    CHECK(ok);
}

TEST(HdRus_Handlers) {
    uint8_t* dll = SuperRus();
    if (!dll) SKIP("a stand copy with MegaPack_Rus on only (game_rus)");
    bool ok = ComparePlates(dll + kSetPlacesRva, h3::ui::menu::PlacesOf(MenuLayout::MegaPack), "SUPER_RUS");

    // The campaign file: first from the folder that was current when the module was loaded, which is the pack's own.
    const std::string mega = PacksFolder() + "MegaPack_Rus 1.2", stored = reinterpret_cast<const char*>(dll + kStoredFolderRva);
    ok &= Same("the stored folder is the pack's", SamePath(stored, mega), 1);
    for (const auto& [name, base] : {std::pair<const char*, const char*>{"CRAG.H3C", "CRAG.H3C"}, {"Maps\\good1.h3c", "good1.h3c"}, {"none.h3c", "none.h3c"}})
        for (bool found : {true, false}) {
            std::vector<std::string> opened;
            std::vector<int> modes;
            uint32_t result = 0;
            {
                calltrap::Traps traps;
                void* original = traps.Thunk(2, Conv::Cdecl, [&](const Call& c) {
                    opened.push_back(reinterpret_cast<const char*>(uintptr_t(c.A(0))));
                    modes.push_back(c.I(1));
                    return found || opened.size() == 2 ? uint32_t(0x100 + opened.size()) : 0u;
                });
                FakeHook hook(traps, original);
                using Handler = uint32_t(__cdecl*)(void*, const char*, int);
                result = reinterpret_cast<Handler>(dll + kOpenCampaignRva)(hook, name, kOpenMode);
            }
            const std::vector<std::string> want = found ? std::vector<std::string>{stored + "\\" + base} : std::vector<std::string>{stored + "\\" + base, name};
            ok &= Same(std::string(name) + ": the names opened", opened == want, 1);
            ok &= Same(std::string(name) + ": the file returned", result, 0x100u + want.size());
            for (int m : modes) ok &= Same(std::string(name) + ": the mode", m, kOpenMode);
        }
    // Ours asks one index of the packs' loose files for Maps\<name> (App::CampaignFile, App::HdFile). _Fiopen ends in
    // fopen, where HD's own index drops the path: both of the module's names give the index's file.
    h3::mod::HdPackUse use = h3::mod::UseHdPacks({PacksFolder() + "Eng+Rus Fonts one", PacksFolder() + "ExchangeHeroesCastle", mega,
                                                  PacksFolder() + "eng+rus fonts two", PacksFolder() + "SoD_SP"});
    CHECK(use.superRus);
    h3::res::FileOverlay files;
    for (const std::string& f : use.files) files.AddFolder(f);
    WIN32_FIND_DATAA fd;
    const HANDLE h = FindFirstFileA((mega + "\\*.h3c").c_str(), &fd);
    int campaigns = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::string* mine = files.Find((std::string("Maps\\") + fd.cFileName).c_str());
            ok &= Same(std::string(fd.cFileName) + ": ours finds it", mine != nullptr, 1);
            for (const std::string& name : {stored + "\\" + fd.cFileName, std::string(fd.cFileName)})
                ok &= mine && Same(name + ": the file", SamePath(IndexFind(name.c_str()), *mine), 1);
            ++campaigns;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    CHECK(campaigns > 0);

    // The packs the module takes out of HD's list: the one before it is in the index already, neither is a folder of
    // the list any more (H3.LodTable opens the archives of the list's folders later).
    ok &= Same("the pack before it: its loose file", !IndexFind("zzone.txt").empty(), files.Find("zzone.txt") != nullptr);
    ok &= Same("the pack after it: its loose file", !IndexFind("zztwo.txt").empty(), files.Find("zztwo.txt") != nullptr);
    const int count = *hdopt::HdVariable("HD.PackDirs.Count");
    const char* const* dirs = *reinterpret_cast<const char* const**>(hdopt::HdVariable("HD.PackDirs"));
    std::vector<std::string> left;
    for (int i = 1; i < count; ++i)
        if (std::string(dirs[i]).find("\\Packs\\") != std::string::npos) left.push_back(dirs[i]);  // not HD's own folders
    ok &= Same("the packs left in the list", left.size(), use.archives.size());
    for (size_t i = 0; i < left.size() && i < use.archives.size(); ++i)
        ok &= Same(left[i] + " (" + use.archives[i] + ")", SamePath(left[i], use.archives[i]), 1);
    std::printf("  %d campaign files, %d packs, %zu left\n", campaigns, count - 1, left.size());
    CHECK(ok);
}

TEST(HdRus_PackIni) {
    if (!Module("_HD3_.dll")) SKIP("_HD3_.dll not loaded");
    const std::vector<Row> rows = superrus::MenuRows(MenuLayout::Russian);
    if (hd::HdDir().find("game_sodru") == std::string::npos) SKIP("the stand copy game_sodru only");
    // The reference dump: HD's own instance, the ids right before the module's.
    constexpr int kFirstId = 2118, kLastId = 2174;
    const auto listed = RowsOf("HD", kFirstId, kLastId);
    CHECK_EQ(listed.size(), size_t(57));
    bool ok = CompareRows(rows, listed, {superrus::kCampaignSetCtor});
    ok &= Same("0x456ba0 hooked", *Image(superrus::kCampaignSetCtor), 0xe9);
    ok &= ComparePlates(Module("_HD3_.dll") + kPackIniPlacesRva, h3::ui::menu::PlacesOf(MenuLayout::Russian), "Pack.ini");
    CHECK(ok);
}
