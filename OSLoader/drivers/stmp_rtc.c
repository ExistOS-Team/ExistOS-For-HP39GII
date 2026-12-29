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
#define OFFPOL (WAKE | X24 | BM_RTC_PERSISTENT0_ALARM_EN | BM_RTC_PERSISTENT0_ALARM_WAKE_EN | BM_RTC_PERSISTENT0_ALARM_WAKE)
#define OFF    (BM_RTC_CTRL_SFTRST | BM_RTC_CTRL_CLKGATE)
#define BUSY   (BM_RTC_STAT_NEW_REGS | BM_RTC_STAT_STALE_REGS)
#define RAM    __attribute__((section(".rtc_boot_bss")))

uint32_t rtc_boot_diag RAM;
static volatile uint32_t probe_sec RAM;
static volatile uint32_t probe_us RAM;
static uint32_t boot_deadline RAM;
static uint32_t boot_clear RAM;
enum { STARTING, TESTING, RUNNING, FAILED };
/* Each transaction may finish while LCD/FTL/System initialize. A late
 * completion never authorizes a following write without checking status. */
enum { BOOT_IDLE, WAIT_IDLE, WAIT_COPY, WAIT_CLEAR, WAIT_X32, WAIT_PANEL,
       WAIT_MUX, WAIT_VERIFY };
static volatile uint8_t state RAM;
static uint8_t boot_phase RAM;
static bool refreshing RAM;
static bool panel_ready RAM;
static volatile bool rtc_owned RAM;

static void boot_wait(uint8_t phase, uint32_t budget)
{
    boot_phase = phase;
    boot_deadline = portBoardGetTime_us() + budget;
}

static bool boot_expired(void)
{
    return (int32_t)(portBoardGetTime_us() - boot_deadline) >= 0;
}

static bool wait_stat(uint32_t timeout, uint32_t mask)
{
    if (HW_RTC_CTRL_RD() & OFF) return false;
    uint32_t start = portBoardGetTime_us();
    uint32_t polls = 4000000U; /* independent escape if DIGCTL also stalls */
    while (HW_RTC_STAT_RD() & mask) {
        if (--polls == 0U || portBoardGetTime_us() - start >= timeout) return false;
    }
    return true;
}

static __attribute__((noinline)) bool ready(uint32_t timeout)
{
    return wait_stat(timeout, BUSY);
}

void rtc_boot_sample(void)
{
    uint32_t power = HW_POWER_STS_RD();
    rtc_boot_diag = (((power >> BP_POWER_STS_VDDD_BO) & 7U) |
                     ((power & BM_POWER_STS_BATT_BO) ? 8U : 0U)) << LL_RTC_PRE_BO_SHIFT;
    /* R15-style passive evidence only. Do not touch persistent markers,
     * suppress a short ON press, or infer that a high level was the cause. */
    uint32_t usb = ((power & BM_POWER_STS_VBUSVALID) ? 1U : 0U) |
                   ((power & BM_POWER_STS_VBUSVALID_STATUS) ? 2U : 0U) |
                   ((power & BM_POWER_STS_VDD5V_GT_VDDIO) ? 4U : 0U);
    rtc_boot_diag |= (usb << LL_RTC_PRE_USB_SHIFT) |
                     (((power & BM_POWER_STS_PSWITCH) >> BP_POWER_STS_PSWITCH) << LL_RTC_PRE_PSW_SHIFT);
    /* Before power/PLL changes, never force a copy or touch a persistent bit. */
    if (HW_RTC_CTRL_RD() & OFF) portBoardRTCInit();
    if (HW_RTC_CTRL_RD() & OFF) return;
    /* PRE is optional. Never serialize power, LCD or NAND startup on it. */
    if (HW_RTC_STAT_RD() & BUSY) return;
    rtc_boot_diag |= LL_RTC_PRE_VALID | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0);
    if (HW_RTC_SECONDS_RD() == 0U) rtc_boot_diag |= LL_RTC_PRE_ZERO;
}

/* Ask the master, not the shadow we just wrote. FORCE_UPDATE reloads
 * all eight shadows, so never issue it with a pending write. */
static bool refresh_copy(void)
{
    if (!ready(RTC_COPY_US) && (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS) &&
        !ready(RTC_WRITE_US)) return false;
    if ((HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) ||
        (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS)) return false;
    HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
    return ready(RTC_COPY_US);
}

/* Recheck after power and clock setup even when the early copy was busy. */
void rtc_begin_refresh(void)
{
    refreshing = rtc_cut_ready();
    if (refreshing) HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
}

/* The 24 MHz oscillator is always on while awake. Do not block the
 * scheduler, panel-ready event or System handoff on analog transactions.
 * Writes keep the old order and are individually gated by CTRL/STAT. */
