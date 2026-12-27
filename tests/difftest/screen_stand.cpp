#include "difftest/screen_stand.h"

#include "difftest/coverage.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_plus_watch.h"
#include "difftest/hero_stand.h"
#include "difftest/whole_compare.h"
#include "h3/map/game_memory.h"
#include "h3/mod/options.h"
#include "h3/play/human_turn.h"
#include "test.h"

using h3::ui::Message;
using h3::ui::screens::NormalDialogArgs;

namespace scrstand {

namespace {

// The whole-game flattening of a stand state the windows tests built by hand (no map, random fields) may read through
// a pointer of the image's game object that is not set up: such a case is not compared whole (counted).
template <class F>
bool SehGuarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

Screens* g_current = nullptr;

// earlySetup's data chain, steps 1..57 (fastcall() -> u8; #25 is void), as Diff_EarlySetupData runs it.
const ref::Addr kStep[58] = {
    {0, 0},
    {0x5b9460, 0x5b9540}, {0x5b9480, 0x5b9560}, {0x56c6b0, 0x56c3e0}, {0x5b94c0, 0x5b95a0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x5b94f0, 0x5b95d0}, {0x5b9540, 0x5b9620},
    {0x5b9610, 0x5b96f0}, {0x5b9640, 0x5b9720}, {0x5b9680, 0x5b9760}, {0x5b96b0, 0x5b9790}, {0x5b96e0, 0x5b97c0},
    {0x5b9730, 0x5b9810}, {0x5b9760, 0x5b9840}, {0x47a460, 0x47aae0}, {0x405cb0, 0x405cd0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x47abc0, 0x47b240}, {0x41b6b0, 0x41b5c0},
    {0x44ca20, 0x44d2d0}, {0x59e390, 0x59e520}, {0x4e6850, 0x4e6530}, {0x4e69d0, 0x4e66b0}, {0x4d74b0, 0x4d71c0},
    {0x4e6bc0, 0x4e68a0}, {0x5c18c0, 0x5c1ca0}, {0x577dd0, 0x577a70}, {0x577e00, 0x577aa0}, {0x577e30, 0x577ad0},
    {0x405d10, 0x405d30}, {0x462570, 0x462b20}, {0x5b9c20, 0x5b9d00}, {0x50ca00, 0x50c6d0}, {0x5b97c0, 0x5b98a0},
    {0x5b9850, 0x5b9930}, {0x5b98e0, 0x5b99c0}, {0x5b9970, 0x5b9a50}, {0x4d7410, 0x4d7120}, {0x5b99f0, 0x5b9ad0},
    {0x5b9a30, 0x5b9b10}, {0x5b9a60, 0x5b9b40}, {0x5b9a90, 0x5b9b70}, {0x5b9ac0, 0x5b9ba0}, {0x5b9b00, 0x5b9be0},
    {0x5b9b30, 0x5b9c10}, {0x5b9b70, 0x5b9c50}, {0x5b9bb0, 0x5b9c90}, {0x5b9bf0, 0x5b9cd0}, {0x5fff20, 0x600150},
    {0x5ba030, 0x5ba110}, {0x45de30, 0x45e3e0}};
constexpr int kObjectTypesStep = 25;
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180}, kArtCombosCtor = {0x44c630, 0x44cee0};
constexpr ref::Addr kHighScoreMgr = {0x69941c, 0x698444};
constexpr ref::Addr kGameData = {0x4eb810, 0x4eb4f0};  // fastcall initializeGameData()
const char* const kKeys[] = {
    "genrltxt.txt", "campbttn.txt", "seerhut.txt", "mineevnt.txt", "advevent.txt", "artevent.txt", "randsign.txt",
    "randtvrn.txt", "regions.txt", "CampHigh.txt", "terrname.txt", "objnames.txt", "restypes.txt", "minename.txt",
    "plcolors.txt", "priskill.txt", "skilllev.txt", "crbanks.txt", "crgen1.txt", "crgen4.txt", "crtraits.txt",
    "artraits.txt", "artslots.txt", "sptraits.txt", "hotraits.txt", "hctraits.txt", "ballist.txt", "movement.txt",
    "sstraits.txt", "building.txt", "vcdesc.txt", "lcdesc.txt", "turndur.txt", "xtrainfo.txt", "walls.txt", "Help.txt",
    "cranim.txt", "bldgneut.txt", "bldgspec.txt", "dwelling.txt", "townname.txt", "HeroSpec.txt", "HeroBios.txt",
    "CastInfo.txt", "TvrnInfo.txt", "HallInfo.txt", "TCommand.txt", "Overview.txt", "HeroScrn.txt", "CampDiag.txt",
    "Credits.txt", "TentColr.txt", "jktext.txt", "Arraytxt.txt", "CmpMusic.txt", "camptext.txt"};
std::vector<uint8_t> g_highScores(0x8d4, 0);

}  // namespace

PortData& LoadPortData(uistand::Stand& st) {
    static PortData d;
    static bool tried = false;
    if (tried) return d;
    tried = true;
    if (!d.exe.Open(ref::ExePath())) return d;
    using namespace h3::game;
    if (!LoadEarlySetupData(st.ctx, d.exe, ref::ExeFor<ExeLayout>(), d.db, false)) return d;
    if (!LoadTownConstants(d.exe, ref::ExeFor<TownExeData>(), d.db.buildingCosts, d.townConstants)) return d;
    if (!LoadHeroConstants(d.exe, ref::ExeFor<HeroExeData>(), d.heroConstants)) return d;
    if (!LoadHeroLevelConstants(d.exe, ref::ExeFor<HeroLevelExeData>(), d.levelConstants)) return d;
    if (!h3::combat::LoadCombatConstants(d.exe, ref::ExeFor<h3::combat::CombatExeData>(), d.combatConstants)) return d;
    if (!h3::combat::LoadAttackConstants(d.exe, ref::ExeFor<h3::combat::AttackExeData>(), d.attackConstants)) return d;
    if (!h3::combat::LoadBuildingMasks(d.exe, uint32_t(ref::Addr{h3::combat::kBuildingMasksEng, h3::combat::kBuildingMasksRus}),
                                       d.buildingMasks))
        return d;
    HeroTables& t = d.heroTables;
    t.heroes = &d.db.heroes;
    t.classes = &d.db.heroClasses;
    t.specialties = &d.db.heroSpecialties;
    t.specialtiesPast = &d.db.heroSpecialtiesPast;
    t.creatures = &d.db.creatures;
    t.artifacts = &d.db.artifacts;
    t.artifactSlots = &d.db.artifactSlots;
    t.spells = &d.db.spells;
    t.movement = &d.db.movement;
    t.constants = &d.heroConstants;
    // uitest14: the creature rows past the table and g_deathCreature past its entries, as the original reads them
    // (game::CreatureRowAt, town::DeathCreatureAt).
    {
        const CreatureWindowExeData cw = ref::ExeFor<CreatureWindowExeData>();
        if (LoadCreatureWindow(d.exe, cw, d.creatureWindow)) t.creatureWindow = &d.creatureWindow;
        if (LoadCreatureWindowBelow(d.exe, cw, d.creatureWindowBelow)) t.creatureWindowBelow = &d.creatureWindowBelow;
        t.exe = &d.exe;
        t.creatureTraits = cw.traits;
        t.deathCreature = cw.deathCreature;
        t.creatureStatic = cw.pointerSprites;  // uitest21: rows 555..603
        t.creatureAdvNames = cw.advNameTables;  // uitest22: row -596
        t.generator1Types = cw.generator1Types;  // ADV-F33: first-dwelling subtypes past the table
        t.heroClassTraits = cw.heroClassTraits;  // QR-F-2: hero classes 18..99
        t.difficultyRating = cw.difficultyRating;  // QR-F-10: setup difficulties 6..10, 13..127
    }
    d.ok = true;
    return d;
}

