#include "FreeRTOS.h"
#include "task.h"

#include "SystemUI.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "keyboard_gii39.h"
#include "SysConf.h"
#include "sys_llapi.h"

#include "UICore.h"
#include "UI_Config.h"
#include "UI_Language.h"
#include "UI_build_stamp.h"
#include "SystemConfig.h"
#include "crush/CrashLog.h"
#include "filesystem/fatfs/ff.h"
#include "SystemFs.h"
#include "timestamp.h"
#include "applications/user/calc/CalcApp.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Single definition of UI language string pointers (declared extern in UI_Language.h) */
const char *UI_APP_TITLE        = UI_APP_TITLE_EN;

const char *UI_TAB_APPS         = UI_TAB_APPS_EN;
const char *UI_TAB_FILES        = UI_TAB_FILES_EN;
const char *UI_TAB_TERM         = UI_TAB_TERM_EN;
const char *UI_TAB_SYS          = UI_TAB_SYS_EN;
const char *UI_TAB_SET          = UI_TAB_SET_EN;
const char *UI_TAB_INFO         = UI_TAB_INFO_EN;

const char *UI_SK_TOP           = UI_SK_TOP_EN;
const char *UI_SK_PGUP          = UI_SK_PGUP_EN;
const char *UI_SK_PGDN          = UI_SK_PGDN_EN;
const char *UI_SK_BACK          = UI_SK_BACK_EN;
const char *UI_SK_DONE          = UI_SK_DONE_EN;

const char *UI_Yes              = UI_YES_EN;
const char *UI_No               = UI_NO_EN;

const char *UI_APPS_SUB_CAS     = UI_APPS_SUB_CAS_EN;

const char *UI_FILES_ITEMS      = UI_FILES_ITEMS_EN;
const char *UI_FILES_EMPTY      = UI_FILES_EMPTY_EN;
const char *UI_FILES_NO_FS      = UI_FILES_NO_FS_EN;
const char *UI_DEL_FILE_TITLE   = UI_DEL_FILE_TITLE_EN;
const char *UI_DEL_DIR_TITLE    = UI_DEL_DIR_TITLE_EN;
const char *UI_DEL_CONFIRM_HINT = UI_DEL_CONFIRM_HINT_EN;
const char *UI_WAIT_TEXT        = UI_WAIT_TEXT_EN;
const char *UI_VIEWER_EMPTY     = UI_VIEWER_EMPTY_EN;
const char *UI_VIEWER_ERR       = UI_VIEWER_ERR_EN;

const char *UI_SYS_RAM          = UI_SYS_RAM_EN;
const char *UI_SYS_ZRAM         = UI_SYS_ZRAM_EN;
const char *UI_SYS_DISK         = UI_SYS_DISK_EN;
const char *UI_SYS_CPU          = UI_SYS_CPU_EN;
const char *UI_SYS_TEMP         = UI_SYS_TEMP_EN;
const char *UI_SYS_BATT         = UI_SYS_BATT_EN;
const char *UI_SYS_HEAP         = UI_SYS_HEAP_EN;

const char *UI_SET_LANG         = UI_SET_LANG_EN;
const char *UI_SET_LANG_VAL     = UI_SET_LANG_VAL_EN;
const char *UI_SET_PWR          = UI_SET_PWR_EN;
const char *UI_SET_PWR_OFF      = UI_SET_PWR_OFF_EN;
const char *UI_SET_PWR_SAVE     = UI_SET_PWR_SAVE_EN;
const char *UI_SET_PWR_LOW      = UI_SET_PWR_LOW_EN;
const char *UI_SET_CONTRAST     = UI_SET_CONTRAST_EN;
const char *UI_SET_AUTOOFF      = UI_SET_AUTOOFF_EN;
const char *UI_SET_SWAP         = UI_SET_SWAP_EN;
const char *UI_SET_SWAP_REBOOT  = UI_SET_SWAP_REBOOT_EN;
const char *UI_SET_AUTO_CAS     = UI_SET_AUTO_CAS_EN;
const char *UI_SET_CLOCK        = UI_SET_CLOCK_EN;
const char *UI_SET_CHARGE       = UI_SET_CHARGE_EN;
const char *UI_SET_LOCKED_OFF   = UI_SET_LOCKED_OFF_EN;

const char *UI_SHUTDOWN_MSG     = UI_SHUTDOWN_MSG_EN;
const char *UI_SYNC_FAIL_MSG    = UI_SYNC_FAIL_MSG_EN;
const char *UI_RETRY_CANCEL     = UI_RETRY_CANCEL_EN;

const char *UI_INFO_PROJECT     = UI_INFO_PROJECT_EN;

extern void enableMemSwap(bool enable);
extern bool isSwapHeapActive(void);
extern void SystemPrintStats(void);
extern uint32_t OnChipMemorySize;
extern uint32_t TotalAllocatableSize;
extern bool MemorySwapEnable;
extern size_t getOnChipHeapAllocated(void);
extern size_t getSwapMemHeapAllocated(void);
extern uint32_t getHeapAllocateSize(void);
extern size_t getTotalHeapCapacity(void);

enum UIPage {
    PAGE_APPS  = 0,
    PAGE_FILES = 1,
    PAGE_TERM  = 2,
    PAGE_SYS   = 3,
    PAGE_SET   = 4,
    PAGE_INFO  = 5,
    PAGE_COUNT = 6
};

#define FM_PATH_MAX          (2048U)
#define FM_VISIBLE_ROWS      (5U)
#define FM_MAX_ENTRIES       (256U)
#define FM_NAME_ARENA_BYTES  (4096U)
#define VIEWER_MAX_BYTES     (4096U)
#define VIEWER_COLS          (40U)
#define VIEWER_VISIBLE_LINES (11U)
#define SET_ITEM_COUNT       (8)
#define SET_VISIBLE_ROWS     (5)

UI_Display *uidisp = NULL;
SimpShell *console = NULL;
volatile bool UIForceRefresh = false;

static int curPage = PAGE_APPS;
static int home_sel = 0; /* 0=Calc hero, 1=Files, 2=Term, 3=Sys, 4=Set */
static int set_sel = 0;
static int set_scroll = 0;
static bool clock_edit_mode = false;
static int clock_edit_field = 0; /* 0=HH, 1=MM, 2=SS */
static uint32_t swap_reboot_notice_until = 0U;

static int alpha = 0; /* 0=off, 1=A..Z, 2=a..z */
static int shift = 0; /* 0=off, 1=shift */

/* Auto-power-off & low-battery protection state */
static uint32_t g_last_activity_ms = 0U;
static uint8_t g_low_batt_secs = 0U;

/* Terminal 4-entry command history */
#define TERM_HIST_MAX 4
static char term_hist[TERM_HIST_MAX][80];
static int term_hist_count = 0;
static int term_hist_pos = -1;

void SystemNotifyUserActivity(void) {
    g_last_activity_ms = ll_get_time_ms();
}

bool SystemCheckAutoPowerOff(void) {
    uint32_t mv = ll_get_bat_voltage();
    /* Low-battery protection: 400..950 mV sustained for 15 s on battery */
    if (mv >= 400U && mv <= 950U) {
        if (++g_low_batt_secs >= 15U) {
            return true;
        }
    } else {
        g_low_batt_secs = 0U;
    }

    /* Idle auto-power-off (only when running on battery, not USB) */
    uint32_t mins = config_get_auto_off_min();
    if (mins > 0U && mv >= 400U) {
        uint32_t idle_ms = ll_get_time_ms() - g_last_activity_ms;
        if (idle_ms >= mins * 60000U) {
            return true;
        }
    }
    return false;
}

/* Cached FATFS disk stats for Sys dashboard */
static uint32_t sys_disk_total_kb = 0U;
static uint32_t sys_disk_used_kb = 0U;
static bool sys_disk_valid = false;

/* File Manager state (heap-allocated while on PAGE_FILES, freed on exit) */
struct PathNode {
    char *seg;
    struct PathNode *prev;
    struct PathNode *next;
};

struct FmEntry {
    char *name;
    uint32_t size;
    bool is_dir;
};

static char *fm_path_buf = NULL;
static struct PathNode *fm_path_head = NULL;
static struct PathNode *fm_path_tail = NULL;
static FmEntry *fm_entries = NULL;
static char *fm_name_arena = NULL;
static uint32_t fm_count = 0U;
static uint32_t fm_sel = 0U;
static uint32_t fm_scroll = 0U;

/* Built-in Text Viewer state (heap-allocated only while open) */
static bool viewer_active = false;
static char *viewer_buf = NULL;
static uint32_t viewer_len = 0U;
static uint32_t viewer_file_size = 0U;
static uint16_t *viewer_line_ofs = NULL;
static uint32_t viewer_line_count = 0U;
static uint32_t viewer_top = 0U;
static char viewer_name[64];
static bool viewer_open_err = false;
static bool viewer_has_gbk = false;

/* Forward declarations */
void UI_Suspend(void);
void UI_Resume(void);
void UI_Refrush(void);
static void renderFullUI(void);
static void renderContent(void);
static void drawTopBar(void);
static void drawSoftkeyBar(void);
static void drawPageApps(void);
static void drawPageFiles(void);
static void drawPageViewer(void);
static void drawPageSys(void);
static void drawPageSet(void);
static void drawPageInfo(void);
static void initConsole(void);
static void freeFileManager(void);
static void closeFileViewer(void);
static bool openFileManager(void);
static void switchPage(int newPage);
static void performShutdown(void);
static void UI_keyScanner(void *arg);

/* ============================================================================
 * Language Selection
 * ============================================================================ */

#define SET_LANG(lang)                                       \
    UI_APP_TITLE        = UI_APP_TITLE_##lang;               \
    UI_TAB_APPS         = UI_TAB_APPS_##lang;                \
    UI_TAB_FILES        = UI_TAB_FILES_##lang;               \
    UI_TAB_TERM         = UI_TAB_TERM_##lang;                \
    UI_TAB_SYS          = UI_TAB_SYS_##lang;                 \
    UI_TAB_SET          = UI_TAB_SET_##lang;                 \
    UI_TAB_INFO         = UI_TAB_INFO_##lang;                \
    UI_SK_TOP           = UI_SK_TOP_##lang;                  \
    UI_SK_PGUP          = UI_SK_PGUP_##lang;                 \
    UI_SK_PGDN          = UI_SK_PGDN_##lang;                 \
    UI_SK_BACK          = UI_SK_BACK_##lang;                 \
    UI_SK_DONE          = UI_SK_DONE_##lang;                 \
    UI_Yes              = UI_YES_##lang;                     \
    UI_No               = UI_NO_##lang;                      \
    UI_APPS_SUB_CAS     = UI_APPS_SUB_CAS_##lang;            \
    UI_FILES_ITEMS      = UI_FILES_ITEMS_##lang;             \
    UI_FILES_EMPTY      = UI_FILES_EMPTY_##lang;             \
    UI_FILES_NO_FS      = UI_FILES_NO_FS_##lang;             \
    UI_DEL_FILE_TITLE   = UI_DEL_FILE_TITLE_##lang;          \
    UI_DEL_DIR_TITLE    = UI_DEL_DIR_TITLE_##lang;           \
    UI_DEL_CONFIRM_HINT = UI_DEL_CONFIRM_HINT_##lang;        \
    UI_WAIT_TEXT        = UI_WAIT_TEXT_##lang;               \
    UI_VIEWER_EMPTY     = UI_VIEWER_EMPTY_##lang;            \
    UI_VIEWER_ERR       = UI_VIEWER_ERR_##lang;              \
    UI_SYS_RAM          = UI_SYS_RAM_##lang;                 \
    UI_SYS_ZRAM         = UI_SYS_ZRAM_##lang;                \
    UI_SYS_DISK         = UI_SYS_DISK_##lang;                \
    UI_SYS_CPU          = UI_SYS_CPU_##lang;                 \
    UI_SYS_TEMP         = UI_SYS_TEMP_##lang;                \
    UI_SYS_BATT         = UI_SYS_BATT_##lang;                \
    UI_SYS_HEAP         = UI_SYS_HEAP_##lang;                \
    UI_SET_LANG         = UI_SET_LANG_##lang;                \
    UI_SET_LANG_VAL     = UI_SET_LANG_VAL_##lang;            \
    UI_SET_PWR          = UI_SET_PWR_##lang;                 \
    UI_SET_PWR_OFF      = UI_SET_PWR_OFF_##lang;             \
    UI_SET_PWR_SAVE     = UI_SET_PWR_SAVE_##lang;            \
    UI_SET_PWR_LOW      = UI_SET_PWR_LOW_##lang;             \
    UI_SET_CONTRAST     = UI_SET_CONTRAST_##lang;            \
    UI_SET_AUTOOFF      = UI_SET_AUTOOFF_##lang;             \
    UI_SET_SWAP         = UI_SET_SWAP_##lang;                \
    UI_SET_SWAP_REBOOT  = UI_SET_SWAP_REBOOT_##lang;         \
    UI_SET_AUTO_CAS     = UI_SET_AUTO_CAS_##lang;            \
    UI_SET_CLOCK        = UI_SET_CLOCK_##lang;               \
    UI_SET_CHARGE       = UI_SET_CHARGE_##lang;              \
    UI_SET_LOCKED_OFF   = UI_SET_LOCKED_OFF_##lang;          \
    UI_SHUTDOWN_MSG     = UI_SHUTDOWN_MSG_##lang;            \
    UI_SYNC_FAIL_MSG    = UI_SYNC_FAIL_MSG_##lang;           \
    UI_RETRY_CANCEL     = UI_RETRY_CANCEL_##lang;            \
    UI_INFO_PROJECT     = UI_INFO_PROJECT_##lang;

