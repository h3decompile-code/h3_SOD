#pragma once
// The model facade (docs/architecture-plan.md 3.4; pilot: re/notes/model-facade-pilot.md): the typed view the rules
// use instead of raw records. One interface, two storages:
//  - classic: the layout-true records (game::HeroState = the exe's 0x492-byte hero, map::PlayerState, the game
//    object's arrays of 8 players) as the rest of the port holds them; out-of-range values keep reading what the
//    records hold, the formats stay byte for byte;
//  - extended (h3/model/extended.h): dynamic vectors with no fixed counts, for structural mods.
// The views are handles (like std::span): cheap to copy, and a const view does not make the storage const. Each
// accessor branches on the storage; the classic side reads the record field exactly as the code it replaces did
// (signed or unsigned byte as the original's load), so a rule moved onto the facade compiles to the same results.
//
// Collections are iterated (`for (Player p : game.Players())`) or bounded by the game's own counts
// (`game.IsPlayer(owner)`), never by a literal 8 / 156. An index past a collection is the rule's to refuse
// (compat rule refuse-past-limit: no neighbouring records in the extended storage).
#include <array>
#include <cstdint>
#include <iterator>
#include <optional>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_random.h"
#include "h3/map/player_record.h"
#include "h3/map/town_setup.h"
#include "h3/model/extended.h"
#include "h3/model/ids.h"
#include "h3/model/limits.h"

namespace h3::map {
struct NewMapGame;
}  // namespace h3::map

namespace h3::model {

// The classic storage: where the game object's fields live in the port (map::NewMapGame, or a diff test's own arrays
// laid out the same way). Pointers, not copies: the facade reads and writes the records in place.
struct ClassicStore {
    std::array<map::PlayerState, 8>* players = nullptr;     // playersInfo (game+0x20ad0 + p*0x168)
    std::array<map::PlayerTowns, 8>* playerTowns = nullptr;  // playersInfo +0x3e, +0x40
    std::vector<game::HeroState>* heroes = nullptr;          // game+0x21620
    std::vector<game::TownState>* towns = nullptr;           // game+0x21610
    std::vector<map::Mine>* mines = nullptr;                 // game+0x4e388
    std::array<uint8_t, 8>* isDead = nullptr;                // game+0x1f636
    std::array<int8_t, 8>* handicap = nullptr;               // game+0x1f6a8
    int8_t* difficulty = nullptr;                            // game+0x1f6d8
    uint16_t* dayOfWeek = nullptr;                           // game+0x1f63e
    uint8_t* teams = nullptr;                                // the map header's team bytes (mapInfo +0x0d, 8 of them)
};
ClassicStore ClassicOf(map::NewMapGame& g);

class Game;

// A contiguous run of a record's elements (std::span after the C++20 switch): the inner loops of the rules iterate it
// without a storage branch per element. Both storages keep these collections in the same element type.
template <class T>
class Span {
public:
    Span(T* p, size_t n) : p_(p), n_(n) {}
    T* begin() const { return p_; }
    T* end() const { return p_ + n_; }
    size_t size() const { return n_; }
    T& operator[](size_t i) const { return p_[i]; }

private:
    T* p_;
    size_t n_;
};

// A hero record (classic game::HeroState or ext::Hero).
class Hero {
public:
    static Hero At(const Game& g, int32_t i);  // the game's i-th
    static Hero Of(game::HeroState& h) { return Hero(&h, nullptr); }
    static Hero Of(ext::Hero& h) { return Hero(nullptr, &h); }

