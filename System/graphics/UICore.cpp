#include "FreeRTOS.h"
#include "task.h"

#include "SystemUI.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "keyboard_gii39.h"
#include "SysConf.h"

#include "UICore.h"
#include "UI_Config.h"
#include "UI_Language.h"
#include "UI_build_stamp.h"
#include "SystemConfig.h"
#include "crush/CrashLog.h"
#include "ExistOSlogo.h"
#include "filesystem/fatfs/ff.h"
#include "SystemFs.h"
#include "timestamp.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Single definition of UI language string pointers (declared extern in UI_Language.h) */
const char *MAIN_WIN_TITLE = MAIN_WIN_TITLE_EN;
const char *MAIN_WIN_FKEY_BAR = MAIN_WIN_FKEY_BAR_EN;
const char *MAIN_WIN_FKEY_BAR2 = MAIN_WIN_FKEY_BAR2_EN;
const char *MAIN_WIN_FKEY_BARFILE = MAIN_WIN_FKEY_BARFILE_EN;

const char *UI_Yes = "Y";
const char *UI_No = "N";

const char *UI_TEMPERRATURE = UI_TEMPERRATURE_EN;
const char *UI_MEMUSE = UI_MEMUSED_EN;
const char *UI_BATTERY = UI_BATTERY_EN;
const char *UI_CHARGING = UI_CHARGING_EN;
const char *UI_TIME = UI_TIME_EN;

const char *UI_Power_Save_Mode = UI_Power_Save_Mode_EN;
const char *UI_Enable_Charge = UI_Enable_Charge_EN;

const char *UI_LANGUAGE = UI_LANGUAGE_EN;

const char *UI_Hours = UI_Hours_EN;
const char *UI_Minutes = UI_Minutes_EN;
const char *UI_Seconds = UI_Seconds_EN;

const char *UI_Storage_Space = UI_Storage_Space_EN;
const char *UI_ONF5Format = UI_ONF5Format_EN;

const char *UI_PhyMem = UI_PhyMem_EN;
const char *UI_Allocate_Mem = UI_Allocate_Mem_EN;
const char *UI_Compression_rate = UI_Compression_rate_EN;

const char *UI_SRAM_Heap_Pre_Allocated = UI_SRAM_Heap_Pre_Allocated_EN;
const char *UI_Swap_Heap_Pre_Allocated = UI_Swap_Heap_Pre_Allocated_EN;
const char *UI_Enable_Mem_Swap = UI_Enable_Mem_Swap_EN;

extern void enableMemSwap(bool enable);
extern bool StartKhiCAS(void);
extern const unsigned char gImage_khicas_ico[48 * 48];
extern uint32_t OnChipMemorySize;
extern uint32_t TotalAllocatableSize;
extern bool MemorySwapEnable;
extern size_t getOnChipHeapAllocated(void);
extern size_t getSwapMemHeapAllocated(void);
extern uint32_t getHeapAllocateSize(void);

#define CONF_SUBPAGES       (4)
#define FM_PATH_MAX         (2048U)
#define FM_NAME_BUF_SIZE    (FF_MAX_LFN + 1U) /* 256 */
#define FM_SUFFIX_BUF_SIZE  (64U)

UI_Display *uidisp = NULL;
UI_Window *mainw = NULL;
UI_Msgbox *msgbox = NULL;
SimpShell *console = NULL;

volatile bool UIForceRefresh = false;
bool isMsgBoxShow = false;

static int curPage = 0;
static int page3Subpage = 0;
static int appPage_select = 0;
static int alpha = 0, shift = 0;

struct strNode {
    TCHAR *str;
    struct strNode *prev;
    struct strNode *next;
};

static TCHAR *suffix = NULL;
static TCHAR *pathNow = NULL;
static TCHAR **dirItemNames = NULL;
static bool *dirItemInfos = NULL; /* true: file, false: folder */
static unsigned long *filesCount = NULL;
static unsigned int *pageNow = NULL;
static unsigned int *pageAll = NULL;
static unsigned char *selectedItem = NULL;
static struct strNode *pathList = NULL;
static struct strNode *pathList_firstNode = NULL;

static void initConsole(void);
static void refreshConsole(void);
static unsigned long getFileCounts(const TCHAR *path);
static void refreshFileNames(const TCHAR *path, TCHAR **names, bool *info, unsigned long *counts);
static bool refreshDir(void);
static void freeDirItems(void);
static void freeFileManager(void);
static void getWholePath(TCHAR *ans, size_t max_len);
void UI_keyScanner(void *arg);
void drawPage(int page);

static void getTimeStr(char *s, size_t max_len) {
    uint32_t rtc_time_sec = ll_rtc_get_sec();
    snprintf(s, max_len, "%02lu:%02lu:%02lu",
             (unsigned long)((rtc_time_sec / 3600U) % 24U),
             (unsigned long)((rtc_time_sec / 60U) % 60U),
             (unsigned long)(rtc_time_sec % 60U));
}

static void timeChange(int hh, int mm, int ss) {
    int64_t sec = (int64_t)ll_rtc_get_sec();
    sec += (int64_t)ss + (int64_t)mm * 60 + (int64_t)hh * 3600;
    if (sec < 0) {
        sec = 0;
    }
    ll_rtc_set_sec((uint32_t)sec);
    drawPage(curPage);
}

int exf_getfree(uint8_t *drv, uint32_t *total, uint32_t *free_kb) {
    if (total != NULL) *total = 0U;
    if (free_kb != NULL) *free_kb = 0U;
    if (!SystemFSIsMounted()) {
        return (int)FR_NOT_READY;
    }

    FATFS *fs1 = NULL;
    DWORD fre_clust = 0;
    FRESULT res = f_getfree((const TCHAR *)drv, &fre_clust, &fs1);
    if (res == FR_OK && fs1 != NULL) {
        uint64_t tot_sect = (uint64_t)(fs1->n_fatent - 2U) * fs1->csize;
        uint64_t fre_sect = (uint64_t)fre_clust * fs1->csize;
#if FF_MAX_SS != 512
        tot_sect *= (fs1->ssize / 512U);
        fre_sect *= (fs1->ssize / 512U);
#endif
        if (total != NULL) *total = (uint32_t)(tot_sect >> 1);
        if (free_kb != NULL) *free_kb = (uint32_t)(fre_sect >> 1);
    }
    return (int)res;
}

