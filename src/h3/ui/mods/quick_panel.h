#pragma once
// Quick settings panels (docs/mod-settings.md 14.1): the compact window SoD_SP players know from its options window on
// F12 - a two-column grid of square check buttons with their labels, a scroll bar when the items do not fit, the
// hovered item's hint in the hint bar, a right click for the whole hint, OK (close) and SAVE (write the settings).
//
// The window draws whatever a PanelSource lists, so one window serves a mod's declared panel (ModPanelSource, over the
// mods' options store: the same values as the mod's tab in the Mods window) and later the built-in option groups
// (the SoD_SP group on F12, HD Mod's quick panels) with a source over their registry rows.
#include <functional>
#include <string>
#include <vector>

#include "h3/mod/mod_store.h"
#include "h3/ui/window.h"

namespace h3::ui::mods {

// Texts are in the game's code page.
struct PanelItem {
    enum class Kind { kToggle, kChoice, kValue };  // a check button; a value that a click steps; a value shown only
    Kind kind = Kind::kToggle;
    std::string label;
    std::string hint;   // the status bar shows its first sentence; a right click all of it
    std::string value;  // kChoice / kValue
    bool on = false;    // kToggle
    bool enabled = true;
    std::string reason;  // why it is dimmed (locked by the map, fixed during the game, needs another option)
};

class PanelSource {
public:
    virtual ~PanelSource() = default;
    virtual std::string Title() const = 0;
    virtual std::vector<PanelItem> Items() const = 0;  // asked again after every change
    // A click on an enabled item: toggle it or step its value. false with *why (shown in the hint bar).
    virtual bool Activate(int item, std::string* why) = 0;
    // SAVE: write the settings file. false with *why.
    virtual bool Save(std::string* why) = 0;
};

struct PanelTexts {
    std::string save, saved;
};

// Runs the panel modally over the current screen.
void RunQuickPanel(Ui& ui, PanelSource& source, const PanelTexts& texts);

// A mod's declared panel over the options store. gameLanguage: the fonts' language (texts are converted to its code
// page); save: writes h3_mod.ini.
class ModPanelSource : public PanelSource {
public:
    ModPanelSource(mod::ModStore& store, int mod, int panel, std::string gameLanguage, std::function<bool()> save)
        : store_(store), mod_(mod), panel_(panel), gameLanguage_(std::move(gameLanguage)), save_(std::move(save)) {}
    std::string Title() const override;
    std::vector<PanelItem> Items() const override;
    bool Activate(int item, std::string* why) override;
    bool Save(std::string* why) override;
    bool changed = false;
    std::function<bool(const std::string& question)> ask;  // ModsWindow::ask

private:
    std::string G(const std::string& utf8) const;
    std::string ValueName(int option) const;
    mod::ModStore& store_;
    int mod_, panel_;
    std::string gameLanguage_;
    std::function<bool()> save_;
};

}  // namespace h3::ui::mods
