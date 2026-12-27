#include "h3/play/next_player.h"
#include "h3/map/player_record.h"

#include "h3/av/game_sound.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "h3/adv/town_buy.h"
#include "h3/game/player_did.h"
#include "h3/game/town_data.h"
#include "h3/map/overlaid_player.h"
#include "h3/ui/screens/screen.h"
#include "h3/play/turn_worlds.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_movement.h"

namespace h3::play {

using map::kNotReproduced;
using map::NewMapGame;

namespace {

constexpr uint32_t kRecruitReserved = 0x20000;  // g_heroRecruitReservedFlag: a tavern hero kept for its player
constexpr int32_t kGeneralListAnd = 142;         // genrltxt: " and "
constexpr int32_t kGeneralEventBuildings = 587;  // genrltxt: the event's buildings (the town, the list)
constexpr int32_t kGeneralEventCreatures = 588;  // genrltxt: the event's creatures (the first count, the list, the town)
constexpr int kRewardDialogBatch = 8;            // the extended dialog's rows
constexpr int32_t kCampaignPopulationCampaign = 8, kCampaignPopulationScenario = 0, kCampaignPopulationDay = 36;
constexpr size_t kMonthNames = 32, kWeekNames = 43, kNewTurn = 128;  // arraytxt.txt
constexpr int32_t kImp = 42, kFamiliar = 43;
constexpr size_t kGeneralComputerName = 469;  // genrltxt: a computer player's default name (getName renames it)
constexpr size_t kGeneralPlayerTurn = 14;      // genrltxt: the hot seat's "player's turn" text
constexpr size_t kTurnTextBuffer = 256;        // nextPlayer's char textBuffer[256] (the sprintf's target)
constexpr size_t kFormatBuffer = 4096;         // our formatting buffers (past every text the original formats)
constexpr int kResourceCount = 7;              // wood, mercury, ore, sulfur, crystal, gems, gold
constexpr int32_t kLossShown = 100000;         // giveTimeEventReward shows a loss as -(had + 100000)
constexpr uint32_t kTavernHeroCount = 2;       // playerData::m_recruits
constexpr int kListedHeroes = 8;               // playerData::m_heroes
constexpr int32_t kToAllPlayers = 0x7f;        // transmitSaveGame's toWho: every player
constexpr uint8_t kNoTown = 0xff;              // m_currTownId: none
constexpr uint32_t kRecordLocal = 0xe1, kRecordDeathCountDown = 0x3d;  // playerData's bytes in GameState::rest

// playerData +0xe1: the player plays on this machine (the save's record; the model does not own it).
bool IsLocal(const GameState& st, int32_t p) { return st.rest.players[size_t(p)].raw[kRecordLocal] != 0; }
bool IsLocalHuman(const GameState& st, int32_t p) {
    const model::Game m = model::GameOf(st.game);
    return m.IsPlayer(p) && m.PlayerAt(p).IsHuman() && IsLocal(st, p);
}

// The overlaid player (h3/map/overlaid_player.h): g_currentPlayer = &m_players[p] for p outside 0..7 reads the game
// object's bytes there. The record's isHuman / isLocalHuman for any p; nullopt: an unknown byte (refused).
std::optional<bool> RecordHuman(GameState& st, int32_t p) {
    if (!map::IsOverlaid(p)) return st.game.players[size_t(p)].human != 0;
    return map::OverlaidPlayer(st.game, p).Human();
}
std::optional<bool> RecordLocalHuman(GameState& st, int32_t p) {
    if (!map::IsOverlaid(p)) return IsLocalHuman(st, p);
    return map::OverlaidPlayer(st.game, p).LocalHuman();
}

// game::isHuman(gamePos) GOG 0x4ce940 inlined (cmp 8 / jge; test / jge; xor eax, eax: GOG 0x4c758b nextPlayer, 0x4cd98a
// checkForTimeEvent, 0x4cda93 checkForTownEvent): player 0's record outside 0..7.
bool GuardedHuman(const NewMapGame& g, int32_t p) {
    if (p < 0 || p >= map::kPlayerCount) p = 0;
    return g.players[size_t(p)].human != 0;
}

// g_curPlayerBit GOG 0x69ccc4: the byte 1 << g_netLocalGamePos nextPlayer sets (x86 masks the shift count to 5 bits:
// players 32..39, 64..71, ... read as 0..7, the others give 0).
uint8_t CurPlayerBit(int32_t p) { return map::PlayerBit(p); }

// _strcmpi in the C locale of the overlaid name (to its NUL, read as far as the comparison goes) with s. nullopt: an
// unknown byte read.
std::optional<bool> OverlaidNameEquals(const map::OverlaidPlayer& ov, const std::string& s) {
    auto lower = [](uint8_t ch) { return ch >= 'A' && ch <= 'Z' ? uint8_t(ch - 'A' + 'a') : ch; };
    for (uint32_t k = 0;; ++k) {
        const std::optional<uint8_t> a = ov.U8(map::player_field::kName + k);
        if (!a) return std::nullopt;
        const uint8_t b = k < s.size() ? uint8_t(s[k]) : 0;
        if (lower(*a) != lower(b)) return false;
        if (*a == 0) return true;
    }
}

// playerData::getName GOG 0x4badb0 of an overlaid record: a computer named genrltxt 469 or a human named "Player"
// gets strcpy(m_name, g_colors[m_color]) (m_color the record's +0x00, signed), then m_name[0] = toupper(m_name[0]);
// the name as the caller's sprintf reads it, to its NUL. nullopt: an unknown byte, or a colour outside 0..7 (g_colors
// read past its eight pointers).
std::optional<std::string> OverlaidName(map::OverlaidPlayer& ov, const game::VictoryContext& c) {
    using namespace map::player_field;
    const std::optional<bool> human = ov.Human();
    if (!human) return std::nullopt;
    static const std::string none;
    const std::string& defaultName =
        *human ? c.emptyPlayerName : (c.general && c.general->size() > kGeneralComputerName ? (*c.general)[kGeneralComputerName] : none);
    const std::optional<bool> rename = OverlaidNameEquals(ov, defaultName);
    if (!rename) return std::nullopt;
    if (*rename) {
        const std::optional<int8_t> colour = ov.I8(kColor);
        if (!colour || *colour < 0 || *colour >= map::kPlayerCount) return std::nullopt;
        const std::string& s = c.playerColors[size_t(*colour)];
        for (size_t k = 0; k <= s.size(); ++k)  // every byte strcpy writes known first: refused before any write
            if (!ov.U8(kName + uint32_t(k))) return std::nullopt;
        for (size_t k = 0; k <= s.size(); ++k) ov.PutU8(kName + uint32_t(k), k < s.size() ? uint8_t(s[k]) : 0);
    }
    const std::optional<uint8_t> first = ov.U8(kName);
    if (!first) return std::nullopt;
    if (*first >= 'a' && *first <= 'z') ov.PutU8(kName, uint8_t(*first - 'a' + 'A'));
    return ov.CString(kName);
}

// sprintf(textBuffer, genrltxt 14, name) into nextPlayer's char[256] (and advManager::open's): a longer text overruns
// the image's stack (its return address; re/notes/oor-close-player.md) - nullopt, refused.
std::optional<std::string> TurnText(const TurnData& data, const std::string& name) {
    const std::vector<std::string>* general = data.ai->general;
    char buf[kFormatBuffer];
    std::snprintf(buf, sizeof buf, general && general->size() > kGeneralPlayerTurn ? (*general)[kGeneralPlayerTurn].c_str() : "",
                  name.c_str());
    if (std::strlen(buf) >= kTurnTextBuffer) return std::nullopt;
    return std::string(buf);
}

// The record's player (+0x04) by its place in the game's list (newMap's shroud records, its show-hero records, then
// the play records).
uint8_t RecordPlayer(const NewMapGame& g, size_t i) {
    if (i < g.shroudRecords.size()) return g.shroudRecords[i].player;
    i -= g.shroudRecords.size();
    if (i < g.showHeroRecords.size()) return g.showHeroRecords[i].currentPlayer;
    i -= g.showHeroRecords.size();
    const map::PlayRecord& r = g.playRecords[i];
    return r.kind == map::PlayRecord::kShowHero ? r.show.currentPlayer : r.player;
}

const std::string& Text(const std::vector<std::string>* t, size_t i) {
    static const std::string empty;
    return t && i < t->size() ? (*t)[i] : empty;
}

// getArmyName(type, count): the singular name for a count of 1, else the plural; "" outside 0..149 (doNewTurn refuses
// 150 before it: its own check is 0..150).
std::string ArmyName(const AiData& d, int32_t type, int32_t count) {
    const std::vector<game::CreatureInfo>& c = *d.creatures;
    if (type < 0 || type > 149 || size_t(type) >= c.size()) return "";
    return count == 1 ? c[size_t(type)].nameSingular : c[size_t(type)].namePlural;
}

// normalDialog(text, args...) of a local human: recorded.
void Normal(AiTurnHooks& ai, const std::string& text, std::array<int32_t, 11> args) {
    if (!ai.dialogs) return;
    game::EndGameDialog e;
    e.text = text;
    e.args = args;
    ai.dialogs->push_back(e);
    if (ai.messageRecorded) ai.messageRecorded(e);
}

// The turn's worlds and its context: the hero context, ownership, victory (the persistent part from the state).
struct Turn {
    Turn(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, int32_t p)
        : st(st), data(data), ai(ai), turn(st, *data.ai, session, ai, p), w(turn.worlds()) {
        w.vc.dialogs = ai.dialogs;
        w.vc.mpProtocol = data.mpProtocol;
        w.vc.localGamePos = data.localGamePos;
        w.vc.playerColors = data.playerColors;
        w.vc.resourceNames = data.resourceNames;
        w.vc.emptyPlayerName = data.emptyPlayerName;
    }
    // sRand's seed as the turn's level world left it (a level-up of the events' buildings).
    ~Turn() { st.game.lastSeed = w.lev.lastSeed; }
    // The death countdowns the checks changed (playerData +0x3d) back into the state.
    void Keep() { KeepDeathCountdowns(st, w.es); }
    GameState& st;
    const TurnData& data;
    AiTurnHooks& ai;
    AiTurn turn;
    AiTurn::Worlds& w;
};

// giveTimeEventReward(event) of the current player p: each resource gets the event's amount (not below 0); a local
// human sees the rewards (a loss shown as what was there; wood..gold losses −100000 more) and, in the campaign's
// population event (campaign 8, scenario 0, day 36), its towns' dwellings 0..3 lose half their creatures. 0, or
// kNotReproduced (hooks.failed) at a town list entry past the towns (getTown(-1) is NULL: the original faults).
int GiveTimeEventReward(Turn& t, int32_t p, const int32_t resources[7], const std::string& text, TurnHooks& hooks) {
    NewMapGame& g = t.st.game;
    RewardDialog d;
    if (map::IsOverlaid(p)) {
        // m_players[g_netLocalGamePos].m_resources of an overlaid player: the game object's words at +0x9c.
        map::OverlaidPlayer ov(g, p);
        for (int j = 0; j < kResourceCount; ++j) {
            const uint32_t at = map::player_field::kResources + uint32_t(sizeof(int32_t)) * uint32_t(j);
            const std::optional<int32_t> was = ov.I32(at);
            if (!was) {
                hooks.failed = "time event: an overlaid player's resources (unknown memory)";
                return kNotReproduced;
            }
            int32_t show = resources[j];
            if (-show > *was) show = -*was;
            int32_t now = mod::AddResource(*was, resources[j], mod::Multiplayer());  // SoD_SP: 0x4cd43e
            if (now < 0) now = 0;
            ov.PutI32(at, now);
            if (show < 0) show -= kLossShown;
            if (show) d.rewards.push_back({j, show});
        }
    } else {
        map::PlayerState& ps = g.players[size_t(p)];
        for (int j = 0; j < kResourceCount; ++j) {
            int32_t show = resources[j];
            if (-show > ps.resources[size_t(j)]) show = -ps.resources[size_t(j)];
            ps.resources[size_t(j)] = mod::AddResource(ps.resources[size_t(j)], resources[j], mod::Multiplayer());  // SoD_SP: 0x4cd43e
            if (ps.resources[size_t(j)] < 0) ps.resources[size_t(j)] = 0;
            if (show < 0) show -= kLossShown;  // (j <= GOLD: every resource)
            if (show) d.rewards.push_back({j, show});
        }
    }
    const std::optional<bool> localHuman = RecordLocalHuman(t.st, p);  // g_currentPlayer->isLocalHuman()
    if (!localHuman) {
        hooks.failed = "time event: an overlaid player's isLocalHuman (unknown memory)";
        return kNotReproduced;
    }
    if (!*localHuman) return 0;
    d.text = text;
    // host: resourceDisplay - TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 (1, 1)
    if (hooks.resourceDisplay) hooks.resourceDisplay();
    if (hooks.extended) hooks.extended(d);
    const int32_t turn = g.date.day + (g.date.week - 1) * 7 + (g.date.month - 1) * 28;
    if (g.campaign && int16_t(turn) == kCampaignPopulationDay && g.bigCampaignIndex == kCampaignPopulationCampaign &&
        g.campaignMapIndex == kCampaignPopulationScenario) {
        if (map::IsOverlaid(p)) {  // g_currentPlayer's town list over the game object's bytes (not modelled)
            hooks.failed = "time event: the campaign's population event of an overlaid player";
            return kNotReproduced;
        }
        const map::PlayerTowns& pt = g.playerTowns[size_t(p)];
        // townIds[i] unchecked (map::PlayerTownAt); the loop halves the recruits: an unknown slot is refused first.
        if (!map::PlayerTownsReadable(p, pt.count)) {
            hooks.failed = "time event: a town slot past the known record";
            return kNotReproduced;
        }
        for (int i = 0; i < pt.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, p, i);
            const int32_t townId = slot ? *slot : -1;
            if (townId < 0 || size_t(townId) >= g.towns.size()) {  // GOG 0x4cd8a8: getTown(-1)'s NULL
                hooks.failed = "time event: a town list entry past the towns";
                return kNotReproduced;
            }
            game::TownState& town = g.towns[size_t(townId)];
            for (int j = 0; j < 4; ++j) {
                town.recruits[j] = int16_t(town.recruits[j] / 2);
                town.recruits[j + 7] = int16_t(town.recruits[j + 7] / 2);
            }
        }
    }
    return 0;
}

// The reward windows of town::giveEventReward (showBuildingRewards / showCreatureRewards): a local human owner sees
// them; the batch is emptied either way.
// showBuildingRewards GOG 0x5c0220
int FlushBuildings(Turn& t, const game::TownState& town, RewardDialog& d, TurnHooks& hooks) {
    const std::vector<std::string>* general = t.data.ai->general;
    std::string list;
    for (size_t i = 0; i < d.rewards.size(); ++i) {
        if (i > 0) list += i == d.rewards.size() - 1 ? Text(general, kGeneralListAnd) : std::string(", ");
        if (t.data.texts) list += ui::screens::BuildingName(*t.data.texts, town.type, d.rewards[i].second);
    }
    // Inlined here: formatString GOG 0x50c600 (its 512-byte buffer: past it refused).
    const std::optional<std::string> text =
        FormatString(Text(general, kGeneralEventBuildings), town.name.c_str(), list.c_str());
    if (!text) {
        hooks.failed = "showBuildingRewards: formatString past its 512-byte buffer";
        return kNotReproduced;
    }
    d.text = *text;
    // (An overlaid player's isLocalHuman is known here: giveTimeEventReward read it for the same event.)
    if (RecordLocalHuman(t.st, t.st.currentPlayer).value_or(false) && t.st.currentPlayer == town.owner &&
        hooks.extended)
        hooks.extended(d);
    d.rewards.clear();
    return 0;
}
// A creature reward's count: the high word, unsigned (GOG 0x5c0468, 0x5c0560: shr) - an event that takes one creature away
// reads "65535 more ...".
int32_t RewardCount(int32_t qualifier) { return int32_t(uint32_t(qualifier) >> 16); }
// showCreatureRewards GOG 0x5c0400
int FlushCreatures(Turn& t, const game::TownState& town, RewardDialog& d, TurnHooks& hooks) {
    const std::vector<std::string>* general = t.data.ai->general;
    std::string msg;
    for (size_t i = 0; i < d.rewards.size(); ++i) {
        const int32_t count = RewardCount(d.rewards[i].second);
        const int32_t creature = uint16_t(d.rewards[i].second);
        // The first count is the format's own ("%d more %s"): the list gives it only to the later creatures.
        if (i > 0) {
            msg += i == d.rewards.size() - 1 ? Text(general, kGeneralListAnd) : std::string(", ");
            // Inlined here: formatString GOG 0x50c600 ("%d ": at most 12 characters).
            msg += FormatString(std::string("%d "), count).value_or("");
        }
        msg += ArmyName(*t.data.ai, creature, count);
    }
    // Inlined here: formatString GOG 0x50c600 (its 512-byte buffer: past it refused).
    const std::optional<std::string> text =
        FormatString(Text(general, kGeneralEventCreatures), RewardCount(d.rewards[0].second), msg.c_str(), town.name.c_str());
    if (!text) {
        hooks.failed = "showCreatureRewards: formatString past its 512-byte buffer";
        return kNotReproduced;
    }
    d.text = *text;
    // (An overlaid player's isLocalHuman is known here: giveTimeEventReward read it for the same event.)
    if (RecordLocalHuman(t.st, t.st.currentPlayer).value_or(false) && t.st.currentPlayer == town.owner &&
        hooks.extended)
        hooks.extended(d);
    d.rewards.clear();
    return 0;
}

// town::giveEventReward(event): the event's buildings (its .h3m bits through g_eventBuildingIds) that the town type
// may have and that are neither built (with what they include) nor a shipyard without a dock site are built
// (buildBuilding(b, 0, 1)); each dwelling level with a bonus adds it to the upgraded dwelling's creatures when that is
// built, else to the dwelling's when that is.
int GiveEventReward(Turn& t, int32_t townId, const map::TownEvent& e, TurnHooks& hooks) {
    NewMapGame& g = t.st.game;
    const game::TownConstants& c = *t.data.ai->townConstants;
    game::TownState& town = g.towns[size_t(townId)];
    const int32_t type = int8_t(town.type);  // movsx byte [town+4]
    const bool typeInTable = type >= 0 && type < game::kTownTypeCount;
    // A hacked save's type outside 0..8 (oor-close-texts): an event without buildings (bits 0..43) grants none whatever
    // the type, so its building part is skipped; with buildings the original reads g_eventBuildingIds,
    // g_townEligibleBuildMask, s_includedBuildings and buildBuilding's tables past their rows (not ported: refused).
    // The creatures of a type 9..127 read g_dwellingType's words after the table (TurnData::dwellingTypeRows); a
    // negative type reads the run-time globals before it (refused).
    constexpr uint64_t kEventBuildingBits = (uint64_t(1) << game::kBuildingCount) - 1;
    if (!typeInTable &&
        ((e.buildings & kEventBuildingBits) != 0 || type < 0 || t.data.dwellingTypeRows.size() != kDwellingTypeRows)) {
        hooks.failed = "town event: a town type past the tables";
        return kNotReproduced;
    }
    RewardDialog d;
    if (typeInTable) {
        auto bit = [](int32_t b) -> std::optional<uint64_t> {
            if (b < 0 || b > 63) return std::nullopt;  // g_bitNumber past its 64 entries
            return uint64_t(1) << b;
        };
        uint64_t grantable = 0, mask = town.builtIncluded;
        for (int i = 0; i < game::kBuildingCount; ++i) {
            if (!(e.buildings & (uint64_t(1) << i))) continue;
            // The row of 41 read with 44 columns: past it the next row, past row 8 the words after the table.
            const int flat = type * game::kMapBuildingCount + i;
            const int32_t id = flat < game::kTownTypeCount * game::kMapBuildingCount
                                   ? c.mapBuildings[flat / game::kMapBuildingCount][flat % game::kMapBuildingCount]
                                   : t.data.eventBuildingsTail[size_t(flat - game::kTownTypeCount * game::kMapBuildingCount)];
            const std::optional<uint64_t> b = bit(id);
            if (!b) {
                hooks.failed = "town event: a building past the bit table";
                return kNotReproduced;
            }
            grantable |= *b;
        }
        for (int i = 0; i < game::kBuildingCount; ++i) {
            if (c.allowed[type] & (uint64_t(1) << i)) {
                if (grantable & (uint64_t(1) << i)) mask |= c.included[type * game::kBuildingCount + i];
            } else {
                mask |= uint64_t(1) << i;
            }
        }
        constexpr int kDock = 6;
        if (town.boatX == 0xff) mask |= uint64_t(1) << kDock;
        grantable &= ~mask;
        for (int i = 0; i < game::kBuildingCount; ++i) {
            if (!(grantable & (uint64_t(1) << i))) continue;
            if (adv::BuildBuilding(g, townId, i, false, true, t.w.buy) != 0) {
                hooks.failed = "town event: buildBuilding";
                return kNotReproduced;
            }
            d.rewards.push_back({type + 0x16, i});
            if (int(d.rewards.size()) == kRewardDialogBatch && FlushBuildings(t, town, d, hooks) != 0)
                return kNotReproduced;
        }
        if (!d.rewards.empty() && FlushBuildings(t, town, d, hooks) != 0) return kNotReproduced;
    }
    for (int i = 0; i < 7; ++i) {
        const int32_t bonus = int16_t(e.creatures[i]);
        if (bonus != 0) {
            const int32_t level = game::IsBuildingBuilt(town, 37 + i, true) ? i + 7
                                  : game::IsBuildingBuilt(town, 30 + i, true) ? i
                                                                              : -1;
            if (level >= 0) {
                town.recruits[level] = int16_t(town.recruits[level] + bonus);
                int32_t creature = 0;
                if (typeInTable) {
                    creature = game::kTownCreatures[type][level];
                } else {
                    creature = t.data.dwellingTypeRows[size_t(type) * 14 + size_t(level)];
                }
                // showCreatureRewards' getArmyName takes 0..150 (the low word, unsigned): 150 reads the row past
                // akCreatureTypeTraits' 150 (not ported).
                if (uint16_t(creature) == 150) {
                    hooks.failed = "town event: getArmyName of creature 150 (the row past the table)";
                    return kNotReproduced;
                }
                d.rewards.push_back({0x15, int32_t(uint32_t(bonus) << 16 | uint16_t(creature))});
            }
        }
        if (int(d.rewards.size()) == kRewardDialogBatch && FlushCreatures(t, town, d, hooks) != 0)
            return kNotReproduced;
    }
    if (!d.rewards.empty() && FlushCreatures(t, town, d, hooks) != 0) return kNotReproduced;
    return 0;
}

// The event's kind by isHuman(g_netLocalGamePos) (player 0 outside 0..7), its players by g_curPlayerBit.
bool EventDue(const NewMapGame& g, int32_t p, uint8_t bit, uint8_t humans, uint8_t computers, uint8_t players,
              uint16_t first, uint16_t period) {
    if (!(GuardedHuman(g, p) ? humans : computers)) return false;
    if (!(bit & players)) return false;
    const int32_t day = int16_t(g.date.day + (g.date.week - 1) * 7 + (g.date.month - 1) * 28);
    if (first == day) return true;
    return period && day > first && (day - first) % period == 0;
}

// game::checkForTimeEvent: every timed event for the current player's kind (human or computer) and colour that falls
// on today (the first day, then every period) gives its reward.
// bit: g_curPlayerBit, the player's own but after a moved seat (OORR-Q7-6a: handlePlayerDead's arm keeps the dead
// seat's bit while g_netLocalGamePos is the next human).
int CheckForTimeEvent(Turn& t, int32_t p, TurnHooks& hooks, int32_t bit = -1) {
    NewMapGame& g = t.st.game;
    const uint8_t b = bit >= 0 ? uint8_t(bit) : CurPlayerBit(p);
    for (const map::TimedEvent& e : g.map.map.events)
        if (EventDue(g, p, b, e.humans, e.computers, e.players, e.firstDay, e.period)) {
            ++hooks.timeEvents;
            const game::Doing doing(game::Did::kDayEvent, -1, -1, p, e.text.c_str());
            if (GiveTimeEventReward(t, p, e.resources, e.text, hooks) != 0) return kNotReproduced;
        }
    return 0;
}

// game::checkForTownEvent: the same for the town events; giveTownEventReward gives the time reward and the town's
// (town::giveEventReward) when the current player owns the town.
int CheckForTownEvent(Turn& t, int32_t p, TurnHooks& hooks, int32_t bit = -1) {
    NewMapGame& g = t.st.game;
    const uint8_t b = bit >= 0 ? uint8_t(bit) : CurPlayerBit(p);
    const std::vector<map::TownEvent>& events = g.map.map.objects.townEvents;
    for (size_t i = 0; i < events.size(); ++i) {
        const map::TownEvent& e = events[i];
        const map::TownTimedEvent& te = e.event;
        if (!EventDue(g, p, b, te.humans, te.computers, te.players, te.firstDay, te.period)) continue;
        if (size_t(e.town) >= g.towns.size()) {  // getTown past the towns
            hooks.failed = "town event: a town past the towns";
            return kNotReproduced;
        }
        if (g.towns[size_t(e.town)].owner != p) continue;
        ++hooks.townEvents;
        const game::Doing doing(game::Did::kTownEvent, -1, e.town, p, te.text.c_str());
        if (GiveTimeEventReward(t, p, te.resources, te.text, hooks) != 0) return kNotReproduced;
        if (GiveEventReward(t, e.town, e, hooks) != 0) return kNotReproduced;
    }
    return 0;
}

// startAITheme GOG 0x4c6f40: "AITheme%d" of random(1, 3) - 1.
// The sound policy keeps the call's random draw here; the playback goes to the sound sink (h3/av/game_sound.h).
void StartAiTheme(map::NewMapGame& g) {
    // rng: GOG 0x4c6f90 0x4c751d (startAITheme inlined in turnOnAIMusic and nextPlayer)
    const int32_t drawn = g.rng.Range(1, 3);
    // not ported here: soundManager::startMP3 0x59acb0 (the playback: the sink's, h3_game's playback host)
    if (av::GameSoundSink* s = av::GameSound()) s->PlayAiTheme(drawn);
}

// game::turnOnAIMusic GOG 0x4c6f80: the AI theme; the sound manager's m_playSounds 0 (the sink's).
void TurnOnAiMusic(map::NewMapGame& g) {
    StartAiTheme(g);
    if (av::GameSoundSink* s = av::GameSound()) s->SetPlaySounds(0);
}

// game::showComputerScreen GOG 0x4ca5b0: no game state.
// The adventure window's widgets off and the map redrawn (with blackoutComputer, a computer's turn drawn as if local,
// the local flag cleared after) and the heroes' logo: the screen's half is h3/ui/advmap/computer_screen.h
// (TurnHooks::showComputerScreen, h3_game's).
void ShowComputerScreen() {}

// game::cancelComputerScreen GOG 0x4ca530: complete drawing on again.
// The radar and the widgets: h3/ui/advmap/computer_screen.h (TurnHooks::cancelComputerScreen, h3_game's).
void CancelComputerScreen(AiSession& session) { session.adv.completeDrawEnabled = 1; }

// game::turnOffAIMusic GOG 0x4c6fd0: the sound manager's m_playSounds 1 (the sink's).
void TurnOffAiMusic() {
    if (av::GameSoundSink* s = av::GameSound()) s->SetPlaySounds(1);
}

// game::waitForPlayer GOG 0x4ca840 (text, player): with g_blackoutPlayer, more than one human player (g_numHumanPlayers)
// and no network, the screen goes black (the heroes' logo), NewWeek.wav plays and a dialog with the player's flag waits
// for a click: normalDialog(text, 1, -1, -1, 10, player, ...), recorded.
void WaitForPlayer(const TurnData& data, AiTurnHooks& ai, TurnHooks& hooks, const std::string& text, int32_t player) {
    if (!data.blackoutPlayer || data.numHumanPlayers <= 1 || data.remoteOn) return;
    // The screen (h3/ui/advmap/computer_screen.h, h3_game's): the blackout, the sounds and the dialog itself.
    if (hooks.waitForPlayer) return hooks.waitForPlayer(text, player);
    // Headless: the dialog (normalDialog GOG 0x4f6570) is recorded.
    Normal(ai, text, {1, -1, -1, 10, player, -1, 0, -1, 0, -1, 0});
}

}  // namespace

