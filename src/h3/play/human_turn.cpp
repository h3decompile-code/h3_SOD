#include "h3/play/human_turn.h"
#include "h3/content/text.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_event_hero.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/map/newmap.h"
#include "h3/map/player_record.h"
#include "h3/adv/event_replay.h"

#include "h3/adv/adv_spells.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/env_sounds.h"
#include "h3/av/game_sound.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/town_buy.h"
#include "h3/game/hero_skills.h"
#include "h3/town/strips.h"
#include "h3/town/upgrade.h"
#include "h3/town/town_rules.h"
#include "h3/ui/screens/screen.h"
#include "h3/adv/ai_artifact.h"
#include "h3/game/hero_artifacts.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/adv/terrain_cost.h"
#include "h3/adv/env_sounds.h"

#include <iterator>
#include <climits>
#include <cstdio>
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/puzzle.h"
#include "h3/game/player_did.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/overlaid_player.h"
#include "h3/play/turn_worlds.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::play {

using map::kNotReproduced;
using map::MapCell;

namespace {

constexpr uint32_t kInBoat = 0x40000;
constexpr uint16_t kEntrance = 0x1000, kDiggable = 0x40;
constexpr int32_t kAngelWings = 72, kBootsOfLevitation = 90, kWater = 8;
constexpr int32_t kWalkLimit = 0xea5f;  // buildPath's limit for a hero on foot (59999)
constexpr int32_t kHotSeat = 3;          // g_mpNetProtocol of a hot seat game
constexpr int32_t kAccept = 0x7805;      // DIALOG_RETURN_ACCEPT
constexpr size_t kEndTurnPrompt = 56;    // genrltxt: "heroes can still move"
// genrltxt's rows of processSearch.
constexpr size_t kSearchNeedsFullMove = 57, kSearchBackpackFullFound = 58, kSearchFoundPrefix = 59,
                 kSearchNothingFound = 60, kSearchWater = 61, kSearchNotDiggable = 98, kSearchBackpackFull = 248;
constexpr int32_t kBackpackCapacity = 64, kHole = 124, kGrail = 2;
// The spells: genrltxt's rows, the spellbook's cancel, the special grounds, the cell's blocked flag.
constexpr size_t kDimensionDoorBlocked = 71, kTownPortalOccupied = 124, kTownPortalNoTown = 125,
                 kSpellNeedsMovement = 126, kSpellNotFromBoat = 136, kDimensionDoorLimit = 339, kGarrisonSpell = 685,
                 kNoTarget = 732, kCursedGroundHighLevel = 748;
constexpr int32_t kCancel = 0x7801, kCursedGround = 21, kGarrison = 33, kSpellViewEarth = 3, kSpellViewAir = 5,
                  kSpellScuttleBoat = 1, kBoatObject = 8;
constexpr size_t kScuttleFailed = 338;
constexpr uint16_t kBlockedCell = 0x100;
// The town screen: town::view's record (kTownScreen of the visits), handleMageGuildClick's rows and constants.
constexpr int32_t kTownScreenRecord = -103, kDecline = 0x7806, kSpellbook = 0, kGold = 6, kSpellbookPrice = 500,
                  kYogHero = 45, kYogCampaign = 14;
constexpr size_t kSpellbookCannotAfford = 214, kSpellbookPrompt = 215, kYogRejects = 737;
// The hero screen: the dismissal's question, the assembly's question; the hero and town object types.
constexpr size_t kDismissPrompt = 23, kAssemblePrompt = 733, kDisassemblePrompt = 734;
constexpr int32_t kStatDialogY = 28;  // PRIMARY_STAT_DIALOG_Y
constexpr int32_t kLooseButton = 0x7a, kTightButton = 0x7c, kFormationButton = 0x7e;
constexpr int32_t kHeroObject = 34, kTownObject = 98;
// The town screen's buildings, town types and texts.
constexpr int32_t kMageGuild1 = 0, kExtra1 = 22, kCastleTown = 0, kInfernoTown = 3, kStrongholdTown = 6,
                  kFortressTown = 7, kConfluxTown = 8, kBoatsLimit = 64, kGrailArtifact = 2, kGrailBuilding = 26;
constexpr size_t kTownHeroLimit = 19, kTownHeroNeedsArmy = 20, kBoatBuildBlocked = 52, kGateVisitorOnly = 127,
                 kGarrisonNoRoom = 276, kGrailHomePrompt = 598, kGrailLacksFaith = 674;
constexpr int kPortalNothing = 30;  // TCommand.txt: the Portal of Summoning has nothing to summon

// hero::isFlying(0) / canWalkOnWater(0): not in a boat, and the spell's power set or the artifact worn.
bool Flying(const game::HeroState& h, const game::HeroTables& t) {
    return !(h.flags & kInBoat) && (h.flyPower != -1 || game::WearsArtifact(h, kAngelWings, t));
}
bool WalksOnWater(const game::HeroState& h, const game::HeroTables& t) {
    return !(h.flags & kInBoat) && (h.waterwalkPower != -1 || game::WearsArtifact(h, kBootsOfLevitation, t));
}

// hero::canLand: the hero's cell is land for a hero out of a boat (water in one), may be dug (0x40), and holds no
// entrance that one cannot enter. nullopt: a cell or an object type past the tables.
std::optional<bool> CanLand(const game::HeroState& h, const adv::HeroContextWorld& w) {
    const map::MapBody& b = w.game->map.map.body;
    if (h.x < 0 || h.y < 0 || h.z < 0 || h.x >= b.size || h.y >= b.size) return std::nullopt;
    const size_t at = size_t((int64_t(h.z) * b.size + h.y) * b.size + h.x);
    if (at >= b.cells.size()) return std::nullopt;
    const MapCell& cell = b.cells[at];
    if ((cell.terrain == kWater) == !(h.flags & kInBoat)) return false;
    if (!(cell.flags & kDiggable)) return false;
    if (cell.flags & kEntrance) {
        if (!w.sw || !w.sw->types || cell.objectType < 0 || size_t(cell.objectType) >= w.sw->types->size())
            return std::nullopt;
        if (mod::BlocksLanding(cell.objectType, (*w.sw->types)[size_t(cell.objectType)].cannotEnter)) return false;
    }
    return true;
}

}  // namespace

HumanTurn::HumanTurn(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& hooks,
                     adv::VisitWindows* windows, const HumanConfig& config)
    : st_(st),
      data_(data),
      hooks_(hooks),
      session_(session),
      config_(config),
      turn_(std::make_unique<AiTurn>(st, *data.ai, session, hooks, st.currentPlayer)) {
    AiTurn::Worlds& w = turn_->worlds();
    w.vc.dialogs = hooks.dialogs;
    // A local human's turn shows checkEndGame's messages as normalDialog does (the computers' turns record them).
    // checkPlayerLoss's countdowns (playerData +0x3d) are the players' before its messages show (the original writes
    // them in place: a message inside a battle's checkEndGame sees them set).
    w.vc.show = [this, &hooks](const game::EndGameDialog& d) {
        KeepDeathCountdowns(st_, turn_->worlds().es);
        if (hooks.answer) hooks.answer(d);
    };
    w.vc.mpProtocol = data.mpProtocol;
    w.vc.localGamePos = data.localGamePos;
    w.vc.playerColors = data.playerColors;
    w.vc.resourceNames = data.resourceNames;
    w.vc.emptyPlayerName = data.emptyPlayerName;
    w.vw.windows = windows;
    w.vw.hire = &w.hire;
    w.hc.completeDraw = [this] {
        if (mapDrawn) mapDrawn();
    };
    w.hc.heroContextShown = [this](int32_t hero, bool routeShown) {
        if (heroContextShown) heroContextShown(hero, routeShown);
    };
    w.hc.contextScreen = [this](int32_t hero, const adv::HeroContextWorld::ContextScreen& s) {
        if (contextScreen) contextScreen(hero, s);
    };
    w.hc.elevationImage = [this](int32_t level, bool redraw) {
        if (elevationImage) elevationImage(level, redraw);
    };
    w.hc.environmentOrigin = [this](uint32_t center, int32_t reset) {
        if (environmentOrigin) environmentOrigin(center, reset);
    };
    w.hc.terrainMusic = [this](int32_t terrain) {
        if (terrainMusic) terrainMusic(terrain);
    };
    w.hc.forceMouseMove = [this] {
        if (forceMouseMove) forceMouseMove();
    };
    w.hc.eraseDraw = [this] {
        if (eraseDraw) eraseDraw();
    };
    w.hc.fizzleDraw = [this] {
        if (fizzleDraw) fizzleDraw();
    };
    w.hc.resourceDisplay = [this] {
        if (resourceDisplay) resourceDisplay();
    };
    w.hc.heroLocatorRedraw = [this] {
        if (heroLocatorShown) heroLocatorShown();
    };
    // hero::deallocate's mobilizeCurrHero(0, 0, 1) and hideRoute(0, 0, 0) (a dismissed or lost hero).
    w.oc.mobilize = [&w] {
        if (adv::MobilizeCurrHero(w.hc, 0, false, true) != 0) return int(kNotReproduced);
        return adv::HideRoute(w.hc, false, false, false);
    };
    w.oc.heroLost = [this] {
        if (heroLostShown) heroLostShown();
    };
    w.oc.heroLosing = [this] {
        if (heroLosingShown) heroLosingShown();
    };
    w.oc.fizzleDraw = [this] {
        if (fizzleDraw) fizzleDraw();
    };
    w.oc.townLost = [this] {
        if (townLostShown) townLostShown();
    };
    w.oc.heroDeallocated = [this] {
        if (heroDeallocatedShown) heroDeallocatedShown();
    };
}

HumanTurn::~HumanTurn() = default;

bool HumanTurn::GameOver() { return turn_->worlds().es.gameOver != 0; }

int HumanTurn::CheckEndGame(int32_t forceWin) {
    AiTurn::Worlds& w = turn_->worlds();
    turn_->Refresh();
    if (game::CheckEndGame(st_.game, forceWin, w.vc) != 0) return Refuse("checkEndGame");
    // checkPlayerLoss's countdowns (playerData +0x3d) back into the players' records, as Done does after a command: a
    // cheat's checkEndGame that ends the game never reaches Done (the won campaign scenario's save held -1 where the
    // original's had the 7 days its "last town" warning started).
    KeepDeathCountdowns(st_, w.es);
    return w.es.gameOver ? kStop : 0;
}

int HumanTurn::CommandCheckEndGame() {
    AiTurn::Worlds& w = turn_->worlds();
    if (game::CheckEndGame(st_.game, 0, w.vc) != 0) return Refuse("checkEndGame");
    KeepDeathCountdowns(st_, w.es);
    return 0;
}

int HumanTurn::ArtifactWin() {
    const int r = game::CheckForArtifactWin(st_.game, turn_->worlds().vc);
    if (r != 0 && r != 1) failed_ = "checkForArtifactWin";
    return r;
}

int HumanTurn::Refuse(const char* why) {
    failed_ = why;
    return kNotReproduced;
}

// normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0): a message to the local human (its m_dialogReturn is
// the answer's, read by nobody).
void HumanTurn::Message(const std::string& text) {
    game::EndGameDialog d;
    d.text = text;
    d.args = {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
    Dialog(d);
}

int32_t HumanTurn::Dialog(const game::EndGameDialog& d) {
    if (hooks_.dialogs) hooks_.dialogs->push_back(d);
    // host: answer — normalDialog GOG 0x4f6570 (the host shows the recorded box: App::ShowRecordedDialog)
    return hooks_.answer ? hooks_.answer(d) : kAccept;
}

// game::getLocalPlayerGamePos: the current player in a hot seat game, else g_localGamePos.
int32_t HumanTurn::LocalPlayer() const { return data_.mpProtocol == kHotSeat ? st_.currentPlayer : data_.localGamePos; }

// The tail of doAdvCommand after every command: no command, no last hover (m_lastHoverX and Y −1).
// not called: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 - VIEW_HERO's setInPopup(0) is the app's (L2B-B05).
int HumanTurn::Done(int v) {
    if (v != kNotReproduced) turn_->worlds().hc.adv->lastHoverX = -1;
    // checkEndGame's countdowns (a walk's battle or visit may start one) back into the players' records.
    const AiTurn::Worlds& w = turn_->worlds();
    KeepDeathCountdowns(st_, w.es);
    return v;
}

int HumanTurn::SelectHero(int32_t hero) {
    AiTurn::Worlds& w = turn_->worlds();
    // setHeroContext(the cell's hero, 0, !isLocalHuman, 1): the human is local.
    if (adv::SetHeroContext(w.hc, hero, 0, false, true) != 0) return Refuse("setHeroContext");
    return Done(0);
}

int HumanTurn::SelectTown(int32_t town) {
    AiTurn::Worlds& w = turn_->worlds();
    if (adv::SetTownContext(w.hc, town, false, true) != 0) return Refuse("setTownContext");
    return Done(0);
}

// advManager::doAdvCommand GOG 0x407b80, ADV_COMMAND_SELECT_HERO / SELECT_TOWN:
// setHeroContext(getCell(get_mouse_map_point())->m_extraInfo, 0, !g_currentPlayer->isLocalHuman(), 1), or
// setTownContext(that extra info, !isLocalHuman, 1). Inlined here: advManager::getCell GOG 0x4b1330 (no range check:
// the pointer is on the map).
int HumanTurn::SelectCommand(int32_t command, uint32_t point) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    const map::MapBody& b = g.map.map.body;
    const int64_t i = (int64_t(adv::PointZ(point)) * b.size + adv::PointY(point)) * b.size + adv::PointX(point);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("select: a cell past the map");
    const int32_t id = int32_t(b.cells[size_t(i)].setup);
    const bool wait = !LocalHuman(st_.currentPlayer);
    // not ported: type_obscuring_object::getObscuredTown GOG 0x4d7490 - only ADV_COMMAND_VIEW_OBSCURED_TOWN (6) calls it,
    // and no writer of m_advCommand stores 6 (the hover handlers set 1..5 and 8, processDeSelect 7): unreachable.
    if (command == 4) {
        if (adv::SetHeroContext(w.hc, id, 0, wait, true) != 0) return Refuse("setHeroContext");
    } else {
        if (adv::SetTownContext(w.hc, id, wait, true) != 0) return Refuse("setTownContext");
    }
    return Done(0);
}

