// The options registry of the HD Mod / SoD_SP port (h3/mod/builtin_options.h, task HD-R): the two built-in groups
// load clean, every ported field of h3::mod::Options has one row, the store's values drive mod::Current() (switches,
// single changes, the combined presets), h3_mod.ini round trips, the game's copy fixes the rules, and a map's SoD_SP
// lock stays in force and locks its row.
#include <cstdio>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/mod_ini.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_dialog.h"
#include "h3/mod/sodsp_state.h"
#include "h3/res/text_color.h"
#include "h3/ui/layout.h"
#include "test.h"

using namespace h3::mod;

namespace {

// Every ported field (loaded is the group's switch, not a row). A new field of Options gets its row and its entry here.
const std::vector<bool Options::SodSp::*>& SodSpFields() {
    using S = Options::SodSp;
    static const std::vector<bool S::*> f = {
        &S::fixResourcesOverflow, &S::fixPrimaryOverflow, &S::movementBugs,        &S::vanish,
        &S::earthquake,           &S::enchantersFix,      &S::disablePlague,       &S::disableDoubleGrowth,
        &S::disableWeeklyGrowth,  &S::hireable,           &S::aiNecromancy,        &S::fastBattleBugs,
        &S::aiCheats,             &S::admiralBugFix,      &S::nagaBank,            &S::fixTurretBug,
        &S::fixCreaturesOverflow, &S::anchorBug,          &S::aiMagicMirror,       &S::qcOverflow,
        &S::development,          &S::eventBug,           &S::heroFusion,          &S::combatObstacles,
        &S::showHitPoints,        &S::showMoveSequence,   &S::combatCoordinates,   &S::combatRmbTextbox,
        &S::realKills,            &S::turboAnimation,     &S::combatAnimation,
        // block B3
        &S::adventureCoordinates, &S::aiMinimap,          &S::resourcesFormat,
        // block B2 part 2
        &S::spellDetails,
        // block C4 part 3
        &S::quickSpellPanel, &S::battleQueuePanel, &S::battleQueueText,
        // HD+ behind SoD_SP's options (hdPlus itself follows the group's switch)
        &S::originalRng, &S::creaturesSplit, &S::cloneBug, &S::berserkAi};
    return f;
}
const std::vector<std::string Options::SodSp::*>& SodSpColors() {
    using S = Options::SodSp;
    static const std::vector<std::string S::*> f = {&S::colorHitPoints, &S::colorKillAll, &S::colorKillSome,
                                                    &S::colorMoveSequence, &S::colorBattleCoord, &S::colorAdventureCoord};
    return f;
}
const std::vector<bool Options::Hd::*>& HdFields() {
    using H = Options::Hd;
    static const std::vector<bool H::*> f = {
        &H::fixRandHeroRandCreatures, &H::fixTavernRumours, &H::fixRmgStartingHeroInPrison, &H::fixRmgAnyUnknownErrors,
        &H::fixReplayAi7Days,         &H::sodReplay,        &H::sodTownPortalConfirm,        &H::sodHeroBoatDummy,
        &H::sodNewMapClearRecords,    &H::sodShipyardsOffMap, &H::sodCellGuards,           &H::asyncSounds,
        &H::mapRepair,
        &H::mapGrid, &H::skipMapMessages,
        // block B1
        &H::extCombatMgr, &H::askQuickBattle, &H::cursorShadowAlwaysOn,
        // block C4
        &H::bigCombatBar, &H::cosmeticCombatBar, &H::alwaysHeroInfo,
        // block B2
        &H::spellBook, &H::spellScroll,
        // block B6
        &H::textEditBox, &H::msgBoxDblClick, &H::mainMenuSysMenu, &H::clipCursor, &H::clipCursorToggle, &H::textColors,
        &H::fixFontHighlight, &H::fixFontNegativeShift,
        // block B5
        &H::extTownMgr, &H::quickArmyMode, &H::recruitAutoSet, &H::recruitAutoSetMax,
        &H::showAvailable, &H::fixTownQuickView,
        // block D1
        &H::commonFiles, &H::defFallback, &H::lodNotFoundOff, &H::textFilesBugs, &H::firstRunDefaults,
        // block B3
        &H::smoothWalk, &H::extAdvMgr, &H::replayOwnTurn, &H::advMovementHints, &H::townPortalDlg, &H::questLog,
        &H::battleSaver, &H::replayBattle, &H::quickCombat, &H::suits,
        &H::cosmetic, &H::sliderWheel, &H::restartCheck, &H::aiSwapper, &H::mapRules, &H::aiRules,
        // block B4
        &H::fixLobbyMapTime, &H::mapFolders, &H::mapFileNames, &H::fixMapsOver5000,
        &H::scenarioSetup, &H::renameRandomMaps, &H::randomMapRules, &H::computerHeroes, &H::hotSeatNames,
        &H::dayStampSaves, &H::fixLobbyArrows,
        // block C6
        &H::heroScreen, &H::levelUpWindow, &H::heroMeeting, &H::artMerchant, &H::fixMerchantBackpack,
        &H::kingdomDwellings, &H::extCombatOptions,
        &H::inviteHero};
    // musicPatch, newSoundLibs: no row (nothing to port; see BuiltinRows)
    return f;
}

const std::vector<bool Options::Ours::*>& OurFields() {
    using O = Options::Ours;
    static const std::vector<bool O::*> f = {&O::exchangeHeroes};
    return f;
}

// The original game but for our own mod, which is on by default (test_our_mod.cpp).
bool AllOff(const Options& o) {
    if (o.sodsp.loaded || o.sodsp.hdPlus) return false;
    if (o.hd.loaded || o.hd.plus) return false;  // block B0 part 3
    for (auto f : SodSpFields())
        if (o.sodsp.*f) return false;
    for (auto f : HdFields())
        if (o.hd.*f) return false;
    return true;
}

struct Fixture {
    h3::content::TextStore texts;
    ModStore store;
    Options out;
    int sodsp = -1, hd = -1;
    Fixture() {
        store.SetPackages(BuiltinPackages(), &texts);
        sodsp = store.Find(kSodSpGroupId);
        hd = store.Find(kHdGroupId);
        // as h3_game wires it (app/mods.cpp)
        store.Listen([this](int m, int o, ChangeReason) { ApplyBuiltinOption(store, m, o, out); },
                     [](int, ChangeReason) {});
        store.onActivation = [this](int, bool) { ApplyBuiltinOptions(store, out); };
        store.lockedBy = [this](int m, int o) { return BuiltinLockedBy(store, m, o); };
        ApplyBuiltinOptions(store, out);
    }
    int O(int m, const char* key) const { return store.Mod(m).pkg.decl.IndexOf(key); }
    static OptValue B(bool v) {
        OptValue x;
        x.i = v ? 1 : 0;
        return x;
    }
};

}  // namespace

