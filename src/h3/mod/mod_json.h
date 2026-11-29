#pragma once
// A small JSON document for mod manifests (docs/mod-settings.md section 10.1: every message names the file, the JSON
// path and the line). Portable, no exceptions: Parse reports the first syntax error with its line. Objects keep their
// members in file order; every value remembers the line it starts on. Numbers keep an integer when the text has no
// fraction or exponent and fits in 64 bits.
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace h3::mod::json {

class Value {
public:
    enum class Type { kNull, kBool, kInt, kDouble, kString, kArray, kObject };

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::kNull; }
    bool IsBool() const { return type_ == Type::kBool; }
    bool IsInt() const { return type_ == Type::kInt; }
    bool IsNumber() const { return type_ == Type::kInt || type_ == Type::kDouble; }
    bool IsString() const { return type_ == Type::kString; }
    bool IsArray() const { return type_ == Type::kArray; }
    bool IsObject() const { return type_ == Type::kObject; }

    bool AsBool() const { return bool_; }
    int64_t AsInt() const { return int_; }
    double AsDouble() const { return type_ == Type::kInt ? static_cast<double>(int_) : double_; }
    const std::string& AsString() const { return string_; }
    const std::vector<Value>& Elements() const { return elements_; }
    const std::vector<std::pair<std::string, Value>>& Members() const { return members_; }
    // The member's value, nullptr when absent (or this is not an object).
    const Value* Find(std::string_view key) const;
    int line = 0;

    static Value MakeNull(int line);
    static Value MakeBool(bool b, int line);
    static Value MakeInt(int64_t v, int line);
    static Value MakeDouble(double v, int line);
    static Value MakeString(std::string s, int line);
    static Value MakeArray(int line);
    static Value MakeObject(int line);
    void Push(Value v) { elements_.push_back(std::move(v)); }
    void Add(std::string key, Value v) { members_.emplace_back(std::move(key), std::move(v)); }

    // The value as compact JSON text (members in order).
    std::string Dump() const;
    bool operator==(const Value& o) const;
    bool operator!=(const Value& o) const { return !(*this == o); }

private:
    Type type_ = Type::kNull;
    bool bool_ = false;
    int64_t int_ = 0;
    double double_ = 0;
    std::string string_;
    std::vector<Value> elements_;
    std::vector<std::pair<std::string, Value>> members_;
};

struct ParseError {
    int line = 0;
    std::string message;
};

// Parses a whole document (a UTF-8 byte order mark is skipped). false with *error set on a syntax error, invalid
// UTF-8 or trailing text.
bool Parse(std::string_view text, Value& out, ParseError* error);

}  // namespace h3::mod::json
