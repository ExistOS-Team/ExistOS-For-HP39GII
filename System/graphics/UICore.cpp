#include "FreeRTOS.h"
#include "task.h"

#include "SystemUI.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HomeDeck.h"
#include "applications/user/workbench/GridNavigation.h"
#include "DatumIcons.h"
#include "DatumChrome.h"
#include "DatumMenu.h"
#include "DatumForm.h"
#include "FileSpot.h"
#include "FileOps.h"
#include "keyboard_gii39.h"
#include "SysConf.h"
#include "sys_llapi.h"

#include "UICore.h"
#include "UIClock.h"
#include "UI_Config.h"
#include "UI_English.h"
#include "UI_build_stamp.h"
#include "SystemConfig.h"
#include "crush/CrashLog.h"
#include "filesystem/fatfs/ff.h"
#include "SystemFs.h"
#include "timestamp.h"
#include "UILang.h"
#include "ViewerFont.h"
#include "applications/user/calc/CalcApp.h"
#include "applications/user/calc/CalcSession.h"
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
#define FM_MAX_ENTRIES       (256U)
#define FM_NAME_ARENA_BYTES  (4096U)
#define VIEWER_MAX_BYTES     (4096U)
#define VIEWER_COLS          (40U)
#define VIEWER_VISIBLE_LINES (11U)
static_assert(VIEWER_COLS == (LCD_PIX_W - 12U) / 6U, "text preview glyphs per row");
enum SettingRow {
    SET_POWER, SET_CONTRAST, SET_AUTO_OFF, SET_MEM_SWAP,
    SET_AUTO_START, SET_CLOCK, SET_USB_CHARGE, SET_LANGUAGE, SET_ITEM_COUNT
};
static constexpr unsigned SET_VISIBLE_ROWS=5U; // R9 1x5 standard settings menu + 18px Row 6 desc

UI_Display *uidisp = NULL;
SimpShell *console = NULL;
volatile bool UIForceRefresh = false;

static int curPage = PAGE_APPS;
static int home_sel = 0; // published digits minus one; same order as the physical grid
static int8_t desktop_help_page = -1; // above Apps; never changes current/recent tab
static int set_sel = 0;
static int set_scroll = 0;
static bool clock_edit_mode = false;
static int clock_edit_field = 0; /* 0=HH, 1=MM, 2=SS */
static uint32_t swap_reboot_notice_until = 0U;

static int alpha = 0; /* 0=off, 1=A..Z, 2=a..z */
static int shift = 0; /* 0=off, 1=shift */

/* Auto-power-off & low-battery protection state */
static TickType_t g_last_activity = 0U;
static TickType_t g_last_power_sample = 0U;
static TickType_t g_last_auto_off = 0U;
enum class AutoOffReason : uint8_t { None, Idle, LowBattery };
static bool g_auto_off_attempted = false;
static AutoOffReason g_auto_off_reason = AutoOffReason::None;
static uint8_t g_low_batt_secs = 0U;

/* Terminal 4-entry command history */
#define TERM_HIST_MAX 4
static char term_hist[TERM_HIST_MAX][80];
static int term_hist_count = 0;
static int term_hist_pos = -1;

// On this ARM926 port the ISR getter is also safe from task context:
// it reads the aligned 32-bit volatile tick, without masking VM IRQs.
static inline TickType_t uiMonotonicTicks()
{
    static_assert(sizeof(TickType_t) == sizeof(uint32_t), "UI needs a 32-bit tick counter");
    return xTaskGetTickCountFromISR();
}

void SystemNotifyUserActivity(void) {
    g_last_activity = uiMonotonicTicks();
}

