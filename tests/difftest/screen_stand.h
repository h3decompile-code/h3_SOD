#pragma once
// The town and hero screens' stand (GOG only): the UI stand (ui_stand.h) plus the game data both sides draw. The
// port's tables and texts come from the earlySetup chain into the UI stand's cache (once per process); the image runs
// its own chain and initializeGameData for each test (its resources are purged afterwards). The game state is the
// test's: a game object made by the image's constructor with the fields the windows read written from ours (players,
// date, map kind, towns, heroes), a fake townManager, the session globals. normalDialog is recorded with all its
// arguments on both sides and answers from a queue; the windows of other parts of the game the screens open (the
// creature window, the morale and luck boxes, the quest log, the quick hero window, the split window) are recorded as
// calls on both sides (the image's functions are entry-patched). Windows run modally through the window manager's
// doDialog with heroWindowHandler (as doModal does) and a handler-call limit; the input reaches both sides through
// process1WindowsMessage.
// The game's texts are the installed (Russian) ones and the reference is the English exe, whose DrawBoundedString reads a
// character's margin with a signed index (re/notes/fnt.md §6.3): a line starting with a Cyrillic letter reads before
// the font object (garbage or a fault). The screens' tests therefore use the unsigned index on both sides: the image
// gets HD.SoD's #67/#68 fix (MOVSX -> MOVZX) and the port's fonts the unsigned model.
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <random>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ui_stand.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/database.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/newmap.h"
#include "h3/ui/screens/screen.h"

