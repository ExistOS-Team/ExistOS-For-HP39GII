#include <stdbool.h>
#include <stdint.h>

#include "board_up.h"
#include "regsrtc.h"
#include "regspower.h"
#include "rtc_up.h"
#include "llapi_code.h"

/* STMP3770 v1.04 §19.3: reset/power-on already requests a master-to-shadow
 * copy. NEW and STALE are per register; FORCE_UPDATE reloads all eight. */
#define SRC    BM_RTC_PERSISTENT0_CLOCKSOURCE
#define X24    BM_RTC_PERSISTENT0_XTAL24MHZ_PWRUP
#define X32    BM_RTC_PERSISTENT0_XTAL32KHZ_PWRUP
#define RATE   BM_RTC_PERSISTENT0_XTAL32_FREQ
#define WAKE   (BM_RTC_PERSISTENT0_DISABLE_PSWITCH | BM_RTC_PERSISTENT0_AUTO_RESTART)
#define OFFPOL (WAKE | X24 | BM_RTC_PERSISTENT0_ALARM_EN | BM_RTC_PERSISTENT0_ALARM_WAKE_EN | BM_RTC_PERSISTENT0_ALARM_WAKE)
#define CONFIG (OFFPOL | RATE | BM_RTC_PERSISTENT0_LOWERBIAS)
#define OFF    (BM_RTC_CTRL_SFTRST | BM_RTC_CTRL_CLKGATE)
#define BLOCKED (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)
#define NEW    BM_RTC_STAT_NEW_REGS
#define P0_NEW (1U << BP_RTC_STAT_NEW_REGS)
#define P0_STALE (1U << BP_RTC_STAT_STALE_REGS)
#define P0_BUSY (P0_NEW | P0_STALE)
#define SEC_BUSY ((0x80U << BP_RTC_STAT_NEW_REGS) | (0x80U << BP_RTC_STAT_STALE_REGS))
#define BUSY   (NEW | BM_RTC_STAT_STALE_REGS)
#define RAM    __attribute__((section(".rtc_boot_bss")))
#define COPY_US 10000U
#define COMMIT_US 300000U
#define MUX_US 700000U
#define SETTLE_US 260000U

uint32_t rtc_boot_diag RAM;
static volatile uint32_t probe_sec RAM;
static volatile uint32_t probe_us RAM;
static uint32_t phase_start RAM;
enum { STARTING, TESTING, RUNNING, FAILED };
enum { BOOT_IDLE, INITIAL, READBACK, CONFIGURED, ENABLED, OSCILLATING, MUXED, VERIFIED, SECONDS };
static volatile uint8_t state RAM;
static uint8_t boot_phase RAM;
static uint8_t phase_checks RAM;
static uint8_t probe_checks RAM;
static volatile bool rtc_owned RAM;

static bool readable(uint32_t mask)
{
    return !(HW_RTC_CTRL_RD() & BLOCKED) && !(HW_RTC_STAT_RD() & mask);
}

static bool claim_rtc(void)
{
    uint32_t irq = board_disable_irqs();
    bool ok = !rtc_owned;
    rtc_owned = true;
    board_restore_irqs(irq);
    return ok;
}

void rtc_boot_sample(void)
{
    uint32_t power = HW_POWER_STS_RD();
    rtc_boot_diag = (((power >> BP_POWER_STS_VDDD_BO) & 7U) |
                     ((power & BM_POWER_STS_BATT_BO) ? 8U : 0U)) << LL_RTC_PRE_BO_SHIFT;
    uint32_t usb = ((power & BM_POWER_STS_VBUSVALID) ? 1U : 0U) |
                   ((power & BM_POWER_STS_VBUSVALID_STATUS) ? 2U : 0U) |
                   ((power & BM_POWER_STS_VDD5V_GT_VDDIO) ? 4U : 0U);
    rtc_boot_diag |= (usb << LL_RTC_PRE_USB_SHIFT) |
                     (((power & BM_POWER_STS_PSWITCH) >> BP_POWER_STS_PSWITCH) << LL_RTC_PRE_PSW_SHIFT);

    /* Never reset the already-running analog block. The early evidence is
     * optional, not a permission to write. */
    if (HW_RTC_CTRL_RD() & OFF) portBoardRTCInit();
    if (!readable(P0_BUSY | SEC_BUSY)) return;
    rtc_boot_diag |= LL_RTC_PRE_VALID | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0);
    if (HW_RTC_SECONDS_RD() == 0U) rtc_boot_diag |= LL_RTC_PRE_ZERO;
}

