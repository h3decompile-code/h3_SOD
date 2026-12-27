// Diff test of the victory and loss conditions and the end of the game (h3/game/victory.*): on the test maps
// game::newMap runs on both sides (newmap_stand.h) and, when both hold the same game, operations follow on both sides:
// each victory and loss check with a synthetic condition of its type made to be met often (the artifact on a hero of
// the current player or the parts of its combination, the creatures and resources the player has, a town's position
// with its hall, fort and grail, a hero, a monster's cell with or without the other monsters, the dwellings and mines
// flagged by the local team, the date around the limit), the in-play claims of mines, dwellings, garrisons and
// shipyards, playerDead, checkEndGame (players without heroes or towns, the countdown, met conditions, the solo seat,
// forced results) and the sweeps at the end and start of a turn, with random session globals. The image's
// normalDialog is redirected to a recorder (text and arguments) and hero::deallocate's screen calls to no-op thunks.
// After each operation the result, the dialogs, the end-of-game globals, the players' countdown and local flags and
// the whole game state (MapRun::Compare) are compared.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/coverage.h"
#include "difftest/newmap_stand.h"
#include "difftest/read_sites.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/garrison.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/game/victory.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::EndGameDialog;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;

namespace {

namespace v {
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};   // fastcall normalDialog(text, type, 10 more)
constexpr ref::Addr kCheckEndGame = {0x4f3370, 0};   // fastcall checkEndGame(forceWin)
constexpr ref::Addr kDisplayVc = {0x4f1c70, 0}, kDisplayLc = {0x4f2ff0, 0};  // fastcall display?CWinLoss(cond, &won, &lost, remote)
constexpr ref::Addr kPlayerDead = {0x4f1830, 0};     // fastcall playerDead(player)
constexpr ref::Addr kClaimMine = {0x4c63a0, 0};      // thiscall game::claimMine(mine, owner, actionType)
constexpr ref::Addr kClaimGenerator = {0x4c6470, 0};  // thiscall game::claimGenerator(dwelling, owner)
constexpr ref::Addr kClaimGarrison = {0x4c6620, 0};  // thiscall game::claimGarrison(garrison, owner)
constexpr ref::Addr kClaimShipyard = {0x4c66f0, 0};  // thiscall game::claimShipyard(type_point, owner)
constexpr ref::Addr kObscureCell = {0x4d7840, 0};  // thiscall type_obscuring_object::obscureCell(type, id)
constexpr ref::Addr kRestoreCell = {0x4d7950, 0};  // thiscall type_obscuring_object::restoreCell()
constexpr ref::Addr kDeallocate = {0x4da130, 0};
constexpr ref::Addr kMobilize = {0x417540, 0}, kHideRoute = {0x419260, 0}, kHeroLocators = {0x4032e0, 0};
// VictoryConditionStruct (thiscall on game+0x1f89c).
constexpr ref::Addr kAppliesToPlayer = {0x5f1940, 0}, kArtifactWin = {0x5f19b0, 0}, kTotalCreatures = {0x5f1eb0, 0},
                    kTotalResources = {0x5f2020, 0}, kUpgradedTown = {0x5f20e0, 0}, kGrailWin = {0x5f2290, 0},
                    kHeroDefeatWin = {0x5f24a0, 0}, kIsGrailTarget = {0x5f2500, 0}, kIsCaptureTarget = {0x5f2600, 0},
                    kTownCaptureWin = {0x5f2640, 0}, kMonsterWin = {0x5f2730, 0}, kGeneratorWin = {0x5f29a0, 0},
                    kMineWin = {0x5f2ac0, 0}, kSurvival = {0x5f2bb0, 0}, kTransportWin = {0x5f2c00, 0};
// LossConditionStruct (thiscall on game+0x1f8e8).
constexpr ref::Addr kHeroLoss = {0x5f2de0, 0}, kHeroKilled = {0x5f31b0, 0}, kTownLoss = {0x5f31e0, 0},
                    kTimeLimit = {0x5f32c0, 0};
// Globals.
constexpr ref::Addr kGameOver = {0x697308, 0}, kDefeatedAll = {0x699560, 0}, kNormalVictory = {0x69956c, 0},
                    kInCheck = {0x6995dc, 0}, kGoSolo = {0x691259, 0}, kSoloPos = {0x69125c, 0},
                    kMpProtocol = {0x698a40, 0}, kLocalGamePos = {0x6995a4, 0}, kColours = {0x6a7e60, 0},
                    kGeneralText = {0x6a5dc4, 0}, kRetreated = {0x6985f3, 0}, kSurrendered = {0x697794, 0},
                    kGetPlayerName = {0x4ce820, 0};
constexpr uint32_t kVictory = 0x1f89c, kLoss = 0x1f8e8, kIsDead = 0x1f636, kMines = 0x4e38c, kDwellings = 0x4e39c,
                   kGarrisons = 0x4e3ac, kCampaignIndex = 0x1f45c, kCampaignMap = 0x1f45a;
// The network (GOG addresses, trapped): g_remoteOn, transmitRemoteData (fastcall: the message, toWho; two flags on
// the stack), handleRemoteDeadPlayerExit (fastcall: the seat, showMsg), sendMapChange (fastcall: the change).
constexpr ref::Addr kRemoteOn = {0x69959c, 0};
constexpr uint32_t kGogTransmit = 0x5545f0, kGogRemoteDeadExit = 0x4f4c00, kGogSendMapChange = 0x482390;
}  // namespace v

// A network message as both sides log it (its header's size word gives its length).
std::string NetLine(const char* what, const uint8_t* m, int32_t arg) {
    uint32_t size;
    std::memcpy(&size, m + 12, 4);
    std::string out = std::string(what) + " " + std::to_string(arg) + ":";
    char b[4];
    for (uint32_t i = 0; i < size && i < 0x80; ++i) std::snprintf(b, sizeof b, "%02x", m[i]), out += b;
    return out;
}
std::vector<std::string> g_imageNet;
// The image's map changes are stack objects: the bytes no field covers are the stack's (a mine's or town's id is a
// signed char at +0x14 with three padding bytes; a type_point's bits past x, y and z). Those bits cleared.
std::vector<uint8_t> CleanChange(const uint8_t* m) {
    uint32_t size;
    std::memcpy(&size, m + 12, 4);
    std::vector<uint8_t> v(m, m + (size < 0x80 ? size : 0x80));
    int32_t type;
    std::memcpy(&type, m + 8, 4);
    auto point = [&](size_t at) {
        if (at + 4 > v.size()) return;
        v[at + 1] &= 0x03;
        v[at + 3] &= 0x3f;
    };
    if ((type == 0x41c || type == 0x41d) && v.size() >= 0x18) v[0x15] = v[0x16] = v[0x17] = 0;
    if (type == 0x420) point(0x14);
    if (type == 0x423) point(0x18);
    if (type == 0x424) point(0x18);  // CMCRecruitHero (hero::placeInMap; TH-T1)
    return v;
}

std::vector<EndGameDialog> g_imageDialogs;
void __fastcall RecordDialog(const char* text, int type, int a3, int a4, int a5, int a6, int a7, int a8, int a9,
                             int a10, int a11, int a12) {
    EndGameDialog d;
    d.text = text ? text : "";
    d.args = {type, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12};
    g_imageDialogs.push_back(d);
}
void __fastcall Nop3(void*, void*, int, int, int) {}

// The image's normalDialog entry jumps to RecordDialog while the object lives.
class EntryPatch {
public:
    EntryPatch(ref::Addr func, const void* thunk) : at_(At<uint8_t>(func)) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~EntryPatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    EntryPatch(const EntryPatch&) = delete;
    EntryPatch& operator=(const EntryPatch&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* ImageTown(uint8_t* g, int32_t i) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + size_t(i) * h3::game::kTownStateSize;
}
uint8_t* ImageVecAt(uint8_t* g, uint32_t begin, size_t i, size_t size) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + begin)) + i * size;
}

// The packed type_point argument.
uint32_t Point(int32_t x, int32_t y, int32_t z) {
    return (uint32_t(x) & 0x3ff) | (uint32_t(y) & 0x3ff) << 16 | (uint32_t(z) & 0xf) << 26;
}

// The player fields these functions change, ours into the image.
void WritePlayerFields(uint8_t* g, const NewMapGame& game, const h3::game::EndGameState& st) {
    for (int p = 0; p < kPlayerCount; ++p) {
        uint8_t* e = nmtest::PlayerAt(g, p);
        const PlayerState& b = game.players[size_t(p)];
        e[1] = uint8_t(b.heroCount);
        for (int k = 0; k < 8; ++k) nmtest::Put32(e + 8 + 4 * k, uint32_t(b.heroes[size_t(k)]));
        nmtest::Put32(e + 0x28, uint32_t(b.tavernHeroes[0]));
        nmtest::Put32(e + 0x2c, uint32_t(b.tavernHeroes[1]));
        e[0x3d] = uint8_t(st.deathCountDown[size_t(p)]);
        e[0x3e] = uint8_t(game.playerTowns[size_t(p)].count);
        for (int k = 0; k < kPlayerTownCapacity; ++k) e[0x40 + k] = uint8_t(game.playerTowns[size_t(p)].towns[size_t(k)]);
        for (int k = 0; k < 7; ++k) nmtest::Put32(e + 0x9c + 4 * k, uint32_t(b.resources[size_t(k)]));
        std::memcpy(e + 0xcc, b.name.data(), b.name.size());
        e[0xe1] = st.isLocal[size_t(p)];
        e[0xe2] = b.human;
    }
}

struct Counts {
    std::map<std::string, int> ops, met, refused;
    int dialogs = 0, deaths = 0, countdowns = 0, gameOvers = 0, normalVictories = 0, defeats = 0, heroOnShipyard = 0, oddResources = 0;
    int oddTavern = 0, oddTavernRefused = 0;  // MC-Q8-5
    int handovers = 0, hackedHeroCounts = 0, hackedHeroCountsRefused = 0;  // GF-VIC-07
};

}  // namespace

