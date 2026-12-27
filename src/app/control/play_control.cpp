#include "app/control/play_control.h"

#include "app/win.h"

#include <algorithm>
#include <memory>

#include "app/app.h"
#include "app/control/access.h"
#include "app/control/battle_look.h"
#include "app/recorder.h"
#include "h3/combat/human.h"
#include "h3/combat/turn.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/town_screen.h"
#include "h3/ui/widgets.h"

namespace app::control {

namespace ui = h3::ui;
namespace combat = h3::combat;
namespace map = h3::map;
using ui::screens::SpellbookWindow;

namespace {
constexpr int kSettledServices = 3;         // the game's own work after an input takes a pump or two to begin
constexpr uint64_t kOrderMs = 60000, kLongMs = 15 * 60000;
constexpr uint64_t kBlinkMs = 300;
constexpr int kScanEscape = 0x01, kScanEndTurn = 0x12, kScanExchange = 0x12;
constexpr size_t kLongestFact = 300;
constexpr int kLastScan = 0xff, kRowTries = 10, kViewTries = 6, kBookTurns = 24, kClicksToGo = 2;
// The dialogs' buttons.
constexpr int kIdOk = 0x7802, kIdCancel = 0x7801, kIdAccept = 0x7805, kIdDecline = 0x7806;

int ParamInt(const Json& p, const char* key, int def) {
    const Json* v = p.Find(key);
    return v ? int(v->AsInt(def)) : def;
}

std::string StackKey(combat::StackRef r) { return std::string("stack ") + StackLetter(r); }
}  // namespace

PlayControl::PlayControl(App& app, Dispatcher& api, EventLog& events, Host host)
    : app_(app), api_(api), events_(events), host_(std::move(host)) {
    RegisterLook();
    RegisterPlay();
}

PlayControl::Ready PlayControl::ReadyNow() const {
    if (!host_.waiting() || !app_.wm || !app_.wm->tailWindow) return Ready::kBusy;
    const ui::Window* front = app_.wm->tailWindow;
    if (const combat::Battle* b = app_.battle) {
        const BattleAccess* a = app_.battleAccess;
        if (!a || front != a->window) return Ready::kWindow;
        if (a->manager && a->manager->AwaitsTarget()) return Ready::kBattleTarget;
        const bool players = b->thisNetHasControl && !b->nextAction && !b->autoCombat &&
                             !combat::IsComputerAction(*b).value_or(true);
        return players ? Ready::kBattle : Ready::kBusy;
    }
    if (host_.screen() == "adventure" && app_.adventureAccess && front == app_.adventureAccess->window())
        return app_.phase.compare(0, 6, "human ") == 0 ? Ready::kMap : Ready::kBusy;
    return Ready::kWindow;
}

void PlayControl::RequireReady(Ready r) const {
    // Between two polls of a waiting loop the game looks busy for a moment: what it waited at just before counts.
    Ready now = ReadyNow();
    if (now == Ready::kBusy && GetTickCount64() - steadyMs_ < kBlinkMs) now = steady_;
    if (now != r)
        throw ApiError{kNotAvailable, "the game is not ready for this: it waits at '" + ReadyName(now) + "', not '" +
                                          ReadyName(r) + "'"};
}

// --- the action ---

Json PlayControl::Begin(const std::string& name, std::vector<StepFn> steps, uint64_t timeoutMs,
                        std::function<void(Json&)> report) {
    if (app_.platform.headless) throw ApiError{kNotAvailable, "no window to give input to (headless)"};
    if (action_.id && action_.status == "running")
        throw ApiError{kNotAvailable, "action " + std::to_string(action_.id) + " (" + action_.name + ") still runs"};
    action_ = Action();
    action_.id = nextAction_++;
    action_.name = name;
    action_.steps = std::move(steps);
    action_.before = FactsNow();
    action_.eventsFrom = events_.LastSeq();
    action_.startedMs = GetTickCount64();
    action_.timeoutMs = timeoutMs;
    action_.report = std::move(report);
    settled_ = kSettledServices;  // the first step runs at once when the game waits
    Json r = Json::Object();
    r["action"] = action_.id;
    return r;
}

void PlayControl::Service() {
    if (const Ready now = ReadyNow(); now != Ready::kBusy) steady_ = now, steadyMs_ = GetTickCount64();
    if (!action_.id || action_.status != "running") return;
    if (GetTickCount64() - action_.startedMs > action_.timeoutMs) return Finish("timeout", "the game did not come back");
    // Auto combat for a number of rounds: its button again once they are over.
    if (autoUntilRound_ && app_.battle && app_.battleAccess && app_.battle->autoCombat && host_.waiting() &&
        app_.battle->turnNumber >= autoUntilRound_ && app_.wm->tailWindow == app_.battleAccess->window) {
        autoUntilRound_ = 0;
        try {
            ClickWidget(combat::kButtonAutoCombat);
        } catch (const StepFailure& f) {
            return Finish("failed", f.reason);
        }
    }
    settled_ = ReadyNow() == Ready::kBusy ? 0 : settled_ + 1;
    if (settled_ < kSettledServices) return;
    settled_ = 0;
    if (action_.at >= action_.steps.size()) return Finish("done");
    try {
        const Step s = action_.steps[action_.at]();
        if (s == Step::kDone) action_.at = action_.steps.size();
        else if (s == Step::kNext) ++action_.at;
    } catch (const StepFailure& f) {
        Finish("failed", f.reason);
    }
}

void PlayControl::Finish(const std::string& status, const std::string& reason) {
    Json r = Json::Object();
    const Facts now = FactsNow();
    Json changed = Json::Array();
    const auto cut = [](const std::string& s) {
        return s.size() > kLongestFact ? s.substr(0, kLongestFact) + "..." : s;
    };
    const auto find = [](const Facts& f, const std::string& key) -> const std::string* {
        for (const auto& e : f)
            if (e.first == key) return &e.second;
        return nullptr;
    };
    for (const auto& e : now) {
        const std::string* was = find(action_.before, e.first);
        if (!was) changed.Push(e.first + ": " + cut(e.second));
        else if (*was != e.second) changed.Push(e.first + ": " + cut(*was) + " -> " + cut(e.second));
    }
    for (const auto& e : action_.before)
        if (!find(now, e.first)) changed.Push(e.first + ": gone");
    const bool nothing = changed.Elements().empty();
    action_.status = status == "done" && nothing ? "no_effect" : status;
    r["status"] = action_.status;
    r["order"] = action_.name;
    if (!reason.empty()) r["reason"] = reason;
    r["ready"] = ReadyName(ReadyNow());
    if (action_.report) action_.report(r), action_.status = r.Find("status")->AsString();
    r["changed"] = std::move(changed);
    // What the game said and did meanwhile.
    Json said = Json::Array();
    const Json polled = events_.Poll(action_.eventsFrom, 1000);
    for (const Json& e : polled.Find("events")->Elements()) {
        const std::string type = e.Find("type")->AsString();
        const Json* data = e.Find("data");
        const Json* text = data ? data->Find("text") : nullptr;
        if (type == "battle_log") said.Push(text->AsString());
        else if (type == "dialog_opened") said.Push("dialog: " + (text ? text->AsString() : ""));
        else if (type == "turn_started" || type == "day_started" || type == "battle_started" || type == "battle_ended")
            said.Push(type + " " + (data ? data->Dump() : ""));
    }
    r["log"] = std::move(said);
    action_.result = std::move(r);
}

PlayControl::Facts PlayControl::FactsNow() const {
    Facts f;
    f.push_back({"screen", host_.screen()});
    if (app_.wm && app_.wm->tailWindow) {
        const ui::Window* w = app_.wm->tailWindow;
        const Json window = WindowJson();
        std::string text;
        if (const Json* c = window.Find("class")) f.push_back({"window", c->AsString()});
        const bool map = app_.adventureAccess && app_.adventureAccess->window && w == app_.adventureAccess->window();
        const bool battle = app_.battleAccess && w == app_.battleAccess->window;
        // The map's and the battle's own windows show what the facts below say, and the pointer's hints.
        if (!map && !battle)
            if (const Json* list = window.Find("widgets"))
                for (const Json& g : list->Elements())
                    if (const Json* t = g.Find("text")) text += (text.empty() ? "" : " | ") + t->AsString();
        if (!text.empty()) f.push_back({"window text", text});
    }
    if (!app_.gameReady) return f;
    const map::NewMapGame& g = app_.state.game;
    f.push_back({"phase", app_.phase});
    f.push_back({"date", std::to_string(g.date.month) + "/" + std::to_string(g.date.week) + "/" + std::to_string(g.date.day)});
    const int p = LocalPlayer();
    if (p >= 0) {
        std::string res;
        for (const int32_t v : g.players[size_t(p)].resources) res += (res.empty() ? "" : " ") + std::to_string(v);
        f.push_back({"resources", res});
        f.push_back({"selected hero", std::to_string(g.players[size_t(p)].currentHero)});
        for (const h3::game::HeroState& h : g.heroes) {
            if (h.owner != p) continue;
            const std::string name = "hero " + host_.text(h3::game::HeroNameText(h)) + " ";
            f.push_back({name + "at", std::to_string(h.x) + "," + std::to_string(h.y) + "," + std::to_string(h.z)});
            f.push_back({name + "movement", std::to_string(h.movement)});
            f.push_back({name + "experience", std::to_string(h.experience) + " level " + std::to_string(h.level)});
            f.push_back({name + "spell points", std::to_string(h.spellPoints)});
            f.push_back({name + "army", ArmyText(h.armyTypes, h.armyCounts)});
            std::string primary, skills, worn, pack, spells;
            for (const int8_t v : h.primarySkill) primary += std::to_string(v) + " ";
            for (int k = 0; k < h3::game::kSecondarySkillCount; ++k)
                if (h.secSkill[k]) skills += host_.text(app_.SkillName(k)) + " " + std::to_string(h.secSkill[k]) + ", ";
            for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                if (h.bodyArtifacts[k].id >= 0)
                    worn += std::to_string(k) + ":" + host_.text(app_.ArtifactName(h.bodyArtifacts[k].id)) + ", ";
            for (int k = 0; k < std::min<int>(h.backpackCount, h3::game::kBackpackSize); ++k)
                if (h.backpack[k].id >= 0) pack += host_.text(app_.ArtifactName(h.backpack[k].id)) + ", ";
            for (int k = 0; k < h3::game::kHeroSpellCount; ++k)
                if (h.learnedSpells[k]) spells += std::to_string(k) + " ";
            f.push_back({name + "primary", primary});
            f.push_back({name + "skills", skills});
            f.push_back({name + "wears", worn});
            f.push_back({name + "pack", pack});
            f.push_back({name + "spells", spells});
        }
        for (const h3::game::TownState& t : g.towns) {
            if (t.owner != p) continue;
            const std::string name = "town " + host_.text(t.name) + " ";
            f.push_back({name + "garrison", ArmyText(t.garrisonTypes, t.garrisonCounts)});
            f.push_back({name + "built", std::to_string(t.built)});
        }
    }
    if (const combat::Battle* b = app_.battle) {
        const combat::StackRef now{int8_t(b->currentMonSide), int8_t(b->currentMonIndex)};
        f.push_back({"round", std::to_string(b->turnNumber) + (b->tacticsPhase ? " (tactics)" : "")});
        f.push_back({"acting", std::string(1, StackLetter(now))});
        f.push_back({"obstacles", std::to_string(b->obstacles.size())});
        for (int side = 0; side < combat::kSides; ++side) {
            if (const h3::game::HeroState* h = b->field.heroes[size_t(side)])
                f.push_back({"battle hero " + std::to_string(side), std::to_string(h->spellPoints) + " spell points" +
                                                                        (b->spellsCast[size_t(side)] ? ", cast" : "")});
            for (int i = 0; i < b->stackCount[size_t(side)] && i < combat::kStacksPerSide; ++i) {
                const combat::BattleStack& s = b->stacks[size_t(side)][size_t(i)];
                if (s.type < 0) continue;
                std::string v = std::to_string(s.count) + " " + CreatureName(s.type, s.count);
                if (s.count > 0) {
                    v += " hex " + std::to_string(s.position) + " lost " + std::to_string(s.healthLost);
                    if (s.info.flags & combat::kShooter) v += " shots " + std::to_string(s.info.shots);
                    for (int k = 0; k < combat::kSpellSlots; ++k)
                        if (s.spellDuration[k] > 0)
                            v += " " + host_.text(app_.SpellName(k)) + "*" + std::to_string(s.spellDuration[k]);
                }
                f.push_back({StackKey({int8_t(side), int8_t(i)}), v});
            }
        }
    }
    return f;
}

// --- the input ---

void PlayControl::Click(int x, int y, bool right) {
    ScriptStep move, press;
    move.kind = ScriptStep::kMove;
    move.x = x + app_.wm->CanvasX();
    move.y = y + app_.wm->CanvasY();
    press = move;
    press.kind = right ? ScriptStep::kRightClick : ScriptStep::kClick;
    app_.platform.QueueInput(move);
    app_.platform.QueueInput(press);
}

void PlayControl::Key(int scanCode) {
    ScriptStep s;
    s.kind = ScriptStep::kKey;
    s.x = scanCode;
    app_.platform.QueueInput(s);
}

void PlayControl::ClickWidget(int id, bool right) {
    const ui::Window* w = app_.wm->tailWindow;
    bool disabled = false;
    for (const ui::Widget* g = w->headWidget; g; g = g->next) {
        if (g->id != id || !(g->status & ui::kStDrawn)) continue;
        if (g->status & (ui::kStDisabled | ui::kStAsleep)) {
            disabled = true;
            continue;
        }
        const int mx = g->x + g->width / 2, my = g->y + g->height / 2;
        return Click(w->x + mx, w->y + my, right);
    }
    throw StepFailure{disabled ? "widget " + std::to_string(id) + " is disabled"
                               : "the front window has no widget " + std::to_string(id)};
}

void PlayControl::KeyWidget(int id) {
    bool disabled = false;
    for (const ui::Widget* g = app_.wm->tailWindow->headWidget; g; g = g->next) {
        if (g->id != id || !(g->status & ui::kStDrawn)) continue;
        if (g->status & (ui::kStDisabled | ui::kStAsleep)) {
            disabled = true;
            continue;
        }
        if (const auto* b = dynamic_cast<const ui::Button*>(g))
            for (const int code : b->hotKeys)
                if (code) return Key(code);
        throw StepFailure{"widget " + std::to_string(id) + " has no hotkey"};
    }
    throw StepFailure{disabled ? "widget " + std::to_string(id) + " is disabled"
                               : "the front window has no widget " + std::to_string(id)};
}

void PlayControl::ClickHex(int hex) {
    const auto at = HexPixel(hex);
    if (!at) throw StepFailure{"no such hex"};
    Click(at->first, at->second);
}

std::vector<PlayControl::StepFn> PlayControl::SelectHeroSteps(int hero) {
    // The hero's row of the list, scrolled to when it is out of sight. A click on the selected hero would open its
    // screen: none is given then.
    return {[this, hero, tries = 0]() mutable -> Step {
        const int p = LocalPlayer();
        const map::PlayerState& player = app_.state.game.players[size_t(p)];
        if (player.currentHero == hero) return Step::kNext;
        if (tries++ > kRowTries) throw StepFailure{"the hero's row was not reached"};
        const auto* w = dynamic_cast<const ui::advmap::AdvWindow*>(app_.wm->tailWindow);
        if (!w) throw StepFailure{"not at the map"};
        int row = -1;
        for (int k = 0; k < int(player.heroes.size()) && k < player.heroCount; ++k)
            if (player.heroes[size_t(k)] == hero) row = k - w->topHero;
        const int listed = int(std::count_if(player.heroes.begin(), player.heroes.end(), [&](int32_t h) { return h == hero; }));
        if (!listed) throw StepFailure{"the hero is not in the list (not the player's, or in a garrison)"};
        if (row < 0) ClickWidget(ui::advmap::kHeroUpId);
        else if (row >= ui::Lists().heroes) ClickWidget(ui::advmap::kHeroDownId);
        else ClickWidget(ui::Lists().portrait0 + row);
        return Step::kWait;
    }};
}

// --- the orders ---

// An order that was taken goes into the recording as "# do <order>" and "# why <reason>", before its first input (the
// steps run later, from Service).
void PlayControl::RegisterOrder(const std::string& method, std::function<Json(const Json&)> order) {
    api_.Register(method, [this, method, order = std::move(order)](const Json& p) {
        Json r = order(p);
        if (!app_.recorder) return r;
        std::string what = method.substr(method.find('.') + 1);
        for (const auto& [key, value] : p.Members()) {
            if (key == "why") continue;
            if (key == "order") what = value.AsString();
            else what += " " + key + "=" + (value.IsString() ? value.AsString() : value.Dump());
        }
        app_.recorder->Note("do " + what);
        if (const Json* why = p.Find("why")) app_.recorder->Note("why " + why->AsString());
        return r;
    });
}

void PlayControl::RegisterPlay() {
    api_.Register("play.note", [this](const Json& p) {
        if (app_.recorder) app_.recorder->Note("plan " + p.Find("text")->AsString());
        Json r = Json::Object();
        r["recorded"] = app_.recorder != nullptr && app_.recorder->Recording();
        return r;
    });

    api_.Register("play.result", [this](const Json& p) {
        const int id = ParamInt(p, "action", 0);
        if (!action_.id || id != action_.id) throw ApiError{kInvalidParams, "no action " + std::to_string(id)};
        if (action_.status != "running") return action_.result;
        Json r = Json::Object();
        r["status"] = "running";
        return r;
    });

    RegisterOrder("play.select", [this](const Json& p) {
        RequireReady(Ready::kMap);
        return Begin("select", SelectHeroSteps(ParamInt(p, "hero", -1)));
    });

    RegisterOrder("play.go", [this](const Json& p) {
        RequireReady(Ready::kMap);
        const map::MapBody& b = app_.state.game.map.map.body;
        const int x = ParamInt(p, "x", 0), y = ParamInt(p, "y", 0), z = ParamInt(p, "z", 0);
        if (x >= b.size || y >= b.size || z > (b.underground ? 1 : 0)) throw ApiError{kInvalidParams, "outside the map"};
        const int hero = p.Has("hero") ? ParamInt(p, "hero", -1)
                                       : app_.state.game.players[size_t(std::max(0, LocalPlayer()))].currentHero;
        if (hero < 0 || size_t(hero) >= app_.state.game.heroes.size()) throw ApiError{kInvalidParams, "no hero is selected"};
        std::vector<StepFn> steps = SelectHeroSteps(hero);
        // The target into the view: its level by the elevation button, its place by a click on the small map.
        steps.push_back([this, x, y, z, tries = 0]() mutable -> Step {
            int ox = 0, oy = 0, oz = 0;
            app_.adventureAccess->origin(ox, oy, oz);
            const ui::ScreenLayout& l = ui::Layout();
            if (oz == z && x > ox && y > oy && x < ox + l.viewW - 1 && y < oy + l.viewH - 1) return Step::kNext;
            if (tries++ > kViewTries) throw StepFailure{"the view did not reach the cell"};
            if (oz != z) return ClickWidget(ui::advmap::kElevationToggleId), Step::kWait;
            for (const ui::Widget* g = app_.wm->tailWindow->headWidget; g; g = g->next)
                if (g->id == ui::advmap::kRadarId) {
                    const int size = app_.state.game.map.map.body.size;
                    Click(app_.wm->tailWindow->x + g->x + (2 * x + 1) * g->width / (2 * size),
                          app_.wm->tailWindow->y + g->y + (2 * y + 1) * g->height / (2 * size));
                    return Step::kWait;
                }
            throw StepFailure{"no small map"};
        });
        // The first click shows the way, the second one goes (one is enough when the way is already shown).
        struct Went {
            int fromX = 0, fromY = 0, fromZ = 0, movement = 0, clicks = 0;
        };
        const auto went = std::make_shared<Went>();
        const auto clickTarget = [this, x, y] {
            int ox = 0, oy = 0, oz = 0;
            app_.adventureAccess->origin(ox, oy, oz);
            const ui::Window* w = app_.wm->tailWindow;
            for (const ui::Widget* g = w->headWidget; g; g = g->next)
                if (g->id == ui::advmap::kMapId) {
                    constexpr int kTile = ui::ScreenLayout::kTile;
                    return Click(w->x + g->x + (x - ox) * kTile + kTile / 2, w->y + g->y + (y - oy) * kTile + kTile / 2);
                }
            throw StepFailure{"no map on the screen"};
        };
        steps.push_back([this, hero, went, clickTarget]() -> Step {
            const h3::game::HeroState& h = app_.state.game.heroes[size_t(hero)];
            if (!went->clicks) went->fromX = h.x, went->fromY = h.y, went->fromZ = h.z, went->movement = h.movement;
            const bool moved = h.x != went->fromX || h.y != went->fromY || h.z != went->fromZ ||
                               h.movement != went->movement || h.owner != LocalPlayer();
            if (went->clicks && (moved || ReadyNow() != Ready::kMap)) return Step::kDone;
            if (went->clicks == kClicksToGo) return Step::kDone;
            ++went->clicks;
            clickTarget();
            return Step::kWait;
        });
        return Begin("go", std::move(steps), kOrderMs, [this, hero, x, y, z, went](Json& r) {
            const h3::game::HeroState& h = app_.state.game.heroes[size_t(hero)];
            r["arrived"] = h.x == x && h.y == y && h.z == z;
            Json& at = r["at"] = Json::Array();
            at.Push(int(h.x));
            at.Push(int(h.y));
            at.Push(int(h.z));
            r["movement"] = h.movement;
            // The hero selected or the view moved is not the order's effect.
            if (went->clicks && h.x == went->fromX && h.y == went->fromY && h.z == went->fromZ &&
                h.movement == went->movement && ReadyNow() == Ready::kMap && r.Find("status")->AsString() == "done")
                r["status"] = "no_effect";
        });
    });

    RegisterOrder("play.click", [this](const Json& p) {
        const bool right = p.Has("right") && p.Find("right")->AsBool();
        if (const Json* id = p.Find("widget"))
            return Begin("click", {[this, id = int(id->AsInt()), right] { return ClickWidget(id, right), Step::kNext; }});
        if (!p.Has("x") || !p.Has("y")) throw ApiError{kInvalidParams, "give 'widget', or 'x' and 'y'"};
        return Begin("click", {[this, x = ParamInt(p, "x", 0), y = ParamInt(p, "y", 0), right] {
                         return Click(x, y, right), Step::kNext;
                     }});
    });

    RegisterOrder("play.answer", [this](const Json& p) {
        RequireReady(Ready::kWindow);
        const bool yes = p.Find("yes")->AsBool();
        return Begin("answer", {[this, yes]() -> Step {
                         const std::vector<int> ids = yes ? std::vector<int>{kIdAccept, kIdOk, kIdCancel}
                                                          : std::vector<int>{kIdDecline, kIdCancel};
                         for (const int id : ids)
                             for (const ui::Widget* g = app_.wm->tailWindow->headWidget; g; g = g->next)
                                 if (g->id == id && (g->status & ui::kStDrawn) && !(g->status & ui::kStDisabled))
                                     return ClickWidget(id), Step::kNext;
                         throw StepFailure{"the front window has no such button (look.window lists its widgets)"};
                     }});
    });

    RegisterOrder("play.key", [this](const Json& p) {
        const int code = host_.scanCode(*p.Find("key"));
        if (code <= 0 || code > kLastScan) throw ApiError{kInvalidParams, "unknown key"};
        return Begin("key", {[this, code] { return Key(code), Step::kNext; }}, kLongMs);
    });

    RegisterOrder("play.exchange", [this](const Json&) {
        RequireReady(Ready::kWindow);
        const auto* front = dynamic_cast<const ui::screens::TownScreenWindow*>(app_.wm->tailWindow);
        if (!front) throw ApiError{kNotAvailable, "no town is open"};
        if (!h3::mod::Current().ours.exchangeHeroes)
            throw ApiError{kNotAvailable, "the option \"Heroes' exchange in towns\" (exchangeHeroes of the mod ours) is off"};
        const h3::game::TownState& t = app_.world.Town();
        if (t.garrisonHero == -1 || t.visitingHero == -1)
            throw ApiError{kNotAvailable, t.garrisonHero == -1 ? "no hero in the garrison" : "no hero at the gates"};
        return Begin("exchange", {[this] { return Key(kScanExchange), Step::kNext; },
                                  [this]() -> Step {
                                      if (dynamic_cast<const ui::screens::SwapWindow*>(app_.wm->tailWindow)) return Step::kDone;
                                      throw StepFailure{"the heroes' meeting did not open"};
                                  }});
    });

    RegisterOrder("play.end_turn", [this](const Json&) {
        RequireReady(Ready::kMap);
        return Begin("end_turn", {[this] { return Key(kScanEndTurn), Step::kNext; }}, kLongMs);
    });

    RegisterOrder("play.battle", [this](const Json& p) {
        const std::string order = p.Find("order")->AsString();
        const int hex = ParamInt(p, "hex", -1);
        if (!app_.battle || !app_.battleAccess) throw ApiError{kNotAvailable, "no battle on the screen"};
        RequireReady(Ready::kBattle);
        const combat::Battle& b = *app_.battle;
        const BattleAccess& a = *app_.battleAccess;
        const auto button = [&](int id, uint64_t ms = kOrderMs) {
            return Begin(order, {[this, id] { return ClickWidget(id), Step::kNext; }}, ms);
        };
        // Wait and Defend by their keys, as players do: a recording then shows no pointer going to the button.
        const auto key = [&](int id) {
            return Begin(order, {[this, id] { return KeyWidget(id), Step::kNext; }}, kOrderMs);
        };
        if (order == "wait") {
            if (b.At({int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}).info.flags & combat::kWaiting)
                throw ApiError{kInvalidParams, "the stack has already waited this round"};
            return key(b.tacticsPhase ? combat::kButtonPlacementWait : combat::kButtonWait);
        }
        if (order == "defend") return key(combat::kButtonDefend);
        if (order == "end_tactics") return button(combat::kButtonEndPlacement);
        if (order == "retreat") return button(combat::kButtonRetreat);
        if (order == "surrender") return button(combat::kButtonSurrender);
        if (order == "auto") {
            // On until the given number of rounds is over (or the battle): the same button, or its key, ends it.
            const int rounds = ParamInt(p, "rounds", 0);
            autoUntilRound_ = rounds > 0 ? b.turnNumber + rounds : 0;
            return button(combat::kButtonAutoCombat, kLongMs);
        }
        if (order == "cast") {
            const int spell = ParamInt(p, "spell", -1);
            const h3::game::HeroState* h = b.currentActiveSide >= 0 && b.currentActiveSide < 2
                                               ? b.field.heroes[size_t(b.currentActiveSide)]
                                               : nullptr;
            if (!h || spell < 0 || spell >= h3::game::kHeroSpellCount || !h->availableSpells[spell])
                throw ApiError{kInvalidParams, "the hero has no such spell"};
            const int manaBefore = h->spellPoints;
            std::vector<StepFn> steps;
            steps.push_back([this] { return ClickWidget(combat::kButtonCastSpell), Step::kNext; });
            steps.push_back([this, spell, turns = 0, tab = false, back = true]() mutable -> Step {
                const auto* book = dynamic_cast<const SpellbookWindow*>(app_.wm->tailWindow);
                if (!book) throw StepFailure{"the spell book did not open"};
                for (int k = 0; k < book->perPage; ++k)
                    if (book->spellMap[size_t(k)] == spell) return ClickWidget(book->spell0 + k), Step::kNext;
                if (turns++ > kBookTurns) throw StepFailure{"the spell is on no page of the book"};
                if (!tab) return tab = true, ClickWidget(SpellbookWindow::kAllSchool), Step::kWait;
                back = back && book->page > 0;  // from the first page on
                if (back) return ClickWidget(SpellbookWindow::kPreviousPage), Step::kWait;
                return ClickWidget(SpellbookWindow::kNextPage), Step::kWait;
            });
            std::vector<int> targets;
            if (hex >= 0) targets.push_back(hex);
            if (p.Has("hex2")) targets.push_back(ParamInt(p, "hex2", -1));
            for (const int target : targets)
                steps.push_back([this, target]() -> Step {
                    if (ReadyNow() != Ready::kBattleTarget) return Step::kDone;
                    return ClickHex(target), Step::kNext;
                });
            // A target the spell does not take leaves the pointer waiting: the cast is given up, as with Esc.
            steps.push_back([this]() -> Step {
                if (ReadyNow() == Ready::kBattleTarget) {
                    Key(kScanEscape);
                    throw StepFailure{"the spell does not take this target (the cast was cancelled)"};
                }
                if (dynamic_cast<const SpellbookWindow*>(app_.wm->tailWindow)) {
                    Key(kScanEscape);
                    throw StepFailure{"the book did not take the spell (it was closed)"};
                }
                return Step::kNext;
            });
            const int side = b.currentActiveSide;
            return Begin(order, std::move(steps), kOrderMs, [this, side, manaBefore](Json& r) {
                if (app_.battle && app_.battle->field.heroes[size_t(side)])
                    r["cast"] = app_.battle->field.heroes[size_t(side)]->spellPoints < manaBefore ||
                                app_.battle->spellsCast[size_t(side)] != 0;
            });
        }
        // The orders given by a click on the field: checked first with what the pointer would say there.
        if (hex < 0) throw ApiError{kInvalidParams, "the order needs 'hex'"};
        const std::optional<int32_t> command = CommandAt(b, hex, *a.path, *a.context);
        const int c = command.value_or(-1);
        const bool fits = order == "move"    ? c == combat::kCommandWalk || c == combat::kCommandFly
                          : order == "shoot" ? c == combat::kCommandShoot || c == combat::kCommandShootPenalty
                          : order == "heal"  ? c == combat::kCommandFirstAid
                          : order == "bombard" ? c == combat::kCommandBombardWall
                          : order == "creature_spell" ? c == combat::kCommandCreatureSpell
                                             : c == combat::kCommandAttack;
        if (!fits)
            throw ApiError{kInvalidParams, "a click on hex " + std::to_string(hex) + " does not give '" + order +
                                               "' (the pointer's command there is " + std::to_string(c) + ")"};
        if (order != "attack") return Begin(order, {[this, hex] { return ClickHex(hex), Step::kNext; }});
        const int from = ParamInt(p, "from", -1);
        const std::optional<PixelPoint> at = AttackPixel(b, hex, from, *a.path, *a.context);
        if (!at) throw ApiError{kInvalidParams, "the target cannot be attacked from hex " + std::to_string(from) +
                                                    " (look.battle_orders lists the hexes in 'from')"};
        return Begin(order, {[this, at] { return Click(at->first, at->second), Step::kNext; }});
    });
}

}  // namespace app::control