namespace {
PortData& LoadPort(uistand::Stand& st) {
    static PortData none;
    return st.Ok() ? LoadPortData(st) : none;
}

bool LoadImageData() {
    for (const char* k : kKeys) h3mtest::PurgeRefCache(k);
    ref::CallCdecl<void>(kArtMasksCtor);
    ref::CallCdecl<void>(kArtCombosCtor);
    std::fill(g_highScores.begin(), g_highScores.end(), uint8_t(0));
    const uint32_t mgr = uint32_t(uintptr_t(g_highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &mgr, 4);
    // H3_IMAGE_STEPS=<k> (diagnostics: an order-dependence bisect over what the stand leaves in the image): only steps
    // 1..k (58: and the game data) run, then the stand gives up (the test skips).
    const char* stepsEnv = std::getenv("H3_IMAGE_STEPS");
    const int lastStep = stepsEnv && *stepsEnv ? std::atoi(stepsEnv) : 99;
    for (int s = 1; s <= 57; ++s) {
        if (s > lastStep) return false;
        if (s == kObjectTypesStep)
            ref::CallFast<void>(kStep[s]);
        else if (ref::CallFast<uint8_t>(kStep[s]) == 0)
            return false;
    }
    if (lastStep < 58) return false;
    ref::CallFast<void>(kGameData);
    return lastStep == 99;
}

void __fastcall RecNormalDialog(const char* text, int type, int x, int y, int res1, int extra1, int res2, int extra2,
                                int special, int timeout, int res3, int extra3) {
    Screens* s = g_current;
    if (!s) return;
    NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = type;
    a.x = x;
    a.y = y;
    a.res1 = res1;
    a.extra1 = extra1;
    a.res2 = res2;
    a.extra2 = extra2;
    a.special = special;
    a.timeout = timeout;
    a.res3 = res3;
    a.extra3 = extra3;
    s->refDialogs.push_back(a);
    if (s->refEffects) s->refEffects->push_back("dialog " + std::to_string(s->st.refBlits.size()));
    int ret = -1;
    if (!s->refAnswers.empty()) {
        ret = s->refAnswers.front();
        s->refAnswers.pop_front();
    }
    std::memcpy(s->st.refWm + 0x38, &ret, 4);
}

std::string Fmt(const char* f, int a, int b = 0, int c = 0, int d = 0, int e = 0, int g6 = 0) {
    char buf[128];
    std::snprintf(buf, sizeof buf, f, a, b, c, d, e, g6);
    return buf;
}
int32_t HeroIdAt(const uint8_t* hero) {
    int32_t id;
    std::memcpy(&id, hero + 0x1a, 4);
    return id;
}
void Record(const std::string& c) {
    if (g_current) g_current->refCalls.push_back(c);
}
void __fastcall RecViewArmy(void*, void*, void*, int slot, const uint8_t* hero, void*, int x, int y, int showDismiss,
                            int quick) {
    Record(Fmt("viewArmy %d %d %d %d %d %d", hero ? HeroIdAt(hero) : -1, slot, x, y, showDismiss & 0xff, quick & 0xff));
}
void __fastcall RecMorale(void*, void*, const uint8_t* hero, int type) { Record(Fmt("morale %d %d", HeroIdAt(hero), type)); }
void __fastcall RecLuck(void*, void*, const uint8_t* hero, int type) { Record(Fmt("luck %d %d", HeroIdAt(hero), type)); }
void __fastcall RecQuestLog(int player) { Record(Fmt("questlog %d", player)); }
void __fastcall RecVideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) {
    Record(Fmt("videoOpen %d %d %d %d %d", id, x, y, w, h) + Fmt(" %d %d %d", a6, a7 & 0xff, a8 & 0xff));
}
void __fastcall RecVideoClose() { Record("videoClose"); }
// videoPlay(id, x, y, w, h) GOG 0x5972d0 (the spellbook's page turns): recorded as TestHost::VideoPlay.
int __fastcall RecVideoPlay(int id, int x, int y, int, int) {
    Record(Fmt("video %d %d %d", id, x, y));
    return 0;
}
void __fastcall RecVideoPause() { Record("videoPause"); }
void __fastcall RecVideoResume() { Record("videoResume"); }
// The army the hero screen would show (HD's invited heroes: one creature).
std::string ShownArmy(const void* types, const void* counts) {
    if (!h3::mod::Current().hd.inviteHero) return "";
    std::string out;
    for (const void* from : {types, counts})
        for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
            int32_t v;
            std::memcpy(&v, static_cast<const uint8_t*>(from) + 4 * k, 4);
            out += " " + std::to_string(v);
        }
    return out;
}
int __fastcall RecHeroView(int hero, int noDismiss, int alreadyFaded, int quick) {
    constexpr size_t kArmy = 0x91;  // hero::army: seven types, seven counts
    const uint8_t* h = Screens::Current()->RefHero(hero);
    Record(Fmt("heroView %d %d %d %d", hero, noDismiss, alreadyFaded, quick & 0xff) + ShownArmy(h + kArmy, h + kArmy + 28));
    return 0;
}
// TThievesGuildWindow(numGuilds): the object gets a vtable of no-ops whose doModal (slot 6) records the call.
void __fastcall NoOp4(void*, void*, int) {}
void __fastcall ThievesDoModal(void*, void*, int) { Record("thieves -1"); }
struct FakeVtable {
    const void* slots[32];
    FakeVtable() {
        for (const void*& s : slots) s = reinterpret_cast<const void*>(&NoOp4);
        slots[6] = reinterpret_cast<const void*>(&ThievesDoModal);
    }
};
FakeVtable g_thievesVtable;
void* __fastcall FakeThievesCtor(void* self, void*, int) {
    const uint32_t vt = uint32_t(uintptr_t(g_thievesVtable.slots));
    std::memcpy(self, &vt, 4);
    return self;
}
constexpr uistand::GogAddr kVideoPlay = 0x5972d0, kVideoOpen = 0x597570, kVideoClose = 0x5975f0, kVideoPause = 0x5977a0, kVideoResume = 0x597850;
constexpr uistand::GogAddr kHeroView = 0x4e1800, kThievesCtor = 0x5c8190;
// TViewArmyWindow(creature, x, y, buttons) 0x5f4210: the object keeps a marker and the arguments; its doModal
// 0x5f47f0 records the view and its quickView (folded into TQuickTownWindow::quickWindowWait 0x530d30) the quick one.
constexpr uistand::GogAddr kViewCreatureCtor = 0x5f4210, kViewCreatureDtor = 0x5f45e0, kViewCreatureModal = 0x5f47f0;
constexpr uint32_t kViewCreatureMarker = 0x56415744;
void* __fastcall RecViewCreatureCtor(uint32_t* self, void*, int type, int x, int y, int buttons) {
    // The object as far as heroWindow::centerWindow 0x5ff240 reads it (the Hill Fort, the altar and the skeleton
    // transformer centre the window): no saved background, the window's size at +0x20 / +0x24.
    std::memset(self, 0, 0xb8);
    self[8] = 298, self[9] = 311;
    self[0] = kViewCreatureMarker;
    self[1] = uint32_t(type), self[2] = uint32_t(x), self[3] = uint32_t(y), self[4] = uint32_t(buttons & 0xff);
    return self;
}
void __fastcall RecViewCreatureDtor(void*, void*) {}
void RecordViewCreature(const uint32_t* self, int quick) {
    Record(Fmt("viewCreature %d %d %d %d %d", int(self[1]), int(self[2]), int(self[3]), int(self[4]), quick));
}
void __fastcall RecViewCreatureModal(const uint32_t* self, void*) { RecordViewCreature(self, 0); }
constexpr uistand::GogAddr kOperatorNew = 0x616ed2;  // push 1; push size; call _nh_malloc; ...
uint32_t g_nhMalloc = 0, g_fillFrom = 0, g_fillTo = 0;
// H3_NEW_GUARD=<size> (diagnostics): every block of exactly that size the image's operator new returns ends right
// before a page without access (a block that ends where the heap's committed memory ends): a read past it faults at
// once. Such blocks are freed by the image's free(), patched while any is alive.
std::vector<std::pair<uint8_t*, uint8_t*>> g_guarded;  // the block, its allocation
uint8_t g_guardFreeBytes[5], g_guardFreeJump[5];
uint8_t* g_guardFreeEntry = nullptr;
void __cdecl GuardedFree(void* p) {
    for (size_t i = 0; i < g_guarded.size(); ++i)
        if (g_guarded[i].first == p) {
            VirtualFree(g_guarded[i].second, 0, MEM_RELEASE);
            g_guarded.erase(g_guarded.begin() + std::ptrdiff_t(i));
            return;
        }
    std::memcpy(g_guardFreeEntry, g_guardFreeBytes, 5);
    ref::CallCdecl<void>(uint32_t(uintptr_t(g_guardFreeEntry)), p);
    std::memcpy(g_guardFreeEntry, g_guardFreeJump, 5);
}
void* GuardedNew(unsigned size) {
    if (!g_guardFreeEntry) {
        static const ref::Addr kFreeFn = {0x619bb0, 0x6195e0};  // cdecl free(p)
        g_guardFreeEntry = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(kFreeFn)));
        std::memcpy(g_guardFreeBytes, g_guardFreeEntry, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&GuardedFree) - (uintptr_t(g_guardFreeEntry) + 5));
        g_guardFreeJump[0] = 0xE9;
        std::memcpy(g_guardFreeJump + 1, &rel, 4);
        std::memcpy(g_guardFreeEntry, g_guardFreeJump, 5);
    }
    const size_t pages = (size + 0xfff) / 0x1000 + 1;
    auto* a = static_cast<uint8_t*>(VirtualAlloc(nullptr, pages * 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!a) return nullptr;
    DWORD old;
    VirtualProtect(a + (pages - 1) * 0x1000, 0x1000, PAGE_NOACCESS, &old);
    uint8_t* p = a + (pages - 1) * 0x1000 - size;
    g_guarded.emplace_back(p, a);
    return p;
}
void* __cdecl FillingNew(unsigned size) {
    // "+<n>": every block of n bytes or more.
    if (static const char* guard = std::getenv("H3_NEW_GUARD");
        guard && (guard[0] == '+' ? size >= unsigned(std::atoi(guard + 1)) : size == unsigned(std::atoi(guard))))
        return GuardedNew(size);
    void* p = ref::CallCdecl<void*>(g_nhMalloc, size, 1);
    const uint32_t from = uint32_t(uintptr_t(_ReturnAddress()));
    if (p && from >= g_fillFrom && from < g_fillTo) {
        std::memset(p, 0xff, size);
    } else if (static const char* fill = std::getenv("H3_NEW_FILL"); p && fill) {
        // H3_NEW_FILL=<byte> (diagnostics): every other block the image's operator new returns starts with that byte
        // - the old bytes a long one-process run leaves in the image's heap, made deterministic.
        std::memset(p, int(std::strtol(fill, nullptr, 0) & 0xff), size);
    }
    return p;
}
constexpr uistand::GogAddr kQuickTownVtable = 0x6406f4;  // TQuickTownWindow
// TQuickTownWindow(town, viewLevel) 0x530120: the town is noted, then the constructor runs: its first five bytes are here,
// or HD's hook on it when that one is kept.
constexpr uistand::GogAddr kQuickTownCtor = 0x530120;
const uint8_t* g_quickTown = nullptr;
uint32_t g_quickTownRest = 0, g_quickTownHook = 0;
__declspec(naked) void NoteQuickTown() {
    __asm {
        mov eax, [esp + 4]
        mov g_quickTown, eax
        cmp g_quickTownHook, 0
        jne hooked
        push ebp
        mov ebp, esp
        push -1
        jmp g_quickTownRest
    hooked:
        jmp g_quickTownHook
    }
}
void __fastcall RecQuickWait(const uint32_t* window) {
    if (window && window[0] == kViewCreatureMarker)
        RecordViewCreature(window, 1);
    else if (window && window[0] == kQuickTownVtable)
        Record(Fmt("quickTown %d", g_current ? g_current->RefTownIndexOf(g_quickTown) : -1));
    else
        Record("quickHero");
}
// The army's owner: a hero's army (+0x91), or a town's garrison (+0xe0): -(100 + the town's index); any other army
// (the garrison windows' top army): -98 (ScreenHost's town -2).
int ArmyOwnerId(const uint8_t* group) {
    if (Screens* s = g_current) {
        const int i = s->RefTownIndexOf(group - 0xe0);
        if (i >= 0) return -(100 + i);
        const int id = HeroIdAt(group - 0x91);
        if (id < 0 || id >= h3::game::kHeroCount || s->RefHero(id) + 0x91 != group) return -98;
        return id;
    }
    return HeroIdAt(group - 0x91);
}
void __fastcall RecSplit(const uint8_t* group, void*, int src, const uint8_t* destGroup, int dest, int a, int b) {
    Record(Fmt("split %d %d %d %d %d %d", ArmyOwnerId(group), src, ArmyOwnerId(destGroup), dest, a & 0xff, b & 0xff));
}
void __fastcall RecDisableButtons(void*) { Record("disableButtons"); }
int __fastcall RecBuyBuild(void* self, void*, int building, int infoOnly, int quickView) {
    Record(Fmt("buyBuild %d %d %d", building, infoOnly != 0, quickView != 0));
    const int ret = (infoOnly & 0xff) || (quickView & 0xff) ? 0 : g_buyBuildReturn;
    if (ret && g_buyBuildSetsObj && self) Put32(static_cast<uint8_t*>(self) + 0x1b8, uint32_t(building));
    return ret;
}
constexpr uistand::GogAddr kBuyBuild = 0x5d5f30;
void __fastcall RecEnableButtons(void*) { Record("enableButtons"); }
constexpr uistand::GogAddr kDisableButtons = 0x41a2e0, kEnableButtons = 0x41a3a0, kReseed = 0x40ec80, kKbChangeMenu = 0x4f8180;
int __fastcall RecTerrain(void*) { return g_current ? g_current->host.magicTerrain : -1; }
constexpr uistand::GogAddr kSpecialTerrain = 0x4e4fa0;
// TSpellbookWindow's statics and g_config's "Animate SpellBook".
constexpr uistand::GogAddr kSpellbookLastPage = 0x684b40, kSpellbookLastContext = 0x684b44, kSpellbookLastSchool = 0x6a34f4,
                   kSpellbookHover = 0x684b4c, kSpellbookHero = 0x684b48, kAnimateSpellBook = 0x698788;
