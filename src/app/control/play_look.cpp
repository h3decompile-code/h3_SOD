// The "look" methods of the AI player (play_control.h): what is on the screen, the map, in the battle. Reads only.
#include "app/control/play_control.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <typeinfo>

#include "app/app.h"
#include "app/control/access.h"
#include "app/control/battle_lab.h"
#include "app/control/battle_look.h"
#include "h3/adv/pathfinder.h"
#include "h3/combat/human.h"
#include "h3/combat/turn.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/sodsp_queue.h"
#include "h3/ui/widgets.h"

namespace app::control {

namespace ui = h3::ui;
namespace combat = h3::combat;
namespace map = h3::map;

namespace {
int ParamInt(const Json& p, const char* key, int def) {
    const Json* v = p.Find(key);
    return v ? int(v->AsInt(def)) : def;
}

const char* const kResourceKeys[] = {"wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold"};

// The object types with an owner of data the methods decode (objects.txt).
enum ObjectType : int32_t {
    kTypeArtifact = 5, kTypePandora = 6, kTypeDwelling = 17, kTypeDwellingHorde = 20, kTypeEvent = 26,
    kTypeGarrison = 33, kTypeHero = 34, kTypeMine = 53, kTypeMonster = 54, kTypeResource = 79, kTypeSeerHut = 83,
    kTypeSign = 91, kTypeBottle = 59, kTypeScroll = 93, kTypeTown = 98, kTypeQuestGuard = 215, kTypeGarrisonSide = 219,
};
constexpr uint16_t kCellEntranceFlag = 1 << 12;
constexpr uint32_t kMonsterCount = 0xfff, kHasData = 0x80000000u;
constexpr int kMonsterNeverFlees = 17, kMonsterMessage = 19, kTreasureIndex = 19;
constexpr uint32_t kBoxIndex = 0x3ff;
constexpr uint32_t kPileAmount = 0x7ffff;  // of a resource's pile
constexpr int kNoOwner = 0xff, kDaysPerWeek = 7, kDaysPerMonth = 28, kMostCells = 400, kMostSteps = 400;
constexpr int kEventPlayers = 10, kEventForAi = 18, kEventOnce = 19;

Json Pair(int a, int b) {
    Json j = Json::Array();
    j.Push(a);
    j.Push(b);
    return j;
}
Json RangeJson(const Range& r) { return Pair(r.low, r.high); }

Json PointJson(int x, int y, int z) {
    Json j = Json::Array();
    j.Push(x);
    j.Push(y);
    j.Push(z);
    return j;
}

constexpr uint32_t kSpellInBattle = 1;  // SpellInfo::flags
// The hero's skill in the best of a spell's schools (bits: air 1, fire 2, water 4, earth 8), 0..3; magic ground is not
// counted here.
int SchoolLevel(const h3::game::HeroState& h, uint32_t schools) {
    constexpr int kSkills[] = {15, 14, 16, 17};  // Air, Fire, Water, Earth Magic
    int level = 0;
    for (int k = 0; k < 4; ++k)
        if (schools >> k & 1) level = std::max(level, int(h.secSkill[kSkills[k]]));
    return std::min(level, 3);
}

// A check box of any window (the game's sysopchk.def: frame 1 has the mark): whether it is marked; none: another widget.
std::optional<bool> CheckedBox(const ui::Widget& w) {
    const auto* icon = dynamic_cast<const ui::IconWidget*>(&w);
    const auto* button = dynamic_cast<const ui::Button*>(&w);
    const h3::res::Def* picture = icon ? icon->sprite : button ? button->icon : nullptr;
    if (!picture || _stricmp(picture->Name(), "sysopchk.def") != 0) return std::nullopt;
    return (icon ? icon->frame : button->normalFrame) == 1;
}
std::string ClassOf(const ui::Window* w) {
    std::string n = typeid(*w).name();
    const size_t at = n.rfind(':');
    if (at != std::string::npos) return n.substr(at + 1);
    const size_t space = n.rfind(' ');
    return space == std::string::npos ? n : n.substr(space + 1);
}

Json ResourcesJson(const int32_t* r) {
    Json j = Json::Object();
    for (int k = 0; k < 7; ++k)
        if (r[k]) j[kResourceKeys[k]] = r[k];
    return j;
}
}  // namespace

std::string PlayControl::CreatureName(int type, int count) const { return host_.text(app_.ArmyName(type, count)); }

std::string PlayControl::ArmyText(const int32_t* types, const int32_t* counts) const {
    std::string s;
    for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
        if (types[k] < 0 || counts[k] <= 0) continue;
        if (!s.empty()) s += ", ";
        s += std::to_string(k) + ":" + std::to_string(counts[k]) + " " + CreatureName(types[k], counts[k]);
    }
    return s;
}

