#include "app/control/game_control.h"

#include "app/win.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <typeinfo>

#include "app/app.h"
#include "app/recorder.h"
#include "app/control/image_file.h"
#include "app/control/play_control.h"
#include "h3/game/game_unsaved.h"
#include "h3/content/text.h"

namespace app::control {

namespace {
constexpr int kScan1 = 0x02, kScan0 = 0x0b, kScanQ = 0x10, kScanA = 0x1e, kScanZ = 0x2c, kScanF1 = 0x3b;  // the keyboard's rows begin
constexpr int kDwellings = 7;      // of a town, each upgraded once
constexpr int kNoPlace = 1000;     // a skill the hero's screen has no place for: after all others
// Readable names of small fixed enumerations (presentation only; the numbers are always given too).
const char* const kTerrainNames[] = {"dirt", "sand", "grass", "snow", "swamp", "rough", "subterranean", "lava", "water",
                                     "rock"};
const char* const kTownTypeNames[] = {"Castle", "Rampart", "Tower", "Inferno", "Necropolis", "Dungeon", "Stronghold",
                                      "Fortress", "Conflux"};
const char* const kResourceKeys[] = {"wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold"};
const char* const kPrimaryNames[] = {"attack", "defense", "power", "knowledge"};

constexpr int kObjectHero = 34;
constexpr int kMaxCells = 16384;

int ParamInt(const Json& p, const char* key, int def) {
    const Json* v = p.Find(key);
    return v ? int(v->AsInt(def)) : def;
}

// "class h3::ui::Foo" -> "h3::ui::Foo".
std::string ClassName(const h3::ui::Window* w) {
    std::string n = typeid(*w).name();
    for (const char* prefix : {"class ", "struct "})
        if (n.compare(0, std::strlen(prefix), prefix) == 0) n.erase(0, std::strlen(prefix));
    return n;
}

// Key names of input.key -> set 1 scan codes (what the keyboard handler reads from lParam).
int ScanCode(const Json& key) {
    if (key.IsInteger()) return int(key.AsInt());
    if (!key.IsString()) return -1;
    std::string k = key.AsString();
    for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const char* const kLetters = "qwertyuiop";  // 0x10..0x19
    static const char* const kLetters2 = "asdfghjkl";  // 0x1e..0x26
    static const char* const kLetters3 = "zxcvbnm";    // 0x2c..0x32
    if (k.size() == 1) {
        const char c = k[0];
        if (const char* at = std::strchr(kLetters, c)) return kScanQ + int(at - kLetters);
        if (const char* at = std::strchr(kLetters2, c)) return kScanA + int(at - kLetters2);
        if (const char* at = std::strchr(kLetters3, c)) return kScanZ + int(at - kLetters3);
        if (c >= '1' && c <= '9') return kScan1 + (c - '1');
        if (c == '0') return kScan0;
    }
    static const std::pair<const char*, int> kNamed[] = {
        {"esc", 0x01},   {"escape", 0x01}, {"enter", 0x1c}, {"return", 0x1c}, {"space", 0x39},
        {"tab", 0x0f},   {"backspace", 0x0e}, {"up", 0x48}, {"down", 0x50},    {"left", 0x4b},
        {"right", 0x4d}, {"pageup", 0x49}, {"pagedown", 0x51}, {"home", 0x47}, {"end", 0x4f},
        {"delete", 0x53}, {"shift", 0x2a}, {"ctrl", 0x1d},   {"alt", 0x38},
    };
    for (const auto& n : kNamed)
        if (k == n.first) return n.second;
    if (k.size() >= 2 && k[0] == 'f') {
        const int f = std::atoi(k.c_str() + 1);
        if (f >= 1 && f <= 10) return kScanF1 + f - 1;
        constexpr int kF11 = 11, kF12 = 12, kScanF11 = 0x57;  // F11 and F12 do not follow F10's code
        if (f == kF11 || f == kF12) return kScanF11 + f - kF11;
    }
    return -1;
}
}  // namespace

GameControl::GameControl(App& app) : app_(app) {
    RegisterQueries();
    RegisterCommands();
    PlayControl::Host host;
    host.text = [this](const std::string& s) { return Text(s); };
    host.screen = [this] { return ScreenName(); };
    host.waiting = [this] { return WaitingForInput(); };
    host.scanCode = [](const Json& key) { return ScanCode(key); };
    play_ = std::make_unique<PlayControl>(app_, api_, events_, std::move(host));
}

GameControl::~GameControl() {
    app_.platform.shown = nullptr;
    Stop();
}

bool GameControl::Start(const std::string& pipeName, std::string* error) {
    if (!pipe_.Start(pipeName, error)) return false;
    // The phase's events as the game loop sets it (a computer's turn may run without a pump).
    auto phase = app_.onPhase;
    app_.onPhase = [this, phase](const std::string& p) {
        if (phase) phase(p);
        PhaseEvents();
    };
    // The dialogs reach the events through the hooks App calls before each box is built (chained: a test's hook
    // stays).
    auto normal = app_.onNormalDialog;
    app_.onNormalDialog = [this, normal](const h3::ui::screens::NormalDialogArgs& a) {
        if (normal) normal(a);
        Json d = Json::Object();
        d["kind"] = "normal";
        d["text"] = Text(a.text);
        d["type"] = a.type;
        events_.Add("dialog_opened", std::move(d));
    };
    auto battleLog = app_.onBattleLog;
    app_.onBattleLog = [this, battleLog](const std::string& text) {
        if (battleLog) battleLog(text);
        Json d = Json::Object();
        d["text"] = Text(text);
        events_.Add("battle_log", std::move(d));
    };
    auto extended = app_.onExtendedDialog;
    app_.onExtendedDialog = [this, extended](const std::string& text,
                                             const std::vector<std::pair<int32_t, int32_t>>& rewards) {
        if (extended) extended(text, rewards);
        Json d = Json::Object();
        d["kind"] = "extended";
        d["text"] = Text(text);
        Json& list = d["rewards"] = Json::Array();
        for (const auto& r : rewards) {
            Json e = Json::Array();
            e.Push(r.first);
            e.Push(r.second);
            list.Push(std::move(e));
        }
        events_.Add("dialog_opened", std::move(d));
    };
    return true;
}

void GameControl::Stop() { pipe_.Stop(); }

bool GameControl::WaitingForInput() const {
    return app_.ui.idlePoll && app_.platform.ScriptPending() == 0 && (!app_.input || app_.input->head == app_.input->tail);
}

void GameControl::PhaseEvents() {
    if (app_.phase == seen_.phase) return;
    DayEvents();
    Json c = Json::Object();
    c["from"] = seen_.phase;
    c["to"] = app_.phase;
    events_.Add("phase_changed", std::move(c));
    seen_.phase = app_.phase;
    for (const char* kind : {"human", "computer", "remote"}) {
        const std::string prefix = std::string(kind) + " ";
        if (app_.phase.compare(0, prefix.size(), prefix) == 0) {
            Json t = DateJson();
            t["player"] = std::atoi(app_.phase.c_str() + prefix.size());
            t["kind"] = kind;
            events_.Add("turn_started", std::move(t));
        }
    }
}

void GameControl::DayEvents() {
    if (app_.gameReady != seen_.gameReady) {
        events_.Add(app_.gameReady ? "game_started" : "game_ended", DateJson());
        seen_.gameReady = app_.gameReady;
    }
    const h3::map::GameDate& d = app_.state.game.date;
    if (app_.gameReady && (d.day != seen_.day || d.week != seen_.week || d.month != seen_.month)) {
        seen_.day = d.day, seen_.week = d.week, seen_.month = d.month;
        events_.Add("day_started", DateJson());
    }
}

void GameControl::Service() {
    if (serving_) return;
    serving_ = true;
    try {
        TrackEvents();
        play_->Service();
        pipe_.Service([this](const std::string& line) { return api_.HandleLine(line); });
    } catch (...) {
        serving_ = false;
        throw;
    }
    serving_ = false;
}

std::string GameControl::Text(const std::string& s) const {
    bool ascii = true;
    for (const char c : s) ascii = ascii && static_cast<unsigned char>(c) < 0x80;
    if (ascii) return s;
    // The game's texts are in the system's ANSI code page (the LOD files of a Russian game: 1251).
    const int n = MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), nullptr, 0);
    if (n <= 0) return s;
    std::wstring w(size_t(n), L' ');
    MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), &w[0], n);
    const int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(m), ' ');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), n, &out[0], m, nullptr, nullptr);
    return out;
}

