#pragma once
// A small map of our own (36x36, Shadow of Death's format) on which a player can do everything at once: its towns are
// built, its heroes stand beside a place of each kind. tests/replay_rows_smoke.cpp plays on it.
//
// Places are given by the entrance's cell; an object's own cell is its lower right corner, so the entrance's column in
// the template is added.
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace deeds {

constexpr int kSize = 36;
constexpr int kGrass = 2, kWater = 8, kRock = 9;
constexpr int kNoArtifact = 0xffff;
constexpr int kRed = 0, kBlue = 1;

struct Stack {
    int creature = 0xffff, count = 0;
};
using Army = std::vector<Stack>;

struct Hero {
    int x = 0, y = 0, id = 0, face = 0;           // `face`: the class, for the template
    Army army;
    std::vector<std::pair<int, int>> worn;        // slot (as in the file), artifact
    std::vector<int> pack;
    std::vector<std::pair<int, int>> skills;      // skill, level
    bool prison = false;
    int owner = kRed;
};

class Map {
public:
    Map() { terrain_.fill(kGrass); }

    void Terrain(int x0, int y0, int x1, int y1, int type) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) terrain_[size_t(y * kSize + x)] = uint8_t(type);
    }

    // Anything without data of its own.
    void Place(int x, int y, int type) { Begin(x, y, type, 0); }
    void Shipyard(int x, int y) { Begin(x, y, 87, 0), U32(objects_, kNoOwner); }
    void Dwelling(int x, int y, int sub) { Begin(x, y, 17, sub), U32(objects_, kNoOwner); }
    void Artifact(int x, int y, int id) { Begin(x, y, 5, id), U8(objects_, 0); }

    void Monsters(int x, int y, int creature, int count, bool fights = false, int gold = 0, int treasure = -1) {
        Begin(x, y, 54, creature);
        U32(objects_, ++identifier_);
        U16(objects_, count);
        U8(objects_, fights ? 4 : 0);  // savage: never joins; compliant: always
        U8(objects_, gold > 0);  // with words and a treasure
        if (gold > 0) {
            Text(objects_, "They kept a treasure.");
            for (int k = 0; k < 7; ++k) U32(objects_, k == 6 ? gold : 0);
            U16(objects_, treasure);
        }
        U8(objects_, fights), U8(objects_, 1);  // never flees
        U16(objects_, 0);
    }

    // What a box or an event gives, and who keeps it.
    struct Gifts {
        std::string words;
        Army guards;
        int experience = 0, attack = 0, wood = 0, gold = 0;
        std::vector<std::pair<int, int>> skills;  // skill, level
        std::vector<int> artifacts, spells;
        Army troops;
    };
    void Box(int x, int y, const Gifts& g) { Begin(x, y, 6, 0), Contents(g); }
    void GuardedArtifact(int x, int y, int id, const Army& guards) { Begin(x, y, 5, id), Guards("Somebody keeps it.", guards); }
    void Event(int x, int y, const std::string& words, int gold, const Army& guards = {}) {
        Begin(x, y, 26, 0);
        Contents({.words = words, .guards = guards, .gold = gold});
        U8(objects_, 1 << kRed), U8(objects_, 0), U8(objects_, 1), U32(objects_, 0);
    }

    struct TownEvent {
        std::string name, words;
        int gold = 0, day = 0;  // the day from 1
    };
    void Town(int x, int y, int type, int owner, bool built, const std::vector<TownEvent>& events = {}) {
        Begin(x, y, 98, type);
        U32(objects_, ++identifier_);
        U8(objects_, owner);
        U8(objects_, 0), U8(objects_, 0), U8(objects_, 0);  // no name, no garrison, loose formation
        U8(objects_, built);
        if (built) {
            // All but the grail's building (the last of the table).
            for (int k = 0; k < 6; ++k) U8(objects_, 0xff);
            for (int k = 0; k < 6; ++k) U8(objects_, 0);
        } else {
            U8(objects_, 1);  // a fort
        }
        for (int k = 0; k < 18; ++k) U8(objects_, 0);  // spells: none demanded, none forbidden
        U32(objects_, int(events.size()));
        for (const TownEvent& e : events) {
            TimedEvent(objects_, e.name, e.words, e.gold, e.day);
            for (int k = 0; k < 6; ++k) U8(objects_, 0);
            for (int k = 0; k < 7; ++k) U16(objects_, 0);
            U32(objects_, 0);
        }
        U8(objects_, 0xff), U8(objects_, 0), U16(objects_, 0);
    }

    void Add(const Hero& h) {
        if (h.prison) Begin(h.x, h.y, 62, 0);
        else Begin(h.x, h.y, 34, h.face);
        U32(objects_, ++identifier_);
        U8(objects_, h.prison ? 0xff : h.owner), U8(objects_, h.id);
        U8(objects_, 0), U8(objects_, 0), U8(objects_, 0);  // name, experience, portrait: its own
        U8(objects_, !h.skills.empty());
        if (!h.skills.empty()) {
            U32(objects_, int(h.skills.size()));
            for (const auto& [skill, level] : h.skills) U8(objects_, skill), U8(objects_, level);
        }
        U8(objects_, !h.army.empty());
        for (size_t k = 0; k < 7 && !h.army.empty(); ++k) {
            const Stack s = k < h.army.size() ? h.army[k] : Stack{};
            U16(objects_, s.creature), U16(objects_, s.count);
        }
        U8(objects_, 0);
        U8(objects_, 1);
        std::array<int, 19> slots;
        slots.fill(kNoArtifact);
        for (const auto& [slot, artifact] : h.worn) slots[size_t(slot)] = artifact;
        for (const int a : slots) U16(objects_, a);
        U16(objects_, int(h.pack.size()));
        for (const int a : h.pack) U16(objects_, a);
        U8(objects_, 0xff);                                                         // no patrol
        U8(objects_, 0), U8(objects_, 0xff), U8(objects_, 0), U8(objects_, 0);      // biography, sex, spells, primary skills
        for (int k = 0; k < 4; ++k) U32(objects_, 0);
    }

    void Day(const std::string& name, const std::string& words, int gold, int day) { TimedEvent(events_, name, words, gold, day), ++eventCount_; }

    // The whole file, not packed: the game reads both.
    std::string Bytes(const std::string& name) const {
        std::string o;
        U32(o, 0x1c), U8(o, 1), U32(o, kSize), U8(o, 0), Text(o, name), Text(o, ""), U8(o, 0), U8(o, 0);
        for (int p = 0; p < 8; ++p) {
            U8(o, p == kRed), U8(o, p == kRed || p == kBlue);
            U8(o, 0), U8(o, 0), U16(o, p > kBlue ? 0 : 0x1ff), U8(o, 0);
            U8(o, 0), U8(o, 0), U8(o, 0xff), U8(o, 0), U32(o, 0);
        }
        U8(o, 0xff), U8(o, 0xff), U8(o, 0);         // the usual victory and loss, no teams
        for (int k = 0; k < 19; ++k) U8(o, 0xff);   // all heroes
        U8(o, 0x0f), U32(o, 0), U8(o, 0);
        for (int k = 0; k < 31 + 18 + 9 + 4; ++k) U8(o, 0);  // reserved; nothing forbidden
        U32(o, 0);                                           // rumours
        for (int k = 0; k < 156; ++k) U8(o, 0);
        for (const uint8_t t : terrain_) {
            U8(o, t), U8(o, t == kGrass ? 0x31 : t == kWater ? 0x15 : 0);
            for (int k = 0; k < 5; ++k) U8(o, 0);
        }
        U32(o, int(used_.size())), o += templates_;
        U32(o, count_), o += objects_;
        U32(o, eventCount_), o += events_;
        o.append(124, '\0');
        return o;
    }

