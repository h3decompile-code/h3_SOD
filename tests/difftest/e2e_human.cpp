#include "difftest/e2e_human.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <memory>

#include "difftest/ai_move_stand.h"
#include "difftest/ui_stand.h"
#include "h3/map/overlaid_player.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/screen.h"

namespace e2ehuman {

using h3mtest::At;

namespace {

constexpr ref::Addr kNextPlayer = {0x4c6ca0, 0};       // thiscall game::nextPlayer()
constexpr ref::Addr kDoNewTurn = {0x4cc490, 0};        // thiscall game::doNewTurn()
constexpr ref::Addr kSetupFirst = {0x4c02f0, 0};       // thiscall game::setupFirstPlayer()
constexpr ref::Addr kRollover = {0x40b040, 0};         // thiscall advManager::drawRolloverText(text)
constexpr ref::Addr kSaveGame = {0x4beb60, 0};         // thiscall game::saveGame(name, suffix, campaign, gz, xfer)
constexpr ref::Addr kStartMp3 = {0x59afb0, 0};         // thiscall soundManager::startMP3(name, loops, stop)
constexpr ref::Addr kComputerScreen = {0x4ca270, 0};   // thiscall game::showComputerScreen()
constexpr ref::Addr kFlush = {0x4ec640, 0};            // thiscall inputManager::flush()
constexpr ref::Addr kInitialOrigin = {0x4198f0, 0};    // thiscall advManager::setInitialMapOrigin()
constexpr ref::Addr kDimNextHero = {0x4193b0, 0};      // thiscall advManager::checkDimNextHeroBut()
constexpr ref::Addr kProcessSearch = {0x40ebf0, 0};     // thiscall advManager::processSearch(x, y, z)
constexpr ref::Addr kWidgetSetStatus = {0x5ff490, 0}, kWidgetClearStatus = {0x5ff520, 0};  // thiscall heroWindow::
constexpr uint32_t kDigDimClear = 0x578, kDigDimSet = 0x589;  // processSearch's inline checkDimNextHeroBut
constexpr int32_t kNextHeroButton = 11;
constexpr ref::Addr kIsLocalHuman = {0x4baa40, 0};   // thiscall playerData::isLocalHuman()
constexpr ref::Addr kHasMobileHero = {0x4ba850, 0};  // thiscall playerData::hasMobileHero()
// checkDimNextHeroBut's test on g_currentPlayer, logged as 1 (the button enabled) or 0 (dimmed).
void __fastcall ImgDimNextHero(void*) {
    void* player = aiturn::ImageCurrentPlayer();
    const bool enabled = ref::CallThis<uint8_t>(kIsLocalHuman, player) != 0 &&
                         ref::CallThis<uint8_t>(kHasMobileHero, player) != 0;
    aiturn::g_imageSide.log.push_back({aiturn::kLogDimNextHero, enabled ? 1 : 0, 0, 0, 0, 0});
}
// processSearch's inline copy: widgetClearStatus enables the button, widgetSetStatus dims it.
int32_t __fastcall ImgDigDim(void*, void*, int32_t id, int32_t) {
    if (id == kNextHeroButton) aiturn::g_imageSide.log.push_back({aiturn::kLogDimNextHero, 0, 0, 0, 0, 0});
    return 0;
}
int32_t __fastcall ImgDigUndim(void*, void*, int32_t id, int32_t) {
    if (id == kNextHeroButton) aiturn::g_imageSide.log.push_back({aiturn::kLogDimNextHero, 1, 0, 0, 0, 0});
    return 0;
}
constexpr ref::Addr kGetWidget = {0x5ff5b0, 0};        // thiscall heroWindow::getWidget(id)
constexpr ref::Addr kSoundManager = {0x699414, 0};     // soundManager*
constexpr ref::Addr kAutosave = {0x6987c0, 0};         // g_config.m_autosave
constexpr ref::Addr kPlayerPalette = {0x6aad10, 0};    // TPalette16* g_playerPalette
constexpr ref::Addr kPlayerPalette24 = {0x6aad14, 0};  // TPalette24* g_playerPalette24
constexpr ref::Addr kBlackoutPlayer = {0x69942c, 0};   // g_blackoutPlayer
constexpr ref::Addr kNumHumans = {0x6992c4, 0};        // g_numHumanPlayers
constexpr ref::Addr kRemoteOn = {0x69959c, 0};         // g_remoteOn
constexpr ref::Addr kWaitForPlayer = {0x4ca500, 0};    // thiscall game::waitForPlayer(text, player)
constexpr ref::Addr kMpProtocol = {0x698a40, 0};       // g_mpNetProtocol
constexpr ref::Addr kLocalGamePos = {0x6995a4, 0};     // g_localGamePos
constexpr ref::Addr kEventBuildingsTail = {0x688ed4, 0};  // the words after g_eventBuildingIds [9][41]
constexpr ref::Addr kDoAdvCommand = {0x407ae0, 0};     // thiscall advManager::doAdvCommand(type_point&) -> cell*
constexpr ref::Addr kSetHeroContext = {0x417a80, 0};   // thiscall advManager::setHeroContext(id, inMove, wait, draw)
constexpr ref::Addr kSetTownContext = {0x417790, 0};   // thiscall advManager::setTownContext(id, wait, update)
constexpr ref::Addr kProcessMessage = {0x4f8640, 0};   // process1WindowsMessage()
constexpr ref::Addr kGetEvent = {0x4ec660, 0};         // thiscall inputManager::getEvent() -> message (hidden return)
constexpr ref::Addr kEventSound = {0x4ab100, 0};       // thiscall advManager::eventSound(id, extra)
constexpr ref::Addr kQuestLogButton = {0x4039b0, 0};   // thiscall TAdventureMapWindow::updateQuestLogButton(update)
constexpr ref::Addr kResumeStream = {0x59af00, 0};     // thiscall soundManager::resumeStream()
constexpr ref::Addr kMouseCoords = {0x50d700, 0};      // thiscall mouseManager::mouseCoords(int&, int&)
constexpr ref::Addr kProcessHover = {0x40e2c0, 0};     // thiscall advManager::processHover(x, y) -> int
constexpr ref::Addr kProcessDeSelect = {0x4099d0, 0};  // thiscall advManager::processDeSelect(msg&, bool&, point&, cell*&)
constexpr ref::Addr kShowRoute = {0x418d30, 0};        // thiscall advManager::showRoute(update, reseed, button)
constexpr ref::Addr kShowRouteOption = {0x6987c4, 0};  // g_config.m_showRoute
constexpr ref::Addr kMoveReminder = {0x6987c8, 0};     // g_config.m_moveReminder

constexpr ref::Addr kDemobilizeHero = {0x4175e0, 0};   // thiscall advManager::demobilizeCurrHero(waiting, draw)
constexpr uint32_t kGameHeroes = 0x21620, kHeroSize = 0x492, kHeroCount = 156;  // game::m_heroes

int g_autosaves = 0;
std::vector<std::array<int8_t, 8>> g_autosaveCountdowns;  // GF-VIC-02: the players' death countdowns at each autosave
std::vector<AutosaveHero> g_autosaveHeroes;               // L1-04: the hero context at each autosave
std::vector<uint8_t> g_widget(0x100, 0);

// game::saveGame(name, determineSuffix, campaignWinMode, compressIt, xferFile): its first step run, the file not written.
int __fastcall ImgSaveGame(void* game, void*, const char*, int, int campaignWinMode, int, int) {
    // saveGame GOG 0x4beea0: `if (!campaignWinMode) g_advManager->demobilizeCurrHero(0, 1)` before the file.
    if (!(campaignWinMode & 0xff)) ref::CallThis<void>(kDemobilizeHero, static_cast<void*>(aiturn::ImageAdv()), 0, 1);
    {
        AutosaveHero a;
        a.mobile = aiturn::ImageAdv()[0x20c];
        a.id = h3mtest::I32At(aiturn::ImageCurrentPlayer() + h3::map::player_field::kCurrentHero);
        if (a.id >= 0 && uint32_t(a.id) < kHeroCount) {
            const uint8_t* h = static_cast<const uint8_t*>(game) + kGameHeroes + kHeroSize * uint32_t(a.id);
            a.visible = h[0x06];
            a.position = h3mtest::I32At(h + 0x07);
            a.under = h3mtest::I32At(h + 0x0c);
            a.facing = h[0x47];
        }
        g_autosaveHeroes.push_back(a);
    }
    ++g_autosaves;
    std::array<int8_t, 8> cd{};
    for (int p = 0; p < 8; ++p) cd[size_t(p)] = int8_t(nmtest::PlayerAt(static_cast<uint8_t*>(game), p)[0x3d]);
    g_autosaveCountdowns.push_back(cd);
    return 1;
}
// The widgets cancelComputerScreen enables: a stand-in whose virtual enable(flag) (any slot) does nothing.
const void* g_widgetVtable[48] = {};
// game::waitForPlayer at nextPlayer's call: its gate and its dialog (the image's normalDialog, which the stand
// records); the black screen, the logo and the sound around it are not run.
void __fastcall ImgWaitForPlayer(void*, void*, const char* text, int32_t player) {
    if (!*At<int32_t>(kBlackoutPlayer) || *At<int32_t>(kNumHumans) <= 1 || *At<int32_t>(kRemoteOn)) return;
    ref::CallFast<void>(ref::Addr{0x4f6c00, 0}, text, 1, -1, -1, 10, player, -1, 0, -1, 0, -1, 0);
}
void* __fastcall ImgGetWidget(void*, void*, int) {
    for (const void*& slot : g_widgetVtable) slot = reinterpret_cast<const void*>(&aiturn::Nop1);
    nmtest::Put32(g_widget.data(), uint32_t(uintptr_t(g_widgetVtable)));
    return g_widget.data();
}
// The walk's input: at the scripted poll a message that stops the walk (doAdvCommand's WALK_ROUTE tests MESSAGE_KEY_DOWN
// 1, 8, 0x20 and 0x200), else no message (id 0). Now and then a message of another kind (2) comes first at a poll: the
// walk hands it to process1WindowsMessage and polls again (branch coverage round 18); that extra read is not a poll of
// ours (our walk asks the host once per step).
int g_polls = 0, g_interruptAt = -1, g_noiseAt = -1, g_interrupts = 0;
uint32_t g_interruptType = 1;
void* __fastcall ImgGetEvent(void*, void*, uint32_t* out) {
    std::memset(out, 0, 0x1c);
    if (g_polls == g_noiseAt) {
        g_noiseAt = -1;
        out[0] = 2;
        return out;
    }
    if (g_polls++ == g_interruptAt) out[0] = g_interruptType;
    return out;
}
// processDeSelect's game::nextPlayer (END_TURN_ID): recorded; the loop runs the image's own after the turn.
int g_endTurns = 0;
void __fastcall ImgEndTurn(void*) { ++g_endTurns; }

// checkCastSpell's windows.
constexpr ref::Addr kWindowManager = {0x6992d0, 0};       // heroWindowManager* (+0x38 m_dialogReturn)
constexpr ref::Addr kCheckCastSpell = {0x41c470, 0};      // thiscall advManager::checkCastSpell()
constexpr ref::Addr kCastSpell = {0x41c610, 0};           // thiscall advManager::castSpell(spell)
constexpr ref::Addr kDimensionDoor = {0x41d210, 0};       // thiscall advManager::dimensionDoor(level)
constexpr ref::Addr kTownGate = {0x41d4e0, 0};            // thiscall advManager::townGate(level)
constexpr ref::Addr kSpellbookCtor = {0x59c0f0, 0};       // thiscall TSpellbookWindow(hero&, army*, context, terrain)
constexpr ref::Addr kSpellbookDtor = {0x59cbf0, 0};
constexpr ref::Addr kDoModal = {0x5ffa20, 0};             // thiscall heroWindow::doModal(fade)
constexpr ref::Addr kDoorCtor = {0x491270, 0};            // thiscall TDimensionDoorWindow()
constexpr ref::Addr kDoorDtor = {0x491410, 0};
constexpr ref::Addr kSkuttleBoat = {0x41cf70, 0};       // thiscall advManager::skuttleBoat(level)
constexpr ref::Addr kSkuttleCtor = {0x491670, 0};       // thiscall TSkuttleBoatWindow()
constexpr ref::Addr kSkuttleDtor = {0x491810, 0};
constexpr ref::Addr kGateCtor = {0x5c1eb0, 0};            // thiscall TTownGateWindow(int)
constexpr ref::Addr kGateAddTown = {0x5c2800, 0};         // thiscall TTownGateWindow::addTown(id)
constexpr ref::Addr kGateModal = {0x5c2b70, 0};           // thiscall TTownGateWindow::doModal()
constexpr ref::Addr kGateDtor = {0x5c2770, 0};
constexpr ref::Addr kViewWorld = {0x5fc340, 0};           // thiscall advManager::viewWorld(what, level)
h3::play::HumanTurn::SpellWindows g_spellWindows;
int32_t g_doorReturn = 0;
std::vector<int32_t> g_gateTowns;
// The town screen's replay.
constexpr ref::Addr kApplySpecial = {0x5bdce0, 0};        // thiscall town::applySpecialBuildingEffect(hero*)
constexpr ref::Addr kTownCostList = {0x5c1580, 0};        // thiscall town::getBuildCost(b, types*, amounts*) -> short
constexpr ref::Addr kBuildBuilding = {0x5bf1e0, 0};       // thiscall town::buildBuilding(b, setBuilt, ...)
constexpr ref::Addr kTownHire = {0x5c16e0, 0};            // thiscall town::hire(hero*, player)
constexpr ref::Addr kDoTavernStub = {0x5d82c0, 0};        // cdecl doTavern() (the stand's)
constexpr ref::Addr kTavernHeroPtr = {0x6aa690, 0};       // hero* g_tavernHero
constexpr ref::Addr kMageGuildClick = {0x5ce960, 0};      // thiscall townManager::handleMageGuildClick()
constexpr ref::Addr kMageGuildCtor = {0x5ccd80, 0};       // thiscall TMageGuildWindow::TMageGuildWindow()
constexpr ref::Addr kSetupMage = {0x5d72f0, 0};           // thiscall townManager::setupMage(heroWindow*)
constexpr ref::Addr kResourceDisplayCtor = {0x558df0, 0}; // thiscall TResourceDisplay::TResourceDisplay(window, x)
constexpr ref::Addr kResourceDisplayUpdate = {0x559170, 0};  // thiscall TResourceDisplay::update(a, b)
constexpr ref::Addr kGiveSpells = {0x5be430, 0};          // thiscall town::giveSpells(hero*)
constexpr ref::Addr kDoBlacksmith = {0x5d2130, 0};        // fastcall doBlacksmith(heroId, townType)
constexpr ref::Addr kBlacksmithCtor = {0x5d1760, 0};      // thiscall TBlacksmithWindow::TBlacksmithWindow(hero, type)
constexpr ref::Addr kTownCommand = {0x6a5dec, 0};         // const char* g_townCommand[]
constexpr ref::Addr kTownView = {0x5be610, 0};         // thiscall town::view(int)
constexpr ref::Addr kCurWatchPlayer = {0x6977dc, 0};      // int g_curWatchPlayer
std::vector<TownStep> g_townQueue;

// The recruit dialog (recruitUnit over a stand-in TRecruitWindow; its widgets' broadcasts are no-ops).
constexpr ref::Addr kRecruitCtor = {0x551960, 0};    // thiscall recruitUnit::recruitUnit(town*, dwelling, inMain)
constexpr ref::Addr kRecruitUpdate = {0x5507a0, 0};  // thiscall recruitUnit::update(newMonster, slot)
constexpr ref::Addr kRecruitMain = {0x550d40, 0};    // thiscall recruitUnit::main(message&) -> int
constexpr ref::Addr kRecruitWindow = {0x69d638, 0};  // TRecruitWindow* g_recruitWindow
constexpr ref::Addr kTimers = {0x6989e8, 0};         // g_timers[0]: the recruit dialog's animation
constexpr ref::Addr kSystemPalette = {0x6aad18, 0};  // g_systemPalette
constexpr ref::Addr kHeroWindowBroadcast = {0x5ff3a0, 0};  // thiscall heroWindow::broadcastMessage(message&)
void __fastcall NoHeroWindowBroadcast(void*, void*, void*) {}
void __fastcall RecruitNop1(void*, void*, int) {}
void __fastcall RecruitNop3(void*, void*, int, int, int) {}
const void* g_recruitVtable[64] = {};
std::vector<uint8_t> g_recruitWindowObject(0x400, 0), g_recruitWidget(0x400, 0), g_systemPaletteObject(0x400, 0);
// The recruit dialog's stand-in window and its globals around f.
template <class F>
void WithRecruitWindow(F f) {
    for (const void*& slot : g_recruitVtable) slot = reinterpret_cast<const void*>(&RecruitNop1);
    g_recruitVtable[5] = reinterpret_cast<const void*>(&RecruitNop3);  // drawWindow(update, from, to)
    nmtest::Put32(g_recruitWindowObject.data(), uint32_t(uintptr_t(g_recruitVtable)));
    nmtest::Put32(g_recruitWidget.data(), uint32_t(uintptr_t(g_recruitVtable)));
    for (uint32_t off : {0x50u, 0x54u, 0x58u})
        nmtest::Put32(g_recruitWindowObject.data() + off, uint32_t(uintptr_t(g_recruitWidget.data())));
    const uint32_t savedWindow = *At<uint32_t>(kRecruitWindow), savedTimer = *At<uint32_t>(kTimers),
                   savedPalette = *At<uint32_t>(kSystemPalette);
    *At<uint32_t>(kRecruitWindow) = uint32_t(uintptr_t(g_recruitWindowObject.data()));
    *At<uint32_t>(kTimers) = 0x7fffffff;  // no animation frame in main
    if (!savedPalette) *At<uint32_t>(kSystemPalette) = uint32_t(uintptr_t(g_systemPaletteObject.data()));
    f();
    *At<uint32_t>(kRecruitWindow) = savedWindow;
    *At<uint32_t>(kTimers) = savedTimer;
    *At<uint32_t>(kSystemPalette) = savedPalette;
}
// The dialog's steps on a constructed recruitUnit: update(1, -1), the creature choice, the slider or the maximum
// button, accept.
void DriveRecruit(uint8_t* e, const TownStep& s) {
    for (uint32_t off : {0xacu, 0xb0u, 0xb4u, 0xb8u}) nmtest::Put32(e + off, 0);
    ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e), 1, -1);
    auto send = [&](uint32_t codeX, uint32_t codeY) {
        std::array<uint32_t, 12> m{};
        m[0] = 0x200;
        m[1] = codeX;
        m[2] = codeY;
        ref::CallThis<int>(kRecruitMain, static_cast<void*>(e), static_cast<void*>(m.data()));
    };
    if (s.select) send(0xc, 0x21b);
    if (s.amount < 0) {
        send(0xd, 0x214);
    } else {
        nmtest::Put32(e + 0xb8, uint32_t(s.amount));
        ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e), 0, -1);
    }
    if (s.accept) send(0xd, 0x7802);
}
void RecruitInImage(uint8_t* t, const TownStep& s) {
    WithRecruitWindow([&] {
        std::vector<uint8_t> e(0x100, 0xcd);
        ref::CallThis<void>(kRecruitCtor, static_cast<void*>(e.data()), static_cast<void*>(t), s.arg, 1);
        DriveRecruit(e.data(), s);
    });
}

