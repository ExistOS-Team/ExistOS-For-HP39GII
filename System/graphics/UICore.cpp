#include "FreeRTOS.h"
#include "task.h"

#include "SystemUI.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HomeDeck.h"
#include "FileSpot.h"
#include "keyboard_gii39.h"
#include "SysConf.h"
#include "sys_llapi.h"

#include "UICore.h"
#include "UI_Config.h"
#include "UI_English.h"
#include "UI_build_stamp.h"
#include "SystemConfig.h"
#include "crush/CrashLog.h"
#include "filesystem/fatfs/ff.h"
#include "SystemFs.h"
#include "timestamp.h"
#include "applications/user/calc/CalcApp.h"
#include "applications/user/surface/SurfaceApp.h"
#include "applications/user/python/PythonApp.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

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
static_assert(VIEWER_COLS == (LCD_PIX_W - 12U) / 6U, "text preview glyphs per row");
enum SettingRow {
    SET_POWER, SET_CONTRAST, SET_AUTO_OFF, SET_MEM_SWAP,
    SET_AUTO_START, SET_CLOCK, SET_USB_CHARGE, SET_ITEM_COUNT
};
#define SET_VISIBLE_ROWS     (5)

UI_Display *uidisp = NULL;
SimpShell *console = NULL;
volatile bool UIForceRefresh = false;

static int curPage = PAGE_APPS;
static int lastDesktopPage = PAGE_INFO; /* VIEWS target on Apps */
static int home_sel = 0; /* row-major: Calc, Files, Term / 3D, Python, Set */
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
struct FmEntry {
    char *name;
    uint32_t size;
    bool is_dir;
    // Two indirect merge passes fit inside the existing ARM padding.
    uint8_t order[2];
};
static_assert(FM_MAX_ENTRIES <= 256U, "directory order index");
static_assert(sizeof(void*) != 4 || sizeof(FmEntry) == 12, "unchanged ARM entry budget");

static char *fm_path_buf = NULL;
static const char *fm_notice = NULL;
static FmEntry *fm_entries = NULL;
static char *fm_name_arena = NULL;
static uint16_t fm_count = 0U;  // At most 256 entries, including the full list.
static bool fm_extra = false;   // At least one name did not fit.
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
static_assert(FM_MAX_ENTRIES<=filefind::Search::Capacity,"search covers every cached name");
static bool finderActive(){
    return !viewer_active && filefind::Search(viewer_name).active();
}
static const char *viewer_error = NULL;

/* Forward declarations */
void UI_Suspend(void);
void UI_Resume(void);
void UI_Refrush(void);
static void renderFullUI(void);
static void renderContent(void);
static void drawTopBar(void);
static void drawSoftkeyBar(void);
static void drawPageApps(int previous = -1);
static void drawPageFiles(void);
static void drawPageViewer(uint32_t previous = UINT32_MAX);
static void drawPageSys(void);
static void drawPageSet(uint32_t rows = UINT32_MAX);
static void drawPageInfo(void);
static void initConsole(void);
static void freeFileManager(void);
static void closeFileViewer(void);
static void openFileManager(void);
static void switchPage(int newPage, bool redraw = true);
static void performShutdown(void);
static void clearDesktopModifiers(void);
static void UI_keyScanner(void *arg);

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

static void twoDigits(char *p, uint32_t n) {
    p[0] = (char)('0' + n / 10U);
    p[1] = (char)('0' + n % 10U);
    p[2] = '\0';
}

