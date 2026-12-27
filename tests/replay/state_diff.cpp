// See state_diff.h.
#include "replay/state_diff.h"
#include "replay/trace_file.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "difftest/e2e_stand.h"
#include "h3/combat/battle_stack.h"
#include "h3/save/save_game.h"
#include "h3/save/save_read.h"
#include "h3/save/sodsp_save.h"

namespace replay {
namespace {

using namespace h3::save;

// type_point's bits: x 0..9, y 16..25, z 26..29; the others are what the memory held.
constexpr uint32_t kPointBits = 0x3fff03ffu;

constexpr size_t kPuzzleGuess = 0x39;  // playerData::m_puzzleGuess

void MaskWord(uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    v &= kPointBits;
    std::memcpy(p, &v, 4);
}

void Normalise(SaveGameState& s) {
    for (auto& h : s.heroes) {
        h.mixedPosition &= kPointBits;
        if (h.destX == -1) h.destZ = 0;  // a target lost: the word is what the stack held (re/notes/q4-adv-ai.md, AI-01)
    }
    for (PlayerRecord& p : s.players) MaskWord(p.raw.data() + kPuzzleGuess);
    DropNoState(s);  // our side's bytes have none of it
    s.sodSpCounts = {};  // the mods' blocks after the game's data: not in the original's memory where the game is read
    s.hdTail = {};
    for (uint32_t& v : s.extras.boatPositionBits) v = 0;
    // A place in the boats' list that never held a boat: the original leaves what its stack held in the other fields.
    for (h3::map::Boat& b : s.map.objects.boats) {
        if (b.active || b.obscuring || b.x != 0xffff || b.y != 0xffff || b.z != 0xffff) continue;
        const uint8_t index = b.index;
        b = h3::map::Boat{};
        b.index = index;
    }
    for (auto& e : s.extras.questTails) e.f44 = e.f44 == 0xffffffffu ? e.f44 : e.f44 & kPointBits;
    const auto points = [](std::vector<uint32_t>& list) {
        for (uint32_t& v : list) v &= kPointBits;
    };
    for (auto& l : s.monolithsTwoWay) points(l);
    for (auto& l : s.monolithsOneWay) points(l);
    points(s.whirlpools);
    points(s.gates.positions);
    for (int32_t& v : s.gates.exits)
        if (v != -1) v = int32_t(uint32_t(v) & kPointBits);
    for (size_t off = 0; off < 0x2d0 && off < sizeof s.mapInfo.raw; ++off)
        if (e2etest::UndefinedHeaderByte(off)) s.mapInfo.raw[off] = 0;
    for (EventRecord& e : s.records)
        switch (e.type) {
        case kRecordMoveHero:
        case kRecordTeleport:
            MaskWord(e.raw.data() + 0x0c);
            MaskWord(e.raw.data() + 0x12);
            break;
        case kRecordHideBoat:
        case kRecordShowBoat:
            MaskWord(e.raw.data() + 0x18);
            MaskWord(e.raw.data() + 0x1c);
            if ((e.raw[0x1c] | (e.raw[0x1d] & 3) << 8) == 0x3ff) {  // a new boat: "before" is what the stack held
                e.raw[0x0d] = 0;
                std::memset(e.raw.data() + 0x10, 0, 8);
            }
            break;
        case kRecordErase: MaskWord(e.raw.data() + 0x08); break;
        case kRecordShowHero:
            MaskWord(e.raw.data() + 0x10);
            MaskWord(e.raw.data() + 0x14);
            break;
        default: break;
        }
    // The buffers of empty lists: the allocation's history, no state.
    SaveExtras& x = s.extras;
    x.blackMarketsBuffer = x.whirlpoolsBuffer = x.gatePositionsBuffer = x.gateExitsBuffer = x.universitiesBuffer = false;
    x.monolithsTwoWayBuffer = {};
    x.monolithsOneWayBuffer = {};
    for (CreatureBank& b : s.creatureBanks) b.hasBuffer = false;
}

bool Read(const std::vector<uint8_t>& d, SaveGameState& s, std::string& why) {
    size_t used = 0;
    if (ReadSavedGame(d.data(), d.size(), SaveDialect::Plain, s, &used, &why) == 0) return true;
    std::string second;
    s = SaveGameState{};
    if (ReadSavedGame(d.data(), d.size(), SaveDialect::HdSodSp, s, &used, &second) == 0) return true;
    why += "; " + second;
    return false;
}

int RecordPlayer(const EventRecord& r) { return r.type == kRecordShroud ? int(r.shroud.player) : int(r.raw[4]); }

class Bytes : public SaveFile {
public:
    std::vector<uint8_t> data;
    int32_t Write(const void* p, int32_t len) override {
        if (p && len > 0) data.insert(data.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + len);
        return len;
    }
};
template <class F>
std::vector<uint8_t> Written(F f) {
    Bytes b;
    f(b);
    return std::move(b.data);
}

// "+1a: 03/04 +2c..2f: ..." of two records of one length.
std::string Ranges(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t most = 6) {
    std::string out;
    char t[64];
    if (a.size() != b.size()) {
        std::snprintf(t, sizeof t, " length %zu/%zu", a.size(), b.size());
        out += t;
    }
    const size_t n = std::min(a.size(), b.size());
    size_t shown = 0, bytes = 0;
    for (size_t i = 0; i < n; ++i) bytes += a[i] != b[i];
    for (size_t i = 0; i < n && shown < most; ++i) {
        if (a[i] == b[i]) continue;
        size_t e = i + 1;
        while (e < n && e < i + 4 && a[e] != b[e]) ++e;
        std::snprintf(t, sizeof t, " +%zx:", i);
        out += t;
        for (size_t k = i; k < e; ++k) std::snprintf(t, sizeof t, "%02x", a[k]), out += t;
        out += "/";
        for (size_t k = i; k < e; ++k) std::snprintf(t, sizeof t, "%02x", b[k]), out += t;
        i = e;
        ++shown;
    }
    if (bytes) out += " (" + std::to_string(bytes) + " bytes)";
    return out;
}

// SaveHero's bytes by their fields.
struct HeroPart { const char* name; size_t size, element; };
std::vector<HeroPart> HeroParts(const h3::game::HeroState& h) {
    using namespace h3::game;
    return {{"object under", 20, 1}, {"sex, own biography", 2, 1}, {"biography", 4 + h.biography.size(), 1},
        {"owner .. +0x90", 19, 1}, {"destination", 10, 1}, {"+0x3f", 2, 2}, {"max movement", 4, 4}, {"movement", 4, 4},
        {"experience", 4, 4}, {"skill count", 4, 4}, {"spell points", 2, 2}, {"level", 2, 2}, {"+0x41", 2, 2},
        {"visited objects", 40, 4}, {"+0x7f", 16, 4}, {"flags", 4, 4}, {"army types", 28, 4}, {"army counts", 28, 4},
        {"name", 13, 1}, {"skill", kSecondarySkillCount, 1}, {"skill place", kSecondarySkillCount, 1},
        {"primary skill", kPrimarySkillCount, 1}, {"learned spell", kHeroSpellCount, 1}, {"spell", kHeroSpellCount, 1},
        {"artifact", kArtifactSlotCount * 8, 8}, {"backpack", kBackpackSize * 8, 8}, {"blocked slot", 15, 1},
        {"sleeping", 1, 1}, {"visited towns", 6, 1}};
}
// The field at `at`, with the index in it: " (backpack 4)".
std::string HeroField(const h3::game::HeroState& h, size_t at) {
    for (const HeroPart& f : HeroParts(h)) {
        if (at < f.size) return " (" + std::string(f.name) + " " + std::to_string(at / f.element) + ")";
        at -= f.size;
    }
    return "";
}
std::string HeroFields(const h3::game::HeroState& h, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    std::string out, last;
    if (a.size() != b.size()) return out;
    for (size_t i = 0; i < a.size() && out.size() < 200; ++i)
        if (a[i] != b[i]) {
            const std::string f = HeroField(h, i);
            if (f != last) out += f;
            last = f;
        }
    return out;
}

}  // namespace

std::vector<std::string> GameDifferences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t most, bool anyCurrentPlayer) {
    SaveGameState x, y;
    std::string why;
    if (!Read(a, x, why)) return {"the original's state does not read: " + why};
    if (!Read(b, y, why)) return {"our state does not read: " + why};
    Normalise(x);
    Normalise(y);
    if (anyCurrentPlayer) y.currentPlayer = x.currentPlayer;
    std::vector<std::string> out;
    const auto add = [&](const std::string& line) {
        if (out.size() < most) out.push_back(line);
    };
    // The lists' records first: each one that differs, with its bytes; what else differs is named by its category.
    for (size_t p = 0; p < x.players.size(); ++p) {
        const auto u = Written([&](SaveFile& f) { SavePlayer(f, x.players[p]); }), v = Written([&](SaveFile& f) { SavePlayer(f, y.players[p]); });
        if (u != v) add("player " + std::to_string(p) + Ranges(u, v));
    }
    for (size_t i = 0; i < std::min(x.towns.size(), y.towns.size()); ++i) {
        const auto u = Written([&](SaveFile& f) { SaveTown(f, x.towns[i]); }), v = Written([&](SaveFile& f) { SaveTown(f, y.towns[i]); });
        if (u != v) add("town " + std::to_string(i) + Ranges(u, v));
    }
    for (size_t i = 0; i < std::min(x.heroes.size(), y.heroes.size()); ++i) {
        const auto u = Written([&](SaveFile& f) { SaveHero(f, x.heroes[i]); }), v = Written([&](SaveFile& f) { SaveHero(f, y.heroes[i]); });
        if (u != v) add("hero " + std::to_string(i) + Ranges(u, v) + HeroFields(x.heroes[i], u, v));
    }
    if (x.towns.size() == y.towns.size()) y.towns = x.towns;
    if (x.heroes.size() == y.heroes.size()) y.heroes = x.heroes;
    y.players = x.players;
    auto &bx = x.map.objects.boats, &by = y.map.objects.boats;
    for (size_t i = 0; i < bx.size() && bx.size() == by.size(); ++i) {
        const auto one = [](const h3::map::Boat& boat) {
            return "active " + std::to_string(boat.active) + " owner " + std::to_string(boat.owner) + " hero " + std::to_string(boat.hero) + " occupied " +
                   std::to_string(boat.unknown24) + " at " + std::to_string(boat.x) + "," + std::to_string(boat.y) + "," + std::to_string(boat.z) + " obscuring " +
                   std::to_string(boat.obscuring) + " p " + std::to_string(boat.px) + "," + std::to_string(boat.py) + "," + std::to_string(boat.pz) + " under " +
                   std::to_string(boat.cellObjectType) + " " + std::to_string(boat.cellEntrance) + " " + std::to_string(boat.cellSetup);
        };
        if (one(bx[i]) != one(by[i])) add("boat " + std::to_string(i) + ": " + one(bx[i]) + " / " + one(by[i]));
        by[i] = bx[i];
    }
    if (x.rumour.text != y.rumour.text) add("rumour: \"" + x.rumour.text + "\" / \"" + y.rumour.text + "\""), y.rumour = x.rumour;
    size_t cells = 0;
    const auto &m = x.map.body.cells, &n = y.map.body.cells;
    const int32_t size = x.map.body.size;
    for (size_t i = 0; i < std::min(m.size(), n.size()); ++i) {
        if (m[i].setup == n[i].setup && m[i].flags == n[i].flags && m[i].objectType == n[i].objectType &&
            m[i].objectSubtype == n[i].objectSubtype && m[i].drawnObject == n[i].drawnObject && m[i].draws.size() == n[i].draws.size())
            continue;
        if (cells++ < 8 && size > 0) {
            char t[200];
            std::snprintf(t, sizeof t, "cell %d,%d,%d: setup %08x/%08x flags %x/%x type %d/%d subtype %d/%d draws %zu/%zu",
                          int(i % size_t(size)), int(i / size_t(size) % size_t(size)), int(i / size_t(size) / size_t(size)),
                          unsigned(m[i].setup), unsigned(n[i].setup), unsigned(m[i].flags), unsigned(n[i].flags), int(m[i].objectType),
                          int(n[i].objectType), int(m[i].objectSubtype), int(n[i].objectSubtype), m[i].draws.size(), n[i].draws.size());
            add(t);
        }
    }
    if (cells) add("cells that differ: " + std::to_string(cells));
    if (m.size() == n.size()) y.map.body.cells = x.map.body.cells;
    size_t vision = 0;
    for (size_t i = 0; i < std::min(x.map.body.tileVision.size(), y.map.body.tileVision.size()); ++i)
        vision += x.map.body.tileVision[i] != y.map.body.tileVision[i];
    if (vision) add("vision: " + std::to_string(vision) + " cells"), y.map.body.tileVision = x.map.body.tileVision;
    if (x.records.size() != y.records.size()) {
        const auto types = [](const std::vector<EventRecord>& list) {  // each record's type and player
            std::string t;
            for (size_t i = 0; i < list.size() && i < 24; ++i) {
                t += " " + std::to_string(list[i].type) + "p" + std::to_string(RecordPlayer(list[i]));
                if (list[i].type != kRecordShroud) continue;
                const auto& cells = list[i].shroud.entries;
                t += "[" + std::to_string(cells.size()) + " cells";
                if (!cells.empty()) t += " from " + std::to_string(cells[0].x & 0x3ff) + "," + std::to_string(cells[0].yz & 0x3ff) + "," +
                                         std::to_string(cells[0].yz >> 10 & 15) + " " + std::to_string(cells[0].before) + ">" + std::to_string(cells[0].after);
                t += "]";
            }
            return t;
        };
        add("records: " + std::to_string(x.records.size()) + " / " + std::to_string(y.records.size()) + " (types:" + types(x.records) + " /" +
            types(y.records) + ")");
        y.records = x.records;
    }
    const std::string rest = e2etest::FirstDifference(x, y);
    if (!rest.empty()) add(rest);
    return out;
}

