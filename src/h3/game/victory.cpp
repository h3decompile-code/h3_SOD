#include "h3/game/victory.h"
#include "h3/map/game_memory.h"
#include "h3/mod/hd_sod.h"
#include "h3/map/player_record.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "h3/adv/pathfinder.h"

namespace h3::game {

namespace {

using map::kNotReproduced;
using map::MapHeader;
using map::NewMapGame;

// The victory condition's fields (mapInfo offsets).
constexpr size_t kVType = 0x30, kVAllowNormal = 0x31, kVComputer = 0x32, kVArtifact = 0x34, kVCreature = 0x38,
                 kVCreatureCount = 0x3c, kVResource = 0x40, kVResourceAmount = 0x44, kVTownX = 0x48, kVTownY = 0x4c,
                 kVTownZ = 0x50, kVHall = 0x54, kVCastle = 0x55, kVHeroId = 0x64, kVMonsterX = 0x68,
                 kVMonsterY = 0x6c, kVMonsterZ = 0x70, kVDays = 0x74, kVWon = 0x78, kVWinner = 0x79;
// The loss condition's.
constexpr size_t kLType = 0x7c, kLTownX = 0x80, kLTownY = 0x84, kLTownZ = 0x88, kLHeroId = 0x98, kLDays = 0x9c,
                 kLLost = 0x9e, kLLoser = 0x9f;
constexpr size_t kTeams = 0x0d;

using content::Raw;
constexpr int32_t kMonsterObject = Raw(content::ObjectType::Monster),
                  kShipyardObject = Raw(content::ObjectType::Shipyard), kHeroObject = Raw(content::ObjectType::Hero), kTownObject = Raw(content::ObjectType::Town);
constexpr uint16_t kEntrance = 0x1000;
using B = content::BuildingId;
constexpr int kGrailBuilding = Raw(B::Grail);
constexpr int kTownHall = Raw(B::TownHall), kCityHall = Raw(B::CityHall), kCapitol = Raw(B::Capitol),
              kFort = Raw(B::Fort), kCitadel = Raw(B::Citadel), kCastle = Raw(B::Castle);
constexpr int32_t kAirElemental = Raw(content::CreatureId::AirElemental),
                  kWaterElemental = Raw(content::CreatureId::WaterElemental);
// The campaign heroes and artifacts CheckForDefeatedHeroLoss names.
using H = content::HeroId;
constexpr int32_t kLordHaart = Raw(H::LordHaart), kCatherine = Raw(H::Catherine), kGelu = Raw(H::Gelu),
                  kRoland = Raw(H::Roland), kKilgor = Raw(H::Kilgor), kGird = Raw(H::Gird),
                  kGurnisson = Raw(H::Gurnisson), kOris = Raw(H::Oris), kAdrienne = Raw(H::Adrienne),
                  kDracon = Raw(H::Dracon), kSolmyr = Raw(H::Solmyr), kClancy = Raw(H::Clancy),
                  kSandro = Raw(H::Sandro), kThant = Raw(H::Thant), kYog = Raw(H::Yog), kGem = Raw(H::Gem),
                  kCragHack = Raw(H::CragHack);
using A = content::ArtifactId;
constexpr int32_t kOrbOfTheFirmament = Raw(A::OrbOfTheFirmament), kOrbOfDrivingRain = Raw(A::OrbOfDrivingRain),
                  kOrbOfSilt = Raw(A::OrbOfSilt), kOrbOfTempestuousFire = Raw(A::OrbOfTempestuousFire),
                  kOrbOfInhibition = Raw(A::OrbOfInhibition), kSwordOfHellfire = Raw(A::SwordOfHellfire),
                  kAngelicAlliance = Raw(A::AngelicAlliance), kVampiresCowl = Raw(A::VampiresCowl),
                  kDeadMansBoots = Raw(A::DeadMansBoots);
constexpr uint8_t kTavernPool = 0x40, kUnavailable = 0xff;
constexpr int64_t kGameHeroAvailability = 0x4df18;  // m_heroAvailability[156], the offset GameTailByte takes

int8_t Team(const MapHeader& h, int32_t p) { return int8_t(h.U8(kTeams + size_t(p))); }

// The classic game on the facade. The views are handles (model/game.h): a const game gives a view that the rules
// here only read.
model::Game Model(const NewMapGame& g) { return model::GameOf(g); }

// The packed type_point fields: x and y 10 bits, z 4 bits; equal when those bits are.
bool SamePoint(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2) {
    return ((x1 ^ x2) & 0x3ff) == 0 && ((y1 ^ y2) & 0x3ff) == 0 && ((z1 ^ z2) & 0xf) == 0;
}
int32_t Sext(int32_t v, int bits) { return int32_t(uint32_t(v) << (32 - bits)) >> (32 - bits); }

bool HasArtifact(const HeroState& h, int32_t artifact) {
    // Inlined here: hero::hasArtifact GOG 0x4d91b0 (the 19 body slots, then the 64 backpack slots)
    for (const HeroArtifact& a : h.bodyArtifacts)
        if (a.id == artifact) return true;
    for (const HeroArtifact& a : h.backpack)
        if (a.id == artifact) return true;
    return false;
}

// The current player's index (g_currentPlayer): c.currentPlayer, else own->localPlayer.
int32_t CurrentIndex(const VictoryContext& c) { return c.currentPlayer >= 0 ? c.currentPlayer : c.own->localPlayer; }

// The current player (g_currentPlayer): its record, nullptr when there is none (or it is outside 0..7).
map::PlayerState* CurrentPlayer(NewMapGame& g, const VictoryContext& c) {
    const int32_t p = CurrentIndex(c);
    if (!c.own->activePlayer || !Model(g).IsPlayer(p)) return nullptr;
    return &g.players[size_t(p)];
}

// The guard most checks start with: g_currentPlayer set and the local player alive. false: not met; nullopt: the local
// player outside 0..7 (isDead read past the array).
std::optional<bool> LivingCurrent(const NewMapGame& g, const VictoryContext& c) {
    if (!c.own->activePlayer) return false;
    const int32_t local = c.own->localPlayer;
    const model::Game m = Model(g);
    if (!m.IsPlayer(local)) return std::nullopt;
    return !m.PlayerAt(local).IsDead();
}

// isHumanAlly(local) || appliesToComputer: the team of a local player 0..7 that is not negative has a human.
bool HumanAllyOrComputer(const NewMapGame& g, const VictoryContext& c) {
    const MapHeader& h = g.map.header;
    const int32_t local = c.own->localPlayer;
    if (local >= 0) {
        const int32_t team = Team(h, local);
        if (team >= 0 && TeamHasHuman(Model(g), team)) return true;
    }
    return h.U8(kVComputer) != 0;
}

void Win(MapHeader& h, int32_t winner) {
    h.SetU8(kVWinner, uint8_t(winner));
    h.SetU8(kVWon, 1);
}

// The hero of a player's list entry (getHero(-1) is NULL: not reproduced).
const HeroState* ListHero(const NewMapGame& g, int32_t id) {
    if (id < 0 || size_t(id) >= g.heroes.size()) return nullptr;
    return &g.heroes[size_t(id)];
}
// The town of a player's list entry.
TownState* ListTown(NewMapGame& g, int8_t index) {
    if (index < 0 || size_t(index) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(index)];
}
// Slot i of player `player`'s hero / town list read unchecked (a hacked count reads the record's next fields,
// player_record.h): its hero / town; nullptr for unknown memory and for an entry that is no hero / town.
const HeroState* SlotHero(const NewMapGame& g, const map::PlayerState& p, int32_t player, int i) {
    const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, player, i);
    return id ? ListHero(g, *id) : nullptr;
}
TownState* SlotTown(NewMapGame& g, const map::PlayerTowns& pt, int32_t player, int i) {
    const std::optional<int8_t> id = map::PlayerTownAt(pt.towns, player, i);
    return id ? ListTown(g, *id) : nullptr;
}

// The parts of a combination artifact (artraits +0x14): -1 for none; nullopt for an artifact outside the table.
std::optional<int32_t> ComboIndex(const HeroTables& t, int32_t artifact) {
    if (artifact < 0 || size_t(artifact) >= t.artifacts->size()) return std::nullopt;
    const int32_t i = (*t.artifacts)[size_t(artifact)].comboIndex;
    if (i != -1 && (i < 0 || i >= kCombinationArtifactCount)) return std::nullopt;
    return i;
}
bool IsPart(const uint32_t* parts, int a) { return (parts[a >> 5] >> (a & 31)) & 1; }
int PartCount(const uint32_t* parts) {
    int n = 0;
    for (int k = 0; k < 5; ++k)
        for (uint32_t v = parts[k]; v; v &= v - 1) ++n;
    return n;
}
// The hero carries every part (the original's loop stops at the last part found, at the first missing one).
bool CarriesAllParts(const HeroState& h, const uint32_t* parts) {
    int remaining = PartCount(parts);
    for (int i = 0; i < kArtifactCount; ++i) {
        if (!IsPart(parts, i)) continue;
        if (!HasArtifact(h, i)) return false;
        if (--remaining == 0) return true;
    }
    return false;  // no parts (not met by a valid table)
}

// armyGroup::getCreatureTotal.
int32_t CreatureTotal(const int32_t* types, const int32_t* counts, int32_t creature) {
    int32_t n = 0;
    for (int k = 0; k < 7; ++k)
        if (types[k] == creature) n += counts[k];
    return n;
}

map::TownWorld World(NewMapGame& g, const VictoryContext& c) { return adv::PlayTownWorld(g, *c.own); }

bool Reveal(NewMapGame& g, int32_t x, int32_t y, int32_t z, int32_t owner, const VictoryContext& c) {
    map::TownWorld w = World(g, c);
    return map::SetVisibility(x, y, z, owner, 3, false, w);
}

// generator's town bonus loop (game::claimGenerator's inlined removal, generator::updateBonus) for its owner.
int DwellingBonus(NewMapGame& g, const map::Dwelling& d, int32_t delta, const VictoryContext& c) {
    const int8_t owner = int8_t(d.owner);
    if (owner < 0) return 0;
    if (!Model(g).IsPlayer(owner)) return kNotReproduced;
    const int32_t creature = d.creatures[0];
    if (g.mapKind == 0 && creature >= kAirElemental && creature <= kWaterElemental) return 0;
    const std::vector<CreatureInfo>& creatures = *c.own->tables->creatures;
    if (creature < 0 || size_t(creature) >= creatures.size()) return kNotReproduced;
    const int32_t town = creatures[size_t(creature)].town;
    if (town == -1) return 0;
    const map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    // The list up to the count unchecked (player_record.h); the refusal before the first bonus changes.
    if (!map::PlayerTownsReadable(owner, pt.count)) return kNotReproduced;
    for (int i = 0; i < pt.count; ++i) {
        TownState* t = SlotTown(g, pt, owner, i);
        if (!t) return kNotReproduced;
        if (int8_t(t->type) != town) continue;
        if (t->type > 8) return kNotReproduced;
        ChangeGeneratorBonus(*t, creature, delta);
    }
    return 0;
}

// hero::obscureCell after restoreCell: the hero back on its cell (the position's other bits kept).
bool ObscureHeroCell(NewMapGame& g, HeroState& h) {
    // Inlined here: type_obscuring_object::obscureCell GOG 0x4d75d0 (HERO and the hero's id at its location)
    if (h.isVisible) return true;
    map::MapBody& body = g.map.map.body;
    if (mod::HdCellOutside(h.x, h.y, h.z, body)) return true;  // HD.SoD's guard 0x4d7840
    const uint32_t p = (h.mixedPosition & ~0x3c0f03ffu) | (uint32_t(h.x) & 0x3ff) | (uint32_t(h.y) & 0x3ff) << 16 |
                       (uint32_t(h.z) & 0xf) << 26;
    const int32_t x = Sext(int32_t(p & 0x3ff), 10), y = Sext(int32_t(p >> 16 & 0x3ff), 10), z = Sext(int32_t(p >> 26 & 0xf), 4);
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return false;
    h.mixedPosition = p;
    map::MapCell& cell = body.cells[size_t(index)];
    h.isVisible = 1;
    h.objectTypeUnder = cell.objectType;
    h.objectBelowFlag = uint8_t((h.objectBelowFlag & ~1u) | ((cell.flags >> 12) & 1));
    h.objectBelowSetup = cell.setup;
    cell.flags |= kEntrance;
    cell.objectType = kHeroObject;
    cell.setup = uint32_t(h.id);
    if (h.objectTypeUnder == kTownObject && (h.objectBelowFlag & 1)) {
        const int32_t town = int32_t(h.objectBelowSetup);
        if (town < 0 || size_t(town) >= g.towns.size()) return false;
        g.towns[size_t(town)].visitingHero = h.id;
    }
    return true;
}

const std::string* Text(const VictoryContext& c, size_t i) {
    if (!c.general || i >= c.general->size()) return nullptr;
    return &(*c.general)[i];
}

// The conversions of a printf format ("%%" not counted): a text with more than its call passes makes the original read
// the stack past its arguments (the Russian LOD's remote victory texts name a second %s) - not reproduced.
int Conversions(const std::string& format) {
    int n = 0;
    for (size_t i = 0; i + 1 < format.size(); ++i)
        if (format[i] == '%') {
            if (format[i + 1] == '%') ++i;
            else ++n;
        }
    return n;
}

template <class... A>
std::string Format(const std::string& format, A... args) {
    char buf[4096];
    std::snprintf(buf, sizeof buf, format.c_str(), args...);
    return buf;
}

void Dialog(const VictoryContext& c, const std::string& text, std::initializer_list<int32_t> args) {
    if (!c.dialogs) return;
    EndGameDialog d;
    d.text = text;
    size_t k = 0;
    for (const int32_t a : args) d.args[k++] = a;
    c.dialogs->push_back(d);
    if (c.show) c.show(d);
}
// normalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0): the end-of-game messages.
void EndDialog(const VictoryContext& c, const std::string& text) {
    Dialog(c, text, {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0});
}

std::string HeroName(const HeroState& h) { return HeroNameText(h); }

// --- the network's messages (g_remoteOn) ---

// A CNetMsg header (CNetMsg::CNetMsg GOG 0x4f2930: from -1, no DirectPlay id, the subtype and size, not compressed)
// followed by the payload's room.
std::vector<uint8_t> NetMessage(int32_t subType, uint32_t size) {
    std::vector<uint8_t> m(size, 0);
    const int32_t header[5] = {-1, 0, subType, int32_t(size), 0};
    std::memcpy(m.data(), header, sizeof header);
    return m;
}
void Put32(std::vector<uint8_t>& m, size_t at, int32_t v) { std::memcpy(m.data() + at, &v, 4); }
// sendMapChange GOG 0x482390 of a claim (CMCClaim*: the object at +0x14 - a signed char for a mine -, the new owner
// at +0x18; 0x1c bytes).
void SendClaim(VictoryContext& c, int32_t subType, int32_t object, int32_t owner) {
    if (!c.own->sendMapChange) return;
    std::vector<uint8_t> m = NetMessage(subType, 0x1c);
    Put32(m, 0x14, object);
    Put32(m, 0x18, owner);
    c.own->sendMapChange(m);
}
constexpr int32_t kRsClaimMine = 0x41c, kRsClaimGenerator = 0x41e, kRsClaimGarrison = 0x41f, kRsClaimShipyard = 0x420;
constexpr int32_t kRsPlayerWon = 1019, kRsPlayerLost = 1020, kRsDeadPlayer = 0x425, kRsNormalWin = 1078;
constexpr int32_t kToAll = 0x7f;  // NET_MESSAGE_RECIPIENT_ALL

// sendPlayerWon (kb.cpp, inlined at each displayVCWinLoss site): CPlayerWonMsg (0x64: the winner at +0x14, the map's
// victory condition at +0x18) to every player, the game over.
void SendPlayerWon(NewMapGame& g, VictoryContext& c) {
    // Inlined here: VictoryConditionStruct::VictoryConditionStruct GOG 0x4bc340 (CPlayerWonMsg's member, default-built, then the map's condition copied over it)
    if (!c.remoteOn) return;
    const MapHeader& h = g.map.header;
    std::vector<uint8_t> m = NetMessage(kRsPlayerWon, 0x64);
    Put32(m, 0x14, int8_t(h.U8(kVWinner)));
    for (size_t i = 0; i < 0x4c; ++i) m[0x18 + i] = h.U8(kVType + i);
    if (c.net.transmit) c.net.transmit(m, kToAll);
    c.state->gameOver = 1;
}
// sendPlayerLost (kb.cpp, inlined at each displayLCWinLoss site): CPlayerLostMsg (0x3c: the loser at +0x14, the loss
// condition at +0x18) to every player, the game over.
void SendPlayerLost(NewMapGame& g, VictoryContext& c) {
    if (!c.remoteOn) return;
    const MapHeader& h = g.map.header;
    std::vector<uint8_t> m = NetMessage(kRsPlayerLost, 0x3c);
    Put32(m, 0x14, int8_t(h.U8(kLLoser)));
    for (size_t i = 0; i < 0x24; ++i) m[0x18 + i] = h.U8(kLType + i);
    if (c.net.transmit) c.net.transmit(m, kToAll);
    c.state->gameOver = 1;
}

// getArmyName(type, count): "" outside 0..g_creatureTypeLast; nullopt for a type inside it past the table.
std::optional<std::string> ArmyName(int32_t type, int32_t count, const VictoryContext& c) {
    const std::vector<CreatureInfo>& creatures = *c.own->tables->creatures;
    if (type < 0 || type > c.lastCreatureType) return std::string();
    if (size_t(type) >= creatures.size()) return std::nullopt;
    return count == 1 ? creatures[size_t(type)].nameSingular : creatures[size_t(type)].namePlural;
}

// displayVCWinLoss GOG 0x4f15e0 (victory, gameWon, gameLost, remoteCheck): the met victory condition's result for the
// local side and its message. remoteCheck (the network's CPlayerWonMsg handler): a remote winner's texts (its name, its
// team's names) and no CPlayerWonMsg sent. true: a result.
std::optional<bool> DisplayVictory(NewMapGame& g, int32_t& won, int32_t& lost, VictoryContext& c, bool remoteCheck) {
    MapHeader& h = g.map.header;
    const int8_t type = int8_t(h.U8(kVType));
    if (type < kVictoryArtifact || type > kVictorySurvive || !h.U8(kVWon)) return won || lost;
    const int32_t winner = int8_t(h.U8(kVWinner));
    auto side = [&] {
        if (OnSameTeam(g, LocalPlayerGamePos(g, c), winner)) won = 1;
        else lost = 1;
    };
    auto pick = [&](size_t local, size_t enemy) -> const std::string* { return Text(c, won ? local : enemy); };
    // The remote arms: the allied winner's text with its name; the enemy's with its team's names (getTeamNames: the
    // team text for several players, the player text for one; both read the names it wrote).
    std::string names;
    auto teamText = [&](size_t team, size_t player) -> const std::string* {
        const bool many = TeamNames(g, winner, c, names);
        return Text(c, many ? team : player);
    };
    std::string text;
    switch (type) {
    case kVictoryArtifact: {
        side();
        const bool camp = g.campaign;  // g_inCampaign
        if (camp && g.bigCampaignIndex == 7 && g.campaignMapIndex == 1) {
            const std::string* t = Text(c, 714);
            if (!t) return std::nullopt;
            text = *t;
        } else if (camp && g.bigCampaignIndex == 18 && g.campaignMapIndex == 8) {
            const std::string* t = Text(c, 764);
            if (!t) return std::nullopt;
            text = *t;
        } else if (camp && g.bigCampaignIndex == 18 && g.campaignMapIndex == 9) {
            const std::string* t = Text(c, 738);
            if (!t) return std::nullopt;
            text = *t;
        } else {
            const int32_t a = h.I32(kVArtifact);
            const bool artifactOk = a >= 0 && size_t(a) < c.own->tables->artifacts->size();
            if (won && remoteCheck) {
                const std::string name = GetPlayerName(g, winner, c);
                const std::string* t = Text(c, 638);
                if (!t || !artifactOk || Conversions(*t) > 2) return std::nullopt;
                text = Format(*t, name.c_str(), (*c.own->tables->artifacts)[size_t(a)].name.c_str());
            } else if (!won && remoteCheck) {
                const std::string* t = teamText(633, 632);
                if (!t || !artifactOk || Conversions(*t) > 2) return std::nullopt;
                text = Format(*t, names.c_str(), (*c.own->tables->artifacts)[size_t(a)].name.c_str());
            } else {
                if (!artifactOk) return std::nullopt;
                const std::string* t = pick(281, 282);
                if (!t) return std::nullopt;
                text = Format(*t, (*c.own->tables->artifacts)[size_t(a)].name.c_str());
            }
        }
        break;
    }
    case kVictoryCreatures: {
        side();
        const int32_t n = h.I32(kVCreatureCount);
        if (!won && remoteCheck) {
            const std::string* t = teamText(635, 634);
            if (!t || Conversions(*t) > 3) return std::nullopt;
            const std::optional<std::string> army = ArmyName(h.I32(kVCreature), n, c);
            if (!army) return std::nullopt;
            text = Format(*t, names.c_str(), n, army->c_str());
            break;
        }
        const std::string* t = pick(277, 278);
        if (!t) return std::nullopt;
        const std::optional<std::string> army = ArmyName(h.I32(kVCreature), n, c);
        if (!army) return std::nullopt;
        text = Format(*t, n, army->c_str());
        break;
    }
    case kVictoryResources: {
        side();
        const int32_t r = h.I32(kVResource);
        if (!won && remoteCheck) {
            const std::string* t = teamText(637, 636);
            if (!t || r < 0 || r >= 7 || Conversions(*t) > 3) return std::nullopt;
            text = Format(*t, names.c_str(), h.I32(kVResourceAmount), c.resourceNames[size_t(r)].c_str());
            break;
        }
        const std::string* t = pick(279, 280);
        if (!t || r < 0 || r >= 7) return std::nullopt;
        text = Format(*t, h.I32(kVResourceAmount), c.resourceNames[size_t(r)].c_str());
        break;
    }
    case kVictoryUpgradeTown:
    case kVictoryGrail:
    case kVictoryDefeatMonster:
    case kVictoryFlagDwellings:
    case kVictoryFlagMines:
    case kVictoryTransportArtifact: {
        side();
        static constexpr size_t kTexts[][2] = {{283, 284}, {285, 286}, {0, 0}, {0, 0}, {287, 288}, {289, 290},
                                               {291, 292}, {293, 294}};
        // The remote texts: the allied winner's (none for the dwellings and the mines: the local text), the enemy
        // team's and the enemy player's.
        static constexpr size_t kAllied[] = {639, 642, 0, 0, 645, 0, 0, 652};
        static constexpr size_t kRemote[][2] = {{641, 640}, {644, 643}, {0, 0}, {0, 0}, {647, 646}, {649, 648},
                                                {651, 650}, {654, 653}};
        const size_t k = size_t(type) - kVictoryUpgradeTown;
        if (remoteCheck && won && kAllied[k]) {
            const std::string name = GetPlayerName(g, winner, c);
            const std::string* t = Text(c, kAllied[k]);
            if (!t || Conversions(*t) > 1) return std::nullopt;
            text = Format(*t, name.c_str());
        } else if (remoteCheck && !won) {
            const std::string* t = teamText(kRemote[k][0], kRemote[k][1]);
            if (!t || Conversions(*t) > 1) return std::nullopt;
            text = Format(*t, names.c_str());
        } else {
            const std::string* t = pick(kTexts[k][0], kTexts[k][1]);
            if (!t) return std::nullopt;
            text = *t;
        }
        break;
    }
    case kVictoryDefeatHero: {
        if (!OnSameTeam(g, LocalPlayerGamePos(g, c), winner)) return won || lost;
        won = 1;
        const std::string* t = Text(c, 253);
        const HeroState* hero = ListHero(g, h.I32(kVHeroId));
        if (!t || !hero) return std::nullopt;
        if (!remoteCheck) SendPlayerWon(g, c);
        EndDialog(c, Format(*t, HeroName(*hero).c_str()));
        return true;
    }
    case kVictoryCaptureTown: {
        side();
        const int32_t id = adv::TownIdAt(g, h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ));
        const std::string* t = pick(250, 251);
        if (!t || id < 0) return std::nullopt;
        text = Format(*t, g.towns[size_t(id)].name.c_str());
        break;
    }
    case kVictoryAllMonsters:
        won = 1;
        EndDialog(c, c.allMonstersText);
        return true;
    case kVictorySurvive:
        won = 1;
        EndDialog(c, c.survivedText);
        return true;
    default:
        return won || lost;
    }
    if (!remoteCheck) SendPlayerWon(g, c);
    EndDialog(c, text);
    return won || lost;
}

