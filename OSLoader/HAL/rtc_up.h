#pragma once
#include <stdint.h>

void rtc_init(void);
void portRTC_init(void);
void rtc_sync_before_poweroff(void);
uint32_t rtc_get_seconds(void);
void rtc_set_seconds(uint32_t s);