int PlayControl::LocalPlayer() const {
    if (!app_.gameReady) return -1;
    for (int p = 0; p < map::kPlayerCount; ++p)
        if (app_.state.game.players[size_t(p)].human && app_.world.LocalHuman(p)) return p;
    return -1;
}

std::string PlayControl::ReadyName(Ready r) const {
    switch (r) {
    case Ready::kMap: return "map";
    case Ready::kBattle: return "battle";
    case Ready::kBattleTarget: return "battle_target";
    case Ready::kWindow: return "window";
    default: return "busy";
    }
}

Json PlayControl::WindowJson(bool all) const {
    Json r = Json::Object();
    r["ready"] = ReadyName(ReadyNow());
    const ui::Window* w = app_.wm ? app_.wm->tailWindow : nullptr;
    if (!w) return r;
    r["class"] = ClassOf(w);
    Json& list = r["widgets"] = Json::Array();
    for (const ui::Widget* g = w->headWidget; g; g = g->next) {
        if (!(g->status & ui::kStDrawn)) continue;
        Json e = Json::Object();
        std::string text;
        const char* kind = "";
        if (const auto* entry = dynamic_cast<const ui::TextEntry*>(g)) kind = "entry", text = entry->text;
        else if (const auto* t = dynamic_cast<const ui::TextWidget*>(g)) kind = "text", text = t->text;
        else if (const auto* s = dynamic_cast<const ui::TextScroller*>(g)) {
            kind = "text";
            for (const std::string& line : s->lines) text += (text.empty() ? "" : "\n") + line;
        } else if (const auto* b = dynamic_cast<const ui::Button*>(g)) kind = "button", text = b->text;
        else if (dynamic_cast<const ui::Slider*>(g)) kind = "slider";
        const char* help = g->HelpText();
        if (!*kind && !(help && *help) && !all) continue;  // pictures
        if (std::strcmp(kind, "text") == 0 && text.empty()) continue;
        e["id"] = int(g->id);
        if (*kind) e["kind"] = kind;
        if (!text.empty()) e["text"] = host_.text(text);
        if (help && *help) e["help"] = host_.text(help);
        if (g->status & (ui::kStDisabled | ui::kStAsleep)) e["disabled"] = true;
        if (const std::optional<bool> on = CheckedBox(*g)) e["on"] = *on;
        Json& rect = e["rect"] = Json::Array();
        for (const int v : {w->x + g->x, w->y + g->y, int(g->width), int(g->height)}) rect.Push(v);
        list.Push(std::move(e));
    }
    return r;
}

Json PlayControl::StateJson() const {
    Json r = Json::Object();
    const Ready ready = ReadyNow();
    r["ready"] = ReadyName(ready);
    r["screen"] = host_.screen();
    r["phase"] = app_.phase;
    if (ready == Ready::kWindow && app_.wm && app_.wm->tailWindow) r["window"] = ClassOf(app_.wm->tailWindow);
    if (!app_.gameReady) return r;
    const map::NewMapGame& g = app_.state.game;
    r["day"] = (int(g.date.month) - 1) * kDaysPerMonth + (int(g.date.week) - 1) * kDaysPerWeek + int(g.date.day);
    const int p = LocalPlayer();
    r["player"] = p;
    if (p < 0) return r;
    r["selectedHero"] = g.players[size_t(p)].currentHero;
    r["resources"] = ResourcesJson(g.players[size_t(p)].resources.data());
    Json& heroes = r["heroes"] = Json::Array();
    for (size_t i = 0; i < g.heroes.size(); ++i) {
        const h3::game::HeroState& h = g.heroes[i];
        if (h.owner != p) continue;
        Json e = Json::Object();
        e["id"] = int(i);
        e["name"] = host_.text(h3::game::HeroNameText(h));
        e["at"] = PointJson(h.x, h.y, h.z);
        e["movement"] = h.movement;
        e["maxMovement"] = h.maxMovement;
        e["level"] = int(h.level);
        e["experience"] = h.experience;
        e["spellPoints"] = int(h.spellPoints);
        Json& primary = e["primary"] = Json::Array();
        for (const int8_t v : h.primarySkill) primary.Push(int(v));
        e["army"] = ArmyText(h.armyTypes, h.armyCounts);
        if (h.isSleeping) e["sleeping"] = true;
        heroes.Push(std::move(e));
    }
    Json& towns = r["towns"] = Json::Array();
    for (size_t i = 0; i < g.towns.size(); ++i) {
        const h3::game::TownState& t = g.towns[i];
        if (t.owner != p) continue;
        Json e = Json::Object();
        e["id"] = int(i);
        e["name"] = host_.text(t.name);
        e["at"] = PointJson(t.x, t.y, t.z);
        e["garrison"] = ArmyText(t.garrisonTypes, t.garrisonCounts);
        towns.Push(std::move(e));
    }
    return r;
}

