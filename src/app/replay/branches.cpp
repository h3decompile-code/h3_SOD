// The ends of a recording's tree and what goes with each: an attempt that was given up is such an end.
#include <algorithm>
#include <map>
#include <set>

#include "app/replay/store.h"

namespace app::replay {

namespace {
constexpr uint64_t kHeader = 44;  // a block's (re/notes/replay-format.md)

std::set<uint32_t> StepsOf(const Store& s, const std::vector<uint32_t>& saves, uint32_t tip) {
    std::set<uint32_t> steps{0};
    std::vector<uint32_t> way;
    for (const uint32_t id : saves)
        if (const Block* b = s.Find(id); b && s.Way(b->after, way)) steps.insert(way.begin(), way.end());
    if (tip && s.Way(tip, way)) steps.insert(way.begin(), way.end());
    return steps;
}

std::vector<uint32_t> Ids(const std::vector<SaveMark>& saves) {
    std::vector<uint32_t> ids;
    for (const SaveMark& m : saves) ids.push_back(m.id);
    return ids;
}

// A save whose steps another one's way, or what is played, goes through.
bool IsEnd(const Store& s, const SaveMark& save, const std::vector<SaveMark>& all) {
    if (!save.after) return false;  // the start is every way's
    std::vector<uint32_t> way;
    return std::none_of(all.begin(), all.end(), [&](const SaveMark& o) {
        return o.after != save.after && s.Way(o.after, way) && std::find(way.begin(), way.end(), save.after) != way.end();
    });
}

bool GoesOnFrom(const Store& s, const SaveMark& save, uint32_t tip) {
    std::vector<uint32_t> way;
    return tip && s.Way(tip, way) && std::find(way.begin(), way.end(), save.after) != way.end();
}
}  // namespace

uint64_t FreedBy(const Store& s, const std::vector<uint32_t>& kept, uint32_t tip) {
    const std::set<uint32_t> steps = StepsOf(s, kept, tip), passed = Passed(s, steps), saves(kept.begin(), kept.end());
    uint64_t freed = 0;
    for (const Block& b : s.Blocks())
        if (!steps.count(b.type == BlockType::kSteps ? b.id : b.after) || (b.type == BlockType::kSave && !saves.count(b.id) && !passed.count(b.after))) freed += kHeader + b.packed;
    return freed;
}

std::vector<Branch> Branches(const Store& s, uint32_t tip) {
    std::vector<Branch> list;
    const std::vector<SaveMark> all = s.Saves();
    const uint64_t loose = FreedBy(s, Ids(all), tip);
    for (const SaveMark& m : all) {
        if (!IsEnd(s, m, all)) continue;
        Branch b;
        b.save = m;
        std::vector<uint32_t> way;
        if (s.Way(m.after, way))
            for (const uint32_t id : way) b.steps += s.Find(id)->steps;
        std::vector<uint32_t> others = Ids(all);
        others.erase(std::find(others.begin(), others.end(), m.id));
        b.own = FreedBy(s, others, tip) - loose;
        b.current = GoesOnFrom(s, m, tip);
        list.push_back(std::move(b));
    }
    return list;
}

bool Without(const Store& s, const std::vector<uint32_t>& branches, uint32_t tip, std::vector<uint32_t>& left, std::string* error) {
    std::vector<SaveMark> all = s.Saves();
    left.clear();
    // The outermost first: an end taken away can make another one.
    for (size_t gone = 0; gone < branches.size();) {
        const auto next = std::find_if(all.begin(), all.end(), [&](const SaveMark& m) {
            return std::find(branches.begin(), branches.end(), m.id) != branches.end() && IsEnd(s, m, all) && !GoesOnFrom(s, m, tip);
        });
        if (next == all.end()) {
            for (const uint32_t id : branches)
                if (const bool there = std::any_of(all.begin(), all.end(), [&](const SaveMark& m) { return m.id == id; }); error && (there || !s.Find(id)))
                    *error = std::to_string(id);
            return false;
        }
        all.erase(next), ++gone;
    }
    left = Ids(all);
    return true;
}

}  // namespace app::replay