// displayLCWinLoss GOG 0x4f2960 (loss, gameWon, gameLost, remoteCheck): remoteCheck sets the game over instead of
// sending CPlayerLostMsg.
std::optional<bool> DisplayLoss(NewMapGame& g, int32_t& won, int32_t& lost, VictoryContext& c, bool remoteCheck) {
    MapHeader& h = g.map.header;
    const int32_t localPos = LocalPlayerGamePos(g, c);
    const int32_t loser = int8_t(h.U8(kLLoser));
    auto sendLost = [&] {
        if (remoteCheck)
            c.state->gameOver = 1;
        else
            SendPlayerLost(g, c);
    };
    switch (int8_t(h.U8(kLType))) {
    case kLossTown:
        if (h.U8(kLLost) && OnSameTeam(g, localPos, loser)) {
            lost = 1;
            const int32_t id = adv::TownIdAt(g, h.I32(kLTownX), h.I32(kLTownY), h.I32(kLTownZ));
            const std::string* t = Text(c, 252);
            if (!t || id < 0) return std::nullopt;
            const std::string text = Format(*t, g.towns[size_t(id)].name.c_str());
            sendLost();
            EndDialog(c, text);
        }
        break;
    case kLossHero:
        if (h.U8(kLLost) && OnSameTeam(g, localPos, loser)) {
            lost = 1;
            const HeroState* hero = ListHero(g, h.I32(kLHeroId));
            if (!hero) return std::nullopt;
            std::string text;
            if (localPos == loser) {
                const std::string* t = Text(c, 254);
                if (!t) return std::nullopt;
                text = Format(*t, HeroName(*hero).c_str());
                sendLost();
                EndDialog(c, text);
            } else {
                const std::string name = GetPlayerName(g, loser, c);
                const std::string* t = Text(c, 671);
                if (!t) return std::nullopt;
                text = Format(*t, name.c_str(), HeroName(*hero).c_str());
                sendLost();
                EndDialog(c, text);
            }
        }
        break;
    case kLossTime:
        if (h.U8(kLLost)) {
            sendLost();
            lost = 1;
            const std::string* t = Text(c, 255);
            if (!t) return std::nullopt;
            EndDialog(c, *t);
        }
        break;
    default:
        break;
    }
    return won || lost;
}

}  // namespace

