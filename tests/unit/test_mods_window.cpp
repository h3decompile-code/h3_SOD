// The Mods window's layout (h3/ui/mods/mods_window.cpp) with the game's own fonts and with HD Mod's (Rus.Fonts), over every mod, sub-page and scroll
// position, in both languages: every text fits its place, every hint is shown whole in the hint box, nothing lies on
// anything else or outside its frame, and every visible option is there once. And the hints of the graphics window.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_json.h"
#include "h3/mod/mod_store.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/overlay.h"
#include "h3/ui/mods/mods_popups.h"
#include "h3/ui/mods/mods_window.h"
#include "test.h"

using namespace h3::mod;
using h3::ui::mods::ModsWindow;
using h3::ui::mods::StatusBar;

namespace {

constexpr int kPanelW = 192, kWinW = 768, kWinH = 576, kEdge = 14;  // the frame's own width
constexpr int kStatusId = 107, kListId = 119, kFirstEntry = 1000, kFirstRow = 2000, kRowStride = 16;

struct Host : h3::ui::UiHost {
    uint32_t Time() override { return 0; }
};

// The process's texts as they were.
struct SavedTexts {
    h3::content::TextStore saved = h3::content::Texts();
    ~SavedTexts() { h3::content::Texts() = saved; }
};

struct Data {
    h3::res::LodSet lods;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext res;
    Host host;
    h3::ui::Ui ui;
    h3::res::FileOverlay hdFonts;
    bool commonFiles = h3::mod::Current().hd.commonFiles;
    ~Data() { h3::mod::Current().hd.commonFiles = commonFiles; }
    // `hd`: with the fonts HD Mod lays over a Russian game's.
    bool Open(bool hd) {
        int error = 0;
        if (hd && !hdFonts.AddFolder(test::OriginalDir() + "\\_HD3_Data\\Common\\Rus.Fonts")) return false;
        h3::mod::Current().hd.commonFiles = hd;
        res.russianFonts = hd ? &hdFonts : nullptr;
        if (hd) res.diskPrefix = "no such folder\\";  // loose files are asked for only beside a disk path
        const std::string dir = test::OriginalDir();
        if (dir.empty() || !lods.OpenArchives(dir + "\\Data\\", 2, true, true, &error)) return false;
        res.cache = &cache, res.lods = &lods;
        ui.host = &host, ui.res = &res;
        return true;
    }
};

// How wide a font draws its Russian capitals: HD's differ from the game's.
int CapitalsWidth(Data& data, const char* name) {
    std::string capitals;
    constexpr int kFirst = 0xc0, kLast = 0xdf;  // code page 1251
    for (int c = kFirst; c <= kLast; ++c) capitals += char(c);
    h3::res::Font* f = data.ui.GetFont(name);
    if (!f) return 0;
    const int w = f->LineWidth(capitals.c_str());
    data.ui.Dispose(f);
    return w;
}

// Mods that differ in what a header and a list have to hold: long names, several sets, no options at all.
std::vector<ModPackage> SomeMods(int count) {
    std::vector<ModPackage> all;
    const std::vector<ModPackage> examples = LoadModsFolder(H3_MOD_EXAMPLES_DIR);
    for (int k = 0; k < count; ++k) {
        ModPackage p = examples[size_t(k) % examples.size()];
        p.decl.id += "_" + std::to_string(k);
        for (auto& [language, texts] : p.texts)
            texts["mod.name"] = (k % 5 == 3 ? "The mod with a really long name that no line can hold " : texts["mod.name"] + " ") + std::to_string(k);
        if (k % 7 == 5) p.decl.options.clear(), p.decl.layout.clear(), p.decl.presets.clear(), p.decl.panels.clear(), p.decl.constraints.clear();
        all.push_back(std::move(p));
    }
    return all;
}

struct Walk {
    ModStore& store;
    std::string where;
    int bad = 0, hints = 0, texts = 0;
    void Fail(const std::string& what) {
        if (++bad <= 20) std::printf("  %s: %s\n", where.c_str(), what.c_str());
    }