bool SystemCheckAutoPowerOff(void) {
    // A stalled, invalid or user-adjusted RTC must not change safety cadence.
    const TickType_t now = uiMonotonicTicks();
    if (TickType_t(now - g_last_power_sample) < pdMS_TO_TICKS(1000U)) return false;
    g_last_power_sample = now;
    const uint32_t mv = ll_get_bat_voltage();
    /* Low-battery protection: 400..950 mV for 15 successive 1 Hz samples. */
    if (mv >= 400U && mv <= 950U) {
        if (g_low_batt_secs < 15U) ++g_low_batt_secs;
    } else {
        g_low_batt_secs = 0U;
    }

    const uint32_t mins = config_get_auto_off_min();
    const bool idle = mins > 0U && mv >= 400U &&
        TickType_t(now - g_last_activity) >= pdMS_TO_TICKS(mins * 60000U);
    if (g_low_batt_secs < 15U && !idle) return false;
    // Don't reopen a failed automatic shutdown card every second. Manual
    // SHIFT+ON is unaffected. Failure never authorizes a power cut here.
    if (g_auto_off_attempted && TickType_t(now - g_last_auto_off) < pdMS_TO_TICKS(30000U))
        return false;
    g_auto_off_attempted = true;
    g_last_auto_off = now;
    g_auto_off_reason = g_low_batt_secs >= 15U ? AutoOffReason::LowBattery : AutoOffReason::Idle;
    return true;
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
struct FileActions {
    enum Mode { Closed, Menu, Rename, Folder, File } mode;
    unsigned row, layer, cursor;
    bool cut;
    char name[256];
    char *source;
    const char *error;
};
// Store the optional modal owner with the existing heap path. Files is
// the only page that allocates this context; no new permanent RAM.
struct FilePath {
    FileActions *actions;
    char path[FM_PATH_MAX];
    char focus[sizeof(FILINFO::fname)];
    char query[64];
    uint32_t selection,scroll,viewerTop;
    bool wasViewer,wasFinder;
};
static FilePath *parkedFiles=nullptr;
static FilePath *fmPath() {
    return fm_path_buf ? reinterpret_cast<FilePath*>(fm_path_buf - offsetof(FilePath,path)) : nullptr;
}
static FileActions *fmActions() { return fm_path_buf ? fmPath()->actions : nullptr; }
static void drawFileActions(int previous = -1);
static const char *fm_notice = NULL;
static FmEntry *fm_entries = NULL;
static char *fm_name_arena = NULL;
static uint16_t fm_count = 0U;  // At most 256 entries, including the full list.
static bool fm_extra = false;   // At least one name did not fit.
static uint32_t fm_sel = 0U;
static uint32_t fm_scroll = 0U;
static unsigned fmVisibleRows() {
    return fm_notice && fm_count ? UI_Chrome::MenuRows::count : UI_Chrome::FullRows::count;
}


/* Built-in Text Viewer state (heap-allocated only while open) */
static bool viewer_active = false;
static bool viewer_utf8=false;
static bool viewer_glyphs_incomplete=false;
static viewerfont::Bank *viewer_bank=nullptr;
static const uint8_t *viewerExtra(uint32_t cp) {return viewer_bank ? viewer_bank->get(cp):nullptr;}
static char *viewer_buf = NULL;
static uint32_t viewer_len = 0U;
static uint32_t viewer_file_size = 0U;
// One bookmark per 128 source bytes, including the line covering byte zero.
struct ViewerMark { uint16_t line, offset; };
static_assert(sizeof(ViewerMark)==4 && VIEWER_MAX_BYTES<65536, "small preview index");
static ViewerMark *viewer_marks = NULL;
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
static uint32_t paintedClockMinute = UINT32_MAX;
static uint32_t paintedClockSecond = UINT32_MAX;
static uint32_t paintedBatteryMv;
// Proof from the last full desktop top bar, not a second screen model.
struct DesktopShiftProof {
    uint32_t battery;
    uint8_t rx,page,alpha,shift;
    char power;
    bool swap,zh,ready;
};
static DesktopShiftProof desktopShiftProof{};
static void drawTopBar(const uint32_t *sample = nullptr);
static void drawSoftkeyBar(void);
static void drawPageApps(int previous = -1,bool busy=false);
static void drawPageFiles(void);
static uint32_t viewerVisibleLines(void);
static void drawPageViewer(uint32_t previous = UINT32_MAX);
static void drawPageSys(bool full = true);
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

static uint32_t waitModalKey(bool explicitChoice=false) {
    drainKeyFifo();
    for (;;) {
        SystemUICheckSuspendPoint();
        uint32_t ev = ll_vm_pop_key();
        if (ev != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U && (!explicitChoice || key==KEY_ENTER || key==KEY_F6 || key==KEY_ON)) {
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

struct UiClock {
    TickType_t rtc_advanced = 0U;
    TickType_t last_probe = 0U;
    TickType_t session_tick = 0U;
    uint32_t rtc = UINT32_MAX;
    uint32_t session_sec = 0U;
    bool advanced = false;
    bool session = false;
    bool edited = false;

    uint32_t sample()
    {
        // TIMROT/FreeRTOS tick is separate from RTC SECONDS and its copy
        // controller. Unsigned differences work across a tick rollover.
        const TickType_t now = uiMonotonicTicks();
        // A time explicitly set for this session remains in effect until
        // reboot, even if analog seconds later become readable.
        if (!edited && (!session || TickType_t(now - last_probe) >= pdMS_TO_TICKS(500U))) {
            last_probe = now;
            const uint32_t raw = ll_rtc_get_sec();
            if (raw != UINT32_MAX && raw != rtc) {
                if (rtc != UINT32_MAX) advanced = true;
                rtc = raw;
                rtc_advanced = now;
                session = false;
                return rtc % UI_CLOCK_DAY;
            }
            if (!session && raw != UINT32_MAX &&
                TickType_t(now - rtc_advanced) < pdMS_TO_TICKS(3500U)) {
                return rtc % UI_CLOCK_DAY;
            }
            if (!session) {
                // A single frozen boot sample cannot establish a time of day.
                // After a working clock is lost, continue from its last tick.
                session = true;
                session_tick = advanced ? rtc_advanced : 0U;
                session_sec = advanced ? rtc % UI_CLOCK_DAY : 0U;
            }
        }
        const TickType_t ticks_per_second = configTICK_RATE_HZ;
        const TickType_t elapsed = TickType_t(now - session_tick) / ticks_per_second;
        if (elapsed != 0U) {
            session_tick += elapsed * ticks_per_second;
            session_sec = (session_sec + elapsed) % UI_CLOCK_DAY;
        }
        return session_sec | UI_CLOCK_SESSION;
    }
};
static UiClock displayClock;

} // UI entry points above retain C linkage; display time is C++ only.
uint32_t UIClockSample() { return displayClock.sample(); }
extern "C" {

static void formatClock(char (&out)[9], bool seconds, uint32_t shown) {
    const uint32_t sec = shown & ~UI_CLOCK_SESSION;
    twoDigits(out, (sec / 3600U) % 24U);
    out[2] = ':';
    twoDigits(out + 3, (sec / 60U) % 60U);
    if (seconds) {
        out[5] = ':';
        twoDigits(out + 6, sec % 60U);
    }
}

static void adjustClockField(int field, int delta) {
    const uint32_t shown = UIClockSample();
    const uint32_t sec = shown & ~UI_CLOCK_SESSION;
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

    const uint32_t new_sec = (uint32_t)hh * 3600U + (uint32_t)mm * 60U + (uint32_t)ss;
    if (shown & UI_CLOCK_SESSION) {
        displayClock.session_sec = new_sec;
        displayClock.session_tick = uiMonotonicTicks();
        displayClock.edited = true;
    } else {
        const uint32_t day_base = displayClock.rtc - sec;
        if (new_sec < UINT32_MAX - day_base)
            ll_rtc_set_sec(day_base + new_sec);
    }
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

static int foldDirByte(unsigned c) {
    if (c<128U) return c-'A'<=25U ? c|32U : c;
    return tolower(c);
}

static int ciStrCmp(const char *a, const char *b) {
    if (a == nullptr) return b == nullptr ? 0 : -1;
    if (b == nullptr) return 1;
    for (;;) {
        const unsigned x=(unsigned char)*a++, y=(unsigned char)*b++;
        if (x==y) {
            if (!x) return 0;
            continue;
        }
        const int diff=foldDirByte(x)-foldDirByte(y);
        if (diff) return diff;
    }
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

static datum_session::AppId sessionAppForDesk(unsigned desk,bool slots) {
    using datum_session::AppId;
    if (desk==KEY_PLOT || desk==KEY_SYMB || desk==KEY_NUM) return AppId::Plot2D;
    if (slots) return desk==KEY_4 ? AppId::Matrix : AppId::Data;
    switch (desk) {
    case 0:      return AppId::Calc;
    case KEY_4:  return AppId::Data;
    case KEY_5:  return AppId::Solver;
    case KEY_6:  return AppId::Matrix;
    case KEY_7:  return AppId::Systems;
    case KEY_8:  return AppId::Prob;
    case KEY_9:  return AppId::Ref;
    default:     return AppId::Calc;
    }
}

static void launchCalc(unsigned desk=0,bool slots=false) {
    /* Release file buffers before allocating Calc and always return to Apps.
     * Study and graph shortcuts preserve their launcher origin. HOME (no
     * shortcut) explicitly opens Calc; its return card is always 1. */
    const bool graph=desk==KEY_PLOT||desk==KEY_SYMB||desk==KEY_NUM;
    const int returnFocus=desk?home_sel:0;
    home_sel=returnFocus;
    switchPage(PAGE_APPS, false);
    config_flush_if_dirty();
    drainKeyFifo();
    datum_session::setActiveApp(sessionAppForDesk(desk,slots), uint8_t(returnFocus));
    int ret = graph ? RunCalcGraph(uidisp,desk) : slots ? RunCalcSlots(uidisp,desk==KEY_4) :
              !desk ? RunNativeCalc(uidisp) : RunStudyTool(uidisp,desk);
    drainKeyFifo();
    // The locked busy launcher may temporarily require card 1. Returning
    // from the session must restore the original entry, not that lock.
    home_sel=returnFocus;
    shift = 0;
    alpha = 0;
    refreshIndicator();
    if (ret == CALC_EXIT_SHUTDOWN) {
        performShutdown();
        return;
    }
    datum_session::setActiveApp(datum_session::AppId::Desktop, uint8_t(curPage));
    renderFullUI();
}

static void launchSurface(void) {
    home_sel = 2;
    clearDesktopModifiers();
    drainKeyFifo();
    datum_session::setActiveApp(datum_session::AppId::Plot3D, 2U);
    int ret = RunSurfaceApp(uidisp);
    drainKeyFifo();
    refreshIndicator();
    if (ret == SURFACE_SHUTDOWN) {
        performShutdown();
        return;
    }
    if (ret == SURFACE_CALC) {
        launchCalc();
        return;
    }
    datum_session::setActiveApp(datum_session::AppId::Desktop, uint8_t(curPage));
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
    desktopShiftProof.ready=false;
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
    desktopShiftProof.ready=false;
    if (uidisp != NULL) {
        uidisp->releaseBuffer();
    }
}

void UI_Resume(void) {
    desktopShiftProof.ready=false;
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
    case PAGE_APPS:  return "ExistOS";
    case PAGE_FILES: return UI_TAB_FILES;
    case PAGE_TERM:  return UI_TAB_TERM;
    case PAGE_SYS:   return UI_TAB_SYS;
    case PAGE_SET:   return UI_TAB_SET;
    case PAGE_INFO:  return UI_TAB_INFO;
    default:         return UI_APP_TITLE;
    }
}

/* Escape only the display copy. FatFs always receives the original bytes. */
static unsigned visibleFileChar(unsigned char ch) {
    return ch >= 0x20U && ch <= 0x7EU && ch != '\\' ? 1U : 4U;
}

static const char *displayFilePath(const char *path, char (&out)[48], unsigned budget=44) {
    static const char hex[] = "0123456789ABCDEF";
    unsigned len = 0;
    const char *begin = path;
    unsigned width = 0;
    while (*path && width<=budget) width+=visibleFileChar((unsigned char)*path++);
    path = begin;
    if (width>budget) {
        // Walk backwards over source bytes to keep the suffix, without
        // cutting into an escape sequence or changing the FatFs name.
        const char *end = begin+strlen(begin);
        path = end;
        const unsigned tail = budget>3 ? budget-3 : 0;
        width = 0;
        while (path>begin) {
            unsigned next=visibleFileChar((unsigned char)path[-1]);
            if (next>tail-width) break;
            width+=next;
            --path;
        }
        out[len++]='.';
        out[len++]='.';
        out[len++]='.';
    }
    while (*path) {
        const unsigned char ch = (unsigned char)*path++;
        if (visibleFileChar(ch)==1) {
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

static const char *activeTopContext(char (&escaped)[48],unsigned budget) {
    if(curPage==PAGE_APPS)return UI_TR("Apps","应用");
    if(curPage==PAGE_SET)return clock_edit_mode?UI_TR("Clock","时钟"):"";
    if(curPage!=PAGE_FILES)return "";
    if(viewer_active) {
        const char *name=viewer_name[0]?viewer_name:fm_path_buf;
        return displayFilePath(name&&*name?name:"/",escaped,budget);
    }
    if(finderActive()) {
        const filefind::Search search(viewer_name);
        const char *filter=search.filter()==filefind::Search::Scripts?".py":
                    search.filter()==filefind::Search::Folders?UI_TR("folders","目录"):UI_TR("all","全部");
        snprintf(escaped,sizeof(escaped),UI_TR("Find %s","查找 %s"),UIFontLabelStart(filter));
        return escaped;
    }
    if(const auto *m=fmActions()) {
        switch(m->mode) {
        case FileActions::Menu:{
            const char *label=UI_TR("Actions","操作");
            const unsigned fixed=unsigned(uidisp->measure_text_px(label,12)/6)+1;
            if(fm_entries && fm_sel<fm_count && budget>=fixed+4) {
                char q[48];displayFilePath(fm_entries[fm_sel].name,q,budget-fixed);
                snprintf(escaped,sizeof(escaped),"%s %s",label,q);return escaped;
            }
            return label;
        }
        case FileActions::Rename:return UI_TR("Rename","重命名");
        case FileActions::Folder:return UI_TR("New folder","新建文件夹");
        case FileActions::File:return UI_TR("New file","新建文件");
        default:break;
        }
    }
    // Count has priority; shorten the display copy of longer paths only.
    char q[48],count[12];char *end=desktopDigits(count,fm_count);
    if(fm_extra)*end++='+';
    *end=0;
    const unsigned fixed=unsigned(end-count)+(ui_language_zh?4U:2U);
    if(budget>=fixed+4) {
        displayFilePath(fm_path_buf&&*fm_path_buf?fm_path_buf:"/",q,budget-fixed);
        snprintf(escaped,sizeof(escaped),UI_TR("%s %s","%s项 %s"),count,q);
    } else snprintf(escaped,sizeof(escaped),UI_TR("%s items","%s项"),count);
    return escaped;
}

static bool staticDesktopTitle() {
    // The Files title includes dynamic path/count; Settings shows a dynamic 1/2 page pill.
    return desktop_help_page<0 && !clock_edit_mode && curPage!=PAGE_FILES && curPage!=PAGE_SET;
}

// The key reference owns its top title and page status. Preserve both on
// Shift / minute changes instead of restoring the underlying desktop title.
static void drawDesktopHelpCard() {
    uidisp->beginFrame();
    DrawCalcKeymapCard(uidisp,unsigned(desktop_help_page));
    UI_Chrome::modifier(uidisp,210,shift!=0);
    uidisp->endFrame();
}

static void drawTopBar(const uint32_t *sample) {
    desktopShiftProof.ready=false;
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    if(desktop_help_page>=0) {
        paintedClockSecond=sample?*sample:UIClockSample();
        paintedClockMinute=UIClockMinute(paintedClockSecond);
        paintedBatteryMv=ll_get_bat_voltage();
        drawDesktopHelpCard();
        return;
    }

    uidisp->beginFrame();
    uidisp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    UI_Chrome::topBar(uidisp);

    /* Right-to-left status cluster (font 8, y = 3 centered inside 0..13) */
    int rx = LCD_PIX_W - 5;

    char hm[9];
    const uint32_t sec = sample ? *sample : UIClockSample();
    paintedClockSecond = sec;
    paintedClockMinute = UIClockMinute(sec);
    formatClock(hm, false, sec);
    if (sec & UI_CLOCK_SESSION) {
        memmove(hm + 1, hm, 6U);
        hm[0] = '~';
    }
    int hm_w = uidisp->measure_text_px(hm, 8);
    rx -= hm_w;
    uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_INK, -1, hm);

    rx -= 6;
    uint32_t mv = ll_get_bat_voltage();
    paintedBatteryMv = mv;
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
    uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_SECONDARY, -1, bat);

    if (MemorySwapEnable) {
        rx -= 5;
        int swp_w = uidisp->measure_text_px("SWP", 8);
        rx -= swp_w;
        uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_SECONDARY, -1, "SWP");
    }

    char ps = config_get_power_save();
    if (ps == 'S' || ps == 'L') {
        rx -= 5;
        char ps_s[2] = { ps, '\0' };
        rx -= 6;
        uidisp->draw_text_raw(rx, UI_TOPBAR_Y + 3, 8, UI_COL_INK, -1, ps_s);
    }

    if (alpha) {
        rx-=27;
        UI_Chrome::topBadge(uidisp,rx,22,alpha==1 ? "A-Z" : "a-z");
    }
    const int unshiftedRx=rx;
    if (shift) {
        rx -= 21;
        UI_Chrome::modifier(uidisp,rx,true);
    }

    // A fixed identity and a separately bounded, immediately adjacent context.
    if(rx>26) {
        int titleRight=rx-5;
        if(curPage==PAGE_SET && !clock_edit_mode && SET_ITEM_COUNT>SET_VISIBLE_ROWS) {
            const unsigned setPages=(SET_ITEM_COUNT+SET_VISIBLE_ROWS-1U)/SET_VISIBLE_ROWS;
            const unsigned setPage=unsigned(set_sel)/SET_VISIBLE_ROWS+1U;
            titleRight=UI_Chrome::pagePill(uidisp,setPage,setPages,titleRight);
        } else if(curPage==PAGE_FILES && !viewer_active && !finderActive() &&
                  (!fmActions() || !fmActions()->mode)) {
            const unsigned rows=fmVisibleRows();
            if(fm_count>rows)titleRight=UI_Chrome::pagePill(uidisp,1U+fm_sel/rows,1U+(fm_count-1U)/rows,titleRight);
        }
        const char *title=curPage==PAGE_SET?UI_TR("Settings","设置"):
            curPage==PAGE_SYS?UI_TR("System","系统"):curPage==PAGE_TERM?UI_TR("Terminal","终端"):
            desktopTitle(curPage);
        char escaped[48];
        const int titleWidth=uidisp->measure_text_px(title,12);
        const int room=titleRight-titleWidth-14;
        const char *context=activeTopContext(escaped,unsigned(room>0?room/6:0));
        UI_Chrome::titleStatus(uidisp,title,context,titleRight);
        // Partial SHIFT updates can be used only if neither glyph cluster
        // needs reflow on the narrower frame.
        const int full=titleWidth+(*context?uidisp->measure_text_px(context,UIFontIsLabel(context)?12:8)+7:0);
        bool stable=staticDesktopTitle() && full<=unshiftedRx-31;
        if(stable) desktopShiftProof={mv<400U ? 0U : mv/100U,uint8_t(unshiftedRx),
            uint8_t(curPage),uint8_t(alpha),uint8_t(shift),ps,MemorySwapEnable,ui_language_zh,true};
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

static void drawSoftkeyBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *labels[UI_SOFTKEY_COUNT]={"","","","","",UI_SK_BACK};

    if (desktop_help_page>=0) {
        labels[0]=UI_TR("Prev","前页");
        labels[1]=UI_TR("Next","后页");
    } else if (curPage == PAGE_FILES && viewer_active) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[3] = UI_TR("End","末尾");
    } else if (curPage==PAGE_FILES && fmActions() && fmActions()->mode) {
        labels[4]=fmActions()->mode==FileActions::Menu?UI_TR("Open","打开"):UI_TR("Save","保存");
        labels[5]=UI_TR("Cancel","取消");
    } else if (curPage == PAGE_FILES && finderActive()) {
        const filefind::Search search(viewer_name);
        labels[0] = search.numeric()?"abc":"123";
        labels[1] = ".py";
        labels[2] = UI_TR("Dirs","目录");
        labels[3] = UI_TR("Reset","重置");
        labels[4] = search.count()?UI_TR("Find","查找"):"";
    } else if(curPage==PAGE_FILES) {
        const bool ready=fm_path_buf && SystemFSIsMounted();
        const bool item=ready && fm_entries && fm_sel<fm_count;
        labels[0]=ready?UI_TR("Find","查找"):"";
        labels[1]=UI_TR("Reload","重载");
        labels[2]=ready?UI_TR("Action","操作"):"";
        labels[3]=item?UI_TR("Delete","删除"):"";
        labels[4]=item?UI_TR("Open","打开"):"";
    } else if (curPage == PAGE_SET && clock_edit_mode) {
        labels[0] = "-";
        labels[1] = "+";
        labels[2] = "<";
        labels[3] = ">";
        labels[4] = UI_SK_DONE;
    } else if(curPage==PAGE_SET) {
        const bool adjust=CONFIG_ENABLE_USB_CHARGING||set_sel!=SET_USB_CHARGE;
        labels[0]=UI_TR("Pg-","上页");
        labels[1]=UI_TR("Pg+","下页");
        labels[2]=adjust?"-":"";
        labels[3]=adjust?"+":"";
        labels[4]=adjust?(set_sel==SET_CLOCK?UI_TR("Edit","编辑"):UI_TR("Change","切换")):"";
    } else if(curPage!=PAGE_APPS) {
        if(curPage==PAGE_SYS)labels[0]=UI_TR("Reload","重载");
    } else {
        for (int i = 0; i < UI_SOFTKEY_COUNT; ++i) labels[i] = desktopTitle(i);
        labels[0]=UI_TR("Open","打开");
    }

    UI_SoftBar::paint(uidisp,labels);
}

// Desktop SHIFT changes modifier status but not the commands' labels.
static void drawDesktopShift() {
    auto &proof=desktopShiftProof;
    bool partial=uidisp && uidisp->hasBuffer() && proof.ready && staticDesktopTitle() &&
        proof.page==curPage && proof.alpha==alpha && proof.shift!=shift &&
        proof.swap==MemorySwapEnable && proof.zh==ui_language_zh && proof.power==config_get_power_save();
    if(partial) {
        const uint32_t mv=ll_get_bat_voltage();
        partial=proof.battery==(mv<400U ? 0U : mv/100U) &&
            paintedClockMinute==UIClockMinute(UIClockSample());
    }
    if(partial) {
        uidisp->beginFrame();
        uidisp->setClip(0,UI_TOPBAR_Y,LCD_PIX_W-1,UI_TOPBAR_Y+UI_TOPBAR_H-1);
        UI_Chrome::modifier(uidisp,int(proof.rx)-21,shift!=0);
        uidisp->resetClip();
        uidisp->endFrame();
        proof.shift=shift;
    } else drawTopBar();
    // Desktop captions, active marker and rule do not change on Shift.
}

/* ============================================================================
 * Page 0: Apps (Modern Home Launcher)
 * ============================================================================ */

// The nine equal cards preserve physical 1..9 assignments: on-screen
// reading order matches the keyboard, and the focus rail matches list rows.
static const char *homeTileName(unsigned i){
    static constexpr const char *en[]={"Calc","Python","3D Plot","Data","Solver","Matrix","Systems","Chance","Reference"};
    static constexpr const char *zh[]={"\x1f" "计算","Python","\x1f" "三维绘图","\x1f" "数据","\x1f" "求解","\x1f" "矩阵","\x1f" "系统电路","\x1f" "概率分布","\x1f" "工程速查"};
    static_assert(sizeof(en)/sizeof(en[0])==appsdeck::count && sizeof(zh)/sizeof(zh[0])==appsdeck::count);
    return ui_language_zh?zh[i]:en[i];
}
static void drawAppSpot(unsigned i,bool busy){
    if(i>=appsdeck::count)return;
    const auto q=appsdeck::spots[i];
    const bool enabled=!busy||i==0,on=enabled&&i==unsigned(home_sel);
    const uint8_t fg=enabled?UI_COL_INK:UI_COL_MUTED;
    const uint8_t paper=on?UI_COL_FOCUS_BG:UI_COL_WHITE;
    // Datum R9 Option A ("Precision Instrument"): airy white cards with hairline
    // 187 border; focused card uses 221 wash + crisp 17 rounded border + 2px left
    // accent rail + inverted 17/255 corner badge; disabled uses quiet 204 border.
    if(enabled) {
        UI_Chrome::deckTile(uidisp,q.x,q.y,q.w,q.h,on,UI_COL_WHITE);
    } else {
        uidisp->draw_round_rect(q.x,q.y,q.w,q.h,UI_COL_PILL_BG,UI_COL_WHITE);
    }
    static_assert(datum_icons::height+1==30-13,"native icon meets label baseline");
    datum_icons::draw(uidisp,i,q.x+(q.w-datum_icons::width)/2,q.y+1,enabled,paper);
    uidisp->draw_text_centered(q.x+3,q.y+q.h-13,q.w-6,12,fg,-1,homeTileName(i));

    if(enabled) {
        if(on) {
            // Anti-inversion rule: crisp white fill + 1px ink rounded border + ink digit.
            uidisp->draw_round_rect(q.x+q.w-13,q.y+2,11,11,UI_COL_INK,UI_COL_WHITE);
            uidisp->draw_char_ascii(q.x+q.w-10,q.y+4,char('1'+i),8,UI_COL_INK,-1);
        } else {
            UI_Chrome::indexStyled(uidisp,q.x+q.w-13,q.y+2,char('1'+i),false);
        }
    }
}
static void drawPageApps(int previous,bool busy){
    uidisp->beginFrame();
    if(previous<0){
        uidisp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
        for(unsigned i=0;i<appsdeck::count;++i)drawAppSpot(i,busy);
    }else{drawAppSpot(previous,busy);if(home_sel!=previous)drawAppSpot(home_sel,busy);}
    uidisp->endFrame();
}
static bool moveHomeFocus(int key){
    const int old=home_sel;
    home_sel=appsdeck::focus(old,key);
    return old!=home_sel;
}
void SystemDrawCalcHome(int key, bool cancelling) {
    desktopShiftProof.ready=false;
    // Same desktop and selection, same FIFO consumer. No second app,
    // config writes, file operations or recursion into keyMsg while busy.
    if (uidisp==NULL || !uidisp->hasBuffer()) return;
    // No other app can take the single CAS worker until it has parked.
    // Don't move focus to, or paint a numeric badge on, unavailable apps.
    (void)key;home_sel=0;
    uidisp->beginFrame();
    UI_Chrome::topBar(uidisp);
    UI_Chrome::titleStatus(uidisp,"ExistOS",cancelling?UI_TR("Cancelling","正在取消计算"):
                                  UI_TR("Calculating  1: resume","正在计算  1 返回"));
    drawPageApps(-1,true);
    uidisp->draw_rect(0,112,256,15,-1,UI_COL_SURFACE);
    uidisp->draw_text_centered(0,ui_language_zh ? 113 : 116,256,ui_language_zh ? 12 : 8,UI_COL_INK,-1,
        cancelling ? UI_TR("Please wait","请稍候") :
                     UI_TR("ON: cancel  |  Open apps when done","ON 取消  完成后打开应用"));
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
    viewerfont::close(viewer_bank);viewer_bank=nullptr;viewer_utf8=false;viewer_glyphs_incomplete=false;
    viewer_error = NULL;
    free(viewer_buf);
    viewer_buf = NULL;
    free(viewer_marks);
    viewer_marks = NULL;
    viewer_len = 0U;
    viewer_file_size = 0U;
    viewer_line_count = 0U;
    viewer_top = 0U;
    viewer_name[0] = '\0';
}

static void freeFileManager(void) {
    if(auto *m=fmActions()){
        free(m->source);
        free(m);
    }
    closeFileViewer();
    freeDirEntries();
    free(fmPath());
    fm_path_buf = NULL;
    fm_notice = NULL;
}

// Retain only the path, selected filename, search and unfinished action.
// Releasing list/preview buffers avoids carrying a second working set into CAS.
static void parkFileManager(){
    if(!fm_path_buf)return;
    auto *p=fmPath();
    p->focus[0]=0;
    if(fm_entries&&fm_sel<fm_count)strncpy(p->focus,fm_entries[fm_sel].name,sizeof(p->focus)-1);
    p->focus[sizeof(p->focus)-1]=0;
    p->selection=fm_sel;p->scroll=fm_scroll;
    p->wasViewer=viewer_active;p->wasFinder=finderActive();p->viewerTop=viewer_top;
    memcpy(p->query,viewer_name,sizeof(p->query));
    closeFileViewer();freeDirEntries();fm_path_buf=nullptr;fm_notice=nullptr;parkedFiles=p;
}
static void openFileViewer(const char *,const char *);
static void fmEnsureVisible(void);
static bool fmAppendPath(const char *,size_t,bool);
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
    // Strict comparison rejects equal-fold neighbors, preserving stable ties.
    if (i==1U && fm_count>=16U) {
        uint32_t end=2U; // the first pair was already strictly descending
        while (end<fm_count && fmLess(fm_entries[end],fm_entries[end-1U])) ++end;
        if (end==fm_count) {
            for (uint32_t l=0,r=fm_count-1U;l<r;++l,--r) {
                const FmEntry one=fm_entries[l];
                fm_entries[l]=fm_entries[r];
                fm_entries[r]=one;
            }
            return;
        }
    }
    const bool longFirstRun=i>=8U;
    // Many directories accumulate already sorted batches. Only attempt run
    // discovery after a substantial prefix; cap space and failed scan work.
    uint16_t ends[9];
    unsigned runs=0;
    if (i>=16U) {
        ends[runs++]=0;
        ends[runs++]=i;
        for (uint32_t j=i+1; j<fm_count; ++j) {
            if (fmLess(fm_entries[j],fm_entries[j-1U])) {
                if (runs==8U) { runs=0; break; }
                ends[runs++]=j;
            }
        }
        if (runs) ends[runs]=fm_count;
    }

    unsigned src = 0;
    for (i = 0; i < fm_count; ++i) fm_entries[i].order[src] = (uint8_t)i;
    if (runs) {
        while (runs>1U) {
            for (unsigned k=0;k<runs;k+=2U) {
                const uint32_t lo=ends[k], mid=ends[k+1U];
                const uint32_t end=k+2U<=runs ? ends[k+2U] : mid;
                uint32_t a=lo,b=mid;
                for (uint32_t out=lo;out<end;++out) {
                    const bool right=a==mid ||
                        (b<end && fmLess(fm_entries[fm_entries[b].order[src]],
                                         fm_entries[fm_entries[a].order[src]]));
                    fm_entries[out].order[src ^ 1U]=fm_entries[right ? b++ : a++].order[src];
                }
                ends[k/2U+1U]=end;
            }
            runs=(runs+1U)/2U;
            src^=1U;
        }
    } else for (uint32_t width = 1; width < fm_count; width *= 2U) {
        for (uint32_t lo = 0; lo < fm_count; lo += 2U * width) {
            uint32_t mid = lo + width, end = mid + width;
            if (mid > fm_count) mid = fm_count;
            if (end > fm_count) end = fm_count;
            // FAT directories generally contain runs of nearly sorted names.
            // Preserve the two ordered runs without repeatedly comparing
            // their common prefix. Equality still keeps on-disk order.
            if (mid == end || (longFirstRun && width >= 4U &&
                !fmLess(fm_entries[fm_entries[mid].order[src]],
                        fm_entries[fm_entries[mid-1U].order[src]]))) {
                for (uint32_t i=lo;i<end;++i)
                    fm_entries[i].order[src ^ 1U]=fm_entries[i].order[src];
                continue;
            }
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
    if(fm_path_buf)parkFileManager();
    const bool resumed=parkedFiles!=nullptr;
    auto *path=resumed?parkedFiles:static_cast<FilePath*>(malloc(sizeof(FilePath)));
    if (!path) {
        fm_notice = UI_FILES_OOM;
        return;
    }
    parkedFiles=nullptr;
    fm_path_buf=path->path;
    if(!resumed){memset(path,0,sizeof(*path));fm_path_buf[0]='/';}
    refreshDir();
    if(resumed){
        fm_sel=path->selection;fm_scroll=path->scroll;
        bool found=false;
        for(unsigned i=0;path->focus[0]&&i<fm_count;++i)if(!strcmp(path->focus,fm_entries[i].name)){
            fm_sel=i;found=true;break;
        }
        fmEnsureVisible();
        if(path->actions&&!found&&path->actions->mode==FileActions::Rename)path->actions->mode=FileActions::Closed;
        if(path->wasViewer&&found&&!fm_entries[fm_sel].is_dir){
            size_t len=strlen(fm_path_buf);
            if(fmAppendPath(fm_entries[fm_sel].name,len,false)){
                openFileViewer(fm_path_buf,fm_entries[fm_sel].name);fm_path_buf[len]=0;
                const unsigned visible=viewerVisibleLines();
                unsigned maxTop=viewer_line_count>visible?viewer_line_count-visible:0;
                viewer_top=path->viewerTop<maxTop?path->viewerTop:maxTop;
            }
        }else if(path->wasFinder){
            memcpy(viewer_name,path->query,sizeof(viewer_name));
            filefind::Search(viewer_name).index(fm_entries,fm_count,fm_sel);
        }
    }
}

static uint32_t viewerVisibleLines(void) {
    constexpr unsigned first=UI_CONTENT_Y+2;
    const unsigned bottom=(viewer_file_size>VIEWER_MAX_BYTES||viewer_glyphs_incomplete)?UI_Chrome::descriptionRule:UI_SOFTKEY_Y;
    const unsigned pitch=viewer_utf8?12U:8U;
    return (bottom-first)/pitch; // [first,bottom): no cropped row or warning overlap
}

static uint32_t viewerAdvanceLine(uint32_t pos) {
    if(viewer_utf8)return viewerfont::line(viewer_buf,viewer_len,pos);
    const uint32_t room = viewer_len-pos;
    const uint32_t stop = pos+(room>VIEWER_COLS?VIEWER_COLS:room);
    while(pos<stop && viewer_buf[pos]!='\n' && viewer_buf[pos]!='\r') ++pos;
    // At exactly 40 columns a following newline still terminates this row.
    if(pos<viewer_len && viewer_buf[pos]=='\r') ++pos;
    if(pos<viewer_len && viewer_buf[pos]=='\n') ++pos;
    return pos;
}

static bool viewerBuildLineIndex(void) {
    const uint32_t n=(viewer_len+127U)>>7;
    viewer_marks=(ViewerMark *)malloc(n*sizeof(ViewerMark));
    if(!viewer_marks)return false;
    uint32_t index=0, line=0;
    for(uint32_t pos=0;pos<viewer_len;++line){
        const uint32_t next=viewerAdvanceLine(pos);
        if((index<<7)<next){
            viewer_marks[index++]={(uint16_t)line,(uint16_t)pos};
        }
        pos=next;
    }
    viewer_line_count=line;
    return true;
}

// Draw only the requested band. One binary lookup, then sequential text.
static uint32_t viewerLineStart(uint32_t line){
    uint32_t lo=0, hi=(viewer_len+127U)>>7;
    while(lo+1<hi){
        const uint32_t mid=(lo+hi)>>1;
        if(viewer_marks[mid].line<=line)lo=mid; else hi=mid;
    }
    uint32_t pos=viewer_marks[lo].offset;
    // Dense one-byte lines (e.g. a blank notes file): every line consumes
    // at least one byte, so equality proves the entire block is unit stride.
    const uint32_t endLine=(lo+1<((viewer_len+127U)>>7)) ? viewer_marks[lo+1].line : viewer_line_count;
    const uint32_t endPos=(lo+1<((viewer_len+127U)>>7)) ? viewer_marks[lo+1].offset : viewer_len;
    if(endLine-viewer_marks[lo].line==endPos-pos)
        return pos+(line-viewer_marks[lo].line);
    for(uint32_t j=viewer_marks[lo].line;j<line;++j)pos=viewerAdvanceLine(pos);
    return pos;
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
    {   // File encoding belongs to its contents, not to the UI language.
        const char *s=viewer_buf,*end=s+viewer_len;
        while(s<end){
            // ASCII, including embedded NUL, never selects the UTF-8
            // viewer. Skip whole aligned words only in the actual buffer.
            if (!(reinterpret_cast<uintptr_t>(s)&3U)) {
                while (end-s>=4) {
                    uint32_t data;
                    memcpy(&data,__builtin_assume_aligned(s,4),sizeof data);
                    if (data&0x80808080U) break;
                    s+=4;
                }
                if(s==end)break;
            }
            if(uint8_t(*s)<128){++s;continue;}
            auto cp=UIFontNext(s,end);
            if(cp>=128 && cp!=0xfffd){viewer_utf8=true;break;}
        }
        // A preview ending mid-codepoint must not draw a fragment of the next row.
        if(viewer_utf8 && viewer_len<viewer_file_size) {
            unsigned i=viewer_len;
            while(i && viewer_len-i<3 && (uint8_t(viewer_buf[i-1])&0xc0)==0x80)--i;
            if(i){
                unsigned lead=uint8_t(viewer_buf[i-1]), available=viewer_len-i+1;
                unsigned need=lead>=0xf0 && lead<=0xf4 ? 4 : lead>=0xe0 && lead<=0xef ? 3 : lead>=0xc2 && lead<=0xdf ? 2 : 1;
                if(available<need)viewer_buf[viewer_len=i-1]=0;
            }
        }
    }
    if (!viewerBuildLineIndex()) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_len = 0U;
        viewer_error = UI_FILES_OOM;
    } else if(viewer_utf8 && SystemFSIsMounted())viewer_bank=viewerfont::open(viewer_buf,viewer_buf+viewer_len,viewer_glyphs_incomplete);
}

static void drawPageViewer(uint32_t previous) {
    uidisp->beginFrame();
    const int start_y = UI_CONTENT_Y + 2;
    const uint32_t line_h = viewer_utf8 ? 12U : 8U;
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
                         start_y+vis_lines*line_h-1, -1, UI_COL_WHITE);
    } else {
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    }

    if (viewer_error != NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, viewer_error);
        uidisp->endFrame();
        return;
    }
    if (viewer_line_count == 0U || viewer_buf == NULL || viewer_marks == NULL) {
        uidisp->draw_text_centered(8, UI_CONTENT_Y + 40, LCD_PIX_W - 16, 12, UI_COL_MUTED, -1, UI_VIEWER_EMPTY);
        uidisp->endFrame();
        return;
    }

    bool truncated = (viewer_file_size > VIEWER_MAX_BYTES);
    uint32_t pos = viewer_top+first<viewer_line_count ? viewerLineStart(viewer_top+first) : viewer_len;
    for (uint32_t r = first; r < limit; r++) {
        uint32_t li = viewer_top + r;
        if (li >= viewer_line_count) break;
        if(viewer_utf8){
            static_assert(viewerfont::Columns==VIEWER_COLS,"viewer grid");
            char line[viewerfont::LineBytes];
            pos=viewerfont::line(viewer_buf,viewer_len,pos,&line);
            uidisp->draw_utf8(4,start_y+int(r*line_h),240,12,UI_COL_TEXT,-1,line,false,viewerExtra);
            continue;
        }
        char line[VIEWER_COLS + 1U];
        uint32_t n = 0;
        while(pos<viewer_len && n<VIEWER_COLS){
            unsigned char ch=(unsigned char)viewer_buf[pos];
            if (ch == '\r' || ch == '\n') break;
            ++pos;
            if (ch == '\t') {
                ch = ' ';
            } else if (ch < 0x20U || ch > 0x7EU) {
                ch = '.';
            }
            line[n++] = (char)ch;
        }
        if(pos<viewer_len && viewer_buf[pos]=='\r') ++pos;
        if(pos<viewer_len && viewer_buf[pos]=='\n') ++pos;
        line[n] = '\0';
        uidisp->draw_text_raw(4, start_y + (int)(r * line_h), 8, UI_COL_TEXT, -1, line);
    }

    if ((truncated || viewer_glyphs_incomplete) && first == 0 && limit == vis_lines) {
        char tbuf[48];const char *notice=tbuf;
        if (viewer_glyphs_incomplete)
            notice=truncated ? UI_TR("First 4K; some glyphs missing","预览前 4K，部分字形缺失") :
                               UI_TR("Some glyphs are missing","部分字形缺失");
        else {
            char fsz[12];formatHumanSize(viewer_file_size,fsz);
            snprintf(tbuf,sizeof(tbuf),UI_TR("Preview: first 4K of %s","预览前 4K，总计 %s"),fsz);
        }
        UI_Chrome::descriptionBand(uidisp,notice,nullptr,true);
    }

    if (viewer_line_count > vis_lines) {
        uidisp->draw_scrollbar(LCD_PIX_W - 5, start_y, vis_lines*line_h,
                               viewer_line_count, vis_lines, viewer_top);
    }

    uidisp->endFrame();
}

static void drawFileRows(uint32_t previous,bool showDigits=true) {
    const bool full = previous == FM_MAX_ENTRIES;
    const unsigned visible=fmVisibleRows();
    const bool has_sb=(fm_count>visible);
    const int row_right=has_sb?(LCD_PIX_W-8):(LCD_PIX_W-2);
    const int list_y0=visible==UI_Chrome::MenuRows::count?UI_Chrome::MenuRows::top:UI_Chrome::FullRows::top;
    for (uint32_t r=0;r<visible;++r) {
        uint32_t idx = fm_scroll + r;
        if (idx >= fm_count) break;
        if (!full && idx != previous && idx != fm_sel) continue;
        int ry = list_y0 + (int)(r * 16U);
        bool selected = (idx == fm_sel);

        UI_Chrome::rowFocus(uidisp,4,ry,row_right-3,15,selected);
        const uint8_t fg = UI_COL_TEXT, muted = UI_COL_MUTED;

        if(showDigits)UI_Chrome::indexStyled(uidisp,22,UI_Chrome::baseline(ry,15,11),char('1'+r),selected);
        const FmEntry &e = fm_entries[idx];
        // Keep directory and document shapes distinguishable without
        // spending three character cells on a repeated "[D]" prefix.
        if (e.is_dir) {
            uidisp->draw_rect(8,ry+3,5,2,-1,fg);
            uidisp->draw_rect(8,ry+5,12,7,fg,-1);
            uidisp->draw_hline(9,18,ry+7,muted);
        } else {
            uidisp->draw_vline(10,ry+3,ry+12,muted);
            uidisp->draw_hline(11,15,ry+3,muted);
            uidisp->draw_line(15,ry+3,18,ry+6,muted);
            uidisp->draw_vline(18,ry+6,ry+12,muted);
            uidisp->draw_hline(11,17,ry+12,muted);
            uidisp->draw_hline(12,16,ry+8,muted);
        }

        int name_right = row_right - 5;
        if (!e.is_dir) {
            char sz_buf[12];
            formatHumanSize(e.size, sz_buf);
            int sw = uidisp->measure_text_px(sz_buf, 8);
            uidisp->draw_text_raw(row_right - 5 - sw, ry + 4, 8, muted, -1, sz_buf);
            name_right = row_right - 10 - sw;
        }

        int name_x = 38;
        int max_nw = name_right - name_x;
        if (max_nw >= 18 && e.name != NULL) {
            uidisp->setClip(name_x, ry, name_right, ry + 15);
            char escaped[48];
            uidisp->draw_text_raw(name_x,ry+1,12,fg,-1,
                                 displayFilePath(e.name,escaped,unsigned(max_nw/6)));
            uidisp->resetClip();
        }
    }

    if(has_sb && full)uidisp->draw_scrollbar(LCD_PIX_W-5,list_y0+1,16*visible-2,fm_count,visible,fm_scroll);

}

static void drawFinder(int previous = -1, unsigned first = 0) {
    const filefind::Search search(viewer_name);
    uidisp->beginFrame();
    const bool full = previous < 0;
    if (full) {
        uidisp->draw_rect(0,14,256,98,-1,UI_COL_WHITE);
        uidisp->draw_round_rect(4,16,248,16,UI_COL_BORDER,UI_COL_SURFACE);
        uidisp->draw_text_raw(9,20,8,UI_COL_MUTED,-1,search.numeric()?"123":"abc");
        uidisp->draw_text_raw(35,20,8,UI_COL_INK,-1,search.query());
        const unsigned len=(unsigned)strlen(search.query());
        if(len<filefind::Search::MaxText)
            uidisp->draw_vline(35+int(len)*6,19,28,UI_COL_INK);
        else uidisp->draw_text_raw(165,ui_language_zh ? 18 : 20,ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,UI_TR("max","已满"));
    } else {
        // Redraw only the counter; query, insertion cursor and footer
        // do not change with rank. The counter uses at most 8 characters.
        uidisp->draw_rect(198,20,48,8,-1,UI_COL_SURFACE);
    }
    char buf[16];
    char *p=desktopDigits(buf,search.count()?search.rank()+1:0);
    *p++='/';
    p=desktopDigits(p,search.count());
    if(fm_extra){*p++='+';*p=0;}
    uidisp->draw_text_raw(246-int(p-buf)*6,20,8,UI_COL_INK,-1,buf);
    if(fm_entries==NULL || !SystemFSIsMounted() || search.saved()!=fm_count) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,UI_TR("Listing unavailable","目录不可用"));
    } else if(!search.count()) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,UI_TR("No matches","没有匹配项"));
        uidisp->draw_text_centered(4,ui_language_zh?70:72,248,ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("BS to edit or F4 to reset","BS 编辑  F4 清空"));
    } else for(unsigned i=0,at=search.first(),id=filefind::Search::Capacity,last=0;
               i<filefind::Search::Rows && at<search.count();++i,++at) {
        const bool focus=at==search.rank();
        if (!full && first==search.first() && !focus && at!=unsigned(previous)) continue;
        // The five visible ranks are consecutive. Resolve only the first
        // changed row from rank zero, then advance through the same bitmap.
        if (id==filefind::Search::Capacity) id=search.id(at);
        else while (last<at && id<filefind::Search::Capacity) {
            id=search.nextId(id);
            ++last;
        }
        if(id>=fm_count)break;
        last=at;
        const FmEntry &e=fm_entries[id];
        using ResultRows=UI_RowBands<33,UI_SOFTKEY_Y,filefind::Search::Rows,15>;
        const int y=ResultRows::at(i);
        UI_Chrome::rowFocus(uidisp,4,y,248,15,focus);
        if(e.is_dir && ui_language_zh)
            uidisp->draw_text_raw(8,y+1,12,UI_COL_MUTED,-1,UI_TR("DIR","目录"));
        else uidisp->draw_text_raw(10,y+4,8,UI_COL_MUTED,-1,e.is_dir?"DIR":"  >");
        char text[34];
        search.label(e.name,text);
        uidisp->draw_text_raw(34,y+4,8,UI_COL_TEXT,-1,text);
    }
    // Filter is already shown by its active softkey, and a '+' by the
    // result count denotes a partial directory. Leave the fifth row to names.
    uidisp->endFrame();
}