TEST(Diff_VictoryConditions) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    {
        const std::string d = s.CheckTables();
        if (!d.empty()) test::Fail(__FILE__, __LINE__, d);
    }
    nmtest::Session session(s);
    std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
    for (const ref::Addr t : {v::kMobilize, v::kHideRoute, v::kHeroLocators})
        patches.push_back(std::make_unique<nmtest::CallPatch>(v::kDeallocate, t, 0, 0x4d3,
                                                              reinterpret_cast<const void*>(&Nop3)));
    bool patched = session.Ok();
    for (const auto& p : patches) patched = patched && p->Ok();
    if (!patched) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    EntryPatch dialogPatch(v::kNormalDialog, reinterpret_cast<const void*>(&RecordDialog));
    nmtest::Saved<int32_t> gameOver(v::kGameOver), defeatedAll(v::kDefeatedAll), soloPos(v::kSoloPos),
        mp(v::kMpProtocol), localPos(v::kLocalGamePos);
    nmtest::Saved<uint8_t> normalVictory(v::kNormalVictory), inCheck(v::kInCheck), goSolo(v::kGoSolo),
        retreated(v::kRetreated), surrendered(v::kSurrendered);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    // GF-VIC-05: the players' records past the model's fields are the image's (the stand writes ours into them).
    h3::map::ScopedPlayerRecordSource recordSource([g](int p, h3::map::PlayerRecordBytes& rec) {
        std::memcpy(rec.data(), nmtest::PlayerAt(g, p), rec.size());
        return true;
    });
    // The network's arms: g_remoteOn in a quarter of the operations (GOG only: its callees are trapped and logged).
    const bool gog = ref::CurrentBuild() == ref::Build::Gog;
    nmtest::Saved<int32_t> remoteOn(v::kRemoteOn);
    calltrap::Traps netTraps;
    if (gog) {
        netTraps.Add(v::kGogTransmit, 2, calltrap::Conv::Callee, [](const calltrap::Call& k) {
            const std::vector<uint8_t> m = CleanChange(reinterpret_cast<const uint8_t*>(uintptr_t(k.ecx)));
            g_imageNet.push_back(NetLine("transmit", m.data(), int32_t(k.edx)) +
                                 " c" + std::to_string(k.A(0) & 0xff) + " g" + std::to_string(k.A(1) & 0xff));
            return 1u;
        });
        netTraps.Add(v::kGogRemoteDeadExit, 0, calltrap::Conv::Callee, [](const calltrap::Call& k) {
            g_imageNet.push_back("deadPlayerExit " + std::to_string(int32_t(k.ecx)) + " " + std::to_string(k.edx & 0xff));
            return 0u;
        });
    }
    int remoteOps = 0, netCalls = 0, defeatHeroRemote = 0, plainChecks = 0;

    // The texts: genrltxt as the image holds it, the colour names, the getPlayerName's empty name, the literals.
    h3::game::VictoryContext base;
    base.general = &s.general;
    for (int k = 0; k < 8; ++k) base.playerColors[size_t(k)] = *At<const char*>(uint32_t(v::kColours) + 4 * k);
    for (int k = 0; k < 7; ++k) base.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
    {
        const uint8_t* f = At<uint8_t>(v::kGetPlayerName);
        CHECK(cov::Byte(uint32_t(uintptr_t(f)) + 0x5e) == 0x68);  // push offset ""
        base.emptyPlayerName = reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(f + 0x5f)));
        const uint8_t* textList = h3mtest::Ptr(h3mtest::Ptr(At<uint8_t>(v::kGeneralText)) + 0x20);
        for (const size_t k : {6u, 96u, 252u, 469u, 660u, 671u})
            CHECK(k < s.general.size() &&
                  s.general[k] == reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(textList + 4 * k))));
    }

    NewMapGame game;
    int bad = 0, maps0 = 0, soloOther = 0;
    Counts n;
    std::map<std::string, int> skipped;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 4099 + 11));
        uint8_t* hdr = g + h3mtest::a::kMapInfo;
        auto setHeader = [&](size_t off, const void* val, size_t len) {
            std::memcpy(game.map.header.raw.data() + off, val, len);
            std::memcpy(hdr + off, val, len);
        };
        auto set8 = [&](size_t off, int32_t val) {
            const uint8_t b = uint8_t(val);
            setHeader(off, &b, 1);
        };
        auto set32 = [&](size_t off, int32_t val) { setHeader(off, &val, 4); };
        // The monsters' entrance cells.
        std::vector<std::array<int32_t, 3>> monsters;
        {
            const MapBody& body = game.map.map.body;
            for (int z = 0; z <= body.underground; ++z)
                for (int y = 0; y < game.map.scenario.mapHeight; ++y)
                    for (int x = 0; x < game.map.scenario.mapWidth; ++x) {
                        const MapCell& c = body.cells[size_t((z * body.size + y) * body.size + x)];
                        if ((c.flags & 0x1000) && c.objectType == 54) monsters.push_back({x, y, z});
                    }
        }
        h3::game::EndGameState st;
        st.deathCountDown.fill(-1);
        for (int p = 0; p < 8; ++p) st.deathCountDown[size_t(p)] = int8_t(nmtest::PlayerAt(g, p)[0x3d]);
        for (int p = 0; p < 8; ++p) st.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
        std::string where;
        const int ops = test::Full() ? 120 : 40;
        for (int op = 0; op < ops && where.empty(); ++op) {
            // The session.
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.localPlayer = int32_t(r() % 8);
            {  // mostly a living player
                std::vector<int32_t> living;
                for (int p = 0; p < 8; ++p)
                    if (!game.isDead[size_t(p)]) living.push_back(p);
                if (!living.empty() && r() % 8 != 0) oc.localPlayer = living[r() % living.size()];
            }
            oc.activePlayer = r() % 12 != 0;
            oc.combatRetreated = r() % 4 == 0;
            oc.combatSurrendered = r() % 6 == 0;
            h3::game::VictoryContext c = base;
            c.own = &oc;
            c.state = &st;
            std::vector<EndGameDialog> dialogs;
            c.dialogs = &dialogs;
            c.mpProtocol = r() % 2 ? 3 : 0;
            c.localGamePos = int32_t(r() % 8);
            c.adventureControl = r() % 16 != 0;
            c.remoteOn = gog && r() % 4 == 0;
            remoteOps += c.remoteOn;
            std::vector<std::string> myNet;
            g_imageNet.clear();
            c.net.transmit = [&myNet](const std::vector<uint8_t>& m, int32_t toWho) {
                myNet.push_back(NetLine("transmit", m.data(), toWho) + " c0 g1");
            };
            c.net.remoteDeadPlayerExit = [&myNet](int32_t p, uint8_t show) {
                myNet.push_back("deadPlayerExit " + std::to_string(p) + " " + std::to_string(show));
                return std::optional<h3::game::VictoryContext::Net::AfterExit>();
            };
            // sendMapChange: sent only with adventure control and g_remoteOn (the image's own runs).
            oc.sendMapChange = [&myNet, &c](const std::vector<uint8_t>& m) {
                // (the padding after a mine's or town's signed-char id cleared on both sides: ours writes the id
                // sign-extended, the image's stack object leaves the stack's bytes)
                if (c.adventureControl && c.remoteOn) myNet.push_back(NetLine("transmit", CleanChange(m.data()).data(), 0x7f) + " c0 g1");
            };
            *At<int32_t>(v::kRemoteOn) = c.remoteOn ? 1 : 0;
            st.gameOver = r() % 16 == 0;
            st.defeatedAllPlayers = int32_t(r() % 2);
            st.normalVictory = 0;
            st.inCheckEndGame = r() % 24 == 0;
            st.goSolo = r() % 6 == 0;
            st.soloPos = r() % 2 ? oc.localPlayer : int32_t(r() % 8);
            for (int p = 0; p < 8; ++p)
                if (r() % 4 == 0) st.isLocal[size_t(p)] = uint8_t(r() % 2);
            for (int p = 0; p < 8; ++p)
                if (r() % 6 == 0) game.players[size_t(p)].human = uint8_t(r() % 2);
            game.newMapFlag = r() % 20 == 0;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = oc.localPlayer;
            *At<uint32_t>(nmtest::nm::kActivePlayer) =
                oc.activePlayer ? uint32_t(uintptr_t(nmtest::PlayerAt(g, oc.localPlayer))) : 0;
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            *At<int32_t>(nmtest::nm::kNewMapFlag) = game.newMapFlag;
            *At<int32_t>(nmtest::nm::kNetwork1) = c.adventureControl;
            *At<int32_t>(nmtest::nm::kNetwork2) = c.remoteOn ? 1 : 0;  // g_remoteOn
            *At<uint8_t>(v::kRetreated) = uint8_t(oc.combatRetreated);
            *At<uint8_t>(v::kSurrendered) = uint8_t(oc.combatSurrendered);
            *At<int32_t>(v::kMpProtocol) = c.mpProtocol;
            *At<int32_t>(v::kLocalGamePos) = c.localGamePos;
            auto writeSession = [&] {
                WritePlayerFields(g, game, st);
                *At<int32_t>(v::kGameOver) = st.gameOver;
                *At<int32_t>(v::kDefeatedAll) = st.defeatedAllPlayers;
                *At<uint8_t>(v::kNormalVictory) = st.normalVictory;
                *At<uint8_t>(v::kInCheck) = st.inCheckEndGame;
                *At<uint8_t>(v::kGoSolo) = st.goSolo;
                *At<int32_t>(v::kSoloPos) = st.soloPos;
            };
            writeSession();
            // The campaign fields (artifact win, texts, hero loss), restored after the operation.
            const bool campaignBefore = game.campaign;
            const int32_t campBefore = game.bigCampaignIndex;
            const int8_t campMapBefore = game.campaignMapIndex;
            if (r() % 10 == 0) {
                static constexpr int32_t kCamps[][2] = {{7, 1}, {18, 8}, {18, 9}, {3, 2}, {14, 2}, {15, 2}, {10, 1}};
                const auto& cm = kCamps[r() % 7];
                game.bigCampaignIndex = cm[0];
                game.campaignMapIndex = int8_t(cm[1]);
                game.campaign = r() % 2 == 0;
            } else if (r() % 4 == 0) {  // every campaign and scenario checkForDefeatedHeroLoss names, and past them
                game.bigCampaignIndex = int32_t(r() % 22) - 1;
                game.campaignMapIndex = int8_t(int32_t(r() % 14) - 1);
                game.campaign = r() % 4 != 0;
            }
            auto writeCampaign = [&] {
                nmtest::Put32(g + v::kCampaignIndex, uint32_t(game.bigCampaignIndex));
                g[v::kCampaignMap] = uint8_t(game.campaignMapIndex);
                *At<uint8_t>(nmtest::nm::kCampaignFlag) = uint8_t(game.campaign);
            };
            writeCampaign();

            const int32_t local = oc.localPlayer;
            const PlayerState& cur = game.players[size_t(local)];
            std::vector<int32_t> curHeroes;
            for (int i = 0; i < cur.heroCount && i < 8; ++i)
                if (cur.heroes[size_t(i)] >= 0 && cur.heroes[size_t(i)] < h3::game::kHeroCount)
                    curHeroes.push_back(cur.heroes[size_t(i)]);
            auto randomTown = [&]() -> int32_t { return game.towns.empty() ? -1 : int32_t(r() % game.towns.size()); };
            auto heroWrite = [&](int32_t id) { nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]); };
            auto townWrite = [&](int32_t id) { nmtest::WriteTown(g, size_t(id), game.towns[size_t(id)]); };
            // A random condition with its "met" flags cleared.
            auto victory = [&](int type) {
                set8(0x30, type);
                set8(0x31, int32_t(r() % 2));
                set8(0x32, int32_t(r() % 2));
                set8(0x78, 0);
                set8(0x79, -1);
            };
            auto loss = [&](int type) {
                set8(0x7c, type);
                set8(0x9e, 0);
                set8(0x9f, -1);
            };
            auto townPos = [&](size_t off, int32_t t, bool exact = false) {
                if (t < 0 || (!exact && r() % 10 == 0)) {
                    const int32_t any = r() % 2 ? -1 : int32_t(r() % 40);
                    set32(off, any);
                    set32(off + 4, any);
                    set32(off + 8, any);
                    return;
                }
                set32(off, game.towns[size_t(t)].x);
                set32(off + 4, game.towns[size_t(t)].y);
                set32(off + 8, game.towns[size_t(t)].z);
            };
            // A hero of the current player gets the artifact (or the parts of a combination) into its backpack.
            auto giveArtifact = [&](int32_t hero, int32_t artifact) {
                HeroState& h = game.heroes[size_t(hero)];
                const int32_t combo = (*s.tables.artifacts)[size_t(artifact)].comboIndex;
                std::vector<int32_t> list;
                if (combo >= 0 && r() % 2)
                    for (int a = 0; a < h3::game::kArtifactCount; ++a) {
                        if ((s.tables.combinations[combo].parts[a >> 5] >> (a & 31)) & 1)
                            if (r() % 6 != 0) list.push_back(a);
                    }
                else
                    list.push_back(artifact);
                int slot = 0;
                for (const int32_t a : list) {
                    while (slot < h3::game::kBackpackSize && h.backpack[slot].id != -1) ++slot;
                    if (slot == h3::game::kBackpackSize) break;
                    h.backpack[slot] = {a, -1};
                }
                heroWrite(hero);
            };

            const bool allLocal = r() % 2 == 0;  // the dwellings or mines all given to the local team
            const int kind = int(r() % 9);
            if (kind == 4 || kind == 5) {  // nextPlayer and doNewTurn run with a current player
                oc.activePlayer = true;
                *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, oc.localPlayer)));
            }
            std::string opName;
            int ours = 0, theirs = 0;
            bool met = false, wasOver = false;
            const std::array<uint8_t, 8> deadBefore = game.isDead;
            bool ran = true;
            uint8_t* vc = g + v::kVictory;
            uint8_t* lc = g + v::kLoss;
            g_imageDialogs.clear();
            // The image's check, only when ours reproduces it (a fault inside the image's C++ frames is not caught).
            auto callB = [&](ref::Addr f, void* self, auto... a) {
                uint8_t res = 0;
                if (ours == kNotReproduced) return int(res);
                ran = Guarded([&] { res = ref::CallThis<uint8_t>(f, self, a...); });
                return int(res);
            };
            switch (kind) {
            case 0:
            case 1: {  // a victory check
                const int type = int(r() % 13);
                victory(type);
                static const char* kNames[] = {"artifact", "creatures", "resources", "upgrade town", "grail",
                                               "defeat hero", "capture town", "defeat monster", "flag dwellings",
                                               "flag mines", "transport artifact", "all monsters", "survive"};
                opName = std::string("victory ") + kNames[type];
                if (r() % 12 == 0) set8(0x30, int32_t(r() % 14) - 1);  // another type than the check's
                switch (type) {
                case 0: {
                    int32_t a = int32_t(r() % h3::game::kArtifactCount);
                    if (r() % 3 == 0) a = 129 + int32_t(r() % 12);  // the combinations
                    set32(0x34, a);
                    if (!curHeroes.empty() && r() % 4) giveArtifact(curHeroes[r() % curHeroes.size()], a);
                    ours = h3::game::CheckForArtifactWin(game, c);
                    theirs = callB(v::kArtifactWin, vc);
                    break;
                }
                case 1: {
                    int32_t creature = int32_t(r() % 145), total = 0;
                    if (!curHeroes.empty() && r() % 4 != 0) {
                        const HeroState& h = game.heroes[curHeroes[r() % curHeroes.size()]];
                        if (h.armyTypes[0] >= 0) creature = h.armyTypes[0];
                    }
                    for (const int32_t id : curHeroes)
                        for (int k = 0; k < 7; ++k)
                            if (game.heroes[size_t(id)].armyTypes[k] == creature) total += game.heroes[size_t(id)].armyCounts[k];
                    set32(0x38, creature);
                    // GF-VIC-06: one check in three at the trigger exactly: N - 1, N, N + 1 by turns.
                    set32(0x3c, op % 3 == 0 ? total - 1 + (op / 3) % 3
                                : r() % 3 ? int32_t(r() % (total + 2)) : int32_t(r() % 1000));
                    ours = h3::game::CheckForTotalCreatures(game, c);
                    theirs = callB(v::kTotalCreatures, vc);
                    break;
                }
                case 2: {
                    int32_t res = int32_t(r() % 7);
                    // GF-VIC-05: one check in four with a resource type outside 0..6 (m_resources[r] read unchecked:
                    // the record's other fields, the next players' records), amounts 0 / 1 / 1000; a type whose dword
                    // ours refuses (the shipyards' vector, outside the eight records) falls back to 0..6.
                    static const int32_t kOddTypes[] = {-40, -5, 7, 8, 9, 10, 11, 12, 20, 30, 50, 51, 60, 100};
                    const bool odd = r() % 4 == 0;
                    if (odd) {
                        const int32_t t = kOddTypes[r() % (sizeof kOddTypes / sizeof kOddTypes[0])];
                        const int32_t who = c.currentPlayer >= 0 ? c.currentPlayer : c.own->localPlayer;
                        if (h3::map::PlayerRecordDword(who, 0x9c + 4 * int64_t(t))) res = t, ++n.oddResources;
                    }
                    set32(0x40, res);
                    if (res >= 0 && res < 7 && op % 3 == 0)  // GF-VIC-06: N - 1, N, N + 1 by turns
                        set32(0x44, cur.resources[size_t(res)] - 1 + (op / 3) % 3);
                    else if (res >= 0 && res < 7)
                        set32(0x44, int32_t(r() % (uint32_t(cur.resources[size_t(res)]) * 2 + 2)));
                    else
                        set32(0x44, r() % 3 == 0 ? 0 : r() % 2 ? 1 : 1000);
                    ours = h3::game::CheckForTotalResources(game, c);
                    theirs = callB(v::kTotalResources, vc);
                    break;
                }
                case 3: {
                    const int32_t t = randomTown();
                    if (t < 0) continue;
                    townPos(0x48, t, true);
                    set8(0x54, int32_t(r() % 4));
                    set8(0x55, int32_t(r() % 4));
                    TownState& tw = game.towns[size_t(t)];
                    for (const int b : {7, 8, 9, 11, 12, 13})
                        if (r() % 2) tw.builtIncluded |= h3::game::BuildingBit(b);
                    townWrite(t);
                    ours = h3::game::CheckForUpgradedTown(game, c);
                    if (ours != kNotReproduced) theirs = callB(v::kUpgradedTown, vc);
                    break;
                }
                case 4: {
                    int32_t t = randomTown();
                    {  // mostly a town of the local team
                        std::vector<int32_t> team;
                        for (size_t i = 0; i < game.towns.size(); ++i)
                            if (h3::game::OnSameTeam(game, game.towns[i].owner, local)) team.push_back(int32_t(i));
                        if (!team.empty() && r() % 4 != 0) t = team[r() % team.size()];
                    }
                    if (t < 0) continue;
                    townPos(0x48, t);
                    if (r() % 2) {
                        game.towns[size_t(t)].builtIncluded |= h3::game::BuildingBit(26);
                        townWrite(t);
                    }
                    ours = h3::game::CheckForGrailBuildingWin(game, c);
                    theirs = callB(v::kGrailWin, vc);
                    const bool target = h3::game::IsGrailTarget(game, game.towns[size_t(t)]);
                    if (ours == theirs && int(target) != callB(v::kIsGrailTarget, vc, static_cast<void*>(ImageTown(g, t))))
                        where = name + ": op " + std::to_string(op) + " isGrailTarget";
                    break;
                }
                case 5: {
                    const int32_t loser = r() % 10 == 0 ? -1 : int32_t(r() % h3::game::kHeroCount);
                    set32(0x64, r() % 4 && loser >= 0 ? game.heroes[size_t(loser)].id : int32_t(r() % h3::game::kHeroCount));
                    const int32_t winner = int32_t(r() % 9) - 1;
                    ours = h3::game::CheckForHeroDefeatWin(game, winner, loser, c);
                    theirs = callB(v::kHeroDefeatWin, vc, winner,
                                   loser < 0 ? static_cast<void*>(nullptr) : static_cast<void*>(nmtest::HeroAt(g, loser)));
                    break;
                }
                case 6: {
                    const int32_t t = randomTown();
                    if (t < 0) continue;
                    townPos(0x48, t);
                    ours = h3::game::CheckForTownCaptureWin(game, c);
                    theirs = callB(v::kTownCaptureWin, vc);
                    const bool target = h3::game::IsTownCaptureTarget(game, game.towns[size_t(t)]);
                    if (ours == theirs &&
                        int(target) != callB(v::kIsCaptureTarget, vc, static_cast<void*>(ImageTown(g, t))))
                        where = name + ": op " + std::to_string(op) + " isTownCaptureTarget";
                    break;
                }
                case 7:
                case 11: {
                    std::array<int32_t, 3> at = {int32_t(r() % 36), int32_t(r() % 36), 0};
                    if (!monsters.empty() && r() % 4 != 0) at = monsters[r() % monsters.size()];
                    set32(0x68, at[0]);
                    set32(0x6c, at[1]);
                    set32(0x70, at[2]);
                    if (r() % 4 == 0) at = {int32_t(r() % 36), int32_t(r() % 36), 0};
                    if (type == 11 && monsters.size() > 1 && r() % 3 == 0) {
                        // All the other monsters' entrances cleared on both sides.
                        MapBody& body = game.map.map.body;
                        uint8_t* cells = const_cast<uint8_t*>(h3mtest::Ptr(ls.fm + 0xd0));
                        for (const auto& m : monsters) {
                            if (m == at) continue;
                            const size_t index = size_t((m[2] * body.size + m[1]) * body.size + m[0]);
                            body.cells[index].flags &= uint16_t(~0x1000);
                            uint16_t f;
                            std::memcpy(&f, cells + index * 0x26 + 0x0c, 2);
                            f &= uint16_t(~0x1000);
                            std::memcpy(cells + index * 0x26 + 0x0c, &f, 2);
                        }
                        monsters.clear();
                        monsters.push_back(at);
                    }
                    const int32_t hero = curHeroes.empty() ? int32_t(r() % h3::game::kHeroCount) : curHeroes[0];
                    ours = h3::game::CheckForDefeatedMonsterWin(game, hero, at[0], at[1], at[2], c);
                    theirs = callB(v::kMonsterWin, vc, static_cast<void*>(nmtest::HeroAt(g, hero)), Point(at[0], at[1], at[2]));
                    break;
                }
                case 8: {
                    for (size_t i = 0; i < game.map.map.objects.dwellings.size(); ++i) {
                        Dwelling& d = game.map.map.objects.dwellings[i];
                        if (r() % 3 != 0) d.owner = uint8_t(r() % 8 == 0 ? 0xff : r() % 2 ? local : r() % 8);
                        if (allLocal) d.owner = uint8_t(local);
                        ImageVecAt(g, v::kDwellings, i, 0x5c)[0x57] = d.owner;
                    }
                    ours = h3::game::CheckForFlaggedGeneratorWin(game, c);
                    theirs = callB(v::kGeneratorWin, vc);
                    break;
                }
                case 9: {
                    for (size_t i = 0; i < game.map.map.objects.mines.size(); ++i) {
                        Mine& m = game.map.map.objects.mines[i];
                        if (r() % 3 != 0) m.owner = uint8_t(r() % 8 == 0 ? 0xff : r() % 2 ? local : r() % 8);
                        if (allLocal) m.owner = uint8_t(local);
                        ImageVecAt(g, v::kMines, i, 0x40)[0] = m.owner;
                    }
                    ours = h3::game::CheckForFlaggedMineWin(game, c);
                    theirs = callB(v::kMineWin, vc);
                    break;
                }
                case 10: {
                    const int32_t t = randomTown();
                    if (t < 0) continue;
                    townPos(0x48, t);
                    int32_t a = r() % 3 == 0 ? 129 + int32_t(r() % 12) : int32_t(r() % h3::game::kArtifactCount);
                    set32(0x34, a);
                    const int32_t hero = curHeroes.empty() ? int32_t(r() % h3::game::kHeroCount)
                                                           : curHeroes[r() % curHeroes.size()];
                    if (r() % 4) giveArtifact(hero, a);
                    const TownState& tw = game.towns[size_t(t)];
                    const uint32_t p = r() % 4 ? Point(tw.x, tw.y, tw.z) : Point(int32_t(r() % 36), int32_t(r() % 36), 0);
                    ours = h3::game::CheckForArtifactTransportWin(game, hero, int32_t(p & 0x3ff), int32_t(p >> 16 & 0x3ff),
                                                                  int32_t(p >> 26 & 0xf), c);
                    theirs = callB(v::kTransportWin, vc, static_cast<void*>(nmtest::HeroAt(g, hero)), p);
                    break;
                }
                case 12: {
                    game.date.day = uint16_t(1 + r() % 7);
                    game.date.week = uint16_t(1 + r() % 4);
                    game.date.month = uint16_t(1 + r() % 12);
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    const int32_t day = (game.date.month * 4 + game.date.week - 5) * 7 + game.date.day;
                    set32(0x74, day + int32_t(r() % 5) - 2);
                    ours = h3::game::CheckForTimeSurvival(game);
                    theirs = callB(v::kSurvival, vc);
                    break;
                }
                default:
                    break;
                }
                if (r() % 4 == 0) {  // appliesToPlayer as well
                    const int32_t p = int32_t(r() % 10) - 1;
                    if (int(h3::game::AppliesToPlayer(game, p)) != (ref::CallThis<int>(v::kAppliesToPlayer, vc, p) & 1) &&
                        where.empty())
                        where = name + ": op " + std::to_string(op) + " appliesToPlayer";
                }
                break;
            }
            case 2: {  // a loss check
                const int type = int(r() % 3);
                loss(type);
                if (type == 0) {
                    opName = "loss town";
                    const int32_t t = randomTown();
                    if (t < 0) continue;
                    townPos(0x80, r() % 6 ? t : -1);
                    const int32_t oldOwner = int32_t(r() % 9) - 1;
                    ours = h3::game::CheckForDefeatedTownLoss(game, oldOwner, game.towns[size_t(t)]);
                    theirs = callB(v::kTownLoss, lc, oldOwner, static_cast<void*>(ImageTown(g, t)));
                } else if (type == 1) {
                    opName = "loss hero";
                    // In a campaign, half the time one of the heroes (and artifacts) the campaigns' own losses name.
                    static constexpr int32_t kCampaignHeroes[] = {4,    0x92, 0x94, 0x98, 0x95, 0x68, 0x61, 0x6e, 0x91,
                                                                  0x93, 0x2d, 0x16, 0x4a, 0x4c, 0x60, 0x1b, 0x66};
                    static constexpr int32_t kCampaignArtifacts[] = {0x4f, 0x52, 0x50, 0x51, 0x7e, 0x0b, 0x81, 0x37,
                                                                     0x38, 36,   33,   35,   31,   32,   34};
                    // Half the time one of the (campaign, scenario, hero, artifact) cases the campaigns' own hero losses
                    // name (checkForDefeatedHeroLoss), its scenario sometimes one off.
                    struct LossCase {
                        int32_t campaign, map, hero, artifact;
                    };
                    static constexpr LossCase kLossCases[] = {
                        {3, 2, 4, -1},     {3, 2, 0x92, -1},  {7, 6, 0x94, -1},  {7, 7, 0x98, -1},  {7, 6, 0x92, -1},
                        {10, 0, 0x95, -1}, {10, 1, 0x68, -1}, {10, 2, 0x61, -1}, {10, 1, 0x6e, -1}, {12, 3, 0x91, -1},
                        {9, 1, 0x93, -1},  {14, 0, 0x2d, -1}, {14, 2, 0, 0x4f},  {14, 2, 0, 0x52},  {14, 2, 0, 0x50},
                        {14, 2, 0, 0x51},  {14, 2, 0, 0x7e},  {14, 2, 0, 0x0b},  {14, 3, 0, 0x81},  {14, 4, 0, 33},
                        {15, 1, 0x16, -1}, {15, 2, 0x16, -1}, {15, 2, 0, 0x37},  {15, 3, 0x16, -1}, {15, 3, 0, 0x38},
                        {17, 2, 0x4a, -1}, {17, 3, 0x4c, -1}, {18, 4, 0x60, -1}, {18, 5, 0x94, -1}, {18, 8, 0x1b, -1},
                        {18, 8, 0x94, -1}, {18, 9, 0x60, -1}, {18, 9, 0x66, -1}, {18, 10, 0x1b, -1}, {18, 11, 0x66, -1},
                        {19, 0, 0x4a, -1}, {19, 2, 0x4a, -1},
                        // cov20: hero 0x60 in scenarios 10 / 11 (GOG 0x5f2d7a, the last hero of that check).
                        {18, 10, 0x60, -1}, {18, 11, 0x60, -1}};
                    const LossCase* lc0 = nullptr;
                    // Round 9: the first hero-loss operations walk the cases in order, each exactly (its campaign and
                    // scenario, its hero; an artifact case's artifact on a hero), then the random draws.
                    static size_t sweep = 0;
                    const bool exact = sweep < std::size(kLossCases);
                    if (exact) {
                        lc0 = &kLossCases[sweep++];
                        game.bigCampaignIndex = lc0->campaign;
                        game.campaignMapIndex = int8_t(lc0->map);
                        game.campaign = true;
                        writeCampaign();
                    } else if (r() % 2 == 0) {
                        lc0 = &kLossCases[r() % std::size(kLossCases)];
                        game.bigCampaignIndex = lc0->campaign;
                        game.campaignMapIndex = int8_t(lc0->map + (r() % 4 == 0 ? int32_t(r() % 3) - 1 : 0));
                        game.campaign = r() % 8 != 0;
                        writeCampaign();
                    }
                    const bool named = game.campaign && (lc0 || r() % 2 == 0);
                    const int32_t hero = lc0 && lc0->artifact < 0 && (exact || r() % 4) ? lc0->hero
                                         : named                            ? kCampaignHeroes[r() % std::size(kCampaignHeroes)]
                                                                            : int32_t(r() % h3::game::kHeroCount);
                    if (lc0 && lc0->artifact >= 0) {  // the case's artifact on the hero (body or backpack)
                        HeroState& h = game.heroes[size_t(hero)];
                        if (r() % 2) h.backpack[0] = {lc0->artifact, -1};
                        else h.bodyArtifacts[r() % 19] = {lc0->artifact, -1};
                        heroWrite(hero);
                    }
                    set32(0x98, r() % 2 ? game.heroes[size_t(hero)].id : int32_t(r() % h3::game::kHeroCount));
                    if (r() % 3 == 0 || (named && r() % 2 == 0)) {
                        HeroState& h = game.heroes[size_t(hero)];
                        const int32_t art = named ? kCampaignArtifacts[r() % std::size(kCampaignArtifacts)]
                                                  : int32_t(r() % 2 ? 0x81 : r() % h3::game::kArtifactCount);
                        if (r() % 2) h.backpack[0] = {art, -1};
                        else h.bodyArtifacts[r() % 19] = {art, -1};
                        if (named && r() % 3 == 0) h.picture = uint8_t(r() % 2 ? 0x92 : r() % h3::game::kHeroCount);
                        heroWrite(hero);
                    }
                    if (exact || r() % 2) {
                        ours = h3::game::CheckForDefeatedHeroLoss(game, game.heroes[size_t(hero)], s.tables);
                        theirs = callB(v::kHeroLoss, lc, static_cast<void*>(nmtest::HeroAt(g, hero)));
                    } else {
                        opName = "loss heroKilled";
                        ours = h3::game::HeroKilled(game, game.heroes[size_t(hero)], s.tables);
                        theirs = callB(v::kHeroKilled, lc, static_cast<void*>(nmtest::HeroAt(g, hero)));
                    }
                } else {
                    opName = "loss time";
                    game.date.day = uint16_t(1 + r() % 7);
                    game.date.week = uint16_t(1 + r() % 4);
                    game.date.month = uint16_t(1 + r() % 12);
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    const int32_t day = (game.date.month * 4 + game.date.week - 5) * 7 + game.date.day;
                    const uint16_t limit = uint16_t(day + int32_t(r() % 5) - 2);
                    setHeader(0x9c, &limit, 2);
                    ours = h3::game::CheckForTimeLimitExpired(game, c);
                    theirs = int(ref::CallThis<uint8_t>(v::kTimeLimit, lc));
                }
                break;
            }
            case 3:
            case 4:
            case 5: {  // checkEndGame or a sweep
                opName = kind == 3 ? "checkEndGame" : kind == 4 ? "end of turn" : "new turn";
                // Players without heroes or towns; countdowns.
                for (int p = 0; p < 8; ++p) {
                    if (r() % 5 == 0) {
                        game.playerTowns[size_t(p)].count = 0;
                        game.players[size_t(p)].townCount = 0;
                        if (r() % 2) game.players[size_t(p)].heroCount = 0;
                    }
                    if (r() % 3 == 0) st.deathCountDown[size_t(p)] = int8_t(int32_t(r() % 9) - 1);
                    if (r() % 10 == 0) game.isDead[size_t(p)] = uint8_t(r() % 2);
                }
                std::memcpy(g + v::kIsDead, game.isDead.data(), 8);
                // A met condition sometimes.
                if (r() % 2) {
                    const int type = int(r() % 14) - 1;
                    victory(type);
                    if (type >= 0 && r() % 2) {
                        set8(0x78, 1);
                        set8(0x79, int32_t(r() % 9) - 1);
                        const int32_t t = randomTown();
                        if (t >= 0) townPos(0x48, t, true);
                        set32(0x34, int32_t(r() % h3::game::kArtifactCount));
                        set32(0x38, int32_t(r() % 151));
                        // UI round 8: one met condition in eight (a hash of the operation: the draws stay) has a
                        // creature type outside the creatures (a hex-edited map): getArmyName's "" in the texts.
                        {
                            static constexpr int32_t kOdd[5] = {-1, 151, 200, 255, 1000};
                            const uint32_t h = (uint32_t(op) * 2246822519u + uint32_t(maps0) * 3266489917u) >> 9;
                            if (h % 4 == 0) set32(0x38, kOdd[(h >> 3) % 5]);
                            // and one in eight a target town with an empty name (no buffer: the VC6 string's ""
                            // arm of c_str in the capture-town texts; a map's custom name of length 0).
                            if (t >= 0 && (h >> 6) % 8 == 0) {
                                uint8_t* it = ImageTown(g, t);
                                std::memset(it + 0xc8, 0, 8);  // m_name's buffer and length
                                game.towns[size_t(t)].name.clear();
                            }
                        }
                        set32(0x3c, int32_t(r() % 3));
                        set32(0x40, int32_t(r() % 7));
                        set32(0x64, int32_t(r() % h3::game::kHeroCount));
                    }
                }
                if (r() % 2) {
                    const int type = int(r() % 4) - 1;
                    loss(type);
                    if (type >= 0 && r() % 2) {
                        set8(0x9e, 1);
                        set8(0x9f, int32_t(r() % 9) - 1);
                        const int32_t t = randomTown();
                        if (t >= 0) townPos(0x80, t, true);
                        // UI round 8: one in six a lost town with an empty name (no buffer: c_str's "" arm in the
                        // loss text), by a hash of the operation (the draws stay).
                        if (t >= 0 && ((uint32_t(op) * 2654435761u + uint32_t(maps0) * 97u) >> 11) % 6 == 0) {
                            std::memset(ImageTown(g, t) + 0xc8, 0, 8);
                            game.towns[size_t(t)].name.clear();
                        }
                        set32(0x98, int32_t(r() % h3::game::kHeroCount));
                    }
                }
                writeSession();
                const int32_t force = r() % 8 == 0 ? int32_t(1 + r() % 2) : 0;
                wasOver = st.gameOver != 0;
                // Two of three checkEndGame operations (a hash of the operation: the case's draws stay as they were) is the
                // network handlers' display instead: displayVCWinLoss / displayLCWinLoss with remoteCheck true (the
                // winner's name, its team's names; no CPlayerWonMsg / CPlayerLostMsg).
                const uint32_t remoteHash = (uint32_t(op) * 2654435761u + uint32_t(maps0) * 40503u) >> 13;
                if (kind == 3 && remoteHash % 3 != 2) {
                    const bool victoryDisplay = (remoteHash >> 2) % 4 != 0;
                    opName = victoryDisplay ? "displayVCWinLoss remote" : "displayLCWinLoss remote";
                    // The condition met (a player-won / player-lost message carries a met one): the type kept or one of
                    // the hash's, the winner (loser) the hash's seat - another team's mostly.
                    if (victoryDisplay) {
                        if (int8_t(g[v::kVictory]) < 0) set8(0x30, int32_t((remoteHash >> 6) % 13));
                        // UI round 8: the creatures' condition (one remote display in four) with the count 1 (the
                        // singular name) or a type outside the creatures (getArmyName's "") in the remote texts, by the
                        // hash.
                        if ((remoteHash >> 20) % 4 == 0) set8(0x30, 1);
                        if (int8_t(g[v::kVictory]) == 1) {
                            if ((remoteHash >> 14) % 2) set32(0x3c, 1);
                            static constexpr int32_t kOdd[4] = {-1, 151, 255, 1000};
                            if ((remoteHash >> 15) % 3 == 0) set32(0x38, kOdd[(remoteHash >> 17) % 4]);
                        }
                        set8(0x78, 1);
                        set8(0x79, int32_t((remoteHash >> 10) % 8));
                    } else {
                        if (int8_t(g[v::kLoss]) < 0) set8(0x7c, int32_t((remoteHash >> 6) % 3));
                        set8(0x9e, 1);
                        set8(0x9f, int32_t((remoteHash >> 10) % 8));
                    }
                    writeSession();
                    int32_t won = 0, lost = 0;
                    const std::optional<bool> mine = h3::game::DisplayWinLoss(game, victoryDisplay, won, lost, c, true);
                    ours = mine ? 0 : kNotReproduced;
                    {
                        // (the image runs even where ours is not reproduced - a text naming more arguments than the
                        // call passes reads the stack -, its branches reached; nothing is compared then)
                        int32_t imageWon = 0, imageLost = 0;
                        uint8_t imageResult = 0;
                        ran = Guarded([&] {
                            imageResult = ref::CallFast<uint8_t>(victoryDisplay ? v::kDisplayVc : v::kDisplayLc,
                                                                 victoryDisplay ? static_cast<void*>(vc) : static_cast<void*>(lc),
                                                                 &imageWon, &imageLost, 1);
                        });
                        if (mine && ran && (imageWon != won || imageLost != lost || (imageResult != 0) != *mine))
                            where = name + ": op " + std::to_string(op) + " (" + opName + "): won/lost/result " +
                                    std::to_string(imageWon) + "/" + std::to_string(imageLost) + "/" +
                                    std::to_string(imageResult) + " vs " + std::to_string(won) + "/" + std::to_string(lost) +
                                    "/" + std::to_string(int(*mine));
                    }
                } else if (kind == 3) {
                    // uitest14: one plain checkEndGame in six (a hash of the operation: the draws stay) is a met
                    // defeat-hero victory of the local player's own seat in a network game: displayVCWinLoss
                    // (remoteCheck false) sends the player-won message (GOG 0x4f2055 / 0x4f208a).
                    const uint32_t dh = (uint32_t(op) * 2654435761u + uint32_t(maps0) * 2246822519u) >> 15;
                    ++plainChecks;
                    if (gog && dh % 6 == 0) {
                        const int32_t localPos = ref::CallThis<int32_t>(0x4cea20, static_cast<void*>(g));
                        if (localPos >= 0) {
                            set8(0x30, 5);
                            set8(0x78, 1);
                            set8(0x79, localPos);
                            set32(0x64, int32_t((dh >> 4) % h3::game::kHeroCount));
                            if (!c.remoteOn) ++remoteOps;
                            ++defeatHeroRemote;
                            c.remoteOn = true;
                            *At<int32_t>(v::kRemoteOn) = 1;
                            *At<int32_t>(nmtest::nm::kNetwork2) = 1;
                            writeSession();
                        }
                    }
                    // GF-VIC-03: in a goSolo game on the solo seat, a plain checkEndGame in two runs with g_currentPlayer
                    // another player's record (the takeover sets and clears g_currentPlayer's m_isLocal / m_isHuman).
                    const bool other = st.goSolo && st.soloPos == oc.localPlayer && oc.activePlayer && dh % 2 == 1;
                    if (other) {
                        c.currentPlayer = (oc.localPlayer + 1 + int32_t(dh % 7)) % 8;
                        *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, c.currentPlayer)));
                        ++soloOther;
                    }
                    ours = h3::game::CheckEndGame(game, force, c);
                    if (ours == 0) ran = Guarded([&] { ref::CallFast<void>(v::kCheckEndGame, force); });
                    if (other) {
                        c.currentPlayer = -1;
                        *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, oc.localPlayer)));
                    }
                } else if (kind == 4) {
                    ours = h3::game::EndOfTurnChecks(game, c);
                    if (ours == 0)
                        ran = Guarded([&] {
                            for (const ref::Addr f : {v::kArtifactWin, v::kTotalCreatures, v::kTotalResources,
                                                      v::kUpgradedTown, v::kGrailWin})
                                ref::CallThis<uint8_t>(f, static_cast<void*>(vc));
                            ref::CallFast<void>(v::kCheckEndGame, 0);
                            if (!*At<int32_t>(v::kGameOver)) {
                                int8_t& cd = reinterpret_cast<int8_t&>(nmtest::PlayerAt(g, local)[0x3d]);
                                if (cd > 0) --cd;
                            }
                        });
                } else {
                    ours = h3::game::NewTurnChecks(game, c);
                    if (ours == 0)
                        ran = Guarded([&] {
                            const uint8_t* e = nmtest::PlayerAt(g, local);
                            if (!(e[0xe2] && e[0xe1])) return;
                            ref::CallThis<uint8_t>(v::kTimeLimit, static_cast<void*>(lc));
                            ref::CallThis<uint8_t>(v::kTotalResources, static_cast<void*>(vc));
                            ref::CallThis<uint8_t>(v::kSurvival, static_cast<void*>(vc));
                            ref::CallFast<void>(v::kCheckEndGame, 0);
                        });
                }
                if (ours == 0) {
                    met = st.gameOver && !wasOver;
                    n.gameOvers += st.gameOver;
                    n.normalVictories += st.normalVictory;
                    n.defeats += st.gameOver && !st.defeatedAllPlayers;
                }
                break;
            }
            case 6: {  // playerDead
                opName = "playerDead";
                const int32_t p = int32_t(r() % 8);
                if (r() % 3 == 0) {  // flag-all-mines to see the claims' check
                    victory(9);
                }
                // MC-Q8-5: every third death a tavern id past the 156 availability bytes (or below them) on both
                // sides; the draw count stays as before (the id comes from the op counter).
                const int deathNo = n.ops["playerDead"];
                if (deathNo % 3 == 1) {
                    static constexpr int32_t kOddTavern[] = {156, 157, 160, 200, 255, -2};
                    const int32_t id = kOddTavern[size_t(deathNo / 3) % std::size(kOddTavern)];
                    game.players[size_t(p)].tavernHeroes[0] = id;
                    nmtest::Put32(nmtest::PlayerAt(g, p) + 0x28, uint32_t(id));
                    ++n.oddTavern;
                }
                // GF-VIC-07: every fourth death the player owns mines, dwellings and garrisons and has free heroes in
                // its tavern slots (playerDead's handover: the claims back to no one, the tavern pool); every tenth a
                // hacked hero count past the eight slots (9, 10, 12, 0x7f: the record's next fields read as ids).
                if (deathNo % 4 == 2) {
                    MapObjects& ob = game.map.map.objects;
                    for (size_t i = 0; i < ob.mines.size(); ++i)
                        if (r() % 3 == 0) ImageVecAt(g, v::kMines, i, 0x40)[0] = ob.mines[i].owner = uint8_t(p);
                    for (size_t i = 0; i < ob.dwellings.size(); ++i)
                        if (r() % 3 == 0) ImageVecAt(g, v::kDwellings, i, 0x5c)[0x57] = ob.dwellings[i].owner = uint8_t(p);
                    for (size_t i = 0; i < ob.garrisons.size(); ++i)
                        if (r() % 3 == 0) ImageVecAt(g, v::kGarrisons, i, 0x40)[0] = ob.garrisons[i].owner = uint8_t(p);
                    for (int k = 0; k < 2; ++k) {
                        const int32_t id = int32_t(r() % h3::game::kHeroCount);
                        if (game.map.scenario.heroOwner[size_t(id)] != 0xff) continue;
                        game.players[size_t(p)].tavernHeroes[size_t(k)] = id;
                        nmtest::Put32(nmtest::PlayerAt(g, p) + 0x28 + 4 * k, uint32_t(id));
                    }
                    ++n.handovers;
                }
                if (deathNo % 10 == 7) {  // (a refusal ends the map's operations: rare)
                    static constexpr int8_t kCounts[] = {9, 10, 12, 0x7f};
                    game.players[size_t(p)].heroCount = kCounts[size_t(deathNo / 10) % 4];
                    nmtest::PlayerAt(g, p)[1] = uint8_t(game.players[size_t(p)].heroCount);
                    ++n.hackedHeroCounts;
                }
                ours = h3::game::PlayerDead(game, p, c);
                if (ours == 0) ran = Guarded([&] { ref::CallFast<void>(v::kPlayerDead, p); });
                else if (deathNo % 3 == 1) ++n.oddTavernRefused;
                if (ours != 0 && deathNo % 10 == 7) ++n.hackedHeroCountsRefused;
                break;
            }
            default: {  // a claim in play
                const int32_t owner = int32_t(r() % 9) - 1;
                const int which = int(r() % 4);
                if (r() % 3 == 0) victory(which == 0 ? 9 : 8);
                MapObjects& ob = game.map.map.objects;
                if (which == 0 && !ob.mines.empty()) {
                    opName = "claimMine";
                    const int32_t i = int32_t(r() % ob.mines.size()), action = int32_t(r() % 3);
                    ours = h3::game::ClaimMineInPlay(game, i, owner, action, c);
                    if (ours == 0) ran = Guarded([&] { ref::CallThis<void>(v::kClaimMine, static_cast<void*>(g), i, owner, action); });
                } else if (which == 1 && !ob.dwellings.empty()) {
                    opName = "claimGenerator";
                    const int32_t i = int32_t(r() % ob.dwellings.size());
                    ours = h3::game::ClaimGeneratorInPlay(game, i, owner, c);
                    if (ours == 0) ran = Guarded([&] { ref::CallThis<void>(v::kClaimGenerator, static_cast<void*>(g), i, owner); });
                } else if (which == 2 && !ob.garrisons.empty()) {
                    opName = "claimGarrison";
                    const int32_t i = int32_t(r() % ob.garrisons.size());
                    ours = h3::game::ClaimGarrisonInPlay(game, i, owner, c);
                    if (ours == 0) ran = Guarded([&] { ref::CallThis<void>(v::kClaimGarrison, static_cast<void*>(g), i, owner); });
                } else if (which == 3) {
                    // A shipyard's entrance cell.
                    std::vector<std::array<int32_t, 3>> yards;
                    const MapBody& body = game.map.map.body;
                    for (int z = 0; z <= body.underground; ++z)
                        for (int y = 0; y < game.map.scenario.mapHeight; ++y)
                            for (int x = 0; x < game.map.scenario.mapWidth; ++x) {
                                const MapCell& cl = body.cells[size_t((z * body.size + y) * body.size + x)];
                                if (!(cl.flags & 0x1000)) continue;
                                // A shipyard, or a hero standing on a shipyard's entrance.
                                if (cl.objectType == 87 ||
                                    (cl.objectType == 34 && cl.setup < game.heroes.size() &&
                                     game.heroes[cl.setup].objectTypeUnder == 87))
                                    yards.push_back({x, y, z});
                            }
                    if (yards.empty()) continue;
                    opName = "claimShipyard";
                    const auto at = yards[r() % yards.size()];
                    // GF-GAME-06: in half the cases a hero on open ground is put on the shipyard's entrance first (both
                    // sides: restoreCell, the position, obscureCell), so the claim meets the cell typed HERO; after the
                    // claim it goes back to its cell (a hero left on the entrance would outlive later operations).
                    MapBody& mb = game.map.map.body;
                    auto place = [&](int32_t id, int32_t x, int32_t y, int32_t z) {
                        HeroState& h = game.heroes[size_t(id)];
                        if (!h3::adv::RestoreHeroCell(game, h)) return false;
                        MapCell& to = mb.cells[size_t((z * mb.size + y) * mb.size + x)];
                        h.x = int16_t(x);
                        h.y = int16_t(y);
                        h.z = int16_t(z);
                        h.mixedPosition = (h.mixedPosition & ~0x3fff03ffu) | (uint32_t(x) & 0x3ff) |
                                          (uint32_t(y) & 0x3ff) << 16 | (uint32_t(z) & 0xf) << 26;
                        h.isVisible = 1;
                        h.objectTypeUnder = to.objectType;
                        h.objectBelowFlag = uint8_t((h.objectBelowFlag & ~1u) | ((to.flags >> 12) & 1));
                        h.objectBelowSetup = to.setup;
                        to.flags |= 0x1000;
                        to.objectType = 34;
                        to.setup = uint32_t(id);
                        uint8_t* he = nmtest::HeroAt(g, id);
                        ref::CallThis<void>(v::kRestoreCell, static_cast<void*>(he));
                        const int16_t p[3] = {int16_t(x), int16_t(y), int16_t(z)};
                        std::memcpy(he, p, 6);
                        ref::CallThis<void>(v::kObscureCell, static_cast<void*>(he), 0x22, id);
                        return true;
                    };
                    int32_t placed = -1;
                    std::array<int32_t, 3> from{};
                    if (mb.cells[size_t((at[2] * mb.size + at[1]) * mb.size + at[0])].objectType == 87 && r() % 2 == 0 &&
                        !std::getenv("H3_GF06_OFF")) {
                        std::vector<int32_t> free;
                        for (size_t i = 0; i < game.heroes.size(); ++i)
                            if (game.heroes[i].isVisible && game.heroes[i].objectTypeUnder == 0) free.push_back(int32_t(i));
                        if (!free.empty()) {
                            const int32_t id = free[r() % free.size()];
                            const HeroState& h = game.heroes[size_t(id)];
                            from = {h.x, h.y, h.z};
                            if (!place(id, at[0], at[1], at[2])) continue;
                            placed = id;
                            ++n.heroOnShipyard;
                        }
                    }
                    ours = h3::game::ClaimShipyardInPlay(game, at[0], at[1], at[2], owner, c);
                    if (ours == 0)
                        ran = Guarded([&] {
                            ref::CallThis<void>(v::kClaimShipyard, static_cast<void*>(g), Point(at[0], at[1], at[2]), owner);
                        });
                    if (ours == 0 && ran && placed >= 0 && !place(placed, from[0], from[1], from[2])) ours = kNotReproduced;
                } else {
                    continue;
                }
                break;
            }
            }
            ++n.ops[opName];
            n.met[opName] += ours == 1 || met;
            for (int p = 0; p < 8; ++p) n.deaths += !deadBefore[size_t(p)] && game.isDead[size_t(p)];
            n.dialogs += int(dialogs.size());
            game.campaign = campaignBefore;
            game.bigCampaignIndex = campBefore;
            game.campaignMapIndex = campMapBefore;
            writeCampaign();
            if (ours == kNotReproduced) {
                ++n.refused[opName];
                std::printf("  not reproduced: %s op %d (%s)\n", name.c_str(), op, opName.c_str());
                break;  // our state is partly changed
            }
            const std::string at = name + ": op " + std::to_string(op) + " (" + opName + ")";
            if (!ran) {
                where = at + " faulted in the image";
                break;
            }
            if (!where.empty()) break;
            std::string d;
            if (kind <= 2 && ours != theirs) d = "result " + std::to_string(theirs) + "/" + std::to_string(ours);
            if (d.empty() && dialogs.size() != g_imageDialogs.size())
                d = "dialog count " + std::to_string(g_imageDialogs.size()) + "/" + std::to_string(dialogs.size());
            netCalls += int(myNet.size());
            if (d.empty() && myNet != g_imageNet) {
                size_t k = 0;  // the first call that differs
                while (k < g_imageNet.size() && k < myNet.size() && g_imageNet[k] == myNet[k]) ++k;
                d = "network calls " + std::to_string(g_imageNet.size()) + "/" + std::to_string(myNet.size()) +
                    ", call " + std::to_string(k) +
                    (k < g_imageNet.size() ? " image " + g_imageNet[k] : std::string(" image -")) +
                    (k < myNet.size() ? " ours " + myNet[k] : std::string(" ours -"));
            }
            for (size_t k = 0; d.empty() && k < dialogs.size(); ++k)
                if (dialogs[k].text != g_imageDialogs[k].text || dialogs[k].args != g_imageDialogs[k].args)
                    d = "dialog " + std::to_string(k) + " \"" + g_imageDialogs[k].text + "\" / \"" + dialogs[k].text + "\"";
            if (d.empty()) {
                if (*At<int32_t>(v::kGameOver) != st.gameOver) d = "gameOver";
                else if (*At<int32_t>(v::kDefeatedAll) != st.defeatedAllPlayers) d = "defeatedAllPlayers";
                else if (*At<uint8_t>(v::kNormalVictory) != st.normalVictory) d = "normalVictory";
                else if (*At<uint8_t>(v::kInCheck) != st.inCheckEndGame) d = "the latch";
                else if (*At<uint8_t>(v::kGoSolo) != st.goSolo) d = "goSolo";
                else if (*At<uint8_t>(v::kRetreated) != uint8_t(oc.combatRetreated) ||
                         *At<uint8_t>(v::kSurrendered) != uint8_t(oc.combatSurrendered))
                    d = "battle flags";
                for (int p = 0; d.empty() && p < 8; ++p) {
                    const uint8_t* e = nmtest::PlayerAt(g, p);
                    if (int8_t(e[0x3d]) != st.deathCountDown[size_t(p)]) d = "countdown of player " + std::to_string(p);
                    else if (e[0xe1] != st.isLocal[size_t(p)]) d = "isLocal of player " + std::to_string(p);
                }
            }
            if (d.empty()) d = run.Compare(false);
            if (!d.empty()) where = at + ": " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d maps after newMap; %d dialogs, %d game overs (%d standard victories, %d defeats)\n", maps0,
                n.dialogs, n.gameOvers, n.normalVictories, n.defeats);
    std::printf("  %d players dead; \"met\": a condition met, or the game over by the operation\n", n.deaths);
    std::printf("  %d shipyard claims with a hero on the entrance (GF-GAME-06), %d resource checks of a type outside 0..6 (GF-VIC-05)\n",
                n.heroOnShipyard, n.oddResources);
    std::printf("  %d operations with g_remoteOn, %d network calls; %d met defeat-hero checks in a network game (of %d plain checks)\n",
                remoteOps, netCalls, defeatHeroRemote, plainChecks);
    for (const auto& e : n.ops)
        std::printf("  %-26s %5d ops, %4d met, %3d not reproduced\n", e.first.c_str(), e.second, n.met[e.first],
                    n.refused[e.first]);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    // GF-VIC-06: with H3_FULL every victory and loss check is reached both met and not met.
    if (test::Full())
        for (const char* k : {"victory artifact", "victory creatures", "victory resources", "victory upgrade town",
                              "victory grail", "victory defeat hero", "victory capture town", "victory defeat monster",
                              "victory flag dwellings", "victory flag mines", "victory transport artifact",
                              "victory all monsters", "victory survive", "loss town", "loss hero", "loss time"}) {
            std::string w = k;
            for (char& ch : w)
                if (ch == ' ') ch = '_';
            NEED_AT_LEAST((w + "_met").c_str(), n.met[k], 1);
            NEED_AT_LEAST((w + "_not_met").c_str(), n.ops[k] - n.met[k] - n.refused[k], 1);
        }
    CHECK(maps0 > 0);
    CHECK(n.dialogs > 10);
    std::printf("  %d operations on the solo seat with g_currentPlayer another player's (GF-VIC-03)\n", soloOther);
    CHECK(n.gameOvers > 5);
    std::printf("  MC-Q8-5: %d deaths with a tavern id outside 0..155, %d refused\n", n.oddTavern, n.oddTavernRefused);
    std::printf("  GF-VIC-07: %d deaths handing over mines, dwellings, garrisons and tavern heroes; %d with a hero count "
                "past 8 (%d refused)\n", n.handovers, n.hackedHeroCounts, n.hackedHeroCountsRefused);
    NEED_AT_LEAST("death_handovers", n.handovers, 1);
    NEED_AT_LEAST("tavern_ids_past_table", n.oddTavern - n.oddTavernRefused, 3);
    if (gog) CHECK(netCalls > 0);
    CHECK(soloOther > 0);
    CHECK_EQ(bad, 0);
}

