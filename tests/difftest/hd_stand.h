#pragma once
// The HD stand: the exe HD Mod regenerates (ENG HD, loaded at 0x400000 by ref::LoadReference) with HD Mod and its
// packs (SoD_SP, ...) loaded over it, as the game runs with HD — the reference for the HD/SoD_SP options of our mod.
// The HD modules come from a copy of the game folder outside Original\ (H3_HD_DIR: the folder with _HD3_.dll and
// _HD3_Data; never versioned or shipped). HD Mod is started the way the regenerated exe starts it (re/notes/hd_mod.md
// "The HD stand"): the exe imports _HD3_.dll, whose DllMain checks the bound imports, patches the exe's entry point to
// call HD's start-up (folders, settings, exe version) and hooks WinMain with the main start (HD_SOD.dll, the packs,
// all the patches). The stand binds the imports, puts its own stub under HD's WinMain hook, calls the start-up and
// WinMain; the game itself never runs.
//
// Safety: every MessageBox* entry of user32 is patched to log and return (no real dialogs); the network entries
// (ws2_32 connect, WinINet, urlmon) and ShellExecute fail, so nothing is downloaded or opened.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hd {

// The copy of the game folder with HD Mod (H3_HD_DIR); empty when not set.
std::string HdDir();

// Patches user32's MessageBox* and the network/shell entries (idempotent). Called before anything of HD is loaded.
void InstallSafetyHooks();

// The dialogs suppressed so far (caption: text).
const std::vector<std::string>& SuppressedDialogs();

// Loads HD Mod over the already loaded ENG HD image. false — error text in err.
bool LoadHd(const std::string& hdDir, std::string& err);

// The injections of the patcher dump that differ from the exe file in the image now: how many of the dump's addresses
// (re/patchmap/hd_sodsp_patches.csv) hold other bytes than the file's.
struct PatchCheck {
    int addresses = 0;  // distinct addresses checked
    int changed = 0;    // of them, changed in the image
};
PatchCheck CheckPatches(const std::string& patchCsv, const std::string& exePath);

// The patcher_x86 dump of the running process (patcher's own SaveDump), written to path; false if unavailable.
bool SavePatcherDump(const std::string& path);

// --- The patch modes: the image as the original or with HD's patches, chosen per injection ---
// An option is tested on the injections that implement it: the state is prepared with the image as the original (every
// injection of re/patchmap/hd_injections.csv undone: the file's bytes), then only the option's injections get HD's
// bytes back for the image's call. So a test needs only its own option ported, not every other injection on the way
// (HD's text fixes, its RNG, its newMap fixes...). Stay as HD made them: H3.LodTable's patches (they only move the
// LOD table the stand fills), the import address table (HD's API hooks: files, the registry), what HD changed in data
// without the patcher and the objects its code created at start-up (the resource cache: the DEF reference counts are
// not compared, nmtest::g_ignoreDefRefs).

// After LoadHd: the bytes of every injection of hd_injections.csv (address, size, subsystem) as the file has them and
// as HD left them, where they differ. Returns the number of injections recorded.
int SnapshotPatches(const std::string& injectionsCsv, const std::string& exePath);
// The original's bytes at every recorded injection (but H3.LodTable's), then HD's bytes at the injections whose
// address is in `keep`. Returns how many of `keep` were found among the recorded injections.
int UseOriginal(const std::vector<uint32_t>& keep = {});
// HD's bytes at every recorded injection (the state after LoadHd).
void UseHd();
// The recorded injections tied to an option (hd_injections.csv's option column, e.g. "SoD_SP.FixPrimaryOverflow").
std::vector<uint32_t> InjectionsOf(const std::string& option);

// Diagnostics: the recorded injections whose HD bytes start with a JMP or CALL rel32: {address, target}.
std::vector<std::pair<uint32_t, uint32_t>> InjectionJumps();

// Diagnostics: patcher_x86's patch objects, written to `path` as text: the loaded modules (name, base, size); per
// recorded injection address the last patch object (Patcher::GetLastPatchAt) with the blocks it points to, the objects
// it points to that start with a vtable inside patcher_x86.dll, and the code the address jumps to; then every PUSH
// imm32 of a patch object in the bridge memory ("bridge" lines: the object's address, id, owner and the code from the
// push on, which pushes or calls the hook's handler; tools/scripts/hd_hook_handlers.py reads them,
// re/notes/hd-plus-handlers.md "How the handlers were tied"). Returns the number of addresses that hold a patch
// object; -1 without patcher_x86.
int DumpPatchObjects(const std::string& path);
// Diagnostics: the ranges [begin, end) of the image's read-only sections (and the writable ones with `writable`) in
// [from, to) whose bytes differ from the file now (the import table left out; gaps under 8 bytes merged).
std::vector<std::pair<uint32_t, uint32_t>> ImageDiffs(const std::string& exePath, uint32_t from, uint32_t to,
                                                     bool writable = false);

// For a scope: the original with the given injections of HD (UseOriginal(keep)); HD's bytes back at the end.
class OriginalWith {
public:
    explicit OriginalWith(const std::vector<uint32_t>& keep = {}) : found_(UseOriginal(keep)) {}
    ~OriginalWith() { UseHd(); }
    OriginalWith(const OriginalWith&) = delete;
    OriginalWith& operator=(const OriginalWith&) = delete;
    int Found() const { return found_; }

private:
    int found_;
};

}  // namespace hd
