#pragma once
// The options store of third-party mods (docs/mod-settings.md 3, 5.2, 8.2-8.3 and the answers of section 14): the
// loaded packages, each mod's values, presets and Defaults, the conditions, the constraints, h3_mod.ini and the
// change events the C ABI (h3mod/options.h) passes to a mod's code.
//
// Values per scope:
//   ui, system  the current value, from [Mod.<id>] of h3_mod.ini, changed live;
//   rule        the starting value of new games, from [Mod.<id>.Rules]; while a game runs (StartGame .. EndGame) the
//               game's own copy is current: the Mods window shows it and changes it only where the author allows it
//               (`midGame`, single player only: answer 6); a change during a game goes to the game's copy.
// A newly installed mod (no section in the ini) starts from its `defaultPreset` (answer 33), else its defaults.
// "Defaults" restores the mod's selected preset (answer 8); any change after a preset marks the mod "Custom".
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "h3/mod/mod_ini.h"
#include "h3/mod/mod_manifest.h"

namespace h3::content {
class TextStore;
}

namespace h3::mod {

// Why values changed (the C ABI's H3OptReason; same numbers).
enum class ChangeReason {
    kUser = 1,
    kPreset,
    kGameStart,
    kGameLoad,
    kNetwork,
    kMidGame,
    kControlApi,
    kCondition,
};

struct ModContext {
    bool inGame = false;
    bool multiplayer = false;
    bool lobby = false;
};

class ModStore {
public:
    struct ModState {
        ModPackage pkg;
        std::vector<OptValue> values;     // ui / system current values, rule starting values
        std::vector<OptValue> gameRules;  // rule values of the running game (inGame)
        std::string preset;               // the selected preset ("" = the declared defaults)
        bool custom = false;              // changed after the preset was applied
        std::vector<OptValue> own;        // the player's own set, kept while the preset is in force (empty: none)
        bool showAdvanced = false;
        std::vector<std::string> iniProblems;  // invalid ini values replaced by defaults (logged)
        // The on / off switch (section 14.3): `enabled` is the player's choice, `active` whether the mod is loaded
        // now (data, code, options). They differ while a switch waits for the next game or a restart.
        bool enabled = true;
        bool active = true;
        bool activeAtStart = true;  // `active` as the settings file gave it: what this run started with
        std::vector<std::string> panelKeys;  // per declared panel: its hotkey chord ("" unbound)
    };

    // When a switch takes effect (section 14.3).
    enum class SwitchTime { kNow, kNextGame, kRestart };

    // Takes the loaded packages (broken ones too: they are listed with their errors) and puts every mod at its start
    // values (the default preset). The texts of the packages go to `texts` under the owner = the mod's id.
    void SetPackages(std::vector<ModPackage> packages, content::TextStore* texts);
    int Count() const { return int(mods_.size()); }
    const ModState& Mod(int m) const { return mods_[size_t(m)]; }
    int Find(const std::string& modId) const;
    // The mods' order in the window: alphabetical by the localized name (answer 3), broken ones too.
    std::vector<int> Order() const;
    // A text of the mod in the store's language chain ("<id>" when missing).
    std::string Text(int m, const std::string& id) const;
    bool HasText(int m, const std::string& id) const;
    std::string ModName(int m) const;

    // The switches (section 14.3): the global "Mods on / off" (HD Mod and SoD_SP too: off is the original game) and one
    // per mod. Off means not loaded: no options, no
    // code (the runtime unloads the DLL), no conditions or key bindings. A mod with only ui / system options switches
    // at once; one with rules waits for the next game while a game runs, unless every rule of it may change
    // mid-game in single player; `needsRestart` waits for a restart. A broken mod is never active.
    bool ModsOn() const { return modsOn_; }
    void SetModsOn(bool on);
    SwitchTime SetEnabled(int m, bool on);
    SwitchTime SwitchTimeOf(int m) const;
    bool Active(int m) const { return mods_[size_t(m)].active; }
    // What the switches ask for; Active() follows when the change takes effect.
    bool Wanted(int m) const {
        const ModState& s = mods_[size_t(m)];
        return modsOn_ && s.enabled && !s.pkg.broken;
    }
    // Called when a mod becomes active or inactive (the runtime loads or unloads its logic).
    std::function<void(int m, bool active)> onActivation;