// advManager::doAdvCommand GOG 0x407b80, ADV_COMMAND_SHIPYARD: showPointer, the pointer,
// doEventShipyard(getCell(point), point, g_currentPlayer->isLocalHuman()), then the screen.
// not ported: mouseManager::showPointer GOG 0x50d5b0 - the pointer (UI)
// not ported: mouseManager::setPointer GOG 0x50cca0 - the pointer (UI)
// not ported: advManager::updateRadar GOG 0x412c40 - the minimap (UI)
// not ported: advManager::completeDraw GOG 0x40f3f0 - the map view (UI)
// not ported: advManager::updateScreen GOG 0x40f270 - the screen (UI)
// not ported: soundManager::switchAmbientMusic GOG 0x59a1e0 - the music (sound)
// not called here: searchArray::buildPath GOG 0x56a0d0 - the walk arms' (HumanTurn::Walk calls adv::BuildPath)
// not called here: town::view GOG 0x5be210 - the VIEW_TOWN arm's town screen (its end: HumanTurn::TownClose)
// not called here: advManager::moveHero GOG 0x4805e0 - the walk arms' (HumanTurn::Walk)
// ui only: TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 - other arms' screen updates (the host's)
int HumanTurn::ShipyardCommand(uint32_t point) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    map::MapBody& b = g.map.map.body;
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index; the pointer is on the map).
    const int64_t i = (int64_t(adv::PointZ(point)) * b.size + adv::PointY(point)) * b.size + adv::PointX(point);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("shipyard: a cell past the map");
    const int v = adv::DoEventShipyard(w.vw, &b.cells[size_t(i)], point, LocalHuman(st_.currentPlayer));
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    if (v != 0) return Refuse(w.vw.refused ? w.vw.refused : "doEventShipyard");
    return Done(w.es.gameOver ? kStop : 0);
}

int HumanTurn::ShowRouteTo(uint32_t target) {
    map::NewMapGame& g = st_.game;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("a route without a hero");
    game::HeroState& h = g.heroes[size_t(id)];
    h.destX = adv::PointX(target);
    h.destY = adv::PointY(target);
    h.destZ = int16_t(adv::PointZ(target));
    if (adv::ShowRoute(turn_->worlds().hc) != 0) return Refuse("showRoute");
    return 0;  // processMapSelect returns before doAdvCommand: no tail
}

adv::HeroContextWorld& HumanTurn::ContextWorld() { return turn_->worlds().hc; }
int HumanTurn::TeleportForTest(int32_t hero, uint32_t point) {
    return adv::TeleportTo(turn_->worlds().spells, hero, point, false, true, false);
}
int HumanTurn::NetDefenderCombat(int32_t leftHero, uint32_t point, int32_t rightPlayer, int32_t rightTown,
                                 int32_t rightHero, combat::AiArmy& rightArmy, int32_t seed, int& winner,
                                 adv::VisitWorld::HumanBattleResult* result) {
    return adv::NetDefenderCombat(st_.game, turn_->worlds().vw, leftHero, point, rightPlayer, rightTown, rightHero,
                                  rightArmy, seed, winner, result);
}
adv::AdvStepWorld& HumanTurn::StepWorld() { return turn_->worlds().step; }
uint32_t HumanTurn::LevelSeed() { return turn_->worlds().lev.lastSeed; }

int HumanTurn::Sleep() {
    map::NewMapGame& g = st_.game;
    adv::HeroContextWorld& hc = turn_->worlds().hc;
    const int32_t local = LocalPlayer();
    if (local < 0 || local >= map::kPlayerCount) return Refuse("sleep: the local player");
    map::PlayerState& p = g.players[size_t(local)];
    if (p.currentHero == -1) return 0;
    if (p.currentHero < 0 || size_t(p.currentHero) >= g.heroes.size()) return Refuse("sleep: the current hero");
    game::HeroState& sleeper = g.heroes[size_t(p.currentHero)];
    const game::Doing doing(game::Did::kSleep, p.currentHero);
    sleeper.isSleeping = !sleeper.isSleeping;
    if (sleeper.isSleeping) {
        if (adv::HideRoute(hc, true, false, true) != 0) return Refuse("hideRoute");
        const std::optional<int32_t> next = adv::NextHero(hc, local);
        if (!next) return Refuse("nextHero");
        if (adv::SetHeroContext(hc, *next, 0, false, true) != 0) return Refuse("setHeroContext");
    }
    // setSleepImage and checkDimNextHeroBut: the screen.
    return 0;
}

std::optional<bool> HumanTurn::EndTurnAsks() {
    if (st_.game.tutorial) return false;
    // hasMobileHero; with HD+ the watched player's (0x409c84).
    const std::optional<int32_t> next =
        adv::NextHero(turn_->worlds().hc, mod::ShownPlayer(st_.currentPlayer, session_.curWatchPlayer));
    if (!next) return std::nullopt;
    return *next != -1 && config_.moveReminder;
}

std::optional<bool> HumanTurn::EndTurn(int32_t answer) {
    const std::optional<bool> asks = EndTurnAsks();
    if (!asks) {
        failed_ = "hasMobileHero";
        return std::nullopt;
    }
    if (!*asks) return true;
    if (hooks_.dialogs) {
        game::EndGameDialog d;
        const std::vector<std::string>& general = data_.ai->texts->general;
        d.text = kEndTurnPrompt < general.size() ? general[kEndTurnPrompt] : "";
        d.args = {2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
        hooks_.dialogs->push_back(d);
    }
    return answer == kAccept;
}

int HumanTurn::ReplayEvents(int32_t& walkSpeed, bool ownTurn) {
    adv::ReplayWorld rw;
    rw.ownTurn = ownTurn;
    rw.walkSpeed = walkSpeed;
    rw.screen = [this] {
        if (mapDrawn) mapDrawn();
    };
    rw.getEvent = replayInput;
    rw.eventKey = replayKey;
    rw.playerDefeated = replayDefeat;
    const int r = turn_->PlayRecordedEvents(rw);
    walkSpeed = rw.walkSpeed;
    replayInterrupted = rw.interrupted;
    if (r != 0) return Refuse(rw.failed ? rw.failed : "playRecordedEvents");
    return Done(0);
}

int HumanTurn::HdRepairMap() { return turn_->HdRepairMap() == 0 ? 0 : Refuse("HD's repair of the map"); }

bool HumanTurn::ReplayAvailable() const {
    return adv::ReplayAvailable(st_.game, turn_->worlds().hc.localPlayer);
}

int HumanTurn::Dig() {
    // processSearch(-1, -1, -1) of a human player (AiTurn::ProcessSearch).
    const int32_t id = st_.game.players[size_t(st_.currentPlayer)].currentHero;  // g_game->getCurrHero
    if (id == -1) return 0;
    AiTurn::SearchHooks sh;
    const game::Doing doing(game::Did::kDig, id);
    sh.message = [this](const std::string& text) { Message(text); };
    sh.localPlayer = LocalPlayer();
    sh.heroDimmed = heroDimmed;
    sh.bottomView = digBottomView;
    sh.ambientMusic = digMusic;
    const int v = turn_->ProcessSearch(-1, -1, -1, sh);
    digs_ += sh.digs;
    if (v != 0) return Refuse(sh.failed ? sh.failed : "processSearch");
    return 0;
}

int HumanTurn::Search(int32_t x, int32_t y, int32_t z) {
    AiTurn::SearchHooks sh;
    sh.localPlayer = LocalPlayer();
    sh.heroDimmed = heroDimmed;
    const int v = turn_->ProcessSearch(x, y, z, sh);
    digs_ += sh.digs;
    if (v != 0) return Refuse(sh.failed ? sh.failed : "processSearch");
    return 0;
}

// advManager::checkCastSpell 0x41c2f0 (0x41c470) and the human's arms of castSpell 0x41c490 (0x41c610).
int HumanTurn::CastSpell(const SpellWindows& c) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::HeroContextWorld& hc = w.hc;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id == -1) return 0;
    if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("cast: the current hero");
    if (adv::MobilizeCurrHero(hc, 0, false, true) != 0) return Refuse("mobilizeCurrHero");
    // completeDraw, updateScreen, the pointer; the spellbook (TSpellbookWindow, the adventure context).
    // ui only: TSpellbookWindow::TSpellbookWindow GOG 0x59bdf0 and ~TSpellbookWindow GOG 0x59c8f0 - the app's
    // Game::CastSpell runs the book (after this mobilize, done there first) and passes its pick in c.spell.
    if (c.spell == kCancel) return 0;
    game::HeroState& h = g.heroes[size_t(id)];
    const std::vector<std::string>& general = data_.ai->texts->general;
    auto text = [&general](size_t row) { return row < general.size() ? general[row] : std::string(); };
    std::vector<adv::HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    const std::optional<int32_t> special =
        adv::SpecialTerrainObjectType(h, g.map.map.body, g.map.map.objects, under);
    if (!special) return Refuse("cast: getSpecialTerrainObjectType");
    const int32_t ground = *special;
    int v = 0;
    if (ground == kCursedGround) {
        const std::vector<game::SpellInfo>& spells = *w.vw.own->tables->spells;
        if (c.spell < 0 || size_t(c.spell) >= spells.size()) return Refuse("cast: a spell past the table");
        if (spells[size_t(c.spell)].level > 1)
            Message(text(kCursedGroundHighLevel));
        else
            v = Cast(c);
    } else if (ground == kGarrison) {
        Message(text(kGarrisonSpell));
    } else {
        v = Cast(c);
    }
    // updBottomView: the screen.
    return v;
}

// castSpell(spell) for the local human's current hero.
int HumanTurn::Cast(const SpellWindows& c) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::AdvSpellWorld& sw = w.spells;
    game::HeroState& h = g.heroes[size_t(g.players[size_t(st_.currentPlayer)].currentHero)];
    const game::Doing doing(game::Did::kCast, h.id, -1, c.spell);
    const std::optional<int32_t> level = adv::HeroSpellLevel(h, c.spell, sw);
    if (!level) return Refuse("cast: getSpellLevel");
    ++casts_;
    sw.general = &data_.ai->texts->general;
    sw.message = [this](const std::string& t) { Message(t); };
    switch (c.spell) {
    case kSpellViewEarth:
    case kSpellViewAir:
        // launchSample("view.wav", -1, 3); viewWorld(spell, level): the window (the view flags, the scale) after
        // demobilizeCurrHero(0, 1); then the mana.
        av::LaunchSample("view.wav", av::kNoTimeLimit, av::kSampleChannel);
        if (adv::DemobilizeCurrHero(w.hc, false, true) != 0) return Refuse("demobilizeCurrHero");
        if (c.viewWorld) c.viewWorld(c.spell, *level);
        if (adv::UseSpell(h, c.spell, sw) != 0) return Refuse("useSpell");
        return 0;
    case kSpellScuttleBoat:
        return ScuttleBoat(c, *level);
    case adv::kSpellDimensionDoor:
        return DimensionDoor(c, *level);
    case adv::kSpellTownPortal:
        return TownGate(c, *level);
    default: {
        const int v = adv::CastSpell(sw, c.spell);
        g.lastSeed = w.lev.lastSeed;
        turn_->Refresh();
        if (v != 0) return Refuse("castSpell");
        return 0;
    }
    }
}

