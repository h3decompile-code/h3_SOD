// Diff tests of the start of a battle (h3/combat/battle_start) on the shared stand (combat_stand.h).
#include "difftest/ai_artifact_stand.h"
#include "difftest/combat_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/human_stand.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/battle_start.h"
#include "h3/adv/menu_cheat.h"
#include "h3/ui/screens/screen.h"

#include <windows.h>

using namespace combat_stand;

namespace {

constexpr ref::Addr kSetupCombat = {0x4635d0, 0x463b80};        // thiscall cm::(point, hero*, group*, player, town*,
                                                                // hero*, group*, x, y, seed, surrounded)
constexpr ref::Addr kInitArchers = {0x466830, 0x466de0};        // fastcall cm::()
constexpr ref::Addr kInitNonVisual = {0x463840, 0x463df0};      // fastcall cm::()
constexpr ref::Addr kObstacles = {0x465e70, 0x466420};          // fastcall cm::()
constexpr ref::Addr kUpdateLuckMorale = {0x469330, 0x4698e0};   // thiscall cm::()
constexpr ref::Addr kResetCycleTimers = {0x479860, 0x479ec0};   // fastcall cm::()
constexpr ref::Addr kNextArmy = {0x464c60, 0x465210};           // thiscall cm::(bool)
constexpr ref::Addr kMain = {0x473a00, 0x474060};               // thiscall cm::(message&) -> int
constexpr ref::Addr kLoadWalls = {0x462570, 0x462b20};          // fastcall combatManager::loadWallTraitsTable
constexpr ref::Addr kCombatSeed = {0x66d840, 0x66c860};         // g_combatSeed
constexpr ref::Addr kLastSeed = {0x67fbe4, 0x67ebec};           // sRand's seed
constexpr ref::Addr kRetreated = {0x6985f3, 0x697613};
constexpr ref::Addr kSurrendered = {0x697794, 0x6967b4};
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr ref::Addr kSetCtor = {0x462470, 0x462a20};
constexpr ref::Addr kSetInsert = {0x5a9760, 0x5a98a0};
// getBackgroundName's names: per siege town, per magic terrain, per terrain and trees (char* tables).
constexpr ref::Addr kSiegeNames = {0x63d2a0, 0x63c280}, kMagicNames = {0x63d2c8, 0x63c2a8},
                    kTerrainNames = {0x63d2f0, 0x63c2d0};
constexpr uint32_t kMines = 0x4e388, kVictory = 0x1f89c, kGameDifficulty = 0x1f6d8;
constexpr uint32_t kNowSentinel = 0x5a1e7000;

// The combat menu's commands (menubar): the image's CheckMenuItem (its import) and drawFrame (its entry) recorded.
std::vector<std::string> g_menuTrace;
DWORD WINAPI MenuCheckMenuItem(HMENU m, UINT id, UINT flags) {
    g_menuTrace.push_back("CheckMenuItem " + std::to_string(uintptr_t(m)) + " " + std::to_string(id) + " " +
                          std::to_string(flags));
    return 0;
}
void __fastcall MenuDrawFrame(void*, void*, int a, int b, int c, int d, int e, int f) {
    g_menuTrace.push_back("drawFrame " + std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(c) + " " +
                          std::to_string(d) + " " + std::to_string(e) + " " + std::to_string(f));
}
bool Gog() { return ref::CurrentBuild() == ref::Build::Gog; }
constexpr int kMapSize = 12;

// The objects the battle cells may hold (raw types): nothing, trees, dead vegetation, mountains, a mine, a shipwreck,
// a derelict ship, a garrison and others.
constexpr int32_t kCellTypes[] = {0, 0, 0x72, 0x73, 0x87, 0x89, 0x9b, 0x9f, 0xa0, 0x77, 0x77, 0x7b, 0x85, 0x86, 0x88,
                                  0x9d, 0x9e, 0x35, 0x35, 0x55, 0x18, 0x21, 0x10, 0x5};
// The template types the drawn objects have: the special grounds and others.
constexpr int32_t kGrounds[] = {0x15, 0x2e, 0xe2, 0xe4, 0xe5, 0xe7, 0xde, 0xe0, 0xe3, 0x35, 0x10};
constexpr size_t kGroundCount = sizeof kGrounds / sizeof kGrounds[0];

void SetFidget(BattleStack& st, int32_t f) { std::memcpy(st.creatureAnimation + 0x44, &f, 4); }
int32_t Fidget(const BattleStack& st) {
    int32_t f = 0;
    std::memcpy(&f, st.creatureAnimation + 0x44, 4);
    return f;
}

// The image's cell (0x26) from ours; the drawing records go into `draws` (kept alive by the caller).
void ToImageCell(const h3::map::MapCell& c, uint8_t* e, std::vector<uint8_t>& draws) {
    std::memset(e, 0, 0x26);
    std::memcpy(e, &c.setup, 4);
    e[4] = c.terrain;
    std::memcpy(e + 0xC, &c.flags, 2);
    draws.assign(4 * c.draws.size() + 4, 0);
    for (size_t k = 0; k < c.draws.size(); ++k) std::memcpy(draws.data() + 4 * k, &c.draws[k].object, 2);
    const uint32_t b = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws.data()));
    const uint32_t en = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws.data() + 4 * c.draws.size()));
    std::memcpy(e + 0x12, &b, 4);
    std::memcpy(e + 0x16, &en, 4);
    std::memcpy(e + 0x1A, &en, 4);
    std::memcpy(e + 0x1E, &c.objectType, 4);
    std::memcpy(e + 0x22, &c.objectSubtype, 2);
    std::memcpy(e + 0x24, &c.drawnObject, 2);
}

// The DEFs the start loaded (the obstacles', the archers') leave the image's resource cache again (vftable slot 1:
// the release), so the DEF tests that run later find it as they expect.
void ReleaseSprites(uint8_t* cm) {
    auto release = [](uint32_t sprite) {
        if (!sprite) return;
        const uint32_t vtable = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sprite)));
        const uint32_t fn = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4);
        ref::CallThis<void>(fn, reinterpret_cast<void*>(uintptr_t(sprite)));
    };
    const uint32_t first = U32At(cm + 0x13d58 + 4), last = U32At(cm + 0x13d58 + 8);
    for (uint32_t e = first; e && e < last; e += 0x18) release(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(e))));
    Put32(cm + 0x13d58 + 8, first);
    for (int q = 0; q < 3; ++q)
        for (uint32_t off : {4u, 8u}) {
            uint8_t* slot = cm + 0x13d78 + 0x24 * q + off;
            release(U32At(slot));
            Put32(slot, 0);
        }
}

// combatManager::open's calls the stand has no objects for (a quick combat: the sound manager, loadIcons' pictures,
// the input queue, the chat manager's timeouts).
void __fastcall OpenStub0(void*, void*) {}
void __fastcall OpenStub1(void*, void*, int) {}

