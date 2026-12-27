#pragma once
// The combat screen as the battle logic's view (h3/combat/battle_view.h): the logic's visible calls drawn on the
// CombatScreen, its messages into the combat window's log, its texts from the game's tables, its sounds through the
// host. The texts are the original's formats (GENRLTXT.TXT lines, the creatures' and spells' names, the moat names of
// ARRAYTXT.TXT), formatted as combatManager::damageMessage and the other messages do.
#include <cstdint>
#include <functional>
#include <string>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/game/database.h"
#include "h3/ui/combat/combat_screen.h"

namespace h3::ui {

// The sounds of a visible battle (the host's: the game's DLL or nothing). The stacks' samples are army::playSample /
// stopSample / waitSample of the samples army::loadResources loaded; HasSample whether that sample loaded.
class CombatSoundHost {
public:
    virtual ~CombatSoundHost() = default;
    virtual void PlaySample(combat::StackRef r, int32_t sample) { (void)r, (void)sample; }
    virtual void StopSample(combat::StackRef r, int32_t sample) { (void)r, (void)sample; }
    virtual void WaitSample(combat::StackRef r, int32_t sample) { (void)r, (void)sample; }
    virtual bool HasSample(combat::StackRef r, int32_t sample) { return (void)r, (void)sample, true; }
    virtual int32_t PlaySound(const std::string& name) { return (void)name, -1; }  // loadPlaySample
    virtual void WaitSound(int32_t sound) { (void)sound; }                      // waitEndSample(sound, -1)
    virtual void LaunchSound(const std::string& name) { (void)name; }           // launchSample(name, -1, 3)
    virtual void StopAllSamples() {}                                            // stopAllSamples(0)
    // GetSample(name) once, memorySample(resource) per use (a handle), waitSample(handle, -1), Dispose after.
    virtual void OpenSoundResource(const std::string& name) { (void)name; }
    virtual int32_t PlayResourceSound(const std::string& name) { return (void)name, -1; }
    virtual void WaitResourceSound(int32_t sound) { (void)sound; }
    virtual void CloseSoundResource(const std::string& name) { (void)name; }
};

class CombatView : public combat::BattleView {
public:
    CombatView(CombatScreen& s, combat::Battle& b, const game::GameDatabase& db);
    // The screen's sample callbacks back as they were before this view (a view that ends before the screen left them
    // pointing at it: uitest11).
    ~CombatView() override;
    CombatView(const CombatView&) = delete;
    CombatView& operator=(const CombatView&) = delete;
    // The combat log: TCombatWindow::combatMessage GOG 0x472e90 (unset: the messages are dropped).
    std::function<void(const std::string& text, bool keep, bool priority)> message;
    std::function<void(const std::string& text)> noticeDialog;  // normalDialog(text, 1) (unset: refused)
    CombatSoundHost* sounds = nullptr;
    combat::CombatSearch* search = nullptr;  // g_searchArray
    const combat::PathConstants* path = nullptr;    // updateGrid's search
    const combat::CombatContext* context = nullptr;
    // The host's parts of the visible steps (unset: nothing).
    std::function<void()> controlStart, controlButtons;
    std::function<void(bool humanSide)> mouseReset;
    std::function<void()> inputFlush;
    std::function<void()> spellButtonDimmed;  // the window's spell button: WidgetSetStatus(kCombatSpell, 0x4008)
    // processNextAction's start in the host's window: clearCombatMessages, the info panels hidden
    // (TCombatHeroSubWindow::unShow GOG 0x46ce70, TCombatCreatureSubWindow::unShow GOG 0x46df80), with an action the
    // pointer (setPointer(6, COMBAT_SET)).
    std::function<void(bool hasAction)> actionStart;
    std::function<void(int32_t sample)> battleOpening;
    std::function<void(int32_t music)> battleOpened;
    std::function<void(int32_t player)> placementHelp;
    std::function<void()> placementEnded;  // TCombatWindow::endPlacementPhase

