extern "C" {
#include <stdlib.h>
#include <stdio.h>
#include "crush/CrashLog.h"
#include "sys_llapi.h"
}

/* C++ code calls __cxa_pure_virtual when a pure-virtual method is called. */
extern "C" void __cxa_pure_virtual(void) {
    crash_handler(CRASH_TYPE_UNKNOWN, __FILE__, __LINE__, "Pure-virtual method called");
    ll_enable_irq(false);
    for (;;) {
        ll_system_idle();
    }
}
