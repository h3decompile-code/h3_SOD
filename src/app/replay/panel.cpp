// The viewer's panel: what the viewer does with it, and its place over the game's picture.
#include "app/replay/panel.h"

// clang-format off
#include "app/win.h"
#include <windowsx.h>
// clang-format on

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "app/replay/panel_parts.h"
#include "app/system_cursor.h"
#include "app/replay/text_code.h"
#include "h3/combat/battle.h"
#include "h3/ui/layout.h"
#include "h3/ui/mods/mods_widgets.h"

namespace app::replay {

using h3::ui::Bitmap16;

namespace {
constexpr int kWheelRows = 3;
constexpr size_t kLongestComment = 600;
// What a pixel of 16 bits becomes, once for every value: this is done for every
// picture the game shows.
struct GlassTables {
    static constexpr int kValues = 0x10000;
    std::vector<uint32_t> wide = std::vector<uint32_t>(kValues);  // as 0xRRGGBB
    std::vector<uint16_t> dark = std::vector<uint16_t>(kValues);  // seen through the glass
    std::vector<uint16_t> narrow = std::vector<uint16_t>(kValues);  // the panel's pixel as it is laid
    GlassTables() {
        uint16_t pixel = 0;
        Bitmap16 one;
        one.ReferenceBytes(1, 1, int(sizeof pixel), reinterpret_cast<uint8_t*>(&pixel), false);
        for (int i = 0; i < kValues; ++i) {
            pixel = uint16_t(i);
            wide[size_t(i)] = one.PixelRgb(0, 0);
            dark[size_t(i)] = h3::ui::mods::Pack(Through(wide[size_t(i)]));
            narrow[size_t(i)] = h3::ui::mods::Pack(wide[size_t(i)]);
        }
    }
    // The board's part is about 30%.
    static uint32_t Through(uint32_t under) {
        constexpr uint32_t kSeen = 77, kAll = 256, kOdd = 0xff00ff, kEven = 0x00ff00;
        const uint32_t odd = ((under & kOdd) * kSeen + (kGlass & kOdd) * (kAll - kSeen)) / kAll & kOdd;
        const uint32_t even = ((under & kEven) * kSeen + (kGlass & kEven) * (kAll - kSeen)) / kAll & kEven;
        return odd | even;
    }
};

// `r` of the panel's picture laid over the board: where it is of plain glass the board shines through, darkened. The
// parts of `r` that are in `done` have been laid already.
void Lay(const Bitmap16& from, Bitmap16& to, const Rect& r, std::vector<Rect> done) {
    static const GlassTables tables;
    done.erase(std::remove_if(done.begin(), done.end(), [&](const Rect& d) {
        return d.x >= r.Right() || d.Right() <= r.x || d.y >= r.Bottom() || d.Bottom() <= r.y;
    }), done.end());
    const int left = std::max(0, r.x), right = std::min(r.Right(), std::min(from.Width(), to.Width()));
    const auto rows = [&](auto glass, const auto& wide) {
        using P = decltype(glass);
        for (int y = std::max(0, r.y); y < std::min(r.Bottom(), std::min(from.Height(), to.Height())); ++y) {
            const P* const row = from.Row<P>(0, y);
            for (int x = left; x < right; ++x) {
                if (!done.empty() && std::any_of(done.begin(), done.end(), [&](const Rect& d) { return d.Has(x, y); }))
                    continue;
                if (to.Deep()) {
                    uint32_t& at = to.Row<uint32_t>(0, y)[x];
                    at = row[x] == glass ? GlassTables::Through(at) : wide(row[x]);
                } else {
                    uint16_t& at = to.Map(0, y)[x];
                    at = row[x] == glass ? tables.dark[at] : tables.narrow[uint16_t(row[x])];  // both have the same pixels
                }
            }
        }
    };
    const uint16_t glass = h3::ui::mods::Pack(kGlass);
    if (from.Deep()) {
        uint32_t deep = 0;
        Bitmap16 one;
        one.ReferenceBytes(1, 1, int(sizeof deep), reinterpret_cast<uint8_t*>(&deep), true);
        one.FillColour(0, 0, 1, 1, glass);
        rows(deep, [](uint32_t c) { return c; });
    } else {
        rows(glass, [](uint16_t c) { return tables.wide[c]; });
    }
}
constexpr uint32_t kNoteText = 0x78BCE8, kGoodText = 0x60D048, kBadText = 0xF05038;
}  // namespace

Panel::Parts::Parts(App& a, Player& p) : app(a), player(p), pictures(a) {
    about = ReadAbout(player.Options().folder);
    h3::ui::Ui& ui = app.ui;
    small = ui.GetFont("smalfont.fnt");
    medium = ui.GetFont("medfont.fnt");
    grey = h3::ui::mods::GreyTextColor(ui);
    // The viewer's own pointer: the game's arrow, shown by Windows (the game's picture has the player's).
    if (h3::res::Def* arrows = ui.GetSprite("crdeflt.def")) {
        cursor = MakeCursor(CursorFromFrame(*arrows, ui.blend, 0, 0, 0));
        app.platform.viewerCursor = cursor;
    }
    blue = Nearest(kNoteText), green = Nearest(kGoodText), red = Nearest(kBadText);
}
Panel::Parts::~Parts() {
    app.platform.viewerCursor = nullptr;
    DestroyCursor(cursor);
}

int Panel::Parts::Nearest(uint32_t rgb) const {
    constexpr int kPaletteFlag = 0x100, kFirst = 10, kByte = 0xff;
    int best = kFirst, distance = -1;
    for (int i = kFirst; app.ui.playerPalette && i < int(app.data.systemPalette.size()); ++i) {
        const uint16_t c = app.data.systemPalette[size_t(i)];
        const int r = (c >> 11) << 3, g = ((c >> 5) & 0x3f) << 2, b = (c & 0x1f) << 3;
        const int dr = r - int(rgb >> 16 & kByte), dg = g - int(rgb >> 8 & kByte), db = b - int(rgb & kByte);
        const int d = dr * dr + dg * dg + db * db;
        if (distance < 0 || d < distance) distance = d, best = i;
    }
    return kPaletteFlag | best;
}

void Panel::Parts::BeginComment() {
    player.Pause();
    const int current = CurrentRow();
    editStep = current >= 0 ? player.Entries()[size_t(current)].step : player.StepNow();
    edited.clear();
    for (const Player::Comment& c : player.Comments())
        if (c.step == editStep) edited = FromUtf8(c.text);
    editing = true;
}

void Panel::Parts::KeepComment() {
    player.SetComment(editStep, ToUtf8(edited));
    editing = false;
}

bool Panel::Parts::Key(int key) {
    if (editing) {
        if (key == VK_ESCAPE) editing = false;
        return true;
    }
    if (choosing && key == VK_ESCAPE) return choosing = false, true;
    if (player.AtMap()) {  // the camera
        constexpr int kCells = 2;
        constexpr struct {
            int key, dx, dy;
        } kArrows[] = {{VK_LEFT, -kCells, 0}, {VK_RIGHT, kCells, 0}, {VK_UP, 0, -kCells}, {VK_DOWN, 0, kCells}};
        for (const auto& a : kArrows)
            if (a.key == key) return player.Scroll(a.dx, a.dy), true;
    }
    constexpr struct {
        int key;
        Command command;
    } kKeys[] = {{VK_SPACE, Command::kPlay},       {VK_RIGHT, Command::kNext},
                 {VK_LEFT, Command::kBack},        {VK_NEXT, Command::kNext},
                 {VK_PRIOR, Command::kBack},       {'R', Command::kRound},
                 {'B', Command::kBattle},          {'T', Command::kTurn},
                 {'D', Command::kDays},         {VK_SUBTRACT, Command::kSlower},
                 {VK_OEM_MINUS, Command::kSlower}, {VK_ADD, Command::kFaster},
                 {VK_OEM_PLUS, Command::kFaster},  {'M', Command::kReveal},
                 {'C', Command::kComment},         {VK_TAB, Command::kFoldList},
                 {VK_BACK, Command::kFollow},     {VK_HOME, Command::kStart},       {VK_END, Command::kEnd}};
    for (const auto& k : kKeys)
        if (k.key == key) {
            if (Allowed(k.command)) Run({k.command});
            skipChar = editing;
            return true;
        }
    int x = 0, y = 0, z = 0;
    if (key == 'U' && player.Camera(x, y, z)) player.MoveCamera(x, y, !z);  // the map's other level
    return true;
}

void Panel::Parts::Char(int c) {
    if (!editing || std::exchange(skipChar, false)) return;
    constexpr int kBackspace = 8, kEnter = 13, kFirstLetter = 32;
    if (c == kEnter) return KeepComment();
    if (c == kBackspace) {
        if (!edited.empty()) edited.pop_back();
    } else if (c >= kFirstLetter && edited.size() < kLongestComment) {
        edited += char(c);
    }
}

void Panel::Parts::DragMap(int x, int y) {
    int viewX = 0, viewY = 0, z = 0, cellX = 0, cellY = 0;
    if (!player.Camera(viewX, viewY, z)) return;
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    const int gx = app.platform.GameX(), gy = app.platform.GameY();
    if (app.viewer.onRadar(x - gx, y - gy, cellX, cellY)) {
        viewX = cellX - l.viewCX, viewY = cellY - l.viewCY;
    } else if (app.viewer.onRadar(heldX - gx, heldY - gy, cellX, cellY)) {
        return;  // off the radar
    } else {
        viewX = dragViewX - (x - heldX) / l.kTile, viewY = dragViewY - (y - heldY) / l.kTile;
        if (viewX == dragViewX && viewY == dragViewY && !dragged) return;
    }
    dragged = true;
    player.MoveCamera(viewX, viewY, z);
}

bool Panel::Parts::Allowed(Command c) const {
    for (const PanelButton& b : buttons)
        if (b.command == c && (c != Command::kDays || b.days == 1)) return b.on;
    return c != Command::kComment && c != Command::kReveal && c != Command::kFollow && CanRun(c);
}

void Panel::Parts::Run(const PanelButton& b) {
    // A row, a round or a day further than the one it is on the way to: that one is where it is counted from. What is asked of the place comes there too.
    const bool counts = b.command != Command::kPlay && b.command != Command::kStopHere && b.command != Command::kLeave && b.command != Command::kSlower && b.command != Command::kFaster &&
                        b.command != Command::kReveal && b.command != Command::kFoldList && b.command != Command::kFollow && b.command != Command::kSummary && b.command != Command::kMonth;
    constexpr size_t kMost = 5;  // a key held down does not run on after it
    if (counts && player.OnTheWay()) return later.size() < kMost ? later.push_back(b) : void();
    if (!counts && b.command != Command::kLeave) later.clear();
    said.clear();
    if (b.command == Command::kMonth) return void(monthShown += b.days);
    choosing = false;
    const bool plays = player.GoesOn();
    const auto& entries = player.Entries();
    if (b.command != Command::kSummary) summary = false;
    const auto toRound = [&](int way) {
        int best = -1;
        const int now = CurrentRow();
        for (int i = battle + 1, last = BattleEnd(entries, battle); battle >= 0 && i < last; ++i) {
            if (At(i).kind != Entry::kRound || player.IsAt(PlaceOf(entries, i))) continue;
            if (way < 0 && i < now) best = i;
            if (way > 0 && i > now) return Go(i);
        }
        if (best >= 0) return Go(best);
        if (way > 0) player.RunTo(Player::Until::kRound);
    };
    switch (b.command) {
    case Command::kPlay: plays ? player.PauseSoon() : player.Play(); break;
    case Command::kBack:
        if (const int i = Listed(-1); i >= 0) Go(i);
        else if (const int last = battle < 0 ? OfDayBeside(-1) : -1; last >= 0) Go(last);
        break;
    case Command::kNext:
        // One press, one row: over the end of the day too, and from the results of a battle to what is told after it.
        if (const int i = Listed(1); i >= 0)
            Go(i);
        else if (ResultsOpen(false) && battle >= 0 && !player.Tried())
            Run({Command::kToMap});
        else if (const int first = battle < 0 ? OfDayBeside(1) : -1; first >= 0)
            Go(first);
        else if (battle < 0 && player.IndexReady())
            player.JumpTo(player.StepCount());
        else
            player.RunTo(Player::Until::kAction);
        break;
    case Command::kRoundBack: toRound(-1); break;
    case Command::kRoundNext: toRound(1); break;
    case Command::kStart:
        if (battle >= 0) {
            for (int i = battle + 1, last = BattleEnd(entries, battle); i < last; ++i)
                if (At(i).kind == Entry::kRound) return Go(i);
        } else {
            GoDay(DayShown());
        }
        break;
    case Command::kEnd:
        if (battle >= 0) {  // before the last thing done in it: the results are not open yet
            int last = -1;
            for (int i = battle + 1, end = BattleEnd(entries, battle); i < end; ++i)
                if (At(i).kind == Entry::kAction && At(i).step < At(battle).end) last = i;
            if (last >= 0) player.JumpTo(At(last).step);
        } else {
            const int i = player.DayStarts().Of(entries, DayShown() + 1);
            player.JumpTo(i >= 0 ? At(i).step - 1 : player.StepCount());
        }
        break;
    case Command::kDays:
        if (const int day = DaysTo(b.days ? b.days : 1); day >= 0)
            GoDay(day, plays);
        else
            player.RunTo(Player::Until::kDay);
        break;
    case Command::kToMap:
        if (battle >= 0) {
            // In another player's turn: to what is told after it; else to the map's next step.
            const bool goOn = plays || std::exchange(stoppedAt, -1) == player.StepNow();
            int next = BattleEnd(entries, battle);
            while (next < int(entries.size()) && (!At(next).Listed() || At(next).kind == Entry::kPlan)) ++next;
            if (At(battle).player >= 0 && next < int(entries.size()) && (At(next).turn || At(next).after)) return Go(next, goOn);
            player.JumpTo(At(battle).end + 1, 0, goOn);
        }
        break;
    case Command::kToResults:
        if (battle >= 0 && At(battle).won >= 0 && At(battle).results < 0) {  // the game showed none: out to the map
            PanelButton out = b;
            out.command = Command::kToMap;
            return Run(out);
        }
        if (battle >= 0) {
            const int results = At(battle).results >= 0 ? At(battle).results : player.ResultsOf(At(battle).step, At(battle).end);
            stoppedAt = plays ? results : -1;
            player.JumpTo(results);
        }
        break;
    case Command::kIntoBattle:
        if (const int i = ComingBattle(); i >= 0) GoInto(i);
        break;
    case Command::kRound: player.RunTo(Player::Until::kRound); break;
    case Command::kBattle: player.RunTo(Player::Until::kBattle); break;
    case Command::kTurn: player.RunTo(Player::Until::kTurn); break;
    case Command::kFoldList:
        if (crowded) overOpened = true, crowded = false, player.SetCompact(false);
        else if (openedWas && overOpened) overOpened = false;
        else player.SetCompact(!player.Compact());
        break;
    case Command::kFollow: follow = true; break;
    case Command::kSummary: summary = !summary; break;
    case Command::kNextComment:
    case Command::kNextQuestion:
        if (const int i = CommentAfter(b.command == Command::kNextQuestion); i >= 0) follow = true, Go(i);
        break;
    case Command::kStopHere: player.StopHere(); break;
    case Command::kMonth: break;
    case Command::kSlower: player.SetSpeed(player.Speed() - 1); break;
    case Command::kFaster: player.SetSpeed(player.Speed() + 1); break;
    case Command::kReveal: player.SetReveal(!player.Reveal()); break;
    case Command::kComment: editing ? KeepComment() : BeginComment(); break;
    case Command::kPlayOn: AskToPlayOn(); break;
    case Command::kLeave: player.AskToClose(); break;
    }
}

// The game's own question, and its own word when it cannot be here.
void Panel::Parts::AskToPlayOn() {
    player.Pause();
    if (!player.CanPlayOn()) return player.Say(CoreGameText("replay.playOn.notHere"));
    if (player.Ask(CoreGameText("replay.playOn.ask"))) player.PlayOn(said);
}

void Panel::Parts::Press(int x, int y) {
    pressed = enter = -1;
    if (!OnPanel(x, y) || list.Has(x, y) || time.Has(x, y) || days.Has(x, y)) later.clear();  // another place is meant
    held = Held::kNothing;
    heldX = x, heldY = y, dragged = false;
    const bool plated = player.Rewinding();  // nothing else can be pressed under it
    for (size_t i = 0; i < buttons.size(); ++i)
        if (buttons[i].at.Has(x, y) && (!plated || plate.Has(x, y))) {
            if (buttons[i].on) pressed = int(i);
            return;
        }
    // But another place to go to.
    const bool elsewhere = plated && !player.Jumping() && !plate.Has(x, y) && (list.Has(x, y) || time.Has(x, y) || days.Has(x, y));
    if (plated && !elsewhere) return;
    said.clear();
    if (days.w && days.Has(x, y)) {
        for (const DayCell& c : dayCells)
            if (c.entry >= 0 && c.at.Has(x, y)) choosing = false, follow = true, GoDay(At(c.entry).day);
        return;
    }
    if (std::any_of(dateParts.begin(), dateParts.end(), [&](const auto& p) { return p.first.Has(x, y); })) {
        constexpr int kDaysPerMonth = 28;
        monthShown = (DayShown() - 1) / kDaysPerMonth;
        choosing = !choosing;
        return;
    }
    choosing = false;
    if (!elsewhere && !OnPanel(x, y)) {
        int z = 0;
        if (!player.Camera(dragViewX, dragViewY, z)) return;
        held = Held::kMap;
        return DragMap(x, y);
    }
    for (Scroll* s : {&rowsAt, &textAt}) {
        if (Folded() || s->all <= s->seen || !s->bar.Has(x, y)) continue;
        if (s == &rowsAt) follow = false;
        const Rect t = s->Thumb();
        if (t.Has(x, y))
            held = s == &rowsAt ? Held::kRows : Held::kText, heldTop = s->top;
        else
            s->top += y < t.y ? -s->seen : s->seen;
        return s->Keep();
    }
    if (time.Has(x, y)) {
        follow = true;
        for (const TimePart& p : parts)
            if (constexpr int kEdge = 3; battle >= 0 && p.entry != battle && x >= p.x && x < p.x + p.w && (p.to <= p.from || x < p.x + kEdge)) return Go(p.entry);  // a round's beginning
            else if ((p.kind == TimePart::kTurn || (p.kind == TimePart::kFight && p.to == p.from)) && x >= p.x && x < p.x + p.w) return Go(p.entry);
        const int step = StepOfTime(x);
        constexpr int kBeginning = 3;  // of the bar: in a long day a pixel is more than a step
        if (battle < 0 && (step <= DayFrom() || x < time.x + kBeginning)) return GoDay(DayShown(), player.GoesOn());
        return player.JumpTo(step, 0, player.GoesOn());
    }
    if (list.Has(x, y)) {
        const int row = rowsAt.top + (y - list.y) / kRowHeight;
        if (row < 0 || row >= int(rows.size())) return;
        summary = false, follow = true;
        pressedRow = battle < 0 ? BattleIn(rows[size_t(row)]) : -1;
        for (const auto& [door, fight] : doors)
            if (door.Has(x, y)) return GoInto(fight);
        for (const auto& [flag, turn] : flags)
            if (flag.Has(x, y)) return Go(turn);
        return Go(rows[size_t(row)].from);
    }
    if (head.Has(x, y)) held = Held::kPanel, heldX = x - left, heldY = y - up;
}

void Panel::Parts::GoDay(int day, bool goOn) {
    follow = true;
    if (const int first = DayFirst(day); first >= 0) return Go(first, goOn);
    const int begins = player.DayStarts().Of(player.Entries(), day);
    player.JumpTo(begins >= 0 ? At(begins).step : 0, 0, goOn);
}

void Panel::Parts::GoInto(int entry) {
    for (int k = entry + 1, last = BattleEnd(player.Entries(), entry); k < last; ++k)
        if (At(k).kind == Entry::kRound) return Go(k);
    // One in which nothing was done but to leave it has no rounds.
    if (const Entry& e = At(entry); !e.turn && !e.after) return player.JumpTo(player.FirstOrder(e.step, e.end), 0, player.GoesOn());
    player.JumpTo(PlaceOf(player.Entries(), entry), player.GoesOn(), true);
}

void Panel::Parts::Drag(int x, int y) {
    switch (held) {
    case Held::kPanel: left = x - heldX, up = y - heldY; break;
    case Held::kRows:
    case Held::kText: {
        Scroll& s = held == Held::kRows ? rowsAt : textAt;
        const int room = s.bar.h - s.Thumb().h;
        s.top = heldTop + (y - heldY) * (s.all - s.seen) / std::max(1, room);
        s.Keep();
        break;
    }
    case Held::kMap: DragMap(x, y); break;
    case Held::kNothing: break;
    }
}

void Panel::Parts::Wheel(int x, int y, int count) {
    if (days.w && days.Has(x, y)) return void(monthShown += count > 0 ? 1 : -1);
    if (box.Has(x, y)) return textAt.top += count, textAt.Keep();
    if (!body.Has(x, y)) return;
    follow = false;
    rowsAt.top += count, rowsAt.Keep();
}

void Panel::Parts::Release(int x, int y) {
    const Held was = std::exchange(held, Held::kNothing);
    if (was == Held::kMap && !dragged) return player.Click(x - app.platform.GameX(), y - app.platform.GameY());
    const int button = std::exchange(pressed, -1);
    if (button < 0 || button >= int(buttons.size()) || !buttons[size_t(button)].at.Has(x, y)) return;
    const PanelButton b = buttons[size_t(button)];  // what it does makes them anew
    Run(b);
}

Panel::Panel(App& app, Player& player) : app_(app), player_(player), parts_(std::make_unique<Parts>(app, player)) {}
Panel::~Panel() { app_.platform.overBoard = nullptr; }

void Panel::Fit() {
    Platform& p = app_.platform;
    p.FitBoard();
    picture_ = std::make_unique<Bitmap16>(p.Shown().w, p.Shown().h);
    p.overBoard = [this](Bitmap16& to) {
        if (to.Width() != picture_->Width() || to.Height() != picture_->Height() || to.Deep() != picture_->Deep()) return;  // drawn anew at once
        const Platform& f = app_.platform;  // nobody else draws beside the game
        const int right = f.GameX() + f.Width();
        for (const Rect& r : {Rect{0, 0, f.GameX(), to.Height()}, Rect{right, 0, to.Width() - right, to.Height()}})
            if (r.w > 0) to.FillColour(r.x, r.y, r.w, r.h, h3::ui::mods::Pack(kGlass));
        // A window that is just being opened: the list makes room for it in the same picture, not in the next one.
        const h3::ui::Window* top = nullptr;
        parts_->Opened(&top);
        if (top && top != parts_->openedWas) parts_->DrawAll(*picture_), dirty_ = true;
        std::vector<Rect> all = parts_->shown;
        all.push_back(parts_->tipAt);
        // Beside the game's picture there is nothing to shine through: glass over glass is glass.
        const Rect game{f.GameX(), 0, f.Width(), to.Height()};
        for (size_t i = 0; i < all.size(); ++i) {
            const Rect& r = all[i];
            const int top0 = std::max(0, r.y), high = std::min(r.Bottom(), to.Height()) - top0;
            const auto copy = [&](int from, int until) {
                from = std::max(from, 0), until = std::min(until, to.Width());
                if (from < until && high > 0) picture_->Draw(from, top0, until - from, high, to, from, top0, false);
            };
            copy(r.x, std::min(r.Right(), game.x));
            copy(std::max(r.x, game.Right()), r.Right());
            const int left = std::max(r.x, game.x), end = std::min(r.Right(), game.Right());
            if (left < end) Lay(*picture_, to, {left, r.y, end - left, r.h}, {all.begin(), all.begin() + long(i)});
        }
    };
    dirty_ = true;
}

void Panel::DrawPlateNow() {
    h3::ui::Bitmap16* const board = app_.platform.Board();
    if (!board || !picture_ || picture_->Width() != board->Width()) return;
    Parts& p = *parts_;
    std::erase_if(p.buttons, [](const PanelButton& b) { return b.command != Command::kLeave; });  // that one is pressed at any time
    p.shown.clear();
    p.ArrangePlate();
    p.DrawPlate(*picture_);
    for (size_t i = 0; i < p.buttons.size(); ++i) p.DrawButton(*picture_, p.buttons[i], int(i) == p.pressed);
    picture_->Draw(p.plate.x, p.plate.y, p.plate.w, p.plate.h, *board, p.plate.x, p.plate.y, false);
    app_.platform.PresentBoard();
    dirty_ = true;
}

void Panel::BeginQuestion(const std::string& text) {
    Parts& p = *parts_;
    p.question = text, p.answered = p.answerDown = p.pressed = -1, p.held = Parts::Held::kNothing;
    dirty_ = true;
    OwnPointer();
}
int Panel::Answered() const { return parts_->answered; }
void Panel::EndQuestion() { parts_->question.clear(), parts_->ask = {}, dirty_ = true; }
void Panel::PressAnswer(bool yes) {
    Parts& p = *parts_;
    p.ArrangeQuestion();
    const Rect& r = p.answers[yes ? 0 : 1];
    ClickAt(r.MidX(), r.MidY());
}

void Panel::DrawQuestionNow() {
    h3::ui::Bitmap16* const board = app_.platform.Board();
    if (!board || !picture_ || picture_->Width() != board->Width() || !std::exchange(dirty_, false)) return;
    Parts& p = *parts_;
    p.ArrangeQuestion();
    p.DrawQuestion(*picture_);
    picture_->Draw(p.ask.x, p.ask.y, p.ask.w, p.ask.h, *board, p.ask.x, p.ask.y, false);
    app_.platform.PresentBoard();
}

// All of the mouse and the keys are its own: a row pressed under it would lead away from it.
bool Panel::Parts::AtQuestion(unsigned msg, uintptr_t wp, int x, int y) {
    const int at = answers[0].Has(x, y) ? 0 : answers[1].Has(x, y) ? 1 : -1;
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: answerDown = at; break;
    case WM_LBUTTONUP:
        if (const int down = std::exchange(answerDown, -1); down >= 0 && down == at) answered = at == 0;
        break;
    case WM_KEYDOWN:
        if (wp == VK_RETURN || wp == VK_ESCAPE) answered = wp == VK_RETURN;
        break;
    case WM_MOUSEMOVE: hoverX = x, hoverY = y; break;
    case WM_SYSKEYDOWN: return wp != VK_RETURN && wp != VK_F4;
    case WM_CLOSE:
    case WM_SYSKEYUP:
    case WM_KEYUP:
    case WM_CHAR: break;
    default: return msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
    }
    return true;
}

