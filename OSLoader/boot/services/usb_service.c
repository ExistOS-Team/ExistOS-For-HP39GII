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

/* R16: the normal calculator never requests a USB session. Power
 * source handover and battery protection remain owned by the PMU. */
static bool data_requested(void)
{
    return usb_maintenance_enabled() || msc_busy();
}

static void wait_for_data_mode(void)
{
    usb_phy_enable(false);
    for (;;) {
        if (!data_requested()) {
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } else if (!portPowerHas5V()) {
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
        } else return;
    }
}

static void usb_sleep_until_5v(void *param)
{
    (void)param;
    if (data_requested() && portPowerHas5V()) return;
    s_usb_active = false;
    dcd_int_disable(0);
    dcd_disconnect(0);
    wait_for_data_mode();
    dcd_init(0);
    s_usb_active = true;
    if (!data_requested() || !portPowerHas5V()) usb_service_notify_5v(false);
}

void usb_service_notify_5v(bool has_5v)
{
    if (has_5v) {
        if (s_usb_task != NULL && data_requested()) {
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

    wait_for_data_mode();
    tusb_init();
    s_usb_active = true;
    if (!data_requested() || !portPowerHas5V()) usb_service_notify_5v(false);

    for (;;) {
        tud_task();
    }
}
