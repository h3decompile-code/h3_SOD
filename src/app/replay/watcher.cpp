#include "app/replay/watcher.h"

#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <map>
#include <optional>

#include "app/app.h"
#include "app/replay/holding.h"
#include "app/replay/player.h"
#include "app/replay/text_code.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/object_visit.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_loop.h"
#include "h3/content/ids.h"
#include "h3/content/text.h"
#include "h3/game/player_did.h"
#include "h3/game/victory.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/screen.h"

namespace app::replay {

using h3::content::CoreText;
using h3::content::TextArg;
using h3::game::Did;
using h3::game::PlayerDid;

namespace {
constexpr int kBuildingBits = 64;  // a town's `built`

constexpr int kArtifactOnBody = h3::game::kArtifactSlotCount, kPlayers = h3::map::kPlayerCount, kResources = 7;
constexpr const char* kPrimarySkills[] = {"replay.did.attack", "replay.did.defense", "replay.did.power",
                                          "replay.did.knowledge"};

// A message of the game in one line, its beginning if it is long.
std::string Plain(const char* said) {
    constexpr size_t kLongest = 120;
    std::string s;
    for (const char* c = said ? said : ""; *c; ++c) {
        if (*c == '{' || *c == '}') continue;  // the marks of a title
        const char one = *c == '\n' || *c == '\r' || *c == '\t' ? ' ' : *c;
        if (one != ' ' || (!s.empty() && s.back() != ' ')) s += one;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (s.size() > kLongest) {
        const size_t word = s.rfind(' ', kLongest);
        s = s.substr(0, word == std::string::npos ? kLongest : word) + "...";
    }
    return s.empty() ? s : "\xc2\xab" + ToUtf8(s) + "\xc2\xbb";  // in guillemets
}

// What the player does, as a row of the list: its sign and its word.
struct DeedRow {
    Did did;
    Entry::What what;
    const char* word;
};
constexpr DeedRow kDeeds[] = {
    {Did::kDismissStack, Entry::kDismissed, "replay.word.dismissStack"},
    {Did::kUpgrade, Entry::kUpgraded, "replay.word.upgrade"},
    {Did::kRecruit, Entry::kRecruited, "replay.word.recruit"},
    {Did::kBuyMachine, Entry::kMachine, "replay.word.machine"},
    {Did::kBuyBoat, Entry::kBoat, "replay.word.boat"},
    {Did::kBuySpellbook, Entry::kBook, "replay.word.book"},
    {Did::kTrade, Entry::kTrade, "replay.word.trade"},
    {Did::kGive, Entry::kGift, "replay.word.give"},
    {Did::kBuyArtifact, Entry::kArtifactBought, "replay.word.buyArtifact"},
    {Did::kSellArtifact, Entry::kArtifactSold, "replay.word.sellArtifact"},
    {Did::kSellTroops, Entry::kTroopsSold, "replay.word.sellTroops"},
    {Did::kSacrifice, Entry::kSacrifice, "replay.word.sacrifice"},
    {Did::kLearnSkill, Entry::kLearned, "replay.word.learn"},
    {Did::kTransform, Entry::kTransformed, "replay.word.transform"},
    {Did::kHireHero, Entry::kNewHero, "replay.word.hired"},
    {Did::kDismissHero, Entry::kHeroDismissed, "replay.word.dismissHero"},
    {Did::kCast, Entry::kSpell, "replay.word.magic"},
    {Did::kDig, Entry::kDig, "replay.word.dig"},
    {Did::kSleep, Entry::kSleep, "replay.word.sleep"},
    {Did::kAssemble, Entry::kPrepared, "replay.did.assembled"},
    {Did::kDisassemble, Entry::kPrepared, "replay.did.disassembled"},
    {Did::kLevelUp, Entry::kLevel, "replay.did.level"},
    {Did::kCastleGate, Entry::kGate, "replay.word.gate"},
    {Did::kGarrison, Entry::kGarrison, "replay.word.garrison"},
    {Did::kTownGift, Entry::kTownGift, "replay.word.townGift"},
    {Did::kGuildSpells, Entry::kTownGift, "replay.word.guildSpells"},
    {Did::kMonstersJoin, Entry::kJoined, "replay.word.join"},
    {Did::kMapEvent, Entry::kEvent, "replay.word.event"},
    {Did::kDayEvent, Entry::kEvent, "replay.word.dayEvent"},
    {Did::kTownEvent, Entry::kEvent, "replay.word.townEvent"},
    {Did::kNewDay, Entry::kIncome, "replay.word.income"},
};
static_assert(std::size(kDeeds) == size_t(Did::kCount));
constexpr const DeedRow& RowOf(Did did) { return kDeeds[size_t(did)]; }
constexpr bool InOrder() {
    for (size_t i = 0; i < std::size(kDeeds); ++i)
        if (size_t(kDeeds[i].did) != i) return false;
    return true;
}
static_assert(InOrder());

struct Army {
    std::map<int32_t, int64_t> counts;  // by creature
    void Add(int32_t type, int32_t count) {
        if (type >= 0 && count > 0) counts[type] += count;
    }
    void Add(const Army& a) {
        for (const auto& [type, count] : a.counts) counts[type] += count;
    }
    bool operator==(const Army& o) const { return counts == o.counts; }
};
using Slots = std::vector<std::pair<int32_t, int32_t>>;
struct HeroFacts {
    int owner = -1, x = 0, y = 0, z = 0, level = 0, experience = 0, movement = 0, mana = 0;
    std::array<int, std::size(kPrimarySkills)> skills{};  // without what the worn artifacts add
    std::vector<int> learned;  // the levels of the secondary skills
    std::vector<int> spells;   // learned, by number
    Army army;
    Slots slots;
    std::vector<int32_t> worn;
    int formation = 0;  // the bits of the hero's screen: tight, tactics
    std::map<int32_t, int> artifacts;
};
struct TownFacts {
    int owner = -1;
    uint64_t built = 0;
    Army army;
    Slots slots;
};
struct Facts {
    int day = 0;
    std::vector<HeroFacts> heroes;
    std::vector<TownFacts> towns;
    std::array<std::array<int32_t, kResources>, kPlayers> resources{};
};
using Resources = std::array<int32_t, kResources>;

// The player's resources before a new day. It outlives the watcher: a turn that goes on from the recorded state has a new
// one.
struct BeforeDay {
    int day = -1, step = 0;
    Resources stored{};
    // The events of the day that begins: the rows wait for its own.
    struct Event {
        PlayerDid did;
        std::string words;
        Facts before, after;
    };
    std::vector<Event> events;
} g_beforeDay;

// A hero on its way: the cells it left and the movement points it had on the first and on the last of them.
struct Walk {
    std::vector<Entry::Cell> cells;
    int first = 0, last = 0;
};
struct Visit {
    h3::adv::VisitSeen seen;
    int movement = 0;  // the hero's points when it stood before it
    std::string picture;  // the object's DEF
};

// The observers are plain functions: the one watcher of the process.
std::function<void(const h3::adv::BattleSeen&)> g_battle;
std::function<void(const h3::adv::VisitSeen&)> g_visit;
std::function<void(const PlayerDid&, bool done)> g_did;
std::function<void(int32_t hero)> g_walk, g_stop;
std::function<void(const h3::combat::Battle&, bool done)> g_action;

std::string Joined(const std::vector<std::string>& parts, const char* between) {
    std::string out;
    for (const std::string& p : parts) out += (out.empty() ? "" : between) + p;
    return out;
}
constexpr char kNoteEnd = '\x1f';  // in Watcher::Memory

// The first letter of a Russian or an English word (UTF-8) made small.
std::string LowerFirst(std::string s) {
    constexpr unsigned char kLead = 0xd0, kA = 0x90, kP = 0xa0, kLast = 0xaf, kSecondLead = 0xd1;
    if (s.size() >= 2 && uint8_t(s[0]) == kLead && uint8_t(s[1]) >= kA && uint8_t(s[1]) <= kLast) {
        const bool second = uint8_t(s[1]) >= kP;
        s[1] = char(uint8_t(s[1]) + (second ? -0x20 : 0x20));
        if (second) s[0] = char(kSecondLead);
    } else if (!s.empty() && s[0] >= 'A' && s[0] <= 'Z') {
        s[0] = char(s[0] + ('a' - 'A'));
    }
    return s;
}
// The same made large.
std::string UpperFirst(std::string s) {
    constexpr unsigned char kLead = 0xd0, kA = 0xb0, kP = 0x80, kPEnd = 0x90, kSecondLead = 0xd1;
    if (s.size() >= 2 && uint8_t(s[0]) == kLead && uint8_t(s[1]) >= kA)
        s[1] = char(uint8_t(s[1]) - 0x20);
    else if (s.size() >= 2 && uint8_t(s[0]) == kSecondLead && uint8_t(s[1]) >= kP && uint8_t(s[1]) < kPEnd)
        s[0] = char(kLead), s[1] = char(uint8_t(s[1]) + 0x20);
    else if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
        s[0] = char(s[0] - ('a' - 'A'));
    return s;
}
// Given twice (two inputs of one order): once.
void AddReason(std::string& to, const std::string& reason) {
    if (reason.empty() || to.find(reason) != std::string::npos) return;
    to += (to.empty() ? "" : " ") + reason;
}

}  // namespace

struct Watcher::Parts {
    App& app;
    Tell tell;
    Facts before;
    bool known = false;
    // The inputs that changed nothing yet belong to the next thing that happens.
    int first = 0, now = 0, turn = 0;
    bool open = false, said = false;
    std::vector<std::string> notes;  // the reasons waiting for it, UTF-8
    int day = 0, round = -1;
    // The action under way: the stacks before it, and which of the actions since the input it is.
    std::optional<Entry> act;
    struct StackSeen {
        int32_t type = -1, count = 0, health = 0;  // all its creatures' together
    };
    std::array<std::array<StackSeen, h3::combat::kStacksPerSide>, h3::combat::kSides> stacks{};
    int part = 0;
    int begunAt = -1;  // the input that ended the placing: the first order comes with one of its own
    std::pair<int, int> ordered{-1, -1};  // the stack that waited for its order when the last input was given
    bool tactics = false;  // the battle had its phase
    int me = -1;         // the player the recording is of
    int acting = -1;     // the computer whose turn it is
    bool ally = false;
    bool cut = false;  // a battle has cut the other player's turn: what comes after it is a part of its own
    int turnParts = 0;
    std::map<int32_t, Walk> walks;
    std::map<int32_t, int> stops;  // the movement points before a hero turned to what it visits
    std::optional<Visit> visit;
    std::optional<Entry> last;    // the list's last thing, while more of the same can join it
    std::optional<Entry> visited;  // the visit whose windows are open
    int visitedType = -1;          // its object
    // A guarded place, from its battle until the player is back at the map: what it gives after the battle is a row of its own, whose place is the
    // first thing the game shows then.
    struct Giver {
        Entry row;
        bool won = false;
    };
    std::optional<Giver> giver;
    // What the player is doing now, said by the code that does it: all that changes meanwhile is its row's.
    struct Deed {
        PlayerDid did;
        Entry entry;
        std::string words = Plain(did.words);  // the event's, UTF-8
    };
    std::optional<Deed> deed;
    struct LevelSeen {
        Deed deed;
        Facts before, after;
    };
    std::vector<LevelSeen> levelsGot;  // got at the end of a battle, told after it
    Facts levelBefore;
    int doing = 0;  // one within another is a part of the outer one
    std::string lastMore;  // of `last`: what its `got` does not say
    struct {
        Holding one, other;
    } base;  // before the exchange or the preparing that `last` is
    std::optional<Entry> battle;  // the last one, until what it brought is told
    bool fighting = false, fought = false;
    bool between = false;  // looked at between two inputs: what is new is the last one's
    bool inTown = false, atMap = true;
    bool visitOpen = false;  // its windows are still open: what they bring is the visit's
    bool exchangeOpen = false;  // the window of two heroes, of the exchange that `last` is
    bool cheated = false;    // `last` is a cheat: what it brought is a part of it
    // The settings changed in one visit to their windows: what each was before it and is now.
    std::map<std::string, std::pair<std::string, std::string>> settings;
    std::map<std::string, std::string> options;  // as they are; empty: not looked at yet
    std::optional<Entry> settingsAt;
    // Of the walk or the purchase that `last` is.
    Army bought;
    Resources paid{};

