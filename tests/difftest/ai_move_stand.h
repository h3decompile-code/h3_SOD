#pragma once
// The test model of the adventure manager's side of the AI's moves (h3::adv::AdvMoveHost), shared by the move tests
// (diff_ai_move.cpp) and the turn test (Diff_AiDoAi in diff_ai_start_turn.cpp): the image's calls not ported yet are
// patched to thunks and ours go to OurHost, both making the same decisions from equal random streams and logging the
// calls, compared afterwards: an adjacent monster's fight (doEventWanderingMonster) now and then ends the hero's
// movement, an event's visit (handleMapEvent) only logs, dispatchEvent (doAIEvent's visit) now and then ends the
// movement, processSearch only logs. The ported calls run for real on both
// sides: the step (h3/adv/adv_step), the garrison and the boats (h3/adv/garrison), aiEnterTown
// (h3/adv/ai_town_visit), doAIEvent
// (h3/adv/adv_events), the hero context
// (h3/adv/hero_context), teleportTo and castSpell (h3/adv/adv_spells), with the image's screen calls patched at their
// entries; the advManager fields of the context are compared too.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/adv/ai_move.h"
#include "h3/av/game_sound.h"
#include "h3/adv/adv_events.h"
#include "h3/adv/adv_spells.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/hero_context.h"
#include "h3/map/newmap.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/ui/layout.h"

namespace aiturn {

constexpr ref::Addr kMarkDanger = {0x42de50, 0};  // fastcall aiMarkDangerZones(hero*, long* dangerZones)
constexpr ref::Addr kChoose = {0x42e0b0, 0};      // fastcall aiChooseDestination(hero*, maxDistance; HeroDestination*,
                                                  // long* bestRawValue, allowSpells, exploreMode) -> long

inline void AddMovePatches(Patches& p) {
    AddWindowPatches(p);
    p.Add(kMarkDanger, kCheckDoMain, 0, 0x25c, reinterpret_cast<const void*>(&NoMain));
    // aiChooseDestination calls animateBottomView at +0x251 and +0xa06.
    p.Add(kChoose, kAnimate, 0, 0x400, reinterpret_cast<const void*>(&NoAnimate));
    p.Add(kChoose, kAnimate, 0x400, 0xb6e, reinterpret_cast<const void*>(&NoAnimate));
}

constexpr ref::Addr kOuterMove = {0x5266d0, 0};    // fastcall moveHero(hero*, long* danger; isLastHero, bool* explore)
constexpr ref::Addr kDetermine = {0x526f70, 0};    // fastcall determineHeroToMove(player, u8* isLastHero) -> hero*
constexpr ref::Addr kAttemptMove = {0x42fee0, 0};  // fastcall aiAttemptMove(hero*, HeroDestination*; long*, bool)
constexpr ref::Addr kAttemptStep = {0x42fc50, 0};  // fastcall attemptStep(hero*, pathCell*; standEnd, firstStep)
constexpr ref::Addr kMoveSpell = {0x4309a0, 0};    // fastcall checkMoveSpell
constexpr ref::Addr kTeleport = {0x430ab0, 0};     // fastcall attemptTeleport
constexpr ref::Addr kBuildShip = {0x430f80, 0};    // fastcall aiBuildShip(hero*, x; y, z)
constexpr ref::Addr kEnterTown = {0x5258b0, 0};    // fastcall aiEnterTown(hero*, town*)
constexpr ref::Addr kDemobilize = {0x4175e0, 0};   // thiscall advManager::demobilizeCurrHero(waiting, draw)
constexpr ref::Addr kHeroContext = {0x417a80, 0};  // thiscall advManager::setHeroContext(id, inMove, waiting, draw)
constexpr ref::Addr kMobilize = {0x417540, 0};     // thiscall advManager::mobilizeCurrHero(inMove, waiting, draw)
constexpr ref::Addr kDig = {0x40ebf0, 0};          // thiscall advManager::processSearch(x, y, z)
constexpr ref::Addr kAiEvent = {0x4ac990, 0};      // thiscall advManager::doAIEvent(cell*, hero*, point)
constexpr ref::Addr kTeleportTo = {0x41dab0, 0};   // thiscall advManager::teleportTo(hero*, point, a, b, c, d)
constexpr ref::Addr kCastSpell = {0x41c610, 0};    // thiscall advManager::castSpell(spell)
constexpr ref::Addr kStopCursor = {0x47f0f0, 0};   // thiscall advManager::stopCursor(standEnd)
constexpr ref::Addr kAdvStep = {0x47ff00, 0};      // thiscall advManager::moveHero(dir, standEnd, point*, ...)
constexpr ref::Addr kRemoveGarrison = {0x5be790, 0};  // thiscall town::removeGarrisonHero()
constexpr ref::Addr kRestoreMouse = {0x50d7b0, 0};  // thiscall mouseManager::showPointer(int)
constexpr ref::Addr kMouseManager = {0x6992b0, 0};
constexpr ref::Addr kGameOver = {0x697308, 0};
constexpr ref::Addr kHourGlass = {0x6916d4, 0};
constexpr ref::Addr kMoveActive = {0x69cd20, 0};
constexpr ref::Addr kGoSolo = {0x691259, 0};

enum : int32_t {
    kLogDig = 5, kLogEvent, kLogMonster, kLogMapEvent,
    kLogDimNextHero  // L2B-B02: advManager::checkDimNextHeroBut (a call or its inline copy in processSearch)
};
using LogEntry = std::array<int32_t, 8>;

// One side's model state.
struct HostSide {
    std::mt19937 rng;
    std::vector<LogEntry> log;
    int steps = 0, events = 0, teleports = 0, casts = 0;
};


// The image's side: the game and the model state of the thunks.
inline uint8_t* g_moveImage = nullptr;
inline HostSide g_imageSide;

inline uint8_t* ImageCells() { return const_cast<uint8_t*>(h3mtest::Ptr(g_moveImage + 0x1fc40)); }
inline int32_t ImageMapSize() { return h3mtest::I32At(g_moveImage + 0x1fc44); }
inline int32_t ImageHeroIndex(const void* he) {
    return he ? int32_t((static_cast<const uint8_t*>(he) - nmtest::HeroAt(g_moveImage, 0)) / h3::game::kHeroStateSize)
              : -1;
}
inline int32_t ImageCellIndex(const void* c) {
    return c ? int32_t((static_cast<const uint8_t*>(c) - ImageCells()) / 0x26) : -1;
}
inline uint8_t* ImageCurrentPlayer() { return reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(nmtest::nm::kActivePlayer))); }