void GameControl::RequireGame() const {
    if (!app_.gameReady) throw ApiError{kNotAvailable, h3::content::CoreText("control.error.noGame")};
}

// --- queries ---

Json GameControl::DateJson() const {
    const auto& d = app_.state.game.date;
    Json r = Json::Object();
    r["running"] = app_.gameReady;
    r["day"] = int(d.day);
    r["week"] = int(d.week);
    r["month"] = int(d.month);
    r["dayNumber"] = (int(d.month) - 1) * 28 + (int(d.week) - 1) * 7 + int(d.day);
    return r;
}

Json GameControl::ArmyJson(const int32_t* types, const int32_t* counts) const {
    Json a = Json::Array();
    for (int s = 0; s < 7; ++s) {
        if (types[s] == -1) continue;
        Json e = Json::Object();
        e["slot"] = s;
        e["creature"] = types[s];
        e["count"] = counts[s];
        e["name"] = Text(app_.ArmyName(types[s], counts[s]));
        a.Push(std::move(e));
    }
    return a;
}

Json GameControl::HeroSummary(int id) const {
    const h3::game::HeroState& h = app_.state.game.heroes[size_t(id)];
    Json r = Json::Object();
    r["id"] = id;
    r["name"] = Text(std::string(h.name, strnlen(h.name, sizeof h.name)));
    r["owner"] = int(h.owner);
    Json& pos = r["position"] = Json::Array();
    pos.Push(int(h.x));
    pos.Push(int(h.y));
    pos.Push(int(h.z));
    r["class"] = h.heroClass;
    r["level"] = int(h.level);
    r["experience"] = h.experience;
    r["movement"] = h.movement;
    r["maxMovement"] = h.maxMovement;
    r["spellPoints"] = int(h.spellPoints);
    r["army"] = ArmyJson(h.armyTypes, h.armyCounts);
    return r;
}

