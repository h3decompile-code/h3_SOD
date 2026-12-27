#include "h3/mod/mod_manifest.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>

#include "h3/content/text.h"
#include "h3/mod/mod_keys.h"
#include "h3/res/text_color.h"

namespace h3::mod {

namespace {

constexpr size_t kMinModIdLength = 3, kMaxModIdLength = 32;
constexpr size_t kMaxKeyLength = 48;
constexpr size_t kMaxValueIdLength = 32;
constexpr int kColorHexDigits = 6;
constexpr int kHexBase = 16, kDecimalBase = 10;
constexpr int kVersionParts = 3;
constexpr int kAllowedScales[] = {1, 10, 100, 1000};

const char* const kReservedIds[] = {"graphics", "interface", "adventure", "combat", "town", "sound", "network", "rules",
                                    "advanced", "game",      "mods",      "system", "h3",   "hd",    "sodsp",
                                    "ours"};
const char* const kBuiltinPrefixes[] = {"graphics.", "interface.", "adventure.", "combat.",   "town.",
                                        "sound.",    "network.",   "rules.",     "advanced.", "game."};
const char* const kKnownManifestFields[] = {"schema",  "id",    "version",      "author",   "defaultLanguage", "game",
                                            "network", "logic", "dependencies", "settings", "needsRestart"};
const char* const kKnownSettingsFields[] = {"version",       "options",     "layout",     "presets",
                                            "defaultPreset", "constraints", "migrations", "panels"};
// The places a panel's button may ask for (section 14.1).
const char* const kPanelButtonPlaces[] = {"adventure", "systemOptions", "battleOptions"};
const char* const kKnownOptionFields[] = {
    "key",     "type",      "control",   "default",       "scope",        "apply",       "visibility", "lockable",
    "midGame", "inDevelopment", "enabledIf", "visibleIf", "disabledValue", "sinceVersion", "absentValue", "labels",     "min",
    "max",     "step",      "scale",     "unit",          "zeroLabel",    "values",      "minCount",   "maxCount",
    "pattern", "rows",      "columns",   "check",         "maxLength"};

// The content domains of section 4.2 / 4.6, and the values the prototype lists.
const char* const kDomains[] = {"creature", "faction",  "hero",    "heroClass",      "spell",
                                "artifact", "resource", "terrain", "secondarySkill", "townBuilding"};
const std::vector<std::string> kResources = {"wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold"};
const std::vector<std::string> kTerrains = {"dirt",  "sand",         "grass", "snow",  "swamp",
                                            "rough", "subterranean", "lava",  "water", "rock"};
const std::vector<std::string> kFactions = {"castle",  "rampart",    "tower",    "inferno", "necropolis",
                                            "dungeon", "stronghold", "fortress", "conflux"};

bool IsLower(char c) { return c >= 'a' && c <= 'z'; }
bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsAlnum(char c) { return IsLower(c) || IsDigit(c) || (c >= 'A' && c <= 'Z'); }

bool ValidModId(const std::string& id) {
    if (id.size() < kMinModIdLength || id.size() > kMaxModIdLength || !IsLower(id[0])) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return IsLower(c) || IsDigit(c) || c == '_'; });
}
bool ValidKey(const std::string& key) {
    if (key.empty() || key.size() > kMaxKeyLength || !IsLower(key[0])) return false;
    return std::all_of(key.begin(), key.end(), IsAlnum);
}
bool ValidValueId(const std::string& id) {
    if (id.empty() || id.size() > kMaxValueIdLength || !IsLower(id[0])) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return IsAlnum(c) || c == '_'; });
}
bool Reserved(const std::string& id) {
    return std::any_of(std::begin(kReservedIds), std::end(kReservedIds), [&](const char* r) { return id == r; });
}
bool BuiltinId(const std::string& id) {
    return std::any_of(std::begin(kBuiltinPrefixes), std::end(kBuiltinPrefixes),
                       [&](const char* p) { return id.rfind(p, 0) == 0 && id.size() > std::string(p).size(); });
}
template <size_t N>
bool OneOf(const std::string& s, const char* const (&list)[N]) {
    return std::any_of(std::begin(list), std::end(list), [&](const char* x) { return s == x; });
}

std::vector<int> ParseVersion(const std::string& v, bool* ok) {
    std::vector<int> parts;
    std::string cur;
    *ok = !v.empty();
    for (const char c : v + ".") {
        if (c == '.') {
            if (cur.empty()) *ok = false;
            parts.push_back(std::atoi(cur.c_str()));
            cur.clear();
        } else if (IsDigit(c)) {
            cur += c;
        } else {
            *ok = false;
        }
    }
    while (parts.size() < size_t(kVersionParts)) parts.push_back(0);
    return parts;
}

// The validation context: one manifest, its messages.
class Validator {
public:
    Validator(const std::map<std::string, std::map<std::string, std::string>>& texts,
              const std::vector<std::string>& files, ModDecl& out, std::vector<Diagnostic>& diags)
        : texts_(texts), files_(files), d_(out), diags_(diags) {}

    void Run(const json::Value& m, const json::Value* settings, const std::string& settingsFile) {
        file_ = "mod.json";
        if (!m.IsObject()) {
            Err(m.line, "", "the manifest is not a JSON object");
            return;
        }
        Manifest(m);
        if (!settings) return;
        file_ = settingsFile;
        settingsPrefix_ = settingsFile == "mod.json" ? "settings." : "";
        Settings(*settings);
        file_ = "mod.json";
        Texts();
    }

private:
    void Add(bool error, int line, const std::string& path, const std::string& message) {
        diags_.push_back({error, file_, line, path, message});
    }
    void Err(int line, const std::string& path, const std::string& message) { Add(true, line, path, message); }
    void Warn(int line, const std::string& path, const std::string& message) { Add(false, line, path, message); }
    std::string SPath(const std::string& p) const { return settingsPrefix_ + p; }

    bool HasText(const std::string& lang, const std::string& id) const {
        auto it = texts_.find(lang);
        return it != texts_.end() && it->second.count(id) != 0;
    }

    void Manifest(const json::Value& m) {
        for (const auto& [k, v] : m.Members())
            if (!OneOf(k, kKnownManifestFields)) Warn(v.line, k, "unknown field (kept for newer games)");
        const json::Value* schema = m.Find("schema");
        if (!schema || !schema->IsInt()) {
            Err(m.line, "schema", "missing or not an integer");
        } else {
            d_.schema = int(schema->AsInt());
            if (d_.schema > kManifestSchema)
                Err(schema->line, "schema", "manifest schema " + std::to_string(d_.schema) + " needs a newer game");
            else if (d_.schema < 1)
                Err(schema->line, "schema", "must be 1 or more");
        }
        const json::Value* id = m.Find("id");
        if (!id || !id->IsString()) {
            Err(m.line, "id", "missing or not a string");
        } else {
            d_.id = id->AsString();
            if (!ValidModId(d_.id))
                Err(id->line, "id", "\"" + d_.id + "\" is not [a-z][a-z0-9_]{2,31}");
            else if (Reserved(d_.id))
                Err(id->line, "id", "\"" + d_.id + "\" is reserved for the game's own options");
        }
        const json::Value* version = m.Find("version");
        bool ok = false;
        if (!version || !version->IsString()) {
            Err(m.line, "version", "missing or not a string");
        } else {
            d_.version = version->AsString();
            ParseVersion(d_.version, &ok);
            if (!ok) Err(version->line, "version", "\"" + d_.version + "\" is not major.minor.patch");
        }
        if (const json::Value* a = m.Find("author"); a && a->IsString()) d_.author = a->AsString();
        if (const json::Value* l = m.Find("defaultLanguage")) {
            if (!l->IsString() || l->AsString().empty())
                Err(l->line, "defaultLanguage", "not a language code");
            else
                d_.defaultLanguage = l->AsString();
        }
        if (const json::Value* n = m.Find("network")) {
            if (n->IsString() && n->AsString() == "client-only")
                d_.clientOnly = true;
            else if (!n->IsString() || n->AsString() != "all")
                Err(n->line, "network", "must be \"all\" or \"client-only\"");
        }
        if (const json::Value* r = m.Find("recordings")) {
            if (r->IsString() && r->AsString() == "none")
                d_.recordings = ModDecl::Recordings::kNone;
            else if (r->IsString() && r->AsString() == "supported")
                d_.recordings = ModDecl::Recordings::kSupported;
            else
                Err(r->line, "recordings", "must be \"none\" or \"supported\"");
        }
        if (const json::Value* r = m.Find("needsRestart")) {
            if (!r->IsBool())
                Err(r->line, "needsRestart", "must be true or false");
            else
                d_.needsRestart = r->AsBool();
        }
        if (const json::Value* l = m.Find("logic")) {
            if (!l->IsString() || l->AsString().empty())
                Err(l->line, "logic", "not a file path");
            else
                d_.logic = l->AsString();
        }
        if (const json::Value* deps = m.Find("dependencies")) {
            if (!deps->IsArray()) {
                Err(deps->line, "dependencies", "not an array");
            } else {
                for (size_t i = 0; i < deps->Elements().size(); ++i) {
                    const json::Value& e = deps->Elements()[i];
                    const std::string p = "dependencies[" + std::to_string(i) + "]";
                    Dependency dep;
                    const json::Value* did = e.Find("id");
                    if (!e.IsObject() || !did || !did->IsString() || !ValidModId(did->AsString())) {
                        Err(e.line, p, "needs a valid \"id\"");
                        continue;
                    }
                    dep.id = did->AsString();
                    if (const json::Value* v = e.Find("version"); v && v->IsString()) dep.version = v->AsString();
                    if (const json::Value* k = e.Find("kind")) {
                        const std::string kind = k->AsString();
                        if (kind == "optional")
                            dep.kind = Dependency::Kind::kOptional;
                        else if (kind == "incompatible")
                            dep.kind = Dependency::Kind::kIncompatible;
                        else if (kind != "required")
                            Err(k->line, p + ".kind", "must be required, optional or incompatible");
                    }
                    d_.dependencies.push_back(dep);
                }
            }
        }
    }

