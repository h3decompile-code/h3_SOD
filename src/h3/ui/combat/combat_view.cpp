#include "h3/ui/combat/combat_view.h"
#include "h3/core/refusal.h"

#include <cstdarg>
#include <cstdio>

#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/human.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::StackRef;

namespace {

// GENERAL_TEXT_* of the combat messages.
enum : int32_t {
    kTextCreature = 43,
    kTextCreatures = 44,
    kTextRiseMany = 117,
    kTextRiseOne = 118,
    kTextDamageOne = 377,
    kTextDamageMany = 378,
    kTextOneDeath = 379,
    kTextManyDeaths = 380,
    kTextWipedOut = 668,
    kTextLoweredOne = 545,
    kTextLoweredMany = 546,
    kTextRaisedOne = 547,
    kTextRaisedMany = 548,
};
constexpr uint32_t kSiegeWeapon = combat::kSiegeWeapon;
constexpr int32_t kSpellResurrection = Raw(content::SpellId::Resurrection);
constexpr size_t kMoatNames = kCombatTowns;  // the last block of ARRAYTXT.TXT: one per town type

}  // namespace

std::string FormatText(const char* format, ...) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into a buffer, returned as a string; the original's buffer is a
    // static char[512] written without a bound - this one is 1024 and bounded)
    char buffer[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return buffer;
}

CombatView::CombatView(CombatScreen& s, combat::Battle& b, const game::GameDatabase& db)
    : screen_(s), prevPlaySample_(s.playSample), prevPlaySound_(s.playSound), prevWaitSound_(s.waitSound),
      prevLaunchSound_(s.launchSound), battle_(b),
      db_(db) {
    s.playSample = [this](StackRef r, int32_t id) { PlaySample(r, id); };
    s.playSound = [this](const char* name) { return PlaySound(name); };
    s.waitSound = [this](int32_t sound) { WaitSound(sound); };
    s.launchSound = [this](const char* name) { LaunchSound(name); };
}

CombatView::~CombatView() {
    screen_.playSample = std::move(prevPlaySample_);
    screen_.playSound = std::move(prevPlaySound_);
    screen_.waitSound = std::move(prevWaitSound_);
    screen_.launchSound = std::move(prevLaunchSound_);
}

std::string CombatView::General(int32_t line) const {
    return screens::TextLine(db_.texts, game::TextFileId::General, line);
}

std::string CombatView::CreatureName(int32_t type, int32_t count) const {
    // Inlined here: getArmyName GOG 0x440100 (the singular name for a count of 1, else the plural; "" outside 0..150)
    // Type 150 (g_creatureTypeLast) passes the guard: the original reads the name pointer of the row past the 150-row
    // table (ADV-F10: not a string; the image faults formatting it), so the battle is refused here (L2A-G4-1).
    constexpr int32_t kCreatureTypeLast = 150;  // g_creatureTypeLast
    if (type < 0 || type > kCreatureTypeLast) return "";
    if (size_t(type) >= db_.creatures.size()) {
        ::h3::refusal::Note("ui/combat/combat_view.cpp: getArmyName past the traits table", __LINE__);
        if (!screen_.refused++) screen_.refusedAt = __LINE__, screen_.refusedFile = "combat_view.cpp";
        return "";
    }
    const game::CreatureInfo& c = db_.creatures[size_t(type)];
    return count == 1 ? c.nameSingular : c.namePlural;
}

bool CombatView::SetupAnimation(StackRef r) {
    const int before = screen_.refused;
    ui::SetupAnimation(screen_, battle_, r);
    return Refused(before);
}

bool CombatView::PlayAnimation(StackRef r, int32_t sequence, int32_t frames, int32_t start) {
    const int before = screen_.refused;
    return ui::PlayAnimation(screen_, battle_, r, sequence, frames, start) && Refused(before);
}

int32_t CombatView::SequenceFrames(StackRef r, int32_t sequence) {
    const res::Def* d = screen_.stackSprites[size_t(r.side)][size_t(r.index)];
    return d ? SpriteFrames(*d, sequence) : 0;
}

bool CombatView::ValidSequence(StackRef r, int32_t sequence) {
    const res::Def* d = screen_.stackSprites[size_t(r.side)][size_t(r.index)];
    return d && SpriteFrames(*d, sequence) > 0;
}

void CombatView::DrawFrame(bool update, bool limitCreatureEffect, bool limitDraw, int32_t delay, bool refresh,
                           bool delayTil) {
    ui::DrawFrame(screen_, battle_, update, limitCreatureEffect, limitDraw, delay, refresh, delayTil);
}

