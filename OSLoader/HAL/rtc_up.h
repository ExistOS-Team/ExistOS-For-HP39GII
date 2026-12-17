#pragma once
#include <stdbool.h>
#include <stdint.h>

void rtc_after_panel(void);
void rtc_check_seconds(void);

void rtc_init(void);
void portRTC_init(void);
bool rtc_sync_before_poweroff(void);
bool rtc_cut_ready(void);
void rtc_boot_sample(void);
extern uint32_t rtc_boot_diag;
uint32_t rtc_get_seconds(void);
void rtc_set_seconds(uint32_t s);
uint32_t rtc_get_milliseconds(void);
uint32_t rtc_get_persistent0(void);
uint32_t rtc_diag(void);



