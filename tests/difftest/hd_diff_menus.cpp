// Block C3: the menus, the scenario selection, the campaign's screens and the network windows at HD's sizes, on the HD
// stand (re/notes/hd_mod.md "Block C3"). Run on the stand copies of hd_diff_layout.cpp (game_c1_<size>).
//   HdMenu_Numbers     every number HD wrote into those windows' code against the same number of the exe on disk (the
//                      original's, held equal to ours by the GOG tests) plus the centre, or against ours' own constants.
//   HdMenu_Handlers    HD's handlers of the windows' constructors, blits, texts and updates run with trapped originals.
//   HdMenu_Scenario    the scenario selection: its place, its pictures and what it draws itself.
//   HdMenu_Screens     the loading screen, the campaign's texts and the defeat: the frame, the shadow, their order.
//   HdMenu_Briefing    the campaign briefing's constructor and its map's hit test.
//   HdMenu_Fixes       HD.Fix.Crit.ScenarioMgr.MapTime, HD.Fix.Crit.MapsOver5000, the arrows of HD.Fix.Cosmetic.
//   HdMenu_SodSpRow    SoD_SP's hook of the generated maps' button.
#include <windows.h>
#undef DialogBox

#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/layout.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/window.h"
#include "test.h"

namespace {

using h3::ui::ScreenLayout;
using h3::ui::menu::CampaignBrief;
using h3::ui::menu::LobbyWindow;
using calltrap::Call;
using calltrap::Conv;

constexpr uint32_t kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4;
constexpr uint32_t kUpdateScreen = 0x603190, kPcx8Draw = 0x44fa80, kFillRect = 0x44e190, kDarken = 0x44e2c0;
constexpr uint32_t kWindowManager = 0x6992d0;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
int32_t HdVar(const char* name) {
    uint8_t* m = HdSod();
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return *reinterpret_cast<Get>(m + kVarGetRva)(*reinterpret_cast<void**>(m + kVarStoreRva), name);
}
ScreenLayout StandLayout() { return ScreenLayout::Of(HdVar("HD.Rez.X"), HdVar("HD.Rez.Y")); }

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

int32_t I32(uint32_t at) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), 4);
    return v;
}
int U8(uint32_t at) { return *reinterpret_cast<const uint8_t*>(uintptr_t(at)); }
int I8(uint32_t at) { return int(int8_t(U8(at))); }

// The exe on disk, before HD's patches.
class DiskExe {
public:
    DiskExe() {
        FILE* f = std::fopen((hd::HdDir() + "\\_HD3_Data\\Heroes3.exe").c_str(), "rb");
        if (!f) return;
        std::fseek(f, 0, SEEK_END);
        data_.resize(size_t(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(data_.data(), 1, data_.size(), f) != data_.size()) data_.clear();
        std::fclose(f);
    }
    bool Ok() const { return data_.size() > 0x1000; }
    const uint8_t* At(uint32_t va) const {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(data_.data());
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(data_.data() + dos->e_lfanew);
        const auto* s = IMAGE_FIRST_SECTION(nt);
        const uint32_t rva = va - 0x400000;
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
            if (rva >= s[i].VirtualAddress && rva < s[i].VirtualAddress + s[i].SizeOfRawData)
                return data_.data() + s[i].PointerToRawData + (rva - s[i].VirtualAddress);
        return data_.data();
    }
    int32_t I32(uint32_t va) const {
        int32_t v;
        std::memcpy(&v, At(va), 4);
        return v;
    }

private:
    std::vector<uint8_t> data_;
};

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

// Runs a stdcall handler with `args` (the hook first).
uint32_t RunStd(uint32_t rva, const std::vector<uint32_t>& args) {
    const uint32_t fn = uint32_t(uintptr_t(HdSod() + rva));
    const uint32_t* a = args.data();
    const int n = int(args.size());
    uint32_t result = 0;
    __asm {
        push esi
        mov ecx, n
        mov esi, a
    next:
        dec ecx
        js done
        push dword ptr [esi + ecx * 4]
        jmp next
    done:
        call fn
        mov result, eax
        pop esi
    }
    return result;
}

// A window manager's host that shows nothing.
struct QuietHost : h3::ui::UiHost {
    uint32_t Time() override { return 0; }
};

#define HD_MENU_STAND()                                                                                    \
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");                                                           \
    if (!HdVar("HD.UI.HiRezCore")) SKIP("a stand copy with <UI.HiRezCore> = 1 only");                       \
    const ScreenLayout l = StandLayout()

}  // namespace