void Panel::Draw() {
    const h3::ui::Bitmap16* const board = app_.platform.Board();
    const bool other = picture_ && board && (board->Width() != picture_->Width() || board->Height() != picture_->Height() || board->Deep() != picture_->Deep());
    if ((refit_ || other) && !app_.platform.showNothing) refit_ = false, Fit();
    Parts& p = *parts_;
    if (p.enter >= 0 && !player_.OnTheWay()) p.GoInto(std::exchange(p.enter, -1));
    if (!p.later.empty() && !player_.OnTheWay()) {
        const PanelButton b = p.later.front();
        p.later.erase(p.later.begin());
        p.Arrange();  // the rows of where it stands now
        if (p.Allowed(b.command)) p.Run(b);
    }
    const int row = p.CurrentRow();
    constexpr uint32_t kDeafShown = 4000;  // ms
    if (p.deafAt && (player_.Playing() || player_.InTrial() || GetTickCount() - p.deafAt > kDeafShown)) p.deafAt = 0, dirty_ = true;
    const h3::ui::Window* top = nullptr;
    p.Opened(&top);
    if (top != p.openedWas) dirty_ = true;
    if (p.lastStep != player_.StepNow() || p.lastPlaying != player_.Playing() || p.lastRow != row) dirty_ = true;
    constexpr uint32_t kOnePicture = 15;  // ms
    const uint32_t now = GetTickCount();
    if (hoverDirty_ && now - drawnAt_ >= kOnePicture) dirty_ = true;
    if (!dirty_ || !picture_ || app_.platform.showNothing) return;
    dirty_ = hoverDirty_ = false;
    drawnAt_ = now;
    if (p.lastRow != row) p.summary = false;
    p.lastStep = player_.StepNow(), p.lastPlaying = player_.Playing(), p.lastRow = row;
    LARGE_INTEGER from{}, to{}, second{};
    QueryPerformanceCounter(&from);
    p.DrawAll(*picture_);
    QueryPerformanceCounter(&to), QueryPerformanceFrequency(&second);
    constexpr double kUs = 1e6;
    drawnIn_ = int(double(to.QuadPart - from.QuadPart) * kUs / double(second.QuadPart));
    app_.platform.Refresh();
}