    Parts(App& a, Tell t) : app(a), tell(std::move(t)) {}

    const h3::map::NewMapGame& Game() const { return app.state.game; }
    std::string CreatureName(int32_t type) const {
        const auto* list = app.data.heroTables.creatures;
        return list && type >= 0 && size_t(type) < list->size() ? ToUtf8((*list)[size_t(type)].namePlural) : "?";
    }
    std::string Creature(int32_t type, int64_t count) const {
        return CreatureName(type) + " (" + std::to_string(count) + ")";
    }
    std::string Artifact(int32_t id) const {
        const auto* list = app.data.heroTables.artifacts;
        return list && id >= 0 && size_t(id) < list->size() ? ToUtf8((*list)[size_t(id)].name) : "?";
    }
    std::string Hero(int id) const {
        return id >= 0 && size_t(id) < Game().heroes.size() ? ToUtf8(Game().heroes[size_t(id)].name) : "?";
    }
    std::string Town(int id) const {
        return id >= 0 && size_t(id) < Game().towns.size() ? ToUtf8(Game().towns[size_t(id)].name) : "?";
    }
    std::string Color(int p) const { return ToUtf8(app.ColorName(p)); }
    std::string ArmyText(const Army& a) const {
        std::vector<std::string> list;
        for (const auto& [type, count] : a.counts) list.push_back(Creature(type, count));
        return Joined(list, ", ");
    }

    // What the artifacts a hero wears add to a primary skill (hero::equipArtifact): a set adds what its parts do too.
    int WornBonus(const h3::game::HeroState& h, size_t skill) const {
        const auto& t = app.data.heroTables;
        int bonus = 0;
        for (const h3::game::HeroArtifact& a : h.bodyArtifacts) {
            if (a.id < 0 || a.id >= h3::game::kArtifactCount || !t.artifacts || !t.constants) continue;
            const auto of = [&](int id) { return int(t.constants->artifactPrimary[id][skill]); };
            bonus += of(a.id);
            const int32_t set = (*t.artifacts)[size_t(a.id)].comboIndex;
            for (int one = 0; set >= 0 && one < h3::game::kArtifactCount; ++one)
                if (t.combinations[set].parts[one >> 5] >> (one & 31) & 1) bonus += of(one);
        }
        return bonus;
    }
    int UpgradeOf(int32_t type) const {
        constexpr int32_t kCreatures = 150;
        return type >= 0 && type < kCreatures ? h3::game::CreatureUpgrade(type, app.data.heroTables) : -1;
    }

    Facts Look() const {
        Facts f;
        const h3::map::NewMapGame& g = Game();
        constexpr int kDaysPerWeek = 7, kDaysPerMonth = 28;
        f.day = (int(g.date.month) - 1) * kDaysPerMonth + (int(g.date.week) - 1) * kDaysPerWeek + int(g.date.day);
        for (const h3::game::HeroState& h : g.heroes) {
            HeroFacts x;
            x.owner = h.owner, x.x = h.x, x.y = h.y, x.z = h.z, x.level = h.level, x.experience = h.experience;
            x.movement = h.movement, x.mana = h.spellPoints;
            for (size_t i = 0; i < x.skills.size(); ++i) x.skills[i] = h.primarySkill[i] - WornBonus(h, i);
            int spell = 0;
            for (const uint8_t known1 : h.learnedSpells) {
                if (known1) x.spells.push_back(spell);
                ++spell;
            }
            if (h.owner >= 0) {
                for (int i = 0; i < h3::game::kArmySlotCount; ++i) {
                    x.army.Add(h.armyTypes[i], h.armyCounts[i]);
                    x.slots.push_back({h.armyTypes[i], h.armyCounts[i]});
                }
                for (int i = 0; i < kArtifactOnBody; ++i) {
                    x.worn.push_back(h.bodyArtifacts[i].id);
                    if (h.bodyArtifacts[i].id >= 0) ++x.artifacts[h.bodyArtifacts[i].id];
                }
                x.formation = h.unk48 & (h3::ui::screens::hero_screen_ids::kTightFormation | h3::ui::screens::hero_screen_ids::kTacticsFormation);
                for (const int8_t level : h.secSkill) x.learned.push_back(level);
                for (const h3::game::HeroArtifact& a : h.backpack)
                    if (a.id >= 0) ++x.artifacts[a.id];
            }
            f.heroes.push_back(std::move(x));
        }
        for (const h3::game::TownState& t : g.towns) {
            TownFacts x;
            x.owner = t.owner, x.built = t.built;
            for (int i = 0; i < h3::game::kArmySlotCount; ++i) {
                x.army.Add(t.garrisonTypes[i], t.garrisonCounts[i]);
                x.slots.push_back({t.garrisonTypes[i], t.garrisonCounts[i]});
            }
            f.towns.push_back(std::move(x));
        }
        for (int p = 0; p < kPlayers; ++p) f.resources[size_t(p)] = g.players[size_t(p)].resources;
        return f;
    }

    // --- telling ---

    int Seat() const {
        for (int p = 0; p < kPlayers; ++p)
            if (Game().players[size_t(p)].human) return p;
        return -1;
    }
    // Whose doings are told now; -1: an enemy's turn, only its battle with the player is.
    int Told() const { return acting < 0 ? me : ally ? acting : -1; }

    // The same, or the player whom an enemy's battle has just changed.
    int Changed() const { return Told() < 0 && fought ? me : Told(); }

    Entry Begin(Entry::Kind kind) const {
        Entry e;
        e.kind = kind;
        e.step = turn ? now : open ? first : now;
        e.turn = turn;
        e.end = now;
        e.day = day;
        e.round = round;
        return e;
    }
    void Say(Entry e) {
        if (e.kind != Entry::kRound && e.kind != Entry::kPlan) {
            for (const std::string& n : notes) AddReason(e.reason, n);
            notes.clear();
        }
        said = true;
        if (e.kind != Entry::kBattle && e.kind != Entry::kExchange && !e.Inner()) e.FindUpgrades([this](int type) { return UpgradeOf(type); });
        e.end = std::max(e.step, between ? now - 1 : now);
        if (e.Listed() && e.kind != Entry::kRound && e.kind != Entry::kPlan) last = e;
        tell(e);
    }
    // Another player's turn: one row, whatever is done in it; one more for what is done after each battle with us.
    void OtherTurn(int player) {
        Entry e = Begin(Entry::kTurn);
        e.part = turnParts++;
        e.after = !turn;
        e.what = Entry::kFlag, e.player = player;
        e.words = LowerFirst(Color(player));
        e.text = CoreText("replay.word.turnOf", {{"player", e.words}});
        if (e.part) e.text = CoreText("replay.word.turnGoesOn", {{"turn", e.text}}), e.words += "...";
        tell(e);
    }
    void SayTurn(const std::string& text) {
        Entry e = Begin(Entry::kTurn);
        e.what = Entry::kTurnOver;
        e.text = e.words = text;
        Say(std::move(e));
    }
    void Say(Entry::Kind kind, const std::string& text) {
        Entry e = Begin(kind);
        e.text = text;
        Say(std::move(e));
    }

    // --- what changed ---

    // "+5 pikemen (5)", "-2 archers (2)"
    std::string ArmyChange(const Army& a, const Army& b, bool losses) const {
        std::vector<std::string> gained, lost;
        std::map<int32_t, int64_t> change = b.counts;
        for (const auto& [type, count] : a.counts) change[type] -= count;
        std::vector<std::string> upgraded;
        for (auto& [type, count] : change) {
            const auto to = losses || count >= 0 ? change.end() : change.find(UpgradeOf(type));
            if (to == change.end() || to->second <= 0) continue;
            const int64_t both = std::min(-count, to->second);
            count += both, to->second -= both;
            upgraded.push_back(CreatureName(type) + " -> " + Creature(to->first, both));
        }
        for (const auto& [type, count] : change)
            if (count) (count > 0 ? gained : lost).push_back(Creature(type, std::abs(count)));
        std::vector<std::string> parts;
        if (!upgraded.empty()) parts.push_back(CoreText("replay.did.upgraded", {{"army", Joined(upgraded, ", ")}}));
        if (!gained.empty()) parts.push_back(CoreText("replay.did.army", {{"army", Joined(gained, ", ")}}));
        if (!lost.empty())
            parts.push_back(
                CoreText(losses ? "replay.did.losses" : "replay.did.armyLost", {{"army", Joined(lost, ", ")}}));
        return Joined(parts, "; ");
    }
    std::string ResourceChange(const Resources& change) const {
        const auto& names = app.data.early.db.texts.File(h3::game::TextFileId::ResourceNames).lines;
        std::vector<std::string> list;
        for (int r = 0; r < kResources; ++r)
            if (const int32_t n = change[size_t(r)]; n && size_t(r) < names.size() && names[size_t(r)])
                list.push_back((n > 0 ? "+" : "") + std::to_string(n) + " " + ToUtf8(names[size_t(r)]));
        return Joined(list, ", ");
    }
    std::string SkillText(size_t skill, int level) const {
        const auto& names = app.data.early.db.secondarySkills;
        const auto& levels = app.data.early.db.texts.File(h3::game::TextFileId::SkillLevelNames).lines;
        const std::string reached = level > 0 && size_t(level) <= levels.size() && levels[size_t(level - 1)] ? ToUtf8(levels[size_t(level - 1)]) : std::to_string(level);
        return CoreText("replay.did.skill", {{"skill", skill < names.size() ? ToUtf8(names[skill].name) : "?"}, {"level", reached}});
    }
    void AddLearned(std::vector<std::string>& parts, const HeroFacts& x, const HeroFacts& y) const {
        for (size_t i = 0; i < x.learned.size() && i < y.learned.size(); ++i)
            if (const int level = y.learned[i]; level > x.learned[i]) parts.push_back(SkillText(i, level));
        if (y.spells.size() > x.spells.size()) parts.push_back(CoreText("replay.did.spells", {{"count", int(y.spells.size() - x.spells.size())}}));
    }
    std::vector<std::string> HeroChange(const HeroFacts& x, const HeroFacts& y, bool losses) const {
        std::vector<std::string> parts;
        if (y.experience > x.experience)
            parts.push_back(CoreText("replay.did.experience", {{"count", y.experience - x.experience}}));
        if (y.level > x.level) parts.push_back(CoreText("replay.did.level", {{"level", y.level}}));
        for (size_t i = 0; i < y.skills.size(); ++i)
            if (y.skills[i] > x.skills[i])
                parts.push_back(CoreText(kPrimarySkills[i], {{"count", y.skills[i] - x.skills[i]}}));
        AddLearned(parts, x, y);
        for (const auto& [id, count] : y.artifacts)
            if (const auto old = x.artifacts.find(id); old == x.artifacts.end() || old->second < count)
                parts.push_back(CoreText("replay.did.artifact", {{"artifact", Artifact(id)}}));
        for (const auto& [id, count] : x.artifacts)
            if (const auto kept = y.artifacts.find(id); kept == y.artifacts.end() || kept->second < count)
                parts.push_back(CoreText(losses ? "replay.did.artifactLost" : "replay.did.artifactGone",
                                         {{"artifact", Artifact(id)}}));
        if (const std::string army = ArmyChange(x.army, y.army, losses); !army.empty()) parts.push_back(army);
        return parts;
    }