TEST(HdMenu_Numbers) {
    HD_MENU_STAND();
    const DiskExe disk;
    CHECK(disk.Ok());
    if (!disk.Ok()) return;
    bool ok = true;
    int rows = 0;
    // The original's number plus the centre.
    static const uint32_t kX[] = {0x50e293, 0x50e6ae, 0x50e70e, 0x51224e, 0x557b5c, 0x5758be, 0x575b7e,
                                  0x575e53, 0x5761f0, 0x576917, 0x577303};
    static const uint32_t kY[] = {0x50e29a, 0x50e69f, 0x50e704, 0x51221d, 0x5758b9, 0x575b79, 0x575e4e, 0x5761eb, 0x5772fe};
    for (uint32_t at : kX) ok &= Same(Hex(at) + " x", I32(at), disk.I32(at) + l.centerX), ++rows;
    for (uint32_t at : kY) ok &= Same(Hex(at) + " y", I32(at), disk.I32(at) + l.centerY), ++rows;
    // The screen's own size where the original has 800 and 600.
    static const uint32_t kW[] = {0x510d75, 0x511024, 0x5aef76, 0x5aefdb, 0x555073, 0x5550aa, 0x5773ee, 0x584e7e};
    static const uint32_t kH[] = {0x510d70, 0x51101f, 0x5aef71, 0x5aefd6, 0x5550c1, 0x557b63, 0x5768fd, 0x5773e9, 0x584e79};
    for (uint32_t at : kW) ok &= Same(Hex(at) + " the original's 800", disk.I32(at), 800) & Same(Hex(at) + " width", I32(at), l.w), ++rows;
    for (uint32_t at : kH) ok &= Same(Hex(at) + " the original's 600", disk.I32(at), 600) & Same(Hex(at) + " height", I32(at), l.h), ++rows;
    // The adventure screen's net messages: its map's update.
    for (uint32_t at : {0x406094u, 0x4061a8u}) ok &= Same(Hex(at) + " height", I32(at), disk.I32(at) + l.dy), ++rows;
    for (uint32_t at : {0x406099u, 0x4061adu}) ok &= Same(Hex(at) + " width", I32(at), disk.I32(at) + l.dx), ++rows;
    // Ours centres a network dialog in the canvas's coordinates: the same place on the surface.
    for (int size : {64, 128, 131, 256, 300, 321, 600}) {
        ok &= Same("a dialog's x, width " + std::to_string(size), (I32(0x5550aa) - size) / 2, l.centerX + l.CentredX(size));
        ok &= Same("a dialog's y, height " + std::to_string(size), (I32(0x5550c1) - size) / 2, l.centerY + l.CentredY(size));
    }
    // The menus' column shown again: height, width, y, x (the centre is added at the call, HdMenu_Handlers).
    using Column = h3::ui::menu::HdMenuColumn;
    struct Menu {
        const char* name;
        uint32_t h, w, y, x;
    };
    for (const Menu& m : {Menu{"main menu", 0x4fc185, 0x4fc18a, 0x4fc18f, 0x4fc191}, Menu{"game type", 0x4d5cee, 0x4d5cf3, 0x4d5cf8, 0x4d5cfa},
                          Menu{"campaign set", 0x45724e, 0x457253, 0x457258, 0x45725a}}) {
        const std::string n = m.name;
        ok &= Same(n + ": height", I32(m.h), Column::kH) & Same(n + ": width", I32(m.w), Column::kW);
        ok &= Same(n + ": y", I8(m.y), Column::kY) & Same(n + ": x", I32(m.x), Column::kX);
        rows += 4;
    }
    // The calls HD took over: no longer the original's target.
    static const uint32_t kCalls[] = {0x456bd2, 0x45725e, 0x45e655, 0x45f12c, 0x488c08, 0x488cfe, 0x488e3e, 0x488e5e, 0x4d5702,
                                      0x4d5cfe, 0x4d5d17, 0x4ed915, 0x4ed9a1, 0x4ed9d0, 0x4eda4b, 0x4edaa5, 0x4edacc, 0x4fb961,
                                      0x4fc195, 0x5102f9, 0x51190c, 0x5120c6, 0x579d16, 0x584e30, 0x584e66, 0x58e1f3};
    for (uint32_t at : kCalls) {
        ok &= Same(Hex(at) + " a call on disk", *disk.At(at), 0xe8) & Same(Hex(at) + " a call", U8(at), 0xe8);
        ok &= Same(Hex(at) + " hooked", I32(at + 1) != disk.I32(at + 1), 1);
        ++rows;
    }
    for (uint32_t at : {0x458da0u, 0x45b0c6u, 0x488af0u, 0x4ed9e0u, 0x4ee940u})
        ok &= Same(Hex(at) + " hooked (jmp)", U8(at), 0xe9), ++rows;
    ok &= Same("the defeat's pause", I32(0x4ee984), 0), ++rows;
    std::printf("  %dx%d: %d rows\n", l.w, l.h, rows);
    CHECK(ok);
}

