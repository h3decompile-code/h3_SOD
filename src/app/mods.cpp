// h3_game's side of third-party mods (docs/mod-settings.md): the mods folder loaded at start, h3_mod.ini, the Mods
// window opened from the main menu and the system options window.
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/net.h"
#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/hd_packs.h"
#include "h3/mod/mod_capi.h"
#include "h3/mod/mod_keys.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/options.h"
#include "h3/mod/saved_rules.h"
#include "h3/mod/version.h"
#include "h3/save/hd_tail.h"
#include "h3/save/save_extension.h"
#include "h3/ui/mods/mods_window.h"
#include "h3/ui/mods/quick_panel.h"
#include "h3/ui/screens/sodsp_options_window.h"

namespace app {

namespace {

// game::isMultiplayer 0x4ce950 for the mod's handlers (h3::mod::Multiplayer): g_remoteOn or the hot seat
// (g_mpNetProtocol 3), read from the running h3_game.
App* g_multiplayerApp = nullptr;
bool GameIsMultiplayer() {
    if (!g_multiplayerApp) return false;
    const NetSession* net = FindNet(*g_multiplayerApp);
    return (net && net->RemoteOn()) || g_multiplayerApp->lobby.netProtocol == 3;
}

// The Mods window's entries for HD's pack folders.
std::vector<h3::mod::ModPackage> PackPackages(const std::string& gameDir) {
    return h3::mod::HdPackPackages(h3::content::Utf8FromPath(std::filesystem::path(gameDir + "\\_HD3_Data\\Packs")));
}

// Entries this version writes anew at every save. One of a newer entry version is not ours to replace.
bool OwnEntry(const h3::save::ExtensionEntry& e) {
    return e.id == h3::save::kModVersionEntry || (e.id == h3::save::kRulesEntry && e.version == h3::save::kRulesVersion);
}

std::vector<h3::save::SavedRule> LoadedRules(const h3::save::SaveTail& tail) {
    std::vector<h3::save::SavedRule> rules;
    for (const h3::save::ExtensionEntry& e : tail.entries)
        if (e.id == h3::save::kRulesEntry && h3::save::ReadRules(e, rules)) break;
    return rules;
}

// The day counted from the game's start, from 1.
uint32_t DayOfGame(const h3::map::GameDate& d) {
    constexpr uint32_t kDaysPerWeek = 7, kWeeksPerMonth = 4;
    return ((uint32_t(d.month) - 1) * kWeeksPerMonth + uint32_t(d.week) - 1) * kDaysPerWeek + d.day;
}

}  // namespace

void App::ApplyFileOptions() {
    using namespace h3::mod;
    // a store of the built-in groups and HD's packs: the mods' own store is filled by LoadMods, after the texts and
    // the data
    ModStore store;
    std::vector<ModPackage> packages = BuiltinPackages();
    for (ModPackage& p : PackPackages(opt.gameDir)) packages.push_back(std::move(p));
    store.SetPackages(std::move(packages), nullptr);
    const std::string ini = Utf8Path(DataFileToUpdate(opt.userDir, "h3_mod.ini"));
    // The player's first start (no h3_mod.ini) has HD Mod and SoD_SP on, with the values the mods come with. The tests'
    // and tools' runs begin as the original game.
    if (!store.LoadIniFile(ini, [](const std::string&) {}) && (!opt.Unattended() || opt.firstStart)) {
        for (const char* id : {kHdGroupId, kSodSpGroupId})
            if (const int m = store.Find(id); m >= 0) store.SetEnabled(m, true);
        Log(std::string("mods: the first start, HD Mod and SoD_SP are on") + (store.SaveIniFile(ini) ? "" : " (h3_mod.ini is not written)"));
        store.LoadIniFile(ini, [](const std::string&) {});  // the switches apply as at any start
    }
    h3::mod::Options read;
    ApplyBuiltinOptions(store, read);
    h3::mod::Options::Hd& hd = Current().hd;
    hd.commonFiles = read.hd.commonFiles;
    hd.cosmetic = read.hd.cosmetic;
    hd.defFallback = read.hd.defFallback;
    hd.lodNotFoundOff = read.hd.lodNotFoundOff;
    hd.textFilesBugs = read.hd.textFilesBugs;
    hd.firstRunDefaults = read.hd.firstRunDefaults;
    hd.plus = read.hd.plus;  // game.pal's colours
    const HdPackUse use = UseHdPacks(ActiveHdPacks(store));
    const auto add = [this](const std::vector<std::string>& folders, std::vector<std::string>& to, bool log) {
        for (const std::string& folder : folders) {
            try {
                to.push_back(h3::content::PathFromUtf8(folder).string());
            } catch (const std::system_error&) {
                if (log) Log("HD packs: " + folder + " - the folder's name is not in the system's code page, left out");
            }
        }
    };
    add(use.files, data.packFolders, true);
    add(use.archives, data.packArchiveFolders, false);
    Current().superRus = use.superRus;
    if (use.superRus) Log("HD packs: the Russian MegaPack's places (SUPER_RUS.DLL)");
}

void App::LoadMods() {
    using namespace h3::mod;
    // The mods: --mods, else H3SOD_Data\Mods in the game folder (release-1's <game>\Mods when only that one exists);
    // h3_mod.ini: H3SOD_Data's in the writable folder (release-1's loose one copied in first).
    const std::string folder = opt.modsDir.empty() ? DataFileToRead(opt.gameDir, "Mods") : opt.modsDir;
    modIniPath = Utf8Path(DataFileToUpdate(opt.userDir, "h3_mod.ini"));
    // The game's own groups SoD_SP and HD Mod first (h3/mod/builtin_options.h), then the mods of the folder.
    for (const std::string& p : BuiltinPackagesProblems()) Log("mods: built-in options: " + p);
    std::vector<ModPackage> packages = BuiltinPackages();
    std::vector<ModPackage> packs = PackPackages(opt.gameDir);
    const int ownEntries = int(packages.size() + packs.size());
    for (ModPackage& p : packs) packages.push_back(std::move(p));
    for (ModPackage& p : LoadModsFolder(Utf8Path(folder))) packages.push_back(std::move(p));
    for (const ModPackage& p : packages) {
        if (p.decl.builtin || (p.decl.hdPack && !p.broken)) continue;
        const std::string name = p.decl.id.empty() ? p.folder : p.decl.id + " " + p.decl.version;
        Log("mods: " + name + (p.broken ? " - disabled, the manifest has errors:" : " loaded"));
        for (const Diagnostic& d : p.diagnostics) Log("mods:   " + d.Text());
    }
    ModStore& store = Mods();
    store.SetPackages(std::move(packages), &h3::content::Texts());
    // a map's SoD_SP locks show as locked rows (and cannot be changed) while its game runs
    store.lockedBy = [&store](int m, int o) { return BuiltinLockedBy(store, m, o); };
    store.LoadIniFile(modIniPath, [this](const std::string& line) { Log(line); });
    // the runtime loads the active mods and follows the switches (no DLL loader yet: options only)
    modRuntime = std::make_unique<ModRuntime>(store, nullptr);
    modRuntime->Start();
    // The built-in groups drive the options in force: a group switching re-applies its fields, a changed value its
    // own field (a map's locks set other fields directly: they stay). Not in the headless stands: their tests set the
    // options and the game's mode themselves (the HD stand's probe).
    modsDriveOptions = !opt.headless || opt.headlessMods;
    if (modsDriveOptions) {
        DriveOptionsFromMods();
        Log(std::string("options: SoD_SP ") + (SodSpLoaded() ? "on" : "off"));
        banksAsRead = data.early.db.creatureBanks;  // as read: no option was in force at the read
    }
    FlushModLog();
    Log("mods: " + std::to_string(store.Count() - ownEntries) + " in " + folder + (store.ModsOn() ? "" : " (all off)"));
}

namespace {
// "<mod>=on", "<mod>=off", "<mod>.<option>=<value as h3_mod.ini writes it>": a recording's settings (app/recorder.h).
bool SetModOption(h3::mod::ModStore& store, const std::string& line, h3::mod::ChangeReason why) {
    using namespace h3::mod;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) return false;
    const std::string name = line.substr(0, eq), text = line.substr(eq + 1);
    if (const int m = store.Find(name); m >= 0) {
        store.SetEnabled(m, text == "on");
        return true;
    }
    const size_t dot = name.find('.');
    const int m = dot == std::string::npos ? -1 : store.Find(name.substr(0, dot));
    if (m < 0) return false;
    const auto& options = store.Mod(m).pkg.decl.options;
    for (size_t o = 0; o < options.size(); ++o) {
        OptValue value;
        if (options[o].key != name.substr(dot + 1)) continue;
        if (!ValueFromIni(options[o], text, value, nullptr)) return false;
        return store.Value(m, int(o)) == value || store.Set(m, int(o), value, why);
    }
    return false;
}
}  // namespace