void ClearEventRecords(NewMapGame& g, int32_t player) {
    const uint8_t id = uint8_t(player);
    const size_t n = g.shroudRecords.size() + g.showHeroRecords.size() + g.playRecords.size();
    size_t i = 0;
    while (i < n && RecordPlayer(g, i) != id) ++i;
    if (i == n) return;
    while (i < n && RecordPlayer(g, i) == id) ++i;
    size_t k = std::min(i, g.shroudRecords.size());
    g.shroudRecords.erase(g.shroudRecords.begin(), g.shroudRecords.begin() + ptrdiff_t(k));
    i -= k;
    k = std::min(i, g.showHeroRecords.size());
    g.showHeroRecords.erase(g.showHeroRecords.begin(), g.showHeroRecords.begin() + ptrdiff_t(k));
    i -= k;
    g.playRecords.erase(g.playRecords.begin(), g.playRecords.begin() + ptrdiff_t(i));
    g.playRecords.before = g.shroudRecords.size() + g.showHeroRecords.size();  // GF-IO-26
}

void TurnOnAiMusicAtOpen(map::NewMapGame& g) { TurnOnAiMusic(g); }
// ui only: game::cancelComputerScreen GOG 0x4ca530 - startLocalPlayerTurn's screen part (the host's cancelComputerScreen)
void StartLocalTurnAiTheme(map::NewMapGame& g) { StartAiTheme(g); }

