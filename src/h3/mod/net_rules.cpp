#include "h3/mod/net_rules.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <string_view>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/saved_rules.h"
#include "h3/mod/version.h"

namespace h3::mod {

namespace {

constexpr const char* kModsEntry = "net.mods";
constexpr uint16_t kModsVersion = 1;

// HD Mod's options that say nothing about the game's rules. An option missing here counts as a rule: a new one is
// passed on until somebody decides otherwise.
constexpr std::string_view kPersonalHd[] = {
    // files and folders
    "commonFiles", "defFallback", "lodNotFoundOff", "textFilesBugs", "firstRunDefaults", "mapFolders", "mapFileNames",
    "renameRandomMaps", "dayStampSaves", "battleSaver", "fixMapsOver5000", "fixLobbyMapTime", "restartCheck",
    // the menus and the scenario window: the host alone makes the map
    "scenarioSetup", "hotSeatNames", "fixLobbyArrows", "mainMenuSysMenu",
    // the sound, the pointer, the keyboard, the texts
    "asyncSounds", "cursorShadowAlwaysOn", "clipCursor", "clipCursorToggle", "sliderWheel", "textEditBox",
    "msgBoxDblClick", "textColors", "fixFontHighlight", "fixFontNegativeShift",
    // pictures and larger windows with the same choices
    "mapGrid", "extAdvMgr", "advMovementHints", "replayOwnTurn", "townPortalDlg", "questLog", "suits", "skipMapMessages",
    "bigCombatBar", "cosmeticCombatBar", "alwaysHeroInfo", "spellBook", "spellScroll", "cosmetic", "extTownMgr",
    "quickArmy", "recruitAutoSet", "recruitAutoSetMax", "showAvailable", "fixTownQuickView", "heroScreen",
    "levelUpWindow", "heroMeeting", "kingdomDwellings", "extCombatOptions"};

constexpr const char* kAskQuickBattle = "hd.askQuickBattle";
constexpr const char* kReplayBattle = "hd.replayBattle";

bool Everyones(const ModStore& store, int m) {
    const ModStore::ModState& s = store.Mod(m);
    return s.active && !s.pkg.broken && !s.pkg.decl.hdPack && !s.pkg.decl.clientOnly;
}

const save::SavedRule* FindRule(const std::vector<save::SavedRule>& rules, const std::string& id) {
    const auto it = std::find_if(rules.begin(), rules.end(), [&](const save::SavedRule& r) { return r.id == id; });
    return it == rules.end() ? nullptr : &*it;
}

// The option a rule names among the active mods; false when none has it.
bool FindOption(const ModStore& store, const std::string& ruleId, int& mod, int& option) {
    for (int m = 0; m < store.Count(); ++m) {
        if (!Everyones(store, m)) continue;
        const ModDecl& d = store.Mod(m).pkg.decl;
        if (ruleId.size() <= d.id.size() + 1 || ruleId.compare(0, d.id.size(), d.id) != 0 || ruleId[d.id.size()] != '.') continue;
        const int o = d.IndexOf(ruleId.substr(d.id.size() + 1));
        if (o < 0) continue;
        mod = m, option = o;
        return true;
    }
    return false;
}

std::string ModOfRule(const std::string& ruleId) { return ruleId.substr(0, ruleId.rfind('.')); }

std::string NameOf(const ModStore& store, const std::string& modId) {
    const int m = store.Find(modId);
    return m < 0 ? modId : store.ModName(m);
}

std::string ValueText(const ModStore& store, int m, int o, const save::SavedRule& r) {
    const OptionDecl& d = store.Mod(m).pkg.decl.options[size_t(o)];
    if (d.type == OptType::kBool) {
        const bool on = r.isText ? r.text != "0" : r.number != 0;
        return content::CoreText(on ? "net.options.on" : "net.options.off");
    }
    const std::string id = "option." + d.key + ".value." + r.text;
    if (r.isText) return store.HasText(m, id) ? store.Text(m, id) : r.text;
    return std::to_string(r.number);
}

}  // namespace

bool NetOptionsNeeded(const ModStore& store) {
    for (int m = 0; m < store.Count(); ++m)
        if (Everyones(store, m) && !store.Mod(m).pkg.decl.selfContained) return true;
    return false;
}

bool IsPersonalOption(const std::string& ruleId) {
    const std::string group = std::string(kHdGroupId) + ".";
    if (ruleId.compare(0, group.size(), group) != 0) return false;
    return std::find(std::begin(kPersonalHd), std::end(kPersonalHd), std::string_view(ruleId).substr(group.size())) !=
           std::end(kPersonalHd);
}

int PersonalOptionCount() { return int(std::size(kPersonalHd)); }

NetOptions CollectNetOptions(const ModStore& store, const Options& inForce) {
    NetOptions r;
    for (int m = 0; m < store.Count(); ++m) {
        if (!Everyones(store, m)) continue;
        const ModDecl& d = store.Mod(m).pkg.decl;
        r.mods.push_back({d.id, d.builtin ? std::string(kModVersion) : d.version});
        for (int o = 0; o < int(d.options.size()); ++o) {
            const OptionDecl& option = d.options[size_t(o)];
            if (option.scope != Scope::kRule || option.inDevelopment) continue;
            save::SavedRule rule;
            rule.id = RuleId(store, m, o);
            if (IsPersonalOption(rule.id)) continue;
            const BuiltinRow* row = BuiltinRowOf(store, m, o);
            if (row && row->hd) {
                rule.number = inForce.hd.*(row->hd);
            } else if (row && row->ours) {
                rule.number = inForce.ours.*(row->ours);
            } else {
                rule.isText = true;
                rule.text = ValueToIni(option, store.Value(m, o));
            }
            r.rules.push_back(std::move(rule));
        }
    }
    const save::SavedRule* replay = FindRule(r.rules, kReplayBattle);
    for (save::SavedRule& rule : r.rules)
        if (replay && rule.id == kAskQuickBattle) rule.number = replay->number == 0;
    return r;
}

// The save's chunk with two entries: "rules" and the mods (an id and a version each, ending in 0).
std::vector<uint8_t> WriteNetOptions(const NetOptions& options) {
    save::ExtensionEntry mods{kModsEntry, kModsVersion, {}};
    for (const NetMod& m : options.mods)
        for (const std::string* s : {&m.id, &m.version}) {
            mods.data.insert(mods.data.end(), s->begin(), s->end());
            mods.data.push_back(0);
        }
    return save::WriteExtension({save::WriteRules(options.rules), mods});
}

bool ReadNetOptions(const uint8_t* data, size_t size, NetOptions& options) {
    options = {};
    const save::SaveTail tail = save::ReadSaveTail(data, size);
    const save::ExtensionEntry* rules = save::FindEntry(tail.entries, save::kRulesEntry);
    const save::ExtensionEntry* mods = save::FindEntry(tail.entries, kModsEntry);
    if (tail.state != save::ExtensionState::kRead || !rules || !mods || mods->version != kModsVersion) return false;
    constexpr size_t kWordsOfMod = 2;  // the id and the version
    std::vector<std::string> words;
    std::string word;
    for (const uint8_t c : mods->data) {
        if (c) {
            word += char(c);
        } else {
            words.push_back(std::move(word));
            word.clear();
        }
    }
    if (!word.empty() || words.size() % kWordsOfMod != 0 || !save::ReadRules(*rules, options.rules)) return false;
    for (size_t i = 0; i < words.size(); i += kWordsOfMod) options.mods.push_back({words[i], words[i + 1]});
    return true;
}

NetComparison CompareNetOptions(const ModStore& store, const NetOptions& host, const NetOptions& own) {
    NetComparison r;
    std::vector<std::string> wrong;
    const auto lacks = [](const NetOptions& options, const NetMod& mod) {
        return std::none_of(options.mods.begin(), options.mods.end(),
                            [&](const NetMod& m) { return m.id == mod.id && m.version == mod.version; });
    };
    const auto add = [&](const std::string& id) {
        if (std::find(wrong.begin(), wrong.end(), id) == wrong.end()) wrong.push_back(id);
    };
    for (const NetMod& m : host.mods)
        if (lacks(own, m)) add(m.id);
    for (const NetMod& m : own.mods)
        if (lacks(host, m)) add(m.id);
    for (const save::SavedRule& h : host.rules) {
        const save::SavedRule* mine = FindRule(own.rules, h.id);
        if (!mine || mine->isText != h.isText) add(ModOfRule(h.id));
        else if (mine->number != h.number || mine->text != h.text) r.different.push_back({h.id, h, *mine});
    }
    for (const save::SavedRule& mine : own.rules)
        if (!FindRule(host.rules, mine.id)) add(ModOfRule(mine.id));
    for (const std::string& id : wrong) r.wrongMods.push_back(NameOf(store, id));
    return r;
}

std::string NetDifferenceText(const ModStore& store, const NetDifference& d) {
    int m = 0, o = 0;
    if (!FindOption(store, d.id, m, o)) return d.id;
    return content::CoreText("net.options.line", {{"option", store.Text(m, store.Mod(m).pkg.decl.options[size_t(o)].labelId)},
                                                  {"host", ValueText(store, m, o, d.host)},
                                                  {"own", ValueText(store, m, o, d.own)}});
}

std::vector<std::string> RecordedMods(const ModStore& store) {
    std::vector<std::string> list;
    for (int m = 0; m < store.Count(); ++m) {
        const ModDecl& d = store.Mod(m).pkg.decl;
        if (Everyones(store, m) && d.recordings != ModDecl::Recordings::kNone) list.push_back(d.id + " " + (d.builtin ? std::string(kModVersion) : d.version));
    }
    return list;
}

std::string RecordingForbiddenBy(const ModStore& store) {
    for (int m = 0; m < store.Count(); ++m) {
        const ModDecl& d = store.Mod(m).pkg.decl;
        if (Everyones(store, m) && !d.builtin && d.recordings == ModDecl::Recordings::kUnsaid) return store.ModName(m);
    }
    return "";
}

bool DescribeRule(const ModStore& store, const std::string& key, const std::string& value, RuleWords& out) {
    out = {};
    if (const int whole = store.Find(key); whole >= 0) {
        const ModDecl& d = store.Mod(whole).pkg.decl;
        if (d.hdPack || d.clientOnly) return false;
        out.name = out.mod = store.ModName(whole);
        out.value = content::CoreText(value == "on" ? "net.options.on" : "net.options.off");
        out.isDefault = d.builtin;  // a player's own mod is told of whenever it is on
        return true;
    }
    int m = 0, o = 0;
    if (IsPersonalOption(key) || !FindOption(store, key, m, o)) return false;
    const OptionDecl& option = store.Mod(m).pkg.decl.options[size_t(o)];
    if (option.scope != Scope::kRule || option.inDevelopment) return false;
    save::SavedRule rule;
    rule.id = key, rule.isText = true, rule.text = value;
    out.name = store.Text(m, option.labelId);
    out.value = ValueText(store, m, o, rule);
    out.mod = store.ModName(m);
    // Our own mod is on by default: usual is what it comes with. In the other groups it is the original's.
    const ModDecl& d = store.Mod(m).pkg.decl;
    out.isDefault = value == ValueToIni(option, d.builtin && d.defaultEnabled ? store.PresetValue(m, o, d.defaultPreset) : option.def);
    return true;
}

std::vector<std::string> ApplyNetRules(ModStore& store, const std::vector<save::SavedRule>& rules) {
    std::map<int, std::map<int, OptValue>> values;
    for (const save::SavedRule& r : rules) {
        int m = 0, o = 0;
        if (IsPersonalOption(r.id) || !FindOption(store, r.id, m, o)) continue;
        OptValue v = store.Value(m, o);
        if (!r.isText) v.i = r.number;
        else if (!ValueFromIni(store.Mod(m).pkg.decl.options[size_t(o)], r.text, v, nullptr)) continue;
        if (v != store.Value(m, o)) values[m][o] = v;
    }
    std::vector<std::string> changed;
    for (const auto& [m, set] : values)
        for (int o : store.LoadGameRules(m, set, ChangeReason::kNetwork)) changed.push_back(RuleId(store, m, o));
    return changed;
}

}  // namespace h3::mod
