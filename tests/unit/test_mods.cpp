// Third-party mods' settings (h3/mod: mod_json, mod_manifest, mod_store, mod_ini, mod_capi; docs/mod-settings.md):
// the three example mods load clean, broken manifests report their errors, presets and Defaults, conditions and
// constraints, h3_mod.ini round trips and migrations, the mid-game rule scope and the C ABI's reads, writes and events.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/h3mod/options.h"
#include "h3/mod/mod_capi.h"
#include "h3/mod/mod_ini.h"
#include "h3/mod/mod_keys.h"
#include "h3/mod/mod_store.h"
#include "h3/ui/mods/quick_panel.h"
#include "test.h"

using namespace h3::mod;

namespace {

std::string ExamplesDir() {
#ifdef H3_MOD_EXAMPLES_DIR
    return H3_MOD_EXAMPLES_DIR;
#else
    return "";
#endif
}

// A store over the three examples (fresh: no ini).
struct Fixture {
    h3::content::TextStore texts;
    ModStore store;
    int tidy = -1, fair = -1, wider = -1;
    Fixture() {
        store.SetPackages(LoadModsFolder(ExamplesDir()), &texts);
        tidy = store.Find("tidy_panels");
        fair = store.Find("fair_armies");
        wider = store.Find("wider_world");
    }
    int O(int m, const char* key) const { return store.Mod(m).pkg.decl.IndexOf(key); }
    const OptValue& V(int m, const char* key) const { return store.Value(m, O(m, key)); }
    OptValue Enum(int m, const char* key, const char* value) const {
        OptValue v;
        v.i = store.Mod(m).pkg.decl.options[size_t(O(m, key))].IndexOf(value);
        return v;
    }
    static OptValue Int(int32_t i) {
        OptValue v;
        v.i = i;
        return v;
    }
};

// Validates a manifest given as JSON text (with an inline settings block) and the default language's texts.
std::vector<Diagnostic> Validate(const std::string& manifest, const std::map<std::string, std::string>& en = {}) {
    json::Value m;
    json::ParseError e;
    std::vector<Diagnostic> diags;
    if (!json::Parse(manifest, m, &e)) {
        diags.push_back({true, "mod.json", e.line, "", e.message});
        return diags;
    }
    std::map<std::string, std::map<std::string, std::string>> texts;
    texts["en"] = en;
    texts["en"]["mod.name"] = "Test";
    texts["en"]["mod.description"] = "Test mod";
    ModDecl d;
    ValidateManifest(m, m.Find("settings"), "mod.json", texts, {"calendars/a.json"}, d, diags);
    return diags;
}

bool HasError(const std::vector<Diagnostic>& diags, const std::string& part) {
    for (const Diagnostic& d : diags)
        if (d.error && d.Text().find(part) != std::string::npos) return true;
    return false;
}
int Errors(const std::vector<Diagnostic>& diags) {
    int n = 0;
    for (const Diagnostic& d : diags) n += d.error ? 1 : 0;
    return n;
}

// A minimal valid manifest around one option (its JSON) and a layout listing `key`.
std::string WithOption(const std::string& option, const std::string& layout = "[\"opt\"]",
                       const std::string& extraManifest = "", const std::string& extraSettings = "") {
    return "{\"schema\": 1, \"id\": \"test_mod\", \"version\": \"1.0.0\"" + extraManifest +
           ", \"settings\": {\"version\": 1, \"options\": [" + option + "], \"layout\": " + layout + extraSettings +
           "}}";
}
const std::map<std::string, std::string> kOptTexts = {{"option.opt.label", "Opt"},
                                                      {"option.opt.hint", "Hint."},
                                                      {"option.other.label", "Other"},
                                                      {"option.other.hint", "Hint."}};

}  // namespace

TEST(Mods_Json) {
    json::Value v;
    json::ParseError e;
    CHECK(json::Parse("{\n \"a\": [1, -2, 3.5, \"x\\u00e9\"],\n \"b\": {\"c\": true, \"d\": null}\n}", v, &e));
    CHECK(v.Find("a")->Elements().size() == 4);
    CHECK(v.Find("a")->Elements()[1].AsInt() == -2);
    CHECK(!v.Find("a")->Elements()[2].IsInt());
    CHECK(v.Find("a")->Elements()[3].AsString() == "x\xC3\xA9");
    CHECK(v.Find("b")->line == 3);
    CHECK(v.Find("b")->Find("c")->AsBool());
    CHECK(!json::Parse("{\n\"a\": 1,\n\"b\": }", v, &e));
    CHECK(e.line == 3);
    CHECK(!json::Parse("\"\xFF\"", v, &e));       // invalid UTF-8
    CHECK(!json::Parse("{\"a\": 1} x", v, &e));   // trailing text
    CHECK(!json::Parse("[\"\\ud800\"]", v, &e));  // an unpaired surrogate
}

TEST(Mods_ExamplesLoad) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    const std::vector<ModPackage> pkgs = LoadModsFolder(ExamplesDir());
    CHECK(pkgs.size() == 3);
    for (const ModPackage& p : pkgs) {
        for (const Diagnostic& d : p.diagnostics)
            if (d.error) std::printf("  %s: %s\n", p.decl.id.c_str(), d.Text().c_str());
        CHECK(!p.broken);
        CHECK(p.texts.count("en") && p.texts.count("ru"));
    }
    Fixture f;
    CHECK(f.tidy >= 0 && f.fair >= 0 && f.wider >= 0);
    const ModDecl& w = f.store.Mod(f.wider).pkg.decl;
    CHECK(w.settingsVersion == 3);  // read from settings.json
    CHECK(w.defaultPreset == "recommended");
    CHECK(w.Find("calendar")->values.size() == 2);
    CHECK(w.Find("calendar")->fileNameIds[0] == "calendar.classic");
    CHECK(w.Find("tradeResources")->values.size() == 6);  // the resources without gold
    CHECK(w.Find("winterTerrains")->values.size() == 8);  // the terrains without water and rock
    CHECK(f.store.Mod(f.tidy).pkg.decl.clientOnly);
    // the window's order: alphabetical by the localized name
    f.texts.SetLanguage("en");
    const std::vector<int> order = f.store.Order();
    CHECK(f.store.ModName(order[0]) == "Fair Armies");
    CHECK(f.store.ModName(order[2]) == "Wider World");
}

