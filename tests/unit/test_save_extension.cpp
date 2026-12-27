// The mod version's chunk in a save (h3/save/save_extension.h) and the options in it (h3/mod/saved_rules.h):
// docs/save-extension.md. That the original and HD Mod open such saves is Diff_LoadGame_Extension and
// HdStand_SaveExtension.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/io/le.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/options.h"
#include "h3/mod/saved_rules.h"
#include "h3/res/inflate.h"
#include "h3/save/hd_tail.h"
#include "h3/save/save_extension.h"
#include "test.h"

using namespace h3;
using save::ExtensionEntry;
using save::ExtensionState;
using save::SavedRule;
using save::SaveTail;
using Bytes = std::vector<uint8_t>;

namespace {

constexpr size_t kMagicSize = 16, kOldestReaderAt = 18, kSizeAt = 20, kCountAt = 24, kHeaderSize = 28;

Bytes HdTail() {  // the shape of wzx_HW's chunk and HD+'s tail
    Bytes t(4106, 0);
    t[0] = 11;
    for (char c : std::string("HD3")) t.push_back(uint8_t(c));
    for (int i = 0; i < 200; ++i) t.push_back(uint8_t(i * 7));
    return t;
}
std::vector<ExtensionEntry> Entries() {
    return {{"mod.version", 1, {'1', '.', '0'}},
            save::WriteRules({{"hd.a", false, 1, "", 0}, {"sodsp.colour", true, 0, "H3Red", 12}}),
            {"entity.somebody", 7, Bytes(300, 0xee)},
            {"names", 1, {}}};
}
Bytes Join(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
void FixChecksum(Bytes& chunk) {
    io::PutLe(chunk.data() + chunk.size() - 4, res::Crc32(chunk.data(), chunk.size() - 4));
}
SaveTail Read(const Bytes& b) { return save::ReadSaveTail(b.data(), b.size()); }

// The built-in groups' store wired to `out` as h3_game does it (app/mods.cpp).
struct Store {
    content::TextStore texts;
    mod::ModStore store;
    mod::Options out;
    int sodsp, hd;
    Store() {
        store.SetPackages(mod::BuiltinPackages(), &texts);
        sodsp = store.Find(mod::kSodSpGroupId);
        hd = store.Find(mod::kHdGroupId);
        store.Listen([this](int m, int o, mod::ChangeReason) { ApplyBuiltinOption(store, m, o, out); },
                     [](int, mod::ChangeReason) {});
        store.onActivation = [this](int, bool) { ApplyBuiltinOptions(store, out); };
        ApplyBuiltinOptions(store, out);
    }
    int O(int m, const char* key) const { return store.Mod(m).pkg.decl.IndexOf(key); }
    bool Set(int m, const char* key, bool v) {
        mod::OptValue x = store.Value(m, O(m, key));
        x.i = v;
        return store.Set(m, O(m, key), x, mod::ChangeReason::kUser);
    }
};
const SavedRule* Find(const std::vector<SavedRule>& rules, const std::string& id) {
    for (const SavedRule& r : rules)
        if (r.id == id) return &r;
    return nullptr;
}

}  // namespace

TEST(SaveExtension_RoundTrip) {
    const Bytes chunk = save::WriteExtension(Entries());
    // HD's wzx_HW reads the first dword & 0xffffff as a block count, HD+ then compares four bytes with "HD3"
    CHECK_EQ(int(io::GetLe<uint32_t>(chunk.data()) & 0xffffff), 0);
    CHECK(chunk[4] != 'H' || chunk[5] != 'D');
    CHECK_EQ(io::GetLe<uint32_t>(chunk.data() + kSizeAt), uint32_t(chunk.size()));
    for (const Bytes& foreign : {Bytes{}, HdTail()}) {
        const Bytes file = Join(foreign, chunk);
        const SaveTail t = Read(file);
        CHECK(t.state == ExtensionState::kRead);
        CHECK(t.foreign == foreign);
        CHECK(t.entries == Entries());
        CHECK(save::WriteSaveTail(t) == file);  // unknown entries included, byte for byte
    }
    std::vector<SavedRule> rules;
    CHECK(save::ReadRules(Entries()[1], rules));
    CHECK_EQ(int(rules.size()), 2);
    CHECK(rules.size() == 2 && rules[1].text == "H3Red" && rules[1].changedDay == 12 && rules[0].number == 1);
}

TEST(SaveExtension_NoChunk) {
    const SaveTail none = save::ReadSaveTail(nullptr, 0);
    CHECK(none.state == ExtensionState::kNone && none.foreign.empty() && none.entries.empty());
    const SaveTail hd = Read(HdTail());
    CHECK(hd.state == ExtensionState::kNone && hd.foreign == HdTail());
}

TEST(SaveExtension_Truncated) {
    const Bytes chunk = save::WriteExtension(Entries());
    for (const Bytes& foreign : {Bytes{}, HdTail()})
        for (size_t n = 0; n < chunk.size(); ++n) {
            const SaveTail t = Read(Join(foreign, Bytes(chunk.begin(), chunk.begin() + ptrdiff_t(n))));
            CHECK(t.entries.empty() && t.newerChunk.empty());
            if (n >= kMagicSize) CHECK(t.state == ExtensionState::kDamaged && t.foreign == foreign);
        }
}

TEST(SaveExtension_EveryByteDamaged) {
    const Bytes chunk = save::WriteExtension(Entries());
    for (size_t i = 0; i < chunk.size(); ++i)
        for (uint8_t bit : {uint8_t(0x01), uint8_t(0x80)}) {
            Bytes bad = Join(HdTail(), chunk);
            bad[HdTail().size() + i] ^= bit;
            const SaveTail t = Read(bad);
            CHECK(t.state == (i < kMagicSize ? ExtensionState::kNone : ExtensionState::kDamaged));
            CHECK(t.entries.empty() && t.newerChunk.empty());
            if (i >= kMagicSize) CHECK(Read(save::WriteSaveTail(t)).foreign == t.foreign);  // the next save is sound
        }
}

// A right checksum over a wrong list: sizes and counts past the chunk.
TEST(SaveExtension_BrokenList) {
    for (uint32_t count : {0u, 3u, 5u, 0xffffffffu}) {
        Bytes c = save::WriteExtension(Entries());
        io::PutLe(c.data() + kCountAt, count);
        FixChecksum(c);
        const SaveTail t = Read(c);
        CHECK(t.state == ExtensionState::kDamaged && t.entries.empty());
    }
    Bytes c = save::WriteExtension(Entries());
    io::PutLe(c.data() + kHeaderSize + 1 + 11 + 2, uint32_t(0xfffffff0));  // "mod.version"'s data size
    FixChecksum(c);
    CHECK(Read(c).state == ExtensionState::kDamaged);
    // a broken "rules" entry leaves the others
    ExtensionEntry rules = save::WriteRules({{"hd.a", false, 1, "", 0}});
    std::vector<SavedRule> out;
    for (size_t n = 0; n < rules.data.size(); ++n) {
        const ExtensionEntry cut{rules.id, rules.version, Bytes(rules.data.begin(), rules.data.begin() + ptrdiff_t(n))};
        CHECK(!save::ReadRules(cut, out) && out.empty());
    }
    rules.version = 2;
    CHECK(!save::ReadRules(rules, out) && out.empty());
}

TEST(SaveExtension_Newer) {
    Bytes chunk = save::WriteExtension(Entries());
    io::PutLe(chunk.data() + kOldestReaderAt, uint16_t(save::kExtensionFormat + 1));
    FixChecksum(chunk);
    const Bytes file = Join(HdTail(), chunk);
    SaveTail t = Read(file);
    CHECK(t.state == ExtensionState::kNewer && t.entries.empty() && t.foreign == HdTail());
    t.entries = {{"mod.version", 1, {}}};  // what this version would write
    CHECK(save::WriteSaveTail(t) == file);
    // a later format that still allows this reader
    chunk = save::WriteExtension(Entries());
    io::PutLe(chunk.data() + kMagicSize, uint16_t(save::kExtensionFormat + 1));
    FixChecksum(chunk);
    CHECK(Read(chunk).state == ExtensionState::kRead);
}

TEST(SaveExtension_RulesRecorded) {
    Store s;
    CHECK(!mod::BuiltinGroupOn(s.store));
    const auto alone = mod::CollectRules(s.store, s.out, {}, {});  // our own mod's, which are no reason for a chunk
    for (const SavedRule& r : alone) CHECK(r.id.rfind(std::string(mod::kOursGroupId) + ".", 0) == 0);
    s.store.SetEnabled(s.hd, true);
    CHECK(mod::BuiltinGroupOn(s.store));
    const SavedRule unknown{"hd.fromTheFuture", false, 5, "", 3}, off{"sodsp.disablePlague", false, 0, "", 0},
        stale{"hd.fixTavernRumours", false, 0, "", 0};
    const auto rules = mod::CollectRules(s.store, s.out, {{"hd.fixTavernRumours", 9}}, {unknown, off, stale});
    size_t hdRows = 0;
    for (const mod::BuiltinRow& r : mod::BuiltinRows()) hdRows += r.hd && !r.inDevelopment;
    CHECK_EQ(rules.size(), hdRows + alone.size() + 2);
    CHECK(Find(rules, "hd.fromTheFuture") && *Find(rules, "hd.fromTheFuture") == unknown);
    CHECK(Find(rules, "sodsp.disablePlague") && *Find(rules, "sodsp.disablePlague") == off);
    const SavedRule* tavern = Find(rules, "hd.fixTavernRumours");
    CHECK(tavern && tavern->number == 1 && tavern->changedDay == 9);
    // the value in force: a map's lock sets the field past the store
    s.store.SetEnabled(s.sodsp, true);
    s.out.sodsp.fixPrimaryOverflow = false;
    const SavedRule* locked = nullptr;
    const auto both = mod::CollectRules(s.store, s.out, {}, {});
    locked = Find(both, "sodsp.fixPrimaryOverflow");
    CHECK(locked && locked->number == 0);
    const SavedRule* colour = Find(both, "sodsp.colorHitPoints");
    CHECK(colour && colour->isText && colour->text == s.out.sodsp.colorHitPoints);
}

TEST(SaveExtension_RulesRestored) {
    Store s;
    s.store.SetEnabled(s.hd, true);
    s.store.SetEnabled(s.sodsp, true);
    s.store.SetContext({});
    s.store.StartGame();
    const std::vector<SavedRule> saved = {
        {"hd.fixRandHeroRandCreatures", false, 0, "", 0},  // fixed for the game: restored
        {"hd.fixTavernRumours", false, 0, "", 5},          // changed during the game: the player's setting
        {"hd.sodReplay", false, 0, "", 0},                 // changeable, as the game started: the player's setting
        {"hd.mapGrid", false, 77, "", 5},                  // not a value of the option
        {"hd.spellBook", true, 0, "x", 5},                 // another type
        {"hd.noSuchRow", false, 0, "", 5},
        {"sodsp.disablePlague", false, 0, "", 5},  // SoD_SP's: always the player's setting
    };
    const auto changed = mod::RestoreRules(s.store, saved);
    CHECK_EQ(int(changed.size()), 1);
    CHECK(!s.out.hd.fixRandHeroRandCreatures && s.out.hd.fixTavernRumours);
    CHECK(s.out.hd.sodReplay && s.out.hd.mapGrid && s.out.hd.spellBook && s.out.sodsp.disablePlague);
    // the options of both groups can be changed in the game, the fixed one cannot
    CHECK(s.Set(s.sodsp, "disablePlague", false) && !s.out.sodsp.disablePlague);
    CHECK(s.Set(s.hd, "fixTavernRumours", false) && !s.out.hd.fixTavernRumours);
    CHECK(!s.Set(s.hd, "fixRandHeroRandCreatures", true));
    // the settings are untouched
    CHECK(s.store.Mod(s.hd).values[size_t(s.O(s.hd, "fixRandHeroRandCreatures"))].i == 1);
    // HD's options are the player's settings, as its ini: a change in the game stays after it and no save brings the old
    // value back
    CHECK(s.Set(s.hd, "quickCombat", false) && s.Set(s.hd, "skipMapMessages", false) && s.Set(s.hd, "mapGrid", false));
    CHECK(mod::RestoreRules(s.store, {{"hd.quickCombat", false, 1, "", 5}, {"hd.skipMapMessages", false, 1, "", 5}}).empty());
    s.store.EndGame();
    CHECK(s.store.Value(s.hd, s.O(s.hd, "quickCombat")).i == 0 && s.store.Value(s.hd, s.O(s.hd, "skipMapMessages")).i == 0);
    CHECK(s.store.Value(s.hd, s.O(s.hd, "mapGrid")).i == 0 && s.store.Value(s.hd, s.O(s.hd, "fixTavernRumours")).i == 0);
    CHECK(s.store.Value(s.hd, s.O(s.hd, "fixRandHeroRandCreatures")).i == 1);
    // a group that is off now stays off
    Store off;
    off.store.StartGame();
    CHECK(mod::RestoreRules(off.store, saved).empty());
    CHECK(!off.out.hd.loaded && !off.out.hd.fixTavernRumours);
}

// HD+'s marks of the visited universities in the foreign bytes (h3/save/hd_tail.h; against HD itself:
// HdMapRules_SaveTail).
TEST(SaveExtension_HdMarks) {
    const Bytes marks = {1, 0x80, 0, 5}, other = {7};
    CHECK(save::ReadHdMarks({}).empty());
    const Bytes fresh = save::WriteHdMarks({}, marks, 3);
    CHECK(save::ReadHdMarks(fresh) == marks);
    // the first dword is wzx_HW's chunk without blocks
    CHECK(fresh.size() > 8 && io::GetLe<uint32_t>(fresh.data()) == 0 && fresh[4] == 'H');
    // changed in place: what is not the marks stays
    Bytes chunk = {2, 0, 0, 0};  // two of wzx_HW's blocks, eight bytes each
    for (int i = 0; i < 16; ++i) chunk.push_back(uint8_t(0x40 + i));
    Bytes both = chunk;
    both.insert(both.end(), fresh.begin() + 4, fresh.end());
    both.push_back(0xaa);  // something behind it
    const Bytes changed = save::WriteHdMarks(both, other, 3);
    CHECK(save::ReadHdMarks(changed) == other);
    CHECK(changed.back() == 0xaa && Bytes(changed.begin(), changed.begin() + ptrdiff_t(chunk.size())) == chunk);
    CHECK_EQ(int(changed.size()), int(both.size() - marks.size() + other.size()));
    // only wzx_HW's chunk: the tail goes behind it
    const Bytes behind = save::WriteHdMarks(chunk, marks, 0);
    CHECK(save::ReadHdMarks(behind) == marks && Bytes(behind.begin(), behind.begin() + ptrdiff_t(chunk.size())) == chunk);
    // unknown bytes, a tail cut short: nothing is read, nothing is changed
    const Bytes unknown = {0xff, 0xff, 0xff, 0xff, 1, 2, 3};
    CHECK(save::ReadHdMarks(unknown).empty() && save::WriteHdMarks(unknown, marks, 0) == unknown);
    for (size_t n = 0; n < fresh.size(); ++n) CHECK(save::ReadHdMarks(Bytes(fresh.begin(), fresh.begin() + ptrdiff_t(n))).empty());
}
