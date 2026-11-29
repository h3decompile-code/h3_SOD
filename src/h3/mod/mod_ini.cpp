#include "h3/mod/mod_ini.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>

#include "h3/content/text.h"

namespace h3::mod {

namespace {
constexpr std::string_view kBom = "\xEF\xBB\xBF";

std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}
}  // namespace

const std::string* IniFile::Section::Find(const std::string& key) const {
    for (const auto& [k, v] : values)
        if (k == key) return &v;
    return nullptr;
}

void IniFile::Parse(const std::string& text) {
    head_.clear();
    sections_.clear();
    std::string body = text;
    if (body.compare(0, kBom.size(), kBom) == 0) body.erase(0, kBom.size());
    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = Trim(line);
        constexpr size_t kBrackets = 2;  // "[" and "]"
        if (t.size() >= kBrackets && t.front() == '[' && t.back() == ']') {
            Section s;
            s.name = Trim(t.substr(1, t.size() - kBrackets));
            sections_.push_back(std::move(s));
            continue;
        }
        if (sections_.empty()) {
            head_.push_back(line);
            continue;
        }
        Section& s = sections_.back();
        s.raw.push_back(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        s.values.emplace_back(Trim(t.substr(0, eq)), Trim(t.substr(eq + 1)));
    }
}

bool IniFile::Load(const std::string& path) {
    std::ifstream f(content::PathFromUtf8(path), std::ios::binary);
    if (!f) return false;
    Parse(std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()));
    return true;
}

std::string IniFile::Text() const {
    std::string out;
    for (const std::string& l : head_) out += l + "\r\n";
    for (const Section& s : sections_) {
        out += "[" + s.name + "]\r\n";
        if (!s.replaced) {
            for (const std::string& l : s.raw) out += l + "\r\n";
            continue;
        }
        for (const auto& [k, v] : s.values) out += k + "=" + v + "\r\n";
        out += "\r\n";
    }
    return out;
}

bool IniFile::Save(const std::string& path) const {
    std::ofstream f(content::PathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    const std::string t = Text();
    f.write(t.data(), std::streamsize(t.size()));
    return bool(f);
}

const IniFile::Section* IniFile::Find(const std::string& name) const {
    for (const Section& s : sections_)
        if (s.name == name) return &s;
    return nullptr;
}

void IniFile::Replace(const std::string& name, std::vector<std::pair<std::string, std::string>> values) {
    for (Section& s : sections_)
        if (s.name == name) {
            s.values = std::move(values);
            s.replaced = true;
            return;
        }
    Section s;
    s.name = name;
    s.values = std::move(values);
    s.replaced = true;
    sections_.push_back(std::move(s));
}

void IniFile::Remove(const std::string& name) {
    sections_.erase(
        std::remove_if(sections_.begin(), sections_.end(), [&](const Section& s) { return s.name == name; }),
        sections_.end());
}

}  // namespace h3::mod
