#include "app/graphics_model.h"

#include <algorithm>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_ini.h"
#include "h3/ui/layout.h"

namespace app {

namespace {
using h3::content::CoreGameText;
constexpr int kDisplayModes = 2;
constexpr int kShownStep = 10;  // thousandths: two decimals are enough to read
constexpr const char* kDisplayNames[kDisplayModes] = {"graphics.display.window", "graphics.display.full"};
// kListedFilters' names
constexpr const char* kFilterNames[kListedFilterCount] = {"graphics.smoothing.nearest", "graphics.smoothing.sharp",
                                                          "graphics.smoothing.soft", "graphics.smoothing.hdmod",
                                                          "graphics.smoothing.drawn"};
}  // namespace

std::string FilterName(OutputFilter f) { return CoreGameText(kFilterNames[ListedFilterIndex(f)]); }

GraphicsModel::GraphicsModel(const OutputSettings& current, const Desktop& desktop, bool gpu)
    : current_(current), wanted_(current), desktop_(desktop), sizes_(WindowSizes(desktop.room, current.window)), gpu_(gpu) {}

std::vector<h3::ui::mods::GraphicsRow> GraphicsModel::Rows() {
    std::vector<h3::ui::mods::GraphicsRow> rows(kRows);
    const auto text = [&](Row r, const char* label, const std::string& hint) {
        rows[r].label = CoreGameText(label);
        rows[r].hint = CoreGameText(hint.c_str());
    };
    const auto grey = [&](Row r, const char* why) {  // what it does, then why it cannot be changed now
        rows[r].enabled = false;
        rows[r].hint += "\n" + CoreGameText(why);
    };
    const auto choice = [&](Row r, const std::string& name) {
        rows[r].choices.push_back(CoreGameText(name.c_str()));
        rows[r].choiceHints.push_back(CoreGameText((name + ".hint").c_str()));
    };
    const bool full = wanted_.Fullscreen(), gdi = wanted_.mode == OutputMode::kGdi;
    const Size shown = wanted_.Shown(desktop_.monitor), game = wanted_.Game(desktop_.monitor);

    text(kRenderer, "graphics.renderer", "graphics.renderer.hint");
    choice(kRenderer, "graphics.renderer.gdi");
    choice(kRenderer, "graphics.renderer.d3d11");
    rows[kRenderer].chosen = int(wanted_.mode);
    if (!gpu_ && gdi) grey(kRenderer, "graphics.renderer.none");

    text(kDisplay, "graphics.display", std::string(kDisplayNames[int(wanted_.display)]) + ".hint");
    for (const char* name : kDisplayNames) choice(kDisplay, name);
    rows[kDisplay].chosen = int(wanted_.display);

    text(kSize, "graphics.size", "graphics.size.hint");
    for (const Size& s : sizes_) rows[kSize].choices.push_back(SizeText(s));
    rows[kSize].chosen =
        int(std::max<std::ptrdiff_t>(0, std::find(sizes_.begin(), sizes_.end(), wanted_.window) - sizes_.begin()));
    rows[kSize].enter = CoreGameText("graphics.size.enter");
    rows[kSize].enterPrompt = CoreGameText("graphics.size.enter.prompt", {{"size", SizeText(LargestSize())}});
    if (full) {
        grey(kSize, "graphics.size.full");
        rows[kSize].shown = SizeText(shown);
    }

    const ScaleRange range = ScalesFor(shown);
    const int scale = std::max(range.least, std::min(wanted_.Scale(), range.most));
    text(kScale, "graphics.scale", "graphics.scale.hint");
    rows[kScale].hint += " " + CoreGameText("graphics.scale.game", {{"size", SizeText(game)}});
    if (full)
        rows[kScale].hint += " " + CoreGameText("graphics.scale.recommended",
                                                {{"scale", ScaleText(RecommendedScale(desktop_.monitor, desktop_.dpi))}});
    rows[kScale].states = (range.most - range.least) / kScaleStep + 1;
    rows[kScale].chosen = (scale - range.least + kScaleStep / 2) / kScaleStep;
    rows[kScale].shown = ScaleText((scale + kShownStep / 2) / kShownStep * kShownStep);
    if (rows[kScale].states == 1) {
        grey(kScale, "graphics.scale.none");
        rows[kScale].shown = ScaleText(range.least);
    }

    text(kSmoothing, "graphics.smoothing", "graphics.smoothing.hint");
    for (const char* name : kFilterNames) choice(kSmoothing, name);
    rows[kSmoothing].chosen = ListedFilterIndex(wanted_.filter);
    if (IsHdFilter(wanted_.filter) && gdi) rows[kSmoothing].hint = CoreGameText("graphics.smoothing.gdi");
    if (game == shown) grey(kSmoothing, "graphics.smoothing.none");  // one pixel to one pixel

    text(kColour, "graphics.colour", "graphics.colour.hint");
    rows[kColour].chosen = wanted_.deep;
    text(kPointer, "graphics.pointer", "graphics.pointer.hint");
    rows[kPointer].chosen = wanted_.systemCursor;
    text(kFades, "graphics.fades", "graphics.fades.hint");
    rows[kFades].chosen = wanted_.darkTransitions;
    if (!h3::ui::ScreenLayout::Fades(game.w, game.h)) grey(kFades, "graphics.fades.large");
    text(kVsync, "graphics.vsync", "graphics.vsync.hint");
    rows[kVsync].chosen = wanted_.vsync;
    if (gdi) grey(kVsync, "graphics.vsync.gdi");
    text(kFps, "graphics.fps", "graphics.fps.hint");
    rows[kFps].chosen = wanted_.fps;
    return rows;
}

void GraphicsModel::KeepScaleInRange() {
    const ScaleRange r = ScalesFor(wanted_.Shown(desktop_.monitor));
    wanted_.Scale() = std::max(r.least, std::min(wanted_.Scale(), r.most));
}

void GraphicsModel::Choose(int row, int choice) {
    switch (row) {
    case kRenderer: wanted_.mode = choice != 0 && gpu_ ? OutputMode::kD3D11 : OutputMode::kGdi; break;
    case kDisplay:
        if (choice >= 0 && choice < kDisplayModes) wanted_.display = DisplayMode(choice);
        break;
    case kSize:
        if (choice < 0 || size_t(choice) >= sizes_.size()) break;
        wanted_.window = sizes_[size_t(choice)];
        KeepScaleInRange();
        break;
    case kScale: {
        const h3::ui::mods::GraphicsRow now = Rows()[kScale];
        if (choice < 0 || choice >= now.states || choice == now.chosen) break;  // a scale between two steps stays
        wanted_.Scale() = ScalesFor(wanted_.Shown(desktop_.monitor)).least + choice * kScaleStep;
        break;
    }
    case kSmoothing:
        if (choice >= 0 && choice < kListedFilterCount && choice != ListedFilterIndex(wanted_.filter))
            wanted_.filter = kListedFilters[choice];
        break;
    case kColour: wanted_.deep = choice != 0; break;
    case kPointer: wanted_.systemCursor = choice != 0; break;
    case kFades: wanted_.darkTransitions = choice != 0; break;
    case kVsync: wanted_.vsync = choice != 0; break;
    case kFps: wanted_.fps = choice != 0; break;
    default: break;
    }
}

// The largest window that fits the monitor.
Size GraphicsModel::LargestSize() const {
    using h3::ui::ScreenLayout;
    return {std::max(desktop_.room.w, ScreenLayout::kBaseW), std::max(desktop_.room.h, ScreenLayout::kBaseH)};
}

bool GraphicsModel::Enter(int row, const std::string& text, std::string& error) {
    const Size most = LargestSize();
    Size s;
    if (row != kSize || !ReadTypedSize(text, s) || s.w < h3::ui::ScreenLayout::kBaseW || s.h < h3::ui::ScreenLayout::kBaseH || s.w > most.w || s.h > most.h) {
        error = CoreGameText("graphics.size.enter.bad", {{"size", SizeText(most)}});
        return false;
    }
    ListSize(s);
    wanted_.window = s;
    KeepScaleInRange();
    return true;
}

void GraphicsModel::ListSize(Size s) {
    if (std::find(sizes_.begin(), sizes_.end(), s) != sizes_.end()) return;
    const auto smaller = [](Size a, Size b) { return a.w != b.w ? a.w < b.w : a.h < b.h; };
    sizes_.insert(std::upper_bound(sizes_.begin(), sizes_.end(), s, smaller), s);
}

bool GraphicsModel::TakeOutside(const OutputSettings& now) {
    if (now == current_) return false;
    StoreChanges(current_, now, wanted_);
    current_ = now;
    ListSize(wanted_.window);
    return true;
}

bool ReadTypedSize(const std::string& text, Size& out) {
    constexpr size_t kMostDigits = 5;
    std::vector<std::string> numbers;
    bool inside = false;
    for (const char c : text) {
        const bool digit = c >= '0' && c <= '9';
        if (digit && !inside) numbers.emplace_back();
        if (digit) numbers.back() += c;
        inside = digit;
    }
    if (numbers.size() != 2 || numbers[0].size() > kMostDigits || numbers[1].size() > kMostDigits) return false;
    out = {std::stoi(numbers[0]), std::stoi(numbers[1])};
    return true;
}

void GraphicsModel::Defaults() {
    wanted_ = RecommendedOutput(desktop_, gpu_);
    if (std::find(sizes_.begin(), sizes_.end(), wanted_.window) == sizes_.end()) sizes_ = WindowSizes(desktop_.room, wanted_.window);
}

bool AskToKeep(const OutputSettings& before, const OutputSettings& after) {
    return before.display != after.display || before.Scale() != after.Scale() ||
           (!after.Fullscreen() && before.window != after.window);
}

std::vector<std::pair<std::string, std::string>> CarryOldRows(const h3::mod::IniFile& mods, OutputArgs& ini) {
    std::vector<std::pair<std::string, std::string>> taken;
    const auto* hd = mods.Find(std::string("Mod.") + h3::mod::kHdGroupId);
    const std::string* on = hd ? hd->Find("Enabled") : nullptr;
    if (!on || *on != "1") return taken;  // the rows did nothing while HD Mod's group was off
    if (const std::string* v = hd->Find("resolution"); v && ini.resolution.empty() && ini.windowSize.empty()) {
        Size size;  // "r1024x768"
        if (v->compare(0, 1, "r") == 0 && ParseSize(v->substr(1), size)) {
            ini.resolution = SizeText(size);
            taken.push_back({"Resolution", ini.resolution});
        }
    }
    if (const std::string* v = hd->Find("trueColour"); v && ini.colorDepth.empty() && (*v == "1" || *v == "0")) {
        ini.colorDepth = *v == "1" ? "32" : "16";
        taken.push_back({"ColorDepth", ini.colorDepth});
    }
    return taken;
}

}  // namespace app
