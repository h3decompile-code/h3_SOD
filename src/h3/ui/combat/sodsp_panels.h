#pragma once
// SoD_SP's two panels beside the battle on a screen of 1076 x 630 or more, single player:
//  - the quick spells to the left (QuickSpellPanel; the logic: sodsp_quick.h);
//  - the order of moves to the right (BattleQueuePanel, BattleQueueText; the logic: sodsp_queue.h).
// SoD_SP.dll 1.19.3, image base 0x10000000: the widgets 0x10009a80 (LoHook 0x471fe8, TCombatWindow's constructor) and
// 0x10016510 (0x462b63, combatManager::open), the drawing 0x10008cf0 and 0x10015cc0 with a cell's picture 0x10016a00,
// the frames 0x1003a470. The panels lie outside the 800x600 field: their widgets draw on the whole surface. What the
// keys and clicks do is CombatManager's (combat_manager.cpp, SodSpMain); the keys work without the panel too.
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/ui/combat/sodsp_queue.h"
#include "h3/ui/combat/sodsp_quick.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

// Which of the panels a battle opens with (the options at its start, the screen's size, the single player game).
struct SodSpPanelSet {
    bool quick = false, queue = false;
    bool cells = false;  // the queue's cells, not only its background (0x10016510 at the battle's opening)
    static SodSpPanelSet Of(const Ui& ui, const combat::Battle& b);
    static constexpr int kMinWidth = 1076, kMinHeight = 630;
};

// A picture of its own drawn on the whole surface (a bitmapBorder16 with a blank Bitmap16).
class PanelPicture : public Border {
public:
    PanelPicture(Ui& ui, int x, int y, int w, int h, int id);
    void Draw() const override;
    std::unique_ptr<Bitmap16> picture;
};
// A line of text drawn on the whole surface.
class PanelText : public TextWidget {
public:
    using TextWidget::TextWidget;
    void Draw() const override;
};

class SodSpPanels {
public:
    enum : int {
        kQuickBackground = 10000, kQueueBackground = 12000,
        kQuickSlot0 = 0x2774,   // ten slots, each picture and its digit with the same id
        kQueueCell0 = 0x2f44,   // twelve cells
    };
    // The look's shadow and HD's side panels give the panels this much room.
    static constexpr int kQuickShadow = 0x3b, kQueueShadow = 0x35;
    static constexpr int kQuickRoom = 0x3a, kQueueRoom = 0x34;

    // Adds the widgets to `window`. archive: SoD_SP.lod's path; without the file the queue has no coloured frames.
    SodSpPanels(Ui& ui, Window& window, SodSpPanelSet set, const std::string& archive);
    ~SodSpPanels();
    SodSpPanels(const SodSpPanels&) = delete;
    SodSpPanels& operator=(const SodSpPanels&) = delete;

    const SodSpPanelSet set;
    // The panel is there and its option is still on: F12 can switch it off in the battle, and SoD_SP's handlers read the
    // option each time. The widgets stay as they were drawn, the order is not taken anew and nothing answers the pointer.
    bool QuickOn() const;
    bool QueueOn() const;
    // The slot or cell under a point of the window; -1: none.
    static int SlotOf(const Widget* w);
    static int CellOf(const Widget* w);
    Widget* At(int mouseX, int mouseY) const { return window_.FindWidgetPtr(mouseX, mouseY); }

    std::vector<Window::Part> Places() const;  // {x, y, width, height} in the window
    void TakeOut();  // of the open window, before they go
    // The order of moves taken anew from the battle and drawn (0x100161a0).
    void RefreshQueue(const combat::Battle& b);
    // The panels drawn again over what a dialog left (0x100168c0).
    void Redraw(const combat::Battle& b);
    void DrawQueue(const combat::Battle& b, bool background);
    void DrawQuick();
    // The cell framed; byField: because the pointer is on its stack in the field (0x10015bc0).
    void FrameCell(int cell, bool byField);
    // The cell of a stack framed (none: no frame; a stack that is not shown: nothing changes) (0x100169c0).
    void FrameStack(combat::StackRef stack);
    void UnframeQueue(const combat::Battle& b);  // 0x10015c50
    // The slot framed, -1: none, and the digits drawn over it. false: nothing was framed before or after.
    bool FrameSlot(int slot);
    void ForgetSlotFrame();  // Alt and a click: the frame goes with its picture