constexpr uistand::GogAddr kViewArmy = 0x4c6c50, kShowMorale = 0x4f32a0, kShowLuck = 0x4f3540, kQuestLog = 0x52e430,
                   kQuickWait = 0x530d30, kSplitArmy = 0x449e90;

int g_calls = 0, g_limit = 0;
uint32_t g_refDialogHandler = 0;  // 0: the image's heroWindow handler (its address is known once the exe is loaded)
h3::ui::DialogHandler g_myDialogHandler = h3::ui::Window::Handler;
int __fastcall RefHandler(uistand::RefMessage* msg) {
    static const bool trace = std::getenv("H3_TRACE") != nullptr;
    if (trace && msg->id) std::printf("    ref %x %x %x %x\n", msg->id, msg->codeX, msg->codeY, msg->qualifier), std::fflush(stdout);
    const uint32_t handler = g_refDialogHandler ? g_refDialogHandler : uint32_t(g::kHeroWindowHandler);
    const int r = ref::CallFast<int>(handler, static_cast<void*>(msg));
    if (++g_calls >= g_limit) {
        msg->id = h3::ui::kMsgWidget;
        msg->codeX = h3::ui::kEvEndDialog;
        return 2;
    }
    return r;
}
int MyHandler(Message& msg) {
    static const bool trace = std::getenv("H3_TRACE") != nullptr;
    if (trace && msg.id) std::printf("    my  %x %x %x %x\n", msg.id, msg.codeX, msg.codeY, msg.qualifier), std::fflush(stdout);
    const int r = g_myDialogHandler(msg);
    if (++g_calls >= g_limit) {
        msg.id = h3::ui::kMsgWidget;
        msg.codeX = h3::ui::kEvEndDialog;
        return 2;
    }
    return r;
}


