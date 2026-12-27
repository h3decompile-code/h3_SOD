// Diff tests of QR1 reads past a table, against the image's own memory or functions: the lobby's common edition
// (QR1-T4: getCommonGameVersion GOG 0x58ea00 indexes g_gameContextFeatures 0x699240 unchecked), its condition
// texts (QR1-T5), the campaign bonus texts' cells (QR1-T2) and the hero specialty texts past the table
// (QR1-T8).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/game/database.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

namespace {
constexpr uint32_t kGetCommonGameVersion = 0x58ea00, kFeatureTable = 0x699240;  // GOG
constexpr uint32_t kFeaturesCtor = 0x4ecd00;  // GOG: static ctor of g_gameContextFeatures
constexpr uint32_t kPastFeaturesCtor = 0x4ed110;  // GOG: the static initializer of the dword after the table (0x80)
constexpr uint32_t kVideoGameStateRef = 0x69923c, kVideoGameStateInt = 0x67f554;  // GOG
constexpr uint32_t kWaitDialogActive = 0x699254;  // GOG: g_waitDialogActive, the table's version 5
constexpr size_t kPlayersOffset = 0x1064, kPlayerSize = 0x7c, kVersionOffset = 0x1c;
}  // namespace

TEST(Diff_LobbyCommonGameVersion) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    int bad = 0;
    // The stand runs only the C initializers: the C++ ones that fill the table and its neighbours are run here - kb's
    // terrain masks (two runs of ten, __xc entries 0x65e77c..0x65e7a0 and 0x65e7a8..0x65e7cc: 0x6991e8..0x69920c,
    // 0x699210..0x699238)
    // - and the g_videoGameState reference cell (0x69923c) holds the address of its int (0x67f554) as in the game
    // (the stand points it at its own int; restored at the end).
    for (uint32_t xc : {0x65e77cu, 0x65e7a8u})
        for (uint32_t k = 0; k < 10; ++k)
            ref::CallCdecl<void>(*reinterpret_cast<const uint32_t*>(uintptr_t(xc + 4 * k)));
    ref::CallCdecl<void>(kFeaturesCtor);  // g_gameContextFeatures itself (__xc 0x65e7d8)
    ref::CallCdecl<void>(kPastFeaturesCtor);  // GF-F08: the dword at 0x699250
    uint32_t* const videoRef = reinterpret_cast<uint32_t*>(uintptr_t(kVideoGameStateRef));
    const uint32_t savedVideoRef = *videoRef;
    *videoRef = kVideoGameStateInt;
    // Version 5 reads g_waitDialogActive (0x699254): 0 whenever a join is handled; an earlier test's wait box may have
    // left it set, so it is cleared for the run (restored at the end).
    uint32_t* const waitActive = reinterpret_cast<uint32_t*>(uintptr_t(kWaitDialogActive));
    const uint32_t savedWaitActive = *waitActive;
    *waitActive = 0;
    // The table's neighbours as the image holds them after its startup: one player of each version.
    for (int v = -22; v <= 8; ++v) {
        uint32_t dword;
        std::memcpy(&dword, reinterpret_cast<const void*>(uintptr_t(kFeatureTable + uint32_t(int32_t(4 * v)))), 4);
        h3::ui::menu::LobbyPlayer p;
        p.dpid = 1;
        p.version = v;
        int refused = 0;
        const int mine = h3::ui::menu::CommonGameVersion(&p, 1, &refused);
        int want = 3;
        while (want >= 0 && !((dword & 0xf) & (1u << want))) --want;
        if (v == -7) std::printf("  version -7 reads %08x (refused by ours)\n", dword);
        if (v >= 4) std::printf("  version %d reads %08x (GF-F08)\n", v, dword);
        const bool ok = v == -7 || v == 8 ? refused != 0 : want < 0 ? refused != 0 : (!refused && mine == want);
        if (!ok && bad++ < 10)
            test::Fail(__FILE__, __LINE__,
                       "version " + std::to_string(v) + ": image dword " + std::to_string(dword) + " (level " +
                           std::to_string(want) + "), ours " + std::to_string(mine) +
                           (refused ? " refused" : ""));
    }
    // Random seats (one to eight joined players, versions -22..3 and the usual ones) through the original itself.
    std::mt19937 r(0x58ea00);
    std::vector<uint8_t> window(kPlayersOffset + 8 * kPlayerSize, 0);
    int compared = 0;
    for (int c = 0; c < test::Cases(4000) && bad < 10; ++c) {
        h3::ui::menu::LobbyPlayer players[8];
        std::fill(window.begin(), window.end(), uint8_t(0));
        for (int i = 0; i < 8; ++i) {
            if (r() % 3 == 0) continue;
            players[i].dpid = 1 + r() % 1000;
            players[i].version = r() % 2 ? int32_t(r() % 4) : int32_t(r() % 26) - 22;
            uint8_t* rec = window.data() + kPlayersOffset + size_t(i) * kPlayerSize;
            std::memcpy(rec, &players[i].dpid, 4);
            std::memcpy(rec + kVersionOffset, &players[i].version, 4);
        }
        int refused = 0;
        const int mine = h3::ui::menu::CommonGameVersion(players, 8, &refused);
        if (refused) continue;  // unknown memory or no common edition (the original throws): not run on the image
        const int ref = ref::CallThis<int>(kGetCommonGameVersion, window.data());
        ++compared;
        if (ref != mine && bad++ < 10)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(c) + ": image " + std::to_string(ref) + ", ours " +
                           std::to_string(mine));
    }
    *videoRef = savedVideoRef;
    *waitActive = savedWaitActive;
    std::printf("  %d seat sets compared\n", compared);
    CHECK_EQ(bad, 0);
}

