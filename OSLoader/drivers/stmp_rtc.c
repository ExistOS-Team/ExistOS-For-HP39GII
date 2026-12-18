#include <stdbool.h>
#include <stdint.h>

#include "board_up.h"
#include "regsrtc.h"
#include "regspower.h"
#include "rtc_up.h"
#include "llapi_code.h"

/* STMP3770 1.04 §§19.1-19.5, Fig 92 and Table 848. The initial copy
 * takes ~3 ms. All timeouts use DIGCTL and unsigned elapsed time. */
#define RTC_WRITE_US 300000U
#define RTC_COPY_US   10000U
#define RTC_START_US 700000U
#define SRC    BM_RTC_PERSISTENT0_CLOCKSOURCE
#define X24    BM_RTC_PERSISTENT0_XTAL24MHZ_PWRUP
#define X32    BM_RTC_PERSISTENT0_XTAL32KHZ_PWRUP
#define RATE   BM_RTC_PERSISTENT0_XTAL32_FREQ
#define WAKE   (BM_RTC_PERSISTENT0_DISABLE_PSWITCH | BM_RTC_PERSISTENT0_AUTO_RESTART)
#define OFF    (BM_RTC_CTRL_SFTRST | BM_RTC_CTRL_CLKGATE)
#define BUSY   (BM_RTC_STAT_NEW_REGS | BM_RTC_STAT_STALE_REGS)
#define RAM    __attribute__((section(".rtc_boot_bss")))

uint32_t rtc_boot_diag RAM;
uint32_t rtc_early_stat RAM;
static volatile uint32_t probe_sec RAM;
static volatile uint32_t probe_us RAM;
enum { FAILED, LATE_COPY, SETTLING, TESTING, RUNNING };
static volatile uint8_t state RAM;
static bool refreshing RAM;
static bool panel_retry RAM; /* never armed after a refresh has been issued */

static bool ready(uint32_t timeout)
{
    if (HW_RTC_CTRL_RD() & OFF) return false;
    uint32_t start = portBoardGetTime_us();
    while (HW_RTC_STAT_RD() & BUSY) {
        if (portBoardGetTime_us() - start >= timeout) return false;
    }
    return true;
}

void rtc_boot_sample(void)
{
    uint32_t power = HW_POWER_STS_RD();
    rtc_boot_diag = (((power >> BP_POWER_STS_VDDD_BO) & 7U) |
                     ((power & BM_POWER_STS_BATT_BO) ? 8U : 0U)) << LL_RTC_PRE_BO_SHIFT;
    /* Before power/PLL changes, never force a copy or touch a persistent bit. */
    if (HW_RTC_CTRL_RD() & OFF) portBoardRTCInit();
    if (HW_RTC_CTRL_RD() & OFF) return;
    uint32_t start = portBoardGetTime_us();
    unsigned polls = 32768U; /* DIGCTL may not be running this early */
    while ((rtc_early_stat = HW_RTC_STAT_RD()) & BUSY) {
        if (--polls == 0U || portBoardGetTime_us() - start >= RTC_COPY_US) return;
    }
    rtc_boot_diag |= LL_RTC_PRE_VALID | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0);
    if (HW_RTC_SECONDS_RD() == 0U) rtc_boot_diag |= LL_RTC_PRE_ZERO;
}

/* Ask the master, not the shadow we just wrote. FORCE_UPDATE reloads
 * all eight shadows, so never issue it with a pending write. */
static bool issue_refresh(void)
{
    if (!ready(RTC_COPY_US) && (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS) &&
        !ready(RTC_WRITE_US)) return false;
    if ((HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) ||
        (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS)) return false;
    HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
    return true;
}

static bool refresh_for(uint32_t timeout)
{
    return issue_refresh() && ready(timeout);
}

/* Boot only, after power and clock setup. A failed PRE still needs the
 * full slow path. Do not issue FORCE_UPDATE on top of another transfer. */
void rtc_begin_refresh(void)
{
    refreshing = (rtc_boot_diag & LL_RTC_PRE_VALID) &&
        !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) &&
        !(HW_RTC_STAT_RD() & BUSY);
    if (refreshing) HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
}

uint32_t rtc_get_persistent0(void)
{
    return ready(RTC_COPY_US) ? HW_RTC_PERSISTENT0_RD() : UINT32_MAX;
}

/* Start the optional quartz without switching the seconds mux yet.
 * The 24 MHz oscillator is ALWAYS on while awake; bit 4 affects off
 * state only. Bit 16 is NOT a retention lock: it raises PSWITCH's
 * wake threshold. Use the normal battery wake threshold (both bits 0). */