// The hero screen's replay.
constexpr ref::Addr kHeroView = {0x4e1a70, 0};             // fastcall heroView(id, noDismiss, faded, quick)
constexpr ref::Addr kHeroScreenCtor = {0x4de980, 0};       // thiscall THeroScreenWindow::THeroScreenWindow()
constexpr ref::Addr kSetWinText = {0x5ffff0, 0};           // fastcall setWinText(window, id)
constexpr ref::Addr kSetupHeroView = {0x4e1cc0, 0};        // thiscall THeroScreenWindow::setupHeroView()
constexpr ref::Addr kFizzleCenter = {0x4ac8a0, 0};         // thiscall advManager::fizzleCenter(x)
constexpr ref::Addr kTrimSounds = {0x41a140, 0};           // thiscall advManager::trimLoopingSounds(n)
constexpr ref::Addr kRemoveArtifact = {0x4e2e40, 0};       // thiscall hero::removeArtifact(long slot)
constexpr ref::Addr kRemoveBackpack = {0x4e2fc0, 0};       // thiscall hero::removeBackpackArtifact(short)
constexpr ref::Addr kEquipArtifact = {0x4e2c70, 0};        // thiscall hero::equipArtifact(const art&, slot)
constexpr ref::Addr kOfferAssembly = {0x4dc370, 0};        // thiscall hero::offerCombinationArtifactAssembly(slot)
constexpr ref::Addr kAddToBackpack = {0x4e3200, 0};        // thiscall hero::addToBackpack(const art&, slot)
constexpr ref::Addr kGiveArtifact = {0x4e32e0, 0};         // thiscall hero::giveArtifact(const art&, notify, check)
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};          // TTextResource* g_generalText (+0x20 the rows)
constexpr ref::Addr kHeroNormalDialog = {0x4f6c00, 0};     // fastcall normalDialog(text, type, 10 more)
constexpr ref::Addr kCurrentHeroPtr = {0x698b70, 0};       // hero* g_currentHero
std::vector<HeroStep> g_heroQueue;
int32_t g_heroMapKind = 2;
const void* g_heroScreenVtable[48] = {};
void __fastcall HeroScreenNop1(void*, void*, int) {}
// ADV-F35: heroView's fizzleCenter(0) (the dismissal's kill fade): advManager::fizzleCenter GOG 0x4acbb0's sound
// arm - with g_completeDrawEnabled set, launchSample("killfade.82M", -1, 3) - recorded as the image's sample; the
// fizzle itself (the pointer, completeDraw, fizzleForwardX) is the screen's. heroView pushes the constant 0.
void __fastcall HeroScreenFizzle(void*, void*, int whichSound) {
    if (*At<int32_t>(aiturn::kCompleteDrawOn) == 0 || whichSound != 0) return;
    aiturn::ImageLaunchSample("killfade.82M", -1, 3);
}
void __fastcall HeroScreenModal(void*, void*, int);
void* __fastcall FakeHeroScreen(void* self, void*) {
    for (const void*& slot : g_heroScreenVtable) slot = reinterpret_cast<const void*>(&HeroScreenNop1);
    g_heroScreenVtable[6] = reinterpret_cast<const void*>(&HeroScreenModal);  // doModal(fade)
    *static_cast<const void**>(self) = g_heroScreenVtable;
    return self;
}
void __fastcall NoSetWinText(void*, int) {}
void __fastcall NoSetupHeroView(void*, void*) {}
int32_t g_blacksmithChoice = 0;
void SetDialogReturn(int32_t v);
void __fastcall ServiceModal(void*, void*, int) { SetDialogReturn(g_blacksmithChoice); }
void __fastcall ServiceNop1(void*, void*, int) {}
void __fastcall ServiceNop3(void*, void*, int, int, int) {}
const void* g_serviceVtable[16] = {};
void* ServiceObject(void* self) {
    for (const void*& slot : g_serviceVtable) slot = reinterpret_cast<const void*>(&ServiceNop1);
    g_serviceVtable[5] = reinterpret_cast<const void*>(&ServiceNop3);  // drawWindow(update, from, to)
    g_serviceVtable[6] = reinterpret_cast<const void*>(&ServiceModal);  // doModal(fade)
    *static_cast<const void**>(self) = g_serviceVtable;
    return self;
}
void* __fastcall FakeService0(void* self, void*) { return ServiceObject(self); }
void* __fastcall FakeService2(void* self, void*, int, int) { return ServiceObject(self); }
void __fastcall ServiceNop2(void*, void*, int, int) {}
std::vector<uint8_t> g_townManager(0x400, 0);
// townManager::doTownTavern (branch coverage round 6) runs in the image: doTavern is the stand's, redrawTownScreen and
// the strips' drawIcons are no-ops, the new hero strip's constructor keeps the image's block (freed after the call),
// m_townWindow (+0x118) is a window of no-op slots (drawWindow, slot 5) and the garrison strip (+0x11c) a stand-in.
constexpr ref::Addr kDoTownTavern = {0x5d86b0, 0};    // thiscall townManager::doTownTavern()
constexpr uint32_t kDoTownTavernSize = 0x1d0;
constexpr ref::Addr kRedrawTownScreen0 = {0x5d5810, 0};  // thiscall townManager::redrawTownScreen()
constexpr ref::Addr kStripCtor = {0x5aa030, 0};       // thiscall strip::strip(11 arguments)
constexpr ref::Addr kStripDrawIcons = {0x5aa0c0, 0};  // thiscall strip::drawIcons(flag, type)
constexpr ref::Addr kOperatorDelete = {0x60b0f0, 0};  // cdecl operator delete(void*)
int g_townTaverns = 0;
void* __fastcall ImgStripCtor(void* self, void*, int, int, int, int, int, int, void*, void*, int, int, void*) {
    return self;
}
std::array<uint32_t, 40> g_savedTownCommand{};

