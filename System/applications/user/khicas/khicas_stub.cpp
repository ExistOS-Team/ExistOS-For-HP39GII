#include "sys_llapi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "FreeRTOS.h"
#include "task.h"

#include "SysConf.h"

#if FS_TYPE == FS_FATFS
    #include "filesystem/fatfs/ff.h"
#else
    #include "filesystem/littlefs/lfs.h"
#endif

#include "porting.h"
#include "menuGUI.h"
#include "kcasporing_gl.h"
#include "keyboard_gii39.h"
#include "SystemUI.h"
#include "SystemFs.h"

extern "C" {

extern void NotifyKhiCASExit(void);
void kcas_timer_deinit(void);
void Bfile_CloseAll(void);

volatile bool khicasRunning = false;

char keyStatus = 0;
int intBit = 0;
int rshift = 0;
static volatile bool g_busy_ind = false;

void (*XcasExitCb)(void) = NULL;

char Setup_GetEntry(unsigned int index) {
    if (index == 0x14) {
        return keyStatus;
    }
    return 0;
}

void flush_indBit(void) {
    intBit = 0;
    intBit |= (keyStatus & 1) ? INDICATE_LEFT : 0;
    intBit |= (keyStatus & 4) ? INDICATE_A__Z : 0;
    intBit |= (keyStatus & 8) ? INDICATE_a__z : 0;
    intBit |= rshift ? INDICATE_RIGHT : 0;
    ll_disp_set_indicator(intBit | (g_busy_ind ? INDICATE_BUSY : 0), -1);
}

void khicas_set_busy(bool busy) {
    g_busy_ind = busy;
    flush_indBit();
}

char *Setup_SetEntry(unsigned int index, char setting) {
    if (index == 0x14) {
        keyStatus = setting;
        flush_indBit();
        return NULL;
    }
    return NULL;
}

#define INPUT_MAP_CASE(_rawin, normal, shift_l, shift_r, alpha_capital, alpha_small) \
    case _rawin: { \
        if (keyStatus & 1) { \
            *out_key = (shift_l); \
            if (consume_modifiers) { keyStatus = 0; flush_indBit(); } \
        } else if (rshift) { \
            *out_key = (shift_r); \
            if (consume_modifiers) { rshift = 0; flush_indBit(); } \
        } else if (keyStatus & 4) { \
            *out_key = (alpha_small); \
            if (consume_modifiers) { if (!(keyStatus & 0x80)) keyStatus = 0; flush_indBit(); } \
        } else if (keyStatus & 8) { \
            *out_key = (alpha_capital); \
            if (consume_modifiers) { if (!(keyStatus & 0x80)) keyStatus = 0; flush_indBit(); } \
        } else { \
            *out_key = (normal); \
        } \
        return true; \
    }

static bool translate_key_code(uint32_t raw_key, bool consume_modifiers, int *out_key) {
    switch (raw_key) {
        INPUT_MAP_CASE(KEY_F1, KEY_CTRL_F1, KEY_CTRL_F1, KEY_CTRL_F1, KEY_CTRL_F1, KEY_CTRL_F1);
        INPUT_MAP_CASE(KEY_F2, KEY_CTRL_F2, KEY_CTRL_F2, KEY_CTRL_F2, KEY_CTRL_F2, KEY_CTRL_F2);
        INPUT_MAP_CASE(KEY_F3, KEY_CTRL_F3, KEY_CTRL_F3, KEY_CTRL_F3, KEY_CTRL_F3, KEY_CTRL_F3);
        INPUT_MAP_CASE(KEY_F4, KEY_CTRL_F4, KEY_CTRL_F4, KEY_CTRL_F4, KEY_CTRL_F4, KEY_CTRL_F4);
        INPUT_MAP_CASE(KEY_F5, KEY_CTRL_F5, KEY_CTRL_F5, KEY_CTRL_F5, KEY_CTRL_F5, KEY_CTRL_F5);
        INPUT_MAP_CASE(KEY_F6, KEY_CTRL_F6, KEY_CTRL_F6, KEY_CTRL_F6, KEY_CTRL_F6, KEY_CTRL_F6);

        INPUT_MAP_CASE(KEY_UP, KEY_CTRL_UP, KEY_CTRL_PAGEUP, KEY_CTRL_UP, KEY_CTRL_UP, KEY_CTRL_UP);
        INPUT_MAP_CASE(KEY_DOWN, KEY_CTRL_DOWN, KEY_CTRL_PAGEDOWN, KEY_CTRL_DOWN, KEY_CTRL_DOWN, KEY_CTRL_DOWN);
        INPUT_MAP_CASE(KEY_LEFT, KEY_CTRL_LEFT, KEY_SHIFT_LEFT, KEY_SHIFT_LEFT, KEY_CTRL_LEFT, KEY_CTRL_LEFT);
        INPUT_MAP_CASE(KEY_RIGHT, KEY_CTRL_RIGHT, KEY_SHIFT_RIGHT, KEY_SHIFT_RIGHT, KEY_CTRL_RIGHT, KEY_CTRL_RIGHT);

        INPUT_MAP_CASE(KEY_VIEWS, KEY_CTRL_EXIT, KEY_CTRL_QUIT, KEY_CTRL_EXIT, KEY_CTRL_EXIT, KEY_CTRL_EXIT);
        INPUT_MAP_CASE(KEY_HOME, KEY_CTRL_MENU, KEY_CTRL_SETUP, KEY_CTRL_SETUP, KEY_CTRL_MENU, KEY_CTRL_MENU);

        INPUT_MAP_CASE(KEY_NUM, KEY_CTRL_OPTN, KEY_SHIFT_OPTN, KEY_SHIFT_OPTN, KEY_CTRL_OPTN, KEY_CTRL_OPTN);
        INPUT_MAP_CASE(KEY_APPS, KEY_CTRL_SD, KEY_BOOK, KEY_BOOK, KEY_BOOK, KEY_BOOK);
        INPUT_MAP_CASE(KEY_SYMB, KEY_CTRL_SYMB, KEY_CTRL_SETUP, KEY_CTRL_SETUP, KEY_CTRL_SETUP, KEY_CTRL_SETUP);
        INPUT_MAP_CASE(KEY_PLOT, KEY_CTRL_OK, KEY_CTRL_SETUP, KEY_CTRL_SETUP, KEY_CTRL_SETUP, KEY_CTRL_SETUP);
        INPUT_MAP_CASE(KEY_VARS, KEY_CTRL_VARS, KEY_CTRL_INS, KEY_CTRL_INS, 'a', 'A');
        INPUT_MAP_CASE(KEY_MATH, KEY_CTRL_CATALOG, KEY_CTRL_CATALOG, KEY_CTRL_CATALOG, 'b', 'B');
        INPUT_MAP_CASE(KEY_ABC, KEY_CTRL_FRACCNVRT, KEY_CTRL_MIXEDFRAC, 0, 'c', 'C');
        INPUT_MAP_CASE(KEY_XTPHIN, KEY_CTRL_XTT, KEY_CHAR_EXPN10, KEY_CHAR_EXPN10, 'd', 'D');
        INPUT_MAP_CASE(KEY_BACKSPACE, KEY_CTRL_DEL, KEY_CTRL_DEL, KEY_CTRL_DEL, KEY_CTRL_DEL, KEY_CTRL_DEL);
        INPUT_MAP_CASE(KEY_SIN, KEY_CHAR_SIN, KEY_CHAR_ASIN, KEY_CHAR_ASIN, 'e', 'E');
        INPUT_MAP_CASE(KEY_COS, KEY_CHAR_COS, KEY_CHAR_ACOS, KEY_CHAR_ACOS, 'f', 'F');
        INPUT_MAP_CASE(KEY_TAN, KEY_CHAR_TAN, KEY_CHAR_ATAN, KEY_CHAR_ATAN, 'g', 'G');
        INPUT_MAP_CASE(KEY_LN, KEY_CHAR_LN, KEY_CHAR_EXP, KEY_CHAR_EXP, 'h', 'H');
        INPUT_MAP_CASE(KEY_LOG, KEY_CHAR_LOG, KEY_CHAR_EXPN10, KEY_CHAR_EXPN10, 'i', 'I');
        INPUT_MAP_CASE(KEY_X2, KEY_CHAR_SQUARE, KEY_CHAR_ROOT, KEY_CHAR_ROOT, 'j', 'J');
        INPUT_MAP_CASE(KEY_XY, KEY_CHAR_POW, KEY_CHAR_POWROOT, KEY_CHAR_POWROOT, 'k', 'K');

        INPUT_MAP_CASE(KEY_LEFTBRACKET, '(', KEY_CTRL_CLIP, KEY_CTRL_CLIP, 'l', 'L');
        INPUT_MAP_CASE(KEY_RIGHTBRACKET, ')', KEY_CTRL_PASTE, KEY_CTRL_PASTE, 'm', 'M');

        INPUT_MAP_CASE(KEY_COMMA, ',', ',', ',', 'o', 'O');

        INPUT_MAP_CASE(KEY_0, '0', KEY_CTRL_CATALOG, KEY_CTRL_CATALOG, '"', '"');
        INPUT_MAP_CASE(KEY_1, '1', KEY_CTRL_PRGM, KEY_CTRL_PRGM, 'x', 'X');
        INPUT_MAP_CASE(KEY_2, '2', KEY_CHAR_IMGNRY, KEY_CHAR_IMGNRY, 'y', 'Y');
        INPUT_MAP_CASE(KEY_3, '3', KEY_CHAR_PI, KEY_CHAR_PI, 'z', 'Z');
        INPUT_MAP_CASE(KEY_4, '4', KEY_CHAR_MAT, KEY_CHAR_MAT, 't', 'T');
        INPUT_MAP_CASE(KEY_5, '5', '[', '[', 'u', 'U');
        INPUT_MAP_CASE(KEY_6, '6', ']', ']', 'v', 'V');
        INPUT_MAP_CASE(KEY_7, '7', KEY_CHAR_LIST, KEY_CHAR_LIST, 'p', 'P');
        INPUT_MAP_CASE(KEY_8, '8', '{', '{', 'q', 'Q');
        INPUT_MAP_CASE(KEY_9, '9', '}', '}', 'r', 'R');

        INPUT_MAP_CASE(KEY_DOT, '.', '=', '`', ':', ':');

        INPUT_MAP_CASE(KEY_PLUS, KEY_CHAR_PLUS, KEY_CHAR_PLUS, KEY_CHAR_PLUS, ' ', ' ');
        INPUT_MAP_CASE(KEY_SUBTRACTION, KEY_CHAR_MINUS, KEY_CHAR_THETA, KEY_CHAR_ANGLE, 'w', 'W');
        INPUT_MAP_CASE(KEY_MULTIPLICATION, KEY_CHAR_MULT, '!', '!', 's', 'S');
        INPUT_MAP_CASE(KEY_DIVISION, KEY_CHAR_DIV, KEY_CHAR_RECIP, KEY_CHAR_PMINUS, 'n', 'N');

        INPUT_MAP_CASE(KEY_ENTER, KEY_CTRL_EXE, KEY_CHAR_ANS, KEY_CHAR_ANS, KEY_CHAR_CR, KEY_CHAR_CR);
        INPUT_MAP_CASE(KEY_NEGATIVE, KEY_CHAR_PMINUS, '|', '|', ';', ';');

        default:
            return false;
    }
}

bool IsKeyDown(int test_key) {
    if (test_key == KEY_CTRL_AC) {
        return (ll_vm_is_key_down(KEY_ON) != 0U);
    }
    if (keyStatus == 0 && rshift == 0) {
        switch (test_key) {
            case KEY_CTRL_UP:    return (ll_vm_is_key_down(KEY_UP) != 0U);
            case KEY_CTRL_DOWN:  return (ll_vm_is_key_down(KEY_DOWN) != 0U);
            case KEY_CTRL_LEFT:  return (ll_vm_is_key_down(KEY_LEFT) != 0U);
            case KEY_CTRL_RIGHT: return (ll_vm_is_key_down(KEY_RIGHT) != 0U);
            case KEY_CTRL_EXIT:  return (ll_vm_is_key_down(KEY_VIEWS) != 0U);
            case KEY_CTRL_OK:    return (ll_vm_is_key_down(KEY_PLOT) != 0U);
            case KEY_CTRL_EXE:   return (ll_vm_is_key_down(KEY_ENTER) != 0U);
            default:             break;
        }
    }

    int tr_key = 0;
    uint32_t keys = ll_vm_check_key();
    uint32_t key_get = keys & 0xFFFFU;
    uint32_t kpress = keys >> 16;

    if (!kpress || (ll_vm_is_key_down(key_get) == 0U)) {
        return false;
    }

    if (translate_key_code(key_get, false, &tr_key)) {
        return (tr_key == test_key);
    }
    return false;
}

int GetKey(int *key) {
    if (key == NULL) {
        return KEYREP_NOEVENT;
    }

    while (khicasRunning) {
        int pkey = -1;
        if (!vGL_getkey(&pkey) || pkey < 0) {
            break;
        }

        switch (pkey) {
        case KEY_SHIFT:
            *key = -1;
            if (keyStatus & 1) {
                keyStatus &= ~1;
                rshift = 1;
            } else if (rshift) {
                rshift = 0;
            } else {
                keyStatus |= 1;
                rshift = 0;
            }
            flush_indBit();
            return KEYREP_KEYEVENT;

        case KEY_ALPHA:
            *key = -1;
            if (keyStatus & 4) {
                keyStatus &= ~4;
                keyStatus |= 8;
            } else if (keyStatus & 8) {
                keyStatus &= ~(4 | 8);
            } else {
                keyStatus |= 4;
            }
            flush_indBit();
            return KEYREP_KEYEVENT;

        case KEY_ON:
            if (keyStatus & 1) {
                vGL_clearArea(0, 0, VIR_LCD_PIX_W, VIR_LCD_PIX_H);
                vGL_putString(0, 0, "Quitting...", COLOR_BLACK, COLOR_WHITE, 16);
                vGL_putString(0, 16, "Waiting session save...", COLOR_BLACK, COLOR_WHITE, 16);
                vGL_FlushVScreen();

                if (XcasExitCb != NULL) {
                    XcasExitCb();
                    (void)ll_flash_sync();
                }

                keyStatus = 0;
                rshift = 0;
                g_busy_ind = false;
                flush_indBit();
                khicasRunning = false;

                kcas_timer_deinit();
                vGL_DeInitialize();
                Bfile_CloseAll();
                NotifyKhiCASExit();
                SystemUIResume();

                vTaskDelete(NULL);
            } else {
                *key = KEY_CTRL_AC;
            }
            return KEYREP_KEYEVENT;

        default:
            if (translate_key_code((uint32_t)pkey, true, key)) {
                return KEYREP_KEYEVENT;
            }
            break;
        }
    }

    *key = -1;
    return KEYREP_NOEVENT;
}

int RTC_GetTicks(void) {
    return (int)ll_rtc_get_sec();
}

void RTC_SetDateTime(unsigned char *time) {
    if (time == NULL) {
        return;
    }
    uint32_t hours = (uint32_t)(time[4] % 24U);
    uint32_t mins = (uint32_t)(time[5] % 60U);
    ll_rtc_set_sec(hours * 3600U + mins * 60U);
}

void Sleep(int millisecond) {
    if (millisecond <= 0) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS((uint32_t)millisecond));
}

} // extern "C"