Json PlayControl::BattleJson() const {
    const combat::Battle* b = app_.battle;
    if (!b) throw ApiError{kNotAvailable, "no battle on the screen"};
    Json r = Json::Object();
    r["ready"] = ReadyName(ReadyNow());
    r["round"] = b->turnNumber;
    if (b->tacticsPhase) r["tactics"] = true;
    if (b->autoCombat) r["auto"] = true;
    const combat::StackRef now{int8_t(b->currentMonSide), int8_t(b->currentMonIndex)};
    if (now.side >= 0 && now.side < combat::kSides && now.index >= 0 && now.index < combat::kStacksPerSide)
        r["acting"] = std::string(1, StackLetter(now));
    Json& sides = r["sides"] = Json::Array();
    for (int side = 0; side < combat::kSides; ++side) {
        Json s = Json::Object();
        s["player"] = b->playerIds[size_t(side)];
        s["human"] = b->notAi[size_t(side)] != 0;
        if (const h3::game::HeroState* h = b->field.heroes[size_t(side)]) {
            s["hero"] = host_.text(h3::game::HeroNameText(*h));
            Json& primary = s["primary"] = Json::Array();
            for (const int8_t v : h->primarySkill) primary.Push(int(v));
            s["spellPoints"] = int(h->spellPoints);
            s["castThisRound"] = b->spellsCast[size_t(side)] != 0;
        }
        sides.Push(std::move(s));
    }
    Json& stacks = r["stacks"] = Json::Array();
    for (int side = 0; side < combat::kSides; ++side)
        for (int i = 0; i < combat::kStacksPerSide; ++i) {
            const combat::BattleStack& s = b->stacks[size_t(side)][size_t(i)];
            if (s.type < 0 || (s.count <= 0 && s.startCount <= 0) || i >= b->stackCount[size_t(side)]) continue;
            Json e = Json::Object();
            e["id"] = std::string(1, StackLetter({int8_t(side), int8_t(i)}));
            e["side"] = side;
            e["name"] = CreatureName(s.type, s.count);
            e["type"] = s.type;
            e["count"] = s.count;
            if (s.startCount != s.count) e["start"] = s.startCount;
            if (s.count <= 0) {
                stacks.Push(std::move(e));
                continue;
            }
            e["hex"] = s.position;
            if (s.info.flags & combat::kDoubleWide) e["tail"] = s.position + (s.orientation ? 1 : -1);
            e["health"] = s.info.hitPoints;
            if (s.healthLost) e["lost"] = s.healthLost;
            e["speed"] = combat::StackSpeed(s);
            e["attack"] = s.info.attack;
            e["defence"] = s.info.defence;
            e["damage"] = Pair(s.info.damageLow, s.info.damageHigh);
            if (s.info.flags & combat::kShooter) e["shots"] = s.info.shots;
            if (s.info.flags & combat::kNoRetaliation) e["noRetaliation"] = true;
            if (s.retaliations != 1) e["retaliations"] = s.retaliations;
            e["morale"] = s.morale;
            e["luck"] = s.luck;
            if (s.info.flags & (combat::kWaiting | combat::kDefending))
                e["did"] = s.info.flags & combat::kWaiting ? "waited" : "defends";
            if (s.isDone) e["done"] = true;
            Json effects = Json::Object();
            for (int k = 0; k < combat::kSpellSlots; ++k)
                if (s.spellDuration[k] > 0) effects[host_.text(app_.SpellName(k))] = s.spellDuration[k];
            if (!effects.Members().empty()) e["effects"] = std::move(effects);
            stacks.Push(std::move(e));
        }
    // The order of the coming moves, as SoD_SP's panel shows it.
    ui::QueueCells cells{};
    ui::SodSpQueue(*b, cells);
    std::string queue;
    int round = 0;
    for (const ui::QueueCell& c : cells) {
        if (c.stack.Null() || c.stack.Bad()) continue;
        while (round < c.round) queue += '|', ++round;
        queue += StackLetter(c.stack);
    }
    r["queue"] = queue;
    Json& field = r["field"] = Json::Array();
    for (const std::string& row : FieldMap(*b)) field.Push(row);
    if (b->field.siege) {
        Json& walls = r["walls"] = Json::Array();
        for (const int32_t v : b->wallLevel) walls.Push(v);
    }
    // The human's book: what the side's hero can cast now.
    const int side = b->currentActiveSide;
    if (side >= 0 && side < combat::kSides && b->notAi[size_t(side)] && b->field.heroes[size_t(side)] &&
        !b->spellsCast[size_t(side)]) {
        const h3::game::HeroState& h = *b->field.heroes[size_t(side)];
        const auto& spells = app_.data.early.db.spells;
        Json& book = r["spells"] = Json::Array();
        for (int k = 0; k < h3::game::kHeroSpellCount && size_t(k) < spells.size(); ++k) {
            if (!h.availableSpells[k] || !(spells[size_t(k)].flags & kSpellInBattle)) continue;
            Json e = Json::Object();
            e["spell"] = k;
            e["name"] = host_.text(spells[size_t(k)].name);
            const int level = SchoolLevel(h, uint32_t(spells[size_t(k)].school));
            e["level"] = level;
            e["cost"] = spells[size_t(k)].cost[level];
            book.Push(std::move(e));
        }
    }
    return r;
}

