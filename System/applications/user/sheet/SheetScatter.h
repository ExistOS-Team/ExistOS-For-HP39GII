#pragma once
#include "SheetModel.h"

class UI_Display;

namespace sheet {
// Allocated only while a scatter plot is visible. 0 is not a graph x.
// Keep projected points and the 32 opaque pixels of the 9x9 outline;
// neither an extra framebuffer nor a copy of the workbook is needed.
struct ScatterTrace {
    struct Point { uint8_t x,y; };
    Point points[Rows];
    uint8_t under[32];
    uint32_t changed;
    uint16_t row;
    Point mark;
    void restore(UI_Display *d) const;
    void draw(UI_Display *d, unsigned n, unsigned selected);
};
static_assert(sizeof(ScatterTrace)<=552, "scatter trace memory budget");
} // namespace sheet
