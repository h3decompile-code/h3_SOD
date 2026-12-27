// The engine adapter (oracle_api.h): h3_game's App, headless, driven by the oracle / replay driver. Compiled twice:
// against the current tree (MakeCurrentEngine) and, with ORACLE_FROZEN, against the frozen original's exported tree
// with /Dh3=h3frz /Dapp=appfrz (MakeFrozenEngine), so the same text reads either engine. Keep it to the App members
// both trees have (the frozen one has no control API).
#include "app/win.h"

#include <array>
#include <cstring>
#include <cstdlib>
#include <sstream>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/platform.h"
#ifndef ORACLE_FROZEN
#include "app/data_folder.h"
#include "app/recorder.h"
#endif
#include "h3/combat/battle.h"
#ifndef ORACLE_FROZEN
#include "h3/adv/adv_step.h"
#include "h3/adv/object_visit.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/damage.h"
#include "h3/game/hero_level.h"
#endif
#include "h3/combat/battle_stack.h"
#include "h3/core/random.h"
#include "h3/game/game_unsaved.h"
#include "h3/game/prefs.h"
#include "h3/play/game_state.h"
#include "h3/save/save_game.h"
#include "h3/ui/combat/combat_manager.h"
#ifndef ORACLE_FROZEN
#include "h3/mod/builtin_options.h"
#include "h3/mod/hd_packs.h"
#include "h3/mod/mod_store.h"
#include "h3/save/sodsp_save.h"
#endif
#include "oracle/oracle_api.h"

namespace {

// The registry's value type of a dword (REG_DWORD).
constexpr uint32_t kRegDword = 4;

// save::SaveGame's bytes in memory; the ranges the format leaves undefined (stack garbage in the original) are zeroed.
class MemorySave : public h3::save::SaveFile {
public:
    explicit MemorySave(std::vector<uint8_t>& out) : out_(out) {}
    int32_t Write(const void* data, int32_t len) override {
        if (len <= 0) return len;
        last_ = out_.size();
        const uint8_t* p = static_cast<const uint8_t*>(data);
        out_.insert(out_.end(), p, p + len);
        lastLen_ = size_t(len);
        return len;
    }
    void Undefined(int32_t from, int32_t count) override {
        if (from < 0 || count <= 0) return;
        const size_t a = last_ + size_t(from);
        const size_t b = a + size_t(count);
        if (size_t(from) + size_t(count) > lastLen_ || b > out_.size()) return;
        std::memset(out_.data() + a, 0, size_t(count));
    }

private:
    std::vector<uint8_t>& out_;
    size_t last_ = 0, lastLen_ = 0;
};

template <class T>
void Put(std::vector<uint8_t>& out, const T& v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}

class EngineImpl : public oracle::Engine {
public:
    ~EngineImpl() override = default;
    const char* Name() const override {
#ifdef ORACLE_FROZEN
        return "frozen";
#else
        return "current";
#endif
    }

