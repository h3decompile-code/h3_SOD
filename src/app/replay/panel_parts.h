#pragma once
// The inside of the viewer's panel (panel.h), two things of dark glass over the game's picture: the small panel with
// the day, the time and the play at the top left, and the list of what was done with its details at the right, which
// folds. In a battle the time and the list are the battle's own.
#include <array>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/app.h"
#include "app/replay/panel.h"
#include "app/replay/pictures.h"
#include "app/replay/player.h"
#include "h3/content/text.h"

namespace app::replay {

using h3::content::CoreGameText;

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool Has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    int Right() const { return x + w; }
    int Bottom() const { return y + h; }
    int MidX() const { return x + w / 2; }
    int MidY() const { return y + h / 2; }
};

enum class Command {
    kPlay,
    kBack,
    kNext,
    kStart,
    kEnd,
    kRoundBack,
    kRoundNext,
    kSlower,
    kFaster,
    kDays,  // PanelButton::days of them
    kMonth,
    kFoldList,
    kNextComment,
    kNextQuestion,
    kStopHere,
    kLeave,
    kFollow,
    kReveal,
    kToMap,
    kToResults,
    kIntoBattle,
    kComment,
    kPlayOn,
    kSummary,
    kRound,
    kBattle,
    kTurn
};

struct PanelButton {
    Command command;
    Rect at;
    Sign sign = Sign::kPlay;
    std::string text;  // instead of the sign
    std::string tip;
    bool on = true;
    int days = 0;   // kDays: how many; kMonth: of the calendar
    int size = 14;  // the sign's
};

struct Row {
    int entry = -1;
    int from = -1;   // the first of its entries: the walk that led to it, else itself
    int rounds = 1;  // a round's line: of so many quiet ones together
    bool quiet = false;
    bool current = false;
    std::vector<int> more;  // what was done in its town
    bool Has(int entry) const;
    std::vector<int> All() const;  // its entries in their order
};

// A piece of the time's strip: one step of the map, a battle, a round.
struct TimePart {
    int from = 0, to = 0;  // steps
    int entry = -1;
    enum { kPlain, kFight, kTurn, kRound, kQuiet } kind = kPlain;
    double weight = 1;
    int x = 0, w = 0;
};

struct Scroll {
    int top = 0, all = 0, seen = 1;
    Rect bar;
    void Keep();
    Rect Thumb() const;
};

struct Panel::Parts {
    App& app;
    Player& player;
    Pictures pictures;
    h3::res::Font *small = nullptr, *medium = nullptr;
    int grey = 0, blue = 0, green = 0, red = 0;
    void* cursor = nullptr;
    About about;

    // Where everything is, on the board.
    int left = 8, up = 8;
    bool choosing = false;
    bool crowded = false, overOpened = false;  // no room beside an open window; the viewer has unfolded the list over it
    const h3::ui::Window* openedWas = nullptr;
    bool Folded() const { return player.Compact() || crowded; }
    bool Beside() const { return !player.Compact() && app.platform.Shown().w > app.platform.Width(); }  // the list has a column of its own
    Rect Opened(const h3::ui::Window** top) const;
    Rect trial;  // the line under the head: this is no recording now, or why a press does nothing
    uint32_t deafAt = 0;  // when the game was pressed where a pause cannot be played in; 0: not lately
    Rect head, body, list, time, box, losses, edit, date, progress, speed, days, plate, tipAt;
    std::array<std::pair<Rect, std::string>, 3> dateParts;  // the month, the week, the day
    struct DayCell {
        Rect at;
        int day = 0, entry = -1;  // -1: not recorded
        bool fight = false;
    };
    std::vector<DayCell> dayCells;  // the calendar's
    int monthShown = 0;             // from 0
    std::vector<Rect> shown;  // what is the panel's
    std::vector<PanelButton> buttons;
    std::vector<std::pair<Rect, std::string>> tips;
    std::vector<std::pair<Rect, int>> flags;  // of the others' turns in the list, each its own entry
    std::vector<std::pair<Rect, int>> doors;  // of the list's battles
    int pressed = -1;