Message Escape(int n) {
    Message m;
    if (g_current && g_current->escapeAlsoRightUp && n % 4 == 3) {  // a popup that ends on the right button's release
        m.id = h3::ui::kMsgRightUp;
        return m;
    }
    m.id = n % 2 ? h3::ui::kMsgKeyUp : h3::ui::kMsgKeyDown;
    m.codeX = g_current ? g_current->escapeKey : h3::ui::kKeyEscape;
    return m;
}
void NextMessage(Screens* s, bool image) {
    if (Screens::pictures) Screens::pictures->NextMessage(*s, image);
}
void RefFeed() {
    Screens* s = g_current;
    if (!s || s->st.RefInputHead() != s->st.RefInputTail()) return;
    while (!s->refScript.empty() && s->refScript.front().id == Screens::kMsgStandHook) {
        const int32_t arg = s->refScript.front().codeX;
        s->refScript.pop_front();
        if (s->onHook) s->onHook(true, arg);
    }
    if (s->refScript.empty()) {
        if (s->escapeWhenDone) {
            static const bool traceEscapes = std::getenv("H3_TRACE") != nullptr;
            if (traceEscapes && s->refEscapes < 40) std::printf("    feed escape %d\n", s->refEscapes);
            if (traceEscapes && s->refEscapes == 30 && s->onStuck) s->onStuck();
            NextMessage(s, true);
            s->st.PostRef(Escape(s->refEscapes++));
        }
        return;
    }
    static const bool trace = std::getenv("H3_TRACE") != nullptr;
    if (trace) {
        const Message& m = s->refScript.front();
        std::printf("    feed %x %x %x", m.id, m.codeX, m.codeY);
        std::puts("");
        std::fflush(stdout);
    }
    NextMessage(s, true);
    s->st.PostRef(s->refScript.front());
    s->refScript.pop_front();
}
void MyFeed() {
    Screens* s = g_current;
    if (!s || s->st.input->head != s->st.input->tail) return;
    // For whole pictures the two sides must take a message at the same frame. The image's delayTil has Windows' message
    // loop inlined (GOG 0x4f82f0), past the stand's process1WindowsMessage: nothing is fed to it there.
    if (Screens::pictures && s->st.ui.delaying) return;
    while (!s->myScript.empty() && s->myScript.front().id == Screens::kMsgStandHook) {
        const int32_t arg = s->myScript.front().codeX;
        s->myScript.pop_front();
        if (s->onHook) s->onHook(false, arg);
    }
    if (s->myScript.empty()) {
        Message g;
        if (s->generator && s->generator(g)) {
            s->refScript.push_back(g);
            NextMessage(s, false);
            s->st.input->Post(s->st.host.OnCanvas(g));
            return;
        }
        if (s->escapeWhenDone) {
            NextMessage(s, false);
            s->st.input->Post(Escape(s->myEscapes++));
        }
        return;
    }
    static const bool trace = std::getenv("H3_TRACE") != nullptr;
    if (trace) {
        const Message& m = s->myScript.front();
        std::printf("    my feed %x %x %x\n", m.id, m.codeX, m.codeY);
        std::fflush(stdout);
    }
    NextMessage(s, false);
    s->st.input->Post(s->st.host.OnCanvas(s->myScript.front()));
    s->myScript.pop_front();
}
}  // namespace

Screens* Current() { return g_current; }

bool WidgetClicker::operator()(h3::ui::Message& m) {
    if (pending_.empty() && budget <= 0 && !tailSent_) {
        tailSent_ = true;
        for (int key : tail) {
            Message k;
            k.id = h3::ui::kMsgKeyDown;
            k.codeX = key;
            pending_.push_back(k);
            k.id = h3::ui::kMsgKeyUp;
            pending_.push_back(k);
        }
    }
    if (pending_.empty()) {
        if (budget <= 0 || !wm) return false;
        h3::ui::Window* w = wm->tailWindow;
        std::vector<const h3::ui::Widget*> ws;
        if (w)
            for (const h3::ui::Widget* x : w->widgets)
                if (x && x->width > 0 && x->height > 0) ws.push_back(x);
        if (!keys.empty() && (ws.empty() || r() % 8 == 0)) {
            Message k;
            k.id = h3::ui::kMsgKeyDown;
            k.codeX = keys[r() % keys.size()];
            pending_.push_back(k);
            k.id = h3::ui::kMsgKeyUp;
            pending_.push_back(k);
            ++keysSent;
        } else if (!ws.empty()) {
            const h3::ui::Widget* x = ws[r() % ws.size()];
            Message mv;
            mv.id = h3::ui::kMsgMouseMove;
            mv.codeX = mv.mouseX = w->x + x->x + int(r() % uint32_t(x->width));
            mv.codeY = mv.mouseY = w->y + x->y + int(r() % uint32_t(x->height));
            pending_.push_back(mv);
            const uint32_t kind = r() % 6;
            if (kind < 3) {
                Message c = mv;
                c.id = h3::ui::kMsgLeftDown;
                // Now and then with the right button held too: a button keeps the qualifier for its release, and the
                // handlers' "deselect with the right button" arms (a func button's callback returns 0) run.
                if (r() % 10 == 0) c.qualifier = h3::ui::kModRight;
                pending_.push_back(c);
                if (kind == 2) {  // a drag: a few moves inside the widget before the release
                    for (int k = int(1 + r() % 3); k > 0; --k) {
                        Message d = mv;
                        d.codeX = d.mouseX = w->x + x->x + int(r() % uint32_t(x->width));
                        d.codeY = d.mouseY = w->y + x->y + int(r() % uint32_t(x->height));
                        if (dragOutside > 0 && r() % uint32_t(dragOutside) == 0) {
                            d.codeX = d.mouseX = int(r() % 920) - 60;
                            d.codeY = d.mouseY = int(r() % 720) - 60;
                            if (r() % 2) {  // past the widget's right or top edge
                                if (r() % 2)
                                    d.codeX = d.mouseX = w->x + x->x + x->width + int(r() % 80);
                                else
                                    d.codeY = d.mouseY = w->y + x->y - 1 - int(r() % 80);
                            }
                        }
                        pending_.push_back(d);
                        c.codeX = c.mouseX = d.codeX;
                        c.codeY = c.mouseY = d.codeY;
                    }
                    ++drags;
                }
                c.id = h3::ui::kMsgLeftUp;
                pending_.push_back(c);
                ++clicks;
            } else if (kind < 5) {
                Message c = mv;
                c.id = h3::ui::kMsgRightDown;
                c.qualifier = h3::ui::kModRight;
                pending_.push_back(c);
                c.id = h3::ui::kMsgRightUp;
                pending_.push_back(c);
                ++rightClicks;
            }
        } else {
            return false;
        }
    }
    m = pending_.front();
    pending_.pop_front();
    --budget;
    return true;
}

void TestHost::SetPointer(int frame, int set) { ui->pointers.push_back(frame | (set << 16)); }
void TestHost::ViewArmy(int hero, int slot, int x, int y, bool showDismiss, bool rightMouse) {
    calls.push_back(Fmt("viewArmy %d %d %d %d %d %d", hero < 0 ? -1 : game->heroes[size_t(hero)].id, slot, x, y,
                        showDismiss, rightMouse));
}
void TestHost::MoraleInfo(int hero, int type) { calls.push_back(Fmt("morale %d %d", game->heroes[size_t(hero)].id, type)); }
void TestHost::LuckInfo(int hero, int type) { calls.push_back(Fmt("luck %d %d", game->heroes[size_t(hero)].id, type)); }
void TestHost::QuestLog(int player) { calls.push_back(Fmt("questlog %d", player)); }
void TestHost::QuickHero(int) { calls.push_back("quickHero"); }
void TestHost::SplitArmy(int hero, int srcSlot, int destSlot) {
    const int id = game->heroes[size_t(hero)].id;
    calls.push_back(Fmt("split %d %d %d %d %d %d", id, srcSlot, id, destSlot, 0, 0));
}
void TestHost::SplitArmyBetween(int srcHero, int srcSlot, int destHero, int destSlot) {
    calls.push_back(Fmt("split %d %d %d %d %d %d", game->heroes[size_t(srcHero)].id, srcSlot,
                        game->heroes[size_t(destHero)].id, destSlot, 1, 1));
}
void TestHost::AdvButtons(bool enable) { calls.push_back(enable ? "enableButtons" : "disableButtons"); }
void TestHost::AdvBottomView() { calls.push_back("updBottomView"); }
void TestHost::ViewCreature(int creature, int x, int y, bool buttons, bool quickView) {
    calls.push_back(Fmt("viewCreature %d %d %d %d %d", creature, x, y, buttons, quickView));
}
int TestHost::HeroMagicTerrain(int) { return magicTerrain; }
int TestHost::BuyBuild(int building, bool infoOnly, bool quickView) {
    calls.push_back(Fmt("buyBuild %d %d %d", building, infoOnly, quickView));
    const int ret = infoOnly || quickView ? 0 : g_buyBuildReturn;
    if (ret && g_buyBuildSetsObj)
        if (Screens* s = Current(); s && s->world.townObjToBuild) *s->world.townObjToBuild = building;
    return ret;
}
void TestHost::VideoPlay(int index, int x, int y) { calls.push_back(Fmt("video %d %d %d", index, x, y)); }
void TestHost::VideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) {
    calls.push_back(Fmt("videoOpen %d %d %d %d %d", id, x, y, w, h) + Fmt(" %d %d %d", a6, a7, a8));
}
void TestHost::VideoClose() { calls.push_back("videoClose"); }
void TestHost::VideoPause() { calls.push_back("videoPause"); }
void TestHost::VideoResume() { calls.push_back("videoResume"); }
void TestHost::ThievesGuild(int numGuilds) { calls.push_back(Fmt("thieves %d", numGuilds)); }
int TestHost::HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) {
    calls.push_back(Fmt("heroView %d %d %d %d", game->heroes[size_t(hero)].id, noDismiss, alreadyFaded, quickView) +
                    ShownArmy(game->heroes[size_t(hero)].armyTypes, game->heroes[size_t(hero)].armyCounts));
    if (onHeroView) onHeroView(hero);
    return 0;
}