namespace {

namespace cs {
constexpr ref::Addr kHeroLoses = {0x4ac620, 0};       // thiscall advManager::heroLoses(hero*, int sound)
constexpr ref::Addr kClaimTown = {0x4c5ea0, 0};       // thiscall game::claimTown(id, owner, remote, checkEndGame)
constexpr ref::Addr kTownDeallocate = {0x5be6d0, 0};  // thiscall town::deallocate()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0}, kUpdateScreen = {0x40f1d0, 0}, kUpdateRadar = {0x4136f0, 0},
                    kLaunchSample = {0x59a890, 0}, kHidePointer = {0x50d740, 0}, kShowPointer = {0x50d7b0, 0},
                    kSaveFizzle = {0x603280, 0}, kFizzle = {0x603380, 0}, kTownLocators = {0x403420, 0};
constexpr ref::Addr kCompleteDrawOn = {0x698a10, 0};
constexpr ref::Addr kBaseMapScore = {0x4f44c0, 0}, kMapScore = {0x4f4540, 0};  // thiscall game::get...Score()
constexpr ref::Addr kGrailOwner = {0x69955c, 0};
constexpr uint32_t kDifficulty = 0x1f6d8;
}  // namespace cs

void __fastcall Nop0(void*, void*) {}
void __fastcall Nop1(void*, void*, int) {}
void __fastcall Nop2(void*, void*, int, int) {}
void __fastcall Nop4(void*, void*, int, int, int, int) {}
void __fastcall Nop5(void*, void*, int, int, int, int, int) {}
void __fastcall NoSample(void*, int, int) {}

template <class F>
const void* Thunk(F f) {
    return reinterpret_cast<const void*>(f);
}

}  // namespace