std::vector<std::string> EventRecordRuns(const std::vector<uint8_t>& state) {
    SaveGameState s;
    std::string why;
    if (!Read(state, s, why)) return {"unreadable: " + why};
    std::vector<std::string> out;
    for (size_t i = 0, first = 0; i < s.records.size(); ++i)
        if (i + 1 == s.records.size() || RecordPlayer(s.records[i + 1]) != RecordPlayer(s.records[i])) {
            std::string line = "player " + std::to_string(RecordPlayer(s.records[i])) + ": " + std::to_string(i + 1 - first) + " records, types";
            for (size_t k = first; k <= i && k < first + 40; ++k) line += " " + std::to_string(s.records[k].type);
            out.push_back(line);
            first = i + 1;
        }
    // A boat record keeps a pointer into the boats' list: after the list has grown the original reads freed memory there.
    out.push_back("boats: " + std::to_string(s.map.objects.boats.size()));
    for (size_t i = 0; i < s.records.size(); ++i)
        if (s.records[i].type == kRecordShowBoat || s.records[i].type == kRecordHideBoat)
            out.push_back("    record " + std::to_string(i) + " (type " + std::to_string(s.records[i].type) + ") of boat " + std::to_string(s.records[i].boat));
    return out;
}

namespace {

// What a player owns, thing by thing in words: what is compared with the player's next save. The bytes that only a session
// has (visited marks, records, screens) are left out.
struct Thing {
    std::string name, value;
};
std::vector<Thing> Things(const SaveGameState& s, int player) {
    std::vector<Thing> out;
    constexpr size_t kResources = 0x9c;
    const auto army = [](const int32_t* types, const int32_t* counts) {
        std::string t;
        for (int i = 0; i < 7; ++i)
            if (types[i] >= 0) t += " " + std::to_string(counts[i]) + "x" + std::to_string(types[i]);
        return t.empty() ? " none" : t;
    };
    {
        std::string t;
        for (size_t i = 0; i < 7; ++i) {
            int32_t v;
            std::memcpy(&v, s.players[size_t(player)].raw.data() + kResources + 4 * i, 4);
            t += " " + std::to_string(v);
        }
        out.push_back({"resources", t});
    }
    for (size_t i = 0; i < s.heroes.size(); ++i) {
        const auto& h = s.heroes[i];
        if (h.owner != player) continue;
        const std::string name = "hero " + std::to_string(i);
        const uint32_t at = h.mixedPosition;
        out.push_back({name + " place", " " + std::to_string(at & 0x3ff) + "," + std::to_string(at >> 16 & 0x3ff) + "," + std::to_string(at >> 26 & 15)});
        out.push_back({name + " army", army(h.armyTypes, h.armyCounts)});
        std::string skills = " level " + std::to_string(h.level) + " experience " + std::to_string(h.experience) + " primary";
        for (int8_t v : h.primarySkill) skills += " " + std::to_string(v);
        out.push_back({name + " growth", skills});
    }
    for (size_t i = 0; i < s.towns.size(); ++i) {
        const auto& t = s.towns[i];
        if (t.owner != player) continue;
        const std::string name = "town " + std::to_string(i);
        out.push_back({name + " garrison", army(t.garrisonTypes, t.garrisonCounts)});
        char b[40];
        std::snprintf(b, sizeof b, " %016llx", static_cast<unsigned long long>(t.built));
        out.push_back({name + " buildings", b});
        std::string left;
        for (int16_t v : t.recruits) left += " " + std::to_string(v);
        out.push_back({name + " recruits", left});
    }
    return out;
}
const std::string* ValueOf(const std::vector<Thing>& list, const std::string& name) {
    for (const Thing& t : list)
        if (t.name == name) return &t.value;
    return nullptr;
}
int DayOf(const SaveGameState& s) { return (int(s.date.month) - 1) * 28 + (int(s.date.week) - 1) * 7 + int(s.date.day); }

}  // namespace

