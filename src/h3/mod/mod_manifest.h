#pragma once
// Third-party mods' manifests and their settings declarations (docs/mod-settings.md, sections 2-5 and 10, with the
// answers of section 14). A mod package is a folder with mod.json (the manifest), optionally settings.json (the
// settings block in its own file), lang/<code>.json (its texts) and the files its options point at.
//
// LoadModPackage reads and validates one folder: every problem is a Diagnostic naming the file, the JSON path and the
// line; an error disables the whole mod (answer 24), warnings load. The declaration (ModDecl) is what the options store
// (mod_store.h), the Mods window and the C ABI (h3mod/options.h) work from.
//
// What this prototype leaves out (docs/status.md lists it): content defaults ({"content": ...}) are kept but read as
// "the game's value" (no content table is consulted yet); value domains are listed for resources, terrains and
// factions only; tables are declared and stored but have no editor (answer 27: a mod edits its tables in its own UI).
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "h3/mod/mod_json.h"

namespace h3::mod {

// The newest manifest schema this game reads.
constexpr int kManifestSchema = 1;
// Limits of section 10.1 / answer 32 (provisional).
constexpr int kMaxEnumValues = 256;
constexpr int kMaxSetValues = 64;
constexpr int kMaxRadioValues = 4;
constexpr int kMaxSliderSteps = 20;
constexpr int kMaxTableColumns = 12;
constexpr int kMaxTableCells = 65536;
constexpr int kMaxLayoutDepth = 3;
constexpr int kWarnOptionCount = 300;
constexpr int kWarnPageRows = 40;
constexpr int kMaxChecklistValues = 8;

enum class OptType { kBool, kInt, kEnum, kSet, kTable, kKey, kColor, kFile, kString, kAction };
enum class Control {
    kCheck,
    kRadio,
    kDropdown,
    kSlider,
    kField,
    kChecklist,
    kPopup,
    kSwatch,
    kKeyCap,
    kButton,
    kTable
};
enum class Scope { kUi, kRule, kSystem };
enum class Apply { kLive, kWindow, kRestart, kNewGame };
enum class Visibility { kNormal, kAdvanced, kHidden };
enum class Unit { kNone, kPercent, kMs, kDays, kCells, kSigned, kModText };

const char* TypeName(OptType t);
const char* ScopeName(Scope s);

// An option's value. bool: i 0/1; int: i; enum: i = the value's index; set: mask, bit k = values[k]; key, color, file:
// text; table: cells "<rowId>.<column>" -> value (only the cells that differ from the column default).
struct OptValue {
    int32_t i = 0;
    uint64_t mask = 0;
    std::string text;
    std::map<std::string, int32_t> cells;
    bool operator==(const OptValue& o) const {
        return i == o.i && mask == o.mask && text == o.text && cells == o.cells;
    }
    bool operator!=(const OptValue& o) const { return !(*this == o); }
};

// A condition of enabledIf / visibleIf / a constraint (section 5.2; answer 28: comparisons, all / any / not, set
// membership, mod presence, the context).
struct Condition {
    enum class Kind { kTrue, kCompare, kContains, kAll, kAny, kNot, kMod, kContext };
    enum class Op { kEq, kNe, kLt, kLe, kGt, kGe, kIn, kNotIn };
    Kind kind = Kind::kTrue;
    // kCompare / kContains: the option as written (own key, "<mod>.<key>", or a built-in id) and the operand.
    std::string option;
    Op op = Op::kEq;
    json::Value operand;
    std::vector<Condition> children;  // kAll / kAny / kNot (one child)
    std::string mod, version;         // kMod
    std::string context;              // kContext: "multiplayer", "lobby", "game", "menu"
    int line = 0;
};

struct TableColumn {
    std::string key;
    OptType type = OptType::kInt;
    int32_t min = 0, max = 0, step = 1;
    bool contentDefault = false;  // {"content": field}: the game's value
    std::string contentField;
    int32_t def = 0;
    std::string bind;
    Unit unit = Unit::kNone;
};

struct OptionDecl {
    std::string key;
    OptType type = OptType::kBool;
    Control control = Control::kCheck;
    Scope scope = Scope::kUi;
    Apply apply = Apply::kLive;
    Visibility visibility = Visibility::kNormal;
    bool lockable = false;
    bool midGame = false;
    // The option's own ModDecl::keepMidGame: a switch the mod itself turns in play and writes to its ini.
    bool keepMidGame = false;
    // Listed but not finished ("in development"): never in force (Effective: the default) and not changeable; the
    // stored value is kept for when the option is finished.
    bool inDevelopment = false;
    OptValue def;
    std::optional<OptValue> disabledValue;
    int sinceVersion = 1;
    std::optional<OptValue> absentValue;
    std::optional<Condition> enabledIf, visibleIf;
    // int
    int32_t min = 0, max = 0, step = 1, scale = 1;
    Unit unit = Unit::kNone;
    std::string unitText;  // kModText: the mod's text id "unit.<id>"
    bool zeroLabel = false;
    // enum / set / file: the value ids (file: the matching paths), and the domain they come from ("" = the mod's own).
    std::vector<std::string> values;
    std::string domain;
    int minCount = 0, maxCount = 0;  // set (maxCount 0: no limit)
    // file: the pattern, and per value the text id of the file's own "name" ("" when it has none)
    std::string pattern;
    std::vector<std::string> fileNameIds;
    // table
    std::string rowDomain;
    std::vector<std::string> rowValues;
    std::vector<TableColumn> columns;
    // text ids (labels: section 3.1 overrides)
    std::string labelId, hintId;
    int line = 0;