void sprint_double(char *ch, double d) {
    if (ch == NULL) {
        return;
    }
    sprintf(ch, "%g", d);
}

int PrintMini(int x, int y, unsigned char const *s, int rev) {
    if (s == NULL) {
        return x;
    }
    if (rev) {
        vGL_putString(x, y, (const char *)s, 255, 0, 14);
    } else {
        vGL_putString(x, y, (const char *)s, 0, 255, 14);
    }
    x += (int)strlen((const char *)s) * 7;
    return x;
}

int PrintXY(int x, int y, unsigned char const *s, int rev) {
    if (s == NULL) {
        return x;
    }
    if (rev) {
        vGL_putString(x, y, (const char *)s, 255, 0, 16);
    } else {
        vGL_putString(x, y, (const char *)s, 0, 255, 16);
    }
    x += (int)strlen((const char *)s) * 8;
    return x;
}

void PopUpWin(int win) {
    (void)win;
}

void Bdisp_AreaClr_VRAM(DISPBOX *area) {
    if (area == NULL) {
        return;
    }
    vGL_clearArea((unsigned int)area->left, (unsigned int)area->top,
                  (unsigned int)area->right, (unsigned int)area->bottom);
}

void Bdisp_AreaFillVRAM(DISPBOX *area, unsigned short color) {
    if (area == NULL) {
        return;
    }
    vGL_setArea((unsigned int)area->left, (unsigned int)area->top,
                (unsigned int)area->right, (unsigned int)area->bottom, color);
}