    // The walk of a hero between two looks; none when it did not leave its cell.
    void TellWalk(int hero, const HeroFacts& x, const HeroFacts& y) {
        const auto way = walks.find(hero);
        const Entry::Cell to{y.x, y.y, y.z};
        if (way == walks.end()) {
            const bool moved = x.x != to.x || x.y != to.y || x.z != to.z;
            // Taken elsewhere by what it visits: the visit says it.
            if (!moved || y.owner < 0 || (visit && visit->seen.hero == hero)) return;
            Entry e = Begin(Entry::kOther);
            e.hero = hero;
            e.text = CoreText("replay.step.moved", {{"hero", Hero(hero)}, {"x", to.x}, {"y", to.y}});
            e.what = Entry::kWalk, e.words = CoreText("replay.word.moved");
            return Say(std::move(e));
        }
        Walk walk = std::move(way->second);
        walks.erase(way);
        const auto stop = stops.find(hero);
        const int left = stop != stops.end() ? stop->second : y.owner < 0 ? walk.last : y.movement;
        // A new day has filled the points up again: what the last step took is not known.
        const int spent = std::max(walk.first - left, walk.first - walk.last);
        walk.cells.push_back(to);
        // One walk however many orders it took.
        const bool goesOn = last && last->kind == Entry::kMove && last->hero == hero && last->day == day &&
                            last->turn == turn && !last->way.empty() && last->way.back().x == walk.cells[0].x &&
                            last->way.back().y == walk.cells[0].y && last->way.back().z == walk.cells[0].z;
        Entry e = goesOn ? *last : Begin(Entry::kMove);
        e.hero = hero;
        e.what = Entry::kWalk, e.words = CoreText("replay.word.move");
        e.spent += spent, e.left = std::max(left, 0);
        e.way.insert(e.way.end(), walk.cells.begin() + (goesOn ? 1 : 0), walk.cells.end());
        e.text = CoreText("replay.step.move", {{"hero", Hero(hero)}, {"x", to.x}, {"y", to.y}});
        Say(std::move(e));
    }

    // Troops of a player, wherever they stand.
    static Army AllTroops(const Facts& f, int of) {
        Army all;
        for (const HeroFacts& h : f.heroes)
            if (h.owner == of) all.Add(h.army);
        for (const TownFacts& t : f.towns)
            if (t.owner == of) all.Add(t.army);
        return all;
    }

    // What a hero got and lost between two looks.
    static void SetGain(Entry& e, const HeroFacts& x, const HeroFacts& y) {
        std::map<int32_t, int64_t> troops = y.army.counts;
        for (const auto& [type, count] : x.army.counts) troops[type] -= count;
        for (const auto& [type, count] : troops) e.Add(Entry::kTroops, type, int(count));
        std::map<int32_t, int> things = y.artifacts;
        for (const auto& [id, count] : x.artifacts) things[id] -= count;
        for (const auto& [id, count] : things) e.Add(Entry::kArtifact, id, count);
        for (size_t i = 0; i < y.skills.size(); ++i) e.Add(Entry::kSkill, int(i), y.skills[i] - x.skills[i]);
        constexpr int kExperience = 4;
        e.Add(Entry::kSkill, kExperience, std::max(0, y.experience - x.experience));
        for (size_t i = 0; i < x.learned.size() && i < y.learned.size(); ++i)
            if (y.learned[i] > x.learned[i]) e.Add(Entry::kPerk, int(i), y.learned[i]);
        for (const int spell : y.spells)
            if (!std::binary_search(x.spells.begin(), x.spells.end(), spell)) e.Add(Entry::kSpell, spell, 1);
    }
    static void SetGain(Entry& e, const Resources& change) {
        for (int r = 0; r < kResources; ++r) e.Add(Entry::kResource, r, change[size_t(r)]);
    }

    void TellPurchase(int town, const Army& gained, const Resources& change) {
        const bool goesOn = last && last->kind == Entry::kBuy && last->town == town && last->day == day;
        if (!goesOn) bought = {}, paid = {};
        bought.Add(gained);
        for (size_t r = 0; r < paid.size(); ++r) paid[r] += change[r];
        Entry e = goesOn ? *last : Begin(Entry::kBuy);
        e.town = town;
        e.what = Entry::kTroops, e.sub = bought.counts.empty() ? -1 : bought.counts.begin()->first;
        for (const auto& [type, count] : gained.counts) e.Add(Entry::kTroops, type, int(count));
        SetGain(e, change);
        e.text = CoreText("replay.step.bought", {{"town", Town(town)}, {"army", ArmyText(bought)}});
        if (const std::string cost = ResourceChange(paid); !cost.empty()) e.text += "; " + cost;
        e.words = Town(town);
        Say(std::move(e));
    }

    // `of`'s changes since the last look, told.
    // `keep`: a deed begins, what the battle and the visit still bring comes after it.
    void Settle(int of, bool window = false, bool keep = false) {
        if (fighting || deed) return;
        Facts seen = Look();
        // An artifact in the hand, between two clicks on the hero's screen.
        if (window && known && !visit && !visitOpen && !fought && InHand(before, seen, of)) return;
        if (known && of >= 0 && of < kPlayers) Compare(before, seen, of);
        for (const LevelSeen& l : std::exchange(levelsGot, {}))
            if (of >= 0) TellDeed(l.deed, l.before, l.after, of, false);
        before = std::move(seen);
        known = true;
        if (!keep) fought = false, battle.reset();
        visit.reset();
        walks.clear();
        stops.clear();
    }

    static bool InHand(const Facts& a, const Facts& b, int of) {
        int count = 0;
        for (const auto& [f, sign] : {std::pair{&a, 1}, std::pair{&b, -1}})
            for (const HeroFacts& h : f->heroes)
                if (h.owner == of)
                    for (const auto& [id, n] : h.artifacts) count += sign * n;
        return count > 0;
    }

    static Resources Difference(const Facts& a, const Facts& b, int of) {
        Resources change{};
        for (size_t r = 0; r < change.size(); ++r) change[r] = b.resources[size_t(of)][r] - a.resources[size_t(of)][r];
        return change;
    }

    // --- what the player does, by its cause ---

    static std::map<int32_t, int64_t> CountsOf(const std::vector<Entry::Got>& got, int what, int sign) {
        std::map<int32_t, int64_t> counts;
        for (const Entry::Got& g : got)
            if (g.what == what && g.count * sign > 0) counts[g.sub] += g.count * sign;
        return counts;
    }
    // What a row brought and took, in words.
    std::string GotText(const std::vector<Entry::Got>& got) const {
        constexpr int kExperience = 4;
        std::vector<std::string> parts;
        for (const Entry::Got& g : got) {
            if (g.what != Entry::kSkill || g.count <= 0) continue;
            parts.push_back(CoreText(g.sub == kExperience ? "replay.did.experience" : kPrimarySkills[size_t(g.sub) % std::size(kPrimarySkills)], {{"count", g.count}}));
        }
        for (const Entry::Got& g : got)
            if (g.what == Entry::kArtifact && g.count)
                parts.push_back(CoreText(g.count > 0 ? "replay.did.artifact" : "replay.did.artifactGone", {{"artifact", Artifact(g.sub)}}));
        int spells = 0;
        for (const Entry::Got& g : got) {
            if (g.what == Entry::kPerk) parts.push_back(SkillText(size_t(g.sub), g.count));
            spells += g.what == Entry::kSpell ? 1 : 0;
        }
        if (spells) parts.push_back(CoreText("replay.did.spells", {{"count", spells}}));
        Army had, has;
        had.counts = CountsOf(got, Entry::kTroops, -1), has.counts = CountsOf(got, Entry::kTroops, 1);
        for (const auto& [type, count] : CountsOf(got, Entry::kUpgraded, 1)) had.counts[type] += count, has.counts[UpgradeOf(type)] += count;
        if (const std::string army = ArmyChange(had, has, false); !army.empty()) parts.push_back(army);
        Resources change{};
        for (const Entry::Got& g : got)
            if (g.what == Entry::kResource && g.sub >= 0 && g.sub < kResources) change[size_t(g.sub)] += g.count;
        if (const std::string gain = ResourceChange(change); !gain.empty()) parts.push_back(gain);
        return Joined(parts, "; ");
    }
    // Who or where, what it was, what it brought.
    std::string RowText(const Entry& e, const std::string& what, const std::string& more) const {
        const std::string who = e.hero >= 0 ? Hero(e.hero) : e.town >= 0 ? Town(e.town) : "";
        std::string text = who.empty() ? UpperFirst(what) : CoreText("replay.step.did", {{"who", who}, {"what", what}});
        for (const std::string& brought : {more, GotText(e.got)})
            if (!brought.empty()) text += "; " + brought;
        return text;
    }
    static std::string LevelWords(const Entry& e) {
        return e.who - e.sub > 1 ? CoreText("replay.did.levels", {{"from", e.sub}, {"to", e.who}}) : CoreText("replay.did.level", {{"level", e.who}});
    }
    // The same in its row: how many levels.
    static std::string LevelsGot(int count) {
        constexpr int kTen = 10, kHundred = 100, kFew = 5;
        const int last = count % kTen;
        const bool teen = count % kHundred / kTen == 1;
        return CoreText(count == 1 ? "replay.word.level" : last == 1 && !teen ? "replay.word.levels.one" : last > 1 && last < kFew && !teen ? "replay.word.levels.few" : "replay.word.levels.many",
                        {{"count", count}});
    }
    // A row of the player's own doing; one more of the same joins the last one. `what` in words; `under`: what no picture says, each a line of
    // its own.
    void SayDeed(Entry e, const std::string& what, const std::vector<std::string>& more, const std::vector<std::string>& under = {}) {
        const int group = Entry::Together(e.what);
        std::string words = what, extra = Joined(more, "; "), lines;
        if (last && last->kind == Entry::kOther && group >= 0 && group == Entry::Together(last->what) && last->hero == e.hero &&
            last->town == e.town && last->day == e.day && last->turn == e.turn && last->after == e.after &&
            (e.what != Entry::kGift || e.sub == last->sub)) {
            const std::vector<Entry::Got> got = std::move(e.got);
            const int level = e.who;
            e = *last;
            if (e.what == Entry::kLevel) e.who = level, words = LevelWords(e);
            if (const size_t line = e.text.find(Entry::kLine); line != std::string::npos) lines = e.text.substr(line);
            for (const Entry::Got& g : got)
                if (g.count)
                    e.Add(g.what, g.sub, g.count);
                else if (std::find(e.got.begin(), e.got.end(), g) == e.got.end() && e.got.empty())
                    e.got.push_back(g);
            std::erase_if(e.got, [&](const Entry::Got& g) { return !g.count; });
            if (!lastMore.empty() && lastMore != extra) extra = lastMore + (extra.empty() ? "" : "; ") + extra;
        }
        for (const std::string& line : under) lines += Entry::kLine + line;
        e.FindUpgrades([this](int type) { return UpgradeOf(type); });
        e.words = e.what == Entry::kLevel ? LevelsGot(e.who - e.sub) : words;
        e.text = RowText(e, words, extra) + lines;
        Say(std::move(e));
        lastMore = extra;
    }

