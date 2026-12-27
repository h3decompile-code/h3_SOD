#pragma once
// A battle view that draws nothing and records the pointer calls: h3_game's hidden battle has the host's view.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/combat/battle_view.h"
#include "h3/core/random.h"

class PointerView : public h3::combat::BattleView {
public:
    std::vector<std::string> calls;
    void ShowPointer() override { calls.push_back("show 0"); }
    void HidePointer() override { calls.push_back("hide"); }
    bool SetupAnimation(h3::combat::StackRef) override { return true; }
    bool PlayAnimation(h3::combat::StackRef, int32_t, int32_t, int32_t) override { return true; }
    int32_t SequenceFrames(h3::combat::StackRef, int32_t) override { return 0; }
    bool ValidSequence(h3::combat::StackRef, int32_t) override { return false; }
    void DrawFrame(bool, bool, bool, int32_t, bool, bool) override {}
    void NullExtent() override {}
    void StepStart() override {}
    void PlaySample(h3::combat::StackRef, int32_t) override {}
    void StopSample(h3::combat::StackRef, int32_t) override {}
    void WaitSample(h3::combat::StackRef, int32_t) override {}
    bool HasSample(h3::combat::StackRef, int32_t) override { return false; }
    void Delay(int32_t) override {}
    uint32_t time = 0;
    uint32_t Time() override { return time; }
    void ComputeMaxExtent() override {}
    float SpeedMod() override { return 1.0f; }
    void DoorFrames(bool, int32_t*) override {}
    h3::combat::CombatSearch* SearchArray() override { return nullptr; }
    bool FlyFrames(h3::combat::StackRef, int32_t) override { return true; }
    void Message(const std::string&, bool, bool) override {}
    void DamageMessage(const std::string&, int32_t, int32_t, h3::combat::StackRef, int32_t) override {}
    void SpellDamageMessage(h3::combat::StackRef, int32_t, int32_t) override {}
    std::string GeneralText(int32_t) override { return {}; }
    bool SpellEffect(int32_t, h3::combat::StackRef, int32_t, bool) override { return true; }
    bool SpellEffectAtHex(int32_t, int32_t, int32_t, bool) override { return true; }
    bool AnimateMissile(h3::combat::StackRef, h3::combat::StackRef, h3::Random&) override { return true; }
    std::string StackName(h3::combat::StackRef, int32_t) override { return {}; }
    std::string SpellName(int32_t) override { return {}; }
    std::string MoatName(int32_t) override { return {}; }
    int32_t PlaySound(const std::string&) override { return -1; }
    void WaitSound(int32_t) override {}
    void LaunchSound(const std::string&) override {}
    std::string SpellSound(int32_t) override { return {}; }
    bool PowFrames(int32_t, bool) override { return true; }
    bool PowSettle(bool) override { return true; }
    bool ResurrectFrames(h3::combat::StackRef, int32_t) override { return true; }
};