// The hero to (x, y, z) in the image: restoreCell, the position, obscureCell.
inline void ImagePlace(int32_t id, int32_t x, int32_t y, int32_t z) {
    uint8_t* he = nmtest::HeroAt(g_moveImage, id);
    ref::CallThis<void>(kRestore, static_cast<void*>(he));
    const int16_t p[3] = {int16_t(x), int16_t(y), int16_t(z)};
    std::memcpy(he, p, 6);
    ref::CallThis<void>(kObscure, static_cast<void*>(he), 0x22, id);
}

// The whole games run the computers' dig on both sides; a dig only logged leaves the hero on its guess with its full
// movement, and its turn never ends.
inline bool g_realDig = false;
inline int g_realDigs = 0;
inline int32_t __fastcall ImgDig(void* self, void*, int32_t x, int32_t y, int32_t z) {
    if (g_realDig) return ++g_realDigs, ref::CallThis<int32_t>(kDig, self, x, y, z);
    g_imageSide.log.push_back({kLogDig, x, y, z, 0, 0});
    return 0;
}
constexpr ref::Addr kDispatchEvent = {0x4a8160, 0};  // thiscall advManager::dispatchEvent(hero*, cell*, point, 0)
// A test's own visit (Diff_AiMoveVisits: the image's real dispatchEvent for the ported object types): true when it
// took the visit, else the model's.
inline bool (*g_imageVisit)(void* adv, void* he, void* cell, uint32_t point) = nullptr;
inline void __fastcall ImgDispatch(void* adv, void*, void* he, void* cell, uint32_t point, int) {
    HostSide& s = g_imageSide;
    s.log.push_back({kLogEvent, ImageCellIndex(cell), ImageHeroIndex(he), int32_t(point & h3::adv::kPointMask), 0, 0});
    ++s.events;
    if (g_imageVisit && g_imageVisit(adv, he, cell, point)) return;
    if (s.rng() % 3 == 0) nmtest::Put32(static_cast<uint8_t*>(he) + 0x4d, 0);
}
constexpr ref::Addr kWandering = {0x4a7630, 0};   // thiscall advManager::doEventWanderingMonster(cell*, hero*, point, bool)
constexpr ref::Addr kMapEvent = {0x4a0b40, 0};    // thiscall advManager::handleMapEvent(hero*, cell*, point, bool)
constexpr ref::Addr kCheckAdjacent = {0x481220, 0};  // thiscall advManager::checkAdjacentMon(int*)
// A test's own monster fight: the image's real doEventWanderingMonster (false: the model).
inline bool g_imageWandering = false;
// The monster's fight and the event's visit (models): logged; a fight now and then ends the hero's movement.
// Coverage round 22: the adjacent monster's model loses the hero's player its current hero (+0x04 -1, as a lost
// battle's heroLoses leaves it) on both sides while set: moveHero's arm for a human hero lost on its way.
inline bool g_c22KillCurrent = false;
inline void __fastcall ImgWandering(void* adv, void*, void* cell, void* he, uint32_t point, int32_t interactive) {
    HostSide& s = g_imageSide;
    s.log.push_back({kLogMonster, ImageCellIndex(cell), ImageHeroIndex(he), int32_t(point & h3::adv::kPointMask),
                     interactive & 0xff, 0});
    if (g_c22KillCurrent && g_moveImage) {
        const int8_t owner = int8_t(static_cast<uint8_t*>(he)[0x22]);
        if (owner >= 0 && owner < 8) nmtest::Put32(nmtest::PlayerAt(g_moveImage, owner) + 4, uint32_t(-1));
        static_cast<uint8_t*>(adv)[0x20c] = 0;  // the lost hero demobilized first (m_curHeroMobile)
    }
    if (g_imageWandering) {
        ref::CallThis<void>(kWandering, adv, cell, he, point, uint32_t(interactive & 0xff));
        return;
    }
    if (s.rng() % 2 == 0) nmtest::Put32(static_cast<uint8_t*>(he) + 0x4d, 0);
}
inline void __fastcall ImgMapEvent(void*, void*, void* he, void* cell, uint32_t point, int32_t human) {
    g_imageSide.log.push_back({kLogMapEvent, ImageCellIndex(cell), ImageHeroIndex(he),
                               int32_t(point & h3::adv::kPointMask), human & 0xff, 0});
}
// A test's recorder of the call (BT2-B2: Diff_AiMoveHero's pointer stream); unset: nothing happens.
inline void (*g_imgShowPointer)(uint8_t* mouse, int32_t arg) = nullptr;
inline void __fastcall ImgNoMouse(void* mouse, void*, int32_t arg) {
    if (g_imgShowPointer) g_imgShowPointer(static_cast<uint8_t*>(mouse), arg);
}

// Our side of the model (the same decisions as the thunks above).
inline void OurCentreFizzle();
inline void OurEnvironment(uint32_t centre, int32_t reset);
inline void OurAreaFizzle(const h3::adv::HeroContextWorld::FizzleArea& f);
struct OurHost {
    HostSide side;
    h3::adv::AdvMoveHost host;
    h3::adv::AdvContext adv;  // the advManager fields of the hero context (h3/adv/hero_context.h)
    h3::adv::HeroContextWorld hc;
    h3::adv::AdvStepWorld step;  // advManager::moveHero (h3/adv/adv_step.h): own, levels, goSolo set by the test
    h3::adv::AiEventVisitWorld events;  // doAIEvent (h3/adv/adv_events.h): own and level set by the test
    h3::adv::AdvSpellWorld spells;  // teleportTo, castSpell (h3/adv/adv_spells.h): own and levels set by the test
    NewMapGame* game = nullptr;
    h3::adv::SearchWorld* sw = nullptr;
    int32_t player = 0;

