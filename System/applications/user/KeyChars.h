#pragma once

#include <stdint.h>
#include "keyboard_gii39.h"

// The keyboard encodes a physical row in its top bits and a column in the low three.
// The same immutable legend drives Calc, Python, Workbench and file dialogs.
#if defined(__arm__) && defined(__GNUC__)
__attribute__((noinline,noclone))
#endif
inline char mapAlphaChar(uint32_t key, bool upper) {
    static constexpr char legends[][8] = {
        {0,   0,   0,   'd'},           // row 2
        {'a', 0,   'c'},                // row 3
        {'e', 'b', 'g', 'h', 'i'},      // row 4
        {'j', 'f', 'l', 'm', 'n'},      // row 5
        {'o', 'k', 'q', 'r', 's'},      // row 6
        {0,   'p', 'u', 'v', 'w'},      // row 7
        {0,   't', 'y', 'z', ' '},      // row 8
        {'"', 'x', ':', ';'}            // row 9
    };
    const uint32_t offset=key-(2U<<3);
    if(offset>=sizeof(legends))return 0;
    const char ch=legends[offset>>3][offset&7];
    return upper && ch>='a' && ch<='z' ? char(ch-'a'+'A') : ch;
}