TEST(Mods_ValidationErrors) {
    // the valid base
    CHECK(Errors(Validate(WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true}"),
                          kOptTexts)) == 0);
    struct Case {
        std::string manifest;
        const char* error;
    };
    const std::string boolOpt = "{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true}";
    const Case cases[] = {
        {"{\"schema\": 2, \"id\": \"test_mod\", \"version\": \"1.0.0\"}", "needs a newer game"},
        {"{\"schema\": 1, \"id\": \"Bad-Id\", \"version\": \"1.0.0\"}", "is not [a-z]"},
        {"{\"schema\": 1, \"id\": \"combat\", \"version\": \"1.0.0\"}", "reserved"},
        {"{\"schema\": 1, \"id\": \"test_mod\", \"version\": \"one\"}", "major.minor.patch"},
        {WithOption("{\"key\": \"opt\", \"type\": \"float\", \"scope\": \"ui\", \"default\": 1}"), "unknown type"},
        {WithOption("{\"key\": \"opt\", \"type\": \"string\", \"scope\": \"ui\", \"default\": \"\"}"), "types as text"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"bool\", \"control\": \"slider\", \"scope\": \"ui\", \"default\": true}"),
         "is not a control"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"int\", \"scope\": \"ui\", \"min\": 0, \"max\": 10, \"default\": 11}"),
         "outside 0..10"},
        {WithOption("{\"key\": \"opt\", \"type\": \"int\", \"scope\": \"ui\", \"min\": 0, \"max\": 10, \"step\": 5, "
                    "\"default\": 3}"),
         "off the step"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"int\", \"scope\": \"ui\", \"min\": 0, \"max\": 100, \"default\": 3}"),
         "at most 20 steps"},
        {WithOption("{\"key\": \"opt\", \"type\": \"int\", \"control\": \"field\", \"scope\": \"ui\", \"min\": 0, "
                    "\"max\": 10, \"step\": 3, \"default\": 3}"),
         "not a multiple of the step"},
        {WithOption("{\"key\": \"opt\", \"type\": \"enum\", \"control\": \"radio\", \"scope\": \"ui\", \"values\": "
                    "[\"a\", \"b\", \"c\", \"d\", \"e\"], \"default\": \"a\"}"),
         "at most 4 values"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"enum\", \"scope\": \"ui\", \"values\": [\"a\"], \"default\": \"z\"}"),
         "declared values"},
        {WithOption("{\"key\": \"opt\", \"type\": \"set\", \"scope\": \"ui\", \"values\": [\"a\", \"b\"], \"default\": "
                    "[\"a\", \"a\"]}"),
         "listed twice"},
        {WithOption("{\"key\": \"opt\", \"type\": \"set\", \"scope\": \"ui\", \"values\": {\"domain\": \"weather\"}, "
                    "\"default\": []}"),
         "unknown content domain"},
        {WithOption("{\"key\": \"opt\", \"type\": \"key\", \"scope\": \"rule\", \"default\": \"F7\"}"),
         "must be a ui option"},
        {WithOption("{\"key\": \"opt\", \"type\": \"key\", \"scope\": \"ui\", \"default\": \"Ctrl+Hyper+Q\"}"),
         "not a key chord"},
        {WithOption("{\"key\": \"opt\", \"type\": \"color\", \"scope\": \"ui\", \"default\": \"#12345\"}"),
         "not a game colour"},
        {WithOption("{\"key\": \"opt\", \"type\": \"file\", \"scope\": \"rule\", \"pattern\": \"../*.json\", "
                    "\"default\": \"x\"}"),
         "inside the mod"},
        {WithOption("{\"key\": \"opt\", \"type\": \"file\", \"scope\": \"rule\", \"pattern\": \"calendars/*.json\", "
                    "\"default\": \"calendars/b.json\"}"),
         "is not a file of the mod"},
        {WithOption("{\"key\": \"opt\", \"type\": \"action\", \"scope\": \"ui\"}"), "needs the mod's logic"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"lockable\": true}"),
         "only a rule option can be lockable"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"midGame\": true}"),
         "changed mid-game"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"rule\", \"default\": true}", "[\"opt\"]",
                    ", \"network\": \"client-only\""),
         "client-only mod cannot have rule"},
        {WithOption(boolOpt, "[]"), "missing from the layout"},
        {WithOption(boolOpt, "[\"opt\", \"opt\"]"), "listed twice"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"visibility\": "
                    "\"hidden\"}"),
         "must not be in the layout"},
        {WithOption(boolOpt,
                    "[{\"page\": \"p1\", \"items\": [{\"page\": \"p2\", \"items\": [{\"page\": \"p3\", "
                    "\"items\": [\"opt\"]}]}]}]"),
         "nest deeper"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"enabledIf\": "
                    "{\"option\": \"nothing\", \"eq\": true}}"),
         "unknown option \"nothing\""},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"enabledIf\": "
                    "{\"option\": \"other_mod.x\", \"eq\": true}}"),
         "not a dependency"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"enabledIf\": "
             "{\"option\": \"other\", \"eq\": true}}, {\"key\": \"other\", \"type\": \"bool\", \"scope\": \"ui\", "
             "\"default\": true, \"enabledIf\": {\"option\": \"opt\", \"eq\": true}}",
             "[\"opt\", \"other\"]"),
         "form a cycle"},
        {WithOption("{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true, \"enabledIf\": "
                    "{\"option\": \"other\", \"gt\": 3}}, {\"key\": \"other\", \"type\": \"bool\", \"scope\": \"ui\", "
                    "\"default\": true}",
                    "[\"opt\", \"other\"]"),
         "does not fit the option"},
        {WithOption(boolOpt, "[\"opt\"]", "", ", \"presets\": [{\"id\": \"p\", \"values\": {\"ghost\": 1}}]"),
         "unknown option \"ghost\""},
        {WithOption(boolOpt, "[\"opt\"]", "", ", \"defaultPreset\": \"nope\""), "names no declared preset"},
        {WithOption(boolOpt, "[\"opt\"]", "", ", \"migrations\": [{\"from\": 1, \"to\": 2}, {\"from\": 3, \"to\": 4}]"),
         "gap or overlap"},
        {WithOption(
             "{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true}, {\"key\": \"nolabel\", "
             "\"type\": \"bool\", \"scope\": \"ui\", \"default\": true}",
             "[\"opt\", \"nolabel\"]"),
         "option.nolabel.label"},
        {"{\"schema\": 1, \"id\": \"test_mod\", \"version\": \"1.0.0\", \"settings\": {\"version\": 1, \"options\": [{"
         "\"key\": \"opt\", \"type\": \"table\", \"scope\": \"ui\", \"rows\": {\"values\": [\"a\"]}, \"columns\": [{"
         "\"key\": \"c\", \"min\": 0, \"max\": 9, \"bind\": \"creature.attack\"}]}], \"layout\": [\"opt\"]}}",
         "only a rule option may bind"},
    };
    for (const Case& c : cases) {
        const std::vector<Diagnostic> d = Validate(c.manifest, kOptTexts);
        if (!HasError(d, c.error)) {
            std::printf("  expected \"%s\" in:\n", c.error);
            for (const Diagnostic& x : d) std::printf("    %s\n", x.Text().c_str());
        }
        CHECK(HasError(d, c.error));
    }
    // a JSON syntax error names its line
    const std::vector<Diagnostic> syntax = Validate("{\n\"schema\": 1,\n\"id\" \"x\"\n}");
    CHECK(syntax.size() == 1 && syntax[0].line == 3);
}

