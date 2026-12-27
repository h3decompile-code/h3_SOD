// The recording of the game being played: when it is on, the switch in the settings and what it asks (re/notes/replay-viewer.md).
//
// There is no setting. A new game is not recorded; a loaded one is when a recording knows its save, and goes on in it; so is a replay the
// viewer plays on. Else the player switches it on by hand, for this game.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/recorder.h"
#include "h3/content/text.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/mod_store.h"
#include "h3/ui/mods/mods_popups.h"

#include <windows.h>
// after it
#include <shellapi.h>

namespace app {

namespace fs = std::filesystem;
using h3::content::CoreGameText;
using h3::content::CoreText;

namespace {

// A recording holds the clicks in its own windows too: this one is as high whatever it tells, so that they meet its buttons again.
constexpr int kStopLines = 11;

std::vector<uint8_t> FileBytes(const std::string& path) {
    std::ifstream f(fs::path(path), std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

std::string Megabytes(uint64_t bytes) {
    constexpr double kMega = 1024 * 1024, kLeast = 0.1;
    constexpr size_t kNumberSize = 32;
    char text[kNumberSize];
    std::snprintf(text, sizeof text, "%.1f", std::max(kLeast, double(bytes) / kMega));
    std::string shown = text;
    if (h3::content::Texts().Language() == h3::content::kRussian) std::replace(shown.begin(), shown.end(), '.', ',');
    return shown;
}

// A path in a text: the texts are UTF-8.
std::string Shown(const std::string& path) { return h3::content::Utf8FromPath(fs::path(path).make_preferred()); }

void Say(App& app, const std::string& text) {
    h3::ui::screens::NormalDialogArgs a;
    a.text = text;
    app.NormalDialog(a);
}

bool ToRecycleBin(const std::string& path) {
    std::error_code ec;
    std::string from = fs::absolute(fs::path(path), ec).string();
    constexpr size_t kListEnd = 2;  // a list of names, ended by an empty one
    from.append(kListEnd, '\0');
    SHFILEOPSTRUCTA op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationA(&op) == 0 && !op.fAnyOperationsAborted;
}

}  // namespace

bool App::RecordingOn() const { return viewer.player || (recorder && recorder->On()); }

std::string App::RecordingForbidden() {
    const std::string mod = h3::mod::RecordingForbiddenBy(h3::mod::Mods());
    return mod.empty() ? "" : CoreGameText("mods.record.forbidden", {{"mod", mod}});
}

// --- by itself ---

void App::RecordNewGame() {
    standing.reset();
    if (recorder && !recorder->Late()) return recorder->NewGame();
    if (viewer.player) return;
    StopRecorder();
}

void App::RecordLoadedGame(const std::string& save) {
    standing.reset();
    if (recorder && !recorder->Late()) return recorder->Loaded(save);
    if (opt.headless || viewer.player) return;
    StopCleaning();
    const std::vector<uint8_t> bytes = FileBytes(save);
    const std::string name = fs::path(save).filename().string();
    const uint64_t hash = replay::Fnv(bytes);
    const replay::Found known = bytes.empty() ? replay::Found{}
                                : recorder    ? recorder->Knows(hash, bytes.size(), name)
                                              : replay::FindSave(RecordingsFolder(), hash, bytes.size(), name);
    if (known.path.empty()) return StopRecorder();
    if (const std::string why = RecordingForbidden(); !why.empty()) {
        StopRecorder();
        return Say(*this, why);
    }
    if (!recorder) StartRecorder(RecordingsFolder(), true, true);
    recorder->Loaded(save);
}

void App::RecordFromHere() {
    if (opt.headless) return;
    if (const std::string why = RecordingForbidden(); why.empty()) StartRecorder(RecordingsFolder(), true, true);
    else Log(why);
}

void App::RecordLeftGame() {
    standing.reset();
    if (!recorder) return;
    if (!recorder->Late()) {
        if (!recorder->Recording()) return;
        recorder->Stop();  // the main menu's inputs are no play. A load goes on from its save's place
    } else if (!recorder->Leave()) {
        StopRecorder();
    }
    CleanRecording();
}

// --- by hand ---

h3::ui::screens::SystemOptionsWorld::OwnCheck App::RecordingCheck() {
    const bool inGame = viewer.player || appSpecificMenuCommand;
    std::string why = RecordingForbidden();
    if (!inGame) why = CoreGameText("mods.record.notInGame");
    return {[this] { return RecordingOn(); }, [this](bool on) { SetRecording(on); }, [] { return CoreGameText("mods.record"); },
            [this, why] { return !why.empty() ? why : CoreGameText(RecordingOn() ? "mods.record.hint.on" : "mods.record.hint"); }, !why.empty()};
}

void App::SetRecording(bool on) {
    using h3::ui::mods::AskWithButtons;
    const std::string title = CoreGameText("mods.record.title");
    if (viewer.player || !on) {
        const Recorder::Facts f = recorder ? recorder->Tell() : Recorder::Facts{};
        const bool begun = f.file || f.steps;
        if (!viewer.player && !begun) return StopRecorder();  // nothing is lost
        const std::string text = CoreGameText("mods.record.stop", {{"file", f.file ? Shown(f.path) : CoreText("mods.record.noFile")},
                                                                   {"first", f.firstDay},
                                                                   {"last", f.lastDay},
                                                                   {"steps", f.steps},
                                                                   {"size", Megabytes(f.size)}});
        enum { kKeep, kDelete };
        const int answer = AskWithButtons(ui, title, text, {CoreGameText("mods.record.keep"), CoreGameText("mods.record.delete"), CoreGameText("mods.record.cancel")}, kStopLines);
        if (viewer.player || (answer != kKeep && answer != kDelete)) return;  // a watched recording is not ended by what is watched
        recorder->Stop(answer == kKeep ? Recorder::Ending::kKept : Recorder::Ending::kDropped);
        StopRecorder();
        if (answer == kDelete && f.file && !DeleteRecording(f.path)) Say(*this, CoreGameText("mods.record.notDeleted", {{"file", Shown(f.path)}}));
        return;
    }
    if (!appSpecificMenuCommand) return Say(*this, CoreGameText("mods.record.notInGame"));
    if (const std::string why = RecordingForbidden(); !why.empty()) return Say(*this, why);
    std::error_code ec;
    const bool stands = standing && fs::exists(fs::path(standing->at.path), ec) && standing->state == GameStateHash(*this);
    const std::string where = stands ? CoreText("mods.record.goesOn", {{"file", Shown(standing->at.path)}}) : CoreText("mods.record.begins", {{"folder", Shown(RecordingsFolder())}});
    if (AskWithButtons(ui, title, CoreGameText("mods.record.start", {{"where", where}}), {CoreGameText("mods.record.yes"), CoreGameText("mods.record.cancel")}) != 0) return;
    StartRecorder(RecordingsFolder(), true, true);
    if (stands) recorder->GoesOnIn(standing->at);
}

void App::RecordingFailed() { Say(*this, CoreGameText("mods.record.failed")); }

bool App::DeleteRecording(const std::string& path) {
    standing.reset();
    const fs::path made = fs::path(DataFolder(opt.userDir)) / "replay_index" / (fs::path(path).stem().string() + "_way");
    std::error_code ec;
    const auto away = [&](const fs::path& what) {
        if (opt.recycleFolder.empty()) return ToRecycleBin(what.string());
        fs::create_directories(fs::path(opt.recycleFolder), ec);
        fs::rename(what, fs::path(opt.recycleFolder) / what.filename(), ec);
        return !ec;
    };
    const bool gone = away(fs::path(path));
    Log("the recording " + path + (gone ? " is deleted" : " cannot be deleted"));
    if (gone && fs::exists(made, ec) && !away(made)) Log("what the viewer made of it stays: " + made.string());
    return gone;
}

}  // namespace app