int32_t NextOfKind(const model::Game& g, int32_t pos, bool human) {
    const int32_t count = g.PlayerCount();
    while (++pos < count) {
        const model::Player p = g.PlayerAt(pos);
        if (!p.IsDead() && p.IsHuman() == human) break;
    }
    return pos < count ? pos : count;
}

int AdvanceTurn(const model::Game& g, int32_t prev, const std::function<int()>& newDay, int32_t& next) {
    const int32_t count = g.PlayerCount();
    bool lastWasHuman = g.PlayerAt(prev).IsHuman();
    int32_t pos = prev;
    do {
        pos = NextOfKind(g, pos, lastWasHuman);
        if (pos == count) {
            lastWasHuman = !lastWasHuman;
            if (lastWasHuman && newDay) {
                const int v = newDay();
                if (v != 0) return v;
            }
            pos = -1;
        }
    } while (pos == -1);
    next = pos;
    return 0;
}

int32_t FirstHuman(const model::Game& g) {
    int32_t p = 0;
    while (p < g.PlayerCount() && !g.PlayerAt(p).IsHuman()) ++p;
    return p;
}

std::string PlayerTurnText(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, int32_t p) {
    Turn t(st, data, session, ai, p);
    const std::string name = game::GetPlayerName(st.game, p, t.w.vc);
    t.Keep();
    const std::vector<std::string>* general = data.ai->general;
    char buf[4096];
    std::snprintf(buf, sizeof buf, general && general->size() > 14 ? (*general)[14].c_str() : "", name.c_str());
    return buf;
}