    int32_t Id() const { return c_ ? c_->id : e_->id; }
    int32_t Owner() const { return c_ ? int32_t(c_->owner) : e_->owner; }  // classic: the signed byte +0x22
    int32_t Level() const { return c_ ? int32_t(c_->level) : e_->level; }
    bool Has(HeroFlag f) const { return (((c_ ? c_->flags : e_->flags) >> int32_t(f)) & 1) != 0; }
    // The level of a secondary skill (a signed byte in both storages: the original indexes its windows with it).
    int8_t SkillLevel(SecondarySkill s) const { return c_ ? c_->secSkill[int32_t(s)] : e_->secondary[size_t(s)]; }
    // The body slots (classic: 19 at +0x12d), the army's types and counts (classic: 7 at +0x91, +0xad).
    Span<game::HeroArtifact> Body() const {
        return c_ ? Span<game::HeroArtifact>(c_->bodyArtifacts, std::size(c_->bodyArtifacts))
                  : Span<game::HeroArtifact>(e_->body.data(), e_->body.size());
    }
    Span<int32_t> ArmyTypes() const {
        return c_ ? Span<int32_t>(c_->armyTypes, std::size(c_->armyTypes))
                  : Span<int32_t>(e_->armyTypes.data(), e_->armyTypes.size());
    }
    Span<int32_t> ArmyCounts() const {
        return c_ ? Span<int32_t>(c_->armyCounts, std::size(c_->armyCounts))
                  : Span<int32_t>(e_->armyCounts.data(), e_->armyCounts.size());
    }

    game::HeroState* Classic() const { return c_; }  // the record (diff tests, code not yet on the facade)

private:
    Hero(game::HeroState* c, ext::Hero* e) : c_(c), e_(e) {}
    game::HeroState* c_;
    ext::Hero* e_;
};

// A town record (classic game::TownState or ext::Town).
class Town {
public:
    static Town At(const Game& g, int32_t i);  // the game's i-th
    static Town Of(const game::TownState& t) { return Town(const_cast<game::TownState*>(&t), nullptr); }
    static Town Of(ext::Town& t) { return Town(nullptr, &t); }

    int32_t Owner() const { return c_ ? int32_t(c_->owner) : e_->owner; }  // classic: the signed byte +0x01
    int32_t Type() const { return c_ ? int32_t(c_->type) : e_->type; }      // classic: the unsigned byte +0x04
    bool Built(Building b) const { return c_ ? ((c_->built >> int32_t(b)) & 1) != 0 : Bit(e_->built, b); }
    bool BuiltIncluded(Building b) const {
        return c_ ? ((c_->builtIncluded >> int32_t(b)) & 1) != 0 : Bit(e_->builtIncluded, b);
    }
    // The same by a building's bit number (0..63: the classic bitset<64>), for rules that compute it.
    bool BuiltBit(int32_t b) const { return c_ ? ((c_->built >> b) & 1) != 0 : Bit(e_->built, Building(b)); }
    bool BuiltIncludedBit(int32_t b) const {
        return c_ ? ((c_->builtIncluded >> b) & 1) != 0 : Bit(e_->builtIncluded, Building(b));
    }
    int32_t GarrisonHero() const { return c_ ? c_->garrisonHero : e_->garrisonHero; }
    int32_t VisitingHero() const { return c_ ? c_->visitingHero : e_->visitingHero; }
    // The creatures to recruit by dwelling level, then upgraded (classic: 14 int16 at +0x16), and the dwellings owned
    // outside the town per town creature (classic: 14 int32 at +0x118).
    Span<int16_t> Recruits() const {
        return c_ ? Span<int16_t>(c_->recruits, std::size(c_->recruits))
                  : Span<int16_t>(e_->recruits.data(), e_->recruits.size());
    }
    Span<int32_t> DwellingBonus() const {
        return c_ ? Span<int32_t>(c_->dwellingBonus, std::size(c_->dwellingBonus))
                  : Span<int32_t>(e_->dwellingBonus.data(), e_->dwellingBonus.size());
    }
    // The garrison's types and counts (classic: 7 at +0xe0, +0xfc).
    Span<int32_t> ArmyTypes() const {
        return c_ ? Span<int32_t>(c_->garrisonTypes, std::size(c_->garrisonTypes))
                  : Span<int32_t>(e_->garrisonTypes.data(), e_->garrisonTypes.size());
    }
    Span<int32_t> ArmyCounts() const {
        return c_ ? Span<int32_t>(c_->garrisonCounts, std::size(c_->garrisonCounts))
                  : Span<int32_t>(e_->garrisonCounts.data(), e_->garrisonCounts.size());
    }
    int32_t MysticPondType() const { return c_ ? c_->mysticPondType : e_->mysticPondType; }
    // classic: the byte +0x34 as the original reads it (unsigned).
    int32_t MysticPondCount() const { return c_ ? int32_t(uint8_t(c_->mysticPondCount)) : e_->mysticPondCount; }

