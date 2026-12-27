#include "app/replay/holding.h"

#include <algorithm>
#include <functional>
#include <sstream>

namespace app::replay {

static int CountOf(const std::map<int32_t, int>& things, int32_t id) {
    const auto at = things.find(id);
    return at == things.end() ? 0 : at->second;
}
// By creature: its stacks, the largest first.
static std::map<int32_t, std::vector<int32_t>> StacksOf(const Holding& h) {
    std::map<int32_t, std::vector<int32_t>> all;
    for (const auto& [type, count] : h.slots)
        if (type >= 0) all[type].push_back(count);
    for (auto& [type, counts] : all) std::sort(counts.begin(), counts.end(), std::greater<>());
    return all;
}
template <class Key>
static std::map<Key, int> Change(const std::map<Key, int>& was, const std::map<Key, int>& is) {
    std::map<Key, int> change = is;
    for (const auto& [id, count] : was) change[id] -= count;
    std::erase_if(change, [](const auto& c) { return !c.second; });
    return change;
}

Order OrderOf(const Holding& was, const Holding& is, const ArtifactSets& sets) {
    Order out;
    const auto before = StacksOf(was), now = StacksOf(is);
    const auto split = [&](int32_t type) {
        const auto old = before.find(type), one = now.find(type);
        return old == before.end() || one == now.end() || old->second != one->second;
    };
    for (const auto& [type, counts] : now) {
        bool moved = false;
        for (size_t k = 0; k < was.slots.size() && k < is.slots.size(); ++k) moved |= is.slots[k].first == type && was.slots[k] != is.slots[k];
        if (split(type) || moved) out.stacks.push_back({type, counts});
    }
    const std::map<int32_t, int> held = Change(was.artifacts, is.artifacts);
    for (const auto& [id, count] : held)
        if (sets.count(id)) (count > 0 ? out.assembled : out.takenApart).push_back(id);
    std::map<int32_t, int> worn;
    for (const int32_t id : is.worn)
        if (id >= 0) ++worn[id];
    for (const int32_t id : was.worn)
        if (id >= 0) --worn[id];
    for (const auto& [id, count] : worn)  // what was got, given or made is told so
        if (count && !held.count(id)) (count > 0 ? out.putOn : out.takenOff).push_back(id);
    out.formation = was.formation ^ is.formation;
    return out;
}

std::vector<Entry::Got> PassedOver(const Holding& oneWas, const Holding& oneIs, const Holding& otherWas, const Holding& otherIs, const ArtifactSets& sets) {
    std::vector<Entry::Got> got, given;
    // What the one has more and the other less, or the other way round: that went over.
    const auto pass = [&](int what, const std::map<int32_t, int>& a, const std::map<int32_t, int>& b) {
        for (const auto& [id, count] : a) {
            const int other = CountOf(b, id);
            if ((count > 0) == (other > 0) || !other) continue;
            const int passed = std::min(std::abs(count), std::abs(other));
            (count > 0 ? got : given).push_back({what, id, count > 0 ? passed : -passed});
        }
    };
    const auto army = [](const Holding& h) {
        std::map<int32_t, int> all;
        for (const auto& [type, count] : h.slots)
            if (type >= 0) all[type] += count;
        return all;
    };
    pass(Entry::kTroops, Change(army(oneWas), army(oneIs)), Change(army(otherWas), army(otherIs)));

    // One put together (or taken apart) meanwhile is compared by its parts.
    std::map<int32_t, int> a0 = oneWas.artifacts, a1 = oneIs.artifacts, b0 = otherWas.artifacts, b1 = otherIs.artifacts;
    for (const auto& [whole, parts] : sets) {
        const int made = CountOf(a1, whole) + CountOf(b1, whole) - CountOf(a0, whole) - CountOf(b0, whole);
        for (auto* const h : {made > 0 ? &a1 : &a0, made > 0 ? &b1 : &b0})
            for (int k = made && CountOf(*h, whole) ? 1 : 0; k > 0; --k) {
                --(*h)[whole];
                for (const int32_t part : parts) ++(*h)[part];
            }
    }
    pass(Entry::kArtifact, Change(a0, a1), Change(b0, b1));
    const auto learned = [](const std::vector<int>& was, const std::vector<int>& is, std::vector<Entry::Got>& to, int count) {
        for (const int spell : is)
            if (std::find(was.begin(), was.end(), spell) == was.end()) to.push_back({Entry::kSpell, spell, count});
    };
    learned(oneWas.spells, oneIs.spells, got, 1), learned(otherWas.spells, otherIs.spells, given, -1);
    got.insert(got.end(), given.begin(), given.end());
    return got;
}

std::string HoldingLine(const Holding& h) {
    std::ostringstream f;
    f << h.formation << " " << h.slots.size();
    for (const auto& [type, count] : h.slots) f << " " << type << " " << count;
    f << " " << h.worn.size();
    for (const int32_t id : h.worn) f << " " << id;
    f << " " << h.artifacts.size();
    for (const auto& [id, count] : h.artifacts) f << " " << id << " " << count;
    f << " " << h.spells.size();
    for (const int spell : h.spells) f << " " << spell;
    return f.str();
}

bool ReadHolding(const std::string& line, Holding& h) {
    std::istringstream f(line);
    size_t n = 0;
    h = {};
    f >> h.formation >> n;
    for (std::pair<int32_t, int32_t> s; n > 0 && f >> s.first >> s.second; --n) h.slots.push_back(s);
    if (f >> n)
        for (int32_t id = 0; n > 0 && f >> id; --n) h.worn.push_back(id);
    if (f >> n)
        for (std::pair<int32_t, int> a; n > 0 && f >> a.first >> a.second; --n) h.artifacts.insert(a);
    if (f >> n)
        for (int spell = 0; n > 0 && f >> spell; --n) h.spells.push_back(spell);
    return bool(f);
}

}  // namespace app::replay
