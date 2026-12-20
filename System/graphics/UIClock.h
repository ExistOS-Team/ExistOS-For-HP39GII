#pragma once
#include <stdint.h>

// A display-only time of day. Do not use this as wall time in storage or APIs.
constexpr uint32_t UI_CLOCK_SESSION = 0x80000000U;
constexpr uint32_t UI_CLOCK_DAY = 86400U;
inline uint32_t UIClockMinute(uint32_t shown)
{
    return (shown & UI_CLOCK_SESSION) | ((shown & ~UI_CLOCK_SESSION) / 60U);
}
// Format a top-bar minute consistently in Calc and its workbench cards.
inline int UIClockMinuteText(char (&out)[7], uint32_t minute)
{
    const bool session = minute != UINT32_MAX && (minute & UI_CLOCK_SESSION);
    const int prefix = session ? 1 : 0;
    if (session) out[0] = '~';
    minute &= ~UI_CLOCK_SESSION;
    char *t = out + prefix;
    t[0] = t[1] = t[3] = t[4] = '-';
    t[2] = ':';
    t[5] = '\0';
    if (minute < 1440U) {
        t[0] = char('0' + minute/600U);
        t[1] = char('0' + minute/60U%10U);
        t[3] = char('0' + minute/10U%6U);
        t[4] = char('0' + minute%10U);
    }
    return prefix + 5;
}
uint32_t UIClockSample();