    game::TownState* Classic() const { return c_; }

private:
    Town(game::TownState* c, ext::Town* e) : c_(c), e_(e) {}
    static bool Bit(const std::vector<bool>& v, Building b) { return size_t(b) < v.size() && v[size_t(b)]; }
    game::TownState* c_;
    ext::Town* e_;
};

// A mine record (H3Mine: mines, lighthouses, abandoned mines).
class Mine {
public:
    static Mine At(const Game& g, int32_t i);  // the game's i-th
    static Mine Of(map::Mine& m) { return Mine(&m, nullptr); }
    static Mine Of(ext::Mine& m) { return Mine(nullptr, &m); }
    // classic: the bytes +0, +1 as signed (the owner 0xFF is -1; the original's movsx).
    int32_t Owner() const { return c_ ? int32_t(int8_t(c_->owner)) : e_->owner; }
    int32_t Type() const { return c_ ? int32_t(int8_t(c_->type)) : e_->type; }

private:
    Mine(map::Mine* c, ext::Mine* e) : c_(c), e_(e) {}
    map::Mine* c_;
    ext::Mine* e_;
};

// A player. Classic: playersInfo[p] plus the game object's per-player bytes isDead (+0x1f636) and handicap
// (+0x1f6a8); the view resolves the record pointers once (Game::PlayerAt).
class Player {
public:
    static Player At(const Game& g, int32_t i);  // the game's i-th
    int32_t Index() const { return i_; }
    bool IsDead() const { return e_ ? e_->dead : *dead_ != 0; }
    void SetDead(bool v) const {
        if (e_)
            e_->dead = v;
        else
            *dead_ = uint8_t(v ? 1 : 0);
    }
    bool IsHuman() const { return e_ ? e_->human : c_->human != 0; }
    void SetHuman(bool v) const {
        if (e_)
            e_->human = v;
        else
            c_->human = uint8_t(v ? 1 : 0);
    }
    // The player's team (classic: the map header's signed byte +0x0d + p, the original's getTeam; -1 none).
    int32_t Team() const { return e_ ? e_->team : int32_t(int8_t(*team_)); }
    // The current hero (classic +0x04) and town (classic: the signed byte +0x3f).
    int32_t CurrentHero() const { return e_ ? e_->currentHero : c_->currentHero; }
    void SetCurrentHero(int32_t v) const {
        if (e_)
            e_->currentHero = v;
        else
            c_->currentHero = v;
    }
    void SetCurrentTown(int32_t v) const {
        if (e_)
            e_->currentTown = v;
        else
            c_->currentTown = int8_t(v);
    }
    // The two tavern heroes (classic +0x28, +0x2c; -1 none).
    Span<int32_t> TavernHeroes() const {
        return Span<int32_t>(e_ ? e_->tavernHeroes.data() : c_->tavernHeroes.data(), kTavernHeroSlots);
    }
    int32_t Handicap() const { return e_ ? e_->handicap : int32_t(*handicap_); }  // classic: a signed byte
    // Resources and income: seven int32 in both storages (the resource count is content, not a limit).
    Span<int32_t> Resources() const {
        return Span<int32_t>(e_ ? e_->resources.data() : c_->resources.data(), kClassicResourceCount);
    }
    Span<int32_t> Incomes() const {
        return Span<int32_t>(e_ ? e_->income.data() : c_->income.data(), kClassicResourceCount);
    }
    int32_t Resource(model::Resource r) const { return Resources()[size_t(r)]; }
    void SetResource(model::Resource r, int32_t v) const { Resources()[size_t(r)] = v; }
    int32_t Income(model::Resource r) const { return Incomes()[size_t(r)]; }
    void SetIncome(model::Resource r, int32_t v) const { Incomes()[size_t(r)] = v; }
    void AddIncome(model::Resource r, int32_t v) const { Incomes()[size_t(r)] += v; }
    // The player's hero list: its own count (classic: the signed byte +0x01, a hacked save can hold any value) and the
    // entries. Classic: entry i as the original's unchecked loops read it (map::PlayerHeroAt): past the 8 slots at
    // +0x08 the next fields of playerData from the record source (the tavern heroes, ...), nullopt from +0x8c on (the
    // shipyards' vector: unknown memory) or without a source (re/notes/oor-player-lists.md). Extended: nullopt past
    // the list.
    int32_t HeroCount() const { return e_ ? int32_t(e_->heroes.size()) : int32_t(c_->heroCount); }
    std::optional<int32_t> HeroAt(int32_t i) const {
        if (!e_) return map::PlayerHeroAt(c_->heroes, i_, i);
        if (i < 0 || size_t(i) >= e_->heroes.size()) return std::nullopt;
        return e_->heroes[size_t(i)];
    }
    // The player's town list (classic: the signed byte +0x3e and the signed bytes +0x40, 48 of them; past them the
    // record's next bytes, map::PlayerTownAt, nullopt from +0x8c on).
    int32_t TownCount() const { return e_ ? int32_t(e_->towns.size()) : int32_t(ct_->count); }
    std::optional<int32_t> TownAt(int32_t i) const {
        if (!e_) {
            const std::optional<int8_t> t = map::PlayerTownAt(ct_->towns, i_, i);
            return t ? std::optional<int32_t>(*t) : std::nullopt;
        }
        if (i < 0 || size_t(i) >= e_->towns.size()) return std::nullopt;
        return e_->towns[size_t(i)];
    }

private:
    friend class Game;
    Player(int32_t i, map::PlayerState* c, map::PlayerTowns* ct, uint8_t* dead, int8_t* handicap, uint8_t* team)
        : i_(i), c_(c), ct_(ct), dead_(dead), handicap_(handicap), team_(team), e_(nullptr) {}
    Player(int32_t i, ext::Player* e)
        : i_(i), c_(nullptr), ct_(nullptr), dead_(nullptr), handicap_(nullptr), team_(nullptr), e_(e) {}
    int32_t i_;
    map::PlayerState* c_;
    map::PlayerTowns* ct_;
    uint8_t* dead_;
    int8_t* handicap_;
    uint8_t* team_;
    ext::Player* e_;
};

// A range of views over one of the game's collections: `for (Hero h : game.Heroes())`.
template <class View>
class Range {
public:
    class It {
    public:
        It(const Game* g, int32_t i) : g_(g), i_(i) {}
        View operator*() const { return View::At(*g_, i_); }
        It& operator++() {
            ++i_;
            return *this;
        }
        bool operator!=(const It& o) const { return i_ != o.i_; }