    int Place(int id, int32_t x, int32_t y, int32_t z) {
        HeroState& h = game->heroes[size_t(id)];
        if (h3::adv::RestoreCell(h, *sw) != 0) return kNotReproduced;
        h.x = int16_t(x);
        h.y = int16_t(y);
        h.z = int16_t(z);
        return h3::adv::ObscureCell(h, *sw);
    }
    int32_t CellIndex(const MapCell* c) const { return c ? int32_t(c - game->map.map.body.cells.data()) : -1; }

    void Wire() {
        hc.game = game;
        hc.sw = sw;
        hc.adv = &adv;
        sw->advFlags = &adv.seeding;  // searchArray::seedPosition writes the advManager's flags
        hc.currentPlayer = player;
        // SoD_SP's getMobility at town::view's visitor branch (ai_turn.cpp's world does the same).
        hc.maxMovementAgain = [this](NewMapGame& g, int32_t hero) {
            if (!spells.own) return false;
            return h3::mod::RefreshMaxMovement(g.heroes[size_t(hero)], -1, *spells.own->tables,
                                               h3::map::HeroWorldOf(g, spells.own->rus));
        };
        host.demobilize = [this](bool waiting, bool draw) { return h3::adv::DemobilizeCurrHero(hc, waiting, draw); };
        host.setHeroContext = [this](int id, int inMove, bool waiting, bool draw) {
            return h3::adv::SetHeroContext(hc, id, inMove, waiting, draw);
        };
        host.mobilize = [this](int inMove, bool waiting, bool draw) {
            return h3::adv::MobilizeCurrHero(hc, inMove, waiting, draw);
        };
        host.processSearch = [this](int32_t x, int32_t y, int32_t z) {
            side.log.push_back({kLogDig, x, y, z, 0, 0});
            return 0;
        };
        events.game = game;
        events.currentPlayer = player;
        events.dispatchEvent = [this](int32_t hero, MapCell* cell, uint32_t point) {
            side.log.push_back({kLogEvent, CellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), 0, 0});
            ++side.events;
            if (side.rng() % 3 == 0) game->heroes[size_t(hero)].movement = 0;
            return 0;
        };
        host.doAiEvent = [this](MapCell* cell, int hero, uint32_t point) {
            return h3::adv::DoAiEvent(events, cell, hero, point);
        };
        spells.context = &hc;
        host.teleportTo = [this](int hero, uint32_t point, int, int remote, int draw, int replay) {
            ++side.teleports;
            return h3::adv::TeleportTo(spells, hero, point, remote != 0, draw != 0, replay != 0);
        };
        host.castSpell = [this](int32_t spell) {
            ++side.casts;
            return h3::adv::CastSpell(spells, spell);
        };
        host.stopCursor = [this](bool standEnd) {
            h3::adv::StopCursor(hc, standEnd);
            return 0;
        };
        hc.fizzleDraw = &OurCentreFizzle;
        hc.areaFizzle = &OurAreaFizzle;
        hc.environmentOrigin = &OurEnvironment;
        step.environmentOrigin = &OurEnvironment;
        step.context = &hc;
        step.wanderingMonster = [this](MapCell* cell, int32_t hero, uint32_t point, bool interactive) {
            side.log.push_back({kLogMonster, CellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), interactive, 0});
            if (g_c22KillCurrent) {
                const int8_t owner = game->heroes[size_t(hero)].owner;
                if (owner >= 0 && owner < 8) game->players[size_t(owner)].currentHero = -1;
                adv.curHeroMobile = 0;
            }
            if (side.rng() % 2 == 0) game->heroes[size_t(hero)].movement = 0;
            return 0;
        };
        step.mapEvent = [this](int32_t hero, MapCell* cell, uint32_t point, bool human) {
            side.log.push_back({kLogMapEvent, CellIndex(cell), hero, int32_t(point & h3::adv::kPointMask), human, 0});
            return 0;
        };
        host.moveHero = [this](int32_t dir, bool standEnd, uint32_t& trigger, int32_t& noMove, bool computer,
                               int32_t& fought, MapCell*& eventCell) {
            ++side.steps;
            return h3::adv::AdvMoveHero(step, dir, standEnd, trigger, noMove, computer, fought, false, eventCell);
        };
    }
};

