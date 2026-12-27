#include "h3/core/refusal.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace h3::refusal {

namespace {
// One thread runs a battle; the notes are a diagnostic, so plain globals are enough.
Site g_first;
int g_count = 0;
std::map<std::pair<const char*, int>, int>* g_sites = nullptr;
ClearHook g_clearHook = nullptr;

constexpr const char* kSeparators = "/\\";  // __FILE__ has either
constexpr size_t kShownParts = 3;           // "h3/combat/cast_spell.cpp", "ui/combat/combat_screen.cpp"

bool Separator(char c) { return c != 0 && std::strchr(kSeparators, c) != nullptr; }

// The file's last kShownParts path parts and the line.
std::string Shown(const char* p, int line) {
    std::vector<const char*> cuts;
    for (const char* q = p; *q; ++q)
        if (Separator(*q)) cuts.push_back(q);
    const char* shown = cuts.size() >= kShownParts ? cuts[cuts.size() - kShownParts] + 1 : p;
    return std::string(shown) + ":" + std::to_string(line);
}
}  // namespace

void Note(const char* file, int line) {
    if (g_count++ == 0) g_first = {file, line};
    if (!g_sites) g_sites = new std::map<std::pair<const char*, int>, int>;
    ++(*g_sites)[{file, line}];
}

void NoteWhat(const std::string& what) {
    static std::set<std::string>* texts = new std::set<std::string>;
    Note(texts->insert(what).first->c_str(), 0);
}

void SetClearHook(ClearHook hook) { g_clearHook = hook; }

void Clear() {
    if (g_clearHook) g_clearHook(g_count > 0);
    g_first = {};
    g_count = 0;
}

int Count() { return g_count; }

Site First() { return g_first; }

bool FirstInUi() {
    if (!g_first.file) return false;
    // A path part "ui": "ui" at the start or after a separator, followed by a separator.
    constexpr const char* kUi = "ui";
    const size_t n = std::strlen(kUi);
    for (const char* q = g_first.file; *q; ++q)
        if (std::strncmp(q, kUi, n) == 0 && Separator(q[n]) && (q == g_first.file || Separator(q[-1]))) return true;
    return false;
}

std::string FirstText() { return g_first.file ? Shown(g_first.file, g_first.line) : std::string(); }

std::string SitesText(int limit) {
    if (!g_sites) return {};
    std::vector<std::pair<int, std::string>> v;
    for (const auto& [site, n] : *g_sites) v.push_back({n, Shown(site.first, site.second)});
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::string out;
    for (size_t k = 0; k < v.size() && int(k) < limit; ++k) out += v[k].second + " " + std::to_string(v[k].first) + "\n";
    return out;
}

void ResetSites() {
    if (g_sites) g_sites->clear();
}

}  // namespace h3::refusal
