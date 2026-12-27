// SoD_SP's Advanced Dialogs (h3/ui/screens/sodsp_dialogs.h) against the DLL's own code: its choice by the object's type
// (0x10022fb0, called as its hook 0x40a6dd does) over cells of random objects. Each window it is about to show is kept
// (the calls of 0x5f4b90) and compared with ours: the size, the place and every pixel of the picture. The window of a box
// with buttons runs whole on both sides with the same clicks. Run as the HdPicture_ tests are: once per stand copy, in
// its size and colour depth.
#include <cstring>
#include <map>
#include <optional>
#include <random>

#include "h3/content/ids.h"
#include "h3/map/map_ids.h"
#include "h3/map/quest_texts.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/layout.h"
#include "h3/ui/message.h"
#include "h3/ui/screens/sodsp_dialogs.h"
#include "h3/ui/screens/tavern.h"

#include "app/control/image_file.h"
#include "difftest/call_trap.h"
#include "difftest/hd_picture.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "test.h"

namespace {
using calltrap::Call;
using calltrap::Conv;
using T = h3::content::ObjectType;
namespace ui = h3::ui;

constexpr uint32_t kDispatchRva = 0x22fb0, kConditionRva = 0x22960, kQualifiersRva = 0x66670, kFeatureRva = 0x666d8;
constexpr uint32_t kShow = 0x5f4b90, kTriggerCell = 0x4fd0f0, kMouseCoords = 0x50d700;
constexpr size_t kCell = 0x26;
constexpr int kSize = 36;

uint8_t* Dll() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class V>
void Put(uint8_t* at, const V& v) { std::memcpy(at, &v, sizeof v); }
template <class V>
V Get(const void* at) {
    V v;
    std::memcpy(&v, at, sizeof v);
    return v;
}

// A window as it is about to be shown.
struct Shown {
    int x = 0, y = 0, w = 0, h = 0, flags = 0;
    bool deep = false;
    std::vector<uint32_t> pixels;
};
void Pixels(Shown& s, const uint8_t* map, int pitch) {
    s.pixels.resize(size_t(s.w) * size_t(s.h));
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x)
            s.pixels[size_t(y) * size_t(s.w) + size_t(x)] =
                s.deep ? Get<uint32_t>(map + y * pitch + x * 4) & 0xffffff : Get<uint16_t>(map + y * pitch + x * 2);
}
Shown ImageWindow(uint32_t at) {
    constexpr uint32_t kFlags = 0x10, kPlace = 0x18, kPicture = 0x70, kPicWidth = 0x24, kPitch = 0x2c, kMap = 0x30;
    const uint8_t* window = reinterpret_cast<const uint8_t*>(uintptr_t(at));
    const uint8_t* picture = reinterpret_cast<const uint8_t*>(uintptr_t(Get<uint32_t>(window + kPicture)));
    Shown s;
    s.flags = Get<int>(window + kFlags);
    s.x = Get<int>(window + kPlace), s.y = Get<int>(window + kPlace + 4);
    s.w = Get<int>(window + kPlace + 8), s.h = Get<int>(window + kPlace + 12);
    CHECK_EQ(Get<int>(picture + kPicWidth), s.w);
    CHECK_EQ(Get<int>(picture + kPicWidth + 4), s.h);
    const int pitch = Get<int>(picture + kPitch);
    s.deep = pitch >= s.w * 4;
    Pixels(s, reinterpret_cast<const uint8_t*>(uintptr_t(Get<uint32_t>(picture + kMap))), pitch);
    return s;
}
Shown OurWindow(const ui::screens::SodSpCanvas& c, const ui::Window& w) {
    Shown s;
    s.x = w.x, s.y = w.y, s.w = c.Width(), s.h = c.Height(), s.flags = int(w.type);
    s.deep = c.image.Deep();
    Pixels(s, c.image.Bytes(0, 0), c.image.Pitch());
    return s;
}
void Save(const std::string& name, const Shown& s) {
    std::vector<uint8_t> rgb;
    for (uint32_t p : s.pixels) {
        if (!s.deep) p = (p >> 11) << 19 | (p >> 5 & 63) << 10 | (p & 31) << 3;
        rgb.push_back(uint8_t(p >> 16)), rgb.push_back(uint8_t(p >> 8)), rgb.push_back(uint8_t(p));
    }
    const std::string dir = std::string(H3_REPO_DIR) + "/build/pictures";
    CreateDirectoryA(dir.c_str(), nullptr);
    const std::vector<uint8_t> png = app::control::EncodePng(rgb, s.w, s.h);
    if (FILE* f = std::fopen((dir + "/" + name).c_str(), "wb")) std::fwrite(png.data(), 1, png.size(), f), std::fclose(f);
}
std::string Difference(const Shown& a, const Shown& b) {
    char t[200] = "";
    if (a.w != b.w || a.h != b.h || a.x != b.x || a.y != b.y || a.flags != b.flags || a.deep != b.deep) {
        std::snprintf(t, sizeof t, "SoD_SP %dx%d at %d, %d type %x, ours %dx%d at %d, %d type %x", a.w, a.h, a.x, a.y, a.flags, b.w,
                      b.h, b.x, b.y, b.flags);
        return t;
    }
    int count = 0, l = a.w, top = a.h, r = -1, bottom = -1;
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x)
            if (a.pixels[size_t(y * a.w + x)] != b.pixels[size_t(y * a.w + x)])
                ++count, l = std::min(l, x), r = std::max(r, x), top = std::min(top, y), bottom = y;
    if (count) std::snprintf(t, sizeof t, "%d pixels in (%d, %d)-(%d, %d) of %dx%d", count, l, top, r, bottom, a.w, a.h);
    return t;
}

// The records of the map as the DLL reads them.
struct ImageRecords {
    std::vector<uint8_t> cells, treasures, boxes, banks, markets, universities, dwellings, mines, messages, signs, huts, guards;
    std::vector<std::vector<uint8_t>> quests;
    std::deque<std::vector<int32_t>> lists;

    static void PutArmy(uint8_t* at, const h3::map::Army& a) { std::memcpy(at, a.types, 28), std::memcpy(at + 28, a.counts, 28); }
    void PutList(uint8_t* at, std::vector<int32_t> v) {  // VC6's vector
        lists.push_back(std::move(v));
        const std::vector<int32_t>& l = lists.back();
        Put(at + 4, U(l.data())), Put(at + 8, U(l.data() + l.size())), Put(at + 12, U(l.data() + l.size()));
    }
    static uint8_t* At(std::vector<uint8_t>& v, size_t size, size_t i) { return v.data() + size * i; }