private:
    static constexpr int kNoOwner = 0xff;
    // As the maps have them: the picture, the last bytes of the passable and the entrance's cells (bottom rows), the
    // group and the entrance's place from the right.
    struct Template {
        int type, sub;
        const char* def;
        std::array<uint8_t, 6> passable;
        int entrance, group;
    };
    static const Template& Find(int type, int sub) {
        static const Template kAll[] = {
            {2, 0, "AvXAltar.def", {255, 255, 255, 255, 255, 0x3f}, 0, 0},
            {5, 7, "ava0007.def", {255, 255, 255, 255, 255, 0x7f}, 0, 4},
            {6, 0, "AVA0128.def", {255, 255, 255, 255, 255, 0x7f}, 0, 4},
            {7, 0, "AVXmktb0.def", {255, 255, 255, 255, 255, 0x3f}, 0, 0},
            {17, 0, "AVGbasl0.def", {255, 255, 255, 255, 255, 0x3f}, 0, 0},
            {16, 0, "AVXbnk10.def", {255, 255, 255, 255, 255, 0x3f}, 1, 0},
            {25, 0, "AVSutop0.def", {255, 255, 255, 0x0f, 0x83, 0x8f}, 1, 0},
            {26, 0, "AVZevnt0.def", {255, 255, 255, 255, 255, 0x7f}, 0, 0},
            {34, 0, "ah00_e.def", {255, 255, 255, 255, 255, 0xbf}, 1, 3},
            {34, 6, "ah06_e.def", {255, 255, 255, 255, 255, 0xbf}, 1, 3},
            {34, 8, "ah08_e.def", {255, 255, 255, 255, 255, 0xbf}, 1, 3},
            {35, 0, "AVXhilg0.def", {255, 255, 255, 255, 255, 0x1f}, 0, 0},
            {54, 0, "avwpike.def", {255, 255, 255, 255, 255, 0x7f}, 0, 2},
            {62, 0, "AVXprsn0.def", {255, 255, 255, 255, 255, 0x3f}, 0, 0},
            {84, 0, "AVXgyds0.def", {255, 255, 255, 255, 255, 0x1f}, 1, 0},
            {87, 0, "AVXshyd0.def", {255, 255, 255, 255, 255, 0x1f}, 1, 0},
            {98, 0, "AVCcasx0.def", {255, 255, 255, 0x8f, 7, 7}, 2, 1},
            {98, 3, "AVCinfx0.def", {255, 255, 255, 0x8f, 7, 7}, 2, 1},
            {98, 4, "AVCnecx0.def", {255, 255, 255, 0x8f, 7, 7}, 2, 1},
            {98, 6, "AVCstrx0.def", {255, 255, 255, 0x8f, 7, 7}, 2, 1},
            {98, 8, "avchforx.def", {255, 255, 255, 0x8f, 7, 7}, 2, 1},
            {101, 0, "AVTchst0.def", {255, 255, 255, 255, 255, 0x7f}, 0, 5},
            {104, 0, "avsuniv0.def", {255, 255, 255, 0x8f, 0x0f, 0x0f}, 1, 0},
            {106, 0, "AVGsieg0.def", {255, 255, 255, 255, 255, 0x3f}, 1, 0},
            {213, 0, "avxfgld.def", {255, 255, 255, 255, 255, 0x1f}, 1, 0},
        };
        for (const Template& t : kAll)
            if (t.type == type && t.sub == sub) return t;
        return kAll[0];
    }

    void Guards(const std::string& words, const Army& guards) {
        U8(objects_, 1), Text(objects_, words), U8(objects_, !guards.empty());
        for (size_t k = 0; k < 7 && !guards.empty(); ++k) {
            const Stack s = k < guards.size() ? guards[k] : Stack{};
            U16(objects_, s.creature), U16(objects_, s.count);
        }
        U32(objects_, 0);
    }
    void Contents(const Gifts& g) {
        Guards(g.words, g.guards);
        U32(objects_, g.experience), U32(objects_, 0), U16(objects_, 0);  // no spell points, morale, luck
        for (int r = 0; r < 7; ++r) U32(objects_, r == 6 ? g.gold : r == 0 ? g.wood : 0);
        U32(objects_, g.attack);  // the first of the four skills
        U8(objects_, int(g.skills.size()));
        for (const auto& [skill, level] : g.skills) U8(objects_, skill), U8(objects_, level);
        U8(objects_, int(g.artifacts.size()));
        for (const int a : g.artifacts) U16(objects_, a);
        U8(objects_, int(g.spells.size()));
        for (const int s : g.spells) U8(objects_, s);
        U8(objects_, int(g.troops.size()));
        for (const Stack& s : g.troops) U16(objects_, s.creature), U16(objects_, s.count);
        U32(objects_, 0), U32(objects_, 0);
    }

    void Begin(int x, int y, int type, int sub) {
        const Template& t = Find(type, sub);
        size_t at = 0;
        while (at < used_.size() && used_[at] != &t) ++at;
        if (at == used_.size()) {
            used_.push_back(&t);
            Text(templates_, t.def);
            for (const uint8_t b : t.passable) U8(templates_, b);
            for (int k = 0; k < 5; ++k) U8(templates_, 0);
            U8(templates_, 0x80 >> t.entrance);
            U16(templates_, 0xff), U16(templates_, 0xff);
            U32(templates_, t.type), U32(templates_, t.sub), U8(templates_, t.group), U8(templates_, 0);
            templates_.append(16, '\0');
        }
        ++count_;
        U8(objects_, x + t.entrance), U8(objects_, y), U8(objects_, 0), U32(objects_, int(at));
        objects_.append(5, '\0');
    }

    static void U8(std::string& o, int v) { o += char(v); }
    static void U16(std::string& o, int v) { U8(o, v), U8(o, v >> 8); }
    static void U32(std::string& o, int v) { U16(o, v), U16(o, v >> 16); }
    static void Text(std::string& o, const std::string& s) { U32(o, int(s.size())), o += s; }
    // For the red player, once.
    static void TimedEvent(std::string& o, const std::string& name, const std::string& words, int gold, int day) {
        Text(o, name), Text(o, words);
        for (int r = 0; r < 7; ++r) U32(o, r == 6 ? gold : 0);
        U8(o, 1 << kRed), U8(o, 1), U8(o, 0), U16(o, day - 1), U8(o, 0);
        o.append(17, '\0');
    }

    std::array<uint8_t, size_t(kSize) * kSize> terrain_{};
    std::vector<const Template*> used_;
    std::string templates_, objects_, events_;
    int count_ = 0, eventCount_ = 0, identifier_ = 0;
};