    void Settings(const json::Value& s) {
        if (!s.IsObject()) {
            Err(s.line, SPath(""), "the settings block is not a JSON object");
            return;
        }
        for (const auto& [k, v] : s.Members())
            if (!OneOf(k, kKnownSettingsFields)) Warn(v.line, SPath(k), "unknown field (kept for newer games)");
        const json::Value* version = s.Find("version");
        if (!version || !version->IsInt() || version->AsInt() < 1)
            Err(version ? version->line : s.line, SPath("version"),
                "the settings version must be an integer of 1 or more");
        else
            d_.settingsVersion = int(version->AsInt());
        const json::Value* options = s.Find("options");
        if (!options || !options->IsArray()) {
            Err(s.line, SPath("options"), "missing or not an array");
            return;
        }
        std::set<std::string> keys;
        for (size_t i = 0; i < options->Elements().size(); ++i) {
            OptionDecl o;
            const std::string p = SPath("options[" + std::to_string(i) + "]");
            if (Option(options->Elements()[i], p, o)) {
                if (!keys.insert(o.key).second)
                    Err(o.line, p + ".key", "the key \"" + o.key + "\" is used twice");
                else
                    d_.options.push_back(std::move(o));
            }
        }
        if (int(d_.options.size()) > kWarnOptionCount)
            Warn(options->line, SPath("options"), "more than " + std::to_string(kWarnOptionCount) + " options");
        // Conditions after every option is known.
        for (size_t i = 0; i < options->Elements().size(); ++i) {
            const json::Value& e = options->Elements()[i];
            const json::Value* keyv = e.Find("key");
            if (!keyv) continue;
            const int idx = d_.IndexOf(keyv->AsString());
            if (idx < 0) continue;
            OptionDecl& o = d_.options[size_t(idx)];
            const std::string p = SPath("options[" + std::to_string(i) + "]");
            if (const json::Value* c = e.Find("enabledIf")) {
                Condition cond;
                if (ParseCondition(*c, p + ".enabledIf", cond)) o.enabledIf = std::move(cond);
            }
            if (const json::Value* c = e.Find("visibleIf")) {
                Condition cond;
                if (ParseCondition(*c, p + ".visibleIf", cond)) o.visibleIf = std::move(cond);
            }
        }
        CheckCycles();
        if (const json::Value* layout = s.Find("layout"))
            Layout(*layout);
        else
            Err(s.line, SPath("layout"), "missing");
        if (const json::Value* presets = s.Find("presets")) Presets(*presets);
        if (const json::Value* dp = s.Find("defaultPreset")) {
            if (!dp->IsString() || !d_.FindPreset(dp->AsString()))
                Err(dp->line, SPath("defaultPreset"), "names no declared preset");
            else
                d_.defaultPreset = dp->AsString();
        }
        if (const json::Value* c = s.Find("constraints")) Constraints(*c);
        if (const json::Value* p = s.Find("panels")) Panels(*p);
        if (const json::Value* m = s.Find("migrations")) Migrations(*m);
        if (d_.clientOnly && d_.HasRules()) Err(s.line, SPath("options"), "a client-only mod cannot have rule options");
    }

    static bool ParseType(const std::string& t, OptType& out) {
        static const std::pair<const char*, OptType> kTypes[] = {
            {"bool", OptType::kBool},    {"int", OptType::kInt},     {"enum", OptType::kEnum},
            {"set", OptType::kSet},      {"table", OptType::kTable}, {"key", OptType::kKey},
            {"color", OptType::kColor},  {"file", OptType::kFile},   {"string", OptType::kString},
            {"action", OptType::kAction}};
        for (const auto& [n, v] : kTypes)
            if (t == n) {
                out = v;
                return true;
            }
        return false;
    }

    // The control kinds valid per type; the first is the default.
    static std::vector<std::pair<const char*, Control>> Controls(OptType t) {
        switch (t) {
        case OptType::kBool:
            return {{"check", Control::kCheck}};
        case OptType::kInt:
            return {{"slider", Control::kSlider}, {"field", Control::kField}};
        case OptType::kEnum:
            return {{"dropdown", Control::kDropdown}, {"radio", Control::kRadio}};
        case OptType::kSet:
            return {{"popup", Control::kPopup}, {"checklist", Control::kChecklist}};
        case OptType::kTable:
            return {{"table", Control::kTable}};
        case OptType::kKey:
            return {{"keycap", Control::kKeyCap}};
        case OptType::kColor:
            return {{"swatch", Control::kSwatch}};
        case OptType::kFile:
            return {{"dropdown", Control::kDropdown}};
        case OptType::kString:
            return {{"field", Control::kField}};
        case OptType::kAction:
            return {{"button", Control::kButton}};
        }
        return {};
    }

    bool IntField(const json::Value& e, const char* name, const std::string& p, int32_t& out) {
        const json::Value* v = e.Find(name);
        if (!v) return false;
        if (!v->IsInt()) {
            Err(v->line, p + "." + name, "not an integer");
            return false;
        }
        out = int32_t(v->AsInt());
        return true;
    }

    bool Values(const json::Value& vals, const std::string& p, OptionDecl& o, int limit) {
        if (vals.IsArray()) {
            std::set<std::string> seen;
            for (const json::Value& v : vals.Elements()) {
                if (!v.IsString() || !ValidValueId(v.AsString())) {
                    Err(v.line, p, "a value id must be [a-z][A-Za-z0-9_]{0,31}");
                    return false;
                }
                if (!seen.insert(v.AsString()).second) {
                    Err(v.line, p, "the value \"" + v.AsString() + "\" is listed twice");
                    return false;
                }
                o.values.push_back(v.AsString());
            }
        } else if (vals.IsObject()) {
            const json::Value* dom = vals.Find("domain");
            if (!dom || !dom->IsString() || !KnownDomain(dom->AsString())) {
                Err(vals.line, p + ".domain", "unknown content domain");
                return false;
            }
            o.domain = dom->AsString();
            const std::vector<std::string>* list = DomainValues(o.domain);
            if (!list) {
                Err(vals.line, p + ".domain", "the domain \"" + o.domain + "\" cannot list its values yet");
                return false;
            }
            std::set<std::string> exclude;
            if (const json::Value* f = vals.Find("filter")) {
                for (const auto& [k, fv] : f->Members()) {
                    if (k == "exclude" && fv.IsArray()) {
                        for (const json::Value& x : fv.Elements()) {
                            if (std::find(list->begin(), list->end(), x.AsString()) == list->end())
                                Err(x.line, p + ".filter.exclude", "\"" + x.AsString() + "\" is not in " + o.domain);
                            exclude.insert(x.AsString());
                        }
                    } else {
                        Warn(fv.line, p + ".filter." + k, "filter key not evaluated by this game version");
                    }
                }
            }
            for (const std::string& v : *list)
                if (!exclude.count(v)) o.values.push_back(v);
        } else {
            Err(vals.line, p, "a list of value ids or {\"domain\": ...}");
            return false;
        }
        if (o.values.empty()) {
            Err(vals.line, p, "no values");
            return false;
        }
        if (int(o.values.size()) > limit) {
            Err(vals.line, p, "more than " + std::to_string(limit) + " values");
            return false;
        }
        return true;
    }

    bool Unit(const json::Value& u, const std::string& p, ::h3::mod::Unit& out, std::string& text) {
        static const std::pair<const char*, ::h3::mod::Unit> kUnits[] = {
            {"none", Unit::kNone}, {"percent", Unit::kPercent}, {"ms", Unit::kMs},
            {"days", Unit::kDays}, {"cells", Unit::kCells},     {"signed", Unit::kSigned}};
        if (!u.IsString()) {
            Err(u.line, p, "not a string");
            return false;
        }
        for (const auto& [n, v] : kUnits)
            if (u.AsString() == n) {
                out = v;
                return true;
            }
        if (u.AsString().rfind("unit.", 0) == 0) {
            out = Unit::kModText;
            text = u.AsString();
            return true;
        }
        Err(u.line, p, "unknown unit \"" + u.AsString() + "\"");
        return false;
    }