    void Make(scrstand::Screens& s) {
        constexpr size_t kTreasure = 0x4c, kBox = 0xe4, kBank = 0x6c;
        lists.clear();
        const h3::map::MapBody& b = s.game.map.map.body;
        const h3::map::MapObjects& o = s.game.map.map.objects;
        cells.assign(b.cells.size() * kCell, 0);
        for (size_t i = 0; i < b.cells.size(); ++i) {
            uint8_t* p = At(cells, kCell, i);
            Put(p, b.cells[i].setup), Put(p + 0xc, b.cells[i].flags);
            Put(p + 0x1e, int16_t(b.cells[i].objectType)), Put(p + 0x22, int16_t(b.cells[i].objectSubtype));
        }
        treasures.assign(o.treasures.size() * kTreasure, 0);
        for (size_t i = 0; i < o.treasures.size(); ++i) PutTreasure(At(treasures, kTreasure, i), o.treasures[i]);
        boxes.assign(o.blackBoxes.size() * kBox, 0);
        for (size_t i = 0; i < o.blackBoxes.size(); ++i) {
            const h3::map::BlackBox& x = o.blackBoxes[i];
            uint8_t* p = At(boxes, kBox, i);
            PutTreasure(p, x.treasure);
            p[0x4c] = x.hasTreasure;
            Put(p + 0x50, x.experience), Put(p + 0x54, x.mana), p[0x58] = uint8_t(x.morale), p[0x59] = uint8_t(x.luck);
            std::memcpy(p + 0x5c, x.resources, 28), std::memcpy(p + 0x78, x.primary, 4);
            std::vector<int32_t> skills;
            for (const auto& [skill, level] : x.skills) skills.push_back(skill), skills.push_back(level);
            PutList(p + 0x7c, skills), PutList(p + 0x8c, x.artifacts), PutList(p + 0x9c, x.spells);
            PutArmy(p + 0xac, x.creatures);
        }
        const auto& list = s.game.lists.creatureBanks;
        banks.assign(list.size() * kBank, 0);
        for (size_t i = 0; i < list.size(); ++i) {
            uint8_t* p = At(banks, kBank, i);
            PutArmy(p, list[i].guards);
            std::memcpy(p + 0x38, list[i].resources.data(), 28);
            Put(p + 0x54, list[i].rewardType), p[0x58] = list[i].rewardCount;
            PutList(p + 0x5c, list[i].artifacts);
        }
        Put(s.refGame + 0x1fba4, U(treasures.data())), Put(s.refGame + 0x1fbc4, U(boxes.data()));
        Put(s.refGame + 0x4e3dc, U(banks.data()));
        Places(s);
        Quests(s);
        Put(s.refGame + kMap + 0xd0, U(cells.data())), Put(s.refGame + kMap + 0xd4, b.size), s.refGame[kMap + 0xd8] = b.underground;
        s.refGame[0x1f6d8] = uint8_t(s.game.difficulty);
    }
    static constexpr uint32_t kMap = 0x1fb70;

    void Places(scrstand::Screens& s) {
        constexpr size_t kMarket = 0x1c, kUniversity = 0x10, kDwelling = 0x5c, kMine = 0x40, kMessage = 0x30, kSign = 0x14;
        const h3::map::MapObjects& o = s.game.map.map.objects;
        markets.assign(s.game.lists.blackMarkets.size() * kMarket, 0);
        for (size_t i = 0; i < s.game.lists.blackMarkets.size(); ++i)
            std::memcpy(At(markets, kMarket, i), s.game.lists.blackMarkets[i].artifacts.data(), kMarket);
        universities.assign(s.game.lists.universities.size() * kUniversity, 0);
        for (size_t i = 0; i < s.game.lists.universities.size(); ++i)
            std::memcpy(At(universities, kUniversity, i), s.game.lists.universities[i].skills.data(), kUniversity);
        dwellings.assign(o.dwellings.size() * kDwelling, 0);
        for (size_t i = 0; i < o.dwellings.size(); ++i) {
            uint8_t* p = At(dwellings, kDwelling, i);
            p[0] = o.dwellings[i].type, p[1] = o.dwellings[i].subtype;
            std::memcpy(p + 4, o.dwellings[i].creatures, 16), std::memcpy(p + 0x14, o.dwellings[i].counts, 8);
            PutArmy(p + 0x1c, o.dwellings[i].guards);
        }
        mines.assign(o.mines.size() * kMine, 0);
        for (size_t i = 0; i < o.mines.size(); ++i) {
            uint8_t* p = At(mines, kMine, i);
            p[0] = o.mines[i].owner, p[1] = o.mines[i].type, p[2] = o.mines[i].abandoned;
            PutArmy(p + 4, o.mines[i].guards);
        }
        messages.assign(o.monsterMessages.size() * kMessage, 0);
        for (size_t i = 0; i < o.monsterMessages.size(); ++i) {
            uint8_t* p = At(messages, kMessage, i);
            std::memcpy(p + 0x10, o.monsterMessages[i].resources, 28), Put(p + 0x2c, o.monsterMessages[i].artifact);
        }
        signs.assign(o.signs.size() * kSign, 0);
        for (size_t i = 0; i < o.signs.size(); ++i) {
            uint8_t* p = At(signs, kSign, i);
            p[0] = o.signs[i].hasMessage;
            if (!o.signs[i].message.empty()) PutString(p + 4, o.signs[i].message);
        }
        Put(s.refGame + 0x1f684, U(markets.data())), Put(s.refGame + 0x4e3cc, U(universities.data()));
        Put(s.refGame + 0x4e39c, U(dwellings.data())), Put(s.refGame + 0x4e38c, U(mines.data()));
        Put(s.refGame + 0x1fbb4, U(messages.data())), Put(s.refGame + 0x1fbb8, U(messages.data() + messages.size()));
        Put(s.refGame + 0x4e37c, U(signs.data()));
    }
    static void PutString(uint8_t* p, const std::string& t) { Put(p + 4, U(t.c_str())), Put(p + 8, uint32_t(t.size())); }  // VC6's