static void formatClock(char (&out)[9], bool seconds) {
    const uint32_t sec = ll_rtc_get_sec();
    twoDigits(out, (sec / 3600U) % 24U);
    out[2] = ':';
    twoDigits(out + 3, (sec / 60U) % 60U);
    if (seconds) {
        out[5] = ':';
        twoDigits(out + 6, sec % 60U);
    }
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

// Fixed, unsigned desktop fields. The caller supplies room for ten
// digits and the final NUL. Return the end for an optional short suffix.
static char *desktopDigits(char *out, uint32_t n) {
    char *p = out;
    do {
        *p++ = (char)('0' + n % 10U);
        n /= 10U;
    } while (n != 0U);
    *p = '\0';
    for (char *end = p - 1; out < end; ++out, --end) {
        const char tmp = *out;
        *out = *end;
        *end = tmp;
    }
    return p;
}

static void formatHumanSize(uint32_t bytes, char (&out)[12]) {
    // At most 4095.9M. Preserve truncated tenths and the 100K cutoff.
    const unsigned shift = bytes < 1024U ? 0U : (bytes < 1048576U ? 10U : 20U);
    const uint32_t whole = bytes >> shift;
    char *p = desktopDigits(out, whole);
    if (shift == 20U || (shift == 10U && whole < 100U)) {
        *p++ = '.';
        const uint32_t fraction = bytes - (whole << shift);
        *p++ = (char)('0' + ((fraction * 10U) >> shift));
    }
    *p++ = shift == 0U ? 'B' : (shift == 10U ? 'K' : 'M');
    *p = '\0';
}

static int ciStrCmp(const char *a, const char *b) {
    if (a == NULL) return (b == NULL) ? 0 : -1;
    if (b == NULL) return 1;
    while (*a != '\0' && *b != '\0') {
        if (*a == *b) {
            ++a;
            ++b;
            continue;
        }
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

static void launchCalc(unsigned desk=0) {
    /* Release file buffers before allocating Calc and always return to Apps. */
    home_sel = 0;
    switchPage(PAGE_APPS, false);
    config_flush_if_dirty();
    drainKeyFifo();
    int ret = !desk ? RunNativeCalc(uidisp) :
              desk==KEY_4 ? RunStudyDesk(uidisp) : RunStudyTool(uidisp,desk);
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

static const char *desktopTitle(int page) {
    switch (page) {
    case PAGE_APPS:  return UI_TAB_APPS;
    case PAGE_FILES: return UI_TAB_FILES;
    case PAGE_TERM:  return UI_TAB_TERM;
    case PAGE_SYS:   return UI_TAB_SYS;
    case PAGE_SET:   return UI_TAB_SET;
    case PAGE_INFO:  return UI_TAB_INFO;
    default:         return UI_APP_TITLE;
    }
}

/* Escape only the display copy. FatFs always receives the original bytes. */
static const char *displayFilePath(const char *path, char (&out)[48]) {
    static const char hex[] = "0123456789ABCDEF";
    size_t len = 0;
    while (*path != '\0' && len < sizeof(out) - 4U) {
        const unsigned char ch = (unsigned char)*path++;
        if (ch >= 0x20U && ch <= 0x7EU && ch != '\\') {
            out[len++] = (char)ch;
        } else {
            out[len++] = '\\';
            out[len++] = 'x';
            out[len++] = hex[ch >> 4];
            out[len++] = hex[ch & 15U];
        }
    }
    out[len] = '\0';
    return out;
}

static const char *activeTopTitle(char (&escaped)[48]) {
    if (curPage == PAGE_FILES) {
        const char *path = (viewer_active && viewer_name[0] != '\0') ? viewer_name : fm_path_buf;
        return displayFilePath((path != NULL && *path != '\0') ? path : "/", escaped);
    }
    return desktopTitle(curPage);
}

static void drawTopBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    uidisp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);

    /* Right-to-left status cluster (font 8, y = 3 centered inside 0..13) */
    int rx = LCD_PIX_W - 5;

    char hm[9];
    formatClock(hm, false);
    int hm_w = uidisp->measure_text_px(hm, 8);
    rx -= hm_w;
    uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_WHITE, -1, hm);

    rx -= 6;
    uint32_t mv = ll_get_bat_voltage();
    char bat[12];
    if (mv < 400U) {
        memcpy(bat, "USB", 4U);
    } else {
        char *p = desktopDigits(bat, mv / 1000U);
        *p++ = '.';
        *p++ = (char)('0' + (mv % 1000U) / 100U);
        *p++ = 'V';
        *p = '\0';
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

    if (shift) {
        rx -= 21;
        uidisp->draw_round_rect(rx,2,16,10,-1,UI_COL_WHITE);
        uidisp->draw_text_raw(rx+2,3,8,UI_COL_INK,-1,"SH");
    }

    /* Left title clipped cleanly before status cluster (y=0 aligns 12px font with 8px status) */
    int max_title_w = rx - 10;
    if (max_title_w > 16) {
        char escaped[48];
        uidisp->draw_text_clipped(5, UI_TOPBAR_Y, max_title_w, 12, UI_COL_WHITE, -1,
                                  activeTopTitle(escaped));
        if (curPage == PAGE_APPS) {
            int x = 5 + uidisp->measure_text_px(UI_TAB_APPS, 12) + 12;
            const char *target = desktopTitle(lastDesktopPage);
            int label_x = x + uidisp->measure_text_px("VIEWS", 8) + 5;
            if (label_x + uidisp->measure_text_px(target, 12) <= rx - 5) {
                uidisp->draw_text_raw(x, UI_TOPBAR_Y + 3, 8, UI_COL_BORDER, -1, "VIEWS");
                uidisp->draw_text_raw(label_x, UI_TOPBAR_Y, 12, UI_COL_WHITE, -1, target);
                if (label_x+uidisp->measure_text_px(target,12)+48<=rx-5)
                    uidisp->draw_text_raw(rx-41,3,8,UI_COL_PILL_BG,-1,"0 Keys");
            }
        }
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
        labels[3] = "End";
        labels[4] = "";
        labels[5] = UI_SK_BACK;
        active_idx = -1;
    } else if (curPage == PAGE_FILES && finderActive()) {
        const filefind::Search search(viewer_name);
        labels[0] = search.numeric()?"abc":"123";
        labels[1] = ".py";
        labels[2] = "Dirs";
        labels[3] = "Reset";
        labels[4] = search.count()?"Find":"";
        labels[5] = "Back";
        if(search.filter())active_idx=int(search.filter());
    } else if (curPage == PAGE_SET && clock_edit_mode) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[4] = UI_SK_DONE;
        labels[5] = UI_SK_BACK;
        active_idx = 4;
    } else {
        for (int i = 0; i < UI_SOFTKEY_COUNT; ++i) labels[i] = desktopTitle(i);
        active_idx = curPage;
    }

    UI_SoftBar::paint(uidisp,labels,active_idx);
}

/* ============================================================================
 * Page 0: Apps (Modern Home Launcher)
 * ============================================================================ */

static void drawMicroIcon(int cx, int cy, int tile_idx, uint8_t col) {
    /* Draw crisp enlarged icons (20x14 / 15x15) centered around (cx, cy) */
    const uint8_t col_b = (col == UI_COL_WHITE) ? UI_COL_BORDER : UI_COL_MUTED;
    int x = cx - 10;
    int y = cy - 7;
    switch (tile_idx) {
    case 1: /* Folder (Files, 20x14) */
        uidisp->draw_rect(x, y, 8, 3, col, col);
        uidisp->draw_round_rect(x, y + 2, 20, 12, col, -1);
        uidisp->draw_hline(x + 1, x + 18, y + 5, col_b);
        break;
    case 2: /* Terminal >_ (Term, 20x14) */
        uidisp->draw_round_rect(x, y, 20, 14, col, -1);
        uidisp->draw_line(x + 4, y + 4, x + 7, y + 7, col);
        uidisp->draw_line(x + 5, y + 4, x + 8, y + 7, col);
        uidisp->draw_line(x + 7, y + 7, x + 4, y + 10, col);
        uidisp->draw_line(x + 8, y + 7, x + 5, y + 10, col);
        uidisp->draw_rect(x + 10, y + 9, 6, 2, col, col);
        break;
    case 3: { /* Interlocking two-snake Python emblem (15x15, 180-deg symmetric) */
        static const uint16_t py_a[11] = {
            0b000011111110000u, /* dy=0:  cols 4..10 */
            0b000110111111000u, /* dy=1:  cols 3..11, eye @ 5 */
            0b000111111111000u, /* dy=2:  cols 3..11 */
            0b000000011111000u, /* dy=3:  cols 7..11 (mouth groove 3..6) */
            0b011111111111000u, /* dy=4:  cols 1..11 */
            0b111111111111000u, /* dy=5:  cols 0..11 */
            0b111111111110000u, /* dy=6:  cols 0..10 */
            0b111000000000000u, /* dy=7:  cols 0..2  (center 1px gap) */
            0b111000000000000u, /* dy=8:  cols 0..2 */
            0b110000000000000u, /* dy=9:  cols 0..1 */
            0b010000000000000u, /* dy=10: col 1 */
        };
        const int ix = cx - 7;
        const int iy = cy - 8;
        for (int dy = 0; dy < 11; ++dy) {
            const uint16_t a = py_a[dy];
            for (int dx = 0; dx < 15; ++dx) {
                if (a & (uint16_t)(1u << (14 - dx))) {
                    uidisp->draw_point((uint32_t)(ix + dx), (uint32_t)(iy + dy), col);
                    uidisp->draw_point((uint32_t)(ix + 14 - dx), (uint32_t)(iy + 14 - dy), col_b);
                }
            }
        }
        break;
    }
    case 4: /* Settings sliders (Set, 20x14) */
        uidisp->draw_rect(x, y + 3, 20, 2, -1, col_b);
        uidisp->draw_rect(x, y + 3, 5, 2, -1, col);
        uidisp->draw_rect(x + 4, y + 1, 4, 6, col, col);
        uidisp->draw_rect(x, y + 10, 20, 2, -1, col_b);
        uidisp->draw_rect(x, y + 10, 13, 2, -1, col);
        uidisp->draw_rect(x + 12, y + 8, 4, 6, col, col);
        break;
    default:
        break;
    }
}

// Large tiles for Calc and 3D. The Python shortcut is on the right.
static void drawAppTile(int y, bool surface) {
    const bool selected = home_sel == (surface ? 3 : 0);
    const int fg = selected ? UI_COL_WHITE : UI_COL_INK;
    uidisp->draw_round_rect(6, y, 120, 32, selected ? UI_COL_INK : UI_COL_BORDER,
                            selected ? UI_COL_INK : UI_COL_ALT_ROW);
    if (surface) {
        // Isometric saddle; defer loading the 3D engine until launch.
        for (int i=-2; i<=2; ++i) {
            for (int j=-2; j<=1; ++j) {
                int x=29+4*(i-j), h=y+15+2*(i+j);
                int a=i*i-j*j, b=a-2*j-1;
                uidisp->draw_line(x,h+a,x-4,h+2+b,fg);
                uidisp->draw_line(58-x,h-a,62-x,h+2-b,fg);
            }
        }
    } else {
        static const int8_t wave[] = {0,-5,-9,-11,-9,-5,0,5,9,11,9,5,0};
        uidisp->draw_hline(11, 47, y+15, UI_COL_BORDER);
        uidisp->draw_vline(29, y+3, y+28, UI_COL_BORDER);
        for (int i=0; i<12; ++i)
            uidisp->draw_line(11+3*i, y+15+wave[i], 14+3*i, y+15+wave[i+1], fg);
    }
    uidisp->draw_text_raw(54, y+3, 12, fg, -1, surface ? "3D Plot" : "Calc");
    uidisp->draw_text_raw(54, y+20, 8, selected ? UI_COL_SURFACE : UI_COL_MUTED,
                          -1, surface ? "3  z=f(x,y)" : "1  APPS");
}

static void drawStudyRail() {
    // Restrained single-line Lab shortcut pills aligned with F1..F6 softbar.
    // Drawn only on screen entry or forced refresh; Curves lives in 2D PLOT.
    for (unsigned i=0;i<appsdeck::count;++i) {
        const auto &s=appsdeck::tool[i];
        const int x=appsdeck::left(i);
        uidisp->draw_round_rect(x,91,40,15,UI_COL_BORDER,UI_COL_SURFACE);
        uidisp->draw_text_centered(x,95,40,8,UI_COL_TEXT,-1,s.label);
    }
}

static void drawPageApps(int previous) {
    uidisp->beginFrame();
    // Only a focus move within the normal launcher has a reusable frame.
    // Page entry, forced refresh and the Calc busy overlay repaint everything.
    const bool full = previous < 0;
    if (full) {
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    }
    if (full || previous == 0 || home_sel == 0) drawAppTile(17, false);
    if (full || previous == 3 || home_sel == 3) drawAppTile(52, true);

    /* Right 2x2 Quick Tiles (uniform 6px gutters): Files, Term, 2 Python, Set */
    const char *tile_labels[4] = { UI_TAB_FILES, UI_TAB_TERM, "2 Python", UI_TAB_SET };
    const int tx_col[2] = { 132, 194 };
    const int ty_row[2] = { 17, 52 };
    const int tw = 56, th = 32;

    for (int t = 0; t < 4; t++) {
        int tx = tx_col[t & 1];
        int ty = ty_row[t >> 1];
        const int tile = t < 2 ? t + 1 : t + 2;
        const bool focused = home_sel == tile;
        if (!full && !focused && previous != tile) continue;
        uint8_t fg = focused ? UI_COL_WHITE : UI_COL_TEXT;

        if (focused) {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_INK, UI_COL_INK);
        } else {
            uidisp->draw_round_rect(tx, ty, tw, th, UI_COL_BORDER, UI_COL_ALT_ROW);
        }

        drawMicroIcon(tx + tw / 2, ty + 11, t + 1, fg);
        uidisp->setClip(tx + 2, ty + 20, tx + tw - 3, ty + th - 2);
        uidisp->draw_text_centered(tx + 2, ty + 21, tw - 4, 8, fg, -1, tile_labels[t]);
        uidisp->resetClip();
    }

    if (full) drawStudyRail();
    uidisp->endFrame();
}

