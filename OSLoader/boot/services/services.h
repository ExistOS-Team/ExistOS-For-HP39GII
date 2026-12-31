#ifndef SERVICES_H
#define SERVICES_H

#include <stdbool.h>
#include "FreeRTOS.h"
#include "event_groups.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Boot service readiness synchronization bits */
#define EVT_DISP_READY   (1UL << 0)
#define EVT_MTD_READY    (1UL << 1)
#define EVT_FTL_READY    (1UL << 2)
#define EVT_VM_READY     (1UL << 3)
#define EVT_LLAPI_READY  (1UL << 4)
#define EVT_UI_READY     (1UL << 5)

extern EventGroupHandle_t g_boot_events;
extern volatile bool g_vm_inited;

/* USB service */
void vTaskTinyUSB(void *pvParameters);
bool usb_service_is_active(void);
bool usb_service_link_present(void);
bool usb_phy_power_usb_detect(void);
bool msc_in_flight(void);
bool msc_busy(void);
bool msc_data_requested(void);
void usb_service_notify_5v(bool has_5v);
void usb_phy_enable(bool on);
bool usb_maintenance_enabled(void);
void msc_start_data_io(void);
bool msc_stop_data_io(bool force);

/* MTD service */
void vMTDSvc(void *pvParameters);

/* FTL service */
void vFTLSvc(void *pvParameters);

/* Keyboard service */
void vKeysSvc(void *pvParameters);

/* Virtual memory manager service */
void vVMMgrSvc(void *pvParameters);

/* LLAPI service */
void vLLAPISvc(void *pvParameters);

/* Display service */
void vDispSvc(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* SERVICES_H */