void App::SetModOptions(const std::vector<std::string>& lines) {
    for (const std::string& line : lines)
        if (!SetModOption(h3::mod::Mods(), line, h3::mod::ChangeReason::kUser)) Log("mods: not set: " + line);
    FlushModLog();
}

void App::WriteModIni(const std::string& path, const std::vector<std::string>& lines) {
    using namespace h3::mod;
    ModStore store;
    std::vector<ModPackage> packages = BuiltinPackages();
    for (ModPackage& p : PackPackages(opt.gameDir)) packages.push_back(std::move(p));
    store.SetPackages(std::move(packages), nullptr);
    store.LoadIniFile(Utf8Path(path), [](const std::string&) {});
    for (const std::string& line : lines)
        if (!SetModOption(store, line, ChangeReason::kUser)) Log("mods: not known here: " + line);
    if (!store.SaveIniFile(Utf8Path(path))) Log("mods: cannot write " + path);
}

void App::DriveOptionsFromMods() {
    using namespace h3::mod;
    ModStore& store = Mods();
    std::function<void(int, bool)> runtimeActivation = store.onActivation;
    store.onActivation = [this, runtimeActivation, &store](int m, bool active) {
        if (runtimeActivation) runtimeActivation(m, active);
        if (!store.Mod(m).pkg.decl.builtin) return;
        const bool colours = Current().hd.plus;
        ApplyBuiltinGroup(store, m, Current());  // the others keep what a map's locks set
        if (Current().hd.plus != colours) RefreshTextColours();
    };
    store.Listen(
        [this, &store](int m, int o, ChangeReason why) {
            ChangeBuiltinOption(store, m, o);
            if (store.Context().inGame && (why == ChangeReason::kMidGame || why == ChangeReason::kPreset))
                ruleChangeDays[RuleId(store, m, o)] = DayOfGame(state.game.date);
        },
        [](int, ChangeReason) {});
    ApplyBuiltinOptions(store, Current());
    g_multiplayerApp = this;
    MultiplayerProbe() = GameIsMultiplayer;
}