    int IndexOf(const std::string& valueId) const;
};

struct LayoutItem {
    enum class Kind { kOption, kGroup, kPage };
    Kind kind = Kind::kOption;
    std::string id;  // the option key, the group id or the page id
    std::vector<LayoutItem> items;
};

struct Preset {
    std::string id;
    std::map<std::string, OptValue> values;  // option key -> value (missing keys: the option's default)
};

struct Constraint {
    std::string id;
    bool error = true;  // "error" or "warning"
    Condition when;
    std::optional<Condition> require;
};

struct Migration {
    int from = 0, to = 0;
    std::map<std::string, std::string> rename;
    std::map<std::string, std::map<std::string, std::string>> mapValues;
    std::map<std::string, int64_t> multiply, add;
    std::map<std::string, json::Value> set;
    std::vector<std::string> drop;
};

// A quick settings panel (section 14.1): a compact window of some of the mod's options, opened by a hotkey (the
// player may rebind it; conflicts are marked as for key bindings) and/or a button the game offers at `buttons`
// places. Its title is the text `panel.<id>`.
struct PanelDecl {
    std::string id;
    std::vector<int> options;          // indices into ModDecl::options, in the panel's order
    std::string hotkey;                // the default chord ("" none)
    std::vector<std::string> buttons;  // "adventure", "systemOptions", "battleOptions"
    int line = 0;
};

struct Dependency {
    std::string id;
    std::string version;  // a range: ">=2.0", "<3", "2.1.0" (empty: any)
    enum class Kind { kRequired, kOptional, kIncompatible } kind = Kind::kRequired;
};

struct ModDecl {
    int schema = kManifestSchema;
    std::string id;
    std::string version;
    std::string author;
    std::string defaultLanguage = "en";
    bool clientOnly = false;    // network "client-only"
    // How it stands to recordings of a game: nothing of the game's state in it; repeated exactly from the same inputs. Nothing said and
    // not client-only: no recording while it is on.
    enum class Recordings { kUnsaid, kNone, kSupported } recordings = Recordings::kUnsaid;
    bool needsRestart = false;  // the mod cannot be switched on or off without a restart (section 14.3)
    // The game's own option groups (h3/mod/builtin_options.h: SoD_SP, HD Mod) declared as packages: listed first, not
    // switched by the global "Mods on", and off until the player turns them on (default = the original game).
    bool builtin = false;
    bool defaultEnabled = true;
    // Alone it changes nothing for other players and for a saved game: it is no reason to ask a network game's players for
    // the same mods, nor to add our data to a save. Where that is done for another mod, it is named with it.
    bool selfContained = false;
    bool hdPack = false;  // a folder of HD Mod's packs (h3/mod/hd_packs.h)
    // A change during a game is the player's setting too (SoD_SP and HD Mod know one value per option, their ini's): it goes to
    // the stored value with the game's copy. Without it a mid-game change ends with the game.
    bool keepMidGame = false;
    std::string logic;
    std::vector<Dependency> dependencies;
    int settingsVersion = 1;
    std::vector<OptionDecl> options;
    std::vector<LayoutItem> layout;
    std::vector<Preset> presets;
    std::string defaultPreset;
    std::vector<Constraint> constraints;
    std::vector<Migration> migrations;
    std::vector<PanelDecl> panels;