void SetDialogReturn(int32_t v) {
    nmtest::Put32(reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(kWindowManager))) + 0x38, uint32_t(v));
}

// The strips, the hero commands, the shipyard, the hall, the portal, the castle gate.
constexpr ref::Addr kTownManagerPtr = {0x69954c, 0};    // townManager* g_townManager
constexpr ref::Addr kSetupExtraStuff = {0x5c37f0, 0};   // thiscall townManager::setupExtraStuff()
constexpr ref::Addr kSetupTown = {0x5c6c70, 0};         // thiscall townManager::setupTown(fade)
constexpr ref::Addr kNewStrips = {0x5c7210, 0};         // thiscall townManager::newStrips()
constexpr ref::Addr kUpdateShipyard = {0x5bf610, 0};    // thiscall town::updateShipyard()
constexpr ref::Addr kDoCommand = {0x5d5010, 0};         // thiscall townManager::doCommand(cmd, isGarrison, window)
constexpr ref::Addr kMoveToGarrison = {0x5d5550, 0};    // thiscall townManager::moveHeroToGarrison()
constexpr ref::Addr kMoveFromGarrison = {0x5d5620, 0};  // thiscall townManager::moveHeroFromGarrison()
constexpr ref::Addr kStripDraw = {0x5aa090, 0};         // thiscall strip::draw(creature)
constexpr ref::Addr kSplitCtor = {0x449460, 0};         // thiscall TSplitWindow::TSplitWindow(x, y, creature)
constexpr ref::Addr kGetBoatsBuilt = {0x4cca90, 0};     // thiscall game::getBoatsBuilt() -> int
constexpr ref::Addr kCreateBoat = {0x4baf10, 0};        // thiscall game::createBoat(x, y, z, owner, remote, type)
constexpr ref::Addr kHallClick = {0x5d34d0, 0};         // thiscall townManager::handleHallClick()
constexpr ref::Addr kBuildObj = {0x5d6e80, 0};          // thiscall townManager::buildObj(b)
constexpr ref::Addr kDoHall = {0x5d2bb0, 0};            // thiscall townManager::doHall()
constexpr ref::Addr kDoPortal = {0x5d2d50, 0};          // thiscall townManager::doPortalOfSummoning()
constexpr ref::Addr kExecDoDialog = {0x4b0770, 0};      // thiscall executive::doDialog(manager*)
constexpr ref::Addr kDoTownGate = {0x5d8880, 0};        // thiscall townManager::doTownGate()
constexpr ref::Addr kStartMouseThread = {0x577b10, 0};  // startMouseThread()
constexpr ref::Addr kStopMouseThread = {0x577b90, 0};   // stopMouseThread()
constexpr ref::Addr kSetCommandAndText = {0x5c7ba0, 0};  // thiscall townManager::setCommandAndText(message&)
constexpr ref::Addr kRedrawTownScreen = {0x5d5810, 0};  // thiscall townManager::redrawTownScreen()
std::vector<uint8_t> g_garrisonStrip(0x100, 0), g_heroStrip(0x100, 0), g_splitEntry(0x100, 0);
int32_t g_splitAmount = 0, g_splitReturn = 0x7802, g_gateIndex = -1;
std::vector<int32_t> g_gateList;
uint8_t* g_replayGame = nullptr;
// The portal's recruit dialog (doDialog's manager): the steps of the queue's Portal entry.
TownStep g_portalStep{TownStep::Portal};
void DriveRecruit(uint8_t* e, const TownStep& s);
void __fastcall ImgPortalDialog(void*, void*, uint8_t* unit) { DriveRecruit(unit, g_portalStep); }
// newStrips' state: the town's giveSpells(0) for a visitor with the mage guild (built or included).
void NewStripsState(uint8_t* t) {
    if (h3mtest::I32At(t + 0x10) != -1 && (t[0x158] & 1)) ref::CallThis<void>(kGiveSpells, static_cast<void*>(t), nullptr);
}
void __fastcall ImgNewStrips(uint8_t* manager, void*) {
    NewStripsState(reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(manager + 0x38))));
}
// setupTown's state: updateShipyard and newStrips.
void __fastcall ImgSetupTown(uint8_t* manager, void*, int) {
    uint8_t* t = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(manager + 0x38)));
    ref::CallThis<void>(kUpdateShipyard, static_cast<void*>(t));
    NewStripsState(t);
}
void __fastcall ImgBuildObj(uint8_t* manager, void*, int b) {
    uint8_t* t = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(manager + 0x38)));
    uint64_t included = 0;
    std::memcpy(&included, t + 0x158, 8);
    if (!(included & (uint64_t(1) << b))) ref::CallThis<int>(kBuildBuilding, static_cast<void*>(t), b, 1, 1);
}
// TSplitWindow: doModal sets the amount (+0x74) and the return.
void __fastcall SplitModal(void* self, void*, int) {
    nmtest::Put32(static_cast<uint8_t*>(self) + 0x74, uint32_t(g_splitAmount));
    SetDialogReturn(g_splitReturn);
}
const void* g_splitVtable[16] = {};
const void* g_splitEntryVtable[64] = {};
void* __fastcall FakeSplitWindow(void* self, void*, int, int, int) {
    for (const void*& slot : g_splitVtable) slot = reinterpret_cast<const void*>(&ServiceNop1);
    g_splitVtable[5] = reinterpret_cast<const void*>(&ServiceNop3);
    g_splitVtable[6] = reinterpret_cast<const void*>(&SplitModal);
    *static_cast<const void**>(self) = g_splitVtable;
    // The window's text entry (+0x68): its virtual calls do nothing.
    for (const void*& slot : g_splitEntryVtable) slot = reinterpret_cast<const void*>(&ServiceNop1);
    nmtest::Put32(g_splitEntry.data(), uint32_t(uintptr_t(g_splitEntryVtable)));
    nmtest::Put32(static_cast<uint8_t*>(self) + 0x68, uint32_t(uintptr_t(g_splitEntry.data())));
    return self;
}
// doTownGate's TTownGateWindow (a vtable for its virtual delete), its towns and the choice.
void* __fastcall ImgGateCtor(void* self, void*, int) {
    g_gateList.clear();
    return ServiceObject(self);
}
void __fastcall ImgTownGateAdd(void*, void*, int town) { g_gateList.push_back(town); }
int __fastcall ImgTownGateModal(void*, void*) {
    SetDialogReturn(g_gateIndex >= 0 && size_t(g_gateIndex) < g_gateList.size() ? g_gateList[size_t(g_gateIndex)] : -1);
    return 0;
}
void ImgNoMouseThread() {}

// processDeSelect's KINGDOM_OVERVIEW_ID: game::overview's window leaves through the scripted town's button
// (g_overviewReturnAction 2 and the town) or is closed (0).
constexpr ref::Addr kOverview = {0x51ed90, 0};            // thiscall game::overview()
constexpr ref::Addr kOverviewAction = {0x698610, 0};      // int g_overviewReturnAction
constexpr ref::Addr kOverviewExtra = {0x69878c, 0};       // int g_overviewReturnActionExtra
constexpr ref::Addr kFadeScreen = {0x603210, 0};          // thiscall heroWindowManager::fadeScreen(in, speed, x)
constexpr ref::Addr kTrimLoopingSounds = {0x41a140, 0};   // thiscall advManager::trimLoopingSounds(n)
int32_t g_overviewTown = -1;
void __fastcall ImgOverview(void*, void*) {
    *At<int32_t>(kOverviewAction) = g_overviewTown >= 0 ? 2 : 0;
    *At<int32_t>(kOverviewExtra) = g_overviewTown;
}

// game::viewArmy's TViewArmyWindow: doModal returns the scripted button.
constexpr ref::Addr kViewArmy = {0x4c6910, 0};       // thiscall game::viewArmy(group&, slot, hero*, town*, x, y,
                                                     // showDismiss, isQuickView)
constexpr ref::Addr kViewArmyCtor = {0x5f3ef0, 0};   // thiscall TViewArmyWindow::TViewArmyWindow(10 arguments)
constexpr ref::Addr kViewArmyModal = {0x5f4ba0, 0};  // thiscall TViewArmyWindow::doModal()
int32_t g_viewArmyChoice = 0x7801;
void* __fastcall FakeViewArmy(void* self, void*, void*, int, void*, void*, int, int, int, int, int, int) {
    return ServiceObject(self);
}
void __fastcall FakeViewArmyModal(void*, void*) { SetDialogReturn(g_viewArmyChoice); }
// The hero screen's army and artifact functions.
constexpr ref::Addr kArmySwap = {0x44aa30, 0};          // thiscall armyGroup::swap(srcIndex, dest*, destIndex)
constexpr ref::Addr kSplitArmy = {0x449b60, 0};         // thiscall armyGroup::splitArmy(src, dest*, destIndex, r1, r2)
constexpr ref::Addr kRotateLeft = {0x4dc020, 0};        // thiscall hero::rotateBackpackLeft()
constexpr ref::Addr kRotateRight = {0x4dc080, 0};       // thiscall hero::rotateBackpackRight()
constexpr ref::Addr kShowDisassemble = {0x4d9da0, 0};   // thiscall hero::showDisassembleArtifactDialog(id) -> int
constexpr ref::Addr kShowAssemble = {0x4d9f30, 0};      // thiscall hero::showAssembleArtifactDialog(id) -> int
constexpr ref::Addr kDisassemble = {0x4dc2e0, 0};       // thiscall hero::disassembleCombinationArtifact(slot)
constexpr ref::Addr kAssemble = {0x4dc1a0, 0};          // thiscall hero::assembleCombinationArtifact(combo, slot)