TEST(Mods_BrokenPackageIsDisabled) {
    // a folder with a broken manifest: listed, broken, the error named; its store values are never editable
    const std::string dir = (std::filesystem::temp_directory_path() / test::TempName("h3_mods_broken")).string();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir + "/bad/lang");
    {
        std::ofstream(dir + "/bad/mod.json")
            << "{\"schema\": 1, \"id\": \"bad_mod\", \"version\": \"1.0.0\", "
               "\"settings\": {\"version\": 1, \"options\": [{\"key\": \"x\", \"type\": "
               "\"int\", \"scope\": \"ui\", \"min\": 5, \"max\": 1, \"default\": 1}], "
               "\"layout\": [\"x\"]}}";
        std::ofstream(dir + "/bad/lang/en.json") << "{\"mod.name\": \"Bad\", \"mod.description\": \"d\"}";
    }
    const std::vector<ModPackage> pkgs = LoadModsFolder(dir);
    CHECK(pkgs.size() == 1);
    CHECK(pkgs[0].broken);
    CHECK(pkgs[0].FirstError().find("min > max") != std::string::npos);
    h3::content::TextStore texts;
    ModStore store;
    store.SetPackages(pkgs, &texts);
    CHECK(store.Count() == 1 && store.Mod(0).pkg.broken);
    std::filesystem::remove_all(dir);
}

TEST(Mods_PresetsAndDefaults) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int w = f.wider;
    // a new mod starts from its defaultPreset (answer 33), not Custom
    CHECK(f.store.Mod(w).preset == "recommended");
    CHECK(!f.store.Mod(w).custom);
    CHECK(f.V(w, "seasons") == f.Enum(w, "seasons", "classic"));
    CHECK(f.V(w, "flankingBonus").i == 20);
    // the gold diamond measures against the declared defaults
    CHECK(f.store.DiffersFromDefault(w, f.O(w, "seasons")));
    CHECK(!f.store.DiffersFromDefault(w, f.O(w, "moraleCap")));
    // a change makes it Custom; Defaults restores the chosen preset (answer 8)
    CHECK(f.store.Set(w, f.O(w, "moraleCap"), Fixture::Int(1), ChangeReason::kUser));
    CHECK(f.store.Mod(w).custom);
    f.store.RestoreDefaults(w);
    CHECK(!f.store.Mod(w).custom);
    CHECK(f.V(w, "moraleCap").i == 3);
    CHECK(f.V(w, "seasons") == f.Enum(w, "seasons", "classic"));
    // another preset; "" = the declared defaults
    f.store.ApplyPreset(w, "hardcore");
    CHECK(f.V(w, "seasons") == f.Enum(w, "seasons", "harsh"));
    CHECK(f.V(w, "moraleCap").i == 2);
    f.store.ApplyPreset(w, "");
    CHECK(f.V(w, "seasons") == f.Enum(w, "seasons", "off"));
    CHECK(f.store.Mod(w).preset.empty());
    // a page's Defaults resets only its options
    f.store.ApplyPreset(w, "recommended");
    f.store.Set(w, f.O(w, "moraleCap"), Fixture::Int(1), ChangeReason::kUser);
    f.store.Set(w, f.O(w, "startingGold"), Fixture::Int(500), ChangeReason::kUser);
    f.store.RestoreDefaults(w, {f.O(w, "startingGold")});
    CHECK(f.V(w, "startingGold").i == 0);
    CHECK(f.V(w, "moraleCap").i == 1);
    CHECK(f.store.Mod(w).custom);
    // out of range, off the step, unknown handle
    std::string why;
    CHECK(!f.store.Set(w, f.O(w, "startingGold"), Fixture::Int(250), ChangeReason::kUser, &why));
    CHECK(why.find("off the step") != std::string::npos);
    CHECK(!f.store.Set(w, 999, Fixture::Int(0), ChangeReason::kUser, &why));
}

TEST(Mods_Conditions) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int t = f.tidy, w = f.wider;
    CHECK(f.store.Enabled(t, f.O(t, "incomeStyle")));
    CHECK(f.store.Visible(t, f.O(t, "extraPanels")));
    CHECK(!f.store.Visible(t, f.O(t, "drawBounds")));  // hidden: ini and the C ABI only
    f.store.Set(t, f.O(t, "showIncome"), Fixture::Int(0), ChangeReason::kUser);
    CHECK(!f.store.Enabled(t, f.O(t, "incomeStyle")));
    CHECK(!f.store.Visible(t, f.O(t, "extraPanels")));
    // disabledValue: flankingBonus reads 0 while tactics are original, the stored value is kept
    f.store.ApplyPreset(w, "recommended");
    CHECK(f.store.Effective(w, f.O(w, "flankingBonus")).i == 20);
    f.store.Set(w, f.O(w, "tactics"), f.Enum(w, "tactics", "original"), ChangeReason::kUser);
    CHECK(f.store.Effective(w, f.O(w, "flankingBonus")).i == 0);
    CHECK(f.V(w, "flankingBonus").i == 20);
    // a chain: bannerColour needs seasonBanner, both shown only while seasons are on
    CHECK(f.store.Enabled(w, f.O(w, "bannerColour")));
    f.store.Set(w, f.O(w, "seasonBanner"), Fixture::Int(0), ChangeReason::kUser);
    CHECK(!f.store.Enabled(w, f.O(w, "bannerColour")));
    f.store.Set(w, f.O(w, "seasons"), f.Enum(w, "seasons", "off"), ChangeReason::kUser);
    CHECK(!f.store.Visible(w, f.O(w, "bannerColour")));
    CHECK(!f.store.Visible(w, f.O(w, "seasonLength")));
    // advanced rows follow the mod's "Show advanced options"
    CHECK(!f.store.Visible(w, f.O(w, "aiPlansSeasons")));
    f.store.SetShowAdvanced(w, true);
    CHECK(f.store.Visible(w, f.O(w, "aiPlansSeasons")));
    // constraints: against a built-in rule (unknown here: the require is false) and another mod's option
    f.store.Set(w, f.O(w, "seasons"), f.Enum(w, "seasons", "harsh"), ChangeReason::kUser);
    std::vector<const Constraint*> v = f.store.Violated(w);
    CHECK(v.size() == 1 && v[0]->id == "harshNeedsPlague" && v[0]->error);
    f.store.builtin = [](const std::string& id, json::Value& out) {
        if (id != "rules.plague") return false;
        out = json::Value::MakeBool(true, 0);
        return true;
    };
    CHECK(f.store.Violated(w).empty());
    f.store.Set(w, f.O(w, "tactics"), f.Enum(w, "tactics", "extended"), ChangeReason::kUser);
    f.store.Set(f.fair, f.O(f.fair, "ballista"), f.Enum(f.fair, "ballista", "sturdy"), ChangeReason::kUser);
    v = f.store.Violated(w);
    CHECK(v.size() == 1 && v[0]->id == "flankingVsSturdyBallista" && !v[0]->error);
    // mod presence with a version range
    Condition c;
    c.kind = Condition::Kind::kMod;
    c.mod = "fair_armies";
    c.version = ">=2.0";
    CHECK(f.store.Evaluate(w, c));
    c.version = ">=3";
    CHECK(!f.store.Evaluate(w, c));
}

