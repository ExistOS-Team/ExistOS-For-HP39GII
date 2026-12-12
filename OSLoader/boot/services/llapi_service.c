#include "services.h"
#include "llapi.h"

extern TaskHandle_t pSysTask;

void vLLAPISvc(void *pvParameters)
{
    (void)pvParameters;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events, EVT_VM_READY, pdFALSE, pdTRUE, portMAX_DELAY);
    }

    LLAPI_init(pSysTask);

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_LLAPI_READY);
    }

    for (;;) {
        LLAPI_Task();
    }
}