    void Quests(scrstand::Screens& s) {
        constexpr size_t kHut = 0x13, kGuard = 5, kQuest = 0x60;
        constexpr uint32_t kTables = 0x641798, kTable = 0x3c;  // the nine classes' virtual functions
        const h3::map::MapObjects& o = s.game.map.map.objects;
        quests.clear();
        for (const h3::map::Quest& q : o.quests) {
            std::vector<uint8_t> v(kQuest, 0);
            Put(v.data(), kTables + kTable * uint32_t(q.type - 1)), v[4] = q.seerHut, Put(v.data() + 0x3c, q.deadline);
            uint8_t* own = v.data() + 0x40;
            switch (q.type) {
            case 1: case 8: case 9: Put(own, q.value); break;
            case 2: std::memcpy(own, q.primary.data(), 4); break;
            case 3: Put(own, q.value), Put(own + 4, q.target); break;
            case 4: Put(own, q.value), Put(own + 4, q.target), Put(own + 8, q.monster); break;
            case 5: PutList(own, q.artifacts); break;
            case 6: PutList(own, q.creatureCounts), PutList(own + 0x10, q.creatureTypes); break;
            case 7: std::memcpy(own, q.resources.data(), 28); break;
            }
            quests.push_back(std::move(v));
        }
        const auto quest = [&](int32_t i) { return i < 0 ? 0u : U(quests[size_t(i)].data()); };
        huts.assign(o.seerHuts.size() * kHut, 0);
        for (size_t i = 0; i < o.seerHuts.size(); ++i) {
            uint8_t* p = At(huts, kHut, i);
            Put(p, quest(o.seerHuts[i].quest)), Put(p + 5, o.seerHuts[i].rewardType), Put(p + 9, o.seerHuts[i].reward);
            Put(p + 0xd, o.seerHuts[i].reward2);
        }
        guards.assign(o.questGuards.size() * kGuard, 0);
        for (size_t i = 0; i < o.questGuards.size(); ++i) Put(At(guards, kGuard, i), quest(o.questGuards[i].quest));
        Put(s.refGame + 0x1fbd4, U(huts.data())), Put(s.refGame + 0x1fbe4, U(guards.data()));
    }
    static void PutTreasure(uint8_t* p, const h3::map::Treasure& t) { p[0x10] = t.hasGuards, PutArmy(p + 0x14, t.guards); }
};