namespace scrstand {

namespace g {  // GOG addresses
constexpr uistand::GogAddr kTownManager = 0x6994fc, kNetProtocol = 0x6989f0, kLocalGamePos = 0x699554;
constexpr uistand::GogAddr kNetLocalGamePos = 0x69cca8, kCurrentPlayer = 0x69ccb0, kWatchPlayer = 0x69778c;
constexpr uistand::GogAddr kTurnDuration = 0x69d630, kRemoteOn = 0x69954c, kInCampaign = 0x69774c, kCurPlayerBit = 0x69ccc4;
constexpr uistand::GogAddr kCastleOpen = 0x6aa9d8;
constexpr uistand::GogAddr kDoDialog = 0x602520, kHeroWindowHandler = 0x5ff500, kDrawWindow = 0x5ff020, kUpdateScreen = 0x602bd0;
constexpr uistand::GogAddr kSetWinText = 0x5ffa30;
// Game object fields.
constexpr uint32_t kGamePlayers = 0x20ad0, kPlayerSize = 0x168, kGameDate = 0x1f63e, kMapKind = 0x1f698;
constexpr uint32_t kTownsBegin = 0x21614;
}  // namespace g

inline void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
// What the purchase window (townManager::buyBuild GOG 0x5d5f30, recorded) returns on both sides for a purchase that is
// not only the building's information: 0 declined (the default), 1 bought (the hall closes, doHall builds).
inline int g_buyBuildReturn = 0;
// With a purchase answered "bought": the town manager's m_objToBuild (+0x1b8) set to the building on both sides, as the
// original's buyBuild does (the image's manager is the recorder's this; ours world.townObjToBuild), so that doHall builds
// it (Diff_TownScreen; the resources are not taken on either side).
inline bool g_buyBuildSetsObj = false;

struct PortData {
    bool ok = false;
    h3::res::ExeImage exe;
    h3::game::GameDatabase db;
    h3::game::TownConstants townConstants;
    h3::game::HeroConstants heroConstants;
    h3::game::HeroLevelConstants levelConstants;
    h3::game::HeroTables heroTables;
    std::vector<uint8_t> creatureWindow;  // HeroTables::creatureWindow (uitest14)
    std::vector<uint8_t> creatureWindowBelow;  // HeroTables::creatureWindowBelow (uitest16)
    h3::combat::CombatConstants combatConstants;
    h3::combat::AttackConstants attackConstants;
    h3::combat::BuildingMasks buildingMasks;
};

// Our tables from the loaded exe and the stand's LOD files, once per process (a stand of our side only may ask for them:
// hd_diff_town.cpp on the HD stand).
PortData& LoadPortData(uistand::Stand& st);

// A creature for the tests' armies and sprites: the table's placeholder rows (sprites "bad1".."bad4") become the
// creature before them (the image would show a "sprite not found" error).
int RealCreature(const PortData& d, int creature);

class TestHost : public h3::ui::screens::ScreenHost {
public:
    int NormalDialog(const h3::ui::screens::NormalDialogArgs& a) override;
    void SetPointer(int frame, int set) override;
    void ViewArmy(int hero, int slot, int x, int y, bool showDismiss, bool rightMouse) override;
    void MoraleInfo(int hero, int type) override;
    void LuckInfo(int hero, int type) override;
    void QuestLog(int player) override;
    void QuickHero(int hero) override;
    void SplitArmy(int hero, int srcSlot, int destSlot) override;
    void SplitArmyBetween(int srcHero, int srcSlot, int destHero, int destSlot) override;
    void AdvButtons(bool enable) override;
    void AdvBottomView() override;
    void SelectHero(int hero) override;
    void ViewCreature(int creature, int x, int y, bool buttons, bool quickView) override;
    int HeroMagicTerrain(int hero) override;
    int BuyBuild(int building, bool infoOnly, bool quickView) override;
    void VideoPlay(int index, int x, int y) override;
    void VideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) override;
    void VideoClose() override;
    void VideoPause() override;
    void VideoResume() override;
    void ThievesGuild(int numGuilds) override;
    int HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) override;
    void QuickViewRecruit(int creature, int count) override;
    void QuickTown(int town) override;
    void University(int hero) override;
    int TownGate(int town) override;
    void SkeletonTransformer(int hero, int town) override;
    void SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot, bool srcRestricted,
                     bool destRestricted) override;
    void StartMusic(const char* name) override;
    int32_t LoadPlaySample(const char* name) override;
    void WaitEndSample(int32_t) override {}
    void RedrawAdvScreen() override;
    // The turn timer's expiry (CAdvPopup's handler closes the popups through exitDialog): set by a test's script hook
    // together with the image's g_turnDuration (Screens::ExpireTurn); each check while set reads the clock once, as
    // the image's isExpired does. Reset() clears it.
    bool TurnExpired() override;
    bool turnExpired = false;
    // TH-F4/F5: the town screen's host effects, in order, when `effects` is set (the stand's UiStandHost records its
    // pollSound calls into the same list).
    void TurnTimerPause() override { Effect("turn pause"); }
    void TurnTimerResume() override { Effect("turn resume"); }
    void ImmEffect(const char* name) override { Effect(std::string("imm ") + (name ? name : "")); }
    void ServiceSounds() override { Effect("service"); }
    // TH-F7: the screens' cached samples (a token stands for the sample).
    void* GetSample(const char* name) override {
        Effect(std::string("get ") + (name ? name : ""));
        return &sampleToken;
    }
    void MemorySample(void*) override { Effect("memory"); }
    void StopSample(void*) override { Effect("stop"); }
    void DisposeSample(void*) override { Effect("dispose"); }
    int sampleToken = 0;
    void Effect(const std::string& e) {
        if (effects) effects->push_back(e);
    }
    std::vector<std::string>* effects = nullptr;
    // L1-06: when set, each normalDialog is also recorded into `effects` as "dialog <blits so far>" (its order against
    // the screen's updates; Screens::refEffects is the image's list).
    bool dialogMarks = false;
    // L1-06: TownGate's choice: -1 cancels; otherwise the offered town at gatePick % count is taken and the visitor
    // moved there by the stand-in of moveHero (FakeGateTeleport / FakeGateGiveSpells in diff_town_screen.cpp).
    int gatePick = -1;
    int magicTerrain = -1;  // what the image's hero::getSpecialTerrain returns too
    // A test's stand-in for what heroView does to the game (uitest14: the hero dismissed in the hero screen); called
    // with the hero's index after the call is recorded.
    std::function<void(int hero)> onHeroView;
    std::vector<h3::ui::screens::NormalDialogArgs> dialogs;
    std::deque<int> answers;
    std::vector<std::string> calls;
    h3::ui::WindowManager* wm = nullptr;
    uistand::UiStandHost* ui = nullptr;
    h3::map::NewMapGame* game = nullptr;
    const h3::ui::screens::ScreenWorld* world = nullptr;  // the local player, refusals where the original faults
};