TEST(Mods_IniRoundTrip) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int t = f.tidy, w = f.wider, fa = f.fair;
    f.store.Set(t, f.O(t, "hintDelay"), Fixture::Int(700), ChangeReason::kUser);
    OptValue panels;
    panels.mask = 0b1010;
    f.store.Set(t, f.O(t, "extraPanels"), panels, ChangeReason::kUser);
    OptValue colour;
    colour.text = "#102030";
    f.store.Set(t, f.O(t, "highlightColour"), colour, ChangeReason::kUser);
    OptValue key;
    key.text = "Alt+F7";
    f.store.Set(t, f.O(t, "toggleKey"), key, ChangeReason::kUser);
    f.store.Set(w, f.O(w, "startingGold"), Fixture::Int(5000), ChangeReason::kUser);
    OptValue cal;
    cal.text = "calendars/long_winter.json";
    f.store.Set(w, f.O(w, "calendar"), cal, ChangeReason::kUser);
    f.store.SetShowAdvanced(w, true);
    OptValue table;
    table.cells["13.attack"] = 28;
    f.store.Set(fa, f.O(fa, "creatureStats"), table, ChangeReason::kUser);

    IniFile ini;
    ini.Parse("; a hand-written comment\n[Output]\nMode=d3d11\n[Mod.removed_mod]\nfoo=1\n");
    f.store.WriteIni(ini);
    const std::string text = ini.Text();
    CHECK(text.find("[Mod.tidy_panels]") != std::string::npos);
    CHECK(text.find("hintDelay=700") != std::string::npos);
    CHECK(text.find("extraPanels=date, weekName") != std::string::npos);
    CHECK(text.find("[Mod.wider_world.Rules]") != std::string::npos);
    CHECK(text.find("Preset=recommended") != std::string::npos);
    CHECK(text.find("creatureStats.13.attack=28") != std::string::npos);
    CHECK(text.find("Values=all") != std::string::npos);  // every value is written, the defaults too
    CHECK(text.find("showIncome=") != std::string::npos);
    CHECK(text.find("[Mod.tidy_panels.Rules]") == std::string::npos);  // no rule options
    // other sections survive byte for byte (a removed mod's settings come back on reinstall)
    CHECK(text.find("; a hand-written comment\r\n[Output]\r\nMode=d3d11\r\n[Mod.removed_mod]\r\nfoo=1\r\n") == 0);

    IniFile back;
    back.Parse(text);
    Fixture g;
    g.store.ReadIni(back);
    for (int m = 0; m < f.store.Count(); ++m) {
        for (size_t o = 0; o < f.store.Mod(m).pkg.decl.options.size(); ++o)
            CHECK(g.store.Value(m, int(o)) == f.store.Value(m, int(o)));
        CHECK(g.store.Mod(m).preset == f.store.Mod(m).preset);
        CHECK(g.store.Mod(m).custom == f.store.Mod(m).custom);
        CHECK(g.store.Mod(m).showAdvanced == f.store.Mod(m).showAdvanced);
        CHECK(g.store.Mod(m).iniProblems.empty());
    }
    // a bad value is replaced by the default and reported
    IniFile bad;
    bad.Parse("[Mod.tidy_panels]\nSettingsVersion=1\nhintDelay=250\nincomeStyle=huge\ntoggleKey=Ctrl+G\n");
    Fixture h;
    h.store.ReadIni(bad);
    CHECK(h.V(h.tidy, "hintDelay").i == 300);
    CHECK(h.V(h.tidy, "incomeStyle").i == 0);
    CHECK(h.store.Mod(h.tidy).iniProblems.size() == 2);
}

namespace {

// The packages "after an update": `id` gets one more on / off option, off by default and on in every preset.
constexpr const char* kNewOption = "addedByUpdate";
std::vector<ModPackage> Updated(std::vector<ModPackage> pkgs, const std::string& id, Scope scope = Scope::kRule,
                                int sinceVersion = 1) {
    for (ModPackage& p : pkgs) {
        if (p.decl.id != id) continue;
        OptionDecl o;
        o.key = kNewOption;
        o.scope = scope;
        o.sinceVersion = sinceVersion;
        p.decl.options.push_back(o);
        for (Preset& preset : p.decl.presets) preset.values[kNewOption].i = 1;
    }
    return pkgs;
}

// A store over `pkgs` that read the ini text.
struct Loaded {
    h3::content::TextStore texts;
    ModStore store;
    Loaded(std::vector<ModPackage> pkgs, const std::string& text) {
        store.SetPackages(std::move(pkgs), &texts);
        IniFile ini;
        ini.Parse(text);
        store.ReadIni(ini);
    }
    int V(const char* mod, const char* key) const {
        const int m = store.Find(mod);
        return store.Value(m, store.Mod(m).pkg.decl.IndexOf(key)).i;
    }
    void Set(const char* mod, const char* key, int value) {
        const int m = store.Find(mod);
        CHECK(store.Set(m, store.Mod(m).pkg.decl.IndexOf(key), Fixture::Int(value), ChangeReason::kUser));
    }
    std::string Ini() const {
        IniFile ini;
        store.WriteIni(ini);
        return ini.Text();
    }
};

}  // namespace