// Heroes by their number in the game.
constexpr int kOrrin = 0, kValeska = 1, kTyris = 4, kEdric = 2, kAdela = 9, kChristian = 6, kSorsha = 5;

inline std::string MakeMap() {
    Map m;
    m.Terrain(0, 28, 9, 35, kWater), m.Terrain(4, 28, 9, 29, kGrass);  // a shipyard is entered from below
    // The computer's corner: nobody leaves it.
    m.Terrain(26, 27, 35, 27, kRock), m.Terrain(26, 27, 26, 35, kRock);
    m.Town(31, 33, 6, kBlue, false);

    m.Town(5, 6, 3, kRed, true);   // Inferno, two for the castle gate
    m.Town(13, 6, 3, kRed, true);
    m.Town(21, 6, 4, kRed, true);  // Necropolis: the skeleton transformer
    m.Town(29, 6, 8, kRed, true);  // Conflux: artifact merchants, a university
    m.Town(5, 13, 0, kRed, false, {{"Harvest", "The harvest is in.", 500, 2}});

    // At the first town: an army to rearrange, imps to upgrade, an Elixir of Life in parts.
    m.Add({5, 8, kOrrin, 0, {{0, 20}, {0, 10}, {2, 12}, {42, 30}}, {{6, 94}, {7, 95}, {9, 96}}, {}, {}, false});
    m.Add({21, 8, kValeska, 0, {{0, 15}, {2, 10}}, {}, {}, {}, false});
    m.Add({29, 8, kEdric, 0, {{4, 10}}, {}, {7, 8}, {}, false});
    // Between the places of the upper row, and of the lower one.
    m.Add({15, 18, kTyris, 0, {{0, 20}, {2, 20}, {4, 10}}, {}, {7, 13}, {{7, 1}}, false});
    m.Place(9, 16, 104), m.Place(14, 16, 35), m.Place(18, 16, 2), m.Place(23, 16, 7), m.Place(28, 16, 213);
    m.Add({12, 24, kSorsha, 0, {{4, 30}, {6, 30}}, {}, {}, {{4, 3}}, false});
    m.Place(10, 22, 106), m.Dwelling(14, 22, 0), m.Place(17, 23, 101), m.Event(19, 24, "A purse lies in the grass.", 300);
    m.Monsters(21, 26, 0, 12);
    m.Shipyard(5, 28);
    m.Add({9, 25, kAdela, 6, {{4, 5}}, {}, {}, {}, true});
    m.Day("Gift", "The king sends gold.", 90000, 1);
    m.Day("Tax", "The taxes are in.", 700, 3);
    return m.Bytes("Deeds");
}