static void UI_ApplyLang(int lang) {
    if (lang == UI_LANG_CN) {
        SET_LANG(CN)
    } else {
        SET_LANG(EN)
    }
}

void UI_SetLang(int lang) {
    config_set_language(lang);
    UI_ApplyLang(lang);
}

/* ============================================================================
 * Utility Helpers
 * ============================================================================ */

static void drainKeyFifo(void) {
    while (ll_vm_pop_key() != 0xFFFFFFFFU) {
    }
}

static uint32_t waitModalKey(void) {
    drainKeyFifo();
    for (;;) {
        SystemUICheckSuspendPoint();
        uint32_t ev = ll_vm_pop_key();
        if (ev != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U) {
                while (ll_vm_is_key_down(key) != 0U) {
                    vTaskDelay(pdMS_TO_TICKS(15));
                }
                drainKeyFifo();
                return key;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

static void refreshIndicator(void) {
    uint32_t ind = 0U;
    if (alpha == 1) ind |= INDICATE_A__Z;
    else if (alpha == 2) ind |= INDICATE_a__z;

    if (shift == 1) ind |= INDICATE_LEFT;
    else if (shift == 2) ind |= INDICATE_RIGHT;

    ll_disp_set_indicator((int)ind, -1);
}

static void getTimeStrHMS(char *s, size_t max_len) {
    uint32_t sec = ll_rtc_get_sec();
    snprintf(s, max_len, "%02lu:%02lu:%02lu",
             (unsigned long)((sec / 3600U) % 24U),
             (unsigned long)((sec / 60U) % 60U),
             (unsigned long)(sec % 60U));
}

static void getTimeStrHM(char *s, size_t max_len) {
    uint32_t sec = ll_rtc_get_sec();
    snprintf(s, max_len, "%02lu:%02lu",
             (unsigned long)((sec / 3600U) % 24U),
             (unsigned long)((sec / 60U) % 60U));
}

static void adjustClockField(int field, int delta) {
    uint32_t sec = ll_rtc_get_sec();
    uint32_t days = sec / 86400U;
    int hh = (int)((sec / 3600U) % 24U);
    int mm = (int)((sec / 60U) % 60U);
    int ss = (int)(sec % 60U);

    if (field == 0) {
        hh = (hh + delta + 24) % 24;
    } else if (field == 1) {
        mm = (mm + delta + 60) % 60;
    } else {
        ss = (ss + delta + 60) % 60;
    }

    uint32_t new_sec = days * 86400U + (uint32_t)hh * 3600U + (uint32_t)mm * 60U + (uint32_t)ss;
    ll_rtc_set_sec(new_sec);
}

static void formatHumanSize(uint32_t bytes, char *out, size_t max_len) {
    if (bytes < 1024U) {
        snprintf(out, max_len, "%luB", (unsigned long)bytes);
    } else if (bytes < 1024U * 1024U) {
        uint32_t kb = bytes / 1024U;
        if (kb < 100U) {
            uint32_t tenth = ((bytes % 1024U) * 10U) / 1024U;
            snprintf(out, max_len, "%lu.%luK", (unsigned long)kb, (unsigned long)tenth);
        } else {
            snprintf(out, max_len, "%luK", (unsigned long)kb);
        }
    } else {
        uint32_t mb = bytes / (1024U * 1024U);
        uint32_t tenth = ((bytes % (1024U * 1024U)) * 10U) / (1024U * 1024U);
        snprintf(out, max_len, "%lu.%luM", (unsigned long)mb, (unsigned long)tenth);
    }
}

static int ciStrCmp(const char *a, const char *b) {
    if (a == NULL) return (b == NULL) ? 0 : -1;
    if (b == NULL) return 1;
    while (*a != '\0' && *b != '\0') {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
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
#if FF_MAX_SS != FF_MIN_SS
        tot_sect *= (fs1->ssize / 512U);
        fre_sect *= (fs1->ssize / 512U);
#elif FF_MAX_SS != 512
        tot_sect *= (FF_MAX_SS / 512U);
        fre_sect *= (FF_MAX_SS / 512U);
#endif
        if (total != NULL) *total = (uint32_t)(tot_sect >> 1);
        if (free_kb != NULL) *free_kb = (uint32_t)(fre_sect >> 1);
    }
    return (int)res;
}

static void sysRefreshDisk(void) {
    uint32_t total = 0U, free_kb = 0U;
    if (exf_getfree((uint8_t *)"0:", &total, &free_kb) == (int)FR_OK) {
        sys_disk_total_kb = total;
        sys_disk_used_kb = (total >= free_kb) ? (total - free_kb) : 0U;
        sys_disk_valid = true;
    } else {
        sys_disk_total_kb = 0U;
        sys_disk_used_kb = 0U;
        sys_disk_valid = false;
    }
}

static void launchCalc(void) {
    config_flush_if_dirty();
    drainKeyFifo();
    int ret = RunNativeCalc(uidisp);
    drainKeyFifo();
    shift = 0;
    alpha = 0;
    refreshIndicator();
    if (ret == CALC_EXIT_SHUTDOWN) {
        performShutdown();
        return;
    }
    renderFullUI();
}

/* ============================================================================
 * Emergency OOM & Crash Screens (Zero Heap Allocations!)
 * ============================================================================ */

static void __puts_emerg(const char *s, int x0, int line, uint8_t fsize) {
    if (uidisp == NULL || s == NULL) return;
    int adv = (fsize == 16U) ? 8 : 6;
    int max_chars = (fsize == 16U) ? 26 : 36;
    for (int i = 0; i < max_chars && s[i] != '\0'; i++) {
        uidisp->draw_char_ascii(x0 + i * adv, 16 + line * 16, s[i], fsize, 255, 0);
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
    __puts_emerg("!!System Crash!!", 16, 0, 16);
    if (desc != NULL && desc[0] != '\0') {
        __puts_emerg(desc, 16, 2, 12);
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
        __puts_emerg(tbuf, 16, 3, 12);
    }
    char rbuf[32];
    fmt_hex_line(rbuf, "PC:", pc, " LR:", lr);
    __puts_emerg(rbuf, 16, 4, 12);
    __puts_emerg("[ON]+[F6] > Reboot", 16, 5, 12);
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
    __puts_emerg("!!Out of Memory!!", 24, 0, 16);
    __puts_emerg("Enable Mem Swap or use", 24, 2, 12);
    __puts_emerg("memory compression.", 24, 3, 12);
    __puts_emerg("[ON]+[F6] > Reboot", 24, 5, 12);
}

/* ============================================================================
 * Public Lifecycle Hooks
 * ============================================================================ */

void UI_Refrush(void) {
    renderFullUI();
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
    drainKeyFifo();
}

/* ============================================================================
 * Unified Chrome: Top Status Bar & Bottom Softkey Bar
 * ============================================================================ */

static const char *activeTopTitle(void) {
    switch (curPage) {
    case PAGE_APPS:  return UI_TAB_APPS;
    case PAGE_FILES:
        if (viewer_active && viewer_name[0] != '\0') return viewer_name;
        return (fm_path_buf != NULL && fm_path_buf[0] != '\0') ? fm_path_buf : "/";
    case PAGE_TERM:  return UI_TAB_TERM;
    case PAGE_SYS:   return UI_TAB_SYS;
    case PAGE_SET:   return UI_TAB_SET;
    case PAGE_INFO:  return UI_TAB_INFO;
    default:         return UI_APP_TITLE;
    }
}

static void drawTopBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    uidisp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);

    /* Right-to-left status cluster (font 8, y = 3 centered inside 0..13) */
    int rx = LCD_PIX_W - 5;

    char hm[8];
    getTimeStrHM(hm, sizeof(hm));
    int hm_w = uidisp->measure_text_px(hm, 8);
    rx -= hm_w;
    uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_WHITE, -1, hm);

    rx -= 6;
    uint32_t mv = ll_get_bat_voltage();
    char bat[12];
    if (mv < 400U) {
        snprintf(bat, sizeof(bat), "USB");
    } else {
        snprintf(bat, sizeof(bat), "%lu.%luV",
                 (unsigned long)(mv / 1000U),
                 (unsigned long)((mv % 1000U) / 100U));
    }
    int bat_w = uidisp->measure_text_px(bat, 8);
    rx -= bat_w;
    uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_PILL_BG, -1, bat);

    if (MemorySwapEnable) {
        rx -= 5;
        int swp_w = uidisp->measure_text_px("SWP", 8);
        rx -= swp_w;
        uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_BORDER, -1, "SWP");
    }

    char ps = config_get_power_save();
    if (ps == 'S' || ps == 'L') {
        rx -= 5;
        char ps_s[2] = { ps, '\0' };
        rx -= 6;
        uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_WHITE, -1, ps_s);
    }

    /* Left title clipped cleanly before status cluster (y=0 aligns 12px font with 8px status) */
    int max_title_w = rx - 10;
    if (max_title_w > 16) {
        uidisp->draw_text_clipped(5, UI_TOPBAR_Y, max_title_w, 12, UI_COL_WHITE, -1, activeTopTitle());
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

static void drawSoftkeyBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *labels[UI_SOFTKEY_COUNT];
    int active_idx = -1;

    if (curPage == PAGE_FILES && viewer_active) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[3] = "";
        labels[4] = "";
        labels[5] = UI_SK_BACK;
        active_idx = -1;
    } else if (curPage == PAGE_SET && clock_edit_mode) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[4] = "";
        labels[5] = UI_SK_DONE;
        active_idx = 5;
    } else {
        labels[0] = UI_TAB_APPS;
        labels[1] = UI_TAB_FILES;
        labels[2] = UI_TAB_TERM;
        labels[3] = UI_TAB_SYS;
        labels[4] = UI_TAB_SET;
        labels[5] = UI_TAB_INFO;
        active_idx = curPage;
    }

    uidisp->beginFrame();
    uidisp->setClip(0, UI_SOFTKEY_Y, LCD_PIX_W - 1, LCD_PIX_H - 1);
    uidisp->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);

    for (int i = 0; i < UI_SOFTKEY_COUNT; i++) {
        int x0 = (i * LCD_PIX_W) / UI_SOFTKEY_COUNT;
        int x1 = ((i + 1) * LCD_PIX_W) / UI_SOFTKEY_COUNT - 1;
        int w = x1 - x0 + 1;
        bool is_active = (i == active_idx);

        if (is_active) {
            uidisp->draw_box((uint32_t)x0, UI_SOFTKEY_Y, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_INK);
        } else {
            uidisp->draw_box((uint32_t)x0, UI_SOFTKEY_Y + 1, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_SURFACE);
            if (i + 1 < UI_SOFTKEY_COUNT && (i + 1) != active_idx) {
                uidisp->draw_vline(x1, UI_SOFTKEY_Y + 2, LCD_PIX_H - 2, UI_COL_BORDER);
            }
        }

        if (labels[i] != NULL && labels[i][0] != '\0') {
            uint8_t fg = is_active ? UI_COL_WHITE : UI_COL_TEXT;
            uidisp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 1, w - 2, 12, fg, -1, labels[i]);
        }
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

/* ============================================================================
 * Page 0: Apps (Modern Home Launcher)
 * ============================================================================ */

static void drawMicroIcon(int cx, int cy, int tile_idx, uint8_t col) {
    /* Draw crisp 14x11 vector icon centered around (cx, cy) */
    int x = cx - 7;
    int y = cy - 5;
    switch (tile_idx) {
    case 1: /* Folder (Files) */
        uidisp->draw_rect(x, y, 6, 3, col, col);
        uidisp->draw_round_rect(x, y + 2, 14, 9, col, -1);
        break;
    case 2: /* Terminal >_ (Term) */
        uidisp->draw_round_rect(x, y, 14, 11, col, -1);
        uidisp->draw_point((uint32_t)(x + 3), (uint32_t)(y + 3), col);
        uidisp->draw_point((uint32_t)(x + 4), (uint32_t)(y + 4), col);
        uidisp->draw_point((uint32_t)(x + 5), (uint32_t)(y + 5), col);
        uidisp->draw_point((uint32_t)(x + 4), (uint32_t)(y + 6), col);
        uidisp->draw_point((uint32_t)(x + 3), (uint32_t)(y + 7), col);
        uidisp->draw_hline(x + 7, x + 10, y + 7, col);
        break;
    case 3: /* System bar-chart (Sys) */
        uidisp->draw_round_rect(x, y, 14, 11, col, -1);
        uidisp->draw_rect(x + 2, y + 5, 2, 4, -1, col);
        uidisp->draw_rect(x + 6, y + 3, 2, 6, -1, col);
        uidisp->draw_rect(x + 10, y + 2, 2, 7, -1, col);
        break;
    case 4: /* Settings sliders (Set) */
        uidisp->draw_hline(x, x + 13, y + 3, col);
        uidisp->draw_rect(x + 3, y + 1, 3, 5, -1, col);
        uidisp->draw_hline(x, x + 13, y + 8, col);
        uidisp->draw_rect(x + 8, y + 6, 3, 5, -1, col);
        break;
    default:
        break;
    }
}