void CombatView::NullExtent() { screen_.extent = kNullLimits; }

void CombatView::PlaySample(StackRef r, int32_t sample) {
    if (sounds) sounds->PlaySample(r, sample);
}
void CombatView::StopSample(StackRef r, int32_t sample) {
    // host: StopSample - soundManager::stopSample GOG 0x599e80 (the battle's sound host)
    if (sounds) sounds->StopSample(r, sample);
}
void CombatView::WaitSample(StackRef r, int32_t sample) {
    // host: WaitSample - soundManager::waitSample GOG 0x599ec0 (the battle's sound host)
    if (sounds) sounds->WaitSample(r, sample);
}
bool CombatView::HasSample(StackRef r, int32_t sample) { return !sounds || sounds->HasSample(r, sample); }

void CombatView::Delay(int32_t ms) {
    Ui& ui = *screen_.ui;
    ui.DelayTil(ui.Time() + uint32_t(ms));
}

float CombatView::SpeedMod() {
    return CombatSpeedFactor(screen_).value_or(1.0f);
}

void CombatView::DoorFrames(bool lower, int32_t* siegeKind) { ui::DoorFrames(screen_, battle_, lower, siegeKind); }

bool CombatView::FlyFrames(StackRef r, int32_t dest) {
    const int before = screen_.refused;
    return ui::FlyFrames(screen_, battle_, r, dest) && Refused(before);
}

void CombatView::Message(const std::string& text, bool keep, bool priority) {
    if (message) message(text, keep, priority);
}

// combatManager::damageMessage GOG 0x469a90 (attacker, attackerQty, damage, defender, deaths): the damage line, the deaths
// (a siege weapon's wipe-out text) appended; shown in the combat log. The callers test isQuickCombat (Shown).
void CombatView::DamageMessage(const std::string& attacker, int32_t attackerQty, int32_t damage, StackRef defender,
                               int32_t deaths) {
    std::string text =
        FormatText(General(attackerQty == 1 ? kTextDamageOne : kTextDamageMany).c_str(), attacker.c_str(), damage);
    if (deaths > 0) {
        std::string deathText, name;
        bool wipedOut = false;
        if (!defender.Null()) {
            name = StackName(defender, deaths);  // army::getName (getArmyName: CreatureName)
            if (battle_.At(defender).info.flags & kSiegeWeapon) {
                deathText = FormatText(General(kTextWipedOut).c_str(), name.c_str());
                wipedOut = true;
            }
        } else {
            name = General(deaths == 1 ? kTextCreature : kTextCreatures);
        }
        if (!wipedOut)
            deathText = deaths == 1 ? FormatText(General(kTextOneDeath).c_str(), name.c_str())
                                    : FormatText(General(kTextManyDeaths).c_str(), deaths, name.c_str());
        text += deathText;
    }
    Message(text, true, false);  // TCombatWindow::combatMessage GOG 0x472e90 (the window's callback)
}

void CombatView::SpellDamageMessage(StackRef target, int32_t base, int32_t damage) {
    if (damage == base) return;
    const std::string name = StackName(target, -1);
    const int32_t delta = damage - base;
    const bool one = battle_.At(target).count == 1;
    const int32_t line = delta < 0 ? (one ? kTextLoweredOne : kTextLoweredMany) : (one ? kTextRaisedOne : kTextRaisedMany);
    Message(FormatText(General(line).c_str(), name.c_str(), delta < 0 ? -delta : delta), true, false);
}

std::string CombatView::StackName(StackRef r, int32_t count) {
    const combat::BattleStack& st = battle_.At(r);
    return CreatureName(st.type, count < 0 ? st.count : count);
}

std::string CombatView::SpellName(int32_t spell) {
    return spell >= 0 && size_t(spell) < db_.spells.size() ? db_.spells[size_t(spell)].name : "";
}

std::string CombatView::MoatName(int32_t town) {
    const game::TextFileSlot& f = db_.texts.File(game::TextFileId::ArrayText);
    if (town < 0 || size_t(town) >= kMoatNames || f.lines.size() < kMoatNames) return "";
    const char* line = f.lines[f.lines.size() - kMoatNames + size_t(town)];
    return line ? line : "";
}

