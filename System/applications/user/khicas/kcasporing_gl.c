
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kcasporing_gl.h"
#include "sys_llapi.h"

#include "porting.h"

#include "keyboard_gii39.h"

extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char VGA_Ascii_6x12[];
extern const unsigned char orp_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];
extern const unsigned char VGA_Ascii_7x14[];

// extern "C" {
char *virtual_screen = NULL;

char *scale_vir_screen = NULL;

/* Fixed 4 KB reserved region at 0x02000000..0x02000FFF (paired with KhiCAS tab16/24/48
 * in Script/sys_ld.script where vmRAM starts at 0x02008000). Never pass to vPortFree(). */
char *screen_1bpp = (char *)0x02000000;

#define VGL_STRIP_ROWS 16
static unsigned char g_strip_buf[VIR_LCD_PIX_W * VGL_STRIP_ROWS] __attribute__((aligned(4)));

/* Little-endian 4-bit to 4-pixel (8bpp grayscale 0x00/0xFF) lookup table */
static const uint32_t g_nibble_to_px4[16] = {
    0x00000000U, 0x000000FFU, 0x0000FF00U, 0x0000FFFFU,
    0x00FF0000U, 0x00FF00FFU, 0x00FFFF00U, 0x00FFFFFFU,
    0xFF000000U, 0xFF0000FFU, 0xFF00FF00U, 0xFF00FFFFU,
    0xFFFF0000U, 0xFFFF00FFU, 0xFFFFFF00U, 0xFFFFFFFFU
};

static volatile bool g_dirty = false;
static unsigned int g_dirty_y0 = VIR_LCD_PIX_H;
static unsigned int g_dirty_y1 = 0U;

static StaticSemaphore_t g_flush_mutex_buf;
static SemaphoreHandle_t g_flush_mutex = NULL;

#define VGL_KEY_REPEAT_DELAY_MS     260U
#define VGL_KEY_REPEAT_INTERVAL_MS  45U

static int g_held_key = -1;
static uint32_t g_next_repeat_ms = 0U;

#define X_OFFSET    (0)
#define Y_OFFSET    (-10)
#define X_SCALE     (0.68)
#define Y_SCALE     (0.55 + 0.1)

#define STRING_Y_SCALE  (1.0)
#define STRING_X_SCALE  (1.0)

#define SCALE_ENABLE    (0)

static int console_x = 0;
static int console_y = 0;

static int cursor_x = 0;
static int cursor_y = 0;

static volatile bool cursor_enable = false;
static volatile bool concur_reverse = false;

static TaskHandle_t g_flush_task_handle = NULL;
static TaskHandle_t g_console_task_handle = NULL;
static volatile bool g_flush_task_running = false;
static volatile bool g_console_task_running = false;

static StaticTask_t g_flush_task_tcb;
static StackType_t g_flush_task_stack[512] __attribute__((aligned(8)));
static StaticTask_t g_console_task_tcb;
static StackType_t g_console_task_stack[512] __attribute__((aligned(8)));

extern volatile bool khicasRunning;
int khicas_1bpp = 1; // assumes W is a multiple of 8

static void vGL_mark_dirty(unsigned int y0, unsigned int y1)
{
  if (y0 >= VIR_LCD_PIX_H) {
    return;
  }
  if (y1 >= VIR_LCD_PIX_H) {
    y1 = VIR_LCD_PIX_H - 1U;
  }
  if (y0 > y1) {
    return;
  }

  taskENTER_CRITICAL();
  if (!g_dirty) {
    g_dirty = true;
    g_dirty_y0 = y0;
    g_dirty_y1 = y1;
  } else {
    if (y0 < g_dirty_y0) {
      g_dirty_y0 = y0;
    }
    if (y1 > g_dirty_y1) {
      g_dirty_y1 = y1;
    }
  }
  taskEXIT_CRITICAL();
}

void vGL_FlushDirty(bool force_full)
{
  /* Fast path when nothing is dirty: zero mutex / zero SWI calls */
  if (!force_full && !g_dirty) {
    return;
  }

  if (g_flush_mutex == NULL) {
    g_flush_mutex = xSemaphoreCreateMutexStatic(&g_flush_mutex_buf);
  }
  if (g_flush_mutex != NULL) {
    if (xSemaphoreTake(g_flush_mutex, portMAX_DELAY) != pdTRUE) {
      return;
    }
  }

  unsigned int y0 = 0U;
  unsigned int y1 = 0U;
  bool do_flush = false;

  taskENTER_CRITICAL();
  if (force_full) {
    y0 = 0U;
    y1 = VIR_LCD_PIX_H - 1U;
    g_dirty = false;
    g_dirty_y0 = VIR_LCD_PIX_H;
    g_dirty_y1 = 0U;
    do_flush = true;
  } else if (g_dirty) {
    y0 = g_dirty_y0;
    y1 = g_dirty_y1;
    g_dirty = false;
    g_dirty_y0 = VIR_LCD_PIX_H;
    g_dirty_y1 = 0U;
    do_flush = true;
  }
  taskEXIT_CRITICAL();

  if (do_flush) {
    if (y1 >= VIR_LCD_PIX_H) {
      y1 = VIR_LCD_PIX_H - 1U;
    }

    if (y0 <= y1) {
      if (khicas_1bpp) {
        const unsigned int row_bytes = VIR_LCD_PIX_W / 8U;
        for (unsigned int sy = y0; sy <= y1; ) {
          unsigned int rows = y1 - sy + 1U;
          if (rows > VGL_STRIP_ROWS) {
            rows = VGL_STRIP_ROWS;
          }

          const unsigned char *src = (const unsigned char *)screen_1bpp + sy * row_bytes;
          unsigned char *dest = g_strip_buf;
          unsigned int total_bytes = rows * row_bytes;

          for (unsigned int i = 0U; i < total_bytes; ++i) {
            unsigned char cur = src[i];
            uint32_t lo = g_nibble_to_px4[cur & 0x0FU];
            uint32_t hi = g_nibble_to_px4[cur >> 4];
            memcpy(dest, &lo, sizeof(lo));
            memcpy(dest + 4, &hi, sizeof(hi));
            dest += 8;
          }

          ll_disp_put_area((uint8_t *)g_strip_buf, 0U, (uint32_t)sy,
                           (uint32_t)(VIR_LCD_PIX_W - 1U), (uint32_t)(sy + rows - 1U));
          sy += rows;
        }
      } else if (virtual_screen != NULL) {
#if SCALE_ENABLE
        if (scale_vir_screen != NULL) {
          float xsrc = 0, ysrc = 0;
          int xdst = 0, ydst = 0;

          while (ydst < VIR_LCD_PIX_H) {
            while (xdst < VIR_LCD_PIX_W) {
              int sx = (int)xsrc + X_OFFSET;
              int sy = (int)ysrc + Y_OFFSET;
              if (sx >= 0 && sx < VIR_LCD_PIX_W && sy >= 0 && sy < VIR_LCD_PIX_H) {
                scale_vir_screen[xdst + ydst * VIR_LCD_PIX_W] = virtual_screen[sx + sy * VIR_LCD_PIX_W];
              } else {
                scale_vir_screen[xdst + ydst * VIR_LCD_PIX_W] = (char)COLOR_WHITE;
              }
              xsrc += X_SCALE;
              xdst++;
            }
            xdst = 0;
            xsrc = 0;
            ydst++;
            ysrc += Y_SCALE;
          }
          ll_disp_put_area((uint8_t *)scale_vir_screen, 0U, 0U,
                           (uint32_t)(VIR_LCD_PIX_W - 1U), (uint32_t)(VIR_LCD_PIX_H - 1U));
        }
#else
        ll_disp_put_area((uint8_t *)(virtual_screen + y0 * VIR_LCD_PIX_W),
                         0U, (uint32_t)y0,
                         (uint32_t)(VIR_LCD_PIX_W - 1U), (uint32_t)y1);
#endif
      }
    }
  }

  if (g_flush_mutex != NULL) {
    xSemaphoreGive(g_flush_mutex);
  }
}

