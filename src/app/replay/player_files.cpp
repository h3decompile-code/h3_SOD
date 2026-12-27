// What the viewer keeps beside a recording: viewer\index.txt (what happened, in words, and where a play can start
// from), the checkpoints it made itself, comments.txt (a playtest's, for the agent to read). And the tests' commands.
// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
#include <psapi.h>
// clang-format on

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "app/app.h"
#include "app/av.h"
#include "app/control/access.h"
#include "app/replay/next_copy.h"
#include "app/replay/packing.h"
#include "app/replay/panel.h"
#include "app/replay/player.h"
#include "app/replay/text_code.h"
#include "h3/combat/battle.h"
#include "app/replay/watcher.h"
#include "h3/content/text.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_game.h"
#include "h3/ui/combat/combat_window.h"

namespace app::replay {

namespace fs = std::filesystem;
using h3::content::CoreGameText;

namespace {

constexpr const char* kIndexFile = "index.txt";
constexpr const char* kOlderFile = "index_older.txt";  // another build's, until this one's is whole
constexpr const char* kIndexerFile = "indexer.txt";  // the process that makes it
constexpr const char* kCommentsFile = "comments.txt";
constexpr int kCheckpointEvery = 25;  // steps between two checkpoints of one day

std::string ReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return {};
    std::string text(size_t(f.tellg()), '\0');
    f.seekg(0);
    f.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(f.gcount()));
    return text;
}

std::string HexOf(uint32_t v) {
    char s[16];
    std::snprintf(s, sizeof s, "%08x", unsigned(v));
    return s;
}

// A field of a tab-separated line.
std::string Field(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

}  // namespace

std::string ToUtf8(const std::string& game) {
    const UINT page = h3::content::Texts().GameLanguage() == h3::content::kRussian ? 1251 : 1252;
    const int n = MultiByteToWideChar(page, 0, game.data(), int(game.size()), nullptr, 0);
    std::wstring wide(size_t(n), L'\0');
    MultiByteToWideChar(page, 0, game.data(), int(game.size()), wide.data(), n);
    const int m = WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(m), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, out.data(), m, nullptr, nullptr);
    return out;
}

std::string FromUtf8(const std::string& utf8) {
    return h3::content::ToGameCodepage(utf8, h3::content::Texts().GameLanguage());
}

// --- the index ---

std::string Player::IndexPath() const { return ViewerFolder() + "\\" + kIndexFile; }

// As much as is written, as far as the way is the same; one of another build is shown until this build's own has come as far.
// True: nothing of the way is missing.
bool Player::ReadIndex() {
    IndexFile index;
    const auto fits = [&](const std::string& file) {
        return index.Read(ReadText(file)) && index.language == h3::content::Texts().Language();
    };
    const auto isOlder = [&] { return index.build != ThisBuild(); };
    const std::string older = ViewerFolder() + "\\" + kOlderFile;
    std::error_code ec;
    const auto take = [&] {
        const int common = index.Common(wayHashes_);
        const bool whole = common == total_ && (index.Reached(total_) || (!index.stopped.empty() && index.way.size() == wayHashes_.size()));
        const bool stopped = whole && !index.stopped.empty() && !index.Reached(total_);
        if (!stopped) index.CutTo(common);
        std::vector<Entry> entries;
        std::vector<Checkpoint> kept;
        for (IndexLine& l : index.lines) {
            indexedStep_ = isOlder() ? 0 : l.at;
            if (l.kind == IndexLine::kEntry) {
                Tell(entries, l.entry);
            } else if (const std::string file = ViewerFolder() + "\\" + l.file; !l.file.empty() && !isOlder() && l.at < total_ && fs::exists(file, ec)) {
                kept.push_back({l.at, 0, file});
            }
        }
        for (const Checkpoint& mine : kept_)
            if (std::none_of(kept.begin(), kept.end(), [&](const Checkpoint& c) { return c.step == mine.step; })) kept.push_back(mine);
        kept_ = std::move(kept);
        if (entries.empty() && !whole) return false;
        const int last = whole && !stopped ? INT_MAX : entries.empty() ? -1 : entries.back().Order();
        if (isOlder()) olderTo_ = last;
        else if (whole) olderTo_ = -1;
        indexTo_ = std::max(last, olderTo_);
        // What was seen here after that stays.
        for (Entry& e : entries_)
            if (e.Order() > last) entries.push_back(std::move(e));
        entries_ = std::move(entries);
        ++changes_;
        return whole && !isOlder();
    };
    if (entries_.empty() && fits(older)) take();
    return fits(IndexPath()) && (!isOlder() || entries_.empty()) && take();
}

