#include <stdio.h>
#include "services.h"
#include "FTL_up.h"
#include "task.h"

extern volatile uint32_t g_FTL_status;

void vFTLSvc(void *pvParameters)
{
    (void)pvParameters;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events, EVT_MTD_READY, pdFALSE, pdTRUE, portMAX_DELAY);
    }

    int ret = FTL_init();
    g_FTL_status = (uint32_t)ret;

    if (!FTL_inited()) {
        printf("vFTLSvc: FTL_init failed hard (%d); disabling FTL service\n", ret);
        if (g_boot_events != NULL) {
            /* Still release waiters so USB EDB recovery remains accessible */
            (void)xEventGroupSetBits(g_boot_events, EVT_FTL_READY);
        }
        vTaskSuspend(NULL);
    }

    if (ret != 0) {
        printf("vFTLSvc: FTL_init returned %d (blank or unformatted journal)\n", ret);
    }

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_FTL_READY);
    }

    for (;;) {
        FTL_task();
    }
}
