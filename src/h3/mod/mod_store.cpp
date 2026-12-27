#include "h3/mod/mod_store.h"

#include <algorithm>
#include <map>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_keys.h"

namespace h3::mod {

namespace {

constexpr const char* kSettingsVersionKey = "SettingsVersion";
constexpr const char* kPresetKey = "Preset";
constexpr const char* kCustomKey = "Custom";
constexpr const char* kShowAdvancedKey = "ShowAdvanced";
// "Values=all": the section lists the value of every option its writer knew, so an option without a key was added
// since. A section without it is from before: it lists only the values that differed from the declared defaults.
constexpr const char* kValuesKey = "Values";
constexpr const char* kOwnPrefix = "Own.";  // + the option's key: its value in the player's own set, put aside
constexpr const char* kValuesAll = "all";
constexpr const char* kSectionPrefix = "Mod.";
constexpr const char* kRulesSuffix = ".Rules";
constexpr const char* kEnabledKey = "Enabled";
constexpr const char* kModsSection = "Mods";  // the global switch
constexpr const char* kPanelKeyPrefix = "Panel.";
constexpr const char* kPanelKeySuffix = ".Key";
constexpr const char* kGamePrefix = "game:";

std::string SectionName(const std::string& id, bool rules) { return kSectionPrefix + id + (rules ? kRulesSuffix : ""); }

// A JSON value of a migration's `set` step as the ini writes it.
std::string IniText(const json::Value& v) {
    if (v.IsBool()) return v.AsBool() ? "1" : "0";
    if (v.IsInt()) return std::to_string(v.AsInt());
    if (v.IsString()) return v.AsString();
    if (v.IsArray()) {
        std::string s;
        for (const json::Value& e : v.Elements()) s += (s.empty() ? "" : ", ") + e.AsString();
        return s;
    }
    return "";
}

// The built-in groups' options when their sections were last written without "Values=all" (master 786fe3c0). In such
// a file a missing key of these means "off"; every other option came later. Closed: new options are not added here.
constexpr const char* kSodSpBeforeValuesAll[] = {
    "disablePlague", "disableDoubleGrowth", "disableWeeklyGrowth", "fixResourcesOverflow", "fixPrimaryOverflow",
    "fixCreaturesOverflow", "qcOverflow", "movementBugs", "admiralBugFix", "heroFusion", "hireable", "eventBug",
    "nagaBank", "vanish", "earthquake", "enchantersFix", "anchorBug", "fixTurretBug", "aiCheats", "aiNecromancy",
    "fastBattleBugs", "aiMagicMirror", "development"};
constexpr const char* kHdBeforeValuesAll[] = {
    "fixRandHeroRandCreatures", "fixTavernRumours", "fixRmgStartingHeroInPrison", "fixRmgAnyUnknownErrors",
    "fixReplayAi7Days", "sodTownPortalConfirm", "sodReplay", "sodHeroBoatDummy", "sodNewMapClearRecords",
    "sodShipyardsOffMap", "sodCellGuards", "asyncSounds", "mapGrid", "skipMapMessages", "extCombatMgr",
    "askQuickBattle", "cursorShadowAlwaysOn", "spellBook"};

// Whether the writer of a section without "Values=all", at settings version `stored`, had the option: the lists above
// for the built-in groups; for a mod its `sinceVersion`, where an option renamed since counts as the old one.
bool ExistedInOldSection(const ModDecl& d, const OptionDecl& o, int stored) {
    auto in = [&](const auto& keys) {
        return std::any_of(std::begin(keys), std::end(keys), [&](const char* k) { return o.key == k; });
    };
    if (d.builtin && d.id == kSodSpGroupId) return in(kSodSpBeforeValuesAll);
    if (d.builtin && d.id == kHdGroupId) return in(kHdBeforeValuesAll);
    if (o.sinceVersion <= stored) return true;
    for (const Migration& m : d.migrations)
        if (m.from >= stored)
            for (const auto& [oldKey, newKey] : m.rename)
                if (newKey == o.key) return true;
    return false;
}

// The raw ini values of one section through the migration chain from `from` to the current settings version.
void Migrate(const ModDecl& d, int from, std::map<std::string, std::string>& raw) {
    for (const Migration& m : d.migrations) {
        if (m.from < from) continue;
        for (const auto& [oldKey, newKey] : m.rename) {
            std::map<std::string, std::string> moved;
            for (auto it = raw.begin(); it != raw.end();) {
                const std::string& k = it->first;
                if (k == oldKey || k.rfind(oldKey + ".", 0) == 0) {
                    moved[newKey + k.substr(oldKey.size())] = it->second;
                    it = raw.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto& [k, v] : moved) raw[k] = v;
        }
        for (const auto& [key, map] : m.mapValues) {
            auto it = raw.find(key);
            if (it == raw.end()) continue;
            std::string out, item;
            const std::string text = it->second + ",";
            for (const char c : text) {
                if (c != ',') {
                    if (c != ' ') item += c;
                    continue;
                }
                if (item.empty()) continue;
                auto mv = map.find(item);
                out += (out.empty() ? "" : ", ") + (mv == map.end() ? item : mv->second);
                item.clear();
            }
            it->second = out;
        }
        for (const auto& [key, factor] : m.multiply)
            if (auto it = raw.find(key); it != raw.end())
                it->second = std::to_string(std::atoll(it->second.c_str()) * factor);
        for (const auto& [key, delta] : m.add)
            if (auto it = raw.find(key); it != raw.end())
                it->second = std::to_string(std::atoll(it->second.c_str()) + delta);
        for (const auto& [key, value] : m.set) raw[key] = IniText(value);
        for (const std::string& key : m.drop) raw.erase(key);
        from = m.to;
    }
}

// The options that moved to another built-in group (MovedOptions): a file from before has them in the old one. Theirs is the
// player's value, in the old group's own set too. Not from the former set "Standard" (no preset): its values were nobody's choice.
IniFile WithMovedOptions(const IniFile& ini) {
    IniFile out = ini;
    for (const auto& [before, now] : MovedOptions()) {
        const size_t a = before.find('.'), b = now.find('.');
        const std::string key = before.substr(a + 1), home = SectionName(now.substr(0, b), true), newKey = now.substr(b + 1);
        const IniFile::Section* from = out.Find(SectionName(before.substr(0, a), true));
        const IniFile::Section* to = out.Find(home);
        const std::string* preset = from ? from->Find(kPresetKey) : nullptr;
        if (!preset || preset->empty() || (to && to->Find(newKey))) continue;
        const std::string *value = from->Find(key), *own = from->Find(kOwnPrefix + key);
        if (!value) continue;
        std::vector<std::pair<std::string, std::string>> values;
        if (to) values = to->values;
        else values = {{kSettingsVersionKey, "1"}, {kPresetKey, kOursShippedPreset}, {kValuesKey, kValuesAll}};
        values.emplace_back(newKey, *value);
        if (own && *own != *value) values.emplace_back(kOwnPrefix + newKey, *own);
        out.Replace(home, std::move(values));
    }
    return out;
}

}  // namespace

ModStore& Mods() {
    static ModStore store;
    return store;
}

void ModStore::SetPackages(std::vector<ModPackage> packages, content::TextStore* texts) {
    mods_.clear();
    texts_ = texts;
    for (ModPackage& p : packages) {
        ModState s;
        s.pkg = std::move(p);
        if (texts_ && !s.pkg.decl.id.empty()) {
            texts_->SetDefaultLanguage(s.pkg.decl.id, s.pkg.decl.defaultLanguage);
            for (const auto& [lang, t] : s.pkg.texts) texts_->AddTexts(s.pkg.decl.id, lang, t);
        }
        s.values.resize(s.pkg.decl.options.size());
        for (size_t o = 0; o < s.values.size(); ++o) s.values[o] = s.pkg.decl.options[o].def;
        for (const PanelDecl& panel : s.pkg.decl.panels) s.panelKeys.push_back(panel.hotkey);
        s.enabled = s.pkg.decl.defaultEnabled;
        s.active = s.activeAtStart = !s.pkg.broken && s.enabled && modsOn_;
        mods_.push_back(std::move(s));
    }
    for (int m = 0; m < Count(); ++m)
        if (!mods_[size_t(m)].pkg.broken) {
            // the start values: the default preset's (set directly: a mod that starts switched off, as the
            // built-in groups do, takes them too)
            ModState& s = mods_[size_t(m)];
            const std::string& dp = s.pkg.decl.defaultPreset;
            if (!dp.empty() && s.pkg.decl.FindPreset(dp)) {
                s.preset = dp;
                for (size_t o = 0; o < s.values.size(); ++o)
                    if (s.pkg.decl.options[o].type != OptType::kAction) s.values[o] = PresetValue(m, int(o), dp);
            }
            s.custom = false;
        }
}

int ModStore::Find(const std::string& modId) const {
    for (int m = 0; m < Count(); ++m)
        if (mods_[size_t(m)].pkg.decl.id == modId) return m;
    return -1;
}

bool ModStore::HasText(int m, const std::string& id) const {
    return texts_ && texts_->Find(mods_[size_t(m)].pkg.decl.id, id) != nullptr;
}

std::string ModStore::Text(int m, const std::string& id) const {
    const std::string& owner = mods_[size_t(m)].pkg.decl.id;
    if (!texts_ || owner.empty()) return id;
    const std::string* t = texts_->Find(owner, id);
    return t ? *t : id;
}

std::string ModStore::ModName(int m) const {
    const ModState& s = mods_[size_t(m)];
    if (s.pkg.decl.id.empty()) return content::Utf8FromPath(content::PathFromUtf8(s.pkg.folder).filename());
    return HasText(m, "mod.name") ? Text(m, "mod.name") : s.pkg.decl.id;
}

std::vector<int> ModStore::Order() const {
    std::vector<int> order(static_cast<size_t>(Count()));
    for (int m = 0; m < Count(); ++m) order[size_t(m)] = m;
    // the game's own groups first, in their declared order; then the mods by name
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const bool ba = mods_[size_t(a)].pkg.decl.builtin, bb = mods_[size_t(b)].pkg.decl.builtin;
        if (ba || bb) return ba && !bb;
        return ModName(a) < ModName(b);
    });
    return order;
}

