#include "CalcPlotPaper.h"
#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"
#include <math.h>
#ifdef __arm__
#define PAPER_DRAW_FAST __attribute__((target("arm"),optimize("O2")))
#else
#define PAPER_DRAW_FAST
#endif
namespace plot_paper {


__attribute__((noinline)) PAPER_DRAW_FAST void
stroke(UI_Display *disp,
                       double x0, double y0, double x1, double y1,
                       double x_min, double x_max, double y_min, double y_max,
                       double x_scale, double y_scale,
                       uint8_t col, bool thick) {
    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) return;
    if ((y0 < y_min && y1 < y_min) || (y0 > y_max && y1 > y_max)) return;
    if ((x0 < x_min && x1 < x_min) || (x0 > x_max && x1 > x_max)) return;

    double dx = x1 - x0;
    double dy = y1 - y0;
    double t0 = 0.0;
    double t1 = 1.0;

    auto clipTest = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };

    // Liang-Barsky is only needed on axes with an outside endpoint.
    // In-view segments dominate dense plots; each skipped pair saves up
    // to two software double divisions on ARM926. Keep the same endpoint
    // reconstruction and rounding for pixel-identical output.
    const bool clip_x = x0 < x_min || x1 < x_min || x0 > x_max || x1 > x_max;
    const bool clip_y = y0 < y_min || y1 < y_min || y0 > y_max || y1 > y_max;
    if ((clip_x && (!clipTest(-dx, x0 - x_min) || !clipTest(dx, x_max - x0))) ||
        (clip_y && (!clipTest(-dy, y0 - y_min) || !clipTest(dy, y_max - y0)))) {
        return;
    }

    double cx0 = x0 + t0 * dx;
    double cy0 = y0 + t0 * dy;
    double cx1 = x0 + t1 * dx;
    double cy1 = y0 + t1 * dy;

    int px0 = left + nearest((cx0 - x_min) * x_scale);
    int py0 = top + nearest((y_max - cy0) * y_scale);
    int px1 = left + nearest((cx1 - x_min) * x_scale);
    int py1 = top + nearest((y_max - cy1) * y_scale);

    if (px0 < left) px0 = left;
    if (px0 > right) px0 = right;
    if (px1 < left) px1 = left;
    if (px1 > right) px1 = right;
    if (py0 < top) py0 = top;
    if (py0 > bottom) py0 = bottom;
    if (py1 < top) py1 = top;
    if (py1 > bottom) py1 = bottom;

    if (px0 == px1 && py0 == py1) {
        disp->draw_point((uint32_t)px0, (uint32_t)py0, col);
        if (thick && py0 + 1 <= bottom) {
            disp->draw_point((uint32_t)px0, (uint32_t)(py0 + 1), col);
        }
        return;
    }

    disp->draw_line((uint32_t)px0, (uint32_t)py0, (uint32_t)px1, (uint32_t)py1, col);
    if (thick) {
        int adx = (px1 >= px0) ? (px1 - px0) : (px0 - px1);
        int ady = (py1 >= py0) ? (py1 - py0) : (py0 - py1);
        if (adx >= ady) {
            int oy = (py0 + 1 <= bottom && py1 + 1 <= bottom) ? 1 : -1;
            disp->draw_line((uint32_t)px0, (uint32_t)(py0 + oy),
                            (uint32_t)px1, (uint32_t)(py1 + oy), col);
        } else {
            int ox = (px0 + 1 <= right && px1 + 1 <= right) ? 1 : -1;
            disp->draw_line((uint32_t)(px0 + ox), (uint32_t)py0,
                            (uint32_t)(px1 + ox), (uint32_t)py1, col);
        }
    }
}

}
