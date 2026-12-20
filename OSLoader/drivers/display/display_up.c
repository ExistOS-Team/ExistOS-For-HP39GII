#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "../debug.h"
#include "display_up.h"
#include "font_ascii.h"

#define DISP_SCREEN_WIDTH  (256U)
#define DISP_SCREEN_HEIGHT (127U)
#define DISP_FONT_WIDTH    (8U)
#define DISP_FONT_HEIGHT   (16U)
#define DISP_BLOCK_TIMEOUT pdMS_TO_TICKS(1500)

uint32_t g_lcd_contrast = 62;

typedef enum {
    DISPOPA_CLEAN,
    DISPOPA_FLUSH_AREA,
    DISPOPA_FLUSH_AREA_4BPP,
    DISPOPA_PUT_CHAR,
    DISPOPA_PUT_STR,
    DISPOPA_HLINE,
    DISPOPA_VLINE,
    DISPOPA_BOX,
    DISPOPA_FILL_BOX,
    DISPOPA_SET_INDICATE,
    DISPOPA_SET_CONTRAST,
    DISPOPA_READ_VRAM
} DispOpa;

typedef struct DisplayOpaQueue_t {
    DispOpa opa;
    uint32_t parNum;
    uint32_t pars[6];
} DisplayOpaQueue_t;

QueueHandle_t DisplayOpaQueue;

static volatile uint32_t DispIndicatorBit = 0, DispBatteryBit = 0;
static uint32_t Last_DispIndicatorBit = 0, Last_DispBatteryBit = 0;

static inline uint32_t disp_glyph_index(char c) {
    unsigned char uc = (unsigned char)c;
    if (uc < 0x20U || uc > 0x7EU) {
        uc = (unsigned char)' ';
    }
    return (uint32_t)(uc - 0x20U);
}

void DisplayClean(void) {
    if (DisplayOpaQueue == NULL) {
        return;
    }
    DisplayOpaQueue_t opa = {0};
    opa.opa = DISPOPA_CLEAN;
    opa.parNum = 0;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplayReadArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool *fin) {
    if (fin != NULL) {
        *(volatile bool *)fin = false;
    }

    if (DisplayOpaQueue == NULL || buf == NULL || x_end < x_start || y_end < y_start) {
        if (fin != NULL) {
            *(volatile bool *)fin = true;
        }
        return;
    }

    uint32_t w = x_end - x_start + 1U;
    uint32_t h = y_end - y_start + 1U;
    if (w == 0U || h == 0U || w > 4096U || h > 4096U || w > (4096U / h)) {
        if (fin != NULL) {
            *(volatile bool *)fin = true;
        }
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_READ_VRAM;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = (uint32_t)buf;
    opa.pars[5] = (uint32_t)fin;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        if (fin != NULL) {
            *(volatile bool *)fin = true;
        }
    }
}

void DisplayFlushArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf, bool block) {
    if (DisplayOpaQueue == NULL || buf == NULL || x_end < x_start || y_end < y_start) {
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_FLUSH_AREA;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = (uint32_t)buf;
    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, 0);
        opa.pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    } else {
        opa.pars[5] = 0U;
    }

    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
    }
}

void DisplayFlushArea4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp, bool block) {
    if (DisplayOpaQueue == NULL || fb4bpp == NULL || x_end < x_start || y_end < y_start) {
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_FLUSH_AREA_4BPP;
    opa.parNum = 6;
    opa.pars[0] = x_start;
    opa.pars[1] = y_start;
    opa.pars[2] = x_end;
    opa.pars[3] = y_end;
    opa.pars[4] = (uint32_t)fb4bpp;
    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, 0);
        opa.pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    } else {
        opa.pars[5] = 0U;
    }

    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
    }
}

