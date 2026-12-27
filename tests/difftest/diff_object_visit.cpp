// Diff test of the adventure map's object visits (h3/adv/object_visit.*): on the test maps game::newMap runs on both
// sides (newmap_stand.h) and, when both hold the same game, rounds of a random computer player (the AI turn stand's
// Round) follow; in each round heroes of the player visit random object entrances of the map: the image's
// advManager::dispatchEvent(hero, cell, point, humanPlayer) against ours, for a computer and for a human player. The
// hero's flags, visits, luck, morale, skills, mana and movement, the objects' data of the small resource sources and
// boosts, the game's visit flags and the day are random on both sides. The image's normalDialog records its text and
// arguments and answers from a scripted stream (ours from an equal one), aiValueOfEvent answers from a scripted stream
// too (its port is tested by Diff_AiValueOfEvent); the screen calls are no-op thunks. After each visit the dialogs,
// the visit flags, the hero context and the whole game state (MapRun::Compare) are compared. Diff_AiMoveVisits runs
// philAI's moveHero (ai_move_stand.h) with doAIEvent's dispatchEvent for real on both sides for the ported types.
// Case generators that outlive a call (function-level statics in the helpers below) are test::Stream / test::Tick:
// they restart in every test and every item (map, case) from seed = f(base, test name, item index) (tests/test.h),
// so a test's cases do not depend on the test order or on the suite runner's split, and a case reruns alone.
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <functional>
#include <memory>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/net_stub_host.h"
#include "difftest/ai_move_stand.h"
#include "difftest/blank_text.h"
#include "difftest/call_trap.h"
#include "difftest/combat_stand.h"
#include "difftest/coverage.h"
#include "difftest/e2e_human.h"
#include "difftest/human_battle_stand.h"
#include "difftest/e2e_stand.h"
#include "difftest/hd_army_bias.h"
#ifdef H3_HD_STAND
#include "difftest/hd_marks.h"
#include "difftest/hd_options.h"
#endif
#include "difftest/puzzle_stand.h"
#include "difftest/reload_both.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "difftest/visit_targets.h"
#include "difftest/rng_trace.h"
#include "difftest/rmg_maps.h"
#include "h3/map/game_memory.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/mod/options.h"
#include "h3/adv/garrison.h"
#include "h3/adv/object_visit.h"
#include "h3/game/victory.h"
#include "h3/adv/hero_context.h"
#include "h3/net/net_game.h"
#include "h3/net/net_combat.h"
#include "h3/adv/ai_end_turn.h"
#include "h3/adv/ai_turn.h"
#include "h3/adv/new_day.h"
#include "h3/adv/new_week.h"
#include "h3/play/ai_turn.h"
#include "h3/play/game_calls.h"
#include "h3/play/game_state.h"
#include "h3/play/headless.h"
#include "h3/play/human_turn.h"
#include "h3/map/overlaid_player.h"
#include "h3/map/player_record.h"
#include "h3/play/next_player.h"
#include "h3/play/turn_worlds.h"
#include "h3/town/town_services.h"
#include "h3/ui/layout.h"
#include "test.h"

using namespace aiturn;
using h3::game::EndGameDialog;

namespace {

namespace ov {
constexpr ref::Addr kDispatch = {0x4a8160, 0};       // thiscall advManager::dispatchEvent(hero*, cell*, point, bool)
constexpr ref::Addr kMapEvent = {0x4a0b40, 0};       // thiscall advManager::handleMapEvent(hero*, cell*, point, bool)
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};   // fastcall normalDialog(text, type, 10 more)
constexpr ref::Addr kWindowManager = {0x6992d0, 0};  // heroWindowManager* (+0x38 m_dialogReturn)
constexpr ref::Addr kAiValue = {0x52c1f0, 0};        // fastcall aiValueOfEvent(hero*, point)
constexpr ref::Addr kOverrideBottom = {0x415cc0, 0}; // thiscall advManager::overrideBottomView(view, x)
constexpr ref::Addr kAdvEventText = {0x696a68, 0};   // TTextResource* (advevent.txt): +0x20 the rows
constexpr ref::Addr kArtEventText = {0x696a7c, 0};      // const char*[144]
constexpr ref::Addr kSignText = {0x696cc4, 0};          // const char*[25]
constexpr ref::Addr kBvResMsg = {0x415fc0, 0};          // thiscall advManager::bvResMsg(text, resource, amount)
constexpr ref::Addr kLaunchSample = {0x59a890, 0};      // fastcall launchSample(name, -1, 3)
constexpr ref::Addr kLoadPlaySample = {0x59a770, 0};    // fastcall loadPlaySample(name) -> SAMPLE2
constexpr ref::Addr kSkillTraits = {0x67dcf0, 0};       // TSSkillTraits* (0x10 each: the name first)
constexpr ref::Addr kWarFactoryValue = {0x525600, 0};   // fastcall valueOfWarFactory(hero*, engine, moveCost)
constexpr ref::Addr kPiecesRemoved = {0x697738, 0};     // bitset<48> g_puzzlePiecesRemoved
constexpr ref::Addr kMineEventText = {0x6a5e88, 0};     // const char*[8] g_mineEventText
constexpr ref::Addr kDoShipyard = {0x5d2b20, 0};        // fastcall doShipyard(int)
constexpr ref::Addr kSoloPos = {0x69125c, 0}, kGoSoloTest = {0x691258, 0};  // i32, u8
constexpr ref::Addr kHeroGoldCost = {0x67814c, 0};      // i32
constexpr ref::Addr kHeroLoses = {0x4ac620, 0};        // thiscall advManager::heroLoses(hero*, int sound)
constexpr ref::Addr kClaimTown = {0x4c5ea0, 0};        // thiscall game::claimTown(id, owner, remote, checkEndGame)
constexpr ref::Addr kTownEvent = {0x4aacc0, 0};        // thiscall advManager::townEvent(cell*, point, human)
constexpr ref::Addr kTownView = {0x5be610, 0};         // thiscall town::view(int)
constexpr ref::Addr kExtendedDialog = {0x4f7d20, 0};    // fastcall extendedDialog(text, vector<resource>*, x, y, flag)
constexpr ref::Addr kGeneratorEvent = {0x4ab740, 0};  // thiscall advManager::generatorEvent(hero*, cell*, point)
constexpr ref::Addr kRefugeeCamp = {0x4a4270, 0};     // thiscall advManager::doEventRefugeeCamp(hero*, cell*, human)
constexpr ref::Addr kDoDialog = {0x4b0770, 0};        // thiscall executive::doDialog(baseManager*)
constexpr ref::Addr kDoTradingPost = {0x5ea4c0, 0};    // fastcall doTradingPost()
constexpr ref::Addr kDoFreelancers = {0x5ea260, 0};     // fastcall doFreelancersGuild(hero*)
constexpr ref::Addr kDoBlackMarket = {0x5ea500, 0};     // fastcall doBlackMarket(hero*, TArtifact*)
constexpr ref::Addr kThievesCtor = {0x5c8590, 0};      // thiscall TThievesGuildWindow::TThievesGuildWindow(int)
constexpr ref::Addr kHeroSwap = {0x4aaa60, 0};         // thiscall advManager::heroSwap(hero*, hero*)
constexpr ref::Addr kDoEventGarrison = {0x5d1530, 0};  // fastcall doEventGarrison(hero*, garrison*)
constexpr ref::Addr kJoinByType = {0x5d15d0, 0};       // fastcall doMonsterJoinDialog(hero*, type, amount)
constexpr ref::Addr kJoinByArmy = {0x5d16b0, 0};       // fastcall doMonsterJoinDialog(hero*, armyGroup*, flags)
constexpr ref::Addr kArmySizeNames = {0x6a5c20, 0};   // const char*[9][3] g_armySizeNames
constexpr uint32_t kGarrisonsBegin = 0x4e3ac;          // game: vector<garrison> (0x40 each)
constexpr ref::Addr kHillFortCtor = {0x4e76b0, 0};     // thiscall THillFortWindow::THillFortWindow()
constexpr ref::Addr kHillFortDtor = {0x4e7ed0, 0};     // thiscall THillFortWindow::~THillFortWindow()
constexpr ref::Addr kHillFortModal = {0x4e7f50, 0};    // thiscall THillFortWindow::doModal()
constexpr ref::Addr kUniversityCtor = {0x5ef8d0, 0};   // thiscall type_university_window(hero*, university*, town)
constexpr ref::Addr kUniversityModal = {0x5f0df0, 0};  // thiscall type_university_window::doModal(fade)
constexpr ref::Addr kAdvPopupDtor = {0x41b080, 0};     // thiscall CAdvPopup::~CAdvPopup()
constexpr uint32_t kUniversitiesBegin = 0x4e3cc;       // game: vector<type_university> (0x10 each)
constexpr ref::Addr kSacrificeCtor = {0x560060, 0};    // thiscall type_sacrifice_window(hero*, curPlayer)
constexpr ref::Addr kSacrificeModal = {0x565640, 0};   // thiscall type_sacrifice_window::doModal(fade)
constexpr ref::Addr kSacrificeDtor = {0x562630, 0};    // thiscall type_sacrifice_window::~type_sacrifice_window()
constexpr ref::Addr kViewPuzzle = {0x41a750, 0};       // thiscall advManager::viewPuzzle()
constexpr ref::Addr kSetupPuzzle = {0x4babc0, 0};      // thiscall game::setupPuzzlePieces(player, countOnly)
constexpr ref::Addr kLocalPos = {0x4ce6e0, 0};         // thiscall game::getLocalPlayerGamePos()
constexpr uint32_t kTownTypes = 0x1f6b0, kObeliskCount = 0x4e3e8;  // game: playersInfo.townType[8], i8
constexpr ref::Addr kDoTavern = {0x5d82c0, 0};        // cdecl doTavern(): the hire chosen
constexpr ref::Addr kTavernHero = {0x6aa690, 0};      // hero* g_tavernHero
constexpr ref::Addr kCrGen1Names = {0x69154c, 0};     // const char*[] g_creatureGenerator1RolloverNames
constexpr ref::Addr kCrGen4Names = {0x6913a4, 0};     // const char*[] g_creatureGenerator4RolloverNames
constexpr ref::Addr kObjectNames = {0x6a7a54, 0};     // const char*[] g_quickViewText
constexpr uint32_t kInfoFlags = 0x4e344, kKeymasters = 0x4e364, kObelisks = 0x4e3e9;
constexpr uint32_t kCartographerMasks = 0x4e36c, kCartographers = 0x4e372;
}  // namespace ov

// One side's scripted answers: normalDialog's m_dialogReturn, aiValueOfEvent's value.
// oor-close-advmap: every dialog of a forced visit answered "accept" on both sides (the stream still drawn), and its
// human battle won by the visitor (OurHumanBattle; the outcome stream still drawn).
bool g_acceptAll = false, g_forceWin = false;

struct Script {
    std::mt19937 rng;
    std::vector<EndGameDialog> dialogs;
    int32_t Answer() {
        static const int32_t a[] = {0x7805, 0x7806, 0x7801, 0x7809, 0x780a, 0x7802};
        const int32_t answer = a[rng() % 6];
        return g_acceptAll ? 0x7805 : answer;
    }
    int32_t Value() { return rng() % 3 == 0 ? -int32_t(rng() % 1000) : rng() % 3 == 0 ? 0 : int32_t(rng() % 5000); }
    // The map tavern's window: the recruit shown (a slot, the other when it is empty) and whether it is hired (only
    // with the price in gold and fewer than eight heroes).
    int32_t Tavern(const std::array<int32_t, 2>& recruits, int32_t gold, int32_t heroes, int32_t price) {
        const uint32_t slot = rng() % 2, hire = rng() % 2;
        const int32_t hero = recruits[slot] != -1 ? recruits[slot] : recruits[1 - slot];
        return hero != -1 && hire && gold >= price && heroes < 8 ? hero : -1;
    }
};
Script g_image;
uint8_t* g_windowManager = nullptr;
// The answer of the image's next normalDialog when set (the end turn's question: the script's), else the stream's.
int32_t g_forcedAnswer = -1;

#ifdef H3_HD_STAND
// Block B0 part 2 (HD.UI.AdvMgr.SkipMapMsgs): HD.TE's status line. Its FUN_010b1fe0 (cdecl text, type, value, ms) is
// taken and recorded as ours records Visit::MapMessage's line (h3::adv::HdStatusRecord): the text, the type and value,
// HD's two type_dialog_icon records (pointers at HD_SOD +0x119d54 / +0x119d4c: resource, qualifier; the first one's
// frame when it is not type_dialog_icon::set's own, its sprite and caption at type 1000).
namespace hdline {
constexpr uint32_t kStatusRva = 0xb1fe0, kDialogHookRva = 0xb3080, kIcon0Rva = 0x119d54, kIcon1Rva = 0x119d4c;
constexpr ref::Addr kIconSet = {0x4f5540, 0};  // thiscall type_dialog_icon::set(resource, qualifier)
uint8_t* Module() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
bool On() {
    static int32_t* var = hdopt::HdVariable(hdopt::kSkipMapMsgs);
    return var && *var != 0;
}
int32_t Get32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
const char* Str(const uint8_t* record, uint32_t at) {
    const char* p = *reinterpret_cast<const char* const*>(record + at);
    return p ? p : "";
}
void __cdecl Status(const char* text, int32_t type, int32_t value, int32_t) {
    uint8_t* m = Module();
    const uint8_t* a = *reinterpret_cast<uint8_t* const*>(m + kIcon0Rva);
    const uint8_t* b = *reinterpret_cast<uint8_t* const*>(m + kIcon1Rva);
    const int32_t res = Get32(a), q = Get32(a + 4), frame = Get32(a + 0x28);
    std::string sprite, caption;
    int32_t frameRec = h3::adv::kHdNoFrame;
    if (res == 1000) {
        sprite = Str(a, 0xc);
        caption = Str(a, 0x1c);
        frameRec = frame;
    } else if (res != -1) {
        alignas(4) uint8_t scratch[0x40] = {};
        ref::CallThis<void>(kIconSet, scratch, res, q);
        if (Get32(scratch + 0x28) != frame) frameRec = frame;
    }
    EndGameDialog d;
    d.text = std::string(text ? text : "") + '\x01' + sprite + '\x01' + caption;
    d.args = {h3::adv::kHdStatusRecord, type, value, res, q, Get32(b), Get32(b + 4), frameRec, 0, 0, 0};
    g_image.dialogs.push_back(d);
}
// type_dialog_icon::set (HD's calls and the scratch one) measures its caption with the game's fonts, which the visit
// stand never loads: where g_tinyFont .. g_bigFont (ENG 0x698a54..0x698a60) are null, a zeroed font (no widths) stands
// in. Only the icon's resource, qualifier and frame are recorded, never the caption's lines.
void BlankFonts() {
    alignas(16) static uint8_t blank[0x4000] = {};
    for (uint32_t a = 0x698a54; a <= 0x698a60; a += 4)
        if (*reinterpret_cast<uint32_t*>(uintptr_t(a)) == 0) *reinterpret_cast<uint32_t*>(uintptr_t(a)) = uint32_t(uintptr_t(blank));
    // The skill level names set's secondary skill caption reads (ENG 0x6a75d8, three char*): empty where unloaded.
    for (uint32_t a = 0x6a75d8; a < 0x6a75d8 + 12; a += 4)
        if (*reinterpret_cast<uint32_t*>(uintptr_t(a)) == 0) *reinterpret_cast<uint32_t*>(uintptr_t(a)) = uint32_t(uintptr_t(""));
}
// normalDialog's HiHook handler (stdcall: its hook, then the 12 arguments); the hook is read only when it passes on.
bool TakeDialog(const char* text, int type, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10, int a11,
                int a12) {
    if (type != 1 || a11 != -1 || a12 != -770 || !On()) return false;
    using Handler = void(__stdcall*)(void*, const char*, int, int, int, int, int, int, int, int, int, int, int);
    reinterpret_cast<Handler>(Module() + kDialogHookRva)(nullptr, text, type, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12);
    return true;
}
}  // namespace hdline
#endif

void __fastcall ImgDialog(const char* text, int type, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10,
                          int a11, int a12) {
#ifdef H3_HD_STAND
    if (hdline::TakeDialog(text, type, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12)) return;
#endif
    EndGameDialog d;
    d.text = text ? text : "";
    d.args = {type, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12};
    g_image.dialogs.push_back(d);
    const int32_t answer = g_forcedAnswer != -1 ? g_forcedAnswer : g_image.Answer();
    g_forcedAnswer = -1;
    nmtest::Put32(g_windowManager + 0x38, uint32_t(answer));
}
int32_t __fastcall ImgAiValue(void*, void*, uint32_t) { return g_image.Value(); }
// ADV-T08: dispatchEvent's screen calls (and doEventStables' / doEventWateringHole's updateHeroLocators) at their
// call sites, recorded as the visits record them (h3/adv/object_visit_impl.h kScreen*; ours through
// VisitWorld::screen). The functions' other callers keep the stand's no-op entries.
void ImgScreenRecord(std::array<int32_t, 11> args) {
    EndGameDialog d;
    d.args = args;
    g_image.dialogs.push_back(d);
}
void __fastcall ImgSetPointer(void*, void*, int frame, int set) { ImgScreenRecord({-130, frame, set}); }
void __fastcall ImgShowPointer(void*, void*, int force) { ImgScreenRecord({-131, force}); }
void __fastcall ImgCompleteDraw(void*, void*, int force) { ImgScreenRecord({-132, force}); }
void __fastcall ImgUpdateScreen(void*, void*, int a, int b) { ImgScreenRecord({-133, a, b}); }
void __fastcall ImgUpdateRadar(const uint8_t* adv, void*, int a, int b, int c, int d, int e) {
    uint32_t o;  // m_radarOrigin (+0xe4): x, y and z fields
    std::memcpy(&o, adv + 0xe4, 4);
    ImgScreenRecord({-134, a, b, c, d, e, int32_t(o & 0x3ff), int32_t((o >> 16) & 0x3ff), int32_t((o >> 26) & 0xf)});
}
void __fastcall ImgDelayTil(uint32_t time, void*) { ImgScreenRecord({-135, int32_t(time)}); }  // GameTime::get is 0
void __fastcall ImgHeroLocators(void*, void*, int a, int b, int c) { ImgScreenRecord({-136, a, b, c}); }
void __fastcall ImgBottomView(void*, void*, int a, int b, int c) { ImgScreenRecord({-137, a, b, c}); }
void __fastcall ImgHeroLocator(void*, void*, int a, int b, int c) { ImgScreenRecord({-138, a, b, c}); }
// doCombat's end of a human-side battle in a computer's turn: game::turnOnAIMusic (startAITheme's random(1, 3), GOG
// 0x50b230 fastcall, on the image's generator; the MP3 not played) and showComputerScreen (recorded as -118; ours
// through VisitWorld::combatEnd).
void __fastcall ImgTurnOnAiMusic(void*, void*) {
    constexpr ref::Addr kRange = {0x50c7c0, 0x50b0f0};  // Random::Range (fastcall min, max); GOG 0x50b230
    ref::CallFast<int32_t>(kRange, 1, 3);
}
void __fastcall ImgComputerScreen(void*, void*) { ImgScreenRecord({-118}); }
// Every CALL rel32 to target within func's [0, size) outside the skipped [from, to) ranges redirected to thunk.
void AddCallSites(Patches& p, ref::Addr func, uint32_t size, ref::Addr target, const void* thunk,
                  std::initializer_list<std::pair<uint32_t, uint32_t>> skip = {}) {
    const uint32_t f = uint32_t(func), t = uint32_t(target);
    const uint8_t* code = At<uint8_t>(func);
    for (uint32_t off = 0; off + 5 <= size; ++off) {
        bool skipped = false;
        for (const auto& [from, to] : skip) skipped |= off >= from && off < to;
        if (skipped || cov::Byte(f + off) != 0xE8) continue;
        int32_t rel;
        std::memcpy(&rel, code + off + 1, 4);
        if (f + off + 5 + uint32_t(rel) == t) p.Add(func, target, off, off + 5, thunk);
    }
}
void __fastcall ImgBvResMsg(void*, void*, const char* text, int resource, int amount) {
    EndGameDialog d;
    d.text = text ? text : "";
    d.args = {-100, resource, amount, 0, 0, 0, 0, 0, 0, 0, 0};
    g_image.dialogs.push_back(d);
}
int32_t __fastcall ImgWarFactoryValue(void*, int32_t, int32_t) { return g_image.Value(); }
void __fastcall ImgExtendedDialog(const char* text, const uint32_t* rewards, int x, int y, int flag) {
    EndGameDialog d;
    d.text = std::string(text ? text : "") + '\x01';
    const int32_t* at = reinterpret_cast<const int32_t*>(uintptr_t(rewards[1]));
    const int32_t* end = reinterpret_cast<const int32_t*>(uintptr_t(rewards[2]));
    for (; at && at < end; at += 2) d.text += std::to_string(at[0]) + ":" + std::to_string(at[1]) + ";";
    d.args = {-102, x, y, flag, 0, 0, 0, 0, 0, 0, 0};
    g_image.dialogs.push_back(d);
    nmtest::Put32(g_windowManager + 0x38, uint32_t(g_image.Answer()));
}
// The human's town screen in the image (the human E2E): the session ours ran, replayed.
std::function<void(int32_t town)> g_imageTownScreen;
void __fastcall ImgTownView(void* town, void*, int) {
    EndGameDialog d;
    const int32_t index = int32_t((static_cast<const uint8_t*>(town) -
                                   reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + 0x21614)))) / 0x168);
    d.args = {-103, index, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    g_image.dialogs.push_back(d);
    if (g_imageTownScreen) g_imageTownScreen(index);
}
void __fastcall ImgNoEnterTown(void*, void*) {}

// A recruit dialog a visit opens (recruitUnit through executive::doDialog), recorded as a window of type -104: the
// hero (the army's or thisHero's), whether it is over the hero, the four creatures, view only; the text carries the
// stocks. Nothing is bought.
constexpr int32_t kRecruitWindow = -104;
EndGameDialog RecruitRecord(int32_t hero, bool overHero, const std::array<int32_t, 4>& types,
                            const std::array<int32_t, 4>& stocks, bool viewOnly) {
    EndGameDialog d;
    d.text = "recruit";
    for (const int32_t n : stocks) d.text += " " + std::to_string(n);
    d.args = {kRecruitWindow, hero, int32_t(overHero), types[0], types[1], types[2], types[3], int32_t(viewOnly), 0, 0, 0};
    return d;
}
int __fastcall ImgDoDialog(void*, void*, const uint8_t* unit) {
    if (std::getenv("H3_VISIT_TRACE")) std::fprintf(stderr, "[visit] the image's recruit dialog %p\n", static_cast<const void*>(unit));
    const uint32_t army = h3mtest::U32At(unit + 0x98), thisHero = h3mtest::U32At(unit + 0x7c);
    const uint8_t* base = nmtest::HeroAt(g_moveImage, 0);
    int32_t hero = -1;
    if (thisHero) hero = int32_t((reinterpret_cast<const uint8_t*>(uintptr_t(thisHero)) - base) / h3::game::kHeroStateSize);
    else if (army) hero = int32_t((reinterpret_cast<const uint8_t*>(uintptr_t(army)) - 0x91 - base) / h3::game::kHeroStateSize);
    std::array<int32_t, 4> types{}, stocks{};
    for (int i = 0; i < 4; ++i) {
        types[size_t(i)] = h3mtest::I32At(unit + 0x5c + 4 * i);
        const uint32_t at = h3mtest::U32At(unit + 0x6c + 4 * i);
        stocks[size_t(i)] = at ? *reinterpret_cast<const int16_t*>(uintptr_t(at)) : -1;
    }
    g_image.dialogs.push_back(RecruitRecord(hero, thisHero != 0, types, stocks, unit[0x4c] != 0));
    return 0;
}

// GameTime::get (the recruit dialog's constructors set g_timers[0] from it): its jump through the trapped timeGetTime
// import is replaced.
uint32_t __stdcall ImgGameTime() { return 0; }

// The map tavern's window (doTavern), recorded as a window of type -105 with the hero hired (or -1); g_tavernHero is
// the hired hero for doMapTavern's hero::hire.
constexpr int32_t kTavernWindow = -105;
int32_t g_tavernLocal = 0;  // the local player of the visit
EndGameDialog TavernRecord(int32_t hired) {
    EndGameDialog d;
    d.text = "tavern";
    d.args = {kTavernWindow, hired, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
uint8_t __cdecl ImgDoTavern() {
    const uint8_t* p = nmtest::PlayerAt(g_moveImage, g_tavernLocal);
    const int32_t hired = g_image.Tavern({h3mtest::I32At(p + 0x28), h3mtest::I32At(p + 0x2c)}, h3mtest::I32At(p + 0x9c + 24),
                                         int8_t(p[1]), *At<int32_t>(ov::kHeroGoldCost));
    g_image.dialogs.push_back(TavernRecord(hired));
    *At<uint32_t>(ov::kTavernHero) = hired < 0 ? 0u : uint32_t(uintptr_t(nmtest::HeroAt(g_moveImage, hired)));
    return hired >= 0;
}

// The map's markets (doMarket's entry points), recorded as a window of type -106: the kind (0 the trading post, 1 the
// freelancer's guild, 2 a black market), the hero, the black market.
constexpr int32_t kMarketWindow = -106;
EndGameDialog MarketRecord(int32_t kind, int32_t hero, int32_t market) {
    EndGameDialog d;
    d.text = "market";
    d.args = {kMarketWindow, kind, hero, market, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
int32_t ImageHeroIndex(const void* he) {
    return he ? int32_t((static_cast<const uint8_t*>(he) - nmtest::HeroAt(g_moveImage, 0)) / h3::game::kHeroStateSize) : -1;
}
void __fastcall ImgDoTradingPost() { g_image.dialogs.push_back(MarketRecord(0, -1, -1)); }
void __fastcall ImgDoFreelancers(const void* he) { g_image.dialogs.push_back(MarketRecord(1, ImageHeroIndex(he), -1)); }
void __fastcall ImgDoBlackMarket(const void* he, const uint8_t* artifacts) {
    const uint8_t* begin = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + 0x1f684)));
    g_image.dialogs.push_back(MarketRecord(2, ImageHeroIndex(he), int32_t((artifacts - begin) / 28)));
}

// The heroes' meeting window (heroSwap), recorded as a window of type -107 with the two heroes.
constexpr int32_t kSwapWindow = -107;
EndGameDialog SwapRecord(int32_t left, int32_t right) {
    EndGameDialog d;
    d.text = "swap";
    d.args = {kSwapWindow, left, right, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void __fastcall ImgHeroSwap(void*, void*, const void* left, const void* right) {
    g_image.dialogs.push_back(SwapRecord(ImageHeroIndex(left), ImageHeroIndex(right)));
}

// The human-side battles (branch coverage round 6): advManager::doCombat's visible branch runs in the image with
// combatManager::setupCombat and executive::callManager replaced at its call sites: setupCombat keeps the arguments,
// callManager records the battle as a window of type -120 (the heroes, the right player and town, the seed, the
// layout, both armies as they enter the battle, after aiArrangeArmyForCombat) and applies the outcome ours drew
// (VisitWorld::humanCombat in the test): both heroes' records as our battle left them, the right army, the
// combatManager's winner and necromancy fields, g_combatRetreated / g_combatSurrendered. game::waitForPlayer records
// its gate's normalDialog; the music and the computer screen are no-ops.
namespace hb {
constexpr ref::Addr kDoCombat = {0x4ad160, 0};       // thiscall advManager::doCombat(point, hero*, army*, player, town*, hero*, army*, seed, finish, alternate)
constexpr ref::Addr kSetupCombat = {0x4635d0, 0};    // thiscall combatManager::setupCombat(point, hero*, army*, player, town*, hero*, army*, x, y, seed, alternate)
constexpr ref::Addr kCallManager = {0x4b09d0, 0};    // thiscall executive::callManager(baseManager*)
constexpr ref::Addr kWaitForPlayer = {0x4ca500, 0};  // thiscall game::waitForPlayer(text, player)
constexpr ref::Addr kTurnOffAIMusic = {0x4c6c90, 0}, kTurnOnAIMusic = {0x4c6c40, 0};  // thiscall game::()
constexpr ref::Addr kComputerScreen = {0x4ca270, 0};  // thiscall game::showComputerScreen()
constexpr ref::Addr kCombatManager = {0x699420, 0};   // combatManager*
constexpr ref::Addr kRetreated = {0x6985f3, 0}, kSurrendered = {0x697794, 0};  // u8
constexpr ref::Addr kBlackoutPlayer = {0x69942c, 0}, kNumHumans = {0x6992c4, 0}, kRemoteOn = {0x69959c, 0};
constexpr uint32_t kSize = 0x1531;
constexpr int32_t kBattleWindow = -120;
}  // namespace hb

// The outcome ours drew, for the image's callManager.
struct PendingBattle {
    bool set = false;
    int32_t left = -1, right = -1;
    h3::game::HeroState leftState, rightState;
    std::array<int32_t, 7> rightTypes{}, rightCounts{};
    int32_t winner = 0, raisedCount = 0, raisedType = -1;
    bool retreated = false, surrendered = false;
};
PendingBattle g_battle;
int g_arrangeArms[3] = {};  // AI-6: battles with a computer attacker / a computer defender of higher Tactics / a human defender
int g_imageBattles = 0;
struct SetupArgs {
    int32_t left = -1, rightPlayer = -1, rightTown = -1, rightHero = -1, seed = 0, alternate = 0;
    int32_t* leftArmy = nullptr;
    int32_t* rightArmy = nullptr;
};
SetupArgs g_setup;
std::vector<uint8_t> g_standInCombatManager;
bool g_fakeAdvWindow = false;  // FakeAdvWindow put a stand-in m_advWindow into the image's advManager
// setHeroContext for a local human current player (hero::deallocate's mobilizeCurrHero after a human battle's
// heroLoses, the visits that move or teleport the hero) draws m_advWindow (+0x44) through its vtable (drawWindow, slot
// 5) without a check: a stand-in window of no-op slots while the image's visit runs (the stand's advManager has none).
void FakeAdvWindow() {
    static uint32_t fakeVtable[32], fakeWindow[16];
    uint8_t* adv = ImageAdv();
    if (h3mtest::U32At(adv + 0x44) != 0) return;
    for (uint32_t& e : fakeVtable) e = uint32_t(uintptr_t(&Nop3));
    fakeWindow[0] = uint32_t(uintptr_t(fakeVtable));
    nmtest::Put32(adv + 0x44, uint32_t(uintptr_t(fakeWindow)));
    g_fakeAdvWindow = true;
}

EndGameDialog BattleRecord(int32_t left, int32_t rightPlayer, int32_t rightTown, int32_t rightHero, int32_t seed,
                           int32_t alternate, const int32_t* leftTypes, const int32_t* leftCounts,
                           const int32_t* rightTypes, const int32_t* rightCounts) {
    EndGameDialog d;
    d.text = "battle L";
    for (int k = 0; k < 7; ++k) d.text += " " + std::to_string(leftTypes[k]) + "/" + std::to_string(leftCounts[k]);
    d.text += " R";
    for (int k = 0; k < 7; ++k) d.text += " " + std::to_string(rightTypes[k]) + "/" + std::to_string(rightCounts[k]);
    d.args = {hb::kBattleWindow, left, rightPlayer, rightTown, rightHero, seed, alternate, 0, 0, 0, 0};
    return d;
}

int __fastcall ImgSetupCombat(void*, void*, uint32_t, void* leftHero, int32_t* leftArmy, int32_t rightPlayer,
                              const uint8_t* rightTown, void* rightHero, int32_t* rightArmy, int32_t, int32_t,
                              int32_t seed, int32_t alternate) {
    g_setup.left = ImageHeroIndex(leftHero);
    g_setup.rightPlayer = rightPlayer;
    const uint8_t* towns = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + 0x21614)));
    g_setup.rightTown = rightTown ? int32_t((rightTown - towns) / 0x168) : -1;
    g_setup.rightHero = ImageHeroIndex(rightHero);
    g_setup.seed = seed;
    g_setup.alternate = alternate & 0xff;
    g_setup.leftArmy = leftArmy;
    g_setup.rightArmy = rightArmy;
    if (*At<uint32_t>(hb::kCombatManager) == 0) {
        g_standInCombatManager.assign(0x14000, 0);
        *At<uint32_t>(hb::kCombatManager) = uint32_t(uintptr_t(g_standInCombatManager.data()));
    }
    return 0;
}
int __fastcall ImgCallManager(void*, void*, void*) {
    ++g_imageBattles;
    if (std::getenv("H3_HB_TRACE")) {
        const uint8_t* e = ImageAdv();
        std::fprintf(stderr, "[hb] image at callManager: mobile %d route %d cursor %d winner %d\n", e[0x20c],
                     h3mtest::I32At(e + 0x4c), e[0x1ec], g_battle.winner);
    }
    static const int32_t none[14] = {-1, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0};
    const int32_t* l = g_setup.leftArmy ? g_setup.leftArmy : none;
    const int32_t* rr = g_setup.rightArmy ? g_setup.rightArmy : none;
    g_image.dialogs.push_back(BattleRecord(g_setup.left, g_setup.rightPlayer, g_setup.rightTown, g_setup.rightHero,
                                           g_setup.seed, g_setup.alternate, l, l + 7, rr, rr + 7));
    uint8_t* cm = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(hb::kCombatManager)));
    if (!g_battle.set) {  // ours did not fight: the image's record shows it; the visiting hero's side loses
        nmtest::Put32(cm + 0x13d48, 1);
        nmtest::Put32(cm + 0x13d4c, 0);
        // A plain loss: without these the image reads whatever retreat or surrender an earlier test's battle left.
        *At<uint8_t>(hb::kRetreated) = 0;
        *At<uint8_t>(hb::kSurrendered) = 0;
        return 0;
    }
    if (g_battle.left >= 0) nmtest::WriteHero(nmtest::HeroAt(g_moveImage, g_battle.left), g_battle.leftState);
    if (g_battle.right >= 0) nmtest::WriteHero(nmtest::HeroAt(g_moveImage, g_battle.right), g_battle.rightState);
    if (g_setup.rightArmy) {
        for (int k = 0; k < 7; ++k) {
            g_setup.rightArmy[k] = g_battle.rightTypes[size_t(k)];
            g_setup.rightArmy[7 + k] = g_battle.rightCounts[size_t(k)];
        }
    }
    nmtest::Put32(cm + 0x13d48, uint32_t(g_battle.winner));
    nmtest::Put32(cm + 0x13d4c, uint32_t(g_battle.raisedCount));
    nmtest::Put32(cm + 0x13d50, uint32_t(g_battle.raisedType));
    *At<uint8_t>(hb::kRetreated) = uint8_t(g_battle.retreated);
    *At<uint8_t>(hb::kSurrendered) = uint8_t(g_battle.surrendered);
    g_battle.set = false;
    return 0;
}
// A local human hero's level-up window in the image (hero::checkLevel after a human battle): recorded as a window of
// type -110 with TLevelUpWindow's arguments, doModal answering from the scripted stream (the first skill, the second, a
// timeout, nothing), the destructor a no-op (the E2E stand's E2eLevelUp* do the same).
constexpr ref::Addr kOvCheckLevel = {0x4da990, 0};   // thiscall hero::checkLevel()
constexpr ref::Addr kOvLevelUpCtor = {0x4f8f10, 0};  // thiscall TLevelUpWindow(hero*, primary, icon1, icon2)
constexpr ref::Addr kOvLevelUpDtor = {0x4f9dc0, 0};  // thiscall TLevelUpWindow::~TLevelUpWindow()
constexpr ref::Addr kOvDoModal = {0x5ffa20, 0};      // thiscall heroWindow::doModal(fadeIn)
EndGameDialog OvLevelUpRecord(int32_t primary, int32_t icon1, int32_t icon2) {
    EndGameDialog d;
    d.args = {-110, primary, icon1, icon2, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
int32_t OvLevelUpAnswer(int32_t a) {
    static const int32_t kAnswers[4] = {h3::game::kLevelUpFirstSkill, h3::game::kLevelUpSecondSkill,
                                        h3::game::kDialogTimeout, 0};
    return kAnswers[uint32_t(a) % 4];
}
void* __fastcall OvLevelUpCtor(void* self, void*, void*, int32_t primary, int32_t icon1, int32_t icon2) {
    g_image.dialogs.push_back(OvLevelUpRecord(primary, icon1, icon2));
    return self;
}
void __fastcall OvLevelUpModal(void*, void*, int) {
    nmtest::Put32(g_windowManager + 0x38, uint32_t(OvLevelUpAnswer(g_image.Answer())));
}

// game::waitForPlayer's gate: normalDialog(text, 1, -1, -1, 10, player, ...) with g_blackoutPlayer, more than one human
// player and no network game; the screen around it is not run.
bool g_netVisits = false;  // Diff_ObjectVisits_Net: g_remoteOn as doCombat reads it (see nb)
void __fastcall ImgWaitForPlayer(void*, void*, const char* text, int32_t player) {
    if (!*At<int32_t>(hb::kBlackoutPlayer) || *At<int32_t>(hb::kNumHumans) <= 1 || *At<int32_t>(hb::kRemoteOn) || g_netVisits)
        return;
    ImgDialog(text, 1, -1, -1, 10, player, -1, 0, -1, 0, -1, 0);
}

// doCombat's network arms (Diff_ObjectVisits_Net). The players may be humans of another machine (human, not local).
// g_remoteOn stays 0 for the rest of the visit (its other readers - the hut of magi's popup latch, the cover of
// darkness' message, the garrison hero's map change - are not this test's); doCombat's own reads see 1: its one
// read (the level-ups' exchange, GOG 0x4ae331 `mov eax, [g_remoteOn]`) is pointed at a test global, and
// waitForPlayer's gate (ImgWaitForPlayer) reads g_netVisits. Ours: VisitWorld::netBattle (set exactly in a network
// game). The image's callees are trapped at doCombat's call sites and recorded as ours are:
//   sendHeroTownData GOG 0x4aeb50 (the sides as passed), CWaitForRemoteBattleDlg's constructor GOG 0x556f20 (the
//   message member built as its own constructors do) and wait GOG 0x557090 (the scripted CCombatInitMsg read into
//   m_combatInitMsg by the image's readMessage GOG 0x512e00, or none: the player dropped), CLevelPickWaitDlg's
//   constructor GOG 0x556ab0 and waitForLevels GOG 0x556ba0 (m_playerDropped scripted), transmitRemoteData GOG
//   0x5545f0 (the level-ups' message, its bytes), the dialogs' bases' destructors (CNetMsgHandlerPause GOG 0x557ee0,
//   CAnimatedDlg GOG 0x554ab0) no-ops. The image's receiveHeroTownData, the records' copies and CCombatInitMsg's
//   destructor run for real. g_combatControlNetPos is compared after each visit.
namespace nb {
constexpr ref::Addr kSendHeroTown = {0x4ae840, 0}, kRemoteCtor = {0x557310, 0}, kRemoteWait = {0x557480, 0};
constexpr ref::Addr kPauseDtor = {0x558280, 0}, kAnimatedDtor = {0x554ea0, 0}, kLevelPickCtor = {0x556ea0, 0};
constexpr ref::Addr kWaitForLevels = {0x556f90, 0}, kTransmit = {0x5549e0, 0}, kReadMessage = {0x513010, 0};
constexpr ref::Addr kHeroCtor = {0x4d8860, 0}, kTownCtor = {0x5be280, 0};
constexpr ref::Addr kControlNetPos = {0x69778c, 0};  // g_combatControlNetPos[2]
constexpr uint32_t kCombatInitVtable = 0x63e508;      // the same in ENG and GOG
constexpr uint32_t kRemoteOnRead = 0xec1;             // doCombat + 0xec1: mov eax, [g_remoteOn]
// The visits' network arms (GOG offsets): dispatchEvent's transmitRemoteData calls (+0x159c the Observatory / Pillar
// of Fire, +0x1f71 a gate's exit hero) and CDPlay::getNetMsgHandler (+0xda8); the monoliths' functions.
constexpr ref::Addr kDispatchEventNet = {0x4a8160, 0}, kLithOneWay = {0x4a7ea0, 0}, kLithTwoWay = {0x4a8000, 0};
constexpr ref::Addr kGetNetMsgHandler = {0x553ba0, 0}, kDPlay = {0x69d858, 0};
constexpr uint32_t kDispatchTransmit1 = 0x159c, kDispatchTransmit2 = 0x1f71, kDispatchHandlerCall = 0xda8;
// ADV-F01 / F03: eraseObj's sendMapChange call (GOG 0x4aad7a, the CMCEraseObject) and the Cover of Darkness'
// transmitRemoteData (GOG 0x4a1538) with its g_remoteOn read (GOG 0x4a14ea).
constexpr ref::Addr kEraseObj = {0x4aa820, 0}, kSendMapChange = {0x481cb0, 0}, kCoverOfDarkness = {0x4a1120, 0};
constexpr uint32_t kEraseSendCall = 0x1ca, kCoverTransmit = 0x88, kCoverRemoteOnRead = 0x3a;
constexpr int32_t kRsEraseObject = 0x422;
uint32_t g_fakeDPlay = 0x10;  // g_dPlay's stand-in: only tested for NULL and handed to the patched call
std::vector<std::string> g_image, g_ours;             // the network calls of a visit
struct Remote {
    bool received = false;
    std::vector<uint8_t> wire;
};
std::vector<Remote> g_remote;    // ours draws, the image takes (in order)
std::vector<uint8_t> g_dropped;  // waitForLevels' answers, the same way
size_t g_remoteAt = 0, g_droppedAt = 0;
int32_t g_remoteOnRead = 1;  // what doCombat's read of g_remoteOn sees
int g_sends = 0, g_remoteBattles = 0, g_remoteDrops = 0, g_levelSends = 0, g_levelWaits = 0, g_pastWinners = 0;

std::string Army(const int32_t* types, const int32_t* counts) {
    std::string t;
    for (int k = 0; k < 7; ++k) t += " " + std::to_string(types[k]) + "/" + std::to_string(counts[k]);
    return t;
}
std::string SendRecord(uint32_t point, int32_t left, const std::string& leftArmy, int32_t rightPlayer, int32_t town,
                       int32_t rightHero, const std::string& rightArmy, int32_t seed, int32_t toWho, int32_t winner,
                       int32_t retreat, int32_t surrender) {
    return "send " + std::to_string(point & h3::adv::kPointMask) + " L" + std::to_string(left) + leftArmy + " P" +
           std::to_string(rightPlayer) + " T" + std::to_string(town) + " H" + std::to_string(rightHero) + rightArmy +
           " seed " + std::to_string(seed) + " to " + std::to_string(toWho) + " " + std::to_string(winner) + " " +
           std::to_string(retreat & 0xff) + std::to_string(surrender & 0xff);
}
std::string Hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string t;
    for (size_t k = 0; k < n; ++k) t += d[p[k] >> 4], t += d[p[k] & 15];
    return t;
}
int32_t TownIndex(const uint8_t* t) {
    const uint8_t* towns = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + 0x21614)));
    return t ? int32_t((t - towns) / 0x168) : -1;
}
void __fastcall ImgSendHeroTown(void*, void*, uint32_t point, void* leftHero, const int32_t* leftArmy,
                                int32_t rightPlayer, const uint8_t* rightTown, void* rightHero,
                                const int32_t* rightArmy, int32_t seed, int32_t toWho, int32_t winner, int32_t retreat,
                                int32_t surrender) {
    g_image.push_back(SendRecord(point, ImageHeroIndex(leftHero), Army(leftArmy, leftArmy + 7), rightPlayer,
                                 TownIndex(rightTown), ImageHeroIndex(rightHero), Army(rightArmy, rightArmy + 7), seed,
                                 toWho, winner, retreat, surrender));
}
void* __fastcall ImgRemoteCtor(uint8_t* dlg, void*) {
    std::memset(dlg, 0, 0xbd8);
    uint8_t* m = dlg + 0x80;  // CCombatInitMsg's inlined constructor (as Diff_NetCombat's NewRefMessage)
    nmtest::Put32(m, kCombatInitVtable);
    nmtest::Put32(m + 4, uint32_t(-1));
    nmtest::Put32(m + 0xc, uint32_t(h3::net::kRsCombatInit));
    for (int k = 0; k < 7; ++k) nmtest::Put32(m + 0x3c + 4 * k, uint32_t(-1));
    for (int k = 0; k < 7; ++k) nmtest::Put32(m + 0x74 + 4 * k, uint32_t(-1));
    ref::CallThis<void*>(kTownCtor, static_cast<void*>(m + 0xb0));
    ref::CallThis<void*>(kHeroCtor, static_cast<void*>(m + 0x218));
    ref::CallThis<void*>(kHeroCtor, static_cast<void*>(m + 0x6aa));
    return dlg;
}
void __fastcall ImgRemoteWait(uint8_t* dlg, void*, int32_t pos) {
    g_image.push_back("remote_wait " + std::to_string(pos));
    nmtest::Put32(dlg + 0x78, uint32_t(pos));
    if (g_remoteAt >= g_remote.size()) return;  // ours did not wait: the record shows it
    Remote& r = g_remote[g_remoteAt++];
    if (!r.received) return;
    std::vector<uint8_t> wire = r.wire;
    ref::CallThis<uint8_t>(kReadMessage, static_cast<void*>(dlg + 0x80), static_cast<void*>(wire.data()));
    dlg[0xbd0] = 1;
}
void* __fastcall ImgLevelPickCtor(uint8_t* dlg, void*) {
    std::memset(dlg, 0, 0x90);
    nmtest::Put32(dlg + 0x78, uint32_t(-1));
    return dlg;
}
void __fastcall ImgWaitForLevels(uint8_t* dlg, void*, int32_t owner) {
    g_image.push_back("levels " + std::to_string(owner));
    nmtest::Put32(dlg + 0x78, uint32_t(owner));
    dlg[0x8c] = g_droppedAt < g_dropped.size() ? g_dropped[g_droppedAt++] : 0;
}
int g_eraseChanges = 0, g_coverSends = 0;  // ADV-F01 / F03: the image's records (reached cases)
int __fastcall ImgTransmit(const uint8_t* msg, int32_t toWho, int32_t compress, int32_t guaranteed) {
    if (h3mtest::U32At(msg + 8) == 0x3feu) ++g_coverSends;
    g_image.push_back("transmit to " + std::to_string(toWho) + " " + std::to_string(compress & 0xff) +
                      std::to_string(guaranteed & 0xff) + " " + Hex(msg, h3mtest::U32At(msg + 0xc)));
    return 1;
}
void __fastcall ImgNoDtor(void*, void*) {}
// A change with the bytes its constructor leaves to the stack masked, on both sides (the image's reach the peer as
// they are; ours are 0, or the sign of a negative signed char): CMCClaimMine's and CMCClaimTown's three bytes after
// the signed-char mine / town (+0x15..+0x17), and the type_point bit fields of CMCBuildBoat (+0x14) and CMCDeadHero
// (+0x18): x in 10 bits of 16, y in 10 and z in 4 bits of the next 16.
std::string ChangeHex(const uint8_t* msg, size_t size) {
    std::vector<uint8_t> m(msg, msg + size);
    const uint32_t type = m.size() >= 0xc ? h3mtest::U32At(m.data() + 8) : 0;
    if ((type == 0x41c || type == 0x41d) && m.size() >= 0x18) m[0x15] = m[0x16] = m[0x17] = 0;
    const size_t point = type == 0x421 ? 0x14 : type == 0x423 ? 0x18 : 0;
    if (point && m.size() >= point + 4) {
        m[point + 1] &= 0x03;
        m[point + 3] &= 0x3f;
    }
    return Hex(m.data(), m.size());
}
std::string ImageChangeHex(const uint8_t* msg) { return ChangeHex(msg, h3mtest::U32At(msg + 0xc)); }
// L2B-A01: CTurnDurationPause inlined in doCombat: g_turnDuration.pause() at its entry (GOG 0x4ad4ac) and resume() at
// its two returns (GOG 0x4ad63f, 0x4ae942), recorded with the network calls (ours: VisitWorld::turnPause/turnResume).
constexpr ref::Addr kTurnPause = {0x558170, 0}, kTurnResume = {0x558190, 0};  // thiscall CTurnDuration::pause/resume
void __fastcall ImgTurnPause(void*, void*) { g_image.push_back("turn pause"); }
void __fastcall ImgTurnResume(void*, void*) { g_image.push_back("turn resume"); }
// sendMapChange(change) (ecx; its gate - adventure control and g_remoteOn - is the host's on our side): the change.
void __fastcall ImgSendMapChange(const uint8_t* msg) {
    ++g_eraseChanges;
    g_image.push_back("mapchange " + ImageChangeHex(msg));
}
// ADV-G11: every other sendMapChange of the image (the mines' and dwellings' claims, the shipyard's CMCBuildBoat, the
// pickups, the monsters, the border guards, ...): trapped at its entry (its gate - adventure control and g_remoteOn -
// skipped as the host's), recorded the same way. Ours records every change through OwnContext::sendMapChange.
int g_otherChanges = 0;
uint32_t TrapSendMapChange(const calltrap::Call& c) {
    const uint8_t* msg = reinterpret_cast<const uint8_t*>(uintptr_t(c.ecx));
    ++g_otherChanges;
    g_image.push_back("mapchange " + ImageChangeHex(msg));
    return 0;
}
// The Hut of the Magi's handler: a stand-in whose m_inPopup (+4) the visit clears; recorded.
std::array<uint8_t, 0x10> g_fakeHandler{};
uint8_t* __fastcall ImgGetNetMsgHandler(void*) {
    g_image.push_back("clear popup");
    g_fakeHandler[4] = 1;
    return g_fakeHandler.data();
}

// The patches (doCombat's call sites) and the byte patch of its g_remoteOn read.
void AddPatches(Patches& p) {
    p.Add(hb::kDoCombat, kSendHeroTown, 0, hb::kSize, reinterpret_cast<const void*>(&ImgSendHeroTown));
    p.Add(hb::kDoCombat, kRemoteCtor, 0, hb::kSize, reinterpret_cast<const void*>(&ImgRemoteCtor));
    p.Add(hb::kDoCombat, kRemoteWait, 0, hb::kSize, reinterpret_cast<const void*>(&ImgRemoteWait));
    p.Add(hb::kDoCombat, kPauseDtor, 0, hb::kSize, reinterpret_cast<const void*>(&ImgNoDtor));
    p.Add(hb::kDoCombat, kAnimatedDtor, 0, hb::kSize, reinterpret_cast<const void*>(&ImgNoDtor));
    p.Add(hb::kDoCombat, kLevelPickCtor, 0, hb::kSize, reinterpret_cast<const void*>(&ImgLevelPickCtor));
    p.Add(hb::kDoCombat, kWaitForLevels, 0, hb::kSize, reinterpret_cast<const void*>(&ImgWaitForLevels));
    p.Add(hb::kDoCombat, kTransmit, 0, hb::kSize, reinterpret_cast<const void*>(&ImgTransmit));
    p.Add(hb::kDoCombat, kTurnPause, 0, hb::kSize, reinterpret_cast<const void*>(&ImgTurnPause));
    // A call patch takes the first call in its range: the two returns' resume (doCombat +0x1cf and +0x14d2) one each.
    p.Add(hb::kDoCombat, kTurnResume, 0, 0x1d4, reinterpret_cast<const void*>(&ImgTurnResume));
    p.Add(hb::kDoCombat, kTurnResume, 0x1d4, hb::kSize, reinterpret_cast<const void*>(&ImgTurnResume));
    // The visits' CSetVisibilityMsg (branch coverage round 18): dispatchEvent's two transmits (the Observatory and
    // the Pillar of Fire share one; a subterranean gate's exit hero) and the monoliths' (one each), and the Hut of the
    // Magi's CDPlay::getNetMsgHandler.
    for (uint32_t at : {kDispatchTransmit1, kDispatchTransmit2})
        p.Add(kDispatchEventNet, kTransmit, at, at + 5, reinterpret_cast<const void*>(&ImgTransmit));
    p.Add(kLithOneWay, kTransmit, 0, 0x154, reinterpret_cast<const void*>(&ImgTransmit));
    p.Add(kLithTwoWay, kTransmit, 0, 0x155, reinterpret_cast<const void*>(&ImgTransmit));
    p.Add(kDispatchEventNet, kGetNetMsgHandler, kDispatchHandlerCall, kDispatchHandlerCall + 5,
          reinterpret_cast<const void*>(&ImgGetNetMsgHandler));
    p.Add(kEraseObj, kSendMapChange, kEraseSendCall, kEraseSendCall + 5, reinterpret_cast<const void*>(&ImgSendMapChange));
    // L1-10: doEventPrison's CMCRecruitHero (ENG 0x4a3b20, 0x376 bytes).
    p.Add(ref::Addr{0x4a3b20, 0}, kSendMapChange, 0, 0x376, reinterpret_cast<const void*>(&ImgSendMapChange));
    // hero::placeInMap's CMCRecruitHero (GOG 0x4d7900, ENG 0x4d7b70, 0x11b bytes): a hero hired in a tavern or a town
    // (ours: adv::PlaceHeroInPlay's SendRecruitHero, recorded by the same 0x424 filter).
    p.Add(ref::Addr{0x4d7b70, 0}, kSendMapChange, 0, 0x11b, reinterpret_cast<const void*>(&ImgSendMapChange));
    p.Add(kCoverOfDarkness, kTransmit, kCoverTransmit, kCoverTransmit + 5, reinterpret_cast<const void*>(&ImgTransmit));
}
// An absolute operand (g_remoteOn, g_dPlay) of the instruction at `at` (1 or 2 bytes in) pointed at `to`; nullptr
// when the instruction does not read `from` there.
std::unique_ptr<uistand::BytePatch> PatchOperand(uint32_t at, uint32_t from, const void* to) {
    const uint8_t* b = reinterpret_cast<const uint8_t*>(uintptr_t(at));
    for (uint32_t k = 1; k <= 2; ++k)
        if (h3mtest::U32At(b + k) == from) {
            std::vector<uint8_t> bytes(4);
            const uint32_t v = uint32_t(uintptr_t(to));
            std::memcpy(bytes.data(), &v, 4);
            return std::make_unique<uistand::BytePatch>(at + k, bytes);
        }
    return nullptr;
}
// The visits' reads of g_remoteOn (dispatchEvent's four, the monoliths' two) see g_remoteOnRead, dispatchEvent's two
// of g_dPlay a stand-in CDPlay pointer (the Hut of the Magi). Empty: an instruction is not where it was.
std::vector<std::unique_ptr<uistand::BytePatch>> PatchVisitNetReads() {
    std::vector<std::unique_ptr<uistand::BytePatch>> v;
    const uint32_t d = uint32_t(kDispatchEventNet), one = uint32_t(kLithOneWay), two = uint32_t(kLithTwoWay);
    const uint32_t cover = uint32_t(kCoverOfDarkness) + kCoverRemoteOnRead;
    for (uint32_t at : {d + 0xd7d, d + 0x14d5, d + 0x1555, d + 0x1f2a, one + 0x88, two + 0x8b, cover})
        v.push_back(PatchOperand(at, uint32_t(hb::kRemoteOn), &g_remoteOnRead));
    for (uint32_t at : {d + 0xd86, d + 0xda2}) v.push_back(PatchOperand(at, uint32_t(kDPlay), &g_fakeDPlay));
    for (const auto& b : v)
        if (!b) return {};
    return v;
}

// Coverage round 29: a human's walk whose player stops being the local human at its last step (the network game's
// route: the walk's battle kills the local seat's last hero, checkEndGame -> playerDead -> handleRemoteDeadPlayerExit
// GOG 0x4f4c00 hands g_currentPlayer and g_netLocalGamePos to the next human, a remote seat). The image's side: the
// adventure window's updateHeroLocator(-1, 1, 1) after each moveHero of doAdvCommand's walk (the call returns to GOG
// 0x407ef4) counts the steps and clears the player's m_isLocal (+0xe1) after the step ours did it at.
int g_c29Steps = 0, g_c29At = -1, g_c29Player = -1;
uint8_t* g_c29Game = nullptr;
#pragma optimize("y", off)
__declspec(noinline) void __fastcall C29HeroLocator(void*, void*, int, int, int) {
    if (uint32_t(uintptr_t(_ReturnAddress())) != 0x407ef4u) return;
    if (++g_c29Steps == g_c29At && g_c29Game) nmtest::PlayerAt(g_c29Game, g_c29Player)[0xe1] = 0;
}
#pragma optimize("", on)

// Only the operand is replaced: the opcode byte starts a basic block, which a coverage run (H3_COVERAGE) arms.
// kRemoteOnRead, or the end's read before showComputerScreen (+0x144e, GOG 0x4ae8be: mov eax, [g_remoteOn]).
constexpr uint32_t kRemoteOnEndRead = 0x144e;
std::unique_ptr<uistand::BytePatch> PatchRemoteOnRead(uint32_t offset = kRemoteOnRead) {
    const uint32_t at = uint32_t(hb::kDoCombat) + offset;
    const uint8_t* b = reinterpret_cast<const uint8_t*>(uintptr_t(at));
    if (h3mtest::U32At(b + 1) != uint32_t(hb::kRemoteOn)) return nullptr;
    std::vector<uint8_t> bytes(4);
    const uint32_t v = uint32_t(uintptr_t(&g_remoteOnRead));
    std::memcpy(bytes.data(), &v, 4);
    return std::make_unique<uistand::BytePatch>(at + 1, bytes);
}

// Our side's hooks (VisitWorld::NetBattle) over the same records; the remote battle's outcome is drawn here (the
// message the defender's machine sends back: the sides as the battle left them - armies thinned or lost, experience,
// the owners' gold, the winner -1..1, retreat / surrender - a record left out one time in eight) and given to the
// image's wait.
struct Ours {
    h3::adv::VisitWorld::NetBattle nb;
    std::array<int32_t, 2> control{};
    std::mt19937 rng;
    void Wire(NewMapGame& game) {
        nb.controlNetPos = &control;
        nb.sendHeroTownData = [&game](const h3::adv::VisitWorld::HumanBattle& in) {
            if (in.leftHero < 0 || size_t(in.leftHero) >= game.heroes.size()) return false;
            const HeroState& left = game.heroes[size_t(in.leftHero)];
            ++g_sends;
            g_ours.push_back(SendRecord(in.point, in.leftHero, Army(left.armyTypes, left.armyCounts), in.rightPlayer,
                                        in.rightTown, in.rightHero,
                                        Army(in.rightArmy->types.data(), in.rightArmy->counts.data()), in.seed,
                                        in.rightPlayer, 0, 0, 0));
            return true;
        };
        nb.remoteBattle = [this, &game](const h3::adv::VisitWorld::HumanBattle& in, h3::net::CombatInitMessage& out) {
            g_ours.push_back("remote_wait " + std::to_string(in.rightPlayer));
            Remote rm;
            rm.received = rng() % 5 != 0;
            if (!rm.received) {
                ++g_remoteDrops;
                g_remote.push_back(rm);
                return 0;
            }
            ++g_remoteBattles;
            auto between = [this](int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); };
            auto thin = [this](int32_t* types, int32_t* counts) {
                for (int k = 0; k < 7; ++k) {
                    if (types[k] == -1) continue;
                    const uint32_t c = rng() % 6;
                    if (c == 0) {
                        types[k] = -1;
                        counts[k] = 0;
                    } else if (c <= 2 && counts[k] > 1) {
                        counts[k] = 1 + int32_t(rng() % uint32_t(counts[k]));
                    }
                }
            };
            h3::net::CombatInitMessage m;
            h3::net::CombatInit& d = m.data;
            const HeroState& left = game.heroes[size_t(in.leftHero)];
            d.point = in.point;
            d.leftHero = uint8_t(rng() % 8 != 0);
            d.rightTown = uint8_t(in.rightTown >= 0 && rng() % 8 != 0);
            d.rightHero = uint8_t(in.rightHero >= 0 && rng() % 8 != 0);
            d.seed = in.seed;
            d.winner = between(-1, 1);
            // Now and then a winner past -1..1 (the message's signed char; branch coverage round 18: doCombat's
            // checkForHeroDefeatWin with the unassigned winningPlayer / loser). Not under a "defeat a hero" condition,
            // where the original reads (hero*)1 and faults (ours refuses).
            if (rng() % 10 == 0 && int8_t(game.map.header.U8(0x30)) != 5) {
                static const int8_t kPast[] = {2, 3, -2, 127, -128};
                d.winner = kPast[rng() % 5];
                ++g_pastWinners;
            }
            d.retreatWin = uint8_t(rng() % 4 == 0);
            d.combatSurrender = uint8_t(rng() % 6 == 0);
            d.leftOwner = rng() % 4 ? left.owner : between(-1, 7);
            d.leftGold = int32_t(rng() % 100000);
            d.rightOwner = rng() % 4 ? in.rightPlayer : between(-1, 7);
            d.rightGold = int32_t(rng() % 100000);
            h3::save::NetCombatRecords& rec = d.records;
            rec.leftHero = left;
            rec.leftHero.experience = int32_t(uint32_t(left.experience) + rng() % 20000);
            for (int k = 0; k < 7; ++k) {
                rec.leftArmy.types[k] = left.armyTypes[k];
                rec.leftArmy.counts[k] = left.armyCounts[k];
                rec.rightArmy.types[k] = in.rightArmy->types[size_t(k)];
                rec.rightArmy.counts[k] = in.rightArmy->counts[size_t(k)];
            }
            thin(rec.leftArmy.types, rec.leftArmy.counts);
            thin(rec.rightArmy.types, rec.rightArmy.counts);
            if (in.rightTown >= 0 && size_t(in.rightTown) < game.towns.size()) rec.town = game.towns[size_t(in.rightTown)];
            if (in.rightHero >= 0 && size_t(in.rightHero) < game.heroes.size()) {
                rec.rightHero = game.heroes[size_t(in.rightHero)];
                thin(rec.rightHero.armyTypes, rec.rightHero.armyCounts);
                rec.rightHero.experience = int32_t(uint32_t(rec.rightHero.experience) + rng() % 20000);
            }
            m.netmsg.from = in.rightPlayer;
            h3::net::NetTransport t;
            t.transmit = [&rm](h3::net::NetMsg* msg, int32_t, bool, bool) {
                const uint8_t* b = reinterpret_cast<const uint8_t*>(msg);
                rm.wire.assign(b, b + msg->size);
                return 1;
            };
            m.Send(t, in.leftHero, false, true);
            if (rm.wire.empty()) return -1;
            g_remote.push_back(rm);
            std::vector<uint8_t> wire = rm.wire;
            out.ReadMessage(reinterpret_cast<h3::net::NetMsg*>(wire.data()));  // NetSession::ReadCombatInit's
            return 1;
        };
        nb.sendVisibility = [](uint32_t point, int32_t player, int32_t range) {
            uint8_t m[0x20] = {};
            const int32_t head[5] = {-1, 0, 0x3fd, 0x20, 0};
            std::memcpy(m, head, 20);
            std::memcpy(m + 0x14, &point, 4);
            std::memcpy(m + 0x18, &player, 4);
            std::memcpy(m + 0x1c, &range, 4);
            g_ours.push_back("transmit to 127 01 " + Hex(m, 0x20));
        };
        nb.sendResetVisibility = [](uint32_t point, int32_t player, int32_t range) {
            uint8_t m[0x20] = {};
            const int32_t head[5] = {-1, 0, 0x3fe, 0x20, 0};
            std::memcpy(m, head, 20);
            std::memcpy(m + 0x14, &point, 4);
            std::memcpy(m + 0x18, &player, 4);
            std::memcpy(m + 0x1c, &range, 4);
            g_ours.push_back("transmit to 127 01 " + Hex(m, 0x20));
        };
        nb.clearPopup = [] { g_ours.push_back("clear popup"); };
        nb.sendLevelUpdate = [](const std::array<uint8_t, 0x3c>& msg, int32_t toWho) {
            ++g_levelSends;
            g_ours.push_back("transmit to " + std::to_string(toWho) + " 01 " + Hex(msg.data(), msg.size()));
        };
        nb.waitForLevels = [this](int32_t owner) {
            ++g_levelWaits;
            g_ours.push_back("levels " + std::to_string(owner));
            const uint8_t dropped = uint8_t(rng() % 3 == 0);
            g_dropped.push_back(dropped);
            return dropped != 0;
        };
    }
};

// Before a visit: the records and the control seats reset on both sides.
void Reset(Ours& o) {
    g_image.clear();
    g_ours.clear();
    g_remote.clear();
    g_dropped.clear();
    g_remoteAt = g_droppedAt = 0;
    o.control = {-5, -5};
    *At<int32_t>(kControlNetPos) = -5;
    *At<int32_t>(uint32_t(kControlNetPos) + 4) = -5;
}
std::string Compare(const Ours& o) {
    std::string d;
    if (g_image != g_ours) {
        d = "network calls:";
        for (const auto& l : g_image) d += " [" + l + "]";
        d += " vs";
        for (const auto& l : g_ours) d += " [" + l + "]";
        return d;
    }
    const int32_t a = *At<int32_t>(kControlNetPos), b = *At<int32_t>(uint32_t(kControlNetPos) + 4);
    if (a != o.control[0] || b != o.control[1])
        return "g_combatControlNetPos " + std::to_string(a) + "," + std::to_string(b) + " vs " +
               std::to_string(o.control[0]) + "," + std::to_string(o.control[1]);
    return d;
}
}  // namespace nb

// Our side's battle (VisitWorld::humanCombat): the record, then an outcome drawn from `rng` written into our model
// and kept for the image: the winner (the visiting hero's side 5 in 10, the other 3, none 2), a defeated hero's
// retreat or surrender, the winners' stacks thinned or lost (one kept), the losers' armies gone unless they fled,
// experience for a winning hero (sometimes a lot), and the creatures necromancy raised (types past the table too).
std::optional<h3::adv::VisitWorld::HumanBattleResult> OurHumanBattle(NewMapGame& game,
                                                                    const h3::adv::VisitWorld::HumanBattle& in,
                                                                    std::vector<EndGameDialog>& dialogs,
                                                                    std::mt19937& rng) {
    if (in.leftHero < 0 || size_t(in.leftHero) >= game.heroes.size() || !in.rightArmy) return std::nullopt;
    h3::game::HeroState& left = game.heroes[size_t(in.leftHero)];
    h3::game::HeroState* right = in.rightHero >= 0 && size_t(in.rightHero) < game.heroes.size()
                                     ? &game.heroes[size_t(in.rightHero)]
                                     : nullptr;
    dialogs.push_back(BattleRecord(in.leftHero, in.rightPlayer, in.rightTown, in.rightHero, in.seed,
                                   int32_t(in.alternateLayout), left.armyTypes, left.armyCounts,
                                   in.rightArmy->types.data(), in.rightArmy->counts.data()));
    h3::adv::VisitWorld::HumanBattleResult res;
    const uint32_t w = rng() % 10;
    res.winner = w < 5 || g_forceWin ? 0 : w < 8 ? 1 : -1;
    const bool leftLost = res.winner != 0, rightLost = res.winner != 1;
    if (leftLost || (rightLost && right)) {
        const uint32_t f = rng() % 8;
        res.retreated = f < 2;
        res.surrendered = f == 2;
    }
    const bool fled = res.retreated || res.surrendered;
    auto thin = [&rng](int32_t* types, int32_t* counts) {
        int kept = -1;
        for (int k = 0; k < 7; ++k)
            if (types[k] != -1 && kept < 0) kept = k;
        for (int k = 0; k < 7; ++k) {
            if (types[k] == -1) continue;
            const uint32_t c = rng() % 6;
            if (c == 0 && k != kept) {
                types[k] = -1;
                counts[k] = 0;
            } else if (c <= 2 && counts[k] > 1) {
                counts[k] = 1 + int32_t(rng() % uint32_t(counts[k]));
            }
        }
    };
    auto lose = [](int32_t* types, int32_t* counts) {
        for (int k = 0; k < 7; ++k) {
            types[k] = -1;
            counts[k] = 0;
        }
    };
    if (leftLost && !fled) lose(left.armyTypes, left.armyCounts);
    else if (!leftLost) thin(left.armyTypes, left.armyCounts);
    if (rightLost && !(fled && right)) lose(in.rightArmy->types.data(), in.rightArmy->counts.data());
    else if (!rightLost) thin(in.rightArmy->types.data(), in.rightArmy->counts.data());
    // The right army is the defending hero's own (a town's garrison hero's too: town::getArmy), as app/combat.cpp
    // writes it back.
    if (right)
        for (int k = 0; k < 7; ++k) {
            right->armyTypes[k] = in.rightArmy->types[size_t(k)];
            right->armyCounts[k] = in.rightArmy->counts[size_t(k)];
        }
    auto experience = [&rng]() -> int32_t {
        const uint32_t e = rng() % 8;
        return e == 0 ? 0
               : e < 5 ? int32_t(rng() % 5000)
               : e < 7 ? int32_t(20000 + rng() % 200000)
                       : int32_t(rng() % 0x40000000);
    };
    if (!leftLost) left.experience = int32_t(uint32_t(left.experience) + uint32_t(experience()));
    if (!rightLost && right) right->experience = int32_t(uint32_t(right->experience) + uint32_t(experience()));
    if (res.winner == 0 && rng() % 3 == 0) {
        res.raisedCount = rng() % 3 == 0 ? 1 : int32_t(2 + rng() % 300);
        const uint32_t t = rng() % 8;
        res.raisedType = t == 0 ? -1 : t == 1 ? int32_t(150 + rng() % 60) : int32_t(rng() % 145);
    }
    g_battle.set = true;
    g_battle.left = in.leftHero;
    g_battle.right = right ? in.rightHero : -1;
    g_battle.leftState = left;
    if (right) g_battle.rightState = *right;
    for (int k = 0; k < 7; ++k) {
        g_battle.rightTypes[size_t(k)] = in.rightArmy->types[size_t(k)];
        g_battle.rightCounts[size_t(k)] = in.rightArmy->counts[size_t(k)];
    }
    g_battle.winner = res.winner;
    g_battle.raisedCount = res.raisedCount;
    g_battle.raisedType = res.raisedType;
    g_battle.retreated = res.retreated;
    g_battle.surrendered = res.surrendered;
    return res;
}

// The thieves' guild's window (the Den of Thieves), recorded as a window of type -108 with the guilds: the object
// gets a vtable of no-ops (doModal, the destructor).
constexpr int32_t kThievesWindow = -108;
EndGameDialog ThievesRecord(int32_t guilds) {
    EndGameDialog d;
    d.text = "thieves";
    d.args = {kThievesWindow, guilds, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void __fastcall ImgNoOp4(void*, void*, int) {}
struct ImgThievesVtable {
    const void* slots[32];
    ImgThievesVtable() {
        for (const void*& s : slots) s = reinterpret_cast<const void*>(&ImgNoOp4);
    }
};
ImgThievesVtable g_imgThievesVtable;
void* __fastcall ImgThievesCtor(void* self, void*, int guilds) {
    const uint32_t vt = uint32_t(uintptr_t(g_imgThievesVtable.slots));
    std::memcpy(self, &vt, 4);
    g_image.dialogs.push_back(ThievesRecord(guilds));
    return self;
}

// The garrison window (doEventGarrison), recorded as a window of type -109 with the hero and the garrison; the join
// window over an army (-110: the hero, the flag, the army in the text) or over one stack (-111: the type, the amount).
constexpr int32_t kGarrisonWindow = -109, kJoinWindow = -110, kJoinStackWindow = -111;
EndGameDialog GarrisonRecord(int32_t hero, int32_t garrison) {
    EndGameDialog d;
    d.text = "garrison";
    d.args = {kGarrisonWindow, hero, garrison, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
EndGameDialog JoinRecord(int32_t hero, const int32_t* types, const int32_t* counts, bool leaveGuards) {
    EndGameDialog d;
    d.text = "join";
    for (int k = 0; k < 7; ++k) d.text += " " + std::to_string(types[k]) + "x" + std::to_string(counts[k]);
    d.args = {kJoinWindow, hero, int32_t(leaveGuards), 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
EndGameDialog JoinStackRecord(int32_t hero, int32_t type, int32_t amount) {
    EndGameDialog d;
    d.text = "join";
    d.args = {kJoinStackWindow, hero, type, amount, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void __fastcall ImgDoEventGarrison(const void* he, const uint8_t* garrison) {
    const uint8_t* begin = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + ov::kGarrisonsBegin)));
    g_image.dialogs.push_back(GarrisonRecord(ImageHeroIndex(he), int32_t((garrison - begin) / 0x40)));
}
void __fastcall ImgJoinByArmy(const void* he, const int32_t* army, int flags) {
    g_image.dialogs.push_back(JoinRecord(ImageHeroIndex(he), army, army + 7, flags != 0));
}
void __fastcall ImgJoinByType(const void* he, int32_t type, int32_t amount) {
    g_image.dialogs.push_back(JoinStackRecord(ImageHeroIndex(he), type, amount));
}

// The Hill Fort's window, recorded as a window of type -112 with getCurrHero (the current player's current hero);
// the object is zeroed (centerWindow finds no background) and doModal and the destructor are no-ops.
constexpr int32_t kHillFortWindow = -112;
EndGameDialog HillFortRecord(int32_t hero) {
    EndGameDialog d;
    d.text = "hill fort";
    d.args = {kHillFortWindow, hero, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void* __fastcall ImgHillFortCtor(void* self, void*) {
    const uint32_t player = *h3mtest::At<const uint32_t>(ref::Addr{0x69ccfc, 0});  // g_currentPlayer
    const int32_t hero = player ? int32_t(h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(player + 4)))) : -1;
    g_image.dialogs.push_back(HillFortRecord(hero));
    std::memset(self, 0, 0x2a0);
    return self;
}
void __fastcall ImgHillFortNoOp(void*, void*) {}

// The university's window, recorded as a window of type -113 with the hero and the university (zeroed object;
// doModal and the CAdvPopup destructor of dispatchEvent's university arm are no-ops).
constexpr int32_t kUniversityWindow = -113;
EndGameDialog UniversityRecord(int32_t hero, int32_t university) {
    EndGameDialog d;
    d.text = "university";
    d.args = {kUniversityWindow, hero, university, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void* __fastcall ImgUniversityCtor(void* self, void*, const void* he, const uint8_t* university, int) {
    const uint8_t* begin = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(g_moveImage + ov::kUniversitiesBegin)));
    g_image.dialogs.push_back(UniversityRecord(ImageHeroIndex(he), int32_t((university - begin) / 0x10)));
    std::memset(self, 0, 0xf8);
    return self;
}
void __fastcall ImgUniversityModal(void*, void*, int) {}

// The Altar of Sacrifice's window, recorded as a window of type -115 with the hero and the player (zeroed object;
// doModal and the destructor are no-ops).
constexpr int32_t kSacrificeWindow = -115;
EndGameDialog SacrificeRecord(int32_t hero, int32_t player) {
    EndGameDialog d;
    d.text = "altar";
    d.args = {kSacrificeWindow, hero, player, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
void* __fastcall ImgSacrificeCtor(void* self, void*, const void* he, int player) {
    g_image.dialogs.push_back(SacrificeRecord(ImageHeroIndex(he), player));
    std::memset(self, 0, 0x23c);
    return self;
}
void __fastcall ImgSacrificeModal(void*, void*, int) {}
void __fastcall ImgSacrificeDtor(void*, void*) {}

// advManager::viewPuzzle: the image's own demobilizeCurrHero(0, 1) and game::setupPuzzlePieces(the local player, 0)
// (all the game state it changes: tests/difftest's scan of its calls), then the window recorded as a window of type
// -114 with the alignment, the board and whether the map has obelisks.
constexpr int32_t kPuzzleWindow = -114;
EndGameDialog PuzzleRecord(int32_t puzzle, uint64_t removed, bool obelisks) {
    EndGameDialog d;
    d.text = "puzzle";
    d.args = {kPuzzleWindow, puzzle, int32_t(uint32_t(removed)), int32_t(uint32_t(removed >> 32)), int32_t(obelisks),
              0, 0, 0, 0, 0, 0};
    return d;
}
void __fastcall ImgViewPuzzle(void* adv, void*) {
    ref::CallThis<void>(kDemobilize, adv, 0, 1);
    void* game = static_cast<void*>(g_moveImage);
    const int32_t local = ref::CallThis<int32_t>(ov::kLocalPos, game);
    ref::CallThis<int32_t>(ov::kSetupPuzzle, game, local, 0);
    const int32_t puzzle = local >= 0 ? h3mtest::I32At(g_moveImage + ov::kTownTypes + 4 * uint32_t(local)) : -1;
    uint64_t removed = 0;
    std::memcpy(&removed, At<uint8_t>(ov::kPiecesRemoved), 6);
    ImageLoadPlaySample("Obelisk.wav");  // viewPuzzle's loadPlaySample before the window
    g_image.dialogs.push_back(PuzzleRecord(puzzle, removed, int8_t(g_moveImage[ov::kObeliskCount]) > 0));
    // With obelisks: game::getPuzzleOrigin (its sRand and two sRandom) for the board's terrain.
    // (type_point is returned through a hidden pointer.)
    if (int8_t(g_moveImage[ov::kObeliskCount]) > 0) {
        uint32_t origin = 0;
        ref::CallThis<void*>(ref::Addr{0x4ce730, 0}, game, static_cast<void*>(&origin));
    }
    // Its end outside the world view (GOG 0x41aad5): setEnvironmentOrigin(getMapCenter(), 1).
    if (*At<int32_t>(ref::Addr{0x6aaca4, 0}) == 0) {
        const uint32_t view = h3mtest::U32At(static_cast<const uint8_t*>(adv) + 0xe4);  // m_radarOrigin
        const h3::ui::ScreenLayout& l = h3::ui::Layout();
        aiturn::ImgEnvironment(adv, nullptr,
                               h3::adv::MakePoint(h3::adv::PointX(view) + l.viewCX, h3::adv::PointY(view) + l.viewCY,
                                                  h3::adv::PointZ(view)),
                               1);
    }
}

// Diff_ObjectVisits runs the image's own advManager::viewPuzzle (branch coverage round 6): its window parts are
// stand-ins at viewPuzzle's call sites: TPuzzleWindow's constructor records the window as PuzzleRecord does (the
// alignment it gets, the board after setupPuzzlePieces, the obelisks), updatePuzzle answers how many pieces are off
// the board (48 takes releaseFizzleSource's arm, fewer fizzleForwardX's), the gems, the arrow tile, the colourizing,
// doModal and the destructor do nothing (the screen calls the hero-context stand patches already).
namespace vp {
constexpr ref::Addr kViewPuzzle = {0x41a750, 0};    // thiscall advManager::viewPuzzle()
constexpr uint32_t kSize = 0x307;
constexpr ref::Addr kCtor = {0x52c6c0, 0};          // thiscall TPuzzleWindow::TPuzzleWindow(puzzle)
constexpr ref::Addr kUpdate = {0x52cba0, 0};        // thiscall TPuzzleWindow::updatePuzzle(all)
constexpr ref::Addr kGems = {0x40f250, 0};          // thiscall advManager::drawAdventureMapGems()
constexpr ref::Addr kDrawTile = {0x47b870, 0};      // thiscall CSprite::DrawTile(10 arguments)
constexpr ref::Addr kColorize = {0x44e610, 0};      // thiscall Bitmap16Bit::Colorize(x, y, w, h, float, float)
constexpr ref::Addr kRelease = {0x603680, 0};       // thiscall heroWindowManager::releaseFizzleSource()
constexpr ref::Addr kDoModal = {0x5ffa20, 0};       // thiscall heroWindow::doModal(fade)
constexpr ref::Addr kDtor = {0x52ca80, 0};          // thiscall TPuzzleWindow::~TPuzzleWindow()
int g_windows = 0;
uint64_t Removed() {
    uint64_t removed = 0;
    std::memcpy(&removed, At<uint8_t>(ov::kPiecesRemoved), 6);
    return removed;
}
// The inlined puzzleDraw reads the arrow tileset's size (advManager +0xb0: +0x30, +0x34) and the screen bitmap's
// rectangle (heroWindowManager +0x40: +0x24..+0x30): zeroed stand-ins from the constructor to the destructor.
uint8_t g_arrow[0x40], g_screen[0x40];
bool g_arrowSet = false, g_screenSet = false;
void* __fastcall Ctor(void* self, void*, int32_t puzzle) {
    ++g_windows;
    aiturn::g_puzzleFizzles = true;
    g_image.dialogs.push_back(PuzzleRecord(puzzle, Removed(), int8_t(g_moveImage[ov::kObeliskCount]) > 0));
    uint8_t* adv = ImageAdv();
    g_arrowSet = h3mtest::U32At(adv + 0xb0) == 0;
    if (g_arrowSet) nmtest::Put32(adv + 0xb0, uint32_t(uintptr_t(g_arrow)));
    g_screenSet = h3mtest::U32At(g_windowManager + 0x40) == 0;
    if (g_screenSet) nmtest::Put32(g_windowManager + 0x40, uint32_t(uintptr_t(g_screen)));
    return self;
}
void __fastcall Dtor(void*, void*) {
    aiturn::g_puzzleFizzles = false;
    if (g_arrowSet) nmtest::Put32(ImageAdv() + 0xb0, 0);
    if (g_screenSet) nmtest::Put32(g_windowManager + 0x40, 0);
    g_arrowSet = g_screenSet = false;
}
int __fastcall Update(void*, void*, int) {
    int n = 0;
    for (uint64_t r = Removed(); r; r &= r - 1) ++n;
    return n;
}
void __fastcall NoDrawTile(void*, void*, int, int, int, int, int, int, int, int, int, int) {}
}  // namespace vp

// Ours: the same records.
class RecordedWindows : public h3::adv::VisitWindows {
public:
    RecordedWindows(Script& script, const NewMapGame& game, int32_t local, int32_t price)
        : dialogs_(script.dialogs), script_(script), game_(game), local_(local), price_(price) {}
    int Recruit(const h3::adv::RecruitRequest& r) override {
        std::array<int32_t, 4> stocks{};
        for (int i = 0; i < 4; ++i) stocks[size_t(i)] = r.stocks[size_t(i)] ? *r.stocks[size_t(i)] : -1;
        dialogs_.push_back(RecruitRecord(r.hero, r.overHero, r.types, stocks, r.viewOnly));
        return 0;
    }
    int Market(MarketKind kind, int32_t hero, int32_t blackMarket) override {
        const int32_t k = kind == MarketKind::TradingPost ? 0 : kind == MarketKind::FreelancersGuild ? 1 : 2;
        dialogs_.push_back(MarketRecord(k, k == 0 ? -1 : hero, blackMarket));
        return 0;
    }
    int HeroSwap(int32_t left, int32_t right) override {
        dialogs_.push_back(SwapRecord(left, right));
        return 0;
    }
    int ThievesGuild(int32_t guilds) override {
        dialogs_.push_back(ThievesRecord(guilds));
        return 0;
    }
    int Garrison(int32_t hero, int32_t garrison) override {
        dialogs_.push_back(GarrisonRecord(hero, garrison));
        return 0;
    }
    int MonsterJoin(int32_t hero, h3::map::Army& army, bool leaveGuards) override {
        dialogs_.push_back(JoinRecord(hero, army.types, army.counts, leaveGuards));
        return 0;
    }
    int MonsterJoinStack(int32_t hero, int32_t type, int32_t amount) override {
        dialogs_.push_back(JoinStackRecord(hero, type, amount));
        return 0;
    }
    int HillFort(int32_t hero) override {
        dialogs_.push_back(HillFortRecord(hero));
        return 0;
    }
    int University(int32_t hero, int32_t university) override {
        dialogs_.push_back(UniversityRecord(hero, university));
        return 0;
    }
    int Puzzle(int32_t puzzle, uint64_t removed, bool obelisks, const std::function<void()>& opened,
               const std::function<uint32_t()>& board) override {
        if (opened) opened();
        if (obelisks && board) board();
        dialogs_.push_back(PuzzleRecord(puzzle, removed & 0xffffffffffffull, obelisks));
        return 0;
    }
    int Sacrifice(int32_t hero, int32_t player, const std::function<bool(int32_t)>&) override {
        dialogs_.push_back(SacrificeRecord(hero, player));
        return 0;
    }
    int MapTavern(int32_t& hired) override {
        const PlayerState& p = game_.players[size_t(local_)];
        hired = script_.Tavern(p.tavernHeroes, p.resources[6], p.heroCount, price_);
        dialogs_.push_back(TavernRecord(hired));
        return 0;
    }
    int TownScreen(int32_t town) override { return townScreen ? townScreen(town) : 0; }
    std::function<int(int32_t town)> townScreen;  // the human E2E's session

private:
    std::vector<EndGameDialog>& dialogs_;
    Script& script_;
    const NewMapGame& game_;
    int32_t local_, price_;
};
void __fastcall ImgDoShipyard(int) {
    EndGameDialog d;
    d.args = {-101, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    g_image.dialogs.push_back(d);
    nmtest::Put32(g_windowManager + 0x38, uint32_t(g_image.Answer()));
}

std::string DialogText(const EndGameDialog& d) {
    std::string s = "\"" + d.text.substr(0, 40) + "\"";
    for (const int32_t a : d.args) s += " " + std::to_string(a);
    return s;
}
// Every dialog our visits record must be one the game's screen can show and the player can leave
// (h3::adv::ClassifyRecordedDialog, the dispatch of app/adventure.cpp ShowRecordedDialog): a normalDialog type with a
// button, or one of the visits' windows; a rewards window's text parsed. A record of an unknown type used to reach
// the screen as a normalDialog without a button (the campaign's message event: three icons, no OK; a soft lock).
// The window records below -103 are this stand's own (the VisitWindows the app shows as real windows).
std::string UnshowableDialog(const std::vector<EndGameDialog>& ours) {
    using h3::adv::RecordedDialog;
    for (size_t i = 0; i < ours.size(); ++i) {
        const EndGameDialog& d = ours[i];
        if (d.args[0] < -103 && d.args[0] >= -121) continue;  // -121: a battle's results window (human_battle_stand.cpp)
        const RecordedDialog kind = h3::adv::ClassifyRecordedDialog(d.args);
        std::string message;
        std::vector<std::pair<int32_t, int32_t>> rewards;
        if (kind == RecordedDialog::kUnclosable ||
            (kind == RecordedDialog::kRewards && !h3::adv::ParseRewardsRecord(d.text, message, rewards)))
            return "dialog " + std::to_string(i) + " cannot be shown or closed: " + DialogText(d);
    }
    return {};
}

std::string CompareDialogs(const std::vector<EndGameDialog>& theirs, const std::vector<EndGameDialog>& ours) {
    if (std::string u = UnshowableDialog(ours); !u.empty()) return u;
    for (size_t i = 0; i < theirs.size() || i < ours.size(); ++i) {
        if (i < theirs.size() && i < ours.size() && theirs[i].text == ours[i].text && theirs[i].args == ours[i].args)
            continue;
        if (i < theirs.size() && i < ours.size() && theirs[i].text != ours[i].text) {
            const std::string& a = theirs[i].text;
            const std::string& b = ours[i].text;
            size_t k = 0;
            while (k < a.size() && k < b.size() && a[k] == b[k]) ++k;
            const size_t from = k > 20 ? k - 20 : 0;
            return "dialog " + std::to_string(i) + " of " + std::to_string(theirs.size()) + "/" + std::to_string(ours.size()) +
                   " text at " + std::to_string(k) + ": \"" + a.substr(from, 60) + "\" / \"" + b.substr(from, 60) + "\"; " +
                   DialogText(theirs[i]) + " / " + DialogText(ours[i]);
        }
        return "dialog " + std::to_string(i) + ": " + (i < theirs.size() ? DialogText(theirs[i]) : "(none)") + " / " +
               (i < ours.size() ? DialogText(ours[i]) : "(none)");
    }
    return {};
}

// The visit flags of the game into the image, and their comparison.
void WriteVisits(uint8_t* g, const h3::adv::VisitState& v) {
    std::memcpy(g + ov::kInfoFlags, v.infoFlags.data(), 32);
    std::memcpy(g + ov::kKeymasters, v.keymasters.data(), 8);
    std::memcpy(g + ov::kObelisks, v.obelisks.data(), 48);
    std::memcpy(g + ov::kCartographers, v.cartographers.data(), 3);
    for (int p = 0; p < 8; ++p) {
        uint8_t* e = nmtest::PlayerAt(g, p);
        const h3::adv::VisitState::Player& q = v.players[size_t(p)];
        nmtest::Put32(e + 0xb8, q.gardens);
        nmtest::Put32(e + 0xbc, q.springs);
        nmtest::Put32(e + 0xc0, q.corpses);
        nmtest::Put32(e + 0xc4, q.leanTos);
        e[0x38] = uint8_t(q.extraPieces);
        nmtest::Put32(e + 0x39, q.puzzleGuess);
    }
    std::memcpy(At<uint8_t>(ov::kPiecesRemoved), &v.puzzleRemoved, 6);
#ifdef H3_HD_STAND
    hdmarks::Give(v.universities);
#endif
}
std::string CompareVisits(uint8_t* g, const h3::adv::VisitState& v) {
    if (std::memcmp(g + ov::kInfoFlags, v.infoFlags.data(), 32) != 0) return "info flags";
    if (std::memcmp(g + ov::kKeymasters, v.keymasters.data(), 8) != 0) return "keymasters";
    if (std::memcmp(g + ov::kObelisks, v.obelisks.data(), 48) != 0) return "obelisks";
    if (std::memcmp(g + ov::kCartographers, v.cartographers.data(), 3) != 0) return "cartographers";
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = nmtest::PlayerAt(g, p);
        const h3::adv::VisitState::Player& q = v.players[size_t(p)];
        if (h3mtest::U32At(e + 0xb8) != q.gardens || h3mtest::U32At(e + 0xbc) != q.springs ||
            h3mtest::U32At(e + 0xc0) != q.corpses || h3mtest::U32At(e + 0xc4) != q.leanTos)
            return "player " + std::to_string(p) + "'s object flags";
        if (int8_t(e[0x38]) != q.extraPieces) return "player " + std::to_string(p) + "'s puzzle pieces";
        if ((h3mtest::U32At(e + 0x39) & h3::adv::kPointMask) != (q.puzzleGuess & h3::adv::kPointMask))
            return "player " + std::to_string(p) + "'s grail guess";
    }
    uint64_t removed = 0;
    std::memcpy(&removed, At<uint8_t>(ov::kPiecesRemoved), 6);
    if (removed != (v.puzzleRemoved & 0xffffffffffffull)) return "g_puzzlePiecesRemoved";
#ifdef H3_HD_STAND
    return hdmarks::Compare(v.universities);
#endif
    return {};
}
void ReadVisits(uint8_t* g, h3::adv::VisitState& v) {
    std::memcpy(v.infoFlags.data(), g + ov::kInfoFlags, 32);
    std::memcpy(v.keymasters.data(), g + ov::kKeymasters, 8);
    std::memcpy(v.obelisks.data(), g + ov::kObelisks, 48);
    std::memcpy(v.cartographerMasks.data(), g + ov::kCartographerMasks, 6);
    std::memcpy(v.cartographers.data(), g + ov::kCartographers, 3);
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = nmtest::PlayerAt(g, p);
        h3::adv::VisitState::Player& q = v.players[size_t(p)];
        q.gardens = h3mtest::U32At(e + 0xb8);
        q.springs = h3mtest::U32At(e + 0xbc);
        q.corpses = h3mtest::U32At(e + 0xc0);
        q.leanTos = h3mtest::U32At(e + 0xc4);
        q.extraPieces = int8_t(e[0x38]);
        q.puzzleGuess = h3mtest::U32At(e + 0x39);
    }
    v.puzzleRemoved = 0;
    std::memcpy(&v.puzzleRemoved, At<uint8_t>(ov::kPiecesRemoved), 6);
}

// The quests' run-time fields into the valuations' copy (the visits change them).
void SyncQuests(EventStand& es, const NewMapGame& game) {
    const std::vector<h3::map::Quest>& quests = game.map.map.objects.quests;
    es.questStates.resize(quests.size());
    for (size_t i = 0; i < quests.size(); ++i) es.questStates[i] = {quests[i].defeatedBy, quests[i].killer};
    es.w.questStates = &es.questStates;
}

// What the visits need on both sides: the texts (ours; the image gets them as stand-ins — a TTextResource whose rows
// (+0x20) are ours, our pointers in g_artifactEventText, g_randomSignText, g_mineEventText and the skill names — and
// its resource manager is not touched: its cache is compared by later tests), the puzzle tables, a window manager,
// the screen and mouse patches. Everything written into the image is restored by the destructor.
struct VisitStand {
    h3::adv::PuzzleTables puzzles;
    h3::adv::VisitTexts texts;
    std::vector<const char*> advRows;
    std::vector<uint32_t> advObject = std::vector<uint32_t>(0x40 / 4, 0);
    nmtest::Saved<uint32_t> savedAdvText{ov::kAdvEventText}, savedWindows{ov::kWindowManager};
    std::vector<uint32_t> savedArtTexts = std::vector<uint32_t>(144), savedSignTexts = std::vector<uint32_t>(25);
    std::vector<uint32_t> savedMineTexts, savedSkillNames;
    // The name tables the visits read (crgen1.txt, crgen4.txt, objnames.txt): ours into the image.
    struct NameTable {
        ref::Addr at;
        std::vector<std::string>* ours;
        std::vector<uint32_t> saved;
    };
    std::vector<NameTable> nameTables;
    uint8_t* skillTraits = nullptr;
    std::vector<uint8_t> windowManager = std::vector<uint8_t>(0x100, 0);
    bool written = false;

    // The image's patches: the dialogs, the bottom view, the samples, the shipyard window, the puzzle's bitmap, the
    // mouse; scripted: aiValueOfEvent and valueOfWarFactory answer from the scripted stream too.
    static void AddPatches(Patches& patches, bool scripted) {
        patches.Entry(ov::kNormalDialog, reinterpret_cast<const void*>(&ImgDialog));
#ifdef H3_HD_STAND
        if (uint8_t* m = hdline::Module()) {
            patches.Entry(m + hdline::kStatusRva, reinterpret_cast<const void*>(&hdline::Status));
            hdline::BlankFonts();
        }
#endif
        if (scripted) {
            patches.Entry(ov::kAiValue, reinterpret_cast<const void*>(&ImgAiValue));
            patches.Entry(ov::kWarFactoryValue, reinterpret_cast<const void*>(&ImgWarFactoryValue));
        }
        // checkEndGame in heroLoses and claimTown is counted (ours: the ownership context's callback).
        patches.Add(ov::kHeroLoses, kCheckEndGame, 0, 0x163, reinterpret_cast<const void*>(&ImageEndGame));
        patches.Add(ov::kClaimTown, kCheckEndGame, 0, 0x4a8, reinterpret_cast<const void*>(&ImageEndGame));
        // townEvent's inlined heroLoses of an empty garrison's hero (GOG +0x1c2, after checkForDefeatedHeroLoss) too.
        patches.Add(ov::kTownEvent, kCheckEndGame, 0x1c2, 0x1c7, reinterpret_cast<const void*>(&ImageEndGame));
        // hero::giveArtifact's after the "acquire the artifact" victory is met (GOG 0x4e338d; cov21).
        patches.Add(ref::Addr{0x4e32e0, 0}, kCheckEndGame, 0, 0x339, reinterpret_cast<const void*>(&ImageEndGame));
        patches.Entry(ov::kOverrideBottom, reinterpret_cast<const void*>(&Nop2));
        patches.Entry(ov::kBvResMsg, reinterpret_cast<const void*>(&ImgBvResMsg));
        patches.Entry(ov::kLaunchSample, reinterpret_cast<const void*>(&ImageLaunchSample));
        patches.Entry(ov::kLoadPlaySample, reinterpret_cast<const void*>(&ImageLoadPlaySample));
        patches.Entry(ov::kDoShipyard, reinterpret_cast<const void*>(&ImgDoShipyard));
        patches.Entry(ov::kTownView, reinterpret_cast<const void*>(&ImgTownView));
        // aiEnterTown's valuations are the scripted ones in Diff_ObjectVisits: townEvent's call does nothing on both
        // sides there (it runs for real in Diff_AiMoveVisits).
        if (scripted) {  // its two calls
            patches.Add(ov::kTownEvent, kEnterTown, 0, 0x110, reinterpret_cast<const void*>(&ImgNoEnterTown));
            patches.Add(ov::kTownEvent, kEnterTown, 0x110, 0x431, reinterpret_cast<const void*>(&ImgNoEnterTown));
        }
        patches.Entry(ov::kExtendedDialog, reinterpret_cast<const void*>(&ImgExtendedDialog));
        // The recruit dialogs of the dwellings and the refugee camp.
        patches.Add(ov::kGeneratorEvent, ov::kDoDialog, 0, 0x361, reinterpret_cast<const void*>(&ImgDoDialog));
        patches.Add(ov::kRefugeeCamp, ov::kDoDialog, 0, 0x17c, reinterpret_cast<const void*>(&ImgDoDialog));
        patches.Add(ov::kDispatch, ov::kDoDialog, 0, 0x2542, reinterpret_cast<const void*>(&ImgDoDialog));  // the factory
        patches.Entry(ref::Addr{0x4f8970, 0}, reinterpret_cast<const void*>(&ImgGameTime));
        patches.Entry(ov::kDoTavern, reinterpret_cast<const void*>(&ImgDoTavern));
        patches.Entry(ov::kHeroSwap, reinterpret_cast<const void*>(&ImgHeroSwap));
        // The human-side battles (scripted: Diff_ObjectVisits).
        if (scripted) {
            patches.Add(hb::kDoCombat, hb::kSetupCombat, 0, hb::kSize, reinterpret_cast<const void*>(&ImgSetupCombat));
            patches.Add(hb::kDoCombat, hb::kCallManager, 0, hb::kSize, reinterpret_cast<const void*>(&ImgCallManager));
            patches.Add(hb::kDoCombat, hb::kWaitForPlayer, 0, hb::kSize, reinterpret_cast<const void*>(&ImgWaitForPlayer));
            patches.Add(hb::kDoCombat, hb::kTurnOffAIMusic, 0, hb::kSize, reinterpret_cast<const void*>(&Nop0));
            patches.Add(hb::kDoCombat, hb::kTurnOnAIMusic, 0, hb::kSize, reinterpret_cast<const void*>(&ImgTurnOnAiMusic));
            patches.Add(hb::kDoCombat, hb::kComputerScreen, 0, hb::kSize, reinterpret_cast<const void*>(&ImgComputerScreen));
            // ADV-F47: doCombat's own pointer calls (setPointer(2, DEFAULT_SET) / showPointer(1) before the battle,
            // setPointer(0, ADVENTURE_SET) / showPointer(1) after callManager, showPointer(1) before its checkEndGame),
            // recorded as -130 / -131 (ours: VisitWorld::combatPointer, combatAdventurePointer, combatShowPointer).
            AddCallSites(patches, hb::kDoCombat, hb::kSize, ref::Addr{0x50cea0, 0},
                         reinterpret_cast<const void*>(&ImgSetPointer));
            AddCallSites(patches, hb::kDoCombat, hb::kSize, ref::Addr{0x50d7b0, 0},
                         reinterpret_cast<const void*>(&ImgShowPointer));
            // The checkEndGame of doCombat's three inlined heroLoses (after checkForDefeatedHeroLoss: GOG 0x4ae72a,
            // 0x4ae7d0, 0x4ae859) is counted as heroLoses' own is (ours: the ownership context's callback).
            for (uint32_t at : {0x12bau, 0x1360u, 0x13e9u})  // a CallPatch takes the first call of its range
                patches.Add(hb::kDoCombat, kCheckEndGame, at, at + 5, reinterpret_cast<const void*>(&ImageEndGame));
            patches.Entry(kOvLevelUpCtor, reinterpret_cast<const void*>(&OvLevelUpCtor));
            patches.Entry(kOvLevelUpDtor, reinterpret_cast<const void*>(&Nop0));
            for (uint32_t from : {0x360u, 0x3d8u, 0x4f0u})  // checkLevel's three windows
                patches.Add(kOvCheckLevel, kOvDoModal, from, from + 0x18, reinterpret_cast<const void*>(&OvLevelUpModal));
        }
        patches.Entry(ov::kDoEventGarrison, reinterpret_cast<const void*>(&ImgDoEventGarrison));
        patches.Entry(ov::kJoinByType, reinterpret_cast<const void*>(&ImgJoinByType));
        patches.Entry(ov::kJoinByArmy, reinterpret_cast<const void*>(&ImgJoinByArmy));
        patches.Entry(ov::kHillFortCtor, reinterpret_cast<const void*>(&ImgHillFortCtor));
        patches.Entry(ov::kHillFortDtor, reinterpret_cast<const void*>(&ImgHillFortNoOp));
        patches.Entry(ov::kHillFortModal, reinterpret_cast<const void*>(&ImgHillFortNoOp));
        patches.Add(ov::kDispatch, ov::kUniversityCtor, 0, 0x2542, reinterpret_cast<const void*>(&ImgUniversityCtor));
        patches.Add(ov::kDispatch, ov::kUniversityModal, 0, 0x2542, reinterpret_cast<const void*>(&ImgUniversityModal));
        patches.Add(ov::kDispatch, ov::kAdvPopupDtor, 0x2080, 0x20a0, reinterpret_cast<const void*>(&ImgHillFortNoOp));
        patches.Add(ov::kDispatch, ov::kSacrificeCtor, 0, 0x2542, reinterpret_cast<const void*>(&ImgSacrificeCtor));
        patches.Add(ov::kDispatch, ov::kSacrificeModal, 0, 0x2542, reinterpret_cast<const void*>(&ImgSacrificeModal));
        patches.Add(ov::kDispatch, ov::kSacrificeDtor, 0, 0x2542, reinterpret_cast<const void*>(&ImgSacrificeDtor));
        if (scripted) {  // the image's own viewPuzzle (see vp)
            patches.Add(vp::kViewPuzzle, vp::kCtor, 0, vp::kSize, reinterpret_cast<const void*>(&vp::Ctor));
            for (uint32_t from : {0u, 0x150u}) {  // the two updatePuzzle and drawAdventureMapGems calls
                patches.Add(vp::kViewPuzzle, vp::kUpdate, from, from == 0 ? 0x150 : vp::kSize,
                            reinterpret_cast<const void*>(&vp::Update));
                patches.Add(vp::kViewPuzzle, vp::kGems, from, from == 0 ? 0x150 : vp::kSize,
                            reinterpret_cast<const void*>(&Nop0));
            }
            patches.Add(vp::kViewPuzzle, vp::kDrawTile, 0, vp::kSize, reinterpret_cast<const void*>(&vp::NoDrawTile));
            patches.Add(vp::kViewPuzzle, vp::kColorize, 0, vp::kSize, reinterpret_cast<const void*>(&Nop6));
            patches.Add(vp::kViewPuzzle, vp::kRelease, 0, vp::kSize, reinterpret_cast<const void*>(&Nop0));
            patches.Add(vp::kViewPuzzle, vp::kDoModal, 0, vp::kSize, reinterpret_cast<const void*>(&Nop1));
            patches.Add(vp::kViewPuzzle, vp::kDtor, 0, vp::kSize, reinterpret_cast<const void*>(&vp::Dtor));
        } else {
            patches.Add(ov::kDispatch, ov::kViewPuzzle, 0, 0x2542, reinterpret_cast<const void*>(&ImgViewPuzzle));
        }
        patches.Add(ov::kDispatch, ov::kThievesCtor, 0, 0x2542, reinterpret_cast<const void*>(&ImgThievesCtor));
        patches.Add(ov::kDispatch, ov::kDoTradingPost, 0, 0x2542, reinterpret_cast<const void*>(&ImgDoTradingPost));
        patches.Add(ov::kDispatch, ov::kDoFreelancers, 0, 0x2542, reinterpret_cast<const void*>(&ImgDoFreelancers));
        patches.Add(ov::kDispatch, ov::kDoBlackMarket, 0, 0x2542, reinterpret_cast<const void*>(&ImgDoBlackMarket));
        patches.Add(puzzletest::kPuzzleGuess, puzzletest::kGetBitmap816, 0, 0x55b,
                    reinterpret_cast<const void*>(&puzzletest::FakeBitmap));
        // The mouse (the stand's mouse manager is a zeroed buffer: its critical section is not set up).
        patches.Entry(ref::Addr{0x50d740, 0}, reinterpret_cast<const void*>(&Nop0));  // mouseManager::hidePointer
        patches.Entry(ref::Addr{0x50d7b0, 0}, reinterpret_cast<const void*>(&Nop1));  // mouseManager::showPointer
        patches.Entry(ref::Addr{0x50cea0, 0}, reinterpret_cast<const void*>(&Nop2));  // mouseManager::setPointer
        // ADV-T08: dispatchEvent's screen calls recorded (ImgScreenRecord). The inlined eraseAndFizzle copies (the
        // Border Guard's +0x2a5..+0x2e4, GOG 0x4a8795..0x4a87d4, and the Ocean Bottle's +0x169a..+0x1778, GOG
        // 0x4a9b8a..0x4a9c68: completeDraw, updateScreen, the fizzle's showPointer(0)) are the pickups' eraseDraw /
        // fizzle host path, not recorded here.
        constexpr uint32_t kDispatchSize = 0x2542;
        const struct {
            ref::Addr target;
            const void* thunk;
        } screenCalls[] = {
            {ref::Addr{0x50cea0, 0}, reinterpret_cast<const void*>(&ImgSetPointer)},
            {ref::Addr{0x50d7b0, 0}, reinterpret_cast<const void*>(&ImgShowPointer)},
            {ref::Addr{0x40f7d0, 0}, reinterpret_cast<const void*>(&ImgCompleteDraw)},
            {ref::Addr{0x40f1d0, 0}, reinterpret_cast<const void*>(&ImgUpdateScreen)},
            {ref::Addr{0x4136f0, 0}, reinterpret_cast<const void*>(&ImgUpdateRadar)},
            {ref::Addr{0x4f8980, 0}, reinterpret_cast<const void*>(&ImgDelayTil)},
            {ref::Addr{0x4032e0, 0}, reinterpret_cast<const void*>(&ImgHeroLocators)},
        };
        for (const auto& c : screenCalls)
            AddCallSites(patches, ov::kDispatch, kDispatchSize, c.target, c.thunk, {{0x2a5, 0x2e4}, {0x169a, 0x1778}});
        // doEventHero's setPointer and showPointer (a meeting with a human's hero).
        AddCallSites(patches, ref::Addr{0x4a2470, 0}, 0x13f, ref::Addr{0x50cea0, 0},
                     reinterpret_cast<const void*>(&ImgSetPointer));
        AddCallSites(patches, ref::Addr{0x4a2470, 0}, 0x13f, ref::Addr{0x50d7b0, 0},
                     reinterpret_cast<const void*>(&ImgShowPointer));
        AddCallSites(patches, ref::Addr{0x4a5d10, 0}, 0x1c0, ref::Addr{0x4032e0, 0},  // doEventStables
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        AddCallSites(patches, ref::Addr{0x4a7b10, 0}, 0x110, ref::Addr{0x4032e0, 0},  // doEventWateringHole
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        // L1-02: the Fountain of Youth's, the Oasis' and the Rally Flag's updateHeroLocators and the Rally Flag's
        // updBottomView (ENG 0x415d40).
        AddCallSites(patches, ref::Addr{0x4a2260, 0}, 0x113, ref::Addr{0x4032e0, 0},  // doEventFountainOfYouth
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        AddCallSites(patches, ref::Addr{0x4a3910, 0}, 0x11c, ref::Addr{0x4032e0, 0},  // doEventOasis
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        AddCallSites(patches, ref::Addr{0x4a4130, 0}, 0x136, ref::Addr{0x4032e0, 0},  // doEventRallyFlag
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        AddCallSites(patches, ref::Addr{0x4a4130, 0}, 0x136, ref::Addr{0x415d40, 0},
                     reinterpret_cast<const void*>(&ImgBottomView));
        AddCallSites(patches, ref::Addr{0x4a3b20, 0}, 0x376, ref::Addr{0x4032e0, 0},  // doEventPrison (L1-10)
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        // The Magic Spring's and the Magic Well's end (review-oor-audit): updateHeroLocators for a human, then
        // updBottomView.
        for (const auto& f : {std::pair<ref::Addr, uint32_t>{ref::Addr{0x4a3200, 0}, 0x19c},    // doEventMagicSpring
                              std::pair<ref::Addr, uint32_t>{ref::Addr{0x4a33a0, 0}, 0x17e}}) {  // doEventMagicWell
            AddCallSites(patches, f.first, f.second, ref::Addr{0x4032e0, 0},
                         reinterpret_cast<const void*>(&ImgHeroLocators));
            AddCallSites(patches, f.first, f.second, ref::Addr{0x415d40, 0},
                         reinterpret_cast<const void*>(&ImgBottomView));
        }
        // ADV-F44: monstersJoin's (ENG 0x4a6c70) and monstersSellOut's (ENG 0x4a6ec0) updBottomView(1, 1, 1) for a
        // human.
        AddCallSites(patches, ref::Addr{0x4a6c70, 0}, 0x248, ref::Addr{0x415d40, 0},
                     reinterpret_cast<const void*>(&ImgBottomView));
        AddCallSites(patches, ref::Addr{0x4a6ec0, 0}, 0x36f, ref::Addr{0x415d40, 0},
                     reinterpret_cast<const void*>(&ImgBottomView));
        // ADV-F44: giveBlackBoxReward's end (ENG 0x49f700): updateHeroLocators(-1, 1, 1) for a human, updBottomView.
        AddCallSites(patches, ref::Addr{0x49f700, 0}, 0x106b, ref::Addr{0x4032e0, 0},
                     reinterpret_cast<const void*>(&ImgHeroLocators));
        AddCallSites(patches, ref::Addr{0x49f700, 0}, 0x106b, ref::Addr{0x415d40, 0},
                     reinterpret_cast<const void*>(&ImgBottomView));
        // ADV-F44: doEventBoat's completeDraw(0) and updateScreen(0, 0) for a local human and doEventCoverOfDarkness'
        // (ENG 0x40f7d0, 0x40f1d0). checkAdjacentMon's are not recorded: moveHero's endMoveHero calls it too, and the
        // step's copy is adv_step's host completeDraw (no record).
        for (const auto& f : {std::pair<ref::Addr, uint32_t>{ref::Addr{0x4a0c80, 0}, 0x10d},    // doEventBoat
                              std::pair<ref::Addr, uint32_t>{ref::Addr{0x4a1120, 0}, 0xec}}) {  // doEventCoverOfDarkness
            AddCallSites(patches, f.first, f.second, ref::Addr{0x40f7d0, 0}, reinterpret_cast<const void*>(&ImgCompleteDraw));
            AddCallSites(patches, f.first, f.second, ref::Addr{0x40f1d0, 0}, reinterpret_cast<const void*>(&ImgUpdateScreen));
        }
        // doEventBoat's and doEventAnchor's updateHeroLocator(-1, 1, 1) (ENG 0x403560) after the boat movement.
        for (const auto& f : {std::pair<ref::Addr, uint32_t>{ref::Addr{0x4a0c80, 0}, 0x10d},    // doEventBoat
                              std::pair<ref::Addr, uint32_t>{ref::Addr{0x49e2e0, 0}, 0x15c}}) {  // doEventAnchor
            AddCallSites(patches, f.first, f.second, ref::Addr{0x403560, 0},
                         reinterpret_cast<const void*>(&ImgHeroLocator));
        }
    }

    // The texts and tables; "" or what failed.
    std::string Init(nmtest::Stand& s) {
        const std::string d = puzzletest::LoadPuzzle(s, puzzles);
        if (!d.empty()) return d;
        const h3::res::TextFileResource* f = s.db.texts.File(h3::game::TextFileId::AdventureEvent).res;
        const h3::res::TextFileResource* a = s.db.texts.File(h3::game::TextFileId::ArtifactEvent).res;
        const h3::res::TextFileResource* r = s.db.texts.File(h3::game::TextFileId::RandomSign).res;
        const h3::res::TextFileResource* m = s.db.texts.File(h3::game::TextFileId::MineEvent).res;
        const struct {
            h3::game::TextFileId id;
            std::vector<std::string>* ours;
            ref::Addr at;
        } names[] = {{h3::game::TextFileId::CrGen1, &texts.dwellingNames, ov::kCrGen1Names},
                     {h3::game::TextFileId::CrGen4, &texts.dwellingNames4, ov::kCrGen4Names},
                     {h3::game::TextFileId::AdvObjNames, &texts.objectNames, ov::kObjectNames}};
        for (const auto& n : names) {
            const h3::res::TextFileResource* t = s.db.texts.File(n.id).res;
            if (!t) return "our crgen1.txt, crgen4.txt or objnames.txt";
            for (size_t i = 0; i < t->text.Count(); ++i) n.ours->push_back(t->text.Line(i));
            nameTables.push_back({n.at, n.ours, {}});
        }
        if (!f || !a || !r || !m) return "our advevent.txt, artevent.txt, randsign.txt or minevnt.txt";
        for (size_t i = 0; i < f->text.Count(); ++i) texts.adventureEvents.push_back(f->text.Line(i));
        for (size_t i = 0; i < 144 && i < a->text.Count(); ++i) texts.artifactEvents.push_back(a->text.Line(i));
        for (size_t i = 0; i < 25 && i < r->text.Count(); ++i) texts.randomSigns.push_back(r->text.Line(i));
        for (size_t i = 0; i < 8 && i < m->text.Count(); ++i) texts.mineEvents.push_back(m->text.Line(i));
        texts.general = s.general;
        {
            // Arraytxt's gArmySizeNames block (its lines follow the blocks before it).
            const h3::game::TextFileSlot& at = s.db.texts.File(h3::game::TextFileId::ArrayText);
            size_t from = 0;
            for (int b = 0; b < 14; ++b) from += size_t(h3::game::kArrayTextBlocks[b].count);
            if (!at.res || at.lines.size() < from + 27) return "our Arraytxt.txt";
            for (size_t k = 0; k < 27; ++k) texts.armySizes.push_back(at.lines[from + k]);
            nameTables.push_back({ov::kArmySizeNames, &texts.armySizes, {}});
        }
        for (int k = 0; k < 7; ++k) texts.resources[size_t(k)] = s.questTexts.resources[size_t(k)];
        for (const h3::game::SecondarySkillText& t : s.db.secondarySkills) texts.secondarySkills.push_back(t.name);
        for (const h3::game::CreatureBankSetup& b : s.db.creatureBanks) texts.creatureBanks.push_back(b.name);
        // minevnt.txt: the image's table gets ours below (put back after). It is empty in a fresh process; what an
        // earlier test's text load left there (Diff_Texts' runFile: pointers into that test's strings, possibly freed)
        // is not this stand's - it was once compared here and failed the test after Diff_Texts in the same process.
        for (const std::string& t : texts.adventureEvents) advRows.push_back(t.c_str());
        advObject[0x20 / 4] = uint32_t(uintptr_t(advRows.data()));
        // Into the image.
        written = true;
        *At<uint32_t>(ov::kAdvEventText) = uint32_t(uintptr_t(advObject.data()));
        std::memcpy(savedArtTexts.data(), At<uint32_t>(ov::kArtEventText), 144 * 4);
        std::memcpy(savedSignTexts.data(), At<uint32_t>(ov::kSignText), 25 * 4);
        for (size_t i = 0; i < texts.artifactEvents.size(); ++i)
            At<uint32_t>(ov::kArtEventText)[i] = uint32_t(uintptr_t(texts.artifactEvents[i].c_str()));
        for (size_t i = 0; i < texts.randomSigns.size(); ++i)
            At<uint32_t>(ov::kSignText)[i] = uint32_t(uintptr_t(texts.randomSigns[i].c_str()));
        for (size_t k = 0; k < texts.mineEvents.size(); ++k) {
            uint32_t* e = At<uint32_t>(uint32_t(ov::kMineEventText) + 4 * k);
            savedMineTexts.push_back(*e);
            *e = uint32_t(uintptr_t(texts.mineEvents[k].c_str()));
        }
        // The image's skill names (the stand does not load sstraits.txt there).
        skillTraits = const_cast<uint8_t*>(h3mtest::Ptr(At<uint8_t>(ov::kSkillTraits)));
        for (size_t k = 0; k < texts.secondarySkills.size() && k < 28; ++k) {
            savedSkillNames.push_back(h3mtest::U32At(skillTraits + 0x10 * k));
            nmtest::Put32(skillTraits + 0x10 * k, uint32_t(uintptr_t(texts.secondarySkills[k].c_str())));
#ifdef H3_HD_STAND
            // HD's status line calls type_dialog_icon::set on the skill (the witch hut), which reads the level's
            // description (+4.. +0xc): empty ones where the stand has none (only the icon's fields are compared).
            for (uint32_t d = 1; d <= 3; ++d)
                if (h3mtest::U32At(skillTraits + 0x10 * k + 4 * d) == 0)
                    nmtest::Put32(skillTraits + 0x10 * k + 4 * d, uint32_t(uintptr_t("")));
#endif
        }
        for (NameTable& t : nameTables)
            for (size_t k = 0; k < t.ours->size(); ++k) {
                uint32_t* e = At<uint32_t>(uint32_t(t.at) + 4 * k);
                t.saved.push_back(*e);
                *e = uint32_t(uintptr_t((*t.ours)[k].c_str()));
            }
        if (!*At<uint32_t>(ov::kWindowManager))
            *At<uint32_t>(ov::kWindowManager) = uint32_t(uintptr_t(windowManager.data()));
        g_windowManager = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(ov::kWindowManager)));
        return {};
    }

    ~VisitStand() {
        if (!written) return;
        for (NameTable& t : nameTables)
            for (size_t k = 0; k < t.saved.size(); ++k) *At<uint32_t>(uint32_t(t.at) + 4 * k) = t.saved[k];
        for (size_t k = 0; k < savedSkillNames.size(); ++k) nmtest::Put32(skillTraits + 0x10 * k, savedSkillNames[k]);
        for (size_t k = 0; k < savedMineTexts.size(); ++k)
            *At<uint32_t>(uint32_t(ov::kMineEventText) + 4 * k) = savedMineTexts[k];
        std::memcpy(At<uint32_t>(ov::kArtEventText), savedArtTexts.data(), 144 * 4);
        std::memcpy(At<uint32_t>(ov::kSignText), savedSignTexts.data(), 25 * 4);
    }
};

// Random object data where the cell's data is a small record (not an index into the game's lists).
void RandomCellData(MapCell& c, std::mt19937& r) {
    namespace o = h3::adv::object;
    switch (c.objectType) {
    case o::kWindmill: c.setup = (c.setup & ~0x1e00fu) | (r() % 7) | (r() % 3 ? (r() % 16) << 13 : 0); break;
    case o::kWaterWheel: c.setup = (c.setup & ~0x1fu) | (r() % 3 ? r() % 32 : 0); break;
    case o::kMysticalGarden: c.setup = (c.setup & ~0x7ffu) | (r() % 32) | (r() % 2 ? 6u << 6 : 5u << 6) | (r() % 2) << 10; break;
    case o::kLeanTo: c.setup = (c.setup & ~0x3fffu) | (r() % 32) | (r() % 16) << 6 | (r() % 7) << 10; break;
    case o::kMagicSpring: c.setup = (c.setup & ~0x7fu) | (r() % 32) | (r() % 2) << 6; break;
    case o::kFountainOfFortune: c.setup = (c.setup & ~0x1e000u) | ((uint32_t(int32_t(r() % 5) - 1) & 0xf) << 13); break;
    case o::kMonster:  // the quantity, the disposition and never-flee (the customised record kept)
        c.setup = (c.setup & ~0x3ffffu) | (r() % 4 ? 1 + r() % 60 : 1 + r() % 4095) | (r() % 11) << 12 | (r() % 4 == 0) << 17;
        break;
    case o::kArtifact:  // not customised (bit 31): the price (signed bits 0..3: free, Wisdom, Leadership, three prices,
                        // 6 guarded, 7 and the negatives nothing), the guards (signed bits 4..12) and their number
                        // (17..30), the resource paid (signed bits 13..16)
        if (!(c.setup >> 31) && r() % 2) {
            const uint32_t price = r() % 3 ? r() % 7 : r() % 16;
            const uint32_t guard = r() % 118, amount = 1 + r() % (r() % 4 ? 30 : 3000);
            const uint32_t resource = r() % 8 ? r() % 7 : r() % 16;
            c.setup = price | guard << 4 | resource << 13 | amount << 17;
        }
        break;
    case o::kArena: case o::kMarlettoTower: case o::kGardenOfRevelation: case o::kMercenaryCamp: case o::kStarAxis:
    case o::kLibrary: case o::kSchoolOfMagic: case o::kSchoolOfWar:
        if (r() % 2) c.setup = r() % 40;
        break;
    default: break;
    }
}

// A random hero for the visit (both sides): flags, visits, luck, morale, primary skills, mana, level, Diplomacy,
// movement.
void RandomVisitor(HeroState& h, std::mt19937& r) {
    constexpr uint32_t kBoostFlags = 0x3f3ff1ffu & ~0x1040000u;
    h.flags = (h.flags & ~kBoostFlags) | (r() % 3 ? uint32_t(r()) & uint32_t(r()) & kBoostFlags : 0);
    for (uint32_t& v : h.visitedObjects) v = r() % 3 ? 0 : uint32_t(r()) & uint32_t(r());
    h.luckBonus = int8_t(int32_t(r() % 7) - 3);
    h.moraleBonus = int8_t(int32_t(r() % 7) - 3);
    for (int8_t& p : h.primarySkill) p = int8_t(r() % 8 == 0 ? int32_t(r() % 256) - 128 : int32_t(r() % 25));
#ifdef H3_HD_STAND
    // The HD stand with H3_HD_SKILL_BIAS: also skills at the top, where SoD_SP's FixPrimaryOverflow acts (the GOG run
    // keeps its stream). Sampled runs only: a full run then meets an AI battle after which the image's
    // mobilizeCurrHero redraws without an adventure window (0x417ebc) and the process ends.
    static const bool bias = std::getenv("H3_HD_SKILL_BIAS") != nullptr;
    for (int8_t& p : h.primarySkill)
        if (bias && r() % 4 == 0) p = int8_t(120 + r() % 8);
#endif
    h.spellPoints = int16_t(r() % 4 ? r() % 200 : r() % 1000);
    h.level = int16_t(1 + r() % 25);
    h.secSkill[4] = int8_t(r() % 4);
    h.maxMovement = int32_t(1000 + r() % 1500);
    h.movement = int32_t(r() % uint32_t(h.maxMovement + 1));
    h.aiSpellPowerEffectiveness = uint32_t(r() % 3000);
    h.aiKnowledgeEffectiveness = uint32_t(r() % 3000);
    h.aiExperienceEffectiveness = float(r() % 1000) / 997.0f;
    hdbias::BiasArmy(h.armyTypes, h.armyCounts, 7, r, false);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
}

// A random black box (a Pandora's box's or an event's record, NewfullMap +0x50, 0xE4 each) on both sides, in place:
// the guards, the experience, mana, morale, luck, resources, primary skills with their boundaries (giveBlackBoxReward's
// signed tests, the 0..999 mana clamp, the negative amounts), the lists' elements rewritten and now and then shortened
// (the image's vectors keep their buffers), the message now and then emptied.
void RandomBlackBox(h3::map::BlackBox& b, uint8_t* e, std::mt19937& r) {
    auto put32 = [](uint8_t* at, int32_t v) { std::memcpy(at, &v, 4); };
    auto pick = [&r](std::initializer_list<int32_t> l) { return *(l.begin() + r() % l.size()); };
    if (r() % 4 == 0) {  // the message emptied (VC6 string: +4 the buffer, +8 the length)
        const uint32_t buf = h3mtest::U32At(e + 4);
        if (buf) {
            *reinterpret_cast<char*>(uintptr_t(buf)) = 0;
            put32(e + 8, 0);
            b.treasure.message.clear();
        }
    }
    b.treasure.hasGuards = uint8_t(r() % 3 == 0);
    for (int k = 0; k < 7; ++k) {
        b.treasure.guards.types[k] = r() % 3 == 0 ? int32_t(r() % 118) : -1;
        b.treasure.guards.counts[k] = b.treasure.guards.types[k] < 0 ? 0 : int32_t(1 + r() % 30);
    }
    e[0x10] = b.treasure.hasGuards;
    std::memcpy(e + 0x14, b.treasure.guards.types, 0x1c);
    std::memcpy(e + 0x30, b.treasure.guards.counts, 0x1c);
    const bool rich = r() % 4 == 0;  // every reward at once (showRewards' pages)
    b.experience = !rich && r() % 2 ? 0 : pick({1, -1, 500, 999, 1000, 5000, int32_t(r() % 20000), -int32_t(r() % 1000)});
    b.mana = !rich && r() % 2 ? 0 : pick({1, -1, 10, 998, 999, 1000, -998, -999, -1000, int32_t(r() % 2000) - 1000});
    b.morale = int8_t(!rich && r() % 2 ? 0 : r() % 8 == 0 ? pick({-128, 127, -4, 4}) : int32_t(r() % 7) - 3);
    b.luck = int8_t(!rich && r() % 2 ? 0 : r() % 8 == 0 ? pick({-128, 127, -4, 4}) : int32_t(r() % 7) - 3);
    for (int32_t& q : b.resources)
        q = !rich && r() % 3 ? 0 : pick({1, -1, 100, -100, 5000, -5000, int32_t(r() % 20000) - 10000});
    for (uint8_t& q : b.primary) q = uint8_t(!rich && r() % 2 ? 0 : pick({1, 2, 5, 99, 126, 127, 128, 200, 255}));
    // A third of the boxes give eight rewards before the first flush (experience, the four primary skills, mana,
    // morale, luck) and have no guards: a human's eighth addReward shows the page through showRewards 0x4a0b00
    // (threshold 8, the only call left out of line). Drawn from a stream of its own: the test's other draws stay as
    // they were (uitest4).
    static test::Stream fullPage(9157);
    const bool full = fullPage() % 3 == 0;
    if (full) {
        b.treasure.hasGuards = 0;
        e[0x10] = 0;
        if (std::getenv("H3_VISIT_TRACE")) std::fprintf(stderr, "[visit] full page box\n");
        b.experience = int32_t(1 + fullPage() % 5000);
        for (uint8_t& q : b.primary) q = uint8_t(1 + fullPage() % 20);
        b.mana = int32_t(1 + fullPage() % 50);  // positive: a hero without mana gets no 'lose mana' line
        b.morale = int8_t(fullPage() % 2 ? 1 + fullPage() % 3 : -int32_t(1 + fullPage() % 3));
        b.luck = int8_t(fullPage() % 2 ? 1 + fullPage() % 3 : -int32_t(1 + fullPage() % 3));
    }
    put32(e + 0x50, b.experience);
    put32(e + 0x54, b.mana);
    e[0x58] = uint8_t(b.morale);
    e[0x59] = uint8_t(b.luck);
    std::memcpy(e + 0x5c, b.resources, 0x1c);
    std::memcpy(e + 0x78, b.primary, 4);
    // The lists: {first +4, last +8} per vector; elements rewritten, the count kept or lowered.
    auto list = [&](uint32_t at, size_t size, size_t elem) -> std::pair<uint8_t*, size_t> {
        uint8_t* first = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(e + at + 4)));
        if (!first) return {nullptr, size};
        size_t n = size;
        if (n && r() % 3 == 0) n = r() % (n + 1);
        put32(e + at + 8, int32_t(uint32_t(uintptr_t(first + n * elem))));
        return {first, n};
    };
    {
        auto [first, n] = list(0x7c, b.skills.size(), 8);
        if (first) {
            b.skills.resize(n);
            for (size_t k = 0; k < n; ++k) {
                b.skills[k] = {int32_t(r() % 3 == 0 ? 4 : r() % 28), int32_t(r() % 4)};  // 4: RandomVisitor's Diplomacy
                put32(first + 8 * k, b.skills[k].first);
                put32(first + 8 * k + 4, b.skills[k].second);
            }
        }
    }
    {
        auto [first, n] = list(0x8c, b.artifacts.size(), 4);
        if (first) {
            b.artifacts.resize(n);
            for (size_t k = 0; k < n; ++k) put32(first + 4 * k, b.artifacts[k] = int32_t(r() % 144));
        }
    }
    {
        auto [first, n] = list(0x9c, b.spells.size(), 4);
        if (first) {
            b.spells.resize(n);
            for (size_t k = 0; k < n; ++k) put32(first + 4 * k, b.spells[k] = int32_t(r() % 70));
        }
    }
    for (int k = 0; k < 7; ++k) {
        b.creatures.types[k] = rich || r() % 3 == 0 ? int32_t(r() % 145) : -1;
        b.creatures.counts[k] = b.creatures.types[k] < 0 ? 0 : pick({1, 2, int32_t(1 + r() % 100)});
    }
    std::memcpy(e + 0xac, b.creatures.types, 0x1c);
    std::memcpy(e + 0xc8, b.creatures.counts, 0x1c);
    // A full page's box without secondary skills gets two (a buffer of the image's heap: the map's unload frees it),
    // so the eighth reward comes at mana's addReward, one of the five sites that call showRewards out of line.
    if (full && b.skills.empty()) {
        constexpr ref::Addr kNew = {0x617492, 0x616532};  // cdecl operator new(size)
        uint8_t* first = static_cast<uint8_t*>(ref::CallCdecl<void*>(kNew, 16u));
        b.skills.resize(2);
        for (size_t k = 0; k < 2; ++k) {
            b.skills[k] = {int32_t(fullPage() % 28), int32_t(1 + fullPage() % 3)};
            put32(first + 8 * k, b.skills[k].first);
            put32(first + 8 * k + 4, b.skills[k].second);
        }
        put32(e + 0x7c + 4, int32_t(uint32_t(uintptr_t(first))));
        put32(e + 0x7c + 8, int32_t(uint32_t(uintptr_t(first + 16))));
        put32(e + 0x7c + 12, int32_t(uint32_t(uintptr_t(first + 16))));
    }
}

// A random creature dwelling (generator, game +0x4e398, 0x5C each) on both sides, in place: the creatures now and
// then replaced (none, any type: the first level's are joined for free by the owner, generatorEvent), the counts with
// their boundaries (0, 1, the int16 limits), the owner (the visitor's, the local player's, none, any).
void RandomDwellingData(h3::map::Dwelling& d, uint8_t* e, int32_t visitor, int32_t local, std::mt19937& r,
                        bool crafted = false) {
    auto pick = [&r](std::initializer_list<int32_t> l) { return *(l.begin() + r() % l.size()); };
    for (int k = 0; k < 4; ++k) {
        if (r() % 3 == 0) d.creatures[k] = r() % 3 == 0 ? -1 : int32_t(r() % 145);
        if (r() % 2) d.counts[k] = int16_t(pick({0, 1, 2, int32_t(r() % 40), 32767, -1, -32768}));
        // First-level creatures (they join for free: the "no room" lines of a full army, twice for a human).
        if (crafted && r() % 3 == 0) d.creatures[k] = pick({0, 14, 28, 42, 56, 70, 84, 98, 118, 1, 15});
        if (crafted && r() % 2) d.counts[k] = 1;  // the singular names
        // A creature past the names (below 0 or above 150: the "" arms), the hacked map's.
        if (crafted && r() % 6 == 0) d.creatures[k] = pick({-2, -100, 151, 200, 255, 0x7fffffff, int32_t(0x80000000)});
    }
    // Coverage round 22 (its own stream): one crafted slot in eight a creature past the table whose row in the exe's
    // window after it reads level 0 (155, 161, 165, 170, 175: the DEF names' strings there), 1..40 of them: the
    // free join's lines with getArmyName's "" (GOG 0x4a1db2, 0x4a1e57; generatorEvent's 0x4abbcb).
    if (crafted) {
        static test::Stream c22d(22);
        static const int32_t kLevelZero[] = {155, 161, 165, 170, 175};
        for (int k = 0; k < 4; ++k)
            if (c22d() % 8 == 0) {
                d.creatures[k] = kLevelZero[c22d() % 5];
                d.counts[k] = int16_t(1 + c22d() % 40);
            }
    }
    if (r() % 2) d.owner = uint8_t(pick({visitor, local, 0xff, int32_t(r() % 8)}));
    std::memcpy(e + 4, d.creatures, 0x10);
    std::memcpy(e + 0x14, d.counts, 8);
    e[0x57] = d.owner;
    // Coverage round 21 (its own stream, the draws above unchanged): one crafted dwelling in four guarded by a stack
    // in its third slot only (the first slot empty: the guard question's search for the first stack, GOG 0x4a19af),
    // now and then of a type past the names (the question's "" name, 0x4a1a05; asked before any table read).
    if (crafted) {
        std::mt19937 rg(uint32_t(d.creatures[0]) * 2654435761u + uint32_t(d.counts[0]) * 40503u + uint32_t(d.owner));
        if (rg() % 4 == 0) {
            d.guards = h3::map::Army{};
            static const int32_t kPast[] = {151, 200, -2};
            d.guards.types[2] = rg() % 3 == 0 ? kPast[rg() % 3] : int32_t(rg() % 118);
            d.guards.counts[2] = int32_t(1 + rg() % 20);
            std::memcpy(e + 0x1c, d.guards.types, 0x1c);
            std::memcpy(e + 0x38, d.guards.counts, 0x1c);
        }
        // ADV-F05 / G01b (its own stream): one crafted dwelling in five guarded by one stack of a type and no troops
        // (count 0, -1 or INT_MIN in slot 0, 3 or 6): armyGroup::hasCreatures GOG 0x4496a0 reads only the types.
        static test::Stream g01b(0x1b01);
        if (g01b() % 5 == 0) {
            static const int32_t kNoTroops[] = {0, -1, int32_t(0x80000000)};
            d.guards = h3::map::Army{};
            const size_t slot = size_t(g01b() % 3) * 3;
            d.guards.types[slot] = int32_t(g01b() % 118);
            d.guards.counts[slot] = kNoTroops[g01b() % 3];
            std::memcpy(e + 0x1c, d.guards.types, 0x1c);
            std::memcpy(e + 0x38, d.guards.counts, 0x1c);
        }
    }
}

// A random seer hut reward (TSeerHut, NewfullMap +0x60, 0x13 each: +5 the type, +9 and +0xD the values) on both
// sides: every type of TSeerReward::giveReward with its boundaries (the 0..999 mana clamp and its negative arm, the
// signed bytes of morale, luck and the primary skills, a skill known or not, a full army), now and then none or an
// odd type byte.
int g_f07Rewards = 0;  // ADV-F07's crafted rewards
void RandomSeerReward(h3::map::SeerHut& hut, uint8_t* e, std::mt19937& r) {
    auto pick = [&r](std::initializer_list<int32_t> l) { return *(l.begin() + r() % l.size()); };
    hut.rewardType = r() % 12 == 0 ? pick({0, 11, 255}) : int32_t(1 + r() % 10);
    switch (hut.rewardType) {
    case 1: hut.reward = pick({0, 1, 1000, int32_t(r() % 20000), -1}); break;
    case 2: hut.reward = pick({-1000, -999, -1, 0, 1, 500, 998, 999, 1000, int32_t(r() % 2000) - 1000}); break;
    case 3: case 4: hut.reward = pick({-3, -2, -1, 1, 2, 3, 127, -128}); break;
    case 5: hut.reward = int32_t(r() % 7); hut.reward2 = pick({1, -1, 500, -500, 5000, int32_t(r() % 20000) - 10000}); break;
    case 6: hut.reward = int32_t(r() % 4); hut.reward2 = pick({1, 2, 5, 99, 127, -1, -128}); break;
    case 7: hut.reward = r() % 3 == 0 ? 4 : int32_t(r() % 28); hut.reward2 = int32_t(r() % 4); break;
    case 8: hut.reward = int32_t(r() % 144); break;
    case 9: hut.reward = int32_t(r() % 70); break;
    case 10: hut.reward = int32_t(r() % 145); hut.reward2 = pick({1, 2, int32_t(1 + r() % 100)}); break;
    default: break;
    }
    // ADV-F07 (its own stream): one primary skill, secondary skill or spell reward in three with an id past its array:
    // giveReward reads and writes the hero record (and the next / previous records) and the spell table's edges.
    static test::Stream f07(0xadf07);
    if ((hut.rewardType == 6 || hut.rewardType == 7 || hut.rewardType == 9) && f07() % 3 == 0) {
        auto pick07 = [](std::initializer_list<int32_t> l, uint32_t v) { return *(l.begin() + v % l.size()); };
        if (hut.rewardType == 6) hut.reward = pick07({4, 5, 13, 27, 100, 255, -1, -50}, f07());
        if (hut.rewardType == 7) hut.reward = pick07({28, 29, 40, 56, 57, 60, 100, 255, -1, -10}, f07());
        if (hut.rewardType == 9) hut.reward = pick07({70, 75, 80, 81, 85, -1, -5}, f07());
        ++g_f07Rewards;
    }
    std::memcpy(e + 5, &hut.rewardType, 4);
    std::memcpy(e + 9, &hut.reward, 4);
    std::memcpy(e + 0xd, &hut.reward2, 4);
}

// A seer hut's or quest guard's quest made satisfiable for the visitor on both sides (the image's type_quest at q):
// no deadline, a level of 0..the hero's (type 1), no primary skills or resources asked (2, 7), the hero itself (8),
// its owner (9); the other types as they are.
void SatisfiableQuest(h3::map::Quest& q, uint8_t* e, const HeroState& h, std::mt19937& r) {
    q.deadline = -1;
    std::memcpy(e + 0x3c, &q.deadline, 4);
    switch (q.type) {
    case 1: q.value = uint32_t(r() % uint32_t(std::max<int32_t>(h.level, 0) + 1)); std::memcpy(e + 0x40, &q.value, 4); break;
    case 2: q.primary = {}; std::memset(e + 0x40, 0, 4); break;
    case 7: q.resources = {}; std::memset(e + 0x40, 0, 0x1c); break;
    case 8: q.value = uint32_t(h.id) & 0xff; e[0x40] = uint8_t(q.value); break;
    case 9: q.value = uint32_t(uint8_t(h.owner)); e[0x40] = uint8_t(q.value); break;
    default: break;
    }
}

// Coverage round 21: an artifact quest made of one spell scroll (artifact 1; a hacked map's quest) that the visitor
// meets with a scroll of its own in the backpack, on both sides (the image's quest at e: the artifacts' vector at +0x44,
// int32 entries; the hero at he). The completion's hero::removeArtifact(1) returns at once (GOG 0x4e2ec3): the scroll
// stays with the hero. false when the quest is not an artifact quest with storage or the backpack is full.
bool ScrollQuest(h3::map::Quest& q, uint8_t* e, HeroState& h, uint8_t* he) {
    const uint32_t begin = h3mtest::U32At(e + 0x44);
    if (q.type != 5 || !begin || h3mtest::U32At(e + 0x48) == begin || h.backpackCount >= 64) return false;
    const int32_t scroll = 1;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(begin)), &scroll, 4);
    const uint32_t end = begin + 4;
    std::memcpy(e + 0x48, &end, 4);
    q.artifacts.assign(1, scroll);
    int slot = 0;
    while (slot < 64 && h.backpack[slot].id != -1) ++slot;
    if (slot == 64) return false;
    h.backpack[slot].id = 1;
    h.backpack[slot].extra = 0;  // Summon Boat
    ++h.backpackCount;
    nmtest::WriteHero(he, h);
    return true;
}

// Diff_ObjectVisits_Quests (net/debug coverage round 2): the seer huts' and quest guards' quests left as the map has
// them two times in three (the progress dialogs), their texts emptied (the column's default texts) and deadlines drawn.
bool g_questMode = false;

// An image VC6 string at s emptied (length 0, the buffer's first byte 0) and ours alike.
void EmptyVcText(std::string& ours, uint8_t* s) {
    ours.clear();
    const uint32_t ptr = h3mtest::U32At(s + 4);
    if (ptr) *reinterpret_cast<char*>(uintptr_t(ptr)) = 0;
    std::memset(s + 8, 0, 4);
}

// A quest's texts and deadline crafted on both sides (the image's type_quest at e): the proposal and the progress
// emptied one time in two each, a deadline (none, past or to come) one time in three.
void CraftQuestTexts(h3::map::Quest& q, uint8_t* e, std::mt19937& r) {
    // An experience, defeat-hero, monster, be-hero or belong-to-player quest made a primary skills quest one time in
    // two (their objects are at least the skill quest's 0x44 bytes, the data a dword at +0x40 the skill quest takes
    // whole; the vtables lie 0x3c apart, type t at +0x3c (t - 1); the destructor frees nothing of the class): the
    // maps' few skill quests leave its dialogs' arms unreached.
    if ((q.type == 1 || q.type == 3 || q.type == 4 || q.type == 8 || q.type == 9) && r() % 2) {
        const uint32_t vtable = h3mtest::U32At(e) - 0x3c * uint32_t(q.type - 2);
        std::memcpy(e, &vtable, 4);
        q.type = 2;
        for (uint8_t& v : q.primary) v = r() % 3 ? 0 : uint8_t(r() % 4 == 0 ? 1 + r() % 99 : 1 + r() % 6);
        std::memcpy(e + 0x40, q.primary.data(), 4);
        std::memcpy(&q.value, q.primary.data(), 4);
    }
    if (r() % 2) EmptyVcText(q.proposal, e + 0x08);
    if (r() % 2) EmptyVcText(q.progress, e + 0x18);
    if (r() % 3 == 0) {
        q.deadline = r() % 3 == 0 ? -1 : int32_t(r() % 300);
        std::memcpy(e + 0x3c, &q.deadline, 4);
    }
    // net-leftovers, from a stream of their own (the draws above unchanged): an artifact or creature quest with an empty
    // list (a hacked count of 0: isSatisfied's 0, joinTextList's ""), a creature type past the table in the list
    // (getArmyName's ""), an experience quest not yet met with a deadline to come.
    {
        std::mt19937 rx(uint32_t(q.type) * 7919u + uint32_t(q.value) * 31u + uint32_t(q.textVariant) + uint32_t(q.proposal.size()) * 131u + uint32_t(q.deadline));
        const int pick = int(rx() % 6);
        if ((q.type == 5 || q.type == 6) && pick == 0) {
            std::memcpy(e + 0x48, e + 0x44, 4);  // the vector's last := first
            q.artifacts.clear();
            q.creatureCounts.clear();
            if (q.type == 6) {
                std::memcpy(e + 0x58, e + 0x54, 4);
                q.creatureTypes.clear();
            }
        } else if (q.type == 6 && pick == 1 && !q.creatureTypes.empty() && h3mtest::U32At(e + 0x54)) {
            static const uint16_t kPast[] = {151, 200, 255, 1000};
            const uint16_t t = kPast[rx() % 4];
            std::memcpy(reinterpret_cast<void*>(uintptr_t(h3mtest::U32At(e + 0x54))), &t, 2);
            q.creatureTypes[0] = t;
        } else if (q.type == 7 && pick == 3) {
            // UI round 11: a resource quest whose proposal text was never allocated (an empty text in the map: the
            // reader's clear() of a string that never held anything keeps its NULL buffer): doProposalDialog's
            // c_str() "" arm (GOG 0x571b4c). The image's buffer is freed when no other string shares it.
            const uint32_t ptr = h3mtest::U32At(e + 0x0c);
            if (ptr && *reinterpret_cast<const uint8_t*>(uintptr_t(ptr - 1)) == 0) {
                ref::CallCdecl<void>(ref::Addr{0x60b0f0, 0} /* GOG 0x60ab30 */, ptr - 1);  // operator delete GOG 0x60ab30
                std::memset(e + 0x0c, 0, 12);
                q.proposal.clear();
            }
        } else if (q.type == 1 && pick >= 2) {
            // (UI round 11: four picks in six, two before: the progress dialog's freshly made text, GOG 0x56d536)
            q.value = 99;
            std::memcpy(e + 0x40, &q.value, 4);
            q.deadline = 1000;
            std::memcpy(e + 0x3c, &q.deadline, 4);
        }
    }
}

// UI round 13: an experience quest left as the map has it (not made satisfiable) gets level 99 and a deadline of day
// 1000 on both sides: a return visit's progress dialog builds its text with the time limit (a freshly made string,
// type_experience_quest::doProgressDialog GOG 0x56d536 / 0x56d53c).
int g_deadlineQuests = 0;
int g_f28Guards = 0;  // ADV-F28: quest guards with an expired quest and the seer-hut byte set
void DeadlineExperienceQuest(h3::map::Quest& q, uint8_t* e) {
    if (q.type != 1) return;
    q.value = 99;
    std::memcpy(e + 0x40, &q.value, 4);
    q.deadline = 1000;
    std::memcpy(e + 0x3c, &q.deadline, 4);
    ++g_deadlineQuests;
}

// Crafted cell data (Diff_ObjectVisits_Crafted) on both sides; 1 when the cell was changed.
int CraftCell(NewMapGame& game, uint8_t* g, MapCell& c, int32_t type, std::mt19937& r) {
    namespace o = h3::adv::object;
    auto pick = [&r](std::initializer_list<int32_t> l) { return *(l.begin() + r() % l.size()); };
    switch (type) {
    case o::kArtifact:
        // A guarded artifact (price 6): few guards (the won fight), now and then a defender past the creature names
        // (fightForArtifact's "" arms: a human is asked with the name before any table read).
        if (!(c.setup >> 31) && r() % 2) {
            const int32_t guard = r() % 4 == 0 ? pick({-2, -256, 151, 200, 255}) : int32_t(r() % 118);
            const uint32_t amount = r() % 3 ? 1 + r() % 3 : 1 + r() % 500;
            c.setup = 6u | (uint32_t(guard) & 0x1ffu) << 4 | (r() % 7) << 13 | amount << 17;
            return 1;
        }
        return 0;
    case o::kPrison:
        // A prison whose hero is no longer held there one time in two (the availability byte, game +0x4df18, not 0x41:
        // hired, in a tavern or another player's; branch coverage round 18): the message and eraseAndFizzle.
        if (c.setup < game.map.scenario.heroOwner.size() && game.map.scenario.heroOwner[c.setup] == 0x41 && r() % 2) {
            static const uint8_t kOther[] = {0xff, 0x40, 0, 3};
            const uint8_t v = kOther[r() % 4];
            game.map.scenario.heroOwner[c.setup] = v;
            g[0x4df18 + c.setup] = v;
            return 1;
        }
        return 0;
    case o::kMonster:
        // A single monster one time in three (branch coverage round 18: monstersSellOut's singular offer to a human,
        // monstersJoin's), the disposition kept.
        if (r() % 3 == 0) {
            c.setup = (c.setup & ~0xfffu) | 1u;
            return 1;
        }
        return 0;
    case o::kCorpse:
        // Coverage round 21: a corpse that still holds its treasure (bit 16, an artifact in the signed bits 6..15):
        // with the visitor's full backpack drawn above, the 1000 gold instead (GOG 0x4a5537..0x4a5586).
        {
            const uint32_t art = 7 + r() % 120;
            c.setup = (c.setup & 0xfffe003fu) | 1u << 16 | (art & 0x3ffu) << 6;
            return 1;
        }
    case o::kMine: {
        // Coverage round 21: a mine with guards of two stacks one time in two, owned by another player (the guards
        // the owner left) or unowned: doEventMine's "defended" prompt to a human (GOG 0x4a3a6e) and its doCombat
        // against the guards (0x4a3b32, 0x4a3b57); an unowned one with a single stack keeps combatMonsterEvent.
        std::vector<h3::map::Mine>& mines = game.map.map.objects.mines;
        const uint32_t mi = c.setup;
        const uint32_t base = h3mtest::U32At(g + 0x4e388 + 4);
        if (mi >= mines.size() || !base || r() % 2) return 0;
        h3::map::Mine& m = mines[mi];
        if (m.type > 6) return 0;  // a mine of a resource (not a lighthouse record)
        m.owner = r() % 3 ? uint8_t(r() % 8) : uint8_t(0xff);
        m.guards = h3::map::Army{};
        for (int k = 0; k < 2; ++k) {
            m.guards.types[size_t(k) * 3] = int32_t(r() % 118);
            m.guards.counts[size_t(k) * 3] = int32_t(1 + r() % 20);
        }
        // ADV-F05 / G01b (its own stream): one guarded mine in four with one stack of a type and no troops.
        static test::Stream g01b(0x1b02);
        if (g01b() % 4 == 0) {
            static const int32_t kNoTroops[] = {0, -1, int32_t(0x80000000)};
            m.guards = h3::map::Army{};
            const size_t slot = size_t(g01b() % 3) * 3;
            m.guards.types[slot] = int32_t(g01b() % 118);
            m.guards.counts[slot] = kNoTroops[g01b() % 3];
        }
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x40 * mi;
        e[0] = m.owner;
        std::memcpy(e + 4, m.guards.types, 0x1c);
        std::memcpy(e + 0x20, m.guards.counts, 0x1c);
        return 1;
    }
    case o::kHero: {  // the met hero's Tactics
        const int32_t id = int32_t(c.setup);
        if (id < 0 || size_t(id) >= game.heroes.size()) return 0;
        game.heroes[size_t(id)].secSkill[19] = int8_t(r() % 4);
        nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
        return 1;
    }
    default: return 0;
    }
}

// q7-adv-gen: an object type whose entrance cell a target may retype for a visit (no list of the game refers to the
// cell: no town, hero, boat, monster, gate, monolith, garrison, prison, grail, mine, dwelling, shipyard, bank, quest
// object, record-backed treasure, whirlpool, event, border object).
bool VtHost(int32_t t) {
    static const std::set<int32_t> no = {5,  6,  8,  9,  16, 17, 20, 24, 25,  26,  33,  34,  36,  42,  43,  44,
                                         45, 53, 54, 62, 79, 83, 84, 85, 87,  93,  98,  103, 111, 212, 215, 216,
                                         217, 218, 219, 220};
    return t > 0 && !no.count(t);
}

void RandomVisits(h3::adv::VisitState& v, std::mt19937& r) {
    for (uint8_t& b : v.infoFlags) b = r() % 3 ? 0 : uint8_t(r());
    for (uint8_t& b : v.keymasters) b = r() % 2 ? 0 : uint8_t(r());
    for (uint8_t& b : v.obelisks) b = r() % 3 ? 0 : uint8_t(r());
    for (uint8_t& b : v.cartographers) b = r() % 2 ? 0 : uint8_t(r());
    for (h3::adv::VisitState::Player& p : v.players) {
        p.gardens = r() % 2 ? 0 : uint32_t(r());
        p.springs = r() % 2 ? 0 : uint32_t(r());
        p.corpses = r() % 2 ? 0 : uint32_t(r());
        p.leanTos = r() % 2 ? 0 : uint32_t(r());
    }
    if (h3::mod::HdMapRules()) {  // HD+'s marks, a stream of their own
        std::mt19937 rm(uint32_t(v.infoFlags[0]) * 2654435761u + v.players[0].gardens);
        v.universities.assign(rm() % 12, 0);
        for (uint8_t& b : v.universities) b = rm() % 2 ? 0 : uint8_t(rm());
    }
}

// crafted (Diff_ObjectVisits_Crafted, branch coverage round 7): the same visits on its own stream, aimed at the arms
// the plain draws meet too rarely: the visitor's player a local human, guarded artifacts (the defender past the
// creature names too), heroes with Tactics, dwellings with one creature, shipyards with crafted boat cells, enemy
// towns with a garrison hero.
// The maps ObjectVisits ran with an edited advevent.txt (the oor recheck).
int g_editedAdvEventMaps = 0;

// oor-close-advmap: the visits of an edited-advevent map (every row empty) that reach the c_str "" arms of the
// rewards' texts - each needs a record no map draw gives often enough:
//  - a Pandora's box or an event without a message or guards whose eighth queued reward is the luck (GOG 0x4a00c3),
//    the morale (0x4a000d, one secondary skill before it) or a spell (0x4a06a2, eight learnable spells of level 1
//    and a spell book): the inlined addReward's showRewards with an empty message (giveBlackBoxReward GOG 0x49fa90);
//  - a customised spell scroll without a message, guarded by one Pikeman or unguarded (doCustomSpellScroll GOG
//    0x4a5a80, 0x4a5d29: the formatted line is empty);
//  - a creature bank whose only reward is one artifact (creatureBankEvent GOG 0x4abdc0, 0x4ac26c: the reward list is
//    the empty artifact format).
// The visitor is a human (ObjectVisits), every dialog is accepted and the battle won (g_acceptAll, g_forceWin). The
// records are changed on both sides and put back after the visit (undo); the image's vectors point at static arrays
// while the visit reads them.
struct OorCounts {
    int luck8 = 0, morale8 = 0, spells8 = 0, skill8 = 0, mana8 = 0, scrolls = 0, guardedScrolls = 0, banks = 0;
};

namespace oorclose {
int32_t g_skills[6];
int32_t g_spells[8];
int32_t g_bankArtifact[1];
// A VC6 vector ({+4 first, +8 last, +0xc end}) at v pointed at `bytes` bytes of data.
void PointVector(uint8_t* v, void* data, size_t bytes) {
    const uint32_t first = uint32_t(uintptr_t(data)), last = first + uint32_t(bytes);
    std::memcpy(v + 4, &first, 4);
    std::memcpy(v + 8, &last, 4);
    std::memcpy(v + 0xc, &last, 4);
}
// The vector emptied (last = first; the buffer kept).
void EmptyVector(uint8_t* v) { std::memcpy(v + 8, v + 4, 4); }
}  // namespace oorclose

void OorCloseVisit(NewMapGame& game, uint8_t* g, MapCell& cell, size_t ci, int32_t type, HeroState& h,
                   std::function<void()>& undo, OorCounts& n) {
    namespace o = h3::adv::object;
    using namespace oorclose;
    static test::Stream r(0x4a5d29u);
    static test::Tick<int> boxTick{"boxTick"}, scrollTick{"scrollTick"};
    const uint8_t* fm = g + h3mtest::o::kFullMap;
    auto put32 = [](uint8_t* at, int32_t v) { std::memcpy(at, &v, 4); };
    if (type == o::kPandorasBox || type == 26) {
        std::vector<h3::map::BlackBox>& boxes = game.map.map.objects.blackBoxes;
        const uint32_t index = cell.setup & 0x3ff;
        const uint32_t base = h3mtest::U32At(fm + 0x54);
        if (index >= boxes.size() || !base) return;
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0xe4 * index;
        h3::map::BlackBox& b = boxes[index];
        const h3::map::BlackBox was = b;
        std::array<uint8_t, 0xe4> imageWas{};
        std::memcpy(imageWas.data(), e, 0xe4);
        undo = [&game, index, was, imageWas, e] {
            if (index < game.map.map.objects.blackBoxes.size()) game.map.map.objects.blackBoxes[index] = was;
            std::memcpy(e, imageWas.data(), 0xe4);
        };
        // No message (a VC6 string without a buffer), no guards, resources, artifacts, skills, spells or creatures.
        b.treasure.message.clear();
        std::memset(e + 4, 0, 12);
        b.treasure.hasGuards = 0;
        e[0x10] = 0;
        for (int k = 0; k < 7; ++k) {
            b.resources[k] = 0;
            b.creatures.types[k] = -1;
            b.creatures.counts[k] = 0;
        }
        std::memcpy(e + 0x5c, b.resources, 0x1c);
        std::memcpy(e + 0xac, b.creatures.types, 0x1c);
        std::memcpy(e + 0xc8, b.creatures.counts, 0x1c);
        b.skills.clear();
        b.artifacts.clear();
        b.spells.clear();
        EmptyVector(e + 0x7c);
        EmptyVector(e + 0x8c);
        EmptyVector(e + 0x9c);
        // The variants: 0 luck as the eighth reward, 1 morale (one skill before), 2 a spell (eight spells), 3 a third
        // secondary skill (giveBlackBoxReward's out-of-line showRewards GOG 0x49fd05), 4 mana after two skills
        // (0x49fe17 / 0x49fea5: gained, lost below 0, clamped at 999 in turn).
        static test::Tick<int> manaTick{"manaTick"};
        int variant = boxTick++ % 5;
        const int wantSkills = variant == 1 ? 1 : variant == 3 ? 3 : variant == 4 ? 2 : 0;
        // The skills learnt: a new one while fewer than 8 (counted as they are learnt), else a known one raised.
        std::vector<std::pair<int32_t, int32_t>> skills;
        if (wantSkills) {
            int32_t count = h.secSkillCount;
            const int32_t start = int32_t(r() % 28);
            for (int32_t k = 0; k < 28 && int(skills.size()) < wantSkills; ++k) {
                const int32_t s = (start + k) % 28;
                if (h.secSkill[s] == 0 && count < 8) {
                    skills.emplace_back(s, int32_t(1 + r() % 3));
                    ++count;
                } else if (h.secSkill[s] > 0 && h.secSkill[s] < 3) {
                    skills.emplace_back(s, 3);
                }
            }
            if (int(skills.size()) < wantSkills) variant = 0, skills.clear();
        }
        if (variant == 2) {
            // Eight spells of level 1 the hero does not know, and a spell book.
            static const int32_t kLevel1[] = {3, 5, 15, 27, 30, 31, 35, 37, 41, 42, 43, 46, 53, 54};
            std::vector<int32_t> pool(std::begin(kLevel1), std::end(kLevel1));
            std::shuffle(pool.begin(), pool.end(), r);
            for (int k = 0; k < 8; ++k) {
                g_spells[k] = pool[size_t(k)];
                b.spells.push_back(pool[size_t(k)]);
                h.learnedSpells[pool[size_t(k)]] = 0;
            }
            PointVector(e + 0x9c, g_spells, sizeof g_spells);
            h.bodyArtifacts[17] = {0, -1};
            b.experience = b.mana = 0;
            b.morale = b.luck = 0;
            for (uint8_t& q : b.primary) q = 0;
            ++n.spells8;
        } else {
            // Experience and the four primary skills, then [skills,] mana (a hero with 10 points), morale, luck as
            // the variant needs them.
            b.experience = int32_t(1 + r() % 5000);
            for (uint8_t& q : b.primary) q = uint8_t(1 + r() % 20);
            b.mana = variant == 3 ? 0 : int32_t(1 + r() % 50);
            h.spellPoints = 10;
            if (variant == 4) {
                const int sub = manaTick++ % 3;
                if (sub == 1) b.mana = -int32_t(11 + r() % 50);  // more than the hero has: all of it lost
                if (sub == 2) h.spellPoints = int16_t(990 + r() % 9);  // clamped at 999
            }
            b.morale = variant >= 3 ? 0 : int8_t(r() % 2 ? 1 + r() % 3 : -int32_t(1 + r() % 3));
            b.luck = variant != 0 ? 0 : int8_t(r() % 2 ? 1 + r() % 3 : -int32_t(1 + r() % 3));
            for (size_t k = 0; k < skills.size(); ++k) {
                g_skills[2 * k] = skills[k].first;
                g_skills[2 * k + 1] = skills[k].second;
                b.skills.push_back(skills[k]);
            }
            if (!skills.empty()) PointVector(e + 0x7c, g_skills, 8 * skills.size());
            ++(variant == 0 ? n.luck8 : variant == 1 ? n.morale8 : variant == 3 ? n.skill8 : n.mana8);
        }
        put32(e + 0x50, b.experience);
        put32(e + 0x54, b.mana);
        e[0x58] = uint8_t(b.morale);
        e[0x59] = uint8_t(b.luck);
        std::memcpy(e + 0x78, b.primary, 4);
        return;
    }
    if (type == 16 || type == 24 || type == 25 || type == 84 || type == 85) {
        std::vector<h3::map::CreatureBank>& banks = game.lists.creatureBanks;
        const uint32_t bi = (cell.setup >> 13) & 0xfff;
        const uint32_t base = h3mtest::U32At(g + 0x4e3d8 + 4);
        if (bi >= banks.size() || !base) return;
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x6c * bi;
        h3::map::CreatureBank& bank = banks[bi];
        const h3::map::CreatureBank was = bank;
        std::array<uint8_t, 0x6c> imageWas{};
        std::memcpy(imageWas.data(), e, 0x6c);
        undo = [&game, bi, was, imageWas, e] {
            if (bi < game.lists.creatureBanks.size()) game.lists.creatureBanks[bi] = was;
            std::memcpy(e, imageWas.data(), 0x6c);
        };
        // Not yet looted (ExtraInfoUnion's m_empty, bit 25), guarded (one Pikeman when it had no guards), no reward
        // creature, no resources, one artifact.
        cell.setup &= ~0x2000000u;
        std::memcpy(ImageCells() + ci * 0x26, &cell.setup, 4);
        bool guarded = false;
        for (const int32_t t : bank.guards.types) guarded |= t != -1;
        if (!guarded) {
            bank.guards.types[0] = 0;
            bank.guards.counts[0] = 1;
        }
        std::memcpy(e, bank.guards.types, 0x1c);
        std::memcpy(e + 0x1c, bank.guards.counts, 0x1c);
        bank.resources.fill(0);
        std::memcpy(e + 0x38, bank.resources.data(), 0x1c);
        bank.rewardCount = 0;
        e[0x58] = 0;
        g_bankArtifact[0] = int32_t(7 + r() % 120);
        bank.artifacts = {g_bankArtifact[0]};
        PointVector(e + 0x5c, g_bankArtifact, sizeof g_bankArtifact);
        ++n.banks;
        return;
    }
    if (type == o::kArtifact || type == o::kSpellScroll) {
        // The cell made a customised spell scroll (bit 31) over a treasure record of the map without a message, as
        // uitest18 does for a computer's hero.
        std::vector<h3::map::Treasure>& ts = game.map.map.objects.treasures;
        const uint32_t base = h3mtest::U32At(fm + 0x30 + 4);
        if (ts.empty() || !base) return;
        const uint32_t ti = uint32_t(r() % ts.size());
        const uint32_t setupWas = cell.setup;
        const int32_t typeWas = cell.objectType;
        const int16_t subtypeWas = cell.objectSubtype;
        uint8_t* ic = ImageCells() + ci * 0x26;
        cell.objectType = o::kSpellScroll;
        cell.objectSubtype = 0;
        cell.setup = 0x80000000u | ti << 19 | (setupWas & 0x7ff00u) | uint32_t(r() % 70);
        std::memcpy(ic, &cell.setup, 4);
        std::memcpy(ic + 0x1e, &cell.objectType, 4);
        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x4c * ti;
        const h3::map::Treasure was = ts[ti];
        std::array<uint8_t, 0x4c> imageWas{};
        std::memcpy(imageWas.data(), e, 0x4c);
        h3::map::Treasure& tr = ts[ti];
        tr.message.clear();
        std::memset(e + 4, 0, 12);
        const bool guarded = scrollTick++ % 2 == 0;
        tr.hasGuards = uint8_t(guarded);
        tr.guards = h3::map::Army{};
        if (guarded) {
            tr.guards.types[0] = 0;  // one Pikeman
            tr.guards.counts[0] = 1;
        }
        e[0x10] = tr.hasGuards;
        std::memcpy(e + 0x14, tr.guards.types, 0x1c);
        std::memcpy(e + 0x30, tr.guards.counts, 0x1c);
        // Room in the backpack (a full one is the "no room" message before the scroll's record is read).
        if (int8_t(h.backpackCount) >= 64) {
            for (h3::game::HeroArtifact& a : h.backpack) a = {-1, -1};
            h.backpackCount = 0;
        }
        ++n.scrolls;
        n.guardedScrolls += guarded;
        undo = [&game, ti, was, imageWas, e, ci, ic, setupWas, typeWas, subtypeWas] {
            if (ti < game.map.map.objects.treasures.size()) game.map.map.objects.treasures[ti] = was;
            std::memcpy(e, imageWas.data(), 0x4c);
            h3::map::MapCell& vc = game.map.map.body.cells[ci];
            if (vc.objectType == h3::adv::object::kSpellScroll && vc.setup >> 31) {
                vc.setup = setupWas;
                vc.objectType = typeWas;
                vc.objectSubtype = subtypeWas;
                std::memcpy(ic, &setupWas, 4);
                std::memcpy(ic + 0x1e, &typeWas, 4);
                std::memcpy(ic + 0x22, &subtypeWas, 2);
            }
        };
    }
}

void ObjectVisits(bool crafted, bool net = false) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    AddHostPatches(patches, false);  // the image's own seedTo and showRoute: a local human's route after a battle
    VisitStand::AddPatches(patches, true);
    if (net) nb::AddPatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    VisitStand vs;
    {
        const std::string d = vs.Init(s);
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    const h3::adv::VisitTexts& texts = vs.texts;
    h3::adv::PuzzleTables& puzzles = vs.puzzles;
    int blankMaps = 0;  // oor-recheck: maps visited with genrltxt.txt blanked
    // The network mode (doCombat's network arms; see nb).
    std::unique_ptr<uistand::BytePatch> remoteOnRead, remoteOnEndRead;
    std::vector<std::unique_ptr<uistand::BytePatch>> visitNetReads;
    if (net) {
        remoteOnRead = nb::PatchRemoteOnRead();
        remoteOnEndRead = nb::PatchRemoteOnRead(nb::kRemoteOnEndRead);
        if (!remoteOnRead || !remoteOnEndRead) {
            test::Fail(__FILE__, __LINE__, "doCombat's read of g_remoteOn is not where it was");
            return;
        }
        visitNetReads = nb::PatchVisitNetReads();
        if (visitNetReads.empty()) {
            test::Fail(__FILE__, __LINE__, "the visits' reads of g_remoteOn / g_dPlay are not where they were");
            return;
        }
    }
    calltrap::Traps mapChangeTrap;  // ADV-G11: sendMapChange's other callers
    if (net) mapChangeTrap.Add(uint32_t(nb::kSendMapChange), 0, calltrap::Conv::Callee, &nb::TrapSendMapChange);
    g_netVisits = net;
    struct NetOff {
        ~NetOff() { g_netVisits = false; }
    } netOff;
    nmtest::Saved<uint64_t> savedControl(nb::kControlNetPos);  // both seats
    nb::Ours netOurs;
    nb::g_sends = nb::g_remoteBattles = nb::g_remoteDrops = nb::g_levelSends = nb::g_levelWaits = nb::g_pastWinners = 0;
    int remoteHumans = 0;

    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint32_t> savedMouse(kMouseManager);
    nmtest::Saved<int32_t> savedOver(kGameOver);
    nmtest::Saved<uint8_t> savedSolo(kGoSolo), savedSoloTest(ov::kGoSoloTest);
    nmtest::Saved<int32_t> savedSoloPos(ov::kSoloPos);
    nmtest::Saved<int32_t> savedBlackout(hb::kBlackoutPlayer), savedHumans(hb::kNumHumans), savedMoveActive(kMoveActive);
    nmtest::Saved<uint32_t> savedCombatManager(hb::kCombatManager);
    nmtest::Saved<uint8_t> savedRetreated(hb::kRetreated), savedSurrendered(hb::kSurrendered);
    g_imageBattles = 0;
    *At<uint8_t>(ov::kGoSoloTest) = 0;
    std::vector<uint8_t> mouse(0x100, 0);
    mouse[0x68] = 1;  // not visible: the mouse calls are skipped
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.data()));
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    NewMapGame game;
    // ADV-F09: hero::updateSpellList's write for a scroll's spell past 0..69 lands in the game's contiguous hero
    // records (another hero's fields), as in the image (SP-F41's scrolls 81..255 meet it).
    // The AI's equip (aiEquipArtifacts through the valuation stand) runs on its own copy of the tables: the same
    // records there, as the game shares one HeroTables (an AI hero's hacked scroll writes the next record too).
    s.tables.records = &game.heroes;
    av.tables.records = &game.heroes;
    // Past hero 155's record the write lands on the game's tail (heroOwner, ...): the game's byte there.
    s.tables.gameByte = [&game](int64_t off, uint8_t v) { return h3::map::GameMemory(game).PutU8(off, v); };
    av.tables.gameByte = s.tables.gameByte;
    struct RecordsOff {
        h3::game::HeroTables& t;
        ~RecordsOff() {
            t.records = nullptr;
            t.gameByte = nullptr;
        }
    } recordsOff{s.tables}, avRecordsOff{av.tables};
    g_imageWandering = true;
    int bad = 0, maps0 = 0, visits = 0, battles = 0, humanVisits = 0, dialogs = 0, notPorted = 0, garrisonHeroes = 0;
    int oorPrices = 0;  // ADV-F06: bought artifacts (price 1, 4, 5) whose resource nibble is 7..15
    int boxesDrawn = 0, dwellingsDrawn = 0;  // black boxes and dwellings drawn (RandomBlackBox, RandomDwellingData)
    int humanWindows = 0, hires = 0, puzzleWindows = 0, altars = 0;  // the windows of VisitWindows recorded (types -104 and below)
    int gateNoExits = 0;  // gates whose exit cell was made an empty object (coverage round 20)
    int fullBackpacks = 0;  // visitors of the corpse, the chests and the tomb given a full backpack (round 20)
    int gateCrashes = 0;  // the crash cases: a gate whose exit is a hero cell -1 (the image faulted, ours refused)
    std::map<int32_t, int> byType;
    std::map<std::string, int> skipped, refusals;
    int u18Scrolls = 0;  // uitest18
    OorCounts oorCounts;  // oor-close-advmap
    int cov22Treasures = 0, cov22Camps = 0, cov22Boxes = 0, cov22Landings = 0, cov22Pools = 0, cov22Piles = 0;  // cov22
    int unguardedPiles = 0;
    int cov22WidePools = 0;  // block A4: whirlpools with a stack past 2^31 by count * fight value
    int cov22DrawHoles = 0;  // cov22: objects taken out of one of their cells' draw lists
    int cov25HiddenHeroes = 0, cov25Visits = 0;  // cov25: footprint cells naming a hero off the map
    int cov22Monsters = 0;  // cov22: monsters of a type past the table (a constant exe row)
    int signedBankCounts = 0;  // ADV-F11: crafted banks whose reward count byte is 0x80..0xff
    int oorOwnerMonsters = 0;  // ADV-F12a: monster visits of a hero whose owner byte is 8, 9, 127 or -2
    int craftedCases = 0, enemyGarrisons = 0, emptyLiths = 0, lossHeroes = 0, emptyQuestTexts = 0, victories = 0;
    int emptyGarrisons = 0, scrollQuests = 0, scrollTick = 0, tavernPoints = 0;  // cov21
    ForEachMap(s, session, game, std::getenv("H3_OV_SEED") ? uint32_t(std::atoi(std::getenv("H3_OV_SEED"))) : g_questMode ? 6271 : net ? 4431 : crafted ? 7919 : 503, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        // convertObject's DEF (a captured town's capitol) is a stand-in: the image's resource cache stays untouched.
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        // The out-of-range recheck (crafted, its own stream; re/notes/oor-recheck-advmap.md): one map in four with an
        // edited advevent.txt - every row empty, on both sides (the image's rows point at our strings), put back after
        // the map: the visits' formats and messages of an edited LOD (the VC6 strings' c_str "" arms of the rewards'
        // texts: giveBlackBoxReward, doCustomSpellScroll, creatureBankEvent).
        struct EditedAdvEvents {
            VisitStand& vs;
            std::vector<std::string> saved;
            bool on = false;
            void Point() {
                for (size_t k = 0; k < vs.advRows.size() && k < vs.texts.adventureEvents.size(); ++k)
                    vs.advRows[k] = vs.texts.adventureEvents[k].c_str();
            }
            ~EditedAdvEvents() {
                if (!on) return;
                vs.texts.adventureEvents = saved;
                Point();
            }
        } editedAdvEvents{vs};
        if (crafted && !net && !g_questMode && std::mt19937(uint32_t(run.mi * 2654435761u + 0x4a5d29u))() % 4 == 0) {
            editedAdvEvents.saved = vs.texts.adventureEvents;
            for (std::string& t : vs.texts.adventureEvents) t.clear();
            editedAdvEvents.Point();
            editedAdvEvents.on = true;
            ++g_editedAdvEventMaps;
        }
        // oor-recheck (town-ai, its own stream): one map in four with genrltxt.txt's lines all empty on both sides
        // (blank_text.h, an edited LOD): every visit message formatted from it is empty (the blocked shipyard's GOG
        // 0x49e450).
        static test::Stream blankStream(0x49e450);
        blanktext::BlankGeneralText blank(s.db.texts, !net && ref::CurrentBuild() == ref::Build::Gog && blankStream() % 4 == 0,
                                          {&vs.texts.general, &s.general});
        blankMaps += blank.On();
        // The object entrances of the map by type.
        std::map<int32_t, std::vector<size_t>> entrances;
        {
            const MapBody& b = game.map.map.body;
            for (size_t i = 0; i < b.cells.size(); ++i)
                if (((b.cells[i].flags & 0x1000) && b.cells[i].objectType > 0) || b.cells[i].objectType == 26)
                    entrances[b.cells[i].objectType].push_back(i);  // events (26) trigger without the entrance flag
        }
        if (entrances.empty()) return "-no objects";
        std::vector<int32_t> types;
        for (const auto& e : entrances) types.push_back(e.first);
        std::vector<int32_t> favoured;
        if (g_questMode) {  // only the seer huts and quest guards
            for (const int32_t t : types)
                if (t == h3::adv::object::kSeerHut || t == h3::adv::object::kQuestGuard) favoured.push_back(t);
            if (favoured.empty()) return "-no quests";
        }
        for (const int32_t t : types)
            if (!g_questMode && (t == 26 || t == 6 || t == 17 || t == 20 || t == 83 || t == 215 || t == 5 ||
                (crafted && (t == 87 || t == 34 || t == 98 || t == 54 || t == 16 || t == 53 || t == 33 || t == 219))))
                favoured.push_back(t);
        // The objects that fight (monsters, creature banks and their kin, mines, garrisons, heroes, towns, the
        // pyramid): the human-side battles (branch coverage round 6).
        std::vector<int32_t> fights;
        for (const int32_t t : types)
            if (t == 54 || t == 16 || t == 24 || t == 25 || t == 84 || t == 85 || t == 53 || t == 33 || t == 219 ||
                t == 34 || t == 98 || t == 63)
                fights.push_back(t);
        // oor-close-advmap (an edited-advevent map; its own stream): half the visits go to a Pandora's box, an event,
        // a creature bank or an artifact / spell scroll (made a customised scroll) when the map has one - the visits
        // OorCloseVisit crafts (re/notes/oor-close-advmap.md).
        std::vector<int32_t> oorTypes;
        if (editedAdvEvents.on)
            for (const int32_t t : types)
                if (t == 6 || t == 26 || t == 16 || t == 24 || t == 25 || t == 84 || t == 85 ||
                    ((t == 5 || t == 93) && !game.map.map.objects.treasures.empty()))
                    oorTypes.push_back(t);
        static test::Stream oorPick(0x4ac26cu);
        ReadVisits(g, game.visits);
        // Coverage round 22: the creature window ours reads (the exe file's bytes after the traits table) is the
        // image's memory there.
        if (crafted && s.tables.creatureWindow) {
            const uint8_t* base = At<uint8_t>(ref::Addr{0x6703b8, 0x66f3d8}) +
                                  size_t(h3::game::kCreatureWindowFirst) * size_t(h3::game::kCreatureRecordSize);
            if (std::memcmp(base, s.tables.creatureWindow->data(), s.tables.creatureWindow->size()) != 0)
                return std::string("the creature window differs from the image's memory");
        }
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::string result;
        // crafted: more rounds (the rare arms need the draws); a target may ask for more (visit_targets.h).
        const int rounds = (test::Full() ? 6 : crafted ? 5 : 3) + (vt::g_target ? vt::g_target->moreRounds : 0);
        bool mapDone = false;  // a crash case ends the map (the image's state after its fault is not compared)
        for (int round = 0; round < rounds && result.empty() && !mapDone; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (crafted) {
                // The visitor's player (one round in two) and the others (one in three) local humans (Prepare's
                // level world reads the flags): the local human's messages, the defender's "under attack" gate.
                for (int q = 0; q < 8; ++q) {
                    if (q == rd.p ? r() % 2 != 0 : r() % 3 != 0) continue;
                    game.players[size_t(q)].human = 1;
                    nmtest::PlayerAt(g, q)[0xe2] = 1;
                    nmtest::PlayerAt(g, q)[0xe1] = 1;
                    // The network mode: another player's human plays at another machine one time in two.
                    if (net && q != rd.p && r() % 2 == 0 && !std::getenv("H3_NB_LOCAL")) {
                        nmtest::PlayerAt(g, q)[0xe1] = 0;
                        ++remoteHumans;
                    }
                }
            }
            if (r() % 4) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            OurHost oh;
            oh.game = &game;
            oh.sw = &w.sw;
            oh.player = rd.p;
            oh.Wire();
            int32_t moveActive = 0;
            RandomAdv(oh, r, rd.local, &moveActive);
            *At<int32_t>(kMoveActive) = moveActive;  // g_aiHeroMoveActive alike (hideRoute's debug arm)
            oh.adv.completeDrawEnabled = int32_t(r() % 2);  // the pickups' fizzle draws its sample then
            *At<int32_t>(kCompleteDrawOn) = oh.adv.completeDrawEnabled;
            h3::adv::TownVisitWorld townVisit = VisitWorld(rd, w, av, game, oh);
            rd.oc.adv = &oh.adv;
            rd.oc.fizzleDraw = &OurCentreFizzle;
            // hero::giveArtifact asks game::getLocalPlayerGamePos() (g_localGamePos outside hot seat), not the
            // current player, whether to assemble a completed combination: ask the image's own function.
            rd.oc.localGamePos = [g] { return ref::CallThis<int32_t>(ov::kLocalPos, static_cast<void*>(g)); };
            *At<int32_t>(kGameOver) = 0;
            oh.spells.own = &rd.oc;
            oh.spells.levels = &s.levelConsts;
            h3::game::EndGameState st;
            for (int p = 0; p < 8; ++p) {
                st.deathCountDown[size_t(p)] = int8_t(nmtest::PlayerAt(g, p)[0x3d]);
                st.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
                // The hero context's isLocalHuman too (a local human's route and cursor after a human battle's
                // heroLoses and mobilizeCurrHero).
                oh.hc.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
            }
            oh.hc.localPlayer = rd.local;
            if (std::getenv("H3_VISIT_TRACE"))
                std::fprintf(stderr, "[round] p %d local %d e1 %d e2 %d hc %d st %d\n", rd.p, rd.local,
                             nmtest::PlayerAt(g, rd.p)[0xe1], nmtest::PlayerAt(g, rd.p)[0xe2],
                             int(oh.hc.isLocal[size_t(rd.p)]), int(st.isLocal[size_t(rd.p)]));
            h3::combat::AiCombatWorld acw;
            acw.heroGoldCost = *At<int32_t>(ov::kHeroGoldCost);
            acw.levels = &s.levelConsts;
            acw.towns = av.w.towns;
            h3::game::VictoryContext vc;
            vc.own = &rd.oc;
            vc.state = &st;
            vc.general = &s.general;
            vc.adventureControl = *At<int32_t>(nmtest::nm::kNetwork1) != 0;  // the image's (checkEndGame acts with it)
            vc.currentPlayer = rd.p;  // g_currentPlayer (the local player may be another)
            vc.mpProtocol = *At<int32_t>(ref::Addr{0x698a40, 0});    // g_mpNetProtocol
            vc.localGamePos = *At<int32_t>(ref::Addr{0x6995a4, 0});  // g_localGamePos (getLocalPlayerGamePos)
            // getPlayerName's defaults (doCombat's "under attack" message names the defender).
            for (int k = 0; k < 8; ++k)
                vc.playerColors[size_t(k)] = *At<const char*>(ref::Addr{0x6a7e60 + 4 * uint32_t(k), 0});
            vc.emptyPlayerName =
                reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(At<uint8_t>(ref::Addr{0x4ce820, 0}) + 0x5f)));
            PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int32_t> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
            if (ids.empty()) continue;
            const int perRound = (test::Full() ? 24 : crafted ? 16 : 12) + (vt::g_target ? vt::g_target->moreVisits : 0);
            for (int vi = 0; vi < perRound && result.empty() && !mapDone; ++vi) {
                // One visit in four of the types whose records are drawn (events, Pandora's boxes, dwellings, seer
                // huts, quest guards, artifacts) when the map has them.
                const uint32_t pick = r() % 8;
                int32_t type = !favoured.empty() && pick < (crafted ? 6u : 2u) ? favoured[r() % favoured.size()]
                               : !fights.empty() && pick < 4 ? fights[r() % fights.size()]
                                                             : types[r() % types.size()];
                const bool oorVisit = !vt::g_target && !oorTypes.empty() && oorPick() % 2 == 0;
                if (oorVisit) type = oorTypes[oorPick() % oorTypes.size()];
                // q7-adv-gen (visit_targets.h): a target's type when the map has one (one time in two), else a host
                // object's cell retyped below.
                static test::Stream vtPick(0x9a7e1u);
                if (vt::g_target) {
                    std::vector<int32_t> have, hosts;
                    for (const int32_t t : vt::g_target->types)
                        if (entrances.count(t)) have.push_back(t);
                    for (const int32_t t : types)
                        if (VtHost(t)) hosts.push_back(t);
                    if (!vt::g_target->retype) hosts.clear();
                    if (!have.empty() && (hosts.empty() || vtPick() % 2)) type = have[vtPick() % have.size()];
                    else if (!hosts.empty()) type = hosts[vtPick() % hosts.size()];
                    else break;
                }
                const std::vector<size_t>& cells = entrances[type];
                const size_t ci = cells[r() % cells.size()];
                MapCell& cell = game.map.map.body.cells[ci];
                if (cell.objectType != type || (!(cell.flags & 0x1000) && type != 26)) continue;  // erased or moved
                // q7-adv-gen: a host cell retyped to one of the target's types for the visit (put back after on both
                // sides unless the visit erased the object).
                struct VtRetype {
                    std::function<void()> f;
                    ~VtRetype() {
                        if (f) f();
                    }
                } vtRetype;
                if (vt::g_target && std::find(vt::g_target->types.begin(), vt::g_target->types.end(), type) ==
                                        vt::g_target->types.end()) {
                    const std::vector<int32_t>& into =
                        vt::g_target->retypeTo.empty() ? vt::g_target->types : vt::g_target->retypeTo;
                    const int32_t to = into[vtPick() % into.size()];
                    const int16_t sub = vt::g_target->subtype ? vt::g_target->subtype(to, vtPick) : int16_t(0);
                    uint8_t* ic = ImageCells() + ci * 0x26;
                    const int32_t typeWas = cell.objectType;
                    const int16_t subWas = cell.objectSubtype;
                    const uint32_t setupWas = cell.setup;
                    cell.objectType = to;
                    cell.objectSubtype = sub;
                    std::memcpy(ic + 0x1e, &cell.objectType, 4);
                    std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                    type = to;
                    ++vt::g_target->retyped;
                    vtRetype.f = [&game, ci, ic, to, typeWas, subWas, setupWas] {
                        h3::map::MapCell& vc = game.map.map.body.cells[ci];
                        if (vc.objectType != to) return;
                        vc.objectType = typeWas;
                        vc.objectSubtype = subWas;
                        vc.setup = setupWas;
                        std::memcpy(ic, &setupWas, 4);
                        std::memcpy(ic + 0x1e, &typeWas, 4);
                        std::memcpy(ic + 0x22, &subWas, 2);
                    };
                }
                const bool human = r() % 2 == 0 || oorVisit;
                // An event object (type 26): advManager::handleMapEvent on both sides (moveHero's call for the cell
                // stepped on), not dispatchEvent.
                const bool mapEvent = type == 26;
                if (!mapEvent && !h3::adv::DispatchEventPorted(type, human)) {
                    ++notPorted;
                    continue;
                }
                const int32_t hero = ids[r() % ids.size()];
                // Not the cell of the visitor or of the current hero (no visit of the game goes there).
                if (type == h3::adv::object::kHero &&
                    (int32_t(cell.setup) == hero || int32_t(cell.setup) == game.players[size_t(rd.p)].currentHero))
                    continue;
                HeroState& h = game.heroes[size_t(hero)];
                // What a crafted case changes outside the visit's own state is put back when the visit ends.
                struct Undo {
                    std::function<void()> f;
                    ~Undo() {
                        if (f) f();
                    }
                } undo;
                RandomVisitor(h, r);
                if (type == h3::adv::object::kAnchorPoint && r() % 2) h.flags |= 0x40000;
                // Coverage round 22 (crafted, its own stream; put back after the visit on both sides):
                //  - one visit in ten is a landing instead: the cell retyped an anchor point (an anchor is no map
                //    object: its visit is moveHero's), the hero in a boat, the Admiral's Hat (136) on its head one
                //    time in two (doEventAnchor's movement rescaled by getMobility, GOG 0x49e6af, 0x49e6c1) and the
                //    complete draw on one time in two (its fizzle's pointer calls, 0x49e757, 0x49e7ab);
                //  - a whirlpool's visitor with a single stack of two or more (doWhirlpool's halving, 0x4acb68).
                struct Undo22 {
                    std::function<void()> f;
                    ~Undo22() {
                        if (f) f();
                    }
                } c22Landing;
                std::mt19937 c22m(uint32_t(int(ci) * 2654435761u + uint32_t(hero) * 97u + uint32_t(round) * 13u + 22u));
                {
                    namespace o = h3::adv::object;
                    const bool landing = crafted && !net && !vt::g_target && c22m() % 10 == 0 && type != 26 && type != o::kHero &&
                                         type != o::kTown && type != o::kSubterraneanGate && type != o::kAnchorPoint;
                    const bool pool = crafted && type == o::kWhirlpool;
                    if (landing || pool) {
                        const HeroState heroWas = h;
                        const int32_t typeWas = cell.objectType;
                        const int32_t drawWas = oh.adv.completeDrawEnabled;
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        if (landing) {
                            cell.objectType = o::kAnchorPoint;
                            std::memcpy(ic + 0x1e, &cell.objectType, 4);
                            h.flags = (h.flags | 0x40000u) & ~0x1000000u;
                            if (c22m() % 2) h.bodyArtifacts[0] = {136, -1};
                            oh.adv.completeDrawEnabled = int32_t(c22m() % 2);
                            *At<int32_t>(kCompleteDrawOn) = oh.adv.completeDrawEnabled;
                            ++cov22Landings;
                        } else {
                            int slot = -1;
                            for (int k = 0; k < 7 && slot < 0; ++k)
                                if (h.armyTypes[k] != -1) slot = k;
                            if (slot < 0) slot = 0, h.armyTypes[0] = 0;
                            for (int k = 0; k < 7; ++k)
                                if (k != slot) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
                            h.armyCounts[slot] = int32_t(2 + c22m() % 60);
                            ++cov22Pools;
#ifdef H3_HD_STAND
                            // Block A4 on the HD stand (SoD_SP's FixCreaturesOverflow, doWhirlpool's 64-bit product):
                            // one time in two a second stack whose count * fight value passes 2^31 (the original's
                            // product wraps negative and that stack is halved; with the option the small one is). The
                            // GOG run keeps its stream.
                            if (c22m() % 2) {
                                const int other = (slot + 1 + int(c22m() % 6)) % 7;
                                const int32_t t = int32_t(c22m() % 118);
                                const std::optional<int32_t> fv =
                                    s.tables.creatures && size_t(t) < s.tables.creatures->size()
                                        ? std::optional<int32_t>((*s.tables.creatures)[size_t(t)].fightValue)
                                        : std::nullopt;
                                if (fv && *fv > 0) {
                                    const int64_t want = (int64_t(1) << 31) + int64_t(c22m() % (1u << 30));
                                    h.armyTypes[other] = t;
                                    h.armyCounts[other] = int32_t(std::min<int64_t>(INT32_MAX, want / *fv + 1));
                                    ++cov22WidePools;
                                }
                            }
#endif
                        }
                        // doWhirlpool acts for a human player's hero only (game::isHuman of the owner): made one for
                        // the visit.
                        const int8_t poolOwner = int8_t(h.owner);
                        const uint8_t ownerHumanWas = pool && poolOwner >= 0 && poolOwner < 8 ? game.players[size_t(poolOwner)].human : 0;
                        const uint8_t ownerImageWas = pool && poolOwner >= 0 && poolOwner < 8 ? nmtest::PlayerAt(g, poolOwner)[0xe2] : 0;
                        if (pool && poolOwner >= 0 && poolOwner < 8) {
                            game.players[size_t(poolOwner)].human = 1;
                            nmtest::PlayerAt(g, poolOwner)[0xe2] = 1;
                        }
                        c22Landing.f = [&game, &oh, g, hero, heroWas, ic, ci, typeWas, landing, drawWas, pool, poolOwner,
                                        ownerHumanWas, ownerImageWas] {
                            if (pool && poolOwner >= 0 && poolOwner < 8) {
                                game.players[size_t(poolOwner)].human = ownerHumanWas;
                                nmtest::PlayerAt(g, poolOwner)[0xe2] = ownerImageWas;
                            }
                            HeroState& vh = game.heroes[size_t(hero)];
                            vh.flags = heroWas.flags;
                            vh.bodyArtifacts[0] = heroWas.bodyArtifacts[0];
                            std::memcpy(vh.armyTypes, heroWas.armyTypes, sizeof vh.armyTypes);
                            std::memcpy(vh.armyCounts, heroWas.armyCounts, sizeof vh.armyCounts);
                            nmtest::WriteHero(nmtest::HeroAt(g, hero), vh);
                            if (landing) {
                                game.map.map.body.cells[ci].objectType = typeWas;
                                std::memcpy(ic + 0x1e, &typeWas, 4);
                                oh.adv.completeDrawEnabled = drawWas;
                                *At<int32_t>(kCompleteDrawOn) = drawWas;
                            }
                        };
                    }
                }
                if (crafted) h.secSkill[19] = int8_t(r() % 4);  // Tactics (doCombat's aiArrangeArmyForCombat of the defender)
                if (crafted && r() % 3 == 0) {  // a full army (the rewards' and dwellings' join arms without room)
                    for (int k = 0; k < 7; ++k)
                        if (h.armyTypes[k] == -1) {
                            h.armyTypes[k] = SomeCreature(av.stats, r);
                            h.armyCounts[k] = int32_t(1 + r() % 20);
                        }
                }
                if (crafted && r() % 4 == 0) h.spellPoints = int16_t(990 + r() % 10);  // the mana rewards' 999 clamp
                // cov21: a hex-edited Defense of 100..127 at a School of War (the AI's choice clamps it to 99: GOG
                // 0x4a7bd5).
                if (crafted && type == h3::adv::object::kSchoolOfWar) h.primarySkill[1] = int8_t(100 + r() % 28);
                // cov20: a full backpack (64) at the corpse, the chests and the warrior's tomb one time in two: their
                // gold instead of the artifact (doEventSkeleton 0x4a5537..0x4a5586, doEventTreasure 0x4a65da).
                {
                    namespace o = h3::adv::object;
                    if (crafted && (type == o::kCorpse || type == o::kTreasureChest || type == o::kSeaChest ||
                                    type == o::kWarriorsTomb) && r() % 2) {
                        for (int32_t k = 0; k < h3::game::kBackpackSize; ++k)
                            if (h.backpack[k].id == -1) h.backpack[k] = {int32_t(7 + k % 20), -1};
                        h.backpackCount = uint8_t(h3::game::kBackpackSize);
                        ++fullBackpacks;
                    }
                    // uitest13 (its own stream): a full backpack at a spell scroll one time in two: the human's "no
                    // room" message and the AI's skip (doEventSpellScroll 0x4a5ebc..0x4a5ef0).
                    static test::Stream scrollPack(0x4a5ebcu);
                    if (crafted && type == o::kSpellScroll && scrollPack() % 2) {
                        for (int32_t k = 0; k < h3::game::kBackpackSize; ++k)
                            if (h.backpack[k].id == -1) h.backpack[k] = {int32_t(7 + k % 20), -1};
                        h.backpackCount = uint8_t(h3::game::kBackpackSize);
                        ++fullBackpacks;
                    }
                }
                // ADV-F12a (its own stream): a monster visit of a hero whose owner byte is 8, 9, 127 or -2 one time in
                // four: monstersSellOut reads and takes m_players[owner].m_resources[gold] of the overlaid record
                // (GOG 0x4a72a5), aiBribeMonsters / monstersJoin follow; -2 lies on the world map's object library.
                Undo oorOwner;
                {
                    static test::Stream ownerBytes(0x4a72a5u);
                    if (crafted && type == h3::adv::object::kMonster && ownerBytes() % 4 == 0) {
                        static const int8_t kOwners[] = {8, 9, 127, -2};
                        const int8_t was = h.owner;
                        h.owner = kOwners[ownerBytes() % 4];
                        ++oorOwnerMonsters;
                        oorOwner.f = [&game, g, hero, was] {
                            game.heroes[size_t(hero)].owner = was;
                            nmtest::WriteHero(nmtest::HeroAt(g, hero), game.heroes[size_t(hero)]);
                        };
                    }
                }
                nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                RandomCellData(cell, r);
                if (crafted) craftedCases += CraftCell(game, g, cell, type, r);
                if (crafted && (type == 16 || type == 24 || type == 25 || type == 84 || type == 85) && r() % 2) {
                    // A creature bank (game +0x4e3d8, 0x6c each: the guards, +0x54 the reward's creature, +0x58 its
                    // number): one creature as the reward (the singular name), now and then a creature past the
                    // names; one guard in all (the leader's singular name).
                    const uint32_t bi = (cell.setup >> 13) & 0xfff;
                    if (bi < game.lists.creatureBanks.size()) {
                        h3::map::CreatureBank& bank = game.lists.creatureBanks[bi];
                        uint8_t* be = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + 0x4e3d8 + 4))) + 0x6c * bi;
                        // ADV-F11: now and then a count byte of 0x80..0xff (tested signed: no reward creatures).
                        const bool signedCount = r() % 4 == 0;
                        bank.rewardCount = signedCount ? uint8_t(0x80 + r() % 0x80) : 1;
                        signedBankCounts += signedCount;
                        if (r() % 6 == 0) {
                            // 150: one past the traits' rows (ADV-F10: the image faults on its name, ours refuses).
                            static const int32_t kPast[] = {-2, -100, 151, 200, 150};
                            bank.rewardType = kPast[r() % 5];
                        } else if (bank.rewardType < 0 || bank.rewardType > 144) {
                            bank.rewardType = SomeCreature(av.stats, r);
                        }
                        if (r() % 3 == 0) {
                            int first = -1;
                            for (int k = 0; k < 7; ++k)
                                if (bank.guards.types[k] != -1 && first < 0) first = k;
                            for (int k = 0; k < 7 && first >= 0; ++k) {
                                if (k == first) {
                                    bank.guards.counts[k] = 1;
                                } else {
                                    bank.guards.types[k] = -1;
                                    bank.guards.counts[k] = 0;
                                }
                            }
                        }
                        // ADV-F33: now and then a guard past the creatures (the leader's AI value from the exe's row):
                        // rows CreatureRowAt serves (150..181, -8..-1, -596, 555..603) and one in unknown memory (200).
                        if (r() % 5 == 0) {
                            static const int32_t kPastGuards[] = {151, 181, -2, -8, -596, 555, 600, 200};
                            for (int k = 0; k < 7; ++k)
                                if (bank.guards.types[k] != -1) {
                                    bank.guards.types[k] = kPastGuards[r() % 8];
                                    break;
                                }
                        }
                        std::memcpy(be, bank.guards.types, 0x1c);
                        std::memcpy(be + 0x1c, bank.guards.counts, 0x1c);
                        std::memcpy(be + 0x54, &bank.rewardType, 4);
                        be[0x58] = bank.rewardCount;
                        ++craftedCases;
                    }
                }
                // Coverage round 22 (crafted, its own stream; put back after the visit on both sides): a human's
                // visits to records holding creatures past the table (getArmyName's "" arms read no traits there)
                // and to custom treasures without a message.
                //  - a customised artifact (bit 31) one time in two: its treasure record guarded by one to three
                //    stacks, now and then past the creatures, its message emptied: doCustomArtifact's guard list
                //    prompt with the "" names (GOG 0x49f221, 0x49f36e, 0x49f3a5);
                //  - a customised resource pile one time in two: guarded, its message emptied (no prompt: the battle,
                //    doCustomResource 0x4a4855);
                //  - a refugee camp of a human player's hero one time in two: its creature past the table and some
                //    left (the "recruit?" question's "" name, doEventRefugeeCamp 0x4a46a0; the accepted recruit is
                //    the recorded window);
                //  - a black box (below, after its draw) one time in two: one or two of its creatures past the table
                //    (giveBlackBoxReward's join lines, 0x4a07e5 / 0x4a0887); the hero's army put back after.
                Undo c22Undo;
                // A dwelling's creatures past the table that join the visitor (the window's level-0 types) leave its
                // army as it was after the visit, on both sides: the later visits of the round do not carry them.
                Undo c22Army;
                if (crafted) {
                    std::array<int32_t, 7> armyTypes{}, armyCounts{};
                    std::memcpy(armyTypes.data(), h.armyTypes, sizeof h.armyTypes);
                    std::memcpy(armyCounts.data(), h.armyCounts, sizeof h.armyCounts);
                    c22Army.f = [&game, g, hero, armyTypes, armyCounts] {
                        HeroState& vh = game.heroes[size_t(hero)];
                        bool past = false;
                        for (const int32_t t : vh.armyTypes) past |= t != -1 && (t < 0 || t > 150);
                        if (!past) return;
                        std::memcpy(vh.armyTypes, armyTypes.data(), sizeof vh.armyTypes);
                        std::memcpy(vh.armyCounts, armyCounts.data(), sizeof vh.armyCounts);
                        nmtest::WriteHero(nmtest::HeroAt(g, hero), vh);
                    };
                }
                std::mt19937 c22(uint32_t(craftedCases * 7919 + int(ci) * 31 + hero * 131 + 22));
                // - a hacked map's object missing from one of its template cells' draw lists (that list keeping
                //   other parts), one crafted visit in four, on both sides and kept: the visit's eraseObj searches
                //   that list to its end (GOG 0x4aace0).
                if (crafted && c22() % 4 == 0) {
                    const int32_t index = int16_t(cell.drawnObject);
                    h3::map::MapObjects& mo = game.map.map.objects;
                    if (index >= 0 && size_t(index) < mo.objects.size() && mo.objects[size_t(index)].templateIndex < mo.templates.size()) {
                        const h3::map::MapObject& ob = mo.objects[size_t(index)];
                        const h3::map::ObjectTemplate& tp = mo.templates[ob.templateIndex];
                        h3::map::MapBody& mb = game.map.map.body;
                        bool done = false;
                        for (int32_t iy = 0; iy < int8_t(tp.height) && !done; ++iy)
                            for (int32_t ix = 0; ix < int8_t(tp.width) && !done; ++ix) {
                                const int32_t x = int32_t(ob.x) - ix, y = int32_t(ob.y) - iy;
                                if (x < 0 || y < 0 || x >= mb.size || y >= mb.size) continue;
                                const size_t k = size_t((int64_t(ob.z) * mb.size + y) * mb.size + x);
                                if (k == ci || k >= mb.cells.size()) continue;  // not the entrance's own cell
                                h3::map::MapCell& dc = mb.cells[k];
                                if (dc.draws.size() < 2) continue;
                                size_t at = dc.draws.size();
                                for (size_t e = 0; e < dc.draws.size(); ++e)
                                    if (dc.draws[e].object == uint16_t(index)) at = e;
                                if (at == dc.draws.size()) continue;
                                uint8_t* ic = ImageCells() + k * 0x26;
                                uint8_t* first = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(ic + 0x12)));
                                uint8_t* last = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(ic + 0x16)));
                                if (!first || size_t(last - first) != 4 * dc.draws.size() ||
                                    h3mtest::U32At(first + 4 * at) != (uint32_t(dc.draws[at].object) | uint32_t(dc.draws[at].tile) << 16 |
                                                                       uint32_t(dc.draws[at].layer) << 24))
                                    continue;
                                std::memmove(first + 4 * at, first + 4 * at + 4, size_t(last - first) - 4 * at - 4);
                                nmtest::Put32(ic + 0x16, uint32_t(uintptr_t(last - 4)));
                                dc.draws.erase(dc.draws.begin() + ptrdiff_t(at));
                                ++cov22DrawHoles;
                                done = true;
                            }
                    }
                }
                // Coverage round 25 (crafted, no draw; put back after the visit on both sides): one crafted visit
                // in three, a footprint cell of the visited object other than its entrance names a hero that is not
                // on the map (a hacked save's cell: type 34, the hero's id; the hero's record not valid, its location
                // that cell). eraseObj's calculateCellExtra reads getMapObject's 0 for it (GOG 0x505a67..0x505a75),
                // restoreCell does nothing, the cell is recalculated and obscureCell puts the hero on it.
                Undo c25Undo;
                if (crafted && cov25Visits++ % 3 == 0) {
                    const int32_t index = int16_t(cell.drawnObject);
                    h3::map::MapObjects& mo = game.map.map.objects;
                    int32_t off = -1;
                    for (size_t i = 0; i < game.heroes.size() && off < 0; ++i)
                        if (!game.heroes[i].isVisible && game.heroes[i].owner == -1 && int32_t(i) != hero) off = int32_t(i);
                    if (off >= 0 && index >= 0 && size_t(index) < mo.objects.size() &&
                        mo.objects[size_t(index)].templateIndex < mo.templates.size()) {
                        const h3::map::MapObject& ob = mo.objects[size_t(index)];
                        const h3::map::ObjectTemplate& tp = mo.templates[ob.templateIndex];
                        h3::map::MapBody& mb = game.map.map.body;
                        size_t k = mb.cells.size();
                        for (int32_t iy = 0; iy < int8_t(tp.height) && k == mb.cells.size(); ++iy)
                            for (int32_t ix = 0; ix < int8_t(tp.width) && k == mb.cells.size(); ++ix) {
                                const int32_t x = int32_t(ob.x) - ix, y = int32_t(ob.y) - iy;
                                if (x < 0 || y < 0 || x >= mb.size || y >= mb.size) continue;
                                const size_t at = size_t((int64_t(ob.z) * mb.size + y) * mb.size + x);
                                if (at == ci || at >= mb.cells.size()) continue;
                                const h3::map::MapCell& fc = mb.cells[at];
                                if (fc.objectType == h3::adv::object::kHero || fc.objectType == 8 || fc.objectType == 26)
                                    continue;
                                bool drawn = false;
                                for (const h3::map::ObjectDraw& d : fc.draws) drawn |= d.object == uint16_t(index);
                                if (drawn) k = at;
                            }
                        if (k < mb.cells.size()) {
                            h3::map::MapCell& fc = mb.cells[k];
                            HeroState& oh = game.heroes[size_t(off)];
                            const HeroState heroWas = oh;
                            const uint32_t setupWas = fc.setup;
                            const int32_t typeWas = fc.objectType;
                            const uint16_t flagsWas = fc.flags;
                            oh.x = int16_t(k % size_t(mb.size));
                            oh.y = int16_t(k / size_t(mb.size) % size_t(mb.size));
                            oh.z = int16_t(k / (size_t(mb.size) * size_t(mb.size)));
                            nmtest::WriteHero(nmtest::HeroAt(g, off), oh);
                            fc.objectType = h3::adv::object::kHero;
                            fc.setup = uint32_t(off);
                            uint8_t* ic = ImageCells() + k * 0x26;
                            std::memcpy(ic, &fc.setup, 4);
                            std::memcpy(ic + 0x1e, &fc.objectType, 4);
                            ++cov25HiddenHeroes;
                            c25Undo.f = [&game, g, off, heroWas, k, ic, setupWas, typeWas, flagsWas] {
                                HeroState& vh = game.heroes[size_t(off)];
                                h3::map::MapCell& vc = game.map.map.body.cells[k];
                                // The hero obscured the cell (restoreCell's fields), else the cell is as crafted.
                                if (vh.isVisible && vc.objectType == h3::adv::object::kHero && vc.setup == uint32_t(off)) {
                                    vc.objectType = vh.objectTypeUnder;
                                    vc.flags = uint16_t((vc.flags & 0xefff) | (vh.objectBelowFlag & 1) << 12);
                                    vc.setup = vh.objectBelowSetup;
                                } else if (vc.objectType == h3::adv::object::kHero && vc.setup == uint32_t(off)) {
                                    vc.objectType = typeWas;
                                    vc.flags = flagsWas;
                                    vc.setup = setupWas;
                                }
                                std::memcpy(ic, &vc.setup, 4);
                                std::memcpy(ic + 0x0c, &vc.flags, 2);
                                std::memcpy(ic + 0x1e, &vc.objectType, 4);
                                vh = heroWas;
                                nmtest::WriteHero(nmtest::HeroAt(g, off), vh);
                            };
                        }
                    }
                }
                static const int32_t kPastCreatures[] = {151, 155, 200, 255, 1000, -2, -100};
                if (crafted && !vt::g_target && human && (type == h3::adv::object::kArtifact || type == h3::adv::object::kResource) &&
                    !game.map.map.objects.treasures.empty() && c22() % 4 != 0) {
                    std::vector<h3::map::Treasure>& ts = game.map.map.objects.treasures;
                    // A pile that is not customised becomes one over a treasure record of the map (the amount bits
                    // kept; put back after).
                    const uint32_t setupWas = cell.setup;
                    if (!(cell.setup >> 31)) {
                        const uint32_t pick = uint32_t(c22() % ts.size());
                        cell.setup = 0x80000000u | (pick & 0xfffu) << 19 | (cell.setup & 0x7ffffu);
                    }
                    const uint32_t ti = (cell.setup >> 19) & 0xfff;
                    const uint8_t* fm = g + h3mtest::o::kFullMap;
                    const uint32_t base = h3mtest::U32At(fm + 0x30 + 4);
                    if (!(ti < ts.size() && base)) cell.setup = setupWas;
                    // An artifact's cell one time in two a resource pile for the visit (its type and subtype, a
                    // small amount in the data; the maps' customised piles are few): doCustomResource's question
                    // (the treasure's message kept), accepted: the battle (0x4a4855).
                    const int32_t typeWas = cell.objectType;
                    const int16_t subtypeWas = cell.objectSubtype;
                    bool retyped = false;
                    if (ti < ts.size() && base && type == h3::adv::object::kArtifact && c22() % 2 == 0) {
                        cell.objectType = h3::adv::object::kResource;
                        cell.objectSubtype = int16_t(c22() % 7);
                        cell.setup = (cell.setup & 0xfff80000u) | (1 + c22() % 20);
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        std::memcpy(ic + 0x1e, &cell.objectType, 4);
                        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                        retyped = true;
                    }
                    if (ti < ts.size() && base) {
                        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x4c * ti;
                        const h3::map::Treasure was = ts[ti];
                        std::array<uint8_t, 0x4c> imageWas{};
                        std::memcpy(imageWas.data(), e, 0x4c);
                        const uint32_t buf = h3mtest::U32At(e + 4);
                        const char firstChar = buf ? *reinterpret_cast<const char*>(uintptr_t(buf)) : 0;
                        h3::map::Treasure& tr = ts[ti];
                        tr.hasGuards = 1;
                        tr.guards = h3::map::Army{};
                        // One stack one time in two (a single guard past the table: the prompt's "" first guard,
                        // 0x49f3a5).
                        const int stacks = c22() % 2 ? 1 : 2 + int(c22() % 2);
                        for (int k = 0; k < stacks; ++k) {
                            const bool past = type == h3::adv::object::kArtifact && c22() % 3 != 0;
                            tr.guards.types[size_t(k) * 2] =
                                past ? kPastCreatures[c22() % 7] : int32_t(c22() % 118);
                            tr.guards.counts[size_t(k) * 2] = int32_t(1 + c22() % 30);
                        }
                        // A pile keeps its message (the question; accepted, the battle: 0x4a4855), an artifact's
                        // is emptied (the guard list's prompt).
                        const bool keepMessage = retyped || type == h3::adv::object::kResource;
                        if (!keepMessage) {
                            if (buf) *reinterpret_cast<char*>(uintptr_t(buf)) = 0;
                            nmtest::Put32(e + 8, 0);
                            tr.message.clear();
                        }
                        // One pile in two without its guards: doCustomResource's second half (0x4a47d1).
                        std::mt19937 pile(uint32_t(int(ci) * 40503u + uint32_t(round) * 1009u + 47u));
                        if (keepMessage && pile() % 2) tr.hasGuards = 0, ++unguardedPiles;
                        e[0x10] = uint8_t(tr.hasGuards);
                        std::memcpy(e + 0x14, tr.guards.types, 0x1c);
                        std::memcpy(e + 0x30, tr.guards.counts, 0x1c);
                        ++craftedCases;
                        ++cov22Treasures;
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        if (retyped) ++cov22Piles;
                        c22Undo.f = [&game, ti, was, imageWas, e, buf, firstChar, ci, ic, setupWas, retyped, typeWas,
                                     subtypeWas] {
                            if (ti < game.map.map.objects.treasures.size()) game.map.map.objects.treasures[ti] = was;
                            std::memcpy(e, imageWas.data(), 0x4c);
                            if (buf) *reinterpret_cast<char*>(uintptr_t(buf)) = firstChar;
                            // The pile's data and kind (when the visit left the cell's object there).
                            h3::map::MapCell& vc = game.map.map.body.cells[ci];
                            if (vc.setup >> 31 &&
                                (vc.objectType == h3::adv::object::kArtifact || vc.objectType == h3::adv::object::kResource)) {
                                vc.setup = setupWas;
                                std::memcpy(ic, &setupWas, 4);
                                if (retyped) {
                                    vc.objectType = typeWas;
                                    vc.objectSubtype = subtypeWas;
                                    std::memcpy(ic + 0x1e, &typeWas, 4);
                                    std::memcpy(ic + 0x22, &subtypeWas, 2);
                                }
                            }
                        };
                    }
                }
                // uitest18 (crafted, its own stream; put back after the visit on both sides): a computer's hero at
                // an artifact or a spell scroll one time in two meets a customised spell scroll instead - the cell
                // retyped 93 over a treasure record of the map, a random spell, the record guarded by one Pikeman:
                // the AI fights (its value of the event), wins and equips what it got (doCustomSpellScroll's
                // aiEquipArtifacts, GOG 0x4a5bde).
                Undo u18Undo;
                std::mt19937 u18(uint32_t(int(ci) * 40503u + uint32_t(hero) * 7u + uint32_t(round) * 1009u + 18u));
                if (crafted && !vt::g_target && !human &&
                    (type == h3::adv::object::kArtifact || type == h3::adv::object::kSpellScroll) &&
                    !game.map.map.objects.treasures.empty() && u18() % 2) {
                    std::vector<h3::map::Treasure>& ts = game.map.map.objects.treasures;
                    const uint8_t* fm = g + h3mtest::o::kFullMap;
                    const uint32_t base = h3mtest::U32At(fm + 0x30 + 4);
                    const uint32_t ti = (cell.setup >> 31) ? (cell.setup >> 19) & 0xfff : uint32_t(u18() % ts.size());
                    if (base && ti < ts.size()) {
                        const uint32_t setupWas = cell.setup;
                        const int32_t typeWas = cell.objectType;
                        const int16_t subtypeWas = cell.objectSubtype;
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        cell.objectType = h3::adv::object::kSpellScroll;
                        cell.objectSubtype = 0;
                        cell.setup = 0x80000000u | ti << 19 | (setupWas & 0x7ff00u) | uint32_t(u18() % 70);
                        std::memcpy(ic, &cell.setup, 4);
                        std::memcpy(ic + 0x1e, &cell.objectType, 4);
                        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(base)) + 0x4c * ti;
                        const h3::map::Treasure was = ts[ti];
                        std::array<uint8_t, 0x4c> imageWas{};
                        std::memcpy(imageWas.data(), e, 0x4c);
                        h3::map::Treasure& tr = ts[ti];
                        tr.hasGuards = 1;
                        tr.guards = h3::map::Army{};
                        tr.guards.types[0] = 0;  // one Pikeman
                        tr.guards.counts[0] = 1;
                        e[0x10] = 1;
                        std::memcpy(e + 0x14, tr.guards.types, 0x1c);
                        std::memcpy(e + 0x30, tr.guards.counts, 0x1c);
                        ++u18Scrolls;
                        u18Undo.f = [&game, ti, was, imageWas, e, ci, ic, setupWas, typeWas, subtypeWas] {
                            if (ti < game.map.map.objects.treasures.size()) game.map.map.objects.treasures[ti] = was;
                            std::memcpy(e, imageWas.data(), 0x4c);
                            h3::map::MapCell& vc = game.map.map.body.cells[ci];
                            if (vc.objectType == h3::adv::object::kSpellScroll && vc.setup >> 31) {
                                vc.setup = setupWas;
                                vc.objectType = typeWas;
                                vc.objectSubtype = subtypeWas;
                                std::memcpy(ic, &setupWas, 4);
                                std::memcpy(ic + 0x1e, &typeWas, 4);
                                std::memcpy(ic + 0x22, &subtypeWas, 2);
                            }
                        };
                    }
                }
                // - a wandering monster met by a human one time in two of a type past the table whose row lies in
                //   the exe's constant data with town -1 (game::CreatureRowAt; no kin for getLikeModifier): its AI
                //   value, gold cost (below 3000) and the "" names of the flee / join / sell-out offers (GOG 0x4a6e2c,
                //   0x4a7046, 0x4a72f7 for one of them, 0x4a7365); put back after unless the visit erased it. A
                //   computer hero one time in three (ADV-F33: aiBribeMonsters' army AI value from the row).
                if (crafted && type == h3::adv::object::kMonster && (human || c22() % 3 == 0) && c22() % 2) {
                    static std::vector<int32_t> rowTypes;
                    if (rowTypes.empty())
                        for (int32_t t = -32768; t < 32768 && rowTypes.size() < 16; ++t) {
                            if (t >= 0 && t <= 150) continue;
                            // Town -1, an AI value, and a gold cost below 3000 (the sell-out offered).
                            const std::optional<int32_t> town = h3::game::CreatureRowI32(s.tables, t, 0);
                            const std::optional<int32_t> gold = h3::game::CreatureRowI32(s.tables, t, 0x38);
                            if (town && *town == -1 && h3::game::CreatureRowI32(s.tables, t, 0x40) && gold && *gold < 3000)
                                rowTypes.push_back(t);
                        }
                    if (!rowTypes.empty()) {
                        const int16_t was = cell.objectSubtype;
                        cell.objectSubtype = int16_t(rowTypes[c22() % rowTypes.size()]);
                        if (c22() % 3 == 0) cell.setup = (cell.setup & ~0xfffu) | 1u;  // one of them: the singular offer
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                        ++craftedCases;
                        ++cov22Monsters;
                        c22Undo.f = [&game, ci, was, ic] {
                            h3::map::MapCell& vc = game.map.map.body.cells[ci];
                            if (vc.objectType != h3::adv::object::kMonster) return;
                            vc.objectSubtype = was;
                            std::memcpy(ic + 0x22, &was, 2);
                        };
                    }
                }
                if (crafted && human && type == h3::adv::object::kRefugeeCamp) {
                    const int8_t owner = int8_t(h.owner);
                    if (owner >= 0 && owner < 8) {
                        // The visitor's player made a human for the visit (the accepted recruit is then the
                        // recorded window, not aiRecruitRefugees).
                        const uint8_t humanWas = game.players[size_t(owner)].human;
                        const uint8_t imageHumanWas = nmtest::PlayerAt(g, owner)[0xe2];
                        game.players[size_t(owner)].human = 1;
                        nmtest::PlayerAt(g, owner)[0xe2] = 1;
                        const int16_t was = cell.objectSubtype;
                        cell.objectSubtype = int16_t(kPastCreatures[c22() % 7]);
                        if (cell.setup == 0) cell.setup = 1 + c22() % 40;
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                        ++craftedCases;
                        ++cov22Camps;
                        c22Undo.f = [&game, g, ci, was, ic, owner, humanWas, imageHumanWas] {
                            game.map.map.body.cells[ci].objectSubtype = was;
                            std::memcpy(ic + 0x22, &was, 2);
                            game.players[size_t(owner)].human = humanWas;
                            nmtest::PlayerAt(g, owner)[0xe2] = imageHumanWas;
                        };
                    }
                }
                if (crafted && type == h3::adv::object::kTown && cell.setup < game.towns.size() && r() % 2) {
                    // An enemy town with a garrison hero (doCombat's heroLoses of the garrison's hero): a hero of
                    // the town's owner goes off the map into the garrison on both sides, as Round::Randomize does.
                    TownState& t = game.towns[cell.setup];
                    const int32_t q = int8_t(t.owner);
                    if (q >= 0 && q < 8 && q != rd.p && t.garrisonHero < 0) {
                        const PlayerState& qs = game.players[size_t(q)];
                        std::vector<int32_t> free;
                        for (int k = 0; k < qs.heroCount && k < 8; ++k) {
                            const int32_t hid = qs.heroes[size_t(k)];
                            if (hid < 0 || hid == hero || size_t(hid) >= game.heroes.size()) continue;
                            bool used = false;
                            for (const TownState& o : game.towns) used |= o.garrisonHero == hid || o.visitingHero == hid;
                            if (!used && game.heroes[size_t(hid)].isVisible) free.push_back(hid);
                        }
                        if (!free.empty()) {
                            const int32_t hid = free[r() % free.size()];
                            HeroState& gh = game.heroes[size_t(hid)];
                            constexpr ref::Addr kRestoreCell = {0x4d7950, 0};
                            ref::CallThis<void>(kRestoreCell, static_cast<void*>(nmtest::HeroAt(g, hid)));
                            gh.isVisible = 0;
                            MapBody& b = game.map.map.body;
                            const int32_t mx = int32_t(int16_t(uint16_t(gh.mixedPosition << 6))) >> 6;
                            const int32_t my = int32_t(int16_t(uint16_t((gh.mixedPosition >> 16) << 6))) >> 6;
                            const int32_t mz = int32_t(int16_t(uint16_t((gh.mixedPosition >> 16) << 2))) >> 12;
                            const int64_t hi = (int64_t(mz) * b.size + my) * b.size + mx;
                            if (hi >= 0 && hi < int64_t(b.cells.size())) {
                                MapCell& hc = b.cells[size_t(hi)];
                                hc.objectType = gh.objectTypeUnder;
                                hc.flags = uint16_t((hc.flags & 0xefff) | (gh.objectBelowFlag & 1) << 12);
                                hc.setup = gh.objectBelowSetup;
                            }
                            t.garrisonHero = hid;
                            gh.x = t.x;
                            gh.y = t.y;
                            gh.z = t.z;
                            gh.secSkill[19] = int8_t(r() % 4);
                            // Coverage round 21: one garrison hero in three without creatures (a hacked save's
                            // empty army): the town has no army, so townEvent takes it without a fight - its
                            // inlined heroLoses of the garrison hero (checkForDefeatedHeroLoss, checkEndGame:
                            // GOG 0x4ab182 when the "lose a hero" condition below names it).
                            if (t.visitingHero < 0 && r() % 3 == 0) {
                                for (int k = 0; k < 7; ++k) {
                                    gh.armyTypes[size_t(k)] = -1;
                                    gh.armyCounts[size_t(k)] = 0;
                                }
                                ++emptyGarrisons;
                            }
                            nmtest::WriteHero(nmtest::HeroAt(g, hid), gh);
                            nmtest::WriteTown(g, cell.setup, t);
                            ++craftedCases;
                            ++enemyGarrisons;
                        }
                    }
                }
                if (crafted && type == h3::adv::object::kShipyard && r() % 2) {
                    // A shipyard without a boat position (x 0xff) and no current hero (advevent 189), or its boat
                    // cell made a trigger of another object (the blocked message's type tests, getBoatsBuilt).
                    ++craftedCases;
                    const int32_t size = game.map.map.body.size;
                    if (r() % 2) {
                        cell.setup = (cell.setup & ~0xff00u) | 0xff00u;
                        if (r() % 2) {
                            PlayerState& cp = game.players[size_t(rd.p)];
                            const int32_t was = cp.currentHero;
                            cp.currentHero = -1;
                            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, 0xffffffffu);
                            undo.f = [&game, g, p = rd.p, was] {
                                game.players[size_t(p)].currentHero = was;
                                nmtest::Put32(nmtest::PlayerAt(g, p) + 4, uint32_t(was));
                            };
                        }
                    } else {
                        const int32_t bx = int32_t((cell.setup >> 8) & 0xff), by = int32_t((cell.setup >> 16) & 0xff);
                        const int32_t bz = int32_t(ci / (size_t(size) * size_t(size)));
                        const size_t bi = size_t((int64_t(bz) * size + by) * size + bx);
                        if (bx != 0xff && bx < size && by < size && bi != ci) {
                            MapCell& bc = game.map.map.body.cells[bi];
                            if (!(bc.flags & 0x1000) && bc.objectType == 0) {
                                bc.flags = uint16_t(bc.flags | 0x1000);
                                bc.objectType = 0x65;  // a chest: neither a boat nor a hero
                                uint8_t* ic = ImageCells() + bi * 0x26;
                                std::memcpy(ic + 0x0c, &bc.flags, 2);
                                std::memcpy(ic + 0x1e, &bc.objectType, 4);
                            }
                        }
                    }
                    std::memcpy(ImageCells() + ci * 0x26, &cell.setup, 4);
                }
                if (crafted && (type == h3::adv::object::kMonolithEntrance ||
                                type == h3::adv::object::kMonolithTwoWay) && r() % 2) {
                    // A monolith of a colour without exits (branch coverage round 14): game::getRandomLith GOG
                    // 0x4cdb80 over a pool the image never allocated (its size() arm for a NULL vector; a map with
                    // a one-way entrance whose colour has no exit). Only colours empty on our side whose image
                    // vector is still NULL (the game object keeps a cleared pool's buffer from earlier maps).
                    const bool two = type == h3::adv::object::kMonolithTwoWay;
                    std::vector<int16_t> colours;
                    for (int16_t k = 0; k < 8; ++k) {
                        const std::vector<uint32_t>& pool =
                            two ? game.lists.monolithsTwoWay[size_t(k)] : game.lists.monolithsOneWay[size_t(k)];
                        const uint8_t* iv = g + (two ? 0x4e67c : 0x4e6fc) + 0x10 * k;
                        if (pool.empty() && h3mtest::U32At(iv + 4) == 0) colours.push_back(k);
                    }
                    if (!colours.empty()) {
                        const int16_t was = cell.objectSubtype;
                        cell.objectSubtype = colours[r() % colours.size()];
                        uint8_t* ic = ImageCells() + ci * 0x26;
                        std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                        undo.f = [&cell, ic, was] {
                            cell.objectSubtype = was;
                            std::memcpy(ic + 0x22, &was, 2);
                        };
                        ++craftedCases;
                        ++emptyLiths;
                    }
                }
                if (mapEvent && r() % 2) cell.setup ^= 0x80000u;  // the one-time event's bit
                std::memcpy(ImageCells() + ci * 0x26, &cell.setup, 4);
                if ((type == h3::adv::object::kDwelling || type == h3::adv::object::kDwellingMulti) && r() % 2) {
                    const int32_t size = game.map.map.body.size;
                    const int32_t cx = int32_t(ci % size_t(size)), cy = int32_t(ci / size_t(size) % size_t(size)),
                                  cz = int32_t(ci / (size_t(size) * size_t(size)));
                    std::vector<h3::map::Dwelling>& dws = game.map.map.objects.dwellings;
                    for (size_t di = 0; di < dws.size(); ++di)
                        if (dws[di].x == cx && dws[di].y == cy && dws[di].z == cz) {
                            uint8_t* first = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + 0x4e398 + 4)));
                            RandomDwellingData(dws[di], first + 0x5c * di, rd.p, rd.local, r, crafted);
                            ++dwellingsDrawn;
                            break;
                        }
                }
                if ((mapEvent || type == h3::adv::object::kPandorasBox) && r() % 4 != 0) {
                    std::vector<h3::map::BlackBox>& boxes = game.map.map.objects.blackBoxes;
                    const uint32_t index = cell.setup & 0x3ff;
                    const uint8_t* fm = g + h3mtest::o::kFullMap;
                    if (index < boxes.size()) {
                        uint8_t* be = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(fm + 0x54))) + 0xe4 * index;
                        RandomBlackBox(boxes[index], be, r);
                        ++boxesDrawn;
                        // Coverage round 22 (above): creatures past the table in a human's box.
                        if (crafted && human && !c22Undo.f && c22() % 2) {
                            h3::map::BlackBox& b = boxes[index];
                            const h3::map::Army boxWas = b.creatures;
                            std::array<int32_t, 7> armyTypes{}, armyCounts{};
                            std::memcpy(armyTypes.data(), h.armyTypes, sizeof h.armyTypes);
                            std::memcpy(armyCounts.data(), h.armyCounts, sizeof h.armyCounts);
                            const int n = 1 + int(c22() % 2);
                            for (int k = 0; k < n; ++k) {
                                const size_t slot = c22() % 7;
                                b.creatures.types[slot] = kPastCreatures[c22() % 7];
                                b.creatures.counts[slot] = c22() % 2 ? 1 : int32_t(2 + c22() % 50);
                            }
                            std::memcpy(be + 0xac, b.creatures.types, 0x1c);
                            std::memcpy(be + 0xc8, b.creatures.counts, 0x1c);
                            ++craftedCases;
                            ++cov22Boxes;
                            c22Undo.f = [&game, g, index, boxWas, be, hero, armyTypes, armyCounts] {
                                if (index < game.map.map.objects.blackBoxes.size())
                                    game.map.map.objects.blackBoxes[index].creatures = boxWas;
                                std::memcpy(be + 0xac, boxWas.types, 0x1c);
                                std::memcpy(be + 0xc8, boxWas.counts, 0x1c);
                                HeroState& vh = game.heroes[size_t(hero)];
                                std::memcpy(vh.armyTypes, armyTypes.data(), sizeof vh.armyTypes);
                                std::memcpy(vh.armyCounts, armyCounts.data(), sizeof vh.armyCounts);
                                nmtest::WriteHero(nmtest::HeroAt(g, hero), vh);
                            };
                        }
                    }
                }
                // oor-close-advmap: the forced visit's object crafted on both sides, put back after the visit.
                Undo oorUndo;
                struct OorFlags {
                    ~OorFlags() { g_acceptAll = g_forceWin = false; }
                } oorFlags;
                if (oorVisit) {
                    g_acceptAll = g_forceWin = true;
                    OorCloseVisit(game, g, cell, ci, type, h, oorUndo.f, oorCounts);
                    nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                }
                if (std::getenv("H3_VISIT_TRACE")) std::fprintf(stderr, "[visit] next type %d cell %zu\n", type, ci);
                {  // the players that visited a seer hut (NewfullMap +0x60, 0x13 each) or a quest guard (+0x70, 5 each)
                    h3::map::MapObjects& mo = game.map.map.objects;
                    const uint8_t* fm = g + h3mtest::o::kFullMap;
                    if (type == h3::adv::object::kSeerHut && cell.setup < mo.seerHuts.size()) {
                        mo.seerHuts[cell.setup].visited = r() % 2 ? 0 : uint8_t(r());
                        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(fm + 0x64))) + 0x13 * cell.setup;
                        e[4] = mo.seerHuts[cell.setup].visited;
                        if (crafted || r() % 2) RandomSeerReward(mo.seerHuts[cell.setup], e, r);
                        if (crafted && r() % 2 == 0) {
                            // giveReward's rarer arms: mana that passes 999, a known skill raised, creatures
                            // for a full army (the visitor rewritten on both sides).
                            h3::map::SeerHut& hut = mo.seerHuts[cell.setup];
                            switch (r() % 3) {
                            case 0:
                                hut.rewardType = 2;
                                hut.reward = int32_t(10 + r() % 990);
                                h.spellPoints = int16_t(900 + r() % 100);
                                break;
                            case 1:
                                hut.rewardType = 7;
                                hut.reward = 4;  // Diplomacy
                                hut.reward2 = int32_t(2 + r() % 2);
                                h.secSkill[4] = 1;
                                break;
                            default:
                                hut.rewardType = 10;
                                hut.reward = SomeCreature(av.stats, r);
                                hut.reward2 = int32_t(1 + r() % 50);
                                for (int k = 0; k < 7; ++k) {
                                    if (h.armyTypes[k] != -1 && h.armyTypes[k] != hut.reward) continue;
                                    do h.armyTypes[k] = SomeCreature(av.stats, r);
                                    while (h.armyTypes[k] == hut.reward);
                                    h.armyCounts[k] = int32_t(1 + r() % 20);
                                }
                                break;
                            }
                            std::memcpy(e + 5, &hut.rewardType, 4);
                            std::memcpy(e + 9, &hut.reward, 4);
                            std::memcpy(e + 0xd, &hut.reward2, 4);
                            nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                            ++craftedCases;
                        }
                        const int32_t qi = mo.seerHuts[cell.setup].quest;
                        if (qi >= 0 && size_t(qi) < mo.quests.size() && h3mtest::U32At(e)) {
                            uint8_t* qe = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(e)));
                            if (g_questMode) {
                                if (r() % 3 == 0) SatisfiableQuest(mo.quests[size_t(qi)], qe, h, r);
                                CraftQuestTexts(mo.quests[size_t(qi)], qe, r);
                            } else if (crafted || r() % 3 != 0) {
                                SatisfiableQuest(mo.quests[size_t(qi)], qe, h, r);
                                // One artifact quest in three of the crafted visits: a spell scroll (cov21).
                                if (crafted && mo.quests[size_t(qi)].type == 5 && (++scrollTick % 3) == 0 &&
                                    ScrollQuest(mo.quests[size_t(qi)], qe, h, nmtest::HeroAt(g, hero)))
                                    ++scrollQuests;
                            } else {
                                DeadlineExperienceQuest(mo.quests[size_t(qi)], qe);
                            }
                        }
                    }
                    if (type == h3::adv::object::kQuestGuard && cell.setup < mo.questGuards.size()) {
                        mo.questGuards[cell.setup].visited = r() % 2 ? 0 : uint8_t(r());
                        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(fm + 0x74))) + 5 * cell.setup;
                        e[4] = mo.questGuards[cell.setup].visited;
                        const int32_t qi = mo.questGuards[cell.setup].quest;
                        if (qi >= 0 && size_t(qi) < mo.quests.size() && h3mtest::U32At(e)) {
                            uint8_t* qe = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(e)));
                            if (g_questMode) {
                                if (r() % 3 == 0) SatisfiableQuest(mo.quests[size_t(qi)], qe, h, r);
                                CraftQuestTexts(mo.quests[size_t(qi)], qe, r);
                            } else if (r() % 3 != 0) {
                                SatisfiableQuest(mo.quests[size_t(qi)], qe, h, r);
                            } else {
                                DeadlineExperienceQuest(mo.quests[size_t(qi)], qe);
                            }
                            // ADV-F28 (a stream of its own): one guard in three with its quest expired (deadline 0,
                            // the turn is at least 1) and the quest's seer-hut byte (+0x04) set, 1 or 0xff, as a
                            // hacked save or map may hold it (type_quest::load keeps it non-zero): a human visitor
                            // gets the seer column's expired text, not the guard's (TQuestGuard::doEvent 0x572be1,
                            // getTextColumn's g_questTextA). One of those in two with textVariant (+0x38) outside
                            // 0..2: getTextColumn reads the next column array unchecked (seer -3..-1 = guard 0..2).
                            static test::Stream f28Stream(0x572be1u);
                            if (f28Stream() % 3 == 0) {
                                h3::map::Quest& fq = mo.quests[size_t(qi)];
                                fq.seerHut = f28Stream() % 2 ? 1 : 0xff;
                                qe[4] = fq.seerHut;
                                fq.deadline = 0;
                                std::memcpy(qe + 0x3c, &fq.deadline, 4);
                                if (f28Stream() % 2) {
                                    static const int32_t kVariants[] = {-3, -2, -1, 0, 1, 2};
                                    fq.textVariant = kVariants[f28Stream() % std::size(kVariants)];
                                    std::memcpy(qe + 0x38, &fq.textVariant, 4);
                                }
                                ++g_f28Guards;
                            }
                        }
                    }
                }
                // The quests' text columns emptied one quest visit in four (Diff_ObjectVisits_Quests; branch coverage
                // round 18): every SeerHut.txt cell of the seer and guard columns (0x69f148 / 0x69e788 ENG, three
                // variants of 52 VC6 strings) a never-assigned string (null buffer) in the image and "" in ours, put
                // back after the visit: the dialogs' "" arms of a null c_str (the 14 net/debug quest rows).
                h3::game::SeerHutTexts blankTexts;
                h3::map::QuestTexts blankQuestTexts;
                Undo textUndo;  // after the copies it points ours to
                if (g_questMode && (type == h3::adv::object::kSeerHut || type == h3::adv::object::kQuestGuard) &&
                    run.ctx.questTexts && run.ctx.questTexts->seerHut && r() % 4 == 0) {
                    static constexpr ref::Addr kColumns[2] = {{0x69f148, 0}, {0x69e788, 0}};
                    std::vector<uint8_t> saved;
                    for (const ref::Addr at : kColumns) {
                        uint8_t* c = h3mtest::At<uint8_t>(at);
                        saved.insert(saved.end(), c, c + 3 * 0x340);
                        for (uint32_t k = 0; k < 3 * 52; ++k) std::memset(c + 16 * k + 4, 0, 12);
                    }
                    blankTexts.names = run.ctx.questTexts->seerHut->names;
                    blankQuestTexts = *run.ctx.questTexts;
                    blankQuestTexts.seerHut = &blankTexts;
                    const h3::map::QuestTexts* was = run.ctx.questTexts;
                    run.ctx.questTexts = &blankQuestTexts;
                    ++emptyQuestTexts;
                    textUndo.f = [&run, was, saved] {
                        run.ctx.questTexts = was;
                        size_t o = 0;
                        for (const ref::Addr at : kColumns) {
                            std::memcpy(h3mtest::At<uint8_t>(at), saved.data() + o, 3 * 0x340);
                            o += 3 * 0x340;
                        }
                    };
                }
                // A "lose a hero" condition one fight in four (crafted; branch coverage round 18): the visitor, the
                // hero visited or a town's garrison / visiting hero is the condition's hero, on both sides (mapInfo
                // +0x7c, at game +0x1f86c), put back after the visit: the heroLoses inlined into doCombat's human
                // branch (checkForDefeatedHeroLoss, the loser's owner, checkEndGame) and heroLoses' own arm. A loss of
                // the local player's team ends the game (undone as a refusal on our side).
                Undo lossUndo;
                bool emptyGarrisonHere = false;  // cov21: the town's garrison hero has no creatures
                if (crafted && type == h3::adv::object::kTown && cell.setup < game.towns.size()) {
                    const int32_t gh = game.towns[cell.setup].garrisonHero;
                    if (gh >= 0 && size_t(gh) < game.heroes.size()) {
                        emptyGarrisonHere = true;
                        for (int k = 0; k < 7; ++k) emptyGarrisonHere &= game.heroes[size_t(gh)].armyTypes[k] == -1;
                    }
                }
                if (crafted && std::find(fights.begin(), fights.end(), type) != fights.end() &&
                    (emptyGarrisonHere || r() % 4 == 0)) {
                    int32_t target = hero;
                    if (type == h3::adv::object::kHero && cell.setup < game.heroes.size() && r() % 4 != 0) {
                        target = int32_t(cell.setup);
                    } else if (type == h3::adv::object::kTown && cell.setup < game.towns.size() &&
                               (emptyGarrisonHere || r() % 4 != 0)) {
                        const TownState& t = game.towns[cell.setup];
                        if (t.garrisonHero >= 0) target = t.garrisonHero;
                        else if (t.visitingHero >= 0) target = t.visitingHero;
                    }
                    static constexpr uint32_t kLoss = 0x7c, kLossSize = 0x24;
                    std::array<uint8_t, 0x24> ourWas{}, imageWas{};
                    for (uint32_t k = 0; k < kLossSize; ++k) ourWas[k] = game.map.header.U8(kLoss + k);
                    std::memcpy(imageWas.data(), g + 0x1f86c + kLoss, kLossSize);
                    game.map.header.SetU8(kLoss, uint8_t(h3::game::kLossHero));
                    game.map.header.SetI32(0x98, target);
                    // A town's fight one time in two: "lose the town" at its cell instead (townEvent's
                    // checkForDefeatedTownLoss after the capture).
                    if (type == h3::adv::object::kTown && cell.setup < game.towns.size() && !emptyGarrisonHere &&
                        r() % 2) {
                        const TownState& t = game.towns[cell.setup];
                        game.map.header.SetU8(kLoss, uint8_t(h3::game::kLossTown));
                        game.map.header.SetI32(0x80, t.x);
                        game.map.header.SetI32(0x84, t.y);
                        game.map.header.SetI32(0x88, t.z & 0xf);
                    }
                    game.map.header.SetU8(0x9e, 0);
                    for (uint32_t k = 0; k < kLossSize; ++k) g[0x1f86c + kLoss + k] = game.map.header.U8(kLoss + k);
                    ++lossHeroes;
                    lossUndo.f = [&game, g, ourWas, imageWas] {
                        for (uint32_t k = 0; k < 0x24u; ++k) game.map.header.SetU8(0x7c + k, ourWas[k]);
                        std::memcpy(g + 0x1f86c + 0x7c, imageWas.data(), 0x24);
                    };
                }
                // A victory condition the visit meets, one visit in four (crafted, not the network mode; branch
                // coverage round 18): "defeat the monster" at the monster's cell, "accumulate resources" (one kind, a
                // small amount) at an event or a Pandora's box, "accumulate creatures" (one) elsewhere; it applies to
                // the computers too. g_thisNetGotAdventureControl is 0 for the visit on both sides (checkEndGame then
                // returns at once: the game is not ended, the met condition's flags are compared). Put back after.
                Undo victoryUndo;
                if (crafted && !net && r() % 4 == 0) {
                    static constexpr uint32_t kV = 0x30, kVSize = 0x4c;  // mapInfo +0x30..+0x7b
                    std::array<uint8_t, 0x4c> ourWas{}, imageWas{};
                    h3::map::MapHeader& hd = game.map.header;
                    for (uint32_t k = 0; k < kVSize; ++k) ourWas[k] = hd.U8(kV + k);
                    std::memcpy(imageWas.data(), g + 0x1f86c + kV, kVSize);
                    const int32_t size = game.map.map.body.size;
                    const int32_t cx = int32_t(ci % size_t(size)), cy = int32_t(ci / size_t(size) % size_t(size)),
                                  cz = int32_t(ci / (size_t(size) * size_t(size)));
                    if (type == h3::adv::object::kMonster) {
                        hd.SetU8(kV, uint8_t(h3::game::kVictoryDefeatMonster));
                        hd.SetI32(0x68, cx);
                        hd.SetI32(0x6c, cy);
                        hd.SetI32(0x70, cz);
                    } else if (type == h3::adv::object::kArtifact) {  // "acquire the artifact" of the cell's
                        hd.SetU8(kV, uint8_t(h3::game::kVictoryArtifact));
                        hd.SetI32(0x34, int32_t(int16_t(cell.objectSubtype)));
                    } else if ((type == 26 || type == 6) && r() % 2) {
                        hd.SetU8(kV, uint8_t(h3::game::kVictoryResources));
                        hd.SetI32(0x40, int32_t(r() % 7));
                        hd.SetI32(0x44, int32_t(r() % 3 ? r() % 20 : r() % 100000));
                    } else if (type == 26 || type == 6) {  // a creature of the visitor's army, one of it
                        hd.SetU8(kV, uint8_t(h3::game::kVictoryCreatures));
                        hd.SetI32(0x38, h.armyTypes[0] >= 0 ? h.armyTypes[0] : SomeCreature(av.stats, r));
                        hd.SetI32(0x3c, 1);
                    } else {
                        hd.SetU8(kV, uint8_t(h3::game::kVictoryCreatures));
                        hd.SetI32(0x38, SomeCreature(av.stats, r));
                        hd.SetI32(0x3c, int32_t(1 + r() % 5));
                    }
                    hd.SetU8(0x31, uint8_t(r() % 2));  // the normal victory allowed too
                    hd.SetU8(0x32, 1);                 // applies to the computers
                    hd.SetU8(0x78, 0);
                    hd.SetU8(0x79, 0xff);
                    for (uint32_t k = 0; k < kVSize; ++k) g[0x1f86c + kV + k] = hd.U8(kV + k);
                    // The AI's artifact values read the condition too (aiGetValueOfArtifact's victory bonus).
                    const int8_t avTypeWas = av.w.victoryType;
                    const int32_t avArtifactWas = av.w.victoryArtifact;
                    av.w.victoryType = int8_t(hd.U8(kV));
                    av.w.victoryArtifact = hd.I32(0x34);
                    const int32_t controlWas = *At<int32_t>(nmtest::nm::kNetwork1);
                    *At<int32_t>(nmtest::nm::kNetwork1) = 0;
                    const bool vcWas = vc.adventureControl;
                    vc.adventureControl = false;
                    ++victories;
                    victoryUndo.f = [&game, &vc, &av, g, ourWas, imageWas, controlWas, vcWas, avTypeWas, avArtifactWas] {
                        av.w.victoryType = avTypeWas;
                        av.w.victoryArtifact = avArtifactWas;
                        for (uint32_t k = 0; k < 0x4cu; ++k) game.map.header.SetU8(0x30 + k, ourWas[k]);
                        std::memcpy(g + 0x1f86c + 0x30, imageWas.data(), 0x4c);
                        *At<int32_t>(nmtest::nm::kNetwork1) = controlWas;
                        vc.adventureControl = vcWas;
                    };
                }
                // cov21: a human's tavern visit one time in three with the visitor's x and y those of the tavern's
                // point (a hacked save's hero record; the map keeps the hero where it was): dispatchEvent compares
                // the levels next (GOG 0x4aa158): the same level skips the tavern, another opens it. Both sides, put
                // back after the visit.
                Undo tavernUndo;
                if (crafted && human && type == h3::adv::object::kTavern && r() % 3 == 0) {
                    const int32_t size = game.map.map.body.size;
                    const int16_t wasX = h.x, wasY = h.y, wasZ = h.z;
                    h.x = int16_t(ci % size_t(size));
                    h.y = int16_t(ci / size_t(size) % size_t(size));
                    if (r() % 2) h.z = int16_t(ci / (size_t(size) * size_t(size)));
                    nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                    ++tavernPoints;
                    tavernUndo.f = [&game, g, hero, wasX, wasY, wasZ] {
                        HeroState& vh = game.heroes[size_t(hero)];
                        vh.x = wasX, vh.y = wasY, vh.z = wasZ;
                        uint8_t* he = nmtest::HeroAt(g, hero);
                        std::memcpy(he, &wasX, 2), std::memcpy(he + 2, &wasY, 2), std::memcpy(he + 4, &wasZ, 2);
                    };
                }
                RandomVisits(game.visits, r);
                WriteVisits(g, game.visits);
                game.date.day = uint16_t(1 + r() % 7);
                std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                // The valuations' copy of the date too (aiGetValueOfSeerHut's quest expiry reads the game's).
                w.es.w.day = game.date.day;
                w.es.w.date = {game.date.day, game.date.week, game.date.month};
                w.es.ai.date = w.es.w.date;
                // q7-adv-gen: the target's case, then the hero, the cell, the date and the visit flags to the image.
                Undo vtQuiet;  // ADV-G15: a target's quietEndGame, undone after its undo
                Undo vtDraw;   // RNG-G5: a target's completeDraw
                Undo vtUndo;
                if (vt::g_target && vt::g_target->craft) {
                    // By the target's seed, not its address: the Target of the test before (on the same stack
                    // spot) must not lend this one its base (rule B: the cases do not depend on the test order).
                    static test::Stream vtStream;
                    if (vtStream.Base() != vt::g_target->seed) vtStream.seed(vt::g_target->seed);
                    vt::Case vtc{game, g, cell, ImageCells() + ci * 0x26, ci, hero, h, human, rd.p, rd.local, vtStream, *rd.oc.tables};
                    vt::g_compareRecords = false;
                    // checkEndGame returns at once on both sides (g_thisNetGotAdventureControl 0, as the crafted
                    // victories above) and the AI's valuations take the header's victory condition; put back after.
                    vtc.quietEndGame = [&vtQuiet, &vc, &av, &game] {
                        if (vtQuiet.f) return;
                        const int8_t avTypeWas = av.w.victoryType;
                        const int32_t avArtifactWas = av.w.victoryArtifact;
                        av.w.victoryType = int8_t(game.map.header.U8(0x30));
                        av.w.victoryArtifact = game.map.header.I32(0x34);
                        const int32_t controlWas = *At<int32_t>(nmtest::nm::kNetwork1);
                        *At<int32_t>(nmtest::nm::kNetwork1) = 0;
                        const bool vcWas = vc.adventureControl;
                        vc.adventureControl = false;
                        vtQuiet.f = [&vc, &av, controlWas, vcWas, avTypeWas, avArtifactWas] {
                            av.w.victoryType = avTypeWas;
                            av.w.victoryArtifact = avArtifactWas;
                            *At<int32_t>(nmtest::nm::kNetwork1) = controlWas;
                            vc.adventureControl = vcWas;
                        };
                    };
                    vtc.completeDraw = [&vtDraw, &oh](bool on) {
                        if (!vtDraw.f) {
                            const int32_t was = oh.adv.completeDrawEnabled;
                            vtDraw.f = [&oh, was] {
                                oh.adv.completeDrawEnabled = was;
                                *At<int32_t>(kCompleteDrawOn) = was;
                            };
                        }
                        oh.adv.completeDrawEnabled = int32_t(on);
                        *At<int32_t>(kCompleteDrawOn) = int32_t(on);
                    };
                    vt::g_target->craft(vtc);
                    vtUndo.f = std::move(vtc.undo);
                    if (vtc.skip) continue;
                    if (vt::g_target->acceptAll) g_acceptAll = g_forceWin = true;  // reset by oorFlags after the visit
                    ++vt::g_target->cases;
                    if (std::getenv("H3_VISIT_TRACE"))
                        std::fprintf(stderr, "[target] type %d subtype %d setup %08x hero %d owner %d\n", cell.objectType,
                                     cell.objectSubtype, cell.setup, hero, int(h.owner));
                    nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
                    uint8_t* ic = ImageCells() + ci * 0x26;
                    std::memcpy(ic, &cell.setup, 4);
                    std::memcpy(ic + 0x0c, &cell.flags, 2);
                    std::memcpy(ic + 0x1e, &cell.objectType, 4);
                    std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    w.es.w.day = game.date.day;
                    w.es.w.date = {game.date.day, game.date.week, game.date.month};
                    w.es.ai.date = w.es.w.date;
                    WriteVisits(g, game.visits);
                }
                const int32_t size = game.map.map.body.size;
                const uint32_t point = h3::adv::MakePoint(int32_t(ci % size_t(size)), int32_t(ci / size_t(size) % size_t(size)),
                                                          int32_t(ci / (size_t(size) * size_t(size))));
                // Ours.
                Script ours;
                StartOurSamples();
                const uint32_t seed = uint32_t(r());
                if (combat_stand::TheSecondStream().seed) combat_stand::TheSecondStream().seed(seed);
                ours.rng.seed(seed);
                h3::adv::VisitWorld vw;
                vw.game = &game;
                vw.context = &oh.hc;
                vw.own = &rd.oc;
                // ADV-F06: the player records' bytes the model does not hold (h3_game: GameState::rest), as the image
                // has them before the visit; compared after it.
                std::array<std::array<uint8_t, 0x168>, 8> records{};
                for (int q = 0; q < 8; ++q) std::memcpy(records[size_t(q)].data(), nmtest::PlayerAt(g, q), 0x168);
                vw.playerRecord = [&records](int32_t q) { return records[size_t(q)].data(); };
                // ADV-F10: the same records as the game object's player bytes (map::GameMemory): read with the model's
                // fields over them, written back into both.
                const h3::map::ScopedPlayerRecordSource recordSource([&records, &game](int q, h3::map::PlayerRecordBytes& out) {
                    if (q < 0 || q >= 8) return false;
                    out = records[size_t(q)];
                    h3::play::PutPlayerRecord(game.players[size_t(q)], game.playerTowns[size_t(q)], game.visits.players[size_t(q)], out);
                    return true;
                });
                const h3::map::ScopedPlayerRecordSink recordSink([&records, &game](int q, const h3::map::PlayerRecordBytes& in) {
                    if (q < 0 || q >= 8) return false;
                    records[size_t(q)] = in;
                    h3::play::GetPlayerRecord(in, game.players[size_t(q)], game.playerTowns[size_t(q)], game.visits.players[size_t(q)]);
                    return true;
                });
                if (type == h3::adv::object::kArtifact && !(cell.setup >> 31)) {
                    const int32_t price = int32_t(cell.setup << 28) >> 28, nibble = int32_t((cell.setup >> 13) & 0xf);
                    if ((price == 1 || price == 4 || price == 5) && nibble >= 7) ++oorPrices;
                }
                vw.victory = &vc;
                vw.level = &rd.lw->lev;
                vw.texts = &texts;
                vw.localPlayer = rd.local;
                vw.currentPlayer = rd.p;
                vw.curPlayerBit = uint8_t(1u << rd.p);
                vw.stablesBonus = *At<int32_t>(kStablesBonus);
                vw.dialogs = &ours.dialogs;
                vw.answer = [&ours](const EndGameDialog&) { return ours.Answer(); };
                vw.combatEnd = [&ours](bool computerTurn, bool remoteOn) {
                    if (computerTurn && !remoteOn) ours.dialogs.push_back(EndGameDialog{"", {-118}});
                };
                // ADV-F47: doCombat's pointer calls, recorded as the image's are (-130 setPointer, -131 showPointer).
                vw.combatPointer = [&ours] {
                    ours.dialogs.push_back(EndGameDialog{"", {-130, 2, 0}});
                    ours.dialogs.push_back(EndGameDialog{"", {-131, 1}});
                };
                vw.combatAdventurePointer = [&ours] {
                    ours.dialogs.push_back(EndGameDialog{"", {-130, 0, 1}});
                    ours.dialogs.push_back(EndGameDialog{"", {-131, 1}});
                };
                vw.combatShowPointer = [&ours] { ours.dialogs.push_back(EndGameDialog{"", {-131, 1}}); };
                RecordedWindows windows(ours, game, rd.local, *At<int32_t>(ov::kHeroGoldCost));
                vw.windows = &windows;
                g_tavernLocal = rd.local;
                h3::adv::HireWorld hire;
                hire.buy = townVisit.buy;
                hire.heroGoldCost = *At<int32_t>(ov::kHeroGoldCost);
                hire.resourceMode = *reinterpret_cast<const int32_t*>(uintptr_t(*At<uint32_t>(ref::addr::kModePtr)));
                vw.hire = &hire;
                vw.aiValue = [&ours](int32_t, uint32_t) -> std::optional<int32_t> { return ours.Value(); };
                vw.seerHutValue = [&](int32_t id, uint32_t at) {  // the image's is not scripted
                    RefreshCopies(rd, w.es);
                    SyncQuests(w.es, game);
                    return h3::adv::AiSeerHutValue(game.heroes[size_t(id)], at, w.es.w);
                };
                vw.aiEquip = [&](int32_t id) { return h3::adv::AiEquipArtifacts(game.heroes[size_t(id)], townVisit.equip); };
                vw.objectTypes = run.ctx.objectTypes;
                vw.combat = &av.w.c;
                vw.spells = &oh.spells;
                vw.townVisit = &townVisit;
                vw.puzzles = &puzzles;
                vw.newMap = &run.ctx;
                // aiEnterTown's valuations in the image are the scripted ones here: it runs in Diff_AiMoveVisits.
                vw.enterTown = [](int32_t, int32_t) { return 0; };
                vw.aiWarFactoryValue = [&ours](int32_t, int32_t) -> std::optional<int32_t> { return ours.Value(); };
                vw.wanderingMonster = [&](MapCell* c, int32_t id, uint32_t at, bool interactive) {
                    oh.side.log.push_back({kLogMonster, oh.CellIndex(c), id, int32_t(at & h3::adv::kPointMask), interactive, 0});
                    return h3::adv::WanderingMonster(vw, c, id, at, interactive);
                };
                vw.goSolo = uint8_t(r() % 4 == 0);
                *At<uint8_t>(kGoSolo) = vw.goSolo;
                st.goSolo = vw.goSolo;
                st.soloPos = int32_t(r() % 8);
                *At<int32_t>(ov::kSoloPos) = st.soloPos;
                vw.aiCombat = &acw;
                // The human-side battles: our outcome stream (the image applies what ours drew) and waitForPlayer's
                // gate on both sides.
                std::mt19937 battleRng{uint32_t(r())};
                vw.humanCombat = [&game, &ours, &battleRng, &oh](const h3::adv::VisitWorld::HumanBattle& in) {
                    // AI-6: doCombat's aiArrangeArmyForCombat arms before this battle (the image's record holds the
                    // armies after them and is compared): a computer attacker arranged; a computer defending hero
                    // with a higher Tactics arranged; a human defender (no arrangement of its army).
                    if (in.leftHero >= 0 && size_t(in.leftHero) < game.heroes.size()) {
                        const HeroState& lh = game.heroes[size_t(in.leftHero)];
                        const bool leftHuman = lh.owner >= 0 && h3::game::IsHuman(game, lh.owner);
                        const bool rightHuman = in.rightPlayer >= 0 && h3::game::IsHuman(game, in.rightPlayer);
                        const HeroState* rh = in.rightHero >= 0 && size_t(in.rightHero) < game.heroes.size()
                                                  ? &game.heroes[size_t(in.rightHero)] : nullptr;
                        g_arrangeArms[0] += !leftHuman;
                        g_arrangeArms[1] += !rightHuman && rh && rh->secSkill[19] > lh.secSkill[19];
                        g_arrangeArms[2] += rightHuman;
                    }
                    if (std::getenv("H3_HB_TRACE"))
                        std::fprintf(stderr, "[hb] ours at the battle: mobile %d route %d cursor %d\n",
                                     oh.adv.curHeroMobile, oh.adv.routeShown, oh.adv.drawCursor);
                    // The army on the map the battle changes when it ends is the one *rightArmy copies, and a town's
                    // garrison always has one.
                    CHECK(in.rightPlace.types || in.rightTown < 0 || in.rightHero >= 0);
                    for (size_t k = 0; in.rightPlace.types && k < in.rightArmy->types.size(); ++k) {
                        CHECK_EQ(in.rightPlace.types[k], in.rightArmy->types[k]);
                        CHECK_EQ(in.rightPlace.counts[k], in.rightArmy->counts[k]);
                    }
                    return OurHumanBattle(game, in, ours.dialogs, battleRng);
                };
                if (net) {
                    netOurs.rng.seed(uint32_t(r()));
                    netOurs.Wire(game);
                    vw.netBattle = &netOurs.nb;
                    vw.turnPause = [] { nb::g_ours.push_back("turn pause"); };
                    vw.turnResume = [] { nb::g_ours.push_back("turn resume"); };
                    nb::Reset(netOurs);
                    // The map changes: every one (ADV-G11: the image's sendMapChange is trapped at its entry besides
                    // eraseObj's, the Prison's and hero::placeInMap's call sites).
                    rd.oc.sendMapChange = [](const std::vector<uint8_t>& m) {
                        nb::g_ours.push_back("mapchange " + nb::ChangeHex(m.data(), m.size()));
                    };
                } else {
                    rd.oc.sendMapChange = nullptr;
                }
                vw.blackoutPlayer = r() % 2 == 0;
                vw.numHumanPlayers = int32_t(r() % 3);
                *At<int32_t>(hb::kBlackoutPlayer) = int32_t(vw.blackoutPlayer);
                *At<int32_t>(hb::kNumHumans) = vw.numHumanPlayers;
                g_battle.set = false;
                rd.lw->lev.levelUpWindow = [&ours](const HeroState&, int32_t primary, int32_t icon1, int32_t icon2) {
                    ours.dialogs.push_back(OvLevelUpRecord(primary, icon1, icon2));
                    return OvLevelUpAnswer(ours.Answer());
                };
                {  // the models of the adjacent monster's fight: equal streams
                    const uint32_t streams = uint32_t(r());
                    oh.side = HostSide{};
                    oh.side.rng.seed(streams);
                    g_imageSide = HostSide{};
                    g_imageSide.rng.seed(streams);
                }
                const int endsBefore = g_imageEnds;
                rd.lw->lev.lastSeed = game.lastSeed;  // sRand's seed during the visit
                if (std::getenv("H3_VISIT_TRACE"))
                    std::fprintf(stderr, "[visit] type %d hero %d cell %zu human %d sub %d setup %08x gold0 %d/%d\n", type, hero, ci, int(human),
                                 int(cell.objectSubtype), cell.setup, h3mtest::I32At(nmtest::PlayerAt(g, 0) + 0x9c + 24), game.players[0].resources[6]);
                // Coverage round 20, one gate visit in four: the paired exit cell holds no gate and no hero (a hacked
                // save's pair table or object), on both sides before the visit: getUndergroundGateExit's second
                // invalid-point return (GOG 0x4cdee9), the gate's "blocked" message.
                if (type == h3::adv::object::kSubterraneanGate && r() % 4 == 0 && cell.setup < game.lists.gates.exits.size()) {
                    const int32_t pair = game.lists.gates.exits[cell.setup];
                    if (pair >= 0 && size_t(pair) < game.lists.gates.positions.size()) {
                        const uint32_t to = game.lists.gates.positions[size_t(pair)];
                        const int32_t size = game.map.map.body.size;
                        const int64_t xi = (int64_t(h3::adv::PointZ(to)) * size + h3::adv::PointY(to)) * size +
                                           h3::adv::PointX(to);
                        if (xi >= 0 && size_t(xi) < game.map.map.body.cells.size() && size_t(xi) != ci) {
                            MapCell& xc = game.map.map.body.cells[size_t(xi)];
                            if (xc.objectType != h3::adv::object::kHero) {
                                xc.objectType = 0;
                                std::memcpy(ImageCells() + size_t(xi) * 0x26 + 0x1e, &xc.objectType, 4);
                                ++gateNoExits;
                            }
                        }
                    }
                }
                // A refusal (an arm not ported, a battle) leaves ours partly changed: it is undone (the image does
                // not run), and the round goes on.
                const NewMapGame savedGame = game;
                StartOurSamples();
                const h3::adv::AdvContext savedAdv = oh.adv;
                const std::vector<LogEntry> savedLog = oh.side.log;
                const h3::game::EndGameState savedEnd = st;
                // The local flags' copies too (the solo seat's pause clears a seat that was a local human before).
                const auto savedHcLocal = oh.hc.isLocal;
                const auto savedLevLocal = rd.lw->lev.localHuman;
                // The players' AI blocks (a valuation before a refusal recomputes the visitor's supply).
                const auto savedAi = rd.ai;
                // g_combatRetreated / g_combatSurrendered (doCombat sets them from the battle before heroLoses, which
                // may refuse): the image's keep their values, so ours are put back too.
                const bool savedRetreated = rd.oc.combatRetreated, savedSurrendered = rd.oc.combatSurrendered;
                // The valuations' copies follow the earlier visits (a human's tavern hire adds a hero and pays).
                RefreshCopies(rd, w.es);
                // A crash case (branch coverage round 5), one gate visit in two: the paired exit made a hero cell -1
                // (a hacked save). getUndergroundGateExit returns it without reading the hero; doEventHero's
                // getHero(-1) is NULL and the next read faults (GOG 0x4a281b); ours refuses. Ends the map.
                bool gateCrash = false;
                if (type == h3::adv::object::kSubterraneanGate && r() % 2 == 0 && cell.setup < game.lists.gates.exits.size()) {
                    const int32_t pair = game.lists.gates.exits[cell.setup];
                    if (pair >= 0 && size_t(pair) < game.lists.gates.positions.size()) {
                        const uint32_t to = game.lists.gates.positions[size_t(pair)];
                        const int32_t size = game.map.map.body.size;
                        const int64_t xi = (int64_t(h3::adv::PointZ(to)) * size + h3::adv::PointY(to)) * size +
                                           h3::adv::PointX(to);
                        // Not a cell of the player's heroes: dispatchEvent's mobilizeCurrHero takes the current (or
                        // the next) hero off its cell and doEventHero's demobilizeCurrHero puts it back there, its own
                        // number over the -1 (the image then meets the hero itself and does not fault). The current
                        // hero counts even when the player's list does not hold it (a map's current hero outside its
                        // owner's heroes).
                        bool ownHeroCell = false;
                        std::vector<int32_t> mobilized = ids;
                        if (const int32_t ch = game.players[size_t(rd.p)].currentHero; ch >= 0 && size_t(ch) < game.heroes.size())
                            mobilized.push_back(ch);
                        for (const int32_t id : mobilized) {
                            const HeroState& oh2 = game.heroes[size_t(id)];
                            ownHeroCell |= oh2.x == int32_t(h3::adv::PointX(to)) && oh2.y == int32_t(h3::adv::PointY(to)) &&
                                           oh2.z == int32_t(h3::adv::PointZ(to));
                        }
                        if (!ownHeroCell && xi >= 0 && size_t(xi) < game.map.map.body.cells.size() && size_t(xi) != ci) {
                            MapCell& xc = game.map.map.body.cells[size_t(xi)];
                            xc.objectType = h3::adv::object::kHero;
                            xc.flags = uint16_t(xc.flags | 0x1000);
                            xc.setup = 0xffffffffu;
                            uint8_t* ic = ImageCells() + size_t(xi) * 0x26;
                            std::memcpy(ic, &xc.setup, 4);
                            std::memcpy(ic + 0x0c, &xc.flags, 2);
                            std::memcpy(ic + 0x1e, &xc.objectType, 4);
                            gateCrash = true;
                        }
                    }
                }
                const int visited = mapEvent ? h3::adv::MapEvent(vw, hero, &cell, point, human)
                                    : vt::g_target && vt::g_target->ours  // ADV-G12: a direct call
                                        ? vt::g_target->ours(vw, hero, &cell, point, human)
                                        : h3::adv::DispatchEvent(vw, hero, &cell, point, human);
                if (gateCrash && visited != 0) {
                    g_image = Script{};
                    StartImageSamples();
                    g_image.rng.seed(seed);
                    void* imageCell = ImageCells() + ci * 0x26;
                    const uint32_t fault = throwcatch::CallGuarded([&] {
                        ref::CallThis<void>(ov::kDispatch, static_cast<void*>(ImageAdv()),
                                            static_cast<void*>(nmtest::HeroAt(g, hero)), imageCell, point,
                                            uint32_t(human));
                    });
                    if (fault == EXCEPTION_ACCESS_VIOLATION) {
                        ++gateCrashes;
                    } else {
                        result = std::string("a gate exit's hero cell -1: ours refused (") +
                                 (vw.refused ? vw.refused : "?") + "), the image's fault " + std::to_string(fault);
                    }
                    mapDone = true;
                    break;
                }
                if (gateCrash) mapDone = true;  // ours ran: compared below, then the map ends
                // The end of the game is not run in the image (its end screens): undone as a refusal.
                // SkipMapMsgs: HD's line runs type_dialog_icon::set, which reads a player's colour for an icon of type
                // 10 (a hacked campfire's "resource" 10): past g_colors' eight rows a NULL text, a fault in the image.
                // "Resources" 8 and 9 are an artifact (0x4f58a5, the amount's low word) and a spell (0x4f5949): the
                // name's pointer comes from past the table, whatever lies there.
                const auto captionPastTable = [](int32_t icon, int32_t row) {
                    constexpr int32_t kArtifactIcon = 8, kSpellIcon = 9, kFlagIcon = 10;
                    constexpr uint32_t kArtifacts = 144, kSpells = 81, kColours = 8;
                    return (icon == kArtifactIcon && uint16_t(row) >= kArtifacts) ||
                           (icon == kSpellIcon && uint32_t(row) >= kSpells) ||
                           (icon == kFlagIcon && uint32_t(row) >= kColours);
                };
                const bool pastTable = std::any_of(ours.dialogs.begin(), ours.dialogs.end(), [&](const EndGameDialog& e) {
                    return e.args[0] == h3::adv::kHdStatusRecord &&
                           (captionPastTable(e.args[3], e.args[4]) || captionPastTable(e.args[5], e.args[6]));
                });
                if (visited != 0 || st.gameOver || pastTable) {
                    ++refusals[pastTable      ? "HD's line with the name of an artifact, a spell or a player past the table"
                               : visited == 0 ? "the game ended (the end screens)"
                                            : vw.refused ? vw.refused : "a visit not reproduced"];
                    game = savedGame;
                    oh.adv = savedAdv;
                    oh.side.log = savedLog;
                    st = savedEnd;
                    oh.hc.isLocal = savedHcLocal;
                    rd.lw->lev.localHuman = savedLevLocal;
                    rd.ai = savedAi;
                    rd.oc.combatRetreated = savedRetreated;
                    rd.oc.combatSurrendered = savedSurrendered;
                    rd.oc.checkEndGameCalls = 0;
                    continue;
                }
                game.lastSeed = rd.lw->lev.lastSeed;
                if (std::getenv("H3_VISIT_TRACE")) std::fprintf(stderr, "[visit] ours done (%zu dialogs; the cell now %d/%u)\n", ours.dialogs.size(), cell.objectType, cell.setup);
                // The image's.
                g_image = Script{};
                StartImageSamples();
                g_image.rng.seed(seed);
                void* imageCell = ImageCells() + ci * 0x26;
                FakeAdvWindow();
                if (vt::g_target && vt::g_target->image && !mapEvent) {  // ADV-G12: a direct call
                    bool ok = false;
                    if (!Guarded([&] {
                            ok = vt::g_target->image(ImageAdv(), nmtest::HeroAt(g, hero), imageCell, point, human);
                        }) || !ok) {
                        result = "type " + std::to_string(type) + ": the target's direct call faulted in the image";
                        break;
                    }
                    if (vt::g_target->check) {
                        const std::string diff = vt::g_target->check();
                        if (!diff.empty()) {
                            result = std::string(vt::g_target->name) + ": " + diff;
                            break;
                        }
                    }
                } else if (!Guarded([&] {
                        ref::CallThis<void>(mapEvent ? ov::kMapEvent : ov::kDispatch, static_cast<void*>(ImageAdv()),
                                            static_cast<void*>(nmtest::HeroAt(g, hero)), imageCell, point,
                                            uint32_t(human));
                    })) {
                    result = "type " + std::to_string(type) + ": dispatchEvent / handleMapEvent faulted in the image";
                    break;
                }
                if (g_fakeAdvWindow) {
                    nmtest::Put32(ImageAdv() + 0x44, 0);
                    g_fakeAdvWindow = false;
                }
                if (std::getenv("H3_VISIT_TRACE")) {
                    const uint8_t* e = ImageAdv();
                    const uint8_t* cp = nmtest::PlayerAt(g, rd.p);
                    std::fprintf(stderr, "[visit] image done: mobile %d route %d cursor %d curHero %d local %d | ours mobile %d route %d cursor %d curHero %d\n",
                                 e[0x20c], h3mtest::I32At(e + 0x4c), e[0x1ec], h3mtest::I32At(cp + 4),
                                 *At<int32_t>(nmtest::nm::kCurrentPlayer), oh.adv.curHeroMobile, oh.adv.routeShown,
                                 oh.adv.drawCursor, int(game.players[size_t(rd.p)].currentHero));
                    std::fprintf(stderr, "[visit] player %d: image e1 %d e2 %d | ours human %d isLocal %d hcPlayer %d hcLocal %d ocLocal %d\n",
                                 rd.p, cp[0xe1], cp[0xe2], int(game.players[size_t(rd.p)].human),
                                 int(oh.hc.isLocal[size_t(rd.p)]), oh.hc.currentPlayer, oh.hc.localPlayer, rd.oc.localPlayer);
                }
                ++visits;
                battles += vw.battles;
                humanVisits += human;
                ++byType[type];
                dialogs += int(ours.dialogs.size());
                if (std::getenv("H3_VISIT_DIALOGS") && ours.dialogs.size() >= size_t(std::atoi(std::getenv("H3_VISIT_DIALOGS"))))
                    std::fprintf(stderr, "[dialogs] map %d round %d type %d human %d: %zu dialogs (first window %d)\n",
                                 int(run.mi), round, type, int(human), ours.dialogs.size(),
                                 ours.dialogs.empty() ? 0 : int(ours.dialogs[0].args[0]));
                for (const EndGameDialog& e : ours.dialogs) humanWindows += e.args[0] <= kRecruitWindow && e.args[0] >= -120;
                for (const EndGameDialog& e : ours.dialogs) hires += e.args[0] == kTavernWindow && e.args[1] >= 0;
                for (const EndGameDialog& e : ours.dialogs) puzzleWindows += e.args[0] == kPuzzleWindow;
                for (const EndGameDialog& e : ours.dialogs) altars += e.args[0] == kSacrificeWindow;
                std::string d = CompareDialogs(g_image.dialogs, ours.dialogs);
                if (d.empty()) d = CompareVisits(g, game.visits);
                if (d.empty()) d = CompareLogs(g_imageSide.log, oh.side.log);

                if (d.empty()) d = CompareSamples();
                if (d.empty()) d = CompareAdv(oh.adv);
                if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
                if (d.empty() && net) d = nb::Compare(netOurs);
                // HD+'s own random numbers (the HD stand's HdPlus=1): their start and count, visit by visit.
                if (d.empty() && combat_stand::TheSecondStream().same && !combat_stand::TheSecondStream().same())
                    d = "HD+'s random numbers";
                for (int q = 0; q < 8 && d.empty(); ++q)  // the town row's tail and placement help (+0x70..+0x8b)
                    if (std::memcmp(records[size_t(q)].data() + 0x70, nmtest::PlayerAt(g, q) + 0x70, 0x1c) != 0)
                        d = "player " + std::to_string(q) + "'s record +0x70..+0x8b";
                for (int q = 0; q < 8 && d.empty() && vt::g_compareRecords; ++q) {
                    // A crafted case that writes past a list (ADV-F10): the whole record but the shipyards' vector.
                    h3::map::PlayerRecordBytes mine = records[size_t(q)];
                    h3::play::PutPlayerRecord(game.players[size_t(q)], game.playerTowns[size_t(q)], game.visits.players[size_t(q)], mine);
                    const uint8_t* theirs = nmtest::PlayerAt(g, q);
                    for (size_t b = 0; b < mine.size() && d.empty(); ++b)
                        if ((b < 0x8c || b >= 0x9c) && mine[b] != theirs[b])
                            d = "player " + std::to_string(q) + "'s record byte " + std::to_string(b) + ": image " +
                                std::to_string(theirs[b]) + " / ours " + std::to_string(mine[b]);
                }
                vt::g_compareRecords = false;
                if (!d.empty())
                    result = "round " + std::to_string(round) + " type " + std::to_string(type) +
                             (human ? " (human)" : " (computer)") + " hero " + std::to_string(hero) + ": " + d;
                if (!d.empty() && std::getenv("H3_VISIT_TRACE")) {
                    std::fprintf(stderr, "[visit] FAILED: %s\n", d.c_str());
                    for (const auto& x : ours.dialogs) std::fprintf(stderr, "[visit]  ours  %d: %s\n", x.args.empty() ? 0 : x.args[0], x.text.c_str());
                    for (const auto& x : g_image.dialogs) std::fprintf(stderr, "[visit]  image %d: %s\n", x.args.empty() ? 0 : x.args[0], x.text.c_str());
                }
            }
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    g_imageWandering = false;
    // A visit ours refused leaves the image's further on: alike again for the check at the test's end.
    if (combat_stand::TheSecondStream().seed) combat_stand::TheSecondStream().seed(uint32_t(visits));
    std::printf("  samples compared; %d known kill-fade differences (computer battles)\n", g_knownKillFade);
    std::printf("  %d maps after newMap; %d visits (%d of a human), %d dialogs, %d battles, %d of types not ported\n",
                maps0, visits, humanVisits, dialogs, battles, notPorted);
    std::printf("  oor-recheck: %d maps visited with genrltxt.txt's lines empty\n", blankMaps);
    std::printf("  ADV-F06: %d bought artifacts with a resource nibble 7..15%c", oorPrices, 10);
    std::printf("  ADV-F07: %d seer rewards given an id past their arrays%c", g_f07Rewards, 10);
    if (net) std::printf("  ADV-F01 / F03: %d erase map changes, %d Cover of Darkness messages%c", nb::g_eraseChanges, nb::g_coverSends, 10);
    std::printf("  %d crash cases (a gate whose exit is a hero cell -1: the image faulted, ours refused); %d gates with "
                "no exit\n",
                gateCrashes, gateNoExits);
    std::printf("  %d visitors with a full backpack at a corpse, a chest or a tomb%c", fullBackpacks, 10);
    std::printf("  %d maps with an edited advevent.txt (every row empty: the oor recheck)%c", g_editedAdvEventMaps, 10);
    std::printf("  %d human-side battles in the image (doCombat's visible branch)\n", g_imageBattles);
    std::printf("  AI-6: battles with a human side whose computer attacker was arranged %d, whose computer defender of "
                "higher Tactics was arranged %d, with a human defender %d\n", g_arrangeArms[0], g_arrangeArms[1],
                g_arrangeArms[2]);
    std::printf("  %d puzzle windows of the image's own viewPuzzle\n", vp::g_windows);
    std::printf("  %d human windows recorded (%d tavern hires, %d puzzles, %d altars)\n", humanWindows, hires, puzzleWindows,
                altars);
    std::printf("  %d black boxes drawn (Pandora's boxes and events), %d dwellings drawn\n", boxesDrawn, dwellingsDrawn);
    if (crafted) std::printf("  cov21: %d taverns visited from their own point\n", tavernPoints);
    if (crafted)
        std::printf("  cov22: %d custom treasures guarded without a message, %d refugee camps and %d black boxes with "
                    "creatures past the table; %d landings, %d single-stack whirlpools; %d artifacts made custom piles; "
                    "%d draw lists without their object; %d monsters of a type past the table\n",
                    cov22Treasures, cov22Camps, cov22Boxes, cov22Landings, cov22Pools, cov22Piles, cov22DrawHoles,
                    cov22Monsters);
    std::printf("  customised piles without guards: %d%c", unguardedPiles, 10);
    if (crafted) std::printf("  A4: %d whirlpools with a stack past 2^31 by count * fight value\n", cov22WidePools);
    if (crafted) std::printf("  cov25: %d footprint cells naming a hero off the map\n", cov25HiddenHeroes);
    if (crafted) std::printf("  uitest18: %d guarded custom spell scrolls met by a computer's hero\n", u18Scrolls);
    if (crafted)
        std::printf("  oor-close-advmap (edited advevent.txt): %d black boxes with luck as the eighth reward, %d with "
                    "morale as the eighth, %d with eight spells, %d with a skill as the eighth, %d with mana as the "
                    "eighth; %d custom spell scrolls (%d guarded); %d creature "
                    "banks with one artifact as the only reward\n",
                    oorCounts.luck8, oorCounts.morale8, oorCounts.spells8, oorCounts.skill8, oorCounts.mana8, oorCounts.scrolls, oorCounts.guardedScrolls,
                    oorCounts.banks);
    if (crafted)
        std::printf("  %d crafted cells, %d enemy towns given a garrison hero (%d without creatures), %d monoliths of "
                    "an empty colour, %d \"lose a hero\" conditions, %d visits with the quest texts emptied, %d victory "
                    "conditions, %d spell scroll quests\n",
                    craftedCases, enemyGarrisons, emptyGarrisons, emptyLiths, lossHeroes, emptyQuestTexts, victories,
                    scrollQuests);
    if (crafted) std::printf("  %d creature banks with a reward count byte of 0x80..0xff\n", signedBankCounts);
    if (crafted) std::printf("  %d monster visits of a hero with an owner byte 8, 9, 127 or -2\n", oorOwnerMonsters);
    if (g_deadlineQuests) std::printf("  %d experience quests given a deadline\n", g_deadlineQuests);
    g_deadlineQuests = 0;
    if (g_f28Guards) std::printf("  ADV-F28: %d quest guards with an expired seer-hut quest\n", g_f28Guards);
    g_f28Guards = 0;
    if (net)
        std::printf("  network: %d humans of another machine; %d sendHeroTownData, %d remote battles received, %d "
                    "dropped, %d level-ups sent, %d level-up waits, %d winners past -1..1\n",
                    remoteHumans, nb::g_sends, nb::g_remoteBattles, nb::g_remoteDrops, nb::g_levelSends,
                    nb::g_levelWaits, nb::g_pastWinners);
    std::string line = "  by type:";
    for (const auto& e : byType) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    std::printf("%s\n", line.c_str());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    for (const auto& e : refusals) std::printf("  refused: %s: %d\n", e.first.c_str(), e.second);
    if (vt::g_target) {
        std::printf("  target %s: %d cases (%d cells retyped)\n", vt::g_target->name, vt::g_target->cases,
                    vt::g_target->retyped);
        for (const auto& e : vt::g_target->arms) std::printf("    %s: %d\n", e.first.c_str(), e.second);
        for (const std::string& a : vt::g_target->required)
            NEED_REACHED("target arm not reached: " + a, vt::g_target->arms.count(a) != 0);
    }
    NEED_AT_LEAST("visits", visits, 101);
    CHECK_EQ(bad, 0);
}

}  // namespace

TEST(Diff_ObjectVisits) { ObjectVisits(false); }
// q7-adv-gen: the targeted generators' entry (diff_visit_targeted.cpp).
void RunTargetedVisits(vt::Target& t) {
    vt::g_target = &t;
    struct Off {
        ~Off() { vt::g_target = nullptr; }
    } off;
    ObjectVisits(true, t.net);
}
TEST(Diff_ObjectVisits_Crafted) { ObjectVisits(true); }
TEST(Diff_ObjectVisits_Net) { ObjectVisits(true, true); }
TEST_PARTS(Diff_ObjectVisits);
TEST_PARTS(Diff_ObjectVisits_Crafted);
TEST_PARTS(Diff_ObjectVisits_Net);
TEST_PARTS(Diff_ObjectVisits_Quests);
TEST(Diff_ObjectVisits_Quests) {
    g_questMode = true;
    MapSampleOffset() = 3;  // another eighth of the maps (their quests)
    struct Off {
        ~Off() {
            g_questMode = false;
            MapSampleOffset() = 0;
        }
    } off;
    ObjectVisits(true);
}

namespace {

// The object types whose computer visit both sides run for real in Diff_AiMoveVisits and Diff_E2E_AiDays.
bool MoveVisitPorted(int32_t type) { return h3::adv::DispatchEventPorted(type, false); }
bool ImageMoveVisit(void* adv, void* he, void* cell, uint32_t point) {
    if (!MoveVisitPorted(h3mtest::I32At(static_cast<const uint8_t*>(cell) + 0x1e))) return false;
    ref::CallThis<void>(ov::kDispatch, adv, he, cell, point, 0u);
    return true;
}

}  // namespace

// philAI's moveHero (as Diff_AiMoveHero) with doAIEvent's dispatchEvent for real on both sides where the object type
// is ported (h3::adv::DispatchEvent against the image's), the model elsewhere: aiValueOfEvent and the rest of the
// valuations run for real (ours from the round's copies).
TEST(Diff_AiMoveVisits) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddBuildPatches(patches);
    AddMovePatches(patches);
    AddHostPatches(patches);
    VisitStand::AddPatches(patches, false);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    VisitStand vs;
    {
        const std::string d = vs.Init(s);
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal);
    nmtest::Saved<uint32_t> savedMouse(kMouseManager);
    nmtest::Saved<int32_t> savedOver(kGameOver), savedGlass(kHourGlass), savedActive(kMoveActive);
    nmtest::Saved<uint8_t> savedSolo(kGoSolo), savedSoloTest(ov::kGoSoloTest);
    nmtest::Saved<int32_t> savedSoloPos(ov::kSoloPos);
    *At<uint8_t>(ov::kGoSoloTest) = 0;
    std::vector<uint8_t> mouse(0x100, 0);
    mouse[0x68] = 1;  // not visible: the mouse calls are skipped
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.data()));
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    g_imageVisit = &ImageMoveVisit;
    g_imageWandering = true;
    NewMapGame game;
    // ADV-F09: the game's hero records for the unchecked scroll writes (hero::updateSpellList), in the stand's tables
    // and in the valuation stand's copy (aiEquipArtifacts), as in Diff_ObjectVisits.
    s.tables.records = &game.heroes;
    av.tables.records = &game.heroes;
    // Past hero 155's record the write lands on the game's tail (heroOwner, ...): the game's byte there.
    s.tables.gameByte = [&game](int64_t off, uint8_t v) { return h3::map::GameMemory(game).PutU8(off, v); };
    av.tables.gameByte = s.tables.gameByte;
    struct RecordsOff {
        h3::game::HeroTables& t;
        ~RecordsOff() {
            t.records = nullptr;
            t.gameByte = nullptr;
        }
    } recordsOff{s.tables}, avRecordsOff{av.tables};
    int bad = 0, maps0 = 0, moves = 0, events = 0, ported = 0, battles = 0, garrisonHeroes = 0;
    std::map<int32_t, int> byType;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 509, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        // convertObject's DEF (a captured town's capitol) is a stand-in: the image's resource cache stays untouched.
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        std::string result;
        const int rounds = test::Full() ? 24 : 12;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 4) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            if (!StepOutOfTowns(game, g, rd.p, s, run, r)) {
                result = "-a hero's step not reproduced";
                break;
            }
            RandomDestinations(game, g, r);
            RandomMovers(game, g, rd.p, r);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            ReadVisits(g, game.visits);  // the round's grail guesses
            RandomVisits(game.visits, r);
            WriteVisits(g, game.visits);
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            h3::adv::SearchArray search;
            h3::adv::InitSearch(search, w.sw);
            OurHost oh;
            oh.game = &game;
            oh.sw = &w.sw;
            oh.player = rd.p;
            oh.Wire();
            h3::adv::MoveWorld mw;
            mw.dest = &w.dw;
            mw.search = &search;
            mw.host = &oh.host;
            mw.ai = &rd.ai;
            mw.buy = &rd.buy;
            h3::adv::TownVisitWorld townVisit = VisitWorld(rd, w, av, game, oh);
            mw.visit = &townVisit;
            RandomAdv(oh, r, rd.local, &mw.aiHeroMoveActive);
            oh.spells.own = &rd.oc;
            oh.spells.levels = &s.levelConsts;
            oh.events.own = &rd.oc;
            oh.events.level = &rd.lw->lev;
            mw.context = &oh.hc;
            oh.step.own = &rd.oc;
            rd.oc.adv = &oh.adv;
            rd.oc.fizzleDraw = &OurCentreFizzle;
            rd.oc.localGamePos = [g] { return ref::CallThis<int32_t>(ov::kLocalPos, static_cast<void*>(g)); };
            oh.step.levels = &s.levelConsts;
            mw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            mw.goSolo = uint8_t(r() % 2);
            *At<uint8_t>(kGoSolo) = mw.goSolo;
            oh.step.goSolo = mw.goSolo;
            mw.hourGlass = int32_t(r() % 10);
            *At<int32_t>(kHourGlass) = mw.hourGlass;
            mw.aiHeroMoveActive = int32_t(r() % 2);
            *At<int32_t>(kMoveActive) = mw.aiHeroMoveActive;
            *At<int32_t>(kGameOver) = 0;
            for (int q = 0; q < 8; ++q)
                std::memcpy(At<uint8_t>(kAiPlayers) + 0x98 * q + 4, &rd.ai[size_t(q)].magusHutValue, 4);
            // The visits' world.
            h3::game::EndGameState st;
            for (int p = 0; p < 8; ++p) {
                st.deathCountDown[size_t(p)] = int8_t(nmtest::PlayerAt(g, p)[0x3d]);
                st.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
            }
            st.goSolo = mw.goSolo;
            st.soloPos = int32_t(r() % 8);
            *At<int32_t>(ov::kSoloPos) = st.soloPos;
            h3::combat::AiCombatWorld acw;
            acw.heroGoldCost = *At<int32_t>(ov::kHeroGoldCost);
            acw.levels = &s.levelConsts;
            acw.towns = av.w.towns;
            h3::game::VictoryContext vc;
            vc.own = &rd.oc;
            vc.state = &st;
            vc.general = &s.general;
            vc.adventureControl = *At<int32_t>(nmtest::nm::kNetwork1) != 0;  // the image's (checkEndGame acts with it)
            Script ours;
            StartOurSamples();
            g_image = Script{};
            StartImageSamples();
            h3::adv::VisitWorld vw;
            vw.game = &game;
            vw.context = &oh.hc;
            vw.own = &rd.oc;
            vw.victory = &vc;
            vw.level = &rd.lw->lev;
            vw.texts = &vs.texts;
            vw.localPlayer = rd.local;
            vw.currentPlayer = rd.p;
            vw.curPlayerBit = uint8_t(1u << rd.p);
            vw.stablesBonus = *At<int32_t>(kStablesBonus);
            vw.dialogs = &ours.dialogs;
            vw.answer = [&ours](const EndGameDialog&) { return ours.Answer(); };
            vw.aiValue = [&](int32_t id, uint32_t point) -> std::optional<int32_t> {
                SyncQuests(w.es, game);
                int32_t moveCost = 0;
                return h3::adv::AiValueOfEvent(game.heroes[size_t(id)], point, moveCost, w.es.w);
            };
            vw.seerHutValue = [&](int32_t id, uint32_t point) {
                SyncQuests(w.es, game);
                return h3::adv::AiSeerHutValue(game.heroes[size_t(id)], point, w.es.w);
            };
            vw.aiWarFactoryValue = [&](int32_t id, int32_t engine) {
                RefreshCopies(rd, w.es);  // the engine bought before was paid
                return h3::adv::AiWarFactoryValue(game.heroes[size_t(id)], engine, 0, w.es.w);
            };
            vw.aiEquip = [&](int32_t id) { return h3::adv::AiEquipArtifacts(game.heroes[size_t(id)], townVisit.equip); };
            vw.objectTypes = run.ctx.objectTypes;
            vw.combat = &av.w.c;
            vw.spells = &oh.spells;
            vw.townVisit = &townVisit;
            vw.puzzles = &vs.puzzles;
            vw.newMap = &run.ctx;
            const char* refused = nullptr;
            vw.wanderingMonster = [&](MapCell* c, int32_t id, uint32_t at, bool interactive) {
                oh.side.log.push_back({kLogMonster, oh.CellIndex(c), id, int32_t(at & h3::adv::kPointMask), interactive, 0});
                const int v = h3::adv::WanderingMonster(vw, c, id, at, interactive);
                if (v != 0) refused = vw.refused ? vw.refused : "a monster";
                return v;
            };
            oh.step.wanderingMonster = vw.wanderingMonster;
            vw.goSolo = mw.goSolo;
            vw.aiCombat = &acw;
            int portedHere = 0;
            const auto model = oh.events.dispatchEvent;
            oh.events.dispatchEvent = [&](int32_t id, MapCell* cell, uint32_t point) {
                if (!cell || !MoveVisitPorted(cell->objectType)) return model(id, cell, point);
                oh.side.log.push_back({kLogEvent, oh.CellIndex(cell), id, int32_t(point & h3::adv::kPointMask), 0, 0});
                ++oh.side.events;
                ++portedHere;
                ++byType[cell->objectType];
                const int v = h3::adv::DispatchEvent(vw, id, cell, point, false);
                if (std::getenv("H3_VISIT_TRACE"))
                    std::fprintf(stderr, "[move visit] player %d type %d hero %d cell %d: %d\n", rd.p, cell->objectType, id,
                                 oh.CellIndex(cell), v);
                if (v != 0) refused = vw.refused ? vw.refused : "a visit";
                return v;
            };
            // moveHero of a hero of the player.
            PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
            if (ids.empty()) continue;
            const int hero = ids[r() % ids.size()];
            const int32_t current = r() % 3 == 0 ? hero : (r() % 2 ? -1 : ids[r() % ids.size()]);
            ps.currentHero = current;
            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, uint32_t(current));
            const size_t cells =
                size_t(game.map.map.body.underground + 1) * size_t(w.sw.mapWidth) * size_t(w.sw.mapHeight);
            std::vector<int32_t> ourDanger(cells, 0), theirDanger(cells, 0);
            const bool isLast = r() % 4 == 0;
            bool ourExplore = r() % 2 == 0;
            uint8_t theirExplore = ourExplore;
            rd.Seed(r);
            const uint32_t streams = uint32_t(r());
            oh.side.rng.seed(streams);
            g_imageSide = HostSide{};
            g_imageSide.rng.seed(streams);
            g_image.rng.seed(streams);
            ours.rng.seed(streams);
            const size_t boatsBefore = game.map.map.objects.boats.size();
            const int endsBefore = g_imageEnds;
            const int ourMove = h3::adv::AiMoveHero(mw, hero, ourDanger, isLast, ourExplore);
            game.lastSeed = rd.lw->lev.lastSeed;
            if (ourMove != 0) {
                result = std::string("-moveHero not reproduced") + (refused ? std::string(": ") + refused : "");
                break;
            }
            if (!Guarded([&] {
                    ref::CallFast<void>(kOuterMove, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                        static_cast<void*>(theirDanger.data()), uint32_t(isLast),
                                        static_cast<void*>(&theirExplore));
                })) {
                result = "round " + std::to_string(round) + ": moveHero faulted in the image";
                break;
            }
            ++moves;
            events += oh.side.events;
            ported += portedHere;
            battles += vw.battles;
            nmtest::Put32(imageSearch.data() + 0x6c, 0);
            AdoptNewBoats(game, g, boatsBefore);
            std::string d;
            if (theirExplore != uint8_t(ourExplore)) d = "exploreMode";
            if (d.empty() && ourDanger != theirDanger) d = "danger map";
            if (d.empty()) d = CompareDialogs(g_image.dialogs, ours.dialogs);
            if (d.empty()) d = CompareVisits(g, game.visits);
            if (d.empty()) d = CompareLogs(g_imageSide.log, oh.side.log);

            if (d.empty()) d = CompareSamples();
            if (d.empty()) d = CompareAdv(oh.adv);
            NormalizeLostTargets(game, g);
            if (d.empty() && *At<int32_t>(kHourGlass) != mw.hourGlass) d = "hourglass";
            if (d.empty() && *At<int32_t>(kMoveActive) != mw.aiHeroMoveActive) d = "aiHeroMoveActive";
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) result = "round " + std::to_string(round) + " player " + std::to_string(rd.p) + ": " + d;
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    g_imageVisit = nullptr;
    g_imageWandering = false;
    std::printf("  %d maps after newMap; %d moves, %d events, %d of them visits of ported types, %d battles\n", maps0,
                moves, events, ported, battles);
    std::string line = "  by type:";
    for (const auto& e : byType) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    std::printf("%s\n", line.c_str());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(moves > 50 && ported > 10);
    CHECK_EQ(bad, 0);
}

// ---------------------------------------------------------------------------------------------------------------------
// Diff_E2E_AiDays: the end-to-end test of the AI's game (the integration block). On the test maps game::newMap runs
// on both sides; every player becomes a computer player and day after day each living player's turn is
// philAI::doAI on both sides — startTurn, getTurnAIVars, the moves with the hero context, the steps, doAIEvent and the
// real visits (dispatchEvent) of the ported object types, the adjacent monsters' fights, endTurn with the purchases and
// the hiring — from the same state and seed, then game::perDay on both sides. After every turn the whole game is
// compared (MapRun::Compare, the AI bookkeeping, the hero context's advManager fields, the model calls), after every day
// both games are saved (the image's game::save of its game object against SaveFromState of the shared state) and
// compared byte for byte. What still goes to the model on both sides (the same decisions from equal streams, counted):
// the visits of object types not ported yet, the map events (handleMapEvent), the grail dig (processSearch); the
// image's checkEndGame calls are counted, not run (a game that ends is not followed). The first differing day, turn and
// part are reported; the days are H3_E2E_DAYS (sample: 3, H3_FULL: 7) on every 4th sampled map (H3_FULL: all).
namespace {

constexpr ref::Addr kE2eDoAi = {0x526360, 0};        // thiscall philAI::doAI(player)
// L1-05: advManager::updateRadar(1, 1, 0, 0, 0) of a computer's step, counted at its two call sites: endMoveHero + 0x15
// (GOG 0x4800a5) and moveHero's team-mask arm of a remote move + 0xb06 (GOG 0x4810e6); ours: AiTurnHooks::radarUpdated.
constexpr ref::Addr kE2eEndMoveHero = {0x47f9b0, 0}, kE2eMoveHero = {0x47ff00, 0}, kE2eUpdateRadar = {0x4136f0, 0};
constexpr uint32_t kE2eEndMoveRadarCall = 0x15, kE2eMoveRadarCall = 0xb06;
int g_e2eRadars = 0;
// AI-10 (re/tasks/ai.md): the per-action trace of the computers' turns. At every step's updateRadar (endMoveHero's,
// above; ours AiTurnHooks::radarUpdated) both sides record the moving hero (the player's current hero, which
// setHeroContext made it), its cell and movement points and the RNG state; after the turn the lists are compared and the
// first differing step is reported with the hero and the field (the turn's other compares say what else differs).
struct E2eStep {
    int32_t hero = -1, x = 0, y = 0, z = 0, movement = 0;
    uint32_t rng = 0;
};
std::vector<E2eStep> g_e2eImageSteps;
uint8_t* g_e2eStepGame = nullptr;  // the image's game object while a computer's turn runs
int32_t g_e2eStepPlayer = -1;
E2eStep ImageStep() {
    E2eStep e;
    if (!g_e2eStepGame || g_e2eStepPlayer < 0 || g_e2eStepPlayer > 7) return e;
    e.hero = h3mtest::I32At(nmtest::PlayerAt(g_e2eStepGame, g_e2eStepPlayer) + 4);
    if (e.hero >= 0 && e.hero < h3::game::kHeroCount) {
        const uint8_t* h = nmtest::HeroAt(g_e2eStepGame, e.hero);
        e.x = int16_t(h3mtest::U32At(h) & 0xffff);
        e.y = int16_t(h3mtest::U32At(h + 2) & 0xffff);
        e.z = int16_t(h3mtest::U32At(h + 4) & 0xffff);
        e.movement = h3mtest::I32At(h + 0x4d);
    }
    e.rng = rngtrace::On() ? rngtrace::ImageState() : 0;
    return e;
}
E2eStep OurStep(const h3::play::GameState& st, int32_t player) {
    E2eStep e;
    if (player < 0 || player > 7) return e;
    e.hero = st.game.players[size_t(player)].currentHero;
    if (e.hero >= 0 && size_t(e.hero) < st.game.heroes.size()) {
        const h3::game::HeroState& h = st.game.heroes[size_t(e.hero)];
        e.x = h.x;
        e.y = h.y;
        e.z = h.z;
        e.movement = h.movement;
    }
    e.rng = rngtrace::On() ? st.game.rng.State() : 0;
    return e;
}
// "" when equal; else the first differing step: its index, the hero and the fields.
std::string CompareSteps(const std::vector<E2eStep>& theirs, const std::vector<E2eStep>& ours) {
    const size_t n = std::min(theirs.size(), ours.size());
    for (size_t i = 0; i < n; ++i) {
        const E2eStep &a = theirs[i], &b = ours[i];
        std::string f;
        auto field = [&f](const char* name, long long x, long long y) {
            if (x != y) f += std::string(f.empty() ? "" : ", ") + name + " " + std::to_string(x) + "/" + std::to_string(y);
        };
        field("hero", a.hero, b.hero);
        field("x", a.x, b.x);
        field("y", a.y, b.y);
        field("z", a.z, b.z);
        field("movement", a.movement, b.movement);
        field("rng", a.rng, b.rng);
        if (!f.empty()) return "step " + std::to_string(i) + " of hero " + std::to_string(a.hero) + ": " + f;
    }
    if (theirs.size() != ours.size())
        return "steps " + std::to_string(theirs.size()) + " vs " + std::to_string(ours.size());
    return {};
}
void __fastcall E2eRadar(void*, void*, int, int, int, int, int) {
    ++g_e2eRadars;
    g_e2eImageSteps.push_back(ImageStep());
}
// AI-10 / AI-13 / AI-19 (re/tasks/ai.md): the whole computer games of E2eGames(false) beyond Diff_E2E_AiDays (null
// name: that test itself). The maps: the test maps (MapSampleMemory() empty) or the generated ones put there.
struct AiGamesMode {
    const char* name = nullptr;
    int days = 0;            // the day limit
    int mapStride = 4;       // the sampled run plays the test maps with (index + mapOffset) % mapStride == 0
    int mapOffset = 0;
    bool untilWon = false;   // a game ends after the day when at most one player still takes turns (AI-13)
    bool plainGoals = false; // no accumulate-resources variant (the generated maps keep their own goals)
    // AI-20: the restart mode - after each day k that is a multiple of restartEvery (and before the last), the game is
    // saved, the process "restarted" on both sides (the state outside the save as a fresh process leaves it:
    // RestartFresh, re/notes/ai-20.md) and the save loaded by both (reload_both.h), rand() seeded alike; the days go on
    // from the load. 0: continuous play.
    int restartEvery = 0;
    // Every computer guesses the grail's place from the first day (Diff_E2E_AiGrail): the grail near a computer's hero,
    // all obelisks visited by everybody, the whole map seen.
    bool grail = false;
};
AiGamesMode g_aiGames;
// Diff_E2E_AiGrail: what the games came to (GrailGame fills it, the day hook counts).
struct GrailCounts {
    int games = 0, guesses = 0, otherAtSize = 0, noneAtSize = 0, guessDays = 0, found = 0;
};
GrailCounts g_grailCounts;
constexpr uint32_t kGameGrail = 0x1f690, kGameObeliskCount = 0x4e3e8;
// The movement of a computer's heroes at the start of its turn in the games without a human: game::nextPlayer gives it
// (the player's heroes, tavern heroes and garrison heroes), and RunDays has no nextPlayer. Without it no hero moves after
// the first day. The image's own hero::getMobility against ours; then ours' records go to the image (SoD_SP keeps two
// more numbers in the hero, nextPlayer's hooks: Diff_NextPlayer and the human games run those in the image).
std::string RefillComputer(uint8_t* g, NewMapGame& game, int32_t p, const h3::game::HeroTables& tables) {
    constexpr ref::Addr kGetMobility = {0x4e5000, 0};  // thiscall hero::getMobility()
    const h3::game::HeroWorld world = h3::map::HeroWorldOf(game, false);
    const h3::map::PlayerState& player = game.players[size_t(p)];
    std::vector<int32_t> ids(player.heroes.begin(), player.heroes.begin() + std::clamp<int>(player.heroCount, 0, 8));
    ids.insert(ids.end(), player.tavernHeroes.begin(), player.tavernHeroes.end());
    for (h3::game::TownState& t : game.towns)
        if (t.owner == p && t.garrisonHero >= 0) ids.push_back(t.garrisonHero);
    for (const int32_t id : ids) {
        if (id < 0 || size_t(id) >= game.heroes.size()) continue;
        h3::game::HeroState& h = game.heroes[size_t(id)];
        const std::optional<int32_t> ours = h3::game::CalcMaxMovement(h, tables, world);
        const int32_t theirs = ref::CallThis<int32_t>(kGetMobility, static_cast<void*>(nmtest::HeroAt(g, int(id))));
        if (!ours || *ours != theirs)
            return "hero " + std::to_string(id) + "'s movement: the image " + std::to_string(theirs) + ", ours " +
                   (ours ? std::to_string(*ours) : "refused");
        h.maxMovement = h.movement = *ours;
        if (!h3::mod::RecordAfterRefill(h, *ours, tables, world)) return "-SoD_SP's movement records";
    }
    for (h3::game::TownState& t : game.towns)
        if (t.owner == p && t.garrisonHero >= 0) game.heroes[size_t(t.garrisonHero)].isSleeping = 0;
    if (!h3::mod::RecordUnownedHeroes(game.heroes, tables, world)) return "-SoD_SP's movement records";
    for (size_t id = 0; id < size_t(h3::game::kHeroCount); ++id)
        nmtest::WriteHero(nmtest::HeroAt(g, int(id)), game.heroes[id]);
    return {};
}
// The start of a grail game on both sides. The guess compares the ground round the grail with the ground the player has
// seen, and HD writes its view's centre into two of its constants (ENG 0x4ce744, 0x4ce762), so the larger the screen the
// farther the compared ground is from the grail: `otherAtSize` counts the guesses that are not the 800x600 ones.
std::string GrailGame(uint8_t* g, h3::play::GameState& st, const h3::adv::PuzzleTables& tables) {
    NewMapGame& game = st.game;
    h3::map::MapBody& body = game.map.map.body;
    const int32_t side = body.size;
    h3::map::DigContext dig;
    dig.objects = &game.map.map.objects;
    dig.heroes = &game.heroes;
    std::mt19937 own(uint32_t(g_grailCounts.games) * 7919u + 0x4ce744u);  // the map's own draws stay as they were
    std::vector<const h3::game::HeroState*> heroes;
    for (int p = 0; p < 8; ++p)
        if (h3::play::TakesTurn(game, p))
            for (int k = 0; k < game.players[size_t(p)].heroCount; ++k)
                if (const int32_t id = game.players[size_t(p)].heroes[size_t(k)];
                    id >= 0 && id < h3::game::kHeroCount && game.heroes[size_t(id)].patrolRadius < 0)  // free to walk
                    heroes.push_back(&game.heroes[size_t(id)]);
    // The board the computer compares starts the view's centre left of and above the grail; a grail nearer to the map's
    // left or top edge is never found on a large screen. Two games in three have it farther in, one anywhere.
    const h3::ui::ScreenLayout layout = h3::ui::Layout();
    constexpr int kShift = 2;  // getPuzzleOrigin's random shift
    const bool inside = g_grailCounts.games % 3 != 2;
    bool placed = false;
    constexpr int kReach = 12, kTries = 8000;
    for (int k = 0; k < kTries && !placed && !heroes.empty(); ++k) {
        const h3::game::HeroState& h = *heroes[own() % heroes.size()];
        const int32_t x = h.x + int32_t(own() % (2 * kReach + 1)) - kReach, y = h.y + int32_t(own() % (2 * kReach + 1)) - kReach;
        if (x < 0 || y < 0 || x >= side || y >= side || h.z < 0) continue;
        if (inside && k < kTries * 3 / 4 && (x < layout.viewCX + kShift || y < layout.viewCY + kShift)) continue;
        if (h3::map::IsDiggable(body.cells[size_t((int64_t(h.z) * side + y) * side + x)], dig) != 1) continue;
        game.grail.x = int16_t(x), game.grail.y = int16_t(y), game.grail.z = uint8_t(h.z), game.grail.present = 1;
        // The guess is off by getPuzzleOrigin's shift of up to 2 cells, always the same for a cell: cells without one
        // first, where the digging hero finds the grail.
        h3::Random shift = game.rng;
        const uint32_t origin = h3::adv::PuzzleOrigin(game, shift, nullptr);
        const uint32_t still = h3::adv::MakePoint(x - h3::ui::ScreenLayout::kBaseCX, y - h3::ui::ScreenLayout::kBaseCY, h.z);
        if (k < kTries * 3 / 4 && (origin & h3::adv::kPointMask) != (still & h3::adv::kPointMask)) continue;
        placed = true;
    }
    if (!placed) return "-no cell for the grail near a computer's hero";
    std::memcpy(g + kGameGrail, &game.grail.x, 2);
    std::memcpy(g + kGameGrail + 2, &game.grail.y, 2);
    g[kGameGrail + 4] = game.grail.z;
    g[kGameGrail + 6] = 1;
    // "Build the grail" anywhere, for the computers too: they want the grail above everything else.
    constexpr uint8_t kVictoryBuildGrail = 4;
    constexpr uint32_t kVictoryType = 0x30, kVictoryForComputers = 0x32, kVictoryPlace = 0x48;
    const std::array<int32_t, 3> anywhere{-1, -1, -1};
    for (uint8_t* header : {game.map.header.raw.data(), g + h3mtest::a::kMapInfo}) {
        header[kVictoryType] = kVictoryBuildGrail;
        header[kVictoryForComputers] = 1;
        std::memcpy(header + kVictoryPlace, anywhere.data(), sizeof anywhere);
    }
    constexpr int kObelisks = 8;
    game.lists.obeliskCount = kObelisks;
    g[kGameObeliskCount] = uint8_t(kObelisks);
    for (int k = 0; k < kObelisks; ++k) game.visits.obelisks[size_t(k)] = 0xff;
    std::memcpy(g + ov::kObelisks, game.visits.obelisks.data(), 48);
    std::fill(body.tileVision.begin(), body.tileVision.end(), uint8_t(0));
    for (size_t c = 0; c + 1 < body.tileVision.size(); c += 2) body.tileVision[c] = 0xff;  // the eight players' bits
    std::memcpy(const_cast<uint8_t*>(h3mtest::Ptr(At<const uint8_t>(h3mtest::a::kTileVision))), body.tileVision.data(),
                body.tileVision.size());
    ++g_grailCounts.games;
    // Our guesses at this size and at the original's, on copies of the numbers' generator.
    for (int p = 0; p < 8; ++p) {
        if (!h3::play::TakesTurn(game, p)) continue;
        std::array<uint32_t, 2> guess{};
        for (int original = 0; original < 2; ++original) {
            h3::adv::PuzzleWorld w;
            w.tables = &tables;
            for (size_t i = 0; i < 48; ++i) w.obeliskVisits[i] = int8_t(game.visits.obelisks[i]);
            std::bitset<48> removed;
            uint32_t seed = 0;
            w.removed = &removed;
            w.lastSeed = &seed;
            h3::Random rng = game.rng;
            if (original) h3::ui::SetLayout(h3::ui::ScreenLayout::kBaseW, h3::ui::ScreenLayout::kBaseH);
            guess[size_t(original)] = h3::adv::AiAttemptPuzzleGuess(p, game, w, rng).value_or(0) & h3::adv::kPointMask;
        }
        h3::ui::SetLayout(layout.w, layout.h);
        ++g_grailCounts.guesses;
        g_grailCounts.otherAtSize += guess[0] != guess[1];
        g_grailCounts.noneAtSize += guess[0] != guess[1] && h3::adv::PointX(guess[0]) < 0;
    }
    return {};
}
int g_aiGamesWon = 0, g_aiGamesDays = 0, g_aiGamesSteps = 0, g_aiGamesRestarts = 0;
// AI-20 (H3_AI20_GLOBALS=1): the image's writable words (.data / .bss) that differ, after a restart's reset and load,
// from their values at the start of the same game, by address: the number of restarts that saw them differ.
std::map<uint32_t, int> g_ai20Globals;
// The image's writable sections (.data, .bss): address and size.
std::vector<std::pair<uint32_t, uint32_t>> Ai20Writable() {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    const auto* base = reinterpret_cast<const uint8_t*>(uintptr_t(0x400000));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return out;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
        if ((sec->Characteristics & IMAGE_SCN_MEM_WRITE) && !(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE))
            out.push_back({0x400000u + sec->VirtualAddress, uint32_t(sec->Misc.VirtualSize) & ~3u});
    return out;
}
std::vector<uint8_t> Ai20Snapshot() {
    std::vector<uint8_t> out;
    for (const auto& r : Ai20Writable()) {
        const auto* p = reinterpret_cast<const uint8_t*>(uintptr_t(r.first));
        out.insert(out.end(), p, p + r.second);
    }
    return out;
}
void Ai20Compare(const std::vector<uint8_t>& start) {
    const std::vector<uint8_t> now = Ai20Snapshot();
    if (now.size() != start.size()) return;
    size_t at = 0;
    for (const auto& r : Ai20Writable()) {
        for (uint32_t k = 0; k < r.second; k += 4)
            if (std::memcmp(&now[at + k], &start[at + k], 4) != 0) ++g_ai20Globals[r.first + k];
        at += r.second;
    }
}
constexpr ref::Addr kE2eStartTurn = {0x4297c0, 0};   // thiscall type_AI_player::startTurn()
constexpr ref::Addr kE2eEndTurn = {0x428dd0, 0};     // thiscall type_AI_player::endTurn()
constexpr ref::Addr kE2ePollSound = {0x4edb20, 0};   // pollSound()
constexpr ref::Addr kE2eBottomView = {0x415d40, 0};  // thiscall advManager::updBottomView(a, b, c)
constexpr ref::Addr kE2eLimitPlayer = {0x699540, 0};
constexpr ref::Addr kE2eComputerBonus = {0x6604f8, 0}, kE2eHumanBonus = {0x6604fc, 0};
constexpr ref::Addr kE2ePerDay = {0x4c7ca0, 0};      // thiscall game::perDay()
constexpr ref::Addr kE2ePerMonth = {0x4c8c00, 0};
constexpr ref::Addr kE2eCompleteDraw = {0x40f7d0, 0};
constexpr ref::Addr kE2eHold = {0x697308, 0};
constexpr ref::Addr kE2eWeekType = {0x6977a0, 0}, kE2eWeekCreature = {0x69844c, 0}, kE2eMonthType = {0x698884, 0},
                    kE2eMonthCreature = {0x697798, 0};
// game::playRecordedEvents at the end of each game (the local player's Replay): its input after each record comes
// from a script shared by both sides (mostly none; now and then a key, a button, a widget message, which stop the
// drawing, or another message, which is processed).
constexpr ref::Addr kE2ePlayRecorded = {0x49d410, 0};    // thiscall game::playRecordedEvents()
constexpr ref::Addr kE2eReplayAvailable = {0x49d6e0, 0};  // thiscall game::replayAvailable() -> u8
constexpr ref::Addr kE2eGetEvent = {0x4ec660, 0};        // thiscall inputManager::getEvent() -> message (hidden return)
constexpr ref::Addr kE2eProcessMessage = {0x4f8640, 0};  // process1WindowsMessage()
constexpr ref::Addr kE2eWalkSpeed = {0x6987a8, 0};       // g_config.m_walkSpeed[0]
std::vector<int32_t> g_replayInput;
size_t g_replayImagePolls = 0;
int g_replayImageProcessed = 0;
int32_t ReplayInput(size_t i) { return i < g_replayInput.size() ? g_replayInput[i] : 0; }
// The key code (message::m_codeX, +4) of each scripted KEY_DOWN: Esc (1) in one of three, another key (0x1c) else.
// Read only by HD.SoD's replay (h3::mod::SodReplay), which stops on Esc alone; the original reads the id only.
int32_t ReplayKey(size_t i) { return ReplayInput(i) == 1 ? (i % 3 == 0 ? 1 : 0x1c) : 0; }
// A type_record_player_death appended to the image's event records (game +0x4e7ac, a vector of pointers) when the
// vector has room: the exe has no recorder for it (a hacked save's record). Its vftable is found by its replay slot
// (the fifth) next to the other records' vftables. nullptr: no room or no vftable.
uint8_t* AppendImageDeathRecord(uint8_t* g, uint8_t player, int8_t dead) {
    static uint32_t vftable = 0;
    if (!vftable) {
        const uint32_t replay = uint32_t(ref::Addr{0x49b710, 0});         // type_record_player_death::replay
        const uint32_t around = uint32_t(ref::Addr{0x63de8c, 0}) & ~3u;   // type_record_move_hero's vftable
        for (uint32_t at = around - 0x200; at < around + 0x400 && !vftable; at += 4)
            if (*reinterpret_cast<const uint32_t*>(uintptr_t(at)) == replay) vftable = at - 0x10;
    }
    uint8_t* vec = g + 0x4e7ac;
    const uint32_t first = h3mtest::U32At(vec + 4), last = h3mtest::U32At(vec + 8), end = h3mtest::U32At(vec + 0xc);
    if (!vftable || !first || last + 4 > end) return nullptr;
    constexpr ref::Addr kImageNew = {0x617492, 0x616532};  // cdecl operator new(size)
    uint8_t* rec = static_cast<uint8_t*>(ref::CallCdecl<void*>(kImageNew, 0xcu));
    std::memset(rec, 0, 0xc);
    nmtest::Put32(rec, vftable);
    rec[4] = player;
    rec[8] = uint8_t(dead);
    nmtest::Put32(reinterpret_cast<uint8_t*>(uintptr_t(last)), uint32_t(uintptr_t(rec)));
    nmtest::Put32(vec + 8, last + 4);
    return rec;
}

// HD's Town Portal questions reduced to the town's name in braces (the text is HD.Ini.Txt's language).
std::vector<std::string> PortalTowns(std::vector<std::string> v) {
    for (std::string& t : v) {
        const size_t a = t.find('{'), b = t.rfind('}');
        if (a != std::string::npos && b != std::string::npos && b > a) t = t.substr(a, b - a + 1);
    }
    return v;
}
// The player byte (+4) of our record at index k (the order of h3::adv::RecordPlayer; H3_HD_REPLAY_BIAS).
inline void SetRecordPlayerByte(h3::map::NewMapGame& game, size_t k, uint8_t v) {
    if (k < game.shroudRecords.size()) {
        game.shroudRecords[k].player = v;
        return;
    }
    k -= game.shroudRecords.size();
    if (k < game.showHeroRecords.size()) {
        game.showHeroRecords[k].currentPlayer = v;
        return;
    }
    h3::map::PlayRecord& r = game.playRecords[k - game.showHeroRecords.size()];
    r.player = v;
    if (r.kind == h3::map::PlayRecord::kShowHero) r.show.currentPlayer = v;
    if (r.kind == h3::map::PlayRecord::kShroud) r.shroud.player = v;
}

void* __fastcall E2eReplayGetEvent(void*, void*, uint32_t* out) {
    std::memset(out, 0, 0x1c);
    out[0] = uint32_t(ReplayInput(g_replayImagePolls));
#ifdef H3_HD_STAND
    out[1] = uint32_t(ReplayKey(g_replayImagePolls));
#endif
    ++g_replayImagePolls;
    return out;
}
void __cdecl E2eReplayProcess() { ++g_replayImageProcessed; }
// The image's turn under a watch (throwcatch::CallGuarded): still going after kEndlessAfterMs, it is broken off with the
// exception kEndlessTurn once it stands in the computers' own code (no lock of the image's heap is held there). Ours'
// limit for the same is a thousand times the same hero in the same state, far less than a second.
constexpr DWORD kEndlessTurn = 0xe0004c50, kEndlessAfterMs = 20000;
int g_e2eEndlessTurns = 0;
void EndlessStop() { RaiseException(kEndlessTurn, 0, 0, nullptr); }
class EndlessWatch {
public:
    EndlessWatch() {
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &turn_, 0, FALSE, DUPLICATE_SAME_ACCESS);
        done_ = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        watch_ = CreateThread(nullptr, 0, &Watch, this, 0, nullptr);
    }
    ~EndlessWatch() {
        SetEvent(done_);
        WaitForSingleObject(watch_, INFINITE);
        for (HANDLE h : {turn_, done_, watch_}) CloseHandle(h);
    }

private:
    static DWORD __stdcall Watch(void* p) {
        EndlessWatch& w = *static_cast<EndlessWatch*>(p);
        // aiMoveHero's neighbourhood and philAI's (ENG).
        constexpr uint32_t kCode[2][2] = {{0x42c000, 0x431000}, {0x526000, 0x529000}};
        DWORD wait = kEndlessAfterMs;
        while (WaitForSingleObject(w.done_, wait) == WAIT_TIMEOUT) {
            wait = 1;
            SuspendThread(w.turn_);
            CONTEXT c{};
            c.ContextFlags = CONTEXT_CONTROL;
            bool stopped = false;
            if (GetThreadContext(w.turn_, &c))
                for (const auto& range : kCode)
                    if (c.Eip >= range[0] && c.Eip < range[1]) {
                        c.Eip = DWORD(uintptr_t(&EndlessStop));
                        c.Esp -= 64;
                        stopped = SetThreadContext(w.turn_, &c) != 0;
                    }
            ResumeThread(w.turn_);
            if (stopped) break;
        }
        return 0;
    }
    HANDLE turn_ = nullptr, done_ = nullptr, watch_ = nullptr;
};
void __fastcall E2eNoSound(void*, void*) {}
void __fastcall E2eNoBottomView(void*, void*, int32_t, int32_t, int32_t) {}
void __fastcall E2eNoDraw(void*, void*, int) {}
// doAI's steps in the image with a rand() after each (ours draws one at the same points): where the turn parts.
std::vector<int> g_e2eProbes;
void __fastcall E2eStartTurn(void* ai, void*) {
    ref::CallThis<void>(kE2eStartTurn, ai);
    g_e2eProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}
void __fastcall E2eTurnVars(void* phil, void*, int32_t player) {
    ref::CallThis<void>(ref::Addr{0x527e40, 0}, phil, player);
    g_e2eProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}
// Before endTurn: the image's game against our copy taken at the same point (after the first round of moves).
std::function<std::string()> g_e2eBeforeEndTurn;
std::string g_e2eMovesDiff;
void __fastcall E2eEndTurn(void* ai, void*) {
    if (g_e2eBeforeEndTurn && g_e2eMovesDiff.empty()) g_e2eMovesDiff = g_e2eBeforeEndTurn();
    ref::CallThis<void>(kE2eEndTurn, ai);
    g_e2eProbes.push_back(ref::CallCdecl<int>(h3mtest::o::kRand));
}

// A local human hero's level-up window in the image (hero::checkLevel): TLevelUpWindow's arguments recorded, doModal
// answering from the scripted stream (the first skill, the second, a timeout, nothing), the destructor a no-op.
constexpr ref::Addr kE2eCheckLevel = {0x4da990, 0};  // thiscall hero::checkLevel()
constexpr ref::Addr kE2eLevelUpCtor = {0x4f8f10, 0};  // thiscall TLevelUpWindow(hero*, primary, icon1, icon2)
constexpr ref::Addr kE2eLevelUpDtor = {0x4f9dc0, 0};  // thiscall TLevelUpWindow::~TLevelUpWindow()
constexpr ref::Addr kE2eDoModal = {0x5ffa20, 0};      // thiscall heroWindow::doModal(fadeIn)
EndGameDialog LevelUpRecord(int32_t primary, int32_t icon1, int32_t icon2) {
    EndGameDialog d;
    d.args = {-110, primary, icon1, icon2, 0, 0, 0, 0, 0, 0, 0};
    return d;
}
int32_t LevelUpAnswer(int32_t a) {
    static const int32_t kAnswers[4] = {h3::game::kLevelUpFirstSkill, h3::game::kLevelUpSecondSkill,
                                        h3::game::kDialogTimeout, 0};
    return kAnswers[uint32_t(a) % 4];
}
void* __fastcall E2eLevelUpCtor(void* self, void*, void*, int32_t primary, int32_t icon1, int32_t icon2) {
    g_image.dialogs.push_back(LevelUpRecord(primary, icon1, icon2));
    return self;
}
void __fastcall E2eLevelUpModal(void*, void*, int) {
    nmtest::Put32(g_windowManager + 0x38, uint32_t(LevelUpAnswer(g_image.Answer())));
}

// The chat line's cheat codes in a human's turn (UI coverage of the adventure map): checkAdvCheatCode GOG 0x402450 run
// by the image on its game with its screen calls recorded at their call sites (updBottomView, redrawAdvScreen, the
// resource display's update, checkEndGame, RemapGraphics / SaturateGraphics; viewPuzzle as the puzzle command's
// ImgViewPuzzle; reseed and the rest run), ours through play::HumanTurn::CheatCode. Compared: the line, the trace of
// the screen calls, the cheater mark, g_buildAllBuildings and the saturated palette's flag (both reset after), then the
// game as after every command.
// Diff_E2E_HumanCheats: the human games with the chat line's cheat codes as two commands in three (E2eCheat).
bool g_cheatsMode = false;
// GF-VIC-02 (Diff_E2E_DeathCountdownAutosave): at the end of each human turn the player's death countdown is set to
// 7, 3, 1, 0, -1 in turn on both sides and g_config.m_autosave flipped every five turns; each autosave's countdowns
// (the image's saveGame stand-in, ours' TurnHooks::autosave) compared at the hand-over.
bool g_countdownMode = false;
std::map<std::string, int> g_countdownStats;
int g_blankCheaterLines = 0;  // oor-close-texts: cheat lines run with genrltxt.txt line 261 empty
int g_towerGrails = 0;  // cov19: ignorance codes with the Grail built in an owned Tower town

namespace e2echeat {
constexpr ref::Addr kCheck = {0x402450, 0};            // checkAdvCheatCode(std::string& in ECX)
constexpr uint32_t kSize = 0x5d3;
constexpr ref::Addr kUpdBottomView = {0x415d40, 0};    // thiscall advManager::updBottomView(3 bytes)
constexpr ref::Addr kRedraw = {0x417380, 0};           // thiscall advManager::redrawAdvScreen(update, ...)
constexpr ref::Addr kResourceUpdate = {0x559170, 0};   // thiscall TResourceDisplay::update(bool, bool)
constexpr ref::Addr kCheckEndGame = {0x4f3370, 0};     // fastcall checkEndGame(forceWin)
constexpr ref::Addr kRemap = {0x55a070, 0};            // cdecl ResourceManager::RemapGraphics()
constexpr ref::Addr kSaturate = {0x55a260, 0};         // cdecl ResourceManager::SaturateGraphics()
constexpr ref::Addr kViewPuzzleE = {0x41a750, 0};      // thiscall advManager::viewPuzzle()
constexpr ref::Addr kStrAssign = {0x404180, 0x404140};  // thiscall H3String::Assign(const char*, size_t)
constexpr ref::Addr kDelete = {0x60b0f0, 0x60a190};     // cdecl operator delete
constexpr ref::Addr kBuildAll = {0x6aaac4, 0}, kSaturated = {0x69e600, 0};  // globals (bytes); GOG 0x6aaa5c, 0x69e5b0
constexpr uint32_t kCheater = 0x1f69c;                  // game::m_isCheater
std::vector<std::string> g_trace;
// Ours g_buildAllBuildings for the whole game (the HumanTurn reads it when a town opens). In Diff_E2E_HumanCheats the
// flag nwczion leaves outlives the cheat on both sides, so later town screens build every eligible building
// (setupExtraStuff, uitest7); in the other human games it is put back after the call.
uint8_t g_buildAllGame = 0;
void __fastcall Bottom(void*, void*, int, int, int) { g_trace.push_back("bottom"); }
void __fastcall Redraw(void*, void*, int, int) { g_trace.push_back("redraw"); }
void __fastcall Resources(void*, void*, int, int) { g_trace.push_back("resources"); }
void __fastcall EndGame(int forceWin) { g_trace.push_back("checkEndGame " + std::to_string(forceWin)); }
void __cdecl Remap() { g_trace.push_back("graphics 0"); }
void __cdecl Saturate() { g_trace.push_back("graphics 1"); }
struct Line {
    const char* name;  // the count's key
    const char* text;
};
// The codes (some in other cases), near misses and other lines.
const Line kLines[] = {
    {"cheat nwctrinity", "nwctrinity"}, {"cheat nwcagents", "NWCAgents"}, {"cheat nwclotsofguns", "nwclotsofguns"},
    {"cheat nwcneo", "nwcneo"}, {"cheat nwcfollowthewhiterabbit", "nwcfollowthewhiterabbit"},
    {"cheat nwcnebuchadnezzar", "nwcNebuchadnezzar"}, {"cheat nwcmorpheus", "nwcmorpheus"},
    {"cheat nwcoracle", "nwcoracle"}, {"cheat nwcwhatisthematrix", "nwcwhatisthematrix"},
    {"cheat nwcignoranceisbliss", "nwcignoranceisbliss"}, {"cheat nwctheconstruct", "NWCTHECONSTRUCT"},
    {"cheat nwcbluepill", "nwcbluepill"}, {"cheat nwcredpill", "nwcredpill"},
    {"cheat nwcthereisnospoon", "nwcthereisnospoon"}, {"cheat nwczion", "nwczion"},
    {"cheat nwcphisherprice", "nwcphisherprice"},
#ifdef H3_HD_STAND
    {"cheat nwctheone", "nwcTheOne"}, {"cheat nwctheone", "nwctheone"},  // HD+'s, with the option HD+.MapRules
#endif
    {"cheat other", "nwcneo "}, {"cheat other", "hello"},
    {"cheat other", "nwczio"}, {"cheat other", ""}, {"cheat other", "nwc\xe0zion"},
};
}  // namespace e2echeat

// One cheat line in both sides (see e2echeat). 0 or kNotReproduced (ours refused: the image not run), or kStop with
// diff set when they differ.
// general: ours genrltxt.txt lines (the HumanTurn's AiData texts), blanked at line 261 with the image's (see below).
int E2eCheat(std::mt19937& script, h3::play::HumanTurn& ht, RecordedWindows& windows, Script& ours, uint8_t* g,
             h3::play::GameState& st, const char*& what, std::string& diff, std::vector<std::string>* general) {
    using namespace e2echeat;
    const size_t n = sizeof kLines / sizeof kLines[0];
    Line l = kLines[script() % 4 == 0 ? n - 5 + script() % 5 : script() % (n - 5)];
    // HD+'s handler compares the line with _stricmp, and an empty string's pointer is null: its runtime ends the
    // process. The chat hands over no empty line.
    if (h3::mod::HdMapRules() && !*l.text) l.text = " ";
    what = l.name;
    if (std::strcmp(l.text, "nwcignoranceisbliss") == 0) {
        // cov19 (its own stream): two in three of the ignorance codes find the Grail (building 26) built in an owned
        // Tower town, on both sides: on the first day resetAllPlayerVisibility opens the whole map to its owner
        // (GOG 0x4c7d9b..0x4c7dfd).
        static test::Stream gq(4409);
        if (gq() % 3 != 0)
            for (size_t ti = 0; ti < st.game.towns.size(); ++ti) {
                h3::game::TownState& t = st.game.towns[ti];
                if (t.type != 2 || t.owner < 0) continue;
                t.built |= h3::game::BuildingBit(26);
                t.builtIncluded |= h3::game::BuildingBit(26);
                nmtest::WriteTown(g, ti, t);
                ++g_towerGrails;
                break;
            }
    }
    uint8_t* buildAll = At<uint8_t>(kBuildAll);
    uint8_t* saturated = At<uint8_t>(kSaturated);
    uint8_t* cheater = g + kCheater;
    const uint8_t buildWas = *buildAll, saturatedWas = *saturated;
    // The flags' both states (nwczion, nwcphisherprice's remap and saturation), alike on both sides.
    *buildAll = uint8_t(script() % 2);
    *saturated = uint8_t(script() % 2);
    uint8_t mySaturated = *saturated;
    uint8_t& myBuild = g_buildAllGame;
    myBuild = *buildAll;
    // Now and then no current hero (the hero codes' arms without one): the player's m_currHeroId -1 on both sides
    // for the call, then back.
    const int32_t cur = st.currentPlayer;
    const int32_t heroWas = cur >= 0 && cur < 8 ? st.game.players[size_t(cur)].currentHero : -1;
    const bool noHero = cur >= 0 && cur < 8 && script() % 5 == 0;
    if (noHero) {
        st.game.players[size_t(cur)].currentHero = -1;
        nmtest::Put32(nmtest::PlayerAt(g, cur) + 4, 0xffffffffu);
    }
    // The line's string as the chat edit may hand it over: unshared, shared with another string (reference count 1)
    // or frozen (0xff): the cheater text's assign takes the inlined std::string's other arms.
    const uint32_t shareMode = script() % 3;
    std::vector<std::string> mine;
    h3::play::HumanTurn::CheatHooks hooks;
    hooks.windows = &windows;
    hooks.buildAllBuildings = &myBuild;
    hooks.saturated = &mySaturated;
    hooks.updateBottomView = [&mine] { mine.push_back("bottom"); };
    hooks.redrawAdvScreen = [&mine] { mine.push_back("redraw"); };
    hooks.updateResourceDisplay = [&mine] { mine.push_back("resources"); };
    hooks.graphics = [&mine](bool on) { mine.push_back(std::string("graphics ") + (on ? "1" : "0")); };
    hooks.checkEndGame = [&mine](int32_t forceWin) {
        mine.push_back("checkEndGame " + std::to_string(forceWin));
        return 0;
    };
    hooks.limitDialog = [&ours](const std::string& text) {
        EndGameDialog d;
        d.text = text;
        d.args = {1, -1, -1, 0x11, 0, -1, 0, -1, 0, -1, 0};
        ours.dialogs.push_back(d);
        ours.Answer();
    };
    // oor-close-texts (its own stream): one line in three with genrltxt.txt line 261 (the cheater text) empty on both
    // sides, as an edited LOD gives it - the image's line pointer (g_generalText's lines vector, +0x20) at an empty
    // string, ours the line cleared; put back after the call. A cheat then assigns an empty text to the line: the
    // inlined assign's _Grow(0) arms by the line's sharing (0x402879 a shared buffer released, 0x4029b1 / 0x4029ba
    // an unshared or frozen one freed by _Tidy(true)).
    static test::Stream blankCheater(0x402879);
    struct BlankCheater {
        uint32_t* line = nullptr;
        uint32_t was = 0;
        std::string* mine = nullptr;
        std::string mineWas;
        ~BlankCheater() {
            if (line) *line = was;
            if (mine) *mine = mineWas;
        }
    } blankLine;
    if (ref::CurrentBuild() == ref::Build::Gog && general && general->size() > 261 && blankCheater() % 3 == 0) {
        static const char kEmpty[4] = {};
        const uint8_t* res = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(0x6a5d5c))));
        uint32_t begin = 0, end = 0;
        if (res) {
            std::memcpy(&begin, res + 0x20, 4);
            std::memcpy(&end, res + 0x24, 4);
        }
        if (begin && (end - begin) / 4 > 261) {
            blankLine.line = reinterpret_cast<uint32_t*>(uintptr_t(begin)) + 261;
            blankLine.was = *blankLine.line;
            *blankLine.line = uint32_t(uintptr_t(kEmpty));
            blankLine.mine = &(*general)[261];
            blankLine.mineWas = *blankLine.mine;
            blankLine.mine->clear();
            ++g_blankCheaterLines;
        }
    }
    std::string myLine = l.text;
    const int v = ht.CheatCode(myLine, hooks);
    if (v == kNotReproduced) {
        *buildAll = myBuild = buildWas;
        *saturated = saturatedWas;
        if (noHero) {
            st.game.players[size_t(cur)].currentHero = heroWas;
            nmtest::Put32(nmtest::PlayerAt(g, cur) + 4, uint32_t(heroWas));
        }
        return v;
    }
    g_trace.clear();
    {
        std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
        const auto all = [&patches](ref::Addr target, const void* thunk) {
            for (;;) {  // every call to the target (a patched call no longer leads there)
                auto p = std::make_unique<nmtest::CallPatch>(kCheck, target, 0, kSize, thunk);
                if (!p->Ok()) break;
                patches.push_back(std::move(p));
            }
        };
        all(kUpdBottomView, reinterpret_cast<const void*>(&Bottom));
        all(kRedraw, reinterpret_cast<const void*>(&Redraw));
        all(kResourceUpdate, reinterpret_cast<const void*>(&Resources));
        all(kCheckEndGame, reinterpret_cast<const void*>(&EndGame));
        all(kRemap, reinterpret_cast<const void*>(&Remap));
        all(kSaturate, reinterpret_cast<const void*>(&Saturate));
        all(kViewPuzzleE, reinterpret_cast<const void*>(&ImgViewPuzzle));
        alignas(4) uint8_t str[16] = {};
        ref::CallThis<void*>(kStrAssign, static_cast<void*>(str), l.text, unsigned(std::strlen(l.text)));
        uint32_t before = 0;
        std::memcpy(&before, str + 4, 4);
        // A buffer the chat edit's string kept from a longer line (its capacity, +0x0c, above 31): the assign of the
        // cheater text then frees it and allocates anew (_Tidy, _Grow) without writing into it.
        if (before && shareMode == 0 && script() % 2 == 0) nmtest::Put32(str + 0xc, 32 + script() % 32);
        if (before && shareMode != 0) reinterpret_cast<uint8_t*>(uintptr_t(before))[-1] = shareMode == 1 ? 1 : 0xff;
        const bool ran = Guarded([&] { ref::CallFast<void>(kCheck, static_cast<void*>(str)); });
        const std::string refLine = h3mtest::VcStr(str);
        uint32_t buf = 0;
        std::memcpy(&buf, str + 4, 4);
        // The line's buffer given back, and the old one if it was the "other string's" (a shared or frozen line: the
        // image's _Tidy only lowered its count). An unshared old buffer the assign replaced was freed by the image
        // itself (_Grow's _Tidy(true)): freeing it again was a double free that broke the image's small-block heap
        // (cov13: a list counted in one group too many, then __sbh_alloc_block faulting at 0x6214b6 maps later).
        // oor-close-siege: a frozen line (0xff) is the image's to free as well. VC6's _Grow treats a frozen buffer as
        // unshared: an assign that trims - an empty cheater text (a blank genrltxt.txt), or a longer one past the
        // capacity - frees it in _Tidy(true); one that fits writes into it (buf == before). Only a shared line (count
        // 1, lowered by the image) is left for us to free.
        if (buf) ref::CallCdecl<void>(kDelete, reinterpret_cast<void*>(uintptr_t(buf - 1)));
        if (before && before != buf && shareMode == 1)
            ref::CallCdecl<void>(kDelete, reinterpret_cast<void*>(uintptr_t(before - 1)));
        if (!ran) diff = "checkAdvCheatCode faulted in the image";
        else if (refLine != myLine) diff = "the line: '" + refLine + "' vs '" + myLine + "'";
    }
    if (diff.empty() && g_trace != mine) {
        diff = "the screen calls:";
        for (const std::string& t : g_trace) diff += " " + t;
        diff += " / ours:";
        for (const std::string& t : mine) diff += " " + t;
    }
    if (diff.empty() && *buildAll != myBuild) diff = "g_buildAllBuildings";
    if (diff.empty() && *saturated != mySaturated) diff = "the saturated palette's flag";
    if (diff.empty() && (*cheater != 0) != (st.rest.cheater != 0)) diff = "the cheater mark";
    if (!g_cheatsMode) *buildAll = myBuild = buildWas;
    *saturated = saturatedWas;
    if (noHero) {
        st.game.players[size_t(cur)].currentHero = heroWas;
        nmtest::Put32(nmtest::PlayerAt(g, cur) + 4, uint32_t(heroWas));
    }
    if (!diff.empty()) return h3::play::kStop;
    return v;
}

// The Windows menu's commands in a human's turn (menubar): handleAppSpecificMenuCommands GOG 0x4f4350 run by the image
// on its game with its screen calls recorded at their call sites (updBottomView, updateRadar, completeDraw,
// updateScreen, the adventure window's updateResourceDisplay, checkEndGame) and its USER32 calls (CheckMenuItem,
// PostMessageA) through its imports; reseed, setVisibility, giveArmy, setSS, giveArtifact, isWieldingArtifact and
// addSpell run. Ours through play::HumanTurn::MenuCommand. Compared: the result, the trace, the cheater mark,
// m_debugViewAll and the idle combat manager's no-spell-limit flag (both put back after), then the game as after every
// command. The combat arms that draw or kill (0xb799..0xb79d) are Diff_CombatStart's. In Diff_E2E_HumanCheats, one
// cheat command in three.
namespace e2emenu {
constexpr ref::Addr kHandle = {0x4f49e0, 0};           // fastcall handleAppSpecificMenuCommands(idItem)
constexpr uint32_t kSize = 0x74c;
constexpr ref::Addr kUpdateRadar = {0x4136f0, 0};      // thiscall advManager::updateRadar(5 args)
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0};     // thiscall advManager::completeDraw(int)
constexpr ref::Addr kUpdateScreen = {0x40f1d0, 0};     // thiscall advManager::updateScreen(int, int)
constexpr ref::Addr kResourceDisplay = {0x403f00, 0};  // thiscall TAdventureMapWindow::updateResourceDisplay(int, int)
std::vector<std::string> g_calls;
void __fastcall Radar(void*, void*, int a, int b, int c, int d, int e) {
    g_calls.push_back("updateRadar " + std::to_string(a) + std::to_string(b) + std::to_string(c) + std::to_string(d) +
                      std::to_string(e));
}
void __fastcall Complete(void*, void*, int a) { g_calls.push_back("completeDraw " + std::to_string(a)); }
void __fastcall Screen(void*, void*, int a, int b) {
    g_calls.push_back("updateScreen " + std::to_string(a) + std::to_string(b));
}
void __fastcall Resources(void*, void*, int a, int b) {
    g_calls.push_back("resources " + std::to_string(a) + std::to_string(b));
}
void __fastcall Bottom(void*, void*, int a, int b, int c) {
    g_calls.push_back("bottom " + std::to_string(a) + std::to_string(b) + std::to_string(c));
}
void __fastcall EndGame(int forceWin) { g_calls.push_back("checkEndGame " + std::to_string(forceWin)); }
DWORD WINAPI Check(HMENU, UINT id, UINT flags) {
    g_calls.push_back("CheckMenuItem " + std::to_string(id) + " " + std::to_string(flags));
    return 0;
}
BOOL WINAPI Post(HWND, UINT msg, WPARAM wp, LPARAM lp) {
    g_calls.push_back("PostMessage " + std::to_string(msg) + " " + std::to_string(wp) + " " + std::to_string(lp));
    return TRUE;
}
// exit / victory, defeat / view all, no spell limit / reveal / movement, resources / army / skill, artifact / spells
int g_counts[8] = {};
int g_inBattle = 0;  // the skill and spell arms on the combat manager's hero
}  // namespace e2emenu

// One menu command in both sides (see e2emenu). 0 or kNotReproduced (ours refused: the image not run), or kStop with
// diff set when they differ.
int E2eMenu(std::mt19937& script, h3::play::HumanTurn& ht, uint8_t* g, h3::play::GameState& st, const char*& what,
            std::string& diff) {
    using namespace e2emenu;
    int32_t id = 0;
    switch (script() % 12) {
    case 0: id = script() % 4 == 0 ? 0x9ccc : (script() % 2 ? 0x9c7b : 0x9c7c); break;
    case 1: id = script() % 2 ? 0x9c7e : 0xb798; break;
    case 2: id = 0x9ccd; break;
    case 3: id = script() % 2 ? 0x9cce : 0x9cd0; break;
    case 4:
    case 5: id = int32_t(0xa028 + script() % 0x91); break;
    case 6: id = int32_t(0xa410 + script() % 0x70); break;
    case 7:
    case 8: id = int32_t(0xafc8 + script() % 0x90); break;
    case 9:
    case 10: id = int32_t(0xb3b0 + (script() % 4 == 0 ? script() % 0x65 : script() % 10)); break;
    default: {
        static const int32_t kOther[] = {0x9c7d, 0x9ccf, 0x1234, 0xb79e, 0xa0b9, 0xb058, 0xb415, 0xa480};
        id = kOther[script() % (sizeof kOther / sizeof kOther[0])];
    }
    }
    const int kind = id == 0x9ccc ? 0 : id < 0x9c7e ? 1 : id == 0x9c7e || id == 0xb798 ? 2 : id == 0x9ccd ? 3 :
                     id < 0xa028 ? 4 : id < 0xa410 ? 5 : id < 0xb3b0 ? 6 : 7;
    static const char* const kWhat[] = {"menu exit", "menu victory or defeat", "menu toggle", "menu reveal",
                                        "menu movement or resources", "menu army", "menu skill or artifact", "menu spells"};
    what = kWhat[kind];
    uint8_t* adv = aiturn::ImageAdv();
    if (*At<uint32_t>(hb::kCombatManager) == 0) {  // g_combatManager: always there in the game
        g_standInCombatManager.assign(0x14000, 0);
        *At<uint32_t>(hb::kCombatManager) = uint32_t(uintptr_t(g_standInCombatManager.data()));
    }
    uint8_t* cm = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(hb::kCombatManager)));
    const uint32_t cmStatus = h3mtest::U32At(cm + 0x34), cmSide = h3mtest::U32At(cm + 0x132c0);
    const uint32_t cmHeroes[2] = {h3mtest::U32At(cm + 0x53cc), h3mtest::U32At(cm + 0x53d0)};
    nmtest::Put32(cm + 0x34, 0);  // not in a battle
    // The skill and spell arms take the combat manager's hero of the acting side when it is active: one in two of them
    // as during a battle (status 1, a side, one of the game's heroes on it, none on the other).
    int32_t combatHero = -1, combatSide = 0;
    if (((id >= 0xa410 && id < 0xa480) || (id >= 0xb3b0 && id < 0xb415)) && script() % 2 == 0 && !st.game.heroes.empty()) {
        combatHero = int32_t(script() % st.game.heroes.size());
        combatSide = int32_t(script() % 2);
        nmtest::Put32(cm + 0x34, 1);
        nmtest::Put32(cm + 0x132c0, uint32_t(combatSide));
        nmtest::Put32(cm + 0x53cc + 4 * uint32_t(combatSide), uint32_t(uintptr_t(g + 0x21620 + size_t(combatHero) * 0x492)));
        nmtest::Put32(cm + 0x53cc + 4 * uint32_t(1 - combatSide), 0);
    }
    const auto restoreCombat = [&] {
        nmtest::Put32(cm + 0x34, cmStatus);
        nmtest::Put32(cm + 0x132c0, cmSide);
        nmtest::Put32(cm + 0x53cc, cmHeroes[0]);
        nmtest::Put32(cm + 0x53d0, cmHeroes[1]);
    };
    const uint8_t viewAllWas = adv[0x3d], noLimitWas = cm[0x13d74];
    uint8_t* cheater = g + 0x1f69c;
    // Ours.
    g_calls.clear();
    h3::adv::MenuCheatWorld w;
    uint8_t viewAll = viewAllWas, flags[3] = {noLimitWas, cm[0x13d75], cm[0x13d76]};
    int32_t background = 0;
    w.viewAll = &viewAll;
    w.combatDebugFlags = flags;
    w.combatBackgroundDrawn = &background;
    if (combatHero >= 0) {
        w.combatActive = true;
        w.combatSide = combatSide;
        w.combatHeroes[size_t(combatSide)] = &st.game.heroes[size_t(combatHero)];
        ++g_inBattle;
    }
    w.postClose = [] { Post(nullptr, WM_CLOSE, 0, 0); };
    w.checkMenuItem = [](uint32_t item, uint32_t f) { Check(nullptr, item, f); };
    w.checkEndGame = [](int32_t forceWin) {
        EndGame(forceWin);
        return 0;
    };
    w.updateRadar = [] { Radar(nullptr, nullptr, 1, 1, 0, 0, 0); };
    w.completeDraw = [] { Complete(nullptr, nullptr, 0); };
    w.updateScreen = [] { Screen(nullptr, nullptr, 0, 0); };
    w.updateBottomView = [] { Bottom(nullptr, nullptr, 1, 1, 1); };
    if (h3mtest::U32At(adv + 0x44)) w.updateResourceDisplay = [] { Resources(nullptr, nullptr, 1, 1); };
    int32_t mine = -1;
    const int v = ht.MenuCommand(id, w, &mine);
    const std::vector<std::string> myCalls = g_calls;
    if (v == kNotReproduced) {
        restoreCombat();
        return v;
    }
    ++g_counts[kind];
    g_calls.clear();
    int imageResult = -1;
    {
        std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
        const auto all = [&patches](ref::Addr target, const void* thunk) {
            for (;;) {
                auto p = std::make_unique<nmtest::CallPatch>(kHandle, target, 0, kSize, thunk);
                if (!p->Ok()) break;
                patches.push_back(std::move(p));
            }
        };
        all(kUpdateRadar, reinterpret_cast<const void*>(&Radar));
        all(kCompleteDraw, reinterpret_cast<const void*>(&Complete));
        all(kUpdateScreen, reinterpret_cast<const void*>(&Screen));
        all(kResourceDisplay, reinterpret_cast<const void*>(&Resources));
        all(e2echeat::kUpdBottomView, reinterpret_cast<const void*>(&Bottom));
        all(e2echeat::kCheckEndGame, reinterpret_cast<const void*>(&EndGame));
        HMODULE user32 = GetModuleHandleA("user32.dll");
        const void* realCheck = reinterpret_cast<const void*>(GetProcAddress(user32, "CheckMenuItem"));
        const void* realPost = reinterpret_cast<const void*>(GetProcAddress(user32, "PostMessageA"));
        ref::HookImport("USER32.dll", "CheckMenuItem", reinterpret_cast<const void*>(&Check));
        ref::HookImport("USER32.dll", "PostMessageA", reinterpret_cast<const void*>(&Post));
        const bool ran = Guarded([&] { imageResult = ref::CallFast<int>(kHandle, id); });
        ref::HookImport("USER32.dll", "CheckMenuItem", realCheck);
        ref::HookImport("USER32.dll", "PostMessageA", realPost);
        if (!ran) diff = "handleAppSpecificMenuCommands faulted in the image";
    }
    if (diff.empty() && imageResult != mine)
        diff = "the result " + std::to_string(imageResult) + " vs " + std::to_string(mine);
    if (diff.empty() && g_calls != myCalls) {
        diff = "the calls:";
        for (const std::string& t : g_calls) diff += " [" + t + "]";
        diff += " / ours:";
        for (const std::string& t : myCalls) diff += " [" + t + "]";
    }
    if (diff.empty() && adv[0x3d] != viewAll) diff = "m_debugViewAll";
    if (diff.empty() && cm[0x13d74] != flags[0]) diff = "the combat manager's no-spell-limit flag";
    if (diff.empty() && (*cheater != 0) != (st.rest.cheater != 0)) diff = "the cheater mark";
    adv[0x3d] = viewAllWas;
    cm[0x13d74] = noLimitWas;
    restoreCombat();
    if (!diff.empty()) return h3::play::kStop;
    return v;
}


int E2eDays() {
    const char* e = std::getenv("H3_E2E_DAYS");
    if (e && *e) return std::atoi(e);
    return test::Full() ? 7 : 3;
}

}  // namespace

// Diff_E2E_HumanDays (the human turn block): the same games with some living players human and local on both sides
// (each one in three, at least one) and the game loop as the original runs it (h3/play/next_player.h): the first human
// starts (setupFirstPlayer, doNewTurn), each player's turn is followed by game::nextPlayer - the image's own on its game
// object, ours on the shared state (the end-of-turn checks, the next player with perDay after the last computer, the
// new turn's movement, events and messages) - compared after each nextPlayer (the dialogs, the current player, the
// context, the game) and saved after each day. A human's turn ends at once so far.
// Diff_E2E_HumanSpells (spells): the same human games on another quarter of the maps, two days, with the adventure
// spells as the command: before each command the current hero learns every adventure spell (0..9) and gets its mana,
// movement, casts of Dimension Door and the levels of the Air, Water and Earth schools drawn with their boundaries
// (the spells' costs and movement limits, the mastery limits, out-of-range values a hacked save can hold), both sides
// alike; three commands in four are the spell button.
// probeMode: the crash probes' test (Diff_E2E_HumanCrashProbes): every sampled map, one day, a probe
// on every map (the kinds in turn, see probeKind).
// nextPlayer's network arms (Diff_E2E_NetDays): the human games of Diff_E2E_HumanDays with some humans at another
// machine (human, not local; their turns are empty here: the other machine plays them and the game comes back). The
// hand-overs run with g_remoteOn on both sides (ours: TurnData / AiData::remoteOn, only for NextPlayer); the image's
// transmitRemoteData GOG 0x5545f0 (CTurnUpdateMsg, the victory checks' messages: their bytes), game::transmitSaveGame
// GOG 0x4cafd0 (the arguments; the result scripted: sent, not sent, or not sent with g_playerDrop set - the turn is
// handed on again) and nextPlayer's updateRadar call are trapped and recorded as ours are; g_thisNetGotAdventureControl,
// g_playerDrop and g_playerTurn compared after each hand-over. Adventure control starts off on both sides (the map
// changes of sendMapChange are not this test's). One game in three gets a time limit of a few days (the loss
// condition: checkForTimeLimitExpired and checkEndGame after perDay).
namespace nn {
constexpr ref::Addr kTransmit = {0x5549e0, 0}, kTransmitSaveGame = {0x4cac90, 0}, kUpdateRadar = {0x4136f0, 0};
constexpr ref::Addr kRemoteOn = {0x69959c, 0}, kAdvControl = {0x6977d8, 0}, kPlayerDrop = {0x69d85d, 0};
constexpr ref::Addr kPlayerTurn = {0x69d860, 0}, kNextPlayer = {0x4c6ca0, 0};
constexpr uint32_t kRadarCall = 0x70c;  // nextPlayer + 0x70c: updateRadar(1, 1, 0, 0, 0) after the transfer
constexpr ref::Addr kRemoteCleanup_ = {0x5548a0, 0};  // remoteCleanup GOG 0x5544b0 (trapped: nn::ImgRemoteCleanup)
std::vector<std::string> g_image, g_ours;
struct Save {
    int32_t result = 1;
    uint8_t drop = 0;
};
// The transfers' results of a hand-over: drawn by the side that asks first (the image's nextPlayer runs before ours when our
// rumour needs its frame, imageNextPlayer), taken by both in the same order.
std::vector<Save> g_saves;
size_t g_saveAt = 0, g_ourSaveAt = 0;
Save TakeSave(size_t& at);
int g_turnUpdates = 0, g_transfers = 0, g_retries = 0, g_failedSends = 0, g_victoryMessages = 0, g_timeLimits = 0;
int g_timeLimitsHit = 0;  // hand-overs after the time limit expired
int g_movedSeats = 0, g_movedSeatsRefused = 0, g_movedSeatExits = 0;  // OORR-Q7-6a: the moved-seat first turns compared / refused

int __fastcall ImgTransmit(const uint8_t* msg, int32_t toWho, int32_t compress, int32_t guaranteed) {
    std::vector<uint8_t> m(msg, msg + h3mtest::U32At(msg + 0xc));
    // CMCDeadHero (0x423, 0x1c bytes; OORR-Q7-6a: playerDead's heroes): the location at +0x18 is a packed dword
    // (x:10, y:10 at 16, z:4 at 26) built on the stack: the other bits are the stack's (as in a save's hero
    // positions), not the message's; ours sends them 0.
    if (m.size() == 0x1c && h3mtest::U32At(m.data() + 8) == 0x423) {
        const uint32_t packed = h3mtest::U32At(m.data() + 0x18) & 0x3fff03ffu;
        std::memcpy(m.data() + 0x18, &packed, 4);
    }
    // CMCClaimShipYard (0x420, 0x1c bytes; playerDead's shipyards): the point at +0x14 is the same packed dword
    // built on the stack (its unused bits the stack's); ours sends them 0.
    if (m.size() == 0x1c && h3mtest::U32At(m.data() + 8) == 0x420) {
        const uint32_t packed = h3mtest::U32At(m.data() + 0x14) & 0x3fff03ffu;
        std::memcpy(m.data() + 0x14, &packed, 4);
    }
    // CMCClaimMine (0x41c, 0x1c bytes; playerDead's mines): the id is a char at +0x14 with three padding bytes the
    // stack leaves; ours writes it sign-extended (SendClaim): the padding is taken as that.
    if (m.size() == 0x1c && h3mtest::U32At(m.data() + 8) == 0x41c)
        std::memset(m.data() + 0x15, (m[0x14] & 0x80) ? 0xff : 0, 3);
    g_image.push_back("transmit to " + std::to_string(toWho) + " " + std::to_string(compress & 0xff) +
                      std::to_string(guaranteed & 0xff) + " " + nb::Hex(m.data(), m.size()));
    return 1;
}
int __fastcall ImgTransmitSaveGame(void*, void*, int32_t toWho, int32_t a, int32_t b, int32_t makeOrig) {
    g_image.push_back("save to " + std::to_string(toWho) + " " + std::to_string(a & 0xff) + std::to_string(b & 0xff) +
                      " orig " + std::to_string(makeOrig & 0xff));
    const Save s = TakeSave(g_saveAt);
    if (s.drop) *At<uint8_t>(kPlayerDrop) = 1;
    return s.result;
}
void __fastcall ImgUpdateRadar(void*, void*, int32_t, int32_t, int32_t, int32_t, int32_t) { g_image.push_back("radar"); }
// L2B-B03: nextPlayer's setNoDialogMenus(0) in the computer's arm (+0x575), setNoDialogMenus(1) and inputManager::flush
// first in a local human's (+0x735, +0x740), recorded with the network calls (ours: TurnHooks::noDialogMenus,
// flushInput).
constexpr ref::Addr kSetNoDialogMenus = {0x4f8870, 0}, kInputFlush = {0x4ec640, 0};
constexpr uint32_t kMenusComputerCall = 0x575, kMenusHumanCall = 0x735, kFlushCall = 0x740;
void __fastcall ImgNoDialogMenus(int32_t on) { g_image.push_back("menus " + std::to_string(on)); }
void __fastcall ImgFlush(void*) { g_image.push_back("flush"); }

void ImgRemoteCleanup();
void AddPatches(Patches& p) {
    p.Entry(kRemoteCleanup_, reinterpret_cast<const void*>(&ImgRemoteCleanup));
    p.Entry(kTransmit, reinterpret_cast<const void*>(&ImgTransmit));
    p.Entry(kTransmitSaveGame, reinterpret_cast<const void*>(&ImgTransmitSaveGame));
    p.Add(kNextPlayer, kUpdateRadar, kRadarCall, kRadarCall + 5, reinterpret_cast<const void*>(&ImgUpdateRadar));
    p.Add(kNextPlayer, kSetNoDialogMenus, kMenusComputerCall, kMenusComputerCall + 5,
          reinterpret_cast<const void*>(&ImgNoDialogMenus));
    p.Add(kNextPlayer, kSetNoDialogMenus, kMenusHumanCall, kMenusHumanCall + 5,
          reinterpret_cast<const void*>(&ImgNoDialogMenus));
    p.Add(kNextPlayer, kInputFlush, kFlushCall, kFlushCall + 5, reinterpret_cast<const void*>(&ImgFlush));
}

std::mt19937* g_saveRng = nullptr;  // Ours::rng of the running game
Save TakeSave(size_t& at) {
    if (at >= g_saves.size()) {
        Save s;
        const uint32_t k = g_saveRng ? (*g_saveRng)() % 10 : 9;
        if (k == 0) {
            s.result = 0;
            s.drop = 1;
            ++g_retries;
        } else if (k == 1) {
            s.result = 0;
            ++g_failedSends;
        }
        // A drop again right after a drop's retry: the stand keeps it from looping.
        if (s.drop && !g_saves.empty() && g_saves.back().drop) s.drop = 0;
        g_saves.push_back(s);
    }
    return g_saves[at++];
}

// Ours (TurnHooks and AiData's victory messages) and the flags.
struct Ours {
    int32_t adventureControl = 0, playerTurn = 0;
    uint8_t playerDrop = 0;
    std::mt19937 rng;
    ~Ours() {
        if (g_saveRng == &rng) g_saveRng = nullptr;
    }
    void Wire(h3::play::TurnHooks& tt, h3::play::AiData& data) {
        g_saveRng = &rng;
        tt.adventureControl = &adventureControl;
        tt.playerDrop = &playerDrop;
        tt.playerTurn = &playerTurn;
        tt.netTurnUpdate = [](int32_t pos) {
            ++g_turnUpdates;
            h3::net::MsgPlayerPos m{h3::net::NetMsg(h3::net::kRsTurnUpdate, sizeof(h3::net::MsgPlayerPos)), pos};
            g_ours.push_back("transmit to 127 01 " +
                             nb::Hex(reinterpret_cast<const uint8_t*>(&m), sizeof(h3::net::MsgPlayerPos)));
        };
        tt.transmitSaveGame = [this](int32_t toWho, bool makeOrig) {
            ++g_transfers;
            g_ours.push_back("save to " + std::to_string(toWho) + " 01 orig " + std::to_string(int(makeOrig)));
            const Save s = TakeSave(g_ourSaveAt);
            if (s.drop) playerDrop = 1;
            return s.result;
        };
        tt.updateRadar = [] { g_ours.push_back("radar"); };
        tt.noDialogMenus = [](int32_t on) { g_ours.push_back("menus " + std::to_string(on)); };
        tt.flushInput = [] { g_ours.push_back("flush"); };
        data.victoryNet.transmit = [](const std::vector<uint8_t>& msg, int32_t toWho) {
            ++g_victoryMessages;
            g_ours.push_back("transmit to " + std::to_string(toWho) + " 01 " + nb::Hex(msg.data(), msg.size()));
        };
    }
};
void Reset() {
    g_image.clear();
    g_ours.clear();
    g_saves.clear();
    g_saveAt = g_ourSaveAt = 0;
}

// OORR-Q7-6a: handleRemoteDeadPlayerExit's remoteCleanup GOG 0x5544b0 in the image: recorded, and its globals as
// RemoteCleanupNet leaves them with no DirectPlay object (g_gameMode, g_mpNetProtocol, g_remoteOn 0; the chat's clear
// is the host's). The moved-seat arm puts g_gameMode and g_mpNetProtocol back after its compare.
constexpr ref::Addr kGameMode = {0x69d854, 0}, kMpNetProtocol = {0x698a40, 0};  // g_gameMode, g_mpNetProtocol
void ImgRemoteCleanup() {
    g_image.push_back("remoteCleanup");
    *At<uint8_t>(kGameMode) = 0;
    *At<int32_t>(kMpNetProtocol) = 0;
    *At<int32_t>(kRemoteOn) = 0;
}

// Ours: h3::net::HandleRemoteDeadPlayerExit's host over the stand's state - the dead message and the save transfer
// recorded as the image's traps record them (the transfer's scripted result: sent), remoteCleanup's chat clear as its
// record, hero::getMobility on the game's own heroes, the towns' garrison heroes.
class SeatHost : public nettest::StubNetGameHost {
public:
    SeatHost(NewMapGame& g, const h3::game::HeroTables& t) : g_(g), t_(t) {}
    int32_t Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) override {
        const uint8_t* b = reinterpret_cast<const uint8_t*>(msg);
        g_ours.push_back("transmit to " + std::to_string(toWho) + " " + std::to_string(int(compress)) +
                         std::to_string(int(guaranteed)) + " " + nb::Hex(b, h3mtest::U32At(b + 0xc)));
        return 1;
    }
    bool TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) override {
        g_ours.push_back("save to " + std::to_string(toWho) + " " + std::to_string(thisPlayerDead & 0xff) +
                         std::to_string(int(inGame)) + " orig " + std::to_string(int(makeOrig)));
        g_saves.push_back(Save{});
        return true;
    }
    void ClearChat() override { g_ours.push_back("remoteCleanup"); }
    int32_t HeroMobility(int32_t hero) override {
        if (hero < 0 || size_t(hero) >= g_.heroes.size()) return refused_ = true, 0;
        const std::optional<int32_t> m = h3::game::CalcMaxMovement(g_.heroes[size_t(hero)], t_, h3::map::HeroWorldOf(g_, false));
        if (!m) refused_ = true;
        return m.value_or(0);
    }
    void ResetHeroMobility(int32_t hero, bool wake) override {
        if (hero < 0 || size_t(hero) >= g_.heroes.size()) {
            refused_ = true;
            return;
        }
        h3::game::HeroState& h = g_.heroes[size_t(hero)];
        const std::optional<int32_t> m = h3::game::CalcMaxMovement(h, t_, h3::map::HeroWorldOf(g_, false));
        if (!m) {
            refused_ = true;
            return;
        }
        h.maxMovement = h.movement = *m;
        if (wake) h.isSleeping = 0;
    }
    int32_t TownGarrisonHero(int32_t town) override {
        if (town < 0 || size_t(town) >= g_.towns.size()) return refused_ = true, -1;
        return g_.towns[size_t(town)].garrisonHero;
    }
    bool refused_ = false;

private:
    NewMapGame& g_;
    const h3::game::HeroTables& t_;
};
std::string Compare(const Ours& o, const uint8_t* g, const NewMapGame& game) {
    // The loss condition's result (checkForTimeLimitExpired's recordLoss: m_lost, m_loser).
    for (size_t k : {size_t(0x9e), size_t(0x9f)})
        if (g[0x1f86c + k] != game.map.header.U8(k))
            return "the loss condition +" + std::to_string(k) + " " + std::to_string(g[0x1f86c + k]) + "/" +
                   std::to_string(game.map.header.U8(k));
    if (g[0x1f86c + 0x9e]) ++g_timeLimitsHit;
    if (g_image != g_ours) {
        std::string d = "network calls:";
        for (const auto& l : g_image) d += " [" + l.substr(0, 120) + "]";
        d += " vs";
        for (const auto& l : g_ours) d += " [" + l.substr(0, 120) + "]";
        return d;
    }
    if (*At<int32_t>(kAdvControl) != o.adventureControl) return "g_thisNetGotAdventureControl";
    if (*At<uint8_t>(kPlayerDrop) != o.playerDrop) return "g_playerDrop";
    if (*At<int32_t>(kPlayerTurn) != o.playerTurn)
        return "g_playerTurn " + std::to_string(*At<int32_t>(kPlayerTurn)) + " / " + std::to_string(o.playerTurn);
    return {};
}
}  // namespace nn

// Diff_E2E_OorPlayer (the overlaid player, re/notes/oor-player.md; h3/map/overlaid_player.h): a hacked hot-seat save's
// current player outside 0..7 makes the original use g_currentPlayer = &m_players[v], a playerData laid over the game
// object (players 9..514 over the hero records). State injection after the first human's doNewTurn of a hot-seat game:
// the current player set to v on both sides (g_netLocalGamePos, g_currentPlayer, g_curPlayerBit with x86's masked
// shift), then
//  1. the "player's turn" text: playerData::getName of the record into genrltxt 14 (ours: RecordTurnText);
//  2. doNewTurn of v: a computer's checkForTimeEvent / checkForTownEvent (their isHuman guards GOG 0x4cd993, 0x4cda9c
//     read player 0), a remote human's nothing (a local human's turn over the record: ours refuses);
//  3. nextPlayer from v (to v + 1 past 7: the recruits' flags, the death countdown, deactivateCurrTown / Hero over the
//     record, the next record's heroes' movement, the computer's or the human's arm and its doNewTurn), one probe in
//     three with g_remoteOn (the network arm's isHuman guard GOG 0x4c7594; the transfers recorded as Diff_E2E_NetDays'),
// each compared like a hand-over (the whole game, the dialogs, the context, the globals, the network calls). Ours runs
// first: where ours refuses (an unknown byte - the m_towns vector, a hero's biography string, the bytes past the heroes
// -, a hero id outside the heroes, a local human's turn over the record) the image is not run (its writes would land
// outside the game object or read unknown memory) and our state goes back to before the step (the image's is as it
// was): the next value goes on from there. The values go in turn over the maps, oor::kPerMap a map.
namespace oor {
constexpr ref::Addr kGetName = {0x4baa70, 0};    // thiscall playerData::getName() -> char* (GOG 0x4badb0)
constexpr ref::Addr kPlayerBit = {0x69cd10, 0};  // g_curPlayerBit (u8; GOG 0x69ccc4)
constexpr int kPerMap = 16;
}  // namespace oor

template <class Dc, class Data, class Compare>
std::string OorProbes(uint8_t* g, h3::play::GameState& st, Dc& dc, h3::play::TurnData& td, Data& data,
                      h3::play::AiSession& session, h3::play::AiTurnHooks& th, h3::play::TurnHooks& tt, Script& ours,
                      nn::Ours& netOurs, Compare& compare, int& next, std::map<std::string, int>& stats,
                      std::array<uint8_t, 256>& values, const std::function<void()>& dropAutosaves) {
    (void)ours;
    *At<int32_t>(nn::kAdvControl) = 0;
    *At<uint8_t>(nn::kPlayerDrop) = 0;
    *At<int32_t>(nn::kPlayerTurn) = 0;
    netOurs.adventureControl = 0;
    netOurs.playerDrop = 0;
    netOurs.playerTurn = 0;
    netOurs.rng.seed(uint32_t(next) * 7919u + 3u);
    // Our side before a step, put back when ours refuses it (the image did not run it).
    struct Snapshot {
        std::unique_ptr<h3::play::GameState> st;
        h3::adv::AdvContext adv;
        uint16_t visibilityBit = 0;
        int32_t curWatchPlayer = 0;
    };
    auto take = [&] {
        Snapshot n;
        n.st = std::make_unique<h3::play::GameState>(st);
        n.adv = session.adv;
        n.visibilityBit = session.visibilityBit;
        n.curWatchPlayer = session.curWatchPlayer;
        return n;
    };
    auto restore = [&](Snapshot& n) {
        st = *n.st;
        session.adv = n.adv;
        session.visibilityBit = n.visibilityBit;
        session.curWatchPlayer = n.curWatchPlayer;
        ours = Script{};
        StartOurSamples();
        g_image = Script{};
        StartImageSamples();
    };
    // GF-GAME-12: the playing player's tavern hero id 200 (a hacked save): nextPlayer's m_heroes[id].m_flags write is
    // unchecked in the original (inside the game object past the heroes); ours refuses it (before, it wrote past its
    // vector). Ours only, put back after; the end-of-turn checks may end or refuse first (counted apart).
    if (st.currentPlayer >= 0 && st.currentPlayer < 8) {
        Snapshot before = take();
        st.game.players[size_t(st.currentPlayer)].tavernHeroes[0] = 200;
        tt.failed = nullptr;
        bool dayPassed = false;
        const int o = h3::play::NextPlayer(st, dc, td, session, th, tt, dayPassed);
        const bool refused = o == kNotReproduced && tt.failed && std::strstr(tt.failed, "tavern hero id outside");
        const bool earlier = o == h3::play::kStop || (o == kNotReproduced && !refused);
        ++stats[refused ? "GF-GAME-12: a tavern hero id 200 refused"
                        : earlier ? "GF-GAME-12: a tavern hero id 200 not reached" : "GF-GAME-12: not refused"];
        restore(before);
        dropAutosaves();
        tt.failed = nullptr;
        if (!refused && !earlier)
            return "GF-GAME-12: nextPlayer over a tavern hero id 200: ours did not refuse (" + std::to_string(o) + ")";
    }
    for (int k = 0; k < oor::kPerMap; ++k) {
        const int32_t v = next++ % 256;
        values[size_t(v)] = 1;
        const std::string at = "overlaid player " + std::to_string(v) + ": ";
        const std::string range = v < 8 ? " (0..7)" : " (8..255)";
        st.currentPlayer = v;
        dc.currentPlayer = v;
        uint8_t* record = g + h3::map::kGamePlayers + h3::map::kPlayerRecordSize * uint32_t(v);
        *At<int32_t>(nmtest::nm::kCurrentPlayer) = v;
        *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(record));
        *At<uint8_t>(oor::kPlayerBit) = uint8_t(1u << (uint32_t(v) & 31));
        // Every second probe starts without a mobile hero (advManager::m_curHeroMobile 0 on both sides): the record's
        // m_currHeroId is then not used by deactivateCurrHero.
        if (k % 2 == 1 && session.adv.curHeroMobile) {
            session.adv.curHeroMobile = 0;
            PutAdv(session.adv, session.visibilityBit);
        }
        // L1-04: g_config.m_autosave on in two probes of four on both sides; in the first of them the current hero
        // mobile with the cursor's facing set (when the record's m_currHeroId is a hero or none), so a local human's
        // nextPlayer autosaves with saveGame's demobilizeCurrHero(0, 1) to do (the autosaves' hero context compared).
        const bool autosave = k % 4 < 2;
        bool heroToPutBack = false;  // the mobile current hero is a hero (not -1)
        e2ehuman::SetAutosave(autosave);
        td.autosave = autosave;
        if (k % 4 == 0) {
            std::optional<int32_t> id;
            if (v < 8) {
                id = st.game.players[size_t(v)].currentHero;
            } else {
                h3::map::OverlaidPlayer ov(st.game, v);
                id = ov.I32(h3::map::player_field::kCurrentHero);
                // The record's m_currHeroId is mostly -1 or no hero id: in one such probe in two it is made the first
                // hero on the map on both sides (the hero bytes it lies over, as a hacked save could hold them).
                if (k % 8 == 0 && id && (*id < 0 || size_t(*id) >= st.game.heroes.size())) {
                    for (size_t h = 0; h < st.game.heroes.size(); ++h) {
                        if (!st.game.heroes[h].isVisible) continue;
                        if (ov.PutI32(h3::map::player_field::kCurrentHero, int32_t(h))) {
                            nmtest::Put32(record + h3::map::player_field::kCurrentHero, uint32_t(h));
                            id = int32_t(h);
                        }
                        break;
                    }
                }
            }
            if (id && (*id == -1 || (*id >= 0 && size_t(*id) < st.game.heroes.size()))) {
                heroToPutBack = *id >= 0;
                session.adv.curHeroMobile = 1;
                session.adv.cursorDirection = (k / 4 + v) % 8;
                PutAdv(session.adv, session.visibilityBit);
            }
        }
        // The record's isLocalHuman: a local human's record is shown the "player's turn" box (advManager::open's and
        // nextPlayer's waitForPlayer) and plays its turn; another's has doNewTurn (a computer's events).
        std::optional<bool> localHuman;
        if (v < 8)
            localHuman = st.game.players[size_t(v)].human && st.rest.players[size_t(v)].raw[0xe1];
        else
            localHuman = h3::map::OverlaidPlayer(st.game, v).LocalHuman();
        if (localHuman && *localHuman) {  // 1. the turn text
            Snapshot before = take();
            const std::optional<std::string> text = h3::play::RecordTurnText(st, td, session, th, v);
            if (!text) {
                ++stats["turn text: ours refused (an unknown byte or 256 bytes and more)"];
                restore(before);
                continue;
            }
            const char* name = ref::CallThis<const char*>(oor::kGetName, static_cast<void*>(record));
            const std::vector<std::string>* general = td.ai->general;
            char buf[4096];
            std::snprintf(buf, sizeof buf, general && general->size() > 14 ? (*general)[14].c_str() : "", name);
            if (*text != buf) return at + "the turn text '" + *text + "' vs the image's '" + buf + "'";
            ++stats["turn text alike" + range];
        }
        if (localHuman && !*localHuman) {  // 2. doNewTurn
            Snapshot before = take();
            tt.failed = nullptr;
            const int o = h3::play::DoNewTurn(st, td, session, th, tt);
            if (o == kNotReproduced) {
                ++stats[std::string("doNewTurn: ours refused (") + (tt.failed ? tt.failed : "?") + ")"];
                restore(before);
                continue;
            }
            if (!Guarded([&] { e2ehuman::ImageDoNewTurn(g); })) return at + "doNewTurn faulted in the image, ours ran";
            const std::string d = compare("overlaid doNewTurn", o == h3::play::kStop);
            if (!d.empty()) return at + d;
            ++stats["doNewTurn alike" + range];
            if (o == h3::play::kStop) return {};
        }
        {  // 3. nextPlayer
            const bool remote = k % 2 == 0;
            Snapshot before = take();
            nn::Reset();
            if (remote) {
                *At<int32_t>(nn::kRemoteOn) = 1;
                td.remoteOn = data.remoteOn = true;
            }
            auto off = [&] {
                *At<int32_t>(nn::kRemoteOn) = 0;
                td.remoteOn = data.remoteOn = false;
            };
            tt.failed = nullptr;
            bool dayPassed = false;
            const bool mobileSave = autosave && localHuman && *localHuman && session.adv.curHeroMobile && heroToPutBack;
            const int o = h3::play::NextPlayer(st, dc, td, session, th, tt, dayPassed);
            if (o == kNotReproduced) {
                off();
                ++stats[std::string("nextPlayer: ours refused (") + (tt.failed ? tt.failed : "?") + ")"];
                restore(before);
                dropAutosaves();  // the image did not run: ours' autosave of the step (if any) is dropped
                netOurs.adventureControl = *At<int32_t>(nn::kAdvControl);
                netOurs.playerDrop = *At<uint8_t>(nn::kPlayerDrop);
                netOurs.playerTurn = *At<int32_t>(nn::kPlayerTurn);
                nn::Reset();
                continue;
            }
            const bool ran = Guarded([&] { e2ehuman::ImageNextPlayer(g); });
            off();
            if (!ran) return at + "nextPlayer faulted in the image, ours ran";
            const std::string netDiff = nn::Compare(netOurs, g, st.game);
            std::string d = compare("overlaid nextPlayer", o == h3::play::kStop);
            if (d.empty() && !netDiff.empty()) d = "nextPlayer: " + netDiff;
            if (!d.empty()) return at + d;
            ++stats["nextPlayer alike" + range + (remote ? ", network" : "") + (dayPassed ? ", a day passed" : "")];
            if (mobileSave) ++stats["nextPlayer alike, a local human's autosave with the hero mobile" + range];
            if (o == h3::play::kStop) return {};
        }
    }
    return {};
}

int g_unnamedTowns = 0;  // UI round 17: the towns of town events whose names E2eGames emptied
int g_buildingEvents = 0;  // UI round 17: the town events E2eGames made building rewards of a human's town
void E2eGames(bool humans, bool spells = false, bool probeMode = false, bool net = false, bool oorMode = false) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    struct ByMap {
        ByMap() { SecondStreamByMap() = true; }
        ~ByMap() { SecondStreamByMap() = false; }
    } byMap;
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    // SP-07: the spell records' text addresses are the image's (an index past a mastery's four rows reads them).
    // The battles of a human side are fought on both sides as the original's quick combat (human_battle_stand.h); the
    // probes' games end before them.
    const bool fights = humans && !probeMode && !oorMode;
    Patches patches;
    AddBuildPatches(patches, false);
    AddMovePatches(patches);
    AddHostPatches(patches, !humans);
    VisitStand::AddPatches(patches, false);
    patches.Add(kE2ePlayRecorded, kE2eGetEvent, 0, 0x2c1, reinterpret_cast<const void*>(&E2eReplayGetEvent));
    patches.Add(kE2ePlayRecorded, kE2eProcessMessage, 0, 0x2c1, reinterpret_cast<const void*>(&E2eReplayProcess));
    patches.Add(kE2eDoAi, kE2ePollSound, 0, 0x362, reinterpret_cast<const void*>(&E2eNoSound));
    patches.Add(kE2eDoAi, kE2eBottomView, 0, 0x362, reinterpret_cast<const void*>(&E2eNoBottomView));
    patches.Add(kE2eDoAi, kRestoreMouse, 0, 0x362, reinterpret_cast<const void*>(&ImgNoMouse));
    patches.Add(kE2eDoAi, kE2eStartTurn, 0, 0x362, reinterpret_cast<const void*>(&E2eStartTurn));
    patches.Add(kE2eDoAi, ref::Addr{0x527e40, 0}, 0, 0x362, reinterpret_cast<const void*>(&E2eTurnVars));
    patches.Add(kE2eDoAi, kE2eEndTurn, 0, 0x362, reinterpret_cast<const void*>(&E2eEndTurn));
    patches.Add(kE2eEndMoveHero, kE2eUpdateRadar, kE2eEndMoveRadarCall, kE2eEndMoveRadarCall + 5,
                reinterpret_cast<const void*>(&E2eRadar));
    patches.Add(kE2eMoveHero, kE2eUpdateRadar, kE2eMoveRadarCall, kE2eMoveRadarCall + 5,
                reinterpret_cast<const void*>(&E2eRadar));
    if (humans) {
        e2ehuman::AddPatches(patches);
        if (net || oorMode) nn::AddPatches(patches);
        if (fights) humanbattle::Stand::AddPatches(patches);
        patches.Entry(kE2eLevelUpCtor, reinterpret_cast<const void*>(&E2eLevelUpCtor));
        patches.Entry(kE2eLevelUpDtor, reinterpret_cast<const void*>(&Nop0));
        for (uint32_t from : {0x360u, 0x3d8u, 0x4f0u})  // checkLevel's three windows
            patches.Add(kE2eCheckLevel, kE2eDoModal, from, from + 0x18, reinterpret_cast<const void*>(&E2eLevelUpModal));
    }
    nmtest::CallPatch drawPatch(kE2ePerMonth, kE2eCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&E2eNoDraw));
    // setSpecialRumour's uninitialized frame from the image's perDay: run early, from our rumour's request.
    e2etest::RumourFrame rumourFrame;
    bool imageDayRan = false;
    int rumourFrames = 0;
    if (!session.Ok() || !patches.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    VisitStand vs;
    {
        const std::string d = vs.Init(s);
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, d);
            return;
        }
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    Globals globals;
    std::unique_ptr<e2ehuman::Globals> humanGlobals;
    if (humans) humanGlobals = std::make_unique<e2ehuman::Globals>();
    std::unique_ptr<humanbattle::Stand> battleStand;
    if (fights) {
        battleStand = std::make_unique<humanbattle::Stand>(s.exe, s.db, s.ls->g);
        if (!battleStand->Error().empty()) {
            test::Fail(__FILE__, __LINE__, battleStand->Error());
            return;
        }
    }
    nmtest::Saved<uint32_t> savedSearch(kSearchGlobal), savedMouse(kMouseManager);
    nmtest::Saved<int32_t> savedOver(kGameOver), savedGlass(kHourGlass), savedActive(kMoveActive),
        savedLimit(kE2eLimitPlayer), hold(kE2eHold), weekType(kE2eWeekType), weekCreature(kE2eWeekCreature),
        monthType(kE2eMonthType), monthCreature(kE2eMonthCreature), savedSoloPos(ov::kSoloPos),
        savedLocalPos(ref::Addr{0x6995a4, 0});  // g_localGamePos
    nmtest::Saved<uint8_t> savedSolo(kGoSolo), savedSoloTest(ov::kGoSoloTest);
    nmtest::Saved<int32_t> savedWalkSpeed(kE2eWalkSpeed), savedBlackout(kBlackout);
    nmtest::Saved<int32_t> savedRemoteOn(nn::kRemoteOn), savedAdvControl(nn::kAdvControl), savedPlayerTurn(nn::kPlayerTurn);
    nmtest::Saved<uint8_t> savedPlayerDrop(nn::kPlayerDrop);
    nn::Ours netOurs;
    nn::g_turnUpdates = nn::g_transfers = nn::g_retries = nn::g_failedSends = nn::g_victoryMessages = 0;
    nn::g_movedSeats = nn::g_movedSeatsRefused = nn::g_movedSeatExits = 0;
    nn::g_timeLimits = nn::g_timeLimitsHit = 0;
    int remoteHumans = 0, netGames = 0;
    nmtest::Saved<uint8_t> savedBypass(kMessageBypass);
    int replays = 0, replayRecords = 0, replayDrawn = 0, replayInterrupted = 0, replaySkipped = 0;
    std::map<int, int> replayKinds;  // PlayRecord::Kind; 100 newMap's shroud records, 101 its show-hero records
    nmtest::Saved<float> savedComputer(kE2eComputerBonus), savedHuman(kE2eHumanBonus);
    *hold.p = 0;
    *At<uint8_t>(ov::kGoSoloTest) = 0;
    std::vector<uint8_t> mouse(0x100, 0);
    mouse[0x68] = 1;
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.data()));
    std::vector<uint8_t> philAi(0x100, 0);
    uint8_t* g = s.ls->g;
    g_moveImage = g;
    g_imageVisit = &ImageMoveVisit;
    g_imageWandering = true;
    g_realDigs = 0;
    const int movedBoats = nmtest::g_movedBoatPointers;
    struct RealDig {
        RealDig() { g_realDig = true; }
        ~RealDig() { g_realDig = false; }
    } realDig;
    const int days = g_aiGames.name && !std::getenv("H3_E2E_DAYS") ? g_aiGames.days
                     : probeMode ? 1 : (spells || g_cheatsMode) && !std::getenv("H3_E2E_DAYS") ? 2 : E2eDays();
    int probeCounter = 0, townEventProbes = 0, probeRetries = 0, hackedTownProbes = 0;
    // A probe skipped on its map (no free cell, no town event) is tried again on the next maps, up to three times.
    auto probeSkipped = [&] {
        if (++probeRetries < 4) {
            --probeCounter;
        } else {
            probeRetries = 0;
        }
    };
    std::map<std::string, int> spellStates;  // the spells mode's drawn hero states, by kind
    int gridCases = 0;                       // SP-07: the spell grid's cases cast and compared

    h3::play::GameState st;
    NewMapGame& game = st.game;
    // ADV-F09: the game's hero records for the unchecked scroll writes (hero::updateSpellList), in the stand's tables
    // and in the valuation stand's copy (aiEquipArtifacts), as in Diff_ObjectVisits.
    s.tables.records = &game.heroes;
    av.tables.records = &game.heroes;
    // Past hero 155's record the write lands on the game's tail (heroOwner, ...): the game's byte there.
    s.tables.gameByte = [&game](int64_t off, uint8_t v) { return h3::map::GameMemory(game).PutU8(off, v); };
    av.tables.gameByte = s.tables.gameByte;
    struct RecordsOff {
        h3::game::HeroTables& t;
        ~RecordsOff() {
            t.records = nullptr;
            t.gameByte = nullptr;
        }
    } recordsOff{s.tables}, avRecordsOff{av.tables};
    int bad = 0, maps0 = 0, turns = 0, daysAlike = 0, gamesAllDays = 0, modelVisits = 0, ported = 0, battles = 0;
    int aiStepRadars = 0;  // L1-05: the image's step updateRadar calls in the compared computer turns
    int humanTurns = 0, handOvers = 0, gamesOver = 0, timeEvents = 0, townEvents = 0, messages = 0, humanMoves = 0,
        humanVisits = 0, humanInterrupts = 0, humanDigs = 0, humanTeleports = 0, humanScuttled = 0;
    std::map<int32_t, int> humanSpells;  // the adventure spells the human cast, by spell
    int bookOnMagicGround = 0;           // SP-21: casts whose spellbook was built on a magic ground
    int spellBoats = 0;                  // the boats the spells mode put next to the heroes
    std::map<int, int> replayContexts;  // cov19: the replays' rarer states by variant (0..2 context, 3 null, 4 shroud)
    int deathRecords = 0, deathDialogs = 0;  // the player-death records appended before the replays and their dialogs

    int grailDigs = 0;                   // the digs with the grail put under the hero
    int computerDigs = 0;                // cov19: the computer's processSearch(x, y, z)
    int hackedCountDigs = 0;             // cov19: digs with a hacked backpack count past 64
    int heroViews = 0;                   // the hero screens viewed
    std::array<int, 2> handOverDims{};   // L2B-B02: checkDimNextHeroBut calls alike at the hand-overs (1: enabled)
    std::array<int, 2> netHeroViews{};   // L2B-B05: views with g_remoteOn (1: the handler left its popup)
    int summonCorners = 0;               // cov20: Summon Boat casts with the view's corner on the boat put there
    int noBoatSummons = 0;               // cov21: Summon Boat casts without a boat put there
    int noBoatAtAll = 0;                 // cov22: of those, with no boat to bring at all
    int c22Victories = 0;                // cov22: victories met before a human's walk or Town Portal
    int c27NoHeroEvents = 0;             // cov27: doEvent run with the player's current hero -1
    int c29Handed = 0;                   // cov29: walks whose player stopped being the local human at the last step
    int scuttleCorners = 0;              // cov21: Scuttle Boat casts with the view's corner on the boat
    int fullBackpackDigs = 0;            // the digs with the backpack filled to 64 first
    int hotSeatGames = 0, hotSeatCounter = 0;  // the games with the hot-seat window on
    std::map<std::string, int> townActions;  // the town screen's actions, by kind
    std::map<std::string, int> heroActions;  // the hero screen's clicks, by kind
    int humanTownScreens = 0, humanHeroScreens = 0, humanDismissals = 0;
    std::map<std::string, int> humanCommands;  // the human's commands compared alike, by kind
    int waitingContexts = 0;                   // the selections followed by the waiting player's context
    std::map<std::string, int> crashProbes;    // the crash probes (see probeKind), by kind and outcome
    int offMapProbes = 0;                      // the out-of-range recheck's off-map heroes (offMapProbe)
    int oorNext = 0;                           // the overlaid-player mode: the probes so far (the value is % 256)
    std::map<std::string, int> oorStats;       // ... their outcomes, by step and kind
    std::array<uint8_t, 256> oorValues{};      // ... the values tried
    // The texts of the turn's start (arraytxt as its lines, the colours and getPlayerName's empty name as the image's).
    std::vector<std::string> arrayText;
    if (const h3::res::TextFileResource* at = s.db.texts.File(h3::game::TextFileId::ArrayText).res)
        for (size_t i = 0; i < at->text.Count(); ++i) arrayText.push_back(at->text.Line(i));
    int mapIndex = 0;
    std::map<std::string, int> skipped, firstDiff;
    std::map<int32_t, int> modelTypes;
    // GF-GAME-13: the computer games made "accumulate resources" maps, by variant, and those that passed a day alike.
    int resourceMaps[3] = {}, resourceDays[3] = {};
    ForEachMap(s, session, game, 733, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        // H3_E2E_OFFSET (0..3) picks another quarter of the sampled maps.
        // The probes take every sampled map (one day each).
        if (g_aiGames.name) {  // AI-10 / AI-13 / AI-19: their own maps (the generated ones all)
            if (!test::Full() && MapSampleMemory().empty() && (mapIndex++ + g_aiGames.mapOffset) % g_aiGames.mapStride != 0)
                return "-not this map";
        } else if (!test::Full() && !probeMode && !oorMode && (mapIndex++ + (std::getenv("H3_E2E_OFFSET") ? std::atoi(std::getenv("H3_E2E_OFFSET")) : spells ? 2 : g_cheatsMode ? 1 : g_countdownMode ? 3 : 0)) % 4 != 0)
            return "-not this map (every 4th)";
        // g_buildAllBuildings off at the game's start on both sides (resetGame clears it).
        *At<uint8_t>(e2echeat::kBuildAll) = 0;
        e2echeat::g_buildAllGame = 0;
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        bool gridDone = false;  // SP-07: the spell grid ran in this game
        bool grailGone = false;  // Diff_E2E_AiGrail: a computer dug the grail up in this game
        // oor-close-siege (re/notes/oor-close-siege.md): one game in three (H3_E2E_BLANK_GAMES=n: one in n, 0 none) with
        // genrltxt.txt's lines all empty on both sides (blank_text.h), for the whole game.
        static const int blankEvery = std::getenv("H3_E2E_BLANK_GAMES") ? std::atoi(std::getenv("H3_E2E_BLANK_GAMES")) : 3;
        static test::Tick<int> blankGames{"blankGames"};
        blanktext::BlankGeneralText blankGame(s.db.texts, blankEvery > 0 && !net && ref::CurrentBuild() == ref::Build::Gog &&
                                                              blankGames++ % blankEvery == 0,
                                              {&s.general, &vs.texts.general});
        // The shared state: what the model does not own from the image (newMap is behind us: its state now).
        savetest::ReadImageGame(g, st.rest);
        h3::play::ResetObjectExtras(st);
        e2etest::AdoptGarbage(g, st);
        st.currentPlayer = *At<int32_t>(nmtest::nm::kCurrentPlayer);
        st.g69955c = *At<uint8_t>(ref::Addr{0x69955c, 0});
        ReadVisits(g, game.visits);
        // g_localGamePos per map (it outlives the map: a run of maps left the last human of an earlier one there), any
        // player, often not the computer whose turn it is: hero::giveArtifact asks only the local player to assemble
        // a combination. Drawn from a copy of the map's stream (the other draws stay as they were).
        {
            std::mt19937 local = r;
            local.discard(97);
            *At<int32_t>(ref::Addr{0x6995a4, 0}) = int32_t(local() % 8);
        }
        // Crash probes (branch coverage round 5; Diff_E2E_HumanCrashProbes, one kind per map in turn): a hacked save's
        // value where the original dereferences getHero / getTown(-1)'s NULL; the image runs under
        // throwcatch::CallGuarded and must fault with an access violation where ours refuses, and the map ends there.
        // Kinds 0..3 on the last day's first human command after the selection: setTownContext(-1) (GOG 0x41788b), a
        // move onto a town cell -1 next to the hero (moveHero 0x480e42), onto a hero cell -1 (doEventHero 0x4a281b),
        // onto a town cell naming one of the player's towns at a point where no town stands (townEvent 0x4ab019).
        // Kinds 4 and 5 at the end of a human turn of the last day, before nextPlayer: -1 appended to the other
        // players' town lists (nextPlayer's garrison sweep 0x4c7473, or a sweep before it), the first town event's town
        // -1 and due every day (checkForTownEvent 0x4cdae2 / 0x4cdb26 in the next player's doNewTurn). Kind 6 at the
        // start: campaign 8's scenario 0 on day 36 (the population event of giveTimeEventReward) with a due time event
        // and -1 in the first human's town list (0x4cd8a8). Kind 7 is no crash: the first doNewTurn's messages on both
        // sides (a new week or month of every kind, the hacked week type 3, the death countdown, a custom player name).
        int probeKind = probeMode ? probeCounter++ % 8 : -1, probeArmed = -1;
        // The out-of-range recheck's off-map hero (see offMapProbe) on the maps of kind 7 (no crash probe of their own
        // in the command loop).
        bool offMapArmed = probeKind == 7;
        // Every player a computer player (or some of them human).
        if (humans) {
            if (!e2ehuman::ChooseHumans(st, g, r)) return "-no player to be human";
            if (net) {
                // Humans of another machine: every human after the first one in two, and a computer player made one
                // when the game has a single human (the first human stays this machine's).
                std::vector<int> hs, cs;
                for (int p = 0; p < 8; ++p) {
                    if (game.isDead[size_t(p)]) continue;
                    if (game.players[size_t(p)].human) hs.push_back(p);
                    else if (game.players[size_t(p)].heroCount > 0 || game.playerTowns[size_t(p)].count > 0) cs.push_back(p);
                }
                std::vector<int> remote;
                for (size_t k = 1; k < hs.size(); ++k)
                    if (r() % 2) remote.push_back(hs[k]);
                if (remote.empty() && hs.size() > 1) remote.push_back(hs[1 + r() % (hs.size() - 1)]);
                if (remote.empty() && !cs.empty()) remote.push_back(cs[r() % cs.size()]);
                if (remote.empty()) return "-no player to be a remote human";
                for (int p : remote) {
                    game.players[size_t(p)].human = 1;
                    nmtest::PlayerAt(g, p)[0xe2] = 1;
                    nmtest::PlayerAt(g, p)[0xe1] = 0;
                    st.rest.players[size_t(p)].raw[0xe1] = 0;
                    ++remoteHumans;
                }
                ++netGames;
                // A time limit one game in three: the loss condition 2 with a limit a few days ahead.
                if (r() % 3 == 0) {
                    const int32_t today = (int32_t(game.date.week) + int32_t(game.date.month) * 4 - 5) * 7 + game.date.day;
                    const uint16_t limit = uint16_t(today + int32_t(r() % 3));
                    game.map.header.SetU8(0x7c, uint8_t(h3::game::kLossTime));
                    game.map.header.SetU16(0x9c, limit);
                    g[0x1f86c + 0x7c] = uint8_t(h3::game::kLossTime);
                    std::memcpy(g + 0x1f86c + 0x9c, &limit, 2);
                    ++nn::g_timeLimits;
                }
                *At<int32_t>(nn::kAdvControl) = 0;
                *At<uint8_t>(nn::kPlayerDrop) = 0;
                *At<int32_t>(nn::kPlayerTurn) = 0;
                netOurs = nn::Ours{};
                netOurs.rng.seed(uint32_t(r()));
            }
        } else {
            for (int p = 0; p < 8; ++p) {
                game.players[size_t(p)].human = 0;
                nmtest::PlayerAt(g, p)[0xe2] = 0;
            }
        }
        // GF-GAME-13: one computer game in two an "accumulate resources" map (victory type 2, mapInfo +0x30) on both
        // sides: nextPlayer's perDay runs checkForTotalResources with g_netLocalGamePos 8 (m_playerDisabled[8] = the
        // day word's low byte) and g_currentPlayer the previous player. Variant 0: not for computers, 1 gold; 1: for
        // computers, an amount nobody has; 2: for computers with the day word 0xffff (perDay's ++ makes it 0: the
        // check reads the header's byte +0x15 and the previous player's gold), 1 gold or an amount nobody has.
        int resourceVariant = -1;
        h3::map::GameDate resourceDate{};
        if (!humans && !g_aiGames.plainGoals) {
            std::mt19937 local = r;
            local.discard(173);
            const uint32_t v = local() % 6;
            if (v < 3) {
                resourceVariant = int(v);
                const uint8_t applies = v == 0 ? 0 : 1;
                const int32_t amount = v == 0 || (v == 2 && local() % 2 == 0) ? 1 : 0x7fffffff;
                uint8_t* vh = g + 0x1f86c;
                game.map.header.SetU8(0x30, 2);
                game.map.header.SetU8(0x32, applies);
                game.map.header.SetI32(0x40, 6);  // gold
                game.map.header.SetI32(0x44, amount);
                vh[0x30] = 2;
                vh[0x32] = applies;
                const int32_t gold = 6;
                std::memcpy(vh + 0x40, &gold, 4);
                std::memcpy(vh + 0x44, &amount, 4);
                if (v == 2) {
                    game.date.day = 0xffff;
                    std::memcpy(g + 0x1f63e, &game.date.day, 2);
                }
                ++resourceMaps[v];
                resourceDate = game.date;
            }
        }
        if (g_aiGames.grail)
            if (std::string d = GrailGame(g, st, vs.puzzles); !d.empty()) return d;
        // UI round 17: one human game in three, the towns a town event names lose their names (the town's std::string
        // at +0xc4 never allocated, as a map's custom name of length 0 leaves it), and the first event is made a
        // building reward for the first human-owned town (every player, due every day from the first, five common
        // buildings added): its message to the local owner shows the town's name through
        // c_str's "" arm (showBuildingRewards GOG 0x5c02fd). Drawn from a copy of the map's stream (the other draws
        // stay as they were).
        if (humans && !net) {
            std::mt19937 local = r;
            local.discard(131);
            std::vector<h3::map::TownEvent>& te = game.map.map.objects.townEvents;
            const h3mtest::ImageVec iv = h3mtest::Vec(s.ls->fm + 0x90, 0x50);
            uint8_t* townsBegin = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(g + 0x21610 + 4)));
            if (local() % 3 == 0 && townsBegin && !te.empty() && iv.count == te.size()) {
                int humanTown = -1;
                for (size_t i = 0; i < game.towns.size() && humanTown < 0; ++i) {
                    const int8_t o = game.towns[i].owner;
                    if (o >= 0 && o < 8 && game.players[size_t(o)].human) humanTown = int(i);
                }
                if (humanTown >= 0 && humanTown < 0x100) {
                    h3::map::TownEvent& e = te[0];
                    e.town = uint8_t(humanTown);
                    e.event.players = 0xff;
                    e.event.humans = e.event.computers = 1;
                    e.event.firstDay = 0;
                    e.event.period = 1;
                    e.buildings |= 0x7c0;  // the map building bits 6..10 (the tavern, the blacksmith, the market, the mage guild)
                    uint8_t* ie = const_cast<uint8_t*>(iv.At(0, 0x50));
                    ie[0x2c] = 0xff;
                    ie[0x2d] = ie[0x2e] = 1;
                    std::memcpy(ie + 0x30, &e.event.firstDay, 2);
                    std::memcpy(ie + 0x32, &e.event.period, 2);
                    ie[0x34] = uint8_t(humanTown);
                    std::memcpy(ie + 0x38, &e.buildings, 6);
                    // The creatures too, the count's rare values among them (showCreatureRewards GOG 0x5c0468, 0x5c0560
                    // reads it unsigned: a town that loses one shows 65535).
                    static const int kCounts[] = {-1, 1, 5, -3, 0, 0x7fff, -0x8000, 2};
                    for (uint16_t& c : e.creatures) c = uint16_t(kCounts[local() % 8]);
                    std::memcpy(ie + 0x40, e.creatures, 14);
                    ++g_buildingEvents;
                }
                for (const h3::map::TownEvent& e : te) {
                    if (e.town >= game.towns.size()) continue;
                    game.towns[e.town].name.clear();
                    uint8_t* t = townsBegin + size_t(e.town) * 0x168;
                    std::memset(t + 0xc8, 0, 12);  // _Ptr, _Len, _Res (the old buffer is left to the image's heap)
                    ++g_unnamedTowns;
                }
            }
        }
        *weekType.p = game.weekType;
        *weekCreature.p = game.weekCreature;
        *monthType.p = game.monthType;
        *monthCreature.p = game.monthCreature;
        std::vector<uint8_t> imageSearch(0x70, 0);
        ref::CallThis<void>(kSearchCtor, static_cast<void*>(imageSearch.data()));
        ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = uint32_t(uintptr_t(imageSearch.data()));
        // The AI's bookkeeping (g_aiPlayers), the adventure manager's context, the attack bonuses persist over the
        // turns: our AiSession, the image's globals set alike.
        h3::play::AiSession session;
        for (int k = 0; k < 8; ++k) PutAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(k), session.ai[size_t(k)]);
        *At<float>(kE2eComputerBonus) = session.attackComputerBonus;
        *At<float>(kE2eHumanBonus) = session.attackHumanBonus;
        PutAdv(session.adv, 0);
        *At<int32_t>(kHourGlass) = 0;
        *At<int32_t>(kMoveActive) = 0;
        *At<int32_t>(kGameOver) = 0;
        *At<int32_t>(kE2eLimitPlayer) = 0;
        *At<uint8_t>(kGoSolo) = 0;
        // AI-20: the image's writable sections at the start of the game (H3_AI20_GLOBALS: compared after each restart).
        static const bool ai20Globals = std::getenv("H3_AI20_GLOBALS") != nullptr;
        const std::vector<uint8_t> ai20Start = g_aiGames.restartEvery > 0 && ai20Globals ? Ai20Snapshot() : std::vector<uint8_t>{};
        std::string result;
        // The AI turn's tables (play::AiData): the stand's.
        h3::play::AiData data;
        data.tables = &s.tables;
        data.levels = &s.levelConsts;
        data.townConstants = &s.townConsts;
        data.creatures = &s.db.creatures;
        data.costs = &s.db.buildingCosts;
        data.general = &s.general;
        data.puzzles = &vs.puzzles;
        data.texts = &vs.texts;
        data.newMap = &run.ctx;
        data.effects = &av.effects;
        data.constants = &av.constants;
        data.attack = &av.attack;
        data.masks = &av.masks;
        data.stats = &av.stats;
        data.heroGoldCost = *At<int32_t>(ov::kHeroGoldCost);
        data.adventureControl = *At<int32_t>(nmtest::nm::kNetwork1) != 0;
        data.gameAddress = uint32_t(uintptr_t(g));
        // g_colors and the resource names for every game (the replay's player-death message names a computer player by
        // its colour: getPlayerName); the human games set the same below.
        for (int k = 0; k < 8; ++k) data.colors[size_t(k)] = *At<const char*>(ref::Addr{0x6a7e60 + 4 * uint32_t(k), 0});
        for (int k = 0; k < 7; ++k) data.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
        // Our perDay's context (RunDays runs it; the image's perDay runs in afterDay).
        run.ctx.categoryStat = h3::play::CategoryStatCall(game, s.tables);
        imageDayRan = false;
        // With human players the image's perDay runs in its nextPlayer, the whole of it early then (imageNextPlayer).
        std::function<bool()> imageNextPlayer;
        run.ctx.uninitializedStats = [&]() -> std::optional<std::array<int32_t, kPlayerCount>> {
            if (!imageDayRan) {
                if (humans && !imageNextPlayer) return std::nullopt;
                rumourFrame.Reset();
                if (!humans) {
                    ref::CallThis<void>(kE2ePerDay, static_cast<void*>(g));
                } else if (!imageNextPlayer()) {
                    return std::nullopt;
                }
                imageDayRan = true;
            }
            std::optional<std::array<int32_t, kPlayerCount>> v = rumourFrame.Values();
            if (v) ++rumourFrames;
            return v;
        };
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        h3::adv::NewDayContext dc;
        dc.tables = &s.tables;
        dc.levelConstants = &s.levelConsts;
        dc.townConstants = &s.townConsts;
        dc.activePlayer = true;
        dc.week = &wc;
        // dc.checkEndGame unset: NextPlayer runs our checkEndGame(0) after perDay's resources victory (GF-GAME-13), as
        // the image's perDay does.
        // The model of what the AI turn does not port (the same decisions as the image's thunks from equal streams,
        // logged) and the observers: the RNG probes after the steps, the game before endTurn.
        HostSide side;
        g_imageSide = HostSide{};  // L2B-B02: no entries of the map before (its hand-over logs are counted below)
        Script ours;
        StartOurSamples();
        std::vector<int> probes;
        std::unique_ptr<NewMapGame> beforeEndTurn;
        auto cellIndex = [&game](const MapCell* c) { return c ? int32_t(c - game.map.map.body.cells.data()) : -1; };
        h3::play::AiTurnHooks th;
        th.environmentOrigin = &aiturn::OurEnvironment;
        th.fizzleDraw = &aiturn::OurCentreFizzle;
        th.areaFizzle = &aiturn::OurAreaFizzle;
        th.visitPorted = &MoveVisitPorted;
        th.modelVisit = [&](int32_t hero, MapCell* cell, uint32_t point) {
            ++modelVisits;
            if (cell) ++modelTypes[cell->objectType];
            side.log.push_back({kLogEvent, cellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), 0, 0});
            ++side.events;
            if (side.rng() % 3 == 0) game.heroes[size_t(hero)].movement = 0;
            return 0;
        };
        th.mapEvent = [&](int32_t hero, MapCell* cell, uint32_t point, bool human) {
            side.log.push_back({kLogMapEvent, cellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), human, 0});
            return 0;
        };
        // th.processSearch stays empty: the port's own dig (AiTurn::ProcessSearch) against the image's (g_realDig).
        th.onVisit = [&](int32_t hero, MapCell* cell, uint32_t point) {
            side.log.push_back({kLogEvent, cellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), 0, 0});
            ++side.events;
            ++ported;
        };
        th.onMonster = [&](int32_t hero, MapCell* cell, uint32_t point, bool interactive) {
            side.log.push_back({kLogMonster, cellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), interactive, 0});
        };
        th.dialogs = &ours.dialogs;
        th.answer = [&ours](const EndGameDialog&) { return ours.Answer(); };
        th.afterStep = [&](const char*) { probes.push_back(rngtrace::Paused([&] { return game.rng.Next(); })); };
        int ourRadars = 0;
        std::vector<E2eStep> ourSteps;  // AI-10's per-action trace (g_e2eImageSteps: the image's)
        th.radarUpdated = [&ourRadars, &ourSteps, &st] {
            ++ourRadars;
            ourSteps.push_back(OurStep(st, st.currentPlayer));
        };
        th.beforeEndTurn = [&] {
            beforeEndTurn = std::make_unique<NewMapGame>(game);
            rngtrace::Paused([&] { return game.rng.Next(); });  // the image's MapRun::Compare before its endTurn draws one
        };
        h3::play::TurnData td;  // the human mode's (filled before the loop)
        // A human's turn: a few scripted commands, random but valid - a hero of the player selected now and then, then
        // the current hero moved towards a cell near it (half the time an object's entrance) -, each run by the image's
        // own doAdvCommand (setHeroContext for the selection) and ours (play::HumanTurn), compared after each.
        auto humanTurn = [&](int32_t p, int32_t day) -> int {
            ++humanTurns;
            side = HostSide{};
            g_imageSide = HostSide{};
            {
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
            }
            const uint32_t streams = uint32_t(r());
            side.rng.seed(streams);
            g_imageSide.rng.seed(streams);
            g_image.rng.seed(streams);
            ours.rng.seed(streams);
            std::mt19937 script{uint32_t(r())};
            // Round 12's choices (doAdvCommand's cell commands, the full backpack, the shipyard) draw from their own
            // stream: the script's stream stays as it was (an extra draw there changes every later game, and one such
            // game - Freedom.h3m in Diff_E2E_HumanCheats - then faults in the image's small-block heap; open, see
            // docs/status.md, coverage round 12).
            std::mt19937 round12{uint32_t(day * 7919 + p * 104729 + humanTurns * 31)};
            // g_config's options and the local player (the human whose turn it is) on both sides.
            h3::play::HumanConfig config;
            config.showRoute = script() % 2 == 0;
            config.moveReminder = script() % 4 != 0;
            e2ehuman::SetConfig(config);
            e2ehuman::SetLocalGamePos(p);
            td.localGamePos = p;
            RecordedWindows windows(ours, game, p, *At<int32_t>(ov::kHeroGoldCost));
            h3::play::HumanTurn ht(st, td, session, th, &windows, config);
            ht.fizzleDraw = &aiturn::OurCentreFizzle;
            ht.environmentOrigin = &aiturn::OurEnvironment;
            ht.buildAllBuildings = &e2echeat::g_buildAllGame;
            // L2B-B02: checkDimHero's checkDimNextHeroBut after a walk or a dig, logged as the image's is.
            ht.heroDimmed = [&side, &st](h3::adv::HeroContextWorld& hc) {
                const std::optional<bool> on = h3::adv::NextHeroButtonEnabled(hc, st.currentPlayer);
                side.log.push_back({kLogDimNextHero, on ? int32_t(*on) : -1, 0, 0, 0, 0});
            };
            g_tavernLocal = p;
            // The town screen (a visit of an own town, or the town viewed): up to five actions chosen on our side
            // (a building the hall offers, the tavern's hire, the mage guild's spellbook, the blacksmith's machine, a
            // dwelling's recruit dialog, the strips' clicks, the hero buttons, the shipyard, the hall's Grail, the
            // Portal of Summoning, the Castle Gate), the image replaying them in its town::view.
            std::vector<e2ehuman::TownStep> townSteps;
            std::function<int(int32_t)> townSession = [&](int32_t town) -> int {
                using Step = e2ehuman::TownStep;
                townSteps.clear();
                // uitest13 (a stream of its own; the human days' mode only): on two town screens in three of a
                // player with a visitor in the town, the town and the player's other towns without a visitor become
                // Infernos with the Castle Gate built, on both sides (a hacked save's towns; the map's town objects
                // keep their types), and the gate is used first: townManager::doTownGate's move (teleportTo,
                // giveSpells, changeTown, applySpecialBuildingEffect, GOG 0x5d8596..0x5d86b8). A player whose other
                // towns all have visitors (or who has one town) first gets a neutral town without a visitor (both
                // sides' town lists and the town's owner; the map's flag object stays as it was).
                static test::Stream gateCraft(2713);
                test::Stream* gateFirst = nullptr;
                if (!g_cheatsMode && !spells && !net && town >= 0 && size_t(town) < game.towns.size() &&
                    game.towns[size_t(town)].owner == p && game.towns[size_t(town)].visitingHero >= 0 &&
                    gateCraft() % 3 != 0) {
                    h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                    const auto freeTown = [&](int32_t ti) {
                        return ti != town && ti >= 0 && size_t(ti) < game.towns.size() &&
                               game.towns[size_t(ti)].visitingHero < 0;
                    };
                    bool any = false;
                    for (int k = 0; k < pt.count; ++k) any |= freeTown(pt.towns[size_t(k)]);
                    if (!any && pt.count < 48)
                        for (size_t ti = 0; ti < game.towns.size() && ti < 128; ++ti) {
                            TownState& n = game.towns[ti];
                            if (n.owner != -1 || n.visitingHero != -1) continue;
                            uint8_t* rec = nmtest::PlayerAt(g, p);
                            pt.towns[size_t(pt.count)] = int8_t(ti);
                            rec[0x40 + pt.count] = uint8_t(ti);
                            ++pt.count;
                            rec[0x3e] = uint8_t(pt.count);
                            game.players[size_t(p)].townCount = pt.count;
                            n.owner = int8_t(p);
                            nmtest::WriteTown(g, ti, n);
                            ++townActions["gate town given"];
                            any = true;
                            break;
                        }
                    if (any) {
                        for (int k = 0; k < pt.count; ++k) {
                            const int32_t ti = pt.towns[size_t(k)];
                            if (ti != town && !freeTown(ti)) continue;
                            TownState& t = game.towns[size_t(ti)];
                            t.type = 3;
                            t.built |= h3::game::BuildingBit(22);
                            t.builtIncluded |= h3::game::BuildingBit(22);
                            nmtest::WriteTown(g, size_t(ti), t);
                        }
                        gateFirst = &gateCraft;
                        ++townActions["gate towns crafted"];
                    }
                }
                if (ht.TownOpen(town) != 0) return kNotReproduced;
                townSteps.push_back({Step::Open, 0});
                int32_t cur = town;  // the town viewed (the Castle Gate moves to another)
                if (gateFirst) {
                    const std::vector<int32_t> list = ht.TownGateTowns(cur);
                    const int32_t index = list.empty() || (*gateFirst)() % 6 == 0 ? -1 : int32_t((*gateFirst)() % list.size());
                    const int32_t to = ht.TownCastleGate(cur, index);
                    if (to == kNotReproduced) return kNotReproduced;
                    townSteps.push_back({Step::Gate, index});
                    ++townActions[to != cur ? "castle gate" : list.empty() ? "castle gate, no town" : "castle gate cancelled"];
                    cur = to;
                }
                const int actions = int(script() % 6);
                for (int a = 0; a < actions; ++a) {
                    const TownState& t = game.towns[size_t(cur)];
                    const uint32_t kind = script() % 12;
                    if (kind == 4) {
                        // A built dwelling's recruit dialog: the base creature of an upgraded one now and then, the
                        // slider or the maximum, accepted when the army can take the creature.
                        std::vector<int32_t> dwellings;
                        for (int32_t d = 0; d < 14; ++d)
                            if (t.builtIncluded & h3::game::BuildingBit(30 + d)) dwellings.push_back(d);
                        if (dwellings.empty()) continue;
                        Step s{Step::Recruit, dwellings[script() % dwellings.size()]};
                        std::optional<h3::town::RecruitUnit> u = ht.TownRecruitOpen(cur, s.arg);
                        if (!u) return kNotReproduced;
                        s.select = s.arg >= 7 && u->monTypes[1] != -1 && script() % 2 == 0;
                        if (s.select && ht.TownRecruitSelect(*u, 1) != 0) return kNotReproduced;
                        s.amount = script() % 3 == 0 ? -1 : int32_t(script() % uint32_t(u->maxAvail + 1));
                        if (ht.TownRecruitAmount(*u, s.amount) != 0) return kNotReproduced;
                        s.accept = h3::town::CanJoin(u->army, u->monsterType) && script() % 4 != 0;
                        if (s.accept) {
                            const int32_t bought = u->numberToBuy;
                            const std::optional<h3::town::AcceptResult> res = ht.TownRecruitAccept(*u);
                            if (!res) return kNotReproduced;
                            ++townActions[bought > 0 ? "recruited" : "recruit 0"];
                        } else {
                            ++townActions["recruit dialog"];
                        }
                        townSteps.push_back(s);
                    } else if (kind == 0) {
                        const std::optional<std::vector<int32_t>> list = ht.TownBuildable(cur);
                        if (!list) return kNotReproduced;
                        if (list->empty()) continue;
                        const int32_t b = (*list)[script() % list->size()];
                        if (ht.TownBuild(cur, b) != 0) return kNotReproduced;
                        townSteps.push_back({Step::Build, b});
                        ++townActions["build"];
                    } else if (kind == 1) {
                        if (t.visitingHero != -1) continue;
                        int32_t hired = -1;
                        windows.MapTavern(hired);  // doTavern's window (the stand's records)
                        if (hired >= 0 && ht.TownHire(cur, hired) != 0) return kNotReproduced;
                        townSteps.push_back({Step::Hire, 0});
                        ++townActions[hired >= 0 ? "hire" : "tavern"];
                    } else if (kind == 2) {
                        const std::optional<h3::town::SpellbookOffer> offer = ht.TownSpellbook(cur);
                        if (!offer) return kNotReproduced;
                        townSteps.push_back({Step::Spellbook, 0});
                        ++townActions[*offer == h3::town::SpellbookOffer::Bought ? "spellbook bought" : "mage guild"];
                    } else if (kind == 3) {
                        if (t.visitingHero == -1) continue;
                        const std::optional<bool> can = ht.TownBlacksmithCanBuy(cur);
                        if (!can) continue;  // no machine for the window to offer (the original reads through NULL)
                        const bool buy = *can && script() % 3 != 0;
                        if (ht.TownBlacksmith(cur, buy) != 0) return kNotReproduced;
                        townSteps.push_back({Step::Blacksmith, buy ? 1 : 0});
                        ++townActions[buy ? "machine bought" : "blacksmith"];
                    } else if (kind == 5) {
                        // A few clicks on the strips: a stack of the garrison or the visitor onto a slot (now and then
                        // one of the same creature or an empty one), with the split key now and then.
                        const int clicks = 1 + int(script() % 4);
                        for (int c = 0; c < clicks; ++c) {
                            const TownState& tt = game.towns[size_t(cur)];
                            h3::play::HumanTurn::StripMove m;
                            const bool visitor = tt.visitingHero >= 0;
                            m.srcHero = visitor && script() % 2 == 0;
                            m.destHero = visitor && script() % 2 == 0;
                            const std::optional<h3::town::ArmyRef> garrisonArmy =
                                h3::town::TownArmy(game, game.towns[size_t(cur)]);
                            if (!garrisonArmy) return kNotReproduced;
                            const h3::town::ArmyRef heroArmy =
                                visitor ? h3::town::ArmyRef{game.heroes[size_t(tt.visitingHero)].armyTypes,
                                                            game.heroes[size_t(tt.visitingHero)].armyCounts}
                                        : h3::town::ArmyRef{};
                            const h3::town::ArmyRef src = m.srcHero ? heroArmy : *garrisonArmy;
                            const h3::town::ArmyRef dest = m.destHero ? heroArmy : *garrisonArmy;
                            std::vector<int32_t> filled;
                            for (int32_t k = 0; k < 7; ++k)
                                if (src.types[k] != -1) filled.push_back(k);
                            if (filled.empty()) continue;
                            m.srcIndex = filled[script() % filled.size()];
                            if (script() % 4 == 0) {
                                // The creature's window of the stack (doCommand 1): dismissed, upgraded or closed.
                                const std::optional<h3::play::HumanTurn::ArmyWindow> aw =
                                    ht.TownArmyWindow(cur, m.srcHero, m.srcIndex);
                                if (!aw) return kNotReproduced;
                                const uint32_t b = script() % 4;
                                const int32_t choice = b == 0 && aw->dismiss                             ? 0x7803
                                                       : b != 3 && aw->upgrade != -1 && aw->canPay ? 0x12c
                                                                                                   : 0x7801;
                                if (ht.TownArmyChoice(cur, m.srcHero, m.srcIndex, choice) != 0) return kNotReproduced;
                                Step s{Step::ViewArmy, choice};
                                s.destHero = m.srcHero;
                                s.destIndex = m.srcIndex;
                                townSteps.push_back(s);
                                ++townActions[choice == 0x7803 ? "stack dismissed" : choice == 0x12c ? "stack upgraded"
                                                                                                     : "creature window"];
                                continue;
                            }
                            m.destIndex = int32_t(script() % 7);
                            if (script() % 2) {
                                std::vector<int32_t> fitting;
                                for (int32_t k = 0; k < 7; ++k)
                                    if ((dest.types[k] == src.types[m.srcIndex] || dest.types[k] == -1) &&
                                        !(m.srcHero == m.destHero && k == m.srcIndex))
                                        fitting.push_back(k);
                                if (!fitting.empty()) m.destIndex = fitting[script() % fitting.size()];
                            }
                            m.split = script() % 3 == 0;
                            const std::optional<int32_t> cmd = ht.TownStripCommand(cur, m);
                            if (!cmd) return kNotReproduced;
                            if (*cmd != 2 && *cmd != 3 && *cmd != 5) {
                                ++townActions["strip click"];
                                continue;
                            }
                            const int32_t total = src.counts[m.srcIndex] +
                                                  (dest.types[m.destIndex] == src.types[m.srcIndex] ? dest.counts[m.destIndex] : 0);
                            m.splitAmount = int32_t(script() % uint32_t(std::max(total, 0) + 3)) - 1;
                            m.splitAccept = script() % 5 != 0;
                            if (ht.TownStrip(cur, m, *cmd) != 0) return kNotReproduced;
                            Step s{Step::Strip, *cmd};
                            s.srcHero = m.srcHero;
                            s.destHero = m.destHero;
                            s.srcIndex = m.srcIndex;
                            s.destIndex = m.destIndex;
                            s.amount = m.splitAmount;
                            s.accept = m.splitAccept;
                            townSteps.push_back(s);
                            ++townActions[*cmd == 2 ? "merge" : *cmd == 3 ? "swap" : "split"];
                        }
                    } else if (kind == 6) {
                        // The hero buttons: the visitor into the garrison, the garrison hero out, the two swapped.
                        std::vector<int32_t> commands;
                        if (t.visitingHero >= 0) commands.push_back(7);
                        if (t.garrisonHero >= 0) commands.push_back(8);
                        if (t.visitingHero >= 0 && t.garrisonHero >= 0) commands.push_back(9);
                        if (commands.empty()) continue;
                        const int32_t cmd = commands[script() % commands.size()];
                        const size_t before = ours.dialogs.size();
                        if (ht.TownHeroCommand(cur, cmd) != 0) return kNotReproduced;
                        townSteps.push_back({Step::HeroCommand, cmd});
                        ++townActions[ours.dialogs.size() != before ? "hero refused"
                                      : cmd == 7                    ? "hero to garrison"
                                      : cmd == 8                    ? "hero from garrison"
                                                                    : "heroes swapped"];
                    } else if (kind == 7) {
                        // The shipyard (a dock without a boat at it).
                        if (!(t.builtIncluded & h3::game::BuildingBit(6)) || (t.builtIncluded & h3::game::BuildingBit(20)))
                            continue;
                        const bool buy = *ht.TownShipyardOpens() && ht.TownShipyardCanBuy() && script() % 3 != 0;
                        if (ht.TownShipyard(cur, buy) != 0) return kNotReproduced;
                        townSteps.push_back({Step::Shipyard, buy ? 1 : 0});
                        ++townActions[buy ? "boat bought" : "shipyard"];
                    } else if (kind == 8) {
                        if (!ht.TownHall(cur)) return kNotReproduced;
                        townSteps.push_back({Step::Hall, 0});
                        ++townActions["hall"];
                    } else if (kind == 9) {
                        // Dungeon's Portal of Summoning: the dialog as a dwelling's (one creature).
                        if (t.type != 5 || !(t.builtIncluded & h3::game::BuildingBit(22))) continue;
                        Step s{Step::Portal, 0};
                        std::optional<h3::town::RecruitUnit> u = ht.TownPortalOpen(cur);
                        if (!u && ht.failed()) return kNotReproduced;
                        if (u) {
                            s.amount = script() % 3 == 0 ? -1 : int32_t(script() % uint32_t(u->maxAvail + 1));
                            if (ht.TownRecruitAmount(*u, s.amount) != 0) return kNotReproduced;
                            s.accept = h3::town::CanJoin(u->army, u->monsterType) && script() % 4 != 0;
                            if (s.accept && !ht.TownRecruitAccept(*u)) return kNotReproduced;
                        }
                        townSteps.push_back(s);
                        ++townActions[!u ? "portal empty" : s.accept ? "portal recruited" : "portal"];
                    } else if (kind == 10) {
                        // Inferno's Castle Gate: a town of the window's list or cancelled.
                        if (t.type != 3 || !(t.builtIncluded & h3::game::BuildingBit(22))) continue;
                        const std::vector<int32_t> list = ht.TownGateTowns(cur);
                        const int32_t index = list.empty() || script() % 4 == 0 ? -1 : int32_t(script() % list.size());
                        const int32_t to = ht.TownCastleGate(cur, index);
                        if (to == kNotReproduced) return kNotReproduced;
                        townSteps.push_back({Step::Gate, index});
                        ++townActions[to != cur ? "castle gate" : "castle gate cancelled"];
                        cur = to;
                    } else {
                        // The marketplace family: the marketplace (built, the local human's own town), the artifact
                        // merchants (Tower, Dungeon, Conflux: building 17) or the Freelancer's Guild (Stronghold:
                        // 21), the latter two with a visitor; trades in order (what is given, what is received, the
                        // slider or the maximum, the trade), now and then a tab to another window.
                        using H = h3::play::HumanTurn;
                        std::vector<int32_t> entries;
                        if ((t.builtIncluded & h3::game::BuildingBit(14)) && t.owner == p) entries.push_back(H::kTownMarketplace);
                        if (t.visitingHero >= 0 && (t.type == 2 || t.type == 5 || t.type == 8) &&
                            (t.builtIncluded & h3::game::BuildingBit(17)))
                            entries.push_back(H::kTownMerchants);
                        if (t.visitingHero >= 0 && t.type == 6 && (t.builtIncluded & h3::game::BuildingBit(21)))
                            entries.push_back(H::kTownFreelancers);
                        if (entries.empty()) continue;
                        Step s{Step::Market, entries[script() % entries.size()]};
                        h3::town::Market m;
                        const std::optional<bool> opened = ht.TownMarketOpen(cur, s.arg, m);
                        if (!opened) return kNotReproduced;
                        // The tabs each window has (the target windows; those past the trade and give windows need a
                        // hero).
                        static const std::vector<int32_t> kTabs[5] = {{1, 2, 4}, {0, 2}, {0, 1, 3}, {0, 1, 2}, {0, 1}};
                        const int clicks = *opened ? int(4 + script() % 12) : 0;
                        int trades = 0;
                        for (int c = 0; c < clicks; ++c) {
                            const int32_t w = m.window;
                            const HeroState* mh = m.hero >= 0 ? &game.heroes[size_t(m.hero)] : nullptr;
                            const uint32_t phase = script() % 5 == 0 ? script() % 6 : uint32_t(c % 4);
                            int32_t click = 0, value = 0;
                            if (phase == 5) {
                                std::vector<int32_t> tabs;
                                for (const int32_t to : kTabs[w])
                                    if (to < 2 || mh) tabs.push_back(to);
                                if (tabs.empty()) continue;
                                const int32_t to = tabs[script() % tabs.size()];
                                if (ht.TownMarketTab(m, to) != 0) return kNotReproduced;
                                s.market.push_back({e2ehuman::kMarketTab, to});
                                continue;
                            }
                            if (phase == 0) {
                                click = H::kMarketGiven;
                                if (w == h3::town::kSellArtifactWindow) {
                                    std::vector<int32_t> slots;
                                    for (int32_t k = 0; k < 13; ++k)
                                        if (mh->bodyArtifacts[k].id >= 0) slots.push_back(k);
                                    for (int32_t k = 0; k < 5; ++k)
                                        if (k < int8_t(mh->backpackCount) && mh->backpack[k].id >= 0) slots.push_back(18 + k);
                                    if (slots.empty()) continue;
                                    value = slots[script() % slots.size()];
                                } else if (w == h3::town::kSellCreatureWindow) {
                                    std::vector<int32_t> stacks;
                                    for (int32_t k = 0; k < 7; ++k)
                                        if (mh->armyTypes[k] >= 0) stacks.push_back(k);
                                    if (stacks.empty()) continue;
                                    value = stacks[script() % stacks.size()];
                                } else {
                                    value = int32_t(script() % 7);
                                }
                            } else if (phase == 1) {
                                click = H::kMarketReceived;
                                if (w == h3::town::kGiveWindow) {
                                    if (m.recipientCount <= 0) continue;
                                    value = int32_t(script() % uint32_t(m.recipientCount));
                                } else if (w == h3::town::kBuyWindow) {
                                    value = int32_t(script() % 7);
                                    if (m.artifacts[value] < 0) continue;  // an empty slot reads before the table
                                } else {
                                    value = int32_t(script() % 7);
                                }
                            } else if (m.selected < 0 || m.left < 0) {
                                // The slider, the maximum, the arrows and the trade act on a whole selection (without
                                // one the window greys them out; the original would trade resource -1).
                                continue;
                            } else if (phase == 2) {
                                if (w == h3::town::kSellArtifactWindow) {
                                    click = H::kMarketArrow;
                                    value = int32_t(script() % 2);
                                } else if (w == h3::town::kBuyWindow) {
                                    continue;
                                } else if (script() % 2 && m.maxTradeUnits > 0) {
                                    click = H::kMarketSlider;
                                    value = int32_t(script() % uint32_t(m.maxTradeUnits + 1));
                                } else {
                                    click = H::kMarketMaximum;
                                }
                            } else if (phase == 3 || phase == 4) {
                                click = H::kMarketExecute;
                                trades += m.rightAmount != 0;
                            }
                            if (ht.TownMarketClick(m, click, value) != 0) {
                                if (std::getenv("H3_MAP_TRACE"))
                                    std::fprintf(stderr, "  market refused: window %d click %d value %d count %d\n",
                                                 m.window, click, value, m.count);
                                return kNotReproduced;
                            }
                            s.market.push_back({click, value});
                        }
                        townSteps.push_back(s);
                        ++townActions[!*opened                      ? "market closed"
                                      : s.arg == H::kTownMarketplace ? "marketplace"
                                      : s.arg == H::kTownMerchants   ? "artifact merchants"
                                                                     : "freelancers"];
                        if (trades) townActions["market trades"] += trades;
                    }
                }
                if (ht.TownClose(cur) != 0) return kNotReproduced;
                townSteps.push_back({Step::Close, 0});
                return 0;
            };
            windows.townScreen = [&](int32_t town) -> int {
                const int v = townSession(town);
                if (v != 0 && std::getenv("H3_MAP_TRACE"))
                    std::fprintf(stderr, "  town screen refused: %s\n", ht.failed() ? ht.failed() : "(the script)");
                return v;
            };
            // Off however the day ends: a crash probe returns early, and a later test's visit to a town then called the
            // dead day's session (Diff_VisitGen_NetCombat after Diff_E2E_HumanCrashProbes: a bad_alloc, or a fault).
            struct TownScreenOff {
                ~TownScreenOff() { g_imageTownScreen = nullptr; }
            } townScreenOff;
            g_imageTownScreen = [&](int32_t town) {
                e2ehuman::SetTownQueue(townSteps);
                e2ehuman::ImageTownScreen(g, town, g_image.dialogs, &g_image.rng);
            };
            int polls = 0, interruptAt = -1;
            ht.interrupt = [&] { return polls++ == interruptAt; };
            auto setInterrupt = [&](bool maybe) {
                interruptAt = maybe && script() % 3 == 0 ? int(script() % 4) : -1;
                polls = 0;
                e2ehuman::SetInterrupt(interruptAt);
            };
            const h3::map::MapBody& body = game.map.map.body;
            // A cell within 6 of the hero, half the time an object's entrance.
            auto pickTarget = [&](const HeroState& h) {
                const int32_t size = body.size, z = h.z;
                int32_t tx = h.x + int32_t(script() % 13) - 6, ty = h.y + int32_t(script() % 13) - 6;
                if (script() % 2 == 0)  // an entrance near the hero
                    for (int t = 0; t < 40; ++t) {
                        const int32_t x = h.x + int32_t(script() % 13) - 6, y = h.y + int32_t(script() % 13) - 6;
                        if (x < 0 || y < 0 || x >= size || y >= size) continue;
                        if (body.cells[size_t((int64_t(z) * size + y) * size + x)].flags & 0x1000) {
                            tx = x;
                            ty = y;
                            break;
                        }
                    }
                tx = std::min(std::max(tx, 0), size - 1);
                ty = std::min(std::max(ty, 0), size - 1);
                return h3::adv::MakePoint(tx, ty, z);
            };
            // After a command: the dialogs, the visit flags, the model calls, the context, the game.
            auto compare = [&](const char* what, int v) -> int {
                {
                    h3::save::SaveGameState img;
                    savetest::ReadImageGame(g, img);
                    e2etest::AdoptRecordBits(img, st);
                    st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
                }
                NormalizeLostTargets(game, g);
                std::string d = battleStand ? battleStand->Compare() : std::string();
                if (d.empty() && (*At<int32_t>(kGameOver) != 0) != (v == h3::play::kStop)) d = "the end of the game";
                if (d.empty()) d = CompareDialogs(g_image.dialogs, ours.dialogs);
                if (d.empty()) d = CompareVisits(g, game.visits);
                if (d.empty()) d = CompareLogs(g_imageSide.log, side.log);

                if (d.empty()) d = CompareSamples();
                if (d.empty()) d = CompareAdv(session.adv);
                if (d.empty()) d = run.Compare(false);
                if (!d.empty()) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) + " (human " + what +
                             "): " + d;
                    ++firstDiff[std::string("human ") + what + ": " + d.substr(0, d.find(':'))];
                    return h3::play::kStop;
                }
                ++humanCommands[what];
                if (v == h3::play::kStop) {
                    ++gamesOver;
                    return h3::play::kStop;
                }
                return 0;
            };
            auto refused = [&](const char* what) {
                result = std::string("-human ") + what + " not reproduced: " + (ht.failed() ? ht.failed() : "?");
                return h3::play::kStop;
            };
            static const char* const kProbeNames[4] = {"setTownContext(-1)", "a town cell -1 next to the hero",
                                                        "a hero cell -1 next to the hero",
                                                        "a town cell at a point without a town"};
            // A crash probe of kinds 0..3 (see probeKind): ours first, then the image guarded. Ends the map.
            auto crashProbe = [&](int kind) -> int {
                const std::string name = kProbeNames[kind];
                int ov = 0;
                uint32_t fault = 0;
                if (kind == 0) {
                    ov = ht.SelectTown(-1);
                    fault = throwcatch::CallGuarded([] { e2ehuman::ImageSelectTown(-1); });
                } else {
                    const PlayerState& ps = game.players[size_t(p)];
                    HeroState& h = game.heroes[size_t(ps.currentHero)];
                    int32_t ownTown = -1;
                    const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                    if (kind == 3 && pt.count > 0) ownTown = pt.towns[script() % uint32_t(std::min(int(pt.count), 48))];
                    h3::map::MapBody& mb = game.map.map.body;
                    const int32_t size = mb.size;
                    // A free land cell near the hero (rings 1..3; a hero at the start stands in a town's entrance),
                    // not south of it: the last step onto a trigger heading south needs enterableFromNorth
                    // (validMove), so the path most likely enters from below or the side.
                    int64_t found = -1;
                    const int32_t start = int32_t(script() % 7);
                    for (int32_t ring = 1; ring <= 3 && found < 0 && !(h.flags & 0x40000) && (kind != 3 || ownTown >= 0); ++ring)
                        for (int32_t k = 0; k < (2 * ring + 1) * (2 * ring + 1) && found < 0; ++k) {
                            const int32_t side = 2 * ring + 1;
                            const int32_t kk = (k + start) % (side * side);
                            const int32_t dx = kk % side - ring, dy = kk / side - ring;
                            if (std::max(std::abs(dx), std::abs(dy)) != ring || dy > 0) continue;
                            const int32_t x = h.x + dx, y = h.y + dy;
                            if (x < 0 || y < 0 || x >= size || y >= size) continue;
                            const int64_t i = (int64_t(h.z) * size + y) * size + x;
                            const h3::map::MapCell& c = mb.cells[size_t(i)];
                            if (c.objectType == 0 && c.terrain < 8 && !(c.flags & 0x100)) found = i;
                        }
                    if (found < 0) {
                        ++crashProbes[name + ": skipped (no free cell next to a hero on land, or no town)"];
                        if (probeMode) probeSkipped();
                        return 0;
                    }
                    h3::map::MapCell& c = mb.cells[size_t(found)];
                    const int32_t savedType = c.objectType;
                    const uint16_t savedFlags = c.flags;
                    const uint32_t savedSetup = c.setup;
                    c.objectType = kind == 2 ? 34 : 98;
                    c.flags = uint16_t(c.flags | 0x1000);
                    c.setup = kind == 3 ? uint32_t(ownTown) : 0xffffffffu;
                    uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(s.ls->fm + 0xd0)) + size_t(found) * 0x26;
                    std::memcpy(ic, &c.setup, 4);
                    std::memcpy(ic + 0x0c, &c.flags, 2);
                    std::memcpy(ic + 0x1e, &c.objectType, 4);
                    h.movement = 1500;  // enough for the step on both sides
                    nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), h);
                    const int32_t x = int32_t(found % size), y = int32_t(found / size % size);
                    const uint32_t target = h3::adv::MakePoint(x, y, h.z);
                    // The route seeded first on the unchanged cell (processMapSelect's first click: showRoute) towards a
                    // blocked cell the search cannot reach, so it runs to its end (complete) and the move's seedTo
                    // does not search the hacked cell again.
                    c.objectType = savedType;
                    c.flags = savedFlags;
                    c.setup = savedSetup;
                    std::memcpy(ic, &c.setup, 4);
                    std::memcpy(ic + 0x0c, &c.flags, 2);
                    std::memcpy(ic + 0x1e, &c.objectType, 4);
                    uint32_t seedTarget = target;
                    for (int64_t i = int64_t(h.z) * size * size, e = i + int64_t(size) * size; i < e; ++i)
                        if ((mb.cells[size_t(i)].flags & 0x100) && !(mb.cells[size_t(i)].flags & 0x1000)) {
                            seedTarget = h3::adv::MakePoint(int32_t(i % size), int32_t(i / size % size), h.z);
                            break;
                        }
                    if (ht.ShowRouteTo(seedTarget) == kNotReproduced) {
                        ++crashProbes[name + ": skipped (showRoute not reproduced)"];
                        result = "-crash probe: showRoute not reproduced";
                        return h3::play::kStop;
                    }
                    e2ehuman::ImageShowRouteTo(g, p, seedTarget);
                    c.objectType = kind == 2 ? 34 : 98;
                    c.flags = uint16_t(c.flags | 0x1000);
                    c.setup = kind == 3 ? uint32_t(ownTown) : 0xffffffffu;
                    std::memcpy(ic, &c.setup, 4);
                    std::memcpy(ic + 0x0c, &c.flags, 2);
                    std::memcpy(ic + 0x1e, &c.objectType, 4);
                    setInterrupt(false);
                    bool moved = false;
                    ov = ht.MoveHero(target, moved);
                    fault = throwcatch::CallGuarded([&] { e2ehuman::ImageMoveHero(target); });
                }
                const std::string why = ht.failed() ? ht.failed() : "?";
                if (ov == kNotReproduced && fault == EXCEPTION_ACCESS_VIOLATION) {
                    char at[16];
                    std::snprintf(at, sizeof at, "0x%08x", throwcatch::g_faultAt);
                    ++crashProbes[name + ": the image faulted at " + at + ", ours refused (" + why + ")"];
                    return h3::play::kStop;
                }
                if (ov == kNotReproduced && fault == 0) {  // a step ours does not model: not compared (as a refusal)
                    ++crashProbes[name + ": ours refused, the image ran (" + why + ")"];
                    result = "-crash probe: " + name + ": ours refused (" + why + "), the image ran";
                    return h3::play::kStop;
                }
                if (ov != kNotReproduced && fault == 0) {  // the move stopped short of the cell: compared, tried again
                    ++crashProbes[name + ": both ran"];
                    if (probeMode) probeSkipped();
                    compare(kProbeNames[kind], ov);
                    return h3::play::kStop;
                }
                char f[16];
                std::snprintf(f, sizeof f, "0x%08x", fault);
                char at[16];
                std::snprintf(at, sizeof at, "0x%08x", throwcatch::g_faultAt);
                result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": crash probe " + name +
                         ": ours " + (ov == kNotReproduced ? "refused (" + why + ")" : std::string("ran")) +
                         ", the image's fault " + f + " at " + at;
                ++firstDiff["crash probe: " + name];
                return h3::play::kStop;
            };
            // The out-of-range recheck (re/notes/oor-recheck-advmap.md): a hacked save's current hero at a position past
            // the map's edge (x -2, -1, width or width + 1 in turn, y kept in 1..height-2: the original's raw cell
            // reads and writes of that position stay inside the level), on both sides. A route is seeded on the map
            // first (a click before the hack); then the selection (setHeroContext's getCell(getLocation()) invalid
            // arm GOG 0x417c6d), the walk of the route (doAdvCommand's terrain sample 0x407c87; the first step's
            // destination off the map: validMoveWithEvent 0x481bd3), a dig with full movement (processSearch's getCell
            // 0x40ee1d) and a town of the player put past the map's edge too and viewed (doAdvCommand VIEW_TOWN's
            // getCell 0x4082b4). Each step compared; the map ends after the probe.
            auto offMapProbe = [&]() -> int {
                const int k = offMapProbes++;
                const std::string prefix = "an off-map hero (" + std::to_string(k % 4) + "): ";
                PlayerState& ps = game.players[size_t(p)];
                const int32_t id = ps.currentHero;
                HeroState& h = game.heroes[size_t(id)];
                h3::map::MapBody& mb = game.map.map.body;
                const int32_t size = mb.size;
                if (size < 4) return 0;
                // A free land cell two to four cells away for the route.
                int64_t found = -1;
                for (int32_t ring = 2; ring <= 4 && found < 0 && !(h.flags & 0x40000); ++ring)
                    for (int32_t dy = -ring; dy <= ring && found < 0; ++dy)
                        for (int32_t dx = -ring; dx <= ring && found < 0; ++dx) {
                            if (std::max(std::abs(dx), std::abs(dy)) != ring) continue;
                            const int32_t x = h.x + dx, y = h.y + dy;
                            if (x < 0 || y < 0 || x >= size || y >= size) continue;
                            const int64_t i = (int64_t(h.z) * size + y) * size + x;
                            const h3::map::MapCell& c = mb.cells[size_t(i)];
                            if (c.objectType == 0 && c.terrain < 8 && !(c.flags & 0x100)) found = i;
                        }
                uint32_t target = 0;
                if (found >= 0) {
                    target = h3::adv::MakePoint(int32_t(found % size), int32_t(found / size % size), h.z);
                    if (ht.ShowRouteTo(target) == kNotReproduced) {
                        ++crashProbes[prefix + "showRoute not reproduced"];
                        found = -1;
                    } else {
                        e2ehuman::ImageShowRouteTo(g, p, target);
                    }
                }
                static const int32_t kX[4] = {0, -1, 1, -2};  // 0 and 1: past the width (size + k)
                const int32_t nx = k % 4 == 0 || k % 4 == 2 ? size + kX[k % 4] : kX[k % 4];
                const int32_t ny = std::min(std::max<int32_t>(h.y, 1), size - 2);
                h.x = int16_t(nx);
                h.y = int16_t(ny);
                h.movement = h.maxMovement;
                nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                auto step = [&](const std::string& what, const std::function<int()>& mine,
                                const std::function<void()>& image) -> int {
                    const int ov = mine();
                    if (ov == kNotReproduced) {
                        ++crashProbes[prefix + what + ": ours refused (" + (ht.failed() ? ht.failed() : "?") + ")"];
                        result = "-" + prefix + what + " not reproduced";
                        return h3::play::kStop;
                    }
                    if (!Guarded([&] { image(); })) {
                        ++crashProbes[prefix + what + ": the image faulted"];
                        result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + prefix + what +
                                 ": the image faulted where ours ran";
                        return h3::play::kStop;
                    }
                    ++crashProbes[prefix + what + ": both ran"];
                    if (compare((prefix + what).c_str(), ov) != 0) return h3::play::kStop;
                    return ov == h3::play::kStop ? h3::play::kStop : 0;
                };
                if (int sv = step("select", [&] { return ht.SelectHero(id); }, [&] { e2ehuman::ImageSelectHero(id); }))
                    return sv;
                if (found >= 0) {  // ADV_COMMAND_MOVE_HERO to the route's target (it falls through into WALK_ROUTE)
                    bool moved = false;
                    setInterrupt(false);
                    if (int sv = step("move", [&] { return ht.MoveHero(target, moved); },
                                      [&] { e2ehuman::ImageMoveHero(target); }))
                        return sv;
                } else {
                    ++crashProbes[prefix + "move: no free cell for a route"];
                }
                if (game.players[size_t(p)].currentHero == id) {
                    HeroState& dh = game.heroes[size_t(id)];
                    dh.movement = dh.maxMovement;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), dh);
                    if (int sv = step("dig", [&] { return ht.Dig(); }, [] { e2ehuman::ImageDig(); })) return sv;
                }
                const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                if (pt.count > 0) {
                    const int32_t town = pt.towns[0];
                    if (town >= 0 && size_t(town) < game.towns.size()) {
                        h3::game::TownState& t = game.towns[size_t(town)];
                        t.x = uint8_t(k % 2 ? size + 1 : 255);  // past the width (255: the byte's largest)
                        uint8_t* it = const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) +
                                      size_t(town) * h3::game::kTownStateSize;
                        it[0x05] = t.x;
                        if (int sv = step("select a town past the edge", [&] { return ht.SelectTown(town); },
                                          [&] { e2ehuman::ImageSelectTown(town); }))
                            return sv;
                        if (int sv = step("view a town past the edge", [&] { return ht.ViewTown(&windows); },
                                          [] { e2ehuman::ImageViewTown(); }))
                            return sv;
                    }
                }
                return h3::play::kStop;
            };
            // SP-07: townGate's frame for a cast (SpellWindows::gate): the image's addresses, and every frame word ours
            // asks for (one the engine cannot know) drawn here and armed in the image, whose next read past 0..3 then
            // takes it (e2ehuman::GateWordArm). gateCheck: the movement costs townGate read on both sides alike.
            static test::Tick<uint32_t> gateTick{"gateTick"};
            // Block A7 (the HD stand): HD.SoD's Town Portal question answered alike on both sides (no in three:
            // nothing happens), its texts compared in gateCheck.
            static int portalTick = 0;
            std::vector<std::string> ourPortalQuestions;
            auto armGate = [&](h3::play::HumanTurn::SpellWindows& c) {
                e2ehuman::GateFrameOf(c, g);
#ifdef H3_HD_STAND
                ourPortalQuestions.clear();
                e2ehuman::ImagePortalQuestions();
                c.portalAnswer = ++portalTick % 3 != 0;
                c.confirmTownPortal = [&ourPortalQuestions, answer = c.portalAnswer](const std::string& text) {
                    ourPortalQuestions.push_back(text);
                    return answer;
                };
#endif
                c.gate.word = [&](int32_t at) {
                    static const uint32_t kGateWords[12] = {0, 1, 199, 200, 300, 301, 0xffffffffu, 0xfffffed4u,
                                                            0x7fffffffu, 0x80000000u, 1500, 0x0019fd00u};
                    const uint32_t w = kGateWords[++gateTick % 12];
                    e2ehuman::GateWordArm(w);
                    ++spellStates["town portal: a frame word armed"];
                    ++spellStates["town portal: a frame word armed (level " + std::to_string(at) + ")"];
                    return w;
                };
            };
            // With HD's Town Portal question its LoHook on townGate's entry leaves its own stack in the frame: a word past
            // 0..3 (a hacked save's level) is then HD's, another every run. The image takes the word ours used.
            auto armHooked = [&]([[maybe_unused]] int readsBefore) {
#ifdef H3_HD_STAND
                const uint32_t cost = ht.gateCost();
                if (h3::mod::Current().hd.sodTownPortalConfirm && ht.gateReads() != readsBefore && cost != 300 &&
                    cost != 200) {
                    e2ehuman::GateWordArm(cost);
                    ++spellStates["town portal: ours' frame word armed (HD's question on)"];
                }
#endif
            };
            auto gateCheck = [&](int readsBefore) -> bool {
                const e2ehuman::GateRead ir = e2ehuman::ImageGateRead();
                const int ourReads = ht.gateReads() - readsBefore;
                // The town's name in braces: the question's text is HD.Ini.Txt's (the stand's HD is Russian, ours
                // English), its argument the same.
                std::vector<std::string> ourQuestions;
                ourQuestions.swap(ourPortalQuestions);
                ourQuestions = PortalTowns(ourQuestions);
                const std::vector<std::string> imageQuestions = PortalTowns(e2ehuman::ImagePortalQuestions());
                if (ourQuestions != imageQuestions) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                             ": HD's Town Portal question: image " + std::to_string(imageQuestions.size()) + " (" +
                             (imageQuestions.empty() ? "" : imageQuestions[0]) + "), ours " +
                             std::to_string(ourQuestions.size()) + " (" + (ourQuestions.empty() ? "" : ourQuestions[0]) + ")";
                    ++firstDiff["human spell: HD's Town Portal question"];
                    return false;
                }
                if (!ourQuestions.empty()) ++spellStates[ourQuestions.size() == 1 ? "HD's Town Portal question" : "HD's Town Portal questions"];
                if (ir.reads == ourReads && (ourReads == 0 || ir.word == ht.gateCost())) {
                    if (ourReads > 0) ++spellStates["town portal: movement cost read"];
                    return true;
                }
                result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                         ": townGate's movement cost: image " + std::to_string(ir.reads) + " reads, word " +
                         std::to_string(ir.word) + "; ours " + std::to_string(ourReads) + ", " +
                         std::to_string(ht.gateCost());
                ++firstDiff["human spell: townGate's movement cost"];
                return false;
            };
            // A grid cast on both sides, compared as a command.
            auto castBoth = [&](h3::play::HumanTurn::SpellWindows& c, const char* what) -> int {
                armGate(c);
                const int readsBefore = ht.gateReads();
                const int v = ht.CastSpell(c);
                if (v == kNotReproduced) return refused(what);
                armHooked(readsBefore);
                if (!Guarded([&] { e2ehuman::ImageCastSpell(c, ht.doorReturn()); })) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + what +
                             ": checkCastSpell faulted in the image";
                    return h3::play::kStop;
                }
                if (!gateCheck(readsBefore)) return h3::play::kStop;
                if (c.spell != 0x7801) ++humanSpells[c.spell];
                return compare(what, v);
            };
            // SP-07: the enumerated grid of the adventure spells, once per game on its first human turn with a hero:
            // spell (0..9) x school level (0..3 and a hacked save's 4, 5, 127, -1, -128, 15, 18, 26, 6, 12, 16, 28:
            // past the tables; a negative byte counts as none (hero::getSpellLevel's max), 127 reads a text address
            // as the cost; for Town Portal the words of townGate's frame, see HumanTurn::TownGateFrameWord - 6, 12,
            // 16 and 28 cost little and read words only the host knows) x place
            // (as it stands, a map corner, a map border, beside water, the underground, the boat's flag on land,
            // beside an own town, the map's centre) x situation (mana and movement plenty; mana and movement exactly
            // the costs; movement 0; mana one below the cost and movement 199). Each case is set up on both sides (the
            // hero teleported there as a remote move, the view centred on it, the schools, mana, movement and the
            // Dimension Door casts written; boats for Summon / Scuttle Boat), cast through the windows' choices (a
            // cell around the hero for Dimension Door, a boat's cell for Scuttle Boat, a town of the list or cancel
            // for Town Portal) and compared as a command, with townGate's frame word compared too. 5120 cases; a game
            // takes its share of a fixed shuffle (see kGridOrder).
            if (spells && !gridDone && game.players[size_t(p)].heroCount > 0) {
                gridDone = true;
                static const int8_t kGridLevels[16] = {0, 1, 2, 3, 4, 5, 127, -1, -128, 15, 18, 26, 6, 12, 16, 28};
                static const int8_t kGridCasts[10] = {0, 0, 1, 1, 2, 3, 4, 5, -1, 127};
                static const int8_t kDoorOffsets[8][2] = {{0, 0}, {1, 0}, {0, -1}, {-2, 2}, {3, -3}, {-9, -8}, {9, 8}, {5, 0}};
                static constexpr uint32_t kGridSize = 10 * 16 * 8 * 4;
                // A fixed shuffle of the grid, so that each game's share spans every dimension; a game takes every
                // 104th case of it (phase: its map index): the sample's 12 to 13 games ~600 cases; under H3_FULL
                // every map plays (no quarter), so the 412 maps run every phase about four times (~20000 cases).
                // CMB-T01: a stride of 8 under H3_FULL gave each of the 412 games 640 cases (about a minute each) and
                // the runner's parts no result in 120 min.
                static const std::vector<uint32_t> kGridOrder = [] {
                    std::vector<uint32_t> o(kGridSize);
                    for (uint32_t i = 0; i < kGridSize; ++i) o[i] = i;
                    std::mt19937 shuffle(0x5907u);
                    for (uint32_t i = kGridSize - 1; i > 0; --i) std::swap(o[i], o[shuffle() % (i + 1)]);
                    return o;
                }();
                const uint32_t stride = 104u;
                const uint32_t phase = uint32_t(test::Item().item) % stride;
                const h3::map::MapBody& gb = game.map.map.body;
                auto freeLand = [&](int32_t x, int32_t y, int32_t z) {
                    if (x < 0 || y < 0 || x >= gb.size || y >= gb.size || z < 0 || z > int32_t(gb.underground)) return false;
                    const h3::map::MapCell& c = gb.cells[size_t((int64_t(z) * gb.size + y) * gb.size + x)];
                    return c.terrain < 8 && c.objectType == 0 && (c.flags & 0xff00) == 0;
                };
                // The free land cell nearest to (x, y, z) within 12 cells (ring by ring), else none.
                auto nearestLand = [&](int32_t x, int32_t y, int32_t z, int32_t& ox, int32_t& oy) {
                    for (int32_t r = 0; r <= 12; ++r)
                        for (int32_t dy = -r; dy <= r; ++dy)
                            for (int32_t dx = -r; dx <= r; ++dx) {
                                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                                if (freeLand(x + dx, y + dy, z)) {
                                    ox = x + dx, oy = y + dy;
                                    return true;
                                }
                            }
                    return false;
                };
                for (uint32_t k = phase; k < kGridSize; k += stride) {
                    const uint32_t n = kGridOrder[k];  // sub (below): the windows' and the places' minor choices
                    const PlayerState& ps = game.players[size_t(p)];
                    if (ps.heroCount <= 0 || ps.heroCount > 8) break;
                    if (ps.currentHero < 0) {  // the first hero selected (both sides)
                        const int32_t pick = ps.heroes[0];
                        // Ours first (CMB-T01: a route search the original never ends is refused by ours; the
                        // image is not asked then).
                        const int sv = ht.SelectHero(pick);
                        if (sv == kNotReproduced) return refused("spell grid: select");
                        e2ehuman::ImageSelectHero(pick);
                        if (compare("spell grid: select", sv) != 0) return h3::play::kStop;
                        if (ps.currentHero < 0) break;
                    }
                    const int32_t id = ps.currentHero;
                    const int32_t spell = int32_t(n % 10);
                    const int8_t level = kGridLevels[(n / 10) % 16];
                    const uint32_t place = (n / 160) % 8, situation = (n / 1280) % 4, sub = (n * 2654435761u >> 8) % 24;
                    HeroState& gh = game.heroes[size_t(id)];
                    // The place: the hero teleported there (a remote move: no record), the view centred on it.
                    int32_t tx = gh.x, ty = gh.y, tz = gh.z;
                    bool placed = place == 0 || place == 5;
                    const int32_t size = gb.size;
                    if (place == 1) {
                        const int32_t c = int32_t(sub % 4);
                        placed = nearestLand(c % 2 ? size - 1 : 0, c / 2 ? size - 1 : 0, gh.z, tx, ty);
                    } else if (place == 2) {
                        static const int32_t kEdge[4][2] = {{1, 0}, {2, 1}, {1, 2}, {0, 1}};  // halves: 0, middle, end
                        const int32_t* e = kEdge[sub % 4];
                        const int32_t ex = e[0] == 0 ? 0 : e[0] == 2 ? size - 1 : size / 2;
                        const int32_t ey = e[1] == 0 ? 0 : e[1] == 2 ? size - 1 : size / 2;
                        placed = nearestLand(ex, ey, gh.z, tx, ty);
                    } else if (place == 3) {
                        std::vector<std::pair<int32_t, int32_t>> shore;
                        for (int32_t y = 0; y < size; ++y)
                            for (int32_t x = 0; x < size; ++x) {
                                if (!freeLand(x, y, gh.z)) continue;
                                bool wet = false;
                                for (int32_t dy = -1; dy <= 1 && !wet; ++dy)
                                    for (int32_t dx = -1; dx <= 1 && !wet; ++dx) {
                                        const int32_t wx = x + dx, wy = y + dy;
                                        if (wx < 0 || wy < 0 || wx >= size || wy >= size) continue;
                                        wet = gb.cells[size_t((int64_t(gh.z) * size + wy) * size + wx)].terrain == 8;
                                    }
                                if (wet) shore.push_back({x, y});
                            }
                        if (!shore.empty()) {
                            const auto& sc = shore[(n / 10 * 7919u) % shore.size()];
                            tx = sc.first, ty = sc.second;
                            placed = true;
                        }
                    } else if (place == 4) {
                        tz = gb.underground ? 1 : 0;
                        placed = gb.underground && nearestLand(gh.x, gh.y, 1, tx, ty);
                    } else if (place == 6) {
                        std::vector<int32_t> own;
                        for (size_t ti = 0; ti < game.towns.size(); ++ti)
                            if (int8_t(game.towns[ti].owner) == p) own.push_back(int32_t(ti));
                        if (!own.empty()) {
                            const h3::game::TownState& ot = game.towns[size_t(own[sub % own.size()])];
                            tz = ot.z;
                            placed = nearestLand(int32_t(ot.x) - 1, int32_t(ot.y) + 1, ot.z, tx, ty);
                        }
                    } else if (place == 7) {
                        placed = nearestLand(size / 2, size / 2, gh.z, tx, ty);
                    }
                    if (!placed) {
                        tx = gh.x, ty = gh.y, tz = gh.z;
                        ++spellStates["grid: place unavailable (as it stands)"];
                    }
                    if (tx != gh.x || ty != gh.y || tz != gh.z) {
                        const uint32_t to = h3::adv::MakePoint(tx, ty, tz);
                        if (h3::adv::TeleportTo(ht.worlds().spells, id, to, true, false, false) != 0)
                            return refused("spell grid: teleportTo");
                        if (!Guarded([&] {
                                ref::CallThis<void>(aiturn::kTeleportTo, static_cast<void*>(aiturn::ImageAdv()),
                                                    static_cast<void*>(nmtest::HeroAt(g, id)), to,
                                                    static_cast<const char*>(nullptr), 1, 0, 0);
                            })) {
                            result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                     ": spell grid: teleportTo faulted in the image";
                            return h3::play::kStop;
                        }
                        if (compare("spell grid: teleport", 0) != 0) return h3::play::kStop;
                    }
                    session.adv.radarOrigin = h3::adv::MakePoint(gh.x - 9, gh.y - 8, gh.z);
                    nmtest::Put32(ImageAdv() + 0xe4, session.adv.radarOrigin);
                    // The hero: every adventure spell, the four schools at the level, the casts of Dimension Door.
                    for (int32_t sp = 0; sp < 10; ++sp) gh.learnedSpells[sp] = gh.availableSpells[sp] = 1;
                    for (const int32_t school : {14, 15, 16, 17}) {
                        if (level != 0 && gh.secSkill[school] == 0 && gh.secSkillCount < 8)
                            gh.secSkillPosition[school] = int8_t(++gh.secSkillCount);
                        gh.secSkill[school] = level;
                    }
                    gh.dimDoorCastCount = kGridCasts[(n / 7) % 10];
                    if (place == 5) gh.flags |= 0x40000u;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), gh);
                    {
                        // OOR-12: a hacked save's current hero other than -1 outside the heroes: getCurrHero's
                        // &m_heroes[id] is read unchecked past the 156 heroes (checkCastSpell, doAdvCommand's walk):
                        // not modelled, ours refuses the spellbook's ground, the castable list and the walk; -1 is no
                        // hero (the ground -1, no castable spell, no walk).
                        static test::Tick<uint32_t> oorTick{"oor12CurrentHero"};
                        if (++oorTick <= 6) {
                            int32_t& cur = game.players[size_t(p)].currentHero;
                            const int32_t savedCur = cur;
                            std::string oorBad;
                            // OOR-12a: the image's game::getHero GOG 0x4317d0 (getCurrHero's body) on the same ids:
                            // NULL only for -1, else &m_heroes[id] with no check - past the heroes for every id ours
                            // refuses (the pointer arithmetic only; nothing is read through it).
                            const bool gog = ref::CurrentBuild() == ref::Build::Gog;
                            constexpr uint32_t kGetHeroGog = 0x4317d0;
                            const uint32_t first = uint32_t(uintptr_t(nmtest::HeroAt(g, 0)));
                            const uint32_t stride = uint32_t(uintptr_t(nmtest::HeroAt(g, 1))) - first;
                            const uint32_t end = first + stride * uint32_t(game.heroes.size());
                            for (const int32_t bad : {int32_t(game.heroes.size()), 200, -2, -128, 0x7fffffff}) {
                                cur = bad;
                                if (ht.SpellbookTerrain() || ht.CastableSpells())
                                    oorBad = "the current hero " + std::to_string(bad) + " was not refused";
                                if (gog) {
                                    const uint32_t image = uint32_t(uintptr_t(ref::CallThis<uint8_t*>(kGetHeroGog, g, bad)));
                                    if (image != first + stride * uint32_t(bad) || (image >= first && image < end))
                                        oorBad = "the image's getHero(" + std::to_string(bad) + ") is not past the heroes";
                                }
                            }
                            if (gog && ref::CallThis<uint8_t*>(kGetHeroGog, g, -1) != nullptr)
                                oorBad = "the image's getHero(-1) is not NULL";
                            cur = -1;
                            const std::optional<int32_t> none = ht.SpellbookTerrain();
                            const std::optional<std::vector<int32_t>> noSpells = ht.CastableSpells();
                            if (!none || *none != -1 || !noSpells || !noSpells->empty())
                                oorBad = "the current hero -1: not the no-hero answers";
                            cur = savedCur;
                            // OOR-12a: doAdvCommand's walk sample (GOG 0x407cb7) - play::WalkSampleSet against the
                            // image's own pieces: the ground byte of advManager::getCell GOG 0x412bd0's cell, replaced
                            // by 10 when isFlying(0): not in a boat (+0x105 bit 18) and the Fly power (+0x112) set or
                            // hero::isWieldingArtifact GOG 0x4d91f0 (the Angel Wings, 72). Boat, power and wings in
                            // every combination (the App's sample took the power alone before).
                            if (gog) {
                                const h3::game::HeroTables& tabs = *ht.worlds().vw.own->tables;
                                const uint32_t savedFlags = gh.flags;
                                const int32_t savedFly = gh.flyPower;
                                const h3::game::HeroArtifact savedShoulders = gh.bodyArtifacts[1];
                                uint8_t* const heroImage = nmtest::HeroAt(g, id);
                                for (int k = 0; k < 12 && oorBad.empty(); ++k) {
                                    gh.flags = (k & 1) ? (savedFlags | 0x40000u) : (savedFlags & ~0x40000u);
                                    gh.flyPower = (k & 2) ? int32_t(k % 3) : -1;
                                    if (k & 4) gh.bodyArtifacts[1] = {72, -1};
                                    else gh.bodyArtifacts[1] = savedShoulders;
                                    nmtest::WriteHero(heroImage, gh);
                                    const std::optional<int32_t> ours = h3::play::WalkSampleSet(game, gh, tabs);
                                    const uint8_t* cellImage = ref::CallThis<const uint8_t*>(
                                        ref::Addr{0x412b30, 0} /* GOG 0x412bd0 */, static_cast<void*>(aiturn::ImageAdv()),
                                        h3::adv::MakePoint(gh.x, gh.y, gh.z));
                                    const bool boat = (gh.flags & 0x40000u) != 0;
                                    const bool flying =
                                        !boat && (gh.flyPower != -1 ||
                                                  ref::CallThis<uint8_t>(ref::Addr{0x4d9460, 0} /* GOG 0x4d91f0 */, static_cast<void*>(heroImage), 72) != 0);
                                    const int32_t expected = flying ? 10 : int32_t(int8_t(cellImage[4]));
                                    if (!ours || *ours != expected)
                                        oorBad = "walk sample set (boat " + std::to_string(boat) + ", fly " +
                                                 std::to_string(gh.flyPower) + ", wings " + std::to_string((k & 4) != 0) +
                                                 "): ours " + (ours ? std::to_string(*ours) : std::string("refused")) +
                                                 ", image " + std::to_string(expected);
                                }
                                gh.flags = savedFlags;
                                gh.flyPower = savedFly;
                                gh.bodyArtifacts[1] = savedShoulders;
                                nmtest::WriteHero(heroImage, gh);
                            }
                            if (!oorBad.empty()) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": OOR-12 " + oorBad;
                                return h3::play::kStop;
                            }
                        }
                    }
                    const std::optional<int32_t> gridTerrain = ht.SpellbookTerrain();
                    if (!gridTerrain) return refused("spell grid: the spellbook's ground");
                    const std::optional<int32_t> gridCost =
                        h3::adv::SpellCost(gh, spell, nullptr, *gridTerrain, *ht.worlds().vw.own->tables);
                    if (!gridCost) return refused("spell grid: the cost");
                    const int32_t cost = *gridCost;
                    auto mana = [](int32_t m) { return int16_t(m < -32768 ? -32768 : m > 32767 ? 32767 : m); };
                    static const int32_t kGridMove[4] = {-1, -2, 0, 199};
                    gh.spellPoints = situation == 1 ? mana(cost) : situation == 3 ? mana(cost - 1) : mana(std::max(cost, 999));
                    gh.movement = situation == 0 ? gh.maxMovement : situation == 1 ? (level == 3 ? 200 : 300) : kGridMove[situation];
                    nmtest::WriteHero(nmtest::HeroAt(g, id), gh);
                    // Summon Boat / Scuttle Boat: two cases in three get a boat on water within 3 (or 14) cells.
                    uint32_t gridBoat = 0;
                    if ((spell == 0 || spell == 1) && sub % 3 != 2) {
                        const int32_t reach = sub % 3 == 1 ? 14 : 3;
                        std::vector<std::pair<int32_t, int32_t>> water;
                        for (int32_t dy = -reach; dy <= reach; ++dy)
                            for (int32_t dx = -reach; dx <= reach; ++dx) {
                                if (reach > 3 && dx > -10 && dx < 10 && dy > -9 && dy < 9) continue;
                                const int32_t x = gh.x + dx, y = gh.y + dy;
                                if (x < 0 || y < 0 || x >= size || y >= size) continue;
                                const h3::map::MapCell& wc = gb.cells[size_t((int64_t(gh.z) * size + y) * size + x)];
                                if (wc.terrain == 8 && wc.objectType == 0 && !(wc.flags & 0x1000)) water.push_back({x, y});
                            }
                        if (!water.empty()) {
                            const auto& at = water[(n * 31u) % water.size()];
                            const int32_t owner = n % 3 ? p : -1;
                            const int8_t type = int8_t(n % 3);
                            h3::adv::OwnershipContext boatContext;
                            boatContext.tables = &s.tables;
                            boatContext.townConstants = &s.townConsts;
                            boatContext.localPlayer = p;
                            int32_t bid = -1;
                            if (h3::adv::CreateBoat(game, at.first, at.second, gh.z, owner, true, type, boatContext, bid) == 0) {
                                constexpr ref::Addr kImageCreateBoat = {0x4baf10, 0};  // thiscall game::createBoat
                                int32_t theirs = -2;
                                if (!Guarded([&] {
                                        theirs = ref::CallThis<int32_t>(kImageCreateBoat, static_cast<void*>(g), at.first,
                                                                        at.second, int32_t(gh.z), owner, 1, int(type));
                                    }) ||
                                    theirs != bid) {
                                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                             ": the spell grid's createBoat";
                                    return h3::play::kStop;
                                }
                                if (bid >= 0) gridBoat = h3::adv::MakePoint(at.first, at.second, gh.z);
                                ++spellStates[reach > 3 ? "grid: a boat out of view" : "grid: a boat near"];
                            }
                        }
                    }
                    // The windows' choices.
                    h3::play::HumanTurn::SpellWindows c;
                    const std::optional<std::vector<int32_t>> castable = ht.CastableSpells();
                    if (!castable) return refused("spell grid: spellbook");
                    c.spell = std::find(castable->begin(), castable->end(), spell) != castable->end() ? spell : 0x7801;
                    c.hovered = true;
                    c.click = sub % 5 != 4;
                    const int8_t* off = kDoorOffsets[sub % 8];
                    c.hoverX = 9 + off[0];
                    c.hoverY = 8 + off[1];
                    if (spell == 1) {  // Scuttle Boat: a boat's cell in the view (the one put there first), else as above
                        const uint32_t origin = session.adv.radarOrigin;
                        std::vector<std::pair<int32_t, int32_t>> boatCells;
                        for (int32_t vy = 0; vy < 17; ++vy)
                            for (int32_t vx = 0; vx < 19; ++vx) {
                                const int32_t x = h3::adv::PointX(origin) + vx, y = h3::adv::PointY(origin) + vy,
                                              z = h3::adv::PointZ(origin);
                                if (x < 0 || y < 0 || x >= size || y >= size) continue;
                                const h3::map::MapCell& cell = gb.cells[size_t((int64_t(z) * size + y) * size + x)];
                                if (cell.objectType == 8 && (cell.flags & 0x1000)) boatCells.push_back({vx, vy});
                            }
                        if (!boatCells.empty() && sub % 4 != 3) {
                            const auto& bc = boatCells[sub % boatCells.size()];
                            c.hoverX = bc.first;
                            c.hoverY = bc.second;
                        }
                    }
                    const std::vector<int32_t> towns = ht.GateTowns();
                    const size_t ti = sub % (towns.size() + 1);
                    c.townIndex = ti == towns.size() ? -1 : int32_t(ti);
                    ++spellStates["grid: spell " + std::to_string(spell) + (c.spell == 0x7801 ? " (not castable)" : "")];
                    ++spellStates["grid: school level " + std::to_string(level)];
                    ++spellStates["grid: place " + std::to_string(place)];
                    ++spellStates["grid: situation " + std::to_string(situation)];
                    if (gridBoat) ++spellStates["grid: boats made"];
                    const int gv = castBoth(c, "spell grid");
                    if (place == 5) {
                        HeroState& bh = game.heroes[size_t(id)];
                        bh.flags &= ~0x40000u;
                        nmtest::WriteHero(nmtest::HeroAt(g, id), bh);
                    }
                    if (gv == h3::play::kStop) return h3::play::kStop;
                    ++gridCases;
                }
            }
            int commands = spells || g_cheatsMode ? int(4 + script() % 8) : int(script() % 6);
            if (probeKind >= 0 && probeKind < 4 && commands == 0) commands = 1;  // the probe's command
            for (int round = 0;; ++round) {
                for (int k = 0; k < commands; ++k) {
                    const PlayerState& ps = game.players[size_t(p)];
                    if (ps.heroCount <= 0 || ps.heroCount > 8) break;
                    const int32_t pick = ps.heroes[script() % uint32_t(ps.heroCount)];
                    const char* what = "select";
                    int v = 0;
                    if (ps.currentHero != pick || script() % 2 == 0) {
                        // Half the time through doAdvCommand's SELECT_HERO arm: the pointer on the hero's cell.
                        const HeroState& ph = game.heroes[size_t(pick)];
                        const h3::map::MapBody& mb = game.map.map.body;
                        const int64_t at = (int64_t(ph.z) * mb.size + ph.y) * mb.size + ph.x;
                        const uint32_t point = h3::adv::MakePoint(ph.x, ph.y, ph.z);
                        // Ours first, as the moves (CMB-T01): setHeroContext's seedTo of a hacked movement on a large
                        // map never ends in the original; ours refuses it and the image is not asked then. The
                        // doAdvCommand arm needs the image's view on the hero's level (ImageCellCommand's check).
                        if (round12() % 2 == 0 && at >= 0 && at < int64_t(mb.cells.size()) &&
                            mb.cells[size_t(at)].objectType == 34 && int32_t(mb.cells[size_t(at)].setup) == pick &&
                            e2ehuman::ImageViewLevel() == h3::adv::PointZ(point)) {
                            v = ht.SelectCommand(4, point);
                            if (v != kNotReproduced) e2ehuman::ImageCellCommand(4, point);
                            ++humanCommands["select hero (doAdvCommand)"];
                        } else {
                            v = ht.SelectHero(pick);
                            if (v != kNotReproduced) e2ehuman::ImageSelectHero(pick);
                        }
                    }
                    // Every fifth selection the waiting player's context on both sides (setTownContext /
                    // setHeroContext with waitingPlayer 1: the local player's record; doNetCombat's and
                    // playRecordedEvents' calls; branch coverage round 18): every other time a town of the player
                    // first, then the hero again.
                    if (v == 0 && ps.currentHero == pick && ++waitingContexts % 5 == 0) {
                        int32_t town = -1;
                        if (waitingContexts % 10 == 0)
                            for (size_t ti = 0; ti < game.towns.size(); ++ti)
                                if (int8_t(game.towns[ti].owner) == p) {
                                    town = int32_t(ti);
                                    break;
                                }
                        // oor-recheck (town-ai, its own stream): one such town in three stands off the map by its
                        // record (x byte 255, a hacked save) on both sides for the call: setTownContext's ambient
                        // terrain reads getCell's invalid-point arm, cell (0,0,0) (GOG 0x417a8a). Put back after.
                        static test::Stream offMapStream(0x417a8a);
                        uint8_t savedX = 0;
                        const bool offMap = town >= 0 && offMapStream() % 3 == 0;
                        if (offMap) {
                            savedX = game.towns[size_t(town)].x;
                            game.towns[size_t(town)].x = 255;
                            aiturn::ImageTown(g, size_t(town))[5] = 255;
                            ++humanCommands["the waiting player's context, its town off the map (oor-recheck)"];
                        }
                        // Ours first, as the moves: what it does not reproduce the image is not asked to run
                        // either. CMB-T01: a hacked movement (-1: 65535 in the records' 16-bit field) on a large map
                        // wraps the route search's 16-bit costs and the original's seedTo never ends (SeedPosition's
                        // pop limit refuses it); the image's call hung the test there.
                        h3::adv::HeroContextWorld& hcw = ht.worlds().hc;
                        if (town >= 0 && h3::adv::SetTownContext(hcw, town, true, true) != 0) v = h3::map::kNotReproduced;
                        if (v == 0 && h3::adv::SetHeroContext(hcw, pick, 0, true, true) != 0) v = h3::map::kNotReproduced;
                        if (v == 0) e2ehuman::ImageWaitingContext(pick, town);
                        if (offMap) {
                            game.towns[size_t(town)].x = savedX;
                            aiturn::ImageTown(g, size_t(town))[5] = savedX;
                        }
                        what = "the waiting context";
                        ++humanCommands["the waiting player's context"];
                    }
                    if (probeKind >= 0 && probeKind < 4 && day + 1 == days && v == 0 && ps.currentHero >= 0) {
                        const int kind = probeKind;
                        probeKind = -1;
                        const int pv = crashProbe(kind);
                        if (pv != 0) return pv;
                    }
                    if (offMapArmed && day + 1 == days && v == 0 && ps.currentHero >= 0) {
                        offMapArmed = false;
                        if (const int pv = offMapProbe()) return pv;
                    }
                    bool moved = false;
                    int32_t boatFlagHero = -1;  // the spells mode's hero with the boat's flag for this command
                    bool boatMade = false;      // the spells mode put a boat next to the hero before this command
                    uint32_t boatAt = 0;        // its point
                    int64_t waterCell = -1;     // the hero's cell made water for this command (its terrain kept)
                    uint8_t waterWas = 0;
                    if (v == 0 && ps.currentHero >= 0 && spells) {
                        // The spells mode's hero state (see E2eGames), written to the image's hero as well.
                        HeroState& sh = game.heroes[size_t(ps.currentHero)];
                        for (int32_t sp = 0; sp < 10; ++sp) sh.learnedSpells[sp] = sh.availableSpells[sp] = 1;
                        static const int16_t kMana[] = {0, 1, 4, 5, 7, 8, 9, 10, 11, 14, 15, 16, 19, 20, 24, 25, -1, 999, 32767};
                        sh.spellPoints = script() % 3 == 0 ? int16_t(script() % 60)
                                                           : kMana[script() % (sizeof(kMana) / sizeof(kMana[0]))];
                        static const int32_t kMove[] = {0, 1, 199, 200, 201, 299, 300, 301, 1500, -1};
                        const uint32_t mv = script() % 12;
                        sh.movement = mv < 10 ? kMove[mv] : mv == 10 ? sh.maxMovement : int32_t(script() % 2000);
                        static const int8_t kCasts[] = {0, 0, 1, 1, 2, 3, 4, 5, -1, 127};
                        sh.dimDoorCastCount = kCasts[script() % 10];
                        // SP-07: one school level in six past expert (4, 5, 127, -1: a hacked save's byte; the masteries'
                        // tables are read past their four rows), counted apart from the script's stream.
                        static test::Tick<uint32_t> masteryTick{"masteryTick"};
                        for (const int32_t school : {15, 16, 17}) {  // Air, Water, Earth Magic
                            int8_t level = int8_t(script() % 4);
                            if (++masteryTick % 6 == 0) {
                                static const int8_t kOdd[] = {4, 5, 127, -1};
                                level = kOdd[(masteryTick / 6) % 4];
                                ++spellStates["school level " + std::to_string(level)];
                            }
                            if (level > 0 && sh.secSkill[school] == 0) {
                                if (sh.secSkillCount >= 8) continue;
                                sh.secSkillPosition[school] = int8_t(++sh.secSkillCount);
                            }
                            if (level > 0 || sh.secSkill[school] == 0) sh.secSkill[school] = level;
                        }
                        nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), sh);
                        ++spellStates[sh.flags & 0x40000 ? "in a boat" : "on land"];
                        if (sh.z != 0) ++spellStates["underground"];
                        for (const TownState& st : game.towns)
                            if (st.visitingHero == ps.currentHero) ++spellStates["in a town"];
                        {
                            int owned = 0, free = 0;
                            for (const TownState& st : game.towns)
                                if (st.owner == p) ++owned, free += st.visitingHero == -1;
                            ++spellStates[owned == 0 ? "towns: none owned" : free == 0 ? "towns: owned, none free" : "towns: owned and free"];
                        }
                        if (script() % 3 == 0) {
                            // A boat on a free water cell within three cells of the hero, on both sides (as a remote
                            // move: no record): Scuttle Boat's target in the view, Summon Boat's boat to bring.
                            const h3::map::MapBody& wb = game.map.map.body;
                            std::vector<std::pair<int32_t, int32_t>> water;
                            // SP-07: one boat in three far from the hero (out of Scuttle Boat's view), counted apart.
                            static test::Tick<uint32_t> farTick{"farTick"};
                            const int32_t reach = ++farTick % 3 == 0 ? 14 : 3;
                            for (int32_t dy = -reach; dy <= reach; ++dy)
                                for (int32_t dx = -reach; dx <= reach; ++dx) {
                                    if (reach > 3 && dx > -10 && dx < 10 && dy > -9 && dy < 9) continue;
                                    const int32_t x = sh.x + dx, y = sh.y + dy;
                                    if (x < 0 || y < 0 || x >= wb.size || y >= wb.size) continue;
                                    const h3::map::MapCell& wc = wb.cells[size_t((int64_t(sh.z) * wb.size + y) * wb.size + x)];
                                    if (wc.terrain == 8 && wc.objectType == 0 && !(wc.flags & 0x1000)) water.push_back({x, y});
                                }
                            if (!water.empty()) {
                                const auto& at = water[script() % water.size()];
                                const int32_t owner = script() % 2 ? p : -1;
                                const int8_t type = int8_t(script() % 3);
                                h3::adv::OwnershipContext boatContext;
                                boatContext.tables = &s.tables;
                                boatContext.townConstants = &s.townConsts;
                                boatContext.localPlayer = p;
                                int32_t id = -1;
                                if (h3::adv::CreateBoat(game, at.first, at.second, sh.z, owner, true, type, boatContext, id) == 0) {
                                    constexpr ref::Addr kImageCreateBoat = {0x4baf10, 0};  // thiscall game::createBoat
                                    int32_t theirs = -2;
                                    if (!Guarded([&] {
                                            theirs = ref::CallThis<int32_t>(kImageCreateBoat, static_cast<void*>(g), at.first,
                                                                            at.second, int32_t(sh.z), owner, 1, int(type));
                                        }) ||
                                        theirs != id) {
                                        result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                                 ": the spells mode's createBoat";
                                        return h3::play::kStop;
                                    }
                                    boatMade = id >= 0;
                                    boatAt = h3::adv::MakePoint(at.first, at.second, sh.z);
                                    spellBoats += boatMade;
                                }
                            }
                        }
                    }
                    if (v == 0 && ps.currentHero >= 0) {
                        const HeroState& h = game.heroes[size_t(ps.currentHero)];
                        const uint32_t kind = spells && script() % 4 != 0 ? 19 : g_cheatsMode && script() % 3 != 0 ? 16 : script() % 20;
                        const size_t boatsBefore = game.map.map.objects.boats.size();
                        if (kind < 10 || (kind >= 13 && kind < 16)) {
                            const bool walkRoute = kind >= 10;
                            what = walkRoute ? "walk route" : "move";
                            const uint32_t target = walkRoute ? 0 : pickTarget(h);
                            setInterrupt(true);
                            if (std::getenv("H3_MAP_TRACE"))
                                std::fprintf(stderr, "  human %s: day %d player %d hero %d at %d,%d mp %d to %d,%d,%d\n",
                                             what, day, p, ps.currentHero, h.x, h.y, h.movement,
                                             walkRoute ? h.destX : h3::adv::PointX(target),
                                             walkRoute ? h.destY : h3::adv::PointY(target), h.z);
                            // cov22 (its own counter): on a game's last days one move in two of the plain human
                            // games gets a victory the player already meets - "accumulate creatures" (one of the
                            // hero's first stack; one time in three) or "accumulate resources" (gold, 0), the
                            // computers too -, on both
                            // sides: the walk's event visit (doEvent) then meets it and its checkEndGame ends the game
                            // (GOG 0x4aab89, 0x4aaba5); a walk without a visit leaves it to the next check.
                            static test::Tick<uint32_t> c22VictoryTick{"c22VictoryTick"};
                            if (!spells && !g_cheatsMode && !net && day + 1 >= days && ++c22VictoryTick % 2 == 0) {
                                h3::map::MapHeader& hd = game.map.header;
                                const bool creatures = (c22VictoryTick / 2) % 3 == 0 && h.armyTypes[0] >= 0;
                                hd.SetU8(0x30, uint8_t(creatures ? h3::game::kVictoryCreatures : h3::game::kVictoryResources));
                                if (creatures) {
                                    hd.SetI32(0x38, h.armyTypes[0]);
                                    hd.SetI32(0x3c, 1);
                                } else {
                                    hd.SetI32(0x40, 6);
                                    hd.SetI32(0x44, 0);
                                }
                                hd.SetU8(0x31, 1);
                                hd.SetU8(0x32, 1);
                                for (uint32_t k = 0; k < 0x4cu; ++k) g[0x1f86c + 0x30 + k] = hd.U8(0x30 + k);
                                ++c22Victories;
                            }
                            // Coverage round 29 (its own counter; the plain human games, GOG): one walk in two to an
                            // empty cell (no visit at its end) has the player stop being the local human after its last
                            // step on both sides - the state a network game's walk leaves when its battle kills the local
                            // seat's last hero (handleRemoteDeadPlayerExit hands the seat on; HumanTurn's worlds fight no
                            // human battles and have no session, so the state is put in). The walk's inlined
                            // hideRoute(0, 1, 1) then finds no local human (GOG 0x40804f, g_debugLevel 0): the
                            // destination and the route flag stay. The flag is restored after both walks.
                            static test::Tick<uint32_t> c29Tick{"c29Tick"};
                            bool c29 = false;
                            size_t c29Path = 0;
                            int c29Step = 0, c29Ours = -1;
                            const bool c29Saved = ht.worlds().hc.isLocal[size_t(p)];
                            const uint8_t c29ImageSaved = nmtest::PlayerAt(g, p)[0xe1];
                            if (ref::CurrentBuild() == ref::Build::Gog && !spells && !g_cheatsMode && !net && !probeMode &&
                                ++c29Tick % 2 == 0) {
                                const h3::map::MapBody& mb = game.map.map.body;
                                const int32_t tx = walkRoute ? h.destX : h3::adv::PointX(target);
                                const int32_t ty = walkRoute ? h.destY : h3::adv::PointY(target);
                                const int64_t size = mb.size;
                                const int64_t at = (int64_t(h.z) * size + ty) * size + tx;
                                if (tx >= 0 && ty >= 0 && tx < size && ty < size && at >= 0 && size_t(at) < mb.cells.size() &&
                                    mb.cells[size_t(at)].objectType == 0 && c29Saved && c29ImageSaved) {
                                    c29 = true;
                                    h3::adv::HeroContextWorld& c29Hc = ht.worlds().hc;
                                    ht.walkStarting = [&](bool) { c29Path = c29Hc.search->path.size(); };
                                    ht.stepShown = [&, p] {
                                        if (++c29Step == int(c29Path)) {
                                            c29Hc.isLocal[size_t(p)] = false;
                                            c29Ours = c29Step;
                                        }
                                    };
                                }
                            }
                            // Ours first: what it does not reproduce (a human battle, a window not ported) the image
                            // is not asked to run either (its visible battle would load the combat screen).
                            v = walkRoute ? ht.WalkRoute(moved) : ht.MoveHero(target, moved);
                            std::unique_ptr<uistand::BytePatch> c29Patch;
                            if (c29) {
                                ht.walkStarting = nullptr;
                                ht.stepShown = nullptr;
                                nb::g_c29Steps = 0;
                                nb::g_c29At = c29Ours;
                                nb::g_c29Player = p;
                                nb::g_c29Game = g;
                                const uint32_t locator = uint32_t(ref::Addr{0x403560, 0});
                                c29Patch = std::make_unique<uistand::BytePatch>(
                                    locator, uistand::Jump(locator, reinterpret_cast<const void*>(&nb::C29HeroLocator)));
                            }
                            if (v != kNotReproduced && !Guarded([&] {
                                    if (walkRoute)
                                        e2ehuman::ImageWalkRoute();
                                    else
                                        e2ehuman::ImageMoveHero(target);
                                })) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + what +
                                         " faulted in the image";
                                return h3::play::kStop;
                            }
                            if (c29) {
                                c29Patch.reset();
                                nb::g_c29At = -1;
                                nb::g_c29Game = nullptr;
                                const int32_t c29Hero = game.players[size_t(p)].currentHero;
                                if (c29Ours > 0 && v != kNotReproduced) {
                                    ++c29Handed;
                                    // The route flag and the current hero's destination, before the flags come back.
                                    if (c29Hero >= 0) {
                                        const HeroState& wh = game.heroes[size_t(c29Hero)];
                                        const uint8_t* ih = nmtest::HeroAt(g, c29Hero);
                                        if (h3mtest::I32At(ih + 0x35) != wh.destX || h3mtest::I32At(ih + 0x39) != wh.destY ||
                                            h3mtest::I32At(ImageAdv() + 0x4c) != ht.worlds().hc.adv->routeShown) {
                                            result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                                     ": cov29 walk handed on: the destination or the route flag differ";
                                            return h3::play::kStop;
                                        }
                                    }
                                }
                                ht.worlds().hc.isLocal[size_t(p)] = c29Saved;
                                nmtest::PlayerAt(g, p)[0xe1] = c29ImageSaved;
                            }
                            setInterrupt(false);
                            AdoptNewBoats(game, g, boatsBefore);
                            // Coverage round 27 (its own counter; the plain human games): doEvent with getCurrHero NULL
                            // (GOG 0x4aaace). moveHero returns the trigger cell it computed before endMoveHero and
                            // handleMapEvent, so a walk onto a map event whose guards killed the hero (hero::deallocate
                            // set the player's current hero to -1) still runs doEvent on the event's cell. The walks here
                            // fight no human battles (ours refuses them), so the state is put in after a walk: the
                            // player's current hero -1 on both sides and doEvent on a map event's cell (type 26) - the
                            // image's own (ENG 0x4aa710), ours HumanTurn::Visit; dispatchEvent's mobilizeCurrHero then
                            // takes the next hero's or town's context.
                            // With SoD_SP the image falls here (getMobility on a null hero): on the last day only, ours runs on.
                            static test::Tick<uint32_t> c27NoHeroTick{"c27NoHeroTick"};
                            const bool sodSpFalls = h3::mod::SodSpLoaded();
                            if ((!sodSpFalls || day + 1 == days) && v == 0 && !spells && !g_cheatsMode && !net && !probeMode &&
                                game.players[size_t(p)].currentHero >= 0 && ++c27NoHeroTick % 4 == 0) {
                                h3::map::MapBody& mb = game.map.map.body;
                                int64_t ev = -1;
                                for (size_t c = 0; c < mb.cells.size() && ev < 0; ++c)
                                    if (mb.cells[c].objectType == 26) ev = int64_t(c);
                                if (ev >= 0) {
                                    const int32_t size = mb.size;
                                    const uint32_t evPoint =
                                        h3::adv::MakePoint(int32_t(ev % size), int32_t(ev / size % size),
                                                           int32_t(ev / (int64_t(size) * size)));
                                    what = "doEvent without a current hero";
                                    game.players[size_t(p)].currentHero = -1;
                                    nmtest::Put32(nmtest::PlayerAt(g, p) + 4, uint32_t(-1));
                                    v = ht.Visit(&mb.cells[size_t(ev)], evPoint);
                                    uint8_t* ic = ImageCells() + size_t(ev) * 0x26;
                                    constexpr ref::Addr kImageDoEvent = {0x4aa710, 0};  // thiscall advManager::doEvent(cell*, point)
                                    if (sodSpFalls && v != kNotReproduced) {
                                        const uint32_t fault = throwcatch::CallGuarded(
                                            [&] { ref::CallThis<void>(kImageDoEvent, ImageAdv(), ic, evPoint); });
                                        if (fault != EXCEPTION_ACCESS_VIOLATION) {
                                            result = "doEvent without a current hero: SoD_SP's refresh did not fault (" +
                                                     std::to_string(fault) + ")";
                                        } else {
                                            ++crashProbes["SoD_SP's refresh after an event without a hero: the image "
                                                          "faulted, ours went on"];
                                        }
                                        return h3::play::kStop;
                                    }
                                    if (v != kNotReproduced &&
                                        !Guarded([&] { ref::CallThis<void>(kImageDoEvent, ImageAdv(), ic, evPoint); })) {
                                        result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                                 ": doEvent without a current hero faulted in the image";
                                        return h3::play::kStop;
                                    }
                                    ++c27NoHeroEvents;
                                }
                            }
                        } else if (kind < 13) {
                            what = "show route";
                            const uint32_t target = pickTarget(h);
                            v = ht.ShowRouteTo(target);
                            if (v != kNotReproduced) e2ehuman::ImageShowRouteTo(g, p, target);
                        } else if (kind == 16 && (g_cheatsMode || script() % 2 == 0)) {
                            // A cheat code in the chat line (checkAdvCheatCode, see E2eCheat); in the cheats' game one
                            // in three a command of the Windows menu (handleAppSpecificMenuCommands, see E2eMenu).
                            std::string cd;
                            if (g_cheatsMode && script() % 3 == 0)
                                v = E2eMenu(script, ht, g, st, what, cd);
                            else
                                v = E2eCheat(script, ht, windows, ours, g, st, what, cd, &vs.texts.general);
                            if (!cd.empty()) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + what +
                                         ": " + cd;
                                ++firstDiff[std::string("human ") + what];
                                return h3::play::kStop;
                            }
                        } else if (kind < 17 && script() % 2 == 0) {
                            what = "sleep";
                            v = ht.Sleep();
                            if (v != kNotReproduced) e2ehuman::ImageSleep();
                        } else if (kind < 17 && script() % 2 == 0) {
                            // The puzzle (P): viewPuzzle's state (the image's as the obelisk's visit runs it).
                            what = "puzzle";
                            v = ht.ViewPuzzle(&windows);
                            if (v != kNotReproduced) ImgViewPuzzle(aiturn::ImageAdv(), nullptr);
                        } else if (kind < 17) {
                            // The kingdom overview, closed or left through a town's button (that town's screen).
                            what = "kingdom overview";
                            const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                            const int32_t town = pt.count > 0 && script() % 3 != 0
                                                     ? pt.towns[script() % uint32_t(std::min(int(pt.count), 48))]
                                                     : -1;
                            v = ht.KingdomOverview(town, &windows);
                            if (v != kNotReproduced && !Guarded([&] { e2ehuman::ImageKingdomOverview(town); })) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                         ": the kingdom overview faulted in the image";
                                return h3::play::kStop;
                            }
                        } else if ((kind == 17 || (kind == 19 && !spells && script() % 3 == 0)) && game.playerTowns[size_t(p)].count > 0) {
                            // A town of the player selected and viewed (the town screen's session).
                            what = "view town";
                            const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                            const int32_t town = pt.towns[script() % uint32_t(std::min(int(pt.count), 48))];
                            // Half the time through doAdvCommand's SELECT_TOWN arm: the pointer on the town's
                            // entrance (a trigger cell of the town, not one a hero stands on).
                            const h3::map::MapBody& mb = game.map.map.body;
                            int64_t entrance = -1;
                            if (round12() % 2 == 0)
                                for (size_t c = 0; c < mb.cells.size() && entrance < 0; ++c)
                                    if (mb.cells[c].objectType == 98 && int32_t(mb.cells[c].setup) == town &&
                                        (mb.cells[c].flags & 0x1000))
                                        entrance = int64_t(c);
                            const uint32_t townPoint =
                                entrance < 0 ? 0
                                             : h3::adv::MakePoint(int32_t(entrance % mb.size),
                                                                  int32_t(entrance / mb.size % mb.size),
                                                                  int32_t(entrance / (int64_t(mb.size) * mb.size)));
                            if (entrance >= 0 && e2ehuman::ImageCellCommand(5, townPoint)) {
                                v = ht.SelectCommand(5, townPoint);
                                ++humanCommands["select town (doAdvCommand)"];
                            } else {
                                e2ehuman::ImageSelectTown(town);
                                v = ht.SelectTown(town);
                            }
                            if (v == 0) {
                                v = ht.ViewTown(&windows);
                                if (v != kNotReproduced && !Guarded([] { e2ehuman::ImageViewTown(); })) {
                                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                             ": the town screen faulted in the image";
                                    return h3::play::kStop;
                                }
                            }
                            // Now and then, after the town's screen, a shipyard (no current hero after the town's
                            // selection: processHover's SHIPYARD command). One of another player when the player has
                            // none on the view's level: doEventShipyard claims it first (processHover offers only the
                            // player's team's; the function's arm is the one a hero's visit takes).
                            int64_t yard = -1, otherYard = -1;
                            const size_t levelCells = size_t(mb.size) * size_t(mb.size);
                            const size_t viewLevel = size_t(e2ehuman::ImageViewLevel());
                            if (v == 0 && game.players[size_t(p)].currentHero == -1 && round12() % 3 == 0)
                                for (size_t c = levelCells * viewLevel;
                                     c < mb.cells.size() && c < levelCells * (viewLevel + 1) && yard < 0; ++c) {
                                    if (mb.cells[c].objectType != 87 || !(mb.cells[c].flags & 0x1000)) continue;
                                    if (int32_t(mb.cells[c].setup & 0xff) == p) yard = int64_t(c);
                                    else if (otherYard < 0) otherYard = int64_t(c);
                                }
                            if (yard < 0) yard = otherYard;
                            if (yard >= 0) {
                                const uint32_t yardPoint =
                                    h3::adv::MakePoint(int32_t(yard % mb.size), int32_t(yard / mb.size % mb.size),
                                                       int32_t(yard / (int64_t(mb.size) * mb.size)));
                                what = "shipyard";
                                v = ht.ShipyardCommand(yardPoint);
                                if (v != kNotReproduced) {
                                    bool ran = false;
                                    if (!Guarded([&] { ran = e2ehuman::ImageCellCommand(8, yardPoint); }) || !ran) {
                                        result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                                 ": the shipyard command faulted in the image";
                                        return h3::play::kStop;
                                    }
                                    AdoptNewBoats(game, g, boatsBefore);
                                }
                            }
                        } else if (kind == 19 && !spells && script() % 2 == 0) {
                            // The current hero's screen: a few artifact moves (a worn artifact or a backpack entry
                            // taken, put on a slot that takes it or in the backpack), now and then the dismiss button.
                            what = "view hero";
                            const std::optional<int32_t> shown = ht.HeroScreenOpen();
                            if (!shown) return refused(what);
                            std::vector<e2ehuman::HeroStep> steps;
                            using Step = e2ehuman::HeroStep;
                            if (*shown >= 0) {
                                const HeroState& hh = game.heroes[size_t(*shown)];
                                const int clicks = int(script() % 7);
                                for (int c = 0; c < clicks && v == 0; ++c) {
                                    // The army strip, the creature's window, the formation buttons, the backpack's
                                    // arrows, a right click on a worn artifact; else the artifacts' moves.
                                    const uint32_t what = script() % 10;
                                    if (what == 4 || what == 5) {
                                        std::vector<int32_t> filled;
                                        for (int32_t k = 0; k < 7; ++k)
                                            if (hh.armyTypes[k] != -1) filled.push_back(k);
                                        if (filled.empty()) continue;
                                        const int32_t sel = filled[script() % filled.size()];
                                        if (what == 5) {
                                            const std::optional<h3::play::HumanTurn::ArmyWindow> aw = ht.HeroArmyWindow(sel);
                                            if (!aw) return refused("viewArmy");
                                            const uint32_t b = script() % 4;
                                            const int32_t choice = b == 0 && aw->dismiss                             ? 0x7803
                                                                   : b == 1 && aw->upgrade != -1 && aw->canPay ? 0x12c
                                                                                                               : 0x7801;
                                            v = ht.HeroArmyChoice(sel, choice);
                                            steps.push_back({Step::ArmyView, sel, choice});
                                            ++heroActions[choice == 0x7803 ? "stack dismissed" : choice == 0x12c ? "stack upgraded" : "creature window"];
                                            continue;
                                        }
                                        int32_t slot = int32_t(script() % 7);
                                        if (slot == sel) continue;
                                        Step st2{Step::ArmyMove, sel, slot};
                                        st2.shift = script() % 3 == 0;
                                        st2.amount = int32_t(script() % uint32_t(hh.armyCounts[sel] + 3)) - 1;
                                        st2.accept = script() % 5 != 0;
                                        int32_t kind = 0;
                                        v = ht.HeroArmyMove(sel, slot, st2.shift, st2.amount, st2.accept, kind);
                                        steps.push_back(st2);
                                        ++heroActions[kind == 5 ? "split" : kind == 2 ? "merge" : "swap"];
                                        continue;
                                    }
                                    if (what == 6) {
                                        static const int32_t kButtons[3] = {0x7a, 0x7c, 0x7e};
                                        const int32_t b = kButtons[script() % 3];
                                        v = ht.HeroFormation(b);
                                        steps.push_back({Step::Formation, b});
                                        ++heroActions["formation"];
                                        continue;
                                    }
                                    if (what == 7) {
                                        const int32_t right = int32_t(script() % 2);
                                        v = ht.HeroBackpackRotate(right != 0);
                                        steps.push_back({Step::Rotate, right});
                                        ++heroActions["backpack arrow"];
                                        continue;
                                    }
                                    if (what == 8) {
                                        if (ht.dragged().id != -1) continue;
                                        std::vector<int32_t> worn;
                                        for (int32_t k = 0; k < 19; ++k)
                                            if (hh.bodyArtifacts[k].id >= 0) worn.push_back(k);
                                        if (worn.empty()) continue;
                                        const int32_t at = worn[script() % worn.size()];
                                        const int32_t art = hh.bodyArtifacts[at].id;
                                        const size_t before = ours.dialogs.size();
                                        const std::optional<bool> asked = ht.HeroArtifactRightClick(at);
                                        if (!asked) return refused("hero screen: right click");
                                        if (*asked) {
                                            const auto& info = s.tables.artifacts->at(size_t(art));
                                            Step st2{Step::RightClick, at, info.comboIndex != -1 ? 0 : 1, info.partOfCombo};
                                            steps.push_back(st2);
                                            ++heroActions[info.comboIndex != -1 ? "disassembly" : "assembly"];
                                        }
                                        (void)before;
                                        continue;
                                    }
                                    std::vector<int32_t> options;
                                    const bool body = script() % 2 == 0;
                                    if (ht.dragged().id == -1) {
                                        if (body) {
                                            for (int32_t s = 0; s < 19; ++s)
                                                if (hh.bodyArtifacts[s].id != -1 && s != 16 && s != 17) options.push_back(s);
                                        } else {
                                            for (int32_t i = 0; i < 5; ++i)
                                                if (hh.backpack[i].id != -1) options.push_back(i);
                                        }
                                        if (options.empty()) continue;
                                        const int32_t at = options[script() % options.size()];
                                        v = body ? ht.HeroTakeBody(at) : ht.HeroTakeBackpack(at);
                                        steps.push_back({body ? Step::TakeBody : Step::TakeBackpack, at});
                                    } else if (body) {
                                        for (int32_t s = 0; s < 19; ++s) {
                                            const std::optional<bool> fits = ht.HeroCanPutBody(s);
                                            if (!fits) return refused("canReplaceArtifactInSlot");
                                            if (*fits) options.push_back(s);
                                        }
                                        if (options.empty()) continue;
                                        const int32_t at = options[script() % options.size()];
                                        v = ht.HeroPutBody(at);
                                        steps.push_back({Step::PutBody, at});
                                    } else {
                                        const int32_t id = ht.dragged().id;
                                        if (hh.backpackCount >= 64 || (id >= 3 && id <= 6)) continue;  // getBackpackError
                                        const int32_t at = int32_t(script() % 5);
                                        v = ht.HeroPutBackpack(at);
                                        steps.push_back({Step::PutBackpack, at});
                                    }
                                }
                                if (v == 0) {
                                    const std::optional<bool> can = ht.HeroCanDismiss();
                                    if (!can) return refused("the dismiss button");
                                    if (*can && script() % 4 == 0) {
                                        ht.HeroDismissClick();
                                        steps.push_back({Step::Dismiss, 0});
                                    }
                                }
                            }
                            if (std::getenv("H3_MAP_TRACE")) {
                                std::fprintf(stderr, "  hero screen %d:", *shown);
                                for (const Step& st2 : steps) std::fprintf(stderr, " %d:%d", int(st2.kind), st2.arg);
                                std::fprintf(stderr, " dragged %d\n", ht.dragged().id);
                            }
                            if (v == 0) v = ht.HeroScreenClose();
                            if (v != kNotReproduced) {
                                // L2B-B05 (its own stream): one view in two with g_remoteOn and a session: g_dPlay set
                                // or null, its handler slot (+0xf0) set or null, the handler in a popup or not (+4).
                                // After the arm both handlers' popup flags are compared (ours:
                                // h3::net::ViewHeroLeavePopup, what the app's VIEW_HERO arm calls). Put back after.
                                static constexpr ref::Addr kRemoteOnGog = {0x69959c, 0};  // GOG 0x69954c
                                static constexpr ref::Addr kDPlayGog = {0x69d858, 0};     // GOG 0x69d808
                                constexpr uint32_t kSlotAt = 0xf0, kInPopupAt = 4;
                                alignas(16) static uint8_t imgDPlay[0x100], imgHandler[0x20];
                                std::mt19937 vq(uint32_t(day) * 7919u + uint32_t(p) * 131u + uint32_t(heroViews) + 5u);
                                const bool netView = vq() % 2 == 0;
                                const bool hasDPlay = vq() % 4 != 0, hasHandler = vq() % 4 != 0;
                                const uint8_t popupBefore = uint8_t(vq() % 2);
                                const int32_t remoteWas = *At<int32_t>(kRemoteOnGog);
                                const uint32_t dplayWas = *At<uint32_t>(kDPlayGog);
                                std::memset(imgDPlay, 0, sizeof imgDPlay);
                                std::memset(imgHandler, 0, sizeof imgHandler);
                                imgHandler[kInPopupAt] = popupBefore;
                                const uint32_t handlerVa = uint32_t(uintptr_t(imgHandler));
                                if (hasHandler) std::memcpy(imgDPlay + kSlotAt, &handlerVa, 4);
                                if (netView) {
                                    *At<int32_t>(kRemoteOnGog) = 1;
                                    *At<uint32_t>(kDPlayGog) = hasDPlay ? uint32_t(uintptr_t(imgDPlay)) : 0;
                                }
                                e2ehuman::SetHeroQueue(steps, game.mapKind, g);
                                const bool viewed = Guarded([] { e2ehuman::ImageViewHero(); });
                                *At<int32_t>(kRemoteOnGog) = remoteWas;
                                *At<uint32_t>(kDPlayGog) = dplayWas;
                                if (!viewed) {
                                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                             ": heroView faulted in the image";
                                    return h3::play::kStop;
                                }
                                if (netView) {  // the arm stops before heroView without a current hero
                                    h3::net::NetMsgHandlerBase ourHandler;
                                    ourHandler.inPopup = popupBefore;
                                    void* ourSlot = hasHandler ? &ourHandler : nullptr;
                                    if (*shown != -1) h3::net::ViewHeroLeavePopup(1, hasDPlay ? &ourSlot : nullptr);
                                    ++netHeroViews[ourHandler.inPopup != popupBefore ? 1 : 0];
                                    if (ourHandler.inPopup != imgHandler[kInPopupAt]) {
                                        result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                                 ": L2B-B05: VIEW_HERO's handler popup flag " +
                                                 std::to_string(imgHandler[kInPopupAt]) + " / " +
                                                 std::to_string(ourHandler.inPopup);
                                        return h3::play::kStop;
                                    }
                                }
                                ++heroViews;
                            }
                        } else if (kind == 19 && (spells || script() % 2 == 0)) {
                            // The spell button: a spell the spellbook allows (now and then cancelled), the windows'
                            // choices: a cell of the view for Dimension Door, a town of the list for Town Portal.
                            what = "cast spell";
                            const std::optional<std::vector<int32_t>> spells = ht.CastableSpells();
                            if (!spells) return refused("spellbook");
                            h3::play::HumanTurn::SpellWindows c;
                            if (!spells->empty() && script() % 5 != 0) c.spell = (*spells)[script() % spells->size()];
                            if (spells && script() % 2 == 0) {  // the spells mode: Dimension Door (2/3), Town Portal
                                const int32_t want = script() % 3 != 0 ? 8 : 9;
                                for (const int32_t sp : *spells)
                                    if (sp == want) c.spell = sp;
                            }
                            if (spells && boatMade && script() % 4 != 0) {  // a boat was put there: Scuttle or Summon Boat
                                const int32_t want = script() % 2 ? 1 : 0;
                                for (const int32_t sp : *spells)
                                    if (sp == want) c.spell = sp;
                                if (c.spell == 0) {
                                    // cov20: the view's top-left corner on the boat put there (both sides): when it
                                    // is the one Summon Boat brings, the fizzle rectangle of its old place is clamped
                                    // to the view (GOG 0x41cb75, 0x41cb81).
                                    session.adv.radarOrigin = boatAt;
                                    nmtest::Put32(ImageAdv() + 0xe4, boatAt);
                                    ++summonCorners;
                                }
                            }
                            // cov21: one command in five without a boat put there casts Summon Boat as well (counted
                            // apart from the script's stream): with no boat to bring, below advanced the "none
                            // available" message to the local human (GOG 0x41cd24..0x41cd68).
                            static test::Tick<uint32_t> summonTick{"summonTick"};
                            if (spells && !boatMade && c.spell != 0 && ++summonTick % 5 == 0)
                                for (const int32_t sp : *spells)
                                    if (sp == 0) {
                                        c.spell = 0;
                                        ++noBoatSummons;
                                    }
                            // cov22: one Summon Boat cast in three (a boat put there or not) with no boat to bring -
                            // every boat's owner made -2 (neither the local player nor -1: findSummonableBoat passes
                            // them) and the hero's Water Magic none, on both sides, put back right after the cast:
                            // the local human's "none available" message (GOG 0x41cd24..0x41cd68).
                            std::vector<uint8_t> boatOwnersWas;
                            int8_t waterMagicWas = -1;
                            static test::Tick<uint32_t> noBoatTick{"noBoatTick"};
                            if (spells && c.spell == 0 && ++noBoatTick % 3 == 0) {
                                std::vector<h3::map::Boat>& bs = game.map.map.objects.boats;
                                const uint32_t boatBase = h3mtest::U32At(g + 0x4e3b8 + 4);
                                if (boatBase) {
                                    for (size_t k = 0; k < bs.size(); ++k) {
                                        boatOwnersWas.push_back(bs[k].owner);
                                        bs[k].owner = 0xfe;
                                        reinterpret_cast<uint8_t*>(uintptr_t(boatBase))[0x28 * k + 0x1c] = 0xfe;
                                    }
                                    ++noBoatAtAll;
                                }
                                // Basic level: the hero's Water Magic (secondary skill 16) none for the cast.
                                HeroState& sh = game.heroes[size_t(ps.currentHero)];
                                waterMagicWas = sh.secSkill[16];
                                sh.secSkill[16] = 0;
                                nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), sh);
                            }
                            c.hovered = script() % 6 != 0;
                            c.click = script() % 4 != 0;
                            c.hoverX = int32_t(script() % 19);
                            c.hoverY = int32_t(script() % 17);
                            if (spells && c.spell == 8 && script() % 3 != 0) {
                                // Dimension Door: a cell near the hero (in the view), the map's edges and beyond.
                                const uint32_t origin = session.adv.radarOrigin;
                                c.hoverX = h.x - h3::adv::PointX(origin) + int32_t(script() % 7) - 3;
                                c.hoverY = h.y - h3::adv::PointY(origin) + int32_t(script() % 7) - 3;
                                c.hovered = c.click = script() % 8 != 0;
                            }
                            if (spells && c.spell == 0 && script() % 3 == 0) {
                                // Summon Boat with the hero's cell made water for this cast (a hacked map's hero at
                                // sea without a boat: the "already at sea" arm), taken back after the comparison.
                                h3::map::MapBody& wb = game.map.map.body;
                                waterCell = (int64_t(h.z) * wb.size + h.y) * wb.size + h.x;
                                if (waterCell >= 0 && size_t(waterCell) < wb.cells.size()) {
                                    waterWas = wb.cells[size_t(waterCell)].terrain;
                                    wb.cells[size_t(waterCell)].terrain = 8;
                                    ImageCells()[size_t(waterCell) * 0x26 + 4] = 8;
                                } else {
                                    waterCell = -1;
                                }
                            }
                            if (c.spell == 1 && (boatMade || script() % 2 == 0)) {
                                // Scuttle Boat: now and then a boat's cell in the view.
                                const uint32_t origin = session.adv.radarOrigin;
                                std::vector<std::pair<int32_t, int32_t>> boatCells;
                                for (int32_t vy = 0; vy < 17; ++vy)
                                    for (int32_t vx = 0; vx < 19; ++vx) {
                                        const int32_t x = h3::adv::PointX(origin) + vx, y = h3::adv::PointY(origin) + vy,
                                                      z = h3::adv::PointZ(origin);
                                        if (x < 0 || y < 0 || x >= body.size || y >= body.size) continue;
                                        const h3::map::MapCell& cell = body.cells[size_t((int64_t(z) * body.size + y) * body.size + x)];
                                        if (cell.objectType == 8 && (cell.flags & 0x1000)) boatCells.push_back({vx, vy});
                                    }
                                if (!boatCells.empty()) {
                                    const auto& bc = boatCells[script() % boatCells.size()];
                                    c.hoverX = bc.first;
                                    c.hoverY = bc.second;
                                }
                                // cov21: every other Scuttle Boat at the boat put there has the view's top-left
                                // corner on it and aims at it (both sides; counted apart from the script's stream):
                                // the fizzle rectangle's left and top are clamped to the view (GOG 0x41cf73,
                                // 0x41cf7f).
                                static test::Tick<uint32_t> scuttleTick{"scuttleTick"};
                                if (boatMade && ++scuttleTick % 2 == 0) {
                                    session.adv.radarOrigin = boatAt;
                                    nmtest::Put32(ImageAdv() + 0xe4, boatAt);
                                    c.hoverX = 0;
                                    c.hoverY = 0;
                                    ++scuttleCorners;
                                }
                            }
                            const std::vector<int32_t> towns = ht.GateTowns();
                            c.townIndex = towns.empty() || script() % 5 == 0 ? -1 : int32_t(script() % towns.size());
                            // cov22 (its own counter): every other Town Portal to a chosen town gets the "transport an
                            // artifact" victory of one of the hero's worn artifacts to that town (the computers too),
                            // on both sides: townGate's checkForArtifactTransportWin is met when the hero arrives there
                            // (at advanced mastery and above: the window's town) and its checkEndGame ends the game
                            // (GOG 0x41d90e).
                            static test::Tick<uint32_t> c22PortalTick{"c22PortalTick"};
                            if (spells && c.spell == 9 && c.townIndex >= 0 && ++c22PortalTick % 2 == 0) {
                                const HeroState& th = game.heroes[size_t(ps.currentHero)];
                                int32_t art = -1;
                                for (int32_t k = 0; k < 13 && art < 0; ++k)
                                    if (th.bodyArtifacts[k].id >= 7) art = th.bodyArtifacts[k].id;
                                const int32_t to = towns[size_t(c.townIndex)];
                                if (art >= 0 && to >= 0 && size_t(to) < game.towns.size()) {
                                    const TownState& tt = game.towns[size_t(to)];
                                    h3::map::MapHeader& hd = game.map.header;
                                    hd.SetU8(0x30, uint8_t(h3::game::kVictoryTransportArtifact));
                                    hd.SetI32(0x34, art);
                                    hd.SetI32(0x48, tt.x);
                                    hd.SetI32(0x4c, tt.y);
                                    hd.SetI32(0x50, tt.z);
                                    hd.SetU8(0x31, 1);
                                    hd.SetU8(0x32, 1);
                                    for (uint32_t k = 0; k < 0x4cu; ++k) g[0x1f86c + 0x30 + k] = hd.U8(0x30 + k);
                                    ++c22Victories;
                                }
                            }
                            if (spells && !(h.flags & 0x40000) && script() % (c.spell == 8 ? 2 : 6) == 0) {  // cov20: DD more often (GOG 0x41d214)
                                // Now and then the boat's flag for this cast (a hacked save's hero "in a boat" on
                                // land: the spells' boat arms), taken back after the command's comparison.
                                HeroState& bh = game.heroes[size_t(ps.currentHero)];
                                bh.flags |= 0x40000;
                                nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), bh);
                                boatFlagHero = ps.currentHero;
                            }
                            const std::optional<int32_t> bookTerrain = ht.SpellbookTerrain();  // before the cast moves the hero
                            armGate(c);
                            const int gateReadsBefore = ht.gateReads();
                            v = ht.CastSpell(c);
                            armHooked(gateReadsBefore);
                            if (v != kNotReproduced && !Guarded([&] { e2ehuman::ImageCastSpell(c, ht.doorReturn()); })) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                         ": checkCastSpell faulted in the image";
                                return h3::play::kStop;
                            }
                            if (v != kNotReproduced && !gateCheck(gateReadsBefore)) return h3::play::kStop;
                            // SP-21: the spellbook is built with the hero's magic ground (Game::CastSpell passes
                            // SpellbookTerrain).
                            if (v != kNotReproduced && (!bookTerrain || *bookTerrain != e2ehuman::ImageBookTerrain())) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                         ": the spellbook's magic ground: image " +
                                         std::to_string(e2ehuman::ImageBookTerrain()) + ", ours " +
                                         std::to_string(bookTerrain.value_or(-99));
                                return h3::play::kStop;
                            }
                            if (bookTerrain && *bookTerrain != -1) ++bookOnMagicGround;
                            if (waterMagicWas >= 0) {
                                HeroState& sh = game.heroes[size_t(ps.currentHero)];
                                sh.secSkill[16] = waterMagicWas;
                                nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), sh);
                            }
                            if (!boatOwnersWas.empty()) {  // cov22's boat owners back (the boats there before the cast)
                                std::vector<h3::map::Boat>& bs = game.map.map.objects.boats;
                                const uint32_t boatBase = h3mtest::U32At(g + 0x4e3b8 + 4);
                                for (size_t k = 0; k < boatOwnersWas.size() && k < bs.size(); ++k) {
                                    bs[k].owner = boatOwnersWas[k];
                                    reinterpret_cast<uint8_t*>(uintptr_t(boatBase))[0x28 * k + 0x1c] = boatOwnersWas[k];
                                }
                            }
                            if (c.spell != 0x7801) ++humanSpells[c.spell];
                        } else if (kind == 18 || h.movement == h.maxMovement) {
                            what = "dig";
                            // Round 7: one dig in three finds the grail: its position put under the hero on both
                            // sides (processSearch's found arms: the owner, the two messages, giveArtifact).
                            if ((h.x + 2 * h.y + day) % 3 == 0) {
                                game.grail.x = int16_t(h.x);
                                game.grail.y = int16_t(h.y);
                                game.grail.z = uint8_t(h.z);
                                game.grail.present = 1;
                                std::memcpy(g + 0x1f690, &game.grail.x, 2);
                                std::memcpy(g + 0x1f692, &game.grail.y, 2);
                                g[0x1f694] = game.grail.z;
                                g[0x1f696] = 1;
                                ++grailDigs;
                            }
                            // Round 12: now and then a full backpack (64 artifacts) on both sides: processSearch's
                            // "backpack full" message, or the grail found with no room for it.
                            if (round12() % 4 == 0) {
                                HeroState& bh = game.heroes[size_t(ps.currentHero)];
                                for (int32_t k = 0; k < h3::game::kBackpackSize; ++k)
                                    if (bh.backpack[k].id == -1) bh.backpack[k] = {int32_t(7 + k % 20), -1};
                                bh.backpackCount = uint8_t(h3::game::kBackpackSize);
                                nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), bh);
                                ++fullBackpackDigs;
                            }
                            // cov19 (its own stream): one dig in three is the computer's call - the player not
                            // human for it (playerData +0xe2 on both sides) and processSearch(x, y, z) at the hero's
                            // cell or a cell next to it (aiAttemptMove at its grail guess): the guess set to the
                            // invalid point where a human gets a message (GOG 0x40ed65, 0x40ee6f..0x40ee7a), the
                            // given point (0x40edd8), no texts.
                            std::mt19937 dq(uint32_t(day) * 7121u + uint32_t(p) * 97u + uint32_t(h.x) * 3u + uint32_t(h.y) + 11u);
                            const bool computerDig = dq() % 3 == 0;
                            // A hacked save's backpack count past 64 (the byte is read signed: 65..127 "full" at the
                            // grail, GOG 0x40ef94..0x40efa7; 128 and more below 64), put back after the dig.
                            HeroState& dh = game.heroes[size_t(ps.currentHero)];
                            const uint8_t countWas = dh.backpackCount;
                            // cov20: a human's dig gets the hacked count one time in two, 65..127 over the Grail (the
                            // sample's few digs left the pair undrawn).
                            const bool hackedCount = computerDig ? dq() % 4 == 0 : dq() % 2 == 0;
                            uint8_t hackedValue = 0;
                            if (hackedCount) {
                                hackedValue = uint8_t(computerDig && dq() % 3 == 0 ? 128 + dq() % 128 : 65 + dq() % 63);
                                dh.backpackCount = hackedValue;
                                if (!computerDig) {  // the Grail under the hero too (the "full" arm when found)
                                    game.grail.x = int16_t(h.x);
                                    game.grail.y = int16_t(h.y);
                                    game.grail.z = uint8_t(h.z);
                                    game.grail.present = 1;
                                    std::memcpy(g + 0x1f690, &game.grail.x, 2);
                                    std::memcpy(g + 0x1f692, &game.grail.y, 2);
                                    g[0x1f694] = game.grail.z;
                                    g[0x1f696] = 1;
                                }
                                nmtest::WriteHero(nmtest::HeroAt(g, ps.currentHero), dh);
                                ++hackedCountDigs;
                            }
                            if (computerDig) {
                                const int32_t dx = h.x + int32_t(dq() % 3) - 1, dy = h.y + int32_t(dq() % 3) - 1;
                                const int32_t size = int32_t(game.map.map.body.size);
                                const int32_t cx = dx < 0 || dx >= size ? h.x : dx, cy = dy < 0 || dy >= size ? h.y : dy;
                                PlayerState& mp = game.players[size_t(p)];
                                const uint8_t humanWas = mp.human;
                                mp.human = 0;
                                nmtest::PlayerAt(g, p)[0xe2] = 0;
                                v = ht.Search(cx, cy, h.z);
                                if (v != kNotReproduced && !Guarded([&] { e2ehuman::ImageDigAt(cx, cy, h.z); })) {
                                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                             ": processSearch (the computer's) faulted in the image";
                                    return h3::play::kStop;
                                }
                                mp.human = humanWas;
                                nmtest::PlayerAt(g, p)[0xe2] = humanWas;
                                // ht.Search refreshed the turn's copies with the flag cleared: the search world's
                                // copy (seedPosition's g_currentPlayer->isHuman()) gets it back too.
                                ht.worlds().sw.players[size_t(p)].isHuman = humanWas;
                                ht.worlds().csw.players[size_t(p)].isHuman = humanWas;
                                ++computerDigs;
                            } else {
                            v = ht.Dig();
                            if (v != kNotReproduced && !Guarded([] { e2ehuman::ImageDig(); })) {
                                result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                                         ": processSearch faulted in the image";
                                return h3::play::kStop;
                            }
                            }
                            if (hackedCount && v != kNotReproduced) {
                                // The count back on both sides, with the Grail when it went to the backpack.
                                const uint8_t now = dh.backpackCount, imageNow = nmtest::HeroAt(g, ps.currentHero)[0x3d4];
                                if (now == imageNow) {
                                    const uint8_t back = uint8_t(countWas + uint8_t(now - hackedValue));
                                    dh.backpackCount = back;
                                    nmtest::HeroAt(g, ps.currentHero)[0x3d4] = back;
                                }
                            }
                            // computeUALoc's guess keeps the stack bits of its type_point outside x, y, z.
                            for (int q = 0; q < 8; ++q) {
                                uint32_t& mine = game.visits.players[size_t(q)].puzzleGuess;
                                mine = (mine & h3::adv::kPointMask) |
                                       (h3mtest::U32At(nmtest::PlayerAt(g, q) + 0x39) & ~h3::adv::kPointMask);
                            }
                        }
                    }
                    if (v == kNotReproduced) return refused(what);
                    if (compare(what, v) != 0) return h3::play::kStop;
                    if (waterCell >= 0) {
                        game.map.map.body.cells[size_t(waterCell)].terrain = waterWas;
                        ImageCells()[size_t(waterCell) * 0x26 + 4] = waterWas;
                        waterCell = -1;
                    }
                    if (boatFlagHero >= 0) {
                        HeroState& bh = game.heroes[size_t(boatFlagHero)];
                        bh.flags &= ~0x40000u;
                        nmtest::WriteHero(nmtest::HeroAt(g, boatFlagHero), bh);
                        boatFlagHero = -1;
                    }
                    if (moved) ++humanMoves;
                }
                // The end turn button: the question when a hero can still move, answered by the script (declined
                // now and then: more commands follow).
                const std::optional<bool> asks = ht.EndTurnAsks();
                if (!asks) return refused("end turn");
                const int32_t answer = *asks && round < 2 && script() % 3 == 0 ? 0x7801 : 0x7805;
                if (*asks) g_forcedAnswer = answer;
                const std::optional<bool> ends = ht.EndTurn(answer);
                bool imageEnds = false;
                if (!Guarded([&] { imageEnds = e2ehuman::ImageEndTurn(); })) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) +
                             ": end turn faulted in the image";
                    return h3::play::kStop;
                }
                g_forcedAnswer = -1;
                if (!ends) return refused("end turn");
                if (*ends != imageEnds) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) + " (human end turn): ends " +
                             std::to_string(*ends) + "/" + std::to_string(imageEnds);
                    ++firstDiff["human end turn: ends"];
                    return h3::play::kStop;
                }
                if (compare(*asks ? "end turn question" : "end turn", 0) != 0) return h3::play::kStop;
                if (*ends) break;
                commands = 1 + int(script() % 3);
            }
            humanVisits += ht.visits();
            humanInterrupts += ht.interruptions();
            humanDigs += ht.digs();
            humanTeleports += ht.teleports();
            humanScuttled += ht.scuttled();
            humanTownScreens += ht.townScreens();
            humanHeroScreens += ht.heroScreens();
            humanDismissals += ht.dismissals();
            g_imageTownScreen = nullptr;
            if ((probeKind == 4 || probeKind == 5) && day + 1 == days) {
                bool set = false;
                if (probeKind == 4) {
                    for (int32_t q = 0; q < 8; ++q) {
                        h3::map::PlayerTowns& pt = game.playerTowns[size_t(q)];
                        if (q == p || pt.count < 0 || pt.count >= 48) continue;
                        uint8_t* rec = nmtest::PlayerAt(g, q);
                        pt.towns[size_t(pt.count)] = -1;
                        rec[0x40 + pt.count] = 0xff;
                        ++pt.count;
                        rec[0x3e] = uint8_t(pt.count);
                        set = true;
                    }
                } else {
                    std::vector<h3::map::TownEvent>& te = game.map.map.objects.townEvents;
                    const h3mtest::ImageVec iv = h3mtest::Vec(s.ls->fm + 0x90, 0x50);
                    if (!te.empty() && iv.count == te.size()) {
                        h3::map::TownEvent& e = te[0];
                        e.town = 0xff;
                        e.event.players = 0xff;
                        e.event.humans = e.event.computers = 1;
                        // Day 1 itself (the first-time arm) or every day after day 0 (the interval arm), in turn.
                        e.event.firstDay = uint16_t(townEventProbes++ % 2);
                        e.event.period = 1;
                        uint8_t* ie = const_cast<uint8_t*>(iv.At(0, 0x50));
                        ie[0x2c] = 0xff;
                        ie[0x2d] = ie[0x2e] = 1;
                        std::memcpy(ie + 0x30, &e.event.firstDay, 2);
                        std::memcpy(ie + 0x32, &e.event.period, 2);
                        ie[0x34] = 0xff;
                        set = true;
                    }
                }
                if (set) probeArmed = probeKind;
                else ++crashProbes[std::string(probeKind == 4 ? "a town list -1" : "a town event -1") + ": skipped"];
                if (!set && probeMode) probeSkipped();
                probeKind = -1;
            }
            return 0;
        };
        h3::play::LoopHooks hooks;
        hooks.turn = [&](int32_t p, int32_t day) -> int {
                // A human of another machine: its turn is played there (the game comes back with it).
                if (net && game.players[size_t(p)].human && !nmtest::PlayerAt(g, p)[0xe1]) return 0;
                if (humans && game.players[size_t(p)].human) return humanTurn(p, day);
                if (humans && std::getenv("H3_MAP_TRACE")) std::fprintf(stderr, "  AI turn: day %d player %d\n", day, p);
                dc.currentPlayer = p;
                // The image's side of the turn's globals.
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = p;
                *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, p)));
                *At<uint8_t>(nmtest::nm::kReplaying) = 0;
                *At<uint8_t>(nmtest::nm::kNewMapFlag) = 0;
                SetCurrent(g, p);
                if (!humans && day > 0)
                    if (std::string d = RefillComputer(g, game, p, s.tables); !d.empty()) {
                        result = d;
                        return h3::play::kStop;
                    }
                *At<int32_t>(ov::kSoloPos) = 0;
                side = HostSide{};
                ours = Script{};
                StartOurSamples();
                g_image = Script{};
                StartImageSamples();
                probes.clear();
                beforeEndTurn.reset();
                g_e2eProbes.clear();
                // Our turn: play::AiTurn on the shared state.
                h3::play::AiTurn turn(st, data, session, th, p);
                // getLocalPlayerGamePos as the image has it (g_localGamePos: the last human turn's player, maybe of
                // an earlier map; giveArtifact asks only that player to assemble a combination).
                turn.SetLocalGamePos(*At<int32_t>(ref::Addr{0x698a40, 0}),   // g_mpNetProtocol
                                     *At<int32_t>(ref::Addr{0x6995a4, 0}));  // g_localGamePos
                const size_t boatsBefore = game.map.map.objects.boats.size();
                {
                    const uint32_t seed = uint32_t(r());
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    game.rng.Seed(seed);
                }
                const uint32_t streams = uint32_t(r());
                side.rng.seed(streams);
                g_imageSide = HostSide{};
                g_imageSide.rng.seed(streams);
                g_image.rng.seed(streams);
                ours.rng.seed(streams);
                const int endsBefore = g_imageEnds;
                ourRadars = 0;
                ourSteps.clear();
                g_e2eImageSteps.clear();
                g_e2eStepGame = g;
                g_e2eStepPlayer = p;
                if (turn.Run() != 0) {
                    result = "-doAI not reproduced: " + std::string(turn.failed());
                    if (std::getenv("H3_MAP_TRACE"))
                        std::fprintf(stderr, "  refused: day %d player %d: %s\n", day, p, turn.failed());
                    if (std::getenv("H3_IMAGE_ON_REFUSAL")) {  // diagnostics: does the original fault there too?
                        g_e2eMovesDiff.clear();
                        g_e2eBeforeEndTurn = [] { return std::string(); };
                        throwcatch::ThrowCatcher catcher;  // a C++ throw of the image: its site (g_throwFrom)
                        throwcatch::g_throwFrom = 0;
                        const uint32_t fault = throwcatch::CallGuarded(
                            [&] { ref::CallThis<void>(kE2eDoAi, static_cast<void*>(philAi.data()), p); });
                        std::fprintf(stderr, "  the image's doAI: fault %08x, throw from %08x\n", unsigned(fault),
                                     unsigned(throwcatch::g_throwFrom));
                    }
                    // Ours stops at a hero chosen a thousand times in the same state: the image's turn must be endless too.
                    if (std::strstr(turn.failed(), "never moves")) {
                        g_e2eMovesDiff.clear();
                        g_e2eBeforeEndTurn = [] { return std::string(); };
                        uint32_t end = 0;
                        {
                            const EndlessWatch watch;
                            end = throwcatch::CallGuarded(
                                [&] { ref::CallThis<void>(kE2eDoAi, static_cast<void*>(philAi.data()), p); });
                        }
                        if (end == kEndlessTurn) ++g_e2eEndlessTurns;
                        else
                            result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + turn.failed() +
                                     ", but the image's turn ended (" + std::to_string(end) + ")";
                    }
                    return h3::play::kStop;
                }
                g_e2eMovesDiff.clear();
                g_e2eBeforeEndTurn = [&]() -> std::string {
                    if (!beforeEndTurn) return "-";
                    std::swap(game, *beforeEndTurn);
                    std::string c = run.Compare(false);
                    if (c.empty()) c = CompareLogs(g_imageSide.log, side.log);
                    std::swap(game, *beforeEndTurn);
                    return c;
                };
                g_e2eRadars = 0;
                if (!Guarded([&] { ref::CallThis<void>(kE2eDoAi, static_cast<void*>(philAi.data()), p); })) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": doAI faulted in the image";
                    return h3::play::kStop;
                }
                ++turns;
                battles += turn.battles();
                {
                    h3::save::SaveGameState img;
                    savetest::ReadImageGame(g, img);
                    e2etest::AdoptRecordBits(img, st);
                    st.rest.extras.boatPositionBits = img.extras.boatPositionBits;  // a new boat's stack bits
                }
                // computeUALoc's guess keeps the stack bits of its type_point outside x, y, z.
                for (int q = 0; q < 8; ++q) {
                    uint32_t& mine = game.visits.players[size_t(q)].puzzleGuess;
                    mine = (mine & h3::adv::kPointMask) | (h3mtest::U32At(nmtest::PlayerAt(g, q) + 0x39) & ~h3::adv::kPointMask);
                }
                nmtest::Put32(imageSearch.data() + 0x6c, 0);
                AdoptNewBoats(game, g, boatsBefore);
                NormalizeLostTargets(game, g);
                std::string d;
                static const char* const kSteps[3] = {"startTurn", "getTurnAIVars", "endTurn"};
                for (size_t k = 0; k < 3 && d.empty(); ++k)
                    if (k >= probes.size() || k >= g_e2eProbes.size() || probes[k] != g_e2eProbes[k])
                        d = std::string("the RNG after ") + kSteps[k] +
                            (k == 2 ? " (before endTurn: " + (g_e2eMovesDiff.empty() ? std::string("alike") : g_e2eMovesDiff) + ")" : "");
                g_e2eBeforeEndTurn = nullptr;
                if (battleStand)
                    if (std::string b = battleStand->Compare(); !b.empty()) d = b;
                if (d.empty()) d = CompareDialogs(g_image.dialogs, ours.dialogs);
                if (d.empty()) d = CompareVisits(g, game.visits);
                if (d.empty()) d = CompareLogs(g_imageSide.log, side.log);

                if (d.empty()) d = CompareSamples();
                if (d.empty()) d = CompareAdv(session.adv);
                if (d.empty() && *At<int32_t>(kHourGlass) != session.hourGlass) d = "hourglass";
                if (d.empty() && *At<int32_t>(kMoveActive) != session.moveActive) d = "aiHeroMoveActive";
                if (d.empty() && (*At<float>(kE2eComputerBonus) != session.attackComputerBonus ||
                                  *At<float>(kE2eHumanBonus) != session.attackHumanBonus))
                    d = "attack bonuses";
                for (int q = 0; q < 8 && d.empty(); ++q) {
                    d = CompareAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(q), session.ai[size_t(q)]);
                    if (!d.empty()) d = "g_aiPlayers[" + std::to_string(q) + "]: " + d;
                }
                if (d.empty() && g_imageEnds - endsBefore != turn.checkEndGameCalls()) d = "checkEndGame";
                if (d.empty() && g_e2eRadars != ourRadars)
                    d = "updateRadar of the steps " + std::to_string(g_e2eRadars) + " vs " + std::to_string(ourRadars);
                {  // AI-10: the first differing action (step) of the turn, also when a later compare differs first
                    const std::string sd = CompareSteps(g_e2eImageSteps, ourSteps);
                    if (!sd.empty()) d = d.empty() ? "per-action trace: " + sd : d + " (per-action trace: " + sd + ")";
                    g_aiGamesSteps += int(ourSteps.size());
                    g_e2eStepGame = nullptr;
                }
                aiStepRadars += g_e2eRadars;
                if (d.empty()) {
                    const uint8_t* pe = nmtest::PlayerAt(g, p);
                    const PlayerState& ps = game.players[size_t(p)];
                    if (std::memcmp(pe + 0x128, ps.aiResourceValue.data(), 56) != 0) d = "player's resource values";
                    else if (std::memcmp(pe + 0x160, &ps.aiAverageResourceValue, 4) != 0) d = "player's average value";
                }
                if (d.empty()) d = run.Compare(false);
                if (!d.empty()) {
                    result = "day " + std::to_string(day) + " player " + std::to_string(p) + ": " + d;
                    ++firstDiff["turn: " + d.substr(0, d.find(':'))];
                }
                return result.empty() ? 0 : h3::play::kStop;
        };
        // AI-20: the process restart between two days (see AiGamesMode::restartEvery). A fresh process holds the
        // state outside the save as the startup leaves it (re/notes/ai-20.md): g_aiPlayers zero but their team words
        // (aiInitialize), the attack bonuses 0.5 (.data), the adventure manager's context, the hourglass,
        // g_aiHeroMoveActive and the search array new - on our side a new AiSession, on the image's the same values
        // put into its globals (as at the start of each game here); then the save loaded by both and rand() seeded
        // alike (the clock's seed of WM_CREATE and the menus' draws stand for any value).
        auto restart = [&](int32_t day) -> std::string {
            {
                const h3::play::AiSession fresh;
                session.ai = fresh.ai;
                session.adv = fresh.adv;
                session.hourGlass = fresh.hourGlass;
                session.moveActive = fresh.moveActive;
                session.visibilityBit = fresh.visibilityBit;
                session.curWatchPlayer = fresh.curWatchPlayer;
                session.attackComputerBonus = fresh.attackComputerBonus;
                session.attackHumanBonus = fresh.attackHumanBonus;
                session.field = fresh.field;
                session.oneUse = fresh.oneUse;
                session.search = h3::adv::SearchArray{};
            }
            for (int k = 0; k < 8; ++k) PutAi(At<uint8_t>(kAiPlayers) + 0x98 * size_t(k), session.ai[size_t(k)]);
            *At<float>(kE2eComputerBonus) = session.attackComputerBonus;
            *At<float>(kE2eHumanBonus) = session.attackHumanBonus;
            PutAdv(session.adv, 0);
            *At<int32_t>(kHourGlass) = 0;
            *At<int32_t>(kMoveActive) = 0;
            ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
            ref::CallThis<void>(kSearchInit, static_cast<void*>(imageSearch.data()));
            // The process's own state the load keeps (ReloadBoth): as the startup leaves it - the town name pools
            // whole (TPickRandomTownName(0, 15)) and g_puzzlePiecesRemoved clear.
            for (h3::game::NameIndex& v : st.game.townNamePools) v = h3::game::MakeNameIndex(0, 15);
            for (int k = 0; k < h3::game::kTownTypeCount; ++k) {
                uint8_t* v = At<uint8_t>(nmtest::nm::kNamePools) + 0x18 * k;
                uint8_t* b = const_cast<uint8_t*>(h3mtest::Ptr(v + 0xc));
                nmtest::Put32(v + 4, 16);
                if (b) std::memset(b, 1, 16);
            }
            st.game.visits.puzzleRemoved = 0;
            std::memset(At<uint8_t>(ov::kPiecesRemoved), 0, 6);
            std::string skip;
            const uint32_t seed = uint32_t(maps0 * 7717 + day * 131 + 7);
            const std::string d = e2etest::ReloadBoth(s, g, st, seed, skip);
            if (!d.empty()) return d;
            if (!skip.empty()) return "-" + skip;
            // FULL-CRASH-14: the loaded game goes on with its current player watched, as the application's Game::Run
            // takes it after a load; game::load GOG 0x4bcda0 sets g_curWatchPlayer and g_mapVisibilityBit alike (the
            // image's own globals). The fresh session's 0 left a computer's teleport seen by the image only.
            session.visibilityBit = uint16_t(1u << (st.currentPlayer & 7));
            session.curWatchPlayer = st.currentPlayer;
            if (!ai20Start.empty()) Ai20Compare(ai20Start);
            ++g_aiGamesRestarts;
            return {};
        };
        hooks.afterDay = [&](int32_t day) -> int {
            // With human players the image's own nextPlayer runs perDay.
            if (!humans && !imageDayRan) ref::CallThis<void>(kE2ePerDay, static_cast<void*>(g));
            imageDayRan = false;
            {
                h3::save::SaveGameState img;
                savetest::ReadImageGame(g, img);
                e2etest::AdoptHeroBits(img, st);
            }
            const e2etest::SaveDiff sd = e2etest::CompareSaves(g, st);
            if (!sd.bytes.empty()) {
                result = "day " + std::to_string(day) + " saved: " + (sd.field.empty() ? "?" : sd.field) + " [" +
                         sd.bytes + "]";
                ++firstDiff["save: " + sd.field.substr(0, sd.field.find(" ("))];
                return h3::play::kStop;
            }
            // Round 7: game::getBoatsBuilt 0x4ccdd0 (the shipyard's limit) over the day's boats.
            {
                const int32_t theirs = ref::CallThis<int32_t>(ref::Addr{0x4cca90, 0}, static_cast<void*>(g));
                const int32_t mine = h3::town::BoatsBuilt(st.game);
                if (theirs != mine) {
                    result = "day " + std::to_string(day) + " getBoatsBuilt: " + std::to_string(theirs) + " vs " +
                             std::to_string(mine);
                    return h3::play::kStop;
                }
            }
            ++daysAlike;
            if (day == days) ++gamesAllDays;
            if (g_aiGames.name) ++g_aiGamesDays;
            if (g_aiGames.grail) {
                for (int q = 0; q < 8; ++q)
                    if (h3::play::TakesTurn(st.game, q))
                        g_grailCounts.guessDays += h3::adv::PointX(st.game.visits.players[size_t(q)].puzzleGuess) >= 0;
                const bool gone = !st.game.grail.present;
                g_grailCounts.found += gone && !grailGone;
                grailGone = gone;
            }
            if (g_aiGames.untilWon) {  // AI-13: the game is decided when at most one player still takes turns
                int playing = 0;
                for (int q = 0; q < 8; ++q) playing += h3::play::TakesTurn(st.game, q);
                if (playing <= 1) {
                    ++g_aiGamesWon;
                    ++gamesAllDays;
                    return h3::play::kStop;
                }
            }
            if (g_aiGames.restartEvery > 0 && day % g_aiGames.restartEvery == 0 && day < days) {
                // AI-20: the game saved at the end of this day, the process restarted, the save loaded (both sides).
                const std::string rd = restart(day);
                if (!rd.empty()) {
                    result = "day " + std::to_string(day) + " restart: " + rd;
                    ++firstDiff["restart: " + rd.substr(0, rd.find(':'))];
                    return h3::play::kStop;
                }
            }
            return 0;
        };
        h3::play::LoopResult lr;
        if (!humans) {
            h3::play::RunDays(st, dc, days, hooks, lr);
        } else {
            // The original's loop: the first human, its doNewTurn, then turn after turn with nextPlayer between them.
            td.ai = &data;
            td.arrayText = &arrayText;
            td.texts = &s.db.texts;
            // Round 7: every third game shows the hot-seat "player's turn" window between human players
            // (g_blackoutPlayer; nextPlayer's getName and genrltxt 14, waitForPlayer's dialog), with two or three
            // human players counted (one: the gate keeps the window shut).
            const int hs = hotSeatCounter++;
            // The overlaid-player mode (Diff_E2E_OorPlayer): always the hot seat's window, two or three humans.
            e2ehuman::SetHotSeatWindow(hs % 3 == 1 || oorMode,
                                       oorMode ? int32_t(2 + hs % 2) : int32_t(1 + hs % 3 + hs / 3 % 2));
            hotSeatGames += hs % 3 == 1;
            e2ehuman::FillTurnData(td);
            e2ehuman::SetTexts(&s.db.texts);
            for (int k = 0; k < 8; ++k)
                td.playerColors[size_t(k)] = *At<const char*>(ref::Addr{0x6a7e60 + 4 * uint32_t(k), 0});
            for (int k = 0; k < 7; ++k) td.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
            td.emptyPlayerName =
                reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(At<uint8_t>(ref::Addr{0x4ce820, 0}) + 0x5f)));
            h3::play::TurnHooks tt;
            std::vector<std::array<int8_t, 8>> ourAutosaves;
            std::vector<e2ehuman::AutosaveHero> ourAutosaveHeroes;  // L1-04: the hero context at each autosave
            e2ehuman::TakeAutosaveCountdowns();
            e2ehuman::TakeAutosaveHeroes();
            // L2B-B02: doNewTurn's checkDimNextHeroBut, logged as the image's is.
            tt.nextHeroButton = [&side, &st](h3::adv::HeroContextWorld& hc) {
                const std::optional<bool> on = h3::adv::NextHeroButtonEnabled(hc, st.currentPlayer);
                side.log.push_back({kLogDimNextHero, on ? int32_t(*on) : -1, 0, 0, 0, 0});
            };
            tt.autosave = [&ourAutosaves, &ourAutosaveHeroes, &st, &session](int32_t) {
                std::array<int8_t, 8> cd{};
                for (size_t p = 0; p < 8 && p < st.rest.players.size(); ++p) cd[p] = int8_t(st.rest.players[p].raw[0x3d]);
                ourAutosaves.push_back(cd);
                ourAutosaveHeroes.push_back(e2ehuman::OurAutosaveHero(st, session.adv.curHeroMobile));
            };
            // The image's extendedDialog (ImgExtendedDialog) draws an answer from its script for m_dialogReturn: ours
            // draws one too, or the answers after it (a level-up window's) come from another place in the stream.
            tt.extended = [&ours](const h3::play::RewardDialog& d) {
                ours.dialogs.push_back(e2ehuman::ImageRecord(d));
                ours.Answer();
            };
            td.remoteOn = data.remoteOn = false;
            if (net || oorMode) netOurs.Wire(tt, data);
            th.levelUp = [&ours](const HeroState&, int32_t primary, int32_t icon1, int32_t icon2) {
                ours.dialogs.push_back(LevelUpRecord(primary, icon1, icon2));
                return LevelUpAnswer(ours.Answer());
            };
            th.extendedDialog = [&ours](const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& r,
                                        int32_t timeout) {
                ours.dialogs.push_back(e2ehuman::ImageRecord({text, r}));
                ours.dialogs.back().args[3] = timeout;  // the image's record keeps extendedDialog's last argument
                ours.Answer();
            };
            // nextPlayer's and doNewTurn's messages (the hot seat's "player's turn" window, the death countdown, the
            // new week) go to the image's normalDialog (ImgDialog), which draws an answer: ours draws one too. The
            // road of Taraz (CHI) in a hot-seat game: the window came before three reward windows and a level-up
            // window, whose answer then was the stream's next one (Archery upgraded in the original, Air Magic in ours).
            th.messageRecorded = [&ours](const EndGameDialog&) { ours.Answer(); };
            for (int k = 0; k < 8; ++k) data.colors[size_t(k)] = td.playerColors[size_t(k)];
            for (int k = 0; k < 7; ++k) data.resourceNames[size_t(k)] = td.resourceNames[size_t(k)];
            if (battleStand) {
                battleStand->Forget();
                battleStand->host.image = [](const EndGameDialog& e) { g_image.dialogs.push_back(e); };
                battleStand->host.ours = [&ours](const EndGameDialog& e) { ours.dialogs.push_back(e); };
                battleStand->host.answer = [&ours] { return ours.Answer(); };
                battleStand->host.extended = th.extendedDialog;
                th.blackoutPlayer = td.blackoutPlayer;  // doCombat's "under attack" message of the hot seat
                th.numHumanPlayers = td.numHumanPlayers;
                th.humanCombat = [&](const h3::adv::VisitWorld::HumanBattle& in) { return battleStand->Fight(st, data, in); };
            }
            g_image = Script{};
            StartImageSamples();
            ours = Script{};
            StartOurSamples();
            // After a hand-over: the image's nextPlayer, then the dialogs, the current player, the context and the game.
            auto compareHandOver = [&](const char* what, bool gameOver) -> std::string {
                std::string d;
                if ((*At<int32_t>(kGameOver) != 0) != gameOver) d = "the end of the game";
                if (d.empty() && *At<int32_t>(nmtest::nm::kCurrentPlayer) != st.currentPlayer) d = "the current player";
                if (d.empty()) d = CompareDialogs(g_image.dialogs, ours.dialogs);
                if (d.empty()) d = CompareAdv(session.adv);
                if (d.empty() && *At<uint8_t>(kVisibilityBit) != uint8_t(session.visibilityBit)) d = "the visibility bit";
                if (d.empty() && e2ehuman::ImageWatchPlayer() != session.curWatchPlayer) d = "g_curWatchPlayer";
                if (d.empty()) {
                    // L2B-B02: doNewTurn's checkDimNextHeroBut (the host logs are not compared at a hand-over; the
                    // turn's own entries were compared before, so the counts of the button's calls must agree).
                    auto dims = [](const std::vector<LogEntry>& log) {
                        std::vector<int32_t> v;  // the button's state per call (1: enabled)
                        for (const LogEntry& e : log)
                            if (e[0] == kLogDimNextHero) v.push_back(e[1]);
                        return v;
                    };
                    const std::vector<int32_t> theirs = dims(g_imageSide.log), mine = dims(side.log);
                    if (theirs != mine) {
                        d = "L2B-B02: checkDimNextHeroBut's button states";
                        for (int32_t x : theirs) d += " " + std::to_string(x);
                        d += " /";
                        for (int32_t x : mine) d += " " + std::to_string(x);
                    } else {
                        for (int32_t x : theirs) ++handOverDims[size_t(x != 0)];
                    }
                    auto drop = [](std::vector<LogEntry>& log) {
                        log.erase(std::remove_if(log.begin(), log.end(),
                                                 [](const LogEntry& e) { return e[0] == kLogDimNextHero; }),
                                  log.end());
                    };
                    drop(g_imageSide.log);
                    drop(side.log);
                }
                if (d.empty()) {
                    const std::vector<std::array<int8_t, 8>> img = e2ehuman::TakeAutosaveCountdowns();
                    if (img != ourAutosaves)
                        d = "the autosaves (" + std::to_string(img.size()) + " vs " + std::to_string(ourAutosaves.size()) +
                            ", their death countdowns)";
                    else if (!img.empty())
                        ++g_countdownStats["autosaves alike"];
                    ourAutosaves.clear();
                    const std::vector<e2ehuman::AutosaveHero> imgHeroes = e2ehuman::TakeAutosaveHeroes();
                    if (d.empty()) d = e2ehuman::CompareAutosaveHeroes(imgHeroes, ourAutosaveHeroes);
                    ourAutosaveHeroes.clear();
                }
                if (d.empty()) {
                    h3::save::SaveGameState img;
                    savetest::ReadImageGame(g, img);
                    e2etest::AdoptRecordBits(img, st);
                    e2etest::AdoptHeroBits(img, st);
                    d = run.Compare(false);
                }
                g_image = Script{};
                StartImageSamples();
                ours = Script{};
                StartOurSamples();
                if (d.empty()) return {};
                ++firstDiff[std::string(what) + ": " + d.substr(0, d.find(':'))];
                return std::string(what) + " (day " + std::to_string(game.date.day) + " player " +
                       std::to_string(st.currentPlayer) + "): " + d;
            };
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            {
                // Branch coverage round 14: in the hot-seat games of the window above, game::setupFirstPlayer GOG
                // 0x4c0630 runs with g_mpNetProtocol 3 (its inlined getLocalPlayerGamePos: the first human player,
                // else the last human below it); the protocol is put back after it on both sides.
                const bool hotSeat = !net && hs % 3 == 1;
                int32_t* protocol = At<int32_t>(ref::Addr{0x698a40, 0});  // g_mpNetProtocol
                const int32_t wasImage = *protocol, wasOurs = td.mpProtocol;
                if (hotSeat) *protocol = td.mpProtocol = 3;
                e2ehuman::ImageSetupFirstPlayer(g);
                h3::play::SetupFirstPlayer(st, td, session, net ? &netOurs.playerTurn : nullptr);
                *protocol = wasImage;
                td.mpProtocol = wasOurs;
            }
            dc.currentPlayer = st.currentPlayer;
            bool probed = false;
            if (probeKind == 6) {
                probeKind = -1;
                const int32_t p0 = st.currentPlayer;
                std::vector<h3::map::TimedEvent>& ev = game.map.map.events;
                const h3mtest::ImageVec iv = h3mtest::Vec(s.ls->fm + 0x80, 0x34);
                h3::map::PlayerTowns& pt = game.playerTowns[size_t(p0 & 7)];
                if (p0 >= 0 && p0 < 8 && !ev.empty() && iv.count == ev.size() && pt.count >= 0 && pt.count < 48) {
                    probed = true;
                    h3::map::TimedEvent& e = ev[0];
                    e.players = 0xff;
                    e.humans = e.computers = 1;
                    e.firstDay = 36;
                    e.period = 0;
                    uint8_t* ie = const_cast<uint8_t*>(iv.At(0, 0x34));
                    ie[0x2c] = 0xff;
                    ie[0x2d] = ie[0x2e] = 1;
                    std::memcpy(ie + 0x30, &e.firstDay, 2);
                    std::memcpy(ie + 0x32, &e.period, 2);
                    uint8_t* rec = nmtest::PlayerAt(g, p0);
                    pt.towns[size_t(pt.count)] = -1;
                    rec[0x40 + pt.count] = 0xff;
                    ++pt.count;
                    rec[0x3e] = uint8_t(pt.count);
                    game.date.day = 1;  // day 36: month 2, week 2, day 1
                    game.date.week = 2;
                    game.date.month = 2;
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    game.campaign = true;
                    game.bigCampaignIndex = 8;
                    game.campaignMapIndex = 0;
                    const uint8_t savedCampaign = *At<uint8_t>(ref::Addr{0x69779c, 0});
                    *At<uint8_t>(ref::Addr{0x69779c, 0}) = 1;  // g_inCampaign
                    std::memcpy(g + 0x1f45c, &game.bigCampaignIndex, 4);
                    g[0x1f45a] = 0;
                    const int ov = h3::play::DoNewTurn(st, td, session, th, tt);
                    const uint32_t fault = throwcatch::CallGuarded([&] { e2ehuman::ImageDoNewTurn(g); });
                    *At<uint8_t>(ref::Addr{0x69779c, 0}) = savedCampaign;
                    const std::string why = tt.failed ? tt.failed : "?";
                    const std::string name = "the campaign's population event over a town list -1";
                    if (ov == kNotReproduced && fault == EXCEPTION_ACCESS_VIOLATION) {
                        ++crashProbes[name + ": the image faulted, ours refused (" + why + ")"];
                    } else if (ov == kNotReproduced && fault == 0) {
                        ++crashProbes[name + ": ours refused, the image ran (" + why + ")"];
                        result = "-crash probe: " + name + ": ours refused (" + why + "), the image ran";
                    } else {
                        result = "crash probe: " + name + ": ours " +
                                 (ov == kNotReproduced ? "refused (" + why + ")" : std::string("ran")) +
                                 ", the image's fault " + std::to_string(fault);
                        ++firstDiff["crash probe: " + name];
                    }
                } else {
                    ++crashProbes["the campaign's population event: skipped (no time event)"];
                    if (probeMode) probeSkipped();
                }
            }
            struct HackedTown {
                int town = -1;
                uint8_t* ours = nullptr;
                uint8_t* image = nullptr;
                uint8_t oursWas = 0, imageWas = 0;
            } hackedTown;
            if (probeKind == 7) {
                probeKind = -1;
                const int32_t p0 = st.currentPlayer;
                std::mt19937 pr(uint32_t(probeCounter * 7919 + 5));
                game.date.day = 1;
                // Round 7: the first week every other time (the new month's messages: its type and creature).
                game.date.week = int16_t(probeCounter / 8 % 2 ? 1 : 1 + pr() % 4);
                game.date.month = int16_t(1 + pr() % 3);
                if (game.date.week == 1 && game.date.month == 1) game.date.month = 2;
                std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                game.weekType = int32_t(pr() % 5) - 1;  // -1..3 (3: a hacked save, no message text)
                game.weekCreature = game.weekType == 0 ? int32_t(pr() % 15) : game.weekType == 2 ? 12 : int32_t(pr() % 145);
                game.monthType = int32_t(pr() % 3);
                game.monthCreature = game.monthType == 0 ? int32_t(pr() % 10) : int32_t(pr() % 145);
                // Round 9: every other kind-7 probe is the new month's message (week 1, week type 0) with the month
                // types in turn, and in every other round of those (and of the week creature's) a hacked save's
                // creature outside the table: doNewTurn's 0..150 check gives "" (0x691210). 150 itself reads past the
                // table (the original reads unknown memory there: left out).
                const int k7 = (probeCounter - 1) / 8;  // probeCounter is past this map's: the sample runs k7 0..3
                static const int32_t kHackedCreature[] = {-1, 151, 1000, -100000};
                // 0..3: the month's message (1 hacked, 0, 1, 2); 4: the week's, hacked. Coverage round 22: the sample
                // runs k7 0..3 only (one probe each), so the week's hacked creature (doNewTurn's "" arm of the week,
                // GOG 0x4ccce7) takes k7 3 and the plague month moves to k7 4 (H3_FULL).
                static const int kVariantOf[5] = {0, 1, 2, 4, 3};
                const int variant = kVariantOf[k7 % 5];
                if (variant < 4) {
                    game.date.week = 1;
                    if (game.date.month == 1) game.date.month = 2;
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    game.weekType = 0;
                    game.weekCreature = int32_t(pr() % 15);
                    static const int32_t kMonthType[] = {1, 0, 1, 2};
                    game.monthType = kMonthType[variant];
                    if (game.monthType == 1)
                        game.monthCreature = variant == 0 ? kHackedCreature[pr() % 4] : int32_t(pr() % 145);
                    else if (game.monthType == 0)
                        game.monthCreature = int32_t(pr() % 10);  // g_monthNames[10]: no check in doNewTurn
                } else {
                    game.date.week = int16_t(2 + pr() % 3);
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    game.weekType = 1;
                    game.weekCreature = kHackedCreature[pr() % 4];
                }
                *weekType.p = game.weekType;
                *weekCreature.p = game.weekCreature;
                *monthType.p = game.monthType;
                *monthCreature.p = game.monthCreature;
                if (p0 >= 0 && p0 < 8) {
                    static const int8_t kCountdown[] = {-1, 0, 1, 2, 7, 127};
                    // Round 9: the odd probes the last day of the countdown (its own message and getName arm).
                    const int8_t cd = k7 % 2 ? int8_t(1) : kCountdown[pr() % 6];
                    st.rest.players[size_t(p0)].raw[0x3d] = uint8_t(cd);
                    nmtest::PlayerAt(g, p0)[0x3d] = uint8_t(cd);
                    if (k7 % 2 || pr() % 2) {  // a custom name (lower case first: getPlayerName capitalizes it)
                        static const char* const kNames[] = {"vasya", "Player", "red", "x"};
                        std::array<char, 21>& name = game.players[size_t(p0)].name;
                        name.fill(0);
                        // The odd probes: the name doNewTurn's inlined getName compares with (0x677d30): the
                        // color's name instead.
                        std::snprintf(name.data(), name.size(), "%s",
                                      k7 % 2 && !td.emptyPlayerName.empty() ? td.emptyPlayerName.c_str() : kNames[pr() % 4]);
                        std::memcpy(nmtest::PlayerAt(g, p0) + 0xcc, name.data(), name.size());
                    }
                }
                ++crashProbes["the first doNewTurn's messages (both run)"];
                // oor-close-texts: every other kind-7 probe, a hacked save's town type outside 0..8 (the signed byte
                // at town+4) on one of the player's towns with a built dwelling, and the first town event made a
                // creature-only reward for it, due today: town::giveEventReward reads g_dwellingType's words around
                // the table (rows 62..127 lie on the exe's strings and pointer tables from 0x675514: the creature's
                // low word past 150, showCreatureRewards' getArmyName "" arm, GOG 0x5c0520). The type is put back
                // after the first doNewTurn on both sides (the recruits it added stay, alike).
                std::vector<h3::map::TownEvent>& te = game.map.map.objects.townEvents;
                const h3mtest::ImageVec iv = h3mtest::Vec(s.ls->fm + 0x90, 0x50);
                uint8_t* townsBegin =
                    reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(g + 0x21610 + 4)));
                if (k7 % 2 == 0 && p0 >= 0 && p0 < 8 && !te.empty() && iv.count == te.size() && townsBegin) {
                    for (size_t ti = 0; ti < game.towns.size() && ti < 0x100 && hackedTown.town < 0; ++ti) {
                        const h3::game::TownState& tw = game.towns[ti];
                        if (int8_t(tw.owner) != p0) continue;
                        for (int lv = 0; lv < 7; ++lv)
                            if (h3::game::IsBuildingBuilt(tw, 30 + lv, true)) {
                                static const int8_t kHackedTypes[] = {100, 9, 62, 127, 40, 77, 120, 10};
                                const int8_t type = kHackedTypes[hackedTownProbes % 8];
                                hackedTown.town = int(ti);
                                hackedTown.ours = &game.towns[ti].type;
                                hackedTown.image = townsBegin + ti * 0x168 + 4;
                                hackedTown.oursWas = *hackedTown.ours;
                                hackedTown.imageWas = *hackedTown.image;
                                *hackedTown.ours = uint8_t(type);
                                *hackedTown.image = uint8_t(type);
                                h3::map::TownEvent& e = te[0];
                                e.town = uint8_t(ti);
                                e.event.players = 0xff;
                                e.event.humans = e.event.computers = 1;
                                e.event.firstDay = 0;
                                e.event.period = 1;
                                e.buildings = 0;
                                for (int k = 0; k < 7; ++k) e.creatures[k] = uint16_t(k == lv ? 3 + hackedTownProbes % 5 : 0);
                                uint8_t* ie = const_cast<uint8_t*>(iv.At(0, 0x50));
                                ie[0x2c] = 0xff;
                                ie[0x2d] = ie[0x2e] = 1;
                                std::memcpy(ie + 0x30, &e.event.firstDay, 2);
                                std::memcpy(ie + 0x32, &e.event.period, 2);
                                ie[0x34] = uint8_t(ti);
                                std::memset(ie + 0x38, 0, 8);
                                std::memcpy(ie + 0x40, e.creatures, 14);
                                ++hackedTownProbes;
                                ++crashProbes["a hacked town type's creature event (both run)"];
                                // The port's rows (TurnData::dwellingTypeRows: the tests take the image's, the app
                                // the exe file's bytes) against the file: rows 9..127 hold the file's values here
                                // (the words before the table do not: a negative type is refused).
                                const uint8_t* file = s.exe.At(h3::play::kDwellingTypeRowsAddress,
                                                               h3::play::kDwellingTypeRows * 4);
                                for (size_t w = 0; file && w < h3::play::kDwellingTypeRows; ++w) {
                                    int32_t v;
                                    std::memcpy(&v, file + 4 * w, 4);
#ifdef H3_HD_STAND
                                    // SoD_SP's four names in the campaign bonuses' pictures lie in rows 66.. .
                                    if (hdopt::SodSpPictureSlot(h3::play::kDwellingTypeRowsAddress + uint32_t(4 * w))) continue;
#endif
                                    if (w < td.dwellingTypeRows.size() && v != td.dwellingTypeRows[w])
                                        test::Fail(__FILE__, __LINE__,
                                                   "g_dwellingType's row " + std::to_string(w / 14) + " word " +
                                                       std::to_string(w % 14) + " differs from the exe file");
                                }
                                break;
                            }
                    }
                }
            }
            // OORR-Q7-6a (Diff_E2E_NetDays, a stream of its own): one game in four the first turn's local human has
            // no towns and its death countdown at 0, with another living human; its doNewTurn runs with g_remoteOn
            // and adventure control on both sides: checkEndGame's playerDead -> handleRemoteDeadPlayerExit GOG
            // 0x4f4c00 (the image's own; ours h3::net::HandleRemoteDeadPlayerExit over a NetGameState of the stand's
            // state, as the app's binding) moves g_netLocalGamePos / g_currentPlayer to the next human, whose turn
            // the rest of doNewTurn starts (DoNewTurn's moved-seat arm). Compared as the first turn, with the
            // network calls (the dead message, the save transfer, remoteCleanup).
            bool movedSeat = false, movedSeatExit = false;
            const int32_t localPosWas = *At<int32_t>(ref::Addr{0x6995a4, 0}), ourLocalPosWas = td.localGamePos;
            std::unique_ptr<nn::SeatHost> seatHost;
            std::unique_ptr<h3::net::NetGameState> seatNet;
            const uint8_t gameModeWas = *At<uint8_t>(nn::kGameMode);
            const int32_t protocolWas = *At<int32_t>(nn::kMpNetProtocol);
            const uint8_t followWas = *At<uint8_t>(ref::Addr{0x682a88, 0});  // g_followPlayerMode [GOG 0x682a38]
            if (net && !probed) {
                static std::mt19937 seatRng(0x4f4c00u);
                const int32_t p = st.currentPlayer;
                const bool pick = seatRng() % 4 == 0;
                bool other = false;
                for (int q = 0; q < 8; ++q)
                    if (q != p && game.players[size_t(q)].human && !game.isDead[size_t(q)]) other = true;
                if (pick && other && p >= 0 && p < 8 && game.players[size_t(p)].human &&
                    st.rest.players[size_t(p)].raw[0xe1]) {
                    movedSeat = true;
                    // Half the cases this machine's seat is the dead one (getLocalPlayerGamePos: g_localGamePos = p):
                    // handleRemoteDeadPlayerExit's own arm (the next human, the save transfer, remoteCleanup); the
                    // others take handlePlayerDead's (the turn's seat moved to the next human, g_playerTurn).
                    if (seatRng() % 2 == 0) {
                        *At<int32_t>(ref::Addr{0x6995a4, 0}) = p;  // g_localGamePos
                        td.localGamePos = p;
                    }
                    game.players[size_t(p)].townCount = 0;
                    game.playerTowns[size_t(p)].count = 0;
                    st.rest.players[size_t(p)].raw[0x3d] = 0;  // m_deathCountDown
                    nmtest::PlayerAt(g, p)[0x3e] = 0;
                    nmtest::PlayerAt(g, p)[0x3d] = 0;
                    *At<int32_t>(nn::kRemoteOn) = 1;
                    // g_followPlayerMode 0 as ours models it (the stand's image keeps 1): the moved seat's
                    // setHeroContext takes the network arm's early return for another machine's human on both sides.
                    *At<uint8_t>(ref::Addr{0x682a88, 0}) = 0;
                    td.remoteOn = data.remoteOn = true;
                    *At<int32_t>(nn::kAdvControl) = 1;
                    data.adventureControl = true;
                    nn::Reset();
                    seatHost = std::make_unique<nn::SeatHost>(game, s.tables);
                    seatNet = std::make_unique<h3::net::NetGameState>();
                    // playerDead's map changes (the heroes and towns given up) with adventure control and g_remoteOn:
                    // sendMapChange GOG 0x482390's transmitRemoteData(change, all, 0, 1), as the app binds it.
                    // sendMapChange sends only with adventure control and g_remoteOn (both read afresh: the exit
                    // arm's remoteCleanup clears g_remoteOn before checkEndGame's later deaths give their maps up).
                    data.sendMapChange = [&data](const std::vector<uint8_t>& m) {
                        if (!data.adventureControl || !data.remoteOn) return;
                        nn::g_ours.push_back("transmit to 127 01 " + nb::Hex(m.data(), m.size()));
                    };
                    data.victoryNet.remoteDeadPlayerExit = [&](int32_t player, uint8_t show) {
                        // The session's mirror of the game (Game::NetSync), the seats back after (NetSyncBack).
                        h3::net::NetGameState& ns = *seatNet;
                        for (int q = 0; q < 8; ++q) {
                            std::array<uint8_t, 0x168> rec = st.rest.players[size_t(q)].raw;
                            h3::play::PutPlayerRecord(game.players[size_t(q)], game.playerTowns[size_t(q)],
                                                      game.visits.players[size_t(q)], rec);
                            rec[h3::net::player_field::kIsHuman] = game.players[size_t(q)].human;
                            std::memcpy(ns.Player(q), rec.data(), rec.size());
                            ns.playerDisabled[size_t(q)] = int8_t(game.isDead[size_t(q)]);
                            ns.teams[size_t(q)] = int8_t(game.map.header.raw[0x0d + size_t(q)]);
                        }
                        ns.numPlayers = game.playerCount, ns.numDeadPlayers = game.unk1f635;
                        ns.remoteOn = 1;
                        ns.netLocalGamePos = ns.currentPlayer = st.currentPlayer;
                        ns.playerTurn = netOurs.playerTurn;
                        ns.curPlayerBit = uint8_t(1u << (st.currentPlayer & 7));
                        ns.localGamePos = td.localGamePos;
                        ns.mpNetProtocol = td.mpProtocol;
                        ns.numHumanPlayers = td.numHumanPlayers;
                        ns.gameOver = st.gameOver;
                        ns.defeatedAllPlayers = st.defeatedAllPlayers;
                        ns.thisNetGotAdventureControl = 1;
                        h3::net::HandleRemoteDeadPlayerExit(ns, *seatHost, player, show);
                        for (int q = 0; q < 8; ++q) {
                            game.players[size_t(q)].human = ns.Player(q)[h3::net::player_field::kIsHuman];
                            game.isDead[size_t(q)] = uint8_t(ns.playerDisabled[size_t(q)]);
                        }
                        if (ns.gameOver) st.gameOver = ns.gameOver;
                        if (ns.defeatedAllPlayers) st.defeatedAllPlayers = ns.defeatedAllPlayers;
                        if (ns.currentPlayer >= 0 && ns.currentPlayer < 8) st.currentPlayer = ns.currentPlayer;
                        netOurs.playerTurn = ns.playerTurn;
                        movedSeatExit = ns.remoteOn == 0;  // the exit arm's remoteCleanup ran
                        if (movedSeatExit) td.remoteOn = data.remoteOn = false;  // g_remoteOn, as the app's binding
                        return std::optional<h3::game::VictoryContext::Net::AfterExit>(
                            {ns.netLocalGamePos, ns.remoteOn != 0, ns.curPlayerBit});
                    };
                }
            }
            if (!probed) e2ehuman::ImageDoNewTurn(g);
            const int start = probed ? h3::play::kStop : h3::play::DoNewTurn(st, td, session, th, tt);
            if (movedSeat && std::getenv("H3_MAP_TRACE"))
                std::fprintf(stderr, "  moved seat: exit %d, local %d -> image %d ours %d, current %d\n", int(movedSeatExit),
                             localPosWas, *At<int32_t>(ref::Addr{0x6995a4, 0}), td.localGamePos, st.currentPlayer);
            if (movedSeat) {
                *At<int32_t>(nn::kRemoteOn) = 0;
                *At<uint8_t>(nn::kGameMode) = gameModeWas;
                *At<int32_t>(nn::kMpNetProtocol) = protocolWas;
                *At<uint8_t>(ref::Addr{0x682a88, 0}) = followWas;
                td.remoteOn = data.remoteOn = false;
                *At<int32_t>(nn::kAdvControl) = 0;
                data.adventureControl = false;
                data.victoryNet.remoteDeadPlayerExit = nullptr;
                data.sendMapChange = nullptr;
                *At<int32_t>(ref::Addr{0x6995a4, 0}) = localPosWas;
                td.localGamePos = ourLocalPosWas;
                if (seatHost->refused_ || start == kNotReproduced) {
                    ++nn::g_movedSeatsRefused;
                } else {
                    const std::string netDiff = nn::Compare(netOurs, g, game);
                    if (!netDiff.empty()) {
                        result = "the moved seat's first turn: " + netDiff;
                        ++firstDiff["OORR-Q7-6a: network"];
                    } else {
                        ++nn::g_movedSeats;
                        nn::g_movedSeatExits += movedSeatExit;
                    }
                }
            }
            if (hackedTown.town >= 0) {
                *hackedTown.ours = hackedTown.oursWas;
                *hackedTown.image = hackedTown.imageWas;
                hackedTown.town = -1;
            }
            if (probed) {
            } else if (start == kNotReproduced) {
                result = std::string("-doNewTurn not reproduced: ") + (tt.failed ? tt.failed : "?");
            } else if (result.empty()) {
                result = compareHandOver(movedSeat ? "the moved seat's first turn" : "the first turn",
                                         start == h3::play::kStop);
                if (result.empty() && start == h3::play::kStop) ++gamesOver;
            }
            bool oorDone = false;
            if (oorMode && result.empty() && start == 0 && !probed) {
                oorDone = true;
                lr.result = h3::play::kStop;  // the map ends with the probes
                result = OorProbes(g, st, dc, td, data, session, th, tt, ours, netOurs, compareHandOver, oorNext,
                                   oorStats, oorValues, [&] {
                                       ourAutosaves.clear();
                                       ourAutosaveHeroes.clear();
                                   });
                e2ehuman::SetAutosave(false);
                td.autosave = false;
            }
            bool imageHandOverFaulted = false;
            imageNextPlayer = [&]() -> bool {
                if (net) *At<int32_t>(nn::kRemoteOn) = 1;
                const bool ran = Guarded([&] { e2ehuman::ImageNextPlayer(g); });
                if (net) *At<int32_t>(nn::kRemoteOn) = 0;
                imageHandOverFaulted = !ran;
                return ran;
            };
            hooks.afterNextPlayer = [&](bool, bool over) -> int {
                if (std::getenv("H3_MAP_TRACE")) {
                    std::fprintf(stderr, "  nextPlayer -> %d (date %d/%d/%d) boats %d/%d\n", st.currentPlayer, game.date.day, game.date.week, game.date.month, int(game.map.map.objects.boats.size()), int(h3mtest::Vec(g + 0x4e3b8, 0x28).count));
                    for (const EndGameDialog& e : ours.dialogs) std::fprintf(stderr, "    ours: %d %s\n", e.args[0], e.text.substr(0, 60).c_str());
                }
                const bool ran = imageDayRan ? !imageHandOverFaulted : imageNextPlayer();
                imageDayRan = false;
                if (net) td.remoteOn = data.remoteOn = false;
                if (!ran) {
                    result = "nextPlayer faulted in the image (day " + std::to_string(game.date.day) + ")";
                    return h3::play::kStop;
                }
                ++handOvers;
                const std::string netDiff = net ? nn::Compare(netOurs, g, game) : std::string();
                result = compareHandOver("nextPlayer", over);
                if (result.empty() && !netDiff.empty()) {
                    result = "nextPlayer (day " + std::to_string(game.date.day) + " player " +
                             std::to_string(st.currentPlayer) + "): " + netDiff;
                    ++firstDiff["nextPlayer: network"];
                }
                if (result.empty() && over) ++gamesOver;
                return result.empty() ? 0 : h3::play::kStop;
            };
            if (probed) lr.result = h3::play::kStop;  // the crash probe ended the map
            if (net) {  // g_remoteOn for nextPlayer only (ours: from the end of a turn to the hand-over's compare)
                auto inner = hooks.turn;
                hooks.turn = [&td, &data, inner](int32_t p, int32_t day) {
                    td.remoteOn = data.remoteOn = false;
                    *At<int32_t>(nn::kRemoteOn) = 0;
                    const int v = inner(p, day);
                    td.remoteOn = data.remoteOn = true;
                    // The image's too, ours running first: on the HD stand mod::Multiplayer reads it (the options of SoD_SP
                    // that are off in a network game).
                    *At<int32_t>(nn::kRemoteOn) = 1;
                    nn::Reset();
                    return v;
                };
            }
            if (g_countdownMode) {  // GF-VIC-02: the countdown and the autosave option set as a human turn ends
                auto inner = hooks.turn;
                hooks.turn = [&, inner](int32_t p, int32_t day) {
                    const int v = inner(p, day);
                    static test::Tick<int> turnCount{"turnCount"};
                    if (v != 0 || p < 0 || p > 7 || !st.game.players[size_t(p)].human) return v;
                    static const int8_t kValues[5] = {7, 3, 1, 0, -1};
                    const int n = turnCount++;
                    const int8_t cd = kValues[n % 5];
                    const bool autosave = n / 5 % 2 == 0;
                    nmtest::PlayerAt(g, p)[0x3d] = uint8_t(cd);
                    st.rest.players[size_t(p)].raw[0x3d] = uint8_t(cd);
                    e2ehuman::SetAutosave(autosave);
                    td.autosave = autosave;
                    ++g_countdownStats["countdown " + std::to_string(cd) + (autosave ? ", autosave" : ", no autosave")];
                    return v;
                };
            }
            // handlePlayerDead's arm keeps g_remoteOn for the rest of the moved seat's turn in the game, which the stand
            // does not model past doNewTurn (its human commands run with g_remoteOn off): the map ends with the first
            // turn's compare. The own arm's remoteCleanup clears g_remoteOn for good, so that game goes on.
            if (movedSeat && !movedSeatExit && result.empty() && start == 0) lr.result = h3::play::kStop;
            else if (result.empty() && start == 0 && !oorDone)
                h3::play::RunGame(st, dc, td, session, th, tt, days, false, hooks, lr);
            if (net) *At<int32_t>(nn::kRemoteOn) = 0;
            if (result.empty() && probeArmed >= 0) {
                // Kinds 4 / 5: ours refused in nextPlayer or the next player's doNewTurn; the image's nextPlayer guarded.
                const std::string name =
                    probeArmed == 4 ? "a town list -1 before nextPlayer" : "a town event -1 before nextPlayer";
                const std::string why = tt.failed ? tt.failed : "?";
                if (lr.result == kNotReproduced) {
                    const uint32_t fault = throwcatch::CallGuarded([&] { e2ehuman::ImageNextPlayer(g); });
                    if (fault == EXCEPTION_ACCESS_VIOLATION) {
                        ++crashProbes[name + ": the image faulted, ours refused (" + why + ")"];
                    } else {
                        result = "crash probe: " + name + ": ours refused (" + why + "), the image's fault " +
                                 std::to_string(fault);
                        ++firstDiff["crash probe: " + name];
                    }
                    lr.result = h3::play::kStop;
                } else {
                    ++crashProbes[name + ": not reached (" + std::to_string(lr.result) + ")"];
                }
            }
            if (result.empty() && lr.result == kNotReproduced && tt.failed)
                result = std::string("-") + lr.stopped + " not reproduced: " + tt.failed +
                         (std::string(tt.failed) == "perDay" && wc.failedStep ? std::string(" at ") + wc.failedStep : "") +
                         (g_aiGames.name ? "" : ", day " + std::to_string(game.date.day));
            timeEvents += tt.timeEvents;
            townEvents += tt.townEvents;
            messages += tt.messages;
        }
        if (result.empty() && lr.result == kNotReproduced)
            result = std::string("-") + lr.stopped + " not reproduced" + (lr.perDayStep ? std::string(" at ") + lr.perDayStep : "");
        // The AI games name the map and day of a refusal of ours (AI-10: a refusal is a failure unless it is a quirk).
        if (g_aiGames.name && result.find("not reproduced") != std::string::npos)
            std::printf("  refusal: %s, day %d player %d: %s\n", run.name.c_str(), int(lr.days), int(lr.player),
                        result.c_str() + 1);
        if (resourceVariant >= 0 && result.empty() &&
            (game.date.day != resourceDate.day || game.date.week != resourceDate.week ||
             game.date.month != resourceDate.month))
            ++resourceDays[resourceVariant];
        // The local player's Replay at the end of a game that ran all its days (game::playRecordedEvents,
        // h3/adv/event_replay.h): a living player with a hero or a town (a human in the human mode) becomes the
        // current and local one on both sides, with a random walk speed and blackout; game::replayAvailable, then
        // the replay with the scripted input, then the whole game, the context and the globals compared.
        if (result.empty() && lr.result == 0) {
            std::vector<int32_t> cand;
            for (int32_t q = 0; q < 8; ++q)
                if (h3::play::TakesTurn(game, q) && (!humans || game.players[size_t(q)].human)) cand.push_back(q);
            if (cand.empty()) {
                ++replaySkipped;
            } else {
                const int32_t p = cand[r() % cand.size()];
                st.currentPlayer = p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = p;
                SetCurrent(g, p);
                session.visibilityBit = uint16_t(1u << p);
                session.adv.blackoutComputer = int32_t(r() % 3);
                PutAdv(session.adv, session.visibilityBit);
                const int32_t walk = int32_t(r() % 7);
                *At<int32_t>(kE2eWalkSpeed) = walk;
                g_replayInput.clear();
                // cov19 (its own stream): the replay's rarer states, the same on both sides.
                //  - no selected hero and town (+0x04 -1, +0x3f -1): playRecordedEvents falls back to the first hero
                //    or the first town (GOG 0x49d81e..0x49d868); with a hacked save's player whose first hero slot is
                //    -1 while the count is above 0 (0x49d82d), or with neither heroes nor towns (0x49d851: no
                //    context restored);
                //  - no records and a never-allocated vector (a save without records loaded into a fresh game):
                //    the null arms of playRecordedEvents (0x49d872, 0x49d8c0) and clearEventRecords (0x49d701);
                //  - a hacked save's type_record_shroud without cells (its cell vector never allocated) first: the
                //    null arms of its replay and undo (0x49be75, 0x49bf31).
                int replayVariant = -1;
                {
                    std::mt19937 cq(uint32_t(replays + replaySkipped) * 7907u + uint32_t(p) * 13u + 17u);
                    const int variant = int(cq() % 10);
                    replayVariant = variant;
                    uint8_t* ip = nmtest::PlayerAt(g, p);
                    PlayerState& ps = game.players[size_t(p)];
                    if (variant <= 2) {
                        ps.currentHero = -1, ps.currentTown = -1;
                        nmtest::Put32(ip + 4, uint32_t(-1));
                        ip[0x3f] = 0xff;
                        if (variant == 1 && ps.heroCount > 0) {
                            ps.heroes[0] = -1;
                            nmtest::Put32(ip + 8, uint32_t(-1));
                        } else if (variant == 2) {
                            ps.heroCount = 0;
                            ip[1] = 0;
                            game.playerTowns[size_t(p)].towns[0] = -1;
                            ip[0x40] = 0xff;
                        }
                        ++replayContexts[variant];
                    } else if (variant == 3) {
                        // The records' memory is left to the process (the image's vector forgets it).
                        game.shroudRecords.clear();
                        game.showHeroRecords.clear();
                        game.playRecords.clear();
                        std::memset(g + 0x4e7ac + 4, 0, 12);
                        ++replayContexts[3];
                    } else if (variant == 4) {
                        uint8_t* vec = g + 0x4e7ac;
                        const uint32_t first = h3mtest::U32At(vec + 4), last = h3mtest::U32At(vec + 8),
                                       end = h3mtest::U32At(vec + 0xc);
                        if (first && last + 4 <= end) {
                            constexpr ref::Addr kImageNew = {0x617492, 0x616532};  // cdecl operator new(size)
                            constexpr ref::Addr kShroudVftable = {0x63df7c, 0x63cf5c};  // type_record_shroud
                            uint8_t* rec = static_cast<uint8_t*>(ref::CallCdecl<void*>(kImageNew, 0x18u));
                            std::memset(rec, 0, 0x18);
                            nmtest::Put32(rec, uint32_t(kShroudVftable));
                            const uint8_t owner = uint8_t(cq() % 8);
                            rec[4] = owner;
                            std::memmove(reinterpret_cast<uint8_t*>(uintptr_t(first)) + 4,
                                         reinterpret_cast<uint8_t*>(uintptr_t(first)), last - first);
                            nmtest::Put32(reinterpret_cast<uint8_t*>(uintptr_t(first)), uint32_t(uintptr_t(rec)));
                            nmtest::Put32(vec + 8, last + 4);
                            h3::map::ShroudRecord sr;
                            sr.player = owner;
                            game.shroudRecords.insert(game.shroudRecords.begin(), sr);
                            ++replayContexts[4];
                        }
                    } else if (variant == 5 || variant == 6) {
                        // Coverage round 22: another player's show-boat record of a placed boat at its own place
                        // appended (a computer's createBoat or landing before the human's turn, which the sampled
                        // games do not record): replayed with draw, its vision test (type_record_show_boat::replay,
                        // GOG 0x49b09e, 0x49b0cc).
                        uint8_t* vec = g + 0x4e7ac;
                        const uint32_t first = h3mtest::U32At(vec + 4), last = h3mtest::U32At(vec + 8),
                                       end = h3mtest::U32At(vec + 0xc);
                        const std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
                        const uint32_t boatBase = h3mtest::U32At(g + 0x4e3b8 + 4);
                        int bi = -1;
                        for (size_t k = 0; k < boats.size() && bi < 0; ++k) {
                            const size_t j = (k + cq() % boats.size()) % boats.size();
                            if (boats[j].active && int16_t(boats[j].x) >= 0) bi = int(j);
                        }
                        if (first && last + 4 <= end && boatBase && bi >= 0) {
                            constexpr ref::Addr kImageNew = {0x617492, 0x616532};  // cdecl operator new(size)
                            constexpr ref::Addr kShowBoatVftable = {0x63df04, 0};  // type_record_show_boat
                            const h3::map::Boat& bt = boats[size_t(bi)];
                            uint8_t* rec = static_cast<uint8_t*>(ref::CallCdecl<void*>(kImageNew, 0x20u));
                            std::memset(rec, 0, 0x20);
                            nmtest::Put32(rec, uint32_t(kShowBoatVftable));
                            const uint8_t acting = uint8_t((p + 1 + int(cq() % 7)) % 8);
                            rec[4] = acting;
                            nmtest::Put32(rec + 8, boatBase + 0x28u * uint32_t(bi));
                            const uint32_t at = h3::adv::MakePoint(bt.x, bt.y, bt.z);
                            rec[0xc] = bt.unknown24;
                            rec[0xd] = bt.unknown24;
                            nmtest::Put32(rec + 0x10, uint32_t(bt.hero));
                            nmtest::Put32(rec + 0x14, uint32_t(bt.hero));
                            nmtest::Put32(rec + 0x18, at);
                            nmtest::Put32(rec + 0x1c, at);
                            nmtest::Put32(reinterpret_cast<uint8_t*>(uintptr_t(last)), uint32_t(uintptr_t(rec)));
                            nmtest::Put32(vec + 8, last + 4);
                            PlayRecord br;
                            br.kind = PlayRecord::kShowBoat;
                            br.player = acting;
                            br.boat.boat = bi;
                            br.boat.occupied = bt.unknown24;
                            br.boat.previousOccupied = bt.unknown24;
                            br.boat.occupyingHero = bt.hero;
                            br.boat.previousHero = bt.hero;
                            br.boat.location = at;
                            br.boat.previousLocation = at;
                            game.playRecords.push_back(br);
                            ++replayContexts[5];
                        }
                    } else if (variant == 7) {
                        // uitest14: another player's show-hero record of a hero on the map at its own place
                        // appended, recorded while the hero was in a boat (+0x19 set; the replay's flag, +0x18, the
                        // hero's own): the undo before the replay sets the boat flag (type_record_show_hero::undo,
                        // GOG 0x49b9e4), the replay puts the hero's own back.
                        uint8_t* vec = g + 0x4e7ac;
                        const uint32_t first = h3mtest::U32At(vec + 4), last = h3mtest::U32At(vec + 8),
                                       end = h3mtest::U32At(vec + 0xc);
                        int hi = -1;
                        for (size_t k = 0; k < game.heroes.size() && hi < 0; ++k) {
                            const size_t j = (k + cq() % game.heroes.size()) % game.heroes.size();
                            const HeroState& hh = game.heroes[j];
                            if (hh.owner >= 0 && hh.x >= 0 && hh.z >= 0) hi = int(j);
                        }
                        if (first && last + 4 <= end && hi >= 0) {
                            constexpr ref::Addr kImageNew = {0x617492, 0x616532};  // cdecl operator new(size)
                            constexpr ref::Addr kShowHeroVftable = {0x63df4c, 0x63cf2c};  // type_record_show_hero
                            const HeroState& hh = game.heroes[size_t(hi)];
                            uint8_t* rec = static_cast<uint8_t*>(ref::CallCdecl<void*>(kImageNew, 0x1cu));
                            std::memset(rec, 0, 0x1c);
                            nmtest::Put32(rec, uint32_t(kShowHeroVftable));
                            const uint8_t acting = uint8_t((p + 1 + int(cq() % 7)) % 8);
                            const uint32_t at = h3::adv::MakePoint(hh.x, hh.y, hh.z);
                            const uint8_t inBoatNow = (hh.flags & 0x40000u) ? 1 : 0;
                            rec[4] = acting;
                            nmtest::Put32(rec + 8, uint32_t(uintptr_t(nmtest::HeroAt(g, hi))));
                            rec[0xc] = uint8_t(hh.owner);
                            rec[0xd] = uint8_t(hh.owner);
                            nmtest::Put32(rec + 0x10, at);
                            nmtest::Put32(rec + 0x14, at);
                            rec[0x18] = inBoatNow;
                            rec[0x19] = 1;
                            nmtest::Put32(reinterpret_cast<uint8_t*>(uintptr_t(last)), uint32_t(uintptr_t(rec)));
                            nmtest::Put32(vec + 8, last + 4);
                            PlayRecord sr;
                            sr.kind = PlayRecord::kShowHero;
                            sr.player = acting;
                            sr.show.currentPlayer = acting;
                            sr.show.hero = hi;
                            sr.show.player = uint8_t(hh.owner);
                            sr.show.oldOwner = hh.owner;
                            sr.show.position = at;
                            sr.show.oldPosition = at;
                            sr.show.unk18 = inBoatNow;
                            sr.show.inBoat = 1;
                            game.playRecords.push_back(sr);
                            ++replayContexts[7];
                        }
                    }
                }
                // One game in two ends with a player-death record of a hacked save (the dead player now and then
                // outside 0..7, the acting player now and then the local one: not drawn).
                bool deathAppended = false;
                if (r() % 2 == 0) {
                    static const int8_t kDead[] = {0, 1, 2, 3, 4, 5, 6, 7, -1, 8, 127, -128};
                    const int8_t dead = kDead[r() % 12];
                    const uint8_t acting = uint8_t(r() % 4 == 0 ? p : r() % 8);
                    if (AppendImageDeathRecord(g, acting, dead)) {
                        PlayRecord dr;
                        dr.kind = PlayRecord::kPlayerDeath;
                        dr.player = acting;
                        dr.target = dead;
                        game.playRecords.push_back(dr);
                        ++deathRecords;
                        deathAppended = true;
                        if (std::getenv("H3_DEATH_TRACE")) {
                            const int q = dead >= 0 && dead < 8 ? dead : 0;
                            const uint8_t* ip = nmtest::PlayerAt(g, q);
                            std::fprintf(stderr, "[death] dead %d: ours owner %d human %d name '%s' | image id %d human %d name '%s'%s",
                                         int(dead), int(game.players[size_t(q)].owner), int(game.players[size_t(q)].human),
                                         game.players[size_t(q)].name.data(), int(int8_t(ip[0])), int(ip[0xe2]),
                                         reinterpret_cast<const char*>(ip + 0xcc), "\n");
                        }
                    }
                }
                const size_t imageDialogsBefore = g_image.dialogs.size();
                std::vector<EndGameDialog> ourDeaths;
                const size_t count = h3::adv::RecordCount(game);
#ifdef H3_HD_STAND
                // H3_HD_REPLAY_BIAS (the HD stand only; no draws from the case stream): about one record in five
                // gets a player byte outside 0..7 on both sides (a hacked save's record), for HD.SoD's replay and
                // HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose.
                if (::hdbias::ReplayBias()) {
                    uint8_t* const* recs = reinterpret_cast<uint8_t* const*>(uintptr_t(h3mtest::U32At(g + 0x4e7ac + 4)));
                    const size_t imageCount = (h3mtest::U32At(g + 0x4e7ac + 8) - h3mtest::U32At(g + 0x4e7ac + 4)) / 4;
                    static const uint8_t kOutside[] = {8, 9, 0x7f, 0x80, 0xff};
                    uint32_t lcg = uint32_t(count) * 2654435761u + uint32_t(p);
                    for (size_t k = 0; recs && k < count && k < imageCount; ++k) {
                        lcg = lcg * 1103515245u + 12345u;
                        if ((lcg >> 16) % 5 != 0) continue;
                        const uint8_t v = kOutside[(lcg >> 8) % 5];
                        recs[k][4] = v;
                        SetRecordPlayerByte(game, k, v);
                        ++replayContexts[8];
                    }
                }
#endif
                static const int32_t kInputs[] = {1, 8, 0x20, 0x200, 2, 4, 0x10};
                for (size_t k = 0; k < count; ++k) g_replayInput.push_back(r() % 9 == 0 ? kInputs[r() % 7] : 0);
                // Three in four of the replays with a death record are not interrupted: the last record is drawn.
                if (deathAppended && r() % 4 != 0)
                    for (int32_t& in : g_replayInput)
                        if (in == 1 || in == 8 || in == 0x20 || in == 0x200) in = 2;
                g_replayImagePolls = 0;
                g_replayImageProcessed = 0;
                h3::play::AiTurn turn(st, data, session, th, p);
                // getLocalPlayerGamePos as the image has it: HD.SoD's replay draws by it (the original's by
                // g_netLocalGamePos).
                turn.SetLocalGamePos(*At<int32_t>(ref::Addr{0x698a40, 0}),   // g_mpNetProtocol
                                     *At<int32_t>(ref::Addr{0x6995a4, 0}));  // g_localGamePos
                const bool imageAvailable = ref::CallThis<uint8_t>(kE2eReplayAvailable, static_cast<void*>(g)) != 0;
                if (imageAvailable != h3::adv::ReplayAvailable(game, p)) {
                    result = "replay: replayAvailable";
                } else {
                    bool imageRan = false;
                    {
#ifdef H3_HD_STAND
                        // HD.SoD's replay (HiHook at the entry) calls getEvent and process1WindowsMessage from its
                        // replay loop (HD_SOD.dll RVA 0x3bb50) as `mov r32, callee; call r32`: those two calls
                        // redirected while it runs (the original body's are patched above).
                        std::vector<std::shared_ptr<void>> hdReplay;
                        if (h3::mod::SodReplay()) {
                            constexpr uint32_t kHdReplayLoop = 0x3bb50, kHdReplayLoopSize = 0x1b0;
                            hdReplay = e2ehuman::RedirectHdCalls(kHdReplayLoop, kHdReplayLoopSize, uint32_t(kE2eGetEvent),
                                                                 reinterpret_cast<const void*>(&E2eReplayGetEvent));
                            for (auto& t : e2ehuman::RedirectHdCalls(kHdReplayLoop, kHdReplayLoopSize,
                                                                     uint32_t(kE2eProcessMessage),
                                                                     reinterpret_cast<const void*>(&E2eReplayProcess)))
                                hdReplay.push_back(t);
                            if (hdReplay.size() != 2) {
                                std::printf("  HD.SoD's replay loop: %d of its 2 calls found%c", int(hdReplay.size()), 10);
                                std::abort();
                            }
                        }
#endif
                        imageRan = Guarded([&] { ref::CallThis<void>(kE2ePlayRecorded, static_cast<void*>(g)); });
                    }
                    h3::adv::ReplayWorld rw;
                    rw.walkSpeed = walk;
                    size_t polls = 0;
                    int processed = 0;
                    rw.getEvent = [&polls] { return ReplayInput(polls++); };
                    rw.eventKey = [&polls] { return polls ? ReplayKey(polls - 1) : 0; };
                    rw.processMessage = [&processed] { ++processed; };
                    rw.playerDefeated = [&ourDeaths](int32_t player, const std::string& text) {
                        EndGameDialog d;
                        d.text = text;
                        d.args = {1, -1, -1, 10, player, -1, -1, -1, 5000, -1, 0};
                        ourDeaths.push_back(d);
                    };
                    const int ours = turn.PlayRecordedEvents(rw);
                    if (replayVariant == 3 && ours == 0 && imageRan) {
                        // The next turn's game::clearEventRecords(player) over the never-allocated vector.
                        ref::CallThis<void>(ref::Addr{0x49d330, 0}, static_cast<void*>(g), int32_t(p));
                        h3::play::ClearEventRecords(game, p);
                    }
                    if (ours != 0) {
                        result = std::string("-replay not reproduced: ") + (rw.failed ? rw.failed : "?");
                    } else if (!imageRan) {
                        result = "replay: the image's playRecordedEvents faulted";
                    } else {
                        ++replays;
                        replayRecords += int(count);
                        replayKinds[100] += int(game.shroudRecords.size());
                        replayKinds[101] += int(game.showHeroRecords.size());
                        for (const PlayRecord& pr : game.playRecords) ++replayKinds[int(pr.kind)];
                        for (size_t k = 0; k < count; ++k)
                            if (int8_t(h3::adv::RecordPlayer(game, k)) != p) ++replayDrawn;
                        for (size_t k = 0; k < count; ++k)
                            if (g_replayInput[k] == 1 || g_replayInput[k] == 8 || g_replayInput[k] == 0x20 ||
                                g_replayInput[k] == 0x200) {
                                ++replayInterrupted;
                                break;
                            }
                        std::string d;
                        if (polls != g_replayImagePolls || processed != g_replayImageProcessed) d = "the input polls";
                        if (d.empty()) {  // the player-death records' dialogs
                            const std::vector<EndGameDialog> theirs(g_image.dialogs.begin() + ptrdiff_t(std::min(
                                                                        imageDialogsBefore, g_image.dialogs.size())),
                                                                    g_image.dialogs.end());
                            d = CompareDialogs(theirs, ourDeaths);
                            if (!d.empty() && std::getenv("H3_DEATH_TRACE")) {
                                for (int q = 0; q < 8; ++q)
                                    std::fprintf(stderr, "[death] differs; player %d: ours human %d name '%s' | image human %d name '%s'%s",
                                                 q, int(game.players[size_t(q)].human), game.players[size_t(q)].name.data(),
                                                 int(nmtest::PlayerAt(g, q)[0xe2]),
                                                 reinterpret_cast<const char*>(nmtest::PlayerAt(g, q) + 0xcc), "\n");
                            }
                            deathDialogs += int(ourDeaths.size());
                        }
                        if (d.empty() && *At<int32_t>(kE2eWalkSpeed) != rw.walkSpeed) d = "the walk speed";
                        if (d.empty() && *At<int32_t>(kBlackout) != session.adv.blackoutComputer) d = "the blackout";
                        if (d.empty() && *At<uint8_t>(kMessageBypass) != session.adv.messageBypass) d = "the message bypass";
                        if (d.empty() && *At<int32_t>(nmtest::nm::kCurrentPlayer) != turn.player()) d = "g_netLocalGamePos";
                        if (d.empty() && *At<uint32_t>(nmtest::nm::kActivePlayer) !=
                                             uint32_t(uintptr_t(nmtest::PlayerAt(g, st.currentPlayer))))
                            d = "g_currentPlayer";
                        if (d.empty()) d = CompareAdv(session.adv);
                        if (d.empty()) d = run.Compare(false);
                        if (d.empty()) {
                            h3::save::SaveGameState img;
                            savetest::ReadImageGame(g, img);
                            e2etest::AdoptHeroBits(img, st);
                            // boat::obscureCell packs the position from its own stack slot (the bits outside x, y, z).
                            st.rest.extras.boatPositionBits = img.extras.boatPositionBits;
                            const e2etest::SaveDiff sd = e2etest::CompareSaves(g, st);
                            if (!sd.bytes.empty()) d = "saved: " + (sd.field.empty() ? std::string("?") : sd.field);
                        }
                        if (!d.empty()) {
                            result = "replay (player " + std::to_string(p) + ", " + std::to_string(count) +
                                     " records): " + d;
                            ++firstDiff["replay: " + d.substr(0, d.find(':'))];
                        }
                    }
                }
            }
        }
        ref::CallThis<void>(kSearchClose, static_cast<void*>(imageSearch.data()));
        *At<uint32_t>(kSearchGlobal) = savedSearch.v;
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    g_imageVisit = nullptr;
    g_imageWandering = false;
    std::printf("  %d maps after newMap; %d AI turns, %d days saved alike (%d each), %d games alike every day; %d visits "
                "of ported types, %d battles, %d visits to the model\n",
                maps0, turns, daysAlike, days, gamesAllDays, ported, battles, modelVisits);
    if (humans)
        std::printf("  %d human turns (%d moves, %d visits), %d hand-overs (nextPlayer) alike, %d games over; %d timed "
                    "events, %d town events, %d new turn messages\n",
                    humanTurns, humanMoves, humanVisits, handOvers, gamesOver, timeEvents, townEvents, messages);
    if (battleStand) {
        const humanbattle::Counts& c = battleStand->counts;
        std::printf("  battles of a human side fought by quick combat on both sides: %d (image %d; %d steps): the attacker won "
                    "%d, lost %d, nobody %d; %d in towns, %d against heroes, %d with a human defender; %d retreats, %d "
                    "surrenders, %d raised creatures\n",
                    c.fought, c.imageFought, c.steps, c.won, c.lost, c.drawn, c.sieges, c.heroes, c.defended, c.retreats,
                    c.surrenders, c.raised);
        if (!spells) NEED_AT_LEAST("human_battles", c.fought, 1);  // the spells' games are too short for one
    }
    if (humans)
        std::printf("  %d towns of town events unnamed, %d building rewards made\n", g_unnamedTowns, g_buildingEvents);
    if (net)
        std::printf("  network: %d games, %d humans of another machine, %d time limits (%d hand-overs after one expired); %d CTurnUpdateMsg, %d game "
                    "transfers (%d retried after a drop, %d not sent), %d victory messages\n",
                    netGames, remoteHumans, nn::g_timeLimits, nn::g_timeLimitsHit, nn::g_turnUpdates, nn::g_transfers, nn::g_retries,
                    nn::g_failedSends, nn::g_victoryMessages);
    if (net) {
        std::printf("  OORR-Q7-6a: %d first turns with the seat moved by handleRemoteDeadPlayerExit compared (%d by its own "
                    "arm with remoteCleanup, the others by handlePlayerDead; %d refused)\n",
                    nn::g_movedSeats, nn::g_movedSeatExits, nn::g_movedSeatsRefused);
        NEED_AT_LEAST("net_moved_seats", nn::g_movedSeats, 1);  // over the parts together
    }
    if (humans) {
        std::string line = "  human commands alike:";
        for (const auto& e : humanCommands) line += " " + e.first + " " + std::to_string(e.second) + ";";
        std::printf("%s %d walks interrupted, %d holes dug, %d digs at the grail, %d with a full backpack, %d games with the hot-seat window\n",
                    line.c_str(), humanInterrupts, humanDigs, grailDigs, fullBackpackDigs, hotSeatGames);
        std::printf("  %d digs as the computer's call (processSearch(x, y, z)), %d with a backpack count past 64%c",
                    computerDigs, hackedCountDigs, 10);
        std::printf("  %d Summon Boat casts with the view's corner on the boat put there%c", summonCorners, 10);
        std::printf("  L2B-B05: %d hero views with g_remoteOn (%d left the handler's popup) of %d%c",
                    netHeroViews[0] + netHeroViews[1], netHeroViews[1], heroViews, 10);
        std::printf("  L2B-B02: %d checkDimNextHeroBut calls alike at the hand-overs (%d with the button enabled)%c",
                    handOverDims[0] + handOverDims[1], handOverDims[1], 10);
        std::printf("  %d Summon Boat casts without a boat put there (%d Summon Boat casts with no boat to bring)%c", noBoatSummons,
                    noBoatAtAll, 10);
        std::printf("  cov22: %d victories set before a human's walk or Town Portal%c", c22Victories, 10);
        std::printf("  cov27: %d doEvent runs on a map event with the current hero -1%c", c27NoHeroEvents, 10);
        std::printf("  cov29: %d walks whose player stopped being the local human at the last step%c", c29Handed, 10);
        std::printf("  %d Scuttle Boat casts with the view's corner on the boat%c", scuttleCorners, 10);
        std::printf("  SP-21: %d spellbooks built on a magic ground%c", bookOnMagicGround, 10);
        line = "  human spells cast (by spell):";
        for (const auto& e : humanSpells) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("%s; %d teleports, %d boats scuttled\n", line.c_str(), humanTeleports, humanScuttled);
        if (spells) {
            line = "  spells mode: hero states drawn:";
            for (const auto& e : spellStates) line += " " + e.first + " " + std::to_string(e.second) + ";";
            line += " " + std::to_string(spellBoats) + " boats put next to the heroes";
            std::printf("%s\n", line.c_str());
            for (const char* a : {"school level 4", "school level 5", "school level 127", "school level -1"})
                NEED_REACHED(std::string("SP-07 state not drawn: ") + a, spellStates.count(a) != 0);
            // SP-07: the grid (5120 cases: a game takes every 104th of a shuffle, every 8th under H3_FULL).
            std::printf("  spell grid: %d cases cast and compared%c", gridCases, 10);
            NEED_AT_LEAST("spell_grid_cases", gridCases, test::Full() ? 5120 : 450);
            for (const char* a : {"grid: school level 127", "grid: school level -128", "grid: place 1", "grid: place 4",
                                  "grid: situation 3", "grid: spell 9", "grid: spell 1", "town portal: movement cost read",
                                  "town portal: a frame word armed"})
                NEED_REACHED(std::string("SP-07 grid state not reached: ") + a, spellStates.count(a) != 0);
        }
        line = "  human hero screens: " + std::to_string(humanHeroScreens) + " (" + std::to_string(humanDismissals) +
               " heroes dismissed); clicks:";
        for (const auto& e : heroActions) line += " " + e.first + " " + std::to_string(e.second) + ";";
        std::printf("%s\n", line.c_str());
        line = "  human town screens: " + std::to_string(humanTownScreens) + "; actions:";
        for (const auto& e : townActions) line += " " + e.first + " " + std::to_string(e.second) + ";";
        std::printf("%s\n", line.c_str());
    }
    for (const auto& e : crashProbes) std::printf("  crash probe: %s: %d\n", e.first.c_str(), e.second);
    if (oorMode) {
        int tried = 0;
        for (int v = 0; v < 256; ++v) tried += oorValues[size_t(v)] != 0;
        std::printf("  overlaid players: %d of the values 0..255 tried (%d probes)\n", tried, oorNext);
        for (const auto& e : oorStats) std::printf("  overlaid player: %s: %d\n", e.first.c_str(), e.second);
        NEED_AT_LEAST("overlaid_values_tried", tried, 1);
        NEED_AT_LEAST("tavern_hero_200_refused", oorStats["GF-GAME-12: a tavern hero id 200 refused"], 1);
        // L1-04: nextPlayer's overlaid arm autosaving a local human's turn with the hero mobile.
        NEED_AT_LEAST("overlaid_autosave_mobile",
                      oorStats["nextPlayer alike, a local human's autosave with the hero mobile (8..255)"], 1);
    }
    std::printf("  the computers' own digs: %d; turns endless in the image too: %d; boat records' pointers into freed memory "
                "put right: %d\n", g_realDigs, g_e2eEndlessTurns, nmtest::g_movedBoatPointers - movedBoats);
    std::printf("  L1-05: %d step updateRadar calls in the computers' turns, alike\n", aiStepRadars);
    if (!humans) CHECK(aiStepRadars > 0);
    std::printf("  replays at the end of the games: %d alike (%d records, %d drawn, %d interrupted), %d without a player\n",
                replays, replayRecords, replayDrawn, replayInterrupted, replaySkipped);
    std::printf("  %d player-death records appended before the replays, %d of their dialogs shown alike%s", deathRecords,
                deathDialogs, "\n");
    {
        std::string rc = "  replays' rarer states (0 no selection, 1 first hero slot -1, 2 no heroes or towns, 3 no records, "
                         "4 an empty shroud record):";
        for (const auto& e : replayContexts) rc += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("%s\n", rc.c_str());
    }
    {
        std::string kinds = "  replayed records by kind (0 shroud, 1 hide hero, 2 claim town, 3 show hero, 4 show boat, 5 move, "
                            "6 teleport, 7 hide boat, 8 claim mine, 9 erase; 100/101 newMap's shroud/show hero):";
        for (const auto& e : replayKinds) kinds += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("%s\n", kinds.c_str());
    }
    std::string line = "  model visits by type:";
    for (const auto& e : modelTypes) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    std::printf("%s\n", line.c_str());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    for (const auto& e : firstDiff) std::printf("  first difference: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  %d special rumours sorted the image's uninitialized frame\n", rumourFrames);
    if (!humans) {
        std::printf("  GF-GAME-13: accumulate-resources games (not for computers / for computers / day 0xffff): %d %d %d, "
                    "a day passed alike: %d %d %d\n", resourceMaps[0], resourceMaps[1], resourceMaps[2], resourceDays[0],
                    resourceDays[1], resourceDays[2]);
        if (!g_aiGames.plainGoals)
            NEED_AT_LEAST("accumulate_resources_days", resourceDays[0] + resourceDays[1] + resourceDays[2], 1);
    }
    NEED_AT_LEAST("turns", turns, probeMode || oorMode ? 0 : 1);
    CHECK_EQ(bad, 0);
}

TEST(Diff_E2E_AiDays) { E2eGames(false); }

// The whole computer games of re/tasks/ai.md (AI-10, AI-13, AI-19) on E2eGames(false): every turn's whole state, the
// RNG trace of every draw (rng_trace.h) and the per-action trace (E2eStep) compared, the saves after every day.
namespace aigames {
struct Mode {
    explicit Mode(const AiGamesMode& m) { g_aiGames = m, g_aiGamesWon = g_aiGamesDays = g_aiGamesSteps = 0; }
    ~Mode() {
        g_aiGames = AiGamesMode{};
        MapSampleMemory().clear();
    }
};
// The generated maps are played by the reference exe and on the HD stand (h3_hdstand).
bool GeneratedMaps() {
#ifdef H3_HD_STAND
    return true;
#else
    return ref::CurrentBuild() == ref::Build::Gog;
#endif
}
// One generated map per request into MapSampleMemory (only this part's: the others stay empty, ForEachMap skips them);
// a request whose generation fails is retried with another seed (up to 3 times). The count of maps made.
struct Request {
    std::string name;
    h3::rmg::GeneratorRequest request;
    int32_t seed = 1;
    std::optional<std::array<int32_t, 8>> chosen;
};
int MakeMaps(const std::vector<Request>& requests) {
    std::vector<MemoryMap>& maps = MapSampleMemory();
    maps.assign(requests.size(), MemoryMap{});
    int made = 0;
    for (size_t i = 0; i < requests.size(); ++i) {
        const test::PartSpec& part = test::Part();
        if (part.count > 1 && int(i % size_t(part.count)) != part.index) continue;
        maps[i].name = requests[i].name;
        maps[i].chosen = requests[i].chosen;
        std::string error;
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (rmgtest::GenerateMapBytes(requests[i].request, requests[i].seed + attempt * 100003, maps[i].bytes, error)) break;
            maps[i].bytes.clear();
        }
        if (maps[i].bytes.empty()) std::printf("  %s: not generated (%s)\n", requests[i].name.c_str(), error.c_str());
        else ++made;
    }
    return made;
}
// A request of `computers` computer players with player 0 (red) fixed as the lobby's human seat (all of them play as
// computers after newMap): a size of 36 / 72 / 108 / 144, one or two levels, the water content.
h3::rmg::GeneratorRequest Computers(int computers, int size, int levels, int water) {
    h3::rmg::GeneratorRequest r;
    r.width = r.height = size;
    r.levels = levels;
    r.waterContent = water;
    r.humanPlayers = 1;
    r.humanSeats[0] = true;
    r.humanTeams = 0;
    r.computerPlayers = computers - 1;
    r.computerTeams = 0;
    return r;
}
void Report(const char* what) {
    std::printf("  %s: %d game days alike, %d computer steps traced alike, %d games decided\n", what, g_aiGamesDays,
                g_aiGamesSteps, g_aiGamesWon);
}
}  // namespace aigames

// AI-10: the computers' games on the sampled test maps, per action: a quarter of the sample not played by
// Diff_E2E_AiDays (offset 2 of 4; offset 1 and 3: H3_AI_GAMES_OFFSET), 7 days (H3_FULL: every map, 28 days);
// difficulty = map index % 5 (newmap_stand).
TEST(Diff_E2E_AiGames) {
    AiGamesMode m;
    m.name = "AiGames";
    m.days = test::Full() ? 28 : 7;
    m.mapStride = 4;
    m.mapOffset = std::getenv("H3_AI_GAMES_OFFSET") ? std::atoi(std::getenv("H3_AI_GAMES_OFFSET")) : 2;
    aigames::Mode mode(m);
    E2eGames(false);
    aigames::Report("AI-10 test maps");
    NEED_AT_LEAST("ai_games_steps", g_aiGamesSteps, 1);
}
// AI-20: the restart mode of Diff_E2E_AiGames on the same maps (re/notes/ai-20.md): 7 days with the game saved after
// days 2, 4 and 6, the process restarted on both sides (AiGamesMode::restartEvery) and the save loaded; every computer
// action (state, RNG trace, per-action trace) compared with the image's in the same mode, as in continuous play.
// H3_AI20_GLOBALS=1 also lists the image's writable words a restart's reset and load leave unlike the game's start.
TEST(Diff_E2E_AiRestart) {
    AiGamesMode m;
    m.name = "AiRestart";
    m.days = 7;
    m.mapStride = 4;
    m.mapOffset = std::getenv("H3_AI_GAMES_OFFSET") ? std::atoi(std::getenv("H3_AI_GAMES_OFFSET")) : 2;
    m.restartEvery = 2;
    g_aiGamesRestarts = 0;
    g_ai20Globals.clear();
    aigames::Mode mode(m);
    E2eGames(false);
    aigames::Report("AI-20 restarts");
    std::printf("  %d restarts (save, fresh process, load) passed alike\n", g_aiGamesRestarts);
    if (!g_ai20Globals.empty()) {
        std::printf("  the image's writable words unlike the game's start after a restart: %d\n", int(g_ai20Globals.size()));
        uint32_t runStart = 0, runEnd = 0;
        int runCount = 0;
        auto flush = [&] {
            if (runCount) std::printf("    %08x..%08x seen %d\n", runStart, runEnd + 3, runCount);
        };
        for (const auto& e : g_ai20Globals) {
            if (runCount && e.first == runEnd + 4) {
                runEnd = e.first;
                runCount = std::max(runCount, e.second);
                continue;
            }
            flush();
            runStart = runEnd = e.first;
            runCount = e.second;
        }
        flush();
    }
    NEED_AT_LEAST("ai_restarts", g_aiGamesRestarts, 12);
}
// AI-10: the same on generated maps of every size (S, M, L, XL), with and without the underground, the water contents
// in turn, 2..8 computer players: 4 maps (H3_FULL: 20), 7 days (H3_FULL: 28).
TEST(Diff_E2E_AiGamesRmg) {
    if (!aigames::GeneratedMaps()) SKIP("GOG only");
    std::vector<aigames::Request> requests;
    const int count = test::Full() ? 20 : 4;
    static const int kSizes[] = {36, 72, 108, 144};
    for (int k = 0; k < count; ++k) {
        aigames::Request q;
        q.request = aigames::Computers(2 + (k * 3) % 7, kSizes[k % 4], 1 + (k / 2) % 2, (k / 4) % 4);
        q.seed = 1000 + k;
        q.name = "rmg #" + std::to_string(k) + " (" + std::to_string(q.request.width) + ", levels " +
                 std::to_string(q.request.levels) + ", water " + std::to_string(q.request.waterContent) + ", players " +
                 std::to_string(q.request.computerPlayers + 1) + ")";
        requests.push_back(q);
    }
    AiGamesMode m;
    m.name = "AiGamesRmg";
    m.days = test::Full() ? 28 : 7;
    m.plainGoals = true;
    aigames::Mode mode(m);
    const int made = aigames::MakeMaps(requests);
    std::printf("  %d maps generated\n", made);
    E2eGames(false);
    aigames::Report("AI-10 generated maps");
    NEED_AT_LEAST("ai_games_rmg_days", g_aiGamesDays, 1);
}
// The computers' guess of the grail's place and what comes of it: every computer guesses from the first day, walks to its
// guess, digs and carries the grail home; whole games of the third quarter of the maps, 7 days (H3_E2E_DAYS). The
// screen's size changes the guess with HD's larger view: on the HD stand also with hires=1,hiresmap=1 at each size.
TEST(Diff_E2E_AiGrail) {
    AiGamesMode m;
    m.name = "AiGrail";
    m.days = 7;
    m.mapStride = 4;
    m.mapOffset = std::getenv("H3_AI_GAMES_OFFSET") ? std::atoi(std::getenv("H3_AI_GAMES_OFFSET")) : 1;
    m.plainGoals = true;
    m.grail = true;
    g_grailCounts = {};
    aigames::Mode mode(m);
    E2eGames(false);
    aigames::Report("the grail's place guessed");
    const GrailCounts& c = g_grailCounts;
    std::printf("  %d games on a screen of %d x %d: %d first guesses, %d unlike the 800x600 one (%d: no place at all); %d computer days with a "
                "place in mind; the grail dug up in %d games\n", c.games, h3::ui::Layout().w, h3::ui::Layout().h, c.guesses,
                c.otherAtSize, c.noneAtSize, c.guessDays, c.found);
    CHECK(c.games > 0);
    // On a large screen most computers have no place at all.
    if (h3::ui::Layout().Original()) {
        NEED_AT_LEAST("grail_guess_days", c.guessDays, 1);
        NEED_AT_LEAST("grails_found", c.found, 1);
    }
}
// AI-13: AI against AI, whole games on generated small and medium maps (seeds 1..20), 2..8
// computer players, until at most one player is left or day 112 (the sample: seeds 1 and 11, 56 days; H3_E2E_DAYS
// or H3_FULL: 112).
TEST(Diff_E2E_AiVsAi) {
    if (!aigames::GeneratedMaps()) SKIP("GOG only");
    std::vector<aigames::Request> requests;
    for (int seed = 1; seed <= 20; ++seed) {
        if (!test::Full() && seed % 10 != 1) continue;
        aigames::Request q;
        q.request = aigames::Computers(2 + seed % 7, seed % 2 ? 36 : 72, 1, h3::rmg::kWaterRandom);
        q.seed = seed;
        q.name = "AI vs AI seed " + std::to_string(seed) + " (" + std::to_string(q.request.computerPlayers + 1) +
                 " players, size " + std::to_string(q.request.width) + ")";
        requests.push_back(q);
    }
    AiGamesMode m;
    m.name = "AiVsAi";
    m.days = test::Full() || std::getenv("H3_E2E_DAYS") ? 112 : 56;
    m.untilWon = true;
    m.plainGoals = true;
    aigames::Mode mode(m);
    const int made = aigames::MakeMaps(requests);
    std::printf("  %d maps generated\n", made);
    E2eGames(false);
    aigames::Report("AI-13");
    NEED_AT_LEAST("ai_vs_ai_days", g_aiGamesDays, 1);
}
// AI-19 (G2): every town type x hero class as the computer: one small generated map per (town 0..8, class 0..17),
// player 0 with that town (the lobby's town choice) and a hero of that class (the lobby's chosen hero: ids 8 * class
// .. 8 * class + 7, the class's own heroes), player 1 random, 14 days. Sample: the 18 classes with the town class / 2.
TEST(Diff_E2E_AiClasses) {
    if (!aigames::GeneratedMaps()) SKIP("GOG only");
    std::vector<aigames::Request> requests;
    for (int town = 0; town < 9; ++town)
        for (int cls = 0; cls < 18; ++cls) {
            if (!test::Full() && town != cls / 2) continue;
            aigames::Request q;
            q.request = aigames::Computers(2, 36, 1, h3::rmg::kWaterRandom);
            q.request.townChoices[0] = town;
            q.seed = 500 + town * 18 + cls;
            std::array<int32_t, 8> chosen;
            chosen.fill(-1);
            chosen[0] = cls * 8 + (town + cls) % 8;
            q.chosen = chosen;
            q.name = "town " + std::to_string(town) + " class " + std::to_string(cls) + " (hero " + std::to_string(chosen[0]) + ")";
            requests.push_back(q);
        }
    AiGamesMode m;
    m.name = "AiClasses";
    m.days = 14;
    m.plainGoals = true;
    aigames::Mode mode(m);
    const int made = aigames::MakeMaps(requests);
    std::printf("  %d maps generated\n", made);
    E2eGames(false);
    aigames::Report("AI-19");
    NEED_AT_LEAST("ai_classes_days", g_aiGamesDays, 1);
}
TEST_PARTS(Diff_E2E_AiGames);
TEST_PARTS(Diff_E2E_AiGrail);
TEST_PARTS(Diff_E2E_AiRestart);
TEST_PARTS(Diff_E2E_AiGamesRmg);
TEST_PARTS(Diff_E2E_AiVsAi);
TEST_PARTS(Diff_E2E_AiClasses);
// Two eighths of the maps in the sampled run (the usual ones, then the fifth eighth): with the per-test seeds its
// usual 52 maps gave 859 AI visits and 42 battles against 1060 / 63 before them (the agreed floor: the case
// volume, never the seed; a fourth day gave 1020 / 49).
TEST(Diff_E2E_HumanDays) {
    MapSampleExtra() = 4;
    struct Off {
        ~Off() { MapSampleExtra() = 0; }
    } off;
    E2eGames(true);
}
TEST(Diff_E2E_HumanSpells) { E2eGames(true, true); }
TEST(Diff_E2E_NetDays) { E2eGames(true, false, false, true); }
// Split by map across the suite runner's workers (ForEachMap's test::InPart; the final checks are NEED_*).
TEST_PARTS(Diff_E2E_AiDays);
TEST_PARTS(Diff_E2E_HumanDays);
TEST_PARTS(Diff_E2E_HumanSpells);
TEST_PARTS(Diff_E2E_NetDays);
TEST_PARTS(Diff_E2E_HumanCheats);

TEST(Diff_E2E_HumanCheats) {
    g_cheatsMode = true;
    E2eGames(true);
    g_cheatsMode = false;
    std::printf("  %d ignorance codes with the Grail in an owned Tower town%c", g_towerGrails, 10);
    std::printf("  %d cheat lines with genrltxt.txt line 261 empty (oor-close-texts)%c", g_blankCheaterLines, 10);
    const int* mc = e2emenu::g_counts;
    std::printf("  menu commands: exit %d, victory or defeat %d, toggles %d, reveal %d, movement or resources %d, army %d, "
                "skill or artifact %d, spells %d%c", mc[0], mc[1], mc[2], mc[3], mc[4], mc[5], mc[6], mc[7], 10);
    std::printf("  menu commands on a battle's hero: %d%c", e2emenu::g_inBattle, 10);
    NEED_AT_LEAST("menu_reveal", mc[3], 1);
    NEED_AT_LEAST("menu_army", mc[5], 1);
    NEED_AT_LEAST("menu_skill_or_artifact", mc[6], 1);
    NEED_AT_LEAST("menu_spells", mc[7], 1);
    NEED_AT_LEAST("menu_in_battle", e2emenu::g_inBattle, 1);
    *At<uint8_t>(e2echeat::kBuildAll) = 0;
    e2echeat::g_buildAllGame = 0;
}
TEST(Diff_E2E_HumanCrashProbes) { E2eGames(true, false, true); }
TEST(Diff_E2E_DeathCountdownAutosave) {
    g_countdownMode = true;
    g_countdownStats.clear();
    E2eGames(true);
    g_countdownMode = false;
    e2ehuman::SetAutosave(false);
    for (const auto& [what, n] : g_countdownStats) std::printf("  %s: %d%c", what.c_str(), n, 10);
    // Every countdown with and without the autosave, and an autosave compared, over all the parts (NEED_*).
    for (const int cd : {7, 3, 1, 0, -1})
        for (const bool autosave : {true, false}) {
            const std::string what = "countdown " + std::to_string(cd) + (autosave ? ", autosave" : ", no autosave");
            NEED_REACHED(what, g_countdownStats.count(what) != 0);
        }
    NEED_AT_LEAST("autosaves_alike", g_countdownStats["autosaves alike"], 1);
}
TEST_PARTS(Diff_E2E_DeathCountdownAutosave);  // split by map like the other E2E games
// The overlaid player (oor-player block, re/notes/oor-player.md): see OorProbes.
TEST(Diff_E2E_OorPlayer) { E2eGames(true, false, false, false, true); }