// The screen functions the hero context calls (thiscall; the thunks clean the same arguments).
inline void __fastcall Nop0(void*, void*) {}
inline void __fastcall Nop1(void*, void*, int) {}
inline void __fastcall Nop2(void*, void*, int, int) {}
inline void __fastcall Nop3(void*, void*, int, int, int) {}
inline void __fastcall Nop4(void*, void*, int, int, int, int) {}
inline void __fastcall Nop5(void*, void*, int, int, int, int, int) {}
inline void __fastcall Nop6(void*, void*, int, int, int, int, int, int) {}
inline int __fastcall Ret0(void*, void*, int) { return 0; }
inline uint64_t __fastcall NoSample(const char*, void*) { return 0; }  // SAMPLE2 in EDX:EAX: none
inline void __fastcall NoWait(int, int, int, int) {}
inline int16_t g_routeCell = 0;
inline int16_t* __fastcall RouteCell(void*, void*, int, int, int) { return &g_routeCell; }
// The fizzles over the adventure screen (heroWindowManager::saveFizzleSourceX, fizzleForwardX): their rectangles and
// the time, the image's against ours (hc / oc fizzleDraw, areaFizzle); compared with the samples (CompareSamples).
inline std::vector<std::string> g_imageFizzles, g_ourFizzles;
// While the image is in viewPuzzle: its dissolve is the puzzle window's (HdPicture_MapPuzzle), not the visit's.
inline bool g_puzzleFizzles = false;
inline std::string FizzleText(const char* what, int x, int y, int w, int h, int time) {
    return std::string(what) + " " + std::to_string(x) + "," + std::to_string(y) + " " + std::to_string(w) + "x" +
           std::to_string(h) + " " + std::to_string(time);
}
// The town screen's own dissolve of the lower army strip after a hire in its tavern (ENG 0x5d871d; ours:
// ui/screens/town_screen.cpp): the window's, not the visit's.
inline bool TownStrip(int x, int y, int w, int h) { return x == 0xf1 && y == 0x1e3 && w == 0x1ee && h == 0x40; }
inline void __fastcall ImgSaveFizzle(void*, void*, int x, int y, int w, int h) {
    if (!g_puzzleFizzles && !TownStrip(x, y, w, h)) g_imageFizzles.push_back(FizzleText("save", x, y, w, h, 0));
}
inline void __fastcall ImgFizzle(void*, void*, int x, int y, int w, int h, int time) {
    if (!g_puzzleFizzles && !TownStrip(x, y, w, h)) g_imageFizzles.push_back(FizzleText("fizzle", x, y, w, h, time));
}
inline void OurFizzle(int x, int y, int w, int h, int time) {
    g_ourFizzles.push_back(FizzleText("save", x, y, w, h, 0));
    g_ourFizzles.push_back(FizzleText("fizzle", x, y, w, h, time));
}
inline void OurCentreFizzle() {
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    OurFizzle(l.FizzleX(), l.FizzleY(), l.kFizzleSide, l.kFizzleSide, 0x41);
}
inline void OurAreaFizzle(const h3::adv::HeroContextWorld::FizzleArea& f) { OurFizzle(f.x, f.y, f.width, f.height, -1); }
// The ambient sounds' point (advManager::setEnvironmentOrigin: the view's centre, or a hero's cell), in the same list.
inline std::string EnvironmentText(uint32_t point, int reset) {
    const auto part = [&](int shift, int bits) { return std::to_string(int32_t(point << (32 - shift - bits)) >> (32 - bits)); };
    return "sounds at " + part(0, 10) + "," + part(16, 10) + "," + part(26, 4) + " " + std::to_string(reset & 0xff);
}
inline void __fastcall ImgEnvironment(void*, void*, uint32_t point, int reset) {
    g_imageFizzles.push_back(EnvironmentText(point, reset));
}
inline void OurEnvironment(uint32_t centre, int32_t reset) { g_ourFizzles.push_back(EnvironmentText(centre, reset)); }
// heroWindowManager::updateScreen: the context's functions show the view's rectangle or the whole screen, with the
// numbers the port's host uses for them (h3/ui/layout.h); any other rectangle goes into the list and is a difference.
inline int g_imageMapShown = 0, g_imageAllShown = 0;
inline void __fastcall ImgUpdateScreen(void*, void*, int x, int y, int w, int h) {
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    if (x == 0 && y == l.kMapShownY && w == l.MapShownW() && h == l.MapShownH())
        ++g_imageMapShown;
    else if (x == 0 && y == 0 && w == l.w && h == l.h)
        ++g_imageAllShown;
    else if (!g_puzzleFizzles)  // the puzzle window's own update (HdPicture_MapPuzzle compares it)
        g_imageFizzles.push_back(FizzleText("shown", x, y, w, h, 0));
}
// seedTo: false when the test runs the image's own (a local human's route searches; showRoute too).
inline void AddScreenEntries(Patches& p, bool seedTo = true) {
    p.Entry(ref::Addr{0x602930, 0}, reinterpret_cast<const void*>(&Nop4));  // heroWindowManager::broadcastMessage
    p.Entry(ref::Addr{0x403c40, 0}, reinterpret_cast<const void*>(&Ret0));  // advWindow::setElevationToggleImage
    p.Entry(ref::Addr{0x417380, 0}, reinterpret_cast<const void*>(&Nop2));  // advManager::redrawAdvScreen
    p.Entry(ref::Addr{0x4032e0, 0}, reinterpret_cast<const void*>(&Nop3));  // advWindow::updateHeroLocators
    p.Entry(ref::Addr{0x403420, 0}, reinterpret_cast<const void*>(&Nop3));  // advWindow::updateTownLocators
    p.Entry(ref::Addr{0x403bf0, 0}, reinterpret_cast<const void*>(&Nop1));  // advWindow::updateSpellButton
    p.Entry(ref::Addr{0x403cc0, 0}, reinterpret_cast<const void*>(&Nop1));  // advWindow::setSleepImage
    p.Entry(ref::Addr{0x403ba0, 0}, reinterpret_cast<const void*>(&Nop1));  // advWindow::updateSleepButton
    p.Entry(ref::Addr{0x403f00, 0}, reinterpret_cast<const void*>(&Nop2));  // advWindow::updateResourceDisplay
    if (seedTo) p.Entry(ref::Addr{0x419400, 0}, reinterpret_cast<const void*>(&Nop1));  // advManager::seedTo
    // showRoute: the human mode (seedTo false) runs the image's own (with a route array and getRouteArrayPtr patched).
    if (seedTo) p.Entry(ref::Addr{0x418d30, 0}, reinterpret_cast<const void*>(&Nop3));  // advManager::showRoute
    p.Entry(ref::Addr{0x415d40, 0}, reinterpret_cast<const void*>(&Nop3));  // advManager::updBottomView
    p.Entry(ref::Addr{0x412ba0, 0}, reinterpret_cast<const void*>(&Nop6));  // advManager::updateRadar
    p.Entry(ref::Addr{0x40f350, 0}, reinterpret_cast<const void*>(&Nop5));  // advManager::completeDraw
    p.Entry(ref::Addr{0x603190, 0}, reinterpret_cast<const void*>(&ImgUpdateScreen));  // heroWindowManager::updateScreen
    p.Entry(ref::Addr{0x418330, 0}, reinterpret_cast<const void*>(&ImgEnvironment));  // advManager::setEnvironmentOrigin
    p.Entry(ref::Addr{0x59a4e0, 0}, reinterpret_cast<const void*>(&Nop1));  // soundManager::switchAmbientMusic
    p.Entry(ref::Addr{0x4eccd0, 0}, reinterpret_cast<const void*>(&Nop0));  // inputManager::forceMouseMove
    p.Entry(ref::Addr{0x59a180, 0}, reinterpret_cast<const void*>(&Nop1));  // soundManager::stopSample
    p.Entry(ref::Addr{0x59a770, 0}, reinterpret_cast<const void*>(&NoSample));    // loadPlaySample(name)
    p.Entry(ref::Addr{0x59a7c0, 0}, reinterpret_cast<const void*>(&NoWait));      // waitEndSample(sample, -1)
    // launchSample(name, maxTime, channel) (fastcall: one stack argument): advManager::fizzleCenter's sound when a
    // visible AI hero boards or leaves a boat or teleports (H3_FULL: the image faulted in the sound manager).
    p.Entry(ref::Addr{0x59a890, 0}, reinterpret_cast<const void*>(&Nop1));
    p.Entry(ref::Addr{0x50d740, 0}, reinterpret_cast<const void*>(&Nop0));  // mouseManager::hidePointer (fizzleCenter)
    p.Entry(ref::Addr{0x50d7b0, 0}, reinterpret_cast<const void*>(&Nop1));  // mouseManager::showPointer(force)
    p.Entry(ref::Addr{0x40f7d0, 0}, reinterpret_cast<const void*>(&Nop1));  // advManager::completeDraw
    p.Entry(ref::Addr{0x4136f0, 0}, reinterpret_cast<const void*>(&Nop5));  // advManager::updateRadar
    p.Entry(ref::Addr{0x4194d0, 0}, reinterpret_cast<const void*>(&Nop0));  // advManager::forceNewHover
    p.Entry(ref::Addr{0x603280, 0}, reinterpret_cast<const void*>(&ImgSaveFizzle));  // saveFizzleSourceX
    p.Entry(ref::Addr{0x603380, 0}, reinterpret_cast<const void*>(&ImgFizzle));  // fizzleForwardX
    p.Entry(ref::Addr{0x40f1d0, 0}, reinterpret_cast<const void*>(&Nop2));  // advManager::updateScreen
    p.Entry(ref::Addr{0x403560, 0}, reinterpret_cast<const void*>(&Nop3));  // advWindow::updateHeroLocator
    p.Entry(ref::Addr{0x4f8870, 0}, reinterpret_cast<const void*>(&Nop0));  // setNoDialogMenus(flag)
    p.Entry(ref::Addr{0x4f8980, 0}, reinterpret_cast<const void*>(&Nop0));  // GameTime::delayTil(time)
    p.Entry(ref::Addr{0x41af70, 0}, reinterpret_cast<const void*>(&RouteCell));  // advManager::getRouteArrayPtr
    p.Entry(ref::Addr{0x59a510, 0}, reinterpret_cast<const void*>(&Ret0));  // soundManager::memorySample
}