// An option added by an update is not in the player's h3_mod.ini: it takes the selected preset's value.
TEST(Mods_IniOptionAddedByUpdate) {
    for (const bool custom : {false, true}) {
        Loaded before(BuiltinPackages(), "");
        before.store.SetEnabled(before.store.Find("hd"), true);
        if (custom) before.Set("hd", "fixTavernRumours", 0);
        Loaded after(Updated(BuiltinPackages(), "hd"), before.Ini());
        CHECK(after.V("hd", kNewOption) == 1);
        CHECK(after.V("hd", "fixTavernRumours") == (custom ? 0 : 1));
        CHECK(after.store.Mod(after.store.Find("hd")).custom == custom);
    }
    // no preset selected: the declared default
    {
        Loaded before(BuiltinPackages(), "");
        before.store.ApplyPreset(before.store.Find("hd"), "");
        before.store.SetEnabled(before.store.Find("hd"), true);
        before.store.ApplyPreset(before.store.Find("hd"), "");
        Loaded after(Updated(BuiltinPackages(), "hd"), before.Ini());
        CHECK(after.V("hd", kNewOption) == 0);
    }
    if (ExamplesDir().empty()) SKIP("no examples folder");
    // a third-party mod, no settings version raised; also its first option of a scope (no such section in the file)
    Loaded before(LoadModsFolder(ExamplesDir()), "");
    const std::string text = before.Ini();
    CHECK(before.store.Mod(before.store.Find("wider_world")).preset == "recommended");
    CHECK(Loaded(Updated(LoadModsFolder(ExamplesDir()), "wider_world"), text).V("wider_world", kNewOption) == 1);
    std::vector<ModPackage> tidy = Updated(LoadModsFolder(ExamplesDir()), "tidy_panels", Scope::kRule);
    for (ModPackage& p : tidy)
        if (p.decl.id == "tidy_panels") p.decl.presets = {{"all", {{kNewOption, Fixture::Int(1)}}}};
    std::string chosen = text;
    const std::string empty = "[Mod.tidy_panels]\r\nSettingsVersion=1\r\nPreset=";
    CHECK(chosen.find(empty) != std::string::npos);
    chosen.insert(chosen.find(empty) + empty.size(), "all");
    CHECK(Loaded(tidy, chosen).V("tidy_panels", kNewOption) == 1);
}

// An option the player switched off stays off after a restart, one an update brought included.
TEST(Mods_IniSwitchedOffStaysOff) {
    Loaded first(BuiltinPackages(), "");
    first.store.SetEnabled(first.store.Find("hd"), true);
    first.Set("hd", "asyncSounds", 0);
    Loaded updated(Updated(BuiltinPackages(), "hd"), first.Ini());
    CHECK(updated.V("hd", "asyncSounds") == 0);
    CHECK(updated.V("hd", kNewOption) == 1);
    updated.Set("hd", kNewOption, 0);
    Loaded again(Updated(BuiltinPackages(), "hd"), updated.Ini());
    CHECK(again.V("hd", kNewOption) == 0);
    CHECK(again.V("hd", "asyncSounds") == 0);
    CHECK(again.V("hd", "fixTavernRumours") == 1);
}

// A file from before "Values=all" wrote only the values that differ from the declared defaults: a missing key of an
// option that existed then is the default, whatever the preset; an option added since takes the preset's value.
TEST(Mods_IniOldFileKeepsMeaning) {
    const std::string old =
        "[Mod.sodsp]\nSettingsVersion=1\nPreset=sodsp\nCustom=1\nEnabled=1\n"
        "[Mod.sodsp.Rules]\nSettingsVersion=1\nPreset=sodsp\nCustom=1\nvanish=1\n"
        "[Mod.hd]\nSettingsVersion=1\nPreset=hd\nCustom=1\nEnabled=1\n"
        "[Mod.hd.Rules]\nSettingsVersion=1\nPreset=hd\nCustom=1\nfixTavernRumours=1\nmapGrid=1\n";
    Loaded f(Updated(BuiltinPackages(), "hd"), old);
    CHECK(f.V("hd", kNewOption) == 1);
    CHECK(f.V("hd", "fixTavernRumours") == 1);
    CHECK(f.V("hd", "mapGrid") == 1);
    CHECK(f.V("sodsp", "vanish") == 1);
    // every row of the old file's version (master 786fe3c0), listed here on purpose: the list never grows
    for (const char* key : {"fixRandHeroRandCreatures", "fixRmgStartingHeroInPrison", "fixRmgAnyUnknownErrors",
                            "fixReplayAi7Days", "sodTownPortalConfirm", "sodReplay", "sodHeroBoatDummy",
                            "sodNewMapClearRecords", "sodShipyardsOffMap", "sodCellGuards", "asyncSounds",
                            "skipMapMessages", "extCombatMgr", "askQuickBattle", "cursorShadowAlwaysOn", "spellBook"})
        CHECK(f.V("hd", key) == 0);
    for (const char* key :
         {"disablePlague", "disableDoubleGrowth", "disableWeeklyGrowth", "fixResourcesOverflow", "fixPrimaryOverflow",
          "fixCreaturesOverflow", "qcOverflow", "movementBugs", "admiralBugFix", "heroFusion", "hireable", "eventBug",
          "nagaBank", "earthquake", "enchantersFix", "anchorBug", "fixTurretBug", "aiCheats", "aiNecromancy",
          "fastBattleBugs", "aiMagicMirror", "development"})
        CHECK(f.V("sodsp", key) == 0);
    // written back in the new format, the same values
    Loaded g(Updated(BuiltinPackages(), "hd"), f.Ini());
    CHECK(g.Ini() == f.Ini());
    CHECK(g.V("hd", "asyncSounds") == 0 && g.V("hd", kNewOption) == 1 && g.V("sodsp", "vanish") == 1);

    if (ExamplesDir().empty()) SKIP("no examples folder");
    // a third-party mod's old file: `sinceVersion` above the file's settings version tells a new option; without it
    // a missing key keeps the old meaning, and a renamed option is not a new one
    const std::string wider = "[Mod.wider_world.Rules]\nSettingsVersion=2\nPreset=recommended\n";
    CHECK(Loaded(Updated(LoadModsFolder(ExamplesDir()), "wider_world", Scope::kRule, 3), wider)
              .V("wider_world", kNewOption) == 1);
    Loaded unmarked(Updated(LoadModsFolder(ExamplesDir()), "wider_world"), wider);
    CHECK(unmarked.V("wider_world", kNewOption) == 0);
    CHECK(unmarked.V("wider_world", "flankingBonus") == 0);
    std::vector<ModPackage> renamed = LoadModsFolder(ExamplesDir());
    for (ModPackage& p : renamed)
        if (p.decl.id == "wider_world") {
            const int o = p.decl.IndexOf("winterMovementPenalty");  // winterPenalty in version 2
            p.decl.options[size_t(o)].sinceVersion = 3;
            p.decl.presets[0].values["winterMovementPenalty"].i = p.decl.options[size_t(o)].def.i + 10;
            p.decl.presets[0].id = "recommended";
        }
    Loaded r(renamed, wider);
    const int w = r.store.Find("wider_world");
    CHECK(!r.store.DiffersFromDefault(w, r.store.Mod(w).pkg.decl.IndexOf("winterMovementPenalty")));
}