void portRTC_init(void)
{
    state = FAILED;
    bool issued = refreshing;
    refreshing = false;
    panel_retry = false;
    if (!issued && !issue_refresh()) {
        /* A pre-existing write, gate or suppress can outlast our bootstrap
         * budget. Never give it a second deadline on the boot path. */
        panel_retry = true;
        return;
    }
    if (!ready(RTC_COPY_US)) {
        /* The master-to-shadow copy can complete during panel setup. Do not
         * reset the copy engine, overwrite its destination, or spin longer. */
        state = LATE_COPY;
        return;
    }
    uint32_t p = HW_RTC_PERSISTENT0_RD();
    if ((rtc_boot_diag & LL_RTC_PRE_VALID) &&
        (((rtc_boot_diag ^ p) & (SRC | X24 | X32 | RATE)) ||
         ((HW_RTC_SECONDS_RD() == 0U) != ((rtc_boot_diag & LL_RTC_PRE_ZERO) != 0U))))
        rtc_boot_diag |= LL_RTC_PRE_CHANGED;

    uint32_t clear = WAKE | X24 | RATE | BM_RTC_PERSISTENT0_LOWERBIAS;
    if ((p & (SRC | X32)) != (SRC | X32)) {
        rtc_boot_diag |= LL_RTC_PRE_COLD;
        clear |= SRC;
    }
    if (p & clear) {
        HW_RTC_PERSISTENT0_CLR(clear);
        if (!ready(RTC_WRITE_US) || (HW_RTC_PERSISTENT0_RD() & clear)) return;
    }
    if (!(p & X32)) {
        HW_RTC_PERSISTENT0_SET(X32);
        if (!ready(RTC_WRITE_US) || !(HW_RTC_PERSISTENT0_RD() & X32)) return;
    }
    state = SETTLING;
}

/* Run after LCD reset, OTP and pump waits, BEFORE publishing DISP_READY.
 * No new task/timer, no spinning through a fixed crystal startup delay. */
void rtc_after_panel(void)
{
    if (panel_retry) {
        /* One opportunity after LCD settling, before DISP_READY/System.
         * No busy wait, no persistent writes, never restart an in-flight
         * NEW/STALE. No repeated runtime FORCE_UPDATE for a stuck chip. */
        panel_retry = false;
        /* A keyboard power chord may preempt even before DISP_READY.
         * Reuse the existing board primitives; no wait with IRQ masked. */
        uint32_t saved = board_disable_irqs();
        if (rtc_cut_ready()) {
            HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
            state = LATE_COPY;
        }
        board_restore_irqs(saved);
        return; /* consume the fresh shadow on the next scheduled check */
    }
    if (state == LATE_COPY) {
        /* Read only: finish an outstanding copy, verify an already
         * configured low-power source, then test actual seconds. */
        if (!rtc_cut_ready()) return;
        state = FAILED;
        if (HW_RTC_PERSISTENT0_RD() & BM_RTC_PERSISTENT0_LOWERBIAS) return;
    } else {
        if (state != SETTLING) return;
        state = FAILED;
        if (!ready(RTC_WRITE_US)) return;
        if (!(HW_RTC_PERSISTENT0_RD() & X32)) {
            rtc_boot_diag |= LL_RTC_PRE_CHANGED;
            return;
        }
        if (rtc_boot_diag & LL_RTC_PRE_COLD) {
            HW_RTC_PERSISTENT0_SET(SRC);
            if (!ready(RTC_START_US) || !refresh_for(RTC_COPY_US)) return;
        }
    }
    if ((HW_RTC_PERSISTENT0_RD() & (SRC | X32 | RATE | X24 | WAKE)) != (SRC | X32)) return;
    probe_sec = HW_RTC_SECONDS_RD();
    probe_us = portBoardGetTime_us();
    state = TESTING;
}

/* Called from the existing main task. MILLISECONDS is 24 MHz / 24000,
 * even with a missing 32 kHz crystal. Only SECONDS can prove progress.
 * Don't let a user's Set Clock operation masquerade as a running clock. */
void rtc_check_seconds(void)
{
    if (state == LATE_COPY) { rtc_after_panel(); return; }
    if (state != TESTING || !ready(RTC_COPY_US)) return;
    uint32_t elapsed = portBoardGetTime_us() - probe_us;
    if (elapsed < 2200000U) return;
    uint32_t delta = HW_RTC_SECONDS_RD() - probe_sec;
    /* Allow one more scheduled sample for a late-starting crystal. */
    if (delta == 1U && elapsed < 4000000U) return;
    state = FAILED;
    if ((HW_RTC_PERSISTENT0_RD() & (SRC | X32 | RATE | X24 | WAKE)) != (SRC | X32)) {
        rtc_boot_diag |= LL_RTC_PRE_CHANGED;
    } else if (delta >= 2U && delta <= elapsed / 1000000U + 1U) {
        state = RUNNING;
    } else if (!delta) {
        /* Stopped crystal: use 24 MHz only while awake, show ERR, retry
         * 32 kHz next boot. Never silently buy retention with 24 MHz
         * standby current. No wait in a brownout/IRQ handler. */
        HW_RTC_PERSISTENT0_CLR(SRC);
        (void)ready(RTC_WRITE_US);
    }
}

