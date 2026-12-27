// See trace_file.h.
#include "replay/trace_file.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <set>
#include <sstream>

#include "h3/combat/battle_stack.h"

namespace replay {
namespace {

using oracle::TraceEvent;
using oracle::TracePart;

template <class T>
void Put(std::ofstream& f, T v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); }
void PutText(std::ofstream& f, const std::string& s) {
    Put(f, uint32_t(s.size()));
    f.write(s.data(), std::streamsize(s.size()));
}

struct Read {
    TraceEvent e;
    uint32_t draws = 0;
};
class TraceReader {
public:
    explicit TraceReader(const std::string& path) : in_(path, std::ios::binary) {}
    bool Good() const { return bool(in_); }
    bool Next(Read& out) {
        out = {};
        uint32_t n = 0;
        if (!Text(out.e.label) || !Get(out.draws) || !Get(n)) return false;
        for (uint32_t i = 0; i < n; ++i) {
            TracePart p;
            uint8_t fresh = 0;
            if (!Text(p.key) || !Get(fresh)) return false;
            std::string& last = last_[p.key];
            if (fresh && !Text(last)) return false;
            p.bytes = last;
            out.e.parts.push_back(std::move(p));
        }
        return true;
    }

private:
    template <class T>
    bool Get(T& v) { return bool(in_.read(reinterpret_cast<char*>(&v), sizeof v)); }
    bool Text(std::string& s) {
        uint32_t n = 0;
        if (!Get(n) || n > 1u << 28) return false;
        s.resize(n);
        return bool(in_.read(s.data(), std::streamsize(n)));
    }
    std::ifstream in_;
    std::map<std::string, std::string> last_;
};

// The stack's record (army, 0x548 bytes) by its fields: what is not listed is in kNotCompared.
struct Field {
    const char* name;
    uint32_t at, size, count;
};
constexpr Field kFields[] = {
    {"attacked already", 0x00, 1, 1}, {"+4", 0x04, 4, 1}, {"state", 0x08, 4, 1}, {"shows its count", 0x0c, 1, 1}, {"target side", 0x10, 4, 1}, {"target stack", 0x14, 4, 1},
    {"+18", 0x18, 4, 1}, {"fire shield shown", 0x20, 1, 1}, {"+21", 0x21, 1, 1}, {"+24", 0x24, 4, 1}, {"clone", 0x28, 4, 1},
    {"clone's rounds", 0x2c, 4, 1}, {"+30", 0x30, 1, 2}, {"creature", 0x34, 4, 1}, {"cell", 0x38, 4, 1}, {"faces", 0x44, 4, 1}, {"count", 0x4c, 4, 1},
    {"previous count", 0x50, 4, 1}, {"dead for good", 0x54, 4, 1}, {"top creature's lost health", 0x58, 4, 1}, {"army slot", 0x5c, 4, 1}, {"count at the start", 0x60, 4, 1},
    {"speed at the start", 0x64, 4, 1}, {"+68", 0x68, 4, 1}, {"basic hit points", 0x6c, 4, 1}, {"lucky", 0x70, 4, 1}, {"creature's town", 0x74, 4, 1},
    {"creature's level", 0x78, 4, 1}, {"flags", 0x84, 4, 1}, {"creature's cost", 0x94, 4, 7}, {"fight value", 0xb0, 4, 1}, {"computer's value", 0xb4, 4, 1}, {"growth", 0xb8, 4, 2},
    {"hit points", 0xc0, 4, 1}, {"speed", 0xc4, 4, 1}, {"attack", 0xc8, 4, 1}, {"defence", 0xcc, 4, 1}, {"least damage", 0xd0, 4, 1}, {"most damage", 0xd4, 4, 1},
    {"shots", 0xd8, 4, 1}, {"spells left", 0xdc, 4, 1}, {"numbers on the map", 0xe0, 4, 2}, {"fire shield to apply", 0xe8, 1, 1}, {"has losses", 0xe9, 1, 1}, {"dead", 0xea, 1, 1},
    {"spell to apply", 0xec, 4, 1}, {"hit by this attack", 0xf0, 1, 1}, {"side", 0xf4, 4, 1}, {"place in the side", 0xf8, 4, 1}, {"offset on the screen", 0x100, 4, 2},
    {"order of moves", 0x190, 4, 1}, {"active spells", 0x194, 4, 1}, {"spell's rounds", 0x198, 4, 81}, {"spell's level", 0x2dc, 4, 81}, {"retaliations", 0x454, 4, 1}, {"bless", 0x458, 4, 1},
    {"curse", 0x45c, 4, 1}, {"anti-magic", 0x460, 4, 1}, {"bloodlust", 0x464, 4, 1}, {"precision", 0x468, 4, 1}, {"weakness", 0x46c, 4, 1}, {"stone skin", 0x470, 4, 1},
    {"defending bonus", 0x474, 4, 1}, {"prayer", 0x478, 4, 1}, {"mirth", 0x47c, 4, 1}, {"sorrow", 0x480, 4, 1}, {"fortune", 0x484, 4, 1}, {"misfortune", 0x488, 4, 1},
    {"slayer", 0x48c, 4, 1}, {"cells ridden", 0x490, 4, 1}, {"counterstrike", 0x494, 4, 1}, {"frenzy", 0x498, 4, 1}, {"blindness", 0x49c, 4, 1}, {"fire shield", 0x4a0, 4, 1},
    {"hit points' factor", 0x4a4, 4, 1}, {"protection", 0x4a8, 4, 4}, {"shield", 0x4b8, 4, 1}, {"air shield", 0x4bc, 4, 1}, {"blinded", 0x4c0, 1, 1}, {"paralyzed", 0x4c1, 1, 1},
    {"forgetfulness", 0x4c4, 4, 1}, {"slow", 0x4c8, 4, 1}, {"haste", 0x4cc, 4, 1}, {"disease's attack", 0x4d0, 4, 1}, {"disease's defence", 0x4d4, 4, 1}, {"native terrain", 0x4d8, 1, 1},
    {"faerie dragon's spell", 0x4e0, 4, 1}, {"magic mirror", 0x4e4, 4, 1}, {"morale", 0x4e8, 4, 1}, {"luck", 0x4ec, 4, 1}, {"turn done", 0x4f0, 1, 1},
    {"computer's expected damage", 0x534, 4, 1}, {"computer's target's value", 0x53c, 4, 1}, {"computer's distance", 0x540, 4, 1}, {"computer's targets", 0x544, 4, 1}};

uint32_t Value(const std::string& s, uint32_t at, uint32_t size) {
    uint32_t v = 0;
    if (at + size <= s.size()) std::memcpy(&v, s.data() + at, size);
    return v;
}

std::vector<std::pair<std::string, std::string>> Lines(const std::string& s) {
    std::vector<std::pair<std::string, std::string>> out;
    std::istringstream in(s);
    for (std::string line; std::getline(in, line);) {
        const size_t eq = line.find('=');
        out.push_back({line.substr(0, eq), eq == std::string::npos ? "" : line.substr(eq + 1)});
    }
    return out;
}

bool IsStack(const std::string& key) { return key.rfind("stack ", 0) == 0; }
bool OfBattle(const std::string& label) { return label == "end of the battle" || label.rfind("action", 0) == 0 || label == "after" || label.rfind("damage", 0) == 0; }

// "stack 1:0 spell's level 41 3/0" -> "stack spell's level".
std::string FieldOf(const std::string& d) {
    std::string t;
    std::istringstream in(d);
    for (std::string w; in >> w;)
        if (!std::isdigit(static_cast<unsigned char>(w[0])) && w[0] != '-') t += (t.empty() ? "" : " ") + w;
    return t;
}
// What army::initialize / initClean and a battle without walls do not set, so an earlier battle's value may stand there: how strong a
// spell's effect is (read only while the spell lasts, and its rounds are always compared), the computer's scratch values, the walls.
// Morale, luck, counts, health, shots, retaliations are not among them: a difference there is one, whatever the battle before left.
bool MayBeLeft(const std::string& field) {
    static const std::set<std::string> kLeft = {
        "stack +4", "stack +68", "stack bless", "stack curse", "stack magic mirror", "stack protection", "stack bloodlust", "stack precision", "stack weakness", "stack stone skin", "stack prayer",
        "stack mirth", "stack faerie dragon's spell", "stack sorrow", "stack fortune", "stack misfortune", "stack slayer", "stack frenzy", "stack blindness", "stack fire shield",
        "stack shield", "stack air shield", "stack forgetfulness", "stack slow", "stack haste", "stack spell's level", "stack hit by this attack",
        "stack order of moves", "stack computer's expected damage", "stack computer's target's value", "stack computer's distance",
        "stack computer's targets", "walls drawbridge", "walls wall levels"};
    return kLeft.count(field) != 0;
}
// The days left without a town (SavePlayer's byte 0x17) follow a claimed or lost town, or a battle, at once in the original and
// at the end of the player's command in ours (re/notes/paragon-replay.md): "player 1 word 5 03ff3f07/03ff3fff".
bool KnownDifference(const std::string& d) {
    const size_t at = d.find(" word 5 ");
    if (d.rfind("player ", 0) != 0 || at == std::string::npos) return false;
    const std::string v = d.substr(at + 8);
    return v.size() == 17 && v.compare(0, 6, v, 9, 6) == 0;
}
const std::string* Find(const TraceEvent& e, const std::string& key) {
    for (const TracePart& p : e.parts)
        if (p.key == key) return &p.bytes;
    return nullptr;
}
std::vector<std::string> EventDifferences(const TraceEvent& a, const TraceEvent& b) {
    std::vector<std::string> out;
    for (const TracePart& p : a.parts) {
        const std::string* q = Find(b, p.key);
        if (!q) out.push_back(p.key + " is not there in ours");
        else if (p.bytes != *q)
            for (std::string& d : PartDifferences(p.key, p.bytes, *q)) out.push_back(std::move(d));
    }
    for (const TracePart& q : b.parts)
        if (!Find(a, q.key)) out.push_back(q.key + " is there in ours only");
    return out;
}

}  // namespace