void Panel::Hover(int x, int y) {
    player_.MouseAt(x, y);
    parts_->hoverX = x, parts_->hoverY = y;
    const bool over = OwnsPoint(x, y);
    if (over || over_ || parts_->tipAt.w) hoverDirty_ = true;
    over_ = over;
}

void Panel::ClickAt(int x, int y, bool twice) {
    const auto at = [&](unsigned msg) {
        int cx = 0, cy = 0;
        app_.platform.ShownToClient(x, y, cx, cy);
        app_.platform.Receive(msg, 0, MAKELPARAM(cx, cy));
    };
    for (const unsigned msg : {WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP}) at(msg);
    if (twice) at(WM_LBUTTONDBLCLK), at(WM_LBUTTONUP);
}
void Panel::MoveTo(int x, int y) {
    int cx = 0, cy = 0;
    app_.platform.ShownToClient(x, y, cx, cy);
    app_.platform.Receive(WM_MOUSEMOVE, 0, MAKELPARAM(cx, cy));
}
void Panel::RightAt(int x, int y) {
    int cx = 0, cy = 0;
    app_.platform.ShownToClient(x, y, cx, cy);
    for (const unsigned msg : {WM_MOUSEMOVE, WM_RBUTTONDOWN}) app_.platform.Receive(msg, 0, MAKELPARAM(cx, cy));
}
void Panel::OwnPointer() {
    app_.platform.viewerCursor = parts_->cursor;
    app_.platform.SetCursorNow();
}
void Panel::ReleaseRight() {
    int x = 0, y = 0;
    app_.platform.MouseCoords(x, y);
    app_.platform.ShownToClient(x + app_.platform.GameX(), y + app_.platform.GameY(), x, y);
    app_.platform.Receive(WM_RBUTTONUP, 0, MAKELPARAM(x, y));
}