std::optional<bool> DisplayWinLoss(NewMapGame& g, bool victory, int32_t& won, int32_t& lost, VictoryContext& c,
                                   bool remoteCheck) {
    return victory ? DisplayVictory(g, won, lost, c, remoteCheck) : DisplayLoss(g, won, lost, c, remoteCheck);
}

// --- the victory conditions ---

bool AppliesToPlayer(const NewMapGame& g, int32_t player) {
    const MapHeader& h = g.map.header;
    if (h.U8(kVComputer)) return true;
    const int32_t team = player >= 0 ? Team(h, player) : player;
    if (team < 0) return false;
    return TeamHasHuman(Model(g), team);
}

int CheckForArtifactWin(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    const HeroTables& t = *c.own->tables;
    const int32_t camp = g.bigCampaignIndex, map = g.campaignMapIndex;
    if ((camp == 7 && map == 1) || (camp == 18 && (map == 8 || map == 9))) {
        const map::PlayerState* p = CurrentPlayer(g, c);
        if (!p) return kNotReproduced;  // g_currentPlayer->isHuman() through NULL
        // Inlined here: playerData::isHuman GOG 0x4bada0
        if (!p->human) return 0;
        std::vector<int32_t> pieces;
        if (camp == 7) pieces = {0x0b, 0x11, 0x1d};       // Sword of Hellfire, Shield of the Damned, Breastplate of Brimstone
        else if (map == 8) pieces = {0x21, 0x20, 0x24};  // Celestial Necklace of Bliss, Sandals of the Saint, Helm of
                                                          // Heavenly Enlightenment
        else pieces = {0x23, 0x1f, 0x22};                 // Sword of Judgement, Armor of Wonder, Lion's Shield of Courage
        for (int i = 0; i < p->heroCount; ++i) {
            const HeroState* hero = SlotHero(g, *p, CurrentIndex(c), i);
            if (!hero) return kNotReproduced;
            for (auto it = pieces.begin(); it != pieces.end();) {
                if (HasArtifact(*hero, *it)) it = pieces.erase(it);
                else ++it;
            }
            if (pieces.empty()) {
                Win(h, c.own->localPlayer);
                return 1;
            }
        }
        return 0;
    }
    if (int8_t(h.U8(kVType)) != kVictoryArtifact) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive) return 0;
    const int32_t local = c.own->localPlayer;
    const int32_t team = Team(h, local);
    const bool human = team >= 0 && TeamHasHuman(Model(g), team);
    if (!human && !h.U8(kVComputer)) return 0;
    const map::PlayerState& p = *CurrentPlayer(g, c);
    const int32_t artifact = h.I32(kVArtifact);
    for (int i = 0; i < p.heroCount; ++i) {
        const HeroState* hero = SlotHero(g, p, CurrentIndex(c), i);
        if (!hero) return kNotReproduced;
        if (HasArtifact(*hero, artifact)) {
            Win(h, local);
            return 1;
        }
    }
    const std::optional<int32_t> combo = ComboIndex(t, artifact);
    if (!combo) return kNotReproduced;
    if (*combo == -1) return 0;
    const uint32_t* parts = t.combinations[size_t(*combo)].parts;
    for (int i = 0; i < p.heroCount; ++i) {
        const HeroState* hero = SlotHero(g, p, CurrentIndex(c), i);
        if (!hero) return kNotReproduced;
        if (CarriesAllParts(*hero, parts)) {
            Win(h, local);
            return 1;
        }
    }
    return 0;
}

