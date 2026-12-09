#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "UI_Config.h"
#include "UI_Language.h"

extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char VGA_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];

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
    int disp_w, disp_h;
    void (*drawf)(uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

    inline void buf_set(int x, int y, uint8_t c) {
        if (disp_buf != NULL && x >= 0 && y >= 0 && x < this->disp_w && y < this->disp_h) {
            this->disp_buf[x + y * this->disp_w] = c;
        }
    }

    inline void flush_rows(int y0, int y1) {
        if (disp_buf == NULL || drawf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (y0 > y1) {
            int tmp = y0;
            y0 = y1;
            y1 = tmp;
        }
        if (y1 < 0 || y0 >= disp_h) {
            return;
        }
        if (y0 < 0) y0 = 0;
        if (y1 >= disp_h) y1 = disp_h - 1;
        this->drawf(&this->disp_buf[y0 * this->disp_w], 0U, (uint32_t)y0,
                    (uint32_t)(this->disp_w - 1), (uint32_t)y1);
    }

public:
    UI_Display(int display_width, int display_height,
               void (*drawf_cb)(uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1))
        : disp_buf(NULL), owns_buf(false), disp_w(display_width), disp_h(display_height), drawf(drawf_cb) {
        printf("Create UI Display.\n");
        if (display_width > 0 && display_height > 0) {
            this->disp_buf = (uint8_t *)pvPortMalloc((size_t)display_width * (size_t)display_height);
            if (this->disp_buf != NULL) {
                this->owns_buf = true;
                memset(this->disp_buf, 0xff, (size_t)display_width * (size_t)display_height);
                flush_rows(0, this->disp_h - 1);
            }
        }
    }

    void emergencyBuffer() {
        /* Never free non-heap emergency buffer on subsequent release/destruction */
        if (disp_buf != NULL) {
            return;
        }
        disp_buf = (uint8_t *)(RAM_BASE + BASIC_RAM_SIZE - 33 * 1024);
        owns_buf = false;
    }

    void releaseBuffer() {
        if (disp_buf != NULL && owns_buf) {
            vPortFree(disp_buf);
        }
        disp_buf = NULL;
        owns_buf = false;
    }

    void restoreBuffer() {
        if (disp_buf == NULL && disp_w > 0 && disp_h > 0) {
            this->disp_buf = (uint8_t *)pvPortMalloc((size_t)disp_w * (size_t)disp_h);
            if (this->disp_buf != NULL) {
                this->owns_buf = true;
                memset(this->disp_buf, 0xff, (size_t)disp_w * (size_t)disp_h);
            }
        }
    }

    void draw_point(uint32_t x, uint32_t y, uint8_t c) {
        if (disp_buf == NULL) return;
        buf_set((int)x, (int)y, c);
        flush_rows((int)y, (int)y);
    }

    void draw_line(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, uint8_t c) {
        if (disp_buf == NULL) return;
        int x0 = (int)ux0, y0 = (int)uy0;
        int x1 = (int)ux1, y1 = (int)uy1;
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
        flush_rows(min_y, max_y);
    }

    void draw_box(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL) return;
        int x0 = (int)ux0, y0 = (int)uy0;
        int x1 = (int)ux1, y1 = (int)uy1;
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }

        int cx0 = (x0 < 0) ? 0 : x0;
        int cy0 = (y0 < 0) ? 0 : y0;
        int cx1 = (x1 >= disp_w) ? (disp_w - 1) : x1;
        int cy1 = (y1 >= disp_h) ? (disp_h - 1) : y1;
        if (cx0 > cx1 || cy0 > cy1) return;

        if (fillColor != -1) {
            for (int y = cy0; y <= cy1; y++) {
                memset(&disp_buf[cx0 + y * disp_w], (uint8_t)fillColor, (size_t)(cx1 - cx0 + 1));
            }
        }
        if (borderColor != -1) {
            for (int x = cx0; x <= cx1; x++) {
                buf_set(x, y0, (uint8_t)borderColor);
                buf_set(x, y1, (uint8_t)borderColor);
            }
            for (int y = cy0; y <= cy1; y++) {
                buf_set(x0, y, (uint8_t)borderColor);
                buf_set(x1, y, (uint8_t)borderColor);
            }
        }
        flush_rows(cy0, cy1);
    }

    void draw_bmp(const char *src, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h) {
        if (disp_buf == NULL || src == NULL || w == 0U || h == 0U) return;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                buf_set((int)(x0 + x), (int)(y0 + y), (uint8_t)src[x + y * w]);
            }
        }
        flush_rows((int)y0, (int)(y0 + h - 1U));
    }

    void draw_char_ascii(uint32_t x0, uint32_t y0, char ch, uint8_t fontSize, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return;
        unsigned char uch = (unsigned char)ch;
        if (uch < 0x20U || uch > 0x7EU) {
            return;
        }

        int font_w = 8;
        int font_h = 0;
        const unsigned char *pCh = NULL;

        switch (fontSize) {
        case 8:
            font_h = 8;
            pCh = VGA_Ascii_5x8 + (uch - 0x20U) * 8U;
            break;
        case 12:
            font_h = 12;
            pCh = VGA_Ascii_6x12 + (uch - 0x20U) * 12U;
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
                    buf_set((int)x0 + x, (int)y0 + y, fg);
                } else if (bg != -1) {
                    buf_set((int)x0 + x, (int)y0 + y, (uint8_t)bg);
                }
            }
        }
        flush_rows((int)y0, (int)y0 + font_h - 1);
    }

    void draw_char_GBK16(uint32_t x0, uint32_t y0, uint16_t c, uint8_t fg, int16_t bg) {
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
        int y = (int)y0;
        for (int i = 0; i < 32; i += 2) {
            int x = (int)x0;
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
        flush_rows((int)y0, (int)y0 + 15);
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

        int x = (int)x0;
        for (size_t i = 0; i < len && buffer[i] != '\0'; i++) {
            unsigned char b0 = (unsigned char)buffer[i];
            if (b0 < 0x80U) {
                draw_char_ascii((uint32_t)x, y0, (char)b0, fontSize, fg, bg);
                x += (fontSize == 16) ? 8 : 6;
                if (x >= disp_w) {
                    break;
                }
            } else {
                if (i + 1U >= len || buffer[i + 1U] == '\0') {
                    break;
                }
                unsigned char b1 = (unsigned char)buffer[i + 1U];
                draw_char_GBK16((uint32_t)x, y0, (uint16_t)((b0 << 8) | b1), fg, bg);
                x += 16;
                if (x >= disp_w) {
                    break;
                }
                i++;
            }
        }
        return ret;
    }

    ~UI_Display() {
        releaseBuffer();
    }
};

