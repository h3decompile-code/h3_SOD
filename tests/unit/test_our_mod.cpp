// Our own mod (h3/mod/our_mod.h): its switch and options, and the values files of before have under another group
// (builtin_options.h MovedOptions): settings, saved games, recordings.
#include <algorithm>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/our_mod.h"
#include "h3/mod/recorded_options.h"
#include "h3/mod/saved_rules.h"
#include "test.h"

using namespace h3::mod;

namespace {

struct Mine {
    h3::content::TextStore texts;
    ModStore store;
    Options out;
    int ours = -1, hd = -1;
    explicit Mine(const std::string& ini = "") {
        store.SetPackages(BuiltinPackages(), &texts);
        ours = store.Find(kOursGroupId), hd = store.Find(kHdGroupId);
        store.Listen([this](int m, int o, ChangeReason) { ApplyBuiltinOption(store, m, o, out); }, [](int, ChangeReason) {});
        store.onActivation = [this](int m, bool) { ApplyBuiltinGroup(store, m, out); };
        IniFile file;
        file.Parse(ini);
        store.ReadIni(file);
        ApplyBuiltinOptions(store, out);
    }
    int O(const char* key) const { return store.Mod(ours).pkg.decl.IndexOf(key); }
    bool Set(const char* key, bool on) {
        OptValue v;
        v.i = on;
        return store.Set(ours, O(key), v, ChangeReason::kUser);
    }
    std::string Ini() const {
        IniFile file;
        store.WriteIni(file);
        return file.Text();
    }
};
using Lines = std::vector<std::string>;
bool Has(const Lines& lines, const std::string& line) { return std::count(lines.begin(), lines.end(), line) == 1; }

constexpr const char* kExchange = "exchangeHeroes";

}  // namespace

TEST(OurMod_OnByDefaultAndByItself) {
    Mine f;
    CHECK(f.ours >= 0 && f.store.Active(f.ours) && f.out.ours.exchangeHeroes);
    CHECK(!f.out.hd.loaded && !f.out.sodsp.loaded);
    CHECK(f.store.Mod(f.hd).pkg.decl.IndexOf(kExchange) < 0);  // the option exists once
    CHECK(f.store.ModName(f.ours) == OurModTexts().nameEn || f.store.ModName(f.ours) == OurModTexts().nameRu);
    // HD Mod and SoD_SP on or off change nothing for it
    f.store.SetEnabled(f.hd, true);
    CHECK(f.out.ours.exchangeHeroes && f.out.hd.loaded);
    f.store.SetEnabled(f.ours, false);
    CHECK(!f.out.ours.exchangeHeroes && f.out.hd.loaded);
    f.store.SetEnabled(f.ours, true);
    CHECK(f.Set(kExchange, false) && !f.out.ours.exchangeHeroes);
    f.store.RestoreDefaults(f.ours);
    CHECK(f.out.ours.exchangeHeroes);
    f.store.SetModsOn(false);  // "Mods on" off is the original game
    CHECK(!f.out.ours.exchangeHeroes);
}

TEST(OurMod_SettingsKept) {
    Mine a;
    a.Set(kExchange, false);
    CHECK(!Mine(a.Ini()).out.ours.exchangeHeroes);
    a.Set(kExchange, true);
    a.store.SetEnabled(a.ours, false);
    Mine off(a.Ini());
    CHECK(!off.store.Active(off.ours) && !off.out.ours.exchangeHeroes);
}

// Unlike SoD_SP and HD Mod it may be switched while a game runs, and leaves alone what a map's locks set in SoD_SP's fields.
TEST(OurMod_SwitchedInAGame) {
    Mine f;
    f.store.SetEnabled(f.store.Find(kSodSpGroupId), true);
    f.store.StartGame();
    f.out.sodsp.heroFusion = false;  // a map's lock
    CHECK(f.store.SetEnabled(f.ours, false) == ModStore::SwitchTime::kNow);
    CHECK(!f.out.ours.exchangeHeroes && !f.out.sodsp.heroFusion);
    f.store.SetEnabled(f.ours, true);
    CHECK(f.out.ours.exchangeHeroes && !f.out.sodsp.heroFusion);
    CHECK(f.Set(kExchange, false));  // a change in a game is the setting
    f.store.EndGame();
    CHECK(f.store.Value(f.ours, f.O(kExchange)).i == 0);
    ModContext net;
    net.multiplayer = true;
    f.store.SetContext(net);
    f.store.StartGame();
    ModContext inNet = f.store.Context();
    inNet.multiplayer = true;
    f.store.SetContext(inNet);
    CHECK(f.store.SetEnabled(f.ours, false) == ModStore::SwitchTime::kNextGame);
}

