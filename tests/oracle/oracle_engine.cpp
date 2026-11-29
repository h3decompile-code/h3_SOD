// The engine adapter (oracle_api.h): h3_game's App, headless, driven by the oracle / replay driver. Compiled twice:
// against the current tree (MakeCurrentEngine) and, with ORACLE_FROZEN, against the frozen original's exported tree
// with /Dh3=h3frz /Dapp=appfrz (MakeFrozenEngine), so the same text reads either engine. Keep it to the App members
// both trees have (the frozen one has no control API).
#include "app/win.h"

#include <array>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/platform.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"
#include "h3/core/random.h"
#include "h3/game/game_unsaved.h"
#include "h3/game/prefs.h"
#include "h3/play/game_state.h"
#include "h3/save/save_game.h"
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
        app_ = std::make_unique<::app::App>(o);
        ::app::App& a = *app_;
        a.data.gog = c.gog;
        a.platform.clock = [this] { return host_->Clock(); };
        a.startupHost.clock = a.platform.clock;
        a.startupHost.fixedDesktop = true;
        const int32_t seconds = c.timeSeconds;
        a.timeSeconds = [seconds] { return seconds; };
        a.colorCyclingEnabled = false;  // the palette cycling's timer is drawing only
        a.platform.feeder = [this] { host_->OnPump(app_->ui.idlePoll); };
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
        if (e.x >= 0) a.platform.SetMouse(e.x, e.y);
        a.platform.qualifiers = e.qualifiers;
        a.platform.Feed(e.msg, e.lParam);
    }
    bool InputQueueEmpty() const override { return !app_->input || app_->input->head == app_->input->tail; }
    void Quit() override { app_->platform.quit = true; }

    oracle::Probe GetProbe() const override {
        const ::app::App& a = *app_;
        oracle::Probe p;
        p.gameReady = a.gameReady;
        p.adventure = a.advManagerStatus && *a.advManagerStatus == h3::game::kManagerStatusActive;
        p.town = a.townManagerStatus && *a.townManagerStatus == h3::game::kManagerStatusActive;
        p.battle = a.battle != nullptr;
        if (a.wm)
            for (const h3::ui::Window* w = a.wm->headWindow; w; w = w->nextWindow) ++p.windows;
        if (a.gameReady) {
            const auto& d = a.state.game.date;
            p.dayIndex = (int32_t(d.month) - 1) * 28 + (int32_t(d.week) - 1) * 7 + int32_t(d.day);
            p.player = a.state.currentPlayer;
        }
        if (a.battle) {
            p.battleRound = a.battle->turnNumber;
            p.autoCombat = a.battle->autoCombat != 0;
        }
        p.battlesFought = a.battlesFought;
        return p;
    }

    int SaveBytes(std::vector<uint8_t>& out) const override {
        out.clear();
        const ::app::App& a = *app_;
        MemorySave f(out);
        const int r = h3::play::SaveFromState(a.state, f);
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
                std::array<uint8_t, kStackBytes> raw{};
                h3::combat::StackToBytes(b->stacks[side][size_t(i)], raw.data());
                // Opaque handles (+0x164: the DEFs and sounds), the animation's time (+0xfc) and the AI's target
                // pointer (+0x538) are this process's values, not state.
                std::memset(raw.data() + 0x164, 0, 0x190 - 0x164);
                std::memset(raw.data() + 0xfc, 0, 4);
                std::memset(raw.data() + 0x538, 0, 4);
                out.insert(out.end(), raw.begin(), raw.end());
                for (int32_t s : b->stacks[side][size_t(i)].spellQueue) Put(out, s);
            }
        }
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

private:
    static constexpr size_t kStackBytes = 0x548;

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
