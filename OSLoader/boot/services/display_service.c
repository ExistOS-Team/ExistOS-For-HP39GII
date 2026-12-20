#include "services.h"
#include "board_up.h"
#include "display_up.h"
#include "rtc_up.h"

void vDispSvc(void *pvParameters)
{
    (void)pvParameters;

    DisplayInit();
    rtc_after_panel();
    portDispSetIndicate(0, 0);
    (void)portLRADCConvCh(7, 1);
    portPowerCheckBootDowngrade(portGetBatterVoltage_mv());

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_DISP_READY);
    }

    vTaskPrioritySet(NULL, configMAX_PRIORITIES - 4);

    for (;;) {
        DisplayTask();
    }
}
