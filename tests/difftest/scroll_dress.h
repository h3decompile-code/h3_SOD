#pragma once
// HD.UI.Ext.SpellScroll's runs on the HD stand (H3_HD_OPTIONS=modfiles=1,HD.UI.Ext.SpellScroll=1): more spell scrolls
// on the heroes of the window tests, from a stream of their own. Without the setting nothing is drawn or changed, but
// H3_SCROLLS=1 gives the same scrolls to a run without it.
#include <cstdlib>
#include <random>

#include "h3/game/hero_artifacts.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/mod/options.h"

namespace scrolldress {

constexpr int kScroll = 1, kSpells = 70, kFirstMisc = 9, kMiscShown = 4;

inline void Dress(h3::game::HeroState& h, const h3::game::HeroTables& t, const h3::game::HeroWorld& w) {
    static const bool always = std::getenv("H3_SCROLLS") != nullptr;  // the scrolls without HD, too
    if (!always && !h3::mod::Current().hd.spellScroll) return;
    static std::mt19937 r(0x5b4db200);
    const auto scroll = [] { return h3::game::HeroArtifact{kScroll, int32_t(r() % kSpells)}; };
    for (int slot = kFirstMisc; slot < kFirstMisc + kMiscShown; ++slot) {
        if (r() % 3) continue;
        if (h.bodyArtifacts[slot].id != -1) h3::game::RemoveArtifact(h, slot, t);
        h3::game::EquipArtifact(h, scroll(), slot, t, w);
    }
    if (r() % 3 == 0) h3::game::EquipArtifact(h, scroll(), -1, t, w);
    for (h3::game::HeroArtifact& a : h.backpack)
        if (a.id > 0 && r() % 3 == 0) a = scroll();
}

}  // namespace scrolldress