TEST(HdMenu_Handlers) {
    HD_MENU_STAND();
    bool ok = true;
    struct Row {
        const char* name;
        uint32_t rva;
        int args, xAt;  // the original's arguments after `this`; where x and y are
    };
    static const Row kRows[] = {{"a menu's constructor", 0x13f50, 5, 0}, {"updateScreen", 0x14060, 4, 0},
                                {"fillRect", 0x13a50, 5, 0},             {"a sprite", 0x133d0, 14, 7},
                                {"a picture (progress)", 0x13230, 11, 5}, {"a bitmap (campaign text)", 0x13a90, 11, 5},
                                {"a dialog's constructor", 0x13b50, 5, 0}};
    int runs = 0;
    for (const Row& r : kRows)
        for (int c = 0; c < 12; ++c) {
            std::vector<uint32_t> in;
            for (int i = 0; i < r.args; ++i) in.push_back(uint32_t(7 + 13 * i + 5 * c));  // inside 800x600: no cut
            std::vector<uint32_t> got;
            uint32_t self = 0;
            uint8_t object[0x80] = {};
            {
                calltrap::Traps traps;
                void* original = traps.Thunk(r.args, Conv::Callee, [&](const Call& k) {
                    self = k.ecx;
                    for (int i = 0; i < r.args; ++i) got.push_back(k.A(i));
                    return 0u;
                });
                FakeHook hook(traps, original);
                std::vector<uint32_t> args = {uint32_t(uintptr_t(static_cast<void*>(hook))), uint32_t(uintptr_t(object))};
                args.insert(args.end(), in.begin(), in.end());
                RunStd(r.rva, args);
            }
            std::vector<uint32_t> want = in;
            want[size_t(r.xAt)] += uint32_t(l.centerX), want[size_t(r.xAt) + 1] += uint32_t(l.centerY);
            if (r.rva == 0x13f50) want[4] = uint32_t(h3::ui::kHdFrame | 4);  // HD's own bits of kHdMenu
            (void)self;
            ok &= Same(std::string(r.name) + ": arguments", int(got.size()), r.args);
            for (size_t i = 0; i < got.size() && i < want.size(); ++i)
                ok &= Same(std::string(r.name) + ": argument " + std::to_string(i), int32_t(got[i]), int32_t(want[i]));
            ++runs;
        }
    // The progress bar's picture is cut to the menus' 800x600 before the shift, as our canvas cuts it.
    for (const auto& [x, y, w, h] : {std::array{-20, -30, 400, 300}, {700, 500, 200, 200}, {-5, 0, 900, 700}}) {
        std::vector<int> got;
        calltrap::Traps traps;
        void* original = traps.Thunk(11, Conv::Callee, [&](const Call& k) {
            for (int i = 0; i < 7; ++i) got.push_back(k.I(i));
            return 0u;
        });
        FakeHook hook(traps, original);
        uint8_t object[0x80] = {};
        RunStd(0x13230, {uint32_t(uintptr_t(static_cast<void*>(hook))), uint32_t(uintptr_t(object)), 0, 0, uint32_t(w), uint32_t(h), 0,
                         uint32_t(x), uint32_t(y), 0, 0, 0, 0});
        const int left = std::max(x, 0), top = std::max(y, 0), right = std::min(x + w, 800), bottom = std::min(y + h, 600);
        ok &= got.size() == 7 && Same("cut: source x", got[0], left - x) & Same("cut: source y", got[1], top - y) &
                                     Same("cut: width", got[2], right - left) & Same("cut: height", got[3], bottom - top) &
                                     Same("cut: x", got[5], left + l.centerX) & Same("cut: y", got[6], top + l.centerY);
        ++runs;
    }
    std::printf("  %d calls\n", runs);
    CHECK(ok);
}