// The hero context's advManager fields and globals in the image (the stand's advManager buffer).
constexpr ref::Addr kCompleteDrawOn = {0x698a10, 0}, kBlackout = {0x6987e0, 0}, kInViewWorld = {0x6aaca4, 0},
                    kMessageBypass = {0x696a54, 0}, kDebugLevel = {0x698a18, 0}, kVisibilityBit = {0x69cd08, 0},
                    kWalkSample = {0x696930, 0};
inline uint8_t* ImageAdv() { return reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(nmtest::nm::kAdvManager))); }
inline void PutAdv(const h3::adv::AdvContext& a, uint16_t visibilityBit) {
    uint8_t* e = ImageAdv();
    e[0x20c] = a.curHeroMobile;
    e[0x1ec] = a.drawCursor;
    nmtest::Put32(e + 0x1f0, uint32_t(a.cursorType));
    nmtest::Put32(e + 0x1f4, uint32_t(a.cursorDirection));
    nmtest::Put32(e + 0x1fc, uint32_t(a.cursorSequence));
    nmtest::Put32(e + 0x200, uint32_t(a.cursorFrameCount));
    nmtest::Put32(e + 0x204, uint32_t(a.cursorTurning));
    nmtest::Put32(e + 0x50, uint32_t(a.seeding.calculated));
    nmtest::Put32(e + 0x54, uint32_t(a.seeding.complete));
    nmtest::Put32(e + 0x58, uint32_t(a.lastTerrain));
    nmtest::Put32(e + 0x34, uint32_t(a.status));
    nmtest::Put32(e + 0xec, uint32_t(a.lastHoverX));
    nmtest::Put32(e + 0x4c, uint32_t(a.routeShown));
    e[0x390] = a.heroMoving;
    nmtest::Put32(e + 0xe4, a.radarOrigin);
    // m_heroSamples (+0x360: by terrain, +0x388: flying): moveHero clears a sample's looping flag (+0x30) when the
    // ambient terrain changes. Stand-ins.
    static uint8_t samples[11][0x40] = {};
    for (int k = 0; k < 11; ++k) nmtest::Put32(e + 0x360 + 4 * k, uint32_t(uintptr_t(samples[k])));
    *At<int32_t>(kCompleteDrawOn) = a.completeDrawEnabled;
    *At<int32_t>(kBlackout) = a.blackoutComputer;
    *At<int32_t>(kInViewWorld) = a.inViewWorld;
    *At<uint8_t>(kMessageBypass) = a.messageBypass;
    *At<int32_t>(kDebugLevel) = a.debugLevel;
    *At<uint16_t>(kVisibilityBit) = visibilityBit;
    *At<int32_t>(kWalkSample) = 0;
}
inline std::string CompareAdv(const h3::adv::AdvContext& a) {
    const uint8_t* e = ImageAdv();
    if (e[0x20c] != a.curHeroMobile) return "advManager: mobile";
    if (e[0x1ec] != a.drawCursor)
        return "advManager: drawCursor " + std::to_string(e[0x1ec]) + "/" + std::to_string(a.drawCursor);
    if (h3mtest::I32At(e + 0x1f0) != a.cursorType) return "advManager: cursorType";
    if (h3mtest::I32At(e + 0x1f4) != a.cursorDirection) return "advManager: cursorDirection";
    if (h3mtest::I32At(e + 0x1fc) != a.cursorSequence)
        return "advManager: cursorSequence " + std::to_string(h3mtest::I32At(e + 0x1fc)) + "/" + std::to_string(a.cursorSequence);
    if (h3mtest::I32At(e + 0x200) != a.cursorFrameCount) return "advManager: cursorFrameCount";
    if (h3mtest::I32At(e + 0x204) != a.cursorTurning) return "advManager: cursorTurning";
    if (h3mtest::I32At(e + 0x50) != a.seeding.calculated)
        return "advManager: seedingValid " + std::to_string(h3mtest::I32At(e + 0x50)) + "/" + std::to_string(a.seeding.calculated);
    if (h3mtest::I32At(e + 0x54) != a.seeding.complete) return "advManager: fullySeeded";
    if (h3mtest::I32At(e + 0x58) != a.lastTerrain)
        return "advManager: lastTerrain " + std::to_string(h3mtest::I32At(e + 0x58)) + "/" + std::to_string(a.lastTerrain) +
               " radar " + std::to_string(h3mtest::U32At(e + 0xe4) & h3::adv::kPointMask) + "/" + std::to_string(a.radarOrigin & h3::adv::kPointMask);
    if (h3mtest::I32At(e + 0xec) != a.lastHoverX) return "advManager: lastHoverX";
    if (h3mtest::I32At(e + 0x4c) != a.routeShown)
        return "advManager: routeShown " + std::to_string(h3mtest::I32At(e + 0x4c)) + "/" + std::to_string(a.routeShown);
    if (*At<int32_t>(kCompleteDrawOn) != a.completeDrawEnabled) return "g_completeDrawEnabled";
    if ((h3mtest::U32At(e + 0xe4) & h3::adv::kPointMask) != (a.radarOrigin & h3::adv::kPointMask))
        return "advManager: radarOrigin " + std::to_string(h3mtest::U32At(e + 0xe4) & h3::adv::kPointMask) + "/" +
               std::to_string(a.radarOrigin & h3::adv::kPointMask);
    return {};
}
// A random hero context on both sides: mobile or not, the cursor, the terrain, the hover, the visibility bit.
inline void RandomAdv(OurHost& oh, std::mt19937& r, int32_t localPlayer, const int32_t* aiHeroMoveActive) {
    h3::adv::AdvContext& a = oh.adv;
    a.curHeroMobile = uint8_t(r() % 2);
    a.drawCursor = uint8_t(r() % 2);
    a.cursorType = r() % 2 ? 34 : 8;
    a.cursorDirection = int32_t(r() % 8);
    a.cursorFrameCount = int32_t(r() % 4);
    a.cursorSequence = a.cursorFrameCount & 7;
    a.cursorTurning = int32_t(r() % 2);
    a.seeding.calculated = int32_t(r() % 2);
    a.seeding.complete = int32_t(r() % 2);
    a.lastTerrain = int32_t(r() % 10);
    a.status = int32_t(r() % 2);
    a.lastHoverX = int32_t(r() % 20);
    a.routeShown = int32_t(r() % 2);
    a.heroMoving = uint8_t(r() % 4 == 0);
    a.radarOrigin = h3::adv::MakePoint(int32_t(r() % 100) - 9, int32_t(r() % 100) - 8,
                                       int32_t(r() % uint32_t(oh.game->map.map.body.underground + 1)));
    a.completeDrawEnabled = 0;
    a.blackoutComputer = r() % 4 ? 1 : 0;
    a.debugLevel = int32_t(r() % 4 == 0);
    oh.hc.localPlayer = localPlayer;
    oh.hc.visibilityBit = uint16_t(r() % 3 ? 1u << (r() % 8) : 0);
    oh.hc.aiHeroMoveActive = aiHeroMoveActive;
    PutAdv(a, oh.hc.visibilityBit);
}