void App::RefreshTextColours() {
    h3::res::RefreshTextColours(data.rc);
    if (h3::res::Palette565Resource* p = h3::res::LoadPalette565(data.rc, "game.pal")) {
        data.systemPalette = p->colors;
        data.rc.cache->Release(p);
    }
}

void App::EndModGame() {
    using namespace h3::mod;
    ModStore& store = Mods();
    if (!store.Context().inGame) return;
    if (!modsDriveOptions) {
        store.EndGame();
        return;
    }
    // What the game had of its own (a save's fixed option, a network game's rules) gives way to the player's settings. A
    // change the player made in the game is the setting already (ModDecl::keepMidGame), both values are the same.
    std::vector<std::pair<int, int>> changed;
    for (int m = 0; m < store.Count(); ++m) {
        const ModStore::ModState& s = store.Mod(m);
        if (!s.pkg.decl.builtin || s.gameRules.size() != s.values.size()) continue;
        for (size_t o = 0; o < s.values.size(); ++o)
            if (s.gameRules[o] != s.values[o]) changed.emplace_back(m, int(o));
    }
    store.EndGame();
    for (const auto& [m, o] : changed) ApplyBuiltinOption(store, m, o, Current());
}

void App::ModsBeforeGame() {
    using namespace h3::mod;
    ModStore& store = Mods();
    saveTail = {};
    ruleChangeDays.clear();
    if (!modsDriveOptions) return;  // the headless stands: the options stay as their tests set them
    EndModGame();
    ModContext c = store.Context();
    c.multiplayer = Multiplayer();
    store.SetContext(c);
    // switches that waited apply, and the rules are fixed for the game from here
    store.StartGame();
    UseNetRules();
    FlushModLog();
}

void App::SetNetRules(const std::vector<h3::save::SavedRule>& rules) {
    netRules = rules;
    UseNetRules();
}

void App::UseNetRules() {
    h3::mod::ModStore& store = h3::mod::Mods();
    if (netRules.empty() || !modsDriveOptions || !store.Context().inGame) return;
    std::string changed;
    for (const std::string& id : h3::mod::ApplyNetRules(store, netRules)) changed += " " + id;
    Log("net: the host's options:" + (changed.empty() ? " as the settings" : changed));
}