Json PlayControl::OrdersJson(const Json& p) const {
    const combat::Battle* b = app_.battle;
    const BattleAccess* a = app_.battleAccess;
    if (!b || !a) throw ApiError{kNotAvailable, "no battle on the screen"};
    combat::StackRef who{int8_t(b->currentMonSide), int8_t(b->currentMonIndex)};
    if (const Json* s = p.Find("stack")) {
        const std::string t = s->AsString();
        const char c = t.size() == 1 ? t[0] : '?';
        if (c >= 'A' && c < 'A' + combat::kStacksPerSide) who = {0, int8_t(c - 'A')};
        else if (c >= 'a' && c < 'a' + combat::kStacksPerSide) who = {1, int8_t(c - 'a')};
        else throw ApiError{kInvalidParams, "stack: a letter of look.battle"};
    }
    const StackOrders o = OrdersOf(*b, who, *a->path, *a->context);
    Json r = Json::Object();
    r["stack"] = std::string(1, StackLetter(who));
    if (!o.ok) r["incomplete"] = true;
    Json& moves = r["moves"] = Json::Array();
    for (const int h : o.moves) moves.Push(h);
    Json& targets = r["targets"] = Json::Array();
    for (const TargetOrder& t : o.targets) {
        Json e = Json::Object();
        e["hex"] = t.hex;
        if (!t.target.Null()) e["stack"] = std::string(1, StackLetter(t.target));
        e["order"] = t.command == combat::kCommandAttack          ? "attack"
                     : t.command == combat::kCommandShoot         ? "shoot"
                     : t.command == combat::kCommandShootPenalty  ? "shoot_half"
                     : t.command == combat::kCommandFirstAid      ? "heal"
                                                                  : "creature_spell";
        if (t.damage.high) e["damage"] = RangeJson(t.damage), e["kills"] = RangeJson(t.kills);
        if (t.retaliation.high) e["answer"] = RangeJson(t.retaliation);
        if (!t.from.empty()) {
            Json& from = e["from"] = Json::Array();
            bool same = true;
            for (const AttackFrom& f : t.from) same = same && f.damage.high == t.from[0].damage.high;
            for (const AttackFrom& f : t.from) {
                if (same) {
                    from.Push(f.hex);
                    continue;
                }
                Json one = Json::Object();
                one["hex"] = f.hex;
                one["damage"] = RangeJson(f.damage);
                one["kills"] = RangeJson(f.kills);
                from.Push(std::move(one));
            }
        }
        targets.Push(std::move(e));
    }
    return r;
}