TEST(Mods_Migrations) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    // fair_armies 1 -> 2: diplomacyCost renamed and multiplied by 10, oldBallistaFix dropped
    // wider_world 2 -> 3: winterPenalty renamed, seasonLength's "short" became "week1"
    IniFile ini;
    ini.Parse(
        "[Mod.fair_armies.Rules]\nSettingsVersion=1\nPreset=\ndiplomacyCost=12\noldBallistaFix=1\n"
        "[Mod.wider_world.Rules]\nSettingsVersion=2\nPreset=classic\nseasons=harsh\nwinterPenalty=30\n"
        "seasonLength=short\n");
    Fixture f;
    f.store.ReadIni(ini);
    CHECK(f.V(f.fair, "diplomacyCostPercent").i == 120);
    CHECK(f.store.Mod(f.fair).iniProblems.empty());
    CHECK(f.V(f.wider, "winterMovementPenalty").i == 30);
    CHECK(f.V(f.wider, "seasonLength") == f.Enum(f.wider, "seasonLength", "week1"));
    CHECK(f.store.Mod(f.wider).preset == "classic");
    // a values the mod declared new in version 2 keeps its default when the ini predates it
    CHECK(f.V(f.fair, "ballista") == f.Enum(f.fair, "ballista", "original"));
}

TEST(Mods_RuleScopeMidGame) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int fa = f.fair;
    const int neutral = f.O(fa, "neutralGrowth"), diplomacy = f.O(fa, "diplomacyCostPercent"),
              mark = f.O(fa, "markChanged");
    f.store.Set(fa, diplomacy, Fixture::Int(150), ChangeReason::kUser);
    f.store.StartGame();
    CHECK(f.store.Value(fa, diplomacy).i == 150);  // the game copied the starting values
    // a rule without midGame is fixed in a game; a midGame rule may change in single player (answer 6)
    CHECK(!f.store.Editable(fa, diplomacy));
    CHECK(!f.store.Set(fa, diplomacy, Fixture::Int(200), ChangeReason::kUser));
    CHECK(f.store.Editable(fa, neutral));
    CHECK(f.store.Set(fa, neutral, Fixture::Int(0), ChangeReason::kUser));
    CHECK(f.store.Value(fa, neutral).i == 0);
    CHECK(f.store.Editable(fa, mark));  // ui options always
    ModContext c = f.store.Context();
    c.multiplayer = true;
    f.store.SetContext(c);
    CHECK(!f.store.Editable(fa, neutral));  // not in a network game or hot seat
    c.multiplayer = false;
    f.store.SetContext(c);
    // the change went to the game's copy: the starting value is back after the game
    f.store.EndGame();
    CHECK(f.store.Value(fa, neutral).i == 1);
    CHECK(f.store.Value(fa, diplomacy).i == 150);
    CHECK(f.store.Editable(fa, diplomacy));
}

namespace {
struct Events {
    std::vector<std::pair<H3Opt, H3OptReason>> changes;
    std::vector<H3OptReason> batches;
    int actions = 0;
};
void H3MOD_CALL OnChange(H3ModCtx*, H3Opt opt, H3OptReason reason, void* user) {
    static_cast<Events*>(user)->changes.emplace_back(opt, reason);
}
void H3MOD_CALL OnBatch(H3ModCtx*, H3OptReason reason, void* user) {
    static_cast<Events*>(user)->batches.push_back(reason);
}
void H3MOD_CALL OnAct(H3ModCtx*, H3Opt, void* user) { ++static_cast<Events*>(user)->actions; }
}  // namespace

TEST(Mods_CApi) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const H3OptionsApi& api = OptionsApi();
    CHECK(api.size == sizeof(H3OptionsApi) && api.version == H3MOD_ABI_VERSION);
    CHECK(HostApi().options == &api);
    ModContextPtr ww = CreateModContext(f.store, f.wider);
    ModContextPtr tp = CreateModContext(f.store, f.tidy);
    H3ModCtx* w = ww.get();
    H3ModCtx* t = tp.get();
    // lookup: own keys, a dependency's full id; another mod's option is not reachable without the dependency
    const H3Opt flank = api.find(w, "flankingBonus"), tactics = api.find(w, "tactics");
    const H3Opt ballista = api.find(w, "fair_armies.ballista");
    CHECK(flank && tactics && ballista);
    CHECK(api.find(w, "nothing") == 0);
    CHECK(api.find(t, "fair_armies.ballista") == 0);
    CHECK(api.type(w, flank) == H3_OPT_TYPE_INT && api.type(w, ballista) == H3_OPT_TYPE_ENUM);
    CHECK(api.get_int(w, 0) == 0);
    // reads (the recommended preset)
    CHECK(api.get_int(w, flank) == 20);
    char buf[32];
    CHECK(api.get_enum_id(w, tactics, buf, sizeof buf) == 8 && std::string(buf) == "extended");
    const H3Opt trade = api.find(w, "tradeResources");
    CHECK(api.set_contains(w, trade, "gems") == 1 && api.set_contains(w, trade, "gold") == 0);
    CHECK(api.set_mask(w, trade) == 0b100101);  // wood, ore, gems of {wood, mercury, ore, sulfur, crystal, gems}
    CHECK(api.get_int(w, api.find(w, "bannerColour")) == 0x36a0e0);
    uint32_t vk = 0, mods = 0;
    CHECK(api.get_key(t, api.find(t, "toggleKey"), &vk, &mods) == 1 && vk == 'G' && mods == H3_KEY_CTRL);
    CHECK(api.get_text(w, api.find(w, "calendar"), buf, sizeof buf) == 22 &&
          std::string(buf) == "calendars/classic.json");
    // writes: own ui options only
    CHECK(api.set_int(w, flank, 10) == H3_E_SCOPE);  // a rule
    const H3Opt hint = api.find(t, "hintDelay");
    CHECK(api.set_int(t, hint, 450) == H3_E_RANGE);
    CHECK(api.set_int(t, hint, 400) == H3_OK && f.V(f.tidy, "hintDelay").i == 400);
    CHECK(api.set_int(w, hint, 400) == H3_E_HANDLE);  // another mod's option
    CHECK(api.set_text(t, api.find(t, "toggleKey"), "shift+ctrl+h") == H3_OK &&
          f.V(f.tidy, "toggleKey").text == "Ctrl+Shift+H");
    CHECK(api.set_text(t, api.find(t, "toggleKey"), "Ctrl+Nope") == H3_E_RANGE);
    // events: the stored change, the condition flip of flankingBonus (disabledValue 0), one batch
    Events ev;
    const uint32_t s1 = api.subscribe(w, 0, OnChange, &ev);
    const uint32_t s2 = api.on_batch_done(w, OnBatch, &ev);
    CHECK(s1 && s2);
    f.store.Set(f.wider, f.O(f.wider, "tactics"), f.Enum(f.wider, "tactics", "original"), ChangeReason::kUser);
    CHECK(ev.batches.size() == 1 && ev.batches[0] == H3_OPT_USER);
    bool sawTactics = false, sawFlank = false;
    for (const auto& [opt, reason] : ev.changes) {
        if (opt == tactics) sawTactics = reason == H3_OPT_USER;
        if (opt == flank) sawFlank = reason == H3_OPT_CONDITION;
    }
    CHECK(sawTactics && sawFlank);
    CHECK(api.get_int(w, flank) == 0);
    CHECK(api.is_enabled(w, flank) == 0);
    // a preset is one batch; another mod's change is not this mod's event
    ev = Events{};
    f.store.ApplyPreset(f.wider, "hardcore");
    CHECK(ev.batches.size() == 1 && ev.batches[0] == H3_OPT_PRESET);
    ev = Events{};
    f.store.Set(f.tidy, f.O(f.tidy, "hintDelay"), Fixture::Int(500), ChangeReason::kUser);
    CHECK(ev.changes.empty() && ev.batches.empty());
    // actions
    const H3Opt reset = api.find(w, "resetTips");
    CHECK(api.on_action(w, reset, OnAct, &ev) != 0);
    f.store.Press(f.wider, f.O(f.wider, "resetTips"));
    CHECK(ev.actions == 1);
    // unsubscribe; the context's end drops its subscriptions
    api.unsubscribe(w, s1);
    ev = Events{};
    f.store.ApplyPreset(f.wider, "classic");
    CHECK(ev.changes.empty() && ev.batches.size() == 1);
    ww.reset();
    ev = Events{};
    f.store.ApplyPreset(f.wider, "recommended");
    CHECK(ev.batches.empty() && ev.actions == 0);
}

