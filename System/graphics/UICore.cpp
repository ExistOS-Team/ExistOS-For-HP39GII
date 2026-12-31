#include "applications/user/sheet/SheetHost.h"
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
#include "FileStream.h"
#include <new>
#include "FileOps.h"
#include "FilePlaces.h"
#include "keyboard_gii39.h"
#include "KeyHold.h"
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
#include "FileReadWindow.h"
#include "applications/user/calc/CalcApp.h"
#include "applications/user/calc/CalcLabCsv.h"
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
extern void *SystemTryBorrowCasBuffer(size_t bytes);
extern void SystemReleaseCasStack(void);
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
static_assert(VIEWER_COLS == (LCD_PIX_W - 12U) / 6U, "text preview glyphs per row");
enum SettingRow {
    SET_POWER, SET_CONTRAST, SET_AUTO_OFF, SET_MEM_SWAP,
    SET_AUTO_START, SET_CLOCK, SET_USB_CHARGE, SET_LANGUAGE, SET_ITEM_COUNT
};
static constexpr unsigned SET_VISIBLE_ROWS=5U; // R9 1x5 standard settings menu + 18px Row 6 desc

UI_Display *uidisp = NULL;
SimpShell *console = NULL;
volatile bool UIForceRefresh = false;
// A repaint is NOT a storage handoff. Only the actual suspend/resume
// lifecycle advances this lease for a staged removable-media preview.
volatile uint32_t UIMediaResumeEpoch=0;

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
static AutoOffReason g_last_auto_off_reason = AutoOffReason::None;
static uint8_t g_low_batt_secs = 0U;
static uint8_t g_idle_fail_streak = 0U;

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
    g_idle_fail_streak = 0U;
}

static bool checkAutoPowerOff(bool includeIdle) {
    // A stalled, invalid or user-adjusted RTC must not change safety cadence.
    const TickType_t now = uiMonotonicTicks();
    if (TickType_t(now - g_last_power_sample) < pdMS_TO_TICKS(1000U)) return false;
    g_last_power_sample = now;
    const uint32_t mv = ll_get_bat_voltage();
    const bool lowBattCand = (mv >= 400U && mv <= 920U);
    const uint32_t mins = includeIdle ? config_get_auto_off_min() : 0U;
    const bool idleCand = mins > 0U &&
        TickType_t(now - g_last_activity) >= pdMS_TO_TICKS(mins * 60000U);
    /* Only query the Loader's supply SWI when a low-battery or idle check
     * actually needs it, avoiding an unnecessary 1 Hz SWI during normal use. */
    const bool confirmed5v = (lowBattCand || idleCand) &&
        (ll_get_power_supply() == LL_PWR_SUPPLY_CONFIRMED_5V);
    /* Low-battery protection: 400..920 mV for 15 successive 1 Hz samples.
     * Only the Loader's explicitly confirmed external supply can exempt it.
     * Old Loaders return UINT32_MAX for the unknown read-only fast call. */
    if (lowBattCand && !confirmed5v) {
        if (g_low_batt_secs < 15U) ++g_low_batt_secs;
    } else {
        g_low_batt_secs = 0U;
    }

    // Exempt confirmed 5V from idle auto-off so an idle calculator on USB
    // does not enter a PWD -> immediate 5V wake reboot loop.
    const bool idle = idleCand && !confirmed5v;
    if (g_low_batt_secs < 15U && !idle) return false;
    // Don't reopen a failed automatic shutdown card every second. Manual
    // SHIFT+ON is unaffected. Failure never authorizes a power cut here.
    const AutoOffReason request=g_low_batt_secs >= 15U ? AutoOffReason::LowBattery : AutoOffReason::Idle;
    // A recently failed idle save must never delay the critical-low
    // battery path when the independent voltage qualification matures.
    if (g_auto_off_attempted && TickType_t(now - g_last_auto_off) < pdMS_TO_TICKS(30000U) &&
        !(request==AutoOffReason::LowBattery && g_last_auto_off_reason!=request))
        return false;
    g_auto_off_attempted = true;
    g_last_auto_off = now;
    g_auto_off_reason = g_last_auto_off_reason = request;
    return true;
}

bool SystemCheckAutoPowerOff(void) { return checkAutoPowerOff(true); }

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
    char name[sizeof(FILINFO::fname)];
    char *source;
    const char *error;
};
// Store the optional modal owner with the existing heap path. Files is
// the only page that allocates this context; no new permanent RAM.
struct FilePlaces {
    fileplaces::Table table;
    unsigned selected=0;
    fileplaces::Result status=fileplaces::Result::Ok;
    const char *notice=nullptr;
};

struct FilePath {
    FileActions *actions;
    filefind::Stream *stream;
    char *finderFocus;
    char path[FM_PATH_MAX];
    char focus[sizeof(FILINFO::fname)];
    char query[64];
    uint32_t selection,scroll,viewerTop,viewerSize,viewerEpoch;
    bool wasViewer,wasFinder,focusDir;
    uint8_t cacheLast; // Allocated entry count minus one, valid with fm_entries.
    FilePlaces *places;
};
static FilePath *parkedFiles=nullptr;
static FilePath *fmPath() {
    return fm_path_buf ? reinterpret_cast<FilePath*>(fm_path_buf - offsetof(FilePath,path)) : nullptr;
}
static FileActions *fmActions() { return fm_path_buf ? fmPath()->actions : nullptr; }
static FilePlaces *fmPlaces() { return fm_path_buf ? fmPath()->places : nullptr; }
static bool fmCanMark(bool folder);
static void fmOpenPlaces(void);
static void drawFilePlaces(int previous=-1);
static filefind::Stream *fmStream(){return fm_path_buf?fmPath()->stream:nullptr;}
static bool fm_scan_failed=false;
static bool fm_media_refresh=false;

static void drawFileActions(int previous = -1);
static const char *fm_notice = NULL;
static FmEntry *fm_entries = NULL;
static char *fm_name_arena = NULL; // Owns the contiguous names and rows.
static uint16_t fm_count = 0U;  // At most 256 entries, including the full list.
static bool fm_extra = false;   // At least one name did not fit.
static bool fmNeedsStream(){return fm_extra || fm_scan_failed;}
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
static uint32_t viewer_top = 0U; // row index for short texts; source byte for long ones
static uint32_t viewer_epoch = 0U;
struct LongViewer {
    fileread::Reader reader;
    fileread::Page page;
    uint32_t fontRevision=0;
    explicit LongViewer(uint32_t bytes):reader(bytes){}
};
static_assert(sizeof(LongViewer)<=4400,"preview arena is independent of document length");
static LongViewer *viewer_long=nullptr;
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
static const char *homeTileName(unsigned i,bool compact=false);
static void drawPageFiles(void);
static uint32_t viewerVisibleLines(void);
static void drawPageViewer(uint32_t previous = UINT32_MAX);
static void drawPageSys(bool full = true, const uint32_t *sample = nullptr);
static void drawPageSet(uint32_t rows = UINT32_MAX, bool refreshHelp = false);
static void drawPageInfo(void);
static void initConsole(void);
static void freeFileManager(void);
static void freeDirEntries(void);
static void fmReturnToList(char *child, bool directory, uint32_t fallback, uint32_t scroll);
static void closeFileViewer(void);
static uint32_t viewerSourceOffset();
static void viewerSeekOffset(uint32_t at);
static void viewerGo(int rows,bool edge);
static void openFileManager(void);
static void switchPage(int newPage, bool redraw = true);
static void performShutdown(bool bootStorage=false);
static void clearDesktopModifiers(void);
static void UI_keyScanner(void *arg);

/* ============================================================================
 * Utility Helpers
 * ============================================================================ */

static void drainKeyFifo(void) {
    while (ll_vm_pop_key() != 0xFFFFFFFFU) {
    }
}

