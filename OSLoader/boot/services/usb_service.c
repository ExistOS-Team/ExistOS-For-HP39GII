#include "FreeRTOS.h"
#include "task.h"

#include "board_up.h"
#include "services.h"
#include "regsusbctrl.h"
#include "regsdigctl.h"
#include "tusb.h"
#include "device/dcd.h"
#include "device/usbd_pvt.h"

static TaskHandle_t s_usb_task = NULL;
static volatile bool s_usb_active = false;
static bool s_usb_detach_pending = false;

bool usb_service_is_active(void)
{
    return s_usb_active;
}

static bool data_requested(void);

/* Table 302: device CCS means a successful attachment, not present cable
 * by itself. Table 304: also require a live B session before overruling a
 * contradictory voltage sample. Never touch the USB block with its clock off. */
bool usb_service_link_present(void)
{
    if (!s_usb_active) return false;
    uint32_t irq = board_disable_irqs();
    bool link = data_requested() && !HW_DIGCTL_CTRL.B.USB_CLKGATE &&
        (HW_USBCTRL_OTGSC_RD() & (BM_USBCTRL_OTGSC_BSV | BM_USBCTRL_OTGSC_BSE)) == BM_USBCTRL_OTGSC_BSV &&
        (HW_USBCTRL_PORTSC1_RD() & BM_USBCTRL_PORTSC1_CCS);
    board_restore_irqs(irq);
    return link;
}

/* R16: the normal calculator never requests a USB session. Power
 * source handover and battery protection remain owned by the PMU. */
static bool data_requested(void)
{
    return usb_maintenance_enabled() || msc_data_requested();
}

static void wait_for_data_mode(void)
{
    for (;;) {
        if (!data_requested()) {
            (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } else if (!portPowerHas5V()) {
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            /* A user-selected F2/F3 session may try the PHY on disagreement.
             * Never grant a battery/clock exemption or power an ordinary boot. */
            if (data_requested() && usb_phy_power_usb_detect()) return;
        } else return;
    }
}

static void usb_sleep_until_5v(void *param)
{
    (void)param;
    bool keep = data_requested() && portPowerHas5V();
    if (!keep) {
        dcd_int_disable(0);
        dcd_disconnect(0);
        usbd_detach_now(0);
        usb_phy_enable(false);
    }
    /* Publish inactivity only when all DCD accesses are done. Until then
     * pending stays set so the PMU can neither gate the PHY nor dequeue
     * duplicate teardown work. */
    taskENTER_CRITICAL();
    s_usb_detach_pending = false;
    if (!keep) s_usb_active = false;
    taskEXIT_CRITICAL();
    if (keep) return;
    wait_for_data_mode();
    dcd_init(0);
    s_usb_active = true;
    if (!data_requested()) usb_service_notify_5v(false);
}

void usb_service_notify_5v(bool has_5v)
{
    if (has_5v) {
        if (s_usb_task != NULL && data_requested()) {
            xTaskNotifyGive(s_usb_task);
        }
    } else {
        /* A congested USB queue or blocked MSC callback must not block
         * the PMU task (or queue multiple sleeping callbacks). Retry on
         * the next state observation if there is no queue slot yet. */
        taskENTER_CRITICAL();
        if (s_usb_active && !s_usb_detach_pending)
            s_usb_detach_pending = usbd_try_defer_func(usb_sleep_until_5v, NULL);
        taskEXIT_CRITICAL();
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

    usb_phy_enable(false);
    wait_for_data_mode();
    tusb_init();
    s_usb_active = true;
    if (!data_requested()) usb_service_notify_5v(false);

    for (;;) {
        tud_task();
    }
}