static void drawCalcHeroGraphic(int x, int y, int w, int h) {
    /* Clean modern grayscale mini-graph + f(x) emblem */
    uidisp->draw_round_rect(x, y, w, h, UI_COL_BORDER, UI_COL_SURFACE);
    int cx = x + w / 2;
    int cy = y + h / 2 + 2;
    /* Subtle coordinate axes */
    uidisp->draw_hline(x + 6, x + w - 7, cy, UI_COL_BORDER);
    uidisp->draw_vline(cx, y + 6, y + h - 5, UI_COL_BORDER);

    /* Crisp precomputed sine-wave path across 68 px (no libm needed) */
    static const int8_t wave_dy[17] = {
        0, -5, -10, -13, -14, -13, -10, -5, 0,
        5, 10, 13, 14, 13, 10, 5, 0
    };
    int x_start = x + 10;
    int step = 4;
    for (int i = 0; i < 16; i++) {
        int px0 = x_start + i * step;
        int py0 = cy + wave_dy[i];
        int px1 = x_start + (i + 1) * step;
        int py1 = cy + wave_dy[i + 1];
        uidisp->draw_line((uint32_t)px0, (uint32_t)py0, (uint32_t)px1, (uint32_t)py1, UI_COL_INK);
        uidisp->draw_line((uint32_t)px0, (uint32_t)(py0 + 1), (uint32_t)px1, (uint32_t)(py1 + 1), UI_COL_INK);
    }

    /* Ringed trace dot near first peak */
    int tx = x_start + 4 * step;
    int ty = cy + wave_dy[4];
    uidisp->draw_round_rect(tx - 2, ty - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
    uidisp->draw_point((uint32_t)tx, (uint32_t)ty, UI_COL_INK);

    /* Corner label "f(x)" */
    uidisp->draw_text_raw(x + 5, y + 3, 8, UI_COL_MUTED, -1, "f(x)");
}

static void drawPageApps(void) {
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    /* Left Hero Card: Native Modern Calc — x=6..125 (w=120), y=20..104 (h=85) */
    const int hx = 6, hy = 20, hw = 120, hh = 85;
    bool hero_focus = (home_sel == 0);
    if (hero_focus) {
        uidisp->draw_round_rect(hx, hy, hw, hh, UI_COL_INK, UI_COL_WHITE);
        uidisp->draw_rect(hx + 1, hy + 1, hw - 2, hh - 2, UI_COL_INK, -1);
    } else {
        uidisp->draw_round_rect(hx, hy, hw, hh, UI_COL_BORDER, UI_COL_WHITE);
    }

    /* Modern vector function-curve emblem */
    drawCalcHeroGraphic(hx + 17, hy + 6, 86, 42);

    /* Title & Subtitle */
    uidisp->draw_text_centered(hx + 4, hy + 48, hw - 8, 12, UI_COL_INK, -1, "Calc");
    uidisp->draw_text_centered(hx + 4, hy + 62, hw - 8, 8, UI_COL_MUTED, -1, UI_APPS_SUB_CAS);

    /* [ENTER] pill */
    const int px = hx + (hw - 56) / 2;
    const int py = hy + 72;
    if (hero_focus) {
        uidisp->draw_round_rect(px, py, 56, 11, UI_COL_INK, UI_COL_INK);
        uidisp->draw_text_centered(px, py + 2, 56, 8, UI_COL_WHITE, -1, "[ENTER]");
    } else {
        uidisp->draw_round_rect(px, py, 56, 11, UI_COL_BORDER, UI_COL_PILL_BG);
        uidisp->draw_text_centered(px, py + 2, 56, 8, UI_COL_MUTED, -1, "[ENTER]");
    }

    /* Right 2x2 Quick Tiles (uniform 6px gutters): Files, Term, Sys, Set */
    const char *tile_labels[4] = { UI_TAB_FILES, UI_TAB_TERM, UI_TAB_SYS, UI_TAB_SET };
    const int tx_col[2] = { 132, 194 };
    const int ty_row[2] = { 20, 65 };
    const int tw = 56, th = 40;

    for (int t = 0; t < 4; t++) {
        int tx = tx_col[t & 1];
        int ty = ty_row[t >> 1];
        bool focused = (home_sel == t + 1);
        uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;

        if (focused) {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_INK, UI_COL_INK);
        } else {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_BORDER, UI_COL_SURFACE);
        }

        drawMicroIcon(tx + tw / 2, ty + 13, t + 1, fg);
        uidisp->setClip(tx + 2, ty + 20, tx + tw - 3, ty + th - 2);
        uidisp->draw_text_centered(tx + 2, ty + 21, tw - 4, 12, fg, -1, tile_labels[t]);
        uidisp->resetClip();
    }

    uidisp->endFrame();
}

/* ============================================================================
 * Page 1: File Manager + Built-in Text Viewer
 * ============================================================================ */

static void freeDirEntries(void) {
    if (fm_entries != NULL) {
        free(fm_entries);
        fm_entries = NULL;
    }
    if (fm_name_arena != NULL) {
        free(fm_name_arena);
        fm_name_arena = NULL;
    }
    fm_count = 0U;
    fm_sel = 0U;
    fm_scroll = 0U;
}

static void closeFileViewer(void) {
    viewer_active = false;
    viewer_open_err = false;
    if (viewer_buf != NULL) {
        vPortFree(viewer_buf);
        viewer_buf = NULL;
    }
    if (viewer_line_ofs != NULL) {
        vPortFree(viewer_line_ofs);
        viewer_line_ofs = NULL;
    }
    viewer_len = 0U;
    viewer_file_size = 0U;
    viewer_line_count = 0U;
    viewer_top = 0U;
    viewer_name[0] = '\0';
}

static void freeFileManager(void) {
    closeFileViewer();
    freeDirEntries();
    if (fm_path_buf != NULL) {
        vPortFree(fm_path_buf);
        fm_path_buf = NULL;
    }
    struct PathNode *cur = fm_path_head;
    while (cur != NULL) {
        struct PathNode *nxt = cur->next;
        vPortFree(cur->seg);
        vPortFree(cur);
        cur = nxt;
    }
    fm_path_head = NULL;
    fm_path_tail = NULL;
}

static void buildCurrentPath(char *out, size_t max_len) {
    if (out == NULL || max_len == 0U) return;
    out[0] = '\0';
    size_t pos = 0U;
    struct PathNode *cur = fm_path_head;
    while (cur != NULL && cur->seg != NULL) {
        size_t slen = strlen(cur->seg);
        if (pos + slen >= max_len) {
            slen = (max_len - 1U) - pos;
        }
        memcpy(out + pos, cur->seg, slen);
        pos += slen;
        out[pos] = '\0';
        cur = cur->next;
    }
    if (pos == 0U && max_len >= 2U) {
        out[0] = '/';
        out[1] = '\0';
    }
}

static void sortDirEntries(void) {
    /* Insertion sort: directories first, then case-insensitive alphabetical */
    for (uint32_t i = 1U; i < fm_count; i++) {
        FmEntry key = fm_entries[i];
        uint32_t j = i;
        while (j > 0U) {
            const FmEntry &prev = fm_entries[j - 1U];
            bool swap_needed = false;
            if (key.is_dir != prev.is_dir) {
                swap_needed = key.is_dir; /* dirs come before files */
            } else if (ciStrCmp(key.name, prev.name) < 0) {
                swap_needed = true;
            }
            if (!swap_needed) break;
            fm_entries[j] = fm_entries[j - 1U];
            j--;
        }
        fm_entries[j] = key;
    }
}

static bool refreshDir(void) {
    freeDirEntries();
    if (fm_path_buf == NULL || !SystemFSIsMounted()) {
        return false;
    }

    DIR *dir = (DIR *)malloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)malloc(sizeof(FILINFO));
    fm_entries = (FmEntry *)malloc(FM_MAX_ENTRIES * sizeof(FmEntry));
    fm_name_arena = (char *)malloc(FM_NAME_ARENA_BYTES);
    if (dir == NULL || fno == NULL || fm_entries == NULL || fm_name_arena == NULL) {
        free(fno);
        free(dir);
        freeDirEntries();
        return false;
    }

    /* Single-pass directory scan with contiguous name arena (zero fragmentation, non-fatal OOM) */
    uint32_t filled = 0U;
    size_t arena_pos = 0U;
    if (f_opendir(dir, fm_path_buf) != FR_OK) {
        free(fno);
        free(dir);
        freeDirEntries();
        return false;
    }
    while (filled < FM_MAX_ENTRIES) {
        if (f_readdir(dir, fno) != FR_OK || fno->fname[0] == '\0') {
            break;
        }
        size_t nlen = strlen(fno->fname);
        if (arena_pos + nlen + 1U > FM_NAME_ARENA_BYTES) {
            break;
        }
        char *nm = fm_name_arena + arena_pos;
        memcpy(nm, fno->fname, nlen + 1U);
        arena_pos += nlen + 1U;
        fm_entries[filled].name = nm;
        fm_entries[filled].size = (uint32_t)fno->fsize;
        fm_entries[filled].is_dir = ((fno->fattrib & AM_DIR) != 0U);
        filled++;
    }
    (void)f_closedir(dir);

    free(fno);
    free(dir);

    fm_count = filled;
    sortDirEntries();
    return true;
}

static bool openFileManager(void) {
    freeFileManager();

    fm_path_buf = (char *)pvPortMalloc(FM_PATH_MAX);
    struct PathNode *root = (struct PathNode *)pvPortMalloc(sizeof(struct PathNode));
    char *rseg = (char *)pvPortMalloc(2U);
    if (fm_path_buf == NULL || root == NULL || rseg == NULL) {
        vPortFree(rseg);
        vPortFree(root);
        freeFileManager();
        return false;
    }

    rseg[0] = '/';
    rseg[1] = '\0';
    root->seg = rseg;
    root->prev = NULL;
    root->next = NULL;
    fm_path_head = root;
    fm_path_tail = root;
    buildCurrentPath(fm_path_buf, FM_PATH_MAX);

    if (SystemFSIsMounted()) {
        (void)refreshDir();
    }
    return true;
}

static uint32_t viewerVisibleLines(void) {
    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    uint32_t line_h = viewer_has_gbk ? 16U : 8U;
    uint32_t avail_h = truncated ? (UI_CONTENT_H - 14U) : (UI_CONTENT_H - 6U);
    uint32_t vis = avail_h / line_h;
    return (vis > 0U) ? vis : 1U;
}

static uint32_t viewerAdvanceLine(uint32_t pos) {
    const uint32_t max_px = (uint32_t)(LCD_PIX_W - 12);
    uint32_t px = 0U;
    while (pos < viewer_len) {
        unsigned char ch = (unsigned char)viewer_buf[pos];
        if (ch == '\r') {
            pos++;
            if (pos < viewer_len && viewer_buf[pos] == '\n') {
                pos++;
            }
            break;
        }
        if (ch == '\n') {
            pos++;
            break;
        }
        if (viewer_has_gbk && ch >= 0xA1U && ch <= 0xFEU && pos + 1U < viewer_len) {
            unsigned char lo = (unsigned char)viewer_buf[pos + 1U];
            if (lo >= 0xA1U && lo <= 0xFEU) {
                if (px > 0U && px + 16U > max_px) {
                    break;
                }
                pos += 2U;
                px += 16U;
                continue;
            }
        }
        if (px > 0U && px + 6U > max_px) {
            break;
        }
        pos++;
        px += 6U;
    }
    return pos;
}

static void viewerBuildLineIndex(void) {
    if (viewer_line_ofs != NULL) {
        vPortFree(viewer_line_ofs);
        viewer_line_ofs = NULL;
    }
    viewer_line_count = 0U;
    if (viewer_buf == NULL || viewer_len == 0U) {
        return;
    }

    /* Pass 1: count wrapped lines */
    uint32_t lines = 0U;
    uint32_t pos = 0U;
    while (pos < viewer_len) {
        lines++;
        pos = viewerAdvanceLine(pos);
    }

    viewer_line_ofs = (uint16_t *)pvPortMalloc((lines + 1U) * sizeof(uint16_t));
    if (viewer_line_ofs == NULL) {
        return;
    }

    /* Pass 2: record exact line start offsets */
    uint32_t idx = 0U;
    pos = 0U;
    while (pos < viewer_len && idx < lines) {
        viewer_line_ofs[idx++] = (uint16_t)pos;
        pos = viewerAdvanceLine(pos);
    }
    viewer_line_ofs[idx] = (uint16_t)viewer_len;
    viewer_line_count = idx;
}