OptValue& ModStore::Slot(int m, int o) {
    ModState& s = mods_[size_t(m)];
    if (context_.inGame && s.pkg.decl.options[size_t(o)].scope == Scope::kRule && !s.gameRules.empty())
        return s.gameRules[size_t(o)];
    return s.values[size_t(o)];
}

bool ModStore::SettingApart(int m, int o) const {
    const ModState& s = mods_[size_t(m)];
    const OptionDecl& d = s.pkg.decl.options[size_t(o)];
    if (!s.pkg.decl.keepMidGame || !context_.inGame || d.scope != Scope::kRule) return false;
    return !d.midGame || (context_.multiplayer && !d.keepMidGame);
}

const OptValue& ModStore::Setting(int m, int o) const {
    return SettingApart(m, o) ? mods_[size_t(m)].values[size_t(o)] : Value(m, o);
}

const OptValue& ModStore::Value(int m, int o) const { return const_cast<ModStore*>(this)->Slot(m, o); }

bool ModStore::Visible(int m, int o) const {
    const ModState& s = mods_[size_t(m)];
    const OptionDecl& d = s.pkg.decl.options[size_t(o)];
    if (d.visibility == Visibility::kHidden) return false;
    if (d.visibility == Visibility::kAdvanced && !s.showAdvanced) return false;
    return !d.visibleIf || Evaluate(m, *d.visibleIf);
}