    void Look(const ModsWindow& w, const h3::res::Font& small, std::set<int>& rows) {
        const h3::ui::Widget* box = nullptr;
        for (const h3::ui::Widget* v : w.widgets)
            if (v->id == kStatusId) box = v;
        if (!box) return Fail("no hint box");
        std::vector<const h3::ui::Widget*> content;
        const h3::ui::Widget* lowest = nullptr;
        for (const h3::ui::Widget* v : w.widgets)
            if (v->id >= kFirstRow && (!lowest || v->y > lowest->y)) lowest = v;
        if (const auto* t = dynamic_cast<const h3::ui::TextWidget*>(lowest); t && t->text.rfind("-  ", 0) == 0)
            Fail("a heading alone at the page's end: " + t->text);
        for (const h3::ui::Widget* v : w.widgets) {
            const std::string id = "widget " + std::to_string(v->id);
            if (const char* help = v->HelpText(); help && *help) {
                std::string hint = help;
                hint.erase(std::min(hint.find("\n\n"), hint.size()));
                ++hints;
                if (hint.find("{~") != std::string::npos) Fail("the hint's braces are colours, not read: " + hint);
                if (!StatusBar::Fits(small, hint, box->width, box->height)) Fail("the hint does not fit: " + hint);
            }
            if (v->id >= 200 && v->id < kFirstEntry) continue;  // the frames
            const bool panel = v->x < kPanelW;
            if (v->x < (panel ? 0 : kPanelW) + kEdge || v->x + v->width > (panel ? kPanelW : kWinW) - kEdge || v->y < kEdge ||
                v->y + v->height > kWinH - kEdge)
                Fail(id + " is outside its frame");
            if (v->id != kListId) content.push_back(v);
            // the pointer finds a dimmed control too: its hint tells what it does
            if (const char* help = v->HelpText(); help && *help && (v->status & h3::ui::kStDimmed)) {
                const h3::ui::Widget* found = w.FindWidgetPtr(w.x + v->x + v->width / 2, w.y + v->y + v->height / 2);
                if (!found || !found->HelpText() || std::string(found->HelpText()) != help) Fail(id + ": no hint for a dimmed control: " + help);
            }
            if (v->id >= kFirstRow) rows.insert((v->id - kFirstRow) / kRowStride);
            const auto* t = dynamic_cast<const h3::ui::TextWidget*>(v);
            if (!t || v == box || !t->font || t->text.empty() || dynamic_cast<const h3::ui::TextButton*>(v)) continue;
            ++texts;
            bool hung = false;
            const int lines = int(t->font->FillLines(t->text.c_str(), t->width, &hung).size());
            if (hung || lines * t->font->Height() > t->height)
                Fail(id + ": " + std::to_string(lines) + " lines of " + std::to_string(t->font->Height()) + " in " + std::to_string(t->height) +
                     ": " + t->text);
        }
        for (size_t i = 0; i < content.size(); ++i)
            for (size_t k = i + 1; k < content.size(); ++k) {
                const h3::ui::Widget &a = *content[i], &b = *content[k];
                if (a.id == b.id && a.x == b.x && a.y == b.y && (a.status & h3::ui::kStDimmed)) continue;  // HintOver
                if (a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height)
                    Fail("widgets " + std::to_string(a.id) + " and " + std::to_string(b.id) + " overlap");
            }
    }

    // One page from its top to its end, the sub-pages after it.
    void Page(ModsWindow& w, const h3::res::Font& small, const std::vector<LayoutItem>& items) {
        w.ScrollTo(0);
        std::set<int> rows;
        for (int last = -1; w.Scroll() != last;) {
            Look(w, small, rows);
            last = w.Scroll();
            w.ScrollTo(last + 1);
        }
        if (!rows.empty() && int(rows.size()) != *rows.rbegin() + 1) Fail("a row was at no scroll position");
        for (const LayoutItem& it : items) {
            if (it.kind != LayoutItem::Kind::kPage || !w.OpenPage(it.id)) continue;
            const std::string here = where;
            where += " > " + it.id;
            Page(w, small, it.items);
            where = here;
            w.OpenPage("");
        }
    }
    void All(ModsWindow& w, const h3::res::Font& small) {
        const std::string here = where;
        const std::vector<int> order = store.Order();
        for (int t = 0; t < w.TabCount(); ++t) {
            w.SelectTab(t);
            const ModDecl& d = store.Mod(order[size_t(t)]).pkg.decl;
            where = here + " " + d.id;
            Page(w, small, d.layout);
        }
        where = here;
    }
};

}  // namespace

TEST(ColourWindow_BrightestPartsAtTheEnd) {
    using h3::ui::mods::ColourSliderPlace;
    constexpr int kEnd = 255, kBright = 0xF8;
    for (const auto& [name, rgb] : h3::mod::GameTextColors())
        for (const int shift : {16, 8, 0}) {
            const int part = int(rgb >> shift) & 0xFF, place = ColourSliderPlace(name, part);
            CHECK(place >= part && place <= kEnd);
            if (part >= kBright) CHECK_EQ(place, kEnd);
            if (!part) CHECK_EQ(place, 0);
        }
    for (int part = 0; part <= kEnd; ++part) CHECK_EQ(ColourSliderPlace("#123456", part), part);
}

