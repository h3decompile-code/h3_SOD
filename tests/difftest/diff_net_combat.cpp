// The network battle (h3/net/net_combat) against the image: CCombatInitMsg's write and read (random armies, towns and
// heroes: the wire bytes and the records read back), advManager::sendHeroTownData / receiveHeroTownData /
// doNetCombat and combatManager::handleCombatPlayerDrop over a game object made by the image's constructor, the
// session's globals and traps on the image's callees (the transmission, doCombat, the view's context, the dialogs,
// handlePlayerDrop, checkWin): the calls, the bytes sent, the players' records and the globals compared.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hero_stand.h"
#include "difftest/net_stub_host.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_loop.h"
#include "h3/core/random.h"
#include "h3/net/net_combat.h"
#include "test.h"

using namespace h3::net;
using calltrap::Call;
using calltrap::Conv;

namespace {
namespace nc {  // GOG addresses
constexpr uistand::GogAddr kCombatInitVtable = 0x63e508, kSend = 0x512d40, kReadMessage = 0x512e00;
constexpr uistand::GogAddr kHeroCtor = 0x4d85f0, kTownCtor = 0x5bde80;
constexpr uistand::GogAddr kSendHeroTown = 0x4aeb50, kReceiveHeroTown = 0x4aeee0, kDoNetCombat = 0x4acd70;
constexpr uistand::GogAddr kHandleCombatDrop = 0x47a500;
constexpr uistand::GogAddr kTransmit = 0x5545f0, kDoCombat = 0x4ad470, kHeroContext = 0x417b20, kTownContext = 0x417830;
constexpr uistand::GogAddr kDialogTimeOut = 0x4f6530, kShutDown = 0x4f3690, kHandlePlayerDrop = 0x556430, kCheckWin = 0x4762f0;
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kAdvControl = 0x697788, kRetreated = 0x6985a3, kSurrendered = 0x697744;
constexpr uistand::GogAddr kControlNetPos = 0x69773c, kLocalGamePos = 0x699554, kNetProtocol = 0x6989f0;
constexpr uint32_t kGamePlayers = 0x20ad0, kPlayerSize = 0x168;
constexpr uint32_t kMsgSize = 0xb40, kTown = 0xb0, kLeftHero = 0x218, kRightHero = 0x6aa;
}  // namespace nc

using uistand::At;
std::string N(int64_t v) { return std::to_string(v); }
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

std::vector<std::string> g_ref, g_my;
std::vector<std::vector<uint8_t>> g_refSent, g_mySent;

class Host : public nettest::StubNetGameHost {
public:
    std::vector<std::string>* log = &g_my;
    const char* GeneralText(int id) override {
        texts.push_back("text " + N(id));
        return texts.back().c_str();
    }
    void NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& a) override {
        std::string l = std::string("dialog_timeout ") + text;
        for (int32_t v : a) l += " " + N(v);
        log->push_back(l);
    }
    void ShutDown() override { log->push_back("shut_down"); }
    void SetHeroContext(int32_t hero, int32_t inMove, bool waiting, bool draw) override {
        log->push_back("hero_context " + N(hero) + " " + N(inMove) + " " + N(waiting) + " " + N(draw));
    }
    void SetTownContext(int32_t town, bool waiting, bool update) override {
        log->push_back("town_context " + N(town) + " " + N(waiting) + " " + N(update));
    }
    std::vector<std::string> texts;
};