void TestHost::QuickViewRecruit(int creature, int count) { calls.push_back(Fmt("quickRecruit %d %d", creature, count)); }
void TestHost::QuickTown(int town) { calls.push_back(Fmt("quickTown %d", town)); }
void TestHost::University(int hero) { calls.push_back(Fmt("university %d", hero)); }
int TestHost::TownGate(int town) {
    // townManager::doTownGate's list (TTownGateWindow::addTown: h3::play::CastleGateTowns), then the window cancelled.
    const std::optional<std::vector<int32_t>> towns =
        world ? h3::play::CastleGateTowns(*game, world->localPlayer, town) : std::nullopt;
    std::string c = Fmt("townGate %d", town);
    if (!towns) {
        if (world) world->Crash(__LINE__);  // the original reads through the hacked list
        c += " (faults)";
    } else {
        for (const int32_t id : *towns) c += Fmt(" %d", id);
    }
    calls.push_back(c);
    if (!towns || towns->empty() || gatePick < 0) {
        wm->dialogReturn = -1;  // TTownGateWindow::doModal cancelled
        return town;
    }
    // L1-06: a town taken; moveHero's stand-in (as the image's FakeGateTeleport / FakeGateGiveSpells): the visitor
    // recorded and put on the new town's entrance as its visitor, giveSpells recorded.
    const int to = (*towns)[size_t(gatePick) % towns->size()];
    wm->dialogReturn = to;
    h3::game::TownState &from = game->towns[size_t(town)], &dest = game->towns[size_t(to)];
    const int hero = from.visitingHero;
    calls.push_back(Fmt("teleport %d %d %d %d", hero, dest.x, dest.y, dest.z));
    Effect("gate moved");
    h3::game::HeroState& h = game->heroes[size_t(hero)];
    h.x = int16_t(dest.x);
    h.y = int16_t(dest.y);
    h.z = int16_t(dest.z);
    h.mixedPosition = (h.mixedPosition & ~0x3c0f03ffu) | uint32_t(dest.x) | uint32_t(dest.y) << 16 | uint32_t(dest.z) << 26;
    from.visitingHero = -1;
    dest.visitingHero = hero;
    calls.push_back(Fmt("giveSpells %d", to));
    return to;
}
void TestHost::SkeletonTransformer(int hero, int town) { calls.push_back(Fmt("transformer %d %d", hero, town)); }
void TestHost::SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot,
                           bool srcRestricted, bool destRestricted) {
    const auto id = [&](int hero, int town) { return hero >= 0 ? game->heroes[size_t(hero)].id : -(100 + town); };
    calls.push_back(Fmt("split %d %d %d %d %d %d", id(srcHero, srcTown), srcSlot, id(destHero, destTown), destSlot,
                        srcRestricted, destRestricted));
}
// CHeroWindowEx::processRightSelect's popup: the image's is normalDialog(text, 4, ...) (recorded), ours the UI host's.
void HelpAsDialog(const char* text) {
    if (!g_current) return;
    NormalDialogArgs a;
    a.text = text;
    a.type = 4;
    g_current->host.NormalDialog(a);
}
void TestHost::SelectHero(int hero) {  // HD's "close, select the right hero": the map's part is not on the stand
    calls.push_back(Fmt("select %d", hero));
    if (g_current) g_current->game.players[size_t(g_current->world.localPlayer)].currentHero = hero;
}
void TestHost::RedrawAdvScreen() { calls.push_back("redrawAdvScreen"); }
bool TestHost::TurnExpired() {
    if (!turnExpired) return false;
    uistand::g_clock += 7;  // isExpired's GameTime::get
    return true;
}

void Screens::ExpireTurn(bool image) {
    if (!image) {
        // isExpired's player test: no current player or a local human one (it does not change inside a window).
        host.turnExpired = world.currentPlayer < 0 || world.LocalHuman(world.currentPlayer);
        return;
    }
    refTurnExpired_ = true;
    const uint32_t turn[5] = {0, 1, 1, 0, 0};  // lastWarned, turnStartTime, currDuration, nextWarning, pauseTime
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uistand::ImageAddress(0x69d630))), turn, sizeof turn);
    *reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(0x69774c))) = 0;  // g_inCampaign
}
void TestHost::StartMusic(const char* name) { calls.push_back(std::string("music ") + name); }
int32_t TestHost::LoadPlaySample(const char* name) {
    calls.push_back(std::string("sample ") + name);
    return -1;
}

int TestHost::NormalDialog(const NormalDialogArgs& a) {
    dialogs.push_back(a);
    if (dialogMarks && ui) Effect("dialog " + std::to_string(ui->blits.size()));
    int ret = -1;
    if (!answers.empty()) {
        ret = answers.front();
        answers.pop_front();
    }
    wm->dialogReturn = ret;
    return ret;
}