#define SET_LANG(lang)                                              \
    MAIN_WIN_TITLE = MAIN_WIN_TITLE_##lang;                         \
    MAIN_WIN_FKEY_BAR = MAIN_WIN_FKEY_BAR_##lang;                   \
    MAIN_WIN_FKEY_BAR2 = MAIN_WIN_FKEY_BAR2_##lang;                 \
    MAIN_WIN_FKEY_BARFILE = MAIN_WIN_FKEY_BARFILE_##lang;           \
    UI_Yes = UI_Yes_##lang;                                         \
    UI_No = UI_No_##lang;                                           \
    UI_TEMPERRATURE = UI_TEMPERRATURE_##lang;                       \
    UI_MEMUSE = UI_MEMUSED_##lang;                                  \
    UI_BATTERY = UI_BATTERY_##lang;                                 \
    UI_CHARGING = UI_CHARGING_##lang;                               \
    UI_TIME = UI_TIME_##lang;                                       \
    UI_Power_Save_Mode = UI_Power_Save_Mode_##lang;                 \
    UI_Enable_Charge = UI_Enable_Charge_##lang;                     \
    UI_LANGUAGE = UI_LANGUAGE_##lang;                               \
    UI_Hours = UI_Hours_##lang;                                     \
    UI_Minutes = UI_Minutes_##lang;                                 \
    UI_Seconds = UI_Seconds_##lang;                                 \
    UI_Storage_Space = UI_Storage_Space_##lang;                     \
    UI_ONF5Format = UI_ONF5Format_##lang;                           \
    UI_PhyMem = UI_PhyMem_##lang;                                   \
    UI_Allocate_Mem = UI_Allocate_Mem_##lang;                       \
    UI_Compression_rate = UI_Compression_rate_##lang;               \
    UI_SRAM_Heap_Pre_Allocated = UI_SRAM_Heap_Pre_Allocated_##lang; \
    UI_Swap_Heap_Pre_Allocated = UI_Swap_Heap_Pre_Allocated_##lang; \
    UI_Enable_Mem_Swap = UI_Enable_Mem_Swap_##lang;

static void UI_ApplyLang(int lang) {
    switch (lang) {
    case UI_LANG_EN:
        SET_LANG(EN)
        break;
    case UI_LANG_CN:
        SET_LANG(CN)
        break;
    default:
        SET_LANG(EN)
        break;
    }
}

void UI_SetLang(int lang) {
    config_set_language(lang);
    UI_ApplyLang(lang);
}

#define DISPX (mainw->content_x0)
#define DISPY (mainw->content_y0)
#define DISPH (mainw->content_height)
#define DISPW (mainw->content_width)

static inline void __puts(const char *s, int len, int line, uint8_t fsize) {
    if (uidisp == NULL || s == NULL) return;
    for (int i = 0; i < len - 1; i++) {
        uidisp->draw_char_ascii(32U + (uint32_t)(i * (fsize == 16 ? 8 : 6)),
                                16U + (uint32_t)(line * 16), s[i], fsize, 255, 0);
    }
}

static const char msg1[] = "!!Out of Memory!!";
static const char msg2[] = "Enable Mem Swap or use";
static const char msg3[] = "memory Compression.";
static const char msg4[] = "[ON]+[F6] > Reboot";

static void __puts_str(const char *s, int line, uint8_t fsize) {
    if (uidisp == NULL || s == NULL) return;
    int max_chars = (fsize == 16) ? 24 : 32;
    for (int i = 0; i < max_chars && s[i] != '\0'; i++) {
        uidisp->draw_char_ascii(16U + (uint32_t)(i * (fsize == 16 ? 8 : 6)),
                                16U + (uint32_t)(line * 16), s[i], fsize, 255, 0);
    }
}

static void fmt_hex_line(char *out, const char *pfx1, uint32_t v1, const char *pfx2, uint32_t v2) {
    static const char hex[] = "0123456789ABCDEF";
    size_t pos = 0U;
    while (*pfx1 != '\0') out[pos++] = *pfx1++;
    for (int sh = 28; sh >= 0; sh -= 4) out[pos++] = hex[(v1 >> sh) & 0xFU];
    while (*pfx2 != '\0') out[pos++] = *pfx2++;
    for (int sh = 28; sh >= 0; sh -= 4) out[pos++] = hex[(v2 >> sh) & 0xFU];
    out[pos] = '\0';
}

void UI_CrashScreen(const char *desc, const char *task, uint32_t pc, uint32_t lr) {
    if (uidisp == NULL) {
        return;
    }
    uidisp->emergencyBuffer();
    uidisp->draw_box(0, 0, 255, 126, 192, 192);
    uidisp->draw_box(8, 8, 247, 118, 0, 0);
    __puts_str("!!System Crash!!", 0, 16);
    if (desc != NULL && desc[0] != '\0') {
        __puts_str(desc, 2, 12);
    }
    if (task != NULL && task[0] != '\0') {
        char tbuf[32];
        tbuf[0] = 'T'; tbuf[1] = 'a'; tbuf[2] = 's'; tbuf[3] = 'k'; tbuf[4] = ':';
        size_t i = 0U;
        while (i < sizeof(tbuf) - 6U && task[i] != '\0') {
            tbuf[5U + i] = task[i];
            i++;
        }
        tbuf[5U + i] = '\0';
        __puts_str(tbuf, 3, 12);
    }
    char rbuf[32];
    fmt_hex_line(rbuf, "PC:", pc, " LR:", lr);
    __puts_str(rbuf, 4, 12);
    __puts_str("[ON]+[F6] > Reboot", 5, 12);
}

