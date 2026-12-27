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
// as HD left them, where they differ. Returns the number of injections recorded. With `directWritesCsv`
// (re/patchmap/sodsp_direct_writes.csv) also SoD_SP's own writes into the exe at load (constants, jumps to its naked
// stubs, movsx -> movzx; no patcher injections): every site of the list with the file's bytes, the bytes after LoadHd
// and SoD_SP's bytes from the list (task HD-S1). On the stand SoD_SP's installers do not take effect: they unprotect
// each site with PAGE_EXECUTE_WRITECOPY, which VirtualProtect refuses for the image the stand maps as private memory
// (the game's exe is a mapped image), so they skip the store; only the sites under other modules' injections differ.
int SnapshotPatches(const std::string& injectionsCsv, const std::string& exePath,
                    const std::string& directWritesCsv = std::string());
// The original's bytes at every recorded injection (but H3.LodTable's) and then at every direct write, then HD's bytes
// at the injections and SoD_SP's (as in the game, DirectWrite::sodsp) at the modelled direct writes whose address is
// in `keep`. Returns how many of `keep` were found.
int UseOriginal(const std::vector<uint32_t>& keep = {});
// HD's bytes at every recorded injection and the bytes after LoadHd at every direct write (the state after LoadHd).
void UseHd();
// The recorded injections tied to an option (hd_injections.csv's option column, e.g. "SoD_SP.FixPrimaryOverflow").
std::vector<uint32_t> InjectionsOf(const std::string& option);
// Every injection of HD.True32 in the exe (hd_diff_true32.cpp).
const std::vector<uint32_t>& True32Injections();
// The recorded direct writes of SoD_SP (the list's distinct sites; *inForce: how many hold other bytes than the
// file's after LoadHd), each with the file's bytes, the bytes after LoadHd, SoD_SP's bytes (empty: not modelled - a
// value computed at run time, or a jump to a naked stub: hdopt::InstallSodSpStubs writes those of the options) and its
// option (stub_options; "SoD_SP.loaded": unconditional).
int DirectWriteCount(int* inForce = nullptr);
struct DirectWrite {
    uint32_t address;
    std::vector<uint8_t> original, loaded, sodsp;
    std::string option;
};
std::vector<DirectWrite> DirectWrites();
// The direct writes of an option ("FixTurretBug", "BerserkAI", "FixCreaturesOverflow" or "SoD_SP.loaded"): a keep set.
std::vector<uint32_t> DirectWritesOf(const std::string& option);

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
// The modules hooking an address, the outermost link of the chain first.
std::vector<std::string> ChainOwners(uint32_t address);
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

// For a scope: the hooks and patches of one module (its name as the patcher's owner, "SoD_SP") taken out of the chains
// they share with other modules at one address, where OriginalWith can only keep the whole chain. Made while the image
// holds HD's bytes (before OriginalWith), and ended there too: the bytes both switches write are recorded again. only:
// just at these addresses (empty: at all of them).
class WithoutOwner {
public:
    explicit WithoutOwner(const char* owner, const std::vector<uint32_t>& only = {});
    ~WithoutOwner();
    WithoutOwner(const WithoutOwner&) = delete;
    WithoutOwner& operator=(const WithoutOwner&) = delete;
    int Undone() const { return int(undone_.size()); }

private:
    std::vector<std::pair<void*, int>> undone_;  // the patch and its number in the chain, as Patch::Undo gave it
};

}  // namespace hd