Screens::Screens() : session(false), st(session.st), port(LoadPort(session.st)), refTownManager(0x200, 0) {
    if (!st.Ok() || !port.ok) return;
    if (!LoadImageData()) return;
    g_current = this;
    st.SumBlits(!pictures);
    st.host.onHelp = &HelpAsDialog;
    g_fillFrom = g_fillTo = 0;
    if (cov::Byte(kOperatorNew + 6) == 0xe8) {
        g_nhMalloc = kOperatorNew + 11 + uistand::At<uint32_t>(kOperatorNew + 7);
        st.Patch(kOperatorNew, uistand::Jump(kOperatorNew, reinterpret_cast<const void*>(&FillingNew)));
    }
    st.Patch(uistand::g::kNormalDialog, uistand::Jump(uistand::g::kNormalDialog, reinterpret_cast<const void*>(&RecNormalDialog)));
    st.Patch(kViewArmy, uistand::Jump(kViewArmy, reinterpret_cast<const void*>(&RecViewArmy)));
    st.Patch(kShowMorale, uistand::Jump(kShowMorale, reinterpret_cast<const void*>(&RecMorale)));
    st.Patch(kShowLuck, uistand::Jump(kShowLuck, reinterpret_cast<const void*>(&RecLuck)));
    st.Patch(kQuestLog, uistand::Jump(kQuestLog, reinterpret_cast<const void*>(&RecQuestLog)));
    // The folded copy the ENG image's callers of it go to (every call of 0x530d30 in the functions both builds share).
    const uint32_t quickWait = ref::CurrentBuild() == ref::Build::Gog ? uint32_t(kQuickWait) : 0x5f4b90u;
    st.Patch(quickWait, uistand::Jump(quickWait, reinterpret_cast<const void*>(&RecQuickWait)));
    const uint8_t* quickTown = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kQuickTownCtor)));
    constexpr uint8_t kJump = 0xe9;
    int32_t away = 0;
    std::memcpy(&away, quickTown + 1, sizeof away);
    g_quickTownRest = kQuickTownCtor + 5;
    const uint32_t target = *quickTown == kJump ? g_quickTownRest + uint32_t(away) : 0;
    if (target != uint32_t(uintptr_t(&NoteQuickTown))) g_quickTownHook = target;  // (another stand of the same process is open)
    st.Patch(kQuickTownCtor, uistand::Jump(kQuickTownCtor, reinterpret_cast<const void*>(&NoteQuickTown)));
    st.Patch(kViewCreatureCtor, uistand::Jump(kViewCreatureCtor, reinterpret_cast<const void*>(&RecViewCreatureCtor)));
    st.Patch(kViewCreatureDtor, uistand::Jump(kViewCreatureDtor, reinterpret_cast<const void*>(&RecViewCreatureDtor)));
    st.Patch(kViewCreatureModal, uistand::Jump(kViewCreatureModal, reinterpret_cast<const void*>(&RecViewCreatureModal)));
    st.Patch(kSplitArmy, uistand::Jump(kSplitArmy, reinterpret_cast<const void*>(&RecSplit)));
    st.Patch(kDisableButtons, uistand::Jump(kDisableButtons, reinterpret_cast<const void*>(&RecDisableButtons)));
    st.Patch(kEnableButtons, uistand::Jump(kEnableButtons, reinterpret_cast<const void*>(&RecEnableButtons)));
    st.Patch(kReseed, {0xC2, 0x08, 0x00});
    st.Patch(kBuyBuild, uistand::Jump(kBuyBuild, reinterpret_cast<const void*>(&RecBuyBuild)));
    st.Patch(kKbChangeMenu, {0xC3});
    st.SetGlobal(g::kCastleOpen, 0);
    // TSpellbookWindow's statics as our side's SpellbookMemory starts (a test that opened a book, e.g. the kingdom
    // overview's spellbook artifact, left the image's; Disarm restores them).
    st.SetGlobal(uistand::GogAddr(0x684b40), uint32_t(-1));  // s_lastPage
    st.SetGlobal(uistand::GogAddr(0x684b44), uint32_t(-1));  // s_lastContext
    st.SetGlobal(uistand::GogAddr(0x6a34f4), 0);             // s_lastSchool
    st.SetGlobal(uistand::GogAddr(0x684b4c), uint32_t(-1));  // the hover latch
    st.SetGlobal(uistand::GogAddr(0x684b48), uint32_t(-1));  // the last hero
    // getLevelString's static levelStrings (GOG 0x6a34f8..0x6a3508, built once under guard bit 0 of 0x6a34dc) point
    // into the general texts of the test that first opened a spellbook; the texts are purged after each test: the
    // guard is cleared here and in the destructor, so each test's book takes its own texts.
    uistand::At<uint8_t>(uistand::GogAddr(0x6a34dc)) = uint8_t(uistand::At<uint8_t>(uistand::GogAddr(0x6a34dc)) & ~1u);
    for (uint32_t eng : {0x4b534au, 0x4b53e6u}) {  // DrawBoundedString's two MOVSX (0F BE) -> MOVZX (0F B6)
        const uint32_t at = ref::CurrentBuild() == ref::Build::Gog ? ref::GogOf(eng) : eng;
        if (cov::Byte(at - 1) == 0x0f && cov::Byte(at) == 0xb6) continue;  // HD's own fix is in (hd_picture.h)
        if (cov::Byte(at - 1) != 0x0f || cov::Byte(at) != 0xbe) return;
        st.Patch(at, {0xb6});
    }
    st.ui.signedFontIndex = false;
    st.Patch(kSpecialTerrain, uistand::Jump(kSpecialTerrain, reinterpret_cast<const void*>(&RecTerrain)));
    st.Patch(kVideoOpen, uistand::Jump(kVideoOpen, reinterpret_cast<const void*>(&RecVideoOpen)));
    st.Patch(kVideoPlay, uistand::Jump(kVideoPlay, reinterpret_cast<const void*>(&RecVideoPlay)));
    st.Patch(kVideoClose, uistand::Jump(kVideoClose, reinterpret_cast<const void*>(&RecVideoClose)));
    st.Patch(kVideoPause, uistand::Jump(kVideoPause, reinterpret_cast<const void*>(&RecVideoPause)));
    st.Patch(kVideoResume, uistand::Jump(kVideoResume, reinterpret_cast<const void*>(&RecVideoResume)));
    st.Patch(kHeroView, uistand::Jump(kHeroView, reinterpret_cast<const void*>(&RecHeroView)));
    st.Patch(kThievesCtor, uistand::Jump(kThievesCtor, reinterpret_cast<const void*>(&FakeThievesCtor)));
    st.SetGlobal(kSpellbookLastPage, uint32_t(-1));
    st.SetGlobal(kSpellbookLastContext, uint32_t(-1));
    st.SetGlobal(kSpellbookLastSchool, 0);
    st.SetGlobal(kSpellbookHover, uint32_t(-1));
    st.SetGlobal(kSpellbookHero, uint32_t(-1));
    st.SetGlobal(kAnimateSpellBook, 0);
    refGame = h3mtest::NewGame();
    st.SetGlobal(uint32_t(h3mtest::a::kMain), uint32_t(uintptr_t(refGame)));
    st.SetGlobal(g::kTownManager, uint32_t(uintptr_t(refTownManager.data())));
    st.SetGlobal(g::kNetProtocol, 0);
    st.SetGlobal(g::kRemoteOn, 0);
    st.SetGlobal(g::kInCampaign, 0);
    for (int k = 0; k < 5; ++k) st.SetGlobal(g::kTurnDuration + 4 * k, 0);
    st.SetGlobal(g::kLocalGamePos, 0);
    st.SetGlobal(g::kNetLocalGamePos, 0);
    st.SetGlobal(g::kCurrentPlayer, 0);
    st.SetGlobal(g::kWatchPlayer, 0);
    st.SetGlobal(g::kCurPlayerBit, 0);
    st.refPump = &RefFeed;
    st.host.pump = &MyFeed;
    host.wm = st.wm.get();
    host.ui = &st.host;
    host.game = &game;
    host.world = &world;
    world.ui = &st.ui;
    world.host = &host;
    world.game = &game;
    world.db = &port.db;
    world.townConstants = &port.townConstants;
    world.heroTables = &port.heroTables;
    world.combatConstants = &port.combatConstants;
    world.attackConstants = &port.attackConstants;
    world.levelConstants = &port.levelConstants;
    world.buildingMasks = &port.buildingMasks;
    game.heroes.resize(h3::game::kHeroCount);
    for (int i = 0; i < h3::game::kHeroCount; ++i) game.heroes[size_t(i)].id = i;
    ok_ = true;
    if (made) extra_ = made(st.ctx);
}

Screens::~Screens() {
    extra_.reset();
    uistand::At<uint8_t>(uistand::GogAddr(0x6a34dc)) = uint8_t(uistand::At<uint8_t>(uistand::GogAddr(0x6a34dc)) & ~1u);  // getLevelString's static (above)
    if (wholeCompared || wholeSkipped)
        std::printf("  whole game: %d changed-bytes compares, %d states the flattening faulted on\n", wholeCompared,
                    wholeSkipped);
    if (g_current == this) g_current = nullptr;
    if (g_guardFreeEntry) {  // H3_NEW_GUARD's free() patch (a guarded block still alive is left to leak)
        std::memcpy(g_guardFreeEntry, g_guardFreeBytes, 5);
        g_guardFreeEntry = nullptr;
        g_guarded.clear();
    }
    if (refTurnExpired_) std::memset(reinterpret_cast<void*>(uintptr_t(uistand::ImageAddress(0x69d630))), 0, 0x14);
    if (refGame) std::memset(refGame + g::kTownsBegin, 0, 12);
    st.ui.signedFontIndex = true;
    st.refPump = nullptr;
    st.host.pump = nullptr;
    st.host.onHelp = nullptr;
    // The texts LoadImageData loaded stay in the image's cache: the image's text tables point into them (purged here,
    // the pointers were left into freed memory, and a later Diff_TownMarket's doArtifactMerchants formatted a freed
    // building name into g_text and ran over the globals after it). The next LoadImageData purges and reloads them.
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &zero, 4);
}

void Screens::Reset(uint32_t seed) {
    // The spellbook's last hovered widget is kept from one book to the next: a case ours refused halfway leaves other
    // values on the two sides.
    uistand::At<int32_t>(kSpellbookHover) = world.spellbook.lastHoverId;
    st.Reset(seed);
    host.turnExpired = false;
    if (refTurnExpired_) std::memset(reinterpret_cast<void*>(uintptr_t(uistand::ImageAddress(0x69d630))), 0, 0x14);  // ExpireTurn's undone
    refTurnExpired_ = false;
    st.ui.textNotReproduced = 0;
    st.ui.faultedDraws = 0;
    world.refused = false;
    world.crashed = false;
    world.Unknown();
    refDialogs.clear();
    refAnswers.clear();
    refScript.clear();
    myScript.clear();
    refCalls.clear();
    host.calls.clear();
    escapeWhenDone = false;
    escapeAlsoRightUp = false;
    escapeKey = h3::ui::kKeyEscape;
    refEscapes = myEscapes = 0;
    generator = nullptr;
    onHook = nullptr;
    host.dialogs.clear();
    host.answers.clear();
    if (pictures) pictures->Reset(*this);
}