static void drawPageFiles(void) {
    if(fmActions() && fmActions()->mode){drawFileActions();return;}
    if(finderActive()){drawFinder();return;}
    if (viewer_active) {
        drawPageViewer();
        return;
    }

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    // Directory path/count lives in the top bar. Only a meaningful
    // operation notice earns the lower band; six full rows otherwise.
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
    if(fm_notice)UI_Chrome::descriptionBand(uidisp,fm_notice,nullptr,false);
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
    const unsigned rows=fmVisibleRows();
    fm_scroll=fm_sel/rows*rows;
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
    const unsigned previous=search.rank(), first=search.first();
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
    const bool moving = action == Search::Redraw && previous != search.rank();
    drawFinder(moving ? int(previous) : -1,first);
    if(action==Search::Rebuild || key==KEY_F1 || key==KEY_NUM || key==KEY_ALPHA) {
        drawTopBar();
        drawSoftkeyBar();
    }
    uidisp->endFrame();
}

static void fmSelect(uint32_t index) {
    const uint32_t previous = fm_sel, scroll = fm_scroll;
    fm_sel = index;
    fmEnsureVisible();
    if (scroll != fm_scroll || !fm_entries || !SystemFSIsMounted()) {
        drawTopBar(); // keep the page marker with the newly painted list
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

// Reselecting Files refreshes this folder, not the root. Preserve exact
// FAT spelling when restoring focus; only the independent path/clipboard
// allocations survive refreshDir().
[[gnu::noinline]] static void fmReloadCurrent(void) {
    char name[sizeof(FILINFO::fname)] = {};
    bool directory = false;
    const uint32_t selection = fm_sel, scroll = fm_scroll;
    if (fm_entries && fm_sel < fm_count) {
        const FmEntry &entry = fm_entries[fm_sel];
        strcpy(name, entry.name);
        directory = entry.is_dir;
    }
    refreshDir();
    fm_sel = selection;
    fm_scroll = scroll;
    for (uint32_t i = 0U; name[0] && i < fm_count; ++i) {
        const FmEntry &entry = fm_entries[i];
        if (entry.is_dir == directory && strcmp(entry.name,name)==0) {
            fm_sel = i;
            break;
        }
    }
    fmEnsureVisible();
    renderFullUI();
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
        fmEnsureVisible();
        drawTopBar();drawPageFiles();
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
    datum_session::setActiveApp(datum_session::AppId::Python, 1U);
    int ret=RunPythonApp(uidisp,path);
    drainKeyFifo();
    refreshIndicator();
    return ret;
}

static void finishPython(int ret) {
    // A script opened in Files keeps its existing return destination.
    // A direct/shifted Python launcher entry retains card 2 on Apps/Back.
    if(curPage!=PAGE_APPS)home_sel=0;
    if (ret==PY_CALC) launchCalc();
    else if (ret==PY_HOME) {
        datum_session::setActiveApp(datum_session::AppId::Desktop, uint8_t(PAGE_APPS));
        switchPage(PAGE_APPS);
    }
    else if (ret==PY_SHUTDOWN) performShutdown();
    else if (ret==PY_FILES) {
        datum_session::setActiveApp(datum_session::AppId::Desktop, uint8_t(PAGE_FILES));
        switchPage(PAGE_FILES);
    }
    else {
        datum_session::setActiveApp(datum_session::AppId::Desktop, uint8_t(curPage));
        renderFullUI();
    }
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
            if (ret==PY_BACK || ret==PY_FILES) {
                fmReturnToList(fm_path_buf + path_len, false, saved_sel, saved_scroll);
            } else {
                fm_path_buf[path_len]='\0';
            }
            finishPython(ret==PY_FILES ? PY_BACK : ret);
            return;
        }
        openFileViewer(fm_path_buf, entry.name);
        fm_path_buf[path_len] = '\0';
    }
    renderFullUI();
}