void TraceWriter::Write(const TraceEvent& e, uint32_t draws) {
    PutText(out_, e.label);
    Put(out_, draws);
    Put(out_, uint32_t(e.parts.size()));
    for (const TracePart& p : e.parts) {
        PutText(out_, p.key);
        const auto [it, added] = last_.try_emplace(p.key);
        const bool fresh = added || it->second != p.bytes;
        Put(out_, uint8_t(fresh));
        if (fresh) PutText(out_, it->second = p.bytes);
    }
    out_.flush();
}

std::vector<std::string> PartDifferences(const std::string& key, const std::string& a, const std::string& b) {
    std::vector<std::string> out;
    if (IsStack(key)) {
        for (const Field& f : kFields)
            for (uint32_t i = 0; i < f.count; ++i) {
                const uint32_t at = f.at + i * f.size, u = Value(a, at, f.size), v = Value(b, at, f.size);
                if (u == v) continue;
                out.push_back(key + " " + f.name + (f.count > 1 ? " " + std::to_string(i) : "") + " " + std::to_string(int32_t(u)) + "/" + std::to_string(int32_t(v)));
            }
        return out;
    }
    const auto u = Lines(a), v = Lines(b);
    std::map<std::string, std::string> other(v.begin(), v.end());
    for (const auto& [name, value] : u) {
        const auto it = other.find(name);
        if (it == other.end()) {
            out.push_back(key + " " + name + " " + value + "/-");
            continue;
        }
        if (it->second != value) out.push_back(key + " " + name + " " + value + "/" + it->second);
        other.erase(it);
    }
    for (const auto& [name, value] : other) out.push_back(key + " " + name + " -/" + value);
    return out;
}

