#pragma once
#include <stdint.h>
class UI_Display;
namespace plot_paper {
constexpr int left=0,right=255,top=14,bottom=111;
inline int nearest(double v) {
    // Cancellation in clipped high-dynamic-range segments can overshoot.
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
}
void stroke(UI_Display*,double x0,double y0,double x1,double y1,
            double xmin,double xmax,double ymin,double ymax,
            double sx,double sy,uint8_t gray,bool thick);
}