    private:
        const Game* g_;
        int32_t i_;
    };
    Range(const Game* g, int32_t n) : g_(g), n_(n) {}
    It begin() const { return It(g_, 0); }
    It end() const { return It(g_, n_); }
    int32_t size() const { return n_; }

private:
    const Game* g_;
    int32_t n_;
};

// The game: a handle on one storage. Counts come from the storage (classic: the game object's arrays), bounds checks
// from them (IsPlayer / IsHero / IsTown), never from a literal.
class Game {
public:
    static Game Classic(const ClassicStore& s) { return Game(s, nullptr); }
    static Game Extended(ext::Game& g) { return Game(ClassicStore{}, &g); }
    Game() = default;

    bool IsClassic() const { return e_ == nullptr; }
    const Limits& GetLimits() const { return e_ ? e_->limits : Limits::Classic(); }

    int32_t PlayerCount() const { return e_ ? int32_t(e_->players.size()) : int32_t(c_.players->size()); }
    bool IsPlayer(int32_t p) const { return p >= 0 && p < PlayerCount(); }
    Player PlayerAt(int32_t p) const {
        if (e_) return Player(p, &e_->players[size_t(p)]);
        // A store that binds only some arrays (a rule's stand, a screen's world) leaves the others null: the
        // accessors of those fields must not be used there.
        return Player(p, &(*c_.players)[size_t(p)], c_.playerTowns ? &(*c_.playerTowns)[size_t(p)] : nullptr,
                      c_.isDead ? &(*c_.isDead)[size_t(p)] : nullptr, c_.handicap ? &(*c_.handicap)[size_t(p)] : nullptr,
                      c_.teams ? c_.teams + p : nullptr);
    }
    Range<Player> Players() const { return Range<Player>(this, PlayerCount()); }