// advManager::dimensionDoor 0x41d090 (0x41d210).
int HumanTurn::DimensionDoor(const SpellWindows& windows, int32_t level) {
    // host: radarShown - advManager::updateRadar GOG 0x413790 (1, 1, 0, 0, 0) after the blocked message and before the
    // no-target one (the teleport's own: TeleportTo's teleportShown).
    // not called here: hero::getSpellLevel GOG 0x4e5080 - Cast passes HeroSpellLevel(h, DD) of the same hero and
    // state (nothing written between); the original ignores its parameter and reads it again.
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::AdvContext& a = *w.hc.adv;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    game::HeroState& h = g.heroes[size_t(id)];
    const std::vector<std::string>& general = data_.ai->texts->general;
    auto text = [&general](size_t row) { return row < general.size() ? general[row] : std::string(); };
    const bool localHuman = LocalHuman(h.owner);
    if (h.movement <= 0) {
        if (localHuman) Message(text(kSpellNeedsMovement));
        return 0;
    }
    const std::optional<int32_t> limit = game::SpellEffectAt(*w.vw.own->tables->spells, adv::kSpellDimensionDoor, level);
    if (!limit) return Refuse("dimension door: the spell's limit");
    if (h.dimDoorCastCount >= *limit) {
        if (localHuman) {
            char buf[512];
            std::snprintf(buf, sizeof buf, text(kDimensionDoorLimit).c_str(), game::HeroNameText(h).c_str());
            Message(buf);
        }
        return 0;
    }
    // TDimensionDoorWindow: the last hovered cell of the view (m_lastHoverX/Y) and a click on an allowed one (neither
    // blocked nor an entrance: m_dialogReturn 1).
    SpellWindows c = windows;
    // host: pickCell - TDimensionDoorWindow::TDimensionDoorWindow GOG 0x4916f0, heroWindow::doModal GOG 0x5ff460 (0)
    // host: pickCell - TDimensionDoorWindow::~TDimensionDoorWindow GOG 0x491890
    if (c.pickCell) c.pickCell(adv::kSpellDimensionDoor, c);
    doorReturn_ = 0;
    if (c.hovered) {
        a.lastHoverX = c.hoverX;
        lastHoverY_ = c.hoverY;
        const std::optional<bool> allowed = DoorAllowed(c.hoverX, c.hoverY);
        if (!allowed) return Refuse("dimension door: the hovered cell");
        doorReturn_ = c.click && *allowed ? 1 : 0;
    }
    const uint32_t point = adv::MouseMapPoint(a.radarOrigin, a.lastHoverX, lastHoverY_);
    const map::MapBody& body = g.map.map.body;
    // Inlined here: type_point::isValid GOG 0x4b1330
    const bool valid = adv::PointX(point) >= 0 && adv::PointX(point) < g.map.scenario.mapWidth &&
                       adv::PointY(point) >= 0 && adv::PointY(point) < g.map.scenario.mapHeight;  // isValid
    if (valid && doorReturn_ == 1) {
        const int64_t at = (int64_t(adv::PointZ(point)) * body.size + adv::PointY(point)) * body.size + adv::PointX(point);
        if (at >= int64_t(body.cells.size())) return Refuse("dimension door: the cell");
        const bool water = body.cells[size_t(at)].terrain == kWater;
        if (((h.flags & kInBoat) && !water) || (!(h.flags & kInBoat) && water)) {
            if (localHuman) Message(text(kDimensionDoorBlocked));
            if (radarShown) radarShown();
            // wzx_HW (LoHooks 0x41d3a4 / 0x41d4c3, handler 0x10006800): the refused cast ends here - no movement, spell
            // points or cast counted, no reseed.
            if (mod::HdMapRules()) {
                mod::NoteChange("wzx_HW: a refused Dimension Door is free");
                return 0;
            }
        } else {
            if (battleDoor) battleDoor(point);
            // teleportTo(who, destination, traits.m_sample, 0, 1, 0)
            if (adv::TeleportTo(w.spells, id, point, false, true, false,
                                adv::SpellSample(w.spells, adv::kSpellDimensionDoor)) != 0)
                return Refuse("teleportTo");
            ++teleports_;
        }
        h.movement -= level == 3 ? 200 : 300;
        if (h.movement < 0) h.movement = 0;
        if (mod::SodSpLoaded()) {
            // SoD_SP (LoHook 0x41d433, handler 0x10004770): the cost is m_manaCost[level] at the cast's mastery (the
            // level argument), with no "below 1 is 1", instead of getManaCost at the terrain after the teleport.
            const std::optional<int32_t> cost =
                game::SpellCostAt(*w.vw.own->tables->spells, adv::kSpellDimensionDoor, level);
            if (!cost) return Refuse("dimension door: SoD_SP's cost");
            const std::optional<int32_t> plain = adv::HeroSpellCost(h, adv::kSpellDimensionDoor, w.spells);
            if (plain && *plain != *cost) mod::NoteChange("SoD_SP: Dimension Door's cost");
            adv::UseSpellCost(h, *cost, *w.spells.context);
        } else {
            // Inlined here: hero::getManaCost GOG 0x4e5240 (spell) and hero::getSpecialTerrain GOG 0x4e4fa0, inside adv::UseSpell.
            if (adv::UseSpell(h, adv::kSpellDimensionDoor, w.spells) != 0) return Refuse("useSpell");
        }
        // host: heroLocatorShown - TAdventureMapWindow::updateHeroLocator GOG 0x403560 (-1, 1, 1) after useSpell's own
        if (heroLocatorShown) heroLocatorShown();
        // Inlined here: advManager::reseed GOG 0x40ec80 (m_seedingValid = 0).
        a.seeding.calculated = 0;  // reseed
        ++h.dimDoorCastCount;
        g.lastSeed = w.lev.lastSeed;
        turn_->Refresh();
        return 0;
    }
    if (radarShown) radarShown();
    Message(text(kNoTarget));
    return 0;
}

// advManager::getCell(get_mouse_map_point()): the view's hovered cell over the radar origin (cell 0 for a point
// type_point::isValid refuses). Null: past the cells.
MapCell* HumanTurn::HoverCell(int32_t hoverX, int32_t hoverY) const {
    map::NewMapGame& g = st_.game;
    const adv::AdvContext& a = *turn_->worlds().hc.adv;
    const uint32_t p = adv::MouseMapPoint(a.radarOrigin, hoverX, hoverY);
    // Inlined here: advManager::getCell GOG 0x412bd0 (with type_point::isValid GOG 0x4b1330 as the bounds)
    map::MapBody& body = g.map.map.body;
    size_t at = 0;
    if (adv::PointX(p) >= 0 && adv::PointX(p) < g.map.scenario.mapWidth && adv::PointY(p) >= 0 &&
        adv::PointY(p) < g.map.scenario.mapHeight)
        at = size_t((int64_t(adv::PointZ(p)) * body.size + adv::PointY(p)) * body.size + adv::PointX(p));
    return at < body.cells.size() ? &body.cells[at] : nullptr;
}

std::optional<bool> HumanTurn::DoorAllowed(int32_t hoverX, int32_t hoverY) const {
    const MapCell* cell = HoverCell(hoverX, hoverY);
    if (!cell) return std::nullopt;
    return !(cell->flags & kBlockedCell) && !(cell->flags & kEntrance);
}

// advManager::skuttleBoat 0x41cdf0 (0x41cf70): TSkuttleBoatWindow (the view's last hovered cell; a click on a boat's
// trigger cell ends it with 1), else the "no target" message; sRandom(1, 100) within the mastery's chance scuttles
// the boat (restoreCell, unallocated; the fizzle is the screen's; reseed), else a local human's message; the mana.
int HumanTurn::ScuttleBoat(const SpellWindows& windows, int32_t level) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::AdvContext& a = *w.hc.adv;
    SpellWindows c = windows;  // TSkuttleBoatWindow
    // host: pickCell - TSkuttleBoatWindow::TSkuttleBoatWindow GOG 0x491af0, heroWindow::doModal GOG 0x5ff460 (0)
    // host: pickCell - TSkuttleBoatWindow::~TSkuttleBoatWindow GOG 0x491c90
    if (c.pickCell) c.pickCell(kSpellScuttleBoat, c);
    doorReturn_ = 0;
    if (c.hovered) {
        a.lastHoverX = c.hoverX;
        lastHoverY_ = c.hoverY;
        const MapCell* cell = HoverCell(c.hoverX, c.hoverY);
        if (!cell) return Refuse("scuttle boat: the hovered cell");
        doorReturn_ = c.click && cell->objectType == kBoatObject && (cell->flags & kEntrance) ? 1 : 0;
    }
    if (doorReturn_ == 0) {
        Message(GeneralText(kNoTarget));
        return 0;
    }
    game::HeroState& h = g.heroes[size_t(g.players[size_t(st_.currentPlayer)].currentHero)];
    const std::optional<int32_t> chance = game::SpellEffectAt(*w.vw.own->tables->spells, kSpellScuttleBoat, level);
    if (!chance) return Refuse("scuttle boat: the chance");
    if (g.rng.Range(1, 100) <= *chance) {
        const MapCell* cell = HoverCell(a.lastHoverX, lastHoverY_);
        std::vector<map::Boat>& boats = g.map.map.objects.boats;
        if (!cell || cell->setup >= boats.size()) return Refuse("scuttle boat: the boat");
        map::Boat& b = boats[cell->setup];
        // SoD_SP (LoHook 0x41d093, handler 0x10005040): game::recordHideBoat(boat, 1, caster) before restoreCell.
        if (mod::SodSpLoaded()) {
            adv::RecordBoat(g, w.hc.localPlayer, map::PlayRecord::kHideBoat, int32_t(cell->setup), 1, h.id, 0);
            mod::NoteChange("SoD_SP: Scuttle Boat's record");
        }
        // loadPlaySample(traits.m_sample) before the fizzle, waitEndSample after the reseed.
        const int32_t sample = av::LoadPlaySample(adv::SpellSample(w.spells, kSpellScuttleBoat));
        if (!map::RestoreCell(b, g.map.map.body, &g.towns)) return Refuse("scuttle boat: restoreCell");
        // The boat's fizzle (m_x / m_y shorts): saveFizzleSourceX, completeDraw(0), fizzleForwardX.
        adv::BoatFizzle(w.hc, int16_t(b.x), int16_t(b.y), false);
        b.active = 0;
        // Inlined here: advManager::reseed GOG 0x40ec80 (m_seedingValid = 0).
        a.seeding.calculated = 0;  // reseed
        av::WaitEndSample(sample, av::kNoTimeLimit);
        ++scuttled_;
    } else if (LocalHuman(h.owner)) {
        char buf[512];
        std::snprintf(buf, sizeof buf, GeneralText(kScuttleFailed).c_str(), game::HeroNameText(h).c_str());
        Message(buf);
    }
    // Inlined here: hero::getManaCost GOG 0x4e5240 (spell) and hero::getSpecialTerrain GOG 0x4e4fa0, inside adv::UseSpell.
    if (adv::UseSpell(h, kSpellScuttleBoat, w.spells) != 0) return Refuse("useSpell");
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    return 0;
}

std::optional<int32_t> HumanTurn::SpellbookTerrain() const {
    const map::NewMapGame& g = st_.game;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id == -1) return -1;  // getCurrHero: NULL only for -1
    // OOR-12: any other id outside the heroes (a hacked save's m_currHeroId) is &m_heroes[id] read unchecked: refused.
    if (id < 0 || size_t(id) >= g.heroes.size()) return std::nullopt;
    std::vector<adv::HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    return adv::SpecialSpellTerrain(g.heroes[size_t(id)], g.map.map.body, g.map.map.objects, under);
}

std::optional<std::vector<int32_t>> HumanTurn::CastableSpells() const {
    const map::NewMapGame& g = st_.game;
    std::vector<int32_t> spells;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id == -1) return spells;
    if (id < 0 || size_t(id) >= g.heroes.size()) return std::nullopt;  // OOR-12: m_heroes[id] unchecked: refused
    const game::HeroState& h = g.heroes[size_t(id)];
    const std::optional<int32_t> terrain = SpellbookTerrain();
    if (!terrain) return std::nullopt;
    for (int32_t s = 0; s <= adv::kSpellTownPortal; ++s) {
        if (!h.availableSpells[s]) continue;
        const std::optional<int32_t> cost = adv::SpellCost(h, s, nullptr, *terrain, *turn_->worlds().vw.own->tables);
        if (!cost) return std::nullopt;
        if (*cost <= h.spellPoints) spells.push_back(s);
    }
    return spells;
}

std::vector<int32_t> HumanTurn::GateTowns() const {
    const map::NewMapGame& g = st_.game;
    std::vector<int32_t> towns;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id < 0 || size_t(id) >= g.heroes.size()) return towns;
    const int32_t owner = g.heroes[size_t(id)].owner;
    for (size_t i = 0; i < g.towns.size(); ++i)
        if (game::OnSameTeam(g, owner, g.towns[i].owner) && g.towns[i].visitingHero == -1) towns.push_back(int32_t(i));
    return towns;
}

// townGate's movementCost[level] (GOG 0x41d3d5: mov eax, [ebp + eax·4 - 0x40], no range check). The frames, from
// the asm: townGate (GOG 0x41d360) has the table at ebp-0x40, this at ebp-0x30, &akSpellTraits[TOWN_PORTAL] at
// ebp-0x2c (both written before the read), the cost itself at ebp-0x28 (written after it), its other locals
// uninitialized, the SEH record at ebp-0xc..-4 (the link, the handler 0x6279ab, the try level -1), then the saved
// EBP, the return address into castSpell 0x41c861 and the level argument; below the locals the registers it saved:
// EBX (castSpell's this), ESI (the hero's record), EDI (the level). castSpell (GOG 0x41c490, EBP = townGate's + 0x20)
// saved EDI (checkCastSpell's this) and ESI (the hero's record) and EBX (checkCastSpell's caller's), has two unused
// locals, then its saved EBP, the return address 0x41c465 and its argument, the spell. checkCastSpell (GOG 0x41c2f0,
// EBP = castSpell's + 0xec) saved its caller's EDI and ESI, holds the spellbook window's leftovers in its locals,
// then its SEH record (the link, the handler 0x62794b, the try level back at -1) and its caller's frame. Slot k is
// [townGate's ebp + 4k - 0x40].
namespace gate_frame {
// Slots (the level as an index into movementCost: [townGate's ebp + 4 level - 0x40]).
constexpr int32_t kSavedEdi = -34, kSavedEsi = -33, kSavedEbx = -32;   // townGate's saved registers
constexpr int32_t kThis = 4, kTraits = 5;                              // townGate's locals written before the read
constexpr int32_t kSehLink = 13, kSehHandler = 14, kTryLevel = 15;     // townGate's SEH record
constexpr int32_t kSavedEbp = 16, kReturn = 17, kLevelArg = 18;        // townGate's frame pointer, return, argument
constexpr int32_t kCastSavedEdi = 19, kCastSavedEsi = 20;              // castSpell's saved registers
constexpr int32_t kCastSavedEbp = 24, kCastReturn = 25, kCastSpellArg = 26;
constexpr int32_t kCheckSehHandler = 81, kCheckTryLevel = 82;          // checkCastSpell's SEH record
// Their values.
constexpr uint32_t kMovementCost[4] = {300, 300, 300, 200};
constexpr uint32_t kHeroRecords = 0x21620, kHeroRecordSize = 0x492, kTraitsSize = 0x88;  // g_game's heroes, akSpellTraits
constexpr uint32_t kSehHandlerVa = 0x6279ab, kReturnVa = 0x41c861;       // townGate's
constexpr uint32_t kCastReturnVa = 0x41c465, kCheckSehHandlerVa = 0x62794b;
constexpr uint32_t kNoTryLevel = 0xffffffffu;
constexpr uint32_t kSehLinkBelowCheckFrame = 0xc, kCastFrameBelowCheckFrame = 0xec;  // from checkCastSpell's EBP
}  // namespace gate_frame

