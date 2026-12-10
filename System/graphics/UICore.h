#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "UI_Config.h"
#include "UI_Language.h"
#include "ui_hanzi12.h"

extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char orp_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];
extern "C" uint8_t *SystemGetSharedUiBuffer(void);

#ifdef __cplusplus

typedef struct UI_Rect {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} UI_Rect;

class UI_Display {
private:
    uint8_t *disp_buf;
    bool owns_buf;
    int disp_w, disp_h, disp_stride;
    int batch_depth;
    int dirty_x0, dirty_y0, dirty_x1, dirty_y1;
    int clip_x0, clip_y0, clip_x1, clip_y1;
    void (*drawf)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

    static inline uint8_t pack_pair(uint8_t c) {
        uint8_t nib = (uint8_t)(c >> 4);
        return (uint8_t)((nib << 4) | nib);
    }

    inline void buf_set(int x, int y, uint8_t c) {
        if (disp_buf != NULL &&
            x >= clip_x0 && y >= clip_y0 &&
            x <= clip_x1 && y <= clip_y1) {
            uint8_t nib = (uint8_t)(c >> 4);
            uint8_t &b = this->disp_buf[(x >> 1) + y * this->disp_stride];
            if (x & 1) {
                b = (uint8_t)((b & 0xF0U) | nib);
            } else {
                b = (uint8_t)((b & 0x0FU) | (nib << 4));
            }
        }
    }

    inline void hline_raw(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL || y < clip_y0 || y > clip_y1) {
            return;
        }
        if (x0 > x1) {
            int t = x0; x0 = x1; x1 = t;
        }
        if (x1 < clip_x0 || x0 > clip_x1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        uint8_t *row = &disp_buf[y * disp_stride];
        uint8_t nib = (uint8_t)(c >> 4);
        if (x0 & 1) {
            row[x0 >> 1] = (uint8_t)((row[x0 >> 1] & 0xF0U) | nib);
            x0++;
            if (x0 > x1) return;
        }
        if ((x1 & 1) == 0) {
            row[x1 >> 1] = (uint8_t)((row[x1 >> 1] & 0x0FU) | (nib << 4));
            x1--;
            if (x0 > x1) return;
        }
        int b0 = x0 >> 1;
        int b1 = x1 >> 1;
        memset(&row[b0], (int)((nib << 4) | nib), (size_t)(b1 - b0 + 1));
    }

    inline void vline_raw(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL || x < clip_x0 || x > clip_x1) {
            return;
        }
        if (y0 > y1) {
            int t = y0; y0 = y1; y1 = t;
        }
        if (y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        uint8_t nib = (uint8_t)(c >> 4);
        int bx = x >> 1;
        uint8_t *p = &disp_buf[bx + y0 * disp_stride];
        if (x & 1) {
            for (int y = y0; y <= y1; y++, p += disp_stride) {
                *p = (uint8_t)((*p & 0xF0U) | nib);
            }
        } else {
            uint8_t hi = (uint8_t)(nib << 4);
            for (int y = y0; y <= y1; y++, p += disp_stride) {
                *p = (uint8_t)((*p & 0x0FU) | hi);
            }
        }
    }

    inline void flush_rect(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || drawf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < 0 || x0 >= disp_w || y1 < 0 || y0 >= disp_h) {
            return;
        }
        if (x0 < 0) x0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= disp_h) y1 = disp_h - 1;
        /* Snap x0 down to a multiple of 3 so ST7586 skips read-modify-write */
        x0 = (x0 / 3) * 3;
        this->drawf(this->disp_buf, (uint32_t)x0, (uint32_t)y0,
                    (uint32_t)x1, (uint32_t)y1);
    }

    inline int gbk_aligned_y(int y, uint8_t fontSize) const {
        int gy = (fontSize == 12U) ? (y - 2) : ((fontSize == 8U) ? (y - 4) : y);
        if (gy < clip_y0) {
            gy = clip_y0;
        }
        return gy;
    }