static bool moveHomeFocus(int key) {
    int before=home_sel;
    switch (key) {
    case KEY_RIGHT: if (home_sel%3!=2) ++home_sel; break;
    case KEY_LEFT:  if (home_sel%3!=0) --home_sel; break;
    case KEY_UP:    if (home_sel>=3) home_sel-=3; break;
    case KEY_DOWN:  if (home_sel<3) home_sel+=3; break;
    case KEY_HOME:  home_sel=0; break;
    }
    return before!=home_sel;
}

void SystemDrawCalcHome(int key, bool cancelling) {
    // Same desktop and selection, same FIFO consumer. No second app,
    // config writes, file operations or recursion into keyMsg while busy.
    if (uidisp==NULL || !uidisp->hasBuffer()) return;
    moveHomeFocus(key);
    uidisp->beginFrame();
    uidisp->draw_rect(0,0,256,14,-1,UI_COL_INK);
    uidisp->draw_text_raw(5,3,8,UI_COL_WHITE,-1,
        cancelling ? "Calc: cancelling..." : "Calc running   |   APPS: resume");
    drawPageApps();
    uidisp->draw_rect(0,112,256,15,-1,UI_COL_SURFACE);
    uidisp->draw_text_centered(0,116,256,8,UI_COL_INK,-1,
        cancelling ? "Please wait" : "ON: cancel  |  Open apps when done");
    uidisp->endFrame();
}

/* ============================================================================
 * Page 1: File Manager + Built-in Text Viewer
 * ============================================================================ */

static void freeDirEntries(void) {
    if(finderActive())filefind::Search(viewer_name).close();
    if (fm_entries != NULL) {
        free(fm_entries);
        fm_entries = NULL;
    }
    if (fm_name_arena != NULL) {
        free(fm_name_arena);
        fm_name_arena = NULL;
    }
    fm_count = 0U;
    fm_extra = false;
    fm_sel = 0U;
    fm_scroll = 0U;
}

static void closeFileViewer(void) {
    viewer_active = false;
    viewer_error = NULL;
    free(viewer_buf);
    viewer_buf = NULL;
    free(viewer_line_ofs);
    viewer_line_ofs = NULL;
    viewer_len = 0U;
    viewer_file_size = 0U;
    viewer_line_count = 0U;
    viewer_top = 0U;
    viewer_name[0] = '\0';
}

static void freeFileManager(void) {
    closeFileViewer();
    freeDirEntries();
    free(fm_path_buf);
    fm_path_buf = NULL;
    fm_notice = NULL;
}

static bool fmLess(const FmEntry &a, const FmEntry &b) {
    if (a.is_dir != b.is_dir) return a.is_dir;
    return ciStrCmp(a.name, b.name) < 0;
}

static void sortDirEntries(void) {
    // Preserve directory order for equal case-folded names. Fast exit on
    // ordered media; no recursion, extra heap or 256-entry task-stack arrays.
    uint32_t i = 1U;
    while (i < fm_count && !fmLess(fm_entries[i], fm_entries[i - 1U])) ++i;
    if (i >= fm_count) return;

    unsigned src = 0;
    for (i = 0; i < fm_count; ++i) fm_entries[i].order[src] = (uint8_t)i;
    for (uint32_t width = 1; width < fm_count; width *= 2U) {
        for (uint32_t lo = 0; lo < fm_count; lo += 2U * width) {
            uint32_t mid = lo + width, end = mid + width;
            if (mid > fm_count) mid = fm_count;
            if (end > fm_count) end = fm_count;
            uint32_t a = lo, b = mid;
            for (uint32_t out = lo; out < end; ++out) {
                const bool right = a == mid ||
                    (b < end && fmLess(fm_entries[fm_entries[b].order[src]],
                                       fm_entries[fm_entries[a].order[src]]));
                fm_entries[out].order[src ^ 1U] = fm_entries[right ? b++ : a++].order[src];
            }
        }
        src ^= 1U;
    }

    // order[src] maps destination to source; retire each cycle in place.
    for (i = 0; i < fm_count; ++i) {
        if (fm_entries[i].order[src] == i) continue;
        const FmEntry first = fm_entries[i];
        uint32_t pos = i;
        do {
            const uint32_t next = fm_entries[pos].order[src];
            fm_entries[pos] = next == i ? first : fm_entries[next];
            fm_entries[pos].order[src] = (uint8_t)pos;
            pos = next;
        } while (pos != i);
    }
}