std::vector<std::string> NightAgainstSave(const std::vector<uint8_t>& evening, const std::vector<uint8_t>& original,
                                          const std::vector<uint8_t>& ours, const std::vector<uint8_t>& next, size_t most, std::string* why) {
    SaveGameState s[4];
    const std::vector<uint8_t>* bytes[4] = {&evening, &original, &ours, &next};
    static const char* const kNames[4] = {"the evening", "the original's morning", "our morning", "the next save"};
    for (int i = 0; i < 4; ++i) {
        std::string error;
        if (!Read(*bytes[i], s[i], error)) {
            *why = std::string(kNames[i]) + " does not read: " + error;
            return {};
        }
    }
    if (DayOf(s[3]) != DayOf(s[0]) + 1 || DayOf(s[1]) != DayOf(s[3]) || DayOf(s[2]) != DayOf(s[3])) {
        *why = "the days do not follow: " + std::to_string(DayOf(s[0])) + ", mornings " + std::to_string(DayOf(s[1])) + " and " +
               std::to_string(DayOf(s[2])) + ", the next save " + std::to_string(DayOf(s[3]));
        return {};
    }
    std::vector<std::string> out;
    constexpr size_t kHuman = 0xe2;
    for (int p = 0; p < 8; ++p) {
        if (s[0].players[size_t(p)].raw[kHuman]) continue;
        std::vector<Thing> t[4];
        std::vector<std::string> names;
        for (int i = 0; i < 4; ++i) {
            t[i] = Things(s[i], p);
            for (const Thing& x : t[i])
                if (std::find(names.begin(), names.end(), x.name) == names.end()) names.push_back(x.name);
        }
        size_t moved = 0, off[2] = {}, unlike = 0;
        std::vector<std::string> lines;
        for (const std::string& name : names) {
            const std::string* v[4];
            for (int i = 0; i < 4; ++i) v[i] = ValueOf(t[i], name);
            const auto same = [&](int i, int k) { return v[i] && v[k] ? *v[i] == *v[k] : v[i] == v[k]; };
            moved += !same(0, 3);
            off[0] += !same(1, 3), off[1] += !same(2, 3), unlike += !same(1, 2);
            if (same(1, 3) && same(2, 3)) continue;
            const auto text = [&](int i) { return v[i] ? *v[i] : std::string(" -"); };
            lines.push_back("    " + name + ": save" + text(3) + (same(1, 2) ? " | both" + text(1) : " | original" + text(1) + " | ours" + text(2)));
        }
        if (names.size() <= 1 && !moved && !off[0] && !off[1]) continue;  // owns nothing
        out.push_back("player " + std::to_string(p) + ": " + std::to_string(names.size()) + " things, " + std::to_string(moved) +
                      " changed in the save's night; unlike the save: original " + std::to_string(off[0]) + ", ours " + std::to_string(off[1]) +
                      "; original unlike ours: " + std::to_string(unlike));
        for (size_t i = 0; i < lines.size() && i < most; ++i) out.push_back(lines[i]);
        if (lines.size() > most) out.push_back("    ... " + std::to_string(lines.size() - most) + " more");
    }
    return out;
}