static __attribute__((noinline)) uint32_t waitModalKey(bool explicitChoice=false, bool duringShutdown=false) {
    drainKeyFifo();
    for (;;) {
        SystemUICheckSuspendPoint();
        if (checkAutoPowerOff(!duringShutdown)) {
            drainKeyFifo();
            return KEY_F6;
        }
        uint32_t ev = ll_vm_pop_key();
        if (ev != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U && (!explicitChoice || key==KEY_ENTER || key==KEY_F6 || key==KEY_ON)) {
                SystemNotifyUserActivity();
                while (ll_vm_is_key_down(key) != 0U) {
                    SystemUICheckSuspendPoint();
                    // A stuck key must not mask low battery or constitute Force consent.
                    if (checkAutoPowerOff(!duringShutdown)) {
                        drainKeyFifo();
                        return KEY_F6;
                    }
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
    bool probed = false;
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
        const TickType_t probe_interval = session ? pdMS_TO_TICKS(500U) : pdMS_TO_TICKS(250U);
        if (!edited && (!probed || TickType_t(now - last_probe) >= probe_interval)) {
            probed = true;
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
        } else if (!edited && !session && rtc != UINT32_MAX) {
            return rtc % UI_CLOCK_DAY;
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
        if (new_sec < UINT32_MAX - day_base) {
            ll_rtc_set_sec(day_base + new_sec);
            displayClock.probed = false;
        }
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

static void launchSheet(const char *path=nullptr,size_t fileParentLen=0) {
    if(curPage==PAGE_APPS)home_sel=appsdeck::sheet;
    // Files has already appended the complete, exact native name to its
    // independently owned path. Sheet may stage a large Book while an old
    // one is still alive; do not retain the inactive 7 KiB directory cache.
    const bool fromFiles=fileParentLen && curPage==PAGE_FILES && path==fm_path_buf;
    const uint32_t savedSel=fm_sel,savedScroll=fm_scroll;
    if(fromFiles)freeDirEntries();
    clearDesktopModifiers();
    drainKeyFifo();
    bool off=sheet::run(uidisp,path);
    drainKeyFifo();
    refreshIndicator();
    // Do not re-scan a directory before power-off, especially if the
    // independent critical-low-battery guard is driving the shutdown.
    if(off){
        if(!fromFiles){performShutdown();return;}
        // Expose the parent folder during shutdown, retaining its exact
        // child suffix in FilePath. Only a failed/cancelled shutdown that
        // returns to the UI needs to rebuild the inactive list.
        const char first=fm_path_buf[fileParentLen];
        fm_path_buf[fileParentLen]=0;
        performShutdown();
        fm_path_buf[fileParentLen]=first;
        fmReturnToList(fm_path_buf+fileParentLen,false,savedSel,savedScroll);
        renderFullUI();
        return;
    }
    // Reload via native spelling, not the ordinal of the old listing.
    // The name remains in FilePath, never in the freed name arena. USB
    // resume still runs ordinary media/clipboard revalidation before keys.
    if(fromFiles)fmReturnToList(fm_path_buf+fileParentLen,false,savedSel,savedScroll);
    datum_session::setActiveApp(datum_session::AppId::Desktop,uint8_t(curPage));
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
    UIMediaResumeEpoch = UIMediaResumeEpoch + 1U;
    desktopShiftProof.ready=false;
    // The media owner may have remounted or changed the FAT directory
    // while the foreground was suspended. Revalidate only Files.
    if(curPage==PAGE_FILES)fm_media_refresh=true;
    if (uidisp != NULL) {
        uidisp->restoreBuffer();
    }
    drainKeyFifo();
}

/* ============================================================================
 * Unified Chrome: Top Status Bar & Bottom Softkey Bar
 * ============================================================================ */

static const char *desktopTitle(int page) {
    static_assert(PAGE_APPS==0 && PAGE_FILES==1 && PAGE_TERM==2 && PAGE_SYS==3 &&
                  PAGE_SET==4 && PAGE_INFO==5 && PAGE_COUNT==6,"desktop tab order");
    return unsigned(page)<PAGE_COUNT?appsdeck::words(ui_language_zh).tabs[page]:UI_APP_TITLE;
}

/* FAT returns UTF-8. Preserve glyph boundaries; if the built-in font
 * cannot show an atom, use its exact code point rather than a row of
 * indistinguishable missing-glyph boxes. Escapes are display-only. */
using FileDisplayText=char[80];
static unsigned fileAtom(const char *&p,char (&out)[11],unsigned &bytes) {
    static const char hex[]="0123456789ABCDEF";
    const char *start=p;
    unsigned cp=filename::decode(p);
    if(!cp){p=start+1;cp=(unsigned char)*start;out[0]='\\';out[1]='x';out[2]=hex[cp>>4];out[3]=hex[cp&15];bytes=4;return 4;}
    if(cp>=32&&cp<127&&cp!='\\'){out[0]=char(cp);bytes=1;return 1;}
    if(cp>=128&&UIFontCoreGlyph(cp)){
        bytes=unsigned(p-start);memcpy(out,start,bytes);return 2;
    }
    unsigned digits=cp>0xffff?8:4;
    out[0]='\\';out[1]=digits==8?'U':'u';
    for(unsigned i=0;i<digits;++i)out[i+2]=hex[(cp>>(4*(digits-1-i)))&15];
    bytes=digits+2;return bytes;
}
static unsigned fileWidth(const char *p,const char *end=nullptr){
    unsigned width=0,n;char atom[11];
    while(*p&&p!=end)width+=fileAtom(p,atom,n);
    return width;
}
static const char *fileChunk(const char *p, char *out,unsigned budget,bool rightDots=false){
    unsigned used=0,n;char atom[11];
    while(*p){const char *next=p;const unsigned w=fileAtom(next,atom,n);
        if(w>budget-used)break;
        memcpy(out,atom,n);out+=n;used+=w;p=next;
    }
    if(rightDots&&*p){*out++='.';*out++='.';}
    *out=0;return p;
}
static const char *displayFilePath(const char *path,FileDisplayText &out,unsigned budget=44) {
    budget=budget>46?46:budget;
    if(fileWidth(path)<=budget){fileChunk(path,out,budget);return out;}
    if(budget<7){fileChunk(path,out,budget>2?budget-2:0,budget>2);return out;}
    // Preserve both distinguishing beginnings and useful extensions.
    const unsigned head=(budget-3)/2;
    const char *lead=fileChunk(path,out,head);
    char *tail=out+strlen(out);memcpy(tail,"...",3);tail+=3;
    const unsigned rem=budget-3-fileWidth(path,lead);
    const char *last=path+strlen(path), *from=last;
    unsigned width=0,n;char atom[11];
    while(from>lead){const char *q=path+filename::previous(path,size_t(from-path));const char *next=q;
        const unsigned w=fileAtom(next,atom,n);if(w>rem-width)break;width+=w;from=q;}
    fileChunk(from,tail,rem);return out;
}
static bool fileHasUtf8(const char *s){for(;*s;++s)if((unsigned char)*s>=128)return true;return false;}
static const char *markFileLabel(FileDisplayText &out){
    if(fileHasUtf8(out)&&!UIFontIsLabel(out)){memmove(out+1,out,strlen(out)+1);out[0]='\x1f';}
    return out;
}

static const char *activeTopContext(FileDisplayText &escaped,unsigned budget) {
    if(curPage==PAGE_APPS)return appsdeck::words(ui_language_zh).apps;
    if(curPage==PAGE_SET)return clock_edit_mode?UI_TR("Clock","时钟"):"";
    if(curPage!=PAGE_FILES)return "";
    if(fmPlaces())return UI_TR("Places","收藏");
    if(viewer_active) {
        const char *name=viewer_name[0]?viewer_name:fm_path_buf;
        displayFilePath(name&&*name?name:"/",escaped,budget);return markFileLabel(escaped);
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
                FileDisplayText q;displayFilePath(fm_entries[fm_sel].name,q,budget-fixed);
                snprintf(escaped,sizeof(escaped),"%s %s",label,q);return markFileLabel(escaped);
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
    FileDisplayText q;char count[12];char *end=desktopDigits(count,fm_count);
    if(fm_extra)*end++='+';
    *end=0;
    const unsigned fixed=unsigned(end-count)+(ui_language_zh?4U:2U);
    if(budget>=fixed+4) {
        displayFilePath(fm_path_buf&&*fm_path_buf?fm_path_buf:"/",q,budget-fixed);
        snprintf(escaped,sizeof(escaped),UI_TR("%s %s","%s项 %s"),count,q);
    } else snprintf(escaped,sizeof(escaped),UI_TR("%s items","%s项"),count);
    return markFileLabel(escaped);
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
    if(!desktop_help_page)uidisp->draw_text_centered(0,97,256,12,UI_COL_INK,UI_COL_ALT_ROW,UI_TR("Apps  0 Sheet   SH+0 Files","桌面  0 活页   SH+0 文件"));
    UI_Chrome::modifier(uidisp,210,shift!=0);
    uidisp->endFrame();
}

// The full selected app name is exposed in the existing header; the
// compact tile label never has to push against time/voltage/modifiers.
static constexpr int appsContextX=UI_Chrome::margin+24+7;
static constexpr int appsContextWidth=54; // "Reference", longest 12px-face label
static const char *homeShiftAction(unsigned i){
    switch(i){
    case 0:case 3:case 6:case 9:return appsdeck::words(ui_language_zh).shifts[i/3];
    default:return nullptr;
    }
}
static const char *appsContextLabel(unsigned i){
    if(shift)if(const char *action=homeShiftAction(i))return action;
    return homeTileName(i);
}
static void drawAppBadge(unsigned i,bool busy,bool erase);
static void drawAppsContext(int right) {
    if(right>appsContextX)
        uidisp->draw_text_clipped(appsContextX,0,right-appsContextX,12,UI_COL_SECONDARY,-1,
                                 appsContextLabel(unsigned(home_sel)));
}
static int drawAppsTitle(int right) {
    const int x=UI_Chrome::titleBegin(uidisp,appsdeck::words(ui_language_zh).apps,right);
    if(x<right) {
        UI_Chrome::identitySplit(uidisp,x-4);
        drawAppsContext(right);
    }
    return appsContextX-UI_Chrome::margin+appsContextWidth;
}
static void drawAppsFocusTitle(unsigned previous) {
    const auto &proof=desktopShiftProof;
    if(!proof.ready||proof.page!=PAGE_APPS||proof.shift!=shift||proof.zh!=ui_language_zh) {
        drawTopBar();return;
    }
    const int right=int(proof.rx)-(shift?21:0)-5;
    if(right<=appsContextX)return;
    const int was=uidisp->measure_text_px(appsContextLabel(previous),12);
    const int next=uidisp->measure_text_px(appsContextLabel(unsigned(home_sel)),12);
    const int span=was>next?was:next;
    const int width=right-appsContextX<span?right-appsContextX:span;
    uidisp->beginFrame();
    uidisp->fillBand(appsContextX,0,width,12,UI_COL_WHITE);
    drawAppsContext(right);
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
        } else if(curPage==PAGE_FILES && !fmPlaces() && !viewer_active && !finderActive() &&
                  (!fmActions() || !fmActions()->mode)) {
            const unsigned rows=fmVisibleRows();
            if(fm_count>rows)titleRight=UI_Chrome::pagePill(uidisp,1U+fm_sel/rows,1U+(fm_count-1U)/rows,titleRight);
        }
        const char *title=curPage==PAGE_SET?UI_TR("Settings","设置"):
            curPage==PAGE_SYS?UI_TR("System","系统"):curPage==PAGE_TERM?UI_TR("Terminal","终端"):
            desktopTitle(curPage);
        int full=0;
        if(curPage==PAGE_APPS) {
            full=drawAppsTitle(titleRight);
        } else {
            FileDisplayText escaped;
            const int titleWidth=uidisp->measure_text_px(title,12);
            const int room=titleRight-titleWidth-14;
            const char *context=activeTopContext(escaped,unsigned(room>0?room/6:0));
            UI_Chrome::titleStatus(uidisp,title,context,titleRight);
            full=titleWidth+(*context?uidisp->measure_text_px(context,UIFontIsLabel(context)?12:8)+7:0);
        }
        // Partial SHIFT updates can be used only if neither glyph cluster
        // needs reflow on the narrower frame.
        bool stable=staticDesktopTitle() && full<=unshiftedRx-31;
        if(stable) desktopShiftProof={mv<400U ? 0U : mv/100U,uint8_t(unshiftedRx),
            uint8_t(curPage),uint8_t(alpha),uint8_t(shift),ps,MemorySwapEnable,ui_language_zh,true};
    }

    uidisp->resetClip();
    uidisp->endFrame();
}

static void drawSoftkeyBar(void) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    const char *labels[UI_SOFTKEY_COUNT]={"","","","","",appsdeck::words(ui_language_zh).back};

    if (desktop_help_page>=0) {
        labels[0]=UI_TR("Prev","前页");
        labels[1]=UI_TR("Next","后页");
    } else if (curPage == PAGE_FILES && fmPlaces()) {
        labels[0]=fmCanMark(true)?UI_TR("PinDir","记目录"):"";
        labels[1]=fmCanMark(false)?(viewer_active?UI_TR("Here","记此页"):UI_TR("Pin","记选中")):"";
        if(fmPlaces()->table.count) {
            if(fmPlaces()->status==fileplaces::Result::Ok)labels[3]=UI_TR("Remove","移除");
            labels[4]=UI_TR("Open","打开");
        }
    } else if (curPage == PAGE_FILES && viewer_active) {
        labels[0] = UI_SK_TOP;
        labels[1] = UI_SK_PGUP;
        labels[2] = UI_SK_PGDN;
        labels[3] = UI_TR("End","末尾");
        if(fm_entries && fm_sel<fm_count && !fm_entries[fm_sel].is_dir &&
           lab_csv::delimiter(fm_entries[fm_sel].name))labels[4]=UI_TR("ToData","数据");
        else if(!viewer_error && SystemFSIsMounted())labels[4]=UI_TR("Places","收藏");
    } else if (curPage==PAGE_FILES && fmActions() && fmActions()->mode) {
        labels[4]=fmActions()->mode==FileActions::Menu?UI_TR("Open","打开"):UI_TR("Save","保存");
        labels[5]=UI_TR("Cancel","取消");
    } else if (curPage == PAGE_FILES && finderActive()) {
        const filefind::Search search(viewer_name);
        labels[0] = search.numeric()?"abc":"123";
        labels[1] = ".py";
        labels[2] = UI_TR("Dirs","目录");
        labels[3] = UI_TR("Reset","重置");
        labels[4] = (fmNeedsStream() ? (fmStream()&&fmStream()->selected()!=nullptr) : search.count()!=0)
            ? UI_TR("Find","查找"):"";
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
        // A selected clock opens its own field editor; the level-step
        // controls belong to that editor, not the settings row itself.
        labels[2]=adjust&&set_sel!=SET_CLOCK?"-":"";
        labels[3]=adjust&&set_sel!=SET_CLOCK?"+":"";
        labels[4]=adjust?(set_sel==SET_CLOCK?UI_TR("Edit","编辑"):UI_TR("Change","切换")):"";
    } else if(curPage!=PAGE_APPS) {
        if(curPage==PAGE_SYS)labels[0]=UI_TR("Reload","重载");
    } else {
        for (int i = 0; i < UI_SOFTKEY_COUNT; ++i) labels[i] = desktopTitle(i);
        labels[0]=appsdeck::words(ui_language_zh).open;
    }

    UI_SoftBar::paint(uidisp,labels);
}

// Desktop SHIFT changes modifier status but not the commands' labels.
static void drawDesktopShift() {
    if(curPage==PAGE_APPS && desktop_help_page<0 && uidisp && uidisp->hasBuffer()){
        // Only four digits change meaning, and the focused card's title
        // can describe its modifier action. ENTER still opens the tile.
        drawTopBar();
        for(unsigned i=0;i<appsdeck::count;++i)if(homeShiftAction(i)){
            uidisp->beginFrame();drawAppBadge(i,false,true);uidisp->endFrame();
        }
        return;
    }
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

// Ten equal positions, grouped by spacing. Each selectable digit has
// the same gray index chip as all the other Datum menus. Only keyboard
// focus paints a wash/left rail; the two rows need no decorative rule.
static const char *homeTileName(unsigned i,bool compact){
    const auto &words=appsdeck::words(ui_language_zh);
    if(compact&&i==8)return words.compactRef;
    if(compact&&i==7)return words.compactChance;
    return words.tiles[i];
}
static void drawAppBadge(unsigned i,bool busy,bool erase){
    const auto q=appsdeck::spots[i];
    const bool enabled=!busy||i==0,on=enabled&&i==unsigned(home_sel);
    if(erase)uidisp->fillBand(q.x+2,q.y+2,11,11,on?UI_COL_FOCUS_BG:UI_COL_WHITE);
    if(enabled && (busy || !shift || !homeShiftAction(i)))
        UI_Chrome::index(uidisp,q.x+2,q.y+2,appsdeck::digit(i));
}
static void drawAppSpot(unsigned i,bool busy,bool erase=false){
    if(i>=appsdeck::count)return;
    const auto q=appsdeck::spots[i];
    const bool enabled=!busy||i==0,on=enabled&&i==unsigned(home_sel);
    const uint8_t fg=enabled?UI_COL_INK:UI_COL_MUTED;
    const uint8_t paper=on?UI_COL_FOCUS_BG:UI_COL_WHITE;
    // Full paint already owns white paper; on a focus transition only
    // the previous tile needs clearing. Avoid rewriting its neighbour.
    if(erase)uidisp->fillBand(q.x,q.y,q.w,q.h,UI_COL_WHITE);
    if(on){
        uidisp->draw_round_rect(q.x,q.y,q.w,q.h,-1,paper);
        uidisp->draw_rect(q.x,q.y+6,2,19,-1,UI_COL_FOCUS_FG);
    }
    static_assert(datum_icons::height+4<=27,"native icon clears the label");
    // The separate x origins guarantee the 11px badge does not overlap
    // the transparent 24px icon at any role, even in the wide Data mark.
    datum_icons::draw(uidisp,i,q.x+13,q.y+4,enabled,paper);
    // Digit background conveys direct availability, not focus.
    drawAppBadge(i,busy,false);
    uidisp->draw_text_centered(q.x,q.y+27,q.w,12,fg,-1,homeTileName(i,true));
}
static void drawPageApps(int previous,bool busy){
    if(previous>=0){
        const auto a=appsdeck::spots[previous],b=appsdeck::spots[home_sel];
        // Adjacent same-row changes fit one short window. Across rows or a
        // wrap, two screenspots cost less than the unaffected bounding box.
        const bool disjoint=a.y!=b.y || a.x+50<b.x || b.x+50<a.x;
        uidisp->beginFrame();
        drawAppSpot(previous,busy,true);
        if(disjoint){uidisp->endFrame();uidisp->beginFrame();}
        if(home_sel!=previous)drawAppSpot(home_sel,busy);
        uidisp->endFrame();
        return;
    }
    uidisp->beginFrame();
    uidisp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    for(unsigned i=0;i<appsdeck::count;++i)drawAppSpot(i,busy);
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

static void freeFinderStream(){
    if(auto *stream=fmStream()){
        stream->~Stream();free(stream);fmPath()->stream=nullptr;
    }
}
static void freeDirEntries(void) {
    freeFinderStream();
    if(finderActive())filefind::Search(viewer_name).close();
    free(fm_name_arena);
    fm_name_arena = nullptr;
    fm_entries = nullptr;
    fm_count = 0U;
    fm_extra = false;
    fm_scan_failed=false;
    fm_sel = 0U;
    fm_scroll = 0U;
}

static void closeFileViewer(void) {
    viewer_active = false;
    viewerfont::close(viewer_bank);viewer_bank=nullptr;viewer_utf8=false;viewer_glyphs_incomplete=false;
    viewer_error = NULL;
    free(viewer_long);viewer_long=nullptr;viewer_epoch=0;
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

static void fmClosePlaces(void) {
    if(auto *places=fmPlaces()){
        fmPath()->places=nullptr;
        places->~FilePlaces();free(places);
    }
}

static void freeFileManager(void) {
    fmClosePlaces();
    if(auto *m=fmActions()){
        free(m->source);
        free(m);
    }
    closeFileViewer();
    freeDirEntries();
    if(fmPath())free(fmPath()->finderFocus);
    free(fmPath());
    fm_path_buf = NULL;
    fm_notice = NULL;
}

// Retain only the path, selected filename, search and unfinished action.
// Releasing list/preview buffers avoids carrying a second working set into CAS.
static void parkFileManager(){
    if(!fm_path_buf)return;
    fmClosePlaces();
    auto *p=fmPath();
    if(fm_entries&&fm_sel<fm_count){
        const auto &entry=fm_entries[fm_sel];p->focusDir=entry.is_dir;
        if(entry.name!=p->focus)strcpy(p->focus,entry.name);
    }else p->focus[0]=0;
    p->selection=fm_sel;p->scroll=fm_scroll;
    p->wasViewer=viewer_active;p->wasFinder=finderActive();
    p->viewerTop=viewerSourceOffset();p->viewerSize=viewer_file_size;p->viewerEpoch=viewer_epoch;
    free(p->finderFocus);p->finderFocus=nullptr;
    if(p->wasFinder){
        const char *name=nullptr;
        if(auto *stream=fmStream()){if(auto *hit=stream->selected())name=hit->name;}
        else if(!fmNeedsStream()){
            const filefind::Search search(viewer_name);const unsigned id=search.id(search.rank());
            if(id<fm_count)name=fm_entries[id].name;
        }
        if(name){
            p->finderFocus=(char*)malloc(strlen(name)+1);
            if(p->finderFocus)strcpy(p->finderFocus,name);
        }
    }
    memcpy(p->query,viewer_name,sizeof(p->query));
    closeFileViewer();freeDirEntries();fm_path_buf=nullptr;fm_notice=nullptr;parkedFiles=p;
}
static void openFileViewer(const char *,const char *);
static char actionChar(unsigned,unsigned);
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

// A scan may use the idle CAS scratch, but no cached pointer ever owns
// that lease. Publish the exact rows and name bytes only after closing FAT.
static bool fmPublishDirectory(const FmEntry *entries, const char *names, unsigned count, unsigned capacity) {
    const char *last = entries[count - 1U].name;
    const size_t used = size_t(last - names) + strlen(last) + 1U;
    constexpr size_t alignment = alignof(FmEntry);
    const size_t nameCapacity = (used + alignment - 1U) & ~(alignment - 1U);
    // This is one all-or-nothing allocation even under RAM pressure.
    auto *arena = static_cast<char *>(malloc(nameCapacity + capacity * sizeof(FmEntry)));
    if (!arena) return false;
    auto *cached = reinterpret_cast<FmEntry *>(arena + nameCapacity);
    memcpy(arena, names, used);
    for (unsigned i = 0; i < count; ++i) {
        cached[i] = entries[i];
        cached[i].name = arena + (entries[i].name - names);
    }
    fm_entries = cached;
    fm_name_arena = arena;
    fmPath()->cacheLast = uint8_t(capacity - 1U);
    fm_count = uint16_t(count);
    return true;
}

static void refreshDir(void) {
    freeDirEntries();
    fm_notice = NULL;
    if (!fm_path_buf || !SystemFSIsMounted()) return;

    struct ScanIo { DIR dir; FILINFO info; };
    struct ScanScratch {
        FmEntry entries[FM_MAX_ENTRIES];
        char names[FM_NAME_ARENA_BYTES];
        ScanIo io;
    };
    auto *scratch = static_cast<ScanScratch *>(SystemTryBorrowCasBuffer(sizeof(ScanScratch)));
    ScanIo *io = scratch ? &scratch->io : static_cast<ScanIo *>(malloc(sizeof(ScanIo)));
    unsigned capacity = FM_MAX_ENTRIES, nameCap = FM_NAME_ARENA_BYTES;
    FmEntry *entries = scratch ? scratch->entries : nullptr;
    char *names = scratch ? scratch->names : nullptr;
    if (io && !scratch) {
        // Another app may still own the CAS worker. Keep the prior bounded
        // heap path in that case, with a first-page fallback under pressure.
        names = static_cast<char *>(malloc(nameCap + capacity * sizeof(FmEntry)));
        if (!names) {
            capacity = 12U; nameCap = 512U;
            names = static_cast<char *>(malloc(nameCap + capacity * sizeof(FmEntry)));
        }
        if (names) entries = reinterpret_cast<FmEntry *>(names + nameCap);
    }
    unsigned pos = 0U, count = 0U;
    FRESULT res = io && entries && names ? f_opendir(&io->dir, fm_path_buf) : FR_NOT_ENOUGH_CORE;
    if (res == FR_OK) {
        for (;;) {
            res = f_readdir(&io->dir, &io->info);
            if (res != FR_OK || !io->info.fname[0]) break;
            const unsigned bytes = unsigned(strlen(io->info.fname)) + 1U;
            if (count == capacity || pos + bytes > nameCap) {
                fm_extra = true;
                break;
            }
            memcpy(names + pos, io->info.fname, bytes);
            entries[count++] = {names + pos, uint32_t(io->info.fsize), bool(io->info.fattrib & AM_DIR), {0, 0}};
            pos += bytes;
        }
        const FRESULT closed = f_closedir(&io->dir);
        if (res == FR_OK) res = closed;
    }

    if (scratch) {
        const bool spare = (fm_extra || res != FR_OK) && count < FM_MAX_ENTRIES;
        if (count && !fmPublishDirectory(entries, names, count, count + spare)) {
            // The FAT scan already closed. Keep a useful prefix rather than
            // losing every row on a low-memory device; F1 still scans all.
            const unsigned small = count < 12U ? count : 12U;
            if (small < count) fmPublishDirectory(entries, names, small, small + 1U);
            if (!fm_count && (count != 1U || spare)) fmPublishDirectory(entries, names, 1U, 1U);
            fm_extra = true;
            res = FR_NOT_ENOUGH_CORE;
        }
        SystemReleaseCasStack();
    } else {
        free(io);
        if (count) {
            fm_entries = entries;
            fm_name_arena = names;
            fmPath()->cacheLast = uint8_t(capacity - 1U);
            fm_count = uint16_t(count);
        } else free(names);
    }
    if (res != FR_OK) fm_notice = res == FR_NOT_ENOUGH_CORE ? UI_FILES_OOM : UI_FILES_READ_ERR;
    fm_scan_failed = res != FR_OK;
    sortDirEntries();
}

// Select exactly the native spelling/type in the current path, never an
// ordinal from a prior snapshot. One hidden name may occupy the already
// allocated parked-focus field; subsequent hidden selections replace that
// one pin rather than progressively displacing cached entries.
// Keep FatFs' full-name record off the normal cached-navigation stack.
[[gnu::noinline]] static bool fmStatName(const char *name,bool directory,uint32_t &size) {
    const size_t len=strlen(fm_path_buf);
    if(!SystemFSIsMounted() || !fileops::join(fm_path_buf,FM_PATH_MAX,fm_path_buf,name))return false;
    FILINFO f{};
    const FRESULT r=f_stat(fm_path_buf,&f);fm_path_buf[len]=0;
    if(r!=FR_OK || bool(f.fattrib&AM_DIR)!=directory || (f.fname[0]&&strcmp(f.fname,name)))return false;
    size=uint32_t(f.fsize);return true;
}
static bool fmFocusName(const char *name,bool directory,bool verify=false) {
    if(!name||!*name||!fm_path_buf)return false;
    unsigned id=0;
    for(;id<fm_count;++id)if(fm_entries[id].is_dir==directory&&!strcmp(fm_entries[id].name,name))break;
    if(id<fm_count&&!verify){fm_sel=id;return true;}
    if(id==fm_count&&!fmNeedsStream())return false;
    uint32_t length=0;
    if(!fmStatName(name,directory,length))return false;
    if(id<fm_count){fm_sel=id;return true;}
    if(!fm_entries){
        fm_name_arena=static_cast<char *>(malloc(sizeof(FmEntry)));
        if(!fm_name_arena)return false;
        fm_entries=reinterpret_cast<FmEntry *>(fm_name_arena);
        fmPath()->cacheLast=0U;
    }
    auto *ctx=fmPath();
    unsigned slot=0;
    for(;slot<fm_count;++slot)if(fm_entries[slot].name==ctx->focus)break;
    if(slot==fm_count){
        if(fm_count<=ctx->cacheLast)++fm_count;
        else --slot;
    }
    if(name!=ctx->focus)strcpy(ctx->focus,name);
    ctx->focusDir=directory;
    fm_entries[slot]={ctx->focus,length,directory,{0,0}};
    fm_extra=true;
    sortDirEntries();
    for(unsigned i=0;i<fm_count;++i)if(fm_entries[i].name==ctx->focus){fm_sel=i;return true;}
    return false;
}

static void finderRebuild(uint32_t at=0,const char *anchor=nullptr,bool retainTotal=false){
    filefind::Search search(viewer_name);
    if(fmNeedsStream()){
        if(!fmStream()){
            void *raw=malloc(sizeof(filefind::Stream));
            if(raw)fmPath()->stream=new(raw) filefind::Stream();
        }
        if(auto *stream=fmStream()){
            if(SystemFSIsMounted())stream->begin(fm_path_buf,at,anchor,retainTotal);
            else stream->fail(FR_NOT_READY);
        }
    }else{
        unsigned id=at;
        if(anchor)for(unsigned i=0;i<fm_count;++i)if(!strcmp(anchor,fm_entries[i].name)){id=i;break;}
        search.index(fm_entries,fm_count,id);
    }
}

static void openFileManager(void) {
    fm_media_refresh=false;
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
        const bool found=fmFocusName(path->focus,path->focusDir);
        fmEnsureVisible();
        if(path->actions&&!found&&path->actions->mode==FileActions::Rename)path->actions->mode=FileActions::Closed;
        if(path->wasViewer&&found&&!fm_entries[fm_sel].is_dir){
            size_t len=strlen(fm_path_buf);
            if(fmAppendPath(fm_entries[fm_sel].name,len,false)){
                openFileViewer(fm_path_buf,fm_entries[fm_sel].name);fm_path_buf[len]=0;
                if(path->viewerEpoch==viewer_epoch&&path->viewerSize==viewer_file_size)
                    viewerSeekOffset(path->viewerTop);
            }
        }else if(path->wasFinder){
            memcpy(viewer_name,path->query,sizeof(viewer_name));
            finderRebuild(fmNeedsStream()?0:fm_sel,path->finderFocus);
        }
        free(path->finderFocus);path->finderFocus=nullptr;
    }
}

static uint32_t viewerVisibleLines(void) {
    constexpr unsigned first=UI_CONTENT_Y+2;
    const unsigned bottom=viewer_glyphs_incomplete?UI_Chrome::descriptionRule:UI_SOFTKEY_Y;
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

// Own a FatFs handle only for the current read transaction. With a warm
// window the reader never opens the file at all; USB sees no retained handle.
struct FileViewerRead {
    FIL file{};
    const char *full;
    FRESULT result=FR_OK;
    bool opened=false;
    explicit FileViewerRead(const char *path=nullptr):full(path){}
    ~FileViewerRead(){finish();}
    bool open(){
        if(opened)return true;
        if(!SystemFSIsMounted()){result=FR_NOT_READY;return false;}
        if(full)result=f_open(&file,full,FA_READ);
        else if(fm_path_buf&&fm_entries&&fm_sel<fm_count&&!fm_entries[fm_sel].is_dir){
            const size_t n=strlen(fm_path_buf);
            if(!fileops::join(fm_path_buf,FM_PATH_MAX,fm_path_buf,fm_entries[fm_sel].name))
                result=FR_NO_PATH;
            else {
                result=f_open(&file,fm_path_buf,FA_READ);
                fm_path_buf[n]=0;
            }
        }else result=FR_NO_FILE;
        opened=(result==FR_OK);
        return opened;
    }
    bool read(uint32_t at,char *out,unsigned count){
        if(!open())return false;
        if(uint32_t(f_size(&file))!=viewer_file_size){result=FR_INVALID_OBJECT;return false;}
        if(f_tell(&file)!=at){
            result=f_lseek(&file,at);
            if(result!=FR_OK)return false;
            if(f_tell(&file)!=at){result=FR_DISK_ERR;return false;}
        }
        UINT done=0;
        result=f_read(&file,out,count,&done);
        if(result==FR_OK&&done!=count)result=FR_DISK_ERR;
        return result==FR_OK;
    }
    FRESULT finish(){
        if(opened){
            opened=false;
            const FRESULT rc=f_close(&file);
            if(result==FR_OK) result=rc;
        }
        return result;
    }
    fileread::Source input(){
        return {this,[](void *self,uint32_t at,char *buf,unsigned n){
            return static_cast<FileViewerRead *>(self)->read(at,buf,n);
        }};
    }
};

static void viewerFail(FRESULT result) {
    free(viewer_long);viewer_long=nullptr;
    free(viewer_buf);viewer_buf=nullptr;
    viewerfont::close(viewer_bank);viewer_bank=nullptr;
    viewer_utf8=false;viewer_glyphs_incomplete=false;
    viewer_top=0;
    viewer_error=result==FR_NOT_ENOUGH_CORE?UI_FILES_OOM:
                 result==FR_NOT_READY?UI_FILES_NO_FS:UI_VIEWER_ERR;
}

struct ViewerGlyphProbe {
    bool missing=false,unrequested=false;
    static void glyph(void *data,uint32_t cp){
        if(cp==0xfffd||UIFontCoreGlyph(cp))return;
        auto *p=static_cast<ViewerGlyphProbe*>(data);
        p->missing|=!viewerExtra(cp);
        p->unrequested|=!(viewer_bank&&viewer_bank->has(cp));
    }
};

static ViewerGlyphProbe viewerGlyphs(const fileread::Page &page,unsigned lo,unsigned hi){
    ViewerGlyphProbe probe;
    for(unsigned i=lo;i<hi;++i) viewer_long->reader.render(page.row[i],nullptr,ViewerGlyphProbe::glyph,&probe);
    return probe;
}

static void viewerCommitLong(fileread::Page page,bool tail){
    auto &v=*viewer_long;
    viewer_utf8=page.wide;
    viewer_glyphs_incomplete=false;
    if(page.wide){
        const unsigned visible=viewerVisibleLines();
        const unsigned count=page.count<visible?page.count:visible;
        const unsigned first=tail?page.count-count:0;
        auto probe=viewerGlyphs(page,first,first+count);
        if(probe.missing&&(v.fontRevision!=v.reader.revision()||(viewer_bank&&probe.unrequested))){
            // Prioritise visible characters if the extra font's cache
            // has to choose; preload the rest of the two resident windows.
            fileread::Span spans[4],pair[2];
            unsigned n=v.reader.spans(page.row[first],page.row[first+count],pair);
            for(unsigned i=0;i<n;++i)spans[i]=pair[i];
            const unsigned have=v.reader.resident(pair);
            for(unsigned i=0;i<have;++i)spans[n++]=pair[i];
            viewerfont::close(viewer_bank);viewer_bank=nullptr;
            bool partial=false;
            viewer_bank=viewerfont::openRanges(spans,n,partial);
            v.fontRevision=v.reader.revision();
            probe=viewerGlyphs(page,first,first+count);
        }
        viewer_glyphs_incomplete=probe.missing;
    }
    if(tail){
        const unsigned visible=viewerVisibleLines();
        if(page.count>visible){
            const unsigned first=page.count-visible;
            memmove(page.row,page.row+first,(visible+1)*sizeof(page.row[0]));
            page.count=visible;
        }
    }
    v.page=page;
    viewer_top=page.row[0];
}

static void openFileViewer(const char *full_path, const char *display_name) {
    closeFileViewer();
    viewer_active = true;
    viewer_epoch=UIMediaResumeEpoch;

    if (display_name != NULL) {
        size_t n=strlen(display_name);
        if(n>=sizeof(viewer_name)){n=sizeof(viewer_name)-1;while(n&&((unsigned char)display_name[n]&0xc0)==0x80)--n;}
        memcpy(viewer_name,display_name,n);viewer_name[n]=0;
    }

    FileViewerRead input(full_path);
    if(!input.open()){viewerFail(input.result);return;}
    viewer_file_size=uint32_t(f_size(&input.file));
    if(viewer_file_size>VIEWER_MAX_BYTES){
        if(auto *mem=malloc(sizeof(LongViewer)))viewer_long=new(mem) LongViewer(viewer_file_size);
        else {input.finish();viewerFail(FR_NOT_ENOUGH_CORE);return;}
        fileread::Page page;
        const bool ok=viewer_long->reader.page(0,page,input.input());
        const FRESULT r=input.finish();
        if(!ok||r!=FR_OK){viewerFail(r);return;}
        viewerCommitLong(page,false);
        return;
    }
    if(!viewer_file_size){const auto r=input.finish();if(r!=FR_OK)viewerFail(r);return;}
    viewer_buf=static_cast<char*>(malloc(viewer_file_size+1));
    if(!viewer_buf){input.finish();viewerFail(FR_NOT_ENOUGH_CORE);return;}
    const bool ok=input.read(0,viewer_buf,viewer_file_size);
    const FRESULT r=input.finish();
    if(!ok||r!=FR_OK){viewerFail(r);return;}
    const uint32_t bytes_read=viewer_file_size;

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
    }
    if (!viewerBuildLineIndex()) {
        free(viewer_buf);
        viewer_buf = NULL;
        viewer_len = 0U;
        viewer_error = UI_FILES_OOM;
    } else if(viewer_utf8 && SystemFSIsMounted())viewer_bank=viewerfont::open(viewer_buf,viewer_buf+viewer_len,viewer_glyphs_incomplete);
}

static constexpr int viewerY=UI_CONTENT_Y+2;
static_assert(fileread::PageRows==unsigned(UI_SOFTKEY_Y-viewerY)/8,"full viewer viewport");

static void viewerPaintBand(int motion,unsigned h,unsigned vis,unsigned &first,unsigned &limit){
    first=0;limit=vis;
    const unsigned step=motion<0?unsigned(-motion):unsigned(motion);
    const bool down=motion>0;
    // Scroll only the old/new common rows. Clear the moved scrollbar
    // separately; it is calculated from the new viewport, never scrolled.
    if(step&&step<vis&&uidisp->moveScanlines(viewerY+(down?step*h:0),
                                            viewerY+(down?0:step*h),(vis-step)*h)){
        if(down)first=vis-step;
        else limit=step;
        uidisp->draw_box(0,viewerY+first*h,LCD_PIX_W-1,viewerY+limit*h-1,-1,UI_COL_WHITE);
        uidisp->draw_box(LCD_PIX_W-5,viewerY,LCD_PIX_W-3,viewerY+vis*h-1,-1,UI_COL_WHITE);
    }else uidisp->draw_box(0,UI_CONTENT_Y,LCD_PIX_W-1,UI_CONTENT_Y+UI_CONTENT_H-1,-1,UI_COL_WHITE);
}

static void drawLongViewer(int motion=0){
    const auto &v=*viewer_long;
    const unsigned vis=viewerVisibleLines(),pitch=viewer_utf8?12:8;
    unsigned first,limit;
    uidisp->beginFrame();
    viewerPaintBand(motion,pitch,vis,first,limit);
    for(unsigned i=first;i<limit&&i<v.page.count;++i){
        char text[fileread::TextBytes];
        if(!v.reader.render(v.page.row[i],text))break;
        const int y=viewerY+int(i*pitch);
        if(viewer_utf8)uidisp->draw_utf8(4,y,240,12,UI_COL_TEXT,-1,text,false,viewerExtra);
        else uidisp->draw_text_raw(4,y,8,UI_COL_TEXT,-1,text);
    }
    if(viewer_glyphs_incomplete&&!first&&limit==vis)
        UI_Chrome::descriptionBand(uidisp,UI_TR("Some glyphs are missing","部分字形缺失"),nullptr,true);
    const uint32_t begin=v.page.row[0],after=v.page.row[v.page.count<vis?v.page.count:vis];
    uidisp->drawListScroll(viewerY,vis*pitch,v.reader.size(),after-begin,begin);
    uidisp->endFrame();
}

static void drawPageViewer(uint32_t previous) {
    if(viewer_long){drawLongViewer();return;}
    uidisp->beginFrame();
    const unsigned line_h=viewer_utf8?12U:8U,vis_lines=viewerVisibleLines();
    const bool down=viewer_top>previous;
    const uint32_t step=down?viewer_top-previous:previous-viewer_top;
    const int motion=previous!=UINT32_MAX&&step<vis_lines?(down?int(step):-int(step)):0;
    unsigned first,limit;
    viewerPaintBand(motion,line_h,vis_lines,first,limit);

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

    uint32_t pos = viewer_top+first<viewer_line_count ? viewerLineStart(viewer_top+first) : viewer_len;
    for (uint32_t r = first; r < limit; r++) {
        uint32_t li = viewer_top + r;
        if (li >= viewer_line_count) break;
        if(viewer_utf8){
            static_assert(viewerfont::Columns==VIEWER_COLS,"viewer grid");
            char line[viewerfont::LineBytes];
            pos=viewerfont::line(viewer_buf,viewer_len,pos,&line);
            uidisp->draw_utf8(4,viewerY+int(r*line_h),240,12,UI_COL_TEXT,-1,line,false,viewerExtra);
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
        uidisp->draw_text_raw(4, viewerY + (int)(r * line_h), 8, UI_COL_TEXT, -1, line);
    }

    if (viewer_glyphs_incomplete && first == 0 && limit == vis_lines)
        UI_Chrome::descriptionBand(uidisp,UI_TR("Some glyphs are missing","部分字形缺失"),nullptr,true);
    if (viewer_line_count > vis_lines) {
        uidisp->drawListScroll(viewerY,vis_lines*line_h,viewer_line_count,vis_lines,viewer_top);
    }

    uidisp->endFrame();
}

enum class ViewerJump { Relative, First, Last, Offset };

static bool viewerLongGo(ViewerJump op,int rows,uint32_t offset,int &motion){
    motion=0;
    const auto &reader=viewer_long->reader;
    if(!SystemFSIsMounted()||viewer_epoch!=UIMediaResumeEpoch){viewerFail(FR_NOT_READY);return true;}
    auto &v=*viewer_long;
    const auto old=v.page;
    const unsigned oldVis=viewerVisibleLines();
    const bool oldWide=viewer_utf8,oldMissing=viewer_glyphs_incomplete;
    const uint32_t prevFont=v.fontRevision;
    const unsigned visible=old.count<oldVis?old.count:oldVis;
    uint32_t at=old.row[0];
    if(op==ViewerJump::Relative&&rows>0&&old.row[visible]==reader.size())return false;
    FileViewerRead read;
    const auto input=read.input();
    bool ok=true,tail=op==ViewerJump::Last;
    if(op==ViewerJump::First)at=0;
    else if(op==ViewerJump::Offset){at=offset;ok=v.reader.align(at,input);}
    else if(op==ViewerJump::Relative)ok=v.reader.move(at,rows,input);
    if(ok&&(tail||at==reader.size())){
        tail=true;at=reader.size();
        ok=v.reader.move(at,-int(fileread::PageRows),input);
    }
    if(ok&&at==old.row[0]&&!tail){
        const auto rc=read.finish();
        if(rc==FR_OK)return false;
        viewerFail(rc);return true;
    }
    fileread::Page fresh;
    ok=ok&&v.reader.page(at,fresh,input);
    const auto rc=read.finish();
    if(!ok||rc!=FR_OK){viewerFail(rc);return true;}
    viewerCommitLong(fresh,tail);
    const uint32_t top=v.page.row[0];
    const unsigned nowVis=viewerVisibleLines();
    if(!tail&&nowVis==oldVis&&oldWide==viewer_utf8&&oldMissing==viewer_glyphs_incomplete&&prevFont==v.fontRevision){
        // Derive movement from actual common rows, not byte distance.
        for(unsigned i=1;i<old.count&&i<oldVis;++i)if(old.row[i]==top){motion=int(i);break;}
        if(!motion)for(unsigned i=1;i<v.page.count&&i<nowVis;++i)if(v.page.row[i]==old.row[0]){motion=-int(i);break;}
    }
    return true;
}

static uint32_t viewerSourceOffset(){
    return viewer_long?viewer_top:viewer_line_count?viewerLineStart(viewer_top):0;
}

static uint32_t viewerShortMax(){
    const auto visible=viewerVisibleLines();
    return viewer_line_count>visible?viewer_line_count-visible:0;
}

static void viewerSeekOffset(uint32_t at){
    if((!at&&!viewer_top)||viewer_error)return;
    if(viewer_long){
        int motion;viewerLongGo(ViewerJump::Offset,0,at,motion);
    }else if(viewer_line_count){
        uint32_t lo=0,hi=viewer_line_count;
        while(lo+1<hi){
            const uint32_t mid=(lo+hi)/2;
            if(viewerLineStart(mid)<=at)lo=mid;
            else hi=mid;
        }
        const uint32_t max=viewerShortMax();
        viewer_top=lo<max?lo:max;
    }
}

static void viewerGo(int rows,bool edge){
    if(viewer_error)return;
    if(viewer_long){
        int motion;
        if(viewerLongGo(!edge?ViewerJump::Relative:rows<0?ViewerJump::First:ViewerJump::Last,rows,0,motion)){
            if(viewer_long)drawLongViewer(motion);
            else renderFullUI(); // a failed read also changes the footer actions
        }
        return;
    }
    const uint32_t before=viewer_top,max=viewerShortMax();
    if(edge)viewer_top=rows<0?0:max;
    else {
        const int at=int(before)+rows;
        viewer_top=at<=0?0:unsigned(at)>max?max:unsigned(at);
    }
    if(viewer_top!=before)drawPageViewer(before);
}

static void drawFileKind(int y,bool folder,bool reading=false) {
    const uint8_t muted=UI_COL_MUTED;
    if(folder) {
        uidisp->draw_rect(8,y+3,5,2,-1,UI_COL_TEXT);
        uidisp->draw_rect(8,y+5,12,7,UI_COL_TEXT,-1);
        uidisp->draw_hline(9,18,y+7,muted);
    } else {
        uidisp->draw_vline(10,y+3,y+12,muted);
        uidisp->draw_hline(11,15,y+3,muted);
        uidisp->draw_line(15,y+3,18,y+6,muted);
        uidisp->draw_vline(18,y+6,y+12,muted);
        uidisp->draw_hline(11,17,y+12,muted);
        // Inner mark denotes a saved reader position, not a separate file.
        if(reading) uidisp->draw_rect(12,y+7,4,4,-1,UI_COL_INK);
        else uidisp->draw_hline(12,16,y+8,muted);
    }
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
        drawFileKind(ry,e.is_dir);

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
            FileDisplayText escaped;
            displayFilePath(e.name,escaped,unsigned(max_nw/6));
            uidisp->draw_utf8(name_x,ry+1,max_nw,12,fg,-1,escaped,false);
            uidisp->resetClip();
        }
    }

    if(has_sb && full)uidisp->drawListScroll(list_y0,16*visible,fm_count,visible,fm_scroll);

}

static void drawFinder(int previous = -1, unsigned first = 0) {
    const filefind::Search search(viewer_name);
    const bool streamed=fmNeedsStream();
    const auto *stream=fmStream();
    const unsigned count=streamed?(stream&&stream->state==filefind::Stream::Ready?stream->count:0):search.count();
    const unsigned rank=streamed?(stream?stream->rank:0):search.rank();
    const unsigned start=streamed?(stream?stream->first:0):search.first();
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
        uidisp->draw_rect(streamed?174:198,20,streamed?72:48,8,-1,UI_COL_SURFACE);
    }
    char buf[24];
    char *p=desktopDigits(buf,count?rank+1:0);
    *p++='/';
    p=desktopDigits(p,count);
    if(!streamed || (stream&&stream->state==filefind::Stream::Ready))
        uidisp->draw_text_raw(246-int(p-buf)*6,20,8,UI_COL_INK,-1,buf);
    if(streamed && (!stream || stream->state!=filefind::Stream::Ready || !SystemFSIsMounted())){
        const char *msg=!stream ? UI_FILES_OOM :
            !SystemFSIsMounted()?UI_FILES_NO_FS:
            (stream->state==filefind::Stream::Scanning||stream->state==filefind::Stream::Idle)?UI_TR("Searching...","正在查找"):
            stream->error==FR_NOT_ENOUGH_CORE?UI_FILES_OOM:UI_FILES_READ_ERR;
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,msg);
    }else if(!SystemFSIsMounted() || (!streamed && search.saved()!=fm_count)) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,UI_TR("Listing unavailable","目录不可用"));
    } else if(!count) {
        uidisp->draw_text_centered(4,55,248,12,UI_COL_TEXT,-1,UI_TR("No matches","没有匹配项"));
        uidisp->draw_text_centered(4,ui_language_zh?70:72,248,ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("BS to edit or F4 to reset","BS 编辑  F4 清空"));
    } else for(unsigned i=0,at=start,id=filefind::Search::Capacity,last=0;
               i<filefind::Search::Rows && at<count;++i,++at) {
        const bool focus=at==rank;
        if (!full && first==start && !focus && at!=unsigned(previous)) continue;
        const char *name;
        bool directory;
        if(streamed){
            if(i>=stream->used)break;
            name=stream->rows[i].name;directory=stream->rows[i].directory;
        }else{
            if(id==filefind::Search::Capacity)id=search.id(at);
            else while(last<at && id<filefind::Search::Capacity){id=search.nextId(id);++last;}
            if(id>=fm_count)break;
            last=at;name=fm_entries[id].name;directory=fm_entries[id].is_dir;
        }
        using ResultRows=UI_RowBands<33,UI_SOFTKEY_Y,filefind::Search::Rows,15>;
        const int y=ResultRows::at(i);
        UI_Chrome::rowFocus(uidisp,4,y,248,15,focus);
        if(directory && ui_language_zh)
            uidisp->draw_text_raw(8,y+1,12,UI_COL_MUTED,-1,UI_TR("DIR","目录"));
        else uidisp->draw_text_raw(10,y+4,8,UI_COL_MUTED,-1,directory?"DIR":"  >");
        FileDisplayText text;
        if(!fileHasUtf8(name) && *search.query()) {char ascii[34];search.label(name,ascii);uidisp->draw_text_raw(34,y+4,8,UI_COL_TEXT,-1,ascii);}
        else {displayFilePath(name,text,35);uidisp->draw_utf8(34,y+1,210,12,UI_COL_TEXT,-1,text,false);}
    }
    // The counter is a complete scan total; the filter appears in the
    // header and the fifth row remains available for real names.
    uidisp->endFrame();
}