    bool CheckValue(const OptionDecl& o, const json::Value& v, const std::string& p, OptValue& out) {
        std::string why;
        if (ValueFromJson(o, v, out, &why)) return true;
        Err(v.line, p, why);
        return false;
    }

    bool Option(const json::Value& e, const std::string& p, OptionDecl& o) {
        o.line = e.line;
        if (!e.IsObject()) {
            Err(e.line, p, "an option must be a JSON object");
            return false;
        }
        for (const auto& [k, v] : e.Members())
            if (!OneOf(k, kKnownOptionFields)) Warn(v.line, p + "." + k, "unknown field (kept for newer games)");
        const json::Value* key = e.Find("key");
        if (!key || !key->IsString() || !ValidKey(key->AsString())) {
            Err(key ? key->line : e.line, p + ".key", "missing or not [a-z][A-Za-z0-9]{0,47}");
            return false;
        }
        o.key = key->AsString();
        const json::Value* type = e.Find("type");
        if (!type || !type->IsString() || !ParseType(type->AsString(), o.type)) {
            Err(type ? type->line : e.line, p + ".type", "missing or unknown type");
            return false;
        }
        bool ok = true;
        if (o.type == OptType::kString) {
            Err(type->line, p + ".type",
                "options whose value the player types as text are not allowed (use an enum or a file; typed input "
                "belongs to the mod's code)");
            ok = false;
        }
        // control
        const auto controls = Controls(o.type);
        o.control = controls.front().second;
        if (const json::Value* c = e.Find("control")) {
            bool found = false;
            for (const auto& [n, v] : controls)
                if (c->AsString() == n) {
                    o.control = v;
                    found = true;
                }
            if (!found) {
                Err(c->line, p + ".control", "\"" + c->AsString() + "\" is not a control of type " + type->AsString());
                ok = false;
            }
        }
        // scope, apply, visibility
        const json::Value* scope = e.Find("scope");
        if (!scope || !scope->IsString()) {
            Err(e.line, p + ".scope", "missing");
            ok = false;
        } else if (scope->AsString() == "ui") {
            o.scope = Scope::kUi;
        } else if (scope->AsString() == "rule") {
            o.scope = Scope::kRule;
        } else if (scope->AsString() == "system") {
            o.scope = Scope::kSystem;
        } else {
            Err(scope->line, p + ".scope", "must be ui, rule or system");
            ok = false;
        }
        if (o.type == OptType::kKey && o.scope != Scope::kUi) {
            Err(scope ? scope->line : e.line, p + ".scope", "a key binding must be a ui option");
            ok = false;
        }
        if (o.type == OptType::kAction && o.scope != Scope::kUi) {
            Err(scope ? scope->line : e.line, p + ".scope", "an action must be a ui option");
            ok = false;
        }
        o.apply = o.scope == Scope::kUi ? Apply::kLive : o.scope == Scope::kRule ? Apply::kNewGame : Apply::kRestart;
        if (const json::Value* a = e.Find("apply")) {
            const std::string s = a->AsString();
            if (s == "live")
                o.apply = Apply::kLive;
            else if (s == "window")
                o.apply = Apply::kWindow;
            else if (s == "restart")
                o.apply = Apply::kRestart;
            else if (s == "new-game")
                o.apply = Apply::kNewGame;
            else {
                Err(a->line, p + ".apply", "must be live, window, restart or new-game");
                ok = false;
            }
        }
        if (const json::Value* v = e.Find("visibility")) {
            const std::string s = v->AsString();
            if (s == "normal")
                o.visibility = Visibility::kNormal;
            else if (s == "advanced")
                o.visibility = Visibility::kAdvanced;
            else if (s == "hidden")
                o.visibility = Visibility::kHidden;
            else {
                Err(v->line, p + ".visibility", "must be normal, advanced or hidden");
                ok = false;
            }
        }
        if (const json::Value* l = e.Find("lockable")) {
            o.lockable = l->AsBool();
            if (o.lockable && o.scope != Scope::kRule) {
                Err(l->line, p + ".lockable", "only a rule option can be lockable");
                ok = false;
            }
        } else {
            o.lockable = o.scope == Scope::kRule;
        }
        if (const json::Value* dev = e.Find("inDevelopment")) o.inDevelopment = dev->AsBool();
        if (const json::Value* m = e.Find("midGame")) {
            o.midGame = m->AsBool();
            if (o.midGame && o.scope != Scope::kRule) {
                Err(m->line, p + ".midGame", "only a rule option can be changed mid-game");
                ok = false;
            }
        }
        if (o.type == OptType::kAction && d_.logic.empty()) {
            Err(e.line, p, "an action needs the mod's logic (a DLL)");
            ok = false;
        }
        // type-specific fields
        switch (o.type) {
        case OptType::kInt: {
            const bool hasMin = IntField(e, "min", p, o.min), hasMax = IntField(e, "max", p, o.max);
            if (!hasMin || !hasMax) {
                Err(e.line, p, "an int option needs min and max");
                ok = false;
                break;
            }
            IntField(e, "step", p, o.step);
            IntField(e, "scale", p, o.scale);
            if (o.min > o.max) {
                Err(e.line, p + ".min", "min > max");
                ok = false;
            } else if (o.step <= 0) {
                Err(e.line, p + ".step", "the step must be positive");
                ok = false;
            } else if ((int64_t(o.max) - o.min) % o.step != 0) {
                Err(e.line, p + ".step", "max - min is not a multiple of the step");
                ok = false;
            } else if (o.control == Control::kSlider && (int64_t(o.max) - o.min) / o.step > kMaxSliderSteps) {
                Err(e.line, p + ".control",
                    "a slider allows at most " + std::to_string(kMaxSliderSteps) + " steps (use the field)");
                ok = false;
            }
            if (std::find(std::begin(kAllowedScales), std::end(kAllowedScales), o.scale) == std::end(kAllowedScales)) {
                Err(e.line, p + ".scale", "the scale must be 1, 10, 100 or 1000");
                ok = false;
            }
            if (const json::Value* u = e.Find("unit")) ok = Unit(*u, p + ".unit", o.unit, o.unitText) && ok;
            if (const json::Value* z = e.Find("zeroLabel")) o.zeroLabel = z->AsBool();
            break;
        }
        case OptType::kEnum: {
            const json::Value* vals = e.Find("values");
            if (!vals || !Values(*vals, p + ".values", o, kMaxEnumValues)) {
                if (!vals) Err(e.line, p + ".values", "missing");
                ok = false;
            } else if (o.control == Control::kRadio && int(o.values.size()) > kMaxRadioValues) {
                Err(vals->line, p + ".control",
                    "a radio choice allows at most " + std::to_string(kMaxRadioValues) + " values (use the dropdown)");
                ok = false;
            }
            break;
        }
        case OptType::kSet: {
            const json::Value* vals = e.Find("values");
            if (!vals || !Values(*vals, p + ".values", o, kMaxSetValues)) {
                if (!vals) Err(e.line, p + ".values", "missing");
                ok = false;
            } else if (o.control == Control::kChecklist && int(o.values.size()) > kMaxChecklistValues) {
                Err(vals->line, p + ".control",
                    "a checklist allows at most " + std::to_string(kMaxChecklistValues) + " values (use the popup)");
                ok = false;
            }
            int32_t n = 0;
            if (IntField(e, "minCount", p, n)) o.minCount = n;
            if (IntField(e, "maxCount", p, n)) o.maxCount = n;
            if (o.minCount < 0 || (o.maxCount && o.maxCount < o.minCount)) {
                Err(e.line, p + ".minCount", "the counts do not form a range");
                ok = false;
            }
            break;
        }
        case OptType::kFile: {
            const json::Value* pat = e.Find("pattern");
            if (!pat || !pat->IsString()) {
                Err(e.line, p + ".pattern", "missing");
                ok = false;
                break;
            }
            o.pattern = pat->AsString();
            const std::string& s = o.pattern;
            const size_t stars = size_t(std::count(s.begin(), s.end(), '*'));
            const size_t slash = s.rfind('/');
            if (s.find("..") != std::string::npos || s.empty() || s[0] == '/' || s.find(':') != std::string::npos ||
                s.find('\\') != std::string::npos || stars > 1 ||
                (stars == 1 && slash != std::string::npos && s.find('*') < slash)) {
                Err(pat->line, p + ".pattern",
                    "a pattern is a path inside the mod with at most one * in the file name");
                ok = false;
                break;
            }
            for (const std::string& f : files_)
                if (MatchPattern(s, f)) o.values.push_back(f);
            std::sort(o.values.begin(), o.values.end());
            if (o.values.empty()) {
                Err(pat->line, p + ".pattern", "no file of the mod matches");
                ok = false;
            }
            break;
        }
        case OptType::kTable:
            ok = Table(e, p, o) && ok;
            break;
        default:
            break;
        }
        if (!ok) return false;
        // default (required, not for an action or a table: a table's default is its columns')
        if (o.type == OptType::kTable) {
            o.def = OptValue{};
        } else if (o.type != OptType::kAction) {
            const json::Value* def = e.Find("default");
            if (!def) {
                Err(e.line, p + ".default", "missing");
                return false;
            }
            if (!CheckValue(o, *def, p + ".default", o.def)) return false;
            if (o.type == OptType::kFile && std::find(o.values.begin(), o.values.end(), o.def.text) == o.values.end()) {
                Err(def->line, p + ".default", "the default file is missing");
                return false;
            }
        }
        if (const json::Value* dv = e.Find("disabledValue")) {
            OptValue v;
            if (!CheckValue(o, *dv, p + ".disabledValue", v)) return false;
            o.disabledValue = v;
        }
        if (const json::Value* sv = e.Find("sinceVersion")) {
            if (!sv->IsInt() || sv->AsInt() < 1 || sv->AsInt() > d_.settingsVersion) {
                Err(sv->line, p + ".sinceVersion", "must be a settings version from 1 to the current one");
                return false;
            }
            o.sinceVersion = int(sv->AsInt());
        }
        if (const json::Value* av = e.Find("absentValue")) {
            OptValue v;
            if (!CheckValue(o, *av, p + ".absentValue", v)) return false;
            o.absentValue = v;
        }
        o.labelId = "option." + o.key + ".label";
        o.hintId = "option." + o.key + ".hint";
        if (const json::Value* l = e.Find("labels")) {
            if (const json::Value* x = l->Find("label"); x && x->IsString()) o.labelId = x->AsString();
            if (const json::Value* x = l->Find("hint"); x && x->IsString()) o.hintId = x->AsString();
        }
        return true;
    }