// A text buffer of 1 MB that ends at a no-access page (VirtualAlloc, never freed): a write past it faults at once
// instead of reaching the heap.
char* GuardedTextBuffer() {
    static char* buf = [] {
        constexpr size_t kSize = 1u << 20, kPage = 0x1000;
        auto* base = static_cast<char*>(VirtualAlloc(nullptr, kSize + kPage, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        DWORD old = 0;
        VirtualProtect(base + kSize, kPage, PAGE_NOACCESS, &old);
        return base;
    }();
    return buf;
}

// game::getVictoryConditionText and getLossConditionText (the scenario information's texts) on the test maps after
// newMap, then with random conditions written into both headers: every type (also unknown ones, which leave the
// caller's buffer), the towns' entrances or a point without a town, heroes, artifacts, creatures and resources inside
// and past their tables, monsters around the thirds of the map's size, above and under ground, any time limit. The
// caller's buffer starts with the same text on both sides. The texts are compared.
TEST(Diff_ConditionTexts) {
    constexpr ref::Addr kLossText = {0x513a10, 0};     // thiscall game::getLossConditionText(char*)
    constexpr ref::Addr kVictoryText = {0x513bf0, 0};  // thiscall game::getVictoryConditionText(char*)
    constexpr ref::Addr kDirections = {0x6a5cb0, 0};   // const char* g_directions[9]
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    uint8_t* g = s.ls->g;
    h3::game::VictoryContext base;
    base.general = &s.general;
    for (int k = 0; k < 7; ++k) base.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
    std::vector<std::string> directions;
    for (int k = 0; k < 9; ++k) directions.push_back(At<const char*>(kDirections)[k]);
    base.directions = &directions;
    h3::adv::OwnershipContext oc;
    oc.tables = &s.tables;
    base.own = &oc;

    NewMapGame game;
    int bad = 0, maps0 = 0, texts = 0, refused = 0, refusedFaulted = 0, refusedRan = 0, emptyNames = 0;
    std::map<int, int> victoryTypes, lossTypes;
    std::map<std::string, int> skipped;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 6151 + 3));
        uint8_t* hdr = g + h3mtest::a::kMapInfo;
        const std::vector<uint8_t> savedHeader(hdr, hdr + 0xa0);
        auto set8 = [&](size_t off, int32_t val) {
            game.map.header.raw[off] = uint8_t(val);
            hdr[off] = uint8_t(val);
        };
        auto set16 = [&](size_t off, int32_t val) {
            game.map.header.SetU16(off, uint16_t(val));
            std::memcpy(hdr + off, &val, 2);
        };
        auto set32 = [&](size_t off, int32_t val) {
            game.map.header.SetI32(off, val);
            std::memcpy(hdr + off, &val, 4);
        };
        const int32_t size = game.map.header.I32(0x18);
        auto coord = [&]() -> int32_t {
            switch (r() % 5) {
            case 0: return int32_t(r() % uint32_t(size + 2));
            case 1: return int32_t(double(size) * 0.33) + int32_t(r() % 3) - 1;
            case 2: return int32_t(double(size) * 0.66) + int32_t(r() % 3) - 1;
            case 3: return int32_t(r() % 3);
            default: return size - 1 - int32_t(r() % 3);
            }
        };
        const int variants = test::Full() ? 200 : 60;
        std::string where;
        for (int k = 0; k <= variants && where.empty(); ++k) {
            if (k > 0) {
                // The victory condition.
                set8(0x30, r() % 8 == 0 ? int32_t(r() % 256) - 128 : int32_t(r() % 14) - 1);
                set8(0x31, r() % 3 == 0 ? int32_t(r() % 256) : 0);
                set32(0x34, r() % 3 == 0 ? 2 : r() % 8 == 0 ? int32_t(r() % 300) - 20 : int32_t(r() % 141));
                set32(0x38, r() % 8 == 0 ? int32_t(r() % 300) - 20 : int32_t(r() % 150));
                set32(0x3c, int32_t(r()));
                set32(0x40, r() % 8 == 0 ? int32_t(r() % 20) - 5 : int32_t(r() % 7));
                set32(0x44, int32_t(r()));
                const bool town = !game.towns.empty() && r() % 4 != 0;
                const h3::game::TownState* t = town ? &game.towns[r() % game.towns.size()] : nullptr;
                const bool anywhere = r() % 4 == 0;
                set32(0x48, t ? t->x : anywhere ? -1 : int32_t(r() % 300));
                set32(0x4c, t ? t->y : anywhere ? -1 : int32_t(r() % 300));
                set32(0x50, t ? t->z : anywhere ? -1 : int32_t(r() % 3));
                set32(0x64, r() % 10 == 0 ? -1 : r() % 8 == 0 ? int32_t(r() % 400) - 100 : int32_t(r() % 156));  // -1: no hero
                set32(0x68, coord());
                set32(0x6c, coord());
                set32(0x70, int32_t(r() % 3));
                // The loss condition.
                set8(0x7c, r() % 8 == 0 ? int32_t(r() % 256) - 128 : int32_t(r() % 5) - 1);
                const bool lossTown = !game.towns.empty() && r() % 4 != 0;
                const h3::game::TownState* lt = lossTown ? &game.towns[r() % game.towns.size()] : nullptr;
                set32(0x80, lt ? lt->x : int32_t(r() % 300));
                set32(0x84, lt ? lt->y : int32_t(r() % 300));
                set32(0x88, lt ? lt->z : int32_t(r() % 3));
                set32(0x98, r() % 10 == 0 ? -1 : r() % 8 == 0 ? int32_t(r() % 400) - 100 : int32_t(r() % 156));
                set16(0x9c, r() % 6 == 0 ? int32_t(r() % 65536) : int32_t(r() % 400));
                // Towns with and without a fort (the "castle" / "town" word).
                if (t && r() % 2) {
                    h3::game::TownState& tt = game.towns[size_t(t - game.towns.data())];
                    tt.built ^= h3::game::BuildingBit(7 + int(r() % 3));
                    nmtest::WriteTown(g, size_t(t - game.towns.data()), tt);
                }
                // Round 8: a town without a name (a hacked save or map; VC6's empty string has no buffer: the
                // original's NULL name arms use "" at 0x63a608), one variant in six, on both sides.
                if (r() % 6 == 0 && !game.towns.empty()) {
                    const size_t ti = t && r() % 2 ? size_t(t - game.towns.data())
                                                   : lt && r() % 2 ? size_t(lt - game.towns.data())
                                                                   : size_t(r() % game.towns.size());
                    game.towns[ti].name.clear();
                    uint8_t* e = const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + ti * h3::game::kTownStateSize;
                    ref::CallThis<void*>(h3mtest::o::kStrAssign, static_cast<void*>(e + h3::game::kTownNameOffset), "",
                                         0u);
                    ++emptyNames;
                }
            }
            const int vt = int8_t(game.map.header.U8(0x30)), lt = int8_t(game.map.header.U8(0x7c));
            ++victoryTypes[vt < -1 || vt > 12 ? 99 : vt];  // 99: a type the switch does not know
            ++lossTypes[lt < -1 || lt > 2 ? 99 : lt];
            for (int which = 0; which < 2; ++which) {
                const std::string prior = "prior text " + std::to_string(k);
                std::string ours = prior;
                const int rv = which == 0 ? h3::game::VictoryConditionText(game, base, ours)
                                          : h3::game::LossConditionText(game, base, ours);
                if (rv != 0) {
                    ++refused;
                    // Round 8: where ours refuses (a town or hero that is not there, a table entry past its end) the
                    // image runs guarded: getTown / getHero(-1)'s NULL arms fault on the name read; a read past a
                    // table may run through on unknown memory (not compared).
                    // The text goes to a buffer followed by a no-access page: run on unknown memory the image's
                    // sprintf can write a string of any length (an overflow of a heap buffer corrupted the test
                    // exe's heap - 0xC0000374 in a later test); past the buffer it faults, guarded.
                    char* buf = GuardedTextBuffer();
                    std::memcpy(buf, prior.c_str(), prior.size() + 1);
                    const uint32_t fault = throwcatch::CallGuarded([&] {
                        ref::CallThis<void>(which == 0 ? kVictoryText : kLossText, static_cast<void*>(g), buf);
                    });
                    ++(fault ? refusedFaulted : refusedRan);
                    continue;
                }
                std::vector<char> buf(4096, 0);
                std::memcpy(buf.data(), prior.c_str(), prior.size() + 1);
                ref::CallThis<void>(which == 0 ? kVictoryText : kLossText, static_cast<void*>(g),
                                    static_cast<char*>(buf.data()));
                ++texts;
                if (ours != buf.data()) {
                    where = std::string(which == 0 ? "victory" : "loss") + " text (variant " + std::to_string(k) +
                            ", type " + std::to_string(int8_t(game.map.header.U8(which == 0 ? 0x30 : 0x7c))) +
                            "): '" + buf.data() + "' / ours '" + ours + "'";
                    break;
                }
            }
        }
        std::memcpy(hdr, savedHeader.data(), savedHeader.size());
        std::copy(savedHeader.begin(), savedHeader.end(), game.map.header.raw.begin());
        if (!where.empty() && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + where);
    }
    std::printf("  %d maps after newMap; %d texts alike, %d refused (a town, hero or table entry that is not there)\n",
                maps0, texts, refused);
    std::printf("  refused: the image faulted in %d, ran on in %d; %d towns without a name\n", refusedFaulted,
                refusedRan, emptyNames);
    std::string line = "  victory types:";
    for (const auto& e : victoryTypes) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    line += "; loss types:";
    for (const auto& e : lossTypes) line += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
    std::printf("%s\n", line.c_str());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(texts > 100);
    CHECK_EQ(bad, 0);
}