void App::TakeSaveTail(const std::vector<uint8_t>& afterGame) {
    using namespace h3::mod;
    ModStore& store = Mods();
    if (!modsDriveOptions || !BuiltinGroupOn(store)) return;
    saveTail = h3::save::ReadSaveTail(afterGame.data(), afterGame.size());
    if (!saveTail.foreign.empty())
        Log("save: " + std::to_string(saveTail.foreign.size()) + " bytes of HD Mod after the game's data, kept");
    // (whatever the rule: the save's own options come after it)
    state.game.visits.universities = h3::save::ReadHdMarks(saveTail.foreign);
    switch (saveTail.state) {
    case h3::save::ExtensionState::kNone: return;
    case h3::save::ExtensionState::kDamaged: Log("save: the mod version's data is damaged, not used"); return;
    case h3::save::ExtensionState::kNewer:
        Log("save: the mod version's data needs a newer version, not used, kept as it is");
        return;
    case h3::save::ExtensionState::kRead: break;
    }
    if (const h3::save::ExtensionEntry* version = h3::save::FindEntry(saveTail.entries, h3::save::kModVersionEntry))
        Log("save: written by the mod version " + std::string(version->data.begin(), version->data.end()));
    const std::vector<h3::save::SavedRule> rules = LoadedRules(saveTail);
    // (a network game's host gets them here, before its options go to the other players)
    if (rules.empty() || !netRules.empty()) return;
    for (const h3::save::SavedRule& r : rules)
        if (r.changedDay != 0) ruleChangeDays[OptionIdNow(r.id)] = r.changedDay;
    std::string changed;
    for (const std::string& id : RestoreRules(store, rules)) changed += " " + id;
    Log("save: the game's own options:" + (changed.empty() ? " as the settings" : changed));
}

std::vector<uint8_t> App::HdTailToWrite() const {
    if (!h3::mod::HdMapRules()) return saveTail.foreign;
    const std::vector<uint8_t>& marks = state.game.visits.universities;
    if (marks.empty() && saveTail.foreign.empty()) return {};
    return h3::save::WriteHdMarks(saveTail.foreign, marks, uint8_t(state.currentPlayer));
}

std::vector<uint8_t> App::SaveTailToWrite(bool transfer) const {
    using namespace h3::mod;
    const ModStore& store = Mods();
    if (!modsDriveOptions || !BuiltinGroupOn(store)) return {};
    if (transfer) return HdTailToWrite();  // HD's part is written inside game::save; ours has nothing for the players
    h3::save::SaveTail tail = saveTail;
    const std::string version = kModVersion;
    std::vector<h3::save::ExtensionEntry> entries = {
        {h3::save::kModVersionEntry, 1, std::vector<uint8_t>(version.begin(), version.end())},
        h3::save::WriteRules(CollectRules(store, Current(), ruleChangeDays, LoadedRules(saveTail)))};
    for (const h3::save::ExtensionEntry& e : saveTail.entries)
        if (!OwnEntry(e)) entries.push_back(e);
    tail.entries = std::move(entries);
    tail.foreign = HdTailToWrite();
    return h3::save::WriteSaveTail(tail);
}

void App::FlushModLog() {
    if (!modRuntime) return;
    for (const std::string& line : modRuntime->log) Log("mods: " + line);
    modRuntime->log.clear();
}

void App::SyncModContext() {
    // The rules of a running game are the game's copy (taken at the first look: saves do not carry mods' rules yet).
    h3::mod::ModStore& store = h3::mod::Mods();
    h3::mod::ModContext c = store.Context();
    c.multiplayer = h3::mod::Multiplayer();
    store.SetContext(c);
    if (gameReady && !store.Context().inGame) store.StartGame();
    if (!gameReady && store.Context().inGame) EndModGame();
}

void App::OpenModPanel(int mod, int panel) {
    h3::mod::ModStore& store = h3::mod::Mods();
    SyncModContext();
    h3::ui::mods::ModPanelSource source(store, mod, panel, h3::content::Texts().GameLanguage(),
                                        [this, &store] { return store.SaveIniFile(modIniPath); });
    const h3::ui::mods::PanelTexts texts{h3::content::CoreGameText("mods.panel.save"),
                                         h3::content::CoreGameText("mods.panel.saved")};
    source.ask = [this](const std::string& question) { return AskYesNo(question); };
    h3::ui::mods::RunQuickPanel(ui, source, texts);
}