static void refreshDir(void) {
    freeDirEntries();
    fm_notice = NULL;
    if (fm_path_buf == NULL || !SystemFSIsMounted()) {
        return;
    }

    DIR *dir = (DIR *)malloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)malloc(sizeof(FILINFO));
    fm_entries = (FmEntry *)malloc(FM_MAX_ENTRIES * sizeof(FmEntry));
    fm_name_arena = (char *)malloc(FM_NAME_ARENA_BYTES);
    if (dir == NULL || fno == NULL || fm_entries == NULL || fm_name_arena == NULL) {
        free(fno);
        free(dir);
        freeDirEntries();
        fm_notice = UI_FILES_OOM;
        return;
    }

    /* Single-pass directory scan with a bounded contiguous name arena. */
    size_t arena_pos = 0U;
    FRESULT res = f_opendir(dir, fm_path_buf);
    if (res == FR_OK) {
        // Read one extra name only at capacity: exactly 256 entries is
        // not a truncated listing, whereas 257 is.
        for (;;) {
            res = f_readdir(dir, fno);
            if (res != FR_OK || fno->fname[0] == '\0') {
                break;
            }
            size_t nlen = strlen(fno->fname);
            if (fm_count >= FM_MAX_ENTRIES || arena_pos + nlen + 1U > FM_NAME_ARENA_BYTES) {
                fm_extra = true;
                break;
            }
            char *name = fm_name_arena + arena_pos;
            memcpy(name, fno->fname, nlen + 1U);
            arena_pos += nlen + 1U;
            fm_entries[fm_count++] = {name, (uint32_t)fno->fsize, (fno->fattrib & AM_DIR) != 0U, {0, 0}};
        }
        FRESULT close_res = f_closedir(dir);
        if (res == FR_OK) {
            res = close_res;
        }
    }
    if (res != FR_OK) {
        fm_notice = (res == FR_NOT_ENOUGH_CORE) ? UI_FILES_OOM : UI_FILES_READ_ERR;
    }

    free(fno);
    free(dir);
    if (fm_count == 0U) {
        freeDirEntries();
    } else {
        sortDirEntries();
    }
}

static void openFileManager(void) {
    freeFileManager();
    fm_path_buf = (char *)malloc(FM_PATH_MAX);
    if (fm_path_buf == NULL) {
        fm_notice = UI_FILES_OOM;
        return;
    }

    fm_path_buf[0] = '/';
    fm_path_buf[1] = '\0';
    refreshDir();
}

static uint32_t viewerVisibleLines(void) {
    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    constexpr uint32_t line_h = 8U;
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
        if (px > 0U && px + 6U > max_px) {
            break;
        }
        pos++;
        px += 6U;
    }
    return pos;
}

static bool viewerBuildLineIndex(void) {
    /* Pass 1: count wrapped lines */
    uint32_t lines = 0U;
    uint32_t pos = 0U;
    while (pos < viewer_len) {
        lines++;
        pos = viewerAdvanceLine(pos);
    }

    viewer_line_ofs = (uint16_t *)malloc((lines + 1U) * sizeof(uint16_t));
    if (viewer_line_ofs == NULL) {
        return false;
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
    return true;
}

static void openFileViewer(const char *full_path, const char *display_name) {
    closeFileViewer();
    viewer_active = true;

    if (display_name != NULL) {
        strncpy(viewer_name, display_name, sizeof(viewer_name) - 1U);
        viewer_name[sizeof(viewer_name) - 1U] = '\0';
    }

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    if (fp == NULL) {
        viewer_error = UI_FILES_OOM;
        return;
    }

    UINT bytes_read = 0U;
    FRESULT res = f_open(fp, full_path, FA_READ);
    if (res == FR_OK) {
        viewer_file_size = (uint32_t)f_size(fp);
        uint32_t to_read = (viewer_file_size > VIEWER_MAX_BYTES) ? VIEWER_MAX_BYTES : viewer_file_size;
        if (to_read > 0U) {
            viewer_buf = (char *)malloc(to_read + 1U);
            res = (viewer_buf != NULL) ? f_read(fp, viewer_buf, to_read, &bytes_read)
                                       : FR_NOT_ENOUGH_CORE;
        }
        if (res == FR_OK && bytes_read != to_read) res = FR_DISK_ERR;
        FRESULT close_res = f_close(fp);
        if (res == FR_OK) {
            res = close_res;
        }
    }
    free(fp);

    if (res != FR_OK) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_error = (res == FR_NOT_ENOUGH_CORE) ? UI_FILES_OOM : UI_VIEWER_ERR;
        return;
    }
    if (bytes_read == 0U) {
        free(viewer_buf);
        viewer_buf = NULL;
        return;
    }

    viewer_len = (uint32_t)bytes_read;
    viewer_buf[viewer_len] = '\0';
    if (!viewerBuildLineIndex()) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_len = 0U;
        viewer_error = UI_FILES_OOM;
    }
}