TEST(HdMenu_Scenario) {
    HD_MENU_STAND();
    const DiskExe disk;
    const LobbyWindow::Place p = LobbyWindow::HdPlace(), o;
    bool ok = disk.Ok();
    CHECK(ok);
    if (!ok) return;
    ok &= Same("HD.ScenarioDlg.X", HdVar("HD.ScenarioDlg.X"), l.centerX + p.x);
    ok &= Same("HD.ScenarioDlg.Y", HdVar("HD.ScenarioDlg.Y"), l.centerY + p.y);
    ok &= Same("height", I32(0x579d04), p.h) & Same("width", I32(0x579d09), p.w);
    ok &= Same("the background's height", I32(0x57a2cc), p.backH) & Same("its width", I32(0x57a2d1), p.backW);
    ok &= Same("its y", I8(0x57a2d6), p.backY) & Same("its x", I8(0x57a2d8), p.backX);
    ok &= Same("the background not drawn at once", U8(0x57a301), 0xeb);
    ok &= Same("the panel's picture", std::strcmp(reinterpret_cast<const char*>(uintptr_t(uint32_t(I32(0x57a374)))), "hd_gselp.pcx"), 0);
    ok &= Same("the panel's width", I32(0x57a380), p.panelW) & Same("its x", I32(0x57a387), p.panelX);
    ok &= Same("the panel drawn without its transparent colour", U8(0x57a3bb), 1);
    ok &= Same("the teams' hotspot: x", I32(0x57ac36), p.teamsX) & Same("its y", I32(0x57ac31), disk.I32(0x57ac31));
    ok &= Same("the teams' hotspot on disk", disk.I32(0x57ac36), o.teamsX);
    ok &= Same("the flags' ground: x", I32(0x585622), disk.I32(0x585622) + l.centerX + p.x);
    ok &= Same("the flags' ground: y", I32(0x58561d), disk.I32(0x58561d) + l.centerY + p.y);
    ok &= Same("the text \"reading the maps\" skipped", U8(0x581330), 0xeb);

    // What it draws straight on the screen: the original's place moved with the window.
    static const uint32_t kX[] = {0x57b353, 0x58d92d, 0x58d96f, 0x58d9a0, 0x58d9dd, 0x58d9fd, 0x58da2d, 0x58dab6,
                                  0x58dae1, 0x58dc6c, 0x58dcae, 0x58dce8, 0x58dd2d, 0x58de57, 0x58de8d, 0x58deb6,
                                  0x58deec, 0x58df1e, 0x58df59, 0x58dfc1, 0x58dfff, 0x58e0b2};
    static const uint32_t kY[] = {0x57ad2f, 0x57b2f1, 0x58188e, 0x58d90c, 0x58d965, 0x58dc60, 0x58dca4,
                                  0x58dccd, 0x58dd19, 0x58de4c, 0x58deab, 0x58df12, 0x58dff6};
    for (uint32_t at : kX) ok &= Same(Hex(at) + " x", I32(at), disk.I32(at) + l.centerX + p.x);
    for (uint32_t at : kY) ok &= Same(Hex(at) + " y", I32(at), disk.I32(at) + l.centerY + p.y);
    static const uint32_t kCalls[] = {0x58446b, 0x58453b, 0x584571, 0x5845c9, 0x5846d2, 0x584705, 0x58478c, 0x5847d8,
                                      0x584810, 0x584889, 0x58493a, 0x584a75, 0x584b14, 0x584b54, 0x584b94, 0x584c14,
                                      0x584c80, 0x584d3c, 0x584d72, 0x584db2, 0x58d875, 0x58b9f4};
    for (uint32_t at : kCalls) ok &= Same(Hex(at) + " hooked", U8(at) == 0xe8 && I32(at + 1) != disk.I32(at + 1), 1);

    struct Row {
        const char* name;
        uint32_t rva;
        int args, xAt;
    };
    static const Row kRows[] = {{"the constructor", 0x200f0, 5, 0}, {"a text", 0x202f0, 9, 2}, {"a sprite", 0x20360, 14, 7},
                                {"a picture", 0x13580, 8, 5}};
    for (const Row& r : kRows) {
        std::vector<uint32_t> in, got;
        for (int i = 0; i < r.args; ++i) in.push_back(uint32_t(11 + 17 * i));
        {
            calltrap::Traps traps;
            void* original = traps.Thunk(r.args, Conv::Callee, [&](const Call& k) {
                for (int i = 0; i < r.args; ++i) got.push_back(k.A(i));
                return 0u;
            });
            FakeHook hook(traps, original);
            uint8_t object[0x80] = {};
            std::vector<uint32_t> args = {uint32_t(uintptr_t(static_cast<void*>(hook))), uint32_t(uintptr_t(object))};
            args.insert(args.end(), in.begin(), in.end());
            RunStd(r.rva, args);
        }
        in[size_t(r.xAt)] += uint32_t(l.centerX + p.x), in[size_t(r.xAt) + 1] += uint32_t(l.centerY + p.y);
        if (r.rva == 0x200f0) in[4] = p.type;
        ok &= Same(std::string(r.name) + ": arguments", int(got.size()), r.args);
        for (size_t i = 0; i < got.size() && i < in.size(); ++i)
            ok &= Same(std::string(r.name) + ": argument " + std::to_string(i), int32_t(got[i]), int32_t(in[i]));
    }
    CHECK(ok);
}