TEST(BuiltinOptions_PackagesValid) {
    for (const std::string& p : BuiltinPackagesProblems()) std::printf("  %s\n", p.c_str());
    for (const std::string& s : BuiltinPackagesProblems()) test::Fail(__FILE__, __LINE__, s);
    const std::vector<ModPackage> packages = BuiltinPackages();
    CHECK_EQ(int(packages.size()), 3);
    for (const ModPackage& p : packages) {
        CHECK(!p.broken);
        CHECK(p.decl.builtin);
        CHECK_EQ(int(p.decl.defaultEnabled), int(p.decl.id == kOursGroupId));
        // both languages have every text
        CHECK(p.texts.count("en") && p.texts.count("ru"));
        if (p.texts.count("en") && p.texts.count("ru")) CHECK_EQ(p.texts.at("en").size(), p.texts.at("ru").size());
        for (const OptionDecl& o : p.decl.options) {
            CHECK(o.scope == Scope::kRule);
            CHECK(o.type == OptType::kBool || o.type == OptType::kColor);
            CHECK(o.def.i == 0);  // the default is the original's behaviour
            uint32_t rgb = 0;
            if (o.type == OptType::kColor) CHECK(ColorRgb(o.def.text, rgb));  // a colour's is the shipped one
        }
    }
}

TEST(BuiltinOptions_EveryFieldHasOneRow) {
    std::set<std::string> keys;
    int sodspRows = 0, hdRows = 0, ourRows = 0;
    for (const BuiltinRow& r : BuiltinRows()) {
        CHECK_EQ(int(r.sodsp != nullptr) + int(r.hd != nullptr) + int(r.ours != nullptr) + int(r.color != nullptr), 1);
        CHECK(keys.insert(std::string(r.group) + "." + r.key).second);
        sodspRows += r.sodsp != nullptr;
        hdRows += r.hd != nullptr;
        ourRows += r.ours != nullptr;
    }
    for (auto f : OurFields()) {
        int n = 0;
        for (const BuiltinRow& r : BuiltinRows()) n += r.ours == f;
        CHECK_EQ(n, 1);
    }
    CHECK_EQ(ourRows, int(OurFields().size()));
    for (auto f : SodSpFields()) {
        int n = 0;
        for (const BuiltinRow& r : BuiltinRows()) n += r.sodsp == f;
        CHECK_EQ(n, 1);
    }
    for (auto f : HdFields()) {
        int n = 0;
        for (const BuiltinRow& r : BuiltinRows()) n += r.hd == f;
        CHECK_EQ(n, 1);
    }
    for (auto f : SodSpColors()) {
        int n = 0;
        for (const BuiltinRow& r : BuiltinRows()) n += r.color == f;
        CHECK_EQ(n, 1);
    }
    CHECK_EQ(sodspRows, int(SodSpFields().size()));
    CHECK_EQ(hdRows, int(HdFields().size()));
    // each of SoD_SP's option bytes we port is a row (its map locks reach it)
    for (int i = 0; i < SodSpSession::kOptionCount; ++i) {
        if (!SodSpOptionField(i)) continue;
        bool found = false;
        for (const BuiltinRow& r : BuiltinRows()) found = found || BuiltinSodSpIndex(r) == i;
        CHECK(found);
    }
}

// The number SoD_SP's hint line gives the acting stack is 0 (SodSpMoveSequence, HdCombat_SodSpMoveSequence); the
// option's description called it 1.
TEST(BuiltinOptions_MoveSequenceNumbers) {
    int seen = 0;
    for (const ModPackage& p : BuiltinPackages())
        for (const auto& [language, texts] : p.texts)
            for (const auto& [key, text] : texts)
                if (key.find("showMoveSequence") != std::string::npos && text.find(": ") != std::string::npos) {
                    CHECK(text.find(": 0 ") != std::string::npos);
                    ++seen;
                }
    CHECK_EQ(seen, 2);
}

TEST(BuiltinOptions_DriveCurrent) {
    Fixture f;
    CHECK(f.sodsp >= 0 && f.hd >= 0);
    // the groups come first in the window's order, before any mod
    CHECK(f.store.Order().size() == 3 && f.store.Order()[2] == f.store.Find(kOursGroupId) && f.store.Order()[0] == f.sodsp && f.store.Order()[1] == f.hd);
    // off at the start: the original game, though the rows hold the shipped preset
    CHECK(!f.store.Active(f.sodsp) && !f.store.Active(f.hd));
    CHECK(AllOff(f.out));
    CHECK(f.store.Value(f.sodsp, f.O(f.sodsp, "disablePlague")).i == 1);
    CHECK(f.store.Mod(f.sodsp).preset == kSodSpShippedPreset);
    // SoD_SP on: the pack is loaded with its shipped values
    f.store.SetEnabled(f.sodsp, true);
    CHECK(f.out.sodsp.loaded);
    CHECK(f.out.sodsp.disablePlague && f.out.sodsp.fixResourcesOverflow && f.out.sodsp.anchorBug);
    CHECK(f.out.sodsp.fixPrimaryOverflow && f.out.sodsp.admiralBugFix && f.out.sodsp.heroFusion);
    CHECK(f.out.sodsp.enchantersFix && !f.out.sodsp.nagaBank && !f.out.sodsp.development);
    CHECK(!f.out.hd.fixTavernRumours);
    // one change, one field
    CHECK(f.store.Set(f.sodsp, f.O(f.sodsp, "heroFusion"), Fixture::B(false), ChangeReason::kUser));
    CHECK(!f.out.sodsp.heroFusion && f.out.sodsp.enchantersFix);
    CHECK(f.store.Set(f.sodsp, f.O(f.sodsp, "disablePlague"), Fixture::B(false), ChangeReason::kUser));
    CHECK(!f.out.sodsp.disablePlague);
    CHECK(f.store.Mod(f.sodsp).custom);
    // HD on
    f.store.SetEnabled(f.hd, true);
    // HD's preset: every field on but the quick battle question (off while HD+ is on), the cursor lock by Ctrl+Tab
    // (UI.ClipCursor's value 2: HD ships 1), and HD's own two town switches shipped off.
    using HdOpt = h3::mod::Options::Hd;
    for (auto fld : HdFields()) {
        const bool off = fld == &HdOpt::askQuickBattle || fld == &HdOpt::clipCursorToggle ||
                         fld == &HdOpt::quickArmyMode || fld == &HdOpt::recruitAutoSetMax ||
                         fld == &HdOpt::smoothWalk;
        CHECK_EQ(int(f.out.hd.*fld), int(!off));
    }
    CHECK(f.store.Value(f.hd, f.O(f.hd, "mapGrid")).i == 1);
    // off again: every field of the group off, the other group untouched
    f.store.SetEnabled(f.sodsp, false);
    CHECK(!f.out.sodsp.loaded && !f.out.sodsp.heroFusion && !f.out.sodsp.anchorBug);
    CHECK(f.out.hd.fixTavernRumours);
    // the row values stay for the next time
    f.store.SetEnabled(f.sodsp, true);
    CHECK(!f.out.sodsp.heroFusion && !f.out.sodsp.disablePlague);
    // Defaults brings the shipped values back
    f.store.RestoreDefaults(f.sodsp);
    CHECK(f.out.sodsp.heroFusion && f.out.sodsp.disablePlague);
}