namespace {
// "name at=value" lines of a record's bytes, `element` bytes to a value.
std::string Values(const std::string& name, const uint8_t* p, size_t size, size_t element) {
    std::string t;
    char b[24];
    for (size_t at = 0; at < size; at += element) {
        t += name + " " + std::to_string(at / element) + "=";
        for (size_t k = 0; k < element && at + k < size; ++k) std::snprintf(b, sizeof b, "%02x", p[at + k]), t += b;
        t += "\n";
    }
    return t;
}
}  // namespace

std::vector<oracle::TracePart> GameParts(const std::vector<uint8_t>& state) {
    std::vector<oracle::TracePart> out;
    SaveGameState s;
    std::string why;
    if (!Read(state, s, why)) return {{"state", "does not read=" + why + "\n"}};
    Normalise(s);
    constexpr size_t kResources = 0x9c, kResourceCount = 7;
    for (size_t p = 0; p < s.players.size(); ++p) {
        const auto b = Written([&](SaveFile& f) { SavePlayer(f, s.players[p]); });
        std::string t;
        for (size_t i = 0; i < kResourceCount; ++i) {
            int32_t v;
            std::memcpy(&v, s.players[p].raw.data() + kResources + 4 * i, 4);
            t += "resource " + std::to_string(i) + "=" + std::to_string(v) + "\n";
        }
        out.push_back({"player " + std::to_string(p), t + Values("word", b.data(), b.size(), 4)});
    }
    for (size_t i = 0; i < s.heroes.size(); ++i) {
        const auto b = Written([&](SaveFile& f) { SaveHero(f, s.heroes[i]); });
        std::string t;
        size_t at = 0;
        for (const HeroPart& f : HeroParts(s.heroes[i])) {
            if (at + f.size > b.size()) break;
            t += Values(f.name, b.data() + at, f.size, f.element);
            at += f.size;
        }
        out.push_back({"map hero " + std::to_string(i), t + Values("rest", b.data() + at, b.size() - at, 4)});
    }
    for (size_t i = 0; i < s.towns.size(); ++i) {
        const auto b = Written([&](SaveFile& f) { SaveTown(f, s.towns[i]); });
        out.push_back({"town " + std::to_string(i), Values("word", b.data(), b.size(), 4)});
    }
    const auto& cells = s.map.body.cells;
    const size_t size = s.map.body.size > 0 ? size_t(s.map.body.size) : 1;
    for (size_t row = 0; row * size < cells.size(); ++row) {
        std::string t;
        for (size_t x = 0; x < size && row * size + x < cells.size(); ++x) {
            const auto& c = cells[row * size + x];
            char b[96];
            std::snprintf(b, sizeof b, "%zu=setup %x flags %x object %d %d drawn %zu\n", x, unsigned(c.setup), unsigned(c.flags), int(c.objectType), int(c.objectSubtype), c.draws.size());
            t += b;
        }
        out.push_back({"cells of row " + std::to_string(row / size) + "," + std::to_string(row % size), t});
    }
    return out;
}