Json GameControl::HeroDetail(int id) const {
    const h3::game::HeroState& h = app_.state.game.heroes[size_t(id)];
    Json r = HeroSummary(id);
    r["female"] = h.isFemale != 0;
    r["picture"] = int(h.picture);
    r["sleeping"] = h.isSleeping != 0;
    r["inBoat"] = (h.flags >> 18 & 1) != 0;
    r["flags"] = static_cast<unsigned long long>(h.flags);
    r["moraleBonus"] = int(h.moraleBonus);
    r["luckBonus"] = int(h.luckBonus);
    Json& prim = r["primary"] = Json::Object();
    for (int k = 0; k < 4; ++k) prim[kPrimaryNames[k]] = int(h.primarySkill[k]);
    // Secondary skills in the hero screen's order (their positions 1, 2, ...); a skill with a level but no position
    // (an edited save) is listed after them.
    struct Skill {
        int position, skill, level;
    };
    std::vector<Skill> skills;
    for (int s = 0; s < h3::game::kSecondarySkillCount; ++s)
        if (h.secSkill[s] != 0 || h.secSkillPosition[s] != 0)
            skills.push_back({h.secSkillPosition[s] > 0 ? int(h.secSkillPosition[s]) : kNoPlace + s, s, int(h.secSkill[s])});
    std::sort(skills.begin(), skills.end(), [](const Skill& a, const Skill& b) { return a.position < b.position; });
    Json& sec = r["secondary"] = Json::Array();
    for (const Skill& s : skills) {
        Json e = Json::Object();
        e["skill"] = s.skill;
        e["name"] = Text(app_.SkillName(s.skill));
        e["level"] = s.level;
        e["position"] = s.position < kNoPlace ? s.position : 0;
        sec.Push(std::move(e));
    }
    r["secondaryCount"] = h.secSkillCount;
    Json& arts = r["artifacts"] = Json::Array();
    for (int s = 0; s < h3::game::kArtifactSlotCount; ++s) {
        if (h.bodyArtifacts[s].id == -1) continue;
        Json e = Json::Object();
        e["slot"] = s;
        e["artifact"] = h.bodyArtifacts[s].id;
        e["name"] = Text(app_.ArtifactName(h.bodyArtifacts[s].id));
        if (h.bodyArtifacts[s].extra != -1) e["extra"] = h.bodyArtifacts[s].extra;
        arts.Push(std::move(e));
    }
    Json& pack = r["backpack"] = Json::Array();
    const int packCount = std::min<int>(h.backpackCount, h3::game::kBackpackSize);
    for (int i = 0; i < packCount; ++i) {
        Json e = Json::Object();
        e["artifact"] = h.backpack[i].id;
        e["name"] = Text(app_.ArtifactName(h.backpack[i].id));
        if (h.backpack[i].extra != -1) e["extra"] = h.backpack[i].extra;
        pack.Push(std::move(e));
    }
    Json& spells = r["spells"] = Json::Array();
    Json& granted = r["spellsAvailable"] = Json::Array();
    for (int s = 0; s < h3::game::kHeroSpellCount; ++s) {
        if (h.learnedSpells[s]) {
            Json e = Json::Object();
            e["spell"] = s;
            e["name"] = Text(app_.SpellName(s));
            spells.Push(std::move(e));
        }
        if (h.availableSpells[s]) granted.Push(s);
    }
    return r;
}

Json GameControl::TownSummary(int id) const {
    const h3::game::TownState& t = app_.state.game.towns[size_t(id)];
    Json r = Json::Object();
    r["id"] = id;
    r["name"] = Text(t.name);
    r["type"] = int(t.type);
    if (t.type < h3::game::kTownTypeCount) r["typeName"] = kTownTypeNames[t.type];
    r["owner"] = int(t.owner);
    Json& pos = r["position"] = Json::Array();
    pos.Push(int(t.x));
    pos.Push(int(t.y));
    pos.Push(int(t.z));
    r["garrisonHero"] = t.garrisonHero;
    r["visitingHero"] = t.visitingHero;
    r["builtThisTurn"] = t.builtThisTurn != 0;
    return r;
}