    static bool MatchPattern(const std::string& pattern, const std::string& file) {
        const size_t star = pattern.find('*');
        if (star == std::string::npos) return pattern == file;
        const std::string head = pattern.substr(0, star), tail = pattern.substr(star + 1);
        if (file.size() < head.size() + tail.size()) return false;
        if (file.compare(0, head.size(), head) != 0) return false;
        if (file.compare(file.size() - tail.size(), tail.size(), tail) != 0) return false;
        const std::string middle = file.substr(head.size(), file.size() - head.size() - tail.size());
        return middle.find('/') == std::string::npos;
    }

    bool Table(const json::Value& e, const std::string& p, OptionDecl& o) {
        const json::Value* rows = e.Find("rows");
        if (!rows || !rows->IsObject()) {
            Err(e.line, p + ".rows", "missing (a content domain or {\"values\": [...]})");
            return false;
        }
        size_t rowCount = 0;
        if (const json::Value* dom = rows->Find("domain")) {
            if (!dom->IsString() || !KnownDomain(dom->AsString())) {
                Err(dom->line, p + ".rows.domain", "unknown content domain");
                return false;
            }
            o.rowDomain = dom->AsString();
            const std::vector<std::string>* list = DomainValues(o.rowDomain);
            rowCount = list ? list->size() : size_t(kMaxTableCells / kMaxTableColumns);
        } else if (const json::Value* vals = rows->Find("values"); vals && vals->IsArray()) {
            for (const json::Value& v : vals->Elements()) o.rowValues.push_back(v.AsString());
            rowCount = o.rowValues.size();
        } else {
            Err(rows->line, p + ".rows", "needs \"domain\" or \"values\"");
            return false;
        }
        const json::Value* cols = e.Find("columns");
        if (!cols || !cols->IsArray() || cols->Elements().empty()) {
            Err(e.line, p + ".columns", "a table needs columns");
            return false;
        }
        if (int(cols->Elements().size()) > kMaxTableColumns) {
            Err(cols->line, p + ".columns", "more than " + std::to_string(kMaxTableColumns) + " columns");
            return false;
        }
        if (rowCount * cols->Elements().size() > size_t(kMaxTableCells)) {
            Err(cols->line, p + ".columns", "more than " + std::to_string(kMaxTableCells) + " cells");
            return false;
        }
        for (size_t i = 0; i < cols->Elements().size(); ++i) {
            const json::Value& c = cols->Elements()[i];
            const std::string cp = p + ".columns[" + std::to_string(i) + "]";
            TableColumn col;
            const json::Value* k = c.Find("key");
            if (!k || !ValidKey(k->AsString())) {
                Err(c.line, cp + ".key", "missing or malformed");
                return false;
            }
            col.key = k->AsString();
            IntField(c, "min", cp, col.min);
            IntField(c, "max", cp, col.max);
            IntField(c, "step", cp, col.step);
            if (col.min > col.max || col.step <= 0) {
                Err(c.line, cp, "min > max or a step not positive");
                return false;
            }
            if (const json::Value* u = c.Find("unit")) {
                std::string text;
                if (!Unit(*u, cp + ".unit", col.unit, text)) return false;
            }
            if (const json::Value* d = c.Find("default")) {
                if (d->IsObject()) {
                    const json::Value* f = d->Find("content");
                    if (!f || !f->IsString() || o.rowDomain.empty()) {
                        Err(d->line, cp + ".default", "{\"content\": ...} needs a field and a content row domain");
                        return false;
                    }
                    col.contentDefault = true;
                    col.contentField = f->AsString();
                } else if (d->IsInt() && d->AsInt() >= col.min && d->AsInt() <= col.max) {
                    col.def = int32_t(d->AsInt());
                } else {
                    Err(d->line, cp + ".default", "not an integer in min..max");
                    return false;
                }
            }
            if (const json::Value* b = c.Find("bind")) {
                if (o.scope != Scope::kRule) {
                    Err(b->line, cp + ".bind", "only a rule option may bind content fields");
                    return false;
                }
                col.bind = b->AsString();
            }
            o.columns.push_back(col);
        }
        if (const json::Value* checks = e.Find("check")) {
            for (const json::Value& ch : checks->Elements()) {
                const json::Value* col = ch.Find("column");
                bool known = col && std::any_of(o.columns.begin(), o.columns.end(),
                                                [&](const TableColumn& t) { return t.key == col->AsString(); });
                for (const auto& [op, rhs] : ch.Members()) {
                    if (op == "id" || op == "column") continue;
                    if (const json::Value* rc = rhs.Find("column"))
                        known = known && std::any_of(o.columns.begin(), o.columns.end(),
                                                     [&](const TableColumn& t) { return t.key == rc->AsString(); });
                }
                if (!known) {
                    Err(ch.line, p + ".check", "names an unknown column");
                    return false;
                }
            }
        }
        return true;
    }

    // A condition's option reference: own key, a dependency's "<mod>.<key>", or a built-in id.
    bool CheckReference(const std::string& ref, int line, const std::string& p, const OptionDecl** own) {
        *own = nullptr;
        if (ref.find('.') == std::string::npos) {
            *own = d_.Find(ref);
            if (!*own) {
                Err(line, p, "names the unknown option \"" + ref + "\"");
                return false;
            }
            return true;
        }
        if (BuiltinId(ref)) return true;
        const std::string mod = ref.substr(0, ref.find('.'));
        const bool dependency = std::any_of(d_.dependencies.begin(), d_.dependencies.end(), [&](const Dependency& d) {
            return d.id == mod && d.kind != Dependency::Kind::kIncompatible;
        });
        if (!dependency) {
            Err(line, p, "\"" + ref + "\" belongs to a mod that is not a dependency");
            return false;
        }
        return true;
    }