TEST(HdMenu_Screens) {
    HD_MENU_STAND();
    bool ok = true;
    uint32_t& wm = *reinterpret_cast<uint32_t*>(uintptr_t(kWindowManager));
    alignas(4) uint8_t fakeWm[0x80] = {};
    // HD's picture round the menus; not loaded at 800x600: a stand-in there.
    uint32_t& frame = *reinterpret_cast<uint32_t*>(HdSod() + 0x1168bc);
    alignas(4) uint8_t fakeFrame[0x60] = {};
    const uint32_t savedFrame = frame;
    if (!frame) {
        std::memcpy(fakeFrame + 0x24, &l.w, 4), std::memcpy(fakeFrame + 0x28, &l.h, 4);
        frame = uint32_t(uintptr_t(fakeFrame));
    }
    const std::string whole = std::to_string(l.w) + " " + std::to_string(l.h);
    std::vector<std::array<int, 4>> shades;
    auto run = [&](uint32_t rva, bool hasThis) {
        std::vector<std::string> log;
        shades.clear();
        calltrap::Traps traps;
        traps.Log(kPcx8Draw, 8, Conv::Callee, &log, [&](const Call& c) {
            const bool full = c.I(0) == 0 && c.I(1) == 0 && c.I(5) == 0 && c.I(6) == 0 && c.ecx == frame &&
                              c.I(2) == int(*reinterpret_cast<int32_t*>(uintptr_t(frame + 0x24)));
            return std::string(full ? "frame" : "another picture");
        });
        traps.Log(kUpdateScreen, 4, Conv::Callee, &log, [](const Call& c) {
            return "update " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1)) + " " + std::to_string(c.I(2)) + " " + std::to_string(c.I(3));
        });
        traps.Log(kFillRect, 5, Conv::Callee, &log, [](const Call& c) {
            return "fill " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1)) + " " + std::to_string(c.I(2)) + " " +
                   std::to_string(c.I(3)) + " " + std::to_string(c.I(4) & 0xffff);
        });
        traps.Add(kDarken, 4, Conv::Callee, [&](const Call& c) {
            shades.push_back({c.I(0), c.I(1), c.I(2), c.I(3)});
            if (shades.size() == 1) log.push_back("shadow");
            return 0u;
        });
        void* original = traps.Thunk(0, Conv::Callee, [&](const Call&) {
            log.push_back("original");
            return 77u;
        });
        FakeHook hook(traps, original);
        const uint32_t saved = wm;
        wm = uint32_t(uintptr_t(fakeWm));
        std::vector<uint32_t> args = {uint32_t(uintptr_t(static_cast<void*>(hook)))};
        if (hasThis) args.push_back(uint32_t(uintptr_t(fakeWm)));
        RunStd(rva, args);
        wm = saved;
        std::string s;
        for (const std::string& e : log) s += (s.empty() ? "" : " | ") + e;
        return s;
    };
    const std::string update = "update 0 0 " + whole;
    struct Row {
        const char* name;
        uint32_t rva;
        bool hasThis;
        std::string want;  // the order ours keeps: ui/menu/progress_bar.cpp, app/campaign.cpp LostGame, map_text_play.cpp
    };
    for (const Row& r : {Row{"the loading screen", 0x13750, false, "original | frame | " + update},
                         Row{"the defeat", 0x137f0, false, "fill 0 0 " + whole + " 0 | frame | " + update + " | original"},
                         Row{"the campaign's text", 0x138b0, true, "frame | " + update + " | original | shadow"}}) {
        const std::string got = run(r.rva, r.hasThis);
        if (got != r.want) {
            std::printf("  %s: HD '%s', ours '%s'\n", r.name, got.c_str(), r.want.c_str());
            ok = false;
        }
    }
    frame = savedFrame;
    // The shadow (the last run's rectangles) drawn over a pattern: ours against HD's rectangles.
    ok &= Same("the shadow's rectangles", int(shades.size()), 4);
    ok &= Same("the campaign window: x", HdVar("HD.CampInfo.X"), l.GuildX()) & Same("y", HdVar("HD.CampInfo.Y"), l.GuildY());
    h3::ui::Bitmap16 theirs(l.w, l.h);
    std::vector<uint16_t> surface(size_t(l.w) * size_t(l.h));
    QuietHost host;
    h3::ui::Ui ui;
    ui.host = &host;
    h3::ui::WindowManager ours(ui);
    ui.wm = &ours;
    ours.Open(-1, l.w, l.h, l.w * 2, surface.data());
    for (int y = 0; y < l.h; ++y)
        for (int x = 0; x < l.w; ++x) *theirs.Map(x, y) = *ours.Full()->Map(x, y) = uint16_t(x * 7919 + y * 104729);
    for (const auto& s : shades) theirs.Darken(s[0], s[1], s[2], s[3]);
    ours.HdShadow(l.GuildX(), l.GuildY(), CampaignBrief::kHdWidth, CampaignBrief::kHdHeight);
    int differ = 0;
    for (int y = 0; y < l.h; ++y)
        for (int x = 0; x < l.w; ++x) differ += *theirs.Map(x, y) != *ours.Full()->Map(x, y);
    ok &= Same("the shadow's differing pixels", 0, differ);
    CHECK(ok);
}

