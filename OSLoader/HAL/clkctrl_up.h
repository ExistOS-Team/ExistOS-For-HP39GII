#ifndef __CLKCTRL_UP_H__
#define __CLKCTRL_UP_H__

#include <stdint.h>
#include <stdbool.h>



void portCLKCtrlInit(void);


void CLKCtrlInit(void);
bool clkctrl_is_slowdown_enabled(void);

#endif