// Datum R9 2x5 Standard Menu source for File Actions (6 items on 1 page + Row 6 desc).
static const char *fileActionDesc(void *ctx,unsigned i,char *buf,size_t cap) {
    const auto &m=*static_cast<const FileActions*>(ctx);
    switch(i) {
    case 0: return UI_TR("Rename focused file or folder","修改当前文件或文件夹名称");
    case 1: return UI_TR("Mark focused file for copy","将当前文件加入文件剪贴板");
    case 2: return UI_TR("Mark focused file for move (cut)","将当前文件标记为移动（剪切）");
    case 3: {
        const char *src=m.source?strrchr(m.source,'/'):nullptr;
        if(!src)return UI_TR("Clipboard empty","剪贴板为空");
        char escaped[48];
        const char *name=displayFilePath(src+1,escaped,22);
        snprintf(buf,cap,m.cut?UI_TR("Paste (move): %s","粘贴：%s（移动）")
                              :UI_TR("Paste (copy): %s","粘贴：%s（复制）"),name);
        return buf;
    }
    case 4: return UI_TR("Create new folder here","在当前目录下创建新文件夹");
    case 5: return UI_TR("Create empty text or .py file","在当前目录下创建空白文本/脚本");
    default: return nullptr;
    }
}

static datum::MenuSource makeFileActionMenu(FileActions &m) {
    static datum::MenuItem items[6];
    items[0]={UI_TR("Rename","重命名"),nullptr,nullptr};
    items[1]={UI_TR("Copy","复制"),nullptr,nullptr};
    items[2]={UI_TR("Cut","剪切"),nullptr,nullptr};
    items[3]={UI_TR("Paste","粘贴"),nullptr,nullptr};
    items[4]={UI_TR("New folder","新建文件夹"),nullptr,nullptr};
    items[5]={UI_TR("New file","新建文件"),nullptr,nullptr};
    datum::MenuSource src{};
    src.items=items;
    src.count=6U;
    src.layout=datum::MenuLayout::TwoCol;
    src.numbered=true;
    src.ctx=&m;
    src.descFn=fileActionDesc;
    return src;
}