bool App::OpenModPanelForKey(int scanCode) {
    h3::mod::KeyChord k;
    if (!h3::mod::ChordFromKey(scanCode, CurrentQualifiers(), k)) return false;
    // the game's own keys come first (answer 16): a chord the adventure screen uses opens no panel
    for (const h3::mod::GameHotKey& g : h3::mod::GameHotKeys())
        if (g.chord == k) return false;
    // ... nor SoD_SP's: F12 and Ctrl + F12 open its own windows (in a single player's game)
    constexpr int kKeyF12 = 0x58;
    const int held = CurrentQualifiers();
    if (scanCode == kKeyF12 && h3::mod::SodSpLoaded() && !h3::mod::Multiplayer() && (held == 0 || held == h3::ui::kModControl))
        return false;
    const auto panels = h3::mod::Mods().PanelsForKey(h3::mod::ChordText(k));
    if (panels.empty()) return false;
    OpenModPanel(panels.front().first, panels.front().second);  // load order: the first mod's panel
    return true;
}

void App::SetHdSwitch(const char* key, bool h3::mod::Options::Hd::*member, bool on, OwnSet own) {
    using namespace h3::mod;
    ModStore& store = Mods();
    const int hd = store.Find(kHdGroupId);
    const int o = hd >= 0 ? store.Mod(hd).pkg.decl.IndexOf(key) : -1;
    OptValue v;
    v.i = on ? 1 : 0;
    if (own == OwnSet::kAsk && o >= 0 && store.ReplacesOwn(hd, o, v)) {
        if (!AskYesNo(h3::content::CoreGameText("mods.preset.replace"))) return;
        store.DropOwn(hd);
    }
    std::string why;
    if (o < 0 || !store.Set(hd, o, v, ChangeReason::kUser, &why)) {
        Log(std::string("mods: ") + key + " not set" + (why.empty() ? std::string() : ": " + why));
        Current().hd.*member = on;  // the window's own state, as HD's variable
    } else if (!modsDriveOptions) {
        Current().hd.*member = on;
    }
    if (!modIniPath.empty() && !store.SaveIniFile(modIniPath)) Log("mods: cannot write " + modIniPath);
}

void App::SodSpOptions(bool colours, const std::function<void(int option)>& inBattle) {
    using namespace h3::mod;
    ModStore& store = Mods();
    SyncModContext();
    SodSpDialog dialog(store);
    dialog.replaceOwn = [this] { return AskYesNo(h3::content::CoreGameText("mods.preset.replace")); };
    h3::ui::screens::SodSpOptionsWorld w;
    w.dialog = &dialog;
    w.save = [this, &store] { return !modIniPath.empty() && store.SaveIniFile(modIniPath); };
    w.changed = inBattle;
    w.inBattle = bool(inBattle);
    w.pointerFrame = pointerFrame, w.pointerSet = pointerSet;
    VideoPause();
    h3::ui::screens::RunSodSpOptions(world, w, colours);
    VideoResume();
    FlushModLog();
}

bool App::AskYesNo(const std::string& question) {
    h3::ui::screens::NormalDialogArgs a;
    a.text = question;
    a.type = h3::ui::kMbYesNo;
    RunNormalDialog(a);
    return wm->dialogReturn == h3::ui::kReturnAccept;
}

void App::OpenModsWindow() {
    using namespace h3::mod;
    ModStore& store = Mods();
    SyncModContext();
    h3::ui::mods::ModsWindow w(ui, store, h3::content::Texts().GameLanguage());
    w.domainName = [this](const std::string& domain, const std::string& valueId) -> std::string {
        const std::vector<std::string>* values = DomainValues(domain);
        if (!values || !world.db) return "";
        const auto it = std::find(values->begin(), values->end(), valueId);
        if (it == values->end()) return "";
        const int line = int(it - values->begin());
        if (domain == "resource")
            return h3::ui::screens::TextLine(world.db->texts, h3::game::TextFileId::ResourceNames, line);
        if (domain == "terrain")
            return h3::ui::screens::TextLine(world.db->texts, h3::game::TextFileId::TerrainNames, line);
        return "";
    };
    // h3_mod.ini is written after every change (a quit with the window open keeps them)
    w.onChanged = [this, &store] {
        if (!store.SaveIniFile(modIniPath)) Log("mods: cannot write " + modIniPath);
    };
    // the wheel scrolls the option list (our own window; the original's read no wheel): the turns before it opened
    // are dropped
    platform.wheelDelta = 0;
    w.takeWheel = [this] { return platform.TakeWheelNotches(); };
    w.ask = [this](const std::string& question) { return AskYesNo(question); };
    if (!opt.headless) w.ShowOwnCheck(kOursGroupId, RecordingCheck());
    w.DoModal(false);
    FlushModLog();
}

}  // namespace app