int CheckForTotalCreatures(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryCreatures) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    const map::PlayerState& p = *CurrentPlayer(g, c);
    const int32_t creature = h.I32(kVCreature);
    int32_t total = 0;
    for (int i = 0; i < p.heroCount; ++i) {
        // ADV-F11a: an id past the 156 records reads the game's tail (map::HeroRecordArmy); -1 is NULL.
        const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, CurrentIndex(c), i);
        int32_t types[kArmySlotCount], counts[kArmySlotCount];
        if (!id || !map::HeroRecordArmy(g, *id, types, counts)) return kNotReproduced;
        total += CreatureTotal(types, counts, creature);
    }
    const map::PlayerTowns& pt = g.playerTowns[size_t(CurrentIndex(c))];
    for (int i = 0; i < pt.count; ++i) {
        const TownState* t = SlotTown(g, pt, CurrentIndex(c), i);
        if (!t) return kNotReproduced;
        if (t->garrisonHero >= 0) {  // town::getArmy: the garrison hero's
        // Inlined here: town::getArmy GOG 0x5c1460
            int32_t types[kArmySlotCount], counts[kArmySlotCount];
            if (!map::HeroRecordArmy(g, t->garrisonHero, types, counts)) return kNotReproduced;
            total += CreatureTotal(types, counts, creature);
        } else {
            total += CreatureTotal(t->garrisonTypes, t->garrisonCounts, creature);
        }
    }
    if (total < h.I32(kVCreatureCount)) return 0;
    Win(h, c.own->localPlayer);
    return 1;
}

int CheckForTotalResources(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryResources) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    const int32_t r = h.I32(kVResource);
    int32_t have = 0;
    if (r >= 0 && r < int32_t(kResourceCount)) {
        have = CurrentPlayer(g, c)->resources[size_t(r)];
    } else {
        // GF-VIC-05: m_resources[r] (playerData +0x9c) read unchecked: the record's other fields (7..10 the visit
        // flags, 11 the dpid, ...), past it the next players' records; the shipyards' vector and the memory outside
        // the eight records are refused.
        const std::optional<int32_t> v =
            map::PlayerRecordDword(CurrentIndex(c), int64_t(map::kRecordResources) + int64_t(sizeof(int32_t)) * r);
        if (!v) return kNotReproduced;
        have = *v;
    }
    if (have < h.I32(kVResourceAmount)) return 0;
    Win(h, c.own->localPlayer);
    return 1;
}

int CheckForUpgradedTown(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryUpgradeTown) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive) return 0;
    const int32_t id = adv::TownIdAt(g, h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ));
    if (id < 0) return kNotReproduced;  // getTown(-1)
    const TownState& t = g.towns[size_t(id)];
    if (t.owner == -1) return 0;
    auto has = [&t](int b) { return (t.builtIncluded & BuildingBit(b)) != 0; };
    bool hall = false, fort = false;
    switch (int8_t(h.U8(kVHall))) {
    case 0: hall = has(kTownHall); break;
    case 1: hall = has(kCityHall); break;
    case 2: hall = has(kCapitol); break;
    default: break;
    }
    switch (int8_t(h.U8(kVCastle))) {
    case 0: fort = has(kFort); break;
    case 1: fort = has(kCitadel); break;
    case 2: fort = has(kCastle); break;
    default: break;
    }
    if (!hall || !fort) return 0;
    Win(h, t.owner);
    return 1;
}

int CheckForGrailBuildingWin(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryGrail) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive) return 0;
    const model::Game m = Model(g);
    for (const model::Player pl : m.Players()) {
        if (!OnSameTeam(m, pl.Index(), c.own->localPlayer)) continue;
        for (int i = 0; i < pl.TownCount(); ++i) {
            const std::optional<int32_t> entry = pl.TownAt(i);
            if (!entry) return kNotReproduced;  // past the 48 slots (the original reads playerData's next fields)
            const TownState* t = ListTown(g, int8_t(*entry));
            if (!t) return kNotReproduced;
            if (IsGrailTarget(g, *t) && (t->builtIncluded & BuildingBit(kGrailBuilding))) {
                Win(h, t->owner);
                return 1;
            }
        }
    }
    return 0;
}

int CheckForHeroDefeatWin(NewMapGame& g, int32_t winningPlayer, int32_t loser, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryDefeatHero || loser < 0) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive) return 0;
    if (size_t(loser) >= g.heroes.size()) return kNotReproduced;
    if (g.heroes[size_t(loser)].id != h.I32(kVHeroId)) return 0;
    Win(h, winningPlayer);
    return 1;
}

std::optional<bool> HeroDefeatReadsLoser(const NewMapGame& g, const VictoryContext& c) {
    if (int8_t(g.map.header.U8(kVType)) != kVictoryDefeatHero) return false;
    return LivingCurrent(g, c);
}

bool IsGrailTarget(const NewMapGame& g, const TownState& t) {
    const MapHeader& h = g.map.header;
    const int32_t x = h.I32(kVTownX), y = h.I32(kVTownY), z = h.I32(kVTownZ);
    return SamePoint(t.x, t.y, t.z & 0xf, x, y, z) || SamePoint(-1, -1, -1, x, y, z);
}

bool IsTownCaptureTarget(const NewMapGame& g, const TownState& t) {
    const MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryCaptureTown) return false;
    return int8_t(t.number) == adv::TownIdAt(g, h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ));
}

int CheckForTownCaptureWin(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryCaptureTown) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    const int32_t id = adv::TownIdAt(g, h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ));
    if (id < 0) return 0;
    Win(h, g.towns[size_t(id)].owner);
    return 1;
}

int CheckForDefeatedMonsterWin(NewMapGame& g, int32_t hero, int32_t x, int32_t y, int32_t z,
                               const VictoryContext& c) {
    MapHeader& h = g.map.header;
    const int8_t type = int8_t(h.U8(kVType));
    if (type == kVictoryAllMonsters) {
        const map::MapBody& body = g.map.map.body;
        const int levels = body.underground + 1;
        for (int lz = 0; lz < levels; ++lz)
            for (int ly = 0; ly < g.map.scenario.mapHeight; ++ly)
                for (int lx = 0; lx < g.map.scenario.mapWidth; ++lx) {
                    const int64_t index = (int64_t(lz) * body.size + ly) * body.size + lx;
                    if (index < 0 || uint64_t(index) >= body.cells.size()) return kNotReproduced;
                    const map::MapCell& cell = body.cells[size_t(index)];
                    if ((cell.flags & kEntrance) && cell.objectType == kMonsterObject && !SamePoint(lx, ly, lz, x, y, z))
                        return 0;
                }
        h.SetU8(kVWon, 1);
        return 1;
    }
    if (type != kVictoryDefeatMonster) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive) return 0;
    if (!SamePoint(h.I32(kVMonsterX), h.I32(kVMonsterY), h.I32(kVMonsterZ), x, y, z)) return 0;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    Win(h, g.heroes[size_t(hero)].owner);
    return 1;
}

int CheckForFlaggedGeneratorWin(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryFlagDwellings) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    for (const map::Dwelling& d : g.map.map.objects.dwellings)
        if (!OnSameTeam(g, int8_t(d.owner), c.own->localPlayer)) return 0;
    Win(h, c.own->localPlayer);
    return 1;
}

int CheckForFlaggedMineWin(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryFlagMines) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    for (const map::Mine& m : g.map.map.objects.mines)
        if (!OnSameTeam(g, int8_t(m.owner), c.own->localPlayer)) return 0;
    Win(h, c.own->localPlayer);
    return 1;
}

int CheckForTimeSurvival(NewMapGame& g) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictorySurvive) return 0;
    const int16_t weeks = int16_t(g.date.month * 4 + g.date.week - 5);
    const int16_t days = int16_t(weeks * 7 + g.date.day);
    if (days <= h.I32(kVDays)) return 0;
    h.SetU8(kVWon, 1);
    return 1;
}