bool Panel::Message(unsigned msg, uintptr_t wp, intptr_t lp) {
    Parts& p = *parts_;
    Platform& f = app_.platform;
    int x = 0, y = 0;
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL)
        f.ClientToShown(int(short(LOWORD(lp))), int(short(HIWORD(lp))), x, y);
    if (player_.Asking() && msg != WM_SIZE) {
        f.viewerCursor = p.cursor;
        const bool taken = p.AtQuestion(msg, wp, x, y);
        if (taken) dirty_ = true;
        return taken;
    }
    const int gx = x - f.GameX(), gy = y - f.GameY();
    const bool inGame = !OwnsPoint(x, y) && p.held == Parts::Held::kNothing && p.pressed < 0;
    // What is open over a pause is the viewer's: the mouse over the picture and the keys its windows close by.
    const bool looks = player_.Looking();
    // A pause where the game waits is a live game: all but what is the panel's goes there.
    const bool live = !looks && player_.InTrial(), hers = looks || live;
    // Between two places where the game waits - a computer's turn, a move being shown - there is nothing to play in, and that is said.
    const bool pressed = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN;
    if (pressed && inGame && !hers && !player_.Playing() && !player_.Jumping() && !player_.Over() && !player_.AtMap())
        p.deafAt = std::max(1u, unsigned(GetTickCount())), dirty_ = true;
    // The recorded battle's results on a pause: what closes them goes on to the map as recorded, by the game's own button or the keys.
    if (live && p.ResultsOpen() && !player_.Tried()) {
        const bool key = msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE);
        if (key || (msg == WM_LBUTTONDOWN && inGame)) {
            const Rect open = p.Opened(nullptr);
            constexpr int kAcceptX = 384, kAcceptY = 506, kAcceptW = 66, kAcceptH = 32;
            if (key || Rect{open.x + kAcceptX, open.y + kAcceptY, kAcceptW, kAcceptH}.Has(x, y)) p.Run({Command::kToMap, {}});
            return dirty_ = true;
        }
        if (msg == WM_LBUTTONDBLCLK && inGame) return true;
    }
    if (msg == WM_MOUSEMOVE) f.viewerCursor = hers && inGame ? nullptr : p.cursor;
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (hers && inGame) return gameHolds_ = true, player_.TrialInput(true), false;
        if (msg == WM_LBUTTONDBLCLK && p.list.Has(x, y) && p.pressedRow >= 0) {
            p.enter = p.pressedRow;
            break;
        }
        p.Press(x, y);
        break;
    case WM_LBUTTONUP:
        if (std::exchange(gameHolds_, false) || (looks && inGame)) return player_.TrialInput(true), false;
        p.Release(x, y);
        break;
    case WM_MOUSEWHEEL:
        if (live && !over_) return player_.TrialInput(true), false;
        p.Wheel(p.hoverX, p.hoverY, -int(short(HIWORD(wp))) / WHEEL_DELTA * kWheelRows);
        break;
    case WM_KEYDOWN:
        if (looks && (wp == VK_ESCAPE || wp == VK_RETURN)) return false;
        if (live && !p.editing && !p.choosing && wp != VK_SPACE && wp != VK_PAUSE) {
            // Held for another key, Windows' own (Win+Shift+S) as well: alone they do nothing in the game.
            const bool modifier = wp == VK_SHIFT || wp == VK_CONTROL || wp == VK_MENU || wp == VK_LWIN || wp == VK_RWIN || wp == VK_CAPITAL || wp == VK_SNAPSHOT;
            if (!modifier) player_.TrialInput(true);
            return false;
        }
        p.Key(int(wp));
        break;
    case WM_CHAR:
        if (live && !p.editing) return false;
        p.Char(int(wp));
        break;
    case WM_CLOSE:
        player_.AskToClose(true);
        break;
    case WM_SIZE:
        refit_ = true;
        return false;
    case WM_MOUSEMOVE:
        Hover(x, y);
        if (p.held != Parts::Held::kNothing && (wp & MK_LBUTTON)) {
            p.Drag(x, y);
            break;
        }
        // Over the column, or the sign that brings it back, the game's own pointer is away, and not at the edge the map scrolls from.
        if (const bool beside = hers && !gameHolds_ && (gx < 0 || gx >= f.Width() || (player_.Compact() && p.body.Has(x, y))); beside != besides_) {
            besides_ = beside;
            constexpr int kInside = 24, kAway = -100;
            if (beside) f.SetMouse(std::min(std::max(gx, kInside), f.Width() - kInside), std::min(std::max(gy, kInside), f.Height() - kInside)), f.DrawPointerAt(kAway, kAway), f.Refresh();
            else if (hers) f.DrawPointerAtMouse();
        }
        if (besides_) return true;
        return !(live || (looks && inGame));  // the map scrolls at an edge under the panel too
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
        return inGame ? player_.RightPress(gx, gy) : true;
    case WM_RBUTTONUP:
        player_.RightRelease();
        return !hers;
    case WM_KEYUP:
        return !hers;
    // Alt and what is pressed with it, Alt+Tab first of all: the paused game reads no keys, and with one left in its
    // queue it counted as busy: no click, right click or camera until the next jump.
    case WM_SYSKEYDOWN:
        return !live && wp != VK_RETURN && wp != VK_F4;  // the window's own: the full screen, the close
    case WM_SYSKEYUP:
        return !live;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
        return !(live && inGame);
    default:
        return false;
    }
    dirty_ = true;
    return true;
}

}  // namespace app::replay
