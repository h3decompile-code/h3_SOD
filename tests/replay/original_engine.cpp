// See original_engine.h.
#include "replay/original_engine.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "difftest/save_stand.h"
#include "h3/combat/battle.h"
#include "h3/combat/battle_stack.h"
#include "h3/save/save_game.h"
#include "replay/original_host.h"
#include "replay/reserved_child.h"

namespace replay {
namespace {

// ENG HD addresses of the exe (re/match/gog_eng_map.csv, gog_eng_data_map.csv).
constexpr uint32_t kGame = 0x699538, kWindowManager = 0x6992d0, kAdvManager = 0x6992b8, kTownManager = 0x69954c,
                   kCombatManager = 0x699420, kInputManager = 0x699530, kCurrentPlayer = 0x69ccf4, kConfig = 0x6987a8;
constexpr uint32_t kDoAi = 0x526360;  // philAI::doAI(int player)
// The trace's places (oracle/trace.h).
constexpr uint32_t kProcessNextAction = 0x4786b0, kActionDone = 0x473f73;  // its entry; combatManager::main behind its one call (jumped to without an action too)
constexpr uint32_t kFreeArmies = 0x4635c0, kDoVictory = 0x476da0, kDoVictoryEnd = 0x47732c;  // doVictory calls freeArmies when the battle is settled, before its window
constexpr uint32_t kDamage = 0x443db0;                                     // army::damage(int)
constexpr uint32_t kLevelWindow = 0x4f8f10, kChooseSkill = 0x52c0b0;       // TLevelUpWindow(hero, primary, icon, icon); aiChooseSecondarySkill
constexpr uint32_t kAnimateMove = 0x47fca0, kDispatchEvent = 0x4a8160;     // advManager::animateMove(hero, ...), dispatchEvent(hero, cell, point, human)
// game (homm3-decomp game.h): the date's three words.
constexpr uint32_t kDate = 0x1f63e;
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kPlayerHuman = 0xe2;
constexpr uint32_t kManagerStatus = 0x34;  // baseManager::m_status
constexpr uint32_t kInputHead = 0x838, kInputTail = 0x83c;  // inputManager's ring of messages
constexpr uint32_t kHeadWindow = 0x50, kNextWindow = 8;
// combatManager.
constexpr uint32_t kTurnNumber = 0x13d6c, kAutoCombat = 0x132c4, kCurrentSide = 0x132b8, kCurrentIndex = 0x132bc,
                   kActiveSide = 0x132c0, kNextAction = 0x3c, kNotAi = 0x54a4, kStackCount = 0x54bc, kSpellsCast = 0x54b4;
constexpr uint32_t kCombatWindow = 0x132fc;
constexpr uint32_t kHeroes = 0x21620, kHeroSize = 0x492, kHeroCount = 156, kHeroClass = 0x30, kHeroAggression = 0x47a;
constexpr uint32_t kHeroClasses = 0x67dcec, kClassSize = 0x40, kClassCount = 18, kClassAggression = 8;  // akHeroClassTraits
constexpr uint32_t kInDialog = 0x698a1c;  // g_inDialog: heroWindowManager::doDialog runs
constexpr uint32_t kHeroMana = 0x18, kHeroId = 0x1a, kHeroMovement = 0x4d, kHeroExperience = 0x51, kHeroLevel = 0x55, kHeroPrimary = 0x476, kHeroArtifacts = 0x12d, kHeroBackpack = 0x1d4,
                   kHeroSpells = 0x3ea;
constexpr uint32_t kArmyGroups = 0x54c4;
constexpr uint32_t kCellType = 0x1e, kCellSubtype = 0x22;  // NewmapCell
constexpr int32_t kCastSpell = 1, kCreatureSpell = 10;  // m_nextAction: AI_ORDER_*

template <class T>
T Get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
const uint8_t* Pointer(uint32_t global) { return *reinterpret_cast<const uint8_t* const*>(uintptr_t(global)); }
template <class T>
void Put(std::vector<uint8_t>& out, const T& v) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}

class MemorySave : public h3::save::SaveFile {
public:
    explicit MemorySave(std::vector<uint8_t>& out) : out_(out) {}
    int32_t Write(const void* data, int32_t len) override {
        if (len <= 0) return len;
        last_ = out_.size();
        const uint8_t* p = static_cast<const uint8_t*>(data);
        out_.insert(out_.end(), p, p + len);
        return len;
    }
    void Undefined(int32_t from, int32_t count) override {
        if (from >= 0 && count > 0 && last_ + size_t(from) + size_t(count) <= out_.size())
            std::memset(out_.data() + last_ + from, 0, size_t(count));
    }

private:
    std::vector<uint8_t>& out_;
    size_t last_ = 0;
};

class OriginalEngine : public oracle::Engine, public Driver {
public:
    OriginalEngine(std::string folder, uint32_t msPerPoll, bool trace) {
        config_.dir = std::move(folder);
        config_.msPerPoll = msPerPoll;
        config_.trace = trace;
    }
    const char* Name() const override { return "original"; }
    bool Create(const oracle::EngineConfig&, oracle::EngineHost& host, std::string*) override {
        host_ = &host;
        onExit = [this](const std::string& why) -> int { host_->OnEnd(why); return 0; };
        return true;
    }
    void Run(std::string* why) override {
        RunOriginal(config_, *this, *why);
    }