Json GameControl::TownDetail(int id) const {
    const h3::game::TownState& t = app_.state.game.towns[size_t(id)];
    Json r = TownSummary(id);
    r["mageGuildLevel"] = int(t.mageLevel);
    auto buildingList = [&](uint64_t bits) {
        Json list = Json::Array();
        for (int b = 0; b < 64; ++b) {
            if (!(bits >> b & 1)) continue;
            Json e = Json::Object();
            e["building"] = b;
            if (t.type < h3::game::kTownTypeCount && b < h3::game::kBuildingCount) e["name"] = Text(app_.BuildingName(t.type, b));
            list.Push(std::move(e));
        }
        return list;
    };
    r["built"] = buildingList(t.built);
    r["builtWithIncluded"] = buildingList(t.builtIncluded);
    r["buildable"] = buildingList(t.buildable);
    r["garrison"] = ArmyJson(t.garrisonTypes, t.garrisonCounts);
    // The creatures to recruit by dwelling level (0..6) and upgraded (7..13), as the town's creature table names them.
    Json& recruits = r["recruits"] = Json::Array();
    for (int k = 0; k < 2 * kDwellings; ++k) {
        Json e = Json::Object();
        e["level"] = k % kDwellings;
        e["upgraded"] = k >= kDwellings;
        if (t.type < h3::game::kTownTypeCount) {
            const int creature = app_.data.heroConstants.creatureUpgrades[t.type * 14 + k];
            e["creature"] = creature;
            e["name"] = Text(app_.ArmyName(creature, 2));
        }
        e["available"] = int(t.recruits[k]);
        recruits.Push(std::move(e));
    }
    Json& guild = r["mageGuild"] = Json::Array();
    for (int l = 0; l < h3::game::kGuildLevelCount && l < t.mageLevel; ++l) {
        Json level = Json::Array();
        const int n = std::min<int>(t.guildSpells[l], h3::game::kGuildSlotCount);
        for (int s = 0; s < n; ++s) {
            if (t.spells[l][s] == -1) continue;
            Json e = Json::Object();
            e["spell"] = t.spells[l][s];
            e["name"] = Text(app_.SpellName(t.spells[l][s]));
            level.Push(std::move(e));
        }
        guild.Push(std::move(level));
    }
    return r;
}

Json GameControl::PlayersJson() const {
    const h3::map::NewMapGame& g = app_.state.game;
    Json r = Json::Object();
    r["currentPlayer"] = app_.state.currentPlayer;
    Json& list = r["players"] = Json::Array();
    for (int p = 0; p < h3::map::kPlayerCount; ++p) {
        const h3::map::PlayerState& ps = g.players[size_t(p)];
        Json e = Json::Object();
        e["player"] = p;
        e["color"] = Text(const_cast<App&>(app_).ColorName(p));
        e["name"] = Text(std::string(ps.name.data(), strnlen(ps.name.data(), ps.name.size())));
        e["human"] = ps.human != 0;
        e["aiType"] = ps.aiType;
        e["alive"] = g.isDead[size_t(p)] == 0;
        Json& res = e["resources"] = Json::Object();
        Json& inc = e["income"] = Json::Object();
        for (int k = 0; k < 7; ++k) {
            res[kResourceKeys[k]] = ps.resources[size_t(k)];
            inc[kResourceKeys[k]] = ps.income[size_t(k)];
        }
        Json& tavern = e["tavern"] = Json::Array();
        for (const int32_t hero : ps.tavernHeroes) tavern.Push(int(hero));
        Json& heroes = e["heroes"] = Json::Array();
        for (int i = 0; i < std::min<int>(ps.heroCount, 8); ++i) heroes.Push(ps.heroes[size_t(i)]);
        e["currentHero"] = ps.currentHero;
        Json& towns = e["towns"] = Json::Array();
        const h3::map::PlayerTowns& pt = g.playerTowns[size_t(p)];
        for (int i = 0; i < std::min<int>(pt.count, int(pt.towns.size())); ++i) towns.Push(int(pt.towns[size_t(i)]));
        list.Push(std::move(e));
    }
    return r;
}

std::string GameControl::ScreenName() const {
    if (app_.battle) return "battle";
    if (app_.townManagerStatus && *app_.townManagerStatus == h3::game::kManagerStatusActive) return "town";
    if (app_.advManagerStatus) return "adventure";
    if (app_.gameReady) return "game";
    return "menu";
}

Json GameControl::ScreenJson() const {
    Json r = Json::Object();
    r["screen"] = ScreenName();
    r["phase"] = app_.phase;
    r["gameRunning"] = app_.gameReady;
    r["waitingForInput"] = WaitingForInput();
    r["inputQueued"] = static_cast<unsigned>(app_.platform.ScriptPending());
    r["battlesFought"] = app_.battlesFought;
    Json& windows = r["windows"] = Json::Array();
    if (app_.wm)
        for (const h3::ui::Window* w = app_.wm->headWindow; w; w = w->nextWindow) {
            Json e = Json::Object();
            e["class"] = ClassName(w);
            e["x"] = w->x;
            e["y"] = w->y;
            e["w"] = w->width;
            e["h"] = w->height;
            windows.Push(std::move(e));
        }
    return r;
}