// g_blacksmithArtifacts (ENG 0x6aaa60) as the CRT initializer 0x5c2e20 leaves it (the stand does not run it).
inline void SetBlacksmithArtifacts() {
    const h3::adv::TownVisitWorld defaults;
    int32_t* e = At<int32_t>(ref::Addr{0x6aaa60, 0});
    for (int k = 0; k < 9; ++k) {
        e[2 * k] = defaults.blacksmithArtifacts[size_t(k)];
        e[2 * k + 1] = -1;
    }
}

// aiEnterTown's world for a round (the visit's demobilizeCurrHero(0, 0) goes to the host model).
inline h3::adv::TownVisitWorld VisitWorld(Round& rd, World& w, aitest::ArtifactValueStand& av, NewMapGame& game,
                                          OurHost& oh) {
    h3::adv::TownVisitWorld tw;
    tw.game = &game;
    tw.buy = &rd.buy;
    tw.equip.game = &game;
    tw.equip.artifacts = &av.w;
    tw.equip.heroWorld = &w.hw;
    tw.creatures = &rd.cw;
    tw.ai = &rd.ai;
    tw.level = &rd.lw->lev;
    tw.currentPlayer = rd.p;
    tw.demobilize = [&oh] { return oh.host.demobilize(false, false); };
    tw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
    return tw;
}

// H3_ENTER_DEBUG: the current player's resources and the hero's army in the image before aiEnterTown's steps.
constexpr ref::Addr kBuyCreatures = {0x42ba60, 0};  // thiscall type_AI_player::buyCreatures(hero*, town*)
constexpr ref::Addr kBuyMageGuild = {0x42beb0, 0};  // thiscall type_AI_player::buyMageGuild(hero*, town*)
constexpr ref::Addr kBuyArtifacts = {0x525ec0, 0};  // fastcall buyArtifacts(hero*, town*)
inline void PrintImageStep(const char* step, const void* hero) {
    const uint8_t* p = ImageCurrentPlayer();
    std::printf("      image before %s:", step);
    for (int k = 0; k < 7; ++k) std::printf(" %d", h3mtest::I32At(p + 0x9c + 4 * k));
    const uint8_t* h = static_cast<const uint8_t*>(hero);
    for (int k = 0; k < 7; ++k) std::printf(" | %d x%d", h3mtest::I32At(h + 0x91 + 4 * k), h3mtest::I32At(h + 0xad + 4 * k));
    std::printf("\n");
}
inline void __fastcall DebugEnterTown(void* hero, void* town) {
    PrintImageStep("aiEnterTown", hero);
    ref::CallFast<void>(kEnterTown, hero, town);
}
inline void __fastcall DebugBuyCreatures(void* ai, void*, void* hero, void* town) {
    PrintImageStep("buyCreatures", hero);
    ref::CallThis<void>(kBuyCreatures, ai, hero, town);
}
inline void __fastcall DebugBuyMageGuild(void* ai, void*, void* hero, void* town) {
    PrintImageStep("buyMageGuild", hero);
    ref::CallThis<void>(kBuyMageGuild, ai, hero, town);
}
inline void __fastcall DebugBuyArtifacts(void* hero, void* town) {
    PrintImageStep("buyArtifacts", hero);
    ref::CallFast<void>(kBuyArtifacts, hero, town);
}

