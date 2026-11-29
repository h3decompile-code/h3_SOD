#pragma once
// h3_mod.ini as the mods' options store reads and writes it (docs/mod-settings.md 3.8, answer 21): sections
// [Mod.<id>] (ui and system values) and [Mod.<id>.Rules] (the starting values of rule options), each with
// SettingsVersion= and Preset=. Only the sections the caller replaces are rewritten: every other section (the
// built-in options', a removed mod's) keeps its lines byte for byte, so settings come back when a mod is reinstalled.
#include <string>
#include <utility>
#include <vector>

namespace h3::mod {

class IniFile {
public:
    struct Section {
        std::string name;
        std::vector<std::pair<std::string, std::string>> values;  // in file order
        std::vector<std::string> raw;  // the section's lines after its header, as read (kept when not replaced)
        bool replaced = false;
        const std::string* Find(const std::string& key) const;
    };

    // Parses an ini text (a UTF-8 byte order mark is skipped; ';' and '#' start comments; keys are case-sensitive).
    void Parse(const std::string& text);
    bool Load(const std::string& path);  // false when the file cannot be read (an empty file is fine)
    std::string Text() const;
    bool Save(const std::string& path) const;

    const Section* Find(const std::string& name) const;
    // A section replaced by `values` (created at the end when missing).
    void Replace(const std::string& name, std::vector<std::pair<std::string, std::string>> values);
    void Remove(const std::string& name);
    const std::vector<Section>& Sections() const { return sections_; }

private:
    std::vector<std::string> head_;  // lines before the first section
    std::vector<Section> sections_;
};

}  // namespace h3::mod