// HD+'s handlers behind SoD_SP's options: with HD Mod alone nothing stands before them, with SoD_SP its gates do.
TEST(BuiltinOptions_HdPlusBehindGates) {
    Fixture f;
    const Options before = h3::mod::Current();
    using S = Options::SodSp;
    h3::mod::Current() = f.out;
    CHECK(!h3::mod::HdPlusBehind() && !h3::mod::HdPlusInPlaceOf(&S::originalRng));
    f.store.SetEnabled(f.hd, true);
    h3::mod::Current() = f.out;
    for (auto gate : {&S::originalRng, &S::combatObstacles, &S::creaturesSplit, &S::cloneBug, &S::berserkAi})
        CHECK(h3::mod::HdPlusInPlaceOf(gate));
    f.store.SetEnabled(f.sodsp, true);
    h3::mod::Current() = f.out;
    CHECK(h3::mod::HdPlusBehind());
    CHECK(!h3::mod::HdPlusInPlaceOf(&S::originalRng) && !h3::mod::HdPlusInPlaceOf(&S::combatObstacles));
    CHECK(h3::mod::HdPlusInPlaceOf(&S::cloneBug) && h3::mod::HdPlusInPlaceOf(&S::berserkAi));
    h3::mod::Current() = before;
}

// "Mods on" off is the original game (switched off, and HD Mod and SoD_SP stayed on).
TEST(BuiltinOptions_AllModsSwitch) {
    Fixture f;
    f.store.SetEnabled(f.hd, true), f.store.SetEnabled(f.sodsp, true);
    f.store.SetModsOn(false);
    CHECK(AllOff(f.out) && !f.store.Active(f.hd) && !f.store.Active(f.sodsp));
    IniFile ini;
    f.store.WriteIni(ini);
    Fixture g;
    g.store.ReadIni(ini, nullptr);
    ApplyBuiltinOptions(g.store, g.out);
    CHECK(AllOff(g.out));
    f.store.SetModsOn(true);  // each comes back as it was
    CHECK(f.out.sodsp.loaded && f.out.hd.loaded);
    // in a running game: from the next one
    f.store.StartGame();
    f.store.SetModsOn(false);
    CHECK(f.out.hd.loaded && f.store.Active(f.hd) && !f.store.Wanted(f.hd));
    f.store.EndGame();
    CHECK(AllOff(f.out));
}

// A settings file with the former set "Standard" (none): the values stay, "Defaults" gives the shipped ones.
TEST(BuiltinOptions_NoStandardSet) {
    IniFile ini;
    ini.Replace("Mod.hd", {{"Enabled", "1"}, {"Preset", ""}});
    Fixture f;
    f.store.ReadIni(ini, nullptr);
    ApplyBuiltinOptions(f.store, f.out);
    CHECK(f.store.Mod(f.hd).preset == kHdShippedPreset && f.store.Mod(f.hd).custom);
    CHECK(f.out.hd.loaded && !f.out.hd.fixTavernRumours);
    f.store.RestoreDefaults(f.hd);
    CHECK(f.out.hd.fixTavernRumours && !f.store.Mod(f.hd).custom);
}