bool CompareTraces(const std::string& a, const std::string& b, size_t most, TraceCounts& n) {
    TraceReader x(a), y(b);
    if (!x.Good() || !y.Good()) return false;
    std::vector<Read> p, q;  // what is read ahead
    const auto fill = [](TraceReader& r, std::vector<Read>& list, size_t want) {
        Read e;
        while (list.size() < want && r.Next(e)) list.push_back(std::move(e));
        return list.size() >= want;
    };
    std::map<std::string, std::string> before;  // the original's parts when the last battle ended: its combatManager is never cleared
    std::set<std::string> known;  // a difference is told when it appears, not again while it stays
    std::map<std::string, std::string> last_;
    std::set<std::string> shown;    // the parts seen in this battle
    std::set<std::string> allowed;  // left by the battle before, there at the part's first sight; gone for good once a value changes
    size_t said = 0;
    int32_t round = 0;
    bool inBattle = false;
    std::string where = "the map", action;
    uint32_t last = 0;
    const auto say = [&](const std::string& line) {
        if (said++ < most) std::printf("    %s\n", line.c_str());
        else if (said == most + 1) std::printf("    ... more in %s\n", where.c_str());
    };
    for (;;) {
        const bool u = fill(x, p, 1), v = fill(y, q, 1);
        if (!u && !v) break;
        if (u && v && p[0].e.label == q[0].e.label) {
            const TraceEvent& e = p[0].e;
            const bool battle = OfBattle(e.label);
            if (e.label.rfind("action", 0) == 0) {
                const int32_t r = std::atoi(e.label.c_str() + std::strlen("action round "));
                if (!inBattle || r < round) {
                    ++n.battles, said = 0, inBattle = true, last = p[0].draws;
                    where = "battle " + std::to_string(n.battles);
                    known.clear(), shown.clear(), allowed.clear();
                    before = last_;
                }
                round = r;
                ++n.actions;
                action = e.label.substr(std::strlen("action "));
            } else if (!battle && inBattle) {
                inBattle = false, where = "the map", said = 0, action.clear();
                known.clear();
            }
            if (battle && inBattle) n.battleDraws += p[0].draws - last;
            last = p[0].draws;
            n.blows += e.label.rfind("damage", 0) == 0;
            n.steps += e.label.rfind("step", 0) == 0;
            n.visits += e.label.rfind("visit", 0) == 0;
            n.levels += e.label.rfind("level", 0) == 0;
            if (!e.parts.empty()) {
                std::set<std::string> now;
                bool first = true;
                const auto differences = EventDifferences(e, q[0].e);
                if (battle)
                    for (const TracePart& part : q[0].e.parts) {
                        if (!shown.insert(part.key).second) continue;
                        const auto it = before.find(part.key);
                        if (it != before.end())
                            for (std::string& d : PartDifferences(part.key, it->second, part.bytes))
                                if (MayBeLeft(FieldOf(d))) allowed.insert(std::move(d));
                    }
                for (const std::string& d : differences) {
                    now.insert(d);
                    if (known.count(d)) continue;
                    if (KnownDifference(d)) {
                        ++n.known;
                        continue;
                    }
                    if (allowed.count(d)) {  // the original's value is the one the battle before left there, ours starts with none
                        n.left.insert(FieldOf(d));
                        continue;
                    }
                    if (n.first.empty()) n.first = where + ", " + (battle ? action + ": " : e.label + ": ") + d;
                    if (first) say(where + (battle ? ", " + action + (e.label == "after" ? ", after it:" : ", before it:") : ", " + e.label + ":")), ++n.different;
                    first = false;
                    say("    " + d);
                }
                for (auto it = allowed.begin(); battle && it != allowed.end();) it = now.count(*it) ? std::next(it) : allowed.erase(it);
                known = std::move(now);
                if (battle)
                    for (const TracePart& part : e.parts) last_[part.key] = part.bytes;
            }
            p.erase(p.begin()), q.erase(q.begin());
            continue;
        }
        // Another event: told, then the next place where both agree again.
        ++n.different;
        if (n.first.empty())
            n.first = where + (action.empty() ? "" : ", " + action) + ": \"" + (u ? p[0].e.label : "the end") + "\" / \"" + (v ? q[0].e.label : "the end") + "\"";
        say(where + (action.empty() ? "" : ", " + action) + ": \"" + (u ? p[0].e.label : "the end") + "\" / \"" + (v ? q[0].e.label : "the end") + "\"");
        if (!u || !v) break;
        constexpr size_t kAhead = 60;
        fill(x, p, kAhead), fill(y, q, kAhead);
        size_t best = size_t(-1), i0 = 0, j0 = 0;
        for (size_t i = 0; i < p.size(); ++i)
            for (size_t j = 0; j < q.size(); ++j)
                if (i + j < best && p[i].e.label == q[j].e.label && p[i].e.label != "after") best = i + j, i0 = i, j0 = j;
        if (best == size_t(-1)) {
            say(where + ": the two do not come together again");
            break;
        }
        p.erase(p.begin(), p.begin() + ptrdiff_t(i0)), q.erase(q.begin(), q.begin() + ptrdiff_t(j0));
    }
    return true;
}