std::optional<std::string> RecordTurnText(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai,
                                          int32_t p) {
    Turn t(st, data, session, ai, p);
    std::optional<std::string> name;
    if (!map::IsOverlaid(p)) {
        name = game::GetPlayerName(st.game, p, t.w.vc);
        t.Keep();
    } else {
        map::OverlaidPlayer ov(st.game, p);
        name = OverlaidName(ov, t.w.vc);
    }
    if (!name) return std::nullopt;
    return TurnText(data, *name);
}

bool SetupFirstPlayer(GameState& st, const TurnData& data, AiSession& session, int32_t* playerTurn) {
    const model::Game m = model::GameOf(st.game);
    const int32_t p = FirstHuman(m);
    if (p == m.PlayerCount()) return false;
    st.currentPlayer = p;
    if (playerTurn) *playerTurn = p;
    // g_mapVisibilityBit of getLocalPlayerGamePos: in a hot seat game the new current player (human), else
    // g_localGamePos.
    const int32_t local = data.mpProtocol == 3 ? p : data.localGamePos;
    session.visibilityBit = uint16_t(uint8_t(1u << (local & 31)));
    session.curWatchPlayer = local;
    return true;
}

int StartEvents(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, TurnHooks& hooks) {
    const int32_t p = st.currentPlayer;
    constexpr int32_t kNewDaySampleTime = 30000;
    av::LaunchSample("newday.wav", kNewDaySampleTime, av::kSampleChannel);  // oldmain's, before the events
    Turn t(st, data, session, ai, p);
    if (CheckForTimeEvent(t, p, hooks) != 0 || CheckForTownEvent(t, p, hooks) != 0) {
        if (!hooks.failed) hooks.failed = "checkForTownEvent";
        return kNotReproduced;
    }
    return 0;
}