public:
    UI_Display(int display_width, int display_height,
               void (*drawf_cb)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1))
        : disp_buf(NULL), owns_buf(false),
          disp_w(display_width), disp_h(display_height),
          disp_stride((display_width + 1) >> 1),
          batch_depth(0),
          dirty_x0(display_width), dirty_y0(display_height),
          dirty_x1(-1), dirty_y1(-1),
          clip_x0(0), clip_y0(0),
          clip_x1(display_width > 0 ? display_width - 1 : 0),
          clip_y1(display_height > 0 ? display_height - 1 : 0),
          drawf(drawf_cb) {
        if (display_width > 0 && display_height > 0) {
            this->disp_buf = SystemGetSharedUiBuffer();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_pair(UI_COL_WHITE),
                       (size_t)this->disp_stride * (size_t)display_height);
            }
        }
    }

    int width() const { return disp_w; }
    int height() const { return disp_h; }
    bool hasBuffer() const { return disp_buf != NULL; }

    void setClip(int x0, int y0, int x1, int y1) {
        if (disp_w <= 0 || disp_h <= 0) return;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y1 >= disp_h) y1 = disp_h - 1;
        clip_x0 = x0;
        clip_y0 = y0;
        clip_x1 = x1;
        clip_y1 = y1;
    }

    void resetClip() {
        clip_x0 = 0;
        clip_y0 = 0;
        clip_x1 = (disp_w > 0) ? (disp_w - 1) : 0;
        clip_y1 = (disp_h > 0) ? (disp_h - 1) : 0;
    }

    void beginFrame() {
        if (batch_depth == 0) {
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
        }
        batch_depth++;
    }

    void endFrame() {
        if (batch_depth <= 0) {
            batch_depth = 0;
            return;
        }
        batch_depth--;
        if (batch_depth == 0 && dirty_x0 <= dirty_x1 && dirty_y0 <= dirty_y1) {
            int x0 = dirty_x0;
            int y0 = dirty_y0;
            int x1 = dirty_x1;
            int y1 = dirty_y1;
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < clip_x0 || x0 > clip_x1 || y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        if (batch_depth > 0) {
            if (x0 < dirty_x0) dirty_x0 = x0;
            if (x1 > dirty_x1) dirty_x1 = x1;
            if (y0 < dirty_y0) dirty_y0 = y0;
            if (y1 > dirty_y1) dirty_y1 = y1;
        } else {
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int y0, int y1) {
        mark_dirty(clip_x0, y0, clip_x1, y1);
    }

    void emergencyBuffer() {
        /* Never free non-heap emergency buffer; force immediate unclipped flush */
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf != NULL) {
            return;
        }
        disp_buf = SystemGetSharedUiBuffer();
        owns_buf = false;
    }

    void releaseBuffer() {
        if (disp_buf != NULL && owns_buf) {
            vPortFree(disp_buf);
        }
        disp_buf = NULL;
        owns_buf = false;
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
    }

    void restoreBuffer() {
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf == NULL && disp_w > 0 && disp_h > 0) {
            this->disp_buf = SystemGetSharedUiBuffer();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_pair(UI_COL_WHITE),
                       (size_t)this->disp_stride * (size_t)disp_h);
            }
        }
    }

    void clear(uint8_t c = UI_COL_WHITE) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) return;
        memset(disp_buf, pack_pair(c), (size_t)disp_stride * (size_t)disp_h);
        mark_dirty(0, 0, disp_w - 1, disp_h - 1);
    }

    void draw_point(uint32_t x, uint32_t y, uint8_t c) {
        if (disp_buf == NULL) return;
        buf_set((int)x, (int)y, c);
        mark_dirty((int)x, (int)y, (int)x, (int)y);
    }

    void draw_hline(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL) return;
        hline_raw(x0, x1, y, c);
        mark_dirty(x0, y, x1, y);
    }

    void draw_vline(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL) return;
        vline_raw(x, y0, y1, c);
        mark_dirty(x, y0, x, y1);
    }

    void draw_line(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, uint8_t c) {
        if (disp_buf == NULL) return;
        int x0 = (int)ux0, y0 = (int)uy0;
        int x1 = (int)ux1, y1 = (int)uy1;
        int min_x = (x0 < x1) ? x0 : x1;
        int max_x = (x0 > x1) ? x0 : x1;
        int min_y = (y0 < y1) ? y0 : y1;
        int max_y = (y0 > y1) ? y0 : y1;

        int dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
        int dy = (y1 >= y0) ? (y1 - y0) : (y0 - y1);
        int sx = (x0 < x1) ? 1 : -1;
        int sy = (y0 < y1) ? 1 : -1;
        int err = dx - dy;

        for (;;) {
            buf_set(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dx) {
                err += dx;
                y0 += sy;
            }
        }
        mark_dirty(min_x, min_y, max_x, max_y);
    }

    void draw_box(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL) return;
        int x0 = (int)ux0, y0 = (int)uy0;
        int x1 = (int)ux1, y1 = (int)uy1;
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }

        int cx0 = (x0 < clip_x0) ? clip_x0 : x0;
        int cy0 = (y0 < clip_y0) ? clip_y0 : y0;
        int cx1 = (x1 > clip_x1) ? clip_x1 : x1;
        int cy1 = (y1 > clip_y1) ? clip_y1 : y1;
        if (cx0 > cx1 || cy0 > cy1) return;

        if (fillColor != -1) {
            for (int y = cy0; y <= cy1; y++) {
                hline_raw(cx0, cx1, y, (uint8_t)fillColor);
            }
        }
        if (borderColor != -1) {
            hline_raw(x0, x1, y0, (uint8_t)borderColor);
            hline_raw(x0, x1, y1, (uint8_t)borderColor);
            vline_raw(x0, y0, y1, (uint8_t)borderColor);
            vline_raw(x1, y0, y1, (uint8_t)borderColor);
        }
        mark_dirty(cx0, cy0, cx1, cy1);
    }

    void draw_rect(int x, int y, int w, int h, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL || w <= 0 || h <= 0) return;
        draw_box((uint32_t)x, (uint32_t)y, (uint32_t)(x + w - 1), (uint32_t)(y + h - 1),
                 borderColor, fillColor);
    }

    void draw_round_rect(int x, int y, int w, int h, int16_t border, int16_t fill) {
        if (disp_buf == NULL || w <= 0 || h <= 0) return;
        if (w < 3 || h < 3) {
            draw_rect(x, y, w, h, border, fill);
            return;
        }
        int x0 = x;
        int y0 = y;
        int x1 = x + w - 1;
        int y1 = y + h - 1;

        if (fill != -1) {
            hline_raw(x0 + 1, x1 - 1, y0, (uint8_t)fill);
            for (int yy = y0 + 1; yy <= y1 - 1; yy++) {
                hline_raw(x0, x1, yy, (uint8_t)fill);
            }
            hline_raw(x0 + 1, x1 - 1, y1, (uint8_t)fill);
        }
        if (border != -1) {
            hline_raw(x0 + 1, x1 - 1, y0, (uint8_t)border);
            hline_raw(x0 + 1, x1 - 1, y1, (uint8_t)border);
            vline_raw(x0, y0 + 1, y1 - 1, (uint8_t)border);
            vline_raw(x1, y0 + 1, y1 - 1, (uint8_t)border);
        }
        mark_dirty(x0, y0, x1, y1);
    }

    void draw_progress_bar(int x, int y, int w, int h, uint32_t pct) {
        if (disp_buf == NULL || w < 4 || h < 3) return;
        if (pct > 100U) pct = 100U;
        beginFrame();
        draw_round_rect(x, y, w, h, UI_COL_BORDER, UI_COL_SURFACE);
        int pad = (h >= 6) ? 2 : 1;
        int iw = w - pad * 2;
        int ih = h - pad * 2;
        if (iw > 0 && ih > 0 && pct > 0U) {
            int fw = (int)(((uint32_t)iw * pct) / 100U);
            if (fw == 0) fw = 1;
            draw_rect(x + pad, y + pad, fw, ih, -1, UI_COL_FOCUS_BG);
        }
        endFrame();
    }

    void draw_toggle(int x, int y, bool on, bool focused) {
        if (disp_buf == NULL) return;
        const int w = 22;
        const int h = 11;
        beginFrame();
        uint8_t track_fill, track_border, knob_col;
        if (focused) {
            if (on) {
                track_fill = UI_COL_WHITE;
                track_border = UI_COL_WHITE;
                knob_col = UI_COL_INK;
            } else {
                track_fill = UI_COL_INK;
                track_border = UI_COL_BORDER;
                knob_col = UI_COL_BORDER;
            }
        } else {
            if (on) {
                track_fill = UI_COL_INK;
                track_border = UI_COL_INK;
                knob_col = UI_COL_WHITE;
            } else {
                track_fill = UI_COL_SURFACE;
                track_border = UI_COL_MUTED;
                knob_col = UI_COL_MUTED;
            }
        }
        draw_round_rect(x, y, w, h, track_border, track_fill);
        int kx = on ? (x + w - 9) : (x + 2);
        draw_round_rect(kx, y + 2, 7, 7, -1, knob_col);
        endFrame();
    }

    void draw_scrollbar(int x, int y, int h, uint32_t total, uint32_t visible, uint32_t offset) {
        if (disp_buf == NULL || h < 6 || visible == 0U || total <= visible) {
            return;
        }
        beginFrame();
        vline_raw(x + 1, y, y + h - 1, UI_COL_PILL_BG);
        int thumb_h = (int)(((uint64_t)h * (uint64_t)visible) / (uint64_t)total);
        if (thumb_h < 6) thumb_h = 6;
        if (thumb_h > h) thumb_h = h;
        uint32_t max_off = total - visible;
        if (offset > max_off) offset = max_off;
        int thumb_y = y;
        if (max_off > 0U && h > thumb_h) {
            thumb_y = y + (int)(((uint64_t)(h - thumb_h) * (uint64_t)offset) / (uint64_t)max_off);
        }
        draw_rect(x, thumb_y, 3, thumb_h, -1, UI_COL_MUTED);
        mark_dirty(x, y, x + 2, y + h - 1);
        endFrame();
    }

    void draw_bmp(const char *src, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h) {
        if (disp_buf == NULL || src == NULL || w == 0U || h == 0U) return;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                buf_set((int)(x0 + x), (int)(y0 + y), (uint8_t)src[x + y * w]);
            }
        }
        mark_dirty((int)x0, (int)y0, (int)(x0 + w - 1U), (int)(y0 + h - 1U));
    }

    void draw_char_ascii(int x0, int y0, char ch, uint8_t fontSize, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return;
        unsigned char uch = (unsigned char)ch;
        if (uch < 0x20U || uch > 0x7EU) {
            return;
        }

        int font_w = (fontSize == 16U) ? 8 : 6;
        int font_h = 0;
        const unsigned char *pCh = NULL;

        switch (fontSize) {
        case 8:
            font_h = 8;
            pCh = VGA_Ascii_5x8 + (uch - 0x20U) * 8U;
            break;
        case 12:
            font_h = 12;
            pCh = orp_Ascii_6x12 + (uch - 0x20U) * 12U;
            break;
        case 16:
            font_h = 16;
            pCh = VGA_Ascii_8x16 + (uch - 0x20U) * 16U;
            break;
        default:
            return;
        }

        for (int y = 0; y < font_h; y++) {
            unsigned char bits = pCh[y];
            for (int x = 0; x < font_w; x++) {
                if ((bits << x) & 0x80U) {
                    buf_set(x0 + x, y0 + y, fg);
                } else if (bg != -1) {
                    buf_set(x0 + x, y0 + y, (uint8_t)bg);
                }
            }
        }
        mark_dirty(x0, y0, x0 + font_w - 1, y0 + font_h - 1);
    }

    void draw_char_GBK16(int x0, int y0, uint16_t c, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return;
        extern uint8_t fonts_hzk_start[];
        extern uint8_t fonts_hzk_end[];

        uint32_t hi = (c >> 8) & 0xFFU;
        uint32_t lo = c & 0xFFU;
        if (hi < 0xA1U || hi > 0xFEU || lo < 0xA1U || lo > 0xFEU) {
            return;
        }

        uint32_t hv = hi - 0xA1U;
        uint32_t lv = lo - 0xA1U;
        uint32_t offset = (94U * hv + lv) * 32U;
        uintptr_t font_bytes = (uintptr_t)fonts_hzk_end - (uintptr_t)fonts_hzk_start;
        if (offset + 32U > font_bytes) {
            return;
        }

        const uint8_t *font_data = fonts_hzk_start + offset;
        int y = y0;
        for (int i = 0; i < 32; i += 2) {
            int x = x0;
            uint8_t pix = font_data[i];
            for (int t = 0; t < 8; t++, x++, pix <<= 1) {
                if (pix & 0x80U) {
                    buf_set(x, y, fg);
                } else if (bg != -1) {
                    buf_set(x, y, (uint8_t)bg);
                }
            }
            pix = font_data[i + 1];
            for (int t = 0; t < 8; t++, x++, pix <<= 1) {
                if (pix & 0x80U) {
                    buf_set(x, y, fg);
                } else if (bg != -1) {
                    buf_set(x, y, (uint8_t)bg);
                }
            }
            y++;
        }
        mark_dirty(x0, y0, x0 + 15, y0 + 15);
    }

    void draw_char_GBK12(int x0, int y0, const uint8_t *rows, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL || rows == NULL) return;
        for (int r = 0; r < 12; r++) {
            /* ui_hanzi12 glyphs occupy rows 0..10 (row 11 is blank across all glyphs);
             * shift down 1px to rows 1..11 (center 6.0) so they align with orp_Ascii_6x12. */
            uint16_t bits = (r > 0)
                                ? (((uint16_t)rows[(r - 1) * 2] << 8) |
                                   (uint16_t)rows[(r - 1) * 2 + 1])
                                : 0U;
            for (int c = 0; c < 12; c++) {
                if ((bits << c) & 0x8000U) {
                    buf_set(x0 + c, y0 + r, fg);
                } else if (bg != -1) {
                    buf_set(x0 + c, y0 + r, (uint8_t)bg);
                }
            }
        }
        mark_dirty(x0, y0, x0 + 11, y0 + 11);
    }

    int measure_text_px(const char *s, uint8_t fontSize) const {
        if (s == NULL) return 0;
        int ascii_adv = (fontSize == 16U) ? 8 : 6;
        int px = 0;
        for (size_t i = 0; s[i] != '\0'; i++) {
            unsigned char b0 = (unsigned char)s[i];
            if (b0 < 0x80U) {
                px += ascii_adv;
            } else {
                if (s[i + 1U] == '\0') break;
                unsigned char b1 = (unsigned char)s[i + 1U];
                uint16_t gbk = (uint16_t)((b0 << 8) | b1);
                if (fontSize == 12U && ui_find_hanzi12(gbk) != NULL) {
                    px += 12;
                } else {
                    px += 16;
                }
                i++;
            }
        }
        return px;
    }

    void draw_text_raw(int x, int y, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL) return;
        int ascii_adv = (fontSize == 16U) ? 8 : 6;
        int gbk_y = gbk_aligned_y(y, fontSize);
        beginFrame();
        for (size_t i = 0; s[i] != '\0'; i++) {
            unsigned char b0 = (unsigned char)s[i];
            if (b0 < 0x80U) {
                draw_char_ascii(x, y, (char)b0, fontSize, fg, bg);
                x += ascii_adv;
                if (x > clip_x1) break;
            } else {
                if (s[i + 1U] == '\0') break;
                unsigned char b1 = (unsigned char)s[i + 1U];
                uint16_t gbk = (uint16_t)((b0 << 8) | b1);
                const uint8_t *h12 = (fontSize == 12U) ? ui_find_hanzi12(gbk) : NULL;
                if (h12 != NULL) {
                    draw_char_GBK12(x, y, h12, fg, bg);
                    x += 12;
                } else {
                    draw_char_GBK16(x, gbk_y, gbk, fg, bg);
                    x += 16;
                }
                if (x > clip_x1) break;
                i++;
            }
        }
        endFrame();
    }

    void draw_text_clipped(int x, int y, int max_w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || max_w <= 0) return;
        int total_w = measure_text_px(s, fontSize);
        if (total_w <= max_w) {
            draw_text_raw(x, y, fontSize, fg, bg, s);
            return;
        }

        int ascii_adv = (fontSize == 16U) ? 8 : 6;
        int ell_w = ascii_adv * 3;
        int gbk_y = gbk_aligned_y(y, fontSize);
        int limit = (max_w >= ell_w) ? (max_w - ell_w) : max_w;
        int used = 0;

        beginFrame();
        for (size_t i = 0; s[i] != '\0'; i++) {
            unsigned char b0 = (unsigned char)s[i];
            if (b0 < 0x80U) {
                if (used + ascii_adv > limit) break;
                draw_char_ascii(x + used, y, (char)b0, fontSize, fg, bg);
                used += ascii_adv;
            } else {
                if (s[i + 1U] == '\0') break;
                unsigned char b1 = (unsigned char)s[i + 1U];
                uint16_t gbk = (uint16_t)((b0 << 8) | b1);
                const uint8_t *h12 = (fontSize == 12U) ? ui_find_hanzi12(gbk) : NULL;
                int gw = (h12 != NULL) ? 12 : 16;
                if (used + gw > limit) break;
                if (h12 != NULL) {
                    draw_char_GBK12(x + used, y, h12, fg, bg);
                } else {
                    draw_char_GBK16(x + used, gbk_y, gbk, fg, bg);
                }
                used += gw;
                i++;
            }
        }
        if (max_w >= ell_w) {
            for (int k = 0; k < 3; k++) {
                draw_char_ascii(x + used + k * ascii_adv, y, '.', fontSize, fg, bg);
            }
        }
        endFrame();
    }

    void draw_text_centered(int x, int y, int w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || w <= 0) return;
        int tw = measure_text_px(s, fontSize);
        if (tw <= w) {
            draw_text_raw(x + (w - tw) / 2, y, fontSize, fg, bg, s);
        } else {
            draw_text_clipped(x, y, w, fontSize, fg, bg, s);
        }
    }

    int draw_printf(uint32_t x0, uint32_t y0, uint8_t fontSize, uint8_t fg, int16_t bg, const char *format, ...) {
        if (disp_buf == NULL || format == NULL) return 0;

        char buffer[256];
        va_list aptr;
        va_start(aptr, format);
        int ret = vsnprintf(buffer, sizeof(buffer), format, aptr);
        va_end(aptr);
        if (ret <= 0) return ret;

        size_t len = (size_t)ret;
        if (len >= sizeof(buffer)) {
            len = sizeof(buffer) - 1U;
        }
        buffer[len] = '\0';

        draw_text_raw((int)x0, (int)y0, fontSize, fg, bg, buffer);
        return ret;
    }

    ~UI_Display() {
        releaseBuffer();
    }
};

