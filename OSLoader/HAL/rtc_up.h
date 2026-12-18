#pragma once
#include <stdbool.h>
#include <stdint.h>

void rtc_after_panel(void);
void rtc_check_seconds(void);

void rtc_begin_refresh(void);
void rtc_init(void);
void portRTC_init(void);
bool rtc_sync_before_poweroff(bool user);
bool rtc_cut_ready(void);
bool rtc_clockless_ready(void);
void rtc_boot_sample(void);
extern uint32_t rtc_boot_diag;
extern uint32_t rtc_early_stat;
bool rtc_seconds_available(void);
uint32_t rtc_get_seconds(void);
void rtc_set_seconds(uint32_t s);
uint32_t rtc_get_milliseconds(void);
uint32_t rtc_get_persistent0(void);
uint32_t rtc_diag(void);



