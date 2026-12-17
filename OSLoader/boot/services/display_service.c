#include "services.h"
#include "display_up.h"
#include "rtc_up.h"

void vDispSvc(void *pvParameters)
{
    (void)pvParameters;

    DisplayInit();
    rtc_after_panel();
    DisplaySetIndicate(0, 0);

    if (g_boot_events != NULL) {
        (void)xEventGroupSetBits(g_boot_events, EVT_DISP_READY);
    }

    for (;;) {
        DisplayTask();
    }
}