// The last place of the same way that the watcher can go on from, and what was told up to it.
void Player::TakeIndex() {
    if (!index_.Read(ReadText(IndexPath())) || index_.build != ThisBuild() || index_.language != h3::content::Texts().Language()) index_ = {};
    const int common = index_.Common(wayHashes_);
    indexReady_ = common == total_ && index_.Reached(total_);
    if (indexReady_) return;
    std::error_code ec;
    for (const IndexLine& l : index_.lines)
        if (l.kind == IndexLine::kPlace && !l.file.empty() && l.at <= common && l.at < total_ && fs::exists(ViewerFolder() + "\\" + l.file, ec))
            kept_.push_back({l.at, 0, ViewerFolder() + "\\" + l.file});
    const std::vector<Checkpoint> all = Checkpoints();
    for (size_t i = index_.lines.size(); i-- > 0;) {
        const IndexLine& l = index_.lines[i];
        if (l.kind != IndexLine::kPlace || l.memory.empty() || l.at > common || l.at >= total_) continue;
        const auto there = std::find_if(all.rbegin(), all.rend(), [&](const Checkpoint& c) { return c.step == l.at && !c.turn; });
        if (there == all.rend()) continue;
        start_ = *there, memory_ = l.memory;
        return;
    }
}

// The game is loaded at start_: what was told after that place is told again.
void Player::BeginIndex() {
    if (!options_.indexOnly || remake_) return;
    if (indexReady_) return void(app_.platform.quit = true);  // made for a longer way already
    memory_.clear();
    std::vector<IndexLine>& lines = index_.lines;
    const auto place = std::find_if(lines.rbegin(), lines.rend(), [&](const IndexLine& l) {
        return l.kind == IndexLine::kPlace && l.at == start_.step && !l.memory.empty() && !start_.turn;
    });
    if (place != lines.rend()) {
        memory_ = place->memory;
        lines.erase(place.base(), lines.end());
    } else {
        index_.done = false;
        index_.CutTo(start_.step);
    }
    index_.done = false, index_.stopped.clear();
    index_.build = ThisBuild(), index_.language = h3::content::Texts().Language(), index_.way = wayHashes_;
    entries_.clear(), kept_.clear();
    std::error_code ec;
    fs::create_directories(ViewerFolder(), ec);
    for (const IndexLine& l : lines)
        if (l.kind == IndexLine::kEntry) Tell(entries_, l.entry);
        else if (!l.file.empty()) kept_.push_back({l.at, 0, ViewerFolder() + "\\" + l.file});
    ++changes_;
    checkpointDay_ = 0;
    indexOut_.reset();
    IndexFile was;
    if (was.Read(ReadText(IndexPath())) && was.build != ThisBuild()) fs::rename(IndexPath(), ViewerFolder() + "\\" + kOlderFile, ec);
    const std::string fresh = IndexPath() + ".new";
    std::ofstream(fresh, std::ios::binary) << index_.Text();
    // The viewer may be reading it.
    constexpr int kTries = 50;
    for (int i = 0; i < kTries; ++i) {
        fs::rename(fresh, IndexPath(), ec);
        if (!ec) break;
        Sleep(kTries);
    }
    if (ec) app_.Log("replay: cannot write " + IndexPath());
    app_.Log("replay: the list goes on from step " + std::to_string(start_.step) + " of " + std::to_string(total_));
    indexOut_ = std::make_unique<std::ofstream>(ec ? fresh : IndexPath(), std::ios::binary | std::ios::app);
}

void Player::AddToIndex(IndexLine l) {
    *indexOut_ << IndexFile::Line(l) << std::flush;
    index_.lines.push_back(std::move(l));
}

void Player::EndIndex(const std::string& stopped) {
    if (!indexOut_) return;
    *indexOut_ << IndexFile::End(Field(stopped));
    indexOut_.reset();
    // What no index needs any more. A viewer that was opened a while ago may still go back by one of them.
    constexpr auto kOld = std::chrono::hours(24);
    std::error_code ec;
    fs::remove(ViewerFolder() + "\\" + kOlderFile, ec);
    for (const auto& f : fs::directory_iterator(ViewerFolder(), ec)) {
        const std::string name = f.path().filename().string();
        const bool known = std::any_of(index_.lines.begin(), index_.lines.end(), [&](const IndexLine& l) { return l.file == name; });
        if (f.path().extension() == ".sav" && !known && fs::file_time_type::clock::now() - f.last_write_time(ec) > kOld) fs::remove(f.path(), ec);
    }
}

// Another copy plays the whole recording ahead, hidden and at Idle priority: the list and the jumps are then complete.
void Player::StartIndexing() {
    const std::string mark = ViewerFolder() + "\\" + kIndexerFile;
    // A copy this one took over from may have started it already.
    indexer_ = OpenSelf(uint32_t(std::strtoul(ReadText(mark).c_str(), nullptr, 10)));
    if (indexer_) return;
    ownIndexer_ = true;
    std::vector<std::string> args = BaseArguments();
    for (const char* a : {"--hidden", "--nosound", "--replay-index"}) args.push_back(a);
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--log") args[i + 1] = options_.log + ".index";
    indexer_ = RunSelf(args, true);
    if (!indexer_) return app_.Log("replay: the index is not made");
    std::error_code ec;
    fs::create_directories(ViewerFolder(), ec);
    std::ofstream(mark, std::ios::binary) << ProcessNumber(indexer_);
}