inline void AddHostPatches(Patches& p, bool seedTo = true) {
    SetBlacksmithArtifacts();
    // g_advMapViewLimits: its CRT initializer (HD writes the right and bottom limits into it), not run by the stand.
    ref::CallCdecl<void>(ref::Addr{0x405d40, 0});
    if (std::getenv("H3_ENTER_DEBUG")) {
        p.Add(kOuterMove, kEnterTown, 0, 0x5ba, reinterpret_cast<const void*>(&DebugEnterTown));
        p.Add(kEnterTown, kBuyCreatures, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyCreatures));
        p.Add(kEnterTown, kBuyMageGuild, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyMageGuild));
        p.Add(kEnterTown, kBuyArtifacts, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyArtifacts));
    }
    // philAI's moveHero: animateBottomView, the mouse. These run in the image, our ports on our side: addGarrisonHero,
    // swapHeroes, removeGarrisonHero and createBoat (h3/adv/garrison), aiEnterTown (h3/adv/ai_town_visit; its
    // checkEndGame counted), the hero context (demobilize, setHeroContext, mobilize, stopCursor: h3/adv/hero_context,
    // their screen calls patched at the entries).
    AddScreenEntries(p, seedTo);
    // doAIEvent runs in the image (h3/adv/adv_events on our side): its dispatchEvent goes to the model, its two
    // checkEndGame calls are counted.
    p.Add(kAiEvent, kDispatchEvent, 0, 0xc3, reinterpret_cast<const void*>(&ImgDispatch));
    p.Add(kAiEvent, kCheckEndGame, 0, 0xa5, reinterpret_cast<const void*>(&ImageEndGame));
    p.Add(kAiEvent, kCheckEndGame, 0xa5, 0xc3, reinterpret_cast<const void*>(&ImageEndGame));
    p.Add(kEnterTown, kCheckEndGame, 0, 0x100, reinterpret_cast<const void*>(&ImageEndGame));
    p.Add(kOuterMove, kAnimate, 0, 0x5ba, reinterpret_cast<const void*>(&NoAnimate));
    p.Add(kOuterMove, kRestoreMouse, 0, 0x5ba, reinterpret_cast<const void*>(&ImgNoMouse));
    // aiAttemptMove: processSearch, mobilizeCurrHero, doAIEvent, teleportTo (the gate, then the town portal).
    p.Add(kAttemptMove, kDig, 0, 0x6b8, reinterpret_cast<const void*>(&ImgDig));
    // attemptStep: stopCursor, castSpell, the adventure step, doAIEvent.
    // The step runs in the image (h3/adv/adv_step on our side): the monster's fight and the event's visit go to
    // the models.
    p.Add(kCheckAdjacent, kWandering, 0, 0x1c1, reinterpret_cast<const void*>(&ImgWandering));
    p.Add(kAdvStep, kMapEvent, 0x1000, 0x131c, reinterpret_cast<const void*>(&ImgMapEvent));
}

// The heroes of the player at random on both sides: movement, sleep (now and then all of them), the adventure spells
// and mana, the spells' powers, Dimension Door casts; the garrison heroes leave the player's list.
inline void RandomMovers(NewMapGame& game, uint8_t* g, int32_t player, std::mt19937& r) {
    PlayerState& ps = game.players[size_t(player)];
    // The garrison heroes leave the player's list (as playerData::addGarrisonHero does; the round's Randomize keeps
    // them there): a hero in a garrison slot and on the move would share its army with its town's (aiEnterTown).
    static_cast<void>(r());
    if (ps.heroCount <= 8) {
        int n = 0;
        for (int k = 0; k < ps.heroCount; ++k) {
            const int32_t id = ps.heroes[size_t(k)];
            bool garrison = false;
            for (const TownState& t : game.towns) garrison |= t.garrisonHero == id;
            if (!garrison) ps.heroes[size_t(n++)] = id;
        }
        for (int k = n; k < 8; ++k) ps.heroes[size_t(k)] = -1;
        ps.heroCount = int8_t(n);
        uint8_t* pe = nmtest::PlayerAt(g, player);
        pe[1] = uint8_t(n);
        std::memcpy(pe + 8, ps.heroes.data(), 32);
    }
    const bool allAsleep = r() % 4 == 0;
    std::vector<int32_t> ids(ps.heroes.begin(), ps.heroes.begin() + (ps.heroCount > 0 && ps.heroCount <= 8 ? ps.heroCount : 0));
    for (const TownState& t : game.towns)
        if (t.owner == player && t.garrisonHero >= 0) ids.push_back(t.garrisonHero);
    for (const int32_t id : ids) {
        if (id < 0 || size_t(id) >= game.heroes.size()) continue;
        HeroState& h = game.heroes[size_t(id)];
        h.maxMovement = int32_t(1000 + r() % 1500);
        h.movement = r() % 5 == 0 ? 0 : int32_t(r() % uint32_t(h.maxMovement + 1));
        if (r() % 4 == 0) h.movement = h.maxMovement;
        h.isSleeping = uint8_t(r() % 6 == 0 || (allAsleep && h.isVisible));
        for (const int spell : {0, 6, 7, 8, 9}) h.availableSpells[spell] = uint8_t(r() % 2 == 0);
        h.spellPoints = int16_t(r() % 4 ? r() % 250 : 0);
        h.flyPower = r() % 5 == 0 ? 1 : -1;
        h.waterwalkPower = r() % 5 == 0 ? 1 : -1;
        h.dimDoorCastCount = int8_t(r() % 3);
        nmtest::WriteHero(nmtest::HeroAt(g, id), h);
    }
}