    static Holding Held(const HeroFacts& h) { return {h.slots, h.worn, h.artifacts, h.spells, h.formation}; }
    // A hero's, or (hero: -1) a town's garrison's.
    static Holding HeldBy(const Facts& f, int hero, int town) {
        if (hero >= 0 && size_t(hero) < f.heroes.size()) return Held(f.heroes[size_t(hero)]);
        return town >= 0 && size_t(town) < f.towns.size() ? Holding{f.towns[size_t(town)].slots} : Holding{};
    }
    ArtifactSets Sets() const {
        const auto& t = app.data.heroTables;
        ArtifactSets sets;
        for (size_t id = 0; t.artifacts && id < t.artifacts->size(); ++id)
            if (const int32_t set = (*t.artifacts)[id].comboIndex; set >= 0)
                for (int one = 0; one < h3::game::kArtifactCount; ++one)
                    if (t.combinations[set].parts[one >> 5] >> (one & 31) & 1) sets[int32_t(id)].push_back(one);
        return sets;
    }
    // Each a line: the stacks touched, the artifacts put on and off, the formation. `troops`: with the stacks.
    std::vector<std::string> OrderLines(const Order& o, int formation, bool troops) const {
        std::vector<std::string> lines, armies;
        for (const auto& [type, counts] : o.stacks) {
            std::vector<std::string> numbers;
            for (const int32_t n : counts) numbers.push_back(std::to_string(n));
            armies.push_back(CreatureName(type) + " " + Joined(numbers, " + "));
        }
        if (troops && !armies.empty()) lines.push_back(CoreText("replay.did.arranged", {{"army", Joined(armies, ", ")}}));
        const auto say = [&](const std::vector<int32_t>& ids, const char* key) {
            std::vector<std::string> names;
            for (const int32_t id : ids) names.push_back(Artifact(id));
            if (!names.empty()) lines.push_back(CoreText(key, {{"artifact", Joined(names, ", ")}}));
        };
        say(o.assembled, "replay.did.assembled"), say(o.takenApart, "replay.did.disassembled");
        say(o.putOn, "replay.did.worn"), say(o.takenOff, "replay.did.unworn");
        using h3::ui::screens::hero_screen_ids::kTacticsFormation, h3::ui::screens::hero_screen_ids::kTightFormation;
        if (o.formation & kTightFormation) lines.push_back(CoreText(formation & kTightFormation ? "replay.did.tight" : "replay.did.loose"));
        if (o.formation & kTacticsFormation) lines.push_back(CoreText(formation & kTacticsFormation ? "replay.did.tacticsOn" : "replay.did.tacticsOff"));
        return lines;
    }
    // In the end nothing is changed: the row told before goes, its remark is the next one's.
    void Undo(Entry e) {
        if (!e.reason.empty()) notes.insert(notes.begin(), e.reason);
        e.text.clear(), e.words.clear(), e.reason.clear(), e.got.clear();
        e.end = std::max(e.step, between ? now - 1 : now);
        said = true;
        last = e;
        tell(e);
    }

    // What went over in an exchange, all of it together, and what each of the two put on and took off meanwhile.
    void TellExchange(Entry e, const Facts& f) {
        const ArtifactSets sets = Sets();
        const Holding one = HeldBy(f, e.hero, -1), other = HeldBy(f, e.foeHero, e.town);
        const std::string name = Hero(e.hero), otherName = e.foeHero >= 0 ? Hero(e.foeHero) : Town(e.town);
        e.got = PassedOver(base.one, one, base.other, other, sets);
        e.text = e.town >= 0 ? CoreText("replay.step.exchangeTown", {{"town", Town(e.town)}}) : CoreText("replay.step.exchangeMap", {{"hero", name}, {"other", otherName}});
        for (const int sign : {1, -1}) {
            std::vector<std::string> parts, army;
            int spells = 0;
            for (const Entry::Got& g : e.got) {
                if (g.count * sign <= 0) continue;
                if (g.what == Entry::kTroops) army.push_back(Creature(g.sub, g.count * sign));
                else if (g.what == Entry::kArtifact) parts.push_back(CoreText("replay.did.artifact", {{"artifact", Artifact(g.sub)}}));
                else ++spells;
            }
            if (!army.empty()) parts.insert(parts.begin(), CoreText("replay.did.army", {{"army", Joined(army, ", ")}}));
            if (spells) parts.push_back(CoreText("replay.did.spells", {{"count", spells}}));
            if (!parts.empty()) e.text += "; " + (sign > 0 ? name : otherName) + ": " + Joined(parts, "; ");
        }
        if (e.got.empty()) e.text += "; " + CoreText("replay.did.nothingPassed");
        bool changed = false;
        for (const bool first1 : {true, false}) {
            const Holding &was = first1 ? base.one : base.other, &is = first1 ? one : other;
            for (const std::string& line : OrderLines(OrderOf(was, is, sets), is.formation, false)) e.text += Entry::kLine + (first1 ? name : otherName) + ": " + line, changed = true;
        }
        e.words = CoreText("replay.word.exchange");
        // Two heroes have met whatever came of it; in a town it was a look.
        if (e.got.empty() && !changed && e.town >= 0) return Undo(std::move(e));
        Say(std::move(e));
        lastMore.clear();
    }

    // A hero's troops, artifacts or formation, or a garrison's troops, in another order: one row from the first such deed to
    // the last, with what is changed in the end. In the window of an exchange it is a part of that.
    void Prepare(Entry e, const Facts& a, const Facts& b) {
        const bool exchange = last && last->kind == Entry::kExchange && last->day == day && !turn &&
                              (exchangeOpen ? e.hero == last->hero || e.hero == last->foeHero
                                            : inTown && last->town >= 0 && (e.hero < 0 ? e.town == last->town : e.hero == last->hero || e.hero == last->foeHero));
        if (exchange) return TellExchange(*last, b);
        const bool goesOn = last && last->what == Entry::kPrepared && last->hero == e.hero && last->town == e.town && last->day == e.day && last->turn == e.turn && last->after == e.after;
        const Holding was = goesOn ? base.one : HeldBy(a, e.hero, e.town), is = HeldBy(b, e.hero, e.town);
        const Order order = OrderOf(was, is, Sets());
        if (!goesOn && order == Order{}) return;
        if (goesOn) e = *last;
        base.one = was;
        e.what = Entry::kPrepared, e.sub = -1;
        e.got.clear();
        for (const auto& [type, counts] : order.stacks) e.got.push_back({Entry::kTroops, type, 0});
        for (const auto* const made : {&order.assembled, &order.takenApart})
            for (const int32_t id : *made) e.got.push_back({Entry::kArtifact, id, 0});
        for (const int32_t id : order.putOn) e.got.push_back({Entry::kWorn, id, 1});
        for (const int32_t id : order.takenOff) e.got.push_back({Entry::kWorn, id, -1});
        if (order == Order{}) return Undo(std::move(e));
        const std::vector<Entry::Got> got = std::exchange(e.got, {});  // its lines name them
        e.words = CoreText(e.hero >= 0 ? "replay.word.prepare" : "replay.word.prepareTown");
        e.text = RowText(e, e.words, "");
        for (const std::string& line : OrderLines(order, is.formation, true)) e.text += Entry::kLine + line;
        e.got = got;
        Say(std::move(e));
        lastMore.clear();
    }

    static bool OfTheDay(h3::game::Did what) { return what == Did::kDayEvent || what == Did::kTownEvent; }

    void Doing(const PlayerDid& d, bool done) {
        if (d.what == Did::kNewDay) return NewDay(done);
        if (done) {
            if (doing > 0 && --doing == 0) EndDeed();
            return;
        }
        if (doing++ > 0) return;
        if (OfTheDay(d.what)) {
            // It comes before the turn: that is not begun yet.
            if (me < 0) me = Seat();
            if (d.sub == me) deed = Deed{d, {}}, before = Look(), known = true;
            return;
        }
        // Part of the arrival in the town.
        if ((d.what == Did::kTownGift || d.what == Did::kGuildSpells) && (visit || visitOpen)) return;
        if (fighting) {
            // The battle's own end: the level is told after it.
            if (d.what == Did::kLevelUp && battle && d.hero == battle->hero)
                deed = Deed{d, Begin(Entry::kOther)}, deed->entry.round = -1, deed->entry.after = acting >= 0 && !turn, levelBefore = Look();
            return;
        }
        const int of = Changed();
        if (of < 0) return;
        // Monsters that join are what came of the visit to them.
        const std::optional<Visit> met = d.what == Did::kMonstersJoin ? std::exchange(visit, std::nullopt) : std::nullopt;
        const Facts now1 = Look();
        if (!known || !InHand(before, now1, of)) Settle(of, false, true);
        Deed x{d, Begin(d.what == Did::kMonstersJoin ? Entry::kVisit : Entry::kOther)};
        x.entry.after = acting >= 0 && !turn;
        if (met) {
            const h3::game::HeroState& h = Game().heroes[size_t(met->seen.hero)];
            x.entry.spent = std::max(0, met->movement - h.movement), x.entry.left = h.movement;
            x.entry.picture = met->picture;
        }
        deed = std::move(x);
    }
    // Done, or cut by a battle or a visit that is told by itself.
    void EndDeed(bool cut1 = false) {
        if (!deed) return;
        const Deed x = *std::exchange(deed, std::nullopt);
        if (OfTheDay(x.did.what)) {
            BeforeDay::Event e{x.did, x.words, before, Look()};
            before = e.after;
            g_beforeDay.events.push_back(std::move(e));
            if (acting < 0 && !turn && day == before.day) TellEvents();
            return;
        }
        if (fighting) return LevelInBattle(x);
        const int of = Changed();
        Facts seen = Look();
        if (known && of >= 0) TellDeed(x, before, seen, of, cut1);
        before = std::move(seen);
        known = true;
        walks.clear();
    }
    void LevelInBattle(const Deed& x) {
        const Facts seen = Look();
        const size_t hero = size_t(x.did.hero);
        if (!known || hero >= seen.heroes.size() || hero >= before.heroes.size()) return;
        // What the level brought is no part of what the battle did.
        HeroFacts& h = before.heroes[hero];
        const HeroFacts &was = levelBefore.heroes[hero], &is = seen.heroes[hero];
        h.level = is.level, h.learned = is.learned;
        for (size_t i = 0; i < h.skills.size(); ++i) h.skills[i] += is.skills[i] - was.skills[i];
        levelsGot.push_back({x, levelBefore, seen});
    }
    void NewDay(bool done) {
        if (me < 0) return;
        if (!done) {
            Settle(Changed());
            g_beforeDay = {Look().day, now, Game().players[size_t(me)].resources};
            return;
        }
        before = Look();
        known = true;
    }
    void TellEvents() {
        int part1 = 0;
        for (const BeforeDay::Event& x : std::exchange(g_beforeDay.events, {})) {
            Entry e = Begin(Entry::kOther);
            e.part = part1++;
            if (x.after.day == day && me >= 0) TellDeed({x.did, std::move(e), x.words}, x.before, x.after, me, false);
        }
    }
    void TellIncome() {
        if (g_beforeDay.day < 0 || g_beforeDay.day + 1 != Look().day || g_beforeDay.step > now) return;
        Resources change = Game().players[size_t(me)].resources;
        for (size_t r = 0; r < change.size(); ++r) change[r] -= g_beforeDay.stored[r];
        for (const BeforeDay::Event& x : g_beforeDay.events) {
            const Resources given = Difference(x.before, x.after, me);
            for (size_t r = 0; r < change.size(); ++r) change[r] -= given[r];
        }
        g_beforeDay.day = -1;
        Entry e = Begin(Entry::kOther);
        SetGain(e, change);
        if (e.got.empty()) return;
        e.what = Entry::kIncome;
        SayDeed(std::move(e), CoreText("replay.word.income"), {});
    }