void GameControl::RegisterQueries() {
    api_.Register("game.date", [this](const Json&) { return DateJson(); });
    api_.Register("game.players", [this](const Json&) {
        RequireGame();
        return PlayersJson();
    });
    api_.Register("game.heroes", [this](const Json& p) {
        RequireGame();
        const int player = ParamInt(p, "player", -1);
        const bool all = p.Has("all") && p.Find("all")->AsBool();
        Json r = Json::Object();
        Json& list = r["heroes"] = Json::Array();
        const auto& heroes = app_.state.game.heroes;
        for (int i = 0; i < int(heroes.size()); ++i) {
            const int owner = heroes[size_t(i)].owner;
            if (player >= 0 ? owner != player : !(all || (owner >= 0 && owner < h3::map::kPlayerCount))) continue;
            list.Push(HeroSummary(i));
        }
        return r;
    });
    api_.Register("game.hero", [this](const Json& p) {
        RequireGame();
        const int id = ParamInt(p, "id", -1);
        if (id < 0 || id >= int(app_.state.game.heroes.size()))
            throw ApiError{kInvalidParams, h3::content::CoreText("control.error.noHero", {{"id", id}})};
        return HeroDetail(id);
    });
    api_.Register("game.towns", [this](const Json& p) {
        RequireGame();
        const bool byOwner = p.Has("player");
        const int player = ParamInt(p, "player", -1);
        Json r = Json::Object();
        Json& list = r["towns"] = Json::Array();
        for (int i = 0; i < int(app_.state.game.towns.size()); ++i)
            if (!byOwner || app_.state.game.towns[size_t(i)].owner == player) list.Push(TownSummary(i));
        return r;
    });
    api_.Register("game.town", [this](const Json& p) {
        RequireGame();
        const int id = ParamInt(p, "id", -1);
        if (id < 0 || id >= int(app_.state.game.towns.size()))
            throw ApiError{kInvalidParams, h3::content::CoreText("control.error.noTown", {{"id", id}})};
        return TownDetail(id);
    });
    api_.Register("map.info", [this](const Json&) {
        RequireGame();
        const h3::map::NewMapGame& g = app_.state.game;
        const h3::map::MapBody& b = g.map.map.body;
        Json r = Json::Object();
        r["name"] = Text(g.map.header.name);
        r["description"] = Text(g.map.header.description);
        r["version"] = g.map.header.Version();
        r["size"] = b.size;
        r["underground"] = b.underground != 0;
        r["difficulty"] = int(g.difficulty);
        r["objects"] = static_cast<unsigned>(g.map.map.objects.objects.size());
        r["towns"] = static_cast<unsigned>(g.towns.size());
        return r;
    });
    api_.Register("map.cells", [this](const Json& p) {
        RequireGame();
        const h3::map::MapBody& b = app_.state.game.map.map.body;
        const int z = ParamInt(p, "z", 0);
        if (z > 0 && !b.underground)
            throw ApiError{kInvalidParams, h3::content::CoreText("control.error.noUnderground")};
        const int x0 = ParamInt(p, "x", 0), y0 = ParamInt(p, "y", 0);
        const int x1 = std::min(b.size, x0 + ParamInt(p, "w", 16)), y1 = std::min(b.size, y0 + ParamInt(p, "h", 16));
        if (x0 >= b.size || y0 >= b.size)
            throw ApiError{kInvalidParams, h3::content::CoreText("control.error.outsideMap")};
        if ((x1 - x0) * (y1 - y0) > kMaxCells)
            throw ApiError{kInvalidParams, h3::content::CoreText("control.error.tooManyCells", {{"max", kMaxCells}})};
        Json r = Json::Object();
        r["x"] = x0;
        r["y"] = y0;
        r["z"] = z;
        r["w"] = x1 - x0;
        r["h"] = y1 - y0;
        Json& rows = r["rows"] = Json::Array();
        for (int y = y0; y < y1; ++y) {
            Json row = Json::Array();
            for (int x = x0; x < x1; ++x) {
                const size_t i = (size_t(z) * size_t(b.size) + size_t(y)) * size_t(b.size) + size_t(x);
                if (i >= b.cells.size()) break;
                const h3::map::MapCell& c = b.cells[i];
                Json e = Json::Object();
                e["terrain"] = int(c.terrain);
                if (c.terrain < 10) e["terrainName"] = kTerrainNames[c.terrain];
                if (c.river) e["river"] = int(c.river);
                if (c.road) e["road"] = int(c.road);
                if (c.objectType != 0 || c.objectSubtype != -1) {
                    e["objectType"] = c.objectType;
                    e["objectSubtype"] = int(c.objectSubtype);
                    if (c.objectType == kObjectHero) e["hero"] = static_cast<unsigned long long>(c.setup);
                }
                e["flags"] = int(c.flags);
                row.Push(std::move(e));
            }
            rows.Push(std::move(row));
        }
        // The players' heroes standing in the rectangle: the selected hero of a human's turn is lifted off its cell
        // (advManager's mobilizeCurrHero, as in the original), so its cell does not name it.
        Json& heroes = r["heroes"] = Json::Array();
        const auto& all = app_.state.game.heroes;
        for (int i = 0; i < int(all.size()); ++i) {
            const h3::game::HeroState& h = all[size_t(i)];
            if (h.owner < 0 || h.owner >= h3::map::kPlayerCount || h.z != z || h.x < x0 || h.x >= x1 || h.y < y0 ||
                h.y >= y1)
                continue;
            Json e = Json::Object();
            e["id"] = i;
            e["x"] = int(h.x);
            e["y"] = int(h.y);
            e["owner"] = int(h.owner);
            heroes.Push(std::move(e));
        }
        return r;
    });
    api_.Register("map.objects", [this](const Json& p) {
        RequireGame();
        const h3::map::FullMap& m = app_.state.game.map.map;
        const int size = m.body.size;
        const int z = ParamInt(p, "z", 0);
        const int x0 = ParamInt(p, "x", 0), y0 = ParamInt(p, "y", 0);
        const int x1 = x0 + ParamInt(p, "w", size), y1 = y0 + ParamInt(p, "h", size);
        const bool typed = p.Has("type");
        const int type = ParamInt(p, "type", -1);
        Json r = Json::Object();
        Json& list = r["objects"] = Json::Array();
        const auto& objects = m.objects.objects;
        for (size_t i = 0; i < objects.size(); ++i) {
            const h3::map::MapObject& o = objects[i];
            if (o.z != z || o.x < x0 || o.x >= x1 || o.y < y0 || o.y >= y1) continue;
            const h3::map::ObjectTemplate* t =
                o.templateIndex < m.objects.templates.size() ? &m.objects.templates[o.templateIndex] : nullptr;
            if (typed && (!t || t->type != type)) continue;
            Json e = Json::Object();
            e["index"] = static_cast<unsigned>(i);
            e["x"] = int(o.x);
            e["y"] = int(o.y);
            e["z"] = int(o.z);
            if (t) {
                e["type"] = t->type;
                e["subtype"] = t->subtype;
                e["def"] = t->defName;
                e["width"] = int(t->width);
                e["height"] = int(t->height);
            }
            e["setup"] = static_cast<unsigned long long>(o.setup);
            list.Push(std::move(e));
        }
        return r;
    });
    api_.Register("ui.screen", [this](const Json&) { return ScreenJson(); });
    api_.Register("ui.screenshot", [this](const Json& p) {
        const std::string path = p.Find("path")->AsString();
        std::string format = p.Has("format") ? p.Find("format")->AsString() : "";
        if (format.empty()) {
            std::string ext = path.size() >= 4 ? path.substr(path.size() - 4) : "";
            for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            format = ext == ".bmp" ? "bmp" : ext == ".png" ? "png" : "";
            if (format.empty()) throw ApiError{kInvalidParams, h3::content::CoreText("control.error.needFormat")};
        }
        app_.platform.Refresh();  // the presented frame with the pointer, as the script's shot takes it
        const h3::ui::Bitmap16& frame = app_.platform.Frame();
        int w = app_.platform.Width(), h = app_.platform.Height();
        if (!frame.Bytes(0, 0))
            throw ApiError{kNotAvailable, h3::content::CoreText("control.error.noFrame")};
        std::vector<uint8_t> rgb;
        if (p.Has("output") && p.Find("output")->AsBool()) {
            std::vector<uint32_t> pixels;
            Size size;
            if (!app_.platform.PresentedPicture(pixels, size))
                throw ApiError{kNotAvailable, h3::content::CoreText("control.error.noFrame")};
            rgb.reserve(pixels.size() * h3::res::kRgbBytes);
            for (const uint32_t c : pixels)
                for (const int shift : {h3::res::kDeepRedShift, h3::res::kDeepGreenShift, 0}) rgb.push_back(uint8_t(c >> shift));
            w = size.w, h = size.h;
        } else {
            rgb = SurfaceToRgb(frame);
        }
        const std::vector<uint8_t> bytes = format == "png" ? EncodePng(rgb, w, h) : EncodeBmp(rgb, w, h);
        if (!WriteFileBytes(path, bytes))
            throw ApiError{kInternalError, h3::content::CoreText("control.error.cannotWrite", {{"path", path}})};
        Json r = Json::Object();
        r["path"] = path;
        r["format"] = format;
        r["width"] = w;
        r["height"] = h;
        r["bytes"] = static_cast<unsigned>(bytes.size());
        return r;
    });
    api_.Register("ui.record", [this](const Json& p) {
        const std::string folder = p.Find("folder")->AsString();
        Json r = Json::Object();
        r["frames"] = recordedFrames_;
        app_.platform.shown = nullptr;
        if (folder.empty()) return r;
        recordedFrames_ = 0;
        app_.platform.shown = [this, folder, last = std::vector<uint8_t>()]() mutable {
            const h3::ui::Bitmap16& frame = app_.platform.Frame();
            std::vector<uint8_t> rgb = SurfaceToRgb(frame);
            if (rgb == last) return;
            constexpr size_t kNameRoom = 24;
            char name[kNameRoom];
            std::snprintf(name, sizeof name, "\\f%05u.bmp", recordedFrames_);
            if (WriteFileBytes(folder + name, EncodeBmp(rgb, frame.Width(), frame.Height()))) ++recordedFrames_;
            last = std::move(rgb);
        };
        return r;
    });
    const auto recording = [this]() -> replay::Tape& {
        if (!app_.recorder || !app_.recorder->Recording()) throw ApiError{kNotAvailable, h3::content::CoreText("control.error.noRecording")};
        return app_.recorder->File();
    };
    api_.Register("replay.branches", [this, recording](const Json&) {
        replay::Tape& tape = recording();
        const uint32_t tip = tape.Tip();
        Json r = Json::Object(), list = Json::Array();
        r["file"] = Text(tape.File().Path());
        r["bytes"] = double(tape.File().Size());
        for (const replay::Branch& b : replay::Branches(tape.File(), tip)) {
            Json j = Json::Object();
            j["id"] = b.save.id, j["name"] = Text(b.save.name), j["day"] = b.save.day, j["time"] = double(b.save.time);
            j["steps"] = b.steps, j["bytes"] = double(b.own), j["current"] = b.current;
            list.Push(std::move(j));
        }
        r["branches"] = std::move(list);
        return r;
    });
    api_.Register("replay.clean", [this, recording](const Json& p) {
        replay::Tape& tape = recording();
        const Json *remove = p.Find("remove"), *keep = p.Find("keep"), *dry = p.Find("dryRun");
        if (!remove == !keep) throw ApiError{kInvalidParams, h3::content::CoreText("control.error.removeOrKeep")};
        std::vector<uint32_t> named, left;
        const Json& ids = remove ? *remove : *keep;
        for (size_t i = 0; i < ids.Size(); ++i) named.push_back(uint32_t(ids.At(i).AsInt()));
        const uint32_t tip = tape.Tip();
        const replay::Store& file = tape.File();
        std::string error;
        if (remove) {
            if (!replay::Without(file, named, tip, left, &error))
                throw ApiError{kInvalidParams, h3::content::CoreText("control.error.branchNeeded", {{"id", error}})};
        } else {
            for (const uint32_t id : named)
                if (const replay::Block* b = file.Find(id); !b || b->type != replay::BlockType::kSave)
                    throw ApiError{kInvalidParams, h3::content::CoreText("control.error.branchNeeded", {{"id", int(id)}})};
            left = named;
        }
        Json r = Json::Object();
        r["frees"] = double(replay::FreedBy(file, left, tip));
        r["savesLeft"] = unsigned(left.size());
        const bool really = dry && !dry->AsBool();
        r["done"] = really;
        if (really && !tape.Keep(left, &error)) throw ApiError{kInternalError, h3::content::CoreText("control.error.cannotWrite", {{"path", Text(error)}})};
        r["bytes"] = double(tape.File().Size());
        return r;
    });
    api_.Register("events.poll", [this](const Json& p) {
        const Json* since = p.Find("since");
        return events_.Poll(since ? uint64_t(since->AsInt()) : 0, size_t(ParamInt(p, "max", 100)));
    });
}

