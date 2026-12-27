#pragma once
// What the town and hero screens read and call outside the window system (src/h3/ui/screens; GOG addresses).
//
// The screens draw the game state they are given: the game (map::NewMapGame: towns, heroes, players, the date), the
// tables and texts loaded by earlySetup (game::GameDatabase), the town constants, and the session's globals (the local
// player, the watched player, the current player). Calls into the rest of the game (the message box, the turn timer,
// the windows other blocks own) go through ScreenHost.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/town/recruit.h"
#include "h3/game/town_state.h"
#include "h3/map/newmap.h"
#include "h3/ui/window.h"

namespace h3::net {
struct NetGameState;
class NetGameHost;
class NetMsgHandlerBase;
}  // namespace h3::net

namespace h3::ui::advmap {
class ChatManager;
struct ChatHost;
}  // namespace h3::ui::advmap

namespace h3::ui::screens {

class TownManager;

// normalDialog 0x4f6570's arguments (fastcall: text, type, then the stack).
struct NormalDialogArgs {
    std::string text;
    // x and y: -1 is the middle, else from the corner of the whole surface (HD counts so on a larger screen too).
    int type = 1, x = -1, y = -1;
    int res1 = -1, extra1 = 0, res2 = -1, extra2 = 0;
    int special = -1, timeout = 0, res3 = -1, extra3 = 0;
    bool operator==(const NormalDialogArgs& o) const {
        return text == o.text && type == o.type && x == o.x && y == o.y && res1 == o.res1 && extra1 == o.extra1 &&
               res2 == o.res2 && extra2 == o.extra2 && special == o.special && timeout == o.timeout &&
               res3 == o.res3 && extra3 == o.extra3;
    }
};

// normalDialogTimeOut GOG 0x4f6530 (text, mbType, timeOut, x, y, resType1, resExtra1, resType2, resExtra2, special,
// resType3, resExtra3): normalDialog's arguments with the timeout moved into its place.
NormalDialogArgs NormalDialogTimeOut(const std::string& text, int mbType, int timeOut, int x = -1, int y = -1,
                                     int res1 = -1, int extra1 = 0, int res2 = -1, int extra2 = 0, int special = -1,
                                     int res3 = -1, int extra3 = 0);
// fileError GOG 0x4f3a60 (name): sprintf(temp[500], genrltxt line 11, name) in an OK box (normalDialog(temp, 1, -1,
// -1, -1, 0, ...)). nullopt: a text past the 500 bytes (the original writes over its stack).
std::optional<NormalDialogArgs> FileErrorDialog(const char* format, const char* name);
// memError GOG 0x4f42c0: shutDown's message, sprintf(g_text, "\n%s\n\nHeroes III encountered an error\n\n", genrltxt
// line 223); the original passes it to shutDown once (g_inMemError guards a nested call).
std::string MemErrorMessage(const char* outOfMemory);

// A recorded normalDialog call (game::EndGameDialog's args, as the visits and the turn record it): the arguments after
// the text in normalDialog's own order - type, x, y, resType1, resExtra1, resType2, resExtra2, special, timeout,
// resType3, resExtra3 (kb.cpp normalDialog 0x4f6570). special 1 is the choice between the first two icons (the
// treasure chest's gold or experience): it is not a third icon.
NormalDialogArgs NormalDialogFromCall(const std::string& text, const std::array<int32_t, 11>& args);

class ScreenHost {
public:
    virtual ~ScreenHost() = default;
    // normalDialog: the box runs modally; the result is g_windowManager->m_dialogReturn afterwards.
    virtual int NormalDialog(const NormalDialogArgs& a) = 0;
    // CTurnDuration::isExpired 0x557ff0 on g_turnDuration.
    virtual bool TurnExpired() { return false; }
    // CTurnDuration::pause / resume on g_turnDuration (townManager::setupTown: the turn clock stops while the town is
    // set up).
    virtual void TurnTimerPause() {}
    virtual void TurnTimerResume() {}
    // playImmEffect(name, 1) GOG 0x4b69f0: the force-feedback effect (no device: nothing).
    virtual void ImmEffect(const char* name) { (void)name; }
    // g_soundManager->serviceSounds GOG 0x59a7d0 (townManager::main's first call).
    virtual void ServiceSounds() {}
    // startMouseThread GOG 0x577790 (on) / stopMouseThread GOG 0x577810 (off): townManager::open and changeTown around
    // the town's set-up (h3/ui/mouse_thread.h: the wait pointer, serviceSounds and the thread, only when none runs).
    // The default is the pointer alone (the stands' fakes record the image's calls so).
    virtual void MouseThread(bool on) { SetPointer(on ? 1 : 0, 1); }
    // g_soundManager->stopAllSamples(1) GOG 0x599d90 (TPuzzleWindow's constructor).
    virtual void StopAllSamples() {}
    // A cached sample played from memory and released (the skeleton transformer's death samples):
    // ResourceManager::GetSample GOG 0x55c720 (null: none), soundManager::memorySample GOG 0x59a210, stopSample GOG
    // 0x599e80 of the sample's handle, the resource's dispose (vtable slot 1).
    virtual void* GetSample(const char* name) {
        (void)name;
        return nullptr;
    }
    virtual void MemorySample(void* sample) { (void)sample; }
    virtual void StopSample(void* sample) { (void)sample; }
    virtual void DisposeSample(void* sample) { (void)sample; }
    // mouseManager::setPointer(frame, set) 0x50cca0 (set 0 the default pointers, 4 the artifacts).
    virtual void SetPointer(int frame, int set) = 0;
    // SoD_SP's own option window (F12) or its colours (Ctrl + F12) over the screen (sodsp_options_window.h).
    virtual void SodSpOptions(bool colours) { (void)colours; }
    // The windows of other parts of the game the screens open (each modal; the game state they change is theirs):
    // game::viewArmy 0x4c6c50 on a hero's army (the creature window; x, y its position), game::showMoraleInfo /
    // showLuckInfo (the description boxes), doQuestLog, TQuickHeroWindow's quickWindowWait (a right click on a hero
    // locator), armyGroup::splitArmy 0x449e90 (the split window between two slots of a hero's army), the spellbook
    // (TSpellbookWindow over a hero, outside combat).
    // hero -1: an army of no hero (the thieves' guild's copy of a garrison or hero army).
    virtual void ViewArmy(int hero, int slot, int x, int y, bool showDismiss, bool rightMouse) = 0;
    // game::viewArmy 0x4c6c50 with its army: group (a hero's, a town's garrison or getArmy, another), the hero and the
    // town it passes (hero: an index into game->heroes, town: into game->towns; -1 none). The default is ViewArmy (the
    // stands record the call by its hero).
    virtual void ViewArmyOf(const town::ArmyRef& group, int slot, int hero, int town, int x, int y, bool showDismiss,
                            bool rightMouse) {
        (void)group;
        (void)town;
        ViewArmy(hero, slot, x, y, showDismiss, rightMouse);
    }
    virtual void MoraleInfo(int hero, int type) = 0;
    virtual void LuckInfo(int hero, int type) = 0;
    virtual void QuestLog(int player) = 0;
    virtual void QuickHero(int hero) = 0;
    virtual void SplitArmy(int hero, int srcSlot, int destSlot) = 0;
    // armyGroup::splitArmy GOG 0x449e90 (srcSlot, destination, destSlot, 1, 1) between two heroes' armies (the
    // meeting).
    virtual void SplitArmyBetween(int srcHero, int srcSlot, int destHero, int destSlot) = 0;
    // advManager::disableButtons 0x41a2e0 / enableButtons 0x41a3a0 around the meeting.
    virtual void AdvButtons(bool enable) = 0;
    // advManager::updBottomView(1, 1, 1) after a recruit on the adventure map.
    virtual void AdvBottomView() = 0;
    // TViewArmyWindow(creature, x, y, buttons) run modally, or as a quick view (the recruit dialog's creatures).
    virtual void ViewCreature(int creature, int x, int y, bool buttons, bool quickView) = 0;
    // The same window centred on the screen first (heroWindow::centerWindow(-1, -1): the Hill Fort, the altar of
    // sacrifice, the skeleton transformer). The default is ViewCreature (the stands record the call by its arguments).
    virtual void ViewCreatureCentered(int creature, int x, int y, bool buttons, bool quickView) {
        ViewCreature(creature, x, y, buttons, quickView);
    }
    // hero::getSpecialTerrain 0x4e4fa0: the magic ground of the hero's cell (the map is the adventure map's).
    virtual int HeroMagicTerrain(int hero) = 0;
    // townManager::buyBuild 0x5d5f30(building, infoOnly, quickView): the purchase window; non-zero closes the hall.
    virtual int BuyBuild(int building, bool infoOnly, bool quickView) = 0;
    // videoPlay(index, x, y, -1, -1): the spellbook's page-turn animations.
    virtual void VideoPlay(int index, int x, int y) = 0;
    // videoOpen 0x597570, videoClose 0x5975f0, videoPause 0x5977a0, videoResume 0x597850 (the tavern's video).
    virtual void VideoOpen(int id, int x, int y, int w, int h, int a6, int a7, int a8) = 0;
    virtual void VideoClose() = 0;
    virtual void VideoPause() = 0;
    virtual void VideoResume() = 0;
    // The thieves' guild (TThievesGuildWindow(numGuilds) run modally) and heroView 0x4e1800 (the hero screen with
    // the adventure map's part around it; screens/hero_screen.h has the window).
    virtual void ThievesGuild(int numGuilds) = 0;
    virtual int HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) = 0;
    // HD's meeting closed with "select the right hero": the adventure map's current hero from then on.
    virtual void SelectHero(int hero) { (void)hero; }
    // The town screen's (town_screen.h): quickViewRecruit 0x551780 (TRecruitQuickWindow over a creature and its
    // stock), TQuickTownWindow(town, ViewAll) at 0x208, 0x172 with quickWindowWait, the university window of the
    // Conflux (type_university_window over the hero with the four magic schools), the Inferno's town gate
    // (TTownGateWindow and the move), the Necropolis' skeleton transformer (type_skeleton_window over an army: the hero
    // or -1 and the town), armyGroup::splitArmy(src, dest, destSlot, srcRestricted, destRestricted) between two armies
    // (a hero's, or the town's garrison: hero -1; town -2: the garrison windows' top army, garrison_window.h),
    // soundManager::startMP3(name, 0, 1); loadPlaySample(name) (a handle of the host's: the sample plays while the
    // caller goes on) and waitEndSample(handle, -1) (until it ends, at most 4 s; then released).
    virtual void QuickViewRecruit(int creature, int count) = 0;
    virtual void QuickTown(int town) = 0;
    virtual void University(int hero) = 0;
    // townManager::doTownGate 0x5d8480's window and move (moveHero: teleportTo, giveSpells): returns the town viewed
    // afterwards (the same town when cancelled; the screen then changes to another one: changeTown(1), then the
    // screen applies the new town's special building effects).
    virtual int TownGate(int town) = 0;
    virtual void SkeletonTransformer(int hero, int town) = 0;
    virtual void SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot,
                             bool srcRestricted, bool destRestricted) = 0;
    virtual void StartMusic(const char* name) = 0;
    virtual int32_t LoadPlaySample(const char* name) = 0;
    virtual void WaitEndSample(int32_t sample) = 0;
    // advManager::redrawAdvScreen(0, 0) 0x417420 (the garrison windows after the hero screen).
    virtual void RedrawAdvScreen() {}
    // The player's whole playerData record (0x168 bytes: the model's fields over the saved rest), for the unchecked
    // reads past the model's arrays (playerData::findTown). false: the host has none.
    virtual bool PlayerRecord(int player, std::array<uint8_t, 0x168>& record) {
        (void)player;
        (void)record;
        return false;
    }
    // eventWindowHandler 0x4f0c30 (trueFalseDialogHandler 0x4f1190's body: the quest log's handler): the normal
    // dialog's deadline and its reply buttons under g_normalDialogMbType / g_normalDialogSelection. The default: no
    // deadline and a box of type 1 (the reply ends the window with its id).
    virtual int EventWindowHandler(Ui& ui, Message& msg);
};