void Bdisp_AreaReverseVRAM(int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    vGL_reverseArea((unsigned int)x0, (unsigned int)y0, (unsigned int)x1, (unsigned int)y1);
}

void Bdisp_AllClr_VRAM(void) {
    vGL_clearArea(0, 0, VIR_LCD_PIX_W, VIR_LCD_PIX_H);
}

void Bdisp_SetPoint_VRAM(int x, int y, int c) {
    if (x < 0 || y < 0) {
        return;
    }
    vGL_SetPoint((unsigned int)x, (unsigned int)y, c);
}

int Bdisp_GetPoint_VRAM(int x, int y) {
    if (x < 0 || y < 0) {
        return 0;
    }
    return vGL_GetPoint((unsigned int)x, (unsigned int)y);
}

void Bdisp_PutDisp_DD(void) {
}

void Bdisp_DrawLineVRAM(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    for (;;) {
        if (x0 >= 0 && x0 < VIR_LCD_PIX_W && y0 >= 0 && y0 < VIR_LCD_PIX_H) {
            vGL_SetPoint((unsigned int)x0, (unsigned int)y0, COLOR_BLACK);
        }
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

#define MAIN_DIR        "/xcas"
#define RAW_PATH        "\\\\fls0"
#define BFILE_PATH_MAX  270U

void Bfile_StrToName_ncpy(unsigned short *dest, const unsigned char *source, int len) {
    if (dest == NULL || source == NULL || len <= 0) {
        return;
    }

    char *out = (char *)dest;
    const char *src = (const char *)source;
    const size_t cap = BFILE_PATH_MAX;
    size_t pos = 0;

    if (strncmp(src, RAW_PATH, sizeof(RAW_PATH) - 1U) == 0) {
        const size_t pfx_len = sizeof(MAIN_DIR) - 1U;
        memcpy(out, MAIN_DIR, pfx_len);
        pos = pfx_len;
        src += sizeof(RAW_PATH) - 1U;
    } else {
        const size_t pfx_len = sizeof(MAIN_DIR "/") - 1U;
        memcpy(out, MAIN_DIR "/", pfx_len);
        pos = pfx_len;
    }

    while (*src != '\0' && pos + 1U < cap) {
        char ch = *src++;
        out[pos++] = (ch == '\\') ? '/' : ch;
    }
    out[pos] = '\0';
}

void Bfile_NameToStr_ncpy(unsigned char *dest, const unsigned short *source, int len) {
    if (dest == NULL || source == NULL || len <= 0) {
        return;
    }
    strlcpy((char *)dest, (const char *)source, (size_t)len);
}

extern "C" bool file_exists(const char *filename);
bool file_exists(const char *filename) {
    if (filename == NULL || filename[0] == '\0') {
        return false;
    }
    unsigned short dest[(BFILE_PATH_MAX + 1U) / 2U + 1U];
    memset(dest, 0, sizeof(dest));
    Bfile_StrToName_ncpy(dest, (const unsigned char *)filename, (int)BFILE_PATH_MAX);
#if FS_TYPE == FS_FATFS
    return (f_stat((const char *)dest, NULL) == FR_OK);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t handle;
    if (lfs_file_open(fs, &handle, (const char *)dest, LFS_O_RDONLY) != 0) {
        return false;
    }
    lfs_file_close(fs, &handle);
    return true;
#endif
}

#if FS_TYPE == FS_FATFS
#define BFILE_MAX_TRACKED 8
static FIL *g_bfile_tracked[BFILE_MAX_TRACKED] = {0};

static void bfile_track_add(FIL *h) {
    taskENTER_CRITICAL();
    for (int i = 0; i < BFILE_MAX_TRACKED; i++) {
        if (g_bfile_tracked[i] == NULL) {
            g_bfile_tracked[i] = h;
            break;
        }
    }
    taskEXIT_CRITICAL();
}

static void bfile_track_remove(FIL *h) {
    taskENTER_CRITICAL();
    for (int i = 0; i < BFILE_MAX_TRACKED; i++) {
        if (g_bfile_tracked[i] == h) {
            g_bfile_tracked[i] = NULL;
            break;
        }
    }
    taskEXIT_CRITICAL();
}

extern "C" void Bfile_CloseAll(void) {
    for (int i = 0; i < BFILE_MAX_TRACKED; i++) {
        FIL *h = NULL;
        taskENTER_CRITICAL();
        h = g_bfile_tracked[i];
        g_bfile_tracked[i] = NULL;
        taskEXIT_CRITICAL();
        if (h != NULL) {
            (void)f_close(h);
            vPortFree(h);
        }
    }
}
#else
extern "C" void Bfile_CloseAll(void) {
}
#endif

int Bfile_OpenFile_OS(unsigned short *pFile, int mode) {
    if (pFile == NULL) {
        return -1;
    }
    const char *c_path = (const char *)pFile;

#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)pvPortMalloc(sizeof(FIL));
    if (handle == NULL) {
        return -1;
    }
    BYTE fmode = (mode == _OPENMODE_READ)
                     ? (FA_OPEN_EXISTING | FA_READ)
                     : (FA_OPEN_EXISTING | FA_READ | FA_WRITE);
    FRESULT fr = f_open(handle, c_path, fmode);
    if (fr != FR_OK) {
        vPortFree(handle);
        return -1;
    }
    bfile_track_add(handle);
    return (int)handle;
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)pvPortMalloc(sizeof(lfs_file_t));
    if (handle == NULL) {
        return -1;
    }
    memset(handle, 0, sizeof(lfs_file_t));
    int fr = lfs_file_open(fs, handle, c_path, (mode == _OPENMODE_READ) ? LFS_O_RDONLY : LFS_O_RDWR);
    if (fr != 0) {
        vPortFree(handle);
        return -1;
    }
    return (int)handle;
#endif
}

int Bfile_CreateFile(unsigned short *pFile, int size) {
    if (pFile == NULL || size < 0) {
        return -1;
    }
    const char *c_path = (const char *)pFile;

#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)pvPortMalloc(sizeof(FIL));
    if (handle == NULL) {
        return -1;
    }
    FRESULT fr = f_open(handle, c_path, FA_CREATE_NEW | FA_WRITE);
    if (fr != FR_OK) {
        vPortFree(handle);
        return -1;
    }
    if (size > 0) {
        fr = f_expand(handle, (FSIZE_t)size, 1);
        if (fr != FR_OK && fr != FR_DENIED) {
            f_close(handle);
            vPortFree(handle);
            return -1;
        }
    }
    f_sync(handle);
    f_close(handle);
    vPortFree(handle);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)pvPortMalloc(sizeof(lfs_file_t));
    if (handle == NULL) {
        return -1;
    }
    memset(handle, 0, sizeof(lfs_file_t));
    int fr = lfs_file_open(fs, handle, c_path, LFS_O_RDWR | LFS_O_CREAT);
    if (fr != 0) {
        vPortFree(handle);
        return -1;
    }
    fr = lfs_file_truncate(fs, handle, (lfs_off_t)size);
    lfs_file_close(fs, handle);
    vPortFree(handle);
    if (fr != 0) {
        return -1;
    }
#endif
    return 0;
}