static void openFileViewer(const char *full_path, const char *display_name) {
    closeFileViewer();
    viewer_active = true;
    viewer_top = 0U;

    if (display_name != NULL) {
        strncpy(viewer_name, display_name, sizeof(viewer_name) - 1U);
        viewer_name[sizeof(viewer_name) - 1U] = '\0';
    }

    FIL *fp = (FIL *)pvPortMalloc(sizeof(FIL));
    if (fp == NULL || full_path == NULL) {
        vPortFree(fp);
        viewer_open_err = true;
        return;
    }

    if (f_open(fp, full_path, FA_READ) != FR_OK) {
        vPortFree(fp);
        viewer_open_err = true;
        return;
    }

    viewer_file_size = (uint32_t)f_size(fp);
    uint32_t to_read = (viewer_file_size > VIEWER_MAX_BYTES) ? VIEWER_MAX_BYTES : viewer_file_size;

    if (to_read > 0U) {
        viewer_buf = (char *)pvPortMalloc(to_read + 1U);
        if (viewer_buf == NULL) {
            (void)f_close(fp);
            vPortFree(fp);
            viewer_open_err = true;
            return;
        }
        UINT br = 0U;
        FRESULT fr = f_read(fp, viewer_buf, to_read, &br);
        (void)f_close(fp);
        vPortFree(fp);
        if (fr != FR_OK) {
            vPortFree(viewer_buf);
            viewer_buf = NULL;
            viewer_open_err = true;
            return;
        }
        viewer_len = (uint32_t)br;
        viewer_buf[viewer_len] = '\0';
        viewer_has_gbk = false;
        for (uint32_t i = 0U; i + 1U < viewer_len; i++) {
            unsigned char b0 = (unsigned char)viewer_buf[i];
            unsigned char b1 = (unsigned char)viewer_buf[i + 1U];
            if (b0 >= 0xA1U && b0 <= 0xFEU && b1 >= 0xA1U && b1 <= 0xFEU) {
                viewer_has_gbk = true;
                break;
            }
        }
        viewerBuildLineIndex();
    } else {
        (void)f_close(fp);
        vPortFree(fp);
        viewer_len = 0U;
        viewer_has_gbk = false;
        viewer_line_count = 0U;
    }
}

static void drawPageViewer(void) {
    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    if (viewer_open_err) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_VIEWER_ERR);
        uidisp->endFrame();
        return;
    }
    if (viewer_line_count == 0U || viewer_buf == NULL || viewer_line_ofs == NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_VIEWER_EMPTY);
        uidisp->endFrame();
        return;
    }

    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    uint32_t line_h = viewer_has_gbk ? 16U : 8U;
    uint32_t vis_lines = viewerVisibleLines();

    const int start_y = UI_CONTENT_Y + 3;
    for (uint32_t r = 0U; r < vis_lines; r++) {
        uint32_t li = viewer_top + r;
        if (li >= viewer_line_count) break;
        uint32_t ofs = viewer_line_ofs[li];
        uint32_t end = viewer_line_ofs[li + 1U];
        if (end > viewer_len) end = viewer_len;

        int x = 4;
        int y = start_y + (int)(r * line_h);
        int max_x = LCD_PIX_W - 8;
        for (uint32_t p = ofs; p < end && x < max_x; p++) {
            unsigned char ch = (unsigned char)viewer_buf[p];
            if (ch == '\r' || ch == '\n') break;
            if (viewer_has_gbk && ch >= 0xA1U && ch <= 0xFEU && p + 1U < end) {
                unsigned char lo = (unsigned char)viewer_buf[p + 1U];
                if (lo >= 0xA1U && lo <= 0xFEU) {
                    if (x + 16 > max_x) break;
                    uidisp->draw_char_GBK16(x, y, (uint16_t)((ch << 8) | lo), UI_COL_TEXT, -1);
                    x += 16;
                    p++;
                    continue;
                }
            }
            if (ch == '\t') {
                ch = ' ';
            } else if (ch < 0x20U || ch > 0x7EU) {
                ch = '.';
            }
            uidisp->draw_char_ascii(x, viewer_has_gbk ? (y + 4) : y, (char)ch, 8, UI_COL_TEXT, -1);
            x += 6;
        }
    }

    if (truncated) {
        char tbuf[48];
        char fsz[16];
        formatHumanSize(viewer_file_size, fsz, sizeof(fsz));
        snprintf(tbuf, sizeof(tbuf), "[Preview: first 4K of %s]", fsz);
        uidisp->draw_box(0, UI_CONTENT_Y + UI_CONTENT_H - 11, LCD_PIX_W - 7, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_SURFACE);
        uidisp->draw_text_centered(2, UI_CONTENT_Y + UI_CONTENT_H - 10, LCD_PIX_W - 10, 8, UI_COL_MUTED, -1, tbuf);
    }

    if (viewer_line_count > vis_lines) {
        uidisp->draw_scrollbar(LCD_PIX_W - 5, UI_CONTENT_Y + 4, UI_CONTENT_H - 8,
                               viewer_line_count, vis_lines, viewer_top);
    }

    uidisp->endFrame();
}

static void drawPageFiles(void) {
    if (viewer_active) {
        drawPageViewer();
        return;
    }

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    /* Compact breadcrumb bar: y = 14..28 (height 15px) */
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 13, -1, UI_COL_SURFACE);
    uidisp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + 14, UI_COL_BORDER);

    char count_buf[24];
    snprintf(count_buf, sizeof(count_buf), "%lu %s", (unsigned long)fm_count, UI_FILES_ITEMS);
    int cw = uidisp->measure_text_px(count_buf, 8);
    uidisp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 13);
    uidisp->draw_text_raw(LCD_PIX_W - 5 - cw, UI_CONTENT_Y + 3, 8, UI_COL_MUTED, -1, count_buf);
    const char *path_disp = (fm_path_buf != NULL) ? fm_path_buf : "/";
    int max_path_w = LCD_PIX_W - 14 - cw;
    if (max_path_w > 24) {
        uidisp->draw_text_clipped(5, UI_CONTENT_Y + 3, max_path_w, 8, UI_COL_TEXT, -1, path_disp);
    }
    uidisp->resetClip();

    if (!SystemFSIsMounted()) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 50, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_FILES_NO_FS);
        uidisp->endFrame();
        return;
    }

    if (fm_count == 0U || fm_entries == NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 50, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_FILES_EMPTY);
        uidisp->endFrame();
        return;
    }

    bool has_sb = (fm_count > FM_VISIBLE_ROWS);
    int row_right = has_sb ? (LCD_PIX_W - 8) : (LCD_PIX_W - 2);
    const int list_y0 = UI_CONTENT_Y + 15; /* y = 29 */

    for (uint32_t r = 0U; r < FM_VISIBLE_ROWS; r++) {
        uint32_t idx = fm_scroll + r;
        if (idx >= fm_count) break;
        int ry = list_y0 + (int)(r * 16U);
        bool selected = (idx == fm_sel);

        if (selected) {
            uidisp->draw_round_rect(2, ry, row_right - 2, 15, UI_COL_INK, UI_COL_FOCUS_BG);
        } else {
            uint8_t bg = (r & 1U) ? UI_COL_ALT_ROW : UI_COL_WHITE;
            uidisp->draw_box(0, (uint32_t)ry, (uint32_t)row_right, (uint32_t)(ry + 15), -1, bg);
        }

        uint8_t fg = selected ? UI_COL_WHITE : UI_COL_TEXT;
        uint8_t muted = selected ? UI_COL_PILL_BG : UI_COL_MUTED;

        const FmEntry &e = fm_entries[idx];
        if (e.is_dir) {
            uidisp->draw_text_raw(6, ry + 4, 8, muted, -1, "[D]");
        }

        int name_right = row_right - 5;
        if (!e.is_dir) {
            char sz_buf[16];
            formatHumanSize(e.size, sz_buf, sizeof(sz_buf));
            int sw = uidisp->measure_text_px(sz_buf, 8);
            uidisp->draw_text_raw(row_right - 5 - sw, ry + 4, 8, muted, -1, sz_buf);
            name_right = row_right - 10 - sw;
        }

        int name_x = 26;
        int max_nw = name_right - name_x;
        if (max_nw > 12 && e.name != NULL) {
            uidisp->setClip(name_x, ry, name_right, ry + 15);
            uidisp->draw_text_clipped(name_x, ry + 1, max_nw, 12, fg, -1, e.name);
            uidisp->resetClip();
        }
    }

    if (has_sb) {
        uidisp->draw_scrollbar(LCD_PIX_W - 5, list_y0 + 1, 78, fm_count, FM_VISIBLE_ROWS, fm_scroll);
    }

    uidisp->endFrame();
}

static void fmEnsureVisible(void) {
    if (fm_count == 0U) {
        fm_sel = 0U;
        fm_scroll = 0U;
        return;
    }
    if (fm_sel >= fm_count) {
        fm_sel = fm_count - 1U;
    }
    if (fm_sel < fm_scroll) {
        fm_scroll = fm_sel;
    } else if (fm_sel >= fm_scroll + FM_VISIBLE_ROWS) {
        fm_scroll = fm_sel - FM_VISIBLE_ROWS + 1U;
    }
    if (fm_count > FM_VISIBLE_ROWS) {
        uint32_t max_sc = fm_count - FM_VISIBLE_ROWS;
        if (fm_scroll > max_sc) fm_scroll = max_sc;
    } else {
        fm_scroll = 0U;
    }
}

static bool fmGoParent(void) {
    if (fm_path_tail == NULL || fm_path_tail->prev == NULL || fm_path_buf == NULL) {
        return false;
    }
    struct PathNode *old_tail = fm_path_tail;
    fm_path_tail = old_tail->prev;
    fm_path_tail->next = NULL;
    vPortFree(old_tail->seg);
    vPortFree(old_tail);

    buildCurrentPath(fm_path_buf, FM_PATH_MAX);
    (void)refreshDir();
    return true;
}

static void fmActivateSelected(void) {
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &e = fm_entries[fm_sel];
    if (e.name == NULL) return;

    if (e.is_dir) {
        struct PathNode *node = (struct PathNode *)pvPortMalloc(sizeof(struct PathNode));
        size_t nlen = strlen(e.name);
        char *seg = (node != NULL) ? (char *)pvPortMalloc(nlen + 2U) : NULL;
        if (node != NULL && seg != NULL) {
            memcpy(seg, e.name, nlen);
            seg[nlen] = '/';
            seg[nlen + 1U] = '\0';
            node->seg = seg;
            node->prev = fm_path_tail;
            node->next = NULL;
            if (fm_path_tail != NULL) {
                fm_path_tail->next = node;
            }
            fm_path_tail = node;
            buildCurrentPath(fm_path_buf, FM_PATH_MAX);
            (void)refreshDir();
            renderFullUI();
        } else {
            vPortFree(seg);
            vPortFree(node);
        }
    } else {
        size_t plen = strlen(fm_path_buf);
        size_t nlen = strlen(e.name);
        if (plen + nlen < FM_PATH_MAX) {
            memcpy(fm_path_buf + plen, e.name, nlen + 1U);
            openFileViewer(fm_path_buf, e.name);
            buildCurrentPath(fm_path_buf, FM_PATH_MAX);
            renderFullUI();
        }
    }
}

static void fmDeleteSelected(void) {
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &e = fm_entries[fm_sel];
    if (e.name == NULL || e.name[0] == '\0' || strcmp(e.name, ".") == 0 || strcmp(e.name, "..") == 0) {
        return;
    }

    const char *title = e.is_dir ? UI_DEL_DIR_TITLE : UI_DEL_FILE_TITLE;
    UI_Modal::drawCard(uidisp, title, e.name, UI_DEL_CONFIRM_HINT);
    uint32_t k = waitModalKey();
    if (k == KEY_ENTER) {
        UI_Modal::drawCard(uidisp, title, UI_WAIT_TEXT, NULL);
        size_t plen = strlen(fm_path_buf);
        size_t nlen = strlen(e.name);
        if (plen + nlen < FM_PATH_MAX) {
            memcpy(fm_path_buf + plen, e.name, nlen + 1U);
            /* Ensure we never pass bare "/" to FS_DeleteFolderOrFile */
            if (strcmp(fm_path_buf, "/") != 0) {
                (void)FS_DeleteFolderOrFile(fm_path_buf);
                sys_disk_valid = false;
            }
        }
        buildCurrentPath(fm_path_buf, FM_PATH_MAX);
        uint32_t old_sel = fm_sel;
        (void)refreshDir();
        if (fm_count > 0U) {
            fm_sel = (old_sel < fm_count) ? old_sel : (fm_count - 1U);
            fmEnsureVisible();
        }
    }
    renderFullUI();
}

/* ============================================================================
 * Page 2: Term (Working Interactive Console)
 * ============================================================================ */

static void normalizeTermPath(const char *arg, char *out, size_t max_len) {
    if (out == NULL || max_len < 2U) return;
    if (arg == NULL || arg[0] == '\0') {
        out[0] = '/';
        out[1] = '\0';
        return;
    }
    size_t pos = 0U;
    if (arg[0] != '/') {
        out[pos++] = '/';
    }
    size_t alen = strlen(arg);
    if (pos + alen >= max_len) {
        alen = (max_len - 1U) - pos;
    }
    memcpy(out + pos, arg, alen);
    pos += alen;
    /* Strip trailing slashes except root "/" */
    while (pos > 1U && out[pos - 1U] == '/') {
        pos--;
    }
    out[pos] = '\0';
}