TEST(HdMenu_Briefing) {
    HD_MENU_STAND();
    bool ok = true;
    // The window's list: the campaign's map (the head), a widget that is not the border, the border (100, 0x800), one
    // more of the same kind (HD changes the first only).
    alignas(4) uint8_t window[0x100] = {};
    alignas(4) uint8_t w[4][0x60] = {};
    const auto addr = [](void* p) { return uint32_t(uintptr_t(p)); };
    const auto put32 = [](uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); };
    const auto put16 = [](uint8_t* p, int v) { const int16_t s = int16_t(v); std::memcpy(p, &s, 2); };
    const auto get16 = [](const uint8_t* p) { int16_t s; std::memcpy(&s, p, 2); return int(s); };
    const auto get32 = [](const uint8_t* p) { int32_t s; std::memcpy(&s, p, 4); return s; };
    put32(window + 0x28, addr(w[0]));
    for (int i = 0; i < 4; ++i) {
        put32(w[i] + 0xc, i < 3 ? addr(w[i + 1]) : 0);
        put16(w[i] + 0x10, i == 1 ? 7 : 100), put16(w[i] + 0x14, 0x800);
        put16(w[i] + 0x18, 456), put16(w[i] + 0x1a, 6), put16(w[i] + 0x1c, 330), put16(w[i] + 0x1e, 585);
    }
    struct Made {
        int x, y, w, h, id, kind;
        std::string name;
    };
    std::vector<Made> made;
    std::string picture;
    std::function<void()> insideOwn;
    bool ownAtConstructor = false, ownAfter = true;
    int added = 0, listed = 0, originalArgs[2] = {-1, -1}, disposed = 0;
    {
        calltrap::Traps traps;
        std::vector<std::unique_ptr<uint8_t[]>> memory;
        void* dispose = traps.Thunk(0, Conv::Callee, [&](const Call&) { return uint32_t(++disposed); });
        void* pictureVtable[4] = {dispose, dispose, dispose, dispose};
        void* pictureObject[2] = {pictureVtable, nullptr};
        for (auto& e : w) put32(e + 0x30, addr(pictureObject));
        traps.Add(0x617492, 1, Conv::Cdecl, [&](const Call&) {
            memory.push_back(std::make_unique<uint8_t[]>(0x100));
            return addr(memory.back().get());
        });
        traps.Add(0x44ffa0, 7, Conv::Callee, [&](const Call& c) {
            made.push_back({c.I(0), c.I(1), c.I(2), c.I(3), c.I(4), c.I(6), reinterpret_cast<const char*>(uintptr_t(c.A(5)))});
            return c.ecx;
        });
        traps.Add(0x55aa10, 0, Conv::Callee, [&](const Call& c) {
            picture = reinterpret_cast<const char*>(uintptr_t(c.ecx));
            return addr(pictureObject);
        });
        traps.Add(0x5fe2d0, 3, Conv::Callee, [&](const Call&) { return uint32_t(++listed); });
        traps.Add(0x5ff270, 2, Conv::Callee, [&](const Call& c) { return uint32_t(added += c.I(1) == -1); });
        void* original = traps.Thunk(2, Conv::Callee, [&](const Call& c) {
            originalArgs[0] = c.I(0), originalArgs[1] = c.I(1);
            if (insideOwn) insideOwn();
            return addr(window);
        });
        FakeHook hook(traps, original);
        // The original constructor draws into HD's own bitmap: the window manager's (+0x40) is another one meanwhile.
        alignas(4) uint8_t wm[0x80] = {}, screen[0x60] = {};
        put32(screen + 0x24, uint32_t(l.w)), put32(screen + 0x28, uint32_t(l.h)), put32(screen + 0x2c, uint32_t(l.w * 2));
        put32(wm + 0x40, addr(screen));
        uint32_t& manager = *reinterpret_cast<uint32_t*>(uintptr_t(kWindowManager));
        const uint32_t saved = manager;
        manager = addr(wm);
        const auto own = [&] { return uint32_t(get32(wm + 0x40)) != addr(screen); };
        insideOwn = [&] { ownAtConstructor = own(); };
        RunStd(0x15820, {addr(static_cast<void*>(hook)), addr(window), 1, 0});
        insideOwn = nullptr;
        ownAfter = own();
        manager = saved;
    }
    ok &= Same("the constructor draws off the screen", ownAtConstructor, 1) & Same("the screen back after it", ownAfter, 0);
    ok &= Same("the original's arguments", originalArgs[0] * 2 + originalArgs[1], 2);
    ok &= Same("x", get32(window + 0x18), l.GuildX()) & Same("y", get32(window + 0x1c), l.GuildY());
    ok &= Same("width", get32(window + 0x20), CampaignBrief::kHdWidth) & Same("height", get32(window + 0x24), CampaignBrief::kHdHeight);
    ok &= Same("the type's look", get32(window + 0x10) & ~0x84, int(h3::ui::kHdShadow));
    ok &= Same("the map's width", get16(w[0] + 0x1c), CampaignBrief::kHdMapWidth);
    const CampaignBrief::HdBand& side = CampaignBrief::kHdSide;
    ok &= Same("the border's picture", picture == side.name, 1) & Same("the old one released", disposed, 1);
    ok &= Same("the border: x", get16(w[2] + 0x18), side.x) & Same("y", get16(w[2] + 0x1a), side.y);
    ok &= Same("the border: width", get16(w[2] + 0x1c), side.w) & Same("height", get16(w[2] + 0x1e), side.h);
    ok &= Same("the next one untouched", get16(w[3] + 0x1c), 330) & Same("another id untouched", get16(w[1] + 0x1c), 330);
    ok &= Same("new widgets", int(made.size()), int(std::size(CampaignBrief::kHdBands)));
    ok &= Same("in the window's list", listed, int(made.size())) & Same("added at the end", added, int(made.size()));
    for (size_t i = 0; i < made.size() && i < std::size(CampaignBrief::kHdBands); ++i) {
        const Made& m = made[i];
        const CampaignBrief::HdBand& b = CampaignBrief::kHdBands[i];
        ok &= Same(m.name + ": the picture", m.name == b.name, 1) & Same(m.name + ": x", m.x, b.x) & Same(m.name + ": y", m.y, b.y);
        ok &= Same(m.name + ": width", m.w, b.w) & Same(m.name + ": height", m.h, b.h);
        ok &= Same(m.name + ": id", m.id, 100) & Same(m.name + ": kind", m.kind, 0x800);
    }
    // The map's hit test: the z-buffer's cell under the mouse (window +0x4c; the message +0x10, +0x14).
    std::vector<uint16_t> z(800 * 600);
    for (size_t i = 0; i < z.size(); ++i) z[i] = uint16_t(i * 40503u >> 3);
    put32(window + 0x4c, addr(z.data()));
    int cells = 0;
    for (int y = 0; y < 600; y += 37)
        for (int x = 0; x < CampaignBrief::kHdWidth; x += 41) {
            alignas(4) uint8_t msg[0x20] = {};
            const int mx = l.GuildX() + x, my = l.GuildY() + y;
            put32(msg + 0x10, uint32_t(mx)), put32(msg + 0x14, uint32_t(my));
            uint32_t regs[9] = {};
            regs[3] = addr(window), regs[6] = addr(msg);
            RunStd(0x15ab0, {0, addr(regs)});
            const int64_t cell = CampaignBrief::ZCell(mx, my, l.GuildX(), l.GuildY());
            ok &= Same("the cell at " + std::to_string(x) + ", " + std::to_string(y), regs[0], z[size_t(cell)]);
            ++cells;
        }
    std::printf("  %d widgets, %d cells\n", int(made.size()), cells);
    CHECK(ok);
}

