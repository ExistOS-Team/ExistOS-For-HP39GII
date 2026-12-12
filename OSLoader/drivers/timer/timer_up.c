#include "FreeRTOS.h"
#include "task.h"

#include "timer_up.h"
#include "interrupt_up.h"

#define LF_TimerFreq    (configTICK_RATE_HZ)

int LFTimer = -1;

bool up_TimerSetup(void)
{
    portTimerInit();

    LFTimer = portGetTimer();
    if (LFTimer < 0) {
        return false;
    }

    if (!portSetTimerPeriod(LFTimer, 1000000U / (unsigned int)(LF_TimerFreq))) {
        return false;
    }

    if (!portEnableTimerIRQ(LFTimer, true)) {
        return false;
    }

    if (!portEnableTimer(LFTimer, true)) {
        return false;
    }

    return true;
}

void up_TimerTick(void)
{
    if (xTaskIncrementTick() != pdFALSE) {
        vTaskSwitchContext();
    }
}
