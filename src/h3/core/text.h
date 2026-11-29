#pragma once
// String functions with the behaviour of the game's CRT (MSVC 6, static CRT in Heroes3.exe).

namespace h3 {

// The game CRT's _strcmpi in the "C" locale: A-Z are lowercased, other bytes (including cp1251 Cyrillic) are compared
// as is, as unsigned char. The sign of the result matches the original.
// TODO: check whether the game calls setlocale (then _strcmpi takes the branch with locale tables).
// Reference: h3::strcmpi in Heroes3.exe (called from the LOD lookup 0x4faa10).
int StrCmpI(const char* a, const char* b);

}  // namespace h3