// The marketplace family: doMarket's windows are stand-ins whose doModal sends the session's messages to the window's
// own handler (on a stand-in object with the widgets the handlers touch) until a tab, which ends the window with the
// handler's m_dialogReturn (doMarket opens that window next); at the end of the session 0x7802 ends doMarket.
constexpr ref::Addr kDoMarketplace = {0x5ea3e0, 0};      // doMarketplace()
constexpr ref::Addr kDoMerchants = {0x5ea120, 0};        // doArtifactMerchants()
constexpr ref::Addr kDoFreelancersTown = {0x5ea2a0, 0};  // fastcall doFreelancersGuild(town*)
constexpr ref::Addr kPopupHandler = {0x41b120, 0};       // thiscall CAdvPopup::windowHandler(message&) -> int
constexpr ref::Addr kMarketWindowId = {0x6aab0c, 0};     // g_marketWindow
constexpr ref::Addr kMarketCtor[5] = {{0x5df9f0, 0}, {0x5e1ac0, 0}, {0x5e3b30, 0}, {0x5e5b30, 0}, {0x5e8080, 0}};
constexpr ref::Addr kMarketUpdate[5] = {{0x5eaae0, 0}, {0x5eb350, 0}, {0x5ebaa0, 0}, {0x5ec280, 0}, {0x5ec950, 0}};
constexpr ref::Addr kMarketHandler[5] = {{0x5ed3e0, 0}, {0x5ed950, 0}, {0x5edde0, 0}, {0x5ee360, 0}, {0x5eec90, 0}};
constexpr ref::Addr kMarketSlider[5] = {{0x5e1a00, 0}, {0x5e3a70, 0}, {0, 0}, {0, 0}, {0x5ea060, 0}};
const std::vector<std::array<int32_t, 2>>* g_marketActs = nullptr;
size_t g_marketAt = 0;
const void* g_marketVtable[16] = {};
const void* g_marketWidgetVtable[64] = {};
std::vector<uint8_t> g_marketWin(0x400, 0), g_marketWidget(0x400, 0);
int __fastcall ImgNoPopup(void*, void*, void*) { return 0; }
void __fastcall MarketModal(void* self, void*, int) {
    const int32_t window = *At<int32_t>(kMarketWindowId);
    for (const void*& slot : g_marketWidgetVtable) slot = reinterpret_cast<const void*>(&ServiceNop1);
    nmtest::Put32(g_marketWidget.data(), uint32_t(uintptr_t(g_marketWidgetVtable)));
    std::fill(g_marketWin.begin(), g_marketWin.end(), uint8_t(0));
    nmtest::Put32(g_marketWin.data(), uint32_t(uintptr_t(g_marketWidgetVtable)));
    for (uint32_t off : {0x60u, 0x84u}) nmtest::Put32(g_marketWin.data() + off, uint32_t(uintptr_t(g_marketWidget.data())));
    if (window == 1)  // the give window's recipients (doMarket's)
        std::memcpy(g_marketWin.data() + 0x60, static_cast<uint8_t*>(self) + 0x60, 4 * 8);
    uint8_t* win = g_marketWin.data();
    auto send = [&](uint32_t codeX, uint32_t codeY) {
        std::array<uint32_t, 12> m{};
        m[0] = 0x200;
        m[1] = codeX;
        m[2] = codeY;
        ref::CallThis<int>(kMarketHandler[window], static_cast<void*>(win), static_cast<void*>(m.data()));
    };
    SetDialogReturn(0x7802);
    for (; g_marketActs && g_marketAt < g_marketActs->size(); ++g_marketAt) {
        const int32_t kind = (*g_marketActs)[g_marketAt][0], value = (*g_marketActs)[g_marketAt][1];
        using H = h3::play::HumanTurn;
        if (kind == kMarketTab) {
            send(0xd, uint32_t(16 + value));
            ++g_marketAt;
            return;
        }
        if (kind == H::kMarketSlider) {
            ref::CallFast<void>(kMarketSlider[window], value, static_cast<void*>(win));
            continue;
        }
        if (kind == H::kMarketMaximum) send(0xd, 7);
        else if (kind == H::kMarketExecute) send(0xd, 5);
        else if (kind == H::kMarketArrow) send(0xd, value ? 0x83 : 0x82);
        else if (kind == H::kMarketGiven) {
            const uint32_t base[5] = {0x1c, 0x1c, 0x1c, 0x6b, 0x8b};
            send(0xc, base[window] + uint32_t(value));
        } else {
            const uint32_t base[5] = {0x3f, 0x46, 0x3f, 0x3f, 0x3f};
            send(0xc, base[window] + uint32_t(value));
        }
    }
    SetDialogReturn(0x7802);
}
void* __fastcall FakeMarketWindow(void* self, void*, int, int) {
    for (const void*& slot : g_marketVtable) slot = reinterpret_cast<const void*>(&ServiceNop1);
    g_marketVtable[5] = reinterpret_cast<const void*>(&ServiceNop3);
    g_marketVtable[6] = reinterpret_cast<const void*>(&MarketModal);
    *static_cast<const void**>(self) = g_marketVtable;
    return self;
}

int32_t g_bookTerrain = -2;  // SP-21: the image's TSpellbookWindow magicTerrain argument (-2: no book built)
void* __fastcall ImgSpellbookCtor(void* self, void*, void*, void*, int, int terrain) {
    g_bookTerrain = terrain;
    return self;
}
void* __fastcall ImgWindowCtor0(void* self, void*) { return self; }
void* __fastcall ImgWindowCtor1(void* self, void*, int) { return self; }
void __fastcall ImgWindowDtor(void*, void*) {}
int __fastcall ImgSpellbookModal(void*, void*, int) {
    SetDialogReturn(g_spellWindows.spell);
    return 0;
}
int __fastcall ImgDoorModal(void*, void*, int) {
    uint8_t* adv = aiturn::ImageAdv();
    if (g_spellWindows.hovered) {
        nmtest::Put32(adv + 0xec, uint32_t(g_spellWindows.hoverX));
        nmtest::Put32(adv + 0xf0, uint32_t(g_spellWindows.hoverY));
    }
    SetDialogReturn(g_doorReturn);
    return 0;
}
void __fastcall ImgGateAddTown(void*, void*, int town) { g_gateTowns.push_back(town); }
int __fastcall ImgGateModal(void*, void*) {
    const int32_t i = g_spellWindows.townIndex;
    SetDialogReturn(i >= 0 && size_t(i) < g_gateTowns.size() ? g_gateTowns[size_t(i)] : -1);
    return 0;
}
void __fastcall ImgViewWorld(void* adv, void*, int, int) {
    ref::CallThis<void>(kDemobilizeHero, adv, 0, 1);
}
void __fastcall ImgProcessMessage() {}
void __fastcall ImgMouseCoords(void*, void*, int32_t* x, int32_t* y) { *x = *y = 0; }
int __fastcall ImgProcessHover(void*, void*, int, int) { return 1; }
std::vector<uint8_t> g_sample(0x100, 0);
// getBuildingName in showBuildingRewards: the image's text tables are not loaded in the stand; the names come from our
// texts (the game's own files).
const h3::game::GameTexts* g_texts = nullptr;
const char* __fastcall ImgBuildingName(int townType, int building) {
    return g_texts ? h3::ui::screens::BuildingName(*g_texts, townType, building) : "";
}
constexpr ref::Addr kShowBuildingRewards = {0x5c0620, 0};  // showBuildingRewards(town*, vector&)
constexpr ref::Addr kGetBuildingName = {0x460cc0, 0};      // fastcall getBuildingName(type, building)
// The adventure window stand-in's vtable: drawWindow (slot 5, three arguments) and the others as no-ops.
const void* g_windowVtable[16] = {};

}  // namespace