// The two sets of a built-in group: as shipped and the player's own, which comes back; a map's lock is no difference.
TEST(BuiltinOptions_OwnSet) {
    Fixture f;
    f.store.SetEnabled(f.hd, true);
    const int rumours = f.O(f.hd, "fixTavernRumours"), guards = f.O(f.hd, "sodCellGuards");
    CHECK(!f.store.Custom(f.hd) && !f.store.HasOwn(f.hd));
    f.store.Set(f.hd, rumours, Fixture::B(false), ChangeReason::kUser);
    CHECK(f.store.Custom(f.hd));
    f.store.ApplyPreset(f.hd, kHdShippedPreset);
    CHECK(!f.store.Custom(f.hd) && f.store.HasOwn(f.hd) && f.out.hd.fixTavernRumours);
    IniFile ini;
    f.store.WriteIni(ini);
    Fixture g;
    g.store.ReadIni(ini, nullptr);
    ApplyBuiltinOptions(g.store, g.out);
    CHECK(!g.store.Custom(g.hd) && g.store.HasOwn(g.hd) && g.out.hd.fixTavernRumours);
    g.store.ApplyOwn(g.hd);
    CHECK(g.store.Custom(g.hd) && !g.out.hd.fixTavernRumours && g.out.hd.sodCellGuards);
    // with the shipped set in force: a change begins another own set, unless it makes the one put aside
    g.store.ApplyPreset(g.hd, kHdShippedPreset);
    CHECK(g.store.ReplacesOwn(g.hd, guards, Fixture::B(false)) && !g.store.ReplacesOwn(g.hd, guards, Fixture::B(true)));
    CHECK(!g.store.ReplacesOwn(g.hd, rumours, Fixture::B(false)));
    g.store.DropOwn(g.hd);
    CHECK(!g.store.HasOwn(g.hd) && !g.store.ReplacesOwn(g.hd, guards, Fixture::B(false)));
    g.store.Set(g.hd, rumours, Fixture::B(false), ChangeReason::kUser);
    CHECK(!g.store.ReplacesOwn(g.hd, guards, Fixture::B(false)));  // the own set is in force
    // a change nobody asked about (a key in a battle) leaves the set put aside, with the change in it
    {
        Fixture k;
        k.store.SetEnabled(k.hd, true);
        k.store.Set(k.hd, rumours, Fixture::B(false), ChangeReason::kUser);
        k.store.ApplyPreset(k.hd, kHdShippedPreset);
        k.store.Set(k.hd, guards, Fixture::B(false), ChangeReason::kUser);
        CHECK(k.store.Custom(k.hd) && k.out.hd.fixTavernRumours && !k.out.hd.sodCellGuards);
        IniFile kept;
        k.store.WriteIni(kept);
        Fixture r;
        r.store.ReadIni(kept, nullptr);
        ApplyBuiltinOptions(r.store, r.out);
        r.store.ApplyPreset(r.hd, kHdShippedPreset);
        CHECK(!r.store.Custom(r.hd) && r.out.hd.fixTavernRumours && r.out.hd.sodCellGuards);
        r.store.ApplyOwn(r.hd);
        CHECK(!r.out.hd.fixTavernRumours && !r.out.hd.sodCellGuards);
    }
    // changed and changed back: as shipped again
    g.store.Set(g.hd, rumours, Fixture::B(true), ChangeReason::kUser);
    CHECK(!g.store.Custom(g.hd));
    // a map locks an option at another value: Defaults leaves it and is Defaults still
    g.store.Set(g.hd, guards, Fixture::B(false), ChangeReason::kUser);
    g.store.Set(g.hd, rumours, Fixture::B(false), ChangeReason::kUser);
    g.store.lockedBy = [&](int m, int o) { return std::string(m == g.hd && o == guards ? "the map" : ""); };
    CHECK(g.store.Custom(g.hd));
    g.store.ApplyPreset(g.hd, kHdShippedPreset);
    CHECK(!g.store.Custom(g.hd) && g.out.hd.fixTavernRumours && !g.out.hd.sodCellGuards);
}

// Switched on for the first time a group is as shipped; changed, off and on again: as it was left.
TEST(BuiltinOptions_GroupSwitches) {
    Fixture f;
    CHECK(AllOff(f.out));
    f.store.SetEnabled(f.hd, true), f.store.SetEnabled(f.sodsp, true);
    CHECK(f.out.sodsp.loaded && f.out.sodsp.disableWeeklyGrowth && f.out.hd.sodCellGuards);
    f.store.Set(f.hd, f.O(f.hd, "fixTavernRumours"), Fixture::B(false), ChangeReason::kUser);
    f.store.SetEnabled(f.sodsp, false);
    CHECK(!f.out.sodsp.loaded && f.out.hd.loaded);
    f.store.SetEnabled(f.hd, false);
    CHECK(AllOff(f.out));
    f.store.SetEnabled(f.hd, true);
    CHECK(f.out.hd.sodCellGuards && !f.out.hd.fixTavernRumours);
}

// The set put aside and replaced while a game runs (the question answered with yes: DropOwn, then the change), with a
// restart after every step: the old set or the new one is always there, never the shipped one in place of both.
TEST(BuiltinOptions_OwnSetNeverLost) {
    for (const bool sodsp : {false, true})
        for (const bool multiplayer : {false, true}) {
            const auto group = [&](Fixture& f) { return sodsp ? f.sodsp : f.hd; };
            const auto restarted = [&](const Fixture& f, Fixture& r) {
                IniFile ini;
                f.store.WriteIni(ini);
                r.store.ReadIni(ini, nullptr);
                ApplyBuiltinOptions(r.store, r.out);
            };
            const char* const first = sodsp ? "disablePlague" : "fixTavernRumours";
            const char* const second = sodsp ? "disableDoubleGrowth" : "sodCellGuards";
            Fixture f;
            const int g = group(f), a = f.O(g, first), b = f.O(g, second);
            const int fixed = sodsp ? -1 : f.O(g, "fixRandHeroRandCreatures");  // closed while a game runs
            const std::string shipped = f.store.Mod(g).pkg.decl.defaultPreset;
            f.store.SetEnabled(g, true);
            CHECK(f.store.Set(g, a, Fixture::B(false), ChangeReason::kUser));
            if (fixed >= 0) CHECK(f.store.Set(g, fixed, Fixture::B(false), ChangeReason::kUser));
            ModContext c = f.store.Context();
            c.multiplayer = multiplayer;
            f.store.SetContext(c);
            f.store.StartGame();
            // back to the shipped set in the game: the own one waits, whole
            f.store.ApplyPreset(g, shipped);
            CHECK(!f.store.Custom(g) && f.store.HasOwn(g));
            CHECK_EQ(int(f.store.Value(g, a).i), multiplayer ? 0 : 1);  // a network game keeps its rules
            if (fixed >= 0) CHECK_EQ(int(f.store.Value(g, fixed).i), 0);
            {
                Fixture r;
                restarted(f, r);
                CHECK(!r.store.Custom(g) && r.store.HasOwn(g) && r.store.Value(g, a).i == 1);
                r.store.ApplyOwn(g);
                CHECK(r.store.Custom(g) && r.store.Value(g, a).i == 0);
                if (fixed >= 0) CHECK_EQ(int(r.store.Value(g, fixed).i), 0);
            }
            if (!multiplayer) {
                CHECK(f.store.ReplacesOwn(g, b, Fixture::B(false)));
                f.store.DropOwn(g);
                CHECK(f.store.Set(g, b, Fixture::B(false), ChangeReason::kUser));
            } else {
                CHECK(!f.store.Set(g, b, Fixture::B(false), ChangeReason::kUser) && f.store.HasOwn(g));
            }
            f.store.EndGame();
            Fixture r;
            restarted(f, r);
            r.store.StartGame();
            CHECK(multiplayer ? r.store.HasOwn(g) : r.store.Custom(g) && r.store.Value(g, b).i == 0 && r.store.Value(g, a).i == 1);
            CHECK(r.store.Custom(g) || r.store.HasOwn(g));
        }
}