class UI_Window {
private:
    uint32_t width;
    uint32_t height;
    uint32_t x0;
    uint32_t y0;

    char *title = NULL;
    char *sub_title = NULL;
    UI_Window *parent = NULL;
    UI_Window *child = NULL;

    bool funcKey_enable = false;
    char funcKey[6][FUNCKEY_ITEM_MAX_CHAR + 1];

public:
    class UI_Widget *widget_focus = NULL;

    uint32_t content_x0;
    uint32_t content_y0;
    uint32_t content_width;
    uint32_t content_height;

    UI_Display *disp;

    UI_Window(UI_Window *parent, UI_Window *child, const char *title, UI_Display *disp,
              uint32_t x0, uint32_t y0, uint32_t w, uint32_t h) {
        this->x0 = x0;
        this->y0 = y0;
        this->width = w;
        this->height = h;
        this->parent = parent;
        this->child = child;
        this->disp = disp;
        this->funcKey_enable = false;
        memset(this->funcKey, 0, sizeof(this->funcKey));
        if (title != NULL) {
            size_t tlen = strlen(title);
            this->title = (char *)pvPortMalloc(tlen + 1U);
            if (this->title != NULL) {
                memcpy(this->title, title, tlen + 1U);
            }
            this->content_x0 = x0 + 1U;
            this->content_y0 = y0 + WIN_DEFAULT_FONTSIZE - 3U;
            this->content_width = (w > 1U) ? (w - 1U) : 0U;
            this->content_height = (h > 1U) ? (h - 1U) : 0U;
        } else {
            this->content_x0 = x0 + 1U;
            this->content_y0 = y0 + 1U;
            this->content_width = (w > 1U) ? (w - 1U) : 0U;
            this->content_height = (h > 1U) ? (h - 1U) : 0U;
        }

        refreshWindow();
    }