void AddPatches(aiturn::Patches& p) {
    p.Add(kDoTownTavern, kRedrawTownScreen0, 0, kDoTownTavernSize, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Add(kDoTownTavern, kStripCtor, 0, kDoTownTavernSize, reinterpret_cast<const void*>(&ImgStripCtor));
    p.Add(kDoTownTavern, kStripDrawIcons, 0, 0x160, reinterpret_cast<const void*>(&aiturn::Nop2));
    p.Add(kDoTownTavern, kStripDrawIcons, 0x160, kDoTownTavernSize, reinterpret_cast<const void*>(&aiturn::Nop2));
    // Not here: mouseManager::setPointer and showPointer (the visit stand patches them; a second entry patch of a
    // function would be undone in the wrong order and leave it patched).
    p.Entry(kRollover, reinterpret_cast<const void*>(&aiturn::Nop1));
    // The local human's turn timer (CTurnDuration::clear / start: the clock, read later by other tests' stands).
    p.Entry(ref::Addr{0x558100, 0}, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Entry(ref::Addr{0x558130, 0}, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Entry(kSaveGame, reinterpret_cast<const void*>(&ImgSaveGame));
    p.Entry(kStartMp3, reinterpret_cast<const void*>(&aiturn::Nop3));
    p.Entry(kComputerScreen, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Entry(kFlush, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Entry(kInitialOrigin, reinterpret_cast<const void*>(&aiturn::Nop0));
    // L2B-B02: checkDimNextHeroBut's calls (doAdvCommand's checkDimHero after a walk, doNewTurn's end) and its inline
    // copy in processSearch's checkDimHero (a human's dig: widgetClearStatus / widgetSetStatus(11, 0x4008) at
    // +0x578 / +0x589) logged with the host calls (ours: HumanTurn::heroDimmed, TurnHooks::nextHeroButton).
    p.Entry(kDimNextHero, reinterpret_cast<const void*>(&ImgDimNextHero));
    p.Add(kProcessSearch, kWidgetClearStatus, kDigDimClear, kDigDimClear + 5, reinterpret_cast<const void*>(&ImgDigUndim));
    p.Add(kProcessSearch, kWidgetSetStatus, kDigDimSet, kDigDimSet + 5, reinterpret_cast<const void*>(&ImgDigDim));
    // cancelComputerScreen (inlined at the end of nextPlayer) takes four of the adventure window's widgets.
    // doAdvCommand's walk and doEvent: the input, the sounds, the quest log button, the hover.
    p.Entry(kProcessMessage, reinterpret_cast<const void*>(&ImgProcessMessage));
    p.Entry(kGetEvent, reinterpret_cast<const void*>(&ImgGetEvent));
    p.Entry(kEventSound, reinterpret_cast<const void*>(&aiturn::Nop2));
    p.Entry(kQuestLogButton, reinterpret_cast<const void*>(&aiturn::Nop1));
    p.Entry(kResumeStream, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Entry(kMouseCoords, reinterpret_cast<const void*>(&ImgMouseCoords));
    p.Entry(kProcessHover, reinterpret_cast<const void*>(&ImgProcessHover));
    p.Add(kShowBuildingRewards, kGetBuildingName, 0, 0x1da, reinterpret_cast<const void*>(&ImgBuildingName));
    for (uint32_t from : {0x890u, 0x8a8u, 0x8c0u, 0x8d8u})
        p.Add(kNextPlayer, kGetWidget, from, from + 0x18, reinterpret_cast<const void*>(&ImgGetWidget));
    p.Add(kNextPlayer, kWaitForPlayer, 0x7c0, 0x8a0, reinterpret_cast<const void*>(&ImgWaitForPlayer));
    p.Add(kProcessDeSelect, kNextPlayer, 0, 0x5e5, reinterpret_cast<const void*>(&ImgEndTurn));
    p.Add(kProcessDeSelect, kOverview, 0, 0x641, reinterpret_cast<const void*>(&ImgOverview));
    p.Add(kProcessDeSelect, kTrimLoopingSounds, 0, 0x641, reinterpret_cast<const void*>(&aiturn::Nop1));
    p.Add(kProcessDeSelect, kFadeScreen, 0, 0x641, reinterpret_cast<const void*>(&aiturn::Nop3));
    p.Add(kCheckCastSpell, kSpellbookCtor, 0, 0x192, reinterpret_cast<const void*>(&ImgSpellbookCtor));
    p.Add(kCheckCastSpell, kDoModal, 0, 0x192, reinterpret_cast<const void*>(&ImgSpellbookModal));
    p.Add(kCheckCastSpell, kSpellbookDtor, 0, 0x192, reinterpret_cast<const void*>(&ImgWindowDtor));
    p.Add(kCastSpell, kViewWorld, 0, 0x404, reinterpret_cast<const void*>(&ImgViewWorld));
    // View Air's and View Earth's two calls: a CallPatch takes the first call left in the range.
    p.Add(kCastSpell, kViewWorld, 0, 0x404, reinterpret_cast<const void*>(&ImgViewWorld));
    p.Add(kDimensionDoor, kDoorCtor, 0, 0x2c6, reinterpret_cast<const void*>(&ImgWindowCtor0));
    p.Add(kDimensionDoor, kDoModal, 0, 0x2c6, reinterpret_cast<const void*>(&ImgDoorModal));
    p.Add(kDimensionDoor, kDoorDtor, 0, 0x2c6, reinterpret_cast<const void*>(&ImgWindowDtor));
    // Scuttle Boat's window: as Dimension Door's (the hovered cell and the return).
    p.Add(kSkuttleBoat, kSkuttleCtor, 0, 0x29d, reinterpret_cast<const void*>(&ImgWindowCtor0));
    p.Add(kSkuttleBoat, kDoModal, 0, 0x29d, reinterpret_cast<const void*>(&ImgDoorModal));
    p.Add(kSkuttleBoat, kSkuttleDtor, 0, 0x29d, reinterpret_cast<const void*>(&ImgWindowDtor));
    p.Add(kTownGate, kGateCtor, 0, 0x5c8, reinterpret_cast<const void*>(&ImgWindowCtor1));
    p.Add(kTownGate, kGateAddTown, 0, 0x5c8, reinterpret_cast<const void*>(&ImgGateAddTown));
    p.Add(kTownGate, kGateModal, 0, 0x5c8, reinterpret_cast<const void*>(&ImgGateModal));
    p.Add(kTownGate, kGateDtor, 0, 0x5c8, reinterpret_cast<const void*>(&ImgWindowDtor));
    // The town screen's windows: the mage guild's and the blacksmith's stand-ins (doModal sets the choice), the
    // resource displays.
    p.Entry(kMageGuildCtor, reinterpret_cast<const void*>(&FakeService0));
    p.Entry(kSetupMage, reinterpret_cast<const void*>(&ServiceNop1));
    p.Entry(kResourceDisplayCtor, reinterpret_cast<const void*>(&FakeService2));
    p.Entry(kResourceDisplayUpdate, reinterpret_cast<const void*>(&ServiceNop2));
    p.Entry(kBlacksmithCtor, reinterpret_cast<const void*>(&FakeService2));
    p.Entry(kHeroWindowBroadcast, reinterpret_cast<const void*>(&NoHeroWindowBroadcast));
    // The strips (the drawing), newStrips (its state only), the split window; handleHallClick's buildObj and doHall;
    // the portal's dialog; doTownGate's window, the mouse thread, setupTown (its state only), setCommandAndText and
    // redrawTownScreen.
    for (int k = 0; k < 5; ++k) {
        p.Entry(kMarketCtor[k], reinterpret_cast<const void*>(&FakeMarketWindow));
        p.Entry(kMarketUpdate[k], reinterpret_cast<const void*>(&ServiceNop1));
    }
    p.Entry(kPopupHandler, reinterpret_cast<const void*>(&ImgNoPopup));
    p.Entry(kViewArmyCtor, reinterpret_cast<const void*>(&FakeViewArmy));
    p.Entry(kViewArmyModal, reinterpret_cast<const void*>(&FakeViewArmyModal));
    p.Entry(kStripDraw, reinterpret_cast<const void*>(&ServiceNop1));
    p.Entry(kNewStrips, reinterpret_cast<const void*>(&ImgNewStrips));
    p.Entry(kSplitCtor, reinterpret_cast<const void*>(&FakeSplitWindow));
    p.Add(kHallClick, kBuildObj, 0, 0x168, reinterpret_cast<const void*>(&ImgBuildObj));
    p.Add(kHallClick, kDoHall, 0, 0x168, reinterpret_cast<const void*>(&aiturn::Nop0));
    p.Add(kDoPortal, kExecDoDialog, 0, 0xef, reinterpret_cast<const void*>(&ImgPortalDialog));
    p.Add(kDoTownGate, kGateCtor, 0, 0x261, reinterpret_cast<const void*>(&ImgGateCtor));
    p.Add(kDoTownGate, kGateAddTown, 0, 0x261, reinterpret_cast<const void*>(&ImgTownGateAdd));
    p.Add(kDoTownGate, kGateModal, 0, 0x261, reinterpret_cast<const void*>(&ImgTownGateModal));
    p.Add(kDoTownGate, kSetWinText, 0, 0x261, reinterpret_cast<const void*>(&NoSetWinText));
    p.Add(kDoTownGate, kStartMouseThread, 0, 0x261, reinterpret_cast<const void*>(&ImgNoMouseThread));
    p.Add(kDoTownGate, kStopMouseThread, 0, 0x261, reinterpret_cast<const void*>(&ImgNoMouseThread));
    p.Add(kDoTownGate, kSetupTown, 0, 0x261, reinterpret_cast<const void*>(&ImgSetupTown));
    p.Add(kDoTownGate, kSetCommandAndText, 0, 0x261, reinterpret_cast<const void*>(&ServiceNop1));
    p.Add(kDoTownGate, kRedrawTownScreen, 0, 0x261, reinterpret_cast<const void*>(&aiturn::Nop0));
    // heroView's window: a stand-in whose doModal replays the clicks; setWinText, setupHeroView, the fizzle (its sound
    // recorded), the looping sounds.
    p.Add(kHeroView, kHeroScreenCtor, 0, 0x24f, reinterpret_cast<const void*>(&FakeHeroScreen));
    p.Add(kHeroView, kSetWinText, 0, 0x24f, reinterpret_cast<const void*>(&NoSetWinText));
    p.Add(kHeroView, kSetupHeroView, 0, 0x24f, reinterpret_cast<const void*>(&NoSetupHeroView));
    p.Add(kHeroView, kFizzleCenter, 0, 0x24f, reinterpret_cast<const void*>(&HeroScreenFizzle));
    p.Add(kHeroView, kTrimSounds, 0, 0x24f, reinterpret_cast<const void*>(&HeroScreenNop1));
}

void SetTownQueue(std::vector<TownStep> steps) { g_townQueue = std::move(steps); }
void SetHeroQueue(std::vector<HeroStep> steps, int32_t mapKind, uint8_t* g) {
    g_heroQueue = std::move(steps);
    g_heroMapKind = mapKind;
    g_replayGame = g;
}

namespace {
void __fastcall HeroScreenModal(void*, void*, int) {
    uint8_t* h = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(kCurrentHeroPtr)));
    std::array<int32_t, 2> dragged{-1, -1};
    auto body = [h](int32_t s) { return h + 0x12d + 8 * size_t(s); };
    auto pack = [h](int32_t i) { return h + 0x1d4 + 8 * size_t(i); };
    bool dismissed = false;
    for (const HeroStep& s : g_heroQueue) {
        switch (s.kind) {
        case HeroStep::TakeBody:
            std::memcpy(dragged.data(), body(s.arg), 8);
            ref::CallThis<void>(kRemoveArtifact, static_cast<void*>(h), s.arg);
            break;
        case HeroStep::TakeBackpack:
            std::memcpy(dragged.data(), pack(s.arg), 8);
            ref::CallThis<void>(kRemoveBackpack, static_cast<void*>(h), s.arg);
            break;
        case HeroStep::PutBody: {
            std::array<int32_t, 2> old{};
            std::memcpy(old.data(), body(s.arg), 8);
            if (old[0] != -1) ref::CallThis<void>(kRemoveArtifact, static_cast<void*>(h), s.arg);
            ref::CallThis<uint8_t>(kEquipArtifact, static_cast<void*>(h), static_cast<void*>(dragged.data()), s.arg);
            if (g_heroMapKind >= 2) ref::CallThis<void>(kOfferAssembly, static_cast<void*>(h), s.arg);
            dragged = old[0] != -1 ? old : std::array<int32_t, 2>{-1, -1};
            break;
        }
        case HeroStep::PutBackpack:
            ref::CallThis<uint8_t>(kAddToBackpack, static_cast<void*>(h), static_cast<void*>(dragged.data()), s.arg);
            dragged = {-1, -1};
            break;
        case HeroStep::Dismiss: {
            const uint8_t* text = reinterpret_cast<const uint8_t*>(uintptr_t(*At<uint32_t>(kGeneralText)));
            const char* const* rows = reinterpret_cast<const char* const*>(uintptr_t(h3mtest::U32At(text + 0x20)));
            ref::CallFast<void>(kHeroNormalDialog, rows[23], 2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0);
            const uint8_t* wm = reinterpret_cast<const uint8_t*>(uintptr_t(*At<uint32_t>(kWindowManager)));
            dismissed = h3mtest::I32At(wm + 0x38) == 0x7805;
            break;
        }
        case HeroStep::ArmyMove: {
            // The window handler's army slot arm: split (shift and an empty slot or the same creature), merge, swap.
            uint8_t* army = h + 0x91;
            auto type = [army](int32_t k) { return h3mtest::I32At(army + 4 * size_t(k)); };
            auto count = [army](int32_t k) { return army + 0x1c + 4 * size_t(k); };
            const int32_t sel = s.arg, slot = s.arg2;
            if (s.shift && (type(slot) == -1 || type(slot) == type(sel))) {
                g_splitAmount = s.amount;
                g_splitReturn = s.accept ? 0x7802 : 0x7801;
                ref::CallThis<void>(kSplitArmy, static_cast<void*>(army), sel, static_cast<void*>(army), slot, 0, 0);
            } else if (type(slot) == type(sel)) {
                nmtest::Put32(count(slot), uint32_t(h3mtest::I32At(count(slot)) + h3mtest::I32At(count(sel))));
                nmtest::Put32(count(sel), 0);
                nmtest::Put32(army + 4 * size_t(sel), uint32_t(-1));
            } else {
                ref::CallThis<void>(kArmySwap, static_cast<void*>(army), slot, static_cast<void*>(army), sel);
            }
            break;
        }
        case HeroStep::ArmyView: {
            uint8_t* army = h + 0x91;
            int armies = 0;
            for (int k = 0; k < 7; ++k) armies += h3mtest::I32At(army + 4 * size_t(k)) != -1;
            g_viewArmyChoice = s.arg2;
            ref::CallThis<void>(kViewArmy, static_cast<void*>(g_replayGame), static_cast<void*>(army), s.arg,
                                static_cast<void*>(h), nullptr, 0x77, 0x14, int(armies > 1), 0);
            break;
        }
        case HeroStep::Formation:
            h[0x48] = s.arg == 0x7a ? uint8_t(h[0x48] & ~1) : s.arg == 0x7c ? uint8_t(h[0x48] | 1) : uint8_t(h[0x48] ^ 2);
            break;
        case HeroStep::Rotate:
            ref::CallThis<void>(s.arg ? kRotateRight : kRotateLeft, static_cast<void*>(h));
            break;
        case HeroStep::RightClick: {
            const int32_t id = h3mtest::I32At(body(s.arg));
            if (s.arg2 == 0) {
                if (ref::CallThis<int>(kShowDisassemble, static_cast<void*>(h), id) == 0x7805)
                    ref::CallThis<void>(kDisassemble, static_cast<void*>(h), s.arg);
            } else if (ref::CallThis<int>(kShowAssemble, static_cast<void*>(h), id) == 0x7805) {
                ref::CallThis<uint8_t>(kAssemble, static_cast<void*>(h), s.arg3, s.arg);
            }
            break;
        }
        }
    }
    // The window's destructor: the dragged artifact back to the hero.
    if (dragged[0] != -1) ref::CallThis<uint8_t>(kGiveArtifact, static_cast<void*>(h), static_cast<void*>(dragged.data()), 0, 0);
    SetDialogReturn(dismissed ? 0x81 : 0x7801);
}

}  // namespace

void ImageViewHero() {
    uint8_t* adv = aiturn::ImageAdv();
    nmtest::Put32(adv + 0x40, 2);  // ADV_COMMAND_VIEW_HERO
    uint32_t trigger = 0;
    ref::CallThis<void*>(kDoAdvCommand, static_cast<void*>(adv), &trigger);
}
int32_t ImageWatchPlayer() { return *At<int32_t>(kCurWatchPlayer); }

// Enters town::view(int) GOG 0x5be210 at `at`, right after its callManager (the town screen's loop): the stack as its
// first instructions leave it (the argument, the return address, the caller's ESI) and ESI = 1. It ends with RET 4.
constexpr uint32_t kTownViewAfterScreen = 0x50;
__declspec(naked) void __cdecl TownViewTail(uint32_t /*at*/) {
    __asm {
        push ebx
        push esi
        push edi
        mov eax, [esp + 16]
        push 0
        push offset ended
        push esi
        mov esi, 1
        jmp eax
    ended:
        pop edi
        pop esi
        pop ebx
        ret
    }
}

void ImageTownScreen(uint8_t* g, int32_t town, std::vector<h3::game::EndGameDialog>& dialogs, std::mt19937* script) {
    uint8_t* t = aiturn::ImageTown(g, size_t(town));
    auto heroPtr = [g](int32_t id) -> void* { return id < 0 ? nullptr : nmtest::HeroAt(g, id); };
    auto visitor = [&t] { return h3mtest::I32At(t + 0x10); };
    auto garrison = [&t] { return h3mtest::I32At(t + 0x0c); };
    const int32_t current = *At<int32_t>(nmtest::nm::kCurrentPlayer);
    // The town manager stand-in (g_townManager while the screen runs): +0x38 the town, the strips.
    uint8_t* manager = g_townManager.data();
    const uint32_t savedManager = *At<uint32_t>(kTownManagerPtr);
    *At<uint32_t>(kTownManagerPtr) = uint32_t(uintptr_t(manager));
    nmtest::Put32(manager + 0x38, uint32_t(uintptr_t(t)));
    g_replayGame = g;
    auto generalRow = [](size_t row) {
        const uint8_t* text = reinterpret_cast<const uint8_t*>(uintptr_t(*At<uint32_t>(kGeneralText)));
        return reinterpret_cast<const char* const*>(uintptr_t(h3mtest::U32At(text + 0x20)))[row];
    };
    const bool trace = std::getenv("H3_MAP_TRACE") != nullptr;
    for (const TownStep& s : g_townQueue) {
        if (trace) std::fprintf(stderr, "  town step %d: %d\n", int(s.kind), s.arg);
        switch (s.kind) {
        case TownStep::Open:
            ref::CallThis<void>(kSetupExtraStuff, static_cast<void*>(manager));
            ImgSetupTown(manager, nullptr, 1);
            for (const int32_t id : {garrison(), visitor()})
                if (id != -1) ref::CallThis<void>(kApplySpecial, static_cast<void*>(t), heroPtr(id));
            break;
        case TownStep::Build: {
            std::array<int32_t, 7> types{}, amounts{};
            const int n = ref::CallThis<int16_t>(kTownCostList, static_cast<void*>(t), s.arg,
                                                 static_cast<void*>(types.data()), static_cast<void*>(amounts.data()));
            uint8_t* pe = nmtest::PlayerAt(g, current);
            for (int i = 0; i < n; ++i)
                nmtest::Put32(pe + 0x9c + 4 * types[size_t(i)],
                              uint32_t(h3mtest::I32At(pe + 0x9c + 4 * types[size_t(i)]) - amounts[size_t(i)]));
            ref::CallThis<int>(kBuildBuilding, static_cast<void*>(t), s.arg, 1, 1);
            break;
        }
        case TownStep::Hire: {
            // townManager::doTownTavern itself: doTavern (the stand's), town::hire for getLocalPlayerGamePos, the new
            // hero strip, the visitor's special buildings.
            static uint32_t fakeVtable[32], fakeWindow[16], fakeStrip[32];
            for (uint32_t& e : fakeVtable) e = uint32_t(uintptr_t(&aiturn::Nop3));
            fakeWindow[0] = uint32_t(uintptr_t(fakeVtable));
            const uint32_t saved[3] = {h3mtest::U32At(manager + 0x118), h3mtest::U32At(manager + 0x11c),
                                       h3mtest::U32At(manager + 0x120)};
            nmtest::Put32(manager + 0x118, uint32_t(uintptr_t(fakeWindow)));
            nmtest::Put32(manager + 0x11c, uint32_t(uintptr_t(fakeStrip)));
            nmtest::Put32(manager + 0x120, 0);
            {
                // cov19: the tavern step finds the previous hero strip still there (a visitor moved into the garrison
                // leaves its strip): a purchase deletes it first (GOG 0x5d832c..0x5d8339; strip's destructor is the
                // empty 0x5bc690). An image block of the strip's size; without a purchase it stays the stand's.
                // (Purchases are rare in the sample: one in a run.)
                constexpr ref::Addr kImageNew = {0x617492, 0x616532};  // cdecl operator new(size)
                void* old = ref::CallCdecl<void*>(kImageNew, 0x78u);
                std::memset(old, 0, 0x78);
                nmtest::Put32(manager + 0x120, uint32_t(uintptr_t(old)));
            }
            ref::CallThis<void>(kDoTownTavern, static_cast<void*>(manager));
            ++g_townTaverns;
            if (const uint32_t made = h3mtest::U32At(manager + 0x120))
                ref::CallCdecl<void>(kOperatorDelete, reinterpret_cast<void*>(uintptr_t(made)));
            nmtest::Put32(manager + 0x118, saved[0]);
            nmtest::Put32(manager + 0x11c, saved[1]);
            nmtest::Put32(manager + 0x120, saved[2]);
            break;
        }
        case TownStep::Spellbook:
            nmtest::Put32(manager + 0x140, 0);
            nmtest::Put32(manager + 0x1b0, 0);
            ref::CallThis<void>(kMageGuildClick, static_cast<void*>(manager));
            ref::CallThis<void>(kGiveSpells, static_cast<void*>(t), nullptr);
            break;
        case TownStep::Blacksmith: {
            const size_t before = dialogs.size();
            const std::optional<std::mt19937> stream = script ? std::optional<std::mt19937>(*script) : std::nullopt;
            g_blacksmithChoice = s.arg ? 0x7802 : 0x7801;
            ref::CallFast<void>(kDoBlacksmith, visitor(), int32_t(t[0x04]));
            dialogs.resize(before);
            if (stream) *script = *stream;
            break;
        }
        case TownStep::Recruit:
            RecruitInImage(t, s);
            break;
        case TownStep::Strip:
        case TownStep::ViewArmy: {
            // newStrips' strips: the garrison's (the garrison hero's army, else the town's; the town's owner; position
            // 0) and the visitor's (its army and owner; position 1), each with its hero (+0x74); doCommand on the
            // selected source and destination (the creature's window: the destination's).
            const int32_t gh = garrison(), vh = visitor();
            uint8_t* gs = g_garrisonStrip.data();
            uint8_t* hs = g_heroStrip.data();
            nmtest::Put32(gs + 0x28, uint32_t(int32_t(int8_t(t[0x01]))));
            nmtest::Put32(gs + 0x6c, uint32_t(uintptr_t(gh >= 0 ? nmtest::HeroAt(g, gh) + 0x91 : t + 0xe0)));
            nmtest::Put32(hs + 0x28, uint32_t(vh >= 0 ? int32_t(int8_t(nmtest::HeroAt(g, vh)[0x22])) : -1));
            nmtest::Put32(hs + 0x6c, uint32_t(uintptr_t(vh >= 0 ? nmtest::HeroAt(g, vh) + 0x91 : nullptr)));
            nmtest::Put32(gs + 0x74, uint32_t(uintptr_t(gh >= 0 ? nmtest::HeroAt(g, gh) : nullptr)));
            nmtest::Put32(hs + 0x74, uint32_t(uintptr_t(vh >= 0 ? nmtest::HeroAt(g, vh) : nullptr)));
            nmtest::Put32(gs + 0x24, 0);
            nmtest::Put32(hs + 0x24, 1);
            nmtest::Put32(manager + 0x11c, uint32_t(uintptr_t(gs)));
            nmtest::Put32(manager + 0x120, uint32_t(uintptr_t(hs)));
            nmtest::Put32(manager + 0x12c, uint32_t(uintptr_t(s.srcHero ? hs : gs)));
            nmtest::Put32(manager + 0x130, uint32_t(s.srcIndex));
            nmtest::Put32(manager + 0x134, uint32_t(uintptr_t(s.destHero ? hs : gs)));
            nmtest::Put32(manager + 0x138, uint32_t(s.destIndex));
            g_splitAmount = s.amount;
            g_splitReturn = s.accept ? 0x7802 : 0x7801;
            g_viewArmyChoice = s.arg;
            ref::CallThis<void>(kDoCommand, static_cast<void*>(manager), s.kind == TownStep::ViewArmy ? 1 : s.arg, 0,
                                nullptr);
            break;
        }
        case TownStep::HeroCommand:
            // The strips are deleted and rebuilt (newStrips: its state only).
            for (uint32_t off : {0x11cu, 0x120u, 0x12cu, 0x134u}) nmtest::Put32(manager + off, 0);
            ref::CallThis<void>(kDoCommand, static_cast<void*>(manager), s.arg, 0, nullptr);
            break;
        case TownStep::Shipyard:
            // townManager::main's DOCK_ID arm without its windows: getBoatsBuilt, the message, the purchase.
            if (ref::CallThis<int>(kGetBoatsBuilt, static_cast<void*>(g)) >= 0x40) {
                ref::CallFast<void>(kHeroNormalDialog, generalRow(52), 1, 208, 40, -1, 0, -1, 0, -1, 0, -1, 0);
            } else if (s.arg) {
                const int32_t local = *At<int32_t>(kLocalGamePos);
                if (ref::CallThis<int>(kCreateBoat, static_cast<void*>(g), int32_t(t[0x08]), int32_t(t[0x09]),
                                       int32_t(t[0x07]), local, 0, 1) != -1) {
                    ImgBuildObj(manager, nullptr, 20);
                    uint8_t* pe = nmtest::PlayerAt(g, local);
                    nmtest::Put32(pe + 0x9c + 4 * 6, uint32_t(h3mtest::I32At(pe + 0x9c + 4 * 6) - 1000));
                    nmtest::Put32(pe + 0x9c, uint32_t(h3mtest::I32At(pe + 0x9c) - 10));
                }
            }
            break;
        case TownStep::Hall:
            ref::CallThis<void>(kHallClick, static_cast<void*>(manager));
            break;
        case TownStep::Market:
            g_marketActs = &s.market;
            g_marketAt = 0;
            if (s.arg == h3::play::HumanTurn::kTownMarketplace) ref::CallCdecl<void>(kDoMarketplace);
            else if (s.arg == h3::play::HumanTurn::kTownMerchants) ref::CallCdecl<void>(kDoMerchants);
            else ref::CallFast<void>(kDoFreelancersTown, static_cast<void*>(t));
            g_marketActs = nullptr;
            break;
        case TownStep::Portal:
            g_portalStep = s;
            WithRecruitWindow([&] { ref::CallThis<void>(kDoPortal, static_cast<void*>(manager)); });
            break;
        case TownStep::Gate:
            g_gateIndex = s.arg;
            if (visitor() == -1) {
                ref::CallFast<void>(kHeroNormalDialog, generalRow(127), 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0);
            } else {
                ref::CallThis<void>(kDoTownGate, static_cast<void*>(manager));
                t = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(manager + 0x38)));
            }
            break;
        case TownStep::Close: {
            // town::view's own end (the visitor of the watched player becomes the context): run in the image, since
            // SoD_SP's LoHook 0x5be69a stands in it.
            TownViewTail(uint32_t(kTownView) + kTownViewAfterScreen);
            break;
        }
        }
    }
    *At<uint32_t>(kTownManagerPtr) = savedManager;
}

LONG CALLBACK TraceFault(EXCEPTION_POINTERS* e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code == 0xC00000FD || code == 0xC0000005 || code == 0xC0000409) {
        char buf[96];
        const int n = wsprintfA(buf, "[fault %08lx at %08lx]\r\n", code, uintptr_t(e->ExceptionRecord->ExceptionAddress));
        DWORD w = 0;
        WriteFile(GetStdHandle(STD_ERROR_HANDLE), buf, DWORD(n), &w, nullptr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

Globals::Globals() {
    if (std::getenv("H3_MAP_TRACE")) AddVectoredExceptionHandler(1, &TraceFault);
    savedSound = *At<uint32_t>(kSoundManager);
    *At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(sound.data()));
    uint8_t* adv = aiturn::ImageAdv();
    savedWindow = h3mtest::U32At(adv + 0x44);
    if (!savedWindow) {
        for (const void*& slot : g_windowVtable) slot = reinterpret_cast<const void*>(&aiturn::Nop3);
        nmtest::Put32(window.data(), uint32_t(uintptr_t(g_windowVtable)));
        nmtest::Put32(adv + 0x44, uint32_t(uintptr_t(window.data())));
    }
    // The walk samples (doAdvCommand clears a sample's looping flag): stand-ins.
    for (int k = 0; k < 11; ++k) {
        savedSamples[size_t(k)] = h3mtest::U32At(adv + 0x360 + 4 * k);
        nmtest::Put32(adv + 0x360 + 4 * k, uint32_t(uintptr_t(g_sample.data())));
    }
    // showRoute's arrows (m_routeArray: two levels of at most 256 x 256 words).
    savedRoute = h3mtest::U32At(adv + 0x48);
    nmtest::Put32(adv + 0x48, uint32_t(uintptr_t(route.data())));
    savedShowRoute = *At<int32_t>(kShowRouteOption);
    savedReminder = *At<int32_t>(kMoveReminder);
    savedLocal = *At<int32_t>(kLocalGamePos);
    // g_townCommand (the town screen's formats): "%s" where the stand left none (a NULL format kills sprintf).
    static const char kFormat[] = "%s";
    for (size_t k = 0; k < g_savedTownCommand.size(); ++k) {
        g_savedTownCommand[k] = At<uint32_t>(kTownCommand)[k];
        if (!g_savedTownCommand[k]) At<uint32_t>(kTownCommand)[k] = uint32_t(uintptr_t(kFormat));
    }
    savedPalette = *At<uint32_t>(kPlayerPalette);
    savedPalette24 = *At<uint32_t>(kPlayerPalette24);
    if (!savedPalette) *At<uint32_t>(kPlayerPalette) = uint32_t(uintptr_t(palette.data() + 0x400));
    if (!savedPalette24) *At<uint32_t>(kPlayerPalette24) = uint32_t(uintptr_t(palette24.data() + 0x400));
    savedAutosave = *At<int32_t>(kAutosave);
    savedBlackout = *At<int32_t>(kBlackoutPlayer);
    savedHumans = *At<int32_t>(kNumHumans);
    *At<int32_t>(kAutosave) = 0;
    *At<int32_t>(kBlackoutPlayer) = 0;
    g_autosaves = 0;
    g_autosaveCountdowns.clear();
    g_autosaveHeroes.clear();
}

Globals::~Globals() {
    *At<uint32_t>(kSoundManager) = savedSound;
    nmtest::Put32(aiturn::ImageAdv() + 0x44, savedWindow);
    for (int k = 0; k < 11; ++k) nmtest::Put32(aiturn::ImageAdv() + 0x360 + 4 * k, savedSamples[size_t(k)]);
    nmtest::Put32(aiturn::ImageAdv() + 0x48, savedRoute);
    *At<int32_t>(kShowRouteOption) = savedShowRoute;
    *At<int32_t>(kMoveReminder) = savedReminder;
    *At<int32_t>(kLocalGamePos) = savedLocal;
    for (size_t k = 0; k < g_savedTownCommand.size(); ++k) At<uint32_t>(kTownCommand)[k] = g_savedTownCommand[k];
    *At<uint32_t>(kPlayerPalette) = savedPalette;
    *At<uint32_t>(kPlayerPalette24) = savedPalette24;
    *At<int32_t>(kAutosave) = savedAutosave;
    *At<int32_t>(kBlackoutPlayer) = savedBlackout;
    *At<int32_t>(kNumHumans) = savedHumans;
}

bool ChooseHumans(h3::play::GameState& st, uint8_t* g, std::mt19937& r) {
    h3::map::NewMapGame& game = st.game;
    std::vector<int> can;
    for (int p = 0; p < 8; ++p)
        if (!game.isDead[size_t(p)] && (game.players[size_t(p)].heroCount > 0 || game.playerTowns[size_t(p)].count > 0))
            can.push_back(p);
    if (can.empty()) return false;
    std::vector<bool> human(8, false);
    bool any = false;
    for (int p : can) any |= (human[size_t(p)] = r() % 3 == 0);
    if (!any) human[size_t(can[r() % can.size()])] = true;
    for (int p = 0; p < 8; ++p) {
        uint8_t* pe = nmtest::PlayerAt(g, p);
        game.players[size_t(p)].human = human[size_t(p)] ? 1 : 0;
        pe[0xe2] = human[size_t(p)] ? 1 : 0;
        if (human[size_t(p)]) {
            pe[0xe1] = 1;
            st.rest.players[size_t(p)].raw[0xe1] = 1;
        }
    }
    return true;
}

void FillTurnData(h3::play::TurnData& d) {
    d.mpProtocol = *At<int32_t>(kMpProtocol);
    d.localGamePos = *At<int32_t>(kLocalGamePos);
    std::memcpy(d.eventBuildingsTail.data(), At<int32_t>(kEventBuildingsTail), 12);
    // g_dwellingType's rows 0..127 as the image holds them (GOG = ENG here).
    d.dwellingTypeRows.resize(h3::play::kDwellingTypeRows);
    std::memcpy(d.dwellingTypeRows.data(), reinterpret_cast<const void*>(uintptr_t(h3::play::kDwellingTypeRowsAddress)),
                h3::play::kDwellingTypeRows * 4);
    d.autosave = *At<int32_t>(kAutosave) != 0;
    d.blackoutPlayer = *At<int32_t>(kBlackoutPlayer) != 0;
    d.numHumanPlayers = *At<int32_t>(kNumHumans);
}

// The hot-seat "player's turn" window (g_blackoutPlayer with g_numHumanPlayers human players), for both sides: set
// before FillTurnData.
void SetHotSeatWindow(bool on, int32_t humans) {
    *At<int32_t>(kBlackoutPlayer) = on ? 1 : 0;
    *At<int32_t>(kNumHumans) = humans;
}

void ImageSetupFirstPlayer(uint8_t* g) { ref::CallThis<void>(kSetupFirst, static_cast<void*>(g)); }
void ImageDoNewTurn(uint8_t* g) { ref::CallThis<void>(kDoNewTurn, static_cast<void*>(g)); }
void ImageNextPlayer(uint8_t* g) { ref::CallThis<void>(kNextPlayer, static_cast<void*>(g)); }
int Autosaves() { return g_autosaves; }
void SetAutosave(bool on) { *At<int32_t>(kAutosave) = on ? 1 : 0; }
std::vector<std::array<int8_t, 8>> TakeAutosaveCountdowns() {
    std::vector<std::array<int8_t, 8>> v;
    v.swap(g_autosaveCountdowns);
    g_autosaves = 0;
    return v;
}
std::vector<AutosaveHero> TakeAutosaveHeroes() {
    std::vector<AutosaveHero> v;
    v.swap(g_autosaveHeroes);
    return v;
}
AutosaveHero OurAutosaveHero(h3::play::GameState& st, uint8_t curHeroMobile) {
    AutosaveHero a;
    a.mobile = curHeroMobile;
    const int32_t p = st.currentPlayer;
    if (h3::map::IsOverlaid(p)) {
        const std::optional<int32_t> id =
            h3::map::OverlaidPlayer(st.game, p).I32(h3::map::player_field::kCurrentHero);
        a.id = id ? *id : kUnknownHero;
    } else {
        a.id = st.game.players[size_t(p)].currentHero;
    }
    if (a.id >= 0 && size_t(a.id) < st.game.heroes.size()) {
        const h3::game::HeroState& h = st.game.heroes[size_t(a.id)];
        a.visible = h.isVisible;
        a.position = int32_t(h.mixedPosition);
        a.under = h.objectTypeUnder;
        a.facing = h.unk47;
    }
    return a;
}
std::string CompareAutosaveHeroes(const std::vector<AutosaveHero>& image, const std::vector<AutosaveHero>& ours) {
    if (image.size() != ours.size())
        return "the autosaves' heroes (" + std::to_string(image.size()) + " vs " + std::to_string(ours.size()) + ")";
    for (size_t k = 0; k < image.size(); ++k) {
        const AutosaveHero& i = image[k];
        const AutosaveHero& o = ours[k];
        const std::string at = "autosave " + std::to_string(k) + ": ";
        if (i.mobile != o.mobile)
            return at + "advManager::m_curHeroMobile " + std::to_string(i.mobile) + " vs " + std::to_string(o.mobile);
        if (o.id == kUnknownHero) continue;
        if (i.id != o.id) return at + "the current hero " + std::to_string(i.id) + " vs " + std::to_string(o.id);
        // mixedPosition: x (bits 0..9), y (16..25), z (26..29); the other bits are the stack's (e2etest::AdoptHeroBits).
        constexpr uint32_t kPointBits = 0x3fff03ff;
        const bool samePosition = (uint32_t(i.position) & kPointBits) == (uint32_t(o.position) & kPointBits);
        if (i.visible != o.visible || !samePosition || i.under != o.under || i.facing != o.facing)
            return at + "hero " + std::to_string(i.id) + " (isVisible, mixedPosition, objectTypeUnder, facing) " +
                   std::to_string(i.visible) + "," + std::to_string(i.position) + "," + std::to_string(i.under) + "," +
                   std::to_string(i.facing) + " vs " + std::to_string(o.visible) + "," + std::to_string(o.position) +
                   "," + std::to_string(o.under) + "," + std::to_string(o.facing);
    }
    return {};
}
std::vector<std::string> g_townCommandLines;
void SetTexts(const h3::game::GameTexts* t) {
    g_texts = t;
    // g_townCommand's entries the stand left NULL (the Portal of Summoning's line 30): our TCommand.txt lines.
    if (!t) return;
    g_townCommandLines.assign(g_savedTownCommand.size(), std::string());
    for (size_t k = 0; k < g_savedTownCommand.size(); ++k) {
        if (g_savedTownCommand[k]) continue;
        g_townCommandLines[k] = h3::ui::screens::TextLine(*t, h3::game::TextFileId::TownCommand, int(k));
        if (g_townCommandLines[k].empty()) continue;
        At<uint32_t>(kTownCommand)[k] = uint32_t(uintptr_t(g_townCommandLines[k].c_str()));
    }
}

// The tail of doAdvCommand: no command, no last hover.
void CommandDone(uint8_t* adv) {
    nmtest::Put32(adv + 0x40, uint32_t(-1));
    nmtest::Put32(adv + 0xec, uint32_t(-1));
    nmtest::Put32(adv + 0xf0, uint32_t(-1));
}
void ImageSelectHero(int32_t hero) {
    uint8_t* adv = aiturn::ImageAdv();
    ref::CallThis<void>(kSetHeroContext, static_cast<void*>(adv), hero, 0, 0, 1);
    CommandDone(adv);
}
void ImageWaitingContext(int32_t hero, int32_t town) {
    uint8_t* adv = aiturn::ImageAdv();
    if (town >= 0) ref::CallThis<void>(kSetTownContext, static_cast<void*>(adv), town, 1, 1);
    ref::CallThis<void>(kSetHeroContext, static_cast<void*>(adv), hero, 0, 1, 1);
}
void ImageSelectTown(int32_t town) {
    uint8_t* adv = aiturn::ImageAdv();
    ref::CallThis<void>(kSetTownContext, static_cast<void*>(adv), town, 0, 1);
    CommandDone(adv);
}
void ImageViewTown() {
    uint8_t* adv = aiturn::ImageAdv();
    nmtest::Put32(adv + 0x40, 3);  // ADV_COMMAND_VIEW_TOWN
    uint32_t trigger = 0;
    ref::CallThis<void*>(kDoAdvCommand, static_cast<void*>(adv), &trigger);
}
int32_t ImageViewLevel() {
    uint32_t origin;
    std::memcpy(&origin, aiturn::ImageAdv() + 0xe4, 4);
    return h3::adv::PointZ(origin);
}
bool ImageCellCommand(int32_t command, uint32_t point) {
    uint8_t* adv = aiturn::ImageAdv();
    uint32_t origin;
    std::memcpy(&origin, adv + 0xe4, 4);
    if (h3::adv::PointZ(origin) != h3::adv::PointZ(point)) return false;
    nmtest::Put32(adv + 0x40, uint32_t(command));
    nmtest::Put32(adv + 0xec, uint32_t(h3::adv::PointX(point) - h3::adv::PointX(origin)));
    nmtest::Put32(adv + 0xf0, uint32_t(h3::adv::PointY(point) - h3::adv::PointY(origin)));
    uint32_t trigger = 0;
    ref::CallThis<void*>(kDoAdvCommand, static_cast<void*>(adv), &trigger);
    return true;
}
void ImageMoveHero(uint32_t target) {
    uint8_t* adv = aiturn::ImageAdv();
    nmtest::Put32(adv + 0x40, 1);  // ADV_COMMAND_MOVE_HERO
    nmtest::Put32(adv + 0xe8, target);
    uint32_t trigger = 0;
    ref::CallThis<void*>(kDoAdvCommand, static_cast<void*>(adv), &trigger);
}

void SetConfig(const h3::play::HumanConfig& c) {
    *At<int32_t>(kShowRouteOption) = c.showRoute ? 1 : 0;
    *At<int32_t>(kMoveReminder) = c.moveReminder ? 1 : 0;
}
void SetLocalGamePos(int32_t p) { *At<int32_t>(kLocalGamePos) = p; }
void SetInterrupt(int poll) {
    g_polls = 0;
    g_interruptAt = poll;
    // The stopping message's kind and the other message cycle with the calls (the scripts' streams stay as they were).
    static const uint32_t kStops[] = {1, 8, 0x20, 0x200};
    const int k = g_interrupts++;
    g_interruptType = kStops[k % 4];
    g_noiseAt = k % 3 == 0 ? k % 2 : -1;
}

// processDeSelect with a widget message (MESSAGE_WIDGET, WIDGET_DESELECT) of the button id.
void DeSelect(int32_t id) {
    uint8_t* adv = aiturn::ImageAdv();
    std::array<uint32_t, 8> msg{};
    msg[0] = 0x200;
    msg[2] = uint32_t(id);
    uint8_t exitFlag = 0;
    uint32_t trigger = 0;
    void* cell = nullptr;
    ref::CallThis<int>(kProcessDeSelect, static_cast<void*>(adv), static_cast<void*>(msg.data()),
                       static_cast<void*>(&exitFlag), static_cast<void*>(&trigger), static_cast<void*>(&cell));
}
void ImageSleep() { DeSelect(6); }
void ImageKingdomOverview(int32_t town) {
    g_overviewTown = town;
    DeSelect(3);  // KINGDOM_OVERVIEW_ID
}
namespace {
// townGate's movementCost read: mov eax, [ebp + eax*4 - 0x40]; cmp edx, eax (6 bytes at +0x75), replaced by a jump to
// a stub that substitutes the armed word (once), counts the read and keeps the word.
constexpr uint32_t kGateRead = 0x75;
const uint8_t kGateReadBytes[6] = {0x8b, 0x44, 0x85, 0xc0, 0x3b, 0xd0};
uint32_t g_gateInject = 0, g_gateValue = 0, g_gateWord = 0, g_gateReads = 0;
uint8_t* GateStub() {
    static uint8_t* stub = nullptr;
    if (stub) return stub;
    stub = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x100, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::vector<uint8_t> b;
    auto u32 = [&b](uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
    };
    b.insert(b.end(), {0x83, 0x3d});  // cmp dword ptr [g_gateInject], 0
    u32(uint32_t(uintptr_t(&g_gateInject)));
    b.push_back(0x00);
    b.insert(b.end(), {0x74, 0x11});  // je normal
    b.push_back(0xa1);                // mov eax, [g_gateValue]
    u32(uint32_t(uintptr_t(&g_gateValue)));
    b.insert(b.end(), {0xc7, 0x05});  // mov dword ptr [g_gateInject], 0
    u32(uint32_t(uintptr_t(&g_gateInject)));
    u32(0);
    b.insert(b.end(), {0xeb, 0x04});                // jmp tail
    b.insert(b.end(), {0x8b, 0x44, 0x85, 0xc0});    // normal: mov eax, [ebp + eax*4 - 0x40]
    b.push_back(0xa3);                              // tail: mov [g_gateWord], eax
    u32(uint32_t(uintptr_t(&g_gateWord)));
    b.insert(b.end(), {0xff, 0x05});                // inc dword ptr [g_gateReads]
    u32(uint32_t(uintptr_t(&g_gateReads)));
    b.insert(b.end(), {0x3b, 0xd0});                // cmp edx, eax
    b.push_back(0xe9);                              // jmp back
    const uint32_t back = uint32_t(kTownGate) + kGateRead + 6;
    u32(back - uint32_t(uintptr_t(stub + b.size() + 4)));
    std::memcpy(stub, b.data(), b.size());
    return stub;
}
}  // namespace

void GateWordArm(uint32_t value) {
    g_gateInject = 1;
    g_gateValue = value;
}
GateRead ImageGateRead() { return {int(g_gateReads), g_gateWord}; }
std::optional<uint32_t> ImageSpellText(int32_t spell, int text) {
    // townGate + 0x1e: mov eax, [akSpellTraits] (the pointer's address in the instruction).
    const uint32_t traitsPointer = h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kTownGate) + 0x1f)));
    const uint8_t* table = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(traitsPointer)))));
    static const uint32_t kText[h3::game::kSpellTextCount] = {0x10, 0x14, 0x78, 0x7c, 0x80, 0x84};
    if (!table || spell < 0 || spell >= h3::game::kSpellCount || text < 0 || text >= h3::game::kSpellTextCount)
        return std::nullopt;
    const uint32_t va = h3mtest::U32At(table + uint32_t(spell) * 0x88 + kText[text]);
    if (va == 0) return std::nullopt;  // the image's texts not loaded yet
    return va;
}
void GateFrameOf(h3::play::HumanTurn::SpellWindows& c, uint8_t* g) {
    c.gate.advManager = uint32_t(uintptr_t(aiturn::ImageAdv()));
    c.gate.game = uint32_t(uintptr_t(g));
    // townGate + 0x1e: mov eax, [akSpellTraits] (the pointer's address in the instruction).
    const uint32_t traitsPointer = h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kTownGate) + 0x1f)));
    c.gate.spellTraits = h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(traitsPointer)));
}