// --- commands: only what a player can do with the mouse, the keyboard and the menu bar ---

void GameControl::RegisterCommands() {
    auto queue = [this](const ScriptStep& s) {
        if (app_.platform.headless) throw ApiError{kNotAvailable, h3::content::CoreText("control.error.headless")};
        app_.platform.QueueInput(s);
        Json r = Json::Object();
        r["queued"] = static_cast<unsigned>(app_.platform.ScriptPending());
        return r;
    };
    api_.Register("input.click", [queue](const Json& p) {
        ScriptStep s;
        const Json* b = p.Find("button");
        const bool right = b && b->AsString() == "right";
        s.kind = right ? ScriptStep::kRightClick : ScriptStep::kClick;
        if (const Json* press = p.Find("press"); right && press && press->AsString() != "click")
            s.kind = press->AsString() == "down" ? ScriptStep::kRightDown : ScriptStep::kRightUp;
        else if (!right && press && press->AsString() == "double")
            s.kind = ScriptStep::kDoubleClick;
        s.x = ParamInt(p, "x", 0);
        s.y = ParamInt(p, "y", 0);
        return queue(s);
    });
    api_.Register("input.move", [queue](const Json& p) {
        ScriptStep s;
        s.kind = ScriptStep::kMove;
        s.x = ParamInt(p, "x", 0);
        s.y = ParamInt(p, "y", 0);
        return queue(s);
    });
    api_.Register("input.key", [queue](const Json& p) {
        const int code = ScanCode(*p.Find("key"));
        if (code <= 0 || code > 0xff)
            throw ApiError{kInvalidParams,
                           h3::content::CoreText("control.error.unknownKey", {{"key", p.Find("key")->Dump()}})};
        ScriptStep s;
        s.kind = ScriptStep::kKey;
        s.x = code;
        return queue(s);
    });
    api_.Register("input.hold", [queue](const Json& p) {
        ScriptStep s;
        s.kind = ScriptStep::kHold;
        for (const Json& key : p.Find("keys")->Elements()) {
            const std::string k = key.IsString() ? key.AsString() : "";
            constexpr int kShift = 1, kCtrl = 4, kAlt = 0x20;  // Platform::Qualifiers
            if (k == "shift") s.x |= kShift;
            else if (k == "ctrl") s.x |= kCtrl;
            else if (k == "alt") s.x |= kAlt;
            else if (k.size() == 1 && std::isalpha(static_cast<unsigned char>(k[0])) && !s.y)
                s.y = std::toupper(static_cast<unsigned char>(k[0]));  // a letter's virtual key is its capital
            else throw ApiError{kInvalidParams, h3::content::CoreText("control.error.unknownKey", {{"key", key.Dump()}})};
        }
        return queue(s);
    });
    api_.Register("input.wait", [queue](const Json& p) {
        ScriptStep s;
        s.kind = ScriptStep::kWait;
        s.ms = ParamInt(p, "ms", 0);
        return queue(s);
    });
    api_.Register("input.menu", [queue](const Json& p) {
        ScriptStep s;
        s.kind = ScriptStep::kMenu;
        s.x = ParamInt(p, "id", 0);
        return queue(s);
    });
    api_.Register("game.end_turn", [this, queue](const Json&) {
        RequireGame();
        if (ScreenName() != "adventure" || app_.phase.compare(0, 6, "human ") != 0)
            throw ApiError{kNotAvailable, h3::content::CoreText("control.error.notHumanTurn",
                                                                {{"screen", ScreenName()}, {"phase", app_.phase}})};
        if (!WaitingForInput()) throw ApiError{kNotAvailable, h3::content::CoreText("control.error.notWaiting")};
        int windows = 0;
        if (app_.wm)
            for (const h3::ui::Window* w = app_.wm->headWindow; w; w = w->nextWindow) ++windows;
        if (windows != 1) throw ApiError{kNotAvailable, h3::content::CoreText("control.error.windowOpen")};
        ScriptStep s;
        s.kind = ScriptStep::kKey;
        s.x = 0x12;  // E: the adventure screen's End Turn
        return queue(s);
    });
    api_.Register("app.quit", [this](const Json&) {
        app_.platform.quit = true;  // the pump throws QuitRequested once this answer is out
        Json r = Json::Object();
        r["quitting"] = true;
        return r;
    });
}