void DisplaySetContrast(uint8_t contrast) {
    if (DisplayOpaQueue == NULL) {
        portDispSetContrast(contrast);
        return;
    }
    DisplayOpaQueue_t opa = {0};
    opa.opa = DISPOPA_SET_CONTRAST;
    opa.parNum = 1;
    opa.pars[0] = contrast;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplayPutChar(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (DisplayOpaQueue == NULL || fontSize != DISP_FONT_HEIGHT) {
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_PUT_CHAR;
    opa.parNum = 6;
    opa.pars[0] = x;
    opa.pars[1] = y;
    opa.pars[2] = (uint32_t)(unsigned char)c;
    opa.pars[3] = fg;
    opa.pars[4] = bg;
    opa.pars[5] = fontSize;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

bool DisplayPutStr(uint32_t x, uint32_t y, char *s, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (DisplayOpaQueue == NULL || s == NULL || fontSize != DISP_FONT_HEIGHT) {
        return false;
    }

    size_t str_len = strlen(s);
    if (str_len == 0U) {
        return true;
    }

    char *str = pvPortMalloc(str_len + 1U);
    if (str == NULL) {
        return false;
    }
    memcpy(str, s, str_len + 1U);

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_PUT_STR;
    opa.parNum = 6;
    opa.pars[0] = x;
    opa.pars[1] = y;
    opa.pars[2] = (uint32_t)str;
    opa.pars[3] = fg;
    opa.pars[4] = bg;
    opa.pars[5] = fontSize;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(str);
        return false;
    }

    return true;
}

void DisplayHLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0) {
        return;
    }

    DisplayOpaQueue_t opa = {0};
    opa.opa = DISPOPA_HLINE;
    opa.parNum = 4;
    opa.pars[0] = x0;
    opa.pars[1] = x1;
    opa.pars[2] = y;
    opa.pars[3] = c;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplayVLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (DisplayOpaQueue == NULL || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa = {0};
    opa.opa = DISPOPA_VLINE;
    opa.parNum = 4;
    opa.pars[0] = y0;
    opa.pars[1] = y1;
    opa.pars[2] = x;
    opa.pars[3] = c;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplayBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    (void)ulTaskNotifyTake(pdTRUE, 0);
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
}

void DisplayBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = 0U;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplayFillBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    (void)ulTaskNotifyTake(pdTRUE, 0);
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
}

void DisplayFillBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars[0] = x0;
    opa.pars[1] = y0;
    opa.pars[2] = x1;
    opa.pars[3] = y1;
    opa.pars[4] = c;
    opa.pars[5] = 0U;
    (void)xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY);
}

void DisplaySetIndicate(int Indicate, int batInd) {
    bool changed = ((uint32_t)Indicate != DispIndicatorBit) || ((uint32_t)batInd != DispBatteryBit);
    DispIndicatorBit = (uint32_t)Indicate;
    DispBatteryBit = (uint32_t)batInd;
    if (changed && DisplayOpaQueue != NULL) {
        DisplayOpaQueue_t opa = {0};
        opa.opa = DISPOPA_SET_INDICATE;
        (void)xQueueSend(DisplayOpaQueue, &opa, 0);
    }
}

static void innerDispHLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (x1 < x0 || x1 >= DISP_SCREEN_WIDTH || y >= DISP_SCREEN_HEIGHT) {
        return;
    }
    portDispFillArea(x0, y, x1, y, c);
}

static void innerDispVLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (y1 < y0 || y1 >= DISP_SCREEN_HEIGHT || x >= DISP_SCREEN_WIDTH) {
        return;
    }
    portDispFillArea(x, y0, x, y1, c);
}

static void render_glyph_stack(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg) {
    uint8_t glyph_buf[DISP_FONT_WIDTH * DISP_FONT_HEIGHT];
    uint32_t n = disp_glyph_index(c);
    const uint8_t *p = &Ascii1608[DISP_FONT_HEIGHT * n];
    for (uint32_t py = 0U; py < DISP_FONT_HEIGHT; py++) {
        uint8_t bits = p[py];
        for (uint32_t px = 0U; px < DISP_FONT_WIDTH; px++) {
            glyph_buf[DISP_FONT_WIDTH * py + px] = ((bits >> (7U - px)) & 1U) ? fg : bg;
        }
    }
    portDispFlushAreaBuf(x, y, x + (DISP_FONT_WIDTH - 1U), y + (DISP_FONT_HEIGHT - 1U), glyph_buf);
}

void Display_InterfaceInit(void) {
    portDispInterfaceInit();
}

