// The graphics settings in h3_game: the window "Graphics..." from the main menu and the system options
// (h3/ui/mods/graphics_window.h, app/graphics_model.h), its store ([Output] of h3_game.ini) and the change of the
// screen's size and pixels while the game runs.
//
// The window, the filter, the output change at once (Platform::ApplyOutput). The surface is what every open window
// draws into, so it is made anew only where none is open: under the main menu (oldmain closes the menu, rebuilds the
// screen and opens the menu again) and in the adventure screen's loop (Game::RebuildScreen). PictureIdle is asked
// there; until then the old surface is shown scaled.
//
// Alt+Enter, the menu bar's full screen and a window sized by its edges change the size of the picture: at first the old
// surface is shown in it, as HD Mod's renderers do (HD_MCR 0x020024b0, _HD3_ 0x1007e170), then it is made anew in the
// same way. The window and the full screen have a scale each.
#include <algorithm>
#include <fstream>
#include <iterator>

#include "app/app.h"
#include "app/av.h"
#include "app/data_folder.h"
#include "app/gpu_output.h"
#include "app/graphics_model.h"
#include "app/replay/player.h"
#include "h3/content/text.h"
#include "h3/mod/mod_ini.h"

namespace app {

namespace {
using h3::content::CoreGameText;
constexpr int kKeepSeconds = 15;

std::string ReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
}  // namespace

// The settings before the window is made: the defaults, h3_game.ini (with the Mods window's old rows carried over once),
// the command line over them. Headless: the command line's size and depth only.
void App::ReadOutputSettings(const std::string& ini) {
    std::vector<std::string> warnings;
    if (opt.headless) {
        platform.output = ResolveOutputSettings({}, opt.output, warnings);
    } else {
        OutputArgs file = ReadOutputIni(ini);
        h3::mod::IniFile mods;
        if (mods.Load(Utf8Path(DataFileToRead(opt.userDir, "h3_mod.ini")))) {
            const auto taken = CarryOldRows(mods, file);
            if (!taken.empty()) SaveOutput(taken);
        }
        // A first start (no [Output] keys) takes the settings recommended for the monitor; a hidden run (the tests'
        // and tools' checks) keeps the fixed ones: 800x600, a window, 16 bits, GDI.
        const Desktop desktop = Platform::PrimaryDesktop();
        const OutputSettings first =
            opt.hidden && !opt.recommendedOutput ? OutputSettings{} : RecommendedOutput(desktop, true);
        std::vector<std::string> again;
        storedOutput = ResolveOutputSettings(file, {}, again, first, desktop);
        platform.output = ResolveOutputSettings(file, opt.output, warnings, first, desktop);
        if (opt.output.resolution.empty() && opt.output.windowSize.empty()) {
            platform.output.window = FitWindowSize(storedOutput.window, desktop.monitor);
            if (platform.output.window != storedOutput.window)
                Log("output: a window of " + SizeText(storedOutput.window) + " does not fit the monitor: " +
                    SizeText(platform.output.window));
        }
        const Size size = platform.output.Game(desktop.monitor);
        h3::ui::SetLayout(size.w, size.h);
        platform.displayToggled = [this] { DisplayToggled(); };
        platform.windowSized = [this] {
            storedOutput.window = platform.output.window;
            SaveOutput(OutputIniValues(storedOutput));
        };
        platform.filterStep = [this](int step) { StepFilter(step); };
        platform.drawCounter = [this](h3::ui::Bitmap16& picture, int fps) { DrawCounter(picture, fps); };
        platform.drawNote = [this](h3::ui::Bitmap16& picture, const std::string& text) { DrawNote(picture, text); };
    }
    for (const std::string& w : warnings) Log(w);
    if (opt.headless && !opt.output.resolution.empty()) {
        const Size size = platform.output.Game(Desktop{}.monitor);
        h3::ui::SetLayout(size.w, size.h);
    }
    h3::ui::Bitmap16::deep = platform.output.deep;
    ui.darkTransitions = platform.output.darkTransitions;
}

void App::SaveOutput(const std::vector<std::pair<std::string, std::string>>& values) { SaveGameIni("Output", values); }

void App::SaveGameSetting(const std::string& section, const std::string& key, const std::string& value) {
    SaveGameIni(section, {{key, value}});
}

void App::SaveGameIni(const std::string& section, const std::vector<std::pair<std::string, std::string>>& values) {
    const std::string path = DataFileToUpdate(opt.userDir, "h3_game.ini");
    const std::string text = SetIniValues(ReadText(path), section, values);
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f) Log("graphics: cannot write " + path);
}

void App::DisplayToggled() {
    storedOutput.display = platform.output.display;
    SaveOutput(OutputIniValues(storedOutput));
}

