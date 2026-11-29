// The mod version's texts (h3/content/text.h): the fallback chain, the plural forms, a missing key, the language
// detection from game text bytes, the code page conversion and the shipped lang\ files.
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "test.h"

using namespace h3::content;

namespace {
TextStore MakeStore() {
    TextStore s;
    s.AddTexts("core", "en",
               {{"hello", "Hello"}, {"onlyEn", "English only"}, {"days", "{n, plural, one {# day} other {# days}}"}});
    s.AddTexts("core", "ru", {{"hello", "Привет"}, {"days", "{n, plural, one {# день} few {# дня} many {# дней}}"}});
    s.AddTexts("mod_x", "de", {{"name", "Breite Welt"}, {"both", "deutsch"}});
    s.AddTexts("mod_x", "en", {{"both", "english"}});
    s.SetDefaultLanguage("mod_x", "de");
    return s;
}
}  // namespace

TEST(Lang_FallbackChain) {
    TextStore s = MakeStore();
    s.SetLanguage("ru");
    CHECK(s.Get("core", "hello") == "Привет");         // the chosen language
    CHECK(s.Get("core", "onlyEn") == "English only");  // else English
    CHECK(s.Get("mod_x", "both") == "english");        // English before the mod's default language
    CHECK(s.Get("mod_x", "name") == "Breite Welt");    // else the owner's default language
    s.SetLanguage("de");
    CHECK(s.Get("mod_x", "both") == "deutsch");
    CHECK(s.Get("core", "hello") == "Hello");  // no German file for core: English
    CHECK(s.Missing().empty());
    CHECK(s.Languages("core") == std::vector<std::string>({"en", "ru"}));
}

TEST(Lang_MissingKey) {
    TextStore s = MakeStore();
    std::vector<std::string> log;
    s.SetLog([&](const std::string& line) { log.push_back(line); });
    s.SetLanguage("ru");
    CHECK(s.Get("core", "no.such.key") == "no.such.key");
    CHECK(s.Get("core", "no.such.key") == "no.such.key");
    CHECK(s.Get("nobody", "x.y") == "x.y");  // an unknown owner too
    CHECK_EQ(log.size(), size_t(2));         // once per owner and key
    CHECK(s.Missing().count({"core", "no.such.key"}) == 1);
    CHECK(s.Find("core", "no.such.key") == nullptr);
}

TEST(Lang_PluralForms) {
    CHECK(PluralFormOf("ru", 1) == PluralForm::kOne);
    CHECK(PluralFormOf("ru", 21) == PluralForm::kOne);
    CHECK(PluralFormOf("ru", 101) == PluralForm::kOne);
    CHECK(PluralFormOf("ru", 11) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", 111) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", 2) == PluralForm::kFew);
    CHECK(PluralFormOf("ru", 4) == PluralForm::kFew);
    CHECK(PluralFormOf("ru", 22) == PluralForm::kFew);
    CHECK(PluralFormOf("ru", 12) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", 14) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", 0) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", 5) == PluralForm::kMany);
    CHECK(PluralFormOf("ru", -3) == PluralForm::kFew);
    CHECK(PluralFormOf("en", 1) == PluralForm::kOne);
    CHECK(PluralFormOf("en", 0) == PluralForm::kOther);
    CHECK(PluralFormOf("en", 21) == PluralForm::kOther);

    TextStore s = MakeStore();
    s.SetLanguage("ru");
    CHECK(s.Get("core", "days", {{"n", 1}}) == "1 день");
    CHECK(s.Get("core", "days", {{"n", 3}}) == "3 дня");
    CHECK(s.Get("core", "days", {{"n", 11}}) == "11 дней");
    CHECK(s.Get("core", "days", {{"n", 25}}) == "25 дней");
    s.SetLanguage("en");
    CHECK(s.Get("core", "days", {{"n", 1}}) == "1 day");
    CHECK(s.Get("core", "days", {{"n", 3}}) == "3 days");
}

TEST(Lang_Format) {
    CHECK(FormatLocalized("{a} and {b}", "en", {{"a", "x"}, {"b", 5}}) == "x and 5");
    CHECK(FormatLocalized("{b}, then {a}", "en", {{"a", "x"}, {"b", "y"}}) == "y, then x");  // any order
    CHECK(FormatLocalized("{missing} stays", "en", {}) == "{missing} stays");
    CHECK(FormatLocalized("{{literal}} #", "en", {}) == "{literal} #");
    CHECK(FormatLocalized("unclosed {a", "en", {{"a", "x"}}) == "unclosed {a");
    // A string argument holding a number chooses a branch; =N beats the form; `other` stands in for a missing form.
    CHECK(FormatLocalized("{n, plural, =0 {none} one {# item} other {# items}}", "en", {{"n", "0"}}) == "none");
    CHECK(FormatLocalized("{n, plural, one {# of {who}} other {# of {who}}}", "en", {{"n", 2}, {"who", "us"}}) ==
          "2 of us");
    CHECK(FormatLocalized("{n, plural, one {одна} other {другое}}", "ru", {{"n", 5}}) == "другое");
    CHECK(FormatLocalized("{n, plural, one {x}}", "en", {{"n", "abc"}}) == "{n, plural, one {x}}");
}

