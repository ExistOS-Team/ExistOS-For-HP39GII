#include "clkctrl_up.h"

void setCoreFreq(uint32_t freqHz)
{
    (void)freqHz;
}

void CLKCtrlInit(void)
{
    portCLKCtrlInit();
}

