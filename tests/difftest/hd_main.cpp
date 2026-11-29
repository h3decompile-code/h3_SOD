#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "test.h"

// h3_hdstand [filter]: the HD options' diff tests against the exe HD Mod regenerates with HD Mod and its packs loaded
// (hd_stand.h). H3_HD_DIR: the copy of the game folder with HD Mod (never Original\); without it the run is skipped.
// H3_HD_DUMP=<path>: also writes patcher_x86's dump of the process there. H3_HD_HOOKS=<path>: the patch objects at
// every injection address (hd::DumpPatchObjects). The default filter is "Hd" (the stand's own tests).
//
// H3_HD_OPTIONS=<name>=<0|1>,...[,mp=<0|1>]: a run of the ordinary diff tests (they are linked in; give their filter)
// with SoD_SP's options set as listed (the others 0, OriginalRNG 1) on both sides, the image as the original but the
// listed options' injections and those of the mod's loaded fixes (hdopt::LoadedInjections), ours with SoD_SP loaded;
// HD's settings (HD.*) as listed: 1 keeps the setting's injections, 0 leaves them undone. mp=1: the hot seat
// (game::isMultiplayer) on both sides. One run per option state.
namespace {
constexpr int kSkipCode = 77;

// First-chance faults (not C++ throws or debugger notes) are printed with the faulting module, before HD's own
// unhandled-exception filter ends the process with an empty HD_CRASH_LOG.TXT.
LONG CALLBACK PrintFault(EXCEPTION_POINTERS* e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code == 0xE06D7363 || code == 0x406D1388 || code == DBG_PRINTEXCEPTION_C || code == 0x4001000A ||
        code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
        return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t eip = e->ContextRecord->Eip;
    HMODULE m = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(eip), &m))
        GetModuleFileNameA(m, name, MAX_PATH);
    else if (eip >= 0x400000 && eip < 0x700000)
        std::strcpy(name, "the game image");
    std::fprintf(stderr, "[hd] exception %08lx at %08x (%s +%x)", code, unsigned(eip), name,
                 unsigned(eip - reinterpret_cast<uintptr_t>(m)));
    if (code == EXCEPTION_ACCESS_VIOLATION)
        std::fprintf(stderr, ", %s %08x", e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
                     unsigned(e->ExceptionRecord->ExceptionInformation[1]));
    std::fprintf(stderr, "\n[hd]   stack:");
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    for (int i = 0; i < 24; ++i) std::fprintf(stderr, " %08x", sp[i]);
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
// H3_HD_OPTIONS (see the file comment); false: an unknown name.
bool ApplyOptionRun(const std::string& spec) {
    uint8_t* bytes = hdopt::SodSpOption(0);
    if (!bytes) {
        std::printf("[hd] H3_HD_OPTIONS: SoD_SP.dll not loaded\n");
        return false;
    }
    for (int i = 0; i < hdopt::kSodSpOptionCount; ++i) bytes[i] = 0;
    bytes[hdopt::kDevelopment] = 0;
    bytes[hdopt::kOriginalRng] = 1;
    h3::mod::Options ours;
    ours.sodsp.loaded = true;
    bool multiplayer = false;
    std::vector<uint32_t> keep = hdopt::LoadedInjections();
    size_t at = 0;
    while (at < spec.size()) {
        size_t end = spec.find(',', at);
        if (end == std::string::npos) end = spec.size();
        const std::string item = spec.substr(at, end - at);
        at = end + 1;
        const size_t eq = item.find('=');
        const std::string name = item.substr(0, eq);
        const bool on = eq != std::string::npos && item.substr(eq + 1) != "0";
        if (name == "mp") {
            multiplayer = on;
            continue;
        }
        bool known = false;
        for (const hdopt::HdOptionInfo& o : hdopt::PortedHdOptions())
            if (name == o.name) {
                known = true;
                ours.hd.*o.field = on;
                if (on) keep.insert(keep.end(), o.injections.begin(), o.injections.end());
            }
        for (const hdopt::SodSpOptionInfo& o : hdopt::PortedSodSpOptions())
            if (name == o.name) {
                known = true;
                bytes[o.index] = on;
                ours.sodsp.*o.field = on;
                keep.insert(keep.end(), o.injections.begin(), o.injections.end());
            }
        if (!known) {
            std::printf("[hd] H3_HD_OPTIONS: unknown option %s\n", name.c_str());
            return false;
        }
    }
    h3::mod::Current() = ours;
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kRemoteOn)) = 0;
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kNetProtocol)) = multiplayer ? 3 : 0;
    // Ours asks game::isMultiplayer as the image does: its g_remoteOn (the combat tests make every fourth battle a
    // network one) or the hot seat protocol.
    h3::mod::MultiplayerProbe() = &hdopt::ImageIsMultiplayer;
    const int found = hd::UseOriginal(keep);
    if (found != int(keep.size()))
        std::printf("[hd] %d of the kept injections are not in the stand\n", int(keep.size()) - found);
    // SoD_SP's naked stubs are its own direct jumps (no injections) and not in force on the stand: written for the
    // options that use them (hdopt::InstallSodSpStubs).
    if (spec.find("FixTurretBug") != std::string::npos)
        std::printf("[hd] SoD_SP's FixTurretBug stubs written at %d of 3 sites\n",
                    hdopt::InstallSodSpStubs(hdopt::TurretStubs()));
    if (spec.find("FixCreaturesOverflow") != std::string::npos)
        std::printf("[hd] SoD_SP's FixCreaturesOverflow stubs written at %d of 4 sites\n",
                    hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs()));
    // castSpell's HiHook chain: SoD_SP's link alone; its rand seeded from the game generator on both sides.
    if (spec.find("AIMagicMirror") != std::string::npos) {
        h3::mod::SodSpRandFollowsGame() = true;
        std::printf("[hd] SoD_SP's castSpell link %s\n",
                    hdopt::InstallSodSpCastSpellLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    }
    std::printf("[hd] option run %s: the original with %d injections of HD kept\n", spec.c_str(), found);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    int code = 0;
    if (ref::RunInReservedChild(code)) return code;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    hd::InstallSafetyHooks();  // before anything can show a dialog
    AddVectoredExceptionHandler(1, &PrintFault);
    const std::string dir = hd::HdDir();
    if (dir.empty()) {
        std::printf("[hd] H3_HD_DIR not set: HD stand skipped (SKIP)\n");
        return kSkipCode;
    }
    const std::string exe = dir + "\\_HD3_Data\\Heroes3.exe";
    std::string err;
    if (!ref::LoadReference(ref::Build::Eng, exe, err)) {
        std::printf("[hd] %s\n", err.c_str());
        return 2;
    }
    const std::string csv = std::string(H3_REPO_DIR) + "/re/patchmap/hd_sodsp_patches.csv";
    hd::PatchCheck before = hd::CheckPatches(csv, exe);
    std::printf("[hd] before HD: %d of %d dump addresses differ from the file\n", before.changed, before.addresses);
    if (!hd::LoadHd(dir, err)) {
        std::printf("[hd] %s\n", err.c_str());
        return 2;
    }
    // SoD_SP's H3.LodTable moved the 8 LOD objects: the patched static constructor of g_resourceLodSlots
    // (0x559390) holds their new address in its first MOV ECX (the original's 0x69d8a8).
    ref::SetRefLodArray(*reinterpret_cast<const uint32_t*>(uintptr_t(0x559396)));
    hd::PatchCheck after = hd::CheckPatches(csv, exe);
    std::printf("[hd] after HD: %d of %d dump addresses differ from the file\n", after.changed, after.addresses);
    const int injections = hd::SnapshotPatches(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv", exe);
    std::printf("[hd] injections recorded for the patch modes: %d\n", injections);
    if (const char* d = std::getenv("H3_HD_DUMP"))
        if (*d) std::printf("[hd] patcher dump %s: %s\n", d, hd::SavePatcherDump(d) ? "written" : "unavailable");
    if (const char* spec = std::getenv("H3_HD_OPTIONS"))
        if (*spec && !ApplyOptionRun(spec)) return 2;
    // H3_HD_IMAGE_DIFFS=1 (2: the data sections too): what still differs from the file in the image's code and constants after the patch mode
    // (HD's changes outside the patcher's injections).
    if (const char* d = std::getenv("H3_HD_IMAGE_DIFFS"))
        if (*d) {
            const auto diffs = hd::ImageDiffs(exe, 0x401000, 0x700000, *d == '2');
            std::printf("[hd] %d ranges of the image differ from the file:\n", int(diffs.size()));
            for (const auto& [b, e] : diffs) {
                std::printf("[hd]   %08x..%08x (%u)", b, e, e - b);
                for (uint32_t x = b; x < e && x < b + 32; ++x)
                    std::printf(" %02x", *reinterpret_cast<const uint8_t*>(uintptr_t(x)));
                std::printf("\n");
            }
        }
    // H3_HD_JUMPS=1: where each injection's JMP/CALL leads (the module and its offset): ties a patch to its handler.
    if (const char* j = std::getenv("H3_HD_JUMPS"))
        if (*j)
            for (const auto& [at, jumpTo] : hd::InjectionJumps()) {
                HMODULE m = nullptr;
                char name[MAX_PATH] = "?";
                auto moduleOf = [&](uint32_t x) {
                    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                              reinterpret_cast<LPCSTR>(uintptr_t(x)), &m) &&
                           reinterpret_cast<uintptr_t>(m) != 0x400000;
                };
                uint32_t to = jumpTo;
                if (!moduleOf(to)) {
                    // A patcher bridge: the first CALL/JMP rel32 or PUSH imm32 into a module within its first bytes.
                    MEMORY_BASIC_INFORMATION mbi{};
                    if (VirtualQuery(reinterpret_cast<const void*>(uintptr_t(to)), &mbi, sizeof mbi) &&
                        mbi.State == MEM_COMMIT)
                        for (uint32_t k = 0; k < 0x80; ++k) {
                            const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(to + k));
                            uint32_t v = 0;
                            std::memcpy(&v, c + 1, 4);
                            const uint32_t cand = (c[0] == 0xe8 || c[0] == 0xe9) ? to + k + 5 + v : c[0] == 0x68 ? v : 0;
                            if (cand && moduleOf(cand)) {
                                to = cand;
                                break;
                            }
                        }
                }
                if (moduleOf(to)) GetModuleFileNameA(m, name, MAX_PATH);
                const char* base = std::strrchr(name, 0x5c);
                std::printf("[hd] jump %08x -> %08x %s+%x\n", at, to, base ? base + 1 : name,
                            unsigned(to - uint32_t(uintptr_t(m))));
            }
    // H3_HD_HOOKS=<path>: patcher_x86's patch objects at every injection address (the handlers hooks store).
    if (const char* h = std::getenv("H3_HD_HOOKS"))
        if (*h) std::printf("[hd] patch objects %s: %d addresses\n", h, hd::DumpPatchObjects(h));
    const char* filter = argc > 1 ? argv[1] : "Hd";
    const bool failed = test::RunAll(filter);
    for (const auto& [option, n] : h3::mod::Changes())
        std::printf("[hd] the mod's %s changed %d results\n", option.c_str(), n);
    return failed ? 1 : 0;
}