TEST(BuiltinOptions_IniRoundTrip) {
    IniFile ini;
    {
        Fixture f;
        f.store.WriteIni(ini);
        // switched off groups write no Enabled key (the default is off)
        const IniFile::Section* s = ini.Find("Mod.sodsp");
        CHECK(s && !s->Find("Enabled"));
        f.store.SetEnabled(f.sodsp, true);
        f.store.Set(f.sodsp, f.O(f.sodsp, "nagaBank"), Fixture::B(true), ChangeReason::kUser);
        f.store.Set(f.sodsp, f.O(f.sodsp, "vanish"), Fixture::B(false), ChangeReason::kUser);
        f.store.WriteIni(ini);
        s = ini.Find("Mod.sodsp");
        CHECK(s && s->Find("Enabled") && *s->Find("Enabled") == "1");
    }
    Fixture g;
    g.store.ReadIni(ini);
    ApplyBuiltinOptions(g.store, g.out);
    CHECK(g.store.Active(g.sodsp) && !g.store.Active(g.hd));
    CHECK(g.out.sodsp.loaded && g.out.sodsp.nagaBank && !g.out.sodsp.vanish && g.out.sodsp.disablePlague);
    CHECK(g.store.Mod(g.sodsp).custom);
    // a bad value is reported and the option keeps its start value
    IniFile bad;
    bad.Parse("[Mod.sodsp]\nEnabled=1\n[Mod.sodsp.Rules]\nheroFusion=2\n");
    Fixture h;
    std::vector<std::string> log;
    h.store.ReadIni(bad, [&](const std::string& line) { log.push_back(line); });
    CHECK(!log.empty());
    // a file without the "every value" mark: the declared default, off
    CHECK(h.store.Value(h.sodsp, h.O(h.sodsp, "heroFusion")).i == 0);
}

TEST(BuiltinOptions_GameCopyAndLocks) {
    Fixture f;
    // a game started with SoD_SP resets its locks (SodSpResetOnGameStart)
    SodSpSession& session = SodSpSessionState();
    const SodSpSession saved = session;
    session.locks.fill(SodSpSession::kNotLocked);
    f.store.SetEnabled(f.sodsp, true);
    f.store.StartGame();
    const int plague = f.O(f.sodsp, "disablePlague"), resources = f.O(f.sodsp, "fixResourcesOverflow");
    // every SoD_SP option may change in a game (as in its own dialog); HD's creature rule may not
    f.store.SetEnabled(f.hd, true);
    for (size_t o = 0; o < f.store.Mod(f.sodsp).pkg.decl.options.size(); ++o)
        CHECK(f.store.Editable(f.sodsp, int(o)));
    CHECK(!f.store.Editable(f.hd, f.O(f.hd, "fixRandHeroRandCreatures")));
    CHECK(f.store.Editable(f.sodsp, resources));
    CHECK(f.store.Set(f.sodsp, resources, Fixture::B(false), ChangeReason::kMidGame));
    CHECK(!f.out.sodsp.fixResourcesOverflow);
    // the group's switch waits for the next game
    CHECK(f.store.SetEnabled(f.sodsp, false) == ModStore::SwitchTime::kNextGame);
    CHECK(f.out.sodsp.loaded);
    f.store.SetEnabled(f.sodsp, true);
    // a map's lock (SoD_SP option byte 0, DisablePlague) sets the option and locks its row
    session.locks[0] = 0;
    f.out.sodsp.disablePlague = false;  // as SodSpApplyLoadedEvent does
    CHECK(!BuiltinLockedBy(f.store, f.sodsp, plague).empty());
    CHECK(BuiltinLockedBy(f.store, f.sodsp, resources).empty());
    CHECK(f.store.Editable(f.sodsp, resources));
    // another change leaves the locked field as the map set it
    CHECK(f.store.Set(f.sodsp, resources, Fixture::B(true), ChangeReason::kMidGame));
    CHECK(f.out.sodsp.fixResourcesOverflow && !f.out.sodsp.disablePlague);
    // the locked option itself: closed, its field and the player's setting stay
    CHECK(!f.store.Editable(f.sodsp, plague));
    CHECK(!f.store.Set(f.sodsp, plague, Fixture::B(false), ChangeReason::kMidGame));
    f.store.RestoreDefaults(f.sodsp);
    CHECK(!f.out.sodsp.disablePlague);
    session = saved;
    f.store.EndGame();
    CHECK(f.store.Value(f.sodsp, resources).i == 1);
    CHECK(f.store.Value(f.sodsp, plague).i == 1);
}

// A change of an option of either group in a game is in force at once and is the setting: it stays after the game and
// after a restart.
TEST(BuiltinOptions_MidGameChangeKept) {
    IniFile ini;
    {
        Fixture f;
        f.store.SetEnabled(f.sodsp, true);
        f.store.SetEnabled(f.hd, true);
        f.store.StartGame();
        const int plague = f.O(f.sodsp, "disablePlague"), rumours = f.O(f.hd, "fixTavernRumours");
        CHECK(f.store.Set(f.sodsp, plague, Fixture::B(false), ChangeReason::kMidGame));
        CHECK(f.store.Set(f.hd, rumours, Fixture::B(false), ChangeReason::kMidGame));
        CHECK(!f.out.sodsp.disablePlague && !f.out.hd.fixTavernRumours);
        f.store.EndGame();
        CHECK(f.store.Value(f.sodsp, plague).i == 0);
        CHECK(f.store.Value(f.hd, rumours).i == 0);
        f.store.WriteIni(ini);
    }
    Fixture g;
    g.store.ReadIni(ini);
    ApplyBuiltinOptions(g.store, g.out);
    CHECK(!g.out.sodsp.disablePlague && g.out.sodsp.disableDoubleGrowth && !g.out.hd.fixTavernRumours);
    // a network or hot seat game: closed
    ModContext c = g.store.Context();
    c.multiplayer = true;
    g.store.SetContext(c);
    g.store.StartGame();
    const int plague = g.O(g.sodsp, "disablePlague");
    CHECK(!g.store.Editable(g.sodsp, plague));
    CHECK(!g.store.Set(g.sodsp, plague, Fixture::B(true), ChangeReason::kMidGame));
    CHECK(!g.out.sodsp.disablePlague);
    // but not the player's own two switches of the system options: in force, shown and kept
    for (const char* key : {"quickCombat", "skipMapMessages"}) {
        const int own = g.O(g.hd, key);
        CHECK(g.store.Set(g.hd, own, Fixture::B(false), ChangeReason::kUser));
        CHECK_EQ(int(g.store.Value(g.hd, own).i), 0);
    }
    CHECK(!g.out.hd.quickCombat && !g.out.hd.skipMapMessages);
    CHECK(!g.store.Editable(g.hd, g.O(g.hd, "fixTavernRumours")));
    g.store.EndGame();
    CHECK_EQ(int(g.store.Value(g.hd, g.O(g.hd, "quickCombat")).i), 0);
}