// The next filter in the graphics window's list, stored at once; its name over the picture.
void App::StepFilter(int step) {
    OutputSettings wanted = platform.output;
    wanted.filter = NextFilter(wanted.filter, step);
    platform.ApplyOutput(wanted);
    storedOutput.filter = wanted.filter;
    SaveOutput(OutputIniValues(storedOutput));
    platform.Note(CoreGameText("graphics.smoothing") + ": " + FilterName(wanted.filter));
}

void App::DrawNote(h3::ui::Bitmap16& picture, const std::string& text) const {
    if (!mediumFont) return;
    constexpr int kPadX = 12, kPadY = 6, kTop = 24, kCentred = 5;
    const int w = std::min(mediumFont->LineWidth(text.c_str()) + kPadX + kPadX, picture.Width());
    const int h = mediumFont->Height() + kPadY + kPadY, x = (picture.Width() - w) / 2;
    picture.FillRect(x, kTop, w, h, 0);
    bool hung = false, notReproduced = false;
    mediumFont->DrawBoundedString(text.c_str(), picture.Text(), x, kTop, w, h, h3::ui::kColorPrimary, kCentred, -1, &hung, &notReproduced);
}

// "60 FPS" in the game's font over the picture, its letters as far from the left edge as from the upper one
// (in the viewer of recordings, whose panel stands in the upper corner, from the map's lower one). No ground behind it: a dark
// line round the letters keeps them readable over snow.
void App::DrawCounter(h3::ui::Bitmap16& picture, int fps) const {
    if (!mediumFont || fps <= 0) return;  // not measured yet
    constexpr int kGap = 16, kLine = 1;  // the gap: past the screen's frame
    const std::string text = std::to_string(fps) + " FPS";
    const int w = mediumFont->LineWidth(text.c_str()) + kLine + kLine, h = mediumFont->Height() + kLine + kLine;
    if (kGap + w > picture.Width() || kGap + h > picture.Height()) return;
    h3::ui::Bitmap16 letters(w, h);  // on black: what is not black is a letter
    if (letters.Deep() != picture.Deep()) return;
    letters.FillRect(0, 0, w, h, 0);
    bool hung = false, notReproduced = false;
    mediumFont->DrawBoundedString(text.c_str(), letters.Text(), kLine, kLine, w - kLine, h - kLine, h3::ui::kColorPrimary, 0, -1,
                                  &hung, &notReproduced);
    picture.WithPixels([&](auto type) {
        using P = decltype(type);
        static constexpr P kColour = P(h3::res::kDeepPixel<P> ? 0xffffff : 0xffff);  // without the unused byte
        const auto letter = [&](int x, int y) {
            return x >= 0 && y >= 0 && x < w && y < h && (*letters.Row<P>(x, y) & kColour) != 0;
        };
        int first = w, upper = h;  // where the letters begin: the font leaves room of its own over and before them
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (letter(x, y)) first = std::min(first, x), upper = std::min(upper, y);
        const int left = kGap - std::min(first, kGap);
        const int top = viewer.player && !viewer.player->Detached() ? picture.Height() - h3::ui::ScreenLayout::kPanelsH - kGap - h : kGap - std::min(upper, kGap);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                P* const out = picture.Row<P>(left + x, top + y);
                bool beside = false;
                for (int dy = -kLine; dy <= kLine; ++dy)
                    for (int dx = -kLine; dx <= kLine; ++dx) beside = beside || letter(x + dx, y + dy);
                if (letter(x, y)) *out = *letters.Row<P>(x, y);
                else if (beside) *out = 0;
            }
    });
}

bool App::SurfaceOutdated() const {
    return !opt.headless && (platform.SurfaceFor(platform.output) != Size{platform.Width(), platform.Height()} ||
                             platform.output.deep != h3::ui::Bitmap16::deep);
}

bool App::ApplyGraphics(const OutputSettings& wanted, std::string& message) {
    const OutputSettings before = platform.output;
    const bool made = platform.ApplyOutput(wanted);
    ui.darkTransitions = platform.output.darkTransitions;
    message = CoreGameText(made ? "graphics.applied" : "graphics.output.failed");
    if (AskToKeep(before, platform.output)) {
        keepAsked = true;
        outputBefore = before;
    } else {
        StoreChanges(before, platform.output, storedOutput);
        SaveOutput(OutputIniValues(storedOutput));
    }
    if (SurfaceOutdated()) return true;
    if (keepAsked && !AskToKeepPicture()) message = CoreGameText("graphics.wentBack");
    return false;
}