bool ModStore::Enabled(int m, int o) const {
    const OptionDecl& d = mods_[size_t(m)].pkg.decl.options[size_t(o)];
    if (d.visibleIf && !Evaluate(m, *d.visibleIf)) return false;
    return !d.enabledIf || Evaluate(m, *d.enabledIf);
}

OptValue ModStore::Effective(int m, int o) const {
    const OptionDecl& d = mods_[size_t(m)].pkg.decl.options[size_t(o)];
    if (d.inDevelopment) return d.def;
    if (d.disabledValue && !Enabled(m, o)) return *d.disabledValue;
    return Value(m, o);
}

bool ModStore::Editable(int m, int o) const {
    const ModState& s = mods_[size_t(m)];
    if (s.pkg.broken || !s.active) return false;
    if (lockedBy && !lockedBy(m, o).empty()) return false;
    const OptionDecl& d = s.pkg.decl.options[size_t(o)];
    if (d.inDevelopment) return false;
    if (d.scope != Scope::kRule || !context_.inGame) return true;
    // a player's own switch (OptionDecl::keepMidGame) is nobody's rule: HD's system options turn it in every game
    return d.midGame && (d.keepMidGame || !context_.multiplayer);
}

bool ModStore::DiffersFromDefault(int m, int o) const {
    const OptionDecl& d = mods_[size_t(m)].pkg.decl.options[size_t(o)];
    return !d.inDevelopment && Value(m, o) != d.def;
}

void ModStore::Batch(int m, ChangeReason reason, const std::function<void()>& change) {
    const ModState& s = mods_[size_t(m)];
    const size_t n = s.pkg.decl.options.size();
    std::vector<OptValue> before(n), raw(n);
    std::vector<bool> enabledBefore(n);
    for (size_t o = 0; o < n; ++o) {
        before[o] = Effective(m, int(o));
        raw[o] = Value(m, int(o));
        enabledBefore[o] = Enabled(m, int(o));
    }
    const bool outer = !inBatch_;
    inBatch_ = true;
    change();
    std::vector<std::pair<int, ChangeReason>> changed;
    for (size_t o = 0; o < n; ++o) {
        const bool stored = Value(m, int(o)) != raw[o];
        if (stored)
            changed.emplace_back(int(o), reason);
        else if (Effective(m, int(o)) != before[o] || Enabled(m, int(o)) != enabledBefore[o])
            changed.emplace_back(int(o), ChangeReason::kCondition);
    }
    if (!outer) return;
    inBatch_ = false;
    if (changed.empty()) return;
    const std::vector<Listener> listeners = listeners_;  // a callback may subscribe or unsubscribe
    for (const auto& [o, r] : changed)
        for (const Listener& l : listeners)
            if (l.change) l.change(m, o, r);
    for (const Listener& l : listeners)
        if (l.batch) l.batch(m, reason);
}

bool ModStore::Set(int m, int o, const OptValue& v, ChangeReason reason, std::string* why) {
    if (m < 0 || m >= Count() || o < 0 || o >= int(mods_[size_t(m)].pkg.decl.options.size())) {
        if (why) *why = "no such option";
        return false;
    }
    ModState& s = mods_[size_t(m)];
    const OptionDecl& d = s.pkg.decl.options[size_t(o)];
    if (!Editable(m, o)) {
        if (why) *why = "the option cannot be changed now";
        return false;
    }
    if (d.type == OptType::kAction) {
        if (why) *why = "an action has no value";
        return false;
    }
    if (!ValueValid(d, v, why)) return false;
    if (Value(m, o) == v) return true;
    const ChangeReason r = context_.inGame && d.scope == Scope::kRule ? ChangeReason::kMidGame : reason;
    const std::vector<OptValue> before = s.gameRules;
    Batch(m, r, [&] {
        Slot(m, o) = v;
        KeepMidGame(m, before);
    });
    s.custom = true;
    // The set put aside follows the change: one made without DropOwn (a key in a battle, the mod's own code) loses nothing.
    if (TwoSets(m) && s.own.size() == s.values.size()) {
        s.own[size_t(o)] = v;
        const std::vector<int> all = AllOptions(m);
        if (std::all_of(all.begin(), all.end(), [&](int i) { return s.own[size_t(i)] == PresetValue(m, i, s.preset); })) DropOwn(m);
    }
    return true;
}