std::vector<std::string> g_portalQuestions;
// normalDialog(text, type, 10 more) as HD.SoD's townGate handler calls it: the question recorded and answered
// (the window manager's m_dialogReturn [0x6992d0]+0x38: 0x7805 OK, 0x7806 not).
void __fastcall HdPortalDialog(const char* text, int, int, int, int, int, int, int, int, int, int, int) {
    g_portalQuestions.push_back(text ? text : "");
    SetDialogReturn(g_spellWindows.portalAnswer ? 0x7805 : 0x7806);
}
// A dword of HD_SOD.dll's code replaced while alive (the module's pages made writable for the store).
struct ModuleDword {
    uint32_t* at;
    uint32_t saved;
    static void Write(uint32_t* p, uint32_t v) {
        DWORD old = 0;
        VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old);
        *p = v;
        VirtualProtect(p, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 4);
    }
    ModuleDword(uint32_t* p, uint32_t v) : at(p), saved(*p) { Write(at, v); }
    ~ModuleDword() { Write(at, saved); }
    ModuleDword(const ModuleDword&) = delete;
    ModuleDword& operator=(const ModuleDword&) = delete;
};
// HD_SOD.dll's townGate handler (RVA 0x37b20) calls normalDialog as `mov eax, 0x4f6c00; ...; call eax`: the
// immediate pointed at HdPortalDialog while ImageCastSpell runs.
std::vector<std::unique_ptr<ModuleDword>> HdPortalTraps() {
    std::vector<std::unique_ptr<ModuleDword>> traps;
#ifdef H3_HD_STAND
    if (!h3::mod::Current().hd.sodTownPortalConfirm) return traps;
    HMODULE m = GetModuleHandleA("HD_SOD.dll");
    if (!m) return traps;
    constexpr uint32_t kHandler = 0x37b20, kScan = 0x140, kNormalDialog = 0x4f6c00;
    const uint32_t start = uint32_t(reinterpret_cast<uintptr_t>(m)) + kHandler;
    for (uint32_t at = start; at < start + kScan; ++at) {
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(at));
        uint32_t imm = 0;
        std::memcpy(&imm, c + 1, 4);
        if (c[0] != 0xb8 || imm != kNormalDialog) continue;
        traps.push_back(std::make_unique<ModuleDword>(reinterpret_cast<uint32_t*>(uintptr_t(at + 1)),
                                                      uint32_t(reinterpret_cast<uintptr_t>(&HdPortalDialog))));
    }
    if (traps.empty()) {
        std::printf("  HD.SoD's townGate question: no normalDialog call found in its handler%c", 10);
        std::abort();
    }
