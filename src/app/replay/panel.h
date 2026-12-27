#pragma once
// The viewer's panel: beside the game's picture and under it, never over it. It draws into the platform's board and
// takes every message of the window while a recording is watched.
#include <cstdint>
#include <memory>
#include <string>

#include "app/gpu_layout.h"

namespace app {
class App;
}

namespace h3::ui {
class Bitmap16;
}

namespace app::replay {

class Player;

class Panel {
public:
    Panel(App& app, Player& player);
    ~Panel();
    static int ColumnOf(Size whole);  // the list's place beside the game's picture; 0: too narrow for it, the list lies over it
    void Fit();  // the board made: the game's picture, the panel lies over it
    void Touch() { dirty_ = true; }
    int DrawnIn() const { return drawnIn_; }  // the last time, in microseconds
    void DrawPlateNow();
    // Whether to close: over all else, which nothing reaches meanwhile. Answered: 1 yes, 0 no, -1 not yet.
    void BeginQuestion(const std::string& text);
    int Answered() const;
    void DrawQuestionNow();  // as DrawPlateNow
    void PressAnswer(bool yes);
    void EndQuestion();
    void ObjectSheet(int height);  // for a look at them (the command "objects")  // while nothing of the game is shown: over the picture that stands
    void Draw();  // when something changed; the board only, the platform shows it
    bool Message(unsigned msg, uintptr_t wp, intptr_t lp);  // true: taken
    void ClickAt(int x, int y, bool twice = false);                             // a press and its release on the board's pixel
    void MoveTo(int x, int y);
    void RightAt(int x, int y);                             // the right button goes down there
    void ReleaseRight();
    void OwnPointer();  // the window's own again after a look, not only when the mouse moves
    void Hover(int x, int y);  // the mouse is there
    bool OwnsPoint(int x, int y) const;
    // For the checks (walker.cpp).
    struct Place {
        int row = -1, next = -1, battle = -1;  // entries
        bool inBattle = false;
        int day = 0, number = 0, of = 0, top = 0;  // the counter, the first row that is seen
        int x = 0, y = 0, w = 0, h = 0;                // the list's place on the screen
    };
    Place Standing(int way);
    void Step(int way);
    void StepDay(int days);
    void ToDay(const std::string& how);  // "date N": in the calendar; "bar": at the bar's beginning; "start": its button; "key": the day's
    void Choose(int row);
    void StepRound(int way);
    void PressPart(int entry);  // the beginning of a round on the bar
    std::string PressQuick(const std::string& spot, bool again);  // one press of the command "quick"; what it was
    bool Awaits() const;  // what was pressed and is still to be done
    std::string Boxes();  // what the box under the list has for each thing: its number, what it is, how many pictures, the pieces' words
    std::string ToResults();  // the button "to the end of the battle"; the battle's words
    void EnterBattle(int how);  // the wide button, the row's own, two clicks

private:
    struct Parts;
    App& app_;
    Player& player_;
    std::unique_ptr<Parts> parts_;
    std::unique_ptr<h3::ui::Bitmap16> picture_;  // the panel drawn, at its places on the board
    int drawnIn_ = 0;
    bool over_ = false;  // the pointer was over it
    bool besides_ = false;    // or over the column
    bool gameHolds_ = false;  // the left button went down over the game
    bool hoverDirty_ = false;  // something else is under the pointer: a mouse says so more often than the display shows a picture
    uint32_t drawnAt_ = 0;
    bool dirty_ = true, refit_ = false;  // the window has another shape
};

}  // namespace app::replay