int CheckForArtifactTransportWin(NewMapGame& g, int32_t hero, int32_t x, int32_t y, int32_t z,
                                 const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kVType)) != kVictoryTransportArtifact) return 0;
    const std::optional<bool> alive = LivingCurrent(g, c);
    if (!alive) return kNotReproduced;
    if (!*alive || !HumanAllyOrComputer(g, c)) return 0;
    if (!SamePoint(h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ), x, y, z)) return 0;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    const HeroState& carrier = g.heroes[size_t(hero)];
    const int32_t artifact = h.I32(kVArtifact);
    if (HasArtifact(carrier, artifact)) {
        Win(h, carrier.owner);
        return 1;
    }
    const std::optional<int32_t> combo = ComboIndex(*c.own->tables, artifact);
    if (!combo) return kNotReproduced;
    if (*combo == -1) return 0;
    if (!CarriesAllParts(carrier, c.own->tables->combinations[size_t(*combo)].parts)) return 0;
    Win(h, c.own->localPlayer);
    return 1;
}

// --- the loss conditions ---

bool CheckForDefeatedHeroLoss(const NewMapGame& g, const HeroState& h, const HeroTables& t) {
    if (g.campaign) {
        const int32_t map = g.campaignMapIndex, id = h.id;
        auto any = [id](std::initializer_list<int32_t> ids) {
            for (const int32_t i : ids)
                if (id == i) return true;
            return false;
        };
        switch (g.bigCampaignIndex) {
        case 3:
            if (map == 2 && (id == kLordHaart || h.picture == kCatherine)) return true;
            break;
        case 7:
            if ((map == 6 || map == 7) && any({kGelu, kRoland, kCatherine})) return true;
            break;
        case 10:
            if (id == kKilgor) return true;
            if ((map == 1 || map == 2) && any({kGird, kGurnisson, kOris})) return true;
            break;
        case 12:
            if (id == kAdrienne) return true;
            break;
        case 9:
            if (id == kDracon) return true;
            break;
        case 14:
            if (id == kSolmyr) return true;
            if (map == 2)
                for (const int32_t a : {kOrbOfTheFirmament, kOrbOfDrivingRain, kOrbOfSilt, kOrbOfTempestuousFire,
                                        kOrbOfInhibition, kSwordOfHellfire})
                    if (HasArtifact(h, a)) return true;
            if (map == 2 || map == 3 || map == 4) {
                if (HasArtifact(h, kAngelicAlliance)) return true;
                const uint32_t* parts = t.combinations[0].parts;
                for (int32_t a = 0; a < kArtifactCount; ++a)
                    if (IsPart(parts, a) && HasArtifact(h, a)) return true;
            }
            break;
        case 15:
            if (map == 1 && id == kClancy) return true;
            if (map == 2 && (id == kClancy || HasArtifact(h, kVampiresCowl))) return true;
            if (map == 3 && (id == kClancy || HasArtifact(h, kDeadMansBoots))) return true;
            break;
        case 17:
            if ((map == 2 || map == 3) && any({kSandro, kThant})) return true;
            break;
        case 18:
            if (map == 4 && id == kYog) return true;
            if (map == 5 && id == kGelu) return true;
            if (map == 8 && any({kGem, kGelu})) return true;
            if (map == 9 && any({kYog, kCragHack})) return true;
            if ((map == 10 || map == 11) && any({kGem, kGelu, kCragHack, kYog})) return true;
            break;
        case 19:
            if ((map == 0 || map == 2) && id == kSandro) return true;
            break;
        default:
            break;
        }
    }
    return int8_t(g.map.header.U8(kLType)) == kLossHero && g.map.header.I32(kLHeroId) == h.id;
}

bool HeroKilled(NewMapGame& g, const HeroState& loser, const HeroTables& t) {
    if (!CheckForDefeatedHeroLoss(g, loser, t)) return false;
    MapHeader& h = g.map.header;
    h.SetU8(kLType, uint8_t(kLossHero));
    h.SetI32(kLHeroId, loser.id);
    h.SetU8(kLLost, 1);
    return true;
}

bool CheckForDefeatedTownLoss(NewMapGame& g, int32_t oldOwner, const TownState& t) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kLType)) != kLossTown) return false;
    if (!SamePoint(h.I32(kLTownX), h.I32(kLTownY), h.I32(kLTownZ), t.x, t.y, t.z & 0xf)) return false;
    h.SetU8(kLLoser, uint8_t(oldOwner));
    h.SetU8(kLLost, 1);
    return true;
}

bool CheckForTimeLimitExpired(NewMapGame& g, const VictoryContext& c) {
    MapHeader& h = g.map.header;
    if (int8_t(h.U8(kLType)) != kLossTime) return false;
    const int32_t days = (int32_t(g.date.week) + int32_t(g.date.month) * 4 - 5) * 7 + int32_t(g.date.day);
    if (days <= int16_t(h.U16(kLDays))) return false;
    h.SetU8(kLLoser, uint8_t(c.own->localPlayer));
    h.SetU8(kLLost, 1);
    return true;
}

// --- the players ---

// playerData::isHuman GOG 0x4bada0: the human byte (+0xe2) normalized.
bool PlayerIsHuman(const map::PlayerState& ps) { return ps.human != 0; }

// game::isLastHuman GOG 0x4cec50: no human after the position (true for a position past the last).
bool IsLastHuman(const model::Game& g, int32_t gamePos) {
    const int32_t count = g.PlayerCount();
    int32_t i = gamePos + 1;
    if (i >= count) return true;
    do {
        if (IsHuman(g, i)) return false;
    } while (++i < count);
    return true;
}
bool IsLastHuman(const NewMapGame& g, int32_t gamePos) { return IsLastHuman(Model(g), gamePos); }

// game::isHuman GOG 0x4ce940 (playerData::isHuman of the player, player 0 outside the game).
bool IsHuman(const model::Game& g, int32_t p) {
    if (!g.IsPlayer(p)) p = 0;
    return g.PlayerAt(p).IsHuman();
}
bool IsHuman(const NewMapGame& g, int32_t p) { return IsHuman(Model(g), p); }

bool TeamHasHuman(const model::Game& g, int32_t team) {
    for (const model::Player p : g.Players())
        if (p.Team() == team && IsHuman(g, p.Index())) return true;
    return false;
}

int32_t EnemyCount(const model::Game& g, int32_t pos) {
    // Inlined here: game::getTeam GOG 0x4a5960 (TeamOf: getTeamMask's mask of the position's team; 0 off the board)
    const bool inGame = g.IsPlayer(pos);
    const int32_t team = inGame ? g.TeamOf(pos) : 0;
    int32_t enemies = 0;
    for (const model::Player p : g.Players())
        if (!p.IsDead() && !(inGame && p.Team() == team)) ++enemies;
    return enemies;
}

LossStep PlayerLossStep(int32_t heroCount, int32_t townCount, int8_t countdown) {
    if (heroCount == 0 && townCount == 0) return LossStep::Eliminated;
    if (townCount != 0) return LossStep::Alive;
    if (countdown == -1) return LossStep::CountdownStarts;
    if (countdown == 0) return LossStep::CountdownExpired;
    return LossStep::Counting;
}

int8_t StepCountdown(LossStep step, int8_t countdown) {
    if (step == LossStep::Alive) return -1;
    if (step == LossStep::CountdownStarts) return 7;
    return countdown;
}

bool BelongsToHuman(const NewMapGame& g, const HeroState& h) {
    if (h.owner < 0) return false;
    return IsHuman(g, h.owner);
}

bool IsLocalHuman(const NewMapGame& g, int32_t p, const VictoryContext& c) {
    if (!Model(g).IsPlayer(p)) return false;
    return g.players[size_t(p)].human && c.state->isLocal[size_t(p)];
}

int32_t LocalPlayerGamePos(const NewMapGame& g, const VictoryContext& c) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (this file's LocalPlayerGamePos)
    if (c.mpProtocol != 3) return c.localGamePos;
    const int32_t pos = c.own->localPlayer;
    const model::Game m = Model(g);
    if (m.IsPlayer(pos) && m.PlayerAt(pos).IsHuman()) return pos;
    for (int32_t i = m.PlayerCount() - 1; i >= 0; --i)
        if (m.PlayerAt(i).IsHuman()) return i;
    return 0;
}

std::optional<std::string> LocalPlayerName(NewMapGame& g, const VictoryContext& c) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20.
    const int32_t pos = LocalPlayerGamePos(g, c);
    if (pos < 0 || size_t(pos) >= g.players.size()) return std::nullopt;
    return PlayerDataName(g.players[size_t(pos)], c);
}

// getNextHumanPlayer GOG 0x4f4ba0 (the seats modulo the player count: 8 in a classic game).
std::optional<int32_t> NextHumanPlayer(const model::Game& g, int32_t start) {
    const int32_t count = g.PlayerCount();
    const int32_t original = start;
    int checked = 0;
    start = (start + 1) % count;
    for (;;) {
        if (start < 0) return std::nullopt;  // isDead[start] before the array
        if (IsHuman(g, start) && !g.PlayerAt(start).IsDead()) break;
        start = (start + 1) % count;
        if (++checked >= count) return -1;
    }
    return start == original ? -1 : start;
}
std::optional<int32_t> NextHumanPlayer(const NewMapGame& g, int32_t start) { return NextHumanPlayer(Model(g), start); }