// Negative previous repaints the entire card; otherwise it identifies the
// previous menu row, or requests only the editable bands of a name form.
static void drawFileActions(int previous) {
    auto &m=*fmActions();
    const bool full=previous<0;
    uidisp->beginFrame();
    if(full){
        // Standalone utility screen: action identity is in the top bar.
        drawTopBar();
        uidisp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    }
    if(m.mode==FileActions::Menu){
        const datum::MenuSource src=makeFileActionMenu(m);
        datum::StandardMenu::draw(uidisp,src,m.row,full?-1:previous);
    } else {
        const unsigned start=m.cursor>33 ? m.cursor-33 : 0;
        constexpr unsigned visible=35;
        const unsigned len=strlen(m.name);
        // Unified Datum R9 rounded input field (retiring legacy black-framed box).
        UI_Chrome::inputField(uidisp,11,44,234,18,uint8_t(datum_chrome::InputStyle::Edit));
        // Hidden filename content is not part of the saved name. Keep both
        // indicators outside the text/caret columns, including on a redraw.
        if(start)uidisp->draw_char_ascii(15,49,'<',8,UI_COL_MUTED,-1);
        if(len-start>visible){
            char part[visible+1];
            memcpy(part,m.name+start,visible);
            part[visible]='\0';
            uidisp->draw_text_raw(21,49,8,UI_COL_TEXT,-1,part);
            uidisp->draw_char_ascii(237,49,'>',8,UI_COL_MUTED,-1);
        } else uidisp->draw_text_raw(21,49,8,UI_COL_TEXT,-1,m.name+start);
        uidisp->draw_vline(21+6*(m.cursor-start),48,58,UI_COL_INK);
        uidisp->draw_rect(12,68,72,8,-1,UI_COL_WHITE);
        uidisp->draw_text_raw(12,68,8,UI_COL_MUTED,-1,m.layer==0 ? "ALPHA: abc" : m.layer==1 ? "ALPHA: ABC" : "ALPHA: 123");
        if(m.error) UI_Chrome::descriptionBand(uidisp,m.error,nullptr,true);
        else UI_Chrome::descriptionBand(uidisp,UI_TR("ALPHA cycles abc/ABC/123; ENTER saves","ALPHA 切换大小写/数字，ENTER 保存"),nullptr,false);
    }
    if(full)drawSoftkeyBar();
    uidisp->endFrame();
}

static void drawSystemNotice(const char *title,const char *body,const char *hint,
                             const char *cancel=nullptr) {
    if(uidisp==nullptr || !uidisp->hasBuffer())return;
    const char *const keys[UI_SOFTKEY_COUNT]={nullptr,nullptr,nullptr,nullptr,nullptr,cancel};
    uidisp->beginFrame();
    // A file confirmation/working sheet owns the keys. Keep its list
    // context and focus, but erase every underlying direct-key glyph
    // before overlaying the fixed-height card (which clips rows 1 and 6).
    drawFileRows(FM_MAX_ENTRIES,false);
    UI_Modal::drawCard(uidisp,title,body,hint);
    UI_SoftBar::paint(uidisp,keys);
    uidisp->endFrame();
}

static void fmActionEnd(const char *notice=nullptr){
    fmActions()->mode=FileActions::Closed;
    if(notice)fm_notice=notice;
    fmEnsureVisible();
    renderFullUI();
}

static const FmEntry *fmActionEntry(){
    return fm_entries && fm_sel<fm_count ? fm_entries+fm_sel : nullptr;
}

static void fmClearSource(FileActions &m){
    free(m.source);
    m.source=nullptr;
    m.cut=false;
    fm_notice=nullptr;
}

// UI mutations invalidate a pending clipboard source (also when it
// lives under a renamed/deleted directory). If that pathname is recreated
// later, Paste must not silently operate on the replacement.
static void fmForgetSource(const char *path,bool directory){
    auto *m=fmActions();
    if(!m || !m->source)return;
    const char *a=path,*b=m->source;
    while(*a && *b && tolower((unsigned char)*a)==tolower((unsigned char)*b)){
        ++a;++b;
    }
    if(!*a && (!*b || (directory && *b=='/'))){
        fmClearSource(*m);
    }
}

// Keep the shared filesystem result independent of display language.
static const char *fileActionMessage(fileops::Result result) {
    if(!ui_language_zh)return fileops::message(result);
    switch(result){
    case fileops::Result::Ok: return UI_TR("Done","完成");
    case fileops::Result::Exists: return UI_TR("Name already exists","名称已存在");
    case fileops::Result::InvalidName: return UI_TR("Invalid name or path","名称或路径无效");
    case fileops::Result::Missing: return UI_TR("Source or folder not found","源文件或目录不存在");
    case fileops::Result::SourceChanged: return UI_TR("Source changed; clipboard cleared","源文件已变，已清空剪贴板");
    case fileops::Result::IsFolder: return UI_TR("Files only for copy/move","仅文件可复制或移动");
    case fileops::Result::NoMemory: return UI_FILES_OOM;
    case fileops::Result::NoSpace: return UI_TR("Disk full or too short","存储已满或写入不足");
    case fileops::Result::CleanupFailed: return UI_TR("Operation failed; check target","操作失败，请检查目标");
    default: return UI_TR("File operation failed","文件操作失败");
    }
}

static void fmActionCommit(){
    auto &m=*fmActions();
    const bool rename=m.mode==FileActions::Rename;
    const bool paste=m.mode==FileActions::Menu;
    const FmEntry *e=rename ? fmActionEntry() : nullptr;
    const char *n=m.name;
    if(paste){
        if(!m.source){fmActionEnd(UI_TR("Nothing to paste","没有可粘贴的文件"));return;}
        n=strrchr(m.source,'/')+1;
    } else if(!fileops::validName(n)){m.error=UI_TR("Invalid name","名称无效");drawFileActions(0);return;}
    if(rename && !e){fmActionEnd(UI_TR("No item selected","未选中文件"));return;}
    const size_t folder=strlen(fm_path_buf)+1;
    const size_t dst_len=folder+strlen(n);
    const size_t src_len=rename ? folder+strlen(e->name) : 0;
    if(dst_len>FM_PATH_MAX || src_len>FM_PATH_MAX){fmActionEnd(UI_FILES_PATH_LONG);return;}
    char *dst=(char*)malloc(dst_len);
    char *src=rename ? (char*)malloc(src_len) : nullptr;
    if(!dst || (rename && !src)){
        free(dst);free(src);fmActionEnd(UI_FILES_OOM);return;
    }
    if(!fileops::join(dst,dst_len,fm_path_buf,n) ||
       (rename && !fileops::join(src,src_len,fm_path_buf,e->name))){
        free(dst);free(src);fmActionEnd(UI_FILES_PATH_LONG);return;
    }
    const auto result=rename ? fileops::rename(src,dst) :
        paste ? (m.cut ? fileops::move(m.source,dst) : fileops::copy(m.source,dst)) :
        fileops::create(dst,m.mode==FileActions::Folder);
    // These two errors are definitive refusals. Other errors can follow
    // partial filesystem changes or mean that the source has disappeared.
    if(rename && strcmp(src,dst) && result!=fileops::Result::Exists &&
       result!=fileops::Result::InvalidName)fmForgetSource(src,e->is_dir);
    // Do not rebind a clipboard after Paste has observed that its file
    // no longer exists. A destination failure still permits user retry.
    if(paste && result==fileops::Result::SourceChanged)fmClearSource(m);
    if(result==fileops::Result::Ok){
        sys_disk_valid=false;
        refreshDir();
        for(unsigned i=0;i<fm_count;++i)
            if(!strcmp(fm_entries[i].name,n)){fm_sel=i;break;}
        fmEnsureVisible();
        if(paste && m.cut){
            const char *notice=fm_notice; // preserve any refreshDir error
            fmClearSource(m);
            fm_notice=notice;
        }
    }
    free(dst); free(src);
    if(result!=fileops::Result::Ok && !paste){
        m.error=fileActionMessage(result);
        drawFileActions(0);
    } else fmActionEnd(result==fileops::Result::Ok ? nullptr : fileActionMessage(result));
}

static char actionChar(unsigned key,unsigned layer){
    if(key==KEY_DOT)return '.';
    if(key==KEY_NEGATIVE)return '_';
    if(key==KEY_PLUS)return ' ';
    if(layer<2)return mapAlphaChar(key,layer==1);
    if(key==KEY_SUBTRACTION)return '-';
    static const unsigned digit[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
    for(unsigned i=0;i<10;++i)if(key==digit[i])return char('0'+i);
    return 0;
}

static void fmActionKey(unsigned key){
    auto &m=*fmActions();
    if(!SystemFSIsMounted()){fmClearSource(m);fmActionEnd();return;}
    if(key==KEY_ON || key==KEY_F6){fmActionEnd();return;}
    if(key==KEY_VIEWS)return;
    if(m.mode==FileActions::Menu){
        if(key==KEY_BACKSPACE){fmActionEnd();return;}
        const datum::MenuSource src=makeFileActionMenu(m);
        const datum::MenuKeyResult res=datum::StandardMenu::handleKey(src,m.row,key);
        if(res.action==datum::MenuAction::Cancelled){fmActionEnd();return;}
        if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){
            const unsigned previous=m.row;
            m.row=res.index;
            drawFileActions(res.action==datum::MenuAction::PageChanged?-1:int(previous));
            return;
        }
        if(res.action!=datum::MenuAction::Activated)return;
        const unsigned pick=res.index;
        m.row=pick;
        if(pick>=6)return;
        // A new Copy/Cut request replaces the previous clipboard even if
        // the newly selected item is a folder or cannot be staged.
        if(pick==1 || pick==2)fmClearSource(m);
        const FmEntry *e=fmActionEntry();
        if(pick<3 && !e){fmActionEnd(UI_TR("No item selected","未选中文件"));return;}
        if(pick==1 || pick==2){
            if(e->is_dir){fmActionEnd(UI_TR("Files only","仅支持文件"));return;}
            const size_t size=strlen(fm_path_buf)+strlen(e->name)+1;
            if(size>FM_PATH_MAX){fmActionEnd(UI_FILES_PATH_LONG);return;}
            char *src=(char*)malloc(size);
            if(!src){fmActionEnd(UI_FILES_OOM);return;}
            if(!fileops::join(src,size,fm_path_buf,e->name)){
                free(src);fmActionEnd(UI_FILES_PATH_LONG);return;
            }
            m.source=src;m.cut=pick==2;
            fmActionEnd(m.cut ? UI_TR("Cut: SHIFT+) to paste","已剪切，SHIFT+) 粘贴") :
                                   UI_TR("Copied: SHIFT+) to paste","已复制，SHIFT+) 粘贴"));
            return;
        }
        if(pick==3){fmActionCommit();return;}
        m.mode=pick==0 ? FileActions::Rename : pick==4 ? FileActions::Folder : FileActions::File;
        m.name[0]=0;m.layer=0;m.error=nullptr;
        if(e && pick==0 && fileops::validName(e->name) && strlen(e->name)<sizeof(m.name))
            strcpy(m.name,e->name);
        m.cursor=strlen(m.name);
        drawFileActions();
        return;
    } else {
        unsigned len=strlen(m.name);
        if(key==KEY_ENTER||key==KEY_F5){fmActionCommit();return;}
        if(key==KEY_ALPHA)m.layer=(m.layer+1)%3;
        else if(key==KEY_LEFT){if(m.cursor)--m.cursor;}
        else if(key==KEY_RIGHT){if(m.cursor<len)++m.cursor;}
        else if(key==KEY_BACKSPACE){
            if(m.cursor){--m.cursor;memmove(m.name+m.cursor,m.name+m.cursor+1,len-m.cursor);}
        } else {
            const char ch=actionChar(key,m.layer);
            if(ch<32 || ch>126 || ch=='"' || ch==':' || ch==';' || len>=sizeof(m.name)-1)return;
            memmove(m.name+m.cursor+1,m.name+m.cursor,len-m.cursor+1);
            m.name[m.cursor++]=ch;
        }
        m.error=nullptr;
    }
    drawFileActions(0);
}