void UI_OOM(void) {
    if (uidisp == NULL) {
        return;
    }
    uidisp->emergencyBuffer();
    uidisp->draw_box(0, 0, 255, 126, 192, 192);
    uidisp->draw_box(8, 8, 247, 118, 0, 0);
    uidisp->draw_box(214, 16, 228, 80, 128, 128);
    uidisp->draw_box(214, 96, 228, 108, 128, 128);
    __puts(msg1, (int)sizeof(msg1), 0, 16);
    __puts(msg2, (int)sizeof(msg2), 2, 12);
    __puts(msg3, (int)sizeof(msg3), 3, 12);
    __puts(msg4, (int)sizeof(msg4), 5, 12);
}

void pageUpdate(void) {
    if (uidisp == NULL || mainw == NULL) {
        return;
    }
    uint32_t clk_div[3] = {1U, 18U, 1U};
    char timeStr[16];
    int line = 0;

    getTimeStr(timeStr, sizeof(timeStr));

    if (curPage == 1 && console != NULL) {
        console->blink();
    }

    if (curPage <= 2) {
        uidisp->draw_box(180, 0, 255, 11, -1, 0);
        uidisp->draw_printf(180, 0, 16, 255, -1, "%s", timeStr);
    }

    if (curPage == 3) {
        uidisp->draw_box(180, 0, 255, 11, -1, 0);
        uidisp->draw_printf(200, 0, 16, 255, -1, "%d/%d", page3Subpage + 1, CONF_SUBPAGES);
        if (page3Subpage == 0) {
            ll_get_clkctrl_div(clk_div);

            uint32_t cur_cpu_div = (clk_div[0] != 0U) ? clk_div[0] : 1U;
            uint32_t cur_cpu_frac = (clk_div[1] != 0U) ? clk_div[1] : 18U;
            uint32_t max_mhz = (480U * 18U) / cur_cpu_div / cur_cpu_frac;
            uint32_t charging = ll_get_charge_status();

            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "CPU:%3lu/%lu MHz, %s:%ld `C",
                                (unsigned long)ll_get_cur_freq(), (unsigned long)max_mhz,
                                UI_TEMPERRATURE, (long)(int32_t)ll_get_core_temp());
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s: %lu/%lu KB", UI_MEMUSE,
                                (unsigned long)(getHeapAllocateSize() / 1024U),
                                (unsigned long)(TotalAllocatableSize / 1024U));
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s: %lu mv, %s: %s  ", UI_BATTERY,
                                (unsigned long)ll_get_bat_voltage(),
                                UI_CHARGING, charging ? UI_Yes : UI_No);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s: %s", UI_TIME, timeStr);

            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "[%c]%s (1)", config_get_power_save(), UI_Power_Save_Mode);
#if CONFIG_ENABLE_USB_CHARGING
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "[%c]%s (2)", config_get_enable_charge() ? 'X' : ' ', UI_Enable_Charge);
#else
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 128, 255,
                                "[-]%s (Disabled)", UI_Enable_Charge);
#endif
        } else if (page3Subpage == 1) {
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:[1]%s [2]%s", UI_LANGUAGE, UI_LANGUAGE_ENGLISH_EN, UI_LANGUAGE_CHINESE_CN);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s: %s", UI_TIME, timeStr);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s+ [7] %s+ [8] %s+ [9]", UI_Hours, UI_Minutes, UI_Seconds);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s- [4] %s- [5] %s- [6]", UI_Hours, UI_Minutes, UI_Seconds);
            uint32_t total = 0U, free_kb = 0U;
            (void)exf_getfree((uint8_t *)"0:", &total, &free_kb);
            uint32_t used_kb = (total >= free_kb) ? (total - free_kb) : 0U;
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s: %lu/%lu KB", UI_Storage_Space,
                                (unsigned long)used_kb, (unsigned long)total);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s", UI_ONF5Format);
        } else if (page3Subpage == 2) {
            uint32_t free_b = 0U, total_b = 0U;
            float mem_cmpr = ll_mem_comprate();
            (void)ll_mem_phy_info(&free_b, &total_b);
            uint32_t free_kb = free_b / 1024U;
            uint32_t total_kb = total_b / 1024U;
            uint32_t used_kb = (total_kb >= free_kb) ? (total_kb - free_kb) : 0U;

            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:%lu/%lu KB   ", UI_Allocate_Mem,
                                (unsigned long)(getHeapAllocateSize() / 1024U),
                                (unsigned long)(TotalAllocatableSize / 1024U));
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:%lu/%lu KB   ", UI_PhyMem,
                                (unsigned long)used_kb, (unsigned long)total_kb);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:%.2f", UI_Compression_rate, (double)mem_cmpr);
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:%lu KB   ", UI_SRAM_Heap_Pre_Allocated,
                                (unsigned long)(getOnChipHeapAllocated() / 1024U));
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "%s:%lu KB   ", UI_Swap_Heap_Pre_Allocated,
                                (unsigned long)(getSwapMemHeapAllocated() / 1024U));
            uidisp->draw_printf(DISPX, DISPY + 16U * (uint32_t)(line++), 16, 0, 255,
                                "[%c] %s (1)", MemorySwapEnable ? 'X' : ' ', UI_Enable_Mem_Swap);
        } else if (page3Subpage == 3) {
            uidisp->draw_bmp((const char *)logo, DISPX + 12U, DISPY + 8U, 50, 25);

            uidisp->draw_line(DISPX + 64U, DISPY + 10U, DISPX + 64U, DISPY + 30U, 64);
            uidisp->draw_line(DISPX + 63U, DISPY + 10U, DISPX + 63U, DISPY + 30U, 64);

            uidisp->draw_printf(DISPX + 72U, DISPY + 11U, 8, 64, 255, "%s", BUILD_STAMP);
            uidisp->draw_printf(DISPX + 72U, DISPY + 23U, 8, 64, 255, "%s", _TIMEZ_);

            line = 3;
            uidisp->draw_printf(DISPX + (DISPW - (8U * 29U)) / 2U, DISPY - 8U + 16U * (uint32_t)(line++),
                                16, 64, 255, "Open Source Firmware Project");
            /* GBK bytes for "HP39GII开源固件项目" (keeps source 100% pure ASCII/UTF-8) */
            uidisp->draw_printf(DISPX + (DISPW - (16U * 6U + 8U * 7U)) / 2U, DISPY - 8U + 16U * (uint32_t)(line++),
                                16, 64, 255, "HP39GII\xBF\xAA\xD4\xB4\xB9\xCC\xBC\xFE\xCF\xEE\xC4\xBF");
            uidisp->draw_printf(DISPX + 16U, DISPY - 4U + 16U * (uint32_t)line, 8, 64, 255, "github.com/ExistOS-Team");
            uidisp->draw_printf(DISPX + DISPW - 16U - 6U * 21U, DISPY - 4U + 16U * (uint32_t)line + 8U,
                                8, 64, 255, "/ExistOS-For-HP39GII");
        }
    }
    if (isMsgBoxShow && msgbox != NULL) {
        msgbox->refresh();
    }
}