    const QueueCells& Cells() const { return cells_; }
    bool FramedByField() const { return byField_; }

    // What the pointer was on (0x100677a0): the field's shading follows it.
    enum class Hover { kNone, kSlot, kCell };
    Hover lastHover = Hover::kNone;
    int lastIndex = -1;

private:
    struct Cell {
        PanelPicture* picture = nullptr;
        PanelText* round = nullptr;
    };
    struct Slot {
        PanelPicture* picture = nullptr;
        PanelText* digit = nullptr;
    };
    PanelPicture* AddBackground(int x, int y, int w, int h, int id);
    PanelText* AddText(int x, int y, int w, int h, const char* text, int id, uint32_t justify);
    void DrawCell(size_t i, const combat::Battle& b, int round);
    void DrawSlot(size_t i);
    void Show(const Widget& w) const;    // drawn and brought to the screen
    void Update(const Widget& w) const;  // brought to the screen
    void Frame(const Widget& w, int32_t rgb) const;  // 0xRRGGBB

    Ui& ui_;
    Window& window_;
    PanelPicture* quickBackground_ = nullptr;
    PanelPicture* queueBackground_ = nullptr;
    std::array<Slot, size_t(kQuickSlots)> slots_{};
    std::array<Cell, size_t(kQueueCells)> cellWidgets_{};
    QueueCells cells_{};
    int framedSlot_ = -1, framedCell_ = -1;
    bool byField_ = false;
    res::Def* portraits_ = nullptr;  // cprsmall.def
    res::Def* spells_ = nullptr;     // spellint.def
    res::Font* tiny_ = nullptr;
    std::unique_ptr<res::Def> frames_, tower_;  // SoD_SP.lod's BQframes.def, BQturret.def
};

// The window a click on a slot opens: the hero's combat spells, one to take (SoD_SP 0x100081d0, 0x10008510).
class QuickSpellPicker : public Window {
public:
    // Placed at the mouse. spells: the hero's, in their numbers' order.
    QuickSpellPicker(Ui& ui, const std::vector<int32_t>& spells, const std::vector<game::SpellInfo>& traits,
                     int localPlayer);
    int HandleMessage(Message& msg) override;
    void HandleWidgetHover(Widget* w) override;
    // The arrow while it is open, then the pointer that was there (0x100081d0 around its doModal).
    void Run(const std::function<void(int frame, int set)>& setPointer, int frame, int set) {
        setPointer(0, 0);
        DoModal(false);
        setPointer(frame, set);
    }
    int32_t chosen = -1;
    // The spell's box while the right button is held: its picture and its description without the school's skill.
    std::function<void(int32_t spell, const std::string& text)> quickInfo;

    static constexpr int kIcon0 = 200;
    // What the hero can put into a slot: with a spell book, the combat spells learned or lent by artifacts.
    static std::vector<int32_t> SpellsOf(const game::HeroState* hero, const std::vector<game::SpellInfo>& traits);

private:
    std::vector<int32_t> spells_;
    const std::vector<game::SpellInfo>& traits_;
    Widget* framed_ = nullptr;
    TextWidget* status_ = nullptr;
};

// The window of a stack's spells (0x10003360: Alt and the right button on a stack; shown while the button is held):
// every spell on it with the rounds left, the shortest first, empty places up to the end of the row, and a line with
// the stack's state, its retaliations and its spell charges.
struct SodSpEffectTexts {
    std::string active = "Active", waiting = "Waiting", moved = "Already Moved", defending = "Defending",
                status = "Status", retaliations = "Retaliations", charges = "Casts Left";
};
SodSpEffectTexts& SodSpEffectText();

class StackEffectsWindow : public Window {
public:
    struct Effect {
        int32_t spell, rounds;
        bool operator==(const Effect&) const = default;
    };
    StackEffectsWindow(Ui& ui, const combat::BattleStack& stack, int localPlayer);
    static std::vector<Effect> EffectsOf(const combat::BattleStack& stack);
    static std::string StatusOf(const combat::BattleStack& stack);
};

}  // namespace h3::ui