void Screens::SetPlayers(int local, int watch, int current) {
    // With HD+ the windows read the watched player's data: another than the player here, a third of the times.
    static std::mt19937 watched(0x6977dc);
    if (h3::mod::Current().hd.plus && watch == local && watched() % 3 == 0) watch = int(watched() % 8);
    uistand::At<int32_t>(g::kLocalGamePos) = local;
    uistand::At<int32_t>(g::kNetLocalGamePos) = local;
    uistand::At<int32_t>(g::kWatchPlayer) = watch;
    uistand::At<uint32_t>(g::kCurrentPlayer) = uint32_t(uintptr_t(refGame + g::kGamePlayers + g::kPlayerSize * current));
    uistand::At<uint8_t>(g::kCurPlayerBit) = uint8_t(1 << current);
    hdopt::HdPlusWatch();
    world.localPlayer = local;
    world.watchPlayer = watch;
    world.currentPlayer = current;
}

void Screens::SetCastleOpen(int open) {
    uistand::At<int32_t>(g::kCastleOpen) = open;
    world.castleOpen = open;
}

uint8_t* Screens::RefHero(int index) { return refGame + h3::game::kGameHeroes + size_t(index) * h3::game::kHeroStateSize; }

void Screens::SyncGame() {
    if (pictures) pictures->Prepare(game);
    for (int p = 0; p < 8; ++p) {
        uint8_t* e = refGame + g::kGamePlayers + g::kPlayerSize * p;
        const h3::map::PlayerState& o = game.players[size_t(p)];
        // playerData::color: HD's own windows are coloured by it, and its invitation asks who may hire by it.
        if (pictures || h3::mod::Current().hd.inviteHero) e[0] = uint8_t(p);
        e[1] = uint8_t(o.heroCount);
        Put32(e + 4, uint32_t(o.currentHero));
        for (int k = 0; k < 8; ++k) Put32(e + 8 + 4 * k, uint32_t(o.heroes[size_t(k)]));
        e[0x3e] = uint8_t(o.townCount);
        std::memcpy(e + 0x40, game.playerTowns[size_t(p)].towns.data(), 48);
        for (int k = 0; k < 7; ++k) Put32(e + 0x9c + 4 * k, uint32_t(o.resources[size_t(k)]));
        Put32(e + 0x28, uint32_t(o.tavernHeroes[0]));
        Put32(e + 0x2c, uint32_t(o.tavernHeroes[1]));
        e[0xe1] = world.playerIsLocal[size_t(p)];
        e[0xe2] = o.human;
        Put32(e + 0xe8, o.combinations);
    }
    std::memcpy(refGame + g::kGameDate, &game.date.day, 2);
    std::memcpy(refGame + g::kGameDate + 2, &game.date.week, 2);
    std::memcpy(refGame + g::kGameDate + 4, &game.date.month, 2);
    Put32(refGame + g::kMapKind, uint32_t(game.mapKind));
    char* rumour = reinterpret_cast<char*>(refGame + 0x4e419);
    std::memset(rumour, 0, 0x12d);
    std::strncpy(rumour, game.rumour.text.c_str(), 0x12c);
    const size_t n = game.towns.size();
    refTowns_.assign(std::max<size_t>(1, n) * h3::game::kTownStateSize, 0);
    for (size_t i = 0; i < n; ++i) h3::game::TownToBytes(game.towns[i], RefTown(int(i)));
    Put32(refGame + g::kTownsBegin, uint32_t(uintptr_t(refTowns_.data())));
    Put32(refGame + g::kTownsBegin + 4, uint32_t(uintptr_t(refTowns_.data() + n * h3::game::kTownStateSize)));
    Put32(refGame + g::kTownsBegin + 8, uint32_t(uintptr_t(refTowns_.data() + n * h3::game::kTownStateSize)));
    for (size_t i = 0; i < game.heroes.size(); ++i) herotest::WriteHero(RefHero(int(i)), game.heroes[i]);
    // With an empty slot HD's invitation reads the class of "hero -1" (a word of the players' records): as ours has it.
    if (h3::mod::Current().hd.inviteHero) {
        constexpr int64_t kHeroClass = 0x30;
        const int64_t at = h3::map::GameMemory::HeroOffset(-1) + kHeroClass;
        if (const std::optional<int32_t> v = h3::map::GameMemory(game).I32(at)) Put32(refGame + at, uint32_t(*v));
    }
    // The heroes' owners and who may hire them (game +0x4df18 bytes, +0x4dfb4 dwords): hiring writes them.
    for (size_t i = 0; i < game.map.scenario.heroOwner.size(); ++i) refGame[0x4df18 + i] = game.map.scenario.heroOwner[i];
    for (size_t i = 0; i < game.map.scenario.heroMayBeHiredBy.size(); ++i)
        Put32(refGame + 0x4dfb4 + 4 * i, uint32_t(game.map.scenario.heroMayBeHiredBy[i]));
    // The map the windows' code reads through globals (setVisibility of a hero placed in a town, ...): the map size
    // and the tile vision buffer as ours, so that an earlier test's leftovers in the image (a stale g_mapWidth or
    // pH3TileVision) do not make the image write where ours does not.
    constexpr ref::Addr kMapSize = {0x6783c8, 0x6773e8}, kTileVision = {0x698a48, 0x697a68};
    st.SetGlobal(uint32_t(kMapSize), uint32_t(game.map.scenario.mapWidth));
    st.SetGlobal(uint32_t(kMapSize) + 4, uint32_t(game.map.scenario.mapHeight));
    refVision_ = game.map.map.body.tileVision;
    st.SetGlobal(uint32_t(kTileVision), refVision_.empty() ? 0u : uint32_t(uintptr_t(refVision_.data())));
    gameBefore_.reset();
    auto before = std::make_shared<std::pair<wholecmp::Flat, wholecmp::Flat>>();
    if (SehGuarded([&] {
            before->first = wholecmp::FlattenImage(refGame);
            before->second = wholecmp::FlattenOurs(game, refGame, world.currentPlayer, 0);
        }))
        gameBefore_ = before;
    else
        ++wholeSkipped;
}

Screens* Screens::Current() { return g_current; }

std::string Screens::CompareHeroes() {
    for (size_t i = 0; i < game.heroes.size(); ++i) {
        const std::string d = herotest::DiffHero(RefHero(int(i)), game.heroes[i]);
        if (!d.empty()) return "hero " + std::to_string(i) + ": " + d;
    }
    // Then the whole game: every byte the windows changed on either side since SyncGame must end equal (the screens
    // keep only part of the image's game equal to ours, so the states themselves are not compared).
    if (gameBefore_) {
        const auto& before = *std::static_pointer_cast<std::pair<wholecmp::Flat, wholecmp::Flat>>(gameBefore_);
        if (!before.second.regions.empty()) {
            wholecmp::Flat image, ours;
            if (SehGuarded([&] {
                    image = wholecmp::FlattenImage(refGame);
                    ours = wholecmp::FlattenOurs(game, refGame, world.currentPlayer, 0);
                })) {
                ++wholeCompared;
                const std::string d = wholecmp::CompareChanges(before.first, image, before.second, ours);
                if (!d.empty()) return "game: " + d;
            } else {
                ++wholeSkipped;
            }
        }
    }
    return "";
}

int RealCreature(const PortData& d, int creature) {
    while (creature > 0 && size_t(creature) < d.db.creatures.size() &&
           d.db.creatures[size_t(creature)].defName.compare(0, 3, "bad") == 0)
        --creature;
    return creature;
}

void Screens::FillNewFrom(uint32_t from, uint32_t to) {
    g_fillFrom = from;
    g_fillTo = to;
}