    int32_t HeroCount() const { return e_ ? int32_t(e_->heroes.size()) : int32_t(c_.heroes->size()); }
    bool IsHero(int32_t i) const { return i >= 0 && i < HeroCount(); }
    Hero HeroAt(int32_t i) const { return e_ ? Hero::Of(e_->heroes[size_t(i)]) : Hero::Of((*c_.heroes)[size_t(i)]); }
    Range<Hero> Heroes() const { return Range<Hero>(this, HeroCount()); }

    int32_t TownCount() const { return e_ ? int32_t(e_->towns.size()) : int32_t(c_.towns->size()); }
    bool IsTown(int32_t i) const { return i >= 0 && i < TownCount(); }
    Town TownAt(int32_t i) const { return e_ ? Town::Of(e_->towns[size_t(i)]) : Town::Of((*c_.towns)[size_t(i)]); }
    Range<Town> Towns() const { return Range<Town>(this, TownCount()); }

    int32_t MineCount() const { return e_ ? int32_t(e_->mines.size()) : int32_t(c_.mines->size()); }
    Mine MineAt(int32_t i) const { return e_ ? Mine::Of(e_->mines[size_t(i)]) : Mine::Of((*c_.mines)[size_t(i)]); }
    Range<Mine> Mines() const { return Range<Mine>(this, MineCount()); }

    int32_t Difficulty() const { return e_ ? e_->difficulty : int32_t(*c_.difficulty); }  // classic: a signed byte
    int32_t DayOfWeek() const { return e_ ? e_->dayOfWeek : int32_t(*c_.dayOfWeek); }
    // A player's team by index (getTeam: the header byte, signed). The caller bounds p.
    int32_t TeamOf(int32_t p) const { return e_ ? e_->players[size_t(p)].team : int32_t(int8_t(c_.teams[p])); }

    const ClassicStore& ClassicRecords() const { return c_; }
    ext::Game* ExtendedRecords() const { return e_; }

private:
    Game(const ClassicStore& c, ext::Game* e) : c_(c), e_(e) {}
    ClassicStore c_{};
    ext::Game* e_ = nullptr;
};

// The classic game of a map::NewMapGame (Game::Classic(ClassicOf(g))). The const overload gives the same handle (a
// view does not make the records const, see above): for rules that only read.
Game GameOf(map::NewMapGame& g);
Game GameOf(const map::NewMapGame& g);

inline Hero Hero::At(const Game& g, int32_t i) { return g.HeroAt(i); }
inline Town Town::At(const Game& g, int32_t i) { return g.TownAt(i); }
inline Mine Mine::At(const Game& g, int32_t i) { return g.MineAt(i); }
inline Player Player::At(const Game& g, int32_t i) { return g.PlayerAt(i); }

// Converts the pilot's fields of a classic game into the extended storage (a game started with a structural mod;
// never back). The limits are the classic ones.
ext::Game ToExtended(const Game& classic);

}  // namespace h3::model