void drawPage(int page) {
    if (uidisp == NULL || mainw == NULL) {
        return;
    }

    uidisp->draw_box(mainw->content_x0,
                     mainw->content_y0,
                     mainw->content_x0 + mainw->content_width,
                     mainw->content_y0 + mainw->content_height,
                     -1, 0xFF);

    switch (page) {
    case 0:
        appPage_select = 0;
        uidisp->draw_bmp((const char *)gImage_khicas_ico, mainw->content_x0 + 12U, mainw->content_y0 + 12U, 48, 48);
        uidisp->draw_printf(mainw->content_x0 + 12U, mainw->content_y0 + 12U + 48U + 1U, 16, 0, 0xFF, "KhiCAS");
        uidisp->draw_box(mainw->content_x0 + 12U,
                         mainw->content_y0 + 12U,
                         mainw->content_x0 + 12U + 48U,
                         mainw->content_y0 + 12U + 48U,
                         0, -1);
        break;

    case 1:
        refreshConsole();
        break;

    case 2:
        if (filesCount == NULL || pathNow == NULL || pageNow == NULL || pageAll == NULL || selectedItem == NULL) {
            break;
        }
        uidisp->draw_box(DISPX, DISPY + 16U, 255, DISPY + 16U, -1, 0);
        uidisp->draw_printf(DISPX, DISPY, 16, 0, 255, "%lu item(s) [%s] (%u/%u)",
                            *filesCount, pathNow, (*filesCount == 0U ? 0U : *pageNow), *pageAll);
        if (dirItemNames != NULL && dirItemInfos != NULL) {
            for (unsigned int i = 1U; i <= 5U && ((*pageNow - 1U) * 5U + i) <= *filesCount; i++) {
                unsigned long idx = (*pageNow - 1U) * 5U + i - 1U;
                const char *nm = (dirItemNames[idx] != NULL) ? dirItemNames[idx] : "";
                uidisp->draw_printf(DISPX, DISPY + i * 16U + 1U, 12,
                                    (i == *selectedItem ? 255 : 0),
                                    (i == *selectedItem ? 0 : 255),
                                    "%s%s", (dirItemInfos[idx] == false ? "/" : ""), nm);
            }
        }
        if (*filesCount == 0U) {
            uidisp->draw_printf(DISPX + 64U, DISPY + 48U, 8, 0, 255, "Nothing here...");
        }
        break;

    case 3:
        pageUpdate();
        break;

    default:
        break;
    }

    if (isMsgBoxShow && msgbox != NULL) {
        msgbox->refresh();
    }
}

void UI_Refrush(void) {
    if (mainw != NULL) {
        mainw->refreshWindow();
    }
    drawPage(curPage);
}

void UI_Suspend(void) {
    if (uidisp != NULL) {
        uidisp->releaseBuffer();
    }
}

void UI_Resume(void) {
    if (uidisp != NULL) {
        uidisp->restoreBuffer();
    }
}

static void refreshIndicator(void) {
    uint32_t ind = 0;
    if (alpha == 1) ind |= INDICATE_A__Z;
    else if (alpha == 2) ind |= INDICATE_a__z;

    if (shift == 1) ind |= INDICATE_LEFT;
    else if (shift == 2) ind |= INDICATE_RIGHT;

    ll_disp_set_indicator((int)ind, -1);
}

static bool openFileManager(void) {
    freeFileManager();

    suffix = (TCHAR *)calloc(FM_SUFFIX_BUF_SIZE, sizeof(TCHAR));
    filesCount = (unsigned long *)calloc(1, sizeof(unsigned long));
    pageNow = (unsigned int *)calloc(1, sizeof(unsigned int));
    pageAll = (unsigned int *)calloc(1, sizeof(unsigned int));
    selectedItem = (unsigned char *)calloc(1, sizeof(unsigned char));
    pathList = (struct strNode *)calloc(1, sizeof(struct strNode));
    pathNow = (TCHAR *)calloc(FM_PATH_MAX, sizeof(TCHAR));

    if (!suffix || !filesCount || !pageNow || !pageAll || !selectedItem || !pathList || !pathNow) {
        freeFileManager();
        return false;
    }

    pathList->str = (TCHAR *)calloc(2, sizeof(TCHAR));
    if (pathList->str == NULL) {
        freeFileManager();
        return false;
    }
    strcpy(pathList->str, "/");
    pathList->prev = nullptr;
    pathList->next = nullptr;
    pathList_firstNode = pathList;

    getWholePath(pathNow, FM_PATH_MAX);
    if (!refreshDir()) {
        freeFileManager();
        return false;
    }
    return true;
}