    bool Create(const oracle::EngineConfig& c, oracle::EngineHost& host, std::string* error) override {
        host_ = &host;
        ::app::Options o;
        o.gameDir = c.gameDir;
        o.exePath = c.exePath;
        o.userDir = c.userDir;
        o.mapsDir = c.mapsDir;
        o.mapFile = c.mapFile;
        o.logFile = c.logFile;
        o.headless = true;
        o.noSound = true;
        CreateDirectoryA(c.userDir.c_str(), nullptr);
        CreateDirectoryA((c.userDir + "\\games").c_str(), nullptr);
        CreateDirectoryA((c.userDir + "\\random_maps").c_str(), nullptr);
#ifndef ORACLE_FROZEN
        o.hidden = true;  // nobody plays
        o.headlessMods = c.mods;
        if (c.mods && !WriteModSettings(c, error)) return false;
#endif
        app_ = std::make_unique<::app::App>(o);
#ifndef ORACLE_FROZEN
        app_->startTurnOf = c.startTurnOf;
#endif
        ::app::App& a = *app_;
        a.data.gog = c.gog;
        a.platform.clock = [this] { return host_->Clock(); };
        a.startupHost.clock = a.platform.clock;
        a.startupHost.fixedDesktop = true;
        const int32_t seconds = c.timeSeconds;
        a.timeSeconds = [seconds] { return seconds; };
        a.colorCyclingEnabled = false;  // the palette cycling's timer is drawing only
        a.platform.feeder = [this] { host_->OnPump(app_->ui.idlePoll); };
#ifndef ORACLE_FROZEN
        a.onPhase = [this](const std::string& phase) {
            constexpr const char* kComputer = "computer ";
            if (phase.rfind(kComputer, 0) == 0) host_->OnComputerTurn(std::atoi(phase.c_str() + std::strlen(kComputer)));
        };
        if (c.mods) {
            draws_.host = host_;
            draws_.game = &a.state.game.rng;
            h3::Random::observer = &draws_;
            listening_ = this;
            Listen();
        }
#endif
        // The registry as a first run writes it (the game's defaults), then: not the first time (no intro, no Bink
        // speed test), the intro off.
        {
            h3::game::Prefs prefs;
            h3::Random rng;
            h3::game::ReadPrefs(prefs, a.startupHost, rng);
            const std::vector<uint8_t> zero(4, 0);
            a.startupHost.PresetValue("First Time", kRegDword, zero);
            a.startupHost.PresetValue("Show Intro", kRegDword, zero);
        }
        (void)error;
        return true;
    }

    void Run(std::string* why) override {
        if (!RunGuarded(why) && why->empty()) *why = "fault";
    }

    void Feed(const oracle::Input& e) override {
        ::app::App& a = *app_;
        int x = e.x, y = e.y;
        long at = e.lParam;
#ifndef ORACLE_FROZEN
        if (e.plain && a.wm && a.wm->tailWindow) a.wm->tailWindow->PlaceHere(x, y), at = long(MAKELPARAM(x, y));
#endif
        if (x >= 0) a.platform.SetMouse(x, y);
        a.platform.qualifiers = e.qualifiers;
#ifndef ORACLE_FROZEN
        if (e.msg == WM_KEYDOWN) a.typedCharacter = e.character;
#endif
        a.platform.Feed(e.msg, at);
    }
    bool InputQueueEmpty() const override { return !app_->input || app_->input->head == app_->input->tail; }
    void Quit() override {
#ifndef ORACLE_FROZEN
        if (after_) host_->OnTrace(std::move(*after_)), after_.reset();
#endif
        app_->platform.quit = true;
    }

    oracle::Probe GetProbe() const override {
        const ::app::App& a = *app_;
        oracle::Probe p;
        p.gameReady = a.gameReady;
        p.adventure = a.advManagerStatus && *a.advManagerStatus == h3::game::kManagerStatusActive;
        p.town = a.townManagerStatus && *a.townManagerStatus == h3::game::kManagerStatusActive;
        p.battle = a.battle != nullptr;
#ifndef ORACLE_FROZEN
        if (a.opt.headlessMods && p.battle && a.battle->field.hidden) p.battle = false, p.hiddenBattle = true;  // HD's results window is over the map
#endif
        if (a.wm)
            for (const h3::ui::Window* w = a.wm->headWindow; w; w = w->nextWindow) ++p.windows;
        if (a.gameReady) {
            const auto& d = a.state.game.date;
            p.weekType = app_->state.game.weekType, p.weekCreature = app_->state.game.weekCreature;
            p.monthType = app_->state.game.monthType, p.monthCreature = app_->state.game.monthCreature;
            p.dayIndex = (int32_t(d.month) - 1) * 28 + (int32_t(d.week) - 1) * 7 + int32_t(d.day);
            p.player = a.state.currentPlayer;
            const auto& players = a.state.game.players;
            p.human = p.player >= 0 && size_t(p.player) < players.size() && players[size_t(p.player)].human;
        }
        if (p.battle) {
            p.battleRound = a.battle->turnNumber;
            p.autoCombat = a.battle->autoCombat != 0;
            p.side = a.battle->currentMonSide, p.stack = a.battle->currentMonIndex;
            const size_t active = size_t(a.battle->currentActiveSide);
#ifndef ORACLE_FROZEN
            p.toTarget = h3::ui::CombatManager::TargetDialogRuns();
#endif
            p.toMove = !a.battle->nextAction && active < 2 && a.battle->notAi[active];
        }
        p.battlesFought = a.battlesFought;
        return p;
    }