namespace {
// doNewTurn after its checks for g_currentPlayer p (the turn's p, or the seat handleRemoteDeadPlayerExit moved to):
// the events, the screen, the death countdown's text (its dialog only for a local human), the hero / town context and
// the new week's message. localHuman: the re-test of isLocalHuman after the checks (m_playSounds, the countdown's
// dialog).
int NewTurnAfterChecks(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, TurnHooks& hooks,
                       Turn& t, int32_t p, bool localHuman, int32_t curPlayerBit = -1) {
    NewMapGame& g = st.game;
    const bool overlaid = map::IsOverlaid(p);
    if (CheckForTimeEvent(t, p, hooks, curPlayerBit) != 0 || CheckForTownEvent(t, p, hooks, curPlayerBit) != 0) {
        if (!hooks.failed) hooks.failed = "checkForTownEvent";
        return kNotReproduced;
    }
    // host: newTurnScreen - advManager::setInitialMapOrigin GOG 0x419990 (Game::InitialOrigin), redrawAdvScreen,
    // the bottom view.
    // host: newTurnScreen - advManager::redrawAdvScreen GOG 0x417420 (0, 0)

    // host: newTurnScreen - advManager::overrideBottomView GOG 0x415d60 (BOTTOM_VIEW_1, -1)
    // host: newTurnScreen - advManager::updBottomView GOG 0x415de0 (1, 1, 0), after overrideBottomView(BOTTOM_VIEW_1).
    // host: newTurnScreen - TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 (1, 1) before setInitialMapOrigin
    hooks.newTurnLocalHuman = localHuman;
    if (hooks.newTurnScreen) hooks.newTurnScreen(t.w.hc);
    using namespace map::player_field;
    map::OverlaidPlayer ov(g, p);
    int8_t countdown = 0;
    if (!overlaid) {
        countdown = int8_t(st.rest.players[size_t(p)].raw[kRecordDeathCountDown]);
    } else {
        const std::optional<int8_t> c = ov.I8(kDeathCountDown);
        if (!c) {
            hooks.failed = "doNewTurn: an overlaid player's death countdown (unknown memory)";
            return kNotReproduced;
        }
        countdown = *c;
    }
    std::string gText;  // g_text [0x6973d8]: what this call last formatted there
    if (countdown >= 0) {
        std::string name;
        if (!overlaid) {
            name = game::GetPlayerName(g, p, t.w.vc);
        } else {
            const std::optional<std::string> n = OverlaidName(ov, t.w.vc);  // g_currentPlayer->getName()
            if (!n) {
                hooks.failed = "doNewTurn: an overlaid player's name (unknown memory)";
                return kNotReproduced;
            }
            name = *n;
        }
        char buf[4096];
        if (countdown == 1)
            std::snprintf(buf, sizeof buf, Text(data.arrayText, kNewTurn + 1).c_str(), name.c_str());
        else
            std::snprintf(buf, sizeof buf, Text(data.arrayText, kNewTurn).c_str(), name.c_str(), int32_t(countdown));
        gText = buf;
        if (localHuman) {
            Normal(ai, buf, {1, -1, -1, 10, p, -1, 0, -1, 0, -1, 0});
            ++hooks.messages;
        }
    }
    // Inlined here: advManager::deactivateCurrHero GOG 0x4175a0 (0), then the first mobile hero or the first town.
    adv::HeroContextWorld& hc = t.w.hc;
    int r = 0;
    if (!overlaid) {
        if (adv::DemobilizeCurrHero(hc, false, false) != 0) {
            hooks.failed = "deactivateCurrHero";
            return kNotReproduced;
        }
        g.players[size_t(p)].currentHero = -1;
        const std::optional<int32_t> next = adv::NextHero(hc, p);
        if (!next) {
            hooks.failed = "nextHero";
            return kNotReproduced;
        }
        if (*next >= 0)
            r = adv::SetHeroContext(hc, *next, 0, false, true);
        else if (g.playerTowns[size_t(p)].count > 0)
            r = adv::SetTownContext(hc, g.playerTowns[size_t(p)].towns[0], false, true);
    } else {
        // The same over the overlaid record: its m_currHeroId, hero list, current town and first town in the game
        // object's bytes, laid into a PlayerState for the context (HeroContextWorld::overlaidRecord) and written back.
        if (session.adv.curHeroMobile) {
            const std::optional<int32_t> id = ov.I32(kCurrentHero);
            if (!id) {
                hooks.failed = "doNewTurn: an overlaid player's current hero (unknown memory)";
                return kNotReproduced;
            }
            if (adv::DemobilizeHero(hc, *id, false) != 0) {
                hooks.failed = "deactivateCurrHero";
                return kNotReproduced;
            }
        }
        if (!ov.PutI32(kCurrentHero, -1)) {
            hooks.failed = "doNewTurn: an overlaid player's current hero (unknown memory)";
            return kNotReproduced;
        }
        map::PlayerState rec;
        const std::optional<int8_t> heroCount = ov.I8(kHeroCount), currentTown = ov.I8(kCurrentTown),
                                    townCount = ov.I8(kTownCount);
        if (!heroCount || !currentTown || !townCount) {
            hooks.failed = "doNewTurn: an overlaid player's lists (unknown memory)";
            return kNotReproduced;
        }
        rec.heroCount = *heroCount;
        rec.currentHero = -1;
        rec.currentTown = *currentTown;
        for (int i = 0; i < std::min<int>(rec.heroCount, kListedHeroes); ++i) {
            const std::optional<int32_t> id = ov.I32(kHeroes + uint32_t(sizeof(int32_t)) * uint32_t(i));
            if (!id) {
                hooks.failed = "doNewTurn: an overlaid player's heroes (unknown memory)";
                return kNotReproduced;
            }
            rec.heroes[size_t(i)] = *id;
        }
        hc.overlaidRecord = &rec;
        hc.overlaidLocalHuman = localHuman;
        // playerData::nextHero over more than 8 heroes reads the record's fields after the list: NextHero refuses.
        const std::optional<int32_t> next = adv::NextHero(hc, p);
        if (!next) {
            hc.overlaidRecord = nullptr;
            hooks.failed = "nextHero";
            return kNotReproduced;
        }
        if (*next >= 0) {
            r = adv::SetHeroContext(hc, *next, 0, false, true);
        } else if (*townCount > 0) {
            const std::optional<int8_t> town = ov.I8(kTowns);
            if (!town) {
                hc.overlaidRecord = nullptr;
                hooks.failed = "doNewTurn: an overlaid player's towns (unknown memory)";
                return kNotReproduced;
            }
            r = adv::SetTownContext(hc, *town, false, true);
        }
        hc.overlaidRecord = nullptr;
        if (!ov.PutI32(kCurrentHero, rec.currentHero) || !ov.PutU8(kCurrentTown, uint8_t(rec.currentTown))) {
            hooks.failed = "doNewTurn: an overlaid player's current hero or town (unknown memory)";
            return kNotReproduced;
        }
    }
    session.visibilityBit = hc.visibilityBit;
    if (r != 0) {
        hooks.failed = "the context";
        return kNotReproduced;
    }
    // host: nextHeroButton - advManager::checkDimNextHeroBut GOG 0x419450.
    if (hooks.nextHeroButton) hooks.nextHeroButton(hc);
    // The new week's or month's message (not on the first day of the game).
    const int done = t.w.es.gameOver ? kStop : 0;  // the adventure manager's loop ends after doNewTurn
    if (g.date.day != 1 || (g.date.month == 1 && g.date.week == 1)) {
        TurnOffAiMusic();
        return done;
    }
    if (g.weekType == -1) return done;
    // The month's or the week's creature name: doNewTurn reads akCreatureTypeTraits[id].name for 0 <= id <= 150
    // (0x4ccbad / 0x4ccc09 / 0x4cccc8: jg 0x96), "" otherwise. 150 is one past the table's 150 rows: the bytes after
    // it in the image's data, not the game's: refused (a hacked save's value; round 9).
    const bool monthMessage = g.date.week == 1 && g.weekType == 0;
    if ((monthMessage && g.monthType == 1 && g.monthCreature == 150) ||
        (!monthMessage && g.weekType == 1 && g.weekCreature == 150)) {
        hooks.failed = "a month or week creature 150 (one past the creature table)";
        return kNotReproduced;
    }
    // The month's or the week's name: g_monthNames[10] (0x6a79c4) and g_weekNames[15] are read without a check; an
    // index outside them (a hacked save) reads the text globals after the array, not arraytxt's next lines: refused.
    if ((monthMessage && g.monthType == 0 && (g.monthCreature < 0 || g.monthCreature > 9)) ||
        (!monthMessage && g.weekType == 0 && (g.weekCreature < 0 || g.weekCreature > 14))) {
        hooks.failed = "a month or week name index outside g_monthNames / g_weekNames";
        return kNotReproduced;
    }
    std::string text;
    const std::vector<std::string>* at = data.arrayText;
    char buf[4096];
    if (g.date.week == 1 && g.weekType == 0) {
        if (g.monthType == 0) {
            std::snprintf(buf, sizeof buf, Text(at, kNewTurn + 2).c_str(),
                          Text(at, kMonthNames + size_t(g.monthCreature)).c_str());
        } else if (g.monthType == 1) {
            std::string name = ArmyName(*data.ai, g.monthCreature, 1);
            std::string cap = name;
            if (!cap.empty()) cap[0] = char(std::toupper(uint8_t(cap[0])));
            std::snprintf(buf, sizeof buf, Text(at, kNewTurn + 3).c_str(), name.c_str(), cap.c_str());
        } else {
            std::snprintf(buf, sizeof buf, "%s", Text(at, kNewTurn + 4).c_str());
        }
    } else if (g.weekType == 0) {
        std::snprintf(buf, sizeof buf, Text(at, kNewTurn + 5).c_str(),
                      Text(at, kWeekNames + size_t(g.weekCreature)).c_str());
    } else if (g.weekType == 1) {
        const std::string name = ArmyName(*data.ai, g.weekCreature, 1);
        std::snprintf(buf, sizeof buf, Text(at, kNewTurn + 6).c_str(), name.c_str(), name.c_str());
    } else if (g.weekType == 2) {
        const std::vector<game::CreatureInfo>& c = *data.ai->creatures;
        std::snprintf(buf, sizeof buf, Text(at, kNewTurn + 7).c_str(), c[kImp].nameSingular.c_str(),
                      c[kImp].nameSingular.c_str(), c[kImp].grow, c[kFamiliar].nameSingular.c_str(), c[kImp].grow);
    } else {
        // A week type past 2 (a hex-edited save) formats nothing: the dialog shows what g_text still holds, the
        // death countdown's message of this call (0x4cc987 formats it into the same buffer). An older message (no
        // countdown this turn) is whatever the game formatted last: not modelled, empty.
        std::snprintf(buf, sizeof buf, "%s", gText.c_str());
    }
    // turnOffAIMusic, then launchSample("newmonth.wav" in the month's first week, else "newweek.wav", 30000, 3)
    // before the message.
    TurnOffAiMusic();
    constexpr int32_t kNewTurnSampleTime = 30000;
    av::LaunchSample(g.date.week == 1 ? "newmonth.wav" : "newweek.wav", kNewTurnSampleTime, av::kSampleChannel);
    // host: defaultPointer - mouseManager::setPointer GOG 0x50cca0 (0, DEFAULT_SET)
    if (hooks.defaultPointer) hooks.defaultPointer(0);
    // host: backgroundAnimation - TAdventureMapWindow::setBackgroundAnimation (inlined, m_animateInBackground)
    if (hooks.backgroundAnimation) hooks.backgroundAnimation(1);
    Normal(ai, buf, {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0});
    if (hooks.backgroundAnimation) hooks.backgroundAnimation(0);
    ++hooks.messages;
    return done;
}
}  // namespace

int DoNewTurn(GameState& st, const TurnData& data, AiSession& session, AiTurnHooks& ai, TurnHooks& hooks) {
    NewMapGame& g = st.game;
    const int32_t p = st.currentPlayer;
    Turn t(st, data, session, ai, p);
    const std::optional<bool> human = RecordHuman(st, p);  // g_currentPlayer->isHuman()
    if (!human) {
        hooks.failed = "doNewTurn: an overlaid player's isHuman (unknown memory)";
        return kNotReproduced;
    }
    if (!*human) {
        if (CheckForTimeEvent(t, p, hooks) != 0 || CheckForTownEvent(t, p, hooks) != 0) {
            if (!hooks.failed) hooks.failed = "checkForTownEvent";
            return kNotReproduced;
        }
        return 0;
    }
    if (map::IsOverlaid(p)) {
        const std::optional<bool> local = RecordLocalHuman(st, p);
        if (!local) {
            hooks.failed = "doNewTurn: an overlaid player's isLocalHuman (unknown memory)";
            return kNotReproduced;
        }
        if (!*local) return 0;
    } else if (!IsLocal(st, p)) {
        return 0;
    }
    const bool overlaid = map::IsOverlaid(p);
    int checks = 0;
    if (!overlaid) {
        checks = game::NewTurnChecks(g, t.w.vc);
    } else {
        // NewTurnChecks' body (its guard, g_currentPlayer a local human, is doNewTurn's own above).
        game::CheckForTimeLimitExpired(g, t.w.vc);
        if (game::CheckForTotalResources(g, t.w.vc) == kNotReproduced || game::CheckForTimeSurvival(g) == kNotReproduced)
            checks = kNotReproduced;
        else
            checks = game::CheckEndGame(g, 0, t.w.vc);
    }
    t.Keep();
    if (checks != 0) {
        hooks.failed = "doNewTurn's checks";
        return kNotReproduced;
    }
    // checkEndGame -> playerDead of this machine's banished human in a network game -> handleRemoteDeadPlayerExit
    // GOG 0x4f4c00 moves g_netLocalGamePos / g_currentPlayer to the next human (a remote one): the rest of doNewTurn
    // works on that seat (OORR-Q7-6; the host's remoteDeadPlayerExit sets st.currentPlayer).
    const int32_t moved = st.currentPlayer;
    if (moved == p) return NewTurnAfterChecks(st, data, session, ai, hooks, t, p, true);
    if (map::IsOverlaid(moved)) {
        hooks.failed = "doNewTurn: the seat moved outside 0..7";
        return kNotReproduced;
    }
    int r = 0;
    st.game.lastSeed = t.w.lev.lastSeed;  // the checks' draws, before the new seat's worlds take the seed
    {
        Turn next(st, data, session, ai, moved);
        // g_gameOver / g_defeatedAllPlayers / g_normalVictory are globals in the original: the checks' end of the game
        // (the dead human's checkEndGame) holds for the moved seat's part too (its kStop: the adventure loop ends).
        next.w.es.gameOver = t.w.es.gameOver;
        next.w.es.defeatedAllPlayers = t.w.es.defeatedAllPlayers;
        next.w.es.normalVictory = t.w.es.normalVictory;
        r = NewTurnAfterChecks(st, data, session, ai, hooks, next, moved, IsLocalHuman(st, moved),
                               t.w.vc.curPlayerBitAfterExit);
    }
    t.w.lev.lastSeed = st.game.lastSeed;  // the first turn's ~Turn would put back its own seed
    return r;
}