void vGL_FlushVScreen(void)
{
  vGL_FlushDirty(true);
}

static inline void vGL_set_pixel_nodirty(unsigned int x, unsigned int y, int c)
{
  if (x >= VIR_LCD_PIX_W || y >= VIR_LCD_PIX_H) {
    return;
  }
  if (khicas_1bpp) {
    unsigned char shift = (unsigned char)(1U << (x & 7U));
    unsigned int pos = (x + VIR_LCD_PIX_W * y) >> 3;
    if (c) {
      screen_1bpp[pos] |= (char)shift;
    } else {
      screen_1bpp[pos] &= (char)(~shift);
    }
  } else if (virtual_screen != NULL) {
    virtual_screen[x + y * VIR_LCD_PIX_W] = (char)c;
  }
}

void vGL_set_pixel(unsigned x, unsigned y, int c) {
  if (x >= VIR_LCD_PIX_W || y >= VIR_LCD_PIX_H) {
    return;
  }
  vGL_set_pixel_nodirty(x, y, c);
  vGL_mark_dirty(y, y);
}

void vGL_SetPoint(unsigned int x, unsigned int y, int c)
{
  if (x >= VIR_LCD_PIX_W) {
    x = VIR_LCD_PIX_W - 1;
  }
  if (y >= VIR_LCD_PIX_H) {
    y = VIR_LCD_PIX_H - 1;
  }
  vGL_set_pixel(x, y, c);
}

int vGL_GetPoint(unsigned int x, unsigned int y)
{
  if (x >= VIR_LCD_PIX_W) {
    x = VIR_LCD_PIX_W - 1;
  }
  if (y >= VIR_LCD_PIX_H) {
    y = VIR_LCD_PIX_H - 1;
  }
  if (khicas_1bpp) {
    unsigned char shift = (unsigned char)(1U << (x & 7U));
    unsigned int pos = (x + VIR_LCD_PIX_W * y) >> 3;
    return ((unsigned char)screen_1bpp[pos] & shift) ? 0xff : 0;
  }
  if (virtual_screen == NULL) {
    return 0;
  }
  return (unsigned char)virtual_screen[x + y * VIR_LCD_PIX_W];
}

static bool vGL_putChar_nodirty(int x0, int y0, char ch, int fg, int bg, int fontSize,
                                unsigned int *out_font_h)
{
  unsigned int font_w;
  unsigned int font_h;
  const unsigned char *pCh;
  unsigned char uch = (unsigned char)ch;

  /* Ascii font tables cover 0x20 (' ') .. 0x7E ('~') (95 glyphs) */
  if (uch < (unsigned char)' ' || uch > (unsigned char)'~') {
    return false;
  }

  switch (fontSize) {
  case 8:
    font_w = 8;
    font_h = 8;
    pCh = VGA_Ascii_5x8 + (uch - (unsigned char)' ') * font_h;
    break;

  case 12:
    font_w = 8;
    font_h = 12;
    pCh = orp_Ascii_6x12 + (uch - (unsigned char)' ') * font_h;
    break;

  case 16:
    font_w = 8;
    font_h = 16;
    pCh = VGA_Ascii_8x16 + (uch - (unsigned char)' ') * font_h;
    break;

  case 14:
    font_w = 7;
    font_h = 14;
    pCh = VGA_Ascii_7x14 + (uch - (unsigned char)' ') * font_h;
    break;

  default:
    return false;
  }

  if (out_font_h != NULL) {
    *out_font_h = font_h;
  }

  if (x0 >= VIR_LCD_PIX_W || y0 >= VIR_LCD_PIX_H ||
      x0 + (int)font_w <= 0 || y0 + (int)font_h <= 0) {
    return false;
  }

  for (unsigned int y = 0; y < font_h; y++) {
    int py = y0 + (int)y;
    if (py >= 0 && py < VIR_LCD_PIX_H) {
      unsigned char row = *pCh;
      for (unsigned int x = 0; x < font_w; x++) {
        int px = x0 + (int)x;
        if (px >= 0 && px < VIR_LCD_PIX_W) {
          vGL_set_pixel_nodirty((unsigned int)px, (unsigned int)py,
                                ((row << x) & 0x80U) ? fg : bg);
        }
      }
    }
    pCh++;
  }
  return true;
}

void vGL_putChar(int x0, int y0, char ch, int fg, int bg, int fontSize) {
  unsigned int font_h = 0U;
  if (!vGL_putChar_nodirty(x0, y0, ch, fg, bg, fontSize, &font_h)) {
    return;
  }
  int vis_y0 = (y0 < 0) ? 0 : y0;
  int vis_y1 = y0 + (int)font_h - 1;
  if (vis_y1 >= VIR_LCD_PIX_H) {
    vis_y1 = VIR_LCD_PIX_H - 1;
  }
  if (vis_y0 <= vis_y1) {
    vGL_mark_dirty((unsigned int)vis_y0, (unsigned int)vis_y1);
  }
}

