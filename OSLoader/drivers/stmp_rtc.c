#include <stdbool.h>
#include <stdint.h>

#include "board_up.h"
#include "regsrtc.h"
#include "rtc_up.h"

/* Poll the digital and analog sides in one snapshot. A timed-out update
 * must not be followed by another write to the shadow registers. */
#define RTC_SYNC_TIMEOUT_US  (50000U)
#define RTC_XTAL32_SETTLE_US (250000U)
#define RTC_BUSY_MASK (BM_RTC_STAT_NEW_REGS | BM_RTC_STAT_STALE_REGS)

static bool rtc_wait(uint32_t mask)
{
    if (HW_RTC_CTRL_RD() & (BM_RTC_CTRL_SFTRST | BM_RTC_CTRL_CLKGATE)) return false;
    uint32_t start = portBoardGetTime_us();
    while ((HW_RTC_STAT_RD() & mask) != 0U) {
        if ((uint32_t)(portBoardGetTime_us() - start) >= RTC_SYNC_TIMEOUT_US) {
            return false;
        }
    }
    return true;
}

void portRTC_init(void)
{
    if (!rtc_wait(RTC_BUSY_MASK)) {
        /* Retry a stuck read only. Do not force an update over a pending
         * write or if the board failed to release reset / clock gate. */
        if ((HW_RTC_CTRL_RD() & (BM_RTC_CTRL_SFTRST | BM_RTC_CTRL_CLKGATE)) ||
            (HW_RTC_STAT_RD() & BM_RTC_STAT_NEW_REGS)) return;
        if (HW_RTC_STAT_RD() & BM_RTC_STAT_STALE_REGS)
            HW_RTC_CTRL_SET(BM_RTC_CTRL_FORCE_UPDATE);
        if (!rtc_wait(RTC_BUSY_MASK)) return;
    }

    const uint32_t p0 = HW_RTC_PERSISTENT0_RD();
    uint32_t clear = p0 & BM_RTC_PERSISTENT0_AUTO_RESTART;
    if (HW_RTC_STAT_RD() & BM_RTC_STAT_XTAL32768_PRESENT) {
        /* Leave the old source powered until the replacement is selected.
         * Boards not reporting a 32 kHz crystal keep all oscillator bits. */
        if (p0 & BM_RTC_PERSISTENT0_XTAL32_FREQ) {
            HW_RTC_PERSISTENT0_CLR(BM_RTC_PERSISTENT0_XTAL32_FREQ);
            if (!rtc_wait(RTC_BUSY_MASK)) return;
        }
        if (!(p0 & BM_RTC_PERSISTENT0_XTAL32KHZ_PWRUP)) {
            HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_XTAL32KHZ_PWRUP);
            if (!rtc_wait(RTC_BUSY_MASK)) return;
            /* Cold 32.768 kHz quartz startup settling (skipped on warm reboot/wake
             * where XTAL32KHZ_PWRUP is already 1). */
            uint32_t t0 = portBoardGetTime_us();
            while ((uint32_t)(portBoardGetTime_us() - t0) < RTC_XTAL32_SETTLE_US) {
                ;
            }
        }
        if (!(p0 & BM_RTC_PERSISTENT0_CLOCKSOURCE)) {
            HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_CLOCKSOURCE);
            if (!rtc_wait(RTC_BUSY_MASK)) return;
        }
        clear |= p0 & BM_RTC_PERSISTENT0_XTAL24MHZ_PWRUP;
    }
    if (clear) {
        HW_RTC_PERSISTENT0_CLR(clear);
        if (!rtc_wait(RTC_BUSY_MASK)) return;
    }
    if (!(p0 & BM_RTC_PERSISTENT0_DISABLE_PSWITCH)) {
        HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_DISABLE_PSWITCH);
        (void)rtc_wait(RTC_BUSY_MASK);
    }
}

void rtc_sync_before_poweroff(void)
{
    if (!rtc_wait(RTC_BUSY_MASK)) return;
    if (HW_RTC_PERSISTENT0_RD() & BM_RTC_PERSISTENT0_AUTO_RESTART) {
        HW_RTC_PERSISTENT0_CLR(BM_RTC_PERSISTENT0_AUTO_RESTART);
        (void)rtc_wait(RTC_BUSY_MASK);
    }
}

uint32_t rtc_get_seconds(void)
{
    (void)rtc_wait(BM_RTC_STAT_STALE_REGS);
    return HW_RTC_SECONDS_RD();
}

void rtc_set_seconds(uint32_t s)
{
    if (!rtc_wait(RTC_BUSY_MASK)) return;
    HW_RTC_SECONDS_WR(s);
    (void)rtc_wait(RTC_BUSY_MASK);
}