static void phase(uint8_t next)
{
    boot_phase = next;
    phase_start = portBoardGetTime_us();
    phase_checks = 0;
}

static bool elapsed(uint32_t us, unsigned checks)
{
    return portBoardGetTime_us() - phase_start >= us || phase_checks >= checks;
}

/* Configuration proceeds in background. Each service call performs at most
 * one analog transaction. No display, FTL, key or scheduler boot barrier.
 * MainThread's 100-ms visits also bound failed phases if DIGCTL stalls. */
static void rtc_boot_progress(void)
{
    if (boot_phase == BOOT_IDLE) return;
    uint32_t irq = board_disable_irqs();
    if (rtc_owned) goto out;
    if (HW_RTC_CTRL_RD() & BLOCKED) goto failed;

    uint32_t stat = HW_RTC_STAT_RD();
    if (stat & P0_BUSY) {
        /* Auto-copy normally completes during board initialization. A single
         * refresh is a recovery attempt for an unusually stale P0 only. */
        if (boot_phase == INITIAL && (stat & P0_STALE) && !(stat & NEW) &&
            elapsed(COPY_US, 1U)) {
            HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
            phase(READBACK);
        } else if ((boot_phase == MUXED || boot_phase == VERIFIED) ?
                   elapsed(MUX_US, 8U) : elapsed(COMMIT_US, 4U)) {
            goto failed;
        }
        goto out;
    }

    uint32_t p = HW_RTC_PERSISTENT0_RD();
    switch (boot_phase) {
    case INITIAL:
    case READBACK: {
        if ((rtc_boot_diag & LL_RTC_PRE_VALID) &&
            (((rtc_boot_diag ^ p) & (SRC | X24 | X32 | RATE)) ||
             (!(stat & SEC_BUSY) &&
              ((HW_RTC_SECONDS_RD() == 0U) != ((rtc_boot_diag & LL_RTC_PRE_ZERO) != 0U)))))
            rtc_boot_diag |= LL_RTC_PRE_CHANGED;
        uint32_t clear = CONFIG;
        if ((p & (SRC | X32 | RATE)) != (SRC | X32)) {
            rtc_boot_diag |= LL_RTC_PRE_COLD;
            clear |= SRC;
        }
        if (p & clear) {
            HW_RTC_PERSISTENT0_CLR(p & clear);
            phase(CONFIGURED);
            break;
        }
        /* fall through */
    }
    case CONFIGURED:
        if (p & CONFIG) goto failed;
        if (!(p & X32)) {
            HW_RTC_PERSISTENT0_SET(X32);
            phase(ENABLED);
            break;
        }
        if (rtc_boot_diag & LL_RTC_PRE_COLD) {
            /* Even if previously powered, give a cold/reconfigured oscillator
             * settling time before muxing. Do not wait on the LCD. */
            phase(OSCILLATING);
            break;
        }
        goto seconds;
    case ENABLED:
        if (!(p & X32)) goto failed;
        phase(OSCILLATING); /* settling starts after the analog commit */
        break;
    case OSCILLATING:
        if (!(p & X32) || p & (CONFIG | SRC)) goto failed;
        /* DIGCTL is primary. Four actual MainThread visits (not display
         * events) give a conservative independent 300+ ms fallback. */
        if (!elapsed(SETTLE_US, 4U)) break;
        HW_RTC_PERSISTENT0_SET(SRC);
        phase(MUXED);
        break;
    case MUXED:
        /* After a changed clock source a single master readback can detect
         * a rejected/stuck analog write; never overwrite a pending NEW. */
        if (stat & NEW) {
            if (elapsed(COMMIT_US, 4U)) goto failed;
            break;
        }
        HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
        phase(VERIFIED);
        break;
    case VERIFIED:
    case SECONDS:
    seconds:
        if ((p & (CONFIG | SRC | X32)) != (SRC | X32)) goto failed;
        if (stat & SEC_BUSY) {
            if (boot_phase != SECONDS) phase(SECONDS);
            else if (elapsed(COMMIT_US, 4U)) goto failed;
            break;
        }
        probe_sec = HW_RTC_SECONDS_RD();
        probe_us = portBoardGetTime_us();
        probe_checks = 0;
        boot_phase = BOOT_IDLE;
        state = TESTING;
        break;
    default:
    failed:
        state = FAILED;
        boot_phase = BOOT_IDLE;
        break;
    }
out:
    board_restore_irqs(irq);
}