    int SaveBytes(std::vector<uint8_t>& out) const override {
        out.clear();
        const ::app::App& a = *app_;
        MemorySave f(out);
#ifndef ORACLE_FROZEN
        // With the mods the state itself: SoD_SP's part of game::save edits the saved game and draws its rand.
        h3::save::SaveGameState saved;
        int r = int(h3::save::kNotReproduced);
        if (!a.opt.headlessMods) {
            r = h3::play::SaveFromState(a.state, f);
        } else if (h3::play::ToSaveState(a.state, saved)) {
            h3::save::DropNoState(saved);  // as app/recorder.cpp's GameStateBytes
            r = h3::save::SaveGameData(saved, f);
        }
#else
        const int r = h3::play::SaveFromState(a.state, f);
#endif
        // What the save does not hold of the session: the current player, the end of the game.
        Put(out, a.state.currentPlayer);
        Put(out, a.state.gameOver);
        Put(out, a.state.defeatedAllPlayers);
        Put(out, a.state.normalVictory);
        Put(out, r);
        return r;
    }

    void BattleBytes(std::vector<uint8_t>& out) const override {
        out.clear();
        const h3::combat::Battle* b = app_->battle;
        if (!b) return;
        Put(out, b->turnNumber);
        Put(out, b->currentMonSide);
        Put(out, b->currentMonIndex);
        Put(out, b->currentActiveSide);
        Put(out, b->stackCount);
        Put(out, b->spellsCast);
        for (size_t side = 0; side < 2; ++side) {
            const int32_t n = b->stackCount[side];
            for (int32_t i = 0; i < n && size_t(i) < b->stacks[side].size(); ++i) {
                const std::array<uint8_t, kStackBytes> raw = StackRecord(b->stacks[side][size_t(i)]);
                out.insert(out.end(), raw.begin(), raw.end());
#ifndef ORACLE_FROZEN
                if (app_->opt.headlessMods) continue;  // compared with the original's memory: the stacks' records only
#endif
                for (int32_t s : b->stacks[side][size_t(i)].spellQueue) Put(out, s);
            }
        }
#ifndef ORACLE_FROZEN
        if (app_->opt.headlessMods) return;
#endif
        for (const auto& o : b->obstacles) {
            Put(out, o.present);
            Put(out, o.anchor);
            Put(out, o.ownerSide);
            Put(out, o.triggered);
            Put(out, o.damage);
            Put(out, o.duration);
            Put(out, o.shape);
        }
    }