// getTeamNames GOG 0x4f1460.
bool TeamNames(NewMapGame& g, int32_t player, const VictoryContext& c, std::string& names) {
    // Inlined here: game::getTeamMask (and getTeam): a player of the mask is on the player's team.
    const model::Game m = Model(g);
    const bool inGame = m.IsPlayer(player);
    const int32_t team = inGame ? m.TeamOf(player) : 0;
    auto inMask = [&](const model::Player p) { return inGame && p.Team() == team; };
    int count = 0;
    for (const model::Player p : m.Players())
        if (inMask(p) && !p.IsDead()) ++count;
    if (count == 1) {
        names = GetPlayerName(g, player, c);
        return false;
    }
    names.clear();
    int added = 0;
    for (const model::Player p : m.Players()) {
        if (!inMask(p) || p.IsDead()) continue;
        names += GetPlayerName(g, p.Index(), c);
        // The original compares with count - 2, so from three players on every separator but the first ones is
        // ", & " ("A, & B, & C").
        if (++added < count) names += count == 2 ? " & " : added < count - 2 ? ", " : ", & ";
    }
    return true;
}

bool OnSameTeam(const model::Game& g, int32_t a, int32_t b) {
    if (a < 0 || b < 0) return false;
    return g.TeamOf(a) == g.TeamOf(b);
}
bool OnSameTeam(const NewMapGame& g, int32_t a, int32_t b) { return OnSameTeam(Model(g), a, b); }

namespace {

// The CRT's _strcmpi in the C locale: equal when the strings match with 'A'..'Z' folded to lower case.
bool EqualNoCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? char(ch - 'A' + 'a') : ch; };
    for (size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

}  // namespace

// playerData::getName GOG 0x4badb0: a computer named genrltxt 469 or a human named "Player" (both compared with
// _strcmpi) gets its colour's name; the first letter upper-cased.
std::string PlayerDataName(map::PlayerState& ps, const VictoryContext& c) {
    char* name = ps.name.data();
    const std::string current(name, strnlen(name, ps.name.size()));
    bool colour;
    if (!PlayerIsHuman(ps)) {
        const std::string* computer = Text(c, 469);
        colour = computer && EqualNoCase(current, *computer);
    } else {
        colour = EqualNoCase(current, c.emptyPlayerName);
    }
    if (colour) {
        const int8_t owner = ps.owner;
        if (owner >= 0 && owner < kPlayerCount) {
            const std::string& s = c.playerColors[size_t(owner)];
            if (s.size() + 1 > ps.name.size()) {
                // strcpy(m_name, g_colors[m_color]) is unbounded: a colour name of 21 characters or more (a modded
                // text table) runs past m_name[21] into the record's next fields, which are not modelled as bytes.
                c.playerNameRefused = true;
            } else {
                std::memcpy(name, s.c_str(), s.size() + 1);
            }
        } else {
            c.playerNameRefused = true;  // g_colors[owner] past the eight pointers (GF-GAME-11)
        }
    }
    if (name[0] >= 'a' && name[0] <= 'z') name[0] = char(name[0] - 'a' + 'A');
    return std::string(name, strnlen(name, ps.name.size()));
}

// game::getPlayerName GOG 0x4ceb60: player 0 outside 0..7.
std::string GetPlayerName(NewMapGame& g, int32_t p, const VictoryContext& c) {
    if (!Model(g).IsPlayer(p)) p = 0;
    return PlayerDataName(g.players[size_t(p)], c);
}

int ClaimMineInPlay(NewMapGame& g, int32_t mine, int32_t owner, int32_t actionType, VictoryContext& c) {
    std::vector<map::Mine>& mines = g.map.map.objects.mines;
    if (mine < 0 || size_t(mine) >= mines.size()) return kNotReproduced;
    map::Mine& m = mines[size_t(mine)];
    if (actionType == 1) {  // Inlined here: game::recordClaimMine GOG 0x49bf90
        SendClaim(c, kRsClaimMine, int8_t(mine), owner);  // CMCClaimMine (the id as a signed char)
        map::PlayRecord r;
        r.kind = map::PlayRecord::kClaimMine;
        r.player = uint8_t(c.own->localPlayer);
        r.target = mine;
        r.owner = uint8_t(owner);
        r.oldOwner = int8_t(m.owner);
        g.playRecords.push_back(r);
    }
    m.owner = uint8_t(owner);
    if (owner != -1 && !Reveal(g, Sext(m.x, 10), Sext(m.y, 10), Sext(m.z & 0xf, 4), owner, c)) return kNotReproduced;
    if (actionType != 0) {
        const int won = CheckForFlaggedMineWin(g, c);
        if (won == kNotReproduced) return kNotReproduced;
        if (won && CheckEndGame(g, 0, c) != 0) return kNotReproduced;
    }
    return 0;
}

int ClaimGeneratorInPlay(NewMapGame& g, int32_t dwelling, int32_t owner, VictoryContext& c) {
    std::vector<map::Dwelling>& dwellings = g.map.map.objects.dwellings;
    if (dwelling < 0 || size_t(dwelling) >= dwellings.size()) return kNotReproduced;
    map::Dwelling& d = dwellings[size_t(dwelling)];
    SendClaim(c, kRsClaimGenerator, dwelling, owner);
    if (owner != int8_t(d.owner)) {  // generator::setOwner
        if (DwellingBonus(g, d, -1, c) != 0) return kNotReproduced;
        d.owner = uint8_t(owner);
        if (DwellingBonus(g, d, 1, c) != 0) return kNotReproduced;
    }
    if (owner != -1 && !Reveal(g, Sext(d.x, 10), Sext(d.y, 10), Sext(d.z & 0xf, 4), owner, c)) return kNotReproduced;
    const int won = CheckForFlaggedGeneratorWin(g, c);
    if (won == kNotReproduced) return kNotReproduced;
    if (won && CheckEndGame(g, 0, c) != 0) return kNotReproduced;
    return 0;
}

int ClaimGarrisonInPlay(NewMapGame& g, int32_t garrison, int32_t owner, VictoryContext& c) {
    std::vector<map::Garrison>& garrisons = g.map.map.objects.garrisons;
    if (garrison < 0 || size_t(garrison) >= garrisons.size()) return kNotReproduced;
    map::Garrison& gr = garrisons[size_t(garrison)];
    SendClaim(c, kRsClaimGarrison, garrison, owner);
    gr.owner = uint8_t(owner);
    if (owner != -1 && !Reveal(g, Sext(gr.x, 10), Sext(gr.y, 10), Sext(gr.z & 0xf, 4), owner, c)) return kNotReproduced;
    return 0;
}

int ClaimShipyardInPlay(NewMapGame& g, int32_t x, int32_t y, int32_t z, int32_t owner, VictoryContext& c) {
    map::MapBody& body = g.map.map.body;
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return kNotReproduced;
    map::MapCell* cell = &body.cells[size_t(index)];
    HeroState* hero = nullptr;
    if (cell->objectType == kHeroObject) {
        const int32_t id = int32_t(cell->setup);
        if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
        hero = &g.heroes[size_t(id)];
        if (!adv::RestoreHeroCell(g, *hero)) return kNotReproduced;
    }
    const int32_t old = int8_t(cell->setup & 0xff);
    if (old != owner) {
        const uint32_t point = (uint32_t(x) & 0x3ff) | (uint32_t(y) & 0x3ff) << 16 | (uint32_t(z) & 0xf) << 26;
        constexpr uint32_t kMask = 0x3c0f03ff;
        if (old >= 0) {
            if (!Model(g).IsPlayer(old)) return kNotReproduced;
            std::vector<uint32_t>& list = g.players[size_t(old)].shipyards;
            for (size_t i = 0; i < list.size(); ++i)
                if (((list[i] ^ point) & kMask) == 0) {
                    list.erase(list.begin() + std::ptrdiff_t(i));
                    break;
                }
        }
        if (owner >= 0) {
            if (!Model(g).IsPlayer(owner)) return kNotReproduced;
            if (!Reveal(g, x, y, z, owner, c)) return kNotReproduced;
            g.players[size_t(owner)].shipyards.push_back(point);
        }
        cell->setup = (cell->setup & ~0xffu) | (uint32_t(owner) & 0xff);
        SendClaim(c, kRsClaimShipyard, int32_t(point), owner);  // CMCClaimShipYard (the point at +0x14)
    }
    if (hero && !ObscureHeroCell(g, *hero)) return kNotReproduced;
    return 0;
}