// Random objects and what they hold.
struct Maker {
    std::mt19937 r{0x22fb0};
    int64_t Up(int64_t n) { return int64_t(r() % uint32_t(n)); }
    bool One(int in) { return Up(in) == 0; }
    int32_t Creature() { return int32_t(Up(145)); }
    int32_t Count() { return int32_t(One(4) ? Up(2000000) : One(2) ? Up(3000) : 1 + Up(60)); }
    int32_t Artifact() { return int32_t(Up(144)); }
    h3::map::Army Army(int most = 7) {
        h3::map::Army a;
        for (int i = 0; i < 7; ++i)
            if (Up(7) < most) a.types[i] = Creature(), a.counts[i] = One(6) ? 0 : Count();
        return a;
    }
    std::vector<int32_t> List(int most, int from) {
        std::vector<int32_t> v;
        for (int64_t n = Up(most + 1); n > 0; --n) v.push_back(int32_t(Up(from)));
        return v;
    }
    h3::map::Treasure Treasure() {
        h3::map::Treasure t;
        t.hasGuards = !One(3);
        t.guards = Army(int(1 + Up(7)));
        return t;
    }
    h3::map::BlackBox Box() {
        h3::map::BlackBox b;
        b.hasTreasure = !One(2);
        const int full = int(1 + Up(6));  // how much of it is empty
        if (One(full)) b.treasure = Treasure();
        if (One(full)) b.experience = One(8) ? -int32_t(Up(9000)) : Count();
        if (One(full)) b.mana = int32_t(Up(2000)) - 500;
        if (One(full)) b.morale = int8_t(Up(7) - 3);
        if (One(full)) b.luck = int8_t(Up(7) - 3);
        if (One(full))
            for (int32_t& v : b.resources) v = One(2) ? 0 : One(5) ? -Count() : Count();
        if (One(full))
            for (uint8_t& v : b.primary) v = One(2) ? uint8_t(0) : uint8_t(Up(12));
        if (One(full))
            for (int64_t n = Up(9); n > 0; --n) b.skills.push_back({int32_t(Up(28)), int32_t(1 + Up(3))});
        if (One(full)) b.artifacts = List(One(4) ? 60 : 17, 144);
        if (One(full)) b.spells = List(One(4) ? 60 : 16, 70);
        if (One(full)) b.creatures = Army(int(1 + Up(7)));
        return b;
    }
    h3::map::CreatureBank Bank() {
        h3::map::CreatureBank b;
        if (!One(5)) b.guards = Army(int(1 + Up(7)));
        if (!One(3))
            for (int32_t& v : b.resources) v = One(2) ? 0 : Count();
        b.rewardType = Creature(), b.rewardCount = uint8_t(One(2) ? 0 : One(10) ? Up(256) : 1 + Up(20));
        if (!One(2))
            for (int64_t n = Up(5); n > 0; --n) b.artifacts.push_back(One(4) ? -1 : Artifact());
        return b;
    }
    h3::map::Dwelling Dwelling(bool one) {
        h3::map::Dwelling d;
        d.subtype = uint8_t(Up(one ? 80 : 2));
        for (int i = 0; i < 4; ++i) d.creatures[i] = Creature(), d.counts[i] = int16_t(One(5) ? 0 : One(5) ? Up(30000) : 1 + Up(60));
        if (!One(2)) d.guards = Army(int(1 + Up(7)));
        return d;
    }
    h3::map::Mine Mine() {
        h3::map::Mine m;
        m.type = uint8_t(Up(7)), m.abandoned = uint8_t(One(2)), m.owner = One(2) ? 0xff : uint8_t(Up(8));
        if (m.abandoned && m.owner == 0xff) m.guards.types[0] = One(3) ? Creature() : 64, m.guards.counts[0] = 1 + Count();
        else if (!One(3)) m.guards = Army(int(1 + Up(7)));
        return m;
    }
    h3::map::MonsterMessage Message() {
        h3::map::MonsterMessage m;
        if (!One(2)) for (int32_t& v : m.resources) v = One(2) ? 0 : Count();
        if (!One(2)) m.artifact = Artifact();
        return m;
    }
    std::string Words(int most) {
        std::string t;
        for (int64_t n = Up(most); n > 0; --n) t += One(6) ? '\n' : One(6) ? ' ' : char('a' + Up(26));
        return t;
    }
    h3::map::Quest Quest() {
        h3::map::Quest q;
        q.type = int32_t(1 + Up(9)), q.deadline = One(2) ? -1 : int32_t(Up(500)), q.textVariant = int32_t(Up(3));
        q.value = q.type == 1 ? uint32_t(Up(80)) : q.type == 8 ? uint32_t(Up(156)) : q.type == 9 ? uint32_t(Up(8)) : uint32_t(r());
        for (uint8_t& v : q.primary) v = One(3) ? uint8_t(0) : uint8_t(Up(40));
        q.artifacts = List(8, 144);
        for (int64_t n = Up(8); n > 0; --n) q.creatureTypes.push_back(Creature()), q.creatureCounts.push_back(int32_t(Up(9000)));
        for (int32_t& v : q.resources) v = One(2) ? 0 : Count();
        q.monster = Creature();
        q.target = q.type == 4 ? uint32_t(Up(kSize)) | uint32_t(Up(kSize)) << 16 : One(5) ? ~0u : uint32_t(Up(156));
        return q;
    }
    h3::map::SeerHut Hut(int index) {
        h3::map::SeerHut h;
        h.quest = One(8) ? -1 : index, h.rewardType = int32_t(Up(12));
        switch (h.rewardType) {
        case 3: case 4: h.reward = int32_t(Up(7) - 3) & 0xff; break;
        case 5: h.reward = int32_t(Up(7)), h.reward2 = Count(); break;
        case 6: h.reward = int32_t(Up(4)), h.reward2 = int32_t(Up(30)); break;
        case 7: h.reward = int32_t(Up(28)), h.reward2 = int32_t(1 + Up(3)); break;
        case 8: h.reward = Artifact(); break;
        case 9: h.reward = int32_t(Up(70)); break;
        case 10: h.reward = Creature(), h.reward2 = int32_t(Up(9000)); break;
        default: h.reward = Count(); break;
        }
        return h;
    }
    // A hero with an army, strong enough for every mood of the monsters.
    void Lead(h3::game::HeroState& h) {
        const h3::map::Army a = One(9) ? h3::map::Army{} : Army();
        std::copy(a.types, a.types + 7, h.armyTypes), std::copy(a.counts, a.counts + 7, h.armyCounts);
        for (int i = 0; i < 7; ++i)
            if (h.armyTypes[i] != -1 && !One(4)) h.armyCounts[i] = int32_t(1 + Up(80));
        h.secSkill[4] = int8_t(Up(4));
    }
    // Towns as the week and the builders leave them, some with a hero inside.
    void Towns(h3::map::NewMapGame& g, int count) {
        g.towns.assign(size_t(count), h3::game::TownState{});
        for (h3::game::TownState& t : g.towns) {
            t.type = uint8_t(Up(9)), t.name = Words(One(5) ? 60 : 12), t.owner = int8_t(Up(8)), t.built = r() | uint64_t(r()) << 32;
            t.builtIncluded = t.built | r();
            const int full = int(1 + Up(6));
            for (int i = 0; i < 14; ++i) t.recruits[i] = int16_t(Up(full + 1) ? 0 : One(4) ? Up(30000) : 1 + Up(60));
            const h3::map::Army a = One(3) ? h3::map::Army{} : Army(int(1 + Up(7)));
            std::copy(a.types, a.types + 7, t.garrisonTypes), std::copy(a.counts, a.counts + 7, t.garrisonCounts);
            t.buildable = (r() | uint64_t(r()) << 32) & ~uint64_t(0x1f);
            t.buildable |= (uint64_t(1) << Up(6)) - 1;  // the guild's levels the map allows
            const int64_t offered = Up(6);
            for (int level = 0; level < 5; ++level) {
                t.guildSpells[level] = uint8_t(level < offered ? 1 + Up(6) : 0);
                for (int32_t& spell : t.spells[level]) spell = One(6) ? -1 : int32_t(Up(70));
            }
            if (!One(2)) continue;
            t.garrisonHero = int32_t(Up(156));
            Lead(g.heroes[size_t(t.garrisonHero)]);
        }
    }
    // Two heroes for hire, and gold for them or not.
    void Offer(h3::map::NewMapGame& g, int player, const scrstand::PortData& d) {
        h3::map::PlayerState& p = g.players[size_t(player)];
        p.resources[6] = One(3) ? 0 : Count(), p.heroCount = int8_t(Up(9)), p.human = 1;
        for (int k = 0; k < 2; ++k) {
            const int id = int(Up(78)) * 2 + k;
            h3::game::HeroState h;
            h.id = id, h.level = int16_t(1 + Up(30)), h.heroClass = int32_t(Up(18)), h.picture = uint8_t(id);
            std::strncpy(h.name, d.db.heroes[size_t(id)].name.c_str(), sizeof h.name - 1);
            g.heroes[size_t(id)] = h;
            p.tavernHeroes[size_t(k)] = id;
        }
        g.rumour.text = Words(100);
        // The town seen last, which the mod's window still asks about its visitor: without one, as ours takes it.
        g.towns.assign(1, h3::game::TownState{});
        g.towns[0].visitingHero = -1;
    }
    int32_t Subtype(T type) {
        switch (type) {
        case T::Artifact: return Artifact();
        case T::Resource: return int32_t(Up(7));
        case T::CreatureBank: return int32_t(Up(11));
        case T::Monster:
        case T::RefugeeCamp: return Creature();
        default: return int32_t(Up(4));
        }
    }
    void Fill(h3::map::NewMapGame& g, T type, int records) {
        auto& o = g.map.map.objects;
        o.treasures.clear(), o.blackBoxes.clear(), o.dwellings.clear(), o.mines.clear(), o.monsterMessages.clear(), o.signs.clear();
        o.quests.clear(), o.seerHuts.clear(), o.questGuards.clear();
        g.lists.creatureBanks.clear(), g.lists.blackMarkets.clear(), g.lists.universities.clear();
        for (int i = 0; i < records; ++i) {
            o.treasures.push_back(Treasure()), o.blackBoxes.push_back(Box()), g.lists.creatureBanks.push_back(Bank());
            h3::map::BlackMarket market;
            const int empty = int(1 + Up(8));
            for (int32_t& a : market.artifacts) a = Up(8) < empty ? -1 : Artifact();
            g.lists.blackMarkets.push_back(market);
            h3::map::University university;
            for (int32_t& v : university.skills) v = int32_t(Up(28));
            g.lists.universities.push_back(university);
            o.dwellings.push_back(Dwelling(type == T::CreatureGenerator1)), o.mines.push_back(Mine()), o.monsterMessages.push_back(Message());
            h3::map::Sign sign;
            sign.hasMessage = !One(3), sign.message = Words(One(2) ? 200 : 20);
            o.signs.push_back(sign);
            o.quests.push_back(Quest()), o.seerHuts.push_back(Hut(i));
            h3::map::QuestGuard guard;
            guard.quest = One(8) ? -1 : i;
            o.questGuards.push_back(guard);
        }
        if (type == T::Town) Towns(g, records);
        g.date.day = uint16_t(1 + Up(7)), g.date.week = uint16_t(1 + Up(4)), g.date.month = uint16_t(1 + Up(One(2) ? 3 : 20));
        g.difficulty = int8_t(Up(5)), g.mapKind = int32_t(Up(3));
    }
    // The object's data: the fields its window reads, mostly as the game writes them.
    uint32_t Setup(T type, int records) {
        const auto bits = [&](int from, uint32_t v) { return v << from; };
        const uint32_t resource = uint32_t(Up(7)), amount = uint32_t(Up(16)), artifact = uint32_t(Artifact()), on = !One(4);
        const uint32_t noise = r();
        switch (type) {
        case T::Artifact:
        case T::Resource: return One(2) ? uint32_t(Up(0x80000)) : 0x80000000u | bits(19, uint32_t(Up(records))) | uint32_t(Up(0x80000));
        case T::SpellScroll: return (One(2) ? 0 : 0x80000000u | bits(19, uint32_t(Up(records)))) | uint32_t(Up(70)) | (noise & 0x7ff00);
        case T::Campfire: return resource | bits(4, uint32_t(Up(40)));
        case T::Corpse: return bits(16, on) | bits(6, artifact) | (noise & 0xfffe003f);
        case T::Flotsam: return uint32_t(Up(5));
        case T::LeanTo: return bits(6, on * amount) | bits(10, resource) | (noise & 0xffffc03f);
        case T::MysticalGarden: return bits(10, on) | bits(6, resource) | (noise & 0xfffff83f);
        case T::SeaChest: return uint32_t(Up(4)) | bits(3, artifact) | (noise & 0xffffe000);
        case T::ShipwreckSurvivor: return artifact;
        case T::TreasureChest: return bits(10, uint32_t(One(2))) | artifact | bits(11, amount) | (noise & 0xffff8000);
        case T::Wagon: return bits(13, on) | bits(14, uint32_t(One(2))) | uint32_t(Up(32)) | bits(15, artifact) | bits(25, resource) | (noise & 0xe0001fe0);
        case T::WarriorsTomb: return on | bits(13, artifact) | (noise & 0xff801ffe);
        case T::WaterWheel: return on * uint32_t(Up(32)) | (noise & 0xffffffe0);
        case T::Windmill: return bits(13, on * amount) | resource | (noise & 0xfffe1ff0);
        case T::PandorasBox:
        case T::Event: return uint32_t(Up(records)) | (noise & 0xfffffc00);
        case T::CreatureBank:
        case T::DerelictShip:
        case T::DragonUtopia:
        case T::Crypt:
        case T::Shipwreck: return bits(25, uint32_t(One(5))) | bits(13, uint32_t(Up(records))) | (noise & 0xfc001fff);
        case T::BlackMarket:
        case T::CreatureGenerator1:
        case T::CreatureGenerator4:
        case T::Mine:
        case T::SeerHut:
        case T::QuestGuard:
        case T::Sign:
        case T::OceanBottle: return uint32_t(Up(records));
        case T::University: return bits(13, uint32_t(Up(records))) | (noise & 0xfe001fff);
        case T::Monster: return (One(2) ? 0 : 0x80000000u | bits(19, uint32_t(Up(records)))) | uint32_t(One(5) ? Up(3) : One(3) ? Up(4000) : 1 + Up(80)) | bits(12, uint32_t(Up(31))) | bits(17, uint32_t(One(5)));
        case T::Pyramid: return on | bits(13, uint32_t(Up(70))) | (noise & 0xffe01ffe);
        case T::RefugeeCamp: return uint32_t(Count());
        case T::Scholar: return uint32_t(Up(4)) | bits(3, uint32_t(Up(4))) | bits(6, uint32_t(Up(28))) | bits(13, uint32_t(Up(70))) | (noise & 0xff800000);
        case T::ShrineOfMagicIncantation:
        case T::ShrineOfMagicGesture:
        case T::ShrineOfMagicThought: return bits(13, uint32_t(Up(70))) | (noise & 0xff801fff);
        case T::TreeOfKnowledge: return bits(13, uint32_t(Up(4))) | (noise & 0xffff9fff);
        case T::WitchHut: return bits(13, One(5) ? 0x7fu : uint32_t(Up(28))) | (noise & 0xfff01fff);
        case T::Town: return One(12) ? ~0u : uint32_t(Up(records));
        case T::Hero:
        case T::Prison: return One(5) ? ~0u : uint32_t(Up(156));
        default: return noise;
        }
    }
};
// What needs the place of its cell: under a hero the mod takes a place in the hero's own record.
bool NeedsPlace(T type) { return type == T::Pyramid || type == T::Mine || type == T::Sign || type == T::OceanBottle || type == T::Hero || type == T::Monster || type == T::Town; }

