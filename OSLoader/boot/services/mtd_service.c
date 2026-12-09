#include "services.h"
#include "mtd_up.h"

void vMTDSvc(void *pvParameters)
{
    (void)pvParameters;

    MTD_DeviceInit();

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_MTD_READY);
    }

    for (;;) {
        MTD_Task();
    }
}