// An object at its entrance cell: what it is, what is known of it from the map's data.
Json PlayControl::CellObjectJson(int x, int y, int z) const {
    const map::NewMapGame& g = app_.state.game;
    const map::MapBody& b = g.map.map.body;
    const map::MapObjects& all = g.map.map.objects;
    const map::MapCell& c = b.cells[size_t((z * b.size + y) * b.size + x)];
    Json e = Json::Object();
    e["at"] = PointJson(x, y, z);
    e["type"] = c.objectType;
    if (c.objectSubtype != -1) e["subtype"] = int(c.objectSubtype);
    if (const char* name = app_.adventureAccess && app_.adventureAccess->objectName
                               ? app_.adventureAccess->objectName(c.objectType)
                               : nullptr)
        e["name"] = host_.text(name);
    const auto treasure = [&](const map::Treasure& t) {
        if (!t.message.empty()) e["text"] = host_.text(t.message);
        if (t.hasGuards) e["guards"] = ArmyText(t.guards.types, t.guards.counts);
    };
    switch (c.objectType) {
    case kTypeMonster: {
        const int count = int(c.setup & kMonsterCount);
        e["creature"] = int(c.objectSubtype);
        e["name"] = CreatureName(c.objectSubtype, count);
        e["count"] = count;
        if (c.setup >> kMonsterNeverFlees & 1) e["neverFlees"] = true;
        const size_t at = c.setup >> kMonsterMessage & 0xfff;
        if ((c.setup & kHasData) && at < all.monsterMessages.size()) {
            const map::MonsterMessage& m = all.monsterMessages[at];
            if (!m.message.empty()) e["text"] = host_.text(m.message);
            if (m.artifact >= 0) e["artifact"] = host_.text(app_.ArtifactName(m.artifact));
            const Json res = ResourcesJson(m.resources);
            if (!res.Members().empty()) e["resources"] = res;
        }
        break;
    }
    case kTypeArtifact:
    case kTypeScroll:
    case kTypeResource: {
        if (c.objectType == kTypeArtifact) e["name"] = host_.text(app_.ArtifactName(c.objectSubtype));
        if (c.objectType == kTypeScroll) e["spell"] = host_.text(app_.SpellName(int(c.setup & kBoxIndex)));
        if (c.objectType == kTypeResource && c.objectSubtype >= 0 && c.objectSubtype < h3::game::kResourceCount) {
            e["name"] = kResourceKeys[c.objectSubtype];
            e["amount"] = int(c.setup & kPileAmount);
        }
        const size_t at = c.setup >> kTreasureIndex & 0xfff;
        if ((c.setup & kHasData) && at < all.treasures.size()) treasure(all.treasures[at]);
        break;
    }
    case kTypePandora:
    case kTypeEvent: {
        const size_t at = c.setup & kBoxIndex;
        if (c.objectType == kTypeEvent) {
            e["players"] = int(c.setup >> kEventPlayers & 0xff);
            e["forComputer"] = (c.setup >> kEventForAi & 1) != 0;
            e["once"] = (c.setup >> kEventOnce & 1) != 0;
        }
        if (at >= all.blackBoxes.size()) break;
        const map::BlackBox& box = all.blackBoxes[at];
        treasure(box.treasure);
        if (box.experience) e["experience"] = box.experience;
        if (box.mana) e["spellPoints"] = box.mana;
        if (box.morale) e["morale"] = int(box.morale);
        if (box.luck) e["luck"] = int(box.luck);
        const Json res = ResourcesJson(box.resources);
        if (!res.Members().empty()) e["resources"] = res;
        if (box.primary[0] | box.primary[1] | box.primary[2] | box.primary[3]) {
            Json& primary = e["primary"] = Json::Array();
            for (const uint8_t v : box.primary) primary.Push(int(v));
        }
        if (!box.skills.empty()) {
            Json& skills = e["skills"] = Json::Array();
            for (const auto& s : box.skills)
                skills.Push(host_.text(app_.SkillName(s.first)) + " " + std::to_string(s.second));
        }
        if (!box.artifacts.empty()) {
            Json& list = e["artifacts"] = Json::Array();
            for (const int32_t v : box.artifacts) list.Push(host_.text(app_.ArtifactName(v)));
        }
        if (!box.spells.empty()) {
            Json& list = e["spells"] = Json::Array();
            for (const int32_t v : box.spells) list.Push(host_.text(app_.SpellName(v)));
        }
        const std::string army = ArmyText(box.creatures.types, box.creatures.counts);
        if (!army.empty()) e["creatures"] = army;
        break;
    }
    case kTypeSign:
    case kTypeBottle:
        if (c.setup < all.signs.size()) e["text"] = host_.text(all.signs[c.setup].message);
        break;
    case kTypeMine:
        if (c.setup < all.mines.size()) {
            const map::Mine& m = all.mines[c.setup];
            e["owner"] = m.owner == kNoOwner ? -1 : int(m.owner);
            const std::string army = ArmyText(m.guards.types, m.guards.counts);
            if (!army.empty()) e["guards"] = army;
        }
        break;
    case kTypeGarrison:
    case kTypeGarrisonSide:
        if (c.setup < all.garrisons.size()) {
            const map::Garrison& m = all.garrisons[c.setup];
            e["owner"] = m.owner == kNoOwner ? -1 : int(m.owner);
            e["guards"] = ArmyText(m.army.types, m.army.counts);
        }
        break;
    case kTypeDwelling:
    case kTypeDwellingHorde:
        if (c.setup < all.dwellings.size()) {
            const map::Dwelling& d = all.dwellings[c.setup];
            e["owner"] = d.owner == kNoOwner ? -1 : int(d.owner);
            std::string sale;
            for (int k = 0; k < 4; ++k)
                if (d.creatures[k] >= 0)
                    sale += (sale.empty() ? "" : ", ") + std::to_string(d.counts[k]) + " " +
                            CreatureName(d.creatures[k], d.counts[k]);
            e["sells"] = sale;
            const std::string army = ArmyText(d.guards.types, d.guards.counts);
            if (!army.empty()) e["guards"] = army;
        }
        break;
    case kTypeSeerHut:
    case kTypeQuestGuard: {
        int32_t quest = -1;
        if (c.objectType == kTypeSeerHut && c.setup < all.seerHuts.size()) {
            const map::SeerHut& hut = all.seerHuts[c.setup];
            quest = hut.quest;
            e["reward"] = Pair(hut.rewardType, hut.reward);
            e["reward"].Push(hut.reward2);
        } else if (c.objectType == kTypeQuestGuard && c.setup < all.questGuards.size()) {
            quest = all.questGuards[c.setup].quest;
        }
        if (quest < 0 || size_t(quest) >= all.quests.size()) break;
        const map::Quest& q = all.quests[size_t(quest)];
        e["questType"] = q.type;
        if (app_.adventureAccess && app_.adventureAccess->questText)
            e["quest"] = host_.text(app_.adventureAccess->questText(q));
        if (!q.proposal.empty()) e["text"] = host_.text(q.proposal);
        if (q.deadline >= 0) e["deadline"] = q.deadline;
        break;
    }
    case kTypeHero:
        if (c.setup < g.heroes.size()) {
            const h3::game::HeroState& h = g.heroes[c.setup];
            e["hero"] = int(c.setup);
            e["name"] = host_.text(h3::game::HeroNameText(h));
            e["owner"] = int(h.owner);
            e["army"] = ArmyText(h.armyTypes, h.armyCounts);
        }
        break;
    case kTypeTown:
        for (size_t i = 0; i < g.towns.size(); ++i) {
            const h3::game::TownState& t = g.towns[i];
            if (t.x != x || t.y != y || t.z != z) continue;
            e["town"] = int(i);
            e["name"] = host_.text(t.name);
            e["owner"] = int(t.owner);
            e["garrison"] = ArmyText(t.garrisonTypes, t.garrisonCounts);
        }
        break;
    default: break;
    }
    return e;
}