int PlayerDead(NewMapGame& g, int32_t player, VictoryContext& c) {
    const model::Game mg = Model(g);
    if (!mg.IsPlayer(player)) return kNotReproduced;
    c.own->combatRetreated = false;
    c.own->combatSurrendered = false;
    mg.PlayerAt(player).SetDead(true);
    map::MapBody& body = g.map.map.body;
    const int levels = body.underground + 1;
    for (int z = 0; z < levels; ++z)
        for (int y = 0; y < g.map.scenario.mapHeight; ++y)
            for (int x = 0; x < g.map.scenario.mapWidth; ++x) {
                const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
                if (index < 0 || uint64_t(index) >= body.cells.size()) return kNotReproduced;
                const map::MapCell& cell = body.cells[size_t(index)];
                if ((cell.flags & kEntrance) && cell.objectType == kShipyardObject &&
                    int8_t(cell.setup & 0xff) == player && ClaimShipyardInPlay(g, x, y, z, -1, c) != 0)
                    return kNotReproduced;
            }
    for (size_t i = 0; i < g.map.map.objects.mines.size(); ++i)
        if (int8_t(g.map.map.objects.mines[i].owner) == player && ClaimMineInPlay(g, int32_t(i), -1, 1, c) != 0)
            return kNotReproduced;
    for (size_t i = 0; i < g.map.map.objects.dwellings.size(); ++i)
        if (int8_t(g.map.map.objects.dwellings[i].owner) == player && ClaimGeneratorInPlay(g, int32_t(i), -1, c) != 0)
            return kNotReproduced;
    for (size_t i = 0; i < g.map.map.objects.garrisons.size(); ++i)
        if (int8_t(g.map.map.objects.garrisons[i].owner) == player && ClaimGarrisonInPlay(g, int32_t(i), -1, c) != 0)
            return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    // `for (i = m_numHeroes - 1; i >= 0; --i) getHero(m_heroes[i])->deallocate(1, 0)`: a hacked count above 8 reads
    // the record's next fields as ids (map::PlayerHeroAt, re-read each step: deallocate shifts the list) and
    // deallocate's shift writes them (ADV-F10, HeroListShift in ownership.h).
    for (int i = p.heroCount - 1; i >= 0; --i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);
        if (!slot) return kNotReproduced;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;  // hero::deallocate on NULL
        if (adv::DeallocateHero(g, id, true, false, *c.own) != 0) return kNotReproduced;
    }
    for (const int32_t id : p.tavernHeroes) {
        if (id == -1) continue;
        // m_heroAvailability[id] (game+0x4df18) at a raw index (MC-Q8-5): past the 156 bytes the game's next fields
        // (map::GameTailByte); below them (a negative id) the fields before, which the port does not hold: refused.
        uint8_t* available = id >= 0 && id < kHeroCount
                                 ? &g.map.scenario.heroOwner[size_t(id)]
                                 : map::GameTailByte(g.map.scenario, map::ScenarioTail{&g.randomArtifacts, &g.visits},
                                                     kGameHeroAvailability + int64_t(id));
        if (!available) return kNotReproduced;
        if (*available == kTavernPool) *available = kUnavailable;
    }
    // The network: a human's seat leaves the game (handleRemoteDeadPlayerExit GOG 0x4f4c00); a computer's death is a
    // map change for the others (CMCDeadPlayer, 0x18 bytes: the player at +0x14; sendMapChange GOG 0x482390).
    if (c.remoteOn) {
        if (IsHuman(g, player)) {
            // host: remoteDeadPlayerExit — handleRemoteDeadPlayerExit GOG 0x4f4c00 (g_netLocalGamePos may move to
            // the next human: the callers' later reads see the new seat)
            if (c.net.remoteDeadPlayerExit)
                if (const std::optional<VictoryContext::Net::AfterExit> after = c.net.remoteDeadPlayerExit(player, 0)) {
                    c.own->localPlayer = after->netLocalGamePos;
                    c.remoteOn = after->remoteOn;
                    c.curPlayerBitAfterExit = after->curPlayerBit;
                }
        } else {
            std::vector<uint8_t> m = NetMessage(kRsDeadPlayer, 0x18);
            Put32(m, 0x14, player);
            if (c.own->sendMapChange) c.own->sendMapChange(m);
        }
    }
    return 0;
}

// --- the end of the game ---

int CheckEndGame(NewMapGame& g, int32_t forceWin, VictoryContext& c) {
    EndGameState& s = *c.state;
    if (!c.adventureControl || g.newMapFlag || s.gameOver || s.inCheckEndGame) return 0;
    s.inCheckEndGame = 1;
    struct Unlatch {
        EndGameState& s;
        ~Unlatch() { s.inCheckEndGame = 0; }
    } unlatch{s};
    // g_netLocalGamePos is read afresh at every check: playerDead can move the seat (handleRemoteDeadPlayerExit).
    auto local = [&c] { return c.own->localPlayer; };
    // checkPlayerLoss: the solo seat taken over for the check.
    bool tookSeat = false;
    if (s.goSolo && local() == s.soloPos) {
        if (!Model(g).IsPlayer(s.soloPos)) return kNotReproduced;
        if (!s.isLocal[size_t(s.soloPos)]) {
            g.players[size_t(s.soloPos)].human = 1;
            tookSeat = true;
            s.isLocal[size_t(s.soloPos)] = 1;
        }
    }
    const model::Game mg = Model(g);
    for (const model::Player pl : mg.Players()) {
        const int i = pl.Index();
        if (pl.IsDead()) continue;
        // The counts as the port keeps them in playerData's record (townCount mirrors PlayerTowns::count).
        const map::PlayerState& p = g.players[size_t(i)];
        int8_t& countdown = s.deathCountDown[size_t(i)];
        const LossStep step = PlayerLossStep(p.heroCount, p.townCount, countdown);
        if (step == LossStep::Eliminated) {
            if (PlayerDead(g, i, c) != 0) return kNotReproduced;
            if (i == LocalPlayerGamePos(g, c)) {
                s.goSolo = 0;
                const std::string* t = Text(c, 96);
                if (!t) return kNotReproduced;
                Dialog(c, *t, {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0});
            } else {
                const std::string* t = Text(c, 6);
                if (!t) return kNotReproduced;
                Dialog(c, Format(*t, GetPlayerName(g, i, c).c_str()), {1, -1, -1, 10, i, -1, -1, -1, 5000, -1, 0});
            }
        } else if (step != LossStep::Alive) {
            if (step == LossStep::CountdownStarts) {
                if (IsLocalHuman(g, i, c) && i == local()) {
                    const std::string* t = Text(c, 7);
                    if (!t) return kNotReproduced;
                    Dialog(c, Format(*t, GetPlayerName(g, i, c).c_str()), {1, -1, -1, 10, i, -1, 0, -1, 0, -1, 0});
                }
                countdown = StepCountdown(step, countdown);
            } else if (step == LossStep::CountdownExpired) {
                if (PlayerDead(g, i, c) != 0) return kNotReproduced;
                std::string text;
                if (IsLocalHuman(g, i, c) && i == local()) {
                    const std::string* t = Text(c, 8);
                    if (!t) return kNotReproduced;
                    text = Format(*t, GetPlayerName(g, i, c).c_str());
                    s.goSolo = 0;
                } else {
                    const std::string* t = Text(c, 9);
                    if (!t) return kNotReproduced;
                    text = Format(*t, GetPlayerName(g, i, c).c_str());
                }
                Dialog(c, text, {1, -1, -1, 10, i, -1, 0, -1, 0, -1, 0});
            }
        } else {
            countdown = StepCountdown(step, countdown);
        }
    }
    if (s.goSolo && local() == s.soloPos && tookSeat) {
        g.players[size_t(s.soloPos)].human = 0;
        s.isLocal[size_t(s.soloPos)] = 0;
    }
    const int32_t enemies = EnemyCount(mg, LocalPlayerGamePos(g, c));
    // The solo seat's takeover is g_currentPlayer's (m_isLocal, m_isHuman), which is not the local player during
    // another player's turn (GF-VIC-03, kb.cpp checkEndGame).
    bool tookCurrent = false;
    map::PlayerState* cur = nullptr;
    if (s.goSolo && local() == s.soloPos) {
        cur = CurrentPlayer(g, c);
        if (!cur) return kNotReproduced;  // g_currentPlayer->isLocal through NULL
        const size_t ci = size_t(CurrentIndex(c));
        if (!s.isLocal[ci]) {
            s.isLocal[ci] = 1;
            tookCurrent = true;
            cur->human = 1;
        }
    }
    int32_t won = 0, lost = 0;
    const std::optional<bool> shown = DisplayVictory(g, won, lost, c, false);
    if (!shown) return kNotReproduced;
    if (!*shown && !DisplayLoss(g, won, lost, c, false)) return kNotReproduced;
    const MapHeader& h = g.map.header;
    const bool standard = !(int8_t(h.U8(kVType)) != kVictoryNone && !h.U8(kVAllowNormal));
    if (lost) {
        s.gameOver = 1;
        s.defeatedAllPlayers = 0;
    }
    if (won) {
        s.gameOver = 1;
        s.defeatedAllPlayers = 1;
    }
    if (standard && enemies == 0) {
        s.normalVictory = 1;
        s.gameOver = 1;
        s.defeatedAllPlayers = 1;
        if (c.remoteOn) {  // CNormalWinMsg (0x18: the local seat at +0x14) to every player
            std::vector<uint8_t> m = NetMessage(kRsNormalWin, 0x18);
            Put32(m, 0x14, LocalPlayerGamePos(g, c));
            if (c.net.transmit) c.net.transmit(m, kToAll);
        }
        const std::string* t = Text(c, 660);
        if (!t) return kNotReproduced;
        EndDialog(c, *t);
    } else {
        bool localHuman = false;
        for (const model::Player pl : mg.Players())
            if (!pl.IsDead() && IsLocalHuman(g, pl.Index(), c)) {
                localHuman = true;
                break;
            }
        if (!localHuman) {
            s.gameOver = 1;
            s.defeatedAllPlayers = 0;
        }
    }
    if (forceWin == 1) {
        s.gameOver = 1;
        s.defeatedAllPlayers = 1;
        return 0;
    }
    if (forceWin == 2) {
        s.defeatedAllPlayers = 0;
        s.gameOver = 1;
        return 0;
    }
    if (!s.gameOver && s.goSolo && local() == s.soloPos && tookCurrent) {
        s.isLocal[size_t(CurrentIndex(c))] = 0;
        cur->human = 0;
    }
    return 0;
}

std::optional<int16_t> BaseMapScore(const NewMapGame& g, const VictoryContext& c) {
    const int16_t turn = int16_t(int16_t(g.date.month * 4 + g.date.week - 5) * 7 + g.date.day);
    const int32_t pos = LocalPlayerGamePos(g, c);
    if (!Model(g).IsPlayer(pos)) return std::nullopt;  // getLocalPlayer past the players
    const int32_t towns = g.players[size_t(pos)].townCount + 5;
    if (towns == 0) return std::nullopt;
    const int32_t score = (c.state->grailOwner == pos ? 25 : 0) - (int32_t(turn) + 10) / towns +
                          (c.state->normalVictory ? 25 : 0) + 200;
    return int16_t(score);
}