static void fmActionOpen(unsigned shortcut=0){
    if(!fm_path_buf)return;
    if(!SystemFSIsMounted()){
        if(auto *m=fmActions())fmClearSource(*m);
        renderFullUI();
        return;
    }
    if(!fmActions()){
        auto *actions=static_cast<FileActions*>(malloc(sizeof(FileActions)));
        if(!actions){fm_notice=UI_FILES_OOM;renderFullUI();return;}
        actions->source=nullptr;
        fmPath()->actions=actions;
    }
    fmActions()->mode=FileActions::Menu;
    fmActions()->row=0;
    if(shortcut) fmActionKey(shortcut);
    else drawFileActions();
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
    drawSystemNotice(title,displayFilePath(entry.name,escaped,35),UI_TR("ENTER Delete","ENTER 删除"),UI_TR("Cancel","取消"));
    if (waitModalKey(true) != KEY_ENTER) {
        fm_path_buf[path_len] = '\0';
        renderFullUI();
        return;
    }

    drawSystemNotice(title,UI_WAIT_TEXT,nullptr);
    fmForgetSource(fm_path_buf,entry.is_dir);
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

// cmd_buf holds the complete accepted line. Make room for an added root
// slash without ever silently resolving a truncated prefix.
static constexpr size_t TERM_PATH_MAX = sizeof(SimpShell::cmd_buf) + 1U;

static bool normalizeTermPath(const char *arg, char *out, size_t max_len) {
    size_t n = strlen(arg);
    while (n && (arg[n - 1U] == ' ' || arg[n - 1U] == '\t')) --n;
    const size_t prefix = arg[0] != '/';
    if (n + prefix >= max_len) return false;
    if (prefix) out[0] = '/';
    memcpy(out + prefix, arg, n);
    size_t pos = n + prefix;
    while (pos > 1U && out[pos - 1U] == '/') --pos;
    out[pos] = '\0';
    return true;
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
        if (ll_power_reset() != 0U) sh->puts("Reboot cancelled: release ON and retry.\n");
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
        sh->printf("%s\nSource review: %s\n", BUILD_STAMP, DATUM_SOURCE_REVIEW_DATE);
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
        const char *ps_str = (ps == 'S') ? "Save" : ((ps == 'L') ? "Low" : "Normal");
        char hms[9];
        const uint32_t shown = UIClockSample();
        formatClock(hms, true, shown);
        sh->printf("CPU: %lu MHz  Temp: %ld C\n",
                   (unsigned long)ll_get_cur_freq(),
                   (long)(int32_t)ll_get_core_temp());
        if (mv < 400U) {
            sh->printf("Batt: USB  Pwr: %s\n", ps_str);
        } else {
            sh->printf("Batt: %lu mV  Pwr: %s\n", (unsigned long)mv, ps_str);
        }
        sh->printf("Time: %s%s\n", hms, (shown & UI_CLOCK_SESSION) ? " (session only)" : "");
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
            char lpath[TERM_PATH_MAX];
            if (!normalizeTermPath(arg, lpath, sizeof(lpath))) {
                sh->puts("Path too long\n");
                if (uidisp != NULL) uidisp->endFrame();
                return;
            }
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
        if (arg[0] == '\0') {
            sh->puts("usage: cat <path>\n");
        } else if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            char fpath[TERM_PATH_MAX];
            if (!normalizeTermPath(arg, fpath, sizeof(fpath))) {
                sh->puts("Path too long\n");
                if (uidisp != NULL) uidisp->endFrame();
                return;
            }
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
        if (arg[0] == '\0') {
            sh->puts("usage: rm <path>\n");
        } else if (!SystemFSIsMounted()) {
            sh->puts("FS not mounted\n");
        } else {
            /* FS_DeleteFolderOrFile mutates path in-place; pass full FM_PATH_MAX buffer */
            char *pbuf = (char *)pvPortMalloc(FM_PATH_MAX);
            if (pbuf == NULL) {
                sh->puts("OOM\n");
            } else {
                if (!normalizeTermPath(arg, pbuf, FM_PATH_MAX)) {
                    sh->puts("Path too long\n");
                } else if (strcmp(pbuf, "/") == 0 || strcmp(pbuf, "/.") == 0 || strcmp(pbuf, "/..") == 0) {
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
#ifdef EXISTOS_UI_ZH
    const bool wide=UIFontIsLabel(val_str);
#else
    const bool wide=false;
#endif
    const int size=wide ? 12 : 8;
    int vw = uidisp->measure_text_px(val_str,size);
    uidisp->draw_text_raw(LCD_PIX_W-8-vw,y+(wide ? 2 : 5),size,UI_COL_MUTED,-1,val_str);
    uidisp->resetClip();
    uidisp->draw_progress_bar(8, y + 16, LCD_PIX_W - 16, bar_h, pct);
}

static void drawPageSys(bool full) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    if (full) {
        uidisp->draw_rect(0,UI_CONTENT_Y,256,UI_CONTENT_H,-1,UI_COL_WHITE);
    } else {
        // The Disk block only changes when ENTER refreshes the cache.
        uidisp->draw_rect(0,16,256,48,-1,UI_COL_WHITE);
    }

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
    if (ztot_kb) snprintf(vbuf,sizeof(vbuf),"%lu/%lu KB (%.2f)",
                          (unsigned long)zused_kb,(unsigned long)ztot_kb,(double)cmpr);
    else strcpy(vbuf,UI_TR("N/A","不可用"));
    drawMetricBlock(40, UI_SYS_ZRAM, vbuf, zpct, 7);

    /* 3. Disk (cached; refresh on page entry or ENTER) */
    if (full) {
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
            strcpy(vbuf,UI_TR("N/A","不可用"));
        }
        drawMetricBlock(64, UI_SYS_DISK, vbuf, dpct, 6);
    }

    /* Modern split: hardware status in body, battery/heap in the fixed ribbon. */
    char hw1[64];
    snprintf(hw1, sizeof(hw1), "CPU: %lu MHz | Temp: %ldC",
             (unsigned long)ll_get_cur_freq(),
             (long)(int32_t)ll_get_core_temp());
    uidisp->draw_text_clipped(12, 85, LCD_PIX_W - 24, 8, UI_COL_TEXT, -1, hw1);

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
    UI_Chrome::descriptionBand(uidisp,hw2);

    uidisp->endFrame();
}

/* ============================================================================
 * Page 4: Set (Unified Scrollable Settings List)
 * ============================================================================ */

static void setEnsureVisible(void) {
    if (set_sel < 0) set_sel = 0;
    if (set_sel >= SET_ITEM_COUNT) set_sel = SET_ITEM_COUNT - 1;
    // Page-aligned 1x5 view (Page 1: items 0..4, Page 2: items 5..7) matching R9 menu spec.
    set_scroll = (set_sel / int(SET_VISIBLE_ROWS)) * int(SET_VISIBLE_ROWS);
}

static const char *settingDescription(int idx) {
    switch (idx) {
    case SET_POWER:      return UI_TR("Off/Save/Low adjusts CPU clock & battery","正常/省电/低频控制主频与功耗");
    case SET_CONTRAST:   return UI_TR("Left/Right adjusts LCD contrast live","左右键实时调节 LCD 灰阶对比度");
    case SET_AUTO_OFF:   return UI_TR("Auto-save & power off after idle","无操作自动保存现场并关机");
    case SET_MEM_SWAP:   return UI_TR("Enable compressed ZRAM swap for heap","开启压缩换页以扩大可用内存");
    case SET_AUTO_START: return UI_TR("Boot directly into Calc or Apps desktop","开机直接进入计算或应用桌面");
    case SET_CLOCK:      return UI_TR("Press ENTER to edit system clock","按 ENTER 编辑当前系统时间");
    case SET_USB_CHARGE: return UI_TR("Enable or disable USB battery charging","控制通过 USB 对电池充电开关");
    case SET_LANGUAGE:   return UI_TR("Switch system UI language (ZH / EN)","切换系统语言：简体中文 / English");
    default:             return nullptr;
    }
}

// Paint just the clock value on RTC ticks. The three fixed fields use
// opaque glyphs; neither the label nor the browse marker is touched.
static void drawSetClock(int y, bool selected, unsigned tick_mask=0,
                         const uint32_t *sample=nullptr) {
    char clock[9];
    const uint32_t shown = sample ? *sample : UIClockSample();
    formatClock(clock,true,shown);
    clock[2] = clock[5] = '\0';
    const bool editing = clock_edit_mode && selected;
    const uint8_t paper = selected && !editing ? UI_COL_FOCUS_BG : UI_COL_WHITE;
    if (tick_mask & 8U) uidisp->draw_box(161,y+1,170,y+13,-1,paper);
    if (((tick_mask & 8U) || !tick_mask) && (shown & UI_CLOCK_SESSION))
        uidisp->draw_text_raw(161,y+2,12,UI_COL_MUTED,paper,"~");
    for (int f=0; f<3; ++f) {
        if (tick_mask && !(tick_mask & (1U<<f))) continue;
        const int x = 175+24*f;
        const bool current = editing && clock_edit_field == f;
        if (editing && !tick_mask) {
            // Unified Datum R9 rounded input field (19px wide: x-3..x+15, leaving
            // clean 5px gap x+16..x+20 centered around ':' at x+17..x+19).
            UI_Chrome::inputField(uidisp,x-3,y+1,19,14,
                                  uint8_t(current ? datum_chrome::InputStyle::Edit
                                                  : datum_chrome::InputStyle::Idle));
        }
        const uint8_t fieldPaper = editing ? (current ? UI_COL_WHITE : UI_COL_ALT_ROW) : paper;
        uidisp->draw_text_raw(x+2,y+2,12,UI_COL_TEXT,fieldPaper,clock+3*f);
        if (f<2 && !tick_mask)
            uidisp->draw_text_raw(x+17,y+2,12,UI_COL_MUTED,-1,":");
    }
}

static void drawPageSet(uint32_t rows) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *row_labels[SET_ITEM_COUNT] = {
        UI_SET_PWR,
        UI_SET_CONTRAST,
        UI_SET_AUTOOFF,
        UI_SET_SWAP,
        UI_SET_AUTO_CAS,
        UIClockSample()&UI_CLOCK_SESSION ? UI_TR("Session clock","时钟(本次)") : UI_SET_CLOCK,
        UI_SET_CHARGE,
        UI_TR("Language","语言 / Language")
    };

    uidisp->beginFrame();
    const bool full = rows == UINT32_MAX;
    if (full) {
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
    }

    const int row_w = 248;
    const int rx_end = 4 + row_w - 6; /* right-align anchor = 246 */

    for (int r = 0; r < int(SET_VISIBLE_ROWS); r++) {
        int idx = set_scroll + r;
        if (idx >= SET_ITEM_COUNT) break;

        if (!(rows & (1U << idx))) continue;
        int ry = datum::MenuMetrics::rowAt(r);
        bool focused = (idx == set_sel);
        const bool editing = idx == SET_CLOCK && focused && clock_edit_mode;
        // Clear full 16px row then paint canonical Datum R9 rounded focus highlight + rail.
        uidisp->fillBand(4, ry, row_w, 16, UI_COL_WHITE);
        if (focused && !editing) {
            uidisp->draw_round_rect(4, ry + 1, row_w, 15, -1, UI_COL_FOCUS_BG);
            uidisp->draw_rect(5, ry + 3, 2, 11, -1, UI_COL_INK);
        }
        const uint8_t fg = UI_COL_TEXT, muted = UI_COL_MUTED;

        /* Left label (canonical 1x5 Datum R9 16px pitch, page-local 1..5 shortcut badge) */
        if(!clock_edit_mode)UI_Chrome::indexStyled(uidisp,9,ry+3,char('1'+r),focused && !editing);
        uidisp->setClip(24, ry, 128, ry + 15);
        uidisp->draw_text_clipped(24, ry + 2, 104, 12, fg, -1, row_labels[idx]);
        uidisp->resetClip();

        /* Right control/value */
        uidisp->setClip(129, ry, 4 + row_w - 2, ry + 15);
        char valueBuffer[12];
        const char *value=nullptr;
        switch (idx) {
        case SET_POWER: { /* Power Save */
            char ps = config_get_power_save();
            value = (ps == 'S') ? UI_SET_PWR_SAVE :
                                 ((ps == 'L') ? UI_SET_PWR_LOW : UI_TR("Normal","正常"));
            break;
        }
        case SET_CONTRAST: { /* LCD Contrast */
            desktopDigits(valueBuffer, config_get_contrast());
            value=valueBuffer;
            break;
        }
        case SET_AUTO_OFF: { /* Auto Off */
            uint8_t mins = config_get_auto_off_min();
            if (mins == 0U) value=UI_TR(UI_SET_PWR_OFF,"关闭");
            else {
                char *p = desktopDigits(valueBuffer, mins);
                *p++ = 'm';
                *p = '\0';
                value=valueBuffer;
            }
            break;
        }
        case SET_MEM_SWAP: { /* Memory Swap */
            uidisp->draw_toggle(rx_end - 22, ry + 3, MemorySwapEnable, false);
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
            value=(am == AUTO_START_CALC) ? UI_TR("Calc","计算") : UI_TR(UI_SET_PWR_OFF,"关闭");
            break;
        }
        case SET_CLOCK:
            drawSetClock(ry,focused);
            break;
        case SET_LANGUAGE: {
            value=UI_TR("English","简体中文");
            break;
        }
        case SET_USB_CHARGE: /* USB Charge */
#if CONFIG_ENABLE_USB_CHARGING
            uidisp->draw_toggle(rx_end - 22, ry + 3, config_get_enable_charge(), false);
#else
        {
            const int size=ui_language_zh ? 12 : 8;
            int lw = uidisp->measure_text_px(UI_SET_LOCKED_OFF,size);
            const int lock=rx_end-lw-10;
            uidisp->draw_round_rect(lock+1,ry+4,5,7,UI_COL_SECONDARY,-1);
            uidisp->draw_rect(lock,ry+8,7,5,UI_COL_SECONDARY,UI_COL_CARD);
            uidisp->draw_text_raw(rx_end-lw,ry+(ui_language_zh ? 2 : 4),size,UI_COL_SECONDARY,-1,UI_SET_LOCKED_OFF);
            break;
        }
#endif
        default:
            break;
        }
        if(value)
            uidisp->draw_text_raw(rx_end-uidisp->measure_text_px(value,12),ry+2,12,fg,-1,value);
        uidisp->resetClip();
    }

    // Row 6 (y=94..111): Dynamic 1-line description of focused setting.
    const char *desc = clock_edit_mode
        ? UI_TR("UP/DN: edit | L/R: field | ENTER: done","上下修改，左右切段，ENTER 完成")
        : settingDescription(set_sel);
    UI_Chrome::descriptionBand(uidisp, desc, nullptr, false);
    uidisp->endFrame();
}

static void setMoveFocus(int next) {
    const int previous = set_sel, scroll = set_scroll;
    set_sel = next;
    setEnsureVisible();
    if (scroll != set_scroll) {
        uidisp->beginFrame();
        drawTopBar();
        drawPageSet();
        if(previous!=set_sel && (previous==SET_CLOCK || next==SET_CLOCK ||
           (!CONFIG_ENABLE_USB_CHARGING&&(previous==SET_USB_CHARGE||next==SET_USB_CHARGE))))
            drawSoftkeyBar();
        uidisp->endFrame();
    } else {
        drawPageSet((1U << previous) | (1U << set_sel));
        if(previous!=set_sel && (previous==SET_CLOCK || next==SET_CLOCK ||
           (!CONFIG_ENABLE_USB_CHARGING&&(previous==SET_USB_CHARGE||next==SET_USB_CHARGE))))
            drawSoftkeyBar();
    }
}

/* ============================================================================
 * Page 5: Info (About & Key Reference)
 * ============================================================================ */

static void drawPageInfo(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    uidisp->beginFrame();
    uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    // Key facts have five complete rows below the build identity.
    // The launcher row explicitly names APPS, since F keys elsewhere
    // now act on the current tool and VIEWS has context-local meanings.
    uidisp->draw_text_raw(7,15,12,UI_COL_INK,-1,"ExistOS");
    uidisp->draw_text_clipped(58,17,192,8,UI_COL_MUTED,-1,BUILD_STAMP);
    uidisp->draw_hline(5,249,29,UI_COL_RULE);
    uidisp->draw_vline(126,32,95,UI_COL_RULE);
#ifdef HP39_TIMING_CARD
    extern uint32_t hp39_last_calc_ms;
    char timing[32]="Last OK CAS: -- ms";
    if(hp39_last_calc_ms!=UINT32_MAX)snprintf(timing,sizeof(timing),"Last OK CAS: %lu ms",(unsigned long)hp39_last_calc_ms);
    uidisp->draw_text_clipped(7,100,242,8,UI_COL_MUTED,-1,timing);
#else
    const bool session=(UIClockSample()&UI_CLOCK_SESSION)!=0U;
    // SOURCE_DATE_EPOCH remains the reproducible-build epoch for both
    // loader and system; label the R6 source review date as such, never
    // present that epoch as the actual inspection/build time.
    const char *review=session
        ? UI_TR("~ Session | Source review: " DATUM_SOURCE_REVIEW_DATE,"~ 本次时钟 | 源码复核: " DATUM_SOURCE_REVIEW_DATE)
        : UI_TR("Source review: " DATUM_SOURCE_REVIEW_DATE,"源码复核: " DATUM_SOURCE_REVIEW_DATE);
    uidisp->draw_text_clipped(7,99,244,12,UI_COL_MUTED,-1,review);
#endif
    struct KeyHint {
        const char *k1;
        const char *d1;
        const char *k2;
        const char *d2;
    };
    static const KeyHint hints[] = {
        { "HOME",    "Calc",     "APPS",    "ExistOS"   },
        { "APPS 1-9","Launch",   "F1/ENTER","Open app" },
        { "SH+ON",   "Off",      "ON++/-",  "Contrast" },
        { "ON+F5",   "Recovery", "ON+F6",   "Reboot"   },
        { "Boot F2", "USB",      "Boot F3", "EDB"      }
    };

    for (size_t i = 0; i < sizeof(hints) / sizeof(hints[0]); i++) {
        int y= 32+i*13;
        const char *d1=hints[i].d1, *d2=hints[i].d2;
        if(ui_language_zh){
            static const char *const z[][2]={
                {"计算","ExistOS"},{"直达","打开应用"},{"关机","对比度"},{"恢复","重启"},{"USB","EDB"}
            };
            d1=z[i][0];d2=z[i][1];
        }
        int ky=y+(ui_language_zh ? 2 : 0);
        if(i==4 && ui_language_zh){
            uidisp->draw_text_raw(12,y,12,UI_COL_INK,-1,"开机 F2");
            uidisp->draw_text_raw(130,y,12,UI_COL_INK,-1,"开机 F3");
        }else{
            uidisp->draw_text_raw(12,ky,8,UI_COL_INK,-1,hints[i].k1);
            uidisp->draw_text_raw(130,ky,8,UI_COL_INK,-1,hints[i].k2);
        }
        uidisp->draw_text_raw(66,y,ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,d1);
        uidisp->draw_text_raw(184,y,ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,d2);
    }

    uidisp->endFrame();
}

/* ============================================================================
 * Master Render & Page Switching
 * ============================================================================ */

static void renderContent(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    if (desktop_help_page>=0) {
        uidisp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        drawDesktopHelpCard();
        return;
    }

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
        parkFileManager();
    }
    if (curPage == PAGE_SET && newPage != PAGE_SET) {
        clock_edit_mode = false;
        config_flush_if_dirty();
    }
    clearDesktopModifiers();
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

// Compatibility fallback for older v3.7.1/v4.1 Loaders that still return
// LL_PWR_CLOCKLESS_AVAILABLE on stale seconds. R3 Loader never needs this.
static uint32_t __attribute__((naked, noinline, target("arm"))) ll_power_off_clockless(void)
{
    __asm volatile("swi %0\n\tbx lr" :: "i"(LL_SWI_PWR_CLOCKLESS));
}

static void restorePowerSaveMode(void) {
    char ps = config_get_power_save();
    ll_cpu_slowdown_enable((ps == 'S') ? 1 : ((ps == 'L') ? 2 : 0));
}

static void performShutdown(void) {
    const AutoOffReason reason = g_auto_off_reason;
    g_auto_off_reason = AutoOffReason::None;
    const bool automatic = reason != AutoOffReason::None;
    const char *title = reason == AutoOffReason::LowBattery ? UI_TR("Low battery","电量低") :
                                                             UI_TR("Power off","关机");
    // Drain legacy consent flag if Calc set one; Datum R9 never blocks power-off
    // on dirty drafts — atomic dual-gen auto-save preserves all session state!
    (void)CalcTakePowerConsent();
    bool sessionSaved = false;
    for (;;) {
        /* Throttle CPU BEFORE any shutdown UI flush or flash write to reduce peak sag. */
        ll_cpu_slowdown_enable(2);

        if (uidisp != NULL && uidisp->hasBuffer()) {
            uidisp->resetClip();
            uidisp->beginFrame();
            uidisp->fillBand(0,0,LCD_PIX_W,127,UI_COL_WHITE);
            UI_Modal::drawCard(uidisp,title,UI_TR("Saving & powering off...","正在保存并关机"),nullptr);
            uidisp->endFrame();
        }

        if (!sessionSaved) {
            const bool saved = datum_session::saveBeforePowerOff(automatic);
            if (!saved && !automatic) {
                // Warn ONLY on real disk-full / hardware write failure during manual SHIFT+ON.
                // Auto-Off (Idle or LowBattery) is NEVER blocked!
                clearDesktopModifiers();
                {
                    // Draw write-error modal with clean 17px title header (3px top / 2px bottom
                    // clearance, zero rule collision) and concise softkey labels (no truncation).
                    const int mx=UI_CompactCard::x,my=UI_CompactCard::y,mw=UI_CompactCard::w;
                    uidisp->beginFrame();
                    uidisp->fillBand(0,0,LCD_PIX_W,127,UI_COL_WHITE);
                    UI_CompactCard::frame(uidisp);
                    uidisp->draw_rect(mx+1,my+1,mw-2,16,-1,UI_COL_SURFACE);
                    uidisp->draw_text_clipped(mx+7,my+3,mw-14,12,UI_COL_INK,-1,
                                              UI_TR("Cannot save session","无法保存工作现场"));
                    uidisp->draw_hline(mx+1,mx+mw-2,my+17,UI_COL_GROUP);
                    uidisp->draw_text_centered(mx+6,my+30,mw-12,12,UI_COL_TEXT,-1,
                                               UI_TR("Disk full or write failed","磁盘已满或存储写入失败"));
                    uidisp->draw_hline(mx+6,mx+mw-7,my+51,UI_COL_PILL_BG);
                    const char *const errHint=UI_TR("F5: Power off   F6: Cancel","F5 强制关机   F6 取消");
#ifdef EXISTOS_UI_ZH
                    const bool wide=UIFontIsLabel(errHint);
#else
                    const bool wide=false;
#endif
                    uidisp->draw_text_centered(mx+4,my+(wide?54:56),mw-8,wide?12:8,UI_COL_SECONDARY,-1,errHint);
                    const char *const errKeys[UI_SOFTKEY_COUNT] = {
                        nullptr, nullptr, nullptr, nullptr,
                        UI_TR("Force","强制"), UI_TR("Cancel","取消")
                    };
                    UI_SoftBar::paint(uidisp, errKeys);
                    uidisp->endFrame();
                }
                const uint32_t k = waitModalKey();
                if (k != KEY_F5) {
                    restorePowerSaveMode();
                    renderFullUI();
                    return;
                }
            }
            sessionSaved = true;
        }

        config_flush_if_dirty();

        const bool storage_synced = ll_flash_sync() == 0;
        uint32_t err = LL_PWR_CLOCKLESS_FTL_ERROR;
        if (storage_synced) {
            err = ll_power_off();
            if (err == LL_PWR_CLOCKLESS_AVAILABLE && !automatic) {
                clearDesktopModifiers();
                UI_Modal::drawCard(uidisp,title,
                                   UI_TR("Clock unavailable.","时钟不可用"),UI_SHUTDOWN_MSG);
                err = ll_power_off_clockless();
            }
        }

        if (err == 0U) {
            restorePowerSaveMode();
            renderFullUI(); // the actual hardware cut never returns
            return;
        }

        clearDesktopModifiers();
        const char *why = err == LL_PWR_OFF_USB ? UI_TR("Unplug USB and retry.","请断开 USB 后重试") :
                         err == LL_PWR_OFF_NO_ACK ? UI_TR("Power cut failed.","断电失败") :
                         err == LL_PWR_OFF_PENDING ? UI_TR("Power off in progress.","关机请求处理中") :
                         err == LL_PWR_CLOCKLESS_FTL_ERROR ? UI_TR("Final sync failed.","最终同步失败") :
                         err == UINT32_MAX ? UI_TR("Release ON, then try again.","松开 ON 后重试") :
                         err == UINT32_MAX-1U ? UI_TR("RTC check failed.","时钟检查失败") :
                         err == LL_PWR_CLOCKLESS_AVAILABLE ?
                            UI_TR("Use SHIFT+ON to power off.","请用 SHIFT+ON 关机") :
                            UI_TR("Power off cancelled.","已取消关机");
        if (automatic || err == UINT32_MAX-1U || err == LL_PWR_OFF_NO_ACK ||
            err == LL_PWR_OFF_USB || err == LL_PWR_OFF_PENDING) {
            UI_Modal::drawCard(uidisp,title,why,UI_TR("Still on","保持开机"));
            vTaskDelay(pdMS_TO_TICKS(900));
            if (reason == AutoOffReason::Idle) SystemNotifyUserActivity();
            restorePowerSaveMode();
            renderFullUI();
            return;
        }
        if (storage_synced) {
            UI_Modal::drawCard(uidisp,title,why,UI_TR("Any key","按任意键"));
            (void)waitModalKey();
            restorePowerSaveMode();
            renderFullUI();
            return;
        }
        UI_Modal::drawCard(uidisp,title,UI_SYNC_FAIL_MSG,UI_RETRY_CANCEL);
        uint32_t k = waitModalKey();
        if (k != KEY_ENTER) {
            shift = 0;
            alpha = 0;
            refreshIndicator();
            restorePowerSaveMode();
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
    case SET_CONTRAST: { /* LCD Contrast (20..110 step 1, live preview) */
        int cur = (int)config_get_contrast();
        int next = cur + (dir >= 0 ? 1 : -1);
        if (next < 20) next = 20;
        if (next > 110) next = 110;
        if (next != cur) {
            config_set_contrast((uint8_t)next);
            ll_disp_set_contrast((uint8_t)next);
            drawPageSet(1U << set_sel);
        }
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
        drawTopBar();
        drawPageSet(); // all list badges vanish while the clock editor owns keys
        drawSoftkeyBar();
        uidisp->endFrame();
        break;
    }
    case SET_LANGUAGE:
        config_set_language_zh(!ui_language_zh);
        config_flush_if_dirty();
        renderFullUI();
        break;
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
            drawDesktopShift();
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
        drawDesktopShift();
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

    // Help is a launcher overlay, never a second Calc/Lab session.
    // Capture triggers before the global and page-specific launch keys.
    // SHIFT+ON above and the existing SHIFT modifier route remain intact.
    if (desktop_help_page>=0 && key!=KEY_SHIFT) {
        if (!is_trig) return;
        const bool was_shift=shift!=0;
        if (was_shift) { shift=0; refreshIndicator(); }
        const int old=desktop_help_page;
        if (key==KEY_LEFT || key==KEY_F1) desktop_help_page=(old+2)%3;
        else if (key==KEY_RIGHT || key==KEY_F2) desktop_help_page=(old+1)%3;
        else if (key==KEY_F6 || key==KEY_ON || key==KEY_ENTER ||
                 key==KEY_HOME || key==KEY_APPS || (key==KEY_VIEWS && was_shift))
            desktop_help_page=-1;
        if (desktop_help_page<0 && key==KEY_HOME) {launchCalc();return;}
        if (desktop_help_page<0) renderFullUI();
        else if (old!=desktop_help_page) {
            uidisp->beginFrame();
            if (was_shift) drawDesktopShift();
            drawDesktopHelpCard();
            uidisp->endFrame();
        } else if (was_shift) drawDesktopShift();
        return;
    }

    if(key==KEY_VIEWS){
        if(is_trig && shift){
            shift=0;refreshIndicator();
            desktop_help_page=0;renderFullUI();
        }
        return; // No capsule on launcher or system utility page: no hidden recall or repaint.
    }

    // Outside the terminal, Shift is a one-shot modifier even on an
    // ignored key. A consumed page jump must not turn the next ON into Off.
    const bool app_shortcut=is_trig && shift && curPage==PAGE_APPS;
    const bool english_recovery=is_trig && shift && key==KEY_0 && curPage==PAGE_SET && !clock_edit_mode;
    const bool paged=shift && (key==KEY_UP || key==KEY_DOWN);
    const bool file_clip=is_trig && shift && curPage==PAGE_FILES && !viewer_active &&
        (key==KEY_LEFTBRACKET || key==KEY_RIGHTBRACKET);
    if (is_trig && shift && key!=KEY_SHIFT && curPage!=PAGE_TERM) {
        shift=0;
        refreshIndicator();
        drawDesktopShift();
    }
    if(app_shortcut){
        switch(key){
        case KEY_7: case KEY_4: launchCalc(key,true); return;
        case KEY_1: home_sel=1;finishPython(openPython(nullptr)); return;
        case KEY_0: switchPage(PAGE_FILES); return;
        default: break;
        }
    }
    if(curPage==PAGE_FILES && finderActive() && key!=KEY_SHIFT &&
       key!=KEY_HOME && key!=KEY_APPS) {
        finderKey(paged ? (key==KEY_UP ? KEY_LEFT : KEY_RIGHT) : key,is_rep);
        return;
    }
    if(curPage==PAGE_FILES && fmActions() && fmActions()->mode &&
       key!=KEY_HOME && key!=KEY_APPS && key!=KEY_SHIFT){
        if(is_trig)fmActionKey(key);
        return;
    }
    if(is_trig && curPage==PAGE_FILES && !viewer_active && (key==KEY_VARS || file_clip)){
        fmActionOpen(file_clip ? (key==KEY_LEFTBRACKET ? KEY_2 : KEY_4) : 0);
        return;
    }
    /* Global modifier keys (2-state Shift toggle) */
    if (is_trig && key == KEY_SHIFT) {
        shift = shift ? 0 : 1;
        refreshIndicator();
        drawDesktopShift();
        return;
    }
    if (is_trig && key == KEY_ALPHA) {
        /* Cycle: 0 (off) -> 2 (a..z sticky) -> 1 (A..Z sticky) -> 0 */
        alpha = (alpha == 0) ? 2 : ((alpha == 2) ? 1 : 0);
        refreshIndicator();
        drawTopBar();
        return;
    }

    if (is_trig && (key == KEY_HOME || key == KEY_APPS)) {
        // Explicit root shortcut returns to the first card, unlike the
        // APPS/F6 completion handled inside a launched application.
        home_sel=0;
        if(key==KEY_HOME)launchCalc();else switchPage(PAGE_APPS);
        return;
    }

    // Term keeps ON for clearing its current input.
    if (is_trig && key==KEY_ON && curPage!=PAGE_APPS && curPage!=PAGE_TERM) {
        clearDesktopModifiers();
        if (curPage == PAGE_FILES && viewer_active) {
            closeFileViewer();
            renderFullUI();
            return;
        }
        if (curPage == PAGE_SET && clock_edit_mode) {
            clock_edit_mode = false;
            uidisp->beginFrame();
            drawTopBar();
            drawPageSet(); // restore every numerical selector
            drawSoftkeyBar();
            uidisp->endFrame();
            return;
        }
        // Clear/cancel an active editor only. Empty utility screens stay put.
        return;
    }

    // Recovery is a physical shortcut confined to the settings page.
    if (english_recovery) {
        config_set_language_zh(false);
        config_flush_if_dirty();
        clearDesktopModifiers();
        renderFullUI();
        return;
    }

    if (paged && curPage==PAGE_FILES)
        key=key==KEY_UP ? KEY_SUBTRACTION : KEY_PLUS;
    if (paged && curPage==PAGE_SET && !clock_edit_mode) {
        const unsigned next=datum::PageCursor::turn(unsigned(set_sel),SET_ITEM_COUNT,
                                                    SET_VISIBLE_ROWS,key==KEY_UP?-1:1,1U);
        if (set_sel!=int(next)) setMoveFocus(int(next));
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
        case KEY_RIGHT: // advance, LEFT still closes the reader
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
                drawTopBar();
                drawPageSet(); // restore every numerical selector
                drawSoftkeyBar();
                uidisp->endFrame();
            }
            break;
        default:
            break;
        }
        return;
    }

    // File reader, search and forms consumed their local actions above.
    // The directory list also owns its visible commands. APPS is the
    // unambiguous entry to desktop tabs, while the legacy keys still work.
    if(is_trig && curPage==PAGE_FILES) {
        switch(key) {
        case KEY_F1: finderStart(false);return;
        case KEY_F2:
            if(fm_path_buf&&SystemFSIsMounted()){clearDesktopModifiers();fmReloadCurrent();}
            else switchPage(PAGE_FILES);
            return;
        case KEY_F3: fmActionOpen();return;
        case KEY_F4: fmDeleteSelected();return;
        case KEY_F5: fmActivateSelected();return;
        case KEY_F6:if(fmGoParent())renderFullUI();else switchPage(PAGE_APPS);return;
        default:break;
        }
    }
    if(is_trig && curPage==PAGE_SET) {
        switch(key) {
        case KEY_F1:
        case KEY_F2: {
            const unsigned next=datum::PageCursor::turn(unsigned(set_sel),SET_ITEM_COUNT,
                                                        SET_VISIBLE_ROWS,key==KEY_F1?-1:1,1U);
            if(int(next)!=set_sel)setMoveFocus(int(next));
            return;
        }
        case KEY_F3: handleSettingsAdjust(-1);return;
        case KEY_F4: case KEY_F5: handleSettingsAdjust(+1);return;
        case KEY_F6: switchPage(PAGE_APPS);return;
        default:break;
        }
    }
    if(is_trig && (curPage==PAGE_SYS || curPage==PAGE_TERM || curPage==PAGE_INFO)) {
        if(key==KEY_F6){switchPage(PAGE_APPS);return;}
        if(curPage==PAGE_SYS && key==KEY_F1){sysRefreshDisk();drawPageSys();return;}
        if(key==KEY_F1||key==KEY_F2||key==KEY_F3||key==KEY_F4||key==KEY_F5)return;
    }
    /* On the launcher F1 means exactly the same as the hardware ENTER. */
    if(is_trig && curPage==PAGE_APPS && key==KEY_F1)key=KEY_ENTER;
    /* ---- Global Top-Level F1..F6 Direct Tab Switching ---- */
    if (is_trig) {
        switch (key) {
        case KEY_F2:
            switchPage(PAGE_FILES);return;
        case KEY_F3: switchPage(PAGE_TERM);  return;
        case KEY_F4: switchPage(PAGE_SYS);   return;
        case KEY_F5: switchPage(PAGE_SET);   return;
        case KEY_F6:
            switchPage(curPage==PAGE_APPS?PAGE_INFO:PAGE_APPS);return;
        default: break;
        }
    }

    /* ---- Page-Specific Input ---- */
    switch (curPage) {
    case PAGE_APPS:
        if (!is_trig) break;
        switch (key) {
        case KEY_PLOT: case KEY_SYMB: case KEY_NUM:
            launchCalc(key);return;
        case KEY_RIGHT: case KEY_LEFT: case KEY_DOWN: case KEY_UP: {
            const int previous = home_sel;
            if (moveHomeFocus(key)) drawPageApps(previous);
            break;
        }
        case KEY_1: case KEY_2: case KEY_3: case KEY_4: case KEY_5:
        case KEY_6: case KEY_7: case KEY_8: case KEY_9: case KEY_ENTER: {
            const unsigned selected=key==KEY_ENTER?unsigned(home_sel):appsdeck::indexOf(key);
            if(selected>=appsdeck::count)break;
            // Digit, ENTER and F1 all publish the same originating card.
            // Every app returns here unless it explicitly requests another
            // destination (HOME/Calc, Files or shutdown).
            home_sel=selected;
            clearDesktopModifiers();
            if(selected==0)launchCalc();
            else if(selected==1)finishPython(openPython(nullptr));
            else if(selected==2){ launchSurface(); }
            else{launchCalc(appsdeck::keys[selected]);}
            break;
        }
        case KEY_ON: break;
        default:
            break;
        }
        break;

    case PAGE_FILES:
        if(is_trig){
            const char digit=actionChar(key,2);
            if(digit>='1'&&digit<'1'+int(fmVisibleRows())){
                const unsigned idx=fm_scroll+unsigned(digit-'1');
                if(idx<fm_count)fmSelect(idx); // select only; never execute a file on a number key
                break;
            }
        }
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
        case KEY_UP: case KEY_DOWN: case KEY_LEFT: case KEY_RIGHT:
        case KEY_SUBTRACTION: case KEY_PLUS: {
            const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:
                 (key==KEY_LEFT||key==KEY_SUBTRACTION)?-1:1;
            const auto nav=datum::PageCursor::movePaged(fm_sel,fm_count,1,fmVisibleRows(),dir);
            if(nav.moved)fmSelect(nav.index); // Never open or execute an item on an arrow.
            break;
        }
        case KEY_ENTER:
            if(is_trig)fmActivateSelected();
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
        if(is_trig){
            const char digit=actionChar(key,2);
            if(digit>='1' && digit<'1'+int(SET_VISIBLE_ROWS)){
                const int target=set_scroll+(digit-'1');
                if(target<SET_ITEM_COUNT)setMoveFocus(target);
                break;
            }
        }
        switch (key) {
        case KEY_UP:
        case KEY_DOWN: {
            const datum::NavResult nav=datum::PageCursor::movePaged(
                unsigned(set_sel),SET_ITEM_COUNT,1U,SET_VISIBLE_ROWS,
                key==KEY_UP?-2:2,true,false);
            if(nav.moved)setMoveFocus(int(nav.index));
            break;
        }
        case KEY_ENTER:
            if (is_trig) {
                handleSettingsAdjust(+1);
            }
            break;
        case KEY_RIGHT:
            if (is_trig || (is_rep && set_sel == SET_CONTRAST)) {
                handleSettingsAdjust(+1);
            }
            break;
        case KEY_LEFT:
            if (is_trig || (is_rep && set_sel == SET_CONTRAST)) {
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
            UI_Chrome::topBar(uidisp);
            UI_Chrome::titleStatus(uidisp,UI_TR("Storage","存储"),can_format?UI_TR("No filesystem","无文件系统"):UI_TR("Mount failed","挂载失败"));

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
        UI_Chrome::topBar(uidisp);
        UI_Chrome::titleStatus(uidisp,UI_TR("Storage","存储"),UI_TR("Formatting","正在格式化"));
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
    g_last_activity = uiMonotonicTicks();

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

    /* Seamless Datum R9 Boot Restore with ON+F6 Safe-Boot Bypass.
     * Hold ON+F6 during boot to skip session restore safely (never deletes files);
     * hold HOME or VIEWS to bypass auto-start and land on Desktop. */
    const bool safeBypass = ll_vm_is_key_down(KEY_ON) && ll_vm_is_key_down(KEY_F6);
    const bool stayDesktop = safeBypass || ll_vm_is_key_down(KEY_HOME) || ll_vm_is_key_down(KEY_VIEWS);
    datum_session::BootRoute route{};
    const bool hasSession = datum_session::tryBootRestore(route, safeBypass);

    bool rendered = false;
    if (hasSession && !stayDesktop && route.activeApp != datum_session::AppId::Desktop) {
        using datum_session::AppId;
        switch (route.activeApp) {
        case AppId::Plot3D:
            launchSurface();
            rendered = true;
            break;
        case AppId::Python:
            home_sel = 1;
            finishPython(openPython(nullptr));
            rendered = true;
            break;
        case AppId::Plot2D:
            // R10 snapshot marks NUM/SYMB/PLOT explicitly; R9 used launcher focus.
            launchCalc(route.activeSub==0x82?KEY_NUM:route.activeSub==0x83?KEY_SYMB:KEY_PLOT);
            rendered = true;
            break;
        case AppId::Data:
            home_sel = 3;
            launchCalc(KEY_4);
            rendered = true;
            break;
        case AppId::Solver:
            home_sel = 4;
            launchCalc(KEY_5);
            rendered = true;
            break;
        case AppId::Matrix:
            home_sel = 5;
            launchCalc(KEY_6);
            rendered = true;
            break;
        case AppId::Systems:
            home_sel = 6;
            launchCalc(KEY_7);
            rendered = true;
            break;
        case AppId::Prob:
            home_sel = 7;
            launchCalc(KEY_8);
            rendered = true;
            break;
        case AppId::Ref:
            home_sel = 8;
            launchCalc(KEY_9);
            rendered = true;
            break;
        case AppId::Calc:
        default:
            launchCalc();
            rendered = true;
            break;
        }
    } else if (!stayDesktop && config_get_auto_start() == AUTO_START_CALC) {
        launchCalc();
        rendered = true;
    }

    if (!rendered) {
        /* Do not dispatch the boot bypass key as a desktop shortcut. */
        drainKeyFifo();
        renderFullUI();
        if (safeBypass && uidisp && uidisp->hasBuffer()) {
            uidisp->beginFrame();
            UI_Chrome::descriptionBand(uidisp, UI_TR("Safe boot: restore skipped","已跳过上次现场恢复"), nullptr, false);
            uidisp->endFrame();
        }
    }
    UI_keyScanner(NULL);
}

static void UI_keyScanner(void *arg) {
    (void)arg;
    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;
    // Compare against what was actually painted. Sampling again here
    // would lose a minute or battery transition during the first flush.
    uint32_t last_sec = paintedClockSecond;
    uint32_t init_mv = paintedBatteryMv;
    uint32_t last_batt_dv = (init_mv < 400U) ? 0U : (init_mv / 100U);
    uint32_t last_blink_ms = ll_get_time_ms();

    for (;;) {
        SystemUICheckSuspendPoint();

        if (UIForceRefresh) {
            UIForceRefresh = false;
            // Resume: never reuse removable-media glyphs.
            if (viewer_bank) viewer_glyphs_incomplete=true;
            viewerfont::close(viewer_bank);viewer_bank=nullptr;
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

        if (SystemCheckAutoPowerOff()) {
            performShutdown();
            continue;
        }

        /* Only repaint the status bar when HH:MM, session mode or battery changes. */
        uint32_t cur_sec = UIClockSample();
        const uint32_t cur_hm = UIClockMinute(cur_sec);
        if (cur_sec != last_sec || cur_hm != paintedClockMinute) {
            const uint32_t previous_sec = last_sec;
            const bool mode_changed = ((cur_sec ^ previous_sec) & UI_CLOCK_SESSION) != 0U;
            last_sec = cur_sec;
            uint32_t mv = ll_get_bat_voltage();
            uint32_t cur_dv = (mv < 400U) ? 0U : (mv / 100U);
            bool top_dirty = (cur_hm != paintedClockMinute || cur_dv != last_batt_dv);
            if (top_dirty) {
                last_batt_dv = cur_dv;
            }

            bool set_clock_vis = (curPage == PAGE_SET && SET_CLOCK >= set_scroll &&
                                  SET_CLOCK < set_scroll + SET_VISIBLE_ROWS);
            bool swap_expired = (curPage == PAGE_SET && swap_reboot_notice_until != 0U &&
                                 (int32_t)(now_ms - swap_reboot_notice_until) >= 0);
            if (swap_expired) {
                swap_reboot_notice_until = 0U;
            }

            if ((top_dirty || curPage == PAGE_SYS || set_clock_vis || swap_expired ||
                 (curPage == PAGE_INFO && mode_changed)) &&
                uidisp != NULL && uidisp->hasBuffer()) {
                uidisp->beginFrame();
                if (top_dirty) {
                    drawTopBar(&cur_sec);
                }
                if (curPage == PAGE_SYS) {
                    drawPageSys(false);
                } else if (curPage == PAGE_INFO && mode_changed) {
                    drawPageInfo();
                } else if (set_clock_vis || swap_expired) {
                    if (set_clock_vis && mode_changed) drawPageSet(1U<<SET_CLOCK);
                    else if (set_clock_vis) {
                        // Normal 1 Hz RTC ticks only change seconds. At a minute
                        // boundary, clock write or stalled tick repaint all digits.
                        const uint32_t tod = cur_sec & ~UI_CLOCK_SESSION;
                        unsigned digits = !mode_changed && cur_sec == previous_sec+1U &&
                                          tod%60U != 0U ? 4U : 7U;
                        if (mode_changed) digits |= 8U;
                        drawSetClock(datum::MenuMetrics::rowAt(SET_CLOCK-set_scroll),
                                     set_sel == SET_CLOCK,digits,&cur_sec);
                    }
                    if(swap_expired)drawPageSet(1U<<SET_MEM_SWAP);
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
