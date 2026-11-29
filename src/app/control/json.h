#pragma once
// A small JSON value for the control API (docs/architecture-plan.md 3.7, re/notes/mcp-control.md): parse, build,
// dump. Portable (no WinAPI): h3_unit tests it, h3_game and h3_mcp share it. Objects keep their keys in insertion
// order (the dumps are stable and readable). Strings are UTF-8; the parser decodes \u escapes (surrogate pairs too).
// Numbers keep an integer when the text has no fraction or exponent and fits in 64 bits, else a double.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace app::control {

class Json {
public:
    enum class Type { kNull, kBool, kNumber, kString, kArray, kObject };

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type_(Type::kBool), bool_(b) {}
    Json(int v) : type_(Type::kNumber), isInt_(true), int_(v) {}
    Json(unsigned v) : type_(Type::kNumber), isInt_(true), int_(v) {}
    Json(long v) : type_(Type::kNumber), isInt_(true), int_(v) {}
    Json(unsigned long v) : type_(Type::kNumber), isInt_(true), int_(int64_t(v)) {}
    Json(long long v) : type_(Type::kNumber), isInt_(true), int_(v) {}
    Json(unsigned long long v) : type_(Type::kNumber), isInt_(true), int_(int64_t(v)) {}
    Json(double v) : type_(Type::kNumber), double_(v) {}
    Json(const char* s) : type_(Type::kString), string_(s ? s : "") {}
    Json(std::string s) : type_(Type::kString), string_(std::move(s)) {}

    static Json Array() { Json j; j.type_ = Type::kArray; return j; }
    static Json Object() { Json j; j.type_ = Type::kObject; return j; }

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::kNull; }
    bool IsBool() const { return type_ == Type::kBool; }
    bool IsNumber() const { return type_ == Type::kNumber; }
    bool IsInteger() const;  // a number with an integral value
    bool IsString() const { return type_ == Type::kString; }
    bool IsArray() const { return type_ == Type::kArray; }
    bool IsObject() const { return type_ == Type::kObject; }

    bool AsBool(bool def = false) const { return type_ == Type::kBool ? bool_ : def; }
    double AsDouble(double def = 0) const;
    int64_t AsInt(int64_t def = 0) const;
    const std::string& AsString() const;  // "" for a non-string

    // Arrays.
    Json& Push(Json v);
    size_t Size() const;  // elements of an array, members of an object, else 0
    const Json& At(size_t i) const;  // a null value past the end
    const std::vector<Json>& Elements() const { return array_; }

    // Objects. operator[] turns a null value into an object and adds the key when it is missing.
    Json& operator[](const std::string& key);
    const Json* Find(const std::string& key) const;
    bool Has(const std::string& key) const { return Find(key) != nullptr; }
    const std::vector<std::pair<std::string, Json>>& Members() const { return object_; }

    bool operator==(const Json& o) const;
    bool operator!=(const Json& o) const { return !(*this == o); }

    // Compact text (no spaces, no newlines: one value per line on the wire). Non-finite doubles dump as null.
    std::string Dump() const;
    // The parse of a whole text (whitespace around the value only). nullopt with *error set on a syntax error, a
    // nesting deeper than 128 or trailing text.
    static std::optional<Json> Parse(const std::string& text, std::string* error = nullptr);

private:
    void DumpTo(std::string& out) const;

    Type type_ = Type::kNull;
    bool bool_ = false;
    bool isInt_ = false;
    int64_t int_ = 0;
    double double_ = 0;
    std::string string_;
    std::vector<Json> array_;
    std::vector<std::pair<std::string, Json>> object_;
};

// A string escaped as a JSON string literal (with the quotes).
std::string JsonQuote(const std::string& s);

}  // namespace app::control