// HeroFusion's switch also writes the Border Gate's landing byte, as SoD_SP's dialog does.
TEST(BuiltinOptions_HeroFusionChange) {
    Fixture f;
    SodSpSession& session = SodSpSessionState();
    const SodSpSession savedSession = session;
    const Options savedOptions = Current();
    f.store.SetEnabled(f.sodsp, true);
    const int o = f.O(f.sodsp, "heroFusion");
    ChangeBuiltinOption(f.store, f.sodsp, o);
    CHECK(Current().sodsp.heroFusion);
    CHECK_EQ(int(session.fusionTraits), 1);
    f.store.Set(f.sodsp, o, Fixture::B(false), ChangeReason::kUser);
    ChangeBuiltinOption(f.store, f.sodsp, o);
    CHECK_EQ(int(session.fusionTraits), 0);
    Current() = savedOptions;
    session = savedSession;
}

// An option in development: never in force and not changeable, its stored value (the preset's or the player's) kept.
TEST(BuiltinOptions_InDevelopment) {
    // No row ships so now; the mark is put on a finished row here.
    for (const BuiltinRow& r : BuiltinRows()) CHECK(!r.inDevelopment);
    std::vector<ModPackage> packages = BuiltinPackages();
    for (ModPackage& p : packages)
        for (OptionDecl& o : p.decl.options)
            if (o.key == "mapGrid") o.inDevelopment = true;
    for (const char* stored : {"1", "0"}) {
        IniFile ini;
        ini.Parse(std::string("[Mod.hd]\nEnabled=1\nPreset=") + kHdShippedPreset +
                  "\nValues=all\n[Mod.hd.Rules]\nValues=all\nmapGrid=" + stored + "\n");
        Fixture f;
        f.store.SetPackages(packages, &f.texts);
        f.store.ReadIni(ini);
        ApplyBuiltinOptions(f.store, f.out);
        const int grid = f.O(f.hd, "mapGrid");
        CHECK(f.store.Active(f.hd) && f.out.hd.fixTavernRumours);
        CHECK(!f.out.hd.mapGrid);
        CHECK(!f.store.Editable(f.hd, grid));
        CHECK(!f.store.Set(f.hd, grid, Fixture::B(true), ChangeReason::kUser));
        CHECK(!f.out.hd.mapGrid && !f.store.DiffersFromDefault(f.hd, grid));
        IniFile out;
        f.store.WriteIni(out);
        const IniFile::Section* s = out.Find("Mod.hd.Rules");
        CHECK(s && s->Find("mapGrid") && *s->Find("mapGrid") == stored);
    }
}

namespace {

// HD Mod's folder of the reference stand (Reference/HD_Stand, not in the repository), looked for upwards from the
// sources: a worktree lies inside the main checkout. Empty: not here.
std::filesystem::path ShippedHdData() {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::path p = fs::path(H3_LANG_DIR); !p.empty(); p = p.parent_path()) {
        const fs::path d = p / "Reference" / "HD_Stand" / "game" / "_HD3_Data";
        if (fs::exists(d, ec)) return d;
        if (p == p.parent_path()) break;
    }
    return {};
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// "Key = value" and HD's "<Key> {choices} = value" lines into `out` (keys in lower case, the last one wins).
bool ReadShipped(const std::filesystem::path& file, std::map<std::string, std::string>& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    for (std::string line; std::getline(in, line);) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#') continue;
        std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key[0] == '<') key = key.substr(1, key.find('>') - 1);
        auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
        key.erase(std::remove_if(key.begin(), key.end(), space), key.end());
        value.erase(std::remove_if(value.begin(), value.end(), space), value.end());
        out[Lower(key)] = value;
    }
    return true;
}

}  // namespace

// The colours a colour option offers are ones the font's {~colour} tags know, in the same shade.
TEST(BuiltinOptions_ColourNamesDrawn) {
    for (const auto& [name, rgb] : GameTextColors()) {
        int found = 0;
        for (int i = 0; i < h3::res::kNamedTextColourCount; ++i)
            found += name == h3::res::kNamedTextColours[i].name && rgb == h3::res::kNamedTextColours[i].rgb;
        if (found != 1) std::printf("  %s: not a colour the font draws\n", name.c_str());
        CHECK_EQ(found, 1);
    }
}