TEST(HdMenu_Fixes) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    bool ok = true;
    // The file's time in the map's information: the hook's jump against LobbyWindow::FileTimeShown, and the list.
    {
        alignas(4) static uint8_t window[0x1100];
        uint32_t& lobby = *reinterpret_cast<uint32_t*>(uintptr_t(0x69fc44));
        uint32_t& remote = *reinterpret_cast<uint32_t*>(uintptr_t(0x69779c));
        const uint32_t savedLobby = lobby, savedRemote = remote;
        lobby = uint32_t(uintptr_t(window));
        for (int bits = 0; bits < 8; ++bits) {
            const bool random = bits & 1, isRemote = bits & 2, rows = bits & 4;
            std::memset(window, 0, sizeof window);
            window[0x37f] = random;
            const uint32_t first = 0x10000, last = first + (rows ? 0xca4u : 0u);
            std::memcpy(window + 0x1054, &first, 4), std::memcpy(window + 0x1058, &last, 4);
            remote = isRemote;
            uint32_t regs[9] = {};
            RunStd(0x37e30, {0, uint32_t(uintptr_t(regs))});
            ok &= Same("the file's time, case " + std::to_string(bits), regs[8] == 0x584498,
                       LobbyWindow::FileTimeShown(true, false, false, false, random, isRemote, rows));
            ok &= Same("the jump, case " + std::to_string(bits), regs[8] == 0x584498 || regs[8] == 0x584540, 1);
        }
        for (int mode = 0; mode < 2; ++mode) {  // the folder's list, the generated maps' list (+0x1034, +0x1044)
            const uint32_t lists[2] = {0x1111, 0x2222};
            std::memcpy(window + 0x1034, &lists[0], 4), std::memcpy(window + 0x1044, &lists[1], 4);
            window[0x66] = uint8_t(mode);
            uint32_t regs[9] = {};
            RunStd(0x37df0, {0, uint32_t(uintptr_t(regs))});
            ok &= Same("the time's list, mode " + std::to_string(mode), regs[0], lists[mode]);
        }
        lobby = savedLobby, remote = savedRemote;
    }
    // The found files' array: 6000 records one after another, all kept.
    {
        constexpr int kFiles = 6000, kRecord = 0x118;
        uint32_t base = reinterpret_cast<uint32_t(__cdecl*)()>(HdSod() + 0x365d0)();
        ok &= Same("the array", base != 0, 1);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(base)), &base, 4);
        int wrong = 0;
        const uint32_t mark0 = 0xabc00000;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(base)), &mark0, 4);
        for (int i = 1; i < kFiles; ++i) {
            uint32_t regs[9] = {};
            RunStd(0x365f0, {0, uint32_t(uintptr_t(regs))});
            const uint32_t mark = mark0 + uint32_t(i);
            std::memcpy(reinterpret_cast<void*>(uintptr_t(regs[7])), &mark, 4);
        }
        uint32_t frame[8] = {}, regs[9] = {};
        regs[5] = uint32_t(uintptr_t(&frame[7]));
        RunStd(0x36640, {0, uint32_t(uintptr_t(regs))});
        base = frame[2];  // [ebp - 0x14]
        for (int i = 0; i < kFiles; ++i) wrong += I32(base + uint32_t(i) * kRecord) != int32_t(mark0 + uint32_t(i));
        ok &= Same("files lost", wrong, 0);
    }
    // The right arrows of the advanced options: Button(..., 1 pressed, 0 released), as the left ones have them.
    const DiskExe disk;
    for (uint32_t at : {0x57b521u, 0x57b5cbu, 0x57b675u}) {
        static const uint8_t kHd[4] = {0x6a, 1, 0x6a, 0}, kOriginal[4] = {0x6a, 0, 0x6a, 1};
        ok &= Same(Hex(at) + " HD's frames", std::memcmp(reinterpret_cast<const void*>(uintptr_t(at)), kHd, 4), 0);
        ok &= Same(Hex(at) + " the original's", std::memcmp(disk.At(at), kOriginal, 4), 0);
    }
    CHECK(ok);
}