    bool SetupAnimation(combat::StackRef r) override;
    bool PlayAnimation(combat::StackRef r, int32_t sequence, int32_t frames, int32_t start) override;
    int32_t SequenceFrames(combat::StackRef r, int32_t sequence) override;
    bool ValidSequence(combat::StackRef r, int32_t sequence) override;
    void DrawFrame(bool update, bool limitCreatureEffect, bool limitDraw, int32_t delay, bool refresh,
                   bool delayTil) override;
    void NullExtent() override;
    void StepStart() override { screen_.walkingYMod = 0; }
    void PlaySample(combat::StackRef r, int32_t sample) override;
    void StopSample(combat::StackRef r, int32_t sample) override;
    void WaitSample(combat::StackRef r, int32_t sample) override;
    bool HasSample(combat::StackRef r, int32_t sample) override;
    void Delay(int32_t ms) override;
    uint32_t Time() override { return screen_.ui->Time(); }
    void ComputeMaxExtent() override { ui::ComputeMaxExtent(screen_, battle_); }
    float SpeedMod() override;
    void DoorFrames(bool lower, int32_t* siegeKind) override;
    combat::CombatSearch* SearchArray() override { return search; }
    bool FlyFrames(combat::StackRef r, int32_t dest) override;
    void Message(const std::string& text, bool keep, bool priority) override;
    bool NoticeDialog(const std::string& text) override {
        if (!noticeDialog) return false;
        noticeDialog(text);
        return true;
    }
    void DamageMessage(const std::string& attacker, int32_t attackerQty, int32_t damage, combat::StackRef defender,
                       int32_t deaths) override;
    void SpellDamageMessage(combat::StackRef target, int32_t base, int32_t damage) override;
    std::string StackName(combat::StackRef r, int32_t count) override;
    std::string GeneralText(int32_t line) override { return General(line); }
    bool SpellEffect(int32_t effect, combat::StackRef target, int32_t delay, bool wince) override;
    bool SpellEffectAtHex(int32_t effect, int32_t hex, int32_t delay, bool leaveLastFrame) override;
    bool AnimateMissile(combat::StackRef self, combat::StackRef target, Random& rng) override;
    bool CreatureCastFrames(const combat::StackRef& self, int32_t dx, int32_t dy) override;
    bool TowerShotStart(int32_t archer, const combat::StackRef& target, int32_t& sample) override;
    bool TowerShotEnd(int32_t archer) override;
    bool Bolt(const combat::BoltArgs& a, Random& rng) override;
    std::string SpellName(int32_t spell) override;
    std::string MoatName(int32_t town) override;
    int32_t PlaySound(const std::string& name) override;
    void WaitSound(int32_t sound) override;
    void LaunchSound(const std::string& name) override;
    void StopAllSamples() override;
    void OpenSoundResource(const std::string& name) override;
    int32_t PlayResourceSound(const std::string& name) override;
    void WaitResourceSound(int32_t sound) override;
    void CloseSoundResource(const std::string& name) override;
    std::string SpellSound(int32_t spell) override;
    bool PowFrames(int32_t effect, bool resetLimit) override;
    bool PowSettle(bool resetLimit) override;
    bool ResurrectFrames(combat::StackRef r, int32_t raised) override;
    bool UpdateGrid(bool postGridIsClean, bool setupGrid) override;
    bool HeroCastStart(int32_t side, int32_t& castX, int32_t& castY) override;
    bool HeroCastEnd(int32_t side) override;
    bool MassSpellFrames(int32_t effect, bool wince) override;
    bool TintFrames(const std::vector<combat::StackRef>& targets, bool red) override;
    bool ArmageddonFrames(int32_t effect) override;
    bool EarthquakeShake() override {
        const int before = screen_.refused;
        return ui::EarthquakeShake(screen_, battle_) && Refused(before);
    }
    bool EarthquakeBlast(const std::array<int32_t, combat::kWallTargetCount>& counts,
                         const std::function<void(int32_t)>& damage) override {
        const int before = screen_.refused;
        return ui::EarthquakeBlast(screen_, battle_, counts, damage) && Refused(before);
    }
    void ShowPointer() override { screen_.ui->host->ShowPointer(false); }
    void HidePointer() override { screen_.ui->host->HidePointer(); }
    bool WallShot(const combat::StackRef& self, int32_t wall, int32_t levels, const std::function<void()>& damage) override {
        const int before = screen_.refused;
        return ui::WallShotFrames(screen_, battle_, self, wall, levels, damage,
                                  [&] { WaitSample(self, combat::kSampleShoot); }) &&
               Refused(before);
    }
    bool CloudFrames(int32_t effect, const combat::StackRef& target, int32_t delay) override {
        const int before = screen_.refused;
        return ui::CloudFrames(screen_, battle_, effect, target, delay) && Refused(before);
    }
    bool SpellMissile(int32_t kind, int32_t x, int32_t y, const combat::StackRef& target) override;
    void SaveFizzle(int32_t x, int32_t y, int32_t w, int32_t h) override;
    void FizzleForward(int32_t x, int32_t y, int32_t w, int32_t h, int32_t effect) override;
    void ObstacleFizzleStart(int32_t hex) override { ui::ObstacleFizzleStart(screen_, battle_, hex); }
    void ObstacleFizzleEnd(int32_t effect) override { ui::ObstacleFizzleEnd(screen_, battle_, effect); }
    void ObstacleAdded(size_t index) override { ui::LoadObstacleSprite(screen_, battle_, index); }
    void VanishStart() override { ui::VanishStart(screen_, battle_); }
    bool StackAdded(const combat::StackRef& r, bool fizzle) override;
    void VanishEnd() override { ui::VanishEnd(screen_, battle_); }
    std::string ArtifactName(int32_t artifact) override;
    std::string TypeName(int32_t type, int32_t count) override { return CreatureName(type, count); }
    void ControlStart() override {
        if (controlStart) controlStart();
    }
    void ControlButtons() override {
        if (controlButtons) controlButtons();
    }
    void MouseReset(bool humanSide) override {
        if (mouseReset) mouseReset(humanSide);
    }
    void InputFlush() override {
        if (inputFlush) inputFlush();
    }
    void SpellButtonDimmed() override {
        if (spellButtonDimmed) spellButtonDimmed();
    }
    bool ActionStart(bool hasAction) override;
    void BattleOpening(int32_t sample) override {
        if (battleOpening) battleOpening(sample);
    }
    void BattleOpened(int32_t music) override {
        if (battleOpened) battleOpened(music);
    }
    void PlacementHelp(int32_t player) override {
        if (placementHelp) placementHelp(player);
    }
    void PlacementEnded() override {
        if (placementEnded) placementEnded();
    }

    // GENRLTXT.TXT's line (empty past the file).
    std::string General(int32_t line) const;
    // getArmyName(type, count): the singular name for 1, else the plural ("" outside the table).
    std::string CreatureName(int32_t type, int32_t count) const;

private:
    bool Refused(int before) const { return screen_.refused == before; }
    CombatScreen& screen_;
    decltype(CombatScreen::playSample) prevPlaySample_;
    decltype(CombatScreen::playSound) prevPlaySound_;
    decltype(CombatScreen::waitSound) prevWaitSound_;
    decltype(CombatScreen::launchSound) prevLaunchSound_;
    combat::Battle& battle_;
    const game::GameDatabase& db_;
    int32_t towerArmyDir_ = 0, towerDelay_ = 0;  // keepAttack's armyDir and delay from TowerShotStart to TowerShotEnd
};

// sprintf over one of the game's format strings.
std::string FormatText(const char* format, ...);

}  // namespace h3::ui