    void refreshTitle() {
        if (disp == NULL) return;
        disp->draw_box(x0 + 1U, y0, x0 + width - 1U, y0 + WIN_DEFAULT_FONTSIZE - 3U,
                       WIN_DEFAULT_BORDER_COLOR, WIN_DEFAULT_TITLE_BG_COLOR);
        if (this->title != NULL) {
            disp->draw_printf(x0 + 1U, y0, WIN_DEFAULT_FONTSIZE,
                              WIN_DEFAULT_TITLE_FONT_COLOR, WIN_DEFAULT_TITLE_BG_COLOR,
                              "%s", this->title);
        }
    }

    void refreshFuncKeyBar() {
        if (!funcKey_enable || disp == NULL) {
            return;
        }
        uint32_t item_w = FUNCKEY_BAR_WITDH / 6U;

        disp->draw_box(FUNCKEY_BAR_X, FUNCKEY_BAR_Y,
                       FUNCKEY_BAR_WITDH, FUNCKEY_BAR_Y + FUNCKEY_FONTSIZE - 1U,
                       FUNCKEY_BAR_BG_COLOR, FUNCKEY_BAR_BG_COLOR);

        for (uint32_t i = 1; i < 6; i++) {
            disp->draw_box(i * item_w, FUNCKEY_BAR_Y,
                           i * item_w, FUNCKEY_BAR_Y + FUNCKEY_FONTSIZE - 1U,
                           255 - FUNCKEY_BAR_BG_COLOR, 255 - FUNCKEY_BAR_BG_COLOR);
        }

        for (uint32_t i = 0; i < 6; i++) {
            if (this->funcKey[i][0] != '\0') {
                size_t fk_len = strlen(this->funcKey[i]);
                int pad = (int)(3U + fk_len / 2U);
                disp->draw_printf(i * item_w, FUNCKEY_BAR_Y, FUNCKEY_FONTSIZE,
                                  255 - FUNCKEY_BAR_BG_COLOR, -1,
                                  "%*s", pad, this->funcKey[i]);
            }
        }
    }

    void refreshWindow() {
        if (disp == NULL) return;
        disp->draw_box(0, 0, width - 2U, height - 1U, WIN_DEFAULT_BORDER_COLOR, WIN_DEFAULT_BG_COLOR);
        refreshTitle();
        refreshFuncKeyBar();
    }

    void enableFuncKey(bool enable) {
        if (this->content_y0 + this->content_height >= FUNCKEY_BAR_Y) {
            this->content_height = FUNCKEY_BAR_Y - WIN_DEFAULT_FONTSIZE;
            this->height = this->content_height + 1U;
        }
        funcKey_enable = enable;
        refreshFuncKeyBar();
    }

    void setFuncKeys(const char *list) {
        memset(this->funcKey, 0, sizeof(this->funcKey));
        if (list == NULL) {
            refreshFuncKeyBar();
            return;
        }
        int i = 0, j = 0, ind = 0;
        while (list[i] != '\0') {
            if (list[i] != '|') {
                this->funcKey[ind][j++] = list[i++];
                if (j >= FUNCKEY_ITEM_MAX_CHAR) {
                    this->funcKey[ind][j] = '\0';
                    while ((list[i] != '\0') && (list[i] != '|')) {
                        i++;
                    }
                }
            } else {
                this->funcKey[ind][j] = '\0';
                ind++;
                j = 0;
                i++;
            }

            if (ind >= 6) {
                break;
            }
        }
        refreshFuncKeyBar();
    }

    ~UI_Window() {
        if (this->title != NULL) {
            vPortFree(this->title);
            this->title = NULL;
        }
    }
};

class UI_Msgbox {
private:
    uint32_t x0;
    uint32_t y0;
    uint32_t width;
    uint32_t height;
    uint32_t text_x0;
    uint32_t text_y0;

    char *title;
    char *text;

    UI_Display *disp;