    bool ParseCondition(const json::Value& c, const std::string& p, Condition& out) {
        out.line = c.line;
        if (!c.IsObject()) {
            Err(c.line, p, "a condition must be a JSON object");
            return false;
        }
        if (const json::Value* all = c.Find("all")) return Children(*all, p + ".all", Condition::Kind::kAll, out);
        if (const json::Value* any = c.Find("any")) return Children(*any, p + ".any", Condition::Kind::kAny, out);
        if (const json::Value* n = c.Find("not")) {
            out.kind = Condition::Kind::kNot;
            Condition child;
            if (!ParseCondition(*n, p + ".not", child)) return false;
            out.children.push_back(std::move(child));
            return true;
        }
        if (const json::Value* m = c.Find("mod")) {
            out.kind = Condition::Kind::kMod;
            out.mod = m->AsString();
            if (const json::Value* v = c.Find("version")) out.version = v->AsString();
            return true;
        }
        if (const json::Value* ctx = c.Find("context")) {
            out.kind = Condition::Kind::kContext;
            out.context = ctx->AsString();
            if (out.context != "multiplayer" && out.context != "lobby" && out.context != "game" &&
                out.context != "menu") {
                Err(ctx->line, p + ".context", "must be multiplayer, lobby, game or menu");
                return false;
            }
            return true;
        }
        const json::Value* opt = c.Find("option");
        if (!opt || !opt->IsString()) {
            Err(c.line, p, "needs option / all / any / not / mod / context");
            return false;
        }
        out.option = opt->AsString();
        const OptionDecl* own = nullptr;
        if (!CheckReference(out.option, opt->line, p + ".option", &own)) return false;
        static const std::pair<const char*, Condition::Op> kOps[] = {
            {"eq", Condition::Op::kEq}, {"ne", Condition::Op::kNe},      {"lt", Condition::Op::kLt},
            {"le", Condition::Op::kLe}, {"gt", Condition::Op::kGt},      {"ge", Condition::Op::kGe},
            {"in", Condition::Op::kIn}, {"notIn", Condition::Op::kNotIn}};
        if (const json::Value* v = c.Find("contains")) {
            out.kind = Condition::Kind::kContains;
            out.operand = *v;
            if (own && (own->type != OptType::kSet || own->IndexOf(v->AsString()) < 0)) {
                Err(v->line, p + ".contains", "needs a set option and one of its values");
                return false;
            }
            return true;
        }
        for (const auto& [name, op] : kOps) {
            const json::Value* v = c.Find(name);
            if (!v) continue;
            out.kind = Condition::Kind::kCompare;
            out.op = op;
            out.operand = *v;
            if (own) return CheckOperand(*own, op, *v, p + "." + name);
            return true;
        }
        Err(c.line, p, "no comparison operator");
        return false;
    }

    bool CheckOperand(const OptionDecl& o, Condition::Op op, const json::Value& v, const std::string& p) {
        const bool ordered = op == Condition::Op::kLt || op == Condition::Op::kLe || op == Condition::Op::kGt ||
                             op == Condition::Op::kGe;
        const bool list = op == Condition::Op::kIn || op == Condition::Op::kNotIn;
        bool ok = true;
        if (o.type == OptType::kSet || o.type == OptType::kTable || o.type == OptType::kAction) {
            ok = false;
        } else if (ordered && o.type != OptType::kInt) {
            ok = false;
        } else if (list && o.type != OptType::kInt && o.type != OptType::kEnum) {
            ok = false;
        } else {
            std::vector<const json::Value*> operands;
            if (list) {
                if (!v.IsArray())
                    ok = false;
                else
                    for (const json::Value& e : v.Elements()) operands.push_back(&e);
            } else {
                operands.push_back(&v);
            }
            for (const json::Value* x : operands) {
                OptValue tmp;
                std::string why;
                if (o.type == OptType::kInt) {
                    if (!x->IsInt()) ok = false;  // any integer may be compared, not only the step grid's
                } else if (!ValueFromJson(o, *x, tmp, &why)) {
                    ok = false;
                }
            }
        }
        if (!ok)
            Err(v.line, p,
                "the operator or operand does not fit the option \"" + o.key + "\" (" + TypeName(o.type) + ")");
        return ok;
    }