    void TellDeed(const Deed& x, const Facts& a, const Facts& b, int of, bool cut1) {
        const PlayerDid& d = x.did;
        const DeedRow& row = RowOf(d.what);
        Entry e = x.entry;
        e.what = row.what, e.hero = d.hero, e.sub = d.sub;
        const Resources change = Difference(a, b, of);
        std::vector<std::string> more, under;
        if (!x.words.empty()) under.push_back(x.words);
        std::vector<int> heroes, garrisons;  // whose troops or artifacts changed
        bool acted = false;
        Army gained;
        const auto grew = [&](const Army& was, const Army& is) {
            for (const auto& [type, count] : is.counts) gained.counts[type] += count;
            for (const auto& [type, count] : was.counts) gained.counts[type] -= count;
        };
        for (size_t i = 0; i < std::min(a.heroes.size(), b.heroes.size()); ++i) {
            const HeroFacts &h = a.heroes[i], &g = b.heroes[i];
            if (h.owner != of && g.owner != of) continue;
            if (h.owner != g.owner) {
                acted = true;
                if (g.owner == of) SetGain(e, HeroFacts{}, HeroFacts{.army = g.army});
                continue;
            }
            const bool moved = h.x != g.x || h.y != g.y || h.z != g.z;
            if (int(i) == d.hero && (h.movement != g.movement || h.mana != g.mana || moved)) acted = true;
            SetGain(e, h, g);
            grew(h.army, g.army);
            if (!(h.army == g.army) || h.artifacts != g.artifacts) heroes.push_back(int(i));
            if (g.level > h.level && d.what != Did::kLevelUp) more.push_back(CoreText("replay.did.level", {{"level", g.level}}));
            if (g.level > h.level || h.learned != g.learned || h.spells != g.spells) heroes.push_back(int(i));
            if (moved && int(i) == d.hero) under.push_back(CoreText("replay.did.to", {{"x", g.x}, {"y", g.y}}));
            if (g.mana < h.mana && int(i) == d.hero) under.push_back(CoreText("replay.did.mana", {{"count", h.mana - g.mana}}));
        }
        for (size_t i = 0; i < std::min(a.towns.size(), b.towns.size()); ++i) {
            const TownFacts &t = a.towns[i], &u = b.towns[i];
            if (t.owner != of && u.owner != of) continue;
            if (!(t.army == u.army)) {
                grew(t.army, u.army);
                SetGain(e, HeroFacts{.army = t.army}, HeroFacts{.army = u.army});
                garrisons.push_back(int(i));
            }
            if (d.what != Did::kTownEvent) continue;
            for (int k = 0; k < kBuildingBits; ++k)
                if ((u.built & ~t.built) >> k & 1)
                    if (const std::string name = Building(int(i), k); !name.empty()) under.push_back(name);
        }
        SetGain(e, change);
        std::erase_if(e.got, [](const Entry::Got& g) { return !g.count; });
        e.FindUpgrades([this](int type) { return UpgradeOf(type); });
        // An event that said nothing and gave nothing is nothing the player has seen.
        const bool ran = !cut1 && (d.what == Did::kSleep || d.what == Did::kAssemble || d.what == Did::kDisassemble);
        if (d.what == Did::kGarrison) acted = acted || !cut1;
        if (e.got.empty() && more.empty() && under.empty() && !acted && !ran) return;

        if (e.hero < 0 && heroes.size() == 1) e.hero = heroes[0];
        if (inTown || d.town >= 0) e.town = d.town >= 0 ? d.town : TownHere(garrisons, e.hero, b, of);
        if (d.what == Did::kRecruit && (e.town >= 0 || inTown)) {
            for (auto it = gained.counts.begin(); it != gained.counts.end();) it = it->second > 0 ? std::next(it) : gained.counts.erase(it);
            return TellPurchase(e.town, gained, change);
        }
        std::string what = CoreText(row.word);
        switch (d.what) {
        case Did::kGive: what = CoreText(row.word, {{"player", LowerFirst(Color(d.sub))}}); break;
        case Did::kCast: what = CoreText("replay.step.spell", {{"spell", SpellName(d.sub)}}); break;
        case Did::kLevelUp:
            e.sub = a.heroes[size_t(d.hero)].level, e.who = b.heroes[size_t(d.hero)].level;
            what = LevelWords(e);
            break;
        case Did::kSleep:
            e.sub = Game().heroes[size_t(d.hero)].isSleeping ? 1 : 0;
            if (!e.sub) what = CoreText("replay.word.wake");
            break;
        case Did::kTownGift: e.sub = 0; break;
        case Did::kGuildSpells: e.sub = 1; break;
        case Did::kAssemble:
        case Did::kDisassemble: e.town = -1, e.got.clear(); return Prepare(std::move(e), a, b);
        case Did::kHireHero:
        case Did::kCastleGate: e.town = -1; break;
        case Did::kMonstersJoin:
            e.words = CoreText(row.word);
            e.text = RowText(e, what, Joined(more, "; "));
            return Say(std::move(e));
        default: break;
        }
        if (d.what == Did::kCast) {
            e.town = -1;
            e.words = SpellName(d.sub), e.text = RowText(e, what, Joined(more, "; "));
            for (const std::string& line : under) e.text += Entry::kLine + line;
            return Say(std::move(e));
        }
        SayDeed(std::move(e), what, more, under);
    }
    std::string Building(int town, int id) const {
        const char* const name = h3::ui::screens::BuildingName(app.data.early.db.texts, Game().towns[size_t(town)].type, id);
        return name ? ToUtf8(name) : "";
    }
    // The town whose window is open: the screen's own, else the one whose garrison changed or where the hero stands.
    int TownHere(const std::vector<int>& garrisons, int hero, const Facts& f, int of) const {
        if (const int town = Game().players[size_t(of)].currentTown; town >= 0) return town;
        if (garrisons.size() == 1) return garrisons[0];
        for (size_t i = 0; i < Game().towns.size(); ++i) {
            const h3::game::TownState& t = Game().towns[i];
            if (hero >= 0 && f.towns[i].owner == of && (t.visitingHero == hero || t.garrisonHero == hero)) return int(i);
        }
        return -1;
    }

    void Compare(const Facts& a, const Facts& b, int of) {
        const size_t heroes = std::min(a.heroes.size(), b.heroes.size()),
                     towns = std::min(a.towns.size(), b.towns.size());
        for (size_t i = 0; i < heroes; ++i)
            if (a.heroes[i].owner == of && !(fought && walks.find(int(i)) == walks.end()))
                TellWalk(int(i), a.heroes[i], b.heroes[i]);

        Resources change = Difference(a, b, of);

        // Each hero's and town's own changes.
        std::vector<std::string> lines;
        std::vector<int> touched;  // the heroes whose troops or artifacts changed
        const int visitor = visit ? visit->seen.hero : -1;
        for (size_t i = 0; i < heroes; ++i) {
            const HeroFacts &x = a.heroes[i], &y = b.heroes[i];
            if (x.owner != of && y.owner != of) continue;
            const std::string name = Hero(int(i));
            if (x.owner != y.owner) {
                if (y.owner == of && (visit ? visit->seen.type : visitOpen ? visitedType : -1) == h3::adv::object::kPrison) {
                    Entry e = Begin(Entry::kOther);
                    e.hero = int(i), e.what = Entry::kFreed;
                    SetGain(e, HeroFacts{}, HeroFacts{.army = y.army});
                    SayDeed(std::move(e), CoreText("replay.word.freed"), {});
                } else if (y.owner == of) {
                    lines.push_back(CoreText("replay.did.hired", {{"hero", name}, {"army", ArmyText(y.army)}}));
                } else {
                    const bool left = fought && battle && battle->hero == int(i) && !battle->won && battle->sub > 0;
                    lines.push_back(CoreText(left ? "replay.did.heroInTavern" : "replay.did.heroGone", {{"hero", name}}));
                }
                continue;
            }
            const std::vector<std::string> parts = HeroChange(x, y, fought);
            if (!(x.army == y.army) || x.artifacts != y.artifacts) touched.push_back(int(i));
            if (!parts.empty())
                lines.push_back((int(i) == visitor || (fought && battle && battle->hero == int(i)) ? "" : name + ": ") +
                                Joined(parts, "; "));
        }
        std::vector<int> garrison;
        for (size_t i = 0; i < towns; ++i)
            if ((a.towns[i].owner == of || b.towns[i].owner == of) && !(a.towns[i].slots == b.towns[i].slots)) garrison.push_back(int(i));
        const int town = TownHere(garrison, touched.empty() ? -1 : touched[0], b, of);
        bool garrisons = false;
        for (size_t i = 0; i < towns; ++i) {
            const TownFacts &x = a.towns[i], &y = b.towns[i];
            if (x.owner != of && y.owner != of) continue;
            std::vector<std::string> parts;
            if (x.owner != y.owner)
                parts.push_back(y.owner == of ? CoreText("replay.did.townTaken") : CoreText("replay.did.townLost"));
            for (int k = 0; k < kBuildingBits; ++k)
                if (x.owner == y.owner && ((y.built & ~x.built) >> k & 1))
                    if (const std::string n = Building(int(i), k); !n.empty()) {
                        Entry e = Begin(Entry::kBuild);
                        e.town = int(i);
                        e.text = CoreText("replay.step.built", {{"town", Town(int(i))}, {"building", n}});
                        e.what = Entry::kBuilding, e.sub = k, e.words = n;
                        if (const std::string cost = ResourceChange(change); !cost.empty()) e.text += "; " + cost;
                        SetGain(e, std::exchange(change, {}));
                        Say(std::move(e));
                    }
            if (!(x.army == y.army)) garrisons = true;
            if (const std::string army = ArmyChange(x.army, y.army, fought); !army.empty()) parts.push_back(army);
            if (!parts.empty()) lines.push_back(Town(int(i)) + ": " + Joined(parts, "; "));
        }

        // What a battle brought is a part of it.
        if (fought && battle) {
            if (const std::string gain = ResourceChange(change); !gain.empty()) lines.push_back(gain);
            if (!lines.empty()) {
                battle->text += "; " + Joined(lines, "; ");
                SetGain(*battle, change);
                if (const size_t h = size_t(battle->hero); battle->hero >= 0 && a.heroes[h].owner == b.heroes[h].owner)
                    SetGain(*battle, a.heroes[h], b.heroes[h]);
                Say(*battle);
            }
            // What its last windows still bring is its own too.
            visited = *battle, visitedType = -1, visitOpen = true;
            return;
        }

        const bool sameTroops = AllTroops(a, of) == AllTroops(b, of);
        // An exchange: a visit to a hero of one's own, or things that only changed hands.
        const int other = visit && visit->seen.type == h3::adv::object::kHero ? MetHero(a, visitor, of) : -1;
        const bool handed = sameTroops && (touched.size() > 1 || (!touched.empty() && garrisons));
        if (other >= 0 || handed) {
            const int one = visitor >= 0 ? visitor : touched[0], with = other >= 0 ? other : touched.size() > 1 ? touched.back() : -1;
            // The meeting itself was told when its window opened; in a town each drag is a look of its own.
            const auto takesPart = [&](int hero) { return hero == last->hero || hero == last->foeHero; };
            if (last && last->kind == Entry::kExchange && other < 0 && last->day == day && !turn && last->town == (inTown ? town : -1) &&
                std::all_of(touched.begin(), touched.end(), takesPart) && !(garrisons && last->foeHero >= 0))
                return TellExchange(*last, b);
            Entry e = Begin(Entry::kExchange);
            e.hero = one, e.foeHero = with;
            e.what = Entry::kMeeting;
            if (inTown) {
                e.town = town;
            } else {
                e.spent = std::max(
                    0, (visit ? visit->movement : a.heroes[size_t(one)].movement) - b.heroes[size_t(one)].movement);
                e.left = b.heroes[size_t(one)].movement;
            }
            base = {HeldBy(a, one, -1), HeldBy(a, with, town)};
            exchangeOpen = other >= 0;
            return TellExchange(std::move(e), b);
        }

        const std::string gain = ResourceChange(change);
        if (giver && giver->won && !visit) {
            if (!gain.empty()) lines.push_back(gain);
            if (lines.empty()) return;
            Entry& e = giver->row;
            if (e.got.empty() && last && last->step > e.step) e.step = now;  // a level came before it
            const std::string own = Hero(e.hero) + ": ";
            for (std::string& line : lines)
                if (line.rfind(own, 0) == 0) line.erase(0, own.size());
            if (const size_t h = size_t(e.hero); a.heroes[h].owner == b.heroes[h].owner) SetGain(e, a.heroes[h], b.heroes[h]);
            SetGain(e, change);
            e.text += "; " + Joined(lines, "; ");
            return Say(e);
        }
        if (visit) {
            if (!gain.empty()) lines.push_back(gain);
            return TellVisit(lines, a, b, change);
        }
        if (visitOpen && visited && visited->day == day) {
            if (!gain.empty()) lines.push_back(gain);
            notes.clear();
            if (lines.empty()) return;
            // The visitor's name stands before it already.
            const std::string own = Hero(visited->hero) + ": ";
            for (std::string& line : lines)
                if (line.rfind(own, 0) == 0) line.erase(0, own.size());
            visited->text += "; " + Joined(lines, "; ");
            if (const size_t h = size_t(visited->hero); visited->hero >= 0) SetGain(*visited, a.heroes[h], b.heroes[h]);
            SetGain(*visited, change);
            return Say(*visited);
        }
        if (cheated && last && !(gain.empty() && lines.empty())) {
            if (!gain.empty()) lines.push_back(gain);
            last->text += "; " + Joined(lines, "; ");
            SetGain(*last, change);
            if (touched.size() == 1) SetGain(*last, a.heroes[size_t(touched[0])], b.heroes[size_t(touched[0])]);
            return Say(*last);
        }
        if (!gain.empty()) lines.push_back(lines.empty() ? CoreText("replay.did.resources", {{"list", gain}}) : gain);
        if (!lines.empty()) {
            Entry e = Begin(Entry::kOther);
            if (inTown) e.town = town;
            if (touched.size() == 1) e.hero = touched[0];
            if (e.hero >= 0) SetGain(e, a.heroes[size_t(e.hero)], b.heroes[size_t(e.hero)]);
            SetGain(e, change);
            // Nothing said why.
            e.what = Entry::kChanged, e.words = CoreText("replay.word.changed");
            e.text = CoreText("replay.step.changed", {{"what", Joined(lines, "; ")}});
            app.Log("replay: a change without a cause before step " + std::to_string(now) + ": " + e.text);
            return Say(std::move(e));
        }
        for (size_t i = 0; i < heroes; ++i) {
            const HeroFacts &x = a.heroes[i], &y = b.heroes[i];
            if (x.owner != of || y.owner != of) continue;
            if (x.slots == y.slots && x.worn == y.worn && x.formation == y.formation) continue;
            Entry e = Begin(Entry::kOther);
            e.hero = int(i);
            Prepare(std::move(e), a, b);
        }
        for (const int i : garrison) {
            const TownFacts &x = a.towns[size_t(i)], &y = b.towns[size_t(i)];
            if (x.owner != of || y.owner != of) continue;
            Entry e = Begin(Entry::kOther);
            e.town = i;
            Prepare(std::move(e), a, b);
        }
    }