    int battle = -1;  // the entry of the battle the play stands in
    std::vector<Row> rows;
    std::vector<TimePart> parts;
    Scroll rowsAt, textAt;
    std::string boxText;  // what the box's scroll belongs to
    bool follow = true, summary = false;
    int hoverX = -1, hoverY = -1;
    enum class Held { kNothing, kPanel, kRows, kText, kMap } held = Held::kNothing;
    int heldX = 0, heldY = 0, heldTop = 0;
    bool editing = false;
    int editStep = 0;
    std::string edited;
    bool skipChar = false;                   // the letter of the key that opened the box
    bool dragged = false;                    // the camera, by the map or the radar
    int dragViewX = 0, dragViewY = 0;
    std::string said;  // an answer to the last button, until the next one
    // What holds until the entries or the comments are others: the commented ones, the asking ones; the calendar's month.
    mutable std::vector<int> commented, asking;
    mutable uint32_t countedAt = 0, monthAt = 0;
    int monthOf = -1;
    const std::vector<int>& Marked(bool questions) const;
    int lastStep = -1, lastRow = -1;
    bool lastPlaying = false;

    Parts(App& a, Player& p);
    ~Parts();
    int Nearest(uint32_t rgb) const;
    const Entry& At(int i) const { return player.Entries()[size_t(i)]; }
    bool OnPanel(int x, int y) const;

    // panel_rows.cpp: the places and the contents
    void Arrange();
    void ArrangeHead();
    void ArrangeDate();
    void ArrangeBody();
    void MakeRows();
    void BattleRows(int current, bool whole, std::vector<Row>& rows) const;
    // The current row's number from 1 (0: before the first) among all of the day's or the battle's; `of` is 0 while the list is not told to its end.
    struct RowNumber {
        int row = 0, of = 0;
    };
    const RowNumber& NumberOfRow();
    RowNumber number;
    static constexpr int kNever = -2;  // no place of the list: -1 is one before its first
    std::tuple<uint32_t, int, int, int> numberOf{0, kNever, kNever, kNever};  // what it was counted for
    void MakeDayTime();
    void MakeBattleTime();
    void PlaceTime();
    void ArrangeDays();
    void ArrangePlate();
    void ArrangeQuestion();
    bool InCombat() const;
    // The question whether to close: its place, "yes" and "no", which of them is held down, the answer.
    std::string question;
    Rect ask, answers[2];
    int answerDown = -1, answered = -1;
    int CommentAfter(bool question) const;  // the next entry with one; round again from the first
    int Comments(bool questions) const;
    bool Question(int entry) const;
    bool Quiet(int round) const;  // nobody does anything in it
    int CurrentRow() const;       // the entry
    bool HasComment(int entry) const;
    int DayShown() const;
    int DayFrom() const;       // its first step
    int CurrentRound() const;  // of the battle, -1: none has begun
    int LastDay() const;
    int DaysTo(int by) const;  // the day so many days from here, or the nearest that way; -1: none
    int DayFirst(int day) const;  // the first row of its list; -1: none known
    int StepOfTime(int x) const;
    int XOfStep(int step) const;
    int Listed(int way) const;
    int OfDayBeside(int way) const;  // the first row of the next day, the last one of the day before; -1: none known
    int BattleIn(const Row& row) const;  // the battle of a row's things; -1: none
    int Here() const;
    bool CanRun(Command c) const;