void keyMsg(uint32_t key, int state) {
    if ((state == KEY_TRIG) || (state == KEY_LONG_PRESS)) {
        switch (key) {
        case KEY_4:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(-1, 0, 0);
            break;
        case KEY_5:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(0, -1, 0);
            break;
        case KEY_6:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(0, 0, -1);
            break;
        case KEY_7:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(1, 0, 0);
            break;
        case KEY_8:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(0, 1, 0);
            break;
        case KEY_9:
            if ((curPage == 3) && (page3Subpage == 1)) timeChange(0, 0, 1);
            break;
        case KEY_ON:
            if (shift == 1) {
                if (uidisp != NULL) {
                    uidisp->draw_box(0, 0, 255, 126, 255, 255);
                    uidisp->draw_bmp((const char *)logo, 103, 32, 50, 25);
                    uidisp->draw_printf(128 - 14 * 6 / 2, 74, 12, 0, 255, "Shutting down");
                }
                printf("Trig Power Off\n");
                config_save();
                if (ll_flash_sync() != 0) {
                    if (uidisp != NULL) {
                        uidisp->draw_printf(48, 96, 16, 0, 255, "Flash sync failed");
                    }
                    vTaskDelay(pdMS_TO_TICKS(1500));
                    shift = 0;
                    if (mainw != NULL) {
                        mainw->refreshWindow();
                    }
                    drawPage(curPage);
                    refreshIndicator();
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(300));
                (void)ll_power_off();
                vTaskDelay(pdMS_TO_TICKS(300));
                (void)ll_power_off();
            }
            break;
        default:
            break;
        }
    }

    if (state == KEY_TRIG) {
        if (curPage == 2 && (key == KEY_F1 || key == KEY_F2 || key == KEY_F6)) {
            freeFileManager();
        }

        switch (key) {
        case KEY_SHIFT:
            shift = (shift + 1) % 3;
            refreshIndicator();
            break;

        case KEY_ALPHA:
            alpha = (alpha + 1) % 3;
            refreshIndicator();
            break;

        case KEY_F1:
            curPage = 0;
            drawPage(curPage);
            mainw->setFuncKeys(MAIN_WIN_FKEY_BAR);
            break;

        case KEY_F2:
            if (curPage != 1) {
                initConsole();
            }
            curPage = 1;
            drawPage(curPage);
            mainw->setFuncKeys(MAIN_WIN_FKEY_BAR);
            break;

        case KEY_F5:
            if (curPage == 2) {
                if (filesCount != NULL && *filesCount > 0U && dirItemNames != NULL && dirItemInfos != NULL && pathNow != NULL) {
                    unsigned long idx = (*pageNow - 1U) * 5U + *selectedItem - 1U;
                    if (idx < *filesCount && dirItemNames[idx] != NULL) {
                        msgbox = new UI_Msgbox(uidisp, 16, 32, 256 - 32, 64,
                                               dirItemInfos[idx] ? "Delete File" : "Delete Folder",
                                               "Press ENTER to confirm.");
                        if (msgbox != NULL) {
                            isMsgBoxShow = true;
                            drawPage(curPage);

                            if (msgbox->show()) {
                                msgbox->setText("Please wait...");
                                drawPage(curPage);

                                size_t cur_len = strlen(pathNow);
                                size_t name_len = strlen(dirItemNames[idx]);
                                if (cur_len + name_len < FM_PATH_MAX) {
                                    memcpy(pathNow + cur_len, dirItemNames[idx], name_len + 1U);
                                    FS_DeleteFolderOrFile(pathNow);
                                }
                                getWholePath(pathNow, FM_PATH_MAX);
                                (void)refreshDir();
                            }
                            isMsgBoxShow = false;
                            delete msgbox;
                            msgbox = NULL;
                            drawPage(curPage);
                        }
                    }
                }
            } else {
                if (openFileManager()) {
                    curPage = 2;
                    drawPage(curPage);
                    mainw->setFuncKeys(MAIN_WIN_FKEY_BARFILE);
                }
            }
            break;

        case KEY_F4:
            if (curPage == 3 && page3Subpage < CONF_SUBPAGES - 1) {
                page3Subpage++;
                drawPage(curPage);
            }
            break;

        case KEY_F3:
            if (curPage == 3 && page3Subpage > 0) {
                page3Subpage--;
                drawPage(curPage);
            }
            break;

        case KEY_F6:
            curPage = 3;
            page3Subpage = 0;
            drawPage(curPage);
            mainw->setFuncKeys(MAIN_WIN_FKEY_BAR2);
            break;

        case KEY_LEFT:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 0) {
                if (appPage_select > 0) {
                    appPage_select--;
                    drawPage(curPage);
                }
            } else if (curPage == 2 && pathList != NULL && pathList->prev != nullptr) {
                struct strNode *tail = pathList;
                pathList = pathList->prev;
                pathList->next = nullptr;
                free(tail->str);
                free(tail);

                getWholePath(pathNow, FM_PATH_MAX);
                (void)refreshDir();
                drawPage(curPage);
            }
            break;

        case KEY_RIGHT:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            break;

        case KEY_UP:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 2 && filesCount != NULL && *filesCount > 0U) {
                if (*selectedItem > 1U) {
                    (*selectedItem)--;
                    drawPage(curPage);
                } else if (*pageNow > 1U) {
                    (*pageNow)--;
                    *selectedItem = 5U;
                    drawPage(curPage);
                }
            }
            break;

        case KEY_DOWN:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 2 && filesCount != NULL && *filesCount > 0U) {
                if (*selectedItem < 5U && ((*pageNow - 1U) * 5U + *selectedItem) < *filesCount) {
                    (*selectedItem)++;
                    drawPage(curPage);
                } else if (*pageNow < *pageAll) {
                    (*pageNow)++;
                    *selectedItem = 1U;
                    drawPage(curPage);
                }
            }
            break;

        case KEY_ENTER:
            if (curPage == 0) {
                if (appPage_select == 0) {
                    /* Release the 32.5 KB UI framebuffer before allocating KhiCAS's 96 KB stack */
                    UI_Suspend();
                    if (!StartKhiCAS()) {
                        UI_Resume();
                        UIForceRefresh = true;
                    }
                }
            } else if (curPage == 1) {
                goto CONSOLE_KEY_EVENT;
            } else if (curPage == 2 && filesCount != NULL && *filesCount > 0U &&
                       dirItemNames != NULL && dirItemInfos != NULL && pathList != NULL) {
                unsigned long idx = (*pageNow - 1U) * 5U + *selectedItem - 1U;
                if (idx < *filesCount && dirItemInfos[idx] == false && dirItemNames[idx] != NULL) {
                    struct strNode *node = (struct strNode *)calloc(1, sizeof(struct strNode));
                    size_t nlen = strlen(dirItemNames[idx]);
                    TCHAR *nstr = (node != NULL) ? (TCHAR *)calloc(nlen + 2U, sizeof(TCHAR)) : NULL;
                    if (node != NULL && nstr != NULL) {
                        memcpy(nstr, dirItemNames[idx], nlen);
                        nstr[nlen] = '/';
                        nstr[nlen + 1U] = '\0';
                        node->str = nstr;
                        node->prev = pathList;
                        node->next = nullptr;
                        pathList->next = node;
                        pathList = node;

                        getWholePath(pathNow, FM_PATH_MAX);
                        (void)refreshDir();
                        drawPage(curPage);
                    } else {
                        free(nstr);
                        free(node);
                    }
                }
            }
            break;

        case KEY_PLUS:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 2 && pageNow != NULL && pageAll != NULL && *pageNow < *pageAll) {
                (*pageNow)++;
                *selectedItem = 1U;
                drawPage(curPage);
            }
            break;

        case KEY_SUBTRACTION:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 2 && pageNow != NULL && *pageNow > 1U) {
                (*pageNow)--;
                *selectedItem = 1U;
                drawPage(curPage);
            }
            break;

        case KEY_1:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 3) {
                switch (page3Subpage) {
                case 0: {
                    char ps = config_get_power_save();
                    if (ps == 'S') {
                        config_set_power_save('L');
                        ll_cpu_slowdown_enable(2);
                    } else if (ps == 'L') {
                        config_set_power_save(' ');
                        ll_cpu_slowdown_enable(0);
                    } else {
                        config_set_power_save('S');
                        ll_cpu_slowdown_enable(1);
                    }
                    break;
                }
                case 1:
                    UI_SetLang(UI_LANG_EN);
                    mainw->setFuncKeys(MAIN_WIN_FKEY_BAR2);
                    mainw->refreshWindow();
                    pageUpdate();
                    break;
                case 2:
                    if (MemorySwapEnable) {
                        enableMemSwap(false);
                        config_set_enable_mem_swap(false);
                    } else {
                        enableMemSwap(true);
                        config_set_enable_mem_swap(true);
                    }
                    break;
                default:
                    break;
                }
                drawPage(curPage);
            }
            break;

        case KEY_2:
            if (curPage == 1) goto CONSOLE_KEY_EVENT;
            if (curPage == 3) {
                switch (page3Subpage) {
                case 0:
#if CONFIG_ENABLE_USB_CHARGING
                    if (config_get_enable_charge()) {
                        config_set_enable_charge(false);
                        ll_charge_enable(false);
                    } else {
                        if (config_get_power_save() != 'L') {
                            config_set_power_save('L');
                            ll_cpu_slowdown_enable(2);
                        }
                        config_set_enable_charge(true);
                        ll_charge_enable(true);
                    }
#else
                    /* USB charging disabled at compile time to protect alkaline cells */
                    ll_charge_enable(false);
#endif
                    break;
                case 1:
                    UI_SetLang(UI_LANG_CN);
                    mainw->setFuncKeys(MAIN_WIN_FKEY_BAR2);
                    mainw->refreshWindow();
                    pageUpdate();
                    break;
                default:
                    break;
                }
                pageUpdate();
            }
            break;

        default:
            if (curPage == 1 && console != NULL) {
            CONSOLE_KEY_EVENT:
#define K(KEY, NORM, SHIFT, ALPHA, ALPHAS) \
    case KEY: {                            \
        if (shift) {                       \
            console->puts(SHIFT);          \
            shift = 0;                     \
        } else if (alpha == 1) {           \
            console->puts(ALPHA);          \
            alpha = 0;                     \
        } else if (alpha == 2) {           \
            console->puts(ALPHAS);         \
            alpha = 0;                     \
        } else {                           \
            console->puts(NORM);           \
        }                                  \
    } break;
                switch (key) {
                    K(KEY_0, "0", "@", "\"", "\"")
                    K(KEY_1, "1", "$", "X", "x")
                    K(KEY_2, "2", "2", "Y", "y")
                    K(KEY_3, "3", "3", "Z", "z")
                    K(KEY_4, "4", "#", "T", "t")
                    K(KEY_5, "5", "[", "U", "u")
                    K(KEY_6, "6", "]", "V", "v")
                    K(KEY_7, "7", "&", "P", "p")
                    K(KEY_8, "8", "{", "Q", "q")
                    K(KEY_9, "9", "}", "R", "r")
                    K(KEY_VARS, "~", "`", "A", "a")
                    K(KEY_MATH, "\b", "$", "B", "b")
                    K(KEY_ABC, "'", "'", "C", "c")
                    K(KEY_XTPHIN, "X", "e", "D", "d")
                    K(KEY_BACKSPACE, "\b", "\b", "\b", "\b")
                    K(KEY_SIN, "e", "E", "E", "e")
                    K(KEY_COS, "f", "F", "F", "f")
                    K(KEY_TAN, "g", "G", "G", "g")
                    K(KEY_LN, "h", "H", "H", "h")
                    K(KEY_LOG, "i", "H", "I", "i")
                    K(KEY_X2, "j", "J", "J", "j")
                    K(KEY_XY, "^", "^", "K", "k")
                    K(KEY_LEFTBRACKET, "(", "<", "L", "l")
                    K(KEY_RIGHTBRACKET, ")", ">", "M", "m")
                    K(KEY_DIVISION, "/", "/", "N", "n")
                    K(KEY_COMMA, ",", "`", "O", "o")
                    K(KEY_MULTIPLICATION, "*", "!", "S", "s")
                    K(KEY_SUBTRACTION, "-", "-", "W", "w")
                    K(KEY_PLUS, "+", "+", " ", " ")
                    K(KEY_DOT, ".", "=", ":", ":")
                    K(KEY_NEGATIVE, "_", "|", ";", ";")
                    K(KEY_ENTER, "\n", "\n", "\n", "\n")
                default:
                    break;
                }
#undef K
            }
            break;
        }
    }

    refreshIndicator();
}