namespace {

// game::nextPlayer GOG 0x4c6fe0 from an overlaid player (g_netLocalGamePos outside 0..7, h3/map/overlaid_player.h): the
// same steps in the original's order with g_currentPlayer's fields read and written in the game object's bytes. The
// loop `while (++pos < 8)` starts past 7, so the turn goes to prev + 1 (another overlaid player, no perDay); its
// heroes', tavern heroes' and garrison heroes' movement refilled through the ids the overlaid bytes name
// (m_heroes[id] unchecked: an id outside 0..155 writes outside the heroes - refused), the computer's or the human's
// arm by the new record's isLocalHuman, the network arm's isHuman(pos) guard reading player 0 (GOG 0x4c7594). A
// negative player (the world map's bytes) is refused at its first read. 0, kStop or kNotReproduced (hooks.failed).
// not needed: normalDialogTimeOut GOG 0x4f6530 - the solo mode's question needs weekSave (perDay ran), which an
// overlaid player's turn (prev + 1, no perDay) never has.
int NextPlayerOverlaid(GameState& st, adv::NewDayContext& dc, const TurnData& data, AiSession& session,
                       AiTurnHooks& ai, TurnHooks& hooks, bool& dayPassed) {
    // GF-IO-26: a record pushed past a poisoned m_eventRecords block during the turn that ends: the original's heap is
    // corrupt from that push on (it faults at some later heap call), so the game is refused at the turn's change.
    if (st.game.playRecords.overrun) {
        hooks.failed = "a record pushed past m_eventRecords' poisoned block (GF-IO-26: heap corruption)";
        return kNotReproduced;
    }
    using namespace map::player_field;
    NewMapGame& g = st.game;
    const int32_t prev = st.currentPlayer;
    auto unknown = [&](const char* what) {
        hooks.failed = what;
        return kNotReproduced;
    };
    {
        Turn t(st, data, session, ai, prev);
        const int checks = game::EndOfTurnVictoryChecks(g, t.w.vc);
        t.Keep();
        if (checks != 0) return unknown("the end-of-turn checks");
        if (t.w.es.gameOver) return kStop;
        map::OverlaidPlayer ov(g, prev);
        for (uint32_t i = 0; i < kTavernHeroCount; ++i) {  // g_currentPlayer->m_recruits[i]: m_flags &= ~reserved
            const std::optional<int32_t> id = ov.I32(kTavernHeroes + uint32_t(sizeof(int32_t)) * i);
            if (!id) return unknown("nextPlayer: an overlaid player's tavern heroes (unknown memory)");
            if (*id == -1) continue;
            if (*id < 0 || size_t(*id) >= g.heroes.size())
                return unknown("nextPlayer: an overlaid tavern hero id outside the heroes (a write outside them)");
            g.heroes[size_t(*id)].flags &= ~kRecruitReserved;
        }
        const std::optional<bool> wasLocalHuman = ov.LocalHuman();
        if (!wasLocalHuman) return unknown("nextPlayer: an overlaid player's isLocalHuman (unknown memory)");
        if (*wasLocalHuman && hooks.turnDurationClear) hooks.turnDurationClear();
        if (*wasLocalHuman && data.autosave) {
            // L1-04: saveGame's advManager::demobilizeCurrHero(0, 1) first, as in the normal arm (the overlaid
            // record's m_currHeroId, read only when a hero is mobile).
            if (session.adv.curHeroMobile) {
                const std::optional<int32_t> id = ov.I32(kCurrentHero);
                if (!id) return unknown("nextPlayer: an overlaid player's current hero (unknown memory)");
                if (adv::DemobilizeHero(t.w.hc, *id, true) != 0) return unknown("the autosave's demobilizeCurrHero");
            }
            // host: autosave — game::saveGame GOG 0x4beea0 (the file written by the host)
            // host: autosave — advManager::drawRolloverText GOG 0x40b0e0 ("Autosaving..." before the save, "" after)
            if (hooks.autosave) hooks.autosave(prev);
        }
        // m_players[g_netLocalGamePos].m_deathCountDown > 0: decremented.
        const std::optional<int8_t> countdown = ov.I8(kDeathCountDown);
        if (!countdown) return unknown("nextPlayer: an overlaid player's death countdown (unknown memory)");
        if (*countdown > 0) ov.PutU8(kDeathCountDown, uint8_t(*countdown - 1));
        // Inlined here: advManager::deactivateCurrTown GOG 0x417570 (0): g_currentPlayer->m_currTownId = 0xff.
        if (!ov.PutU8(kCurrentTown, kNoTown)) return unknown("nextPlayer: an overlaid player's current town (unknown memory)");
        // Inlined here: advManager::deactivateCurrHero GOG 0x4175a0 (0): demobilizeCurrHero(0, 0) (getCurrHeroId:
        // g_currentPlayer->m_currHeroId), then -1.
        if (session.adv.curHeroMobile) {
            const std::optional<int32_t> id = ov.I32(kCurrentHero);
            if (!id) return unknown("nextPlayer: an overlaid player's current hero (unknown memory)");
            if (adv::DemobilizeHero(t.w.hc, *id, false) != 0) return unknown("deactivateCurrHero");
        }
        if (!ov.PutI32(kCurrentHero, -1)) return unknown("nextPlayer: an overlaid player's current hero (unknown memory)");
    }
    {
        // lastWasHuman = m_players[pos].isHuman(); the loop: ++pos < 8 fails at once past 7.
        const std::optional<bool> human = map::OverlaidPlayer(g, prev).Human();
        if (!human) return unknown("nextPlayer: an overlaid player's isHuman (unknown memory)");
        if (prev < 0) return unknown("nextPlayer: the loop from a player below 0 (m_playerDisabled before the array)");
    }
    const int32_t p = prev + 1;
    st.currentPlayer = p;
    map::OverlaidPlayer ov(g, p);
    const std::optional<bool> newHuman = ov.Human();
    if (!newHuman) return unknown("nextPlayer: the next overlaid player's isHuman (unknown memory)");
    // CTurnUpdateMsg to every player through the host: a computer's turn starts.
    // host: netTurnUpdate - transmitRemoteData GOG 0x5545f0 (&msg, 0x7f, false, true).
    if (data.remoteOn && !*newHuman && hooks.netTurnUpdate) hooks.netTurnUpdate(p);
    ClearEventRecords(g, p);  // clearEventRecords((char)pos)
    const game::HeroWorld hw = map::HeroWorldOf(g, false);
    auto refill = [&](int32_t id) -> bool {
        game::HeroState& h = g.heroes[size_t(id)];
        const std::optional<int32_t> m = game::CalcMaxMovement(h, *data.ai->tables, hw);
        if (!m) return false;
        h.maxMovement = h.movement = *m;
        return mod::RecordAfterRefill(h, *m, *data.ai->tables, hw);  // SoD_SP: 0x4c70b0, 0x4c7103, 0x4c717b
    };
    auto inHeroes = [&](int32_t id) { return id >= 0 && size_t(id) < g.heroes.size(); };
    // The record is read again at each step: a refill may write the bytes it lies over.
    for (int32_t i = 0;; ++i) {
        const std::optional<int8_t> count = ov.I8(kHeroCount);
        if (!count) return unknown("nextPlayer: an overlaid player's hero count (unknown memory)");
        if (i >= *count) break;
        const std::optional<int32_t> id = ov.I32(kHeroes + uint32_t(sizeof(int32_t)) * uint32_t(i));
        if (!id) return unknown("nextPlayer: an overlaid player's heroes (unknown memory)");
        if (!inHeroes(*id)) return unknown("nextPlayer: an overlaid hero id outside the heroes (a write outside them)");
        if (!refill(*id)) return unknown("getMobility");
    }
    for (uint32_t i = 0; i < kTavernHeroCount; ++i) {
        const std::optional<int32_t> id = ov.I32(kTavernHeroes + uint32_t(sizeof(int32_t)) * i);
        if (!id) return unknown("nextPlayer: an overlaid player's tavern heroes (unknown memory)");
        if (*id == -1) continue;
        if (!inHeroes(*id)) return unknown("nextPlayer: an overlaid tavern hero id outside the heroes");
        if (!refill(*id)) return unknown("getMobility");
    }
    for (int32_t i = 0;; ++i) {
        const std::optional<int8_t> count = ov.I8(kTownCount);
        if (!count) return unknown("nextPlayer: an overlaid player's town count (unknown memory)");
        if (i >= *count) break;
        const std::optional<int8_t> townId = ov.I8(kTowns + uint32_t(i));
        if (!townId) return unknown("nextPlayer: an overlaid player's towns (unknown memory)");
        // getTown(-1) is NULL and the garrison's read faults (GOG 0x4c7473); another id past the towns: unknown memory.
        if (*townId < 0 || size_t(*townId) >= g.towns.size())
            return unknown("nextPlayer: a town list entry past the towns");
        const int32_t garrison = g.towns[size_t(*townId)].garrisonHero;
        if (garrison >= 0) {
            if (!inHeroes(garrison) || !refill(garrison)) return unknown("getMobility");
            g.heroes[size_t(garrison)].isSleeping = 0;
        }
    }
    if (!mod::RecordUnownedHeroes(g.heroes, *data.ai->tables, hw)) return unknown("getMobility");  // SoD_SP: 0x4c7196
    const std::optional<bool> localHuman = ov.LocalHuman();
    if (!localHuman) return unknown("nextPlayer: the next overlaid player's isLocalHuman (unknown memory)");
    if (!*localHuman) {
        // host: defaultPointer - mouseManager::setPointer GOG 0x50cca0 (2, DEFAULT_SET)
        if (hooks.defaultPointer) hooks.defaultPointer(2);
        // by design: advManager::hideRoute GOG 0x419300 (1, 0, 1) - not called: g_currentPlayer is a computer and
        // g_aiHeroMoveActive is 0 between the turns (philAI's moveHero clears it), so its owner test returns at once.
        TurnOnAiMusic(g);
        // host: noDialogMenus — setNoDialogMenus GOG 0x4f81e0 (0).
        if (hooks.noDialogMenus) hooks.noDialogMenus(0);
        ShowComputerScreen();
        // host: showComputerScreen - advManager::overrideBottomView GOG 0x415d60 (BOTTOM_VIEW_8, then DEFAULT)
        // host: showComputerScreen - heroWindow::getWidget GOG 0x5feff0 (the inlined setComputerScreenWidgetsEnabled)
        if (hooks.showComputerScreen) hooks.showComputerScreen();
        session.adv.completeDrawEnabled = 0;
        // The network arm: isHuman(g_netLocalGamePos) inlined with its guard - player 0's record (GOG 0x4c7594).
        if (data.remoteOn && GuardedHuman(g, p)) {
            if (!hooks.transmitSaveGame || !hooks.adventureControl || !hooks.playerDrop || !hooks.playerTurn)
                return unknown("nextPlayer: the game's transfer (no session)");
            bool makeOrig = false;
            *hooks.adventureControl = 0;
            int32_t toWho = p;
            if (*hooks.playerDrop) {
                toWho = kToAllPlayers;
                *hooks.playerDrop = 0;
            }
            game::VictoryContext vc;
            adv::OwnershipContext oc;
            oc.localPlayer = p;
            vc.own = &oc;
            vc.mpProtocol = data.mpProtocol;
            vc.localGamePos = data.localGamePos;
            if (game::IsLastHuman(g, game::LocalPlayerGamePos(g, vc))) {
                toWho = kToAllPlayers;
                *hooks.playerDrop = 0;
                makeOrig = true;
            }
            const int sent = hooks.transmitSaveGame(toWho, makeOrig);
            if (sent < 0) return unknown("transmitSaveGame");
            if (sent == 0 && *hooks.playerDrop) {  // handed on again from the old player
                st.currentPlayer = prev;
                *hooks.playerDrop = 0;
                return NextPlayer(st, dc, data, session, ai, hooks, dayPassed);
            }
            if (hooks.updateRadar) hooks.updateRadar();
            *hooks.playerTurn = p;
        }
    } else {
        // host: noDialogMenus — setNoDialogMenus GOG 0x4f81e0 (1).
        if (hooks.noDialogMenus) hooks.noDialogMenus(1);
        // host: flushInput — inputManager::flush GOG 0x4ec570.
        if (hooks.flushInput) hooks.flushInput();
        // g_mapVisibilityBit = g_curPlayerBit, g_curWatchPlayer = pos.
        session.visibilityBit = CurPlayerBit(p);
        session.curWatchPlayer = p;
        if (data.blackoutPlayer && data.numHumanPlayers > 1) {
            const std::optional<std::string> text = RecordTurnText(st, data, session, ai, p);
            if (!text) return unknown("nextPlayer: the overlaid player's turn text (unknown memory or past its buffer)");
            WaitForPlayer(data, ai, hooks, *text, p);
            ++hooks.messages;
        }
        CancelComputerScreen(session);
        if (hooks.cancelComputerScreen) hooks.cancelComputerScreen();
    }
    if (*localHuman && hooks.turnDurationStart) hooks.turnDurationStart();
    const int v = DoNewTurn(st, data, session, ai, hooks);
    if (*localHuman && hooks.forceNewHover) hooks.forceNewHover();
    return v;
}

}  // namespace