// The end of the game behind the ported call sites after a battle and a capture: advManager::heroLoses (the "lose a
// hero" condition) and game::claimTown (the "capture a town" victory) of h3/adv/ownership with their checkEndGame
// callback bound to h3::game::CheckEndGame, against the image's functions with its real checkEndGame (only the screen
// calls and normalDialog redirected). Heroes and towns at random, the conditions set on them half of the time, players
// left without heroes or towns now and then; the dialogs, the end-of-game globals and the whole state are compared.
TEST(Diff_EndGameCallSites) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
    auto add = [&](ref::Addr f, ref::Addr t, uint32_t from, uint32_t to, const void* thunk) {
        patches.push_back(std::make_unique<nmtest::CallPatch>(f, t, from, to, thunk));
    };
    add(v::kDeallocate, v::kMobilize, 0, 0x4d3, Thunk(&Nop3));
    add(v::kDeallocate, v::kHideRoute, 0, 0x4d3, Thunk(&Nop3));
    add(v::kDeallocate, v::kHeroLocators, 0, 0x4d3, Thunk(&Nop3));
    add(cs::kHeroLoses, cs::kCompleteDraw, 0, 0x30, Thunk(&Nop1));
    add(cs::kHeroLoses, cs::kUpdateScreen, 0, 0x163, Thunk(&Nop2));
    add(cs::kHeroLoses, cs::kLaunchSample, 0, 0x163, Thunk(&NoSample));
    add(cs::kHeroLoses, cs::kHidePointer, 0, 0x163, Thunk(&Nop0));
    add(cs::kHeroLoses, cs::kSaveFizzle, 0, 0x163, Thunk(&Nop4));
    add(cs::kHeroLoses, cs::kCompleteDraw, 0xd0, 0xf0, Thunk(&Nop1));
    add(cs::kHeroLoses, cs::kFizzle, 0, 0x163, Thunk(&Nop5));
    add(cs::kHeroLoses, cs::kShowPointer, 0, 0x163, Thunk(&Nop1));
    add(cs::kHeroLoses, cs::kUpdateRadar, 0, 0x163, Thunk(&Nop5));
    add(cs::kHeroLoses, v::kHeroLocators, 0, 0x163, Thunk(&Nop3));
    add(cs::kTownDeallocate, cs::kTownLocators, 0, 0xb3, Thunk(&Nop3));
    bool patched = session.Ok();
    for (const auto& p : patches) patched = patched && p->Ok();
    if (!patched) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    EntryPatch dialogPatch(v::kNormalDialog, reinterpret_cast<const void*>(&RecordDialog));
    nmtest::Saved<int32_t> gameOver(v::kGameOver), defeatedAll(v::kDefeatedAll), soloPos(v::kSoloPos),
        mp(v::kMpProtocol), localPos(v::kLocalGamePos), completeDrawOn(cs::kCompleteDrawOn), grailOwner(cs::kGrailOwner);
    nmtest::Saved<uint8_t> normalVictory(v::kNormalVictory), inCheck(v::kInCheck), goSolo(v::kGoSolo),
        retreated(v::kRetreated), surrendered(v::kSurrendered);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    h3::game::VictoryContext base;
    base.general = &s.general;
    for (int k = 0; k < 8; ++k) base.playerColors[size_t(k)] = *At<const char*>(uint32_t(v::kColours) + 4 * k);
    for (int k = 0; k < 7; ++k) base.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
    base.emptyPlayerName =
        reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(At<uint8_t>(v::kGetPlayerName) + 0x5f)));

    NewMapGame game;
    int bad = 0, maps0 = 0, losses = 0, claims = 0, ends = 0, gameOvers = 0, dialogsShown = 0, refused = 0, scores = 0;
    int countdownOps = 0;  // GF-VIC-07
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 7717 + 5));
        uint8_t* hdr = g + h3mtest::a::kMapInfo;
        auto setHeader = [&](size_t off, const void* val, size_t len) {
            std::memcpy(game.map.header.raw.data() + off, val, len);
            std::memcpy(hdr + off, val, len);
        };
        auto set8 = [&](size_t off, int32_t val) {
            const uint8_t b = uint8_t(val);
            setHeader(off, &b, 1);
        };
        auto set32 = [&](size_t off, int32_t val) { setHeader(off, &val, 4); };
        h3::game::EndGameState st;
        for (int p = 0; p < 8; ++p) st.deathCountDown[size_t(p)] = int8_t(nmtest::PlayerAt(g, p)[0x3d]);
        for (int p = 0; p < 8; ++p) st.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
        std::string where;
        const int ops = test::Full() ? 40 : 16;
        for (int op = 0; op < ops && where.empty(); ++op) {
            std::vector<int32_t> owned;
            for (const PlayerState& p : game.players)
                for (int i = 0; i < p.heroCount && i < 8; ++i)
                    if (p.heroes[size_t(i)] >= 0 && p.heroes[size_t(i)] < h3::game::kHeroCount &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner >= 0 &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner < kPlayerCount)
                        owned.push_back(p.heroes[size_t(i)]);
            const bool lose = !owned.empty() && r() % 2;
            if (!lose && game.towns.empty()) break;
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.combatRetreated = r() % 6 == 0;
            oc.combatSurrendered = r() % 8 == 0;
            oc.completeDraw = r() % 2 == 0;
            h3::game::VictoryContext c = base;
            c.own = &oc;
            c.state = &st;
            std::vector<EndGameDialog> dialogs;
            c.dialogs = &dialogs;
            c.mpProtocol = r() % 2 ? 3 : 0;
            c.localGamePos = int32_t(r() % 8);
            int calls = 0;
            oc.checkEndGame = [&] {
                ++calls;
                return h3::game::CheckEndGame(game, 0, c);
            };
            st.gameOver = 0;
            st.inCheckEndGame = 0;
            st.goSolo = r() % 8 == 0;
            st.soloPos = int32_t(r() % 8);
            game.newMapFlag = false;
            const int32_t hero = lose ? owned[r() % owned.size()] : -1;
            oc.localPlayer = lose && r() % 2 ? game.heroes[size_t(hero)].owner : int32_t(r() % 8);
            oc.activePlayer = true;
            const int32_t ti = game.towns.empty() ? -1 : int32_t(r() % game.towns.size());
            for (int p = 0; p < 8; ++p)
                // A player without towns (and heroes); not the claimed town's owner (claimTown takes it out of its list).
                if (r() % 5 == 0 && (lose || p != game.towns[size_t(ti)].owner)) {
                    PlayerTowns& pt = game.playerTowns[size_t(p)];
                    for (int k = 0; k < pt.count && k < kPlayerTownCapacity; ++k)  // the towns left unowned
                        if (pt.towns[size_t(k)] >= 0 && size_t(pt.towns[size_t(k)]) < game.towns.size()) {
                            game.towns[size_t(pt.towns[size_t(k)])].owner = -1;
                            nmtest::WriteTown(g, size_t(pt.towns[size_t(k)]), game.towns[size_t(pt.towns[size_t(k)])]);
                        }
                    game.playerTowns[size_t(p)].count = 0;
                    game.players[size_t(p)].townCount = 0;
                    if (r() % 2) game.players[size_t(p)].heroCount = 0;
                }
            // GF-VIC-07: every third op, the players' death countdowns from {-1, 0, 1, 7} and the local flags at
            // random (an own stream: the other draws stay), so checkPlayerLoss / playerDead meet a countdown already
            // running, one about to end and one that never started, local or not.
            {
                std::mt19937 rv(uint32_t(mi * 131 + size_t(op)));
                if (rv() % 3 == 0) {
                    static const int8_t kCountdowns[] = {-1, 0, 1, 7};
                    for (int p = 0; p < 8; ++p) {
                        if (rv() % 2) st.deathCountDown[size_t(p)] = kCountdowns[rv() % 4];
                        if (rv() % 4 == 0) st.isLocal[size_t(p)] = uint8_t(rv() % 2);
                    }
                    ++countdownOps;
                }
            }
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = oc.localPlayer;
            *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, oc.localPlayer)));
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            *At<int32_t>(nmtest::nm::kNewMapFlag) = 0;
            *At<int32_t>(nmtest::nm::kNetwork1) = 1;
            *At<int32_t>(nmtest::nm::kNetwork2) = 0;
            *At<uint8_t>(v::kRetreated) = uint8_t(oc.combatRetreated);
            *At<uint8_t>(v::kSurrendered) = uint8_t(oc.combatSurrendered);
            *At<int32_t>(cs::kCompleteDrawOn) = oc.completeDraw;
            *At<int32_t>(v::kMpProtocol) = c.mpProtocol;
            *At<int32_t>(v::kLocalGamePos) = c.localGamePos;
            WritePlayerFields(g, game, st);
            *At<int32_t>(v::kGameOver) = st.gameOver;
            *At<int32_t>(v::kDefeatedAll) = st.defeatedAllPlayers;
            *At<uint8_t>(v::kNormalVictory) = st.normalVictory;
            *At<uint8_t>(v::kInCheck) = 0;
            *At<uint8_t>(v::kGoSolo) = st.goSolo;
            *At<int32_t>(v::kSoloPos) = st.soloPos;
            g_imageDialogs.clear();
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            int ours = 0;
            bool ran = true;
            if (lose) {
                if (r() % 2) {  // lose this hero
                    set8(0x7c, 1);
                    set32(0x98, game.heroes[size_t(hero)].id);
                    set8(0x9e, 0);
                }
                const int sound = int(r() % 3) - 1;
                ours = h3::adv::HeroLoses(game, hero, sound, oc);
                if (ours == 0)
                    ran = Guarded([&] {
                        ref::CallThis<void>(cs::kHeroLoses, static_cast<void*>(s.adv.data()),
                                            static_cast<void*>(nmtest::HeroAt(g, hero)), sound);
                    });
                ++losses;
            } else {
                const int32_t owner = int32_t(r() % 9) - 1;
                if (r() % 2) {  // capture this town
                    const TownState& t = game.towns[size_t(ti)];
                    set8(0x30, 6);
                    set8(0x31, int32_t(r() % 2));
                    set8(0x32, int32_t(r() % 2));
                    set8(0x78, 0);
                    set32(0x48, t.x);
                    set32(0x4c, t.y);
                    set32(0x50, t.z);
                }
                ours = h3::adv::ClaimTown(game, ti, owner, false, true, oc);
                if (ours == 0)
                    ran = Guarded([&] { ref::CallThis<void>(cs::kClaimTown, static_cast<void*>(g), ti, owner, 0, 1); });
                ++claims;
            }
            if (ours != 0) {
                ++refused;
                std::printf("  not reproduced: %s op %d (%s)\n", name.c_str(), op, lose ? "heroLoses" : "claimTown");
                break;
            }
            const std::string at = name + ": op " + std::to_string(op) + (lose ? " (heroLoses)" : " (claimTown)");
            if (!ran) {
                where = at + " faulted in the image";
                break;
            }
            ends += calls;
            gameOvers += st.gameOver;
            dialogsShown += int(dialogs.size());
            std::string d;
            if (dialogs.size() != g_imageDialogs.size())
                d = "dialog count " + std::to_string(g_imageDialogs.size()) + "/" + std::to_string(dialogs.size());
            for (size_t k = 0; d.empty() && k < dialogs.size(); ++k)
                if (dialogs[k].text != g_imageDialogs[k].text || dialogs[k].args != g_imageDialogs[k].args)
                    d = "dialog " + std::to_string(k) + " \"" + g_imageDialogs[k].text + "\" / \"" + dialogs[k].text + "\"";
            if (d.empty() && (*At<int32_t>(v::kGameOver) != st.gameOver ||
                              *At<int32_t>(v::kDefeatedAll) != st.defeatedAllPlayers ||
                              *At<uint8_t>(v::kNormalVictory) != st.normalVictory || *At<uint8_t>(v::kGoSolo) != st.goSolo))
                d = "end-of-game globals";
            for (int p = 0; d.empty() && p < 8; ++p) {
                const uint8_t* e = nmtest::PlayerAt(g, p);
                if (int8_t(e[0x3d]) != st.deathCountDown[size_t(p)] || e[0xe1] != st.isLocal[size_t(p)])
                    d = "player " + std::to_string(p) + "'s countdown or local flag";
            }
            if (d.empty()) {  // the scenario's score from this result
                st.grailOwner = int32_t(r() % 10) - 1;
                *At<int32_t>(cs::kGrailOwner) = st.grailOwner;
                *At<uint8_t>(v::kNormalVictory) = st.normalVictory;
                const int8_t difficulty = game.difficulty;
                game.difficulty = int8_t(r() % 5);
                g[cs::kDifficulty] = uint8_t(game.difficulty);
                const std::optional<int16_t> base = h3::game::BaseMapScore(game, c), score = h3::game::MapScore(game, c);
                if (base && score) {
                    const int16_t b = ref::CallThis<int16_t>(cs::kBaseMapScore, static_cast<void*>(g));
                    const int16_t m = ref::CallThis<int16_t>(cs::kMapScore, static_cast<void*>(g));
                    if (b != *base || m != *score)
                        d = "score " + std::to_string(b) + "/" + std::to_string(*base) + ", " + std::to_string(m) + "/" +
                            std::to_string(*score);
                    ++scores;
                }
                game.difficulty = difficulty;
                g[cs::kDifficulty] = uint8_t(difficulty);
            }
            if (d.empty()) d = run.Compare(false);
            if (!d.empty()) where = at + ": " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d scores; %d ops with the death countdowns {-1, 0, 1, 7} and local flags at random (GF-VIC-07)\n",
                scores, countdownOps);
    CHECK(countdownOps > 0);
    std::printf("  %d maps after newMap; %d heroLoses, %d claimTown, %d checkEndGame calls, %d game overs, %d dialogs, "
                "%d not reproduced\n",
                maps0, losses, claims, ends, gameOvers, dialogsShown, refused);
    CHECK(losses > 10 && claims > 10);
    CHECK(ends > 5 && gameOvers > 0 && dialogsShown > 5 && scores > 50);
    CHECK_EQ(bad, 0);
}