// Coverage round 28: a visible network open (a network game, both sides human, the attacker's player with the quick
// combat word on and the defender's off: isQuickCombat false, open's inlined copies GOG 0x462ad6 / 0x462ce6 /
// 0x462e97 / 0x462f61). The image's visible calls are recorded or stubbed (the sound manager, the window manager's
// fade, update and add, TCombatWindow's constructor and its widgets, the menu, the pointer, the music); the window is a
// block of the image's heap with a vtable of stubs. Ours runs the same open with a view that records its steps.
std::vector<std::string> g_visibleTrace;
uint64_t __fastcall VisiblePlaySample(const char* name, void*) {  // soundManager::loadPlaySample GOG 0x59a470
    g_visibleTrace.push_back(std::string("sample ") + (name ? name : "(null)"));
    return 0;
}
void __fastcall VisibleFade(void*, void*, int a, int b, int c) {  // heroWindowManager fade GOG 0x602c50
    g_visibleTrace.push_back("fade " + std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(c));
}
void __fastcall VisibleWindowStub3(void*, void*, int, int, int) {}  // the window's vtable +0x14 (redraw)
void* g_visibleVtable[16] = {};
void* g_visibleBar = g_visibleVtable;  // the window's +0x70 (the bar getControl redraws): an object of stubs
void* __fastcall VisibleWindowCtor(void* self, void*, int tactics) {  // TCombatWindow::TCombatWindow GOG 0x4721d0
    g_visibleTrace.push_back("window " + std::to_string(tactics & 0xff));
    *reinterpret_cast<void**>(self) = g_visibleVtable;
    *reinterpret_cast<void**>(static_cast<uint8_t*>(self) + 0x70) = &g_visibleBar;
    return self;
}
int __fastcall VisibleAddWindow(void*, void*, int, int, int) {  // heroWindowManager::addWindow GOG 0x6023b0
    g_visibleTrace.push_back("addWindow");
    return 0;
}
void __fastcall VisibleWidgetStatus(void*, void*, int id, int status) {  // widgetSetStatus GOG 0x5feed0
    g_visibleTrace.push_back("widgetStatus " + std::to_string(id) + " " + std::to_string(status));
}
void __fastcall VisibleMessage(void*, void*, const char* text, int keep, int priority) {  // combatMessage GOG 0x472e90
    g_visibleTrace.push_back(std::string("message ") + (text ? text : "(null)") + " " + std::to_string(keep & 0xff) +
                             " " + std::to_string(priority & 0xff));
}
void __fastcall VisibleStub0(void*, void*) {}
uint32_t __fastcall VisibleTime(void*, void*) { return 0; }  // GameTime::get GOG 0x4f82e0: ours' view time
void __fastcall VisibleStub1(void*, void*, int) {}
void __fastcall VisibleStub2(void*, void*, int, int) {}
void __fastcall VisibleStub4(void*, void*, int, int, int, int) {}
void __fastcall VisibleWaitSample(int, void*, uint32_t, uint32_t) {}  // waitEndSample GOG 0x59a4c0
void __fastcall VisibleMusic(void*, void*, const char* name, int, int) {  // soundManager::startMP3 GOG 0x59acb0
    g_visibleTrace.push_back(std::string("music ") + (name ? name : "(null)"));
}
// Ours: the view of the visible open (every other step draws nothing).
class OpenView : public h3::combat::BattleView {
public:
    std::vector<std::string>* trace = &g_visibleTrace;
    const char* sampleFormat = "";
    const char* musicFormat = "";
    bool SetupAnimation(h3::combat::StackRef) override { return true; }
    bool PlayAnimation(h3::combat::StackRef, int32_t, int32_t, int32_t) override { return true; }
    int32_t SequenceFrames(h3::combat::StackRef, int32_t) override { return 0; }
    bool ValidSequence(h3::combat::StackRef, int32_t) override { return false; }
    void DrawFrame(bool, bool, bool, int32_t, bool, bool) override {}
    void NullExtent() override {}
    void StepStart() override {}
    void PlaySample(h3::combat::StackRef, int32_t) override {}
    void StopSample(h3::combat::StackRef, int32_t) override {}
    void WaitSample(h3::combat::StackRef, int32_t) override {}
    bool HasSample(h3::combat::StackRef, int32_t) override { return false; }
    void Delay(int32_t) override {}
    uint32_t Time() override { return 0; }  // the hidden stand's loop.now (the image's times are copied after)
    void ComputeMaxExtent() override {}
    float SpeedMod() override { return 1.0f; }
    void DoorFrames(bool, int32_t*) override {}
    h3::combat::CombatSearch* SearchArray() override { return nullptr; }
    bool FlyFrames(h3::combat::StackRef, int32_t) override { return true; }
    void Message(const std::string& text, bool keep, bool priority) override {
        trace->push_back("message " + text + " " + std::to_string(int(keep)) + " " + std::to_string(int(priority)));
    }
    void DamageMessage(const std::string&, int32_t, int32_t, h3::combat::StackRef, int32_t) override {}
    void SpellDamageMessage(h3::combat::StackRef, int32_t, int32_t) override {}
    // The game's texts (a visible open's artifact casts name the artifact and the spell: H3_FULL's Armor of the
    // Damned casts in network opens).
    std::string GeneralText(int32_t line) override {
        const char* t = h3::ui::screens::TextLine(db->texts, h3::game::TextFileId::General, line);
        return t ? t : "";
    }
    std::string ArtifactName(int32_t artifact) override {
        return artifact >= 0 && size_t(artifact) < db->artifacts.size() ? db->artifacts[size_t(artifact)].name : std::string();
    }
    bool SpellEffect(int32_t, h3::combat::StackRef, int32_t, bool) override { return true; }
    bool SpellEffectAtHex(int32_t, int32_t, int32_t, bool) override { return true; }
    bool AnimateMissile(h3::combat::StackRef, h3::combat::StackRef, h3::Random&) override { return true; }
    // army::getName, the spell's name (the game's texts, as the combat screen's view).
    const h3::game::GameDatabase* db = nullptr;
    const h3::combat::Battle* battle = nullptr;
    std::string StackName(h3::combat::StackRef r, int32_t count) override {
        const h3::combat::BattleStack& st = battle->At(r);
        if (st.type < 0 || size_t(st.type) >= db->creatures.size()) return {};
        const h3::game::CreatureInfo& c = db->creatures[size_t(st.type)];
        return (count < 0 ? st.count : count) == 1 ? c.nameSingular : c.namePlural;
    }
    std::string SpellName(int32_t spell) override {
        return spell >= 0 && size_t(spell) < db->spells.size() ? db->spells[size_t(spell)].name : std::string();
    }
    std::string MoatName(int32_t) override { return {}; }
    // loadPlaySample, recorded as the image's stub records it (a wraith's mana drain at a visible network open).
    int32_t PlaySound(const std::string& name) override {
        trace->push_back("sample " + name);
        return -1;
    }
    void WaitSound(int32_t) override {}
    void LaunchSound(const std::string&) override {}
    std::string SpellSound(int32_t) override { return {}; }
    bool PowFrames(int32_t, bool) override { return true; }
    bool PowSettle(bool) override { return true; }
    bool ResurrectFrames(h3::combat::StackRef, int32_t) override { return true; }
    void BattleOpening(int32_t sample) override {
        char name[64];
        std::snprintf(name, sizeof name, sampleFormat, sample);
        trace->push_back(std::string("sample ") + name);
    }
    void BattleOpened(int32_t music) override {
        char name[64];
        std::snprintf(name, sizeof name, musicFormat, music);
        trace->push_back(std::string("music ") + name);
    }
};

std::string CString(uint32_t p) { return p ? std::string(reinterpret_cast<const char*>(uintptr_t(p))) : "(null)"; }

// The name getBackgroundName chose for a background code.
std::string BackgroundName(int32_t code) {
    if (code >= kSiegeBackground && code < kSiegeBackground + 9)
        return CString(At<uint32_t>(kSiegeNames)[code - kSiegeBackground]);
    if (code >= kMagicBackground && code < kMagicBackground + 10)
        return CString(At<uint32_t>(kMagicNames)[code - kMagicBackground]);
    if (code == kBoatBackground) return "CmBkBoat.pcx";
    if (code == kDeckBackground) return "CmBkDeck.pcx";
    if (code == kBeachBackground) return "CmBkBch.pcx";
    if (code >= 0 && code < 30) return CString(At<uint32_t>(kTerrainNames)[code]);
    return "?";
}

}  // namespace