static void drawPageViewer(uint32_t previous) {
    uidisp->beginFrame();
    const int start_y = UI_CONTENT_Y + 3;
    constexpr uint32_t line_h = 8U;
    const uint32_t vis_lines = viewerVisibleLines();
    uint32_t first = 0, limit = vis_lines;
    const bool down = viewer_top > previous;
    const uint32_t step = down ? viewer_top - previous : previous - viewer_top;
    // Only scroll within the same successfully opened document. Header,
    // footer and the possible truncation notice are not part of this band.
    if (previous != UINT32_MAX && step && step < vis_lines &&
        uidisp->moveScanlines(start_y + (down ? step * line_h : 0),
                              start_y + (down ? 0 : step * line_h),
                              (vis_lines - step) * line_h)) {
        if (down) first = vis_lines - step;
        else limit = step;
        uidisp->draw_box(0, start_y + first * line_h, LCD_PIX_W - 1,
                         start_y + limit * line_h - 1, -1, UI_COL_WHITE);
        // The moved scanlines included the scrollbar, not only the text.
        uidisp->draw_box(LCD_PIX_W - 5, start_y, LCD_PIX_W - 3,
                         UI_CONTENT_Y + UI_CONTENT_H - 5, -1, UI_COL_WHITE);
    } else {
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    }

    if (viewer_error != NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, viewer_error);
        uidisp->endFrame();
        return;
    }
    if (viewer_line_count == 0U || viewer_buf == NULL || viewer_line_ofs == NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_VIEWER_EMPTY);
        uidisp->endFrame();
        return;
    }

    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    for (uint32_t r = first; r < limit; r++) {
        uint32_t li = viewer_top + r;
        if (li >= viewer_line_count) break;
        uint32_t ofs = viewer_line_ofs[li];
        uint32_t end = viewer_line_ofs[li + 1U];
        if (end > viewer_len) end = viewer_len;

        char line[VIEWER_COLS + 1U];
        uint32_t n = 0;
        for (uint32_t p = ofs; p < end && n < VIEWER_COLS; p++) {
            unsigned char ch = (unsigned char)viewer_buf[p];
            if (ch == '\r' || ch == '\n') break;
            if (ch == '\t') {
                ch = ' ';
            } else if (ch < 0x20U || ch > 0x7EU) {
                ch = '.';
            }
            line[n++] = (char)ch;
        }
        line[n] = '\0';
        uidisp->draw_text_raw(4, start_y + (int)(r * line_h), 8, UI_COL_TEXT, -1, line);
    }

    if (truncated && first == 0 && limit == vis_lines) {
        char tbuf[48];
        char fsz[12];
        formatHumanSize(viewer_file_size, fsz);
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

static void drawFileRows(uint32_t previous) {
    const bool full = previous == FM_MAX_ENTRIES;
    const bool has_sb = (fm_count > FM_VISIBLE_ROWS);
    int row_right = has_sb ? (LCD_PIX_W - 8) : (LCD_PIX_W - 2);
    const int list_y0 = UI_CONTENT_Y + 15; /* y = 29 */

    for (uint32_t r = 0U; r < FM_VISIBLE_ROWS; r++) {
        uint32_t idx = fm_scroll + r;
        if (idx >= fm_count) break;
        if (!full && idx != previous && idx != fm_sel) continue;
        int ry = list_y0 + (int)(r * 16U);
        bool selected = (idx == fm_sel);

        if (selected) {
            // Erase alternating row colour outside the rounded corners.
            if (!full) uidisp->draw_box(0, ry, row_right, ry + 15, -1, UI_COL_WHITE);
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
            char sz_buf[12];
            formatHumanSize(e.size, sz_buf);
            int sw = uidisp->measure_text_px(sz_buf, 8);
            uidisp->draw_text_raw(row_right - 5 - sw, ry + 4, 8, muted, -1, sz_buf);
            name_right = row_right - 10 - sw;
        }

        int name_x = 26;
        int max_nw = name_right - name_x;
        if (max_nw > 12 && e.name != NULL) {
            uidisp->setClip(name_x, ry, name_right, ry + 15);
            char escaped[48];
            uidisp->draw_text_clipped(name_x, ry + 1, max_nw, 12, fg, -1,
                                      displayFilePath(e.name, escaped));
            uidisp->resetClip();
        }
    }

    if (has_sb && full) {
        uidisp->draw_scrollbar(LCD_PIX_W - 5, list_y0 + 1, 78, fm_count, FM_VISIBLE_ROWS, fm_scroll);
    }
}

static void drawFinder() {
    const filefind::Search search(viewer_name);
    const bool scripts=search.filter()==filefind::Search::Scripts;
    const bool dirs=search.filter()==filefind::Search::Folders;
    uidisp->beginFrame();
    uidisp->draw_rect(0,14,256,98,-1,UI_COL_WHITE);
    uidisp->draw_round_rect(4,16,248,16,UI_COL_BORDER,UI_COL_SURFACE);
    uidisp->draw_text_raw(9,20,8,UI_COL_MUTED,-1,search.numeric()?"123":"abc");
    uidisp->draw_text_raw(35,20,8,UI_COL_INK,-1,search.query());
    const unsigned len=(unsigned)strlen(search.query());
    if(len<filefind::Search::MaxText)
        uidisp->draw_vline(35+int(len)*6,19,28,UI_COL_INK);
    else uidisp->draw_text_raw(165,20,8,UI_COL_MUTED,-1,"max");
    char buf[16];
    char *p=desktopDigits(buf,search.count()?search.rank()+1:0);
    *p++='/';
    p=desktopDigits(p,search.count());
    if(fm_extra){*p++='+';*p=0;}
    uidisp->draw_text_raw(246-int(p-buf)*6,20,8,UI_COL_INK,-1,buf);
    if(fm_entries==NULL || !SystemFSIsMounted() || search.saved()!=fm_count) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,"Listing unavailable");
    } else if(!search.count()) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,"No matches");
        uidisp->draw_text_centered(4,72,248,8,UI_COL_MUTED,-1,"BS to edit or F4 to reset");
    } else for(unsigned i=0,at=search.first();i<filefind::Search::Rows;++i,++at) {
        unsigned id=search.id(at);
        if(id>=fm_count)break;
        const FmEntry &e=fm_entries[id];
        const int y=34+int(i)*16;
        const bool focus=at==search.rank();
        const int fg=focus?UI_COL_WHITE:UI_COL_TEXT;
        const int bg=focus?UI_COL_FOCUS_BG:(i%2?UI_COL_ALT_ROW:UI_COL_WHITE);
        uidisp->draw_round_rect(4,y,248,15,bg,bg);
        uidisp->draw_text_raw(9,y+4,8,focus?UI_COL_PILL_BG:UI_COL_MUTED,-1,
                               e.is_dir?"DIR":"  >");
        char text[34];
        search.label(e.name,text);
        uidisp->draw_text_raw(34,y+4,8,fg,-1,text);
    }
    uidisp->draw_hline(6,249,99,UI_COL_BORDER);
    uidisp->draw_text_raw(8,102,8,UI_COL_TEXT,-1,
                         dirs?"Folders":scripts?"Scripts":"All");
    uidisp->draw_text_raw(61,102,8,UI_COL_MUTED,-1,
                         fm_extra?"+ loaded only | ENTER: locate":"L/R: page   |   ENTER: locate");
    uidisp->endFrame();
}

static void drawPageFiles(void) {
    if(finderActive()){drawFinder();return;}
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
    static_assert(sizeof(count_buf) >= 5U + sizeof(UI_FILES_ITEMS), "directory count label");
    char *suffix = desktopDigits(count_buf, fm_count);
    if (fm_extra) *suffix++ = '+';
    *suffix++ = ' ';
    memcpy(suffix, UI_FILES_ITEMS, sizeof(UI_FILES_ITEMS));
    int cw = uidisp->measure_text_px(count_buf, 8);
    uidisp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 13);
    uidisp->draw_text_raw(LCD_PIX_W - 5 - cw, UI_CONTENT_Y + 3, 8, UI_COL_MUTED, -1, count_buf);
    int max_path_w = LCD_PIX_W - 14 - cw;
    if (max_path_w > 24) {
        if (fm_count > 0U && fm_notice != NULL) {
            uidisp->draw_text_clipped(5, UI_CONTENT_Y + 1, max_path_w, 12, UI_COL_TEXT, -1, fm_notice);
        } else {
            char escaped[48];
            const char *label=displayFilePath(fm_path_buf != NULL ? fm_path_buf : "/", escaped);
            uidisp->draw_text_clipped(5, UI_CONTENT_Y + 3, max_path_w, 8, UI_COL_TEXT, -1,label);
            if(fm_count && int(strlen(label))*6+70<=max_path_w)
                uidisp->draw_text_raw(5+max_path_w-60,UI_CONTENT_Y+3,8,UI_COL_MUTED,-1,"MATH: Find");
        }
    }
    uidisp->resetClip();

    if (!SystemFSIsMounted()) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 50, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_FILES_NO_FS);
        uidisp->endFrame();
        return;
    }

    if (fm_count == 0U || fm_entries == NULL) {
        const char *message = (fm_notice != NULL) ? fm_notice : UI_FILES_EMPTY;
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 50, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, message);
        uidisp->endFrame();
        return;
    }

    drawFileRows(FM_MAX_ENTRIES);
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

static void finderStart(bool scripts) {
    if(!fm_entries || !fm_count || !SystemFSIsMounted())return;
    clearDesktopModifiers();
    filefind::Search search(viewer_name);
    search.open(scripts);
    search.index(fm_entries,fm_count,fm_sel);
    renderFullUI();
}

static void finderKey(unsigned key,bool repeat) {
    using filefind::Search;
    Search search(viewer_name);
    clearDesktopModifiers();
    Search::Action action=search.press(key,repeat);
    if(!fm_entries || !SystemFSIsMounted() || search.saved()!=fm_count)action=Search::Cancel;
    if(action==Search::Ignore)return;
    if(action==Search::Accept || action==Search::Cancel) {
        if(action==Search::Accept) {
            const unsigned id=search.id(search.rank());
            if(id<fm_count) {
                fm_sel=id;
                fmEnsureVisible();
            }
        }
        search.close();
        renderFullUI();
        return;
    }
    if(action==Search::Rebuild)search.index(fm_entries,fm_count);
    uidisp->beginFrame();
    drawFinder();
    if(action==Search::Rebuild || key==KEY_F1 || key==KEY_NUM || key==KEY_ALPHA)
        drawSoftkeyBar();
    uidisp->endFrame();
}