struct Names {
    ui::advmap::HoverTexts texts;
    std::vector<std::string> banks, randomSigns;
    const char* townTypes[10] = {};
    h3::map::QuestTexts quests;
    explicit Names(const h3::game::GameDatabase& db) {
        using h3::game::TextFileId;
        quests.seerHut = &db.texts.seerHut;
        for (size_t i = 0; i < 8; ++i) quests.playerColors[i] = db.texts.File(TextFileId::PlayerColors).res->text.Line(i);
        for (size_t i = 0; i < 25; ++i) randomSigns.push_back(db.texts.File(TextFileId::RandomSign).res->text.Line(i));
        CHECK(ui::advmap::HoverTextsFrom(db.texts, texts));
        texts.creatures = &db.creatures, texts.spells = &db.spells, texts.skills = &db.secondarySkills;
        for (const auto& b : db.creatureBanks) banks.push_back(b.name);
        texts.bankNames = &banks;
        for (int i = 0; i < 10; ++i) townTypes[i] = ui::screens::ArrayText(db.texts, 19, i);
    }
    // The same texts where the exe's tables have them.
    void InImage(uistand::Stand& st) const {
        const auto table = [&](uint32_t at, const char* const* names, int count) {
            for (int i = 0; i < count; ++i) st.SetGlobal(at + 4 * uint32_t(i), U(names[i]));
        };
        table(0x6a7538, texts.mines, 8), table(0x69154c, texts.generators1, 80), table(0x6913a4, texts.generators4, 2), table(0x6a7558, townTypes, 10);
        for (uint32_t i = 0; i < 25; ++i) st.SetGlobal(0x696cc4 + 4 * i, U(randomSigns[i].c_str()));
        for (uint32_t i = 0; i < 8; ++i) st.SetGlobal(0x6a7e60 + 4 * i, U(quests.playerColors[i].c_str()));
        const h3::game::SeerHutColumn& column = quests.seerHut->guard[0];
        for (uint32_t i = 0; i < uint32_t(column.size()); ++i) {
            st.SetGlobal(0x69e788 + 16 * i + 4, U(column[i].c_str()));
            st.SetGlobal(0x69e788 + 16 * i + 8, uint32_t(column[i].size()));
        }
    }
};

