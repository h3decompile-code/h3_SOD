#include "h3/mod/hd_packs.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <tuple>

#include "h3/content/text.h"
#include "h3/core/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/res/lodset.h"

namespace h3::mod {
namespace {

namespace fs = std::filesystem;

// "Balance and gameplay ...": not part of our game (decision, 2026-12-25).
constexpr const char* kSkippedPrefixes[] = {"SuperFix_Common", "Balance and gameplay"};
constexpr char kSodSpModule[] = "SoD_SP.dll";  // a copy of SoD_SP: built in, with an entry of its own
constexpr char kSuperRusModule[] = "SUPER_RUS.DLL", kSuperRusReplaces[] = "eng+rus fonts", kNoModules[] = "HW_rules", kExeMagic[] = "MZ";
constexpr uint32_t kHashStart = 2166136261u, kHashPrime = 16777619u;  // FNV-1a
constexpr size_t kHashTextSize = 12;                                  // "_", 8 digits, the end
constexpr size_t kIdNameChars = 16;  // of the folder's name in the package id (at most 32 characters)

json::Value Str(const std::string& s) { return json::Value::MakeString(s, 0); }

bool BeginsWithI(const std::string& s, const char* prefix) {
    return StrCmpI(s.substr(0, std::strlen(prefix)).c_str(), prefix) == 0;
}

// A pack's folder brings a SUPER_RUS.DLL that HD would load.
bool BringsSuperRus(const std::string& folder) {
    if (folder.find(kNoModules) != std::string::npos) return false;
    std::ifstream dll(content::PathFromUtf8(folder) / kSuperRusModule, std::ios::binary);
    char magic[sizeof kExeMagic - 1] = {};
    return dll.read(magic, sizeof magic) && std::memcmp(magic, kExeMagic, sizeof magic) == 0;
}

struct PackContents {
    int files = 0, archives = 0, modules = 0;
};

PackContents Contents(const fs::path& folder) {
    PackContents c;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (it->is_directory(type) || type) continue;
        const std::string name = content::Utf8FromPath(it->path().filename());
        const std::string extension = content::Utf8FromPath(it->path().extension());
        if (name.empty() || name[0] == '.') continue;
        if (StrCmpI(extension.c_str(), ".dll") == 0) ++c.modules;
        else if (res::LodSet::IsPackArchiveName(name)) ++c.archives;
        else ++c.files;
    }
    return c;
}

// "pack_<the name's letters and digits>_<hash>": the same id for a folder at every start, whatever else is there.
std::string PackId(const std::string& name) {
    std::string id = "pack_";
    for (const char c : name.substr(0, kIdNameChars)) {
        const bool upper = c >= 'A' && c <= 'Z';
        const bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        id += upper ? char(c - 'A' + 'a') : plain ? c : '_';
    }
    uint32_t hash = kHashStart;
    for (const char c : name) hash = (hash ^ uint8_t(c)) * kHashPrime;
    char tail[kHashTextSize];
    std::snprintf(tail, sizeof tail, "_%08x", unsigned(hash));
    return id + tail;
}

ModPackage MakePack(const fs::path& folder, const PackContents& c) {
    const std::string name = content::Utf8FromPath(folder.filename());
    ModPackage p;
    p.folder = content::Utf8FromPath(folder);
    std::map<std::string, std::string>&en = p.texts["en"], &ru = p.texts["ru"];
    en["mod.name"] = ru["mod.name"] = name;
    const std::string files = std::to_string(c.files), archives = std::to_string(c.archives), modules = std::to_string(c.modules);
    const bool rus = BringsSuperRus(p.folder);
    en["mod.description"] = "A pack of HD Mod: loose files " + files + ", archives " + archives + "." +
                            (rus         ? " Its program module (the places of the Russian pictures and texts) is part of the game."
                             : c.modules ? " Its program modules (" + modules + ") are not loaded: only its files are used."
                                         : "");
    ru["mod.description"] = "Пак HD Mod: отдельных файлов " + files + ", архивов " + archives + "." +
                            (rus         ? " Его программный модуль (места русских картинок и надписей) уже встроен в игру."
                             : c.modules ? " Его программные модули (" + modules + ") не загружаются: берутся только файлы."
                                         : "");
    en["switch.label"] = "Pack on";
    ru["switch.label"] = "Пак включён";
    en["switch.hint"] = "The pack's files are used instead of the game's. Works while HD Mod is switched on";
    ru["switch.hint"] = "Файлы пака берутся вместо файлов игры. Работает, пока включён HD Mod";
    en["switch.off"] = "The pack is off: none of its files is used. Switch it on above.\n\n" + en["mod.description"];
    ru["switch.off"] = "Пак выключен: его файлы не используются. Включите его выше.\n\n" + ru["mod.description"];
    en["switch.waitsOn"] = "The pack is switched on and is used after a restart, while HD Mod is switched on.";
    ru["switch.waitsOn"] = "Пак включён и подействует после перезапуска, если включён HD Mod.";
    en["option.order.label"] = "Place in the order";
    ru["option.order.label"] = "Место в очереди";
    en["option.order.hint"] = "Packs are read from the smallest number to the largest: when two have the same file, the "
                              "larger number's is used. Equal numbers go by name. After a restart.";
    ru["option.order.hint"] = "Паки читаются от меньшего числа к большему: если файл есть в двух, берётся тот, где "
                              "число больше. Равные числа идут по имени. После перезапуска.";

    json::Value m = json::Value::MakeObject(0);
    m.Add("schema", json::Value::MakeInt(kManifestSchema, 0));
    m.Add("id", Str(PackId(name)));
    m.Add("version", Str("1.0.0"));
    m.Add("defaultLanguage", Str("en"));
    json::Value order = json::Value::MakeObject(0);
    order.Add("key", Str(kHdPackOrderKey));
    order.Add("type", Str("int"));
    order.Add("scope", Str("system"));
    order.Add("apply", Str("restart"));
    order.Add("min", json::Value::MakeInt(kHdPackFirst, 0));
    order.Add("max", json::Value::MakeInt(kHdPackLast, 0));
    order.Add("default", json::Value::MakeInt(kHdPackPlace, 0));
    json::Value options = json::Value::MakeArray(0);
    options.Push(std::move(order));
    json::Value settings = json::Value::MakeObject(0);
    settings.Add("version", json::Value::MakeInt(1, 0));
    settings.Add("options", std::move(options));
    json::Value layout = json::Value::MakeArray(0);
    layout.Push(Str(kHdPackOrderKey));
    settings.Add("layout", std::move(layout));
    ValidateManifest(m, &settings, "settings", p.texts, {}, p.decl, p.diagnostics);
    p.broken = p.ErrorCount() > 0;
    p.decl.defaultEnabled = false;
    p.decl.needsRestart = true;
    p.decl.hdPack = true;
    return p;
}

}  // namespace