    void Perturb() override {
        auto& players = app_->state.game.players;
        if (!players.empty()) players[0].resources[6] += 1;
    }

#ifndef ORACLE_FROZEN
    void Seed(uint32_t seed) override { app_->state.game.rng.Seed(seed); }
    void ScrollTo(int32_t x, int32_t y, int32_t z) override {
        if (app_->viewer.scrolled) app_->viewer.scrolled(x, y, z);
    }
    void SplitShown(uint32_t seed) override {
        shown_.Seed(seed);
        h3::Random::shown = &shown_;
    }
    uint32_t RandState() const override { return app_->state.game.rng.State(); }
    int32_t* GameConfig() override { return reinterpret_cast<int32_t*>(&app_->data.early.startup.prefs.config); }
    void SaveScreen(const std::string& path) const override { app_->platform.SaveBmp(path, true); }
    void ReleaseKeys() override { app_->platform.qualifiers = 0; }
    std::vector<uint32_t> HeroTempers() const override { return ::app::HeroTempers(*app_); }
    std::vector<float> HeroClassTempers() const override {
        std::vector<float> all;
        const auto& classes = *app_->data.heroTables.classes;
        for (const auto& h : app_->state.game.heroes) all.push_back(size_t(h.heroClass) < classes.size() ? classes[size_t(h.heroClass)].aggression : 0);
        return all;
    }
    void SetHeroTempers(const std::vector<uint32_t>& bits) override {
        for (size_t i = 0; i < bits.size(); ++i) ::app::SetHeroTemper(*app_, i, bits[i]);
    }
    std::string SetHeroWorths(const std::string& worths) override {
        std::string own;
        for (const auto& [hero, worth] : ::app::HeroWorths(*app_)) own += std::to_string(hero) + "=" + worth + " ";
        ::app::ClearHeroWorths(*app_);
        std::istringstream in(worths);
        for (std::string w; in >> w;)
            if (const size_t eq = w.find('='); eq != std::string::npos) ::app::SetHeroWorth(*app_, size_t(std::atoi(w.c_str())), w.substr(eq + 1));
        return own;
    }
#endif

private:
    static constexpr size_t kStackBytes = 0x548;
    // A stack's record without what is this process's own: opaque handles (+0x164: the DEFs and sounds), the animation's time
    // (+0xfc) and the AI's target pointer (+0x538).
    static std::array<uint8_t, kStackBytes> StackRecord(const h3::combat::BattleStack& s) {
        std::array<uint8_t, kStackBytes> raw{};
        h3::combat::StackToBytes(s, raw.data());
        std::memset(raw.data() + 0x164, 0, 0x190 - 0x164);
        std::memset(raw.data() + 0xfc, 0, 4);
        std::memset(raw.data() + 0x538, 0, 4);
        return raw;
    }

#ifndef ORACLE_FROZEN
    // The trace (oracle/trace.h): the game's own observers, told on.
    static inline EngineImpl* listening_ = nullptr;
    // What an action left waits here: when it ended the battle, only the battle's end is told (the original's doVictory runs inside).
    static inline std::optional<oracle::TraceEvent> after_;
    static void Tell(oracle::TraceEvent&& e) {
        if (after_) listening_->host_->OnTrace(std::move(*after_)), after_.reset();
        listening_->host_->OnTrace(std::move(e));
    }
    static bool Wanted() { return listening_ && listening_->host_->TraceWanted(); }
    // The comparison's own test: H3_REPLAY_WRONG=<kind>:<N> makes one value of ours wrong at the Nth event of its sort
    // (repeat_game.py wrong), and the game goes on with it.
    static bool WrongNow(const char* sort, std::string& kind) {
        static const char* const given = std::getenv("H3_REPLAY_WRONG");
        if (!given) return false;
        static std::map<std::string, int> seen;
        const std::string all = given;
        const size_t colon = all.find(':');
        kind = all.substr(0, colon);
        return ++seen[sort] == std::atoi(all.c_str() + colon + 1);
    }
    void MakeWrong(h3::combat::Battle& b, const std::string& kind) {
        const size_t side = size_t(b.currentMonSide & 1);
        auto& s = b.stacks[side][size_t(b.currentMonIndex)];
        auto* hero = const_cast<h3::game::HeroState*>(b.field.heroes[side]);
        if (kind == "health") s.healthLost ^= 1;
        else if (kind == "count") ++s.count;
        else if (kind == "cell") ++s.position;
        else if (kind == "shots") ++s.info.shots;
        else if (kind == "retaliations") ++s.retaliations;
        else if (kind == "spell") ++s.spellDuration[h3::combat::kSpellBless];
        else if (kind == "morale") ++s.morale;
        else if (kind == "luck") ++s.luck;
        else if (kind == "mirror") ++s.magicMirror;
        else if (kind == "wall") ++b.wallLevel[0];
        else if (kind == "round") ++b.turnNumber;
        else if (kind == "mana" && hero) ++hero->spellPoints;
        else if (kind == "experience" && hero) ++hero->experience;
        else if (kind == "obstacle") b.obstacles.push_back({});
        else if (kind == "generator") app_->state.game.rng.Seed(RandState() * 214013u + 2531011u);
    }
    static std::string PointText(uint32_t p) { return std::to_string(p & 0x3ff) + "," + std::to_string(p >> 16 & 0x3ff) + "," + std::to_string(p >> 26 & 15); }
    static void Listen() {
        h3::combat::g_actionObserver = [](const h3::combat::Battle& b, bool done) {
            if (!Wanted()) return;
            std::string kind;
            if (WrongNow(done ? "after" : "before", kind)) {
                if (!done && kind == "choice") const_cast<h3::combat::Battle&>(b).nextAction = b.nextAction == 3 ? 8 : 3;  // defends, or waits
                if (done) listening_->MakeWrong(const_cast<h3::combat::Battle&>(b), kind);
            }
            oracle::TraceEvent e = listening_->BattleEvent(b, done);
            if (done) after_ = std::move(e);
            else Tell(std::move(e));
        };
        h3::combat::g_victoryObserver = [](const h3::combat::Battle& b) {
            after_.reset();
            if (!Wanted()) return;
            oracle::TraceEvent e = listening_->BattleEvent(b, true);
            e.label = "end of the battle";
            Tell(std::move(e));
        };
        h3::combat::g_damageObserver = [](const h3::combat::BattleStack& s, int32_t amount) {
            std::string kind;
            if (Wanted() && WrongNow("damage", kind) && kind == "damage") ++amount;
            if (Wanted())
                Tell({"damage " + std::to_string(s.side) + ":" + std::to_string(s.sideIndex) + " amount " + std::to_string(amount) + " count " +
                      std::to_string(s.count) + " lost " + std::to_string(s.healthLost)});
        };
        h3::game::g_levelObserver = [](const h3::game::HeroState& h, int32_t primary, int32_t first, int32_t second, bool window) {
            after_.reset();  // a level comes only when the battle is over: a computer winner's before its end is told
            if (Wanted())
                Tell({"level hero " + std::to_string(h.id) + " level " + std::to_string(h.level) + (window ? " primary " + std::to_string(primary) : "") +
                      " offers " + std::to_string(first) + " " + std::to_string(second)});
        };
        h3::adv::g_animateMoveObserver = [](int32_t hero, int32_t, int32_t) {
            if (!Wanted() || hero < 0 || size_t(hero) >= listening_->app_->state.game.heroes.size()) return;
            std::string kind;
            auto& h = listening_->app_->state.game.heroes[size_t(hero)];
            if (WrongNow("step", kind) && kind == "movement") h.movement -= 1;
            Tell({"step hero " + std::to_string(hero) + " from " + std::to_string(h.x) + "," + std::to_string(h.y) + "," + std::to_string(h.z) +
                  " movement " + std::to_string(h.movement) + " generator " + std::to_string(listening_->RandState())});
        };
        h3::adv::g_visitObserver = [](const h3::adv::VisitSeen& v) {
            if (!Wanted()) return;
            std::string kind;
            if (WrongNow("visit", kind)) {
                auto& game = listening_->app_->state.game;
                if (kind == "gold") listening_->Perturb();
                else if (kind == "tavern") game.players[0].tavernHeroes[0] ^= 1;
                else if (kind == "week") ++game.weekType;
                else if (kind == "month") ++game.monthType;
            }
            oracle::TraceEvent e{"visit hero " + std::to_string(v.hero) + " object " + std::to_string(v.type) + " " + std::to_string(v.subtype) + " at " +
                                 PointText(v.point) + " generator " + std::to_string(listening_->RandState())};
            e.wholeState = true;
            Tell(std::move(e));
        };
    }
    static std::string Artifacts(const h3::game::HeroState& h) {
        std::string worn, pack;
        for (const auto& a : h.bodyArtifacts) worn += std::to_string(a.id) + " ";
        for (const auto& a : h.backpack) pack += std::to_string(a.id) + " ";
        return oracle::Line("artifacts", worn) + oracle::Line("backpack", pack);
    }
    oracle::TraceEvent BattleEvent(const h3::combat::Battle& b, bool done) const {
        using oracle::Line;
        using oracle::TraceList;
        oracle::TraceEvent e;
        e.label = done ? "after"
                       : "action round " + std::to_string(b.turnNumber) + " stack " + std::to_string(b.currentMonSide) + ":" + std::to_string(b.currentMonIndex) +
                             oracle::ActionText(b.nextAction, b.nextActionExtra, b.nextActionGridIndex, b.nextActionGridIndex2);
        e.parts.push_back(oracle::IntsPart("battle", {{"generator", RandState()}, {"round", b.turnNumber}, {"acting side", b.currentMonSide},
            {"acting stack", b.currentMonIndex}, {"player's side", b.currentActiveSide}, {"spells cast 0", b.spellsCast[0]}, {"spells cast 1", b.spellsCast[1]},
            {"artifacts cast 0", b.artifactCast[0]}, {"artifacts cast 1", b.artifactCast[1]}, {"enchanter 0", b.turnSinceLastEnchanter[0]},
            {"enchanter 1", b.turnSinceLastEnchanter[1]}, {"summoned 0", b.summonedElemental[0]}, {"summoned 1", b.summonedElemental[1]},
            {"retreated 0", b.f132b0[0]}, {"retreated 1", b.f132b0[1]}, {"surrendered 0", b.f132b2[0]}, {"surrendered 1", b.f132b2[1]},
            {"any action taken", b.anyActionTaken}, {"castle attack done", b.castleAttackDone}, {"tactics", b.tacticsPhase}, {"waiting phase", b.waitPhase},
            {"raised count", b.raisedCount}, {"raised type", b.raisedType}, {"over", b.battleOver}, {"winner", b.winner}, {"auto combat", b.autoCombat},
            {"spell power 0", b.spellPower[0]}, {"spell power 1", b.spellPower[1]}, {"eagle eye 0", int64_t(b.eagleEye[0].size())},
            {"eagle eye 1", int64_t(b.eagleEye[1].size())}}));
        std::string walls = Line("wall levels", TraceList(b.wallLevel.data(), b.wallLevel.size())) + Line("drawbridge", std::to_string(b.field.siegeKind));
        for (size_t i = 0; i < 3; ++i) walls += Line("tower " + std::to_string(i), std::to_string(b.towers[i].armySlot));
        e.parts.push_back({"walls", walls});
        std::string obstacles;
        for (size_t i = 0; i < b.obstacles.size(); ++i) {
            const auto& o = b.obstacles[i];
            obstacles += Line("obstacle " + std::to_string(i), std::to_string(o.present) + " cell " + std::to_string(o.anchor) + " owner " + std::to_string(o.ownerSide) +
                              " seen " + std::to_string(o.triggered) + " damage " + std::to_string(o.damage) + " rounds " + std::to_string(o.duration));
        }
        e.parts.push_back({"obstacles", obstacles});
        std::string grid;
        for (size_t i = 0; i < size_t(h3::combat::kHexCount); ++i) {
            const auto& f = b.field;
            const auto& d = b.dead[i];
            if (f.cellSide[i] >= 0) grid += Line("cell " + std::to_string(i), std::to_string(f.cellSide[i]) + ":" + std::to_string(f.cellIndex[i]) + " half " + std::to_string(f.cellSecondHex[i]));
            if (f.obstacleBits[i]) grid += Line("blocked " + std::to_string(i), std::to_string(f.obstacleBits[i]));
            const size_t n = size_t(d.count < 0 ? 0 : d.count > h3::combat::kDeadPerHex ? h3::combat::kDeadPerHex : d.count);
            if (n) grid += Line("dead " + std::to_string(i), TraceList(d.side, n) + " / " + TraceList(d.index, n) + " / " + TraceList(d.second, n));
        }
        e.parts.push_back({"grid", grid});
        for (size_t side = 0; side < 2; ++side) {
            const std::string s = std::to_string(side);
            if (const h3::game::HeroState* h = b.field.heroes[side])
                e.parts.push_back({"hero " + s, oracle::IntsPart("", {{"id", h->id}, {"spell points", h->spellPoints}, {"experience", h->experience}, {"level", h->level}}).bytes +
                                                    Line("primary", TraceList(h->primarySkill, 4)) + Artifacts(*h) +
                                                    Line("spells", TraceList(h->learnedSpells, h3::game::kHeroSpellCount))});
            e.parts.push_back({"army " + s, Line("types", TraceList(b.armyGroupTypes[side].data(), 7)) + Line("counts", TraceList(b.armyGroupCounts[side].data(), 7))});
            for (int32_t i = 0; i < b.stackCount[side] && size_t(i) < b.stacks[side].size(); ++i) {
                const std::string name = s + ":" + std::to_string(i);
                const auto raw = StackRecord(b.stacks[side][size_t(i)]);
                e.parts.push_back({"stack " + name, std::string(reinterpret_cast<const char*>(raw.data()), raw.size())});
                const auto& l = b.links[side][size_t(i)];
                const auto refs = [](const std::vector<h3::combat::StackRef>& v) {
                    std::string t;
                    for (const auto& r : v) t += std::to_string(r.side) + ":" + std::to_string(r.index) + " ";
                    return t;
                };
                const auto& q = b.stacks[side][size_t(i)].spellQueue;
                e.parts.push_back({"links " + name, Line("active spells", TraceList(q.data(), q.size())) + Line("binds", refs(l.binds)) + Line("bound by", refs(l.boundBy)) +
                                                        Line("aura of", refs(l.auraTargets)) + Line("aura from", refs(l.auraSources))});
            }
        }
        return e;
    }
    h3::Random shown_;
    // h3_mod.ini of the writable folder: both groups with their shipped presets, HD's pack MegaPack_Rus when the stand's HD has it on.
    static bool WriteModSettings(const oracle::EngineConfig& c, std::string* error) {
        using namespace h3::mod;
        ModStore store;
        std::vector<ModPackage> packages = BuiltinPackages();
        for (ModPackage& p : HdPackPackages(::app::Utf8Path(c.gameDir + "\\_HD3_Data\\Packs"))) packages.push_back(std::move(p));
        store.SetPackages(std::move(packages), nullptr);
        for (const char* group : {kHdGroupId, kSodSpGroupId}) store.SetEnabled(store.Find(group), true);
        std::ifstream settings(c.gameDir + "\\_HD3_Data\\Settings\\sod.ini", std::ios::binary);
        const std::string hd((std::istreambuf_iterator<char>(settings)), {});
        bool pack = !hd.empty() && hd.find("\"MegaPack_Rus") == std::string::npos;  // off there: none is asked for
        if (!pack) for (int m = 0; m < store.Count(); ++m)
            if (store.Mod(m).pkg.folder.find("MegaPack_Rus") != std::string::npos) store.SetEnabled(m, true), pack = true;
        bool quick = false;
        OptValue value;
        value.i = c.quickCombat;
        for (int m = 0; m < store.Count(); ++m)
            for (size_t o = 0; o < store.Mod(m).pkg.decl.options.size(); ++o)
                if (store.Mod(m).pkg.decl.options[o].key == "quickCombat") quick |= store.Set(m, int(o), value, ChangeReason::kUser);
        // Options other than the shipped ones, "key=0,key=1" (turn_pass.py --sodsp gives the original the same).
        if (const char* wanted = std::getenv("H3_STAND_SODSP")) {
            std::istringstream list(wanted);
            for (std::string one; std::getline(list, one, ',');) {
                const size_t eq = one.find('=');
                const int m = store.Find(kSodSpGroupId);
                bool set = false;
                for (size_t o = 0; eq != std::string::npos && o < store.Mod(m).pkg.decl.options.size(); ++o) {
                    if (store.Mod(m).pkg.decl.options[o].key != one.substr(0, eq)) continue;
                    value.i = std::atoi(one.c_str() + eq + 1);
                    store.Set(m, int(o), value, ChangeReason::kUser);
                    set = true;
                }
                if (!set) {
                    *error = "no option of SoD_SP: " + one;
                    return false;
                }
            }
        }
        const std::string folder = c.userDir + "\\H3SOD_Data";
        CreateDirectoryA(folder.c_str(), nullptr);
        if (!pack) *error = "no MegaPack_Rus in " + c.gameDir;
        else if (!quick) *error = "no option quickCombat";
        else if (!store.SaveIniFile(::app::Utf8Path(folder + "\\h3_mod.ini"))) *error = "cannot write h3_mod.ini";
        else return true;
        return false;
    }

