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

bool driverWaitTrueF(bool (*f)(), TickType_t timeout)
{
    if (f == NULL) {
        return true;
    }

    uint32_t start_us = portBoardGetTime_us();
    uint32_t timeout_us = ticks_to_us_clamped(timeout);

    while (((*f)()) == false) {
        if (timeout != portMAX_DELAY) {
            if ((uint32_t)(portBoardGetTime_us() - start_us) >= timeout_us) {
                return true;
            }
        }
        portDelayus(1);
    }
    return false;
}

bool driverWaitFalseF(bool (*f)(), TickType_t timeout)
{
    if (f == NULL) {
        return true;
    }

    uint32_t start_us = portBoardGetTime_us();
    uint32_t timeout_us = ticks_to_us_clamped(timeout);

    while (((*f)()) == true) {
        if (timeout != portMAX_DELAY) {
            if ((uint32_t)(portBoardGetTime_us() - start_us) >= timeout_us) {
                return true;
            }
        }
        portDelayus(1);
    }
    return false;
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
