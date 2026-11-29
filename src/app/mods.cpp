// h3_game's side of third-party mods (docs/mod-settings.md): the mods folder loaded at start, h3_mod.ini, the Mods
// window opened from the main menu and the system options window.
#include <algorithm>
#include <cstdlib>
#include <string>

#include "app/app.h"
#include "h3/content/text.h"
#include "h3/mod/mod_capi.h"
#include "h3/mod/mod_keys.h"
#include "h3/mod/mod_store.h"
#include "h3/ui/mods/mods_window.h"
#include "h3/ui/mods/quick_panel.h"

namespace app {

namespace {

h3::ui::mods::LabelFit LabelFitFrom(const std::string& option) {
    std::string mode = option;
    if (mode.empty())
        if (const char* e = std::getenv("H3_MODS_LABELS")) mode = e;
    return mode == "wrap" ? h3::ui::mods::LabelFit::kWrap : h3::ui::mods::LabelFit::kCut;
}

}  // namespace

void App::LoadMods() {
    using namespace h3::mod;
    const std::string folder = opt.modsDir.empty() ? opt.gameDir + "\\Mods" : opt.modsDir;
    modIniPath = opt.userDir + "/h3_mod.ini";
    std::vector<ModPackage> packages = LoadModsFolder(folder);
    for (const ModPackage& p : packages) {
        const std::string name = p.decl.id.empty() ? p.folder : p.decl.id + " " + p.decl.version;
        Log("mods: " + name + (p.broken ? " - disabled, the manifest has errors:" : " loaded"));
        for (const Diagnostic& d : p.diagnostics) Log("mods:   " + d.Text());
    }
    ModStore& store = Mods();
    store.SetPackages(std::move(packages), &h3::content::Texts());
    store.LoadIniFile(modIniPath, [this](const std::string& line) { Log(line); });
    // the runtime loads the active mods and follows the switches (no DLL loader yet: options only)
    modRuntime = std::make_unique<ModRuntime>(store, nullptr);
    modRuntime->Start();
    FlushModLog();
    Log("mods: " + std::to_string(store.Count()) + " in " + folder + (store.ModsOn() ? "" : " (all off)"));
}

void App::FlushModLog() {
    if (!modRuntime) return;
    for (const std::string& line : modRuntime->log) Log("mods: " + line);
    modRuntime->log.clear();
}

void App::SyncModContext() {
    // The rules of a running game are the game's copy (taken at the first look: saves do not carry mods' rules yet).
    h3::mod::ModStore& store = h3::mod::Mods();
    if (gameReady && !store.Context().inGame) store.StartGame();
    if (!gameReady && store.Context().inGame) store.EndGame();
}

void App::OpenModPanel(int mod, int panel) {
    h3::mod::ModStore& store = h3::mod::Mods();
    SyncModContext();
    h3::ui::mods::ModPanelSource source(store, mod, panel, h3::content::Texts().GameLanguage(),
                                        [this, &store] { return store.SaveIniFile(modIniPath); });
    const h3::ui::mods::PanelTexts texts{h3::content::CoreGameText("mods.panel.save"),
                                         h3::content::CoreGameText("mods.panel.saved")};
    h3::ui::mods::RunQuickPanel(ui, source, texts);
}

bool App::OpenModPanelForKey(int scanCode) {
    h3::mod::KeyChord k;
    if (!h3::mod::ChordFromKey(scanCode, CurrentQualifiers(), k)) return false;
    // the game's own keys come first (answer 16): a chord the adventure screen uses opens no panel
    for (const h3::mod::GameHotKey& g : h3::mod::GameHotKeys())
        if (g.chord == k) return false;
    const auto panels = h3::mod::Mods().PanelsForKey(h3::mod::ChordText(k));
    if (panels.empty()) return false;
    OpenModPanel(panels.front().first, panels.front().second);  // load order: the first mod's panel
    return true;
}

void App::OpenModsWindow() {
    using namespace h3::mod;
    ModStore& store = Mods();
    SyncModContext();
    h3::ui::mods::ModsWindow w(ui, store, LabelFitFrom(opt.modLabels), h3::content::Texts().GameLanguage());
    w.domainName = [this](const std::string& domain, const std::string& valueId) -> std::string {
        const std::vector<std::string>* values = DomainValues(domain);
        if (!values || !world.db) return "";
        const auto it = std::find(values->begin(), values->end(), valueId);
        if (it == values->end()) return "";
        const int line = int(it - values->begin());
        if (domain == "resource")
            return h3::ui::screens::TextLine(world.db->texts, h3::game::TextFileId::ResourceNames, line);
        if (domain == "terrain")
            return h3::ui::screens::TextLine(world.db->texts, h3::game::TextFileId::TerrainNames, line);
        return "";
    };
    // h3_mod.ini is written after every change (a quit with the window open keeps them)
    w.onChanged = [this, &store] {
        if (!store.SaveIniFile(modIniPath)) Log("mods: cannot write " + modIniPath);
    };
    w.DoModal(false);
    FlushModLog();
}

}  // namespace app