uint32_t HumanTurn::TownGateFrameWord(const SpellWindows& c, int32_t level, int32_t hero) {
    using namespace gate_frame;
    if (level >= 0 && level < int32_t(std::size(kMovementCost))) return kMovementCost[level];
    const uint32_t heroRecord = c.gate.game + kHeroRecords + kHeroRecordSize * uint32_t(hero);
    switch (level) {
    case kSavedEdi:  // castSpell's level
    case kLevelArg:
        return uint32_t(level);
    case kSavedEsi:
    case kCastSavedEsi:  // checkCastSpell's current hero
        return heroRecord;
    case kSavedEbx:      // castSpell's this
    case kThis:
    case kCastSavedEdi:  // checkCastSpell's this
        return c.gate.advManager;
    case kTraits: return c.gate.spellTraits + kTraitsSize * uint32_t(adv::kSpellTownPortal);
    case kSehHandler: return kSehHandlerVa;
    case kTryLevel:       // the town gate window not built yet
    case kCheckTryLevel:  // checkCastSpell's spellbook window destroyed
        return kNoTryLevel;
    case kReturn: return kReturnVa;
    case kCastReturn: return kCastReturnVa;
    case kCastSpellArg: return uint32_t(adv::kSpellTownPortal);
    case kCheckSehHandler: return kCheckSehHandlerVa;
    default: break;
    }
    if (c.gate.word) return c.gate.word(level);
    // Stand-ins for the process's stack: the SEH link (checkCastSpell's record) and the saved frame pointers.
    switch (level) {
    case kSehLink: return c.gate.checkFrame - kSehLinkBelowCheckFrame;
    case kSavedEbp: return c.gate.checkFrame - kCastFrameBelowCheckFrame;  // castSpell's EBP
    case kCastSavedEbp: return c.gate.checkFrame;
    default: return 0;  // an uninitialized word (the original's stack garbage)
    }
}

int32_t TownGateDistance(const game::HeroState& h, const game::TownState& t) {
    const uint32_t from = adv::MakePoint(h.x, h.y, h.z), to = adv::MakePoint(t.x, t.y, t.z);
    const int32_t dx = adv::PointX(from) - adv::PointX(to);
    const int32_t dy = adv::PointY(from) - adv::PointY(to);
    constexpr int32_t kOtherLevelDistance = 3;
    const int32_t levels = mod::HdMapRules() ? std::abs(int32_t(h.z) - int32_t(t.z)) : 0;
    return dx * dx + dy * dy + kOtherLevelDistance * levels;
}

// advManager::townGate 0x41d360 (0x41d4e0).
int HumanTurn::TownGate(const SpellWindows& c, int32_t level) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    game::HeroState& h = g.heroes[size_t(id)];
    const std::vector<std::string>& general = data_.ai->texts->general;
    auto text = [&general](size_t row) { return row < general.size() ? general[row] : std::string(); };
    const bool localHuman = LocalHuman(h.owner);
    const int32_t cost = int32_t(TownGateFrameWord(c, level, id));
    ++gateReads_;
    gateCost_ = uint32_t(cost);
    if (h.movement < cost) {
        if (localHuman) Message(text(kSpellNeedsMovement));
        return 0;
    }
    int32_t towns = 0;
    for (const game::TownState& t : g.towns) towns += game::OnSameTeam(g, h.owner, t.owner) ? 1 : 0;
    if (towns == 0) {
        if (localHuman) Message(text(kTownPortalNoTown));
        return 0;
    }
    if (h.flags & kInBoat) {
        if (localHuman) Message(text(kSpellNotFromBoat));
        return 0;
    }
    int32_t selected = -1;
    if (level >= 2) {
        // TTownGateWindow over the team's towns without a visitor: the chosen one, or -1.
        const std::vector<int32_t> list = GateTowns();
        // host: pickTown - TTownGateWindow::TTownGateWindow GOG 0x5c1ab0, addTown GOG 0x5c2400 (each town),
        // host: pickTown - TTownGateWindow::doModal GOG 0x5c2770, ~TTownGateWindow GOG 0x5c2370
        const int32_t index = c.pickTown ? c.pickTown(list) : c.townIndex;
        selected = index >= 0 && size_t(index) < list.size() ? list[size_t(index)] : -1;
    } else {
        int32_t best = INT32_MAX;
        for (size_t i = 0; i < g.towns.size(); ++i) {
            const game::TownState& t = g.towns[i];
            if (!game::OnSameTeam(g, h.owner, t.owner)) continue;
            const int32_t d = TownGateDistance(h, t);
            if (d < best) {
                best = d;
                selected = int32_t(i);
            }
        }
    }
    if (selected == -1) return 0;
    game::TownState& t = g.towns[size_t(selected)];
    if (t.visitingHero != -1) {
        if (localHuman) Message(text(kTownPortalOccupied));
        return 0;
    }
    // HD.SoD (LoHooks 0x41d4e0 / 0x41d98b): below level 2 (the nearest town) the question with the town's name; not OK: the cast
    // ends here (no teleport, spells, movement or mana).
    if (mod::TownPortalConfirm(level)) {
        constexpr size_t kQuestionBuffer = 512;  // ours; HD formats into its own sprintf buffer
        char question[kQuestionBuffer];
        // HD's text of its language file, ours from lang/<code>.json; without the language files HD's English one. The
        // town's name is in the game's code page already: it goes in after the conversion.
        const std::string format = content::Texts().Find(content::kCoreOwner, "hd.townPortal.confirm")
                                       ? content::CoreGameText("hd.townPortal.confirm", {{"town", "%s"}})
                                       : std::string(mod::kHdTownPortalConfirmation);
        std::snprintf(question, sizeof question, format.c_str(), t.name.c_str());
        // host: confirmTownPortal - normalDialog GOG 0x4f6570 (the text, 2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0)
        if (!(c.confirmTownPortal ? c.confirmTownPortal(question) : c.portalAnswer)) return 0;
    }
    const uint32_t point = adv::MakePoint(t.x, t.y, t.z);
    // SoD_SP (LoHooks 0x41d9d4 / 0x41da12, handlers 0x100047f0 / 0x10004880): the mana is charged here, at the special
    // terrain before the teleport, the cost truncated to 16 bits (movzx), and not after it.
    const bool chargedBefore = mod::SodSpLoaded();
    std::optional<int32_t> before;
    if (chargedBefore) {
        before = adv::HeroSpellCost(h, adv::kSpellTownPortal, w.spells);
        if (!before) return Refuse("town gate: SoD_SP's cost");
        adv::UseSpellCost(h, *before & 0xffff, *w.spells.context);
    }
    // teleportTo(who, the town's location, traits.m_sample, 0, 1, 0)
    if (adv::TeleportTo(w.spells, id, point, false, true, false, adv::SpellSample(w.spells, adv::kSpellTownPortal)) != 0)
        return Refuse("teleportTo");
    ++teleports_;
    // town::giveSpells(0).
    map::TownWorld tw = adv::PlayTownWorld(g, *w.vw.own);
    tw.spells = w.vw.own->tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
    hp.rus = w.vw.own->rus;
    if (map::GiveTownSpells(t, -1, hp) != 0) return Refuse("giveSpells");
    h.movement = int32_t(uint32_t(h.movement) - uint32_t(cost));  // a frame word as the cost: the sub wraps
    if (h.movement < 0) h.movement = 0;
    if (!chargedBefore) {
        // Inlined here: hero::getManaCost GOG 0x4e5240 (spell) and hero::getSpecialTerrain GOG 0x4e4fa0, inside adv::UseSpell.
        if (adv::UseSpell(h, adv::kSpellTownPortal, w.spells) != 0) return Refuse("useSpell");
    } else {
        const std::optional<int32_t> after = adv::HeroSpellCost(h, adv::kSpellTownPortal, w.spells);
        if (after && (*after != (*before & 0xffff))) mod::NoteChange("SoD_SP: Town Portal's cost");
    }
    // host: heroLocatorShown - TAdventureMapWindow::updateHeroLocator GOG 0x403560 (-1, 1, 1) after useSpell's own
    if (heroLocatorShown) heroLocatorShown();
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    const int won = game::CheckForArtifactTransportWin(g, id, t.x, t.y, t.z, w.vc);
    if (won == kNotReproduced) return Refuse("checkForArtifactTransportWin");
    if (won) {
        if (game::CheckEndGame(g, 0, w.vc) != 0) return Refuse("checkEndGame");
        KeepDeathCountdowns(st_, w.es);
        if (w.es.gameOver) return kStop;
    }
    return 0;
}

// The town screen's world (h3/town/town_services.h) for the local human.
town::ServicesWorld HumanTurn::Services(map::OwnedArtifactContext& oc, game::HeroWorld& hw) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    hw = map::HeroWorldOf(g, w.vw.own->rus);
    oc.tables = w.vw.own->tables;
    oc.world = &hw;
    oc.players = &g.players;
    oc.header = &g.map.header;
    oc.isDead = &g.isDead;
    oc.activePlayerSet = st_.currentPlayer >= 0;
    oc.currentPlayer = st_.currentPlayer;
    oc.bigCampaignIndex = g.bigCampaignIndex;
    oc.campaignMapIndex = g.campaignMapIndex;
    oc.localPlayer = LocalPlayer();
    oc.checkArtifactWin = [&g, &w] { return game::CheckForArtifactWin(g, w.vc); };
    town::ServicesWorld s;
    s.game = &g;
    s.buy = &w.buy;
    s.artifacts = &oc;
    s.hire = &w.hire;
    s.currentPlayer = st_.currentPlayer;
    s.currentLocalHuman = LocalHuman(st_.currentPlayer);
    s.localPlayer = LocalPlayer();
    s.inCampaign = g.campaign != 0;
    return s;
}

std::string HumanTurn::GeneralText(size_t row) const {
    const std::vector<std::string>& general = data_.ai->texts->general;
    return row < general.size() ? general[row] : std::string();
}

// townManager::newStrips: the strips rebuilt; with a visitor and the mage guild (built or included) the town's
// giveSpells(0).
int HumanTurn::NewStrips(int32_t town) {
    const game::TownState& t = st_.game.towns[size_t(town)];
    if (t.visitingHero == -1 || !(t.builtIncluded & game::BuildingBit(kMageGuild1))) return 0;
    return GiveSpells(town);
}

// town::giveSpells(0): the mage guild's spells to the visitor.
int HumanTurn::GiveSpells(int32_t town) {
    map::NewMapGame& g = st_.game;
    game::TownState& t = g.towns[size_t(town)];
    AiTurn::Worlds& w = turn_->worlds();
    map::TownWorld tw = adv::PlayTownWorld(g, *w.vw.own);
    tw.spells = w.vw.own->tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
    hp.rus = w.vw.own->rus;
    return map::GiveTownSpells(t, -1, hp) == 0 ? 0 : Refuse("town::giveSpells");
}

// townManager::setupExtraStuff GOG 0x5c33f0 (with the build-everything cheat g_buildAllBuildings, nwczion: every
// building of the town type's eligible mask g_townEligibleBuildMask not built yet, town::buildBuilding(i, 0, 1);
// otherwise Castle and Fortress create their building 23, Stronghold 27, Conflux 22) and the state setupTown changes:
// town::updateShipyard, newStrips.
int HumanTurn::SetupTown(int32_t town) {
    map::NewMapGame& g = st_.game;
    game::TownState& t = g.towns[size_t(town)];
    const AiTurn::Worlds& w = turn_->worlds();
    const game::TownConstants& c = *w.vw.own->townConstants;
    const std::vector<game::CreatureInfo>& creatures = *data_.ai->creatures;
    if (buildAllBuildings && *buildAllBuildings) {
        // The original indexes the eligible masks by the town type without a check.
        if (t.type < 0 || t.type >= game::kTownTypeCount) return Refuse("setupExtraStuff: the town type");
        map::OwnedArtifactContext oc;
        game::HeroWorld hw;
        const town::ServicesWorld s = Services(oc, hw);
        // SoD_SP's LoHook 0x5c380c: every dwelling first, whatever the town's type may build, without its special effect.
        constexpr int32_t kFirstDwelling = 30, kBuildings = 44;
        for (int32_t i = kFirstDwelling; mod::SodSpLoaded() && i < kBuildings; ++i)
            if (!(t.builtIncluded & game::BuildingBit(i)) && adv::BuildBuilding(g, town, i, false, false, *s.buy) != 0)
                return Refuse("setupExtraStuff: buildBuilding");
        for (int32_t i = 0; i < 44; ++i) {
            if ((t.builtIncluded & game::BuildingBit(i)) || !(c.allowed[size_t(t.type)] & game::BuildingBit(i))) continue;
            if (adv::BuildBuilding(g, town, i, false, true, *s.buy) != 0) return Refuse("setupExtraStuff: buildBuilding");
        }
        if (town::UpdateShipyard(g, town, c, creatures) != 0) return Refuse("updateShipyard");
        return NewStrips(town);
    }
    const int32_t extra = t.type == kCastleTown || t.type == kFortressTown ? 23
                          : t.type == kStrongholdTown                      ? 27
                          : t.type == kConfluxTown                         ? 22
                                                                           : -1;
    if (extra != -1 && !game::CreateBuilding(t, extra, c, creatures)) return Refuse("setupExtraStuff: createBuilding");
    if (town::UpdateShipyard(g, town, c, creatures) != 0) return Refuse("updateShipyard");
    return NewStrips(town);
}

int HumanTurn::TownOpen(int32_t town) {
    map::NewMapGame& g = st_.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return Refuse("town screen: the town");
    game::TownState& t = g.towns[size_t(town)];
    // townManager::open: checkHeroConsistency (empty), setupExtraStuff and setupTown, then the special buildings'
    // effects on the garrison hero and on the visitor.
    if (SetupTown(town) != 0) return kNotReproduced;
    for (const int32_t id : {t.garrisonHero, t.visitingHero}) {
        if (id == -1) continue;
        if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("town screen: a hero");
        if (adv::ApplySpecialBuildingEffect(g, t, g.heroes[size_t(id)], turn_->worlds().buy) != 0)
            return Refuse("applySpecialBuildingEffect");
    }
    g.lastSeed = turn_->worlds().lev.lastSeed;
    turn_->Refresh();
    ++townScreens_;
    return 0;
}

int HumanTurn::TownClose(int32_t town) {
    map::NewMapGame& g = st_.game;
    // town::view GOG 0x5be210's end: a visitor of the watched player (g_curWatchPlayer) becomes the context
    // (adv::TownViewEnd).
    const int32_t id = g.towns[size_t(town)].visitingHero;
    if (id != -1 && (id < 0 || size_t(id) >= g.heroes.size())) return Refuse("town screen: the visitor");
    if (adv::TownViewEnd(turn_->worlds().hc, id, session_.curWatchPlayer) != 0) return Refuse("setHeroContext");
    return 0;
}