// TSpellbookWindow's statics (s_lastPage 0x684b40, s_lastContext 0x684b44, s_lastSchool 0x6a34f4, the hover latch
// 0x684b4c, the last hero 0x684b48): they outlive the window.
struct SpellbookMemory {
    int lastPage = -1;
    int lastContext = -1;
    uint32_t lastSchool = 0;
    int lastHoverId = -1;
    int lastHeroId = -1;
};

// The network session's message handler as the popups use it (CNetMsgHandler: g_dPlay->getNetMsgHandler()): the
// popup latch (m_inPopup, +4), checkHandleNet(inPopup, &msgReceived) (vtable slot 1) and getAbortPopupMsg (slot 3).
// h3/net's NetMsgHandlerBase is the game's; the host adapts it.
class NetPopupPump {
public:
    virtual ~NetPopupPump() = default;
    virtual uint8_t& InPopup() = 0;
    virtual void CheckHandleNet(uint8_t inPopup, uint8_t* msgReceived) = 0;
    virtual bool AbortPopupMsg() = 0;
};

struct ScreenWorld {
    Ui* ui = nullptr;
    ScreenHost* host = nullptr;
    map::NewMapGame* game = nullptr;
    const game::GameDatabase* db = nullptr;
    const game::TownConstants* townConstants = nullptr;
    int localPlayer = 0;    // game::getLocalPlayerGamePos 0x4cea20
    int watchPlayer = 0;    // g_curWatchPlayer 0x69778c
    int currentPlayer = 0;  // g_currentPlayer 0x69ccb0 (as an index)
    int townToView = -1;    // townManager::m_townToView (+0x38) as an index into game->towns
    int castleOpen = 0;     // g_castleOpen 0x6aa9d8: a town screen is open
    std::array<uint8_t, 8> playerIsLocal{};  // playerData +0xe1: the player plays on this machine
    bool animateSpellBook = false;          // g_config +0x30 ("Animate SpellBook")
    bool townOutlines = true;               // g_config +0x2c ("Town Outlines")
    bool hotseat = false;                   // g_mpNetProtocol 0x6989f0 == MP_HOTSEAT (3)
    bool remoteOn = false;                  // g_remoteOn 0x69954c (a network game)
    int netLocalPlayer = -1;                // g_netLocalGamePos 0x69cca8; -1: localPlayer
    // The replay viewer's look at a town or a hero (App::LookAtTown): everything is shown, nothing can be done.
    bool lookOnly = false;
    int NetLocalPlayer() const { return netLocalPlayer == -1 ? localPlayer : netLocalPlayer; }
    NetPopupPump* netPump = nullptr;        // g_dPlay->getNetMsgHandler() in a network game; null: none
    // The session (h3/net) for the windows that run the network's messages themselves (the hero meeting's trade);
    // null: no g_dPlay.
    ::h3::net::NetGameState* net = nullptr;
    ::h3::net::NetGameHost* netHost = nullptr;
    // ::sendChat GOG 0x5547c0 (the host's: the chat manager's line, the ping, the network message): the hero meeting's
    // chat line sends through it (CSwapManagerChatEdit::sendChat); null: refused.
    std::function<void(const char* text, int toWho)> sendChat;
    // g_chatMan and its host (the hero meeting's chat lines: swapManager::main's refresh); null: no chat lines.
    advmap::ChatManager* chat = nullptr;
    const advmap::ChatHost* chatHost = nullptr;
    int* townObjToBuild = nullptr;          // townManager::m_objToBuild (+0x1b8) while a town screen is open
    int hdQuestLogPlace = 0;                // HD_SOD's 0x01116898: the place its own quest log went to (0: none)
    // HD_SOD's 0x011167d4 (HD.UI.Ext.AdvMgr's main 0x0101da00): the space bar pressed on the adventure map and not yet
    // released there. Its release in a town it opened moves no heroes.
    bool hdSpaceFromMap = false;
    TownManager* townManager = nullptr;     // g_townManager 0x6994fc while a town screen is open (recruitUnit::close)
    SpellbookMemory spellbook;
    int viewArmyHover = -1;  // TViewArmyWindow's hover latch g_lastViewArmyHoverId 0x68c660 (outlives the window)
    const game::HeroTables* heroTables = nullptr;
    const combat::CombatConstants* combatConstants = nullptr;
    const combat::AttackConstants* attackConstants = nullptr;  // the luck and leadership tables
    const combat::BuildingMasks* buildingMasks = nullptr;
    const game::HeroLevelConstants* levelConstants = nullptr;  // hero::getExperience
    // Set when a screen meets what the port does not reproduce (the game function it calls refused): what it drew or
    // changed after that is not the original's.
    mutable bool refused = false;
    // g_text 0x6973d8 as the screens leave it (a few rollovers show it unchanged); the windows of other parts write
    // it too, then it is unknown.
    std::string gText;
    bool gTextKnown = false;
    const std::string& G(std::string text) {
        gText = std::move(text);
        gTextKnown = true;
        return gText;
    }
    void Unknown() { gTextKnown = false; }
    mutable int refusedAt = 0;  // the source line of the last refusal (diagnostics)
    void Refuse(int line) const {
        refused = true;
        refusedAt = line;
    }
    // A refusal where the original itself faults (a NULL it dereferences): a diff test must not run the image there.
    mutable bool crashed = false;
    void Crash(int line) const {
        Refuse(line);
        crashed = true;
    }
    // The refusals of one window's own work: `refused` is false within, and what was refused before it stays noted after. A
    // window that stops at its own refusal must not stop at one of the screen under it, which stands until that screen closes.
    class OwnRefusals {
    public:
        explicit OwnRefusals(const ScreenWorld& w) : w_(w), before_(w.refused) { w.refused = false; }
        ~OwnRefusals() { w_.refused = w_.refused || before_; }
        OwnRefusals(const OwnRefusals&) = delete;
        OwnRefusals& operator=(const OwnRefusals&) = delete;

