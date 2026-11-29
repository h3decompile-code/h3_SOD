#include "h3/core/text.h"

namespace h3 {

int StrCmpI(const char* a, const char* b) {
    unsigned char f, l;
    do {
        f = static_cast<unsigned char>(*a++);
        l = static_cast<unsigned char>(*b++);
        if (f >= 'A' && f <= 'Z') f = static_cast<unsigned char>(f + ('a' - 'A'));
        if (l >= 'A' && l <= 'Z') l = static_cast<unsigned char>(l + ('a' - 'A'));
    } while (f && f == l);
    return static_cast<int>(f) - static_cast<int>(l);
}

}  // namespace h3