static void drawPageFiles(void) {
    if(fmPlaces()){drawFilePlaces();return;}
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
    if(!fm_path_buf || !SystemFSIsMounted() || (!fm_count&&!fmNeedsStream()))return;
    clearDesktopModifiers();
    filefind::Search search(viewer_name);
    search.open(scripts);
    finderRebuild(fmNeedsStream()?0:fm_sel);
    renderFullUI();
}

static void finderKey(unsigned key,bool repeat) {
    using filefind::Search;
    Search search(viewer_name);
    clearDesktopModifiers();
    if(fmNeedsStream()){
        auto *stream=fmStream();
        if(!SystemFSIsMounted() || (!repeat&&(key==KEY_F6||key==KEY_ON))){
            freeFinderStream();search.close();renderFullUI();return;
        }
        if(!repeat&&(key==KEY_F5||key==KEY_ENTER)){
            if(stream)if(auto *hit=stream->selected()){
                if(fmFocusName(hit->name,hit->directory,true)){
                    freeFinderStream();search.close();fmEnsureVisible();renderFullUI();return;
                }
                stream->fail(FR_NO_FILE);renderFullUI();
            }
            return;
        }
        int move=key==KEY_UP?-1:key==KEY_DOWN?1:key==KEY_LEFT?-Search::Rows:key==KEY_RIGHT?Search::Rows:0;
        if(move){
            if(!stream||stream->state!=filefind::Stream::Ready||!stream->count)return;
            const int64_t q=int64_t(stream->rank)+move;
            const unsigned next=q<0?0:unsigned(q)>=stream->count?stream->count-1:unsigned(q);
            if(next==stream->rank)return;
            if(next<stream->first||next>=stream->first+stream->used){
                finderRebuild(next/Search::Rows*Search::Rows,nullptr,true);
                if(auto *v=fmStream())v->rank=next;
                renderFullUI();
            }else{
                const unsigned old=stream->rank;stream->rank=next;
                drawFinder(int(old),stream->first);
            }
            return;
        }
        const auto action=search.press(key,repeat);
        if(action==Search::Rebuild)finderRebuild();
        if(action==Search::Rebuild||action==Search::Redraw)renderFullUI();
        return;
    }
    const unsigned previous=search.rank(), first=search.first();
    Search::Action action=search.press(key,repeat);
    if(!SystemFSIsMounted() || search.saved()!=fm_count)action=Search::Cancel;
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
[[gnu::noinline]] static void fmReturnToList(char *child, bool directory, uint32_t fallback, uint32_t scroll) {
    char name[sizeof(FILINFO::fname)];
    strcpy(name,child);*child='\0';
    refreshDir();
    fm_sel=fallback;fm_scroll=scroll;
    fmFocusName(name,directory);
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
    fmFocusName(name,directory);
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

static void fmActivateSelected(uint32_t readingOffset=0) {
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
        if(sheet::isFile(entry.name)){
            launchSheet(fm_path_buf,path_len);
            return;
        }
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
        if(readingOffset)viewerSeekOffset(readingOffset);
    }
    renderFullUI();
}

// F5 is intentionally only on the text preview of a .csv/.tsv file;
// normal Files Open stays a non-destructive text operation. Park the same
// source focus and viewport, and reopen it on return from Data.
static void fmImportViewedTable(){
    if(!SystemFSIsMounted()||!fm_path_buf||!fm_entries||fm_sel>=fm_count||
       fm_entries[fm_sel].is_dir||!lab_csv::delimiter(fm_entries[fm_sel].name))return;
    const char *name=fm_entries[fm_sel].name;
    const size_t len=strlen(fm_path_buf)+strlen(name)+2;
    char *path=len<=FM_PATH_MAX?static_cast<char*>(malloc(len)):nullptr;
    if(!path||!fileops::join(path,len,fm_path_buf,name)){
        free(path);fm_notice=len>FM_PATH_MAX?UI_FILES_PATH_LONG:UI_FILES_OOM;
        closeFileViewer();renderFullUI();return;
    }
    switchPage(PAGE_APPS,false);config_flush_if_dirty();drainKeyFifo();
    datum_session::setActiveApp(datum_session::AppId::Data,3);
    const int ret=RunDataFileImport(uidisp,path);free(path);drainKeyFifo();
    refreshIndicator();
    if(ret==CALC_EXIT_SHUTDOWN){performShutdown();return;}
    datum_session::setActiveApp(datum_session::AppId::Desktop,uint8_t(PAGE_FILES));
    switchPage(PAGE_FILES);
}

// Places has no startup work or own always-resident buffer. It exists only
// while this list is on screen, and uses the standard Files row/softkey grammar.
static const char *fmPlaceMessage(fileplaces::Result result) {
    using fileplaces::Result;
    switch(result) {
    case Result::Ok:return nullptr;
    case Result::Missing:return UI_TR("Not found at saved path","原位置已找不到");
    case Result::Changed:return UI_TR("Target changed; use Files","目标已变，请从文件打开");
    case Result::Invalid:return UI_TR("Cannot mark this path","无法收藏此路径");
    case Result::NoMemory:return UI_FILES_OOM;
    case Result::Full:return UI_TR("Places full; remove a mark","收藏已满，请移除一项");
    case Result::ReadOnly:return UI_TR("Places storage is read-only","收藏档案只读");
    default:return UI_TR("Could not read or save places","无法读写收藏");
    }
}
static const FmEntry *fmMarkSelection() {
    return fm_entries && fm_sel<fm_count ? fm_entries+fm_sel : nullptr;
}
static size_t fmMarkedPathPrefix(bool folder){
    const size_t n=strlen(fm_path_buf);
    return folder && n>1 ? n-1 : n;
}
static bool fmCanMark(bool folder) {
    const auto *p=fmPlaces();
    if(!p || p->status!=fileplaces::Result::Ok || !SystemFSIsMounted())return false;
    const auto *entry=folder?nullptr:fmMarkSelection();
    if(!folder && (!entry || (viewer_active && viewer_error)))return false;
    const size_t prefix=fmMarkedPathPrefix(folder);
    const char *leaf=entry?entry->name:"";
    if(prefix+strlen(leaf)>=FM_PATH_MAX)return false;
    if(entry && fm_path_buf[1]==0) {
        for(const auto *slot:fileplaces::Slots)if(fileplaces::samePath(leaf,slot+1))return false;
    }
    if(p->table.count<fileplaces::Capacity)return true;
    // A full list can still update the mark for this same target.
    for(unsigned i=0;i<p->table.count;++i) {
        const char *saved=p->table.items[i].path;
        if(fileplaces::samePrefix(saved,fm_path_buf,prefix) && fileplaces::samePath(saved+prefix,leaf))return true;
    }
    return false;
}
static void drawFilePlaces(int previous) {
    const auto &p=*fmPlaces();
    const bool full=previous<0;
    uidisp->beginFrame();
    if(full)uidisp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    for(unsigned i=0;i<p.table.count;++i) {
        if(!full && i!=unsigned(previous) && i!=p.selected)continue;
        const auto &e=p.table.items[i];
        const int y=UI_Chrome::MenuRows::top+int(i)*16;
        UI_Chrome::rowFocus(uidisp,4,y,251,15,i==p.selected);
        drawFileKind(y,e.kind==fileplaces::Kind::Folder,e.kind==fileplaces::Kind::Reading);
        UI_Chrome::indexStyled(uidisp,22,UI_Chrome::baseline(y,15,11),char('1'+i),i==p.selected);
        FileDisplayText escaped;
        uidisp->draw_utf8(38,y+1,210,12,UI_COL_TEXT,-1,displayFilePath(e.path,escaped,35),false);
    }
    if(!p.table.count && full)
        uidisp->draw_text_centered(8,UI_CONTENT_Y+40,240,12,UI_COL_MUTED,-1,UI_TR("No places yet","没有收藏"));
    const char *notice=p.notice?p.notice:fmPlaceMessage(p.status);
    if(!notice && p.table.damaged)notice=UI_TR("Some places could not be read","部分收藏无法读取");
    if(!notice && p.table.count==fileplaces::Capacity && !fmCanMark(true) && !fmCanMark(false))
        notice=fmPlaceMessage(fileplaces::Result::Full);
    if(notice && full)UI_Chrome::descriptionBand(uidisp,notice,nullptr,true);
    uidisp->endFrame();
}
static void fmOpenPlaces() {
    if(!fm_path_buf || !SystemFSIsMounted() || fmPlaces())return;
    clearDesktopModifiers();
    if(auto *m=fmActions())m->mode=FileActions::Closed;
    auto *p=static_cast<FilePlaces *>(malloc(sizeof(FilePlaces)));
    if(!p){
        if(viewer_active && uidisp && uidisp->hasBuffer()){
            const char *const keys[UI_SOFTKEY_COUNT]={nullptr,nullptr,nullptr,nullptr,nullptr,UI_TR("Back","返回")};
            uidisp->beginFrame();
            UI_Modal::drawCard(uidisp,UI_TR("Places","收藏"),UI_FILES_OOM,nullptr);
            UI_SoftBar::paint(uidisp,keys);uidisp->endFrame();
            waitModalKey(false);
        } else {
            fm_notice=UI_FILES_OOM;fmEnsureVisible();
        }
        if(g_auto_off_reason==AutoOffReason::None)renderFullUI();
        return;
    }
    fmPath()->places=new(p) FilePlaces;
    p->status=fileplaces::load(p->table);
    renderFullUI();
}
static void fmWritePlaces(FilePlaces &p,const char *done) {
    const auto result=fileplaces::save(p.table);
    // A short write or failed flush can leave a partial inactive copy. Go
    // back to the last verified record; never claim the change was saved.
    if(result!=fileplaces::Result::Ok)p.status=fileplaces::load(p.table);
    p.notice=result==fileplaces::Result::Ok?done:fmPlaceMessage(result);
    if(p.selected>=p.table.count)p.selected=p.table.count?p.table.count-1:0;
    renderFullUI();
}
static void fmMarkPlace(bool folder) {
    using namespace fileplaces;
    auto &p=*fmPlaces();
    if(!fmCanMark(folder))return;
    const auto *entry=folder?nullptr:fmMarkSelection();
    const bool reading=!folder && viewer_active;
    const auto kind=folder || (entry && entry->is_dir)?Kind::Folder:reading?Kind::Reading:Kind::File;
    const uint32_t offset=reading?viewerSourceOffset():0;
    const size_t prefix=fmMarkedPathPrefix(folder), suffix=entry?strlen(entry->name):0;
    auto *name=static_cast<char *>(malloc(prefix+suffix+1));
    if(!name){p.notice=UI_FILES_OOM;renderFullUI();return;}
    memcpy(name,fm_path_buf,prefix);
    if(suffix)memcpy(name+prefix,entry->name,suffix);
    name[prefix+suffix]=0;
    const unsigned at=p.table.find(name);
    if(at<p.table.count && p.table.items[at].kind==Kind::Reading && kind==Kind::File) {
        free(name);p.selected=at;p.notice=UI_TR("Reading position already saved","已有阅读位置");
        renderFullUI();return;
    }
    Identity id;
    const auto found=snapshot(name,kind,offset,id);
    if(found!=Result::Ok){free(name);p.notice=fmPlaceMessage(found);renderFullUI();return;}
    p.selected=at;
    auto &stored=p.table.items[at];
    if(at<p.table.count) {
        const bool same=stored.kind==kind && stored.offset==offset &&
                        !strcmp(stored.path,name) && !memcmp(&stored.id,&id,sizeof(id));
        if(same){free(name);p.notice=UI_TR("Already saved","已收藏");renderFullUI();return;}
        free(stored.path);
    }else ++p.table.count;
    stored={name,id,offset,kind};
    fmWritePlaces(p,UI_TR("Place saved","已收藏"));
}
static void fmUsePlace() {
    auto &p=*fmPlaces();
    if(p.selected>=p.table.count)return;
    const auto &entry=p.table.items[p.selected];
    auto check=fileplaces::check(entry);
    if(check!=fileplaces::Result::Ok){p.notice=fmPlaceMessage(check);renderFullUI();return;}
    const size_t n=strlen(entry.path);
    const bool folder=entry.kind==fileplaces::Kind::Folder;
    if(folder) {
        memcpy(fm_path_buf,entry.path,n+1);
        if(n>1){fm_path_buf[n]='/';fm_path_buf[n+1]=0;}
        fmClosePlaces();closeFileViewer();refreshDir();renderFullUI();
        return;
    }
    const uint32_t offset=entry.offset;
    auto *full=fileplaces::copy(entry.path,n);
    if(!full){p.notice=UI_FILES_OOM;renderFullUI();return;}
    const char *leaf=strrchr(full,'/')+1;
    const size_t parent=leaf-full;
    fmClosePlaces();closeFileViewer();
    memcpy(fm_path_buf,full,parent);fm_path_buf[parent]=0;
    refreshDir();
    const bool found=fmFocusName(leaf,false);
    free(full);
    if(found){fmEnsureVisible();fmActivateSelected(offset);}
    else {
        if(!fm_notice)fm_notice=UI_FILES_READ_ERR;
        fmEnsureVisible();renderFullUI();
    }
}
static void fmPlaceKey(unsigned key) {
    auto &p=*fmPlaces();
    if(key==KEY_F6 || key==KEY_ON || !SystemFSIsMounted()){
        fmClosePlaces();renderFullUI();return;
    }
    if(key==KEY_F1 || key==KEY_F2){fmMarkPlace(key==KEY_F1);return;}
    if(key==KEY_F5 || key==KEY_ENTER){fmUsePlace();return;}
    if(key==KEY_F4 && p.table.count && p.status==fileplaces::Result::Ok) {
        p.table.erase(p.selected);fmWritePlaces(p,UI_TR("Place removed","已移除收藏"));return;
    }
    const unsigned old=p.selected;
    const char digit=actionChar(key,2);
    if(digit>='1' && unsigned(digit-'1')<p.table.count)p.selected=unsigned(digit-'1');
    else if(key==KEY_UP && old)p.selected=old-1;
    else if(key==KEY_DOWN && old+1<p.table.count)p.selected=old+1;
    if(old!=p.selected){
        if(p.notice){p.notice=nullptr;renderFullUI();}
        else drawFilePlaces(int(old));
    }
}

// Datum R9 2x5 Standard Menu source for File Actions (one page + description).
static const char *fileActionDesc(void *ctx,unsigned i,char *buf,size_t cap) {
    const auto &m=*static_cast<const FileActions*>(ctx);
    switch(i) {
    case 0: return UI_TR("Rename focused file or folder","修改当前文件或文件夹名称");
    case 1: return UI_TR("Mark focused file for copy","将当前文件加入文件剪贴板");
    case 2: return UI_TR("Mark focused file for move (cut)","将当前文件标记为移动（剪切）");
    case 3: {
        const char *src=m.source?strrchr(m.source,'/'):nullptr;
        if(!src)return UI_TR("Clipboard empty","剪贴板为空");
        FileDisplayText escaped;
        const char *name=displayFilePath(src+1,escaped,22);
        snprintf(buf,cap,m.cut?UI_TR("Paste (move): %s","粘贴：%s（移动）")
                              :UI_TR("Paste (copy): %s","粘贴：%s（复制）"),name);
        return buf;
    }
    case 4: return UI_TR("Create new folder here","在当前目录下创建新文件夹");
    case 5: return UI_TR("Create empty text or .py file","在当前目录下创建空白文本/脚本");
    case 6: return UI_TR("Saved locations: folders, files, text","收藏的目录、文件和阅读位置");
    default: return nullptr;
    }
}

static datum::MenuSource makeFileActionMenu(FileActions &m) {
    static datum::MenuItem items[7];
    items[0]={UI_TR("Rename","重命名"),nullptr,nullptr};
    items[1]={UI_TR("Copy","复制"),nullptr,nullptr};
    items[2]={UI_TR("Cut","剪切"),nullptr,nullptr};
    items[3]={UI_TR("Paste","粘贴"),nullptr,nullptr};
    items[4]={UI_TR("New folder","新建文件夹"),nullptr,nullptr};
    items[5]={UI_TR("New file","新建文件"),nullptr,nullptr};
    items[6]={UI_TR("Places","收藏"),nullptr,nullptr};
    datum::MenuSource src{};
    src.items=items;
    src.count=7U;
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
        size_t start=m.cursor;
        while(start){const size_t back=filename::previous(m.name,start);
            if(fileWidth(m.name+back,m.name+m.cursor)>33)break;start=back;}
        UI_Chrome::inputField(uidisp,11,44,234,18,uint8_t(datum_chrome::InputStyle::Edit));
        if(start)uidisp->draw_char_ascii(15,49,'<',8,UI_COL_MUTED,-1);
        FileDisplayText part;
        const char *end=fileChunk(m.name+start,part,35);
        uidisp->draw_utf8(21,46,210,12,UI_COL_TEXT,-1,part,false);
        if(*end)uidisp->draw_char_ascii(237,49,'>',8,UI_COL_MUTED,-1);
        uidisp->draw_vline(21+6*fileWidth(m.name+start,m.name+m.cursor),46,59,UI_COL_INK);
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
    const bool targetDir=rename?e->is_dir:m.mode==FileActions::Folder;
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
    const char *placeWarning=nullptr;
    if(result==fileops::Result::Ok){
        if((rename || (paste && m.cut)) &&
           fileplaces::follow(rename?src:m.source,dst,rename&&e->is_dir)!=fileplaces::Result::Ok)
            placeWarning=UI_TR("Done; places not updated","已完成，收藏未更新");
        sys_disk_valid=false;
        refreshDir();
        fmFocusName(n,targetDir);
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
    } else fmActionEnd(result==fileops::Result::Ok ? placeWarning : fileActionMessage(result));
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
        if(pick==6){fmOpenPlaces();return;}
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
        else if(key==KEY_LEFT){m.cursor=filename::previous(m.name,m.cursor);}
        else if(key==KEY_RIGHT){m.cursor=filename::following(m.name,m.cursor);}
        else if(key==KEY_BACKSPACE){
            if(m.cursor){const unsigned old=m.cursor;m.cursor=filename::previous(m.name,m.cursor);memmove(m.name+m.cursor,m.name+old,len-old+1);}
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

static bool fmConfirmDelete(const char *title,const char *name){
    FileDisplayText text;
    if(fileWidth(name)<=35){displayFilePath(name,text,35);drawSystemNotice(title,markFileLabel(text),UI_TR("ENTER Delete","ENTER 删除"),UI_TR("Cancel","取消"));return waitModalKey(true)==KEY_ENTER;}
    // Exact, paginated spelling. No confirmation before inspecting the
    // final page; cancel remains possible on every page. Long names that
    // differ only in the hidden middle cannot share a deletion prompt.
    unsigned page=0;
    for(;;){
        const char *p=name;
        for(unsigned i=0;i<page*4 && *p;++i)p=fileChunk(p,text,39);
        uidisp->beginFrame();uidisp->draw_rect(0,14,256,98,-1,UI_COL_WHITE);
        uidisp->draw_text_centered(4,17,248,12,UI_COL_INK,-1,title);
        for(unsigned row=0;row<4&&*p;++row){p=fileChunk(p,text,39);uidisp->draw_utf8(9,34+15*row,234,12,UI_COL_TEXT,-1,text,false);}
        const bool more=*p!=0;
        uidisp->draw_text_centered(0,97,256,12,UI_COL_MUTED,-1,more?UI_TR("Right: more name","右键：其余名称"):UI_TR("ENTER Delete","ENTER 删除"));
        const char *keys[6]={nullptr,nullptr,nullptr,nullptr,nullptr,UI_TR("Cancel","取消")};UI_SoftBar::paint(uidisp,keys);uidisp->endFrame();
        const unsigned k=waitModalKey(false);
        if(k==KEY_ON||k==KEY_F6)return false;
        if(k==KEY_LEFT&&page)--page;
        else if(k==KEY_RIGHT&&more)++page;
        else if(k==KEY_ENTER&&!more)return true;
    }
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
    if (!fmConfirmDelete(title,entry.name)) {
        fm_path_buf[path_len] = '\0';
        if (g_auto_off_reason == AutoOffReason::None) renderFullUI();
        return;
    }

    drawSystemNotice(title,UI_WAIT_TEXT,nullptr);
    fmForgetSource(fm_path_buf,entry.is_dir);
    FRESULT res = entry.is_dir ? FS_DeleteFolderOrFile(fm_path_buf) : f_unlink(fm_path_buf);
    const bool placeError=res==FR_OK && fileplaces::follow(fm_path_buf,nullptr,entry.is_dir)!=fileplaces::Result::Ok;
    fm_path_buf[path_len] = '\0';
    sys_disk_valid = false;

    uint32_t old_sel = fm_sel;
    refreshDir();
    fm_sel = old_sel;
    if(placeError && !fm_notice)fm_notice=UI_TR("Done; places not updated","已完成，收藏未更新");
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
        vTaskDelay(pdMS_TO_TICKS(20));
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
        sh->printf("%s %s\nBase: %s\nSource review: %s\n", BUILD_STAMP,DATUM_REFINEMENT_TAG,DATUM_PLATFORM_BASE,DATUM_SOURCE_REVIEW_DATE);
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

// One display-value snapshot for the live page. A full paint establishes
// the baseline on entry, resume or manual refresh. No cached LCD pixels;
// tick sampling cannot erase the separately owned disk block.
static void drawPageSys(bool full, const uint32_t *sample) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;

    struct Live {
        uint32_t heapUsed,heapCap,zUsed,zCap,ratioBits;
        uint32_t cpu,mv,local,swap;
        int32_t temp;
    };
    static Live drawn{};
    Live next{};
    next.heapUsed = getHeapAllocateSize() / 1024U;
    next.heapCap = (uint32_t)(getTotalHeapCapacity() / 1024U);
    uint32_t zFree=0U,zCap=0U;
    (void)ll_mem_phy_info(&zFree,&zCap);
    next.zCap = zCap / 1024U;
    next.zUsed = (zCap >= zFree) ? (zCap - zFree) / 1024U : 0U;
    float ratio=0;
    if (next.zCap) {
        ratio=ll_mem_comprate();
        // A frozen non-finite diagnostic value still has a stable display.
        memcpy(&next.ratioBits,&ratio,sizeof(ratio));
    }
    next.cpu = ll_get_cur_freq();
    next.temp = (int32_t)ll_get_core_temp();
    const uint32_t mv=sample ? *sample : ll_get_bat_voltage();
    next.mv = mv<400U ? 0U : mv;
    next.local = (uint32_t)(getOnChipHeapAllocated() / 1024U);
    next.swap = (uint32_t)(getSwapMemHeapAllocated() / 1024U);

    const bool heap=full||next.heapUsed!=drawn.heapUsed||next.heapCap!=drawn.heapCap;
    const bool zram=full||next.zUsed!=drawn.zUsed||next.zCap!=drawn.zCap||next.ratioBits!=drawn.ratioBits;
    const bool cpu=full||next.cpu!=drawn.cpu||next.temp!=drawn.temp;
    const bool foot=full||next.mv!=drawn.mv||next.local!=drawn.local||next.swap!=drawn.swap;
    if (full) {
        uidisp->beginFrame();
        uidisp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    }
    char text[64];
    if (heap || zram) {
        uidisp->beginFrame();
        if (heap) {
            if (!full) uidisp->fillBand(0,16,LCD_PIX_W,24,UI_COL_WHITE);
            const uint32_t pct=next.heapCap ? next.heapUsed*100U/next.heapCap : 0U;
            snprintf(text,sizeof(text),"%lu/%lu KiB",(unsigned long)next.heapUsed,(unsigned long)next.heapCap);
            drawMetricBlock(16,UI_TR("Heap used","已用堆内存"),text,pct,7);
        }
        if (zram) {
            if (!full) uidisp->fillBand(0,40,LCD_PIX_W,24,UI_COL_WHITE);
            const uint32_t pct=next.zCap ? next.zUsed*100U/next.zCap : 0U;
            const char *value=UI_TR("N/A","不可用");
            if (next.zCap) {
                snprintf(text,sizeof(text),"%lu/%lu KiB (%.2f)",
                         (unsigned long)next.zUsed,(unsigned long)next.zCap,(double)ratio);
                value=text;
            }
            drawMetricBlock(40,UI_SYS_ZRAM,value,pct,7);
        }
        uidisp->endFrame();
    }
    if (full) {
        uint32_t pct=0U;
        const char *value=UI_TR("N/A","不可用");
        if (sys_disk_valid && sys_disk_total_kb>0U) {
            pct=(uint32_t)(((uint64_t)sys_disk_used_kb*100U)/sys_disk_total_kb);
            snprintf(text,sizeof(text),"%lu.%lu/%lu.%lu MiB",
                     (unsigned long)(sys_disk_used_kb/1024U),
                     (unsigned long)((sys_disk_used_kb%1024U)*10U/1024U),
                     (unsigned long)(sys_disk_total_kb/1024U),
                     (unsigned long)((sys_disk_total_kb%1024U)*10U/1024U));
            value=text;
        }
        drawMetricBlock(64,UI_SYS_DISK,value,pct,6);
    }
    if (cpu || foot) {
        uidisp->beginFrame();
        if (cpu) {
            // The disk bar owns y=80..85, this row owns y=86..93.
            // Clear old ink before painting a narrower value such as 99 MHz.
            if (!full) uidisp->fillBand(0,86,LCD_PIX_W,8,UI_COL_WHITE);
            snprintf(text,sizeof(text),"CPU %lu MHz   %ld C",(unsigned long)next.cpu,(long)next.temp);
            uidisp->draw_text_clipped(8,86,LCD_PIX_W-16,8,UI_COL_TEXT,-1,text);
        }
        if (foot) {
            if (!next.mv)
                snprintf(text,sizeof(text),UI_TR("USB | Heap %luK+%luK","USB | 堆 %luK+%luK"),
                         (unsigned long)next.local,(unsigned long)next.swap);
            else
                snprintf(text,sizeof(text),UI_TR("Batt %lu mV | Heap %luK+%luK","电池 %lu mV | 堆 %luK+%luK"),
                         (unsigned long)next.mv,(unsigned long)next.local,(unsigned long)next.swap);
            UI_Chrome::descriptionBand(uidisp,text);
        }
        uidisp->endFrame();
    }
    if (full) uidisp->endFrame();
    drawn=next;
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
    case SET_POWER:      return UI_TR("Normal/Save/Low: clock and power","正常/省电/低频：调节主频与功耗");
    case SET_CONTRAST:   return UI_TR("Left/Right adjusts LCD contrast live","左右键实时调节 LCD 灰阶对比度");
    case SET_AUTO_OFF:   return UI_TR("Auto-save & power off after idle","无操作自动保存现场并关机");
    case SET_MEM_SWAP:   return UI_TR("Enable compressed ZRAM swap for heap","开启压缩换页以扩大可用内存");
    case SET_AUTO_START: return UI_TR("Choose the screen shown after startup","选择开机后显示的界面");
    case SET_CLOCK:      return UI_TR("Press ENTER to edit system clock","按 ENTER 编辑当前系统时间");
    case SET_USB_CHARGE:
#if CONFIG_ENABLE_USB_CHARGING
        return UI_TR("Enable or disable USB battery charging","控制通过 USB 对电池充电");
#else
        return UI_TR("Charging stays off; USB recovery works","充电固定关闭；不影响 USB 恢复");
#endif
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

static void drawPageSet(uint32_t rows, bool refreshHelp) {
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
    int first=-1,last=-1;

    for (int r = 0; r < int(SET_VISIBLE_ROWS); r++) {
        int idx = set_scroll + r;
        if (idx >= SET_ITEM_COUNT) break;

        if (!(rows & (1U << idx))) continue;
        int ry = datum::MenuMetrics::rowAt(r);
        if(first<0)first=ry;
        last=ry+15;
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
        case SET_AUTO_START: { /* Startup screen: Apps / Calc */
            int am = config_get_auto_start();
            value=(am == AUTO_START_CALC) ? UI_TR("Calc","计算") : UI_TR("Apps","应用桌面");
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

    // The help tray follows selection/mode, not a value within one row.
    // Keep its own transaction for a disjoint focus update; the picked
    // rows still use the Loader's full-width packed transfer.
    constexpr int helpY=UI_SOFTKEY_Y-18;
    const bool split=!full&&refreshHelp&&first>=0&&last<helpY-7;
    if(!full&&first>=0&&(!refreshHelp||split))
        uidisp->mark_dirty(0,first,LCD_PIX_W-1,last);
    if(split){uidisp->endFrame();uidisp->beginFrame();}
    if(full||refreshHelp) {
        const char *desc = clock_edit_mode
            ? UI_TR("UP/DN: edit | L/R: field | ENTER: done","上下修改，左右切段，ENTER 完成")
            : settingDescription(set_sel);
        UI_Chrome::descriptionBand(uidisp,desc,nullptr,false);
    }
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
        if(previous!=set_sel)drawPageSet((1U << previous) | (1U << set_sel),true);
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
    // Identify the actual application firmware separately from its retained
    // safe platform baseline. This does not change or describe the loader
    // version installed on an individual calculator.
    uidisp->draw_text_raw(7,15,12,UI_COL_INK,-1,BUILD_STAMP);
    uidisp->draw_text_raw(94,17,8,UI_COL_SECONDARY,-1,DATUM_REFINEMENT_TAG);
    uidisp->draw_text_clipped(116,ui_language_zh?15:17,134,ui_language_zh?12:8,UI_COL_MUTED,-1,
                            UI_TR("Base: " DATUM_PLATFORM_BASE_SHORT,"底层 " DATUM_PLATFORM_BASE_SHORT));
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
    // loader and system; label the source review date as such, never
    // present that epoch as the actual inspection/build time.
    const char *review=session
        ? UI_TR("~ Session | Source review: " DATUM_SOURCE_REVIEW_DATE,"~ 本次时钟 | 源码复核: " DATUM_SOURCE_REVIEW_DATE)
        : UI_TR("Source review: " DATUM_SOURCE_REVIEW_DATE,"源码复核: " DATUM_SOURCE_REVIEW_DATE);
    // Show boot levels where a user can photograph them after an unexpected
    // restart. Older diagnostic loaders encode bit 31 differently.
    const uint32_t pre = ll_rtc_pre();
    if (!(pre & 0x80000000U) && (pre >> LL_RTC_PRE_USB_SHIFT)) {
        const uint32_t rtc = ll_rtc_diag();
        char line[40];
        snprintf(line,sizeof line,"%s U%u P%u B%X  RTC %s%s",
                 ui_language_zh ? "BOOT" : "Boot",
                 unsigned(pre >> LL_RTC_PRE_USB_SHIFT) & 7U,
                 unsigned(pre >> LL_RTC_PRE_PSW_SHIFT) & 3U,
                 unsigned(pre >> LL_RTC_PRE_BO_SHIFT) & 15U,
                 session ? "~" : "", rtc == UINT32_MAX ? "--" :
                 rtc & LL_RTC_BUSY ? "..." : rtc & LL_RTC_ERROR ? "ERR" : "OK");
        uidisp->draw_text_clipped(7,99,244,12,UI_COL_MUTED,-1,line);
    } else uidisp->draw_text_clipped(7,99,244,12,UI_COL_MUTED,-1,review);
#endif
    struct KeyHint {
        const char *k1;
        const char *d1;
        const char *k2;
        const char *d2;
    };
    static const KeyHint hints[] = {
        { "HOME",    "Calc",     "APPS",    "Apps"      },
        { "APPS 0-9","Launch",   "F1/ENTER","Open app" },
        { "SH+ON",   "Off",      "ON++/-",  "Contrast" },
        { "ON+F5",   "Recovery", "ON+F6",   "Reboot"   },
        { "Boot F2", "USB",      "Boot F3", "EDB"      }
    };

    for (size_t i = 0; i < sizeof(hints) / sizeof(hints[0]); i++) {
        int y= 32+i*13;
        const char *d1=hints[i].d1, *d2=hints[i].d2;
        if(ui_language_zh){
            static const char *const z[][2]={
                {"计算","应用"},{"直达","打开应用"},{"关机","对比度"},{"恢复","重启"},{"USB","EDB"}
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

// Older v3.7.1/v4.1 Loaders may reject ordinary cuts because of RTC.
// Their CLOCKLESS entry checks its own storage and USB/wake guards.
// R16+ also recognizes an explicitly authorized best-effort force cut.
static uint32_t __attribute__((naked, noinline, target("arm"))) ll_power_off_clockless_arg(uint32_t arg)
{
    (void)arg;
    __asm volatile("swi %0\n\tbx lr" :: "i"(LL_SWI_PWR_CLOCKLESS));
}

static inline uint32_t ll_power_off_clockless(void) { return ll_power_off_clockless_arg(0U); }
static inline uint32_t ll_power_off_force(void) { return ll_power_off_clockless_arg(LL_PWR_FORCE_SYNC_BYPASS); }

static void restorePowerSaveMode(void) {
    char ps = config_get_power_save();
    ll_cpu_slowdown_enable((ps == 'S') ? 1 : ((ps == 'L') ? 2 : 0));
}

static bool waitOnKeyReleased(const char *title, uint32_t maxMs) {
    if (ll_vm_is_key_down(KEY_ON) == 0U) return true;
    if (uidisp != NULL && uidisp->hasBuffer()) {
        uidisp->resetClip();
        uidisp->beginFrame();
        uidisp->fillBand(0, 0, LCD_PIX_W, 127, UI_COL_WHITE);
        UI_Modal::drawCard(uidisp, title, UI_TR("Release ON to power off", "请松开 ON 键关机"), nullptr);
        uidisp->endFrame();
    }
    unsigned up = 0U;
    const uint32_t steps = maxMs / 10U;
    for (uint32_t i = 0U; i < steps; ++i) {
        SystemUICheckSuspendPoint();
        // Qualify low battery independently of a held ON key.
        (void)checkAutoPowerOff(false);
        if (g_auto_off_reason == AutoOffReason::LowBattery) return false;
        if (ll_vm_is_key_down(KEY_ON) == 0U) {
            if (++up >= 20U) return true;
        } else {
            up = 0U;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}

static void drawShutdownForceCard(const char *head, const char *body, const char *hint) {
    if (uidisp == NULL || !uidisp->hasBuffer()) return;
    const int mx = UI_CompactCard::x, my = UI_CompactCard::y, mw = UI_CompactCard::w;
    uidisp->resetClip();
    uidisp->beginFrame();
    uidisp->fillBand(0, 0, LCD_PIX_W, 127, UI_COL_WHITE);
    UI_CompactCard::frame(uidisp);
    uidisp->draw_rect(mx + 1, my + 1, mw - 2, 16, -1, UI_COL_SURFACE);
    uidisp->draw_text_clipped(mx + 7, my + 3, mw - 14, 12, UI_COL_INK, -1, head);
    uidisp->draw_hline(mx + 1, mx + mw - 2, my + 17, UI_COL_GROUP);
    uidisp->draw_text_centered(mx + 6, my + 30, mw - 12, 12, UI_COL_TEXT, -1, body);
    uidisp->draw_hline(mx + 6, mx + mw - 7, my + 51, UI_COL_PILL_BG);
#ifdef EXISTOS_UI_ZH
    const bool wide = UIFontIsLabel(hint);
#else
    const bool wide = false;
#endif
    uidisp->draw_text_centered(mx + 4, my + (wide ? 54 : 56), mw - 8, wide ? 12 : 8, UI_COL_SECONDARY, -1, hint);
    const char *const errKeys[UI_SOFTKEY_COUNT] = {
        nullptr, nullptr, nullptr, nullptr,
        UI_TR("Force", "强制"), UI_TR("Cancel", "取消")
    };
    UI_SoftBar::paint(uidisp, errKeys);
    uidisp->endFrame();
}

static bool g_boot_ps_pending = false;

static void applyBootPowerSaveIfPending(void) {
    if (!g_boot_ps_pending) return;
    g_boot_ps_pending = false;
    restorePowerSaveMode();
}

static void ui_flush_4bpp_hook(const uint8_t *fb4bpp, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    ll_disp_put_area_4bpp(fb4bpp, x0, y0, x1, y1);
    applyBootPowerSaveIfPending();
}

static void performShutdown(bool bootStorage) {
    // Close the Files read lease before saving or acquiring the Loader barrier.
    if(!bootStorage&&curPage==PAGE_FILES&&finderActive()&&fmStream()&&fmStream()->state==filefind::Stream::Scanning){
        fmStream()->close();fmStream()->state=filefind::Stream::Idle;
    }
    AutoOffReason reason = g_auto_off_reason;
    g_auto_off_reason = AutoOffReason::None;
    const char *title = reason == AutoOffReason::LowBattery ? UI_TR("Low battery","电量低") :
                                                             UI_TR("Power off","关机");
    auto promoteLowBattery = [&]() {
        // Do not start a second idle shutdown while this request is pending.
        (void)checkAutoPowerOff(false);
        if (g_auto_off_reason != AutoOffReason::LowBattery) return false;
        reason = AutoOffReason::LowBattery;
        g_auto_off_reason = AutoOffReason::None;
        title = UI_TR("Low battery","电量低");
        return true;
    };
    auto finish = [&]() {
        if (bootStorage) {
            // System has not applied saved settings or created any session.
            ll_cpu_slowdown_enable(0);
        } else {
            restorePowerSaveMode();
            if (g_auto_off_reason == AutoOffReason::None) renderFullUI();
        }
    };

    // Throttle before the one initial save, including LCD updates and flash.
    g_boot_ps_pending = false;
    ll_cpu_slowdown_enable(2);
    if (uidisp != NULL && uidisp->hasBuffer()) {
        uidisp->resetClip();
        uidisp->beginFrame();
        uidisp->fillBand(0,0,LCD_PIX_W,127,UI_COL_WHITE);
        UI_Modal::drawCard(uidisp,title,bootStorage ? UI_SHUTDOWN_MSG : UI_TR("Saving & powering off...","正在保存并关机"),nullptr);
        uidisp->endFrame();
    }

    bool force = bootStorage;
    // The storage warning precedes config/session initialization, so no
    // user session exists to capture. Never invent a save or require FTL.
    const bool saved = bootStorage || datum_session::saveBeforePowerOff(reason != AutoOffReason::None);
    if (!saved) {
        (void)promoteLowBattery();
        if (reason == AutoOffReason::Idle) {
            if (g_idle_fail_streak < 1U) {
                ++g_idle_fail_streak;
                clearDesktopModifiers();
                UI_Modal::drawCard(uidisp,title,UI_TR("Session save failed","工作现场保存失败"),
                                   UI_TR("Still on; will retry","保持开机，将再次尝试"));
                vTaskDelay(pdMS_TO_TICKS(1600));
                if (!promoteLowBattery()) {
                    g_last_activity = uiMonotonicTicks();
                    finish();
                    return;
                }
            }
        }
        if (reason == AutoOffReason::None) {
            clearDesktopModifiers();
            drawShutdownForceCard(
                UI_TR("Cannot save session", "无法保存工作现场"),
                UI_TR("Disk full or write failed", "磁盘已满或存储写入失败"),
                UI_TR("F5: Power off   F6: Cancel", "F5 强制关机   F6 取消"));
            const uint32_t k = waitModalKey(false, true);
            if (!promoteLowBattery() && k != KEY_F5) {
                finish();
                return;
            }
        }
        force = true;
    }
    // Loader's board_safe_ftl_sync() is the single authoritative post-save FTL
    // barrier; avoid issuing a duplicate System ll_flash_sync() before it.
    bool retriedLegacyRelease = false;
    for (;;) {
        (void)promoteLowBattery();
        const bool lowBattery = reason == AutoOffReason::LowBattery;
        uint32_t err;
        if (force) {
            err = ll_power_off_force();
        } else {
            // Loader owns the actual key-release, storage and wake guards.
            err = ll_power_off();
            // Only explicit -4 offers the legacy safe CLOCKLESS ABI.
            if (err == LL_PWR_CLOCKLESS_AVAILABLE) err = ll_power_off_clockless();
            if (lowBattery && err == LL_PWR_CLOCKLESS_FTL_ERROR) err = ll_power_off_force();
        }
        if (err == 0U) { // real hardware cut never returns
            g_idle_fail_streak = 0U;
            finish();
            return;
        }
        if (err == LL_PWR_CLOCKLESS_FTL_ERROR && reason == AutoOffReason::Idle && !force) {
            if (g_idle_fail_streak >= 1U) {
                force = true;
                continue;
            }
            ++g_idle_fail_streak;
        }
        // Legacy -1 can be returned immediately on a held key. Wait/retry
        // once here, without saving or flushing again. No UI pre-wait.
        if (reason == AutoOffReason::None && err == UINT32_MAX && !retriedLegacyRelease) {
            retriedLegacyRelease = true;
            const bool released = waitOnKeyReleased(title, 6000U);
            if (promoteLowBattery() || released) continue;
        }
        clearDesktopModifiers();

        if (err == LL_PWR_CLOCKLESS_FTL_ERROR && reason == AutoOffReason::None && !force) {
            drawShutdownForceCard(
                UI_TR("Storage sync failed", "存储同步失败"),
                UI_TR("Retry or force power off", "可重试同步或强制关机"),
                UI_TR("ENTER:Retry F5:Force F6:Cancel", "ENTER 重试  F5 强制  F6 取消"));
            const uint32_t k = waitModalKey(false, true);
            if (promoteLowBattery() || k == KEY_F5) {
                force = true;
                continue;
            }
            if (k == KEY_ENTER) {
                continue;
            }
            finish();
            return;
        }
        const char *why = err == LL_PWR_OFF_USB ? UI_TR("Stop USB use, unplug, retry.","退出 USB 模式、拔线后重试") :
                         err == LL_PWR_OFF_NO_ACK ? UI_TR("Power cut failed.","断电失败") :
                         err == LL_PWR_OFF_PENDING ? UI_TR("Power off in progress.","关机请求处理中") :
                         err == LL_PWR_CLOCKLESS_FTL_ERROR ? UI_TR("Final sync failed.","最终同步失败") :
                         (err == UINT32_MAX || err == LL_PWR_OFF_KEY_HELD) ?
                            UI_TR("Release ON, then try again.","松开 ON 后重试") :
                         err == UINT32_MAX-1U ? UI_TR("RTC check failed.","时钟检查失败") :
                         err == LL_PWR_CLOCKLESS_AVAILABLE ?
                            UI_TR("Clock unavailable.","时钟不可用") :
                            UI_TR("Power off cancelled.","已取消关机");
        UI_Modal::drawCard(uidisp,title,why,UI_TR("Still on","保持开机"));
        vTaskDelay(pdMS_TO_TICKS(900));
        if (reason == AutoOffReason::Idle) {
            if (err == LL_PWR_CLOCKLESS_FTL_ERROR) g_last_activity = uiMonotonicTicks();
            else SystemNotifyUserActivity();
        }
        finish();
        return;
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
            /* Toggle the next-boot request; never tear down a heap in use. */
            const bool nextBoot=!config_get_enable_mem_swap();
            config_set_enable_mem_swap(nextBoot);
            swap_reboot_notice_until = nextBoot ? 0U : ll_get_time_ms() + 2500U;
        } else {
            enableMemSwap(false);
            config_set_enable_mem_swap(false);
            swap_reboot_notice_until = 0U;
        }
        renderFullUI();
        break;
    }
    case SET_AUTO_START: { /* Startup screen: Apps / Calc */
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
        if(curPage==PAGE_FILES && fmPlaces())return;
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
    if(curPage==PAGE_FILES && fmPlaces() && key!=KEY_SHIFT &&
       key!=KEY_HOME && key!=KEY_APPS) {
        if(is_trig)fmPlaceKey(key);
        return;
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
        if(key==KEY_APPS && curPage==PAGE_APPS && !alpha && !shift &&
           desktopShiftProof.ready && uidisp && uidisp->hasBuffer()) {
            const int previous=home_sel;
            home_sel=0;
            if(previous) {
                drawPageApps(previous);
                drawAppsFocusTitle(unsigned(previous));
            }
            return;
        }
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
        const int page=int(viewerVisibleLines())-1;
        switch (key) {
        case KEY_UP: viewerGo(-1,false);break;
        case KEY_DOWN: viewerGo(1,false);break;
        case KEY_9:
        case KEY_F4:if(is_trig)viewerGo(1,true);break;
        case KEY_0:
        case KEY_F1:if(is_trig)viewerGo(-1,true);break;
        case KEY_F2:
        case KEY_SUBTRACTION:viewerGo(-page,false);break;
        case KEY_F3:
        case KEY_RIGHT: // advance, LEFT still closes the reader
        case KEY_PLUS:viewerGo(page,false);break;
        case KEY_F5:
            if(is_trig)if(const auto *entry=fmMarkSelection()){
                if(lab_csv::delimiter(entry->name))fmImportViewedTable();
                else if(!viewer_error)fmOpenPlaces();
            }
            break;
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
        case KEY_F3: if(set_sel!=SET_CLOCK)handleSettingsAdjust(-1);return;
        case KEY_F4: if(set_sel!=SET_CLOCK)handleSettingsAdjust(+1);return;
        case KEY_F5: handleSettingsAdjust(+1);return;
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
            if (moveHomeFocus(key)) {drawPageApps(previous);drawAppsFocusTitle(unsigned(previous));}
            break;
        }
        case KEY_1: case KEY_2: case KEY_3: case KEY_4: case KEY_5:
        case KEY_6: case KEY_7: case KEY_8: case KEY_9: case KEY_0: case KEY_ENTER: {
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
            else if(selected==appsdeck::sheet){ launchSheet(); }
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
    // Ignore startup-held confirmation keys until they really release.
    // A stuck confirmation sensor must not prevent SHIFT+ON or low battery.
    drainKeyFifo();
    const uint32_t choices[] = {KEY_ENTER, KEY_F6, KEY_F2};
    unsigned blocked = 0U;
    for (unsigned i=0; i<3U; ++i)
        if (ll_vm_is_key_down(choices[i])) blocked |= 1U<<i;
    uint32_t pending = UINT32_MAX;
    bool shifted = false;
    for (;;) {
        // No idle timer before config/session initialization.
        if (checkAutoPowerOff(false)) return KEY_ON;
        if (pending != UINT32_MAX && !ll_vm_is_key_down(pending)) {
            drainKeyFifo();
            return pending;
        }
        uint32_t ev = ll_vm_pop_key();
        if (ev == UINT32_MAX) {
            // Rearm startup-held choices only after stale queued presses
            // are consumed and the physical key is released.
            for (unsigned i=0; blocked && i<3U; ++i)
                if ((blocked & (1U<<i)) && !ll_vm_is_key_down(choices[i])) blocked &= ~(1U<<i);
        } else if ((ev >> 16) != 0U) {
            uint32_t key = ev & 0xFFFFU;
            if (key == KEY_SHIFT) shifted = !shifted;
            else {
                if (key == KEY_ON && shifted) return KEY_ON;
                shifted = false;
                for (unsigned i=0; i < (can_format ? 3U : 2U); ++i)
                    if (key == choices[i] && !(blocked & (1U<<i))) pending = key;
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
        uint32_t key;
        do {
            if (uidisp != NULL && uidisp->hasBuffer()) {
                uidisp->beginFrame();
                uidisp->clear(UI_COL_WHITE);
                UI_Chrome::topBar(uidisp);
                UI_Chrome::titleStatus(uidisp,UI_TR("Storage","存储"),can_format?UI_TR("No filesystem","无文件系统"):UI_TR("Mount failed","挂载失败"));

                uidisp->draw_round_rect(8, 22, LCD_PIX_W - 16, 94, UI_COL_BORDER, UI_COL_SURFACE);
                if (can_format) {
                    uidisp->draw_text_raw(16, 30, 12, UI_COL_INK, -1, UI_TR("Flash is not initialized.", "存储未初始化。"));
                    uidisp->draw_text_raw(16, 46, 12, UI_COL_TEXT, -1, UI_TR("Press [F2] to format.", "按 [F2] 格式化。"));
                } else {
                    uidisp->draw_printf(16, 38, 12, UI_COL_INK, -1, UI_TR("Flash mount error (%d).", "存储挂载失败 (%d)。"), (int)fres);
                }
                uidisp->draw_text_centered(12, 74, LCD_PIX_W - 24, ui_language_zh ? 12 : 8, UI_COL_MUTED, -1,
                                           UI_TR("[SHIFT+ON] Power off", "[SHIFT+ON] 关机"));
                uidisp->draw_hline(14, LCD_PIX_W - 15, 90, UI_COL_BORDER);
                uidisp->draw_text_centered(12, 97, LCD_PIX_W - 24, ui_language_zh ? 12 : 8, UI_COL_MUTED, -1,
                                           UI_TR("[ENTER] Retry   [F6] Skip", "[ENTER] 重试   [F6] 跳过"));
                uidisp->endFrame();
            }

            key = waitForFsKey(can_format);
            if (key == KEY_ON) performShutdown(true);
        } while (key == KEY_ON);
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
        uidisp->draw_text_centered(24, 56, LCD_PIX_W - 48, 12, UI_COL_INK, -1, UI_TR("Formatting...", "正在格式化..."));
        uidisp->endFrame();
    }

    BYTE *work = (BYTE *)pvPortMalloc(FF_MAX_SS);
    if (work == NULL) {
        UI_Modal::drawCard(uidisp, UI_TR("Storage", "存储"), UI_TR("Format OOM!", "格式化内存不足。"), NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }

    fres = f_mkfs(FS_FLASH_PATH, 0, work, FF_MAX_SS);
    vPortFree(work);

    if (fres == FR_OK) {
        fres = f_mount(fs, FS_FLASH_PATH, 1);
    }
    if (fres != FR_OK) {
        char ebuf[40];
        snprintf(ebuf, sizeof(ebuf), UI_TR("Format failed (%d).", "格式化失败 (%d)。"), (int)fres);
        UI_Modal::drawCard(uidisp, UI_TR("Storage", "存储"), ebuf, NULL);
        vTaskDelay(pdMS_TO_TICKS(1500));
        return;
    }
    SystemFSSetMounted(true);
    crash_log_init();
}

/* ============================================================================
 * Main UI Task & FIFO Key Scanner with Smooth Key-Repeat
 * ============================================================================ */

static unsigned navOwner() {
    // Stop before a held key can escape an overlay and become a different
    // action on its owner. Changes of selected row do not change owner.
    const unsigned owner=unsigned(curPage)*64u+(desktop_help_page>=0?8u:0u);
    if(curPage!=PAGE_FILES)return owner+(curPage==PAGE_SET && clock_edit_mode?4u:0u);
    if(fmPlaces())return owner+32u;
    if(viewer_active)return owner+1u;
    if(finderActive())return owner+2u;
    const auto *form=fmActions();
    return owner+(form && form->mode!=FileActions::Closed?16u:0u);
}
static bool isRepeatableKey(uint32_t key) {
    if(desktop_help_page>=0 || (curPage==PAGE_FILES && (fmPlaces() ||
                                  (fmActions() && fmActions()->mode))))return false;
    if(curPage==PAGE_TERM)return key==KEY_BACKSPACE;
    if(curPage==PAGE_FILES) {
        if(finderActive())return key_hold::arrow(key)||key==KEY_BACKSPACE;
        if(viewer_active&&key==KEY_LEFT)return false;
        return key_hold::arrow(key)||key==KEY_PLUS||key==KEY_SUBTRACTION;
    }
    if(curPage==PAGE_APPS)return false;
    if(curPage==PAGE_SET) {
        if(clock_edit_mode)return key==KEY_DOWN||key==KEY_UP||key==KEY_F1||key==KEY_F2||key==KEY_PLUS||key==KEY_SUBTRACTION;
        return key_hold::vertical(key)||(set_sel==SET_CONTRAST&&(key==KEY_LEFT||key==KEY_RIGHT));
    }
    return false;
}

void UI_Task(void *arg) {
    (void)arg;

    uidisp = new UI_Display(LCD_PIX_W, LCD_PIX_H, ui_flush_4bpp_hook);

    /* Ensure filesystem is mounted before initializing/loading config */
    checkFS();
    config_init();
    g_last_activity = uiMonotonicTicks();

    /* Apply persisted settings without redundant boot-time flash writes.
     * Defer power-save CPU throttling until after the first interactive frame
     * finishes flushing so boot restore & initial paint run unthrottled. */
    ll_disp_set_contrast(config_get_contrast());
    g_boot_ps_pending = true;

#if CONFIG_ENABLE_USB_CHARGING
    ll_charge_enable(config_get_enable_charge());
#endif

    if (config_get_enable_mem_swap()) {
        enableMemSwap(true);
    }

    /* Seamless Datum R9 Boot Restore with ON+F6 Safe-Boot Bypass.
     * Hold ON+F6 during boot to skip session restore safely (never deletes files);
     * hold HOME or VIEWS to bypass auto-start and land on Desktop. */
    const bool safeBypass = ll_vm_is_key_down(LL_KEY_BOOT_RESTORE_BYPASS) ||
                            (ll_vm_is_key_down(KEY_ON) && ll_vm_is_key_down(KEY_F6));
    const bool stayDesktop = safeBypass || ll_vm_is_key_down(KEY_HOME) || ll_vm_is_key_down(KEY_VIEWS);
    datum_session::BootRoute route{};
    const bool hasSession = datum_session::tryBootRestore(route, safeBypass);

    bool rendered = false;
    if (hasSession && !stayDesktop && route.activeApp != datum_session::AppId::Desktop) {
        using datum_session::AppId;
        switch (route.activeApp) {
        case AppId::Sheet:
            launchSheet();
            rendered=true;
            break;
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
    key_hold::Hold hold;
    // Compare against what was actually painted. Sampling again here
    // would lose a minute or battery transition during the first flush.
    uint32_t last_sec = paintedClockSecond;
    uint32_t init_mv = paintedBatteryMv;
    uint32_t last_batt_dv = (init_mv < 400U) ? 0U : (init_mv / 100U);
    uint32_t last_blink_ms = ll_get_time_ms();

    for (;;) {
        SystemUICheckSuspendPoint();

        if(curPage==PAGE_FILES&&fm_media_refresh){
            if(auto *m=fmActions())fmClearSource(*m);
            openFileManager();
            UIForceRefresh=true;
        }
        if (UIForceRefresh) {
            UIForceRefresh = false;
            // A media handoff is handled by openFileManager above. Long
            // reader windows (and the font freshly loaded with them) are
            // lease-bound; a repaint alone must not discard them.
            if(!viewer_long){
                if (viewer_bank) viewer_glyphs_incomplete=true;
                viewerfont::close(viewer_bank);viewer_bank=nullptr;
            }
            hold.clear();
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
                const unsigned owner=navOwner();
                const bool arm=!shift&&isRepeatableKey(key);
                keyMsg(key, KEY_TRIG);
                hold.clear();
                if(arm&&owner==navOwner())hold.arm(key);
            } else hold.release(key);
        }

        const unsigned repeat=hold.poll(curPage==PAGE_FILES&&key_hold::vertical(hold.key));
        if(repeat!=key_hold::None) {
            const unsigned owner=navOwner();
            if((curPage==PAGE_SET&&!clock_edit_mode&&key_hold::listEdge(set_sel,SET_ITEM_COUNT,SET_VISIBLE_ROWS,repeat))||
                (curPage==PAGE_FILES&&!viewer_active&&!finderActive()&&
                 key_hold::listEdge(fm_sel,fm_count,fmVisibleRows(),repeat)))hold.clear();
            else if(isRepeatableKey(repeat)) {
                keyMsg(repeat,KEY_LONG_PRESS);
                if(owner!=navOwner())hold.clear();
            } else hold.clear();
        }

        if(curPage==PAGE_FILES&&finderActive()&&fmStream()){
            auto *stream=fmStream();
            if(!SystemFSIsMounted()&&stream->state!=filefind::Stream::Failed){
                stream->fail(FR_NOT_READY);renderFullUI();
            }else{
                if(stream->state==filefind::Stream::Idle&&SystemFSIsMounted()){
                    const unsigned pick=stream->rank;
                    stream->begin(fm_path_buf,stream->first,stream->seeking?stream->anchor:nullptr);
                    stream->rank=pick;
                    renderFullUI();
                }
                if(stream->state==filefind::Stream::Scanning&&
                   stream->pump(filefind::Search(viewer_name),fm_path_buf))renderFullUI();
            }
        }

        /* Terminal cursor blink at 500 ms; avoid 100 Hz SWI when idle elsewhere */
        uint32_t now_ms = 0U;
        if (curPage == PAGE_TERM || swap_reboot_notice_until != 0U) {
            now_ms = ll_get_time_ms();
            if (curPage == PAGE_TERM && console != NULL &&
                (uint32_t)(now_ms - last_blink_ms) >= 500U) {
                last_blink_ms = now_ms;
                console->toggleCursor();
            }
        }

        if (g_auto_off_reason != AutoOffReason::None || SystemCheckAutoPowerOff()) {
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
                if (curPage == PAGE_SYS) {
                    // Keep the live groups and top bar independent so a
                    // time/battery change cannot transfer the unchanged disk.
                    if (top_dirty) drawTopBar(&cur_sec);
                    drawPageSys(false,&mv);
                } else {
                    uidisp->beginFrame();
                    if (top_dirty) drawTopBar(&cur_sec);
                    if (curPage == PAGE_INFO && mode_changed) {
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
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

#ifdef __cplusplus
}
#endif