bool rtc_cut_ready(void)
{
    return !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) &&
           !(HW_RTC_STAT_RD() & BUSY);
}

/* STMP3770 §19.1/Table 838: P0 is first to copy and has its own STALE
 * bit; seconds is last. Accept only an isolated stale SECONDS field.
 * Verify low-power wake policy using the valid P0, with no software writes. */
bool rtc_clockless_ready(void)
{
    const uint32_t sec_stale = 0x80U << BP_RTC_STAT_STALE_REGS;
    const uint32_t ctrl_block = OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG;
    if ((HW_RTC_CTRL_RD() & ctrl_block) || (HW_RTC_STAT_RD() & BUSY) != sec_stale)
        return false;
    if (HW_RTC_PERSISTENT0_RD() & (WAKE | X24 | BM_RTC_PERSISTENT0_ALARM_EN |
                                 BM_RTC_PERSISTENT0_ALARM_WAKE_EN)) return false;
    return (HW_RTC_STAT_RD() & BUSY) == sec_stale && !(HW_RTC_CTRL_RD() & ctrl_block);
}

bool rtc_sync_before_poweroff(bool user)
{
    /* Normally no persistent writes at shutdown. Re-read the master to
     * verify actual retained settings; don't rely on local P0 echoes. */
    /* A stale read can be retried without resetting the live ms counter.
     * refresh() still rejects NEW, reset/gate and suppressed transfers.
     * Keep the second independent readback below before authorizing cut. */
    /* A user-initiated barrier can wait a bounded time for its own copy.
     * The emergency brownout path keeps its short original copy deadline. */
    uint32_t budget = user ? RTC_WRITE_US : RTC_COPY_US;
    if (!ready(RTC_WRITE_US) &&
        (!user || (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS) || !refresh_for(budget))) return false;
    uint32_t sec = HW_RTC_SECONDS_RD();
    if (!refresh_for(budget) || (sec && HW_RTC_SECONDS_RD() - sec > 1U)) return false;
    if (state >= TESTING &&
        (HW_RTC_PERSISTENT0_RD() & (SRC | X32 | RATE)) != (SRC | X32)) return false;
    if (HW_RTC_PERSISTENT0_RD() & (WAKE | X24)) {
        HW_RTC_PERSISTENT0_CLR(WAKE | X24);
        if (!refresh_for(budget)) return false;
    }
    return !(HW_RTC_PERSISTENT0_RD() & (WAKE | X24));
}

/* STAT.NEW/STALE assign bit 7 of each field to SECONDS. A pending
 * alarm or other persistent register does not invalidate the seconds
 * shadow. This predicate never authorizes a write or a power cut. */
bool rtc_seconds_available(void)
{
    const uint32_t mask = (0x80U << BP_RTC_STAT_NEW_REGS) |
                          (0x80U << BP_RTC_STAT_STALE_REGS);
    return !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG))
        && !(HW_RTC_STAT_RD() & mask);
}

uint32_t rtc_get_seconds(void)
{
    if (!rtc_seconds_available()) {
        if (state == FAILED || state == LATE_COPY) return UINT32_MAX;
        (void)ready(RTC_COPY_US);
        if (!rtc_seconds_available()) return UINT32_MAX;
    }
    return HW_RTC_SECONDS_RD();
}

void rtc_set_seconds(uint32_t s)
{
    if (!ready(RTC_WRITE_US) || (HW_RTC_CTRL_RD() & BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) return;
    /* Publish the probe base before the write; a higher-priority main
     * task may sample it while the analog transaction completes. */
    probe_us = portBoardGetTime_us();
    probe_sec = s;
    HW_RTC_SECONDS_WR(s);
    (void)refresh_for(RTC_COPY_US);
}

uint32_t rtc_get_milliseconds(void)
{
    /* Not a persistent shadow. NEW/STALE cannot make this clock change
     * epochs in the middle of a display/NAND timeout. */
    if (!(HW_RTC_CTRL_RD() & OFF)) return HW_RTC_MILLISECONDS_RD();
    return portBoardGetTime_us() / 1000U;
}

/* Read-only fast SWI. No waits, writes or clock changes here. */
uint32_t rtc_diag(void)
{
    uint32_t stat = HW_RTC_STAT_RD();
    uint32_t result = stat & (BM_RTC_STAT_XTAL32768_PRESENT | BM_RTC_STAT_XTAL32000_PRESENT);
    if ((HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) || (stat & BUSY) ||
        state == LATE_COPY || state == SETTLING || state == TESTING) return result | LL_RTC_BUSY;
    return result | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0) | (state == RUNNING ? 0U : LL_RTC_ERROR);
}
