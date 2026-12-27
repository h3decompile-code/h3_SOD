#pragma once
// The game world of another machine's turn in a network game (GF-NETSTUB-1).
//
// In the original the receiving machine's advManager / game globals stay live while another player moves elsewhere:
// advManager::processMapChangeNew GOG 0x482010 (decomp cursor.cpp:1027), reached from CAdvMgrNetMsgHandler::handleNetMsg
// GOG 0x405e30, runs game::claimMine / claimTown / createBoat / claimGenerator / claimGarrison / claimShipyard and
// advManager::eraseObj straight on them, with g_thisNetGotAdventureControl 0 and g_netLocalGamePos the mover (nextPlayer
// advanced it before transmitSaveGame; for a computer mover CTurnUpdateMsg sets it).
//
// RemoteTurnWorld builds the mover's turn worlds (AiTurn's, h3/play/turn_worlds.h) over the shared state with the
// adventure control forced off - the victory checks of a claim then never act on the receiver, as in the original - and
// serves the map changes on them. Not copyable (the worlds point into each other).
#include <cstdint>
#include <functional>
#include <memory>

#include "h3/play/ai_turn.h"

namespace h3::play {

class RemoteTurnWorld {
public:
    // mover: the player in turn at the other machine (st.currentPlayer and g_netLocalGamePos - the worlds' localPlayer -
    // become it, as AiTurn's constructor does). mpProtocol, localGamePos: g_mpNetProtocol and g_localGamePos (this
    // machine's seat) for getLocalPlayerGamePos GOG 0x4cea20.
    RemoteTurnWorld(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks, int32_t mover,
                    int32_t mpProtocol, int32_t localGamePos);
    ~RemoteTurnWorld();
    RemoteTurnWorld(const RemoteTurnWorld&) = delete;
    RemoteTurnWorld& operator=(const RemoteTurnWorld&) = delete;

    // Each returns 0, or kNotReproduced with failed() naming what refused.
    // game::claimMine GOG 0x4c66e0 (mine, owner, actionType; the remote arm passes const_remote_action 2).
    int ClaimMine(int32_t mine, int32_t owner, int32_t actionType);
    // game::claimGenerator GOG 0x4c67b0, game::claimGarrison GOG 0x4c6960.
    int ClaimGenerator(int32_t dwelling, int32_t owner);
    int ClaimGarrison(int32_t garrison, int32_t owner);
    // game::claimShipyard GOG 0x4c6a30 with the packed type_point (x bits 0..9, y 16..25, z 26..29, signed).
    int ClaimShipyard(uint32_t point, int32_t owner);
    // game::claimTown GOG 0x4c61e0 (town, owner, isRemoteMove, checkEndGame): onClaimTown passes 1, 1.
    int ClaimTown(int32_t town, int32_t owner, bool isRemoteMove, bool checkEndGame);
    // game::createBoat GOG 0x4bb250 (x, y, z, owner, isRemoteMove, type).
    int CreateBoat(int32_t x, int32_t y, int32_t z, int32_t owner, bool isRemoteMove, int8_t type);
    // advManager::onEraseObject: eraseObj(getCell(point), point, 0) - no record; its CMCEraseObject goes through
    // sendMapChange, which drops it without the adventure control.
    int EraseObject(uint32_t point);
    // advManager::onDeadHero's guard: hero::getLocation GOG 0x42ec70 == point (type_point::operator!= GOG 0x482340: the
    // three signed bit fields - x 10 bits, y 10, z 4 - of the hero's x / y / z against the packed point's). A hero id
    // outside the heroes refuses (game::getHero reads past the array).
    int HeroAt(int32_t hero, uint32_t point, bool& at);
    // hero::deallocate GOG 0x4d9ec0 (gameLoaded, remoteMove): onDeadHero passes 1, 1 (no hide record, no send).
    int HeroDeallocate(int32_t hero, bool gameLoaded, bool remoteMove);
    // advManager::setHeroContext GOG 0x417b20 on the mover's context with its network arm (GF-NETSTUB-16): onMoveHero's
    // (hero, 0, 0, 1) and doNetCombat's defender view (rightHero, 0, 1, 1) on the waiting machine.
    int SetHeroContext(int32_t hero, int32_t inMove, bool waitingPlayer, bool drawChanges);
    // advManager::moveHero(direction, standEnd, trigger, ..., computerMove 1, ..., isRemoteMove 1) of the current hero
    // (onMoveHero after setHeroContext). eventType: the event cell's type, -1 without one; trigger: the step's point.
    int MoveHero(int32_t direction, bool standEnd, uint32_t& trigger, int32_t& eventType);
    // advManager::doAIEvent(the last MoveHero's event cell, hero, trigger). Unreachable in network play (the remote step
    // returns no cell); refused without a cell.
    int DoAiEvent(int32_t hero, uint32_t trigger);
    // advManager::teleportTo GOG 0x41d930 (hero, point, sample NULL, isRemoteMove, drawChanges, isReplay): onTeleportHero
    // passes 1, 1, 0 (GF-NETSTUB-18; its setHeroContext takes the network arm).
    int TeleportTo(int32_t hero, uint32_t point, bool isRemoteMove, bool drawChanges, bool isReplay);

