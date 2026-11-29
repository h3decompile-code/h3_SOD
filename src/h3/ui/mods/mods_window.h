#pragma once
// The Mods window (docs/mod-settings.md with the answers of its section 14): a separate window opened from the system
// options window and the main menu, one tab per mod (alphabetical; the tab strip scrolls when the tabs do not fit),
// each tab the mod's generated page: the preset selector, groups, sub-pages with a breadcrumb, the controls of every
// option kind, dependent rows greyed or hidden by their conditions, "Show advanced options", Defaults (the mod's
// selected preset) and Return; the hovered row's hint in the status bar, the full hint on a right click.
//
// Our own window, not a port: it is drawn with the ported window system and the game's own pictures (the dialog
// frame, the system options' check box, the lobby's arrows and text buttons, the scroll bar) and fonts, so it looks
// like the game's. The page is rebuilt from the store after every change (rows appear, disappear and grey out at
// once).
//
// Long labels (answer 31: cut or wrap, to be decided on live examples): LabelFit chooses; kCut ends the label with
// "..." (the full label in the hint), kWrap gives the row as many lines as the label needs.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/mod/mod_store.h"
#include "h3/res/font.h"
#include "h3/ui/mods/mods_popups.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui::mods {

enum class LabelFit { kCut, kWrap };

class ModsWindow : public WindowEx {
public:
    // gameLanguage: the game's fonts' language (texts are converted to its code page).
    ModsWindow(Ui& ui, mod::ModStore& store, LabelFit fit, std::string gameLanguage);
    ~ModsWindow() override;
    void DoModal(bool fadeIn) override;
    int WindowHandler(Message& msg) override;

    // The tab shown (an index into the store's Order()); the control API and the screenshots use it.
    void SelectTab(int tab);
    int TabCount() const { return int(order_.size()); }
    // A sub-page of the current tab by its page id ("" = the main page); false when there is none.
    bool OpenPage(const std::string& pageId);
    bool changed = false;             // a value changed
    std::function<void()> onChanged;  // after every change (the caller saves h3_mod.ini)
    // The shown name of a content domain's value (resources, terrains: the game's texts, in its code page); "" or
    // unset: the value id.
    std::function<std::string(const std::string& domain, const std::string& valueId)> domainName;

    // A slider moved (its row; the new state): the value text follows at once, the value is set after the drag.
    void SliderMoved(int row, int state);
    // Runs a mod's quick panel (docs/mod-settings.md 14.1) over the window.
    void OpenPanel(int mod, int panel);

protected:
    TextWidget* GetRolloverWidget() override { return status_; }

private:
    struct Row {
        enum class Kind { kGroup, kOption, kChecklistItem, kPage, kPreset, kAdvanced, kMessage, kSwitch, kPanel };
        Kind kind = Kind::kMessage;
        int option = -1;
        int item = -1;  // a checklist item's value index
        const mod::LayoutItem* page = nullptr;
        std::string text;  // kGroup / kMessage: the text (UTF-8)
        bool error = false;
        int lines = 1;
        int height = 0;
    };

    // The content (everything but the frame) is rebuilt; these keep the widgets that go with it.
    template <class T>
    T* Add(std::unique_ptr<T> w);
    void ClearContent(bool unlink = true);
    void Rebuild();
    void BuildTabs();
    void BuildRows();
    void BuildRow(const Row& row, int index, int y);
    void BuildOptionControl(const Row& row, int index, int y, int& controlLeft);
    void AddRows(const std::vector<mod::LayoutItem>& items);
    int LabelWidth(int controlLeft) const;
    std::string FitLabel(const std::string& text, int maxWidth, int* lines) const;

    void OnClick(int id);
    void OnRowClick(int row, int part);
    void ChangeOption(int option, const mod::OptValue& v);
    PopupTexts PopupTextsNow() const;
    void Changed();
    void Status(const std::string& utf8);
    std::string G(const std::string& utf8) const;  // UTF-8 to the game's code page
    std::string Core(const char* key) const;
    std::string OptionLabel(int option) const;
    std::string OptionHint(int option) const;
    std::string ValueName(int option, int value) const;
    std::string ValueText(int option) const;
    std::string IntText(int option, int32_t value) const;
    std::string NeedsText(int option) const;
    std::string ConflictText(const std::string& chord, const std::string& owner) const;  // UTF-8
    std::string ConditionText(const mod::Condition& c) const;
    int ChangedInside(const std::vector<mod::LayoutItem>& items) const;
    bool AnyVisibleInside(const std::vector<mod::LayoutItem>& items) const;
    void PageOptions(const std::vector<mod::LayoutItem>& items, std::vector<int>& out) const;
    const std::vector<mod::LayoutItem>& CurrentItems() const;
    std::string ScopeSummary() const;
    std::string Breadcrumb() const;

    mod::ModStore& store_;
    LabelFit fit_;
    std::string gameLanguage_;
    std::vector<int> order_;  // the store's mods in tab order
    int tab_ = 0;
    int tabStart_ = 0;                          // the first visible tab
    int mod_ = -1;                              // the store's index of the shown mod
    std::vector<const mod::LayoutItem*> path_;  // the open sub-pages
    std::vector<Row> rows_;
    int scroll_ = 0;  // the first row shown
    int pendingSliderRow_ = -1, pendingSliderState_ = 0;
    std::vector<std::unique_ptr<Widget>> content_;
    std::vector<TextWidget*> sliderValues_;  // per row (nullptr: none)
    TextWidget* status_ = nullptr;
    res::Font* labelFont_ = nullptr;
    res::Font* smallFont_ = nullptr;
    int grey_ = kColorPrimaryDim;                     // the greyed texts' colour (GreyTextColor)
    const mod::LayoutItem* advancedGroup_ = nullptr;  // the mod's own group of advanced options
};

// Opens the window modally: the store's values change in place; true when anything changed.
bool RunModsWindow(Ui& ui, mod::ModStore& store, LabelFit fit, const std::string& gameLanguage, int tab = 0,
                   const std::string& page = "");

}  // namespace h3::ui::mods
