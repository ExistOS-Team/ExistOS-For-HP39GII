#include "boot_manager.h"

/*
 * Vector table (_init), reset initialization (_boot), and ARM926EJ-S exception
 * entry stubs are implemented in pure ARM assembly in boot_asm.S.
 */
int boot_get_reboot_count(void)
{
    return bootTimes;
}
