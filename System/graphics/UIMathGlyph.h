#pragma once
#include <stdint.h>

// Shared MSB-first masters for calculator constants. The
// editor paints all twelve rows; math/ribbon views omit blank padding.
// Keep the ink identical so an entered, stored or typeset constant never
// changes shape. Layout, foreground and background belong to the caller.
namespace ui_math_ink {
constexpr int Width=6, InfinityWidth=7, CellRows=12;
inline const uint8_t *pi() {
    static constexpr uint8_t rows[CellRows]={0,0,0,0xFC,0x48,0x48,0x48,0x48,0x48,0x84,0,0};
    return rows;
}
inline const uint8_t *infinity() {
    static constexpr uint8_t rows[CellRows]={0,0,0,0,0x6C,0x92,0x92,0x92,0x6C,0,0,0};
    return rows;
}
}