    // In a battle these are among its own things; the list's battle goes on around them.
    Entry BeginOwn() const {
        Entry e = Begin(fighting ? Entry::kAction : Entry::kOther);
        e.part = fighting ? part : 0;
        return e;
    }

    void Cheat(const std::string& code) {
        if (fighting) ++part;
        Entry e = BeginOwn();
        e.what = Entry::kCheat;
        e.text = e.words = CoreText("replay.word.cheat", {{"code", ToUtf8(code)}});
        Say(std::move(e));
        cheated = !fighting;
    }

    void SettingsChanged(const std::vector<std::string>& changes) {
        if (changes.empty()) return;
        if (options.empty()) options = ModOptions();
        if (!settingsAt) settingsAt = BeginOwn();
        for (const std::string& change : changes) {
            const size_t eq = change.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = change.substr(0, eq), value = change.substr(eq + 1);
            const auto [seen, isNew] = settings.try_emplace(key, options[key], value);
            if (!isNew) seen->second.second = value;
            options[key] = value;
        }
    }

    // The windows are closed: one row for all that was changed in them and stayed so.
    void TellSettings() {
        if (!settingsAt) return;
        Entry e = *std::exchange(settingsAt, std::nullopt);
        std::vector<std::string> lines;
        std::string name;
        for (const auto& [key, change] : std::exchange(settings, {})) {
            h3::mod::RuleWords was, is;
            const auto& store = h3::mod::Mods();
            if (change.first == change.second || !DescribeRule(store, key, change.second, is)) continue;
            DescribeRule(store, key, change.first, was);
            name = is.name;
            lines.push_back(CoreText("replay.did.option", {{"option", is.name}, {"old", was.value}, {"new", is.value}, {"mod", is.mod}}));
        }
        if (lines.empty()) return;
        e.what = Entry::kOption;
        e.text = Joined(lines, "; ");
        e.words = lines.size() == 1 ? CoreText("replay.word.option", {{"option", name}}) : CoreText("replay.word.options", {{"count", int(lines.size())}});
        Say(std::move(e));
    }

    // What the game is played with, where it is not the usual.
    void TellRules() {
        options = ModOptions();
        std::vector<std::string> lines;
        for (const auto& [key, value] : options) {
            h3::mod::RuleWords w;
            if (DescribeRule(h3::mod::Mods(), key, value, w) && !w.isDefault)
                lines.push_back(CoreText("replay.did.rule", {{"option", w.name}, {"value", w.value}, {"mod", w.mod}}));
        }
        if (lines.empty()) return;
        constexpr size_t kTold = 12;  // the text's place is small
        if (lines.size() > kTold) {
            const int more = int(lines.size() - kTold);
            lines.resize(kTold);
            lines.push_back(CoreText("replay.did.more", {{"count", more}}));
        }
        Entry e = Begin(Entry::kOther);
        e.what = Entry::kRules, e.words = CoreText("replay.word.rules");
        e.text = CoreText("replay.did.rules", {{"list", Joined(lines, "; ")}});
        tell(e);
    }

    // The hero that is met: it stands where the visit is.
    int MetHero(const Facts& f, int visitor, int of) const {
        const uint32_t at = visit->seen.point;
        for (size_t i = 0; i < f.heroes.size(); ++i) {
            const HeroFacts& h = f.heroes[i];
            if (int(i) != visitor && h.owner == of && h.x == h3::adv::PointX(at) && h.y == h3::adv::PointY(at) &&
                h.z == h3::adv::PointZ(at))
                return int(i);
        }
        return -1;
    }

    void TellVisit(const std::vector<std::string>& lines, const Facts& a, const Facts& b, const Resources& change) {
        namespace object = h3::adv::object;
        const h3::adv::VisitSeen& v = visit->seen;
        Entry e = Begin(Entry::kVisit);
        e.hero = v.hero;
        // Neither is a thing of the map: what lies under a boat, or marks the shore, is not what is done there.
        const bool boards = v.type == object::kBoat, ashore = v.type == object::kAnchorPoint;
        e.words = boards ? CoreText("replay.word.boards") : ashore ? CoreText("replay.word.ashore") : ObjectName(v);
        e.text = Hero(v.hero) + ": " + e.words;
        e.what = v.type == object::kArtifact   ? Entry::kArtifact
                 : v.type == object::kResource ? Entry::kResource
                 : v.type == object::kMonster  ? Entry::kTroops
                 : v.type == object::kTown     ? Entry::kTownGate
                 : boards                      ? Entry::kBoat
                 : ashore                      ? Entry::kAnchor
                                               : Entry::kObject;
        e.sub = v.subtype;
        if (!boards && !ashore) e.picture = visit->picture;
        if (v.type == object::kTown) {
            for (size_t i = 0; i < Game().towns.size(); ++i) {
                const h3::game::TownState& t = Game().towns[i];
                if (t.x == h3::adv::PointX(v.point) && t.y == h3::adv::PointY(v.point) &&
                    t.z == h3::adv::PointZ(v.point))
                    e.town = int(i);
            }
            e.text = CoreText("replay.step.enters", {{"hero", Hero(v.hero)}, {"town", Town(e.town)}});
            e.words = Town(e.town);
            if (const size_t t = size_t(e.town); e.town >= 0 && a.towns[t].owner != b.towns[t].owner) e.player = b.towns[t].owner;  // its flag
        }
        if (const int spent = visit->movement - Game().heroes[size_t(v.hero)].movement; spent > 0)
            e.spent = spent;
        else if (spent < 0)
            e.Add(Entry::kWalk, -1, -spent), e.text += "; " + CoreText("replay.did.moves", {{"count", -spent}});
        e.left = Game().heroes[size_t(v.hero)].movement;
        // The last step, on to the thing itself: often the hero stays where it stood, and no walk is told.
        const HeroFacts& stood = a.heroes[size_t(v.hero)];
        const Entry::Cell from = last && last->kind == Entry::kMove && last->hero == v.hero && !last->way.empty() ? last->way.back() : Entry::Cell{int(stood.x), int(stood.y), int(stood.z)};
        const Entry::Cell place{h3::adv::PointX(v.point), h3::adv::PointY(v.point), h3::adv::PointZ(v.point)};
        if (from.z == place.z && std::max(std::abs(from.x - place.x), std::abs(from.y - place.y)) == 1) e.way = {from, place};
        SetGain(e, a.heroes[size_t(v.hero)], b.heroes[size_t(v.hero)]);
        SetGain(e, change);
        if (!lines.empty()) e.text += "; " + Joined(lines, "; ");
        Say(std::move(e));
        visited = last;
        visitedType = v.type;
        visitOpen = true;
    }
    std::string ObjectName(const h3::adv::VisitSeen& v) const {
        namespace object = h3::adv::object;
        if (v.type == object::kMonster) return CreatureName(v.subtype);
        if (v.type == object::kArtifact) return Artifact(v.subtype);
        const auto& texts = app.data.early.db.texts;
        for (const auto& [type, file] : {std::pair{object::kResource, h3::game::TextFileId::ResourceNames},
                                         std::pair{object::kMine, h3::game::TextFileId::MineNames}}) {
            const auto& names = texts.File(file).lines;
            if (v.type == type && v.subtype >= 0 && size_t(v.subtype) < names.size() && names[size_t(v.subtype)])
                return ToUtf8(names[size_t(v.subtype)]);
        }
        return v.name.empty() ? "?" : ToUtf8(v.name);
    }

    // --- battles ---

    void BattleLine(const std::string& text) {
        std::string line = ToUtf8(text);
        line.erase(std::remove_if(line.begin(), line.end(), [](char c) { return c == '{' || c == '}' || c == '\r'; }),
                   line.end());
        std::replace(line.begin(), line.end(), '\n', ' ');
        while (!line.empty() && line.back() == ' ') line.pop_back();
        if (line.empty() || !Shown()) return;
        Round();
        // "The next round begins": the round's own line says it.
        constexpr int kTextNextRound = 413;
        std::string next = ToUtf8(app.world.General(kTextNextRound));
        while (!next.empty() && next.back() == '.') next.pop_back();
        if (!next.empty() && line.rfind(next, 0) == 0) return;
        if (!act) {  // between two actions: the round's own events, the spells of its beginning
            Entry e = Begin(Entry::kAction);
            e.part = ++part;
            if (!turn) e.step = now, e.after = true;
            e.text = line;
            return Say(std::move(e));
        }
        act->text += (act->text.empty() ? "" : " ") + line;
    }

    bool Shown() const { return battle.has_value(); }  // the battle is one of the list's

    void Round() {
        const h3::combat::Battle* b = app.battle;
        if (!b || !Shown()) return;
        if (b->tacticsPhase) {
            if (!std::exchange(tactics, true)) Say(Entry::kRound, CoreText("replay.placing"));
            return;
        }
        // As the battle's queue counts: the tactics phase has taken the first number.
        const int number = b->turnNumber - (tactics ? 1 : 0);
        if (number == round) return;
        if (tactics && round < 0) {
            Entry e = Begin(Entry::kAction);
            e.part = ++part;
            e.what = Entry::kBegun, e.side = battle->side, e.hero = battle->hero;
            e.text = e.words = CoreText("replay.word.begun");
            begunAt = now;
            Say(std::move(e));
        }
        round = number;
        Say(Entry::kRound, CoreText("replay.round", {{"round", round + 1}}));
    }