static uint32_t waitForFsKey(bool can_format) {
    while ((ll_vm_check_key() >> 16) != 0U) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        uint32_t event = ll_vm_check_key();
        uint32_t key = event & 0xFFFFU;
        if ((event >> 16) != 0U &&
            (key == KEY_ENTER || key == KEY_F6 || (can_format && key == KEY_F2))) {
            while ((ll_vm_check_key() >> 16) != 0U) {
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            return key;
        }
    }
}

static void checkFS(void) {
    if (SystemFSIsMounted()) {
        return;
    }

    uint32_t disp_off_y = DISPY + 2U;
    FATFS *fs = (FATFS *)GetFsObj();
    if (fs == NULL) {
        return;
    }

    FRESULT fres;
    for (;;) {
        fres = f_mount(fs, FS_FLASH_PATH, 1);
        if (fres == FR_OK) {
            SystemFSSetMounted(true);
            crash_log_init();
            return;
        }

        bool can_format = fres == FR_NO_FILESYSTEM;
        uidisp->draw_box(1, disp_off_y, 253, disp_off_y + 63U, 255, 255);
        if (can_format) {
            uidisp->draw_printf(0, disp_off_y, 16, 0, -1, "The flash is not initialized.");
            uidisp->draw_printf(0, disp_off_y + 16U, 16, 0, -1, "Press [F2] to format.");
            uidisp->draw_printf(0, disp_off_y + 32U, 16, 0, -1, "%s", UI_FS_init1);
        } else {
            uidisp->draw_printf(0, disp_off_y, 16, 0, -1, "Flash mount error (%d).", (int)fres);
        }
        uidisp->draw_printf(0, disp_off_y + 48U, 16, 0, -1, "[Enter] Retry  [F6] Skip");

        uint32_t key = waitForFsKey(can_format);
        if (key == KEY_F6) {
            return;
        }
        if (key == KEY_F2) {
            break;
        }
    }

    uidisp->draw_printf(0, disp_off_y + 16U * 5U, 16, 0, -1, "Formatting...");
    uidisp->draw_printf(0, disp_off_y + 16U * 6U, 16, 0, -1, "%s", UI_FS_init3);

    BYTE *work = (BYTE *)pvPortMalloc(FF_MAX_SS);
    if (work == NULL) {
        uidisp->draw_printf(0, disp_off_y + 16U * 5U, 16, 0, 255, "Format OOM!");
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }

    fres = f_mkfs(FS_FLASH_PATH, 0, work, FF_MAX_SS);
    vPortFree(work);

    if (fres == FR_OK) {
        fres = f_mount(fs, FS_FLASH_PATH, 1);
    }
    if (fres != FR_OK) {
        uidisp->draw_printf(0, disp_off_y + 16U * 5U, 16, 0, 255, "Format failed (%d).", (int)fres);
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }
    SystemFSSetMounted(true);
    crash_log_init();
}