// Every end of a battle, each by a hero of its own beside its enemy (tests/replay_ends_smoke.cpp).
constexpr int kStraker = 64, kTactics = 19, kNecromancy = 12;
struct End {
    int hero, foe;  // the numbers of the heroes; no foe: monsters
    int x, y;       // the hero's place; the enemy stands two cells to the right
};
constexpr End kEnds[] = {{kOrrin, 32, 4, 12}, {kValeska, 33, 12, 12}, {kEdric, 34, 20, 12}, {kTyris, 35, 28, 12},
                         {kSorsha, 36, 4, 18}, {kStraker, -1, 12, 18}, {kChristian, 37, 20, 18}, {kAdela, -1, 28, 18}};

inline std::string MakeEndsMap() {
    Map m;
    m.Terrain(26, 27, 35, 27, kRock), m.Terrain(26, 27, 26, 35, kRock);
    m.Town(31, 33, 6, kBlue, false);
    m.Town(5, 6, 3, kRed, true);
    for (const End& e : kEnds) {
        const bool wins = e.y == 18;
        Hero h{e.x, e.y, e.hero, e.hero == kStraker ? 8 : 0, wins ? Army{{12, 60}, {12, 60}} : Army{{4, 10}, {0, 20}}, {}, {}, {}, false};
        if (e.hero == kOrrin || e.hero == kValeska) h.skills = {{kTactics, 3}};
        if (e.hero == kStraker) h.skills = {{kNecromancy, 3}};
        m.Add(h);
        if (e.foe < 0) {
            m.Monsters(e.x + 2, e.y, 0, 30, true);
            continue;
        }
        Hero foe{e.x + 2, e.y, e.foe, 0, wins ? Army{{0, 200}} : Army{{0, 100}, {4, 20}}, {}, {}, {}, false};
        if (e.foe == 36) foe.pack = {7};
        if (e.foe == 37) foe.army = {{13, 1}, {0, 5}}, foe.pack = {7, 8, 13, 94, 95, 96};
        foe.owner = kBlue;
        m.Add(foe);
    }
    m.Day("Gift", "The king sends gold.", 90000, 1);
    return m.Bytes("Ends");
}

