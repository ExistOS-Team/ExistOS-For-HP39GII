#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include <stdbool.h>
#include <stdint.h>

#include "SystemUI.h"
#include "sys_llapi.h"
#include "debug.h"
#include "keyboard_gii39.h"

volatile uint32_t g_key = 0;
volatile uint32_t g_ket_press = 0;

static TaskHandle_t pUITask = NULL;
static volatile bool g_ui_suspend_requested = false;
static volatile bool g_ui_is_suspended = false;
static SemaphoreHandle_t g_ui_suspend_ack = NULL;
static StaticSemaphore_t g_ui_suspend_ack_buf;
static SemaphoreHandle_t g_ui_resume_sem = NULL;
static StaticSemaphore_t g_ui_resume_sem_buf;

extern void UI_Resume(void);
extern void UI_Suspend(void);
extern volatile bool UIForceRefresh;

void SystemUIInit(void) {
    if (g_ui_suspend_ack == NULL) {
        g_ui_suspend_ack = xSemaphoreCreateBinaryStatic(&g_ui_suspend_ack_buf);
    }
    if (g_ui_resume_sem == NULL) {
        g_ui_resume_sem = xSemaphoreCreateBinaryStatic(&g_ui_resume_sem_buf);
    }
    /* Fix priority underflow (was configMAX_CO_ROUTINE_PRIORITIES - 3 == 0xFFFFFFFF -> max prio) */
    if (xTaskCreate(UI_Task, "UICore", 1024, NULL, configMAX_PRIORITIES - 3, &pUITask) != pdPASS) {
        printf("Failed to create UICore task!\n");
    }
}

void SystemUIRefresh(void) {
    UIForceRefresh = true;
}

void SystemUICheckSuspendPoint(void) {
    if (g_ui_suspend_requested) {
        UI_Suspend();
        g_ui_is_suspended = true;
        if (g_ui_suspend_ack != NULL) {
            (void)xSemaphoreGive(g_ui_suspend_ack);
        }
        if (g_ui_resume_sem != NULL) {
            (void)xSemaphoreTake(g_ui_resume_sem, portMAX_DELAY);
        }
        /* Yield briefly so the IDLE task can reclaim exiting app stacks (e.g. 96 KB
         * KhiCAS stack) before re-allocating the 32.5 KB UI framebuffer. */
        vTaskDelay(pdMS_TO_TICKS(50));
        g_ui_is_suspended = false;
        g_ui_suspend_requested = false;
        UI_Resume();
        UIForceRefresh = true;
    }
}

void SystemUISuspend(void) {
    if (pUITask == NULL || g_ui_is_suspended) {
        return;
    }
    if (g_ui_suspend_ack != NULL) {
        (void)xSemaphoreTake(g_ui_suspend_ack, 0);
    }
    g_ui_suspend_requested = true;
    /* Wait cooperatively for UI_Task to finish any active draw/FS operation */
    if (g_ui_suspend_ack != NULL) {
        if (xSemaphoreTake(g_ui_suspend_ack, pdMS_TO_TICKS(2000)) != pdTRUE) {
            /* Fallback only if UI_Task is blocked indefinitely */
            g_ui_suspend_requested = false;
            vTaskSuspend(pUITask);
            UI_Suspend();
            g_ui_is_suspended = true;
        }
    }
}

void SystemUIResume(void) {
    if (pUITask == NULL) {
        return;
    }
    if (g_ui_suspend_requested && g_ui_resume_sem != NULL) {
        (void)xSemaphoreGive(g_ui_resume_sem);
    } else if (g_ui_is_suspended) {
        UI_Resume();
        g_ui_is_suspended = false;
        vTaskResume(pUITask);
    }
    ll_disp_set_indicator(0, -1);
    SystemUIRefresh();
}