TEST(HdMenu_SodSpRow) {
    uint8_t* sp = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!sp) SKIP("SoD_SP.dll not loaded");
    bool ok = true;
    for (int options = 0; options < 2; ++options)
        for (int row : {-1, 0, 5}) {
            alignas(4) uint8_t window[0x400] = {};
            window[0x37e] = uint8_t(options);
            std::memcpy(window + 0x374, &row, 4);
            std::string log;
            const auto current = [&] {
                int v;
                std::memcpy(&v, window + 0x374, 4);
                return std::to_string(v);
            };
            {
                calltrap::Traps traps;
                void* original = traps.Thunk(1, Conv::Callee, [&](const Call& c) {
                    log += "list " + std::to_string(c.I(0)) + " at " + current();
                    window[0x37e] = 0;
                    return 0u;
                });
                traps.Add(0x5857d0, 2, Conv::Callee, [&](const Call& c) {
                    log += " | select " + std::to_string(c.I(0)) + " " + std::to_string(c.I(1) & 0xff) + " at " + current();
                    return 0u;
                });
                FakeHook hook(traps, original);
                using Handler = uint32_t(__stdcall*)(void*, void*, uint32_t);
                reinterpret_cast<Handler>(sp + 0xf9e0)(hook, window, 1);
            }
            // LobbyWindow::ToggleGeneratedMapList (Diff_LobbyHdPlace runs it)
            std::string want = "list 1 at " + std::to_string(row);
            if (options) want += " | select " + std::to_string(row) + " 1 at -1";
            if (log != want) {
                std::printf("  options %d, row %d: SoD_SP '%s', ours '%s'\n", options, row, log.c_str(), want.c_str());
                ok = false;
            }
        }
    CHECK(ok);
}