    bool Children(const json::Value& list, const std::string& p, Condition::Kind kind, Condition& out) {
        out.kind = kind;
        if (!list.IsArray() || list.Elements().empty()) {
            Err(list.line, p, "needs a non-empty list of conditions");
            return false;
        }
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            Condition c;
            if (!ParseCondition(list.Elements()[i], p + "[" + std::to_string(i) + "]", c)) return false;
            out.children.push_back(std::move(c));
        }
        return true;
    }

    static void OwnRefs(const Condition& c, std::set<std::string>& out) {
        if (!c.option.empty() && c.option.find('.') == std::string::npos) out.insert(c.option);
        for (const Condition& ch : c.children) OwnRefs(ch, out);
    }

    void CheckCycles() {
        std::map<std::string, std::set<std::string>> edges;
        for (const OptionDecl& o : d_.options) {
            if (o.enabledIf) OwnRefs(*o.enabledIf, edges[o.key]);
            if (o.visibleIf) OwnRefs(*o.visibleIf, edges[o.key]);
        }
        std::map<std::string, int> state;  // 1 visiting, 2 done
        constexpr int kVisiting = 1, kDone = 2;
        std::function<bool(const std::string&)> visit = [&](const std::string& k) {
            if (state[k] == kVisiting) return false;
            if (state[k] == kDone) return true;
            state[k] = kVisiting;
            for (const std::string& n : edges[k])
                if (!visit(n)) return false;
            state[k] = kDone;
            return true;
        };
        for (const OptionDecl& o : d_.options)
            if (!visit(o.key)) {
                Err(o.line, SPath("options"), "the conditions of \"" + o.key + "\" form a cycle");
                return;
            }
    }

    void LayoutItems(const json::Value& list, const std::string& p, std::vector<LayoutItem>& out, int depth,
                     std::map<std::string, int>& seen, std::set<std::string>& groups, std::set<std::string>& pages) {
        if (!list.IsArray()) {
            Err(list.line, p, "not an array");
            return;
        }
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            const json::Value& e = list.Elements()[i];
            const std::string ip = p + "[" + std::to_string(i) + "]";
            LayoutItem item;
            if (e.IsString()) {
                item.kind = LayoutItem::Kind::kOption;
                item.id = e.AsString();
                const OptionDecl* o = d_.Find(item.id);
                if (!o) {
                    Err(e.line, ip, "the unknown option \"" + item.id + "\"");
                    continue;
                }
                if (o->visibility == Visibility::kHidden) {
                    Err(e.line, ip, "the hidden option \"" + item.id + "\" must not be in the layout");
                    continue;
                }
                if (++seen[item.id] > 1) Err(e.line, ip, "the option \"" + item.id + "\" is listed twice");
            } else if (const json::Value* g = e.Find("group")) {
                item.kind = LayoutItem::Kind::kGroup;
                item.id = g->AsString();
                if (!ValidKey(item.id)) Err(g->line, ip + ".group", "malformed group id");
                groups.insert(item.id);
                if (const json::Value* items = e.Find("items"))
                    LayoutItems(*items, ip + ".items", item.items, depth, seen, groups, pages);
                for (const LayoutItem& ch : item.items)
                    if (ch.kind == LayoutItem::Kind::kGroup) Err(e.line, ip, "a group inside a group");
            } else if (const json::Value* pg = e.Find("page")) {
                item.kind = LayoutItem::Kind::kPage;
                item.id = pg->AsString();
                if (!ValidKey(item.id)) Err(pg->line, ip + ".page", "malformed page id");
                if (!pages.insert(item.id).second) Err(pg->line, ip + ".page", "the page \"" + item.id + "\" twice");
                if (depth + 1 > kMaxLayoutDepth) {
                    Err(pg->line, ip, "pages nest deeper than " + std::to_string(kMaxLayoutDepth));
                    continue;
                }
                if (const json::Value* items = e.Find("items"))
                    LayoutItems(*items, ip + ".items", item.items, depth + 1, seen, groups, pages);
            } else {
                Err(e.line, ip, "an option key, {\"group\": ...} or {\"page\": ...}");
                continue;
            }
            out.push_back(std::move(item));
        }
    }

    void CountRows(const std::vector<LayoutItem>& items, const std::string& name) {
        int rows = 0;
        for (const LayoutItem& it : items) {
            rows += it.kind == LayoutItem::Kind::kGroup ? int(it.items.size()) + 1 : 1;
            if (it.kind == LayoutItem::Kind::kPage) CountRows(it.items, it.id);
        }
        if (rows > kWarnPageRows && !d_.builtin)
            Warn(0, SPath("layout"),
                 "the page \"" + name + "\" has more than " + std::to_string(kWarnPageRows) + " rows");
    }

    void Layout(const json::Value& layout) {
        std::map<std::string, int> seen;
        LayoutItems(layout, SPath("layout"), d_.layout, 1, seen, groups_, pages_);
        for (const OptionDecl& o : d_.options)
            if (o.visibility != Visibility::kHidden && !seen.count(o.key))
                Err(layout.line, SPath("layout"), "the option \"" + o.key + "\" is missing from the layout");
        CountRows(d_.layout, "main");
    }

    void Presets(const json::Value& list) {
        if (!list.IsArray()) {
            Err(list.line, SPath("presets"), "not an array");
            return;
        }
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            const json::Value& e = list.Elements()[i];
            const std::string p = SPath("presets[" + std::to_string(i) + "]");
            Preset preset;
            const json::Value* id = e.Find("id");
            if (!id || !ValidValueId(id->AsString())) {
                Err(e.line, p + ".id", "missing or malformed");
                continue;
            }
            preset.id = id->AsString();
            if (d_.FindPreset(preset.id)) {
                Err(id->line, p + ".id", "the preset \"" + preset.id + "\" twice");
                continue;
            }
            if (const json::Value* vals = e.Find("values")) {
                for (const auto& [k, v] : vals->Members()) {
                    const OptionDecl* o = d_.Find(k);
                    if (!o) {
                        Err(v.line, p + ".values." + k, "the unknown option \"" + k + "\"");
                        continue;
                    }
                    OptValue val;
                    if (CheckValue(*o, v, p + ".values." + k, val)) preset.values[k] = val;
                }
            }
            d_.presets.push_back(std::move(preset));
        }
        // a useless preset: every value equal to the defaults
        for (const Preset& pr : d_.presets) {
            bool differs = false;
            for (const auto& [k, v] : pr.values)
                if (const OptionDecl* o = d_.Find(k); o && v != o->def) differs = true;
            if (!differs) Warn(list.line, SPath("presets"), "the preset \"" + pr.id + "\" equals the defaults");
        }
    }

    void Constraints(const json::Value& list) {
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            const json::Value& e = list.Elements()[i];
            const std::string p = SPath("constraints[" + std::to_string(i) + "]");
            Constraint c;
            const json::Value* id = e.Find("id");
            if (!id || !ValidKey(id->AsString())) {
                Err(e.line, p + ".id", "missing or malformed");
                continue;
            }
            c.id = id->AsString();
            if (const json::Value* l = e.Find("level")) {
                if (l->AsString() == "warning")
                    c.error = false;
                else if (l->AsString() != "error")
                    Err(l->line, p + ".level", "must be error or warning");
            }
            const json::Value* when = e.Find("when");
            if (!when) {
                Err(e.line, p + ".when", "missing");
                continue;
            }
            if (!ParseCondition(*when, p + ".when", c.when)) continue;
            if (const json::Value* req = e.Find("require")) {
                Condition r;
                if (!ParseCondition(*req, p + ".require", r)) continue;
                c.require = std::move(r);
            }
            d_.constraints.push_back(std::move(c));
        }
    }

    void Migrations(const json::Value& list) {
        int expect = -1;
        std::set<std::string> everKeys;
        for (const OptionDecl& o : d_.options) everKeys.insert(o.key);
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            const json::Value& e = list.Elements()[i];
            const std::string p = SPath("migrations[" + std::to_string(i) + "]");
            Migration m;
            const json::Value* from = e.Find("from");
            const json::Value* to = e.Find("to");
            if (!from || !to || !from->IsInt() || !to->IsInt() || to->AsInt() <= from->AsInt()) {
                Err(e.line, p, "needs integer from < to");
                return;
            }
            m.from = int(from->AsInt());
            m.to = int(to->AsInt());
            if (expect >= 0 && m.from != expect) {
                Err(from->line, p + ".from", "a gap or overlap in the migration chain");
                return;
            }
            expect = m.to;
            if (const json::Value* r = e.Find("rename"))
                for (const auto& [k, v] : r->Members()) {
                    m.rename[k] = v.AsString();
                    everKeys.insert(k);
                }
            if (const json::Value* mv = e.Find("mapValues"))
                for (const auto& [k, v] : mv->Members())
                    for (const auto& [a, b] : v.Members()) m.mapValues[k][a] = b.AsString();
            if (const json::Value* mul = e.Find("multiply"))
                for (const auto& [k, v] : mul->Members()) m.multiply[k] = v.AsInt();
            if (const json::Value* add = e.Find("add"))
                for (const auto& [k, v] : add->Members()) m.add[k] = v.AsInt();
            if (const json::Value* s = e.Find("set"))
                for (const auto& [k, v] : s->Members()) m.set[k] = v;
            if (const json::Value* dr = e.Find("drop"))
                for (const json::Value& v : dr->Elements()) {
                    m.drop.push_back(v.AsString());
                    everKeys.insert(v.AsString());
                }
            d_.migrations.push_back(std::move(m));
        }
        for (const Migration& m : d_.migrations) {
            auto check = [&](const std::string& k) {
                if (!everKeys.count(k))
                    Err(list.line, SPath("migrations"), "a step names the key \"" + k + "\" that never existed");
            };
            for (const auto& [k, v] : m.mapValues) check(k);
            for (const auto& [k, v] : m.multiply) check(k);
            for (const auto& [k, v] : m.add) check(k);
            for (const auto& [k, v] : m.set) check(k);
        }
        if (!d_.migrations.empty() && d_.migrations.back().to != d_.settingsVersion)
            Err(list.line, SPath("migrations"), "the last step must end at the settings version");
    }

    void NeedText(const std::string& id, const std::string& what) {
        file_ = "lang/" + d_.defaultLanguage + ".json";
        if (!HasText(d_.defaultLanguage, id))
            Err(0, "", "the text \"" + id + "\" (" + what + ") is missing");
        else if (d_.defaultLanguage != content::kEnglish && !HasText(std::string(content::kEnglish), id))
            Warn(0, "", "the text \"" + id + "\" has no English version");
        file_ = "mod.json";
    }

    void Panels(const json::Value& list) {
        if (!list.IsArray()) {
            Err(list.line, SPath("panels"), "not an array");
            return;
        }
        for (size_t i = 0; i < list.Elements().size(); ++i) {
            const json::Value& e = list.Elements()[i];
            const std::string p = SPath("panels[" + std::to_string(i) + "]");
            PanelDecl panel;
            panel.line = e.line;
            const json::Value* id = e.Find("id");
            if (!id || !ValidKey(id->AsString())) {
                Err(e.line, p + ".id", "missing or malformed");
                continue;
            }
            panel.id = id->AsString();
            if (std::any_of(d_.panels.begin(), d_.panels.end(), [&](const PanelDecl& x) { return x.id == panel.id; })) {
                Err(id->line, p + ".id", "the panel \"" + panel.id + "\" twice");
                continue;
            }
            const json::Value* opts = e.Find("options");
            if (!opts || !opts->IsArray() || opts->Elements().empty()) {
                Err(e.line, p + ".options", "a panel needs a list of the mod's options");
                continue;
            }
            bool ok = true;
            for (const json::Value& o : opts->Elements()) {
                const int k = d_.IndexOf(o.AsString());
                if (k < 0) {
                    Err(o.line, p + ".options", "the unknown option \"" + o.AsString() + "\"");
                    ok = false;
                } else if (d_.options[size_t(k)].visibility == Visibility::kHidden) {
                    Err(o.line, p + ".options", "the hidden option \"" + o.AsString() + "\" cannot be on a panel");
                    ok = false;
                } else if (std::find(panel.options.begin(), panel.options.end(), k) != panel.options.end()) {
                    Err(o.line, p + ".options", "the option \"" + o.AsString() + "\" is listed twice");
                    ok = false;
                } else {
                    panel.options.push_back(k);
                    const OptType t = d_.options[size_t(k)].type;
                    if (t != OptType::kBool && t != OptType::kEnum && t != OptType::kFile)
                        Warn(o.line, p + ".options",
                             "\"" + o.AsString() +
                                 "\" is shown on the panel with its value only (change it on the mod's tab)");
                }
            }
            if (const json::Value* k = e.Find("hotkey")) {
                std::string chord;
                if (!k->IsString() || (!k->AsString().empty() && !NormalizeChord(k->AsString(), chord))) {
                    Err(k->line, p + ".hotkey", "not a key chord");
                    ok = false;
                }
                panel.hotkey = chord;
            }
            if (const json::Value* b = e.Find("buttons")) {
                for (const json::Value& x : b->Elements()) {
                    if (!OneOf(x.AsString(), kPanelButtonPlaces)) {
                        Err(x.line, p + ".buttons", "unknown button place \"" + x.AsString() + "\"");
                        ok = false;
                    } else {
                        panel.buttons.push_back(x.AsString());
                    }
                }
            }
            if (panel.hotkey.empty() && panel.buttons.empty())
                Warn(e.line, p, "no hotkey and no button: the panel opens only from the mod's tab");
            if (ok) d_.panels.push_back(std::move(panel));
        }
    }

    void Texts() {
        if (!texts_.count(d_.defaultLanguage)) {
            Err(0, "defaultLanguage", "lang/" + d_.defaultLanguage + ".json is missing");
            return;
        }
        NeedText("mod.name", "the mod's name");
        NeedText("mod.description", "the mod's description");
        for (const OptionDecl& o : d_.options) {
            if (o.visibility == Visibility::kHidden) continue;
            NeedText(o.labelId, "label");
            if (!HasText(d_.defaultLanguage, o.hintId)) {
                file_ = "lang/" + d_.defaultLanguage + ".json";
                Warn(0, "", "the option \"" + o.key + "\" has no hint (the label is shown)");
                file_ = "mod.json";
            }
            if (o.domain.empty() && (o.type == OptType::kEnum || o.type == OptType::kSet))
                for (const std::string& v : o.values) NeedText("option." + o.key + ".value." + v, "value name");
            if (o.zeroLabel) NeedText("option." + o.key + ".zero", "zero label");
            if (o.type == OptType::kAction) NeedText("option." + o.key + ".button", "button");
        }
        for (const std::string& g : groups_) NeedText("group." + g, "group");
        for (const std::string& p : pages_) NeedText("page." + p, "page");
        for (const Preset& p : d_.presets) NeedText("preset." + p.id, "preset");
        for (const Constraint& c : d_.constraints) NeedText("constraint." + c.id, "constraint message");
        for (const PanelDecl& p : d_.panels) NeedText("panel." + p.id, "panel title");
    }

    const std::map<std::string, std::map<std::string, std::string>>& texts_;
    const std::vector<std::string>& files_;
    ModDecl& d_;
    std::vector<Diagnostic>& diags_;
    std::string file_ = "mod.json";
    std::string settingsPrefix_ = "settings.";
    std::set<std::string> groups_, pages_;
};

