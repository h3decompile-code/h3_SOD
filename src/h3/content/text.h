#pragma once
// The texts the mod version adds (docs/architecture-plan.md 3.2 "Localization", docs/settings-ui.md section 11,
// docs/mod-settings.md section 2.3): our own messages, the settings UI and lobby, the built-in option groups' names
// and hints, every mod's texts. Not the original game's texts: those stay in the LOD files and are read as before.
//
// Texts are keyed by id per owner: "core" (our own, lang/<code>.json), a built-in option group ("hd", "sodsp":
// lang/<group>/<code>.json) or a mod (its package's lang/<code>.json). A file is a flat UTF-8 JSON object
// {"id": "text"}. A text is looked up in the chosen language, else in English, else in the owner's default language
// (a mod's manifest; English for ours); a key missing everywhere is logged once and shown as the key itself.
//
// Placeholders are named, so the word order may differ per language:
//   {name}                                   the argument's value
//   {count, plural, one {...} few {...} many {...} other {...}}
//                                            a branch by the number's plural form in the text's language; inside a
//                                            branch `#` is the number and other placeholders work
//   {{ and }}                                literal braces
// Plural forms: Russian (and Ukrainian, Belarusian) one / few / many (1, 21 / 2-4, 22-24 / 0, 5-20, 11-14);
// every other language one / other (1 / the rest). A branch missing for the form falls back to `other`, then `many`.
//
// Strings are UTF-8 throughout; ToGameCodepage converts one for the game's fonts (the original's 8-bit code page).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace h3::content {

// Our own texts' owner and the language every one of our texts exists in.
inline constexpr std::string_view kCoreOwner = "core";
inline constexpr std::string_view kEnglish = "en";
inline constexpr std::string_view kRussian = "ru";

// One named argument of a text: a string or a number (a number can choose a plural branch).
struct TextArg {
    TextArg(std::string argName, std::string text) : name(std::move(argName)), value(std::move(text)) {}
    TextArg(std::string argName, const char* text) : name(std::move(argName)), value(text ? text : "") {}
    TextArg(std::string argName, std::string_view text) : name(std::move(argName)), value(text) {}
    TextArg(std::string argName, int n) : TextArg(std::move(argName), static_cast<long long>(n)) {}
    TextArg(std::string argName, long n) : TextArg(std::move(argName), static_cast<long long>(n)) {}
    TextArg(std::string argName, unsigned n) : TextArg(std::move(argName), static_cast<long long>(n)) {}
    TextArg(std::string argName, long long n)
        : name(std::move(argName)), value(std::to_string(n)), isNumber(true), number(n) {}

    std::string name;
    std::string value;
    bool isNumber = false;
    long long number = 0;
};

enum class PluralForm { kOne, kFew, kMany, kOther };
// The plural form of `n` in `language` (see the header comment).
PluralForm PluralFormOf(std::string_view language, long long n);

// A text with its placeholders filled in `language`'s plural rules. An unknown placeholder stays as written
// ("{name}"); a syntax error (an unclosed brace) leaves the rest of the text as it is.
std::string FormatLocalized(std::string_view text, std::string_view language, std::initializer_list<TextArg> args);
std::string FormatLocalized(std::string_view text, std::string_view language, const std::vector<TextArg>& args);

// A flat JSON object of strings (a language file). false with *error set on a syntax error or a non-string value;
// a repeated key keeps the last value. A UTF-8 byte order mark is skipped.
bool ParseFlatJson(std::string_view json, std::map<std::string, std::string>& out, std::string* error = nullptr);

class TextStore {
public:
    using LogFn = std::function<void(const std::string&)>;

    // The chosen language ("en", "ru", ...): ResolveLanguage's result.
    void SetLanguage(std::string language) { language_ = std::move(language); }
    const std::string& Language() const { return language_; }
    // The installed game's own language (DetectGameLanguage; its fonts' code page: ToGameCodepage). Default "en".
    void SetGameLanguage(std::string language) { gameLanguage_ = std::move(language); }
    const std::string& GameLanguage() const { return gameLanguage_; }
    // Where "missing text" lines go (once per owner and key). Default: nowhere.
    void SetLog(LogFn log) { log_ = std::move(log); }