// Alone it is no reason to add our data to a save or to turn away a player without it.
TEST(OurMod_AloneAsksNothing) {
    Mine f;
    CHECK(!BuiltinGroupOn(f.store) && !NetOptionsNeeded(f.store));
    CHECK(RecordingForbiddenBy(f.store).empty());
    const Lines recorded = RecordedMods(f.store);
    CHECK(recorded.size() == 1 && recorded[0].rfind(kOursGroupId, 0) == 0);
    RuleWords w;
    CHECK(DescribeRule(f.store, "ours.exchangeHeroes", "1", w) && w.isDefault);
    CHECK(DescribeRule(f.store, "ours.exchangeHeroes", "0", w) && !w.isDefault);
    f.store.SetEnabled(f.hd, true);
    CHECK(BuiltinGroupOn(f.store) && NetOptionsNeeded(f.store));
    f.Set(kExchange, false);
    const NetOptions net = CollectNetOptions(f.store, f.out);  // with HD Mod both sides are to be alike in it too
    const auto rule = std::find_if(net.rules.begin(), net.rules.end(), [](const auto& r) { return r.id == "ours.exchangeHeroes"; });
    CHECK(rule != net.rules.end() && rule->number == 0);
}

TEST(OurMod_TakesSettingsOfHdMod) {
    const std::string hd = "[Mod.hd]\nEnabled=1\nPreset=hd\nCustom=1\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nCustom=1\nValues=all\n";
    CHECK(!Mine(hd + "exchangeHeroes=0\n").out.ours.exchangeHeroes);
    CHECK(Mine(hd + "exchangeHeroes=1\n").out.ours.exchangeHeroes);
    CHECK(Mine(hd).out.ours.exchangeHeroes);
    Mine f(hd + "exchangeHeroes=0\n");
    CHECK(f.store.Custom(f.ours) && !f.store.Custom(f.hd));
    const std::string written = f.Ini();
    CHECK(written.find(kExchange) != std::string::npos && written.find(kExchange) == written.rfind(kExchange));
    CHECK(!Mine(written).out.ours.exchangeHeroes);
    // the player's own set, put aside while the shipped one is in force
    Mine aside(hd + "exchangeHeroes=1\nOwn.exchangeHeroes=0\n");
    CHECK(aside.out.ours.exchangeHeroes && aside.store.HasOwn(aside.ours));
    aside.store.ApplyOwn(aside.ours);
    CHECK(!aside.out.ours.exchangeHeroes);
    // the former set "Standard" had everything off: nobody chose that for the exchange
    CHECK(Mine("[Mod.hd]\nPreset=\nValues=all\n[Mod.hd.Rules]\nPreset=\nValues=all\nexchangeHeroes=0\n").out.ours.exchangeHeroes);
    // its own section is newer
    CHECK(Mine(hd + "exchangeHeroes=0\n[Mod.ours.Rules]\nPreset=ours\nValues=all\nexchangeHeroes=1\n").out.ours.exchangeHeroes);
}

TEST(OurMod_TakesSavesOfHdMod) {
    Mine f;
    f.store.SetEnabled(f.hd, true);
    const auto rules = CollectRules(f.store, f.out, {}, {{"hd.exchangeHeroes", false, 0, "", 4}});
    int now = 0;
    for (const auto& r : rules) {
        CHECK(r.id != "hd.exchangeHeroes");
        now += r.id == "ours.exchangeHeroes" && r.number == 1;
    }
    CHECK_EQ(now, 1);
    // switched off: the save's stays, under its name of now
    f.store.SetEnabled(f.ours, false);
    const auto kept = CollectRules(f.store, f.out, {}, {{"hd.exchangeHeroes", false, 0, "", 4}});
    CHECK(std::any_of(kept.begin(), kept.end(), [](const auto& r) { return r.id == "ours.exchangeHeroes" && r.number == 0; }));
}

TEST(OurMod_TakesRecordingsOfHdMod) {
    // from before our mod: the exchange was HD Mod's
    Lines r = RecordedOptionsNow({"hd=on", "hd.exchangeHeroes=1", "hd.spellBook=1", "sodsp=off"});
    CHECK(Has(r, "ours=on") && Has(r, "ours.exchangeHeroes=1") && Has(r, "hd.spellBook=1") && r.size() == 5);
    CHECK(Has(RecordedOptionsNow({"hd=on", "hd.exchangeHeroes=0"}), "ours.exchangeHeroes=0"));
    CHECK(Has(RecordedOptionsNow({"hd=off", "sodsp=off"}), "ours.exchangeHeroes=0"));
    CHECK(Has(RecordedOptionsNow({"hd=off", "hd.exchangeHeroes=1"}), "ours.exchangeHeroes=0"));
    CHECK(RecordedOptionsNow({}).empty());
    // of now: as it is; an option it does not know was not there
    r = RecordedOptionsNow({"hd=off", "ours=on", "ours.exchangeHeroes=1"});
    CHECK(r.size() == 3 && Has(r, "ours.exchangeHeroes=1"));
    CHECK(Has(RecordedOptionsNow({"ours=on"}), "ours.exchangeHeroes=0"));
    CHECK(RecordedOptionsNow({"hd=on", "ours=off"}).size() == 2);
    // played on by this version: both names are written, the new one counts
    r = RecordedOptionsNow({"hd=on", "hd.exchangeHeroes=1", "ours=on", "ours.exchangeHeroes=0"});
    CHECK(r.size() == 3 && Has(r, "ours.exchangeHeroes=0"));
    // changes on the way
    CHECK(RecordedChangesNow({"hd.exchangeHeroes=0"}, false) == Lines{"ours.exchangeHeroes=0"});
    CHECK(Has(RecordedChangesNow({"hd=off"}, false), "ours.exchangeHeroes=0"));
    CHECK(RecordedChangesNow({"hd=off"}, true) == Lines{"hd=off"});
}
