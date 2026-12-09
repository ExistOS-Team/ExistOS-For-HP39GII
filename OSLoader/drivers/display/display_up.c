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
#define DISP_BLOCK_TIMEOUT pdMS_TO_TICKS(1000)

uint32_t g_lcd_contrast = 62;

typedef enum {
    DISPOPA_CLEAN,
    DISPOPA_FLUSH_AREA,
    DISPOPA_PUT_CHAR,
    DISPOPA_PUT_STR,
    DISPOPA_HLINE,
    DISPOPA_VLINE,
    DISPOPA_BOX,
    DISPOPA_FILL_BOX,
    DISPOPA_SET_INDICATE,
    DISPOPA_READ_VRAM
} DispOpa;

typedef struct DisplayOpaQueue_t {
    DispOpa opa;
    uint32_t parNum;
    uint32_t *pars;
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
    DisplayOpaQueue_t opa;
    opa.opa = DISPOPA_CLEAN;
    opa.parNum = 0;
    opa.pars = NULL;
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
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        if (fin != NULL) {
            *(volatile bool *)fin = true;
        }
        return;
    }

    pars[0] = x_start;
    pars[1] = y_start;
    pars[2] = x_end;
    pars[3] = y_end;
    pars[4] = (uint32_t)buf;
    pars[5] = (uint32_t)fin;
    opa.opa = DISPOPA_READ_VRAM;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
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
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }

    pars[0] = x_start;
    pars[1] = y_start;
    pars[2] = x_end;
    pars[3] = y_end;
    pars[4] = (uint32_t)buf;
    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, 0);
        pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    } else {
        pars[5] = 0U;
    }

    opa.opa = DISPOPA_FLUSH_AREA;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
        return;
    }

    if (block) {
        (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
    }
}

void DisplayPutChar(uint32_t x, uint32_t y, char c, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (DisplayOpaQueue == NULL || fontSize != DISP_FONT_HEIGHT) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }
    pars[0] = x;
    pars[1] = y;
    pars[2] = (uint32_t)(unsigned char)c;
    pars[3] = fg;
    pars[4] = bg;
    pars[5] = fontSize;
    opa.opa = DISPOPA_PUT_CHAR;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
    }
}

bool DisplayPutStr(uint32_t x, uint32_t y, char *s, uint8_t fg, uint8_t bg, uint8_t fontSize) {
    if (DisplayOpaQueue == NULL || s == NULL || fontSize != DISP_FONT_HEIGHT) {
        return false;
    }

    size_t str_len = strlen(s);
    if (str_len == 0U) {
        return true;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return false;
    }

    char *str = pvPortMalloc(str_len + 1U);
    if (str == NULL) {
        vPortFree(pars);
        return false;
    }
    memcpy(str, s, str_len + 1U);

    pars[0] = x;
    pars[1] = y;
    pars[2] = (uint32_t)str;
    pars[3] = fg;
    pars[4] = bg;
    pars[5] = fontSize;

    opa.opa = DISPOPA_PUT_STR;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(str);
        vPortFree(pars);
        return false;
    }

    return true;
}

void DisplayHLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(4U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }
    pars[0] = x0;
    pars[1] = x1;
    pars[2] = y;
    pars[3] = c;
    opa.opa = DISPOPA_HLINE;
    opa.parNum = 4;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
    }
}

void DisplayVLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (DisplayOpaQueue == NULL || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(4U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }
    pars[0] = y0;
    pars[1] = y1;
    pars[2] = x;
    pars[3] = c;
    opa.opa = DISPOPA_VLINE;
    opa.parNum = 4;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
    }
}

void DisplayBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, 0);
    pars[0] = x0;
    pars[1] = y0;
    pars[2] = x1;
    pars[3] = y1;
    pars[4] = c;
    pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
}

void DisplayBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }
    pars[0] = x0;
    pars[1] = y0;
    pars[2] = x1;
    pars[3] = y1;
    pars[4] = c;
    pars[5] = 0U;
    opa.opa = DISPOPA_BOX;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
    }
}

void DisplayFillBoxBlock(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, 0);
    pars[0] = x0;
    pars[1] = y0;
    pars[2] = x1;
    pars[3] = y1;
    pars[4] = c;
    pars[5] = (uint32_t)xTaskGetCurrentTaskHandle();
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
        return;
    }

    (void)ulTaskNotifyTake(pdTRUE, DISP_BLOCK_TIMEOUT);
}