std::vector<std::string> BattleDifferences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t most) {
    static const char* const kHead[] = {"round", "current side", "current stack", "active side", "stacks 0", "stacks 1", "cast 0", "cast 1"};
    std::vector<std::string> out;
    const size_t head = sizeof kHead / sizeof *kHead;
    if (a.size() < 4 * head || b.size() < 4 * head) return {"no battle on one side"};
    int32_t counts[2] = {};
    for (size_t i = 0; i < head; ++i) {
        int32_t u, v;
        std::memcpy(&u, &a[4 * i], 4);
        std::memcpy(&v, &b[4 * i], 4);
        if (i == 4 || i == 5) counts[i - 4] = u;
        if (u != v) out.push_back(std::string(kHead[i]) + " " + std::to_string(u) + "/" + std::to_string(v));
    }
    if (a.size() != b.size()) return out;
    const size_t record = h3::combat::kBattleStackSize;
    for (size_t at = 4 * head, i = 0; at + record <= a.size(); at += record, ++i) {
        std::vector<uint8_t> u(a.begin() + ptrdiff_t(at), a.begin() + ptrdiff_t(at + record)),
            v(b.begin() + ptrdiff_t(at), b.begin() + ptrdiff_t(at + record));
        for (std::vector<uint8_t>* r : {&u, &v}) {
            std::fill(r->begin() + 0x3c, r->begin() + 0x44, uint8_t(0));  // the animation shown and its frame
            // The creature record's text and resource pointers.
            std::fill(r->begin() + 0x7c, r->begin() + 0x84, uint8_t(0));
            std::fill(r->begin() + 0x88, r->begin() + 0x94, uint8_t(0));
        }
        if (u == v || out.size() >= most) continue;
        const bool second = int32_t(i) >= counts[0];
        out.push_back("stack " + std::to_string(second) + ":" + std::to_string(second ? int32_t(i) - counts[0] : int32_t(i)) + Ranges(u, v));
    }
    return out;
}

}  // namespace replay