void vGL_putString(int x0, int y0, const char *s, int fg, int bg, int fontSize) {
  int font_w;
  int x = 0;
  unsigned int font_h = 0U;
  bool drew_any = false;

  if (s == NULL) {
    return;
  }

  if (fontSize <= 16) {
    switch (fontSize) {
    case 8:
      font_w = 5;
      break;
    case 12:
      font_w = 6;
      break;
    case 14:
      font_w = 7;
      break;
    case 16:
      font_w = 8;
      break;
    default:
      font_w = 8;
      break;
    }

    while (*s) {
      if (x0 + x >= VIR_LCD_PIX_W) {
        break;
      }
      if (vGL_putChar_nodirty(x0 + x, y0, *s, fg, bg, fontSize, &font_h)) {
        drew_any = true;
      }
      s++;
      x += font_w;
    }
  }

  if (drew_any && font_h > 0U) {
    int vis_y0 = (y0 < 0) ? 0 : y0;
    int vis_y1 = y0 + (int)font_h - 1;
    if (vis_y1 >= VIR_LCD_PIX_H) {
      vis_y1 = VIR_LCD_PIX_H - 1;
    }
    if (vis_y0 <= vis_y1) {
      vGL_mark_dirty((unsigned int)vis_y0, (unsigned int)vis_y1);
    }
  }
}

void vGL_clearArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) {
  if (x0 >= VIR_LCD_PIX_W || y0 >= VIR_LCD_PIX_H) {
    return;
  }
  if (x1 > VIR_LCD_PIX_W) {
    x1 = VIR_LCD_PIX_W;
  }
  if (y1 > VIR_LCD_PIX_H) {
    y1 = VIR_LCD_PIX_H;
  }
  if (x0 >= x1 || y0 >= y1) {
    return;
  }

  if (khicas_1bpp && x0 == 0U && x1 == VIR_LCD_PIX_W) {
    memset(screen_1bpp + y0 * (VIR_LCD_PIX_W / 8U), 0xFF, (y1 - y0) * (VIR_LCD_PIX_W / 8U));
  } else {
    for (unsigned int y = y0; y < y1; y++) {
      for (unsigned int x = x0; x < x1; x++) {
        vGL_set_pixel_nodirty(x, y, COLOR_WHITE);
      }
    }
  }

  vGL_mark_dirty(y0, y1 - 1U);
}

void vGL_setArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1, unsigned int color)
{
  if (x0 >= VIR_LCD_PIX_W || y0 >= VIR_LCD_PIX_H) {
    return;
  }
  if (x1 > VIR_LCD_PIX_W) {
    x1 = VIR_LCD_PIX_W;
  }
  if (y1 > VIR_LCD_PIX_H) {
    y1 = VIR_LCD_PIX_H;
  }
  if (x0 >= x1 || y0 >= y1) {
    return;
  }

  if (khicas_1bpp && x0 == 0U && x1 == VIR_LCD_PIX_W) {
    memset(screen_1bpp + y0 * (VIR_LCD_PIX_W / 8U), (color != 0U) ? 0xFF : 0x00,
           (y1 - y0) * (VIR_LCD_PIX_W / 8U));
  } else {
    for (unsigned int y = y0; y < y1; y++) {
      for (unsigned int x = x0; x < x1; x++) {
        vGL_set_pixel_nodirty(x, y, (int)color);
      }
    }
  }

  vGL_mark_dirty(y0, y1 - 1U);
}

void vGL_ConsLocate(int x, int y)
{
  console_x = x;
  console_y = y;
}

void vGL_ConsOut(char *s, bool rev)
{
  if (s == NULL) {
    return;
  }
  if (rev) {
    vGL_putString(console_x * 6, console_y * 12, s, COLOR_WHITE, COLOR_BLACK, 12);
  } else {
    vGL_putString(console_x * 6, console_y * 12, s, COLOR_BLACK, COLOR_WHITE, 12);
  }
}

void vGL_reverseArea(unsigned int x0, unsigned int y0, unsigned int x1, unsigned int y1) {
  if (x0 >= VIR_LCD_PIX_W || y0 >= VIR_LCD_PIX_H) {
    return;
  }
  if (x1 > VIR_LCD_PIX_W) {
    x1 = VIR_LCD_PIX_W;
  }
  if (y1 > VIR_LCD_PIX_H) {
    y1 = VIR_LCD_PIX_H;
  }
  if (x0 >= x1 || y0 >= y1) {
    return;
  }

  if (khicas_1bpp) {
    for (unsigned int y = y0; y < y1; y++) {
      for (unsigned int x = x0; x < x1; x++) {
        unsigned char shift = (unsigned char)(1U << (x & 7U));
        unsigned int pos = (x + VIR_LCD_PIX_W * y) >> 3;
        screen_1bpp[pos] ^= (char)shift;
      }
    }
  } else if (virtual_screen != NULL) {
    for (unsigned int y = y0; y < y1; y++) {
      for (unsigned int x = x0; x < x1; x++) {
        virtual_screen[x + y * VIR_LCD_PIX_W] = (char)(~virtual_screen[x + y * VIR_LCD_PIX_W]);
      }
    }
  }

  vGL_mark_dirty(y0, y1 - 1U);
}

static void vGL_flushTask(void *arg)
{
  (void)arg;

  while (khicasRunning) {
    vTaskDelay(pdMS_TO_TICKS(16));
    if (!khicasRunning) {
      break;
    }
    vGL_FlushDirty(false);
  }

  taskENTER_CRITICAL();
  g_flush_task_handle = NULL;
  g_flush_task_running = false;
  taskEXIT_CRITICAL();
  vTaskDelete(NULL);
}

extern int shell_fontw, shell_fonth;

static void vGL_concur_reverse(void)
{
  if (cursor_x < 0 || cursor_y < 0 || shell_fontw <= 0 || shell_fonth <= 0) {
    return;
  }
  concur_reverse = !concur_reverse;
  unsigned int x0 = (unsigned int)((cursor_x + 1) * shell_fontw);
  unsigned int y0 = (unsigned int)((cursor_y + 1) * shell_fonth);
  vGL_reverseArea(x0, y0, x0 + 1U, y0 + (unsigned int)shell_fonth);
}

void vGL_locateConcur(int x, int y)
{
  cursor_x = x;
  cursor_y = y;
}

void vGL_concurEnable(bool enable)
{
  if (!enable && concur_reverse) {
    vGL_concur_reverse();
  }
  cursor_enable = enable;
}