class Screens {
public:
    Screens();
    ~Screens();
    Screens(const Screens&) = delete;
    Screens& operator=(const Screens&) = delete;
    bool Ok() const { return ok_; }
    // Set by the HD stand's run option "modfiles" (hd_main.cpp): what each new stand keeps while it lives (HD's folders on
    // both sides).
    static inline std::function<std::shared_ptr<void>(h3::res::ResourceContext&)> made;
    // The window ends with the mouse message's y as the dialog's result (a surface's or a canvas's coordinate).
    bool returnIsMouseY = false;
    // The whole-picture tests (hd_picture.h): told when a side takes its next message (what it shows then is what the
    // player sees after the one before), and Compare's answer in its place.
    struct Pictures {
        virtual ~Pictures() = default;
        virtual void Prepare(h3::map::NewMapGame& game) = 0;  // before the game goes to the image
        virtual void Reset(Screens& s) = 0;
        virtual void NextMessage(Screens& s, bool image) = 0;
        virtual std::string Compare(Screens& s) = 0;
    };
    static inline Pictures* pictures = nullptr;

    // A new test case: both screens cleared to the same random content (uistand::Stand::Reset), the records, answers
    // and scripts emptied, the game state left alone.
    void Reset(uint32_t seed);
    // The case went through what the port does not reproduce (a screen's refusal, a text drawing stopped).
    bool Refused() const { return world.refused || st.ui.textNotReproduced != 0 || st.ui.faultedDraws != 0; }
    // Every other time our screen met something not reproduced before this window: the window opens and works all the same.
    // Afterwards only what the window itself refused counts for Refused().
    template <class F>
    auto AfterRefusal(F&& window) {
        const bool earlier = afterRefusal_ = !afterRefusal_;
        if (!earlier) return window();
        world.refused = true, world.refusedAt = 0;
        struct Back {
            const h3::ui::screens::ScreenWorld& w;
            ~Back() { w.refused = w.refusedAt != 0; }
        } back{world};
        return window();
    }
    // The session's globals on both sides.
    void SetPlayers(int local, int watch, int current);
    void SetCastleOpen(int open);
    // Our game into the image's game object: the players (resources, human and local flags, heroes, towns, the
    // combinations), the date, the map kind, the towns (a vector over the stand's buffer) and the heroes.
    void SyncGame();
    void ViewTown(int index);
    // operator new called from the image's code in [from, to) returns memory filled with 0xff: the windows whose
    // constructors leave a field unset (the heap's old bytes) start alike (the port takes -1). 0, 0: off.
    void FillNewFrom(uint32_t from, uint32_t to);
    uint8_t* RefTown(int index) { return refTowns_.data() + size_t(index) * h3::game::kTownStateSize; }
    // The index of the image town record at p, or -1.
    int RefTownIndexOf(const uint8_t* p) const;
    uint8_t* RefHero(int index);
    // "" or the first hero whose image record differs from ours.
    std::string CompareHeroes();

    // Queues a message for both sides: the input feeders (process1WindowsMessage on both sides, which the dialog loops
    // call every round) post the next one whenever the input queue is empty. The loops flush the queue once when they
    // start (after one feeder call): the first message of a run is lost on both sides.
    void Post(const h3::ui::Message& m);
    void Answer(int dialogReturn);  // the next normalDialog's return on both sides

    // The image's window run as doModal runs it (doDialog with heroWindowHandler), ours with Window::Handler; each
    // stops after `limit` handler calls. Returns the handler calls.
    int RunRef(void* window, int limit);
    // The dialog handlers RunRef / RunMine pass (the image's address, ours); 0 / null: heroWindowHandler. Kept until
    // changed (a test that sets them resets them at its end).
    void UseHandlers(uint32_t refHandler, h3::ui::DialogHandler myHandler);
    int RunMine(h3::ui::Window& w, int limit);

    // "" or the first difference: the screens, the blitted rectangles, the pointers, the dialogs, the other windows'
    // calls, the window manager's return.
    std::string Compare();
    std::string CompareCalls();  // the same without the pictures