    private:
        const ScreenWorld& w_;
        bool before_;
    };

    // normalDialog's y of the boxes about a hero (a skill, an artifact, morale, luck): near the top; HD with its
    // pictures of a larger screen centres them (HD.UI.HiRezCore writes -1 over the 28 at 14 calls, ENG 0x4d9c57 ...).
    int InfoBoxY() const {
        constexpr int kNearTop = 28, kCentred = -1;
        return ui && ui->hd ? kCentred : kNearTop;
    }

    game::TownState& Town() const { return game->towns[size_t(townToView)]; }
    // genrltxt.txt line (g_generalText).
    const char* General(int line) const;
    // akHeroTraits[picture]'s portrait (163 rows with the campaign portraits, game::HeroPortraitName); past the
    // table the original reads garbage: a refusal and "".
    const char* Portrait(int picture, bool large) const;
    game::HeroWorld HeroWorld() const;
    // playerData::isLocalHuman 0x4bad80: human (+0xe2) and local (+0xe1).
    bool LocalHuman(int player) const {
        return game->players[size_t(player)].human && playerIsLocal[size_t(player)];
    }
    // hero::getLuck / getMorale(0, 0, 1) on the game's towns (the refusals set `refused` and give 0).
    int HeroLuck(const game::HeroState& h) const;
    int HeroMorale(const game::HeroState& h) const;
    // The boxes of game::showMoraleInfo GOG 0x4f32a0 / showLuckInfo GOG 0x4f3540 over this world (MoraleInfoBox,
    // LuckInfoBox): normalDialog(text, mbType, -1, 28, icon, 0, ...). false: refused (nothing shown).
    bool MoraleInfoDialog(const game::HeroState& h, NormalDialogArgs& a) const;
    bool LuckInfoDialog(const game::HeroState& h, NormalDialogArgs& a) const;
};