TEST(Mods_KeyChords) {
    std::string out;
    CHECK(NormalizeChord("shift+ctrl+f", out) && out == "Ctrl+Shift+F");
    CHECK(NormalizeChord("Alt+Num5", out) && out == "Alt+Num5");
    CHECK(NormalizeChord("Num8", out) && out == "Up");  // the same scan code without the extended bit
    CHECK(!NormalizeChord("Ctrl+Ctrl+A", out));
    CHECK(!NormalizeChord("Ctrl+", out));
    KeyChord k;
    CHECK(ChordFromKey(34, 4, k) && ChordText(k) == "Ctrl+G");  // G with Ctrl (the UI's qualifier 4)
    CHECK(!ChordFromKey(1, 0, k));                              // Esc cancels the capture
    if (ExamplesDir().empty()) return;
    Fixture f;
    const int wk = f.O(f.wider, "bannerKey"), tk = f.O(f.tidy, "toggleKey");
    CHECK(f.store.KeyConflicts(f.wider, wk).empty());
    OptValue v;
    v.text = "Ctrl+G";
    f.store.Set(f.wider, wk, v, ChangeReason::kUser);  // allowed, marked (answer 16)
    CHECK(f.store.KeyConflicts(f.wider, wk) == std::vector<std::string>{"tidy_panels.toggleKey"});
    CHECK(f.store.KeyConflicts(f.tidy, tk) == std::vector<std::string>{"wider_world.bannerKey"});
    v.text = "S";
    f.store.Set(f.wider, wk, v, ChangeReason::kUser);
    CHECK(f.store.KeyConflicts(f.wider, wk) == std::vector<std::string>{"game:S"});
}

TEST(Mods_PanelsDeclared) {
    // the example: wider_world's quick panel on F11
    if (!ExamplesDir().empty()) {
        Fixture f;
        const ModDecl& d = f.store.Mod(f.wider).pkg.decl;
        CHECK(d.panels.size() == 1 && d.panels[0].id == "quick" && d.panels[0].hotkey == "F11");
        CHECK(d.panels[0].options.size() == 9);
        CHECK(d.panels[0].buttons == std::vector<std::string>{"adventure"});
        CHECK(f.store.PanelsForKey("F11") == (std::vector<std::pair<int, int>>{{f.wider, 0}}));
        CHECK(f.store.PanelsForKey("F10").empty());
    }
    const std::string boolOpt = "{\"key\": \"opt\", \"type\": \"bool\", \"scope\": \"ui\", \"default\": true}";
    std::map<std::string, std::string> texts = kOptTexts;
    texts["panel.quick"] = "Quick";
    auto panel = [&](const std::string& p) {
        return Validate(WithOption(boolOpt, "[\"opt\"]", "", ", \"panels\": [" + p + "]"), texts);
    };
    CHECK(Errors(panel("{\"id\": \"quick\", \"options\": [\"opt\"], \"hotkey\": \"Ctrl+F9\", \"buttons\": "
                       "[\"systemOptions\"]}")) == 0);
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": [\"ghost\"]}"), "unknown option \"ghost\""));
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": []}"), "needs a list"));
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": [\"opt\"], \"hotkey\": \"Ctrl+Nope\"}"), "not a key chord"));
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": [\"opt\"], \"buttons\": [\"desktop\"]}"),
                   "unknown button place"));
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": [\"opt\"]}, {\"id\": \"quick\", \"options\": [\"opt\"]}"),
                   "twice"));
    texts.erase("panel.quick");
    CHECK(HasError(panel("{\"id\": \"quick\", \"options\": [\"opt\"]}"), "panel.quick"));
    // needsRestart
    CHECK(HasError(Validate("{\"schema\": 1, \"id\": \"test_mod\", \"version\": \"1.0.0\", \"needsRestart\": 1}"),
                   "true or false"));
}

TEST(Mods_PanelSourceAndKeys) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int w = f.wider;
    h3::ui::mods::ModPanelSource src(f.store, w, 0, "en", [] { return true; });
    std::vector<h3::ui::mods::PanelItem> items = src.Items();
    CHECK(items.size() == 9);
    CHECK(items[1].kind == h3::ui::mods::PanelItem::Kind::kToggle && items[1].on);  // caravans (recommended)
    CHECK(items[0].kind == h3::ui::mods::PanelItem::Kind::kChoice && items[0].value == "Classic");
    CHECK(items[6].kind == h3::ui::mods::PanelItem::Kind::kValue);  // flankingBonus: value only
    // the same values as the tab: a click changes the store
    CHECK(src.Activate(1, nullptr));
    CHECK(f.V(w, "caravans").i == 0);
    CHECK(src.Activate(0, nullptr));
    CHECK(f.V(w, "seasons") == f.Enum(w, "seasons", "harsh"));
    CHECK(!src.Activate(6, nullptr));
    // during a game the rules are dimmed (not midGame), the ui toggles stay live
    f.store.StartGame();
    items = src.Items();
    CHECK(!items[1].enabled && !items[1].reason.empty());  // caravans: a rule
    CHECK(items[2].enabled);                               // seasonBanner: ui
    // a lock from the map dims it too, with its reason
    f.store.lockedBy = [&](int m, int o) {
        return m == w && o == f.O(w, "seasonBanner") ? std::string("Locked by the map") : std::string();
    };
    items = src.Items();
    CHECK(!items[2].enabled && items[2].reason == "Locked by the map");
    f.store.lockedBy = nullptr;
    f.store.EndGame();
    // the hotkey: rebinding, conflicts like key bindings, the ini round trip
    CHECK(f.store.PanelKeyConflicts(w, 0).empty());
    CHECK(f.store.SetPanelKey(w, 0, "ctrl+g"));
    CHECK(f.store.Mod(w).panelKeys[0] == "Ctrl+G");
    CHECK(f.store.PanelKeyConflicts(w, 0) == std::vector<std::string>{"tidy_panels.toggleKey"});
    CHECK(f.store.KeyConflicts(f.tidy, f.O(f.tidy, "toggleKey")) ==
          std::vector<std::string>{"wider_world.panel.quick"});
    IniFile ini;
    f.store.WriteIni(ini);
    CHECK(ini.Text().find("Panel.quick.Key=Ctrl+G") != std::string::npos);
    Fixture g;
    g.store.ReadIni(ini);
    CHECK(g.store.Mod(g.wider).panelKeys[0] == "Ctrl+G");
    CHECK(g.store.PanelsForKey("Ctrl+G").size() == 1);
}

