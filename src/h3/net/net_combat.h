#pragma once
// The network battle (homm3-decomp events.cpp, netmsg.h, command.cpp; GOG addresses): the battle's armies sent between
// the players of a network game and the drop of a player during a battle.
//   CCombatInitMsg (0xb40, a t_complex_net_message RS_COMBAT_INIT): read GOG 0x4ad1f0 (slot 0), write GOG 0x4ad340
//   (slot 1): the scalars, then armyGroup::save / load twice, town::save / load and hero::save / load twice (the
//   current save version, 42: h3/save's writers and LoadNetCombatRecords);
//   advManager::sendHeroTownData GOG 0x4aeb50, receiveHeroTownData GOG 0x4aeee0, doNetCombat GOG 0x4acd70;
//   combatManager::handleCombatPlayerDrop GOG 0x47a500.
// The state is h3/net's NetGameState (the players' gold, the combat globals); the battle itself (advManager::doCombat)
// and the windows are the host's. Diff-tested by Diff_NetCombat.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "h3/net/net_game.h"
#include "h3/net/net_msg.h"
#include "h3/save/save_read.h"

namespace h3::net {

// CCombatInitMsg's payload.
struct CombatInit {
    uint32_t point = 0;            // +0x18 type_point (raw)
    uint8_t leftHero = 0;          // +0x1c
    uint8_t rightTown = 0;         // +0x1d
    uint8_t rightHero = 0;         // +0x1e
    int32_t seed = 0;              // +0x20
    int32_t winner = 0;            // +0x24 (a char on the wire)
    uint8_t retreatWin = 0;        // +0x28
    uint8_t combatSurrender = 0;   // +0x29
    int32_t leftOwner = 0;         // +0x2c (a char on the wire)
    int32_t leftGold = 0;          // +0x30
    int32_t rightOwner = 0;        // +0x34 (a char on the wire)
    int32_t rightGold = 0;         // +0x38
    save::NetCombatRecords records;  // +0x3c armies, +0xb0 town, +0x218 / +0x6aa heroes
};

class CombatInitMessage : public ComplexNetMessage {
public:
    CombatInitMessage() : ComplexNetMessage(kRsCombatInit) {}
    // CCombatInitMsg::read GOG 0x4ad1f0: every read unchecked (the result is 1); records past the data end refuse
    // (refused: the records' loads went past the message, a short read the original continues with garbage).
    uint8_t Read(AbstractFile& in) override;
    // CCombatInitMsg::write GOG 0x4ad340.
    uint8_t Write(AbstractFile& out) const override;
    CombatInit data;
    bool refused = false;
    // The bytes of the last Write the original leaves undefined (stack garbage in the records' saves), as offsets of
    // the payload (after the header).
    mutable std::vector<std::pair<int32_t, int32_t>> undefined;
    // sendHeroTownData without a town / hero: the record is the constructor's (town::town GOG 0x5bde80, hero::hero GOG
    // 0x4d85f0), most of it uninitialized stack bytes - the whole record is undefined on the wire (the receiver does
    // not use it: the flags say there is none).
    bool constructedTown = false, constructedLeftHero = false, constructedRightHero = false;
};

// The battle's sides as advManager's functions pass them.
struct NetCombatSides {
    uint32_t point = 0;
    game::HeroState* leftHero = nullptr;
    map::Army* leftArmy = nullptr;
    int32_t rightPlayer = -1;
    game::TownState* rightTown = nullptr;
    game::HeroState* rightHero = nullptr;
    map::Army* rightArmy = nullptr;
    int32_t seed = 0;
};

// advManager::sendHeroTownData GOG 0x4aeb50: the message built (the owners' gold from their records: an owner outside
// 0..7 refuses, the original reads another record) and sent to toWho (send(toWho, 0, 1)); a failed send shuts the
// game down. false: refused.
bool SendHeroTownData(NetGameState& s, NetGameHost& h, const NetTransport& t, const NetCombatSides& sides,
                      int32_t toWho, int32_t winner, uint8_t retreatWin, uint8_t combatSurrender);

// advManager::receiveHeroTownData GOG 0x4aeee0: the sender, the scalars, the owners' gold (only for an owner above
// 0: player 0's gold is never set - the original's test), new copies of the armies, the town and the heroes the
// message carries, the combat's control seats (g_combatControlNetPos: the sender, this machine). The copies are
// owned by `owned`. An owner past the players refuses.
struct NetCombatReceived {
    int32_t fromWho = -1;
    NetCombatSides sides;
    int8_t winner = 0;
    uint8_t retreatWin = 0, combatSurrender = 0;
    // The new objects (the original's operator new; doNetCombat deletes them).
    std::optional<game::HeroState> leftHero, rightHero;
    std::optional<game::TownState> rightTown;
    std::optional<map::Army> leftArmy, rightArmy;
};
bool ReceiveHeroTownData(NetGameState& s, const CombatInitMessage& m, NetCombatReceived& out);

// The battle the host runs: advManager::doCombat GOG 0x4ad470 (point, the sides, the seed, finishHeroes 0, alternate
// 0) -> the winner.
using DoCombatFn = std::function<int8_t(const NetCombatSides& sides)>;

// advManager::doNetCombat GOG 0x4acd70 (the message from the attacking player): the message read, the window brought
// to the front, the battle's data received, the view centred on the defender when this machine does not control the
// adventure, the battle, the result sent back unless the attacker is human, the copies freed, the retreat and
// surrender globals cleared. 1, or nullopt when refused (a received copy refused, no attacking hero: a null read).
std::optional<int32_t> DoNetCombat(NetGameState& s, NetGameHost& h, const NetTransport& t, NetMsg* msg,
                                   const DoCombatFn& doCombat);

// combatManager::handleCombatPlayerDrop GOG 0x47a500 (dpid, msg): a player not in the session's seats: nothing; a
// player who is neither side: handlePlayerDrop; the attacker (playerIds[0]) dropped: the timed message and the
// message turned into the combat's exit (0x4000, 1); the defender: the timed message, side 1 retreated,
// resetCycleTimers and checkWin(msg).
struct CombatDropWorld {
    std::array<int32_t, 2> playerIds{};  // combatManager +0x54a8
    uint8_t* sideRetreated1 = nullptr;   // combatManager +0x132b1 (m_sideRetreated[1])
    std::function<void()> resetCycleTimers;    // combatManager::resetCycleTimers GOG 0x479f30
    std::function<void(int32_t& msgId, int32_t& codeX)> checkWin;  // combatManager::checkWin(&msg) GOG 0x4762f0
};
bool HandleCombatPlayerDrop(NetGameState& s, NetGameHost& h, CombatDropWorld& w, uint32_t dpid, int32_t& msgId,
                            int32_t& codeX);

// combatManager::m_netMsgHandlerPause: made at the end of the battle's open (CNetMsgHandlerPause's constructor: with
// g_dPlay it takes the session's handler slot, the saved handler's popup state copied), deleted by the battle's close
// (its destructor: the saved handler back, copying the pause's state); h3::net::ScopedSessionPause. While the battle
// runs every other loop's checkHandleNet goes to the pause (nothing handled).
class CombatNetPause {
public:
    explicit CombatNetPause(void** slot) : pause_(slot) {}
    // combatManager::main GOG 0x4740d0 after handleCombatPlayerDrop returned true: CNetMsgHandler::setAbortPopupMsg
    // GOG 0x557910 with the RS_PLAYER_DROPPED message (CMessageKill's setMessage(0): kept, not destroyed). close hands it
    // to the saved handler (the adventure's), whose checkHandleNet handles it first.
    void ParkDroppedMsg(const std::vector<uint8_t>& msg);
    NetMsgHandlerPause& Handler() { return pause_.Handler(); }

private:
    ScopedSessionPause pause_;
};

// CHeroLevelUpdateMsg (0x3c, RS_HERO_LEVEL_UPDATE; its constructor is inlined in advManager::doCombat GOG 0x4ad470):
// the header (m_from -1, the type, the size; the rest 0), the hero's id +0x14, its secondary skills' levels +0x18
// (28), its primary skills +0x34, its skills' count +0x38.
std::array<uint8_t, 0x3c> HeroLevelUpdateMessage(const game::HeroState& h);

}  // namespace h3::net
