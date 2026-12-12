#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <reent.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"

static uint64_t g_entropy_state = 0ULL;
static uint32_t g_entropy_counter = 0U;

static uint64_t splitmix64_step(uint64_t *state) {
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static uint64_t sample_hw_entropy(void) {
    uint32_t us = ll_get_time_us();
    uint32_t rtc = ll_rtc_get_sec();
    uint32_t vbat = ll_get_bat_voltage();
    uint32_t temp = ll_get_core_temp();
    uint32_t cnt = ++g_entropy_counter;

    uint64_t mix = ((uint64_t)us << 32) ^ (uint64_t)rtc;
    mix ^= ((uint64_t)vbat << 16) ^ ((uint64_t)temp << 8) ^ (uint64_t)cnt;
    mix ^= (uint64_t)(uintptr_t)&us;
    return mix;
}

int _getentropy_r(struct _reent *reent, void *buffer, size_t length) {
    if (buffer == NULL) {
        if (reent != NULL) {
            reent->_errno = EFAULT;
        }
        errno = EFAULT;
        return -1;
    }

    if (length > 256U) {
        if (reent != NULL) {
            reent->_errno = EIO;
        }
        errno = EIO;
        return -1;
    }

    unsigned char *buf = (unsigned char *)buffer;
    uint64_t hw = sample_hw_entropy();

    bool locked = (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
    if (locked) {
        taskENTER_CRITICAL();
    }
    g_entropy_state ^= hw;
    if (g_entropy_state == 0ULL) {
        g_entropy_state = 0x243F6A8885A308D3ULL ^ hw;
    }

    size_t i = 0U;
    while (i < length) {
        uint64_t rnd = splitmix64_step(&g_entropy_state);
        for (int b = 0; b < 8 && i < length; b++, i++) {
            buf[i] = (unsigned char)((rnd >> (b * 8)) & 0xFFU);
        }
    }
    if (locked) {
        taskEXIT_CRITICAL();
    }

    return 0;
}

int _getentropy(void *buffer, size_t length) {
    return _getentropy_r(_REENT, buffer, length);
}