// A hacked save's -1 inside a player's hero list (playerData +8, within the count at +1) or town list (+0x40, within
// the count at +0x3e), or a victory town point with no town: the original's inlined getHero / getTown(-1) gives NULL
// and the next read faults (an access violation); ours refuses. On the test maps after newMap: the victory checks
// (the artifact win's campaign and plain loops, the total creatures' hero and town loops, the upgraded town at a point
// without a town, the grail building's town loop), then one changing operation per map: playerDead with the -1 as the
// first hero it deallocates, game::claimGenerator with the -1 in the old or the new owner's town list, or
// game::claimTown with a dwelling of the town's owner and the -1 in that owner's list. The image runs under
// throwcatch::CallGuarded and must fault; ours must refuse. The read-only checks put the lists and the header back.
// ADV-F11a: a last read-only case puts hero id 156 in the local list for the total creatures: the image reads that
// record's army over the game's tail (m_heroAvailability ..) without a fault, ours through map::HeroRecordArmy; the
// results and the header's winner bytes must be equal.
TEST(Diff_VictoryNullListIds) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
    for (const ref::Addr t : {v::kMobilize, v::kHideRoute, v::kHeroLocators})
        patches.push_back(std::make_unique<nmtest::CallPatch>(v::kDeallocate, t, 0, 0x4d3,
                                                              reinterpret_cast<const void*>(&Nop3)));
    patches.push_back(std::make_unique<nmtest::CallPatch>(cs::kTownDeallocate, cs::kTownLocators, 0, 0xb3,
                                                          reinterpret_cast<const void*>(&Nop3)));
    bool patched = session.Ok();
    for (const auto& p : patches) patched = patched && p->Ok();
    if (!patched) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    EntryPatch dialogPatch(v::kNormalDialog, reinterpret_cast<const void*>(&RecordDialog));
    nmtest::Saved<int32_t> gameOver(v::kGameOver), defeatedAll(v::kDefeatedAll), soloPos(v::kSoloPos),
        mp(v::kMpProtocol), localPos(v::kLocalGamePos);
    nmtest::Saved<uint8_t> normalVictory(v::kNormalVictory), inCheck(v::kInCheck), goSolo(v::kGoSolo),
        retreated(v::kRetreated), surrendered(v::kSurrendered);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    h3::game::VictoryContext base;
    base.general = &s.general;
    for (int k = 0; k < 8; ++k) base.playerColors[size_t(k)] = *At<const char*>(uint32_t(v::kColours) + 4 * k);
    for (int k = 0; k < 7; ++k) base.resourceNames[size_t(k)] = s.questTexts.resources[size_t(k)];
    base.emptyPlayerName =
        reinterpret_cast<const char*>(uintptr_t(h3mtest::U32At(At<uint8_t>(v::kGetPlayerName) + 0x5f)));

    NewMapGame game;
    int bad = 0, maps0 = 0, faults = 0;
    std::map<std::string, int> ops;
    const int mapLimit = test::Full() ? 40 : 10;
    for (size_t mi = 0; mi < maps.size() && maps0 < mapLimit && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 6151 + 3));
        uint8_t* hdr = g + h3mtest::a::kMapInfo;
        const auto headerSaved = game.map.header.raw;
        auto set8 = [&](size_t off, int32_t val) {
            game.map.header.raw[off] = uint8_t(val);
            hdr[off] = uint8_t(val);
        };
        auto set32 = [&](size_t off, int32_t val) {
            std::memcpy(game.map.header.raw.data() + off, &val, 4);
            std::memcpy(hdr + off, &val, 4);
        };
        const auto playersSaved = game.players;
        const auto townsSaved = game.playerTowns;
        const auto deadSaved = game.isDead;
        h3::game::EndGameState st;
        for (int p = 0; p < 8; ++p) st.deathCountDown[size_t(p)] = int8_t(nmtest::PlayerAt(g, p)[0x3d]);
        for (int p = 0; p < 8; ++p) st.isLocal[size_t(p)] = nmtest::PlayerAt(g, p)[0xe1];
        // One case: the session, the -1, ours and the image's run.
        auto runCase = [&](int kind, const std::string& opName) {
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.localPlayer = int32_t(r() % 8);
            oc.activePlayer = true;
            h3::game::VictoryContext c = base;
            c.own = &oc;
            c.state = &st;
            std::vector<EndGameDialog> dialogs;
            c.dialogs = &dialogs;
            c.adventureControl = true;
            st.gameOver = 0;
            st.inCheckEndGame = 0;
            const int32_t local = oc.localPlayer;
            PlayerState& ps = game.players[size_t(local)];
            PlayerTowns& pt = game.playerTowns[size_t(local)];
            game.isDead[size_t(local)] = 0;
            std::memcpy(g + v::kIsDead, game.isDead.data(), 8);
            ps.human = 1;
            auto heroMinus = [&](PlayerState& p, bool last) {  // the -1 in a hero list of 1..8 entries
                if (p.heroCount < 1 || p.heroCount > 8) p.heroCount = int8_t(1 + r() % 8);
                for (int k = 0; k < p.heroCount; ++k)
                    if (p.heroes[size_t(k)] < 0 || p.heroes[size_t(k)] >= h3::game::kHeroCount) p.heroes[size_t(k)] = -1;
                p.heroes[last ? size_t(p.heroCount - 1) : r() % size_t(p.heroCount)] = -1;
            };
            auto townMinus = [&](PlayerTowns& t, PlayerState& p) {  // the -1 appended to a town list
                if (t.count < 0 || t.count >= kPlayerTownCapacity - 1) t.count = 0;
                t.towns[size_t(t.count)] = -1;
                ++t.count;
                p.townCount = t.count;
            };
            int ours = 0;
            uint32_t fault = 0;
            uint8_t theirs = 0;
            void* vc = g + v::kVictory;
            auto call = [&](ref::Addr f, void* self) {
                fault = throwcatch::CallGuarded([&] { theirs = ref::CallThis<uint8_t>(f, self); });
            };
            switch (kind) {
            case 0:  // the artifact win in the campaigns' own scenarios
            case 1: {
                if (kind == 0) {
                    game.bigCampaignIndex = r() % 2 ? 7 : 18;
                    game.campaignMapIndex = int8_t(game.bigCampaignIndex == 7 ? 1 : 8 + r() % 2);
                }
                nmtest::Put32(g + v::kCampaignIndex, uint32_t(game.bigCampaignIndex));
                g[v::kCampaignMap] = uint8_t(game.campaignMapIndex);
                set8(0x30, 0);
                set8(0x32, 1);
                set32(0x34, int32_t(r() % h3::game::kArtifactCount));
                heroMinus(ps, false);
                break;
            }
            case 2:  // the total creatures: a hero, or no hero and a town
            case 3:
                set8(0x30, 1);
                set8(0x32, 1);
                set32(0x38, int32_t(r() % 145));
                set32(0x3c, int32_t(r() % 1000));
                if (kind == 2) {
                    heroMinus(ps, false);
                } else {
                    ps.heroCount = 0;
                    townMinus(pt, ps);
                }
                break;
            case 4: {  // the upgraded town at a point without a town
                set8(0x30, 3);
                const int32_t x = int32_t(r() % 3) - 1, y = r() % 2 ? x : int32_t(r() % 300);
                set32(0x48, x);
                set32(0x4c, y);
                set32(0x50, int32_t(r() % 2));
                if (h3::adv::TownIdAt(game, x, y, game.map.header.I32(0x50)) >= 0) return;
                break;
            }
            case 5:  // the grail building in a town list of the local team
                set8(0x30, 4);
                townMinus(pt, ps);
                break;
            case 6:  // playerDead: the -1 the first hero deallocated
                heroMinus(ps, true);
                break;
            case 10: {  // ADV-F11a: hero id 156 in the list - its army read over the game's tail (no fault)
                heroMinus(ps, false);
                for (int k = 0; k < ps.heroCount; ++k)
                    if (ps.heroes[size_t(k)] == -1) ps.heroes[size_t(k)] = 156;
                int32_t types[7], counts[7];
                int32_t creature = int32_t(r() % 145);
                if (h3::map::HeroRecordArmy(game, 156, types, counts) && r() % 4 != 0)
                    for (int k = 0; k < 7; ++k)
                        if (types[k] >= 0) creature = types[k];
                set8(0x30, 1);
                set8(0x32, 1);
                set32(0x38, creature);
                set32(0x3c, r() % 3 == 0 ? int32_t(r() % 1000) : int32_t(r() % 3));
                break;
            }
            default: {  // a claim: a dwelling of an aligned creature, its owner's (or the new owner's) list with the -1
                std::vector<size_t> ds;
                const auto& dw = game.map.map.objects.dwellings;
                for (size_t i = 0; i < dw.size(); ++i) {
                    const int32_t cr = dw[i].creatures[0];
                    if (cr < 0 || size_t(cr) >= s.tables.creatures->size() || (*s.tables.creatures)[size_t(cr)].town < 0)
                        continue;
                    if (game.mapKind == 0 && cr >= 0x70 && cr <= 0x73) continue;
                    ds.push_back(i);
                }
                if (ds.empty()) return;
                const size_t di = ds[r() % ds.size()];
                Dwelling& d = game.map.map.objects.dwellings[di];
                int32_t oldOwner = local, newOwner = int32_t((local + 1 + r() % 7) % 8);
                int32_t town = -1;
                if (kind == 8) {  // claimTown: the town's owner holds the dwelling
                    std::vector<int32_t> owned;
                    for (size_t t = 0; t < game.towns.size(); ++t)
                        if (game.towns[t].owner >= 0 && game.towns[t].owner < 8) owned.push_back(int32_t(t));
                    if (owned.empty()) return;
                    town = owned[r() % owned.size()];
                    oldOwner = game.towns[size_t(town)].owner;
                    newOwner = int32_t((oldOwner + 1 + r() % 7) % 8);
                }
                d.owner = uint8_t(oldOwner);
                ImageVecAt(g, v::kDwellings, di, 0x5c)[0x57] = d.owner;
                const int32_t minus = kind == 9 ? newOwner : oldOwner;  // 9: generator::updateBonus's list
                townMinus(game.playerTowns[size_t(minus)], game.players[size_t(minus)]);
                WritePlayerFields(g, game, st);
                if (kind != 8) {
                    ours = h3::game::ClaimGeneratorInPlay(game, int32_t(di), newOwner, c);
                    fault = throwcatch::CallGuarded([&] {
                        ref::CallThis<void>(v::kClaimGenerator, static_cast<void*>(g), int32_t(di), newOwner);
                    });
                } else {
                    ours = h3::adv::ClaimTown(game, town, newOwner, false, true, oc);
                    fault = throwcatch::CallGuarded(
                        [&] { ref::CallThis<void>(cs::kClaimTown, static_cast<void*>(g), town, newOwner, 0, 1); });
                }
                break;
            }
            }
            if (kind <= 6) {
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = local;
                *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, local)));
                *At<uint8_t>(nmtest::nm::kReplaying) = 0;
                *At<int32_t>(nmtest::nm::kNewMapFlag) = 0;
                *At<int32_t>(nmtest::nm::kNetwork1) = 1;
                *At<int32_t>(nmtest::nm::kNetwork2) = 0;
                *At<int32_t>(v::kGameOver) = 0;
                *At<uint8_t>(v::kInCheck) = 0;
                *At<int32_t>(v::kMpProtocol) = 0;
                game.newMapFlag = false;
                WritePlayerFields(g, game, st);
                switch (kind) {
                case 0:
                case 1:
                    ours = h3::game::CheckForArtifactWin(game, c);
                    call(v::kArtifactWin, vc);
                    break;
                case 2:
                case 3:
                case 10:
                    ours = h3::game::CheckForTotalCreatures(game, c);
                    call(v::kTotalCreatures, vc);
                    break;
                case 4:
                    ours = h3::game::CheckForUpgradedTown(game, c);
                    call(v::kUpgradedTown, vc);
                    break;
                case 5:
                    ours = h3::game::CheckForGrailBuildingWin(game, c);
                    call(v::kGrailWin, vc);
                    break;
                default:
                    ours = h3::game::PlayerDead(game, local, c);
                    fault = throwcatch::CallGuarded([&] { ref::CallFast<void>(v::kPlayerDead, local); });
                    break;
                }
            }
            ++ops[opName];
            faults += fault != 0;
            // The grail building found in a town of the team before the -1 (an earlier teammate's list, or earlier in
            // the local list): both sides win there and the -1 is not read.
            if (kind == 10) {
                if (fault != 0 || ours != int(theirs) || hdr[0x78] != game.map.header.U8(0x78) ||
                    hdr[0x79] != game.map.header.U8(0x79)) {
                    if (bad++ < 10)
                        test::Fail(__FILE__, __LINE__, name + ": " + opName + " player " + std::to_string(local) +
                                                           ": ours " + std::to_string(ours) + ", the image's " +
                                                           std::to_string(theirs) + " (fault " + std::to_string(fault) +
                                                           ")");
                } else if (ours == 1) {
                    ++ops["totalCreatures 156: won"];
                }
            } else if (kind == 5 && ours == 1) {
                ++ops["grailWin: won before the -1"];
                if (fault != 0 || hdr[0x78] != game.map.header.U8(0x78) || hdr[0x79] != game.map.header.U8(0x79)) {
                    if (bad++ < 10)
                        test::Fail(__FILE__, __LINE__, name + ": grailWin player " + std::to_string(local) +
                                                           ": ours won, the image's fault " + std::to_string(fault) +
                                                           " won " + std::to_string(hdr[0x78]) + " winner " +
                                                           std::to_string(hdr[0x79]));
                }
            } else if (ours != kNotReproduced || fault != EXCEPTION_ACCESS_VIOLATION) {
                if (bad++ < 10)
                    test::Fail(__FILE__, __LINE__, name + ": " + opName + " player " + std::to_string(local) + ": ours " +
                                                       std::to_string(ours) + ", the image's fault " +
                                                       std::to_string(fault));
            }
            // The read-only checks: the lists, the header and the campaign back on both sides.
            game.players = playersSaved;
            game.playerTowns = townsSaved;
            game.isDead = deadSaved;
            std::memcpy(g + v::kIsDead, game.isDead.data(), 8);
            game.map.header.raw = headerSaved;
            std::memcpy(hdr, headerSaved.data(), headerSaved.size());
            WritePlayerFields(g, game, st);
        };
        const int32_t campBefore = game.bigCampaignIndex;
        const int8_t campMapBefore = game.campaignMapIndex;
        static const char* kNames[] = {"artifactWin campaign", "artifactWin", "totalCreatures hero",
                                       "totalCreatures town", "upgradedTown", "grailWin", "playerDead",
                                       "claimGenerator", "claimTown", "claimGenerator new owner",
                                       "totalCreatures hero 156"};
        for (const int k : {0, 1, 2, 3, 4, 5, 10}) {
            runCase(k, kNames[k]);
            game.bigCampaignIndex = campBefore;
            game.campaignMapIndex = campMapBefore;
            nmtest::Put32(g + v::kCampaignIndex, uint32_t(campBefore));
            g[v::kCampaignMap] = uint8_t(campMapBefore);
        }
        const int last = 6 + int(maps0 % 4);
        runCase(last, kNames[last]);  // changes the game: the next map's newMap starts over
    }
    for (const auto& e : ops) std::printf("  %-22s %3d cases\n", e.first.c_str(), e.second);
    std::printf("  %d maps after newMap; the image faulted %d times\n", maps0, faults);
    CHECK(maps0 > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace tn {
constexpr ref::Addr kSwapHeroes = {0x5be850, 0};       // thiscall town::swapHeroes()
constexpr ref::Addr kRemoveGarrison = {0x5be790, 0};   // thiscall town::removeGarrisonHero()
constexpr ref::Addr kHire = {0x5c16e0, 0};             // thiscall town::hire(hero*, player)
constexpr ref::Addr kTownPlaceInMap = {0x5c17b0, 0};   // thiscall town::placeInMap(heroId, player, resetFlags)
}  // namespace tn
}  // namespace

