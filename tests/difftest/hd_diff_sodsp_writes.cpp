// SoD_SP's writes into the exe that no other test looks at (re/patchmap/sodsp_direct_writes.csv), on the HD stand:
//   HdSodSp_RogueSound   0x67448c, the creature table's sound name of the Rogue: every row's name against ours;
//   HdSodSp_NoWindowsHelp 0x4f8758, a jump over appCommand's Help arm: the image's own code with the write in it.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <string>

#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "h3/mod/options.h"
#include "h3/ui/menubar.h"
#include "test.h"

namespace {

// The option set of SoD_SP loaded alone, for a scope.
struct SodSpOn {
    h3::mod::Options kept = h3::mod::Current();
    explicit SodSpOn(bool loaded) { h3::mod::Current().sodsp.loaded = loaded; }
    ~SodSpOn() { h3::mod::Current() = kept; }
};

// The same text from the mod and from ours.
void Same(int line, const std::string& theirs, const std::string& ours) {
    if (theirs != ours) test::Fail(__FILE__, line, "'" + theirs + "' vs '" + ours + "'");
}

int g_help = 0, g_foreground = 0;
BOOL WINAPI CountHelp(HWND, LPCSTR, UINT, ULONG_PTR) { return ++g_help, TRUE; }
BOOL WINAPI CountForeground(HWND) { return ++g_foreground, TRUE; }

struct HelpImports {
    bool ok = ref::HookImport("USER32.dll", "WinHelpA", reinterpret_cast<const void*>(&CountHelp)) &&
              ref::HookImport("USER32.dll", "SetForegroundWindow", reinterpret_cast<const void*>(&CountForeground));
    ~HelpImports() {
        const HMODULE user = GetModuleHandleA("user32.dll");
        for (const char* name : {"WinHelpA", "SetForegroundWindow"})
            ref::HookImport("USER32.dll", name, reinterpret_cast<const void*>(GetProcAddress(user, name)));
    }
};

}  // namespace

TEST(HdSodSp_RogueSound) {
    const uint8_t* dll = reinterpret_cast<const uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) SKIP("no SoD_SP.dll");
    constexpr uint32_t kRows = 0x6703b8, kRowSize = 0x74, kSoundName = 8, kWrite = 0x67448c;
    constexpr uint32_t kWrittenRva = 0x5b1f0;  // the string the installer 0x100050c0 puts there
    constexpr int kCreatures = 145;
    int changed = 0;
    for (int type = 0; type < kCreatures; ++type) {
        const uint32_t slot = kRows + uint32_t(type) * kRowSize + kSoundName;
        const std::string file = *reinterpret_cast<const char* const*>(uintptr_t(slot));
        const std::string mods = slot == kWrite ? reinterpret_cast<const char*>(dll + kWrittenRva) : file.c_str();
        {
            SodSpOn off(false);
            Same(__LINE__, file, h3::mod::CreatureSoundName(type, file));
        }
        {
            SodSpOn on(true);
            Same(__LINE__, mods, h3::mod::CreatureSoundName(type, file));
        }
        if (mods != file) std::printf("  creature %d: '%s' -> '%s'\n", type, file.c_str(), mods.c_str()), ++changed;
    }
    CHECK_EQ(changed, 1);
}

TEST(HdSodSp_NoWindowsHelp) {
    if (!GetModuleHandleA("SoD_SP.dll")) SKIP("no SoD_SP.dll");
    constexpr uint32_t kAppCommand = 0x4f86f0, kWrite = 0x4f8758, kHelp = 0x9c74, kFullScreen = 0x698808;
    HelpImports imports;
    CHECK(imports.ok);
    if (!imports.ok) return;
    uint32_t& fullScreen = *reinterpret_cast<uint32_t*>(uintptr_t(kFullScreen));
    const uint32_t kept = fullScreen;
    for (bool mods : {false, true})
        for (uint32_t full : {0u, 1u}) {
            fullScreen = full;
            g_help = g_foreground = 0;
            {
                hd::OriginalWith image(mods ? std::vector<uint32_t>{kWrite} : std::vector<uint32_t>{});
                if (mods) CHECK_EQ(image.Found(), 1);
                ref::CallFast<long>(ref::Addr{kAppCommand, 0}, uint32_t(0), uint32_t(WM_COMMAND), kHelp, uint32_t(0));
            }
            int help = 0, foreground = 0;
            SodSpOn on(mods);
            h3::ui::AppCommandHooks h;
            h.winHelp = [&](const char*, uint32_t, uint32_t) { ++help; };
            h.foregroundDesktop = [&] { ++foreground; };
            h3::ui::AppCommand(kHelp, int32_t(full), h);
            std::printf("  SoD_SP %d, full screen %u: help %d / %d, the desktop in front %d / %d\n", mods, full, g_help, help,
                        g_foreground, foreground);
            CHECK_EQ(help, g_help);
            CHECK_EQ(foreground, g_foreground);
            CHECK_EQ(g_help, mods ? 0 : 1);
        }
    fullScreen = kept;
}
