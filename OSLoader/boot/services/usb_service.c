#include "FreeRTOS.h"
#include "task.h"

#include "board_up.h"
#include "services.h"
#include "tusb.h"
#include "device/dcd.h"
#include "device/usbd_pvt.h"

static TaskHandle_t s_usb_task = NULL;
static volatile bool s_usb_active = false;

bool usb_service_is_active(void)
{
    return s_usb_active;
}

/* Stack initialization is not evidence of a host. Keep mounted and
 * suspended connections protected, as well as local storage exports. */
bool usb_host_busy(void)
{
    return tud_connected() || tud_mounted() || msc_busy() ||
           (s_usb_active && usb_maintenance_enabled());
}

static void usb_sleep_until_5v(void *param)
{
    (void)param;
    if (portPowerHas5V()) {
        return;
    }

    s_usb_active = false;
    dcd_int_disable(0);
    dcd_disconnect(0);
    usb_phy_enable(false);

    while (!portPowerHas5V()) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
    }

    dcd_init(0);
    dcd_int_enable(0);
    s_usb_active = true;
}

void usb_service_notify_5v(bool has_5v)
{
    if (has_5v) {
        if (s_usb_task != NULL) {
            xTaskNotifyGive(s_usb_task);
        }
    } else if (s_usb_active) {
        dcd_event_bus_signal(0, DCD_EVENT_UNPLUGGED, false);
        usbd_defer_func(usb_sleep_until_5v, NULL, false);
    }
}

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

    s_usb_task = xTaskGetCurrentTaskHandle();

    if (!portPowerHas5V()) {
        usb_phy_enable(false);
        while (!portPowerHas5V()) {
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
        }
    }

    tusb_init();
    s_usb_active = true;

    for (;;) {
        tud_task();
    }
}