void ModStore::SetShowAdvanced(int m, bool on) { mods_[size_t(m)].showAdvanced = on; }

OptValue ModStore::PresetValue(int m, int o, const std::string& presetId) const {
    const ModDecl& d = mods_[size_t(m)].pkg.decl;
    const OptionDecl& od = d.options[size_t(o)];
    if (const Preset* p = d.FindPreset(presetId)) {
        auto it = p->values.find(od.key);
        if (it != p->values.end()) return it->second;
    }
    return od.def;
}

void ModStore::ApplyPreset(int m, const std::string& presetId) {
    ModState& s = mods_[size_t(m)];
    if (s.pkg.broken) return;
    if (Custom(m) && !(TwoSets(m) && HasOwn(m))) {  // a set already aside has the changes too (Set)
        s.own.clear();
        for (const int o : AllOptions(m)) s.own.push_back(Setting(m, o));
    }
    s.preset = s.pkg.decl.FindPreset(presetId) ? presetId : "";
    PutPreset(m, AllOptions(m));
    // a kept change is the setting itself: a locked option left at another value leaves the set changed
    s.custom = context_.inGame && s.pkg.decl.keepMidGame && OffPreset(m);
}

void ModStore::ApplyOwn(int m) {
    ModState& s = mods_[size_t(m)];
    if (s.pkg.broken || s.own.size() != s.values.size()) return;
    const std::vector<OptValue> own = s.own;
    PutValues(m, AllOptions(m), [&](int o) { return own[size_t(o)]; });
    s.custom = true;
}

bool ModStore::TwoSets(int m) const {
    const ModDecl& d = mods_[size_t(m)].pkg.decl;
    return d.builtin || d.presets.empty();
}

bool ModStore::ReplacesOwn(int m, int o, const OptValue& v) const {
    const ModState& s = mods_[size_t(m)];
    if (!TwoSets(m) || s.own.size() != s.values.size() || Custom(m) || Value(m, o) == v) return false;
    bool differs = false, same = true;  // from the set in force; as the change makes it
    for (const int i : AllOptions(m)) {
        if (s.pkg.decl.options[size_t(i)].type == OptType::kAction) continue;
        const OptValue &own = s.own[size_t(i)], &now = Setting(m, i);
        differs = differs || own != now;
        same = same && own == (i == o ? v : now);
    }
    return differs && !same;
}

std::vector<int> ModStore::AllOptions(int m) const {
    std::vector<int> all;
    for (size_t o = 0; o < mods_[size_t(m)].pkg.decl.options.size(); ++o) all.push_back(int(o));
    return all;
}

void ModStore::PutPreset(int m, const std::vector<int>& list) {
    PutValues(m, list, [&](int o) { return PresetValue(m, o, mods_[size_t(m)].preset); });
}

void ModStore::PutValues(int m, const std::vector<int>& list, const std::function<OptValue(int o)>& value) {
    ModState& s = mods_[size_t(m)];
    const std::vector<OptValue> before = s.gameRules;
    Batch(m, ChangeReason::kPreset, [&] {
        for (int o : list) {
            const OptionDecl& d = s.pkg.decl.options[size_t(o)];
            if (d.inDevelopment && s.active && !context_.inGame)
                s.values[size_t(o)] = value(o);
            else if (SettingApart(m, o) && s.active && !d.inDevelopment)
                s.values[size_t(o)] = value(o);  // the running game keeps its own
            else if (Editable(m, o))
                Slot(m, o) = value(o);
        }
        KeepMidGame(m, before);
    });
}

void ModStore::KeepMidGame(int m, const std::vector<OptValue>& before) {
    ModState& s = mods_[size_t(m)];
    if (!context_.inGame || before.size() != s.gameRules.size()) return;
    for (size_t o = 0; o < s.gameRules.size(); ++o) {
        const OptionDecl& d = s.pkg.decl.options[o];
        if ((s.pkg.decl.keepMidGame || d.keepMidGame) && d.scope == Scope::kRule && s.gameRules[o] != before[o])
            s.values[o] = s.gameRules[o];
    }
}

bool ModStore::OffPreset(int m) const {
    const ModState& s = mods_[size_t(m)];
    for (size_t o = 0; o < s.pkg.decl.options.size(); ++o)
        if (s.pkg.decl.options[o].type != OptType::kAction && (!lockedBy || lockedBy(m, int(o)).empty()) &&
            Setting(m, int(o)) != PresetValue(m, int(o), s.preset))
            return true;
    return false;
}

void ModStore::RestoreDefaults(int m) { ApplyPreset(m, mods_[size_t(m)].preset); }

void ModStore::RestoreDefaults(int m, const std::vector<int>& options) {
    ModState& s = mods_[size_t(m)];
    if (s.pkg.broken) return;
    const bool follows = Custom(m) && TwoSets(m) && s.own.size() == s.values.size();
    PutPreset(m, options);
    if (!OffPreset(m))
        s.custom = false;
    else if (follows)
        for (const int o : options) s.own[size_t(o)] = Setting(m, o);
}

void ModStore::StartGame() {
    // switches that waited for the next game apply first (the new game starts with them)
    context_.inGame = false;
    for (int m = 0; m < Count(); ++m) ApplySwitch(m, false);
    context_.inGame = true;
    for (int m = 0; m < Count(); ++m) {
        ModState& s = mods_[size_t(m)];
        if (s.pkg.broken || !s.pkg.decl.HasRules()) continue;
        Batch(m, ChangeReason::kGameStart, [&] { s.gameRules = s.values; });
    }
}