// A baseManager the executive runs (the meeting, the recruit dialog): open (status 1 when it succeeds), close, main.
class Manager {
public:
    virtual ~Manager() = default;
    virtual int Open() = 0;
    virtual void Close() = 0;
    virtual int Main(Message& msg) = 0;
    // The mouse wheel is read by the manager itself; else the executive's loop sends it on as HD's message 0x20a.
    virtual bool OwnWheel() const { return false; }
    int status = 0;
};

// executive::doDialog 0x4b0a10 with mainLoop 0x4b0e40: the manager opened, then one loop over the mouse manager (not
// active here: skipped), the window manager (mouse moves skip it) and the manager until an executive command ends
// it; the manager closed. Returns the dialog return (the command message's extra: the executive's m_dialogReturn).
// `flush` false: the loop goes on from one the original never left (no inputManager::flush at its start).
constexpr int kMsgExecutiveId = 0x4000, kExecTerminate = 1, kExecRemove = 2, kExecReturnResult = 4;
int ExecutiveDialog(ScreenWorld& world, Manager& manager, bool flush = true);

// type_normal_dialog_frame::handleClick GOG 0x4f0b20's popup (a right click on a message box's icon; the frame is
// ui::NormalDialogFrame): normalDialog(text, 4 (popup), ...) by the icon's resource - the luck and morale icons 11..16
// their Arraytxt lines (g_luckInfo / g_moraleInfo 0..2), experience genrltxt 242, spell points 150, the resources 0..6
// and the small gold 36 line 243, an artifact (the qualifier's low word; its high word a scroll's spell, shown as the
// box's spell icon) its description, a spell its first description, a secondary skill (qualifier 3·(skill + 1) +
// level) the level's name, the primary skills 31..34 g_statDesc. 1: a popup in `a`; 0: no popup (another resource,
// also past 36 or negative); -1: refused (an artifact, spell or skill past the tables: the original reads past them).
int ResourceHelpDialog(const ScreenWorld& w, int resource, int qualifier, NormalDialogArgs& a);