static void rtc_boot_progress(void)
{
    if (boot_phase == BOOT_IDLE) return;

    /* Keep one status-check / register-write sequence atomic with respect
     * to a concurrent Set Clock or power chord, without polling here. */
    uint32_t irq = board_disable_irqs();
    if (rtc_owned) goto out;
    if (!rtc_cut_ready()) {
        if (boot_phase == WAIT_IDLE) {
            /* Old boot may force a single read-only master copy after
             * a 10 ms stale-only wait, never with NEW or the gate set. */
            if ((int32_t)(portBoardGetTime_us() -
                          (boot_deadline - (RTC_WRITE_US - RTC_COPY_US))) >= 0 &&
                !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) &&
                !(HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS))
                goto force;
        }
        if (boot_expired()) goto failed;
        goto out;
    }

    uint32_t p = HW_RTC_PERSISTENT0_RD();
    switch (boot_phase) {
    case WAIT_IDLE:
    force:
        HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
        boot_wait(WAIT_COPY, RTC_START_US);
        break;
    case WAIT_COPY:
        if ((rtc_boot_diag & LL_RTC_PRE_VALID) &&
            (((rtc_boot_diag ^ p) & (SRC | X24 | X32 | RATE)) ||
             ((HW_RTC_SECONDS_RD() == 0U) != ((rtc_boot_diag & LL_RTC_PRE_ZERO) != 0U))))
            rtc_boot_diag |= LL_RTC_PRE_CHANGED;

        boot_clear = OFFPOL | RATE | BM_RTC_PERSISTENT0_LOWERBIAS;
        if ((p & (SRC | X32)) != (SRC | X32)) {
            rtc_boot_diag |= LL_RTC_PRE_COLD;
            boot_clear |= SRC;
        }
        if (p & boot_clear) {
            HW_RTC_PERSISTENT0_CLR(boot_clear);
            boot_wait(WAIT_CLEAR, RTC_WRITE_US);
            break;
        }
        /* fall through */
    case WAIT_CLEAR:
        if (p & boot_clear) goto failed;
        if (!(p & X32)) {
            HW_RTC_PERSISTENT0_SET(X32);
            boot_wait(WAIT_X32, RTC_WRITE_US);
            break;
        }
        boot_wait(WAIT_PANEL, 0U);
        goto panel;
    case WAIT_X32:
        /* LCD settling may already have finished when X32 arrives.
         * Still give a new oscillator the normal 260 ms head start. */
        boot_wait(WAIT_PANEL, 260000U);
        break;
    case WAIT_PANEL:
        if (!boot_expired()) break;
    panel:
        if (!panel_ready) break;
        if (!(p & X32)) goto failed;
        if (rtc_boot_diag & LL_RTC_PRE_COLD) {
            HW_RTC_PERSISTENT0_SET(SRC);
            boot_wait(WAIT_MUX, RTC_START_US);
            break;
        }
        goto check_source;
    case WAIT_MUX:
        HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
        boot_wait(WAIT_VERIFY, RTC_COPY_US);
        break;
    case WAIT_VERIFY:
check_source:
        if ((p & (SRC | X32 | RATE | X24 | WAKE | BM_RTC_PERSISTENT0_LOWERBIAS)) !=
            (SRC | X32)) goto failed;
        probe_sec = HW_RTC_SECONDS_RD();
        probe_us = portBoardGetTime_us();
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

void portRTC_init(void)
{
    state = STARTING;
    panel_ready = false;
    /* The early refresh is already overlapped with board setup; if
     * it is still busy, let panel/FTL proceed instead of spinning. */
    boot_wait(refreshing ? WAIT_COPY : WAIT_IDLE, refreshing ? RTC_START_US : RTC_WRITE_US);
    refreshing = false;
    rtc_boot_progress();
}

void rtc_after_panel(void)
{
    panel_ready = true;
    rtc_boot_progress();
}

/* The 1 Hz counter, not the 24 MHz millisecond clock, proves retention.
 * This uses the existing Main Thread and neither spins nor adds a timer. */
void rtc_check_seconds(void)
{
    if (boot_phase != BOOT_IDLE) {
        rtc_boot_progress();
        return;
    }
    if (state != TESTING) return;
    uint32_t elapsed = portBoardGetTime_us() - probe_us;
    if (elapsed < 2200000U) return;
    if (!rtc_cut_ready()) {
        if (elapsed >= 4000000U && !rtc_owned) state = FAILED;
        return;
    }
    uint32_t delta = HW_RTC_SECONDS_RD() - probe_sec;
    if (delta == 1U && elapsed < 4000000U) return;
    state = FAILED;
    uint32_t p = HW_RTC_PERSISTENT0_RD();
    if ((p & (SRC | X32 | RATE | X24 | WAKE)) != (SRC | X32)) {
        rtc_boot_diag |= LL_RTC_PRE_CHANGED;
    } else if (delta >= 2U && delta <= elapsed / 1000000U + 1U) {
        state = RUNNING;
    } else if (!delta) {
        uint32_t irq = board_disable_irqs();
        if (rtc_cut_ready()) HW_RTC_PERSISTENT0_CLR(SRC);
        board_restore_irqs(irq);
    }
}

bool rtc_cut_ready(void)
{
    return !rtc_owned && !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) &&
           !(HW_RTC_STAT_RD() & BUSY);
}