// The start of a battle (h3/combat/battle_start), ours against the image's: combatManager::setupCombat on a random
// adventure map cell (terrain, beach, mines, shipwrecks, garrisons, special grounds, trees around, underground) with
// random heroes (boats, Tactics, formations, town bonuses), army groups and a town (fort, citadel, castle of every
// type), then open's battle part: initializeArchers, initNonVisualVars (the grid, the deployment, the war machines and
// arrow towers), setupAndLoadObstacles (walls, the Tower's moat mines, two boats, the random obstacles), the tactics
// decision, updateArmyLuckAndMorale, resetCycleTimers and nextArmy(false). A part of the battles then runs to its end
// (combatManager::main, up to 300 steps, auto-resolved after round 30, and doVictory). The combat manager, the
// obstacles, the heroes, the globals and the RNG must match.
// mode: 0 the random battles (Diff_CombatStart), 1 oor-battle's stream (Diff_OorBattle_HiddenBattles), 2 oor-close-siege's
// stream (Diff_OorSiege_HiddenBattles).
void CombatStartRun(int mode) {
    const bool oorOnly = mode != 0;
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    CHECK(av.ok);
    StartConstants k;
    if (!LoadStartConstants(s.exe, ref::ExeFor<StartExeData>(), k)) {
        test::Fail(__FILE__, __LINE__, "start constants");
        return;
    }
    // The rows past the wall and archer tables (a town type outside 0..8): the model is the GOG exe's.
    if (Gog()) CHECK(LoadOorSiegeRows(s.exe, k));
    PathConstants pk;
    CHECK(LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk));
    CHECK(ref::CallFast<uint8_t>(kLoadWalls) == 1);
    CHECK(ref::CallFast<uint8_t>(ref::Addr{0x4d74b0, 0x4d71c0}) == 1);  // the ballistics (the catapult)
    for (ref::Addr init : {ref::Addr{0x4e6850, 0x4e6530}, ref::Addr{0x4e69d0, 0x4e66b0}})
        CHECK(ref::CallFast<uint8_t>(init) == 1);  // the hero and class tables (level-ups)
    h3::game::HeroLevelConstants levelConsts;
    CHECK(h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts));
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    uint8_t* retreatedG = At<uint8_t>(kRetreated);
    uint8_t* surrenderedG = At<uint8_t>(kSurrendered);
    uint8_t* goSoloG = At<uint8_t>(ref::Addr{0x691259, 0x690279});
    uint32_t* soundSlot = At<uint32_t>(ref::Addr{0x699414, 0x69843c});
    uint32_t* mouseSlot = At<uint32_t>(ref::Addr{0x6992b0, 0x6982d8});
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    int32_t* mapSize = At<int32_t>(h3mtest::a::kMapSize);
    const uint32_t saved[8] = {*goSoloG,  *soundSlot,  *mouseSlot, *advSlot, *pfSlot, uint32_t(mapSize[0]),
                               uint32_t(mapSize[1]), *At<uint32_t>(kCombatSeed)};
    *goSoloG = 1;
    *soundSlot = uint32_t(uintptr_t(ImageNew(0x200)));
    uint8_t* mouse = ImageNew(0x100);
    Put32(mouse + 0x68, 1000000);
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mouse + 0x78));
    *mouseSlot = uint32_t(uintptr_t(mouse));
    uint8_t* sa = ImageNew(0x100);
    uint8_t* searchCells = SearchCells();
    uint8_t* searchMoat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(searchCells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(searchMoat)));
    *pfSlot = uint32_t(uintptr_t(sa));
    uint8_t* g = s.Game();
    std::vector<uint8_t> savedGame(g + kVictory, g + ca::kPlayers + 8 * ca::kPlayerSize);
    const std::vector<uint8_t> savedMines(g + kMines, g + kMines + 16);
    const uint32_t savedTowns = U32At(g + ca::kTowns);
    const uint8_t savedDifficulty = g[kGameDifficulty];
    std::memset(g + 0x4e658, 0, 28);  // no banned skills
    g[0x1f86c + 0x0b] = 0;            // no level limit
    const std::array<uint8_t, 28> banned{};
    // The full map: the templates and objects the cells draw, the cells themselves.
    uint8_t* fm = g + h3mtest::o::kFullMap;
    const std::vector<uint8_t> savedFm(fm, fm + 0x100);
    h3::map::MapObjects objects;
    for (size_t q = 0; q < kGroundCount; ++q) {
        h3::map::ObjectTemplate t;
        t.type = kGrounds[q];
        objects.templates.push_back(t);
        h3::map::MapObject o;
        o.templateIndex = uint16_t(q);
        objects.objects.push_back(o);
    }
    h3mtest::SetTemplates(fm, objects.templates);
    uint8_t* objs = ImageNew(12 * kGroundCount + 4);
    for (size_t q = 0; q < kGroundCount; ++q) Put16(objs + 12 * q + 8, uint16_t(q));
    Put32(fm + 0x14, uint32_t(uintptr_t(objs)));
    Put32(fm + 0x18, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    Put32(fm + 0x1c, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    uint8_t* adv = ImageNew(0x400);
    Put32(adv + 0x5c, uint32_t(uintptr_t(fm)));
    *advSlot = uint32_t(uintptr_t(adv));
    const uint32_t kSprites = 0x5404;
    uint8_t* heroSprites[2] = {ImageNew(0x400), ImageNew(0x400)};
    h3::game::HeroLevelWorld outsideLev;
    OutsideSetup outside(s, outsideLev);
    // One battle in three is opened by the image's whole combatManager::open GOG 0x462a20 (a quick combat; half of
    // them a network game, where isQuickCombat reads the two players' quick-combat words) instead of its parts.
    const ref::Addr kOpen = {0x462600, 0x462bb0};  // thiscall cm::open(priority) -> int
    std::vector<std::unique_ptr<human_stand::EntryPatch>> openPatches;
    for (const std::pair<ref::Addr, const void*>& st : {
             std::pair<ref::Addr, const void*>{{0x59a090, 0}, reinterpret_cast<const void*>(&OpenStub1)},  // stopAllSamples
             {{0x462f50, 0}, reinterpret_cast<const void*>(&OpenStub0)},                                   // loadIcons
             {{0x4ec640, 0}, reinterpret_cast<const void*>(&OpenStub0)},                                   // inputManager::flush
             {{0x554450, 0}, reinterpret_cast<const void*>(&OpenStub0)},                                   // pauseTimeOuts
             {{0x554460, 0}, reinterpret_cast<const void*>(&OpenStub0)}})                                  // resumeTimeOuts
        if (Eng()) openPatches.push_back(std::make_unique<human_stand::EntryPatch>(st.first, st.second));
    uint32_t* mouseHexOption = At<uint32_t>(ref::Addr{0x698810, 0});  // g_config.m_showCombatMouseHex
    const uint32_t savedMouseHex = Eng() ? *mouseHexOption : 0;
    int opened3 = 0, openedNet = 0, visibleOpens = 0, visibleTactics = 0, visibleDrains = 0, drainLongNames = 0;
    Counter openFields;
    std::mt19937 r(31337);
    h3::Random rng;
    std::mt19937 menuR(5150);  // the menu commands' own stream (menubar)
    Counter menuCheck;
    int menuRefused = 0;
    std::array<int, 7> menuRan{};
    Counter start, startRng, globals, loopWorld, loopRng;
    int refused = 0, loopRefused = 0, sieges[4] = {}, towerMines = 0, boats = 0, large = 0, obstacles = 0;
    int tactics = 0, surroundedN = 0, grouped = 0, onBoatsN = 0, underground = 0, mineGround = 0, beach = 0;
    int magic = 0, garrison = 0, machines = 0, deployed = 0, ran = 0, ranTactics = 0, ended = 0, autoResolved = 0, steps = 0;
    int refusedAt[3] = {}, refusedStage[6] = {};  // the run's refusals at its first, second, later step
    std::set<int32_t> backgrounds;
    // oor-battle (oorOnly, Diff_OorBattle_HiddenBattles): battles on cursed ground with stacks of a creature type outside
    // 0..150 (a hacked army's slot; -596 the most) run to their end, instead of the random battles.
    // oor-close-siege (mode 2): a town whose type byte is outside 0..8 (a hacked map or save): a fort with static wall
    // rows (OorRead::Runs; their battles run to the end), any such type without a fort (town::getNativeTerrain's words
    // around the table), and the other rows (ours refuses: where the original faults or reads run-time memory).
    const int baseCases = oorOnly ? 0 : test::Cases(2400), oorCases = oorOnly ? test::Cases(mode == 2 ? 480 : 960) : 0;
    std::vector<int8_t> runsTypes;
    for (int t = -128; t < 128; ++t) {
        const OorSiegeRow& row = k.oorSiege[size_t(t + 128)];
        if ((t < 0 || t > 8) && row.icons == OorRead::Runs && row.hitPointsKnown) runsTypes.push_back(int8_t(t));
    }
    if (mode == 2 && runsTypes.empty()) SKIP("no out-of-range siege rows (GOG only)");
    std::mt19937 townR(9);
    std::vector<int32_t> heroRunsClasses;  // classes outside 0..17 whose picture read runs for both sexes
    if (mode == 2)
        for (int32_t cls = -2000; cls < 2000; ++cls)
            if ((cls < 0 || cls > 17) && HeroSpriteRead(k, cls, -1).read == OorRead::Runs) heroRunsClasses.push_back(cls);
    int townStarts = 0, townFort = 0, townNoFort = 0, townFaults = 0, townUnknown = 0, townRan = 0, townEnded = 0;
    std::set<int> townTypesRun;
    std::mt19937 oorR(596);
    int oorStarts = 0, oorRefused = 0, oorRan = 0, oorEnded = 0, oorSteps = 0, oor596 = 0;
    for (int it = 0; it < baseCases + oorCases; ++it) {
        const bool oor = it >= baseCases;
        if (std::getenv("H3_START_TRACE")) {
            std::fprintf(stderr, "  [start] it %d\n", it);
            std::fflush(stderr);
        }
        const int32_t mapKind = int32_t(r() % 3);
        Put32(g + ca::kMapKind, uint32_t(mapKind));
        const int32_t difficulty = int32_t(r() % 5);
        g[kGameDifficulty] = uint8_t(difficulty);
        // The map around the battle.
        h3::map::MapBody m;
        m.size = kMapSize;
        m.underground = uint8_t(r() % 3 == 0);
        const int levels = m.underground ? 2 : 1;
        m.cells.resize(size_t(levels * kMapSize * kMapSize));
        std::vector<MineInfo> mines(4);
        for (MineInfo& mi : mines) {
            mi.type = uint8_t(r() % 8);
            mi.abandoned = uint8_t(r() % 4 == 0);
        }
        for (h3::map::MapCell& c : m.cells) {
            c.objectType = kCellTypes[r() % (sizeof kCellTypes / sizeof kCellTypes[0])];
            c.objectSubtype = int16_t(r() % 3);
            c.setup = c.objectType == 0x35 ? uint32_t(r() % mines.size()) : uint32_t(r() % 1000);
            c.terrain = uint8_t(r() % 9);
            c.flags = uint16_t((r() % 2 ? 0x1000 : 0) | (r() % 5 == 0 ? 0x200 : 0) | (r() & 0x0c3f));
            if (r() % 4 == 0) c.draws.push_back({uint16_t(r() % kGroundCount), 0, 0});
        }
        std::vector<uint8_t> imageCells(m.cells.size() * 0x26 + 4, 0);
        std::vector<std::vector<uint8_t>> draws(m.cells.size());
        for (size_t q = 0; q < m.cells.size(); ++q) ToImageCell(m.cells[q], imageCells.data() + q * 0x26, draws[q]);
        Put32(fm + 0xd0, uint32_t(uintptr_t(imageCells.data())));
        Put32(fm + 0xd4, kMapSize);
        mapSize[0] = mapSize[1] = kMapSize;
        std::vector<uint8_t> imageMines(mines.size() * 0x40 + 4, 0);
        for (size_t q = 0; q < mines.size(); ++q) {
            imageMines[q * 0x40 + 1] = mines[q].type;
            imageMines[q * 0x40 + 2] = mines[q].abandoned;
        }
        Put32(g + kMines + 4, uint32_t(uintptr_t(imageMines.data())));
        Put32(g + kMines + 8, uint32_t(uintptr_t(imageMines.data() + mines.size() * 0x40)));
        Put32(g + kMines + 12, uint32_t(uintptr_t(imageMines.data() + mines.size() * 0x40)));
        const int32_t px = int32_t(r() % kMapSize), py = int32_t(r() % kMapSize), pz = int32_t(r() % levels);
        if (oor && mode == 1) {  // the battle's cell: cursed ground (its drawn template 0x15), no beach, not a mine
            const size_t q = (size_t(pz) * kMapSize + size_t(py)) * kMapSize + size_t(px);
            h3::map::MapCell& cell = m.cells[q];
            cell.objectType = 0;
            cell.flags = uint16_t(cell.flags & ~0x1200);
            cell.draws.clear();
            cell.draws.push_back({0, 0, 0});
            std::fill(imageCells.begin() + std::ptrdiff_t(q * 0x26), imageCells.begin() + std::ptrdiff_t(q * 0x26 + 0x26),
                      uint8_t(0));
            draws[q].clear();
            ToImageCell(cell, imageCells.data() + q * 0x26, draws[q]);
        }
        const std::vector<HeroState> noHeroes;
        const std::optional<BattleSite> site = SiteAt(m, objects, noHeroes, &mines, kMapSize, kMapSize, px, py, pz);
        if (!site) {
            ++refused;
            continue;
        }
        // The previous battle left the combat manager as it was (no obstacles, no sounds loaded).
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.obstacles.clear();
        for (int sd = 0; sd < 2; ++sd)
            for (BattleStack& st : b.stacks[size_t(sd)]) {
                for (uint32_t& h : st.resources) h = 0;
                SetFidget(st, r() % 3 ? int32_t(r() % 200) : 0);
            }
        b.field.hidden = true;
        // The heroes, their owner and the players.
        const int8_t owner = int8_t(r() % 8);
        for (int q = 0; q < 2; ++q) {
            HeroState& h = w.heroes[q];
            h.owner = owner;
            h.flags = r() % 6 == 0 ? 0x40000u : 0u;
            h.unk48 = uint8_t(r() % 4);  // the formation (bit 0 tight, bit 1 tactics placement)
            h.secSkill[19] = int8_t(r() % 3 == 0 ? r() % 4 : 0);  // Tactics
            if (it % 6 == 0) h.secSkill[19] = 0;  // half the battles run to the end have no tactics phase
            if (r() % 2) {
                h.bodyArtifacts[17] = {0, -1};
                h.spellPoints = int16_t(r() % 60);
            }
            for (h3::game::HeroArtifact& a : h.bodyArtifacts)
                if (a.id >= int32_t(s.db.artifacts.size())) a.id = -1;
            for (int slot = 13; slot <= 16; ++slot)  // the war machines
                h.bodyArtifacts[slot] = {r() % 2 ? 3 + slot - 12 : -1, -1};
            for (h3::game::HeroArtifact& a : h.backpack) a = {-1, -1};
            h.experience = int32_t(r() % 3 ? r() % 5000 : r() % 3000000);
            // The class: one of the 18 (RandomHero's bytes give any int32; loadIcons reads the hero picture by it, in a
            // quick combat too - oor-close-siege's HeroSpriteRead). Mode 2: one hero in four of a class past the rows
            // whose picture the model knows (a town 0..8's, or a name of the exe's data).
            h.heroClass = int32_t(uint32_t(h.heroClass) % 18);
            if (mode == 2 && !heroRunsClasses.empty() && townR() % 4 == 0)
                h.heroClass = heroRunsClasses[townR() % heroRunsClasses.size()];
        }
        w.hasHero[0] = true;
        w.hasHero[1] = r() % 3 != 0;
        const int32_t pickedRight = r() % 4 ? int32_t(owner) : -1;
        // Coverage round 28: one network open in two (it % 12 == 10) is a visible one - the defender's hero belongs to
        // the next player, both players human, the attacker's quick-combat word on and the defender's off.
        const bool visibleNet = Eng() && it % 12 == 10 && pickedRight >= 0 && !oor;
        const int32_t rightPlayer = visibleNet ? int32_t((owner + 1) % 8) : pickedRight;
        StartInputs in;
        in.start = &k;
        in.walls = &s.db.walls;
        in.heroes = {&w.heroes[0], w.hasHero[1] ? &w.heroes[1] : nullptr};
        in.rightPlayer = rightPlayer;
        in.site = *site;
        in.x = int32_t(r() % 200);
        in.y = int32_t(r() % 200);
        in.seed = int32_t(r());
        in.surrounded = r() % 10 == 0;
        for (int sd = 0; sd < 2; ++sd)
            for (int q = 0; q < 7; ++q) {
                in.groupTypes[size_t(sd)][size_t(q)] = r() % 3 ? int32_t(r() % 145) : -1;
                in.groupCounts[size_t(sd)][size_t(q)] = int32_t(1 + r() % (r() % 4 ? 30 : 500));
            }
        // oor-hero-names (a stream of its own): one visible network open in two has wraiths in every slot and heroes
        // with mana, so the first turn drains the other hero's mana and the log names it. RandomHero's names are
        // random bytes: most have no NUL in their 13 bytes and the image's sprintf runs on into the class field.
        static std::mt19937 drainR(0xd4a1u);
        if (visibleNet && drainR() % 2 == 0) {
            for (int sd = 0; sd < 2; ++sd)
                for (int q = 0; q < 7; ++q)
                    if (in.groupTypes[size_t(sd)][size_t(q)] != -1) in.groupTypes[size_t(sd)][size_t(q)] = 61;  // wraith
            for (HeroState& h : w.heroes)
                if (h.spellPoints <= 0) h.spellPoints = int16_t(1 + drainR() % 30);
        }
        if (oor && mode == 1) {  // one to three slots of a type outside the table, 1..300 troops (more wraps -596's hit points)
            static const int32_t kOutside[] = {-596, -596, -596, -596, -1849, -595, -597, -1, -2, 150, 151, 160,
                                               181, 182, 555, 556, 603, 0x7fff, -0x8000};
            for (int n = int(1 + oorR() % 3); n > 0; --n) {
                const size_t sd = oorR() % 2, q = oorR() % 7;
                in.groupTypes[sd][q] = kOutside[oorR() % (sizeof kOutside / sizeof kOutside[0])];
                in.groupCounts[sd][q] = int32_t(1 + oorR() % 300);
            }
            for (int sd = 0; sd < 2; ++sd)
                for (int q = 0; q < 7; ++q) oor596 += in.groupTypes[size_t(sd)][size_t(q)] == -596;
        }
        // The players (no heroes: aiGetValueOfArtifact values every artifact 10; the towns hold no garrison hero).
        constexpr int kTownCount = 6;
        uint8_t* towns = ImageNew(kTownCount * ca::kPlayerSize);
        uint64_t full[kTownCount];
        for (int t = 0; t < kTownCount; ++t) {
            towns[t * ca::kPlayerSize + 4] = uint8_t(r() % 9);
            Put32(towns + t * ca::kPlayerSize + 0xc, uint32_t(-1));
            full[t] = (uint64_t(r()) << 32 | r()) & ~((1ull << 5) | (1ull << 17));
            if (r() % 4) full[t] |= 1ull << 5;
            if (r() % 2) full[t] |= 1ull << 17;
            std::memcpy(towns + t * ca::kPlayerSize + 0x158, &full[t], 8);
        }
        const int defending = int(r() % kTownCount);
        StartTown town;
        const bool hasTown = r() % 3 == 0 || mode == 2;
        uint8_t* imageTown = towns + defending * ca::kPlayerSize;
        uint32_t townFortPick = 4;  // mode 2: the fort its type is drawn with
        if (mode == 2) {
            const uint32_t kind = townR() % 8;
            int type;
            if (kind < 4) {  // a static wall row: a fort (a citadel or castle reads the archer rows: refused)
                type = runsTypes[townR() % runsTypes.size()];
                townFortPick = kind == 3 ? 2 + townR() % 2 : 1;
            } else {
                do type = int(townR() % 256) - 128;
                while (type >= 0 && type <= 8);
                townFortPick = kind < 7 ? 0 : 1 + townR() % 3;  // mostly no fort: getNativeTerrain only
            }
            towns[defending * ca::kPlayerSize + 4] = uint8_t(int8_t(type));
        }
        if (hasTown) {
            town.type = int8_t(towns[defending * ca::kPlayerSize + 4]);
            uint32_t fort = r() % 4;  // none, fort, citadel, castle
            if (townFortPick < 4) fort = townFortPick;
            town.built = (uint64_t(r()) << 32 | r()) & ~(7ull << 7);
            if (fort) town.built |= 1ull << (6 + fort);
            town.built2 = full[defending];
            town.legal = uint64_t(r()) << 32 | r();
            std::memcpy(imageTown + 0x150, &town.built, 8);
            std::memcpy(imageTown + 0x160, &town.legal, 8);
            in.town = &town;
        }
        RetreatWorld rw;
        rw.difficulty = difficulty;
        rw.victoryType = int8_t(r() % 8 == 0 ? 5 : r() % 10);
        rw.victoryHeroId = r() % 2 ? w.heroes[0].id : int32_t(r() % 156);
        rw.playerId = 0;
        rw.defendingBuilt = full[defending];
        // human players (the tight formation; their stacks fight automatically)
        const bool humans = (r() % 4 == 0 || visibleNet) && !oor;
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = g + ca::kPlayers + p * ca::kPlayerSize;
            pe[1] = 0;
            pe[0xe2] = uint8_t(humans && (p == owner || (visibleNet && p == rightPlayer)));
            pe[0xe1] = uint8_t(r() % 2);
            in.players[size_t(p)].human = pe[0xe2];
            in.players[size_t(p)].localHuman = uint8_t(pe[0xe2] && pe[0xe1]);
            const int n = p == owner ? int(1 + r() % 3) : int(r() % 4);
            pe[0x3e] = uint8_t(n);
            // The battle's player has no empty town entry: player::hasGivenArtifact (Angelic Alliance) would read a
            // null town.
            for (int t = 0; t < n; ++t)
                pe[0x40 + t] = uint8_t(r() % 40 == 0 && p != owner ? -1 : int(r() % kTownCount));
            Put32(pe + 0xb4, uint32_t(r() % 3 ? r() % 200000 : r() % 20000));
            if (p == owner) {
                rw.gold = int32_t(U32At(pe + 0xb4));
                for (int t = 0; t < n; ++t) {
                    const int8_t id = int8_t(pe[0x40 + t]);
                    RetreatWorld::Town tn;
                    tn.exists = id >= 0;
                    if (id >= 0) {
                        tn.built = full[id];
                        tn.defending = hasTown && id == defending;
                    }
                    rw.towns.push_back(tn);
                }
            }
        }
        g[kVictory] = uint8_t(rw.victoryType);
        Put32(g + kVictory + 0x34, uint32_t(rw.victoryHeroId));
        Put32(g + ca::kTowns, uint32_t(uintptr_t(towns)));
        av.Read(g);  // aiGetValueOfArtifact: our port on the image's state (the players have no heroes: 10)
        rw.artifactValue = [&](const h3::game::HeroArtifact& art, int32_t player) { return av.Value(art, player); };
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = mapKind;
        for (int t = 0; t < kTownCount; ++t) {
            TownBuildings tb;
            tb.type = towns[t * ca::kPlayerSize + 4];
            std::memcpy(tb.built2, &full[t], 8);
            lw.towns.push_back(tb);
        }
        for (int p = 0; p < 8; ++p) {
            const uint8_t* pe = g + ca::kPlayers + p * ca::kPlayerSize;
            lw.players[size_t(p)].townsCount = int8_t(pe[0x3e]);
            for (int t = 0; t < 48; ++t) lw.players[size_t(p)].towns[t] = int8_t(pe[0x40 + t]);
        }
        TownBuildings defendingTown;
        if (hasTown) {
            defendingTown.type = uint8_t(town.type);
            std::memcpy(defendingTown.built, &town.built, 8);
            std::memcpy(defendingTown.built2, &town.built2, 8);
            lw.towns[size_t(defending)] = defendingTown;
        }
        // The image: the previous battle, the Eagle Eye sets (with spells to clear), the heroes' sprites.
        b.field.heroes = {&w.heroes[0], w.hasHero[1] ? &w.heroes[1] : nullptr};
        WriteWorld(s, w);
        for (int q = 0; q < 2; ++q) {
            uint8_t* set = s.cm + 0x545c + 0x10 * q;
            ref::CallThis<void*>(kSetCtor, Vp(set));
            for (int n = int(r() % 3); n > 0; --n) {
                const int32_t spell = int32_t(r() % 70);
                uint8_t outPair[8];
                ref::CallThis<void*>(kSetInsert, Vp(set), Vp(outPair), &spell);
            }
            Put32(s.cm + kSprites + 4 * q, uint32_t(uintptr_t(heroSprites[q])));
        }
        uint8_t* groups[2] = {ImageNew(0x38), ImageNew(0x38)};
        for (int q = 0; q < 2; ++q)
            for (int i = 0; i < 7; ++i) {
                Put32(groups[q] + 4 * i, uint32_t(in.groupTypes[size_t(q)][size_t(i)]));
                Put32(groups[q] + 0x1c + 4 * i, uint32_t(in.groupCounts[size_t(q)][size_t(i)]));
            }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        // Ours.
        World ours = w;
        for (std::set<int32_t>& e : ours.b.eagleEye) e.clear();  // (the image's sets are cleared too)
        CombatContext c = s.Context(ours.b.field, mapKind);
        c.now = kNowSentinel;
        CombatSearch search;
        LoopInputs loop;
        loop.heroes = {&ours.heroes[0], ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        loop.search = &search;
        loop.retreat = &rw;
        loop.path = &pk;
        loop.ballistics = &s.db.ballistics;
        loop.now = 0;
        loop.luckWorld = &lw;
        loop.town = hasTown ? &defendingTown : nullptr;
        AiTown aiTown{hasTown ? town.built : 0};
        loop.cellSpecial = site->specialTerrain;
        loop.aiTown = hasTown ? &aiTown : nullptr;
        LoopCounters counters;
        loop.trace = &counters;
        std::array<int32_t, 8> gold{};  // a surrender pays between the players
        for (int p = 0; p < 8; ++p) gold[size_t(p)] = int32_t(U32At(g + ca::kPlayers + p * ca::kPlayerSize + 0xb4));
        loop.gold = &gold;
        StartInputs ourIn = in;
        ourIn.heroes = {&ours.heroes[0], ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        for (int q = 0; q < kHexCount * 0x1e; ++q) searchCells[q] = uint8_t(r());
        for (int q = 0; q < 256; ++q) searchMoat[q] = uint8_t(r() % 2);
        Seed(rng, r());
        StartGlobals globalsOurs;
        StartTrace trace;
        const std::optional<bool> set = SetupCombat(ours.b, ourIn, c, rng, globalsOurs);
        std::optional<bool> opened;
        // The visible network open (visibleNet): isQuickCombat from the two players' words (the attacker's on, the
        // defender's off), the view recording its steps; the battle is hidden again after the open.
        OpenView openView;
        bool oursShown = false;
        g_visibleTrace.clear();
        if (set && visibleNet) {
            h3::combat::HiddenBattleInput hi;
            hi.network = 1;
            hi.notAi[0] = ours.b.notAi[0];
            hi.notAi[1] = ours.b.notAi[1];
            hi.playerFlag[0] = 1;
            hi.playerFlag[1] = 0;
            hi.quickCombat = 1;
            ours.b.field.hidden = h3::combat::IsHiddenBattle(hi);
            oursShown = !ours.b.field.hidden;
            if (oursShown) {
                openView.sampleFormat = At<const char>(ref::Addr{0x66fee8, 0});
                openView.musicFormat = At<const char>(ref::Addr{0x66fedc, 0});
                openView.db = &s.db;
                openView.battle = &ours.b;
                ours.b.view = &openView;
            }
        }
#ifdef H3_HD_STAND
        // The HD stand's mod asks game::isMultiplayer through the image's g_remoteOn (mod::MultiplayerProbe): during
        // our open it holds what the image's network open below gets.
        *At<uint32_t>(ca::kNetwork) = Eng() && it % 6 == 4 && rightPlayer >= 0 ? 1u : 0u;
#endif
        if (set) opened = OpenBattle(ours.b, ourIn, loop, c, rng, globalsOurs, &trace);
#ifdef H3_HD_STAND
        *At<uint32_t>(ca::kNetwork) = 0;
#endif
        const std::vector<std::string> oursVisible = g_visibleTrace;
        ours.b.view = nullptr;
        ours.b.field.hidden = true;
        oorStarts += oor;
        if (mode == 2) {
            ++townStarts;
            townFort += ours.b.field.siege > 0;
            townNoFort += ours.b.field.siege == 0;
        }
        if (!opened && mode == 2 && set) {
            // The model's verdict for the row (Diff_OorCombat_SiegeTownTypes checks it against the image's loadIcons
            // and initializeArchers): a refusal at the open is a fault of the original or an unknown read.
            const OorSiegeRow& row = k.oorSiege[size_t(town.type + 128)];
            const OorRead read = ours.b.field.siege < 2 || row.icons != OorRead::Runs ? row.icons : row.archers;
            const bool atOpen = ours.b.field.siege > 0 && (town.type < 0 || town.type > 8) && read != OorRead::Runs;
            if (atOpen) {
                start.Check((read == OorRead::Faults) == (globalsOurs.originalFaults != 0),
                            "oor siege it " + Str(it) + " type " + Str(town.type) + ": the fault flag");
                townFaults += read == OorRead::Faults;
                townUnknown += read == OorRead::Unknown;
            }
        }
        if (!opened) {
            ++refused;
            oorRefused += oor;
            ++refusedStage[set ? trace.stage : 0];
            continue;
        }
        // The image's. setupCombat asks playerData::hasGivenArtifact (the Angelic Alliance) of both players: it walks
        // the player's heroes (+0x01 count, +0x08 ids) and towns (+0x3e count, +0x40 ids) in the image's game, which
        // earlier tests of the process may have left with ids of their own (an H3_FULL run faulted in it). Ours gets
        // the answer as an input (StartInputs::players, false here): the image's lists are emptied for the call.
        uint8_t savedCounts[8][2] = {};
        for (int p = 0; p < 8; ++p) {
            uint8_t* pl = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            savedCounts[p][0] = pl[0x01];
            savedCounts[p][1] = pl[0x3e];
            pl[0x01] = 0;
            pl[0x3e] = 0;
        }
        const uint32_t point = (uint32_t(px) & 0x3ff) | ((uint32_t(py) & 0x3ff) << 16) | ((uint32_t(pz) & 0xf) << 26);
        ref::CallThis<void>(kSetupCombat, Vp(s.cm), point, Vp(s.heroes[0]), Vp(groups[0]), rightPlayer,
                            hasTown ? Vp(imageTown) : nullptr, w.hasHero[1] ? Vp(s.heroes[1]) : nullptr, Vp(groups[1]),
                            in.x, in.y, in.seed, uint32_t(in.surrounded));
        for (int p = 0; p < 8; ++p) {
            uint8_t* pl = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            pl[0x01] = savedCounts[p][0];
            pl[0x3e] = savedCounts[p][1];
        }
        const bool realOpen = Eng() && it % 3 == 1;
        if (realOpen) {
            const bool net = it % 6 == 4 && rightPlayer >= 0;
            const std::vector<uint8_t> preOpen = Snapshot(s);
            uint8_t* word = g + ca::kPlayers + size_t(owner) * ca::kPlayerSize + 0xe4;
            const uint32_t savedWord = U32At(word);
            if (net) Put32(word, 1);
            *At<uint32_t>(ca::kNetwork) = net ? 1u : 0u;
            *mouseHexOption = 1;
            Put32(mouse + 0x38, 0);
            // The players' placement-help flags (playerData +0x88) on every other time (cov19): with the tactics phase
            // and the placing side a local human, open tests the tutorial flag and isQuickCombat again before the help
            // dialog (GOG 0x463146..0x4631a9); a quick combat skips the dialog and leaves the flag set.
            uint8_t savedHelp[8];
            std::string od0;
            for (int p = 0; p < 8; ++p) {
                uint8_t& help = g[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0x88];
                savedHelp[p] = help;
                help = uint8_t(it % 6 == 1);
            }
            // The visible network open: the defender's player's word off, the visible calls stubbed and recorded.
            uint8_t* rightWord = g + ca::kPlayers + size_t(rightPlayer >= 0 ? rightPlayer : owner) * ca::kPlayerSize + 0xe4;
            const uint32_t savedRightWord = U32At(rightWord);
            std::unique_ptr<human_stand::Patches> visiblePatches;
            std::vector<std::unique_ptr<human_stand::EntryPatch>> visibleStubs;
            if (visibleNet) {
                Put32(rightWord, 0);
                for (void*& v : g_visibleVtable) v = reinterpret_cast<void*>(&VisibleStub0);
                g_visibleVtable[5] = reinterpret_cast<void*>(&VisibleWindowStub3);
                visiblePatches = std::make_unique<human_stand::Patches>();
                for (const std::pair<ref::Addr, const void*>& st : {
                         std::pair<ref::Addr, const void*>{{0x59a770, 0}, reinterpret_cast<const void*>(&VisiblePlaySample)},
                         {{0x603210, 0}, reinterpret_cast<const void*>(&VisibleFade)},
                         {{0x471d20, 0}, reinterpret_cast<const void*>(&VisibleWindowCtor)},
                         {{0x602970, 0}, reinterpret_cast<const void*>(&VisibleAddWindow)},
                         {{0x5ff490, 0}, reinterpret_cast<const void*>(&VisibleWidgetStatus)},
                         {{0x4f8810, 0}, reinterpret_cast<const void*>(&VisibleStub0)},      // kbChangeMenu
                         {{0x603190, 0}, reinterpret_cast<const void*>(&VisibleStub4)},      // updateScreen
                         {{0x50d7b0, 0}, reinterpret_cast<const void*>(&VisibleStub1)},      // showPointer
                         {{0x59a7c0, 0}, reinterpret_cast<const void*>(&VisibleWaitSample)},
                         {{0x59afb0, 0}, reinterpret_cast<const void*>(&VisibleMusic)},
                         {{0x472730, 0}, reinterpret_cast<const void*>(&VisibleStub0)},      // clearCombatMessages
                         {{0x43d710, 0}, reinterpret_cast<const void*>(&VisibleStub0)},      // army::loadResources
                         {{0x4729d0, 0}, reinterpret_cast<const void*>(&VisibleMessage)},
                         // getControl's (setNextArmy's) buttons: widgetEnable, widgetSetText
                         {{0x5ff520, 0}, reinterpret_cast<const void*>(&VisibleStub2)},
                         {{0x5ff400, 0}, reinterpret_cast<const void*>(&VisibleStub4)},
                         {{0x4f8970, 0}, reinterpret_cast<const void*>(&VisibleTime)}})
                    visibleStubs.push_back(std::make_unique<human_stand::EntryPatch>(st.first, st.second));
                g_visibleTrace.clear();
            }
            const int32_t result = ref::CallThis<int32_t>(kOpen, Vp(s.cm), int32_t(0x77));
            visibleStubs.clear();
            visiblePatches.reset();
            Put32(rightWord, savedRightWord);
            for (int p = 0; p < 8; ++p) {
                uint8_t& help = g[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0x88];
                if (help != uint8_t(it % 6 == 1)) od0 += "placementHelp ";
                help = savedHelp[p];
            }
            *At<uint32_t>(ca::kNetwork) = 0;
            Put32(word, savedWord);
            ++opened3;
            openedNet += net;
            // What open itself wrote: checked here, then put back as its parts leave them (the comparison below).
            std::string od = od0;
            if (result != 0) od += "result ";
            if (U32At(s.cm + 0x13300) != 1) od += "showIt ";
            if (U32At(s.cm + 0x53b8) != 0) od += "backgroundDrawn ";
            // The pow effect's sprite and spell (+0x132e8, +0x132ec) as open leaves them; a visible open that played
            // effects (artifact casts, a mana drain: compared in the visible calls below) leaves the last one's.
            if (!(visibleNet && oursShown) && (U32At(s.cm + 0x132e8) != 0 || U32At(s.cm + 0x132ec) != 0xffffffffu))
                od += "pow ";
            if (visibleNet) {
                // The visible open: the recorded calls against ours (the sample and the music by ours' view; the
                // fades, the window with the tactics flag, the placement buttons dimmed for a placing side that is
                // not a local human).
                std::vector<std::string> expect;
                if (oursShown) {
                    expect.push_back(oursVisible.size() > 0 ? oursVisible[0] : "?");
                    expect.push_back("fade 1 4 1");
                    expect.push_back("window " + Str(int(ours.b.tacticsPhase != 0)));
                    expect.push_back("addWindow");
                    if (ours.b.tacticsPhase) {
                        const int32_t placing = ours.b.playerIds[size_t(ours.b.placementDepth <= 0)];
                        const bool local = placing >= 0 && placing < 8 && in.players[size_t(placing)].localHuman;
                        if (!local) {
                            expect.push_back("widgetStatus 2009 16392");
                            expect.push_back("widgetStatus 30722 16392");
                        }
                    }
                    expect.push_back("fade 0 4 0");
                    for (size_t q = 1; q < oursVisible.size(); ++q) expect.push_back(oursVisible[q]);
                }
                // getControl's buttons (setNextArmy's, after the fade in) are not ours' open steps.
                bool faded = false;
                std::vector<std::string> imageOpen;
                for (const std::string& v : g_visibleTrace) {
                    if (faded && v.rfind("widgetStatus", 0) == 0) continue;
                    faded = faded || v == "fade 0 4 0";
                    imageOpen.push_back(v);
                }
                g_visibleTrace = imageOpen;
                if (g_visibleTrace != expect || oursVisible.size() < (oursShown ? 2u : 0u)) {
                    od += "visible calls [";
                    for (const std::string& v : g_visibleTrace) od += v + "; ";
                    od += "] ours [";
                    for (const std::string& v : expect) od += v + "; ";
                    od += "] ";
                }
                visibleOpens += oursShown;
                visibleTactics += oursShown && ours.b.tacticsPhase;
                for (const std::string& v : oursVisible)
                    if (v == "sample ManaDrai.wav") {
                        ++visibleDrains;
                        for (const HeroState& h : w.heroes) drainLongNames += !std::memchr(h.name, 0, sizeof h.name);
                        break;
                    }
                if (const uint32_t window = U32At(s.cm + 0x132fc))
                    ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(window)));
                else
                    od += "window ";
            } else if (U32At(s.cm + 0x132fc) != 0) {
                od += "window ";
            }
            if (U32At(s.cm + 0x132e0) != 0) od += "command ";
            if (U32At(s.cm + 0xc) != 0x200 || U32At(s.cm + 0x10) != 0x77 || U32At(s.cm + 0x34) != 1 ||
                std::strcmp(reinterpret_cast<const char*>(s.cm + 0x14), "combatManager") != 0)
                od += "manager ";
            for (uint32_t off : {0x4cu, 0x107u})
                for (uint32_t q = 0; q < 0xbb; ++q)
                    if (s.cm[off + q]) {
                        od += "gridShade ";
                        break;
                    }
            // A visible open restores the option before its fade in and clears the pointer's no-change flag.
            if (*mouseHexOption != (oursShown ? 1u : 0u) || globalsOurs.mouseHexCleared == oursShown)
                od += "mouseHexOption ";
            if (U32At(mouse + 0x38) != (oursShown ? 0u : 1u)) od += "noChangePointer ";
            if (*At<int32_t>(ref::Addr{0x698a68, 0}) != globalsOurs.combatActive) od += "combatActive ";
            for (uint32_t off : {0x53acu, 0x53b0u, 0x53b4u}) {  // the three saved screens: delete (the scalar deleting destructor)
                const uint32_t bitmap = U32At(s.cm + off);
                if (!bitmap) {
                    od += "bitmap ";
                    continue;
                }
                const uint32_t vtable = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(bitmap)));
                ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable))),
                                    reinterpret_cast<void*>(uintptr_t(bitmap)), int32_t(1));
            }
            if (const uint32_t pause = U32At(s.cm + 0x38))  // CNetMsgHandlerPause (no session: nothing to restore)
                ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(pause)));
            else
                od += "netPause ";
            openFields.Check(od.empty(), "it " + Str(it) + (net ? " network" : "") + " open: " + od);
            for (const std::pair<uint32_t, uint32_t>& range :
                 {std::pair<uint32_t, uint32_t>{0xc, 0x3c}, {0x4c, 0x4c + 0xbb}, {0x107, 0x107 + 0xbb}, {0x53ac, 0x53bc},
                  {0x132e0, 0x132e4}, {0x132e8, 0x132f4}, {0x132fc, 0x13304}})  // +0x132f0: the pow frame (the
                                                                                    // stand's view plays no pow)
                std::memcpy(s.cm + range.first, preOpen.data() + range.first, range.second - range.first);
            std::memset(s.cm + 0x53e4, 0, 16);  // loadIcons: the heroes' animation frames
        } else {
        ref::CallFast<void>(kInitArchers, Vp(s.cm));
        ref::CallFast<void>(kInitNonVisual, Vp(s.cm));
        ref::CallFast<void>(kObstacles, Vp(s.cm));
        std::memset(s.cm + 0x53e4, 0, 16);  // loadIcons: the heroes' animation frames
        // open's inline lines: the tactics phase (a hidden battle does not ask the formation), the round's state.
        {
            const int32_t left = int8_t(s.heroes[0][0xdc]);
            const int32_t right = w.hasHero[1] ? int8_t(s.heroes[1][0xdc]) : 0;
            Put32(s.cm + 0x13d70, uint32_t(left - right));
            s.cm[0x13d68] = uint8_t(left - right != 0 && s.cm[0x53c5] == 0);
            Put32(s.cm + 0x13d6c, 0);
            Put32(s.cm + 0x132c0, 1);
            Put32(s.cm + 0x132b8, 1);
            Put32(s.cm + 0x132bc, 0);
        }
        ref::CallThis<void>(kUpdateLuckMorale, Vp(s.cm));
        s.cm[0x13de4] = 0;
        ref::CallFast<void>(kResetCycleTimers, Vp(s.cm));
        ref::CallThis<int32_t>(kNextArmy, Vp(s.cm), int32_t(0));
        }
        // The times the image read (initClean, resetCycleTimers).
        auto copyTimes = [&](bool timers) {
            const uint32_t imageNow = U32At(s.cm + 0x53fc);
            if (timers) ours.b.heroFidgetTime = {imageNow, U32At(s.cm + 0x5400)};
            for (int sd = 0; sd < 2; ++sd)
                for (int q = 0; q < kStacksPerSide; ++q) {
                    BattleStack& st = ours.b.stacks[size_t(sd)][size_t(q)];
                    if (st.lastAnimationTime == kNowSentinel)
                        st.lastAnimationTime = U32At(s.Stack(sd, q) + 0xfc);
                    else if (timers && q < ours.b.stackCount[size_t(sd)] && Fidget(st) > 51)
                        st.lastAnimationTime += imageNow;
                }
        };
        copyTimes(true);
        // The comparison: the battle, the start's own fields, the obstacles, the background, the globals.
        auto extra = [&](uint8_t* e) {
            const Battle& ob = ours.b;
            for (int i = 0; i < kHexCount; ++i) {
                uint8_t* sq = e + ca::kCmSquares + size_t(i) * ca::kSquareSize;
                for (int q = 0; q < 5; ++q) Put16(sq + 4 + 2 * q, uint16_t(ob.squareRect[size_t(i)][size_t(q)]));
                sq[0x4c] = ob.mouseShaded[size_t(i)];
                sq[0x4d] = uint8_t(ob.backgroundOffset[size_t(i)]);
                std::memset(sq + 0x11, 0, 3);  // the attributes' upper bytes (generateMap clears the dword)
            }
            for (int q = 0; q < 3; ++q) {
                uint8_t* t = e + ca::kCmTowers + size_t(q) * 0x24;
                Put32(t, uint32_t(ob.towers[size_t(q)].kind));
                Put32(t + 0xc, uint32_t(ob.towers[size_t(q)].x));
                Put32(t + 0x10, uint32_t(ob.towers[size_t(q)].y));
            }
            Put32(e + 0x13ff0, ob.mapPoint);
            e[0x1402f] = ob.autoRetreat;
            e[0x53c5] = ob.surrounded;
            e[0x53c6] = ob.onBoats;
            Put32(e + 0x53a0, uint32_t(ob.largeObstacle));
            Put32(e + 0x13ffc, uint32_t(ob.obstacleFrame));
            Put32(e + 0x539c, uint32_t(ob.combatCycleType));
            Put32(e + 0x5398, uint32_t(ob.combatFringe));
            std::memcpy(e + 0x13d74, ob.debugFlags.data(), 3);
            Put32(e + 0x132c4, uint32_t(ob.autoCombat));
            std::memcpy(e + 0x5414, ob.heroFlagFrame.data(), 8);
            Put32(e + 0x53bc, uint32_t(uintptr_t(imageCells.data() +
                                                 size_t((pz * kMapSize + py) * kMapSize + px) * 0x26)));
            Put32(e + ca::kCmTown, hasTown ? uint32_t(uintptr_t(imageTown)) : 0);
            for (int q = 0; q < 2; ++q) {
                Put32(e + 0x54c4 + 4 * q, uint32_t(uintptr_t(groups[q])));
                Put32(e + ca::kCmHeroes + 4 * q, ob.field.heroes[size_t(q)] ? uint32_t(uintptr_t(s.heroes[q])) : 0);
            }
        };
        const bool netOpen = Eng() && it % 6 == 4 && rightPlayer >= 0;
        auto skip = [netOpen](uint32_t off) {
            // A network game's nextArmy: m_thisNetHasControl (+0x132b4) is 0 when the acting side's player sits at
            // another machine; the hidden stand's model has no network seats.
            if (netOpen && off == 0x132b4) return true;
            if (off >= 0x13464 && off < 0x13468) return true;  // the background's name (compared by content)
            for (int q = 0; q < 3; ++q)  // the archers' sprites (compared by presence)
                if (off >= ca::kCmTowers + 0x24 * uint32_t(q) + 4 && off < ca::kCmTowers + 0x24 * uint32_t(q) + 0xc)
                    return true;
            return false;
        };
        const std::string where = "it " + Str(it) + " siege " + Str(ours.b.field.siege) + " land " +
                                  Str(ours.b.field.landType) + " magic " + Str(ours.b.field.specialTerrain);
        std::string d = DiffWorld(s, ours, snapshot, extra, skip);
        const int8_t siegeType = int8_t(ours.b.field.townType);
        if (ours.b.field.siege > 0 && (siegeType < 0 || siegeType > 8)) {
            // A town type outside 0..8: g_townCombatBackgrounds[type] is a word of the exe's data (the name pointer
            // only kept, never read in a quick combat): compared as the pointer.
            if (At<uint32_t>(kSiegeNames)[siegeType] != U32At(s.cm + 0x13464)) d += "background (an out-of-range town) ";
        } else if (BackgroundName(ours.b.background) != CString(U32At(s.cm + 0x13464))) {
            d += "background " + BackgroundName(ours.b.background) + "/" + CString(U32At(s.cm + 0x13464)) + " ";
        }
        for (int q = 0; q < 3; ++q) {
            const uint8_t* t = s.cm + ca::kCmTowers + 0x24 * q;
            const bool loaded = ours.b.towers[size_t(q)].sprites;
            if ((U32At(t + 4) != 0) != loaded || (U32At(t + 8) != 0) != loaded)
                d += "archer sprites ";
        }
        for (int q = 0; q < 2; ++q)
            if (U32At(s.cm + 0x545c + 0x10 * q + 0xc) != 0) d += "eagle eye ";
        auto obstacleDiff = [&]() {
            std::string od;
            const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(s.cm + 0x13d58 + 4)));
            const uint32_t n = first ? (U32At(s.cm + 0x13d58 + 8) - U32At(s.cm + 0x13d58 + 4)) / 0x18 : 0;
            if (n != ours.b.obstacles.size())
                od += "obstacles " + Str(int(n)) + "/" + Str(int(ours.b.obstacles.size())) + " ";
            for (uint32_t q = 0; q < n && q < ours.b.obstacles.size(); ++q) {
                const uint8_t* e = first + q * 0x18;
                const Battle::Obstacle& o = ours.b.obstacles[q];
                const uint8_t* info = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(e + 4)));
                std::vector<int8_t> cells(info[6], 0);
                for (size_t z = 0; z < cells.size(); ++z) cells[z] = int8_t(info[8 + z]);
                if ((U32At(e) != 0) != o.present || e[8] != o.anchor || int8_t(e[9]) != o.ownerSide ||
                    e[0xa] != o.triggered || int32_t(U32At(e + 0xc)) != o.damage ||
                    int32_t(U32At(e + 0x10)) != o.duration || int32_t(U32At(e + 0x14)) != o.dispelEffect ||
                    cells != o.cells)
                    od += "obstacle[" + Str(int(q)) + "] ";
            }
            return od;
        };
        d += obstacleDiff();
        start.Check(d.empty(), where + ": " + d);
        globals.Check(*At<int32_t>(kCombatSeed) == globalsOurs.combatSeed &&
                          *At<uint32_t>(kLastSeed) == globalsOurs.lastSeed && *retreatedG == globalsOurs.retreated &&
                          *surrenderedG == globalsOurs.surrendered,
                      where + " globals");
        startRng.Check(SameRng(rng), where + " rng");
        // The combat menu's commands on the started battle (menubar): handleAppSpecificMenuCommands GOG 0x4f4350's
        // combat arms - the three debug toggles (CheckMenuItem, drawFrame and m_backgroundDrawn recorded), cheatKillSide
        // of either side, placeAllObstacles GOG 0x466a70 (combat::PlaceAllObstacles), the empty arm - on a part of the
        // battles that do not run to their end; then the whole battle and the obstacles compared again. Its own random
        // stream (the main one stays as it was).
        if (Gog() && d.empty() && SameRng(rng) && (it % 3 != 0 || humans) && menuR() % 2 == 0) {
            static const int32_t kCombatIds[] = {0xb798, 0xb799, 0xb79a, 0xb79b, 0xb79c, 0xb79d, 0xb79d, 0xb79d, 0xb79e};
            const int32_t id = kCombatIds[menuR() % (sizeof kCombatIds / sizeof kCombatIds[0])];
            uint8_t* cheater = s.Game() + 0x1f69c;
            uint8_t* inCampaign = reinterpret_cast<uint8_t*>(uintptr_t(0x69774c));
            uint8_t* campaignCheater = s.Game() + 0x1f458;
            uint32_t* currentPlayer = reinterpret_cast<uint32_t*>(uintptr_t(0x69ccb0));
            uint32_t* activeMenu = reinterpret_cast<uint32_t*>(uintptr_t(0x699604));
            const uint8_t wasCheater = *cheater, wasIn = *inCampaign, wasCampaign = *campaignCheater;
            const uint32_t wasPlayer = *currentPlayer, wasMenu = *activeMenu;
            const bool campaign = menuR() % 2 == 0;
            *cheater = 0;
            *inCampaign = campaign ? 1 : 0;
            *campaignCheater = 0;
            *currentPlayer = 0;
            *activeMenu = 0x71;
            // The debug flags and the screen's flag both ways.
            for (int q = 0; q < 3; ++q) ours.b.debugFlags[size_t(q)] = uint8_t(menuR() % 2);
            std::memcpy(s.cm + 0x13d74, ours.b.debugFlags.data(), 3);
            int32_t background = int32_t(menuR() % 3);
            Put32(s.cm + 0x53b8, uint32_t(background));
            const uint32_t seed = menuR();
            const uint32_t wasSeed = *At<uint32_t>(kLastSeed);  // put back after (the later battles' rand)
            Seed(rng, seed);
            ref::CallCdecl<void>(ca::kSrand, seed);
            const std::vector<uint8_t> beforeMenu = Snapshot(s);
            // Ours.
            g_menuTrace.clear();
            static h3::map::NewMapGame noGame;
            h3::adv::MenuCheatWorld mw;
            mw.game = &noGame;
            uint8_t myCheater = 0, myCampaign = 0;
            mw.cheater = &myCheater;
            mw.campaignCheater = campaign ? &myCampaign : nullptr;
            mw.combatActive = true;
            mw.combatSide = ours.b.currentActiveSide;
            mw.combatDebugFlags = ours.b.debugFlags.data();
            mw.combatBackgroundDrawn = &background;
            mw.checkMenuItem = [](uint32_t item, uint32_t f) {
                MenuCheckMenuItem(reinterpret_cast<HMENU>(uintptr_t(0x71)), item, f);
            };
            mw.drawFrame = [] { g_menuTrace.push_back("drawFrame 1 0 0 0 1 0"); };
            mw.cheatKillSide = [&](int32_t side, bool& cheated) {
                return CheatKillSide(ours.b, side, cheated, rng) ? 0 : h3::map::kNotReproduced;
            };
            mw.placeAllObstacles = [&] { return PlaceAllObstacles(ours.b, k, c, rng) ? 0 : h3::map::kNotReproduced; };
            int32_t myResult = -1;
            const int mv = h3::adv::HandleAppSpecificMenuCommands(id, mw, &myResult);
            const std::vector<std::string> mine = g_menuTrace;
            if (mv != 0) {
                ++menuRefused;
            } else {
                // The image's.
                g_menuTrace.clear();
                CHECK(ref::HookImport("USER32.dll", "CheckMenuItem", reinterpret_cast<const void*>(&MenuCheckMenuItem)));
                int imgResult = -1;
                {
                    human_stand::EntryPatch draw(ref::Addr{0x493fc0, 0}, reinterpret_cast<const void*>(&MenuDrawFrame));
                    imgResult = ref::CallFast<int>(0x4f4350u, id);
                }
                ref::HookImport("USER32.dll", "CheckMenuItem",
                                reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "CheckMenuItem")));
                // m_backgroundDrawn (+0x53b8) is the screen's on our side (CombatScreen::backgroundDrawn).
                const auto menuExtra = [&](uint8_t* e) {
                    extra(e);
                    Put32(e + 0x53b8, uint32_t(background));
                };
                std::string md = DiffWorld(s, ours, beforeMenu, menuExtra, skip);
                md += obstacleDiff();
                if (g_menuTrace != mine) md += "calls ";
                if (imgResult != myResult) md += "result ";
                if ((*cheater != 0) != (myCheater != 0)) md += "cheater ";
                if ((*campaignCheater != 0) != (myCampaign != 0)) md += "campaign cheater ";
                if (int32_t(U32At(s.cm + 0x53b8)) != background) md += "backgroundDrawn ";
                menuCheck.Check(md.empty(), where + " menu command " + Str(id) + ": " + md);
                startRng.Check(SameRng(rng), where + " menu command " + Str(id) + " rng");
                ++menuRan[size_t(id - 0xb798)];
            }
            *cheater = wasCheater;
            *inCampaign = wasIn;
            *campaignCheater = wasCampaign;
            *currentPlayer = wasPlayer;
            *activeMenu = wasMenu;
            *At<uint32_t>(kLastSeed) = wasSeed;
        }
        // Coverage.
        ++sieges[ours.b.field.siege & 3];
        towerMines += trace.mines;
        boats += trace.boats;
        large += trace.largeObstacle;
        obstacles += trace.obstacles;
        tactics += trace.tactics;
        surroundedN += in.surrounded;
        grouped += humans && (w.heroes[0].unk48 & 1);
        onBoatsN += ours.b.onBoats;
        underground += pz > 0;
        mineGround += site->objectType == 0x35 && (site->flags & 0x1000);
        beach += ours.b.field.specialTerrain == 0;
        magic += ours.b.field.specialTerrain > 0;
        garrison += ours.b.antiMagicGarrison;
        deployed += trace.deployed;
        backgrounds.insert(ours.b.background);
        for (int sd = 0; sd < 2; ++sd)
            for (int32_t q = 0; q < ours.b.stackCount[size_t(sd)]; ++q)
                machines += (ours.b.stacks[size_t(sd)][size_t(q)].info.flags & kSiegeWeapon) != 0;
        // A part of the battles runs to its end.
        if (!d.empty() || (it % 3 != 0 && !oor) || humans) {
            ReleaseSprites(s.cm);
            continue;
        }
        ++ran;
        oorRan += oor;
        if (mode == 2) {
            ++townRan;
            townTypesRun.insert(town.type);
        }
        ranTactics += ours.b.tacticsPhase != 0;
        BattleEndInputs end;
        h3::game::HeroWorld hw;
        hw.mapKind = mapKind;
        h3::game::HeroLevelWorld lev;
        lev.tables = &s.tables;
        lev.constants = &levelConsts;
        lev.world = &hw;
        lev.bannedSkills = banned.data();
        std::memcpy(lev.terrain, At<void>(ref::Addr{0x6818b0, 0x6808b8}), sizeof lev.terrain);
        lev.rng = &rng;
        lev.lastSeed = *At<uint32_t>(kLastSeed);
        OutsideSetup::Read(s, lev);
        end.heroes = loop.heroes;
        end.level = &lev;
        end.heroWorld = &hw;
        end.world = &lw;
        for (int step = 0; step < 300; ++step) {
            const std::vector<uint8_t> before = Snapshot(s);
            const uint32_t state = rng.State();
            LoopTrace tr;
            std::optional<LoopStep> o = CombatMain(ours.b, loop, c, rng, &tr);
            std::optional<BattleResult> finished;
            if (o && *o == LoopStep::Over) {
                finished = FinishBattle(ours.b, end, c);
                if (!finished) o.reset();
            }
            if (!o) {
                ++loopRefused;
                ++refusedAt[std::min(step, 2)];
                break;
            }
            ++steps;
            oorSteps += oor;
            ref::CallCdecl<void>(ca::kSrand, state);
            uint8_t msg[0x20] = {};
            const int32_t i = ref::CallThis<int32_t>(kMain, Vp(s.cm), Vp(msg));
            copyTimes(tr.cycleTimers != 0);
            std::string ld = DiffWorld(s, ours, before, extra, skip);
            for (int p = 0; p < 8; ++p)
                if (int32_t(U32At(g + ca::kPlayers + p * ca::kPlayerSize + 0xb4)) != gold[size_t(p)]) ld += "gold" + Str(p) + " ";
            loopWorld.Check(ld.empty() && i == (finished ? 2 : 1),
                            where + " step " + Str(step) + " action " + Str(tr.action) + ": " + ld);
            loopRng.Check(SameRng(rng), where + " step " + Str(step) + " rng");
            if (!ld.empty() || !SameRng(rng)) break;
            if (finished) {
                ++ended;
                oorEnded += oor;
                townEnded += mode == 2;
                break;
            }
        }
        autoResolved += counters.autoResolved;
        ReleaseSprites(s.cm);
    }
    std::memcpy(fm, savedFm.data(), savedFm.size());
    std::memcpy(g + kVictory, savedGame.data(), savedGame.size());
    std::memcpy(g + kMines, savedMines.data(), savedMines.size());
    Put32(g + ca::kTowns, savedTowns);
    g[kGameDifficulty] = savedDifficulty;
    if (Eng()) *mouseHexOption = savedMouseHex;
    openPatches.clear();
    *goSoloG = uint8_t(saved[0]);
    *soundSlot = saved[1];
    *mouseSlot = saved[2];
    *advSlot = saved[3];
    *pfSlot = saved[4];
    mapSize[0] = int32_t(saved[5]);
    mapSize[1] = int32_t(saved[6]);
    *At<uint32_t>(kCombatSeed) = saved[7];
    h3mtest::PurgeRefCache("walls.txt");
    std::printf("  starts %d, refused %d; sieges none %d, fort %d, citadel %d, castle %d; moat mines %d, two boats %d, "
                "large obstacles %d, obstacles %d; tactics %d, surrounded %d, tight formation %d, on boats %d, "
                "underground %d, at a mine %d, beach %d, magic ground %d, anti-magic garrison %d; stacks deployed %d, "
                "war machines %d, backgrounds %zu\n",
                start.runs, refused, sieges[0], sieges[1], sieges[2], sieges[3], towerMines, boats, large, obstacles,
                tactics, surroundedN, grouped, onBoatsN, underground, mineGround, beach, magic, garrison, deployed,
                machines, backgrounds.size());
    std::printf("  battles run %d (%d with a tactics phase): steps %d, ended %d, auto-resolved %d, refused %d (at the first step %d, the "
                "second %d, later %d)\n", ran, ranTactics, steps, ended, autoResolved, loopRefused, refusedAt[0], refusedAt[1], refusedAt[2]);
    std::printf("  starts refused by stage: setup %d, the armies %d, the obstacles %d, luck and morale %d, "
                "nextArmy %d\n",
                refusedStage[0], refusedStage[1], refusedStage[2], refusedStage[3], refusedStage[4]);
    std::printf("  oor-battle: cursed-ground battles with types outside the table %d (-596 slots %d), refused %d; run %d, "
                "steps %d, ended %d\n", oorStarts, oor596, oorRefused, oorRan, oorSteps, oorEnded);
    std::printf("  opened by the image's whole combatManager::open %d (network games %d; visible %d, with tactics %d, "
                "mana drains %d, their heroes' names without a NUL in 13 bytes %d)\n",
                opened3, openedNet, visibleOpens, visibleTactics, visibleDrains, drainLongNames);
    if (Gog() && !oorOnly) CHECK(visibleOpens > 0 && visibleTactics > 0 && visibleDrains > 0 && drainLongNames > 0);
    std::printf("  menu commands (GOG): no spell limit %d, kill opposing %d, kill acting %d, show hidden %d, "
                "show blocked %d, rebuild obstacles %d, nothing %d; refused %d\n",
                menuRan[0], menuRan[1], menuRan[2], menuRan[3], menuRan[4], menuRan[5], menuRan[6], menuRefused);
    for (const Counter* q : {&start, &startRng, &globals, &loopWorld, &loopRng, &openFields, &menuCheck})
        CHECK_EQ(q->bad, 0);
    if (mode == 2) {
        std::printf("  oor-close-siege: towns of a type outside 0..8 %d (a fort %d, none %d); refused at the open where the "
                    "original faults %d, on run-time memory %d; run %d (%zu types), ended %d\n", townStarts, townFort,
                    townNoFort, townFaults, townUnknown, townRan, townTypesRun.size(), townEnded);
        std::printf("  hero classes outside 0..17 with a known picture: %zu\n", heroRunsClasses.size());
        CHECK(townRan > 0 && townEnded > 0 && townFaults > 0);
        return;
    }
    if (oorOnly) {
        CHECK(oorRan > 0 && oorEnded > 0);
        return;
    }
    if (Gog()) CHECK(menuRan[5] > 0 && menuRan[1] + menuRan[2] > 0);
    CHECK(sieges[0] > 0 && sieges[1] > 0 && sieges[2] > 0 && sieges[3] > 0 && towerMines > 0 && boats > 0 && large > 0);
    CHECK(obstacles > 0 && tactics > 0 && surroundedN > 0 && grouped > 0 && onBoatsN > 0 && underground > 0);
    CHECK(mineGround > 0 && beach > 0 && magic > 0 && garrison > 0 && machines > 0 && backgrounds.size() > 20);
    CHECK(ran > 0 && ranTactics > 0 && ended > 0 && steps > 0);
}

TEST(Diff_CombatStart) { CombatStartRun(0); }