    void updateTextPos() {
        size_t tlen = (this->text != NULL) ? strlen(this->text) : 0U;
        int text_w = (int)(tlen * 6U);
        int offset = ((int)this->width - text_w) / 2;
        if (offset < 4) {
            offset = 4;
        }
        this->text_x0 = this->x0 + (uint32_t)offset;
        this->text_y0 = this->y0 + this->height / 2U;
    }

public:
    UI_Msgbox(UI_Display *_disp, uint32_t _x0, uint32_t _y0, uint32_t _width, uint32_t _height,
              const char *_title, const char *_text)
        : x0(_x0), y0(_y0), width(_width), height(_height),
          text_x0(_x0 + 4U), text_y0(_y0 + _height / 2U),
          title(NULL), text(NULL), disp(_disp) {
        const char *safe_title = (_title != NULL) ? _title : "";
        const char *safe_text = (_text != NULL) ? _text : "";
        size_t tlen = strlen(safe_title);
        size_t slen = strlen(safe_text);
        this->title = (char *)calloc(tlen + 1U, sizeof(char));
        if (this->title != NULL) {
            memcpy(this->title, safe_title, tlen + 1U);
        }
        this->text = (char *)calloc(slen + 1U, sizeof(char));
        if (this->text != NULL) {
            memcpy(this->text, safe_text, slen + 1U);
        }
        updateTextPos();
    }

    ~UI_Msgbox() {
        free(this->title);
        free(this->text);
    }

    void refresh() {
        if (disp == NULL) return;
        disp->draw_box(this->x0, this->y0, this->x0 + this->width, this->y0 + this->height, 0, 224);
        disp->draw_line(this->x0, this->y0 + 16U, this->x0 + this->width, this->y0 + 16U, 0);
        if (this->title != NULL) {
            disp->draw_printf(this->x0 + 4U, this->y0 + 4U, 12, 0, 224, "%s", this->title);
        }
        if (this->text != NULL) {
            disp->draw_printf(this->text_x0, this->text_y0, 12, 0, 224, "%s", this->text);
        }
    }

    bool show() {
        uint32_t key = 0U, keyVal = 0U, press = 0U;
        /* Wait for any currently held key to be released first */
        while ((ll_vm_check_key() >> 16) != 0U) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        do {
            vTaskDelay(pdMS_TO_TICKS(20));
            key = ll_vm_check_key();
            press = key >> 16;
            keyVal = key & 0xFFFFU;
        } while (!press);
        return (keyVal == KEY_ENTER);
    }

    void setText(const char *_text) {
        const char *safe_text = (_text != NULL) ? _text : "";
        size_t slen = strlen(safe_text);
        char *new_buf = (char *)calloc(slen + 1U, sizeof(char));
        if (new_buf != NULL) {
            memcpy(new_buf, safe_text, slen + 1U);
            free(this->text);
            this->text = new_buf;
        }
        updateTextPos();
    }
};

#define FONTS 8
#define DISPY 13
#define DISPH 96
#define CONSH (DISPH / 8) /* 12 */
#if FONTS == 8
#define DISPX 2
#define DISPW 252
#define CONSW (DISPW / 6) /* 42 */
#else
#define DISPX 0
#define DISPW 256
#define CONSW (DISPW / 8) /* 32 */
#endif

struct SimpShell {
    struct ShellDispLine {
        char col[CONSW];
    } lin[CONSH];
    uint32_t cx, cy;
    bool cursorBlink;
    bool cursor_displaying;
    UI_Display *uidisp;

    SimpShell(UI_Display *a_uidisp) {
        this->clear();
        cursorBlink = true;
        cursor_displaying = false;
        this->uidisp = a_uidisp;
    }

