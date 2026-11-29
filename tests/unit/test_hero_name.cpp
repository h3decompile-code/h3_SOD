// game::HeroNameAsRead / HeroNameText (h3/game/hero_state.h): a hero's name as the original's unbounded strlen reads
// it from the 0x492-byte record (re/notes/oor-hero-names.md). The diff test over the image is
// tests/difftest/diff_hero_names.cpp.
#include <cstring>
#include <optional>
#include <string>

#include "h3/game/hero_state.h"
#include "test.h"

using namespace h3::game;

namespace {

void SetName(HeroState& h, const char* bytes, size_t n) {
    std::memset(h.name, 0, sizeof h.name);
    std::memcpy(h.name, bytes, n);
}

}  // namespace

TEST(HeroName_FieldsCoverRecord) {
    // Every byte of the record but the biography belongs to a field, so the bytes after the name are all known.
    std::string covered(kHeroStateSize, '\0');
    for (const HeroField& f : HeroFields())
        for (uint32_t k = 0; k < f.size; ++k) covered[f.offset + k]++;
    for (uint32_t k = 0; k < kHeroStateSize; ++k) {
        const bool bio = k >= kHeroBiographyOffset && k < kHeroBiographyOffset + 16;
        CHECK_EQ(int(covered[k]), bio ? 0 : 1);
    }
}

TEST(HeroName_TerminatorInside) {
    HeroState h;
    SetName(h, "Orrin", 5);
    h.heroClass = 0x08;
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("Orrin"));
    CHECK(HeroNameText(h) == "Orrin");
    SetName(h, "", 0);
    CHECK(HeroNameAsRead(h) == std::optional<std::string>(""));
}

TEST(HeroName_TerminatorAt12) {
    HeroState h;
    SetName(h, "ABCDEFGHIJKL", 12);  // 12 letters, name[12] = 0
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("ABCDEFGHIJKL"));
}

TEST(HeroName_IntoHeroClass) {
    HeroState h;
    SetName(h, "ABCDEFGHIJKLM", 13);  // no NUL in 13 bytes
    h.heroClass = 0x08;               // bytes 08 00 00 00: one more byte, as Diff_CombatStart's drained hero
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("ABCDEFGHIJKLM\x08"));
    h.heroClass = 0;  // the class's first byte is the terminator
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("ABCDEFGHIJKLM"));
    h.heroClass = 0x00313233;  // "321" then NUL inside the class dword
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("ABCDEFGHIJKLM321"));
}

TEST(HeroName_IntoLaterFields) {
    HeroState h;
    SetName(h, "ABCDEFGHIJKLM", 13);
    h.heroClass = 0x44434241;  // "ABCD"
    h.picture = 'p';           // +0x34
    h.destX = 0x00007878;      // +0x35: "xx" then NUL
    CHECK(HeroNameAsRead(h) == std::optional<std::string>("ABCDEFGHIJKLMABCDpxx"));
}

TEST(HeroName_PastTheRecordIsUnknown) {
    // Every byte from +0x23 to the biography non-zero: the read reaches the VC6 string's unknown bytes.
    HeroState h;
    uint8_t b[kHeroStateSize];
    HeroToBytes(h, b);
    std::memset(b + kHeroNameOffset, 0x41, kHeroBiographyOffset - kHeroNameOffset);
    HeroFromBytes(b, h);
    CHECK(!HeroNameAsRead(h).has_value());
    CHECK_EQ(HeroNameText(h).size(), size_t(kHeroBiographyOffset - kHeroNameOffset));
    // One NUL just before the biography: known.
    b[kHeroBiographyOffset - 1] = 0;
    HeroFromBytes(b, h);
    const std::optional<std::string> s = HeroNameAsRead(h);
    CHECK(s.has_value());
    CHECK_EQ(s->size(), size_t(kHeroBiographyOffset - 1 - kHeroNameOffset));
}
