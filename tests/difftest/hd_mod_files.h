#pragma once
// HD's folders on both sides of a screens' test of the HD stand (ENG addresses).
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/hd_stand.h"
#include "difftest/mod_files.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/res/loader.h"
#include "h3/res/overlay.h"

namespace hd {

// The mods' files for both sides: HD's loader hooks stay (hd_diff_resources.cpp) with a disk path that has nothing of
// its own, and ours gets the stand's folders in HD's order.
inline constexpr uint32_t kSetPath = 0x55a800, kPathString = 0x69e528;
inline const std::vector<uint32_t> kLoaderHooks = {0x55aa10, 0x55b22a, 0x55ca26, 0x619691};
struct ModFiles {
    explicit ModFiles(h3::res::ResourceContext& c) : ctx(c), saved(c) {
        const std::string root = hd::HdDir() + "\\_HD3_Data";
        nowhere = root + "\\Common\\no such folder\\";
        modfiles::AddFolders(overlay, root);
        std::memcpy(path, reinterpret_cast<void*>(uintptr_t(kPathString)), sizeof path);
        std::memset(reinterpret_cast<void*>(uintptr_t(kPathString + 4)), 0, 12);
        ref::CallFast<void>(kSetPath, nowhere.c_str());
        ref::SetRefMode(3);
        ctx.mode = 3, ctx.diskPrefix = nowhere, ctx.overlay = &overlay;
    }
    ~ModFiles() {
        ref::SetRefMode(saved.mode);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kPathString)), path, sizeof path);
        ctx = saved;
    }
    ModFiles(const ModFiles&) = delete;
    ModFiles& operator=(const ModFiles&) = delete;

    h3::res::ResourceContext& ctx;
    h3::res::ResourceContext saved;
    h3::res::FileOverlay overlay;
    std::string nowhere;
    uint8_t path[16];
};

// HD's "def.SpScrArt" (HD_SOD 0x01039830), which the stand's start-up does not reach. The builder also points
// artifact.def's vtable at HD's; the image's is put back.
inline void BuildSpellScrollArt() {
    constexpr uint32_t kArtRva = 0x116ac0, kBuildRva = 0x39830;
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    if (!m || *reinterpret_cast<uint32_t*>(m + kArtRva)) return;
    uistand::PrepareImageDecoders();
    uint8_t* artifacts = ref::CallFast<uint8_t*>(0x55c9c0, "artifact.def");
    uint32_t vtable = 0;
    if (artifacts) std::memcpy(&vtable, artifacts, 4);
    reinterpret_cast<void(__cdecl*)()>(m + kBuildRva)();
    if (artifacts) std::memcpy(artifacts, &vtable, 4);
}

}  // namespace hd