std::optional<std::vector<int32_t>> HumanTurn::TownBuildable(int32_t town) const {
    const map::NewMapGame& g = st_.game;
    std::vector<int32_t> out;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    const game::TownState& t = g.towns[size_t(town)];
    const AiTurn::Worlds& w = turn_->worlds();
    const std::optional<town::HallView> v =
        town::SetupHall(t, g, LocalPlayer(), *w.vw.own->townConstants, *w.buy.costs);
    if (!v) return std::nullopt;
    for (int32_t b = 0; b < game::kBuildingCount; ++b)
        if ((v->canBuild & v->canBuy & game::BuildingBit(b)) && !(t.builtIncluded & game::BuildingBit(b)))
            out.push_back(b);
    return out;
}

int HumanTurn::TownBuild(int32_t town, int32_t building) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    if (town::BuyBuild(s, town, building) != 0) return Refuse("buyBuild");
    if (town::BuildObj(s, town, building) != 0) return Refuse("buildObj");
    st_.game.lastSeed = turn_->worlds().lev.lastSeed;
    turn_->Refresh();
    return 0;
}

int HumanTurn::TownHire(int32_t town, int32_t hero) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    if (town::TavernHire(s, town, hero) != 0) return Refuse("doTownTavern");
    st_.game.lastSeed = turn_->worlds().lev.lastSeed;
    turn_->Refresh();
    return 0;
}

std::optional<town::SpellbookOffer> HumanTurn::TownSpellbook(int32_t town) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    map::NewMapGame& g = st_.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    const game::TownState& t = g.towns[size_t(town)];
    // handleMageGuildClick's messages (town::MageGuild decides the same way): the campaign's refusal, too little gold,
    // the prompt (anything but "decline" buys).
    const int32_t id = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
    bool accept = false;
    if (id >= 0 && size_t(id) < g.heroes.size() && !adv::HasArtifact(g.heroes[size_t(id)], kSpellbook) &&
        s.currentLocalHuman) {
        const std::vector<std::string>& general = data_.ai->texts->general;
        auto dialog = [&](size_t row, int32_t type) {
            game::EndGameDialog d;
            d.text = row < general.size() ? general[row] : std::string();
            d.args = {type, -1, -1, 8, 0, -1, 0, -1, 0, -1, 0};
            return Dialog(d);
        };
        if (s.inCampaign && g.heroes[size_t(id)].id == kYogHero && g.bigCampaignIndex == kYogCampaign)
            Message(kYogRejects < general.size() ? general[kYogRejects] : std::string());
        else if (g.players[size_t(st_.currentPlayer)].resources[kGold] < kSpellbookPrice)
            dialog(kSpellbookCannotAfford, 1);
        else
            accept = dialog(kSpellbookPrompt, 2) != kDecline;
    }
    const std::optional<town::SpellbookOffer> offer = town::MageGuild(s, town, accept);
    if (!offer) failed_ = "handleMageGuildClick";
    turn_->Refresh();
    return offer;
}

int HumanTurn::TownBlacksmith(int32_t town, bool buy) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    const game::TownState& t = st_.game.towns[size_t(town)];
    if (town::Blacksmith(s, t.visitingHero, t.type, buy) != 0) return Refuse("doBlacksmith");
    turn_->Refresh();
    return 0;
}

std::optional<bool> HumanTurn::TownBlacksmithCanBuy(int32_t town) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    const game::TownState& t = st_.game.towns[size_t(town)];
    return town::BlacksmithCanBuy(s, t, t.type);
}

town::RecruitWorld HumanTurn::Recruits(map::OwnedArtifactContext& oc, game::HeroWorld& hw) {
    const town::ServicesWorld s = Services(oc, hw);
    town::RecruitWorld r;
    r.game = &st_.game;
    r.creatures = data_.ai->creatures;
    r.tables = data_.ai->tables;
    r.localPlayer = s.localPlayer;
    r.currentPlayer = st_.currentPlayer;
    r.watchPlayer = session_.curWatchPlayer;
    r.artifacts = &oc;
    r.rng = &st_.game.rng;
    return r;
}

std::optional<town::RecruitUnit> HumanTurn::TownRecruitOpen(int32_t town, int32_t dwelling) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::RecruitWorld r = Recruits(oc, hw);
    std::optional<town::RecruitUnit> u = town::TownRecruit(r, town, dwelling, 1);
    if (!u || town::Update(*u, r, -1) != 0) {
        failed_ = "recruitUnit";
        return std::nullopt;
    }
    return u;
}

int HumanTurn::TownRecruitSelect(town::RecruitUnit& u, int32_t slot) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    return town::Select(u, Recruits(oc, hw), slot) == 0 ? 0 : Refuse("recruitUnit: select");
}

int HumanTurn::TownRecruitAmount(town::RecruitUnit& u, int32_t n) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::RecruitWorld r = Recruits(oc, hw);
    return (n < 0 ? town::Maximum(u, r) : town::Quantity(u, r, n)) == 0 ? 0 : Refuse("recruitUnit: the amount");
}

std::optional<town::AcceptResult> HumanTurn::TownRecruitAccept(town::RecruitUnit& u) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const std::optional<town::AcceptResult> a = town::Accept(u, Recruits(oc, hw));
    if (!a) failed_ = "recruitUnit: accept";
    turn_->Refresh();
    return a;
}

std::optional<int32_t> HumanTurn::TownStripCommand(int32_t town, const StripMove& m) const {
    map::NewMapGame& g = st_.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    game::TownState& t = g.towns[size_t(town)];
    const std::optional<town::ArmyRef> garrison = town::TownArmy(g, t);
    if (!garrison || ((m.srcHero || m.destHero) && (t.visitingHero < 0 || size_t(t.visitingHero) >= g.heroes.size())))
        return std::nullopt;
    game::HeroState* v = t.visitingHero >= 0 ? &g.heroes[size_t(t.visitingHero)] : nullptr;
    const town::ArmyRef hero = v ? town::ArmyRef{v->armyTypes, v->armyCounts} : town::ArmyRef{};
    // newStrips: the garrison strip belongs to the town's owner, the visitor's to the visitor's owner.
    town::StripClick c;
    c.src = m.srcHero ? hero : *garrison;
    c.dest = m.destHero ? hero : *garrison;
    c.srcIndex = m.srcIndex;
    c.destIndex = m.destIndex;
    c.srcOwner = m.srcHero ? v->owner : t.owner;
    c.destOwner = m.destHero ? v->owner : t.owner;
    c.sameStrip = m.srcHero == m.destHero;
    c.srcIsHeroStrip = m.srcHero;
    c.inTown = true;
    c.townGarrisonHero = t.garrisonHero != -1;
    return town::StripCommand(c, m.split, LocalPlayer());
}

// townManager::doCommand's merge (2), swap (3) and split (5): only for a local human current player; the split's
// restricted sides are the visitor's strip and a garrison with a garrison hero.
int HumanTurn::TownStrip(int32_t town, const StripMove& m, int32_t command) {
    map::NewMapGame& g = st_.game;
    if (!LocalHuman(st_.currentPlayer)) return 0;
    game::TownState& t = g.towns[size_t(town)];
    const std::optional<town::ArmyRef> garrison = town::TownArmy(g, t);
    if (!garrison) return Refuse("town strips: town::getArmy");
    game::HeroState* v = t.visitingHero >= 0 ? &g.heroes[size_t(t.visitingHero)] : nullptr;
    const town::ArmyRef hero = v ? town::ArmyRef{v->armyTypes, v->armyCounts} : town::ArmyRef{};
    const town::ArmyRef src = m.srcHero ? hero : *garrison, dest = m.destHero ? hero : *garrison;
    if (!src.types || !dest.types) return Refuse("town strips: no visitor");
    if (command == 2) {
        int32_t destIndex = m.destIndex;
        town::MergeStacks(src, m.srcIndex, dest, destIndex, m.srcHero == m.destHero);
    } else if (command == 3) {
        town::SwapStacks(src, m.srcIndex, dest, m.destIndex);
    } else if (command == 5) {
        const bool garrisonHero = t.garrisonHero != -1;
        const town::SplitLimits l = town::SplitArmyLimits(src, m.srcIndex, dest, m.destIndex, m.srcHero || garrisonHero,
                                                          m.destHero || garrisonHero);
        if (m.splitAccept) town::SplitArmyAccept(src, m.srcIndex, dest, m.destIndex, l, m.splitAmount);
    } else {
        return Refuse("town strips: the command");
    }
    return 0;
}

int HumanTurn::TownHeroCommand(int32_t town, int32_t command) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    const bool localHuman = LocalHuman(st_.currentPlayer);
    if (!localHuman) return 0;
    game::TownState& t = g.towns[size_t(town)];
    bool refused = false;
    int v = 0;
    if (command == 7) {
        v = town::MoveHeroToGarrison(g, town, true, w.oc, refused);
        if (v == 0 && refused) Message(GeneralText(kGarrisonNoRoom));
    } else if (command == 8) {
        if (t.owner < 0 || t.owner >= map::kPlayerCount) return Refuse("moveHeroFromGarrison: the owner");
        const int32_t heroes = g.players[size_t(t.owner)].heroCount;
        v = town::MoveHeroFromGarrison(g, town, true, w.oc, refused);
        if (v == 0 && refused) {
            if (heroes >= 8) {
                char buf[512];
                std::snprintf(buf, sizeof buf, GeneralText(kTownHeroLimit).c_str(), heroes);
                Message(buf);
            } else {
                Message(GeneralText(kTownHeroNeedsArmy));
            }
        }
    } else if (command == 9) {
        v = town::SwapTownHeroes(g, town, true, st_.currentPlayer, w.oc);
    } else {
        return Refuse("town hero command");
    }
    if (v != 0) return Refuse("town hero command not reproduced");
    if (!refused && NewStrips(town) != 0) return kNotReproduced;
    turn_->Refresh();
    return 0;
}

std::optional<bool> HumanTurn::TownShipyardOpens() const { return town::BoatsBuilt(st_.game) < kBoatsLimit; }

bool HumanTurn::TownShipyardCanBuy() {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    return town::ShipyardCanBuy(Services(oc, hw));
}

int HumanTurn::TownShipyard(int32_t town, bool buy) {
    if (!*TownShipyardOpens()) {
        game::EndGameDialog d;
        d.text = GeneralText(kBoatBuildBlocked);
        d.args = {1, 208, 40, -1, 0, -1, 0, -1, 0, -1, 0};
        Dialog(d);
        return 0;
    }
    if (!buy) return 0;
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    if (town::BuyBoat(s, town) != 0) return Refuse("the shipyard: createBoat");
    st_.game.lastSeed = turn_->worlds().lev.lastSeed;
    turn_->Refresh();
    return 0;
}

std::optional<bool> HumanTurn::TownHall(int32_t town) {
    map::NewMapGame& g = st_.game;
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::ServicesWorld s = Services(oc, hw);
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    const game::TownState& t = g.towns[size_t(town)];
    // handleHallClick's prompt or message (town::HallClick decides the same way).
    const int32_t id = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
    bool accept = false;
    if (id >= 0 && size_t(id) < g.heroes.size() && adv::HasArtifact(g.heroes[size_t(id)], kGrailArtifact) &&
        !(t.built & game::BuildingBit(kGrailBuilding)) && s.currentLocalHuman) {
        if (t.buildable & game::BuildingBit(kGrailBuilding)) {
            game::EndGameDialog d;
            d.text = GeneralText(kGrailHomePrompt);
            d.args = {2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
            accept = Dialog(d) == kAccept;
        } else if (!g.flag90) {
            Message(GeneralText(kGrailLacksFaith));
        }
    }
    // The grail building's victory: checkEndGame(0) as townGate's.
    AiTurn::Worlds& w = turn_->worlds();
    std::function<int()> saved = std::move(w.oc.checkEndGame);
    w.oc.checkEndGame = [this] { return CommandCheckEndGame(); };
    const std::optional<bool> hall = town::HallClick(s, town, accept);
    w.oc.checkEndGame = std::move(saved);
    if (!hall) failed_ = "handleHallClick";
    turn_->Refresh();
    return hall;
}

std::optional<town::RecruitUnit> HumanTurn::TownPortalOpen(int32_t town) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::RecruitWorld r = Recruits(oc, hw);
    bool none = false;
    std::optional<town::RecruitUnit> u = town::PortalRecruit(r, town, none);
    if (u) town::HdPlusTownPortal(*u, r, town);
    if (none) {
        Message(data_.texts ? ui::screens::TextLine(*data_.texts, game::TextFileId::TownCommand, kPortalNothing) : "");
        return std::nullopt;
    }
    if (!u || town::Update(*u, r, -1) != 0) {
        failed_ = "doPortalOfSummoning";
        return std::nullopt;
    }
    return u;
}

std::optional<std::vector<int32_t>> CastleGateTowns(const map::NewMapGame& g, int32_t localPlayer, int32_t town) {
    if (localPlayer < 0 || localPlayer >= map::kPlayerCount) return std::nullopt;
    std::vector<int32_t> out;
    const map::PlayerTowns& pt = g.playerTowns[size_t(localPlayer)];
    for (int i = 0; i < pt.count; ++i) {
        // A count past the 48 slots reads the player's next fields as town ids (map::PlayerTownAt).
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, localPlayer, i);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        // getTown(-1) is NULL (its type read at +4 faults); an id past the list reads past the towns' vector.
        if (id < 0 || size_t(id) >= g.towns.size()) return std::nullopt;
        const game::TownState& o = g.towns[size_t(id)];
        if (id != town && o.type == kInfernoTown && (o.builtIncluded & game::BuildingBit(kExtra1)) && o.visitingHero < 0)
            out.push_back(id);
    }
    return out;
}

std::vector<int32_t> HumanTurn::TownGateTowns(int32_t town) const {
    return CastleGateTowns(st_.game, LocalPlayer(), town).value_or(std::vector<int32_t>{});
}

