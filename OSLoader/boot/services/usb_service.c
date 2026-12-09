#include "services.h"
#include "tusb.h"

void vTaskTinyUSB(void *pvParameters)
{
    (void)pvParameters;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_LLAPI_READY | EVT_FTL_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  portMAX_DELAY);
    }

    tusb_init();

    for (;;) {
        tud_task();
    }
}