int32_t CombatView::PlaySound(const std::string& name) { return sounds ? sounds->PlaySound(name) : -1; }
void CombatView::WaitSound(int32_t sound) {
    if (sounds) sounds->WaitSound(sound);
}
void CombatView::OpenSoundResource(const std::string& name) {
    if (sounds) sounds->OpenSoundResource(name);
}
int32_t CombatView::PlayResourceSound(const std::string& name) { return sounds ? sounds->PlayResourceSound(name) : -1; }
void CombatView::WaitResourceSound(int32_t sound) {
    if (sounds) sounds->WaitResourceSound(sound);
}
void CombatView::CloseSoundResource(const std::string& name) {
    if (sounds) sounds->CloseSoundResource(name);
}
void CombatView::LaunchSound(const std::string& name) {
    if (sounds) sounds->LaunchSound(name);
}
void CombatView::StopAllSamples() {
    if (sounds) sounds->StopAllSamples();
}
std::string CombatView::SpellSound(int32_t spell) {
    return spell >= 0 && size_t(spell) < db_.spells.size() ? db_.spells[size_t(spell)].soundName : "";
}

bool CombatView::PowFrames(int32_t effect, bool resetLimit) {
    const int before = screen_.refused;
    return ui::PowFrames(screen_, battle_, effect, resetLimit) && Refused(before);
}

bool CombatView::PowSettle(bool resetLimit) {
    const int before = screen_.refused;
    return ui::PowSettle(screen_, battle_, resetLimit) && Refused(before);
}

bool CombatView::SpellEffect(int32_t effect, StackRef target, int32_t delay, bool wince) {
    const int before = screen_.refused;
    return ui::SpellEffectOnStack(screen_, battle_, effect, target, delay, wince) && Refused(before);
}

bool CombatView::SpellEffectAtHex(int32_t effect, int32_t hex, int32_t delay, bool leaveLastFrame) {
    const int before = screen_.refused;
    return ui::SpellEffectOnHex(screen_, battle_, effect, hex, delay, leaveLastFrame) && Refused(before);
}

bool CombatView::TowerShotStart(int32_t archer, const StackRef& target, int32_t& sample) {
    if (archer < 0 || archer > kArrowTowers - 1) return false;
    // g_monFrameInfo[the archer's creature] (the towns' archers: creatures of the table, cranim.txt's rows).
    const int32_t kind = battle_.towers[size_t(archer)].kind;
    if (kind < 0 || size_t(kind) >= db_.creatureAnimations.size() || size_t(kind) >= db_.creatures.size()) return false;
    const game::CreatureAnimation& a = db_.creatureAnimations[size_t(kind)];
    uint8_t info[0x54] = {};
    std::memcpy(info, a.missileOffset, 12);
    std::memcpy(info + 0x0c, a.missileFrameAngles, 48);
    std::memcpy(info + 0x3c, &a.troopCountOffset, 4);
    std::memcpy(info + 0x40, &a.attackClimaxFrame, 4);
    std::memcpy(info + 0x44, &a.timeBetweenFidgets, 4);
    std::memcpy(info + 0x48, &a.walkAnimationTime, 4);
    std::memcpy(info + 0x4c, &a.attackAnimationTime, 4);
    std::memcpy(info + 0x50, &a.flightAnimationDistance, 4);
    sample = PlaySound(db_.creatures[size_t(kind)].soundName + "shot.82m");  // sprintf("%sshot.82m", prefix)
    const int before = screen_.refused;
    return ui::TowerShotStart(screen_, battle_, archer, target, info, towerArmyDir_, towerDelay_) && Refused(before);
}

bool CombatView::TowerShotEnd(int32_t archer) {
    const int before = screen_.refused;
    return ui::TowerShotEnd(screen_, battle_, archer, towerArmyDir_, towerDelay_) && Refused(before);
}

bool CombatView::CreatureCastFrames(const StackRef& self, int32_t dx, int32_t dy) {
    const int before = screen_.refused;
    return ui::CreatureCastFrames(screen_, battle_, self, dx, dy) && Refused(before);
}

bool CombatView::AnimateMissile(StackRef self, StackRef target, Random& rng) {
    const int before = screen_.refused;
    return ui::AnimateMissile(screen_, battle_, self, target, rng) && Refused(before);
}

// combatManager::processNextAction GOG 0x478d80's visible start.
bool CombatView::ActionStart(bool hasAction) {
    if (actionStart) actionStart(hasAction);
    UpdateMouseGrid(screen_, battle_, -1, true);
    battle_.gridShade.fill(0);  // memset(m_curDrawGridShade)
    // Not HD's: the reach of another stack (HdDrawReach) lies on the saved battlefield, and the grid's update below puts
    // back the acting stack's cells only, so HD leaves pieces of it on the screen while the action runs. The whole
    // battlefield anew without it (the action's guard keeps it undrawn); the pointer's next move brings it back.
    combat::StackRef& reach = combat::HdCombatHoverState().reach;
    const bool leftover = combat::HdQuickFinishOn() && !battle_.field.hidden && !reach.Null();
    if (leftover) {
        reach = combat::StackRef{};
        screen_.backgroundDrawn = 0;
    }
    if (!search || !path || !context) return false;
    const std::optional<bool> computer = combat::IsComputerAction(battle_);
    if (!computer) return false;
    const int before = screen_.refused;
    const std::optional<int32_t> changed =
        ui::UpdateGrid(screen_, battle_, false, false, *computer, *search, *path, *context);
    if (!changed) return false;
    if (*changed || leftover) DrawFrame(true, false, false, 0, true, false);
    return Refused(before);
}