void Bfile_CloseFile_OS(int hFile) {
    if (hFile <= 0) {
        return;
    }
#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)hFile;
    bfile_track_remove(handle);
    f_sync(handle);
    f_close(handle);
    vPortFree(handle);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)hFile;
    lfs_file_close(fs, handle);
    vPortFree(handle);
#endif
}

void Bfile_WriteFile_OS(int hFile, const char *data, size_t len) {
    if (hFile <= 0 || data == NULL || len == 0U) {
        return;
    }
#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)hFile;
    UINT bw = 0;
    FRESULT fr = f_write(handle, data, (UINT)len, &bw);
    if (fr != FR_OK) {
        printf("WR FAIL (%d).\n", (int)fr);
    }
    f_sync(handle);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)hFile;
    int fr = lfs_file_write(fs, handle, data, len);
    if (fr < 0) {
        printf("WR FAIL (%d).\n", fr);
    }
#endif
}

void Bfile_DeleteEntry(unsigned short *pFile) {
    if (pFile == NULL) {
        return;
    }
#if FS_TYPE == FS_FATFS
    f_unlink((const char *)pFile);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_remove(fs, (const char *)pFile);
#endif
}

int Bfile_ReadFile_OS(int HANDLE, void *buf, int size, int readpos) {
    if (HANDLE <= 0 || buf == NULL || size < 0) {
        return -1;
    }
    if (size == 0) {
        return 0;
    }

#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)HANDLE;
    UINT br = 0;
    FRESULT fr = FR_OK;

    if (readpos >= 0) {
        fr = f_lseek(handle, (FSIZE_t)readpos);
        if (fr != FR_OK) {
            return -1;
        }
    }

    fr = f_read(handle, buf, (UINT)size, &br);
    if (fr != FR_OK) {
        return -1;
    }
    return (int)br;
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)HANDLE;
    int fr = 0;

    if (readpos >= 0) {
        fr = lfs_file_seek(fs, handle, readpos, LFS_SEEK_SET);
        if (fr < 0) {
            return fr;
        }
    }
    return lfs_file_read(fs, handle, buf, (lfs_size_t)size);