// --- the checkpoints ---

// The state as it stands, as a saved game: written past App::WriteSavedGame, which would put the hero on the map down
// first.
void Player::KeepCheckpoint(int step, bool always) {
    const std::vector<Checkpoint> all = Checkpoints();
    int last = -kCheckpointEvery;
    const auto keep = [&](const std::string& file) {
        if (indexOut_) AddToIndex({step, IndexLine::kPlace, {}, file, watcher_->Memory()});
    };
    for (const Checkpoint& c : all) {
        if (c.step == step) return c.turn ? void() : keep("");  // a state of the recording
        if (c.step < step) last = std::max(last, c.step);
    }
    const int day = Now().day;
    if (!always && step - last < kCheckpointEvery && day == checkpointDay_) return;
    checkpointDay_ = day;
    std::error_code ec;
    fs::create_directories(ViewerFolder(), ec);
    const std::string file = ViewerFolder() + "\\step_" + std::to_string(step) + "_" + HexOf(step ? wayHashes_[size_t(step) - 1] : 0) + ".sav";
    const uint32_t rng = app_.state.game.rng.State();
    h3::res::GzWriter gz;
    if (!gz.Open(file, "wb1+")) return;
    h3::save::GzSaveFile f(gz);
    const int r = h3::play::SaveFromState(app_.state, f);
    if (r == 0) {
        const std::vector<uint8_t> tail = app_.SaveTailToWrite(false);
        if (!tail.empty()) f.Write(tail.data(), int32_t(tail.size()));
    }
    gz.Close();
    app_.state.game.rng.Seed(rng);
    if (r == 0)
        kept_.push_back({step, 0, file}), keep(fs::path(file).filename().string());
    else
        fs::remove(file, ec);
}

// --- the comments ---

// "== step 24 | seg_0001.txt, line 61 | day 1 | B2 0 0 1", "action: ...", "comment: ..."
void Player::ReadComments() {
    if (store_) {
        comments_.clear();
        const std::vector<app::replay::Comment> all = store_->Comments();
        int step = 0;
        for (const Segment& s : line_)
            for (const Step& st : s.steps) {
                for (const app::replay::Comment& c : all)
                    if (c.block == st.block && c.step == st.inBlock) comments_.push_back({step, c.text});
                ++step;
            }
        return;
    }
    std::istringstream in(ReadText((fs::path(options_.folder) / kCommentsFile).string()));
    int step = -1;
    constexpr const char* kStep = "== step ";
    constexpr const char* kText = "comment: ";
    comments_.clear();
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind(kStep, 0) == 0) {
            step = std::atoi(line.c_str() + std::char_traits<char>::length(kStep)) - 1;
            const bool attempt = line.find("| attempt ") != std::string::npos;
            const bool ours = options_.attempt < 0
                                  ? !attempt
                                  : line.find("| attempt " + std::to_string(options_.attempt + 1) + " ") !=
                                        std::string::npos;
            if (!ours) step = -1;
        } else if (step >= 0 && line.rfind(kText, 0) == 0) {
            comments_.push_back({step, line.substr(std::char_traits<char>::length(kText))});
        }
    }
}

void Player::SetComment(int step, const std::string& text) {
    comments_.erase(
        std::remove_if(comments_.begin(), comments_.end(), [&](const Comment& c) { return c.step == step; }),
        comments_.end());
    if (!text.empty()) comments_.push_back({step, Field(text)});
    ++changes_;
    std::sort(comments_.begin(), comments_.end(), [](const Comment& a, const Comment& b) { return a.step < b.step; });
    store_ ? KeepComment(step, text) : WriteComments();
    if (panel_) panel_->Touch();
}

// Into the recording's file: another program that reads it stays as it is.
void Player::KeepComment(int step, const std::string& text) {
    for (const Segment& s : line_) {
        if (step >= int(s.steps.size())) {
            step -= int(s.steps.size());
            continue;
        }
        const Step& st = s.steps[size_t(step)];
        Store file;
        if (!file.Open(options_.folder, true) || !file.AppendComment({st.block, st.inBlock, "", text}))
            app_.Log("replay: the comment is not kept: " + file.Error());
        return;
    }
}