void rtc_begin_refresh(void)
{
    if (state != STARTING || boot_phase != BOOT_IDLE) return;
    phase(INITIAL);
    rtc_boot_progress();
}

void portRTC_init(void)
{
    if (state == STARTING && boot_phase == BOOT_IDLE) rtc_begin_refresh();
    else rtc_boot_progress();
}

/* Called by the display service for backwards-compatible entry points;
 * not a dependency of the oscillator or RTC. */
void rtc_after_panel(void)
{
    rtc_boot_progress();
}

void rtc_check_seconds(void)
{
    if (boot_phase != BOOT_IDLE) {
        if (phase_checks != UINT8_MAX) ++phase_checks;
        rtc_boot_progress();
        return;
    }
    if (state != TESTING) return;
    uint32_t elapsed_us = portBoardGetTime_us() - probe_us;
    if (probe_checks != UINT8_MAX) ++probe_checks;
    if (elapsed_us < 2200000U && probe_checks < 24U) return;

    uint32_t irq = board_disable_irqs();
    if (rtc_owned) goto out;
    bool expired = elapsed_us >= 4000000U || probe_checks >= 42U;
    if (!readable(P0_BUSY | SEC_BUSY)) {
        if (expired) state = FAILED;
        goto out;
    }

    uint32_t delta = HW_RTC_SECONDS_RD() - probe_sec;
    uint32_t p = HW_RTC_PERSISTENT0_RD();
    if ((p & (CONFIG | SRC | X32)) != (SRC | X32)) {
        rtc_boot_diag |= LL_RTC_PRE_CHANGED;
        state = FAILED;
    } else if (delta >= 2U && elapsed_us >= 2200000U &&
               delta <= elapsed_us / 1000000U + 1U) {
        state = RUNNING;
    } else if (expired || (delta > 1U && elapsed_us >= 2200000U)) {
        state = FAILED;
        /* Only a measured four-second freeze justifies falling back to
         * the 24 MHz clock while awake. Loss of DIGCTL alone does not prove
         * a healthy 32k stopped; preserve the normal standby source then. */
        if (!delta && elapsed_us >= 4000000U) HW_RTC_PERSISTENT0_CLR(SRC);
    }
out:
    board_restore_irqs(irq);
}

/* RTC transactions are optional: if the independent timebase stops,
 * abandon the transaction rapidly rather than burn a CPU polling budget.
 * 512 repeated MMIO polls exceed 1us even at the 480 MHz PLL ceiling. */
static bool transaction_expired(uint32_t start, uint32_t budget,
                                uint32_t *last, unsigned *same)
{
    uint32_t now = portBoardGetTime_us();
    if (now - start >= budget) return true;
    if (now != *last) {
        *last = now;
        *same = 0;
    }
    return ++*same >= 512U;
}

/* Shut down unused watchdog/alarm controls, then remove only observed unsafe
 * P0 wake/power policy. A single bounded opportunity to complete an in-flight
 * P0 transaction or to recover stale P0; no clock probe or readback follows
 * a completed write. PWD never depends on RTC readiness or success. */