bool ReadFile(const std::filesystem::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool JsonInt(const json::Value& v, int32_t& out) {
    if (!v.IsInt() || v.AsInt() < INT32_MIN || v.AsInt() > INT32_MAX) return false;
    out = int32_t(v.AsInt());
    return true;
}

}  // namespace

const char* TypeName(OptType t) {
    switch (t) {
    case OptType::kBool:
        return "bool";
    case OptType::kInt:
        return "int";
    case OptType::kEnum:
        return "enum";
    case OptType::kSet:
        return "set";
    case OptType::kTable:
        return "table";
    case OptType::kKey:
        return "key";
    case OptType::kColor:
        return "color";
    case OptType::kFile:
        return "file";
    case OptType::kString:
        return "string";
    case OptType::kAction:
        return "action";
    }
    return "?";
}

const char* ScopeName(Scope s) {
    switch (s) {
    case Scope::kUi:
        return "ui";
    case Scope::kRule:
        return "rule";
    case Scope::kSystem:
        return "system";
    }
    return "?";
}

int OptionDecl::IndexOf(const std::string& valueId) const {
    for (size_t i = 0; i < values.size(); ++i)
        if (values[i] == valueId) return int(i);
    return -1;
}

const OptionDecl* ModDecl::Find(const std::string& key) const {
    const int i = IndexOf(key);
    return i < 0 ? nullptr : &options[size_t(i)];
}
int ModDecl::IndexOf(const std::string& key) const {
    for (size_t i = 0; i < options.size(); ++i)
        if (options[i].key == key) return int(i);
    return -1;
}
const Preset* ModDecl::FindPreset(const std::string& presetId) const {
    for (const Preset& p : presets)
        if (p.id == presetId) return &p;
    return nullptr;
}
bool ModDecl::HasAdvanced() const {
    return std::any_of(options.begin(), options.end(),
                       [](const OptionDecl& o) { return o.visibility == Visibility::kAdvanced; });
}
bool ModDecl::HasRules() const {
    return std::any_of(options.begin(), options.end(), [](const OptionDecl& o) { return o.scope == Scope::kRule; });
}

std::string Diagnostic::Text() const {
    std::string s = file;
    if (line > 0) s += ":" + std::to_string(line);
    s += ": ";
    if (!path.empty()) s += path + ": ";
    s += error ? "" : "warning: ";
    return s + message;
}

std::string ModPackage::FirstError() const {
    for (const Diagnostic& d : diagnostics)
        if (d.error) return d.Text();
    return "";
}
int ModPackage::ErrorCount() const {
    return int(std::count_if(diagnostics.begin(), diagnostics.end(), [](const Diagnostic& d) { return d.error; }));
}

const std::vector<std::string>* DomainValues(const std::string& domain) {
    if (domain == "resource") return &kResources;
    if (domain == "terrain") return &kTerrains;
    if (domain == "faction") return &kFactions;
    return nullptr;
}
bool KnownDomain(const std::string& domain) { return OneOf(domain, kDomains); }

bool ValueValid(const OptionDecl& o, const OptValue& v, std::string* why) {
    auto fail = [&](const std::string& m) {
        if (why) *why = m;
        return false;
    };
    switch (o.type) {
    case OptType::kBool:
        return v.i == 0 || v.i == 1 ? true : fail("not a bool");
    case OptType::kInt:
        if (v.i < o.min || v.i > o.max)
            return fail(std::to_string(v.i) + " is outside " + std::to_string(o.min) + ".." + std::to_string(o.max));
        if ((int64_t(v.i) - o.min) % o.step != 0)
            return fail(std::to_string(v.i) + " is off the step " + std::to_string(o.step) + " from " +
                        std::to_string(o.min));
        return true;
    case OptType::kEnum:
        return v.i >= 0 && v.i < int(o.values.size()) ? true : fail("not one of the declared values");
    case OptType::kSet: {
        if (o.values.size() < size_t(kMaxSetValues) && (v.mask >> o.values.size()) != 0)
            return fail("a value outside the declared values");
        int count = 0;
        for (uint64_t m = v.mask; m; m &= m - 1) ++count;
        if (count < o.minCount) return fail("fewer than " + std::to_string(o.minCount) + " values chosen");
        if (o.maxCount && count > o.maxCount) return fail("more than " + std::to_string(o.maxCount) + " values chosen");
        return true;
    }
    case OptType::kKey: {
        std::string norm;
        if (!v.text.empty() && (!NormalizeChord(v.text, norm) || norm != v.text))
            return fail("\"" + v.text + "\" is not a key chord");
        return true;
    }
    case OptType::kColor: {
        uint32_t rgb = 0;
        return ColorRgb(v.text, rgb) ? true : fail("\"" + v.text + "\" is not a game colour or #rrggbb");
    }
    case OptType::kFile:
        return std::find(o.values.begin(), o.values.end(), v.text) != o.values.end()
                   ? true
                   : fail("\"" + v.text + "\" is not a file of the mod matching " + o.pattern);
    case OptType::kTable:
        for (const auto& [cell, value] : v.cells) {
            const size_t dot = cell.rfind('.');
            const std::string col = dot == std::string::npos ? "" : cell.substr(dot + 1);
            const auto it = std::find_if(o.columns.begin(), o.columns.end(),
                                         [&](const TableColumn& c) { return c.key == col; });
            if (it == o.columns.end()) return fail("the unknown column of cell " + cell);
            if (value < it->min || value > it->max) return fail("the cell " + cell + " is outside its range");
        }
        return true;
    case OptType::kString:
    case OptType::kAction:
        return true;
    }
    return false;
}

bool ValueFromJson(const OptionDecl& o, const json::Value& v, OptValue& out, std::string* why) {
    out = OptValue{};
    auto fail = [&](const std::string& m) {
        if (why) *why = m;
        return false;
    };
    switch (o.type) {
    case OptType::kBool:
        if (!v.IsBool()) return fail("expected true or false");
        out.i = v.AsBool() ? 1 : 0;
        break;
    case OptType::kInt:
        if (!JsonInt(v, out.i)) return fail("expected an integer");
        break;
    case OptType::kEnum:
        if (!v.IsString() || (out.i = o.IndexOf(v.AsString())) < 0) return fail("expected one of the declared values");
        break;
    case OptType::kSet:
        if (!v.IsArray()) return fail("expected a list of value ids");
        for (const json::Value& e : v.Elements()) {
            const int k = e.IsString() ? o.IndexOf(e.AsString()) : -1;
            if (k < 0) return fail("\"" + e.AsString() + "\" is not a declared value");
            if (out.mask & (uint64_t(1) << k)) return fail("\"" + e.AsString() + "\" is listed twice");
            out.mask |= uint64_t(1) << k;
        }
        break;
    case OptType::kKey:
        if (!v.IsString()) return fail("expected a key chord");
        if (!v.AsString().empty() && !NormalizeChord(v.AsString(), out.text))
            return fail("\"" + v.AsString() + "\" is not a key chord");
        break;
    case OptType::kColor:
    case OptType::kFile:
    case OptType::kString:
        if (!v.IsString()) return fail("expected a string");
        out.text = v.AsString();
        break;
    case OptType::kTable: {
        const json::Value* rows = v.IsObject() ? v.Find("rows") : nullptr;
        if (!rows || !rows->IsObject()) return fail("expected {\"rows\": {...}}");
        for (const auto& [row, cols] : rows->Members())
            for (const auto& [col, cell] : cols.Members()) {
                int32_t x = 0;
                if (!JsonInt(cell, x)) return fail("the cell " + row + "." + col + " is not an integer");
                out.cells[row + "." + col] = x;
            }
        break;
    }
    case OptType::kAction:
        return fail("an action has no value");
    }
    return ValueValid(o, out, why);
}