#endif
}

int Bfile_ReadFile(int HANDLE, void *buf, int size, int readpos) {
    return Bfile_ReadFile_OS(HANDLE, buf, size, readpos);
}

size_t Bfile_GetFileSize_OS(int hFile) {
    if (hFile <= 0) {
        return 0;
    }
#if FS_TYPE == FS_FATFS
    FIL *handle = (FIL *)hFile;
    return (size_t)f_size(handle);
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t *handle = (lfs_file_t *)hFile;
    int sz = lfs_file_size(fs, handle);
    return (sz > 0) ? (size_t)sz : 0U;
#endif
}

#if FS_TYPE == FS_FATFS
typedef struct findHandle_t {
    DIR dp;
    FILINFO finfo;
} findHandle_t;
#endif

int Bfile_FindFirst(const unsigned short *pathname, int *FindHandle, const unsigned short *foundfile, void *fileinfo) {
    if (pathname == NULL || FindHandle == NULL || foundfile == NULL || fileinfo == NULL) {
        if (FindHandle != NULL) {
            *FindHandle = 0;
        }
        return -1;
    }

#if FS_TYPE == FS_FATFS
    findHandle_t *fh = (findHandle_t *)pvPortMalloc(sizeof(findHandle_t));
    if (fh == NULL) {
        *FindHandle = 0;
        return -1;
    }
    memset(fh, 0, sizeof(findHandle_t));

    char dirpath[BFILE_PATH_MAX];
    strlcpy(dirpath, (const char *)pathname, sizeof(dirpath));
    size_t dlen = strlen(dirpath);
    while (dlen > 1U && dirpath[dlen - 1U] == '/') {
        dirpath[--dlen] = '\0';
    }

    FRESULT fr = f_findfirst(&fh->dp, &fh->finfo, dirpath, "*");
    if (fr != FR_OK || fh->finfo.fname[0] == '\0') {
        if (fr == FR_OK) {
            f_closedir(&fh->dp);
        }
        vPortFree(fh);
        *FindHandle = 0;
        return -1;
    }

    FILE_INFO *foundfi = (FILE_INFO *)fileinfo;
    *FindHandle = (int)fh;
    foundfi->fsize = fh->finfo.fsize;
    strlcpy((char *)foundfile, fh->finfo.fname, BFILE_PATH_MAX);
    return 0;
#else
    *FindHandle = 0;
    return -1;
#endif
}