void DisplayTask(void) {
    DisplayOpaQueue_t curOpa;

    for (;;) {
        uint32_t curInd = DispIndicatorBit;
        uint32_t curBat = DispBatteryBit;
        if ((Last_DispBatteryBit != curBat) || (Last_DispIndicatorBit != curInd)) {
            portDispSetIndicate((int)curInd, (int)curBat);
            Last_DispBatteryBit = curBat;
            Last_DispIndicatorBit = curInd;
        }

        if (xQueueReceive(DisplayOpaQueue, &curOpa, portMAX_DELAY) == pdTRUE) {
            switch (curOpa.opa) {
            case DISPOPA_CLEAN:
                portDispClean();
                break;

            case DISPOPA_FLUSH_AREA: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = (uint8_t *)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (buf != NULL && x_end >= x_start && y_end >= y_start) {
                    portDispFlushAreaBuf(x_start, y_start, x_end, y_end, buf);
                }

                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_FLUSH_AREA_4BPP: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                const uint8_t *fb4bpp = (const uint8_t *)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (fb4bpp != NULL && x_end >= x_start && y_end >= y_start) {
                    portDispFlushAreaBuf4bpp(x_start, y_start, x_end, y_end, fb4bpp);
                }

                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_PUT_CHAR: {
                if (curOpa.parNum == 6U) {
                    uint32_t x = curOpa.pars[0];
                    uint32_t y = curOpa.pars[1];
                    char c = (char)curOpa.pars[2];
                    uint8_t fg = (uint8_t)curOpa.pars[3];
                    uint8_t bg = (uint8_t)curOpa.pars[4];
                    uint8_t fontSize = (uint8_t)curOpa.pars[5];

                    if (fontSize == DISP_FONT_HEIGHT &&
                        x <= (DISP_SCREEN_WIDTH - DISP_FONT_WIDTH) &&
                        y <= (DISP_SCREEN_HEIGHT - DISP_FONT_HEIGHT)) {
                        render_glyph_stack(x, y, c, fg, bg);
                    }
                }
            } break;

            case DISPOPA_PUT_STR: {
                char *s = (char *)curOpa.pars[2];
                if (curOpa.parNum == 6U && s != NULL) {
                    uint32_t x = curOpa.pars[0];
                    uint32_t y = curOpa.pars[1];
                    uint8_t fg = (uint8_t)curOpa.pars[3];
                    uint8_t bg = (uint8_t)curOpa.pars[4];
                    uint8_t fontSize = (uint8_t)curOpa.pars[5];
                    uint32_t str_len = (uint32_t)strlen(s);

                    if (fontSize == DISP_FONT_HEIGHT && str_len > 0U &&
                        x < DISP_SCREEN_WIDTH &&
                        y <= (DISP_SCREEN_HEIGHT - DISP_FONT_HEIGHT)) {
                        uint32_t max_chars = (DISP_SCREEN_WIDTH - x) / DISP_FONT_WIDTH;
                        if (str_len > max_chars) {
                            str_len = max_chars;
                        }
                        for (uint32_t n = 0U; n < str_len; n++) {
                            render_glyph_stack(x + n * DISP_FONT_WIDTH, y, s[n], fg, bg);
                        }
                    }
                }
                if (s != NULL) {
                    vPortFree(s);
                }
            } break;

            case DISPOPA_HLINE: {
                uint32_t x0 = curOpa.pars[0];
                uint32_t x1 = curOpa.pars[1];
                uint32_t y = curOpa.pars[2];
                uint8_t c = (uint8_t)curOpa.pars[3];
                innerDispHLine(x0, x1, y, c);
            } break;

            case DISPOPA_VLINE: {
                uint32_t y0 = curOpa.pars[0];
                uint32_t y1 = curOpa.pars[1];
                uint32_t x = curOpa.pars[2];
                uint8_t c = (uint8_t)curOpa.pars[3];
                innerDispVLine(y0, y1, x, c);
            } break;

            case DISPOPA_BOX: {
                uint32_t x0 = curOpa.pars[0];
                uint32_t y0 = curOpa.pars[1];
                uint32_t x1 = curOpa.pars[2];
                uint32_t y1 = curOpa.pars[3];
                uint8_t c = (uint8_t)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (x1 >= x0 && y1 >= y0) {
                    innerDispHLine(x0, x1, y0, c);
                    innerDispHLine(x0, x1, y1, c);
                    innerDispVLine(y0, y1, x0, c);
                    innerDispVLine(y0, y1, x1, c);
                }

                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_FILL_BOX: {
                uint32_t x0 = curOpa.pars[0];
                uint32_t y0 = curOpa.pars[1];
                uint32_t x1 = curOpa.pars[2];
                uint32_t y1 = curOpa.pars[3];
                uint8_t c = (uint8_t)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (x1 >= x0 && y1 >= y0 && y0 < DISP_SCREEN_HEIGHT) {
                    uint32_t y_max = (y1 < DISP_SCREEN_HEIGHT) ? y1 : (DISP_SCREEN_HEIGHT - 1U);
                    uint32_t x_max = (x1 < DISP_SCREEN_WIDTH) ? x1 : (DISP_SCREEN_WIDTH - 1U);
                    if (x0 <= x_max) {
                        portDispFillArea(x0, y0, x_max, y_max, c);
                    }
                }

                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_SET_INDICATE:
                break;

            case DISPOPA_SET_CONTRAST:
                portDispSetContrast((uint8_t)curOpa.pars[0]);
                break;

            case DISPOPA_READ_VRAM: {
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = (uint8_t *)curOpa.pars[4];
                volatile bool *fin = (volatile bool *)curOpa.pars[5];

                if (buf != NULL && x_end >= x_start && y_end >= y_start) {
                    portDispReadBackVRAM(x_start, y_start, x_end, y_end, buf);
                }

                if (fin != NULL) {
                    *fin = true;
                }
            } break;

            default:
                break;
            }
        }
    }
}

void DisplayQueueInit(void) {
    if (DisplayOpaQueue == NULL) {
        DisplayOpaQueue = xQueueCreate(8, sizeof(DisplayOpaQueue_t));
    }
}

void DisplayInit(void) {
    DisplayQueueInit();
    portDispDeviceInit();
}