/* Runtime setters may sleep/poll in the existing context. Async boot
 * writers and competing manual transactions must stand back. Never hold
 * IRQs off while waiting for the analog clock. */
static bool claim_rtc(void)
{
    uint32_t irq = board_disable_irqs();
    bool ok = !rtc_owned;
    rtc_owned = true;
    board_restore_irqs(irq);
    return ok;
}

/* A stale shadow may hide AUTO_RESTART. Refresh a suspect RTC once,
 * then verify a policy clear against the analog domain and retry once.
 * Never force a copy over NEW, reset the clock, or block PWD on failure. */
void rtc_prepare_poweroff(bool user)
{
    if (!claim_rtc()) return;
    uint32_t ctrl = HW_RTC_CTRL_RD();
    if (!(ctrl & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG))) {
        const uint32_t ctrl_clr = BM_RTC_CTRL_WATCHDOGEN |
                                  BM_RTC_CTRL_ALARM_IRQ_EN |
                                  BM_RTC_CTRL_ALARM_IRQ |
                                  BM_RTC_CTRL_ONEMSEC_IRQ_EN |
                                  BM_RTC_CTRL_ONEMSEC_IRQ;
        if (ctrl & ctrl_clr) HW_RTC_CTRL_CLR(ctrl & ctrl_clr);
        uint32_t stat = HW_RTC_STAT_RD();
        // A failed boot transaction has already exhausted its deadline.
        // Never force a copy over it or wait through the same timeout again.
        if (state == FAILED && (stat & BM_RTC_STAT_NEW_REGS)) {
            rtc_owned = false;
            return;
        }
        uint32_t budget = user ? RTC_WRITE_US : RTC_COPY_US;
        /* A previously armed restart/alarm or a divergent early shadow
         * merits an analog readback even after the oscillator qualified. */
        const bool suspect = (rtc_boot_diag & (OFFPOL | LL_RTC_PRE_CHANGED)) &&
                             !(HW_RTC_PERSISTENT0_RD() & OFFPOL);
        bool ok = (user && (suspect || state == STARTING || state == FAILED || (stat & BUSY)))
                      ? refresh_copy()
                      : (!(stat & BUSY) || ready(budget));
        if (ok) {
            for (unsigned n = 0; n < 2; ++n) {
                if (!(HW_RTC_PERSISTENT0_RD() & OFFPOL)) break;
                HW_RTC_PERSISTENT0_CLR(OFFPOL);
                if (!ready(budget) || !user || !refresh_copy()) break;
            }
        } else if (user && !(HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS)) {
            HW_RTC_PERSISTENT0_CLR(OFFPOL);
            (void)wait_stat(budget, BM_RTC_STAT_NEW_REGS);
        }
    }
    rtc_owned = false;
}

/* STAT.NEW/STALE assign bit 7 of each field to SECONDS. A pending
 * alarm or other persistent register does not invalidate the seconds
 * shadow. This predicate never authorizes a write or a power cut. */
static bool rtc_seconds_available(void)
{
    const uint32_t mask = (0x80U << BP_RTC_STAT_NEW_REGS) |
                          (0x80U << BP_RTC_STAT_STALE_REGS);
    return !(HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG))
        && !(HW_RTC_STAT_RD() & mask);
}

uint32_t rtc_get_seconds(void)
{
    /* The 24 MHz fallback may keep ticking while awake even when the
     * retention test failed. Let System use its monotonic session clock. */
    if (state == STARTING && (rtc_boot_diag & LL_RTC_PRE_COLD)) return UINT32_MAX;
    return state != FAILED && rtc_seconds_available() ? HW_RTC_SECONDS_RD() : UINT32_MAX;
}

void rtc_set_seconds(uint32_t s)
{
    if (!claim_rtc()) return;
    if (ready(RTC_WRITE_US) && !(HW_RTC_CTRL_RD() & BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) {
        /* Publish the probe base before the write; a higher-priority main
         * task may sample it while the analog transaction completes. */
        probe_us = portBoardGetTime_us();
        probe_sec = s;
        HW_RTC_SECONDS_WR(s);
        (void)refresh_copy();
    }
    rtc_owned = false;
}

/* Read-only fast SWI. No waits, writes or clock changes here. */
uint32_t rtc_diag(void)
{
    uint32_t stat = HW_RTC_STAT_RD();
    uint32_t result = stat & (BM_RTC_STAT_XTAL32768_PRESENT | BM_RTC_STAT_XTAL32000_PRESENT);
    if ((HW_RTC_CTRL_RD() & (OFF | BM_RTC_CTRL_SUPPRESS_COPY2ANALOG)) || (stat & BUSY) ||
        boot_phase != BOOT_IDLE || state == TESTING) return result | LL_RTC_BUSY;
    return result | (HW_RTC_PERSISTENT0_RD() & LL_RTC_P0) | (state == RUNNING ? 0U : LL_RTC_ERROR);
}