void Player::WriteComments() const {
    const std::string path = (fs::path(options_.folder) / kCommentsFile).string();
    // The other lines' comments (an attempt's, the main line's) stay as they are.
    std::string others;
    {
        std::istringstream in(ReadText(path));
        bool keep = false;
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("== ", 0) == 0) {
                const bool attempt = line.find("| attempt ") != std::string::npos;
                keep = options_.attempt < 0
                           ? attempt
                           : line.find("| attempt " + std::to_string(options_.attempt + 1) + " ") == std::string::npos;
            }
            if (keep) others += line + "\n";
        }
    }
    std::ofstream f(path, std::ios::binary);
    f << "# The viewer's comments on this recording, by the replay viewer (UTF-8). A step's number counts the inputs "
         "from 1.\n"
      << others;
    for (const Comment& c : comments_) {
        int segment = 0, step = c.step;
        while (segment + 1 < int(line_.size()) && step >= int(line_[size_t(segment)].steps.size()))
            step -= int(line_[size_t(segment)].steps.size()), ++segment;
        const Segment& s = line_[size_t(segment)];
        const Entry* about = nullptr;
        for (const Entry& e : entries_)
            // The first of the step: what was ordered, not what came of it.
            if (e.step <= c.step && (!about || e.step > about->step) && e.kind != Entry::kPlan &&
                e.kind != Entry::kDay && e.kind != Entry::kRound)
                about = &e;
        f << "== step " << c.step + 1;
        if (step < int(s.steps.size()))
            f << " | " << s.file << ", line " << s.steps[size_t(step)].line << " | at " << s.steps[size_t(step)].place;
        if (options_.attempt >= 0) f << " | attempt " << options_.attempt + 1 << " ";
        if (about) f << " | day " << about->day << "\naction: " << about->text;
        f << "\ncomment: " << c.text << "\n";
    }
}

// --- the tests' commands ---