bool TestTrace(const std::string& a, size_t& changed, std::vector<std::string>& unseen) {
    TraceReader x(a);
    if (!x.Good()) return false;
    // The last event of each kind and, over all of them, each part that ever had something to say.
    std::map<std::string, TracePart> parts;
    for (Read e; x.Next(e);)
        for (TracePart& p : e.e.parts) {
            const std::string kind = p.key.substr(0, p.key.find_last_of(' '));
            TracePart& kept = parts[kind];
            if (kept.key.empty() || p.bytes.size() >= kept.bytes.size()) kept = std::move(p);
        }
    const auto test = [&](const TracePart& p, const std::string& wrong, const std::string& name) {
        ++changed;
        const auto lines = PartDifferences(p.key, p.bytes, wrong);
        if (lines.size() != 1 || lines[0].find(name) == std::string::npos) unseen.push_back(p.key + ": " + name);
    };
    for (const auto& [kind, p] : parts) {
        if (IsStack(p.key)) {
            for (const Field& f : kFields) {
                std::string w = p.bytes;
                if (f.at < w.size()) w[f.at] = char(w[f.at] + 1);
                test(p, w, f.name);
            }
            continue;
        }
        size_t at = 0;
        for (const auto& [name, value] : Lines(p.bytes)) {
            std::string w = p.bytes;
            const size_t end = at + name.size() + 1 + value.size();
            w.insert(end, "1");
            test(p, w, name);
            at = end + 1;
        }
    }
    return true;
}

}  // namespace replay
