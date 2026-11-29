#pragma once
// Game CRT functions (static MSVC 6 CRT in Heroes3.exe) whose behaviour matters for 1-to-1 fidelity.
// Reference is ENG SoD 3.2 HD (RUS in parentheses): atoi 0x6184d9 (0x617569) -> atol 0x61844e (0x6174de).

#include <cstdint>

namespace h3 {

// atoi/atol in the "C" locale: skips whitespace (0x09..0x0D, 0x20), optional sign, digits; overflow wraps modulo
// 2^32 (unchecked), bytes >= 0x80 are neither whitespace nor digits.
int Atoi(const char* s);

// atof 0x619366 (0x6183f6): exact port of the MSVC 6 chain _fltin2 -> __strgtold12 -> __mtold12 -> __multtenpow12
// (___ld12mul, 12-byte long double) -> _ld12tod/_ld12cvt. Grammar: [+-] digits [. digits] [eEdD [+-] digits],
// separator '.' ("C" locale); up to 24 significant digits (the 25th only "rounds" the 24th). The result is not always
// the nearest double: exact halves round down, the bit after the half does not take part in the "tie", the mantissa
// is truncated to 64 bits before multiplying by 10^n. Nothing parsed -> +0.0; overflow -> ±inf, underflow -> ±0.
double Atof(const char* s);

// _ftol 0x617f94 (0x617034): FISTP m64 with truncation toward zero, EAX gets the low 32 bits. NaN and values outside
// int64 give the "indefinite" 0x8000000000000000, i.e. 0. The argument is the x87 value at 53-bit precision (as on the
// test stand).
int32_t Ftol(double x);

}  // namespace h3
