#include <stdbool.h>
#include <stdint.h>

#include "regsrtc.h"
#include "rtc_up.h"

#define RTC_SYNC_TIMEOUT_LOOPS  100000U

static bool rtc_wait_new_regs(void)
{
    uint32_t timeout = RTC_SYNC_TIMEOUT_LOOPS;

    while (HW_RTC_STAT.B.NEW_REGS != 0U) {
        if (--timeout == 0U) {
            return false;
        }
    }
    return true;
}

static bool rtc_wait_stale_regs(void)
{
    uint32_t timeout = RTC_SYNC_TIMEOUT_LOOPS;

    while (HW_RTC_STAT.B.STALE_REGS != 0U) {
        if (--timeout == 0U) {
            return false;
        }
    }
    return true;
}

void portRTC_init(void)
{
    if (HW_RTC_STAT.B.XTAL32768_PRESENT != 0U) {
        if (rtc_wait_new_regs()) {
            HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_XTAL32KHZ_PWRUP);
        }
        if (rtc_wait_new_regs()) {
            HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_CLOCKSOURCE);
        }
    }

    if (rtc_wait_new_regs()) {
        HW_RTC_PERSISTENT0_CLR(BM_RTC_PERSISTENT0_AUTO_RESTART);
    }

    if (rtc_wait_new_regs()) {
        HW_RTC_PERSISTENT0_SET(BM_RTC_PERSISTENT0_DISABLE_PSWITCH);
    }

    (void)rtc_wait_new_regs();
}

uint32_t rtc_get_seconds(void)
{
    (void)rtc_wait_stale_regs();
    return HW_RTC_SECONDS_RD();
}

void rtc_set_seconds(uint32_t s)
{
    if (!rtc_wait_new_regs()) {
        return;
    }

    HW_RTC_SECONDS_WR(s);
    (void)rtc_wait_new_regs();
}