// The window changed as by the player's hand: alt-enter | full | window | max | restore | size W H (by its edges, the whole window).
static void WindowAs(Platform& p, const std::string& how) {
    const HWND h = static_cast<HWND>(p.TopWindow());
    int w = 0, height = 0;
    if (how == "alt-enter") {
        p.Receive(WM_SYSKEYDOWN, VK_RETURN, long(1 | (1 << 29)));
    } else if (how == "full" || how == "window") {
        p.SetFullscreen(how == "full");
    } else if (std::sscanf(how.c_str(), "size %d %d", &w, &height) == 2) {
        if (p.Fullscreen()) return;  // no edges
        if (IsZoomed(h)) ShowWindow(h, SW_RESTORE);  // the edges are not to be had before
        SendMessageA(h, WM_ENTERSIZEMOVE, 0, 0);
        SetWindowPos(h, nullptr, 0, 0, w, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageA(h, WM_EXITSIZEMOVE, 0, 0);
    } else {
        p.Maximize(how == "max");
    }
}

void Player::Told(const std::string& what) const {
    if (tellSteps_) app_.Log("replay: at step " + std::to_string(StepNow() + 1) + ": " + what);
}

void Player::PressKey(int key) {
    const long lp = long(1 | (MapVirtualKeyA(unsigned(key), MAPVK_VK_TO_VSC) << 16));
    app_.platform.Receive(WM_KEYDOWN, uintptr_t(key), lp);
    app_.platform.Receive(WM_KEYUP, uintptr_t(key), long(unsigned(lp) | kKeyReleased));
}

void Player::RunCommands() {
    if (commandAt_ >= commands_.size() || !shownOnce_) return;
    if (scouting_ != Scout::kNone) return CommandDue() ? ScoutBack() : void();  // as the viewer's hand
    constexpr const char* kPlate = "plate ";  // the picture while it rewinds; "plate-stop" presses its button
    if (commands_[commandAt_].rfind("plate", 0) == 0) {
        if (!Rewinding() && options_.replaces) ++commandAt_;  // the copy that rewound has done it
        if (!Rewinding() || (child_ && !childStep_)) return;
        const std::string c = commands_[commandAt_++];
        if (c.rfind(kPlate, 0) != 0) return StopHere();
        const std::string file = c.substr(std::char_traits<char>::length(kPlate));
        child_ ? panel_->Draw() : panel_->DrawPlateNow();
        app_.platform.Refresh();
        app_.Log("shot " + file + (app_.platform.SaveBmp(file) ? "" : " (failed)"));
        return;
    }
    if (Quick()) return;
    constexpr const char* kMeanwhile = "meanwhile ";  // the window changed while the next copy is on its way, which finds it done
    if (commands_[commandAt_].rfind(kMeanwhile, 0) == 0) {
        const std::string how = commands_[commandAt_++].substr(std::char_traits<char>::length(kMeanwhile));
        if (child_) WindowAs(app_.platform, how);
        return;
    }
    if (child_ || (hold_ && !playing_ && commands_[commandAt_].rfind("say ", 0) != 0)) return;  // the picture first; "say": the state as it was reached, before the pause does anything
    if (commandUntil_ && int32_t(timeGetTime() - commandUntil_) < 0) return;
    if ((monkeyLeft_ && trial_) || app_.platform.MeasuresPointer()) return;
    if (!playing_ && !alongStays_) along_ = false;
    if (!commandUntil_ && playing_ && !along_ && !asking_) return;  // each waits for the stop
    commandUntil_ = 0;
    handAt_ = timeGetTime();
    std::istringstream in(commands_[commandAt_++]);
    std::string what, rest;
    in >> what;
    std::getline(in >> std::ws, rest);
    const auto number = [&] { return std::atoi(rest.c_str()); };
    if (what == "lag") {  // the mouse moves about for so long, or moves and rests (ms): how long the pointer waits goes to the log
        PointerLag::Way way;
        std::istringstream(rest) >> way.ms >> way.moves >> way.rests >> way.left >> way.right;
        app_.platform.MeasurePointer(way);
    } else if (what == "wait") {
        commandUntil_ = timeGetTime() + uint32_t(number());
    } else if (what == "play") {
        Play();
    } else if (what == "start") {  // played while the next commands run
        Play();
        commandUntil_ = timeGetTime();
    } else if (what == "along") {  // the same for all of them until "pause" or a stop; "along stay": a stop does not end it
        Play();
        along_ = true;
        alongStays_ = rest == "stay";
    } else if (what == "pause") {
        along_ = alongStays_ = false;
        Pause();
    } else if (what == "until") {
        constexpr const char* kGoals[] = {"end", "action", "round", "battle", "turn", "day"};
        for (int i = 0; i < int(std::size(kGoals)); ++i)
            if (rest == kGoals[i]) RunTo(Until(i));
    } else if (what == "jump") {
        // jump <step> [<turn> <part> [in]]: the last two of a battle in another player's turn; "in": into it, not before it
        std::istringstream place(rest);
        int step = 1, turn = 0, part = 0;
        std::string how;
        place >> step >> turn >> part >> how;
        JumpTo(EntryPlace{step - 1, turn, part}, false, how == "in");
    } else if (what == "entry") {  // as a click on its row
        const int i = number();
        if (i >= 0 && size_t(i) < entries_.size()) JumpTo(PlaceOf(entries_, i), false);
    } else if (what == "boxes") {  // the same of the box under the list
        std::ofstream(rest, std::ios::binary) << panel_->Boxes();
    } else if (what == "results") {  // the button "to the end of the battle"; "windows": which are open then, the last on top
        app_.Log("replay: to the results of: " + panel_->ToResults());
    } else if (what == "windows") {
        if (hold_) return void(--commandAt_);
        std::string windows;
        for (const h3::ui::Window* w = app_.wm ? app_.wm->headWindow : nullptr; w; w = w->nextWindow) windows += std::string(" ") + typeid(*w).name();
        if (asking_) windows += " the question";
        app_.Log("replay: windows " + rest + " step " + std::to_string(StepNow()) + ":" + windows);
    } else if (what == "entries") {  // the list's things into a file, each with its place
        std::ofstream f(rest);
        for (int i = 0; i < int(entries_.size()); ++i) {
            const Entry& e = entries_[size_t(i)];
            const EntryPlace at = PlaceOf(entries_, i);
            f << i << " " << int(e.kind) << " " << e.day << " " << BattleOf(entries_, i) << " " << e.player << " " << e.round << " " << e.part << " " << at.step << " " << at.turn << " "
              << at.part << " " << at.action << "\n";
        }
    } else if (what == "way") {  // where it leads, and where it is to
        if (NotYetAtRest()) return void(--commandAt_);
        SayWay(rest);
    } else if (what == "sums") {
        sums_ = number() != 0;
    } else if (what == "fight") {
        SayAction(rest);
    } else if (what == "speed") {
        SetSpeed(number());
    } else if (what == "reveal") {
        SetReveal(number() != 0);
    } else if (what == "compact") {
        SetCompact(number() != 0);
    } else if (what == "comment") {
        SetComment(StepNow(), rest);
    } else if (what == "playon") {
        std::string why;
        app_.Log(std::string("replay: play on: ") + (PlayOn(why) ? "yes" : "no, " + why));
    } else if (what == "click" || what == "press" || what == "twice") {  // on the panel: the board's pixel
        int x = 0, y = 0;
        std::istringstream(rest) >> x >> y;
        panel_->ClickAt(x, y, what == "twice");
    } else if (what == "right" || what == "mouse") {
        int x = 0, y = 0;
        std::istringstream(rest) >> x >> y;
        what == "right" ? panel_->RightAt(x, y) : panel_->MoveTo(x, y);
    } else if (what == "release") {  // the right button
        panel_->ReleaseRight();
    } else if (what == "key") {
        PressKey(int(std::strtol(rest.c_str(), nullptr, 0)));
    } else if (what == "close") {  // the window's cross, Alt+F4; "close yes|no|<key> [picture]" answers the question too
        std::string how, picture;
        std::istringstream(rest) >> how >> picture;
        Answer(how, picture);
        app_.platform.Receive(WM_CLOSE, 0, 0);
    } else if (what == "answer") {  // yes|no|<key>: the question, if one is asked now
        if (asking_) Answer(rest, "");
    } else if (what == "focus") {  // another program comes to the front, or this one again
        app_.platform.Receive(WM_ACTIVATEAPP, uintptr_t(number()), 0);
    } else if (what == "held") {  // the modifier keys held from here on, as MK_ bits: 1 Shift, 4 Ctrl
        app_.platform.heldByScript = number();
    } else if (what == "drag") {  // the left button from one place to another
        int x = 0, y = 0, tx = 0, ty = 0;
        std::istringstream(rest) >> x >> y >> tx >> ty;
        constexpr int kParts = 8;
        const auto at = [&](unsigned msg, int px, int py) {
            int cx = 0, cy = 0;
            app_.platform.ShownToClient(px, py, cx, cy);
            app_.platform.Receive(msg, msg == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(cx, cy));
        };
        panel_->MoveTo(x, y);
        at(WM_LBUTTONDOWN, x, y);
        for (int i = 1; i <= kParts; ++i) at(WM_MOUSEMOVE, x + (tx - x) * i / kParts, y + (ty - y) * i / kParts);
        at(WM_LBUTTONUP, tx, ty);
    } else if (what == "view") {  // where the map's view is and which pointer is shown
        int x = 0, y = 0, z = 0;
        const bool has = app_.viewer.view && app_.viewer.view(x, y, z);
        app_.Log("replay: view " + rest + " " + (has ? std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z) : "none") + " pointer " +
                 std::to_string(app_.pointerSet) + ":" + std::to_string(app_.pointerFrame) + (app_.platform.SystemCursor() ? " of Windows" : " drawn"));
    } else if (what == "alt") {  // Alt with a key, as Alt+Tab leaves it: the key's release may go to another program
        const long lp = long(1 | (MapVirtualKeyA(VK_MENU, MAPVK_VK_TO_VSC) << 16) | (1 << 29));
        app_.platform.Receive(WM_SYSKEYDOWN, VK_MENU, lp);
    } else if (what == "text") {
        for (const char c : FromUtf8(rest)) panel_->Message(WM_CHAR, uint8_t(c), 0);
    } else if (what == "shot") {
        panel_->Draw();
        app_.platform.Refresh();
        app_.Log("shot " + rest + (app_.platform.SaveBmp(rest) ? "" : " (failed)"));
    } else if (what == "times") {  // when each step's place was reached, into the log
        tellSteps_ = true;
    } else if (what == "frames") {  // every picture shown from here on into <rest>NNN.bmp; without a name no more
        app_.platform.shown = nullptr;
        if (!rest.empty())
            app_.platform.shown = [this, rest, count = 0]() mutable {
                constexpr int kMost = 200;
                char number[16];
                std::snprintf(number, sizeof number, "%03d.bmp", count);
                if (count++ < kMost) app_.platform.SaveBmp(rest + number);
            };
    } else if (what == "watch") {  // every picture shown, a line each, into that file; without a name no more
        Watch(rest);
    } else if (what == "settled") {  // a while after the last command, nothing having come from outside: is all shown?
        constexpr uint32_t kSoon = 100;  // ms
        static uint32_t since = 0;
        if (!since) return since = std::max(1u, unsigned(timeGetTime())), void(--commandAt_);
        if (timeGetTime() - since < kSoon) return void(--commandAt_);
        since = 0;
        std::string why;
        const bool all = app_.platform.Settled(why);
        if (!all && rest.find(".bmp") != std::string::npos) app_.platform.SaveBmp(rest);  // what it should have been
        app_.Log("settled " + rest + (all ? ": yes" : ": NO,") + why);
    } else if (what == "settling") {  // from here on "settled" has what to compare
        app_.platform.sumsShown = true;
        app_.platform.Refresh();
    } else if (what == "walk-all") {  // row by row to the end of the list, that way
        constexpr uint32_t kStands = 250;  // ms at each
        if (hold_ || (walkedFrom_ >= 0 && NotYetAtRest())) return void(--commandAt_);
        if (walkedFrom_ >= 0) WalkedTo();
        if (Walk(rest)) return --commandAt_, commandUntil_ = timeGetTime() + kStands, void();
        walkedFrom_ = -1;
    } else if (what == "walk") {
        walkedFrom_ = -1;
        Walk(rest);
        walkedFrom_ = -1;
    } else if (what == "walked") {
        if (hold_ || NotYetAtRest()) return void(--commandAt_);
        WalkedTo();
    } else if (what == "monkey") {  // so many random inputs in a trial, by that seed; the next command after them
        unsigned seed = 1;
        std::istringstream(rest) >> monkeyLeft_ >> seed;
        monkey_.seed(seed);
    } else if (what == "winshot") {  // what the window shows, and how it stands; before the pause becomes a live game (CanTry)
        // Once all is shown: what comes next (ShowComing) is found in one round of the wait and drawn in the one after.
        constexpr int kRounds = 3;
        static int rounds = 0;
        if (++rounds < kRounds || ((app_.viewer.redrawMap || app_.SurfaceOutdated()) && AtMap())) return void(--commandAt_);
        rounds = 0;
        panel_->Draw();
        app_.platform.Refresh();
        const bool saved = app_.platform.SaveShown(rest);
        const std::string stands = app_.platform.WindowText();
        app_.Log("winshot " + rest + (saved ? ": " : " (failed): ") + stands);
        std::ofstream(rest + ".txt", std::ios::binary) << stands << "\nprocess " << GetCurrentProcessId() << "\npointer " << fromX_ << "," << fromY_ << "\n";
    } else if (what == "unseen") {  // one picture twice, <rest>0.bmp from the window and <rest>1.bmp of a window that is not shown
        const HWND h = static_cast<HWND>(app_.platform.TopWindow());
        const bool seen = IsWindowVisible(h) && app_.platform.SaveShown(rest + "0.bmp");
        ShowWindow(h, SW_HIDE);
        const bool unseen = !IsWindowVisible(h) && app_.platform.SaveShown(rest + "1.bmp");
        ShowWindow(h, SW_SHOWNA);
        app_.Log("unseen " + rest + (seen && unseen ? "" : " (failed)"));
    } else if (what == "newprocess") {
        options_.newProcess = number() != 0;
    } else if (what == "window") {
        WindowAs(app_.platform, rest);
    } else if (what == "presented") {  // the window's inside, the card's buffer, the game's picture, the viewer's; the buffer itself
        std::vector<uint32_t> pixels;
        Size buffer;
        const bool read = app_.platform.PresentedPicture(pixels, buffer);
        const Size client = app_.platform.Client(), whole = app_.platform.Shown();
        app_.Log("presented " + rest + (read ? "" : " (failed)") + ": client " + SizeText(client) + " buffer " + SizeText(buffer) + " game " +
                 SizeText({app_.platform.Width(), app_.platform.Height()}) + " picture " + SizeText(whole) + (app_.platform.Fullscreen() ? " full" : app_.platform.Placing().maximized ? " maximized" : " window"));
        std::ofstream f(rest, std::ios::binary);
        f.write(reinterpret_cast<const char*>(pixels.data()), std::streamsize(pixels.size() * sizeof(uint32_t)));
    } else if (what == "draws") {  // how long the panel takes, the pointer over another row each time
        const int count = std::max(1, number());
        int all = 0, most = 0;
        for (int i = 0; i < count; ++i) {
            constexpr int kRow = 24, kRows = 10, kFirst = 60, kFromRight = 300;
            panel_->Hover(app_.platform.Shown().w - kFromRight, kFirst + i % kRows * kRow);
            panel_->Touch();
            panel_->Draw();
            all += panel_->DrawnIn(), most = std::max(most, panel_->DrawnIn());
        }
        app_.Log("replay: the panel is drawn in " + std::to_string(all / count) + " us, at most " + std::to_string(most) + ", " +
                 std::to_string(entries_.size()) + " entries");
    } else if (what == "objects") {
        int height = 0;
        std::string file;
        std::getline(std::istringstream(rest) >> height >> std::ws, file);
        panel_->ObjectSheet(height);
        app_.Log("shot " + file + (app_.platform.SaveBmp(file) ? "" : " (failed)"));
    } else if (what == "enter") {
        panel_->Message(WM_CHAR, '\r', 0);
    } else if (what == "look") {
        int x = 0, y = 0, z = 0;
        std::istringstream(rest) >> x >> y >> z;
        MoveCamera(x, y, z);
    } else if (what == "dump") {  // the state's bytes, to be compared
        std::vector<uint8_t> state;
        GameStateBytes(app_, state);
        std::ofstream(rest, std::ios::binary)
            .write(reinterpret_cast<const char*>(state.data()), std::streamsize(state.size()));
    } else if (what == "place") {
        // place other | own [<key>]: until the paused game waits elsewhere than at the pause, or there again; the key is pressed while it does not
        constexpr uint32_t kLongest = 15000, kPress = 600;  // ms
        const uint32_t now = timeGetTime();
        if (!placeSince_) placeSince_ = placePressed_ = std::max(1u, now);
        std::string which;
        int key = 0;
        std::istringstream(rest) >> which >> key;
        const bool there = AtPlace(which == "own");
        if (!there && now - placeSince_ < kLongest) {
            --commandAt_, commandUntil_ = now + kCommandAgain;
            if (key && AtPlace(false) && now - placePressed_ >= kPress) placePressed_ = now, PressKey(key);
            return;
        }
        if (!there) app_.Log("replay: no such place: " + rest);
        placeSince_ = 0;
    } else if (what == "say") {
        // What no saved game holds and a computer's turn reads: the heroes' worths, the players' names.
        std::string kept;
        for (const auto& [hero, worth] : HeroWorths(app_)) kept += std::to_string(hero) + "=" + worth + " ";
        for (const auto& p : app_.state.game.players) kept += p.name.data() + std::string(",");
        char b[260];
        std::snprintf(b, sizeof b, "replay: %s step %d place %s state %016llx rng %08x trouble %d went %d others %d kept %016llx", rest.c_str(),
                      StepNow() + 1, WhereItWaits(app_, battleWindows_).Text().c_str(),
                      static_cast<unsigned long long>(GameStateHash(app_)), app_.state.game.rng.State(), int(trouble_), wentOn_, otherSums_,
                      static_cast<unsigned long long>(Fnv({kept.begin(), kept.end()})));
        app_.Log(b);
    } else if (what == "memory") {  // of the process, and what is kept for the way back
        PROCESS_MEMORY_COUNTERS_EX m{};
        K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
        size_t fights = 0;  // and the game's states they hold
        for (const auto& [at, of] : fights_) fights += of.size();
        constexpr size_t kMega = 1 << 20;
        app_.Log("replay: memory " + rest + " " + std::to_string(m.PrivateUsage / kMega) + " MB private " + std::to_string(m.WorkingSetSize / kMega) + " MB working, maps " +
                 std::to_string(maps_.size()) + " fights " + std::to_string(fights) + " of " + std::to_string(fights_.size()) + " battles with " + std::to_string(FightGames()) + " states, resources " +
                 std::to_string(app_.data.rc.cache ? app_.data.rc.cache->Size() : 0));
    } else if (what == "front") {  // another program comes to the front (0) or ours again (1)
        app_.platform.Receive(WM_ACTIVATEAPP, number(), 0);
    } else if (what == "music") {  // what plays, into the log
        app_.Log("replay: music " + rest + " place " + WhereItWaits(app_, battleWindows_).Text() + " " + (app_.av ? app_.av->Status() : "none"));
    } else if (what == "index") {  // until the index is there
        if (!indexReady_ && indexer_) --commandAt_, commandUntil_ = timeGetTime() + kCommandAgain;
    } else if (what == "quit") {
        Close();
    }
}