    // Driver
    void OnWait() override { Pump(true); }
    void OnPoll() override { Pump(false); }
    void OnDraw(const replay::Draw& d) override {
        oracle::Draw o;
        o.seed = d.seed, o.ranged = d.ranged, o.lo = d.lo, o.hi = d.hi, o.value = d.value, o.state = d.state, o.other = d.other;
        o.site = SiteName(d.site);
        host_->OnDraw(o);
    }
    void OnEnter(uint32_t address, uint32_t thisPointer, uint32_t second, const uint32_t* stack) override {
        if (address == kDoAi) return host_->OnComputerTurn(Get<int32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(kCurrentPlayer))));
        if (!host_->TraceWanted()) return;
        const auto at = [](uint32_t p) { return reinterpret_cast<const uint8_t*>(uintptr_t(p)); };
        const auto text = [](int64_t v) { return std::to_string(v); };
        switch (address) {
        case kProcessNextAction:
            // An action chosen; without one main does not come here.
            acting_ = true;
            host_->OnTrace(BattleEvent(at(thisPointer), false));
            break;
        case kActionDone:
            if (acting_) host_->OnTrace(BattleEvent(Pointer(kCombatManager), true));
            acting_ = false;
            break;
        case kFreeArmies: {
            if (stack[0] < kDoVictory || stack[0] >= kDoVictoryEnd) break;
            acting_ = false;
            oracle::TraceEvent e = BattleEvent(Pointer(kCombatManager), true);
            e.label = "end of the battle";
            host_->OnTrace(std::move(e));
            break;
        }
        case kDamage: {
            const uint8_t* army = at(thisPointer);
            host_->OnTrace({"damage " + text(Get<int32_t>(army + 0xf4)) + ":" + text(Get<int32_t>(army + 0xf8)) + " amount " + text(int32_t(stack[1])) + " count " +
                            text(Get<int32_t>(army + 0x4c)) + " lost " + text(Get<int32_t>(army + 0x58))});
            break;
        }
        case kLevelWindow: {
            const uint8_t* h = at(stack[1]);
            const auto skill = [](uint32_t icon) { return int32_t(icon) < 3 ? -1 : (int32_t(icon) - 3) / 3; };
            host_->OnTrace({"level hero " + text(Get<int32_t>(h + kHeroId)) + " level " + text(Get<int16_t>(h + kHeroLevel)) + " primary " + text(int32_t(stack[2])) +
                            " offers " + text(skill(stack[3])) + " " + text(skill(stack[4]))});
            break;
        }
        case kChooseSkill: {
            const uint8_t* h = at(thisPointer);
            host_->OnTrace({"level hero " + text(Get<int32_t>(h + kHeroId)) + " level " + text(Get<int16_t>(h + kHeroLevel)) + " offers " + text(int32_t(second)) + " " +
                            text(int32_t(stack[1]))});
            break;
        }
        case kAnimateMove: {
            const uint8_t* h = at(stack[1]);
            host_->OnTrace({"step hero " + text(Get<int32_t>(h + kHeroId)) + " from " + text(Get<int16_t>(h)) + "," + text(Get<int16_t>(h + 2)) + "," + text(Get<int16_t>(h + 4)) +
                            " movement " + text(Get<int32_t>(h + kHeroMovement)) + " generator " + text(replay::RandState())});
            break;
        }
        case kDispatchEvent: {
            const uint8_t *h = at(stack[1]), *cell = at(stack[2]);
            const uint32_t p = stack[3];
            oracle::TraceEvent e{"visit hero " + text(Get<int32_t>(h + kHeroId)) + " object " + text(Get<int16_t>(cell + kCellType)) + " " + text(Get<int16_t>(cell + kCellSubtype)) + " at " +
                                 text(p & 0x3ff) + "," + text(p >> 16 & 0x3ff) + "," + text(p >> 26 & 15) + " generator " + text(replay::RandState())};
            e.wholeState = true;
            host_->OnTrace(std::move(e));
            break;
        }
        }
    }

    // Engine
    void Feed(const oracle::Input& e) override { replay::Feed(FromInput(e)); }
    bool InputQueueEmpty() const override {
        const uint8_t* input = Pointer(kInputManager);
        return Pending() == 0 && (!input || Get<int32_t>(input + kInputHead) == Get<int32_t>(input + kInputTail));
    }
    void Quit() override { quit_ = true; }
    oracle::Probe GetProbe() const override {
        oracle::Probe p;
        const auto active = [](uint32_t manager) {
            const uint8_t* m = Pointer(manager);
            return m && Get<int32_t>(m + kManagerStatus) == 1;
        };
        if (const uint8_t* wm = Pointer(kWindowManager))
            for (const uint8_t* w = Get<const uint8_t*>(wm + kHeadWindow); w; w = Get<const uint8_t*>(w + kNextWindow)) ++p.windows;
        p.adventure = active(kAdvManager);
        p.town = active(kTownManager);
        // A visible battle: a quick one has no combat window.
        p.battle = active(kCombatManager) && Get<uint32_t>(Pointer(kCombatManager) + kCombatWindow);
        p.hiddenBattle = active(kCombatManager) && !p.battle;
        const uint8_t* g = Pointer(kGame);
        if (p.adventure || p.town || p.battle || p.hiddenBattle) begun_ = true;
        p.gameReady = g && begun_;
        if (p.gameReady) {
            const auto word = [&](uint32_t i) { return int32_t(Get<uint16_t>(g + kDate + 2 * i)); };
            const auto global = [](uint32_t at) { return Get<int32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(at))); };
            p.weekType = global(0x6977a0), p.weekCreature = global(0x69844c);
            p.monthType = global(0x698884), p.monthCreature = global(0x697798);
            p.dayIndex = (word(2) - 1) * 28 + (word(1) - 1) * 7 + word(0);
            p.player = Get<int32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(kCurrentPlayer)));
            p.human = p.player >= 0 && p.player < 8 && g[kPlayers + uint32_t(p.player) * kPlayerSize + kPlayerHuman];
        }
        if (p.battle) {
            const uint8_t* cm = Pointer(kCombatManager);
            p.battleRound = Get<int32_t>(cm + kTurnNumber);
            p.autoCombat = Get<int32_t>(cm + kAutoCombat) != 0;
            p.side = Get<int32_t>(cm + kCurrentSide), p.stack = Get<int32_t>(cm + kCurrentIndex);
            const uint32_t active = Get<uint32_t>(cm + kActiveSide);
            // initiateSpell's doDialog over no window: the order is written before it, the target after.
            const int32_t order = Get<int32_t>(cm + kNextAction);
            p.toTarget = (order == kCastSpell || order == kCreatureSpell) && Get<int32_t>(reinterpret_cast<const uint8_t*>(uintptr_t(kInDialog)));
            p.toMove = !Get<int32_t>(cm + kNextAction) && active < 2 && cm[kNotAi + active];
        }
        return p;
    }
    int SaveBytes(std::vector<uint8_t>& out) const override {
        out.clear();
        h3::save::SaveGameState s;
        savetest::ReadImageGame(Pointer(kGame), s);
        MemorySave f(out);
        return h3::save::SaveGameData(s, f);
    }
    void BattleBytes(std::vector<uint8_t>& out) const override {
        using namespace h3::combat;
        out.clear();
        const uint8_t* cm = Pointer(kCombatManager);
        if (!cm) return;
        for (uint32_t off : {kTurnNumber, kCurrentSide, kCurrentIndex, kActiveSide, kStackCount, kStackCount + 4, kSpellsCast,
                             kSpellsCast + 4})
            Put(out, Get<int32_t>(cm + off));
        for (size_t side = 0; side < 2; ++side) {
            const int32_t n = Get<int32_t>(cm + kStackCount + 4 * side);
            for (int32_t i = 0; i < n && i < kStacksPerSide; ++i) {
                const std::array<uint8_t, kBattleStackSize> raw = StackRecord(cm + kStacksOffset + (side * kStacksPerSide + size_t(i)) * kBattleStackSize);
                out.insert(out.end(), raw.begin(), raw.end());
            }
        }
    }
    void Perturb() override {}
    void ScrollTo(int32_t x, int32_t y, int32_t z) override {
        constexpr uint32_t kDemobilizeCurrHero = 0x4175e0, kCompleteDraw = 0x40f7d0, kRadarOrigin = 0xe4;
        uint8_t* m = const_cast<uint8_t*>(Pointer(kAdvManager));
        const uint32_t origin = uint32_t(x & 0x3ff) | uint32_t(y & 0x3ff) << 16 | uint32_t(z & 0xf) << 26;
        const uint32_t was = Get<uint32_t>(m + kRadarOrigin);
        constexpr uint32_t kPointBits = 0x3fff03ff;
        if ((was & kPointBits) == origin) return;
        reinterpret_cast<void(__thiscall*)(void*, int, int)>(uintptr_t(kDemobilizeCurrHero))(m, 0, 0);
        std::memcpy(m + kRadarOrigin, &origin, sizeof origin);
        reinterpret_cast<void(__thiscall*)(void*, int)>(uintptr_t(kCompleteDraw))(m, 0);
    }
    void Seed(uint32_t seed) override {
        SetSeed(seed);
        oracle::Draw d;
        d.seed = true, d.value = d.state = seed;
        d.site = "driver";
        host_->OnDraw(d);
    }
    void SplitShown(uint32_t seed) override { replay::SplitShown(seed); }
    uint32_t RandState() const override { return replay::RandState(); }
    int32_t* GameConfig() override { return begun_ || GetProbe().windows ? reinterpret_cast<int32_t*>(uintptr_t(kConfig)) : nullptr; }
    void ReleaseKeys() override { replay::ReleaseKeys(); }
    std::vector<uint32_t> HeroTempers() const override {
        std::vector<uint32_t> all(kHeroCount);
        for (uint32_t i = 0; i < kHeroCount; ++i) all[i] = Get<uint32_t>(Hero(i) + kHeroAggression);
        return all;
    }
    std::vector<float> HeroClassTempers() const override {
        std::vector<float> all;
        const uint8_t* classes = Pointer(kHeroClasses);
        for (uint32_t i = 0; i < kHeroCount; ++i) {
            const uint32_t id = Get<uint32_t>(Hero(i) + kHeroClass);
            all.push_back(id < kClassCount ? Get<float>(classes + id * kClassSize + kClassAggression) : 0);
        }
        return all;
    }
    void SetHeroTempers(const std::vector<uint32_t>& bits) override {
        for (uint32_t i = 0; i < kHeroCount && i < bits.size(); ++i) std::memcpy(const_cast<uint8_t*>(Hero(i)) + kHeroAggression, &bits[i], 4);
    }
    std::string SetHeroWorths(const std::string& worths) override {
        constexpr std::array<uint32_t, 6> kWorths = {0x109, 0x47e, 0x482, 0x486, 0x48a, 0x48e};
        std::string own;
        for (uint32_t i = 0; i < kHeroCount; ++i) {
            char b[96];
            const auto at = [&](size_t k) { return Get<uint32_t>(Hero(i) + kWorths[k]); };
            if (!(at(0) | at(1) | at(2) | at(3) | at(4) | at(5))) continue;
            std::snprintf(b, sizeof b, "%u=%x,%x,%x,%x,%x,%x ", i, at(0), at(1), at(2), at(3), at(4), at(5));
            own += b;
            for (const uint32_t offset : kWorths) std::memset(const_cast<uint8_t*>(Hero(i)) + offset, 0, 4);
        }
        std::istringstream in(worths);
        for (std::string w; in >> w;) {
            const size_t eq = w.find('=');
            const uint32_t hero = uint32_t(std::atoi(w.c_str()));
            if (eq == std::string::npos || hero >= kHeroCount) continue;
            const char* p = w.c_str() + eq + 1;
            for (const uint32_t offset : kWorths) {
                char* end = nullptr;
                const uint32_t v = uint32_t(std::strtoul(p, &end, 16));
                std::memcpy(const_cast<uint8_t*>(Hero(hero)) + offset, &v, sizeof v);
                if (*end != ',') break;
                p = end + 1;
            }
        }
        return own;
    }
    void AdvanceClock(uint32_t ms) override { replay::AdvanceClock(ms); }
    void SaveScreen(const std::string& path) const override { replay::SaveScreen(path); }