namespace {

void EveryPageFits(bool hd) {
    Data data;
    if (!data.Open(hd)) SKIP("no such fonts");
    SavedTexts saved;
    h3::content::TextStore& texts = h3::content::Texts();
    texts = {};
    CHECK_EQ(texts.LoadFolder("core", h3::content::Utf8FromPath(h3::content::PathFromUtf8(H3_LANG_DIR)), nullptr), 2);
    const std::string game = h3::content::DetectGameLanguage(test::OriginalDir() + "\\Data");
    texts.SetGameLanguage(game);
    h3::res::Font* small = data.ui.GetFont("smalfont.fnt");
    CHECK(small != nullptr);
    if (!small) return;
    for (const char* language : {"ru", "en"}) {
        if (std::string(language) == "ru" && game != "ru") continue;  // its letters are not in the game's fonts
        for (const int count : {0, 3, 20}) {
            texts.SetLanguage(language);
            ModStore store;
            std::vector<ModPackage> packages = BuiltinPackages();
            for (ModPackage& p : SomeMods(count)) packages.push_back(std::move(p));
            store.SetPackages(std::move(packages), &texts);
            const int total = store.Count();
            Walk walk{store, std::string(language) + ", " + std::to_string(total) + " mods"};
            const auto look = [&](const char* how) {
                const std::string here = walk.where;
                walk.where += std::string(", ") + how;
                ModsWindow w(data.ui, store, game);
                CHECK_EQ(w.TabCount(), total);
                CHECK((w.type & h3::ui::kWinShadowed) != 0);  // a shadow, as all the game's dialogs have
                walk.All(w, *small);
                walk.where = here;
            };
            look("as installed");
            for (int m = 0; m < total; ++m) store.SetEnabled(m, m % 6 != 5), store.SetShowAdvanced(m, true);
            look("switched on");
            for (int m = 0; m < total; ++m)  // the player's own sets
                for (int o = 0; o < int(store.Mod(m).pkg.decl.options.size()); ++o) {
                    OptValue v = store.Value(m, o);
                    if (store.Mod(m).pkg.decl.options[size_t(o)].type == OptType::kBool) v.i = !v.i, store.Set(m, o, v, ChangeReason::kUser);
                }
            look("changed");
            store.StartGame();
            for (int m = 0; m < total; ++m) store.SetEnabled(m, m % 2 != 0);  // what waits for the next game
            look("in a game");
            ModContext net = store.Context();
            net.multiplayer = true;
            store.SetContext(net);
            look("in a network game");
            store.lockedBy = [&](int m, int o) { return BuiltinLockedBy(store, m, o).empty() ? store.Text(0, "lock.map") : ""; };
            look("locked");
            store.SetModsOn(false);
            look("all off");
            std::printf("  %s: %d hints, %d texts\n", walk.where.c_str(), walk.hints, walk.texts);
            CHECK_EQ(walk.bad, 0);
            CHECK(walk.hints > 0 && walk.texts > 0);
        }
    }
    data.ui.Dispose(small);
}

void GraphicsHintsFit(bool hd) {
    Data data;
    if (!data.Open(hd)) SKIP("no such fonts");
    const std::string game = h3::content::DetectGameLanguage(test::OriginalDir() + "\\Data");
    h3::res::Font* small = data.ui.GetFont("smalfont.fnt");
    CHECK(small != nullptr);
    if (!small) return;
    // graphics_window.cpp: the hint box's text width and its height
    constexpr int kWidth = 508 + 8, kHeight = 64;
    int checked = 0;
    for (const char* language : {"ru", "en"}) {
        if (std::string(language) == "ru" && game != "ru") continue;
        std::ifstream file(std::filesystem::path(H3_LANG_DIR) / (std::string(language) + ".json"), std::ios::binary);
        std::stringstream all;
        all << file.rdbuf();
        json::Value v;
        CHECK(json::Parse(all.str(), v, nullptr));
        for (const auto& [key, text] : v.Members()) {
            const bool hint = key.size() > 5 && key.compare(key.size() - 5, 5, ".hint") == 0;
            if (key.rfind("graphics.", 0) != 0 || !(hint || key == "graphics.intro") || !text.IsString()) continue;
            ++checked;
            const std::string shown = h3::content::ToGameCodepage(text.AsString(), game);
            if (!StatusBar::Fits(*small, shown, kWidth, kHeight)) test::Fail(__FILE__, __LINE__, std::string(language) + " " + key + " does not fit");
        }
    }
    CHECK(checked > 20);
    data.ui.Dispose(small);
}

// The line under the replay viewer's panel: one line of the panel's width (panel_rows.cpp).
void ReplayLinesFit(bool hd) {
    Data data;
    if (!data.Open(hd)) SKIP("no such fonts");
    const std::string game = h3::content::DetectGameLanguage(test::OriginalDir() + "\\Data");
    h3::res::Font* small = data.ui.GetFont("smalfont.fnt");
    CHECK(small != nullptr);
    if (!small) return;
    constexpr int kHeadWidth = 316, kEdges = 8;
    for (const char* language : {"ru", "en"}) {
        if (std::string(language) == "ru" && game != "ru") continue;
        std::ifstream file(std::filesystem::path(H3_LANG_DIR) / (std::string(language) + ".json"), std::ios::binary);
        std::stringstream all;
        all << file.rdbuf();
        json::Value v;
        CHECK(json::Parse(all.str(), v, nullptr));
        int checked = 0;
        for (const auto& [key, text] : v.Members()) {
            if (key != "replay.trial" && key != "replay.trial.deaf") continue;
            ++checked;
            const int w = small->StringWidth(h3::content::ToGameCodepage(text.AsString(), game).c_str());
            if (w > kHeadWidth - kEdges) test::Fail(__FILE__, __LINE__, std::string(language) + " " + key + ": " + std::to_string(w) + " wide");
        }
        CHECK_EQ(checked, 2);
    }
    data.ui.Dispose(small);
}

}  // namespace