    // The owner's default language (the last step of the chain; a mod's manifest `defaultLanguage`). Default "en".
    void SetDefaultLanguage(std::string_view owner, std::string language);
    // Adds (or replaces) texts of one owner in one language.
    void AddTexts(std::string_view owner, std::string_view language, std::map<std::string, std::string> texts);
    // Loads one language file. false with *error set when it cannot be read or parsed (nothing is added then).
    bool LoadFile(std::string_view owner, std::string_view language, const std::string& path,
                  std::string* error = nullptr);
    // Loads every <code>.json of a folder for the owner (the code is the file name). The number of files loaded;
    // files that fail go to *errors.
    int LoadFolder(std::string_view owner, const std::string& folder, std::vector<std::string>* errors = nullptr);
    void Clear();

    // The raw text through the chain (chosen language, English, the owner's default), nullptr when missing.
    const std::string* Find(std::string_view owner, std::string_view key) const;
    // The text formatted in the language it was found in; the key itself (logged once) when missing.
    std::string Get(std::string_view owner, std::string_view key, std::initializer_list<TextArg> args = {}) const;
    std::string Get(std::string_view owner, std::string_view key, const std::vector<TextArg>& args) const;

    bool HasOwner(std::string_view owner) const;
    // The languages the owner has a file in, sorted.
    std::vector<std::string> Languages(std::string_view owner) const;
    // Owner + key pairs reported missing so far (for a checker or a test).
    const std::set<std::pair<std::string, std::string>>& Missing() const { return missing_; }

private:
    struct Owner {
        std::string defaultLanguage{kEnglish};
        std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> byLanguage;
    };
    const std::string* FindIn(const Owner& owner, std::string_view language, std::string_view key) const;
    const std::string* FindWithLanguage(std::string_view owner, std::string_view key, std::string* language) const;
    std::string Missing(std::string_view owner, std::string_view key) const;

    std::string language_{kEnglish};
    std::string gameLanguage_{kEnglish};
    std::map<std::string, Owner, std::less<>> owners_;
    LogFn log_;
    mutable std::set<std::pair<std::string, std::string>> missing_;
};

// The process's store (the game's texts of ours and the mods').
TextStore& Texts();
// The text of the process's store: LocalText("core", "game.noHumanPlayer"), LocalText("core", "x", {{"count", 3}}).
inline std::string LocalText(std::string_view owner, std::string_view key, std::initializer_list<TextArg> args = {}) {
    return Texts().Get(owner, key, args);
}
// Our own text (owner "core").
inline std::string CoreText(std::string_view key, std::initializer_list<TextArg> args = {}) {
    return Texts().Get(kCoreOwner, key, args);
}

// Our own text for the game's fonts (a dialog of the game): CoreText in the game's code page.
std::string CoreGameText(std::string_view key, std::initializer_list<TextArg> args = {});

// --- The game's language ---
// The language of a game text file's bytes (GENRLTXT.TXT): "ru" when the letters are mostly code page 1251 Cyrillic
// (bytes 0xc0..0xff), "en" when they are mostly ASCII, "" when there are too few letters to tell.
std::string ClassifyGameText(const uint8_t* data, size_t size);
// The installed game's language from its data folder (Data\H3bitmap.lod's GENRLTXT.TXT); "" when it cannot be read.
std::string DetectGameLanguage(const std::string& dataDir);
// The language to use: the setting when it names one (not empty, not "auto"; lower-cased), else the detected game
// language, else English.
std::string ResolveLanguage(std::string_view setting, std::string_view detected);

// A UTF-8 text in the code page of the game's fonts: 1251 for a Russian game, else 1252. A character the code page
// does not have becomes '?'.
std::string ToGameCodepage(std::string_view utf8, std::string_view gameLanguage);

// UTF-8 <-> std::filesystem::path (C++20's u8string is std::u8string, u8path is deprecated).
std::filesystem::path PathFromUtf8(std::string_view utf8);
std::string Utf8FromPath(const std::filesystem::path& path);

}  // namespace h3::content