// The town's hero arms with a hacked save's -1 where the original's inlined getHero gives NULL and faults right after;
// ours refuses. On the test maps after newMap, for a town: town::placeInMap(-1), removeGarrisonHero and hire of a hero
// record whose own id (+0x1a) is -1, swapHeroes without a visiting hero (the NULL read at once) and, last on the map
// (it changes the game before the fault), without a garrison hero. The image runs under throwcatch::CallGuarded and
// must fault; ours must refuse. The state is put back on both sides between the cases. Last on a map, one run that
// compares the games: hire of a record whose own id names another hero, or (ADV-F11a, every other map) hire of record
// 156, whose id the original reads over the game's tail (m_heroOwner[26..29], set to that hero's id).
TEST(Diff_TownNullHeroIds) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    NewMapGame game;
    int bad = 0, maps0 = 0, faults = 0;
    std::map<std::string, int> cases;
    const int mapLimit = test::Full() ? 40 : 10;
    for (size_t mi = 0; mi < maps.size() && maps0 < mapLimit && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        if (game.towns.empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 3301 + 9));
        // ADV-F11a: every other map hires record 156 (kind 6) instead of a record naming another hero (kind 5).
        for (const int kind : {0, 1, 2, maps0 % 2 ? 5 : 6, 3, 4}) {
            const int32_t t = int32_t(r() % game.towns.size());
            TownState& town = game.towns[size_t(t)];
            const int32_t player = int32_t(r() % 8);
            const int32_t k = int32_t(r() % h3::game::kHeroCount), k2 = int32_t((k + 1 + r() % 150) % h3::game::kHeroCount);
            const TownState townBefore = town;
            const HeroState heroBefore = game.heroes[size_t(k)];
            const PlayerState playerBefore = game.players[size_t(player)];
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.localPlayer = player;
            oc.activePlayer = true;
            oc.checkEndGame = [] { return 0; };
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = player;
            *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, player)));
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            game.newMapFlag = false;
            *At<int32_t>(nmtest::nm::kNewMapFlag) = 0;
            void* it = ImageTown(g, t);
            int ours = 0;
            uint32_t fault = 0;
            const char* what = "";
            switch (kind) {
            case 0:
                what = "placeInMap(-1)";
                ours = h3::adv::PlaceHeroInPlay(game, -1, player, Point(town.x, town.y, town.z), false, oc);
                fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(tn::kTownPlaceInMap, it, -1, player, 0); });
                break;
            case 1:
                what = "removeGarrisonHero, the hero's own id -1";
                town.garrisonHero = k;
                game.heroes[size_t(k)].id = -1;
                nmtest::WriteTown(g, size_t(t), town);
                nmtest::WriteHero(nmtest::HeroAt(g, k), game.heroes[size_t(k)]);
                ours = h3::adv::RemoveGarrisonHero(game, t, oc);
                fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(tn::kRemoveGarrison, it); });
                break;
            case 2: {
                what = "hire, the hero's own id -1";
                game.heroes[size_t(k)].id = -1;
                nmtest::WriteHero(nmtest::HeroAt(g, k), game.heroes[size_t(k)]);
                h3::adv::TownBuyContext buy;
                buy.own = &oc;
                buy.costs = &s.db.buildingCosts;
                h3::adv::HireWorld w;
                w.buy = &buy;
                ours = h3::adv::TownHire(game, t, k, player, w);
                fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void>(tn::kHire, it, static_cast<void*>(nmtest::HeroAt(g, k)), player); });
                break;
            }
            case 5:
            case 6: {
                // A hacked record whose own id names another hero: town::hire places newHero->m_id (the asm), not the
                // record. Both run and the games compare; the game is changed, so this map ends after it.
                // ADV-F11a (6): the record is 156, past the heroes: its id (+0x1a) is m_heroOwner[26..29] of the game's
                // tail (game+0x4df32), set to the other hero's id on both sides.
                const bool tail = kind == 6;
                const int32_t rec = tail ? h3::game::kHeroCount : k;
                what = tail ? "hire, record 156 (its id over the game's tail)" : "hire, the hero's own id names another hero";
                // The id: a hero without an owner, in the player's first tavern slot (the slot hire looks it up by).
                int32_t other = -1;
                for (int j = 0; j < h3::game::kHeroCount && other < 0; ++j) {
                    const int32_t c2 = (k2 + j) % h3::game::kHeroCount;
                    if (c2 != k && game.heroes[size_t(c2)].owner < 0 && game.heroes[size_t(c2)].z < 0 &&
                        (!tail || c2 < 26 || c2 > 29))
                        other = c2;
                }
                if (other < 0) break;
                // (A full hero list: placeInMap's append goes past it - ADV-F10a, not this case's subject.)
                if (tail && game.players[size_t(player)].heroCount >= 8) break;
                if (tail) {
                    constexpr size_t kHeroOwner = 0x4df18, kIdAt = 0x1a;
                    for (size_t j = 0; j < 4; ++j) {
                        const uint8_t b = uint8_t(uint32_t(other) >> (8 * j));
                        game.map.scenario.heroOwner[kIdAt + j] = b;
                        g[kHeroOwner + kIdAt + j] = b;
                    }
                }
                if (!tail) game.heroes[size_t(k)].id = other;
                game.players[size_t(player)].tavernHeroes[0] = other;
                nmtest::Put32(nmtest::PlayerAt(g, player) + 0x28, uint32_t(other));
                if (!tail) nmtest::WriteHero(nmtest::HeroAt(g, k), game.heroes[size_t(k)]);
                PlayerState& p = game.players[size_t(player)];
                p.resources[6] = 100000;
                nmtest::Put32(nmtest::PlayerAt(g, player) + 0x9c + 4 * 6, 100000u);
                town.visitingHero = -1;
                nmtest::WriteTown(g, size_t(t), town);
                h3::adv::TownBuyContext buy;
                buy.own = &oc;
                buy.costs = &s.db.buildingCosts;
                h3::adv::HireWorld w;
                w.buy = &buy;
                ours = h3::adv::TownHire(game, t, rec, player, w);
                ++cases[what];
                if (ours == kNotReproduced) {
                    ++cases["  (refused by ours)"];
                    if (tail && bad++ < 10) test::Fail(__FILE__, __LINE__, name + ": " + what + ": ours refused");
                    break;
                }
                fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void>(tn::kHire, it, static_cast<void*>(nmtest::HeroAt(g, rec)), player); });
                const std::string d = fault ? std::string("the image faults") : run.Compare(false);
                if (!d.empty() && bad++ < 10)
                    test::Fail(__FILE__, __LINE__, name + ": " + what + ", town " + std::to_string(t) + " record " +
                                                       std::to_string(k) + " id " + std::to_string(game.heroes[size_t(k)].id) + ": " + d);
                break;
            }
            default:  // 3: no visiting hero; 4: no garrison hero (the image changes the game before it faults)
                what = kind == 3 ? "swapHeroes, no visiting hero" : "swapHeroes, no garrison hero";
                town.visitingHero = kind == 3 ? -1 : k;
                town.garrisonHero = kind == 3 ? k : -1;
                if (kind == 4) {  // the visitor in the current player's list (findHero), the image's g_currentPlayer
                    PlayerState& p = game.players[size_t(player)];
                    if (p.heroCount < 1 || p.heroCount > 7) p.heroCount = 1;
                    p.heroes[size_t(p.heroCount - 1)] = k;
                    uint8_t* e = nmtest::PlayerAt(g, player);
                    e[1] = uint8_t(p.heroCount);
                    for (int i = 0; i < 8; ++i) nmtest::Put32(e + 8 + 4 * i, uint32_t(p.heroes[size_t(i)]));
                }
                (void)k2;
                nmtest::WriteTown(g, size_t(t), town);
                ours = h3::adv::SwapHeroes(game, t, player, oc);
                fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(tn::kSwapHeroes, it); });
                break;
            }
            if (kind == 5 || kind == 6) break;  // compared above; the game is changed: the next map starts over
            ++cases[what];
            faults += fault != 0;
            if ((ours != kNotReproduced || fault != EXCEPTION_ACCESS_VIOLATION) && bad++ < 10)
                test::Fail(__FILE__, __LINE__, name + ": " + what + ", town " + std::to_string(t) + " hero " +
                                                   std::to_string(k) + ": ours " + std::to_string(ours) +
                                                   ", the image's fault " + std::to_string(fault));
            if (kind == 4) break;  // the game is changed: the next map starts over
            town = townBefore;
            game.heroes[size_t(k)] = heroBefore;
            game.players[size_t(player)] = playerBefore;
            nmtest::WriteTown(g, size_t(t), town);
            nmtest::WriteHero(nmtest::HeroAt(g, k), heroBefore);
            uint8_t* e = nmtest::PlayerAt(g, player);
            for (int i = 0; i < 7; ++i) nmtest::Put32(e + 0x9c + 4 * i, uint32_t(playerBefore.resources[size_t(i)]));
        }
    }
    for (const auto& e : cases) std::printf("  %-40s %3d cases\n", e.first.c_str(), e.second);
    std::printf("  %d maps after newMap; the image faulted %d times\n", maps0, faults);
    CHECK(maps0 > 0);
    CHECK_EQ(bad, 0);
}

// A hacked map whose "capture town" victory points at no town (the editor forces a town there): game::newMap's
// validateVictoryLossConditions GOG 0x4bf780 takes getTown(getTownId(...)) = getTown(-1), NULL, and reads its owner (a
// fault); ours refuses at that step. On the test maps with a capture-town condition (the coordinates' first two
// bytes set to 255) or an upgrade-town one (made a capture-town condition: the type byte changed, its two level bytes
// removed). The condition's bytes are found by the image's read sites (readVictoryCondition GOG 0x4c3200's reads).
// The image's newMap runs under throwcatch::CallGuarded after ours refused and must fault.
TEST(Diff_NewMapNullTown) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* hdr = s.ls->g + h3mtest::a::kMapInfo;
    NewMapGame game;
    int bad = 0, cases = 0, otherRefusals = 0;
    const int limit = test::Full() ? 40 : 8;
    for (size_t mi = 0; mi < maps.size() && cases < limit && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::vector<uint8_t> v = gz.Data();
        std::vector<readsites::ReadAt> log;
        {
            ref::CallThis<void>(h3mtest::a::kHeaderCtor, static_cast<void*>(hdr));
            readsites::LogFile f(v, &log);
            ref::CallThis<int>(h3mtest::a::kHeaderRead, static_cast<void*>(hdr), static_cast<h3::map::MapFile*>(&f), 0);
        }
        size_t i = 1;
        while (i < log.size() && (log[i].site < 0x4c3200 || log[i].site >= 0x4c3598)) ++i;
        if (i >= log.size() || i + 6 >= log.size()) continue;
        const size_t typeAt = log[i - 1].pos;
        const uint8_t type = v[typeAt];
        if (type != 6 && type != 3) continue;
        const size_t x = log[i + 2].pos, y = log[i + 3].pos;
        if (type == 3) {
            v[typeAt] = 6;
            v.erase(v.begin() + std::ptrdiff_t(log[i + 5].pos), v.begin() + std::ptrdiff_t(log[i + 5].pos + 2));
        }
        v[x] = 0xff;
        v[y] = 0xff;
        nmtest::MapRun run(s, session, game, mi, name, v);
        const nmtest::MapRun::Status st = run.Run();
        if (st == nmtest::MapRun::kNotLoaded) continue;
        if (st == nmtest::MapRun::kNotReproduced &&
            std::string(run.ctx.failedStep ? run.ctx.failedStep : "") != "validateVictoryLossConditions") {
            ++otherRefusals;  // refused earlier for another reason: the image is not run
            continue;
        }
        ++cases;
        if (st != nmtest::MapRun::kNotReproduced) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": ours did not refuse (status " + std::to_string(st) + ")");
            continue;
        }
        const uint32_t fault = run.RunImageFaulting();
        if (fault != EXCEPTION_ACCESS_VIOLATION && bad++ < 8)
            test::Fail(__FILE__, __LINE__, name + ": the image's fault " + std::to_string(fault));
    }
    std::printf("  %d maps with a capture-town victory at no town (the image faulted, ours refused); %d refused before "
                "that step\n", cases, otherRefusals);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}