#endif
    return traps;
}
std::vector<std::shared_ptr<void>> RedirectHdCalls(uint32_t rva, uint32_t scan, uint32_t callee, const void* to) {
    std::vector<std::shared_ptr<void>> traps;
    HMODULE m = GetModuleHandleA("HD_SOD.dll");
    if (!m) return traps;
    const uint32_t start = uint32_t(reinterpret_cast<uintptr_t>(m)) + rva;
    for (uint32_t at = start; at < start + scan; ++at) {
        const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(at));
        uint32_t imm = 0;
        std::memcpy(&imm, c + 1, 4);
        if (c[0] < 0xb8 || c[0] > 0xbf || imm != callee) continue;  // mov r32, callee
        traps.push_back(std::make_shared<ModuleDword>(reinterpret_cast<uint32_t*>(uintptr_t(at + 1)),
                                                      uint32_t(reinterpret_cast<uintptr_t>(to))));
    }
    return traps;
}
std::vector<std::string> ImagePortalQuestions() {
    std::vector<std::string> q;
    q.swap(g_portalQuestions);
    return q;
}

void ImageCastSpell(const h3::play::HumanTurn::SpellWindows& c, int32_t doorReturn) {
    g_spellWindows = c;
    g_gateReads = 0;
    g_gateWord = 0;
    std::unique_ptr<uistand::BytePatch> gate;
    {
        const uint8_t* site = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kTownGate) + kGateRead));
        if (std::memcmp(site, kGateReadBytes, sizeof kGateReadBytes) != 0) {
            std::printf("  townGate's movementCost read not found%c", 10);
            std::abort();
        }
        std::vector<uint8_t> jump = uistand::Jump(uint32_t(uintptr_t(site)), GateStub());
        jump.push_back(0x90);
        gate = std::make_unique<uistand::BytePatch>(uint32_t(uintptr_t(site)), jump);
    }
    g_doorReturn = doorReturn;
    g_gateTowns.clear();
    g_bookTerrain = -2;
    const auto portalTraps = HdPortalTraps();
    ref::CallThis<void>(kCheckCastSpell, static_cast<void*>(aiturn::ImageAdv()));
    g_gateInject = 0;
}
int32_t ImageBookTerrain() { return g_bookTerrain; }
void ImageDig() { ref::CallThis<int>(ref::Addr{0x40ebf0, 0}, static_cast<void*>(aiturn::ImageAdv()), -1, -1, -1); }       // SLEEP_ID
void ImageDigAt(int32_t x, int32_t y, int32_t z) {
    ref::CallThis<int>(ref::Addr{0x40ebf0, 0}, static_cast<void*>(aiturn::ImageAdv()), x, y, z);
}
void ImageWalkRoute() { DeSelect(7); }   // MOVE_ID
bool ImageEndTurn() {
    g_endTurns = 0;
    DeSelect(12);  // END_TURN_ID
    return g_endTurns != 0;
}
// processMapSelect's first click: the current hero's destination, showRoute(1, 1, 1).
void ImageShowRouteTo(uint8_t* g, int32_t player, uint32_t target) {
    const int32_t id = h3mtest::I32At(nmtest::PlayerAt(g, player) + 4);
    if (id < 0) return;
    uint8_t* h = nmtest::HeroAt(g, id);
    nmtest::Put32(h + 0x35, uint32_t(h3::adv::PointX(target)));
    nmtest::Put32(h + 0x39, uint32_t(h3::adv::PointY(target)));
    const int16_t z = int16_t(h3::adv::PointZ(target));
    std::memcpy(h + 0x3d, &z, 2);
    ref::CallThis<void>(kShowRoute, static_cast<void*>(aiturn::ImageAdv()), 1, 1, 1);
}

h3::game::EndGameDialog ImageRecord(const h3::play::RewardDialog& r) {
    h3::game::EndGameDialog d;
    d.text = r.text + '\x01';
    for (const auto& e : r.rewards) d.text += std::to_string(e.first) + ":" + std::to_string(e.second) + ";";
    d.args = {-102, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0};
    return d;
}

}  // namespace e2ehuman