namespace {
// The search's record of a cell: the cheaper of the two layers; null: no way.
const h3::adv::PathCell* ReachedCell(const h3::adv::SearchArray& s, int size, int x, int y, int z) {
    const h3::adv::PathCell* best = nullptr;
    for (int layer = 0; layer < 2; ++layer) {
        const size_t at = size_t(((layer + 2 * z) * size + y) * size + x);
        if (at >= s.cells.size() || !(s.cells[at].flags & h3::adv::kCellReached)) continue;
        if (!best || s.cells[at].cost < best->cost) best = &s.cells[at];
    }
    return best;
}
}  // namespace

Json PlayControl::ObjectsJson(const Json& p) const {
    if (!app_.gameReady) throw ApiError{kNotAvailable, "no game is running"};
    const map::MapBody& b = app_.state.game.map.map.body;
    const int z = ParamInt(p, "z", 0);
    if (z > (b.underground ? 1 : 0)) throw ApiError{kInvalidParams, "the map has no underground level"};
    const int x0 = std::max(0, ParamInt(p, "x", 0)), y0 = std::max(0, ParamInt(p, "y", 0));
    const int x1 = std::min(b.size, x0 + ParamInt(p, "w", b.size)), y1 = std::min(b.size, y0 + ParamInt(p, "h", b.size));
    const int type = ParamInt(p, "type", -1);
    const bool withCost = p.Has("maxCost");
    const int maxCost = ParamInt(p, "maxCost", 0);
    const AdventureAccess* a = app_.adventureAccess;
    if (withCost) RequireReady(Ready::kMap);
    if (withCost && a && a->seek) {
        // The search from the selected hero, as the pointer over its own neighbourhood makes it.
        const int32_t hero = app_.state.game.players[size_t(std::max(0, LocalPlayer()))].currentHero;
        if (hero < 0 || size_t(hero) >= app_.state.game.heroes.size()) throw ApiError{kNotAvailable, "no hero is selected"};
        const h3::game::HeroState& h = app_.state.game.heroes[size_t(hero)];
        a->seek(h.x, h.y, h.z);
    }
    Json r = Json::Object();
    Json& list = r["objects"] = Json::Array();
    int left = ParamInt(p, "max", kMostCells);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const map::MapCell& c = b.cells[size_t((z * b.size + y) * b.size + x)];
            if (!c.objectType || !(c.flags & kCellEntranceFlag)) continue;
            if (type >= 0 && c.objectType != type) continue;
            const h3::adv::PathCell* way = withCost && a && a->search ? ReachedCell(*a->search, b.size, x, y, z) : nullptr;
            if (withCost && (!way || int(way->cost) > maxCost)) continue;
            if (left-- <= 0) {
                r["more"] = true;
                return r;
            }
            Json e = CellObjectJson(x, y, z);
            if (way) e["cost"] = int(way->cost);
            list.Push(std::move(e));
        }
    return r;
}

