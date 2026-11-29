// Game data diff tests: CRT atoi (h3/core/crt.h) and the creature table from crtraits.txt (h3/game/creatures.h).
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/core/crt.h"
#include "h3/game/creatures.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kAtoi = {0x6184d9, 0x617569};             // cdecl(const char*)
constexpr ref::Addr kAtof = {0x619366, 0x6183f6};             // cdecl(const char*) -> double (ST0)
constexpr ref::Addr kFtol = {0x617f94, 0x617034};             // _ftol: ST0 -> EDX:EAX
constexpr ref::Addr kInitCreatures = {0x47abc0, 0x47b240};    // fastcall() -> u8: InitializeCreatureTypeTraitsTable
constexpr ref::Addr kCreatureTable = {0x6703b8, 0x66f3d8};    // 150 x 0x74
}  // namespace a

std::string RandomNumberish(std::mt19937& rng) {
    static const char kAlpha[] = " \t\n\v\f\r+-0123456789x.\x80\xa0\xff";
    std::string s;
    const int n = int(rng() % 16);
    for (int i = 0; i < n; ++i) {
        if (rng() % 3) s += char('0' + rng() % 10);
        else s += kAlpha[rng() % (sizeof(kAlpha) - 1)];
    }
    if (rng() % 8 == 0) s = std::string(rng() % 4, ' ') + (rng() % 2 ? "-" : "+") + std::to_string(rng()) + std::to_string(rng());
    return s;
}
}  // namespace

TEST(Diff_Crt_Atoi) {
    std::mt19937 rng(51);
    int bad = 0, n = 0;
    for (; n < 200000; ++n) {
        const std::string s = RandomNumberish(rng);
        const int theirs = ref::CallCdecl<int>(a::kAtoi, s.c_str());
        const int ours = h3::Atoi(s.c_str());
        if (theirs != ours && bad++ < 5) test::Fail(__FILE__, __LINE__, "'" + s + "': " + std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    std::printf("  compared %d strings\n", n);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Creatures) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    const bool eng = ref::CurrentBuild() != ref::Build::Rus;  // an English build (GOG or ENG HD)
    const std::string exePath = ref::ExePath();
    ExeImage exe;
    CHECK(exe.Open(exePath));
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    const int mode = 3;  // the installed game
    ref::SetRefMode(mode);

    // Our side: the table from the same exe and crtraits.txt via our loader.
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = mode;
    TextTableResource* t = LoadTextTable(ctx, "crtraits.txt");
    CHECK(t != nullptr);
    if (!t) return;
    std::vector<h3::game::CreatureInfo> mine;
    CHECK(h3::game::LoadCreatureTable(exe, a::kCreatureTable, t->table, mine));
    cache.Release(t);

    // Reference: the game's initializer writes directly into the image's table.
    const uint8_t ok = ref::CallFast<uint8_t>(a::kInitCreatures);
    CHECK_EQ(int(ok), 1);
    int bad = 0;
    const uint8_t* base = reinterpret_cast<const uint8_t*>(uint32_t(a::kCreatureTable));
    for (int i = 0; i < h3::game::kCreatureCount && i < int(mine.size()); ++i) {
        const uint8_t* e = base + i * 0x74;
        auto u32 = [&](int off) { uint32_t v; std::memcpy(&v, e + off, 4); return v; };
        auto str = [&](int off) { const char* p = reinterpret_cast<const char*>(u32(off)); return std::string(p ? p : ""); };
        const h3::game::CreatureInfo& c = mine[i];
        bool same = int32_t(u32(0)) == c.town && int32_t(u32(4)) == c.level && str(8) == c.soundName && str(0xc) == c.defName &&
                    u32(0x10) == c.flags && str(0x14) == c.nameSingular && str(0x18) == c.namePlural && str(0x1c) == c.description;
        for (int r = 0; r < 7; ++r) same = same && int32_t(u32(0x20 + 4 * r)) == c.cost[r];
        const int32_t ints[] = {c.fightValue, c.aiValue, c.grow, c.hordeGrow, c.hitPoints, c.speed, c.attack, c.defence,
                                c.damageLow, c.damageHigh, c.shots, c.spellCharges, c.advMapLow, c.advMapHigh};
        for (int k = 0; k < 14; ++k) same = same && int32_t(u32(0x3c + 4 * k)) == ints[k];
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "creature " + std::to_string(i) + " " + c.nameSingular);
    }
    std::printf("  compared %zu creatures (e.g. #0 \"%s\", HP %d)\n", mine.size(), mine.empty() ? "" : mine[0].nameSingular.c_str(),
                mine.empty() ? 0 : mine[0].hitPoints);
    CHECK_EQ(bad, 0);
}