void ModStore::EndGame() {
    for (ModState& s : mods_) s.gameRules.clear();
    context_.inGame = false;
    for (int m = 0; m < Count(); ++m) ApplySwitch(m, false);
}

std::vector<int> ModStore::LoadGameRules(int m, const std::map<int, OptValue>& values, ChangeReason reason) {
    ModState& s = mods_[size_t(m)];
    std::vector<int> set;
    if (!context_.inGame || !s.active || s.gameRules.size() != s.pkg.decl.options.size()) return set;
    Batch(m, reason, [&] {
        for (const auto& [o, v] : values) {
            if (o < 0 || size_t(o) >= s.gameRules.size()) continue;
            const OptionDecl& d = s.pkg.decl.options[size_t(o)];
            if (d.scope != Scope::kRule || d.inDevelopment || !ValueValid(d, v, nullptr)) continue;
            s.gameRules[size_t(o)] = v;
            set.push_back(o);
        }
    });
    return set;
}

ModStore::SwitchTime ModStore::SwitchTimeOf(int m) const {
    const ModDecl& d = mods_[size_t(m)].pkg.decl;
    if (d.needsRestart) return SwitchTime::kRestart;
    if (!context_.inGame || !d.HasRules()) return SwitchTime::kNow;
    // SoD_SP and HD Mod are loaded or not at the original's start-up: never in a running game, even where every
    // option of the group may change. Our own mod goes by its options, as any mod.
    if (d.id == kSodSpGroupId || d.id == kHdGroupId) return SwitchTime::kNextGame;
    // a mod with rules switches during a game only where every rule of it may change mid-game (single player)
    const bool allMidGame = std::all_of(d.options.begin(), d.options.end(),
                                        [](const OptionDecl& o) { return o.scope != Scope::kRule || o.midGame; });
    return allMidGame && !context_.multiplayer ? SwitchTime::kNow : SwitchTime::kNextGame;
}

void ModStore::ApplySwitch(int m, bool force) {
    ModState& s = mods_[size_t(m)];
    const bool want = Wanted(m);
    if (want == s.active) return;
    // HD's packs are read at the next start; their entry opens for changes at once (ActiveHdPacks asks a store of its
    // own at the start)
    if (!force && !s.pkg.decl.hdPack && SwitchTimeOf(m) != SwitchTime::kNow) return;
    s.active = want;
    if (want && context_.inGame && s.pkg.decl.HasRules() && s.gameRules.empty()) s.gameRules = s.values;
    if (onActivation) onActivation(m, want);
}

ModStore::SwitchTime ModStore::SetEnabled(int m, bool on) {
    mods_[size_t(m)].enabled = on;
    const SwitchTime t = SwitchTimeOf(m);
    ApplySwitch(m, false);
    return t;
}

void ModStore::SetModsOn(bool on) {
    modsOn_ = on;
    for (int m = 0; m < Count(); ++m) ApplySwitch(m, false);
}

bool ModStore::SetPanelKey(int m, int panel, const std::string& chord) {
    ModState& s = mods_[size_t(m)];
    std::string norm;
    if (panel < 0 || panel >= int(s.panelKeys.size()) || (!chord.empty() && !NormalizeChord(chord, norm))) return false;
    s.panelKeys[size_t(panel)] = norm;
    return true;
}