Json PlayControl::PathJson(const Json& p) const {
    RequireReady(Ready::kMap);
    const AdventureAccess* a = app_.adventureAccess;
    if (!a || !a->seek || !a->search) throw ApiError{kNotAvailable, "no adventure screen"};
    const map::MapBody& b = app_.state.game.map.map.body;
    const int x = ParamInt(p, "x", 0), y = ParamInt(p, "y", 0), z = ParamInt(p, "z", 0);
    if (x >= b.size || y >= b.size || z > (b.underground ? 1 : 0)) throw ApiError{kInvalidParams, "outside the map"};
    Json r = Json::Object();
    a->seek(x, y, z);
    const h3::adv::PathCell* c = ReachedCell(*a->search, b.size, x, y, z);
    r["reached"] = c != nullptr;
    if (!c) return r;
    r["cost"] = int(c->cost);
    r["movement"] = a->search->movement;
    if (int(c->cost) <= a->search->movement) r["days"] = 0;
    else if (a->search->maxLand > 0) r["days"] = 1 + (int(c->cost) - a->search->movement - 1) / a->search->maxLand;
    Json& cells = r["cells"] = Json::Array();
    std::vector<Json> back;
    const auto sx = [](uint32_t v) { return int(int32_t(v << 22) >> 22); };
    for (int n = 0; c && n < kMostSteps; ++n) {
        const int cx = sx(c->pos), cy = sx(c->pos >> 16), cz = int(c->pos >> 26 & 0xf);
        back.push_back(PointJson(cx, cy, cz));
        if (!c->cost) break;
        const int px = sx(c->parent), py = sx(c->parent >> 16), pz = int(c->parent >> 26 & 0xf);
        if (px == cx && py == cy && pz == cz) break;
        if (px < 0 || py < 0 || px >= b.size || py >= b.size) break;
        c = ReachedCell(*a->search, b.size, px, py, pz);
    }
    for (auto it = back.rbegin(); it != back.rend(); ++it) cells.Push(std::move(*it));
    return r;
}