class UI_Modal {
public:
    static void drawCard(UI_Display *disp, const char *title, const char *line1, const char *hint) {
        if (disp == NULL || !disp->hasBuffer()) return;
        const int mx = 16;
        const int my = 26;
        const int mw = 224;
        const int mh = 72;

        disp->beginFrame();
        /* Subtle 2px drop shadow */
        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        /* Main dialog card */
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        /* Dark header strip */
        disp->draw_rect(mx + 1, my + 1, mw - 2, 16, -1, UI_COL_INK);
        if (title != NULL) {
            disp->setClip(mx + 4, my + 1, mx + mw - 5, my + 16);
            disp->draw_text_clipped(mx + 6, my + 2, mw - 12, 12, UI_COL_WHITE, -1, title);
            disp->resetClip();
        }
        if (line1 != NULL) {
            disp->setClip(mx + 4, my + 20, mx + mw - 5, my + 52);
            disp->draw_text_centered(mx + 6, my + 28, mw - 12, 12, UI_COL_TEXT, -1, line1);
            disp->resetClip();
        }
        if (hint != NULL) {
            disp->draw_hline(mx + 6, mx + mw - 7, my + 51, UI_COL_PILL_BG);
            disp->setClip(mx + 4, my + 52, mx + mw - 5, my + mh - 2);
            disp->draw_text_centered(mx + 4, my + 56, mw - 8, 8, UI_COL_MUTED, -1, hint);
            disp->resetClip();
        }
        disp->endFrame();
    }
};