std::vector<ModPackage> HdPackPackages(const std::string& packsFolder) {
    std::vector<fs::path> folders;
    std::error_code ec;
    for (fs::directory_iterator it(content::PathFromUtf8(packsFolder), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (it->is_directory(type)) folders.push_back(it->path());
    }
    std::sort(folders.begin(), folders.end());
    std::vector<ModPackage> out;
    for (const fs::path& folder : folders) {
        const std::string name = content::Utf8FromPath(folder.filename());
        if (std::any_of(std::begin(kSkippedPrefixes), std::end(kSkippedPrefixes),
                        [&](const char* prefix) { return BeginsWithI(name, prefix); }))
            continue;
        std::error_code dll;
        if (fs::exists(folder / kSodSpModule, dll)) continue;
        const PackContents c = Contents(folder);
        if (c.files + c.archives == 0) continue;
        out.push_back(MakePack(folder, c));
    }
    return out;
}

std::vector<std::string> ActiveHdPacks(const ModStore& store) {
    const int hd = store.Find(kHdGroupId);
    if (hd < 0 || !store.Active(hd)) return {};
    std::vector<std::tuple<int, std::string>> packs;
    for (int m = 0; m < store.Count(); ++m) {
        const ModPackage& p = store.Mod(m).pkg;
        const int order = p.decl.IndexOf(kHdPackOrderKey);
        if (p.decl.hdPack && !p.broken && store.Active(m) && order >= 0)
            packs.emplace_back(store.Value(m, order).i, p.folder);
    }
    std::sort(packs.begin(), packs.end());
    std::vector<std::string> out;
    for (const auto& [place, folder] : packs) out.push_back(folder);
    return out;
}

HdPackUse UseHdPacks(const std::vector<std::string>& activePacks) {
    HdPackUse use;
    for (const std::string& folder : activePacks) use.superRus = use.superRus || BringsSuperRus(folder);
    bool loaded = false;  // the module, at this point of the order
    for (const std::string& folder : activePacks) {
        const std::string name = content::Utf8FromPath(content::PathFromUtf8(folder).filename());
        const bool replaced = BeginsWithI(name, kSuperRusReplaces);
        if (!loaded || !replaced) use.files.push_back(folder);
        if (!use.superRus || !replaced) use.archives.push_back(folder);
        loaded = loaded || BringsSuperRus(folder);
    }
    return use;
}

}  // namespace h3::mod