static void initConsole(void) {
    if (console == NULL) {
        console = new SimpShell(uidisp);
        if (console != NULL) {
            console->puts("\n"
                          "ExistOS Console v0.0.0\n"
                          "2025 (C) ExistOS Team\n"
                          "ExistOS is licensed under GPL-3.0\n"
                          "Try `help` for commands\n");
        }
    }
    if (console != NULL) {
        console->refresh();
    }
}

static void refreshConsole(void) {
    if (console != NULL) {
        console->refresh();
    }
}

static unsigned long getFileCounts(const TCHAR *path) {
    unsigned long count = 0;
    DIR *dir = (DIR *)pvPortMalloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)pvPortMalloc(sizeof(FILINFO));
    if (dir == NULL || fno == NULL) {
        vPortFree(dir);
        vPortFree(fno);
        return 0U;
    }

    if (f_opendir(dir, path) == FR_OK) {
        for (;;) {
            if (f_readdir(dir, fno) == FR_OK && fno->fname[0] != '\0') {
                count++;
            } else {
                break;
            }
        }
        (void)f_closedir(dir);
    }

    vPortFree(fno);
    vPortFree(dir);
    return count;
}

static void refreshFileNames(const TCHAR *path, TCHAR **names, bool *info, unsigned long *counts) {
    if (names == NULL || info == NULL || counts == NULL || *counts == 0U) {
        return;
    }
    DIR *dir = (DIR *)pvPortMalloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)pvPortMalloc(sizeof(FILINFO));
    if (dir == NULL || fno == NULL) {
        vPortFree(dir);
        vPortFree(fno);
        return;
    }

    unsigned long filled = 0;
    if (f_opendir(dir, path) == FR_OK) {
        while (filled < *counts) {
            if (f_readdir(dir, fno) == FR_OK && fno->fname[0] != '\0') {
                if (names[filled] != NULL) {
                    strncpy(names[filled], fno->fname, FM_NAME_BUF_SIZE - 1U);
                    names[filled][FM_NAME_BUF_SIZE - 1U] = '\0';
                }
                info[filled] = ((fno->fattrib & AM_DIR) == 0U);
                filled++;
            } else {
                break;
            }
        }
        (void)f_closedir(dir);
    }
    *counts = filled;

    vPortFree(fno);
    vPortFree(dir);
}

static void freeDirItems(void) {
    if (dirItemNames != NULL && filesCount != NULL) {
        for (unsigned long i = 0; i < *filesCount; i++) {
            free(dirItemNames[i]);
        }
    }
    free(dirItemNames);
    dirItemNames = NULL;
    free(dirItemInfos);
    dirItemInfos = NULL;
    if (filesCount != NULL) {
        *filesCount = 0U;
    }
}