// --- events ---

void GameControl::TrackEvents() {
    DayEvents();
    PhaseEvents();
    const bool battle = app_.battle != nullptr;
    if (battle != seen_.battle) {
        Json b = Json::Object();
        if (!battle) {
            b["winner"] = app_.lastBattleWinner;
            b["battlesFought"] = app_.battlesFought;
        }
        events_.Add(battle ? "battle_started" : "battle_ended", std::move(b));
        seen_.battle = battle;
    }
    const std::string screen = ScreenName();
    if (screen != seen_.screen) {
        Json s = Json::Object();
        s["from"] = seen_.screen;
        s["to"] = screen;
        events_.Add("screen_changed", std::move(s));
        seen_.screen = screen;
    }
    std::vector<const h3::ui::Window*> windows;
    if (app_.wm)
        for (const h3::ui::Window* w = app_.wm->headWindow; w; w = w->nextWindow) windows.push_back(w);
    if (windows != seen_.windows) {
        std::vector<std::string> classes;
        for (const h3::ui::Window* w : windows) classes.push_back(ClassName(w));
        for (size_t i = 0; i < seen_.windows.size(); ++i)
            if (std::find(windows.begin(), windows.end(), seen_.windows[i]) == windows.end()) {
                Json e = Json::Object();
                e["class"] = seen_.windowClasses[i];
                events_.Add("window_closed", std::move(e));
            }
        for (size_t i = 0; i < windows.size(); ++i)
            if (std::find(seen_.windows.begin(), seen_.windows.end(), windows[i]) == seen_.windows.end()) {
                Json e = Json::Object();
                e["class"] = classes[i];
                e["x"] = windows[i]->x;
                e["y"] = windows[i]->y;
                e["w"] = windows[i]->width;
                e["h"] = windows[i]->height;
                events_.Add("window_opened", std::move(e));
            }
        seen_.windows = std::move(windows);
        seen_.windowClasses = std::move(classes);
    }
}

}  // namespace app::control