private:
    static std::array<uint8_t, h3::combat::kBattleStackSize> StackRecord(const uint8_t* at) {
        h3::combat::BattleStack stack;
        h3::combat::StackFromBytes(at, stack);  // what the model holds, as ours writes it
        std::array<uint8_t, h3::combat::kBattleStackSize> raw{};
        h3::combat::StackToBytes(stack, raw.data());
        std::memset(raw.data() + 0x164, 0, 0x190 - 0x164);
        std::memset(raw.data() + 0xfc, 0, 4);
        std::memset(raw.data() + 0x538, 0, 4);
        return raw;
    }
    // The same parts as oracle_engine.cpp's BattleEvent, from combatManager's memory.
    static oracle::TraceEvent BattleEvent(const uint8_t* cm, bool done) {
        using namespace h3::combat;
        using oracle::Line;
        using oracle::TraceList;
        const auto i32 = [cm](uint32_t off) { return Get<int32_t>(cm + off); };
        const auto ints = [cm](uint32_t off, size_t n) {
            std::vector<int32_t> v(n);
            std::memcpy(v.data(), cm + off, 4 * n);
            return v;
        };
        const auto pointer = [](const uint8_t* p) { return Get<const uint8_t*>(p); };
        oracle::TraceEvent e;
        e.label = done ? "after"
                       : "action round " + std::to_string(i32(kTurnNumber)) + " stack " + std::to_string(i32(kCurrentSide)) + ":" + std::to_string(i32(kCurrentIndex)) +
                             oracle::ActionText(i32(0x3c), i32(0x40), i32(0x44), i32(0x48));
        e.parts.push_back(oracle::IntsPart("battle", {{"generator", replay::RandState()}, {"round", i32(kTurnNumber)}, {"acting side", i32(kCurrentSide)},
            {"acting stack", i32(kCurrentIndex)}, {"player's side", i32(kActiveSide)}, {"spells cast 0", i32(kSpellsCast)}, {"spells cast 1", i32(kSpellsCast + 4)},
            {"artifacts cast 0", cm[0x54b0]}, {"artifacts cast 1", cm[0x54b1]}, {"enchanter 0", i32(0x132a0)}, {"enchanter 1", i32(0x132a4)},
            {"summoned 0", i32(0x132a8)}, {"summoned 1", i32(0x132ac)}, {"retreated 0", cm[0x132b0]}, {"retreated 1", cm[0x132b1]}, {"surrendered 0", cm[0x132b2]},
            {"surrendered 1", cm[0x132b3]}, {"any action taken", cm[0x14030]}, {"castle attack done", cm[0x132e4]}, {"tactics", cm[0x13d68]},
            {"waiting phase", cm[0x13de4]}, {"raised count", i32(0x13d4c)}, {"raised type", i32(0x13d50)}, {"over", i32(0x132f8)}, {"winner", i32(0x13d48)},
            {"auto combat", i32(kAutoCombat)}, {"spell power 0", i32(0x53d4)}, {"spell power 1", i32(0x53d8)}, {"eagle eye 0", i32(0x5468)}, {"eagle eye 1", i32(0x5478)}}));
        std::string walls = Line("wall levels", TraceList(ints(0x13f60, 18).data(), 18)) + Line("drawbridge", std::to_string(i32(0x53a4)));
        for (uint32_t i = 0; i < 3; ++i) walls += Line("tower " + std::to_string(i), std::to_string(i32(0x13d78 + i * 0x24 + 0x20)));
        e.parts.push_back({"walls", walls});
        std::string obstacles;
        const uint8_t *first = pointer(cm + 0x13d5c), *last = pointer(cm + 0x13d60);
        for (size_t i = 0; first && first + 0x18 * i < last; ++i) {
            const uint8_t* o = first + 0x18 * i;
            obstacles += Line("obstacle " + std::to_string(i), std::to_string(Get<uint32_t>(o) != 0) + " cell " + std::to_string(o[8]) + " owner " + std::to_string(int8_t(o[9])) +
                              " seen " + std::to_string(o[0xa]) + " damage " + std::to_string(Get<int32_t>(o + 0xc)) + " rounds " + std::to_string(Get<int32_t>(o + 0x10)));
        }
        e.parts.push_back({"obstacles", obstacles});
        std::string grid;
        for (uint32_t i = 0; i < uint32_t(kHexCount); ++i) {
            const uint8_t* c = cm + 0x1c4 + i * 0x70;
            if (int8_t(c[0x18]) >= 0) grid += Line("cell " + std::to_string(i), std::to_string(int8_t(c[0x18])) + ":" + std::to_string(int8_t(c[0x19])) + " half " + std::to_string(int8_t(c[0x1a])));
            if (c[0x10]) grid += Line("blocked " + std::to_string(i), std::to_string(c[0x10]));
            const int32_t count = Get<int32_t>(c + 0x1c);
            const size_t n = size_t(count < 0 ? 0 : count > kDeadPerHex ? kDeadPerHex : count);
            const auto row = [&](uint32_t off) { return TraceList(reinterpret_cast<const int8_t*>(c + off), n); };
            if (n) grid += Line("dead " + std::to_string(i), row(0x20) + " / " + row(0x2e) + " / " + row(0x3c));
        }
        e.parts.push_back({"grid", grid});
        for (uint32_t side = 0; side < 2; ++side) {
            const std::string s = std::to_string(side);
            if (const uint8_t* h = pointer(cm + 0x53cc + 4 * side)) {
                const auto artifacts = [h](uint32_t off, size_t n) {
                    std::string t;
                    for (size_t i = 0; i < n; ++i) t += std::to_string(Get<int32_t>(h + off + 8 * i)) + " ";
                    return t;
                };
                e.parts.push_back({"hero " + s, oracle::IntsPart("", {{"id", Get<int32_t>(h + kHeroId)}, {"spell points", Get<int16_t>(h + kHeroMana)},
                                                                      {"experience", Get<int32_t>(h + kHeroExperience)}, {"level", Get<int16_t>(h + kHeroLevel)}}).bytes +
                                                    Line("primary", TraceList(reinterpret_cast<const int8_t*>(h + kHeroPrimary), 4)) +
                                                    Line("artifacts", artifacts(kHeroArtifacts, h3::game::kArtifactSlotCount)) + Line("backpack", artifacts(kHeroBackpack, h3::game::kBackpackSize)) +
                                                    Line("spells", TraceList(reinterpret_cast<const int8_t*>(h + kHeroSpells), h3::game::kHeroSpellCount))});
            }
            int32_t army[14] = {};
            if (const uint8_t* group = pointer(cm + kArmyGroups + 4 * side)) std::memcpy(army, group, sizeof army);
            e.parts.push_back({"army " + s, Line("types", TraceList(army, 7)) + Line("counts", TraceList(army + 7, 7))});
            const int32_t n = i32(kStackCount + 4 * side);
            for (int32_t i = 0; i < n && i < kStacksPerSide; ++i) {
                const uint8_t* at = cm + kStacksOffset + (side * uint32_t(kStacksPerSide) + uint32_t(i)) * kBattleStackSize;
                const std::string name = s + ":" + std::to_string(i);
                const auto raw = StackRecord(at);
                e.parts.push_back({"stack " + name, std::string(reinterpret_cast<const char*>(raw.data()), raw.size())});
                const auto refs = [&](uint32_t off) {
                    std::string t;
                    const uint8_t *p = pointer(at + off + 4), *end = pointer(at + off + 8);
                    for (; p && p < end; p += 4) {
                        const size_t index = size_t(pointer(p) - (cm + kStacksOffset)) / kBattleStackSize;
                        t += std::to_string(index / size_t(kStacksPerSide)) + ":" + std::to_string(index % size_t(kStacksPerSide)) + " ";
                    }
                    return t;
                };
                // The deque of the active spells: +0x420 begin {first, last, next, map}, +0x430 end.
                std::string spells;
                const uint8_t *p = pointer(at + 0x42c), *blockEnd = pointer(at + 0x428), *map = pointer(at + 0x430), *end = pointer(at + 0x43c);
                for (int guard = 0; p != end && guard < 1000; ++guard) {
                    spells += (spells.empty() ? "" : " ") + std::to_string(Get<int32_t>(p));
                    if ((p += 4) == blockEnd) map += 4, p = pointer(map), blockEnd = p + 4096;
                }
                e.parts.push_back({"links " + name, Line("active spells", spells) + Line("binds", refs(kBindsOffset)) + Line("bound by", refs(kBoundByOffset)) +
                                                        Line("aura of", refs(kAuraTargetsOffset)) + Line("aura from", refs(kAuraSourcesOffset))});
            }
        }
        return e;
    }
    static const uint8_t* Hero(uint32_t i) { return Pointer(kGame) + kHeroes + i * kHeroSize; }
    void Pump(bool wait) {
        if (!watching_) {
            watching_ = true;
            for (const uint32_t at : {kDoAi, kProcessNextAction, kActionDone, kFreeArmies, kDamage, kLevelWindow, kChooseSkill, kAnimateMove, kDispatchEvent})
                if (!Watch(at)) host_->OnEnd("cannot watch the exe's " + std::to_string(at));
        }
        host_->OnPump(wait);
        if (quit_) host_->OnEnd("quit");
    }
    Config config_;
    oracle::EngineHost* host_ = nullptr;
    bool quit_ = false, watching_ = false, acting_ = false;
    mutable bool begun_ = false;
};

}  // namespace

std::unique_ptr<oracle::Engine> MakeOriginalEngine(const std::string& folder, uint32_t msPerPoll, bool trace) {
    return std::make_unique<OriginalEngine>(folder, msPerPoll, trace);
}

}  // namespace replay