TEST(ReplayPanel_LinesFit) { ReplayLinesFit(false); }
TEST(ReplayPanel_LinesFitHd) { ReplayLinesFit(true); }

TEST(ModsWindow_HdFontsAreOthers) {
    Data own, hd;
    if (!own.Open(false) || !hd.Open(true)) SKIP("no such fonts");
    bool other = false;
    for (const char* name : {"smalfont.fnt", "medfont.fnt", "bigfont.fnt"}) {
        h3::mod::Current().hd.commonFiles = false;
        const int a = CapitalsWidth(own, name);
        h3::mod::Current().hd.commonFiles = true;
        const int b = CapitalsWidth(hd, name);
        std::printf("  %s: %d, HD's %d\n", name, a, b);
        other = other || a != b;
    }
    CHECK(other);
}
// The shade of a disabled check box lies on the box alone: it stood out one pixel to the left of its frame and above it.
TEST(ModsWindow_DisabledBoxShade) {
    Data data;
    if (!data.Open(false)) SKIP("no such fonts");
    constexpr int kSize = 64, kAt = 10;
    h3::ui::WindowManager wm(data.ui);
    wm.screen = std::make_unique<h3::ui::Bitmap16>(kSize, kSize);
    h3::ui::WindowManager* const before = data.ui.wm;
    data.ui.wm = &wm;
    h3::ui::Bitmap16& screen = *wm.screen;
    screen.FillRect(0, 0, kSize, kSize, 0x7bef);
    {
        h3::ui::Window window(data.ui, 0, 0, kSize, kSize, 0);
        h3::ui::mods::CheckBox box(data.ui, kAt, kAt, 1, true);
        window.AddWidget(&box, -1);
        const auto at = [&](int x, int y) { return std::string(reinterpret_cast<const char*>(screen.Bytes(x, y)), size_t(screen.PixelBytes())); };
        const std::string ground = at(0, 0);
        box.Dim();
        CHECK(at(kAt, kAt + 5) == ground && at(kAt + 5, kAt) == ground);
        CHECK(at(kAt + 1, kAt + 1) != ground && at(kAt + box.width - 1, kAt + box.height - 1) != ground);
        CHECK(at(kAt + box.width, kAt + 5) == ground && at(kAt + 5, kAt + box.height) == ground);
    }
    data.ui.wm = before;
}
TEST(ModsWindow_EveryPageFits) { EveryPageFits(false); }
TEST(ModsWindow_EveryPageFits_HdFonts) { EveryPageFits(true); }
TEST(GraphicsWindow_HintsFit) { GraphicsHintsFit(false); }
TEST(GraphicsWindow_HintsFit_HdFonts) { GraphicsHintsFit(true); }
