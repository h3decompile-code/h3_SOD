#include <algorithm>
#include <windows.h>

#include <cstdio>
#include <float.h>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/e2e_human.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_mod_files.h"
#include "difftest/hd_options.h"
#include "difftest/hd_sets.h"
#include "h3/mod/hdplus.h"
#include "difftest/hd_picture.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "difftest/ui_stand.h"
#include "h3/game/spells.h"
#include "h3/game/town_past.h"
#include "h3/res/exe_image.h"
#include "h3/ui/layout.h"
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
// (game::isMultiplayer) on both sides. One run per option state. set=hd, set=hdsodsp, set=sodsp: everything as shipped
// (hd_sets.h).
namespace hd {  // hd_diff_widgets.cpp
bool LoadTextColours();
std::shared_ptr<void> HookTextColourPixel();
}  // namespace hd
namespace {
constexpr int kSkipCode = 77;
// SoD_SP's rand at game::save on both sides (hdopt::SetSodSpSaveSeed): the event's noise is drawn alike.
constexpr uint32_t kSodSpSaveSeed = 0x1229ab;
constexpr uint32_t kHdPlusSeed = 0x50c7c0;  // HD+'s random numbers at the start of every test (HdPlus=1)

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
    std::fprintf(stderr, ", thread %lu", GetCurrentThreadId());  // (the tests run on the first)
    std::fprintf(stderr, "\n[hd]   stack:");
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    for (int i = 0; i < 24; ++i) std::fprintf(stderr, " %08x", sp[i]);
    std::fprintf(stderr, "\n[hd]   modules:");
    for (int i = 0; i < 400; ++i) {
        HMODULE at = nullptr;
        if (sp[i] < 0x700000 || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                    reinterpret_cast<LPCSTR>(uintptr_t(sp[i])), &at))
            continue;
        char path[MAX_PATH] = "?";
        GetModuleFileNameA(at, path, MAX_PATH);
        const char* base = std::strrchr(path, '\\');
        std::fprintf(stderr, " %s+%x", base ? base + 1 : path, unsigned(sp[i] - reinterpret_cast<uintptr_t>(at)));
        if (i > 60) break;
    }
    std::fprintf(stderr, "\n[hd]   returns into the image:");
    for (int i = 0, shown = 0; i < 4096 && shown < 24 && !IsBadReadPtr(sp + i, 4); ++i) {
        const uint32_t v = sp[i];  // a word just after a call rel32 (E8) is most likely a return address
        if (v > 0x401005 && v < 0x639000 && *reinterpret_cast<const uint8_t*>(uintptr_t(v - 5)) == 0xE8)
            std::fprintf(stderr, " %08x", v), ++shown;
    }
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
// H3_HD_OPTIONS (see the file comment); false: an unknown name.
std::vector<uint32_t> g_optionKeep;
std::string g_optionSpec;
h3::mod::Options g_optionOptions;  // ours as the option run set them
bool g_optionHdPlus = false;       // the items HdPlus or HdPlusBehind: HD+'s handlers of the battles are kept

bool StartTextColours() {
    static std::shared_ptr<void> pixel;
    if (!hd::LoadTextColours()) return false;
    pixel.reset();
    pixel = hd::HookTextColourPixel();
    return true;
}