    void SeeStacks(const h3::combat::Battle& b) {
        for (size_t side = 0; side < stacks.size(); ++side)
            for (size_t i = 0; i < stacks[side].size(); ++i) {
                const h3::combat::BattleStack& s = b.stacks[side][i];
                const bool there = s.count > 0 && !s.isDead;
                stacks[side][i] = {s.type, there ? s.count : 0,
                                   there ? s.count * s.info.hitPoints - s.healthLost : 0};
            }
    }

    // A stack or a hero acts: what it does before it begins, what came of it after.
    void Action(const h3::combat::Battle& b, bool done) {
        namespace combat = h3::combat;
        using h3::content::BattleAction;
        if (!Shown()) return;
        if (done) return ActionDone(b);
        const bool leaves = b.nextAction == h3::content::Raw(BattleAction::Retreat) || b.nextAction == h3::content::Raw(BattleAction::Surrender);
        if (b.tacticsPhase && !leaves && b.nextAction != h3::content::Raw(BattleAction::Walk)) return;
        Round();
        Entry e = Begin(Entry::kAction);
        e.part = ++part;
        const auto action = BattleAction(b.nextAction);
        e.side = b.currentMonSide;
        const combat::BattleStack& s = b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)];
        if (!turn && !b.tacticsPhase && (part != 1 || ordered != std::pair{b.currentMonSide, b.currentMonIndex})) e.step = now, e.after = true;
        if (!e.after && e.step == begunAt) e.step = now;
        e.who = s.type;
        const char* word = nullptr;
        switch (action) {
        case BattleAction::CastSpell:
            e.what = Entry::kSpell, e.sub = b.nextActionExtra, e.who = -1, e.side = b.currentActiveSide;
            if (const h3::game::HeroState* h = b.field.heroes[size_t(b.currentActiveSide)]) e.hero = h->id;
            break;
        case BattleAction::Walk:
            e.what = b.tacticsPhase ? Entry::kPlaced : Entry::kStep, word = b.tacticsPhase ? "replay.word.placed" : "replay.word.step";
            break;
        case BattleAction::Defend: e.what = Entry::kDefend, word = "replay.word.defend"; break;
        case BattleAction::WalkAttack: e.what = Entry::kStrike, word = "replay.word.strike"; break;
        case BattleAction::Shoot: e.what = Entry::kShot, word = "replay.word.shot"; break;
        case BattleAction::Wait: e.what = Entry::kWait, word = "replay.word.wait"; break;
        case BattleAction::Catapult: e.what = Entry::kWall, word = "replay.word.wall"; break;
        case BattleAction::MonsterSpell: e.what = Entry::kSpell, word = "replay.word.magic"; break;
        case BattleAction::FirstAidTent: e.what = Entry::kHeal, word = "replay.word.heal"; break;
        case BattleAction::Retreat:
        case BattleAction::Surrender: {
            const bool pays = action == BattleAction::Surrender;
            e.what = Entry::kLeave, e.sub = pays ? Entry::kSurrendered : Entry::kFled, word = pays ? "replay.word.surrender" : "replay.word.leave";
            e.who = -1, e.side = b.currentActiveSide;
            if (const h3::game::HeroState* h = b.field.heroes[size_t(e.side)]) e.hero = h->id;
            if (pays) e.Add(Entry::kResource, h3::content::Raw(h3::content::Resource::Gold), -b.nextActionExtra);
            break;
        }
        default: e.what = Entry::kWait, word = "replay.word.skip"; break;
        }
        if (word) e.words = CoreText(word);
        if (action == BattleAction::CastSpell) e.words = SpellName(e.sub);
        if (leaves) e.text = RowText(e, e.words, "");
        if (e.what == Entry::kPlaced) e.text = CoreText("replay.did.stackPlaced", {{"stack", CreatureName(e.who)}});
        SeeStacks(b);
        act = e;
        for (const std::string& n : notes) AddReason(act->reason, n);
        notes.clear();
        act->end = now;
        said = true;
        open = false;
        tell(Entry(*act));  // the viewer may stand here, and leave from here
    }
    std::string SpellName(int spell) const {
        const auto* list = app.data.heroTables.spells;
        return list && spell >= 0 && size_t(spell) < list->size() ? ToUtf8((*list)[size_t(spell)].name) : "?";
    }
    void ActionDone(const h3::combat::Battle& b) {
        if (!act) return;
        if (act->what == Entry::kLeave && (act->sub == Entry::kFled ? b.f132b0 : b.f132b2)[size_t(act->side)]) battle->sub = act->sub;  // nothing forbade it
        const auto before1 = stacks;
        SeeStacks(b);
        int most = 0;
        for (size_t side = 0; side < stacks.size(); ++side)
            for (size_t i = 0; i < stacks[side].size(); ++i) {
                const StackSeen &x = before1[side][i], &y = stacks[side][i];
                if (x.type != y.type) continue;
                const int damage = x.health - y.health, kills = x.count - y.count;
                if (int(side) == act->side) {
                    act->lost += std::max(0, kills);
                    continue;
                }
                act->damage += std::max(0, damage), act->kills += std::max(0, kills);
                if (damage > most) most = damage, act->whom = x.type;
            }
        if (act->text.empty())
            act->text = act->who >= 0 && act->what == Entry::kStep
                            ? CoreText("replay.did.stackMoved", {{"stack", CreatureName(act->who)}})
                            : act->words;
        tell(*act);
        act.reset();
    }

    void Battle(const h3::adv::BattleSeen& b) {
        const int left = b.leftHero >= 0 && size_t(b.leftHero) < Game().heroes.size()
                             ? Game().heroes[size_t(b.leftHero)].owner
                             : -1;
        if (!b.over) {
            const bool event = deed && deed->did.what == Did::kMapEvent;
            EndDeed(true);
            if (event) doing = 0;  // what is done after the battle is told by itself
            const std::optional<Visit> at = visit;  // the way to it is told, the object is the battle's
            giver.reset();
            // A visit whose question was answered first is told already.
            const bool told = !at && visitOpen && visited && visitedType >= 0 && visited->hero == b.leftHero;
            int place = at ? at->seen.type : told ? visitedType : -1, monster = -1;
            if (place < 0 && b.rightHero < 0 && b.rightTown < 0 && b.rightArmy) {  // the hero was met on the way: no visit
                for (size_t i = 0; i < b.rightArmy->types.size() && monster < 0; ++i)
                    if (b.rightArmy->counts[i] > 0) monster = b.rightArmy->types[i];
                if (monster >= 0) place = h3::adv::object::kMonster;
            }
            if (acting < 0 && !turn && b.leftHero >= 0 && (event || (place >= 0 && Gives(place)))) {
                Entry e;
                e.kind = Entry::kVisit, e.part = Entry::kFound;
                e.hero = b.leftHero;
                e.what = event ? Entry::kEvent : place == h3::adv::object::kArtifact ? Entry::kArtifact : place == h3::adv::object::kResource ? Entry::kResource : place == h3::adv::object::kMonster ? Entry::kTroops : Entry::kObject;
                if (monster >= 0) e.sub = monster;
                else if (!event) e.sub = at ? at->seen.subtype : visited->sub, e.picture = at ? at->picture : visited->picture;
                e.words = event ? CoreText("replay.word.event") : monster >= 0 ? CreatureName(monster) : at ? ObjectName(at->seen) : visited->words;
                e.text = Hero(e.hero) + ": " + e.words;
                giver = Giver{std::move(e)};
            }
            SettleWay();
            battle.reset();
            fighting = true;
            round = begunAt = -1, tactics = false, ordered = {-1, -1};  // `part` counts on: a second battle after the same input
            act.reset();
            const bool defends = b.rightPlayer == me && acting >= 0;
            if (acting >= 0 && !ally && !defends) return;  // an enemy's own affairs
            std::vector<std::string> enemy;
            namespace object = h3::adv::object;
            if (at && at->seen.type != object::kMonster && at->seen.type != object::kHero &&
                at->seen.type != object::kTown)
                if (at->seen.type != h3::adv::object::kAnchorPoint) enemy.push_back(ObjectName(at->seen));
            if (b.rightHero >= 0)
                enemy.push_back(Hero(b.rightHero) +
                                (b.rightPlayer >= 0 && !defends ? " (" + Color(b.rightPlayer) + ")" : ""));
            if (b.rightTown >= 0) enemy.push_back(CoreText("replay.battle.town", {{"town", Town(b.rightTown)}}));
            Army army;
            if (b.rightArmy)
                for (size_t i = 0; i < b.rightArmy->types.size(); ++i)
                    army.Add(b.rightArmy->types[i], b.rightArmy->counts[i]);
            if (const std::string troops = ArmyText(army); !troops.empty()) enemy.push_back(troops);
            Entry e = Begin(Entry::kBattle);
            e.hero = defends ? b.rightHero : b.leftHero;
            e.town = b.rightTown;
            e.text = defends
                         ? CoreText(
                               "replay.step.attacked",
                               {{"hero", Hero(b.leftHero)}, {"player", Color(left)}, {"enemy", Joined(enemy, ", ")}})
                         : CoreText("replay.battle", {{"hero", Hero(b.leftHero)}, {"enemy", Joined(enemy, ", ")}});
            e.side = defends ? 1 : 0;
            if (acting >= 0) e.after = !turn, e.player = left;
            e.what = b.rightTown >= 0 ? Entry::kSiege : Entry::kFight;
            e.foeHero = defends ? b.leftHero : b.rightHero;
            int64_t most = 0;
            for (const auto& [type, count] : army.counts)
                if (count > most) most = count, e.foe = type, e.foes = int(count);
            e.words = e.foeHero >= 0    ? Hero(e.foeHero)
                      : b.rightTown >= 0 ? Town(b.rightTown)
                      : e.foe >= 0       ? Creature(e.foe, most) + (army.counts.size() > 1 ? "..." : "")
                                         : Joined(enemy, ", ");
            Say(e);
            battle = *last;
            open = false;
            return;
        }
        fighting = false;
        round = -1;
        act.reset();
        const std::vector<std::string> atEnd = std::exchange(notes, {});
        if (!battle) return;
        // What was said over the battle's results is about the battle.
        for (const std::string& n : atEnd) AddReason(battle->reason, n);
        const bool won = (b.winner == 0) == (battle->hero == b.leftHero);
        battle->end = now;
        battle->won = won ? 1 : 0;
        battle->text += "; " + CoreText(EndOf(*battle).text);
        fought = true;
        cut = acting >= 0;
        tell(*battle);
        last = battle;
        open = false;
        if (!giver) return;
        // All that the battle itself did is there now.
        if (won) Settle(Changed()), visitOpen = false, giver->won = true, giver->row.step = -1, giver->row.day = day;
        else giver.reset();
    }
    // An object that can give something once its guards are beaten, monsters with a treasure too.
    static bool Gives(int type) {
        namespace object = h3::adv::object;
        return type != object::kHero && type != object::kTown && type != object::kGarrison;
    }

    // The walks up to here, before a battle or a visit begins; the visit stays to be told.
    void SettleWay() {
        std::optional<Visit> kept;
        std::swap(kept, visit);
        if (kept) {
            // Its hero's walk was told when the visit began.
            before = Look();
            known = true;
            return;
        }
        Settle(Changed());
    }

    void BeginVisit(const h3::adv::VisitSeen& v) {
        if (v.hero < 0 || size_t(v.hero) >= Game().heroes.size() || Told() < 0) return;
        EndDeed(true);
        const auto stop = stops.find(v.hero);
        const h3::game::HeroState& h = Game().heroes[size_t(v.hero)];
        const int movement = stop != stops.end() ? stop->second : h.movement;
        Settle(Changed());
        giver.reset();  // whose guards were beaten before it was entered: what it gives is told by the visit
        visit = Visit{v, movement, ObjectPicture(v.point)};
    }

