#pragma once
// The texts of one built-in option group (builtin_options.h): what a mod's package has in its language files.
#include <utility>
#include <vector>

namespace h3::mod {

struct GroupTexts {
    const char* id;
    const char* nameEn;
    const char* descEn;
    const char* nameRu;
    const char* descRu;
    const char* presetEn;
    const char* presetRu;
    std::vector<std::pair<const char*, std::pair<const char*, const char*>>> sections;  // id -> {en, ru}, in the window's order
};

}  // namespace h3::mod