// The generic hero and town records the messages carry.
h3::game::TownState RandomTown(std::mt19937& r) {
    uint8_t raw[h3::game::kTownStateSize];
    for (uint8_t& b : raw) b = uint8_t(r());
    h3::game::TownState t;
    h3::game::TownFromBytes(raw, t);
    t.name = herotest::RandomText(r, 12);
    return t;
}
h3::map::Army RandomArmy(std::mt19937& r) {
    h3::map::Army a;
    for (int k = 0; k < 7; ++k) {
        a.types[k] = r() % 3 == 0 ? -1 : int32_t(r() % 150);
        a.counts[k] = int32_t(r() % 300);
    }
    return a;
}
CombatInit RandomInit(std::mt19937& r) {
    CombatInit d;
    d.point = uint32_t(r());
    d.leftHero = uint8_t(r() % 2);
    d.rightTown = uint8_t(r() % 2);
    d.rightHero = uint8_t(r() % 2);
    d.seed = int32_t(r());
    d.winner = Between(r, -1, 1);
    d.retreatWin = uint8_t(r() % 2);
    d.combatSurrender = uint8_t(r() % 2);
    d.leftOwner = Between(r, -1, 7);
    d.leftGold = int32_t(r() % 100000);
    d.rightOwner = Between(r, -1, 7);
    d.rightGold = int32_t(r() % 100000);
    d.records.leftArmy = RandomArmy(r);
    d.records.rightArmy = RandomArmy(r);
    d.records.town = RandomTown(r);
    d.records.leftHero = herotest::RandomHero(r);
    d.records.rightHero = herotest::RandomHero(r);
    return d;
}

// An image CCombatInitMsg (its constructor is inlined in the original: the vtable, the header, the members' own
// constructors).
std::vector<uint8_t> NewRefMessage() {
    std::vector<uint8_t> m(nc::kMsgSize + 16, 0);
    herotest::Put32(m.data(), nc::kCombatInitVtable);
    herotest::Put32(m.data() + 4, uint32_t(-1));    // m_from
    herotest::Put32(m.data() + 0xc, uint32_t(kRsCombatInit));
    for (int k = 0; k < 7; ++k) herotest::Put32(m.data() + 0x3c + 4 * k, uint32_t(-1));
    for (int k = 0; k < 7; ++k) herotest::Put32(m.data() + 0x74 + 4 * k, uint32_t(-1));
    ref::CallThis<void*>(nc::kTownCtor, static_cast<void*>(m.data() + nc::kTown));
    ref::CallThis<void*>(nc::kHeroCtor, static_cast<void*>(m.data() + nc::kLeftHero));
    ref::CallThis<void*>(nc::kHeroCtor, static_cast<void*>(m.data() + nc::kRightHero));
    return m;
}
void PutTown(uint8_t* e, const h3::game::TownState& t) {
    uint8_t buf[h3::game::kTownStateSize];
    std::memcpy(buf, e, sizeof buf);
    h3::game::TownToBytes(t, buf);
    std::memcpy(e, buf, h3::game::kTownNameOffset);
    std::memcpy(e + h3::game::kTownNameOffset + 16, buf + h3::game::kTownNameOffset + 16,
                h3::game::kTownStateSize - h3::game::kTownNameOffset - 16);
    herotest::PutVcStr(e + h3::game::kTownNameOffset, t.name);
}
std::string DiffTown(const uint8_t* e, const h3::game::TownState& t) {
    uint8_t buf[h3::game::kTownStateSize];
    std::memcpy(buf, e, sizeof buf);
    h3::game::TownToBytes(t, buf);
    for (uint32_t k = 0; k < h3::game::kTownStateSize; ++k) {
        if (k >= h3::game::kTownNameOffset && k < h3::game::kTownNameOffset + 16) continue;
        if (buf[k] != e[k]) return "town byte +" + N(k) + " " + N(e[k]) + "/" + N(buf[k]);
    }
    if (herotest::VcStr(e + h3::game::kTownNameOffset) != t.name) return "town name";
    return "";
}
void PutInit(uint8_t* m, const CombatInit& d) {
    herotest::Put32(m + 0x18, d.point);
    m[0x1c] = d.leftHero;
    m[0x1d] = d.rightTown;
    m[0x1e] = d.rightHero;
    herotest::Put32(m + 0x20, uint32_t(d.seed));
    herotest::Put32(m + 0x24, uint32_t(d.winner));
    m[0x28] = d.retreatWin;
    m[0x29] = d.combatSurrender;
    herotest::Put32(m + 0x2c, uint32_t(d.leftOwner));
    herotest::Put32(m + 0x30, uint32_t(d.leftGold));
    herotest::Put32(m + 0x34, uint32_t(d.rightOwner));
    herotest::Put32(m + 0x38, uint32_t(d.rightGold));
    std::memcpy(m + 0x3c, &d.records.leftArmy, 0x38);
    std::memcpy(m + 0x74, &d.records.rightArmy, 0x38);
    PutTown(m + nc::kTown, d.records.town);
    herotest::WriteHero(m + nc::kLeftHero, d.records.leftHero);
    herotest::WriteHero(m + nc::kRightHero, d.records.rightHero);
}
std::string DiffInit(const uint8_t* m, const CombatInit& d) {
    std::string out;
    if (herotest::U32At(m + 0x18) != d.point) out += "point ";
    if (m[0x1c] != d.leftHero || m[0x1d] != d.rightTown || m[0x1e] != d.rightHero) out += "flags ";
    if (int32_t(herotest::U32At(m + 0x20)) != d.seed || int32_t(herotest::U32At(m + 0x24)) != d.winner) out += "seed/winner ";
    if (m[0x28] != d.retreatWin || m[0x29] != d.combatSurrender) out += "retreat/surrender ";
    if (int32_t(herotest::U32At(m + 0x2c)) != d.leftOwner || int32_t(herotest::U32At(m + 0x30)) != d.leftGold ||
        int32_t(herotest::U32At(m + 0x34)) != d.rightOwner || int32_t(herotest::U32At(m + 0x38)) != d.rightGold)
        out += "owners/gold ";
    if (std::memcmp(m + 0x3c, &d.records.leftArmy, 0x38) || std::memcmp(m + 0x74, &d.records.rightArmy, 0x38)) out += "armies ";
    const std::string t = DiffTown(m + nc::kTown, d.records.town);
    if (!t.empty()) out += t + " ";
    const std::string l = herotest::DiffHero(m + nc::kLeftHero, d.records.leftHero);
    if (!l.empty()) out += "left hero: " + l;
    const std::string rr = herotest::DiffHero(m + nc::kRightHero, d.records.rightHero);
    if (!rr.empty()) out += "right hero: " + rr;
    return out;
}

