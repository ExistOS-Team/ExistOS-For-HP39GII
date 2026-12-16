#pragma once
#include "keyboard_gii39.h"

// Apps number row is a restrained shortcut strip to the calculator study lab;
// it never injects events into the hardware FIFO. 1/2/3 remain Calc/Py/3D;
// Parametric/Polar curves live inside 2D PLOT/SYMB mode switching.
// Keep these definitions out of the interactive Calc and Python editors.
namespace appsdeck {
struct Spot {
    const char *label;
    unsigned char hardware, study;
};
static constexpr unsigned count=6;
static constexpr Spot tool[count]={
    {"4 Lab",  KEY_4,KEY_4}, // sentinel: show the whole lab menu
    {"5 Unit", KEY_5,KEY_1},
    {"6 Base", KEY_6,KEY_3},
    {"7 Solv", KEY_7,KEY_7},
    {"8 Prob", KEY_8,KEY_8},
    {"9 Cpx",  KEY_9,KEY_9}
};
inline unsigned route(unsigned key) {
    for (const auto &x:tool) if (x.hardware==key) return x.study;
    return 0;
}
inline int left(unsigned i){ return 3+int(i)*42; }
}