// The question after the picture changed; a refusal or no answer brings the settings before it back.
bool App::AskToKeepPicture() {
    keepAsked = false;
    VideoPause();
    const auto text = [](int left) { return CoreGameText("graphics.keep", {{"count", std::to_string(left)}}); };
    const bool kept = h3::ui::mods::AskKeepSettings(ui, kKeepSeconds, text, CoreGameText("graphics.keep.yes"),
                                                    CoreGameText("graphics.keep.no"));
    VideoResume();
    if (kept) {
        StoreChanges(outputBefore, platform.output, storedOutput);
        SaveOutput(OutputIniValues(storedOutput));
    } else {
        platform.ApplyOutput(outputBefore);
        ui.darkTransitions = platform.output.darkTransitions;
    }
    Log(std::string("graphics: the new picture ") + (kept ? "kept" : "refused"));
    return kept;
}

bool App::PictureIdle() {
    if (SurfaceOutdated()) return true;
    if (!keepAsked && !graphicsAgain) return false;
    // The windows open over whatever the game shows: with the set's first frame, the arrow, not with the map's horse.
    const int frame = pointerFrame, set = pointerSet;
    SetPointer(0, set);
    PictureWindows();
    SetPointer(frame, set);
    return SurfaceOutdated();
}

void App::PictureWindows() {
    if (keepAsked && !AskToKeepPicture()) graphicsSaid = CoreGameText("graphics.wentBack");
    if (SurfaceOutdated() || !graphicsAgain) return;
    // The player's window is back where it was closed for the new screen, with what came of it.
    graphicsAgain = false;
    VideoPause();
    OpenGraphicsWindow();
    VideoResume();
}

bool App::OpenGraphicsWindow() {
    class Source : public GraphicsModel {
    public:
        explicit Source(App& a)
            : GraphicsModel(a.platform.output, a.platform.CurrentDesktop(), a.platform.GpuAvailable()),
              app_(a) {}
        bool Apply(std::string& message) override {
            const bool close = app_.ApplyGraphics(Wanted(), message);
            if (close) app_.graphicsSaid = message;
            SetCurrent(app_.platform.output);
            return close;
        }
        bool ChangedOutside() override { return TakeOutside(app_.platform.output); }

    private:
        App& app_;
    };
    h3::ui::mods::GraphicsTexts t;
    t.title = CoreGameText("graphics.title");
    t.intro = CoreGameText("graphics.intro");
    t.defaults = CoreGameText("graphics.defaults");
    t.defaultsHint = CoreGameText("graphics.defaults.hint");
    t.apply = CoreGameText("graphics.apply");
    t.applyHint = CoreGameText("graphics.apply.hint");
    t.back = CoreGameText("graphics.back");
    t.backHint = CoreGameText("graphics.back.hint");
    t.enterOk = CoreGameText("graphics.size.enter.ok");
    t.said.swap(graphicsSaid);
    Source source(*this);
    graphicsAgain = h3::ui::mods::RunGraphicsWindow(ui, source, t);
    return graphicsAgain;
}

// The screen at the wanted size and depth. No window may be open: they are laid out for the old one, and what they
// saved from under themselves has its pixels.
void App::RebuildScreen() {
    const Size size = platform.SurfaceFor(platform.output);
    const int frame = pointerFrame, set = pointerSet;
    wm->Close();
    ui.hd = nullptr;
    hdPictures.reset();
    h3::ui::SetLayout(size.w, size.h);
    h3::ui::Bitmap16::deep = platform.output.deep;
    platform.RebuildSurfaces();
    MakeHdPictures();
    wm->Open(-1, platform.Buffer());
    SetPointer(frame, set);
    if (av) av->ScreenRebuilt();
    Log("screen: " + SizeText(size) + (platform.output.deep ? ", 32-bit" : ", 16-bit") + ", client " +
        SizeText(platform.Client()));
}

void App::ResizeScreen() {
    const Size was{platform.Width(), platform.Height()}, size = platform.SurfaceFor(platform.output);
    const int frame = pointerFrame, set = pointerSet;
    ui.hd = nullptr;
    hdPictures.reset();  // first: the new ones go into the cache by the same names
    h3::ui::SetLayout(size.w, size.h);
    platform.RebuildSurfaces();
    MakeHdPictures();
    wm->Resize(platform.Buffer(), was.w, was.h);
    SetPointer(frame, set);
    if (av) av->ScreenRebuilt();
    if (size != was) Log("screen: " + SizeText(size) + " under what is open, client " + SizeText(platform.Client()));
}

void App::MakeHdPictures() {
    hdPictures = h3::ui::HdPictures::Make(data.rc, h3::ui::Layout());
    ui.hd = hdPictures.get();
    if (hdPictures) Log("HD's screens: on, " + std::to_string(h3::ui::Lists().heroes) + " heroes in the list");
}

}  // namespace app