int Bfile_FindNext(int FindHandle, const unsigned short *foundfile, void *fileinfo) {
#if FS_TYPE == FS_FATFS
    if (FindHandle <= 0 || foundfile == NULL || fileinfo == NULL) {
        return -1;
    }

    findHandle_t *fh = (findHandle_t *)FindHandle;
    FRESULT fr = f_findnext(&fh->dp, &fh->finfo);
    if (fr != FR_OK || fh->finfo.fname[0] == '\0') {
        return -1;
    }

    FILE_INFO *foundfi = (FILE_INFO *)fileinfo;
    foundfi->fsize = fh->finfo.fsize;
    strlcpy((char *)foundfile, fh->finfo.fname, BFILE_PATH_MAX);
    return 0;
#else
    (void)FindHandle;
    (void)foundfile;
    (void)fileinfo;
    return -1;
#endif
}

int Bfile_FindClose(int FindHandle) {
#if FS_TYPE == FS_FATFS
    if (FindHandle <= 0) {
        return -1;
    }
    findHandle_t *fh = (findHandle_t *)FindHandle;
    f_closedir(&fh->dp);
    vPortFree(fh);
    return 0;
#else
    (void)FindHandle;
    return -1;
#endif
}

char memLoad_path_buf[BFILE_PATH_MAX];