    uistand::Session session;
    uistand::Stand& st;
    PortData& port;
    h3::map::NewMapGame game;
    TestHost host;
    h3::ui::screens::ScreenWorld world;
    bool afterRefusal_ = false;
    uint8_t* refGame = nullptr;
    std::vector<uint8_t> refTownManager;
    std::vector<h3::ui::screens::NormalDialogArgs> refDialogs;
    std::deque<int> refAnswers;
    std::vector<std::string> refCalls;
    static Screens* Current();  // the stand whose image side runs
    std::vector<std::string>* refEffects = nullptr;  // L1-06: the image's "dialog <blits>" marks (TestHost::dialogMarks)
    std::deque<h3::ui::Message> refScript, myScript;
    // Once the script is used up the feeders post Escape (down and up in turn): windows whose own loop the test
    // cannot limit end on their cancel key.
    bool escapeWhenDone = false;
    int escapeKey = h3::ui::kKeyEscape;  // the key the feeders post when done
    bool escapeAlsoRightUp = false;      // every fourth of them a right button release (the lobby's popups end on it)
    int refEscapes = 0, myEscapes = 0;
    // When set, our side's feeder asks it for the next message once the script is used up (before the Escapes) and
    // queues the message for the image too: with ours run first, the image then replays exactly what ours consumed
    // (input aimed at what our windows show, e.g. WidgetClicker). Reset() clears it.
    std::function<bool(h3::ui::Message&)> generator;
    void (*onStuck)() = nullptr;  // debugging (H3_TRACE): called at the 30th Escape the image side gets
    // A script hook: a message with id kMsgStandHook in the script is not posted; the feeder that reaches it calls
    // onHook(image side?, its codeX) and goes on with the next message (a stand's timed events, e.g. the network
    // lobby's peer messages arriving while a popup is open). Reset() clears it.
    static constexpr int32_t kMsgStandHook = 0x7ff00001;
    std::function<void(bool image, int32_t arg)> onHook;
    // The turn timer expired on one side (a script hook's onHook(image, ...) calls it): the image's g_turnDuration
    // 0x69d630 started at 1 with a duration of 1 ms and no warning, or our host's flag. Reset() turns both off.
    void ExpireTurn(bool image);
    void PostHook(int32_t arg) {
        h3::ui::Message m;
        m.id = kMsgStandHook;
        m.codeX = arg;
        Post(m);
    }

private:
    bool ok_ = false;
    std::shared_ptr<void> extra_;  // `made`
    bool refTurnExpired_ = false;  // ExpireTurn(true) wrote g_turnDuration
    std::vector<uint8_t> refTowns_;
    // The whole game objects as SyncGame left them (wholecmp): CompareHeroes then compares every byte either side
    // changed since (wholecmp::CompareChanges), not only the heroes.
    std::shared_ptr<void> gameBefore_;
    std::vector<uint8_t> refVision_;  // the image's tile vision buffer (a copy of ours, set by SyncGame)

public:
    int wholeCompared = 0, wholeSkipped = 0;  // CompareHeroes' whole compares; cases whose flattening faulted
};

Screens* Current();

// Generated input over the widgets of our topmost window (the window manager's tail): a mouse move into a random
// widget's rectangle, then a left click (down and up; now and then a drag: moves inside the widget between), a right click (down and up with the right button's qualifier)
// or a hover only; now and then a key (down and up) from `keys`. At most `budget` messages, then the `tail` keys (down
// and up each: what closes the windows the clicks opened), then none (the stand's Escapes follow). Used as
// Screens::generator with ours run first.
struct WidgetClicker {
    std::mt19937 r;
    int budget = 0;
    std::vector<int> keys, tail;
    h3::ui::WindowManager* wm = nullptr;
    // uitest12: 1 in dragOutside drag moves goes anywhere on the screen (and a little past it) instead of inside the
    // widget: a drag that leaves the widget (the view world radar's clamps). 0: never (no extra draws).
    int dragOutside = 0;
    int clicks = 0, drags = 0, rightClicks = 0, keysSent = 0;
    bool operator()(h3::ui::Message& m);

private:
    std::deque<h3::ui::Message> pending_;
    bool tailSent_ = false;
};

}  // namespace scrstand