int32_t HumanTurn::TownCastleGate(int32_t town, int32_t index, bool applyEffect) {
    map::NewMapGame& g = st_.game;
    game::TownState& from = g.towns[size_t(town)];
    if (from.visitingHero == -1) {
        Message(GeneralText(kGateVisitorOnly));
        return town;
    }
    const std::optional<std::vector<int32_t>> towns = CastleGateTowns(g, LocalPlayer(), town);
    if (!towns) return Refuse("castle gate: a town id outside the town list (the original reads through it)");
    const std::vector<int32_t>& list = *towns;
    if (index < 0 || size_t(index) >= list.size()) return town;  // cancelled: redrawTownScreen
    return TownCastleGateTo(town, list[size_t(index)], applyEffect);
}

int32_t HumanTurn::TownCastleGateTo(int32_t town, int32_t to, bool applyEffect) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    game::TownState& from = g.towns[size_t(town)];
    if (to < 0 || size_t(to) >= g.towns.size() || from.visitingHero == -1) return town;
    game::TownState& t = g.towns[size_t(to)];
    // townManager::moveHero: teleportTo(hero, the town, 0, 0, 0, 0), the new town's giveSpells(0).
    const int32_t id = from.visitingHero;
    const game::Doing doing(game::Did::kCastleGate, id, to);
    if (adv::TeleportTo(w.spells, id, adv::MakePoint(t.x, t.y, t.z), false, false, false) != 0)
        return Refuse("castle gate: teleportTo");
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    if (GiveSpells(to) != 0) return kNotReproduced;
    // changeTown(1) on the new town (setupExtraStuff, setupTown), then the visitor's special building effects.
    if (SetupTown(to) != 0) return kNotReproduced;
    if (!applyEffect) return to;
    // getHero(-1) is NULL (the teleport placed no visitor: the arrival cell held a hero record already): the effect
    // faults where it reads the hero, else does nothing.
    if (t.visitingHero == -1 && adv::SpecialBuildingEffectReadsHero(t))
        return Refuse("castle gate: applySpecialBuildingEffect of getHero(-1) (the original faults)");
    if (t.visitingHero >= 0 && size_t(t.visitingHero) < g.heroes.size() &&
        adv::ApplySpecialBuildingEffect(g, t, g.heroes[size_t(t.visitingHero)], w.buy) != 0)
        return Refuse("castle gate: applySpecialBuildingEffect");
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    return to;
}

town::MarketWorld HumanTurn::Markets(map::OwnedArtifactContext& oc, game::HeroWorld& hw) {
    const town::ServicesWorld s = Services(oc, hw);
    town::MarketWorld m;
    m.game = &st_.game;
    m.currentPlayer = st_.currentPlayer;
    m.localPlayer = s.localPlayer;
    m.tables = turn_->worlds().vw.own->tables;
    m.artifacts = &oc;
    return m;
}

std::optional<bool> HumanTurn::TownMarketOpen(int32_t town, int32_t entry, town::Market& m) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::MarketWorld w = Markets(oc, hw);
    map::NewMapGame& g = st_.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    const game::TownState& t = g.towns[size_t(town)];
    m = town::Market{};
    std::optional<bool> opened;
    if (entry == kTownMarketplace) {
        opened = town::OpenMarketplace(m, w, t);
    } else if (t.visitingHero == -1) {
        failed_ = "the market: no visitor (the message is not modelled)";
        return std::nullopt;
    } else {
        opened = entry == kTownMerchants ? town::OpenArtifactMerchants(m, w, t) : town::OpenFreelancersGuild(m, w, t);
    }
    if (!opened) {
        failed_ = "the market's entry";
        return std::nullopt;
    }
    if (*opened) town::OpenWindow(m, w);
    return opened;
}

int HumanTurn::TownMarketTab(town::Market& m, int32_t window) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    town::Tab(m, window);
    m.window = window;
    town::OpenWindow(m, Markets(oc, hw));
    return 0;
}

int HumanTurn::TownMarketClick(town::Market& m, int32_t click, int32_t value) {
    map::OwnedArtifactContext oc;
    game::HeroWorld hw;
    const town::MarketWorld w = Markets(oc, hw);
    int v = 0;
    if (click == kMarketSlider) {
        town::Slider(m, value);
        return 0;
    }
    switch (m.window) {
    case town::kTradeWindow:
        v = click == kMarketGiven      ? town::TradeSelectSell(m, w, value)
            : click == kMarketReceived ? town::TradeSelectBuy(m, w, value)
            : click == kMarketExecute  ? town::TradeExecute(m, w)
                                       : (town::TradeMaximum(m), 0);
        break;
    case town::kGiveWindow:
        v = click == kMarketGiven      ? town::GiveSelectResource(m, w, value)
            : click == kMarketReceived ? town::GiveSelectRecipient(m, w, value)
            : click == kMarketExecute  ? town::GiveExecute(m, w)
                                       : (town::GiveMaximum(m), 0);
        break;
    case town::kBuyWindow:
        v = click == kMarketGiven      ? town::BuySelectResource(m, w, value)
            : click == kMarketReceived ? town::BuySelectArtifact(m, w, value)
            : click == kMarketExecute  ? town::BuyExecute(m, w)
                                       : Refuse("the market: no such button");
        break;
    case town::kSellArtifactWindow:
        if (click == kMarketGiven) {
            const std::optional<bool> sel = town::SellArtifactSelectSlot(m, w, value);
            v = !sel ? kNotReproduced : *sel ? 0 : Refuse("the market: an unsellable slot (the message)");
        } else {
            v = click == kMarketReceived ? town::SellArtifactSelectResource(m, w, value)
                : click == kMarketArrow  ? town::SellArtifactArrow(m, w, value != 0)
                : click == kMarketExecute ? town::SellArtifactExecute(m, w)
                                          : Refuse("the market: no such button");
        }
        break;
    default:
        v = click == kMarketGiven      ? town::SellCreatureSelectStack(m, w, value)
            : click == kMarketReceived ? town::SellCreatureSelectResource(m, w, value)
            : click == kMarketExecute  ? town::SellCreatureExecute(m, w)
                                       : (town::SellCreatureMaximum(m), 0);
        break;
    }
    if (v != 0) return failed_ ? v : Refuse("the market's message");
    turn_->Refresh();
    return 0;
}

int HumanTurn::ViewPuzzle(adv::VisitWindows* windows) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    if (adv::DemobilizeCurrHero(w.hc, false, true) != 0) return Refuse("viewPuzzle: demobilizeCurrHero");
    const int32_t pos = LocalPlayer();
    if (pos < 0 || pos >= map::kPlayerCount) return Refuse("viewPuzzle: the local player");
    adv::PuzzleWorld pw;
    pw.tables = data_.ai->puzzles;
    for (int i = 0; i < 48; ++i) pw.obeliskVisits[size_t(i)] = int8_t(g.visits.obelisks[size_t(i)]);
    for (int q = 0; q < 8; ++q) pw.extraPieces[size_t(q)] = g.visits.players[size_t(q)].extraPieces;
    std::bitset<adv::kPuzzlePieces> removed(g.visits.puzzleRemoved);
    pw.removed = &removed;
    pw.lastSeed = &w.lev.lastSeed;
    if (!adv::SetupPuzzlePieces(pos, false, g, pw, g.rng)) return Refuse("viewPuzzle: setupPuzzlePieces");
    g.visits.puzzleRemoved = removed.to_ullong();
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    // After TPuzzleWindow's constructor the sample (across the window, clearMemSample after it); with obelisks on the
    // map, before doModal, the board's terrain drawn at game::getPuzzleOrigin: its sRand and two sRandom.
    int32_t sample = -1;
    const auto opened = [&sample] { sample = av::LoadPlaySample("Obelisk.wav"); };
    const auto board = [&g, &w] {
        const uint32_t origin = adv::PuzzleOrigin(g, g.rng, &w.lev.lastSeed);
        g.lastSeed = w.lev.lastSeed;
        return origin;
    };
    const bool obelisks = g.lists.obeliskCount > 0;
    if (windows) {
        if (windows->Puzzle(g.start.townType[size_t(pos)], g.visits.puzzleRemoved, obelisks, opened, board) != 0)
            return Refuse("viewPuzzle: the window");
    } else {
        opened();
        if (obelisks) board();
    }
    av::ClearMemSample(sample);
    // Outside the world view: redrawAdvScreen(1, 0) (the screens' host, after the window), then
    // switchAmbientMusic(g_terrainMusicIds[m_lastTerrain]) GOG 0x59a1e0 and setEnvironmentOrigin(getMapCenter(), 1)
    // GOG 0x4183d0 (viewPuzzle GOG 0x41aa3f..0x41aad5).
    if (const adv::AdvContext* a = w.hc.adv; a && !a->inViewWorld) {
        if (w.hc.terrainMusic) w.hc.terrainMusic(a->lastTerrain);
        if (w.hc.environmentOrigin) w.hc.environmentOrigin(adv::MapCenterOf(*a), 1);
    }
    return 0;
}

