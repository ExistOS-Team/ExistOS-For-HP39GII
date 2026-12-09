#include "SysConf.h"
#include "timestamp.h"
#include "sys_llapi.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

extern uint8_t _sbss[];
extern uint8_t _ebss[];

extern uint32_t __init_data[];
extern uint32_t __data_start[];
extern uint32_t __data_end[];

extern void (*__preinit_array_start[])(void) __attribute__((weak));
extern void (*__preinit_array_end[])(void) __attribute__((weak));
extern void (*__ctors_start__[])(void) __attribute__((weak));
extern void (*__ctors_end__[])(void) __attribute__((weak));
extern void (*__fini_array_start[])(void) __attribute__((weak));
extern void (*__fini_array_end[])(void) __attribute__((weak));

extern const uint32_t _init[];

bool g_system_in_emulator = false;
uint32_t g_system_symtab_hash = 0;

extern int main(void);

const char __attribute__((section(".sysinfo.data"), used)) system_build_time[] = _TIMEZ_;

void _c_init(void) {
    /* Zero .bss */
    for (uint8_t *p = _sbss; p < _ebss; p++) {
        *p = 0;
    }

    /* Copy initialized .data from vmROM to vmRAM */
    const uint32_t *src = __init_data;
    for (uint32_t *dst = __data_start; dst < __data_end; dst++, src++) {
        *dst = *src;
    }

    /* Read header metadata populated by emulator / sysigner */
    g_system_in_emulator = (_init[2] != 0U);
    g_system_symtab_hash = _init[3];

    /* Run preinit_array and global C++ constructors */
    if (__preinit_array_start != NULL && __preinit_array_end != NULL) {
        for (void (**fn)(void) = __preinit_array_start; fn < __preinit_array_end; fn++) {
            if (*fn != NULL) {
                (*fn)();
            }
        }
    }

    if (__ctors_start__ != NULL && __ctors_end__ != NULL) {
        for (void (**fn)(void) = __ctors_start__; fn < __ctors_end__; fn++) {
            if (*fn != NULL) {
                (*fn)();
            }
        }
    }

    (void)main();

    for (;;) {
        ll_system_idle();
    }
}

void __libc_fini_array(void) {
    if (__fini_array_start == NULL || __fini_array_end == NULL) {
        return;
    }
    size_t count = (size_t)(__fini_array_end - __fini_array_start);
    for (size_t i = count; i > 0; i--) {
        if (__fini_array_start[i - 1] != NULL) {
            __fini_array_start[i - 1]();
        }
    }
}