static void fmSelect(uint32_t index) {
    const uint32_t previous = fm_sel, scroll = fm_scroll;
    fm_sel = index;
    fmEnsureVisible();
    if (scroll != fm_scroll || !fm_entries || !SystemFSIsMounted()) {
        drawPageFiles();
        return;
    }
    uidisp->beginFrame();
    drawFileRows(previous);
    uidisp->endFrame();
}

// The path allocation outlives refreshDir. Temporarily terminate the
// parent at the first byte of the child and retain its exact suffix
// in-place, including long multibyte names which cannot fit on screen.
static void fmReturnToList(char *child, bool directory, uint32_t fallback, uint32_t scroll) {
    const char first = *child;
    *child = '\0';
    refreshDir();
    if (fm_count == 0U) return;
    fm_sel = fallback;
    fm_scroll = scroll;
    for (uint32_t i = 0U; i < fm_count; ++i) {
        const FmEntry &entry = fm_entries[i];
        if (entry.is_dir == directory && entry.name[0] == first &&
            strcmp(entry.name + 1, child + 1) == 0) {
            fm_sel = i;
            break;
        }
    }
    fmEnsureVisible();
}

static bool fmGoParent(void) {
    if (fm_path_buf == NULL || fm_path_buf[1] == '\0') {
        return false;
    }

    /* Browsing paths start and end with a slash. */
    fm_path_buf[strlen(fm_path_buf) - 1U] = '\0';
    fmReturnToList(strrchr(fm_path_buf, '/') + 1, true, 0U, 0U);
    return true;
}

static bool fmAppendPath(const char *name, size_t path_len, bool directory) {
    size_t name_len = strlen(name);
    if (name_len + (directory ? 2U : 1U) > FM_PATH_MAX - path_len) {
        fm_notice = UI_FILES_PATH_LONG;
        drawPageFiles();
        return false;
    }
    memcpy(fm_path_buf + path_len, name, name_len);
    path_len += name_len;
    if (directory) {
        fm_path_buf[path_len++] = '/';
    }
    fm_path_buf[path_len] = '\0';
    return true;
}

static int openPython(const char *path) {
    clearDesktopModifiers();
    drainKeyFifo();
    int ret=RunPythonApp(uidisp,path);
    drainKeyFifo();
    refreshIndicator();
    return ret;
}

static void finishPython(int ret) {
    home_sel=0;
    if (ret==PY_CALC) launchCalc();
    else if (ret==PY_HOME) switchPage(PAGE_APPS);
    else if (ret==PY_SHUTDOWN) performShutdown();
    else if (ret==PY_FILES) switchPage(PAGE_FILES);
    else renderFullUI();
}

static void fmActivateSelected(void) {
    if (fm_count == 0U && fm_notice != NULL) {
        if (fm_path_buf == NULL) {
            openFileManager();
        } else {
            refreshDir();
        }
        renderFullUI();
        return;
    }
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &entry = fm_entries[fm_sel];
    if (entry.name == NULL || entry.name[0] == '\0') {
        return;
    }

    size_t path_len = strlen(fm_path_buf);
    if (!fmAppendPath(entry.name, path_len, entry.is_dir)) {
        return;
    }
    if (entry.is_dir) {
        refreshDir();
    } else {
        fm_notice = NULL;
        if (IsPythonFile(entry.name)) {
            /* Release 7 KiB file-list buffers during MicroPython execution, then
             * restore the directory listing if returning to Files. */
            uint32_t saved_sel = fm_sel;
            uint32_t saved_scroll = fm_scroll;
            freeDirEntries();
            int ret=openPython(fm_path_buf);
            if (ret==PY_BACK) {
                fmReturnToList(fm_path_buf + path_len, false, saved_sel, saved_scroll);
            } else {
                fm_path_buf[path_len]='\0';
            }
            finishPython(ret);
            return;
        }
        openFileViewer(fm_path_buf, entry.name);
        fm_path_buf[path_len] = '\0';
    }
    renderFullUI();
}

