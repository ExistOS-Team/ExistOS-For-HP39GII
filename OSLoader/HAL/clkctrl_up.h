#ifndef __CLKCTRL_UP_H__
#define __CLKCTRL_UP_H__

#include <stdint.h>
#include <stdbool.h>



void portCLKCtrlInit(void);


void CLKCtrlInit(void);
bool clkctrl_is_slowdown_enabled(void);

void clkctrl_set_boot_floor(uint32_t min_div);
bool clkctrl_set_power_floor(uint32_t min_div);
void clkctrl_set_shutdown_floor(uint32_t min_div);
void clkctrl_set_display_floor(uint32_t min_div);
void clkctrl_set_brownout_floor_isr(uint32_t min_div);
void clkctrl_brownout_throttle_isr(void);
void clkctrl_clear_brownout_floor(void);
uint32_t clkctrl_get_effective_floor(void);

#endif