int NextPlayer(GameState& st, adv::NewDayContext& dc, const TurnData& data, AiSession& session, AiTurnHooks& ai,
               TurnHooks& hooks, bool& dayPassed) {
    // GF-IO-26: a record pushed past a poisoned m_eventRecords block during the turn that ends: the original's heap is
    // corrupt from that push on (it faults at some later heap call), so the game is refused at the turn's change.
    if (st.game.playRecords.overrun) {
        hooks.failed = "a record pushed past m_eventRecords' poisoned block (GF-IO-26: heap corruption)";
        return kNotReproduced;
    }
    NewMapGame& g = st.game;
    dayPassed = false;
    if (map::IsOverlaid(st.currentPlayer)) return NextPlayerOverlaid(st, dc, data, session, ai, hooks, dayPassed);
    const int32_t prev = st.currentPlayer;
    {
        Turn t(st, data, session, ai, prev);
        const int checks = game::EndOfTurnVictoryChecks(g, t.w.vc);
        t.Keep();
        if (checks != 0) {
            hooks.failed = "the end-of-turn checks";
            return kNotReproduced;
        }
        if (t.w.es.gameOver) return kStop;
        const int32_t local = t.w.vc.own->localPlayer;  // g_netLocalGamePos
        if (!model::GameOf(g).IsPlayer(local)) {
            hooks.failed = "the end-of-turn checks";
            return kNotReproduced;
        }
        // m_recruits[i]'s m_heroes[id].m_flags unchecked (GOG 0x4c6fe0): an id outside the heroes (a hacked save)
        // writes into the game object past them - refused, as NextPlayerOverlaid does (GF-GAME-12).
        for (int32_t id : g.players[size_t(prev)].tavernHeroes)
            if (id != -1 && (id < 0 || size_t(id) >= g.heroes.size())) {
                hooks.failed = "nextPlayer: a tavern hero id outside the heroes (a write outside them)";
                return kNotReproduced;
            }
        for (int32_t id : g.players[size_t(prev)].tavernHeroes)
            if (id != -1) g.heroes[size_t(id)].flags &= ~kRecruitReserved;
        // CTurnDuration::clear GOG 0x557d60 through the host (the real-time timer is the screen's).
        if (IsLocalHuman(st, prev) && hooks.turnDurationClear) hooks.turnDurationClear();
        // game::saveGame GOG 0x4beea0 (the autosave) through the host.
        // saveGame's own advManager::demobilizeCurrHero(0, 1) first (not a won campaign scenario's save): the hero is
        // back on its cell in the file and on the screen before deactivateCurrHero below.
        if (IsLocalHuman(st, prev) && data.autosave) {
            if (adv::DemobilizeCurrHero(t.w.hc, false, true) != 0) {
                hooks.failed = "the autosave's demobilizeCurrHero";
                return kNotReproduced;
            }
            if (hooks.autosave) hooks.autosave(prev);
        }
        // m_players[g_netLocalGamePos].m_deathCountDown > 0: decremented after the autosave (game.cpp nextPlayer;
        // GF-VIC-02: the autosave holds the countdown before it).
        if (size_t(local) < st.rest.players.size()) {
            uint8_t& countdown = st.rest.players[size_t(local)].raw[map::player_field::kDeathCountDown];
            if (int8_t(countdown) > 0) --countdown;
        }
        // deactivateCurrTown(0) (advManager::deactivateCurrTown GOG 0x417570; the previous player is still the current
        // one), deactivateCurrHero(0).
        g.players[size_t(prev)].currentTown = -1;
        if (adv::DemobilizeCurrHero(t.w.hc, false, false) != 0) {
            hooks.failed = "deactivateCurrHero";
            return kNotReproduced;
        }
        g.players[size_t(prev)].currentHero = -1;
    }
    // The next player of the same kind; past the last one the other kind, perDay before the humans again
    // (AdvanceTurn). The bound is the player count (cmp ecx, 8 at 0x4c717e and 0x4c71aa: the classic 8), not
    // game +0x1f634 (homm3-decomp's g_mapHeaderPlayerCount).
    const model::Game m = model::GameOf(g);
    const int32_t count = m.PlayerCount();
    auto newDay = [&]() -> int {
        dc.currentPlayer = count;  // g_netLocalGamePos stands at the player count during perDay
        dc.currentRecord = prev;   // g_currentPlayer is still the player whose turn ended (GF-GAME-13)
        dc.activePlayer = true;
        // perDay's checkEndGame(0) after the "accumulate resources" victory: the host's, else the game's own with
        // g_netLocalGamePos 8 and g_currentPlayer the previous player (as after the network game's perDay below).
        std::function<int()> hostEnd = dc.checkEndGame;
        if (!hostEnd)
            dc.checkEndGame = [&]() -> int {
                Turn t(st, data, session, ai, prev);
                t.w.oc.localPlayer = count;
                t.w.vc.currentPlayer = prev;
                const int ended = game::CheckEndGame(g, 0, t.w.vc);
                t.Keep();
                return ended;
            };
        const int day = adv::PerDay(g, dc);
        dc.checkEndGame = hostEnd;
        dc.currentRecord = -1;
        if (day != 0) {
            hooks.failed = "perDay";
            return kNotReproduced;
        }
        dayPassed = true;
        if (data.remoteOn) {
            // A network game: m_mapHeader.m_lossCondition.checkForTimeLimitExpired() and checkEndGame(0) right after
            // perDay (g_currentPlayer is still the player whose turn ended); g_gameOver ends nextPlayer here. A host's
            // hook replaces them (the tests' recorders).
            if (hooks.netEndGameChecks) {
                if (hooks.netEndGameChecks()) return kStop;
            } else {
                Turn t(st, data, session, ai, prev);
                // g_netLocalGamePos is 8 here (the loop's end, 0x4c717d..0x4c71b5: the loss's loser and checkEndGame's
                // local player); g_currentPlayer is still the old player's record.
                t.w.oc.localPlayer = count;
                t.w.vc.currentPlayer = prev;
                game::CheckForTimeLimitExpired(g, t.w.vc);
                const int ended = game::CheckEndGame(g, 0, t.w.vc);
                t.Keep();
                if (ended != 0) {
                    hooks.failed = "checkEndGame after perDay";
                    return kNotReproduced;
                }
                if (t.w.es.gameOver) return kStop;
            }
        }
        return 0;
    };
    int32_t pos = -1;
    if (const int v = AdvanceTurn(m, prev, newDay, pos); v != 0) return v;
    // The solo mode's question (weekSave: perDay ran in this call).
    if (hooks.goSolo && *hooks.goSolo && dayPassed && (!data.remoteOn || data.numHumanPlayers == 1)) {
        if (hooks.autosave) hooks.autosave(prev);  // saveGame(the autosave's name, 1, 0, 1, 0) between the rollover texts
        *hooks.goSolo = 0;
        const int32_t answer = hooks.soloQuestion ? hooks.soloQuestion() : 0;
        constexpr int32_t kDialogReturnDecline = 0x7806;
        if (answer == kDialogReturnDecline) {
            const int32_t solo = hooks.soloPos ? *hooks.soloPos : -1;
            if (!m.IsPlayer(solo)) {
                hooks.failed = "nextPlayer: the solo seat past the players";
                return kNotReproduced;
            }
            g.players[size_t(solo)].human = 1;
            st.rest.players[size_t(solo)].raw[0xe1] = 1;  // m_isLocal
            *hooks.goSolo = 0;
            session.visibilityBit = uint16_t(1u << solo);
        } else {
            *hooks.goSolo = 1;
        }
    }
    const int32_t p = pos;
    st.currentPlayer = p;
    // CTurnUpdateMsg (its constructor inlined) to every player through the host: a computer's turn starts.
    // host: netTurnUpdate - transmitRemoteData GOG 0x5545f0 (&msg, 0x7f, false, true).
    if (data.remoteOn && !g.players[size_t(p)].human && hooks.netTurnUpdate) hooks.netTurnUpdate(p);
    ClearEventRecords(g, p);
    // Full movement for the player's heroes, tavern heroes and garrison heroes (these also wake up).
    const game::HeroWorld hw = map::HeroWorldOf(g, false);
    auto refill = [&](int32_t id) -> bool {
        if (id < 0 || size_t(id) >= g.heroes.size()) return false;
        game::HeroState& h = g.heroes[size_t(id)];
        const std::optional<int32_t> m = game::CalcMaxMovement(h, *data.ai->tables, hw);
        if (!m) return false;
        h.maxMovement = h.movement = *m;
        return mod::RecordAfterRefill(h, *m, *data.ai->tables, hw);  // SoD_SP: 0x4c70b0, 0x4c7103, 0x4c717b
    };
    const model::Player pl = m.PlayerAt(p);
    // heroes[i] / townIds[i] unchecked: a count past the list's slots (a hacked save) reads playerData's next fields
    // (model::Player::HeroAt / TownAt, player_record.h). The loops change the heroes: an unknown slot is refused before
    // the first.
    if (m.IsClassic() && (!map::PlayerHeroesReadable(p, pl.HeroCount()) || !map::PlayerTownsReadable(p, pl.TownCount()))) {
        hooks.failed = "nextPlayer: a hero or town slot past the known record";
        return kNotReproduced;
    }
    for (int i = 0; i < pl.HeroCount(); ++i) {
        const std::optional<int32_t> id = pl.HeroAt(i);
        if (!id) {
            hooks.failed = "nextPlayer: a hero list entry past the slots";
            return kNotReproduced;
        }
        if (!refill(*id)) {
            hooks.failed = "getMobility";
            return kNotReproduced;
        }
    }
    for (int32_t id : pl.TavernHeroes())
        if (id != -1 && !refill(id)) {
            hooks.failed = "getMobility";
            return kNotReproduced;
        }
    for (int i = 0; i < pl.TownCount(); ++i) {
        // getTown(id): -1 is NULL and the garrison's read faults (GOG 0x4c7473); another id past the towns reads
        // unknown memory. A hacked save's town list: refused.
        const std::optional<int32_t> entry = pl.TownAt(i);
        const int32_t townId = entry ? *entry : -1;
        if (!entry || !m.IsTown(townId)) {
            hooks.failed = "nextPlayer: a town list entry past the towns";
            return kNotReproduced;
        }
        const game::TownState& town = g.towns[size_t(townId)];
        if (town.garrisonHero >= 0) {
            if (!refill(town.garrisonHero)) {
                hooks.failed = "getMobility";
                return kNotReproduced;
            }
            g.heroes[size_t(town.garrisonHero)].isSleeping = 0;
        }
    }
    if (!mod::RecordUnownedHeroes(g.heroes, *data.ai->tables, hw)) {  // SoD_SP: 0x4c7196
        hooks.failed = "getMobility";
        return kNotReproduced;
    }
    if (!IsLocalHuman(st, p)) {
        // host: defaultPointer - mouseManager::setPointer GOG 0x50cca0 (2, DEFAULT_SET)
        if (hooks.defaultPointer) hooks.defaultPointer(2);
        // by design: advManager::hideRoute GOG 0x419300 (1, 0, 1) - not called: g_currentPlayer is a computer and
        // g_aiHeroMoveActive is 0 between the turns (philAI's moveHero clears it), so its owner test returns at once.
        TurnOnAiMusic(g);
        // host: noDialogMenus — setNoDialogMenus GOG 0x4f81e0 (0).
        if (hooks.noDialogMenus) hooks.noDialogMenus(0);
        ShowComputerScreen();
        if (hooks.showComputerScreen) hooks.showComputerScreen();
        session.adv.completeDrawEnabled = 0;
        // A remote human's turn: the game goes to that machine (game::transmitSaveGame GOG 0x4cafd0 through the host).
        // Inlined here: game::isLastHuman GOG 0x4cec50 of getLocalPlayerGamePos GOG 0x4cea20 (g_netLocalGamePos is
        // the new player).
        if (data.remoteOn && g.players[size_t(p)].human) {
            if (!hooks.transmitSaveGame || !hooks.adventureControl || !hooks.playerDrop || !hooks.playerTurn) {
                hooks.failed = "nextPlayer: the game's transfer (no session)";
                return kNotReproduced;
            }
            bool makeOrig = false;
            *hooks.adventureControl = 0;
            int32_t toWho = p;
            if (*hooks.playerDrop) {
                toWho = kToAllPlayers;
                *hooks.playerDrop = 0;
            }
            game::VictoryContext vc;
            adv::OwnershipContext oc;
            oc.localPlayer = p;
            vc.own = &oc;
            vc.mpProtocol = data.mpProtocol;
            vc.localGamePos = data.localGamePos;
            if (game::IsLastHuman(g, game::LocalPlayerGamePos(g, vc))) {
                toWho = kToAllPlayers;
                *hooks.playerDrop = 0;
                makeOrig = true;
            }
            const int sent = hooks.transmitSaveGame(toWho, makeOrig);
            if (sent < 0) {
                hooks.failed = "transmitSaveGame";
                return kNotReproduced;
            }
            if (sent == 0 && *hooks.playerDrop) {  // the receiver dropped: the turn is handed on again from the old player
                st.currentPlayer = prev;
                *hooks.playerDrop = 0;
                return NextPlayer(st, dc, data, session, ai, hooks, dayPassed);
            }
            if (hooks.updateRadar) hooks.updateRadar();
            *hooks.playerTurn = p;
        }
    } else {
        // host: noDialogMenus — setNoDialogMenus GOG 0x4f81e0 (1).
        if (hooks.noDialogMenus) hooks.noDialogMenus(1);
        // host: flushInput — inputManager::flush GOG 0x4ec570.
        if (hooks.flushInput) hooks.flushInput();
        session.visibilityBit = uint16_t(1u << p);
        session.curWatchPlayer = p;
        // The "player's turn" window between human players (0x4c7748): with g_blackoutPlayer and more than one human
        // player, getName (which renames a default-named player) into genrltxt 14, then waitForPlayer(text, player).
        if (data.blackoutPlayer && data.numHumanPlayers > 1) {
            WaitForPlayer(data, ai, hooks, PlayerTurnText(st, data, session, ai, p), p);
            ++hooks.messages;
        }
        CancelComputerScreen(session);
        if (hooks.cancelComputerScreen) hooks.cancelComputerScreen();
    }
    // CTurnDuration::start GOG 0x557d90 through the host.
    if (IsLocalHuman(st, p) && hooks.turnDurationStart) hooks.turnDurationStart();
    const int v = DoNewTurn(st, data, session, ai, hooks);
    if (IsLocalHuman(st, p) && hooks.forceNewHover) hooks.forceNewHover();
    return v;
}

