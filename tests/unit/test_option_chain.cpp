// Every option of the built-in mods, one at a time: the value the Mods window shows (ModStore::Value), the one in force
// (Options) and the one h3_mod.ini gets are the same; no other option of any mod moves; the reset, the own set and the
// shipped one, a game's end and a new start keep that.
#include <cstdio>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3::mod;

namespace {

// The field of the row, as the ini writes it.
std::string InForce(const BuiltinRow& r, const Options& o) {
    if (r.color) return o.sodsp.*(r.color);
    return (r.sodsp ? o.sodsp.*(r.sodsp) : r.hd ? o.hd.*(r.hd) : o.ours.*(r.ours)) ? "1" : "0";
}

struct Chain {
    h3::content::TextStore texts;
    ModStore store;
    Options out;
    explicit Chain(const std::string& ini = "[Mod.sodsp]\nEnabled=1\nPreset=sodsp\nValues=all\n[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n") {
        store.SetPackages(BuiltinPackages(), &texts);
        IniFile file;
        file.Parse(ini);
        store.ReadIni(file);
        store.Listen([this](int m, int o, ChangeReason) { ApplyBuiltinOption(store, m, o, out); }, [](int, ChangeReason) {});
        store.onActivation = [this](int m, bool) { ApplyBuiltinGroup(store, m, out); };
        ApplyBuiltinOptions(store, out);
    }
    std::string Ini() const {
        IniFile file;
        store.WriteIni(file);
        return file.Text();
    }
    // What is in force, a line for every option of every mod.
    std::vector<std::string> All() const {
        std::vector<std::string> v;
        for (int m = 0; m < store.Count(); ++m)
            for (int o = 0; o < int(store.Mod(m).pkg.decl.options.size()); ++o)
                v.push_back(store.Mod(m).pkg.decl.id + "." + store.Mod(m).pkg.decl.options[size_t(o)].key + "=" +
                            InForce(*BuiltinRowOf(store, m, o), out));
        return v;
    }
    // As All, from what the window shows.
    std::vector<std::string> Shown() const {
        std::vector<std::string> v;
        for (int m = 0; m < store.Count(); ++m)
            for (int o = 0; o < int(store.Mod(m).pkg.decl.options.size()); ++o) {
                const OptionDecl& d = store.Mod(m).pkg.decl.options[size_t(o)];
                v.push_back(store.Mod(m).pkg.decl.id + "." + d.key + "=" + ValueToIni(d, d.inDevelopment ? d.def : store.Value(m, o)));
            }
        return v;
    }
};

int Differing(const std::vector<std::string>& a, const std::vector<std::string>& b, std::string* which = nullptr) {
    int n = 0;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) {
            ++n;
            if (which) *which = b[i];
        }
    return n;
}

void EveryOption(bool inGame) {
    int changed = 0;
    for (int m = 0; m < Chain().store.Count(); ++m)
        for (int o = 0; o < int(Chain().store.Mod(m).pkg.decl.options.size()); ++o) {
            Chain c;
            if (inGame) {
                ModContext in = c.store.Context();
                in.inGame = true;
                c.store.SetContext(in);
                c.store.StartGame();
            }
            const OptionDecl& d = c.store.Mod(m).pkg.decl.options[size_t(o)];
            const std::string id = c.store.Mod(m).pkg.decl.id + "." + d.key;
            const std::vector<std::string> before = c.All();
            CHECK(before == c.Shown());
            if (!c.store.Editable(m, o)) continue;
            OptValue v = c.store.Value(m, o);
            if (d.type == OptType::kColor) v.text = v.text == "Brown" ? "Gold" : "Brown";
            else v.i = !v.i;
            const std::string want = id + "=" + ValueToIni(d, v);
            CHECK(c.store.Set(m, o, v, ChangeReason::kUser));
            ++changed;
            std::string which;
            const std::vector<std::string> after = c.All();
            const bool one = Differing(before, after, &which) == 1 && which == want;
            if (!one) std::printf("  %s: in force %d other values, %s\n", id.c_str(), Differing(before, after), which.c_str());
            CHECK(one);
            CHECK(after == c.Shown());
            CHECK(Chain(c.Ini()).All() == after);  // the next start
            // the shipped set and back, then the reset
            c.store.ApplyPreset(m, c.store.Mod(m).pkg.decl.defaultPreset);
            CHECK(c.All() == before && c.Shown() == before && !c.store.Custom(m) && c.store.HasOwn(m));
            CHECK(Chain(c.Ini()).All() == before);
            Chain later(c.Ini());
            later.store.ApplyOwn(m);
            CHECK(later.All() == after);  // the set put aside, over a restart
            c.store.ApplyOwn(m);
            CHECK(c.All() == after && c.Shown() == after && c.store.Custom(m));
            c.store.RestoreDefaults(m, {o});
            CHECK(c.All() == before && c.Shown() == before && !c.store.Custom(m));
            CHECK(c.store.Set(m, o, v, ChangeReason::kUser));
            if (inGame) {
                c.store.EndGame();
                CHECK(c.All() == after && c.Shown() == after);
            }
            c.store.RestoreDefaults(m);
            CHECK(c.All() == before && c.Shown() == before);
        }
    std::printf("  %d options changed%s\n", changed, inGame ? " in a game" : "");
    CHECK(changed > 100);
}

}  // namespace

TEST(OptionChain_InTheMenu) { EveryOption(false); }
TEST(OptionChain_InAGame) { EveryOption(true); }

// One mod switched off and on: its options are off meanwhile and come back; the others do not move.
TEST(OptionChain_Switches) {
    for (int m = 0; m < Chain().store.Count(); ++m) {
        Chain c;
        const std::string own = c.store.Mod(m).pkg.decl.id + ".";
        const std::vector<std::string> before = c.All();
        c.store.SetEnabled(m, false);
        for (const bool restarted : {false, true}) {
            const std::vector<std::string> off = restarted ? Chain(c.Ini()).All() : c.All();
            for (size_t i = 0; i < off.size(); ++i) {
                const bool mine = off[i].rfind(own, 0) == 0, colour = off[i].find(".color") != std::string::npos;
                CHECK(mine && !colour ? off[i].back() == '0' : off[i] == before[i]);
            }
        }
        c.store.SetEnabled(m, true);
        CHECK(c.All() == before);
    }
}