static void termExecCommand(SimpShell *sh, const char *cmdline) {
    if (sh == NULL || cmdline == NULL) return;

    /* Trim leading spaces */
    while (*cmdline == ' ' || *cmdline == '\t') cmdline++;
    if (*cmdline == '\0') return;

    /* Record into 4-entry terminal history (deduplicated against most recent) */
    if (term_hist_count == 0 || strcmp(term_hist[term_hist_count - 1], cmdline) != 0) {
        if (term_hist_count >= TERM_HIST_MAX) {
            memmove(&term_hist[0], &term_hist[1], (TERM_HIST_MAX - 1) * sizeof(term_hist[0]));
            term_hist_count = TERM_HIST_MAX - 1;
        }
        strncpy(term_hist[term_hist_count], cmdline, sizeof(term_hist[0]) - 1U);
        term_hist[term_hist_count][sizeof(term_hist[0]) - 1U] = '\0';
        term_hist_count++;
    }
    term_hist_pos = -1;

    char cmd[24];
    size_t clen = 0U;
    while (cmdline[clen] != '\0' && cmdline[clen] != ' ' && cmdline[clen] != '\t' && clen + 1U < sizeof(cmd)) {
        cmd[clen] = cmdline[clen];
        clen++;
    }
    cmd[clen] = '\0';

    const char *arg = cmdline + clen;
    while (*arg == ' ' || *arg == '\t') arg++;
    /* Copy trimmed argument without trailing spaces */
    char argbuf[64];
    size_t alen = strlen(arg);
    while (alen > 0U && (arg[alen - 1U] == ' ' || arg[alen - 1U] == '\t')) alen--;
    if (alen >= sizeof(argbuf)) alen = sizeof(argbuf) - 1U;
    memcpy(argbuf, arg, alen);
    argbuf[alen] = '\0';

    if (strcmp(cmd, "off") == 0) {
        sh->puts("Syncing & powering off...\n");
        performShutdown();
        return;
    }
    if (strcmp(cmd, "reboot") == 0) {
        sh->puts("Syncing & rebooting...\n");
        config_flush_if_dirty();
        (void)ll_flash_sync();
        vTaskDelay(pdMS_TO_TICKS(150));
        ll_power_reset();
        return;
    }

    if (uidisp != NULL) uidisp->beginFrame();

    if (strcmp(cmd, "help") == 0) {
        sh->puts("help clear ver free sys ps df\n"
                 "ls [dir]  cat <file>  rm <path>\n"
                 "sync  reboot  off\n");
    } else if (strcmp(cmd, "ps") == 0) {
        SystemPrintStats();
        sh->printf("Tasks: %lu (stats -> UART)\n", (unsigned long)uxTaskGetNumberOfTasks());
    } else if (strcmp(cmd, "clear") == 0) {
        sh->clear();
    } else if (strcmp(cmd, "ver") == 0) {
        sh->printf("ExistOS %s\n%s\n", BUILD_STAMP, _TIMEZ_);
    } else if (strcmp(cmd, "free") == 0) {
        uint32_t zfree_b = 0U, ztot_b = 0U;
        (void)ll_mem_phy_info(&zfree_b, &ztot_b);
        uint32_t ztot_kb = ztot_b / 1024U;
        uint32_t zfree_kb = zfree_b / 1024U;
        uint32_t zused_kb = (ztot_kb >= zfree_kb) ? (ztot_kb - zfree_kb) : 0U;
        float cr = ll_mem_comprate();
        sh->printf("RAM:  %lu/%lu KB\n",
                   (unsigned long)(getHeapAllocateSize() / 1024U),
                   (unsigned long)(TotalAllocatableSize / 1024U));
        sh->printf("ZRAM: %lu/%lu KB (%.2f)\n",
                   (unsigned long)zused_kb, (unsigned long)ztot_kb, (double)cr);
        sh->printf("Heap: %luK+%luK swap:%s\n",
                   (unsigned long)(getOnChipHeapAllocated() / 1024U),
                   (unsigned long)(getSwapMemHeapAllocated() / 1024U),
                   MemorySwapEnable ? "on" : "off");
    } else if (strcmp(cmd, "sys") == 0) {
        uint32_t mv = ll_get_bat_voltage();
        char ps = config_get_power_save();
        const char *ps_str = (ps == 'S') ? "Save" : ((ps == 'L') ? "Low" : "Off");
        char hms[12];
        getTimeStrHMS(hms, sizeof(hms));
        sh->printf("CPU: %lu MHz  Temp: %ld C\n",
                   (unsigned long)ll_get_cur_freq(),
                   (long)(int32_t)ll_get_core_temp());
        if (mv < 400U) {
            sh->printf("Batt: USB  Pwr: %s\n", ps_str);
        } else {
            sh->printf("Batt: %lu mV  Pwr: %s\n", (unsigned long)mv, ps_str);
        }
        sh->printf("Time: %s\n", hms);
    } else if (strcmp(cmd, "df") == 0) {
        if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            uint32_t tot = 0U, fre = 0U;
            if (exf_getfree((uint8_t *)"0:", &tot, &fre) == (int)FR_OK) {
                uint32_t used = (tot >= fre) ? (tot - fre) : 0U;
                sh->printf("Used: %lu/%lu KB (%lu free)\n",
                           (unsigned long)used, (unsigned long)tot, (unsigned long)fre);
            } else {
                sh->puts("df failed\n");
            }
        }
    } else if (strcmp(cmd, "ls") == 0) {
        if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char lpath[80];
            normalizeTermPath(argbuf, lpath, sizeof(lpath));
            DIR *dir = (DIR *)pvPortMalloc(sizeof(DIR));
            FILINFO *fno = (FILINFO *)pvPortMalloc(sizeof(FILINFO));
            if (dir == NULL || fno == NULL) {
                sh->puts("OOM\n");
            } else if (f_opendir(dir, lpath) != FR_OK) {
                sh->printf("ls: cannot open %s\n", lpath);
            } else {
                uint32_t n = 0U;
                while (f_readdir(dir, fno) == FR_OK && fno->fname[0] != '\0') {
                    if (fno->fattrib & AM_DIR) {
                        sh->printf("[D] %.36s\n", fno->fname);
                    } else {
                        char sz[12];
                        formatHumanSize((uint32_t)fno->fsize, sz, sizeof(sz));
                        sh->printf("    %-28.28s %7s\n", fno->fname, sz);
                    }
                    n++;
                    if (n >= 64U) {
                        sh->puts("... (truncated)\n");
                        break;
                    }
                }
                if (n == 0U) {
                    sh->puts("(empty)\n");
                }
                (void)f_closedir(dir);
            }
            vPortFree(fno);
            vPortFree(dir);
        }
    } else if (strcmp(cmd, "cat") == 0) {
        if (argbuf[0] == '\0') {
            sh->puts("usage: cat <path>\n");
        } else if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char fpath[80];
            normalizeTermPath(argbuf, fpath, sizeof(fpath));
            FIL *fp = (FIL *)pvPortMalloc(sizeof(FIL));
            char *buf = (char *)pvPortMalloc(513U);
            if (fp == NULL || buf == NULL) {
                sh->puts("OOM\n");
            } else if (f_open(fp, fpath, FA_READ) != FR_OK) {
                sh->printf("cat: cannot open %s\n", fpath);
            } else {
                UINT br = 0U;
                FRESULT fr = f_read(fp, buf, 512U, &br);
                uint32_t fsz = (uint32_t)f_size(fp);
                (void)f_close(fp);
                if (fr == FR_OK) {
                    for (UINT i = 0U; i < br; i++) {
                        unsigned char ch = (unsigned char)buf[i];
                        if (ch == '\t') buf[i] = ' ';
                        else if (ch != '\n' && ch != '\r' && (ch < 0x20U || ch > 0x7EU)) buf[i] = '.';
                    }
                    buf[br] = '\0';
                    sh->puts(buf);
                    if (br == 0U || buf[br - 1U] != '\n') {
                        sh->puts("\n");
                    }
                    if (fsz > 512U) {
                        sh->printf("... (%lu bytes total)\n", (unsigned long)fsz);
                    }
                } else {
                    sh->puts("cat: read error\n");
                }
            }
            vPortFree(buf);
            vPortFree(fp);
        }
    } else if (strcmp(cmd, "rm") == 0) {
        if (argbuf[0] == '\0') {
            sh->puts("usage: rm <path>\n");
        } else if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            /* FS_DeleteFolderOrFile mutates path in-place; pass full FM_PATH_MAX buffer */
            char *pbuf = (char *)pvPortMalloc(FM_PATH_MAX);
            if (pbuf == NULL) {
                sh->puts("OOM\n");
            } else {
                normalizeTermPath(argbuf, pbuf, FM_PATH_MAX);
                if (strcmp(pbuf, "/") == 0 || strcmp(pbuf, "/.") == 0 || strcmp(pbuf, "/..") == 0) {
                    sh->puts("rm: refused\n");
                } else {
                    FRESULT fr = FS_DeleteFolderOrFile(pbuf);
                    if (fr == FR_OK) {
                        sys_disk_valid = false;
                        sh->puts("OK\n");
                    } else {
                        sh->printf("rm: err %d\n", (int)fr);
                    }
                }
                vPortFree(pbuf);
            }
        }
    } else if (strcmp(cmd, "sync") == 0) {
        config_save();
        if (ll_flash_sync() == 0) {
            sh->puts("Sync OK\n");
        } else {
            sh->puts("Sync FAILED\n");
        }
    } else {
        sh->printf("Unknown: %s (try 'help')\n", cmd);
    }

    if (uidisp != NULL) uidisp->endFrame();
}

static void initConsole(void) {
    if (console == NULL) {
        console = new SimpShell(uidisp, termExecCommand);
        if (console != NULL) {
            if (uidisp != NULL) uidisp->beginFrame();
            console->puts("ExistOS Terminal\n"
                          "Type 'help' for commands.\n");
            console->prompt();
            if (uidisp != NULL) uidisp->endFrame();
        }
    }
}

/* ============================================================================
 * Page 3: Sys (Live Hardware & Memory Dashboard)
 * ============================================================================ */

static void drawMetricBlock(int y, const char *label, const char *val_str, uint32_t pct, int bar_h) {
    uidisp->setClip(0, y, LCD_PIX_W - 1, y + 15);
    uidisp->draw_text_raw(8, y + 2, 12, UI_COL_TEXT, -1, label);
    int vw = uidisp->measure_text_px(val_str, 8);
    uidisp->draw_text_raw(LCD_PIX_W - 8 - vw, y + 5, 8, UI_COL_MUTED, -1, val_str);
    uidisp->resetClip();
    uidisp->draw_progress_bar(8, y + 16, LCD_PIX_W - 16, bar_h, pct);
}

static void drawPageSys(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    /* 1. RAM (dynamic heap capacity excluding dedicated static stacks) */
    uint32_t ram_used = getHeapAllocateSize() / 1024U;
    uint32_t ram_tot = (uint32_t)(getTotalHeapCapacity() / 1024U);
    uint32_t ram_pct = (ram_tot > 0U) ? ((ram_used * 100U) / ram_tot) : 0U;
    char vbuf[36];
    snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB", (unsigned long)ram_used, (unsigned long)ram_tot);
    drawMetricBlock(16, UI_SYS_RAM, vbuf, ram_pct, 7);

    /* 2. ZRAM */
    uint32_t zfree_b = 0U, ztot_b = 0U;
    (void)ll_mem_phy_info(&zfree_b, &ztot_b);
    float cmpr = ll_mem_comprate();
    uint32_t ztot_kb = ztot_b / 1024U;
    uint32_t zfree_kb = zfree_b / 1024U;
    uint32_t zused_kb = (ztot_kb >= zfree_kb) ? (ztot_kb - zfree_kb) : 0U;
    uint32_t zpct = (ztot_kb > 0U) ? ((zused_kb * 100U) / ztot_kb) : 0U;
    snprintf(vbuf, sizeof(vbuf), "%lu/%lu KB (%.2f)",
             (unsigned long)zused_kb, (unsigned long)ztot_kb, (double)cmpr);
    drawMetricBlock(40, UI_SYS_ZRAM, vbuf, zpct, 7);

    /* 3. Disk (cached; refresh on page entry or ENTER) */
    uint32_t dpct = 0U;
    if (sys_disk_valid && sys_disk_total_kb > 0U) {
        dpct = (uint32_t)(((uint64_t)sys_disk_used_kb * 100U) / (uint64_t)sys_disk_total_kb);
        uint32_t u_mb = sys_disk_used_kb / 1024U;
        uint32_t u_dec = ((sys_disk_used_kb % 1024U) * 10U) / 1024U;
        uint32_t t_mb = sys_disk_total_kb / 1024U;
        uint32_t t_dec = ((sys_disk_total_kb % 1024U) * 10U) / 1024U;
        snprintf(vbuf, sizeof(vbuf), "%lu.%lu/%lu.%lu MB",
                 (unsigned long)u_mb, (unsigned long)u_dec,
                 (unsigned long)t_mb, (unsigned long)t_dec);
    } else {
        snprintf(vbuf, sizeof(vbuf), "N/A");
    }
    drawMetricBlock(64, UI_SYS_DISK, vbuf, dpct, 6);

    /* 4. Bottom 2-row hardware strip (y = 88..109, h = 22) */
    uidisp->draw_round_rect(6, 88, LCD_PIX_W - 12, 22, UI_COL_BORDER, UI_COL_SURFACE);

    char hw1[64];
    snprintf(hw1, sizeof(hw1), "CPU: %lu MHz | Temp: %ldC",
             (unsigned long)ll_get_cur_freq(),
             (long)(int32_t)ll_get_core_temp());
    uidisp->draw_text_clipped(12, 91, LCD_PIX_W - 24, 8, UI_COL_TEXT, -1, hw1);

    uint32_t mv = ll_get_bat_voltage();
    uint32_t onchip_k = (uint32_t)(getOnChipHeapAllocated() / 1024U);
    uint32_t swap_k = (uint32_t)(getSwapMemHeapAllocated() / 1024U);
    char hw2[64];
    if (mv < 400U) {
        snprintf(hw2, sizeof(hw2), "Batt: USB | Heap: %luK+%luK",
                 (unsigned long)onchip_k, (unsigned long)swap_k);
    } else {
        snprintf(hw2, sizeof(hw2), "Batt: %lu mV | Heap: %luK+%luK",
                 (unsigned long)mv, (unsigned long)onchip_k, (unsigned long)swap_k);
    }
    uidisp->draw_text_clipped(12, 100, LCD_PIX_W - 24, 8, UI_COL_MUTED, -1, hw2);

    uidisp->endFrame();
}

