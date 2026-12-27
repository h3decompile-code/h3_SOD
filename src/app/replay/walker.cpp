// For the checks: the list walked row by row as with its buttons, and every picture shown meanwhile told in a line - where the view is, which pointer,
// whether the way is drawn, how much of it is black.
// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>

#include "app/app.h"
#include "app/replay/text_code.h"
#include "app/replay/panel_parts.h"
#include "app/replay/player.h"
#include "h3/play/game_state.h"
#include "h3/ui/layout.h"

namespace app::replay {

// The row the play stands at, the one that is to come by `next` or `back`; -1: none.
Panel::Place Panel::Standing(int way) {
    Parts& p = *parts_;
    p.Arrange();
    if (!p.list.w) p.MakeRows();  // folded: nothing has asked for them
    Place at;
    const int current = p.CurrentRow();
    for (const Row& r : p.rows)
        if (r.Has(current)) at.row = r.from, at.battle = p.BattleIn(r);
    at.next = way ? p.Listed(way) : -1;
    if (way && at.next < 0 && p.battle < 0) at.next = p.OfDayBeside(way);
    at.inBattle = p.battle >= 0;
    const Parts::RowNumber n = p.NumberOfRow();
    at.day = p.DayShown(), at.number = n.row, at.of = n.of, at.top = p.rowsAt.top;
    at.x = p.list.x, at.y = p.list.y, at.w = p.list.w, at.h = p.list.h;
    return at;
}
void Panel::Step(int way) { parts_->Run({way < 0 ? Command::kBack : Command::kNext}); }
void Panel::StepDay(int days) {
    parts_->Arrange();
    for (const PanelButton& b : parts_->buttons)
        if (b.command == Command::kDays && b.days == days && b.on) return parts_->Run(PanelButton(b));
}
void Panel::ToDay(const std::string& how) {
    Parts& p = *parts_;
    p.Arrange();
    if (how.rfind("date ", 0) == 0) {
        const int day = std::atoi(how.c_str() + std::char_traits<char>::length("date "));
        constexpr int kDaysPerMonth = 28;
        p.choosing = true, p.monthShown = (day - 1) / kDaysPerMonth;
        p.Arrange();
        for (const auto& c : p.dayCells)
            if (c.day == day && c.entry >= 0) return p.Press(c.at.MidX(), c.at.MidY());
        p.choosing = false;
    } else if (how == "bar") {
        p.Press(p.time.x, p.time.MidY());
    } else if (how == "start") {
        p.Run({Command::kStart});
    } else if (how == "key") {
        p.Key('D');
    }
}
bool Panel::Awaits() const { return parts_->enter >= 0 || !parts_->later.empty(); }
std::string Panel::PressQuick(const std::string& spot, bool again) {
    Parts& p = *parts_;
    if (!player_.OnTheWay()) p.Arrange();
    static int x = 0, y = 0;  // the hand stays while it presses again
    const char what = spot.empty() ? ' ' : spot[0];
    const int number = std::atoi(spot.c_str() + 1);
    if (what == 'k') return p.Key(number), spot;
    if (what == 'c') return player_.Answer(spot.substr(1), ""), app_.platform.Receive(WM_CLOSE, 0, 0), spot;
    const auto to = [&](const Rect& r) { x = r.x + r.w / 2, y = r.y + r.h / 2; };
    if (!again) {
        x = -1;
        if (what == 'r')
            for (size_t i = 0; i < p.rows.size(); ++i) {
                const int line = int(i) - p.rowsAt.top;
                if (p.rows[i].from == number && line >= 0 && (line + 1) * kRowHeight <= p.list.h) x = p.list.MidX(), y = p.list.y + line * kRowHeight + kRowHeight / 2;
            }
        if (what == 'x') {
            player_.Answer(spot.substr(1), "");
            for (const PanelButton& b : p.buttons)
                if (b.command == Command::kLeave) to(b.at);
        }
        if (what == 'd')
            for (const auto& [door, fight] : p.doors)
                if (fight == number) to(door);
        if (what == 'f')
            for (const auto& [flag, turn] : p.flags)
                if (turn == number) to(flag);
        constexpr int kPercent = 100;
        if (what == 'b') x = p.time.x + (p.time.w - 1) * number / kPercent, y = p.time.MidY();
        if (x < 0) return what == 'r' ? (Choose(number), spot + " unseen") : spot + " none";
    }
    ClickAt(x, y, again);
    return spot;
}
void Panel::StepRound(int way) { parts_->Run({way < 0 ? Command::kRoundBack : Command::kRoundNext}); }
void Panel::PressPart(int entry) {
    Parts& p = *parts_;
    p.Arrange();
    for (const TimePart& t : p.parts)
        if (t.entry == entry) return p.Press(t.x, p.time.MidY());
}
void Panel::Choose(int row) { parts_->follow = true, parts_->Go(row); }
std::string Panel::Boxes() {
    Parts& p = *parts_;
    std::string out;
    for (int i = 0; i < int(player_.Entries().size()); ++i) {
        const Entry& e = p.At(i);
        if (e.kind == Entry::kDay || e.kind == Entry::kPlan) continue;
        int pictures = 0;
        std::string words;
        for (const Parts::Piece& piece : p.BoxPieces(e)) pictures += piece.picture != nullptr, words += piece.text.empty() ? "" : " | " + ToUtf8(piece.text);
        out += std::to_string(i) + " step " + std::to_string(e.step) + " kind " + std::to_string(int(e.kind)) + " what " + std::to_string(int(e.what)) + " pictures " + std::to_string(pictures) + words + "\n";
    }
    return out;
}

std::string Panel::ToResults() {
    Parts& p = *parts_;
    if (p.battle < 0) return "";
    const Entry& e = p.At(p.battle);
    const std::string words = e.words + ", " + std::to_string(e.results);
    p.Run({Command::kToResults});
    return words;
}

void Panel::EnterBattle(int how) {
    Parts& p = *parts_;
    const int i = p.ComingBattle();
    if (i < 0) return;
    if (how == 0) return p.Run({Command::kIntoBattle});
    if (how == 1) return p.GoInto(i);  // the row's sword button
    p.enter = i;                       // two clicks
    dirty_ = true;
}

void Player::Watch(const std::string& file) {
    app_.platform.shown = nullptr;
    if (file.empty()) return;
    const std::shared_ptr<std::FILE> out(std::fopen(file.c_str(), "w"), [](std::FILE* f) { if (f) std::fclose(f); });
    if (!out) return;
    app_.platform.shown = [this, out, v = View{}, way = 0, selected = -1]() mutable {
        const h3::ui::Bitmap16* const board = app_.platform.Board();  // what is presented, not what the game has drawn meanwhile
        const h3::ui::Bitmap16& screen = board ? *board : app_.platform.Buffer();
        constexpr int kEvery = 5;
        int seen = 0, black = 0;
        uint32_t sum = 0, side = 0;  // side: the lists and the small map; the window under them has the new day's sunrise, a picture after another
        const int panels = app_.platform.Width() - h3::ui::ScreenLayout::kPanelsW;
        constexpr int kPanelsEnd = 389;  // where the window under them begins; on a higher screen lower
        for (int y = 0; y < screen.Height(); y += kEvery)
            for (int x = 0; x < screen.Width(); x += kEvery) {
                const uint32_t c = screen.PixelRgb(x, y);
                constexpr uint32_t kMix = 16777619;
                ++seen, black += c == 0, sum = (sum ^ c) * kMix;
                if (x >= panels && y < kPanelsEnd) side = (side ^ c) * kMix;
            }
        // Under the plate of a long way stands the picture of the place that was left, wherever the game is meanwhile.
        if (!hold_) way = int(app_.viewer.way.size());
        if (!hold_ && app_.viewer.view) app_.viewer.view(v.x, v.y, v.z);
        if (const int player = app_.state.currentPlayer; !hold_) selected = player >= 0 ? app_.state.game.players[size_t(player)].currentHero : -1;
        constexpr int kPercent = 100;
        std::fprintf(out.get(), "%u step %d%s view %d %d %d way %d selected %d black %d side %08x sum %08x %s\n", unsigned(timeGetTime()), StepNow(), playing_ ? " goes" : "", v.x, v.y, v.z, way, selected,
                     black * kPercent / std::max(1, seen), side, sum, app_.platform.PointerText().c_str());
        std::fflush(out.get());
    };
}

// date N, bar, start, key: a day by the calendar, its beginning by the bar and by the button, the next by the key.
// walk next|back: one row on or back by its button; click: the marked row; row N: the row of that entry; day N: by the day's arrows; in 0, in 1, in 2: into
// the marked row's battle by the wide button, the row's own, two clicks. "walked" tells what came of it once it stands.
bool Player::Walk(const std::string& how) {
    const int way = how == "next" ? 1 : how == "back" ? -1 : 0;
    const Panel::Place at = panel_->Standing(way);
    if (way && (at.next < 0 || (at.row == walkedFrom_ && at.next == walkedNext_))) return false;  // the end, or the press before led nowhere
    walkedFrom_ = at.row, walkedNext_ = at.next;
    app_.Log("replay: walk " + how + " from " + std::to_string(at.row) + " to " + std::to_string(at.next) + " battle " + std::to_string(at.battle) + " step " + std::to_string(StepNow()) + " at " + std::to_string(timeGetTime()));
    const size_t space = how.find(' ');
    const int number = space == std::string::npos ? 0 : std::atoi(how.c_str() + space);
    if (way) panel_->Step(way);
    else if (how == "click" && at.row >= 0) panel_->Choose(at.row);
    else if (how.rfind("row ", 0) == 0) panel_->Choose(number);
    else if (how.rfind("day ", 0) == 0) panel_->StepDay(number);
    else if (how.rfind("date ", 0) == 0 || how == "bar" || how == "start" || how == "key") panel_->ToDay(how);
    else if (how.rfind("in", 0) == 0) panel_->EnterBattle(number);
    else if (how.rfind("round ", 0) == 0) panel_->StepRound(number);
    else if (how.rfind("part ", 0) == 0) panel_->PressPart(number);
    return true;
}

// quick <ms> <spot>...: pressed one after another so many ms apart, whatever the play does meanwhile; then where it came to and whether it goes on. A spot:
// r<entry> its row, d<entry> the door of its battle, f<entry> its flag, b<percent> the bar, k<key>; c<answer> the window's cross, x<answer> the panel's, the question answered so ("yes", "no", a key). The same spot again: the second press of a double click.
bool Player::Quick() {
    constexpr const char* kWord = "quick ";
    constexpr uint32_t kSettled = 400;  // ms after the last
    if (commands_[commandAt_].rfind(kWord, 0) != 0) return false;
    if (commandUntil_ && int32_t(timeGetTime() - commandUntil_) < 0) return true;
    static uint32_t next = 0;
    static size_t pressed = 0;
    if (!pressed && hold_) return true;
    std::istringstream in(commands_[commandAt_].substr(std::char_traits<char>::length(kWord)));
    uint32_t apart = 0;
    in >> apart;
    std::vector<std::string> spots;
    for (std::string s; in >> s;) spots.push_back(s);
    const uint32_t now = timeGetTime();
    if (pressed && int32_t(now - next) < 0) return true;
    if (pressed < spots.size()) {
        const bool again = pressed && spots[pressed] == spots[pressed - 1] && (pressed & 1);
        next = now + (pressed + 1 == spots.size() ? kSettled : apart);
        const std::string what = panel_->PressQuick(spots[pressed++], again);
        app_.Log("replay: quick press " + what + (again ? " again" : "") + " at " + std::to_string(now));
        return true;
    }
    if (hold_ || child_ || leaveGame_ || panel_->Awaits()) return next = now + kSettled, true;
    pressed = 0, commandUntil_ = 0;
    app_.Log("replay: quick " + commands_[commandAt_++] + ": " + (playing_ ? "goes" : "stands"));
    WalkedTo();
    if (playing_) Pause();
    return true;
}

void Player::SayWay(const std::string& how) const {
    const int current = Current();
    if (current < 0) return;
    const Entry& e = entries_[size_t(current)];
    if (WhereItWaits(app_, battleWindows_).kind == 'W' && !app_.battle && e.hero >= 0 && !e.turn && app_.state.game.players[size_t(app_.state.currentPlayer)].human) {  // a window over the map, no computer's turn: who is selected, is he in the view
        const int32_t chosen = app_.state.game.players[size_t(app_.state.currentPlayer)].currentHero;
        const h3::ui::ScreenLayout& l = h3::ui::Layout();
        View v;
        const bool seen = app_.viewer.view && app_.viewer.view(v.x, v.y, v.z);
        const auto& h = app_.state.game.heroes[size_t(e.hero)];
        const bool in = seen && h.z == v.z && h.x >= v.x && h.y >= v.y && h.x < v.x + l.viewW && h.y < v.y + l.viewH;
        app_.Log("replay: window " + how + " row " + std::to_string(current) + " kind " + std::to_string(int(e.kind)) + " what " + std::to_string(int(e.what)) + " step " + std::to_string(StepNow()) + " hero " +
                 std::to_string(e.hero) + " foe " + std::to_string(e.foe) + " selected " + std::to_string(chosen) + " inview " + std::to_string(int(in)));
    }
    if (!AtMap()) return;
    const Entry* thing = e.turn || e.hero < 0 ? nullptr : ThingOf(size_t(current));
    if (thing && thing->kind == Entry::kBattle && thing->side != 0) thing = nullptr;  // he is attacked
    const std::optional<Entry::Cell> to = thing ? TargetOf(*thing, e) : std::nullopt;
    const auto text = [](const auto& c) { return std::to_string(c.x) + "," + std::to_string(c.y) + "," + std::to_string(c.z); };
    const auto& way = app_.viewer.way;
    const auto selected = [](const h3::play::GameState& game) {
        const auto& p = game.game.players[size_t(game.currentPlayer)];
        return std::to_string(p.currentHero) + "/" + std::to_string(p.currentHero < 0 ? int(p.currentTown) : -1);
    };
    const auto* const h = e.hero >= 0 && size_t(e.hero) < app_.state.game.heroes.size() ? &app_.state.game.heroes[size_t(e.hero)] : nullptr;
    constexpr size_t kTwo = 2;  // steps from him
    std::string middle = "none";  // the hero in the middle of the view
    if (View v; app_.viewer.view && app_.viewer.view(v.x, v.y, v.z))
        for (size_t i = 0; i < app_.state.game.heroes.size(); ++i)
            if (const auto& o = app_.state.game.heroes[i]; o.owner == app_.state.currentPlayer && o.x == v.x + h3::ui::Layout().viewCX && o.y == v.y + h3::ui::Layout().viewCY && o.z == v.z) middle = std::to_string(i);
    app_.Log("replay: way " + how + " row " + std::to_string(current) + " kind " + std::to_string(int(e.kind)) + " thing " + std::to_string(thing ? int(thing->kind) : -1) + " what " +
             std::to_string(thing ? int(thing->what) : -1) + " step " + std::to_string(StepNow()) + " walk " + (e.way.empty() ? "none" : text(e.way.back())) + " shown " + (way.empty() ? "none" : text(way.back())) + " target " + (to ? text(*to) : "none") + " hero " + std::to_string(e.hero) + " at " + (h ? text(*h) : "none") + " two " + (way.size() < kTwo ? "none" : text(way[std::min(kTwo, way.size() - 1)])) +
             " dest " + (h ? std::to_string(h->destX) + "," + std::to_string(h->destY) + "," + std::to_string(h->destZ) : "none") + " selected " + selected(app_.state) + " recorded " + (trial_ ? selected(RecordedGame()) : "none") + " town " + std::to_string(e.town) + " middle " + middle);
}

void Player::WalkedTo() const {
    const Panel::Place at = panel_->Standing(0);
    app_.Log("replay: walked to " + std::to_string(at.row) + " battle " + std::to_string(at.inBattle) + " step " + std::to_string(StepNow()) + " day " + std::to_string(at.day) + " number " + std::to_string(at.number) + " of " + std::to_string(at.of) + " top " + std::to_string(at.top) + " place " + WhereItWaits(app_, battleWindows_).Text() + " trouble " +
             std::to_string(int(trouble_)) + " altered " + std::to_string(Altered()) + " list " + std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.w) + " " + std::to_string(at.h));
    SayWay("shown");
}

}  // namespace app::replay
