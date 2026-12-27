// The entries of the Mods window for HD's pack folders (h3/mod/hd_packs.h): which folders are listed, off until switched
// on, the order by the player's number, governed by the HD group's and the window's switches, kept in h3_mod.ini.
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/hd_packs.h"
#include "h3/mod/mod_store.h"
#include "test.h"

using namespace h3::mod;
namespace fs = std::filesystem;

namespace {

struct Packs {
    fs::path path = fs::temp_directory_path() / test::TempName("h3_hd_pack_list");
    ~Packs() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    void Add(const std::string& folder, const std::string& file) const {
        const fs::path f = path / h3::content::PathFromUtf8(folder);
        fs::create_directories(f);
        if (!file.empty()) std::ofstream(f / file) << "x";
    }
    std::string Folder() const { return h3::content::Utf8FromPath(path); }
    std::vector<ModPackage> Entries() const { return HdPackPackages(Folder()); }
};

void Fill(ModStore& store, const Packs& packs) {
    std::vector<ModPackage> all = BuiltinPackages();
    for (ModPackage& p : packs.Entries()) all.push_back(std::move(p));
    store.SetPackages(std::move(all), nullptr);
}

std::vector<std::string> Names(const std::vector<std::string>& folders) {
    std::vector<std::string> out;
    for (const std::string& f : folders) out.push_back(h3::content::Utf8FromPath(h3::content::PathFromUtf8(f).filename()));
    return out;
}

int PackNamed(const ModStore& store, const std::string& name) {
    for (int m = 0; m < store.Count(); ++m)
        if (store.Mod(m).pkg.decl.hdPack && store.Mod(m).pkg.texts.at("en").at("mod.name") == name) return m;
    return -1;
}

}  // namespace

TEST(HdPacks_List) {
    CHECK(HdPackPackages("no such folder").empty());
    Packs packs;
    packs.Add("B pack", "a.lod");
    packs.Add("A pack 1.2", "texts.txt");
    packs.Add("Only code", "plugin.dll");
    packs.Add("SoD_SP 1.19", "SoD_SP.lod");  // built in: not a second time
    packs.Add("SoD_SP 1.19", "SoD_SP.dll");
    packs.Add("Empty", "");
    packs.Add("SuperFix_Common 3", "a.txt");
    packs.Add("Balance and gameplay 1.3", "CRTRAITS.TXT");  // not wanted in our game
    packs.Add("Пак", "a.pac");
    std::vector<std::string> names;
    std::set<std::string> ids;
    for (const ModPackage& p : packs.Entries()) {
        CHECK(!p.broken);
        for (const Diagnostic& d : p.diagnostics) test::Fail(__FILE__, __LINE__, d.Text());
        CHECK(p.decl.hdPack && !p.decl.builtin && !p.decl.defaultEnabled && p.decl.needsRestart);
        names.push_back(p.texts.at("en").at("mod.name"));
        ids.insert(p.decl.id);
    }
    CHECK(names == (std::vector<std::string>{"A pack 1.2", "B pack", "Пак"}));
    CHECK_EQ(ids.size(), size_t(3));
}

TEST(HdPacks_OrderAndSwitches) {
    Packs packs;
    for (const char* n : {"A", "B", "C"}) packs.Add(n, "a.txt");
    const std::string ini = (packs.path / "h3_mod.ini").string();
    {
        ModStore store;
        Fill(store, packs);
        store.SetEnabled(store.Find(kHdGroupId), true);
        CHECK(ActiveHdPacks(store).empty());  // off until the player switches one on
        for (const char* n : {"A", "B", "C"}) store.SetEnabled(PackNamed(store, n), true);
        const int a = PackNamed(store, "A"), order = store.Mod(a).pkg.decl.IndexOf(kHdPackOrderKey);
        CHECK(order >= 0);
        OptValue place = store.Value(a, order);
        place.i = kHdPackLast;
        CHECK(store.Set(a, order, place, ChangeReason::kUser));
        CHECK(store.SaveIniFile(ini));
    }
    ModStore store;  // the next start
    Fill(store, packs);
    CHECK(store.LoadIniFile(ini));
    CHECK(Names(ActiveHdPacks(store)) == (std::vector<std::string>{"B", "C", "A"}));
    store.SetEnabled(PackNamed(store, "C"), false);
    CHECK(store.SaveIniFile(ini));
    ModStore third;
    Fill(third, packs);
    CHECK(third.LoadIniFile(ini));
    CHECK(Names(ActiveHdPacks(third)) == (std::vector<std::string>{"B", "A"}));
    third.SetEnabled(third.Find(kHdGroupId), false);
    CHECK(third.SaveIniFile(ini));
    ModStore fourth;
    Fill(fourth, packs);
    CHECK(fourth.LoadIniFile(ini));
    CHECK(ActiveHdPacks(fourth).empty());  // the packs are HD Mod's
}

// The Russian MegaPack's module (SUPER_RUS.DLL): in force only with a pack in use that brings a loadable one; the
// "eng+rus fonts" packs it takes out of HD's list.
TEST(HdPacks_SuperRus) {
    Packs packs;
    const auto folder = [&](const char* n) { return h3::content::Utf8FromPath(packs.path / n); };
    const auto module = [&](const char* n, const char* bytes) {
        packs.Add(n, "a.txt");
        std::ofstream(packs.path / n / "super_rus.dll", std::ios::binary) << bytes;
    };
    packs.Add("Plain", "a.txt");
    packs.Add("Eng+Rus Fonts 2", "a.txt");
    packs.Add("eng+rus font", "a.txt");  // shorter than the name the module looks for
    module("Mega", "MZ..");
    module("Alternative", "");
    module("Broken", "xx");
    module("HW_rules Mega", "MZ..");
    fs::create_directories(packs.path / "Deep" / "GRAPHICS");
    std::ofstream(packs.path / "Deep" / "a.txt") << "x";
    std::ofstream(packs.path / "Deep" / "GRAPHICS" / "SUPER_RUS.DLL", std::ios::binary) << "MZ..";
    const std::string plain = folder("Plain"), fonts = folder("Eng+Rus Fonts 2"), font = folder("eng+rus font"), mega = folder("Mega");

    CHECK(!UseHdPacks({}).superRus);
    for (const char* n : {"Plain", "Alternative", "Broken", "HW_rules Mega", "Deep"}) {
        const HdPackUse use = UseHdPacks({folder(n), fonts});
        CHECK(!use.superRus);
        CHECK(use.files == (std::vector<std::string>{folder(n), fonts}) && use.archives == use.files);
    }
    HdPackUse use = UseHdPacks({plain, mega, fonts, font});  // the fonts after the module: not used at all
    CHECK(use.superRus);
    CHECK(use.files == (std::vector<std::string>{plain, mega, font}) && use.archives == use.files);
    use = UseHdPacks({fonts, mega});  // before it: their loose files are in the index, their archives are not opened
    CHECK(use.superRus);
    CHECK(use.files == (std::vector<std::string>{fonts, mega}));
    CHECK(use.archives == (std::vector<std::string>{mega}));
}