// Every row's shipped value is the one of the mods' own files as they are shipped (never a player's edited ones).
// Compared: the preset's value, not the effective one (an option in development is off whatever the preset says).
TEST(BuiltinOptions_ShippedValues) {
    const std::filesystem::path data = ShippedHdData();
    if (data.empty()) SKIP("no Reference/HD_Stand");
    std::map<std::string, std::string> sodsp, hd;
    if (!ReadShipped(data / "Packs" / "SoD_SP 1.19.3.15" / "SoD_SP.ini", sodsp)) SKIP("no shipped SoD_SP.ini");
    if (!ReadShipped(data / "Settings" / "#default#default.ini", hd)) SKIP("no #default#default.ini");
    CHECK(ReadShipped(data / "Settings" / "#default#sod.ini", hd));  // overrides
    const std::map<std::string, std::string> hdKeys = {
        {"fixRandHeroRandCreatures", "Fix.Crit.RandHeroRandCreatures"},
        {"fixTavernRumours", "Fix.Crit.Tavern.Rumors"},
        {"fixRmgStartingHeroInPrison", "Fix.RMG.StartingHeroInPrison"},
        {"fixRmgAnyUnknownErrors", "Fix.Crit.RMG.AnyUnknownErrors"},
        {"fixReplayAi7Days", "Fix.Crit.ReplayTurn.AI7DaysExpireLose"},
        {"asyncSounds", "Sound.Async"},
        {"mapGrid", "UI.MapGrid"},
        {"skipMapMessages", "UI.AdvMgr.SkipMapMsgs"},
        {"extAdvMgr", "UI.Ext.AdvMgr"},
        {"advMovementHints", "UI.Ext.AdvMgr"},
        {"replayOwnTurn", "UI.ReplayOwnTurn"},
        {"townPortalDlg", "UI.Ext.TownPortalDlg"},
        {"cosmetic", "Fix.Cosmetic"},
        {"sliderWheel", "Misc.Misc"},
        {"restartCheck", "Misc.Misc"},
        {"battleSaver", "Misc.BattleSaver"},
        {"suits", "UI.Suits"},
        {"extCombatMgr", "UI.Ext.CombatMgr"},
        {"bigCombatBar", "UI.Ext.CombatMgr"},
        {"cosmeticCombatBar", "Fix.Cosmetic"},
        {"alwaysHeroInfo", "UI.Battle.ShowAlwaysHeroInfo"},
        {"cursorShadowAlwaysOn", "UI.CombatMgr.CursorShadowAlwaysOn"},
        {"spellBook", "UI.Ext.SpellBook"},
        {"spellScroll", "UI.Ext.SpellScroll"},
        {"textEditBox", "UI.Ext.TextEditBox"},
        {"msgBoxDblClick", "UI.MsgBox.DblClickSelect"},
        {"mainMenuSysMenu", "UI.MainMenu.ShowSysMenu"},
        {"clipCursor", "UI.ClipCursor"},
        {"fixFontHighlight", "Fix.Font.HighlightedText"},
        {"fixFontNegativeShift", "Fix.Font.NegativeShift"},
        {"extTownMgr", "UI.Ext.TownMgr"},
        {"quickArmy", "UI.QuickArmyManagementMode"},
        {"recruitAutoSet", "UI.RecruitDlg.AutoSet"},
        {"recruitAutoSetMax", "UI.RecruitDlg.AutoSet.Max"},
        {"showAvailable", "UI.Ext.TownMgr.AvailableInsteadGrowth"},
        {"fixTownQuickView", "Fix.Crit.MpNotMeTownQV"},
        {"fixLobbyMapTime", "Fix.Crit.ScenarioMgr.MapTime"},
        {"mapFolders", "UI.Ext.ScenarioMgr.Folders"},
        {"fixMapsOver5000", "Fix.Crit.MapsOver5000"},
        {"scenarioSetup", "UI.Ext.ScenarioMgr"},
        {"renameRandomMaps", "Misc.RenameRandMap"},
        {"dayStampSaves", "Misc.TournamentSaver"},
        {"fixLobbyArrows", "Fix.Cosmetic"},
        {"heroScreen", "UI.Ext.HeroDlg"},
        {"levelUpWindow", "UI.Ext.LvlUpDlg"},
        {"heroMeeting", "UI.Ext.SwapMgr"},
        {"artMerchant", "UI.Ext.ArtMerchantDlg"},
        {"fixMerchantBackpack", "Fix.Crit.ArtMerchantDlg.Backpack"},
        {"kingdomDwellings", "Fix.KingdomOverview.MultiDwelling"},
        {"extCombatOptions", "UI.Ext.CombatOptionsDlg"},
        {"defFallback", "Misc.Misc"},
        {"lodNotFoundOff", "Fix.LodNotFoundExeptionOff"},
        {"textFilesBugs", "Fix.Crit.TextFilesBugs"},
        {"firstRunDefaults", "Misc.Misc"},
        {"cosmetic", "Fix.Cosmetic"},
        {"sliderWheel", "Misc.Misc"},
        {"restartCheck", "Misc.Misc"},
        {"battleSaver", "Misc.BattleSaver"},
        {"suits", "UI.Suits"},
    };
    // no key in the files: HD.SoD's hooks without a setting (always on), AskQB (HD clears it while HD+ is on), the
    // pack H3.TextColor (loaded by default), UI.ClipCursor's value 2 (the files say 1)
    const std::map<std::string, bool> noKey = {
        {"sodReplay", true},         {"sodTownPortalConfirm", true}, {"sodHeroBoatDummy", true},
        {"sodNewMapClearRecords", true}, {"sodShipyardsOffMap", true},   {"sodCellGuards", true},
        {"mapRepair", true},
        {"askQuickBattle", false},       {"commonFiles", true},          {"textColors", true},
        {"clipCursorToggle", false},
        {"questLog", true},              {"replayBattle", true},        {"quickCombat", true},         {"mapFileNames", true},        {"aiSwapper", true},
        {"randomMapRules", true},        {"computerHeroes", true},       {"hotSeatNames", true},
        {"mapRules", true},              {"aiRules", true},
        {"inviteHero", true},  // our own default: the file has 0
        {"smoothWalk", false}};  // the file's 1 acts with an OpenGL output only
    CHECK(hd["hd+"] == "1");
    for (const BuiltinRow& r : BuiltinRows()) {
        if (r.ours) continue;  // no other mod's file has them
        const auto fixed = noKey.find(r.key);
        if (r.hd && fixed != noKey.end()) {
            CHECK_EQ(int(r.shipped), int(fixed->second));
            continue;
        }
        if (r.sodsp == &Options::SodSp::combatAnimation) {  // the pack H3.CombatAnimation, loaded beside SoD_SP
            CHECK(r.shipped);
            continue;
        }
        std::string key = r.key;
        if (r.color) key = key.substr(5);  // "color" + SoD_SP.ini's [color] key
        if (r.hd) {
            const auto it = hdKeys.find(r.key);
            if (it == hdKeys.end()) std::printf("  %s: name its key here\n", r.key);
            CHECK(it != hdKeys.end());
            if (it == hdKeys.end()) continue;
            key = it->second;
        }
        const auto& file = r.hd ? hd : sodsp;
        const auto value = file.find(Lower(key));
        if (value == file.end()) std::printf("  %s: no such key in the shipped file\n", key.c_str());
        CHECK(value != file.end());
        if (value == file.end()) continue;
        // UI.Ext.SwapMgr is 0, 1 or 2 (2: the higher window on a larger screen); the others 0 or 1.
        const bool on = value->second[0] == '1' || (r.hd && std::string("heroMeeting") == r.key && value->second[0] == '2');
        if (r.color) {
            CHECK(Lower(r.shippedColor) == Lower(value->second));
            continue;
        }
        if (r.shipped != on) std::printf("  %s: %d, the mod ships %d\n", r.key, r.shipped, on);
        CHECK_EQ(int(r.shipped), int(on));
    }
}