// The mod changes the game's code for a while with PAGE_EXECUTE_WRITECOPY, which only a program's own mapped file can
// have: the stand's copy of the exe is plain memory.
BOOL WINAPI ProtectPlain(void* at, SIZE_T size, DWORD protect, DWORD* old) {
    return VirtualProtect(at, size, protect == PAGE_EXECUTE_WRITECOPY ? PAGE_EXECUTE_READWRITE : protect, old);
}
void SetImport(uint32_t to) {  // the DLL's VirtualProtect
    constexpr uint32_t kVirtualProtect = 0x55028;
    DWORD old = 0;
    CHECK(VirtualProtect(Dll() + kVirtualProtect, 4, PAGE_READWRITE, &old) != 0);
    Put(Dll() + kVirtualProtect, to);
    VirtualProtect(Dll() + kVirtualProtect, 4, old, &old);
}
struct Restore {  // the DLL's and the engine's state a test changes
    uint8_t feature = Dll()[kFeatureRva + h3::mod::kFeatureNoAltDetails];
    uint32_t qualifiers = Get<uint32_t>(Dll() + kQualifiersRva);
    h3::mod::SodSpSession session = h3::mod::SodSpSessionState();
    Restore() { SetImport(U(reinterpret_cast<const void*>(&ProtectPlain))); }
    ~Restore() {
        SetImport(U(reinterpret_cast<const void*>(&VirtualProtect)));
        Dll()[kFeatureRva + h3::mod::kFeatureNoAltDetails] = feature;
        Put(Dll() + kQualifiersRva, qualifiers);
        h3::mod::SodSpSessionState() = session;
    }
};

// Clicks over the tavern's window: the portraits, the hire button and the rest.
void Tavern(scrstand::Screens& s, Maker& m) {
    constexpr int kLeft = 0xca, kTop = 0x30, kWidth = 395, kHeight = 504;
    const struct { int x, y, w, h; } parts[] = {{72, 299, 58, 64}, {162, 299, 58, 64}, {272, 355, 96, 54}, {0, 0, kWidth, kHeight}};
    // The exe's window does not set what the pointer was over last (+0x64, +0x68: what the stack held): nothing yet.
    s.onHook = [&s](bool image, int) {
        constexpr int kLastWindow = 0x54, kLastHover = 0x64;
        const int32_t none[] = {-1, -1};
        if (image) std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(Get<uint32_t>(s.st.refWm + kLastWindow))) + kLastHover, none, sizeof none);
    };
    ui::Message start;
    start.id = scrstand::Screens::kMsgStandHook;
    s.Post(start);
    for (int64_t n = 1 + m.Up(16); n > 0; --n) {
        const auto& part = parts[size_t(m.Up(4))];
        ui::Message msg;
        msg.codeX = msg.mouseX = kLeft + part.x + int(m.Up(part.w)), msg.codeY = msg.mouseY = kTop + part.y + int(m.Up(part.h));
        msg.id = ui::kMsgMouseMove;
        s.Post(msg);
        if (m.One(3)) continue;
        msg.id = ui::kMsgLeftDown, s.Post(msg);
        msg.id = ui::kMsgLeftUp, s.Post(msg);
    }
}

