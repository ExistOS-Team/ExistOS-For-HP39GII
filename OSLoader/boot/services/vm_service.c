#include "services.h"
#include "vmMgr.h"

extern TaskHandle_t pSysTask;
volatile bool g_vm_inited = false;

void vVMMgrSvc(void *pvParameters)
{
    (void)pvParameters;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_FTL_READY | EVT_DISP_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  portMAX_DELAY);
    }

    vmMgr_init();
    g_vm_inited = true;

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_VM_READY);
    }

    for (;;) {
        vmMgr_task();
    }
}