void rtc_prepare_poweroff(bool user)
{
    const uint32_t irq_controls = BM_RTC_CTRL_WATCHDOGEN | BM_RTC_CTRL_ALARM_IRQ_EN |
                                  BM_RTC_CTRL_ALARM_IRQ | BM_RTC_CTRL_ONEMSEC_IRQ_EN |
                                  BM_RTC_CTRL_ONEMSEC_IRQ;
    if (!claim_rtc()) return;
    uint32_t ctrl = HW_RTC_CTRL_RD();
    if (ctrl & OFF) goto out;
    if (ctrl & irq_controls) HW_RTC_CTRL_CLR(ctrl & irq_controls);
    if (ctrl & BM_RTC_CTRL_SUPPRESS_COPY2ANALOG) goto out;

    /* A healthy or failed clock with safe P0 has exactly the same zero-wait
     * path; NEW/STALE of an unrelated register does not invalidate P0. */
    if (!(HW_RTC_STAT_RD() & P0_BUSY) && !(HW_RTC_PERSISTENT0_RD() & OFFPOL)) goto out;

    uint32_t start = portBoardGetTime_us();
    uint32_t budget = user ? 100000U : COPY_US;
    bool refreshed = false, written = false;
    uint32_t last = start;
    unsigned same = 0;
    for (unsigned polls = 2000000U; polls; --polls) {
        if (transaction_expired(start, budget, &last, &same) || HW_RTC_CTRL_RD() & BLOCKED) break;
        uint32_t stat = HW_RTC_STAT_RD();
        if (stat & P0_NEW) continue;
        if (written) break; /* copy controller has accepted the write */
        if (stat & P0_STALE) {
            if (!refreshed && !(stat & NEW)) {
                HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
                refreshed = true;
            }
        } else {
            uint32_t clear = HW_RTC_PERSISTENT0_RD() & OFFPOL;
            if (!clear) break;
            HW_RTC_PERSISTENT0_CLR(clear);
            written = true;
        }
    }
out:
    rtc_owned = false;
}

uint32_t rtc_get_seconds(void)
{
    if (state == STARTING && (rtc_boot_diag & LL_RTC_PRE_COLD)) return UINT32_MAX;
    return state != FAILED && readable(SEC_BUSY) ? HW_RTC_SECONDS_RD() : UINT32_MAX;
}

/* An explicit clock edit may wait for its own write to commit. It cannot
 * hold the boot path, block IRQs or require an unrelated register to be idle.
 * The caller's software clock remains available if the device rejects it. */
void rtc_set_seconds(uint32_t s)
{
    if (!claim_rtc()) return;
    uint32_t start = portBoardGetTime_us();
    bool written = false, refreshed = false;
    uint32_t last = start;
    unsigned same = 0;
    for (unsigned polls = 4000000U; polls; --polls) {
        if (transaction_expired(start, COMMIT_US, &last, &same) || HW_RTC_CTRL_RD() & BLOCKED) break;
        uint32_t stat = HW_RTC_STAT_RD();
        if (stat & SEC_BUSY) continue;
        if (written) {
            /* User-requested epoch edit alone deserves a master readback.
             * Other pending writes remain independent and must not be lost. */
            if (refreshed || (stat & NEW)) break;
            HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
            refreshed = true;
            continue;
        }
        probe_us = portBoardGetTime_us();
        probe_sec = s;
        probe_checks = 0;
        HW_RTC_SECONDS_WR(s);
        written = true;
    }
    rtc_owned = false;
}

/* Read-only fast SWI; neither health nor diagnostics authorize PWD. */
uint32_t rtc_diag(void)
{
    uint32_t stat = HW_RTC_STAT_RD();
    uint32_t result = stat & (BM_RTC_STAT_XTAL32768_PRESENT | BM_RTC_STAT_XTAL32000_PRESENT);
    if ((HW_RTC_CTRL_RD() & BLOCKED) || (stat & P0_BUSY) ||
        boot_phase != BOOT_IDLE || state == TESTING) return result | LL_RTC_BUSY;
    return result | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0) | (state == RUNNING ? 0U : LL_RTC_ERROR);
}