// The original's moveHero leaves its HeroDestination's y and z stack garbage when it finds no destination, and
// aiChooseDestination writes that z into the hero's target (+0x3d) with x -1 (read nowhere while x is -1): such a
// hero's z is taken from ours.
// AI-01: the lost targets seen and those whose z differed (ours models the leftover as the previous inner moveHero's
// destination: MoveWorld::lastDestinationPoint).
inline int g_lostTargets = 0, g_lostTargetZDiffs = 0, g_lostTargetNonZero = 0;  // non-zero: the old model's (z 0) misses
inline void NormalizeLostTargets(const NewMapGame& game, uint8_t* g) {
    for (size_t i = 0; i < game.heroes.size(); ++i) {
        uint8_t* he = nmtest::HeroAt(g, int(i));
        if (game.heroes[i].destX == -1 && h3mtest::I32At(he + 0x35) == -1) {
            int16_t z;
            std::memcpy(&z, he + 0x3d, 2);
            ++g_lostTargets;
            g_lostTargetZDiffs += z != game.heroes[i].destZ;
            g_lostTargetNonZero += z != 0;
            std::memcpy(he + 0x3d, &game.heroes[i].destZ, 2);
        }
    }
}

// The samples each side asks the sound manager for (re/notes/sound-call-sites.md): the image's launchSample /
// loadPlaySample are trapped (their names recorded; loadPlaySample answers the null SAMPLE2, which waitEndSample and
// clearMemSample pass over), ours reach the logic's sound sink (h3/av/game_sound.h). "launch <name>" / "load <name>".
inline std::vector<std::string> g_imageSamples;
struct SampleRecorder : h3::av::GameSoundSink {
    std::vector<std::string> log;
    void PlayAiTheme(int32_t) override {}
    void SetPlaySounds(int32_t) override {}
    void LaunchSample(const char* name, int32_t, int32_t) override { log.push_back(std::string("launch ") + name); }
    int32_t LoadPlaySampleHandle(const char* name) override {
        log.push_back(std::string("load ") + (name ? name : "(null)"));  // teleportTo's loadPlaySample(NULL)
        return 0;
    }
};
inline SampleRecorder g_ourSamples;
// The town screen's own samples (townManager::buildObj's and the tavern's "buildtwn.82M") are the screen's: its host
// plays them (Diff_TownScreen compares them); the stands' town views run the image's screen code or a stand-in.
inline bool TownScreenSample(const char* name) { return name && _stricmp(name, "buildtwn.82M") == 0; }
inline int __fastcall ImageLaunchSample(const char* name, int, int) {
    if (name) g_imageSamples.push_back(std::string("launch ") + name);
    return 0;
}
inline uint64_t __fastcall ImageLoadPlaySample(const char* name) {
    if (!TownScreenSample(name)) g_imageSamples.push_back(std::string("load ") + (name ? name : "(null)"));
    return 0;
}
// Before a case: ours cleared and our sink installed (before our side runs); the image's cleared (before it runs).
inline void StartOurSamples() {
    g_ourSamples.log.clear();
    g_ourFizzles.clear();
    h3::av::GameSound() = &g_ourSamples;
}
inline void StartImageSamples() {
    g_imageSamples.clear();
    g_imageFizzles.clear();
}
// The fizzles' first difference. `lost`: an image-only killfade was let pass (see CompareSamples) and with it one
// image-only fizzle, which still must stand where ours would.
inline int g_fizzles = 0;
inline std::string CompareFizzles(bool lost = false) {
    std::vector<std::string> theirs = g_imageFizzles;
    std::vector<std::string> ours = g_ourFizzles;
    if (lost && theirs.size() == ours.size() + 2) {
        size_t at = 0;
        while (at < ours.size() && theirs[at] == ours[at]) ++at;
        std::vector<std::string> mine;
        mine.swap(g_ourFizzles);
        OurCentreFizzle();
        mine.swap(g_ourFizzles);
        ours.insert(ours.begin() + ptrdiff_t(at), mine.begin(), mine.end());
    }
    g_fizzles += int(theirs.size() / 2);
    for (size_t i = 0; i < theirs.size() || i < ours.size(); ++i) {
        const std::string a = i < theirs.size() ? theirs[i] : "(none)";
        const std::string b = i < ours.size() ? ours[i] : "(none)";
        if (a != b) {
            std::string all;
            for (const auto* list : {&theirs, &ours})
                for (const std::string& s : *list) all += (&s == &list->front() ? (list == &theirs ? " [image: " : " [ours: ") : "; ") + s;
            return "fizzle " + std::to_string(i) + ": image " + a + " / ours " + b + all;
        }
    }
    return {};
}
// The lists' first difference ("" when equal). Known divergence (re/notes/sound-call-sites.md): a hero lost in a
// computer battle - the image's heroLoses fizzle sometimes runs with g_completeDrawEnabled set where ours has it
// clear (the flag is equal before and after the visit); an image-only "launch killfade.82M" is counted, not failed.
inline int g_knownKillFade = 0;
inline std::string CompareSamples() {
    std::vector<std::string> theirs = g_imageSamples;
    const std::vector<std::string>& ours = g_ourSamples.log;
    bool lost = false;
    if (theirs.size() > ours.size()) {
        for (size_t i = 0; i < theirs.size(); ++i) {
            if (theirs[i] != "launch killfade.82M" || (i < ours.size() && ours[i] == theirs[i])) continue;
            theirs.erase(theirs.begin() + ptrdiff_t(i));
            ++g_knownKillFade;
            lost = true;
            break;
        }
    }
    for (size_t i = 0; i < theirs.size() || i < ours.size(); ++i) {
        const std::string a = i < theirs.size() ? theirs[i] : "(none)";
        const std::string b = i < ours.size() ? ours[i] : "(none)";
        if (a != b) return "sample " + std::to_string(i) + ": image " + a + " / ours " + b;
    }
    return CompareFizzles(lost);
}

inline std::string CompareLogs(const std::vector<LogEntry>& theirs, const std::vector<LogEntry>& ours) {
    for (size_t i = 0; i < theirs.size() || i < ours.size(); ++i) {
        if (i < theirs.size() && i < ours.size() && theirs[i] == ours[i]) continue;
        auto text = [](const std::vector<LogEntry>& v, size_t k) {
            if (k >= v.size()) return std::string("(none)");
            std::string s;
            for (const int32_t x : v[k]) s += std::to_string(x) + " ";
            return s;
        };
        return "call " + std::to_string(i) + ": " + text(theirs, i) + "/ " + text(ours, i);
    }
    return {};
}


}  // namespace aiturn