    // panel_draw.cpp
    void DrawAll(h3::ui::Bitmap16& to);
    void Text(h3::ui::Bitmap16& to, const h3::res::Font* font, const std::string& s, const Rect& r, int color,
              uint32_t align) const;
    std::string Cut(const h3::res::Font* font, std::string s, int w) const;
    void DrawButton(h3::ui::Bitmap16& to, const PanelButton& b, bool down);
    void DrawTime(h3::ui::Bitmap16& to);
    void DrawList(h3::ui::Bitmap16& to);
    void DrawRow(h3::ui::Bitmap16& to, const Row& row, const Rect& at);
    void DrawAction(h3::ui::Bitmap16& to, const Entry& e, int times, const Rect& at, bool comment);
    void DrawThing(h3::ui::Bitmap16& to, const Row& row, const Rect& at, bool comment);
    const Picture& TownPicture(int town, int w, int h);
    const Picture& ObjectOf(const Entry& e, int w, int h);
    void Frame(h3::ui::Bitmap16& to, const Rect& r) const;
    const Picture& Icon(const Entry& e, int size);
    void DrawBox(h3::ui::Bitmap16& to);
    void DrawLosses(h3::ui::Bitmap16& to);
    void DrawEdit(h3::ui::Bitmap16& to) const;
    void DrawBar(h3::ui::Bitmap16& to, const Scroll& s) const;
    void DrawMark(h3::ui::Bitmap16& to, const Entry& e, const Rect& at, int& right, bool comment);
    void DrawTip(h3::ui::Bitmap16& to);
    void DrawDays(h3::ui::Bitmap16& to);
    void DrawPlate(h3::ui::Bitmap16& to);
    void DrawQuestion(h3::ui::Bitmap16& to);
    bool AtQuestion(unsigned msg, uintptr_t wp, int x, int y);
    void Glass(h3::ui::Bitmap16& to, const Rect& r) const;
    const Picture& Gain(const Entry::Got& g, int size);
    // A piece of a row or of the details: a picture and the number or the words after it.
    struct Piece {
        const Picture* picture = nullptr;
        std::string text;
        int color = 1;
        int room = 0;  // the picture's; 0: its own
        std::string tip;  // what the picture is
        const Picture* mark = nullptr;  // a small sign at the picture's right
    };
    int WidthOf(const Piece& p) const;
    int DrawPiece(h3::ui::Bitmap16& to, const Piece& p, int x, int y, int h) const;  // where it ends
    std::vector<Piece> GotPieces(const Entry& e, bool all);
    std::vector<Piece> Pieces(const Entry& e, bool named);  // `named`: a town with its name
    std::string TownName(const Entry& e) const;              // where it was; "": in no town
    std::string TextOf(const Entry& e) const;
    std::string RowWords(const Entry& e, bool named) const;
    Piece HeroPiece(int hero);
    Piece FoePiece(const Entry& battle);  // the other side of it
    std::string GainName(const Entry::Got& g) const;
    std::vector<Piece> PreparedPieces(const Entry& e, int room);  // a hero put in order: what was touched, in signs with numbers when it is much
    Piece OtherOf(const Entry& e);
    std::vector<Piece> ExchangePieces(const Entry& e, bool first);  // who, and what they got from the other
    std::vector<Piece> LinePieces(const std::string& line);  // "what: thing 4 + 1, thing": its things as pictures; {}: it has none
    std::vector<Piece> BoxPieces(const Entry& e, const Entry* before = nullptr);  // `before`: told above it, its hero and town need no second picture
    static bool IsPlace(const Entry& e);  // a town and what was done in it

    // panel.cpp: what the viewer does
    void Run(const PanelButton& b);
    void Go(int entry, bool goOn = false) {
        headed = At(entry).kind == Entry::kRound ? entry : -1;
        // The row it stands at: nothing is to be done.
        if (const EntryPlace at = PlaceOf(player.Entries(), entry); player.Playing() || !player.StandsAt(at)) player.JumpTo(at, goOn || player.GoesOn(), At(entry).kind != Entry::kBattle);
    }
    bool BattleTold() const;
    bool ResultsOpen(bool onTop = true) const;  // a battle's; or with a window of what was won over them
    int ComingBattle() const;  // the marked row's; -1: none
    void GoDay(int day, bool goOn = false);  // to the first row of its list, wherever that day is chosen
    void GoInto(int entry);  // a battle's first round
    void AskToPlayOn();
    void BeginComment();
    void KeepComment();
    bool Key(int key);
    bool Allowed(Command c) const;
    void Char(int c);
    void Press(int x, int y);
    int pressedRow = -1;  // the entry of the row pressed last (the list may have moved under the second click)
    int enter = -1;  // clicked twice: entered as soon as the jump of the first click is over
    int stoppedAt = -1;  // the results' step where "To the end of the battle" stopped the play: it goes on from the map after them
    int headed = -1;  // the head of a round that was gone to: its place is that of the first thing done in the round
    std::vector<PanelButton> later;  // pressed while the play was still on its way: each once it has come
    void Drag(int x, int y);
    void DragMap(int x, int y);
    void Release(int x, int y);
    void Wheel(int x, int y, int rows);
};

constexpr int kUnderHead = 2;  // between the heading's line and the first row
constexpr int kRowHeight = 24, kScrollWidth = 14;
constexpr uint32_t kOnRgb = 0x60D040, kOffRgb = 0xF05038;  // put on, taken off
constexpr uint32_t kGoldRgb = 0xF0D070, kGlass = 0x201810;  // the glass: the pixels the game's picture shines through
constexpr uint32_t kMiddle = 5, kLeft = 4, kRight = 6;  // DrawBoundedString: centred by the height

}  // namespace app::replay