bool ApplyOptionRun(const std::string& asked) {
    const std::string spec = hdopt::ExpandSets(asked);
    if (spec.empty()) return false;
    hd::LoadTextColours();  // (leaves HD's injections in force: before the run chooses its own)
    // Without SoD_SP its hooks leave the chains they share, and nothing of it is kept or installed.
    const bool sodsp = ("," + spec + ",").find(std::string(",") + hdopt::kSodSpItem + "=0,") == std::string::npos;
    uint8_t* bytes = hdopt::SodSpOption(0);
    if (!bytes) {
        std::printf("[hd] H3_HD_OPTIONS: SoD_SP.dll not loaded\n");
        return false;
    }
    for (int i = 0; i < hdopt::kSodSpOptionCount; ++i) bytes[i] = 0;
    bytes[hdopt::kDevelopment] = 0;
    bytes[hdopt::kOriginalRng] = sodsp;
    h3::mod::Options ours;
    ours.sodsp.loaded = sodsp;
    ours.sodsp.originalRng = sodsp;
    bool multiplayer = false;
    std::vector<uint32_t> keep;
    if (sodsp) keep = hdopt::LoadedInjections();
    static std::unique_ptr<hd::WithoutOwner> withoutSodSp;
    if (!sodsp) withoutSodSp = std::make_unique<hd::WithoutOwner>("SoD_SP");
    // HD's 32-bit drawing (HD_TC2.dll) leaves the chains it shares with the options' hooks: the tests' surfaces are the
    // game's 16-bit ones (0x4b4f00 with HighlightedText kept faulted in it on the first text).
    static const hd::WithoutOwner withoutTrueColour("HD.True32", {0x47be90, 0x4b4f00, 0x603380});
    size_t at = 0;
    while (at < spec.size()) {
        size_t end = spec.find(',', at);
        if (end == std::string::npos) end = spec.size();
        const std::string item = spec.substr(at, end - at);
        at = end + 1;
        const size_t eq = item.find('=');
        const std::string name = item.substr(0, eq);
        const bool on = eq != std::string::npos && item.substr(eq + 1) != "0";
        if (name == hdopt::kHiRezCombat) {  // the combat tests on a surface of the stand copy's size
            if (!on) continue;
            const std::vector<uint32_t>& hooks = hdopt::HiRezCombatInjections();
            keep.insert(keep.end(), hooks.begin(), hooks.end());
            const auto var = [](const char* v) {
                const int32_t* p = hdopt::HdVariable(v);
                return p ? *p : 0;
            };
            uistand::g_surface = {var("HD.Rez.X"), var("HD.Rez.Y"), var("HD.Battle.X"), var("HD.Battle.Y"), true};
            uistand::hdFolder = hd::HdDir() + "\\_HD3_Data\\Common";
            std::printf("[hd] the combat screen on %d x %d at %d, %d\n", uistand::g_surface.w, uistand::g_surface.h,
                        uistand::g_surface.battleX, uistand::g_surface.battleY);
            continue;
        }
        if (name == hdopt::kHiRezMap) {  // the logic tests with the adventure view of the stand copy's size
            if (!on) continue;
            const std::vector<uint32_t>& patches = hdopt::HiRezMapInjections();
            keep.insert(keep.end(), patches.begin(), patches.end());
            const int32_t *w = hdopt::HdVariable("HD.Rez.X"), *h = hdopt::HdVariable("HD.Rez.Y");
            const bool set = w && h && h3::ui::SetLayout(*w, *h);
            std::printf("[hd] the adventure view of %d x %d%s\n", w ? *w : 0, h ? *h : 0, set ? "" : ": NOT set");
            if (!set) return false;
            continue;
        }
        if (name == hdopt::kHdPlus) {
            if (!on) continue;
            g_optionHdPlus = true;
            ours.sodsp.hdPlus = sodsp;
            ours.hd.plus = true;
            keep.insert(keep.end(), hdopt::HdPlusInjections().begin(), hdopt::HdPlusInjections().end());
            continue;
        }
        if (name == hdopt::kSodSpItem) continue;  // (read above)
        if (name == hdopt::kHdPlusBehind) {
            if (!on) continue;
            g_optionHdPlus = true;
            ours.sodsp.hdPlus = sodsp;
            keep.insert(keep.end(), hdopt::HdPlusBehindInjections().begin(), hdopt::HdPlusBehindInjections().end());
            continue;
        }
        if (name == "findme1" || name == "findme2") {  // SoD_SP's hidden events, half shown or shown
            const bool made = on && hdopt::ShowHiddenEvents(name.back() - '0');
            if (made) advstand::g_eventPicture = &hdopt::EventPicture(), advstand::g_findMe = name.back() - '0';
            std::printf("[hd] SoD_SP's hidden events %s\n", made ? "shown" : "NOT shown");
            continue;
        }
        if (name == "modfiles") {  // the screens' stands with HD's folders (hd_mod_files.h)
            if (on) {
                keep.insert(keep.end(), hd::kLoaderHooks.begin(), hd::kLoaderHooks.end());
                ours.hd.commonFiles = true;
                modfiles::g_root = hd::HdDir() + "\\_HD3_Data";
                scrstand::Screens::made = [](h3::res::ResourceContext& ctx) {
                    auto files = std::make_shared<hd::ModFiles>(ctx);
                    if (h3::mod::Current().hd.spellScroll) hd::BuildSpellScrollArt();
                    return files;
                };
            }
            continue;
        }
        if (name == "mp") {
            multiplayer = on;
            continue;
        }
        bool known = false;
        for (const hdopt::HdOptionInfo& o : hdopt::PortedHdOptions())
            if (name == o.name) {
                known = true;
                ours.hd.*o.field = on;
                // HD.UI.AdvMgr.SkipMapMsgs (block B0 part 2): HD.TE's hooks stay in both states, its variable is set.
                const bool always = name == hdopt::kSkipMapMsgs;
                if (on || always) keep.insert(keep.end(), o.injections.begin(), o.injections.end());
                if (always)
                    if (int32_t* var = hdopt::HdVariable(hdopt::kSkipMapMsgs)) *var = on;
            }
        for (const hdopt::SodSpOptionInfo& o : hdopt::PortedSodSpOptions())
            if (name == o.name) {
                known = true;
                if (o.index != hdopt::kNoOptionByte) bytes[o.index] = on;
                ours.sodsp.*o.field = on;
                if (on || o.index != hdopt::kNoOptionByte)  // a DLL of its own: not loaded with the option off
                    keep.insert(keep.end(), o.injections.begin(), o.injections.end());
            }
        if (!known) {
            std::printf("[hd] H3_HD_OPTIONS: unknown option %s\n", name.c_str());
            return false;
        }
    }
    // The side panels stand beside the field when ours has HD's pictures (Ui::hd: the option HD.SoD.CommonFiles).
    if (uistand::g_surface.Large() && ours.hd.commonFiles) keep.insert(keep.end(), {0x46bec0u, 0x46ca00u});
    h3::mod::Current() = ours;
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kRemoteOn)) = 0;
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kNetProtocol)) = multiplayer ? 3 : 0;
    // Ours asks game::isMultiplayer as the image does: its g_remoteOn (the combat tests make every fourth battle a
    // network one) or the hot seat protocol.
    h3::mod::MultiplayerProbe() = &hdopt::ImageIsMultiplayer;
    // H3_HD_DROP=0x...,0x...: kept injections left out (bisecting a difference to one site).
    if (const char* drop = std::getenv("H3_HD_DROP"))
        for (const char* p = drop; *p;) {
            char* end = nullptr;
            const uint32_t a = uint32_t(std::strtoul(p, &end, 16));
            keep.erase(std::remove(keep.begin(), keep.end(), a), keep.end());
            p = *end ? end + 1 : end;
        }
    g_optionKeep = keep;
    g_optionSpec = spec;
    g_optionOptions = ours;
    if (ours.hd.plus || ours.hd.extTownMgr) {  // townManager::main's chain with SoD_SP's links and those of the options
        constexpr uint32_t kTownMain = 0x5d3640;
        static std::vector<std::unique_ptr<hd::WithoutOwner>> others;
        std::vector<const char*> out = {"HD.Plugin.ExchangeHeroesCastle", "wzx_HW"};
        if (!ours.hd.plus) out.push_back("HD+");
        if (!ours.hd.extTownMgr) out.insert(out.end(), {"HD.SoD", "HD.TE"});
        for (const char* owner : out)
            others.push_back(std::make_unique<hd::WithoutOwner>(owner, std::vector<uint32_t>{kTownMain}));
        keep.push_back(kTownMain);
    }
    if (ours.hd.plus || ours.hd.textEditBox) {  // textEntryWidget::main: HD.SoD's TextEditBox under wzx_HW's numeric pad
        constexpr uint32_t kTextMain = 0x5bb500;
        static std::unique_ptr<hd::WithoutOwner> other;
        if (ours.hd.plus != ours.hd.textEditBox)
            other = std::make_unique<hd::WithoutOwner>(ours.hd.plus ? "HD.SoD" : "wzx_HW", std::vector<uint32_t>{kTextMain});
        if (std::find(keep.begin(), keep.end(), kTextMain) == keep.end()) keep.push_back(kTextMain);
    }
    if (ours.hd.plus) {  // the kingdom overview's constructor: HD.SoD's window of a large screen under wzx_HW's Esc
        constexpr uint32_t kOverview = 0x51ff00;
        static std::unique_ptr<hd::WithoutOwner> other;
        if (!uistand::g_surface.hd) other = std::make_unique<hd::WithoutOwner>("HD.SoD", std::vector<uint32_t>{kOverview});
        if (std::find(keep.begin(), keep.end(), kOverview) == keep.end()) keep.push_back(kOverview);
    }
    // The artifact merchants' handler: SoD_SP's FixResourcesOverflow without HD's own sale (0x01035d50: it sells itself and
    // chooses the next artifact; ours is in the window, hd_sell_artifact.cpp, compared by HdWin_Merchant).
    constexpr uint32_t kSellArtifact = 0x5ee360;
    static std::unique_ptr<hd::WithoutOwner> merchant;
    if (!ours.hd.artMerchant && std::find(keep.begin(), keep.end(), kSellArtifact) != keep.end())
        merchant = std::make_unique<hd::WithoutOwner>("HD.SoD", std::vector<uint32_t>{kSellArtifact});
    uistand::g_layoutKeys = ours.hd.textEditBox;
    const int found = hd::UseOriginal(keep);
    if (found != int(keep.size()))
        std::printf("[hd] %d of the kept injections are not in the stand\n", int(keep.size()) - found);
    if (sodsp) {
        // Block B1 part 2: SoD_SP's ten combat speeds, its hint texts.
        std::printf("[hd] SoD_SP's combat speeds: %d of %d references\n", hdopt::InstallSodSpCombatSpeeds(),
                    hdopt::kSodSpSpeedSiteCount);
        hdopt::ShareSodSpHintTexts();
        std::printf("[hd] SoD_SP's building pictures: %d of 4\n", hdopt::InstallSodSpBuildingPictures());
        std::printf("[hd] SoD_SP's combat options link %s\n",
                    hdopt::InstallSodSpOptionsHandlerLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    }
    // SoD_SP's naked stubs are its own direct jumps (no injections) and not in force on the stand: written for the
    // options that use them (hdopt::InstallSodSpStubs). With HD.TE's hooks kept (HD+.AiRules) the four stubs of
    // FixCreaturesOverflow stay under them: both keep the whole counts.
    if (spec.find("FixTurretBug") != std::string::npos)
        std::printf("[hd] SoD_SP's FixTurretBug stubs written at %d of 3 sites\n",
                    hdopt::InstallSodSpStubs(hdopt::TurretStubs()));
    // With AiRules HD.TE's hooks lie over these four, as in the mods.
    if (spec.find("FixCreaturesOverflow") != std::string::npos && !ours.hd.aiRules)
        std::printf("[hd] SoD_SP's FixCreaturesOverflow stubs written at %d of 4 sites\n",
                    hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs()));
    if (!ours.hd.aiRules) hdopt::UnlinkOverflowStubs();
    if (g_optionHdPlus)
        std::printf("[hd] HD+'s battle seed %s\n", hdopt::InstallHdPlusBattleSeed() ? "installed" : "NOT installed");
    if (ours.sodsp.hdPlus)
        std::printf("[hd] SoD_SP's BerserkAI stubs written at %d of 2 sites\n", hdopt::InstallSodSpBerserkStubs());
    // playRecordedEvents' HiHook chain: HD.SoD's link alone (block A7).
    if (ours.hd.sodReplay)
        std::printf("[hd] HD.SoD's playRecordedEvents link %s\n",
                    hdopt::InstallHdSodReplayLink() ? "installed" : "NOT installed (site or HD_SOD.dll differ)");
    // castSpell's HiHook chain: SoD_SP's link alone; its rand seeded from the game generator on both sides.
    if (spec.find("AIMagicMirror") != std::string::npos) {
        h3::mod::SodSpRandFollowsGame() = true;
        std::printf("[hd] SoD_SP's castSpell link %s\n",
                    hdopt::InstallSodSpCastSpellLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    }
    // splitArmy's HiHook chain: SoD_SP's HeroFusion link alone (HD+'s rule is not modelled).
    if (spec.find("HeroFusion") != std::string::npos)
        std::printf("[hd] SoD_SP's splitArmy link %s\n",
                    hdopt::InstallSodSpSplitLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    if (spec.find("TurboAnimation") != std::string::npos)
        std::printf("[hd] SoD_SP's fizzle link %s\n",
                    hdopt::InstallSodSpFizzleLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    if (ours.hd.mapRules)
        std::printf("[hd] HD+'s link of advManager::main %s\n",
                    hdopt::InstallHdPlusMainLink() ? "installed" : "NOT installed (site or HD_SOD.dll differ)");
    if (ours.hd.mapRules)
        std::printf("[hd] HD+'s link of game::newMap %s\n",
                    hdopt::InstallHdPlusNewMapLink() ? "installed" : "NOT installed (site or HD_SOD.dll differ)");
    if (ours.hd.mapRules && !ours.hd.textFilesBugs)  // (with it the whole chain stays)
        std::printf("[hd] HD+'s link of GetSpreadsheet %s\n",
                    hdopt::InstallHdPlusSpreadsheetLink() ? "installed" : "NOT installed (site or HD_SOD.dll differ)");
    // getNewHeroId's reseed (Development): SoD_SP's GetTickCount and ours return one fixed seed.
    if (ours.sodsp.development)
        std::printf("[hd] SoD_SP's GetTickCount %s\n", hdopt::InstallSodSpTickCount() ? "fixed" : "NOT fixed");
    // game::save's HiHook chain: SoD_SP's link alone (A2: its event and the extended format; ours with SoD_SP loaded).
    if (sodsp) std::printf("[hd] SoD_SP's game::save link %s\n",
                hdopt::InstallSodSpSaveLink() ? "installed" : "NOT installed (site or SoD_SP.dll missing)");
    // H3.TextColor reads its names and hooks the letters' pixels at the game's start, which the stand never reaches.
    if (ours.hd.textColors) std::printf("[hd] H3.TextColor %s\n", StartTextColours() ? "started" : "NOT started");
    std::printf("[hd] option run %s: the original with %d injections of HD kept\n", spec.c_str(), found);
    return true;
}

// HD_SOD.dll's 0x010ca1e0(int, int) swaps the window manager's screen for its own while a window draws: the logic tests
// have no window manager, so it returns at once in an option run. The Hd* tests that need it run without this.
void SkipOffscreenSwap(bool skip) {
    constexpr uint32_t kOffscreenSwap = 0xca1e0;
    static const uint8_t kReturn[3] = {0xc2, 0x08, 0x00};  // ret 8
    static uint8_t was[3] = {};
    uint8_t* const at = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")) + kOffscreenSwap;
    if (!was[0]) std::memcpy(was, at, sizeof was);
    DWORD old = 0;
    VirtualProtect(at, sizeof was, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(at, skip ? kReturn : was, sizeof was);
    VirtualProtect(at, sizeof was, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof was);
}

// The option run's code state again (the kept injections, the stubs, the links) after a test that switched the
// injections itself (hd::UseOriginal / hd::OriginalWith in the Hd* tests): the later tests of the run see the run's
// state, not the HD mode or the plain original that test left.
void ReapplyOptionRun() {
    hd::UseOriginal(g_optionKeep);
    // Ours too: some Hd tests leave h3::mod::Current() at their own state (Options{}: SoD_SP not loaded).
    h3::mod::Current() = g_optionOptions;
    if (g_optionSpec.find("FixTurretBug") != std::string::npos) hdopt::InstallSodSpStubs(hdopt::TurretStubs());
    if (g_optionSpec.find("FixCreaturesOverflow") != std::string::npos && !g_optionOptions.hd.aiRules)
        hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs());
    if (g_optionOptions.sodsp.hdPlus) hdopt::InstallSodSpBerserkStubs();
    if (g_optionOptions.hd.textColors) StartTextColours();
    if (g_optionHdPlus) hdopt::InstallHdPlusBattleSeed();
    if (g_optionSpec.find("AIMagicMirror") != std::string::npos) hdopt::InstallSodSpCastSpellLink();
    if (g_optionSpec.find("HeroFusion") != std::string::npos) hdopt::InstallSodSpSplitLink();
    if (g_optionSpec.find("TurboAnimation") != std::string::npos) hdopt::InstallSodSpFizzleLink();
    if (g_optionOptions.hd.mapRules) hdopt::InstallHdPlusMainLink(), hdopt::InstallHdPlusNewMapLink();
    if (g_optionOptions.hd.mapRules && !g_optionOptions.hd.textFilesBugs) hdopt::InstallHdPlusSpreadsheetLink();
    if (!g_optionOptions.sodsp.loaded) return;
    hdopt::InstallSodSpSaveLink();
    hdopt::InstallSodSpOptionsHandlerLink();
}

// The x87 control and tag words (fnstenv masks the exceptions: the control word is loaded back).
std::pair<uint16_t, uint16_t> FpuState() {
    uint16_t env[14] = {};
    __asm { fnstenv env }
    __asm { fldcw env }
    return {env[0], env[4]};
}

// EMMS (all registers free) and the CRT's default x87 state.
void CleanFpu() {
    __asm { emms }
    _fpreset();
}

}  // namespace

int main(int argc, char** argv) {
    int code = 0;
    // --list [filter]: the names a filter selects; --stdin [filter]: the tests named on standard input, exact names
    // (tools/scripts/run_hd_pictures.py).
    const bool list = argc > 1 && std::strcmp(argv[1], "--list") == 0, fromStdin = argc > 1 && std::strcmp(argv[1], "--stdin") == 0;
    if (list) {
        test::List(argc > 2 ? argv[2] : "Hd");
        return 0;
    }
    if (ref::RunInReservedChild(code)) return code;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    h3::ui::ScreenLayout::cornerButton = true;  // the place of HD+'s button, as HD draws it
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
    // As the GOG runner (main.cpp): an unchecked index past a spell record's fields reads the image's live text
    // pointers (HD's heap, a different address every run - task HD-S4: the stand-ins made type_spellvalue's and the
    // quick battle's values differ), and the town tables' .data past their rows comes from the exe file.
    h3::game::SetSpellTextSource(&e2ehuman::ImageSpellText);
    static h3::res::ExeImage townPastExe;
    static std::unique_ptr<h3::game::ScopedTownPastTables> townPast;
    if (townPastExe.Open(exe))
        townPast = std::make_unique<h3::game::ScopedTownPastTables>(townPastExe, ref::ExeFor<h3::game::TownPastTables>());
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
    const int injections = hd::SnapshotPatches(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv", exe,
                                               std::string(H3_REPO_DIR) + "/re/patchmap/sodsp_direct_writes.csv");
    int directInForce = 0;
    const int directWrites = hd::DirectWriteCount(&directInForce);
    std::printf("[hd] injections recorded for the patch modes: %d; SoD_SP's direct writes: %d (%d in force)\n",
                injections, directWrites, directInForce);
    if (const char* d = std::getenv("H3_HD_DUMP"))
        if (*d) std::printf("[hd] patcher dump %s: %s\n", d, hd::SavePatcherDump(d) ? "written" : "unavailable");
    if (std::getenv("H3_HD_DROP") || std::getenv("H3_HD_ADD")) hd::UseHd();  // without or with those injections changed
    if (const char* spec = std::getenv("H3_HD_OPTIONS"))
        if (*spec) {
            if (!ApplyOptionRun(spec)) return 2;
            auto after = test::AfterTest();
            test::AfterTest() = [after](const char* name) {
                if (after) after(name);
                if (std::strncmp(name, "Hd", 2) == 0) ReapplyOptionRun();
            };
            auto first = test::BeforeTest();
            test::BeforeTest() = [first](const char* name) {
                if (first) first(name);
                SkipOffscreenSwap(std::strncmp(name, "Hd", 2) != 0);
            };
            // HD+'s own random numbers: one start for every test, and as many drawn on both sides at its end.
            if (g_optionHdPlus && hdopt::HdPlusRandState()) {
                combat_stand::TheSecondStream().seed = [](uint32_t seed) {
                    *hdopt::HdPlusRandState() = seed ^ kHdPlusSeed;
                    h3::mod::HdPlusStream().Seed(seed ^ kHdPlusSeed);
                };
                combat_stand::TheSecondStream().same = [] {
                    return *hdopt::HdPlusRandState() == h3::mod::HdPlusStream().State();
                };
                auto before = test::BeforeTest();
                test::BeforeTest() = [before](const char* name) {
                    if (before) before(name);
                    *hdopt::HdPlusRandState() = kHdPlusSeed;
                    h3::mod::HdPlusStream().Seed(kHdPlusSeed);
                };
                auto then = test::AfterTest();
                test::AfterTest() = [then](const char* name) {
                    const uint32_t theirs = *hdopt::HdPlusRandState(), mine = h3::mod::HdPlusStream().State();
                    std::printf("[hd] %s: HD+'s random numbers %s, %s\n", name,
                                theirs == kHdPlusSeed ? "not used" : "used", theirs == mine ? "alike" : "DIFFER");
                    if (theirs != mine && !test::Current().skipped)
                        test::Fail(__FILE__, __LINE__, "HD+'s random numbers: another count drawn");
                    if (then) then(name);
                };
            }
        }
    // SoD_SP's per-game state (task HD-S2): the run's start state, applied before every test on both sides (no locks
    // or markers an earlier test left); game::save's SoD_SP rand seeded alike on both sides. Another SoD_SP build (a
    // failed signature) refuses the run.
    if (hdopt::SodSpGameState::Module()) {
        std::string why;
        if (!hdopt::SodSpGameState::Check(&why)) {
            std::printf("[hd] %s: the run is refused\n", why.c_str());
            return 2;
        }
        hdopt::SodSpGameState::Start() = hdopt::SodSpGameState::Capture();
        hdopt::SodSpGameState::WriteFusion() =
            hdopt::SodSpGameState::Start().options[hdopt::SodSpGameState::kHeroFusion] != 0 &&
            std::getenv("H3_HD_OPTIONS") != nullptr;
        // The byte the run writes is the option's (the start-up capture read the table's, written from the ini's 0).
        if (hdopt::SodSpGameState::WriteFusion()) hdopt::SodSpGameState::Start().session.fusionTraits = 1;
        // HeroFusion's prison message as the image's SoD_SP has it (its language pack).
        if (!hdopt::TakeSodSpPrisonFusionText()) std::printf("[hd] SoD_SP's prison_fusion text not read\n");
        hdopt::SetSodSpSaveSeed(kSodSpSaveSeed);
        auto before = test::BeforeTest();
        test::BeforeTest() = [before](const char* name) {
            if (before) before(name);
            hdopt::BeginSodSpCase();
        };
        auto after = test::AfterTest();
        test::AfterTest() = [after](const char* name) {
            hdopt::RestoreFusionTraits();
            if (after) after(name);
        };
        std::printf("[hd] SoD_SP's game state: signatures checked, the start state applied before every test\n");
    }
    // The x87 state HD's start-up leaves (task HD-S4): an MMX copy without EMMS marks all eight registers in use, so the
    // image's next FLD overflows the stack and its FISTP stores the leftover bits (float patterns as the quick battle's
    // and type_spellvalue's values, different every run). Each test starts from a clean FPU, as on the GOG stand.
    {
        const auto [cw, tags] = FpuState();
        std::printf("[hd] x87 after HD's start-up: control %04x, tags %04x\n", cw, tags);
    }
    {
        auto before = test::BeforeTest();
        test::BeforeTest() = [before](const char* name) {
            if (before) before(name);
            CleanFpu();
        };
    }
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
    // H3_HD_IMAGE_SAVE=<path>: the patched image's code and data (0x401000..0x700000) as one raw file, read at the
    // address minus 0x401000 (block B2: the full bytes of HD's table patches, H3_HD_IMAGE_DIFFS prints only 32).
    if (const char* s = std::getenv("H3_HD_IMAGE_SAVE"))
        if (*s)
            if (FILE* f = std::fopen(s, "wb")) {
                for (uint32_t a = 0x401000; a < 0x700000; a += 0x1000) {
                    static uint8_t page[0x1000];
                    MEMORY_BASIC_INFORMATION mbi{};
                    const bool ok = VirtualQuery(reinterpret_cast<const void*>(uintptr_t(a)), &mbi, sizeof mbi) &&
                                    mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
                    if (ok)
                        std::memcpy(page, reinterpret_cast<const void*>(uintptr_t(a)), sizeof page);
                    else
                        std::memset(page, 0, sizeof page);
                    std::fwrite(page, 1, sizeof page, f);
                }
                std::fclose(f);
                std::printf("[hd] image saved to %s\n", s);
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
    const char* filter = fromStdin ? (argc > 2 ? argv[2] : "Hd") : argc > 1 ? argv[1] : "Hd";
    hdpicture::Asked() = std::strstr(filter, "HdPicture_") != nullptr;
    // H3_HD_IMAGE_AFTER=1: the code and constants once more after the tests: a hook HD or SoD_SP places later than its
    // start (in a new game, a battle, a town) shows as a range that lies in none of the ranges read before the tests.
    const char* laterEnv = std::getenv("H3_HD_IMAGE_AFTER");
    const bool later = laterEnv && *laterEnv == '1';
    const auto rangesBefore = later ? hd::ImageDiffs(exe, 0x401000, 0x700000) : decltype(hd::ImageDiffs(exe, 0, 0)){};
    const bool failed = (fromStdin ? test::RunFromStdin() : test::RunAll(filter)) != 0;
    if (later) {
        int added = 0;
        for (const auto& [b, e] : hd::ImageDiffs(exe, 0x401000, 0x700000)) {
            bool known = false;
            for (const auto& [kb, ke] : rangesBefore) known |= b < ke && kb < e;
            if (known) continue;
            ++added;
            std::printf("[hd] placed later: %08x..%08x", b, e);
            for (uint32_t x = b; x < e && x < b + 16; ++x)
                std::printf(" %02x", *reinterpret_cast<const uint8_t*>(uintptr_t(x)));
            std::printf("\n");
        }
        std::printf("[hd] %d ranges of the image changed after the start\n", added);
    }
    for (const auto& [option, n] : h3::mod::Changes())
        std::printf("[hd] the mod's %s changed %d results\n", option.c_str(), n);
    // HD's drawing threads (the 32-bit mode) may wait for ever in the DLLs' ends.
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), failed ? 1 : 0);
    return failed ? 1 : 0;
}