/* ============================================================================
 * Page 4: Set (Unified Scrollable Settings List)
 * ============================================================================ */

static void setEnsureVisible(void) {
    if (set_sel < 0) set_sel = 0;
    if (set_sel >= SET_ITEM_COUNT) set_sel = SET_ITEM_COUNT - 1;
    if (set_sel < set_scroll) set_scroll = set_sel;
    if (set_sel >= set_scroll + SET_VISIBLE_ROWS) set_scroll = set_sel - SET_VISIBLE_ROWS + 1;
    int max_sc = SET_ITEM_COUNT - SET_VISIBLE_ROWS;
    if (set_scroll < 0) set_scroll = 0;
    if (set_scroll > max_sc) set_scroll = max_sc;
}

static void drawPageSet(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *row_labels[SET_ITEM_COUNT] = {
        UI_SET_LANG,
        UI_SET_PWR,
        UI_SET_CONTRAST,
        UI_SET_AUTOOFF,
        UI_SET_SWAP,
        UI_SET_AUTO_CAS,
        UI_SET_CLOCK,
        UI_SET_CHARGE
    };

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    const int row_w = 244;
    const int rx_end = 4 + row_w - 6; /* right-align anchor = 242 */

    for (int r = 0; r < SET_VISIBLE_ROWS; r++) {
        int idx = set_scroll + r;
        if (idx >= SET_ITEM_COUNT) break;

        int ry = 18 + r * 18;
        bool focused = (idx == set_sel);

        if (focused) {
            uidisp->draw_round_rect(4, ry, row_w, 17, UI_COL_INK, UI_COL_FOCUS_BG);
        } else if (r + 1 < SET_VISIBLE_ROWS) {
            uidisp->draw_hline(8, 4 + row_w - 4, ry + 17, UI_COL_SURFACE);
        }

        uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;
        uint8_t muted = focused ? UI_COL_PILL_BG : UI_COL_MUTED;

        /* Left label (ry+2 centers 12px glyph in 17px row on exact centerline ry+8) */
        uidisp->setClip(8, ry, 140, ry + 16);
        uidisp->draw_text_clipped(10, ry + 2, 128, 12, fg, -1, row_labels[idx]);
        uidisp->resetClip();

        /* Right control/value */
        uidisp->setClip(126, ry, 4 + row_w - 2, ry + 16);
        switch (idx) {
        case 0: { /* Language */
            int vw = uidisp->measure_text_px(UI_SET_LANG_VAL, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, UI_SET_LANG_VAL);
            break;
        }
        case 1: { /* Power Save */
            char ps = config_get_power_save();
            const char *ps_val = (ps == 'S') ? UI_SET_PWR_SAVE :
                                 ((ps == 'L') ? UI_SET_PWR_LOW : UI_SET_PWR_OFF);
            int vw = uidisp->measure_text_px(ps_val, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, ps_val);
            break;
        }
        case 2: { /* LCD Contrast */
            char cbuf[12];
            snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)config_get_contrast());
            int vw = uidisp->measure_text_px(cbuf, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, cbuf);
            break;
        }
        case 3: { /* Auto Off */
            uint8_t mins = config_get_auto_off_min();
            char abuf[12];
            if (mins == 0U) {
                snprintf(abuf, sizeof(abuf), "%s", UI_SET_PWR_OFF);
            } else {
                snprintf(abuf, sizeof(abuf), "%um", (unsigned)mins);
            }
            int vw = uidisp->measure_text_px(abuf, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, abuf);
            break;
        }
        case 4: { /* Memory Swap */
            uidisp->draw_toggle(rx_end - 22, ry + 3, MemorySwapEnable, focused);
            bool show_reboot = false;
            if (MemorySwapEnable && !config_get_enable_mem_swap()) {
                show_reboot = true;
            } else if (swap_reboot_notice_until != 0U &&
                       (int32_t)(swap_reboot_notice_until - ll_get_time_ms()) > 0) {
                show_reboot = true;
            }
            if (show_reboot) {
                int rw = uidisp->measure_text_px(UI_SET_SWAP_REBOOT, 12);
                uidisp->draw_text_raw(rx_end - 26 - rw, ry + 2, 12, muted, -1, UI_SET_SWAP_REBOOT);
            }
            break;
        }
        case 5: { /* Auto Start: Off / Calc */
            int am = config_get_auto_start();
            const char *am_val = (am == AUTO_START_CALC) ? "Calc" : UI_SET_PWR_OFF;
            int vw = uidisp->measure_text_px(am_val, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, am_val);
            break;
        }
        case 6: { /* Clock (normal or inline edit mode) */
            uint32_t sec = ll_rtc_get_sec();
            char hh[4], mm[4], ss[4];
            snprintf(hh, sizeof(hh), "%02lu", (unsigned long)((sec / 3600U) % 24U));
            snprintf(mm, sizeof(mm), "%02lu", (unsigned long)((sec / 60U) % 60U));
            snprintf(ss, sizeof(ss), "%02lu", (unsigned long)(sec % 60U));

            const char *parts[3] = { hh, mm, ss };
            /* Total width: 3*14 (field pill) + 2*6 (colons) = 54px */
            int cx = rx_end - 54;
            for (int f = 0; f < 3; f++) {
                bool ed = (clock_edit_mode && focused && clock_edit_field == f);
                if (ed) {
                    uidisp->draw_round_rect(cx, ry + 2, 14, 13, UI_COL_WHITE, UI_COL_WHITE);
                    uidisp->draw_text_raw(cx + 1, ry + 2, 12, UI_COL_INK, -1, parts[f]);
                } else {
                    uidisp->draw_text_raw(cx + 1, ry + 2, 12, fg, -1, parts[f]);
                }
                cx += 14;
                if (f < 2) {
                    uidisp->draw_text_raw(cx, ry + 2, 12, muted, -1, ":");
                    cx += 6;
                }
            }
            break;
        }
        case 7: /* USB Charge */
#if CONFIG_ENABLE_USB_CHARGING
            uidisp->draw_toggle(rx_end - 22, ry + 3, config_get_enable_charge(), focused);
#else
        {
            if ((unsigned char)UI_SET_LOCKED_OFF[0] >= 0x80U) {
                int lw = uidisp->measure_text_px(UI_SET_LOCKED_OFF, 12);
                uidisp->draw_text_raw(rx_end - lw, ry + 2, 12, muted, -1, UI_SET_LOCKED_OFF);
            } else {
                int lw = uidisp->measure_text_px(UI_SET_LOCKED_OFF, 8);
                int pw = lw + 8;
                int px = rx_end - pw;
                if (focused) {
                    uidisp->draw_round_rect(px, ry + 2, pw, 13, UI_COL_BORDER, UI_COL_INK);
                    uidisp->draw_text_raw(px + 4, ry + 5, 8, UI_COL_BORDER, -1, UI_SET_LOCKED_OFF);
                } else {
                    uidisp->draw_round_rect(px, ry + 2, pw, 13, UI_COL_BORDER, UI_COL_SURFACE);
                    uidisp->draw_text_raw(px + 4, ry + 5, 8, UI_COL_MUTED, -1, UI_SET_LOCKED_OFF);
                }
            }
            break;
        }
#endif
        default:
            break;
        }
        uidisp->resetClip();
    }

    uidisp->draw_scrollbar(LCD_PIX_W - 5, 18, 90, SET_ITEM_COUNT, SET_VISIBLE_ROWS, (uint32_t)set_scroll);
    uidisp->endFrame();
}

/* ============================================================================
 * Page 5: Info (About & Key Reference)
 * ============================================================================ */

static void drawDeviceEmblem(int x, int y) {
    /* Crisp 28x30 minimalist vector graphing-calculator mark */
    uidisp->draw_round_rect(x, y, 28, 30, UI_COL_INK, UI_COL_INK);
    uidisp->draw_round_rect(x + 3, y + 3, 22, 11, -1, UI_COL_WHITE);
    /* Axes + clean stepped function curve inside inner LCD */
    uidisp->draw_hline(x + 5, x + 22, y + 9, UI_COL_BORDER);
    uidisp->draw_vline(x + 14, y + 4, y + 12, UI_COL_BORDER);
    uidisp->draw_line((uint32_t)(x + 5), (uint32_t)(y + 11), (uint32_t)(x + 9), (uint32_t)(y + 6), UI_COL_INK);
    uidisp->draw_line((uint32_t)(x + 9), (uint32_t)(y + 6), (uint32_t)(x + 14), (uint32_t)(y + 8), UI_COL_INK);
    uidisp->draw_line((uint32_t)(x + 14), (uint32_t)(y + 8), (uint32_t)(x + 18), (uint32_t)(y + 10), UI_COL_INK);
    uidisp->draw_line((uint32_t)(x + 18), (uint32_t)(y + 10), (uint32_t)(x + 22), (uint32_t)(y + 5), UI_COL_INK);
    /* Crisp 3x3 key grid */
    for (int kr = 0; kr < 3; kr++) {
        for (int kc = 0; kc < 3; kc++) {
            uint8_t kcol = (kr == 2 && kc == 2) ? UI_COL_WHITE : UI_COL_BORDER;
            uidisp->draw_rect(x + 4 + kc * 7, y + 16 + kr * 4, 5, 2, -1, kcol);
        }
    }
}

static void drawPowerSymbol(int cx, int cy) {
    /* Crisp 21x21 monochrome IEC power icon */
    for (int dy = -9; dy <= 9; dy++) {
        for (int dx = -9; dx <= 9; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 >= 56 && d2 <= 90 && !(dy < 0 && dx >= -3 && dx <= 3)) {
                uidisp->draw_point((uint32_t)(cx + dx), (uint32_t)(cy + dy), UI_COL_INK);
            }
        }
    }
    uidisp->draw_rect(cx - 1, cy - 9, 2, 9, -1, UI_COL_INK);
}

static void drawPageInfo(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    /* Compact header: crisp vector calculator mark + version + build time */
    drawDeviceEmblem(12, 18);
    uidisp->draw_vline(48, 19, 47, UI_COL_BORDER);

    uidisp->draw_text_raw(56, 17, 12, UI_COL_INK, -1, "ExistOS");
    uidisp->draw_text_clipped(104, 20, 146, 8, UI_COL_MUTED, -1, BUILD_STAMP);
    uidisp->draw_text_clipped(56, 30, 194, 8, UI_COL_MUTED, -1, _TIMEZ_);
    uidisp->setClip(56, 38, 250, 52);
    uidisp->draw_text_clipped(56, 40, 194, 8, UI_COL_TEXT, -1, UI_INFO_PROJECT);
    uidisp->resetClip();

    /* 2-column quick-reference shortcut card: y = 55..107 (h = 53) */
    uidisp->draw_round_rect(6, 55, LCD_PIX_W - 12, 53, UI_COL_BORDER, UI_COL_SURFACE);

    struct KeyHint {
        const char *k1;
        const char *d1;
        const char *k2;
        const char *d2;
    };
    static const KeyHint hints[4] = {
        { "HOME",    "Apps",     "VIEWS",   "Back"     },
        { "SH+ON",   "Off",      "ON++/-",  "Contrast" },
        { "ON+F5",   "Recovery", "ON+F6",   "Reboot"   },
        { "Boot F2", "USB",      "Boot F3", "EDB"      }
    };

    for (int i = 0; i < 4; i++) {
        int y = 60 + i * 11;
        uidisp->draw_text_raw(12, y, 8, UI_COL_INK, -1, hints[i].k1);
        uidisp->draw_text_raw(60, y, 8, UI_COL_MUTED, -1, hints[i].d1);
        uidisp->draw_text_raw(130, y, 8, UI_COL_INK, -1, hints[i].k2);
        uidisp->draw_text_raw(178, y, 8, UI_COL_MUTED, -1, hints[i].d2);
    }

    uidisp->endFrame();
}