// A line of an Arraytxt.txt block (texts.h kArrayTextBlocks: 0 gStatDesc, 1 gLuckText, 2 gMoraleText, ...).
const char* ArrayText(const game::GameTexts& t, int block, int line);

// A Help.txt entry (texts.h kHelpBlocks; 4 the adventure map window, 10 the spellbook, ...): the rollover text or the
// right-click text.
const char* HelpText(const game::GameTexts& t, int block, int entry, bool rclick);

// A line of a text file as the original's pointer arrays give it (the files the loaders split into `lines`, else the
// resource's lines; "" past the end).
const char* TextLine(const game::GameTexts& t, game::TextFileId file, int line);

// g_secondarySkillLevels[level - 1] (GOG 0x6a7570) read unchecked (QR1-T2): 1..3 skilllev.txt, -5..0 the pointers
// before the array (Help.txt's Recruit block: three {text, right click} pairs), 4 the zero dword after it (nullptr),
// 5..100 g_systemOptionsHelp's 48 pairs, 101 / 102 g_credits[0 / 1]. nullopt: unknown memory.
std::optional<const char*> SkillLevelNameCell(const game::GameTexts& t, int32_t level);
// akSSkillTraits[skill].m_name (GOG 0x698cf0, 0x10-byte rows) read unchecked (QR1-T2): 0..27 the skills, 28..66 the
// heroStrings after the table (hero 4 * (skill - 28)'s name from hotraits.txt). nullopt: unknown memory.
std::optional<const char*> SkillNameCell(const game::GameDatabase& db, int32_t skill);
// The dword `field` (0 the name, 1..3 the level descriptions) of akSSkillTraits' record `skill` read unchecked
// (QR-F-8: the university's skill names and right-click descriptions): record -1 is the tail of
// secondarySkillLevelNames (skill 27's three descriptions, then an unknown dword), 0..27 the table, 28..66 heroStrings
// (GOG 0x698eb0: hero 4 * (skill - 28) + field's name), 67..71 heroClassStrings (0x699120: class 4 * (skill - 67) +
// field's name; past the 18 classes unknown). nullopt: memory not modelled.
std::optional<const char*> SkillTraitsCell(const game::GameDatabase& db, int32_t skill, int32_t field);

// The window's icon widget `id` about to be drawn with a frame its DEF does not have (QR-Q8-7: un44 / un32's 156 frames
// for a hero id 156..255; a skill icon past secskill.def's 87): the original's CSpriteFrame::Draw reads past the
// sequence's frame table (heap: a crash or garbage), so the case is refused. Frame -1 is the widget's "none".
void CheckIconFrame(const ScreenWorld& w, Window& window, int id);

// getBuildingName 0x4610e0: neutral buildings below 17 (15: the town's special slot 10), the town's special
// buildings 17..29, its dwellings 30..
const char* BuildingName(const game::GameTexts& t, int townType, int building);

// sprintf into the original's g_text-sized buffer (768 bytes) with one argument string.
std::string Format1(const char* format, const char* arg);

}  // namespace h3::ui::screens
