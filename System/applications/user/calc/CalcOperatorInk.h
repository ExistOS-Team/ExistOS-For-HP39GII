#pragma once
// Include after the complete UI_Display declaration.

namespace calc_operator_ink {
/* Tall curved vector integral sign ∫ inside [x..x+7, y0..y1] */
inline void drawIntegralSign(UI_Display *disp, int x, int y0, int y1, uint8_t col) {
    if (y1 - y0 < 12) y1 = y0 + 12;
    int stem_x = x + 3;
    /* Top-right hook */
    disp->draw_point((uint32_t)(stem_x + 3), (uint32_t)(y0 + 1), col);
    disp->draw_point((uint32_t)(stem_x + 2), (uint32_t)y0, col);
    disp->draw_point((uint32_t)(stem_x + 1), (uint32_t)y0, col);
    disp->draw_point((uint32_t)(stem_x + 1), (uint32_t)(y0 + 1), col);
    /* Vertical stem (slight italic lean) */
    disp->draw_vline(stem_x + 1, y0 + 1, y0 + 3, col);
    disp->draw_vline(stem_x, y0 + 3, y1 - 3, col);
    disp->draw_vline(stem_x - 1, y1 - 3, y1 - 1, col);
    /* Bottom-left hook */
    disp->draw_point((uint32_t)(stem_x - 1), (uint32_t)y1, col);
    disp->draw_point((uint32_t)(stem_x - 2), (uint32_t)y1, col);
    disp->draw_point((uint32_t)(stem_x - 3), (uint32_t)(y1 - 1), col);
}

/* Vector Sigma ∑ or Pi ∏ centered at [x..x+w-1, y0..y1] */
inline void drawBigOp(UI_Display *disp, int x, int y0, int w, int h, bool is_prod, uint8_t col) {
    int y1 = y0 + h - 1;
    int x1 = x + w - 1;
    if (is_prod) {
        disp->draw_hline(x, x1, y0, col);
        disp->draw_vline(x + 2, y0, y1, col);
        disp->draw_vline(x1 - 2, y0, y1, col);
        disp->draw_hline(x + 1, x + 3, y1, col);
        disp->draw_hline(x1 - 3, x1 - 1, y1, col);
    } else {
        int mid = y0 + h / 2;
        disp->draw_hline(x, x1, y0, col);
        disp->draw_point((uint32_t)x1, (uint32_t)(y0 + 1), col);
        disp->draw_line((uint32_t)x, (uint32_t)y0, (uint32_t)(x + w / 2), (uint32_t)mid, col);
        disp->draw_line((uint32_t)(x + w / 2), (uint32_t)mid, (uint32_t)x, (uint32_t)y1, col);
        disp->draw_hline(x, x1, y1, col);
        disp->draw_point((uint32_t)x1, (uint32_t)(y1 - 1), col);
    }
}

}