static void fmDeleteSelected(void) {
    if (fm_count == 0U || fm_entries == NULL || fm_sel >= fm_count || fm_path_buf == NULL) {
        return;
    }
    const FmEntry &entry = fm_entries[fm_sel];
    if (entry.name == NULL || entry.name[0] == '\0' ||
        strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
        return;
    }

    size_t path_len = strlen(fm_path_buf);
    if (!fmAppendPath(entry.name, path_len, false)) {
        return;
    }

    const char *title = entry.is_dir ? UI_DEL_DIR_TITLE : UI_DEL_FILE_TITLE;
    char escaped[48];
    UI_Modal::drawCard(uidisp, title, displayFilePath(entry.name, escaped), UI_DEL_CONFIRM_HINT);
    if (waitModalKey() != KEY_ENTER) {
        fm_path_buf[path_len] = '\0';
        renderFullUI();
        return;
    }

    UI_Modal::drawCard(uidisp, title, UI_WAIT_TEXT, NULL);
    FRESULT res = entry.is_dir ? FS_DeleteFolderOrFile(fm_path_buf) : f_unlink(fm_path_buf);
    fm_path_buf[path_len] = '\0';
    sys_disk_valid = false;

    uint32_t old_sel = fm_sel;
    refreshDir();
    fm_sel = old_sel;
    fmEnsureVisible();
    if (res != FR_OK && fm_notice == NULL) {
        fm_notice = (res == FR_NOT_ENOUGH_CORE) ? UI_FILES_OOM : UI_FILES_DELETE_ERR;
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
        char hms[9];
        formatClock(hms, true);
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
                        formatHumanSize((uint32_t)fno->fsize, sz);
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

static void drawPageSet(uint32_t rows) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *row_labels[SET_ITEM_COUNT] = {
        UI_SET_PWR,
        UI_SET_CONTRAST,
        UI_SET_AUTOOFF,
        UI_SET_SWAP,
        UI_SET_AUTO_CAS,
        UI_SET_CLOCK,
        UI_SET_CHARGE
    };

    uidisp->beginFrame();
    const bool full = rows == UINT32_MAX;
    if (full) {
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    }

    const int row_w = 244;
    const int rx_end = 4 + row_w - 6; /* right-align anchor = 242 */

    for (int r = 0; r < SET_VISIBLE_ROWS; r++) {
        int idx = set_scroll + r;
        if (idx >= SET_ITEM_COUNT) break;

        if (!(rows & (1U << idx))) continue;
        int ry = 18 + r * 18;
        bool focused = (idx == set_sel);
        if (!full) uidisp->draw_box(4, ry, 4 + row_w - 1, ry + 17, -1, UI_COL_WHITE);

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
        case SET_POWER: { /* Power Save */
            char ps = config_get_power_save();
            const char *ps_val = (ps == 'S') ? UI_SET_PWR_SAVE :
                                 ((ps == 'L') ? UI_SET_PWR_LOW : UI_SET_PWR_OFF);
            int vw = uidisp->measure_text_px(ps_val, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, ps_val);
            break;
        }
        case SET_CONTRAST: { /* LCD Contrast */
            char cbuf[12];
            desktopDigits(cbuf, config_get_contrast());
            int vw = uidisp->measure_text_px(cbuf, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, cbuf);
            break;
        }
        case SET_AUTO_OFF: { /* Auto Off */
            uint8_t mins = config_get_auto_off_min();
            char abuf[12];
            if (mins == 0U) {
                static_assert(sizeof(abuf) >= sizeof(UI_SET_PWR_OFF), "setting label");
                memcpy(abuf, UI_SET_PWR_OFF, sizeof(UI_SET_PWR_OFF));
            } else {
                char *p = desktopDigits(abuf, mins);
                *p++ = 'm';
                *p = '\0';
            }
            int vw = uidisp->measure_text_px(abuf, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, abuf);
            break;
        }
        case SET_MEM_SWAP: { /* Memory Swap */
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
        case SET_AUTO_START: { /* Auto Start: Off / Calc */
            int am = config_get_auto_start();
            const char *am_val = (am == AUTO_START_CALC) ? "Calc" : UI_SET_PWR_OFF;
            int vw = uidisp->measure_text_px(am_val, 12);
            uidisp->draw_text_raw(rx_end - vw, ry + 2, 12, fg, -1, am_val);
            break;
        }
        case SET_CLOCK: { /* Clock (normal or inline edit mode) */
            uint32_t sec = ll_rtc_get_sec();
            char hh[4], mm[4], ss[4];
            twoDigits(hh, (sec / 3600U) % 24U);
            twoDigits(mm, (sec / 60U) % 60U);
            twoDigits(ss, sec % 60U);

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
        case SET_USB_CHARGE: /* USB Charge */
#if CONFIG_ENABLE_USB_CHARGING
            uidisp->draw_toggle(rx_end - 22, ry + 3, config_get_enable_charge(), focused);
#else
        {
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
            break;
        }
#endif
        default:
            break;
        }
        uidisp->resetClip();
    }

    if (full) uidisp->draw_scrollbar(LCD_PIX_W - 5, 18, 90, SET_ITEM_COUNT, SET_VISIBLE_ROWS, (uint32_t)set_scroll);
    uidisp->endFrame();
}

static void setMoveFocus(int next) {
    const int previous = set_sel, scroll = set_scroll;
    set_sel = next;
    setEnsureVisible();
    if (scroll != set_scroll) drawPageSet();
    else drawPageSet((1U << previous) | (1U << set_sel));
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
    static const KeyHint hints[] = {
        { "HOME",    "Menu",     "APPS",    "Calc"     },
        { "VIEWS",   "Back/Last","F1-F6",   "Tabs"     },
        { "SH+ON",   "Off",      "ON++/-",  "Contrast" },
        { "ON+F5",   "Recovery", "ON+F6",   "Reboot"   },
        { "Boot F2", "USB",      "Boot F3", "EDB"      }
    };

    for (size_t i = 0; i < sizeof(hints) / sizeof(hints[0]); i++) {
        int y = 58 + i * 10;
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

static void clearDesktopModifiers(void) {
    if (alpha || shift) {
        alpha = shift = 0;
        refreshIndicator();
    }
}

static void switchPage(int newPage, bool redraw) {
    if (newPage < 0 || newPage >= PAGE_COUNT) return;

    if (curPage == PAGE_FILES && newPage != PAGE_FILES) {
        freeFileManager();
    }
    if (curPage == PAGE_SET && newPage != PAGE_SET) {
        clock_edit_mode = false;
        config_flush_if_dirty();
    }
    clearDesktopModifiers();
    if (curPage != PAGE_APPS) lastDesktopPage = curPage;
    curPage = newPage;

    if (curPage == PAGE_FILES) {
        openFileManager();
    } else if (curPage == PAGE_TERM) {
        initConsole();
    } else if (curPage == PAGE_SYS) {
        sysRefreshDisk();
    } else if (curPage == PAGE_SET) {
        setEnsureVisible();
    }

    if (redraw) renderFullUI();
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
    case SET_POWER: { /* Power Save */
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
    case SET_CONTRAST: { /* LCD Contrast (20..110 step 5, live preview) */
        int cur = (int)config_get_contrast();
        int next = cur + (dir >= 0 ? 5 : -5);
        if (next < 20) next = 20;
        if (next > 110) next = 110;
        config_set_contrast((uint8_t)next);
        ll_disp_set_contrast((uint8_t)next);
        drawPageSet(1U << set_sel);
        break;
    }
    case SET_AUTO_OFF: { /* Auto Off: 0 / 5 / 10 / 15 min */
        static const uint8_t kAutoOffSteps[4] = { 0, 5, 10, 15 };
        uint8_t cur = config_get_auto_off_min();
        int idx = 0;
        for (int i = 0; i < 4; i++) {
            if (kAutoOffSteps[i] == cur) { idx = i; break; }
        }
        idx = (dir >= 0) ? ((idx + 1) & 3) : ((idx + 3) & 3);
        config_set_auto_off_min(kAutoOffSteps[idx]);
        drawPageSet(1U << set_sel);
        break;
    }
    case SET_MEM_SWAP: { /* Memory Swap */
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
    case SET_AUTO_START: { /* Auto Start: Off / Calc */
        int am = config_get_auto_start();
        config_set_auto_start((am == AUTO_START_CALC) ? AUTO_START_OFF : AUTO_START_CALC);
        drawPageSet(1U << set_sel);
        break;
    }
    case SET_CLOCK: { /* Clock -> enter inline field edit */
        clock_edit_mode = true;
        clock_edit_field = 0;
        uidisp->beginFrame();
        drawPageSet(1U << set_sel);
        drawSoftkeyBar();
        uidisp->endFrame();
        break;
    }
    case SET_USB_CHARGE: { /* USB Charge */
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
        console->clearInput();
        if (term_hist_pos >= 0 && term_hist_pos < term_hist_count) {
            console->handleInput(term_hist[term_hist_pos]);
        }
        return;
    }

    /* Unshifted ON or SHIFT+BACKSPACE clears current command line */
    if (key == KEY_ON || (key == KEY_BACKSPACE && shift != 0)) {
        if (shift != 0) {
            shift = 0;
            refreshIndicator();
            drawTopBar();
        }
        console->clearInput();
        return;
    }
    if (key == KEY_LEFT) {
        if (console->cmd_len > 0U) {
            console->handleInput("\b");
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
        K(KEY_2, "2", "?", "Y", "y")
        K(KEY_3, "3", "%", "Z", "z")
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
        K(KEY_DIVISION, "/", "\\", "N", "n")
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
        drawTopBar();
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

    // Outside the terminal, Shift is a one-shot modifier even on an
    // ignored key. A consumed page jump must not turn the next ON into Off.
    const bool paged=shift && (key==KEY_UP || key==KEY_DOWN);
    if (is_trig && shift && key!=KEY_SHIFT && curPage!=PAGE_TERM) {
        shift=0;
        refreshIndicator();
        drawTopBar();
    }
    if(curPage==PAGE_FILES && finderActive() && key!=KEY_SHIFT &&
       key!=KEY_HOME && key!=KEY_APPS) {
        finderKey(paged ? (key==KEY_UP ? KEY_LEFT : KEY_RIGHT) : key,is_rep);
        return;
    }
    /* Global modifier keys (2-state Shift toggle) */
    if (is_trig && key == KEY_SHIFT) {
        shift = shift ? 0 : 1;
        refreshIndicator();
        drawTopBar();
        return;
    }
    if (is_trig && key == KEY_ALPHA) {
        /* Cycle: 0 (off) -> 2 (a..z sticky) -> 1 (A..Z sticky) -> 0 */
        alpha = (alpha == 0) ? 2 : ((alpha == 2) ? 1 : 0);
        refreshIndicator();
        return;
    }

    if (is_trig && key == KEY_APPS) {
        launchCalc();
        return;
    }
    if (is_trig && key == KEY_HOME) {
        home_sel = 0;
        switchPage(PAGE_APPS);
        return;
    }

    // ON and VIEWS back out one level. On Apps only VIEWS reopens
    // the last tab. Term keeps ON for clearing its current input.
    if (is_trig && (key==KEY_VIEWS || (key==KEY_ON && curPage!=PAGE_APPS && curPage!=PAGE_TERM))) {
        clearDesktopModifiers();
        if (curPage == PAGE_FILES && viewer_active) {
            closeFileViewer();
            renderFullUI();
            return;
        }
        if (curPage == PAGE_SET && clock_edit_mode) {
            clock_edit_mode = false;
            uidisp->beginFrame();
            drawPageSet(1U << SET_CLOCK);
            drawSoftkeyBar();
            uidisp->endFrame();
            return;
        }
        if (curPage == PAGE_FILES && fmGoParent()) {
            renderFullUI();
            return;
        }
        switchPage(curPage == PAGE_APPS ? lastDesktopPage : PAGE_APPS);
        return;
    }

    if (paged && curPage==PAGE_FILES)
        key=key==KEY_UP ? KEY_SUBTRACTION : KEY_PLUS;
    if (paged && curPage==PAGE_SET && !clock_edit_mode) {
        int next=set_sel+(key==KEY_UP ? -SET_VISIBLE_ROWS : SET_VISIBLE_ROWS);
        if (next<0) next=0;
        if (next>=SET_ITEM_COUNT) next=SET_ITEM_COUNT-1;
        if (set_sel!=next) setMoveFocus(next);
        return;
    }

    /* ---- Sub-mode 1: Built-in Text Viewer ---- */
    if (curPage == PAGE_FILES && viewer_active) {
        const uint32_t previous = viewer_top;
        uint32_t vis_lines = viewerVisibleLines();
        uint32_t max_top = (viewer_line_count > vis_lines)
                               ? (viewer_line_count - vis_lines) : 0U;
        switch (key) {
        case KEY_UP:
            if (viewer_top > 0U) {
                viewer_top--;
                drawPageViewer(previous);
            }
            break;
        case KEY_DOWN:
            if (viewer_top < max_top) {
                viewer_top++;
                drawPageViewer(previous);
            }
            break;
        case KEY_9:
        case KEY_F4:
            if (is_trig && viewer_top != max_top) {
                viewer_top = max_top;
                drawPageViewer(previous);
            }
            break;
        case KEY_0:
        case KEY_F1:
            if (is_trig && viewer_top != 0U) {
                viewer_top = 0U;
                drawPageViewer(previous);
            }
            break;
        case KEY_F2:
        case KEY_SUBTRACTION: {
            uint32_t step = (vis_lines > 1U) ? (vis_lines - 1U) : 1U;
            uint32_t next_top = (viewer_top > step) ? (viewer_top - step) : 0U;
            if (next_top != viewer_top) {
                viewer_top = next_top;
                drawPageViewer(previous);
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
                drawPageViewer(previous);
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
            drawPageSet(1U << SET_CLOCK);
            uidisp->endFrame();
            break;
        case KEY_F2:
        case KEY_UP:
        case KEY_PLUS:
            adjustClockField(clock_edit_field, +1);
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet(1U << SET_CLOCK);
            uidisp->endFrame();
            break;
        case KEY_F3:
        case KEY_LEFT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 2) % 3;
                drawPageSet(1U << SET_CLOCK);
            }
            break;
        case KEY_F4:
        case KEY_RIGHT:
            if (is_trig) {
                clock_edit_field = (clock_edit_field + 1) % 3;
                drawPageSet(1U << SET_CLOCK);
            }
            break;
        case KEY_F5:
        case KEY_F6:
        case KEY_ENTER:
            if (is_trig) {
                clock_edit_mode = false;
                uidisp->beginFrame();
                drawPageSet(1U << SET_CLOCK);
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
        case KEY_RIGHT: case KEY_LEFT: case KEY_DOWN: case KEY_UP: {
            const int previous = home_sel;
            if (moveHomeFocus(key)) drawPageApps(previous);
            break;
        }
        case KEY_1:
            clearDesktopModifiers();
            launchCalc();
            break;
        case KEY_0:
            clearDesktopModifiers();
            launchCalc(KEY_0); // same as Lab > Keys
            break;
        case KEY_4: case KEY_5: case KEY_6:
        case KEY_7: case KEY_8: case KEY_9:
            clearDesktopModifiers();
            launchCalc(appsdeck::route(key));
            break;
        case KEY_2:
        case KEY_3:
        case KEY_ENTER:
            if (key == KEY_2 || (key == KEY_ENTER && home_sel == 4)) {
                finishPython(openPython(nullptr));
            } else if (key == KEY_3 || home_sel == 3) {
                clearDesktopModifiers();
                drainKeyFifo();
                int ret = RunSurfaceApp(uidisp);
                drainKeyFifo();
                home_sel = 0;
                refreshIndicator();
                if (ret == SURFACE_CALC) launchCalc();
                else if (ret == SURFACE_SHUTDOWN) performShutdown();
                else renderFullUI();
            } else if (home_sel == 0) launchCalc();
            else switchPage(home_sel < 3 ? home_sel : home_sel - 1);
            break;
        default:
            break;
        }
        break;

    case PAGE_FILES:
        switch (key) {
        case KEY_MATH:
        case KEY_PLOT:
            if(is_trig)finderStart(key==KEY_PLOT);
            break;
        case KEY_0:
            if (is_trig && fm_sel > 0U) fmSelect(0U);
            break;
        case KEY_9:
            if (is_trig && fm_sel + 1U < fm_count) fmSelect(fm_count - 1U);
            break;
        case KEY_UP:
            if (fm_count > 0U && fm_sel > 0U) {
                fmSelect(fm_sel - 1U);
            }
            break;
        case KEY_DOWN:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fmSelect(fm_sel + 1U);
            }
            break;
        case KEY_SUBTRACTION:
            if (fm_count > 0U && fm_sel > 0U) {
                fmSelect(fm_sel > FM_VISIBLE_ROWS ? fm_sel - FM_VISIBLE_ROWS : 0U);
            }
            break;
        case KEY_PLUS:
            if (fm_count > 0U && fm_sel + 1U < fm_count) {
                fmSelect(fm_sel + FM_VISIBLE_ROWS);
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
                setMoveFocus(set_sel - 1);
            }
            break;
        case KEY_DOWN:
            if (set_sel + 1 < SET_ITEM_COUNT) {
                setMoveFocus(set_sel + 1);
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
        uidisp->draw_text_centered(24, 56, LCD_PIX_W - 48, 12, UI_COL_INK, -1, "Formatting...");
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
        /* Do not dispatch the boot bypass key as a desktop shortcut. */
        drainKeyFifo();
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

            bool set_clock_vis = (curPage == PAGE_SET && SET_CLOCK >= set_scroll &&
                                  SET_CLOCK < set_scroll + SET_VISIBLE_ROWS);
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
                    drawPageSet((set_clock_vis ? 1U << SET_CLOCK : 0U) |
                                (swap_expired ? 1U << SET_MEM_SWAP : 0U));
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
