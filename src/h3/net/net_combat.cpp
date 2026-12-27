// The network battle (net_combat.h). homm3-decomp events.cpp, command.cpp; GOG addresses.
#include "h3/net/net_combat.h"

#include <cstring>
#include <functional>

#include "h3/save/save_game.h"

namespace h3::net {

namespace {

constexpr int kTextCombatLocalPlayerDropped = 416, kTextCombatRemotePlayerDropped = 417;
constexpr int kGold = 6;

// The records' saves write into the message's memory file.
class FileOver : public save::SaveFile {
public:
    FileOver(AbstractFile& f, uint32_t start, std::vector<std::pair<int32_t, int32_t>>& undefined)
        : f_(f), start_(start), undefined_(undefined) {}
    int32_t Write(const void* data, int32_t len) override {
        last_ = written_;
        written_ += uint32_t(len);
        return f_.Write(data, len);
    }
    void Undefined(int32_t from, int32_t count) override {
        undefined_.push_back({int32_t(start_ + last_) + from, count});
    }

private:
    AbstractFile& f_;
    uint32_t start_;
    uint32_t written_ = 0, last_ = 0;
    std::vector<std::pair<int32_t, int32_t>>& undefined_;
};

int32_t* Gold(NetGameState& s, int32_t player) {
    if (player < 0 || player >= kNumPlayers) return nullptr;
    return reinterpret_cast<int32_t*>(s.Player(player) + player_field::kResources + 4 * kGold);
}

template <class T>
void Put(AbstractFile& out, T v) {
    out.Write(&v, sizeof v);
}
template <class T>
T Get(AbstractFile& in) {
    T v{};
    in.Read(&v, sizeof v);  // readValue: unchecked (a short read keeps what it got)
    return v;
}

}  // namespace

// CCombatInitMsg::read GOG 0x4ad1f0. The records' loads (armyGroup::load GOG 0x44aa40, town::load GOG 0x5bcd60,
// hero::load GOG 0x4d7a20) are h3/save's.
uint8_t CombatInitMessage::Read(AbstractFile& in) {
    refused = false;
    CombatInit& d = data;
    in.Read(&d.point, sizeof d.point);
    d.leftHero = Get<char>(in) != 0;
    d.rightTown = Get<char>(in) != 0;
    d.rightHero = Get<char>(in) != 0;
    d.seed = Get<int32_t>(in);
    d.winner = Get<char>(in);
    d.retreatWin = Get<char>(in) != 0;
    d.combatSurrender = Get<char>(in) != 0;
    d.leftOwner = Get<char>(in);
    d.leftGold = Get<int32_t>(in);
    d.rightOwner = Get<char>(in);
    d.rightGold = Get<int32_t>(in);
    // The records: the rest of the memory file (MemoryFile's buffer over the received message).
    auto* file = dynamic_cast<MemoryFile*>(&in);
    if (!file) {
        refused = true;
        return 1;
    }
    size_t pos = file->position;
    if (save::LoadNetCombatRecords(reinterpret_cast<const uint8_t*>(file->buffer), file->capacity, pos, d.records) != 0)
        refused = true;
    file->position = uint32_t(pos);
    return 1;
}

// CCombatInitMsg::write GOG 0x4ad340. The records' saves: armyGroup::save GOG 0x44a6d0, town::save GOG 0x5bd6f0,
// hero::save GOG 0x4d8330 (h3/save).
uint8_t CombatInitMessage::Write(AbstractFile& out) const {
    undefined.clear();
    const CombatInit& d = data;
    auto* file = dynamic_cast<MemoryFile*>(&out);
    const uint32_t start = file ? file->position - uint32_t(sizeof(NetMsg)) : 0;
    out.Write(&d.point, sizeof d.point);
    Put<char>(out, char(d.leftHero));
    Put<char>(out, char(d.rightTown));
    Put<char>(out, char(d.rightHero));
    Put<int32_t>(out, d.seed);
    Put<char>(out, char(d.winner));
    Put<char>(out, char(d.retreatWin));
    Put<char>(out, char(d.combatSurrender));
    Put<char>(out, char(d.leftOwner));
    Put<int32_t>(out, d.leftGold);
    Put<char>(out, char(d.rightOwner));
    Put<int32_t>(out, d.rightGold);
    const uint32_t recordsAt = start + 4 + 3 + 4 + 3 + 1 + 4 + 1 + 4;
    FileOver f(out, recordsAt, undefined);
    save::SaveArmy(f, d.records.leftArmy);
    save::SaveArmy(f, d.records.rightArmy);
    // The position in the payload (the memory file's position less the header).
    const auto here = [&] { return file ? int32_t(file->position) - int32_t(sizeof(NetMsg)) : 0; };
    const auto record = [&](bool constructed, const std::function<void()>& save) {
        const int32_t from = here();
        save();
        if (constructed) undefined.push_back({from, here() - from});
    };
    record(constructedTown, [&] { save::SaveTown(f, d.records.town); });
    record(constructedLeftHero, [&] { save::SaveHero(f, d.records.leftHero); });
    record(constructedRightHero, [&] { save::SaveHero(f, d.records.rightHero); });
    return 1;
}

// advManager::sendHeroTownData GOG 0x4aeb50. Inlined here: CCombatInitMsg's constructor (t_complex_net_message GOG
// 0x512c50: CombatInitMessage's base), the members' constructors (town::town GOG 0x5bde80, hero::hero GOG 0x4d85f0: what they leave
// uninitialized is undefined on the wire, the constructed* flags), the records' operator=
// (armyGroup's, town::operator= and hero::operator= GOG 0x406480: memberwise copies), ~CCombatInitMsg GOG 0x4ad130.
// The send: t_complex_net_message::send GOG 0x512d40; not ported (the host's): shutDown GOG 0x4f3690.
// not ported: hero::hero's resets of the hero screen's g_heroScreenWindow / g_heroScreenArmySlot (the message's two
// hero members; the network battle runs with no hero screen open).
bool SendHeroTownData(NetGameState& s, NetGameHost& h, const NetTransport& t, const NetCombatSides& sides,
                      int32_t toWho, int32_t winner, uint8_t retreatWin, uint8_t combatSurrender) {
    CombatInitMessage m;
    CombatInit& d = m.data;
    d.point = sides.point;
    d.leftHero = sides.leftHero != nullptr;
    d.rightHero = sides.rightHero != nullptr;
    d.rightTown = sides.rightTown != nullptr;
    d.seed = sides.seed;
    d.winner = winner;
    d.retreatWin = retreatWin;
    d.combatSurrender = combatSurrender;
    if (sides.leftHero) {
        d.leftOwner = sides.leftHero->owner;
        const int32_t* gold = Gold(s, sides.leftHero->owner);
        if (!gold) return false;
        d.leftGold = *gold;
    } else {
        d.leftOwner = -1;
        d.leftGold = 0;
    }
    d.rightOwner = sides.rightPlayer;
    if (sides.rightHero) {
        const int32_t* gold = Gold(s, sides.rightHero->owner);
        if (!gold) return false;
        d.rightGold = *gold;
    } else {
        d.rightGold = 0;
    }
    if (!sides.leftArmy || !sides.rightArmy) return false;  // dereferenced unconditionally in the original
    d.records.leftArmy = *sides.leftArmy;
    d.records.rightArmy = *sides.rightArmy;
    if (sides.rightTown) d.records.town = *sides.rightTown;
    if (sides.leftHero) d.records.leftHero = *sides.leftHero;
    if (sides.rightHero) d.records.rightHero = *sides.rightHero;
    m.constructedTown = !sides.rightTown;
    m.constructedLeftHero = !sides.leftHero;
    m.constructedRightHero = !sides.rightHero;
    if (!m.Send(t, toWho, false, true)) h.ShutDown();
    return true;
}

// advManager::receiveHeroTownData GOG 0x4aeee0. Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20, the copies'
// constructors (armyGroup, town::town GOG 0x5bde80, hero::hero GOG 0x4d85f0) and operator=.
bool ReceiveHeroTownData(NetGameState& s, const CombatInitMessage& m, NetCombatReceived& out) {
    const CombatInit& d = m.data;
    out = NetCombatReceived{};
    out.sides.rightPlayer = -1;
    out.fromWho = m.netmsg.from;
    out.sides.point = d.point;
    out.sides.seed = d.seed;
    out.winner = int8_t(d.winner);
    out.retreatWin = d.retreatWin;
    out.combatSurrender = d.combatSurrender;
    if (d.leftOwner > 0) {
        int32_t* gold = Gold(s, d.leftOwner);
        if (!gold) return false;
        *gold = d.leftGold;
    }
    out.sides.rightPlayer = d.rightOwner;
    if (d.rightOwner > 0) {
        int32_t* gold = Gold(s, d.rightOwner);
        if (!gold) return false;
        *gold = d.rightGold;
    }
    out.leftArmy = d.records.leftArmy;
    out.rightArmy = d.records.rightArmy;
    out.sides.leftArmy = &*out.leftArmy;
    out.sides.rightArmy = &*out.rightArmy;
    if (d.rightTown) {
        out.rightTown = d.records.town;
        out.sides.rightTown = &*out.rightTown;
    }
    s.combatControlNetPos[0] = out.fromWho;
    s.combatControlNetPos[1] = GetLocalPlayerGamePos(s);
    if (d.leftHero) {
        out.leftHero = d.records.leftHero;
        out.sides.leftHero = &*out.leftHero;
    }
    if (d.rightHero) {
        out.rightHero = d.records.rightHero;
        out.sides.rightHero = &*out.rightHero;
    }
    return true;
}

// advManager::doNetCombat GOG 0x4acd70. Inlined here: CCombatInitMsg's constructor and destructor (t_complex_net_message
// GOG 0x512c50: CombatInitMessage's base); the window calls
// (USER32 IsIconic, ShowWindow(SW_RESTORE), SetForegroundWindow) are the host's; t_complex_net_message::readMessage
// GOG 0x512e00. not ported (the host's): advManager::doCombat GOG 0x4ad470 (doCombat), advManager::setHeroContext
// GOG 0x417b20, setTownContext GOG 0x417830 (the host's SetHeroContext / SetTownContext); the copies' destructors
// (armyGroup, town, hero: ours are values).
std::optional<int32_t> DoNetCombat(NetGameState& s, NetGameHost& h, const NetTransport& t, NetMsg* msg,
                                   const DoCombatFn& doCombat) {
    CombatInitMessage m;
    m.ReadMessage(msg);
    if (m.refused) return std::nullopt;
    if (h.IsIconic()) h.ShowWindowRestore();
    h.SetForegroundWindow();
    NetCombatReceived r;
    if (!ReceiveHeroTownData(s, m, r)) return std::nullopt;
    s.combatRetreated = r.retreatWin;
    s.combatSurrendered = r.combatSurrender;
    if (!r.sides.leftHero) return std::nullopt;  // leftHero->m_owner: a null read
    const int32_t leftPlayer = r.sides.leftHero->owner;
    if (s.remoteOn && !s.thisNetGotAdventureControl) {
        if (r.sides.rightHero)
            h.SetHeroContext(r.sides.rightHero->id, 0, true, true);
        else if (r.sides.rightTown)
            h.SetTownContext(int8_t(r.sides.rightTown->number), true, true);  // town::m_id: a signed byte
    }
    const int8_t winner = doCombat(r.sides);
    if (!s.IsHuman(leftPlayer)) {
        if (!SendHeroTownData(s, h, t, r.sides, r.fromWho, winner, s.combatRetreated, s.combatSurrendered))
            return std::nullopt;
    }
    s.combatRetreated = 0;
    s.combatSurrendered = 0;
    return 1;
}

void CombatNetPause::ParkDroppedMsg(const std::vector<uint8_t>& msg) {
    NetMsg* m = NewMsg(uint32_t(msg.size()));
    std::memcpy(m, msg.data(), msg.size());
    pause_.Handler().abortPopupMsg = m;
}

// combatManager::handleCombatPlayerDrop GOG 0x47a500. Inlined here: game::getGamePosFromDPID GOG 0x4cec20;
// combatManager::resetCycleTimers (inlined in the original, with its GameTime::get GOG 0x4f82e0 and random GOG
// 0x50b230) is the caller's (w.resetCycleTimers: h3/combat's ResetCycleTimers).
// not ported (the host's): normalDialogTimeOut GOG 0x4f6530 (NormalDialogTimeOut).
bool HandleCombatPlayerDrop(NetGameState& s, NetGameHost& h, CombatDropWorld& w, uint32_t dpid, int32_t& msgId,
                            int32_t& codeX) {
    const int32_t pos = GetGamePosFromDpid(s, dpid);
    if (pos == -1) return false;
    if (pos != w.playerIds[0] && pos != w.playerIds[1]) {
        HandlePlayerDrop(s, h, dpid);
        return false;
    }
    static const std::array<int32_t, 11> kTimed = {1, 15000, -1, -1, -1, 0, -1, 0, -1, -1, 0};
    if (pos == w.playerIds[0]) {
        h.NormalDialogTimeOut(h.GeneralText(kTextCombatLocalPlayerDropped), kTimed);
        msgId = 0x4000;
        codeX = 1;
        return true;
    }
    h.NormalDialogTimeOut(h.GeneralText(kTextCombatRemotePlayerDropped), kTimed);
    if (w.sideRetreated1) *w.sideRetreated1 = 1;
    if (w.resetCycleTimers) w.resetCycleTimers();
    if (w.checkWin) w.checkWin(msgId, codeX);
    return true;
}

std::array<uint8_t, 0x3c> HeroLevelUpdateMessage(const game::HeroState& h) {
    std::array<uint8_t, 0x3c> m{};
    const int32_t header[5] = {-1, 0, kRsHeroLevelUpdate, 0x3c, 0};
    std::memcpy(m.data(), header, sizeof header);
    const int32_t id = h.id;
    std::memcpy(m.data() + 0x14, &id, 4);
    std::memcpy(m.data() + 0x18, h.secSkill, 28);
    std::memcpy(m.data() + 0x34, h.primarySkill, 4);
    std::memcpy(m.data() + 0x38, &h.secSkillCount, 4);
    return m;
}

}  // namespace h3::net