TEST(Mods_Switches) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    const int t = f.tidy, fa = f.fair, w = f.wider;
    std::vector<std::pair<int, bool>> events;
    f.store.onActivation = [&](int m, bool on) { events.emplace_back(m, on); };
    // a ui-only mod switches at once: no options, no bindings, no conditions while off
    CHECK(f.store.SetEnabled(t, false) == ModStore::SwitchTime::kNow);
    CHECK(!f.store.Active(t) && events.size() == 1 && events[0] == std::make_pair(t, false));
    CHECK(!f.store.Editable(t, f.O(t, "showIncome")));
    CHECK(f.store.KeyConflicts(f.wider, f.O(w, "bannerKey")).empty());
    // a mod with rules waits for the next game while a game runs
    f.store.StartGame();
    CHECK(f.store.SetEnabled(fa, false) == ModStore::SwitchTime::kNextGame);
    CHECK(f.store.Active(fa));
    Condition c;
    c.kind = Condition::Kind::kMod;
    c.mod = "fair_armies";
    CHECK(f.store.Evaluate(w, c));
    f.store.EndGame();  // the switch applies when the game ends
    CHECK(!f.store.Active(fa));
    CHECK(!f.store.Evaluate(w, c));
    // the global switch keeps the mods' own choices
    f.store.SetModsOn(false);
    CHECK(!f.store.Active(w));
    f.store.SetModsOn(true);
    CHECK(f.store.Active(w) && !f.store.Active(t) && !f.store.Active(fa));
    // the ini keeps the switches
    f.store.SetModsOn(false);
    IniFile ini;
    f.store.WriteIni(ini);
    const std::string text = ini.Text();
    CHECK(text.find("[Mods]\r\nEnabled=0") != std::string::npos);
    CHECK(text.find("[Mod.tidy_panels]\r\nSettingsVersion=1\r\nPreset=\r\nEnabled=0") != std::string::npos);
    Fixture g;
    g.store.ReadIni(ini);
    CHECK(!g.store.ModsOn() && !g.store.Active(g.wider) && g.store.Mod(g.wider).enabled &&
          !g.store.Mod(g.tidy).enabled);
    // needsRestart: the switch waits for a restart
    ModPackage restart = LoadModsFolder(ExamplesDir())[0];
    restart.decl.needsRestart = true;
    h3::content::TextStore texts;
    ModStore one;
    one.SetPackages({restart}, &texts);
    CHECK(one.SetEnabled(0, false) == ModStore::SwitchTime::kRestart);
    CHECK(one.Active(0));
}

namespace {
struct FakeDll {
    int entries = 0, shutdowns = 0, frees = 0, changes = 0;
    H3ModCtx* ctx = nullptr;
};
FakeDll* g_dll = nullptr;
void H3MOD_CALL DllOnChange(H3ModCtx*, H3Opt, H3OptReason, void*) { ++g_dll->changes; }
int32_t H3MOD_CALL DllEntry(const H3HostApi* host, H3ModCtx* ctx) {
    ++g_dll->entries;
    g_dll->ctx = ctx;
    return host->options->subscribe(ctx, 0, DllOnChange, nullptr) ? 0 : 1;
}
void H3MOD_CALL DllShutdown(H3ModCtx* ctx) {
    ++g_dll->shutdowns;
    CHECK(ctx == g_dll->ctx);  // still valid during the call
}
class FakeLoader : public ModLoader {
public:
    bool Load(const std::string& path, Module& out, std::string* why) override {
        if (path.find("wider_world.dll") == std::string::npos) {
            if (why) *why = "no such DLL";
            return false;
        }
        out.handle = this;
        out.entry = DllEntry;
        out.shutdown = DllShutdown;
        return true;
    }
    void Free(Module&) override { ++g_dll->frees; }
};
}  // namespace

TEST(Mods_RuntimeLoadUnload) {
    if (ExamplesDir().empty()) SKIP("no examples folder");
    Fixture f;
    FakeDll dll;
    g_dll = &dll;
    FakeLoader loader;
    {
        ModRuntime rt(f.store, &loader);
        rt.Start();
        // every active mod has a context; wider_world's code ran its entry and subscribed
        CHECK(rt.Loaded(f.tidy) && rt.Loaded(f.fair) && rt.Loaded(f.wider));
        CHECK(rt.CodeLoaded(f.wider) && !rt.CodeLoaded(f.tidy) && dll.entries == 1);
        f.store.Set(f.wider, f.O(f.wider, "seasonBanner"), Fixture::Int(0), ChangeReason::kUser);
        CHECK(dll.changes > 0);
        // switched off (no restart): shutdown, the subscriptions dropped, the DLL freed
        CHECK(f.store.SetEnabled(f.wider, false) == ModStore::SwitchTime::kNow);
        CHECK(!rt.Loaded(f.wider) && dll.shutdowns == 1 && dll.frees == 1);
        const int before = dll.changes;
        f.store.Set(f.tidy, f.O(f.tidy, "hintDelay"), Fixture::Int(500), ChangeReason::kUser);
        CHECK(dll.changes == before);
        // on again: loaded again
        f.store.SetEnabled(f.wider, true);
        CHECK(rt.CodeLoaded(f.wider) && dll.entries == 2);
        // an inactive mod gets no context
        f.store.SetEnabled(f.tidy, false);
        CHECK(!rt.Loaded(f.tidy) && !CreateModContext(f.store, f.tidy));
    }
    // the runtime's end unloads what is left
    CHECK(dll.shutdowns == 2 && dll.frees == 2);
    g_dll = nullptr;
}