void DisplayFillBox(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint8_t c) {
    if (DisplayOpaQueue == NULL || x1 < x0 || y1 < y0) {
        return;
    }

    DisplayOpaQueue_t opa;
    uint32_t *pars = pvPortMalloc(6U * sizeof(uint32_t));
    if (pars == NULL) {
        return;
    }
    pars[0] = x0;
    pars[1] = y0;
    pars[2] = x1;
    pars[3] = y1;
    pars[4] = c;
    pars[5] = 0U;
    opa.opa = DISPOPA_FILL_BOX;
    opa.parNum = 6;
    opa.pars = pars;
    if (xQueueSend(DisplayOpaQueue, &opa, portMAX_DELAY) != pdTRUE) {
        vPortFree(pars);
    }
}

void DisplaySetIndicate(int Indicate, int batInd) {
    DispIndicatorBit = (uint32_t)Indicate;
    DispBatteryBit = (uint32_t)batInd;
}

static void innerDispHLine(uint32_t x0, uint32_t x1, uint32_t y, uint8_t c) {
    if (x1 < x0 || x1 >= DISP_SCREEN_WIDTH || y >= DISP_SCREEN_HEIGHT) {
        return;
    }
    uint32_t len = x1 - x0 + 1U;
    uint8_t *buf = pvPortMalloc(len);
    if (buf == NULL) {
        return;
    }
    memset(buf, c, len);
    portDispFlushAreaBuf(x0, y, x1, y, buf);
    vPortFree(buf);
}