// Windows of random objects of these types.
void Run(const char* name, const std::vector<T>& types, int perType) {
    hdpicture::Stage stage(name, hdpicture::Mods::kHdSodSp);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    Restore restore;
    Names names(s.port.db);
    for (const auto& [at, font] : {std::pair<uint32_t, const char*>{0x698a54, "tiny.fnt"}, {0x698a58, "smalfont.fnt"}, {0x698a5c, "medfont.fnt"}})
        s.st.SetGlobal(at, U(uistand::Stand::RefGetFont(font)));
    names.InImage(s.st);
    std::vector<uint8_t> manager(0x400, 0);  // advManager with its map
    Put(manager.data() + 0x5c, U(s.refGame + ImageRecords::kMap));
    s.st.SetGlobal(0x6992b8, U(manager.data()));

    std::vector<Shown> theirs, mine;
    int mouseX = 0, mouseY = 0, triggerIndex = -1;
    bool multiplayer = false;
    ImageRecords image;
    calltrap::Traps traps;
    traps.Add(kShow, 0, Conv::Callee, [&](const Call& c) { return theirs.push_back(ImageWindow(c.ecx)), 0u; });
    traps.Add(kTriggerCell, 0, Conv::Callee, [&](const Call&) {
        return triggerIndex < 0 ? 0u : U(image.cells.data() + kCell * size_t(triggerIndex));
    });
    traps.Add(kMouseCoords, 2, Conv::Callee, [&](const Call& c) {
        *reinterpret_cast<int*>(uintptr_t(c.A(0))) = mouseX, *reinterpret_cast<int*>(uintptr_t(c.A(1))) = mouseY;
        return 0u;
    });
    uint32_t& protocol = uistand::At<uint32_t>(ref::Addr{0x698a40, 0});  // the hot seat (mod::MultiplayerProbe)
    constexpr uint32_t kHotSeat = 3;
    const uint32_t protocolBefore = protocol;

    // A seer's negative luck or morale: the mod takes the change as a byte, frame 0xfd + 3 of a DEF of seven (0x1002250a, 0x10022619).
    for (const char* mood : {"imrl42.def", "ilck42.def"}) hdpicture::RoomBehindFrames(mood, 0x100 + 3);

    Maker m;
    h3::map::NewMapGame& g = s.game;
    if (g.heroes.size() < 156) g.heroes.resize(156);
    int bad = 0, cases = 0, refused = 0, faulted = 0, originals = 0, off = 0, buttons = 0, windows = 0, boxes = 0, views = 0;
    std::map<int, int> perKind, refusedTypes;
    const int n = test::Cases(perType) * int(types.size());
    for (int c = 0; c < n && bad < 8; ++c) {
        const T type = types[size_t(c) % types.size()];
        const int local = int(m.Up(8));
        for (int p = 0; p < 8; ++p) s.world.playerIsLocal[size_t(p)] = uint8_t(p == local || m.One(3)), g.players[size_t(p)].human = s.world.playerIsLocal[size_t(p)];
        auto& o = g.map.map.objects;
        constexpr int kRecords = 4;
        m.Fill(g, type, kRecords);
        for (h3::map::PlayerState& p : g.players) p.currentHero = -1;
        if (!m.One(8)) {
            const int32_t hero = int32_t(m.Up(156));
            m.Lead(g.heroes[size_t(hero)]);
            g.players[size_t(local)].currentHero = hero;
        }

        // The object's entrance at (2, 2); the cell looked at is it, or the one left of it, a part of the same object.
        h3::map::MapBody& body = g.map.map.body;
        body.size = kSize, body.underground = 0;
        g.map.scenario.mapWidth = g.map.scenario.mapHeight = kSize;
        body.cells.assign(size_t(kSize * kSize), {});
        body.tileVision.assign(body.cells.size() * 2, 0);
        for (h3::map::MapCell& other : body.cells) other.setup = uint32_t(m.Up(0x2000));  // a quest's monsters
        const int entrance = 2 * kSize + 2;
        int looked = entrance;
        h3::map::MapCell cell;
        cell.objectType = decltype(cell.objectType)(h3::content::Raw(type));
        cell.objectSubtype = decltype(cell.objectSubtype)(m.Subtype(type));
        cell.setup = m.Setup(type, kRecords);
        cell.drawnObject = 0;
        constexpr uint16_t kTrigger = 0x1000;
        if (type != T::Event) cell.flags = kTrigger;
        body.cells[size_t(entrance)] = cell;
        o.objects.clear(), o.templates.clear(), o.templateDefs.clear();
        h3::map::ObjectTemplate t;
        t.width = 2, t.height = 1, t.type = h3::content::Raw(type);
        t.entrances = uint64_t(1) << 0x2f;
        o.templates.push_back(t);
        h3::map::MapObject object;
        object.x = 2, object.y = 2, object.z = 0, object.templateIndex = 0;
        o.objects.push_back(object);
        if (type != T::Event && m.One(3)) {
            looked = entrance - 1;
            body.cells[size_t(looked)] = cell;
            body.cells[size_t(looked)].flags = 0;
            if (m.One(2) && !NeedsPlace(type)) {  // a hero stands in the entrance
                const uint32_t id = uint32_t(m.Up(156));
                g.heroes[id].objectTypeUnder = cell.objectType, g.heroes[id].objectBelowSetup = int32_t(cell.setup);
                body.cells[size_t(entrance)].objectType = decltype(cell.objectType)(h3::content::Raw(T::Hero));
                body.cells[size_t(entrance)].setup = id;
            }
        }
        if (type == T::Tavern) m.Offer(g, local, s.port);
        s.SetPlayers(local, local, local);
        s.SyncGame();
        if (type == T::Tavern) s.ViewTown(0);
        for (size_t i = 0; type == T::Town && i < g.towns.size(); ++i) {  // the names: std::string's text and length
            const std::string& town = g.towns[i].name;
            const uint32_t text[] = {U(town.c_str()), uint32_t(town.size())};
            std::memcpy(s.RefTown(int(i)) + 0xc8, text, sizeof text);
        }
        image.Make(s);
        ui::advmap::AdvMapWorld map;
        map.game = &g, map.mapWidth = map.mapHeight = kSize;
        const h3::map::MapCell* found = ui::advmap::TriggerCell(map, body.cells[size_t(looked)]);
        triggerIndex = found ? int(found - body.cells.data()) : -1;
        s.Reset(uint32_t(m.r()));
        s.escapeWhenDone = true, s.escapeKey = 0x1c;

        mouseX = int(m.Up(uistand::g_surface.w)), mouseY = int(m.Up(uistand::g_surface.h));
        const int held = m.One(8) ? int(m.Up(0x40)) : 0x20;
        multiplayer = m.One(10);
        const bool forbidden = m.One(10);
        Dll()[kFeatureRva + h3::mod::kFeatureNoAltDetails] = forbidden;
        h3::mod::SodSpSessionState().features[h3::mod::kFeatureNoAltDetails] = forbidden;
        protocol = multiplayer ? kHotSeat : 0;
        Put(Dll() + kQualifiersRva, uint32_t(held));
        if (type == T::Tavern) {
            s.escapeKey = ui::kKeyEscape;
            Tavern(s, m);
        }
        // The clicks of a window with buttons: each of the lists that has one, both ways.
        const h3::map::BlackBox& box = o.blackBoxes[cell.setup % kRecords];
        const auto hasButton = [&](int id) { return id == 0x4d3 ? box.artifacts.size() > 16 : box.spells.size() > 14; };
        for (int id : {0, 0x4d3, 0x4d2, 0x4d3}) {
            ui::Message click;
            click.id = ui::kMsgWidget, click.codeX = m.One(2) ? int(ui::kEvDeselect) : int(ui::kEvRightSelect), click.codeY = id;
            if (id && type != T::Tavern && hasButton(id)) s.Post(click);
        }

        const uint32_t wasQualifiers = Get<uint32_t>(Dll() + kQualifiersRva);
        uint32_t context[10] = {};
        context[7] = U(image.cells.data() + kCell * size_t(looked));
        theirs.clear(), mine.clear();
        if (std::getenv("H3_TRACE")) std::printf("case %d type %d\n", c, h3::content::Raw(type)), std::fflush(stdout);
        const int result = reinterpret_cast<int(__stdcall*)(void*)>(Dll() + kDispatchRva)(context);
        CHECK_EQ(Get<uint32_t>(Dll() + kQualifiersRva), wasQualifiers);

        ui::screens::QuickViewWorld quick;
        quick.screens = &s.world;
        ui::screens::SodSpDialogWorld w;
        w.quick = &quick, w.texts = &names.texts, w.mapWidth = w.mapHeight = kSize, w.mouseX = mouseX, w.mouseY = mouseY;
        w.quests = &names.quests, w.randomSigns = &names.randomSigns;
        bool ran = false;
        // as App::LookAtHero and App::LookAtTavern do
        w.lookAtHero = [&](int32_t hero) { s.host.SetPointer(0, 0), s.host.HeroView(hero, 0, 0, false), s.host.SetPointer(0, 0); };
        w.lookAtTavern = [&] {
            int hero = -1;
            s.host.SetPointer(0, 0), ui::screens::RunTavern(s.world, true, hero, true), s.host.SetPointer(0, 0);
            ran = true;
        };
        w.shown = [&](ui::screens::SodSpCanvas& canvas, ui::Window& window, bool withButtons) {
            if (withButtons) return ran = true, false;
            return mine.push_back(OurWindow(canvas, window)), true;
        };
        const bool on = ui::screens::SodSpDialogsOn(held);
        const auto answer = on ? ui::screens::SodSpObjectDialog(w, looked) : ui::screens::SodSpDialogResult::kOriginal;
        if (answer == ui::screens::SodSpDialogResult::kNotReproduced || s.Refused()) {
            ++refused, ++refusedTypes[h3::content::Raw(type)];
            continue;
        }
        // A seer's reward of negative luck: the mod takes the byte without its sign (0x10022619) and reads the picture's
        // frame 253..255 + 3 behind the table (0x10039d29). Where the table lies at the end of the memory that faults and
        // the mod shows no window: nothing to compare with.
        constexpr int32_t kLuckReward = 4, kNegativeByte = 0x80;
        const h3::map::SeerHut* hut = type == T::SeerHut ? &o.seerHuts[cell.setup % kRecords] : nullptr;
        if (hut && hut->rewardType == kLuckReward && hut->reward >= kNegativeByte && theirs.empty() && mine.size() == 1) {
            ++faulted;
            continue;
        }
        ++cases, off += !on, buttons += ran, windows += int(mine.size());
        if (on) ++perKind[h3::content::Raw(type)];
        const bool original = answer == ui::screens::SodSpDialogResult::kOriginal;
        originals += original;
        std::string d;
        if (original != (result == 1)) d = "goes on to the original " + std::to_string(result) + "/" + std::to_string(original);
        else if (theirs.size() != mine.size()) d = "windows " + std::to_string(theirs.size()) + "/" + std::to_string(mine.size());
        for (size_t i = 0; i < mine.size() && d.empty(); ++i) {
            d = Difference(theirs[i], mine[i]);
            static const bool all = std::getenv("H3_PICTURE_ALL") != nullptr;
            if (d.empty() && !all) continue;
            const std::string file = std::string(name) + "_" + std::to_string(h3::content::Raw(type)) + "_" + std::to_string(c) + "_" + std::to_string(i);
            Save(file + "_mod.png", theirs[i]), Save(file + "_our.png", mine[i]);
            if (!d.empty()) d += " [" + file + "]";
        }
        s.refCalls.erase(std::remove_if(s.refCalls.begin(), s.refCalls.end(),
                                        [](const std::string& call) { return call == "videoPause" || call == "videoResume"; }),
                         s.refCalls.end());
        std::memcpy(s.st.refWm + 0x38, &s.st.wm->dialogReturn, 4);  // nobody reads it
        if (d.empty()) d = ran ? s.Compare() : s.CompareCalls();
        boxes += int(s.refDialogs.size()), views += int(s.refCalls.size());
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " type " + std::to_string(h3::content::Raw(type)) + ": " + d);
    }
    protocol = protocolBefore;
    std::printf("%s, %s: %d objects of %d types (%d not reproduced), %d windows, %d with buttons, %d messages, %d heroes, %d switched off, %d to the original; %d differ\n",
                name, hdpicture::StandName().c_str(), cases, int(perKind.size()), refused, windows, buttons, boxes, views, off, originals, bad);
    if (faulted) std::printf("  %d of a seer's negative luck: the mod's read behind the frame table faulted\n", faulted);
    for (const auto& [kind, count] : refusedTypes) std::printf("  type %d: %d not reproduced\n", kind, count);
    CHECK_EQ(bad, 0);
    CHECK_EQ(int(perKind.size()), int(types.size()));
    CHECK(cases > n * 9 / 10);
}
}  // namespace

