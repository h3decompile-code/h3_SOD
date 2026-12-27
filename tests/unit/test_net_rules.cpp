// The options a network game's players agree on (h3/mod/net_rules.h): what is passed, damaged data, the comparison and
// the host's values in the running game.
#include <map>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/mod_ini.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3::mod;

namespace {

// A game with HD Mod on and rows of its own.
struct Side {
    h3::content::TextStore texts;
    ModStore store;
    Options options;
    explicit Side(const std::string& rows = "", bool on = true) {
        store.SetPackages(BuiltinPackages(), &texts);
        IniFile ini;
        ini.Parse("[Mod.hd]\nEnabled=" + std::string(on ? "1" : "0") +
                  "\nPreset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\n" + rows);
        store.ReadIni(ini);
        Refresh();
    }
    void Refresh() { ApplyBuiltinOptions(store, options); }
    NetOptions Collect() { return CollectNetOptions(store, options); }
};

const h3::save::SavedRule* Rule(const NetOptions& o, const std::string& id) {
    for (const h3::save::SavedRule& r : o.rules)
        if (r.id == id) return &r;
    return nullptr;
}

}  // namespace

TEST(NetRules_PersonalNamesAreOptions) {
    Side a;
    const int m = a.store.Find(kHdGroupId);
    CHECK(m >= 0);
    // Every name of the list is an option of the group: a renamed one would silently become a rule again.
    int personal = 0;
    for (const OptionDecl& d : a.store.Mod(m).pkg.decl.options) personal += IsPersonalOption(std::string(kHdGroupId) + "." + d.key);
    CHECK_EQ(personal, PersonalOptionCount());
    CHECK(!IsPersonalOption("hd.inviteHero"));
    CHECK(!IsPersonalOption("other.spellBook"));
}

TEST(NetRules_WriteReadDamaged) {
    Side a("inviteHero=1\n");
    const NetOptions sent = a.Collect();
    CHECK(!sent.mods.empty() && !sent.rules.empty());
    CHECK(Rule(sent, "hd.inviteHero") && Rule(sent, "hd.inviteHero")->number == 1);
    CHECK(!Rule(sent, "hd.spellBook"));
    const std::vector<uint8_t> bytes = WriteNetOptions(sent);
    NetOptions got;
    CHECK(ReadNetOptions(bytes.data(), bytes.size(), got));
    const NetComparison same = CompareNetOptions(a.store, sent, got);
    CHECK(same.wrongMods.empty() && same.different.empty());
    CHECK_EQ(got.rules.size(), sent.rules.size());
    // Cut or changed data is refused or read, never past its end.
    for (size_t n = 0; n < bytes.size(); ++n) {
        const std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + ptrdiff_t(n));
        CHECK(!ReadNetOptions(cut.data(), cut.size(), got));
    }
    for (size_t i = 0; i < bytes.size(); ++i) {
        std::vector<uint8_t> bad = bytes;
        bad[i] ^= 0x81;
        ReadNetOptions(bad.data(), bad.size(), got);
    }
}

TEST(NetRules_CompareAndApply) {
    Side host("inviteHero=1\nspellBook=1\n"), guest("inviteHero=0\nspellBook=0\n");
    const NetOptions h = host.Collect(), g = guest.Collect();
    const NetComparison c = CompareNetOptions(guest.store, h, g);
    CHECK(c.wrongMods.empty());
    CHECK_EQ(c.different.size(), size_t(1));
    if (c.different.size() != 1) return;
    CHECK(c.different[0].id == "hd.inviteHero");
    CHECK(!NetDifferenceText(guest.store, c.different[0]).empty());
    guest.store.StartGame();
    const std::vector<std::string> changed = ApplyNetRules(guest.store, h.rules);
    guest.Refresh();
    CHECK_EQ(changed.size(), size_t(1));
    CHECK(guest.options.hd.inviteHero && !guest.options.hd.spellBook);
    guest.store.EndGame();
    guest.Refresh();
    CHECK(!guest.options.hd.inviteHero);  // the player's own settings stay

    Side off("", false);
    CHECK(!NetOptionsNeeded(off.store) && NetOptionsNeeded(host.store));
    CHECK(!CompareNetOptions(host.store, h, off.Collect()).wrongMods.empty());
}

TEST(NetRules_RuleWords) {
    Side a;
    RuleWords w;
    // A personal one is no step of a recording, nor is one nobody has.
    CHECK(!DescribeRule(a.store, "hd.spellBook", "1", w));
    CHECK(!DescribeRule(a.store, "hd.nothing", "1", w));
    CHECK(DescribeRule(a.store, "hd.replayBattle", "1", w));
    CHECK(!w.name.empty() && !w.value.empty() && !w.mod.empty());
    RuleWords off;
    CHECK(DescribeRule(a.store, "hd.replayBattle", "0", off));
    CHECK(off.value != w.value && off.isDefault != w.isDefault);
    CHECK(DescribeRule(a.store, "hd", "on", w) && w.isDefault);
    CHECK(RecordingForbiddenBy(a.store).empty());  // the game's own groups are supported
    CHECK(!RecordedMods(a.store).empty());
}

TEST(NetRules_AskQuickBattleFollowsReplay) {
    Side a("replayBattle=1\naskQuickBattle=1\n"), b("replayBattle=0\naskQuickBattle=0\n");
    CHECK_EQ(int(Rule(a.Collect(), "hd.askQuickBattle")->number), 0);
    CHECK_EQ(int(Rule(b.Collect(), "hd.askQuickBattle")->number), 1);
}

TEST(NetRules_Waits) {
    const Options before = Current();
    Current().hd.plus = false;
    CHECK_EQ(NetWaited(100, 40), int64_t(60));
    CHECK(NetWaited(0x90000000u, 0) < 0);  // the original: 25 days of uptime
    Current().hd.plus = true;
    CHECK_EQ(NetWaited(0x90000000u, 0), int64_t(0x90000000u));
    CHECK_EQ(NetWaited(5, 0xfffffffbu), int64_t(10));  // the clock's wrap
    Current() = before;
}