static void innerDispVLine(uint32_t y0, uint32_t y1, uint32_t x, uint8_t c) {
    if (y1 < y0 || y1 >= DISP_SCREEN_HEIGHT || x >= DISP_SCREEN_WIDTH) {
        return;
    }
    uint32_t len = y1 - y0 + 1U;
    uint8_t *buf = pvPortMalloc(len);
    if (buf == NULL) {
        return;
    }
    memset(buf, c, len);
    portDispFlushAreaBuf(x, y0, x, y1, buf);
    vPortFree(buf);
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

        if (xQueueReceive(DisplayOpaQueue, &curOpa, pdMS_TO_TICKS(50)) == pdTRUE) {
            switch (curOpa.opa) {
            case DISPOPA_CLEAN:
                portDispClean();
                break;

            case DISPOPA_FLUSH_AREA: {
                if (curOpa.pars == NULL) {
                    break;
                }
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = (uint8_t *)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (buf != NULL && x_end >= x_start && y_end >= y_start) {
                    portDispFlushAreaBuf(x_start, y_start, x_end, y_end, buf);
                }

                vPortFree(curOpa.pars);
                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_PUT_CHAR: {
                if (curOpa.pars == NULL) {
                    break;
                }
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
                        uint32_t n = disp_glyph_index(c);
                        uint8_t *p = &Ascii1608[DISP_FONT_HEIGHT * n];
                        uint8_t *buf = pvPortMalloc(DISP_FONT_WIDTH * DISP_FONT_HEIGHT);
                        if (buf != NULL) {
                            for (uint32_t py = 0; py < DISP_FONT_HEIGHT; py++) {
                                for (uint32_t px = 0; px < DISP_FONT_WIDTH; px++) {
                                    buf[DISP_FONT_WIDTH * py + px] = ((p[py] >> (7U - px)) & 1U) ? fg : bg;
                                }
                            }
                            portDispFlushAreaBuf(x, y, x + (DISP_FONT_WIDTH - 1U), y + (DISP_FONT_HEIGHT - 1U), buf);
                            vPortFree(buf);
                        }
                    }
                }
                vPortFree(curOpa.pars);
            } break;

            case DISPOPA_PUT_STR: {
                if (curOpa.pars == NULL) {
                    break;
                }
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
                        if (str_len > 0U) {
                            uint8_t *buf = pvPortMalloc(DISP_FONT_WIDTH * str_len * DISP_FONT_HEIGHT);
                            if (buf != NULL) {
                                uint32_t x0 = 0;
                                for (uint32_t n = 0; n < str_len; n++) {
                                    uint32_t ch = disp_glyph_index(s[n]);
                                    uint8_t *p = &Ascii1608[DISP_FONT_HEIGHT * ch];
                                    for (uint32_t y_ = 0; y_ < DISP_FONT_HEIGHT; y_++) {
                                        for (uint32_t x_ = 0; x_ < DISP_FONT_WIDTH; x_++) {
                                            buf[DISP_FONT_WIDTH * str_len * y_ + x0 + x_] =
                                                ((p[y_] >> (7U - x_)) & 1U) ? fg : bg;
                                        }
                                    }
                                    x0 += DISP_FONT_WIDTH;
                                }
                                portDispFlushAreaBuf(x, y,
                                                     x + DISP_FONT_WIDTH * str_len - 1U,
                                                     y + (DISP_FONT_HEIGHT - 1U),
                                                     buf);
                                vPortFree(buf);
                            }
                        }
                    }
                }
                if (s != NULL) {
                    vPortFree(s);
                }
                vPortFree(curOpa.pars);
            } break;

            case DISPOPA_HLINE: {
                if (curOpa.pars == NULL) {
                    break;
                }
                uint32_t x0 = curOpa.pars[0];
                uint32_t x1 = curOpa.pars[1];
                uint32_t y = curOpa.pars[2];
                uint8_t c = (uint8_t)curOpa.pars[3];
                innerDispHLine(x0, x1, y, c);
                vPortFree(curOpa.pars);
            } break;

            case DISPOPA_VLINE: {
                if (curOpa.pars == NULL) {
                    break;
                }
                uint32_t y0 = curOpa.pars[0];
                uint32_t y1 = curOpa.pars[1];
                uint32_t x = curOpa.pars[2];
                uint8_t c = (uint8_t)curOpa.pars[3];
                innerDispVLine(y0, y1, x, c);
                vPortFree(curOpa.pars);
            } break;

            case DISPOPA_BOX: {
                if (curOpa.pars == NULL) {
                    break;
                }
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

                vPortFree(curOpa.pars);
                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_FILL_BOX: {
                if (curOpa.pars == NULL) {
                    break;
                }
                uint32_t x0 = curOpa.pars[0];
                uint32_t y0 = curOpa.pars[1];
                uint32_t x1 = curOpa.pars[2];
                uint32_t y1 = curOpa.pars[3];
                uint8_t c = (uint8_t)curOpa.pars[4];
                TaskHandle_t waiter = (TaskHandle_t)curOpa.pars[5];

                if (x1 >= x0 && y1 >= y0 && y0 < DISP_SCREEN_HEIGHT) {
                    uint32_t y_max = (y1 < DISP_SCREEN_HEIGHT) ? y1 : (DISP_SCREEN_HEIGHT - 1U);
                    for (uint32_t y = y0; y <= y_max; y++) {
                        innerDispHLine(x0, x1, y, c);
                    }
                }

                vPortFree(curOpa.pars);
                if (waiter != NULL) {
                    xTaskNotifyGive(waiter);
                }
            } break;

            case DISPOPA_SET_INDICATE: {
                if (curOpa.pars != NULL) {
                    vPortFree(curOpa.pars);
                }
            } break;

            case DISPOPA_READ_VRAM: {
                if (curOpa.pars == NULL) {
                    break;
                }
                uint32_t x_start = curOpa.pars[0];
                uint32_t y_start = curOpa.pars[1];
                uint32_t x_end = curOpa.pars[2];
                uint32_t y_end = curOpa.pars[3];
                uint8_t *buf = (uint8_t *)curOpa.pars[4];
                volatile bool *fin = (volatile bool *)curOpa.pars[5];

                if (buf != NULL && x_end >= x_start && y_end >= y_start) {
                    portDispReadBackVRAM(x_start, y_start, x_end, y_end, buf);
                }

                vPortFree(curOpa.pars);
                if (fin != NULL) {
                    *fin = true;
                }
            } break;

            default:
                if (curOpa.pars != NULL) {
                    vPortFree(curOpa.pars);
                }
                break;
            }
        }
    }
}

void DisplayInit(void) {
    DisplayOpaQueue = xQueueCreate(4, sizeof(DisplayOpaQueue_t));
    portDispDeviceInit();
}