    const OptionDecl* Find(const std::string& key) const;
    int IndexOf(const std::string& key) const;
    const Preset* FindPreset(const std::string& presetId) const;
    bool HasAdvanced() const;
    bool HasRules() const;
};

struct Diagnostic {
    bool error = true;
    std::string file;  // relative to the mod folder: "mod.json", "settings.json", "lang/en.json"
    int line = 0;
    std::string path;  // the JSON path: "settings.options[3].default"
    std::string message;
    std::string Text() const;  // "mod.json:12: settings.options[3].default: ..."
};

// A loaded mod package: the declaration (valid when !broken), the folder, the texts per language and the problems.
struct ModPackage {
    std::string folder;  // UTF-8
    ModDecl decl;
    std::map<std::string, std::map<std::string, std::string>> texts;  // language -> id -> text (without the prefix)
    std::vector<Diagnostic> diagnostics;
    bool broken = false;
    std::string FirstError() const;
    int ErrorCount() const;
};

// Reads and validates the package in `folder` (UTF-8). The result is always returned; broken = an error was found.
ModPackage LoadModPackage(const std::string& folder);

// Every package in the subfolders of `modsFolder` (a folder without mod.json is skipped). Two packages with the same
// id: the later one (by folder name) is reported broken ("the id is used by <folder>").
std::vector<ModPackage> LoadModsFolder(const std::string& modsFolder);

// Validates the declaration of an already parsed manifest (the settings block resolved). Used by LoadModPackage and
// the tests' broken variants. `texts` are the package's language files; `folderFiles` lists the files of the package
// (relative, '/' separators) for `file` options.
void ValidateManifest(const json::Value& manifest, const json::Value* settings, const std::string& settingsFile,
                      const std::map<std::string, std::map<std::string, std::string>>& texts,
                      const std::vector<std::string>& folderFiles, ModDecl& out, std::vector<Diagnostic>& diags);

// Values: from JSON (a default, a preset value) and to / from the ini text. false when the value does not fit the
// declaration (type, range, step, ids, counts).
bool ValueFromJson(const OptionDecl& o, const json::Value& v, OptValue& out, std::string* why);
bool ValueFromIni(const OptionDecl& o, const std::string& text, OptValue& out, std::string* why);
std::string ValueToIni(const OptionDecl& o, const OptValue& v);
bool ValueValid(const OptionDecl& o, const OptValue& v, std::string* why);

// Key chords ("Ctrl+Shift+F", "F7", "Alt+Num5"; "" unbound): parsed into the modifiers and the key name, normalized
// ("shift+ctrl+f" -> "Ctrl+Shift+F"). false for an unknown key name or a repeated modifier.
bool NormalizeChord(const std::string& chord, std::string& out);
// Game text colours (the H3.TextColor names SoD_SP uses) and "#rrggbb". rgb: 0xRRGGBB.
bool ColorRgb(const std::string& colour, uint32_t& rgb);
const std::vector<std::pair<std::string, uint32_t>>& GameTextColors();

// Semantic versions: "3.0.0" against a range ">=2.0" (operators >=, >, <=, <, =; a bare version means =).
bool VersionMatches(const std::string& version, const std::string& range);

// The values of a content domain the prototype can list ("" when it cannot): resource, terrain, faction.
const std::vector<std::string>* DomainValues(const std::string& domain);
bool KnownDomain(const std::string& domain);

}  // namespace h3::mod