    struct Draws : h3::RandomObserver {
        oracle::EngineHost* host = nullptr;
        const h3::Random* game = nullptr;
        void Note(const h3::Random& rng, oracle::Draw d, const void* caller) {
            d.state = rng.State();
            d.other = &rng != game;
            char b[32];
            std::snprintf(b, sizeof b, "%p", caller);
            d.site = b;
            host->OnDraw(d);
        }
        void Drawn(const h3::Random& rng, bool ranged, int lo, int hi, int result, const void* caller) override {
            oracle::Draw d;
            d.ranged = ranged, d.lo = lo, d.hi = hi, d.value = uint32_t(result);
            Note(rng, d, caller);
        }
        void Seeded(const h3::Random& rng, uint32_t seed, const void* caller) override {
            oracle::Draw d;
            d.seed = true, d.value = seed;
            Note(rng, d, caller);
        }
    } draws_;
#endif

    bool RunCpp(std::string* why) {
        try {
            const int r = app_->Run();
            *why = "Run returned " + std::to_string(r);
        } catch (const ::app::QuitRequested&) {
            *why = "quit";
        } catch (const std::exception& e) {
            *why = std::string("exception: ") + e.what();
        }
        return true;
    }
    static int Filter(EXCEPTION_POINTERS* e, std::string* why) {
        char b[96];
        std::snprintf(b, sizeof b, "fault %08lx at %p", e->ExceptionRecord->ExceptionCode,
                      e->ExceptionRecord->ExceptionAddress);
        *why = b;
        return EXCEPTION_EXECUTE_HANDLER;
    }
    bool RunGuarded(std::string* why) {
        __try {
            return RunCpp(why);
        } __except (Filter(GetExceptionInformation(), why)) {
            return false;
        }
    }

    oracle::EngineHost* host_ = nullptr;
    std::unique_ptr<::app::App> app_;
};

}  // namespace

namespace oracle {
#ifdef ORACLE_FROZEN
std::unique_ptr<Engine> MakeFrozenEngine() { return std::make_unique<EngineImpl>(); }
#else
std::unique_ptr<Engine> MakeCurrentEngine() { return std::make_unique<EngineImpl>(); }
#endif
}  // namespace oracle