    // The DEF of what stands at a point: the object drawn last there whose entrance it is, else the last drawn.
    std::string ObjectPicture(uint32_t point) const {
        const h3::map::MapBody& body = Game().map.map.body;
        const h3::map::MapObjects& o = Game().map.map.objects;
        const int x = h3::adv::PointX(point), y = h3::adv::PointY(point), z = h3::adv::PointZ(point);
        if (x < 0 || y < 0 || x >= body.size || y >= body.size || z < 0 || z > body.underground) return {};
        const h3::map::MapCell& cell = body.cells[size_t((z * body.size + y) * body.size + x)];
        std::string any;
        for (const h3::map::ObjectDraw& d : cell.draws) {
            const size_t i = size_t(d.object);
            const h3::map::ObjectTemplate* const t = i < o.objects.size() ? h3::map::ObjectTypeOf(o, o.objects[i]) : nullptr;
            if (!t) continue;
            if (t->type == cell.objectType) return t->defName;
            any = t->defName;
        }
        return any;
    }

    void Step(int32_t hero) {
        if (hero < 0 || size_t(hero) >= Game().heroes.size()) return;
        const h3::game::HeroState& h = Game().heroes[size_t(hero)];
        if (cut && h.owner == acting) cut = false, OtherTurn(acting);
        Walk& w = walks[hero];
        if (w.cells.empty()) w.first = h.movement;
        w.last = h.movement;
        w.cells.push_back({h.x, h.y, h.z});
    }
};

Watcher::Watcher(App& app, Tell tell) : parts_(std::make_unique<Parts>(app, std::move(tell))) { Hook(); }
Watcher::Watcher(const Watcher& other, bool hooked) : parts_(std::make_unique<Parts>(*other.parts_)), hooked_(hooked) {
    if (hooked) Hook();
}

void Watcher::Hook() {
    Parts* p = parts_.get();
    App& app = p->app;
    app.onCheat = [p](const std::string& code) { p->Cheat(code); };
    app.onBattleLog = [p](const std::string& text) { p->BattleLine(text); };
    g_battle = [p](const h3::adv::BattleSeen& b) { p->Battle(b); };
    g_visit = [p](const h3::adv::VisitSeen& v) { p->BeginVisit(v); };
    g_walk = [p](int32_t hero) { p->Step(hero); };
    g_action = [p](const h3::combat::Battle& b, bool done) { p->Action(b, done); };
    h3::combat::g_actionObserver = [](const h3::combat::Battle& b, bool done) {
        if (g_action) g_action(b, done);
    };
    g_stop = [p](int32_t hero) {
        if (hero >= 0 && size_t(hero) < p->Game().heroes.size())
            p->stops[hero] = p->Game().heroes[size_t(hero)].movement;
    };
    h3::adv::g_stopObserver = [](int32_t hero) {
        if (g_stop) g_stop(hero);
    };
    g_did = [p](const PlayerDid& d, bool done) { p->Doing(d, done); };
    h3::game::g_didObserver = [](const PlayerDid& d, bool done) {
        if (g_did) g_did(d, done);
    };
    h3::adv::g_battleObserver = [](const h3::adv::BattleSeen& b) {
        if (g_battle) g_battle(b);
    };
    h3::adv::g_visitObserver = [](const h3::adv::VisitSeen& v) {
        if (g_visit) g_visit(v);
    };
    h3::adv::g_animateMoveObserver = [](int32_t hero, int32_t, int32_t) {
        if (g_walk) g_walk(hero);
    };
}

Watcher::~Watcher() {
    if (!hooked_) return;
    parts_->app.onCheat = nullptr;
    parts_->app.onBattleLog = nullptr;
    h3::combat::g_actionObserver = nullptr;
    g_action = nullptr;
    h3::adv::g_battleObserver = nullptr;
    h3::game::g_didObserver = nullptr;
    g_did = nullptr;
    h3::adv::g_visitObserver = nullptr;
    h3::adv::g_animateMoveObserver = nullptr;
    h3::adv::g_stopObserver = nullptr;
    g_battle = nullptr;
    g_visit = nullptr;
    g_walk = g_stop = nullptr;
}

void Watcher::Turn(int number, int turn, int32_t player) {
    Parts& p = *parts_;
    if (p.me < 0) p.me = p.Seat();
    p.Settle(p.Changed());
    p.visitOpen = p.exchangeOpen = false;
    p.giver.reset();
    const bool human = p.Game().players[size_t(player)].human, was = p.acting < 0 && p.day > 0;
    p.now = number;
    p.inTown = false;
    if (!human && was && p.open) p.SayTurn(CoreText("replay.step.endTurn"));
    p.open = p.said = false;
    p.turn = turn, p.part = 0;
    const int day = p.before.day;
    if (day != p.day) {
        p.day = day;
        const auto& d = p.Game().date;
        p.last.reset();
        p.Say(Entry::kDay,
              CoreText("replay.day",
                       {{"day", p.day}, {"month", int(d.month)}, {"week", int(d.week)}, {"weekday", int(d.day)}}));
    }
    p.acting = human ? -1 : player;
    p.cut = false, p.turnParts = 0;
    p.ally = !human && h3::game::OnSameTeam(p.Game(), p.me, player);
    if (!human) p.OtherTurn(player);
    if (human) p.me = player, p.TellIncome(), p.TellEvents(), p.turn = 0;
}

void Watcher::Before(int number, const Step* step, const WaitPlace& at) {
    Parts& p = *parts_;
    p.now = number;
    if (p.me < 0) p.me = p.Seat();
    if (p.giver && p.giver->won && p.giver->row.step < 0) p.giver->row.step = number;
    if (at.kind == 'M') p.acting = -1, p.turn = 0;
    if (p.day == 0) p.day = p.Look().day;
    if (number == 0) p.TellRules();
    const bool sinceBefore = p.settingsAt.has_value();
    if (step) p.SettingsChanged(step->options);
    if (at.kind == 'W' && p.fighting && p.battle && p.battle->results < 0)
        for (const h3::ui::Window* w = p.app.wm ? p.app.wm->headWindow : nullptr; w; w = w->nextWindow)
            if (dynamic_cast<const h3::ui::CombatResultsWindow*>(w)) p.battle->results = number;
    if (InBattle(at.kind)) {
        p.Round();
    } else {
        p.between = true;
        p.Settle(p.Changed(), at.kind == 'W');
        p.between = false;
        if (at.kind != 'W') p.cheated = false;
        // What the last input did comes before the settings changed after it.
        if (p.said && p.settingsAt && !sinceBefore) p.settingsAt->step = number;
        if (at.kind != 'W') p.visitOpen = p.exchangeOpen = false, p.giver.reset();
        // Back at the map with nothing done: a look into a town or a window is no part of what comes next.
        const bool map = at.kind == 'M' && at.windows == 1;
        if (p.said || (map && !p.atMap)) p.open = false;
        p.atMap = map;
        p.said = false;
        // A window over a town is the town's.
        if (at.kind != 'W') p.inTown = at.kind == 'T';
    }
    if (at.kind != 'W') p.TellSettings();
    if (!step) return;
    std::vector<std::string> reasons;
    bool ordered = false;
    for (const std::string& n : step->notes) {
        if (n.rfind(kNotRecorded, 0) == 0) {
            const std::string what = n.substr(std::char_traits<char>::length(kNotRecorded));
            Entry e = p.BeginOwn();
            e.step = number;
            e.what = Entry::kLost;
            const std::string name = what.rfind("wheel", 0) == 0 ? CoreText("replay.lost.wheel")
                                                                 : CoreText("replay.lost.menu", {{"what", what.substr(0, what.find(','))}});
            e.words = CoreText("replay.word.lost", {{"what", name}});
            e.text = CoreText("replay.did.lost", {{"what", name}});
            p.Say(std::move(e));
            continue;
        }
        const auto [what, words] = SplitNote(n);
        const std::string text = IsUtf8(words) ? words : ToUtf8(words);
        if (what == NoteKind::kPlan) {
            Entry e = p.Begin(Entry::kPlan);
            e.step = number;
            e.text = text;
            e.what = Entry::kThoughts, e.words = CoreText("replay.word.plan");
            p.tell(e);
        } else if (what != NoteKind::kOrder) {
            reasons.push_back(text);
        } else {
            ordered = true;
            if (!IsCommand(words)) reasons.push_back(text);
        }
    }
    // A new order with a reason of its own: the last one's came to nothing.
    if (ordered && !reasons.empty()) p.notes.clear();
    p.notes.insert(p.notes.end(), reasons.begin(), reasons.end());
}

void Watcher::GoesOn(int number) {
    Parts& p = *parts_;
    if (!p.known || p.acting >= 0 || p.turn || p.fighting || p.Look().day != p.before.day) return;
    WaitPlace map;
    map.kind = 'M', map.windows = 1;
    Before(number, nullptr, map);
}

// Fields with tabs between them: the numbers, the purchase that `last` is, what `last` brought besides, the reasons that wait, what the
// two of an exchange (or the one put in order) had before it, `last`.
std::string Watcher::Memory() const {
    const Parts& p = *parts_;
    if (p.visit || p.giver || p.visitOpen || p.exchangeOpen || p.deed || p.doing || p.act || p.settingsAt || p.fighting || p.fought || !p.levelsGot.empty() || p.acting >= 0 || !p.walks.empty() ||
        !p.known || p.turn || !g_beforeDay.events.empty())
        return "";
    std::ostringstream f;
    f << p.day << " " << p.me << " " << p.first << " " << p.open << " " << p.cheated << " " << p.inTown << " " << p.atMap << "\t";
    for (const auto& [type, count] : p.bought.counts) f << type << " " << count << " ";
    f << "\t";
    for (const int32_t r : p.paid) f << r << " ";
    std::string notes;
    for (const std::string& n : p.notes) notes += n + kNoteEnd;
    const bool ordered = p.last && (p.last->kind == Entry::kExchange || p.last->what == Entry::kPrepared);
    for (std::string s : {p.lastMore, notes, ordered ? HoldingLine(p.base.one) : "", ordered ? HoldingLine(p.base.other) : ""}) {
        std::replace_if(s.begin(), s.end(), [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
        f << "\t" << s;
    }
    if (p.last) f << "\t" << EntryLine(*p.last);
    return f.str();
}

bool Watcher::Remember(const std::string& memory, int number) {
    constexpr size_t kFields = 7, kOne = 5, kOther = 6;
    std::vector<std::string> f{""};
    for (const char c : memory)
        if (c == '\t' && f.size() <= kFields) f.emplace_back();
        else f.back() += c;
    if (f.size() < kFields) return false;
    Parts& p = *parts_;
    if (std::istringstream in(f[0]); !(in >> p.day >> p.me >> p.first >> p.open >> p.cheated >> p.inTown >> p.atMap)) return false;
    std::istringstream bought(f[1]), paid(f[2]);
    int32_t type = 0;
    for (int64_t count = 0; bought >> type >> count;) p.bought.counts[type] = count;
    for (int32_t& r : p.paid) paid >> r;
    p.lastMore = f[3];
    ReadHolding(f[kOne], p.base.one), ReadHolding(f[kOther], p.base.other);
    p.notes.clear();
    for (size_t from = 0, end; (end = f[4].find(kNoteEnd, from)) != std::string::npos; from = end + 1) p.notes.push_back(f[4].substr(from, end - from));
    if (f.size() > kFields) {
        std::vector<std::string> fields{""};
        for (const char c : f[kFields])
            if (c == '\t') fields.emplace_back();
            else fields.back() += c;
        if (Entry e; ReadEntry(fields, e)) p.last = std::move(e);
    }
    p.now = number;
    p.before = p.Look(), p.known = true;
    return true;
}

void Watcher::Did(int number, const Step& step) {
    Parts& p = *parts_;
    p.now = number;
    p.turn = 0;  // from here on the places are told by the inputs
    if (!p.open) p.first = number, p.open = true;
    p.part = 0;
    const h3::combat::Battle* b = p.fighting ? p.app.battle : nullptr;
    p.ordered = b && !b->tacticsPhase ? std::pair{b->currentMonSide, b->currentMonIndex} : std::pair{-1, -1};
    (void)step;
}

}  // namespace app::replay