int HumanTurn::KingdomOverview(int32_t town, adv::VisitWindows* windows) {
    map::NewMapGame& g = st_.game;
    if (town == -1) return 0;
    if (town < 0 || size_t(town) >= g.towns.size()) return Refuse("kingdom overview: the town");
    if (adv::DemobilizeCurrHero(turn_->worlds().hc, false, true) != 0) return Refuse("demobilizeCurrHero");
    if (hooks_.dialogs) {
        game::EndGameDialog d;
        d.args = {kTownScreenRecord, town, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        hooks_.dialogs->push_back(d);
    }
    if (windows && windows->TownScreen(town) != 0) return kNotReproduced;
    return turn_->worlds().es.gameOver ? kStop : 0;
}

int HumanTurn::ViewTown(adv::VisitWindows* windows) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    // ADV_COMMAND_VIEW_TOWN: demobilizeCurrHero(0, 1) for a local human current player; the pointer; the local
    // player's current town (none: nothing) viewed.
    if (adv::DemobilizeCurrHero(w.hc, false, true) != 0) return Refuse("demobilizeCurrHero");
    const int32_t local = LocalPlayer();
    if (local < 0 || local >= map::kPlayerCount) return Refuse("view town: the local player");
    const int32_t town = g.players[size_t(local)].currentTown;
    if (town == -1) return Done(0);
    if (town < 0 || size_t(town) >= g.towns.size()) return Refuse("view town: the town");
    if (hooks_.dialogs) {
        game::EndGameDialog d;
        d.args = {kTownScreenRecord, town, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        hooks_.dialogs->push_back(d);
    }
    if (windows && windows->TownScreen(town) != 0) return kNotReproduced;
    return Done(turn_->worlds().es.gameOver ? kStop : 0);
}

// ADV_COMMAND_VIEW_HERO 0x407b80 and heroView 0x4e1800 (0x4e1a70) up to the window's modal loop.
std::optional<int32_t> HumanTurn::HeroScreenOpen() {
    // ui only: advManager::redrawAdvScreen GOG 0x417420 (1, 0) after heroView is the app's (Game::HeroScreen); the arm
    // breaks before it without a local player's current hero.
    // left out: advManager::trimLoopingSounds GOG 0x41a1e0 (0) before heroView - the app's arm (Game::TrimSounds(0))
    // not ported: advManager::updateRadar GOG 0x412c40 and GOG 0x413790 (the minimap) - UI.
    // not called: advManager::setEnvironmentOrigin GOG 0x4183d0 - unreachable: only under g_lowMemory 0x699560,
    // which nothing in the exe writes (always 0).
    map::NewMapGame& g = st_.game;
    adv::HeroContextWorld& hc = turn_->worlds().hc;
    heroScreenHero_ = -1;
    dragged_ = {};
    dismissed_ = false;
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (g.players[LocalPlayer()]).
    // not ported: playerData::findHero GOG 0x4ba9e0 - g_heroScreenHeroPosition, the hero screen's list position (UI only).
    // not ported: memError GOG 0x4f42c0 - only when `new THeroScreenWindow` fails (an allocation failure).
    const int32_t local = LocalPlayer();
    if (local < 0 || local >= map::kPlayerCount) {
        failed_ = "hero screen: the local player";
        return std::nullopt;
    }
    const int32_t id = g.players[size_t(local)].currentHero;
    if (id == -1) return -1;
    if (id < 0 || size_t(id) >= g.heroes.size()) {
        failed_ = "hero screen: the hero";
        return std::nullopt;
    }
    mod::SodSpEventHero(g, st_.currentPlayer);
    // heroView(id, 0, 0, 0): the current hero of a local human off a hero entrance is demobilized.
    const game::HeroState& h = g.heroes[size_t(id)];
    if (LocalHuman(st_.currentPlayer) && g.players[size_t(st_.currentPlayer)].currentHero == id) {
        const map::MapBody& body = g.map.map.body;
        const int64_t at = (int64_t(h.z) * body.size + h.y) * body.size + h.x;
        if (at < 0 || at >= int64_t(body.cells.size())) {
            failed_ = "hero screen: the hero's cell";
            return std::nullopt;
        }
        const MapCell& cell = body.cells[size_t(at)];
        if ((cell.objectType != kHeroObject || !(cell.flags & kEntrance)) &&
            adv::DemobilizeCurrHero(hc, false, false) != 0) {
            failed_ = "demobilizeCurrHero";
            return std::nullopt;
        }
    }
    ++heroScreens_;
    heroScreenHero_ = id;
    return id;
}

game::HeroState& HumanTurn::ScreenHero() { return st_.game.heroes[size_t(heroScreenHero_)]; }

// THeroScreenWindow::setupHeroView's dismiss button: not for a hero standing in a town or whose loss loses the game,
// and the local player keeps a town or another hero.
std::optional<bool> HumanTurn::HeroCanDismiss() {
    const map::NewMapGame& g = st_.game;
    const game::HeroState& h = ScreenHero();
    if (h.isVisible && h.objectBelowFlag && h.objectTypeUnder == kTownObject) return false;  // obscuresTown
    if (game::CheckForDefeatedHeroLoss(g, h, *turn_->worlds().vw.own->tables)) return false;
    const int32_t local = LocalPlayer();
    return g.playerTowns[size_t(local)].count != 0 || g.players[size_t(local)].heroCount != 1;
}

// handleArtifactClick without a dragged artifact: a worn artifact (not the spellbook, not the catapult) taken.
int HumanTurn::HeroTakeBody(int32_t slot) {
    game::HeroState& h = ScreenHero();
    dragged_ = h.bodyArtifacts[slot];
    map::RemoveArtifact(h, slot, *turn_->worlds().vw.own->tables);  // updateStats: the screen
    return 0;
}

// handleBackpackClick without a dragged artifact: the backpack's entry taken.
int HumanTurn::HeroTakeBackpack(int32_t index) {
    game::HeroState& h = ScreenHero();
    dragged_ = h.backpack[index];
    game::RemoveBackpackArtifact(h, int16_t(index));
    return 0;
}

std::optional<bool> HumanTurn::HeroCanPutBody(int32_t slot) {
    game::HeroState& h = ScreenHero();
    const game::HeroWorld hw = map::HeroWorldOf(st_.game, turn_->worlds().vw.own->rus);
    return adv::CanReplaceArtifactInSlot(h, dragged_.id, slot, *turn_->worlds().vw.own->tables, hw);
}

// handleArtifactClick with a dragged artifact the slot takes: worn (the slot's artifact taken in its place), and the
// combination's assembly offered (the question answered through hooks.answer).
int HumanTurn::HeroPutBody(int32_t slot) {
    map::NewMapGame& g = st_.game;
    game::HeroState& h = ScreenHero();
    const game::HeroTables& t = *turn_->worlds().vw.own->tables;
    const game::HeroWorld hw = map::HeroWorldOf(g, turn_->worlds().vw.own->rus);
    const game::HeroArtifact old = h.bodyArtifacts[slot];
    if (old.id != -1) map::RemoveArtifact(h, slot, t);
    if (!game::EquipArtifact(h, dragged_, slot, t, hw)) return Refuse("hero screen: equipArtifact");
    if (g.mapKind >= 2) {  // getGameVersion() >= 2: SoD
        const std::vector<std::string>& general = data_.ai->texts->general;
        auto ask = [&](int32_t combination) {
            const auto& arts = *t.artifacts;
            char buf[512];
            const std::string f = size_t(kAssemblePrompt) < general.size() ? general[kAssemblePrompt] : std::string();
            std::snprintf(buf, sizeof buf, f.c_str(),
                          size_t(combination) < arts.size() ? arts[size_t(combination)].name.c_str() : "");
            game::EndGameDialog d;
            d.text = buf;
            d.args = {2, -1, -1, 8, combination, -1, 0, -1, 0, -1, 0};
            return Dialog(d) == kAccept;
        };
        // The owner byte unchecked (a hacked owner: the overlaid record, map::OfferOwnerCombinationAssembly).
        if (map::OfferOwnerCombinationAssembly(g, h, slot, ask, t, hw) == game::kOfferNotReproduced)
            return Refuse("offerCombinationArtifactAssembly");
    }
    dragged_ = old.id != -1 ? old : game::HeroArtifact{};
    return 0;
}

// handleBackpackClick with a dragged artifact: hero::addToBackpack(art, index) (the caller checks it fits).
int HumanTurn::HeroPutBackpack(int32_t index) {
    if (!ui::screens::PutInBackpack(ScreenHero(), dragged_, index)) return Refuse("hero screen: addToBackpack");
    dragged_ = {};
    return 0;
}

// game::viewArmy's window: the upgrade (town::ViewArmyUpgrade), whether the current player can pay it, the dismiss
// button as the caller shows it.
namespace {
std::optional<HumanTurn::ArmyWindow> ArmyWindowOf(const town::ArmyRef& g, int32_t slot, const game::HeroState* hero,
                                                  const game::TownState* t, bool dismiss, const map::NewMapGame& game,
                                                  int32_t currentPlayer, const game::HeroTables& tables) {
    if (slot < 0 || slot >= 7 || currentPlayer < 0 || currentPlayer >= map::kPlayerCount) return std::nullopt;
    const std::optional<int32_t> up =
        town::ViewArmyUpgrade(g, slot, hero, t, game.mapKind, *tables.creatures, *tables.specialties,
                              tables.specialtiesPast);
    if (!up) return std::nullopt;
    HumanTurn::ArmyWindow w;
    w.upgrade = *up;
    w.dismiss = dismiss;
    if (*up != -1) {
        const std::optional<bool> pay =
            town::CanPayUpgrade(g, slot, *up, game.players[size_t(currentPlayer)], *tables.creatures);
        if (!pay) return std::nullopt;
        w.canPay = *pay;
    }
    return w;
}
}  // namespace

std::optional<HumanTurn::ArmyWindow> HumanTurn::TownArmyWindow(int32_t town, bool heroStrip, int32_t slot) {
    map::NewMapGame& g = st_.game;
    if (town < 0 || size_t(town) >= g.towns.size()) return std::nullopt;
    game::TownState& t = g.towns[size_t(town)];
    // The strip's hero: the visitor, or the garrison hero of the garrison strip.
    const int32_t id = heroStrip ? t.visitingHero : t.garrisonHero;
    if (id != -1 && (id < 0 || size_t(id) >= g.heroes.size())) return std::nullopt;
    game::HeroState* h = id >= 0 ? &g.heroes[size_t(id)] : nullptr;
    if (heroStrip && !h) return std::nullopt;
    const std::optional<town::ArmyRef> army =
        heroStrip ? std::optional<town::ArmyRef>(town::ArmyRef{h->armyTypes, h->armyCounts}) : town::TownArmy(g, t);
    if (!army) return std::nullopt;
    return ArmyWindowOf(*army, slot, h, &t, !h || town::NumArmies(*army) > 1, g, st_.currentPlayer,
                        *turn_->worlds().vw.own->tables);
}

int HumanTurn::TownArmyChoice(int32_t town, bool heroStrip, int32_t slot, int32_t choice) {
    map::NewMapGame& g = st_.game;
    const std::optional<ArmyWindow> w = TownArmyWindow(town, heroStrip, slot);
    if (!w) return Refuse("viewArmy: the window");
    game::TownState& t = g.towns[size_t(town)];
    const int32_t id = heroStrip ? t.visitingHero : t.garrisonHero;
    game::HeroState* h = id >= 0 ? &g.heroes[size_t(id)] : nullptr;
    const town::ArmyRef army = h ? town::ArmyRef{h->armyTypes, h->armyCounts} : *town::TownArmy(g, t);
    if (town::ViewArmyResult(army, slot, w->upgrade, choice, g.players[size_t(st_.currentPlayer)],
                             *turn_->worlds().vw.own->tables->creatures) != 0)
        return Refuse("viewArmy");
    turn_->Refresh();
    return 0;
}

std::optional<HumanTurn::ArmyWindow> HumanTurn::HeroArmyWindow(int32_t slot) {
    game::HeroState& h = ScreenHero();
    const town::ArmyRef army{h.armyTypes, h.armyCounts};
    return ArmyWindowOf(army, slot, &h, nullptr, town::NumArmies(army) > 1, st_.game, st_.currentPlayer,
                        *turn_->worlds().vw.own->tables);
}

int HumanTurn::HeroArmyChoice(int32_t slot, int32_t choice) {
    const std::optional<ArmyWindow> w = HeroArmyWindow(slot);
    if (!w) return Refuse("viewArmy: the window");
    game::HeroState& h = ScreenHero();
    if (town::ViewArmyResult(town::ArmyRef{h.armyTypes, h.armyCounts}, slot, w->upgrade, choice,
                             st_.game.players[size_t(st_.currentPlayer)], *turn_->worlds().vw.own->tables->creatures) != 0)
        return Refuse("viewArmy");
    turn_->Refresh();
    return 0;
}

int HumanTurn::HeroArmyMove(int32_t selected, int32_t slot, bool shift, int32_t splitAmount, bool splitAccept,
                            int32_t& kind) {
    game::HeroState& h = ScreenHero();
    const town::ArmyRef army{h.armyTypes, h.armyCounts};
    if (selected < 0 || selected >= 7 || slot < 0 || slot >= 7 || selected == slot) return Refuse("the army strip");
    if (shift && (h.armyTypes[slot] == -1 || h.armyTypes[slot] == h.armyTypes[selected])) {
        kind = 5;
        const town::SplitLimits l = town::SplitArmyLimits(army, selected, army, slot, false, false);
        if (splitAccept) town::SplitArmyAccept(army, selected, army, slot, l, splitAmount);
    } else if (h.armyTypes[slot] == h.armyTypes[selected]) {
        kind = 2;
        h.armyCounts[slot] += h.armyCounts[selected];
        h.armyCounts[selected] = 0;
        h.armyTypes[selected] = -1;
    } else {
        kind = 3;
        town::SwapStacks(army, slot, army, selected);
    }
    return 0;
}

int HumanTurn::HeroFormation(int32_t button) {
    game::HeroState& h = ScreenHero();
    if (button == kLooseButton) h.unk48 = uint8_t(h.unk48 & ~1);
    else if (button == kTightButton) h.unk48 = uint8_t(h.unk48 | 1);
    else if (button == kFormationButton) h.unk48 = uint8_t(h.unk48 ^ 2);
    else return Refuse("the formation buttons");
    return 0;
}

int HumanTurn::HeroBackpackRotate(bool right) {
    game::HeroState& h = ScreenHero();
    if (right) game::RotateBackpackRight(h);
    else game::RotateBackpackLeft(h);
    return 0;
}

std::optional<bool> HumanTurn::HeroArtifactRightClick(int32_t slot) {
    map::NewMapGame& g = st_.game;
    game::HeroState& h = ScreenHero();
    const game::HeroTables& t = *turn_->worlds().vw.own->tables;
    const game::HeroWorld hw = map::HeroWorldOf(g, turn_->worlds().vw.own->rus);
    const int32_t id = h.bodyArtifacts[slot].id;
    if (g.mapKind < 2 || id < 0 || size_t(id) >= t.artifacts->size()) return false;  // viewArtifact: the screen
    const game::ArtifactInfo& info = (*t.artifacts)[size_t(id)];
    if (info.comboIndex != -1) {
        game::EndGameDialog d;
        d.text = info.description + "\n\n" + GeneralText(kDisassemblePrompt);
        d.args = {2, -1, kStatDialogY, -1, 0, -1, 0, -1, 0, -1, 0};
        if (Dialog(d) == kAccept && !game::DisassembleCombination(h, slot, t, hw)) {
            failed_ = "disassembleCombinationArtifact";
            return std::nullopt;
        }
        return true;
    }
    if (info.partOfCombo == -1) return false;
    const std::optional<bool> has = game::HasCombinationParts(h, info.partOfCombo, t);
    if (!has) {
        failed_ = "hasCombinationArtifactComponents";
        return std::nullopt;
    }
    if (!*has) return false;
    const int32_t assembled = t.combinations[info.partOfCombo].id;
    char buf[512];
    std::snprintf(buf, sizeof buf, GeneralText(kAssemblePrompt).c_str(),
                  size_t(assembled) < t.artifacts->size() ? (*t.artifacts)[size_t(assembled)].name.c_str() : "");
    game::EndGameDialog d;
    d.text = info.description + "\n\n" + buf;
    d.args = {2, -1, kStatDialogY, 8, assembled, -1, 0, -1, 0, -1, 0};
    if (Dialog(d) == kAccept) {
        const std::optional<bool> ok = game::AssembleCombination(h, info.partOfCombo, slot, t, hw);
        if (!ok || !*ok) {
            failed_ = "assembleCombinationArtifact";
            return std::nullopt;
        }
    }
    return true;
}

// The name's click: the dismissal's question; accepted, the window ends with the dismissal.
bool HumanTurn::HeroDismissClick() {
    const std::vector<std::string>& general = data_.ai->texts->general;
    game::EndGameDialog d;
    d.text = kDismissPrompt < general.size() ? general[kDismissPrompt] : std::string();
    d.args = {2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
    dismissed_ = Dialog(d) == kAccept;
    return dismissed_;
}

// The rest of heroView GOG 0x4e1800: reseed; the window's destructor gives a dragged artifact back (giveArtifact(art,
// 0, 0)); dismissed: hero::deallocate(1, 0) (the fizzle: the screen), else the hero's maximum movement recomputed. Then
// doAdvCommand's tail.
int HumanTurn::HeroScreenClose() {
    if (heroScreenHero_ == -1) return Done(0);  // no current hero: nothing shown
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    // Inlined here: advManager::reseed GOG 0x40ec80 (m_seedingValid = 0).
    w.hc.adv->seeding.calculated = 0;  // reseed
    game::HeroState& h = ScreenHero();
    if (dragged_.id != -1) {
        map::OwnedArtifactContext oc;
        game::HeroWorld hw;
        Services(oc, hw);
        if (map::GiveArtifactToHero(h, dragged_, false, false, oc) != 0) return Refuse("hero screen: giveArtifact");
        dragged_ = {};
    }
    if (dismissed_) {
        const game::Doing doing(game::Did::kDismissHero, heroScreenHero_);
        if (adv::DeallocateHero(g, heroScreenHero_, true, false, *w.vw.own) != 0) return Refuse("hero::deallocate");
        // Inlined here: advManager::fizzleCenter GOG 0x4acbb0 (0): its kill-fade sound (the fizzle is the screen's).
        const bool drawn = w.hc.adv->completeDrawEnabled != 0;
        adv::FizzleCenterSound(drawn, int(adv::FizzleSound::kKillFade), g.rng);
        if (drawn && w.hc.fizzleDraw) w.hc.fizzleDraw();
        // host: heroLostShown - advManager::updateRadar (1, 1, 0, 0, 0), updateHeroLocators GOG 0x4032e0 (-1, 1, 1)
        if (heroLostShown) heroLostShown();
        ++dismissals_;
    } else {
        const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own->rus);
        const std::optional<int32_t> m = game::CalcMaxMovement(h, *w.vw.own->tables, hw);
        if (!m) return Refuse("getMobility");
        h.maxMovement = *m;
    }
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    return Done(0);
}

void HumanTurn::HeroViewReseed() { turn_->worlds().hc.adv->seeding.calculated = 0; }

int HumanTurn::HeroViewDismissed(int32_t hero, bool alreadyFaded) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    const game::Doing doing(game::Did::kDismissHero, hero);
    if (adv::DeallocateHero(g, hero, true, false, *w.vw.own) != 0) return Refuse("hero::deallocate");
    if (!alreadyFaded) {
        // Inlined here: advManager::fizzleCenter GOG 0x4acbb0 (0): its kill-fade sound (the fizzle is the screen's).
        // fizzleCenter(0), updateRadar(1, 1, 0, 0, 0) and updateHeroLocators(-1, 1, 1) (the screen's).
        adv::FizzleCenterSound(w.hc.adv->completeDrawEnabled != 0, int(adv::FizzleSound::kKillFade), g.rng);
        // host: heroLostShown - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (-1, 1, 1)
        if (heroLostShown) heroLostShown();
    }
    ++dismissals_;
    turn_->Refresh();
    return 0;
}