bool ValueFromIni(const OptionDecl& o, const std::string& raw, OptValue& out, std::string* why) {
    out = OptValue{};
    auto fail = [&](const std::string& m) {
        if (why) *why = m;
        return false;
    };
    std::string text = raw;
    switch (o.type) {
    case OptType::kBool:
        if (text != "0" && text != "1") return fail("expected 1 or 0");
        out.i = text == "1" ? 1 : 0;
        break;
    case OptType::kInt: {
        char* end = nullptr;
        const long long v = std::strtoll(text.c_str(), &end, kDecimalBase);
        if (text.empty() || !end || *end || v < INT32_MIN || v > INT32_MAX) return fail("expected an integer");
        out.i = int32_t(v);
        break;
    }
    case OptType::kEnum:
        if ((out.i = o.IndexOf(text)) < 0) return fail("\"" + text + "\" is not a declared value");
        break;
    case OptType::kSet: {
        std::stringstream ss(text);
        std::string item;
        while (std::getline(ss, item, ',')) {
            item.erase(0, item.find_first_not_of(' '));
            item.erase(item.find_last_not_of(' ') + 1);
            if (item.empty()) continue;
            const int k = o.IndexOf(item);
            if (k < 0) return fail("\"" + item + "\" is not a declared value");
            out.mask |= uint64_t(1) << k;
        }
        break;
    }
    case OptType::kKey:
        if (!text.empty() && !NormalizeChord(text, out.text)) return fail("\"" + text + "\" is not a key chord");
        break;
    case OptType::kTable:
        return fail("a table is stored cell by cell");
    default:
        out.text = text;
        break;
    }
    return ValueValid(o, out, why);
}

std::string ValueToIni(const OptionDecl& o, const OptValue& v) {
    switch (o.type) {
    case OptType::kBool:
    case OptType::kInt:
        return std::to_string(v.i);
    case OptType::kEnum:
        return v.i >= 0 && v.i < int(o.values.size()) ? o.values[size_t(v.i)] : "";
    case OptType::kSet: {
        std::string s;
        for (size_t k = 0; k < o.values.size(); ++k)
            if (v.mask & (uint64_t(1) << k)) s += (s.empty() ? "" : ", ") + o.values[k];
        return s;
    }
    default:
        return v.text;
    }
}

const std::vector<std::pair<std::string, uint32_t>>& GameTextColors() {
    // Names H3.TextColor draws, with its colours (res/text_color.cpp kNamedTextColours): any other name would not be
    // recognized in a {~colour} tag. The order is the shown names' (ui/mods/mods_window.cpp kColorNameKeys).
    static const std::vector<std::pair<std::string, uint32_t>> kColors = {
        {"White", 0xFFFFFF},    {"Gold", 0xFFD700},    {"H3Yellow", 0xF8FC00}, {"H3Orange", 0xF88000},
        {"H3Red", 0xF80000},    {"H3Green", 0x00FC00}, {"H3Cyan", 0x00FCF8},   {"H3Blue", 0x0000F8},
        {"H3Purple", 0xF800F8}, {"Grey", 0x808080},    {"Brown", 0xA52A2A},    {"Black", 0x000000}};
    return kColors;
}

bool ColorRgb(const std::string& colour, uint32_t& rgb) {
    for (const auto& [name, value] : GameTextColors())
        if (name == colour) {
            rgb = value;
            return true;
        }
    // The other names of H3.TextColor: SoD_SP's colour window offers them all.
    for (int i = 0; i < res::kNamedTextColourCount; ++i)
        if (colour == res::kNamedTextColours[i].name) {
            rgb = uint32_t(res::kNamedTextColours[i].rgb);
            return true;
        }
    if (colour.size() != size_t(kColorHexDigits) + 1 || colour[0] != '#') return false;
    uint32_t v = 0;
    for (size_t i = 1; i < colour.size(); ++i) {
        const char c = char(std::tolower(static_cast<unsigned char>(colour[i])));
        int d = -1;
        if (IsDigit(c))
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + kDecimalBase;
        if (d < 0) return false;
        v = v * kHexBase + uint32_t(d);
    }
    rgb = v;
    return true;
}

bool NormalizeChord(const std::string& chord, std::string& out) {
    KeyChord k;
    if (!ParseChord(chord, k)) return false;
    out = ChordText(k);
    return true;
}

bool VersionMatches(const std::string& version, const std::string& range) {
    if (range.empty()) return true;
    std::string op = "=";
    std::string rest = range;
    for (const char* o : {">=", "<=", ">", "<", "="})
        if (range.rfind(o, 0) == 0) {
            op = o;
            rest = range.substr(std::string(o).size());
            break;
        }
    bool ok1 = false, ok2 = false;
    const std::vector<int> a = ParseVersion(version, &ok1), b = ParseVersion(rest, &ok2);
    if (!ok1 || !ok2) return false;
    const int cmp = a < b ? -1 : (a > b ? 1 : 0);
    if (op == ">=") return cmp >= 0;
    if (op == "<=") return cmp <= 0;
    if (op == ">") return cmp > 0;
    if (op == "<") return cmp < 0;
    return cmp == 0;
}

void ValidateManifest(const json::Value& manifest, const json::Value* settings, const std::string& settingsFile,
                      const std::map<std::string, std::map<std::string, std::string>>& texts,
                      const std::vector<std::string>& folderFiles, ModDecl& out, std::vector<Diagnostic>& diags) {
    Validator(texts, folderFiles, out, diags).Run(manifest, settings, settingsFile);
}

ModPackage LoadModPackage(const std::string& folder) {
    namespace fs = std::filesystem;
    ModPackage pkg;
    pkg.folder = folder;
    const fs::path root = content::PathFromUtf8(folder);
    auto fail = [&](const std::string& file, int line, const std::string& msg) {
        pkg.diagnostics.push_back({true, file, line, "", msg});
        pkg.broken = true;
        return pkg;
    };
    std::string text;
    if (!ReadFile(root / "mod.json", text)) return fail("mod.json", 0, "cannot be read");
    json::Value manifest;
    json::ParseError pe;
    if (!json::Parse(text, manifest, &pe)) return fail("mod.json", pe.line, pe.message);
    // the package's files (for `file` options), relative with '/' separators
    std::vector<std::string> files;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string rel = content::Utf8FromPath(fs::relative(it->path(), root, ec));
        std::replace(rel.begin(), rel.end(), '\\', '/');
        files.push_back(rel);
    }
    // texts
    for (auto it = fs::directory_iterator(root / "lang", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != ".json") continue;
        const std::string lang = content::Utf8FromPath(it->path().stem());
        const std::string rel = "lang/" + content::Utf8FromPath(it->path().filename());
        std::string body, err;
        std::map<std::string, std::string> t;
        if (!ReadFile(it->path(), body) || !content::ParseFlatJson(body, t, &err)) {
            pkg.diagnostics.push_back({true, rel, 0, "", err.empty() ? "cannot be read" : err});
            continue;
        }
        pkg.texts[lang] = std::move(t);
    }
    // the settings block: inline or its own file
    const json::Value* settings = manifest.IsObject() ? manifest.Find("settings") : nullptr;
    json::Value settingsDoc;
    std::string settingsFile = "mod.json";
    if (settings && settings->IsString()) {
        settingsFile = settings->AsString();
        if (settingsFile.find("..") != std::string::npos || settingsFile.find(':') != std::string::npos)
            return fail("mod.json", settings->line, "settings: the file must be inside the mod");
        std::string body;
        if (!ReadFile(root / content::PathFromUtf8(settingsFile), body))
            return fail("mod.json", settings->line, "settings: the file " + settingsFile + " is missing");
        if (!json::Parse(body, settingsDoc, &pe)) return fail(settingsFile, pe.line, pe.message);
        settings = &settingsDoc;
    }
    ValidateManifest(manifest, settings, settingsFile, pkg.texts, files, pkg.decl, pkg.diagnostics);
    // a `file` option's names: the JSON file's own "name" text id
    for (OptionDecl& o : pkg.decl.options) {
        if (o.type != OptType::kFile) continue;
        for (const std::string& f : o.values) {
            std::string body;
            json::Value doc;
            const json::Value* name = nullptr;
            if (ReadFile(root / content::PathFromUtf8(f), body) && json::Parse(body, doc, nullptr) && doc.IsObject())
                name = doc.Find("name");
            o.fileNameIds.push_back(name && name->IsString() ? name->AsString() : "");
        }
    }
    pkg.broken = pkg.ErrorCount() > 0;
    return pkg;
}

std::vector<ModPackage> LoadModsFolder(const std::string& modsFolder) {
    namespace fs = std::filesystem;
    std::vector<ModPackage> out;
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (auto it = fs::directory_iterator(content::PathFromUtf8(modsFolder), ec); !ec && it != fs::directory_iterator();
         it.increment(ec))
        if (it->is_directory(ec) && fs::exists(it->path() / "mod.json", ec)) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    std::map<std::string, std::string> ids;
    for (const fs::path& d : dirs) {
        ModPackage p = LoadModPackage(content::Utf8FromPath(d));
        if (!p.decl.id.empty()) {
            auto [it, fresh] = ids.emplace(p.decl.id, content::Utf8FromPath(d.filename()));
            if (!fresh) {
                p.diagnostics.push_back({true, "mod.json", 0, "id", "the id is used by the mod in " + it->second});
                p.broken = true;
            }
        }
        out.push_back(std::move(p));
    }
    return out;
}

}  // namespace h3::mod