int Screens::RefTownIndexOf(const uint8_t* p) const {
    if (refTowns_.empty() || p < refTowns_.data() || p >= refTowns_.data() + refTowns_.size()) return -1;
    const size_t off = size_t(p - refTowns_.data());
    return off % h3::game::kTownStateSize ? -1 : int(off / h3::game::kTownStateSize);
}

void Screens::ViewTown(int index) {
    world.townToView = index;
    Put32(refTownManager.data() + 0x38, uint32_t(uintptr_t(RefTown(index))));
}

void Screens::Post(const Message& m) {
    refScript.push_back(m);
    myScript.push_back(m);
}

void Screens::Answer(int dialogReturn) {
    refAnswers.push_back(dialogReturn);
    host.answers.push_back(dialogReturn);
}

void Screens::UseHandlers(uint32_t refHandler, h3::ui::DialogHandler myHandler) {
    g_refDialogHandler = refHandler;
    g_myDialogHandler = myHandler ? myHandler : h3::ui::Window::Handler;
}

int Screens::RunRef(void* window, int limit) {
    g_calls = 0;
    g_limit = limit;
    ref::CallThis<int>(g::kDoDialog, static_cast<void*>(st.refWm), window, reinterpret_cast<void*>(&RefHandler), 0);
    return g_calls;
}

int Screens::RunMine(h3::ui::Window& w, int limit) {
    g_calls = 0;
    g_limit = limit;
    st.wm->DoDialog(&w, MyHandler, 0);
    return g_calls;
}

std::string Screens::Compare() {
    if (pictures) {
        const std::string d = pictures->Compare(*this);
        return d.empty() ? CompareCalls() : d;
    }
    {
        int x0 = 800, y0 = 600, x1 = -1, y1 = -1, count = 0;
        size_t first = 0;
        for (size_t i = 0; i < st.refScreen.size(); ++i)
            if (st.refScreen[i] != st.myScreen[i]) {
                if (!count++) first = i;
                const int x = int(i % 800), y = int(i / 800);
                x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            }
        if (count)
            return "screen at (" + std::to_string(first % 800) + ", " + std::to_string(first / 800) + "): " +
                   std::to_string(st.refScreen[first]) + " vs " + std::to_string(st.myScreen[first]) + "; " +
                   std::to_string(count) + " pixels in (" + std::to_string(x0) + ", " + std::to_string(y0) + ")-(" +
                   std::to_string(x1) + ", " + std::to_string(y1) + ")";
    }
    if (!(st.refBlits == st.host.blits)) {
        std::string d = "blits: " + std::to_string(st.refBlits.size()) + " vs " + std::to_string(st.host.blits.size());
        if (std::getenv("H3_BLITS"))  // the whole lists (debugging)
            for (size_t i = 0; i < st.refBlits.size() || i < st.host.blits.size(); ++i) {
                auto one = [](const std::vector<uistand::Blit>& v, size_t k) {
                    return k >= v.size() ? std::string("-")
                                         : std::to_string(v[k].l) + "," + std::to_string(v[k].t) + "," +
                                               std::to_string(v[k].r) + "," + std::to_string(v[k].b);
                };
                std::fprintf(stderr, "  blit %zu: %s | %s\n", i, one(st.refBlits, i).c_str(), one(st.host.blits, i).c_str());
            }
        for (size_t i = 0; i < st.refBlits.size() || i < st.host.blits.size(); ++i) {
            auto str = [](const std::vector<uistand::Blit>& v, size_t k) {
                if (k >= v.size()) return std::string("-");
                return std::to_string(v[k].l) + "," + std::to_string(v[k].t) + "," + std::to_string(v[k].r) + "," +
                       std::to_string(v[k].b) + " sum " + std::to_string(v[k].sum);
            };
            if (str(st.refBlits, i) != str(st.host.blits, i) && i < st.refShots.size() && i < st.myShots.size()) {
                const std::vector<uint16_t>&a = st.refShots[i], &b = st.myShots[i];
                int x0 = 800, y0 = 600, x1 = -1, y1 = -1, count = 0;
                for (size_t k = 0; k < a.size(); ++k)
                    if (a[k] != b[k]) {
                        ++count;
                        const int x = int(k % 800), y = int(k / 800);
                        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                    }
                if (const char* out = std::getenv("H3_SHOT_OUT")) {  // the first differing frames (debugging)
                    for (int side = 0; side < 2; ++side) {
                        const std::vector<uint16_t>& v = side ? b : a;
                        FILE* f = std::fopen((std::string(out) + (side ? "/shot_my.ppm" : "/shot_ref.ppm")).c_str(), "wb");
                        if (!f) continue;
                        std::fprintf(f, "P6\n800 600\n255\n");
                        for (uint16_t px : v) {
                            const uint8_t rgb[3] = {uint8_t((px >> 11) << 3), uint8_t(((px >> 5) & 63) << 2), uint8_t((px & 31) << 3)};
                            std::fwrite(rgb, 1, 3, f);
                        }
                        std::fclose(f);
                    }
                }
                d += "; at #" + std::to_string(i) + " " + std::to_string(count) + " pixels in (" + std::to_string(x0) +
                     ", " + std::to_string(y0) + ")-(" + std::to_string(x1) + ", " + std::to_string(y1) + ")";
            }
            if (str(st.refBlits, i) != str(st.host.blits, i))
                return d + "; #" + std::to_string(i) + " " + str(st.refBlits, i) + " vs " + str(st.host.blits, i);
        }
        return d;
    }
    return CompareCalls();
}

std::string Screens::CompareCalls() {
    const std::vector<NormalDialogArgs>& ourDialogs = host.dialogs;
    if (!st.refErrors.empty()) return "the image's error box: " + st.refErrors.front();
    if (st.refPointers != st.host.pointers) {
        std::string d = "pointers: " + std::to_string(st.refPointers.size()) + " vs " + std::to_string(st.host.pointers.size());
        for (const auto* list : {&st.refPointers, &st.host.pointers}) {
            d += list == &st.refPointers ? ":" : " /";
            for (const auto& pointer : *list) d += " " + std::to_string(pointer);
        }
        return d;
    }
    if (refCalls != host.calls) {
        const std::string d = "calls: " + std::to_string(refCalls.size()) + " vs " + std::to_string(host.calls.size());
        for (size_t i = 0; i < refCalls.size() || i < host.calls.size(); ++i) {
            const std::string a = i < refCalls.size() ? refCalls[i] : "-", b = i < host.calls.size() ? host.calls[i] : "-";
            if (a != b) return d + "; '" + a + "' vs '" + b + "'";
        }
        return d;
    }
    if (!(refDialogs == ourDialogs)) {
        std::string d = "dialogs: " + std::to_string(refDialogs.size()) + " vs " + std::to_string(ourDialogs.size());
        for (size_t i = 0; i < refDialogs.size() && i < ourDialogs.size(); ++i)
            if (!(refDialogs[i] == ourDialogs[i])) {
                d += "; #" + std::to_string(i) + " '" + refDialogs[i].text + "' " + std::to_string(refDialogs[i].res1) + "/" +
                     std::to_string(refDialogs[i].extra1) + " vs '" + ourDialogs[i].text + "' " +
                     std::to_string(ourDialogs[i].res1) + "/" + std::to_string(ourDialogs[i].extra1);
                const auto place = [](const h3::ui::screens::NormalDialogArgs& a) {
                    std::string p = "type " + std::to_string(a.type) + " at " + std::to_string(a.x) + ", " + std::to_string(a.y);
                    for (int v : {a.res2, a.extra2, a.special, a.timeout, a.res3, a.extra3}) p += " " + std::to_string(v);
                    return p;
                };
                d += "; " + place(refDialogs[i]) + " vs " + place(ourDialogs[i]);
                break;
            }
        const auto& more = refDialogs.size() > ourDialogs.size() ? refDialogs : ourDialogs;
        if (refDialogs.size() != ourDialogs.size()) d += "; the last one more '" + more.back().text + "'";
        return d;
    }
    int refReturn;
    std::memcpy(&refReturn, st.refWm + 0x38, 4);
    if (returnIsMouseY && uistand::g_surface.picture && refReturn - uistand::CanvasY() == st.wm->dialogReturn) return "";
    if (refReturn != st.wm->dialogReturn)
        return "dialog return " + std::to_string(refReturn) + " vs " + std::to_string(st.wm->dialogReturn);
    return "";
}

}  // namespace scrstand