int RunGame(GameState& st, adv::NewDayContext& dc, const TurnData& data, AiSession& session, AiTurnHooks& ai,
            TurnHooks& turnHooks, int32_t days, bool startTurn, LoopHooks& hooks, LoopResult& r) {
    r = LoopResult{};
    auto fail = [&](int v, const char* where) {
        r.result = v;
        r.stopped = v == kStop ? "stopped" : where;
        r.player = st.currentPlayer;
        return v;
    };
    if (startTurn) {
        const int v = DoNewTurn(st, data, session, ai, turnHooks);
        if (v != 0) return fail(v, "doNewTurn");
    }
    while (r.days < days) {
        const int t = hooks.turn ? hooks.turn(st.currentPlayer, r.days) : 0;
        if (t != 0) return fail(t, "turn");
        ++r.turns;
        bool dayPassed = false;
        const int v = NextPlayer(st, dc, data, session, ai, turnHooks, dayPassed);
        if (v == map::kNotReproduced) {
            r.perDayStep = dc.week ? dc.week->failedStep : nullptr;
            return fail(v, "nextPlayer");
        }
        if (hooks.afterNextPlayer && hooks.afterNextPlayer(dayPassed, v == kStop) != 0) return fail(kStop, "stopped");
        if (v == kStop) return fail(kStop, "stopped");
        if (dayPassed) {
            ++r.days;
            if (hooks.afterDay && hooks.afterDay(r.days) != 0) return fail(kStop, "stopped");
        }
    }
    return 0;
}

}  // namespace h3::play