// The battle as it stands, for the tests: what its stacks are, where it is in its order, its log.
void Player::SayAction(const std::string& what) const {
    const h3::combat::Battle* b = app_.battle;
    std::ostringstream f;
    if (b) {
        for (const auto& side : b->stacks)
            for (const auto& s : side) {
                if (!s.startCount && !s.count) continue;
                f << s.type << "," << s.position << "," << s.count << "," << s.healthLost << "," << s.info.shots << "," << s.retaliations << "," << s.activeSpellCount << ";";
            }
        f << b->turnNumber << "," << b->currentMonSide << "," << b->currentMonIndex << "," << app_.state.game.rng.State() << "|";
        if (const auto* w = app_.battleAccess ? dynamic_cast<const h3::ui::CombatWindow*>(app_.battleAccess->window) : nullptr)
            for (const std::string& line : w->messages) f << line << "\n";
    }
    const std::string all = f.str();
    constexpr size_t kSumText = 17;  // sixteen digits and the end
    char sum[kSumText];
    std::snprintf(sum, sizeof sum, "%016llx", static_cast<unsigned long long>(Fnv({all.begin(), all.end()})));
    app_.Log("replay: " + what + " at " + std::to_string(toldAction_.step) + " " + std::to_string(toldAction_.turn) + " " + std::to_string(toldAction_.action) + " step " +
             std::to_string(StepNow()) + " marked " + std::to_string(Current(true)) + " stands " + (atAction_ ? "1" : "0") + (b ? " round " + std::to_string(b->turnNumber) + " placing " + std::to_string(int(b->tacticsPhase)) + " begun " + std::to_string(int(b->anyActionTaken)) : "") + " fight " + sum + " trouble " +
             std::to_string(int(trouble_)));
}