    // Panels (section 14.1): the hotkey of a mod's panel, the active panels whose hotkey is the chord.
    bool SetPanelKey(int m, int panel, const std::string& chord);
    std::vector<std::pair<int, int>> PanelsForKey(const std::string& chord) const;
    // The other users of a panel's hotkey (as KeyConflicts).
    std::vector<std::string> PanelKeyConflicts(int m, int panel) const;
    // The users of a chord other than `self` (owner names as KeyConflicts gives them).
    std::vector<std::string> ChordConflicts(const std::string& chord, const std::string& self) const;

    // A lock from outside the options (a map's forced value, section 14.4): the reason, "" when free. Locked
    // options are not editable.
    std::function<std::string(int m, int o)> lockedBy;

    // h3_mod.ini: the mods' sections read (values validated; problems in iniProblems and `log`), and written back
    // (only the loaded, not broken mods' sections are replaced). WriteIni lists every value and marks the section
    // "Values=all"; ReadIni gives an option the section does not know (added by an update) the selected preset's
    // value. A section without the mark lists only the values that differ from the declared defaults.
    void ReadIni(const IniFile& ini, const std::function<void(const std::string&)>& log = {});
    void WriteIni(IniFile& ini) const;
    bool LoadIniFile(const std::string& path, const std::function<void(const std::string&)>& log = {});
    bool SaveIniFile(const std::string& path) const;

    // The context: the main menu or a game (single player / network).
    void SetContext(const ModContext& c) { context_ = c; }
    const ModContext& Context() const { return context_; }
    // A new game copies the starting rule values (events kGameStart); EndGame drops the game's copy.
    void StartGame();
    void EndGame();
    // A loaded game's own rule values, or a network host's, into the game's copy, one batch of `reason`; the stored values
    // stay. Invalid values, options in development and anything but rules are left out. Returns the options set.
    std::vector<int> LoadGameRules(int m, const std::map<int, OptValue>& values, ChangeReason reason = ChangeReason::kGameLoad);

    // The value in the current context (the game's rule copy inside a game) and the effective value (disabledValue
    // while enabledIf is false).
    const OptValue& Value(int m, int o) const;
    OptValue Effective(int m, int o) const;
    bool Enabled(int m, int o) const;  // enabledIf (and the parents' visibility)
    bool Visible(int m, int o) const;  // visibleIf and the visibility class (advanced needs showAdvanced)
    // May the player change it here: ui / system always; rule outside a game, or midGame in single player.
    bool Editable(int m, int o) const;
    bool DiffersFromDefault(int m, int o) const;

    // A change by the player (or the control API, or the mod's own code: reason). false with *why when the value
    // does not fit, the option is not editable now, or (code) it is a rule.
    bool Set(int m, int o, const OptValue& v, ChangeReason reason, std::string* why = nullptr);
    void SetShowAdvanced(int m, bool on);
    // Presets: "" = the declared defaults. Defaults = the selected preset again; a page's Defaults resets only the
    // listed options.
    // The player's own set is put aside first; ApplyOwn brings it back. An option that may not change now keeps its value.
    void ApplyPreset(int m, const std::string& presetId);
    void ApplyOwn(int m);
    // The mod has its own set and the player's, no other to choose from.
    bool TwoSets(int m) const;
    // Whether this change would begin another own set while the player has one put aside that differs: DropOwn once agreed.
    // Without DropOwn the set stays aside and takes the change (Set): the next ApplyOwn brings both.
    bool ReplacesOwn(int m, int o, const OptValue& v) const;
    void DropOwn(int m) { mods_[size_t(m)].own.clear(); }
    bool HasOwn(int m) const { return !mods_[size_t(m)].own.empty(); }
    // Whether the values are the player's own: some option differs from the preset's, those a map locks not counted.
    bool Custom(int m) const { return mods_[size_t(m)].custom && OffPreset(m); }
    void RestoreDefaults(int m);
    void RestoreDefaults(int m, const std::vector<int>& options);
    OptValue PresetValue(int m, int o, const std::string& presetId) const;