Json PlayControl::TextsJson() const {
    if (!app_.gameReady) throw ApiError{kNotAvailable, "no game is running"};
    const map::NewMapGame& g = app_.state.game;
    const auto timed = [&](const map::TimedEvent& t, Json& e) {
        e["text"] = host_.text(t.text);
        const Json res = ResourcesJson(t.resources);
        if (!res.Members().empty()) e["resources"] = res;
        e["players"] = int(t.players);
        e["humans"] = t.humans != 0;
        e["computers"] = t.computers != 0;
        e["day"] = int(t.firstDay);
        if (t.period) e["every"] = int(t.period);
    };
    Json r = Json::Object();
    r["name"] = host_.text(g.map.header.name);
    r["description"] = host_.text(g.map.header.description);
    Json& events = r["events"] = Json::Array();
    for (const map::TimedEvent& t : g.map.map.events) {
        Json e = Json::Object();
        timed(t, e);
        events.Push(std::move(e));
    }
    Json& rumors = r["rumors"] = Json::Array();
    for (const map::Rumor& t : g.map.scenario.rumors) rumors.Push(host_.text(t.text));
    return r;
}

void PlayControl::RegisterLook() {
    api_.Register("look.state", [this](const Json&) { return StateJson(); });
    api_.Register("look.window", [this](const Json& p) {
        return WindowJson(p.Has("all") && p.Find("all")->AsBool());
    });
    api_.Register("look.battle", [this](const Json&) { return BattleJson(); });
    api_.Register("look.battle_search", [this](const Json& p) {
        const combat::Battle* b = app_.battle;
        const BattleAccess* a = app_.battleAccess;
        if (!b || !a || !a->loop) throw ApiError{kNotAvailable, "no battle on the screen"};
        LabSetup s;
        const auto number = [&p](const char* name, double otherwise) {
            const Json* v = p.Find(name);
            return v ? v->AsDouble() : otherwise;
        };
        const auto list = [&p](const char* name, auto& out) {
            if (const Json* v = p.Find(name))
                for (size_t i = 0; i < v->Size(); ++i)
                    out.push_back(typename std::decay_t<decltype(out)>::value_type(v->At(i).AsDouble()));
        };
        s.ms = std::clamp(int(number("ms", 1000)), 10, 60000);
        s.seed = uint32_t(number("seed", 1));
        s.manaFloor = int(number("manaFloor", 0));
        s.plays = int(number("plays", 0));
        s.loss = number("loss", s.loss);
        s.computer = number("computer", s.computer);
        s.rounds = int(number("rounds", s.rounds));
        s.explore = number("explore", s.explore);
        list("spells", s.spells), list("casts", s.casts), list("moves", s.moves), list("plan", s.plan), list("weights", s.weights), list("start", s.start), list("place", s.place);
        s.next = int(number("next", 0));
        s.own = number("own", 0) != 0;
        s.planThenComputer = number("then", 0) != 0;
        s.hold = int(number("hold", 0));
        const LabResult found = SearchBattle(*b, *a->loop, *a->context, s);
        Json r = Json::Object();
        r["plays"] = found.plays, r["refused"] = found.refused, r["wins"] = found.wins, r["clean"] = found.clean, r["value"] = found.value;
        if (!found.refusal.empty()) r["refusal"] = found.refusal;
        if (s.next) {
            Json& states = r["states"] = Json::Object();
            for (const auto& [text, n] : found.states) states[text] = n;
        }
        Json& orders = r["orders"] = Json::Array();
        for (const LabOrder& o : found.orders) {
            Json e = Json::Object();
            e["order"] = o.kind, e["visits"] = o.visits, e["value"] = o.value, e["wins"] = o.wins, e["clean"] = o.clean;
            if (o.hex >= 0) e["hex"] = o.hex;
            if (o.from >= 0) e["from"] = o.from;
            if (o.spell >= 0) e["spell"] = o.spell;
            orders.Push(std::move(e));
        }
        return r;
    });
    api_.Register("look.battle_orders", [this](const Json& p) { return OrdersJson(p); });
    api_.Register("look.objects", [this](const Json& p) { return ObjectsJson(p); });
    api_.Register("look.path", [this](const Json& p) { return PathJson(p); });
    api_.Register("look.texts", [this](const Json&) { return TextsJson(); });
}

}  // namespace app::control