// SoD_SP's own option windows read and change the store the Mods window shows.
TEST(BuiltinOptions_SodSpDialog) {
    Fixture f;
    const Options savedOptions = Current();
    const SodSpSession savedSession = SodSpSessionState();
    SodSpSessionState() = SodSpSession();
    f.store.SetEnabled(f.sodsp, true);
    Current() = f.out;
    f.store.Listen([&f](int m, int o, ChangeReason) { ApplyBuiltinOption(f.store, m, o, Current()); }, [](int, ChangeReason) {});
    SodSpDialog dialog(f.store);
    int free = 0;
    for (int i = 0; i < SodSpDialog::kOptions; ++i) {
        const SodSpDialog::State state = dialog.StateOf(i);
        CHECK(state != SodSpDialog::State::kLocked);  // no map has locked anything
        const bool was = dialog.Value(i);
        CHECK_EQ(int(dialog.Flip(i)), int(state == SodSpDialog::State::kFree));
        if (state != SodSpDialog::State::kFree) continue;
        ++free;
        CHECK(dialog.Value(i) == !was);
        // The Mods window's side: the row of the same option.
        for (int o = 0; o < int(f.store.Mod(f.sodsp).pkg.decl.options.size()); ++o) {
            const BuiltinRow* row = BuiltinRowOf(f.store, f.sodsp, o);
            if (row && BuiltinSodSpIndex(*row) == i) CHECK_EQ(int(f.store.Value(f.sodsp, o).i), int(!was));
        }
        CHECK(dialog.Flip(i) && dialog.Value(i) == was);
    }
    CHECK(free >= 36);
    // The player's own set put aside: asked first, and "no" changes nothing.
    int flip = 0;
    while (dialog.StateOf(flip) != SodSpDialog::State::kFree) ++flip;
    int other = flip + 1;
    while (dialog.StateOf(other) != SodSpDialog::State::kFree) ++other;
    dialog.Flip(flip);
    f.store.RestoreDefaults(f.sodsp);
    int asked = 0;
    bool answer = false;
    dialog.replaceOwn = [&] { return ++asked, answer; };
    const bool before = dialog.Value(other);
    CHECK(!dialog.Flip(other) && asked == 1 && dialog.Value(other) == before && f.store.HasOwn(f.sodsp));
    answer = true;
    CHECK(dialog.Flip(other) && asked == 2 && dialog.Value(other) != before && !f.store.HasOwn(f.sodsp));
    CHECK(dialog.Flip(other) && asked == 2);
    // A map's lock: the value stays.
    SodSpSessionState().locks[33] = 1;
    CHECK(dialog.StateOf(33) == SodSpDialog::State::kLocked);
    CHECK(!dialog.Flip(33));
    // The colours: every name of the list, and no other word.
    CHECK_EQ(int(SodSpColourNames().size()), int(h3::res::kNamedTextColourCount));
    for (int i = 0; i < SodSpDialog::kColours; ++i)
        for (const std::string& name : SodSpColourNames()) {
            if (dialog.Colour(i) == name) continue;
            CHECK(dialog.SetColour(i, name));
            CHECK(dialog.Colour(i) == name);
            CHECK(SodSpColourNames()[size_t(SodSpColourPlace(SodSpColourNames(), name))] == name);
        }
    CHECK(!dialog.SetColour(0, "NoSuchColour"));
    CHECK_EQ(SodSpColourPlace(SodSpColourNames(), "NoSuchColour"), 0);
    Current() = savedOptions;
    SodSpSessionState() = savedSession;
}

// The round's number in the battle's log as wzx_HW writes it: a short line, and the English one, which runs over into the
// number's buffer (h3/mod/hdplus.h RoundLine).
TEST(Mod_HdPlusRoundLine) {
    using h3::mod::RoundLine;
    const std::string english = "The next round of combat begins.";
    CHECK(RoundLine("Next round", 1) == "Next round {(2)}");
    CHECK(RoundLine(english, 1) == "The next round of combat begins 2");
    CHECK(RoundLine(english, 9) == "The next round of combat begins 1010)}");
}

// HD+ stands behind five of SoD_SP's options, and is there with HD Mod alone too ("HD Mod as shipped"): no option of a
// SoD_SP that is off holds it back (h3/mod/hdplus.h).
TEST(BuiltinOptions_HdPlusWithoutSodSp) {
    Fixture f;
    const Options saved = h3::mod::Current();
    using S = Options::SodSp;
    const auto behind = [&] {
        h3::mod::Current() = f.out;
        int n = 0;
        for (bool Options::SodSp::*o : {&S::combatObstacles, &S::originalRng, &S::creaturesSplit, &S::cloneBug, &S::berserkAi})
            n += h3::mod::HdPlusInPlaceOf(o);
        return n;
    };
    CHECK_EQ(behind(), 0);  // the original
    f.store.SetEnabled(f.hd, true);
    CHECK_EQ(behind(), 5);
    f.store.SetEnabled(f.sodsp, true);
    CHECK_EQ(behind(), 2);  // SoD_SP as shipped: CloneBug and BerserkAI are off
    f.store.Set(f.sodsp, f.O(f.sodsp, "originalRng"), Fixture::B(false), ChangeReason::kUser);
    CHECK_EQ(behind(), 3);
    h3::mod::Current() = saved;
}