// The lobby's condition texts (QR1-T5): drawBasicMapInfo indexes g_victoryConditionDesc (0x69fb70) and
// g_lossConditionDesc (0x69fc18) with the map header's type + 1 unchecked. h3::ui::menu::ConditionText against the
// image's own .bss pointers after its earlySetup: every index ours knows must name the same text.
TEST(Diff_LobbyConditionTexts) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr uint32_t kVictoryDesc = 0x69fb70, kLossDesc = 0x69fc18;  // GOG
    int bad = 0, compared = 0, refused = 0;
    for (int loss = 0; loss < 2; ++loss) {
        for (int index = -128; index <= 128; ++index) {
            const char* mine = h3::ui::menu::ConditionText(s.port.db.texts, loss != 0, index);
            if (!mine) {
                ++refused;
                continue;
            }
            const uint32_t cell = (loss ? kLossDesc : kVictoryDesc) + uint32_t(int32_t(4 * index));
            const char* image = *reinterpret_cast<const char* const*>(uintptr_t(cell));
            const std::string want = image ? image : "<null>";  // the LOD text buffers (a heap the image owns)
            ++compared;
            if (want != mine && bad++ < 10)
                test::Fail(__FILE__, __LINE__,
                           std::string(loss ? "loss" : "victory") + " index " + std::to_string(index) + ": image '" +
                               want + "', ours '" + mine + "'");
        }
    }
    std::printf("  %d condition texts compared, %d indexes refused\n", compared, refused);
    CHECK_EQ(bad, 0);
}