bool CombatView::UpdateGrid(bool postGridIsClean, bool setupGrid) {
    if (!search || !path || !context) return h3::refusal::Note("ui/combat/combat_view.cpp: no search", __LINE__), false;
    const std::optional<bool> computer = combat::IsComputerAction(battle_);
    if (!computer) return false;
    const int before = screen_.refused;
    const std::optional<int32_t> r =
        ui::UpdateGrid(screen_, battle_, postGridIsClean, setupGrid, *computer, *search, *path, *context);
    return r && Refused(before);
}

bool CombatView::ResurrectFrames(StackRef r, int32_t raised) {
    // combatManager::resurrect's visible part: TCombatWindow::combatMessage GOG 0x472e90 (Message), playImmEffect
    // GOG 0x4b69f0 (the screen's immersion callback); its isQuickCombat GOG 0x46a4a0 is Shown() in ResurrectTarget.
    const std::string name = StackName(r, raised);
    Message(FormatText(General(raised != 1 ? kTextRiseMany : kTextRiseOne).c_str(), raised, name.c_str()), true,
            false);
    const int32_t effect = size_t(kSpellResurrection) < db_.spells.size()
                               ? db_.spells[size_t(kSpellResurrection)].animation
                               : -1;
    const int before = screen_.refused;
    return ui::ResurrectFrames(screen_, battle_, r, effect) && Refused(before);
}

bool CombatView::HeroCastStart(int32_t side, int32_t& castX, int32_t& castY) {
    const int before = screen_.refused;
    return ui::HeroCastStart(screen_, battle_, side, castX, castY) && Refused(before);
}

bool CombatView::HeroCastEnd(int32_t side) {
    const int before = screen_.refused;
    return ui::HeroCastEnd(screen_, battle_, side) && Refused(before);
}

bool CombatView::MassSpellFrames(int32_t effect, bool wince) {
    const int before = screen_.refused;
    return ui::MassSpellFrames(screen_, battle_, effect, wince) && Refused(before);
}

bool CombatView::TintFrames(const std::vector<StackRef>& targets, bool red) {
    const int before = screen_.refused;
    return ui::TintFrames(screen_, battle_, targets, red) && Refused(before);
}

bool CombatView::ArmageddonFrames(int32_t effect) {
    const int before = screen_.refused;
    return ui::ArmageddonFrames(screen_, battle_, effect) && Refused(before);
}

bool CombatView::SpellMissile(int32_t kind, int32_t x, int32_t y, const StackRef& target) {
    const int before = screen_.refused;
    return ui::SpellMissile(screen_, battle_, kind, x, y, target) && Refused(before);
}

void CombatView::SaveFizzle(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!battle_.field.hidden) screen_.ui->wm->SaveFizzleSourceX(x, y, w, h);
}

void CombatView::FizzleForward(int32_t x, int32_t y, int32_t w, int32_t h, int32_t effect) {
    if (!battle_.field.hidden) screen_.ui->wm->FizzleForwardX(x, y, w, h, effect);
}

std::string CombatView::ArtifactName(int32_t artifact) {
    return artifact >= 0 && size_t(artifact) < db_.artifacts.size() ? db_.artifacts[size_t(artifact)].name : "";
}

bool CombatView::StackAdded(const StackRef& r, bool fizzle) {
    const int before = screen_.refused;
    if (!fizzle) {
        ui::LoadStackResources(screen_, battle_, r);
        return Refused(before);
    }
    return ui::FizzleIn(screen_, battle_, r) && Refused(before);
}

bool CombatView::Bolt(const combat::BoltArgs& a, Random& rng) {
    const int before = screen_.refused;
    return ui::DoBolt(screen_, battle_, rng, a.handleResets, a.sourceX, a.sourceY, a.destX, a.destY, a.splitFrequency,
                      a.maxSplitLength, a.startThickness, a.endThickness, a.color, a.distortMin, a.distortMax,
                      a.segmentLength, a.distortAlways, a.delay) &&
           Refused(before);
}

}  // namespace h3::ui