static void vGL_consoleTask(void *arg)
{
  (void)arg;
  unsigned int ticks = 0;

  while (khicasRunning) {
    if (ticks == 0U && cursor_enable) {
      vGL_concur_reverse();
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    ticks++;
    if (ticks >= 10U) {
      ticks = 0U;
    }
  }

  taskENTER_CRITICAL();
  g_console_task_handle = NULL;
  g_console_task_running = false;
  taskEXIT_CRITICAL();
  vTaskDelete(NULL);
}

void vGL_reset_key_state(void)
{
  g_held_key = -1;
  g_next_repeat_ms = 0U;
  for (int i = 0; i < 32; i++) {
    if (ll_vm_pop_key() == 0xFFFFFFFFU) {
      break;
    }
  }
}

void vGL_DeInitialize(void)
{
  khicasRunning = false;
  cursor_enable = false;
  concur_reverse = false;
  g_held_key = -1;
  g_next_repeat_ms = 0U;

  taskENTER_CRITICAL();
  g_dirty = false;
  g_dirty_y0 = VIR_LCD_PIX_H;
  g_dirty_y1 = 0U;
  taskEXIT_CRITICAL();

  /* Wait cleanly for background tasks to self-exit (max 300 ms) */
  for (int i = 0; i < 30 && (g_flush_task_running || g_console_task_running); i++) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  /* Fallback cleanup if a helper task failed to self-terminate */
  TaskHandle_t h_flush = NULL;
  TaskHandle_t h_console = NULL;
  taskENTER_CRITICAL();
  if (g_flush_task_running && g_flush_task_handle != NULL) {
    h_flush = g_flush_task_handle;
    g_flush_task_handle = NULL;
    g_flush_task_running = false;
  }
  if (g_console_task_running && g_console_task_handle != NULL) {
    h_console = g_console_task_handle;
    g_console_task_handle = NULL;
    g_console_task_running = false;
  }
  taskEXIT_CRITICAL();

  if (h_flush != NULL) {
    vTaskDelete(h_flush);
  }
  if (h_console != NULL) {
    vTaskDelete(h_console);
  }

  /* Yield briefly so IDLE task reaps the static helper TCBs cleanly before any re-entry */
  vTaskDelay(pdMS_TO_TICKS(20));

  if (virtual_screen != NULL) {
    vPortFree(virtual_screen);
    virtual_screen = NULL;
  }
#if SCALE_ENABLE
  if (scale_vir_screen != NULL) {
    vPortFree(scale_vir_screen);
    scale_vir_screen = NULL;
  }
#endif
  /* Never free screen_1bpp: it resides in the fixed 0x02000000 reserved region. */
}

int vGL_Initialize(void) {
  /* Ensure any prior helper tasks have stopped before re-initializing */
  if (g_flush_task_running || g_console_task_running) {
    vGL_DeInitialize();
  }

  g_flush_mutex = xSemaphoreCreateMutexStatic(&g_flush_mutex_buf);
  vGL_reset_key_state();

  khicasRunning = true;
  cursor_enable = false;
  concur_reverse = false;

  memset(screen_1bpp, COLOR_WHITE, (VIR_LCD_PIX_H * VIR_LCD_PIX_W) / 8);

  if (!khicas_1bpp) {
    if (virtual_screen == NULL) {
      virtual_screen = (char *)pvPortMalloc(VIR_LCD_PIX_H * VIR_LCD_PIX_W);
    }
    if (virtual_screen == NULL) {
      printf("Failed to allocate virtual screen memory!\n");
      khicasRunning = false;
      return -1;
    }
    memset(virtual_screen, COLOR_WHITE, VIR_LCD_PIX_H * VIR_LCD_PIX_W);

#if SCALE_ENABLE
    if (scale_vir_screen == NULL) {
      scale_vir_screen = (char *)pvPortMalloc(VIR_LCD_PIX_H * VIR_LCD_PIX_W);
    }
    if (scale_vir_screen == NULL) {
      printf("Failed to allocate virtual scale screen memory!\n");
      vPortFree(virtual_screen);
      virtual_screen = NULL;
      khicasRunning = false;
      return -1;
    }
    memset(scale_vir_screen, COLOR_WHITE, VIR_LCD_PIX_H * VIR_LCD_PIX_W);
#endif
  }

  taskENTER_CRITICAL();
  g_dirty = true;
  g_dirty_y0 = 0U;
  g_dirty_y1 = VIR_LCD_PIX_H - 1U;
  taskEXIT_CRITICAL();

  g_flush_task_running = true;
  g_flush_task_handle = xTaskCreateStatic(vGL_flushTask, "vGLRefTsk", 512, NULL,
                                          configMAX_PRIORITIES - 3, g_flush_task_stack, &g_flush_task_tcb);
  if (g_flush_task_handle == NULL) {
    g_flush_task_running = false;
    vGL_DeInitialize();
    return -1;
  }

  g_console_task_running = true;
  g_console_task_handle = xTaskCreateStatic(vGL_consoleTask, "vGLConsoleTsk", 512, NULL,
                                            configMAX_PRIORITIES - 3, g_console_task_stack, &g_console_task_tcb);
  if (g_console_task_handle == NULL) {
    g_console_task_running = false;
    vGL_DeInitialize();
    return -1;
  }

  return 0;
}

extern volatile bool interrupted;
extern volatile bool ctrl_c;

bool vGL_chkEsc(void)
{
  if (ll_vm_is_key_down(KEY_ON) != 0U) {
    ctrl_c = true;
    interrupted = true;
    return true;
  }
  return false;
}

static bool vGL_is_repeatable_key(int k)
{
  switch (k) {
  case KEY_UP:
  case KEY_DOWN:
  case KEY_LEFT:
  case KEY_RIGHT:
  case KEY_BACKSPACE:
  case KEY_PLUS:
  case KEY_SUBTRACTION:
  case KEY_MULTIPLICATION:
  case KEY_DIVISION:
  case KEY_0:
  case KEY_1:
  case KEY_2:
  case KEY_3:
  case KEY_4:
  case KEY_5:
  case KEY_6:
  case KEY_7:
  case KEY_8:
  case KEY_9:
    return true;
  default:
    return false;
  }
}

bool vGL_getkey(int *keyid)
{
  if (keyid == NULL) {
    return false;
  }

  /* Flush any pending console redraw immediately before waiting for input */
  vGL_FlushDirty(false);

  while (khicasRunning) {
    uint32_t ev;
    while ((ev = ll_vm_pop_key()) != 0xFFFFFFFFU) {
      uint32_t k = ev & 0xFFFFU;
      uint32_t press = (ev >> 16) & 1U;
      if (press != 0U) {
        if (vGL_is_repeatable_key((int)k)) {
          g_held_key = (int)k;
          g_next_repeat_ms = ll_get_time_ms() + VGL_KEY_REPEAT_DELAY_MS;
        } else {
          g_held_key = -1;
        }
        *keyid = (int)k;
        return true;
      } else {
        if ((int)k == g_held_key) {
          g_held_key = -1;
        }
      }
    }

    if (g_held_key >= 0) {
      if (ll_vm_is_key_down((uint32_t)g_held_key) == 0U) {
        g_held_key = -1;
      } else {
        uint32_t now = ll_get_time_ms();
        if ((int32_t)(now - g_next_repeat_ms) >= 0) {
          g_next_repeat_ms = now + VGL_KEY_REPEAT_INTERVAL_MS;
          *keyid = g_held_key;
          return true;
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }

  *keyid = -1;
  return false;
}


// Created from bdf2c Version 3, (c) 2009, 2010 by Lutz Sammer
//	License AGPLv3: GNU Affero General Public License version 3
	/// @{ defines to have human readable font files
#define ________ 0x00
#define _______X 0x01
#define ______X_ 0x02
#define ______XX 0x03
#define _____X__ 0x04
#define _____X_X 0x05
#define _____XX_ 0x06
#define _____XXX 0x07
#define ____X___ 0x08
#define ____X__X 0x09
#define ____X_X_ 0x0A
#define ____X_XX 0x0B
#define ____XX__ 0x0C
#define ____XX_X 0x0D
#define ____XXX_ 0x0E
#define ____XXXX 0x0F
#define ___X____ 0x10
#define ___X___X 0x11
#define ___X__X_ 0x12
#define ___X__XX 0x13
#define ___X_X__ 0x14
#define ___X_X_X 0x15
#define ___X_XX_ 0x16
#define ___X_XXX 0x17
#define ___XX___ 0x18
#define ___XX__X 0x19
#define ___XX_X_ 0x1A
#define ___XX_XX 0x1B
#define ___XXX__ 0x1C
#define ___XXX_X 0x1D
#define ___XXXX_ 0x1E
#define ___XXXXX 0x1F
#define __X_____ 0x20
#define __X____X 0x21
#define __X___X_ 0x22
#define __X___XX 0x23
#define __X__X__ 0x24
#define __X__X_X 0x25
#define __X__XX_ 0x26
#define __X__XXX 0x27
#define __X_X___ 0x28
#define __X_X__X 0x29
#define __X_X_X_ 0x2A
#define __X_X_XX 0x2B
#define __X_XX__ 0x2C
#define __X_XX_X 0x2D
#define __X_XXX_ 0x2E
#define __X_XXXX 0x2F
#define __XX____ 0x30
#define __XX___X 0x31
#define __XX__X_ 0x32
#define __XX__XX 0x33
#define __XX_X__ 0x34
#define __XX_X_X 0x35
#define __XX_XX_ 0x36
#define __XX_XXX 0x37
#define __XXX___ 0x38
#define __XXX__X 0x39
#define __XXX_X_ 0x3A
#define __XXX_XX 0x3B
#define __XXXX__ 0x3C
#define __XXXX_X 0x3D
#define __XXXXX_ 0x3E
#define __XXXXXX 0x3F
#define _X______ 0x40
#define _X_____X 0x41
#define _X____X_ 0x42
#define _X____XX 0x43
#define _X___X__ 0x44
#define _X___X_X 0x45
#define _X___XX_ 0x46
#define _X___XXX 0x47
#define _X__X___ 0x48
#define _X__X__X 0x49
#define _X__X_X_ 0x4A
#define _X__X_XX 0x4B
#define _X__XX__ 0x4C
#define _X__XX_X 0x4D
#define _X__XXX_ 0x4E
#define _X__XXXX 0x4F
#define _X_X____ 0x50
#define _X_X___X 0x51
#define _X_X__X_ 0x52
#define _X_X__XX 0x53
#define _X_X_X__ 0x54
#define _X_X_X_X 0x55
#define _X_X_XX_ 0x56
#define _X_X_XXX 0x57
#define _X_XX___ 0x58
#define _X_XX__X 0x59
#define _X_XX_X_ 0x5A
#define _X_XX_XX 0x5B
#define _X_XXX__ 0x5C
#define _X_XXX_X 0x5D
#define _X_XXXX_ 0x5E
#define _X_XXXXX 0x5F
#define _XX_____ 0x60
#define _XX____X 0x61
#define _XX___X_ 0x62
#define _XX___XX 0x63
#define _XX__X__ 0x64
#define _XX__X_X 0x65
#define _XX__XX_ 0x66
#define _XX__XXX 0x67
#define _XX_X___ 0x68
#define _XX_X__X 0x69
#define _XX_X_X_ 0x6A
#define _XX_X_XX 0x6B
#define _XX_XX__ 0x6C
#define _XX_XX_X 0x6D
#define _XX_XXX_ 0x6E
#define _XX_XXXX 0x6F
#define _XXX____ 0x70
#define _XXX___X 0x71
#define _XXX__X_ 0x72
#define _XXX__XX 0x73
#define _XXX_X__ 0x74
#define _XXX_X_X 0x75
#define _XXX_XX_ 0x76
#define _XXX_XXX 0x77
#define _XXXX___ 0x78
#define _XXXX__X 0x79
#define _XXXX_X_ 0x7A
#define _XXXX_XX 0x7B
#define _XXXXX__ 0x7C
#define _XXXXX_X 0x7D
#define _XXXXXX_ 0x7E
#define _XXXXXXX 0x7F
#define X_______ 0x80
#define X______X 0x81
#define X_____X_ 0x82
#define X_____XX 0x83
#define X____X__ 0x84
#define X____X_X 0x85
#define X____XX_ 0x86
#define X____XXX 0x87
#define X___X___ 0x88
#define X___X__X 0x89
#define X___X_X_ 0x8A
#define X___X_XX 0x8B
#define X___XX__ 0x8C
#define X___XX_X 0x8D
#define X___XXX_ 0x8E
#define X___XXXX 0x8F
#define X__X____ 0x90
#define X__X___X 0x91
#define X__X__X_ 0x92
#define X__X__XX 0x93
#define X__X_X__ 0x94
#define X__X_X_X 0x95
#define X__X_XX_ 0x96
#define X__X_XXX 0x97
#define X__XX___ 0x98
#define X__XX__X 0x99
#define X__XX_X_ 0x9A
#define X__XX_XX 0x9B
#define X__XXX__ 0x9C
#define X__XXX_X 0x9D
#define X__XXXX_ 0x9E
#define X__XXXXX 0x9F
#define X_X_____ 0xA0
#define X_X____X 0xA1
#define X_X___X_ 0xA2
#define X_X___XX 0xA3
#define X_X__X__ 0xA4
#define X_X__X_X 0xA5
#define X_X__XX_ 0xA6
#define X_X__XXX 0xA7
#define X_X_X___ 0xA8
#define X_X_X__X 0xA9
#define X_X_X_X_ 0xAA
#define X_X_X_XX 0xAB
#define X_X_XX__ 0xAC
#define X_X_XX_X 0xAD
#define X_X_XXX_ 0xAE
#define X_X_XXXX 0xAF
#define X_XX____ 0xB0
#define X_XX___X 0xB1
#define X_XX__X_ 0xB2
#define X_XX__XX 0xB3
#define X_XX_X__ 0xB4
#define X_XX_X_X 0xB5
#define X_XX_XX_ 0xB6
#define X_XX_XXX 0xB7
#define X_XXX___ 0xB8
#define X_XXX__X 0xB9
#define X_XXX_X_ 0xBA
#define X_XXX_XX 0xBB
#define X_XXXX__ 0xBC
#define X_XXXX_X 0xBD
#define X_XXXXX_ 0xBE
#define X_XXXXXX 0xBF
#define XX______ 0xC0
#define XX_____X 0xC1
#define XX____X_ 0xC2
#define XX____XX 0xC3
#define XX___X__ 0xC4
#define XX___X_X 0xC5
#define XX___XX_ 0xC6
#define XX___XXX 0xC7
#define XX__X___ 0xC8
#define XX__X__X 0xC9
#define XX__X_X_ 0xCA
#define XX__X_XX 0xCB
#define XX__XX__ 0xCC
#define XX__XX_X 0xCD
#define XX__XXX_ 0xCE
#define XX__XXXX 0xCF
#define XX_X____ 0xD0
#define XX_X___X 0xD1
#define XX_X__X_ 0xD2
#define XX_X__XX 0xD3
#define XX_X_X__ 0xD4
#define XX_X_X_X 0xD5
#define XX_X_XX_ 0xD6
#define XX_X_XXX 0xD7
#define XX_XX___ 0xD8
#define XX_XX__X 0xD9
#define XX_XX_X_ 0xDA
#define XX_XX_XX 0xDB
#define XX_XXX__ 0xDC
#define XX_XXX_X 0xDD
#define XX_XXXX_ 0xDE
#define XX_XXXXX 0xDF
#define XXX_____ 0xE0
#define XXX____X 0xE1
#define XXX___X_ 0xE2
#define XXX___XX 0xE3
#define XXX__X__ 0xE4
#define XXX__X_X 0xE5
#define XXX__XX_ 0xE6
#define XXX__XXX 0xE7
#define XXX_X___ 0xE8
#define XXX_X__X 0xE9
#define XXX_X_X_ 0xEA
#define XXX_X_XX 0xEB
#define XXX_XX__ 0xEC
#define XXX_XX_X 0xED
#define XXX_XXX_ 0xEE
#define XXX_XXXX 0xEF
#define XXXX____ 0xF0
#define XXXX___X 0xF1
#define XXXX__X_ 0xF2
#define XXXX__XX 0xF3
#define XXXX_X__ 0xF4
#define XXXX_X_X 0xF5
#define XXXX_XX_ 0xF6
#define XXXX_XXX 0xF7
#define XXXXX___ 0xF8
#define XXXXX__X 0xF9
#define XXXXX_X_ 0xFA
#define XXXXX_XX 0xFB
#define XXXXXX__ 0xFC
#define XXXXXX_X 0xFD
#define XXXXXXX_ 0xFE
#define XXXXXXXX 0xFF
	/// @}


	/// character bitmap for each encoding
const unsigned char VGA_Ascii_7x14[] =   {           // ASCII
//  32 $20 'char32'
//	width 7, bbx 0, bby 0, bbw 1, bbh 1
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  33 $21 'char33'
//	width 7, bbx 2, bby 0, bbw 2, bbh 10
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  34 $22 'char34'
//	width 7, bbx 1, bby 6, bbw 5, bbh 4
	_XX_XX__,
	_XX_XX__,
	_XX_XX__,
	_XX_XX__,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  35 $23 'char35'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_X__X___,
	_XX_X___,
	XXXXXX__,
	XXXXXX__,
	_X__X___,
	_X__X___,
	XXXXXX__,
	XXXXXX__,
	_X_XX___,
	_X__X___,
	________,
	________,
	________,
	________,
//  36 $24 'char36'
//	width 7, bbx 0, bby -1, bbw 6, bbh 12
	__XX____,
	__XX____,
	_XXXXX__,
	XX__XX__,
	XX______,
	_XXX____,
	__XXX___,
	____XX__,
	XX__XX__,
	XXXXX___,
	__XX____,
	__XX____,
	________,
	________,
//  37 $25 'char37'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  38 $26 'char38'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXX____,
	XX______,
	XX__X___,
	XX_XX___,
	_XXXXX__,
	XX_XX___,
	XX_XX___,
	XX_XX___,
	XX_XX___,
	_XX_XX__,
	________,
	________,
	________,
	________,
//  39 $27 'char39'
//	width 7, bbx 2, bby 6, bbw 2, bbh 4
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  40 $28 'char40'
//	width 7, bbx 1, bby -1, bbw 4, bbh 12
	___XX___,
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	__XX____,
	__XX____,
	___XX___,
	________,
	________,
//  41 $29 'char41'
//	width 7, bbx 1, bby -1, bbw 4, bbh 12
	_XX_____,
	__XX____,
	__XX____,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	_XX_____,
	________,
	________,
//  42 $2a 'char42'
//	width 7, bbx 0, bby 4, bbw 6, bbh 6
	________,
	________,
	________,
	________,
	__XX____,
	__XX____,
	XXXXXX__,
	__XX____,
	_XXXX___,
	_X__X___,
	________,
	________,
	________,
	________,
//  43 $2b 'char43'
//	width 7, bbx 0, bby 1, bbw 6, bbh 7
	________,
	________,
	________,
	__XX____,
	__XX____,
	__XX____,
	XXXXXX__,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  44 $2c 'char44'
//	width 7, bbx 1, bby -2, bbw 3, bbh 4
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	__XX____,
	__XX____,
	__XX____,
	_XX_____,
	________,
	________,
//  45 $2d 'char45'
//	width 7, bbx 0, bby 4, bbw 6, bbh 1
	________,
	________,
	________,
	________,
	________,
	________,
	XXXXXX__,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  46 $2e 'char46'
//	width 7, bbx 2, bby 0, bbw 2, bbh 2
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  47 $2f 'char47'
//	width 7, bbx 0, bby -1, bbw 6, bbh 12
	____XX__,
	____XX__,
	___XX___,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	_XX_____,
	XX______,
	XX______,
	________,
	________,
//  48 $30 'char48'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX_XXX__,
	XX_XXX__,
	XXX_XX__,
	XXX_XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  49 $31 'char49'
//	width 7, bbx 0, bby 0, bbw 4, bbh 10
	__XX____,
	_XXX____,
	XXXX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  50 $32 'char50'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	____XX__,
	___XX___,
	__XX____,
	_XX_____,
	XX______,
	XX______,
	XXXXXX__,
	________,
	________,
	________,
	________,
//  51 $33 'char51'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	____XX__,
	__XXX___,
	____XX__,
	____XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  52 $34 'char52'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	___XX___,
	__XXX___,
	__XXX___,
	_XXXX___,
	_X_XX___,
	XX_XX___,
	XX_XX___,
	XXXXXX__,
	___XX___,
	___XX___,
	________,
	________,
	________,
	________,
//  53 $35 'char53'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	XX______,
	XX______,
	XXXXX___,
	XX__XX__,
	____XX__,
	____XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  54 $36 'char54'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	XXXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  55 $37 'char55'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	XX__XX__,
	XX__XX__,
	___XX___,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  56 $38 'char56'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	_X_XX___,
	__XX____,
	_XX_X___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  57 $39 'char57'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXXX__,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  58 $3a 'char58'
//	width 7, bbx 2, bby 1, bbw 2, bbh 7
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
	________,
//  59 $3b 'char59'
//	width 7, bbx 1, bby -1, bbw 3, bbh 9
	________,
	________,
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	__XX____,
	__XX____,
	__XX____,
	_XX_____,
	________,
//  60 $3c 'char60'
//	width 7, bbx 0, bby 1, bbw 5, bbh 7
	________,
	________,
	________,
	___XX___,
	__XX____,
	_XX_____,
	XX______,
	_XX_____,
	__XX____,
	___XX___,
	________,
	________,
	________,
	________,
//  61 $3d 'char61'
//	width 7, bbx 0, bby 2, bbw 6, bbh 5
	________,
	________,
	________,
	XXXXXX__,
	________,
	________,
	________,
	XXXXXX__,
	________,
	________,
	________,
	________,
	________,
	________,
//  62 $3e 'char62'
//	width 7, bbx 1, bby 1, bbw 5, bbh 7
	________,
	________,
	________,
	_XX_____,
	__XX____,
	___XX___,
	____XX__,
	___XX___,
	__XX____,
	_XX_____,
	________,
	________,
	________,
	________,
//  63 $3f 'char63'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	____XX__,
	___XX___,
	__XX____,
	________,
	________,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  64 $40 'char64'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	__XXX___,
	_XX_XX__,
	XX___X__,
	XX_XXX__,
	XX_X_X__,
	XX_X_X__,
	XX_XXX__,
	XX__XX__,
	_XX_____,
	__XXX___,
	________,
	________,
	________,
	________,
//  65 $41 'char65'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	__XX____,
	__XX____,
	_XXXX___,
	_X_XX___,
	_X__X___,
	XX__XX__,
	XXXXXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  66 $42 'char66'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXX____,
	XX_XX___,
	XX_XX___,
	XX_XX___,
	XXXX____,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXX___,
	________,
	________,
	________,
	________,
//  67 $43 'char67'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX______,
	XX______,
	XX______,
	XX______,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  68 $44 'char68'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXX____,
	XX_XX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_XX___,
	XXXX____,
	________,
	________,
	________,
	________,
//  69 $45 'char69'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	XX______,
	XX______,
	XX______,
	XXXXX___,
	XX______,
	XX______,
	XX______,
	XX______,
	XXXXXX__,
	________,
	________,
	________,
	________,
//  70 $46 'char70'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	XX______,
	XX______,
	XX______,
	XXXXX___,
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	________,
	________,
	________,
	________,
//  71 $47 'char71'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX______,
	XX______,
	XX_XXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXX_X__,
	________,
	________,
	________,
	________,
//  72 $48 'char72'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  73 $49 'char73'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	XXXXXX__,
	________,
	________,
	________,
	________,
//  74 $4a 'char74'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXXX__,
	____XX__,
	____XX__,
	____XX__,
	____XX__,
	____XX__,
	____XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  75 $4b 'char75'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX_XX___,
	XX_XX___,
	XXXX____,
	XX_XX___,
	XX_XX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  76 $4c 'char76'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	XX______,
	XXXXXX__,
	________,
	________,
	________,
	________,
//  77 $4d 'char77'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XXXXXX__,
	XXXXXX__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  78 $4e 'char78'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XXX_XX__,
	XXX_XX__,
	XXX_XX__,
	XX_XXX__,
	XX_XXX__,
	XX_XXX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  79 $4f 'char79'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  80 $50 'char80'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXX___,
	XX______,
	XX______,
	XX______,
	XX______,
	________,
	________,
	________,
	________,
//  81 $51 'char81'
//	width 7, bbx 0, bby -2, bbw 6, bbh 12
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_XX___,
	_XXX____,
	___XXX__,
	____XX__,
	________,
	________,
//  82 $52 'char82'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXX___,
	XX_XX___,
	XX_XX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  83 $53 'char83'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX______,
	_XX_____,
	___XX___,
	____XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  84 $54 'char84'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  85 $55 'char85'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  86 $56 'char86'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_X__X___,
	_X__X___,
	_XXXX___,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  87 $57 'char87'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XXXXXX__,
	_XXXX___,
	________,
	________,
	________,
	________,
//  88 $58 'char88'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	_X__X___,
	_XXXX___,
	__XX____,
	__XX____,
	_XXXX___,
	_X__X___,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
//  89 $59 'char89'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_X__X___,
	_XXXX___,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
//  90 $5a 'char90'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XXXXXX__,
	____XX__,
	___XX___,
	___XX___,
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	XX______,
	XXXXXX__,
	________,
	________,
	________,
	________,
//  91 $5b 'char91'
//	width 7, bbx 1, bby -1, bbw 4, bbh 12
	_XXXX___,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XX_____,
	_XXXX___,
	________,
	________,
//  92 $5c 'char92'
//	width 7, bbx 0, bby -1, bbw 6, bbh 12
	XX______,
	XX______,
	_XX_____,
	_XX_____,
	_XX_____,
	__XX____,
	__XX____,
	___XX___,
	___XX___,
	___XX___,
	____XX__,
	____XX__,
	________,
	________,
//  93 $5d 'char93'
//	width 7, bbx 1, bby -1, bbw 4, bbh 12
	_XXXX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	_XXXX___,
	________,
	________,
//  94 $5e 'char94'
//	width 7, bbx 0, bby 4, bbw 6, bbh 6
	__XX____,
	__XX____,
	_XXXX___,
	_XXXX___,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  95 $5f 'char95'
//	width 7, bbx 0, bby -1, bbw 6, bbh 1
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	XXXXXX__,
	________,
	________,
	________,
	________,
	________,
//  96 $60 'char96'
//	width 7, bbx 1, bby 6, bbw 4, bbh 4
	_XX_____,
	_XXX____,
	__XXX___,
	___XX___,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
//  97 $61 'char97'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	_XXXX___,
	XX__XX__,
	____XX__,
	_XXXXX__,
	XX__XX__,
	XX__XX__,
	_XXXXX__,
	________,
	________,
	________,
	________,
//  98 $62 'char98'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX______,
	XX______,
	XX______,
	XX_XX___,
	XXX_XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXX___,
	________,
	________,
	________,
	________,
//  99 $63 'char99'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX______,
	XX______,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
// 100 $64 'char100'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	____XX__,
	____XX__,
	____XX__,
	_XXXXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_XXX__,
	_XX_XX__,
	________,
	________,
	________,
	________,
// 101 $65 'char101'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XXXXXX__,
	XX______,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
// 102 $66 'char102'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	___XXX__,
	__XX____,
	__XX____,
	XXXXXX__,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
// 103 $67 'char103'
//	width 7, bbx 0, bby -2, bbw 6, bbh 9
	________,
	________,
	________,
	_XXXXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	_XX_____,
	___XXX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
// 104 $68 'char104'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX______,
	XX______,
	XX______,
	XX_XX___,
	XXX_XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
// 105 $69 'char105'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	__XX____,
	__XX____,
	________,
	_XXX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	XXXXXX__,
	________,
	________,
	________,
	________,
// 106 $6a 'char106'
//	width 7, bbx 0, bby -2, bbw 5, bbh 12
	___XX___,
	___XX___,
	________,
	_XXXX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	___XX___,
	XX_XX___,
	_XXX____,
	________,
	________,
// 107 $6b 'char107'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	XX______,
	XX______,
	XX______,
	XX__XX__,
	XX_XX___,
	XXXX____,
	XXXX____,
	XX_XX___,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
// 108 $6c 'char108'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	_XXX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	XXXXXX__,
	________,
	________,
	________,
	________,
// 109 $6d 'char109'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX_XX___,
	XXXXXX__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	________,
	________,
	________,
	________,
// 110 $6e 'char110'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX_XX___,
	XXX_XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
// 111 $6f 'char111'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	_XXXX___,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
// 112 $70 'char112'
//	width 7, bbx 0, bby -2, bbw 6, bbh 9
	________,
	________,
	________,
	________,
	XX_XX___,
	XXX_XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XXXXX___,
	XX______,
	XX______,
	XX______,
	________,
// 113 $71 'char113'
//	width 7, bbx 0, bby -2, bbw 6, bbh 9
	________,
	________,
	________,
	________,
	_XXXXX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_XXX__,
	_XX_XX__,
	____XX__,
	____XX__,
	____XX__,
	________,
// 114 $72 'char114'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX_XX___,
	XXX_XX__,
	XX__XX__,
	XX______,
	XX______,
	XX______,
	XX______,
	________,
	________,
	________,
	________,
// 115 $73 'char115'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	_XXXX___,
	XX__XX__,
	XX______,
	_XXXX___,
	____XX__,
	XX__XX__,
	_XXXX___,
	________,
	________,
	________,
	________,
// 116 $74 'char116'
//	width 7, bbx 0, bby 0, bbw 6, bbh 10
	___X____,
	__XX____,
	__XX____,
	XXXXXX__,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	___XXX__,
	________,
	________,
	________,
	________,
// 117 $75 'char117'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	XX_XXX__,
	_XX_XX__,
	________,
	________,
	________,
	________,
// 118 $76 'char118'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_X__X___,
	_XXXX___,
	__XX____,
	__XX____,
	________,
	________,
	________,
	________,
// 119 $77 'char119'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX__XX__,
	XX__XX__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	XX_X_X__,
	_XXXX___,
	________,
	________,
	________,
	________,
// 120 $78 'char120'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XX__XX__,
	XX__XX__,
	_XXXX___,
	__XX____,
	_XXXX___,
	XX__XX__,
	XX__XX__,
	________,
	________,
	________,
	________,
// 121 $79 'char121'
//	width 7, bbx 0, bby -2, bbw 6, bbh 9
	________,
	________,
	________,
	XX__XX__,
	XX__XX__,
	XX__XX__,
	_X__X___,
	_XXXX___,
	__XX____,
	__XX____,
	_XX_____,
	_XX_____,
	________,
	________,
// 122 $7a 'char122'
//	width 7, bbx 0, bby 0, bbw 6, bbh 7
	________,
	________,
	________,
	XXXXXX__,
	____XX__,
	___XX___,
	__XX____,
	_XX_____,
	XX______,
	XXXXXX__,
	________,
	________,
	________,
	________,
// 123 $7b 'char123'
//	width 7, bbx 0, bby -1, bbw 6, bbh 12
	___XXX__,
	__XX____,
	__XX____,
	__XX____,
	___X____,
	XXX_____,
	XXX_____,
	___X____,
	__XX____,
	__XX____,
	__XX____,
	___XXX__,
	________,
	________,
// 124 $7c 'char124'
//	width 7, bbx 2, bby -1, bbw 2, bbh 12
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	__XX____,
	________,
	________,
// 125 $7d 'char125'
//	width 7, bbx 0, bby -1, bbw 6, bbh 12
	XXX_____,
	__XX____,
	__XX____,
	__XX____,
	__X_____,
	___XXX__,
	___XXX__,
	__X_____,
	__XX____,
	__XX____,
	__XX____,
	XXX_____,
	________,
	________,
// 126 $7e 'char126'
//	width 7, bbx 0, bby 3, bbw 6, bbh 4
	_XX__X__,
	XXXX_X__,
	X_XXXX__,
	X__XX___,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
// 160 $a0 'char160'
//	width 7, bbx 0, bby 0, bbw 1, bbh 1
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
	________,
};