    // CAdvMgrNetMsgHandler's RS_SET_VISIBILITY / RS_RESET_VISIBILITY arms: game::setVisibility GOG 0x49d160 (x, y, z,
    // player, range, remoteMove 0 - the shroud record kept; both arms reveal). A player outside 0..7 does nothing.
    int SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t range);

    // advManager::onRecruitHero (CMCRecruitHero): the hero's m_x / m_y / m_z, m_flags 0, m_facing kFacingE, m_owner,
    // then type_obscuring_object::obscureCell GOG 0x4d75d0 (not into the owner's list). advManager::onHideHero GOG
    // 0x481fd0: restoreCell GOG 0x4d76e0. A hero id past the heroes refuses (getHero reads past the array).
    int PlaceRecruit(int32_t hero, int16_t x, int16_t y, int16_t z, int8_t owner);
    int RestoreHeroCell(int32_t hero);

    // handlePlayerWon GOG 0x556940: m_mapHeader.m_victoryCondition = the message's VictoryConditionStruct (0x4c bytes).
    void StoreVictoryCondition(const uint8_t* condition);
    // handlePlayerWon / handlePlayerLost GOG 0x5569a0: displayVCWinLoss GOG 0x4f15e0 / displayLCWinLoss GOG 0x4f2960
    // (condition, won, lost, remoteCheck 1). The loss reads the message's LossConditionStruct (0x24 bytes) without
    // storing it: it stands in the header for the call only. Each text goes to show (normalDialog's call);
    // gameOver: g_gameOver in and out (remoteCheck sets it).
    int DisplayWinLoss(bool victory, const uint8_t* condition, int32_t& won, int32_t& lost,
                       const std::function<void(const game::EndGameDialog&)>& show, int32_t& gameOver);

    // The worlds' victory context's adventure control (always false here) and the mover.
    bool adventureControl() const;
    int32_t mover() const { return turn_->player(); }
    const char* failed() const { return failed_; }
    // The mover's turn worlds (h3/play/turn_worlds.h; private to src/h3/play).
    AiTurn::Worlds& worlds() { return turn_->worlds(); }
    GameState& state() { return st_; }

private:
    int Refuse(const char* why);
    GameState& st_;
    AiData data_;  // the caller's tables with adventureControl false (the turn's worlds keep a reference)
    std::unique_ptr<AiTurn> turn_;
    const char* failed_ = nullptr;
    map::MapCell* eventCell_ = nullptr;  // the last MoveHero's event cell (DoAiEvent's)
};

}  // namespace h3::play