#define SH_FONTS 8
#define SH_DISPX 2
#define SH_DISPY 15
#define SH_DISPW 252
#define SH_DISPH 96
#define SH_CONSH (SH_DISPH / 8) /* 12 */
#define SH_CONSW (SH_DISPW / 6) /* 42 */

struct SimpShell {
    typedef void (*CmdCallback)(SimpShell *sh, const char *cmd);

    struct ShellDispLine {
        char col[SH_CONSW];
    } lin[SH_CONSH];

    uint32_t cx, cy;
    bool cursorBlink;
    bool cursor_displaying;
    bool needs_full_refresh;
    UI_Display *uidisp;
    CmdCallback cmd_cb;
    char cmd_buf[80];
    size_t cmd_len;

    SimpShell(UI_Display *a_uidisp, CmdCallback cb = NULL)
        : cx(0), cy(0), cursorBlink(true), cursor_displaying(false),
          needs_full_refresh(false),
          uidisp(a_uidisp), cmd_cb(cb), cmd_len(0) {
        memset(lin, 0, sizeof(lin));
        memset(cmd_buf, 0, sizeof(cmd_buf));
    }

    void hideCursor() {
        if (!cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            cursor_displaying = false;
            return;
        }
        cursor_displaying = false;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->beginFrame();
        uidisp->draw_vline((int)px, (int)py, (int)(py + 7U), UI_COL_WHITE);
        if (lin[cy].col[cx] != '\0') {
            uidisp->draw_char_ascii((int)px, (int)py, lin[cy].col[cx], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
        }
        uidisp->endFrame();
    }

    void showCursor() {
        if (!cursorBlink || cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            return;
        }
        cursor_displaying = true;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->draw_vline((int)px, (int)py, (int)(py + 7U), UI_COL_INK);
    }

    void toggleCursor() {
        if (cursor_displaying) {
            hideCursor();
        } else {
            showCursor();
        }
    }

    void refresh() {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uidisp->beginFrame();
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
        for (int i = 0; i < SH_CONSH; i++) {
            for (int j = 0; j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(SH_DISPX + 6 * j, SH_DISPY + 8 * i,
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void refresh(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uint32_t ry0 = (y0 < SH_CONSH) ? y0 : (SH_CONSH - 1U);
        uint32_t ry1 = (y1 <= SH_CONSH) ? y1 : SH_CONSH;
        if (ry1 <= ry0) ry1 = ry0 + 1U;
        uint32_t rx0 = (x0 < SH_CONSW) ? x0 : 0U;
        uint32_t rx1 = (x1 <= SH_CONSW) ? x1 : SH_CONSW;
        if (rx1 <= rx0) rx1 = rx0 + 1U;

        uidisp->beginFrame();
        uidisp->draw_box(SH_DISPX + 6U * rx0, SH_DISPY + 8U * ry0,
                         SH_DISPX + 6U * rx1 - 1U, SH_DISPY + 8U * ry1 - 1U,
                         -1, UI_COL_WHITE);
        for (uint32_t i = ry0; i < ry1 && i < SH_CONSH; i++) {
            for (uint32_t j = rx0; j < rx1 && j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii((int)(SH_DISPX + 6U * j), (int)(SH_DISPY + 8U * i),
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void clear() {
        cx = 0;
        cy = 0;
        cursor_displaying = false;
        needs_full_refresh = true;
        memset(lin, 0, sizeof(lin));
    }

    void setCursorBlink(bool target) {
        cursorBlink = target;
        if (!target) {
            hideCursor();
        }
    }

    void scrollNoRedraw(uint32_t y) {
        if (y == 0U) {
            if (cy >= SH_CONSH) {
                y = 1U;
            } else {
                return;
            }
        }
        if (y > SH_CONSH) y = SH_CONSH;
        uint32_t i = 0;
        for (; i + y < SH_CONSH; i++) {
            lin[i] = lin[i + y];
        }
        cy = (i < SH_CONSH) ? i : (SH_CONSH - 1U);
        for (; i < SH_CONSH; i++) {
            memset(&lin[i], 0, sizeof(lin[i]));
        }
    }

    void putRaw(char c, bool &scrolled) {
        if (cy >= SH_CONSH) {
            scrollNoRedraw(0);
            scrolled = true;
        }
        if (cx < SH_CONSW && cy < SH_CONSH) {
            lin[cy].col[cx] = c;
        }
        cx++;
        if (cx >= SH_CONSW) {
            cx = 0;
            cy++;
            if (cy >= SH_CONSH) {
                scrollNoRedraw(0);
                scrolled = true;
            }
        }
    }

    void puts(const char *s) {
        if (s == NULL) return;
        if (uidisp != NULL) uidisp->beginFrame();
        hideCursor();
        uint32_t min_y = cy;
        bool scrolled = false;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\r') {
                continue;
            } else if (ch == '\n') {
                cy++;
                cx = 0;
                if (cy >= SH_CONSH) {
                    scrollNoRedraw(0);
                    scrolled = true;
                }
                min_y = 0;
            } else if (ch == '\b') {
                if (cx > 0U) {
                    cx--;
                } else if (cy > 0U) {
                    cy--;
                    cx = SH_CONSW - 1U;
                    if (cy < min_y) min_y = cy;
                }
                if (cy < SH_CONSH && cx < SH_CONSW) {
                    lin[cy].col[cx] = 0;
                }
            } else {
                unsigned char uc = (unsigned char)ch;
                if (uc < 0x20U || uc > 0x7EU) {
                    ch = '.';
                }
                putRaw(ch, scrolled);
            }
        }
        if (scrolled || needs_full_refresh) {
            needs_full_refresh = false;
            refresh();
        } else {
            refresh(0, min_y, SH_CONSW, cy + 1U);
        }
        if (uidisp != NULL) uidisp->endFrame();
    }

    void printf(const char *fmt, ...) {
        if (fmt == NULL) return;
        char buf[160];
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n > 0) {
            puts(buf);
        }
    }

    void prompt() {
        cmd_len = 0;
        cmd_buf[0] = '\0';
        puts("> ");
    }

    void handleInput(const char *s) {
        if (s == NULL) return;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\n') {
                puts("\n");
                char line[sizeof(cmd_buf)];
                memcpy(line, cmd_buf, cmd_len);
                line[cmd_len] = '\0';
                cmd_len = 0;
                cmd_buf[0] = '\0';
                if (cmd_cb != NULL) {
                    cmd_cb(this, line);
                }
                prompt();
            } else if (ch == '\b') {
                if (cmd_len > 0U) {
                    cmd_len--;
                    cmd_buf[cmd_len] = '\0';
                    puts("\b");
                }
            } else if ((unsigned char)ch >= 0x20U && (unsigned char)ch <= 0x7EU) {
                if (cmd_len + 1U < sizeof(cmd_buf)) {
                    cmd_buf[cmd_len++] = ch;
                    cmd_buf[cmd_len] = '\0';
                    char tmp[2] = { ch, '\0' };
                    puts(tmp);
                }
            }
        }
    }
};

#undef SH_FONTS
#undef SH_DISPX
#undef SH_DISPY
#undef SH_DISPW
#undef SH_DISPH
#undef SH_CONSH
#undef SH_CONSW

#endif
