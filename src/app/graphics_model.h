#pragma once
// What the graphics window (h3/ui/mods/graphics_window.h) shows and changes: the output's settings (gpu_layout.h) as
// rows with their texts, on a given monitor. Pure: App (app/graphics.cpp) puts the choices in force and stores them.
#include <string>
#include <utility>
#include <vector>

#include "app/gpu_layout.h"
#include "h3/ui/mods/graphics_window.h"

namespace h3::mod {
class IniFile;
}

namespace app {

// A filter's name as the window shows it.
std::string FilterName(OutputFilter f);

class GraphicsModel : public h3::ui::mods::GraphicsSource {
public:
    enum Row : int { kRenderer = 0, kDisplay, kSize, kScale, kSmoothing, kColour, kPointer, kFades, kVsync, kFps, kRows };
    // `gpu`: whether the Direct3D 11 output can be made.
    GraphicsModel(const OutputSettings& current, const Desktop& desktop, bool gpu);
    std::vector<h3::ui::mods::GraphicsRow> Rows() override;
    void Choose(int row, int choice) override;
    bool Enter(int row, const std::string& text, std::string& error) override;
    void Defaults() override;
    bool Changed() override { return wanted_ != current_; }
    // What is in force now (after Apply): the choices start from it again.
    void SetCurrent(const OutputSettings& s) { current_ = wanted_ = s; }
    // What is in force after a change past the window: that is taken over, the other choices still wait. True: it is new.
    bool TakeOutside(const OutputSettings& now);
    const OutputSettings& Wanted() const { return wanted_; }

private:
    Size LargestSize() const;
    void KeepScaleInRange();
    void ListSize(Size s);
    OutputSettings current_, wanted_;
    Desktop desktop_;
    std::vector<Size> sizes_;
    bool gpu_;
};

// A size as a player types it: two numbers with anything between them ("1707x1067", "1707 1067", "1707*1067"). False:
// not two numbers.
bool ReadTypedSize(const std::string& text, Size& out);

// Whether the picture stands on the screen otherwise after the change, so that the player is asked to keep it: another
// display mode, or another size or scale where it is in use.
bool AskToKeep(const OutputSettings& before, const OutputSettings& after);

// The rows "Screen resolution" and "32-bit colour" of the Mods window (HD Mod's page, until 2026-12-22): their values
// in h3_mod.ini, where h3_game.ini has none of its own yet, put into `ini`. What was taken: to be written there once.
std::vector<std::pair<std::string, std::string>> CarryOldRows(const h3::mod::IniFile& mods, OutputArgs& ini);

}  // namespace app
