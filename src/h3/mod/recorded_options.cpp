#include "h3/mod/recorded_options.h"

#include <algorithm>

#include "h3/mod/builtin_options.h"

namespace h3::mod {

namespace {

std::string KeyOf(const std::string& line) { return line.substr(0, line.find('=')); }

bool Names(const std::vector<std::string>& lines, const std::string& key) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return KeyOf(l) == key; });
}

}  // namespace

bool KnowsOurMod(const std::vector<std::string>& lines) { return lines.empty() || Names(lines, kOursGroupId); }

std::vector<std::string> RecordedChangesNow(std::vector<std::string> lines, bool knowsOurMod) {
    for (const auto& [before, now] : MovedOptions()) {
        const auto old = std::find_if(lines.begin(), lines.end(), [&, id = &before](const std::string& l) { return KeyOf(l) == *id; });
        const bool there = Names(lines, now);  // both: played on by a version that has it at its new place
        // A group switched off took its options with it, whatever is written of them.
        const bool off = !knowsOurMod && std::find(lines.begin(), lines.end(), before.substr(0, before.find('.')) + "=off") != lines.end();
        const std::string value = off ? "=0" : old != lines.end() ? old->substr(before.size()) : "";
        if (old != lines.end()) lines.erase(old);
        if (!there && !value.empty()) lines.push_back(now + value);
    }
    return lines;
}

std::vector<std::string> RecordedOptionsNow(std::vector<std::string> lines) {
    if (lines.empty()) return lines;  // nothing said
    const bool known = KnowsOurMod(lines);
    lines = RecordedChangesNow(std::move(lines), known);
    if (std::find(lines.begin(), lines.end(), std::string(kOursGroupId) + "=off") != lines.end()) return lines;
    // First, as its options can be set only then.
    if (!known) lines.insert(lines.begin(), std::string(kOursGroupId) + "=on");
    for (const BuiltinRow& r : BuiltinRows())
        if (const std::string id = std::string(r.group) + "." + r.key; r.ours && !Names(lines, id)) lines.push_back(id + "=0");
    return lines;
}

}  // namespace h3::mod