void *memory_load(char *adresse) {
    if (adresse == NULL) {
        return NULL;
    }
    Bfile_StrToName_ncpy((unsigned short *)memLoad_path_buf, (const unsigned char *)adresse, (int)sizeof(memLoad_path_buf));

#if FS_TYPE == FS_FATFS
    FIL *f = (FIL *)pvPortMalloc(sizeof(FIL));
    if (f == NULL) {
        return NULL;
    }
    FRESULT fr = f_open(f, memLoad_path_buf, FA_OPEN_EXISTING | FA_READ);
    if (fr != FR_OK) {
        vPortFree(f);
        return NULL;
    }

    FSIZE_t fSize = f_size(f);
    char *mem = NULL;
    if (fSize > 0 && fSize <= (1024U * 1024U)) {
        mem = (char *)pvPortMalloc((size_t)fSize);
        if (mem != NULL) {
            UINT br = 0;
            fr = f_read(f, mem, (UINT)fSize, &br);
            if (fr != FR_OK || br != (UINT)fSize) {
                vPortFree(mem);
                mem = NULL;
            }
        }
    }

    f_close(f);
    vPortFree(f);
    return mem;
#else
    lfs_t *fs = (lfs_t *)GetFsObj();
    lfs_file_t file;
    if (lfs_file_open(fs, &file, memLoad_path_buf, LFS_O_RDONLY) != 0) {
        return NULL;
    }
    int fSize = lfs_file_size(fs, &file);
    char *mem = NULL;
    if (fSize > 0 && fSize <= (1024 * 1024)) {
        mem = (char *)pvPortMalloc((size_t)fSize);
        if (mem != NULL) {
            int br = lfs_file_read(fs, &file, mem, (lfs_size_t)fSize);
            if (br != fSize) {
                vPortFree(mem);
                mem = NULL;
            }
        }
    }
    lfs_file_close(fs, &file);
    return mem;
#endif
}