TEST(Lang_ParseFlatJson) {
    std::map<std::string, std::string> m;
    CHECK(ParseFlatJson("\xEF\xBB\xBF{ \"a\": \"b\\n\\u0416\\ud83d\\ude00\", \"c\": \"\" }", m));
    CHECK(m["a"] == "b\n\xD0\x96\xF0\x9F\x98\x80");
    CHECK(m.count("c") == 1);
    std::string error;
    std::map<std::string, std::string> bad;
    CHECK(!ParseFlatJson("{\"a\": 1}", bad, &error));
    CHECK(!error.empty());
    CHECK(!ParseFlatJson("{\"a\": \"b\",}", bad));
    CHECK(!ParseFlatJson("{\"a\": \"b\"} x", bad));
    CHECK(ParseFlatJson("{}", bad));
}

TEST(Lang_DetectAndResolve) {
    const std::string en = "Heroes of Might and Magic III\r\nThe game is over. Would you like to play again?\r\n";
    const std::string ru =
        "\xC3\xE5\xF0\xEE\xE8 \xCC\xE5\xF7\xE0 \xE8 \xCC\xE0\xE3\xE8\xE8 III\r\n"
        "\xC8\xE3\xF0\xE0 \xEE\xEA\xEE\xED\xF7\xE5\xED\xE0. \xD1\xFB\xE3\xF0\xE0\xF2\xFC "
        "\xE5\xF9\xB8 \xF0\xE0\xE7?\r\n";
    CHECK(ClassifyGameText(reinterpret_cast<const uint8_t*>(en.data()), en.size()) == "en");
    CHECK(ClassifyGameText(reinterpret_cast<const uint8_t*>(ru.data()), ru.size()) == "ru");
    CHECK(ClassifyGameText(reinterpret_cast<const uint8_t*>("ab"), 2).empty());
    CHECK(ResolveLanguage("", "ru") == "ru");
    CHECK(ResolveLanguage("Auto", "ru") == "ru");
    CHECK(ResolveLanguage(" EN ", "ru") == "en");
    CHECK(ResolveLanguage("", "") == "en");
    // The reference install is the Russian build (H3_ORIGINAL_DIR from the environment, as the diff tests take it, else the
    // build's).
    std::string game = std::getenv("H3_ORIGINAL_DIR") ? std::getenv("H3_ORIGINAL_DIR") : "";
#ifdef H3_ORIGINAL_DIR
    if (game.empty()) game = H3_ORIGINAL_DIR;
#endif
    if (!game.empty() && std::filesystem::exists(game + "/Data")) CHECK(DetectGameLanguage(game + "/Data") == "ru");
}

TEST(Lang_GameCodepage) {
    CHECK(ToGameCodepage("Привет, Ёж — №1", "ru") ==
          "\xCF\xF0\xE8\xE2\xE5\xF2, \xA8\xE6 \x97 \xB9"
          "1");
    CHECK(ToGameCodepage("café – “x”", "en") == "caf\xE9 \x96 \x93x\x94");
    CHECK(ToGameCodepage("Ж", "en") == "?");
    CHECK(ToGameCodepage("€", "en") == "\x80");
    CHECK(ToGameCodepage("€", "ru") == "\x88");
    CHECK(ToGameCodepage("é", "ru") == "?");
    CHECK(ToGameCodepage("\xFF", "en") == "?");  // not UTF-8
}

TEST(Lang_ShippedFiles) {
    // lang\en.json and lang\ru.json parse and hold the same keys (tools/scripts/lang_check.py checks the rest).
    const std::filesystem::path dir = PathFromUtf8(H3_LANG_DIR);
    TextStore s;
    std::vector<std::string> errors;
    CHECK_EQ(s.LoadFolder("core", Utf8FromPath(dir), &errors), 2);
    CHECK(errors.empty());
    s.SetLanguage("ru");
    CHECK(s.Get("core", "control.error.tooManyCells", {{"max", 16384}}) == "больше 16384 клеток");
    CHECK(s.Get("core", "control.error.tooManyCells", {{"max", 21}}) == "больше 21 клетки");
    s.SetLanguage("en");
    CHECK(s.Get("core", "control.error.noHero", {{"id", 7}}) == "no hero 7");
    CHECK(s.Missing().empty());
}