std::vector<std::pair<int, int>> ModStore::PanelsForKey(const std::string& chord) const {
    std::vector<std::pair<int, int>> out;
    KeyChord want;
    if (!ParseChord(chord, want) || !want.scan) return out;
    for (int m = 0; m < Count(); ++m) {
        if (!Active(m)) continue;
        const ModState& s = mods_[size_t(m)];
        for (size_t p = 0; p < s.panelKeys.size(); ++p) {
            KeyChord k;
            if (ParseChord(s.panelKeys[p], k) && k.scan && k == want) out.emplace_back(m, int(p));
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> ModStore::Bindings() const {
    std::vector<std::pair<std::string, std::string>> out;
    for (int m = 0; m < Count(); ++m) {
        if (!Active(m)) continue;
        const ModState& s = mods_[size_t(m)];
        for (size_t o = 0; o < s.pkg.decl.options.size(); ++o)
            if (s.pkg.decl.options[o].type == OptType::kKey)
                out.emplace_back(s.pkg.decl.id + "." + s.pkg.decl.options[o].key, Value(m, int(o)).text);
        for (size_t p = 0; p < s.panelKeys.size(); ++p)
            out.emplace_back(s.pkg.decl.id + ".panel." + s.pkg.decl.panels[p].id, s.panelKeys[p]);
    }
    return out;
}

std::vector<std::string> ModStore::ChordConflicts(const std::string& chord, const std::string& self) const {
    std::vector<std::string> out;
    KeyChord mine;
    if (!ParseChord(chord, mine) || !mine.scan) return out;
    for (const GameHotKey& g : GameHotKeys())
        if (g.chord == mine) out.push_back(std::string(kGamePrefix) + g.what);
    for (const auto& [owner, text] : Bindings()) {
        KeyChord other;
        if (owner != self && ParseChord(text, other) && other == mine) out.push_back(owner);
    }
    return out;
}

std::vector<std::string> ModStore::PanelKeyConflicts(int m, int panel) const {
    const ModState& s = mods_[size_t(m)];
    return ChordConflicts(s.panelKeys[size_t(panel)], s.pkg.decl.id + ".panel." + s.pkg.decl.panels[size_t(panel)].id);
}

bool ModStore::OptionRef(int m, const std::string& ref, int& om, int& oo) const {
    const size_t dot = ref.find('.');
    if (dot == std::string::npos) {
        om = m;
        oo = mods_[size_t(m)].pkg.decl.IndexOf(ref);
        return oo >= 0;
    }
    om = Find(ref.substr(0, dot));
    if (om < 0 || !Active(om)) return false;
    oo = mods_[size_t(om)].pkg.decl.IndexOf(ref.substr(dot + 1));
    return oo >= 0;
}

bool ModStore::CompareOption(const OptionDecl& d, const OptValue& v, const Condition& c) const {
    if (c.kind == Condition::Kind::kContains) {
        const int k = d.IndexOf(c.operand.AsString());
        return d.type == OptType::kSet && k >= 0 && (v.mask & (uint64_t(1) << k)) != 0;
    }
    auto one = [&](const json::Value& x, int& cmp) {
        switch (d.type) {
        case OptType::kBool:
            if (!x.IsBool()) return false;
            cmp = v.i - (x.AsBool() ? 1 : 0);
            return true;
        case OptType::kInt:
            if (!x.IsInt()) return false;
            cmp = v.i < x.AsInt() ? -1 : (v.i > x.AsInt() ? 1 : 0);
            return true;
        case OptType::kEnum: {
            const int k = x.IsString() ? d.IndexOf(x.AsString()) : -1;
            if (k < 0) return false;
            cmp = v.i - k;
            return true;
        }
        case OptType::kKey:
        case OptType::kColor:
        case OptType::kFile:
            if (!x.IsString()) return false;
            cmp = v.text.compare(x.AsString());
            return true;
        default:
            return false;
        }
    };
    int cmp = 0;
    switch (c.op) {
    case Condition::Op::kIn:
    case Condition::Op::kNotIn: {
        bool found = false;
        for (const json::Value& x : c.operand.Elements())
            if (one(x, cmp) && cmp == 0) found = true;
        return c.op == Condition::Op::kIn ? found : !found;
    }
    default:
        break;
    }
    if (!one(c.operand, cmp)) return false;
    switch (c.op) {
    case Condition::Op::kEq:
        return cmp == 0;
    case Condition::Op::kNe:
        return cmp != 0;
    case Condition::Op::kLt:
        return cmp < 0;
    case Condition::Op::kLe:
        return cmp <= 0;
    case Condition::Op::kGt:
        return cmp > 0;
    case Condition::Op::kGe:
        return cmp >= 0;
    default:
        return false;
    }
}

bool ModStore::Evaluate(int m, const Condition& c) const {
    switch (c.kind) {
    case Condition::Kind::kTrue:
        return true;
    case Condition::Kind::kAll:
        return std::all_of(c.children.begin(), c.children.end(), [&](const Condition& x) { return Evaluate(m, x); });
    case Condition::Kind::kAny:
        return std::any_of(c.children.begin(), c.children.end(), [&](const Condition& x) { return Evaluate(m, x); });
    case Condition::Kind::kNot:
        return !c.children.empty() && !Evaluate(m, c.children.front());
    case Condition::Kind::kMod: {
        const int other = Find(c.mod);
        return other >= 0 && Active(other) && VersionMatches(mods_[size_t(other)].pkg.decl.version, c.version);
    }
    case Condition::Kind::kContext:
        if (c.context == "multiplayer") return context_.multiplayer;
        if (c.context == "lobby") return context_.lobby;
        if (c.context == "game") return context_.inGame;
        return !context_.inGame && !context_.lobby;
    case Condition::Kind::kCompare:
    case Condition::Kind::kContains: {
        int om = -1, oo = -1;
        if (OptionRef(m, c.option, om, oo))
            return CompareOption(mods_[size_t(om)].pkg.decl.options[size_t(oo)], Effective(om, oo), c);
        // a built-in option
        json::Value v;
        if (!builtin || !builtin(c.option, v)) return false;
        if (c.kind == Condition::Kind::kContains) return false;
        const bool eq = v == c.operand;
        switch (c.op) {
        case Condition::Op::kEq:
            return eq;
        case Condition::Op::kNe:
            return !eq;
        case Condition::Op::kLt:
            return v.IsInt() && c.operand.IsInt() && v.AsInt() < c.operand.AsInt();
        case Condition::Op::kLe:
            return v.IsInt() && c.operand.IsInt() && v.AsInt() <= c.operand.AsInt();
        case Condition::Op::kGt:
            return v.IsInt() && c.operand.IsInt() && v.AsInt() > c.operand.AsInt();
        case Condition::Op::kGe:
            return v.IsInt() && c.operand.IsInt() && v.AsInt() >= c.operand.AsInt();
        case Condition::Op::kIn:
        case Condition::Op::kNotIn: {
            const auto& els = c.operand.Elements();
            const bool found = std::find(els.begin(), els.end(), v) != els.end();
            return c.op == Condition::Op::kIn ? found : !found;
        }
        }
        return false;
    }
    }
    return false;
}

std::vector<const Constraint*> ModStore::Violated(int m) const {
    std::vector<const Constraint*> out;
    if (!Active(m)) return out;
    for (const Constraint& c : mods_[size_t(m)].pkg.decl.constraints)
        if (Evaluate(m, c.when) && (!c.require || !Evaluate(m, *c.require))) out.push_back(&c);
    return out;
}

int ModStore::Listen(ChangeFn change, BatchFn batch) {
    listeners_.push_back({nextToken_, std::move(change), std::move(batch)});
    return nextToken_++;
}

void ModStore::Unlisten(int token) {
    listeners_.erase(
        std::remove_if(listeners_.begin(), listeners_.end(), [&](const Listener& l) { return l.token == token; }),
        listeners_.end());
    actions_.erase(
        std::remove_if(actions_.begin(), actions_.end(), [&](const ActionListener& l) { return l.token == token; }),
        actions_.end());
}

int ModStore::ListenActions(ActionFn fn) {
    actions_.push_back({nextToken_, std::move(fn)});
    return nextToken_++;
}

void ModStore::Press(int m, int o) {
    const std::vector<ActionListener> listeners = actions_;
    for (const ActionListener& l : listeners) l.fn(m, o);
}

std::vector<std::string> ModStore::KeyConflicts(int m, int o) const {
    const ModState& s = mods_[size_t(m)];
    return ChordConflicts(Value(m, o).text, s.pkg.decl.id + "." + s.pkg.decl.options[size_t(o)].key);
}

void ModStore::ApplyIniValues(int m, const IniFile::Section* section, bool rules, int storedVersion,
                              const std::function<void(const std::string&)>& log) {
    ModState& s = mods_[size_t(m)];
    const ModDecl& d = s.pkg.decl;
    std::map<std::string, std::string> raw;
    if (section)
        for (const auto& [k, v] : section->values)
            if (k != kSettingsVersionKey && k != kPresetKey && k != kCustomKey && k != kShowAdvancedKey &&
                k != kEnabledKey && k != kValuesKey && k.rfind(kOwnPrefix, 0) != 0 && k.rfind(kPanelKeyPrefix, 0) != 0)
                raw[k] = v;
    if (storedVersion < d.settingsVersion) Migrate(d, storedVersion, raw);
    const std::string* values = section ? section->Find(kValuesKey) : nullptr;
    const bool all = values && *values == kValuesAll;
    for (size_t o = 0; o < d.options.size(); ++o) {
        const OptionDecl& od = d.options[o];
        if ((od.scope == Scope::kRule) != rules || od.type == OptType::kAction) continue;
        // an option the file does not know takes the selected preset's value; the others start from the declared
        // default (a missing key of an old section, the cells of a table that are not listed)
        const std::string cells = od.key + ".";
        const auto cell0 = raw.lower_bound(cells);
        const bool listed = raw.count(od.key) || (cell0 != raw.end() && cell0->first.rfind(cells, 0) == 0);
        if (!listed && (!section || all || !ExistedInOldSection(d, od, storedVersion))) {
            s.values[o] = PresetValue(m, int(o), s.preset);
            continue;
        }
        OptValue v = od.def;
        if (od.type == OptType::kTable) {
            const std::string prefix = od.key + ".";
            for (auto it = raw.lower_bound(prefix); it != raw.end() && it->first.rfind(prefix, 0) == 0; ++it) {
                char* end = nullptr;
                const long cell = std::strtol(it->second.c_str(), &end, 0);
                v.cells[it->first.substr(prefix.size())] = int32_t(cell);
            }
        } else if (auto it = raw.find(od.key); it != raw.end()) {
            std::string why;
            OptValue parsed;
            if (ValueFromIni(od, it->second, parsed, &why)) {
                v = parsed;
            } else {
                const std::string problem = SectionName(d.id, rules) + " " + od.key + "=" + it->second + ": " + why +
                                            " (the default is used)";
                s.iniProblems.push_back(problem);
                if (log) log("mods: " + problem);
            }
        }
        std::string why;
        if (!ValueValid(od, v, &why)) {
            s.iniProblems.push_back(SectionName(d.id, rules) + " " + od.key + ": " + why);
            v = od.def;
        }
        s.values[o] = v;
    }
}

void ModStore::ReadIni(const IniFile& file, const std::function<void(const std::string&)>& log) {
    const IniFile ini = WithMovedOptions(file);
    const IniFile::Section* global = ini.Find(kModsSection);
    const std::string* globalOn = global ? global->Find(kEnabledKey) : nullptr;
    modsOn_ = !globalOn || *globalOn != "0";
    for (int m = 0; m < Count(); ++m) {
        ModState& s = mods_[size_t(m)];
        if (s.pkg.broken) continue;
        const ModDecl& d = s.pkg.decl;
        const IniFile::Section* ui = ini.Find(SectionName(d.id, false));
        const IniFile::Section* rules = ini.Find(SectionName(d.id, true));
        // the switch and the panels' hotkeys; at start-up every switch applies at once (nothing is loaded yet)
        const std::string* on = ui ? ui->Find(kEnabledKey) : nullptr;
        s.enabled = on ? *on != "0" : d.defaultEnabled;
        s.active = s.activeAtStart = s.enabled && modsOn_;
        for (size_t p = 0; p < d.panels.size(); ++p) {
            const std::string* key = ui ? ui->Find(kPanelKeyPrefix + d.panels[p].id + kPanelKeySuffix) : nullptr;
            std::string norm;
            if (key && (key->empty() || NormalizeChord(*key, norm))) s.panelKeys[p] = norm;
        }
        if (!ui && !rules) continue;  // a new mod keeps its start values (the default preset)
        s.iniProblems.clear();
        auto version = [&](const IniFile::Section* sec) {
            const std::string* v = sec ? sec->Find(kSettingsVersionKey) : nullptr;
            return v ? std::max(1, std::atoi(v->c_str())) : d.settingsVersion;
        };
        if (version(ui) > d.settingsVersion || version(rules) > d.settingsVersion) {
            const std::string problem = d.id + ": the ini was written by a newer version of the mod";
            s.iniProblems.push_back(problem);
            if (log) log("mods: " + problem);
        }
        const IniFile::Section* first = ui ? ui : rules;
        const std::string* preset = first->Find(kPresetKey);
        s.preset = preset && d.FindPreset(*preset) ? *preset : "";  // before the values: a new option takes its value
        ApplyIniValues(m, ui, false, version(ui), log);
        ApplyIniValues(m, rules, true, version(rules), log);
        // HD Mod and SoD_SP have one set, the shipped one: "Standard" (every option as in the original) is the mod
        // switched off. A file that says it keeps its values, as changes of the shipped set.
        if (d.builtin && s.preset.empty()) s.preset = d.defaultPreset;
        const std::string* custom = first->Find(kCustomKey);
        // also when a preset has other values than when the file was written: the stored ones win
        s.custom = (custom && *custom == "1") || OffPreset(m);
        s.own.clear();
        for (const IniFile::Section* section : {ui, rules})
            for (size_t o = 0; section && o < d.options.size(); ++o) {
                const std::string* text = section->Find(kOwnPrefix + d.options[o].key);
                OptValue v;
                if (!text || !ValueFromIni(d.options[o], *text, v, nullptr) || !ValueValid(d.options[o], v, nullptr)) continue;
                if (s.own.empty())  // an option without a value of its own there: the preset's
                    for (const int i : AllOptions(m)) s.own.push_back(PresetValue(m, i, s.preset));
                s.own[o] = v;
            }
        const std::string* adv = ui ? ui->Find(kShowAdvancedKey) : nullptr;
        s.showAdvanced = adv && *adv == "1";
    }
}

void ModStore::WriteIni(IniFile& ini) const {
    if (!modsOn_ || ini.Find(kModsSection)) ini.Replace(kModsSection, {{kEnabledKey, modsOn_ ? "1" : "0"}});
    for (const ModState& s : mods_) {
        if (s.pkg.broken) continue;
        const ModDecl& d = s.pkg.decl;
        for (const bool rules : {false, true}) {
            if (rules && !d.HasRules()) continue;
            std::vector<std::pair<std::string, std::string>> values;
            values.emplace_back(kSettingsVersionKey, std::to_string(d.settingsVersion));
            values.emplace_back(kPresetKey, s.preset);
            if (s.custom) values.emplace_back(kCustomKey, "1");
            if (!rules && s.showAdvanced) values.emplace_back(kShowAdvancedKey, "1");
            if (!rules && s.enabled != d.defaultEnabled) values.emplace_back(kEnabledKey, s.enabled ? "1" : "0");
            if (!rules)
                for (size_t p = 0; p < d.panels.size(); ++p)
                    if (s.panelKeys[p] != d.panels[p].hotkey)
                        values.emplace_back(kPanelKeyPrefix + d.panels[p].id + kPanelKeySuffix, s.panelKeys[p]);
            // every value, the defaults too: "switched off" must differ from "not known yet"
            values.emplace_back(kValuesKey, kValuesAll);
            for (size_t o = 0; o < d.options.size(); ++o) {
                const OptionDecl& od = d.options[o];
                if ((od.scope == Scope::kRule) != rules || od.type == OptType::kAction) continue;
                const OptValue& v = s.values[o];
                if (od.type == OptType::kTable) {
                    // the table's own key (the number of cells) lists a table without changed cells too
                    values.emplace_back(od.key, std::to_string(v.cells.size()));
                    for (const auto& [cell, x] : v.cells) values.emplace_back(od.key + "." + cell, std::to_string(x));
                    continue;
                }
                values.emplace_back(od.key, ValueToIni(od, v));
            }
            // the set put aside; the sets of tables are not kept over a restart
            for (size_t o = 0; o < s.own.size(); ++o) {
                const OptionDecl& od = d.options[o];
                if ((od.scope == Scope::kRule) == rules && od.type != OptType::kAction && od.type != OptType::kTable)
                    values.emplace_back(kOwnPrefix + od.key, ValueToIni(od, s.own[o]));
            }
            ini.Replace(SectionName(d.id, rules), std::move(values));
        }
    }
}

bool ModStore::LoadIniFile(const std::string& path, const std::function<void(const std::string&)>& log) {
    IniFile ini;
    if (!ini.Load(path)) return false;
    ReadIni(ini, log);
    return true;
}

bool ModStore::SaveIniFile(const std::string& path) const {
    IniFile ini;
    ini.Load(path);  // a missing file starts empty
    WriteIni(ini);
    return ini.Save(path);
}

}  // namespace h3::mod