    // Conditions and constraints.
    bool Evaluate(int m, const Condition& c) const;
    std::vector<const Constraint*> Violated(int m) const;
    // Built-in options for conditions (rules.plague ...): false when the id is unknown (the comparison is then false).
    std::function<bool(const std::string& id, json::Value& out)> builtin;

    // Events (the C ABI subscribes): one call per changed option, then one batch-done per batch.
    using ChangeFn = std::function<void(int m, int o, ChangeReason reason)>;
    using BatchFn = std::function<void(int m, ChangeReason reason)>;
    int Listen(ChangeFn change, BatchFn batch);
    void Unlisten(int token);
    // A mod's action button (ui scope): every listener of actions is called.
    using ActionFn = std::function<void(int m, int o)>;
    int ListenActions(ActionFn fn);
    void Press(int m, int o);

    // The other users of the option's key chord: "game:<key>" for the game's own hot key, "<mod>.<key>" for another
    // mod's binding (allowed, marked red: answer 16).
    std::vector<std::string> KeyConflicts(int m, int o) const;

private:
    struct Listener {
        int token;
        ChangeFn change;
        BatchFn batch;
    };
    struct ActionListener {
        int token;
        ActionFn fn;
    };
    OptValue& Slot(int m, int o);
    bool CompareOption(const OptionDecl& d, const OptValue& v, const Condition& c) const;
    bool OptionRef(int m, const std::string& ref, int& om, int& oo) const;
    // A batch: the effective values before, the change, then events for every option whose effective value or
    // state changed.
    void Batch(int m, ChangeReason reason, const std::function<void()>& change);
    // Whether the switch's wish can apply now; applies it when it can (events through onActivation).
    void ApplySwitch(int m, bool force);
    // After a change in a running game: ModDecl::keepMidGame's options stored too (never a locked one: not editable).
    void KeepMidGame(int m, const std::vector<OptValue>& before);
    // ModDecl::keepMidGame in a running game, an option closed until its end (fixed for a game, a network game's rule): the
    // player's setting is the stored value, the game's copy is the game's. A set of options chosen meanwhile is stored.
    bool SettingApart(int m, int o) const;
    const OptValue& Setting(int m, int o) const;
    // A preset's value into the options `list` that may change (one in development: into its stored value).
    void PutPreset(int m, const std::vector<int>& list);
    void PutValues(int m, const std::vector<int>& list, const std::function<OptValue(int o)>& value);
    std::vector<int> AllOptions(int m) const;
    bool OffPreset(int m) const;  // a stored value (in a game: a current one) differs from the selected preset's; a locked one never
    // Every active key binding: (owner "<mod>.<key>" or "<mod>.panel.<id>", chord).
    std::vector<std::pair<std::string, std::string>> Bindings() const;
    void ApplyIniValues(int m, const IniFile::Section* section, bool rules, int storedVersion,
                        const std::function<void(const std::string&)>& log);

    std::vector<ModState> mods_;
    content::TextStore* texts_ = nullptr;
    ModContext context_;
    std::vector<Listener> listeners_;
    std::vector<ActionListener> actions_;
    int nextToken_ = 1;
    bool inBatch_ = false;
    bool modsOn_ = true;
};

// The process's mods (h3_game loads them at start; the Mods window, the C ABI and the control API use them).
ModStore& Mods();

}  // namespace h3::mod
