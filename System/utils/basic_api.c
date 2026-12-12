#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "SystemUI.h"
#include "FreeRTOS.h"
#include "task.h"

#include "sys_llapi.h"
#include "ff.h"
#include "keyboard_gii39.h"

#define VRAM_WIDTH  256
#define VRAM_HEIGHT 127

static inline int imax(int a, int b) { return (a >= b) ? a : b; }
static inline int imin(int a, int b) { return (a <= b) ? a : b; }
static inline int iabs(int x) { return (x < 0) ? -x : x; }

extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char VGA_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];

static uint8_t *svram = NULL;

void api_vram_initialize(uint8_t *vram_addr) {
    svram = vram_addr;
}

void api_vram_flush(void) {
    if (svram != NULL) {
        ll_disp_put_area(svram, 0, 0, VRAM_WIDTH - 1, VRAM_HEIGHT - 1);
    }
}

void *api_vram_get_current(void) {
    return svram;
}

void api_vram_clear(uint16_t color) {
    if (svram == NULL) {
        return;
    }
    memset(svram, (uint8_t)color, VRAM_WIDTH * VRAM_HEIGHT);
    api_vram_flush();
}

void api_vram_put_char(int x0, int y0, char ch, int fg, int bg, int fontSize) {
    if (svram == NULL) {
        return;
    }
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
        int py = y0 + y;
        if (py >= 0 && py < VRAM_HEIGHT) {
            unsigned char row_bits = pCh[y];
            for (int x = 0; x < font_w; x++) {
                int px = x0 + x;
                if (px >= 0 && px < VRAM_WIDTH) {
                    svram[px + VRAM_WIDTH * py] = ((row_bits << x) & 0x80U) ? (uint8_t)fg : (uint8_t)bg;
                }
            }
        }
    }
}

void api_vram_put_string(int x0, int y0, char *s, int fg, int bg, int fontSize) {
    if (svram == NULL || s == NULL) {
        return;
    }

    int font_w;
    switch (fontSize) {
    case 8:  font_w = 5; break;
    case 12: font_w = 6; break;
    case 16: font_w = 8; break;
    default: return;
    }

    int x = 0, y = 0;
    while (*s != '\0') {
        api_vram_put_char(x0 + x, y0 + y, *s, fg, bg, fontSize);
        s++;
        x += font_w;
        if (x0 + x >= VRAM_WIDTH) {
            x = 0;
            y += fontSize;
            if (y0 + y >= VRAM_HEIGHT) {
                break;
            }
        }
    }
}

static inline void setPixelUnsafe(uint32_t x, uint32_t y, uint8_t c) {
    svram[x + VRAM_WIDTH * y] = c;
}

void api_vram_set_pixel(uint32_t x, uint32_t y, uint8_t c) {
    if (svram != NULL && x < VRAM_WIDTH && y < VRAM_HEIGHT) {
        svram[x + VRAM_WIDTH * y] = c;
    }
}

void api_vram_draw_HLine(int y, int x1, int x2, unsigned short c) {
    if (svram == NULL || y < 0 || y >= VRAM_HEIGHT) {
        return;
    }
    int lx = imin(x1, x2);
    int rx = imax(x1, x2);
    if (rx < 0 || lx >= VRAM_WIDTH) {
        return;
    }
    lx = imax(lx, 0);
    rx = imin(rx, VRAM_WIDTH - 1);
    for (int x = lx; x <= rx; x++) {
        setPixelUnsafe((uint32_t)x, (uint32_t)y, (uint8_t)c);
    }
}

void api_vram_draw_VLine(int x, int y1, int y2, unsigned short c) {
    if (svram == NULL || x < 0 || x >= VRAM_WIDTH) {
        return;
    }
    int ty = imin(y1, y2);
    int by = imax(y1, y2);
    if (by < 0 || ty >= VRAM_HEIGHT) {
        return;
    }
    ty = imax(ty, 0);
    by = imin(by, VRAM_HEIGHT - 1);
    for (int y = ty; y <= by; y++) {
        setPixelUnsafe((uint32_t)x, (uint32_t)y, (uint8_t)c);
    }
}

void api_vram_draw_line(int x1, int y1, int x2, int y2, unsigned short c) {
    if (svram == NULL) {
        return;
    }
    int dx = iabs(x2 - x1);
    int dy = iabs(y2 - y1);
    int sx = (x1 < x2) ? 1 : -1;
    int sy = (y1 < y2) ? 1 : -1;
    int err = dx - dy;

    for (;;) {
        if (x1 >= 0 && y1 >= 0) {
            api_vram_set_pixel((uint32_t)x1, (uint32_t)y1, (uint8_t)c);
        }
        if (x1 == x2 && y1 == y2) {
            break;
        }
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x1 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void api_vram_fill_rect(int x, int y, int w, int h, unsigned short c) {
    if (svram == NULL || w <= 0 || h <= 0) {
        return;
    }
    int x0 = imax(x, 0);
    int y0 = imax(y, 0);
    int x1 = imin(x + w, VRAM_WIDTH);
    int y1 = imin(y + h, VRAM_HEIGHT);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    for (int j = y0; j < y1; j++) {
        memset(&svram[x0 + VRAM_WIDTH * j], (uint8_t)c, (size_t)(x1 - x0));
    }
}

int api_get_key(int check_key) {
    uint32_t keys = ll_vm_check_key();
    uint32_t keys2 = keys;
    uint16_t key = (uint16_t)(keys & 0xFFFFU);
    uint16_t press = (uint16_t)(keys >> 16);

    if (check_key >= 0) {
        if ((uint16_t)check_key == key) {
            return (int)press;
        }
    } else {
        while ((keys = ll_vm_check_key()) == keys2) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        return (int)(keys & 0xFFFFU);
    }
    return 0;
}
