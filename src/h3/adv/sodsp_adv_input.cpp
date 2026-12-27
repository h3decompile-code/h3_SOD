#include "h3/adv/sodsp_adv_input.h"

#include "h3/adv/sodsp_find.h"

#include <cstdio>
#include <cstring>

namespace h3::adv {

namespace {
constexpr int kKeyF9 = 0x43, kKeyF = 0x21, kKeyDigit1 = 0x02, kKeyDigit0 = 0x0b, kKeyF12 = 0x58;
constexpr int kDaysInWeek = 7, kWeeksInMonth = 4;
}  // namespace

std::string SodSpQuickSaves::Next(const std::string& defaultPrefix, int month, int week, int day) {
    const int index = day - 1 + (week - 1 + (month - 1) * kWeeksInMonth) * kDaysInWeek;
    if (index < 0 || index >= kDays) return {};
    uint16_t& number = (prefix_.empty() ? defaultNumbers_ : ownNumbers_)[size_t(index)];
    constexpr size_t kDateText = 48;
    char date[kDateText];
    std::snprintf(date, sizeof date, "_%d_%d_%d_%03d", month, week, day, int(int16_t(number)));
    ++number;
    return (prefix_.empty() ? defaultPrefix : prefix_) + date;
}

void SodSpQuickSaves::SetPrefix(const std::string& prefix) {
    if (prefix == prefix_) return;
    ownNumbers_.fill(0);
    prefix_ = prefix;
}

bool SodSpQuickSaves::Strip(std::string& name) {
    const size_t before = name.size();
    std::string kept;
    for (const char c : name)
        if (!std::strchr("\"*./<>?\\|", c)) kept += c;
    name = kept;
    return name.size() != before;
}

std::optional<int> SodSpKeyBefore(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    if (host.IsMultiplayer()) return std::nullopt;
    constexpr int kDone = 0;
    if (msg.qualifier == 0 && SodSpBrowseKey(s, w, host, msg.codeX)) return kDone;
    if (msg.codeX == kKeyF && msg.qualifier == ui::kModControl) SodSpFindOnMap(s, w, host);
    if (msg.codeX == kKeyF12 && (msg.qualifier == 0 || msg.qualifier == ui::kModControl))
        host.SodSpOptions(msg.qualifier == ui::kModControl);
    if (msg.codeX != kKeyF9) return std::nullopt;
    switch (msg.qualifier) {
    case 0: host.SodSpQuickSave(); return std::nullopt;
    case ui::kModControl: host.SodSpNameQuickSaves(); return std::nullopt;
    case ui::kModShift:  // the L key without its question
        host.SodSpQuickLoad();
        s.exitFlag = true;
        s.gameCommand = kGameCommandLoadGame;
        return ui::kConsume;
    default: return std::nullopt;
    }
}

void SodSpKeyAfter(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int key) {
    if (key < kKeyDigit1 || key > kKeyDigit0) return;
    const int32_t id = w.game->players[size_t(w.currentPlayer & 7)].currentHero;
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return;
    game::HeroState& h = w.game->heroes[size_t(id)];
    h.maxMovement = host.HdMobility(id);
    s.seedingValid = 0;
    if (h.destX != -1) host.ShowRoute(1, 1, 1);
}

namespace {
std::array<int32_t, 2 * game::kArmySlotCount> ArmyOf(const game::HeroState& h) {
    std::array<int32_t, 2 * game::kArmySlotCount> a{};
    for (size_t i = 0; i < size_t(game::kArmySlotCount); ++i) {
        a[i] = h.armyTypes[i];
        a[i + size_t(game::kArmySlotCount)] = h.armyCounts[i];
    }
    return a;
}
}  // namespace

SodSpPanelSelect::SodSpPanelSelect(const AdvInputState& s, const AdvInputWorld& w, const ui::Message& msg) {
    constexpr int32_t kHeroPanel = 3, kPanelFirst = 0x7db, kPanelLast = 0x7e7;
    constexpr int kAltShift = ui::kModAlt | ui::kModShift, kShiftOrControl = ui::kModShift | ui::kModControl;
    if (!mod::SodSpLoaded() || s.bottomViewType != kHeroPanel || msg.codeY < kPanelFirst || msg.codeY > kPanelLast ||
        w.localPlayer != w.currentPlayer)
        return;
    const int32_t id = w.game->players[size_t(w.localPlayer & 7)].currentHero;
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return;
    hero_ = &w.game->heroes[size_t(id)];
    army_ = ArmyOf(*hero_);
    if ((msg.qualifier & kAltShift) == kAltShift || !(msg.qualifier & kShiftOrControl)) return;
    // The panel shows the army without its empty places: the widget is the n-th stack's.
    const int stack = (msg.codeY - kPanelFirst) / 2;
    int seen = 0;
    for (size_t i = 0; i < size_t(game::kArmySlotCount); ++i) {
        if (hero_->armyTypes[i] == -1 || seen++ != stack) continue;
        eats_ = stack + 1 < game::kArmySlotCount && hero_->armyCounts[i] < 1;
        break;
    }
}

void SodSpPanelSelect::After(AdvInputState& s, AdvInputHost& host) const {
    if (!hero_ || ArmyOf(*hero_) != army_) return;
    s.seedingValid = 0;
    if (hero_->destX != -1) host.ShowRoute(1, 1, 1);
}

}  // namespace h3::adv