    void refresh() {
        if (uidisp == NULL) return;
        for (int i = 0; i < CONSH; i++) {
            uidisp->draw_box(DISPX, DISPY + 8 * i, DISPX + DISPW - 1, DISPY + 8 * (i + 1) - 1, -1, 255);
            for (int j = 0; j < CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(DISPX + (FONTS == 8 ? 6 : 8) * j, DISPY + 8 * i, lin[i].col[j], FONTS, 0, 255);
                }
            }
        }
        if (this->cursorBlink) {
            this->blink();
        }
    }

    void refresh(const uint32_t &x0, const uint32_t &y0, const uint32_t &x1, const uint32_t &y1) {
        if (uidisp == NULL) return;
        uint32_t ry0 = (y0 < CONSH) ? y0 : (CONSH - 1U);
        uint32_t ry1 = (y1 <= CONSH) ? y1 : CONSH;
        if (ry1 <= ry0) ry1 = ry0 + 1U;
        uint32_t rx0 = (x0 < CONSW) ? x0 : 0U;
        uint32_t rx1 = (x1 <= CONSW) ? x1 : CONSW;
        if (rx1 <= rx0) rx1 = rx0 + 1U;

        uidisp->draw_box(DISPX + (FONTS == 8 ? 6 : 8) * rx0, DISPY + FONTS * ry0,
                         DISPX + (FONTS == 8 ? 6 : 8) * rx1 - 1U, DISPY + FONTS * ry1 - 1U,
                         -1, 255);
        for (uint32_t i = ry0; i < ry1 && i < CONSH; i++) {
            for (uint32_t j = rx0; j < rx1 && j < CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(DISPX + (FONTS == 8 ? 6 : 8) * j, DISPY + FONTS * i,
                                            lin[i].col[j], FONTS, 0, 255);
                }
            }
        }
        if (this->cursorBlink) {
            this->blink();
        }
    }

    void clear() {
        cx = cy = 0;
        memset(lin, 0, sizeof(lin));
    }

    void setCursorBlink(const bool &target) {
        cursorBlink = target;
    }

    uint32_t scroll(uint32_t y) {
        if (y) {
            if (y > CONSH) {
                y = CONSH;
            }
            uint32_t i = 0;
            for (; i + y < CONSH; i++) {
                lin[i] = lin[i + y];
            }
            cy = (i < CONSH) ? i : (CONSH - 1U);
            for (; i < CONSH; i++) {
                memset(&lin[i], 0, sizeof(lin[i]));
            }
            this->refresh();
            return y;
        } else {
            if (cy >= CONSH) {
                this->scroll(1);
                return 1;
            }
            return 0;
        }
    }

    void put(const char &c) {
        if (cy >= CONSH) {
            this->scroll(0);
        }
        if (cx < CONSW && cy < CONSH) {
            lin[cy].col[cx] = c;
        }
        cx++;
        if (cx >= CONSW) {
            cx = 0;
            cy++;
            this->scroll(0);
        }
    }

    void puts(const char *s) {
        if (s == NULL) return;
        uint32_t min_y = cy;
        while (s[0] != '\0') {
            if (s[0] == '\n') {
                if (this->cursor_displaying) this->blink();
                cy++;
                cx = 0;
                this->scroll(0);
                min_y = 0;
            } else if (s[0] == '\b') {
                /* Guard unsigned underflow! */
                if (cx > 0U) {
                    cx--;
                } else if (cy > 0U) {
                    cy--;
                    cx = CONSW - 1U;
                    if (cy < min_y) min_y = cy;
                }
                lin[cy].col[cx] = 0;
            } else {
                put(s[0]);
            }
            s++;
        }
        this->refresh(0, min_y, CONSW, cy + 1U);
    }

    void locate(const uint32_t &y, const uint32_t &x, const char *s) {
        if (s == NULL || y >= CONSH) return;
        for (uint32_t i = 0; s[i] != '\0' && (i + x) < CONSW; i++) {
            lin[y].col[i + x] = s[i];
        }
    }

    void blink() {
        if (!this->cursorBlink || uidisp == NULL || cy >= CONSH || cx >= CONSW) {
            return;
        }
        cursor_displaying = !cursor_displaying;
        uint32_t px = DISPX + (FONTS == 8 ? 6U : 8U) * cx;
        uint32_t py = DISPY + FONTS * cy;
        if (cursor_displaying) {
            uidisp->draw_line(px, py, px, py + FONTS - 1U, 0);
        } else {
            uidisp->draw_line(px, py, px, py + FONTS - 1U, 255);
            if (lin[cy].col[cx] != '\0') {
                uidisp->draw_char_ascii(px, py, lin[cy].col[cx], FONTS, 0, 255);
            }
        }
    }
};

#undef DISPX
#undef DISPY
#undef DISPH
#undef DISPW
#undef CONSH
#undef CONSW
#undef FONTS

#endif