namespace {
// Strings for atof: "realistic" (as in the game's TXT) and "hard" (long mantissas, large exponents, d-exponent).
std::string RandomFloatish(std::mt19937& rng, bool hard) {
    std::string s;
    if (rng() % 6 == 0) s += std::string(rng() % 3, ' ');
    if (rng() % 4 == 0) s += rng() % 2 ? '-' : '+';
    const int intDigits = hard ? int(rng() % 30) : int(rng() % 4);
    for (int i = 0; i < intDigits; ++i) s += char('0' + rng() % 10);
    if (rng() % 3) {
        s += rng() % 10 == 0 ? ',' : '.';
        const int frac = hard ? int(rng() % 30) : int(rng() % 4);
        for (int i = 0; i < frac; ++i) s += char('0' + rng() % 10);
    }
    if (hard ? rng() % 2 : rng() % 6 == 0) {
        static const char kE[] = "eEdD";
        s += kE[rng() % 4];
        if (rng() % 2) s += rng() % 2 ? '-' : '+';
        const int ed = int(rng() % 4);
        for (int i = 0; i < ed; ++i) s += char('0' + rng() % 10);
    }
    if (rng() % 5 == 0) s += "x1";
    return s;
}

// Edge cases: exponents near the bounds of double (±308, denormals down to 1e-324), long double (±4932) and
// the ±5200 cutoffs, long mantissas (24/25 digits), bytes >= 0x80 and spaces inside.
std::string RandomFloatEdge(std::mt19937& rng) {
    static const int kExp[] = {0, 15, 16, 22, 23, 296, 307, 308, 309, -307, -308, -309, -320, -323, -324, -325, -340,
                               4931, 4932, 4933, -4931, -4950, -4951, -4970, 5199, 5200, 5201, -5199, -5200, -5201};
    std::string s = rng() % 2 ? "-" : "";
    const int digits = 1 + int(rng() % 30);
    for (int i = 0; i < digits; ++i) s += char('0' + (i == 0 ? 1 + rng() % 9 : rng() % 10));
    if (rng() % 3 == 0) s.insert(s.size() - rng() % digits, ".");
    const int e = kExp[rng() % (sizeof(kExp) / sizeof(kExp[0]))] - int(rng() % 3) * (digits - 1) / 2;
    s += "e" + std::to_string(e);
    if (rng() % 10 == 0) s[rng() % s.size()] = char(0x80 + rng() % 0x80);
    if (rng() % 10 == 0) s.insert(rng() % s.size(), " ");
    return s;
}
}  // namespace

namespace {
int32_t RefFtol(uint32_t addr, double x) {
    int32_t r;
    __asm {
        fld x
        call addr
        mov r, eax
    }
    return r;
}
}  // namespace

TEST(Diff_Crt_Ftol) {
    std::mt19937 rng(53);
    std::vector<double> xs = {0.0, -0.0, 0.5, -0.5, 1.0, -1.0, 2147483647.0, 2147483648.0, -2147483648.0, -2147483649.0,
                              4294967296.0, 4294967297.5, 9223372036854775807.0, 9223372036854775808.0,
                              -9223372036854775808.0, -9223372036854777856.0, 1e300, -1e300};
    xs.push_back(std::numeric_limits<double>::infinity());
    xs.push_back(-std::numeric_limits<double>::infinity());
    xs.push_back(std::numeric_limits<double>::quiet_NaN());
    for (int i = 0; i < test::Cases(100000); ++i) {
        uint64_t bits = (uint64_t(rng()) << 32) | rng();
        double d;
        std::memcpy(&d, &bits, 8);
        xs.push_back(i % 2 ? d : std::ldexp(double(int32_t(rng())) / 65536.0, int(rng() % 80)));
    }
    int bad = 0;
    for (double x : xs) {
        const int32_t theirs = RefFtol(a::kFtol, x), ours = h3::Ftol(x);
        if (theirs != ours && bad++ < 5) test::Fail(__FILE__, __LINE__, std::to_string(x) + ": " + std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    std::printf("  compared %zu values\n", xs.size());
    CHECK_EQ(bad, 0);
}

TEST(Diff_Crt_Atof) {
    static const char* kFixed[] = {"", "-", "+", ".", "-.", "0", "-0", "-0.0e5", "1e", "1e+", "1e-", "1d5", "1D-5",
                                   "9007199254740993", "9007199254740992.5", "9007199254740993.0000000001",
                                   "9984515133542203", "48041086595444476", "2.2250738585072011e-308",
                                   "2.2250738585072014e-308", "4.9406564584124654e-324", "2.4703282292062327e-324",
                                   "1.7976931348623157e308", "1.7976931348623159e308", "1e5200", "1e5201", "1e-5200",
                                   "1e-5201", "999999999999999999999999", "9999999999999999999999999",
                                   "0.000000000000000000000000000001", "123456789012345678901234567890e-10",
                                   " \t\v\f\r\n12", "\xa0" "12", "12,5", "0x10", "1.5.5", "1e0005", "1e00", "00012.0100"};
    int badFixed = 0;
    for (const char* s : kFixed) {
        const double theirs = ref::CallCdecl<double>(a::kAtof, s);
        const double ours = h3::Atof(s);
        if (std::memcmp(&theirs, &ours, sizeof(double)) != 0 && badFixed++ < 4)
            test::Fail(__FILE__, __LINE__, std::string("'") + s + "': " + std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    std::mt19937 rng(52);
    int bad[3] = {}, n = 0;
    for (int kind = 0; kind < 3; ++kind)
        for (int i = 0; i < 100000; ++i, ++n) {
            const std::string s = kind == 2 ? RandomFloatEdge(rng) : RandomFloatish(rng, kind == 1);
            const double theirs = ref::CallCdecl<double>(a::kAtof, s.c_str());
            const double ours = h3::Atof(s.c_str());
            if (std::memcmp(&theirs, &ours, sizeof(double)) != 0 && bad[kind]++ < 4)
                test::Fail(__FILE__, __LINE__, "'" + s + "': " + std::to_string(theirs) + " vs " + std::to_string(ours));
        }
    std::printf("  compared %d strings, mismatches: fixed %d, normal %d, hard %d, edge %d\n",
                n + int(sizeof(kFixed) / sizeof(kFixed[0])), badFixed, bad[0], bad[1], bad[2]);
    CHECK_EQ(badFixed, 0);
    CHECK_EQ(bad[0], 0);
    CHECK_EQ(bad[1], 0);
    CHECK_EQ(bad[2], 0);
}