// Two sent messages, the bytes ours leaves undefined masked.
std::string DiffSent(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b,
                     const std::vector<std::pair<int32_t, int32_t>>& undefined) {
    if (a.size() != b.size()) return "sent size " + N(int64_t(a.size())) + " vs " + N(int64_t(b.size()));
    std::vector<bool> skip(a.size(), false);
    for (auto [from, count] : undefined)
        for (int32_t k = 0; k < count; ++k)
            if (size_t(0x14 + from + k) < skip.size()) skip[size_t(0x14 + from + k)] = true;
    std::string out;
    int shown = 0;
    for (size_t k = 0; k < a.size(); ++k)
        if (!skip[k] && a[k] != b[k] && shown++ < (std::getenv("H3_ALL_DIFFS") ? 100000 : 12)) out += "sent byte " + N(int64_t(k)) + " " + N(a[k]) + "/" + N(b[k]) + " ";
    return out;
}

}  // namespace

TEST(Diff_NetCombat) {
    herotest::HeroStand hs;
    if (!hs.ok) SKIP("no game data");
    uint8_t* game = hs.g;
    uint32_t& gamePtr = At<uint32_t>(uint32_t(herotest::hs::kMain));
    const uint32_t savedGame = gamePtr;
    gamePtr = uint32_t(uintptr_t(game));
    calltrap::Traps t;
    // transmitRemoteData: the message in ECX, toWho in EDX, the flags on the stack.
    t.Add(nc::kTransmit, 2, Conv::Callee, [](const Call& c) {
        const auto* m = reinterpret_cast<const NetMsg*>(uintptr_t(c.ecx));
        const auto* p = reinterpret_cast<const uint8_t*>(m);
        g_refSent.emplace_back(p, p + m->size);
        g_ref.push_back("transmit to " + N(int32_t(c.edx)) + " " + N(c.A(0) & 0xff) + N(c.A(1) & 0xff));
        return 1u;
    });
    int32_t refWinner = 0;
    t.Add(nc::kDoCombat, 10, Conv::Callee, [&refWinner](const Call& c) {
        g_ref.push_back("do_combat " + N(c.A(0)) + " " + N(c.A(1) != 0) + " " + N(c.I(3)) + " " + N(c.A(4) != 0) + " " +
                        N(c.A(5) != 0) + " " + N(c.I(7)) + " " + N(c.I(8)) + " " + N(c.I(9)));
        return uint32_t(refWinner);
    });
    t.Add(nc::kHeroContext, 4, Conv::Callee, [](const Call& c) {
        g_ref.push_back("hero_context " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.A(2) & 0xff) + " " + N(c.A(3) & 0xff));
        return 0u;
    });
    t.Add(nc::kTownContext, 3, Conv::Callee, [](const Call& c) {
        g_ref.push_back("town_context " + N(c.I(0)) + " " + N(c.A(1) & 0xff) + " " + N(c.A(2) & 0xff));
        return 0u;
    });
    std::vector<std::string> generalTexts;
    t.Add(nc::kDialogTimeOut, 10, Conv::Callee, [](const Call& c) {
        std::string l = std::string("dialog_timeout ") + reinterpret_cast<const char*>(uintptr_t(c.ecx)) + " " +
                        N(int32_t(c.edx));
        for (int i = 0; i < 10; ++i) l += " " + N(c.I(i));
        g_ref.push_back(l);
        return 0u;
    });
    t.Add(nc::kShutDown, 0, Conv::Callee, [](const Call&) {
        g_ref.push_back("shut_down");
        return 0u;
    });
    t.Add(nc::kHandlePlayerDrop, 0, Conv::Callee, [](const Call& c) {
        g_ref.push_back("player_drop " + N(c.ecx));
        return 0u;
    });
    t.Add(nc::kCheckWin, 1, Conv::Callee, [](const Call&) {
        g_ref.push_back("check_win");
        return 0u;
    });
    // g_generalText's lines: "text <n>" on both sides.
    std::vector<std::string> lines;
    for (int i = 0; i < 500; ++i) lines.push_back("text " + N(i));
    std::vector<const char*> linePtrs;
    for (const auto& l : lines) linePtrs.push_back(l.c_str());
    alignas(4) uint8_t fakeText[0x40] = {};
    herotest::Put32(fakeText + 0x20, uint32_t(uintptr_t(linePtrs.data())));
    uint32_t& generalText = At<uint32_t>(uistand::GogAddr(0x6a5d5c));
    const uint32_t savedText = generalText;
    generalText = uint32_t(uintptr_t(fakeText));
    const int32_t savedRemote = At<int32_t>(nc::kRemoteOn), savedControl = At<int32_t>(nc::kAdvControl);
    const int32_t savedLocal = At<int32_t>(nc::kLocalGamePos), savedProtocol = At<int32_t>(nc::kNetProtocol);

    NetGameState s;
    Host host;
    NetTransport transport;
    transport.transmit = [](NetMsg* m, int32_t toWho, bool compress, bool guaranteed) {
        const auto* p = reinterpret_cast<const uint8_t*>(m);
        g_mySent.emplace_back(p, p + m->size);
        g_my.push_back("transmit to " + N(toWho) + " " + N(compress) + N(guaranteed));
        return 1;
    };
    std::mt19937 r(0x4acd70);
    int bad = 0, cases = 0, refused = 0, outOfRange = 0, truncated = 0, truncatedRefused = 0;
    int ops[4] = {};
    auto fail = [&](int c, const std::string& what, const std::string& d) {
        if (!d.empty() && (bad++ < 8 || std::getenv("H3_ALL_DIFFS"))) test::Fail(__FILE__, __LINE__, "case " + N(c) + " " + what + ": " + d);
    };
    for (int c = 0; c < test::Cases(1200) && (bad < 8 || std::getenv("H3_ALL_DIFFS")); ++c) {
        g_ref.clear(), g_my.clear(), g_refSent.clear(), g_mySent.clear();
        // The players: gold, dpids, human flags; the session's globals.
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = game + nc::kGamePlayers + nc::kPlayerSize * p;
            herotest::Put32(e + player_field::kResources + 24, uint32_t(r() % 50000));
            herotest::Put32(e + player_field::kDpid, r() % 3 ? uint32_t(100 + p) : uint32_t(0));
            e[player_field::kIsHuman] = uint8_t(r() % 2);
            std::memcpy(s.Player(p), e, kPlayerRecordSize);
        }
        s.remoteOn = At<int32_t>(nc::kRemoteOn) = int32_t(r() % 2);
        s.thisNetGotAdventureControl = At<int32_t>(nc::kAdvControl) = int32_t(r() % 2);
        s.localGamePos = At<int32_t>(nc::kLocalGamePos) = int32_t(r() % 8);
        s.mpNetProtocol = At<int32_t>(nc::kNetProtocol) = 0;
        s.combatRetreated = At<uint8_t>(nc::kRetreated) = uint8_t(r() % 2);
        s.combatSurrendered = At<uint8_t>(nc::kSurrendered) = uint8_t(r() % 2);
        s.combatControlNetPos = {-5, -5};
        At<int32_t>(nc::kControlNetPos) = At<int32_t>(nc::kControlNetPos + 4) = -5;
        const int op = int(r() % 4);
        ++ops[op];
        ++cases;
        CombatInit d = RandomInit(r);
        std::vector<uint8_t> refMsg = NewRefMessage();
        PutInit(refMsg.data(), d);
        alignas(4) uint8_t adv[0x400] = {};
        if (op == 0) {
            // write: the wire bytes; read: the records back.
            const int32_t toWho = Between(r, 0, 127);
            ref::CallThis<uint8_t>(nc::kSend, static_cast<void*>(refMsg.data()), toWho, 0, 1);
            CombatInitMessage mine;
            mine.data = d;
            mine.Send(transport, toWho, false, true);
            std::string diff = g_ref == g_my ? "" : "calls ";
            if (diff.empty() && g_refSent.size() == 1 && g_mySent.size() == 1)
                diff = DiffSent(g_refSent[0], g_mySent[0], mine.undefined);
            fail(c, "write", diff);
            if (g_mySent.size() != 1) continue;
            std::vector<uint8_t> wire = g_mySent[0];
            std::vector<uint8_t> refRead = NewRefMessage();
            ref::CallThis<uint8_t>(nc::kReadMessage, static_cast<void*>(refRead.data()), static_cast<void*>(wire.data()));
            CombatInitMessage back;
            back.ReadMessage(reinterpret_cast<NetMsg*>(wire.data()));
            if (back.refused) {
                ++refused;
                continue;
            }
            fail(c, "read", DiffInit(refRead.data(), back.data));
            // GF-NET-07: the message cut short by 1..4 bytes (its size field with it) and cut inside the scalars: the
            // original's reads past the end come back short and it goes on with what the record held; ours reads
            // alike or refuses (a record's load past the data end).
            if (c % 4 == 0)
                for (const size_t cut : {size_t(1), size_t(2), size_t(3), size_t(4), wire.size() - 0x20}) {
                    if (cut >= wire.size() - sizeof(NetMsg)) continue;
                    std::vector<uint8_t> w2(wire.begin(), wire.end() - std::ptrdiff_t(cut));
                    reinterpret_cast<NetMsg*>(w2.data())->size = uint32_t(w2.size());
                    std::vector<uint8_t> refCut = NewRefMessage();
                    PutInit(refCut.data(), back.data);  // what the record held before: the read's last message
                    CombatInitMessage cutBack;
                    cutBack.data = back.data;
                    const uint8_t ri = ref::CallThis<uint8_t>(nc::kReadMessage, static_cast<void*>(refCut.data()),
                                                              static_cast<void*>(w2.data()));
                    const uint8_t ro = cutBack.ReadMessage(reinterpret_cast<NetMsg*>(w2.data()));
                    ++truncated;
                    if (cutBack.refused) {
                        ++truncatedRefused;
                        continue;
                    }
                    if (ri != ro) fail(c, "cut read result", N(ri) + "/" + N(ro));
                    fail(c, "cut read by " + N(int64_t(cut)), DiffInit(refCut.data(), cutBack.data));
                }
        } else if (op == 1) {
            // receiveHeroTownData over the message (the header's sender random).
            const int32_t from = Between(r, -1, 7);
            herotest::Put32(refMsg.data() + 4, uint32_t(from));
            int32_t fromWho = 0, rightPlayer = 0, seed = 0;
            uint32_t point = 0;
            void *lh = nullptr, *la = nullptr, *rt = nullptr, *rh = nullptr, *ra = nullptr;
            int8_t winner = 0;
            uint8_t ret = 0, sur = 0;
            const bool badOwner = d.leftOwner > 7 || d.rightOwner > 7;
            if (badOwner) continue;
            ref::CallThis<void>(nc::kReceiveHeroTown, static_cast<void*>(adv), static_cast<void*>(refMsg.data()),
                                &fromWho, &point, &lh, &la, &rightPlayer, &rt, &rh, &ra, &seed, &winner, &ret, &sur);
            CombatInitMessage mine;
            mine.data = d;
            mine.netmsg.from = from;
            NetCombatReceived out;
            if (!ReceiveHeroTownData(s, mine, out)) {
                ++refused;
                continue;
            }
            std::string diff;
            if (fromWho != out.fromWho || point != out.sides.point || seed != out.sides.seed || winner != out.winner ||
                ret != out.retreatWin || sur != out.combatSurrender || rightPlayer != out.sides.rightPlayer)
                diff += "scalars ";
            if ((lh != nullptr) != out.leftHero.has_value() || (rh != nullptr) != out.rightHero.has_value() ||
                (rt != nullptr) != out.rightTown.has_value())
                diff += "objects ";
            if (diff.empty()) {
                if (std::memcmp(la, &*out.leftArmy, 0x38) || std::memcmp(ra, &*out.rightArmy, 0x38)) diff += "armies ";
                if (lh) diff += herotest::DiffHero(static_cast<uint8_t*>(lh), *out.leftHero);
                if (rh) diff += herotest::DiffHero(static_cast<uint8_t*>(rh), *out.rightHero);
                if (rt) diff += DiffTown(static_cast<uint8_t*>(rt), *out.rightTown);
            }
            for (int p = 0; p < 8; ++p)
                if (std::memcmp(game + nc::kGamePlayers + nc::kPlayerSize * p, s.Player(p), kPlayerRecordSize))
                    diff += "player " + N(p) + " ";
            if (At<int32_t>(nc::kControlNetPos) != s.combatControlNetPos[0] ||
                At<int32_t>(nc::kControlNetPos + 4) != s.combatControlNetPos[1])
                diff += "control seats ";
            fail(c, "receive", diff);
        } else if (op == 2) {
            // doNetCombat over a message our side wrote (the attacker's).
            if (d.leftOwner > 7 || d.rightOwner > 7) continue;
            d.leftHero = 1;
            d.records.leftHero.owner = int8_t(Between(r, 0, 7));
            if (d.rightHero) d.records.rightHero.owner = int8_t(Between(r, 0, 7));
            // GF-NET-05: half the battles with the records' ids out of range (a hacked peer's message): the heroes'
            // ids, the town's number (a byte) and the right side's player. doNetCombat indexes nothing with them
            // (setHeroContext / setTownContext get them: compared through the traps); an owner past 7 makes
            // receiveHeroTownData write the gold past the game's player table (ours refuses: skipped above).
            if (r() % 2) {
                static const int32_t kIds[] = {-1, 0, 155, 156, 200, 255, 0x7fffffff, int32_t(0x80000000)};
                d.records.leftHero.id = kIds[r() % 8];
                d.records.rightHero.id = kIds[r() % 8];
                d.records.town.number = uint8_t(kIds[r() % 6]);
                d.rightOwner = Between(r, -1, 7);
                d.rightTown = uint8_t(r() % 2);
                d.rightHero = uint8_t(r() % 2);
                ++outOfRange;
            }
            CombatInitMessage mine;
            mine.data = d;
            mine.netmsg.from = Between(r, 0, 7);
            mine.Send(transport, 0, false, false);
            std::vector<uint8_t> wire = g_mySent[0];
            g_my.clear(), g_mySent.clear();
            refWinner = Between(r, -1, 1);
            std::vector<uint8_t> refWire = wire;
            const int32_t refResult = ref::CallThis<int32_t>(nc::kDoNetCombat, static_cast<void*>(adv),
                                                             static_cast<void*>(refWire.data()));
            const DoCombatFn doCombat = [&](const NetCombatSides& sd) {
                g_my.push_back("do_combat " + N(sd.point) + " " + N(sd.leftHero != nullptr) + " " + N(sd.rightPlayer) +
                               " " + N(sd.rightTown != nullptr) + " " + N(sd.rightHero != nullptr) + " " +
                               N(sd.seed) + " 0 0");
                return int8_t(refWinner);
            };
            const std::optional<int32_t> ours =
                DoNetCombat(s, host, transport, reinterpret_cast<NetMsg*>(wire.data()), doCombat);
            if (!ours) {
                ++refused;
                continue;
            }
            std::string diff;
            if (refResult != *ours) diff += "result ";
            if (g_ref != g_my) {
                diff += "calls:";
                for (const auto& l : g_ref) diff += " [" + l + "]";
                diff += " vs";
                for (const auto& l : g_my) diff += " [" + l + "]";
            } else if (g_refSent.size() == 1 && g_mySent.size() == 1) {
                CombatInitMessage again;  // the undefined bytes of what was sent back
                again.ReadMessage(reinterpret_cast<NetMsg*>(g_mySent[0].data()));
                again.constructedTown = !again.data.rightTown;
                again.constructedLeftHero = !again.data.leftHero;
                again.constructedRightHero = !again.data.rightHero;
                std::vector<std::pair<int32_t, int32_t>> undefined;
                {
                    MemoryFile f;
                    f.Write(&again.netmsg, sizeof(NetMsg));
                    again.Write(f);
                    undefined = again.undefined;
                }
                diff += DiffSent(g_refSent[0], g_mySent[0], undefined);
                if (std::getenv("H3_DUMP") && !diff.empty()) {
                    for (const auto* v : {&g_refSent[0], &g_mySent[0], &wire}) {
                        for (size_t k = 150; k < 340 && k < v->size(); ++k) std::printf("%02x", (*v)[k]);
                        std::printf("\n");
                    }
                }
            }
            if (At<uint8_t>(nc::kRetreated) != s.combatRetreated || At<uint8_t>(nc::kSurrendered) != s.combatSurrendered)
                diff += "combat globals ";
            for (int p = 0; p < 8; ++p)
                if (std::memcmp(game + nc::kGamePlayers + nc::kPlayerSize * p, s.Player(p), kPlayerRecordSize))
                    diff += "player " + N(p) + " ";
            fail(c, "doNetCombat", diff);
        } else {
            // handleCombatPlayerDrop on a combat manager with its seats.
            std::vector<uint8_t> cm(0x14100, 0);
            CombatDropWorld w;
            w.playerIds = {Between(r, -1, 7), Between(r, -1, 7)};
            herotest::Put32(cm.data() + 0x54a8, uint32_t(w.playerIds[0]));
            herotest::Put32(cm.data() + 0x54ac, uint32_t(w.playerIds[1]));
            uint8_t retreated = 0;
            w.sideRetreated1 = &retreated;
            int resets = 0;
            // The sides' stacks for the inlined resetCycleTimers (net/debug coverage round 2): counts, and fidget
            // frequencies around its 51 (H3MonsterAnimation +0x44 of each army +0x110); ours runs
            // h3::combat::ResetCycleTimers on a Battle with the same stacks, the image's clock read and the same
            // CRT rand seed.
            auto battle = std::make_unique<h3::combat::Battle>();
            for (int side = 0; side < 2; ++side) {
                const int n = r() % 3 ? 0 : Between(r, 1, 20);
                herotest::Put32(cm.data() + 0x54bc + 4 * side, uint32_t(n));
                battle->stackCount[size_t(side)] = n;
                for (int i = 0; i < n; ++i) {
                    static const int32_t kFidgets[] = {0, 30, 51, 52, 53, 100, 400};
                    const int32_t f = kFidgets[r() % 7];
                    herotest::Put32(cm.data() + 0x54cc + 0x6ee8 * side + 0x548 * i + 0x154, uint32_t(f));
                    std::memcpy(battle->stacks[size_t(side)][size_t(i)].creatureAnimation + 0x44, &f, 4);
                }
            }
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(herotest::hs::kSrand, seed);
            h3::Random rng;
            rng.Seed(seed);
            w.resetCycleTimers = [&] {
                ++resets;
                uint32_t now;
                std::memcpy(&now, cm.data() + 0x53fc, 4);  // the image's GameTime::get of the same call
                h3::combat::ResetCycleTimers(*battle, now, rng);
            };
            w.checkWin = [](int32_t&, int32_t&) { g_my.push_back("check_win"); };
            const uint32_t dpid = r() % 4 ? uint32_t(100 + r() % 8) : uint32_t(r() % 3);
            alignas(4) int32_t refMsgBuf[8] = {7, 8, 9, 10, 11, 12, 13, 14};
            const uint8_t refResult = ref::CallThis<uint8_t>(nc::kHandleCombatDrop, static_cast<void*>(cm.data()), dpid,
                                                             static_cast<void*>(refMsgBuf));
            int32_t msgId = 7, codeX = 8;
            // handlePlayerDrop is trapped on the image's side: ours logs it the same way.
            const int32_t pos = GetGamePosFromDpid(s, dpid);
            bool ours;
            if (pos != -1 && pos != w.playerIds[0] && pos != w.playerIds[1]) {
                g_my.push_back("player_drop " + N(dpid));
                ours = false;
            } else {
                ours = HandleCombatPlayerDrop(s, host, w, dpid, msgId, codeX);
            }
            std::string diff;
            if ((refResult != 0) != ours) diff += "result ";
            if (refMsgBuf[0] != msgId || refMsgBuf[1] != codeX) diff += "message ";
            if (cm[0x132b1] != retreated) diff += "retreated ";
            for (int side = 0; side < 2 && resets; ++side)
                for (int i = 0; i < battle->stackCount[size_t(side)]; ++i) {
                    uint32_t last;
                    std::memcpy(&last, cm.data() + 0x54cc + 0x6ee8 * side + 0x548 * i + 0xfc, 4);
                    if (last != battle->stacks[size_t(side)][size_t(i)].lastAnimationTime)
                        diff += "cycle timer " + N(side) + "/" + N(i) + " ";
                }
            if (g_ref != g_my) {
                diff += "calls:";
                for (const auto& l : g_ref) diff += " [" + l + "]";
                diff += " vs";
                for (const auto& l : g_my) diff += " [" + l + "]";
            }
            fail(c, "handleCombatPlayerDrop", diff);
        }
    }
    At<int32_t>(nc::kRemoteOn) = savedRemote;
    At<int32_t>(nc::kAdvControl) = savedControl;
    At<int32_t>(nc::kLocalGamePos) = savedLocal;
    At<int32_t>(nc::kNetProtocol) = savedProtocol;
    generalText = savedText;
    gamePtr = savedGame;
    std::printf("  %d cases (messages %d, receives %d, doNetCombat %d - %d with ids out of range, drops %d), "
                "%d refused\n", cases, ops[0], ops[1], ops[2], outOfRange, ops[3], refused);
    std::printf("  GF-NET-07: %d reads of a cut message (%d refused: a record past the data end)\n", truncated,
                truncatedRefused);
    NEED_AT_LEAST("cut_messages", truncated, 1);
    CHECK_EQ(bad, 0);
}