// The campaign bonus texts' cells past their tables (QR1-T2) against the image's own memory after its start:
// g_secondarySkillLevels[level - 1] (0x6a7570), akSSkillTraits[skill].m_name (0x698cf0, 0x10-byte rows) and
// akSpellTraits[spell].m_name (0x685450 + 0x10, 0x88-byte rows), each for 0..255. Every cell ours knows must hold the
// same text (or a 0 where ours gives a null name).
TEST(Diff_CampaignBonusCells) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr uint32_t kSkillLevels = 0x6a7570, kSkillTraits = 0x698cf0, kSpellNames = 0x685450 + 0x10;  // GOG
    const h3::game::GameDatabase& db = s.port.db;
    int bad = 0, compared = 0, refused = 0;
    auto cell = [](uint32_t va) { return *reinterpret_cast<const char* const*>(uintptr_t(va)); };
    auto check = [&](const std::string& what, const char* image, bool known, const char* mine) {
        if (!known) {
            ++refused;
            return;
        }
        ++compared;
        const bool same = mine ? image && std::string(image) == mine : image == nullptr;
        if (!same && bad++ < 12)
            test::Fail(__FILE__, __LINE__,
                       what + ": image '" + (image ? image : "(null)") + "', ours '" + (mine ? mine : "(null)") + "'");
    };
    for (int v = 0; v < 256; ++v) {
        const std::optional<const char*> level = h3::ui::menu::SkillLevelNameCell(db.texts, v);
        check("level " + std::to_string(v), cell(kSkillLevels + uint32_t(int32_t(4 * (v - 1)))), level.has_value(),
              level.value_or(nullptr));
        const std::optional<const char*> skill = h3::ui::menu::SkillNameCell(db, v);
        check("skill " + std::to_string(v), cell(kSkillTraits + 0x10 * uint32_t(v)), skill.has_value(),
              skill.value_or(nullptr));
        const h3::game::PortraitRef spell = h3::game::SpellNameAt(db, v);
        check("spell " + std::to_string(v), cell(kSpellNames + 0x88 * uint32_t(v)),
              spell.kind != h3::game::PortraitKind::Fault,
              spell.kind == h3::game::PortraitKind::Name ? spell.name.c_str() : nullptr);
    }
    std::printf("  %d cells compared, %d refused by ours\n", compared, refused);
    CHECK_EQ(bad, 0);
}

// The hero specialty texts of rows 156..255 (QR1-T8): g_heroSpecificAbilities[id]'s short text (+0x1c) and
// description (+0x24) past the 156 rows, ours (ExtendSpecialtiesPastTable) against the image's char* there after its
// start. Ours Name must be the same text, Null a 0; ours Fault (a refusal) is counted.
TEST(Diff_HeroSpecialtyPastTexts) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const std::vector<h3::game::HeroSpecialty>& rows = s.port.db.heroSpecialties;
    CHECK_EQ(int(rows.size()), h3::game::kSpecialtyRowsWithPast);
    if (int(rows.size()) != h3::game::kSpecialtyRowsWithPast) return;
    const uint8_t* table = reinterpret_cast<const uint8_t*>(
        uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(ref::Addr{0x679c80u, 0}))));  // the reference cell
    int bad = 0, names = 0, nulls = 0, refused = 0;
    for (int r = h3::game::kHeroCount; r < h3::game::kSpecialtyRowsWithPast; ++r) {
        for (int k = 0; k < 2; ++k) {
            const h3::game::PortraitRef& mine = k ? rows[size_t(r)].descriptionPast : rows[size_t(r)].shortPast;
            uint32_t p;
            std::memcpy(&p, table + size_t(r) * 0x28 + (k ? 0x24 : 0x1c), 4);
            if (mine.kind == h3::game::PortraitKind::Fault) {
                ++refused;
                continue;
            }
            const char* image = reinterpret_cast<const char*>(uintptr_t(p));
            const bool same = mine.kind == h3::game::PortraitKind::Null ? p == 0 : p != 0 && mine.name == image;
            names += mine.kind == h3::game::PortraitKind::Name;
            nulls += mine.kind == h3::game::PortraitKind::Null;
            if (!same && bad++ < 12)
                test::Fail(__FILE__, __LINE__,
                           "row " + std::to_string(r) + (k ? " description" : " short") + ": image '" +
                               (p ? std::string(image) : std::string("(null)")) + "', ours '" + mine.name + "'");
        }
    }
    std::printf("  specialty texts past the table: %d names, %d null, %d refused\n", names, nulls, refused);
    CHECK_EQ(bad, 0);
}
