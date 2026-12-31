#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "clkctrl_up.h"
#include "uart_up.h"
#include "interrupt_up.h"

#include "board_up.h"
#include "mtd_up.h"
#include "display_up.h"
#include "keyboard_up.h"
#include "rtc_up.h"

#include "../debug.h"

static uint32_t ticks_to_ms_clamped(TickType_t ticks)
{
    uint32_t period_ms = (uint32_t)portTICK_PERIOD_MS;
    if (period_ms == 0U) {
        period_ms = 1U;
    }
    if ((uint32_t)ticks > (UINT32_MAX / period_ms)) {
        return UINT32_MAX;
    }
    return (uint32_t)ticks * period_ms;
}

static uint32_t ticks_to_us_clamped(TickType_t ticks)
{
    uint32_t ms = ticks_to_ms_clamped(ticks);
    if (ms > (UINT32_MAX / 1000U)) {
        return UINT32_MAX;
    }
    return ms * 1000U;
}

/* A stuck DIGCTL timer must not make an otherwise bounded peripheral
 * poll wait forever. Count only consecutive polls with no timer progress
 * (a healthy timer advances once per microsecond even at full CPU speed). */
static bool driver_wait(bool (*f)(), TickType_t timeout, bool wanted)
{
    if (!f) return true;
    uint32_t start_us = portBoardGetTime_us();
    uint32_t last = start_us;
    uint32_t timeout_us = ticks_to_us_clamped(timeout);
    unsigned stalled = 100000U;
    while ((*f)() != wanted) {
        uint32_t now = portBoardGetTime_us();
        if (timeout != portMAX_DELAY && now - start_us >= timeout_us) return true;
        if (now != last) {
            last = now;
            stalled = 100000U;
        } else if (--stalled == 0U) {
            return true;
        }
    }
    return false;
}

bool driverWaitTrueF(bool (*f)(), TickType_t timeout)
{
    return driver_wait(f, timeout, true);
}

bool driverWaitFalseF(bool (*f)(), TickType_t timeout)
{
    return driver_wait(f, timeout, false);
}

void boardInit(void)
{
    INFO("portBoardInit\n");

    /* 1. Initialize ICOLL first so SFTRST does not wipe later IRQ enables */
    IRQInit();

    /* 2. Reset and initialize LRADC before power init samples battery voltage */
    portLRADC_init();

    /* 3. Raise VDDD and configure power rails before enabling PLL / boosting clocks */
    portPowerInit();

    /* 4. Enable PLL and configure CPU/HCLK/USB clocks once power rails are stable */
    CLKCtrlInit();

    /* Overlap the master read with peripheral setup, before any RTC writes. */
    rtc_begin_refresh();

    /* 5. Initialize remaining SoC DMA, flash, display, USB PHY, and RTC blocks */
    portBoardInit();

    /* 6. Initialize UART and remaining peripheral interfaces */
    uartInit();

    MTD_InterfaceInit();

    Display_InterfaceInit();

    portKeyboardGPIOInit();

    rtc_init();

#ifdef ENABLE_AUIDIOOUT
    stmp_audio_init();
#endif
}