// ADV-F10a: a map whose towns and heroes all belong to one colour (no hack: the editor allows it) makes newMap's
// game::claimTown and hero placement append past the lists - a 49th town writes m_townIds[48..] (the row past the 48
// slots, the placement help), a ninth hero m_heroes[8..] (the tavern heroes, +0x30, the AI type, the puzzle, the town
// count and the town ids) - over the record's next bytes, as playerData::init left them. On the test maps: every town
// object's owner byte and every owned hero's set to the same colour in play (found by the image's read sites: the
// byte after readObject's padding, and after the quest identifier but in RoE), then newMap on both sides; the state,
// and the eight records up to the shipyards' vector, must be equal (MapRun::Compare with its record comparison).
// Then 49..80 towns of that colour: the first town object copied onto a grid of cells (the object count raised);
// a list that reaches the shipyards' vector (+0x8c, a 77th town) is refused by ours before the first change.
TEST(Diff_NewMap_OneColourLists) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    // The image's readers (GOG): readObject (the object header ends with a 5-byte padding read), readTownData,
    // readHeroData.
    constexpr uint32_t kReadObject = 0x502e00, kReadObjectEnd = 0x502e00 + 0x832;
    constexpr uint32_t kReadTown = 0x5019f0, kReadTownEnd = 0x5019f0 + 0x7cc;
    constexpr uint32_t kReadHero = 0x5021c0, kReadHeroEnd = 0x5021c0 + 0x835;
    NewMapGame game;
    int bad = 0, ran = 0, pastLists = 0, pastTowns = 0, pastHeroes = 0, refusedAtShipyards = 0;
    std::map<std::string, int> refused;
    const int limit = test::Full() ? 60 : 16;
    for (size_t mi = 0; mi < maps.size() && ran < limit && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        std::vector<uint8_t> v = gz.Data();
        if (v.size() < 4) continue;
        const uint32_t version = h3mtest::U32At(v.data());
        // The image's reads of this map (a plain load).
        std::vector<readsites::ReadAt> log;
        s.ls->readLog = &log;
        std::string loadDiff;
        const h3mtest::LoadMapStand::Result lr = s.ls->Load(v, mi, uint32_t(mi * 31 + 7), &loadDiff);
        s.ls->readLog = nullptr;
        // That load's DEFs on our side (MapRun releases its own model's and the image's).
        for (h3::res::Def* d : s.ls->ours.map.objects.templateDefs)
            if (d) s.st.cache.Release(d);
        s.ls->ours.map.objects.templateDefs.clear();
        if (lr != h3mtest::LoadMapStand::Result::Same) continue;
        std::vector<size_t> townOwners, heroOwners;
        // A town object followed by another object: its bytes (the 7-byte header x, y, z, typeIndex before the padding
        // read, up to the next object's header) and the object count (the dword before the first object).
        size_t townStart = 0, townEnd = 0, firstObject = 0;
        for (size_t i = 0; i < log.size(); ++i) {
            if (log[i].site < kReadObject || log[i].site >= kReadObjectEnd || log[i].n != 5) continue;
            const size_t data = log[i].pos + 5;
            if (!firstObject) firstObject = log[i].pos - 7;
            bool town = false, hero = false;
            size_t next = 0;
            for (size_t j = i + 1; j < log.size(); ++j) {
                const uint32_t site = log[j].site;
                if (site >= kReadObject && site < kReadObjectEnd && log[j].n == 5) {  // the next object
                    next = log[j].pos - 7;
                    break;
                }
                town = town || (site >= kReadTown && site < kReadTownEnd);
                hero = hero || (site >= kReadHero && site < kReadHeroEnd);
            }
            const size_t owner = data + (version == 0x0e ? 0 : 4);
            if (owner >= v.size()) continue;
            if (town && next > log[i].pos && !townEnd) {
                townStart = log[i].pos - 7;
                townEnd = next;
            }
            if (town) townOwners.push_back(owner);
            if (hero && v[owner] < 8) heroOwners.push_back(owner);  // owned heroes (not prisons, 0xFF)
        }
        if (townOwners.size() + heroOwners.size() < 9) continue;
        // The colour: the first player in play (the slot's human or computer byte).
        h3::map::MapHeader hdr;
        {
            h3::map::MemoryMapFile f(v);
            if (h3::map::ReadMapHeader(f, hdr, s.st.ctx) != 0) continue;
        }
        int colour = -1;
        for (int p = 0; p < 8 && colour < 0; ++p) {
            const size_t at = h3::map::kSlotOffset + h3::map::kSlotSize * size_t(p);
            if (hdr.U8(at) || hdr.U8(at + 1)) colour = p;
        }
        if (colour < 0) continue;
        for (const size_t at : townOwners) v[at] = uint8_t(colour);
        for (const size_t at : heroOwners) v[at] = uint8_t(colour);
        nmtest::MapRun run(s, session, game, mi, name, v);
        const nmtest::MapRun::Status st = run.Run();
        if (st == nmtest::MapRun::kNotLoaded) continue;
        if (st == nmtest::MapRun::kNotReproduced) {
            const std::string step = run.ctx.failedStep ? run.ctx.failedStep : "?";
            ++refused[step];
            std::printf("    %s: ours refused at %s (%zu towns, %zu heroes of colour %d)\n", name.c_str(), step.c_str(),
                        townOwners.size(), heroOwners.size(), colour);
            continue;
        }
        ++ran;
        if (st == nmtest::MapRun::kFaulted) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": the image faulted");
            continue;
        }
        const std::string d = run.Compare(true);
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, name + " (" + std::to_string(townOwners.size()) + " towns, " +
                                               std::to_string(heroOwners.size()) + " heroes of colour " +
                                               std::to_string(colour) + "): " + d);
        if (run.recordWrites > 0) {
            ++pastLists;
            pastHeroes += game.players[size_t(colour)].heroCount > 8;
        }
        std::printf("    %s: %zu towns, %zu heroes of colour %d -> %d towns, %d heroes in the lists (%d record writes)\n",
                    name.c_str(), townOwners.size(), heroOwners.size(), colour,
                    int(game.playerTowns[size_t(colour)].count), int(game.players[size_t(colour)].heroCount),
                    run.recordWrites);
        // 49..80 towns of the colour: the first town object copied (each copy on its own cell), the object count raised.
        // Past 75 the list reaches the shipyards' vector (record +0x8c): ours refuses there, before the first change.
        if (!townEnd || firstObject < 4 || townOwners.size() > 80) continue;
        const int towns = 49 + int(mi % 32);
        const int copies = towns - int(townOwners.size());
        if (copies <= 0) continue;
        std::vector<uint8_t> w(v.begin(), v.begin() + std::ptrdiff_t(townEnd));
        for (int k = 0; k < copies; ++k) {
            const size_t at = w.size();
            w.insert(w.end(), v.begin() + std::ptrdiff_t(townStart), v.begin() + std::ptrdiff_t(townEnd));
            // Each copy on its own cell (the towns are claimed through their cells): a 6 x 3 grid from (5, 2) on the
            // smallest map's 36 x 36 cells.
            w[at] = uint8_t(5 + (k % 5) * 6);
            w[at + 1] = uint8_t(2 + (k / 5) % 11 * 3);
        }
        w.insert(w.end(), v.begin() + std::ptrdiff_t(townEnd), v.end());
        uint32_t objects = h3mtest::U32At(w.data() + firstObject - 4);
        objects += uint32_t(copies);
        std::memcpy(w.data() + firstObject - 4, &objects, 4);
        nmtest::MapRun many(s, session, game, mi, name + " (" + std::to_string(towns) + " towns)", w);
        const nmtest::MapRun::Status ms = many.Run();
        if (ms == nmtest::MapRun::kNotLoaded) continue;
        if (ms == nmtest::MapRun::kNotReproduced) {
            const std::string step = many.ctx.failedStep ? many.ctx.failedStep : "?";
            if (towns > 75) ++refusedAtShipyards;
            else ++refused[step + " (copied towns)"];
            continue;
        }
        if (ms == nmtest::MapRun::kFaulted) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + " (copied towns): the image faulted");
            continue;
        }
        const std::string md = many.Compare(true);
        if (!md.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, name + " (" + std::to_string(towns) + " towns of colour " + std::to_string(colour) + "): " + md);
        int owned = 0;  // (a copy over another object's cells may stay unowned)
        for (const auto& t : game.towns) owned += t.owner == colour;
        pastTowns += owned > h3::map::kPlayerTownCapacity;
        if (owned > 75 && bad++ < 8)
            test::Fail(__FILE__, __LINE__, name + ": " + std::to_string(owned) + " towns: ours ran past the shipyards' vector");
        std::printf("    %s: %d of %zu towns of colour %d -> %d in the list (%d record writes)\n", name.c_str(), owned,
                    game.towns.size(), colour, int(game.playerTowns[size_t(colour)].count), many.recordWrites);
    }
    for (const auto& e : refused) std::printf("    ours refused at %s: %d maps\n", e.first.c_str(), e.second);
    std::printf("  %d maps of one colour ran on both sides; %d appended past a list (%d past the 48 towns, %d past the 8 "
                "heroes)\n", ran, pastLists, pastTowns, pastHeroes);
    std::printf("  %d maps with 76..80 copied towns refused (the shipyards' vector)\n", refusedAtShipyards);
    CHECK(ran > 0);
    CHECK(pastHeroes > 0);
    CHECK(pastTowns > 0);
    CHECK_EQ(bad, 0);
}

// OORR-Q7-17: a hacked map whose town template (object type 98) has a subtype outside 0..8 (the town's type: a
// signed short in the cell; convertObject GOG 0x4c9990 then indexes the 9-entry town / fort / capitol DEF name
// tables, town::initialize the per-type tables). On the test maps with a town template: the template's subtype set to
// 9, 10, 127, 255, -1 and -2305 in turn (found in the decompressed bytes: the DEF name, the masks, then the type
// dword 98). Ours runs newMap first; when ours refuses, the image's newMap runs under throwcatch::CallGuarded: a
// fault there is the accepted case (ours' refusal stands in for the crash); an image that runs through while ours
// refuses is a gap and fails - except for a type byte (the town's m_type is a char) of 9..20 or negative: there
// town initializeBuildings GOG 0x5c08c0 reads g_townEligibleBuildMask[type] (GOG 0x6976f0, int64[9]) past its rows,
// and rows 9..20 are run-time globals (0x697738..0x697797: g_heroScreenArmySlot, g_combatControlNetPos,
// g_combatSurrendered, ... g_curWatchPlayer), row -1 g_puzzlePiecesRemoved; a random name of a negative type
// takes g_randomTownNames[type] (GOG 0x6971a0), whose row -1 is the tail of g_cannedRumours (heap pointers). The
// image's result rests on that state, which the model does not hold: ours' refusal stands (counted). Rows 21..127
// read g_hierarchyMask (computed at start-up) there, but the same type also indexes the other per-type tables past
// their rows - g_dwellingType (initializeArmy), g_eventBuildingIds and s_includedBuildings (initializeBuildings), the
// village / fort / capitol DEF names (convertObject), g_randomTownNames (processOnMapTowns) - and the image faults on
// every one of the 107 rows (FULL-GAPS-15: 107 maps, each row once: 0x5c0a27, 0x5c0b07, 0x5bebb7, 0x4c9b6c,
// 0x4cad10 / 0x4cad19, 0x50c76f), so ours' refusal stands for the crash there and is not exempt: each map also takes
// rows of 21..127 (every row with H3_FULL) and the image must fault where ours refuses. When ours runs through, the
// whole state is compared.
// ORDER-DEP3: that holds in a fresh process only for some rows. Rows 21..48 of s_includedBuildings (GOG 0x6a8bb8,
// int64[9][44]) lie on the image's run-time .data: g_infoText (0x6aa820, the town screen's text, which the UI tests
// leave filled), the town windows' globals, the graphics library's critical sections (g_victorLock3.. from 0x6aade0)
// and the CRT heap's globals; rows 21..53 of g_randomTownNames lie on g_text (0x6973d8) and its neighbours; rows
// 97..99 of g_eventBuildingIds (0x6888c0, int[9][41]) on g_winSetup (0x68c710). In a full run's chain the image ran
// through Barbarian BreakoutA's row 21 (g_infoText's letters as built buildings: a village, no fort, so the village
// DEF name instead of the null fort name it faults on fresh) and a later case crashed in the image's heap. The image
// is not run on those rows (counted); the other rows read only static bytes and the masks the stand computes.
static bool RunTimePastRow(int8_t row) { return (row >= 21 && row <= 53) || (row >= 97 && row <= 99); }

TEST(Diff_NewMapTownSubtypePastTables) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    NewMapGame game;
    static const int32_t kSubtypes[] = {9, 10, 127, 255, -1, -2305};
    int bad = 0, cases = 0, faulted = 0, ranAlike = 0, notLoaded = 0, runTimeState = 0, pastRows = 0, pastRowsFaulted = 0;
    int pastRunTime = 0;
    std::map<std::string, int> refusedAt, faultAt;
    std::set<int32_t> pastRowsSeen;
    const int limit = test::Full() ? 36 : 12;
    // FULL-GAPS-15: the rows 21..127 (g_hierarchyMask for g_townEligibleBuildMask) - each map also takes one of them
    // (three with H3_FULL: every row once over the 36 maps).
    constexpr int32_t kFirstPastRow = 21, kPastRows = 107;
    const int rowsPerMap = test::Full() ? 3 : 1;
    // g_townEligibleBuildMask's rows past the nine that lie on run-time globals (see above), and every negative row.
    constexpr int kFirstRunTimeRow = 9, kLastRunTimeRow = 20;
    int mapsTried = 0;
    for (size_t mi = 0; mi < maps.size() && mapsTried < limit && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        const std::vector<uint8_t>& orig = gz.Data();
        // The first town template: "<name>.def", 6 + 6 bytes of masks, two words, then type 98 and the subtype.
        size_t subtypeAt = 0;
        for (size_t p = 4; p + 0x28 < orig.size() && !subtypeAt; ++p) {
            if (_strnicmp(reinterpret_cast<const char*>(orig.data() + p), ".def", 4) != 0) continue;
            size_t start = p;
            while (start > 0 && start + 16 > p && orig[start - 1] >= 0x20 && orig[start - 1] < 0x7f) --start;
            if (start < 4 || h3mtest::U32At(orig.data() + start - 4) != p + 4 - start) continue;
            const size_t typeAt = p + 4 + 16;
            if (h3mtest::U32At(orig.data() + typeAt) == 98 && h3mtest::U32At(orig.data() + typeAt + 4) < 9)
                subtypeAt = typeAt + 4;
        }
        if (!subtypeAt) continue;
        const int mapCase = mapsTried++;
        std::vector<int32_t> subtypes = {kSubtypes[size_t(mapCase) % std::size(kSubtypes)]};
        for (int k = 0; k < rowsPerMap; ++k)
            subtypes.push_back(kFirstPastRow + (mapCase * (test::Full() ? rowsPerMap : 9) + k) % kPastRows);
        for (const int32_t subtype : subtypes) {
            std::vector<uint8_t> v = orig;
            std::memcpy(v.data() + subtypeAt, &subtype, 4);
            const std::string what = name + " subtype " + std::to_string(subtype);
            nmtest::MapRun run(s, session, game, mi, name, v);
            const nmtest::MapRun::Status st = run.Run();
            if (st == nmtest::MapRun::kNotLoaded) {
                ++notLoaded;
                continue;
            }
            ++cases;
            const int8_t row = int8_t(subtype);
            const bool pastRow = row >= kFirstPastRow;
            if (pastRow) {
                ++pastRows;
                pastRowsSeen.insert(row);
            }
            if (st == nmtest::MapRun::kRan) {
                const std::string d = run.Compare(true);
                if (d.empty()) ++ranAlike;
                else if (bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": " + d);
                continue;
            }
            if (st == nmtest::MapRun::kFaulted) {
                ++faulted;
                continue;
            }
            const std::string step = run.ctx.failedStep ? run.ctx.failedStep : "?";
            ++refusedAt[step];
            if (RunTimePastRow(row)) {
                // ORDER-DEP3: the image is not run - its result there is the process's state (see above); a run
                // through on such bytes builds a town from garbage (the full run then crashed in the image's heap).
                ++pastRunTime;
                continue;
            }
            const uint32_t fault = run.RunImageFaulting();
            if (fault) {
                ++faulted;
                pastRowsFaulted += pastRow;
                char at[32];
                std::snprintf(at, sizeof at, "0x%x", throwcatch::g_faultAt);
                ++faultAt[at];
            } else if (row < 0 || (row >= kFirstRunTimeRow && row <= kLastRunTimeRow)) {
                ++runTimeState;  // the image read run-time state the model does not hold
            } else if (bad++ < 8) {
                test::Fail(__FILE__, __LINE__, what + ": ours refused at " + step + ", the image ran through");
            }
        }
    }
    for (const auto& e : faultAt) std::printf("    the image faulted at %s: %d\n", e.first.c_str(), e.second);
    std::printf("  %d maps with a town template's subtype past the tables: %d ran alike, %d the image faulted (ours "
                "refused), %d not loaded\n",
                cases, ranAlike, faulted, notLoaded);
    for (const auto& e : refusedAt) std::printf("    ours refused at %s: %d\n", e.first.c_str(), e.second);
    std::printf("  %d ran through in the image on run-time state (a type byte 9..20 or negative: g_townEligibleBuildMask "
                "past its rows, g_randomTownNames[-1])\n", runTimeState);
    std::printf("  rows 21..127: %d cases (%zu rows), the image faulted in %d, %d on the image's run-time globals (rows "
                "21..53, 97..99: the image not run)\n",
                pastRows, pastRowsSeen.size(), pastRowsFaulted, pastRunTime);
    CHECK(cases > 0);
    CHECK(pastRows > 0 && pastRowsFaulted > 0);
    CHECK_EQ(bad, 0);
}