void Player::LeaveCommands() {
    for (; commandAt_ < commands_.size(); ++commandAt_) {
        const std::string& c = commands_[commandAt_];
        ScriptStep step;
        if (c.rfind("wait ", 0) == 0)
            step.kind = ScriptStep::kWait, step.ms = std::atoi(c.c_str() + std::char_traits<char>::length("wait "));
        else if (c.rfind("shot ", 0) == 0)
            step.kind = ScriptStep::kShot, step.text = c.substr(std::char_traits<char>::length("shot "));
        else if (c.rfind("key ", 0) == 0)
            step.kind = ScriptStep::kKey, step.x = int(MapVirtualKeyA(UINT(std::atoi(c.c_str() + std::char_traits<char>::length("key "))), MAPVK_VK_TO_VSC));
        else if (c.rfind("click ", 0) == 0)
            step.kind = ScriptStep::kClick, std::istringstream(c.substr(std::char_traits<char>::length("click "))) >> step.x >> step.y;
        else if (c == "settling")
            step.kind = ScriptStep::kSettled;
        else if (c.rfind("settled ", 0) == 0)
            step.kind = ScriptStep::kSettled, step.text = c.substr(std::char_traits<char>::length("settled "));
        else if (c == "quit")
            step.kind = ScriptStep::kQuit;
        else
            continue;
        app_.platform.script.push_back(step);
    }
}

}  // namespace app::replay