TEST(HdPicture_SodSpDialogContents) {
    Run("SodSpDialogContents",
        {T::Artifact, T::Resource, T::SpellScroll, T::Campfire, T::Corpse, T::Flotsam, T::LeanTo, T::MysticalGarden, T::SeaChest,
         T::ShipwreckSurvivor, T::TreasureChest, T::Wagon, T::WarriorsTomb, T::WaterWheel, T::Windmill, T::CreatureBank,
         T::DerelictShip, T::DragonUtopia, T::Crypt, T::Shipwreck},
        160);
}

TEST(HdPicture_SodSpDialogPlaces) {
    Run("SodSpDialogPlaces",
        {T::BlackMarket, T::University, T::CreatureGenerator1, T::CreatureGenerator4, T::Mine, T::Monster, T::Pyramid, T::Sign,
         T::OceanBottle, T::RefugeeCamp, T::Scholar, T::ShrineOfMagicIncantation, T::ShrineOfMagicGesture,
         T::ShrineOfMagicThought, T::TreeOfKnowledge, T::WitchHut, T::Hero, T::Prison},
        200);
}

TEST(HdPicture_SodSpDialogMonsters) { Run("SodSpDialogMonsters", {T::Monster}, 2400); }

TEST(HdPicture_SodSpDialogQuests) { Run("SodSpDialogQuests", {T::SeerHut, T::QuestGuard}, 1600); }

TEST(HdPicture_SodSpDialogTowns) { Run("SodSpDialogTowns", {T::Town}, 2400); }

TEST(HdPicture_SodSpDialogTavern) { Run("SodSpDialogTavern", {T::Tavern}, 240); }

TEST(HdPicture_SodSpDialogBoxes) { Run("SodSpDialogBoxes", {T::PandorasBox, T::Event}, 1200); }