// Places that give something, with guards and without, each with a hero two cells to its left (tests/replay_boxes_smoke.cpp).
struct Giver {
    const char* name;
    int hero, x, y;
    bool guarded;
};
constexpr Giver kGivers[] = {{"a box with guards", kOrrin, 4, 12, true},    {"a box without guards", kValeska, 12, 12, false}, {"an event with guards", kEdric, 20, 12, true},
                             {"an artifact with guards", kTyris, 28, 12, true}, {"a creature bank", kSorsha, 4, 18, true},        {"a crypt", kStraker, 12, 18, true},
                             {"a dragon utopia", kChristian, 20, 18, true},       {"monsters with a treasure", kAdela, 28, 18, true}};

inline std::string MakeBoxesMap() {
    Map m;
    m.Terrain(26, 27, 35, 27, kRock), m.Terrain(26, 27, 26, 35, kRock);
    m.Town(31, 33, 6, kBlue, false);
    m.Town(5, 6, 3, kRed, true);
    for (const Giver& g : kGivers) m.Add({g.x, g.y, g.hero, g.hero == kStraker ? 8 : 0, {{12, 200}, {12, 200}}, {{17, 0}}, {}, {}, false});
    const Map::Gifts all{"A box stands here.", {{0, 30}, {2, 10}}, 5000, 2, 7, 1200, {{10, 2}}, {7}, {15}, {{4, 12}}};
    m.Box(6, 12, all);
    Map::Gifts free = all;
    free.guards.clear();
    m.Box(14, 12, free);
    m.Event(22, 12, "Robbers leave their purse.", 900, {{0, 40}});
    m.GuardedArtifact(30, 12, 7, {{0, 40}});
    m.Place(6, 18, 16), m.Place(14, 18, 84), m.Place(22, 18, 25), m.Monsters(30, 18, 0, 40, true, 700, 8);
    m.Day("Gift", "The king sends gold.", 90000, 1);
    return m.Bytes("Boxes");
}

}  // namespace deeds