static void freeFileManager(void) {
    freeDirItems();
    free(filesCount); filesCount = NULL;
    free(pageNow); pageNow = NULL;
    free(pageAll); pageAll = NULL;
    free(selectedItem); selectedItem = NULL;
    free(pathNow); pathNow = NULL;
    free(suffix); suffix = NULL;

    struct strNode *cur = pathList_firstNode;
    while (cur != NULL) {
        struct strNode *next = cur->next;
        free(cur->str);
        free(cur);
        cur = next;
    }
    pathList = NULL;
    pathList_firstNode = NULL;
}

static bool refreshDir(void) {
    freeDirItems();
    if (pathNow == NULL || filesCount == NULL || pageNow == NULL || pageAll == NULL || selectedItem == NULL) {
        return false;
    }

    DIR *dir = (DIR *)pvPortMalloc(sizeof(DIR));
    if (dir == NULL) {
        return false;
    }
    FRESULT res = f_opendir(dir, pathNow);
    if (res != FR_OK) {
        vPortFree(dir);
        *filesCount = 0U;
        *pageNow = 1U;
        *pageAll = 0U;
        *selectedItem = 1U;
        return false;
    }
    (void)f_closedir(dir);
    vPortFree(dir);

    unsigned long count = getFileCounts(pathNow);
    *filesCount = count;
    *pageNow = 1U;
    *selectedItem = 1U;
    *pageAll = (unsigned int)((count + 4U) / 5U);

    if (count == 0U) {
        return true;
    }

    dirItemNames = (TCHAR **)calloc(count, sizeof(TCHAR *));
    dirItemInfos = (bool *)calloc(count, sizeof(bool));
    if (dirItemNames == NULL || dirItemInfos == NULL) {
        freeDirItems();
        return false;
    }

    for (unsigned long i = 0; i < count; i++) {
        dirItemNames[i] = (TCHAR *)calloc(FM_NAME_BUF_SIZE, sizeof(TCHAR));
        if (dirItemNames[i] == NULL) {
            freeDirItems();
            return false;
        }
    }

    refreshFileNames(pathNow, dirItemNames, dirItemInfos, filesCount);
    *pageAll = (unsigned int)((*filesCount + 4U) / 5U);
    return true;
}

static void getWholePath(TCHAR *ans, size_t max_len) {
    if (ans == NULL || max_len == 0U) return;
    ans[0] = '\0';
    size_t pos = 0U;
    struct strNode *nodeNow = pathList_firstNode;
    while (nodeNow != NULL && nodeNow->str != NULL) {
        size_t slen = strlen(nodeNow->str);
        if (pos + slen >= max_len) {
            slen = (max_len - 1U) - pos;
        }
        memcpy(ans + pos, nodeNow->str, slen);
        pos += slen;
        ans[pos] = '\0';
        nodeNow = nodeNow->next;
    }
}

void getSuffix(TCHAR *ret, const TCHAR *filename) {
    if (ret == NULL) return;
    ret[0] = '\0';
    if (filename == NULL) return;

    const char *dot = strrchr(filename, '.');
    if (dot != NULL && dot[1] != '\0') {
        strncpy(ret, dot + 1, FM_SUFFIX_BUF_SIZE - 1U);
        ret[FM_SUFFIX_BUF_SIZE - 1U] = '\0';
    }
}

void UI_Task(void *arg) {
    (void)arg;

    uidisp = new UI_Display(LCD_PIX_W, LCD_PIX_H, ll_disp_put_area);
    mainw = new UI_Window(NULL, NULL, MAIN_WIN_TITLE, uidisp, 0, 0, LCD_PIX_W, LCD_PIX_H);

    /* Ensure filesystem is mounted before initializing/loading config */
    checkFS();
    config_init();

    /* Apply loaded settings without redundant boot-time flash writes */
    UI_ApplyLang(config_get_language());

    char power_save_mode = config_get_power_save();
    if (power_save_mode == 'S') {
        ll_cpu_slowdown_enable(1);
    } else if (power_save_mode == 'L') {
        ll_cpu_slowdown_enable(2);
    } else {
        ll_cpu_slowdown_enable(0);
    }

#if CONFIG_ENABLE_USB_CHARGING
    ll_charge_enable(config_get_enable_charge());
#else
    ll_charge_enable(false);
#endif

    if (config_get_enable_mem_swap()) {
        enableMemSwap(true);
    }

    mainw->setFuncKeys(MAIN_WIN_FKEY_BAR);
    mainw->enableFuncKey(true);

    drawPage(curPage);
    UI_keyScanner(NULL);
}

void UI_keyScanner(void *arg) {
    (void)arg;
    uint32_t lastKeyVal = 0xFFFFU;
    bool wasPressed = false;
    uint32_t delay = 0U;
    uint32_t cnt = 0U;

    for (;;) {
        SystemUICheckSuspendPoint();

        uint32_t key = ll_vm_check_key();
        uint32_t press = key >> 16;
        uint32_t keyVal = key & 0xFFFFU;

        if (press != 0U) {
            if (!wasPressed || keyVal != lastKeyVal) {
                delay = 1U;
                wasPressed = true;
                lastKeyVal = keyVal;
                keyMsg(keyVal, KEY_TRIG);
            } else {
                delay++;
                if (delay > 5U && (delay % 5U) == 0U) {
                    keyMsg(keyVal, KEY_LONG_PRESS);
                }
            }
        } else {
            if (wasPressed) {
                wasPressed = false;
                delay = 0U;
                keyMsg(lastKeyVal, KEY_RELEASE);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(20));
        cnt++;
        if (UIForceRefresh) {
            mainw->refreshWindow();
            drawPage(curPage);
            UIForceRefresh = false;
        } else if ((cnt % 45U) == 0U) {
            pageUpdate();
        }
    }
}

#ifdef __cplusplus
}
#endif