/* ============================================================================
 * Master Render & Page Switching
 * ============================================================================ */

static void renderContent(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    switch (curPage) {
    case PAGE_APPS:
        drawPageApps();
        break;
    case PAGE_FILES:
        drawPageFiles();
        break;
    case PAGE_TERM:
        if (console != NULL) {
            console->refresh();
        }
        break;
    case PAGE_SYS:
        drawPageSys();
        break;
    case PAGE_SET:
        drawPageSet();
        break;
    case PAGE_INFO:
        drawPageInfo();
        break;
    default:
        break;
    }
}

static void renderFullUI(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    uidisp->beginFrame();
    drawTopBar();
    renderContent();
    drawSoftkeyBar();
    uidisp->endFrame();
}

static void switchPage(int newPage) {
    if (newPage < 0 || newPage >= PAGE_COUNT) return;

    if (curPage == PAGE_FILES && newPage != PAGE_FILES) {
        freeFileManager();
    }
    if (curPage == PAGE_SET && newPage != PAGE_SET) {
        clock_edit_mode = false;
        config_flush_if_dirty();
    }
    if (curPage == PAGE_TERM && newPage != PAGE_TERM) {
        alpha = 0;
        shift = 0;
        refreshIndicator();
    }

    curPage = newPage;

    if (curPage == PAGE_FILES) {
        (void)openFileManager();
    } else if (curPage == PAGE_TERM) {
        initConsole();
    } else if (curPage == PAGE_SYS) {
        sysRefreshDisk();
    } else if (curPage == PAGE_SET) {
        setEnsureVisible();
    }

    renderFullUI();
}

/* ============================================================================
 * Shutdown Flow with Flash Sync Retry/Error Handling
 * ============================================================================ */

static void performShutdown(void) {
    for (;;) {
        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            uidisp->clear(UI_COL_WHITE);
            uidisp->draw_round_rect(42, 26, 176, 78, -1, UI_COL_BORDER);
            uidisp->draw_round_rect(40, 24, 176, 78, UI_COL_INK, UI_COL_WHITE);
            drawPowerSymbol(128, 47);
            uidisp->draw_text_centered(46, 68, 164, 12, UI_COL_INK, -1, UI_SHUTDOWN_MSG);
            uidisp->endFrame();
        }

        printf("Trig Power Off\n");
        config_flush_if_dirty();

        if (ll_flash_sync() == 0) {
            vTaskDelay(pdMS_TO_TICKS(250));
            (void)ll_power_off();
            vTaskDelay(pdMS_TO_TICKS(300));
            (void)ll_power_off();
            return;
        }

        UI_Modal::drawCard(uidisp, "Power Off", UI_SYNC_FAIL_MSG, UI_RETRY_CANCEL);
        uint32_t k = waitModalKey();
        if (k != KEY_ENTER) {
            shift = 0;
            alpha = 0;
            refreshIndicator();
            renderFullUI();
            return;
        }
    }
}

/* ============================================================================
 * Settings Input Handler
 * ============================================================================ */

static void handleSettingsAdjust(int dir) {
    /* dir: +1 (ENTER/RIGHT), -1 (LEFT) */
    switch (set_sel) {
    case 0: { /* Language */
        int next_lang = (config_get_language() == UI_LANG_EN) ? UI_LANG_CN : UI_LANG_EN;
        UI_SetLang(next_lang);
        renderFullUI();
        break;
    }
    case 1: { /* Power Save */
        char ps = config_get_power_save();
        char next_ps = ' ';
        if (dir >= 0) {
            next_ps = (ps == ' ') ? 'S' : ((ps == 'S') ? 'L' : ' ');
        } else {
            next_ps = (ps == ' ') ? 'L' : ((ps == 'L') ? 'S' : ' ');
        }
        config_set_power_save(next_ps);
        ll_cpu_slowdown_enable((next_ps == 'S') ? 1 : ((next_ps == 'L') ? 2 : 0));
        renderFullUI();
        break;
    }
    case 2: { /* LCD Contrast (20..110 step 5, live preview) */
        int cur = (int)config_get_contrast();
        int next = cur + (dir >= 0 ? 5 : -5);
        if (next < 20) next = 20;
        if (next > 110) next = 110;
        config_set_contrast((uint8_t)next);
        ll_disp_set_contrast((uint8_t)next);
        drawPageSet();
        break;
    }
    case 3: { /* Auto Off: 0 / 5 / 10 / 15 min */
        static const uint8_t kAutoOffSteps[4] = { 0, 5, 10, 15 };
        uint8_t cur = config_get_auto_off_min();
        int idx = 0;
        for (int i = 0; i < 4; i++) {
            if (kAutoOffSteps[i] == cur) { idx = i; break; }
        }
        idx = (dir >= 0) ? ((idx + 1) & 3) : ((idx + 3) & 3);
        config_set_auto_off_min(kAutoOffSteps[idx]);
        drawPageSet();
        break;
    }
    case 4: { /* Memory Swap */
        if (!MemorySwapEnable) {
            enableMemSwap(true);
            config_set_enable_mem_swap(true);
            swap_reboot_notice_until = 0U;
        } else if (isSwapHeapActive()) {
            /* Persist disabled for next boot and inform user that reboot is required */
            config_set_enable_mem_swap(false);
            swap_reboot_notice_until = ll_get_time_ms() + 2500U;
        } else {
            enableMemSwap(false);
            config_set_enable_mem_swap(false);
            swap_reboot_notice_until = 0U;
        }
        renderFullUI();
        break;
    }
    case 5: { /* Auto Start: Off / Calc */
        int am = config_get_auto_start();
        config_set_auto_start((am == AUTO_START_CALC) ? AUTO_START_OFF : AUTO_START_CALC);
        drawPageSet();
        break;
    }
    case 6: { /* Clock -> enter inline field edit */
        clock_edit_mode = true;
        clock_edit_field = 0;
        uidisp->beginFrame();
        drawPageSet();
        drawSoftkeyBar();
        uidisp->endFrame();
        break;
    }
    case 7: { /* USB Charge */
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
        renderFullUI();
#else
        /* USB charging strictly locked OFF when CONFIG_ENABLE_USB_CHARGING == 0 */
        (void)ll_charge_enable(false);
#endif
        break;
    }
    default:
        break;
    }
}

/* ============================================================================
 * Key Dispatch
 * ============================================================================ */

static void handleTermKey(uint32_t key) {
    if (console == NULL) return;

    /* Recall 4-entry command history with UP/DOWN */
    if ((key == KEY_UP || key == KEY_DOWN) && term_hist_count > 0) {
        if (key == KEY_UP) {
            if (term_hist_pos < 0) term_hist_pos = term_hist_count - 1;
            else if (term_hist_pos > 0) term_hist_pos--;
        } else {
            if (term_hist_pos >= 0 && term_hist_pos + 1 < term_hist_count) term_hist_pos++;
            else term_hist_pos = -1;
        }
        while (console->cmd_len > 0U) {
            console->handleInput("\b");
        }
        if (term_hist_pos >= 0 && term_hist_pos < term_hist_count) {
            console->handleInput(term_hist[term_hist_pos]);
        }
        return;
    }

    const char *out = NULL;
    bool consume_shift = false;

#define K(KEY, NORM, SHIFT_S, ALPHA_U, ALPHA_L) \
    case KEY:                                   \
        if (shift != 0) {                       \
            out = SHIFT_S;                      \
            consume_shift = true;               \
        } else if (alpha == 1) {                \
            out = ALPHA_U;                      \
        } else if (alpha == 2) {                \
            out = ALPHA_L;                      \
        } else {                                \
            out = NORM;                         \
        }                                       \
        break;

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
        K(KEY_MATH, " ", "$", "B", "b")
        K(KEY_ABC, "'", "'", "C", "c")
        K(KEY_XTPHIN, "x", "e", "D", "d")
        K(KEY_BACKSPACE, "\b", "\b", "\b", "\b")
        K(KEY_SIN, "e", "E", "E", "e")
        K(KEY_COS, "f", "F", "F", "f")
        K(KEY_TAN, "g", "G", "G", "g")
        K(KEY_LN, "h", "H", "H", "h")
        K(KEY_LOG, "i", "I", "I", "i")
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

    if (consume_shift) {
        shift = 0;
        refreshIndicator();
    }
    if (out != NULL) {
        console->handleInput(out);
    }
}

static void keyMsg(uint32_t key, int state) {
    bool is_trig = (state == KEY_TRIG);
    bool is_rep = (state == KEY_LONG_PRESS);
    if (!is_trig && !is_rep) {
        return;
    }
    SystemNotifyUserActivity();

    /* Global SHIFT + ON: safe shutdown */
    if (is_trig && key == KEY_ON && shift != 0) {
        performShutdown();
        return;
    }

    /* Global modifier keys (2-state Shift toggle) */
    if (is_trig && key == KEY_SHIFT) {
        shift = shift ? 0 : 1;
        refreshIndicator();
        return;
    }
    if (is_trig && key == KEY_ALPHA) {
        /* Cycle: 0 (off) -> 2 (a..z sticky) -> 1 (A..Z sticky) -> 0 */
        alpha = (alpha == 0) ? 2 : ((alpha == 2) ? 1 : 0);
        refreshIndicator();
        return;
    }

    /* Global HOME shortcut: always exit sub-modes and jump to Apps */
    if (is_trig && key == KEY_HOME) {
        home_sel = 0;
        if (curPage == PAGE_FILES && viewer_active) {
            closeFileViewer();
        }
        clock_edit_mode = false;
        switchPage(PAGE_APPS);
        return;
    }

    /* Global VIEWS shortcut: contextual Back / Up / Home */
    if (is_trig && key == KEY_VIEWS) {
        if (curPage == PAGE_FILES && viewer_active) {
            closeFileViewer();
            renderFullUI();
            return;
        }
        if (curPage == PAGE_SET && clock_edit_mode) {
            clock_edit_mode = false;
            uidisp->beginFrame();
            drawPageSet();
            drawSoftkeyBar();
            uidisp->endFrame();
            return;
        }
        if (curPage == PAGE_FILES && fmGoParent()) {
            renderFullUI();
            return;
        }
        if (curPage != PAGE_APPS) {
            switchPage(PAGE_APPS);
        }
        return;
    }

    /* ---- Sub-mode 1: Built-in Text Viewer ---- */
    if (curPage == PAGE_FILES && viewer_active) {
        uint32_t vis_lines = viewerVisibleLines();
        uint32_t max_top = (viewer_line_count > vis_lines)
                               ? (viewer_line_count - vis_lines) : 0U;
        switch (key) {
        case KEY_UP:
            if (viewer_top > 0U) {
                viewer_top--;
                drawPageViewer();
            }
            break;
        case KEY_DOWN:
            if (viewer_top < max_top) {
                viewer_top++;
                drawPageViewer();
            }
            break;
        case KEY_F1:
            if (is_trig && viewer_top != 0U) {
                viewer_top = 0U;
                drawPageViewer();
            }
            break;
        case KEY_F2:
        case KEY_SUBTRACTION: {
            uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = (viewer_top > step) ? (viewer_top - step) : 0U;
            if (next_top != viewer_top) {
                viewer_top = next_top;
                drawPageViewer();
            }
            break;
        }
        case KEY_F3:
        case KEY_PLUS: {
            uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = viewer_top + step;
            if (next_top > max_top) next_top = max_top;
            if (next_top != viewer_top) {
                viewer_top = next_top;
                drawPageViewer();
            }
            break;
        }
        case KEY_F6:
        case KEY_LEFT:
        case KEY_BACKSPACE:
            if (is_trig) {
                closeFileViewer();
                renderFullUI();
            }
            break;
        default:
            break;
        }
        return;
    }

    /* ---- Sub-mode 2: Inline Clock Edit in Settings ---- */
    if (curPage == PAGE_SET && clock_edit_mode) {
        switch (key) {
        case KEY_F1:
        case KEY_DOWN:
        case KEY_SUBTRACTION:
            adjustClockField(clock_edit_field, -1);
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet();
            uidisp->endFrame();
            break;
        case KEY_F2:
        case KEY_UP:
        case KEY_PLUS:
            adjustClockField(clock_edit_field, +1);
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet();
            uidisp->endFrame();
            break;
        case KEY_F3:
        case KEY_LEFT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 2) % 3;
                drawPageSet();
            }
            break;
        case KEY_F4:
        case KEY_RIGHT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 1) % 3;
                drawPageSet();
            }
            break;
        case KEY_F6:
        case KEY_ENTER:
            if (is_trig) {
                clock_edit_mode = false;
                uidisp->beginFrame();
                drawPageSet();
                drawSoftkeyBar();
                uidisp->endFrame();
            }
            break;
        default:
            break;
        }
        return;
    }

    /* ---- Global Top-Level F1..F6 Direct Tab Switching ---- */
    if (is_trig) {
        switch (key) {
        case KEY_F1: switchPage(PAGE_APPS);  return;
        case KEY_F2: switchPage(PAGE_FILES); return;
        case KEY_F3: switchPage(PAGE_TERM);  return;
        case KEY_F4: switchPage(PAGE_SYS);   return;
        case KEY_F5: switchPage(PAGE_SET);   return;
        case KEY_F6: switchPage(PAGE_INFO);  return;
        default: break;
        }
    }

    /* ---- Page-Specific Input ---- */
    switch (curPage) {
    case PAGE_APPS:
        if (!is_trig) break;
        switch (key) {
        case KEY_RIGHT:
            if (home_sel == 0) home_sel = 1;
            else if (home_sel == 1) home_sel = 2;
            else if (home_sel == 3) home_sel = 4;
            drawPageApps();
            break;
        case KEY_LEFT:
            if (home_sel == 1 || home_sel == 3) home_sel = 0;
            else if (home_sel == 2) home_sel = 1;
            else if (home_sel == 4) home_sel = 3;
            drawPageApps();
            break;
        case KEY_DOWN:
            if (home_sel == 0) home_sel = 3;
            else if (home_sel == 1) home_sel = 3;
            else if (home_sel == 2) home_sel = 4;
            drawPageApps();
            break;
        case KEY_UP:
            if (home_sel == 3) home_sel = 1;
            else if (home_sel == 4) home_sel = 2;
            drawPageApps();
            break;
        case KEY_ENTER:
            if (home_sel == 0) launchCalc();
            else if (home_sel == 1) switchPage(PAGE_FILES);
            else if (home_sel == 2) switchPage(PAGE_TERM);
            else if (home_sel == 3) switchPage(PAGE_SYS);
            else if (home_sel == 4) switchPage(PAGE_SET);
            break;
        default:
            break;
        }
        break;

    case PAGE_FILES:
        switch (key) {
        case KEY_UP:
            if (fm_count > 0U && fm_sel > 0U) {
                fm_sel--;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_DOWN:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fm_sel++;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_SUBTRACTION:
            if (fm_count > 0U && fm_sel > 0U) {
                fm_sel = (fm_sel > FM_VISIBLE_ROWS) ? (fm_sel - FM_VISIBLE_ROWS) : 0U;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_PLUS:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fm_sel += FM_VISIBLE_ROWS;
                if (fm_sel >= fm_count) fm_sel = fm_count - 1U;
                fmEnsureVisible();
                drawPageFiles();
            }
            break;
        case KEY_LEFT:
            if (is_trig && fmGoParent()) {
                renderFullUI();
            }
            break;
        case KEY_RIGHT:
        case KEY_ENTER:
            if (is_trig) {
                fmActivateSelected();
            }
            break;
        case KEY_BACKSPACE:
            if (is_trig) {
                shift = 0;
                refreshIndicator();
                fmDeleteSelected();
            }
            break;
        default:
            break;
        }
        break;

    case PAGE_TERM:
        if (is_trig || (is_rep && key == KEY_BACKSPACE)) {
            handleTermKey(key);
        }
        break;

    case PAGE_SYS:
        if (is_trig && key == KEY_ENTER) {
            sysRefreshDisk();
            drawPageSys();
        }
        break;

    case PAGE_SET:
        switch (key) {
        case KEY_UP:
            if (set_sel > 0) {
                set_sel--;
                setEnsureVisible();
                drawPageSet();
            }
            break;
        case KEY_DOWN:
            if (set_sel + 1 < SET_ITEM_COUNT) {
                set_sel++;
                setEnsureVisible();
                drawPageSet();
            }
            break;
        case KEY_ENTER:
        case KEY_RIGHT:
            if (is_trig) {
                handleSettingsAdjust(+1);
            }
            break;
        case KEY_LEFT:
            if (is_trig) {
                handleSettingsAdjust(-1);
            }
            break;
        default:
            break;
        }
        break;

    case PAGE_INFO:
    default:
        break;
    }
}