void HumanTurn::HeroViewDone() {
    st_.game.lastSeed = turn_->worlds().lev.lastSeed;
    turn_->Refresh();
}

// game::isLocalHuman(player).
bool HumanTurn::LocalHuman(int32_t p) const {
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (the range test) and playerData::isLocalHuman GOG 0x4bad80.
    return model::GameOf(st_.game).IsPlayer(p) && st_.game.players[size_t(p)].human && turn_->worlds().hc.isLocal[size_t(p)];
}

// checkDimHero: an immobile current hero of the local human gets its route shown again, then the locators and the
// next-hero button (heroDimmed: the screen).
int HumanTurn::CheckDimHero() {
    map::NewMapGame& g = st_.game;
    adv::HeroContextWorld& hc = turn_->worlds().hc;
    const int32_t cur = g.players[size_t(st_.currentPlayer)].currentHero;
    // g_currentPlayer->isLocalHuman (playerData::isLocalHuman GOG 0x4bad80), then the current hero.
    if (!LocalHuman(st_.currentPlayer) || cur == -1) return 0;
    if (cur < 0 || size_t(cur) >= g.heroes.size()) return Refuse("checkDimHero: the current hero");
    const std::optional<bool> mobile = adv::HeroIsMobile(g.heroes[size_t(cur)], hc);
    if (!mobile) return Refuse("isMobile");
    if (!*mobile && adv::ShowRoute(hc) != 0) return Refuse("showRoute");
    // host: heroDimmed - advManager::checkDimNextHeroBut GOG 0x419450 (with updateHeroLocators(-1, 1, 1)).
    if (!*mobile && heroDimmed) heroDimmed(hc);
    return 0;
}

int HumanTurn::DoEvent(MapCell* cell, uint32_t point) {
    if (battleEvent) battleEvent();
    // advManager::eventSound GOG 0x4ab410: adv::EventSoundName, played through eventSample.
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    w.hc.adv->seeding.calculated = 0;  // reseed
    const int32_t hero = g.players[size_t(st_.currentPlayer)].currentHero;
    if (!cell || !adv::DispatchEventPorted(cell->objectType, true)) return Refuse("a human visit not ported");
    const std::optional<const char*> sample = adv::EventSoundName(g, cell->objectType, cell->setup);
    if (!sample) return Refuse("eventSound: the mine record");
    if (*sample && eventSample) eventSample(*sample);
    ++visits_;
    const int v = adv::DispatchEvent(w.vw, hero, cell, point, true);
    g.lastSeed = w.lev.lastSeed;  // sRand's seed during the visit lives in the level world
    turn_->Refresh();
    if (v != 0) return Refuse(w.vw.refused ? w.vw.refused : "a visit");
    // SoD_SP (LoHook 0x4aa76b, handler 0x100049f0): the visiting hero's maximum movement is getMobility() again. Without a
    // hero (the guards of a map event killed them on the way, GOG 0x4aaace) SoD_SP calls it on a null pointer and the
    // game falls (Diff_E2E_HumanDays holds the image to it); ours has nothing to refresh and goes on.
    if (mod::SodSpLoaded() && hero != -1) {
        if (hero < 0 || size_t(hero) >= g.heroes.size()) return Refuse("doEvent: SoD_SP's hero");
        const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own->rus);
        if (!mod::RefreshMaxMovement(g.heroes[size_t(hero)], -1, *w.vw.own->tables, hw))
            return Refuse("doEvent: getMobility");
    }
    // The radar, the locators, the buttons, the bottom view and the resource bar; then the music resumed when it
    // stopped (the playback host's).
    // host: eventShown - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0, updateTownLocators GOG 0x403420,
    // host: eventShown - updateQuestLogButton GOG 0x4039b0, updateSpellButton GOG 0x403bf0, updateSleepButton GOG 0x403ba0
    // host: eventShown - updateResourceDisplay GOG 0x403f00 (with updateRadar and updBottomView)
    if (eventShown) eventShown(hero);
    if (resumeMusic) resumeMusic();
    // Inlined here: VictoryConditionStruct::checkForTotalCreatures GOG 0x5f1b10 and checkForTotalResources GOG 0x5f1c80
    for (int (*check)(map::NewMapGame&, const game::VictoryContext&) :
         {&game::CheckForTotalCreatures, &game::CheckForTotalResources}) {
        const int met = check(g, w.vc);
        if (met == kNotReproduced) return Refuse("doEvent's victory checks");
        if (met && game::CheckEndGame(g, 0, w.vc) != 0) return Refuse("checkEndGame");
    }
    KeepDeathCountdowns(st_, w.es);
    return w.es.gameOver ? kStop : 0;
}

int HumanTurn::MoveHero(uint32_t target, bool& moved) {
    moved = false;
    map::NewMapGame& g = st_.game;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id >= 0 && size_t(id) < g.heroes.size()) {
        game::HeroState& h = g.heroes[size_t(id)];
        h.destX = adv::PointX(target);
        h.destY = adv::PointY(target);
        h.destZ = int16_t(adv::PointZ(target));
    }
    return Done(Walk(false, moved));
}

// advManager::doAdvCommand GOG 0x407b80, ADV_COMMAND_WALK_ROUTE (and MOVE_HERO through MoveHero, which sets the
// destination first): the walk (Walk).
int HumanTurn::WalkRoute(bool& moved) {
    moved = false;
    return Done(Walk(true, moved));
}

int HumanTurn::KeyStep(int32_t direction) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::AdvContext& a = *w.hc.adv;
    if (battleStep) battleStep(direction);
    uint32_t trigger = 0;
    MapCell* eventCell = nullptr;
    int32_t noMove = 0, fought = 0;
    if (adv::AdvMoveHero(w.step, direction, true, trigger, noMove, false, fought, false, eventCell) != 0)
        return Refuse(w.refused ? w.refused : w.vw.refused ? w.vw.refused : "moveHero");
    ++steps_;
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    if (stepShown) stepShown();
    if (keyStepped) keyStepped();
    int result = 0;
    if (eventCell) {
        adv::StopCursor(w.hc, true);
        result = DoEvent(eventCell, trigger);
    }
    a.seeding.calculated = 0;  // reseed
    return Done(result);
}

int HumanTurn::Walk(bool walkRoute, bool& moved) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    adv::HeroContextWorld& hc = w.hc;
    adv::AdvContext& a = *hc.adv;
    const int32_t id = g.players[size_t(st_.currentPlayer)].currentHero;
    if (id == -1) return 0;  // no current hero (getCurrHero: NULL only for -1)
    // OOR-12: any other id outside the heroes (a hacked save) is &m_heroes[id] read unchecked: refused.
    if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("walk: the current hero past the heroes");
    game::HeroState& h = g.heroes[size_t(id)];
    if (h.destX == -1 || h.destY == -1) return 0;
    // host: walkSample — soundManager::memorySample GOG 0x59a210 (g_walkSample of cursorSamples[...]) before the path
    // is built (ADV-F41).
    if (walkSample) walkSample();
    const game::HeroTables& t = *hc.sw->tables;
    if (adv::SeedTo(hc, adv::MakePoint(h.destX, h.destY, h.destZ)) != 0) return Refuse("seedTo");
    if (adv::BuildPath(*hc.search, *hc.sw, h, Flying(h, t) || WalksOnWater(h, t) ? h.movement : kWalkLimit) ==
        kNotReproduced)
        return Refuse("buildPath");
    h.isSleeping = 0;
    // host: sleepImage - TAdventureMapWindow::setSleepImage GOG 0x403cc0 (0)
    if (sleepImage) sleepImage(0);
    if (hc.search->path.empty()) return 0;
    const int32_t savedShowRoute = a.routeShown;
    if (adv::MobilizeCurrHero(hc, 1, false, false) != 0) return Refuse("mobilizeCurrHero");
    bool routeDrawn = false;
    if (config_.showRoute || savedShowRoute) {
        if (adv::ShowRoute(hc) != 0) return Refuse("showRoute");  // showRoute(1, 0, 1): its own path
        routeDrawn = true;
    } else if (a.routeShown && !walkRoute) {
        a.routeShown = 0;  // hideRoute(1, 0, 1)
        routeDrawn = true;
    }
    // host: walkStarting - mouseManager::hidePointer GOG 0x50d540 (the pointer hidden for the walk)
    // host: walkStarting - inputManager::flush GOG 0x4ec570 (the input queue emptied before the steps).
    if (battleWalk) {
        std::vector<uint32_t> way;
        for (const uint32_t at : hc.search->path) {
            if (at >= hc.search->cells.size()) return Refuse("a path cell past the search");
            way.push_back(hc.search->cells[at].pos);
        }
        battleWalk(way, !way.empty() && (hc.search->cells[hc.search->path[0]].flags & adv::kCellFly) != 0);
    }
    if (walkStarting) walkStarting(routeDrawn);
    uint32_t trigger = 0;
    MapCell* eventCell = nullptr;
    int32_t noMove = 0, fought = 0;
    bool interrupted = false;
    int32_t i = int32_t(hc.search->path.size()) - 1;
    for (; i >= 0; --i) {
        // getStep(i): the direction of the path's cell i, read from the search as it is now.
        const std::vector<uint32_t>& path = hc.search->path;
        if (size_t(i) >= path.size() || path[size_t(i)] >= hc.search->cells.size())
            return Refuse("a path cell past the search");
        const int32_t direction = int32_t((hc.search->cells[path[size_t(i)]].flags >> 12) & 0xf);
        if (battleStep) battleStep(direction);
        if (adv::AdvMoveHero(w.step, direction, i == 0, trigger, noMove, false, fought, false, eventCell) != 0)
            return Refuse(w.refused ? w.refused : w.vw.refused ? w.vw.refused : "moveHero");
        ++steps_;
        moved = true;
        g.lastSeed = w.lev.lastSeed;
        turn_->Refresh();
        // host: stepShown - TAdventureMapWindow::updateHeroLocator GOG 0x403560 (-1, 1, 1)
        if (stepShown) stepShown();
        if (eventCell || noMove || fought || a.heroMoveTriggeredEvent) break;
        // The input between steps unless the hero is over ground it cannot land on (isFlying(1), canWalkOnWater(1)).
        bool overhead = false;
        if (Flying(h, t) || WalksOnWater(h, t)) {
            const std::optional<bool> land = CanLand(h, hc);
            if (!land) return Refuse("canLand");
            overhead = !*land;
        }
        // host: interrupt - inputManager::getEvent GOG 0x4ec590 (the polled key / button / widget that stops the walk).
        // host: interrupt - process1WindowsMessage GOG 0x4f7fb0 (before each getEvent)
        if (!overhead && interrupt && interrupt()) {
            interrupted = true;
            ++interruptions_;
            adv::StopCursor(hc, true);
            break;
        }
    }
    a.seeding.calculated = 0;  // reseed
    if ((i <= 0 && h.x == h.destX && h.y == h.destY) || (interrupted && !config_.showRoute) || eventCell) {
        // hideRoute(0, 1, 1) inlined (GOG 0x408040..0x4080b5): only for a local human current player (else the
        // g_debugLevel test, 0x40804f); the destination of the player's current hero as it is now (a hero lost in
        // the walk's battle left -1) dropped, the route flag cleared. The player stops being a local human inside the
        // walk when doCombat's CTurnDurationPause ends a battle of the "gosolo" seat (its human and local flags 0).
        if (adv::HideRoute(hc, false, true, true) != 0) return Refuse("hideRoute");
    } else if (walkRoute || config_.showRoute) {
        if (adv::ShowRoute(hc) != 0) return Refuse("showRoute");  // showRoute(0, 1, 1)
    }
    if (routeEnded) routeEnded();  // their screen: the move button by the route
    adv::StopCursor(hc, true);
    int result = 0;
    if (eventCell) {
        result = DoEvent(eventCell, trigger);
        a.seeding.calculated = 0;  // reseed
        if (result == kNotReproduced) return result;
    }
    // host: walkEnd - advManager::forceNewHover inlined: mouseManager::mouseCoords GOG 0x50d500, processHover GOG 0x40e360
    // (then showPointer(1) and the ambient music, the host's).
    if (walkEnd) walkEnd();
    if (CheckDimHero() != 0) return kNotReproduced;
    return result;
}

std::optional<int32_t> WalkSampleSet(const map::NewMapGame& g, const game::HeroState& h, const game::HeroTables& t) {
    const map::MapBody& body = g.map.map.body;
    // Inlined here: advManager::getCell GOG 0x412bd0 (getCell(currHero->getLocation()): AdvCellIndex)
    const int64_t at = adv::AdvCellIndex(adv::MakePoint(h.x, h.y, h.z), g.map.scenario.mapWidth,
                                         g.map.scenario.mapHeight, body.size);
    if (at < 0 || at >= int64_t(body.cells.size())) return std::nullopt;
    constexpr int32_t kFlyingSet = 10;
    // cursorSamples[m_groundSet] is loaded first (movsx of the ground byte), then replaced by cursorSamples[10].
    if (Flying(h, t)) return kFlyingSet;
    return int32_t(int8_t(body.cells[size_t(at)].terrain));
}

}  // namespace h3::play
