#include "h3/core/text.h"
#include "test.h"

TEST(StrCmpI_Basics) {
    CHECK(h3::StrCmpI("ADOPBPNL.PCX", "adopbpnl.pcx") == 0);
    CHECK(h3::StrCmpI("AB01_.def", "AB01_.DEF") == 0);
    CHECK(h3::StrCmpI("A", "B") < 0);
    CHECK(h3::StrCmpI("b", "A") > 0);
    CHECK(h3::StrCmpI("AB", "ABC") < 0);
    CHECK(h3::StrCmpI("", "") == 0);
    // '_' (0x5f) is between 'Z' (0x5a) and 'a' (0x61): after lowercasing, letters are greater than '_'.
    CHECK(h3::StrCmpI("A_", "AA") < 0);
    // Bytes >= 0x80 are not case-folded ("C" locale): 'Я' (0xdf) and 'я' (0xff) differ.
    CHECK(h3::StrCmpI("\xdf", "\xff") < 0);
}
