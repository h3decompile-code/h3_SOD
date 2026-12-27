#include "h3/play/remote_turn.h"

#include <cstring>
#include <optional>

#include "h3/adv/adv_events.h"
#include "h3/adv/adv_spells.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/garrison.h"
#include "h3/adv/hero_context.h"
#include "h3/adv/object_visit.h"
#include "h3/adv/ownership.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/victory.h"
#include "h3/map/town_setup.h"
#include "h3/play/turn_worlds.h"

namespace h3::play {

namespace {
AiData WithoutControl(const AiData& d) {
    AiData c = d;
    // g_thisNetGotAdventureControl is 0 on the waiting machine: checkEndGame and the claims' win checks never act
    // there (the snapshot the host took at its setup may say otherwise).
    c.adventureControl = false;
    return c;
}
}  // namespace

RemoteTurnWorld::RemoteTurnWorld(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks,
                                 int32_t mover, int32_t mpProtocol, int32_t localGamePos)
    : st_(st), data_(WithoutControl(data)) {
    turn_ = std::make_unique<AiTurn>(st, data_, session, hooks, mover);
    // getLocalPlayerGamePos reads g_localGamePos outside the hot seat; g_netLocalGamePos (the worlds' localPlayer, which
    // checkForFlaggedMineWin / GeneratorWin read: victorylossconditions.cpp:403-420) is the mover.
    turn_->SetLocalGamePos(mpProtocol, localGamePos);
    // game::getLocalPlayer (setHeroContext's waiting player) is this machine's seat, not the mover.
    worlds().hc.localPlayer = worlds().hc.localGamePos;
}

RemoteTurnWorld::~RemoteTurnWorld() = default;

void RemoteTurnWorld::StoreVictoryCondition(const uint8_t* condition) {
    constexpr size_t kVictoryCondition = 0x30, kVictoryConditionSize = 0x4c;  // m_mapHeader.m_victoryCondition
    std::memcpy(st_.game.map.header.raw.data() + kVictoryCondition, condition, kVictoryConditionSize);
}

int RemoteTurnWorld::DisplayWinLoss(bool victory, const uint8_t* condition, int32_t& won, int32_t& lost,
                                    const std::function<void(const game::EndGameDialog&)>& show, int32_t& gameOver) {
    game::VictoryContext& vc = worlds().vc;
    std::vector<game::EndGameDialog> shown;
    std::vector<game::EndGameDialog>* const keptDialogs = vc.dialogs;
    std::function<void(const game::EndGameDialog&)> keptShow = vc.show;
    vc.dialogs = &shown;
    vc.show = show;
    worlds().es.gameOver = gameOver;
    std::optional<bool> r;
    if (victory) {
        r = game::DisplayWinLoss(st_.game, true, won, lost, worlds().vc, true);
    } else {
        constexpr size_t kLossCondition = 0x7c, kLossConditionSize = 0x24;  // m_mapHeader.m_lossCondition
        uint8_t* at = st_.game.map.header.raw.data() + kLossCondition;
        uint8_t saved[kLossConditionSize];
        std::memcpy(saved, at, sizeof saved);
        std::memcpy(at, condition, sizeof saved);
        r = game::DisplayWinLoss(st_.game, false, won, lost, worlds().vc, true);
        std::memcpy(at, saved, sizeof saved);
    }
    vc.show = std::move(keptShow);
    vc.dialogs = keptDialogs;
    gameOver = worlds().es.gameOver;
    if (!r) return Refuse(victory ? "displayVCWinLoss" : "displayLCWinLoss");
    return 0;
}

bool RemoteTurnWorld::adventureControl() const { return turn_->worlds().vc.adventureControl; }

int RemoteTurnWorld::Refuse(const char* why) {
    failed_ = why;
    return map::kNotReproduced;
}

int RemoteTurnWorld::ClaimMine(int32_t mine, int32_t owner, int32_t actionType) {
    if (game::ClaimMineInPlay(st_.game, mine, owner, actionType, worlds().vc) != 0) return Refuse("claimMine");
    return 0;
}

int RemoteTurnWorld::ClaimGenerator(int32_t dwelling, int32_t owner) {
    if (game::ClaimGeneratorInPlay(st_.game, dwelling, owner, worlds().vc) != 0) return Refuse("claimGenerator");
    return 0;
}

int RemoteTurnWorld::ClaimGarrison(int32_t garrison, int32_t owner) {
    if (game::ClaimGarrisonInPlay(st_.game, garrison, owner, worlds().vc) != 0) return Refuse("claimGarrison");
    return 0;
}

int RemoteTurnWorld::ClaimShipyard(uint32_t point, int32_t owner) {
    if (game::ClaimShipyardInPlay(st_.game, adv::PointX(point), adv::PointY(point), adv::PointZ(point), owner,
                                  worlds().vc) != 0)
        return Refuse("claimShipyard");
    return 0;
}

int RemoteTurnWorld::ClaimTown(int32_t town, int32_t owner, bool isRemoteMove, bool checkEndGame) {
    if (adv::ClaimTown(st_.game, town, owner, isRemoteMove, checkEndGame, worlds().oc) != 0) return Refuse("claimTown");
    return 0;
}

int RemoteTurnWorld::CreateBoat(int32_t x, int32_t y, int32_t z, int32_t owner, bool isRemoteMove, int8_t type) {
    int32_t id = -1;
    if (adv::CreateBoat(st_.game, x, y, z, owner, isRemoteMove, type, worlds().oc, id) != 0) return Refuse("createBoat");
    return 0;
}

int RemoteTurnWorld::EraseObject(uint32_t point) {
    // game::getCell(point): NewfullMap::cell(x, y, z) by the map's size, unchecked (refused past the cells).
    map::MapBody& b = st_.game.map.map.body;
    const int64_t i =
        (int64_t(adv::PointZ(point)) * b.size + adv::PointY(point)) * b.size + adv::PointX(point);
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("eraseObject: a cell past the map");
    const char* why = nullptr;
    AiTurn::Worlds& w = worlds();
    if (adv::visit::EraseObj(st_.game, b.cells[size_t(i)], point, false, w.oc.localPlayer, w.vw.objectTypes, &why,
                             &w.oc) != 0)
        return Refuse(why ? why : "eraseObj");
    return 0;
}

int RemoteTurnWorld::HeroAt(int32_t hero, uint32_t point, bool& at) {
    at = false;
    if (hero < 0 || size_t(hero) >= st_.game.heroes.size()) return Refuse("deadHero: a hero past the heroes");
    const game::HeroState& h = st_.game.heroes[size_t(hero)];
    // type_point(m_x, m_y, m_z): each truncated to its signed bit field (short m_x : 10, m_y : 10, m_z : 4).
    static constexpr int kWordBits = 32, kCoordBits = 10, kLevelBits = 4;
    auto field = [](int32_t v, int bits) {
        return int32_t(uint32_t(v) << (kWordBits - bits)) >> (kWordBits - bits);
    };
    at = field(h.x, kCoordBits) == adv::PointX(point) && field(h.y, kCoordBits) == adv::PointY(point) &&
         field(h.z, kLevelBits) == adv::PointZ(point);
    return 0;
}

int RemoteTurnWorld::HeroDeallocate(int32_t hero, bool gameLoaded, bool remoteMove) {
    if (adv::DeallocateHero(st_.game, hero, gameLoaded, remoteMove, worlds().oc) != 0) return Refuse("hero::deallocate");
    return 0;
}

int RemoteTurnWorld::SetHeroContext(int32_t hero, int32_t inMove, bool waitingPlayer, bool drawChanges) {
    if (adv::SetHeroContext(worlds().hc, hero, inMove, waitingPlayer, drawChanges) != 0) return Refuse("setHeroContext");
    return 0;
}

int RemoteTurnWorld::MoveHero(int32_t direction, bool standEnd, uint32_t& trigger, int32_t& eventType) {
    eventType = -1;
    eventCell_ = nullptr;
    int32_t noMove = 0, fought = 0;
    if (adv::AdvMoveHero(worlds().step, direction, standEnd, trigger, noMove, true, fought, true, eventCell_) != 0)
        return Refuse("moveHero");
    if (eventCell_) eventType = eventCell_->objectType;
    return 0;
}

int RemoteTurnWorld::DoAiEvent(int32_t hero, uint32_t trigger) {
    if (!eventCell_) return Refuse("doAIEvent without an event cell");
    if (adv::DoAiEvent(worlds().events, eventCell_, hero, trigger) != 0) return Refuse("doAIEvent");
    return 0;
}

int RemoteTurnWorld::TeleportTo(int32_t hero, uint32_t point, bool isRemoteMove, bool drawChanges, bool isReplay) {
    if (adv::TeleportTo(worlds().spells, hero, point, isRemoteMove, drawChanges, isReplay) != 0) return Refuse("teleportTo");
    return 0;
}

int RemoteTurnWorld::SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range) {
    map::TownWorld w = adv::PlayTownWorld(st_.game, worlds().oc);
    if (!map::SetVisibility(x, y, z, player, range, false, w)) return Refuse("setVisibility");
    return 0;
}

int RemoteTurnWorld::PlaceRecruit(int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner) {
    if (hero < 0 || size_t(hero) >= st_.game.heroes.size()) return Refuse("recruitHero: a hero past the heroes");
    game::HeroState& h = st_.game.heroes[size_t(hero)];
    h.x = x;
    h.y = y;
    h.z = z;
    h.flags = 0;
    constexpr uint8_t kFacingE = 2;
    h.unk47 = kFacingE;  // m_facing
    h.owner = owner;
    if (adv::ObscureCell(h, worlds().sw) != 0) return Refuse("obscureCell");
    return 0;
}

int RemoteTurnWorld::RestoreHeroCell(int32_t hero) {
    if (hero < 0 || size_t(hero) >= st_.game.heroes.size()) return Refuse("hideHero: a hero past the heroes");
    if (adv::RestoreCell(st_.game.heroes[size_t(hero)], worlds().sw) != 0) return Refuse("restoreCell");
    return 0;
}

}  // namespace h3::play
