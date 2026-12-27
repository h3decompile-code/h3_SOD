#pragma once
// The Mods window (docs/mod-settings.md with the answers of its section 14, docs/settings-ui.md): a separate window
// opened from the system options window and the main menu. At the left, in a frame of its own, the switch of all mods
// and the list of the mods. At the right the chosen one: its header (name, on / off, version, set of settings and the
// reset), then its generated page: groups, sub-pages with their path in the header, the controls of every option kind
// (check boxes first, two in a line), dependent rows greyed or hidden by their conditions, "Show advanced options"; the
// hovered row's hint in the box below, the full hint on a right click.
//
// Our own window, not a port: it is drawn with the ported window system and the game's own pictures (the dialog
// frame, the system options' check box, the lobby's arrows and text buttons, the scroll bar) and fonts, so it looks
// like the game's. The page is rebuilt from the store after every change (rows appear, disappear and grey out at
// once). No text is cut: a long label takes as many lines as it needs.
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "h3/mod/mod_store.h"
#include "h3/res/font.h"
#include "h3/ui/mods/mods_popups.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/mods/own_check.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui::mods {

class ModsWindow : public WindowEx {
public:
    // gameLanguage: the game's fonts' language (texts are converted to its code page).
    ModsWindow(Ui& ui, mod::ModStore& store, std::string gameLanguage);
    ~ModsWindow() override;
    void DoModal(bool fadeIn) override;
    int WindowHandler(Message& msg) override;

    // The mod shown (an index into the store's Order()); the control API and the screenshots use it.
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
    // The options from line `first` (clamped to the lines there are); the scroll bar, the wheel and the keys use it.
    void ScrollTo(int first);
    int Scroll() const { return scroll_; }
    // The list of the mods from the entry `first`.
    void ScrollPanelTo(int first);
    // The wheel notches turned since the last call (positive: away from the player, the list goes up); unset: no wheel.
    // The caller's platform keeps them (the original reads no wheel; HD Mod scrolls its lists with it).
    std::function<int()> takeWheel;
    bool OwnWheel() const override { return true; }
    // The game's question with Yes and No (a text in the game's code page), asked before a change replaces the player's own
    // set of settings (ModStore::ReplacesOwn). Unset: not asked.
    std::function<bool(const std::string& question)> ask;
    // A switch that is no option, at the end of the page of the mod with this id, whether the mod is on or not.
    void ShowOwnCheck(const std::string& modId, OwnCheck check);
    // Runs a mod's quick panel (docs/mod-settings.md 14.1) over the window.
    void OpenPanel(int mod, int panel);

protected:
    TextWidget* GetRolloverWidget() override { return status_; }
    bool ProcessHover(int mouseX, int mouseY) override;

private:
    struct Row {
        enum class Kind { kGroup, kOption, kChecklistItem, kPage, kAdvanced, kMessage, kPanel, kOwn };
        Kind kind = Kind::kMessage;
        int option = -1;
        int item = -1;  // a checklist item's value index
        const mod::LayoutItem* page = nullptr;  // kPage; kGroup: the group, when it folds
        std::string text;  // kGroup / kMessage: the text (UTF-8)
        bool error = false;
        int x = 0, w = 0, height = 0;  // PlaceRows
    };
    struct Line {  // of the list: one row, or two check boxes
        int first = 0, count = 1, height = 0;
    };

    // The content (everything but the frame) is rebuilt; these keep the widgets that go with it.
    template <class T>
    T* Add(std::unique_ptr<T> w);
    void AddHintOver(const Widget& dimmed);
    void ClearContent(bool unlink = true);
    void Rebuild();
    void HintUnderPointer();
    void ShowStatus(const std::string& text);  // in the game's code page
    void BuildPanel();
    void BuildHeader();
    void BuildRows();
    void PlaceRows();
    void BuildRow(const Row& row, int index, int y);
    void BuildCheck(const Row& row, int index, int y, bool on, const std::string& label, bool enabled);
    void BuildOptionControl(const Row& row, int index, int y, int& controlLeft);
    void AddRows(const std::vector<mod::LayoutItem>& items);
    int CheckTextWidth(const Row& row, int w) const;
    int LabelWidth(int index);
    int LastFirstLine() const;
    int LineOf(Row::Kind kind) const;  // the first one of the kind, -1: none
    void EnterPage(const mod::LayoutItem* page);
    void LeavePage();
    res::Font* FontFor(const std::string& text, int width) const;
    void PlaceBar(std::unique_ptr<ReportingSlider>& bar, int id, int left, int top, int height, int last, int now, int page,
                  std::function<void(int)> moved);
    void NextSet(int step);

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
    std::string ValueText(int option, const mod::OptValue& v) const;
    std::string OriginText(int option) const;  // the value in the original game and in the preset, for a right click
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
    std::string gameLanguage_;
    std::vector<int> order_;  // the store's mods in the list's order
    int contentX_ = 0;                          // where the frame begins that Add fills: its places count from there
    int tab_ = 0;                               // the shown one's place in it
    int tabStart_ = 0, maxTabStart_ = 0;        // the list's first entry shown and the last one it scrolls to
    bool showChosen_ = true;                    // a mod was chosen: the list goes where it is seen
    int mod_ = -1;                              // the store's index of the shown mod
    std::vector<const mod::LayoutItem*> path_;  // the open sub-pages
    std::set<const mod::LayoutItem*> folded_;   // the groups shown as their headings only, while the window is open
    std::vector<int> pageScroll_;               // the scroll positions of the pages above them
    std::vector<Row> rows_;
    std::string ownMod_;
    OwnCheck own_;
    std::vector<Line> lines_;
    int scroll_ = 0;      // the first line shown
    int maxScroll_ = 0;   // the last first line the list scrolls to
    int pageLines_ = 1;   // the lines shown (PgUp / PgDn)
    int rowsBottom_ = 0;  // where the list ends: higher while the values break a constraint
    // The lists' scroll bars: kept over the rebuilds, so a drag of its knob scrolls the list as it goes (the game's
    // lists follow the knob too) without the slider being destroyed under its own drag loop.
    std::unique_ptr<ReportingSlider> scrollBar_, panelBar_;
    int pendingSliderRow_ = -1, pendingSliderState_ = 0;
    std::vector<std::unique_ptr<Widget>> content_;
    std::vector<TextWidget*> sliderValues_;  // per row (nullptr: none)
    TextWidget* status_ = nullptr;
    res::Font* labelFont_ = nullptr;
    res::Font* smallFont_ = nullptr;
    const mod::LayoutItem* advancedGroup_ = nullptr;  // the mod's own group of advanced options
};

// Opens the window modally: the store's values change in place; true when anything changed.
bool RunModsWindow(Ui& ui, mod::ModStore& store, const std::string& gameLanguage, int tab = 0,
                   const std::string& page = "");

}  // namespace h3::ui::mods