/* ============================================================================
 * Boot Filesystem Check (Preserves FR_NO_FILESYSTEM Format Safety)
 * ============================================================================ */

static uint32_t waitForFsKey(bool can_format) {
    drainKeyFifo();
    while (ll_vm_is_key_down(KEY_ENTER) || ll_vm_is_key_down(KEY_F6) || ll_vm_is_key_down(KEY_F2)) {
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    drainKeyFifo();

    for (;;) {
        uint32_t ev = ll_vm_pop_key();
        if (ev != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U &&
                (key == KEY_ENTER || key == KEY_F6 || (can_format && key == KEY_F2))) {
                while (ll_vm_is_key_down(key) != 0U) {
                    vTaskDelay(pdMS_TO_TICKS(15));
                }
                drainKeyFifo();
                return key;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

static void checkFS(void) {
    if (SystemFSIsMounted()) {
        return;
    }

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

        bool can_format = (fres == FR_NO_FILESYSTEM);
        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            uidisp->clear(UI_COL_WHITE);
            uidisp->draw_box(0, 0, LCD_PIX_W - 1, UI_TOPBAR_H - 1, -1, UI_COL_INK);
            uidisp->draw_text_raw(5, 0, 12, UI_COL_WHITE, -1, "ExistOS Storage");

            uidisp->draw_round_rect(8, 22, LCD_PIX_W - 16, 94, UI_COL_BORDER, UI_COL_SURFACE);
            if (can_format) {
                uidisp->draw_text_raw(16, 30, 12, UI_COL_INK, -1, "Flash is not initialized.");
                uidisp->draw_text_raw(16, 46, 12, UI_COL_TEXT, -1, "Press [F2] to format.");
                uidisp->draw_text_raw(16, 64, 16, UI_COL_TEXT, -1, UI_FS_init1);
            } else {
                uidisp->draw_printf(16, 38, 12, UI_COL_INK, -1, "Flash mount error (%d).", (int)fres);
            }
            uidisp->draw_hline(14, LCD_PIX_W - 15, 90, UI_COL_BORDER);
            uidisp->draw_text_centered(12, 97, LCD_PIX_W - 24, 8, UI_COL_MUTED, -1,
                                       "[ENTER] Retry   [F6] Skip");
            uidisp->endFrame();
        }

        uint32_t key = waitForFsKey(can_format);
        if (key == KEY_F6) {
            return;
        }
        if (key == KEY_F2 && can_format) {
            break;
        }
    }

    if (uidisp != NULL && uidisp->hasBuffer()) {
        uidisp->beginFrame();
        uidisp->clear(UI_COL_WHITE);
        uidisp->draw_box(0, 0, LCD_PIX_W - 1, UI_TOPBAR_H - 1, -1, UI_COL_INK);
        uidisp->draw_text_raw(5, 0, 12, UI_COL_WHITE, -1, "ExistOS Storage");
        uidisp->draw_round_rect(20, 34, LCD_PIX_W - 40, 56, UI_COL_BORDER, UI_COL_SURFACE);
        uidisp->draw_text_centered(24, 44, LCD_PIX_W - 48, 12, UI_COL_INK, -1, "Formatting...");
        uidisp->draw_text_centered(24, 64, LCD_PIX_W - 48, 16, UI_COL_TEXT, -1, UI_FS_init3);
        uidisp->endFrame();
    }

    BYTE *work = (BYTE *)pvPortMalloc(FF_MAX_SS);
    if (work == NULL) {
        UI_Modal::drawCard(uidisp, "Storage", "Format OOM!", NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }

    fres = f_mkfs(FS_FLASH_PATH, 0, work, FF_MAX_SS);
    vPortFree(work);

    if (fres == FR_OK) {
        fres = f_mount(fs, FS_FLASH_PATH, 1);
    }
    if (fres != FR_OK) {
        char ebuf[32];
        snprintf(ebuf, sizeof(ebuf), "Format failed (%d).", (int)fres);
        UI_Modal::drawCard(uidisp, "Storage", ebuf, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }
    SystemFSSetMounted(true);
    crash_log_init();
}

/* ============================================================================
 * Main UI Task & FIFO Key Scanner with Smooth Key-Repeat
 * ============================================================================ */

static bool isRepeatableKey(uint32_t key) {
    if (key == KEY_UP || key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT ||
        key == KEY_BACKSPACE || key == KEY_PLUS || key == KEY_SUBTRACTION) {
        return true;
    }
    if (curPage == PAGE_SET && clock_edit_mode && (key == KEY_F1 || key == KEY_F2)) {
        return true;
    }
    return false;
}

void UI_Task(void *arg) {
    (void)arg;

    uidisp = new UI_Display(LCD_PIX_W, LCD_PIX_H, ll_disp_put_area_4bpp);

    /* Ensure filesystem is mounted before initializing/loading config */
    checkFS();
    config_init();
    g_last_activity_ms = ll_get_time_ms();

    /* Apply persisted settings without redundant boot-time flash writes */
    UI_ApplyLang(config_get_language());
    ll_disp_set_contrast(config_get_contrast());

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

    /* Optional Auto-Start boot (hold HOME or VIEWS during boot to stay on desktop) */
    bool rendered = false;
    int boot_app = config_get_auto_start();
    if (boot_app == AUTO_START_CALC &&
        !ll_vm_is_key_down(KEY_HOME) &&
        !ll_vm_is_key_down(KEY_VIEWS)) {
        launchCalc();
        rendered = true;
    }

    if (!rendered) {
        renderFullUI();
    }
    UI_keyScanner(NULL);
}

static void UI_keyScanner(void *arg) {
    (void)arg;
    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;
    uint32_t last_sec = ll_rtc_get_sec();
    uint32_t last_hm = (last_sec / 60U) % 1440U;
    uint32_t init_mv = ll_get_bat_voltage();
    uint32_t last_batt_dv = (init_mv < 400U) ? 0U : (init_mv / 100U);
    uint32_t last_blink_ms = ll_get_time_ms();

    for (;;) {
        SystemUICheckSuspendPoint();

        if (UIForceRefresh) {
            UIForceRefresh = false;
            held_key = 0xFFFFU;
            if (curPage == PAGE_SYS) {
                sysRefreshDisk();
            }
            renderFullUI();
        }

        /* Drain FIFO key events */
        uint32_t ev;
        while ((ev = ll_vm_pop_key()) != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U) {
                keyMsg(key, KEY_TRIG);
                if (isRepeatableKey(key)) {
                    held_key = key;
                    next_repeat_ms = ll_get_time_ms() + 260U;
                } else {
                    held_key = 0xFFFFU;
                }
            } else {
                if (key == held_key) {
                    held_key = 0xFFFFU;
                }
            }
        }

        /* Smooth key-repeat (260 ms initial delay, 55 ms repeat cadence) */
        if (held_key != 0xFFFFU) {
            if (ll_vm_is_key_down(held_key) != 0U) {
                uint32_t now = ll_get_time_ms();
                if ((int32_t)(now - next_repeat_ms) >= 0) {
                    next_repeat_ms = now + 55U;
                    keyMsg(held_key, KEY_LONG_PRESS);
                }
            } else {
                held_key = 0xFFFFU;
            }
        }

        /* Terminal cursor blink at 500 ms */
        uint32_t now_ms = ll_get_time_ms();
        if (curPage == PAGE_TERM && console != NULL &&
            (uint32_t)(now_ms - last_blink_ms) >= 500U) {
            last_blink_ms = now_ms;
            console->toggleCursor();
        }

        /* 1 Hz check: Auto-Power-Off + only redraw TopBar when HH:MM or 0.1V battery changes */
        uint32_t cur_sec = ll_rtc_get_sec();
        if (cur_sec != last_sec) {
            last_sec = cur_sec;
            if (SystemCheckAutoPowerOff()) {
                performShutdown();
                continue;
            }

            uint32_t cur_hm = (cur_sec / 60U) % 1440U;
            uint32_t mv = ll_get_bat_voltage();
            uint32_t cur_dv = (mv < 400U) ? 0U : (mv / 100U);
            bool top_dirty = (cur_hm != last_hm || cur_dv != last_batt_dv);
            if (top_dirty) {
                last_hm = cur_hm;
                last_batt_dv = cur_dv;
            }

            bool set_clock_vis = (curPage == PAGE_SET && 6 >= set_scroll && 6 < set_scroll + SET_VISIBLE_ROWS);
            bool swap_expired = (curPage == PAGE_SET && swap_reboot_notice_until != 0U &&
                                 (int32_t)(now_ms - swap_reboot_notice_until) >= 0);
            if (swap_expired) {
                swap_reboot_notice_until = 0U;
            }

            if ((top_dirty || curPage == PAGE_SYS || set_clock_vis || swap_expired) &&
                uidisp != NULL && uidisp->hasBuffer()) {
                uidisp->beginFrame();
                if (top_dirty) {
                    drawTopBar();
                }
                if (curPage == PAGE_SYS) {
                    drawPageSys();
                } else if (set_clock_vis || swap_expired) {
                    drawPageSet();
                }
                uidisp->endFrame();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

#ifdef __cplusplus
}
#endif