extern "C" {

int Cursor_SetPosition(char column, char row) {
    vGL_locateConcur(column, row);
    return 0;
}

int Cursor_SetFlashStyle(short int flashstyle) {
    (void)flashstyle;
    vGL_concurEnable(true);
    return 0;
}

void Cursor_SetFlashMode(long flashmode) {
    (void)flashmode;
}

void Cursor_SetFlashOff(void) {
    vGL_concurEnable(false);
}

void Cursor_SetFlashOn(char flash_style) {
    (void)flash_style;
    vGL_concurEnable(true);
}

int MB_ElementCount(const char *buf) {
    if (buf == NULL) {
        return 0;
    }
    return (int)strlen(buf);
}

void SetQuitHandler(void (*callback)(void)) {
    XcasExitCb = callback;
}

} // extern "C"

namespace giac {
extern volatile bool ctrl_c;
extern volatile bool interrupted;
extern volatile bool kbd_interrupted;
}

bool chkEsc(void) {
    if (vGL_chkEsc()) {
        giac::kbd_interrupted = true;
        giac::ctrl_c = true;
        giac::interrupted = true;
        return true;
    }
    return false;
}

#define KTIMER_COUNT 6

typedef struct ktimer_t {
    unsigned int cnt;
    unsigned int period;
    void (*callback)(void);
} ktimer_t;

static volatile bool ktimer_start = false;
static TaskHandle_t g_ktimer_task_handle = NULL;
static StaticTask_t g_ktimer_task_tcb;
static StackType_t g_ktimer_task_stack[1000] __attribute__((aligned(8)));
static ktimer_t ktimer[KTIMER_COUNT];

void KillTimer(int TimerID) {
    if (TimerID < 0 || TimerID >= KTIMER_COUNT) {
        return;
    }
    taskENTER_CRITICAL();
    ktimer[TimerID].period = 0;
    ktimer[TimerID].cnt = 0;
    ktimer[TimerID].callback = NULL;
    taskEXIT_CRITICAL();
}

static void kcas_timer(void *arg) {
    (void)arg;
    while (khicasRunning) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (!khicasRunning) {
            break;
        }
        for (int i = 0; i < KTIMER_COUNT; i++) {
            void (*cb)(void) = NULL;
            taskENTER_CRITICAL();
            if (ktimer[i].period > 0U) {
                ktimer[i].cnt += 100U;
                if (ktimer[i].cnt >= ktimer[i].period) {
                    ktimer[i].cnt = 0U;
                    cb = ktimer[i].callback;
                }
            }
            taskEXIT_CRITICAL();
            if (cb != NULL) {
                cb();
            }
        }
    }

    taskENTER_CRITICAL();
    memset(ktimer, 0, sizeof(ktimer));
    g_ktimer_task_handle = NULL;
    ktimer_start = false;
    taskEXIT_CRITICAL();
    vTaskDelete(NULL);
}

extern "C" void kcas_timer_deinit(void) {
    khicasRunning = false;

    for (int i = 0; i < 25 && ktimer_start; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    TaskHandle_t h = NULL;
    taskENTER_CRITICAL();
    memset(ktimer, 0, sizeof(ktimer));
    if (ktimer_start && g_ktimer_task_handle != NULL) {
        h = g_ktimer_task_handle;
        g_ktimer_task_handle = NULL;
        ktimer_start = false;
    }
    taskEXIT_CRITICAL();

    if (h != NULL) {
        vTaskDelete(h);
    }
    vTaskDelay(pdMS_TO_TICKS(20));
}

int SetTimer(int TimerID, int period, void (*callback)(void)) {
    if (TimerID < 0 || TimerID >= KTIMER_COUNT || period <= 0 || callback == NULL) {
        return -1;
    }

    bool need_create = false;
    taskENTER_CRITICAL();
    if (!ktimer_start) {
        memset(ktimer, 0, sizeof(ktimer));
        ktimer_start = true;
        need_create = true;
    }
    taskEXIT_CRITICAL();

    if (need_create) {
        g_ktimer_task_handle = xTaskCreateStatic(kcas_timer, "khicas ChkTask", 1000, NULL,
                                                 configMAX_PRIORITIES - 2,
                                                 g_ktimer_task_stack, &g_ktimer_task_tcb);
        if (g_ktimer_task_handle == NULL) {
            taskENTER_CRITICAL();
            ktimer_start = false;
            taskEXIT_CRITICAL();
            return -1;
        }
    }

    int ret = -1;
    taskENTER_CRITICAL();
    if (ktimer[TimerID].period == 0U) {
        ktimer[TimerID].cnt = 0U;
        ktimer[TimerID].period = (unsigned int)period;
        ktimer[TimerID].callback = callback;
        ret = TimerID;
    }
    taskEXIT_CRITICAL();
    return ret;
}