std::optional<int16_t> MapScore(const NewMapGame& g, const VictoryContext& c) {
    static constexpr float kFactors[5] = {0.8f, 1.0f, 1.3f, 1.6f, 2.0f};  // g_mapScoreDifficultyFactor
    const std::optional<int16_t> base = BaseMapScore(g, c);
    if (!base || g.difficulty < 0 || g.difficulty > 4) return std::nullopt;
    const double product = double(float(*base)) * double(kFactors[size_t(g.difficulty)]);  // exact in double
    return int16_t(int32_t(product));                                                       // _ftol
}

int EndOfTurnVictoryChecks(NewMapGame& g, VictoryContext& c) {
    for (int (*check)(NewMapGame&, const VictoryContext&) :
         {&CheckForArtifactWin, &CheckForTotalCreatures, &CheckForTotalResources, &CheckForUpgradedTown,
          &CheckForGrailBuildingWin})
        if (check(g, c) == kNotReproduced) return kNotReproduced;
    return CheckEndGame(g, 0, c) != 0 ? kNotReproduced : 0;
}

int EndOfTurnChecks(NewMapGame& g, VictoryContext& c) {
    if (EndOfTurnVictoryChecks(g, c) != 0) return kNotReproduced;
    if (c.state->gameOver) return 0;
    const int32_t local = c.own->localPlayer;
    if (!Model(g).IsPlayer(local)) return kNotReproduced;
    if (c.state->deathCountDown[size_t(local)] > 0) --c.state->deathCountDown[size_t(local)];
    return 0;
}

int NewTurnChecks(NewMapGame& g, VictoryContext& c) {
    const map::PlayerState* p = CurrentPlayer(g, c);
    if (!p) return kNotReproduced;
    if (!p->human || !c.state->isLocal[size_t(c.own->localPlayer)]) return 0;
    CheckForTimeLimitExpired(g, c);
    if (CheckForTotalResources(g, c) == kNotReproduced || CheckForTimeSurvival(g) == kNotReproduced) return kNotReproduced;
    return CheckEndGame(g, 0, c);
}

namespace {

// game::getTown(getTownId(x, y, z)) of a condition's point; nullptr for no town there (the original reads towns[-1]).
const TownState* ConditionTown(const NewMapGame& g, int32_t x, int32_t y, int32_t z) {
    const int32_t id = adv::TownIdAt(g, x, y, z);
    return id >= 0 && size_t(id) < g.towns.size() ? &g.towns[size_t(id)] : nullptr;
}
// town::isCastle: a fort, citadel or castle (hasBuilding(7..9, 0)).
bool IsCastle(const TownState& t) {
    return IsBuildingBuilt(t, kFort, false) || IsBuildingBuilt(t, kCitadel, false) || IsBuildingBuilt(t, kCastle, false);
}
const std::string* Row(const VictoryContext& c, size_t i) { return Text(c, i); }

}  // namespace

int LossConditionText(const NewMapGame& g, const VictoryContext& c, std::string& text) {
    const MapHeader& h = g.map.header;
    const int8_t type = int8_t(h.U8(kLType));
    if (type == -1) {
        const std::string* s = Row(c, 228);
        if (!s) return kNotReproduced;
        text = *s;
        return 0;
    }
    switch (type) {
    case kLossTown: {
        const TownState* t = ConditionTown(g, h.I32(kLTownX), h.I32(kLTownY), h.I32(kLTownZ));
        const std::string* f = Row(c, 225);
        if (!t || !f) return kNotReproduced;
        const std::string* kind = Row(c, IsCastle(*t) ? 318 : 49);
        if (!kind) return kNotReproduced;
        text = Format(*f, kind->c_str(), t->name.c_str());
        return 0;
    }
    case kLossHero: {
        const int32_t id = h.I32(kLHeroId);
        const std::string* f = Row(c, 226);
        if (id < 0 || size_t(id) >= g.heroes.size() || !f) return kNotReproduced;
        text = Format(*f, HeroName(g.heroes[size_t(id)]).c_str());
        return 0;
    }
    case kLossTime: {
        const int32_t days = int16_t(h.U16(kLDays));
        const int32_t month = (days - 1) / 28 + 1;
        const int32_t week = (days - (month - 1) * 28 - 1) / 7 + 1;
        const int32_t day = (days - 1) % 7 + 1;
        const std::string* f = Row(c, 227);
        if (!f) return kNotReproduced;
        text = Format(*f, month, week, day);
        return 0;
    }
    default: return 0;  // the caller's buffer as it was
    }
}

int VictoryConditionText(const NewMapGame& g, const VictoryContext& c, std::string& text) {
    const MapHeader& h = g.map.header;
    const int8_t type = int8_t(h.U8(kVType));
    if (type == -1) {
        const std::string* s = Row(c, 235);
        if (!s) return kNotReproduced;
        text = *s;
        return 0;
    }
    const std::vector<ArtifactInfo>& arts = *c.own->tables->artifacts;
    const std::vector<CreatureInfo>& creatures = *c.own->tables->creatures;
    auto artifactName = [&](int32_t a) -> const std::string* {
        return a >= 0 && size_t(a) < arts.size() ? &arts[size_t(a)].name : nullptr;
    };
    auto town = [&] { return ConditionTown(g, h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ)); };
    switch (type) {
    case kVictoryCaptureTown: {
        const TownState* t = town();
        const std::string* f = Row(c, 229);
        if (!t || !f) return kNotReproduced;
        const std::string* kind = Row(c, IsCastle(*t) ? 318 : 49);
        if (!kind) return kNotReproduced;
        text = Format(*f, kind->c_str(), t->name.c_str());
        break;
    }
    case kVictoryDefeatHero: {
        const int32_t id = h.I32(kVHeroId);
        const std::string* f = Row(c, 230);
        if (id < 0 || size_t(id) >= g.heroes.size() || !f) return kNotReproduced;
        text = Format(*f, HeroName(g.heroes[size_t(id)]).c_str());
        break;
    }
    case kVictoryArtifact: {
        const int32_t a = h.I32(kVArtifact);
        if (a == 2) {  // the Grail
            const std::string* s = Row(c, 231);
            if (!s) return kNotReproduced;
            text = *s;
        } else {
            const std::string* f = Row(c, 232);
            const std::string* name = artifactName(a);
            if (!f || !name) return kNotReproduced;
            text = Format(*f, name->c_str());
        }
        break;
    }
    case kVictoryResources: {
        const int32_t r = h.I32(kVResource);
        const std::string* f = Row(c, 233);
        if (!f || r < 0 || r >= 7) return kNotReproduced;  // g_resourceNames[r]
        text = Format(*f, h.I32(kVResourceAmount), c.resourceNames[size_t(r)].c_str());
        break;
    }
    case kVictoryUpgradeTown: {
        const TownState* t = town();
        const std::string* f = Row(c, 319);
        if (!t || !f) return kNotReproduced;
        text = Format(*f, t->name.c_str());
        break;
    }
    case kVictoryGrail: {
        // type_point (x, y, z) against (-1, -1, -1): the bitfields x:10, y:10, z:4 of both compared.
        const uint32_t point = adv::MakePoint(h.I32(kVTownX), h.I32(kVTownY), h.I32(kVTownZ));
        if (point != adv::MakePoint(-1, -1, -1)) {
            const TownState* t = town();
            const std::string* f = Row(c, 320);
            if (!t || !f) return kNotReproduced;
            text = Format(*f, t->name.c_str());
        } else {
            const std::string* s = Row(c, 321);
            if (!s) return kNotReproduced;
            text = *s;
        }
        break;
    }
    case kVictoryDefeatMonster: {
        const int32_t x = h.I32(kVMonsterX), y = h.I32(kVMonsterY), z = h.I32(kVMonsterZ);
        const double size = double(h.I32(0x18));  // m_mapHeader.m_size
        const double low = size * 0.33, high = size * 0.66;
        int32_t direction;
        if (double(x) < low && double(y) < low) direction = 7;
        else if (double(x) < low && double(y) > high) direction = 5;
        else if (double(x) < low) direction = 6;
        else if (double(x) > high && double(y) < low) direction = 1;
        else if (double(x) > high && double(y) > high) direction = 3;
        else if (double(x) > high) direction = 2;
        else if (double(x) < low) direction = 0;  // as the original: x again (never true here)
        else if (double(x) > high) direction = 4;  // the same (north and south are never chosen)
        else direction = 8;
        const std::string* f = Row(c, z ? 669 : 322);
        const std::optional<std::string> name = ArmyName(h.I32(kVCreature), 2, c);
        if (!f || !name || !c.directions || size_t(direction) >= c.directions->size()) return kNotReproduced;
        text = Format(*f, name->c_str(), (*c.directions)[size_t(direction)].c_str());
        break;
    }
    case kVictoryCreatures: {
        const int32_t cr = h.I32(kVCreature);
        const std::string* f = Row(c, 323);
        if (!f || cr < 0 || size_t(cr) >= creatures.size()) return kNotReproduced;  // akCreatureTypeTraits[cr]
        text = Format(*f, h.I32(kVCreatureCount), creatures[size_t(cr)].namePlural.c_str());
        break;
    }
    case kVictoryFlagDwellings:
    case kVictoryFlagMines: {
        const std::string* s = Row(c, type == kVictoryFlagDwellings ? 324 : 325);
        if (!s) return kNotReproduced;
        text = *s;
        break;
    }
    case kVictoryTransportArtifact: {
        const TownState* t = town();
        const std::string* f = Row(c, 326);
        const std::string* name = artifactName(h.I32(kVArtifact));
        if (!t || !f || !name) return kNotReproduced;
        text = Format(*f, name->c_str(), t->name.c_str());
        break;
    }
    default: break;  // the caller's buffer as it was
    }
    if (int8_t(h.U8(kVAllowNormal))) {
        const std::string* s = Row(c, 234);
        if (!s) return kNotReproduced;
        text += *s;
    }
    return 0;
}

}  // namespace h3::game
